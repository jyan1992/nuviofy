#include "intro.h"
#include "arteurl.h"
#include "imdbnota.h"
#include "notasfontes.h"
#include "extras.h"
#include "posterprov.h"
#include "streams.h"
#include "marco.h"
#include "vistoep.h"
#include "perfisessao.h"
#include "contalib.h"
#include "trakt.h"
#include "rede.h"
#include "js.h"
#include "descoberta.h"
#include "ajustes.h"
#include "agenda.h"
#include "comentordem.h"
#include "idiomacod.h"
#include "linguas.h"
#include "trailerbusca.h"
extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifdef NUVIO_TRAILER_TEST
// Test seam (tests/notas0.c): the network goes out through macros, so the extras_pedir thread runs in a desktop binary, without libcurl and without an account.
char *rede_baixar_teste(const char *url, int segundos);
char *rede_baixar_com_teste(const char *url, int segundos, const char *const *cab);
char *rede_baixar_st_teste(const char *url, int segundos, const char *const *cab,
                           int *status);
char *rede_postar_teste(const char *url, int segundos, const char *const *cab,
                        const char *corpo);
#define rede_baixar      rede_baixar_teste
#define rede_baixar_com  rede_baixar_com_teste
#define rede_baixar_st   rede_baixar_st_teste
#define rede_postar      rede_postar_teste
static const char *testeAudioPref = "";
const char *ling_conta_audio_valor(void) { return testeAudioPref; }
void extras_teste_audio_pref(const char *v) { testeAudioPref = v ? v : ""; }
#endif

static int  notaTrakt, votosTrakt;
// Casa (2026-12-18): which rating trips of the open title are over (1 = Trakt rating, 2 = MDBList), so the green thumb
// (polegar.h) can freeze its average as soon as every source is in, instead of waiting for the whole extras thread.
static int  notasFeitas;
static int  notas[EX_NFONTES];
static char mdbChave[80];
static char mdbChavePacote[80];
static char dirArteEx[512];

// Provider name in the MDBList api AND brand file name in art/marcas.
// The order is the enum's, which is that of renderExternalRatingsRow on the web.
static const char *FONTE[EX_NFONTES] = {
  "trakt", "imdb", "tmdb", "tomatoes", "audience", "metacritic", "letterboxd",
  // Provider names of the MDBList api. These four do NOT have a brand file
  // (art/marcas): notasui.c draws their brand, and the name only serves the api.
  "metacriticuser", "myanimelist", "rogerebert", "score"
};

// THE SCALE CHANGES PER PROVIDER, and not in the way it seems. CHECKED on the api with tt9737326: imdb=6.2 (0..10), but trakt=66 and tmdb=70, both in PERCENTAGE, together with tomatoes=59, audience=46 and metacritic=53. I had assumed that trakt and tmdb came in 0..10 like imdb, and the result was "10.0" on both (66 x 10 overflowed the ceiling and stuck at the maximum).
//
// We store the RAW value multiplied by 10, so that imdb fits in an integer without losing the decimal place; whoever draws it divides again according to the provider.
//
// NOTED DIVERGENCE: the web rescales nothing. formatMdbListRating (metaDetailsScreen.js:732) prints the number as it came, so there TMDB appears as "70.0" next to an IMDb "6.2". Here TMDB becomes "70%", which is what the number actually is.
static int emDecimos(double v) {
  int n = (int)(v * 10.0 + 0.5);
  if (n < 0) n = 0;
  if (n > 1000) n = 1000;
  return n;
}

// 1 when the source's rating is a PERCENTAGE; 0 when it is a rating from 0 to 10.
int extras_fonte_percentual(int fonte) {
  return fonte != EX_IMDB && fonte != EX_LETTERBOXD && fonte != EX_METAUSER &&
         fonte != EX_MAL && fonte != EX_EBERT;
}

// Casa (2026-12-14): a key typed on this TV (ajustes.c, mdblist-chave.txt). It wins over the account's and
// the package's: the public build ships none, and a Nuvio account is not required to have one.
static char mdbChaveTv[80];
// The account's key of this session, remembered so that erasing the TV's key falls back to it at once (the
// account does not send it a second time).
static char mdbChaveConta[80];
void extras_chave_tv(const char *chave) {
  snprintf(mdbChaveTv, sizeof mdbChaveTv, "%s", chave ? chave : "");
  snprintf(mdbChave, sizeof mdbChave, "%s", mdbChaveTv[0] ? mdbChaveTv : mdbChaveConta[0] ? mdbChaveConta : mdbChavePacote);
}
int extras_mdblist_chave_da_tv(void) { return mdbChaveTv[0] != 0; }
void extras_mdblist_chave_copiar(char *dst, size_t n) { if (dst && n) snprintf(dst, n, "%s", mdbChave); }

void extras_definir_chave(const char *chave) {
  if (!chave || !*chave) return;
  snprintf(mdbChaveConta, sizeof mdbChaveConta, "%s", chave);
  if (mdbChaveTv[0]) return;   // Casa (2026-12-14): the TV's own key stays
  snprintf(mdbChave, sizeof mdbChave, "%s", chave);
  printf("[extras] mdblist: chave da conta\n");
  fflush(stdout);
}

int extras_mdblist_tem_chave(void) { return mdbChave[0] != 0; }

