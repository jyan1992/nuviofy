// LIVE TV RULES that do not depend on the network or on SDL: resolution read from the source
// or channel name, base name to find the FHD/HD/SD variants of the same channel, and the
// recommendations of the Live TV diagnostic (livetvdiag.c).
//
// Pure inline functions, so the test compiles on the Mac (tests/livetv_regras.sh).
#ifndef NV_LIVETV_REGRAS_H
#define NV_LIVETV_REGRAS_H

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

// Source preferences describe files for movies and episodes. Custom resources
// are not assumed to be VOD: live add-ons can use arbitrary resource names.
static inline int nv_tipo_vod(const char *tipo) {
  return tipo && (!strcasecmp(tipo, "movie") || !strcasecmp(tipo, "series"));
}

// Channel aliases and the live-event types used by Sports Streams/Nebula.
// This classifies playback; sports collections can remain on Home.
// Identify the request before choosing a source, not after opening the UI.
static inline int nv_tipo_canal(const char *tipo) {
  return tipo && (!strcasecmp(tipo, "channel") || !strcasecmp(tipo, "tv") ||
                  !strcasecmp(tipo, "channels") || !strcasecmp(tipo, "live") ||
                  !strcasecmp(tipo, "iptv") || !strcasecmp(tipo, "sport") ||
                  !strcasecmp(tipo, "sports"));
}

// --- resolucao -----------------------------------------------------------------
// Opcao de Ajustes "Resolucao principal": 0 Automatica, 1 4K, 2 1080p, 3 720p, 4 SD.
static inline int nv_res_opcao_altura(int opcao) {
  static const int A[] = { 0, 2160, 1080, 720, 480 };
  return opcao >= 0 && opcao <= 4 ? A[opcao] : 0;
}
static inline int nv_res_altura_opcao(int altura) {
  return altura >= 2160 ? 1 : altura >= 1080 ? 2 : altura >= 720 ? 3 : altura > 0 ? 4 : 0;
}

// Isolated word (no letter or number stuck to it on either side), case-insensitive.
static inline int nv_res_tem(const char *s, const char *t) {
  size_t n = strlen(t);
  const char *p;
  if (!s) return 0;
  for (p = s; *p; p++)
    if ((p == s || !isalnum((unsigned char)p[-1])) && !strncasecmp(p, t, n) &&
        !isalnum((unsigned char)p[n])) return 1;
  return 0;
}

// Height the NAME declares. Channel lists use a mark (4K/UHD, FHD, HD, SD) more than a
// number; a lone "HD" is 720. "FHD" is another word and does not match it. 0 = the name does
// not say.
static inline int nv_res_do_texto(const char *s) {
  if (!s || !*s) return 0;
  if (nv_res_tem(s, "4k") || nv_res_tem(s, "uhd") || nv_res_tem(s, "2160") ||
      nv_res_tem(s, "2160p")) return 2160;
  if (nv_res_tem(s, "fhd") || nv_res_tem(s, "1080") || nv_res_tem(s, "1080p") ||
      nv_res_tem(s, "1080i") || nv_res_tem(s, "fullhd")) return 1080;
  if (nv_res_tem(s, "hd") || nv_res_tem(s, "720") || nv_res_tem(s, "720p") ||
      nv_res_tem(s, "hd+")) return 720;
  if (nv_res_tem(s, "sd") || nv_res_tem(s, "480") || nv_res_tem(s, "480p") ||
      nv_res_tem(s, "576") || nv_res_tem(s, "576p")) return 480;
  return 0;
}

// 1 when the source is the preferred resolution. With no preference, or a source that does
// not say its height, nothing is "preferido" (the add-on's order counts on its own).
static inline int nv_res_preferida(int altura, int alvo) {
  return alvo > 0 && altura > 0 && altura == alvo;
}

