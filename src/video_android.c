// Android TV player. Media3 ExoPlayer (NvPlayer.kt) is what plays, on a
// SurfaceView BEHIND the app's SDLSurface; here only the state that the rest of the
// app reads (video.h) and the calls to Kotlin through JNI live. Same design as
// video_tpk.c (.NET host): Kotlin reports what happens through the natives
// Java_casa_nuviofy_tv_NvPlayer_* from any thread, the app reads the state
// on its own thread; that is why the fields are volatile and nothing here blocks.
//
// DIFFERENCES FROM THE .tpk
//  * Source crop of truth (video_recorte_fonte = 1): Kotlin positions the
//    SurfaceView by layout, so a rectangle LARGER than the screen with a
//    NEGATIVE origin is valid and the parent crops the excess. On Tizen 9 the ROI outside the
//    panel erased the plane (#188/#195); here that limit does not exist.
//  * The hole only opens with an image: video_pronto() only becomes 1 after event 8
//    (onRenderedFirstFrame). player.c already opens the hole when player_com_video()
//    (comVideo && video_pronto()) and needs no change. With no frame at all
//    (audio only) the hole opens 3 s after playback starts, as the .tpk does.
//  * HDR/Dolby Vision/Atmos comes from the Format of the tracks (nativeHdr).
//  * Audio without a decoder: event 9 (extension of the contract), not an error.
//
// Tracks: Kotlin sends the list after the player knows them (nativeFaixa and
// nativeFaixasFim) and the app chooses through escolher(tipo, idx). EMBEDDED text subtitles:
// Kotlin delivers the cues (nativeLegenda) and the app draws them. EXTERNAL subtitles
// (OpenSubtitles/addon) do not pass through here at all: legenda.c downloads and draws them.
//
// TODO: ASS with libass (NV_ASS_LIBASS is not defined in this phase, so the
// MKV probe stays "no probe", as in the .tpk); MKV chapters for
// video_creditos; fine passthrough of AC3/EAC3 through AudioCapabilities.
#ifdef NV_ANDROID
#include <sys/system_properties.h>   // Casa (2026-12-18): B13 test hook
#include "marco.h"
#include "streams.h"
#include "video.h"
#include "mediaurl.h"
#include "ajustes.h"
#include "xtream.h"
#include "capmkv.h"
#include "audioinfo.h"
#include "video_reconexao.h"
#include "idioma.h"
#include "linguas.h"
#include "audioescolha.h"
#include "streamfitpassiva.h"
#include "audsync.h"
#include "cacheboost.h"
#include "tex_cache.h"
#include "velocidade.h"
#include "redefit.h"
#include "imgsub.h"
#include "mkvass.h"  // Casa (2026-12-17): mkvass_freio_externo
#include "player.h"   // Casa (2026-12-15): player_eh_canal, for the live channel display mode
#include <SDL2/SDL.h>
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#include <stdint.h>
#include <pthread.h>

// --- ponte JNI ---------------------------------------------------------------
#define NV_CLASSE "casa/nuviofy/tv/NvPlayer"

static jclass    gCls;      // GlobalRef: FindClass on an SDL thread does not find the app's class
static jmethodID mAbrir, mParar, mPausar, mBuscar, mVolume, mJanela, mEscolher;
static jmethodID mAbrirPosicao, mJanelaPronta, mLimitedConnections;
// 2.0.3 (optional): abrirRetomada(url, cab, inicioMs, fracao, geracao). Only the
// known percentage (account resume, no local record): Kotlin applies
// fracao/10000 of the CONTAINER's duration before the first frame.
static jmethodID mAbrirRetomada;
static jmethodID mPreparar, mPrepararProximo, mPrepararEstado, mCancelarPreparo, mAbrirPreparada;
static jmethodID mPararMantendoPreparo;
static unsigned preparoAdotar;
// F07 (optional, like abrirPosicao): cache(mb) and ganho(pct). A shell without
// them simply has no seek cache and no boost.
static jmethodID mCache, mGanho, mBuffer, mKbps;
// Warm resume (#492, optional too): titulo(id) and descartarGuardado().
static jmethodID mRetida, mTrailer, mTitulo, mDescartar, mMorno, mQuadro;
static jmethodID mQuadroPausa;   // Casa (2026-12-18): paused frame for the glass (pausavidro.c)
static jmethodID mCanal;   // Casa (2026-12-15): NvPlayer.canal, optional
// #202 (optional, like the ones above): velocidade(centesimos). A shell without it =
// no speed line.
static jmethodID mVelocidade;
static jmethodID mAudioAtraso;   // Casa: sincronia do audio (opcional)
static jmethodID mInfoTaxas;     // Casa (2026-12-15): fps and refresh for the stats panel (optional)
static jmethodID mRepreparar;    // Casa (2026-12-14): same player, same picture, load again (optional)

