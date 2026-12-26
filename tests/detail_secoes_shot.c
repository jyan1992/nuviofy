// CAPTURE OF THE TITLE PAGE WITH THE TWO NEW SECTIONS: audience (serieaud)
// and quotes + production card (seriefrases), with no network at all.
//
// WHY THIS CAPTURE EXISTS: tests/serieaud_shot.c and tests/seriefrases_shot.c
// are not enough. Those draw the panels ALONE, in a rectangle chosen by hand.
// This one answers something else, and it decides whether the wiring is sound:
//
//   does the section appear in the right place INSIDE the scrolling document?
//   does it push down what comes after (comments, studios) instead of falling
//     on top of it, as the Trakt section already fell on the cast avatars?
//   does what is seen BEFORE someone enters the section tell no lies?
//   does the highlight move with the D-pad?
//   does the EMPTY case, which is the common one in series (see the coverage
//     measured in seriefrases.h), read as information or as a defect?
//
// NO NETWORK AND NO CREDENTIAL, on purpose, and by two paths:
//
//   extras.h is INTERCEPTED by a #define before the include of detail.c (the same
//     recipe as tests/serieaud.c). The seasons and the per-episode ratings are
//     answered by the table in this file. So the capture does not depend on
//     Trakt being up or on the owner's token being alive, and it does not bring
//     into the frame the third-party content that the comments section would show.
//
//   serieaud and seriefrases read the DISK CACHE, and this file writes the cache
//     before opening the page. That is the real path of both modules (aplicarCache),
//     with zero requests: the same thing a second visit does.
//
// THE QUOTE TEXTS ARE FILLER, AND THIS IS DELIBERATE. They are not there to be
// read; they exercise the LIMITS of the panel: a quote that breaks into three
// lines, a one-line one, one WITHOUT an author (half of the Wikiquote quotes do
// not say who spoke) and one that overflows the SF_LINHAS ceiling and has to end
// in an ellipsis. The audience numbers, on the other hand, are the ones measured
// in the API on 16/09/2026 and copied from tests/serieaud_shot.c: an invented
// curve always looks pretty.
//
//   bash tests/detail_secoes_shot.sh /tmp/nuvio-detsec
//
// NUVIO_DADOS POINTS TO A TEMPORARY FOLDER, and the file itself refuses to run if
// dados_dir() is not that folder: it WRITES cache, and without the guard it would
// write inside the ~/.nuvio of whoever runs it.
#include <SDL2/SDL.h>
#include "nvtmp.h"
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// --- INTERCEPTION OF extras.h -----------------------------------------------
// Only what detail.c queries in the sections that matter here. The rest of the
// module stays connected normally; these names are swapped BEFORE the include, so
// the swap applies to detail.c and to nothing else.
#define extras_pedir            fx_pedir
#define extras_carregando       fx_carregando
#define extras_n_temporadas     fx_n_temporadas
#define extras_temporada_numero fx_temporada_numero
#define extras_n_eps            fx_n_eps
#define extras_ep_numero        fx_ep_numero
#define extras_ep_nota          fx_ep_nota
#define extras_n_comentarios    fx_n_comentarios
#define extras_n_comentarios_ep fx_n_comentarios_ep
#define extras_comentario_usuario  fx_com_usuario
#define extras_comentario_texto    fx_com_texto
#define extras_comentario_curtidas fx_com_curtidas
#define extras_comentario_nota     fx_com_nota
#define extras_n_relacionados   fx_n_relacionados
#define extras_relacionado_titulo fx_relacionado_titulo
#define extras_relacionado_ano    fx_relacionado_ano
#define extras_relacionado_poster fx_relacionado_poster
#define extras_n_colecao        fx_n_colecao
#define extras_colecao_nome     fx_colecao_nome
#define extras_colecao_titulo   fx_colecao_titulo
#define extras_colecao_ano      fx_colecao_ano
#define extras_colecao_tmdb     fx_colecao_tmdb
#define extras_colecao_capa     fx_colecao_capa
#define extras_colecao_fundo    fx_colecao_fundo
#define extras_colecao_sinopse  fx_colecao_sinopse
#define extras_colecao_poster   fx_colecao_poster
#define extras_colecao_sinopse_parte fx_colecao_sinopse_parte
#define extras_colecao_nota     fx_colecao_nota
#define extras_n_estudios       fx_n_estudios
#define extras_estudio_nome     fx_estudio_nome
#define extras_estudio_logo     fx_estudio_logo
#define extras_n_trailers       fx_n_trailers
#define extras_nota_trakt       fx_nota_trakt
#define extras_comentario_lingua fx_com_lingua
// TMDB record of the rehearsal film: the RAW values (English) that the network
// sends, so the capture proves the translation of status/country/duration
// (fix/detalhe-traducao).
#define extras_ficha_status       fx_ficha_status
#define extras_ficha_lancamento   fx_ficha_lancamento
#define extras_ficha_duracao      fx_ficha_duracao
#define extras_ficha_paises       fx_ficha_paises
#define extras_ficha_classificacao fx_ficha_classificacao

// Musicas: soundtrack fixture, no network (NV_MUSICA_ONLY).
#define mus_estado fx_mus_estado
#define mus_pedir  fx_mus_pedir
#define mus_url_celular fx_mus_url_celular

#include "../src/detail.c"

#include "dados.h"

// --- THE REHEARSAL SERIES ---------------------------------------------------
// 13 episodes in a season 2, with the ratings that Trakt publishes. The ratings
// come in through the table below (extras_ep_nota), and the watchers/plays through
// the disk cache: exactly the split of the real module, where the rating comes
// free from `seasons?extended=episodes,full` and the audience comes from /stats.
typedef struct { int ep, nota; long w, p; int com, vot; } Fix;

