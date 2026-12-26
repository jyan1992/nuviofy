// Bridge of the core to Android. See android.h.
#ifdef NV_ANDROID
#include "android.h"
#include "queda.h"
#include <SDL2/SDL.h>
#include <android/log.h>
#include <jni.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>
#include <android/api-level.h>

#define AND_TAG "nuvio"

static void interfaceBool(const char *nome, int ativa) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act;
  jclass cls;
  jmethodID metodo;
  if (!env) return;
  act = (jobject)SDL_AndroidGetActivity();
  if (!act) return;
  cls = (*env)->GetObjectClass(env, act);
  if (cls) {
    metodo = (*env)->GetMethodID(env, cls, nome, "(Z)V");
    if (metodo) (*env)->CallVoidMethod(env, act, metodo, ativa ? JNI_TRUE : JNI_FALSE);
    (*env)->DeleteLocalRef(env, cls);
  }
  if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
  (*env)->DeleteLocalRef(env, act);
}

void android_interface_modo(int mobile) { interfaceBool("interfaceModo", mobile); }
int android_interface_mobile_auto(void) {
  const char *modo = getenv("NUVIO_INTERFACE_AUTO");
  return modo && !strcmp(modo, "1");
}

void android_baixar_registro(const char *arquivo, const char *sucesso, const char *falha) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act;
  jclass cls;
  jstring ja = NULL, js = NULL, jf = NULL;
  if (!env) return;
  act = (jobject)SDL_AndroidGetActivity();
  if (!act) return;
  cls = (*env)->GetObjectClass(env, act);
  if (cls) {
    jmethodID m = (*env)->GetMethodID(env, cls, "baixarRegistro",
                                    "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");
    if (m) {
      ja = (*env)->NewStringUTF(env, arquivo ? arquivo : "");
      if (ja && !(*env)->ExceptionCheck(env)) js = (*env)->NewStringUTF(env, sucesso);
      if (js && !(*env)->ExceptionCheck(env)) jf = (*env)->NewStringUTF(env, falha);
      if (jf && !(*env)->ExceptionCheck(env)) (*env)->CallVoidMethod(env, act, m, ja, js, jf);
    }
  }
  if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
  if (ja) (*env)->DeleteLocalRef(env, ja);
  if (js) (*env)->DeleteLocalRef(env, js);
  if (jf) (*env)->DeleteLocalRef(env, jf);
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
}

JNIEXPORT void JNICALL
Java_casa_nuviofy_tv_NuvioActivity_nativeCheckpoint(JNIEnv *env, jobject act) {
  (void)env; (void)act;
  SDL_Event e = {0};
  e.type = SDL_APP_WILLENTERBACKGROUND;
  SDL_PushEvent(&e);
}

#ifdef NV_TOUCH_UI
static SDL_atomic_t toqueCancelEvento;

void android_player_tela_cheia(int ativa) { interfaceBool("orientarPlayer", ativa); }

int android_toque_cancelado(const SDL_Event *e) {
  int tipo = SDL_AtomicGet(&toqueCancelEvento);
  return tipo > 0 && e->type == (Uint32)tipo;
}

JNIEXPORT void JNICALL
Java_casa_nuviofy_tv_NuvioActivity_nativeToqueCancelou(JNIEnv *env, jobject act) {
  SDL_Event e;
  int tipo;
  (void)env; (void)act;
  if (!SDL_WasInit(SDL_INIT_EVENTS)) return;
  // Called only from the Android UI thread; the SDL thread only reads the type.
  tipo = SDL_AtomicGet(&toqueCancelEvento);
  if (!tipo) {
    Uint32 novo = SDL_RegisterEvents(1);
    tipo = novo == (Uint32)-1 ? -1 : (int)novo;
    SDL_AtomicSet(&toqueCancelEvento, tipo);
  }
  if (tipo <= 0) return;
  SDL_zero(e); e.type = (Uint32)tipo;
  SDL_PushEvent(&e);
}
#endif

