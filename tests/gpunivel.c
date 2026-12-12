// THE ADAPTIVE GPU LEVEL RULE (src/gpunivel.h), without TV and without GL.
//
// The frame arrives as main.c delivers it (dt, wait = clr+swap, cpu) and the
// rule must: stay at 0 when the FPS is good (Tizen 6 at 60 never goes down);
// keep 0 -> 1 -> 2 only with measured gain; go back and block without gain;
// migrate legacy levels once; not go down because of CPU; ignore anything outside the home. gfx and data come in as doubles: what is tested is the rule.
#include "gpunivel.h"
#include "gfx.h"
#include "dados.h"
#include "perfiltv.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void gpun_teste_reiniciar(void);
int  gpun_teste_decidido(void);
const char *gpun_teste_upscale(int sw, int sh, int iw, int ih, int app);

// --- dubles ------------------------------------------------------------------
SDL_GLContext SDL_GL_GetCurrentContext(void) { return NULL; }
float gfx_tex_aspect_atual, gfx_opacidade_grupo = 1.0f;
int gfx_hdr_output;
static int leves = -1;
void gfx_definir_efeitos_leves(int l) { leves = l; }
static int minimos = -1;
static int targetW, targetH;
void gfx_definir_efeitos_minimos(int m) { minimos = m; }
int  gfx_efeitos_leves(void) { return leves; }
void gfx_tex_esquecer(GLuint t) { (void)t; }
void gfx_tamanho_alvo(int w, int h) { targetW = w; targetH = h; }
void gfx_rect(GfxRect r, GLuint tex, GfxModo modo, float foco, float px, float py, float raio,
              float cr, float cg, float cb, float ca) {
  (void)r; (void)tex; (void)modo; (void)foco; (void)px; (void)py; (void)raio;
  (void)cr; (void)cg; (void)cb; (void)ca;
}
static char gravado[512];
int dados_gravar(const char *nome, const char *c) {
  assert(!strcmp(nome, "gpu-nivel.txt"));
  snprintf(gravado, sizeof gravado, "%s", c);
  return 1;
}
char *dados_ler(const char *nome) { (void)nome; return gravado[0] ? strdup(gravado) : NULL; }

// Real initialization, no GL context: weak GPU recognized by perfiltv.
static const char *testRenderer = "Mali-400";
const GLubyte *glGetString(GLenum e) {
  return (const GLubyte *)(e == GL_RENDERER ? testRenderer : "");
}
void glGetIntegerv(GLenum e, GLint *v) { (void)e; *v = 0; }

#undef glTexImage2D
void glGenTextures(GLsizei n, GLuint *v) { while (n--) *v++ = 1; }
void glGenFramebuffers(GLsizei n, GLuint *v) { while (n--) *v++ = 2; }
void glDeleteTextures(GLsizei n, const GLuint *v) { (void)n; (void)v; }
void glDeleteFramebuffers(GLsizei n, const GLuint *v) { (void)n; (void)v; }
void glBindTexture(GLenum t, GLuint v) { (void)t; (void)v; }
void glBindFramebuffer(GLenum t, GLuint v) { (void)t; (void)v; }
void glTexImage2D(GLenum t, GLint l, GLint f, GLsizei w, GLsizei h, GLint b, GLenum fmt, GLenum ty, const GLvoid *p) {
  (void)t; (void)l; (void)f; (void)w; (void)h; (void)b; (void)fmt; (void)ty; (void)p;
}
void glTexParameteri(GLenum t, GLenum p, GLint v) { (void)t; (void)p; (void)v; }
void glFramebufferTexture2D(GLenum t, GLenum a, GLenum tt, GLuint v, GLint l) { (void)t; (void)a; (void)tt; (void)v; (void)l; }
GLenum glCheckFramebufferStatus(GLenum t) { (void)t; return GL_FRAMEBUFFER_COMPLETE; }
void glViewport(GLint x, GLint y, GLsizei w, GLsizei h) { (void)x; (void)y; (void)w; (void)h; }

// `seg` segundos de quadros iguais.
static void rodar(double seg, double dt, double espera, double cpu, int naHome, int cheia) {
  double t;
  for (t = 0; t < seg * 1000.0; t += dt) gpun_medir(dt, espera, cpu, naHome, cheia);
}