void extras_carregar(const char *dirArte) {
  char caminho[600];
  FILE *f;
  snprintf(dirArteEx, sizeof dirArteEx, "%s", dirArte ? dirArte : ".");
  snprintf(caminho, sizeof caminho, "%s/mdblist.txt", dirArte ? dirArte : ".");
  f = fopen(caminho, "r");
  if (!f) { printf("[extras] mdblist ausente\n"); fflush(stdout); return; }
  if (fgets(mdbChave, sizeof mdbChave, f)) {
    char *fim = mdbChave + strlen(mdbChave);
    while (fim > mdbChave && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
  }
  fclose(f);
  snprintf(mdbChavePacote, sizeof mdbChavePacote, "%s", mdbChave);
  if (mdbChaveTv[0]) snprintf(mdbChave, sizeof mdbChave, "%s", mdbChaveTv);   // Casa (2026-12-14)
  printf("[extras] mdblist %s\n", mdbChave[0] ? "ok" : "vazio"); fflush(stdout);
}

int extras_nota(int fonte) {
  // mdblist_show_* hides the source at READ time, not at fetch time: the card drops it on the first setting change, without waiting for the title to be reopened.
  if (fonte < 0 || fonte >= EX_NFONTES) return 0;
  if (!ajustes_mdblist_fonte(fonte)) return 0;
  return notas[fonte];
}
const char *extras_fonte_marca(int fonte) {
  return (fonte >= 0 && fonte < EX_NFONTES) ? FONTE[fonte] : "";
}

const char *extras_caminho_marca(int fonte) {
  // ABSOLUTE. The texture cache calls IMG_Load with the path as given, and the app's working directory is not the art folder: with a relative "marcas/x.png" the file was simply not found and the card came out with no logo, with no error at all. The catalog already does it this way (catalogo.c:79).
  static char cam[600];
  if (fonte < 0 || fonte >= EX_NFONTES) return "";
  snprintf(cam, sizeof cam, "%s/marcas/%s.png", dirArteEx, FONTE[fonte]);
  return cam;
}

// Path of a brand that is NOT a rating source: the Trakt wordmark, today. It exists for the same absolute reason as above: a relative path makes IMG_Load fail silently, and the drawing disappears with no error at all.
const char *extras_caminho_marca_nome(const char *nome) {
  static char cam[600];
  if (!nome || !nome[0]) return "";
  snprintf(cam, sizeof cam, "%s/marcas/%s.png", dirArteEx, nome);
  return cam;
}
// `nota` is the Trakt user_rating (0..10); 0 when the commenter did not rate. The reference shows "10/10  17 curtidas" in the card footer, and without the rating the footer kept only the like count: half the information.
typedef struct {
  char user[40], lingua[4], data[40];
  char *texto;
  int curtidas, nota, spoiler, respostas;
} ExComentario;
static ExComentario coment[EX_COMENT_MAX];

static void comentariosLimpar(ExComentario *v) {
  for (int i = 0; i < EX_COMENT_MAX; i++) { free(v[i].texto); memset(&v[i], 0, sizeof v[i]); }
}
static void comentarioPublicar(ExComentario *dst, ComentAchado *src) {
  snprintf(dst->user, sizeof dst->user, "%s", src->u);
  free(dst->texto); dst->texto = src->t; src->t = NULL;
  dst->curtidas = src->c; dst->nota = src->nota;
  snprintf(dst->lingua, sizeof dst->lingua, "%s", src->l);
  snprintf(dst->data, sizeof dst->data, "%s", src->data);
  dst->spoiler = src->spoiler; dst->respostas = src->respostas;
}
static int comentarioLer(ComentAchado *a, const char *p, const char *f) {
  char cru[8] = "";
  memset(a, 0, sizeof *a);
  // Decoded UTF-8 cannot exceed the JSON object's byte length.
  size_t cap = (size_t)(f - p) + 1;
  a->t = malloc(cap);
  if (!a->t) return 0;
  a->t[0] = 0;
  js_texto_linhas(p, f, "comment", a->t, cap);
  js_texto(p, f, "username", a->u, sizeof a->u);
  js_texto(p, f, "created_at", a->data, sizeof a->data);
  js_bruto(p, f, "spoiler", cru, sizeof cru);
  a->spoiler = !strcmp(cru, "true");
  a->respostas = (int)js_num(p, f, "replies", 0);
  a->c = (int)js_num(p, f, "likes", 0);
  a->nota = (int)js_num(p, f, "user_rating", 0);
  char lg[12] = ""; js_texto(p, f, "language", lg, sizeof lg);
  if (lg[0] && lg[1]) { a->l[0] = lg[0] | 32; a->l[1] = lg[1] | 32; }
  if (!a->t[0]) { free(a->t); a->t = NULL; return 0; }
  return 1;
}

// EPISODE COMMENTS, the other side of the "Série | Episódio" selector that the reference puts above the cards. They are a DIFFERENT query (/shows/<id>/seasons/<t>/episodes/<e>/comments/likes), not a filter of the series list: Trakt stores the two separately, and episode comments never appear in the series list.
//
// Loaded on demand, only when the owner picks "Episódio", because the cost is one trip per episode and most visits never switch tab.
static ExComentario *comentEp;
static int epCap, epPagina, epMais, epTmdb;
#define EP_PAGINA 8
static RedeGrupo *epGrupo;
typedef struct {
  char show[24], chaveTmdb[160];
  int t, e, pagina, tmdb, serie;
  long idTmdb;
  NvPerfilSessao sessao;
  RedeJob *job;
} EpPedido;
static ExEpNotas epNotas;
static int  nComentEp;
static int  epTempAtual, epNumAtual;    // de que episodio a lista acima e
static int  epFioVivo;
static char epShow[24];
static int  epPedTemp, epPedNum;
static NvPerfilSessao epComentSessao;
static int  nComent;
static struct { char titulo[120], ano[8], imdb[16], poster[NV_ARTE_URL_MAX]; } rel[EX_REL_MAX];
// Watched: one bit per episode, up to 40 episodes in 20 seasons. A fixed vector, because the query happens in the DRAWING of each card, on every frame: a list search there would cost more than the answer.
#define EX_VIS_T 20
#define EX_VIS_E 40
static unsigned char vistos[EX_VIS_T][EX_VIS_E];
static int progressoPronto, proximoT, proximoE;
// HOW MANY EPISODES HAVE AIRED AND HOW MANY ARE WATCHED, the two numbers at the TOP of the /progress/watched response. They cannot be derived from the `vistos` matrix: it is [EX_VIS_T][EX_VIS_E], and a series larger than that falls out of it silently. Trakt's "aired" already leaves out episodes that have not aired yet, which is exactly the right denominator for a percentage.
static int epsExibidos, epsVistos;
// HOW MANY WATCHED THE MAP (vistoep) HAD when epsVistos was read from Trakt. The hero shows epsVistos + (map now - epsBase): marking/unmarking from the menu, the player or the Agenda changes the map at once, and without this the "% assistido" line stayed frozen until the page was reopened.
static int epsBase;
// Revision of the vistoep map on the Trakt read: if it changed, what Trakt said about the "next episode" and the `vistos` matrix is stale, and the map wins.
static unsigned epsRev;
static int  nRel;
static struct { int numero; int nEps; struct { int ep, nota; } eps[EX_EP_MAX]; }
            temps[EX_TEMP_MAX];
static int  nTemps;
static char colNome[80];
// The collection's own art (poster w342 and backdrop w780, absolute URL) and its synopsis: the page's mini card and the saga's list screen.
static char colCapa[160], colFundo[160], colSinopse[600];
// Ficha tecnica e trailers: mesma viagem /movie/<id> da colecao.
static char fichaStatus[32], fichaPaises[160], fichaCert[24], fichaLanc[16], fichaDigital[16];
static char fichaCertIt[12];   // Casa (2026-12-15): item 52, the Italian certification alone, for the "Official age" badge style
// ORIGINAL LANGUAGE of the title, from TMDB's `original_language`. It comes in the SAME body of /movie/<id> and /tv/<id> that this file already downloads: no extra trip. Empty when TMDB does not answer, and empty is a state to handle, not an error: whoever reads it falls back to the earlier behaviour.
//
// Cinemeta does NOT have this field. Checked on 17/09 on tt0118799 (La vita e bella): it returns `country` = "Italy", which is the PRODUCTION country. Deriving the language from the country gets every co-production and every multilingual country wrong, so that derivation does not exist here.
static char fichaIdiomaOrig[8];
static int  fichaDur;
// SERIES SCHEDULE: next episode and status, from the SAME /tv/<id> body. See agenda.h for why it is not Trakt. These fields always existed in this body; the old parse threw them away, as it threw away the film's status and runtime before the technical sheet existed.
static char agStatus[32], agDataProx[16], agDataUlt[16], agNomeEp[120];
static int  agTemp, agEp;
static struct { char yt[16], nome[80], mini[80]; int idiomaPreferido; } trailer[EX_TRAILER_MAX];
static int  nTrailer;
// The hero needs a trailer before the person opens the detail page, but loading all of `extras_pedir` at that point would make credits, sheet, related items and images compete with the artwork. We keep a separate queue that only queries /videos. The thread is single; new requests replace the pending generation, and a stale response is discarded.
// Casa (2026-12-18): owner, Mi Box: "Report" (Rai 3 investigative show) played the trailer of something unrelated. TMDB has
// no Italian video for it, so the YouTube search by NAME ran, and a one-word common name ("Report") matches other works.
// Documentaries, news, reality and talk shows (TMDB genres 99, 10763, 10764, 10767; for films 99) are mostly local
// programmes with no trailer of their own: for them only the videos tied to the TMDB id are used, never the name search.
// `corpo` is the TMDB details sheet of the title (its root "genres" array).
static int semBuscaPorNome(const char *corpo, int serie) {
  const char *g;
  if (!corpo) return 0;
  for (g = js_array(corpo, NULL, "genres"); g; g = js_prox(js_fim(g))) {
    int id = (int)js_num(g, js_fim(g), "id", 0);
    if (id == 99 || (serie && (id == 10763 || id == 10764 || id == 10767))) return 1;
  }
  return 0;
}

typedef struct { char yt[16]; int idiomaPreferido, dub; } HeroTrailer;  // Casa (2026-12-11): dub = trailerbusca_marca of the title
static HeroTrailer heroTrailer[EX_TRAILER_MAX];
static int nHeroTrailer;
static char heroTrailerPedido[24];
static int heroTrailerSerie;
static long heroTrailerTmdb;
// Trailer audio the cached ranking was made for: a change refetches.
static char heroTrailerAudio[16];
static unsigned long heroTrailerGer, heroTrailerExecutada;
static int heroTrailerVivo, heroTrailerFio;
static int heroTrailerTentativas;
static time_t heroTrailerTentativaEm;
static pthread_t heroTrailerThread;
static pthread_cond_t heroTrailerCv = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t heroTrailerTrava = PTHREAD_MUTEX_INITIALIZER;
// An empty result can be a passing failure (timeout, 5xx, Wi-Fi waking up). The same work may try again after this interval; a valid result stays idempotent and does not repeat the trip.
#define HERO_TRAILER_RETRY_S 30
static struct { char titulo[120], ano[8], poster[160], sinopse[420]; long tmdb;
                int nota; } col[EX_COL_MAX];
static int  nCol;
// PRODUCTION COMPANIES AND NETWORKS, for the row of logos on the detail page. On the web they are two sections ("Production", "Network"); here they become a single list, and the network comes first for series, as in renderCompanySections of the reference. `rede` decides the type of the TMDB source that OK opens (NETWORK x COMPANY).
#define EX_EST_MAX 10
static struct { char nome[80], logo[220]; long tmdb; int rede; }
            estudio[EX_EST_MAX];
static int  nEstudio;
static long tmdbEmCurso;

static char idPedido[24], idEmCurso[24], audioPedido[16];
static NvPerfilSessao sessaoPedido;
static pthread_key_t sessaoDoFio;
static pthread_once_t sessaoDoFioUma = PTHREAD_ONCE_INIT;
static void criarSessaoDoFio(void) { pthread_key_create(&sessaoDoFio, free); }
static void definirSessaoDoFio(NvPerfilSessao sessao) {
  NvPerfilSessao *p;
  pthread_once(&sessaoDoFioUma, criarSessaoDoFio);
  p = pthread_getspecific(sessaoDoFio);
  if (!p) { p = malloc(sizeof *p); if (p) pthread_setspecific(sessaoDoFio, p); }
  if (p) *p = sessao;
}
static int sessaoDoFioAtual(void) {
  NvPerfilSessao *p;
  pthread_once(&sessaoDoFioUma, criarSessaoDoFio);
  p = pthread_getspecific(sessaoDoFio);
  return nv_perfil_sessao_atual(p ? *p : 0);
}
static int  serieEmCurso, seriePedido, fioVivo;
// TWO PERMANENT THREADS, ONE GENERATION PER REQUEST (19/09).
//
// Before, each title opened created a new thread that made 7 to 9 requests IN SERIES: Trakt (progress, ratings, sheet, comments, seasons, related) and TMDB (find, sheet with images and videos, collection). Then it died. A new thread and a new libcurl handle (rede.c keeps one per thread) mean a new TLS handshake with Trakt and TMDB on every title: MEASURED on the C9, ~30 s between "basic meta on screen" and the ratings appearing. Now two threads stay alive for the whole session, one with the Trakt part and one with the TMDB part, running in PARALLEL over the warm connections; the last one to finish a generation builds the related items (which depend on both) and publishes. A new request in the middle only raises the generation: the threads abandon what they were doing at the check points (pedidoAindaAtual) and restart.
static pthread_cond_t cvTrabalho = PTHREAD_COND_INITIALIZER;
static int gerPedida, gerFeita[2], fiosProntos;
static void *lacoParte(void *arg);
static long tmdbPedido;
static pthread_t fio;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static void *buscar(void *arg);

static int pedidoAindaAtual(const char *id) {
  int atual;
  pthread_mutex_lock(&trava);
  atual = !strcmp(id, idPedido) && sessaoDoFioAtual();
  pthread_mutex_unlock(&trava);
  return atual;
}

// Trakt returns the rating as a fraction from 0 to 10 with decimals ("7.83521"); the rest of the app keeps the rating as an integer 0..100, like the `nota` field of the catalog.
static int para100(double v) {
  int n = (int)(v * 10.0 + 0.5);
  if (n < 0) n = 0;
  if (n > 100) n = 100;
  return n;
}

// A comment can have line breaks and escaped quotes; the drawing is a single running text box, so everything is replaced with a space. js_texto already resolves the quote escape and turns \\uXXXX into a space.
static void numaLinha(char *s) {
  for (; *s; s++) if (*s == '\n' || *s == '\r' || *s == '\t') *s = ' ';
}

// --- TMDB VIDEOS (page and hero trailers) ----------------------------------
//
// YouTube id: [A-Za-z0-9_-]{6,15}. It goes into the thumbnail URL and into window.open/luna-send; anything else is left out.
static int heroTrailerIdValido(const char *id) {
  size_t n, i;
  if (!id) return 0;
  n = strlen(id);
  if (n < 6 || n > 15) return 0;
  for (i = 0; i < n; i++)
    if (!((id[i] >= 'A' && id[i] <= 'Z') ||
          (id[i] >= 'a' && id[i] <= 'z') ||
          (id[i] >= '0' && id[i] <= '9') || id[i] == '_' || id[i] == '-')) return 0;
  return 1;
}

typedef struct { char yt[16], nome[80], pub[32]; int peso, ordem, serie, idiomaPreferido; } VideoTmdb;

// VIDEO LANGUAGES. With `language=pt-BR` alone, TMDB returns in /videos ONLY the videos tagged in Portuguese, and a series trailer is almost always in English or has no language (iso_639_1 null). That was the empty list of #123. `include_video_language` widens it to the interface language, English and the untagged ones: "pt,en,null"; in English, "en,null".
// TRAILER AUDIO (Ajustes > Trailers). "" = automatic (interface language, then original language and English), "~" = original then English, or an ISO code from the language list. The test injects the value, without Ajustes.
#ifdef NUVIO_TRAILER_TEST
static const char *testeAudio = "";
void extras_teste_trailer_audio(const char *cod) { testeAudio = cod ? cod : ""; }
#define PREF_AUDIO() testeAudio
#else
#define PREF_AUDIO() ajustes_trailer_audio()
#endif

// Target language of the trailer, "xx" or "xx-RR": what the ranking wants and what include_video_language asks for. "pt" chosen without an interface in Portuguese falls back to pt-BR (the language list does not distinguish the variant).
static void alvoDeVideo(const char *idioma, const char *original, char *dst, size_t cap) {
  const char *p = PREF_AUDIO();
  const char *audioLang = idioma;
  if (!p || !p[0]) {
    audioLang = ling_conta_audio_valor();
    if (!audioLang || !audioLang[0]) audioLang = idioma;
    snprintf(dst, cap, "%s", audioLang && audioLang[0] && audioLang[1] ? audioLang : "en");
  }
  else if (!strcmp(p, "~")) snprintf(dst, cap, "%s", original && original[0] ? original : "en");
  else if (!strcmp(p, "pt") && idioma && !strncasecmp(idioma, "pt-", 3)) snprintf(dst, cap, "%s", idioma);
  else if (!strcmp(p, "pt")) snprintf(dst, cap, "pt-BR");
  else snprintf(dst, cap, "%s", p);
}

void extras_trailer_audio_iso(char *dst) {
  char alvo[16];
  dst[0] = 0;
  if (!strcmp(PREF_AUDIO(), "~")) return;
  alvoDeVideo(desc_tmdb_idioma(), "", alvo, sizeof alvo);
  if (alvo[0] && alvo[1]) { dst[0] = (char)(alvo[0] | 32); dst[1] = (char)(alvo[1] | 32); dst[2] = 0; }
}

// The chosen trailer audio may not be English, so callers wait for TMDB.
// Original is only known once TMDB answers.
static int idiomaPedido(void) {
  char alvo[16];
  if (!strcmp(PREF_AUDIO(), "~")) return 1;
  alvoDeVideo(desc_tmdb_idioma(), "", alvo, sizeof alvo);
  return strncasecmp(alvo, "en", 2) != 0;
}

// Casa (05/12/2026): 1 quando la lingua dei trailer e' una lingua precisa
// diversa dall'inglese (non "Originale"): allora valgono solo i trailer in
// quella lingua, mai l'inglese di Apple/IMDb come ripiego.
// Casa (05/12/2026): Android only. Other builds have no YouTube language
// search to fill the gap, so they keep the Apple/IMDb fallback.
int extras_trailer_so_idioma(void) {
#ifdef __ANDROID__
  if (!strcmp(PREF_AUDIO(), "~")) return 0;
  // Casa (2026-12-13): the trailers in another language come from the TMDB list. Without a key (or with
  // TMDB trailers switched off) that list never arrives, and refusing Apple/IMDb as well left no trailer at all.
  if (!desc_chave_tmdb() || !desc_chave_tmdb()[0] || !ajustes_tmdb_trailers()) return 0;
  return idiomaPedido();
#else
  return 0;
#endif
}

static void idiomasDeVideo(const char *idioma, const char *original, char *dst, size_t cap) {
  char alvo[16], iso[3] = "";
  alvoDeVideo(idioma, original, alvo, sizeof alvo);
  if (((alvo[0] | 32) >= 'a' && (alvo[0] | 32) <= 'z') &&
      ((alvo[1] | 32) >= 'a' && (alvo[1] | 32) <= 'z')) {
    iso[0] = (char)(alvo[0] | 32); iso[1] = (char)(alvo[1] | 32);
  }
  if (!iso[0] || !strcmp(iso, "en")) snprintf(dst, cap, "en,null");
  else snprintf(dst, cap, "%s,en,null", iso);
  if ((!PREF_AUDIO()[0] || !strcmp(PREF_AUDIO(), "~")) && original && original[0] &&
      strcmp(original, iso) && strcmp(original, "en"))
    snprintf(dst, cap, "%s,%s,en,null", iso, original);
}

// URL of the sheet /movie|tv/<id> with the append the toggles ask for. `videos` applies to both types: the series did not ask (its trailer row did not exist in its layout) and was left with no TMDB trailer. On the Samsung, where YouTube is the only source left, that meant no trailer at all (#123).
static void urlFicha(char *dst, size_t cap, int serie, long idT,
                     const char *chave, const char *idioma,
                     int datas, int trailers, int mais, const char *original) {
  char append[80] = "", langs[24] = "", extra[48] = "";
  if (!serie && datas) snprintf(append, sizeof append, "release_dates");
  // Casa (15/12/2026): item 52, the series' age rating lives in content_ratings (release_dates is films only), and it was never
  // asked for: the Details page could not show a rating badge on any series. Same toggle as the films' dates.
  if (serie && datas) snprintf(append, sizeof append, "content_ratings");
  if (trailers) {
    snprintf(append + strlen(append), sizeof append - strlen(append), "%svideos", append[0] ? "," : "");
    idiomasDeVideo(idioma, original, langs, sizeof langs);
    snprintf(extra, sizeof extra, "&include_video_language=%s", langs);
  }
  if (mais) snprintf(append + strlen(append), sizeof append - strlen(append), "%srecommendations", append[0] ? "," : "");
  // keywords alongside the sheet: the post-credits scene signal comes in the SAME body (TMDB 179430/179431), with no new trip.
  if (!serie) snprintf(append + strlen(append), sizeof append - strlen(append), "%skeywords", append[0] ? "," : "");
  // Casa (2026-12-18): the aliases feed the exact-word title check of the sources (fontetitulo.h).
  snprintf(append + strlen(append), sizeof append - strlen(append), "%salternative_titles", append[0] ? "," : "");
  snprintf(dst, cap, "%s/%s/%ld?api_key=%s&language=%s%s%s%s",
           "https://api.themoviedb.org/3", serie ? "tv" : "movie", idT,
           chave, idioma, append[0] ? "&append_to_response=" : "", append, extra);
}

// Standalone /videos: the hero's one (season 0 = of the work) and the fallback of the sheet to the most recent season (/tv/<id>/season/<n>/videos).
static void urlVideos(char *dst, size_t cap, int serie, long idT, int temp,
                      const char *chave, const char *idioma, const char *original) {
  char langs[24], seg[24] = "";
  idiomasDeVideo(idioma, original, langs, sizeof langs);
  if (serie && temp > 0) snprintf(seg, sizeof seg, "/season/%d", temp);
  snprintf(dst, cap,
           "https://api.themoviedb.org/3/%s/%ld%s/videos?api_key=%s&language=%s"
           "&include_video_language=%s",
           serie ? "tv" : "movie", idT, seg, chave, idioma, langs);
}

// Promo de episodio nao e trailer da serie ("Episode 4 Preview",
// "Episódio 3 | Prévia"). Ficam de fora so na serie.
// Casa (05/12/2026): TMDB lists accessible cuts (audio description, sign
// language) as plain "Trailer", often tagged "en": skip them by name. The name
// is lowered, punctuation becomes a space and both ends get one, so markers are
// whole words: "Deaf U" or "Deafula" are real titles, so plain "deaf" is not a
// marker.
static int nomeAcessivel(const char *nm) {
  // " audiodescri" and " audio descri" are prefixes: they also catch the
  // Portuguese "audiodescrição", whose accented bytes stay as they are.
  static const char *const M[] = { " audiodescri", " audio descri", " for the deaf ",
    " deaf interpreted ", " hearing impaired ", " non udenti ", " sign language ",
    " lingua dei segni ", " asl ", " bsl ", " libras ", " sdh ", NULL };
  char low[180]; size_t n = 0; int k, esp = 1;
  low[n++] = ' ';
  for (; *nm && n + 2 < sizeof low; nm++) {
    unsigned char c = (unsigned char)*nm;
    if (c >= 0x80 || (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z')) {
      low[n++] = (char)(c < 0x80 ? (c | 32) : c); esp = 0;
    } else if (!esp) { low[n++] = ' '; esp = 1; }
  }
  if (!esp) low[n++] = ' ';
  low[n] = 0;
  for (k = 0; M[k]; k++) if (strstr(low, M[k])) return 1;
  return 0;
}

static int nomeDeEpisodio(const char *nm) {
  static const char *const M[] = { "episode", "episodio", "episódio", NULL };
  char low[80];
  size_t i;
  int k;
  for (i = 0; nm[i] && i + 1 < sizeof low; i++)
    low[i] = (nm[i] >= 'A' && nm[i] <= 'Z') ? (char)(nm[i] | 32) : nm[i];
  low[i] = 0;
  for (k = 0; M[k]; k++) if (strstr(low, M[k])) return 1;
  return 0;
}

// Language and region rank first. Within one language rank, series prefer the newest publication, then Trailer over Teaser; movies keep TMDB order. The type goes in each element, not in a global: the hero thread and the page thread sort at the same time.
static int cmpVideo(const void *pa, const void *pb) {
  const VideoTmdb *a = pa, *b = pb;
  int c;
  if (a->peso / 4 != b->peso / 4) return b->peso / 4 - a->peso / 4;
  if (a->serie && (c = strcmp(b->pub, a->pub)) != 0) return c;
  if (a->peso != b->peso) return b->peso - a->peso;
  return a->ordem - b->ordem;
}

// videos.results[] -> only YouTube, only Trailer/Teaser. `v` is the first element of results (js_array). It reads ALL of them before cutting at `max`: the series sort needs to see the newest, which TMDB does not put first.
#define VIDEOS_LIDOS 40
static int parsearVideos(const char *v, int serie, const char *idioma, const char *original,
                         VideoTmdb *saida, int max) {
  VideoTmdb todos[VIDEOS_LIDOS];
  char alvo[16], iso[3] = "", reg[3] = "";
  int n = 0, i;
  alvoDeVideo(idioma, original, alvo, sizeof alvo);
  iso[0] = (char)(alvo[0] | 32); iso[1] = (char)(alvo[1] | 32);
  if (alvo[2] == '-' && alvo[3] && alvo[4]) {
    reg[0] = (char)(alvo[3] & ~32); reg[1] = (char)(alvo[4] & ~32);
  }
  while (v && n < VIDEOS_LIDOS) {
    const char *vf = js_fim(v);
    char site[24] = "", tipo[24] = "", key[16] = "", nm[80] = "", lg[8] = "", rg[8] = "";
    js_texto(v, vf, "site", site, sizeof site);
    js_texto(v, vf, "type", tipo, sizeof tipo);
    js_texto(v, vf, "key",  key,  sizeof key);
    js_texto(v, vf, "name", nm,   sizeof nm);
    js_texto(v, vf, "iso_639_1", lg, sizeof lg);
    js_texto(v, vf, "iso_3166_1", rg, sizeof rg);
    if (heroTrailerIdValido(key) && !strcmp(site, "YouTube") &&
        (!strcmp(tipo, "Trailer") || !strcmp(tipo, "Teaser")) &&
        !(serie && nomeDeEpisodio(nm)) && !nomeAcessivel(nm)) {
      VideoTmdb *o = &todos[n];
      memset(o, 0, sizeof *o);
      snprintf(o->yt, sizeof o->yt, "%s", key);
      snprintf(o->nome, sizeof o->nome, "%s", nm[0] ? nm : "Trailer");
      js_texto(v, vf, "published_at", o->pub, sizeof o->pub);
      // peso: 8 idioma-alvo, +4 a regiao (pt-BR sobre pt-PT), +1 Trailer
      // (desempate da serie).
      o->peso = (!strcmp(lg, iso) ? 8 + (reg[0] && !strcmp(rg, reg) ? 4 : 0) : ((!PREF_AUDIO()[0] && original && original[0] && !strcmp(lg, original)) ? 4 :
                        !strcmp(lg, "en") ? 2 : 0)) +
                (serie && !strcmp(tipo, "Trailer") ? 1 : 0);
      // Casa (2026-12-11): within the chosen language, dubbed before subtitled
      // (still above English: 8-3 > 2).
      if (!strcmp(lg, iso) && strcmp(iso, "en")) {
        int m = trailerbusca_marca(nm);
        o->peso += m > 0 ? 2 : m < 0 ? -3 : 0;
      }
      o->idiomaPreferido = strcmp(iso, "en") && !strcmp(lg, iso);
      o->ordem = n;
      o->serie = serie;
      n++;
    }
    v = js_prox(vf);
  }
  qsort(todos, (size_t)n, sizeof todos[0], cmpVideo);
  if (n > max) n = max;
  for (i = 0; i < n; i++) saida[i] = todos[i];
  return n;
}

// The trailers from inside the sheet's body (append videos).
static int trailersDaFicha(const char *corpo, const char *fim, int serie,
                           const char *idioma, VideoTmdb *saida, int max) {
  const char *vid;
  char original[8] = "";
  if (!corpo) return 0;
  // `results` appears more than once in the body (release_dates, videos, recommendations); it searches from the videos block.
  js_texto_raiz(corpo, "original_language", original, sizeof original);
  vid = strstr(corpo, "\"videos\"");
  if (!vid) return 0;
  return parsearVideos(js_array(vid, fim, "results"), serie, idioma, original, saida, max);
}

// Copy to the page row (call with `trava`).
static void publicarTrailers(const VideoTmdb *vt, int nv) {
  int k;
  for (k = 0; k < nv && k < EX_TRAILER_MAX; k++) {
    trailer[k].idiomaPreferido = vt[k].idiomaPreferido;
    snprintf(trailer[k].yt,   sizeof trailer[k].yt,   "%s", vt[k].yt);
    snprintf(trailer[k].nome, sizeof trailer[k].nome, "%s", vt[k].nome);
    snprintf(trailer[k].mini, sizeof trailer[k].mini,
             "https://img.youtube.com/vi/%s/hqdefault.jpg", vt[k].yt);
  }
  nTrailer = k;
}

#ifdef NUVIO_TRAILER_TEST
void extras_teste_idiomas_video(const char *idioma, const char *original, char *dst, unsigned cap) {
  idiomasDeVideo(idioma, original, dst, cap);
}
void extras_teste_url_ficha(char *dst, unsigned cap, int serie, long id,
                            const char *idioma, int trailers) {
  urlFicha(dst, cap, serie, id, "K", idioma, 1, trailers, 1, "");
}
int extras_teste_trailers_ficha(const char *corpo, int serie, const char *idioma,
                                char yt[][16], int max) {
  VideoTmdb v[EX_TRAILER_MAX];
  int n, i;
  if (max > EX_TRAILER_MAX) max = EX_TRAILER_MAX;
  n = trailersDaFicha(corpo, corpo ? corpo + strlen(corpo) : NULL, serie, idioma, v, max);
  for (i = 0; i < n; i++) snprintf(yt[i], 16, "%s", v[i].yt);
  publicarTrailers(v, n);
  return n;
}
#endif

// `parte` 0 = Trakt, 1 = TMDB/MDBList, 2 = both in series (no thread). The related items and the final publication go to whoever finishes last (relacionadosEPublicar), because they depend on both parts.
static void relacionadosEPublicar(const char *id, int serie, int temTrakt);

static int fonteDe(const char *fonte) {
  int k;
  if (!fonte || !fonte[0]) return -1;
  for (k = 0; k < EX_NFONTES; k++)
    if (!strcmp(fonte, FONTE[k])) return k;
  return -1;
}

static void amostraCorpo(const char *corpo, char *dst, unsigned tam) {
  unsigned i, n = 0;
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!corpo) return;
  for (i = 0; corpo[i] && n + 1 < tam && n < 120; i++) {
    unsigned char c = (unsigned char)corpo[i];
    if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    dst[n++] = (char)c;
  }
  dst[n] = 0;
}

static int publicarMdbNota(const char *id, int fonte, int cru, long tmdbId,
                           int serie) {
  if (fonte < 0 || fonte >= EX_NFONTES || cru <= 0) return 0;
  pthread_mutex_lock(&trava);
  if (!strcmp(id, idPedido) && sessaoDoFioAtual()) {
    notas[fonte] = cru;
    if (fonte == EX_IMDB) {
      imdbnota_publicar(id, cru);
      imdbnota_alias_tmdb(id, tmdbId, serie);
    }
  }
  pthread_mutex_unlock(&trava);
  return 1;
}

static int mdblistPostProvedor(const char *id, int fonte, long tmdbId, int serie) {
  const char *cabJ[2] = { "content-type: application/json", NULL };
  char u[300], corpoPost[80], *rp;
  double v;
  snprintf(corpoPost, sizeof corpoPost,
           "{\"ids\":[\"%s\"],\"provider\":\"imdb\"}", id);
  snprintf(u, sizeof u, "https://api.mdblist.com/rating/%s/%s?apikey=%s",
           serie ? "show" : "movie", FONTE[fonte], mdbChave);
  rp = rede_postar(u, 12, cabJ, corpoPost);
  if (!rp) return 0;
  v = js_num(rp, NULL, "rating", -1.0);
  free(rp);
  if (v < 0.0) return 0;
  return publicarMdbNota(id, fonte, nf_cru(fonte, v), tmdbId, serie);
}

static int aplicarMdblist(const char *id, const char *corpo, long tmdbId,
                          int serie, int *pedidas) {
  const char *p, *fim;
  int k, comNota = 0;
  if (!corpo) return 0;
  fim = corpo + strlen(corpo);
  p = js_array(corpo, fim, "ratings");
  if (p) {
    for (; p; p = js_prox(js_fim(p))) {
      char fonte[24];
      double v;
      int f;
      fim = js_fim(p);
      if (!js_texto(p, fim, "source", fonte, sizeof fonte)) continue;
      f = fonteDe(fonte);
      if (f < 0) continue;
      if (pedidas) (*pedidas)++;
      if (f >= EX_METAUSER && !ajustes_nota_titulo(f)) continue;
      v = js_num(p, fim, "score", -1.0);
      if (v < 0.0) v = js_num(p, fim, "value", -1.0);
      if (v < 0.0) v = js_num(p, fim, "rating", -1.0);
      if (v < 0.0) continue;
      if (publicarMdbNota(id, f, nf_cru(f, v), tmdbId, serie)) comNota++;
    }
    return comNota;
  }
  for (k = 0; k < EX_NFONTES; k++) {
    double v;
    if (k >= EX_METAUSER && !ajustes_nota_titulo(k)) continue;
    if (pedidas) (*pedidas)++;
    v = js_num(corpo, fim, FONTE[k], -1.0);
    if (v < 0.0) continue;
    if (publicarMdbNota(id, k, nf_cru(k, v), tmdbId, serie)) comNota++;
  }
  return comNota;
}

static void *buscar(void *arg) {
  const char *cab[4];
  char aut[200], chave[140], url[200], id[24];
  const char *tipo;
  char *corpo;
  int serie;
  long tmdbId;
  int parte = (int)(intptr_t)arg;
  unsigned long long historicoGeracao = cat_historico_geracao();
  unsigned long long credencialGeracao = trakt_credencial_geracao();
  NvPerfilSessao perfilSessao;

  pthread_mutex_lock(&trava);
  perfilSessao = sessaoPedido;
  snprintf(id, sizeof id, "%s", idEmCurso);
  serie = serieEmCurso;
  tmdbId = tmdbEmCurso;
  tipo = serie ? "shows" : "movies";
  pthread_mutex_unlock(&trava);
  definirSessaoDoFio(perfilSessao);
  if (!id[0] || !nv_perfil_sessao_atual(perfilSessao)) return NULL;

  // Trakt IS OPTIONAL. The blocks that depend on it (watched, Trakt rating, comments, ratings per episode, extra related items) run only when there is a session; the TMDB sheet, MDBList and the recommendations do not need it. Before this, an unlinked Trakt killed the whole thread, and the TMDB related items died with it, although they never query Trakt at all.
  int temTrakt = trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave);
  // HEADERS WITHOUT AN ACCOUNT, for the one block here that does not need one. MEASURED on 16/09/2026: `seasons?extended=episodes,full` answers 200 with `trakt-api-key` alone. The token was never needed there; it was only because it was tied to trakt_cabecalhos() that whoever had not linked Trakt got NO rating per episode (the "Avaliações" tab fell back to the film's cards) and no audience charts, which read the same list.
  // They are their OWN vectors and not a patch on `cab`: `cab` applies to the rest of the function, which still requires a real token.
  const char *cabPub[3];
  char chavePub[140];
  int temChave = trakt_cabecalhos_publicos(cabPub, chavePub, sizeof chavePub);

  // WHAT HAS ALREADY BEEN WATCHED COMES FIRST.
  //
  // It was LAST, after ratings, comments and a `seasons?extended=episodes,full` that brings the whole series: four trips before the watched mark appeared on the episode card. And it is the most visible data on the screen and the one that decides the label of the primary button ("Retomar"/"Próximo"), so it was exactly the last to arrive and the first thing the owner notices missing.
  // --- episodes already watched (series only) ---
  if (parte != 1 && serie && temTrakt) {
    snprintf(url, sizeof url,
             "https://api.trakt.tv/shows/%s/progress/watched", id);
    printf("[vistoep] %s: consulta trakt progress/watched\n", id);
    corpo = rede_baixar_com(url, 20, cab);
    if (corpo) {
      unsigned char novo[EX_VIS_T][EX_VIS_E];
      VistoFonte fonte;
      const char *p = js_array(corpo, NULL, "seasons");
      // THE TWO COUNTERS COME FROM THE HEADER, before the array, and they must be read BEFORE it: "completed" reappears as a BOOLEAN in each episode, and searching the whole body would find the first episode's value instead of the total. js_num over the slice that ends where the array begins solves it.
      int exib = 0, vist = 0;
      { const char *cab = strstr(corpo, "\"seasons\"");
        const char *fimCab = cab ? cab : corpo + strlen(corpo);
        exib = (int)js_num(corpo, fimCab, "aired", 0.0);
        vist = (int)js_num(corpo, fimCab, "completed", 0.0); }
      memset(novo, 0, sizeof novo);
      memset(&fonte, 0, sizeof fonte);
      while (p) {
        const char *f = js_fim(p);
        int t = (int)js_num(p, f, "number", -1.0);
        // THE MATRIX CEILING MUST NOT PRUNE THE MAP. This `if` was `t >= 0 && t < EX_VIS_T` and wrapped the whole loop: a series with 21 seasons silently lost season 21. The [20][40] matrix stays bounded (it is a fixed vector), but vistoep stores by key and has no reason to inherit its limit.
        if (t >= 0) {
          const char *q = js_array(p, f, "episodes");
          while (q) {
            const char *qf = js_fim(q);
            int en = (int)js_num(q, qf, "number", -1.0);
            // "completed" is a boolean; js_num does not read true/false, so it is read by its text. That is how the first version marked everything as unwatched, with no error at all.
            const char *c = strstr(q, "\"completed\"");
            int visto = 0;
            if (c && c < qf) { const char *v = c + 12;
                               while (*v == ' ' || *v == ':') v++;
                               visto = (*v == 't'); }
            // THE UNBOUNDED MAP receives the whole episode, watched or not. The matrix below only keeps the "yes" and does not distinguish "did not watch" from "do not know"; vistoep does, and that is what the bulk mark actions rely on. The matrix stays because extras_ep_visto has a caller in the drawing, and changing both in the same step would be too much.
            //
            // THROUGH THE SOURCES DOOR (vistoep_fonte), and not through vistoep_definir: Trakt repeats `completed:true` while its history has the episode, and it was this line that re-marked what the person had just unmarked (Silo, tt14688458). last_watched_at goes along because a watch NEWER than the unmark wins over it.
            if (en > 0) {
              int barrados = fonte.bloqueados;
              long long quandoMs = 0;
              if (visto) {
                char quando[40];
                if (js_texto(q, qf, "last_watched_at", quando, sizeof quando) && quando[0])
                  quandoMs = js_ms_iso(quando);
              }
              vistoep_fonte_se_sessao(id, t, en, visto, quandoMs, &fonte, perfilSessao);
              { char cru[16] = "ausente";
                js_bruto(q, qf, "completed", cru, sizeof cru);
                printf("[vistoep] %s T%dE%d: trakt completed=%s lido=%d last_ms=%lld mapa=%d\n",
                       id, t, en, cru, visto, quandoMs, vistoep_estado(id, t, en)); }
              // A blocked one does not go into the matrix nor into the watched count at the top.
              if (fonte.bloqueados != barrados) visto = 0;
            }
            if (visto && t < EX_VIS_T && en > 0 && en < EX_VIS_E) novo[t][en] = 1;
            q = js_prox(qf);
          }
        }
        p = js_prox(f);
      }
      // ONE LINE, and it exists because silence cannot be diagnosed. This is the only point that fills the map with watched episodes; without the log, "the mark does not appear in the list" cannot tell an empty response from a parser error or an overflowed ceiling. That exact doubt cost three deploys on the day the map was born.
      printf("[vistoep] %s: %d episodios no mapa (%d vistos)\n",
             id, vistoep_total(id), vistoep_contar(id));
      // AND THE LINE PER SOURCE: how many TRAKT marked in this read, how many it tried to mark, and how many the person's unmark blocked (and which). The Nuvio account does not write to the map while Trakt is active (sync.c), but what it HAS for this title comes out on the next line, and it answers, reading the TV's log, "who still thinks the episode was watched?".
      vistoep_fonte_log(id, "trakt", &fonte);
      { int discordam = 0, daConta = contalib_vistos_do_titulo(id, &discordam);
        printf("[vistoep] %s: conta Nuvio tem %d episodios (%d deles desmarcados aqui); "
               "nao aplicada ao mapa com Trakt ativo\n", id, daConta, discordam); }
      // THE TRAKT TOP counts what the person unmarked: without deducting it, the series went back to "100% watched" and to the watched seal with episodes unmarked.
      vist -= fonte.bloqueados;
      if (vist < 0) vist = 0;
      // THE WHOLE SERIES (#212): the poster seal and the detail's eye read the title history (cat_visto), and /sync/history never says "series watched", only episodes. The top counters say it: everything that has aired has been watched. With 0 aired nothing is asserted.
      if (exib > 0) trakt_historico_aplicar(id, "series", vist >= exib, historicoGeracao, credencialGeracao);
      fflush(stdout);
      int pt = 0, pe = 0;
      const char *prox = strstr(corpo, "\"next_episode\"");
      if (prox && (prox = strchr(prox, ':'))) {
        prox++;
        while (*prox == ' ' || *prox == '\n' || *prox == '\r' || *prox == '\t') prox++;
        if (*prox == '{') {
          const char *fim = js_fim(prox);
          pt = (int)js_num(prox, fim, "season", 0);
          pe = (int)js_num(prox, fim, "number", 0);
        }
      }
      // TRAKT'S "NEXT" is the one after the last that IT has as watched. With an unmarked episode it points past what the person unmarked; the first unwatched one in the map is the right answer (the same rule as extras_proximo_episodio when the map changes after the read).
      if (fonte.bloqueados > 0) {
        int mt = 0, me = 0;
        if (vistoep_primeiro_nao_visto(id, &mt, &me)) { pt = mt; pe = me; }
      }
      int valido = strstr(corpo, "\"seasons\"") != NULL;
      free(corpo);
      pthread_mutex_lock(&trava);
      if (!strcmp(id, idPedido) && sessaoDoFioAtual() && valido) {
        memcpy(vistos, novo, sizeof vistos);
        proximoT = pt; proximoE = pe; progressoPronto = 1;
        epsExibidos = exib; epsVistos = vist;
        epsBase = vistoep_contar(id);
        epsRev = vistoep_revisao();
      }
      pthread_mutex_unlock(&trava);
    } else {
      printf("[vistoep] %s: consulta trakt sem corpo; mapa preservado\n", id);
      fflush(stdout);
    }
  }

  // The user has already opened another title. Do not spend several optional trips on a screen that no longer exists; hand the thread over to the pending request.
  if (!pedidoAindaAtual(id)) return NULL;

  // --- nota ---
  if (parte != 1 && temTrakt) {
  snprintf(url, sizeof url, "https://api.trakt.tv/%s/%s/ratings", tipo, id);
  corpo = rede_baixar_com(url, 12, cab);
  // Diagnostic: "notas=0/11" did not say whether Trakt did not answer or answered without a rating; one line per result separates network from parse.
  if (!corpo) printf("[extras] %s: ratings trakt sem resposta\n", id);
  else if (js_num(corpo, NULL, "rating", 0.0) <= 0.0)
    printf("[extras] %s: ratings trakt respondeu sem nota\n", id);
  if (corpo) {
    int n = para100(js_num(corpo, NULL, "rating", 0.0));
    int v = (int)js_num(corpo, NULL, "votes", 0.0);
    free(corpo);
    pthread_mutex_lock(&trava);
    if (!strcmp(id, idPedido) && sessaoDoFioAtual()) {
      notaTrakt = n; votosTrakt = v;
      // Without an mdbList key this is the ONLY Trakt rating we will have; with a key, the next step overwrites it with the one mdbList returns, which is the same source the web shows.
      // notaTrakt is in 0..100 (the Trakt api returns 0..10). In the vector the scale is "raw x 10" and the trakt source is a percentage, so 6.7 -> 67% -> 670. Without this conversion the card showed 6.7% when there was no mdbList.
      if (!notas[EX_TRAKT]) notas[EX_TRAKT] = n * 10;
    }
    pthread_mutex_unlock(&trava);
  }
  }
  // Casa (2026-12-18): the Trakt rating step is over for this title (answered, failed or skipped).
  if (parte != 1) { pthread_mutex_lock(&trava);
                    if (!strcmp(id, idPedido) && serie == seriePedido && sessaoDoFioAtual()) notasFeitas |= 1;
                    pthread_mutex_unlock(&trava); }

  // --- series status (Trakt; TMDB already brought its own in the sheet) ---
  if (parte != 1 && serie && temTrakt && pedidoAindaAtual(id)) {
    snprintf(url,sizeof url,"https://api.trakt.tv/shows/%s?extended=full",id);
    corpo=rede_baixar_com(url,8,cab);
    if(corpo) {
      char estado[32]="";
      js_texto(corpo,NULL,"status",estado,sizeof estado);
      free(corpo);
      pthread_mutex_lock(&trava);
      if(!strcmp(id,idPedido) && sessaoDoFioAtual()) snprintf(fichaStatus,sizeof fichaStatus,"%s",estado);
      pthread_mutex_unlock(&trava);
    }
  }

  //
  // One GET per title: /imdb/{movie|show}/{id} returns all the sources in ratings[]. The old /?i= now only answers the API's help page (http 200, no ratings). The POST per provider only read "rating" and came back 0/11 with the new body. mdblist_enabled cuts the QUERY: the ratings the app has on its own (Trakt directly, IMDb from the catalog) do not depend on this key.
  if (parte != 0 && mdbChave[0] && ajustes_mdblist_ligado()) {
    char u[300], amostra[128];
    int status = 0, pedidas = 0, comNota = 0;
    snprintf(u, sizeof u, "https://api.mdblist.com/imdb/%s/%s?apikey=%s",
             serie ? "show" : "movie", id, mdbChave);
    corpo = rede_baixar_st(u, 12, NULL, &status);
    if (corpo) {
      comNota = aplicarMdblist(id, corpo, tmdbId, serie, &pedidas);
      if (!comNota) {
        amostraCorpo(corpo, amostra, sizeof amostra);
        printf("[extras] %s: mdblist http=%d sem nota corpo=%s\n",
               id, status, amostra);
      }
      free(corpo);
    } else {
      printf("[extras] %s: mdblist http=%d sem resposta\n", id, status);
    }
    if (!comNota) {
      int k;
      for (k = 0; k < EX_NFONTES; k++) {
        if (k >= EX_METAUSER && !ajustes_nota_titulo(k)) continue;
        pedidas++;
        if (mdblistPostProvedor(id, k, tmdbId, serie)) comNota++;
      }
    }
    printf("[extras] %s: mdblist pediu %d fontes, %d com nota\n",
           id, pedidas, comNota);
  } else if (parte != 0) {
    // Until here a "notas=0/11" looked the same with or without a configured key.
    printf("[extras] %s: mdblist nao consultado (%s)\n", id,
           !mdbChave[0] ? "sem chave" : "ajuste desligado");
  }
  // Casa (2026-12-18): the MDBList step is over for this title (see notasFeitas).
  if (parte != 0) { pthread_mutex_lock(&trava);
                    if (!strcmp(id, idPedido) && serie == seriePedido && sessaoDoFioAtual()) notasFeitas |= 2;
                    pthread_mutex_unlock(&trava); }

  // --- comentarios, os mais curtidos primeiro ---
  // Public like the episode reviews: the comments row must not need a linked account.
  if (parte != 1 && (temTrakt || temChave)) {
  snprintf(url, sizeof url,
           "https://api.trakt.tv/%s/%s/comments/likes?limit=%d", tipo, id,
           EX_COMENT_MAX);
  corpo = rede_baixar_com(url, 12, temTrakt ? cab : cabPub);
  if (corpo) {
    ComentAchado achado[EX_COMENT_MAX];
    int n = 0;
    const char *p = strchr(corpo, '[');
    p = p ? p + 1 : NULL;
    // js_fim expects an object, not array whitespace or the closing bracket.
    while (p && *p && (unsigned char)*p <= ' ') p++;
    while (p && *p == '{' && n < EX_COMENT_MAX) {
      const char *f = js_fim(p);
      if (comentarioLer(&achado[n], p, f)) n++;
      p = js_prox(f);
    }
    free(corpo);
    // The ones in the interface language first (comentordem.h). No new request: it is only the order of the eight lines that have already arrived.
    coment_ordenar(achado, n, idioma_iso(ajustes_idioma()));
    pthread_mutex_lock(&trava);
    if (!strcmp(id, idPedido) && sessaoDoFioAtual()) {
      int k;
      comentariosLimpar(coment);
      for (k = 0; k < n; k++) comentarioPublicar(&coment[k], &achado[k]);
      nComent = n;
    }
    pthread_mutex_unlock(&trava);
    for (int k = 0; k < n; k++) free(achado[k].t);
  }
  }

  // --- ratings per episode, series only ---
  // ALSO WITHOUT AN ACCOUNT. See the note on cabPub above: the application key is enough for this call, so the condition is "there is some credential", not "there is a token". With a token the header stays the full one: there is no reason to ask anonymously for someone who is logged in.
  if (parte != 1 && serie && (temTrakt || temChave)) {
    snprintf(url, sizeof url,
             "https://api.trakt.tv/shows/%s/seasons?extended=episodes,full", id);
    corpo = rede_baixar_com(url, 20, temTrakt ? cab : cabPub);
    if (corpo) {
      int nt = 0;
      const char *p = strchr(corpo, '[');
      p = p ? p + 1 : NULL;
      while (p && nt < EX_TEMP_MAX) {
        const char *f = js_fim(p);
        int num = (int)js_num(p, f, "number", -1.0);
        // Temporada 0 e "especiais"; o web filtra `value > 0`.
        if (num > 0) {
          const char *q = js_array(p, f, "episodes");
          int ne = 0;
          while (q && ne < EX_EP_MAX) {
            const char *qf = js_fim(q);
            int en = (int)js_num(q, qf, "number", -1.0);
            double r = js_num(q, qf, "rating", 0.0);
            if (en > 0) {
              temps[nt].eps[ne].ep = en;
              temps[nt].eps[ne].nota = (int)(r * 10.0 + 0.5);
              ne++;
            }
            q = js_prox(qf);
          }
          if (ne > 0) { temps[nt].numero = num; temps[nt].nEps = ne; nt++; }
        }
        p = js_prox(f);
      }
      free(corpo);
      pthread_mutex_lock(&trava);
      if (!strcmp(id, idPedido) && sessaoDoFioAtual()) nTemps = nt;
      pthread_mutex_unlock(&trava);
    }
  }

  // --- TMDB: sheet, trailers, companies, recommendations (film AND series) ---
  //
  // Before, only the film went in here: the series had no network logos, no TMDB "More like this" and nothing from the append. What changes per type: the endpoint (movie x tv), the /find (movie_results x tv_results) and the append extras (release_dates exists only for films; for series the rating is content_ratings, and there is still nowhere to show it, since Details is films only).
  if (parte != 0) {
    const char *chave = desc_chave_tmdb();
    long idCol = 0, idT = tmdbId;
    char nome[80] = "";
    int tNums[EX_TEMP_MAX], nTNum = 0;
    int ultTemp = 0;   // > 0: fallback to the trailer for this season
    char tbNome[120] = "", tbOrig[120] = "";   // busca no YouTube (trailerbusca.h)
    int tbSemNome = 0;   // Casa (2026-12-18): documentary/news/reality/talk, see semBuscaPorNome
    int tbAno = 0;
    // The TMDB id only stays in the catalog AFTER the cast enrichment; on the FIRST opening of a title it is still 0, and the tab would not appear exactly on the visit in which the owner is looking. /find resolves it at once.
    if (chave[0] && idT <= 0) {
      snprintf(url, sizeof url,
               "https://api.themoviedb.org/3/find/%s?api_key=%s"
               "&external_source=imdb_id", id, chave);
      corpo = rede_baixar(url, 15);
      if (corpo) {
        const char *v = js_array(corpo, NULL, serie ? "tv_results" : "movie_results");
        if (v) idT = (long)js_num(v, js_fim(v), "id", 0.0);
        free(corpo);
      }
    }
    if (idT > 0) imdbnota_alias_tmdb(id,idT,serie);
    // Do not fetch when there is NOTHING switched on that depends on this trip: this saves the request when the owner turned off the sheet, trailers, companies and recommendations all at once, since each toggle already says it is not worth going. THE SERIES ALWAYS REQUESTS, and the film stays under the toggles.
    //
    // This body brings `status`, `next_episode_to_air` and `last_episode_to_air`, which are the SERIES SCHEDULE: basic page information, of the same standing that status and runtime have for a film, not an optional extra. Tying it to "Produtoras"/"Redes"/"Mais como este"/"Episodios" would make the premiere date disappear because of a toggle that is about something else.
    //
    // WHAT THIS COSTS, stated in full: on the default configuration, NOTHING: the four toggles come on and the request already happened. For someone who turned off all four, it is one GET /tv/<id> per series opened, which did not exist before.
    if (chave[0] && idT > 0 &&
        (serie ||
         (ajustes_tmdb_ficha() || ajustes_tmdb_datas() ||
          ajustes_tmdb_trailers() || ajustes_tmdb_col() ||
          ajustes_tmdb_prod()))) {
      // `append_to_response` makes TMDB return extras INSIDE this same body. The set follows the account's toggles: release_dates answers to tmdb_use_release_dates, videos to tmdb_use_trailers, recommendations to tmdb_use_more_like_this. The body always brings status, runtime and the companies/networks: reading them costs no trip at all.
      urlFicha(url, sizeof url, serie, idT, chave, desc_tmdb_idioma(),
               ajustes_tmdb_datas(), ajustes_tmdb_trailers(), ajustes_tmdb_mais(), "");
      corpo = rede_baixar(url, 15);
      if (corpo && ajustes_tmdb_trailers() &&
          (!PREF_AUDIO()[0] || !strcmp(PREF_AUDIO(), "~"))) {
        char original[8] = "";
        js_texto_raiz(corpo, "original_language", original, sizeof original);
        if (original[0] && strcmp(original, "en")) {
          char *comOriginal;
          urlFicha(url, sizeof url, serie, idT, chave, desc_tmdb_idioma(),
                   ajustes_tmdb_datas(), 1, ajustes_tmdb_mais(), original);
          comOriginal = rede_baixar(url, 15);
          if (comOriginal) { free(corpo); corpo = comOriginal; }
        }
      }
      if (corpo) {
        // The sheet below writes several global fields. It holds the same lock used by extras_pedir, so that a title change does not clear the fields in the middle of the parse and receive, right after, half of the old sheet.
        pthread_mutex_lock(&trava);
        if (strcmp(id, idPedido) || !sessaoDoFioAtual()) {
          pthread_mutex_unlock(&trava);
          free(corpo);
          return NULL;
        }
        const char *fimC = corpo + strlen(corpo);
        intro_registrar_tmdb(id,idT,corpo);
        // POST-CREDITS SCENE (TMDB 179430/179431), in the same body as the sheet. Series bring keywords at /tv/<id>/keywords (its own trip in descoberta.c); here it is films only. It writes the bit straight into the item: this thread does not have the CatItem `edit` of the detail.
        if (!serie) cat_marcar_pos_creditos(id, desc_tmdb_pos_creditos(corpo));
        // One line, in the body already in hand. See the note at fichaIdiomaOrig.
        js_texto(corpo, fimC, "original_language",
                 fichaIdiomaOrig, sizeof fichaIdiomaOrig);
        // Casa (2026-12-18): TMDB's local and original names, and a few aliases (US, GB, IT and the
        // app's region), for the exact-word title check of the sources list (streams.c suspeitaDe).
        { char t[160], iso[8], reg[8] = "";
          const char *lg = desc_tmdb_idioma(), *hif = lg ? strchr(lg, '-') : NULL;
          if (hif) snprintf(reg, sizeof reg, "%s", hif + 1);
          t[0] = 0; js_texto_raiz(corpo, serie ? "name" : "title", t, sizeof t); stream_titulos_acrescentar(id, t);
          t[0] = 0; js_texto_raiz(corpo, serie ? "original_name" : "original_title", t, sizeof t); stream_titulos_acrescentar(id, t);
          const char *alt = strstr(corpo, "\"alternative_titles\"");
          const char *p2 = alt ? js_array(alt, fimC, serie ? "results" : "titles") : NULL;
          for (int na = 0; p2 && na < 5; p2 = js_prox(js_fim(p2))) {
            const char *pf = js_fim(p2);
            iso[0] = t[0] = 0;
            js_texto(p2, pf, "iso_3166_1", iso, sizeof iso);
            if (strcmp(iso, "US") && strcmp(iso, "GB") && strcmp(iso, "IT") && (!reg[0] || strcmp(iso, reg))) continue;
            js_texto(p2, pf, "title", t, sizeof t);
            if (t[0]) { stream_titulos_acrescentar(id, t); na++; }
          } }
        // --- SERIES SCHEDULE (no extra trip) ----------------------
        //
        // `status`, `next_episode_to_air` and `last_episode_to_air` already came in this body and were being discarded. They are the three fields the title screen and the calendar need to say WHEN the next episode airs, or to say that the series has ended instead of inventing a date. See agenda.h.
        //
        // `null` is a legitimate value in both blocks: a series that has ended has no next episode. The guard compares the position of the "null" with that of the first key; without it, the search for '{' would skip to the next object in the body, and the ended series would inherit a date from something else.
        if (serie) {
          const char *b = strstr(corpo, "\"next_episode_to_air\"");
          agTemp = agEp = 0;
          agDataProx[0] = agNomeEp[0] = agDataUlt[0] = 0;
          js_texto(corpo, fimC, "status", agStatus, sizeof agStatus);
          if (b) {
            const char *o = strchr(b, '{');
            const char *nulo = strstr(b, "null");
            if (o && (!nulo || nulo > o)) {
              const char *of = js_fim(o);
              agTemp = (int)js_num(o, of, "season_number", 0.0);
              agEp   = (int)js_num(o, of, "episode_number", 0.0);
              js_texto(o, of, "air_date", agDataProx, sizeof agDataProx);
              js_texto(o, of, "name", agNomeEp, sizeof agNomeEp);
            }
          }
          b = strstr(corpo, "\"last_episode_to_air\"");
          if (b) {
            const char *o = strchr(b, '{');
            const char *nulo = strstr(b, "null");
            if (o && (!nulo || nulo > o))
              js_texto(o, js_fim(o), "air_date", agDataUlt, sizeof agDataUlt);
          }
        }
        if (!serie) {
          const char *b = strstr(corpo, "\"belongs_to_collection\"");
          if (b) {
            // A film with no saga has `"belongs_to_collection":null`, and the search for '{' skipped to the next object (the first genre): the genre id became a useless /collection/<id>. Same guard as the `null` of the schedule above.
            const char *o = strchr(b, '{');
            const char *nulo = strstr(b, "null");
            if (o && nulo && nulo < o) o = NULL;
            if (o) { const char *of = js_fim(o);
                     idCol = (long)js_num(o, of, "id", 0.0);
                     js_texto(o, of, "name", nome, sizeof nome); }
          }
        }

        // Movie alert eligibility uses dates already present in this response.
        if (!serie) {
          js_texto_raiz_em(corpo, fimC, "release_date", fichaLanc, sizeof fichaLanc);
          const char *rd = strstr(corpo, "\"release_dates\"");
          if (rd) rd = strchr(rd, '{');
          const char *res = rd ? js_array(rd, js_fim(rd), "results") : NULL;
          for (; res; res = js_prox(js_fim(res))) {
            const char *d = js_array(res, js_fim(res), "release_dates");
            for (; d; d = js_prox(js_fim(d))) if ((int)js_num(d, js_fim(d), "type", 0) == 4) {
              char dia[40] = "";
              js_texto(d, js_fim(d), "release_date", dia, sizeof dia);
              if (strlen(dia) >= 10 && (!fichaDigital[0] || strncmp(dia, fichaDigital, 10) < 0))
                snprintf(fichaDigital, sizeof fichaDigital, "%.10s", dia);
            }
          }
        }

        // --- technical sheet (films only: the series has no Details section) ---
        if (!serie && ajustes_tmdb_ficha()) {
        js_texto(corpo, fimC, "status", fichaStatus, sizeof fichaStatus);
        js_texto(corpo, fimC, "release_date", fichaLanc, sizeof fichaLanc);
        fichaDur = (int)js_num(corpo, fimC, "runtime", 0.0);
        // StreamFit (F03): TMDB's movie runtime for THIS id (still under the
        // trava and the idPedido check above). The movie's stream target is
        // its imdb id, the same string. Zero/absent says nothing.
        if (fichaDur > 0 && fichaDur < 1440) stream_fit_duracao(id, fichaDur * 60.0, SF_DUR_METADATA);

        // production_countries is an array of objects; it joins the names with a comma, as the reference shows ("United States of America, Canada"). It stops adding when the field fills up, instead of cutting a name in half.
        { const char *p2 = js_array(corpo, fimC, "production_countries");
          fichaPaises[0] = 0;
          while (p2) {
            char pn[80] = "";
            const char *pf = js_fim(p2);
            js_texto(p2, pf, "name", pn, sizeof pn);
            if (pn[0]) {
              size_t usado = strlen(fichaPaises);
              size_t cabe  = sizeof fichaPaises - usado;
              size_t quer  = strlen(pn) + (usado ? 2 : 0) + 1;
              if (quer > cabe) break;
              snprintf(fichaPaises + usado, cabe, "%s%s", usado ? ", " : "", pn);
            }
            p2 = js_prox(pf);
          } }
        }

        // Age rating: release_dates.results[] has one block per country, and each block has release_dates[] with `certification`. We prefer BR; failing that, US; failing both, the first non-empty one that appears. Many countries bring the key with an EMPTY string, and accepting the first occurrence without looking at the content filled the badge with nothing.
        // Casa (15/12/2026): item 52, also for SERIES, from content_ratings.results[] ({iso_3166_1, rating}, one per country,
        // no inner list): the same country preference and the same "code (country)" form as the film.
        if (ajustes_tmdb_datas())
        { const char *res = NULL;
          if (!serie) res = js_array(corpo, fimC, "results");
          else {
            const char *cr = strstr(corpo, "\"content_ratings\"");
            if (cr) cr = strchr(cr, '{');
            res = cr ? js_array(cr, js_fim(cr), "results") : NULL;
          }
          char br[12] = "", us[12] = "", qq[12] = "", lo[12] = "", reg[4] = "", qqPais[4] = "";
          char itc[12] = "";   // Casa (2026-12-15): item 52, published with fichaCert below
          // Casa (2026-12-15): the owner (Italian UI) saw "L", the Brazilian rating. The country of the
          // user's TMDB language comes first ("it-IT" -> IT), then US, then BR as before; a Brazilian
          // user still gets BR first because their region is BR.
          { const char *li = desc_tmdb_idioma(), *h = li ? strchr(li, '-') : NULL;
            if (h && h[1] && h[2]) { reg[0] = h[1]; reg[1] = h[2]; reg[2] = 0; } }
          while (res) {
            const char *rf = js_fim(res);
            char pais[8] = "", c[12] = "";
            js_texto(res, rf, "iso_3166_1", pais, sizeof pais);
            if (serie) js_texto(res, rf, "rating", c, sizeof c);   // Casa (15/12/2026): item 52
            else
            { const char *d = js_array(res, rf, "release_dates");
              while (d && !c[0]) {
                const char *df = js_fim(d);
                js_texto(d, df, "certification", c, sizeof c);
                d = js_prox(df);
              } }
            if (c[0]) {
              if (reg[0] && !strcmp(pais, reg)) snprintf(lo, sizeof lo, "%s", c);   // Casa (2026-12-15)
              if (!strcmp(pais, "IT")) snprintf(itc, sizeof itc, "%s", c);   // Casa (2026-12-15): item 52
              if      (!strcmp(pais, "BR")) snprintf(br, sizeof br, "%s", c);
              else if (!strcmp(pais, "US")) snprintf(us, sizeof us, "%s", c);
              else if (!qq[0])            { snprintf(qq, sizeof qq, "%s", c); snprintf(qqPais, sizeof qqPais, "%.2s", pais); }
            }
            res = js_prox(rf);
          }
          // Casa (2026-12-15): local first, and the country goes next to the code ("T (IT)"): a bare "T" or
          // "L" reads like a glitch, and the same letter means different things in different countries.
          { const char *cv = lo[0] ? lo : us[0] ? us : br[0] ? br : qq;
            const char *cp = lo[0] ? reg : us[0] ? "US" : br[0] ? "BR" : qqPais;
            if (cv[0] && cp[0]) snprintf(fichaCert, sizeof fichaCert, "%s (%s)", cv, cp);
            else snprintf(fichaCert, sizeof fichaCert, "%s", cv);
            snprintf(fichaCertIt, sizeof fichaCertIt, "%s", itc); } }   // Casa (2026-12-15): item 52

        // Trailers: videos.results[] (trailersDaFicha).
        if (ajustes_tmdb_trailers())
        { VideoTmdb vt[EX_TRAILER_MAX];
          int nv = trailersDaFicha(corpo, fimC, serie, desc_tmdb_idioma(),
                                      vt, EX_TRAILER_MAX);
          publicarTrailers(vt, nv);
          tbSemNome = semBuscaPorNome(corpo, serie);
          js_texto_raiz(corpo, serie ? "name" : "title", tbNome, sizeof tbNome);
          js_texto_raiz(corpo, serie ? "original_name" : "original_title", tbOrig, sizeof tbOrig);
          { char data[16] = "";
            js_texto_raiz(corpo, serie ? "first_air_date" : "release_date", data, sizeof data);
            tbAno = atoi(data); }
          // Series with no video for the work: the fallback below tries the most recent season. `seasons` comes in the same body; season 0 is Specials.
          if (serie && !nv) {
            const char *p2 = js_array(corpo, fimC, "seasons");
            while (p2) {
              const char *pf = js_fim(p2);
              int sn = (int)js_num(p2, pf, "season_number", -1.0);
              if (sn > ultTemp) ultTemp = sn;
              p2 = js_prox(pf);
            }
          } }

        // COMPANIES AND NETWORKS: the row of logos on the detail page. On the web (renderCompanySections) they are two sections, network first for series; here a single list, same order. The toggle separates the two: turning off "Produtoras" does not drop the series networks.
        { int ne = 0, passo;
          static const char *CAMPO[2] = { "production_companies", "networks" };
          // Series: networks first, as on the web; film: companies only (/movie has no networks field).
          for (passo = 0; passo < 2; passo++) {
            int rede = (passo == 1);
            const char *p2;
            if (!serie && rede) break;
            if (rede && !ajustes_tmdb_redes()) continue;
            if (!rede && !ajustes_tmdb_prod()) continue;
            p2 = js_array(corpo, fimC, CAMPO[passo]);
            while (p2 && ne < EX_EST_MAX) {
              const char *pf = js_fim(p2);
              char nm[80] = "", lg[220] = "", lp[160] = "";
              long tid;
              js_texto(p2, pf, "name", nm, sizeof nm);
              tid = (long)js_num(p2, pf, "id", 0.0);
              // logo_path is often .svg, which the SDL_image in the package does not decode. Keep it only when it is raster (png/jpg); the card falls back to the name.
              if (js_texto(p2, pf, "logo_path", lp, sizeof lp) &&
                  lp[0] == '/' && !strstr(lp, ".svg"))
                snprintf(lg, sizeof lg,
                         "https://image.tmdb.org/t/p/w185%s", lp);
              if (nm[0] || tid > 0) {
                snprintf(estudio[ne].nome, sizeof estudio[ne].nome, "%s", nm);
                snprintf(estudio[ne].logo, sizeof estudio[ne].logo, "%s", lg);
                estudio[ne].tmdb = tid;
                estudio[ne].rede = rede;
                ne++;
              }
              p2 = js_prox(pf);
            }
          }
          nEstudio = ne; }

        // "MORE LIKE THIS" FROM TMDB: recommendations.results[]. Fills rel[] with the TMDB id (no imdb yet); the detail opens it by the "tmdb:" prefix, as the actor credit already does. Trakt remains the answer when this append fails or comes back empty: see the `!nRel` guard in the related query just below.
        if (ajustes_tmdb_mais()) {
          const char *rec = strstr(corpo, "\"recommendations\"");
          const char *p2 = rec ? js_array(rec, fimC, "results") : NULL;
          int nr = 0;
          while (p2 && nr < EX_REL_MAX) {
            const char *pf = js_fim(p2);
            char t[120] = "", dt[16] = "", pp[200] = "";
            long tid;
            js_texto(p2, pf, serie ? "name" : "title", t, sizeof t);
            js_texto(p2, pf, serie ? "first_air_date" : "release_date",
                     dt, sizeof dt);
            if (js_texto(p2, pf, "poster_path", pp, sizeof pp) && pp[0] == '/') {
              char url2[230];
              snprintf(url2, sizeof url2,
                       "https://image.tmdb.org/t/p/w342%s", pp);
              snprintf(pp, sizeof pp, "%s", url2);
            } else pp[0] = 0;
            tid = (long)js_num(p2, pf, "id", 0.0);
            if (t[0] && tid > 0) {
              snprintf(rel[nr].titulo, sizeof rel[nr].titulo, "%s", t);
              if (strlen(dt) >= 4) { memcpy(rel[nr].ano, dt, 4); rel[nr].ano[4] = 0; }
              else rel[nr].ano[0] = 0;
              // The "tmdb:" marker is what detail.c checks on OK: the item has no imdb until the title is opened.
              snprintf(rel[nr].imdb, sizeof rel[nr].imdb, "tmdb:%ld", tid);
              snprintf(rel[nr].poster, sizeof rel[nr].poster, "%s", pp);
              nr++;
            }
            p2 = js_prox(pf);
          }
          nRel = nr;
        }

        // Declared seasons: the list of numbers that the episode enrichment (below, outside the body) will request one by one.
        if (serie && ajustes_tmdb_eps())
        { const char *p2 = js_array(corpo, fimC, "seasons");
          while (p2 && nTNum < EX_TEMP_MAX) {
            const char *pf = js_fim(p2);
            int sn = (int)js_num(p2, pf, "season_number", -1.0);
            if (sn > 0) tNums[nTNum++] = sn;
            p2 = js_prox(pf);
          } }

        pthread_mutex_unlock(&trava);
        free(corpo);
        // OUTSIDE THE LOCK on purpose: agenda_registrar writes to disk and has its own lock. Holding this module's lock during a file write would make the drawing wait for the disk on the main thread.
        if (serie && (agStatus[0] || agDataProx[0]))
          agenda_registrar(id, NULL, NULL, agStatus, agTemp, agEp, agNomeEp,
                           agDataProx, agDataUlt);
        // MOST RECENT SEASON TRAILER, when the work has none (#123). One extra GET only in that case; the season trailer belongs to the series, not to an episode.
        if (ultTemp > 0 && pedidoAindaAtual(id)) {
          char *cs;
          urlVideos(url, sizeof url, 1, idT, ultTemp, chave, desc_tmdb_idioma(), fichaIdiomaOrig);
          cs = rede_baixar(url, 15);
          if (cs) {
            VideoTmdb vt[EX_TRAILER_MAX];
            int nv = parsearVideos(js_array(cs, NULL, "results"), 1,
                                      desc_tmdb_idioma(), fichaIdiomaOrig, vt, EX_TRAILER_MAX);
            pthread_mutex_lock(&trava);
            if (!strcmp(id, idPedido) && sessaoDoFioAtual() && !nTrailer) {
              publicarTrailers(vt, nv);
            }
            pthread_mutex_unlock(&trava);
            free(cs);
          }
        }
#if defined(__ANDROID__) && !defined(NUVIO_TRAILER_TEST)
        // NO TRAILER IN THE CHOSEN LANGUAGE on TMDB (at home, 01/12/2026): The Diplomat only has the "Official Trailer" in English, and From not even that in Italian. The dubbed one is on the Italian YouTube channel; the search goes IN FRONT of the list, marked as language, and the rest stays as fallback. See trailerbusca.h.
        if (tbNome[0] && !tbSemNome && pedidoAindaAtual(id)) {
          char iso[4], yt[16], tit[120];
          // Casa (2026-12-11): dubbed first. TMDB's trailer in the language can be the
          // original audio with subtitles; unless its title says dubbed, YouTube is
          // asked too, and a result that says more clearly "dubbed" goes in front.
          int pref = -2, k;
          extras_trailer_audio_iso(iso);
          pthread_mutex_lock(&trava);
          for (k = 0; k < nTrailer; k++)
            if (trailer[k].idiomaPreferido) {
              int m = trailerbusca_marca(trailer[k].nome);
              if (m > pref) pref = m;
            }
          pthread_mutex_unlock(&trava);
          if (pref < 1 && iso[0] &&
              trailerbusca_yt(tbNome, tbOrig, iso, serie, tbAno, yt, sizeof yt, tit, sizeof tit) &&
              (pref == -2 || trailerbusca_marca(tit) > pref)) {
            pthread_mutex_lock(&trava);
            if (!strcmp(id, idPedido) && sessaoDoFioAtual()) {
              int n = nTrailer < EX_TRAILER_MAX ? nTrailer : EX_TRAILER_MAX - 1;
              for (k = 0; k < nTrailer; k++) if (!strcmp(trailer[k].yt, yt)) break;
              if (k < nTrailer) n = k;            // ja estava (em ingles?): sobe
              for (k = n; k > 0; k--) trailer[k] = trailer[k - 1];
              memset(&trailer[0], 0, sizeof trailer[0]);
              trailer[0].idiomaPreferido = 1;
              snprintf(trailer[0].yt, sizeof trailer[0].yt, "%s", yt);
              snprintf(trailer[0].nome, sizeof trailer[0].nome, "%s", tit);
              snprintf(trailer[0].mini, sizeof trailer[0].mini,
                       "https://img.youtube.com/vi/%s/hqdefault.jpg", yt);
              if (n == nTrailer) nTrailer++;
            }
            pthread_mutex_unlock(&trava);
          }
        }
#endif
      }
    }

    // TMDB EPISODE RATINGS: one request per season, like fetchEpisodeEnrichment on the web. The votes go into temps[] completing what Trakt does not have (rating 0 or missing episode); the per-episode ratings row does not need to know where they came from.
    if (serie && ajustes_tmdb_eps() && idT > 0) {
      int sn[EX_TEMP_MAX], nsn = 0, t2;
      // Union of the seasons that Trakt already gave with the ones TMDB declared.
      for (t2 = 0; t2 < nTemps && nsn < EX_TEMP_MAX; t2++)
        sn[nsn++] = temps[t2].numero;
      for (t2 = 0; t2 < nTNum && nsn < EX_TEMP_MAX; t2++) {
        int k, tem = 0;
        for (k = 0; k < nsn; k++) if (sn[k] == tNums[t2]) tem = 1;
        if (!tem) sn[nsn++] = tNums[t2];
      }
      for (t2 = 0; t2 < nsn; t2++) {
        // A season that Trakt already gave IN FULL (all episodes with a rating) needs no trip to TMDB. This was the longest tail in the chain: a 12-season series made 12 GETs to fill no gap at all.
        { int t3, completa = 0, e3;
          pthread_mutex_lock(&trava);
          for (t3 = 0; t3 < nTemps; t3++)
            if (temps[t3].numero == sn[t2]) break;
          if (t3 < nTemps && temps[t3].nEps > 0) {
            completa = 1;
            for (e3 = 0; e3 < temps[t3].nEps; e3++)
              if (!temps[t3].eps[e3].nota) { completa = 0; break; }
          }
          pthread_mutex_unlock(&trava);
          if (completa) continue; }
        snprintf(url, sizeof url,
                 "%s/tv/%ld/season/%d?api_key=%s&language=%s",
                 "https://api.themoviedb.org/3", idT, sn[t2], chave,
                 desc_tmdb_idioma());
        corpo = rede_baixar(url, 15);
        if (!corpo) continue;
        { struct { int ep, nota; } eps[EX_EP_MAX];
          int ne = 0;
          const char *p2 = js_array(corpo, NULL, "episodes");
          while (p2 && ne < EX_EP_MAX) {
            const char *pf = js_fim(p2);
            int en = (int)js_num(p2, pf, "episode_number", -1.0);
            double r = js_num(p2, pf, "vote_average", 0.0);
            if (en > 0 && r > 0.0) {
              eps[ne].ep = en;
              eps[ne].nota = (int)(r * 10.0 + 0.5);
              ne++;
            }
            p2 = js_prox(pf);
          }
          free(corpo);
          if (!ne) continue;
          pthread_mutex_lock(&trava);
          if (!strcmp(id, idPedido) && sessaoDoFioAtual()) {
            int t3;
            for (t3 = 0; t3 < nTemps; t3++)
              if (temps[t3].numero == sn[t2]) break;
            if (t3 == nTemps && nTemps < EX_TEMP_MAX) {
              temps[t3].numero = sn[t2];
              temps[t3].nEps = 0;
              nTemps++;
            }
            if (t3 < nTemps) {
              int e2;
              for (e2 = 0; e2 < ne; e2++) {
                int k;
                for (k = 0; k < temps[t3].nEps; k++)
                  if (temps[t3].eps[k].ep == eps[e2].ep) break;
                if (k < temps[t3].nEps) {
                  // Trakt with no rating (0) receives the one from TMDB; a real rating stays, since Trakt's reflects the community the app already uses.
                  if (!temps[t3].eps[k].nota)
                    temps[t3].eps[k].nota = eps[e2].nota;
                } else if (temps[t3].nEps < EX_EP_MAX) {
                  temps[t3].eps[k].ep = eps[e2].ep;
                  temps[t3].eps[k].nota = eps[e2].nota;
                  temps[t3].nEps++;
                }
              }
            }
          }
          pthread_mutex_unlock(&trava);
        }
      }
    }
    if (!serie && ajustes_tmdb_col() && idCol > 0) {
      snprintf(url, sizeof url, "%s/collection/%ld?api_key=%s&language=%s",
               "https://api.themoviedb.org/3", idCol, chave, desc_tmdb_idioma());
      corpo = rede_baixar(url, 15);
      if (corpo) {
        struct ColAch { char t[120], a[8], d[16], po[160], sin[420]; long id; int nota; }
            ach[EX_COL_MAX];
        char capa[160] = "", fundo[160] = "", sinC[600] = "", cam[96];
        int nc = 0;
        const char *p = js_array(corpo, NULL, "parts");
        // ROOT keys: "poster_path" and "overview" also exist inside each part, and js_texto would pick the first part's.
        if (js_texto_raiz(corpo, "poster_path", cam, sizeof cam) && cam[0] == '/')
          snprintf(capa, sizeof capa, "https://image.tmdb.org/t/p/w342%s", cam);
        if (js_texto_raiz(corpo, "backdrop_path", cam, sizeof cam) && cam[0] == '/')
          snprintf(fundo, sizeof fundo, "https://image.tmdb.org/t/p/w780%s", cam);
        js_texto_raiz(corpo, "overview", sinC, sizeof sinC);
        while (p && nc < EX_COL_MAX) {
          const char *f = js_fim(p);
          ach[nc].t[0] = ach[nc].a[0] = ach[nc].d[0] = 0;
          ach[nc].po[0] = ach[nc].sin[0] = 0;
          js_texto(p, f, "title", ach[nc].t, sizeof ach[nc].t);
          js_texto(p, f, "release_date", ach[nc].d, sizeof ach[nc].d);
          if (strlen(ach[nc].d) >= 4) { memcpy(ach[nc].a, ach[nc].d, 4); ach[nc].a[4] = 0; }
          ach[nc].id = (long)js_num(p, f, "id", 0.0);
          ach[nc].nota = (int)(js_num(p, f, "vote_average", 0.0) * 10.0 + 0.5);
          cam[0] = 0;
          js_texto(p, f, "poster_path", cam, sizeof cam);
          if (cam[0] == '/')
            snprintf(ach[nc].po, sizeof ach[nc].po, "https://image.tmdb.org/t/p/w342%s", cam);
          js_texto(p, f, "overview", ach[nc].sin, sizeof ach[nc].sin);
          if (ach[nc].t[0] && ach[nc].id > 0) nc++;
          p = js_prox(f);
        }
        free(corpo);
        // SAGA ORDER = release date. TMDB returns `parts` in the order the parts were registered, which is not always chronological; a part with no date (announced) goes to the end. Stable insertion: there are 12.
        { int i2, j2;
          for (i2 = 1; i2 < nc; i2++) {
            struct ColAch v = ach[i2];
            for (j2 = i2; j2 > 0; j2--) {
              const char *da = ach[j2 - 1].d, *db = v.d;
              int depois = (!da[0] && db[0]) || (da[0] && db[0] && strcmp(da, db) > 0);
              if (!depois) break;
              ach[j2] = ach[j2 - 1];
            }
            ach[j2] = v;
          } }
        pthread_mutex_lock(&trava);
        if (!strcmp(id, idPedido) && sessaoDoFioAtual()) {
          int k;
          snprintf(colNome, sizeof colNome, "%s", nome);
          snprintf(colCapa, sizeof colCapa, "%s", capa);
          snprintf(colFundo, sizeof colFundo, "%s", fundo);
          snprintf(colSinopse, sizeof colSinopse, "%s", sinC);
          for (k = 0; k < nc; k++) {
            snprintf(col[k].titulo, sizeof col[k].titulo, "%s", ach[k].t);
            snprintf(col[k].ano, sizeof col[k].ano, "%s", ach[k].a);
            snprintf(col[k].poster, sizeof col[k].poster, "%s", ach[k].po);
            snprintf(col[k].sinopse, sizeof col[k].sinopse, "%s", ach[k].sin);
            col[k].tmdb = ach[k].id;
            col[k].nota = ach[k].nota;
          }
          nCol = nc;
        }
        pthread_mutex_unlock(&trava);
      }
    }
  }

  marco(parte == 0 ? "extras: parte trakt pronta" : parte == 1 ? "extras: parte tmdb pronta" : "extras: partes prontas");
  // The two parts in series (no thread): the related items come right here.
  if (parte == 2) relacionadosEPublicar(id, serie, temTrakt);
  return NULL;
}