// The model line that the .tpk host writes (tizen-tpk/Program.cs, LogaTv):
//   [tv] modelo=<modelo> host=<host> dotnet=<...> tela=<WxH>
// Here the "host" is Android and there is no .NET. NUVIO_TV_INFO comes from NuvioActivity:
//   "<MANUFACTURER> <MODEL>|<SDK_INT>|<RELEASE>|<versionName>"
// The screen does not exist yet at this point (SDL has not started); the `janela=` line of
// main.c already tells the drawable.
static void logaTv(void) {
  char info[256], *campo[4] = { "", "", "", "" }, *p = info;
  const char *e = getenv("NUVIO_TV_INFO");
  int n = 0;
  snprintf(info, sizeof info, "%s", e ? e : "");
  campo[n++] = p;
  while (*p && n < 4) { if (*p == '|') { *p = 0; campo[n++] = p + 1; } p++; }
  printf("[tv] modelo=%s host=android-%s dotnet=- tela=- sdk=%s app=%s\n",
         campo[0][0] ? campo[0] : "?", campo[2][0] ? campo[2] : "?",
         campo[1][0] ? campo[1] : "?", campo[3][0] ? campo[3] : "?");
  e = getenv("NUVIO_DECODERS");
  if (e && e[0]) printf("[tv] decoders de video: %s\n", e);
  // Reason for the death of the previous process (ApplicationExitInfo, NuvioActivity).
  e = getenv("NUVIO_SAIDA_ANTERIOR");
  if (e && e[0]) printf("[android] saida anterior: %s\n", e);
  // And, if it was a native crash on Android 12+, where: the tombstone summary, already in
  // "[queda] ..." lines (Tombstone.kt).
  e = getenv("NUVIO_QUEDA_ANDROID");
  if (e && e[0]) printf("%s\n", e);
  fflush(stdout);
}

// LOGCAT MIRROR. stdout and stderr (the same descriptor as the log file, see main.c) now go
// into a pipe; a thread reads the pipe and writes the same bytes to the file (descriptor
// saved beforehand) and, line by line, to logcat. The file stays whole: it is what the log
// panel and "Send log" read.
static int fdArquivo = -1, fdLeitura = -1;

static void *espelho(void *arg) {
  char buf[2048], linha[1100];
  size_t nl = 0;
  ssize_t n;
  (void)arg;
  while ((n = read(fdLeitura, buf, sizeof buf)) > 0) {
    ssize_t i;
    if (fdArquivo >= 0) {
      /* Keep a bounded current log even during days of idle diagnostics. */
      off_t at = lseek(fdArquivo, 0, SEEK_CUR);
      if (at >= 0 && at + n > (2L << 20)) {
        ftruncate(fdArquivo, 0); lseek(fdArquivo, 0, SEEK_SET);
      }
      ssize_t off = 0; while (off < n) { ssize_t w = write(fdArquivo, buf + off, (size_t)(n - off)); if (w <= 0) break; off += w; }
    }
    for (i = 0; i < n; i++) {
      if (buf[i] == '\n' || nl + 1 >= sizeof linha) {
        linha[nl] = 0;
        if (nl) __android_log_write(ANDROID_LOG_INFO, AND_TAG, linha);
        nl = 0;
        if (buf[i] != '\n') linha[nl++] = buf[i];
      } else linha[nl++] = buf[i];
    }
  }
  return NULL;
}

static void espelharNoLogcat(void) {
  int p[2];
  pthread_t t;
  fflush(stdout); fflush(stderr);
  if (pipe(p) != 0) return;
  fdArquivo = dup(STDOUT_FILENO);   // o arquivo de log (ou /dev/null)
  fdLeitura = p[0];
  if (pthread_create(&t, NULL, espelho, NULL) != 0) {
    close(p[0]); close(p[1]); if (fdArquivo >= 0) close(fdArquivo); fdArquivo = -1;
    return;
  }
  pthread_detach(t);
  dup2(p[1], STDOUT_FILENO);
  dup2(p[1], STDERR_FILENO);
  close(p[1]);
  setvbuf(stdout, NULL, _IOLBF, 0);
}

