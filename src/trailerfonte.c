#include "trailerfonte.h"
#include "perfiltv.h"
#include "ajustes.h"
#include <stddef.h>

// Where each source plays. IMDb: the QUESTION to their API needs a Referer of imdb.com
// (403 without it) and does not send CORS to a wgt; on Samsung it goes through the
// recommendations service (/v1/trailer/imdb, #136); the MP4 that comes back plays in the
// <video> without a Referer. Without that service in the build, IMDb does not exist there.
// YouTube: there is an embedded player only where there is a page (Samsung); on LG the
// button opens the webOS browser (extras_trailer_abrir), which is not a trailer "in the app".
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif
static int imdbTizen = -1;   // -1: o que a build diz (NV_REC_URL)
void trailerfonte_definir_imdb_tizen(int sim) { imdbTizen = sim ? 1 : 0; }
int  trailerfonte_imdb_tizen(void) { return imdbTizen >= 0 ? imdbTizen : NV_REC_URL[0] != 0; }

static int existe(int fonte, int tizen) {
  switch (fonte) {
    case TRF_APPLE:   return 1;
    case TRF_IMDB:
#ifdef NV_VIDAA
      return !tizen;  // VIDAA: IMDb does not play (see the help of AJ_TRAILER_FONTE)
#else
      return !tizen || trailerfonte_imdb_tizen();
#endif
    case TRF_YOUTUBE:
#if defined(NV_VIDAA) && !defined(NV_UM_FIO)
      return 0;  // mt build: YouTube iframe falha com COEP isolado
#elif defined(__ANDROID__)
      (void)tizen; return 1;  // Casa: YouTube dentro do app (trailerytb.c)
#else
      return tizen;  // Tizen e VIDAA st: YouTube habilitado
#endif
    default:          return 0;
  }
}

int trailerfonte_ordem(int ajuste, int tizen, int ordem[3]) {
  // Today's order, and why: Apple is HLS matted up to 4K, no bars; IMDb is a 16:9 MP4 with
  // the bars built in, in the app's <video>; YouTube on Samsung is the embed that fails on
  // the AU7000 (#82/#86/#136). Best picture first, the one that fails most last, and all of
  // it INSIDE the app before the third-party iframe.
  static const int AUTO[3] = { TRF_APPLE, TRF_IMDB, TRF_YOUTUBE };
  int i, n = 0;
  if (ajuste == TRF_APPLE || ajuste == TRF_IMDB || ajuste == TRF_YOUTUBE) {
    if (existe(ajuste, tizen)) ordem[n++] = ajuste;
    return n;
  }
  // Valor desconhecido (ajustes.txt de outra versao) le como Automatico.
  for (i = 0; i < 3; i++)
    if (existe(AUTO[i], tizen)) ordem[n++] = AUTO[i];
  return n;
}

static int soIdioma;   // Casa (05/12/2026): vedi trailerfonte_definir_so_idioma

// .tpk: Apple la e so video (ver trailerfonte.h, trailerfonte_ordem_cheia).
#ifdef NV_TPK
static int imdbPrimeiroCheia = 1;
#else
static int imdbPrimeiroCheia = 0;
#endif
int  trailerfonte_imdb_primeiro_cheia(void) { return imdbPrimeiroCheia; }
void trailerfonte_definir_imdb_primeiro_cheia(int sim) { imdbPrimeiroCheia = sim ? 1 : 0; }

// IMDb moves to the front; the rest keeps its relative order. Only in Automatic: a source
// chosen in the setting is respected.
static void imdbNaFrente(int ajuste, int *ordem, int n) {
  int i, j;
  if (ajuste == TRF_APPLE || ajuste == TRF_IMDB || ajuste == TRF_YOUTUBE) return;
  for (i = 1; i < n; i++)
    if (ordem[i] == TRF_IMDB) {
      for (j = i; j > 0; j--) ordem[j] = ordem[j - 1];
      ordem[0] = TRF_IMDB;
      break;
    }
}

int trailerfonte_ordem_cheia(int ajuste, int tizen, int som, int ordem[3]) {
  int n = trailerfonte_ordem(ajuste, tizen, ordem);
  if (som && imdbPrimeiroCheia) imdbNaFrente(ajuste, ordem, n);
  return n;
}

// Highlight/poster on the home that can CONTINUE with sound on the title page (see
// trailerfonte.h). 1 only in the .tpk with NV_TRAILER_CONTINUA_DETALHE.
static int imdbPrimeiroDestaque = NV_TRAILER_CONTINUA_DETALHE;
int  trailerfonte_imdb_primeiro_destaque(void) { return imdbPrimeiroDestaque; }
void trailerfonte_definir_imdb_primeiro_destaque(int sim) { imdbPrimeiroDestaque = sim ? 1 : 0; }

int trailerfonte_ordem_destaque(int ajuste, int tizen, int ordem[3]) {
  int n = trailerfonte_ordem(ajuste, tizen, ordem);
  if (imdbPrimeiroDestaque) imdbNaFrente(ajuste, ordem, n);
  return n;
}

int trailerfonte_depois_destaque(int ajuste,int tizen,int qual) {
  int ordem[3],n=trailerfonte_ordem_destaque(ajuste,tizen,ordem);
  if (soIdioma) return 0;
  for(int i=0;i+1<n;i++)if(ordem[i]==qual)return ordem[i+1];
  return 0;
}