static void relacionadosEPublicar(const char *id, int serie, int temTrakt) {
  const char *cab[4];
  char aut[200], chave[140], url[200];
  const char *tipo = serie ? "shows" : "movies";
  char *corpo;
  if (!trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave)) temTrakt = 0;
  // Related items are optional and can cost one more trip. If the user has already opened another work, it does not even start.
  if (!pedidoAindaAtual(id)) return;

  // --- related ---
  // "More like this": when TMDB already filled rel[] through the recommendations append (tmdb_use_more_like_this), Trakt is not queried; the web makes the same choice (TMDB first, Trakt as the fallback). When the append failed or came back empty, Trakt answers as always.
  if (nRel == 0 && temTrakt)
  {
  snprintf(url, sizeof url,
           "https://api.trakt.tv/%s/%s/related?limit=%d&extended=images",
           tipo, id, EX_REL_MAX);
  corpo = rede_baixar_com(url, 15, cab);
  if (corpo) {
    struct { char t[120], a[8], i[16], po[200]; } achado[EX_REL_MAX];
    int n = 0;
    // p+1 and not js_prox: js_prox receives the END of the previous element, and here there is no previous one yet. With js_prox the first item was skipped and, in a three-item response, garbage was left over: the two lists came back empty.
    const char *p = strchr(corpo, '[');
    p = p ? p + 1 : NULL;
    while (p && n < EX_REL_MAX) {
      const char *f = js_fim(p);
      double ano;
      achado[n].t[0] = achado[n].i[0] = 0;
      js_texto(p, f, "title", achado[n].t, sizeof achado[n].t);
      js_texto(p, f, "imdb", achado[n].i, sizeof achado[n].i);
      // Searching for "poster" in the whole item grabs the WRONG field: Trakt sends `"colors":{"poster":["#D8D5CB",...]}` BEFORE `"images":{"poster":[...]}`, and the log of the first version showed `poster=https://#D8D5CB`: the artwork's average colour, not the artwork. The search starts inside the `images` object.
      { const char *img = strstr(p, "\"images\"");
        const char *v = (img && img < f) ? js_array(img, f, "poster") : NULL;
        achado[n].po[0] = 0;
        if (v && *v == '"') {
          const char *e = strchr(v + 1, '"');
          size_t k = e ? (size_t)(e - v - 1) : 0;
          // Trakt returns the path WITHOUT a scheme ("media.trakt.tv/..."); without https the texture cache treats it as a local file and finds nothing.
          if (k > 0 && k + 9 < sizeof achado[n].po) {
            memcpy(achado[n].po, "https://", 8);
            memcpy(achado[n].po + 8, v + 1, k);
            achado[n].po[8 + k] = 0;
            // .webp OUT. MEASURED on the TV: the SDL_image in this package has no WebP, and every Trakt poster arrives as `...jpg.webp`: 19 lines of "decode failed (Unsupported image format)" in a single start-up, and the symptom on screen was the empty card in the related items, both on the title page and at the end of playback.
            //
            // The server keeps the ORIGINAL under the same path without the suffix: checked with curl, `...jpg.webp` returns image/webp and `...jpg` returns image/jpeg for the same artwork. Removing five characters costs less than shipping libwebp in the package.
            { size_t t = strlen(achado[n].po);
              if (t > 5 && !strcmp(achado[n].po + t - 5, ".webp"))
                achado[n].po[t - 5] = 0; }
          }
        } }
      ano = js_num(p, f, "year", 0.0);
      if (ano > 1800.0) snprintf(achado[n].a, sizeof achado[n].a, "%d", (int)ano);
      else achado[n].a[0] = 0;
      if (achado[n].t[0] && achado[n].i[0]) n++;
      p = js_prox(f);
    }
    free(corpo);
    pthread_mutex_lock(&trava);
    if (!strcmp(id, idPedido) && sessaoDoFioAtual()) {
      int k;
      for (k = 0; k < n; k++) {
        snprintf(rel[k].titulo, sizeof rel[k].titulo, "%s", achado[k].t);
        snprintf(rel[k].ano, sizeof rel[k].ano, "%s", achado[k].a);
        snprintf(rel[k].imdb, sizeof rel[k].imdb, "%s", achado[k].i);
        snprintf(rel[k].poster, sizeof rel[k].poster, "%s", achado[k].po);
      }
      nRel = n;
    }
    pthread_mutex_unlock(&trava);
  }
  }

  { int k, q = 0;
    for (k = 0; k < EX_NFONTES; k++) if (notas[k]) q++;
    printf("[extras] %s -> notas=%d/%d coment=%d rel=%d temps=%d\n", id, q,
           EX_NFONTES, nComent, nRel, nTemps); }
  { char lb[160];   // the poster comes from the meta addon: it may carry its config
    printf("[extras] colecao \"%s\" -> %d | rel[0] poster=%s\n", colNome, nCol,
           nRel ? rede_url_log(rel[0].poster, lb, sizeof lb) : "(sem)"); }
  fflush(stdout);
  fflush(stdout);
  marco("extras: publicados");
}