static const Fix SERIE_T2[] = {
  {  1, 81, 364060, 423111, 10, 3445 },
  {  2, 84, 361321, 418989, 13, 3467 },
  {  3, 79, 360700, 417529,  8, 3278 },
  {  4, 78, 358789, 416703, 20, 3236 },
  {  5, 79, 358206, 415361, 14, 3224 },
  {  6, 81, 356977, 413054, 23, 3232 },
  {  7, 80, 357109, 413444, 15, 3203 },
  {  8, 84, 355875, 412309, 22, 3254 },
  {  9, 83, 354997, 411444, 21, 3201 },
  { 10, 80, 354231, 409979, 22, 3110 },
  { 11, 83, 353772, 408180, 13, 3131 },
  { 12, 85, 353026, 406882, 28, 3147 },
  { 13, 85, 353462, 407430, 20, 3171 }
};
#define N_T2 ((int)(sizeof SERIE_T2 / sizeof SERIE_T2[0]))

#define IMDB_SERIE "tt0903747"
#define IMDB_FILME "tt0133093"
#define IMDB_VAZIO "tt0000009"

MusEstado fx_mus_estado(const char *imdb, int temp, MusAlbum *out) {
  (void)imdb; (void)temp;
  if (out) {
    memset(out, 0, sizeof *out);
    snprintf(out->titulo, sizeof out->titulo, "Dune: Part Two (Original Motion Picture Soundtrack)");
    snprintf(out->artista, sizeof out->artista, "Hans Zimmer");
    snprintf(out->capa, sizeof out->capa, "deploy/app/art/poster/07.jpg");
    out->n = 3;
    out->faixa[0].n = 1; snprintf(out->faixa[0].titulo, sizeof out->faixa[0].titulo, "Dream of Arrakis"); out->faixa[0].dur = 65;
    out->faixa[1].n = 2; snprintf(out->faixa[1].titulo, sizeof out->faixa[1].titulo, "Ripples in the Sand"); out->faixa[1].dur = 190;
    out->faixa[2].n = 3; snprintf(out->faixa[2].titulo, sizeof out->faixa[2].titulo, "A Time of Quiet"); out->faixa[2].dur = 312;
    for (int i = 0; i < 3; i++) snprintf(out->faixa[i].artista, sizeof out->faixa[i].artista, "Hans Zimmer");
  }
  return MUS_PRONTO;
}
void fx_mus_url_celular(char *dst, unsigned tam, const char *imdb, const char *titulo, int ano, int temp) {
  (void)imdb; (void)titulo; (void)ano; (void)temp;
  snprintf(dst, tam, "https://rec.test/m/#id=tt0000001");
}
static int musPedidos;
void fx_mus_pedir(const char *imdb, const char *t, int ano, int temp) {
  // The request goes out only with id and title; it records it as proof of "the page asks".
  if (imdb && imdb[0] && t && t[0]) musPedidos++;
  (void)ano; (void)temp;
}

// --- DUBLE DE extras ---------------------------------------------------------
void fx_pedir(const char *imdb, int serie, long tmdbId) {
  (void)imdb; (void)serie; (void)tmdbId;
}
int fx_carregando(void)       { return 0; }
// REHEARSAL COMMENTS, only on the film: capture 12 is the comment card at the new
// size (600x340, 19/09/2026), with one text that overflows the six lines and
// another that is short: the footer has to stay in the same place in both.
static int comentariosLigados;
static const char *const COM_USU[] = { "robertaajr", "demarisp", "kfilms" };
static const char *const COM_TXT[] = {
  "And the award for worst lighting in a movie goes to ... 'Do Not Enter'. This might not "
  "have been so awful if you could actually see anything that's happening. No, you know "
  "what, this still would've sucked either way. It starts off so darn slow and stupid. The "
  "movie essentially has no point and it's completely boring. We hardly get to know anyone.",
  "this movie should have been so good- the story line just wasn't there. Acting and camera "
  "work are amazing but there is no substance in the movie.",
  "Fine for a rainy afternoon." };
static const int COM_NOTA[] = { 2, 5, 7 }, COM_CUR[] = { 6, 3, 1 };
int fx_n_comentarios(void)    { return comentariosLigados ? 3 : 0; }
int fx_n_comentarios_ep(void) { return 0; }
const char *fx_com_usuario(int i)  { return COM_USU[i]; }
const char *fx_com_texto(int i)    { return COM_TXT[i]; }
int fx_com_curtidas(int i)         { return COM_CUR[i]; }
int fx_com_nota(int i)             { return COM_NOTA[i]; }
// The 2nd comment is in a language other than the interface's: it carries the label.
const char *fx_com_lingua(int i)   { return i == 1 ? "en" : ""; }
const char *fx_ficha_status(void)        { return "Released"; }
const char *fx_ficha_lancamento(void)    { return "1999-03-31"; }
int         fx_ficha_duracao(void)       { return 136; }
const char *fx_ficha_paises(void)        { return "United States of America, Australia"; }
const char *fx_ficha_classificacao(void) { return "R"; }
static int extrasCardsLigados;
static int relacionadosFixtureN = 3;
static const char *const REL_TIT[] = { "The Second Chapter", "Night Archive", "The Glass Shore" };
static const char *const REL_ANO[] = { "2024", "2025", "2026" };
static const char *const REL_PO[] = {
  "deploy/app/art/poster/00.jpg", "deploy/app/art/poster/07.jpg",
  "deploy/app/art/poster/19.jpg" };