// NATIVE CRASH REPORTER for Android < 12 (#318, queda.h). Changhong AI PONT (Android 11,
// MStar): "crash-nativo status=11" on playback, and the log ends without saying where; the
// ApplicationExitInfo tombstone (Tombstone.kt) only exists from 12 onwards. On 12+ it stays
// off: the tombstone already says it, and that is better.
// In the handler, after the report: what is still in the mirror pipe goes to the log file
// (the last lines before the crash were lost there) and a line marks the moment.
// Only poll/read/write.
static void drenarNaQueda(void) {
  static char b[4096];
  static const char marca[] = "[queda] sinal fatal: relato gravado, sai no log da proxima abertura\n";
  int k;
  if (fdLeitura < 0 || fdArquivo < 0) return;
  for (k = 0; k < 64; k++) {
    struct pollfd p;
    ssize_t n, off = 0;
    p.fd = fdLeitura; p.events = POLLIN; p.revents = 0;
    if (poll(&p, 1, 0) <= 0 || !(p.revents & POLLIN)) break;
    n = read(fdLeitura, b, sizeof b);
    if (n <= 0) break;
    while (off < n) { ssize_t w = write(fdArquivo, b + off, (size_t)(n - off)); if (w <= 0) break; off += w; }
  }
  if (write(fdArquivo, marca, sizeof marca - 1) < 0) { /* no trace, that is all */ }
}

static void armarRelatorDeQueda(void) {
  const char *d = getenv("NUVIO_CACHE");
  char arq[600];
  int api = android_get_device_api_level();
  if (!d || !d[0]) return;
  snprintf(arq, sizeof arq, "%s/queda-nativa.txt", d);
  queda_relatar(arq);   // from the previous session, if it crashed with the reporter armed
  if (api > 0 && api < 31) {
    queda_armar_encadeado(arq, drenarNaQueda);
    printf("[queda] relator nativo armado (Android api %d, encadeado a ART/debuggerd)\n", api);
  }
  fflush(stdout);
}

void android_iniciar(void) {
  // Same stack for the threads created by SDL (SDL_CreateThread).
  SDL_SetHint(SDL_HINT_THREAD_STACK_SIZE, "8388608");
  __android_log_write(ANDROID_LOG_INFO, AND_TAG, "nucleo C iniciando");
  // Back arrives as SDLK_AC_BACK to the app; without this SDL closes the Activity.
  SDL_SetHint("SDL_ANDROID_TRAP_BACK_BUTTON", "1");
  espelharNoLogcat();
  logaTv();
  armarRelatorDeQueda();
}

// 4K SURFACE. The TCL Smart TV Pro (Android 14) has a 3840x2160 panel but puts the apps on a
// LOGICAL screen of 1920x1080 (`wm size` override): the UI of every app is drawn at 1080p
// and enlarged. The video plane does not go through this (the 4K of the movie comes out
// sharp). A surface with a fixed 3840x2160 buffer is composed by SurfaceFlinger in PHYSICAL
// space; if the TV's graphics plane accepts it, the UI comes out in real 4K. What the TV
// granted shows in the `janela=... drawable=...` line of main.c.
#include "androidcache.h"
void android_limpar_cache(void) {
  nv_android_cache_clear();
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  if (!env || !act) return;
  jclass cls = (*env)->GetObjectClass(env, act);
  jmethodID m = cls ? (*env)->GetMethodID(env, cls, "limparCache", "()V") : NULL;
  if (m) (*env)->CallVoidMethod(env, act, m);
  if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  if (fdArquivo >= 0) { ftruncate(fdArquivo, 0); lseek(fdArquivo, 0, SEEK_SET); }
}

int android_hdr_interface(int ativa) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  if (!env || !act) return 0;
  jclass cls = (*env)->GetObjectClass(env, act);
  jmethodID m = cls ? (*env)->GetMethodID(env, cls, "pedirHdrInterface", "(Z)Z") : NULL;
  int ok = m && (*env)->CallBooleanMethod(env, act, m, ativa ? JNI_TRUE : JNI_FALSE);
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); ok = 0; }
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  return ok;
}