// THE LOOP OF EACH PERMANENT THREAD. It waits for a new generation, does its part, and marks it done; whoever closes the generation (both parts done and no newer one requested) builds the related items and releases `fioVivo`.
static void *lacoParte(void *arg) {
  int parte = (int)(intptr_t)arg;
  pthread_mutex_lock(&trava);
  for (;;) {
    int g, serie, temTrakt;
    char id[24];
    while (gerFeita[parte] == gerPedida) pthread_cond_wait(&cvTrabalho, &trava);
    g = gerPedida;
    snprintf(id, sizeof id, "%s", idEmCurso);
    serie = serieEmCurso;
    pthread_mutex_unlock(&trava);
    buscar((void *)(intptr_t)parte);
    pthread_mutex_lock(&trava);
    gerFeita[parte] = g;
    if (gerFeita[0] == g && gerFeita[1] == g && g == gerPedida) {
      pthread_mutex_unlock(&trava);
      { const char *cab[4]; char aut[200], chave[140];
        temTrakt = trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave); }
      relacionadosEPublicar(id, serie, temTrakt);
      pthread_mutex_lock(&trava);
      if (g == gerPedida) fioVivo = 0;
    }
  }
  return NULL;
}

// CLEARS WHAT THE SCREEN SHOWS, under the lock. This is what each new request does before fetching, and what a request that will NOT fetch also has to do.
static void zerarPublicado(void) {
  comentariosLimpar(coment);
  notaTrakt = votosTrakt = nComent = nRel = nTemps = nCol = 0;
  colNome[0] = colCapa[0] = colFundo[0] = colSinopse[0] = 0;
  nTrailer = fichaDur = nEstudio = 0;
  fichaStatus[0] = fichaPaises[0] = fichaCert[0] = fichaLanc[0] = fichaDigital[0] = 0;
  fichaCertIt[0] = 0;   // Casa (2026-12-15): item 52
  fichaIdiomaOrig[0] = 0;
  agStatus[0] = agDataProx[0] = agDataUlt[0] = agNomeEp[0] = 0;
  agTemp = agEp = 0;
  memset(vistos, 0, sizeof vistos);
  progressoPronto = proximoT = proximoE = 0;
  epsExibidos = epsVistos = epsBase = 0;
  memset(notas, 0, sizeof notas);
  notasFeitas = 0;   // Casa (2026-12-18)
}