static const char *const EST_NOME[] = { "Northlight Pictures", "A24 Television", "Nuvio Studios" };
int fx_n_relacionados(void)   { return extrasCardsLigados ? relacionadosFixtureN : 0; }
const char *fx_relacionado_titulo(int i) { return REL_TIT[i % 3]; }
const char *fx_relacionado_ano(int i) { return REL_ANO[i % 3]; }
const char *fx_relacionado_poster(int i) { return REL_PO[i % 3]; }
// REHEARSAL COLLECTION (#194): only capture 18 turns it on. Three parts, the film
// itself among them, as TMDB returns them.
static int colecaoLigada;
static const char *const COL_TIT[] = { "The Matrix", "The Matrix Reloaded", "The Matrix Revolutions" };
static const char *const COL_ANO[] = { "1999", "2003", "2003" };
int fx_n_colecao(void)        { return colecaoLigada ? 3 : 0; }
const char *fx_colecao_nome(void) { return colecaoLigada ? "The Matrix Collection" : ""; }
const char *fx_colecao_titulo(int i) { return COL_TIT[i]; }
const char *fx_colecao_ano(int i) { return COL_ANO[i]; }
long fx_colecao_tmdb(int i) { return 603 + i; }
// Local artwork (no network): 1280x720 backdrop and three posters from the package.
// The synopsis of the 3rd part is long on purpose, to overflow the three lines.
// colecaoSemFundo = the card's fallback without a backdrop (only the poster ladder).
static int colecaoSemFundo;
static const char *const COL_PO[] = {
  "deploy/app/art/poster/03.jpg", "deploy/app/art/poster/11.jpg",
  "deploy/app/art/poster/15.jpg" };
static const char *const COL_SIN[] = {
  "Sinopse curta de enchimento da primeira parte.",
  "Segunda parte, com uma sinopse de enchimento de duas linhas para ver a "
  "quebra dentro da linha da lista sem encostar na borda da direita.",
  "Terceira parte com uma sinopse de enchimento bem comprida, que passa das "
  "tres linhas permitidas e por isso tem de terminar em reticencias em vez de "
  "vazar para a linha de baixo ou sair do cartao, que e exatamente o caso que "
  "esta frase existe para exercitar na captura." };
static const int COL_NOTA[] = { 82, 70, 67 };
const char *fx_colecao_capa(void) { return colecaoLigada ? "deploy/app/art/poster/03.jpg" : ""; }
const char *fx_colecao_fundo(void) {
  return colecaoLigada && !colecaoSemFundo ? "deploy/app/art/05.jpg" : "";
}
const char *fx_colecao_sinopse(void) {
  return colecaoLigada ? "Sinopse de enchimento da colecao inteira, com o "
                         "tamanho de um paragrafo do TMDB." : "";
}
const char *fx_colecao_poster(int i) { return COL_PO[i]; }
const char *fx_colecao_sinopse_parte(int i) { return COL_SIN[i]; }
int fx_colecao_nota(int i) { return COL_NOTA[i]; }
int fx_n_estudios(void)       { return extrasCardsLigados ? 3 : 0; }
const char *fx_estudio_nome(int i) { return EST_NOME[i]; }
const char *fx_estudio_logo(int i) { (void)i; return ""; }
static int trailerBotaoLigado;
int fx_n_trailers(void)       { return trailerBotaoLigado ? 1 : 0; }
int fx_nota_trakt(void)       { return 82; }

// ONLY the rehearsal series has seasons. The film returns zero, which is the real
// state of a film, and it is what makes the audience section not exist for it.
static int ehSerieDeEnsaio(void) {
  const CatItem *ci = cat_item(idx);
  return ci && !strcmp(ci->imdb, IMDB_SERIE);
}
int fx_n_temporadas(void) { return ehSerieDeEnsaio() ? 2 : 0; }
// Seasons 1 and 2; the page opens on 2, which is where the cache is.
int fx_temporada_numero(int t) { return t + 1; }
int fx_n_eps(int t) { return ehSerieDeEnsaio() ? (t == 1 ? N_T2 : 8) : 0; }
int fx_ep_numero(int t, int i) { (void)t; return i + 1; }
int fx_ep_nota(int t, int i) {
  if (t != 1 || i < 0 || i >= N_T2) return 70 + (i % 9);
  return SERIE_T2[i].nota;
}

// --- CACHE SEEDING ----------------------------------------------------------
// The format is the one serieaud.c/seriefrases.c write and read. Writing it here
// (and not calling the module) is what keeps the capture offline: aplicarCache is
// the first step of both modules' thread, and with full coverage it ends right there.

static void cacheAudiencia(const char *imdb, int temp, int ate) {
  char nome[80], buf[4096];
  size_t k = 0;
  int i;
  snprintf(nome, sizeof nome, "serieaud-%s-t%d.txt", imdb, temp);
  k += (size_t)snprintf(buf + k, sizeof buf - k, "# nuvio serieaud v1\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k, "%s\t%d\t%lld\t%ld\t%ld\n",
                        imdb, temp, (long long)time(NULL), 24126034L, 404730L);
  for (i = 0; i < N_T2 && i < ate; i++)
    k += (size_t)snprintf(buf + k, sizeof buf - k, "%d\t%ld\t%ld\t%d\t%d\n",
                          SERIE_T2[i].ep, SERIE_T2[i].w, SERIE_T2[i].p,
                          SERIE_T2[i].com, SERIE_T2[i].vot);
  assert(dados_gravar_leve(nome, buf));
}

// ONE quote per line: "Q<TAB>who<TAB>text". The four cases that the panel has to
// handle, in this order, none of them a real quote; see the note at the top.
static void cacheFrases(const char *imdb, int comConteudo) {
  char nome[80];
  char buf[4096];
  size_t k = 0;
  snprintf(nome, sizeof nome, "frases-%s.txt", imdb);
  k += (size_t)snprintf(buf + k, sizeof buf - k, "# nuvio seriefrases v1\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k, "%lld\t%s\t0\n",
                        (long long)time(NULL),
                        comConteudo ? "Pagina de exemplo" : "");
  if (!comConteudo) { assert(dados_gravar_leve(nome, buf)); return; }
  // CARD: a short value, one that breaks into two lines and a long label.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "F\tOrçamento\t63 milhões de dólares\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "F\tBilheteria\t467 milhões de dólares\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "F\tLocal de filmagem\tPrimeira cidade, segunda cidade, terceira cidade, "
      "quarta cidade e uma quinta que obriga o valor a quebrar em mais de uma "
      "linha dentro da coluna estreita da direita\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "F\tPrêmio recebido\tQuatro prêmios técnicos\n");
  // FALA 1 — tres linhas cheias, com autor de nome curto.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "Q\tPersonagem Um\tEsta linha de enchimento existe para ocupar tres "
      "linhas inteiras da coluna larga da esquerda e mostrar como fica a "
      "superficie de foco quando a fala e das compridas.\n");
  // QUOTE 2: a single line.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "Q\tPersonagem Dois\tUma linha curta, e nada mais.\n");
  // QUOTE 3: WITHOUT an author; it must not leave a hole where the attribution would be.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "Q\t\tFala de enchimento sem nenhum autor, que e o caso de metade das "
      "falas que a fonte publica.\n");
  // FALA 4 — estoura o teto de linhas e tem de terminar em reticencias.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "Q\tPersonagem de Nome Bem Mais Comprido\tTexto de enchimento escrito de "
      "proposito para passar bem do teto de tres linhas que o painel desenha, "
      "de modo que a ultima linha visivel precise terminar em reticencias em "
      "vez de ser cortada no seco no meio de uma palavra qualquer, e para isso "
      "ele segue por mais uma frase inteira alem do que caberia.\n");
  assert(dados_gravar_leve(nome, buf));
}