// BASE NAME of the channel: the name without the resolution and codec marks, in lower case
// and with single spaces. "RO| CINEMAX FHD" and "RO| Cinemax HD" give "ro| cinemax"; that is
// how the variants of the same Xtream channel are found.
static inline void nv_nome_base(const char *nome, char *dst, size_t n) {
  static const char *const MARCAS[] = {
    "4k", "uhd", "2160p", "2160", "fhd", "fullhd", "1080p", "1080i", "1080",
    "hd+", "hd", "720p", "720", "sd", "576p", "576", "480p", "480",
    "hevc", "h265", "h.265", "h264", "h.264", "50fps", "60fps", NULL
  };
  size_t u = 0;
  const char *p = nome ? nome : "";
  int espaco = 0;
  if (!n) return;
  while (*p && u + 1 < n) {
    int k, pulou = 0;
    if (p == nome || !isalnum((unsigned char)p[-1])) {
      for (k = 0; MARCAS[k]; k++) {
        size_t m = strlen(MARCAS[k]);
        if (!strncasecmp(p, MARCAS[k], m) && !isalnum((unsigned char)p[m])) {
          p += m; pulou = 1; break;
        }
      }
    }
    if (pulou) { espaco = 1; continue; }
    if (*p == ' ' || *p == '\t' || *p == '-' || *p == '_' || *p == '(' || *p == ')' ||
        *p == '[' || *p == ']') {
      espaco = 1; p++; continue;
    }
    if (espaco && u) dst[u++] = ' ';
    espaco = 0;
    if (u + 1 < n) dst[u++] = (char)tolower((unsigned char)*p);
    p++;
  }
  dst[u] = 0;
}

// --- guide search ---------------------------------------------------------------
// Lower case without accents (Latin-1 in UTF-8: the accents of pt/es/fr/ro/de), so that
// "sportv" finds "SporTV" and "romania" finds "România". The rest passes through as it came
// (Cyrillic, CJK): it matches by byte equality.
static inline void nv_dobrar(const char *s, char *d, size_t n) {
  static const char *const MAPA_C3 =
    "aaaaaaaceeeeiiii" "dnooooo*ouuuuyts"   /* C3 80..9F (maiusculas) */
    "aaaaaaaceeeeiiii" "dnooooo/ouuuuyty";  /* C3 A0..BF (minusculas) */
  size_t u = 0;
  const unsigned char *p = (const unsigned char *)(s ? s : "");
  if (!n) return;
  while (*p && u + 1 < n) {
    if (p[0] == 0xC3 && p[1] >= 0x80 && p[1] <= 0xBF) { d[u++] = MAPA_C3[p[1] - 0x80]; p += 2; continue; }
    if (p[0] == 0xC4 || p[0] == 0xC5) {        // ă â ș ț ł ő...: the base letter
      // U+0100..U+017F, the base letter of each one (generated from NFD).
      static const char *const C4 = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkklllllll";
      static const char *const C5 = "lllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
      int i = p[1] - 0x80;
      const char *m = p[0] == 0xC4 ? C4 : C5;
      d[u++] = (i >= 0 && i < 64) ? m[i] : '?';
      p += 2; continue;
    }
    if (*p == 0xC8 && (p[1] == 0x98 || p[1] == 0x99)) { d[u++] = 's'; p += 2; continue; }  // Ș ș
    if (*p == 0xC8 && (p[1] == 0x9A || p[1] == 0x9B)) { d[u++] = 't'; p += 2; continue; }  // Ț ț
    d[u++] = (char)tolower(*p);
    p++;
  }
  d[u] = 0;
}
// `agulha` (ja dobrada) aparece em `palheiro` (crua)?
static inline int nv_contem_dobrado(const char *palheiro, const char *agulha) {
  char a[512];
  if (!agulha || !agulha[0]) return 0;
  nv_dobrar(palheiro, a, sizeof a);
  return strstr(a, agulha) != NULL;
}

// --- diagnostic recommendations -------------------------------------------
// What each tested channel gave. `formato`: 0 HLS, 1 TS. Times in ms, -1 = not measured.
// `kbpsFluxo` is the throughput measured on the channel itself (network up to the provider);
// `alturaVista` is what the pipeline/SPS reported.
enum { LTD_OK, LTD_SEM_RESPOSTA, LTD_HTTP, LTD_NAO_E_VIDEO, LTD_SEM_DECODER,
       LTD_ERRO_PLAYER, LTD_SEM_TESTE };