static int resolverMetodos(JNIEnv *env) {
  mAbrir    = (*env)->GetStaticMethodID(env, gCls, "abrir", "(Ljava/lang/String;Ljava/lang/String;)V");
  mParar    = (*env)->GetStaticMethodID(env, gCls, "parar", "()V");
  mPausar   = (*env)->GetStaticMethodID(env, gCls, "pausar", "(I)V");
  mBuscar   = (*env)->GetStaticMethodID(env, gCls, "buscar", "(I)V");
  mVolume   = (*env)->GetStaticMethodID(env, gCls, "volume", "(I)V");
  mJanela   = (*env)->GetStaticMethodID(env, gCls, "janela", "(IIIII)V");
  mJanelaPronta = (*env)->GetStaticMethodID(env, gCls, "janelaPronta", "()Z");
  mEscolher = (*env)->GetStaticMethodID(env, gCls, "escolher", "(II)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return 0; }
  mLimitedConnections = (*env)->GetStaticMethodID(env, gCls, "limitedConnections", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mLimitedConnections = NULL; }
  // Optional: an earlier shell still opens normally and receives the seek
  // after the duration. The absence of this method does not bring down the whole bridge.
  mAbrirPosicao = (*env)->GetStaticMethodID(env, gCls, "abrirPosicao", "(Ljava/lang/String;Ljava/lang/String;II)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mAbrirPosicao = NULL; }
  mAbrirRetomada = (*env)->GetStaticMethodID(env, gCls, "abrirRetomada", "(Ljava/lang/String;Ljava/lang/String;III)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mAbrirRetomada = NULL; }
  mCache = (*env)->GetStaticMethodID(env, gCls, "cache", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mCache = NULL; }
  mTrailer = (*env)->GetStaticMethodID(env, gCls, "trailer", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mTrailer = NULL; }
  // Casa (2026-12-15): live channels at 25/50 fps ask the TV for 50 Hz (NvPlayer.canal50); optional.
  mCanal = (*env)->GetStaticMethodID(env, gCls, "canal", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mCanal = NULL; }
  mRetida = (*env)->GetStaticMethodID(env, gCls, "retida", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mRetida = NULL; }
  mTitulo = (*env)->GetStaticMethodID(env, gCls, "cacheTitle", "(Ljava/lang/String;)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mTitulo = NULL; }
  mDescartar = (*env)->GetStaticMethodID(env, gCls, "descartarGuardado", "()V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mDescartar = NULL; }
  mMorno = (*env)->GetStaticMethodID(env, gCls, "morno", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mMorno = NULL; }
  mInfoTaxas = (*env)->GetStaticMethodID(env, gCls, "infoTaxas", "(I)I");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mInfoTaxas = NULL; }
  mQuadro = (*env)->GetStaticMethodID(env, gCls, "quadro", "(I)I");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mQuadro = NULL; }
  mQuadroPausa = (*env)->GetStaticMethodID(env, gCls, "quadroPausa", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mQuadroPausa = NULL; }
  mBuffer = (*env)->GetStaticMethodID(env, gCls, "buffer", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mBuffer = NULL; }
  mKbps = (*env)->GetStaticMethodID(env, gCls, "kbps", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mKbps = NULL; }
  mGanho = (*env)->GetStaticMethodID(env, gCls, "ganho", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mGanho = NULL; }
  mVelocidade = (*env)->GetStaticMethodID(env, gCls, "velocidade", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mVelocidade = NULL; }
  mAudioAtraso = (*env)->GetStaticMethodID(env, gCls, "audioAtraso", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mAudioAtraso = NULL; }
  mRepreparar = (*env)->GetStaticMethodID(env, gCls, "repreparar", "()V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mRepreparar = NULL; }
  mPreparar = (*env)->GetStaticMethodID(env, gCls, "preparar", "(Ljava/lang/String;Ljava/lang/String;IIIIILjava/lang/String;I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mPreparar = NULL; }
  mPrepararProximo = (*env)->GetStaticMethodID(env, gCls, "prepararProximo", "(Ljava/lang/String;Ljava/lang/String;IIIIILjava/lang/String;I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mPrepararProximo = NULL; }
  mPrepararEstado = (*env)->GetStaticMethodID(env, gCls, "prepararEstado", "(I)I");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mPrepararEstado = NULL; }
  mCancelarPreparo = (*env)->GetStaticMethodID(env, gCls, "cancelarPreparo", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mCancelarPreparo = NULL; }
  mAbrirPreparada = (*env)->GetStaticMethodID(env, gCls, "abrirPreparada", "(Ljava/lang/String;Ljava/lang/String;IIIILjava/lang/String;)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mAbrirPreparada = NULL; }
  mPararMantendoPreparo = (*env)->GetStaticMethodID(env, gCls, "pararMantendoPreparo", "(I)V");
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mPararMantendoPreparo = NULL; }
  return mAbrir && mParar && mPausar && mBuscar && mVolume && mJanela && mEscolher;
}

// Called by Kotlin (NvPlayer.iniciar), on the main thread, which sees the
// app's class. Stores the class and the jmethodIDs for the SDL threads to use later.
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeIniciar(JNIEnv *env, jclass cls) {
  if (!gCls) gCls = (*env)->NewGlobalRef(env, cls);
  if (!resolverMetodos(env)) { gCls = NULL; printf("[video] android: metodos do NvPlayer nao achados\n"); }
  else printf("[video] android: ponte do NvPlayer pronta\n");
  fflush(stdout);
}

// --- F06: PCM of the audio playing (AudioSyncTap.kt) -----------------------------
// The tap only exists in a shell that announces it: the first nativeAudioEstado
// registers the backend. Old shell = a platform without PCM (the setting says so).
static void ligarTap(int on);
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeAudioEstado(JNIEnv *env, jclass cls, jint fmt) {
  static int registrado;
  (void)env; (void)cls;
  if (!registrado) { registrado = 1; audsync_backend(ligarTap); }
  audsync_formato((int)fmt);
  // F07: the same sink-input format decides the boost. AudioSyncTap FMT_*
  // (0 none, 1 PCM, 2 bitstream) maps 1:1 to CB_GANHO_* (unknown, PCM,
  // passthrough): with bitstream the gain processor never sees samples.
  { static int ultimoGanho = -1;
    int g = fmt == 1 ? CB_GANHO_PCM : fmt == 2 ? CB_GANHO_PASSTHROUGH : CB_GANHO_DESCONHECIDO;
    cacheboost_ganho_relato(g);
    if (g != ultimoGanho && g != CB_GANHO_DESCONHECIDO) {
      printf("[video] android audio: %s\n", g == CB_GANHO_PASSTHROUGH ? "passthrough (sem reforco)" : "PCM (reforco disponivel)");
      fflush(stdout);
    }
    ultimoGanho = g; }
}
// ExoPlayer's playback thread. Copies to the stack and delivers to the bounded
// ring of audsync.c: no allocation, never waits for the analyzer.
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeAudioPcm(JNIEnv *env, jclass cls, jshortArray pcm, jint n, jlong ptsUs) {
  jshort b[2048];
  (void)cls;
  if (!pcm || n <= 0 || n > (jint)(sizeof b / sizeof *b)) return;
  (*env)->GetShortArrayRegion(env, pcm, 0, n, b);
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return; }
  audsync_pcm((const int16_t *)b, (int)n, (int64_t)ptsUs);
}

// Plan B if Kotlin did not call nativeIniciar before the first use (library
// loaded after iniciar): the Activity's ClassLoader can see the class.
static int garantirPonte(JNIEnv *env) {
  jobject act;
  jclass cAct, cLoader, achada;
  jmethodID mGet, mLoad;
  jobject loader;
  jstring nome;
  if (gCls) return 1;
  act = (jobject)SDL_AndroidGetActivity();
  if (!act) return 0;
  cAct = (*env)->GetObjectClass(env, act);
  mGet = (*env)->GetMethodID(env, cAct, "getClassLoader", "()Ljava/lang/ClassLoader;");
  loader = mGet ? (*env)->CallObjectMethod(env, act, mGet) : NULL;
  cLoader = loader ? (*env)->GetObjectClass(env, loader) : NULL;
  mLoad = cLoader ? (*env)->GetMethodID(env, cLoader, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;") : NULL;
  nome = (*env)->NewStringUTF(env, "casa.nuviofy.tv.NvPlayer");
  achada = (mLoad && nome) ? (jclass)(*env)->CallObjectMethod(env, loader, mLoad, nome) : NULL;
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); achada = NULL; }
  if (achada) { gCls = (*env)->NewGlobalRef(env, achada); if (!resolverMetodos(env)) gCls = NULL; }
  if (nome) (*env)->DeleteLocalRef(env, nome);
  if (achada) (*env)->DeleteLocalRef(env, achada);
  if (cLoader) (*env)->DeleteLocalRef(env, cLoader);
  if (loader) (*env)->DeleteLocalRef(env, loader);
  (*env)->DeleteLocalRef(env, cAct);
  (*env)->DeleteLocalRef(env, act);
  return gCls != NULL;
}

// UTF-8 -> jstring (UTF-16). The JNI NewStringUTF is MODIFIED UTF-8 and gets
// everything outside the BMP wrong; headers and URLs rarely go there, but the cost is
// small.
static jstring paraJString(JNIEnv *env, const char *s) {
  jchar buf[NV_MEDIA_URL_MAX];
  int n = 0;
  const unsigned char *p = (const unsigned char *)(s ? s : "");
  while (*p && n < NV_MEDIA_URL_MAX - 2) {
    unsigned c = *p++, extra = 0;
    if (c >= 0xF0) { c &= 0x07; extra = 3; }
    else if (c >= 0xE0) { c &= 0x0F; extra = 2; }
    else if (c >= 0xC0) { c &= 0x1F; extra = 1; }
    else if (c >= 0x80) c = 0xFFFD;
    while (extra-- && (*p & 0xC0) == 0x80) c = (c << 6) | (*p++ & 0x3F);
    if (c >= 0x10000) { c -= 0x10000; buf[n++] = (jchar)(0xD800 + (c >> 10)); buf[n++] = (jchar)(0xDC00 + (c & 0x3FF)); }
    else buf[n++] = (jchar)c;
  }
  return (*env)->NewString(env, buf, n);
}

// jstring (UTF-16) -> real UTF-8 in dst (GetStringUTFChars would give CESU-8
// for emoji, which SDL_ttf cannot read).
static void deJString(JNIEnv *env, jstring js, char *dst, size_t tam) {
  const jchar *u;
  jsize n, i;
  size_t o = 0;
  if (tam == 0) return;
  dst[0] = 0;
  if (!js) return;
  u = (*env)->GetStringChars(env, js, NULL);
  if (!u) return;
  n = (*env)->GetStringLength(env, js);
  for (i = 0; i < n && o + 5 < tam; i++) {
    unsigned c = u[i];
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && u[i + 1] >= 0xDC00 && u[i + 1] < 0xE000) {
      c = 0x10000 + ((c - 0xD800) << 10) + (u[i + 1] - 0xDC00); i++;
    }
    if (c < 0x80) dst[o++] = (char)c;
    else if (c < 0x800) { dst[o++] = (char)(0xC0 | (c >> 6)); dst[o++] = (char)(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { dst[o++] = (char)(0xE0 | (c >> 12)); dst[o++] = (char)(0x80 | ((c >> 6) & 0x3F)); dst[o++] = (char)(0x80 | (c & 0x3F)); }
    else { dst[o++] = (char)(0xF0 | (c >> 18)); dst[o++] = (char)(0x80 | ((c >> 12) & 0x3F));
           dst[o++] = (char)(0x80 | ((c >> 6) & 0x3F)); dst[o++] = (char)(0x80 | (c & 0x3F)); }
  }
  dst[o] = 0;
  (*env)->ReleaseStringChars(env, js, u);
}

// Env of the calling thread (SDL already attaches the app thread) or NULL without a bridge.
static JNIEnv *ambiente(void) {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  if (!env || !garantirPonte(env)) return NULL;
  return env;
}
static void fimChamada(JNIEnv *env) {
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); printf("[video] android: excecao no NvPlayer\n"); fflush(stdout); }
}
static void kSemArg(jmethodID m) {
  JNIEnv *env = ambiente();
  if (!env) return;
  (*env)->CallStaticVoidMethod(env, gCls, m);
  fimChamada(env);
}
static void kInt(jmethodID m, int v) {
  JNIEnv *env = ambiente();
  if (!env) return;
  (*env)->CallStaticVoidMethod(env, gCls, m, (jint)v);
  fimChamada(env);
}

static int precarregarVideo(const char *url, const char *cab, double segundos,
                            double pct, int buffer, int cacheMb, unsigned token,
                            const char *idiomaAudio, int kbps, int proximo) {
  JNIEnv *env;
  jmethodID metodo;
  jstring u, c, a;
  int inicioMs, fracao, ok;
  if (!url || !*url || !token || token > INT_MAX || xtream_url_limitada(url)) return 0;
  env = ambiente();
  metodo = proximo ? mPrepararProximo : mPreparar;
  if (!env || !metodo || !mPrepararEstado || !mCancelarPreparo || !mAbrirPreparada) return 0;
  inicioMs = isfinite(segundos) && segundos > 0.0 && segundos <= INT_MAX / 1000.0
               ? (int)(segundos * 1000.0) : 0;
  fracao = !inicioMs && isfinite(pct) && pct > 0.0 && pct < 100.0
               ? (int)(pct * 100.0 + 0.5) : 0;
  u = paraJString(env, nv_media_url(url));
  c = u && !(*env)->ExceptionCheck(env) ? paraJString(env, cab ? cab : "") : NULL;
  a = c && !(*env)->ExceptionCheck(env) ? paraJString(env, idiomaAudio ? idiomaAudio : "") : NULL;
  if (!u || !c || !a) {
    if (u) (*env)->DeleteLocalRef(env, u);
    if (c) (*env)->DeleteLocalRef(env, c);
    if (a) (*env)->DeleteLocalRef(env, a);
    fimChamada(env); return 0;
  }
  (*env)->CallStaticVoidMethod(env, gCls, metodo, u, c, (jint)inicioMs,
      (jint)fracao, (jint)token, (jint)buffer, (jint)cacheMb, a, (jint)kbps);
  ok = !(*env)->ExceptionCheck(env);
  (*env)->DeleteLocalRef(env, u); (*env)->DeleteLocalRef(env, c);
  (*env)->DeleteLocalRef(env, a);
  fimChamada(env);
  return ok;
}
int video_precarregar(const char *url, const char *cab, double segundos,
                     double pct, int buffer, int cacheMb, unsigned token, const char *idiomaAudio, int kbps) {
  return precarregarVideo(url, cab, segundos, pct, buffer, cacheMb, token, idiomaAudio, kbps, 0);
}
int video_precarregar_proximo(const char *url, const char *cab, double segundos,
                             double pct, int buffer, int cacheMb, unsigned token, const char *idiomaAudio, int kbps) {
  return precarregarVideo(url, cab, segundos, pct, buffer, cacheMb, token, idiomaAudio, kbps, 1);
}
int video_precarregar_estado(unsigned token) {
  JNIEnv *env = ambiente();
  int estado;
  if (!env || !mPrepararEstado || !token || token > INT_MAX) return 0;
  estado = (*env)->CallStaticIntMethod(env, gCls, mPrepararEstado, (jint)token);
  if ((*env)->ExceptionCheck(env)) { fimChamada(env); return 0; }
  return estado >= -1 && estado <= 2 ? estado : 0;
}
void video_precarregar_cancelar(unsigned token) {
  JNIEnv *env;
  if (!token || preparoAdotar == token) preparoAdotar = 0;
  env = ambiente();
  if (env && mCancelarPreparo)
    (*env)->CallStaticVoidMethod(env, gCls, mCancelarPreparo, (jint)token);
  if (env) fimChamada(env);
}
void video_precarregar_adotar(unsigned token) { preparoAdotar = token <= INT_MAX ? token : 0; }

// escolher(3, on): turns the tap on/off in Kotlin (it only posts to the main thread).
static void ligarTap(int on) {
  JNIEnv *env = ambiente();
  if (!env) return;
  (*env)->CallStaticVoidMethod(env, gCls, mEscolher, (jint)3, (jint)(on ? 1 : 0));
  fimChamada(env);
}

// --- estado ------------------------------------------------------------------
#define MAX_FAIXAS NV_FAIXA_MAX
static VideoFaixa faixaAudio[MAX_FAIXAS], faixaLeg[MAX_FAIXAS];
static volatile int nAudio, nLeg, audioAtual, legAtual = -1;
static SDL_mutex *travaLeg;
static char legTexto[1024];
static Uint32 legAte;
// Under the same lock nativeLegendaImagem uses, so a picture in flight is either cleared here
// or refused there.
static void limparImagem(void) {
  if (travaLeg) SDL_LockMutex(travaLeg);
  imgsub_vivo_limpar();
  if (travaLeg) SDL_UnlockMutex(travaLeg);
}

static char urlAtual[NV_MEDIA_URL_MAX];
static char cabecalhos[2048];
// LAST WINDOW DELIVERED to Kotlin (resend dedupe; see janelaSeMudou, further down,
// where the rule lives next to the functions that send it).
static int envX, envY, envW, envH, envEnc, temEnv;
// prontoLoad = the player prepared (event 1); primeiroQuadro = event 8.
// video_pronto() is only 1 with an image (see the header).
static volatile int superficieEstavel;
static volatile int ativo, prontoLoad, primeiroQuadro, falhou, terminou, tocando, largura, altura;
static volatile int conflito, semDecoderAudio;
// CONFIRMED PAUSE (player_suspender): the request from here is Kotlin's event 3
// AFTER it. The event arrives from the main thread ~3 ms later (measured on the TCL,
// 02/10); an event 2 (playing) in the middle undoes the confirmation.
static volatile int pausaPedida, pausaVista;
static volatile int durMs, bufferando, posMs, posNativoMs;
// SPEED (#202, video.h): each opening's new ExoPlayer starts at 1x
// (velEnviada = 100 in abrirSessao) and video_bombear reapplies the request
// as soon as it is ready. setPlaybackSpeed accepts any positive value; with the
// audio in PASSTHROUGH (bitstream to the receiver) I believe the sink cannot
// change the timing and Media3 stays at 1x, with no error: not proven on a TV.
static volatile int velPedida = 100, velEnviada = 100, velRecusada;
static volatile Uint32 bufferDesde, tocandoDesde;
static volatile const char *hdrAtual = "none";
static volatile int dvAtual, atmosAtual;
static unsigned sessao;
// Signed position and buffer edge are sampled together in the same live window.
// Protected by travaRetomada and scoped to the current open generation.
static jlong livePosMs, liveBufferFimMs;
static int liveProgressoValido, liveBufferValido;
static int sampleBytes = -1, samplePeakBytes = -1;
static unsigned liveSegmentoMs; // protected by travaRetomada; reset on each open
static Uint32 liveRecuperandoAte; // protected by travaRetomada, with the open generation
// F07: the player arms the next video_tocar with its cache limit
// (cacheboost_backend_cache); trailers never arm, so they stay uncached and
// at 100%. `cacheSessao` survives the reconnection reopens of that video.
static int bufferPreset, bufferEnviado;
// Playback StreamFit (redefit.h): declared kbps of this open (0 = trailer or
// unknown), sent sticky to Kotlin for the buffer size; last seek/track switch
// so their BUFFERING is not counted as a rebuffer. State under travaStats.
static int redeKbps, kbpsEnviado = -1;
static volatile Uint32 acaoMs;
static int cacheArmado = -1, cacheSessao, cacheEnviado, playerSessao;
// Warm resume (#492): id of the title the player armed for the next open, the
// one of this open (empty for trailers/channels) and the one Kotlin has.
static char tituloArmado[96], tituloSessao[96], tituloEnviado[96];
static int ganhoEnviado = CB_VOL_NORMAL;
static int retomadaInicialEstado = -1;
static pthread_mutex_t travaRetomada = PTHREAD_MUTEX_INITIALIZER;
#define ANDROID_FURO_PRAZO_MS 3000u   // no frame (audio only): opens 3 s after playback starts

// RECONNECTION (video_reconexao.h): same as the .tpk. Event 5 only NOTES it; the
// decision and the reload belong to video_bombear.
static NvReconexao recon;
static int reconProxima, reconPermitida, reconIniciou;
static volatile int reconErroPend, reconErroCod, reconErroVideo;
// Casa (2026-12-17): B13. HTTP status (404/410) that NvPlayer found behind the next EV_ERRO, 0 otherwise.
static volatile int reconErroHttp;
static int reconAudio = -1, reconLeg = -1;
static volatile int reconFaixasPend;
static int reconBuscarMs = -1;
static int reconPausado;
// Casa (2026-12-14): RECONNECTING WITHOUT LOSING THE PICTURE. Every attempt used to open the URL again from
// scratch: the surface went away, the screen turned black and the opening screen came back, as if the film were
// starting. The first two attempts now ask the SAME player to load again (NvPlayer.repreparar): the last frame
// stays and only the small loading mark shows. The third one still opens from scratch, in case the player
// itself is what broke. 1 = such an attempt is running, until Media3 reports READY.
static volatile int reconMacio;
static int recarregarPausa = -1, recarregarPosMs;
static char erroTxt[64];

// Media3 I/O failures, including HTTP rejection and premature EOF. Recovery
// is bounded; the app can renew the addon URL after reopening fails.
static int erroDeRede(int cod) { return (cod >= 2000 && cod <= 2002) ||
                                      (cod >= 2004 && cod <= 2006) || cod == 2008; }

void video_escolher_audio(int i);

// THE AUDIO ORDER (audioescolha.h), as in video_tpk.c; with no rule to
// decide, the file's order stays.
static void escolherAudioPreferido(void) {
  AudioCand c[MAX_FAIXAS];
  int i, o, k;
  if (nAudio < 2) return;
  memset(c, 0, sizeof c);   // Casa (17/12/2026): fields added to AudioCand start at "not known"
  for (i = 0; i < nAudio; i++) {
    c[i].idioma = faixaAudio[i].idioma; c[i].codec = faixaAudio[i].codec; c[i].rotulo = faixaAudio[i].rotulo;
    c[i].canais = faixaAudio[i].canais;
    // Casa (17/12/2026): Media3's default flag and commentary role/label (nativeFaixa).
    c[i].predefinita = faixaAudio[i].predefinita; c[i].comentario = faixaAudio[i].comentario;
    // The player's FFmpeg decodes DTS/TrueHD: here there is no LG or Samsung limit,
    // so DTS/TrueHD competes equally (dts = 0): in the language, the
    // first track of the file counts, whatever the codec (owner, 15/10).
    c[i].dts = 0; c[i].pode = 1; c[i].numero = faixaAudio[i].numero;
  }
  k = audioesc_escolher(c, nAudio, &o);
  if (k < 0 || k == audioAtual) return;
  printf("[video] audio pela ordem (%s): %s (faixa %d de %d)\n", audioesc_origem_nome(o), faixaAudio[k].rotulo, k + 1, nAudio);
  video_escolher_audio(k);
}

// --- natives (Kotlin -> C) ----------------------------------------------------
// Kotlin's main thread, after the player knows the tracks: one call
// per track (type 0 = audio, 1 = subtitle) and at the end nativeFaixasFim. The counter
// only goes up at the end, with the whole list written.
static VideoFaixa novasA[MAX_FAIXAS], novasL[MAX_FAIXAS];
static int nNovasA, nNovasL;

// `flags` (#287): bit 0 = SELECTION_FLAG_FORCED, bit 1 = ROLE_FLAG_DESCRIBES_
// MUSIC_AND_SOUND (SDH); `nome` = Format.label (the track's Name in the MKV). `mime`/`canais` (#293): codec and channels of the audio track.
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeFaixa(JNIEnv *env, jclass cls, jint tipo, jint idx, jstring lingua,
                                                                       jint flags, jstring nome, jstring mime, jint canais) {
  VideoFaixa *f;
  char l[16], nm[128], mm[24], ai[40];   // Casa (17/12/2026): nm 48 -> 128, long audio labels keep "Commentary"
  (void)cls;
  deJString(env, lingua, l, sizeof l);
  deJString(env, nome, nm, sizeof nm);
  if (tipo == 0) { if (nNovasA >= MAX_FAIXAS) return; f = &novasA[nNovasA++]; }
  else           { if (nNovasL >= MAX_FAIXAS) return; f = &novasL[nNovasL++]; }
  memset(f, 0, sizeof *f);
  f->numero = idx;
  f->ordinalMkv = tipo ? idx : -1;
  if (strcmp(l, "und") && strcmp(l, "unknown") && strcmp(l, "zxx")) snprintf(f->idioma, sizeof f->idioma, "%s", l);
  if (f->idioma[0]) snprintf(f->rotulo, sizeof f->rotulo, "%s", i18n(ling_nome(f->idioma)));
  else snprintf(f->rotulo, sizeof f->rotulo, "%s %d", i18n(tipo ? "Legenda" : "Áudio"),
                tipo ? nNovasL : nNovasA);
  if (tipo) {
    const char *r;
    // Casa (14/12/2026): "S_HDMV/PGS" or "S_VOBSUB", only for the format label; text tracks come empty.
    deJString(env, mime, f->codec, sizeof f->codec);
    // The display name does not go through the short buffer used by the classification.
    // deJString keeps full UTF-8, emoji included, up to the field's limit.
    deJString(env, nome, f->nome, sizeof f->nome);
    f->tipoLeg = ling_tipo_legenda(nm, flags & 1, (flags & 2) != 0);
    f->letreiro = f->tipoLeg == LING_LEG_FORCADA || f->tipoLeg == LING_LEG_LETREIROS;
    r = ling_tipo_legenda_rotulo(f->tipoLeg);
    if (r) {
      size_t k = strlen(f->rotulo);
      snprintf(f->rotulo + k, sizeof f->rotulo - k, "  \xc2\xb7  %s", i18n(r));
    }
  } else {
    // #293: codec (Format mime) and channels; the line below in the Audio sheet
    // becomes "E-AC-3 5.1 Atmos". Unknown mime: label as it was.
    deJString(env, mime, mm, sizeof mm);
    snprintf(f->codec, sizeof f->codec, "%s", mm);
    f->canais = canais;
    // Casa (17/12/2026): audio flags from NvPlayer.kt, 4 = SELECTION_FLAG_DEFAULT, 8 = ROLE_FLAG_COMMENTARY;
    // `nome` (Format.label) also gives the commentary away when the role is missing, which is the usual case.
    f->predefinita = (flags & 4) != 0;
    f->comentario = (flags & 8) != 0 || audioesc_eh_comentario(nm);
    if (audioinfo_texto(mm, canais, 0, ai, sizeof ai))
    { char base[sizeof f->rotulo];
      snprintf(base, sizeof base, "%s", f->rotulo);
      snprintf(f->rotulo, sizeof f->rotulo, "%s  \xc2\xb7  %s", base, ai); }
  }
}

JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeFaixasFim(JNIEnv *env, jclass cls, jint selAudio, jint selLeg) {
  // An EMPTY subtitle list sent with the existing audio list = rereading the audio only
  // (HLS that publishes the tracks after playback starts): the subtitle the app
  // already chose stays.
  int releitura = (nAudio || nLeg) && !nNovasL && nLeg;
  (void)env; (void)cls; (void)selLeg;
  memcpy(faixaAudio, novasA, sizeof novasA);
  audioAtual = selAudio >= 0 ? selAudio : 0;
  if (!releitura) {
    memcpy(faixaLeg, novasL, sizeof novasL);
    legAtual = -1; limparImagem();   // Kotlin starts with subtitles off; the app (faixas.c) is the one that turns them on
    nLeg = nNovasL;
  }
  nAudio = nNovasA;
  nNovasA = nNovasL = 0;
  printf("[video] faixas: %d audio, %d legenda\n", nAudio, nLeg);
  fflush(stdout);
  // Recarregar de reconexao: devolve as faixas que a pessoa tinha.
  if (reconFaixasPend) {
    if (!releitura && reconLeg >= -1 && reconLeg < nLeg) video_escolher_legenda(reconLeg);
    if (nAudio > 0) {
      reconFaixasPend = 0;
      if (reconAudio >= 0 && reconAudio < nAudio) video_escolher_audio(reconAudio);
    }
    printf("[video] reconexao: faixas devolvidas (audio %d, legenda %d)\n", reconAudio, reconLeg);
    fflush(stdout);
    return;
  }
  escolherAudioPreferido();
}

// Text of the embedded subtitle in force, valid for `durMs` (estimated in Kotlin:
// Media3 does not say when the cue ends, only when the next group arrives).
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeLegenda(JNIEnv *env, jclass cls, jstring texto, jint dur) {
  char buf[sizeof legTexto];
  (void)cls;
  if (!travaLeg) return;
  deJString(env, texto, buf, sizeof buf);
  SDL_LockMutex(travaLeg);
  memcpy(legTexto, buf, sizeof legTexto);
  legAte = SDL_GetTicks() + (Uint32)(dur > 0 ? dur : 3000);
  SDL_UnlockMutex(travaLeg);
}

// Casa (14/12/2026): picture subtitle (PGS, VobSub, DVB) decoded by Media3, for
// imgsub_desenhar. Stays until the next call; px NULL clears. GFX_TEXTO blends straight
// alpha, so the premultiplication Android bitmaps carry is undone here.
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeLegendaImagem(JNIEnv *env, jclass cls, jbyteArray px,
    jint w, jint h, jint x, jint y, jint planoW, jint planoH) {
  PgsQuadro q = {0};
  (void)cls;
  if (!travaLeg) return;
  if (px && w > 0 && h > 0 && w <= 4096 && h <= 4096 && planoW > 0 && planoH > 0 &&
      (*env)->GetArrayLength(env, px) >= w * h * 4) {
    size_t i, n = (size_t)w * (size_t)h * 4;
    uint8_t *b = malloc(n);
    if (b) {
      (*env)->GetByteArrayRegion(env, px, 0, (jsize)n, (jbyte *)b);
      for (i = 0; i < n; i += 4) {
        unsigned a = b[i + 3];
        int k;
        if (a == 0 || a == 255) continue;
        for (k = 0; k < 3; k++) { unsigned v = (b[i + k] * 255u + a / 2) / a; b[i + k] = v > 255 ? 255 : (uint8_t)v; }
      }
      q.tela_w = planoW; q.tela_h = planoH; q.n = 1;
      q.obj[0].x = x; q.obj[0].y = y; q.obj[0].w = w; q.obj[0].h = h; q.obj[0].rgba = b;
    }
  }
  // Same lock as the track choice: a picture already on its way cannot come back after "off".
  SDL_LockMutex(travaLeg);
  if (q.n && legAtual >= 0) imgsub_vivo_por(&q); else imgsub_vivo_limpar();
  SDL_UnlockMutex(travaLeg);
  free(q.obj[0].rgba);
}

JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativePos(JNIEnv *env, jclass cls,
    jlong ms, jlong fimMs, jboolean live, jint memoria, jint geracao) {
  (void)env; (void)cls;
  pthread_mutex_lock(&travaRetomada);
  if (ativo && (unsigned)geracao == sessao) {
    /* Media3 TIME_UNSET is not a playback position. */
    int conhecida = ms > (jlong)(INT64_MIN + 1);
    posMs = posNativoMs = !conhecida || ms < 0 ? 0 : ms > INT_MAX ? INT_MAX : (int)ms;
    liveProgressoValido = live && conhecida;
    livePosMs = conhecida ? ms : 0;
    liveBufferValido = liveProgressoValido && fimMs > (jlong)(INT64_MIN + 1) && fimMs >= ms;
    liveBufferFimMs = liveBufferValido ? fimMs : 0;
    /* Sample allocator only: excludes decoder, textures and retained free blocks. */
    sampleBytes = memoria >= 0 ? memoria : -1;
    if (sampleBytes > samplePeakBytes) samplePeakBytes = sampleBytes;
  }
  pthread_mutex_unlock(&travaRetomada);
}

// LIVE STATISTICS (video.h, VideoStats): Kotlin sends them 1x/s, from the main
// thread, what IT COUNTS: socket bytes (ParaleloDataSource), buffer
// (bufferedPosition), open connections, 1st byte, final host and frames
// (AnalyticsListener). The lock is short: the app copies it on its frame.
static pthread_mutex_t travaStats = PTHREAD_MUTEX_INITIALIZER;
static VideoStats statsAndroid;
static RedeFit redeFit;
static int statsValido, redeMinMs = -1, redeMaxMs = -1, redeMaxMb = -1;
static double redeMbps = -1;
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeStats(JNIEnv *env, jclass cls,
    jlong bytes, jint bufferMs, jint alvoMs, jint conexoes, jint primeiroByteMs,
    jlong perdidos, jlong quadros, jstring host, jint minMs, jint alvoMb, jint carregando) {
  char h[96];
  double mbps = -1;
  int sinal;
  int memoria, pico;
  (void)cls;
  pthread_mutex_lock(&travaRetomada);
  memoria = sampleBytes; pico = samplePeakBytes;
  pthread_mutex_unlock(&travaRetomada);
  deJString(env, host, h, sizeof h);
  pthread_mutex_lock(&travaStats);
  video_stats_vazio(&statsAndroid);
  statsAndroid.bytes = bytes >= 0 ? (long long)bytes : -1;
  statsAndroid.bufferSeg = bufferMs >= 0 ? bufferMs / 1000.0 : -1.0;
  statsAndroid.bufferAlvoSeg = alvoMs > 0 ? alvoMs / 1000.0 : 0.0;
  statsAndroid.conexoes = conexoes;
  statsAndroid.primeiroByteMs = primeiroByteMs;
  statsAndroid.quadrosPerdidos = perdidos;
  statsAndroid.quadros = quadros;
  snprintf(statsAndroid.host, sizeof statsAndroid.host, "%s", h);
  statsValido = 1;
  sinal = redeFit.sinal;
  redeMinMs = minMs; redeMaxMs = alvoMs; redeMaxMb = alvoMb;
  if (redefit_segundo(&redeFit, bytes, carregando, redeKbps, &mbps)) {
    redeMbps = mbps;
    /* English, numbers only: never URL, host or token. */
    printf("[rede] mbps=%.1f loading_s=%d/%d buffer_ms=%d declared_kbps=%d min_ms=%d max_ms=%d max_mb=%d sample_allocated_bytes=%d sample_peak_bytes=%d rebuffers=%d short=%d\n",
           mbps, redeFit.cargaUlt, REDEFIT_JANELA_S, (int)bufferMs, redeKbps, (int)minMs, (int)alvoMs,
           (int)alvoMb, memoria, pico, redeFit.rebufs, redeFit.baixas);
  }
  if (redeFit.sinal && !sinal)
    printf("[stream_fit] playback flagged reason=throughput mbps=%.1f declared_kbps=%d\n", mbps, redeKbps);
  pthread_mutex_unlock(&travaStats);
  fflush(stdout);
}
// 1 = this open's source cannot keep up (app.c tentarProximaFonteVOD).
int video_rede_lenta(void) {
  int s;
  pthread_mutex_lock(&travaStats); s = redeFit.sinal; pthread_mutex_unlock(&travaStats);
  return s;
}
void video_estatisticas(VideoStats *s) {
  pthread_mutex_lock(&travaStats);
  if (statsValido && ativo) *s = statsAndroid;
  else video_stats_vazio(s);
  pthread_mutex_unlock(&travaStats);
}

JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeRetomada(JNIEnv *env, jclass cls, jint geracao, jint aceita) {
  (void)env; (void)cls;
  pthread_mutex_lock(&travaRetomada);
  if ((unsigned)geracao == sessao) retomadaInicialEstado = aceita ? 1 : -1;
  pthread_mutex_unlock(&travaRetomada);
}
int video_retomada_inicial_estado(void) {
  int estado;
  pthread_mutex_lock(&travaRetomada);
  estado = retomadaInicialEstado;
  pthread_mutex_unlock(&travaRetomada);
  return estado;
}
static unsigned novaRetomada(int estado) {
  unsigned geracao;
  pthread_mutex_lock(&travaRetomada);
  if (++sessao == 0) sessao++;
  geracao = sessao; retomadaInicialEstado = estado; liveRecuperandoAte = 0; liveSegmentoMs = 0;
  posMs = posNativoMs = 0;
  livePosMs = liveBufferFimMs = 0; liveProgressoValido = liveBufferValido = 0;
  sampleBytes = samplePeakBytes = -1;
  pthread_mutex_unlock(&travaRetomada);
  return geracao;
}
// StreamFit (F03): the session the Kotlin player received with its open; the
// passive telemetry gate (streamfitpassiva.c) only accepts this generation.
unsigned video_android_sessao(void) {
  unsigned g;
  pthread_mutex_lock(&travaRetomada);
  g = sessao;
  pthread_mutex_unlock(&travaRetomada);
  return g;
}
static void estadoRetomada(int estado) {
  pthread_mutex_lock(&travaRetomada);
  retomadaInicialEstado = estado;
  pthread_mutex_unlock(&travaRetomada);
}

// SCREEN capability (Display.getHdrCapabilities), read in onCreate: only the
// preferred format among equal resolutions depends on it (streams.c).
// -1 = the device did not report (empty list): unknown does not penalize.
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeTela(JNIEnv *env, jclass cls, jint hdr, jint dv) {
  (void)env; (void)cls;
  stream_definir_tela(hdr, dv);
  printf("[video] android tela hdr=%d dv=%d\n", (int)hdr, (int)dv);
  fflush(stdout);
}

JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeDecoder4k(JNIEnv *env, jclass cls,
                                                                                  jint hevc, jint avc, jint vp9, jint av1) {
  (void)env; (void)cls;
  stream_definir_decoder4k(hevc, avc, vp9, av1);
  printf("[tv] decoder 4K: hevc=%d avc=%d vp9=%d av1=%d\n", (int)hevc, (int)avc, (int)vp9, (int)av1);
  fflush(stdout);
}

// Casa (2026-12-17): B13. Sent just before EV_ERRO on the same thread; consumed in video_bombear.
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeErroHttp(JNIEnv *env, jclass cls, jint status) {
  (void)env; (void)cls;
  reconErroHttp = status;
}

JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeErroTexto(JNIEnv *env, jclass cls, jstring texto) {
  char t[512];
  (void)cls;
  deJString(env, texto, t, sizeof t);
  printf("[video] android erro: %s\n", t);
  fflush(stdout);
}

// #345: keep audio diagnostics in the uploaded app log, not only logcat.
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeAudioLog(JNIEnv *env, jclass cls, jstring texto) {
  char t[512];
  (void)cls;
  deJString(env, texto, t, sizeof t);
  printf("[video] android audio: %s\n", t);
  fflush(stdout);
}

JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeHdr(JNIEnv *env, jclass cls, jstring hdr, jint dv, jint atmos) {
  char h[24];
  (void)cls;
  deJString(env, hdr, h, sizeof h);
  // Literals only: video_hdr() returns the raw pointer to the app thread.
  hdrAtual = !strcmp(h, "HDR10") ? "HDR10" : !strcmp(h, "HLG") ? "HLG" :
             !strcmp(h, "DolbyVision") ? "DolbyVision" : "none";
  dvAtual = dv != 0;
  atmosAtual = atmos != 0;
  printf("[video] android hdr=%s dv=%d atmos=%d\n", (const char *)hdrAtual, dvAtual, atmosAtual);
  fflush(stdout);
}

// F07: what the Kotlin player did with the seek cache in this open. Kotlin
// main thread; cacheboost locks. (The audio output state for the boost comes
// from F06's nativeAudioEstado, below: one detection for both features.)
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeCache(JNIEnv *env, jclass cls, jint estado, jint pedidoMb, jint limiteMb, jint usadoMb) {
  static int ultimo = -1;
  (void)env; (void)cls;
  cacheboost_cache_relato(estado, pedidoMb, limiteMb, usadoMb);
  if (estado != ultimo) {
    ultimo = estado;
    printf("[video] android cache: estado %d, pedido %d MB, limite %d MB\n", (int)estado, (int)pedidoMb, (int)limiteMb);
    fflush(stdout);
  }
}

// Casa (2026-12-14): read when a film opens, see NvPlayer.pedirTaxaDoFilme.
JNIEXPORT jboolean JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeTaxaFilme(JNIEnv *env, jclass cls) {
  (void)env; (void)cls;
  return ajustes_taxa_filme();
}

JNIEXPORT jboolean JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeTunneling(JNIEnv *env, jclass cls) {
  (void)env; (void)cls;
  return ajustes_tunneling();
}

// Casa (2026-12-13): "Dolby Vision" off = the player uses the HDR10 base layer (VideoSemDolby.kt).
// Casa (2026-12-18): a screen that says it has no Dolby Vision gets the HDR10 base as well, whatever the switch says
// (promised on Reddit to Confident_Area). Before, only the switch did it: on a TV without Dolby Vision the box
// still fed the Dolby Vision decoder and the picture depended on how that box converts it. Profile 5 has no base
// and stays as it is (VideoSemDolby.kt). An unknown screen (-1, empty capability list) changes nothing.
JNIEXPORT jboolean JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeSemDolby(JNIEnv *env, jclass cls) {
  int semTela;
  (void)env; (void)cls;
  semTela = stream_tela_dv() == 0;
  if (semTela && ajustes_dolby_vision()) {
    static int avisado;
    if (!avisado) { avisado = 1; printf("[video] screen without Dolby Vision: HDR10 base layer\n"); fflush(stdout); }
  }
  return !ajustes_dolby_vision() || semTela;
}

// Casa (2026-12-16): "Convert audio to stereo" (DownmixAudioProcessor.kt).
JNIEXPORT jboolean JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeDownmix(JNIEnv *env, jclass cls) {
  (void)env; (void)cls;
  return ajustes_downmix();
}

// Casa (2026-12-17): ParaleloDataSource got HTTP 429 (GitHub #11): the subtitle reader backs off too.
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeFreioHost(JNIEnv *env, jclass cls, jlong ms) {
  (void)env; (void)cls;
  mkvass_freio_externo((long)ms);
}

// Casa (2026-12-18): B16, read-ahead slots outside the Java heap (ReservaNativa.kt). On Android
// ByteBuffer.allocateDirect is a heap array, so the memory comes from malloc and is wrapped here.
JNIEXPORT jobject JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeReservaAlocar(JNIEnv *env, jclass cls, jint bytes) {
  void *m;
  jobject b;
  (void)cls;
  if (bytes <= 0) return NULL;
  m = malloc((size_t)bytes);
  if (!m) return NULL;
  b = (*env)->NewDirectByteBuffer(env, m, (jlong)bytes);
  if (!b) { if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env); free(m); return NULL; }
  return b;
}

JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeReservaLiberar(JNIEnv *env, jclass cls, jobject buf) {
  void *m;
  (void)cls;
  if (!buf) return;
  m = (*env)->GetDirectBufferAddress(env, buf);
  free(m);
}

JNIEXPORT jint JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeLimitedStatus(JNIEnv *env, jclass cls) {
  XtreamConta c;
  (void)env; (void)cls;
  if (!xtream_conexoes_limitadas()) return 0;
  xtream_conta_ler(&c);
  return c.http == 403 || c.http == 458 || c.http == 509 ? c.http :
      c.valido && c.maxConexoes > 0 && c.conexoes >= c.maxConexoes ? 458 : 0;
}

enum { EV_PRONTO = 1, EV_TOCANDO = 2, EV_PAUSADO = 3, EV_FIM = 4, EV_ERRO = 5,
       EV_TAMANHO = 6, EV_BUFFER = 7, EV_PRIMEIRO_QUADRO = 8, EV_AUDIO_SEM_DECODER = 9,
       EV_SUPERFICIE_ESTAVEL = 10, EV_LIVE_RECOVERY = 11, EV_LIVE_SEGMENT = 12 };

JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeEvento(JNIEnv *env, jclass cls, jint tipo, jint a, jint b) {
  (void)env; (void)cls;
  switch (tipo) {
    case EV_PRONTO:  if (!prontoLoad) marco("video: pronto (android)"); durMs = a; prontoLoad = 1; break;
    case EV_TOCANDO: tocando = 1; bufferando = 0; pausaVista = 0; if (!tocandoDesde) tocandoDesde = SDL_GetTicks() | 1; break;
    case EV_PAUSADO: tocando = 0; if (pausaPedida) pausaVista = 1; break;
    case EV_FIM:     terminou = 1; tocando = 0; break;
    // No `falhou` here: video_bombear decides between reconnecting and giving up.
    // Casa (2026-12-17): text before the pending flag, so video_bombear (B13) never has its text overwritten.
    case EV_ERRO:    snprintf(erroTxt, sizeof erroTxt, "%d player error:%d", a, b);
                     reconErroCod = a; reconErroVideo = b == 2; /* Media3 C.TRACK_TYPE_VIDEO */
                     reconErroPend = 1; tocando = 0;
                     printf("[video] android: erro do player %d (%d)\n", a, b); break;
    case EV_TAMANHO: largura = a; altura = b; break;
    case EV_BUFFER:
      if (a < 100) {
        pthread_mutex_lock(&travaStats);
        int antes = redeFit.sinal;
        if (!bufferando && prontoLoad && tocandoDesde && SDL_GetTicks() - acaoMs > 3000u)
          redefit_rebuffer(&redeFit, SDL_GetTicks());
        printf("[rede] buffering mbps=%.1f loading_s=%d/%d buffer_ms=%d declared_kbps=%d min_ms=%d max_ms=%d max_mb=%d rebuffers=%d\n",
               redeMbps, redeFit.cargaUlt, REDEFIT_JANELA_S,
               statsValido ? (int)(statsAndroid.bufferSeg * 1000.0) : -1,
               redeKbps, redeMinMs, redeMaxMs, redeMaxMb, redeFit.rebufs);
        if (redeFit.sinal && !antes)
          printf("[stream_fit] playback flagged reason=rebuffer rebuffers=%d declared_kbps=%d\n",
                 redeFit.rebufs, redeKbps);
        pthread_mutex_unlock(&travaStats);
        fflush(stdout);
      }
      if (a < 100 && !bufferando) {
        bufferando = 1; bufferDesde = SDL_GetTicks();
      }
      else if (a >= 100) { bufferando = 0; reconMacio = 0; }
      break;
    case EV_PRIMEIRO_QUADRO: marco("video: primeiro quadro (android)"); primeiroQuadro = 1; break;
    case EV_SUPERFICIE_ESTAVEL: superficieEstavel = 1; break;
    case EV_AUDIO_SEM_DECODER: semDecoderAudio = 1; break;
    case EV_LIVE_SEGMENT:
      pthread_mutex_lock(&travaRetomada);
      if (ativo && (unsigned)b == sessao) liveSegmentoMs = a > 60000 ? 60000u : a > 0 ? (unsigned)a : 0u;
      pthread_mutex_unlock(&travaRetomada);
      break;
    case EV_LIVE_RECOVERY:
      pthread_mutex_lock(&travaRetomada);
      if (ativo && (unsigned)b == sessao) {
        unsigned prazo = a > 60000 ? 60000 : a > 0 ? (unsigned)a : 0;
        liveRecuperandoAte = prazo ? SDL_GetTicks() + prazo : 0;
        if (prazo && !liveRecuperandoAte) liveRecuperandoAte = 1;
      }
      pthread_mutex_unlock(&travaRetomada);
      break;
    default: break;
  }
  if (tipo != EV_BUFFER) { printf("[video] android evento %d (%d, %d)\n", tipo, a, b); fflush(stdout); }
}

// --- video.h (C -> Kotlin) -----------------------------------------------------
int  video_iniciar(void) {
  JNIEnv *env;
  if (!travaLeg) travaLeg = SDL_CreateMutex();
  env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  return env && garantirPonte(env);
}
int  video_iniciar_auto(void) { return video_iniciar(); }
int  video_registro_negado(void) { return 0; }

// Opens urlAtual in Kotlin. Serves the new source and the reload after the reconnection.
static int abrirSessao(int inicioMs, int fracao) {
  unsigned preparado = preparoAdotar;
  preparoAdotar = 0;
  JNIEnv *env;
  ativo = 1; superficieEstavel = 0; prontoLoad = primeiroQuadro = falhou = terminou = tocando = 0;
  velEnviada = 100;
  largura = altura = durMs = posMs = posNativoMs = 0; bufferando = 1; bufferDesde = SDL_GetTicks();
  tocandoDesde = 0; semDecoderAudio = 0; erroTxt[0] = 0; reconErroVideo = 0;
  pausaPedida = pausaVista = 0;
  hdrAtual = "none"; dvAtual = atmosAtual = 0;
  pthread_mutex_lock(&travaStats); statsValido = 0;
  redeMbps = -1; redeMinMs = redeMaxMs = redeMaxMb = -1;
  memset(&redeFit, 0, sizeof redeFit); redeKbps = playerSessao ? stream_kbps_atual() : 0;
  pthread_mutex_unlock(&travaStats);
  nAudio = nLeg = 0; audioAtual = 0; legAtual = -1; legAte = 0; limparImagem();
  nNovasA = nNovasL = 0;
  temEnv = 0;   // the new SurfaceView has not received any window yet
  if (!travaLeg) travaLeg = SDL_CreateMutex();
  unsigned geracao = novaRetomada(-1);
  env = ambiente();
  if (!env) { falhou = 1; printf("[video] android: NvPlayer indisponivel\n"); fflush(stdout); return 0; }
  // F07: the cache limit is sticky in Kotlin (read at each open), so it only
  // crosses JNI when it changes. Posted before the open on the same main
  // thread queue, it is in place when the open runs.
  // #338: buffer MiB (0 = Auto), sticky in Kotlin like the cache limit.
  if (mBuffer && bufferPreset != bufferEnviado) {
    (*env)->CallStaticVoidMethod(env, gCls, mBuffer, (jint)bufferPreset);
    fimChamada(env);
    bufferEnviado = bufferPreset;
  }
  if (mKbps && redeKbps != kbpsEnviado) {
    (*env)->CallStaticVoidMethod(env, gCls, mKbps, (jint)redeKbps);
    fimChamada(env);
    kbpsEnviado = redeKbps;
  }
  // Casa (2026-12-12): only the full-screen player may change the TV's refresh rate (NvPlayer.trailer).
  if (mTrailer) { (*env)->CallStaticVoidMethod(env, gCls, mTrailer, (jint)!playerSessao); fimChamada(env); }
  // Casa (2026-12-15): a live channel at 25/50 fps gets a 50 Hz display mode instead of the firmware's guess.
  if (mCanal) { (*env)->CallStaticVoidMethod(env, gCls, mCanal, (jint)(playerSessao && player_eh_canal())); fimChamada(env); }
  if (mCache && cacheSessao != cacheEnviado) {
    (*env)->CallStaticVoidMethod(env, gCls, mCache, (jint)cacheSessao);
    fimChamada(env);
    cacheEnviado = cacheSessao;
  }
  if (mTitulo && strcmp(tituloSessao, tituloEnviado)) {
    jstring t = paraJString(env, tituloSessao);
    if (t) {
      (*env)->CallStaticVoidMethod(env, gCls, mTitulo, t);
      (*env)->DeleteLocalRef(env, t);
      fimChamada(env);
      snprintf(tituloEnviado, sizeof tituloEnviado, "%s", tituloSessao);
    }
  }
  {
    jstring u = paraJString(env, nv_media_url(urlAtual));
    jstring c = u && !(*env)->ExceptionCheck(env) ? paraJString(env, cabecalhos) : NULL;
    if (!u || !c) {
      if (u) (*env)->DeleteLocalRef(env, u);
      if (c) (*env)->DeleteLocalRef(env, c);
      fimChamada(env);
      if (preparado) video_precarregar_cancelar(preparado);
      falhou = 1; return 0;
    }
    // abrirPosicao also when starting at 0: it is how the Kotlin side learns
    // this session's generation (StreamFit passive telemetry). At 0 the
    // resume state stays -1, exactly as the plain abrir path left it.
    if (preparado && mAbrirPreparada) {
      jstring a = paraJString(env, ling_audio());
      if (!a) {
        (*env)->DeleteLocalRef(env, u); (*env)->DeleteLocalRef(env, c);
        fimChamada(env);
        video_precarregar_cancelar(preparado);
        falhou = 1; return 0;
      }
      if (inicioMs > 0 || fracao > 0) estadoRetomada(0);
      (*env)->CallStaticVoidMethod(env, gCls, mAbrirPreparada, u, c,
          (jint)inicioMs, (jint)fracao, (jint)geracao, (jint)preparado, a);
      (*env)->DeleteLocalRef(env, a);
      if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        estadoRetomada(-1);
        (*env)->CallStaticVoidMethod(env, gCls, mAbrir, u, c);
      }
    } else if (inicioMs <= 0 && fracao > 0 && mAbrirRetomada) {
      estadoRetomada(0);
      (*env)->CallStaticVoidMethod(env, gCls, mAbrirRetomada, u, c, (jint)0, (jint)fracao, (jint)geracao);
      if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        estadoRetomada(-1);
        printf("[video] retomada: abrirRetomada recusado, abre do inicio e o player busca depois\n");
        fflush(stdout);
        (*env)->CallStaticVoidMethod(env, gCls, mAbrir, u, c);
      }
    } else if (mAbrirPosicao) {
      if (fracao > 0 && inicioMs <= 0) {
        printf("[video] retomada: casca sem abrirRetomada, o player busca depois do pronto\n");
        fflush(stdout);
      }
      if (inicioMs > 0) estadoRetomada(0);
      (*env)->CallStaticVoidMethod(env, gCls, mAbrirPosicao, u, c, (jint)inicioMs, (jint)geracao);
      if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        estadoRetomada(-1);
        (*env)->CallStaticVoidMethod(env, gCls, mAbrir, u, c);
      }
    } else (*env)->CallStaticVoidMethod(env, gCls, mAbrir, u, c);
    (*env)->DeleteLocalRef(env, u);
    (*env)->DeleteLocalRef(env, c);
  }
  int chamadaFalhou = (*env)->ExceptionCheck(env);
  fimChamada(env);
  if (chamadaFalhou) { falhou = 1; return 0; }
  // Every Kotlin open starts at 100%: a player session re-applies its volume
  // (source change, reconnection) after the open in the same queue.
  ganhoEnviado = CB_VOL_NORMAL;
  // Number measured on the 2.4 GB TCL TV: 217 MB of texture + 96 MB of buffer +
  // parallel/prep took the app to ~575 MB of PSS and lmkd killed it. Only the
  // full-screen player hides the home artwork; trailers (home/detail) do not.
  // Enabled only after opening: a failure in the middle does not leave the ceiling stuck.
  tex_pressao_reproducao(playerSessao);
  if (playerSessao && cacheboost_volume() != CB_VOL_NORMAL) cacheboost_backend_ganho(cacheboost_volume());
  return 1;
}