// --- CATALOGO DE ENSAIO ------------------------------------------------------

static CatItem itens[2];
static CatEp   episodios[21];

static void montarCatalogo(void) {
  CatFileira fil;
  int i, n = 0;
  (void)n;
  memset(itens, 0, sizeof itens);
  memset(&fil, 0, sizeof fil);

  snprintf(itens[0].titulo, sizeof itens[0].titulo, "Série de Ensaio");
  snprintf(itens[0].imdb, sizeof itens[0].imdb, IMDB_SERIE);
  snprintf(itens[0].tipo, sizeof itens[0].tipo, "series");
  snprintf(itens[0].genero, sizeof itens[0].genero,
           "Programa de TV · Drama · Suspense");
  snprintf(itens[0].meta, sizeof itens[0].meta, "2008 · 2 temporadas");
  snprintf(itens[0].sinopse, sizeof itens[0].sinopse,
           "Sinopse de enchimento, comprida o bastante para ocupar as linhas "
           "que o heroi reserva para ela e empurrar a pilha de meta para a "
           "base da tela, como acontece num titulo de verdade.");
  snprintf(itens[0].classificacao, sizeof itens[0].classificacao, "16");
  snprintf(itens[0].pais, sizeof itens[0].pais, "Brasil");
  // THE REAL GROUND OF THIS PAGE, not a flat black.
  //
  // Without `backdrop`, arteDe() returns NULL, desenhaArteDetalhe paints a flat
  // #0D0D0D and the capture validates the cards against a background that the TV
  // NEVER shows. On the TV they fall over the work's ARTWORK faded to 15%
  // (detail_desenhar, the `1 - 0.85 * pg`). The difference is not subtle: over
  // artwork, a weak veil lets face and lettering through exactly where the card's
  // text sits, and a translucent badge that looked opaque on black becomes a window
  // onto the image.
  //
  // tests/serieaud_shot.c had already made this same fix on its own (the chaoDaPagina
  // there). Here it is cheaper and more faithful: instead of painting the artwork
  // from outside, it GIVES the artwork to the item and lets detail.c follow the real
  // path: same GFX_DETALHE, same vignette, same 0.15.
  snprintf(itens[0].backdrop, sizeof itens[0].backdrop,
           "deploy/app/art/03.jpg");
  itens[0].nota = 89;
  itens[0].temporadas[0] = 1; itens[0].temporadas[1] = 2;
  itens[0].nTemporadas = 2;
  // FILLER CAST, and it is not decoration: without it the tab strip stays empty and
  // the capture does not prove the thing that matters most here, that the audience
  // band starts BELOW the content of the active tab instead of falling on top of it,
  // as the Trakt section already fell on the avatars.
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
           "Sinopse de enchimento do filme, tambem comprida o bastante para o "
           "bloco de texto do heroi ficar com a altura que tem num titulo de "
           "verdade.");
  snprintf(itens[1].classificacao, sizeof itens[1].classificacao, "14");
  snprintf(itens[1].pais, sizeof itens[1].pais, "United States, Australia");   // Cinemeta: ingles
  // Artwork DIFFERENT from the series, on purpose: if the two were the same, a
  // swapped capture would go unnoticed.
  snprintf(itens[1].backdrop, sizeof itens[1].backdrop,
           "deploy/app/art/07.jpg");
  itens[1].nota = 87;
  itens[1].tmdb = 603;   // = the 1st part of the rehearsal collection ("Você está aqui")
  for (i = 0; i < 6; i++) {
    snprintf(itens[1].elenco[i].nome, sizeof itens[1].elenco[i].nome,
             "Elenco de Ensaio %d", i + 1);
    snprintf(itens[1].elenco[i].papel, sizeof itens[1].elenco[i].papel,
             "Papel %d", i + 1);
  }
  itens[1].nElenco = 6;

  fil.ini = 0; fil.n = 2;
  snprintf(fil.titulo, sizeof fil.titulo, "Ensaio");
  snprintf(fil.tipo, sizeof fil.tipo, "series");
  cat_definir_tudo(itens, 2, &fil, 1);

  // 8 episodes in S1 and 13 in S2, the same count that the extras double reports.
  for (i = 0; i < 8; i++) {
    episodios[n].temporada = 1; episodios[n].episodio = i + 1;
    snprintf(episodios[n].nome, sizeof episodios[n].nome,
             "Episódio de ensaio %d", i + 1);
    snprintf(episodios[n].duracao, sizeof episodios[n].duracao, "47 min");
    n++;
  }
  for (i = 0; i < N_T2; i++) {
    episodios[n].temporada = 2; episodios[n].episodio = i + 1;
    snprintf(episodios[n].nome, sizeof episodios[n].nome,
             "Episódio de ensaio %d", i + 1);
    snprintf(episodios[n].duracao, sizeof episodios[n].duracao, "47 min");
    n++;
  }
  cat_definir_episodios(0, episodios, n);
}

