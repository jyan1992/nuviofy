// CAPTURE OF THE SEASON AND EPISODE ROWS of the title page, with no network at all.
//
// WHY THIS CAPTURE EXISTS, when tests/detail_secoes_shot.c is not enough: that one
// looks at the sections BELOW (audience and phrases) and pins a single series, all
// aired and with no history. What decides the quality of the two rows at the top
// are exactly the states it does not have:
//
//   a season with episodes THAT HAVE NOT AIRED YET: the card draws them the same
//     as an episode you just have not watched, and the list invites you to open
//     what does not exist;
//   a WHOLE season watched, and another with NOTHING watched: the two extremes of
//     the season progress line;
//   the history that DID NOT ARRIVE, which is different from "nothing watched" and
//     cannot be drawn as zero (vistoep_estado returns -1, see vistoep.h);
//   a 24-episode season, where the row really scrolls;
//   a MOVIE, which has neither season nor episode, and where both rows must
//     disappear completely.
//
// THE FLOOR IS THE WORK'S ART AT 15%, not a flat black. The rehearsal items carry
// `backdrop`, so detail.c follows the real path (desenhaArteDetalhe with
// `1 - 0.85 * pg`). A capture on a flat background approves a veil, a translucent
// badge and a progress bar that on the TV appear on top of a face. It has already
// happened in this repository.
//
// NO NETWORK: extras.h is intercepted by #define before the include of detail.c
// (same recipe as tests/detail_secoes_shot.c). The seen map comes from the REAL
// module (vistoep.c), seeded here by vistoep_definir: it is the same path the
// Trakt read uses, only without Trakt.
//
//   bash tests/detail_eps_shot.sh /tmp/nuvio-deteps
#include <SDL2/SDL.h>
#include "nvtmp.h"
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// --- INTERCEPTION OF extras.h ----------------------------------------------
// Only what the season and episode rows query. The rest of the module stays
// connected; these names are swapped BEFORE the include, so the swap applies to
// detail.c and to nothing else.
#define extras_pedir             fx_pedir
#define extras_carregando        fx_carregando
#define extras_n_temporadas      fx_n_temporadas
#define extras_temporada_numero  fx_temporada_numero
#define extras_n_eps             fx_n_eps
#define extras_ep_numero         fx_ep_numero
#define extras_ep_nota           fx_ep_nota
#define extras_n_comentarios     fx_n_comentarios
#define extras_n_comentarios_ep  fx_n_comentarios_ep
#define extras_n_relacionados    fx_n_relacionados
#define extras_n_colecao         fx_n_colecao
#define extras_n_estudios        fx_n_estudios
#define extras_n_trailers        fx_n_trailers
#define extras_trailer_yt        fx_trailer_yt
#define extras_trailer_nome      fx_trailer_nome
#define extras_trailer_miniatura fx_trailer_miniatura
#define extras_nota_trakt        fx_nota_trakt
#define extras_ep_visto          fx_ep_visto
#define extras_progresso_pronto  fx_progresso_pronto
#define extras_progresso_serie   fx_progresso_serie
#define extras_proximo_episodio  fx_proximo_episodio
#define extras_agenda_temporada  fx_agenda_temporada
#define extras_agenda_episodio   fx_agenda_episodio
#define extras_agenda_data       fx_agenda_data
#define extras_agenda_status     fx_agenda_status

// --- BLUR SPY (#133) ---------------------------------------------
// gfx_desfocado is swapped only inside detail.c: the spy notes WHICH art the page
// asked to blur and passes it on to the real module (gfx.c), which makes the real
// copy in GL. The capture shows the result, the spy proves the rule.
#define gfx_desfocado fx_desfocado
#define recomenda_ativo fx_recomenda_ativo
#define recomenda_n fx_recomenda_n
#define recomenda_item fx_recomenda_item

#include "text.h"
#include "plrui.h"
// Render the same frozen page with an intact backdrop as the glass reference.
static int fxIntactBackdrop;
static void fx_backdrop(GfxRect r, GLuint tex, GfxModo mode, float focus,
                        float px, float py, float radius, float cr, float cg,
                        float cb, float a, const GfxRect *holes, int n) {
  if (fxIntactBackdrop) gfx_rect(r, tex, mode, focus, px, py, radius, cr, cg, cb, a);
#ifndef NV_EP_BASELINE_BUILD
  else gfx_rect_furos(r, tex, mode, focus, px, py, radius, cr, cg, cb, a, holes, n);
#else
  else gfx_rect(r, tex, mode, focus, px, py, radius, cr, cg, cb, a);
  (void)holes; (void)n;
#endif
}
#define gfx_rect_furos fx_backdrop
static const char *fxTituloEsperado;
static int fxTituloDesenhado;
static const char *fxSinopseEsperada;
static int fxSinopseDesenhada;
static float fxTituloY, fxTituloH, fxPlayY, fxInfoY;
static void fx_icone(GfxRect r, const char *nome, float cr, float cg, float cb, float ca);
static float fx_kicker(const char *s, float x, float y, int r, int g, int b, float a);
static float fx_titulo_bloco(TxtEstilo estilo, const char *s, int r, int g, int b,
                            float x, float y, float larg, float leading,
                            float alpha, int maxLinhas);
#define txt_bloco fx_titulo_bloco
#define gfx_icone fx_icone
#define plrui_kicker fx_kicker
#include "trailer.h"
// NV_FPS trailer phase: the harness has no player, so fake "trailer live".
static int fxTrailerVivo;
static int fx_trailer_aberto(void) { return fxTrailerVivo; }
#define trailer_aberto fx_trailer_aberto
static Uint32 fxTick;
static Uint32 fx_ticks(void) { return getenv("NV_EP_PERF") || getenv("NV_EP_FINAL_SHOTS") ? fxTick : SDL_GetTicks(); }
#define SDL_GetTicks fx_ticks
#ifdef NV_REACAO_DETAIL_SOURCE
#include NV_REACAO_DETAIL_SOURCE
#else
#include "../src/detail.c"
#endif
#undef SDL_GetTicks
#undef gfx_rect_furos
#include "menu.h"
#include "ilha.h"
#undef txt_bloco
#undef gfx_icone
#undef plrui_kicker
#undef recomenda_ativo
#undef recomenda_n
#undef recomenda_item
static void fx_icone(GfxRect r, const char *nome, float cr, float cg, float cb, float ca) {
  if (ca > .3f && !strcmp(nome,"pl_play-f")) fxPlayY=r.y;
  gfx_icone(r,nome,cr,cg,cb,ca);
}
static float fx_kicker(const char *s, float x, float y, int r, int g, int b, float a) {
  if (a > .1f) fxInfoY=y;
  return plrui_kicker(s,x,y,r,g,b,a);
}
static float fx_titulo_bloco(TxtEstilo estilo, const char *s, int r, int g, int b,
                            float x, float y, float larg, float leading,
                            float alpha, int maxLinhas) {
  float height = txt_bloco(estilo,s,r,g,b,x,y,larg,leading,alpha,maxLinhas);
  if (fxTituloEsperado && s && !strcmp(s,fxTituloEsperado) && alpha > 0.3f) {
    assert(maxLinhas == 0); // The complete name is wrapped, never ellipsized.
    assert(y >= 109.0f && y + height < NV_TELA_H);
    fxTituloY = y;
    fxTituloH = height;
    fxTituloDesenhado++;
  }
  if (fxSinopseEsperada && s && !strcmp(s,fxSinopseEsperada) && alpha > 0.3f) {
    fxSinopseDesenhada++;
  }
  return height;
}

#undef gfx_desfocado
GLuint gfx_desfocado(GLuint src, const char *chave);
#define FX_DESF_MAX 64
static char fxDesf[FX_DESF_MAX][160];
static int  fxDesfN, fxDesfOk;
GLuint fx_desfocado(GLuint src, const char *chave) {
  GLuint t = gfx_desfocado(src, chave);
  int i;
  if (t) fxDesfOk++;
  for (i = 0; i < fxDesfN; i++) if (!strcmp(fxDesf[i], chave ? chave : "")) break;
  if (i == fxDesfN && fxDesfN < FX_DESF_MAX)
    snprintf(fxDesf[fxDesfN++], sizeof fxDesf[0], "%s", chave ? chave : "");
  return t;
}
static int fxDesfPediu(const char *chave) {
  for (int i = 0; i < fxDesfN; i++) if (!strcmp(fxDesf[i], chave)) return 1;
  return 0;
}

#include "dados.h"

// --- THE REHEARSAL SERIES -------------------------------------------------------
//
// T1: 10 episodes of 2024, all aired.
// T2: 12 episodes of 2025, all aired.
// T3: 24 WEEKLY episodes of 2026, the long season, airing: from E12 on it has not
//     aired yet, and that is what the TMDB schedule publishes
//     (next_episode_to_air = T3E12).
//
// THE CONSISTENCY OF THE SETUP IS PART OF THE TEST. The first version of this file
// put the next episode in T2 AND gave T3 past dates: a series that is still going
// to air T2 cannot have T3 on the air. The capture showed the result: 24 cards with
// "ESTREIA" and the watched badge on the same card. The defect was in the setup,
// not in the drawing, but it only showed up because the photo was looked at.
#define IMDB_SERIE "tt0903747"
#define IMDB_FILME "tt0133093"