int video_tocar_retomada(const char *u, double segundos, double pct) {
  static int limitedEnviado;
  int limited = xtream_url_limitada(u);
  if (mLimitedConnections && limited != limitedEnviado) {
    kInt(mLimitedConnections, limited); limitedEnviado = limited;
  }
  if (limited && !mLimitedConnections) return 0; // Older shells cannot enforce this policy.
  int inicioMs = isfinite(segundos) && segundos > 0.0 && segundos <= INT_MAX / 1000.0
    ? (int)(segundos * 1000.0) : 0;
  // Centesimos de ponto percentual; segundos exatos vencem (abrirPosicao).
  int fracao = !inicioMs && isfinite(pct) && pct > 0.0 && pct < 100.0
    ? (int)(pct * 100.0 + 0.5) : 0;
  snprintf(urlAtual, sizeof urlAtual, "%s", u ? u : "");
  if (limited) capmkv_zerar(); else capmkv_iniciar(urlAtual);
  nv_recon_zerar(&recon);
  reconPermitida = reconProxima; reconProxima = 0;
  reconIniciou = 0; reconErroPend = 0; reconMacio = 0; reconErroHttp = 0;
  reconAudio = reconLeg = -1; reconFaixasPend = 0; reconBuscarMs = -1; reconPausado = 0;
  recarregarPausa = -1;
  playerSessao = cacheArmado >= 0;
  cacheSessao = cacheArmado > 0 ? cacheArmado : 0;
  cacheArmado = -1;
  snprintf(tituloSessao, sizeof tituloSessao, "%s", playerSessao ? tituloArmado : "");
  tituloArmado[0] = 0;
  return abrirSessao(inicioMs, fracao);
}
int video_tocar_posicao(const char *u, double segundos) { return video_tocar_retomada(u, segundos, 0.0); }