// --- CAPTURA -----------------------------------------------------------------

static SDL_Window *janela;

static void gravar(const char *nome) {
  unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  int y;
  assert(pix);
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

// One frame is not enough: text.c rasterises at most TXT_POR_QUADRO lines per
// frame, so the first pass comes out with almost all the text missing. Repeating
// is what the device does in the first frames of the section.
//
// `parado` turns off detail_atualizar: it serves the captures that push scrollY by
// hand to look at a part of the document that the focus does not reach. With the
// update on, the spring would pull the scroll back on the next frame.
static int parado;
static void quadros(int n) {
  int i;
  for (i = 0; i < n; i++) {
    SDL_PumpEvents();
    // PUMP FIRST, as main.c does. Without it nothing decodes: the texture queue only
    // moves inside tex_bombear, and the capture would come out with the backdrop
    // artwork and the episode thumbnails in grey, back to the flat ground that this
    // file exists to avoid.
    tex_bombear(3);
    if (!parado) detail_atualizar(1.0f / 60.0f, SDL_GetTicks());
    txt_novo_quadro();
    tex_novo_quadro();
    gfx_novo_quadro();
    glClearColor(NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    detail_desenhar(SDL_GetTicks());
    if (i < n - 1) SDL_GL_SwapWindow(janela);
  }
}

// Opens the page of item `i`, puts the focus on the requested section and lets the
// springs settle. `col` is the column inside the section.
static void abrir(int i, int secao, int col) {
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
  // T2 IS THE ONE WITH THE CACHE. Choosing the season here is NOT hard-coding
  // `temporada`: detail_atualizar rewrites that variable from the COLUMN of the
  // season row on every frame (the selector changes with the focus movement).
  // Hard-coding it and leaving the focus on SEC_TEMPORADAS column 1 (the random
  // episode button now opens the row, #205) put the page back on S1 on the first
  // frame, and the capture came out with the wrong season, which is exactly the
  // defect this file exists to catch.
  if (!strcmp(itens[i].imdb, IMDB_SERIE)) {
    foco.fileira = SEC_TEMPORADAS;
    foco.coluna = 2;
    quadros(3);
  } else {
    quadros(1);
  }
  foco.fileira = secao;
  foco.coluna = col;
  quadros(150);
}

// THE CHOSEN TAB. `abaInfo` only changes inside the OK handling, and the capture
// sends no key at all. Without this the page always stays on the cast tab, and the
// per-episode ratings grid, which is the upper neighbour of the audience, never
// appears in the photo.
static void escolherAba(int visivel) { abaInfo = visivel; quadros(60); }

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : nvt("/nuvio-detsec");
  char nome[600];
  SDL_GLContext gl;
  const char *dd;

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
  janela = SDL_CreateWindow("Nuvio: secoes novas da pagina de titulo",
                            SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                            1920, 1080, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(janela);
  gl = SDL_GL_CreateContext(janela);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  // Icons (the rating star in the collection list): ABSOLUTE path, as the app does.
  { char ic[1024];
    if (realpath("deploy/app/art", ic)) gfx_icones_dir(ic); }
  assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(16);
  ajustes_iniciar();

  // THE GUARD. This file WRITES cache; without it, it would write into the ~/.nuvio
  // of whoever runs it. Same guard as tests/serieaud.sh, for the same reason.
  dados_iniciar("deploy/app/art");
  dd = dados_dir();
  if (!dd || !strstr(dd, "nuvio-detsec-dados")) {
    fprintf(stderr, "recuse: NUVIO_DADOS tem de apontar para a pasta temporaria "
                    "do teste (dados_dir = \"%s\")\n", dd ? dd : "");
    return 1;
  }

  // NUVIO_SHOT_IDIOMA=N (IDIOMA_* from idiomacod.h: 0 pt, 1 en ... 24 el, 27 ja, 28 zhcn):
  // the capture comes out in the interface language, written where the app reads it (ajustes.txt).
  // NUVIO_SHOT_VIDRO=1: Glass interface on (V_LIGA: 0 = On).
  { const char *lg = getenv("NUVIO_SHOT_IDIOMA");
    const int vidro = getenv("NUVIO_SHOT_VIDRO") != NULL;
    const int semAnel = getenv("NUVIO_SHOT_SEM_ANEL") != NULL;
    const char *fonte = getenv("NUVIO_SHOT_FONTE");   // 3 = Montserrat, the font of the owner's TV
    const char *esc = getenv("NUVIO_SHOT_ESCALA_TEXTO");   // escalaTextoLocal index (0 = 85%)
    if ((lg && *lg) || vidro || semAnel || fonte || esc) {
      char caminho[600]; FILE *f;
      snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dd);
      f = fopen(caminho, "w"); assert(f);
      if (lg && *lg) fprintf(f, "idioma %d\n", atoi(lg));
      if (vidro) fprintf(f, "vidroLocal 0\n");
      if (fonte) fprintf(f, "fonteInterface %d\n", atoi(fonte));
      if (semAnel) fprintf(f, "bordaFocoCartaz 1\n");   // R3: foco sem anel (V_LIGA: 1 = Desligado)
      if (esc) fprintf(f, "escalaTextoLocal %d\nescalaTextoVersaoLocal 1\n", atoi(esc));
      fclose(f);
      ajustes_dir(dd); } }
  ajustes_teste_vidro_env();   // NUVIO_SHOT_VIDRO_OPAC / _FOSCO

  montarCatalogo();

  // NV_ORDER_ONLY: Notas first below the hero on movies, right under the
  // episodes on series; D-pad order and late-arrival anchoring follow it.
  if (getenv("NV_ORDER_ONLY")) {
    extrasCardsLigados = 1; relacionadosFixtureN = 10;
    for (int item = 0; item < 2; item++) {
      const char *k = item ? "movie" : "series";
      SDL_Event ev = {0}; ev.type = SDL_KEYDOWN;
      abrir(item, item ? SEC_NOTAS : SEC_EPISODIOS, 0);
      assert(secaoN(SEC_NOTAS) > 0);
      if (item) {
        assert(topoSec[SEC_NOTAS] == NV_DETF_HERO_FIM);
        assert(topoSec[SEC_ELENCO] > topoSec[SEC_NOTAS]);
        assert(topoSec[SEC_RELACIONADOS] > topoSec[SEC_NOTAS]);
      } else {
        assert(conteudoSec[SEC_NOTAS] > conteudoSec[SEC_EPISODIOS]);
        assert(topoSec[SEC_ABAS_INFO] >= conteudoSec[SEC_NOTAS] + alturaSecao(SEC_NOTAS));
        assert(topoSec[SEC_ELENCO] > topoSec[SEC_NOTAS]);
        // Season numbers right after the Ratings, before the tabs.
        assert(topoSec[SEC_AUD_ARCO] >= conteudoSec[SEC_NOTAS] + alturaSecao(SEC_NOTAS));
        assert(topoSec[SEC_ABAS_INFO] >= topoSec[SEC_AUD_ARCO] + alturaSecao(SEC_AUD_ARCO));
      }
      // D-pad: down from the episodes (series) / from Notas (movie) walks the order.
      if (!item) {
        ev.key.keysym.sym = SDLK_DOWN; detail_evento(&ev);
        assert(foco.fileira == SEC_NOTAS);
        for (int q = 0; q < 90; q++) { SDL_Delay(16); quadros(1); }
        snprintf(nome, sizeof nome, "%s-series-notas-below-episodes.png", saida);
        gravar(nome);
        // Down moves through the Ratings block grid and exits to the Season numbers,
        // then to the tabs/cast.
        for (int q = 0; q < 8 && foco.fileira == SEC_NOTAS; q++) detail_evento(&ev);
        assert(foco.fileira == SEC_AUD_ARCO);
        detail_evento(&ev);
        assert(foco.fileira == SEC_ABAS_INFO || foco.fileira == SEC_ELENCO);
        ev.key.keysym.sym = SDLK_UP; detail_evento(&ev);
        assert(foco.fileira == SEC_AUD_ARCO);
        detail_evento(&ev); assert(foco.fileira == SEC_NOTAS);
        foco.coluna = 0;
        detail_evento(&ev); assert(foco.fileira == SEC_EPISODIOS);
      } else {
        for (int q = 0; q < 90; q++) { SDL_Delay(16); quadros(1); }
        snprintf(nome, sizeof nome, "%s-movie-notas-first.png", saida);
        gravar(nome);
        ev.key.keysym.sym = SDLK_DOWN;
        for (int q = 0; q < 8 && foco.fileira == SEC_NOTAS; q++) detail_evento(&ev);
        assert(foco.fileira == SEC_ELENCO);
        ev.key.keysym.sym = SDLK_UP; detail_evento(&ev);
        assert(foco.fileira == SEC_NOTAS);
      }
      // Hero: down lands on the first focusable row of the new order.
      nivel = 0; foco.fileira = 0; ev.key.keysym.sym = SDLK_DOWN; detail_evento(&ev);
      (void)k;
    }
    puts("PASS: Notas order (movie first, series after episodes)");
    SDL_GL_DeleteContext(gl); SDL_DestroyWindow(janela); SDL_Quit(); return 0;
  }

  if (getenv("NV_MUSICA_ONLY")) {
    SDL_Event ev = {0}; ev.type = SDL_KEYDOWN;
    abrir(1, SEC_MUSICAS, 0);
    assert(musPedidos > 0);   // a pagina emite o pedido da trilha (imdb+temp)
    assert(secaoN(SEC_MUSICAS) == 1);
    ev.key.keysym.sym = SDLK_RETURN; detail_evento(&ev);
    ev.type = SDL_KEYUP; detail_evento(&ev);
    assert(musicaui_aberta());
    quadros(90);
    snprintf(nome, sizeof nome, "%s-musicas-movie.png", saida); gravar(nome);
    ev.type = SDL_KEYDOWN; ev.key.keysym.sym = SDLK_ESCAPE; detail_evento(&ev);
    assert(!musicaui_aberta());
    puts("PASS: Music section opens album; Back returns to detail");
    SDL_GL_DeleteContext(gl); SDL_DestroyWindow(janela); SDL_Quit(); return 0;
  }

  if (getenv("NV_ROWS_ONLY")) {
    extrasCardsLigados = 1; relacionadosFixtureN = 10;
    for (int item = 0; item < 2; item++) {
      abrir(item, SEC_ELENCO, 0);
      assert(!abaDisponivel(ABA_RELACIONADOS));
      assert(secaoN(SEC_ELENCO) > 0 && secaoN(SEC_RELACIONADOS) == 10);
      float castBottom = item == 0 ? baseDaAbaAtiva()
          : conteudoSec[SEC_ELENCO] + alturaSecao(SEC_ELENCO);
      assert(topoSec[SEC_RELACIONADOS] >= castBottom);
      for (int q = 0; q < 20; q++) { SDL_Delay(16); quadros(1); }
      snprintf(nome, sizeof nome, "%s-%s-cast.png", saida, item ? "movie" : "series");
      gravar(nome);
      SDL_Event ev = {0}; ev.type = SDL_KEYDOWN; ev.key.keysym.sym = SDLK_DOWN;
      detail_evento(&ev);
      assert(foco.fileira == SEC_RELACIONADOS);
      assert(relNaLista());
      for (int q = 0; q < 45; q++) { SDL_Delay(16); quadros(1); }
      snprintf(nome, sizeof nome, "%s-%s-recommendations.png", saida, item ? "movie" : "series");
      gravar(nome);
      ev.key.keysym.sym = SDLK_RIGHT;
      for (int q = 0; q < 8; q++) detail_evento(&ev);
      assert(foco.coluna == 8);
      for (int q = 0; q < 45; q++) { SDL_Delay(16); quadros(1); }
      assert(scrollSec[SEC_RELACIONADOS] > 0);
      assert(alturaAlvo(SEC_RELACIONADOS) >= REL_CARD_H);
      snprintf(nome, sizeof nome, "%s-%s-recommendations-scrolled.png", saida, item ? "movie" : "series");
      gravar(nome);
      ev.key.keysym.sym = SDLK_UP; detail_evento(&ev);
      assert(foco.fileira == SEC_ELENCO);
      assert(!relNaLista());
    }
    puts("PASS: cast and recommendations have separate stacked rows and D-pad focus");
    SDL_GL_DeleteContext(gl); SDL_DestroyWindow(janela); SDL_Quit(); return 0;
  }

  // --- 1. SERIES, focus on the TABS: the audience band appears just below and
  //        shows the CALL, because no one has entered it yet.
  cacheAudiencia(IMDB_SERIE, 2, N_T2);
  cacheFrases(IMDB_SERIE, 0);           // serie SEM pagina de frases: o comum
  abrir(0, SEC_ABAS_INFO, 1);           // "Avaliações" tab
  escolherAba(1);
  snprintf(nome, sizeof nome, "%s-1-serie-chamada.png", saida);
  gravar(nome);

  // --- 2. SERIES, focus on the "Season numbers" block: the three cards, E1.
  abrir(0, SEC_AUD_ARCO, 0);
  snprintf(nome, sizeof nome, "%s-2-serie-numeros-e1.png", saida);
  gravar(nome);

  // --- 5. D-pad andado ate o episodio 8: o destaque acompanha nos tres cartoes.
  foco.coluna = 7;
  quadros(60);
  snprintf(nome, sizeof nome, "%s-5-serie-numeros-e8.png", saida);
  gravar(nome);

  // --- 6. SERIES, focus on the QUOTES, EMPTY case: what happens in 10 of 12
  //        series. Both columns say what the source does not have.
  abrir(0, SEC_FRASES, 0);
  snprintf(nome, sizeof nome, "%s-6-serie-frases-vazio.png", saida);
  gravar(nome);

  // --- 7. SERIES with PARTIAL cache (3 of 13): holes in the curve, the state of an
  //        interrupted visit. It passes through S1 first so the module lets go of the
  //        season it already has in memory. Repeating the SAME one redoes nothing,
  //        and that is how it has to behave.
  cacheAudiencia(IMDB_SERIE, 2, 3);
  abrir(0, SEC_TEMPORADAS, 1);          // S1: without cache, it stays empty
  foco.fileira = SEC_AUD_ARCO; foco.coluna = 0;
  quadros(30);
  foco.fileira = SEC_TEMPORADAS; foco.coluna = 2;   // back to S2
  quadros(30);
  foco.fileira = SEC_AUD_ARCO; foco.coluna = 0;
  quadros(120);
  snprintf(nome, sizeof nome, "%s-7-serie-arco-parcial.png", saida);
  gravar(nome);

  // --- 11. NO AUDIENCE DATA: S1 has no cache and this capture has no Trakt key, so
  //         the bands say there is nothing to show. This is the state of whoever opens
  //         the section on an install without a credential, and it also proves the
  //         HEIGHT FLOOR: the radar header has to stay below the arc even with the arc
  //         empty. Without the floor, the previous capture showed "Drop-off radar"
  //         written over the curve.
  foco.fileira = SEC_TEMPORADAS; foco.coluna = 1;   // T1: sem cache
  quadros(3);
  foco.fileira = SEC_AUD_ARCO; foco.coluna = 0;
  quadros(120);
  snprintf(nome, sizeof nome, "%s-11-serie-aud-sem-dados.png", saida);
  gravar(nome);

  // THE "Loading…" STATE HAS NO CAPTURE OF ITS OWN HERE, and it is worth saying why
  // instead of leaving the gap unexplained.
  //
  // It is drawn by the SAME branch that capture 11 shows: the `vazio()` of
  // serieaud.c, which chooses between "Loading…" and "No data for this season"
  // according to serieaud_carregando(). What the wiring has to prove is that this
  // line falls INSIDE the band and inside the reserved height, and capture 11 proves
  // that. The word itself belongs to the module and is already in tests/serieaud_shot.sh.
  //
  // Making the state here would require holding the thread, and holding the thread
  // requires network: with no cache and no key it is born and dies in the same
  // millisecond. It was tried with the credential in art/trakt.txt and it DID NOT
  // WORK. trakt_cabecalhos() wins over trakt_cabecalhos_publicos() when there is a
  // token, and the token in that file has expired: the calls come back 401 quickly,
  // and the state that shows is "no data", not loading. A test that depends on a
  // live token to capture a half-second state is not worth what it costs.

  // --- 8. FILM, focus on the QUOTES, populated: the high coverage is on the film
  //        (11 of 14). No audience band: a film has no seasons.
  cacheFrases(IMDB_FILME, 1);
  abrir(1, SEC_FRASES, 0);
  snprintf(nome, sizeof nome, "%s-8-filme-frases.png", saida);
  gravar(nome);

  // --- 9. FILM, the SAME section with the last quote chosen: the light surface moves,
  //        the hairline around it disappears on both sides, and the row PANS so that
  //        the chosen quote does not stay below the fold.
  seriefrases_selecionar(3);
  quadros(90);
  snprintf(nome, sizeof nome, "%s-9-filme-frases-fim.png", saida);
  gravar(nome);

  // --- 10. FILM, focus on the CAST and the page pushed by hand to the quotes section:
  //         it is what is seen BEFORE going down to it, the call.
  abrir(1, SEC_ELENCO, 0);
  parado = 1;
  scrollY = conteudoSec[SEC_FRASES] - 260.0f;
  quadros(40);
  snprintf(nome, sizeof nome, "%s-10-filme-chamada.png", saida);
  gravar(nome);

  // --- 12. FILM, focus on the COMMENTS: the card at the new size, the second one in
  //         focus (light surface), long text cut before the footer.
  comentariosLigados = 1;
  abrir(1, SEC_COMENTARIOS, 1);
  snprintf(nome, sizeof nome, "%s-12-filme-comentarios.png", saida);
  gravar(nome);

  // --- 13. FILM, Related in focus: glass card with dynamic accent.
  // Uses OCEAN in place of the default white to compare with the Studios row.
  { char caminho[600]; FILE *f;
    snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dd);
    f = fopen(caminho, "w"); assert(f);
    fputs("selected_theme 2\n", f);
    if (getenv("NUVIO_SHOT_SEM_ANEL")) fputs("bordaFocoCartaz 1\n", f);
    { const char *lg = getenv("NUVIO_SHOT_IDIOMA");
      if (lg && *lg) fprintf(f, "idioma %d\n", atoi(lg)); }
    fclose(f);
    ajustes_dir(dd); }
  extrasCardsLigados = 1;
  abrir(1, SEC_RELACIONADOS, 1);
  snprintf(nome, sizeof nome, "%s-13-filme-relacionados-accent.png", saida);
  gravar(nome);

  // --- 14. SERIE, Studios em foco: surface de vidro no accent ativo.
  abrir(0, SEC_ESTUDIOS, 1);
  snprintf(nome, sizeof nome, "%s-14-serie-studios-accent.png", saida);
  gravar(nome);

  // --- 15. FILM, Studios in focus: the row next to the others, to judge the header,
  //         margin, radius and focus against the rest of the page.
  abrir(1, SEC_ESTUDIOS, 1);
  snprintf(nome, sizeof nome, "%s-15-filme-studios-accent.png", saida);
  gravar(nome);

  // --- 16. FILM, focus on the cast with the page scrolled to Studios: the row at rest
  //         next to the focused row of another kind.
  abrir(1, SEC_ELENCO, 0);
  parado = 1;
  scrollY = conteudoSec[SEC_ESTUDIOS] - 620.0f;
  quadros(40);
  snprintf(nome, sizeof nome, "%s-16-filme-studios-repouso.png", saida);
  gravar(nome);

  // --- 17. FILM, focus on the DETAILS (Status, Release, Duration, Rating, Country of
  //         origin, Director): the raw TMDB values in English have to come out in the
  //         interface language.
  abrir(1, SEC_DETALHES, 0);
  parado = 1;
  scrollY = conteudoSec[SEC_DETALHES] - 300.0f;
  quadros(40);
  snprintf(nome, sizeof nome, "%s-17-filme-detalhes.png", saida);
  gravar(nome);

  // --- 18. FILM, focus on the COLLECTION (#194): the MINI CARD, with the collection
  //         backdrop, name, "3 films · 1999–2003" and the poster ladder, focused.
  colecaoLigada = 1;
  abrir(1, SEC_COLECAO, 0);
  quadros(60);
  snprintf(nome, sizeof nome, "%s-18-filme-colecao.png", saida);
  gravar(nome);

  // --- 19. THE LIST SCREEN: OK on the card, then one DOWN: the 2nd part in focus
  //         and the 1st (the open title) with "Você está aqui".
  { SDL_Event ev; memset(&ev, 0, sizeof ev);
    // The page's OK acts on RELEASE (down + up), as on the TV.
    ev.type = SDL_KEYDOWN; ev.key.keysym.sym = SDLK_RETURN;
    detail_evento(&ev);
    ev.type = SDL_KEYUP;
    detail_evento(&ev);
    quadros(5);
    ev.type = SDL_KEYDOWN; ev.key.keysym.sym = SDLK_DOWN;
    detail_evento(&ev); }
  quadros(90);
  assert(colListaAberta && colListaFoco == 1);
  snprintf(nome, sizeof nome, "%s-19-filme-colecao-lista.png", saida);
  gravar(nome);

  // --- 20. BACK closes the list and returns the page to the same card; and the
  //         fallback WITHOUT backdrop (only the ladder over the neutral surface).
  { SDL_Event ev; memset(&ev, 0, sizeof ev);
    ev.type = SDL_KEYDOWN; ev.key.keysym.sym = SDLK_ESCAPE;
    detail_evento(&ev); }
  assert(!colListaAberta && aberto && foco.fileira == SEC_COLECAO);
  colecaoSemFundo = 1;
  quadros(60);
  snprintf(nome, sizeof nome, "%s-20-filme-colecao-sem-fundo.png", saida);
  gravar(nome);

  // --- 21/22. THE HERO'S EYE (#212): without progress, only by the title history
  //            (what Trakt sends via /sync/watched/movies). Before, the eye read
  //            `progresso >= 90` and was struck through on every film.
  { extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);
    colecaoSemFundo = 0;
    abrir(1, SEC_ELENCO, 0);
    nivel = 0;
    quadros(60);
    snprintf(nome, sizeof nome, "%s-21-filme-olho-nao-visto.png", saida);
    gravar(nome);
    cat_historico_definir_id(IMDB_FILME, "movie", 1);
    assert(cat_visto(cat_item(1)));
    quadros(30);
    snprintf(nome, sizeof nome, "%s-22-filme-olho-visto.png", saida);
    gravar(nome); }

  // --- 23/24. #234: the "Assistir trailer" button (last circular one) at rest and in
  //            focus, with the name hint above.
  trailerBotaoLigado = 1;
  abrir(1, SEC_ELENCO, 0);
  nivel = 0; botao = 0;
  quadros(60);
  snprintf(nome, sizeof nome, "%s-23-filme-botao-trailer.png", saida);
  gravar(nome);
  // Casa (2026-12-18): nBotoesTodos() is gone with the action group, nBotoes() is now the whole row.
  botao = nBotoes() - 1; for (int w = 0; w < 12; w++) { quadros(5); SDL_Delay(150); }
  quadros(40);
  snprintf(nome, sizeof nome, "%s-24-filme-botao-trailer-foco.png", saida);
  gravar(nome);

  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(janela);
  SDL_Quit();
  return 0;
}