// A title without an id these sources know: nothing to fetch, and NOTHING TO SHOW.
//
// ISSUE #60: "trailers of one film appear in another; recommendations, studios and the sheet too". A title with no imdb (its own catalog item, id "kitsu:", "xperience:"...) made this function return on the first line WITHOUT clearing what the previous title left published, and the detail drew the trailers, the "More like this", the companies and the sheet of the film opened before. With the thread still running, an empty idPedido makes each publishing block (strcmp with idPedido) refuse whatever arrives.
static void esquecerPedido(void) {
  pthread_mutex_lock(&trava);
  idPedido[0] = 0;
  zerarPublicado();
  pthread_mutex_unlock(&trava);
}

void extras_pedir(const char *imdb, int serie, long tmdbId) {
  char id[24];
  const char *dp;
  if (!imdb || imdb[0] != 't' || !strncmp(imdb, "tmdb:", 5)) { esquecerPedido(); return; }
  // With no online source there is nothing to fetch: Trakt feeds watched, rating, comments and the extra related items; the TMDB key feeds the sheet, companies and "More like this"; MDBList feeds the ratings per source. Before, the test was only trakt_ativo, and an account without Trakt lost even what does not depend on it.
  if (!trakt_ativo() && !desc_chave_tmdb()[0] &&
      !(mdbChave[0] && ajustes_mdblist_ligado())) { esquecerPedido(); return; }
  // The catalog field can come with an episode ("tt9737326:2:1"), which is the format the source addons use. Trakt only knows the TITLE id: with the suffix it answers 404, and the three tabs stayed empty on every series.
  dp = strchr(imdb, ':');
  if (dp) { size_t n = (size_t)(dp - imdb);
            if (n >= sizeof id) n = sizeof id - 1;
            memcpy(id, imdb, n); id[n] = 0; }
  else snprintf(id, sizeof id, "%s", imdb);
  imdb = id;
  pthread_mutex_lock(&trava);
  // The same id with a DIFFERENT type and another request: a title of uncertain type ("anime") opens as a film, and /meta resolves it as a series. Then the extras must be redone via /tv and /shows (detail.c repeats it).
  if (!strcmp(idPedido, imdb) && seriePedido == serie &&
      !strcmp(audioPedido, PREF_AUDIO()) && nv_perfil_sessao_atual(sessaoPedido)) {
    printf("[vistoep] %s: extras reutilizados; fio=%d pronto=%d; sem nova consulta\n",
           imdb, fioVivo, progressoPronto);
    fflush(stdout);
    pthread_mutex_unlock(&trava); return; }
  snprintf(idPedido, sizeof idPedido, "%s", imdb);
  snprintf(audioPedido, sizeof audioPedido, "%s", PREF_AUDIO());
  sessaoPedido = nv_perfil_sessao_ler();
  seriePedido = serie;
  tmdbPedido = tmdbId;
  zerarPublicado();
  snprintf(idEmCurso, sizeof idEmCurso, "%s", imdb);
  serieEmCurso = serie;
  tmdbEmCurso = tmdbId;
  if (!fiosProntos) {
    pthread_t t;
    int k, ok = 1;
    for (k = 0; k < 2 && ok; k++)
      if (pthread_create(&t, NULL, lacoParte, (void *)(intptr_t)k) == 0) pthread_detach(t);
      else ok = 0;
    fiosProntos = ok ? 1 : -1;
  }
  fioVivo = 1;
  gerPedida++;
  pthread_cond_broadcast(&cvTrabalho);
  pthread_mutex_unlock(&trava);
  if (fiosProntos < 0) {
    // No threads: both parts in series in a disposable thread, as before.
    if (pthread_create(&fio, NULL, buscar, (void *)(intptr_t)2) == 0) pthread_detach(fio);
    else { pthread_mutex_lock(&trava); fioVivo = 0; pthread_mutex_unlock(&trava); }
  }
}