void cacheboost_backend_buffer(int mb) { bufferPreset = mb >= 0 && mb <= 256 ? mb : 0; }
void cacheboost_backend_cache(int mb) { cacheArmado = mb > 0 ? mb : 0; }
void cacheboost_backend_titulo(const char *id) { snprintf(tituloArmado, sizeof tituloArmado, "%s", id ? id : ""); }
void cacheboost_backend_descartar(void) { if (mDescartar) kSemArg(mDescartar); }
void cacheboost_backend_morno(int ligado) { if (mMorno) kInt(mMorno, ligado); }
int cacheboost_backend_quadro(int acao) {
  JNIEnv *env = ambiente(); int r = 0;
  if (env && mQuadro) { r = (*env)->CallStaticIntMethod(env, gCls, mQuadro, acao); fimChamada(env); }
  return r;
}
// Casa (2026-12-18): THE PAUSED FRAME FOR THE GLASS (pausavidro.c). The GL thread asks with a generation number;
// NvPlayer.quadroPausa copies the surface (PixelCopy, ~192 px wide) off the main thread and answers through
// nativeQuadroPausa with the same number. Under its own lock: a copy that arrives after "drop" (or for an older
// request) is refused, so a resumed or closed film never gets a stale picture.
static SDL_mutex *travaPausa;
static unsigned pausaGer;
static unsigned char *pausaPx;
static int pausaW, pausaH;
static void pausaLimpar(void) { free(pausaPx); pausaPx = NULL; pausaW = pausaH = 0; }
int video_quadro_pausa_pedir(void) {
  JNIEnv *env = ambiente();
  unsigned g;
  if (!env || !mQuadroPausa || !ativo) return 0;
  if (!travaPausa && !(travaPausa = SDL_CreateMutex())) return 0;
  SDL_LockMutex(travaPausa);
  pausaLimpar(); g = ++pausaGer;
  SDL_UnlockMutex(travaPausa);
  (*env)->CallStaticVoidMethod(env, gCls, mQuadroPausa, (jint)(g & 0x7fffffff));
  fimChamada(env);
  return 1;
}
unsigned char *video_quadro_pausa_pegar(int *w, int *h) {
  unsigned char *b;
  if (!travaPausa) return NULL;
  SDL_LockMutex(travaPausa);
  b = pausaPx; *w = pausaW; *h = pausaH; pausaPx = NULL;
  SDL_UnlockMutex(travaPausa);
  return b;
}
void video_quadro_pausa_soltar(void) {
  if (!travaPausa) return;
  SDL_LockMutex(travaPausa);
  pausaLimpar(); pausaGer++;
  SDL_UnlockMutex(travaPausa);
}
JNIEXPORT void JNICALL Java_casa_nuviofy_tv_NvPlayer_nativeQuadroPausa(JNIEnv *env, jclass cls, jbyteArray px,
    jint w, jint h, jint ger) {
  unsigned char *b = NULL;
  (void)cls;
  if (!travaPausa || !px || w <= 0 || h <= 0 || w > 1024 || h > 1024 ||
      (*env)->GetArrayLength(env, px) < w * h * 4) return;
  b = malloc((size_t)w * (size_t)h * 4);
  if (!b) return;
  (*env)->GetByteArrayRegion(env, px, 0, (jsize)(w * h * 4), (jbyte *)b);
  SDL_LockMutex(travaPausa);
  if ((unsigned)ger == (pausaGer & 0x7fffffff)) { pausaLimpar(); pausaPx = b; pausaW = w; pausaH = h; b = NULL; }
  SDL_UnlockMutex(travaPausa);
  free(b);
}
// Casa (2026-12-15): issue #2. qual 0 = video frame rate, 1 = TV refresh rate, both x1000; 0 = unknown.
int video_android_info_taxa(int qual) {
  JNIEnv *env = ambiente(); int r = 0;
  if (env && mInfoTaxas) { r = (*env)->CallStaticIntMethod(env, gCls, mInfoTaxas, qual); fimChamada(env); }
  return r;
}
void cacheboost_backend_ganho(int pct) {
  if (pct < CB_VOL_MIN) pct = CB_VOL_MIN;
  if (pct > CB_VOL_MAX) pct = CB_VOL_MAX;
  if (!mGanho || !ativo || pct == ganhoEnviado) return;
  ganhoEnviado = pct;
  kInt(mGanho, pct);
}
int video_tocar(const char *u) { return video_tocar_posicao(u, 0.0); }

