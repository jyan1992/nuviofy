#include "capmkv.h"
#include "mkvass.h"
#include "rede.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// #385: rede.c defines it; weak for the tests that swap rede.c for a stub.
__attribute__((weak)) void rede_lateral(int sim) { (void)sim; }

#define CAP_JANELA (320L * 1024)
#define CAP_TENTATIVAS 3
#define CAP_CACHE 4

int capmkv_espera_inicial_ms = 4000;
void (*capmkv_teste_antes_de_publicar)(void);
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static unsigned ger;                       // reproducao corrente
static double nomeado, ultimo;             // LG rule: name > last node in the last quarter

// URL ON THE HEAP, the size of the URL, and not char[512]: the player keeps up to 4096
// (video_tpk.c/video_android.c urlAtual) and a signed debrid/CDN link easily passes
// 512, above that, capmkv came back silently and the video had no chapters. There are
// CAP_CACHE entries: the cost is the real size of 4 URLs.
typedef struct { char *url; int n; MkvCap caps[MKV_MAX_CAPS]; } Entrada;
static Entrada cache[CAP_CACHE];
static int cacheProx;

static int urlMkvPossivel(const char *u) {
  // MP4/M4V has no Matroska Chapters: not even worth the descent.
  const char *q = strpbrk(u, "?#");
  size_t n = q ? (size_t)(q - u) : strlen(u);
  // Casa (2026-12-12): nor do a transport stream or a playlist. On a panel's recording (/timeshift/...ts) this second
  // connection pushed out the one that was playing: the picture stopped a few seconds after the resume.
  if ((n > 3 && !strncasecmp(u + n - 3, ".ts", 3)) || (n > 5 && !strncasecmp(u + n - 5, ".m3u8", 5))) return 0;
  return !(n > 4 && (!strncasecmp(u + n - 4, ".mp4", 4) || !strncasecmp(u + n - 4, ".m4v", 4)));
}

static int cacheLer(const char *url, MkvCap *caps, int max) {
  int i, n = -1;
  pthread_mutex_lock(&trava);
  for (i = 0; i < CAP_CACHE; i++)
    if (cache[i].url && !strcmp(cache[i].url, url)) {
      n = cache[i].n < max ? cache[i].n : max;
      if (n > 0) memcpy(caps, cache[i].caps, (size_t)n * sizeof *caps);
      break;
    }
  pthread_mutex_unlock(&trava);
  return n;
}
static void cacheGuardar(const char *url, const MkvCap *caps, int n) {
  Entrada *e;
  char *copia = strdup(url);
  if (!copia) {
    printf("[mkv] sem memoria para guardar no cache a URL de %zu bytes\n", strlen(url));
    fflush(stdout);
    return;
  }
  pthread_mutex_lock(&trava);
  e = &cache[cacheProx++ % CAP_CACHE];
  free(e->url);
  e->url = copia;
  e->n = n;
  if (n > 0) memcpy(e->caps, caps, (size_t)n * sizeof *caps);
  pthread_mutex_unlock(&trava);
}

static void dormir(int ms) {
  struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L };
  nanosleep(&t, NULL);
}
static int vale(unsigned g) { int v; pthread_mutex_lock(&trava); v = g == ger; pthread_mutex_unlock(&trava); return v; }

int capmkv_trechos(const MkvCap *caps, int n, IntroTrecho *out, int max) {
  int k = 0;
  double ini = 0, fim = 0, cred, previa;
  if (!caps || n < 1 || !out || max < 1) return 0;
  if (mkv_intro_nomeada(caps, n, &ini, &fim) && k < max) {
    out[k++] = (IntroTrecho){ini, fim, INTRO_ABERTURA, 0};
  }
  cred = mkv_creditos_nomeados(caps, n);
  previa = mkv_previa_nomeada(caps, n);
  if (cred > 1.0 && k < max) {
    out[k++] = (IntroTrecho){cred, previa > cred ? previa : 0.0, INTRO_CREDITOS, 0}; // 0 = ate o fim
  }
  // The final preview is not credits: it only marks where the next-episode card may come up.
  if (previa > 1.0 && k < max) {
    out[k++] = (IntroTrecho){previa, 0.0, INTRO_PREVIA, 0};
  }
  return k;
}

// Publishes chapters. With `checa`, only if `g` is still the current playback: the
// check, the credits and the handover to the intro module stay in the SAME critical
// section that capmkv_zerar uses to invalidate and clear (review 2.0.3, finding 8).
// Lock order: capmkv -> intro (intro.c never calls capmkv).
static int publicar(const MkvCap *caps, int n, int checa, unsigned g) {
  IntroTrecho v[4];
  int k = n > 0 ? capmkv_trechos(caps, n, v, 4) : 0;
  double a, b;
  pthread_mutex_lock(&trava);
  if (checa && g != ger) { pthread_mutex_unlock(&trava); return 0; }
  nomeado = a = n > 0 ? mkv_creditos_nomeados(caps, n) : 0.0;
  ultimo = b = n > 0 ? mkv_creditos_ultimo(caps, n) : 0.0;
  if (k > 0) intro_definir_capitulos(v, k);
  pthread_mutex_unlock(&trava);
  if (n > 0) {
    printf("[mkv] %d capitulos; creditos nomeados em %.0fs, ultimo em %.0fs\n", n, a, b);
    fflush(stdout);
  }
  return 1;
}