int android_pedir_superficie(int w, int h) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  jclass cls;
  jmethodID m;
  int ok = 0;
  if (!env || !act) return 0;
  // Class via the Activity itself: FindClass from this thread (the SDL one) uses the system
  // loader and does not find the app's class.
  cls = (*env)->GetObjectClass(env, act);
  m = cls ? (*env)->GetMethodID(env, cls, "pedirSuperficie", "(II)Z") : NULL;
  if (m) ok = (*env)->CallBooleanMethod(env, act, m, (jint)w, (jint)h) ? 1 : 0;
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); ok = 0; }
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  printf("[4k] android: superficie %dx%d %s\n", w, h, ok ? "concedida" : "NAO veio (segue o tamanho da tela)");
  fflush(stdout);
  return ok;
}

int android_preparar_apk(const char *caminho) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  if (!env || !act || !caminho) return 0;
  jclass cls = (*env)->GetObjectClass(env, act);
  jmethodID m = cls ? (*env)->GetMethodID(env, cls, "prepararApk", "(Ljava/lang/String;)Z") : NULL;
  jstring js = (*env)->NewStringUTF(env, caminho);
  int ok = m && js && (*env)->CallBooleanMethod(env, act, m, js);
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); ok = 0; }
  if (js) (*env)->DeleteLocalRef(env, js);
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  return ok;
}

int android_instalar_apk(const char *caminho) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  jclass cls;
  jmethodID m;
  jstring js;
  int r = 0;
  if (!env || !act || !caminho) return 0;
  cls = (*env)->GetObjectClass(env, act);
  m = cls ? (*env)->GetMethodID(env, cls, "instalarApk", "(Ljava/lang/String;)I") : NULL;
  js = (*env)->NewStringUTF(env, caminho);
  if (m && js) r = (int)(*env)->CallIntMethod(env, act, m, js);
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); r = 0; }
  if (js) (*env)->DeleteLocalRef(env, js);
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  printf("[atualizacao] android: instalador %s\n", r == 1 ? "aberto" : r == 2 ? "pede permissao" : "falhou");
  fflush(stdout);
  return r;
}

// SYSTEM TEXT (sistexto.h): system keyboard and voice. Everything is called from the SDL
// thread; NuvioActivity does the work on the UI thread and returns what happened in a queue
// of strings that android_st_evento drains.
static int chamaBool(const char *nome, const char *assin, const char *s, int i, int temInt) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  jclass cls;
  jmethodID m;
  jstring js = NULL;
  int ok = 0;
  if (!env || !act) return 0;
  cls = (*env)->GetObjectClass(env, act);
  m = cls ? (*env)->GetMethodID(env, cls, nome, assin) : NULL;
  if (s) js = (*env)->NewStringUTF(env, s);
  if (m) {
    if (s && temInt) ok = (*env)->CallBooleanMethod(env, act, m, js, (jint)i) ? 1 : 0;
    else if (s) ok = (*env)->CallBooleanMethod(env, act, m, js) ? 1 : 0;
    else ok = (*env)->CallBooleanMethod(env, act, m) ? 1 : 0;
  }
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); ok = 0; }
  if (js) (*env)->DeleteLocalRef(env, js);
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  return ok;
}

// Casa (18/12/2026): GitHub #13, see NuvioActivity.reabrirContextoPerdido.
void android_reabrir_processo(void) { chamaBool("reabrirContextoPerdido", "()Z", NULL, 0, 0); }

int android_st_teclado(const char *inicial, int max) {
  return chamaBool("abrirTeclado", "(Ljava/lang/String;I)Z", inicial ? inicial : "", max, 1);
}
int android_st_ditar(const char *idioma) {
  return chamaBool("ditar", "(Ljava/lang/String;)Z", idioma ? idioma : "", 0, 0);
}
void android_st_fechar(void) { chamaBool("fecharEntrada", "()Z", NULL, 0, 0); }