static void inicioFraco(void) {
  gravado[0] = 0;
  gpun_iniciar(1920, 1080);
  assert(ptv_gpu_fraca_atual());
  rodar(8, 31.25, 25, 4, 1, 1);
  assert(gpun_nivel() == 1 && !gpun_teste_decidido() && !gravado[0]);
  rodar(7, 31.25, 25, 4, 1, 1);
  assert(gpun_nivel() == 0 && strstr(gravado, "bloqueado=1"));
  gpun_iniciar(1920, 1080);
  assert(gpun_nivel() == 0 && !gpun_teste_decidido());
  puts("ok  R2 GPU fraca: 32 -> 32 fps nao valida reducao no arranque");
}

static void interrupcao(void) {
  // Leaving the Home, losing the arts or suspending, during both candidates.
  for (int degrau = 1; degrau <= 2; degrau++) {
    for (int motivo = 0; motivo < 3; motivo++) {
      gpun_teste_reiniciar(); gravado[0] = 0;
      rodar(8, degrau == 1 ? 1000.0 / 30 : 100, 90, 4, 1, 1);
      if (degrau == 2) rodar(7, 50, 40, 4, 1, 1);
      assert(gpun_nivel() == degrau && !gpun_teste_decidido());
      gpun_medir(motivo == 2 ? 1001 : 40, 30, 4, motivo != 0, motivo != 1);
      assert(gpun_nivel() == degrau - 1 && !gpun_teste_decidido() && !gravado[0]);
      // Another scene at 50 fps must not confirm the interrupted candidate.
      rodar(8, 20, 15, 4, 1, 1);
      assert(gpun_nivel() == degrau - 1 && gpun_teste_decidido());
      assert(strstr(gravado, "bloqueado=0"));
    }
  }
  // A new comparison after an interruption does not use the old 30 fps.
  gpun_teste_reiniciar(); gravado[0] = 0;
  rodar(8, 1000.0 / 30, 25, 4, 1, 1);
  gpun_medir(1001, 0, 0, 1, 1);
  rodar(8, 50, 40, 4, 1, 1);   // referencia nova: 20
  rodar(7, 40, 30, 4, 1, 1);   // 25: +5 e +25%, deve conservar
  assert(gpun_nivel() == 2 && !gpun_teste_decidido());
  rodar(7, 20, 15, 4, 1, 1);
  assert(gpun_nivel() == 2 && strstr(gravado, "bloqueado=0"));
  assert(strstr(gravado, "fps0=20.000") && strstr(gravado, "fps1=25.000"));
  puts("ok  R2 interrupcao: cancela candidato, preserva nivel anterior e mede nova referencia");
}

static void referenciaTravada(void) {
  for (int legado = 0; legado <= 1; legado++) {
    gravado[0] = 0;
    gpun_iniciar(1920, 1080);
    if (legado) {
      rodar(8, 20, 15, 4, 1, 1); // obtem a chave real da Mali-400
      strstr(gravado, "nivel=")[6] = '2';
      *strstr(gravado, "avaliacao=") = 0;
      gpun_iniciar(1920, 1080);
    }
    char salvo[sizeof gravado]; strcpy(salvo, gravado);
    assert(ptv_gpu_fraca_atual() && gpun_nivel() == 0);
    // Isolated suspension, outside the Home, missing arts and CPU do not downgrade.
    for (int motivo = 0; motivo < 5; motivo++) {
      gpun_medir(1200, 1100, 4, 1, 1);
      gpun_medir(1200, 1100, 4, 1, 1);
      if (motivo == 4) ptv_definir_gpu_fraca(0);
      gpun_medir(motivo == 0 ? 20 : 1200, motivo == 0 ? 3 : 1100, motivo == 3 ? 1150 : 4,
                 motivo != 1, motivo != 2);
      ptv_definir_gpu_fraca(1);
      assert(gpun_nivel() == 0 && !gpun_teste_decidido());
    }
    for (int i = 0; i < 3; i++) gpun_medir(1200, 1100, 4, 1, 1);
    assert(gpun_nivel() == 2 && minimos && gpun_teste_decidido());
    rodar(30, 20, 15, 4, 1, 1);
    assert(!strcmp(salvo, gravado)); // protecao nao inventa avaliacao=1
    gpun_preferencia(1);
    rodar(5, 1200, 1100, 4, 1, 1);
    assert(gpun_nivel() == 0); // escolha manual prevalece
    gpun_preferencia(0);
    gpun_medir(1200, 1100, 4, 1, 1);
    assert(gpun_nivel() == 0); // reinicio limpa o contador
  }
  puts("ok  R3 referencia travada: Mali-400 nova/legada protegida, sem gravar avaliacao");
}