void video_definir_reconexao(int sim) { reconProxima = sim ? 1 : 0; }
int video_recarregar(void) {
  int alvo = posNativoMs, pausado = pausaPedida;
  if (!ativo || !prontoLoad || !urlAtual[0] || falhou || terminou ||
      reconErroPend || video_reconectando() || recarregarPausa >= 0 ||
      alvo < 0 || !ambiente()) return 0;
  reconAudio = audioAtual; reconLeg = legAtual; reconFaixasPend = 1;
  reconBuscarMs = -1;
  recarregarPosMs = alvo;
  if (!abrirSessao(alvo, 0)) { recarregarPausa = -1; return 0; }
  recarregarPausa = pausado;
  // Both calls go into the same Kotlin queue: the pause belongs to the
  // new player, before prepare completes, without changing the preferred audio.
  if (pausado) video_pausar(1);
  return 1;
}
int  video_reconectando(void) {
  return nv_recon_ativa(&recon) && (recon.pendente || !prontoLoad || reconMacio) ? recon.tentativa : 0;
}

void video_bombear(void) {
  double pos = video_pos();
  int eraRecarga = recarregarPausa >= 0;
  if (recarregarPausa >= 0) {
    if (falhou || terminou || !ativo) recarregarPausa = -1;
    else if (prontoLoad && !reconErroPend && !recon.pendente) {
      // Cascas antigas podem recusar a posicao de abertura. Nesse caso a
      // mesma sessao recebe o seek, inclusive se a pessoa estava pausada.
      if (recarregarPosMs > 0 && video_retomada_inicial_estado() < 0)
        kInt(mBuscar, recarregarPosMs);
      if (recarregarPausa) video_pausar(1);
      recarregarPausa = -1;
    }
  }
  if (mVelocidade && ativo && prontoLoad && velEnviada != velPedida) {
    velEnviada = velPedida;
    kInt(mVelocidade, velEnviada);
    // Only "sent": setPlaybackSpeed refuses nothing, and whoever proves it worked
    // is the player's meter (VelMedidor), by position against the clock.
    vel_log(velEnviada, "enviado ao ExoPlayer");
  }
  if (prontoLoad && pos > 0.5) reconIniciou = 1;
  // Casa (2026-12-18): B13 test hook. An expired debrid link cannot be made on demand, so on a test box
  // ("setprop debug.nuviofy.link404 <s>") the first VOD of this process that plays past <s> seconds gets
  // the same 404 report NvPlayer sends for a dead CDN link, once. Nothing happens without the property.
  { static int link404Feito;
    char pv[16];
    if (!link404Feito && reconIniciou && reconPermitida && !reconErroPend && !falhou && pos > 1 &&
        __system_property_get("debug.nuviofy.link404", pv) > 0 && atoi(pv) > 0 && pos >= atoi(pv)) {
      link404Feito = 1;
      printf("[video] teste: 404 simulado em %.0fs (debug.nuviofy.link404)\n", pos);
      fflush(stdout);
      reconErroHttp = 404; reconErroCod = 2004; reconErroVideo = 0; reconErroPend = 1;
    } }
  if (prontoLoad && reconBuscarMs < 0 && !reconMacio) nv_recon_progresso(&recon, pos);
  // The seek of the reload goes out with the player already playing.
  if (reconBuscarMs >= 0 && prontoLoad &&
      (video_retomada_inicial_estado() != 0 || tocando || reconPausado)) {
    if (video_retomada_inicial_estado() != 1) kInt(mBuscar, reconBuscarMs);
    printf("[video] reconexao: retomado em %ds\n", reconBuscarMs / 1000);
    fflush(stdout);
    reconBuscarMs = -1;
  }
  if (!falhou && (!prontoLoad || reconMacio || reconBuscarMs >= 0 || (!pausaPedida && bufferando)) &&
      nv_recon_expirou(&recon, SDL_GetTicks())) {
    reconErroCod = 2002; reconErroPend = 1;
    snprintf(erroTxt, sizeof erroTxt, "2002 player error: recovery timeout");
  }
  // A silent VOD stall also needs recovery when Media3 never emits an error.
  if (!falhou && reconPermitida && reconIniciou && !pausaPedida && !nv_recon_ativa(&recon) &&
      bufferando && SDL_GetTicks() - bufferDesde >= NV_RECON_PRAZO_MS) {
    reconErroCod = 2002; reconErroPend = 1;
    snprintf(erroTxt, sizeof erroTxt, "2002 player error: stalled download");
  }
  if (reconErroPend) {
    int antes = recon.tentativa;
    int rede = erroDeRede(reconErroCod);
    int http = reconErroHttp;
    reconErroPend = 0; reconMacio = 0; reconErroHttp = 0;
    // Casa (2026-12-17): B13. A film that was playing and now gets 404/410 has an expired link (TorBox CDN,
    // 16/12: three retries of the same URL, 3+10+25 s, all 404, before the fresh addon query). Give up on
    // the URL at once: app.c renovarVodInterrompido asks the addon for a new link to the same file and
    // resumes at video_pos(). The text keeps "HTTP <n>" so fontesonda_causa reads it as FS_CAUSA_HTTP.
    // Only VOD (reconPermitida) and only once playback had started: a first opening keeps its old path.
    if ((http == 404 || http == 410) && reconPermitida && urlAtual[0] && (reconIniciou || recon.tentativa)) {
      snprintf(erroTxt, sizeof erroTxt, "HTTP %d player error:%d", http, reconErroCod);
      printf("[video] link expirado (HTTP %d): sem novas tentativas na mesma URL, pedindo link novo\n", http);
      fflush(stdout);
      recon.pendente = 0; recon.esgotou = 1;
      falhou = 1;
    } else if (!(xtream_url_limitada(urlAtual) && (reconErroCod == 403 || reconErroCod == 458 || reconErroCod == 509)) &&
        reconPermitida && urlAtual[0] && (reconIniciou || recon.tentativa) &&
        nv_recon_erro(&recon, rede, SDL_GetTicks(),
                      eraRecarga ? recarregarPosMs / 1000.0 : pos)) {
      if (!antes && !eraRecarga) {
        reconAudio = audioAtual; reconLeg = legAtual;
        reconPausado = pausaPedida;
      }
      if (recon.tentativa != antes) {
        printf("[video] conexao caiu (%d): tentativa %d/%d, espera %u ms\n",
               reconErroCod, recon.tentativa, NV_RECON_MAX,
               nv_recon_espera_ms(recon.tentativa));
        fflush(stdout);
      }
      bufferando = 0;
    } else {
      if (recon.esgotou) { printf("[video] reconexao: desistiu depois de %d tentativas\n", NV_RECON_MAX); fflush(stdout); }
      falhou = 1;
    }
  }
  if (falhou) recarregarPausa = -1;
  if (nv_recon_vencida(&recon, SDL_GetTicks())) {
    printf("[video] reconectando: alvo %.0fs, tentativa %d\n", recon.alvo, recon.tentativa);
    fflush(stdout);
    // Tracks, position and pause live in the player, which stays: nothing to apply again afterwards.
    if (mRepreparar && prontoLoad && primeiroQuadro && recarregarPausa < 0 && recon.tentativa < NV_RECON_MAX) {
      reconMacio = 1;
      kSemArg(mRepreparar);
      return;
    }
    reconFaixasPend = 1;
    reconBuscarMs = recarregarPausa < 0 && recon.alvo > 1.0 ? (int)(recon.alvo * 1000.0) : -1;
    if (!abrirSessao(recarregarPausa >= 0 ? recarregarPosMs :
                     (int)(recon.alvo * 1000.0), 0))
      { reconErroCod = -1; reconErroPend = 1; }
    else if (recarregarPausa > 0) video_pausar(1);
    else if (recarregarPausa < 0 && reconPausado) {
      // abrirSessao starts playing. Queuing pause right after opening
      // keeps the state of a seek made while paused; the resume seek above
      // accepts prontoLoad even without EV_TOCANDO.
      pausaPedida = 1; pausaVista = 0;
      kInt(mPausar, 1);
    }
  }
}
void video_parar(void) {
  novaRetomada(-1);
  limparImagem();
  capmkv_zerar();   // a chapter thread in flight does not feed the next title
  nv_recon_zerar(&recon); reconMacio = 0;
  reconErroPend = 0; reconErroVideo = 0; reconFaixasPend = 0; reconBuscarMs = -1; reconPausado = 0;
  recarregarPausa = -1;
  if (ativo) {
    // Episode change: the consumer has already taken the next buffer. Releasing the
    // current decoder must not cancel that preparation nor the opening token.
    JNIEnv *env = ambiente();
    if (preparoAdotar && env && mPararMantendoPreparo)
      kInt(mPararMantendoPreparo, (int)preparoAdotar);
    else { preparoAdotar = 0; kSemArg(mParar); }
  }
  ativo = prontoLoad = primeiroQuadro = tocando = 0; superficieEstavel = 0;
  pausaPedida = pausaVista = 0;
  tex_pressao_reproducao(0);
}
// NULL when the host is older than this method.
void video_retida(int on) { if (mRetida) kInt(mRetida, on ? 1 : 0); }
void video_pausar(int p) {
  pausaVista = 0; pausaPedida = p ? 1 : 0;
  if (nv_recon_ativa(&recon)) reconPausado = pausaPedida;
  if (recarregarPausa >= 0) recarregarPausa = pausaPedida;
  kInt(mPausar, pausaPedida);
}
int video_pausa_confirmada(void) {
  return pausaPedida && pausaVista && !tocando && ativo && prontoLoad && primeiroQuadro &&
         !falhou && !terminou && !video_reconectando();
}