// Casa (05/12/2026): "solo la lingua scelta". Con questo acceso si apre solo
// il trailer YouTube nella lingua dei trailer; se non c'e', nessun trailer e
// resta l'immagine. Lo imposta chi sceglie (home, pagina del titolo).
void trailerfonte_definir_so_idioma(int sim) { soIdioma = sim ? 1 : 0; }
int  trailerfonte_so_idioma(void) { return soIdioma; }

static TrailerDecisao escolherNaOrdem(const int *ordem, int n, const TrailerCandidatos *c,
                                      const char **url, int *qual) {
  int i;
  if (url) *url = NULL;
  if (qual) *qual = 0;
  if (!c) return TRF_NENHUMA;
  if (soIdioma) {
    if (c->youtubeIdiomaPreferido < 0) return TRF_ESPERA;
    if (c->youtubeIdiomaPreferido > 0 && c->youtube && c->youtube[0]) {
      if (url) *url = c->youtube;
      if (qual) *qual = TRF_YOUTUBE;
      return TRF_ABRE;
    }
    return TRF_NENHUMA;
  }
  // Trailer audio (Ajustes): where YouTube plays, the TMDB trailer in the
  // chosen language beats the English Apple/IMDb, and a pending TMDB answer
  // holds the queue. Automatic order only; a fixed source is respected.
  if (n > 1 && c->youtubeIdiomaPreferido)
    for (i = 0; i < n; i++) if (ordem[i] == TRF_YOUTUBE) {
      if (c->youtubeIdiomaPreferido < 0) return TRF_ESPERA;
      if (!c->youtube || !c->youtube[0]) break;
      if (url) *url = c->youtube;
      if (qual) *qual = TRF_YOUTUBE;
      return TRF_ABRE;
    }
  for (i = 0; i < n; i++) {
    const char *u = NULL;
    int respondeu = 1;
    switch (ordem[i]) {
      case TRF_APPLE:
        if (c->appleFalhou) continue;   // ja deu erro nesta tentativa: cede
        u = c->apple; respondeu = c->appleRespondeu; break;
      case TRF_IMDB:    u = c->imdb;    respondeu = c->imdbRespondeu; break;
      case TRF_YOUTUBE: u = c->youtube; respondeu = c->youtubeRespondeu; break;
    }
    if (u && u[0]) {
      if (url) *url = u;
      if (qual) *qual = ordem[i];
      return TRF_ABRE;
    }
    if (!respondeu) return TRF_ESPERA;
  }
  return TRF_NENHUMA;
}

TrailerDecisao trailerfonte_escolher(int ajuste, int tizen, const TrailerCandidatos *c,
                                     const char **url, int *qual) {
  int ordem[3], n = trailerfonte_ordem(ajuste, tizen, ordem);
  return escolherNaOrdem(ordem, n, c, url, qual);
}

TrailerDecisao trailerfonte_escolher_cheia(int ajuste, int tizen, int som,
                                           const TrailerCandidatos *c,
                                           const char **url, int *qual) {
  int ordem[3], n = trailerfonte_ordem_cheia(ajuste, tizen, som, ordem);
  return escolherNaOrdem(ordem, n, c, url, qual);
}

TrailerDecisao trailerfonte_escolher_destaque(int ajuste, int tizen, const TrailerCandidatos *c,
                                              const char **url, int *qual) {
  int ordem[3], n = trailerfonte_ordem_destaque(ajuste, tizen, ordem);
  return escolherNaOrdem(ordem, n, c, url, qual);
}

int trailerfonte_depois(int ajuste, int tizen, int qual) {
  int ordem[3], n = trailerfonte_ordem(ajuste, tizen, ordem), i;
  if (soIdioma) return 0;
  for (i = 0; i + 1 < n; i++)
    if (ordem[i] == qual) return ordem[i + 1];
  return 0;
}

// The dubbed YouTube trailer opened first (Trailer audio): the fallback walks
// YouTube -> Apple -> IMDb, so a failed embed (153/timeout) still gets the
// English trailer. Order without YouTube: same as trailerfonte_depois.
int trailerfonte_depois_dublado(int ajuste, int tizen, int qual) {
  int ordem[3], n = trailerfonte_ordem(ajuste, tizen, ordem), i, j;
  if (soIdioma) return 0;
  for (i = 1; i < n; i++)
    if (ordem[i] == TRF_YOUTUBE) {
      for (j = i; j > 0; j--) ordem[j] = ordem[j - 1];
      ordem[0] = TRF_YOUTUBE;
      break;
    }
  for (i = 0; i + 1 < n; i++)
    if (ordem[i] == qual) return ordem[i + 1];
  return 0;
}

const char *trailerfonte_nome(int qual) {
  switch (qual) {
    case TRF_APPLE:   return "apple";
    case TRF_IMDB:    return "imdb";
    case TRF_YOUTUBE: return "youtube";
    default:          return "-";
  }
}

int trailerfonte_com_som(int tizen) {
#ifdef NV_VIDAA
  return 1;  // VIDAA: plain <video> sem problema de autoplay policy
#else
  return !tizen;  // Tizen: mudo; LG: som
#endif
}

int trailerfonte_ajuste(void) { return ajustes_trailer_fonte(); }
int trailerfonte_tizen(void) {
#ifdef __EMSCRIPTEN__
  return 1;
#else
  return 0;
#endif
}
