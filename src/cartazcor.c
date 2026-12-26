// Casa (2026-12-18): see cartazcor.h.
#include "cartazcor.h"
#include "dados.h"
#include "tex_cache.h"
#include <SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// 4096 slots, open addressing, ~16 KB. Full, the oldest region is simply overwritten: it is a cache.
#define CC_N 4096
// ok = 0: the url was looked at and has no colour (a logo, an empty decode): remembered so tex_cores, a scan
// of the cache under its lock, runs once per url and not every frame; never saved.
typedef struct { unsigned int h; unsigned char rgb[3], ok; } CcItem;
static CcItem tab[CC_N];
static int carregado, novos, gravando;
// tex_cores scans the cache under its lock: at most four first looks per frame (refilled by cartazcor_passo).
static int orcamento = 4;
static Uint32 ultGravacao;

static unsigned int hashUrl(const char *s) {
  unsigned int h = 2166136261u;
  while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
  return h ? h : 1u;
}
static CcItem *achar(unsigned int h, int criar) {
  unsigned int i = h & (CC_N - 1);
  for (int k = 0; k < 16; k++, i = (i + 1) & (CC_N - 1)) {
    if (tab[i].h == h) return &tab[i];
    if (!tab[i].h) return criar ? &tab[i] : NULL;
  }
  // 16 probes all taken by others: reuse the home slot (cache, not data).
  return criar ? &tab[h & (CC_N - 1)] : NULL;
}

static void carregar(void) {
  char *txt, *p, *fim;
  int n = 0;
  carregado = 1;
  txt = dados_ler("cartazcor.txt");
  if (!txt) return;
  for (p = txt; *p; p = fim) {
    unsigned int h, cor;
    fim = strchr(p, '\n');
    if (!fim) fim = p + strlen(p); else *fim++ = 0;
    if (sscanf(p, "%x %6x", &h, &cor) == 2 && h) {
      CcItem *it = achar(h, 1);
      it->h = h;
      it->rgb[0] = (cor >> 16) & 255; it->rgb[1] = (cor >> 8) & 255; it->rgb[2] = cor & 255;
      it->ok = 1;
      n++;
    }
  }
  free(txt);
  printf("[tex] %d cor(es) de cartaz de cartazcor.txt\n", n);
  fflush(stdout);
}

int cartazcor_obter(const char *url, float rgb[3]) {
  CcItem *it;
  if (!url || !url[0]) return 0;
  if (!carregado) carregar();
  it = achar(hashUrl(url), 0);
  if (!it || !it->ok) return 0;
  rgb[0] = it->rgb[0] / 255.0f; rgb[1] = it->rgb[1] / 255.0f; rgb[2] = it->rgb[2] / 255.0f;
  return 1;
}

void cartazcor_ver(const char *url) {
  static unsigned char c[16 * 16 * 4];
  unsigned int h;
  CcItem *it;
  float s[3] = { 0, 0, 0 }, peso = 0.0f, mx;
  if (!url || !url[0]) return;
  if (!carregado) carregar();
  h = hashUrl(url);
  if (achar(h, 0) || orcamento <= 0) return;
  orcamento--;
  if (!tex_cores(url, c)) return;
  for (int i = 0; i < 16 * 16; i++) {
    float a = c[i * 4 + 3] / 255.0f;
    s[0] += c[i * 4] * a; s[1] += c[i * 4 + 1] * a; s[2] += c[i * 4 + 2] * a; peso += a;
  }
  if (peso < 8.0f) {   // a logo or an empty decode: nothing to say, and nothing to ask again
    it = achar(h, 1); it->h = h; it->ok = 0;
    return;
  }
  for (int k = 0; k < 3; k++) s[k] /= peso * 255.0f;
  // MUTED AND DARK: the tone of the poster, never a bright block on a dark home. The brightest channel lands
  // between 0.12 and 0.30, the hue kept; a black poster stays at the skeleton's floor.
  mx = s[0] > s[1] ? (s[0] > s[2] ? s[0] : s[2]) : (s[1] > s[2] ? s[1] : s[2]);
  if (mx < 0.01f) { s[0] = s[1] = s[2] = 0.12f; }
  else {
    float alvo = mx * 0.45f;
    if (alvo < 0.12f) alvo = 0.12f;
    if (alvo > 0.30f) alvo = 0.30f;
    for (int k = 0; k < 3; k++) s[k] *= alvo / mx;
  }
  it = achar(h, 1);
  it->h = h;
  for (int k = 0; k < 3; k++) it->rgb[k] = (unsigned char)(s[k] * 255.0f + 0.5f);
  it->ok = 1;
  novos++;
}

static void *gravarFio(void *p) {
  dados_gravar_leve("cartazcor.txt", p);
  free(p);
  __atomic_store_n(&gravando, 0, __ATOMIC_SEQ_CST);
  return NULL;
}

void cartazcor_passo(int parado) {
  Uint32 agora = SDL_GetTicks();
  char *buf, *q;
  pthread_t t;
  pthread_attr_t at;
  orcamento = 4;
  if (!parado || novos <= 0 || __atomic_load_n(&gravando, __ATOMIC_SEQ_CST)) return;
  if (ultGravacao && agora - ultGravacao < 120000u) return;
  buf = malloc(CC_N * 16 + 1);
  if (!buf) return;
  q = buf;
  for (int i = 0; i < CC_N; i++) if (tab[i].h && tab[i].ok)
    q += sprintf(q, "%08x %02x%02x%02x\n", tab[i].h, tab[i].rgb[0], tab[i].rgb[1], tab[i].rgb[2]);
  *q = 0;
  ultGravacao = agora ? agora : 1u;
  novos = 0;
  __atomic_store_n(&gravando, 1, __ATOMIC_SEQ_CST);
  pthread_attr_init(&at);
  pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
  if (pthread_create(&t, &at, gravarFio, buf)) {
    __atomic_store_n(&gravando, 0, __ATOMIC_SEQ_CST);
    free(buf);
  }
  pthread_attr_destroy(&at);
}