int extras_nota_trakt(void)  { return notaTrakt; }
int extras_votos_trakt(void) { return votosTrakt; }

int extras_n_comentarios(void) { return nComent; }
const char *extras_comentario_usuario(int i) {
  return (i >= 0 && i < nComent) ? coment[i].user : "";
}
// UI snapshots outlive worker publication/replacement of the heap text.
static const char *comentarioTexto(int ep, int i) {
  static char *copia[EX_COMENT_MAX], **copiaEp;
  static int capEp;
  if (i < 0 || (!ep && i >= EX_COMENT_MAX)) return "";
  pthread_mutex_lock(&trava);
  if (ep && i >= capEp) {
    int cap = i + 16;
    char **v = realloc(copiaEp, cap * sizeof *v);
    if (!v) { pthread_mutex_unlock(&trava); return ""; }
    memset(v + capEp, 0, (cap - capEp) * sizeof *v);
    copiaEp = v; capEp = cap;
  }
  const char *src = i < (ep ? nComentEp : nComent) ? (ep ? comentEp[i].texto : coment[i].texto) : NULL;
  if (!src) src = "";
  char **dst = ep ? &copiaEp[i] : &copia[i];
  if (!*dst || strcmp(*dst, src)) {
    char *nova = strdup(src);
    if (!nova) { pthread_mutex_unlock(&trava); return ""; }
    free(*dst); *dst = nova;
  }
  pthread_mutex_unlock(&trava);
  return *dst;
}
const char *extras_comentario_texto(int i) { return comentarioTexto(0, i); }
int extras_comentario_curtidas(int i) {
  return (i >= 0 && i < nComent) ? coment[i].curtidas : 0;
}

// --- comentarios do EPISODIO --------------------------------------------------

static int epAtual(const EpPedido *p) {
  return rede_job_estado(p->job) == REDE_OK && nv_perfil_sessao_atual(p->sessao) &&
    !strcmp(p->show, epShow) && p->t == epPedTemp && p->e == epPedNum;
}
static char *epBaixar(EpPedido *p, const char *url, const char *const *cab) {
  RedeResposta r = {0};
  RedePedido q = {.url=url, .cabecalhos=cab, .prazo_ms=12000, .seguir=1, .job=p->job};
  rede_pedir(&q, &r);
  char *body = NULL;
  if (r.erro == REDE_OK && r.status >= 200 && r.status < 300) { body = r.corpo; r.corpo = NULL; }
  rede_resposta_limpar(&r);
  return body;
}
static void *buscarEpComent(void *arg) {
  EpPedido *p = arg;
  const char *cab[4] = {0}; char chave[140], url[600];
  char *corpo = NULL;
  int n = 0, total = 0, raw = 0, source = p->tmdb, more = 0;
  ComentAchado achado[20] = {0};
  if (!source && trakt_cabecalhos_publicos(cab, chave, sizeof chave)) {
    snprintf(url, sizeof url,
      "https://api.trakt.tv/shows/%s/seasons/%d/episodes/%d/comments/likes?page=%d&limit=%d",
      p->show, p->t, p->e, p->pagina, EP_PAGINA);
    corpo = epBaixar(p, url, cab);
    const char *v = corpo ? strchr(corpo, '[') : NULL;
    v = v ? v + 1 : NULL;
    while (v && *v && (unsigned char)*v <= ' ') v++;
    while (v && *v == '{' && raw < EP_PAGINA) {
      const char *end = js_fim(v); raw++;
      if (comentarioLer(&achado[n], v, end)) n++;
      v = js_prox(end);
    }
    more = raw == EP_PAGINA;
    free(corpo); corpo = NULL;
  }
  if (!source && p->pagina == 1 && rede_job_estado(p->job) == REDE_OK) {
    snprintf(url, sizeof url, "https://api.trakt.tv/shows/%s/seasons/%d/episodes/%d/ratings", p->show, p->t, p->e);
    corpo = cab[0] ? epBaixar(p, url, cab) : NULL;
    ExEpNotas notas = {0};
    if (corpo) {
      const char *dist = strstr(corpo, "\"distribution\"");
      notas.nota = (int)(js_num(corpo, NULL, "rating", 0) * 10 + .5);
      notas.votos = (int)js_num(corpo, NULL, "votes", 0);
      for (int k=1; dist && k<=10; k++) {
        char key[4]; snprintf(key, sizeof key, "%d", k);
        notas.distribuicao[k] = (int)js_num(dist, NULL, key, 0);
      }
      free(corpo); corpo = NULL;
    }
    pthread_mutex_lock(&trava);
    if (epAtual(p)) epNotas = notas;
    pthread_mutex_unlock(&trava);
  }
  // TMDB has title-level reviews only. Never present these as episode reviews.
  if ((source || (p->pagina == 1 && n == 0)) && p->chaveTmdb[0] && rede_job_estado(p->job) == REDE_OK) {
    source = 1;
    if (p->idTmdb <= 0) {
      snprintf(url, sizeof url, "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id", p->show, p->chaveTmdb);
      corpo = epBaixar(p, url, NULL);
      const char *v = corpo ? js_array(corpo, NULL, p->serie ? "tv_results" : "movie_results") : NULL;
      if (v) p->idTmdb = (long)js_num(v, js_fim(v), "id", 0);
      free(corpo); corpo = NULL;
    }
    if (p->idTmdb > 0) {
      snprintf(url, sizeof url, "https://api.themoviedb.org/3/%s/%ld/reviews?api_key=%s&page=%d",
        p->serie ? "tv" : "movie", p->idTmdb, p->chaveTmdb, p->pagina);
      corpo = epBaixar(p, url, NULL);
      total = corpo ? (int)js_num(corpo, NULL, "total_pages", 0) : 0;
      const char *v = corpo ? js_array(corpo, NULL, "results") : NULL;
      raw = 0;
      while (v && *v == '{') {
        const char *end = js_fim(v);
        // TMDB pages contain at most 20 reviews; publish through the same feed.
        ComentAchado a = {0};
        a.t = malloc((size_t)(end-v)+1);
        if (a.t) {
          js_texto_linhas(v,end,"content",a.t,(size_t)(end-v)+1);
          js_texto(v,end,"author",a.u,sizeof a.u);
          js_texto(v,end,"created_at",a.data,sizeof a.data);
          a.nota = (int)js_num(v,end,"rating",0);
          if (n < 20 && a.t[0]) achado[n++] = a;
          else free(a.t);
        }
        raw++; v = js_prox(end);
      }
      free(corpo); corpo = NULL;
      more = p->pagina < total;
    } else more = 0;
  }
  coment_ordenar(achado,n,idioma_iso(ajustes_idioma()));
  pthread_mutex_lock(&trava);
  if (epAtual(p)) {

    for (int k=0; k<n; k++) {
      int duplicate = 0;
      for (int j=0; j<nComentEp; j++)
        if (!strcmp(comentEp[j].user,achado[k].u) && !strcmp(comentEp[j].data,achado[k].data) &&
            !strcmp(comentEp[j].texto,achado[k].t)) { duplicate=1; break; }
      if (duplicate) continue;
      if (nComentEp == epCap) {
        int cap = epCap + 16;
        ExComentario *v = realloc(comentEp,cap*sizeof *v);
        if (!v) { more=0; break; }
        memset(v+epCap,0,(cap-epCap)*sizeof *v); comentEp=v; epCap=cap;
      }
      comentarioPublicar(&comentEp[nComentEp++], &achado[k]);
    }
    epTempAtual=p->t; epNumAtual=p->e; epPagina=p->pagina;
    epMais=more; epTmdb=source; epFioVivo=0;
  }
  pthread_mutex_unlock(&trava);
  for (int k=0;k<n;k++) free(achado[k].t);
  rede_job_soltar(p->job); free(p);
  return NULL;
}
static void epIniciar(void) {
  EpPedido *p=calloc(1,sizeof *p); pthread_t f;
  if (!p) { epFioVivo=0; epMais=0; return; }
  snprintf(p->show,sizeof p->show,"%s",epShow);
  snprintf(p->chaveTmdb,sizeof p->chaveTmdb,"%s",desc_chave_tmdb());
  p->t=epPedTemp; p->e=epPedNum; p->pagina=epPagina+1;
  p->tmdb=epTmdb; p->sessao=epComentSessao; p->serie=1;
  int idx=cat_indice_por_imdb(epShow); const CatItem *ci=cat_item(idx);
  if (ci) { p->idTmdb=ci->tmdb; p->serie=strcmp(ci->tipo,"movie")!=0; }
  if (!epGrupo) epGrupo=rede_grupo_criar();
  p->job=rede_job_criar(epGrupo);
  epFioVivo=1;
  if (!p->job || pthread_create(&f,NULL,buscarEpComent,p)!=0) {
    if (p->job) rede_job_soltar(p->job);
    free(p); epFioVivo=0; epMais=0;
  } else pthread_detach(f);
}
void extras_comentarios_ep_cancelar(void) {
  pthread_mutex_lock(&trava);
  if (epGrupo) rede_grupo_avancar(epGrupo);
  epFioVivo=0;
  pthread_mutex_unlock(&trava);
}
void extras_pedir_comentarios_ep(const char *imdbSerie,int t,int e) {
  if (!imdbSerie || !*imdbSerie || t<0 || e<=0) return;
  char show[24]; snprintf(show,sizeof show,"%s",imdbSerie);
  char *dp=strchr(show,':'); if (dp) *dp=0;
  pthread_mutex_lock(&trava);
  if (!strcmp(show,epShow) && t==epPedTemp && e==epPedNum &&
      nv_perfil_sessao_atual(epComentSessao) && (epFioVivo || (t==epTempAtual && e==epNumAtual))) {
    pthread_mutex_unlock(&trava); return;
  }
  if (epGrupo) rede_grupo_avancar(epGrupo);
  for (int i=0;i<nComentEp;i++) { free(comentEp[i].texto); memset(&comentEp[i],0,sizeof comentEp[i]); }
  snprintf(epShow,sizeof epShow,"%s",show);
  epPedTemp=t; epPedNum=e; epComentSessao=nv_perfil_sessao_ler();
  epPagina=epTmdb=nComentEp=epTempAtual=epNumAtual=0; epMais=1;
  memset(&epNotas,0,sizeof epNotas);
  epIniciar();
  pthread_mutex_unlock(&trava);
}
void extras_comentarios_ep_mais(void) {
  pthread_mutex_lock(&trava);
  if (epMais && !epFioVivo && nv_perfil_sessao_atual(epComentSessao)) epIniciar();
  pthread_mutex_unlock(&trava);
}
int extras_comentarios_ep_tem_mais(void) { pthread_mutex_lock(&trava); int n=epMais; pthread_mutex_unlock(&trava); return n; }
int extras_comentarios_ep_tmdb(void) { pthread_mutex_lock(&trava); int n=epTmdb; pthread_mutex_unlock(&trava); return n; }

int extras_comentarios_ep_do(const char *imdb, int t, int e) {
  char show[24]; int ok;
  snprintf(show, sizeof show, "%s", imdb ? imdb : "");
  { char *dp = strchr(show, ':'); if (dp) *dp = 0; }
  pthread_mutex_lock(&trava);
  ok = !strcmp(show, epShow) && t == epPedTemp && e == epPedNum && nv_perfil_sessao_atual(epComentSessao);
  pthread_mutex_unlock(&trava);
  return ok;
}
void extras_notas_ep(ExEpNotas *saida) {
  pthread_mutex_lock(&trava); *saida = epNotas; pthread_mutex_unlock(&trava);
}
// Copy short fields while locked: append may realloc the feed on another thread.
static const char *epCampo(int i,int field) {
  static char copy[3][40];
  pthread_mutex_lock(&trava);
  const char *s="";
  if (i>=0 && i<nComentEp) s=field==0?comentEp[i].user:field==1?comentEp[i].data:comentEp[i].lingua;
  snprintf(copy[field],sizeof copy[field],"%s",s);
  pthread_mutex_unlock(&trava); return copy[field];
}
static int epNumero(int i,int field) {
  pthread_mutex_lock(&trava); int n=0;
  if (i>=0 && i<nComentEp) n=field==0?comentEp[i].nota:field==1?comentEp[i].curtidas:field==2?comentEp[i].respostas:comentEp[i].spoiler;
  pthread_mutex_unlock(&trava); return n;
}
const char *extras_comentario_ep_data(int i) { return epCampo(i,1); }
int extras_comentario_ep_respostas(int i) { return epNumero(i,2); }
int extras_comentario_ep_spoiler(int i) { return epNumero(i,3); }
int extras_n_comentarios_ep(void) { pthread_mutex_lock(&trava); int n=nComentEp; pthread_mutex_unlock(&trava); return n; }
int extras_comentarios_ep_carregando(void) { pthread_mutex_lock(&trava); int n=epFioVivo; pthread_mutex_unlock(&trava); return n; }

// The extras thread is still running. It serves to tell "has not arrived yet" from "there is none", which are the same empty list: without this, the film page showed a hole where the recommendations will be, until they arrived.
int extras_carregando(void) {
  int v;
  pthread_mutex_lock(&trava);
  v = fioVivo;
  pthread_mutex_unlock(&trava);
  return v;
}
// Casa (2026-12-18): 1 once both rating trips of the open title are over, or the extras thread is no longer running.
int extras_notas_prontas(void) {
  int v;
  pthread_mutex_lock(&trava);
  v = notasFeitas == 3 || !fioVivo;
  pthread_mutex_unlock(&trava);
  return v;
}
const char *extras_comentario_ep_usuario(int i) {
  return epCampo(i,0);
}
const char *extras_comentario_ep_texto(int i) { return comentarioTexto(1, i); }
int extras_comentario_ep_curtidas(int i) {
  return epNumero(i,1);
}
int extras_comentario_ep_nota(int i) {
  return epNumero(i,0);
}

// Comment language when it is NOT the interface one (empty when it is, or when Trakt did not say): this is what the "EN" tag on the card asks.
const char *extras_comentario_lingua(int i) {
  return (i >= 0 && i < nComent && !coment_mesmo_idioma(coment[i].lingua,
          idioma_iso(ajustes_idioma()))) ? coment[i].lingua : "";
}
const char *extras_comentario_ep_lingua(int i) {
  const char *s=epCampo(i,2);
  return !coment_mesmo_idioma(s,idioma_iso(ajustes_idioma())) ? s : "";
}
const char *extras_comentario_data(int ep, int i) {
  return ep ? extras_comentario_ep_data(i) : i>=0 && i<nComent ? coment[i].data : "";
}
int extras_comentario_spoiler(int ep, int i) {
  return ep ? extras_comentario_ep_spoiler(i) : i>=0 && i<nComent ? coment[i].spoiler : 0;
}
int extras_comentario_respostas(int ep, int i) {
  return ep ? extras_comentario_ep_respostas(i) : i>=0 && i<nComent ? coment[i].respostas : 0;
}
int extras_comentario_nota(int i) {
  return (i >= 0 && i < nComent) ? coment[i].nota : 0;
}