typedef struct {
  int formato;
  int tocou;            // o pipeline deu o primeiro quadro
  int testouPlayer;     // the pipeline was tried (0 on the Mac, or no time)
  int falha;            // LTD_*
  int quadroMs;         // load -> primeiro quadro
  int esperaMs;         // pedido -> primeiro byte (latencia)
  int kbpsFluxo;
  int alturaVista;
  int dezBits;          // SPS de 10 bits (H.264 High 10 / HEVC Main 10)
} LtdCanal;

typedef struct {
  int formato;          // 0 Automatico, 1 HLS, 2 TS (opcao de Ajustes)
  int resolucao;        // opcao de "Resolucao principal"
  int espera;           // 0 Automatica, 1 25 s, 2 45 s
  int kbpsMediana;      // da rede ate o provedor
  int latenciaMs;
  int tocaram[2], tentados[2];   // por formato
  int quadroMedioMs[2];
  int semDecoder, dezBits;
  int confianca;        // canais com medida de player
} LtdRecomendacao;

static inline int ltd_mediana(int *v, int n) {
  int i, j;
  if (n <= 0) return 0;
  for (i = 1; i < n; i++)
    for (j = i; j > 0 && v[j - 1] > v[j]; j--) { int t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
  return v[n / 2];
}

// RESOLUTION BY THROUGHPUT: a 1080p IPTV channel runs at 4-8 Mbps, 720p at 2-4, 4K at 15-25.
// Twice the top of the band is asked, to cope with the peaks and with the house network
// varying: 4K only with 40 Mbps, 1080p with 12, 720p with 6.
static inline int ltd_resolucao_pela_vazao(int kbps) {
  if (kbps <= 0) return 0;
  if (kbps >= 40000) return 1;
  if (kbps >= 12000) return 2;
  if (kbps >= 6000) return 3;
  return 4;
}

static inline void ltd_recomendar(const LtdCanal *c, int n, LtdRecomendacao *r) {
  int kb[64], lat[64], nk = 0, nl = 0, i, f, somaQ[2] = { 0, 0 }, nQ[2] = { 0, 0 };
  int maiorQ = 0;
  memset(r, 0, sizeof *r);
  for (i = 0; i < n && i < 64; i++) {
    f = c[i].formato ? 1 : 0;
    if (c[i].kbpsFluxo > 0) kb[nk++] = c[i].kbpsFluxo;
    if (c[i].esperaMs >= 0 && c[i].falha != LTD_SEM_RESPOSTA) lat[nl++] = c[i].esperaMs;
    if (c[i].testouPlayer) {
      r->tentados[f]++;
      r->confianca++;
      if (c[i].tocou) {
        r->tocaram[f]++;
        if (c[i].quadroMs > 0) {
          somaQ[f] += c[i].quadroMs; nQ[f]++;
          if (c[i].quadroMs > maiorQ) maiorQ = c[i].quadroMs;
        }
      }
    }
    if (c[i].falha == LTD_SEM_DECODER) r->semDecoder++;
    if (c[i].dezBits) r->dezBits++;
  }
  r->kbpsMediana = ltd_mediana(kb, nk);
  r->latenciaMs = ltd_mediana(lat, nl);
  for (f = 0; f < 2; f++) r->quadroMedioMs[f] = nQ[f] ? somaQ[f] / nQ[f] : 0;
  // FORMAT: whichever played more; on a tie with both playing, whichever opens first. With no
  // player measurement (Mac, or nothing tested), Automatico.
  if (r->tocaram[0] > r->tocaram[1]) r->formato = 1;
  else if (r->tocaram[1] > r->tocaram[0]) r->formato = 2;
  else if (r->tocaram[0] && r->quadroMedioMs[0] && r->quadroMedioMs[1])
    r->formato = r->quadroMedioMs[0] <= r->quadroMedioMs[1] ? 1 : 2;
  r->resolucao = ltd_resolucao_pela_vazao(r->kbpsMediana);
  // WAIT: the slowest channel that PLAYED decides. It opened close to the 15 s Xtream deadline
  // (or the 25 s one): it goes up one step so as not to cut off what was about to open. With no
  // slow one, the automatic one stays.
  r->espera = maiorQ > 20000 ? 2 : maiorQ > 11000 ? 1 : 0;
}

#endif