void video_volume(int pct) { kInt(mVolume, pct); }
// Casa: audio sync in ms (positive delays). faixas.c calls it.
void video_android_audio_atraso(int ms) { if (mAudioAtraso) kInt(mAudioAtraso, ms); }
void video_buscar(double s) {
  posMs = (int)(s * 1000.0);   // the bar must not go back while the seek runs
  if (nv_recon_ativa(&recon)) recon.alvo = s;   // Casa (2026-12-14): chosen during a drop, it is the point to come back to
  acaoMs = SDL_GetTicks();
  kInt(mBuscar, posMs);
  terminou = 0;
}
// `encaixa` = 1: the frame FITS into the rectangle keeping the aspect ratio (letterbox bars),
// which is what the LG video plane and the Samsung LetterBox do with a
// plain window: the core relies on it (trailer "Original", window before the
// videoInfo). 0: the rectangle is exact, already computed with the aspect ratio (crop).
// LAST WINDOW DELIVERED (dedupe). The core sends the rectangle again when
// two aspect modes coincide in the same film: Fit width and Original
// on a 2.39:1, for example: and on every videoInfo reread; the TCL log
// (11/10) showed "1920x1037" requested twice in a row. Kotlin would do
// nothing with the repeat (identical layout) and dvtrace filled up with "changed" with no
// change. The trailer's reapply calls janelaKt DIRECTLY, outside the dedupe: it
// exists precisely to resend. abrirSessao resets it: each opening's SurfaceView starts
// with no window at all and must receive even an identical rectangle.
static void janelaKt(int x, int y, int w, int h, int encaixa) {
  JNIEnv *env = ambiente();
  if (!env) return;   // without JNI there is no delivery: the dedupe only remembers what arrived
  envX = x; envY = y; envW = w; envH = h; envEnc = encaixa; temEnv = 1;
  (*env)->CallStaticVoidMethod(env, gCls, mJanela, (jint)x, (jint)y, (jint)w, (jint)h, (jint)encaixa);
  fimChamada(env);
}
static void janelaSeMudou(int x, int y, int w, int h, int encaixa) {
  if (temEnv && x == envX && y == envY && w == envW && h == envH && encaixa == envEnc) return;
  janelaKt(x, y, w, h, encaixa);
}
int video_janela_pronta(void) {
  JNIEnv *env = ambiente();
  if (!env || !temEnv || !mJanelaPronta) return 0;
  int pronta = (*env)->CallStaticBooleanMethod(env, gCls, mJanelaPronta);
  fimChamada(env);
  return pronta;
}
void video_janela(int x, int y, int w, int h) { janelaSeMudou(x, y, w, h, 1); }