const char *extras_ficha_status(void)        { return fichaStatus; }
const char *extras_agenda_status(void)       { return agStatus; }
const char *extras_agenda_data(void)         { return agDataProx; }
const char *extras_agenda_data_ultimo(void)  { return agDataUlt; }
const char *extras_agenda_nome_ep(void)      { return agNomeEp; }
int         extras_agenda_temporada(void)    { return agTemp; }
int         extras_agenda_episodio(void)     { return agEp; }
int         extras_ficha_duracao(void)       { return fichaDur; }
const char *extras_ficha_paises(void)        { return fichaPaises; }
const char *extras_ficha_classificacao(void) { return fichaCert; }
const char *extras_ficha_classificacao_it(void) { return fichaCertIt; }   // Casa (2026-12-15): item 52
const char *extras_ficha_lancamento(void)    { return fichaLanc; }
const char *extras_ficha_digital(void)       { return fichaDigital; }

int extras_n_trailers(void) { return nTrailer; }
int extras_trailer_idioma_preferido(int i) {
  if (!nTrailer && extras_carregando()) return idiomaPedido() ? -1 : 0;
  return i >= 0 && i < nTrailer && trailer[i].idiomaPreferido;
}
const char *extras_trailer_yt(int i) {
  return (i >= 0 && i < nTrailer) ? trailer[i].yt : "";
}
const char *extras_trailer_nome(int i) {
  return (i >= 0 && i < nTrailer) ? trailer[i].nome : "";
}
const char *extras_trailer_miniatura(int i) {
  return (i >= 0 && i < nTrailer) ? trailer[i].mini : "";
}

static void normalizarHeroId(const char *imdb, char *dst, size_t cap) {
  const char *p;
  size_t n;
  if (!dst || !cap) return;
  dst[0] = 0;
  if (!imdb || imdb[0] != 't' || !strncmp(imdb, "tmdb:", 5)) return;
  p = strchr(imdb, ':');
  n = p ? (size_t)(p - imdb) : strlen(imdb);
  if (n >= cap) n = cap - 1;
  memcpy(dst, imdb, n);
  dst[n] = 0;
}

// The answer is the same selection (and the same order) used by the page extras: parsearVideos. The hero only keeps the id.
static int parsearHeroVideos(const char *corpo, int serie, const char *idioma,
                             HeroTrailer *saida) {
  VideoTmdb v[EX_TRAILER_MAX];
  int n, i;
  if (!corpo || !saida) return 0;
  if (strstr(corpo, "\"videos\""))
    n = trailersDaFicha(corpo, NULL, serie, idioma, v, EX_TRAILER_MAX);
  else n = parsearVideos(js_array(corpo, NULL, "results"), serie, idioma, "", v, EX_TRAILER_MAX);
  for (i = 0; i < n; i++) {
    snprintf(saida[i].yt, sizeof saida[i].yt, "%s", v[i].yt);
    saida[i].idiomaPreferido = v[i].idiomaPreferido;
    saida[i].dub = trailerbusca_marca(v[i].nome);
  }
  return n;
}

#ifdef NUVIO_TRAILER_TEST
// Small test point for the parser used by the real worker. The normal target does not export this helper; the harness compiles with NUVIO_TRAILER_TEST and so exercises the same site/type/key filter without simulating the JSON in JavaScript.
void extras_teste_publicar_hero(const char *id, const char *corpo, const char *idioma) {
  snprintf(heroTrailerPedido, sizeof heroTrailerPedido, "%s", id);
  snprintf(heroTrailerAudio, sizeof heroTrailerAudio, "%s", PREF_AUDIO());
  nHeroTrailer = parsearHeroVideos(corpo, 0, idioma, heroTrailer);
  heroTrailerVivo = 0;
  heroTrailerExecutada = heroTrailerGer;
}
int extras_hero_trailer_parse(const char *corpo, char *dst, unsigned cap) {
  HeroTrailer encontrados[EX_TRAILER_MAX];
  int n = parsearHeroVideos(corpo, 0, "", encontrados);
  if (dst && cap) {
    dst[0] = 0;
    if (n > 0) snprintf(dst, cap, "%s", encontrados[0].yt);
  }
  return n;
}
int extras_teste_hero_serie(const char *corpo, const char *idioma, char *dst, unsigned cap) {
  HeroTrailer encontrados[EX_TRAILER_MAX];
  int n = parsearHeroVideos(corpo, 1, idioma, encontrados);
  dst[0] = 0;
  if (n > 0) snprintf(dst, cap, "%s", encontrados[0].yt);
  return n;
}
void extras_teste_url_hero(char *dst, unsigned cap, int serie, long id, const char *idioma) {
  urlVideos(dst, cap, serie, id, 0, "K", idioma, "");
}
#endif

static void *lacoHeroTrailer(void *ignorado) {
  (void)ignorado;
  for (;;) {
    char id[24], chave[140], url[640];
    int serie;
    long tmdb;
    unsigned long ger;
    HeroTrailer encontrados[EX_TRAILER_MAX];
    int n = 0, tbAno = 0;
    char tbNome[120] = "", tbOrig[120] = "";
    int tbSemNome = 0;   // Casa (2026-12-18): documentary/news/reality/talk, see semBuscaPorNome
    pthread_mutex_lock(&heroTrailerTrava);
    while (heroTrailerExecutada == heroTrailerGer)
      pthread_cond_wait(&heroTrailerCv, &heroTrailerTrava);
    ger = heroTrailerGer;
    snprintf(id, sizeof id, "%s", heroTrailerPedido);
    serie = heroTrailerSerie;
    tmdb = heroTrailerTmdb;
    heroTrailerExecutada = ger;
    pthread_mutex_unlock(&heroTrailerTrava);

    snprintf(chave, sizeof chave, "%s", desc_chave_tmdb());
    if (chave[0]) {
      // Casa (2026-12-12): some catalogs deliver a series as a movie (Piedone, tt34482495): the
      // lookup then came back empty, and with no name the YouTube search never ran. The IMDb id
      // decides: /find lists both kinds, and a movie sheet with another imdb_id is another work.
      // A failed request gets another try instead of being published as "no trailer".
      long idT = tmdb;
      int passo;
      for (passo = 0; passo < 3 && !tbNome[0]; passo++) {
        char *corpo;
        if (passo) {
          int velho;
          SDL_Delay(300);
          pthread_mutex_lock(&heroTrailerTrava);
          velho = ger != heroTrailerGer;
          pthread_mutex_unlock(&heroTrailerTrava);
          if (velho) break;
          if (!strncmp(id, "tt", 2)) idT = 0;
        }
        if (idT <= 0) {
          const char *v;
          snprintf(url, sizeof url,
                   "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
                   id, chave);
          corpo = rede_baixar(url, 4);
          if (!corpo) continue;
          v = js_array(corpo, NULL, serie ? "tv_results" : "movie_results");
          if (!v && (v = js_array(corpo, NULL, serie ? "movie_results" : "tv_results")) != NULL) {
            serie = !serie;
            printf("[trailer] hero %s: no catalogo com o tipo errado, e %s\n", id, serie ? "serie" : "filme");
            fflush(stdout);
          }
          if (v) idT = (long)js_num(v, js_fim(v), "id", 0.0);
          free(corpo);
          if (idT <= 0) break;   // TMDB answered: it does not know this title
        }
        urlFicha(url, sizeof url, serie, idT, chave, desc_tmdb_idioma(), 0, 1, 0, "");
        corpo = rede_baixar(url, 4);
        if (corpo) {
          char original[8] = "", outro[24] = "", iso[4];
          if (!serie && !strncmp(id, "tt", 2) &&
              js_texto_raiz(corpo, "imdb_id", outro, sizeof outro) && outro[0] && strcmp(outro, id)) {
            free(corpo);
            continue;
          }
          js_texto_raiz(corpo, "original_language", original, sizeof original);
          extras_trailer_audio_iso(iso);
          // Already in the first request when it is the chosen language itself.
          if ((!PREF_AUDIO()[0] || !strcmp(PREF_AUDIO(), "~")) &&
              original[0] && strcmp(original, "en") && strcmp(original, iso)) {
            char *comOriginal;
            urlFicha(url, sizeof url, serie, idT, chave, desc_tmdb_idioma(), 0, 1, 0, original);
            comOriginal = rede_baixar(url, 4);
            if (comOriginal) { free(corpo); corpo = comOriginal; }
          }
          tbSemNome = semBuscaPorNome(corpo, serie);
          js_texto_raiz(corpo, serie ? "name" : "title", tbNome, sizeof tbNome);
          js_texto_raiz(corpo, serie ? "original_name" : "original_title", tbOrig, sizeof tbOrig);
          { char data[16] = "";
            js_texto_raiz(corpo, serie ? "first_air_date" : "release_date", data, sizeof data);
            tbAno = atoi(data); }
          n = parsearHeroVideos(corpo, serie, desc_tmdb_idioma(), encontrados);
          free(corpo);
        }
      }
      printf("[trailer] hero %s: tmdb %s/%ld '%s' videos=%d%s\n", id, serie ? "tv" : "movie", idT, tbNome, n,
             tbSemNome ? " (no name search: documentary/news/reality/talk)" : "");
      fflush(stdout);
    }

#if defined(__ANDROID__) && !defined(NUVIO_TRAILER_TEST)
    // Casa (05/12/2026): no trailer in the chosen language on TMDB (e.g. From
    // in Italian): search YouTube like the title page does. One search per
    // title (trailerbusca caches misses too) and never for a request already
    // replaced while browsing the hero (short debounce first).
    // Casa (2026-12-11): also when TMDB's trailer in the language does not say
    // dubbed (same rule as the title page, see extras_pedir).
    { char iso[4]; int k, pref = -2, velho;
      for (k = 0; k < n; k++)
        if (encontrados[k].idiomaPreferido && encontrados[k].dub > pref) pref = encontrados[k].dub;
      extras_trailer_audio_iso(iso);
      if (pref < 1 && tbNome[0] && !tbSemNome && iso[0] && strcmp(iso, "en")) {
        SDL_Delay(350);
        pthread_mutex_lock(&heroTrailerTrava);
        velho = ger != heroTrailerGer || strcmp(id, heroTrailerPedido);
        pthread_mutex_unlock(&heroTrailerTrava);
        if (!velho) {
          char yt[16], tit[120];
          if (trailerbusca_yt(tbNome, tbOrig, iso, serie, tbAno, yt, sizeof yt, tit, sizeof tit) &&
              (pref == -2 || trailerbusca_marca(tit) > pref)) {
            int p = n;
            for (k = 0; k < n; k++) if (!strcmp(encontrados[k].yt, yt)) { p = k; break; }
            if (p == n) { if (n < EX_TRAILER_MAX) n++; else p = n - 1; }
            for (k = p; k > 0; k--) encontrados[k] = encontrados[k - 1];
            snprintf(encontrados[0].yt, sizeof encontrados[0].yt, "%s", yt);
            encontrados[0].idiomaPreferido = 1;
            encontrados[0].dub = trailerbusca_marca(tit);
          }
        }
      } }
#endif
    pthread_mutex_lock(&heroTrailerTrava);
    // The person may have changed the highlight during rede_baixar. In that case do not publish even an empty result: the new request keeps being processed in the next cycle of the same thread.
    if (ger == heroTrailerGer && !strcmp(id, heroTrailerPedido)) {
      int i;
      nHeroTrailer = n;
      for (i = 0; i < n; i++) heroTrailer[i] = encontrados[i];
      heroTrailerVivo = 0;
    }
    pthread_mutex_unlock(&heroTrailerTrava);
  }
  return NULL;
}

void extras_hero_trailer_pedir(const char *imdb, int serie, long tmdbId) {
  char id[24];
  time_t agora = time(NULL);
  normalizarHeroId(imdb, id, sizeof id);
  if (!id[0] || !desc_chave_tmdb()[0] || !ajustes_tmdb_trailers()) return;
  pthread_mutex_lock(&heroTrailerTrava);
  if (!strcmp(heroTrailerPedido, id) && heroTrailerSerie == serie &&
      heroTrailerTmdb == tmdbId && !strcmp(heroTrailerAudio, PREF_AUDIO())) {
    if (heroTrailerVivo || nHeroTrailer > 0 ||
        agora - heroTrailerTentativaEm < HERO_TRAILER_RETRY_S) {
      pthread_mutex_unlock(&heroTrailerTrava);
      return;
    }
  } else {
    heroTrailerTentativas = 0;
  }
  snprintf(heroTrailerPedido, sizeof heroTrailerPedido, "%s", id);
  snprintf(heroTrailerAudio, sizeof heroTrailerAudio, "%s", PREF_AUDIO());
  heroTrailerSerie = serie;
  heroTrailerTmdb = tmdbId;
  nHeroTrailer = 0;
  heroTrailerVivo = 1;
  heroTrailerTentativas++;
  heroTrailerTentativaEm = agora;
  heroTrailerGer++;
  if (!heroTrailerFio) {
    if (pthread_create(&heroTrailerThread, NULL, lacoHeroTrailer, NULL) == 0) {
      pthread_detach(heroTrailerThread);
      heroTrailerFio = 1;
    } else {
      heroTrailerVivo = 0;
      pthread_mutex_unlock(&heroTrailerTrava);
      return;
    }
  }
  pthread_cond_signal(&heroTrailerCv);
  pthread_mutex_unlock(&heroTrailerTrava);
}

int extras_hero_trailer_obter(const char *imdb, char *dst, unsigned cap) {
  return extras_hero_trailer_obter_i(imdb, 0, dst, cap);
}

// At home: the i-th of the list (YouTube removes videos that TMDB still lists).
int extras_hero_trailer_obter_i(const char *imdb, int i, char *dst, unsigned cap) {
  char id[24];
  int ok = 0;
  if (dst && cap) dst[0] = 0;
  normalizarHeroId(imdb, id, sizeof id);
  if (!id[0] || !dst || cap < 2) return 0;
  pthread_mutex_lock(&heroTrailerTrava);
  if (!strcmp(heroTrailerPedido, id) && !heroTrailerVivo &&
      heroTrailerExecutada == heroTrailerGer && i >= 0 && i < nHeroTrailer &&
      !strcmp(heroTrailerAudio, PREF_AUDIO())) {
    snprintf(dst, cap, "%s", heroTrailer[i].yt);
    ok = 1;
  }
  pthread_mutex_unlock(&heroTrailerTrava);
  return ok;
}

int extras_hero_trailer_idioma_preferido(const char *imdb) {
  return extras_hero_trailer_idioma_preferido_i(imdb, 0);
}

// At home: language of the i-th of the list (when the first one was removed from YouTube).
int extras_hero_trailer_idioma_preferido_i(const char *imdb, int i) {
  char id[24];
  int preferido;
  normalizarHeroId(imdb, id, sizeof id);
  pthread_mutex_lock(&heroTrailerTrava);
  if (id[0] && !strcmp(heroTrailerPedido, id) && !heroTrailerVivo &&
      heroTrailerExecutada == heroTrailerGer && !strcmp(heroTrailerAudio, PREF_AUDIO()))
    preferido = i >= 0 && i < nHeroTrailer && heroTrailer[i].idiomaPreferido;
  else preferido = idiomaPedido() ? -1 : 0;
  pthread_mutex_unlock(&heroTrailerTrava);
  return preferido;
}

// Opens the trailer in the platform's native app. The app has no built-in YouTube player; instead of promising and not delivering, it hands the video to the component each platform already has: the webOS browser (via luna-send) or the desktop browser (open). On Samsung, nothing (see below).
void extras_trailer_abrir(int i) {
  const char *yt = extras_trailer_yt(i);
  if (!yt[0]) return;
  char url[128];
  snprintf(url, sizeof url, "https://www.youtube.com/watch?v=%s", yt);
#ifdef NV_VIDAA
  printf("[extras] youtube externo indisponivel no VIDAA\n");
  fflush(stdout);
#elif defined(__EMSCRIPTEN__) || defined(NV_TPK) || defined(NV_ANDROID)
  // SAMSUNG (and Android, for now; TODO Intent ACTION_VIEW): NOW OPENS NOTHING (#136). In the wgt, window.open replaced the app's own page with youtube.com/watch: the video played, but "Voltar" no longer had Nuvio to return to. The Samsung trailer plays inside the app (detail.c, SEC_TRAILERS); reaching this point is a defect of the caller, and it stays on record.
  printf("[trailer] extras_trailer_abrir na Samsung ignorado (%s)\n", url);
  fflush(stdout);
#elif defined(NV_LINUX_DESKTOP)
  SDL_OpenURL(url);
#elif defined(__APPLE__)
  char cmd[160];
  snprintf(cmd, sizeof cmd, "open '%s'", url);
  system(cmd);
#else
  // webOS: luna-send launches the browser with the URL. The app runs as root, and /usr/bin/luna-send is accessible inside the jail.
  char cmd[512];
  snprintf(cmd, sizeof cmd,
    "luna-send -n 1 luna://com.webos.applicationManager/launch "
    "'{\"id\":\"com.webos.app.browser\",\"params\":{\"target\":\"%s\"}}'",
    url);
  system(cmd);
#endif
}

const char *extras_colecao_nome(void) { return colNome; }
int extras_n_colecao(void) { return nCol; }
const char *extras_colecao_titulo(int i) {
  return (i >= 0 && i < nCol) ? col[i].titulo : "";
}
const char *extras_colecao_ano(int i) {
  return (i >= 0 && i < nCol) ? col[i].ano : "";
}
long extras_colecao_tmdb(int i) { return (i >= 0 && i < nCol) ? col[i].tmdb : 0; }
const char *extras_colecao_capa(void) { return colCapa; }
const char *extras_colecao_fundo(void) { return colFundo; }
const char *extras_colecao_sinopse(void) { return colSinopse; }
const char *extras_colecao_poster(int i) {
  return (i >= 0 && i < nCol) ? posterprov_card(NULL, col[i].tmdb, "movie", col[i].poster) : "";
}
const char *extras_colecao_sinopse_parte(int i) {
  return (i >= 0 && i < nCol) ? col[i].sinopse : "";
}
int extras_colecao_nota(int i) { return (i >= 0 && i < nCol) ? col[i].nota : 0; }

// PRODUTORAS/REDES — ver a declaracao de `estudio` la em cima.
int extras_n_estudios(void) { return nEstudio; }
// The title's original language as shown on the sheet, or "" when it is not known.
const char *extras_idioma_original(void) { return fichaIdiomaOrig; }

const char *extras_estudio_nome(int i) {
  return (i >= 0 && i < nEstudio) ? estudio[i].nome : "";
}
const char *extras_estudio_logo(int i) {
  return (i >= 0 && i < nEstudio) ? estudio[i].logo : "";
}
long extras_estudio_tmdb(int i) {
  return (i >= 0 && i < nEstudio) ? estudio[i].tmdb : 0;
}
int extras_estudio_rede(int i) {
  return (i >= 0 && i < nEstudio) ? estudio[i].rede : 0;
}