static void legadoInterrompido(void) {
  for (int degrau = 1; degrau <= 2; degrau++) {
    for (int motivo = 0; motivo < 3; motivo++) {
      gpun_teste_reiniciar();
      snprintf(gravado, sizeof gravado, "versao=1\nchave=0\nnivel=%d\n", degrau);
      char salvo[sizeof gravado]; strcpy(salvo, gravado);
      gpun_preferencia(0);
      rodar(8, 20, 15, 4, 1, 1); // 50 fps at 0 still requires comparing the legacy
      assert(gpun_nivel() == degrau);
      for (int tentativa = 0; tentativa < 2; tentativa++) {
        gpun_medir(motivo == 2 ? 1001 : 20, 15, 4, motivo != 0, motivo != 1);
        assert(gpun_nivel() == 0 && !strcmp(salvo, gravado));
        rodar(8, 20, 15, 4, 1, 1);
        assert(gpun_nivel() == degrau && !gpun_teste_decidido() && !strcmp(salvo, gravado));
      }
      rodar(7, 1000.0 / 60, 10, 4, 1, 1);
      assert(gpun_nivel() == degrau && gpun_teste_decidido());
      assert(strstr(gravado, "avaliacao=1") && strstr(gravado, "bloqueado=0"));
      assert(strstr(gravado, "fps0=50.000"));
      assert(strstr(gravado, degrau == 1 ? "fps1=60.000" : "fps2=60.000"));
      gpun_preferencia(0);
      assert(gpun_nivel() == degrau); // so a comparacao completa migra o salvo
    }
  }
  puts("ok  R3 legado interrompido: retoma 0 -> 1/2 e so grava depois de 50 -> 60 fps");
}

static void referenciaAlternada(void) {
  for (int legado = 0; legado <= 1; legado++) {
    gpun_teste_reiniciar(); gravado[0] = 0;
    if (legado) strcpy(gravado, "versao=1\nchave=0\nnivel=2\n");
    ptv_definir_gpu_fraca(ptv_gpu_fraca("Mali-400"));
    gpun_preferencia(0);
    char salvo[sizeof gravado]; strcpy(salvo, gravado);
    for (int i = 0; i < 3; i++) {
      assert(gpun_nivel() == 0 && !gpun_teste_decidido());
      gpun_medir(1200, 1100, 4, 1, 1);
      gpun_medir(900, 800, 4, 1, 1);
    }
    assert(gpun_nivel() == 2 && minimos && gpun_teste_decidido());
    assert(!strcmp(salvo, gravado));
  }
  // A full window does not carry discards over to the next attempt.
  gpun_teste_reiniciar(); gravado[0] = 0;
  gpun_medir(1200, 1100, 4, 1, 1);
  gpun_medir(1200, 1100, 4, 1, 1);
  rodar(8, 40, 30, 4, 1, 1);
  assert(gpun_nivel() == 1 && !gpun_teste_decidido());
  gpun_medir(1200, 1100, 4, 1, 1);
  assert(gpun_nivel() == 0 && !gpun_teste_decidido() && !gravado[0]);
  puts("ok  R4: Mali-400 1200/900 ms aciona protecao sem gravar avaliacao");
}