static int fxRecomendacaoLigada;
int fx_recomenda_ativo(void) { return fxRecomendacaoLigada; }
int fx_recomenda_n(void) { return fxRecomendacaoLigada; }
int fx_recomenda_item(int i, RecItem *item) {
  if (!fxRecomendacaoLigada || i != 0) return 0;
  memset(item, 0, sizeof *item);
  snprintf(item->imdb, sizeof item->imdb, "%s", IMDB_FILME);
  snprintf(item->deNome, sizeof item->deNome, "Marina");
  snprintf(item->de, sizeof item->de, "nuvio:fixture");
  return 1;
}

#define T1_N 10
#define T2_N 12
#define T3_N 24
#define T3_PROX_EP 12         // first NOT aired of T3

static const int TEMP_NUM[3] = { 1, 2, 3 };
static const int TEMP_N[3]   = { T1_N, T2_N, T3_N };

// Estado do duble, trocado entre capturas.
static int agendaLigada = 1;   // o TMDB respondeu com next_episode_to_air?
static int progVis, progExib;  // extras_progresso_serie

void fx_pedir(const char *imdb, int serie, long tmdbId) {
  (void)imdb; (void)serie; (void)tmdbId;
}
int fxCarregandoLigado;
int fx_carregando(void)       { return fxCarregandoLigado; }
int fx_n_comentarios(void)    { return 0; }
int fx_n_comentarios_ep(void) { return 0; }
int fx_n_relacionados(void)   { return 0; }
int fx_n_colecao(void)        { return 0; }
int fx_n_estudios(void)       { return 0; }
int fx_nota_trakt(void)       { return 82; }

static int ehSerieDeEnsaio(void) {
  const CatItem *ci = cat_item(idx);
  return ci && !strcmp(ci->imdb, IMDB_SERIE);
}
// SERIES TRAILERS (#123): the row the series layout did not have. The first one is
// the most recent season's, as extras.c sorts it.
static int trailersLigados;
static const char *const TR_NOME[] = {
  "Season 3 Official Trailer", "Season 2 Teaser", "Season 1 Official Trailer" };
static const char *const TR_MINI[] = {
  "deploy/app/art/27.jpg", "deploy/app/art/07.jpg", "deploy/app/art/03.jpg" };
// Movie too: the row is the same in both layouts, and the focus on it too.
int fx_n_trailers(void) { return trailersLigados ? 3 : 0; }
const char *fx_trailer_yt(int i) { return (i >= 0 && i < fx_n_trailers()) ? "s3TrailerEN" : ""; }
const char *fx_trailer_nome(int i) { return (i >= 0 && i < fx_n_trailers()) ? TR_NOME[i] : ""; }
const char *fx_trailer_miniatura(int i) { return (i >= 0 && i < fx_n_trailers()) ? TR_MINI[i] : ""; }

int fx_n_temporadas(void) { return ehSerieDeEnsaio() ? 3 : 0; }
int fx_temporada_numero(int t) {
  return (t >= 0 && t < 3) ? TEMP_NUM[t] : 0;
}
int fx_n_eps(int t) {
  if (!ehSerieDeEnsaio() || t < 0 || t >= 3) return 0;
  return TEMP_N[t];
}
int fx_ep_numero(int t, int i) { (void)t; return i + 1; }
// Plausible and VARIED ratings: the card shows the "Trakt 8.1" badge only when there
// is a rating. An episode not yet aired has no rating, and the double must say so:
// inventing 7.8 for an episode that has not aired would be the defect the capture
// exists to catch.
int fx_ep_nota(int t, int i) {
  if (t == 2 && i + 1 >= T3_PROX_EP && agendaLigada) return 0;
  return 74 + ((i * 3 + t * 5) % 16);
}

// The Trakt map lives in vistoep.c in this test; extras_ep_visto is the OLD source
// and keeps answering "nao sei" ("don't know") so as not to compete with it.
int fx_ep_visto(int temporada, int episodio) { (void)temporada; (void)episodio; return 0; }
int fx_progresso_pronto(void) { return 0; }
int fx_proximo_episodio(int *t, int *e) { (void)t; (void)e; return 0; }
int fx_progresso_serie(int *vistosEp, int *exibidos) {
  if (progExib <= 0) return 0;
  if (vistosEp) *vistosEp = progVis;
  if (exibidos) *exibidos = progExib;
  return 1;
}

// THE SCHEDULE: TMDB says which is the NEXT episode to premiere. It is the only sign
// of "not aired yet" the page has without spending any request: see the note in
// desenhaEpisodio.
int fx_agenda_temporada(void) { return agendaLigada && ehSerieDeEnsaio() ? 3 : 0; }
int fx_agenda_episodio(void)  { return agendaLigada && ehSerieDeEnsaio() ? T3_PROX_EP : 0; }
const char *fx_agenda_data(void) {
  return agendaLigada && ehSerieDeEnsaio() ? "2026-09-23" : "";
}
const char *fx_agenda_status(void) {
  return ehSerieDeEnsaio() ? "returning series" : "Released";
}

// --- CATALOGO DE ENSAIO ------------------------------------------------------

static CatItem itens[2];
static CatEp   episodios[T1_N + T2_N + T3_N];

// Dates spelled out, as Cinemeta delivers them after desc_data_extenso. T3 airs on
// Tuesdays: the first eleven have already passed (today is 17/09/2026), and from E12
// on they are in the future, the same boundary the schedule publishes.
static const char *DATA_T3[T3_N] = {
  "7 de julho de 2026",       "14 de julho de 2026",
  "21 de julho de 2026",      "28 de julho de 2026",
  "4 de agosto de 2026",      "11 de agosto de 2026",
  "18 de agosto de 2026",     "25 de agosto de 2026",
  "1 de setembro de 2026",    "8 de setembro de 2026",
  "15 de setembro de 2026",   "23 de setembro de 2026",
  "30 de setembro de 2026",   "6 de outubro de 2026",
  "13 de outubro de 2026",    "20 de outubro de 2026",
  "27 de outubro de 2026",    "3 de novembro de 2026",
  "10 de novembro de 2026",   "17 de novembro de 2026",
  "24 de novembro de 2026",   "1 de dezembro de 2026",
  "8 de dezembro de 2026",    "15 de dezembro de 2026"
};

static const char *SINOPSE_ENSAIO =
  "Sinopse de enchimento do episodio, comprida o bastante para ocupar as tres "
  "linhas que o card reserva e mostrar onde o bloco corta, que e o unico jeito "
  "de julgar se o rodape ainda respira.";