// SOURCE CROP BY THE ENLARGED DESTINATION RECTANGLE. Same math as the .tpk's ROI
// (video_tpk.c, #178): drawing the crop (sx,sy,sw,sh) inside
// (dx,dy,dw,dh) is the SAME as drawing the WHOLE frame in a larger rectangle,
// offset so the desired piece falls over the destination:
//   scale = dw/sw, dh/sh;  W,H = frame * scale;  X,Y = d - s * scale.
// Here the rectangle may extend off the screen and have a negative origin: Kotlin applies it by
// layout on the SurfaceView and the parent crops the excess, without the Tizen restriction.
static int ultX, ultY, ultW, ultH, temUlt;
void video_janela_fonte(int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh) {
  double qw = largura, qh = altura, ex, ey;
  int X, Y, W, H;

  // Without the frame dimensions there is no crop to compute: plain window (encaixa).
  if (qw < 2.0 || qh < 2.0 || sw <= 0 || sh <= 0) { temUlt = 0; video_janela(dx, dy, dw, dh); return; }
  // WHOLE frame into a destination the caller has already computed (Original fitted,
  // Stretch, Fit height): the destination is EXACT, it is not fitted again :
  // otherwise Stretch would turn into Original.
  if (sx <= 0 && sy <= 0 && sw >= (int)qw && sh >= (int)qh) { temUlt = 0; janelaSeMudou(dx, dy, dw, dh, 0); return; }

  ex = (double)dw / (double)sw;
  ey = (double)dh / (double)sh;
  W  = (int)(qw * ex + 0.5);
  H  = (int)(qh * ey + 0.5);
  X  = (int)(dx - sx * ex + (dx - sx * ex < 0 ? -0.5 : 0.5));
  Y  = (int)(dy - sy * ey + (dy - sy * ey < 0 ? -0.5 : 0.5));

  printf("[video] android recorte %d,%d %dx%d de %.0fx%.0f -> janela %d,%d %dx%d\n",
         sx, sy, sw, sh, qw, qh, X, Y, W, H);
  fflush(stdout);
  ultX = X; ultY = Y; ultW = W; ultH = H; temUlt = 1;
  janelaSeMudou(X, Y, W, H, 0);
}
int  video_recorte_fonte(void) { return 1; }
void video_recorte_reaplicar(void) { if (temUlt) janelaKt(ultX, ultY, ultW, ultH, 0); }
// Kotlin scales 1920x1080 of layout to the real layer; nothing to do here.
void video_escala_definir(int sw, int sh) { (void)sw; (void)sh; }