int android_st_evento(char *dst, size_t n) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  jclass cls;
  jmethodID m;
  jstring js = NULL;
  int r = 0;
  if (n) dst[0] = 0;
  if (!env || !act) return 0;
  cls = (*env)->GetObjectClass(env, act);
  m = cls ? (*env)->GetMethodID(env, cls, "proximoEvento", "()Ljava/lang/String;") : NULL;
  if (m) js = (jstring)(*env)->CallObjectMethod(env, act, m);
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); js = NULL; }
  if (js) {
    const char *c = (*env)->GetStringUTFChars(env, js, NULL);
    if (c) { snprintf(dst, n, "%s", c); r = 1; (*env)->ReleaseStringUTFChars(env, js, c); }
    (*env)->DeleteLocalRef(env, js);
  }
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  return r;
}

int android_volumes_externos(char *dst, size_t n) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  jclass cls;
  jmethodID m;
  jstring js = NULL;
  int r = 0;
  if (n) dst[0] = 0;
  if (!env || !act) return 0;
  cls = (*env)->GetObjectClass(env, act);
  m = cls ? (*env)->GetMethodID(env, cls, "volumesExternos", "()Ljava/lang/String;") : NULL;
  if (m) js = (jstring)(*env)->CallObjectMethod(env, act, m);
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); js = NULL; }
  if (js) {
    const char *c = (*env)->GetStringUTFChars(env, js, NULL);
    if (c) { snprintf(dst, n, "%s", c); r = 1; (*env)->ReleaseStringUTFChars(env, js, c); }
    (*env)->DeleteLocalRef(env, js);
  }
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  return r;
}

int android_importar_fonte(int slot) {
  (void)slot; /* selection ownership stays in the native UI */
  return chamaBool("importarFonte", "()Z", NULL, 0, 0);
}

int android_fonte_evento(char *dst, size_t n) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  jclass cls;
  jmethodID m;
  jstring js = NULL;
  int r = 0;
  if (n) dst[0] = 0;
  if (!env || !act) return 0;
  cls = (*env)->GetObjectClass(env, act);
  m = cls ? (*env)->GetMethodID(env, cls, "proximaFonteImportada", "()Ljava/lang/String;") : NULL;
  if (m) js = (jstring)(*env)->CallObjectMethod(env, act, m);
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); js = NULL; }
  if (js) {
    const char *c = (*env)->GetStringUTFChars(env, js, NULL);
    if (c) { snprintf(dst, n, "%s", c); r = 1; (*env)->ReleaseStringUTFChars(env, js, c); }
    (*env)->DeleteLocalRef(env, js);
  }
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  return r;
}

// Activity method with up to two texts; returns the jobject/value by type.
static jmethodID metodo(JNIEnv *env, jobject act, jclass *cls, const char *nome, const char *assin) {
  *cls = (*env)->GetObjectClass(env, act);
  return *cls ? (*env)->GetMethodID(env, *cls, nome, assin) : NULL;
}

char *android_listar_apps(void) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  jclass cls = NULL;
  jmethodID m;
  char *r = NULL;
  if (!env || !act) return NULL;
  m = metodo(env, act, &cls, "listarApps", "()Ljava/lang/String;");
  if (m) {
    jstring js = (jstring)(*env)->CallObjectMethod(env, act, m);
    if (!(*env)->ExceptionCheck(env) && js) {
      const char *c = (*env)->GetStringUTFChars(env, js, NULL);
      if (c) { r = strdup(c); (*env)->ReleaseStringUTFChars(env, js, c); }
    }
    if (js) (*env)->DeleteLocalRef(env, js);
  }
  if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  return r;
}