static CatFileira filEnsaio;
static void montarCatalogo(void) {
  CatFileira fil;
  int i, t, n = 0;
  memset(itens, 0, sizeof itens);
  memset(episodios, 0, sizeof episodios);
  memset(&fil, 0, sizeof fil);

  snprintf(itens[0].titulo, sizeof itens[0].titulo, "Série de Ensaio");
  snprintf(itens[0].imdb, sizeof itens[0].imdb, IMDB_SERIE);
  snprintf(itens[0].tipo, sizeof itens[0].tipo, "series");
  snprintf(itens[0].genero, sizeof itens[0].genero,
           "Programa de TV · Drama · Suspense");
  snprintf(itens[0].meta, sizeof itens[0].meta, "2024 · 3 temporadas");
  snprintf(itens[0].sinopse, sizeof itens[0].sinopse,
           "Sinopse de enchimento, comprida o bastante para ocupar as linhas "
           "que o heroi reserva para ela e empurrar a pilha de meta para a "
           "base da tela, como acontece num titulo de verdade.");
  snprintf(itens[0].classificacao, sizeof itens[0].classificacao, "16");
  snprintf(itens[0].pais, sizeof itens[0].pais, "Brasil");
  // THE REAL FLOOR: the work's art, which detail.c fades at 15%. See the top.
  snprintf(itens[0].backdrop, sizeof itens[0].backdrop, "deploy/app/art/03.jpg");
  itens[0].nota = 89;
  for (t = 0; t < 3; t++) itens[0].temporadas[t] = TEMP_NUM[t];
  itens[0].nTemporadas = 3;
  for (i = 0; i < 6; i++) {
    snprintf(itens[0].elenco[i].nome, sizeof itens[0].elenco[i].nome,
             "Elenco de Ensaio %d", i + 1);
    snprintf(itens[0].elenco[i].papel, sizeof itens[0].elenco[i].papel,
             "Papel %d", i + 1);
  }
  itens[0].nElenco = 6;

  snprintf(itens[1].titulo, sizeof itens[1].titulo, "Filme de Ensaio");
  snprintf(itens[1].imdb, sizeof itens[1].imdb, IMDB_FILME);
  snprintf(itens[1].tipo, sizeof itens[1].tipo, "movie");
  snprintf(itens[1].genero, sizeof itens[1].genero, "Filme  \xc2\xb7  Ficção científica  \xc2\xb7  Ação");
  snprintf(itens[1].meta, sizeof itens[1].meta, "1999  \xc2\xb7  136 min");   // Cinemeta: minutos em ingles
  snprintf(itens[1].sinopse, sizeof itens[1].sinopse,
           "Sinopse de enchimento do filme, comprida o bastante para o bloco de "
           "texto do heroi ficar com a altura que tem num titulo de verdade.");
  snprintf(itens[1].classificacao, sizeof itens[1].classificacao, "14");
  snprintf(itens[1].pais, sizeof itens[1].pais, "United States, Australia");   // Cinemeta: ingles
  snprintf(itens[1].backdrop, sizeof itens[1].backdrop, "deploy/app/art/07.jpg");
  itens[1].nota = 87;
  for (i = 0; i < 6; i++) {
    snprintf(itens[1].elenco[i].nome, sizeof itens[1].elenco[i].nome,
             "Elenco de Ensaio %d", i + 1);
    snprintf(itens[1].elenco[i].papel, sizeof itens[1].elenco[i].papel,
             "Papel %d", i + 1);
  }
  itens[1].nElenco = 6;

  // NUVIO_SHOT_EN=1: the hero capture goes to the release notes in English. The title
  // becomes the one from the package's ART (27.jpg is the one of Locke & Key), with a
  // short synopsis written here, instead of a rehearsal name in Portuguese over another
  // work's art.
  { const char *en = getenv("NUVIO_SHOT_EN");
    if (en && *en == '1') {
      snprintf(itens[0].titulo, sizeof itens[0].titulo, "Locke & Key");
      snprintf(itens[0].genero, sizeof itens[0].genero, "TV Show · Drama · Fantasy");
      snprintf(itens[0].meta, sizeof itens[0].meta, "2020 · 3 seasons");
      snprintf(itens[0].sinopse, sizeof itens[0].sinopse,
               "After a family tragedy, three siblings move into their "
               "ancestral home and find magical keys hidden in its walls, "
               "each one unlocking a different power and a darker secret.");
      snprintf(itens[0].classificacao, sizeof itens[0].classificacao, "14");
      snprintf(itens[0].pais, sizeof itens[0].pais, "United States");
      snprintf(itens[0].backdrop, sizeof itens[0].backdrop, "deploy/app/art/27.jpg");
      itens[0].nota = 73;
    } }

  fil.ini = 0; fil.n = 2;
  snprintf(fil.titulo, sizeof fil.titulo, "Ensaio");
  snprintf(fil.tipo, sizeof fil.tipo, "series");
  cat_definir_tudo(itens, 2, &fil, 1);
  filEnsaio = fil;

  for (t = 0; t < 3; t++) {
    for (i = 0; i < TEMP_N[t]; i++) {
      CatEp *e = &episodios[n++];
      e->temporada = TEMP_NUM[t];
      e->episodio  = i + 1;
      snprintf(e->nome, sizeof e->nome, "Título do episódio %d", i + 1);
      snprintf(e->duracao, sizeof e->duracao, "%d min", 42 + (i % 7));
      if (!(t == 2 && i + 1 >= T3_PROX_EP)) { e->nota = 70 + (i * 7) % 20; e->notaImdb = 75 + (i * 5) % 20; }
      snprintf(e->sinopse, sizeof e->sinopse, "%s", SINOPSE_ENSAIO);
      if (t == 2) snprintf(e->data, sizeof e->data, "%s", DATA_T3[i]);
      else snprintf(e->data, sizeof e->data, "%d de março de %d",
                    1 + (i % 28), 2024 + t);
    }
  }
  cat_definir_episodios(0, episodios, n);
}

// --- SEEN MAP ----------------------------------------------------------
// Through the REAL module. `ate` = how many episodes of the season are marked as
// seen; the others enter as an EXPLICIT 0, which is what the Trakt read does
// (vistoep_ler_progresso writes both states). Not calling this function for a series
// leaves the map at "nao sei" ("don't know"), which is the fourth state and has its
// own capture.
static void semear(int temporada, int nEps, int ate) {
  int i;
  for (i = 1; i <= nEps; i++)
    vistoep_definir(IMDB_SERIE, temporada, i, i <= ate);
}

// --- CAPTURA -----------------------------------------------------------------

static SDL_Window *janela;
// Hidden window and drawing into an FBO (explorar_shot pattern): nothing appears on
// the screen of whoever runs it.
static GLuint fbo, fboTex;

static void gravar(const char *nome) {
  unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  int y;
  assert(pix);
  glFinish();
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4,
           1920 * 4);
  assert(IMG_SavePNG(s, nome) == 0);
  SDL_FreeSurface(s);
  free(pix);
  printf("captura: %s  (%d desenhos gfx no quadro)\n", nome, gfx_n_rect);
}

// One frame is not enough: text.c rasterizes at most TXT_POR_QUADRO lines per frame,
// and tex.c is still decoding the background art. Repeating is what the device does
// in the first frames of the screen.
static int parado, comMenu;
// NV_FPS: per-frame cost (CPU of updating and drawing, rasterized text, texture
// uploads, glass captures) for whoever is measuring.
#define FPS_MAX 4096
static int medindo, fpsN;
static struct { double ms, fill; int txt, upl, vid, rects, cheio; } fpsQ[FPS_MAX];
static void quadros(int n) {
  int i;
  for (i = 0; i < n; i++) {
    Uint64 t0 = SDL_GetPerformanceCounter();
    SDL_PumpEvents();
    tex_upl_n = 0; txt_rasterizadas = 0;
    // PUMP FIRST, as main.c does. Without this nothing decodes: the texture queue only
    // moves inside tex_bombear, and the capture would come out with the backdrop art and
    // the episode thumbnails in grey, back to the flat floor this file exists to avoid.
    tex_bombear(3);
    if (getenv("NV_EP_PERF") && !parado) fxTick += 16;
    if (!parado) detail_atualizar(1.0f / 60.0f, fx_ticks());
    if (fxTrailerVivo) trailerFade = 1.0f;
    txt_novo_quadro();
    tex_novo_quadro();
    gfx_novo_quadro();
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, 1920, 1080);
    glClearColor(NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
    gfx_sem_recorte();
    gfx_ambiente_preparar();
    glClear(GL_COLOR_BUFFER_BIT);
    gfx_ambiente(1.0f);
    detail_desenhar(fx_ticks());
    gfx_ambiente_descarregar();
    // MENU OVER THE PAGE (NV_MENU_SOBRE): the same order as app.c — page,
    // side menu on top, clock island last (always top-right).
    if (comMenu) {
      menu_atualizar(1.0f / 60.0f, SDL_GetTicks());
      if (menu_sobre()) { menu_pilula_mostrar(-1.0f); menu_desenhar(SDL_GetTicks()); }
      ilha_relogio_visivel(1);
      ilha_posicionar(1);
      ilha_desenhar(SDL_GetTicks());
    }
    if (medindo && fpsN < FPS_MAX) {
      glFinish();
      fpsQ[fpsN].ms = (SDL_GetPerformanceCounter() - t0) * 1000.0 / SDL_GetPerformanceFrequency();
      fpsQ[fpsN].txt = txt_rasterizadas; fpsQ[fpsN].upl = tex_upl_n;
      fpsQ[fpsN].vid = gfx_vidro_capturas; fpsQ[fpsN].fill = gfx_fill_gpu; fpsQ[fpsN].rects = gfx_n_rect; fpsQ[fpsN].cheio = gfx_n_cheio; fpsN++;
    }
  }
}
static int cmpMs(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}
// Closes the measurement window opened by fpsN = 0: one line per phase.
static void fpsRelata(const char *fase) {
  static double v[FPS_MAX];
  double soma = 0, pior = 0, fill = 0;
  int rects = 0, cheio = 0;
  int i, txt = 0, upl = 0, vid = 0, ip = 0;
  for (i = 0; i < fpsN; i++) {
    fill += fpsQ[i].fill; rects += fpsQ[i].rects; cheio += fpsQ[i].cheio; v[i] = fpsQ[i].ms; soma += v[i]; txt += fpsQ[i].txt; upl += fpsQ[i].upl; vid += fpsQ[i].vid;
    if (v[i] > pior) { pior = v[i]; ip = i; }
  }
  if (getenv("NV_FPS_Q"))
    for (i = 0; i < fpsN && i < 40; i++)
      if (fpsQ[i].ms > 1.5 || fpsQ[i].txt || fpsQ[i].upl)
        printf("  q%d %.2fms txt=%d upl=%d\n", i, fpsQ[i].ms, fpsQ[i].txt, fpsQ[i].upl);
  qsort(v, fpsN, sizeof *v, cmpMs);
  printf("[detfps] %-14s n=%d media=%.2f p95=%.2f pior=%.2f(q%d) ms txt=%d upl=%d vidro=%d fill=%.2f rects=%.0f cheias=%.1f\n",
         fase, fpsN, soma / fpsN, v[(int)(fpsN * 0.95)], pior, ip, txt, upl, vid, fill / fpsN, (double)rects / fpsN, (double)cheio / fpsN);
  fpsN = 0;
}

// Opens the page of item `i` and leaves the focus on SEASON `tc` (column of the season
// row). detail_atualizar rewrites `temporada` from the column on every frame, so setting
// the variable does nothing: the focus is what chooses.
static void abrir(int i, int tc) {
  HomeItem hi;
  memset(&hi, 0, sizeof hi);
  hi.indice = i;
  hi.rect.x = 0; hi.rect.y = 0; hi.rect.w = NV_TELA_W; hi.rect.h = NV_TELA_H;
  hi.titulo = itens[i].titulo;
  hi.genero = itens[i].genero;
  hi.meta = itens[i].meta;
  parado = 0;
  detail_abrir(&hi);
  nivel = 1;
  foco.fileira = SEC_TEMPORADAS;
  // The random episode button opened the row (#205): season t lives in column t+1; in a
  // movie the row does not exist and the column stays where it was.
  foco.coluna = secaoN(SEC_TEMPORADAS) > 0 ? tc + 1 : tc;
  quadros(120);
}