static void gpu1080(void) {
  // C9: a saved rejected trial must not permanently pin Automatic to 0.
  gpun_teste_reiniciar();
  strcpy(gravado, "versao=1\nchave=0\nnivel=0\navaliacao=1\nbloqueado=1\n");
  gpun_preferencia(0);
  rodar(8, 1000.0 / 27.3, 30, 4, 1, 1);
  assert(gpun_nivel() == 1);
  // Settings is a measurable scene too; no eight-artwork requirement there.
  gpun_teste_reiniciar(); gravado[0] = 0;
  rodar(8, 1000.0 / 27.3, 30, 4, 2, 1);
  assert(gpun_nivel() == 1);
  rodar(7, 1000.0 / 35, 24, 4, 2, 1);
  assert(gpun_nivel() == 2); // still GPU-bound above the old 25 fps cutoff
  rodar(7, 1000.0 / 50, 15, 4, 2, 1);
  assert(gpun_nivel() == 2 && gpun_teste_decidido());
  // A settled fast scene must not pin a later GPU-bound settings workload.
  rodar(8, 1000.0 / 27.3, 30, 4, 3, 1);
  assert(gpun_nivel() == 2 && gpun_teste_decidido()); // already minimal
  gpun_teste_reiniciar(); gravado[0] = 0;
  rodar(8, 1000.0 / 60, 10, 4, 1, 1);
  assert(gpun_teste_decidido());
  rodar(8, 1000.0 / 27.3, 30, 4, 2, 1);
  assert(gpun_nivel() == 1 && !gpun_teste_decidido());
  gpun_medir(30, 25, 4, 3, 1);
  assert(gpun_nivel() == 0); // scene switch cannot validate the old candidate
  puts("ok  C9 saved blocked 0 and Settings: 27 -> 35 -> 50 fps, native pixels");
}
static void combinations(void) {
  const int preferences[] = {1, 2, 3, 0};
  for (int res = 1; res >= 0; res--) for (int i = 0; i < 4; i++) {
    int pref = preferences[i];
    gpun_teste_reiniciar(); gravado[0] = 0;
    if (res) gpun_forcar_720();
    gpun_preferencia(pref);
    assert(gpun_nivel() == (pref ? pref - 1 : 0));
    targetW = 1920; targetH = 1080;
    gpun_quadro_inicio();
    assert(targetW == (res ? 1280 : 1920) && targetH == (res ? 720 : 1080));
  }
  puts("ok  1080p/720p x Automatic/Full/Light/Minimal: independent target and effects");
}
static void maliLight(void) {
  const char *gpus[] = {"Mali-400", "Mali-450", "Mali-470", "Mali-G52"};
  for (int i = 0; i < 4; i++) {
    testRenderer = gpus[i];
    gravado[0] = 0;
    gpun_iniciar(1920, 1080);
    gpun_preferencia(2); // Saved Light preference at startup.
    assert(gpun_nivel() == (i < 3 ? 2 : 1) && !gpun_efeitos_automaticos());
    rodar(30, 100, 90, 4, 1, 1);
    assert(gpun_nivel() == (i < 3 ? 2 : 1));
  }
  puts("ok  saved Light: Mali-400/450/470 level 2, Mali-G52 level 1");
}
// Settings > This TV > Upscaling algorithm picks the pass gpun_quadro_fim draws.
static void upscaleEscolha(void) {
  #define UP(a, n, sw, sh, iw, ih, app, nome) \
    do { gpun_ampliacao(a, n); assert(!strcmp(gpun_teste_upscale(sw, sh, iw, ih, app), nome)); } while (0)
  // Automatic keeps the original rule: fractional SGSR, integer Sharp-Bilinear.
  UP(0, 2, 1920, 1080, 1280, 720, 1, "sgsr");
  UP(0, 2, 3840, 2160, 1920, 1080, 1, "sharp-bilinear");
  UP(1, 2, 3840, 2160, 1920, 1080, 1, "sgsr");
  UP(2, 2, 1920, 1080, 1280, 720, 1, "sgsr+rcas");
  UP(2, 0, 1920, 1080, 1280, 720, 1, "sgsr");
  UP(3, 4, 3840, 2160, 1920, 1080, 1, "easu+rcas");
  UP(3, 0, 1920, 1080, 1280, 720, 1, "easu");
  UP(4, 2, 1920, 1080, 1280, 720, 1, "lanczos");
  UP(5, 2, 1920, 1080, 1280, 720, 1, "bilinear");
  // No app upscaling: every choice is the plain copy.
  for (int a = 0; a <= 5; a++) {
    UP(a, 2, 1920, 1080, 1280, 720, 0, "bilinear");
    UP(a, 2, 1920, 1080, 1920, 1080, 1, "bilinear");
  }
  #undef UP
  gpun_ampliacao(0, 0);
  puts("ok  upscaling algorithm selects the drawn pass; Automatic unchanged");
}