static int chamarBool(const char *nome, const char *assin, const char *a, const char *b) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  jclass cls = NULL;
  jmethodID m;
  jstring ja = NULL, jb = NULL;
  int ok = 0;
  if (!env || !act) return 0;
  m = metodo(env, act, &cls, nome, assin);
  if (m && !(*env)->ExceptionCheck(env)) {
    ja = (*env)->NewStringUTF(env, a ? a : "");
    if (ja && !(*env)->ExceptionCheck(env) && b) jb = (*env)->NewStringUTF(env, b);
    if (ja && (!b || jb) && !(*env)->ExceptionCheck(env))
      ok = (b ? (*env)->CallBooleanMethod(env, act, m, ja, jb)
              : (*env)->CallBooleanMethod(env, act, m, ja)) ? 1 : 0;
  }
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); ok = 0; }
  if (ja) (*env)->DeleteLocalRef(env, ja);
  if (jb) (*env)->DeleteLocalRef(env, jb);
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  return ok;
}
int android_abrir_app(const char *pacote) {
  return chamarBool("abrirApp", "(Ljava/lang/String;)Z", pacote, NULL);
}
int android_abrir_externo(const char *url, const char *titulo, const char *pacote) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  jclass cls = NULL;
  jmethodID m;
  jstring js[3] = { NULL, NULL, NULL };
  int ok = 0, i;
  const char *a[3] = { url, titulo ? titulo : "", pacote ? pacote : "" };
  if (!env || !act) return 0;
  m = metodo(env, act, &cls, "abrirExterno", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Z");
  if (m && !(*env)->ExceptionCheck(env)) {
    for (i = 0; i < 3; i++) js[i] = (*env)->NewStringUTF(env, a[i]);
    if (js[0] && js[1] && js[2] && !(*env)->ExceptionCheck(env))
      ok = (*env)->CallBooleanMethod(env, act, m, js[0], js[1], js[2]) ? 1 : 0;
  }
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); ok = 0; }
  for (i = 0; i < 3; i++) if (js[i]) (*env)->DeleteLocalRef(env, js[i]);
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  return ok;
}
// Players de video instalados: "pacote\tnome" por linha (NuvioActivity.listarPlayers).
char *android_listar_players(void) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  jclass cls = NULL;
  jmethodID m;
  char *r = NULL;
  if (!env || !act) return NULL;
  m = metodo(env, act, &cls, "listarPlayers", "()Ljava/lang/String;");
  if (m) {
    jstring js = (jstring)(*env)->CallObjectMethod(env, act, m);
    if (!(*env)->ExceptionCheck(env) && js) {
      const char *c = (*env)->GetStringUTFChars(env, js, NULL);
      if (c) { r = strdup(c); (*env)->ReleaseStringUTFChars(env, js, c); }
    }
    if (js) (*env)->DeleteLocalRef(env, js);
  }
  if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  return r;
}
int android_abrir_loja(const char *pacote, const char *nome) {
  return chamarBool("abrirLoja", "(Ljava/lang/String;Ljava/lang/String;)Z", pacote, nome ? nome : "");
}

// Ver android.h. A resposta vem como byte[]: 4 bytes de status (big-endian) e
// 4 bytes de Retry-After em segundos e o corpo; status 0 = falha de transporte.
char *android_http(const char *verbo, const char *url, const char *cabs,
                   const char *corpo, int prazoMs, int *status, int *retryAfter, long *n,
                   char *erro, size_t nErro) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = env ? (jobject)SDL_AndroidGetActivity() : NULL;
  jclass cls = NULL;
  jmethodID m;
  jstring jm = NULL, ju = NULL, jc = NULL;
  jbyteArray jcorpo = NULL, jr = NULL;
  char *r = NULL;
  if (status) *status = 0;
  if (n) *n = 0;
  if (retryAfter) *retryAfter = 0;
  if (erro && nErro) snprintf(erro, nErro, "jni indisponivel");
  if (!env || !act) return NULL;
  m = metodo(env, act, &cls, "httpPedir", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;[BI)[B");
  if (m && !(*env)->ExceptionCheck(env)) {
    jm = (*env)->NewStringUTF(env, verbo ? verbo : "GET");
    ju = (*env)->NewStringUTF(env, url ? url : "");
    jc = (*env)->NewStringUTF(env, cabs ? cabs : "");
    if (corpo) {
      jsize k = (jsize)strlen(corpo);
      jcorpo = (*env)->NewByteArray(env, k);
      if (jcorpo) (*env)->SetByteArrayRegion(env, jcorpo, 0, k, (const jbyte *)corpo);
    }
    if (jm && ju && jc && (!corpo || jcorpo) && !(*env)->ExceptionCheck(env))
      jr = (jbyteArray)(*env)->CallObjectMethod(env, act, m, jm, ju, jc, jcorpo, (jint)prazoMs);
  }
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); jr = NULL; }
  if (jr) {
    jsize k = (*env)->GetArrayLength(env, jr);
    if (k >= 8) {
      unsigned char s4[8];
      int st;
      (*env)->GetByteArrayRegion(env, jr, 0, 8, (jbyte *)s4);
      st = (s4[0] << 24) | (s4[1] << 16) | (s4[2] << 8) | s4[3];
      r = (char *)malloc((size_t)(k - 8) + 1);
      if (r) {
        (*env)->GetByteArrayRegion(env, jr, 8, k - 8, (jbyte *)r);
        r[k - 8] = 0;
        if (st <= 0) {   // falha: o corpo e o motivo
          if (erro && nErro) snprintf(erro, nErro, "%s", r);
          free(r); r = NULL;
        } else {
          if (status) *status = st;
          if (retryAfter) *retryAfter = (s4[4] << 24) | (s4[5] << 16) | (s4[6] << 8) | s4[7];
          if (n) *n = (long)(k - 8);
        }
      }
    }
    (*env)->DeleteLocalRef(env, jr);
  }
  if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
  if (jm) (*env)->DeleteLocalRef(env, jm);
  if (ju) (*env)->DeleteLocalRef(env, ju);
  if (jc) (*env)->DeleteLocalRef(env, jc);
  if (jcorpo) (*env)->DeleteLocalRef(env, jcorpo);
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  return r;
}