const char *video_url_atual(void) { return urlAtual; }
double video_pos(void) {
  // Reopening clears native position until READY; never publish zero as the
  // resume point to the source-renewal worker during that interval.
  return recon.tentativa && (!prontoLoad || reconBuscarMs >= 0 || recon.esgotou)
         ? recon.alvo : prontoLoad ? posMs / 1000.0 : 0;
}
double video_duracao(void) { return durMs / 1000.0; }
// MKV chapters read by a side thread (capmkv.c, 203-capitulos).
double video_creditos(void) { return capmkv_creditos(video_duracao()); }
int video_live_progresso(double *pos, double *fim) {
  int valido;
  pthread_mutex_lock(&travaRetomada);
  valido = ativo && liveProgressoValido;
  if (valido) {
    *pos = livePosMs / 1000.0;
    *fim = liveBufferValido ? liveBufferFimMs / 1000.0 : 0.0;
  }
  pthread_mutex_unlock(&travaRetomada);
  return valido;
}
double video_buffer_fim(void) {
  double pos, fim;
  /* Live only: preserve the existing VOD/subtitle preparation policy. */
  return video_live_progresso(&pos, &fim) && fim > 0.0 ? fim : 0.0;
}
unsigned video_live_segmento_ms(void) {
  unsigned ms;
  pthread_mutex_lock(&travaRetomada);
  ms = ativo ? liveSegmentoMs : 0;
  pthread_mutex_unlock(&travaRetomada);
  return ms;
}
int video_recuperando_live(void) {
  int recuperando;
  pthread_mutex_lock(&travaRetomada);
  recuperando = ativo && liveRecuperandoAte && (Sint32)(liveRecuperandoAte - SDL_GetTicks()) > 0;
  pthread_mutex_unlock(&travaRetomada);
  return recuperando;
}
unsigned video_bufferando_ms(void) {
  // Waiting to reconnect: the watchdog (app.c) does not switch the source.
  if (nv_recon_ativa(&recon)) return 0;
  return bufferando ? SDL_GetTicks() - bufferDesde : 0;
}
void video_definir_dv(int dv) { (void)dv; }
void video_definir_cabecalhos(const char *c) { snprintf(cabecalhos, sizeof cabecalhos, "%s", c ? c : ""); }
const char *video_cabecalhos(void) { return cabecalhos; }
void video_definir_mp4(int m) { (void)m; }
int  video_tocando(void) { return tocando; }
// 1 ONLY WITH IMAGE: this is what opens the hole (player_com_video). A source with no frame
// (audio only) falls back to the ANDROID_FURO_PRAZO_MS deadline after playback starts.
int  video_pronto(void) {
  Uint32 desde;
  if (!prontoLoad) return 0;
  if (primeiroQuadro) return 1;
  desde = tocandoDesde;
  return desde && tocando && SDL_GetTicks() - desde >= ANDROID_FURO_PRAZO_MS;
}
int  video_ativo(void) { return ativo; }
int  video_superficie_estavel(void) { return superficieEstavel; }
int  video_quadro_visto(void) { return primeiroQuadro; }
int  video_falhou(void) { return falhou; }
int  video_audio_nao_suportado(void) { return semDecoderAudio; }
int  video_seek_desistiu(void) { return 0; }
int  video_terminou(void) { return terminou; }
// Lost audio focus = pause (NvPlayer); there is no "another app with the video".
int  video_conflito_recurso(void) { return conflito; }
const char *video_erro_texto(void) { return falhou ? erroTxt : ""; }
int video_erro_decoder_codigo(void) { return falhou && reconErroVideo ? reconErroCod : 0; }
// Media3 does not give the announced decoder signal: the neutral values of the .tpk apply.
int  video_decoder_anunciou(void) { return 1; }

int  video_n_audio(void) { return nAudio; }
int  video_n_legenda(void) { return nLeg; }
const VideoFaixa *video_audio(int i) { return (i >= 0 && i < nAudio) ? &faixaAudio[i] : 0; }
const VideoFaixa *video_legenda(int i) { return (i >= 0 && i < nLeg) ? &faixaLeg[i] : 0; }
int  video_legenda_ordinal_mkv(int i) { return (i >= 0 && i < nLeg) ? faixaLeg[i].ordinalMkv : -1; }
// "No probe": without libass (NV_ASS_LIBASS) the MKV probe serves nothing.
// TODO when libass comes in: real probe, like video.c.
int  video_mkv_sondado(void) { return 2; }
void video_sondar_mkv_agora(void) {}
int  video_audio_atual(void) { return audioAtual; }
int  video_legenda_atual(void) { return legAtual; }
void video_escolher_audio(int i) {
  if (i < 0 || i >= nAudio) return;
  audioAtual = i;
  acaoMs = SDL_GetTicks();   // the switch rebuffers: not a network stall
  {
    JNIEnv *env = ambiente();
    if (!env) return;
    (*env)->CallStaticVoidMethod(env, gCls, mEscolher, (jint)0, (jint)faixaAudio[i].numero);
    fimChamada(env);
  }
}
void video_escolher_legenda(int i) {
  if (i >= nLeg) return;
  if (travaLeg) SDL_LockMutex(travaLeg);
  legAtual = i; legTexto[0] = 0; legAte = 0; imgsub_vivo_limpar();
  if (travaLeg) SDL_UnlockMutex(travaLeg);
  {
    JNIEnv *env = ambiente();
    if (!env) return;
    // -1 desliga a legenda no Kotlin.
    (*env)->CallStaticVoidMethod(env, gCls, mEscolher, (jint)1, (jint)(i >= 0 ? faixaLeg[i].numero : -1));
    fimChamada(env);
  }
}
int  video_legenda_nativa(char *d, int t) {
  if (!d || t < 2) return 0;
  d[0] = 0;
  if (!ativo || legAtual < 0 || !travaLeg) return 0;
  SDL_LockMutex(travaLeg);
  if (legTexto[0] && (Sint32)(legAte - SDL_GetTicks()) > 0) snprintf(d, (size_t)t, "%s", legTexto);
  SDL_UnlockMutex(travaLeg);
  return d[0] != 0;
}
void video_legenda_externa(const char *u) { (void)u; }
// The style delay applies to the embedded one: Kotlin stores and postpones the cues
// (positive delay only; advancing a cue that has not yet arrived does nothing).
void video_legenda_estilo(const VideoLegendaEstilo *e) {
  static int ultAtraso = 0x7fffffff;
  if (!e || e->atrasoMs == ultAtraso) return;
  ultAtraso = e->atrasoMs;
  {
    JNIEnv *env = ambiente();
    if (!env) return;
    (*env)->CallStaticVoidMethod(env, gCls, mEscolher, (jint)2, (jint)e->atrasoMs);
    fimChamada(env);
  }
}
int  video_tem_atmos(void) { return atmosAtual; }
int  video_tem_dolby_vision(void) { return dvAtual; }
const char *video_hdr(void) { return (const char *)hdrAtual; }
int  video_largura(void) { return largura; }
int  video_altura(void) { return altura; }
int  video_pode_forcar_sdr(void) { return 0; }
int  video_velocidade_suportada(void) { return mVelocidade != NULL && !velRecusada; }
void video_velocidade(int c) { if (!velRecusada) velPedida = (c <= 0 || c > 400) ? 100 : c; }
int  video_velocidade_atual(void) { return velRecusada ? 100 : velPedida; }
void video_velocidade_recusada(void) { velRecusada = 1; velPedida = 100; }   // o bombear manda o 100
// The Android bridge decodes to PCM at non-normal speeds, restoring encoded
// output eligibility at 1x. VelMedidor still verifies the actual media clock.
int  video_velocidade_bloqueada(void) { return 0; }
void video_forcar_sdr(void) {}
void video_encerrar(void) { video_parar(); }
#endif
