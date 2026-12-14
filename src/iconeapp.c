// App icon for supporters. See iconeapp.h.
#include "iconeapp.h"
#include "iconeapp_arte.h"
#include "ajustes.h"
#include "dados.h"
#include "tex_cache.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef NV_ANDROID
#include <SDL2/SDL.h>
#include <jni.h>
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

// The ORDER IS THE GALLERY's and the INDEX recorded in ajustes.txt (iconeAppLocal):
// only append at the end. It matches V_ICONE_APP (ajustes.c), the LISTA in
// tools/icones-app.sh and the aliases in AndroidManifest.xml.
static const char *ID[ICONEAPP_N] = {
  "original", "fenix", "nverde", "tvlaranja", "npixel",
  "tricolor", "arco", "tvviva", "cluberetro", "arcaden",
};

static char dirArteIc[512] = ".";
static char caminhos[ICONEAPP_N][600];
static int  apoiadorLido = -1;

int apoiador_ativo(void) {
  const char *e;
  char *s;
#ifdef NV_NUVIOFY
  // Casa (2026-12-14): Nuviofy ships only the original icon (the nine alternative launcher
  // aliases and their art were removed from the package), so the supporter gate stays closed:
  // no gallery in Settings, iconeapp_atual() is always 0 and the launcher is never asked for
  // an alias that does not exist, whatever NUVIO_APOIADOR or apoiador.txt say.
  return 0;
#endif
  if (apoiadorLido >= 0) return apoiadorLido;
  // The REAL GATE (Patreon, account) comes in HERE and only here. Today: nobody, unless the
  // owner forces it to see the gallery.
  e = getenv("NUVIO_APOIADOR");
  if (e && e[0] == '1') return apoiadorLido = 1;
  // With no data folder yet, the answer is not stored: ask again later.
  if (!dados_dir() || !dados_dir()[0]) return 0;
  s = dados_ler("apoiador.txt");
  apoiadorLido = (s && s[0] == '1');
  free(s);
  if (apoiadorLido) { printf("[app-icon] supporter enabled through local override\n"); fflush(stdout); }
  return apoiadorLido;
}
void apoiador_reler(void) { apoiadorLido = -1; }

void iconeapp_iniciar(const char *dirArte) {
  snprintf(dirArteIc, sizeof dirArteIc, "%s", dirArte && dirArte[0] ? dirArte : ".");
  memset(caminhos, 0, sizeof caminhos);
}

int iconeapp_atual(void) {
  int v = ajustes_icone_app();
  if (!apoiador_ativo() || v < 0 || v >= ICONEAPP_N) return 0;
  return v;
}

const char *iconeapp_id(int i) {
  return (i >= 0 && i < ICONEAPP_N) ? ID[i] : "";
}

const char *iconeapp_caminho(int i) {
  // One buffer per icon: the gallery asks for the ten in the same frame, and tex_cache keeps
  // the pointer only during the call, but this way nobody depends on that.
  if (i < 0 || i >= ICONEAPP_N) return "";
  if (!caminhos[i][0]) snprintf(caminhos[i], sizeof caminhos[i], "%s/icones-app/%s.png", dirArteIc, ID[i]);
  return caminhos[i];
}

int iconeapp_desenhar(int i, GfxRect r, int ladrilho, float alpha) {
  GLuint t;
  if (i < 0 || i >= ICONEAPP_N || alpha <= 0.004f) return 0;
  // The same background as the original icon (13,16,30) and the same tile radius that the
  // TV gives a square icon in the app grid.
  if (ladrilho) gfx_cor(r, 0.22f, 13.0f/255.0f, 16.0f/255.0f, 30.0f/255.0f, alpha);
  t = tex_obter_larg(iconeapp_caminho(i), r.w);
  if (!t) return 0;
  // GFX_TEXTO: RGB e ALPHA da textura (a marca e recortada); o GFX_SNAP
  // ignoraria o alpha e pintaria o quadrado inteiro.
  gfx_rect(r, t, GFX_TEXTO, 0, 0, 0, 0.0f, 1, 1, 1, alpha);
  return 1;
}

int iconeapp_marca(GfxRect r, float alpha) {
  int i = iconeapp_atual();
  if (i == 0) return 0;
  return iconeapp_desenhar(i, r, 0, alpha);
}

// Re-apply when the bundled art of the icon in force differs from the one last
// applied ("id:hash" in iconeapp-arte.txt). A new APK/package ships the new art
// by itself; this covers installs that only copy files and the wasm splash.
const char *iconeapp_arte_atual(int i) {
  static char b[48];
  snprintf(b, sizeof b, "%s:%s", ID[i], ARTE_HASH[i]);
  return b;
}
int iconeapp_arte_mudou(int i, const char *gravado) {
  if (i < 0 || i >= ICONEAPP_N) return 0;
  return !gravado || strcmp(gravado, iconeapp_arte_atual(i)) != 0;
}

#ifdef NV_ANDROID
// NuvioActivity.trocarIcone(id): schedules the swap of the launcher's <activity-alias> for
// when the app leaves the foreground (see the note there: switching right away closes the
// task, measured on the emulator). 0 = it already was, 2 = scheduled, -1 = failed.
static void androidTrocar(const char *id) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject act = (jobject)SDL_AndroidGetActivity();
  jclass cls;
  jmethodID m;
  jstring js;
  int r = -1;
  if (!env || !act) return;
  cls = (*env)->GetObjectClass(env, act);
  m = cls ? (*env)->GetMethodID(env, cls, "trocarIcone", "(Ljava/lang/String;)I") : NULL;
  js = (*env)->NewStringUTF(env, id);
  if (m && js) r = (int)(*env)->CallIntMethod(env, act, m, js);
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); r = -1; }
  if (js) (*env)->DeleteLocalRef(env, js);
  if (cls) (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  if (r != 0)
    printf("[app-icon] launcher: %s -> %s\n", id, r == 2 ? "scheduled for app exit" : "failed");
  fflush(stdout);
}
#endif

void iconeapp_aplicar_plataforma(void) {
  int i = iconeapp_atual();
  const char *id = iconeapp_id(i);
#ifdef NV_ANDROID
  androidTrocar(id);
#elif defined(__EMSCRIPTEN__)
  // Opening the .wgt is HTML and runs BEFORE the wasm: it only reads what was stored.
  MAIN_THREAD_ASYNC_EM_ASM({
    try {
      var v = UTF8ToString($0);
      if (v === 'original') localStorage.removeItem('nuvio-icone');
      else localStorage.setItem('nuvio-icone', v);
    } catch (e) {}
  }, id);
#else
  (void)id;
#endif
  if (dados_dir() && dados_dir()[0]) dados_gravar("iconeapp-arte.txt", iconeapp_arte_atual(i));
}
