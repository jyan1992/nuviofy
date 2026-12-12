// Bridge for Samsung's .tpk target. See tpk.h for why.
//
// The same protocol serves both hosts: on Tizen 6+ the caller of nv_tpk_quadro is the render of the
// GLWindow (NUI); on 4/5 it is Samsung's OnUpdate of the TVGLApplication (Tizen.NET.TV), the template of
// JuvoPlayer.OpenGL. In both, the context is current when the call arrives, and whoever swaps the buffers
// is the framework, after the call returns.
//
// Two threads share ONE EGL context, the one from the GLWindow of the .NET host:
//   - the NUI drawing thread calls nv_tpk_quadro() with the context current, releases the context, hands the
//     turn to the app and waits for it to give it back;
//   - the app thread runs the usual main(); when the loop reaches SDL_GL_SwapWindow (tpk_gl_trocar) it releases
//     the context and gives the turn back.
// Whoever swaps the buffers is the GLWindow, after nv_tpk_quadro returns. An EGL context can only be current on
// one thread at a time; the turn (`vez`) guarantees that without either side needing to know what the other does.
#ifdef NV_TPK
#include "tpkdesp.h"
#include "tpkteclas.h"
#include "layout.h"
#include <SDL2/SDL.h>
#include "tpk_egl.h"
#include <GLES2/gl2.h>
#include <time.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <locale.h>
#include "video.h"
#include "player.h"
#include "cdnlink.h"
#include "streams.h"
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

int main(int argc, char **argv);