void capmkv_aplicar(const MkvCap *caps, int n) { publicar(caps, n, 0, 0); }

double capmkv_creditos(double dur) {
  double a, b;
  pthread_mutex_lock(&trava); a = nomeado; b = ultimo; pthread_mutex_unlock(&trava);
  if (a > 1.0) return a;
  if (b > 1.0 && dur > 1.0 && b > dur * 0.75) return b;
  return 0.0;
}

// One read: the pre-fetch header (no network) or 320 KB; Chapters outside the window
// go through the SeekHead. `*recusa` = 1 when the server refused (back off).
static int lerUma(const char *url, MkvCap *caps, int max, int *recusa) {
  unsigned char *cab = NULL;
  long cabN = 0;
  int n = 0, st = 0, proprio = 0;
  *recusa = 0;
  if (!mkvass_cabecalho(url, &cab, &cabN) || !cab) {
    cab = (unsigned char *)rede_baixar_trecho_st(url, 20, 0, CAP_JANELA - 1, &cabN, &st, NULL, NULL, 0);
    proprio = 1;
    if (!cab) { *recusa = 1; return -1; }
  }
  st = -1;
  n = mkv_capitulos_alem(url, cab, cabN, caps, max, &st);
  free(cab);
  // st == -1: there was no extra request, the result (including 0) is final.
  // Extra request without 2xx: transport/CDN refused, back off and try again.
  if (!n && st != -1 && (st < 200 || st >= 300)) { *recusa = 1; return -1; }
  (void)proprio;
  return n;
}

typedef struct { unsigned g; char url[]; } Pedido;   // url do tamanho dela

static int lerComRecuo(const char *url, MkvCap *caps, int max, unsigned g, int esperaMs) {
  static const int RECUO_MS[CAP_TENTATIVAS] = { 0, 3000, 10000 };
  int t, n;
  for (t = 0; t < CAP_TENTATIVAS; t++) {
    int recusa = 0, ms = RECUO_MS[t] + (t == 0 ? esperaMs : 0);
    while (ms > 0) { int p = ms > 250 ? 250 : ms; dormir(p); ms -= p; if (g && !vale(g)) return -2; }
    n = lerUma(url, caps, max, &recusa);
    if (n >= 0) return n;                    // inclusive "arquivo sem capitulos"
    if (g && !vale(g)) return -2;
  }
  return -1;
}

static void *fio(void *arg) {
  Pedido *p = arg;
  MkvCap caps[MKV_MAX_CAPS];
  int n;
  rede_lateral(1);   // #385: leitura lateral ao video (ver rede.h)
  n = lerComRecuo(p->url, caps, MKV_MAX_CAPS, p->g, capmkv_espera_inicial_ms);
  if (n >= 0) {
    cacheGuardar(p->url, caps, n);      // per URL: counts even if the video has already changed
    if (capmkv_teste_antes_de_publicar) capmkv_teste_antes_de_publicar();
    if (n > 0 && !publicar(caps, n, 1, p->g)) {
      printf("[mkv] capitulos de um video anterior descartados\n");
      fflush(stdout);
    } else {
      printf("[mkv] capitulos (android/tpk): %d\n", n);
      fflush(stdout);
    }
  }
  free(p);
  return NULL;
}

void capmkv_zerar(void) {
  pthread_mutex_lock(&trava);
  ger++; nomeado = ultimo = 0.0;
  intro_definir_capitulos(NULL, 0);   // under the lock: no thread publishes in the middle
  pthread_mutex_unlock(&trava);
}

void capmkv_iniciar(const char *url) {
  Pedido *p;
  pthread_t t;
  MkvCap caps[MKV_MAX_CAPS];
  int n;
  capmkv_zerar();
  if (!url || !url[0] || !urlMkvPossivel(url)) return;
  n = cacheLer(url, caps, MKV_MAX_CAPS);
  if (n >= 0) { if (n > 0) capmkv_aplicar(caps, n); return; }
  { size_t tam = strlen(url) + 1;
    p = malloc(sizeof *p + tam);
    if (!p) {
      printf("[mkv] sem memoria para o pedido de capitulos (URL de %zu bytes)\n", tam - 1);
      fflush(stdout);
      return;
    }
    memcpy(p->url, url, tam); }
  pthread_mutex_lock(&trava); p->g = ger; pthread_mutex_unlock(&trava);
  if (pthread_create(&t, NULL, fio, p) == 0) pthread_detach(t); else free(p);
}

int capmkv_ler_agora(const char *url, MkvCap *caps, int max, int esperaMs) {
  int n = lerComRecuo(url, caps, max, 0, esperaMs);
  return n;
}