int extras_n_temporadas(void) { return nTemps; }
int extras_temporada_numero(int t) {
  return (t >= 0 && t < nTemps) ? temps[t].numero : 0;
}
int extras_n_eps(int t) { return (t >= 0 && t < nTemps) ? temps[t].nEps : 0; }
int extras_ep_numero(int t, int i) {
  return (t >= 0 && t < nTemps && i >= 0 && i < temps[t].nEps) ? temps[t].eps[i].ep : 0;
}
int extras_ep_nota(int t, int i) {
  return (t >= 0 && t < nTemps && i >= 0 && i < temps[t].nEps) ? temps[t].eps[i].nota : 0;
}

int extras_n_relacionados(void) { return nRel; }
const char *extras_relacionado_titulo(int i) {
  return (i >= 0 && i < nRel) ? rel[i].titulo : "";
}
const char *extras_relacionado_ano(int i) {
  return (i >= 0 && i < nRel) ? rel[i].ano : "";
}
const char *extras_relacionado_imdb(int i) {
  return (i >= 0 && i < nRel) ? rel[i].imdb : "";
}
const char *extras_relacionado_poster(int i) {
  return (i >= 0 && i < nRel) ? rel[i].poster : "";
}

int extras_ep_visto(int temporada, int episodio) {
  char id[sizeof idPedido];
  int visto, m;
  pthread_mutex_lock(&trava);
  snprintf(id, sizeof id, "%s", idPedido);
  visto = (temporada >= 0 && temporada < EX_VIS_T && episodio >= 0 && episodio < EX_VIS_E)
              ? vistos[temporada][episodio] : 0;
  pthread_mutex_unlock(&trava);
  // THE LOCAL MAP WINS: marking/unmarking changes vistoep at once, and the matrix only changes on the next fetch. -1 = the map does not know, so the matrix counts.
  m = id[0] ? vistoep_estado(id, temporada, episodio) : -1;
  return m >= 0 ? m : visto;
}

int extras_progresso_pronto(void) {
  pthread_mutex_lock(&trava);
  int pronto = progressoPronto;
  pthread_mutex_unlock(&trava);
  return pronto;
}
// Returns 1 only when the history arrived AND the series has an aired episode. Zero aired is not "0% watched": it is a series that has not premiered yet, and 0% there would be an assertion about nothing.
int extras_progresso_serie(int *vistosEp, int *exibidos) {
  int pronto, v, e, base;
  char idAtual[sizeof idPedido];
  pthread_mutex_lock(&trava);
  pronto = progressoPronto; v = epsVistos; e = epsExibidos;
  base = epsBase; snprintf(idAtual, sizeof idAtual, "%s", idPedido);
  pthread_mutex_unlock(&trava);
  if (!pronto || e <= 0) return 0;
  if (idAtual[0] && vistoep_conhecido(idAtual))
    v = vistoep_ajustar_vistos(v, base, vistoep_contar(idAtual), e);
  if (v > e) v = e;      // o Trakt conta reprise; a porcentagem nao passa de 100
  if (vistosEp) *vistosEp = v;
  if (exibidos) *exibidos = e;
  return 1;
}

int extras_proximo_episodio(int *t, int *e) {
  pthread_mutex_lock(&trava);
  int ok = progressoPronto && proximoT >= 0 && proximoE > 0;
  unsigned rev = epsRev;
  char id[sizeof idPedido];
  snprintf(id, sizeof id, "%s", idPedido);
  if (ok) { *t = proximoT; *e = proximoE; }
  pthread_mutex_unlock(&trava);
  // Map changed after the fetch: the next one is the first unwatched ONE FROM THE MAP.
  if (ok && id[0] && rev != vistoep_revisao() && vistoep_conhecido(id)) {
    int pt, pe;
    if (!vistoep_primeiro_nao_visto(id, &pt, &pe)) return 0;
    *t = pt; *e = pe;
  }
  return ok;
}

#ifdef NV_SHOT_HOOKS
// Capturas: relacionados fixos (titulo, ano, imdb e poster por item).
void extras_shot_relacionados(const char *const *titulo, const char *const *ano,
                              const char *const *poster, int n) {
  extras_shot_relacionados_ids(titulo, ano, poster, NULL, n);
}

void extras_shot_relacionados_ids(const char *const *titulo, const char *const *ano,
                                  const char *const *poster, const char *const *imdb,
                                  int n) {
  int i;
  nRel = n < EX_REL_MAX ? n : EX_REL_MAX;
  for (i = 0; i < nRel; i++) {
    snprintf(rel[i].titulo, sizeof rel[i].titulo, "%s", titulo[i]);
    snprintf(rel[i].ano, sizeof rel[i].ano, "%s", ano[i]);
    if (imdb && imdb[i] && imdb[i][0])
      snprintf(rel[i].imdb, sizeof rel[i].imdb, "%s", imdb[i]);
    else
      snprintf(rel[i].imdb, sizeof rel[i].imdb, "tt%07d", 100 + i);
    snprintf(rel[i].poster, sizeof rel[i].poster, "%s", poster[i]);
  }
}
#endif

// --- SUMMARY FOR THE POSTER MENU ---------------------------------------------
//
// The info extension of the menu (ctxinfo.c) wants the ratings of a title THAT IS NOT OPEN. extras_pedir does not serve: it is the state of the title page, and the menu also opens ON TOP of it (Recommendations, filmography, saga): asking there would replace the ratings, comments and sheet of the page underneath.
//
// So there is a separate path, like the hero's trailer one: a thread, one request slot (the last one wins: whoever scrolls holding OK over several posters only needs the current one), and a small cache per IMDb, so that reopening the menu on the same title costs no trip. What is requested is the minimum:
//   1. Trakt /<type>/<id>?extended=full with the package's public key: Trakt rating, runtime, certification, synopsis (English) and status: ONE trip;
//   2. TMDB /find only when the title did not bring a synopsis (the TMDB one comes in the interface language): and the TMDB rating comes along;
//   3. MDBList for the same sources as the title page (Casa 2026-12-18: they feed the green thumb, polegar.h), one GET, as extras.c does.
// Each step publishes when it finishes; whoever draws shows what has already arrived.
#define EXR_CACHE 16
typedef struct { char id[24]; int serie; ExResumo r; } ExrVaga;
static ExrVaga exrCache[EXR_CACHE];
static int exrProx;
static char exrPedido[24];
static int exrSerie, exrSinopse, exrFio;
static unsigned long exrGer, exrFeita;
static NvPerfilSessao exrSessao;
static pthread_mutex_t exrTrava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t exrCv = PTHREAD_COND_INITIALIZER;

static void exrId(const char *imdb, char *dst, size_t cap) {
  const char *dp;
  size_t n;
  dst[0] = 0;
  if (!imdb || imdb[0] != 't' || imdb[1] != 't') return;
  dp = strchr(imdb, ':');
  n = dp ? (size_t)(dp - imdb) : strlen(imdb);
  if (n >= cap) n = cap - 1;
  memcpy(dst, imdb, n); dst[n] = 0;
}

// Id slot (under the lock). `criar` recycles the oldest one.
static ExrVaga *exrVaga(const char *id, int criar) {
  int i;
  for (i = 0; i < EXR_CACHE; i++)
    if (exrCache[i].id[0] && !strcmp(exrCache[i].id, id)) return &exrCache[i];
  if (!criar) return NULL;
  i = exrProx; exrProx = (exrProx + 1) % EXR_CACHE;
  memset(&exrCache[i], 0, sizeof exrCache[i]);
  snprintf(exrCache[i].id, sizeof exrCache[i].id, "%s", id);
  return &exrCache[i];
}

static void *lacoResumo(void *ignorado) {
  (void)ignorado;
  for (;;) {
    char id[24], url[400], chaveT[140], chaveTmdb[140];
    const char *cabPub[3];
    char *corpo;
    int serie, querSinopse, cortado = 0;
    NvPerfilSessao sessao;
    pthread_mutex_lock(&exrTrava);
    while (exrFeita == exrGer) pthread_cond_wait(&exrCv, &exrTrava);
    exrFeita = exrGer;
    snprintf(id, sizeof id, "%s", exrPedido);
    serie = exrSerie; querSinopse = exrSinopse;
    sessao = exrSessao;
    pthread_mutex_unlock(&exrTrava);
    if (!id[0] || !nv_perfil_sessao_atual(sessao)) continue;

    // 1. Trakt, uma viagem.
    if (trakt_cabecalhos_publicos(cabPub, chaveT, sizeof chaveT)) {
      snprintf(url, sizeof url, "https://api.trakt.tv/%s/%s?extended=full",
               serie ? "shows" : "movies", id);
      corpo = rede_baixar_com(url, 8, cabPub);
      if (corpo) {
        ExResumo t;
        memset(&t, 0, sizeof t);
        t.cru[EX_TRAKT] = para100(js_num(corpo, NULL, "rating", 0.0)) * 10;
        t.duracao = (int)js_num(corpo, NULL, "runtime", 0.0);
        js_texto_raiz(corpo, "certification", t.cert, sizeof t.cert);
        js_texto_raiz(corpo, "overview", t.sinopseEn, sizeof t.sinopseEn);
        js_texto_raiz(corpo, "status", t.status, sizeof t.status);
        numaLinha(t.sinopseEn);
        free(corpo);
        pthread_mutex_lock(&exrTrava);
        if (nv_perfil_sessao_atual(sessao)) { ExrVaga *v = exrVaga(id, 1);
          if (!v->r.cru[EX_TRAKT]) v->r.cru[EX_TRAKT] = t.cru[EX_TRAKT];
          v->r.duracao = t.duracao;
          snprintf(v->r.cert, sizeof v->r.cert, "%s", t.cert);
          snprintf(v->r.sinopseEn, sizeof v->r.sinopseEn, "%s", t.sinopseEn);
          snprintf(v->r.status, sizeof v->r.status, "%s", t.status); }
        pthread_mutex_unlock(&exrTrava);
      }
    }
    if (!nv_perfil_sessao_atual(sessao)) continue;

    // 2. TMDB, only for the synopsis in the interface language.
    snprintf(chaveTmdb, sizeof chaveTmdb, "%s", desc_chave_tmdb());
    if (querSinopse && chaveTmdb[0]) {
      snprintf(url, sizeof url,
               "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id&language=%s",
               id, chaveTmdb, desc_tmdb_idioma());
      corpo = rede_baixar(url, 6);
      if (corpo) {
        const char *v = js_array(corpo, NULL, serie ? "tv_results" : "movie_results");
        if (v) {
          char sin[sizeof ((ExResumo *)0)->sinopse] = "";
          double nota = js_num(v, js_fim(v), "vote_average", 0.0);
          js_texto(v, js_fim(v), "overview", sin, sizeof sin);
          numaLinha(sin);
          pthread_mutex_lock(&exrTrava);
          if (nv_perfil_sessao_atual(sessao)) { ExrVaga *g = exrVaga(id, 1);
            if (sin[0]) snprintf(g->r.sinopse, sizeof g->r.sinopse, "%s", sin);
            if (!g->r.cru[EX_TMDB] && nota > 0.0) g->r.cru[EX_TMDB] = emDecimos(nota * 10.0); }
          pthread_mutex_unlock(&exrTrava);
        }
        free(corpo);
      }
    }
    if (!nv_perfil_sessao_atual(sessao)) continue;

    // 3. MDBList, the same sources as the title page (Casa 2026-12-18, see the filter below).
    if (mdbChave[0] && ajustes_mdblist_ligado()) {
      int status = 0, comNota = 0;
      snprintf(url, sizeof url, "https://api.mdblist.com/imdb/%s/%s?apikey=%s",
               serie ? "show" : "movie", id, mdbChave);
      corpo = rede_baixar_st(url, 8, NULL, &status);
      if (corpo) {
        const char *p, *fim = corpo + strlen(corpo);
        p = js_array(corpo, fim, "ratings");
        if (p) {
          for (; p; p = js_prox(js_fim(p))) {
            char fonte[24];
            double v;
            int f, cru;
            fim = js_fim(p);
            if (!js_texto(p, fim, "source", fonte, sizeof fonte)) continue;
            f = fonteDe(fonte);
            // Casa (2026-12-18): the same sources as the title page (extras.c aplicarMdblist), not only the marks of the
            // title line: they feed the green thumb's average (polegar.h), which must be the same number on the home hero.
            if (f < 0 || (f >= EX_METAUSER && !ajustes_nota_titulo(f)) || !ajustes_mdblist_fonte(f)) continue;
            pthread_mutex_lock(&exrTrava);
            { ExrVaga *g = exrVaga(id, 0);
              if (exrGer != exrFeita || !nv_perfil_sessao_atual(sessao)) { cortado = 1; pthread_mutex_unlock(&exrTrava); break; }
              if (g && g->r.cru[f] > 0 && f == EX_TRAKT) { pthread_mutex_unlock(&exrTrava); continue; } }
            pthread_mutex_unlock(&exrTrava);
            if (cortado) break;
            v = js_num(p, fim, "score", -1.0);
            if (v < 0.0) v = js_num(p, fim, "value", -1.0);
            if (v < 0.0) v = js_num(p, fim, "rating", -1.0);
            if (v < 0.0) continue;
            cru = nf_cru(f, v);
            pthread_mutex_lock(&exrTrava);
            if (nv_perfil_sessao_atual(sessao)) { ExrVaga *g = exrVaga(id, 1); g->r.cru[f] = cru; }
            pthread_mutex_unlock(&exrTrava);
            if (f == EX_IMDB && nv_perfil_sessao_travar(sessao)) {
              imdbnota_publicar(id, cru);
              nv_perfil_sessao_destravar();
            }
            comNota++;
          }
        }
        if (!comNota && !cortado) {
          char amostra[128];
          amostraCorpo(corpo, amostra, sizeof amostra);
          printf("[extras] %s: mdblist http=%d sem nota corpo=%s\n",
                 id, status, amostra);
        }
        free(corpo);
      } else if (!cortado) {
        printf("[extras] %s: mdblist http=%d sem resposta\n", id, status);
      }
    }

    pthread_mutex_lock(&exrTrava);
    if (nv_perfil_sessao_atual(sessao)) {
      ExrVaga *g = exrVaga(id, 1); g->r.pronto = !cortado; g->r.carregando = 0;
    }
    pthread_mutex_unlock(&exrTrava);
  }
  return NULL;
}

void extras_resumo_pedir(const char *imdb, int serie, int semSinopse) {
  char id[24];
  exrId(imdb, id, sizeof id);
  if (!id[0]) return;
  pthread_mutex_lock(&exrTrava);
  { ExrVaga *v = exrVaga(id, 0);
    if (v && (v->r.pronto || v->r.carregando)) { pthread_mutex_unlock(&exrTrava); return; }
    v = exrVaga(id, 1);
    v->serie = serie;
    v->r.carregando = 1; }
  snprintf(exrPedido, sizeof exrPedido, "%s", id);
  exrSerie = serie; exrSinopse = semSinopse;
  exrSessao = nv_perfil_sessao_ler();
  exrGer++;
  if (!exrFio) {
    pthread_t t;
    if (pthread_create(&t, NULL, lacoResumo, NULL) == 0) { pthread_detach(t); exrFio = 1; }
    else { ExrVaga *v = exrVaga(id, 0); if (v) v->r.carregando = 0; }
  }
  // A previous request still without a reply stops being "loading": the thread serves only the last one, and the earlier one is requested again when the menu reopens.
  { int i;
    for (i = 0; i < EXR_CACHE; i++)
      if (exrCache[i].id[0] && strcmp(exrCache[i].id, id) && exrCache[i].r.carregando &&
          !exrCache[i].r.pronto)
        exrCache[i].r.carregando = 0; }
  pthread_cond_signal(&exrCv);
  pthread_mutex_unlock(&exrTrava);
}

int extras_resumo_obter(const char *imdb, ExResumo *saida) {
  char id[24];
  int ok = 0, k;
  exrId(imdb, id, sizeof id);
  if (!id[0] || !saida) return 0;
  pthread_mutex_lock(&exrTrava);
  { ExrVaga *v = exrVaga(id, 0);
    if (v) { *saida = v->r; ok = 1; } }
  pthread_mutex_unlock(&exrTrava);
  // What the person hid in Ajustes > MDBList disappears on READ, as in extras_nota.
  if (ok) for (k = 0; k < EX_NFONTES; k++) if (!ajustes_mdblist_fonte(k)) saida->cru[k] = 0;
  return ok;
}

void extras_resumo_definir(const char *imdb, const ExResumo *r) {
  char id[24];
  exrId(imdb, id, sizeof id);
  if (!id[0] || !r) return;
  pthread_mutex_lock(&exrTrava);
  { ExrVaga *v = exrVaga(id, 1); v->r = *r; }
  pthread_mutex_unlock(&exrTrava);
}

// Test seam: the state the /progress/watched fetch leaves behind. No network. INTENTIONAL in the release build: no code in src/ calls it (only tests/progresso_serie.c); it is unreachable on the TV.
void extras_teste_progresso(const char *id, int nVistos, int exibidos, int pt, int pe) {
  pthread_mutex_lock(&trava);
  snprintf(idPedido, sizeof idPedido, "%s", id);
  proximoT = pt; proximoE = pe; progressoPronto = 1;
  epsExibidos = exibidos; epsVistos = nVistos;
  epsBase = vistoep_contar(id); epsRev = vistoep_revisao();
  memset(vistos, 0, sizeof vistos);
  { int t, e; for (t = 1; t <= 3; t++) for (e = 1; e < 8 && t < 3; e++) vistos[t][e] = 1; }
  pthread_mutex_unlock(&trava);
}

void extras_abrir_sessao(void) {
  mdbChaveConta[0] = 0;   // Casa (2026-12-14): another profile, another account key
  snprintf(mdbChave, sizeof mdbChave, "%s", mdbChaveTv[0] ? mdbChaveTv : mdbChavePacote);   // Casa (2026-12-14): TV key first
  pthread_mutex_lock(&trava);
  idPedido[0] = idEmCurso[0] = 0;
  sessaoPedido = nv_perfil_sessao_ler();
  gerPedida++;
  gerFeita[0] = gerFeita[1] = gerPedida;
  fioVivo = 0;
  zerarPublicado();
  epShow[0] = 0;
  memset(&epNotas, 0, sizeof epNotas);
  if (epGrupo) rede_grupo_avancar(epGrupo);
  for (int i=0;i<nComentEp;i++) { free(comentEp[i].texto); memset(&comentEp[i],0,sizeof comentEp[i]); }
  epFioVivo=epMais=epPagina=epTmdb=0;
  nComentEp = epTempAtual = epNumAtual = epPedTemp = epPedNum = 0;
  pthread_mutex_unlock(&trava);
  pthread_mutex_lock(&heroTrailerTrava);
  heroTrailerGer++;
  heroTrailerPedido[0] = 0;
  nHeroTrailer = heroTrailerTentativas = 0;
  heroTrailerTentativaEm = 0;
  pthread_mutex_unlock(&heroTrailerTrava);
  pthread_mutex_lock(&exrTrava);
  memset(exrCache, 0, sizeof exrCache);
  exrProx = 0;
  exrPedido[0] = 0;
  exrSessao = nv_perfil_sessao_ler();
  exrGer++;
  exrFeita = exrGer;
  pthread_mutex_unlock(&exrTrava);
}