// Goes down to the episode row, in the requested column.
static void nosEpisodios(int col) {
  foco.fileira = SEC_EPISODIOS;
  foco.coluna = col;
  quadros(120);
}

// Compare the shared helper with the approved cached-line overdraw, including
// pixel snapping at fractional positions and fades used by the detail tabs.
static void checkTextWeight(void) {
  unsigned char expected[512 * 128 * 4], actual[sizeof expected];
  const float weights[] = {0, .5f, 1.0f, 1.1f, 1.4f};
  const TxtEstilo styles[] = {TXT_CAPTION2, TXT_CALLOUT, TXT_CAPTION};
  for (unsigned s = 0; s < sizeof styles / sizeof styles[0]; s++) {
    TxtLinha line = txt_linha(styles[s], "EPISODE 9 / Season / Info", 245, 199, 77, 255);
    assert(line.tex);
    for (unsigned w = 0; w < sizeof weights / sizeof weights[0]; w++) {
      for (int fade = 0; fade < 2; fade++) {
        float a = fade ? .43f : 1, x = fade ? 10.4f : 10;
        glClear(GL_COLOR_BUFFER_BIT);
        txt_desenhar_alpha(line, x, 980, a);
        if (weights[w] > .05f) txt_desenhar_alpha(line, x + weights[w] * .5f, 980, a);
        if (weights[w] > .9f) txt_desenhar_alpha(line, x + weights[w], 980, a);
        glReadPixels(0, 0, 512, 128, GL_RGBA, GL_UNSIGNED_BYTE, expected);
        glClear(GL_COLOR_BUFFER_BIT);
        txt_peso(line, x, 980, a, weights[w]);
        glReadPixels(0, 0, 512, 128, GL_RGBA, GL_UNSIGNED_BYTE, actual);
        int maxDelta = 0;
        for (unsigned i = 0; i < sizeof expected; i++) {
          int delta = abs((int)expected[i] - actual[i]);
          if (delta > maxDelta) maxDelta = delta;
        }
        // Separate framebuffer blends round to 8 bits after each copy.
        if (maxDelta > 2) {
          fprintf(stderr, "Typography mismatch: style=%d weight=%.2f alpha=%.2f delta=%d\n", styles[s], weights[w], a, maxDelta);
          assert(!"approved detail text weight changed");
        }
      }
    }
  }
  puts("[detail-weight] approved pixels preserved across styles, weights and fades");
}

// Freeze identical fixtures for the approved Modern and restored Standard cards.
static void episodeShots(const char *out) {
  unsigned char *rest = malloc(1920 * 1080 * 4);
  unsigned char *pixels = malloc(1920 * 1080 * 4);
  assert(rest && pixels);
  extras_carregar("deploy/app/art");
  dados_gravar("aparencia-20.txt", "1\n");
  for (int layout = 0; layout < 2; layout++) {
    char settings[700];
    snprintf(settings, sizeof settings, "%s/ajustes.txt", dados_dir());
    FILE *file = fopen(settings, "w"); assert(file);
    fprintf(file, "idioma 1\nhomeLayoutLocal %d\nvidroLocal 1\nbordaFocoCartaz 1\n"
                  "epTamanhoLocal 1\nselected_theme 2\nnotaEpisodio 3\n"
                  "escalaTextoVersaoLocal 1\nescalaTextoLocal 2\n", layout);
    fclose(file); ajustes_dir(dados_dir());
    assert(!ajustes_vidro() && ajustes_home_layout() == layout);
    montarCatalogo();
    snprintf(itens[0].sinopse, sizeof itens[0].sinopse,
             "After a family tragedy, three siblings move into their ancestral home "
             "and discover keys with unusual powers. Each discovery reveals another mystery.");
    snprintf(itens[0].genero, sizeof itens[0].genero, "Drama · Fantasy · Mystery");
    cat_definir_tudo(itens, 2, &filEnsaio, 1);
    for (int i = 0; i < T1_N; i++) {
      snprintf(episodios[i].thumb, sizeof episodios[i].thumb,
               "deploy/app/art/ep/27_1_%02d.jpg", i % 10 + 1);
      snprintf(episodios[i].nome, sizeof episodios[i].nome, "Episode title %d", i + 1);
      snprintf(episodios[i].sinopse, sizeof episodios[i].sinopse,
               "The family follows a new clue while an unexpected visitor changes their plans. "
               "As the mystery deepens, each discovery brings them closer to the truth "
               "and forces them to reconsider who they can trust.");
      snprintf(episodios[i].data, sizeof episodios[i].data, "March %d, 2024", i + 1);
    }
    if (layout == HOME_LAYOUT_PADRAO) {
      snprintf(episodios[1].data, sizeof episodios[1].data, "Wednesday, September 22, 2024");
      episodios[2].notaImdb = episodios[2].nota = 0;
    }
    cat_definir_episodios(0, episodios, T1_N + T2_N + T3_N);
    semear(1, T1_N, 3); abrir(0, 0); nosEpisodios(0);
    // Allow worker decode/reveal to settle before freezing both navigation states.
    for (int i = 0; i < 40; i++) { SDL_Delay(10); fxTick += 16; quadros(1); }
    parado = 1; fxTick = 10000;
    GfxRect card = {100, 100, epCardW(), epCardH()};
    GfxRect holes[N_ITENS * 2];
    int n = epFuros(holes);
    assert(layout == HOME_LAYOUT_MODERNA ? n > 0 : n == 0);
    for (int i = 0; i < n; i++) assert(holes[i].h <= epThumbH());
    for (int focused = 0; focused < 2; focused++) {
      memset(animFoco, 0, sizeof animFoco);
      animFoco[SEC_EPISODIOS][0] = focused;
      for (int warm = 0; warm < 3; warm++) {
        gfx_novo_quadro(); txt_novo_quadro(); gfx_sem_recorte();
        glClearColor(.02f, .02f, .025f, 1); glClear(GL_COLOR_BUFFER_BIT);
        desenhaEpisodio(card, 0, focused, 1, fxTick);
        assert(gfx_n_cheio == 0);
      }
      glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, focused ? pixels : rest);
      if (focused && layout == HOME_LAYOUT_MODERNA) {
        for (int y = 140; y < 420; y++) for (int x = 150; x < 690; x++)
          for (int channel = 0; channel < 4; channel++) {
            int p = ((1079 - y) * 1920 + x) * 4 + channel;
            assert(abs(rest[p] - pixels[p]) <= 1);
          }
      }
      quadros(3);
      char path[900];
      snprintf(path, sizeof path, "%s/final-%s-%s.png", out,
               layout ? "standard" : "modern", focused ? "foco" : "rest");
      gravar(path);
      assert(glGetError() == GL_NO_ERROR);
    }
  }
  free(rest); free(pixels);
  puts("PASS: episode PNGs, fixed Modern still pixels and thumbnail-only culling");
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : nvt("/nuvio-deteps");
  char nome[600];
  SDL_GLContext gl;

  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