int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "mali-light")) { maliLight(); return 0; }
  if (argc == 2 && !strcmp(argv[1], "gpu1080")) { gpu1080(); return 0; }
  if (argc == 2 && !strcmp(argv[1], "combinations")) { combinations(); return 0; }
  if (argc == 2 && !strcmp(argv[1], "inicio")) { inicioFraco(); return 0; }
  if (argc == 2 && !strcmp(argv[1], "interrupcao")) { interrupcao(); return 0; }
  if (argc == 2 && !strcmp(argv[1], "referencia")) { referenciaTravada(); return 0; }
  if (argc == 2 && !strcmp(argv[1], "legado")) { legadoInterrompido(); return 0; }
  // #410B: reducing effects without gaining FPS must bring back the previous look.
  gpun_teste_reiniciar(); gravado[0] = 0;
  rodar(8, 1000.0 / 43.0, 18.0, 4.0, 1, 1);
  assert(gpun_nivel() == 1);
  rodar(7, 1000.0 / 43.0, 18.0, 4.0, 1, 1);
  assert(gpun_nivel() == 0 && gpun_teste_decidido());
  assert(strstr(gravado, "bloqueado=1"));
  puts("ok  #410B: 43 -> 43 fps devolve efeitos completos e bloqueia descida");

  // 1. Tizen 6: 60 fps (the wait is the vsync, large, but the FPS is good) -> stays.
  gpun_teste_reiniciar(); gravado[0] = 0;
  rodar(12, 16.7, 12.0, 4.0, 1, 1);
  assert(gpun_nivel() == 0 && gpun_teste_decidido());
  assert(strstr(gravado, "nivel=0"));
  puts("ok  60 fps: fica no nivel 0 e grava");

  // 2. 25 -> 32 fps: proven gain, keeps 1 without going to 2.
  gpun_teste_reiniciar(); gravado[0] = 0;
  rodar(8, 40.0, 34.0, 5.0, 1, 1);          // aquece 3 s + janela de 4 s
  assert(gpun_nivel() == 1 && leves == 1 && !gpun_teste_decidido());
  assert(!gravado[0]);   // candidate not yet validated
  rodar(7, 1000.0 / 32.0, 25.0, 5.0, 1, 1);          // assenta 2 s + janela de 4 s
  assert(gpun_nivel() == 2 && !gpun_teste_decidido());
  rodar(7, 1000.0 / 32.0, 25.0, 5.0, 1, 1); // second trial has no gain
  assert(gpun_nivel() == 1 && gpun_teste_decidido());
  assert(!strstr(gravado, "nivel=2"));
  puts("ok  25 -> 32 fps: desce 0 -> 1, confirma, grava e para");

  // 3. Goes down until the FPS is good and stops there.
  gpun_teste_reiniciar();
  rodar(8, 40.0, 34.0, 5.0, 1, 1);
  assert(gpun_nivel() == 1);
  rodar(7, 16.7, 10.0, 4.0, 1, 1);
  assert(gpun_nivel() == 1 && gpun_teste_decidido());
  puts("ok  com o nivel 1 a 60 fps: fica no 1");

  // 3b. Slow GPU: 12 -> 20 -> 25 fps proves both gains; 720p
  //     (3) is never automatic. 20 -> 25 also covers the exact floor of +5 fps.
  gpun_teste_reiniciar(); gravado[0] = 0;
  rodar(8, 83.0, 76.0, 5.0, 1, 1);          // 12 fps: 0 -> 1
  assert(gpun_nivel() == 1 && !gpun_teste_decidido());
  rodar(7, 50.0, 43.0, 5.0, 1, 1);          // ganha: 12 -> 20 fps, ainda critico: -> 2
  assert(gpun_nivel() == 2 && minimos == 1 && !gravado[0]);
  rodar(7, 40.0, 30.0, 5.0, 1, 1);          // at 2 at 25 fps: does not go to 3 (720p)
  assert(gpun_nivel() == 2 && gpun_teste_decidido());
  puts("ok  12 -> 20 -> 25 fps: desce ao 2 (efeitos minimos, 1080p) e para");

  // 4. Slow because of the CPU (the drawing dominates): fewer pixels do not help -> does not go down.
  gpun_teste_reiniciar();
  rodar(8, 40.0, 3.0, 36.0, 1, 1);
  assert(gpun_nivel() == 0 && gpun_teste_decidido());
  puts("ok  lento pela CPU: nao desce");

  // 5. Outside the home, or with the home empty: nothing counts.
  gpun_teste_reiniciar();
  rodar(30, 40.0, 34.0, 5.0, 0, 1);
  rodar(30, 40.0, 34.0, 5.0, 1, 0);
  assert(gpun_nivel() == 0 && !gpun_teste_decidido());
  // Entering and leaving in the middle of the window resets the window: 3 s of warm-up + 3 s, leaves,
  // returns: 2 s of warm-up + 3 s still do not close a 4 s window.
  rodar(6, 40.0, 34.0, 5.0, 1, 1);
  rodar(1, 40.0, 34.0, 5.0, 0, 1);
  rodar(5, 40.0, 34.0, 5.0, 1, 1);
  assert(gpun_nivel() == 0 && !gpun_teste_decidido());
  puts("ok  fora da home ou home vazia nao mede; sair zera a janela");

  // 6. Each floor matters, even if the candidate crosses 45 fps.
  const double base[] = {40, 10, 43};
  const double depois[] = {45.5, 14, 46};
  for (int i = 0; i < 3; i++) {
    gpun_teste_reiniciar(); gravado[0] = 0;
    rodar(8, 1000 / base[i], 20, 4, 1, 1);
    rodar(7, 1000 / depois[i], 20, 4, 1, 1);
    assert(gpun_nivel() == 0 && gpun_teste_decidido());
  }
  // 7. Gain only on the first step: goes back to 1, does not lose the proven gain.
  gpun_teste_reiniciar(); gravado[0] = 0;
  rodar(8, 100, 90, 4, 1, 1);
  rodar(7, 50, 40, 4, 1, 1);
  assert(gpun_nivel() == 2);
  rodar(7, 50, 40, 4, 1, 1);
  assert(gpun_nivel() == 1 && strstr(gravado, "bloqueado=1"));
  assert(strstr(gravado, "fps0=10.000") && strstr(gravado, "fps1=20.000") && strstr(gravado, "fps2=20.000"));
  gpun_teste_reiniciar(); gpun_preferencia(0); // rele o mesmo arquivo
  assert(gpun_nivel() == 1 && !gpun_teste_decidido());
  gpun_preferencia(1); assert(gpun_nivel() == 0 && !gpun_efeitos_automaticos());
  gpun_preferencia(2); assert(gpun_nivel() == 1 && !gpun_efeitos_automaticos());
  gpun_preferencia(0); assert(gpun_nivel() == 1 && gpun_efeitos_automaticos());
  puts("ok  rejected trial retries next launch; manual choice still works");

  // 8. Legacy saved at 2: measures 0 and compares 2 once (#410/66108).
  gpun_teste_reiniciar();
  strcpy(gravado, "versao=1\nchave=0\nnivel=2\n");
  gpun_preferencia(0);
  assert(gpun_nivel() == 0 && !gpun_teste_decidido());
  rodar(8, 1000.0 / 43, 18, 4, 1, 1);
  assert(gpun_nivel() == 2 && gpun_efeitos_automaticos());
  rodar(7, 1000.0 / 43, 18, 4, 1, 1);
  assert(gpun_nivel() == 0 && !gpun_efeitos_automaticos());
  assert(strstr(gravado, "versao=1\nchave=0\nnivel=0\n"));
  gpun_teste_reiniciar(); gpun_preferencia(0);
  assert(gpun_nivel() == 0 && !gpun_teste_decidido());
  // Firmware/GPU diferente invalida a trava.
  strcpy(gravado, "versao=1\nchave=ff\nnivel=1\navaliacao=1\nbloqueado=1\n");
  gpun_preferencia(0);
  assert(gpun_nivel() == 0 && !gpun_teste_decidido());
  puts("ok  legacy 43 -> 43 returns to 0; rejected trial retries next launch");

  // 9. Legacy that helps stays; a new start does not test 0 again.
  strcpy(gravado, "versao=1\nchave=0\nnivel=2\n");
  gpun_preferencia(0);
  rodar(8, 50, 40, 4, 1, 1);
  rodar(7, 25, 18, 4, 1, 1);
  assert(gpun_nivel() == 2 && gpun_teste_decidido());
  gpun_teste_reiniciar(); gpun_preferencia(0);
  assert(gpun_nivel() == 2 && !gpun_teste_decidido());
  rodar(8, 25, 18, 4, 1, 1);
  assert(gpun_nivel() == 2 && gpun_teste_decidido());
  // Resolution never overrides a fixed effects choice.
  gpun_preferencia(1);
  char salvo[sizeof gravado]; strcpy(salvo, gravado);
  gpun_forcar_720(); rodar(30, 100, 90, 4, 1, 1);
  assert(gpun_nivel() == 0 && !gpun_efeitos_automaticos() && !strcmp(salvo, gravado));
  puts("ok  proven legacy stays; 720p preserves manual effects choice");
  legadoInterrompido();
  referenciaAlternada();
  gpu1080(); combinations(); maliLight();
  upscaleEscolha();
  puts("gpunivel: tudo ok");
  return 0;
}