// Shared startup trace: persist native steps for every TPK host.
// ---------------------------------------------------------------- TRACE
// See tpk.h. The path is set in nv_tpk_iniciar (data/tpk-etapas.txt); the .NET host writes to the same file with
// O_APPEND, and each line is ONE write, so the two sources do not mix. No stdio: if the process dies right after,
// the line is already on disk. It also goes to nuvio.log (printf), which is what the automatic send uploads once
// login works.
static char etapasArq[600], etapasAnt[600];
void nv_tpk40_etapa(const char *linha) {
  char buf[700];
  int fd, n;
  if (!etapasArq[0] || !linha) return;
  n = snprintf(buf, sizeof buf, "native %s\n", linha);
  if (n <= 0) return;
  if ((size_t)n >= sizeof buf) n = (int)sizeof buf - 1;
  fd = open(etapasArq, O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (fd >= 0) { (void)!write(fd, buf, (size_t)n); close(fd); }
  printf("[etapa] %s", buf);
  fflush(stdout);
}
// The trace of the PREVIOUS startup (renamed by the host) goes into this run's nuvio.log, to be uploaded by the
// automatic send. Called from the app thread after main() has already redirected stdout to the log.
static void etapasAnteriorParaLog(void) {
  static int feito;
  FILE *f;
  char l[400];
  if (feito || !etapasAnt[0]) return;
  feito = 1;
  f = fopen(etapasAnt, "r");
  if (!f) return;
  while (fgets(l, sizeof l, f)) printf("[etapa-anterior] %s", l);
  fclose(f);
  fflush(stdout);
}

static char erro[512];
TpkEgl tpkEgl;
int tpk_egl_carregar(void) {
  static const char *const nomes[] = { "libEGL.so.1", "libEGL.so", "libEGL.so.1.4", NULL };
  void *h = NULL;
  int i;
  for (i = 0; nomes[i] && !h; i++) h = dlopen(nomes[i], RTLD_NOW | RTLD_GLOBAL);
  if (!h) { snprintf(erro, sizeof erro, "libEGL not found: %s", dlerror()); return -1; }
#define PEGA(c, n) *(void **)&tpkEgl.c = dlsym(h, n)
  PEGA(GetCurrentDisplay, "eglGetCurrentDisplay"); PEGA(GetCurrentSurface, "eglGetCurrentSurface");
  PEGA(GetCurrentContext, "eglGetCurrentContext"); PEGA(GetError, "eglGetError");
  PEGA(QueryContext, "eglQueryContext"); PEGA(QuerySurface, "eglQuerySurface");
  PEGA(ChooseConfig, "eglChooseConfig");
  PEGA(GetConfigAttrib, "eglGetConfigAttrib"); PEGA(GetDisplay, "eglGetDisplay");
  PEGA(Initialize, "eglInitialize"); PEGA(BindAPI, "eglBindAPI");
  PEGA(CreateWindowSurface, "eglCreateWindowSurface"); PEGA(CreateContext, "eglCreateContext");
  PEGA(SwapInterval, "eglSwapInterval"); PEGA(SwapBuffers, "eglSwapBuffers");
  PEGA(MakeCurrent, "eglMakeCurrent"); PEGA(GetProcAddress, "eglGetProcAddress");
#undef PEGA
  // These calls are unconditional in the context handoff and GL diagnostics.
#define REQUIRED(c, n) if (!tpkEgl.c) { snprintf(erro, sizeof erro, "libEGL missing %s", n); return -1; }
  REQUIRED(GetCurrentDisplay, "eglGetCurrentDisplay");
  REQUIRED(GetCurrentSurface, "eglGetCurrentSurface");
  REQUIRED(GetCurrentContext, "eglGetCurrentContext");
  REQUIRED(MakeCurrent, "eglMakeCurrent");
  REQUIRED(GetError, "eglGetError");
  REQUIRED(QueryContext, "eglQueryContext");
  REQUIRED(ChooseConfig, "eglChooseConfig");
  REQUIRED(GetConfigAttrib, "eglGetConfigAttrib");
#undef REQUIRED
  erro[0] = 0;
  return 0;
}

// THE TURN. Whoever has the turn may have the context current; the other does not touch GL.
//   vez == VEZ_NUI: the framework thread (the GLWindow render, or the TVGLApplication's OnUpdate) holds the context;
//   vez == VEZ_APP: the app thread is drawing a frame.
// `pendente` = the app handed over a frame that has not yet been swapped onto the screen.
// `appEsperando` = the app is stopped in tpk_gl_criar/tpk_gl_trocar waiting for the turn; only then is it worth
// handing over the context.
enum { VEZ_NUI = 0, VEZ_APP = 1 };
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  mudou = PTHREAD_COND_INITIALIZER;
static int vez = VEZ_NUI, iniciado, terminou, pendente, appEsperando, nuiCorrente = 1;
static EGLDisplay dpy = EGL_NO_DISPLAY;
static EGLSurface sup = EGL_NO_SURFACE;
static EGLContext ctx = EGL_NO_CONTEXT;
static int telaW = 1920, telaH = 1080;
static int saidaPedida;
void tpk_pedir_saida(int w, int h) {
  // Less than 1080 (the "light 720p") is requested from the host too; without support the host returns 1920 and the
  // internal code at 720 covers the difference.
  __atomic_store_n(&saidaPedida, w >= 3840 && h >= 2160 ? 3840 :
                                  w <= 1280 && h <= 720 ? 1280 : 1920,
                   __ATOMIC_RELEASE);
}
// Read by the host before constructing GLWindow; zero means startup is pending.
__attribute__((visibility("default")))
int nv_tpk_saida_pedida(void) { return __atomic_load_n(&saidaPedida, __ATOMIC_ACQUIRE); }
static char dirArte[512];
// Host configuration (nv_tpk_config): how long the framework waits for the app in one frame (ms; <0 = until it
// finishes) and whether it turns off the vsync of eglSwapBuffers.
static int esperaMs = 50, swapZero;
static unsigned nQuadros, nPulados;
static int contextoFalhou; // Render-thread only; do not poll the app thread's error buffer.

// App thread: gives the turn back to the framework and waits for it to return.
static int cicloPendente;
static void appEsperaVez(int entregou) {
  pthread_mutex_lock(&trava);
  if (entregou) { vez = VEZ_NUI; pendente = 1; pthread_cond_broadcast(&mudou); }
  appEsperando = 1;
  pthread_cond_broadcast(&mudou);
  while (vez != VEZ_APP || cicloPendente) {
    if (cicloPendente) {
      Uint32 tipo = cicloPendente == 2 ? SDL_APP_LOWMEMORY : SDL_APP_WILLENTERBACKGROUND;
      cicloPendente = 0;
      pthread_mutex_unlock(&trava);
      player_ciclo_evento(tipo);
      pthread_mutex_lock(&trava);
      pthread_cond_broadcast(&mudou);
    } else pthread_cond_wait(&mudou, &trava);
  }
  appEsperando = 0;
  pthread_mutex_unlock(&trava);
}

static void *fioApp(void *arg) {
  char *argv[] = { "nuvio", dirArte, NULL };
  int r;
  (void)arg;
  nv_tpk40_etapa("note app-main started");
  r = main(2, argv);
  nv_tpk40_etapa("note app-main returned");
  printf("[tpk] main devolveu %d\n", r);
  fflush(stdout);
  pthread_mutex_lock(&trava);
  if (vez == VEZ_APP) eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  terminou = 1;
  vez = VEZ_NUI;
  pthread_cond_broadcast(&mudou);
  pthread_mutex_unlock(&trava);
  return NULL;
}

// Called once by the host, before the first frame. The paths come from Tizen.Applications (res/ and data/ of the
// package): in the .tpk there is no useful HOME nor a folder beside the executable.
__attribute__((visibility("default")))
int nv_tpk_iniciar(const char *arte, const char *dados, int w, int h) {
  pthread_t t;
  pthread_attr_t at;
  char log[600];
  if (iniciado) return 0;
  iniciado = 1;
  // The host's locale (.NET, the TV's language) arrives here already applied; main() hands the numeric one to C, and
  // this covers what runs before it.
  setlocale(LC_NUMERIC, "C");
  snprintf(etapasArq, sizeof etapasArq, "%s/tpk-etapas.txt", dados);
  snprintf(etapasAnt, sizeof etapasAnt, "%s/tpk-etapas-anterior.txt", dados);
  nv_tpk40_etapa("begin egl-load");
  if (tpk_egl_carregar() != 0) { nv_tpk40_etapa(erro); nv_tpk40_etapa("fail egl-load"); return -1; }
  nv_tpk40_etapa("ok egl-load");
  if (w > 0 && h > 0) { telaW = w; telaH = h; }
  snprintf(dirArte, sizeof dirArte, "%s", arte);
  // <pacote>/res/art: the P2P engine (p2pmotor_motor.c) finds libnuvio_engine.so in <pacote>/lib even when this
  // libnuvio.so is the one staged in data/.
  setenv("NUVIO_TPK_ARTE", arte, 1);
  snprintf(log, sizeof log, "%s/nuvio.log", dados);
  { char ant[600];
    snprintf(ant, sizeof ant, "%s/nuvio-anterior.log", dados);
    setenv("NUVIO_LOG_ANTERIOR", ant, 1); }
  setenv("NUVIO_DADOS", dados, 1);
  tpkdesp_iniciar(dados);   // saida pela TV != queda (tpkdesp.h)
  // CDN LINK (cdnlink.h): the TV's player receives the final address on the CDN; the source check stores what it
  // has already resolved.
  { static const CdnlinkGanchos g = { cdnlink_origem_ok, cdnlink_recente, cdnlink_resolver, cdnlink_validade_ms };
    video_tpk_cdn_ganchos(&g);
    stream_cdn_lembrar = cdnlink_lembrar; }
  setenv("NUVIO_LOG", log, 1);
  setenv("HOME", dados, 1);
  setenv("SDL_VIDEODRIVER", "dummy", 1);
  nv_tpk40_etapa("ok native-environment");
  pthread_attr_init(&at);
  // main() and the loop use the stack like a normal process (4-8 KB buffers by the dozen); the Tizen thread default
  // is 8 MB but that is not guaranteed.
  pthread_attr_setstacksize(&at, 8 << 20);
  nv_tpk40_etapa("begin app-thread");
  int rc = pthread_create(&t, &at, fioApp, NULL);
  pthread_attr_destroy(&at);
  if (rc != 0) {
    snprintf(erro, sizeof erro, "pthread_create failed: %d", rc);
    nv_tpk40_etapa(erro); nv_tpk40_etapa("fail app-thread"); return -1;
  }
  nv_tpk40_etapa("ok app-thread");
  pthread_detach(t);
  return 0;
}

// Host line (.NET) in the app's same nuvio.log: it is the log the TV panel (red key) shows and what the automatic
// send uploads.
__attribute__((visibility("default")))
void nv_tpk_log(const char *linha) {
  printf("[host] %s\n", linha ? linha : "");
  tpkdesp_linha(linha);
  video_tpk_log_host(linha);
  fflush(stdout);
}

// 1 after the app's main() has returned: the host closes.
__attribute__((visibility("default")))
int nv_tpk_terminou(void) { return terminou; }

// Reason the app did not start, for the host to show on screen ("" = none).
__attribute__((visibility("default")))
const char *nv_tpk_erro(void) { return erro; }

// Host, before the first frame. esperaMs: how long each framework frame waits for the app (<0 = no limit, for the
// API8 GLWindow, which swaps buffers even when the frame is skipped). swapZero: eglSwapInterval(0). On Tizen 9 a
// swap with interval 1 waits for the TDM vblank and the GLWindow already sleeps to 60 Hz by itself
// (dali-adaptor gl-window-render-thread.cpp).
__attribute__((visibility("default")))
void nv_tpk_config(int espera, int zero) { esperaMs = espera; swapZero = zero; }

// Framework thread, its context current (or not, if the app kept the turn in the previous frame). Returns 1 = swap
// the buffers, 0 = skip this frame (no new drawing), -1 = the app is done, close.
//
// It never waits longer than esperaMs: on Tizen 6.0 this callback runs on NUI's MAIN thread (AddIdle, gl-window-impl.cpp
// of 6.0), and holding it here would hold keys, the clock and the player's events. If the app did not finish the frame in
// time, the context stays with it and the framework's next frame is skipped until it gives it back.
__attribute__((visibility("default")))
int nv_tpk_quadro(void) {
  int r;
  if (contextoFalhou) return -1;
  if (ctx == EGL_NO_CONTEXT) {
    dpy = eglGetCurrentDisplay();
    sup = eglGetCurrentSurface(EGL_DRAW);
    ctx = eglGetCurrentContext();
    if (dpy == EGL_NO_DISPLAY || sup == EGL_NO_SURFACE || ctx == EGL_NO_CONTEXT) {
      contextoFalhou = 1;
      snprintf(erro, sizeof erro, "No current EGL display/surface/context (error 0x%x)", eglGetError());
      nv_tpk40_etapa(erro); nv_tpk40_etapa("fail egl-context");
      return -1;
    }
    nv_tpk40_etapa("ok egl-context");
    if (swapZero && tpkEgl.SwapInterval) tpkEgl.SwapInterval(dpy, 0);
    printf("[tpk] contexto do framework: dpy=%p sup=%p ctx=%p espera=%d swap0=%d\n",
           dpy, sup, ctx, esperaMs, swapZero);
    // The HOLE line: how many alpha bits EGL actually delivered in this window. A=0 -> the "chuvisco" (static) of the hole
    // has no way to become transparency and the video plane never shows (report: "chuvisco" over the video on Tizen 4.0).
    // It is the shortcut to the question "did the host ask for alpha?".
    { EGLint id = 0;
      EGLConfig cfg;
      EGLint n = 0, pede[] = { EGL_CONFIG_ID, 0, EGL_NONE };
      eglQueryContext(dpy, ctx, EGL_CONFIG_ID, &id);
      pede[1] = id;
      if (eglChooseConfig(dpy, pede, &cfg, 1, &n) && n == 1) {
        EGLint R = -1, G = -1, B = -1, A = -1, surf = -1;
        eglGetConfigAttrib(dpy, cfg, EGL_RED_SIZE, &R);
        eglGetConfigAttrib(dpy, cfg, EGL_GREEN_SIZE, &G);
        eglGetConfigAttrib(dpy, cfg, EGL_BLUE_SIZE, &B);
        eglGetConfigAttrib(dpy, cfg, EGL_ALPHA_SIZE, &A);
        eglGetConfigAttrib(dpy, cfg, EGL_SURFACE_TYPE, &surf);
        printf("[tpk] egl config id=%d R%d G%d B%d A%d surf=0x%x%s\n",
               (int)id, (int)R, (int)G, (int)B, (int)A, (int)surf,
               A > 0 ? "" : "  <<< SEM ALFA: o furo nao revela o video");
      } else printf("[tpk] egl config id=%d nao encontrada pelo ChooseConfig\n", (int)id);
      { GLint ga = -1;
        glGetIntegerv(GL_ALPHA_BITS, &ga);
        printf("[tpk] framebuffer GL alpha bits=%d%s\n", (int)ga,
               ga > 0 ? "" : "  <<< drawable sem alfa"); }
      // The app's drawing covers telaW x telaH (what the host said). If the real surface is LARGER, the rest keeps what the
      // buffer brings: the "chuvisco" (static) over the video on Tizen 4.0.
      if (tpkEgl.QuerySurface) {
        EGLint sw = 0, sh = 0;
        eglQuerySurface(dpy, sup, EGL_WIDTH, &sw);
        eglQuerySurface(dpy, sup, EGL_HEIGHT, &sh);
        printf("[tpk] superficie %dx%d (app desenha %dx%d)%s\n",
               (int)sw, (int)sh, telaW, telaH,
               (sw != telaW || sh != telaH) ? "  <<< TAMANHO ERRADO" : "");
        // The app has not read the size yet (it only gets the turn after this frame): it adopts the surface's. Without this, on
        // a larger surface the app draws only a corner and the rest shows what the buffer brought: the "chuvisco" (static) over
        // the video on Tizen 4.0. The video plane is positioned in surface pixels (video_escala_definir): its rectangle would
        // also come out wrong.
        // 1x1 = the host window still has no size on the first frame (Tizen 9, 2.0.7: black screen, reopening sometimes fixes it).
        // The host's size stays.
        if (sw >= 640 && sh >= 360 && ((int)sw != telaW || (int)sh != telaH)) {
          telaW = (int)sw; telaH = (int)sh;
          printf("[tpk] tela adotada da superficie: %dx%d\n", telaW, telaH);
        }
      } else printf("[tpk] eglQuerySurface indisponivel\n");
    }
    fflush(stdout);
  }
  pthread_mutex_lock(&trava);
  if (vez == VEZ_APP) {                 // o app ainda desenha o quadro anterior
    r = terminou ? -1 : 0;
    nPulados++;
    pthread_mutex_unlock(&trava);
    return r;
  }
  if (!nuiCorrente) { eglMakeCurrent(dpy, sup, sup, ctx); nuiCorrente = 1; }
  if (pendente) { pendente = 0; pthread_mutex_unlock(&trava); nQuadros++; return 1; }
  if (terminou) { pthread_mutex_unlock(&trava); return -1; }
  if (!appEsperando) {
    // Startup: the app has not yet reached the first frame. On the API8 GLWindow (which swaps no matter what) it clears to black
    // instead of showing garbage.
    pthread_mutex_unlock(&trava);
    // API8 swaps even on return 0. A black clear is not an app frame: keep
    // the host's first-frame watchdog armed until the app actually draws.
    if (esperaMs < 0) {
#ifdef NV_TPK40
      // The GL window of 4/5 is translucent and the player's plane may already be in the air (the home trailer leaves before the
      // app's first frame): an opaque clear would cover the video until the app draws. Alpha 0: whatever is behind stays visible,
      // and never garbage from the old buffer (the "chuvisco", static).
      glClearColor(0, 0, 0, 0);
      glClear(GL_COLOR_BUFFER_BIT);
      return 1; // TVGLApplication stops callbacks on false (Tizen 4/5).
#else
      glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
#endif
    }
    return 0;
  }
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  nuiCorrente = 0;
  vez = VEZ_APP;
  pthread_cond_broadcast(&mudou);
  if (esperaMs < 0) {
    while (vez == VEZ_APP && !terminou) pthread_cond_wait(&mudou, &trava);
  } else {
    struct timespec ate;
    clock_gettime(CLOCK_REALTIME, &ate);
    ate.tv_nsec += (long)esperaMs * 1000000L;
    ate.tv_sec += ate.tv_nsec / 1000000000L;
    ate.tv_nsec %= 1000000000L;
    while (vez == VEZ_APP && !terminou)
      if (pthread_cond_timedwait(&mudou, &trava, &ate) != 0) break;
  }
  if (vez == VEZ_APP) {                  // past the deadline: the app keeps the context
    r = terminou ? -1 : 0;
    nPulados++;
    pthread_mutex_unlock(&trava);
    return r;
  }
  eglMakeCurrent(dpy, sup, sup, ctx);
  nuiCorrente = 1;
  r = pendente ? 1 : (terminou ? -1 : 0);
  pendente = 0;
  pthread_mutex_unlock(&trava);
  if (r == 1 && (++nQuadros % 600) == 0) {
    printf("[tpk] quadros=%u pulados=%u\n", nQuadros, nPulados);
    fflush(stdout);
  }
  return r;
}

void *tpk_gl_criar(void) {
  etapasAnteriorParaLog();   // main() has already opened nuvio.log by this point
  nv_tpk40_etapa("begin app-context");
  appEsperaVez(0);
  if (!eglMakeCurrent(dpy, sup, sup, ctx)) {
    printf("[tpk] eglMakeCurrent no fio do app falhou: 0x%x\n", eglGetError());
    snprintf(erro, sizeof erro, "eglMakeCurrent no fio do app falhou: 0x%x", eglGetError());
    nv_tpk40_etapa(erro); nv_tpk40_etapa("fail app-context");
    return NULL;
  }
  nv_tpk40_etapa("ok app-context");
  return (void *)1;
}

int tpk_gl_intervalo(int intervalo) {
  /* Called on the app thread while it owns the framework EGL context.
   * API9+ already disables vsync: preserve that host configuration. */
  return tpkEgl.SwapInterval && tpkEgl.SwapInterval(dpy, swapZero ? 0 : intervalo) ? 0 : -1;
}

void tpk_gl_trocar(void) {
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  appEsperaVez(1);
  eglMakeCurrent(dpy, sup, sup, ctx);
}

void *tpk_gl_corrente(void) {
  if (!tpkEgl.GetCurrentContext) return NULL;
  EGLContext c = eglGetCurrentContext();
  return c == EGL_NO_CONTEXT ? NULL : (void *)c;
}

void tpk_tamanho(int *w, int *h) {
  if (w) *w = telaW;
  if (h) *h = telaH;
}

int tpk_gl_atributo(SDL_GLattr a, int *v) {
  EGLint val = -1, id = 0;
  EGLConfig cfg;
  EGLint n = 0, pede[] = { EGL_CONFIG_ID, 0, EGL_NONE };
  EGLint qual;
  switch (a) {
    case SDL_GL_RED_SIZE:   qual = EGL_RED_SIZE; break;
    case SDL_GL_GREEN_SIZE: qual = EGL_GREEN_SIZE; break;
    case SDL_GL_BLUE_SIZE:  qual = EGL_BLUE_SIZE; break;
    case SDL_GL_ALPHA_SIZE: qual = EGL_ALPHA_SIZE; break;
    default: if (v) *v = 0; return -1;
  }
  eglQueryContext(dpy, ctx, EGL_CONFIG_ID, &id);
  pede[1] = id;
  if (eglChooseConfig(dpy, pede, &cfg, 1, &n) && n == 1)
    eglGetConfigAttrib(dpy, cfg, qual, &val);
  if (v) *v = val;
  return 0;
}

__attribute__((visibility("default")))
void nv_tpk_ciclo(int memoria) {
  // Rendering may already be suspended: wake the app thread without needing GL.
  pthread_mutex_lock(&trava);
  cicloPendente = memoria ? 2 : 1;
  pthread_cond_broadcast(&mudou);
  pthread_mutex_unlock(&trava);
}

// Remote key, by the name that NUI gives it (Key.KeyPressedName). It comes from the .NET main thread; SDL_PushEvent is
// safe from any thread.
__attribute__((visibility("default")))
void nv_tpk_tecla(const char *nome, int apertou) {
  // The table lives in tpkteclas.c, so the Mac simulator uses the same one.
  SDL_Event e;
  if (!nome) return;
  if (apertou) tpkdesp_tecla(nome);
  if (tpkteclas_evento(nome, apertou, &e)) SDL_PushEvent(&e);
}
#endif