// THREAD STACK. Bionic gives ~1 MB to a pthread created without attributes; the glibc of LG
// and Tizen gives 8 MB, and the core was written counting on that (arrays of CatItem,
// DiagAddon, VazCand... on the stack of the discovery and diagnostic threads). CMake links
// with --wrap=pthread_create: only the calls from this library go through here. Whoever
// already asks for a size (descoberta.c, mapa.c) stays as it is.
#define AND_PILHA_FIO (8u << 20)
int __real_pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*f)(void *), void *arg);
int __wrap_pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*f)(void *), void *arg) {
  pthread_attr_t at;
  int r;
  if (a) return __real_pthread_create(t, a, f, arg);
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, AND_PILHA_FIO);
  r = __real_pthread_create(t, &at, f, arg);
  pthread_attr_destroy(&at);
  return r;
}

// START-UP WATCHDOG (#266). Android 11 TVs (TCL 43P745, Shield, a box) stay with a black
// screen when opened, and without login no log reaches D1. NuvioActivity (ArranqueVigia.kt)
// reads from here, from the UI thread, which stage main() is in and how many frames have
// come out: with no frame in N s, or with the loop stopped, it shows an Android screen
// (dialog) with the stage, the end of the log, the log submission without an account and the
// exit. Written only by the SDL thread.
static const char *volatile etapaAtual = "main";
static volatile long long quadrosFeitos;

void android_etapa(const char *nome) {
  if (nome) __atomic_store_n(&etapaAtual, nome, __ATOMIC_RELEASE);
}
void android_quadro(void) { __atomic_add_fetch(&quadrosFeitos, 1, __ATOMIC_RELAXED); }

JNIEXPORT jstring JNICALL
Java_casa_nuviofy_tv_NuvioActivity_nativeEtapa(JNIEnv *env, jobject act) {
  (void)act;
  return (*env)->NewStringUTF(env, __atomic_load_n(&etapaAtual, __ATOMIC_ACQUIRE));
}
JNIEXPORT jlong JNICALL
Java_casa_nuviofy_tv_NuvioActivity_nativeQuadros(JNIEnv *env, jobject act) {
  (void)env; (void)act;
  return (jlong)__atomic_load_n(&quadrosFeitos, __ATOMIC_RELAXED);
}
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif
// Base of the log-submission worker (env.sh), for sending the log without an account.
JNIEXPORT jstring JNICALL
Java_casa_nuviofy_tv_NuvioActivity_nativeRecUrl(JNIEnv *env, jobject act) {
  (void)act;
  return (*env)->NewStringUTF(env, NV_REC_URL);
}

#endif