#ifdef NV_LINUX_DESKTOP
  // Casa (2026-12-18): on Linux the shaders are GLES2 (gl_compat.h), so the context must be too (as homelayouts_shot.c).
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#else
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#endif
  janela = SDL_CreateWindow("Nuvio: temporadas e episodios", 0, 0, 64, 64,
                            SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  assert(janela);
  gl = SDL_GL_CreateContext(janela);
  assert(gl);
  glGenTextures(1, &fboTex);
  glBindTexture(GL_TEXTURE_2D, fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(16);
  gfx_icones_dir("deploy/app/art");   // o check do card visto e icone (#74)
  ajustes_iniciar();
  dados_iniciar("deploy/app/art");
  if (getenv("NV_EP_PERF")) dados_gravar("aparencia-20.txt", "1\n");
  // IN PORTUGUESE, and not in the factory default. `valor[AJ_IDIOMA]` starts at 1
  // (English) and the capture came out with "Season 2 / EPISODE 9 / Cast & Crew". What
  // needs judging here is the width of the phrases the owner sees on his TV, and it is
  // the Portuguese ones that are long ("ainda não exibidos" against "not aired yet").
  // Writing the file and calling ajustes_dir is the module's real path; there is no API
  // to pin an option from outside.
  { char cam[600]; FILE *f;
    snprintf(cam, sizeof cam, "%s/ajustes.txt", dados_dir());
    f = fopen(cam, "w");
    assert(f);
    if (getenv("NV_AVALIAR_SHOTS")) fprintf(f, "vidroLocal 1\n");
    // NUVIO_SHOT_IDIOMA=N switches the language of the captures that are not the
    // release-notes ones (0 pt ... 7 es; see idiomacod.h): useful to check translations.
    fprintf(f, "idioma %d\n", getenv("NUVIO_SHOT_IDIOMA") ? atoi(getenv("NUVIO_SHOT_IDIOMA")) : 0);
    if (getenv("NV_AJ")) fprintf(f, "%s\n", getenv("NV_AJ"));   // linhas cruas de ajustes.txt
    if (getenv("NV_APPLE_EP")) fprintf(f,"homeLayoutLocal %d\n",HOME_LAYOUT_DINAMICA);
    // #205: NV_EP_TAMANHO=0/1/2 captures the three sizes of the episode cards on the
    // Moderna layout (Pequeno/Small, Medio/Medium, Grande/Large).
    if (getenv("NV_EP_TAMANHO")) fprintf(f,"epTamanhoLocal %d\n",atoi(getenv("NV_EP_TAMANHO")));
    fclose(f);
    ajustes_dir(dados_dir()); }

  montarCatalogo();
  if (getenv("NV_674_SHOTS")) {
    itens[0].progresso = 0;
    cat_definir_tudo(itens, 2, &filEnsaio, 1);
    cat_definir_episodios(0, episodios, T1_N + T2_N + T3_N);
    semear(1, T1_N, T1_N); semear(2, T2_N, 8); semear(3, T3_N, 0);
    HomeItem hi = {0}; hi.indice = 0;
    detail_abrir(&hi); quadros(120);
    nivel = 1; foco.fileira = SEC_EPISODIOS;
    foco.coluna = foco.colunaLembrada[SEC_EPISODIOS];
    quadros(120);
    snprintf(nome, sizeof nome, "%s-pt-BR.png", saida); gravar(nome);
    return 0;
  }
  if (getenv("NV_AVALIAR_SHOTS")) {
    ajustes_definir_vidro(0);
    semear(1, T1_N, 3);
    reacao_nota_definir(IMDB_SERIE ":1:2", 9);
    abrir(0, 0); nosEpisodios(1); quadros(120);
    snprintf(nome, sizeof nome, "%s/episode-rating.png", saida); gravar(nome);
    nivel = 0; quadros(120);
    assert(reacao_detalhe_abrir(cat_item(0)));
    quadros(120);
    assert(reacao_aberta() && reacao_passo() == 0);
    snprintf(nome, sizeof nome, "%s/reacao-detalhe.png", saida); gravar(nome);
    SDL_Event ratingKey = {0};
    ratingKey.type = SDL_KEYDOWN; ratingKey.key.keysym.sym = SDLK_RETURN;
    assert(reacao_evento(&ratingKey, 1));
    assert(reacao_passo() == 2 && reacao_nota(IMDB_SERIE) == 8);
    ratingKey.key.keysym.sym = SDLK_ESCAPE;
    assert(reacao_evento(&ratingKey, 1));
    quadros(120);
    assert(!reacao_aberta() && reacao_nota(IMDB_SERIE) == 8);
    snprintf(nome, sizeof nome, "%s/reacao-detalhe-nota.png", saida); gravar(nome);
    foco.fileira = SEC_NOTAS; foco.coluna = 0; nivel = 1; quadros(120);
    SDL_Delay(200); quadros(3); // Finish the text gate's wall-clock fade.
    snprintf(nome, sizeof nome, "%s/title-rating.png", saida); gravar(nome);
    return 0;
  }
  if (getenv("NV_EP_FINAL_SHOTS")) { episodeShots(saida); return 0; }
  if (getenv("NV_EP_PERF")) {
    assert(ajustes_home_layout() == HOME_LAYOUT_MODERNA && ajustes_vidro());
    semear(1, T1_N, 3);
    for (int i = 0; i < T1_N; i++)
      snprintf(episodios[i].thumb, sizeof episodios[i].thumb,
               "deploy/app/art/%02d.jpg", i + 1);
    cat_definir_episodios(0, episodios, T1_N + T2_N + T3_N);
    abrir(0, 0); nosEpisodios(0);
    // Freeze animation/time so the before/after pixels can be compared.
    parado = 1;
    medindo = 1; fpsN = 0;
    quadros(8);
    fpsRelata("episode-rest");
    snprintf(nome, sizeof nome, "%s-episodes.png", saida); gravar(nome);
    int rects = gfx_n_rect;
    double fill = gfx_fill_gpu;
    assert(epVisiveis() >= 8);
    int count = gfx_n_rect;
    TxtLinha probe = txt_linha(TXT_CAPTION, "Layout probe", 255, 255, 255, 255);
    txt_desenhar_alpha(probe, 0, 0, 0);
    // Baseline lacks the alpha-zero guard: measure its full navigation too,
    // then fail the common cast budget below, rather than stopping this probe.
#ifndef NV_EP_BASELINE_BUILD
    assert(gfx_n_rect == count);
#endif
    // Measurement-only rating layout must submit no GL draws.
    notasui_fontes_altura(notasDados());
#ifndef NV_EP_BASELINE_BUILD
    assert(gfx_n_rect == count);
#endif
    parado = 0;
    medindo = 0;
    foco.fileira = SEC_ELENCO; foco.coluna = 0; quadros(120);
    const int castRects = gfx_n_rect;
    const double castFill = gfx_fill_gpu;
    int overBudget = rects > castRects || fill > castFill;
    int churn = 0, checked = 0;
    printf("[episode-cast] episodes=%d/%.3f cast=%d/%.3f\n",
           rects, fill, castRects, castFill);
    nosEpisodios(0);
    // Check the first frame of each focus move, not only settled frames.
    // First traversal admits newly visible cards; the warm return admits no
    // uploads/rasterizations. Repeat with zoom, whose texture size must stay fixed.
    int border = ajustes_rapido_op("bordaFocoCartaz");
    assert(border >= 0 && ajustes_borda_foco());
    for (int zoom = 0; zoom < 2; zoom++) {
      if (zoom) {
        assert(ajustes_rapido_passo(border, 1));
        assert(!ajustes_borda_foco());
        quadros(120); // Allow the new maximum thumbnail size once.
      }
      for (int pass = 0; pass < 2; pass++) {
        for (int step = 0; step < T1_N; step++) {
          int col = pass ? T1_N - 1 - step : step;
          foco.coluna = col;
          int uploads = 0, rasterizations = 0;
          for (int frame = 0; frame < 128; frame++) {
            quadros(1);
            uploads += tex_upl_n; rasterizations += txt_rasterizadas;
            if (gfx_n_rect > castRects || gfx_fill_gpu > castFill)
              printf("[episode-over] zoom=%d pass=%d col=%d frame=%d rect=%d fill=%.3f\n",
                     zoom, pass, col, frame, gfx_n_rect, gfx_fill_gpu);
            overBudget += gfx_n_rect > castRects || gfx_fill_gpu > castFill;
            checked++;
          }
          churn += uploads > (pass ? 0 : 2) || rasterizations > (pass ? 0 : 16);
          if (uploads || rasterizations)
            printf("[episode-move] zoom=%d pass=%d col=%d upl=%d txt=%d\n",
                   zoom, pass, col, uploads, rasterizations);
          if (col == T1_N - 1) {
            snprintf(nome, sizeof nome, "%s-%s-scroll.png", saida, zoom ? "zoom" : "ring");
            gravar(nome);
          }
        }
      }
    }
    printf("[episode-navigation] frames=%d over-cast=%d churn=%d\n",
           checked, overBudget, churn);
    fflush(stdout);
    assert(churn == 0);
    assert(overBudget == 0);
    checkTextWeight();
#ifndef NV_EP_BASELINE_BUILD
    // Frost samples the backdrop before the thumbnails, including the 68 px
    // fringe. Compare actual GL pixels with the same page without occlusion.
    nosEpisodios(0); parado = 1;
    setenv("NUVIO_SHOT_VIDRO_FOSCO", "1", 1);
    ajustes_teste_vidro_env();
    unsigned char *actual = malloc(1920 * 1080 * 4), *expected = malloc(1920 * 1080 * 4);
    assert(actual && expected && ajustes_vidro_fosco());
    gfx_vidro_sujar(); quadros(8);
    snprintf(nome, sizeof nome, "%s-frost.png", saida); gravar(nome);
    glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, actual);
    fxIntactBackdrop = 1;
    gfx_vidro_sujar(); quadros(8);
    glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, expected);
    int changed = 0;
    for (int i = 0; i < 1920 * 1080 * 4; i++) changed += abs(actual[i] - expected[i]) > 2;
    printf("[glass-backdrop] channels-differing-over-2=%d\n", changed);
    fflush(stdout);
    free(actual); free(expected);
    assert(changed == 0);
    GfxRect holes[N_ITENS * 2];
    assert(epFuros(holes) == 0);
#endif
    return 0;
  }
  if (getenv("NV_APPLE_EP")) {
    semear(1,2,T1_N);
    itens[0].temporada=1; itens[0].episodio=3;
    itens[0].progresso=45; itens[0].restanteMin=24;
    cat_definir_tudo(itens,2,&filEnsaio,1);
    cat_definir_episodios(0,episodios,T1_N+T2_N+T3_N);
    abrir(0,0); nosEpisodios(0);
    snprintf(nome,sizeof nome,"%s-apple-episodes.png",saida); gravar(nome);
    foco.fileira=SEC_ELENCO; foco.coluna=0; quadros(120);
    snprintf(nome,sizeof nome,"%s-apple-cast.png",saida); gravar(nome);
    HomeItem replacement={0}; replacement.indice=0;
    replacement.rect=(GfxRect){0,0,NV_TELA_W,NV_TELA_H};
    replacement.titulo=itens[0].titulo;
    assert(aberto && !saindo);
    detail_abrir(&replacement); assert(t==1.0f && pg==1.0f);
    carro=0; nivel=0; botao=0;
    // Casa (2026-12-18): the grouped action row is gone (697fd66d9), and with it the maisAcoes resets below; every action is a real
    // button now, so check the exact count from linhaAcoes and the List position after the optional ones.
    assert(nBotoes() == 3 + temInicio() + temLembrar() + temReacao() + !ehSerie() + temMais());
    assert(acaoEm(1+(temInicio()?1:0)+(temLembrar()?1:0))==ACAO_LISTA);
    quadros(120);
    // TextGate fades by wallclock time, unlike the frame-stepped springs.
    for (int step=0;step<20;step++) {SDL_Delay(16);quadros(1);}
    snprintf(nome,sizeof nome,"%s-hero-actions.png",saida); gravar(nome);
    carro=1; carCheia=0; nivel=0; botao=0;
    carN=2; carIdx[0]=0; carIdx[1]=1; carPos=carAplicado=0; carOff=0;
    carEsperaRect=0; cartao=carTxt=1; cartaoVel=carTxtVel=0;
    assert(epTempY() == 1160 && epRowY() == 1286);
    assert(epCardW()==420 && epCardH()==500 && epThumbH()==236);
    for (int step=0;step<25;step++) {SDL_Delay(16);quadros(1);}
    snprintf(nome,sizeof nome,"%s-actions-closed.png",saida); gravar(nome);
    botao=1+(temInicio()?1:0);
    for (int step=0;step<28;step++) {
      SDL_Delay(16);quadros(1);
      if (step==3 || step==10 || step==27) {
        snprintf(nome,sizeof nome,"%s-actions-open-%d.png",saida,step);gravar(nome);
      }
    }
    SDL_Event down = {0}; down.type=SDL_KEYDOWN; down.key.keysym.sym=SDLK_DOWN;
    botao=0; detail_evento(&down); assert(carCheia);
    // CAR_MOLA_PAG=9 settles below2% after0.8s;32frames still leave4.8%.
    for (int step=0;step<48;step++) {SDL_Delay(16);quadros(1);}
    assert(carTxt < .02f && cartao < .02f);
    down.key.keysym.sym=SDLK_LEFT; detail_evento(&down); assert(carPos==0 && !saindo);
    snprintf(nome,sizeof nome,"%s-carousel-expanded-series.png",saida); gravar(nome);
    replacement.indice=1; replacement.titulo=itens[1].titulo;
    detail_abrir(&replacement);
    carro=1; carCheia=1; nivel=0; botao=0;
    carN=2; carIdx[0]=0; carIdx[1]=1; carPos=carAplicado=1; carOff=1;
    carEsperaRect=0; cartao=carTxt=0; cartaoVel=carTxtVel=0;
    quadros(120);
    for (int step=0;step<20;step++) {SDL_Delay(16);quadros(1);}
    snprintf(nome,sizeof nome,"%s-carousel-expanded-film.png",saida); gravar(nome);
    down.key.keysym.sym=SDLK_RIGHT; botao=nBotoes()-1;
    detail_evento(&down); assert(carPos==1 && !saindo);
    // A compact artwork fixture makes the first-screen order reviewable.
    // Unknown logo language keeps the artwork without a duplicate caption.
    snprintf(itens[1].titulo,sizeof itens[1].titulo,"The Devil Wears Prada 2");
    snprintf(itens[1].logo,sizeof itens[1].logo,"deploy/app/art/logo/07.png");
    itens[1].logoIdiomaUrl[0]=itens[1].logoIdioma[0]=0;
    snprintf(itens[1].pais,sizeof itens[1].pais,"Brazil");
    snprintf(itens[1].direcao,sizeof itens[1].direcao,"Diretor de Ensaio");
    cat_definir_tudo(itens,2,&filEnsaio,1);
    detail_abrir(&replacement);
    carro=1; carCheia=1; nivel=0; botao=0;
    cartao=carTxt=0; cartaoVel=carTxtVel=0;
    for (int step=0;step<24;step++) {SDL_Delay(16);quadros(1);}
    snprintf(nome,sizeof nome,"%s-carousel-expanded-film-logo.png",saida); gravar(nome);
    // Stress the measured bottom limit with actual fonts and real wrapping:
    // foreign artwork, a complete long title, hidden large synopsis, resume,
    // country/direction and the received recommendation chip.
    snprintf(itens[1].titulo,sizeof itens[1].titulo,
      "Uma história extraordinariamente longa sobre a viagem de volta para casa e os amigos que encontramos pelo caminho através de mundos desconhecidos");
    snprintf(itens[1].sinopse,sizeof itens[1].sinopse,
      "Durante uma longa viagem de volta para casa, uma família precisa atravessar "
      "cidades desconhecidas e enfrentar escolhas difíceis. Quando antigos amigos "
      "reaparecem com notícias inesperadas, cada encontro revela uma parte esquecida "
      "de sua história. Entre lembranças, descobertas e caminhos que parecem não ter "
      "fim, eles aprendem a encontrar esperança nos pequenos gestos e decidem juntos "
      "qual futuro desejam construir. A jornada transforma o modo como enxergam o "
      "mundo e as pessoas que sempre estiveram ao seu lado.");
    snprintf(itens[1].logo,sizeof itens[1].logo,"deploy/app/art/logo/07.png");
    snprintf(itens[1].logoIdiomaUrl,sizeof itens[1].logoIdiomaUrl,"%s",itens[1].logo);
    snprintf(itens[1].logoIdioma,sizeof itens[1].logoIdioma,"en");
    snprintf(itens[1].pais,sizeof itens[1].pais,"Brazil");
    snprintf(itens[1].direcao,sizeof itens[1].direcao,"Diretor de Ensaio");
    itens[1].progresso=45; itens[1].restanteMin=92;
    cat_definir_tudo(itens,2,&filEnsaio,1);
    fxRecomendacaoLigada=1;
    detail_abrir(&replacement);
    carro=1; carCheia=1; nivel=0; botao=0;
    cartao=carTxt=0; cartaoVel=carTxtVel=0;
    quadros(120);
    for (int step=0;step<20;step++) {SDL_Delay(16);quadros(1);}
    fxTituloEsperado=itens[1].titulo; fxTituloDesenhado=0;
    fxSinopseEsperada=itens[1].sinopse; fxSinopseDesenhada=0;
    quadros(3);
    assert(fxTituloDesenhado>0 && fxSinopseDesenhada>0);
    assert(fxTituloY >= 109);
    assert(fxTituloY > fxPlayY + 24);

    printf("release1.7.4 localized caption after actions at %.0f; synopsis visible\n",fxTituloY);
    snprintf(nome,sizeof nome,"%s-carousel-expanded-film-long.png",saida); gravar(nome);
    puts("PASS: Apple episode/cast, Add reveal, expanded carousel and measured long movie captures"); return 0;
  }
  if (getenv("NUVIO_SHOT_TITULO")) {
    CatFileira fil=filEnsaio;
    snprintf(itens[1].titulo,sizeof itens[1].titulo,"O Senhor dos Anéis: A Sociedade do Anel");
    snprintf(itens[1].logo,sizeof itens[1].logo,"deploy/app/art/logo/01.png");
    snprintf(itens[1].logoIdiomaUrl,sizeof itens[1].logoIdiomaUrl,"%s",itens[1].logo);
    snprintf(itens[1].logoIdioma,sizeof itens[1].logoIdioma,"en");
    cat_definir_tudo(itens,2,&fil,1);
    fxTituloEsperado=NULL;abrir(1,0);nivel=0;SDL_Delay(400);quadros(120);
    fxTituloEsperado=itens[1].titulo;fxTituloDesenhado=0;quadros(3);
    assert(fxTituloDesenhado>0);assert(tex_obter_larg_qualquer(logoDe(idx),NV_DETW_LOGO_MAXW));
    snprintf(nome,sizeof nome,"%s-localizado.png",saida);gravar(nome);
    // Metadata can localize after opening; read the live catalog every frame.
    snprintf(itens[1].titulo,sizeof itens[1].titulo,"Uma história extraordinariamente longa sobre a viagem de volta para casa e os amigos que encontramos pelo caminho através de mundos desconhecidos");
    cat_definir_tudo(itens,2,&fil,1);fxTituloDesenhado=0;quadros(120);
    assert(fxTituloDesenhado>0);
    snprintf(nome,sizeof nome,"%s-longo.png",saida);gravar(nome);
    // A new opening resets the frozen artwork session, like a real title.
    itens[1].logo[0]=0;
    snprintf(itens[1].imdb,sizeof itens[1].imdb,"tt99887766");
    cat_definir_tudo(itens,2,&fil,1);fxTituloEsperado=NULL;
    abrir(1,0);nivel=0;SDL_Delay(400);quadros(120);
    fxTituloEsperado=itens[1].titulo;fxTituloDesenhado=0;quadros(3);
    assert(!logoDe(idx));
    assert(fxTituloDesenhado>0);
    snprintf(nome,sizeof nome,"%s-sem-logo.png",saida);gravar(nome);
    puts("detail title: live localized caption, complete wrapping and no-logo rendering passed");
    return 0;
  }

  // --- MENU OVER THE TITLE PAGE (owner 03/10, "pode abrir por cima"): Left
  //     on the first episode of S1 asks for the side menu; it opens ON TOP and
  //     the page keeps its focus/scroll; Right hands the focus back.
  //     NV_MENU_SOBRE=1 bash tests/detail_eps_shot.sh /Volumes/ExternalSSD/nv-ui-w14-shots/det
  if (getenv("NV_MENU_SOBRE")) {
    SDL_Event ev = {0};
    int f0, c0; float s0;
    semear(1, T1_N, 3);
    progVis = 3; progExib = T1_N + T2_N + (T3_PROX_EP - 1);
    abrir(0, 0); nosEpisodios(0);
    for (int step = 0; step < 20; step++) { SDL_Delay(16); quadros(1); }
    f0 = foco.fileira; c0 = foco.coluna; s0 = scrollY;
    ev.type = SDL_KEYDOWN; ev.key.keysym.sym = SDLK_LEFT;
    detail_evento(&ev);
    assert(!saindo && detail_pediu_menu());
    comMenu = 1;
    menu_abrir_sobre(1);
    detail_sob_menu(1);
    for (int step = 0; step < 6; step++) { SDL_Delay(16); quadros(1); }
    snprintf(nome, sizeof nome, "%s-menu-sobre-abrindo.png", saida); gravar(nome);
    for (int step = 0; step < 40; step++) { SDL_Delay(16); quadros(1); }
    snprintf(nome, sizeof nome, "%s-menu-sobre-aberto.png", saida); gravar(nome);
    assert(aberto && !saindo && foco.fileira == f0 && foco.coluna == c0 && scrollY == s0);
    ev.key.keysym.sym = SDLK_RIGHT; menu_evento(&ev);
    assert(!menu_aberto() && !menu_escolheu());
    detail_sob_menu(0);
    for (int step = 0; step < 50; step++) { SDL_Delay(16); quadros(1); }
    assert(!menu_sobre());
    snprintf(nome, sizeof nome, "%s-menu-sobre-voltou.png", saida); gravar(nome);
    assert(aberto && !saindo && foco.fileira == f0 && foco.coluna == c0 && scrollY == s0);
    puts("menu over detail: page kept alive under the menu, Right returns");
    return 0;
  }

  // --- NV_FPS: per-frame cost when opening the series page and when moving from card to
  //     card in the episode row (complaint 205: "drop fps when u open detail page, and
  //     swipe between the episodes cards").
  //     NV_FPS=1 bash tests/detail_eps_shot.sh /tmp/x
  if (getenv("NV_FPS")) {
    SDL_Event ev = {0};
    semear(1, T1_N, 3); semear(2, T2_N, 0); semear(3, T3_N, 0);
    progVis = 3; progExib = T1_N + T2_N + (T3_PROX_EP - 1);
    medindo = 1; fpsN = 0;
    { HomeItem hi; memset(&hi, 0, sizeof hi);
      hi.rect.w = NV_TELA_W; hi.rect.h = NV_TELA_H;
      hi.titulo = itens[0].titulo; hi.genero = itens[0].genero; hi.meta = itens[0].meta;
      detail_abrir(&hi); }
    nivel = 1;
    quadros(30); fpsRelata("abrir 0-30");
    quadros(120); fpsRelata("abrir 30-150");
    foco.fileira = SEC_EPISODIOS; foco.coluna = 0;
    quadros(120); fpsRelata("foco-eps");
    for (int k = 0; k < 8; k++) {
      ev.type = SDL_KEYDOWN; ev.key.keysym.sym = SDLK_RIGHT; detail_evento(&ev);
      ev.type = SDL_KEYUP; detail_evento(&ev);
      quadros(24);
    }
    fpsRelata("passa-cards");
    snprintf(nome, sizeof nome, "%s-fps.png", saida); gravar(nome);
    // Hero trailer live (queixa 205: 22-30 fps on the TCL while it plays): the
    // video sits under the GL surface, so every full-screen layer drawn over
    // it is paid in the compositor. Hero focus, page at rest.
    nivel = 0; foco.fileira = SEC_TEMPORADAS; foco.coluna = 0;
    fxTrailerVivo = 1; fpsN = 0;
    quadros(120); fpsRelata("trailer-vivo");
    snprintf(nome, sizeof nome, "%s-fps-trailer.png", saida); gravar(nome);
    // Carousel card at rest (cartao=1) with the trailer live: where the TCL
    // sat for the 22-30 fps. Fake the carousel, same as the app opening a card.
    carro = 1; carN = 2; carIdx[0] = 0; carIdx[1] = 1; carPos = carAplicado = 0; carOff = 0;
    carEsperaRect = 0; carCheia = 0; nivel = 0; botao = 0;
    cartao = carTxt = 1; cartaoVel = carTxtVel = 0;
    fpsN = 0; quadros(60); fpsRelata("trailer-cartao");
    if (getenv("NV_FPS_RASTRO")) { gfx_rastro_grandes = 1; quadros(1); gfx_rastro_grandes = 0; }
    snprintf(nome, sizeof nome, "%s-fps-trailer-cartao.png", saida); gravar(nome);
    // NV_FPS_CHEIAS_MAX=N: fail when the live-trailer page OR card submits more
    // than N full-screen fills per frame (gfx_n_cheio, the [quadro-des] "cheias").
    if (getenv("NV_FPS_CHEIAS_MAX")) {
      int n = 0, i, mx = atoi(getenv("NV_FPS_CHEIAS_MAX"));
      for (i = 0; i < 60; i++) { quadros(1); n += gfx_n_cheio; }
      printf("[detfps] trailer-cartao cheias=%.1f max=%d\n", n / 60.0, mx);
      return n / 60.0 > mx ? 1 : 0;
    }
    return 0;
  }

  // --- 1. HISTORY DID NOT ARRIVE. Nothing was seeded: vistoep_estado returns -1 for
  //        everything. No check, and the season cannot claim "0 seen".
  progVis = progExib = 0;
  abrir(0, 0);
  snprintf(nome, sizeof nome, "%s-1-t1-sem-historico.png", saida);
  gravar(nome);

  // --- 2. NOTHING SEEN, but KNOWN: the map exists and says 0. It is another state.
  semear(1, T1_N, 0);
  semear(2, T2_N, 0);
  semear(3, T3_N, 0);
  progVis = 0; progExib = T1_N + T2_N + (T3_PROX_EP - 1);
  abrir(0, 0);
  snprintf(nome, sizeof nome, "%s-2-t1-nada-visto.png", saida);
  gravar(nome);

  // --- 3. TEMPORADA INTEIRA VISTA.
  semear(1, T1_N, T1_N);
  progVis = T1_N; progExib = T1_N + T2_N + (T3_PROX_EP - 1);
  abrir(0, 0);
  snprintf(nome, sizeof nome, "%s-3-t1-tudo-visto.png", saida);
  gravar(nome);

  // --- 4. THE LONG SEASON IS AIRING, with the focus ON THE SEASON: the line above the
  //        pills has to give the three counts at once.
  semear(3, T3_N, T3_PROX_EP - 1);      // everything that has already aired, seen
  progVis = T1_N + (T3_PROX_EP - 1); progExib = T1_N + T2_N + (T3_PROX_EP - 1);
  abrir(0, 2);
  snprintf(nome, sizeof nome, "%s-4-t3-temporada-em-exibicao.png", saida);
  gravar(nome);

  // --- 5. THE SAME T3 with the focus ON THE BORDER: the last aired and the first one
  //        that has not aired yet, side by side. It is the comparison that decides
  //        whether the mark works: a single card never proves a difference.
  nosEpisodios(T3_PROX_EP - 2);
  snprintf(nome, sizeof nome, "%s-5-t3-fronteira-exibido-e-nao.png", saida);
  gravar(nome);

  // --- 6. And the first NOT AIRED one IN FOCUS: the white ring on top of a card the
  //        person cannot open is the most dangerous case in the batch.
  nosEpisodios(T3_PROX_EP - 1);
  snprintf(nome, sizeof nome, "%s-6-t3-nao-exibido-focado.png", saida);
  gravar(nome);

  // --- 7. SCHEDULE MISSING (TMDB did not answer, or the series has no next published
  //        episode). The page must NOT guess: the same cards go back to being ordinary
  //        episodes, and that is right. Claiming "not aired" without a source is the
  //        defect PRODUCT.md forbids.
  agendaLigada = 0;
  abrir(0, 2);
  nosEpisodios(T3_PROX_EP - 2);
  snprintf(nome, sizeof nome, "%s-7-t3-sem-agenda.png", saida);
  gravar(nome);
  agendaLigada = 1;

  // --- 8. T2, a WHOLE season on the air and half seen: the common case, with no
  //        "not aired" clause at all.
  semear(2, T2_N, 5);
  progVis = T1_N + 5 + (T3_PROX_EP - 1);
  abrir(0, 1);
  snprintf(nome, sizeof nome, "%s-8-t2-metade-vista.png", saida);
  gravar(nome);

  // --- 9. T3 in the MIDDLE of the row: with 24 cards it really scrolls, and the seen
  //        check and the premiere mark must follow the scrolling.
  abrir(0, 2);
  nosEpisodios(15);
  snprintf(nome, sizeof nome, "%s-9-t3-meio-da-fileira.png", saida);
  gravar(nome);

  // --- 10. FILME: nem temporada nem episodio. As duas fileiras somem e a
  //         pagina empilha as secoes proprias do filme.
  abrir(1, 0);
  foco.fileira = SEC_ELENCO; foco.coluna = 0;
  quadros(120);
  snprintf(nome, sizeof nome, "%s-10-filme.png", saida);
  gravar(nome);

  // --- 13. SERIES WITH TRAILERS (#123): the stacked row below the cast, with the
  //         "Trailers" header, and the focus on the first card.
  trailersLigados = 1;
  abrir(0, 2);
  foco.fileira = SEC_TRAILERS; foco.coluna = 0;
  quadros(150);
  snprintf(nome, sizeof nome, "%s-13-serie-trailers.png", saida);
  gravar(nome);
  // --- 14. THE SAME series back on the episodes: seasons and episodes in the usual
  //         place, with the new row down below.
  nosEpisodios(3);
  snprintf(nome, sizeof nome, "%s-14-serie-trailers-episodios.png", saida);
  gravar(nome);
  // --- 15. MOVIE WITH TRAILERS, focus on the SECOND card: the highlight ring must
  //         appear only on it, and the first stays at rest.
  abrir(1, 0);
  foco.fileira = SEC_TRAILERS; foco.coluna = 1;
  quadros(150);
  snprintf(nome, sizeof nome, "%s-15-filme-trailers.png", saida);
  gravar(nome);
  trailersLigados = 0;

  // --- 11. HERO BUTTONS IN THE HIGHLIGHT COLOUR (20/09/2026: "nenhum botao ta ficando
  //         com a cor do accent", "no button is taking the accent colour"). Violet is
  //         DARK: the ink on it must come out WHITE. In 12, light crimson, dark ink.
  { char cam[600]; FILE *f;
    snprintf(cam, sizeof cam, "%s/ajustes.txt", dados_dir());
    f = fopen(cam, "w"); assert(f);
    fprintf(f, "idioma 1\nselected_theme 3\n"); fclose(f);   // in English: the release-notes capture
    ajustes_dir(dados_dir()); }
  abrir(0, 0);
  nivel = 0; botao = 0; quadros(120);
  snprintf(nome, sizeof nome, "%s-11-hero-violeta-primario.png", saida);
  gravar(nome);
  botao = 1; quadros(120);
  snprintf(nome, sizeof nome, "%s-11-hero-violeta-circular.png", saida);
  gravar(nome);
  { char cam[600]; FILE *f;
    snprintf(cam, sizeof cam, "%s/ajustes.txt", dados_dir());
    f = fopen(cam, "w"); assert(f);
    fprintf(f, "idioma 1\nselected_theme 7\n"); fclose(f);
    ajustes_dir(dados_dir()); }
  botao = 0; quadros(60);
  snprintf(nome, sizeof nome, "%s-12-hero-dourado-primario.png", saida);
  gravar(nome);

  // --- 20. DATA ON THE WAY (#172): synopsis and meta have not arrived yet. Expected:
  //         20a = frame 1, hero hidden by the text gate; 20b = skeleton of the bars
  //         (synopsis in 3 lines and the meta) reserving the height; 20c = the text
  //         arrived ~90 ms ago (middle of the switch); 20d = settled.
  { char sin0[900], gen0[160], meta0[160];
    snprintf(sin0, sizeof sin0, "%s", itens[1].sinopse);
    snprintf(gen0, sizeof gen0, "%s", itens[1].genero);
    snprintf(meta0, sizeof meta0, "%s", itens[1].meta);
    itens[1].sinopse[0] = itens[1].genero[0] = itens[1].meta[0] = 0;
    itens[1].nota = 0;
    cat_definir_tudo(itens, 2, &filEnsaio, 1);
    fxCarregandoLigado = 1;
    abrir(1, 0);
    nivel = 0; botao = 0;
    quadros(1);
    snprintf(nome, sizeof nome, "%s-20a-dados-portao.png", saida);
    gravar(nome);
    quadros(90); SDL_Delay(400); quadros(30);
    snprintf(nome, sizeof nome, "%s-20b-dados-esqueleto.png", saida);
    gravar(nome);
    snprintf(itens[1].sinopse, sizeof itens[1].sinopse, "%s", sin0);
    snprintf(itens[1].genero, sizeof itens[1].genero, "%s", gen0);
    snprintf(itens[1].meta, sizeof itens[1].meta, "%s", meta0);
    itens[1].nota = 87;
    cat_definir_tudo(itens, 2, &filEnsaio, 1);
    quadros(1); SDL_Delay(90); quadros(1);
    snprintf(nome, sizeof nome, "%s-20c-dados-troca.png", saida);
    gravar(nome);
    fxCarregandoLigado = 0;
    SDL_Delay(400); quadros(30);
    snprintf(nome, sizeof nome, "%s-20d-dados-assentado.png", saida);
    gravar(nome); }

  // --- 16/17. ENGLISH TRAILERS with crimson highlight (theme 7): the ring follows the
  //            chosen colour, not the factory white.
  trailersLigados = 1;
  abrir(0, 2);
  foco.fileira = SEC_TRAILERS; foco.coluna = 0;
  quadros(150);
  snprintf(nome, sizeof nome, "%s-16-serie-trailers-en.png", saida);
  gravar(nome);
  abrir(1, 0);
  foco.fileira = SEC_TRAILERS; foco.coluna = 1;
  quadros(150);
  snprintf(nome, sizeof nome, "%s-17-filme-trailers-en.png", saida);
  gravar(nome);
  trailersLigados = 0;

  // --- 18/19. BLURRING UNWATCHED (#133). The setting existed on the screen and in the
  //            count, and NOTHING read it: the card came out sharp on every platform.
  //            T2 gets a different still per episode (the spy identifies the card by
  //            its art) and is watched up to E5, as in step 8.
  //            18 = setting off: nothing requested blurred, sharp cards.
  //            19 = on: E1..E5 (seen, with a check) sharp; from E6 on blurred.
  { int t2ini = T1_N, k;
    static char stills[T2_N][64];
    for (k = 0; k < T2_N; k++) {
      snprintf(stills[k], sizeof stills[k], "deploy/app/art/ep/%s_1_%02d.jpg",
               k < 8 ? "00" : "01", k < 8 ? k + 1 : k - 7);
      snprintf(episodios[t2ini + k].thumb, sizeof episodios[0].thumb, "%s", stills[k]);
    }
    cat_definir_episodios(0, episodios, T1_N + T2_N + T3_N);
    semear(2, T2_N, 5);
    { char cam[600]; FILE *f;
      snprintf(cam, sizeof cam, "%s/ajustes.txt", dados_dir());
      f = fopen(cam, "w"); assert(f);
      fprintf(f, "idioma %d\nblurUnwatchedEpisodes 1\n", getenv("NUVIO_SHOT_IDIOMA") ? atoi(getenv("NUVIO_SHOT_IDIOMA")) : 0); fclose(f);
      ajustes_dir(dados_dir()); }
    assert(!ajustes_desfocar_nao_assistidos());
    fxDesfN = fxDesfOk = 0;
    abrir(0, 1);
    nosEpisodios(4);
    snprintf(nome, sizeof nome, "%s-18-t2-desfoque-desligado.png", saida);
    gravar(nome);
    assert(fxDesfN == 0);

    { char cam[600]; FILE *f;
      snprintf(cam, sizeof cam, "%s/ajustes.txt", dados_dir());
      f = fopen(cam, "w"); assert(f);
      fprintf(f, "idioma %d\nblurUnwatchedEpisodes 0\n", getenv("NUVIO_SHOT_IDIOMA") ? atoi(getenv("NUVIO_SHOT_IDIOMA")) : 0); fclose(f);
      ajustes_dir(dados_dir()); }
    assert(ajustes_desfocar_nao_assistidos());
    fxDesfN = fxDesfOk = 0;
    abrir(0, 1);
    nosEpisodios(4);
    snprintf(nome, sizeof nome, "%s-19-t2-desfoque-nao-assistidos.png", saida);
    gravar(nome);
    // Vistos: nunca pedidos desfocados.
    for (k = 0; k < 5; k++)
      if (fxDesfPediu(stills[k])) {
        printf("FALHA: E%d visto foi desfocado\n", k + 1);
        return 1;
      }
    // Not seen on screen (the focus on E5 leaves E6 and E7 to the right): blurred.
    if (!fxDesfPediu(stills[5]) || !fxDesfPediu(stills[6])) {
      printf("FALHA: E6/E7 nao vistos sairam nitidos (%d artes pedidas)\n", fxDesfN);
      return 1;
    }
    // And the copy really exists in GL, not just the request.
    if (fxDesfOk == 0) { printf("FALHA: gfx_desfocado nunca devolveu textura\n"); return 1; }
    printf("desfoque: %d artes desfocadas, %d desenhos com a copia pronta\n",
           fxDesfN, fxDesfOk);
  }

  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(janela);
  SDL_Quit();
  return 0;
}
