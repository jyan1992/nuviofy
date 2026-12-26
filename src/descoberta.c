#include "arteurl.h"
#include "descoberta.h"
#include "dados.h"
#include "idioma.h"
#include "ajustes.h"
#include "extras.h"
#include "catordem.h"
#include "cotacat.h"
#include "fileiras.h"
#include "homeestado.h"
#include "sessao.h"
#include "colecoes.h"
#include "marco.h"
#include "metaprov.h"
#include "armids.h"
#include <SDL2/SDL.h>
#include "catalogo.h"
#include "addons.h"
#include "rede.h"
#include "nuvem.h"
#include "cwordem.h"
#include "js.h"
#include "metaep.h"
#include "recomenda.h"
#include "trakt.h"
#include "simkl.h"
#include "floppy.h"
#include "progresso.h"
#include "contalib.h"
#include "vistoep.h"
#include "proximo.h"
#include "perfis.h"
#include "reacao.h"
#include "perfisessao.h"
#include "artereserva.h"
#include "artefontes.h"
#include "idbase.h"
#include "cwfrente.h"
#include "servidores.h"
#include "descdebounce.h"
#include "nlanc.h"
#include "linguatesto.h"
#include <math.h>
#include <stdint.h>   /* uintptr_t: the generation travels in the thread argument */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>

// Optional imports belong to consumers: public declarations keep producers strong.
extern int contapend_reenviar(void) NV_PERFIL_OPCIONAL;
// Isolated legacy fixtures may omit this boundary: missing means DEFER,
// never a fabricated empty/complete account list. Complete apps link addons.c.
extern int addons_copiar_identidades(AddonIdentidade *, int, unsigned, int) NV_PERFIL_OPCIONAL;
extern int addons_travar_lista(unsigned, int) NV_PERFIL_OPCIONAL;
extern void addons_destravar_lista(void) NV_PERFIL_OPCIONAL;
extern int fil_podar_catalogos_de(const char *const *, const char *const *, int, int, unsigned) NV_PERFIL_OPCIONAL;
extern int trakt_enfeitar_lote_sessao(CatItem *, int, uint64_t) NV_PERFIL_OPCIONAL;
extern int recomenda_social_mesclar_sessao(CatItem *, int, int, uint64_t) NV_PERFIL_OPCIONAL;

// Detached jobs retain the session of their request, including A -> B -> A.
static pthread_key_t descSessaoChave;
static pthread_once_t descSessaoUma = PTHREAD_ONCE_INIT;
static void descSessaoCriar(void) { pthread_key_create(&descSessaoChave, free); }
static int descSessaoVincular(NvPerfilSessao sessao) {
  NvPerfilSessao *p;
  pthread_once(&descSessaoUma, descSessaoCriar);
  p = pthread_getspecific(descSessaoChave);
  if (!p) { p = malloc(sizeof *p); if (!p) return 0; pthread_setspecific(descSessaoChave, p); }
  *p = sessao;
  return nv_perfil_sessao_atual(sessao);
}
static NvPerfilSessao descSessao(void) {
  NvPerfilSessao *p;
  pthread_once(&descSessaoUma, descSessaoCriar);
  p = pthread_getspecific(descSessaoChave);
  return p ? *p : nv_perfil_sessao_ler();
}
static int descSessaoAtual(void) { return nv_perfil_sessao_atual(descSessao()); }
static int descEnfeitar(CatItem *itens, int n) {
  if (!descSessaoAtual()) return 0;
  return trakt_enfeitar_lote_sessao ? trakt_enfeitar_lote_sessao(itens, n, descSessao())
                                  : trakt_enfeitar_lote(itens, n);
}
#define DESC_PUBLICAR(expr) do { \
  if (nv_perfil_sessao_travar(descSessao())) { \
    expr; nv_perfil_sessao_destravar(); \
  } \
} while (0)

// Apply delayed catalog and CW bookkeeping only to the request's session.
static void descCatAtualizar(void (*f)(int, const CatItem *), int i, const CatItem *c) {
  DESC_PUBLICAR(f(i, c));
}
static void descCatEpisodios(int i, const CatEp *eps, int n) {
  DESC_PUBLICAR(cat_definir_episodios(i, eps, n));
}
static int descCatAcrescentar(const CatItem *c) {
  int r = -1;
  DESC_PUBLICAR(r = cat_acrescentar(c));
  return r;
}
static int descCatMesclar(const CatItem *c, int n) {
  int r = 0;
  DESC_PUBLICAR(r = cat_mesclar_listas(c, n));
  return r;
}
static int descCatSinopse(int i, const char *id, const char *sin, const char *tit) {
  int r = 0;
  DESC_PUBLICAR(r = cat_completar_sinopse(i, id, sin, tit));
  return r;
}
static int descCatBasico(int i, const CatItem *c) {
  int r = 0;
  DESC_PUBLICAR(r = cat_completar_basico(i, c));
  return r;
}
static int descCatLocalizado(int i, const char *id, const char *tit,
                            const char *sin, const char *logo, const char *fundo) {
  int r = 0;
  DESC_PUBLICAR(r = cat_aplicar_localizado(i, id, tit, sin, logo, fundo));
  return r;
}
static void descCwoDefinir(void (*f)(const char *const *, int), const char *const *ids, int n) {
  DESC_PUBLICAR(f(ids, n));
}
static void descCwoEstreia(const char *id, long long ms) {
  DESC_PUBLICAR(cwo_marcar_estreia(id, ms));
}

#define TMDB     "https://api.themoviedb.org/3"

// Casa (2026-12-14): a plot that is neither in the metadata language nor in English counts as MISSING (linguatesto.h), so
// the usual gap fillers run. Called wherever a plot written by an add-on or read from an old file comes in.
static int descSinopseLingua(char *sin) {
  if (!sin || !sin[0] || !lt_estrangeiro(sin, desc_tmdb_idioma())) return 0;
  sin[0] = 0;
  return 1;
}
// The plot of a TMDB title in English: the last resort before showing nothing.
static int descSinopseInglesa(long idTmdb, int serie, char *sin, size_t ns) {
  const char *chave = desc_chave_tmdb();
  char url[320], *c;
  if (!sin || !ns) return 0;
  sin[0] = 0;
  if (idTmdb <= 0 || !chave || !chave[0] || !ajustes_tmdb_basico()) return 0;
  snprintf(url, sizeof url, "%s/%s/%ld?api_key=%s&language=en-US", TMDB, serie ? "tv" : "movie", idTmdb, chave);
  c = rede_baixar(url, 8);
  if (!c) return 0;
  js_texto_raiz(c, "overview", sin, ns);
  free(c);
  return sin[0] != 0;
}

// "2026-07-29" -> "29 de julho de 2026". Web format, which uses
// `toLocaleDateString(undefined, {month:"long", day:"numeric", year:"numeric"})`
// (metaDetailsScreen.js:1387); the numeric format that was here before was an
// invention of the port. An input that does not match the ISO pattern comes out
// as it came in, not empty: better to show the raw date than to swallow the data.
void desc_data_extenso(const char *iso, char *dst, size_t tam) {
  static const char *MES[12] = {
    "janeiro", "fevereiro", "mar\xc3\xa7o", "abril", "maio", "junho",
    "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"
  };
  if (!iso || !dst || tam == 0) { if (dst && tam) dst[0] = 0; return; }
  if (strlen(iso) >= 10 && iso[4] == '-') {
    int mes = (iso[5] - '0') * 10 + (iso[6] - '0');
    int dia = (iso[8] - '0') * 10 + (iso[9] - '0');
    if (mes >= 1 && mes <= 12) {
      // Year first (Japanese, Chinese, Hungarian, Lithuanian): the translated pattern
      // has the arguments in Portuguese order and cannot handle these four.
      { const char ano[5] = { iso[0], iso[1], iso[2], iso[3], 0 };
        if (idioma_data_extenso_especial(ajustes_idioma(), dia, mes,
                                         idioma_mes_data(mes, MES[mes - 1]), ano, dst, tam))
          return; }
      snprintf(dst, tam, i18n("%d de %s de %c%c%c%c"),
               dia, idioma_mes_data(mes, MES[mes - 1]), iso[0], iso[1], iso[2], iso[3]);
      return;
    }
    snprintf(dst, tam, "%c%c%c%c", iso[0], iso[1], iso[2], iso[3]);
    return;
  }
  snprintf(dst, tam, "%s", iso);
}


// TMDB key, in art/tmdb.txt. SECRET of the owner (it came out of dist/nuvio.env.js
// of the web app), do not commit it. Without it the cast stays names only.
static char tmdbChave[64];
static char tmdbChavePacote[64];
// Casa (2026-12-13): the key typed on this TV (Settings, tmdb-chave.txt) beats the one of the
// account, which beats the one of the package. The public APK carries none.
static char tmdbChaveConta[64];
static char tmdbChaveTv[64];
static void tmdbChaveEscolher(void) {
  snprintf(tmdbChave, sizeof tmdbChave, "%s",
           tmdbChaveTv[0] ? tmdbChaveTv : tmdbChaveConta[0] ? tmdbChaveConta : tmdbChavePacote);
}
void desc_tmdb_tv(const char *chave) {
  snprintf(tmdbChaveTv, sizeof tmdbChaveTv, "%s", chave ? chave : "");
  tmdbChaveEscolher();
}
static char dirArteDesc[512];

void desc_tmdb_definir(const char *chave) {
  if (!chave || !*chave) return;
  // Every call here goes to API v3 (?api_key=). The account may carry a v4 token
  // (JWT "eyJ...", ~200 characters): put in api_key it gets 401 on everything
  // (MEASURED on the TV), and it does not even fit the field. The package key stays.
  if (strlen(chave) != 32 || !strncmp(chave, "eyJ", 3)) { printf("[desc] tmdb: chave da conta nao e v3, ignorada\n"); return; }
  snprintf(tmdbChaveConta, sizeof tmdbChaveConta, "%s", chave);
  tmdbChaveEscolher();
  printf("[desc] tmdb: chave da conta\n");
  fflush(stdout);
}

static void cwEstreiasLer(void);
void desc_tmdb(const char *dirArte) {
  char caminho[600];
  FILE *f;
  cwEstreiasLer();   // Casa (2026-12-14)
  snprintf(dirArteDesc, sizeof dirArteDesc, "%s", dirArte ? dirArte : ".");
  // PACKAGE KEY, as the web does (TMDB_API_KEY from local.properties becomes
  // config.js at build). Without it, whoever did not save their own key in the
  // account was left without cast, sheet, collection and notes, and almost nobody
  // saves one. The account's key, when it exists, still wins (desc_tmdb_definir
  // arrives later).
#ifdef NV_TMDB_API_KEY
  if (sizeof(NV_TMDB_API_KEY) > 1) { snprintf(tmdbChavePacote, sizeof tmdbChavePacote, "%s", NV_TMDB_API_KEY); printf("[desc] tmdb: chave do pacote\n"); }
#endif
  snprintf(caminho, sizeof caminho, "%s/tmdb.txt", dirArte ? dirArte : ".");
  f = fopen(caminho, "r");
  if (!f) { tmdbChaveEscolher(); return; }
  if (fgets(tmdbChavePacote, sizeof tmdbChavePacote, f)) {
    char *fim = tmdbChavePacote + strlen(tmdbChavePacote);
    while (fim > tmdbChavePacote && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
  }
  fclose(f);
  tmdbChaveEscolher();
  printf("[desc] tmdb %s\n", tmdbChave[0] ? "ok" : "ausente");
}

// SINGLE GATE to TMDB. Every request to api.themoviedb.org goes through here, so
// the account's "tmdb_enabled" (Settings -> Integrations) cuts EVERYTHING at once:
// cast with photos, sheet, trailers, collection, the collection sources of
// vertudo, without each consumer having to ask again. "" makes every key `if`
// fall through.
const char *desc_chave_tmdb(void) {
  return ajustes_tmdb_ligado() ? tmdbChave : "";
}
// THE ARTWORK FALLBACK IS NOT AN INTEGRATION (#67, 20/09/2026): the "TMDB" setting
// turns on cast, sheet, notes, which is enrichment. The fallback only fetches the
// SAME image that metahub did not deliver, and whoever comes from the web app has
// this setting off by default (there it is opt-in): with the fallback behind the
// setting, the relator's library kept having no poster after 1.3.2. Raw key,
// without going through the setting.
const char *desc_chave_tmdb_reserva(void) { return tmdbChave; }

// strstr that does NOT go past `fim`. The BR region object ends before the other
// regions in the TMDB response; searching rent/buy in the whole body would pick up
// another region's provider when BR had none.
// Genre name in Portuguese. Cinemeta ALWAYS returns genres in English, and they
// showed raw in a Portuguese interface: "Filme · Action · Adventure" next to a
// translated "Programa de TV". It is not a matter of taste: it is an i18n bug
// visible on every row and in every detail.
//
// Table, not a lookup: the Stremio genre set is closed and small, and a network
// round trip per title just to translate two words would be absurd. A genre
// outside the table comes out as it came in: better English than a hole.
const char *desc_genero_pt(const char *g) {
  // Interface in English: the Cinemeta genre is ALREADY English, and translating it
  // to Portuguese just so there is no way back would be the bug in reverse.
  if (ajustes_idioma_ingles()) return g;
  static const struct { const char *en, *pt; } T[] = {
    { "Action",      "Ação" },          { "Adventure",   "Aventura" },
    { "Animation",   "Animação" },      { "Biography",   "Biografia" },
    { "Comedy",      "Comédia" },       { "Crime",       "Crime" },
    { "Documentary", "Documentário" },  { "Drama",       "Drama" },
    { "Family",      "Família" },       { "Fantasy",     "Fantasia" },
    { "Film-Noir",   "Noir" },          { "Game-Show",   "Game show" },
    { "History",     "História" },      { "Horror",      "Terror" },
    { "Music",       "Música" },        { "Musical",     "Musical" },
    { "Mystery",     "Mistério" },      { "News",        "Notícias" },
    { "Reality-TV",  "Reality" },       { "Romance",     "Romance" },
    { "Sci-Fi",      "Ficção científica" },
    { "Science Fiction", "Ficção científica" },
    { "Short",       "Curta" },         { "Sport",       "Esporte" },
    { "Talk-Show",   "Talk show" },     { "Thriller",    "Suspense" },
    { "War",         "Guerra" },        { "Western",     "Faroeste" },
    { "Kids",        "Infantil" },      { "Soap",        "Novela" },
    { "Adult",       "Adulto" },
    // Casa (2026-12-14): the TMDB and Trakt spellings of the same genres.
    { "TV Movie",    "Filme para TV" },  { "tv-movie",    "Filme para TV" },
    { "Talk",        "Talk show" },      { "Reality",     "Reality" },
    { "science-fiction", "Ficção científica" }, { "Children", "Infantil" },
  };
  size_t i;
  if (!g || !*g) return "";
  for (i = 0; i < sizeof T / sizeof *T; i++)
    // Romanian, Ukrainian and Russian go through Portuguese, which is the table key.
    // The translation is done HERE and not in the drawing because the genre enters
    // assembled texts ("Filme  ·  Drama"), which would never match a key.
    if (!strcasecmp(g, T[i].en))
      return ajustes_idioma() > IDIOMA_EN ? i18n(T[i].pt) : T[i].pt;
  // Casa (2026-12-13): TMDB names some series genres in pairs ("Action & Adventure",
  // "Sci-Fi & Fantasy", "War & Politics"), which stayed in English in every language.
  // The whole pair is a table key, so each language uses its own word for "and".
  // "Sci-Fi" alone reads better than the long name when two genres share a line.
  if (!strcasecmp(g, "Action & Adventure")) return i18n("Ação e aventura");
  if (!strcasecmp(g, "Sci-Fi & Fantasy")) return i18n("Sci-fi e fantasia");
  if (!strcasecmp(g, "War & Politics")) return i18n("Guerra e política");
  return g;
}

// --- RAW TMDB/TRAKT/CINEMETA VALUES THAT GO TO THE SCREEN ------------------
//
// Status ("Ended"), country ("United States of America") and duration ("2h 22min")
// arrive in English from ALL sources, whatever the `language=` of the request:
// TMDB localizes title and synopsis, never these enums. Like the genre above, the
// translation lives here and not in the drawing, because the value enters assembled
// text (a table row, the hero badge) that would never match a key. A value outside
// the table comes out as it came in: better English than a hole.

// Work status -> Portuguese label (the table key), or NULL when the value is
// unknown. Accepts the TMDB spellings ("Returning Series"), Trakt's ("returning
// series", "continuing") and the movie ones ("Post Production"). `serie` chooses
// the gender of the word: "Cancelada" / "Cancelado". The key is in sentence case;
// the hero badge puts it in UPPERCASE after translating.
const char *desc_status_chave(const char *raw, int serie) {
  static const struct { const char *en, *pt; } T[] = {
    { "Released", "Lançado" },           { "Post Production", "Em pós-produção" },
    { "In Production", "Em produção" },  { "Planned", "Planejado" },
    { "Rumored", "Rumor" },              { "Returning Series", "Em exibição" },
    { "Continuing", "Em exibição" },     { "Ended", "Finalizada" },
    { "Pilot", "Piloto" },               { "Renewed", "Renovada" },
    { "Upcoming", "Em breve" },
  };
  size_t i;
  if (!raw || !*raw) return NULL;
  if (!strcasecmp(raw, "Canceled") || !strcasecmp(raw, "Cancelled"))
    return serie ? "Cancelada" : "Cancelado";
  for (i = 0; i < sizeof T / sizeof *T; i++)
    if (!strcasecmp(raw, T[i].en)) return T[i].pt;
  return NULL;
}

// A country name in English -> key in Portuguese, or NULL.
static const char *paisChave(const char *en) {
  static const struct { const char *en, *pt; } T[] = {
    { "United States of America", "Estados Unidos" }, { "United States", "Estados Unidos" },
    { "USA", "Estados Unidos" },   { "US", "Estados Unidos" },
    { "United Kingdom", "Reino Unido" }, { "UK", "Reino Unido" },
    { "Canada", "Canadá" },        { "France", "França" },
    { "Germany", "Alemanha" },     { "Italy", "Itália" },
    { "Spain", "Espanha" },        { "Japan", "Japão" },
    { "South Korea", "Coreia do Sul" }, { "Korea, South", "Coreia do Sul" },
    { "Republic of Korea", "Coreia do Sul" }, { "North Korea", "Coreia do Norte" },
    { "China", "China" },          { "Hong Kong", "Hong Kong" },
    { "Taiwan", "Taiwan" },        { "India", "Índia" },
    { "Brazil", "Brasil" },        { "Mexico", "México" },
    { "Argentina", "Argentina" },  { "Australia", "Austrália" },
    { "New Zealand", "Nova Zelândia" },
    { "Russia", "Rússia" },        { "Russian Federation", "Rússia" },
    { "Ukraine", "Ucrânia" },      { "Poland", "Polônia" },
    { "Sweden", "Suécia" },        { "Norway", "Noruega" },
    { "Denmark", "Dinamarca" },    { "Finland", "Finlândia" },
    { "Netherlands", "Países Baixos" }, { "Belgium", "Bélgica" },
    { "Switzerland", "Suíça" },    { "Austria", "Áustria" },
    { "Ireland", "Irlanda" },      { "Portugal", "Portugal" },
    { "Turkey", "Turquia" },       { "Greece", "Grécia" },
    { "Israel", "Israel" },        { "Egypt", "Egito" },
    { "South Africa", "África do Sul" }, { "Thailand", "Tailândia" },
    { "Indonesia", "Indonésia" },  { "Philippines", "Filipinas" },
    { "Colombia", "Colômbia" },    { "Chile", "Chile" },
    { "Peru", "Peru" },            { "Czech Republic", "República Tcheca" },
    { "Czechia", "República Tcheca" }, { "Hungary", "Hungria" },
    { "Romania", "Romênia" },      { "Bulgaria", "Bulgária" },
    { "Iceland", "Islândia" },     { "Luxembourg", "Luxemburgo" },
    { "Iran", "Irã" },             { "Saudi Arabia", "Arábia Saudita" },
    { "United Arab Emirates", "Emirados Árabes Unidos" },
    { "Nigeria", "Nigéria" },      { "Morocco", "Marrocos" },
    { "Croatia", "Croácia" },      { "Serbia", "Sérvia" },
    { "Cuba", "Cuba" },            { "Venezuela", "Venezuela" },
    { "Uruguay", "Uruguai" },      { "Vietnam", "Vietnã" },
    { "Malaysia", "Malásia" },     { "Singapore", "Singapura" },
    { "Pakistan", "Paquistão" },   { "Lebanon", "Líbano" },
    { "Slovakia", "Eslováquia" },  { "Slovenia", "Eslovênia" },
    { "Estonia", "Estônia" },      { "Latvia", "Letônia" },
    { "Lithuania", "Lituânia" },   { "Belarus", "Bielorrússia" },
    { "Kazakhstan", "Cazaquistão" }, { "Soviet Union", "União Soviética" },
    { "West Germany", "Alemanha Ocidental" }, { "East Germany", "Alemanha Oriental" },
    { "Czechoslovakia", "Tchecoslováquia" }, { "Yugoslavia", "Iugoslávia" },
  };
  size_t i;
  for (i = 0; i < sizeof T / sizeof *T; i++)
    if (!strcasecmp(en, T[i].en)) return T[i].pt;
  return NULL;
}

// "United States of America, Canada" -> "Estados Unidos, Canadá" in the interface
// language. Splits on comma, translates each name and joins them with ", ".
void desc_pais_txt(const char *lista, char *dst, size_t tam) {
  size_t o = 0;
  const char *p = lista;
  if (!dst || !tam) return;
  dst[0] = 0;
  while (p && *p) {
    char nome[80];
    const char *fim = strchr(p, ','), *t;
    size_t n = fim ? (size_t)(fim - p) : strlen(p);
    while (n && (*p == ' ')) { p++; n--; }
    while (n && p[n - 1] == ' ') n--;
    if (n && n < sizeof nome) {
      memcpy(nome, p, n); nome[n] = 0;
      t = paisChave(nome);
      t = t ? i18n(t) : nome;
      o += (size_t)snprintf(dst + o, tam - o, "%s%s", o ? ", " : "", t);
      if (o >= tam) { dst[tam - 1] = 0; return; }
    }
    p = fim ? fim + 1 : NULL;
  }
}

// Minutes -> "2h 22min" in the interface language (the three forms are keys).
void desc_duracao_min(int min, char *dst, size_t tam) {
  if (!dst || !tam) return;
  if (min <= 0) { dst[0] = 0; return; }
  if (min < 60)      snprintf(dst, tam, i18n("%dmin"), min);
  else if (min % 60) snprintf(dst, tam, i18n("%dh %dmin"), min / 60, min % 60);
  else               snprintf(dst, tam, i18n("%dh"), min / 60);
}

// Duration as TEXT ("142 min", "2h 22min", "1 h 54 min", "142") -> the same form
// as above. Cinemeta writes "min" in English, and in Russian/Ukrainian the
// abbreviation is different. Text that is not just number plus unit comes out as
// it came in.
void desc_duracao_txt(const char *cru, char *dst, size_t tam) {
  int total = 0, achou = 0;
  const char *p = cru;
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!cru || !*cru) return;
  while (*p) {
    int v = 0;
    if (*p == ' ') { p++; continue; }
    if (*p < '0' || *p > '9') { snprintf(dst, tam, "%s", cru); return; }
    while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); p++; }
    while (*p == ' ') p++;
    if (*p == 'h' || *p == 'H') { total += v * 60; while (*p && *p != ' ' && !(*p >= '0' && *p <= '9')) p++; }
    else if (*p == 'm' || *p == 'M') { total += v; while (*p && *p != ' ' && !(*p >= '0' && *p <= '9')) p++; }
    else if (*p == 0) total += v;
    else { snprintf(dst, tam, "%s", cru); return; }
    achou = 1;
  }
  if (!achou) { snprintf(dst, tam, "%s", cru); return; }
  desc_duracao_min(total, dst, tam);
}

static const char *ate(const char *ini, const char *fim, const char *agulha) {
  size_t n = strlen(agulha);
  for (; ini && ini + n <= fim; ini++)
    if (*ini == agulha[0] && memcmp(ini, agulha, n) == 0) return ini;
  return NULL;
}

// The texture decoder only works with raster (png/jpg/webp/gif); an .svg path
// downloads and dies with "response is not an image". A suffix is enough: TMDB
// and the addons send the clean file name, without a query.
static int ehSvg(const char *s) {
  size_t n = s ? strlen(s) : 0;
  return n > 4 && !strcmp(s + n - 4, ".svg");
}

// WHOLE ART URL OR NONE (#361). js_texto cuts silently at the destination size,
// and a PREFIX of a URL is not a URL: the provider poster with a note (pictorium,
// ~600 characters with the query) became a 404 nobody saw. It reads into a buffer
// larger than any art field and only copies if it fits; if it does not fit, the
// field is left empty (whoever draws falls to the next art: metahub, poster, name)
// and the log says which field and how many bytes.
//   1 = copied, 0 = absent, -1 = does not fit (empty, with a line in the log).
// `soRaiz`: only the root key of the object (js_texto_raiz_em); 0 tries the root
// and then the first one at any level, the order of deMeta (#200).
#define DESC_URL_LIDA (NV_ARTE_URL_MAX + 1)
static int urlArteInteira(const char *ini, const char *fim, const char *chave,
                          int soRaiz, char *dst, size_t tam, const char *dono) {
  char v[DESC_URL_LIDA];
  size_t n;
  dst[0] = 0;
  if (!js_texto_raiz_em(ini, fim, chave, v, sizeof v) &&
      (soRaiz || !js_texto(ini, fim, chave, v, sizeof v))) return 0;
  n = strlen(v);
  if (n >= tam) {
    printf("[descoberta] %s de \"%s\" tem %s%zu bytes e o campo guarda %zu: "
           "descartada inteira, nao cortada (#361)\n", chave, dono && dono[0] ? dono : "?",
           n + 1 >= sizeof v ? ">=" : "", n, tam - 1);
    fflush(stdout);
    return -1;
  }
  memcpy(dst, v, n + 1);
  return 1;
}

// First provider of the `chave` array within [ini,fim): name and logo in the TMDB
// w92 format. flatrate/rent/buy are provider arrays; the first one is the main one
// in practice (TMDB sorts by local relevance).
static int provedorEntre(const char *ini, const char *fim, const char *chave,
                         char *nome, size_t nNome, char *logo, size_t nLogo) {
  const char *k = ate(ini, fim, chave);
  const char *item = k ? strchr(k, '{') : NULL;
  if (!item || item >= fim) return 0;
  const char *fi = js_fim(item);
  if (fi > fim) fi = fim;
  char caminho[128] = "";
  if (!js_texto(item, fi, "provider_name", nome, nNome)) return 0;
  if (js_texto(item, fi, "logo_path", caminho, sizeof caminho) &&
      caminho[0] == '/' && !ehSvg(caminho))
    snprintf(logo, nLogo, "https://image.tmdb.org/t/p/w92%s", caminho);
  return 1;
}

// Fills the cast photo and character. Cinemeta gives only the NAME; the character
// and the portrait come from TMDB, which needs two trips: find its id from the IMDb
// id and only then request the credits.
// `manter`: bits of DESC_MANTER_* for the texts that already came from the metadata
// addon (#176), which TMDB must not replace.
int desc_tmdb_pos_creditos(const char *json) {
  // /movie with append_to_response brings "keywords": {"keywords": [...]}. The
  // standalone /tv/<id>/keywords brings {"id":..,"results":[...]}. "results" only
  // counts without the "keywords" key: in a /movie body it also exists in
  // recommendations/release_dates, and the "id" entries there belong to OTHER movies.
  const char *anexo = json ? strstr(json, "\"keywords\"") : NULL;
  const char *objeto = NULL;
  const char *lista = NULL;
  if (!json) return 0;
  if (anexo) {   // only the value of the key itself: "keywords":null does not skip to another section
    objeto = anexo + 10;
    while (*objeto == ' ' || *objeto == '\t' || *objeto == '\n' || *objeto == '\r') objeto++;
    if (*objeto != ':') return 0;
    objeto++;
    while (*objeto == ' ' || *objeto == '\t' || *objeto == '\n' || *objeto == '\r') objeto++;
    if (*objeto != '{') return 0;
  }
  if (anexo) {   // filme: keywords.keywords[]; serie com append: keywords.results[]
    if (objeto) lista = js_array(objeto, NULL, "keywords");
    if (!lista && objeto) lista = js_array(objeto, NULL, "results");
  } else lista = js_array(json, NULL, "results");
  if (!lista) return 0;
  for (const char *p = lista; p && *p == '{'; p = js_prox(js_fim(p))) {
    long id = (long)js_num(p, js_fim(p), "id", 0);
    if (id == 179430 || id == 179431) return 1;
  }
  return 0;
}

#define DESC_MANTER_TITULO  1
#define DESC_MANTER_SINOPSE 2
#define DESC_MANTER_ELENCO 4
static int tmdbElenco(const char *json, CatItem *d, int soVazios);
static void fotosDoElenco(CatItem *d, const char *imdbSerie, int serie, int manter) {
  char url[400], *corpo;
  const char *chave;
  long idTmdb = 0;
  char logoAntes[512];
  logoAntes[0] = 0;
  if (d->logo[0]) snprintf(logoAntes, sizeof logoAntes, "%s", d->logo);
  // WITHOUT `if (!d->nElenco) return;`: this function also translates the title and
  // synopsis (further below), and a Cinemeta /meta without cast (common in anime, in
  // new titles and in thin items) would leave here before asking TMDB, leaving the
  // synopsis in English in an app in another language.
  chave = desc_chave_tmdb();            // "" com a integracao desligada
  if (!chave[0]) {
    printf("[desc] elenco %s: sem chave do TMDB (integracao %s)\n", imdbSerie,
           ajustes_tmdb_ligado() ? "ligada, chave vazia" : "desligada");
    fflush(stdout);
    return;
  }
  snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id",
           TMDB, imdbSerie, chave);
  corpo = rede_baixar(url, 20);
  // Each changed output says why: cast without photo and without click (Samsung,
  // Ted Lasso, 05/10/2026) reached the log with no line pointing to the cause.
  if (!corpo) { printf("[desc] elenco %s: /find do TMDB nao respondeu\n", imdbSerie); fflush(stdout); return; }
  { const char *vet = serie ? "tv_results" : "movie_results";
    const char *p = js_array(corpo, NULL, vet);
    if (p) idTmdb = (long)js_num(p, js_fim(p), "id", 0); }
  free(corpo);
  if (!idTmdb) { printf("[desc] elenco %s: o TMDB nao conhece este id (%s)\n", imdbSerie, serie ? "tv" : "movie"); fflush(stdout); return; }
  d->tmdb = idTmdb;

  // TITLE AND SYNOPSIS IN THE INTERFACE LANGUAGE.
  //
  // The title the screen showed came from the addon's CATALOG: Cinemeta and the like
  // answer in English and have no language parameter. So the app in Portuguese, with
  // TMDB configured in Portuguese, showed "Motor City" and the synopsis in English,
  // and there was no setting that could change it because there was no path. This is
  // issue #8. Here it exists: the TMDB id has just been resolved above, so localizing
  // costs ONE extra request in a function that already makes three, and it runs once
  // per title OPENED, on its own thread, not per home card.
  //
  // js_texto_raiz and not js_texto: in a /tv response the "name" appears inside
  // created_by[], genres[], networks[] and seasons[], and those come BEFORE the root
  // "name" in the order TMDB emits. The raw read would bring a GENRE in place of the
  // series title. Same thing with "overview" and the seasons.
  //
  // EMPTY FIELD DOES NOT REPLACE: TMDB answers 200 with "" in the title and synopsis
  // when nobody translated that film, and swapping the English for empty would leave
  // the screen WITHOUT a title. A missing translation keeps showing the original,
  // which is the honest behavior.
  // "Title and synopsis" and `tmdb_use_basic_info`: when off, the text stays that of
  // the addon catalog, and the cast (below) follows `tmdb_use_credits`.
  // "Localized artwork" (`tmdb_use_artwork`) comes in the SAME request via
  // append_to_response=images: the title logo in the configured language replaces the
  // catalog's, which is almost always Cinemeta's English.
  if (ajustes_tmdb_basico() || ajustes_tmdb_arte()) {
    char incImg[96] = "";
    if (ajustes_tmdb_arte())
      // include_image_language aceita a lista; "%.2s" de "pt-BR" da "pt".
      snprintf(incImg, sizeof incImg,
               "&append_to_response=images%s&include_image_language=%.2s,null,en",
               serie ? "" : ",keywords", desc_tmdb_idioma());
    else if (!serie) snprintf(incImg, sizeof incImg, "&append_to_response=keywords");
    snprintf(url, sizeof url, "%s/%s/%ld?api_key=%s&language=%s%s",
             TMDB, serie ? "tv" : "movie", idTmdb, chave, desc_tmdb_idioma(),
             incImg);
    corpo = rede_baixar(url, 20);
    if (corpo) {
      if (!serie) d->posCreditos = desc_tmdb_pos_creditos(corpo);
      else {
        // /tv/{id}/keywords: the append_to_response of a series does not bring keywords.
        // One extra trip, only when the title is opened, and the signal stays on the item
        // (cat_atualizar_item_sem_abas below publishes the whole edit).
        char uK[400];
        char *cK;
        snprintf(uK, sizeof uK, "%s/tv/%ld/keywords?api_key=%s", TMDB, idTmdb, chave);
        cK = rede_baixar(uK, 20);
        if (cK) { d->posCreditos = desc_tmdb_pos_creditos(cK); free(cK); }
      }
      // Stores TMDB's own backdrop as a separate variant. The catalog still decides the
      // effective art by default; the hero choice may ask for this source without making
      // another query.
      { char fundo[160] = "";
        if (js_texto_raiz(corpo, "backdrop_path", fundo, sizeof fundo) &&
            fundo[0] == '/')
          snprintf(d->backdropTmdb, sizeof d->backdropTmdb,
                   "https://image.tmdb.org/t/p/w1280%s", fundo); }
      if (ajustes_tmdb_basico()) {
        char t[160], sin[900];
        if (!(manter & DESC_MANTER_TITULO) &&
            js_texto_raiz(corpo, serie ? "name" : "title", t, sizeof t) && t[0])
          snprintf(d->titulo, sizeof d->titulo, "%s", t);
        if (!(manter & DESC_MANTER_SINOPSE) &&
            js_texto_raiz(corpo, "overview", sin, sizeof sin) && sin[0])
          snprintf(d->sinopse, sizeof d->sinopse, "%s", sin);
        // Casa (2026-12-14): nobody wrote it in this language: English, never the original one.
        if (!d->sinopse[0] && strncmp(desc_tmdb_idioma(), "en", 2) &&
            descSinopseInglesa(idTmdb, serie, sin, sizeof sin))
          snprintf(d->sinopse, sizeof d->sinopse, "%s", sin);
      }
      if (ajustes_tmdb_arte()) {
        // images.logos[]: prefers the one in the configured language; failing that, the one
        // with no language (iso_639_1 null reads as "") or English. Empty does not replace,
        // same rule as the title: a logo that did not come does not erase the current one.
        // SVG DOES NOT REPLACE EITHER: TMDB has logos in .svg and the decoder only works
        // with raster. An svg file_path written into d->logo becomes "response is not an
        // image" in tex, and the title stays without art forever (the FAILED is remembered).
        // Seen in the TV log on 21/09 with /f91b8uWsSaeGRYCj8k73uIFj9pu.svg.
        // ORDER (af_tmdb_logo): the one in the language, then English, then the one with no
        // language, and no other language. The one in the language is the FIRST in the list
        // (the most voted); it used to be the last one, which changed with the response order.
        const char *im = strstr(corpo, "\"images\"");
        const char *imObj = im ? strchr(im, '{') : NULL;
        const char *imFim = imObj ? js_fim(imObj) : NULL;
        char base[3] = "", esc[160] = "", escIso[8] = "";
        snprintf(base, sizeof base, "%.2s", desc_tmdb_idioma());
        if (imObj && imFim) {
          size_t tam = (size_t)(imFim - imObj) + 1;
          char *imCopia = (char *)malloc(tam + 1);
          if (imCopia) {
            memcpy(imCopia, imObj, tam); imCopia[tam] = 0;
            af_tmdb_logo(imCopia, base, esc, sizeof esc, escIso, sizeof escIso);
            // TMDB's BACKGROUND too: the root backdrop_path may carry lettering in any language
            // (af_tmdb_fundo_padrao).
            if (d->backdropTmdb[0]) {
              const char *fp = strstr(d->backdropTmdb, "/t/p/w1280");
              char ok[160];
              if (fp && af_tmdb_fundo_padrao(imCopia, base, fp + 10, ok, sizeof ok))
                snprintf(d->backdropTmdb, sizeof d->backdropTmdb,
                         "https://image.tmdb.org/t/p/w1280%s", ok);
              else if (fp) d->backdropTmdb[0] = 0;
            }
            free(imCopia);
          }
        }
        // "ADDON LOGO" (Settings, off by default): the logo the addon sent in the catalog
        // stays; TMDB's only goes into whoever had none.
        int manterAddon = ajustes_logo_addon() && d->origem[0] && logoAntes[0] &&
                          !ehSvg(logoAntes) && strcmp(logoAntes, d->poster);
        { if (esc[0] && !manterAddon) {
            snprintf(d->logo, sizeof d->logo,
                     "https://image.tmdb.org/t/p/w500%s", esc);
            snprintf(d->logoIdioma, sizeof d->logoIdioma, "%s", escIso);
            // Casa (2026-12-13): a title that was never translated ("The Diplomat") is already what the logo
            // says. Without this the page repeated it under the buttons and moved them up, only from the second visit on.
            { char tl[160] = "", to[160] = "", lo[8] = "";
              if (js_texto_raiz(corpo, serie ? "name" : "title", tl, sizeof tl) && tl[0] &&
                  js_texto_raiz(corpo, serie ? "original_name" : "original_title", to, sizeof to) && !strcmp(tl, to) &&
                  js_texto_raiz(corpo, "original_language", lo, sizeof lo) && lo[0] && !strncmp(lo, escIso, 2))
                snprintf(d->logoIdioma, sizeof d->logoIdioma, "%s", base); }
            snprintf(d->logoIdiomaUrl, sizeof d->logoIdiomaUrl, "%s", d->logo);
          } }
        // CLEANS WHAT WAS ALREADY POISONED: a catalog cache item may have come in with an
        // .svg logo (from this function before the filter, or from an addon that sends svg
        // in `logo`, see deMeta). With no usable value, it is removed.
        if (ehSvg(d->logo)) d->logo[0] = 0;
        if (d->logo[0] && d->poster[0] && !strcmp(d->logo, d->poster) &&
            logoAntes[0] && strcmp(logoAntes, d->poster))
          snprintf(d->logo, sizeof d->logo, "%s", logoAntes);
        else if (!d->logo[0] && logoAntes[0] && !ehSvg(logoAntes))
          snprintf(d->logo, sizeof d->logo, "%s", logoAntes);
      }
      free(corpo);
    }
  }

  // Cast with photos and `tmdb_use_credits`. The `free` lives INSIDE the if because
  // the watch/providers part below does not depend on it.
  if (ajustes_tmdb_elenco()) {
    int semNomes = d->nElenco == 0;
    const char *endpoint = "credits";
    // language= here too: the CHARACTER name comes localized when TMDB has it (the same
    // request, just one more parameter).
    snprintf(url, sizeof url, "%s/%s/%ld/credits?api_key=%s&language=%s",
             TMDB, serie ? "tv" : "movie", idTmdb, chave, desc_tmdb_idioma());
    corpo = rede_baixar(url, 20);
    int casados = corpo ? tmdbElenco(corpo, d, (manter & DESC_MANTER_ELENCO) != 0) : 0;
    // Anthologies can have cast only in the credits aggregated across episodes.
    if (semNomes && serie && !d->nElenco) {
      free(corpo);
      endpoint = "aggregate_credits";
      snprintf(url, sizeof url, "%s/tv/%ld/aggregate_credits?api_key=%s&language=%s",
               TMDB, idTmdb, chave, desc_tmdb_idioma());
      corpo = rede_baixar(url, 20);
      if (corpo) casados = tmdbElenco(corpo, d, (manter & DESC_MANTER_ELENCO) != 0);
    }
    if (corpo) {
      int comFoto = 0, k;
      for (k = 0; k < d->nElenco; k++) comFoto += d->elenco[k].foto[0] != 0;
      if (semNomes)
        printf("[desc] elenco %s: %d nome(s) do TMDB (/%s), %d com foto\n", imdbSerie, d->nElenco, endpoint, comFoto);
      else
        printf("[desc] elenco %s: %d nome(s), %d casaram com o TMDB, %d com foto\n", imdbSerie, d->nElenco, casados, comFoto);
      free(corpo);
    } else printf("[desc] elenco %s: /%s do TMDB nao respondeu\n", imdbSerie, endpoint);
    fflush(stdout);
  } else {
    printf("[desc] elenco %s: sem fotos (\"Elenco do TMDB\" desligado nos ajustes)\n", imdbSerie);
    fflush(stdout);
  }

  // Where to watch. The provLogo/provNome fields existed in CatItem and were NEVER
  // filled in the dynamic path, so the streaming badge stayed empty on every title.
  // TMDB answers per region; BR is the owner's.
  snprintf(url, sizeof url, "%s/%s/%ld/watch/providers?api_key=%s",
           TMDB, serie ? "tv" : "movie", idTmdb, chave);
  corpo = rede_baixar(url, 20);
  if (corpo) {
    const char *br = strstr(corpo, "\"BR\"");
    if (br) {
      const char *brObj = strchr(br, '{');
      const char *brFim = brObj ? js_fim(brObj) : NULL;
      if (brObj && brFim && brFim > brObj) {
        // flatrate = included in the subscription; rent = rental; buy = purchase.
        // If the title is not on streaming here, the badge stays empty ON PURPOSE, instead
        // of announcing a rental as if it were catalog.
        provedorEntre(brObj, brFim, "\"flatrate\"",
                      d->provNome, sizeof d->provNome,
                      d->provLogo, sizeof d->provLogo);
        provedorEntre(brObj, brFim, "\"rent\"",
                      d->alugNome, sizeof d->alugNome,
                      d->alugLogo, sizeof d->alugLogo);
        provedorEntre(brObj, brFim, "\"buy\"",
                      d->compNome, sizeof d->compNome,
                      d->compLogo, sizeof d->compLogo);
      }
    }
    free(corpo);
  }
}

// Defined further on, together with the rest of the Stremio meta parse; declared
// here because the search, just below, builds CatItem from the same response.
static int deMeta(const char *ini, const char *fim, const char *tipo, CatItem *d);
// "Hide unreleased" (hideUnreleasedContent) on the Home rows and in the collection
// grid / See all; see nlanc.h. When off, it never hides anything.
static int descOcultaNaoLancado(const CatItem *it) {
  time_t t;
  struct tm tmv;
  if (!ajustes_ocultar_nao_lancados()) return 0;
  t = time(NULL);
  if (!gmtime_r(&t, &tmv)) return 0;
  return nlanc_meta_futuro(it->meta, tmv.tm_year + 1900);
}

// The network meta does not have the local playback position. Reusing only the
// canonical item's evidence makes the filter follow the badge too, without remote
// history; cat_visto still gives precedence to an explicit "unwatched". The copy by
// identity is under the publishers' lock, including on the network threads.
int desc_filme_visto(const CatItem *it) {
  CatItem conhecido;
  if (!it || strcmp(it->tipo, "movie")) return 0;
  return cat_visto(it) ||
         (it->imdb[0] && cat_copiar_por_id(it->imdb, it->tipo, &conhecido) &&
          cat_visto(&conhecido));
}

// --- DE QUAL ADDON VEIO O ITEM (CatItem.origem) ------------------------------
//
// Detail requests metadata from the instance that published the title.
// Store the transport hash, never credentials or a shared manifest ID.
// addonDaOrigem also accepts manifest IDs from existing disk caches.
static unsigned hashBaseAddon(const char *b) {
  unsigned h = 2166136261u;
  for (; b && *b; b++) h = (h ^ (unsigned char)*b) * 16777619u;
  return h;
}

// Cinemeta is also the "origin", but it is not an addon in the user's list (or it
// is, under another name): only the text "cinemeta" in the base identifies it.
static int baseEhCinemeta(const char *base) {
  return base && (strstr(base, "cinemeta") != NULL ||
                  strstr(base, "catalog.nuvio.tv") != NULL);
}

// #303-bis (Cinemeta still appeared in search): with "Search in Cinemeta" off,
// whatever belongs to the Cinemeta addon leaves the search EVERYWHERE, not just from
// the network targets: also from the local rows (busca.c, spotlight.c), which scan
// the Home rows. It matches on the base (Cinemeta is "cinemeta" in the URL), without
// touching the Nuvio catalog.
int desc_busca_base_oculta(const char *base) {
  char b[NV_ADDON_URL_MAX];
  size_t i;
  if (ajustes_busca_cinemeta() || !base || !base[0]) return 0;
  for (i = 0; base[i] && i + 1 < sizeof b; i++)
    b[i] = (char)((base[i] >= 'A' && base[i] <= 'Z') ? base[i] + 32 : base[i]);
  b[i] = 0;
  return strstr(b, "cinemeta") != NULL;
}

static void origemDaBase(const char *base, char *dst, size_t n) {
  int i, k;
  if (!n) return;
  dst[0] = 0;
  if (!base || !base[0]) return;
  if (baseEhCinemeta(base)) { snprintf(dst, n, "cinemeta"); return; }
  k = addons_n();
  for (i = 0; i < k; i++) {
    const char *b = addons_base(i);
    if (b && !strcmp(b, base)) {
      snprintf(dst, n, "#%08x", hashBaseAddon(base));
      return;
    }
  }
}

// The addon list entry that `origem` refers to, or -1 (Cinemeta, empty, or an addon
// that left the list).
static int addonDaOrigem(const char *origem) {
  int i, k;
  if (!origem || !origem[0] || !strcmp(origem, "cinemeta")) return -1;
  k = addons_n();
  for (i = 0; i < k; i++) {
    if (origem[0] == '#') {
      const char *b = addons_base(i);
      char h[16];
      snprintf(h, sizeof h, "#%08x", hashBaseAddon(b));
      if (b && b[0] && !strcmp(h, origem)) return i;
    } else {
      const char *id = addons_id_manifesto(i);
      if (id && id[0] && !strcmp(id, origem)) return i;
    }
  }
  return -1;
}

// --- TITLE SEARCH ------------------------------------------------------------
//
// The search screen only filtered what was already in memory (a strstr over the
// home rows), so searching for something outside the first ~12 lines of each catalog
// found nothing, and the owner saw it as "not searching everything". That was true:
// there was no network query at all.
//
// The Stremio protocol exposes search on the same catalog endpoint, with the filter
// in the path: <base>/catalog/<type>/<id>/search=<term>.json. Cinemeta, which is the
// official catalog and does not depend on the owner's addons, answers on both types,
// and that is why it is the source used here: a search that only worked with the
// installed addons would fail in different ways on each machine.
//
// Runs on ITS OWN THREAD because it blocks (two trips), and the search screen cannot
// freeze between one keystroke and the next.
static char     buscaTermo[96];     // termo JA CONSULTADO
static char     buscaPedido[96];    // termo que os fios devem consultar
static pthread_mutex_t buscaTrava = PTHREAD_MUTEX_INITIALIZER;

// Escapes the term so it fits in a URL path. Without this a space or an accent
// breaks the request, and "the invite" (two words, the normal case) would never
// reach the server.
static void urlEscapar(const char *s, char *dst, size_t tam) {
  static const char *HEX = "0123456789ABCDEF";
  size_t o = 0;
  for (; *s && o + 4 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      dst[o++] = (char)c;
    } else {
      dst[o++] = '%'; dst[o++] = HEX[c >> 4]; dst[o++] = HEX[c & 15];
    }
  }
  dst[o] = 0;
}

static int lerBusca(const char *tipo, const char *termo, CatItem *saida,
                    int max) {
  char *corpo;
  const char *p;
  int n = 0;
  corpo = metaprov_busca_com(tipo, termo, METAPROV_NUVIO_S, 20, metaprov_get_rede,
                             NULL, NULL);
  if (!corpo) return 0;
  p = js_array(corpo, NULL, "metas");
  while (p && n < max) {
    const char *f = js_fim(p);
    if (deMeta(p, f, tipo, &saida[n])) n++;
    p = js_prox(f);
  }
  free(corpo);
  return n;
}

// --- SEARCH TARGETS ---------------------------------------------------------
//
// A "target" is a catalog that accepts search. They are the 2 from Cinemeta (which
// always exist, independent of the owner's addons) plus whatever the manifests
// declare. On the owner's addons there are 8: Xperience (movie/series), AIOStreams
// TMDB and TVDB (movie/series each) and Akashi TV (movie/series).
//
// Before, only Cinemeta was queried, and that is what the owner saw as "not searching
// all catalogs", because it really was not.
#define BUSCA_ALVOS  16
#define BUSCA_POR_ALVO DESC_BUSCA_POR_ALVO
#define BUSCA_FIOS    3            // how many targets in flight at the same time

// DOES THE REQUEST TO AN ADDON FIT IN THE BUFFER? `w` is the return value of the
// snprintf that built it (addonurl.h). A cut request is not sent: the addon would
// answer ANOTHER URL as if it were the right one. The log carries the addon name and
// the size, never the URL, because the debrid key travels in it.
static int descPedidoCoube(const char *base, int w, size_t tam) {
  const char *nome = "";
  int i;
  if (w >= 0 && (size_t)w < tam) return 1;
  for (i = 0; base && i < addons_n(); i++)
    if (!strcmp(addons_base(i), base)) { nome = addons_nome(i); break; }
  return nv_addon_pedido_coube(nome, w, tam);
}

// Catalog type and id are path segments, including ids containing '/' or '?'.
// Keep extras separate and preserve the installed addon's query via nv_addon_url.
static void catalogoExtras(const char *base, const char *tipo, const char *id,
                           const char *extra, char *saida, size_t n);
static int catalogoUrl(char *url, size_t n, const char *base, const char *tipo,
                       const char *id, const char *extra) {
  char tipoUrl[24], idUrl[288], extras[1024];
  catalogoExtras(base, tipo, id, extra, extras, sizeof extras);
  if (!nv_addon_id(tipoUrl, sizeof tipoUrl, tipo) ||
      !nv_addon_id(idUrl, sizeof idUrl, id)) { if (n) url[0] = 0; return -1; }
  return nv_addon_url(url, n, base, "/catalog/%s/%s%s%s.json", tipoUrl, idUrl,
                      extras[0] ? "/" : "", extras);
}

typedef struct {
  // NV_ADDON_URL_MAX is not 300: at 300 the base of Xperience (367) and of Comet (870)
  // were cut, and the search asked the other URL, silently (#201).
  char base[NV_ADDON_URL_MAX];
  char tipo[8];
  char id[96];
  char titulo[96];
  char addon[64];
  int  nuvio;           // 1 = Nuvio catalog, with Cinemeta as fallback
} AlvoBusca;

static AlvoBusca alvos[BUSCA_ALVOS];
static int       nAlvos;

// Result PER TARGET, with the generation in which it was obtained. Keeping it per
// target (and not in a single list) is what allows one row per catalog, with the
// origin, and lets the screen show the first one to answer without waiting for the
// slowest.
static struct {
  CatItem itens[BUSCA_POR_ALVO];
  int     n;
  int     geracao;
} resAlvo[BUSCA_ALVOS];

static NvPerfilSessao buscaSessao;
static int  geracao;            // sobe a cada termo novo
static int  respGeracao = -1;   // geracao da ultima resposta aceita (desc_busca_chegou)
static int  proximoAlvo;        // fila de trabalho: proximo indice a consultar
static int  fiosVivos;

void desc_alvos_busca_zerar(void) {
  pthread_mutex_lock(&buscaTrava);
  // The Nuvio catalog is ALWAYS entered, and first (Cinemeta only answers for it, when
  // it fails): it is the source that does not depend on any addon, so search keeps
  // working on a clean install.
  nAlvos = 0;
  { int t; const char *tt[2] = { "movie", "series" };
    const char *rot[2] = { "Filmes", "Séries" };
    for (t = 0; t < 2; t++) {
      AlvoBusca *a = &alvos[nAlvos++];
      snprintf(a->base,  sizeof a->base,  "%s", METAPROV_NUVIO_HOST);
      snprintf(a->tipo,  sizeof a->tipo,  "%s", tt[t]);
      snprintf(a->id,    sizeof a->id,    "%s", "popular");
      snprintf(a->titulo,sizeof a->titulo,"%s", rot[t]);
      snprintf(a->addon, sizeof a->addon, "%s", "Nuvio");
      a->nuvio = 1;
    } }
  memset(resAlvo, 0, sizeof resAlvo);
  // FORGETS THE TERM ALREADY REQUESTED. Without this, after the addon list changes (a
  // new addon, the sync cycle) the results were erased here, but desc_buscar(the same
  // text) returned early for "same term" and did not query the new targets. The search
  // was left with only the people, who come from TMDB by another path (owner, 05/10:
  // "the spotlight is only finding people"). Raising the generation also discards what
  // the threads are still bringing from the old targets, whose indexes no longer apply.
  buscaPedido[0] = 0;
  buscaTermo[0] = 0;
  proximoAlvo = 0;
  geracao++;
  buscaSessao = nv_perfil_sessao_ler();
  pthread_mutex_unlock(&buscaTrava);
}

void desc_alvo_busca(const char *base, const char *tipo, const char *id,
                     const char *titulo, const char *addon) {
  pthread_mutex_lock(&buscaTrava);
  if (nAlvos < BUSCA_ALVOS) {
    AlvoBusca *a = &alvos[nAlvos++];
    snprintf(a->base,   sizeof a->base,   "%s", base ? base : "");
    snprintf(a->tipo,   sizeof a->tipo,   "%s", tipo ? tipo : "");
    snprintf(a->id,     sizeof a->id,     "%s", id ? id : "");
    snprintf(a->titulo, sizeof a->titulo, "%s", titulo ? titulo : "");
    snprintf(a->addon,  sizeof a->addon,  "%s", addon ? addon : "");
    a->nuvio = 0;
  } else {
    // Ceiling full: the target will NOT be queried. Before, this was silent, and whoever
    // had too many addons saw the search "not find" the local title with no clue why.
    // Only the addon name goes to the log (the URL carries a credential).
    printf("[desc] busca: teto de %d alvos; \"%s\" (%s) fora da busca\n",
           BUSCA_ALVOS, titulo ? titulo : "", addon ? addon : "");
  }
  pthread_mutex_unlock(&buscaTrava);
}

// Consulta UM alvo. Devolve quantos itens leu.
static int consultarAlvo(const AlvoBusca *a, const char *termo,
                         CatItem *saida, int max) {
  char url[NV_ADDON_PEDIDO_MAX], esc[300], extra[320];
  char *corpo;
  const char *p;
  int n = 0;
  // 6 s per target, like the web (SEARCH_CATALOG_TIMEOUT 6500). A slow addon does not
  // freeze the screen: its row only appears when it arrives, and the others are
  // already there. The Nuvio target has 5 s and, if it fails, Cinemeta gets 6 more.
  // #231: with "Search in Cinemeta" off, neither the Cinemeta add-on nor the Nuvio
  // catalog fallback (seg_cine < 0) answers.
  if (a->nuvio && ajustes_busca_nuvio() == 2) return 0;   // #311: Nuvio fora da busca
  if (!a->nuvio && !ajustes_busca_cinemeta() &&
      (baseEhCinemeta(a->base) || desc_busca_base_oculta(a->base) ||
       !strcasecmp(a->addon, "cinemeta"))) return 0;
  if (a->nuvio) {
    corpo = metaprov_busca_com(a->tipo, termo, METAPROV_NUVIO_S,
                               ajustes_busca_cinemeta() ? 6 : -1,
                               metaprov_get_rede, NULL, NULL);
  } else {
    urlEscapar(termo, esc, sizeof esc);
    if (addons_base_desligada(a->base)) return 0;
    snprintf(extra, sizeof extra, "search=%s", esc);
    if (!descPedidoCoube(a->base, catalogoUrl(url, sizeof url, a->base,
                                           a->tipo, a->id, extra), sizeof url)) return 0;
    corpo = rede_baixar(url, 6);
  }
  if (!corpo) return 0;
  p = js_array(corpo, NULL, "metas");
  { char orig[96];
    origemDaBase(a->base, orig, sizeof orig);   // the result opens through the addon that found it
    // #555: TMDB sorts by popularity, and the series whose name is EQUAL to the term
    // ("Bigg Boss", 20 seasons) came in 14th, behind the `max` cut. It reads the whole
    // response and moves the exact-title matches to the front (stable).
    CatItem *it = malloc(sizeof *it);
    int exatos = 0;
    while (it && p) {
      const char *f = js_fim(p);
      if (deMeta(p, f, a->tipo, it)) {
        int exato = exatos < max && !strcasecmp(it->titulo, termo);
        snprintf(it->origem, sizeof it->origem, "%s", orig);
        if (exato) {
          int fim = n < max ? n : max - 1;
          memmove(&saida[exatos + 1], &saida[exatos], sizeof *saida * (size_t)(fim - exatos));
          saida[exatos++] = *it;
          if (n < max) n++;
        } else if (n < max) saida[n++] = *it;
      }
      p = js_prox(f);
    }
    free(it); }
  free(corpo);
  return n;
}

static void *fioBusca(void *arg) {
  // The batch fits the search's limited memory, without consuming almost all of the
  // 512 KiB stack of a thread on macOS. Reused until the queue empties.
  CatItem *achados = malloc(sizeof(CatItem) * BUSCA_POR_ALVO);
  (void)arg;
  if (!achados) {
    pthread_mutex_lock(&buscaTrava);
    fiosVivos--;
    pthread_mutex_unlock(&buscaTrava);
    return NULL;
  }
  for (;;) {
    AlvoBusca a;
    char termo[96];
    int meu, g;
    int n;

    pthread_mutex_lock(&buscaTrava);
    if (proximoAlvo >= nAlvos || !buscaPedido[0]) {
      fiosVivos--;
      pthread_mutex_unlock(&buscaTrava);
      free(achados);
      return NULL;
    }
    meu = proximoAlvo++;
    a = alvos[meu];
    g = geracao;
    NvPerfilSessao sessao = buscaSessao;
    snprintf(termo, sizeof termo, "%s", buscaPedido);
    pthread_mutex_unlock(&buscaTrava);

    if (!termo[0] || !descSessaoVincular(sessao)) continue;
    n = consultarAlvo(&a, termo, achados, BUSCA_POR_ALVO);

    pthread_mutex_lock(&buscaTrava);
    // Old generation = the owner typed something else while this was coming back. The
    // result was born obsolete; discarding it is cheaper than showing it and swapping.
    if (g == geracao && descSessaoAtual()) {
      memcpy(resAlvo[meu].itens, achados, sizeof(CatItem) * (size_t)n);
      resAlvo[meu].n = n;
      resAlvo[meu].geracao = g;
      respGeracao = g;
      snprintf(buscaTermo, sizeof buscaTermo, "%s", termo);
    }
    pthread_mutex_unlock(&buscaTrava);
  }
}

static int cinemetaVisto = 1;   // ultimo valor de ajustes_busca_cinemeta()/_nuvio() visto aqui (#311: junta os dois)

void desc_buscar(const char *termo) {
  int k, faltam;
  if (!termo) return;
  pthread_mutex_lock(&buscaTrava);
  // Changing "Search in Cinemeta" with the same word still stored must not return the
  // earlier result: the switch invalidates the requested term.
  { int cine = (ajustes_busca_cinemeta() ? 1 : 0) | (ajustes_busca_nuvio() == 2 ? 2 : 0);
    if (cine != cinemetaVisto) { cinemetaVisto = cine; buscaPedido[0] = 0; buscaTermo[0] = 0; } }
  if (!strcmp(termo, buscaPedido)) { pthread_mutex_unlock(&buscaTrava); return; }
  snprintf(buscaPedido, sizeof buscaPedido, "%s", termo);
  geracao++;
  buscaSessao = nv_perfil_sessao_ler();
  proximoAlvo = 0;
  // Resets the count, not the items: the screen may be drawing the current frame, and
  // reading an item half-written would be worse than one row fewer.
  for (k = 0; k < BUSCA_ALVOS; k++) resAlvo[k].n = 0;
  faltam = BUSCA_FIOS - fiosVivos;
  pthread_mutex_unlock(&buscaTrava);

  // On-demand threads: the ones already alive pick up the new targets on their own,
  // because they read `proximoAlvo` under the lock on each turn.
  for (k = 0; k < faltam; k++) {
    pthread_t t;
    pthread_mutex_lock(&buscaTrava); fiosVivos++; pthread_mutex_unlock(&buscaTrava);
    if (pthread_create(&t, NULL, fioBusca, NULL) != 0) {
      pthread_mutex_lock(&buscaTrava); fiosVivos--; pthread_mutex_unlock(&buscaTrava);
    } else {
      pthread_detach(t);
    }
  }
}

// Has ANY response arrived for this term? Until then the screen keeps the rows of
// the previous term (without flickering); after that, only the rows of the new term.
int desc_busca_chegou(const char *termo) {
  int r;
  pthread_mutex_lock(&buscaTrava);
  r = termo && !strcmp(termo, buscaTermo) && respGeracao == geracao;
  pthread_mutex_unlock(&buscaTrava);
  return r;
}

int desc_busca_geracao(void) {
  int g;
  pthread_mutex_lock(&buscaTrava);
  g = geracao;
  pthread_mutex_unlock(&buscaTrava);
  return g;
}

int desc_busca_n_alvos(void) { return nAlvos; }

int desc_busca_alvo_n(int alvo, const char *termo) {
  int n = 0;
  pthread_mutex_lock(&buscaTrava);
  if (alvo >= 0 && alvo < nAlvos && termo && !strcmp(termo, buscaTermo) &&
      resAlvo[alvo].geracao == geracao)
    n = resAlvo[alvo].n;
  pthread_mutex_unlock(&buscaTrava);
  return n;
}

const char *desc_busca_alvo_titulo(int alvo) {
  return (alvo >= 0 && alvo < nAlvos) ? alvos[alvo].titulo : "";
}
const char *desc_busca_alvo_addon(int alvo) {
  return (alvo >= 0 && alvo < nAlvos) ? alvos[alvo].addon : "";
}

int desc_busca_alvo_nuvio(int alvo) {
  return (alvo >= 0 && alvo < nAlvos) ? alvos[alvo].nuvio : 0;
}

// #311: how many SOURCES (distinct addon names) the search actually queries, with
// "Nuvio" and "Cinemeta" already subtracted when they are off. With only one, the
// source name under the group is noise: the screen omits it. It counts targets, not
// results, so that the label does not appear and vanish while the responses arrive.
int desc_busca_n_fontes(void) {
  int i, j, n = 0;
  for (i = 0; i < nAlvos; i++) {
    const AlvoBusca *a = &alvos[i];
    int repetida = 0;
    if (a->nuvio ? ajustes_busca_nuvio() == 2
                 : (!ajustes_busca_cinemeta() &&
                    (baseEhCinemeta(a->base) || desc_busca_base_oculta(a->base) ||
                     !strcasecmp(a->addon, "cinemeta")))) continue;
    for (j = 0; j < i && !repetida; j++)
      if (!strcasecmp(alvos[j].addon, a->addon)) repetida = 1;
    if (!repetida) n++;
  }
  return n;
}

int desc_busca_alvo_item(int alvo, int i, CatItem *dst) {
  int ok = 0;
  pthread_mutex_lock(&buscaTrava);
  if (dst && alvo >= 0 && alvo < nAlvos && i >= 0 && i < resAlvo[alvo].n) {
    memcpy(dst, &resAlvo[alvo].itens[i], sizeof *dst);
    ok = 1;
  }
  pthread_mutex_unlock(&buscaTrava);
  return ok;
}

// Compatibility for whoever still asks "how many in total".
int desc_busca_n(const char *termo) {
  int k, t = 0;
  for (k = 0; k < nAlvos; k++) t += desc_busca_alvo_n(k, termo);
  return t;
}


static int buscando;
// Identity of the flight assembly. Changing account/profile/config invalidates the
// old thread before it publishes or writes a private snapshot into the new context.
static volatile unsigned montagemGeracao;
static NvPerfilSessao montagemSessao;
// 0 = do not wait; 1 = wait (profile not chosen yet); 2 = wait, with a deadline.
static int (*esperaAddons)(void);
void desc_espera_addons_definir(int (*f)(void)) { esperaAddons = f; }
// Read by the assembly thread at the end of the cycle and written by the main loop.
// `volatile` because they are different threads; there is no real race on the value.
// The worst case is one extra reassembly, which is cheap next to losing the request.
static volatile int repetirAoFim;
// DEBOUNCE (descdebounce.h): when the last cycle started, and whether a start is
// scheduled.
static NvDescDeb descDeb;
static void descIniciarAdiado(void);
// The PERSON's request (desc_repetir: profile change, language, addons, order) does
// not go through the minimum between cycles: it condemns the cycle in the air and the
// next one starts right away. Without this, the cycle of the profile that left
// (recent, not condemned) published its rows on the new profile's Home (#294), and
// the request waited up to 10 s.
static volatile int descPedidoPessoa;
// Under listaTrava (together with buscando and descDeb): the postponed thread carries
// the mark of when it was scheduled, and checks it against this to know whether it
// has already been served.
static volatile unsigned descVoltas;
// REASSEMBLY REQUEST GENERATION, and the reason it exists is measured.
//
// `repetirAoFim` alone does not distinguish two very different things: a request that
// arrived BEFORE the cycle read the addon list, and which therefore was already served
// by this same cycle, from one that arrived AFTER and requires another cycle.
//
// MEASURED on the C9, startup with account: sync publishes the account's addons in
// ~2 s, the cycle starts at 0.9 s and only reaches the manifests at ~7 s. That is, the
// cycle in progress ALREADY read the new list, and even so the mark made a second
// complete cycle, with 14 s of Trakt and manifests redone, ending at t=40 s instead of
// t=18 s. The second cycle produced exactly the same result as the first: you can check
// it in the log, the two `[desc] catalogos:` lines are identical.
static volatile unsigned geracaoPedida;
static unsigned geracaoLida;
// THE CYCLE IN THE AIR ALREADY READ THE ADDON LIST? Under listaTrava together with
// geracaoLida, and it is what desc_repetir_addons checks to decide whether the request
// is still served by this cycle (it has not read it: it will read the new list) or
// whether the cycle is condemned (it already read the old one).
//
// MEASURED on the owner's C9 (1.4.6-dev), choosing profile 1: "montar: inicio" and
// "[sync] addons: perfil 1 -> 12 linha(s)" in the SAME second, the list read ~12 s
// later (after Trakt, therefore the new one), and even so the whole cycle (45 s: Trakt,
// 30 s of manifests, catalogs) was discarded at the end, because the sync request had
// changed montagemGeracao. Then a second complete cycle.
static pthread_mutex_t listaTrava = PTHREAD_MUTEX_INITIALIZER;
static int listaLidaNaVolta;
// Reset creates a pending opening; sync releases it only after the target
// addon cache is installed. main.c remains the first bootstrap dispatcher.
static NvPerfilSessao aberturaSessao;
static int aberturaPendente, aberturaFontesProntas, descobertaInicializada;
static unsigned long long aberturaRetentarEm;
static void descTentarAbertura(void);
// Cycle end: `buscando` falls under the same lock in which desc_iniciar tests and marks it.
static void buscandoSoltar(void) {
  pthread_mutex_lock(&listaTrava); buscando = 0; pthread_mutex_unlock(&listaTrava);
}
// WHAT IS ON SCREEN IS PARTIAL: published in parts by a cycle that did not reach the
// end (condemned midway, or still in the air). The next cycle keeps publishing in parts
// on top of that instead of assembling silently. Without this, the restarted cycle saw
// cat_n() > 0 (the "Continue" that the condemned one published) and only showed the
// network rows at the end.
static volatile int parcialNaTela;
// Ver desc_catalogos_fora em descoberta.h.
static int catalogosFora;
// How many NOT DISABLED catalogs the ceiling prevented from requesting in the last
// assembly, without the clamp of catalogosFora. See the use in desc_remontar_fileiras.
static int catalogosNaoPedidos;
static pthread_t fioEp;
static int epItem = -1, epTemp, fioEpVivo;

int desc_buscando(void) {
  int v;
  pthread_mutex_lock(&buscaTrava);
  v = (fiosVivos > 0);
  pthread_mutex_unlock(&buscaTrava);
  return v;
}

// An item of the catalog assembled from a Stremio meta. Returns 1 if it could be used
// (it needs a name and some art).
// THE TYPE AS IT APPEARS ON SCREEN. Three forms, because the three screens ask for
// different things: singular on the card's genre line, plural in the row title (which
// is what the web app writes, "Canais de TV - Canais"), and the RAW label in English,
// only so as not to repeat the suffix when the addon itself already wrote it in the name.
//
// Before this, everything that was not "series" was a MOVIE, and a live TV channel
// appeared as "Filme" on the genre line and "- Filme" in the row title (issue #37).
// The list is the SAME as the guide's and the manifest reader in addons.c: "channel" and
// "tv" are Stremio's, and "channels"/"live"/"iptv" are what list addons use. A MIXED
// manifest (movie+series+channel, like M3U Mux's and home-made IPTV ones) declares each
// catalog with its type, and one that comes as "live" has to go to the guide, not become
// a broken movie row.
static int ehCanal(const char *tipo) {
  static const char *tipos[] = { "channel", "tv", "channels", "live", "iptv" };
  int i;
  if (!tipo || !tipo[0]) return 0;
  for (i = 0; i < (int)(sizeof tipos / sizeof tipos[0]); i++)
    if (!strcasecmp(tipo, tipos[i])) return 1;
  return 0;
}
static const char *rotuloTipoSing(const char *tipo) {
  if (ehCanal(tipo)) return "Canal";
  return strcmp(tipo, "series") ? "Filme" : "Programa de TV";
}

static int deMeta(const char *ini, const char *fim, const char *tipo, CatItem *d) {
  char v[900];
  memset(d, 0, sizeof *d);
  if (!js_texto(ini, fim, "name", d->titulo, sizeof d->titulo)) return 0;
  // The poster is the only required one: without it the card becomes a grey rectangle.
  //
  // ITEM ROOT ART (#200). AIOMetadata sends, in the meta that comes out of its cache,
  // `_providerArt: {poster, background, logo}` (TMDB art in the configured language)
  // BEFORE the root `poster`, which is the one already swapped for the custom poster URL
  // (BetterPosters, PostersPlus). js_texto finds the first key at any level, so the card
  // showed TMDB's poster without the note, only on the titles that came from its cache.
  // The root wins; the nested one only enters when the root does not have the field (it
  // was the earlier behavior).
  //
  // Poster too long even for NV_ARTE_URL_MAX (#361): the title stays, without poster and
  // with the line in the log, because disappearing from the row would be the silent defect.
  if (!urlArteInteira(ini, fim, "poster", 0, d->poster, sizeof d->poster, d->titulo))
    return 0;
  urlArteInteira(ini, fim, "background", 0, d->backdrop, sizeof d->backdrop, d->titulo);
  snprintf(d->backdropCatalogo, sizeof d->backdropCatalogo, "%s", d->backdrop);
  if (strstr(d->backdrop, "image.tmdb.org/t/p/"))
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb, "%s", d->backdrop);
  if (strstr(d->backdrop, "media.trakt.tv/"))
    snprintf(d->backdropTrakt, sizeof d->backdropTrakt, "%s", d->backdrop);
  urlArteInteira(ini, fim, "logo", 0, d->logo, sizeof d->logo, d->titulo);
  // SAME LOGO AS POSTER IS NOT A LOGO. MEASURED in the saved C9 catalog on 18/09:
  // Xperience sends, for "O Fim da Rua", the SAME file from TMDB
  // (4kfDP13cYwCx55YP2gLGtcUFZlC.jpg) in `poster` and in `logo`, an addon filling the
  // field with what it has when it has no logo. The app trusted it and drew the poster
  // where the title art goes: in the home hero and on the title page a small cover
  // appeared in place of the logo. The owner saw it and asked why. Without a logo, the
  // hero writes the NAME as text (see home.c), which is the right behavior and already
  // existed; it just was not reached.
  if (d->logo[0] && !strcmp(d->logo, d->poster)) d->logo[0] = 0;
  // SVG LOGO DOES NOT GET IN EITHER: the decoder does not rasterize vectors, and the
  // FAILED saved in tex would leave the title without art forever. Without a logo the
  // hero writes the name, which is the right fallback and already exists.
  if (ehSvg(d->logo)) d->logo[0] = 0;
  // TMDB serves the backdrop at /original/, which is 3840x2160. The download is not even
  // the problem (268 KB against 201 KB for w1280); the problem is the DECODED image: 8.3 MP
  // become 33 MB in RAM, plus another 33 MB in the format conversion, before
  // SDL_BlitScaled reduces it to the 1920 ceiling. On a weak core that is ~0.5 s per art,
  // and at every hero change. At w1280 it is 3.7 MB and ~9x less work. The hero is drawn
  // at 1920, so it scales up 1.5x; with the gradient and the text on top, the difference
  // does not show, but the stutter did.
  //
  // Done by rewriting the URL and not by asking for another field, because Cinemeta only
  // returns this one; the TMDB ladder is w300/w780/w1280/original.
  { char *o = strstr(d->backdrop, "/t/p/original/");
    if (o) {
      char novo[sizeof d->backdrop];
      snprintf(novo, sizeof novo, "%.*s/t/p/w1280/%s",
               (int)(o - d->backdrop), d->backdrop, o + 14);
      snprintf(d->backdrop, sizeof d->backdrop, "%s", novo);
    } }
  // Only if the POSTER FITS in the background (512 against 2048, #361): the ~600 character
  // poster came in here cut, and the flat card, the highlight and the search ask for
  // `backdrop` before the poster, so the 404 was theirs. With no background, everyone
  // already falls back to metahub by id and then to the full poster itself.
  if (!d->backdrop[0] && strlen(d->poster) < sizeof d->backdrop)
    snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  // The catalog variant is the same art that feeds the card, already at the size that is
  // safe for TV. TMDB/Trakt stay in separate fields when they arrive through their own
  // paths.
  snprintf(d->backdropCatalogo, sizeof d->backdropCatalogo, "%s", d->backdrop);
  if (d->backdropTmdb[0] && strstr(d->backdropTmdb, "image.tmdb.org/t/p/"))
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb, "%s", d->backdrop);

  // Preserve the catalog identity used for streams and saved progress (#524).
  // Provider mappings (including nested imdb_id fields) are not that identity.
  if (!js_texto_raiz_em(ini, fim, "id", d->imdb, sizeof d->imdb) || !d->imdb[0])
    js_texto_raiz_em(ini, fim, "imdb_id", d->imdb, sizeof d->imdb);
  snprintf(d->tipo, sizeof d->tipo, "%s", tipo);
  // THE ITEM'S OWN TYPE WINS OVER THE CATALOG'S. The AIOMetadata anime catalog declares
  // `type: "anime"` (simkl.trending.anime, mal.*), and the whole app decides movie vs
  // series by `tipo == "series"`: "anime" became a movie, the /meta went to Cinemeta as
  // /meta/movie/tt13293588 and came back "My Way Home" (1965, dir. Miklos Jancso), the
  // detail of Mushoku Tensei with no episodes and with the director of another title
  // (report from Mizikashi1, v1.4.2). Each Stremio meta carries its own `type`; when it
  // is movie or series, that is the one that counts.
  // At the item root: `trailers[]` also has a "type" ("Trailer").
  { char proprio[16];
    if (js_texto_raiz_em(ini, fim, "type", proprio, sizeof proprio) &&
        (!strcmp(proprio, "movie") || !strcmp(proprio, "series")))
      snprintf(d->tipo, sizeof d->tipo, "%s", proprio);
    tipo = d->tipo; }
  // THE TMDB ID THE CATALOG ALREADY CARRIES (23/09/2026). Cinemeta sends `moviedb_id` in
  // each catalog item: 49 of 49 movies and 49 of 50 series of the top, and in the 29
  // checked it is the same id that /find returns. With it, the TMDB art in the highlight
  // does not pay for /find (artereserva.c). Movies and series only: the id is for /movie
  // or /tv, and a channel has neither.
  if (!strcmp(tipo, "movie") || !strcmp(tipo, "series")) {
    long mdb = (long)js_num(ini, fim, "moviedb_id", 0.0);
    if (mdb > 0) d->tmdb = mdb;
  }
  // THE COUNTRY, which the Cinemeta catalog also brings ("Japan", "United States,
  // Canada"). The /meta rewrites it on opening; here it serves the "Anime" source of the
  // highlight, which is only valid for Animation + Japan (artehero.c).
  js_texto(ini, fim, "country", d->pais, sizeof d->pais);

  { // genero: "Filme · Acao · Drama"
    const char *g = js_array(ini, fim, "genres");
    char g1[48] = "", g2[48] = "";
    if (g) {
      const char *f1 = js_fim(g);
      (void)f1;
      // elementos de texto: copiar direto do array
      { const char *p = g; int k = 0;
        while (p && k < 2) {
          char tmp[48];
          if (*p != '"') break;
          // Casa (2026-12-19): decoded with the JSON escapes ("Variet\u00e0" showed raw on the Dinamica carousel),
          // and the skip honours \" so an escaped quote does not end the element early.
          js_cadeia_curta(p, tmp, sizeof tmp);
          p++;
          while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
          // Translate HERE, at entry: the `genero` field of CatItem is used by several screens,
          // and all of them would show English if the translation stayed in the drawing.
          if (k == 0) snprintf(g1, sizeof g1, "%s", desc_genero_pt(tmp));
          else        snprintf(g2, sizeof g2, "%s", desc_genero_pt(tmp));
          k++;
          p++;
          while (*p == ' ') p++;
          if (*p != ',') break;
          p++;
          while (*p == ' ') p++;
        } }
    }
    snprintf(d->genero, sizeof d->genero, "%s%s%s%s%s",
             i18n(rotuloTipoSing(tipo)),
             g1[0] ? "  \xc2\xb7  " : "", g1,
             g2[0] ? "  \xc2\xb7  " : "", g2);
  }
  v[0] = 0;
  js_texto(ini, fim, "releaseInfo", v, sizeof v);
  { char dur[24] = "";
    js_texto(ini, fim, "runtime", dur, sizeof dur);
    metaprov_duracao(dur, sizeof dur);   // "148m" from the Nuvio catalog -> "148 min"
    // "2024–" becomes "2024": the dash of a series still in progress pollutes the line.
    // The Nuvio catalog uses an ASCII hyphen ("2011-2019"): same cut, only after a 4-digit
    // year (a full ISO date does not get here).
    { char *tr = strstr(v, "\xe2\x80\x93"); if (tr) *tr = 0; }
    if (v[0] >= '0' && v[0] <= '9' && v[1] && v[2] && v[3] && v[4] == '-') v[4] = 0;
    snprintf(d->meta, sizeof d->meta, "%.20s%s%.20s", v,
             (v[0] && dur[0]) ? "  \xc2\xb7  " : "", dur); }
  js_texto(ini, fim, "description", d->sinopse, sizeof d->sinopse);
  descSinopseLingua(d->sinopse);   // a plot in the original language is a missing plot
  // DO NOT INVENT A RATING. There was a hard-coded `"14"` here, and the effect was that
  // EVERY title coming from the network showed the "14" badge. Cinemeta does not send an
  // age rating, so the fallback value became a constant disguised as data, drawn with the
  // same confidence as a real field.
  //
  // Empty is the honest answer: desenhaSeloMeta is already guarded by `classificacao[0]`
  // in the caller (detail.c), so the badge simply does not appear until there is a value.
  // The one who really fills it is the TMDB sheet in extras.c (release_dates ->
  // certification), which arrives later.
  d->classificacao[0] = 0;
  { double nota = js_num(ini, fim, "imdbRating", 0.0);
    d->nota = (int)(nota * 10.0 + 0.5) / 1; }
  if (d->nota > 99) d->nota /= 10;
  return 1;
}

// Reads a catalog (movie|series) from an addon and appends it to the vector.
//
// `respondeu` (may be NULL) separates the two zeros that would come out equal: 0 with a
// response means "the catalog is EMPTY today", 0 without a response means "the addon did
// not respond in 8 s". From the outside both became the same missing row, and that is
// exactly why it was impossible to say what failed at startup.
static int lerCatalogo(const char *base, const char *tipo, const char *id,
                       CatItem *saida, int max, int quantos, int *respondeu) {
  char url[NV_ADDON_PEDIDO_MAX];
  char *corpo;
  const char *p;
  int n = 0;
  if (respondeu) *respondeu = 0;
  if (addons_base_desligada(base)) return 0;   // desligado na conta: nenhuma rede
  if (!descPedidoCoube(base, catalogoUrl(url, sizeof url, base, tipo, id, ""),
                       sizeof url)) return 0;
  // 8 s and not 25: an addon that was down held one of the three threads for 25 s, and its
  // row delayed ALL the following ones, because the assembly walks in order. It is the same
  // lesson already recorded in the texture cache: there the timeout dropped from 25 to 8
  // for the same reason, with two dead URLs blocking both decode threads. A catalog that
  // does not answer in 8 s is not going to answer.
  corpo = rede_baixar(url, 8);
  if (!corpo) return 0;
  if (respondeu) *respondeu = 1;
  p = js_array(corpo, NULL, "metas");
  { char orig[96];
    origemDaBase(base, orig, sizeof orig);      // ver CatItem.origem
    while (p && n < max && n < quantos) {
      const char *f = js_fim(p);
      if (deMeta(p, f, tipo, &saida[n]) && !descOcultaNaoLancado(&saida[n])) {
        snprintf(saida[n].origem, sizeof saida[n].origem, "%s", orig);
        n++;
      }
      p = js_prox(f);
    } }
  free(corpo);
  return n;
}

// #366: the original prefix stays in the canonical catalog and in the cache; only the
// next fallback skips the ones already seen, which previously did not even fit in the
// Home row. There are up to 24 originals plus up to six supplements (~2.1 MB extra across
// 20 rows). The fallback has a RAM ceiling, beyond the CAT_MAX slot ceiling.
// We scan the whole response: 60 seen items at the start of a page of 100 do not stop the
// following 40 from filling the screen. An addon that declares skip may give one more
// page, using the RAW count received as the next skip.
#define HOME_VISTOS_MAX (DESC_ITENS_POR_FILEIRA + 6)
static int lerCatalogoHomeParcial(const char *base, const char *tipo, const char *id,
                           CatItem *saida, int max, int quantos,
                           int paginavel, int *respondeu,
                           int (*primeira)(const CatItem *, int, void *), void *usuario) {
  int n = 0, visiveis = 0, skip = 0;
  char orig[96];
  if (!ajustes_ocultar_filmes_vistos() || strcmp(tipo, "movie"))
    return lerCatalogo(base, tipo, id, saida, max, quantos, respondeu);
  if (max > HOME_VISTOS_MAX) max = HOME_VISTOS_MAX;
  if (respondeu) *respondeu = 0;
  if (addons_base_desligada(base)) return 0;
  origemDaBase(base, orig, sizeof orig);
  for (int pagina = 0; pagina < (paginavel ? 2 : 1); pagina++) {
    char url[NV_ADDON_PEDIDO_MAX], extra[32] = "", *corpo;
    int w, raw = 0, novos = 0;
    if (skip) snprintf(extra, sizeof extra, "skip=%d", skip);
    w = catalogoUrl(url, sizeof url, base, tipo, id, extra);
    if (!descPedidoCoube(base, w, sizeof url)) break;
    corpo = rede_baixar(url, 8);
    if (!corpo) break;
    if (respondeu && !pagina) *respondeu = 1;
    for (const char *p = js_array(corpo, NULL, "metas"); p; p = js_prox(js_fim(p))) {
      const char *f = js_fim(p);
      raw++;
      if (n >= max || visiveis >= quantos) continue;
      if (!deMeta(p, f, tipo, &saida[n]) || descOcultaNaoLancado(&saida[n])) continue;
      int repetido = 0;
      // The prefix keeps even the repetitions the addon already sent. Only the additional
      // fallback rejects repeated ids, so as not to fill with the same poster or keep chasing a
      // page that ignores skip.
      int suplemento = pagina > 0 || n >= DESC_ITENS_POR_FILEIRA;
      if (suplemento) for (int i = 0; i < n; i++)
        if (saida[n].imdb[0] && !strcmp(saida[i].imdb, saida[n].imdb) &&
            !strcmp(saida[i].tipo, saida[n].tipo)) { repetido = 1; break; }
      if (repetido) continue;
      saida[n].ranking = skip + raw;
      int visto = desc_filme_visto(&saida[n]);
      if (suplemento && visto) continue;
      snprintf(saida[n].origem, sizeof saida[n].origem, "%s", orig);
      if (!visto) visiveis++;
      n++; novos++;
    }
    free(corpo);
    if (!raw || !novos || n >= max || visiveis >= quantos) break;
    // The assembler can drop a slow GET. The first good response stays available in
    // IMMUTABLE memory before the optional attempt; this way its timeout does not erase the
    // row that already answered.
    if (!pagina && paginavel && primeira && !primeira(saida, n, usuario)) break;
    skip += raw;
  }
  return n;
}
static int lerCatalogoHome(const char *base, const char *tipo, const char *id,
                           CatItem *saida, int max, int quantos,
                           int paginavel, int *respondeu) {
  return lerCatalogoHomeParcial(base, tipo, id, saida, max, quantos,
                               paginavel, respondeu, NULL, NULL);
}

// --- home rows: catalogs declared by the addons -----------------------------
// This replaces the fixed PREF list of four catalogs. The web app has no fixed rows:
// each row is a catalog declared in an addon's manifest, and the order, visibility and
// name come from `homeCatalogPrefs`. See the large comment in catalogo.h, which holds the
// algorithm of sortAndFilterRowsInternal.

// Ceiling of declared catalogs summing ALL addons.
//
// It was 64, and Xperience alone declares 64: the `nDecl < DECL_MAX` condition of the
// loop stopped there, and AIOStreams and Akashi TV never even had their manifest read.
// Neither their rows appeared on the home, nor did their search catalogs exist: the app
// behaved as if the owner had installed only one addon. The symptom that came first was
// the search ("does not search all catalogs"), but the ceiling cut everything.
// 512, not 256: issue #42(a), "some rows were not showing no matter what". The per-addon
// quota (DECL_MAX/nAd, just below) already solved the case of ONE addon taking everything.
// What it did not solve is the TOTAL: with many modest addons (none alone exceeds the
// quota) the SUM of the legitimate catalogs went over 256, and the last ones, per addon,
// were cut even though there was plenty of memory. Each declaration also stores its own
// URL: the persistent vector takes about 1.4 MiB, without depending on the lerManifesto
// stack.
// 512 is not "the right number": there is none. It is only more headroom before the same
// cut comes back with plenty of addons.
#define DECL_MAX 512
// How many items each row shows. The home draws at most MAX_CARDS (41), and fetching more
// is traffic nobody sees.
#define MAX_POR_FILEIRA DESC_ITENS_POR_FILEIRA   // ver descoberta.h (#163)

// filsMontadas = the windows of the block THAT IS PUBLISHED, and nothing else.
// desc_remontar_fileiras republishes this vector over the screen block without swapping
// the items, so an `ini` here that was computed over ANOTHER batch points to foreign
// items. Measured on the LG C9 (log of the Codex integration): the assembly discarded by
// the generation change left here the windows of the batch that went to free(); the sync
// reassembled over the PACKAGE catalog, and "Amigos assistindo" (ini=12 n=2) became "The
// Martian"/"Project Hail Mary" with no name. That is why montar() assembles into filsLote
// and only copies here together with the cat_definir_tudo that publishes that same batch.
// tests/homejanelas.sh.
_Static_assert(FIL_LIMITE_MAX <= CAT_FIL_MAX, "o limite escolhido em Ajustes cabe no vetor de fileiras");
static CatFileira filsMontadas[CAT_FIL_MAX];
static int nFileirasMontadas;
static CatFileira filsLote[CAT_FIL_MAX];
static int nFilsLote;

typedef struct {
  char chave[192];      // homeCatalogKey:        <addonId>_<tipo>_<catalogoId>
  char desativar[352];  // homeCatalogDisableKey: <base>_<tipo>_<catalogoId>_<nome>
  char titulo[96];
  char tipo[8];
  char id[96];
  char base[NV_ADDON_URL_MAX]; // copia propria; a declaracao sobrevive ao leitor
  // 1 when the catalog accepts SEARCH. The manifest declares it in
  // `extra: [{name:"search"}]` (new format) or `extraSupported: ["search"]` (old one): the
  // owner's addons use both.
  int buscavel;
  int paginavel;        // skip declarado: preenchimento limitado do #366
  // 1 when the manifest marks the `search` extra as `isRequired`, that is, the catalog only
  // answers whoever typed a term, and the home has no term. It keeps serving SEARCH; what it
  // cannot do is become a row. See the note at exigeBusca(), including why this does NOT
  // apply to the other extras.
  int exigeParam;
  char nomeAddon[64];   // "Xperience", for the "from <addon>" line in the result
} Decl;

// The owner's preferences, the local equivalent of `homeCatalogPrefs`. It is a text file
// because the web app's one is a localStorage of another process: the same reason that
// already applied to progress. That file belongs to whoever keeps it open, and writing to
// it from outside would corrupt the state.
//
//   ordem     <chave>
//   desligada <chave-ou-chave-de-desativar>
//   titulo    <chave><TAB><titulo>
#define PREF_MAX 64
static char prefOrdem[PREF_MAX][192];   static int nPrefOrdem;
static char prefOff[PREF_MAX][352];     static int nPrefOff;
static struct { char chave[192], titulo[96]; } prefTit[PREF_MAX];
static int nPrefTit;
static void lerPrefs(void) {
  char caminho[600], linha[600];
  FILE *f;
  nPrefOrdem = nPrefOff = nPrefTit = 0;
  if (!dirArteDesc[0]) return;
  snprintf(caminho, sizeof caminho, "%s/fileiras.txt", dirArteDesc);
  f = fopen(caminho, "r");
  if (!f) return;
  while (fgets(linha, sizeof linha, f)) {
    char *fim = linha + strlen(linha);
    char *arg;
    while (fim > linha && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
    if (!linha[0] || linha[0] == '#') continue;
    arg = strchr(linha, ' ');
    if (!arg) continue;
    *arg++ = 0;
    while (*arg == ' ') arg++;
    if (!strcmp(linha, "ordem") && nPrefOrdem < PREF_MAX) {
      snprintf(prefOrdem[nPrefOrdem++], 192, "%s", arg);
    } else if (!strcmp(linha, "desligada") && nPrefOff < PREF_MAX) {
      snprintf(prefOff[nPrefOff++], 352, "%s", arg);
    } else if (!strcmp(linha, "titulo") && nPrefTit < PREF_MAX) {
      char *tab = strchr(arg, '\t');
      if (!tab) continue;
      *tab++ = 0;
      snprintf(prefTit[nPrefTit].chave, 192, "%s", arg);
      snprintf(prefTit[nPrefTit].titulo, 96, "%s", tab);
      nPrefTit++;
    }
  }
  fclose(f);
  printf("[desc] prefs de fileira: %d na ordem, %d desligadas, %d renomeadas\n",
         nPrefOrdem, nPrefOff, nPrefTit);
}

// The check is against TWO keys, as in the web app: whoever turns it off on the settings
// screen writes the deactivate key (which carries the base URL and the name), and whoever
// turns it off by ordering writes the short key.
// DOES THE CATALOG ALREADY APPEAR INSIDE A COLLECTION FOLDER?
//
// An addon like Xperience declares hundreds of catalogs, and the account's collections
// group exactly those same catalogs into folders. Without this question the home assembled
// BOTH things: the folder (a row of shortcuts) and, loose, the catalogs inside it. The
// report describes exactly that ("instead of keeping each collection as a row, Nuvio
// creates extra rows for the contents inside"), and the side effect is worse than the
// duplicate: with a ceiling of 16 rows, the repeated ones use up the slots and push out
// the collections that have not entered yet. Issue #18.
//
// It only counts when the collection is VISIBLE as a row. A folder whose group was turned
// off must not swallow its catalog too, otherwise turning off the collection would make
// the content disappear for good, instead of coming back loose.
// How many catalogs the rule below blocked ALREADY AT DECLARATION, in the current cycle.
// The [col] line counted only what was blocked at reassembly, and therefore said
// "engolidas=0" while the swallowing was happening, earlier, at another point. A counter
// that measures only half the path has already cost me one round of work.
static int engolidasNaDeclaracao;
// #327: key of the row downloaded only to feed the highlight (empty = none).
static char heroAlimChave[192];

// THE GROUP'S VISIBILITY IS PART OF THE QUESTION, AND I ALREADY REMOVED IT ONCE.
//
// Temptation (mine, on 2026-09-09): the name says "is it inside a collection?" and the
// visibility test looks like a spare. I removed it, and broke the owner's home that same
// afternoon. His case, straight from the C9's `fileirasui.txt`:
//
//   linha collection_4fdc51c9-…                     1  0  1  Trending
//   linha app.xperience.…_movie_trending_movies     0  2  1  Trending - Filme
//
// (the first number is `oculta`, hidden.) He hid the COLLECTION "Trending" and kept the
// ROW "Trending - Filme" on, in its position, before "Directors". They are two independent
// choices, and both are his. Swallowing the catalog because it belongs to a hidden
// collection erased the row the person had deliberately left on, which is exactly what
// happened.
//
// So the rule is: the collection only stands in for the catalog WHILE it appears. Hidden,
// it stands in for nobody, and the catalog represents itself again. This is NOT #18: that
// complaint is about a collection split into several rows with the group VISIBLE, and on
// that path the test below returns 1 and swallows.
static int dentroDeColecaoVisivelBase(const char *base, const char *tipo,
                                      const char *id) {
  const ColFolder *f;
  char chaveGrupo[192];
  if (!base || !base[0]) return 0;
  f = col_por_catalogo(base, tipo, id);
  if (!f) return 0;
  col_chave_pasta(f, chaveGrupo, sizeof chaveGrupo);
  if (fil_oculta(chaveGrupo) || (catordem_oculta(chaveGrupo, chaveGrupo) && !fil_adicionada_na_tv(chaveGrupo))) return 0;
  return 1;
}

static int dentroDeColecaoVisivel(const Decl *d) {
  // #327: what the person added to the Home on the TV is not swallowed by the folder.
  if (fil_adicionada_na_tv(d->chave)) return 0;
  return dentroDeColecaoVisivelBase(d->base, d->tipo, d->id);
}

static int desligada(const Decl *d) {
  int i;
  if (dentroDeColecaoVisivel(d)) return 1;
  // The choice made ON THE TV (Settings -> Home rows) comes first. It is local on purpose
  // and never goes up to the account: the lock is at the top of catordem.h and repeated in
  // fileiras.h. Without this precedence, turning a row off here would be undone by the next
  // sync cycle.
  if (fil_oculta(d->chave)) return 1;
  // The account applies together with the local file, not in its place: whoever turned a
  // row off in the web app sees the TV agree, and whoever turned it off only on the TV keeps
  // it that way.
  if (catordem_oculta(d->chave, d->desativar) && !fil_adicionada_na_tv(d->chave)) return 1;
  for (i = 0; i < nPrefOff; i++)
    if (!strcmp(prefOff[i], d->chave) || !strcmp(prefOff[i], d->desativar)) return 1;
  return 0;
}

// formatCatalogRowTitle (js/ui/screens/home/homeUtils.js:62): first letter capitalized and,
// if the name does NOT already end with the type label, " - <type>". That is why the home
// shows "For You - Filme" and not "for you".
static void formatarTitulo(const char *nome, const char *tipo, char *dst, size_t tam) {
  const char *rotulo = i18n(ehCanal(tipo) ? "Canais"
                            : strcmp(tipo, "series") ? "Filme" : "S\xc3\xa9rie");
  const char *cru    = ehCanal(tipo) ? "Channels"
                     : strcmp(tipo, "series") ? "Movie" : "Series";
  size_t ln = strlen(nome), lr = strlen(rotulo), lc = strlen(cru);
  int jaTem = 0;
  if (!nome[0]) { snprintf(dst, tam, "%s", rotulo); return; }
  if (ln >= lr && !strcasecmp(nome + ln - lr, rotulo)) jaTem = 1;
  if (ln >= lc && !strcasecmp(nome + ln - lc, cru))    jaTem = 1;
  if (jaTem) snprintf(dst, tam, "%s", nome);
  else       snprintf(dst, tam, "%s - %s", nome, rotulo);
  if (dst[0] >= 'a' && dst[0] <= 'z') dst[0] = (char)(dst[0] - 32);
}

// Reads <base>/manifest.json and appends the declared catalogs.
// `totalReal`, when not NULL, receives how many catalogs with valid type+id the manifest
// ACTUALLY declares, including those that passed `max` and did not fit in `saida`.
// Without this there is no way for the caller (the per-addon quota, below) to SAY how many
// catalogs were left out by quota, instead of pretending the addon only had `max`. Issue
// #42(a), "some rows were not showing no matter what": the person saw the log say "8
// catalogo(s) declarado(s)" for an addon that actually declares 40, with nothing pointing
// out that the other 32 were cut here and not anywhere they could change.

// --- MANIFESTS DOWNLOADED BEFORE, AND IN PARALLEL -----------------------------
//
// MEASURED on the LG: "manifestos lidos" arrived 7 s after "amigos assistindo", and in
// those 7 s the home was already assembled, waiting, because the manifests only started
// AFTER Trakt finished, and still one at a time. Neither wait is necessary: an addon's
// manifest does not depend on Trakt, nor on the manifest of the addon next to it.
//
// So the download starts at the FIRST instant of montar(), on its own threads, and the
// reading loop (which stays sequential, because the declaration QUOTA depends on the order
// and on the leftover of the previous addon) only waits for what has not arrived yet. With
// the 4 addons of this TV the whole download fits within the time of Trakt.
//
// The addon list may be swapped by the sync midway: that is why the URL is COPIED at the
// start, and the body is only delivered to whoever asks for exactly that URL. An addon
// swapped midway simply does not find its body here and downloads as before: slower,
// never wrong.
#define MANI_MAX  12
#define MANI_FIOS  4
static struct {
  char  url[NV_ADDON_PEDIDO_MAX];   // <base>/manifest.json inteiro (addonurl.h)
  char  base[NV_ADDON_URL_MAX];
  char *corpo;
  int   ativo, erro;
  int   pronto;      // 1 = attempt finished (body may be NULL)
  int   largado;     // 1 = a montagem desistiu de esperar por ele nesta volta
} mani[MANI_MAX];
// THE ASSEMBLY DOES NOT WAIT FOREVER FOR A SLOW MANIFEST (B2, startup). The manifests were
// read in order, and each one waited up to the 20 s download: one hung addon (baby-beamup,
// "falha 28 ... 20009 ms" in the C9 log) held ALL the catalogs, which only start after
// "manifestos lidos". Now the wait for a manifest ends at MANI_ESPERA_MS counted from the
// start (with MANI_ESPERA_FOLGA_MS as the minimum from the request). The addon keeps
// downloading, the body enters the cache, and the next cycle finds it ready. A slow but
// valid addon is not lost: it just enters one cycle later.
#ifndef MANI_ESPERA_MS
#define MANI_ESPERA_MS 6000
#endif
#ifndef MANI_ESPERA_FOLGA_MS
#define MANI_ESPERA_FOLGA_MS 1500
#endif
static unsigned long long maniLargadaMs;
static unsigned long long descAgoraMs(void);

// MANIFEST BODY CACHE BETWEEN CYCLES.
//
// Without this, maniLargar() released the bodies of the previous cycle and re-downloaded
// ALL the manifests on every desc_repetir(), including those of disabled addons, which are
// still read because SEARCH looks for them (see lerManifesto). The cost is N HTTP GETs per
// cycle, and it is the overhead the owner saw in the log as "reloads everything again,
// including the disabled ones".
//
// The cache keeps its OWN COPY (strdup) of the body, keyed by URL + addon list version. The
// version goes up on any change to the list (enable/disable, install, remove,
// addons_definir_lista), and since an addon's position in the list can change together
// with the version, invalidation by version is the only one that is safe by position. It
// covers the common case (periodic sync with an identical list, desc_repetir triggered by
// a Trakt credential change): there the version does not change, all the URLs match, and
// no manifest is re-downloaded.
//
// MEMORY LIMIT: only bodies smaller than MANI_CACHE_BYTES are cached. Xperience declares
// 605 catalogs and its manifest goes over 200 KB; on a Samsung device with 6.7 MiB of free
// heap (measured, issue #69), keeping 12 of those would be 2.4 MB persistent, which is
// risky. Large bodies are left out and re-downloaded each cycle, as before. They are the
// minority, and the cost of downloading them is the same as today. With the 128 KB ceiling
// the worst case is ~1.5 MB (12 x 128 KB), and in practice ~300 KB (typical manifests are
// under 30 KB).
#define MANI_CACHE_BYTES (128 * 1024)
static struct {
  char    url[NV_ADDON_PEDIDO_MAX];
  unsigned versao;
  char   *corpo;
} maniCache[MANI_MAX];

static int  maniN;
static pthread_mutex_t maniTrava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  maniCond  = PTHREAD_COND_INITIALIZER;
static int  maniProx;
// The cycle the threads belong to. A thread from a PREVIOUS cycle, which is left over when
// the addon list changes midway and nobody asks for that body, must not write over this
// cycle's table nor mark `pronto` in place of another addon. It finds out it was left
// behind here, throws away its own download and exits.
static unsigned maniGeracao;
static unsigned maniVersao;
static NvPerfilSessao maniSessao;

static pthread_mutex_t cargaTrava = PTHREAD_MUTEX_INITIALIZER;
// 1 = the cycle in progress was requested in the background (desc_repetir_silencioso).
// A request from the person (desc_repetir) knocks it down to 0; the reverse does not hide
// it. Written only on the main thread.
static volatile int montSilenciosa;
static DescHomeCarga carga;
static Uint32 cargaDesde;
static void cargaFase(int fase) {
  pthread_mutex_lock(&cargaTrava); carga.fase = fase; pthread_mutex_unlock(&cargaTrava);
}
void desc_home_carga(DescHomeCarga *estado) {
  if (!estado) return;
  pthread_mutex_lock(&cargaTrava);
  // THE ISLAND ALERT (app.c) ONLY LIGHTS UP FOR A VISIBLE CYCLE: the startup one or the one
  // the person asked for. The rebuild of "Continue watching" (cwVivo: every 10 min, at every
  // player exit, at every sync) and the silent cycles of the sync do not count.
  // desc_montando() still counts both for whoever is waiting for the home (profile switch).
  // Proof: tests/homecarga_ilha.sh.
  carga.ativo = buscando && !montSilenciosa;
  if (carga.ativo && cargaDesde) carga.ms = SDL_GetTicks() - cargaDesde;
  *estado = carga;
  pthread_mutex_unlock(&cargaTrava);
  pthread_mutex_lock(&maniTrava);
  estado->addonsProntos = estado->addonsTotal = 0;
  for (int i = 0; i < maniN; i++) if (mani[i].ativo) {
    estado->addonsTotal++;
    if (mani[i].pronto) { estado->addonsProntos++; estado->falhas += mani[i].erro; }
  }
  pthread_mutex_unlock(&maniTrava);
}

// --- manifest body cache ---------------------------------------------------
// maniPegar/lerManifesto take ownership of the body and release it. The cache keeps its
// OWN COPY (strdup) under maniTrava, independent of the lifetime of mani[], which is one
// cycle only. The two functions below run under maniTrava.
static int maniCacheAchar(const char *url, unsigned versao) {
  int i;
  for (i = 0; i < MANI_MAX; i++)
    if (maniCache[i].corpo && maniCache[i].versao == versao &&
        !strcmp(maniCache[i].url, url))
      return i;
  return -1;
}

// Puts `corpo` (already allocated) into the cache, associated with `url` + `versao`. If the
// cache is full, reuses the oldest entry (a different version, or the first one with a
// body). Returns 1 if it stored it. Does not duplicate `corpo`: takes ownership of it.
static int maniCacheColocar(const char *url, unsigned versao, char *corpo) {
  int i, alvo = -1;
  if (!corpo) return 0;
  for (i = 0; i < MANI_MAX; i++) {
    if (!maniCache[i].corpo) { alvo = i; break; }
    // Entrada com versao diferente e stale: reutiliza.
    if (maniCache[i].corpo && maniCache[i].versao != versao) { alvo = i; break; }
  }
  if (alvo < 0) alvo = 0;   // todas vivas: sobrescreve a primeira (LRU simples)
  free(maniCache[alvo].corpo);
  maniCache[alvo].corpo = corpo;
  maniCache[alvo].versao = versao;
  snprintf(maniCache[alvo].url, sizeof maniCache[alvo].url, "%s", url);
  return 1;
}

// PUBLIC API (descoberta.h): unification with the addons.c probe. Same table, same lock;
// only the copy that comes out or goes in changes owner.
char *desc_manifesto_cache_obter(const char *url, unsigned versao) {
  char *copia = NULL;
  int i;
  pthread_mutex_lock(&maniTrava);
  i = maniCacheAchar(url, versao);
  if (i >= 0) {
    size_t n = strlen(maniCache[i].corpo);
    copia = malloc(n + 1);
    if (copia) memcpy(copia, maniCache[i].corpo, n + 1);
  }
  pthread_mutex_unlock(&maniTrava);
  return copia;
}

void desc_manifesto_cache_guardar(const char *url, unsigned versao, const char *corpo) {
  size_t n;
  char *copia;
  if (!corpo || !*corpo) return;
  n = strlen(corpo);
  if (n >= MANI_CACHE_BYTES) return;   // same memory ceiling as the inner loop
  copia = malloc(n + 1);
  if (!copia) return;
  memcpy(copia, corpo, n + 1);
  pthread_mutex_lock(&maniTrava);
  maniCacheColocar(url, versao, copia);   // takes ownership of the copy, not of the `corpo` received
  pthread_mutex_unlock(&maniTrava);
}

// Frees the whole cache. Called on logout (desc_esquecer) so nothing leaks between accounts.
static void maniCacheLimpar(void) {
  int i;
  pthread_mutex_lock(&maniTrava);
  for (i = 0; i < MANI_MAX; i++) {
    free(maniCache[i].corpo);
    maniCache[i].corpo = NULL;
    maniCache[i].url[0] = 0;
    maniCache[i].versao = 0;
  }
  pthread_mutex_unlock(&maniTrava);
}

static void *fioManifesto(void *u) {
  unsigned minha = (unsigned)(uintptr_t)u;
  for (;;) {
    int meu;
    char *corpo;
    char url[NV_ADDON_PEDIDO_MAX];
    char base[NV_ADDON_URL_MAX];
    unsigned versao;
    NvPerfilSessao sessao;
    pthread_mutex_lock(&maniTrava);
    if (minha == maniGeracao)
      while (maniProx < maniN && mani[maniProx].pronto) maniProx++;
    if (minha != maniGeracao || maniProx >= maniN) {
      pthread_mutex_unlock(&maniTrava); return NULL;
    }
    meu = maniProx++;
    snprintf(url, sizeof url, "%s", mani[meu].url);
    snprintf(base, sizeof base, "%s", mani[meu].base);
    versao = maniVersao; sessao = maniSessao;
    pthread_mutex_unlock(&maniTrava);
    corpo = rede_baixar(url, 20);
    // Collections need only the identity. Do not wait for the CW or the home catalog reader to
    // resolve the addon that already answered. The call stays outside maniTrava (the probe uses
    // the order addonTrava -> maniTrava).
    int aplicada = addons_identidade_recebida(base, versao, sessao, corpo);
    pthread_mutex_lock(&maniTrava);
    if (minha != maniGeracao) {
      pthread_mutex_unlock(&maniTrava); free(corpo); return NULL;
    }
    if (!aplicada) {
      // This generation belongs to a replaced list/session. Wake every
      // waiter, including slots that no worker has started, without publishing.
      for (int i = 0; i < maniN; i++) if (!mani[i].pronto) {
        mani[i].erro = 1; mani[i].pronto = 1;
      }
      pthread_cond_broadcast(&maniCond);
      pthread_mutex_unlock(&maniTrava); free(corpo); return NULL;
    }
    // STORES IN THE CACHE an own copy, if the body fits in the memory ceiling. The copy lives
    // as long as the list version does not change; the original body is consumed by
    // maniPegar/lerManifesto and released by them.
    if (corpo) {
      size_t n = strlen(corpo);
      if (n < MANI_CACHE_BYTES) {
        char *copia = malloc(n + 1);
        if (copia) { memcpy(copia, corpo, n + 1); maniCacheColocar(url, versao, copia); }
      }
    }
    if (mani[meu].largado && corpo) {
      // It arrived after the assembly went on without it, so nobody consumes it in this cycle.
      // It stays in the cache for the next one. If no cycle is in the air, it requests one
      // (silent) so the addon enters now and not only in 5 min.
      free(corpo);
      corpo = NULL;
      mani[meu].pronto = 1;
      pthread_cond_broadcast(&maniCond);
      pthread_mutex_unlock(&maniTrava);
      printf("[desc] manifesto lento chegou depois da montagem seguir sem ele; fica para a proxima volta\n");
      fflush(stdout);
      if (!buscando) desc_repetir_silencioso();
      continue;
    }
    mani[meu].corpo = corpo;
    mani[meu].erro = !corpo;
    mani[meu].pronto = 1;
    pthread_cond_broadcast(&maniCond);
    pthread_mutex_unlock(&maniTrava);
  }
}

// Drops the download of all manifests. Returns at once.
static void maniLargar(void) {
  int nAd = addons_n(), i, criados = 0;
  unsigned versao = addons_versao();
  NvPerfilSessao sessao = descSessao();
  pthread_t fios[MANI_FIOS];
  pthread_mutex_lock(&maniTrava);
  addons_lista_travar();
  nAd = addons_n();
  versao = addons_versao();
  // Leftover of the previous cycle (nobody asked for it, addon swapped midway): it must not
  // become a leak, nor be delivered as if it belonged to this cycle.
  for (i = 0; i < maniN; i++) { free(mani[i].corpo); mani[i].corpo = NULL; }
  maniN = 0;
  for (int pass = 0; pass < 2; pass++)
  for (int ad = 0; ad < nAd && maniN < MANI_MAX; ad++) {
    if (!!addons_ativo(ad) != (pass == 0)) continue;
    i = maniN++;
    mani[i].ativo = addons_ativo(ad);
    snprintf(mani[i].base, sizeof mani[i].base, "%s", addons_base(ad));
    int cache;
    nv_addon_url(mani[i].url, sizeof mani[i].url, mani[i].base, "/manifest.json");
    mani[i].pronto = 0; mani[i].erro = 0;
    // CACHE HIT: this addon's manifest was already downloaded in a cycle with the SAME list
    // version (list unchanged). Reuses it with no network. The cache copy is strdup'd into
    // mani[i].corpo; the cache keeps its own and lives for the next cycle. maniPegar/lerManifesto
    // will free the copy that leaves here, not the cache one.
    cache = maniCacheAchar(mani[i].url, versao);
    if (cache >= 0) {
      size_t n = strlen(maniCache[cache].corpo);
      char *copia = malloc(n + 1);
      if (copia) {
        memcpy(copia, maniCache[cache].corpo, n + 1);
        mani[i].corpo = copia;
        mani[i].pronto = 1;
      }
    }
  }
  addons_lista_destravar();
  maniProx = 0;
  maniGeracao++;
  maniVersao = versao; maniSessao = sessao;
  maniLargadaMs = descAgoraMs();
  for (i = 0; i < maniN; i++) mani[i].largado = 0;
  // Nobody else waits for a `pronto` that the previous cycle left pending.
  pthread_cond_broadcast(&maniCond);
  int pendentes = 0;
  for (i = 0; i < maniN; i++) if (!mani[i].pronto) pendentes++;
  { unsigned g = maniGeracao;
    pthread_mutex_unlock(&maniTrava);
  // Cache hits have no download worker. Publish their identities from an
  // owned copy too, without lending a body that maniPegar can consume/free.
  for (i = 0; i < MANI_MAX; i++) {
    char base[NV_ADDON_URL_MAX], *copia = NULL;
    pthread_mutex_lock(&maniTrava);
    if (g == maniGeracao && i < maniN && mani[i].corpo) {
      snprintf(base, sizeof base, "%s", mani[i].base);
      copia = strdup(mani[i].corpo);
    }
    pthread_mutex_unlock(&maniTrava);
    if (copia) {
      addons_identidade_recebida(base, versao, sessao, copia);
      free(copia);
    }
  }
  if (maniN < 1) return;
  // Only starts threads for the slots that did NOT come from the cache. The others are already
  // ready, and maniPegar delivers them at once.
  for (i = 0; i < MANI_FIOS && i < pendentes; i++) {
    if (pthread_create(&fios[criados], NULL, fioManifesto,
                       (void *)(uintptr_t)g) == 0) {
      pthread_detach(fios[criados]);
      criados++;
    }
  }
  // With no thread at all the body stays NULL and `pronto` stays 0: maniPegar notices that
  // nobody is downloading and downloads on its own thread, as it always did.
  if (!criados && pendentes > 0) {
    pthread_mutex_lock(&maniTrava);
    maniN = 0;
    pthread_cond_broadcast(&maniCond);
    pthread_mutex_unlock(&maniTrava);
  }
  }   // fecha o bloco `{ unsigned g = maniGeracao;`
}

// The body of the manifest of `url`, waiting for the download released by maniLargar if it
// is still in progress. Ownership passes to the caller.
static char *maniPegar(const char *url, int esperar, int *tentado) {
  int i;
  *tentado = 0;
  char *corpo = NULL;
  pthread_mutex_lock(&maniTrava);
  // A body is owned by the request context captured at launch, even when a
  // new list happens to keep the same URL. Never relabel it with a new version.
  if (maniVersao != addons_versao() || maniSessao != descSessao()) {
    pthread_mutex_unlock(&maniTrava);
    return NULL;
  }
  for (i = 0; i < maniN; i++) if (!strcmp(mani[i].url, url)) break;
  if (i < maniN) {
    unsigned g = maniGeracao;
    // The wait also ends when the cycle turns over: in that case the body here serves nobody
    // any more, and the caller downloads on its own.
    // The wait is in slices of 10 ms (portable, without an absolute pthread clock) until the
    // deadline of MANI_ESPERA_MS from the start, with the minimum slack from now for those who
    // arrive late (Trakt usually takes longer than that).
    { unsigned long long prazo = maniLargadaMs + MANI_ESPERA_MS,
                         minimo = descAgoraMs() + MANI_ESPERA_FOLGA_MS;
      if (prazo < minimo) prazo = minimo;
      while (esperar && !mani[i].pronto && g == maniGeracao) {
        if (descAgoraMs() >= prazo) {
          mani[i].largado = 1;
          printf("[desc] manifesto lento: %s; a montagem segue sem ele (%llu ms desde a largada)\n",
                 url, (unsigned long long)(descAgoraMs() - maniLargadaMs));
          fflush(stdout);
          break;
        }
        pthread_mutex_unlock(&maniTrava);
        SDL_Delay(10);
        pthread_mutex_lock(&maniTrava);
      } }
    if (g == maniGeracao) {
      *tentado = 1;
      if (mani[i].pronto) { corpo = mani[i].corpo; mani[i].corpo = NULL; }
    }
  }
  pthread_mutex_unlock(&maniTrava);
  return corpo;
}

// Completed failure is a result, not a cache miss requiring another timeout.
// Disabled add-ons may finish probing in the background; Home never waits.
static char *maniObter(const char *url, int ativo) {
  int tentado;
  char *corpo = maniPegar(url, ativo, &tentado);
  if (!corpo && ativo && !tentado) corpo = rede_baixar(url, 20);
  return corpo;
}

static int maniIdentidadePendente(const char *url, unsigned versao, NvPerfilSessao sessao) {
  int pendente = 0;
  pthread_mutex_lock(&maniTrava);
  if (maniVersao == versao && maniSessao == sessao)
    for (int i = 0; i < maniN; i++) if (!strcmp(mani[i].url, url)) {
      pendente = !mani[i].pronto;
      break;
    }
  pthread_mutex_unlock(&maniTrava);
  return pendente;
}

// A SEARCH CATALOG CANNOT BECOME A ROW.
//
// The Stremio protocol marks in each `extra` whether it is required:
//   "extra":[{"name":"search","isRequired":true}]
// A catalog that REQUIRES `search` answers empty to the request without a term that the
// home makes, and the home has no term to give. Nothing here read that field, so these
// catalogs became rows, used up a slot of the ceiling, and came back empty EVERY TIME, the
// same ones. Measured on the LG, in every session, with one of them even having won the
// addon's "guaranteed slot":
//   [desc] vaga garantida: AIOStreams entra em 11 (Debridio TMDB - Search - Filme)
//   [desc] catalogo vazio: Debridio TMDB - Search - Filme
// It is part of the "some rows were not showing no matter what" of #42. They keep serving
// SEARCH, which is what they exist for; they just stop pretending to be a row.
//
// ONLY `search`, AND THIS IS A CORRECTION OF MY OWN EARLIER RULE. The first version cut ANY
// required extra, and MEASURED on the LG that knocked out 247 of the 286 catalogs: a real
// addon declares `{"name":"genre","isRequired":true}` and still answers the query with no
// genre at all. "Christian Bale - Filme" was one of those: it came with 12 titles in the log
// of the earlier session and disappeared from the home. Declaring it required is NOT the
// same as refusing without the parameter. The only requirement the app knows it cannot
// satisfy is the search term, because that only exists when someone types.
//
// Walks the `extra` objects in this catalog's range. `extraSupported` (the old format) is a
// list of STRINGS, with no requirement at all.
static int exigeBusca(const char *p, const char *f) {
  const char *ex = strstr(p, "\"extra\"");
  const char *o;
  char required[512] = "";
  js_bruto(p, f, "extraRequired", required, sizeof required);
  if (strstr(required, "\"search\"") || strstr(required, "\"calendarVideosIds\"") ||
      strstr(required, "\"lastVideosIds\"")) return 1;
  if (!ex || ex >= f) return 0;
  o = strchr(ex, '[');
  if (!o || o >= f) return 0;
  for (o = strchr(o, '{'); o && o < f; o = strchr(o + 1, '{')) {
    const char *fo = strchr(o, '}');
    const char *req, *nome;
    if (!fo || fo > f) break;
    req = strstr(o, "\"isRequired\"");
    if (req && req < fo) {
      // Accepts `true` and `"true"`: there is a manifest that writes the boolean as text, and
      // refusing only the first would leave the defect standing for it.
      const char *v = req + 12;
      while (*v && (*v == ':' || *v == ' ' || *v == '"')) v++;
      if (!strncmp(v, "true", 4)) {
        // The `name` of THIS extra, not any "search" in the range: a catalog with a required `genre`
        // and an optional `search` remains a row.
        nome = strstr(o, "\"name\"");
        if (nome && nome < fo) {
          const char *w = nome + 6;
          while (*w && (*w == ':' || *w == ' ' || *w == '"')) w++;
          if (!strncmp(w, "search", 6)) return 1;
          // Cinemeta "Calendar videos" / "Last videos": they require the person's library series list,
          // which the home does not send. Without it they come back empty.
          if (!strncmp(w, "calendarVideosIds", 17) || !strncmp(w, "lastVideosIds", 13)) return 1;
        }
      }
    }
  }
  return 0;
}

static int aceitaSkip(const char *p, const char *f) {
  const char *ex = js_array(p, f, "extra");
  for (; ex && ex < f; ex = js_prox(js_fim(ex))) {
    char nome[32] = "";
    if (*ex == '{') js_texto_raiz_em(ex, js_fim(ex), "name", nome, sizeof nome);
    else js_cadeia(ex, nome, sizeof nome);
    if (!strcmp(nome, "skip")) return 1;
  }
  ex = js_array(p, f, "extraSupported");
  for (; ex && ex < f; ex = js_prox(js_fim(ex))) {
    char nome[32] = "";
    if (*ex == '"' && js_cadeia(ex, nome, sizeof nome) && !strcmp(nome, "skip")) return 1;
  }
  return 0;
}

// DECLARED CATALOG NAMES, by (base, type, id): issue #76. The account's collection may come
// WITHOUT the source title (the Xperience export sends only addonId/type/catalogId), and the
// collection page showed "mdblist.13914 · Movies" on the tab. The manifest has the name; it
// passes through here on every discovery cycle, so it is kept for whoever asks. A ring of
// 512: Xperience alone declares 605, but those the quota lets through are the ones the
// account can cite, and the ring rotates instead of refusing.
#define NOMECAT_MAX 512
// `base` here is only IDENTITY (it never becomes a request) and stays at 300: 512 entries
// with NV_ADDON_URL_MAX would cost ~900 KB. That is why the comparison is by PREFIX
// (nomeCatBase): with strcmp, the cut base of an addon with a long URL never matched the
// full one, and its catalog name was never found (#201).
static struct { char base[300], tipo[8], id[96], nome[96], extras[768]; } nomeCat[NOMECAT_MAX];
#define nomeCatBase(i, b) (!strncmp(nomeCat[i].base, (b), sizeof nomeCat[i].base - 1))
static int nNomeCat, nomeCatProx;
static pthread_mutex_t nomeCatTrava = PTHREAD_MUTEX_INITIALIZER;
// Required defaults belong to the manifest, not to an addon's hostname.
static void registrarExtrasCatalogo(const char *base, const char *tipo, const char *id,
                                    const char *p, const char *f) {
  char extras[768] = "";
  for (const char *ex = js_array(p, f, "extra"); ex; ex = js_prox(js_fim(ex))) {
    const char *end = js_fim(ex);
    char name[64] = "", value[128] = "", encoded[384];
    if (*ex != '{' || !js_texto_raiz_em(ex, end, "name", name, sizeof name)) continue;
    char req[16] = "";
    js_bruto(ex, end, "isRequired", req, sizeof req);
    int required = !strcmp(req, "true") || !strcmp(req, "\"true\"");
    char legacy[512] = "", key[68];
    js_bruto(p, f, "extraRequired", legacy, sizeof legacy);
    snprintf(key, sizeof key, "\"%s\"", name);
    if (strstr(legacy, key)) required = 1;
    if (!required || !strcmp(name, "search")) continue;
    const char *option = js_array(ex, end, "options");
    if (!strcmp(name, "skip")) snprintf(value, sizeof value, "0");
    else if (!option || !js_cadeia(option, value, sizeof value)) continue;
    // Encode the entire value: '&' and '/' must not become extra separators.
    size_t z = 0;
    for (const unsigned char *c = (const unsigned char *)value; *c; c++) {
      if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
          (*c >= '0' && *c <= '9') || strchr("-._~", *c)) encoded[z++] = *c;
      else { snprintf(encoded + z, 4, "%%%02X", *c); z += 3; }
    }
    encoded[z] = 0;
    size_t used = strlen(extras);
    if (used + strlen(name) + z + 3 >= sizeof extras) continue;
    snprintf(extras + used, sizeof extras - used, "%s%s=%s", used ? "&" : "", name, encoded);
  }
  // Legacy manifests may require skip without declaring an extra object.
  char legacy[512] = "";
  js_bruto(p, f, "extraRequired", legacy, sizeof legacy);
  if (strstr(legacy, "\"skip\"") && !strstr(extras, "skip=") && strlen(extras) + 8 < sizeof extras)
    strcat(extras, extras[0] ? "&skip=0" : "skip=0");
  pthread_mutex_lock(&nomeCatTrava);
  for (int i = 0; i < nNomeCat; i++)
    if (nomeCatBase(i, base) && !strcmp(nomeCat[i].tipo, tipo) && !strcmp(nomeCat[i].id, id)) {
      snprintf(nomeCat[i].extras, sizeof nomeCat[i].extras, "%s", extras); break;
    }
  pthread_mutex_unlock(&nomeCatTrava);
}
static void catalogoExtras(const char *base, const char *tipo, const char *id,
                           const char *extra, char *saida, size_t n) {
  char defaults[768] = "";
  snprintf(saida, n, "%s", extra ? extra : "");
  pthread_mutex_lock(&nomeCatTrava);
  for (int i = 0; i < nNomeCat; i++)
    if (nomeCatBase(i, base) && !strcmp(nomeCat[i].tipo, tipo) && !strcmp(nomeCat[i].id, id)) {
      snprintf(defaults, sizeof defaults, "%s", nomeCat[i].extras); break;
    }
  pthread_mutex_unlock(&nomeCatTrava);
  char *save = NULL;
  for (char *v = strtok_r(defaults, "&", &save); v; v = strtok_r(NULL, "&", &save)) {
    const char *eq = strchr(v, '=');
    int supplied = 0;
    if (!eq) continue;
    size_t key = (size_t)(eq - v) + 1;
    for (const char *e = extra; e && *e; e = strchr(e, '&')) {
      if (*e == '&') e++;
      if (!strncmp(e, v, key)) { supplied = 1; break; }
    }
    size_t used = strlen(saida);
    if (!supplied && used + strlen(v) + 2 < n)
      snprintf(saida + used, n - used, "%s%s", used ? "&" : "", v);
  }
}
static void registrarNomeCatalogo(const char *base, const char *tipo, const char *id, const char *nome) {
  int i;
  if (!base || !nome || !nome[0]) return;
  pthread_mutex_lock(&nomeCatTrava);
  for (i = 0; i < nNomeCat; i++)
    if (nomeCatBase(i, base) && !strcmp(nomeCat[i].tipo, tipo) && !strcmp(nomeCat[i].id, id)) break;
  if (i == nNomeCat) { i = nomeCatProx; nomeCatProx = (nomeCatProx + 1) % NOMECAT_MAX; if (nNomeCat < NOMECAT_MAX) nNomeCat++; }
  nomeCat[i].extras[0] = 0;
  snprintf(nomeCat[i].base, sizeof nomeCat[i].base, "%s", base);
  snprintf(nomeCat[i].tipo, sizeof nomeCat[i].tipo, "%s", tipo);
  snprintf(nomeCat[i].id, sizeof nomeCat[i].id, "%s", id);
  snprintf(nomeCat[i].nome, sizeof nomeCat[i].nome, "%s", nome);
  pthread_mutex_unlock(&nomeCatTrava);
}
const char *desc_nome_catalogo(const char *base, const char *tipo, const char *id) {
  static char saida[96];
  int i;
  saida[0] = 0;
  if (!base || !base[0] || !tipo || !id) return saida;
  pthread_mutex_lock(&nomeCatTrava);
  for (i = 0; i < nNomeCat; i++)
    if (nomeCatBase(i, base) && !strcmp(nomeCat[i].tipo, tipo) && !strcmp(nomeCat[i].id, id)) {
      snprintf(saida, sizeof saida, "%s", nomeCat[i].nome); break; }
  // WITHOUT THE EXACT BASE (Netflix folder, 01/10: the tab showed "streaming_netflix_movies"):
  // the base the account records in the source may not be the installed addon's byte for
  // byte (another configuration on the path, a slash at the end). The 1.6.5 log shows exactly
  // that: the streaming_netflix_movies catalog of the installed addon does not match the
  // folder's source (col_diagnostico level 1/2, never 3). It falls back to (type, id), which
  // is valid only when ALL the addons that declare that pair give the same name. Two different
  // names and there is no way to choose, so it stays empty.
  if (!saida[0]) {
    int achou = 0;
    for (i = 0; i < nNomeCat; i++)
      if (!strcmp(nomeCat[i].tipo, tipo) && !strcmp(nomeCat[i].id, id) && nomeCat[i].nome[0]) {
        if (!achou) { snprintf(saida, sizeof saida, "%s", nomeCat[i].nome); achou = 1; }
        else if (strcmp(saida, nomeCat[i].nome)) { saida[0] = 0; break; }
      }
  }
  pthread_mutex_unlock(&nomeCatTrava);
  return saida;
}

// --- WHICH CATALOGS THE QUOTA READS (issue #126) -----------------------------
//
// The per-addon quota (montar, "COTA POR ADDON") lets each addon declare up to N
// catalogs, and up to 1.4.5 the N were the FIRST ones in the manifest. The report's
// Ultra MAX declares 174 and the quota was 32: "[desc] Ultra MAX: 32 catalogo(s)
// declarado(s) (cota 32, manifesto tem 174, 142 de fora por cota)". The catalog the
// person wanted was among the 142, and nothing they did on the TV or in the account
// brought it up: the home's row limit never even saw it, and the Home Rows screen did
// not list it to be chosen.
//
// NOW THE QUOTA CHOOSES, in the order in which the app itself assembles the home (the
// pure rule is in cotacat.c, with its own test; here only the level is stated):
//   0. chosen ON THE TV (fileiras.c: on and on the home, or queued);
//   1. in the ACCOUNT's catalog order (catordem.c), at its position;
//   2. in the order of the old local file (fileiras.txt, prefOrdem);
//   3. the rest, in manifest order: the earlier behavior;
//   4. off (under any of the choices, or swallowed by a visible collection): it does not
//      become a row in any way, so it only gets a slot that is left over.
// Memory stays the same (the Decl vector is the same, with the same ceiling); the cost is
// a second scan of the manifest, with no network.
static int prioCatalogo(const char *chave, const char *desativar,
                        const char *base, const char *tipo, const char *id,
                        int *pos) {
  int k, n;
  *pos = 0;
  if ((dentroDeColecaoVisivelBase(base, tipo, id) && !fil_adicionada_na_tv(chave)) || fil_oculta(chave) ||
      (catordem_oculta(chave, desativar) && !fil_adicionada_na_tv(chave)))
    return COTA_DESLIGADO;
  for (k = 0; k < nPrefOff; k++)
    if (!strcmp(prefOff[k], chave) || !strcmp(prefOff[k], desativar))
      return COTA_DESLIGADO;
  if ((k = fil_escolhida(chave)) >= 0) { *pos = k; return COTA_ESCOLHIDO_TV; }
  n = catordem_n();
  for (k = 0; k < n; k++)
    if (!strcmp(catordem_chave(k), chave)) { *pos = k; return COTA_ORDEM_CONTA; }
  for (k = 0; k < nPrefOrdem; k++)
    if (!strcmp(prefOrdem[k], chave)) { *pos = k; return COTA_ORDEM_LOCAL; }
  return COTA_MANIFESTO;
}

// The catalogs the quota left out in THIS cycle, so that montar() registers them in
// fileiras.c AFTER the candidates (fil_registrar_se_couber). If they went in first, in a
// new list they would take the first enabled positions, and the home of the following
// cycle would be built from them. Only the discovery thread touches this.
typedef struct { char chave[192], titulo[96], addon[64], tipo[8]; } ForaCota;
static ForaCota *foraCota;
static int nForaCota, capForaCota;
static void foraCotaGuardar(const Decl *d) {
  if (nForaCota >= capForaCota) {
    int cap = capForaCota ? capForaCota * 2 : 64;
    ForaCota *novo;
    if (cap > FIL_MAX) cap = FIL_MAX;
    if (nForaCota >= cap) return;          // a tabela de fileiras nem caberia
    novo = (ForaCota *)realloc(foraCota, sizeof *foraCota * (size_t)cap);
    if (!novo) return;
    foraCota = novo; capForaCota = cap;
  }
  snprintf(foraCota[nForaCota].chave, sizeof foraCota[nForaCota].chave, "%s", d->chave);
  snprintf(foraCota[nForaCota].titulo, sizeof foraCota[nForaCota].titulo, "%s", d->titulo);
  snprintf(foraCota[nForaCota].addon, sizeof foraCota[nForaCota].addon, "%s", d->nomeAddon);
  snprintf(foraCota[nForaCota].tipo, sizeof foraCota[nForaCota].tipo, "%s", d->tipo);
  nForaCota++;
}
static void foraCotaSoltar(void) {
  free(foraCota); foraCota = NULL; nForaCota = capForaCota = 0;
}

// FIRST SCAN: decides only. It returns a vector of 0/1 per ELIGIBLE catalog (valid
// type+id, and not requiring search), in manifest order, saying which ones the quota
// reads, or NULL when all of them fit (the common case, with no extra cost beyond the
// count) or when memory ran out (the old rule applies).
static char *escolherPelaCota(const char *corpo, const char *fim,
                              const char *addonId, const char *base, int max,
                              int *nElegiveis, int *promovidos) {
  const char *p = js_array(corpo, fim, "catalogs");
  CotaPrio *pr = NULL;
  int n = 0, cap = 0;
  char *escolhido;
  if (promovidos) *promovidos = 0;
  while (p) {
    const char *f = js_fim(p);
    char tipo[8] = "", id[96] = "", nome[96] = "", chave[192], desativar[352];
    js_texto_raiz_em(p, f, "type", tipo, sizeof tipo);
    js_texto_raiz_em(p, f, "id", id, sizeof id);
    js_texto_raiz_em(p, f, "name", nome, sizeof nome);
    if (tipo[0] && id[0] && !exigeBusca(p, f)) {
      if (n >= cap) {
        CotaPrio *novo;
        cap = cap ? cap * 2 : 64;
        novo = (CotaPrio *)realloc(pr, sizeof *pr * (size_t)cap);
        if (!novo) { free(pr); return NULL; }
        pr = novo;
      }
      // The SAME two keys that lerManifesto builds for the Decl.
      addons_catalogo_chave(addonId, base, tipo, id, chave, sizeof chave);
      snprintf(desativar, sizeof desativar, "%s_%s_%s_%s", base, tipo, id, nome);
      pr[n].nivel = prioCatalogo(chave, desativar, base, tipo, id, &pr[n].pos);
      n++;
    }
    p = js_prox(f);
  }
  *nElegiveis = n;
  if (n <= max) { free(pr); return NULL; }
  escolhido = (char *)malloc((size_t)n);
  if (escolhido) {
    int k = cota_escolher(pr, n, max, escolhido);
    if (promovidos) *promovidos = k;
  }
  free(pr);
  return escolhido;
}

// The version of the addon list with which the cycle read the manifests (see the ghost
// pruning in montar()). Only the discovery thread touches this.
static unsigned versaoManifestos;
// #392: whose list it was, and which row profile was valid when the cycle read it.
static FilPassada passadaVolta;

// Search-only catalogs, added up in the cycle: they no longer enter the Decl vector (they
// spend no quota), and the log line that counted them remains.
static int nSoBuscaVolta;

// Manifests of an ENABLED addon that did not answer in this cycle. With any of them, the
// snapshot is not saved: that addon's keys do not exist in this cycle, and a snapshot
// without them would put them behind all the others from then on.
static int nManiFalhouVolta;

// `ativo` = 0 for an addon DISABLED in the account: the ready manifest is read without
// waiting (addons_manifesto_lido learns the id, which the row pruning and the account's
// collections need), and the catalog names stay registered, but no catalog becomes a row
// candidate: it is "out of quota" or becomes a search target. Until the
// `addons_tem_catalogo(i)` guard (see the quota loop, in montar()) was in place, this was
// the effect, by table. Without it, Pluto TV, Minha TV, FrostView and Fenix TV, which are
// off in the owner's account, earned a row and even a guaranteed slot in the home of the C9
// (24/09), and their source stayed out of the queries. Off is off in both places.
static int lerManifesto(int iAddon, const char *base, Decl *saida, int max,
                         int ativo, int *totalReal, int *promovidos, unsigned versao) {
  char url[NV_ADDON_PEDIDO_MAX], addonId[96] = "", nome[96], tipo[8], id[96];
  char origem[NV_ADDON_URL_MAX];
  char *corpo, *escolhido;
  const char *p, *fim;
  int n = 0, total = 0, e = 0, nEleg = 0;
  if (totalReal) *totalReal = 0;
  if (promovidos) *promovidos = 0;
  snprintf(origem, sizeof origem, "%s", base);
  base = origem;
  // Already dispatched in parallel at the start of montar(); it only falls back to the
  // network here when this addon was not in the list at that moment.
  corpo = descPedidoCoube(base, nv_addon_url(url, sizeof url, base, "/manifest.json"), sizeof url)
          ? maniObter(url, ativo) : NULL;
  // Covers the synchronous fallback too. A round that stopped waiting has
  // not failed the still-running download; its worker publishes the outcome.
  if ((corpo || !maniIdentidadePendente(url, versao, descSessao())) &&
      !addons_identidade_recebida(base, versao, descSessao(), corpo)) {
    free(corpo); return 0;
  }
  if (!corpo) {
    // Without this line the log said "0 catalogo(s) declarado(s)", the same as for an addon
    // that only has streams.
    if (ativo) {
      nManiFalhouVolta++;
      printf("[desc]   %s: manifesto sem resposta nesta volta\n", addons_nome(iAddon));
    }
    return 0;
  }
  fim = corpo + strlen(corpo);
  // THE SAME BODY SERVES BOTH READERS. See addons_manifesto_lido: without this line the
  // addon's id and capabilities were only learned by whoever opened the addons screen in
  // Settings, and without the id no account collection could find the addon's own URL
  // (issue #10).
  if (!addons_manifesto_recebido(base, versao, descSessao(), corpo)) {
    free(corpo); return 0;
  }
  // ROOT KEY: a manifest has an "id" also inside catalogs[] and behaviorHints, and there are
  // addons that write "catalogs" before "id". The raw read would bring the id of a CATALOG as
  // if it were the addon's. See js_texto_raiz.
  js_texto_raiz(corpo, "id", addonId, sizeof addonId);
  escolhido = ativo ? escolherPelaCota(corpo, fim, addonId, base, max, &nEleg, promovidos)
                   : NULL;
  if (!ativo && promovidos) *promovidos = 0;
  p = js_array(corpo, fim, "catalogs");
  // No `n < max` in the condition: the row vector may fill up, but the scan goes on to the end
  // of the manifest, because the SEARCH catalogs tend to be at its end (Xperience puts its own
  // at 603/604 of 605). What stops the writing is the `if (n < max)` inside.
  while (p) {
    const char *f = js_fim(p);
    tipo[0] = id[0] = nome[0] = 0;
    // Nested extra fields cannot define the catalog's request identity.
    js_texto_raiz_em(p, f, "type", tipo, sizeof tipo);
    js_texto_raiz_em(p, f, "id",   id,   sizeof id);
    // OBJECT ROOT, not the first occurrence in the range. Bingecat writes
    // `extra: [{name:"skip"}, {name:"genre"}, ...]` BEFORE `name`, and js_texto returned the name
    // of the first extra: its rows appeared as "Skip - Filme", "Genre - Série" and
    // "Search - Filme" in Settings and in the log. It was this label, and not the manifest, that
    // made issue #24 look like a case of "catalog that requires a parameter": "Search - Movie"
    // was an ordinary catalog whose first extra was called search. Same trap already described
    // for the addon's "id" (js_texto_raiz), one level down.
    js_texto_raiz_em(p, f, "name", nome, sizeof nome);
    // Without a type or an id the catalog URL cannot be built; and a catalog that does not
    // answer is worse than one row fewer.
    if (tipo[0] && id[0]) {
      Decl local, *d;
      int exige = exigeBusca(p, f), guardar = 0;
      registrarNomeCatalogo(base, tipo, id, nome);
      registrarExtrasCatalogo(base, tipo, id, p, f);
      if (!ativo) { p = js_prox(f); continue; }
      // WHO THE QUOTA READS comes out of escolherPelaCota. Without a choice (all of them fit, or
      // memory ran out) the old rule applies: the first ones, until full. A catalog that requires
      // search never enters: it is removed right after, in montar(), and up to 1.4.5 it occupied
      // a quota slot until then.
      if (exige) nSoBuscaVolta++;
      else {
        guardar = (escolhido && e < nEleg) ? escolhido[e] : (n < max);
        if (n >= max) guardar = 0;
        e++;
        total++;
      }
      // Outside the vector: it uses a draft Decl only to decide and register the search.
      d = guardar ? &saida[n] : &local;
      memset(d, 0, sizeof *d);
      snprintf(d->base, sizeof d->base, "%s", base);
      // SEARCH: it looks for "search" inside the `extra`/`extraSupported` block OF THIS catalog
      // (the range [p,f) is its object, so it does not leak into the neighbor).
      //
      // Movies and series only. Akashi declares search on `event` and `channel` too, and
      // AIOStreams on `collections`: types this app has no screen to show. Querying them would be
      // traffic that turns into nothing.
      { const char *ex = strstr(p, "\"extra\"");
        if (!ex || ex >= f) ex = strstr(p, "\"extraSupported\"");
        if (ex && ex < f) {
          const char *sc = strstr(ex, "\"search\"");
          if (sc && sc < f) d->buscavel = 1;
        }
        // CHANNEL IS SEARCHABLE TOO. What stays out is `event` and `collections`, which have no
        // screen. Channel has one: the card opens the title page, and the stream request already
        // goes out with the right type (addons_buscar_streams preserves `tipo`), so searching
        // "ESPN" is a question this app knows how to answer.
        //
        // "anime" TOO (#176): AIOMetadata and the localized addons declare the anime search under
        // its own type, and without this the local name of an anime was never queried. The item
        // comes back with type "anime" and opens through the same uncertain-type path as the anime
        // rows of the home.
        if (strcmp(tipo, "movie") && strcmp(tipo, "series") && strcmp(tipo, "anime") &&
            !ehCanal(tipo))
          d->buscavel = 0;
        // Registers HERE, and not later by sweeping the Decl vector.
        //
        // Xperience declares 605 catalogs and puts its two SEARCH ones in the LAST two positions
        // (603 and 604). Any ceiling on the home's row vector (64, 256, whatever the number) cuts
        // exactly the catalogs that matter for search. The two subjects have no reason to share a
        // limit: there are 16 search targets against hundreds of rows.
        if (d->buscavel) {
          char rotulo[96], nomeAddon[96] = "";
          // Root of the MANIFEST: "name" also exists in each catalogs[], and there is a manifest that
          // writes catalogs before name (see addons.c).
          js_texto_raiz(corpo, "name", nomeAddon, sizeof nomeAddon);
          formatarTitulo(nome, tipo, rotulo, sizeof rotulo);
          desc_alvo_busca(base, tipo, id, rotulo,
                          nomeAddon[0] ? nomeAddon
                                       : (addonId[0] ? addonId : "addon"));
        } }
      d->exigeParam = exige;
      d->paginavel = aceitaSkip(p, f);
      snprintf(d->tipo, sizeof d->tipo, "%s", tipo);
      snprintf(d->id,   sizeof d->id,   "%s", id);
      addons_catalogo_chave(addonId, base, tipo, id, d->chave, sizeof d->chave);
      snprintf(d->desativar, sizeof d->desativar, "%s_%s_%s_%s", base, tipo, id, nome);
      formatarTitulo(nome, tipo, d->titulo, sizeof d->titulo);
      // The addon's readable name, for the "from <addon>" line under the title of the result
      // rows. The manifest has `name`; without it the id stays.
      { char an[96] = "";
        js_texto_raiz(corpo, "name", an, sizeof an);
        snprintf(d->nomeAddon, sizeof d->nomeAddon, "%s",
                 an[0] ? an : (addonId[0] ? addonId : "addon")); }
      if (guardar) n++;
      else if (!exige) foraCotaGuardar(d);
    }
    p = js_prox(f);
  }
  free(escolhido);
  free(corpo);
  if (totalReal) *totalReal = total;
  return n;
}

// --- CATALOG READING IN PARALLEL ---------------------------------------------
//
// There were up to 16 GETs in SERIES, with 25 s of timeout each. MEASURED on the Mac: 8.7 s
// between the first row appearing (4.0 s) and the catalog being complete (12.8 s), and on
// the TV it is worse. The requests are INDEPENDENT: nothing in lerCatalogo/deMeta touches
// shared state (the genre table is const), and rede_baixar already runs on three threads in
// the search.
//
// THE ORDER OF THE ROWS MUST BE PRESERVED: it comes from art/fileiras.txt and is the owner's
// preference. So the threads each write into THEIR bucket, and whoever assembles walks in
// order, waiting for bucket k to be ready. The result is the same order as before, with the
// time of the LONGEST request instead of the SUM.
#define CAT_FIOS 3
// HOW MANY ROWS A ROUND ASKS FOR, at most. The requests in flight are already only CAT_FIOS
// (3): a hundred rows never become a hundred GETs at once. But each TarefaCat carries the
// whole bucket (MAX_POR_FILEIRA CatItem, ~375 KB), and the round allocates them all at once.
// On the TVs the ceiling of 40 keeps this at ~15 MB; on Android, with unlimited rows (2.0.4),
// 200 rows would be 75 MB of buckets alone. Slicing into 24 makes the round cost at most
// ~9 MB, and the home keeps being published row by row. The order does not change, because
// the cursor is the same.
#ifdef NV_ANDROID
#define CAT_RODADA_MAX 24
#else
#define CAT_RODADA_MAX CAT_FIL_MAX   // on the TVs the ceiling already fits in one round: nothing changes
#endif
static int catRodadaTamanho(int alvo) {
  return alvo > CAT_RODADA_MAX ? CAT_RODADA_MAX : alvo;
}
int desc_catalogos_por_rodada(int alvo) { return catRodadaTamanho(alvo); }
int desc_catalogos_em_voo(void) { return CAT_FIOS; }

typedef struct {
  const Decl *d;        // only for whoever assembles; the thread reads the copies below
  char base[NV_ADDON_URL_MAX], tipo[8], id[96];
  CatItem itens[MAX_POR_FILEIRA];
  CatItem *extras;      // #366: optional raw tail, only for a deficient row
  CatItem *primeira;    // good answer kept while the supplement makes its network request
  int nPrimeira;
  int paginavel;
  int  n;
  int  respondeu;
  int  pronto;
  int  largada;         // quem monta desistiu de esperar (ver CAT_ESPERA_*)
  unsigned long long inicioMs;   // when a thread picked it up; 0 = in the queue
} TarefaCat;

// A ROUND HAS A SHARED OWNER: whoever assembles, and each thread. The last one to let go
// frees it. This is what lets the assembler carry on without pthread_join (with a catalog
// dropped for being slow, or a cycle condemned midway), and the thread finishes its request
// without writing into anyone's memory.
typedef struct {
  TarefaCat *t;
  int nT, prox, refs, fechada;
  unsigned long long inicioMs, ultimoProntoMs;
} RodadaCat;

// The filling reserves cannot occupy the slots of the other catalogs, nor of the private
// lists that the assembly adds at the end. The first block of up to 24 items keeps the
// earlier behavior; only the optional tail is reduced when CAT_MAX leaves no room.
static int homeVistosReserva(void) {
  int reserva = trakt_ativo() ? 2 * TRAKT_LISTA_MAX : 0;
  if (ajustes_salvos_no_simkl() && simkl_ativo()) reserva += 300;
  if (ajustes_fonte_biblioteca() == AJ_SALVOS_FLOPPY) reserva += 300;   // Casa (2026-12-12): same room as the Simkl list
  if (ajustes_jellyfin_ligado() && servidores_conectado()) reserva += SRV_ITENS_MAX;
  return reserva;
}
static int homeVistosLimitar(int got, int usados, int restantes, int reserva) {
  if (got <= MAX_POR_FILEIRA) return got;
  int cabe = CAT_MAX - usados - restantes * MAX_POR_FILEIRA - reserva;
  if (cabe < MAX_POR_FILEIRA) cabe = MAX_POR_FILEIRA;
  return got > cabe ? cabe : got;
}

// THE SLOW CATALOG'S CEILING. The two must hold together, with the round's queue already
// empty: CAT_ESPERA_SILENCIO_MS with NO catalog finishing, and this one in the air for
// CAT_ESPERA_MIN_MS. The first separates "the network is slow for everyone" (then everyone
// keeps arriving and nobody is dropped) from "only one is hanging". The second protects the
// catalog that only started late. The network timeout stays at 8 s (lerCatalogo); this is
// how long the HOME waits, not how long the request lives.
#ifndef CAT_ESPERA_SILENCIO_MS
#define CAT_ESPERA_SILENCIO_MS 2500
#endif
#ifndef CAT_ESPERA_MIN_MS
#define CAT_ESPERA_MIN_MS      4000
#endif

// Recovers the last good response of the same row. The published catalog may be the snapshot
// of the previous startup. Keeping the window by KEY stops a timeout from turning a partial
// response into a visual reordering. The copy is made before the next publication, while the
// indexes still point to the block currently drawn.
static int linhaAnterior(const char *chave, CatItem *saida, int max,
                         CatFileira *meta) {
  // The live catalogue can belong to a previous profile even while that
  // profile's add-on URL remains configured. Without the accepted snapshot
  // for the current owner/profile/config, none of its item bodies are safe to
  // reuse.
  if (!homeestado_contexto_valido() || !homeestado_tem_fileira(chave)) return 0;
  return cat_copiar_fileira(chave, saida, max, meta);
}

static int fileiraMontada(const CatFileira *v, int n, const char *chave) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(v[i].chave, chave)) return 1;
  return 0;
}

static int fileiraPodeSerPreservada(const CatFileira *f) {
  // Personal-server rows come only from the live Jellyfin snapshot: after a
  // sign-out, token expiry or profile switch they must vanish, not be
  // re-attached from the previous Home.
  return f && f->chave[0] && !servidores_chave_fileira(f->chave) && homeestado_contexto_valido() &&
         homeestado_tem_fileira(f->chave);
}

// Position in the snapshot. A key outside it goes to the END, stable. With the old rule
// (`anterior < 0 || (rank >= 0 && ...)`) a key without a position went ahead of all those
// with one: the catalog that came in the place of an empty one went to the top of the home
// (#195, tests/snapshot_falha.sh).
static int rankSnapshot(const char *chave) {
  int r = homeestado_ordem_fileira(chave);
  return r < 0 ? CAT_FIL_MAX + DECL_MAX : r;
}

static void ordenarPorSnapshot(CatFileira *fil, int n) {
  int i;
  if (!fil || n < 2 || !homeestado_contexto_valido()) return;
  for (i = 1; i < n; i++) {
    CatFileira atual = fil[i];
    int rank = rankSnapshot(atual.chave), j = i;
    while (j > 0) {
      int anterior = rankSnapshot(fil[j - 1].chave);
      if (anterior <= rank) break;
      fil[j] = fil[j - 1];
      j--;
    }
    fil[j] = atual;
  }
}

// A missing or timed-out manifest is not an order to erase the previous structure. It
// reattaches the rows not yet produced in this round, keeping the key and the good items
// from the snapshot. New rows keep entering only when they were declared and responded in
// this round.
static void preservarFileirasAusentes(CatItem **lote, int *n, int *cap,
                                       CatFileira *fil, int *nFil) {
  int r;
  // static for the same reason as daLinhaAnterior in montar(): 24 CatItem are ~375 KB, and the
  // thread that assembles has 2 MB of stack on Tizen. Only one thread calls it.
  static CatItem tmp[HOME_VISTOS_MAX];
  // THE ROW CEILING APPLIES HERE TOO (#195). A row that was left out because the limit filled
  // is not a missing row. Without this, the substitute of a row that answered again was
  // reattached, and the home went past the limit.
  if (!lote || !*lote || !n || !cap || !fil || !nFil) return;
  int fixas = 0;
  for (r = 0; r < *nFil; r++) if (!fil[r].base[0]) fixas++;
  int teto = fil_limite() + fixas;
  if (teto > CAT_FIL_MAX) teto = CAT_FIL_MAX;
  for (r = 0; r < cat_n_fileiras() && *nFil < teto; r++) {
    const CatFileira *old = cat_fileira(r);
    int got, need;
    if (!old || !old->chave[0] || fileiraMontada(fil, *nFil, old->chave)) continue;
    // Reuse bytes only from the accepted snapshot for this exact owner,
    // profile, and configuration. A still-configured URL does not make items
    // from the previous profile safe to copy.
    if (!fileiraPodeSerPreservada(old)) continue;
    got = linhaAnterior(old->chave, tmp, HOME_VISTOS_MAX, NULL);
    got = homeVistosLimitar(got, *n, teto - *nFil - 1, homeVistosReserva());
    if (!got && !old->estado) continue;
    need = *n + got;
    if (need > *cap) {
      int alvo = *cap ? *cap * 2 : 128;
      while (alvo < need) alvo *= 2;
      CatItem *novo = realloc(*lote, sizeof(CatItem) * (size_t)alvo);
      if (!novo) return;
      *lote = novo; *cap = alvo;
    }
    if (got) memcpy(*lote + *n, tmp, sizeof(CatItem) * (size_t)got);
    fil[*nFil] = *old;
    fil[*nFil].ini = *n; fil[*nFil].n = got;
    (*n) += got; (*nFil)++;
  }
}

static pthread_mutex_t catTrava = PTHREAD_MUTEX_INITIALIZER;

static unsigned long long descAgoraMs(void);

// Sob catTrava.
static void rodadaSoltarLocked(RodadaCat *r) {
  if (--r->refs == 0) {
    for (int i = 0; i < r->nT; i++) { free(r->t[i].extras); free(r->t[i].primeira); }
    free(r->t); free(r);
  }
}
// Whoever assembles finished the round (all of it, or gave up): no thread takes new requests
// from it, and the last one to leave frees it.
static void rodadaSoltar(RodadaCat *r) {
  pthread_mutex_lock(&catTrava);
  r->fechada = 1;
  rodadaSoltarLocked(r);
  pthread_mutex_unlock(&catTrava);
}

static int catalogoPrimeiraGuardar(const CatItem *itens, int n, void *usuario) {
  TarefaCat *t = usuario;
  CatItem *copia = malloc(sizeof *copia * (size_t)n);
  if (!copia) return 0;   // without a safe fallback, ends with the first page
  memcpy(copia, itens, sizeof *copia * (size_t)n);
  pthread_mutex_lock(&catTrava);
  int continuar = !t->largada;
  if (continuar) { t->primeira = copia; t->nPrimeira = n; }
  pthread_mutex_unlock(&catTrava);
  if (!continuar) free(copia);
  return continuar;
}

static void *fioCatalogo(void *u) {
  RodadaCat *r = u;
  for (;;) {
    int meu, got, respondeu = 0;
    TarefaCat *t;
    pthread_mutex_lock(&catTrava);
    if (r->fechada || r->prox >= r->nT) {
      rodadaSoltarLocked(r);
      pthread_mutex_unlock(&catTrava);
      return NULL;
    }
    meu = r->prox++;
    t = &r->t[meu];
    t->inicioMs = descAgoraMs();
    pthread_mutex_unlock(&catTrava);

    // HOW MANY is the setting (12/18/24, #163); the bucket always has the ceiling.
    { int q = ajustes_itens_fileira();
      CatItem *ampliados = NULL, *extras = NULL;
      if (q > MAX_POR_FILEIRA) q = MAX_POR_FILEIRA;
      if (ajustes_ocultar_filmes_vistos() && !strcmp(t->tipo, "movie"))
        ampliados = malloc(sizeof *ampliados * HOME_VISTOS_MAX);
      got = lerCatalogoHomeParcial(t->base, t->tipo, t->id, ampliados ? ampliados : t->itens,
                            ampliados ? HOME_VISTOS_MAX : MAX_POR_FILEIRA,
                            q, t->paginavel, &respondeu, catalogoPrimeiraGuardar, t);
      if (ampliados) {
        int primeiros = got > MAX_POR_FILEIRA ? MAX_POR_FILEIRA : got;
        if (primeiros) memcpy(t->itens, ampliados, sizeof *ampliados * (size_t)primeiros);
        if (got > MAX_POR_FILEIRA) {
          extras = malloc(sizeof *extras * (size_t)(got - MAX_POR_FILEIRA));
          if (extras) memcpy(extras, ampliados + MAX_POR_FILEIRA,
                             sizeof *extras * (size_t)(got - MAX_POR_FILEIRA));
          else got = MAX_POR_FILEIRA;
        }
        free(ampliados);
      }
      // The assembler reads the bucket only after `pronto`, published under catTrava.
      t->extras = extras;
    }

    pthread_mutex_lock(&catTrava);
    if (!t->largada) { free(t->primeira); t->primeira = NULL; t->nPrimeira = 0; }
    t->n = got;
    t->respondeu = respondeu;
    t->pronto = 1;
    r->ultimoProntoMs = descAgoraMs();
    pthread_mutex_unlock(&catTrava);
  }
}

// "Continue watching" from local progress (progresso.c), in the same format that
// trakt_continuar returns: imdb (composed for series), type, percentage, season/episode.
// It reuses the catalog/cache by identity before the remote decoration: a provider id is not
// known to Cinemeta, and a network drop must not erase the local record. Most recent first
// (prog_ler already sorts). What lies between 1% and the Percentual assistido
// (ajustes_cw_concluido, 90 by default) enters, with the same limits as
// home_registrar_retorno. A finished title is not "continue". The next episode of a finished
// series is left for later.
// The on-disk records for montarContinuar: ONE buffer for continuarLocal and filtrarRemoto.
// They are ~77 KB, and on Samsung (the WebAssembly ceiling) this is not paid twice in BSS.
// The two only run under contTrava, one at a time.
static ProgRegistro contRegs[PROG_MAX];

// Casa (2026-12-13): THE PAUSED EPISODE THAT THE PERSON HAS ALREADY LEFT BEHIND. The loop below used to
// skip the finished records and keep looking, so a series watched to the end came back through an OLD
// paused episode of it (S1E1 at 40% with S2E6 finished two days later). Same rule as Nuvio
// (shouldTreatAsActiveInProgressForNextUpSuppression): a later completion closes the paused episode;
// with "next from the furthest episode" on, only a completion at or past it does.
extern int contalib_visto_supera(const char *id, int temporada, int episodio, long long ms,
                                 int doMaisAlto) __attribute__((weak));
// Outside the IMDb ids (broadcaster catalogs) the numbering jumps around (S33E44, then S1E1) and there is
// no guide to ask for the next one: the latest completion decides alone.
static int episodioSuperado(const ProgRegistro *regs, int k, const char *id, int temporada,
                            int episodio, long long ms, int alto) {
  int j;
  if (episodio <= 0) return 0;
  if (!idbase_e_imdb(id)) alto = 0;
  for (j = 0; j < k; j++) {   // prog_ler: newest first
    const ProgRegistro *f = &regs[j];
    if (f->temporada <= 0 || f->episodio <= 0 || f->durSeg <= 1.0 ||
        f->lastWatchedMs <= ms ||
        100.0 * f->posSeg / f->durSeg < ajustes_cw_concluido() ||
        strcmp(f->contentId, id)) continue;
    if (!alto || f->temporada > temporada ||
        (f->temporada == temporada && f->episodio >= episodio)) return 1;
  }
  // Watched on the phone, or marked by hand: the account knows it and this TV has no record.
  return contalib_visto_supera &&
         contalib_visto_supera(id, temporada, episodio, ms, alto);
}
static int pausadoSuperado(const ProgRegistro *regs, int i) {
  const ProgRegistro *r = &regs[i];
  return episodioSuperado(regs, i, r->contentId, r->temporada, r->episodio, r->lastWatchedMs,
                          ajustes_cw_do_episodio_mais_alto());
}

static int continuarLocal(CatItem *saida, int max) {
  ProgRegistro *regs = contRegs;
  int k, i, n = 0;
  k = prog_ler(regs, PROG_MAX);
  for (i = 0; i < k && n < max; i++) {
    const ProgRegistro *r = &regs[i];
    CatItem *d;
    double p;
    int j, repetido = 0;
    if (r->durSeg < 60.0) continue;
    p = r->posSeg / r->durSeg;
    if (!prog_inicio_continuar(r, ajustes_cw_minimo()) || p * 100.0 >= ajustes_cw_concluido()) continue;
    if (pausadoSuperado(regs, i)) continue;
    // A series with several recorded episodes enters ONCE, at the most recent one.
    for (j = 0; j < n; j++) {
      size_t L = idbase_len(saida[j].imdb);   // "kitsu:41370" inteiro, nao "kitsu"
      if (L == strlen(r->contentId) && !strncmp(saida[j].imdb, r->contentId, L)) { repetido = 1; break; }
    }
    if (repetido) continue;
    d = &saida[n];
    memset(d, 0, sizeof *d);
    cat_copiar_por_id(r->contentId, r->episodio > 0 ? "series" : "movie", d);
    // The catalog may keep another episode of this work. The title's metadata stays; the episode
    // and the time belong to the current progress.
    if (d->temporada != r->temporada || d->episodio != r->episodio)
      d->nomeEpisodio[0] = 0;
    d->temporada = r->temporada;
    d->episodio = r->episodio;
    d->progresso = (int)(100.0 * p);
    if (d->progresso < 1) d->progresso = 1; // Keep early checkpoints in the paused section.
    d->restanteMin = (int)((r->durSeg - r->posSeg) / 60.0 + 0.5);
    // The instant is already here, in the record: stamping it now saves the lookup by key that
    // instanteDaConta would do later. See retomadoMs in catalogo.h.
    d->retomadoMs = r->lastWatchedMs;
    if (r->episodio > 0) {
      d->temporada = r->temporada;
      d->episodio  = r->episodio;
      snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", r->contentId,
               r->temporada >= 0 ? r->temporada : 1, r->episodio);
      snprintf(d->tipo, sizeof d->tipo, "series");
    } else {
      snprintf(d->imdb, sizeof d->imdb, "%s", r->contentId);
      snprintf(d->tipo, sizeof d->tipo, "movie");
    }
    n++;
  }
  // The remote decoration compacts whoever was left without a poster. For local progress this
  // was a loss of record (#158), especially for kitsu/tmdb and offline providers. It enriches a
  // copy and reapplies it by identity; a failure leaves the known metadata (or the UI
  // fallback), without inventing art.
  if (n > 0) {
    CatItem *enfeitadas = malloc(sizeof *enfeitadas * (size_t)n);
    if (enfeitadas) {
      int ni, j;
      memcpy(enfeitadas, saida, sizeof *enfeitadas * (size_t)n);
      // The fallback shown in the offline round is not a resolved title. Decorating fills only
      // empty fields; let it replace that fallback when the network comes back, without erasing the
      // copy the UI already has.
      for (i = 0; i < n; i++)
        if (!strcmp(enfeitadas[i].titulo,
                    i18n(!strcmp(enfeitadas[i].tipo, "series") ? "Programa de TV" : "Filme")))
          enfeitadas[i].titulo[0] = 0;
      ni = descEnfeitar(enfeitadas, n);
      for (i = 0; i < n; i++)
        for (j = 0; j < ni; j++)
          if (!strcmp(saida[i].imdb, enfeitadas[j].imdb) &&
              !strcmp(saida[i].tipo, enfeitadas[j].tipo)) {
            saida[i] = enfeitadas[j]; break;
          }
      free(enfeitadas);
    }
    for (i = 0; i < n; i++)
      if (!saida[i].titulo[0])
        snprintf(saida[i].titulo, sizeof saida[i].titulo, "%s",
                 i18n(!strcmp(saida[i].tipo, "series") ? "Programa de TV" : "Filme"));
  }
  if (n) printf("[desc] continuar assistindo local: %d\n", n);
  return n;
}

// --- "CONTINUE WATCHING": THE TWO SOURCES, JOINED ----------------------------
//
// THE DEFECT (issue #5, "Nuvio Sync Issue"). The line was
//   `if (nContinuar == 0 && !trakt_ativo()) nContinuar = continuarLocal(...)`
// that is: with Trakt linked, the row came EXCLUSIVELY from Trakt, and the progress of the
// Nuvio ACCOUNT (which is what arrives from the person's phone via syncprog.c -> progresso.c,
// and what continuarLocal reads) was simply ignored. Both halves of the report come from that
// single line:
//   "I watch on the phone and on the TV, it does not show in Continue watching"
//     -> the account's record existed on disk and was never read;
//   "films and series I have never watched show up"
//     -> they came from Trakt's old /sync/playback, which keeps everything that some Trakt
//        client has paused, and the Trakt path did NOT apply the 1% to 90% limits that the
//        local path always applied.
//
// WHY THE UNION IS THE RIGHT ANSWER, and not choosing one source: both answer the same
// question about DIFFERENT universes. Trakt knows what the person watched on any Trakt
// client; the Nuvio account knows what they watched on their Nuvio devices. Choosing one
// throws away half the history, and that is what happened: in either direction the owner
// loses. Deduplicating by imdb and sorting by the most recent instant gives what they asked
// for: one row, with what they watched, wherever they watched it.
//
// WHEN THE TWO DISAGREE ABOUT THE SAME TITLE, THE MOST RECENT WINS. And this is the
// approximation that is left: `trakt_continuar` does NOT expose the `paused_at` that comes in
// the /sync/playback JSON, so the instant of a Trakt item is only known when there is a local
// record with the same key (prog_por_chave). Without an instant, the Trakt item loses to the
// ones that have one and keeps the relative position that Trakt gave it. Exposing `paused_at`
// in trakt.c replaces this rule with an exact comparison. Until then, unknown data sorts AFTER
// the known data instead of becoming an invented instant.
// 12 and not 8 (19/09, issue #66): with the Trakt "up next" items entering besides the paused
// ones, 8 places were all taken by paused ones and "up next" never appeared. trakt_continuar
// sorts by instant before delivering.
// 40 and not 12 (issue #205): the row was cut at 12; the web one gives 300.
// The reserve for upcoming and paused items in cwo_corte follows the proportion of `max`.
#define CONT_MAX CWO_FILEIRA_MAX

// The limits that the local path always had and the Trakt one did not: the same as
// home_registrar_retorno. Below 1% it was not started; from the Percentual assistido (90% by
// default) onward it is finished, and "continue" is neither one nor the other.
static int emAndamento(int pct) { return pct >= ajustes_cw_minimo() && pct < ajustes_cw_concluido(); }

// WHEN this item was last watched, in ms. 0 = unknown.
//
// Three sources, in order of confidence:
//   1. the instant that came WITH the item. Trakt's is the `paused_at` of /sync/playback; the
//      account's is the last_watched that syncprog already reconciled between phone and TV.
//      Both are stamped at the source.
//   2. the LOCAL record of this work, when the item did not bring an instant. This is the case
//      of a Trakt item that this device also watched.
//   3. nothing. Then the tie-break is the order the source itself gave, not an invented date
//      (see the `ord` field in montarContinuar).
//
// Step 2 existed alone before, and it was not enough: a title the person watches ONLY on
// another device, through another Trakt client, has no local record at all. So EVERY Trakt
// item came in with instant 0, and the row sorted by response order.
static long long instanteDaConta(const CatItem *c) {
  ProgRegistro r;
  char id[24], chave[48];
  int temp = c->temporada, ep = c->episodio;
  if (c->retomadoMs > 0) return c->retomadoMs;
  prog_content_id(id, sizeof id, c->imdb, &temp, &ep);
  prog_chave(chave, sizeof chave, id, temp, ep);
  if (!prog_por_chave(chave, &r)) return 0;
  return r.lastWatchedMs;
}

// 1 when the two items are the SAME WORK. The test is the one from continuarLocal: it compares
// only the part before ':', because "tt123:4:9" and "tt123:1:2" are two episodes of the same
// series, and the row shows the series once.
static int mesmaObra(const CatItem *a, const CatItem *b) {
  char ia[24], ib[24];
  prog_content_id(ia, sizeof ia, a->imdb, NULL, NULL);
  prog_content_id(ib, sizeof ib, b->imdb, NULL, NULL);
  return ia[0] && !strcmp(ia, ib);
}

// A suggestion only overrides progress for the same work with a later completion.
static int candidatoVence(const CatItem *novo, const CatItem *velho) {
  long long ms = instanteDaConta(novo), antes = instanteDaConta(velho);
  int np = emAndamento(novo->progresso), vp = emAndamento(velho->progresso);
  if (!np && vp) {
    ProgRegistro r;
    char id[24], chave[48];
    int t = velho->temporada, e = velho->episodio;
    prog_content_id(id, sizeof id, velho->imdb, &t, &e);
    prog_chave(chave, sizeof chave, id, t, e);
    if (!trakt_cw_concluiu(velho->imdb, antes) &&
        !(prog_por_chave(chave, &r) && r.durSeg > 1.0 &&
          r.tocou != 0 && 100.0 * r.posSeg / r.durSeg >= ajustes_cw_concluido() &&
          r.lastWatchedMs > antes && r.lastWatchedMs <= ms)) return 0;
  }
  if (np && !vp) return !candidatoVence(velho, novo);
  return ms > antes;
}

// A candidate for the row, with what is known about WHEN it happened.
typedef struct { CatItem *item; long long ms; int ord; } Cand;

// The row is also rebuilt OUTSIDE the full cycle (issue #38), by the thread of
// desc_refazer_continuar. The static buffers below, and those of trakt_enfeitar_lote (also
// called by trakt_social), do not allow two assemblers at the same time, so the lock covers
// BOTH uses in montar().
static pthread_mutex_t contTrava = PTHREAD_MUTEX_INITIALIZER;
// Only publication bookkeeping: never held across network work.
static pthread_mutex_t cwPubTrava = PTHREAD_MUTEX_INITIALIZER;

// WHICH "CONTINUE" IS THE NEWEST (issue #205). montar() computes the row at the START of the
// cycle and only publishes it at the end, seconds later (manifests and catalogs in between).
// In that middle the sync arrives, the account's watched items enter, and
// desc_refazer_continuar publishes the right list, and the publication at the end of montar()
// covered it with the old one. MEASURED in the Q80A log (1.6.5): 1 item at 1.6 s (before the
// watched ones), rebuilt with 5 at 2.9 s, "catalogo montado com 73 titulos" at 4.7 s = 72 from
// the catalog + 1. The 4 "up next" items of the account disappeared until the next rebuild
// (leaving the player, or changing the Fonte do Continuar setting, which is the "comes back
// when I change the setting" from the report).
//
// Each montarContinuar carries a number; the rebuild thread says which one published. Both are
// under contTrava, and so does whoever publishes: that way no publication falls between the
// copy and the reapplication in cwAntesDePublicar/cwDepoisDePublicar.
static unsigned cwGer;          // ++ a cada montarContinuar
static unsigned cwGerNaTela;    // the one from the last fioContinuar that published
static unsigned cwGerMontar;    // the one in the montar() batch (one montar at a time)

// "NEXT UP" DOES NOT GO PAST WHAT THE PERSON UNMARKED (Silo, tt14688458, 08/10).
// The remote says "last watched T2E10" and its "next up" is T3E1 (or T2E11). But T2E7..E10
// were unmarked ON THIS TV, and the real next one is T2E7. The rule lives here, ONCE, for
// the three sources: the first unmarked episode up to the remote's position (vistonao_primeira,
// which discards the unmark the remote has already passed, with a 2 min margin). `remotoMs`
// is the instant of the remote's last watched item. It returns 1 and swaps (*t, *e) when it
// stepped back. One log line per item per assembly.
static int (*cwPrimeira)(const char *, int, int, long long, int *, int *);
void desc_lapides_primeira(int (*primeira)(const char *, int, int, long long, int *, int *)) {
  cwPrimeira = primeira;
}
static int recuarPelaDesmarcacao(const char *serie, int *t, int *e, long long remotoMs) {
  int nt, ne;
  if (!cwPrimeira || *t < 1 || *e < 1) return 0;
  if (!cwPrimeira(serie, *t, *e, remotoMs, &nt, &ne) || (nt == *t && ne == *e)) return 0;
  printf("[desc] continuar assistindo: %s a seguir ajustado pela desmarcacao: T%dE%d -> T%dE%d\n",
         serie, *t, *e, nt, ne);
  *t = nt; *e = ne;
  return 1;
}
// The ids it moved in this assembly. montarContinuar publishes them (cwordem.c) before asking
// who is "a seguir".
static char ajustadosIds[CONT_MAX * 3][sizeof(((CatItem *)0)->imdb)];
static int nAjustados;
static void ajustarASeguir(CatItem *it) {
  char serie[sizeof it->imdb], velho[sizeof it->imdb];
  int t = it->temporada, e = it->episodio;
  snprintf(serie, sizeof serie, "%s", it->imdb);
  { char *dp = strchr(serie, ':'); if (dp) *dp = 0; }
  if (!recuarPelaDesmarcacao(serie, &t, &e, it->retomadoMs)) return;
  snprintf(velho, sizeof velho, "%s", it->imdb);
  it->temporada = t; it->episodio = e;
  snprintf(it->imdb, sizeof it->imdb, "%s:%d:%d", serie, t, e);
  // What the remote knew about the PREVIOUS episode does not describe this one.
  it->nomeEpisodio[0] = 0;
  it->restanteMin = 0;
  // Old episode: it has already aired (without this it would count as "sem data de estreia").
  descCwoEstreia(it->imdb, 0);
  if (nAjustados < (int)(sizeof ajustadosIds / sizeof *ajustadosIds))
    snprintf(ajustadosIds[nAjustados++], sizeof ajustadosIds[0], "%s", it->imdb);
}

// Applies the limits of 1% to 90% to a REMOTE batch (Trakt or Simkl), and the crossing with the
// newer local record. Compacts in place; returns how many remained. `aSeguir` says which items
// are "a seguir" (they enter with 0%).
//
// Casa (2026-12-13): an item whose newest record here is FINISHED no longer stays as a card at 100%
// waiting for a next episode that may not exist (a finished series never left the row). It goes out,
// and its series is noted here: contaASeguir looks for the next episode, and only a real one enters.
static char terminadosAqui[CONT_MAX][24];
static int nTerminadosAqui;
// Casa (2026-12-19): one logcat line per Continue watching source, with the active profile and its titles, so a card
// from another profile can be traced to the account that sends it (Trakt, Simkl, Floppy or the Nuvio account).
static void cwFonteLog(const char *fonte, const CatItem *v, int n) {
  char linha[900];
  size_t u = 0;
  int i;
  linha[0] = 0;
  for (i = 0; v && i < n && u + 4 < sizeof linha; i++) {
    int k = snprintf(linha + u, sizeof linha - u, "%s%.40s (%.16s)", i ? ", " : "", v[i].titulo, v[i].imdb);
    if (k < 0) break;
    u += (size_t)k < sizeof linha - u ? (size_t)k : sizeof linha - u - 1;
  }
  printf("[cw-fonte] perfil %d %s %d: %s\n", perfis_ativo(), fonte, n, linha);
}
static int filtrarRemoto(CatItem *v, int n, int (*aSeguir)(const char *),
                         int *fora) {
  int i, w, k = prog_ler(contRegs, PROG_MAX);
  for (i = 0, w = 0; i < n; i++) {
    // "A SEGUIR" (issue #66) enters with 0%: it is the next episode of a series whose last one
    // finished. It is not "paused", but it is "continue".
    if ((!ajustes_cw_proximo() || !aSeguir(v[i].imdb)) &&
        !emAndamento(v[i].progresso)) { (*fora)++; continue; }
    // THE NEWER LOCAL RECORD BEATS THE REMOTE RESPONSE. Without this crossing, the rebuild of the row
    // (issue #38) read a /sync/playback that had not yet received the scrobble we had just sent, and
    // the finished title came back to show as "in progress" for a few minutes. The tie-break is by
    // instant: a local record OLDER than the remote paused_at does not decide anything.
    { ProgRegistro r; char id[24], chave[48];
      int tt = v[i].temporada, ee = v[i].episodio;
      prog_content_id(id, sizeof id, v[i].imdb, &tt, &ee);
      prog_chave(chave, sizeof chave, id, tt, ee);
      if (prog_por_chave(chave, &r) && r.durSeg > 1.0 &&
          r.lastWatchedMs > v[i].retomadoMs) {
        int pct = (int)(100.0 * r.posSeg / r.durSeg);
        // "A SEGUIR" OPENED AND LEFT AT THE START DOES NOT LEAVE THE ROW. Seen on the C9 on 22/09: opening
        // the "Up next" of Adolescence (S1E2) and going back at 30 s recorded 0.8% locally, newer than
        // Trakt's. The pct became 0, it fell outside 1-90%, and the series DISAPPEARED from Continue
        // watching, the next episode the app had just offered. Below 1% it stays "a seguir" (progress 0).
        // From the end upward (>90%) it leaves, as before, because then it finished. Applies to Trakt
        // and Simkl (aSeguir).
        if (pct < 1 && aSeguir(v[i].imdb)) pct = 0;
        else if (!emAndamento(pct)) {
          // Finished here: its next episode is looked up too (terminadosAqui).
          if (pct >= ajustes_cw_concluido() && r.episodio > 0 && nTerminadosAqui < CONT_MAX)
            snprintf(terminadosAqui[nTerminadosAqui++], sizeof terminadosAqui[0], "%s", r.contentId);
          (*fora)++;
          continue;
        }
        v[i].progresso = pct;
      } }
    // THE REMOTE'S OLD EPISODE DOES NOT COME BACK ON TOP OF WHAT THIS TV SAW LATER.
    // The crossing above is by KEY (the same episode). With another episode of the same series,
    // newer on disk (S1E5 finished here yesterday, while /sync/playback still keeps S1E3 paused for
    // a month), the account did not dispute anything (continuarLocal removes the finished one), and
    // S1E3 came back to the row. Now the item speaks for the work's newest record. In progress, it is
    // that one that appears (and the account, if it also brought it, keeps the place by the usual
    // tie-break). Finished, it is the seed of the card, which moves on to the next episode
    // (continuar_desenhar). A remote that is AHEAD in the series is not an old episode and stays as
    // it came. The instant decides, as in the rest of this function: a record OLDER than paused_at
    // does not decide anything.
    if (v[i].temporada >= 0 && v[i].episodio > 0) {
      size_t L = idbase_len(v[i].imdb);
      const ProgRegistro *r = NULL;
      int j;
      for (j = 0; j < k && !r; j++)
        if (contRegs[j].episodio > 0 && strlen(contRegs[j].contentId) == L &&
            !strncmp(contRegs[j].contentId, v[i].imdb, L)) r = &contRegs[j];
      if (r && r->durSeg > 1.0 && r->lastWatchedMs > v[i].retomadoMs &&
          !(r->temporada == v[i].temporada && r->episodio == v[i].episodio) &&
          !(v[i].temporada > r->temporada ||
            (v[i].temporada == r->temporada && v[i].episodio > r->episodio))) {
        int pct = (int)(100.0 * r->posSeg / r->durSeg);
        if (pct >= 1) {
          if (pct > 100) pct = 100;
          printf("[desc] continuar assistindo: %s T%dE%d do remoto e mais velho que "
                 "T%dE%d visto aqui (%d%%); fica o daqui\n", r->contentId,
                 v[i].temporada, v[i].episodio, r->temporada, r->episodio, pct);
          snprintf(v[i].imdb, sizeof v[i].imdb, "%s:%d:%d", r->contentId,
                   r->temporada >= 0 ? r->temporada : 1, r->episodio);
          v[i].temporada = r->temporada;
          v[i].episodio = r->episodio;
          v[i].progresso = pct;
          v[i].retomadoMs = r->lastWatchedMs;
          v[i].restanteMin = (int)((r->durSeg - r->posSeg) / 60.0 + 0.5);
          if (v[i].restanteMin < 0) v[i].restanteMin = 0;
          v[i].nomeEpisodio[0] = 0;
        }
      }
    }
    if (!ajustes_cw_proximo() && !emAndamento(v[i].progresso)) { (*fora)++; continue; }
    // Casa (2026-12-13): WHAT THE PERSON HAS ALREADY LEFT BEHIND, here too. Floppy suggests the next
    // episode of every show marked as being watched, by its own diary: with the episodes seen before
    // Floppy missing from it, White Lotus came back at S1E1 with three seasons watched. This TV and the
    // account know better; their next episode, if there is one, comes in through contaASeguir. S1E1
    // of a show never started is not something to continue either.
    if (v[i].episodio > 0 && v[i].temporada >= 0) {
      char id[24];
      int prox = v[i].progresso == 0;
      prog_content_id(id, sizeof id, v[i].imdb, NULL, NULL);
      // A pause without a date cannot be told older than anything: it stays.
      if (prox ? floppy_e_a_seguir(v[i].imdb) &&
                 episodioSuperado(contRegs, k, id, v[i].temporada, v[i].episodio, 0, 1)
               : v[i].retomadoMs > 0 &&
                 episodioSuperado(contRegs, k, id, v[i].temporada, v[i].episodio, v[i].retomadoMs,
                                  ajustes_cw_do_episodio_mais_alto())) {
        // The right next one is asked from this TV's own completions, however old (sementesDaqui).
        if (nTerminadosAqui < CONT_MAX)
          snprintf(terminadosAqui[nTerminadosAqui++], sizeof terminadosAqui[0], "%s", id);
        (*fora)++; continue;
      }
      if (prox && v[i].temporada == 1 && v[i].episodio == 1 && floppy_e_a_seguir(v[i].imdb)) {
        (*fora)++; continue;
      }
    }
    if (v[i].episodio > 0 && v[i].progresso >= ajustes_cw_concluido()) {
      if (nTerminadosAqui < CONT_MAX)
        prog_content_id(terminadosAqui[nTerminadosAqui++], sizeof terminadosAqui[0],
                        v[i].imdb, NULL, NULL);
      (*fora)++;
      continue;
    }
    // "A seguir" that goes past the person's unmark steps back (ajustarASeguir).
    if (v[i].progresso == 0 && v[i].temporada >= 0 && v[i].episodio > 0 &&
        aSeguir(v[i].imdb)) ajustarASeguir(&v[i]);
    if (w != i) v[w] = v[i];
    w++;
  }
  return w;
}

// Localized text of Continue watching (#176): Trakt, Simkl and the account only have the title and
// synopsis in English. Defined together with the /meta cache, further below.
static int aplicarLocCache(CatItem *v, int n);
static void localizarContinuarPublicado(void);

// "A SEGUIR" OF THE NUVIO ACCOUNT (issue #199). LG C9, 1.6.4, no Trakt and no Simkl: the account had
// 804 watched episodes, and the row showed only the 5 paused ones ("0 do Trakt, 0 do Simkl, 5 da
// conta"), while the Shield app, on the same account, showed Ted Lasso "Airs in 6 days", American
// Horror Story "Airs tomorrow" and others as "Next up". The web seeds the "next up" from the
// account's watched items when the source is Nuvio Sync (getContinueWatchingNextUpSeedOptions,
// homeScreen.js:2202). Here only Trakt (history) and Simkl (next_to_watch) seeded, and the
// "account" source never had a "next up".
//
// The seeds come out of contalib (one per series, the episode after the last watched one). A
// series already paused in the account is left out: its card is the in-progress episode, like the
// web's inProgressSeriesIds. The decoration (trakt.c) checks in Cinemeta that the episode exists,
// rolls over to the next season when needed, discards the series that ended and notes the premiere.
// The "not shown" filter and the Ordering further below treat the future the same as Trakt's. It
// merges with the paused ones by instant (that of the anchor episode) and returns how many remained
// in `lista`.
//
// Only when neither Trakt nor Simkl is connected: that is when the web reads the account's watched
// items (shouldUseSupabaseWatchProgressSync) and when sync.c applies them. With one of them linked,
// the "next up" already comes from it.
#define CONTA_JANELA_MS (60LL * 24 * 3600 * 1000)
// Casa (2026-12-13): 64 and not PROX_MAX_BUSCAS (24). The series are looked up from the most recent one,
// and a series that comes back after a year is far down that list: with 24 it was never checked, and
// its new season never showed up. What has no next episode is remembered (cwNeg), so the extra
// lookups are paid once every few hours and not at every rebuild.
#define CONTA_SEMENTES 64

// Casa (2026-12-13): "this series has no next episode", per suggested episode, on disk. Without it
// every finished series asked the network again at each rebuild. 6 h, like the metadata on disk: that
// is the longest a new episode takes to bring its series back.
#define CWNEG_MAX 160
#define CWNEG_S (6 * 3600)
#define CWNEG_ARQ "cw-semprox.txt"
static struct { char id[40]; long quando; } cwNeg[CWNEG_MAX];   // under contTrava, like the row
static int nCwNeg, cwNegGiro, cwNegLido;
static void cwNegLer(void) {
  char *t, *p;
  if (cwNegLido) return;
  cwNegLido = 1;
  t = dados_ler(CWNEG_ARQ);
  for (p = t; p && *p && nCwNeg < CWNEG_MAX; ) {
    if (sscanf(p, "%39s %ld", cwNeg[nCwNeg].id, &cwNeg[nCwNeg].quando) == 2) nCwNeg++;
    p = strchr(p, '\n');
    if (p) p++;
  }
  free(t);
}
static int cwNegSabe(const char *id) {
  long agora = (long)time(NULL);
  int i;
  cwNegLer();
  for (i = 0; i < nCwNeg; i++)
    if (!strcmp(cwNeg[i].id, id))
      return cwNeg[i].quando <= agora + 60 && agora - cwNeg[i].quando < CWNEG_S;
  return 0;
}
static void cwNegMarcar(const char *id) {
  int i;
  for (i = 0; i < nCwNeg && strcmp(cwNeg[i].id, id); i++) {}
  if (i == nCwNeg) {
    if (nCwNeg < CWNEG_MAX) nCwNeg++;
    else { i = cwNegGiro; cwNegGiro = (cwNegGiro + 1) % CWNEG_MAX; }
  }
  snprintf(cwNeg[i].id, sizeof cwNeg[i].id, "%s", id);
  cwNeg[i].quando = (long)time(NULL);
}
static void cwNegGravar(void) {
  char *t = malloc(CWNEG_MAX * 64);
  size_t w = 0;
  int i;
  if (!t) return;
  t[0] = 0;
  for (i = 0; i < nCwNeg; i++)
    w += (size_t)snprintf(t + w, CWNEG_MAX * 64 - w, "%s %ld\n", cwNeg[i].id, cwNeg[i].quando);
  dados_gravar_leve(CWNEG_ARQ, t);
  free(t);
}

// Casa (2026-12-13): the episodes finished ON THIS TV as seeds too. The account's list arrives with the
// sync, some time after the player closes, and without an account it never arrives: the finished
// series left the row and its next episode did not come in. `todas` 0: only the series
// filtrarRemoto has just taken out. `desdeMs`: older records are the account's business.
static int sementesDaqui(ContaSemente *sem, int n, int max, int todas, long long desdeMs) {
  int alto = ajustes_cw_do_episodio_mais_alto();
  int i, j, k = prog_ler(contRegs, PROG_MAX);
  for (i = 0; i < k; i++) {
    const ProgRegistro *r = &contRegs[i];
    int pedida = 0;
    if (r->temporada <= 0 || r->episodio <= 0 || r->durSeg <= 1.0 ||
        100.0 * r->posSeg / r->durSeg < ajustes_cw_concluido() ||
        !idbase_e_imdb(r->contentId)) continue;
    for (j = 0; j < nTerminadosAqui && !pedida; j++) pedida = !strcmp(terminadosAqui[j], r->contentId);
    if (!pedida && (!todas || r->lastWatchedMs < desdeMs)) continue;
    for (j = 0; j < n && strcmp(sem[j].id, r->contentId); j++) {}
    if (j < n) {
      int adiante = r->temporada > sem[j].temporada ||
                    (r->temporada == sem[j].temporada && r->episodio >= sem[j].episodio);
      if (alto ? !adiante : r->lastWatchedMs <= sem[j].vistoMs) continue;
    } else if (n < max) {
      n++;
    } else continue;
    snprintf(sem[j].id, sizeof sem[j].id, "%s", r->contentId);
    sem[j].temporada = r->temporada;
    sem[j].episodio = r->episodio + 1;
    sem[j].vistoMs = r->lastWatchedMs;
    // A rewatched episode: the ones after it that are already watched are skipped, as the account does.
    for (int passo = 0; passo < 60 && vistoep_estado(sem[j].id, sem[j].temporada, sem[j].episodio) == 1; passo++)
      sem[j].episodio++;
  }
  return n;
}

extern int sessao_logada(void) __attribute__((weak));
// `comConta` 0: the linked service gives the "next up" and the account stays out of it; only the series
// in terminadosAqui are looked up.
static int contaASeguir(CatItem *lista, int n, int max, int comConta, int comOutraFonte) {
  static ContaSemente sem[CONTA_SEMENTES];
  static const char *ids[CONTA_SEMENTES];
  static char idsTxt[CONTA_SEMENTES][sizeof(((CatItem *)0)->imdb)];
  long long agoraMs = (long long)time(NULL) * 1000LL;
  CatItem *lote;
  int fNeg = 0, semConta = 0;
  int nSem, nLote = 0, i, j, confirmados, entraram = 0;
  int fVelho = 0, fVisto = 0, fPausado = 0;
  if (!ajustes_cw_proximo()) { descCwoDefinir(cwo_conta_definir, NULL, 0); return n; }
  nSem = comConta ? contalib_sementes_a_seguir(sem, CONTA_SEMENTES,
                                               ajustes_cw_do_episodio_mais_alto()) : 0;
  if (nSem < 0) semConta = 1;
  // Nobody signed in: this TV is the only history there is. Signed in, only what the account may not
  // have yet (the last day), so that an unmark made on the phone is not undone from here.
  if (nSem >= 0 || nTerminadosAqui || (sessao_logada && !sessao_logada()))
    nSem = sementesDaqui(sem, nSem > 0 ? nSem : 0, CONTA_SEMENTES,
                         comConta && (!semConta || (sessao_logada && !sessao_logada())),
                         sessao_logada && !sessao_logada() ? 0 : agoraMs - 24LL * 3600 * 1000);
  if (nSem < 1 && semConta) {
    printf("[desc] continuar assistindo: a seguir da conta: vistos da conta nao puxados "
           "ou velhos; nenhuma semente\n");
    descCwoDefinir(cwo_conta_definir, NULL, 0);
    return n;
  }
  if (nSem < 1) { descCwoDefinir(cwo_conta_definir, NULL, 0); return n; }
  lote = (CatItem *)malloc(sizeof(CatItem) * CONTA_SEMENTES);
  if (!lote) { descCwoDefinir(cwo_conta_definir, NULL, 0); return n; }
  for (i = 0; i < nSem; i++) {
    CatItem *d = &lote[nLote];
    int ja = 0;
    memset(d, 0, sizeof *d);
    // The account's seed also steps back to the first unmarked one.
    recuarPelaDesmarcacao(sem[i].id, &sem[i].temporada, &sem[i].episodio, sem[i].vistoMs);
    snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", sem[i].id, sem[i].temporada,
             sem[i].episodio);
    for (j = 0; j < n && !ja; j++) ja = mesmaObra(&lista[j], d);
    if (ja) { fPausado++; continue; }
    // Watched in ANY source (account, Trakt, Simkl, this TV): it is not "a seguir".
    if (vistoep_estado(sem[i].id, sem[i].temporada, sem[i].episodio) == 1) {
      fVisto++;
      continue;
    }
    // With Trakt/Simkl linked, a series untouched for more than 60 days does not come back just because
    // the account knows it (the same cutoff the web applies to Trakt's next up). On its own, the account
    // keeps the behavior of #199: no cutoff.
    if (comOutraFonte && sem[i].vistoMs > 0 &&
        (long long)time(NULL) * 1000LL - sem[i].vistoMs > CONTA_JANELA_MS) {
      fVelho++;
      continue;
    }
    snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", sem[i].id, sem[i].temporada, sem[i].episodio);
    if (cwNegSabe(d->imdb)) { fNeg++; continue; }
    snprintf(d->tipo, sizeof d->tipo, "series");
    d->temporada = sem[i].temporada;
    d->episodio = sem[i].episodio;
    d->progresso = 0;
    d->retomadoMs = sem[i].vistoMs;
    snprintf(idsTxt[nLote], sizeof idsTxt[0], "%s", d->imdb);
    ids[nLote] = idsTxt[nLote];
    nLote++;
  }
  // Published BEFORE the decoration: that is how trakt.c knows it has to check.
  descCwoDefinir(cwo_conta_definir, ids, nLote);
  confirmados = nLote ? descEnfeitar(lote, nLote) : 0;
  // Only a series the guide ANSWERED for is remembered: a timeout must not hide it for hours.
  if (confirmados < nLote) {
    int marcados = 0;
    for (i = 0; i < nLote; i++) {
      size_t L = idbase_len(idsTxt[i]);
      for (j = 0; j < confirmados; j++)
        if (idbase_len(lote[j].imdb) == L && !strncmp(lote[j].imdb, idsTxt[i], L)) break;
      if (j < confirmados || L >= 24) continue;
      { char serie[24];
        snprintf(serie, sizeof serie, "%.*s", (int)L, idsTxt[i]);
        if (cwo_conta_fim(serie)) { cwNegMarcar(idsTxt[i]); marcados++; } }
    }
    if (marcados) cwNegGravar();
  }
  // Suggestions only compete with each other; paused ones stay. With "Mostrar nao exibidos" off, the
  // future does not even compete for a place: the filter further below would remove it, and the paused
  // item it pushed out would not come back.
  for (i = 0; i < confirmados; i++) {
    int alvo;
    CwoItem x;
    x.aSeguir = 1;
    x.estreiaMs = cwo_estreia(lote[i].imdb);
    if (!ajustes_cw_mostrar_nao_exibidos() &&
        (x.estreiaMs == CWO_SEM_DATA || cwo_futuro(&x, agoraMs))) continue;   // no date = not out yet, as in Nuvio
    // Casa (2026-12-13): an episode that came out AFTER the person caught up brings the series back at
    // the date of the premiere, as in Nuvio (release alert, 60 days), not buried at the old date.
    if (x.estreiaMs != CWO_SEM_DATA && x.estreiaMs <= agoraMs && x.estreiaMs > lote[i].retomadoMs &&
        agoraMs - x.estreiaMs <= CONTA_JANELA_MS) lote[i].retomadoMs = x.estreiaMs;
    if (n < max) alvo = n++;
    else {
      int vel = -1;
      for (j = 0; j < n; j++)
        if (lista[j].progresso == 0 &&
            (vel < 0 || lista[j].retomadoMs < lista[vel].retomadoMs)) vel = j;
      if (vel < 0 || lista[vel].retomadoMs >= lote[i].retomadoMs) continue;
      alvo = vel;
    }
    lista[alvo] = lote[i];
    entraram++;
  }
  { int a, b;
    for (a = 1; a < n; a++) {
      CatItem t = lista[a];
      for (b = a - 1; b >= 0 && lista[b].retomadoMs < t.retomadoMs; b--) lista[b + 1] = lista[b];
      lista[b + 1] = t;
    } }
  printf("[desc] continuar assistindo: a seguir da conta: %d da conta, %d ja pausada(s), "
         "%d vista(s) em outra fonte, %d velha(s) (>60 dias), %d sem proximo, %d consultada(s), "
         "%d confirmada(s), %d na lista\n", nSem, fPausado, fVisto, fVelho, fNeg, nLote,
         confirmados, entraram);
  free(lote);
  return n;
}


// Casa (2026-12-14): SIMKL and Floppy used to answer one AFTER the other (measured on the Mi Box: 20 s
// before the row existed). Floppy now reads on its own thread while SIMKL reads on this one.
extern int simkl_continuar_falhou(void) __attribute__((weak));
typedef struct { CatItem *lista; int n; } CwFloppy;
// Casa (2026-12-15): "Continue watching faster" (owner): SIMKL also reads on its own thread, next to Trakt, instead of
// waiting for it. Only reads (no write to the account); filtrarRemoto, which uses shared arrays, stays on this thread.
typedef struct { CatItem *lista; int n; } CwSimkl;
static void *fioCwSimkl(void *u) { CwSimkl *k = u; k->n = simkl_continuar(k->lista, CONT_MAX); return NULL; }
static void *fioCwFloppy(void *u) {
  CwFloppy *f = u;
  f->n = floppy_continuar(f->lista, CONT_MAX);
  return NULL;
}
static int cwSempre(const char *id) { (void)id; return 1; }

// `soConta` (Casa, 2026-12-14) = only the progress already on this device, without asking any service:
// the first picture of an EMPTY row, which the full round replaces.
// Casa (2026-12-15): 1 = "a seguir" of a series whose next episode aired in the last CWO_NOVIDADE_DIAS,
// after the last one watched. Same test as continuar_novidade (the card's badge), so the card at the top
// is always the one that says "New episode".
static int cwNovidade(const CatItem *c, long long agoraMs) {
  if (!c || emAndamento(c->progresso) || c->progresso > 0 || c->episodio <= 0 || strcmp(c->tipo, "series"))
    return 0;
  return cwo_novidade(cwo_estreia(c->imdb), c->retomadoMs, agoraMs);
}

static int montarContinuarDe(CatItem *saida, int max, int soConta) {
  // Discovery also runs for tracker-only users, without Nuvio cloud sync.
  if (contapend_reenviar) contapend_reenviar();
  // static: two batches of 40 CatItem exceed 1.3 MB, and montar() runs once, in a single thread: the
  // same reason as the Decl vector further below.
  static CatItem doTrakt[CONT_MAX], daConta[CONT_MAX];
  // Three sources: account, Trakt and Simkl, each with up to CONT_MAX.
  static Cand juntos[CONT_MAX * 3];
  // The REMOTES in a single list (Trakt and Simkl), by pointer. This is the list the account faces
  // below: for the rule "the same work enters once, the most recent wins", Trakt and Simkl are the
  // same question put to two services.
  // Casa (2026-12-12): Floppy is a third remote, so CONT_MAX * 3.
  static CatItem *remotos[CONT_MAX * 3];
  // The Simkl batch goes on the HEAP and only when requested: 12 CatItem are ~190 KB, and on Samsung
  // (the 128 MiB WebAssembly ceiling) this is not paid in BSS by whoever never linked Simkl.
  CatItem *doSimkl = NULL;
  CatItem *doFloppy = NULL;   // Casa (2026-12-12): heap too, only when Floppy is linked
  int nT, nS = 0, nF = 0, nR = 0, nL, nJ = 0, i, j, fora = 0, repetidos = 0;

  // SOURCE CHOSEN IN SETTINGS (AJ_CWF_*). 0 = all, 1 = only the Nuvio account, 2 = only Trakt,
  // 3 = only Simkl. It exists because whoever uses the Nuvio account and also has Trakt linked through
  // another client sees the other device's "Continue" show up here without having asked for it.
  //
  // "AMBAS" INCLUDES SIMKL WHEN LINKED (issue #110). Whoever linked Simkl on this TV said they follow
  // it through Simkl. Leaving it out of the default would repeat the defect of #5: a linked source
  // silently ignored. Whoever has not linked pays nothing: without a token, no request goes out.
  //
  // "SO O TRAKT" ON A PROFILE WITHOUT TRAKT: the choice came from the main profile (the first visit
  // starts from it; an old ajustes-p<N>.txt has no cwFonteLocal). On the owner's C9, profile 2 kept
  // the row empty while the account progress was accepted on disk. Without a link there is no Trakt
  // to choose from, so "Todas" applies.
  int fonte = ajustes_cw_fonte() == AJ_CWF_TRAKT && !trakt_ativo() ? AJ_CWF_AMBAS
                                                                    : ajustes_cw_fonte();
  int querConta = fonte == AJ_CWF_AMBAS || fonte == AJ_CWF_CONTA;
  int querTrakt = fonte == AJ_CWF_AMBAS || fonte == AJ_CWF_TRAKT;
  int querSimkl = (fonte == AJ_CWF_AMBAS || fonte == AJ_CWF_SIMKL) && simkl_ativo();
  // Casa (2026-12-12): Floppy answers under "Todas as fontes" only, and only when linked on this
  // profile; unlinked it costs nothing (floppy_continuar makes no request).
  int querFloppy = fonte == AJ_CWF_AMBAS && floppy_ativo();
  CwFloppy cwFlp = { NULL, 0 };
  pthread_t fioFlp;
  int temFioFlp = 0;
  if (soConta) querTrakt = querSimkl = querFloppy = 0;

  if (max > CONT_MAX) max = CONT_MAX;
  __atomic_add_fetch(&cwGer, 1u, __ATOMIC_RELAXED);
  nAjustados = 0;
  nTerminadosAqui = 0;
  // the watched-items sync feeds the posters even when another CW source was chosen
  if (querFloppy && (doFloppy = (CatItem *)malloc(sizeof(CatItem) * CONT_MAX))) {
    cwFlp.lista = doFloppy;
    temFioFlp = pthread_create(&fioFlp, NULL, fioCwFloppy, &cwFlp) == 0;
  }
  CwSimkl cwSmk = { NULL, 0 };
  pthread_t fioSmk;
  int temFioSmk = 0;
  if (querSimkl && (doSimkl = (CatItem *)malloc(sizeof(CatItem) * CONT_MAX))) {
    cwSmk.lista = doSimkl;
    temFioSmk = pthread_create(&fioSmk, NULL, fioCwSimkl, &cwSmk) == 0;
  }
  nT = !soConta && trakt_ativo() ? trakt_continuar(doTrakt, CONT_MAX) : 0;
  if (!querTrakt) nT = 0;
  // The limits NOW apply to all sources. Without this, /sync/playback returns whatever any client
  // paused once, including titles at 0% and titles practically finished: the "never watched that"
  // from the report.
  nT = filtrarRemoto(doTrakt, nT, trakt_e_a_seguir, &fora);
  if (doSimkl) {
    if (temFioSmk) pthread_join(fioSmk, NULL); else fioCwSimkl(&cwSmk);
    nS = filtrarRemoto(doSimkl, cwSmk.n, simkl_e_a_seguir, &fora);
  }
  if (doFloppy) {
    if (temFioFlp) pthread_join(fioFlp, NULL); else fioCwFloppy(&cwFlp);
    nF = filtrarRemoto(doFloppy, cwFlp.n, floppy_e_a_seguir, &fora);
  }
  // Casa (2026-12-19): which source brings each card. The owner saw other profiles' titles (Digimon, Lupin) in his
  // Continue watching and the code keeps every source per profile; this line in logcat names the source to fix.
  cwFonteLog("trakt", doTrakt, nT); cwFonteLog("simkl", doSimkl, nS); cwFonteLog("floppy", doFloppy, nF);
  // Casa (2026-12-15): the Simkl watched history also comes in when the row does not read Simkl (see simkl.c).
  if (!querSimkl && !soConta && simkl_ativo()) simkl_vistos_sincronizar();
  if (fonte == AJ_CWF_SIMKL && !simkl_ativo())
    printf("[desc] continuar assistindo: fonte Simkl sem vinculo; fileira vazia\n");

  // TRAKT AND SIMKL ON THE SAME WORK: progress beats unproven suggestion. The two usually agree (many
  // people sync one into the other), and two cards for the same series would be the defect that
  // continuarLocal already avoids.
  // The same work INSIDE Trakt also enters once (#244: the same episode 5x). trakt_continuar already
  // keeps the newest recording per work; this is the safety net for the episode-key x series-key
  // check, and for whoever arrives by another route.
  for (i = 0; i < nT; i++) {
    int k, achou = -1;
    for (k = 0; k < nR && achou < 0; k++)
      if (mesmaObra(remotos[k], &doTrakt[i])) achou = k;
    if (achou < 0) { remotos[nR++] = &doTrakt[i]; continue; }
    repetidos++;
    if (candidatoVence(&doTrakt[i], remotos[achou])) remotos[achou] = &doTrakt[i];
  }
  for (i = 0; i < nS; i++) {
    int k, achou = -1;
    for (k = 0; k < nR && achou < 0; k++)
      if (mesmaObra(remotos[k], &doSimkl[i])) achou = k;
    if (achou < 0) { remotos[nR++] = &doSimkl[i]; continue; }
    repetidos++;
    if (candidatoVence(&doSimkl[i], remotos[achou]))
      remotos[achou] = &doSimkl[i];
  }
  for (i = 0; i < nF; i++) {
    int k, achou = -1;
    for (k = 0; k < nR && achou < 0; k++)
      if (mesmaObra(remotos[k], &doFloppy[i])) achou = k;
    if (achou < 0) { remotos[nR++] = &doFloppy[i]; continue; }
    repetidos++;
    if (candidatoVence(&doFloppy[i], remotos[achou]))
      remotos[achou] = &doFloppy[i];
  }
  nL = querConta ? continuarLocal(daConta, CONT_MAX) : 0;
  // Chosen "Conta" source: the account gives the "next up" even with Trakt/Simkl linked (the owner's
  // decision). In "Ambas" it still comes from the link.
  // Casa (2026-12-13): Floppy does not count as that link. It only suggests the shows being followed on
  // Floppy (often none), and with it linked the account's "next up" disappeared: a series never came
  // back with its new episodes. The two are merged below, one card per work.
  { int comConta = !soConta && querConta && (fonte == AJ_CWF_CONTA || (!trakt_ativo() && !simkl_ativo()));
    if (comConta || nTerminadosAqui)
      nL = contaASeguir(daConta, nL, CONT_MAX, comConta, trakt_ativo() || simkl_ativo());
    else
      descCwoDefinir(cwo_conta_definir, NULL, 0);
  }

  cwFonteLog("conta", daConta, nL);   // Casa (2026-12-19): see cwFonteLog above
  // The "next up" items that the unmark moved (Trakt/Simkl above; the account, which was already
  // assembled in contaASeguir, enters through its own record and the new id).
  { const char *aj[CONT_MAX * 3];
    int k;
    for (k = 0; k < nAjustados; k++) aj[k] = ajustadosIds[k];
    descCwoDefinir(cwo_ajustados_definir, aj, nAjustados); }

  // THE ACCOUNT ENTERS FIRST because it is the DATED source (lastWatchedMs, which syncprog already
  // reconciled between phone and TV). The remote item that speaks of the same work goes out: keeping
  // both would put the same series twice in the row, which is the defect that continuarLocal already
  // avoided within its own list.
  //
  // A suggestion only replaces the account's paused item with a later confirmed completion of that
  // episode. Recency alone does not prove completion.
  { static int pularLocal[CONT_MAX];
    memset(pularLocal, 0, sizeof pularLocal);
    for (i = 0; i < nR; i++)
      for (j = 0; j < nL; j++)
        if (mesmaObra(remotos[i], &daConta[j]) &&
            candidatoVence(remotos[i], &daConta[j]))
          pularLocal[j] = 1;
  for (i = 0; i < nL && nJ < (int)(sizeof juntos / sizeof *juntos); i++) {
    if (pularLocal[i]) continue;
    juntos[nJ].item = &daConta[i];
    juntos[nJ].ms   = instanteDaConta(&daConta[i]);
    juntos[nJ].ord  = i;
    nJ++;
  }
  for (i = 0; i < nR && nJ < (int)(sizeof juntos / sizeof *juntos); i++) {
    int repetido = 0;
    for (j = 0; j < nL; j++)
      if (!pularLocal[j] && mesmaObra(remotos[i], &daConta[j])) { repetido = 1; break; }
    if (repetido) { repetidos++; continue; }
    // Casa (2026-12-14): SIMKL, Trakt and Floppy date a "next up" by the last episode WATCHED, so a new
    // episode came back buried among the old cards. As for the account (contaASeguir), one that aired
    // after that brings the series back at the date of the premiere; the card then says "New episode".
    if (!emAndamento(remotos[i]->progresso)) {
      long long est = cwo_estreia(remotos[i]->imdb), agora = (long long)time(NULL) * 1000LL;
      if (est != CWO_SEM_DATA && est <= agora && remotos[i]->retomadoMs > 0 &&
          est > remotos[i]->retomadoMs && agora - est <= CONTA_JANELA_MS)
        remotos[i]->retomadoMs = est;
    }
    juntos[nJ].item = remotos[i];
    juntos[nJ].ms   = instanteDaConta(remotos[i]);
    // BASE order high: it decides ONLY when the two instants are unknown or equal. With paused_at now
    // read in trakt.c and simkl.c, this has become rare. In that remaining set of cases the account
    // comes first, each source in the order it gave.
    juntos[nJ].ord  = 1000 + i;
    nJ++;
  } }

  // WHAT THE PERSON REMOVED DOES NOT COME BACK WITH THE OLD REMOTE. The DELETE to Trakt, Simkl and the
  // account goes out in a thread (ctxmenu.c), and until each server reflects it, /sync/playback still
  // returns the item, with the paused_at from BEFORE the removal. prog_removido_vence compares that
  // instant with the removal's: older stays out; newer (watched again on another device, or here)
  // comes back.
  { int w = 0, tirados = 0;
    for (i = 0; i < nJ; i++) {
      if (prog_removido_vence(juntos[i].item->imdb, juntos[i].ms)) { tirados++; continue; }
      juntos[w++] = juntos[i];
    }
    nJ = w;
    if (tirados)
      printf("[desc] continuar assistindo: %d tirado(s) pela pessoa, remoto ainda nao refletiu\n",
             tirados); }

  // HIDDEN BY THE PERSON, ON DISK (#203): "Tirar de Continuar assistindo" on a "A seguir" item. It
  // applies to the three sources and survives a restart. The work COMES BACK ON ITS OWN when there is
  // a new episode (an instant newer than the stamp, or a newer local record). This read only changes
  // the local mirror; it does not write to Trakt.
  { int w = 0, ocultos = 0;
    for (i = 0; i < nJ; i++) {
      if (prog_oculto_vence(juntos[i].item->imdb, juntos[i].ms)) { ocultos++; continue; }
      if (prog_oculto_soltar(juntos[i].item->imdb, juntos[i].ms)) {
        printf("[desc] continuar assistindo: %s voltou (episodio novo)\n", juntos[i].item->imdb);
      }
      juntos[w++] = juntos[i];
    }
    nJ = w;
    if (ocultos)
      printf("[desc] continuar assistindo: %d oculto(s) pela pessoa\n", ocultos); }

  // Insercao: estavel, nJ <= 36, e roda uma vez por ciclo de descoberta.
  // Casa (2026-12-15): a series whose new episode aired in the last CWO_NOVIDADE_DIAS goes FIRST, ahead of
  // the paused items (owner's request, item 16). Before, it only came back at the date of the premiere,
  // so anything watched after that instant (yesterday's film) stayed above it. Between two of them, the
  // newer premiere first.
  { long long agoraNov = (long long)time(NULL) * 1000LL;
  for (i = 1; i < nJ; i++) {
    int k = i;
    while (k > 0) {
      long long a = juntos[k].ms, b = juntos[k - 1].ms;
      int troca;
      int pa = emAndamento(juntos[k].item->progresso);
      int pb = emAndamento(juntos[k - 1].item->progresso);
      int na = cwNovidade(juntos[k].item, agoraNov);
      int nb = cwNovidade(juntos[k - 1].item, agoraNov);
      if (na != nb) troca = na;
      else if (ajustes_cw_ordem() != CWO_PADRAO && pa != pb) troca = pa;
      else if (a != b) troca = a > b;
      else        troca = juntos[k].ord < juntos[k - 1].ord;
      if (!troca) break;
      { Cand t = juntos[k - 1]; juntos[k - 1] = juntos[k]; juntos[k] = t; }
      k--;
    }
  } }

  // THE ORDERING CHOSEN IN SETTINGS (issue #127), see cwordem.h. Up to here the list is by group and
  // recency. "Estilo streaming" and "Separar futuros" move the "a seguir" items that have not aired
  // yet to the end, by premiere. In the second case the home still takes them off this row and builds
  // "Proximos episodios" with them. `showUnairedNextUp` off removes them altogether
  // (shouldShowNextUpEpisodeForContinueWatching of the web). Before, this preference was not read by
  // anyone either.
  { static CwoItem cwo[CONT_MAX * 3];
    static Cand ordenados[CONT_MAX * 3];
    static int perm[CONT_MAX * 3];
    static const char *futIds[CONT_MAX * 3];
    long long agora = (long long)time(NULL) * 1000LL;
    int modo = ajustes_cw_ordem(), naoExibidos = ajustes_cw_mostrar_nao_exibidos();
    int proxFora = 0, escondidos = 0, semData = 0, principal, nFut = 0, mp, mf, w = 0;
    for (i = 0; i < nJ; i++) {
      const CatItem *c = juntos[i].item;
      CwoItem x;
      x.aSeguir = !emAndamento(c->progresso);
      // "PROXIMO EPISODIO NO CONTINUAR" off (#203): every item that is the NEXT one leaves. That covers the
      // "a seguir" and the finished episode that the card would swap for the following one
      // (continuar_desenhar). Only what is in progress stays.
      if (!ajustes_cw_proximo() &&
          (x.aSeguir || (!strcmp(c->tipo, "series") && c->temporada >= 0 && c->episodio > 0 &&
                         c->progresso >= ajustes_cw_concluido()))) {
        proxFora++;
        continue;
      }
      x.estreiaMs = x.aSeguir ? cwo_estreia(c->imdb) : CWO_SEM_DATA;
      x.novo = cwNovidade(c, agora);   // Casa (2026-12-15): cwo_ordenar puts it first in every mode
      // PER ITEM, so that the field log can say WHY a "a seguir" did not become future. Without a date it
      // counts as shown (like the web's `hasAired !== false`), and the Ordering does not move it.
      if (x.aSeguir && x.estreiaMs == CWO_SEM_DATA) {
        semData++;
        printf("[desc] continuar assistindo: a seguir %s sem data de estreia (conta como exibido)\n",
               c->imdb);
      }
      if (!naoExibidos && cwo_futuro(&x, agora)) {
        escondidos++;
        printf("[desc] continuar assistindo: a seguir %s ainda nao foi ao ar; escondido "
               "(nao exibidos desligado)\n", c->imdb);
        continue;
      }
      juntos[w] = juntos[i];
      cwo[w++] = x;
    }
    nJ = w;
    if (proxFora)
      printf("[desc] continuar assistindo: %d proximo(s) fora (Proximo episodio no Continuar desligado)\n", proxFora);
    principal = cwo_ordenar(cwo, nJ, modo, agora, perm);
    for (i = 0; i < nJ; i++) ordenados[i] = juntos[perm[i]];
    // THE `max` CUT WITH A RESERVE FOR THE FUTURE ITEMS (cwo_corte, cwordem.h). Before, it was a slice of
    // [shown..., future...]: with the row full (22 candidates for 12 places on the owner's C9), the
    // future items were always the ones cut, and "Separar futuros" / "Estilo streaming" changed nothing.
    // The reserve for future items applies only AFTER the paused ones, never against them.
    { int pausados = 0;
      // Casa (2026-12-15): the new episodes now open the row (cwo_ordenar); they share the paused items'
      // protection against the reserve for the future ones, or a single new episode first would leave
      // the paused ones with none.
      while (pausados < principal && (emAndamento(ordenados[pausados].item->progresso) ||
                                      cwo[perm[pausados]].novo)) pausados++;
      if (pausados > max) pausados = max;
      cwo_corte(principal - pausados, nJ - principal, max - pausados, &mp, &mf);
      mp += pausados;
    }
    for (i = 0; i < mp; i++) juntos[i] = ordenados[i];
    for (i = 0; i < mf; i++) {
      juntos[mp + i] = ordenados[principal + i];
      futIds[nFut++] = juntos[mp + i].item->imdb;
    }
    if (modo != CWO_PADRAO)
      for (i = 0; i < mf; i++)
        printf("[desc] continuar assistindo: futuro %s estreia %lld%s\n",
               futIds[i], cwo_estreia(futIds[i]),
               modo == CWO_SEPARAR ? " (Proximos episodios)" : " (no fim)");
    { int cortadosFut = nJ - principal - mf, cortados = principal - mp;
      nJ = mp + mf;
      // Published BEFORE cat_trocar_continuar (whoever calls it publishes the row after this return): the
      // home never sees the new list with the old set.
      descCwoDefinir(cwo_publicar_futuros, futIds, nFut);
      if (modo != CWO_PADRAO || escondidos || semData)
        printf("[desc] continuar assistindo: ordem %s, %d futuro(s)%s, %d escondido(s), "
               "%d sem data, nao exibidos %s, corte: %d exibido(s) e %d futuro(s) fora\n",
               modo == CWO_SEPARAR ? "separar futuros" : modo == CWO_STREAMING
                                   ? "estilo streaming" : "padrao",
               nFut, modo == CWO_SEPARAR ? " na fileira propria" : " no fim", escondidos,
               semData, naoExibidos ? "ligado" : "desligado", cortados, cortadosFut); } }

  if (nJ > max) nJ = max;
  // "SUMIU DO CONTINUAR ASSISTINDO" (#151, log id 4439): Trakt answered HTTP 500, the account part came
  // back 0 in the same cycle (6 s earlier it was 12), and the row was published EMPTY. An empty list
  // with the remote source changed means "don't know", not "nothing in progress", so what was already
  // on the screen stays. Removing a card by hand does not go through here (desc_tirar_continuar removes
  // it from the published one), and the next cycle with Trakt back rebuilds the row normally.
  // Casa (2026-12-12): the same for Floppy, which is a server at home and may simply be off.
  int remotoFalhou = (querTrakt && trakt_ativo() && trakt_continuar_falhou()) ||
                     (querSimkl && simkl_continuar_falhou && simkl_continuar_falhou()) ||
                     (querFloppy && floppy_continuar_falhou());
  if (nJ == 0 && remotoFalhou) {
    int k = cat_copiar_fileira("continue_watching", saida, max, NULL);
    if (!ajustes_cw_proximo()) {
      int w = 0;
      for (i = 0; i < k; i++)
        if (emAndamento(saida[i].progresso)) saida[w++] = saida[i];
      k = w;
    }
    // The missing half to prove: why the account came back 0. Records in this profile's progress, before
    // the 1-90% filters.
    if (querConta) {
      ProgRegistro *rd = malloc(sizeof *rd * PROG_MAX);
      if (rd) {
        printf("[desc] continuar assistindo: conta vazia (%d registro(s) no progresso, perfil %d)\n",
               prog_ler(rd, PROG_MAX), perfis_ativo());
        free(rd);
      }
    }
    if (k > 0) {
      printf("[desc] continuar assistindo: Trakt sem resposta e lista vazia; "
             "mantidos os %d card(s) da tela\n", k);
      fflush(stdout);
      free(doSimkl); free(doFloppy);
      return k;
    }
  }
  for (i = 0; i < nJ; i++) {
    saida[i] = *juntos[i].item;
    if (getenv("NUVIO_CW_LOG"))
      printf("[desc] cw[%d] %s T%dE%d %d%% ms=%lld %s\n", i, saida[i].imdb, saida[i].temporada,
             saida[i].episodio, saida[i].progresso, juntos[i].ms,
             juntos[i].item >= daConta && juntos[i].item < daConta + CONT_MAX ? "conta"
             : doSimkl && juntos[i].item >= doSimkl && juntos[i].item < doSimkl + CONT_MAX ? "simkl"
             : doFloppy && juntos[i].item >= doFloppy && juntos[i].item < doFloppy + CONT_MAX ? "floppy"
             : "trakt");
  }
  // Casa (2026-12-14): A SERVICE THAT DID NOT ANSWER DOES NOT TAKE ITS CARDS AWAY. The row used to go from
  // 40 to 27 cards and back. What is on screen and nobody contradicted stays, in its place by date.
  if (remotoFalhou && nJ < max) {
    CatItem *tela = malloc(sizeof *tela * CONT_MAX);
    int nTela = 0, w, ig = 0, mantidos = 0;
    if (tela) {
      nTela = cat_copiar_fileira("continue_watching", tela, CONT_MAX, NULL);
      nTela = filtrarRemoto(tela, nTela, cwSempre, &ig);
    }
    for (i = 0; i < nTela && nJ < max; i++) {
      int ja = prog_removido_vence(tela[i].imdb, tela[i].retomadoMs) ||
               prog_oculto_vence(tela[i].imdb, tela[i].retomadoMs);
      for (j = 0; j < nJ && !ja; j++) ja = mesmaObra(&saida[j], &tela[i]);
      if (ja) continue;
      w = nJ++;
      // Casa (2026-12-15): a kept card does not climb above a new episode at the top (cwNovidade), and a
      // kept new episode goes back above the others.
      if (ajustes_cw_ordem() == CWO_PADRAO) {
        long long ag = (long long)time(NULL) * 1000LL;
        int tn = cwNovidade(&tela[i], ag);
        while (w > 0) {
          int sn = cwNovidade(&saida[w - 1], ag);
          if (!((tn && !sn) || (tn == sn && saida[w - 1].retomadoMs < tela[i].retomadoMs))) break;
          saida[w] = saida[w - 1]; w--;
        }
      }
      saida[w] = tela[i];
      mantidos++;
    }
    free(tela);
    if (mantidos) printf("[desc] continuar assistindo: servico sem resposta, %d card(s) mantido(s)\n", mantidos);
  }
  // What was already localized earlier comes in HERE, without network: the row does not flicker into
  // English at every rebuild. What is still missing is fetched after publication
  // (localizarContinuarPublicado), so the new text never delays the row.
  aplicarLocCache(saida, nJ);
  printf("[desc] continuar assistindo: %d do Trakt, %d do Simkl, %d do Floppy (%d fora de 1-90%%), "
         "%d da conta, %d repetido(s); %d na fileira\n",
         nT, nS, nF, fora, nL, repetidos, nJ);
  fflush(stdout);
  // The Simkl batch was already COPIED into `saida` above; nothing else points to it.
  free(doSimkl); free(doFloppy);
  return nJ;
}
static int montarContinuar(CatItem *saida, int max) { return montarContinuarDe(saida, max, 0); }

// --- REBUILDING "CONTINUE WATCHING" OUTSIDE THE CYCLE (issue #38) ------------
//
// The row was recomposed only inside montar(), once per discovery cycle. Between two cycles, whoever
// changed the progress (leaving the player, or the sync bringing what the phone watched) updated the
// ITEM in place, and the row kept the old set. A title that entered progress did not appear, and a
// finished title did not leave. It was the "does not update or takes a while" from the report: the
// update existed, but only the card's drawing saw it.
//
// The rebuild is the SAME montarContinuar, on its own thread because it makes network requests
// (/sync/playback + one meta per item). Whoever asks twice in a row (leaving the player in the middle
// of a rebuild) gets ONE extra round at the end, not a queue: only the final state matters.
static volatile int cwVivo, cwDeNovo;
static pthread_mutex_t cwFilaTrava = PTHREAD_MUTEX_INITIALIZER;
void desc_refazer_continuar(void);

// Casa (2026-12-14): THE ROW GOES TO DISK WHEN IT ARRIVES. The catalog cache was written at the end of the
// discovery cycle, always BEFORE the slower services answered, so the saved home never had "Continue
// watching" and every start waited for the network again. With a cycle in the air nothing is written
// here: that cycle saves at its end, with this row already in the block.
// With it go the release dates: the card of the saved row asks them whether its episode is new, and the
// services only answer seconds later.
#define CW_ESTREIAS_ARQ "cw-estreias.txt"
static void cwEstreiasGravar(void) {
  size_t cap = 200 * 72, n = 0;
  char *b = malloc(cap), id[64];
  long long ms;
  if (!b) return;
  b[0] = 0;
  for (int i = 0; n + 72 < cap && cwo_estreia_em(i, id, sizeof id, &ms); i++)
    if (ms != CWO_SEM_DATA) n += (size_t)snprintf(b + n, cap - n, "%s %lld\n", id, ms);
  if (n) dados_gravar_leve(CW_ESTREIAS_ARQ, b);
  free(b);
}
static void cwEstreiasLer(void) {
  char *b = dados_ler(CW_ESTREIAS_ARQ), id[64];
  long long ms;
  // Casa (2026-12-16): optional test file with one series id: its episodes read as released a day ago
  // (cwo_teste_novidade), so the "new episode" card can be checked on the TV without waiting for one.
  char *t = dados_ler("cw-novidade-teste.txt");
  if (t && sscanf(t, "%31s", id) == 1 && id[0] == 't') {
    cwo_teste_novidade(id, ((long long)time(NULL) - 86400) * 1000LL);
    printf("[desc] teste novidade: %s estreia ontem\n", id);
  }
  free(t);
  for (char *p = b; p && *p; ) {
    if (sscanf(p, "%63s %lld", id, &ms) == 2 && cwo_estreia(id) == CWO_SEM_DATA) cwo_marcar_estreia(id, ms);
    p = strchr(p, '\n');
    if (p) p++;
  }
  free(b);
}
static void cwGuardarNoDisco(NvPerfilSessao sessao) {
  int ocupado;
  const char *dono = sessao_usuario();
  pthread_mutex_lock(&listaTrava);
  ocupado = buscando || repetirAoFim;
  pthread_mutex_unlock(&listaTrava);
  if (ocupado || parcialNaTela || !dirArteDesc[0] || cat_home_apenas_fixas()) return;
  cat_gravar_cache_se_sessao(dirArteDesc, dono ? dono : "", perfis_ativo(), sessao);
  cwEstreiasGravar();
}
static int cwPuladas;   // rounds skipped in a row; only the cwVivo thread touches it

static void *fioContinuar(void *u) {
  // static: 40 CatItem are ~680 KB; one rebuild thread at a time (cwVivo).
  static CatItem lote[CONT_MAX];
  int n;
  unsigned minhaGer;
  NvPerfilSessao sessao = u ? *(NvPerfilSessao *)u : nv_perfil_sessao_ler();
  free(u);
  if (!descSessaoVincular(sessao)) goto fim;
  pthread_mutex_lock(&contTrava);
  if (!descSessaoAtual()) { pthread_mutex_unlock(&contTrava); goto fim; }
  // Casa (2026-12-14): nothing on screen yet = first what this device already knows, at once.
  int naTela = cat_copiar_fileira("continue_watching", lote, CONT_MAX, NULL);
  if (naTela < 1 && (trakt_ativo() || simkl_ativo() || floppy_ativo())) {
    n = montarContinuarDe(lote, CONT_MAX, 1);
    minhaGer = __atomic_load_n(&cwGer, __ATOMIC_RELAXED);
    if (n > 0 && nv_perfil_sessao_travar(sessao)) {
      pthread_mutex_lock(&cwPubTrava);
      if (minhaGer >= cwGerNaTela) {
        cat_trocar_continuar(lote, n);
        cwGerNaTela = minhaGer;
      }
      pthread_mutex_unlock(&cwPubTrava);
      nv_perfil_sessao_destravar();
      naTela = n;
    }
  }
  n = montarContinuar(lote, CONT_MAX);
  minhaGer = __atomic_load_n(&cwGer, __ATOMIC_RELAXED);
  pthread_mutex_unlock(&contTrava);
  // Casa (2026-12-14): another round is already asked for and the row is on screen: this result is already
  // old, and publishing it only makes the cards jump twice. At most one skipped in a row.
  pthread_mutex_lock(&cwFilaTrava);
  int pular = cwDeNovo && naTela > 0 && cwPuladas < 1;
  pthread_mutex_unlock(&cwFilaTrava);
  cwPuladas = pular ? cwPuladas + 1 : 0;
  if (pular) printf("[desc] continuar assistindo: volta intermediaria nao publicada\n");
  if (!pular && nv_perfil_sessao_travar(sessao)) {
    pthread_mutex_lock(&cwPubTrava);
    if (minhaGer >= cwGerNaTela) {
      cat_trocar_continuar(lote, n);
      cwGerNaTela = minhaGer;
    }
    pthread_mutex_unlock(&cwPubTrava);
    nv_perfil_sessao_destravar();
    localizarContinuarPublicado();
    cwGuardarNoDisco(sessao);
  }
fim:
  pthread_mutex_lock(&cwFilaTrava);
  int repetir = cwDeNovo;
  cwVivo = cwDeNovo = 0;
  pthread_mutex_unlock(&cwFilaTrava);
  if (repetir) desc_refazer_continuar();
  return NULL;
}

void desc_refazer_continuar(void) {
  pthread_t t;
  NvPerfilSessao *sessao;
  pthread_mutex_lock(&cwFilaTrava);
  if (cwVivo) { cwDeNovo = 1; pthread_mutex_unlock(&cwFilaTrava); return; }
  sessao = malloc(sizeof *sessao);
  if (!sessao) { pthread_mutex_unlock(&cwFilaTrava); return; }
  *sessao = nv_perfil_sessao_ler();
  cwVivo = 1;
  int erro = pthread_create(&t, NULL, fioContinuar, sessao);
  if (erro) { cwVivo = 0; free(sessao); }
  pthread_mutex_unlock(&cwFilaTrava);
  if (!erro) pthread_detach(t);
}

// LEAVING THE PLAYER, LOCAL AND IN THE SAME FRAME (cwfrente.h). It replaces the desc_repetir() that
// app.c requested when the title was not in the row: the whole cycle (~20 s on the TV) published the
// home again, the card entered long after landing on the island, and its load took the pill. The
// rebuild of only Continue already goes out of fecharSessao and reconciles with the account, Trakt
// and Simkl.
//
// Called on the drawing thread, after the progress goes to the item (cat_salvar_progresso_ep): the
// card is born with the bar and the current episode. contTrava is taken only by TRYLOCK: a
// fioContinuar holding it is on the network, and it publishes the truth over this one soon after.
// If the lock is taken, the generation advances as in a rebuild, and a montar() in progress reapplies
// this window instead of returning the old row (cwAntesDePublicar).
int desc_continuar_otimista(int indice) {
  static CatItem atual[CONT_MAX], saida[CONT_MAX];
  CatItem novo;
  const CatItem *ci = cat_item(indice);
  int n, k, mudou, travou;
  if (!ci || !ci->imdb[0]) return 0;
  novo = *ci;
  if (novo.progresso < ajustes_cw_minimo() || novo.progresso >= ajustes_cw_concluido()) return 0;
  if (ajustes_cw_fonte() == AJ_CWF_SIMKL && !simkl_ativo()) return 0;
  if (!strcmp(novo.tipo, "series") && novo.temporada >= 0 && novo.episodio > 0) {
    char base[64];
    idbase_copiar(ci->imdb, base, sizeof base);
    snprintf(novo.imdb, sizeof novo.imdb, "%s:%d:%d", base, novo.temporada, novo.episodio);
  }
  travou = pthread_mutex_trylock(&cwPubTrava) == 0;
  n = cat_copiar_fileira("continue_watching", atual, CONT_MAX, NULL);
  k = cw_frente_compor(atual, n, &novo, saida, CONT_MAX, &mudou);
  if (mudou) {
    cat_trocar_continuar(saida, k);
    if (travou) cwGerNaTela = __atomic_add_fetch(&cwGer, 1u, __ATOMIC_RELAXED);
  }
  if (travou) pthread_mutex_unlock(&cwPubTrava);
  printf("[desc] continuar assistindo: %s %s ao sair do player (local; a refacao confirma)\n",
         novo.imdb, mudou ? "na frente" : "ja estava na frente");
  fflush(stdout);
  return mudou;
}

// THE TWO HALVES OF A montar() PUBLICATION (see cwGer). The first takes contTrava and, if a rebuild
// published after montar() computed the row, copies the window of the screen. The second, after
// publishing, gives that window back on top (cat_trocar_continuar: the other rows only move the
// `ini`) and releases the lock. With no rebuild in between: nothing copied, nothing reapplied.
static CatItem *cwAntesDePublicar(int *k) {
  CatItem *c = NULL;
  *k = 0;
  pthread_mutex_lock(&cwPubTrava);
  if (cwGerNaTela > __atomic_load_n(&cwGerMontar, __ATOMIC_RELAXED) &&
      (c = malloc(sizeof(CatItem) * CONT_MAX)))
    *k = cat_copiar_fileira("continue_watching", c, CONT_MAX, NULL);
  return c;
}
static void cwDepoisDePublicar(CatItem *c, int k) {
  if (c) {
    printf("[desc] continuar assistindo: a refacao feita durante a montagem fica "
           "(%d item(ns))\n", k);
    // cwGerMontar does NOT advance: the montar() batch keeps the old window, and each of its following
    // publications needs the same reapplication.
    cat_trocar_continuar(c, k);
    free(c);
  }
  pthread_mutex_unlock(&cwPubTrava);
}
// Every montar() publication goes through here (in parts, and the final one).
static void publicarMontagem(const CatItem *lote, int n, const CatFileira *fils, int nf) {
  int k;
  double t0 = cat_relogio_ms();
  CatItem *cw;
  if (!nv_perfil_sessao_travar(descSessao())) return;
  cw = cwAntesDePublicar(&k);
  cat_definir_tudo(lote, n, fils, nf);
  cwDepoisDePublicar(cw, k);
  nv_perfil_sessao_destravar();
  printf("[perf] publicarMontagem: %d itens, %d fileiras, %.1f ms\n", n, nf, cat_relogio_ms() - t0);
  fflush(stdout);
}

// THE LOCAL HALF OF "TIRAR DE CONTINUAR ASSISTINDO", all in the caller's thread and with no network:
// it erases the progress.c line, stamps the removal (the next rebuild does not bring the item back
// with the older remote), and removes the card from the published row by identity, bumping the
// revision, so the home sees it in the same frame. The ORDER matters: the stamp comes BEFORE the
// removal, so that a concurrent cat_trocar_continuar either sees the stamp (and prunes) or publishes
// before the removal (and is corrected by it). The remote DELETEs belong to the caller. Returns how
// many cards left.
// Dispatcher state uses its short mutex; no network wait is held here.
int desc_montando(void) {
  int pendente;
  pthread_mutex_lock(&listaTrava);
  pendente = buscando || repetirAoFim || descDeb.adiado ||
             (aberturaPendente && nv_perfil_sessao_atual(aberturaSessao));
  pthread_mutex_unlock(&listaTrava);
  pthread_mutex_lock(&cwFilaTrava);
  pendente = pendente || cwVivo || cwDeNovo;
  pthread_mutex_unlock(&cwFilaTrava);
  return pendente;
}
// THE HOME'S LOAD (the "Carregando fileiras…" notice of the island) is the discovery cycle, not the
// rebuild of Continue watching alone. That one queries no addon at all, runs at every player exit
// (fecharSessao) and, if counted as load, it would swap the pill's card for the notice in the middle
// of the player's flight to the island (tests/ilha_voo_cw.sh). desc_montando still counts both: the
// profile switch waits for the right row.
int desc_tirar_continuar(const char *imdb, int temporada, int episodio) {
  char chave[192];
  if (!imdb || !imdb[0]) return 0;
  // The key is built the same way progresso.c builds it when recording (with season and episode when
  // there are any), otherwise the deleted line would be a different one.
  prog_chave(chave, sizeof chave, imdb, temporada, episodio);
  prog_remover(chave);
  prog_marcar_removido(imdb);
  return cat_tirar_continuar(imdb);
}

// THE ORDER OF THE ROW CANDIDATES, with the preferences of NOW.
//
// It was taken out of montar() to serve two questions with the same rule: the assembly
// (registrar=1: renames, registers in fileiras.c, and says in the log who won the guaranteed
// slot) and the check at the end of it, when the structure changed in the middle (registrar=0,
// with no side effect on fileiras.c): "with the new structure, would an assembly request a
// catalog this one did not request?". Two copies of the rule would diverge at the first change,
// and the check would start answering about an order that nobody assembles.
//
// `nFixas` is how many synthetic rows (Continue/Friends) already occupy the ceiling. It returns
// how many indexes of `decls` were written into `ordem`.
static int ordenarCandidatos(Decl *decls, int nDecl, int *ordem, int nFixas,
                             int registrar, int *tetoSaida) {
  int nOrdem = 0, j, k;
  char vistos[DECL_MAX];
  memset(vistos, 0, sizeof vistos);
  for (k = 0; k < nPrefOrdem; k++)
    for (j = 0; j < nDecl; j++)
      if (!vistos[j] && !strcmp(decls[j].chave, prefOrdem[k])) {
        ordem[nOrdem++] = j; vistos[j] = 1; break;
      }
  // INTERLEAVED BY ADDON, not in the order in which the manifests were read. It is the SAME defect
  // that the declaration quota solved one level down ("the defect is not the addon's nor its
  // manifest's: it is in whoever shares out the places"), and it came back here: the home only asks
  // for the first N of this list, and in raw order the N were all from the first addon.
  //
  // MEASURED on the owner's LG while investigating #37: 124 declared catalogs, 6 became rows, and
  // Xperience declares 72 and comes first. FrostView, with ONE catalog, sat at 124th and was never
  // requested. Whoever had just installed an addon had no way to see anything from it.
  //
  // Each addon takes its FIRST row before any addon takes its second; within the addon, the manifest
  // order. Whoever has a saved preference already left in the loop above and does not enter this
  // sharing.
  { int nAd2 = addons_n();
    for (;;) {
      int pegou = 0, i2;
      for (i2 = 0; i2 < nAd2; i2++) {
        const char *b = addons_base(i2);
        if (!b || !b[0]) continue;
        for (j = 0; j < nDecl; j++)
          if (!vistos[j] && decls[j].base[0] && !strcmp(decls[j].base, b)) {
            ordem[nOrdem++] = j; vistos[j] = 1; pegou = 1; break;
          }
      }
      if (!pegou) break;
    } }
  // Leftover: a declaration whose base matches no addon in the current list.
  for (j = 0; j < nDecl; j++) if (!vistos[j]) ordem[nOrdem++] = j;

  // The account's order goes over the local order, and the rule is UNION, not replacement:
  // catordem_unir moves to the front what the remote knows, in its order, and leaves everything else
  // at the end as it was. Applying the raw remote order would remove the catalogs that came to exist
  // after it was saved. That was the `{"localItems":54,"remoteItems":43}` of every boot on the
  // OLED65C9, with the home rewritten and never converging.
  if (catordem_tem_ordem() && nOrdem > 0) {
    const char *chaves[DECL_MAX];
    int saida[DECL_MAX], antes[DECL_MAX], q;
    for (q = 0; q < nOrdem; q++) chaves[q] = decls[ordem[q]].chave;
    memcpy(antes, ordem, sizeof(int) * (size_t)nOrdem);
    q = catordem_unir(chaves, nOrdem, saida, DECL_MAX);
    for (j = 0; j < q; j++) ordem[j] = antes[saida[j]];
    nOrdem = q;
  }

  // LOCAL ORDER OVER THE ACCOUNT'S, same union rule and one more reason: catordem.c is READ-ONLY
  // because the TV cannot push back (the lock is at the top of catordem.h). So without this
  // precedence, the order the person arranges here would be undone by the next sync.
  if (fil_tem_ordem() && nOrdem > 0) {
    const char *chaves[DECL_MAX];
    int saida[DECL_MAX], antes[DECL_MAX], q;
    for (q = 0; q < nOrdem; q++) chaves[q] = decls[ordem[q]].chave;
    memcpy(antes, ordem, sizeof(int) * (size_t)nOrdem);
    q = fil_unir(chaves, nOrdem, saida, DECL_MAX);
    for (j = 0; j < q; j++) ordem[j] = antes[saida[j]];
    nOrdem = q;
  }

  if (registrar) {
    // customTitles win over the manifest name. Applied to ALL candidates, not only to those requested:
    // this is the title the Settings screen shows, and showing the raw manifest name there while the
    // home shows the renamed one would be the same row with two names.
    for (k = 0; k < nOrdem; k++) {
      Decl *d = &decls[ordem[k]];
      int t;
      for (t = 0; t < nPrefTit; t++)
        if (!strcmp(prefTit[t].chave, d->chave)) {
          snprintf(d->titulo, sizeof d->titulo, "%s", prefTit[t].titulo);
          break;
        }
    }
    // REGISTERS ALL CANDIDATES, including the disabled ones and those below the limit. This is what lets
    // the Settings screen PROMOTE a catalog that does not enter today: if it listed only the requested
    // rows, the limit would become a cage, and nothing outside it could be chosen. The ceiling of the
    // registry is FIL_MAX of fileiras.h, not that of the drawn rows.
    // THE ADDON NAME AND THE TYPE GO ALONG: it is here, and only here, that they are known. The Settings
    // screen needs them to say where the row comes from. `-1` in items because at this point no catalog
    // has been requested yet; whoever knows the count is home.c.
    // #392: only with the addon list of THIS profile. Right after a switch the list is still the one of
    // the profile that left (the account answers a few seconds later). Registering it would dump the rows
    // of the new profile and add the other one's ("a ordem da Home muda quando volto ao principal").
    if (fil_passada_valida(&passadaVolta)) {
      for (k = 0; k < nOrdem && k < FIL_MAX; k++)
        fil_registrar_de(&passadaVolta, decls[ordem[k]].chave, decls[ordem[k]].titulo,
                         decls[ordem[k]].nomeAddon, decls[ordem[k]].tipo, -1);
      fil_gravar_registro();
    } else {
      printf("[fileiras] lista de addons ainda e de outro perfil: nada registrado\n");
      fflush(stdout);
    }
  }

  // ROW CEILING: the number chosen in Settings (7 by default), limited by the vector's CAT_FIL_MAX. It
  // cuts what will be REQUESTED over the network, not the drawing: seven rows must cost seven GETs,
  // otherwise the setting saves pixels and not work. The fixed ones make no GET and do not consume the
  // catalog quota.
  int teto = fil_limite() + nFixas;
  if (teto > CAT_FIL_MAX) teto = CAT_FIL_MAX;
  if (tetoSaida) *tetoSaida = teto;

  // ONE GUARANTEED SLOT PER ADDON, and it comes AFTER the two orders.
  //
  // The per-addon sharing (above) only governs what the account does not order, and that was not
  // enough: MEASURED on the owner's LG with the seven addons, the six rows stayed the account's ones and
  // FrostView, a catalog just installed, stayed invisible. The account's order alone already has more
  // than six catalogs, so the budget runs out before the sharing is reached. I had said in issue #37 that
  // the sharing solved it; it did not, and the fix is published there.
  //
  // Here the rule is stronger and the price is stated: an addon that would have ZERO rows takes the place
  // of an addon that already has more than one, as late as possible within the window. This deliberately
  // changes an order the person arranged in the web app. What is gained is the guarantee that installing
  // an addon shows something from it, which is the question the issue raises. Whoever already appears
  // does not lose their place; what is lost is the SECOND row of whoever has two.
  //
  // RESTRICTED on 24/09, owner's decision (the rule and the reasons are in cotacat.h, cota_vaga_garantida):
  // only for a NEW addon, never over one's own order, never with a disabled row. On the C9 it put Pluto TV,
  // Minha TV, FrostView and Fenix TV (off in the account), and Meu Futebol, which the owner had taken off
  // the home, in positions 11 to 13 of an order arranged by hand.
  { int nAd3 = addons_n(), q, c, dadas;
    static int addonDe[DECL_MAX];
    static char deslig[DECL_MAX];
    CotaAddon ad[16];
    int vagaAd[16], vagaCand[16];
    if (nAd3 > 16) nAd3 = 16;
    for (c = 0; c < nDecl; c++) {
      addonDe[c] = -1;
      deslig[c] = (char)desligada(&decls[c]);
      for (q = 0; q < nAd3; q++) {
        const char *b = addons_base(q);
        if (b && b[0] && decls[c].base[0] && !strcmp(decls[c].base, b)) { addonDe[c] = q; break; }
      }
    }
    for (q = 0; q < nAd3; q++) {
      ad[q].ativo = addons_ativo(q);
      // NEW: this profile has never seen its row (fileiras.c), and none of the ones declared now is disabled,
      // on the TV, in the account, or swallowed by a collection. A disabled one is a decision about the addon.
      ad[q].novo = ad[q].ativo && fil_addon_novo(addons_id_manifesto(q), addons_base(q));
      for (c = 0; c < nDecl && ad[q].novo; c++)
        if (addonDe[c] == q && deslig[c]) ad[q].novo = 0;
    }
    dadas = cota_vaga_garantida(ordem, nOrdem, addonDe, deslig, ad, nAd3,
                                teto - nFixas, fil_tem_ordem(), vagaAd, vagaCand, 16);
    if (registrar)
      for (q = 0; q < dadas && q < 16; q++) {
        int pos = 0;
        while (pos < nOrdem && ordem[pos] != vagaCand[q]) pos++;
        printf("[desc] vaga garantida (addon novo): %s entra em %d (%s)\n",
               addons_nome(vagaAd[q]), pos, decls[vagaCand[q]].titulo);
      }
  }

  // A new manifest response does not change the structure the person already accepted. As long as the
  // owner/profile/language/config signature stays valid, the snapshot keys come FIRST, in its order. The
  // user can explicitly add a row in Settings, which invalidates the signature and frees the next assembly.
  // We still register all declarations in fileiras.c above, to allow that choice later.
  //
  // PRIORITY, NOT FILTER (#195). The rest of the candidates go AFTER them, not outside: with the whole
  // snapshot answering, the ceiling fills before reaching them (the same home as before). But a snapshot
  // key that failed, came back empty, was swallowed by a collection or disappeared from the manifest no
  // longer leaves its place empty forever. MEASURED in the .tpk 1.6.1 (@tonyh89): "0 pedido(s) ... 1 de 16
  // fileira(s)" with 16 catalogs in the order, lap after lap: the 6 snapshot keys had been swallowed, and
  // the other 9 were never requested.
  if (homeestado_contexto_valido()) {
    int w = 0, resto[DECL_MAX], nResto = 0;
    for (k = 0; k < nOrdem; k++) {
      const Decl *d = &decls[ordem[k]];
      if (homeestado_tem_fileira(d->chave)) ordem[w++] = ordem[k];
      else resto[nResto++] = ordem[k];
    }
    nOrdem = w;
    // The accepted snapshot defines the stable order. The manifest may reorder its declarations between
    // cycles without representing a choice of the user.
    for (k = 1; k < nOrdem; k++) {
      int atual = ordem[k];
      int rank = rankSnapshot(decls[atual].chave), j = k;
      while (j > 0) {
        int anterior = rankSnapshot(decls[ordem[j - 1]].chave);
        if (anterior <= rank) break;
        ordem[j] = ordem[j - 1]; j--;
      }
      ordem[j] = atual;
    }
    for (k = 0; k < nResto; k++) ordem[nOrdem++] = resto[k];
  }
  return nOrdem;
}

// THE DECLARATIONS OF THE LAST ASSEMBLY, outside montar(). They were `static` inside it; they moved out
// so that estruturaNovaPedeRede can redo the choice at the end of the same cycle. Only montar() writes,
// and only on its thread.
static Decl declsMontagem[DECL_MAX];
static int nDeclsMontagem;
// 1 for each declaration that became a network request in this cycle.
static char declPedida[DECL_MAX];

// REQUESTS THAT DID NOT BECOME A ROW, BUT STAY IN THE STRUCTURE (#195).
//
// The homeestado snapshot prioritizes the keys it stores. Up to 1.6.2 it FILTERED: only snapshot keys
// were requested. A catalog that failed once (503 or timeout without a previous batch, or an empty
// response) stayed out of the snapshot, the next one in order took its place, and from then on what
// failed was never requested again, until the person touched some setting. Measured: Bharat Binge
// answers 503 to the burst of requests, and "Netflix India" comes back empty. These enter the snapshot
// in the position they would have had, so that the next cycle requests them again before the substitute.
// Only the discovery thread touches this.
typedef struct { char chave[192]; int pos; } PendSnap;
static PendSnap pendSnap[CAT_FIL_MAX];
static int nPendSnap;

static void pendSnapGuardar(const char *chave, int pos) {
  int k;
  for (k = 0; k < nPendSnap; k++) if (!strcmp(pendSnap[k].chave, chave)) return;
  if (nPendSnap >= CAT_FIL_MAX) return;
  snprintf(pendSnap[nPendSnap].chave, sizeof pendSnap[0].chave, "%s", chave);
  pendSnap[nPendSnap].pos = pos;
  nPendSnap++;
}

// Writes the snapshot with the published rows AND the pending ones in their positions. The keys are
// enough for homeestado; the rest of CatFileira is left zeroed.
static int salvarSnapshot(const CatFileira *fils, int n, unsigned geracao) {
  static CatFileira todas[CAT_FIL_MAX];
  int i, k, m = 0;
  if (nManiFalhouVolta > 0) {
    printf("[desc] snapshot da home nao gravado: %d manifesto(s) sem resposta "
           "nesta volta\n", nManiFalhouVolta);
    fflush(stdout);
    return 0;
  }
  for (i = 0; i <= n && m < CAT_FIL_MAX; i++) {
    for (k = 0; k < nPendSnap && m < CAT_FIL_MAX; k++)
      if (pendSnap[k].pos == i || (i == n && pendSnap[k].pos > n)) {
        int t, ja = 0;
        for (t = 0; t < n && !ja; t++) if (!strcmp(fils[t].chave, pendSnap[k].chave)) ja = 1;
        if (ja) continue;
        memset(&todas[m], 0, sizeof todas[m]);
        snprintf(todas[m].chave, sizeof todas[m].chave, "%s", pendSnap[k].chave);
        m++;
      }
    if (i < n && m < CAT_FIL_MAX) todas[m++] = fils[i];
  }
  { double t0 = cat_relogio_ms();
    int r = 0;
    DESC_PUBLICAR(r = homeestado_salvar_se_geracao(todas, m, geracao));
    printf("[perf] snapshot da home: %d fileiras em %.1f ms\n", m, cat_relogio_ms() - t0);
    fflush(stdout);
    return r; }
}

// Is the SOURCE (owner, profile, language, addons) still the same as when the cycle started? Only that
// makes the fetched data unusable. homeestado_geracao is called so the log says, right then, what changed.
static int fonteIntacta(const HomeContexto *ini) {
  HomeContexto c;
  (void)homeestado_geracao();
  homeestado_contexto(&c);
  return descSessaoAtual() && !(homeestado_mudancas(ini, &c) & HOMEESTADO_MUDOU_FONTE);
}

// WITH THE CURRENT STRUCTURE, WOULD A NEW ASSEMBLY REQUEST SOMETHING THIS ONE DID NOT REQUEST?
//
// It redoes montar()'s choice: same order (ordenarCandidatos), same filter (disabled, which already
// includes the collection that swallows), same ceiling. It walks the candidates the way the round loop
// walks them. A candidate that already became a row occupies a slot; a requested candidate that did not
// answer is skipped (the assembly also skipped it and went on); the first one that was NEVER requested is
// the answer "yes", with its name in `qual` for the log.
//
// Cases this separates: a new collection swallowing rows (the ceiling opens a slot for catalogs that were
// left out), a row turned back on or promoted by the account's order, a higher limit. An order changed
// among rows already fetched, a hidden row and a lower limit give "no": the networkless reassembly
// resolves it.
static int estruturaNovaPedeRede(const CatFileira *fils, int nFils,
                                 char *qual, size_t tamQual) {
  int ordem[DECL_MAX], nOrdem, teto = 0, nFixas = 0, cheias, k, t;
  if (qual && tamQual) qual[0] = 0;
  if (nDeclsMontagem < 1) return 0;
  for (t = 0; t < nFils; t++)
    if (!strcmp(fils[t].chave, "continue_watching") ||
        !strcmp(fils[t].chave, "social_activity") ||
        !strcmp(fils[t].chave, "scout")) nFixas++;
  lerPrefs();
  nOrdem = ordenarCandidatos(declsMontagem, nDeclsMontagem, ordem, nFixas, 0, &teto);
  cheias = nFixas;
  for (k = 0; k < nOrdem && cheias < teto; k++) {
    const Decl *d = &declsMontagem[ordem[k]];
    int repetida = 0;
    if (desligada(d)) continue;
    for (t = 0; t < k && !repetida; t++)
      if (!strcmp(declsMontagem[ordem[t]].chave, d->chave)) repetida = 1;
    if (repetida) continue;
    for (t = 0; t < nFils; t++) if (!strcmp(fils[t].chave, d->chave)) break;
    if (t < nFils) { cheias++; continue; }
    if (declPedida[ordem[k]]) continue;
    if (qual && tamQual) snprintf(qual, tamQual, "%s", d->titulo);
    return 1;
  }
  return 0;
}

static unsigned long long descAgoraMs(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)t.tv_nsec / 1000000ull;
}

// --- TRAKT WATCHLIST AND COLLECTION, IN PARALLEL AND ON SCREEN AS SOON AS THEY ARRIVE ---
//
// They used to be fetched at the END of montar(), after all the manifests and all the catalogs, and only
// entered the screen with the full publication. MEASURED on the owner's C9 (1.4.6-dev): "[trakt]
// watchlist: 112" and "collection: 98" at 360 s, 45 s after choosing the profile (the "Trakt demorou
// muito para aparecer"), while the two responses depend on no addon at all.
//
// Now their own thread fetches them at the first instant of the cycle, and montar() puts them on screen
// at the first point where they are ready: inside each partial publication (empty or partial screen), or,
// with a whole home on screen, via cat_mesclar_listas, which only marks and adds, without replacing a row.
// At the end they enter the batch as before (same place, same order), and the full publication is what
// prunes whatever left the list.
//
// The thread is DETACHED and the request has an owner: a montar() that gives up midway (condemned cycle)
// drops the request, and whoever finishes last frees it.
#define LISTA_TRAKT_MAX TRAKT_LISTA_MAX
typedef struct {
  CatItem *wl, *col;
  int nWl, nCol;
  int pronto, largado;
  NvPerfilSessao sessao;
} ListasTrakt;
static pthread_mutex_t listasTrava = PTHREAD_MUTEX_INITIALIZER;

static void listasLiberar(ListasTrakt *j) {
  if (!j) return;
  free(j->wl); free(j->col); free(j);
}

static int listaGuardada(CatItem *v, int max, int fonte, int colecao) {
  int n = 0;
  for (int i = 0; v && i < cat_n() && n < max; i++) {
    const CatItem *c = cat_item(i);
    if (!c || (colecao ? !c->naColecao : !(c->listaFontes & (1u << fonte)))) continue;
    int j;
    for (j = 0; j < n; j++) if (!strcmp(v[j].imdb, c->imdb)) break;
    if (j == n) v[n++] = *c;
  }
  return n;
}

static CatItem *listaBuscar(const char *qual, int *n) {
  CatItem *v = NULL, *menor;
  *n = trakt_lista_cresc(qual, &v, LISTA_TRAKT_MAX);
  int accepted = *n >= 0;
  if (*n < 0 && descSessaoAtual()) {
    free(v);
    v = malloc(sizeof *v * (size_t)LISTA_TRAKT_MAX);
    // Failed/partial remote reads retain this session's complete membership.
    *n = listaGuardada(v, LISTA_TRAKT_MAX, AJ_SALVOS_TRAKT, strcmp(qual, "watchlist") != 0);
  }
  int before = 0, kept = 0;
  for (int i = 0; i < cat_n(); i++) {
    const CatItem *c = cat_item(i);
    if (!c || (!strcmp(qual, "watchlist") ? !(c->listaFontes & (1u << AJ_SALVOS_TRAKT)) : !c->naColecao)) continue;
    int j;
    for (j = 0; j < i; j++) {
      const CatItem *p = cat_item(j);
      if (p && !strcmp(p->imdb, c->imdb) && (!strcmp(qual, "watchlist")
          ? (p->listaFontes & (1u << AJ_SALVOS_TRAKT)) : p->naColecao)) break;
    }
    if (j < i) continue;
    before++;
    for (j = 0; j < *n; j++) if (!strcmp(v[j].imdb, c->imdb)) { kept++; break; }
  }
  printf("[library-sync] source=trakt-%s profile=%d added=%d removed=%d kept=%d accepted=%d\n",
         qual, perfis_ativo(), *n - kept, before - kept, kept, accepted);
  if (*n <= 0) { free(v); *n = 0; return NULL; }
  menor = realloc(v, sizeof(CatItem) * (size_t)*n);
  return menor ? menor : v;
}

static void *fioListas(void *u) {
  ListasTrakt *j = u;
  int nw = 0, nc = 0;
  CatItem *wl = NULL, *col = NULL;
  if (descSessaoVincular(j->sessao)) {
    wl = listaBuscar("watchlist", &nw);
    if (descSessaoAtual()) col = listaBuscar("collection", &nc);
  }
  pthread_mutex_lock(&listasTrava);
  if (j->largado) {
    pthread_mutex_unlock(&listasTrava);
    free(wl); free(col); free(j);
    return NULL;
  }
  j->wl = wl; j->nWl = nw; j->col = col; j->nCol = nc;
  j->pronto = 1;
  pthread_mutex_unlock(&listasTrava);
  return NULL;
}

// NULL if even the thread could not be created: montar() fetches at the end, on its own thread.
static ListasTrakt *listasLargar(void) {
  ListasTrakt *j = calloc(1, sizeof *j);
  pthread_t t;
  if (!j) return NULL;
  j->sessao = descSessao();
  if (pthread_create(&t, NULL, fioListas, j) != 0) { free(j); return NULL; }
  pthread_detach(t);
  return j;
}

static int listasProntas(ListasTrakt *j) {
  int r;
  if (!j) return 0;
  pthread_mutex_lock(&listasTrava);
  r = j->pronto;
  pthread_mutex_unlock(&listasTrava);
  return r;
}

// Whoever gives up a cycle drops the request: if the thread has already finished, it frees it here;
// otherwise it frees it when it finishes.
static void listasAbandonar(ListasTrakt *j) {
  int pronto;
  if (!j) return;
  pthread_mutex_lock(&listasTrava);
  pronto = j->pronto;
  if (!pronto) j->largado = 1;
  pthread_mutex_unlock(&listasTrava);
  if (pronto) listasLiberar(j);
}

// PARTIAL PUBLICATION, with the Trakt lists (if they already arrived) at the tail. `n` is the size of the
// real batch. The lists go after it as a draft: the next row writes over them, and the following
// publication copies them again. With the batch out of space and no memory to grow, it publishes without
// the lists: they come back next time.
static void publicarParcial(CatItem **lote, int *cap, int n,
                            const CatFileira *fils, int nf, ListasTrakt *j,
                            int *listasNaTela) {
  int extra = 0;
  if (listasProntas(j)) extra = j->nWl + j->nCol;
  if (extra && n + extra > *cap) {
    CatItem *maior = realloc(*lote, sizeof(CatItem) * (size_t)(n + extra));
    if (maior) { *lote = maior; *cap = n + extra; } else extra = 0;
  }
  if (extra) {
    if (j->nWl) memcpy(*lote + n, j->wl, sizeof(CatItem) * (size_t)j->nWl);
    if (j->nCol) memcpy(*lote + n + j->nWl, j->col, sizeof(CatItem) * (size_t)j->nCol);
    if (listasNaTela && !*listasNaTela) {
      *listasNaTela = 1;
      printf("[desc] listas do Trakt na tela junto das fileiras: %d + %d\n", j->nWl, j->nCol);
      marco("listas do trakt na tela");
    }
  }
  publicarMontagem(*lote, n + extra, fils, nf);
  parcialNaTela = 1;
}

typedef struct { int refs, pronto, semFio, n; CatItem itens[8]; NvPerfilSessao sessao; } SocialFio;
static void socialSoltar(SocialFio *f) {
  if (f && __atomic_sub_fetch(&f->refs, 1, __ATOMIC_ACQ_REL) == 0) free(f);
}
static void socialLer(SocialFio *f) {
  if (!descSessaoVincular(f->sessao)) return;
  // "Recursos sociais" off: no Trakt feed, no Nuvio friends.
  if (!ajustes_social()) { f->n = 0; return; }
  f->n = trakt_social(f->itens, 8);
  if (descSessaoAtual()) {
    f->n = recomenda_social_mesclar_sessao
         ? recomenda_social_mesclar_sessao(f->itens, f->n, 8, f->sessao)
         : recomenda_social_mesclar(f->itens, f->n, 8);
  } else f->n = 0;
}
static void *fioSocial(void *u) {
  SocialFio *f = u;
  socialLer(f);
  __atomic_store_n(&f->pronto, 1, __ATOMIC_RELEASE);
  socialSoltar(f);
  return NULL;
}
static SocialFio *socialLargar(void) {
  SocialFio *f = calloc(1, sizeof *f);
  pthread_t fio;
  if (!f) return NULL;
  f->refs = 2; f->sessao = descSessao();
  if (pthread_create(&fio, NULL, fioSocial, f) == 0) pthread_detach(fio);
  else { f->refs = 1; f->semFio = 1; }
  return f;
}

// One wait per run, PLUS one per profile switch (desc_esperar_conta). The switch resets the account cycle
// (sync_perfil_pronto = 0), and a cycle requested right after would read the addon list still empty,
// publishing a thin catalog over the rows and saving it as the profile's cache (#488).
static int jaEsperou, esperaContaPendente;
void desc_esperar_conta(void) { esperaContaPendente = 1; }
static void esperarConta(unsigned minhaGeracao) {
  static NvPerfilSessao sessaoEsperada;
  int k, deTroca = esperaContaPendente;
  if (deTroca) { esperaContaPendente = 0; jaEsperou = 0; }
  if (sessaoEsperada != descSessao()) jaEsperou = 0;
  if (jaEsperou || !esperaAddons || !esperaAddons()) return;
  {
    Uint32 desde = 0;
    jaEsperou = 1;
    sessaoEsperada = descSessao();
    printf("[desc] esperando a conta (addons, colecoes, ordem) antes de montar a Home\n"); fflush(stdout);
    while (minhaGeracao == montagemGeracao && (k = esperaAddons()) != 0) {
      if (k == 2) {   // perfil ja escolhido: o prazo corre
        if (!desde) desde = SDL_GetTicks();
        else if (SDL_GetTicks() - desde > 10000u) break;
      }
      SDL_Delay(50);
    }
    printf("[desc] conta pronta: %d addon(s) (espera encerrada)\n", addons_n()); fflush(stdout);
  }
  // Condemned midway: the cycle that replaces it still has to wait for the account.
  if (deTroca && minhaGeracao != montagemGeracao) esperaContaPendente = 1;
}
// Casa (05/12/2026): Scout (scout.inc, included at the end of this file).
#define SCOUT_MAX 10
static void scoutLargar(void);
static int scoutOcupado(void);
static int scoutCopiar(CatItem *dst, int max);
// Casa (2026-12-15): upcoming movies row (embreve.inc, included at the end of this file). It goes below Continue
// Watching and the first EMBREVE_DEPOIS catalog rows: a new Home does not open on it, and it is not lost at the bottom.
#define EMBREVE_MAX 20
#define EMBREVE_DEPOIS 3
static void emBreveLargar(void);
static int emBreveEsperando(void);
static int emBreveCopiar(CatItem *dst, int max);
static int emBrevePosicao(const CatFileira *f, int n) {
  int i, cat = 0;
  for (i = 0; i < n; i++) {
    if (f[i].base[0] && !(heroAlimChave[0] && !strcmp(f[i].chave, heroAlimChave))) cat++;
    if (cat >= EMBREVE_DEPOIS) return i + 1;
  }
  return n;
}

static void *montar(void *u) {
  // The batch also grows: it was sized by CAT_MAX and therefore inherited the same arbitrary ceiling.
  int cap = 128;
  CatItem *lote = malloc(sizeof(CatItem) * (size_t)cap);
  int n = 0, i;
  int nContinuar = 0, nSocial = 0;
  unsigned socialGeracao;
  unsigned minhaGeracao = montagemGeracao;
  if (!descSessaoVincular(montagemSessao)) {
    printf("[desc] volta largada: a sessao do perfil mudou antes de ela comecar\n");
    fflush(stdout);
    free(lote); buscandoSoltar(); descTentarAbertura(); return NULL;
  }
  // THE CONTEXT THIS CYCLE FETCHES IN, in parts (see homeestado.h). The identity is valid from the start:
  // Trakt is read right below. The addons are recaptured at the instant the list is read, and the structure
  // at the instant the order is decided. The end compares against THOSE instants.
  HomeContexto ctxIni;
  char donoIni[64];
  (void)homeestado_geracao();
  homeestado_contexto(&ctxIni);
  snprintf(donoIni, sizeof donoIni, "%s", sessao_usuario() ? sessao_usuario() : "");
  // PUBLISH IN PARTS ONLY DURING THE CATALOG STARTUP.
  //
  // Row-by-row publication exists so that the FIRST home appears early. In a later cycle (a sync that brought
  // addons, a requested reassembly, the 5 min cycle) it is the opposite: the home that was complete on screen
  // shrinks to two rows and grows again. MEASURED in this LG's log: "[home] 13 fileiras na tela" followed by
  // "6", "8", "9", "11", "13", "14"... It was the owner's "it keeps reloading". With something on screen, the
  // cycle assembles silently and publishes ONCE at the end, and only if it changed (see the signature).
  // Only CW/social on screen is not yet a complete home. The CW thread may publish them before this cycle and,
  // with cat_n()>0, would hold the first ready row until the last catalog finished. A coherent reading under
  // pubTrava avoids taking the transient n==0 of a block swap for an empty screen. Lists, collections and any
  // ready catalog keep the silent mode.
  // A PARTIAL screen (interrupted cycle) keeps growing: parcialNaTela.
  int progressivo = cat_home_apenas_fixas() || parcialNaTela;
  // The Trakt lists have already gone to the screen in this cycle (in parts or merged).
  int listasNaTela = 0;
  // Batch size at the last partial publication of THIS cycle; -1 = none.
  int nPublicado = -1;
  // Where the cycle was when it was condemned, for the log line.
  const char *ondeParou = "";
  ListasTrakt *listas = NULL;
  SocialFio *social = NULL;
  // Version of the addon list that maniLargar saw. See the relargar in the reading.
  unsigned versaoLargada;
  (void)u;
  pthread_mutex_lock(&cargaTrava);
  memset(&carga, 0, sizeof carga); cargaDesde = SDL_GetTicks();
  pthread_mutex_unlock(&cargaTrava);
  if (!lote) { buscandoSoltar(); return NULL; }

  // The "continue watching" comes FIRST and from Trakt. The home uses the first positions of the catalog in
  // that row, so the order here is what defines what appears there: history has to win over recommendations.
  marco("montar: inicio");
  nManiFalhouVolta = 0; nPendSnap = 0;     // ver salvarSnapshot
  // ONE-TIME CLEANUP OF #197 (fileiras.c, fil_migrar_197). Only with the account's order in hand: it is the
  // proof of choice that the cleanup uses. Without it, the cleanup waits for the cycle in which the order
  // arrives. After the first time it is just an integer check.
  { int nc = catordem_n();
    if (nc > 0) {
      const char **lig = (const char **)malloc(sizeof *lig * (size_t)nc);
      int q, m = 0;
      if (lig) {
        for (q = 0; q < nc; q++) {
          const char *ch = catordem_chave(q);
          if (ch[0] && !catordem_oculta(ch, ch)) lig[m++] = ch;
        }
        // Mudou algo: gravar() sobe fil_revisao e a home remonta sozinha.
        fil_migrar_197(lig, m);
        free(lig);
      }
    } }
  // The local window stays visible while the account confirms the progress. Capture the PUBLISHED generation
  // together with the copy: a rebuild in flight is not yet part of this batch, and it needs to survive each
  // publication of the catalogs.
  if (nv_perfil_sessao_travar(descSessao())) {
    pthread_mutex_lock(&cwPubTrava);
    nContinuar = cat_copiar_fileira("continue_watching", lote, CONT_MAX, NULL);
    __atomic_store_n(&cwGerMontar, cwGerNaTela, __ATOMIC_RELAXED);
    pthread_mutex_unlock(&cwPubTrava);
    nv_perfil_sessao_destravar();
  }
  n = nContinuar;
  // Priority is to drop Continue first, not to make the rest wait for it. The existing thread publishes the row
  // as soon as it is ready, in front of the catalog rows that have already arrived.
  desc_refazer_continuar();
  socialGeracao = recomenda_geracao();
  social = socialLargar();
  scoutLargar();
  emBreveLargar();   // Casa (2026-12-15): in parallel with the catalogs, so it is usually ready when they are
  // THE MANIFESTS START ARRIVING NOW, not six seconds from now. See the header of maniLargar: they do not depend
  // on Trakt, and they were the 7 s block right after it.
  versaoLargada = addons_versao();
  cargaFase(1);
  maniLargar();
  // The Trakt watchlist and collection too: see ListasTrakt.
  listas = listasLargar();
  // CONDEMNED CYCLE GOES HERE, and not at the end. desc_repetir (credential, language, addons after the list is
  // read) changes montagemGeracao, and a cycle with the old generation was already destined for the end-of-cycle
  // discard, only it got there after paying for all the manifests and catalogs. MEASURED on the owner's C9: 45 s
  // of a cycle nobody was going to see. The points below are the safe ones: outside the lock, with no catalog
  // thread waiting for whoever leaves.
#define CONDENADA(onde) ((minhaGeracao != montagemGeracao || !descSessaoAtual()) ? (ondeParou = (onde), 1) : 0)
  // THE TRAKT LISTS AS SOON AS THEY ARRIVE, at any safe point. With the whole home on screen (silent cycle) it
  // only marks and adds. In parts, they enter at the tail of the next publication (or of this one, if there was
  // already one).
#define LISTAS_SE_PRONTAS() do { \
    if (!listasNaTela && listasProntas(listas) && listas->nWl + listas->nCol > 0 && \
        minhaGeracao == montagemGeracao && fonteIntacta(&ctxIni)) { \
      if (!progressivo) { \
        listasNaTela = 1; \
        if (listas->nWl) descCatMesclar(listas->wl, listas->nWl); \
        if (listas->nCol) descCatMesclar(listas->col, listas->nCol); \
        marco("listas do trakt na tela"); \
      } else if (n == nPublicado || n == 0) { \
        /* Only with the batch equal to the one on screen: the draft tail must not \
           cover an item that has not been published yet. */ \
        if (nPublicado < 0) nFileirasMontadas = 0; \
        nPublicado = n; \
        publicarParcial(&lote, &cap, n, filsMontadas, nFileirasMontadas, \
                        listas, &listasNaTela); \
      } \
    } } while (0)
  // Publishing the local cache does not wait for any of the remote sources.
  if (nContinuar > 0 && progressivo && minhaGeracao == montagemGeracao &&
      fonteIntacta(&ctxIni)) {
    CatFileira *f0 = &filsMontadas[0];
    memset(f0, 0, sizeof *f0);
    snprintf(f0->chave, sizeof f0->chave, "continue_watching");
    snprintf(f0->titulo, sizeof f0->titulo, "Continuar assistindo");
    snprintf(f0->tipo, sizeof f0->tipo, "movie");
    f0->ini = 0; f0->n = nContinuar;
    nFileirasMontadas = 1;
    nPublicado = n;
    publicarParcial(&lote, &cap, n, filsMontadas, 1, listas, &listasNaTela);
    marco("continuar assistindo na tela");
  }
  LISTAS_SE_PRONTAS();
#define GARANTE(quantos) do { \
    if (n + (quantos) > cap) { \
      int novoCap = cap; \
      CatItem *maior; \
      while (novoCap < n + (quantos)) novoCap *= 2; \
      maior = realloc(lote, sizeof(CatItem) * (size_t)novoCap); \
      if (maior) { lote = maior; cap = novoCap; } \
    } } while (0)

  // The rows come from the CATALOGS declared in the addons' manifests, not from a fixed list. The
  // order, what is left out and the names follow the web's algorithm (sortAndFilterRowsInternal),
  // with the preferences read from art/fileiras.txt.
  {
    // static: 256 entries exceed 200 KB, and that does not fit comfortably in a thread's stack.
    // montar() runs once and in a single thread, so there is no reentry that this would break.
    Decl *decls = declsMontagem;
    int nDecl = 0, k;
    // static: 40 KB. montar() roda num fio so por vez (ver declsMontagem).
    static CatFileira fil[CAT_FIL_MAX];
    int nFil = 0;
    // Row 0 is "Continuar assistindo", which was already assembled above. It is SYNTHETIC: it is not
    // in the web's order and cannot be turned off by key. In the app it exists whenever there is progress.
    if (nContinuar > 0) {
      CatFileira *f0 = &fil[nFil++];
      memset(f0, 0, sizeof *f0);
      snprintf(f0->chave,  sizeof f0->chave,  "continue_watching");
      snprintf(f0->titulo, sizeof f0->titulo, "Continuar assistindo");
      snprintf(f0->tipo,   sizeof f0->tipo,   "movie");
      f0->ini = 0; f0->n = nContinuar;
    }


    lerPrefs();
    // Zeroes BEFORE reading the manifests: each catalog with search registers itself there, at the moment
    // it is read.
    desc_alvos_busca_zerar();
    foraCotaSoltar();
    nSoBuscaVolta = 0;
    // No `nDecl < DECL_MAX` in the loop: with the vector full, the next addon's manifest was not even
    // downloaded, and AIOStreams and Akashi TV were invisible to the whole app just because Xperience,
    // read earlier, declares 605 catalogs. lerManifesto already stops WRITING by itself when it fills up.
    //
    // WAITS FOR THE ACCOUNT'S ADDONS before reading the list. This cycle starts at startup, and the sync
    // only delivers the profile's addons after the person chooses it. Read empty, the cycle asked for 0
    // catalogs and PUBLISHED 2 rows over the 7 of the cache (and saved the smaller cache), and the Home was
    // rebuilt twice more: 2, 4, 9, 15 rows arriving at once, with no notice on the island (every startup on
    // the owner's TCL since the afternoon of 05/10/2026; on the good ones the addons arrived earlier:
    // "7 ad13 A 15"). While the profile has not been chosen it waits with no deadline (the screen is the
    // profiles one); after that, up to 10 s.
    // Without an account, a failed sync or a requested reassembly, it goes on as before.
    // One wait per run: an account with no addons at all pays the 10 s once.
    // Whichever ends first: the arrival of the addons, or any requested reassembly (the sync asks for one
    // when applying the account: montagemGeracao changes).
    // The app is the one that knows about accounts and profiles (desc_espera_addons_definir): the tests that
    // compile this file alone have no session and no profiles.
    esperarConta(minhaGeracao);
    // THE ADDON LIST IS READ HERE. Marking the instant is what allows saying, at the end, whether a
    // reassembly request that arrived midway was already served by this cycle. See geracaoPedida.
    pthread_mutex_lock(&listaTrava);
    geracaoLida = geracaoPedida;
    listaLidaNaVolta = 1;
    { HomeContexto c; homeestado_contexto(&c); ctxIni.addons = c.addons; }
    pthread_mutex_unlock(&listaTrava);
    // THE LIST CHANGED SINCE THE START (the sync delivered the profile's addons with the cycle already
    // running, the case of choosing a profile): the parallel downloads were of the OLD list's URLs, and each
    // addon of the new list fell into lerManifesto's serial rede_baixar, one at a time, up to 20 s each.
    // MEASURED on the owner's C9: 30 s between "trakt atividade dos amigos" and "manifestos lidos" with 12
    // addons. It starts the downloads again with the current list. The cache by URL+version is the same, and
    // the threads of the old start leave by themselves (maniGeracao).
    if (addons_versao() != versaoLargada) {
      printf("[desc] lista de addons mudou desde a largada: manifestos da lista "
             "nova em paralelo\n");
      fflush(stdout);
      versaoLargada = addons_versao();
      maniLargar();
    }
    // EVERY ADDON HAS ITS MANIFEST READ, and the `addons_tem_catalogo(i)` guard that was here was REMOVED on
    // purpose.
    //
    // It was circular: the capability it consults comes OUT OF this same manifest. While nobody opened the
    // addons screen in Settings, the capability stayed at the optimistic assumption (1) forever, so the guard
    // never cut anything and the loop read them all: the right behavior, by accident. When the capabilities
    // started to be learned at startup (addons_manifesto_lido), the accident ended: from the SECOND cycle on,
    // an addon with catalogo=0 would have stopped having its manifest read.
    //
    // AND THAT WOULD BREAK SEARCH, which is the point. The search targets are registered inside lerManifesto
    // (see desc_alvo_busca there), and desc_alvos_busca_zerar() clears the list at the start of each cycle: an
    // addon that declares a searchable catalog without declaring the "catalog" resource (a real addon, and a
    // sloppy one about it) would lose its targets on the second cycle, and search would get smaller with
    // nothing saying why.
    //
    // THE CATALOG THAT DOES NOT APPEAR ON THE HOME STAYS ACTIVE FOR SEARCH. That is the rule, and it does not
    // depend on the ceiling, the order or the on/off switch: whoever filters rows is the rounds loop further
    // below, and it works on `decls`, never on the targets. An addon with no catalog at all returns zero Decl
    // and registers no target, so the cost of reading its manifest is one request per cycle and nothing more.
    //
    // PER-ADDON QUOTA, and not "first to arrive takes everything".
    //
    // The DECL_MAX ceiling was shared out by order: whoever was read first spent as many places as it wanted.
    // Xperience declares 605 catalogs and is second in the list, so it alone took the 256, and EVERY addon after
    // it was left with ZERO declarations: manifest read (search works), but no catalog that could become a row.
    // Measured on this TV: the 6 catalog rows of the home were all from Xperience, and AIOStreams, Akashi TV and
    // Bingecat had none. It was the Bingecat report that exposed this, but the defect is not the addon's nor its
    // manifest's: it is in whoever shares out the places.
    //
    // Raising the ceiling does not solve it: 605 from a single addon blows past any reasonable number, and the
    // vector is static. Sharing it out solves it.
    //
    // The arithmetic: each addon has the right to DECL_MAX/n. Whoever declares less than the quota leaves the
    // leftover for the FOLLOWING ones (`folga`), so nothing is lost when there is a small addon: OpenSubtitles
    // declares no catalog at all and passes its whole quota on. One pass only, without rereading the manifest:
    // rereading would cost one network request per addon.
    versaoManifestos = addons_versao();
    passadaVolta = fil_passada_ler();
    { int nAd = addons_n();
      int cota = nAd > 0 ? DECL_MAX / nAd : DECL_MAX;
      int folga = 0;
      if (cota < 1) cota = 1;
      for (i = 0; i < nAd; i++) {
        int teto = cota + folga;
        int lidos, real = 0, promovidos = 0;
        LISTAS_SE_PRONTAS();
        if (CONDENADA("lendo os manifestos")) goto condenada;
        if (teto > DECL_MAX - nDecl) teto = DECL_MAX - nDecl;
        lidos = lerManifesto(i, addons_base(i), decls + nDecl, teto,
                             addons_ativo(i), &real, &promovidos, versaoManifestos);
        nDecl += lidos;
        folga = lidos < cota + folga ? cota + folga - lidos : 0;
        // ISSUE #42(a): the usual line ("N catalogo(s) declarado(s)") did not say whether N was the addon's TOTAL or
        // only what the quota let through. Whoever read the log saw "8 catalogo(s)" and had no way of knowing that
        // the addon declared 40. `real` (the total the manifest really has, counted in lerManifesto even after `saida`
        // fills up) makes the cut visible and states the missing number.
        if (!addons_ativo(i))
          printf("[desc]   %s: desligado na conta, nenhum catalogo vira fileira\n",
                 addons_nome(i));
        else if (real > lidos)
          printf("[desc]   %s: %d catalogo(s) declarado(s) (cota %d, "
                 "manifesto tem %d — %d de fora por cota; %d escolhido(s) "
                 "alem da ordem do manifesto)\n",
                 addons_nome(i), lidos, cota, real, real - lidos, promovidos);
        else
          printf("[desc]   %s: %d catalogo(s) declarado(s) (cota %d)\n",
                 addons_nome(i), lidos, cota);
      } }
    // OUT THE ONES THAT ONLY ANSWER WITH A SEARCH TERM, before ordering and quota.
    //
    // See exigeBusca(): they answer empty to the only request the home knows how to make. Removing them here, and
    // not in the rounds loop, is what stops them from spending ceiling places, including the addon's "guaranteed
    // slot", which was how a whole addon ended up represented on the home by a row that never had content. The
    // SEARCH targets were already registered inside lerManifesto and do not pass through here: the catalog stays
    // searchable, it only stops pretending to be a row.
    { int r2, w2 = 0, cortados = 0;
      for (r2 = 0; r2 < nDecl; r2++) {
        if (decls[r2].exigeParam) {
          if (cortados < 6)
            printf("[desc]   fora da home (so responde com busca): %s\n", decls[r2].titulo);
          cortados++;
          continue;
        }
        if (w2 != r2) decls[w2] = decls[r2];
        w2++;
      }
      cortados += nSoBuscaVolta;
      if (cortados)
        printf("[desc] %d catalogo(s) so respondem com busca e nao viram fileira\n", cortados);
      nDecl = w2; }
    printf("[desc] %d catalogos declarados pelos addons\n", nDecl);
    // GHOSTS. An addon removed from the account left its catalogs in the rows list, and on the home, until the
    // next login (@rawldon). Here ALL the manifests of this cycle have already been read, so the list of live addons
    // is complete and the pruning is safe: only a catalog is dropped whose addon is no longer in the account AND
    // that nobody registered in this session.
    //
    // ONLY WITH A KNOWN-COMPLETE LIST, AND FROM THIS PROFILE. Three conditions, all measured as a failure on the
    // owner's C9 (24/09, "16 fileira(s) de addon que ja nao existe sairam da lista" at startup, with 4 addons from
    // the package against the 12 of profile 1's account):
    //   - the list came from the active profile's account (fil_podar_catalogos compares addons_perfil_da_lista
    //     with the profile of the choice);
    //   - it is the SAME list with which this cycle read the manifests: swapped midway, its ids are still empty
    //     and nothing would match;
    //   - every addon has its manifest id: one that did not answer in this cycle would have its rows taken for ghosts.
    // #319: A DISABLED ADDON HAS NO MANIFEST READ (it does not take part in the cycle), and it counted as "no manifest":
    // with ONE disabled addon in the account, pruning was postponed forever ("poda adiada: 1 addon(s) sem manifesto"
    // in the S3R7Q0 log, Pluto TV disabled) and no ghost ever left. Only an ENABLED addon without an id makes the cycle
    // incomplete. The disabled one matches by base (doAddon), and its rows are worth nothing to the home in any case.
    // ADDONS_MAX covers all 128 owners; a 16-entry snapshot falsely pruned catalogs belonging to addons beyond the first 16 (B4).
    { const char *ids[ADDONS_MAX], *bases[ADDONS_MAX];
      int ativos[ADDONS_MAX], q, semId = 0;
      int perfilLista = addons_perfil_da_lista();
      AddonIdentidade *lista = calloc(ADDONS_MAX, sizeof *lista);
      int na = lista && addons_copiar_identidades
        ? addons_copiar_identidades(lista, ADDONS_MAX, versaoManifestos, perfilLista) : -1;
      if (na < 0)
        printf("[fileiras] poda adiada: sem retrato completo da lista desta volta\n");
      else {
        for (q = 0; q < na; q++) {
          ids[q] = lista[q].id; bases[q] = lista[q].base; ativos[q] = lista[q].ativo;
          if (ativos[q] && !ids[q][0]) semId++;
        }
        if (addons_versao() != versaoManifestos || addons_perfil_da_lista() != perfilLista)
          printf("[fileiras] poda adiada: lista ou perfil mudou durante a copia\n");
        else if (semId)
          printf("[fileiras] poda adiada: %d addon(s) sem manifesto lido nesta volta\n", semId);
        else if (nv_perfil_sessao_travar(descSessao())) {
          if (addons_travar_lista && addons_destravar_lista && fil_podar_catalogos_de &&
              addons_travar_lista(versaoManifestos, perfilLista)) {
        if (fil_podar_catalogos_de(ids, bases, na, perfilLista, versaoManifestos)) fil_gravar_registro();
        // The ones that remained (by the person's choice) stop occupying a slot.
        { int m = fil_marcar_sem_addon(ids, bases, ativos, na, perfilLista);
          if (m) printf("[fileiras] %d fileira(s) de addon removido/desligado fora da conta de vagas\n", m); }
        // #204: which catalogs the manifests declare NOW, BEFORE the registration below. With the candidate vector
        // full (DECL_MAX) the list may be truncated, and so "not declared" means nothing: it does not mark.
        if (nDecl > 0 && nDecl < DECL_MAX) {
          const char **dk = malloc(sizeof *dk * (size_t)nDecl);
          if (dk) {
            int q2;
            for (q2 = 0; q2 < nDecl; q2++) dk[q2] = decls[q2].chave;
            fil_marcar_declaradas(dk, nDecl, perfilLista);
            free(dk);
          }
        }
            addons_destravar_lista();
          }
          nv_perfil_sessao_destravar();
        }
      }
      free(lista);
    }

    // SEARCH TARGETS. They do not depend on the order or filter of the home ROWS: a catalog may be turned off on
    // the home and still be good for searching (Akashi only has search, it has no row worth having).
    printf("[desc] %d alvos de busca\n", desc_busca_n_alvos());
    marco("manifestos lidos");
    LISTAS_SE_PRONTAS();
    if (CONDENADA("depois dos manifestos")) goto condenada;

    // ensureOrderKeysWithPrefs: the saved order first, and the NEW keys appended at the end. A catalog that the
    // addon started declaring today enters last, not in the middle: this is what stops the home from reorganizing itself.
    {
      int ordem[DECL_MAX];
      int nOrdem, teto;
      nDeclsMontagem = nDecl;
      memset(declPedida, 0, sizeof declPedida);
      { HomeContexto c; homeestado_contexto(&c);
        ctxIni.ajustes = c.ajustes; ctxIni.fileiras = c.fileiras;
        ctxIni.ordemConta = c.ordemConta; ctxIni.colecoes = c.colecoes; }
      nOrdem = ordenarCandidatos(decls, nDecl, ordem, nFil, 1, &teto);
      // The remote Continue and Friends may still arrive. Reserve their places in the physical ceiling without
      // charging any of them against the catalog limit.
      { int reserva = (nContinuar ? 0 : 1) + 1;
        if (teto > CAT_FIL_MAX - reserva) teto = CAT_FIL_MAX - reserva; }
      // THOSE THE QUOTA DID NOT READ CAN ALSO BE CHOSEN (#126). They enter the Home Rows list AFTER the candidates,
      // without displacing anyone. Choosing one there (turning it on or moving it to the home) is what makes the next
      // cycle's quota read it: see prioCatalogo. It costs no network: none of them is requested until chosen.
      if (nForaCota > 0) {
        int q;
        for (q = 0; q < nForaCota; q++)
          fil_registrar_se_couber_de(&passadaVolta, foraCota[q].chave, foraCota[q].titulo,
                                  foraCota[q].addon, foraCota[q].tipo);
        fil_gravar_registro();
        printf("[desc] %d catalogo(s) fora da cota listados em Fileiras da Home "
               "para escolha\n", nForaCota);
      }
      foraCotaSoltar();

      cargaFase(2);
      int marcouPrimeira = 0;
      // Startup instrumentation. Before, you could see the TOTAL of rows and nothing else: a catalog that did not
      // answer, an empty catalog and a catalog declared twice all came out as "one row fewer", with no line saying
      // which of the three it was.
      int pedidos = 0, responderam = 0, vazios = 0, duplicados = 0;
      int cursor = 0, rodadas = 0;
      // Zeroed PER CYCLE. A counter that only grows would say, on the third cycle, a number that is the sum of three
      // assemblies, and the [col] line exists to describe the assembly that just happened.
      engolidasNaDeclaracao = 0;
      // IN ROUNDS, and not in one batch. With a batch of exactly `teto` requests, each catalog that answers EMPTY costs
      // one fewer row on screen: the owner would choose 7 and see 5, with nothing saying why. The next round requests
      // exactly what was missing. The common case, everyone answering, remains ONE round, at the same cost as before.
      while (nFil < teto && cursor < nOrdem) {
        int alvo = catRodadaTamanho(teto - nFil);
        RodadaCat *rod;
        TarefaCat *tarefas;
        int nTarefas = 0;
        if (CONDENADA("antes de pedir os catalogos")) goto condenada;
        rod = calloc(1, sizeof *rod);
        tarefas = rod ? calloc((size_t)alvo, sizeof(TarefaCat)) : NULL;
        if (!tarefas) { free(rod); break; }
        rod->t = tarefas;
        rodadas++;
        // STEP 1: choose the rows of THIS round. The filters (disabled, repeated) are local and cheap. Doing this first
        // leaves the threads with only the expensive part, which is the network.
        for (; cursor < nOrdem && nTarefas < alvo; cursor++) {
          Decl *d = &decls[ordem[cursor]];
          int t, repetida = 0;
          if (desligada(d)) {
            if (dentroDeColecaoVisivel(d)) engolidasNaDeclaracao++;
            continue;
          }
          // Deduplicate repeated declarations within one installed instance.
          // Shared manifest IDs on different transports remain separate rows.
          for (t = 0; t < nFil; t++)
            if (!strcmp(fil[t].chave, d->chave)) { repetida = 1; break; }
          for (t = 0; !repetida && t < nTarefas; t++)
            if (!strcmp(tarefas[t].d->chave, d->chave)) { repetida = 1; break; }
          if (repetida) { duplicados++; continue; }
          tarefas[nTarefas].d = d;
          // COPIES for the thread: a thread dropped for being slow survives this cycle, and `decls` (static) and the addon
          // list may already belong to another one.
          snprintf(tarefas[nTarefas].base, sizeof tarefas[nTarefas].base, "%s", d->base);
          snprintf(tarefas[nTarefas].tipo, sizeof tarefas[nTarefas].tipo, "%s", d->tipo);
          snprintf(tarefas[nTarefas].id, sizeof tarefas[nTarefas].id, "%s", d->id);
          tarefas[nTarefas].paginavel = d->paginavel;
          nTarefas++;
          declPedida[ordem[cursor]] = 1;
        }
        if (!nTarefas) { free(tarefas); free(rod); break; }
        pedidos += nTarefas;
        rod->nT = nTarefas;
        rod->refs = 1;                       // quem monta
        rod->inicioMs = rod->ultimoProntoMs = descAgoraMs();

        // STEP 2: CAT_FIOS working on the queue, DETACHED: whoever assembles waits for no thread at the end of the round
        // (see RodadaCat).
        { int criados = 0, q;
          for (q = 0; q < CAT_FIOS && q < nTarefas; q++) {
            pthread_t tf;
            pthread_mutex_lock(&catTrava); rod->refs++; pthread_mutex_unlock(&catTrava);
            if (pthread_create(&tf, NULL, fioCatalogo, rod) == 0) { pthread_detach(tf); criados++; }
            else { pthread_mutex_lock(&catTrava); rod->refs--; pthread_mutex_unlock(&catTrava); }
          }
          // With NO thread at all (pthread_create failed on all of them), it reads in series on its own thread: worse
          // performance, same result. Better than an empty home.
          if (!criados) {
            pthread_mutex_lock(&catTrava); rod->refs++; pthread_mutex_unlock(&catTrava);
            fioCatalogo(rod);
          }

          // STEP 3: assemble IN ORDER, publishing each row as soon as its bucket is ready. Waiting for bucket k wastes no
          // time: the threads keep filling k+1, k+2 while this one is consumed.
          for (k = 0; k < nTarefas && nFil < teto; k++) {
            const Decl *d = tarefas[k].d;
            int got, respondeu, largado = 0;
            int estadoLinha = 0;
            const CatItem *origem = tarefas[k].itens;
            // Draft of the assembler for the previous line of a DROPPED catalog: its bucket still belongs to the thread, which
            // may write into it.
            // static: MAX_POR_FILEIRA CatItem exceed 370 KB, and montar() runs in a single thread.
            static CatItem daLinhaAnterior[HOME_VISTOS_MAX];
            for (;;) {
              int pr;
              unsigned long long agora = descAgoraMs();
              pthread_mutex_lock(&catTrava);
              pr = tarefas[k].pronto;
              // THE SLOW CATALOG DOES NOT HOLD THE ROUND. Queue empty (nothing else left to start), no catalog has finished in
              // CAT_ESPERA_SILENCIO_MS, and this one has been in the air for CAT_ESPERA_MIN_MS: it publishes without it.
              // MEASURED on the owner's C9: "[rede] falha 28" (the 8 s of lerCatalogo) was the last line before the round's
              // summary, the others had already arrived. If the response comes, the thread throws it away.
              if (!pr && tarefas[k].inicioMs && rod->prox >= rod->nT &&
                  agora - rod->ultimoProntoMs >= CAT_ESPERA_SILENCIO_MS &&
                  agora - tarefas[k].inicioMs >= CAT_ESPERA_MIN_MS) {
                tarefas[k].largada = 1;
                largado = 1;
              }
              pthread_mutex_unlock(&catTrava);
              if (pr || largado) break;
              if (CONDENADA("esperando os catalogos")) { rodadaSoltar(rod); goto condenada; }
              LISTAS_SE_PRONTAS();
              SDL_Delay(10);
            }
            if (largado) {
              got = tarefas[k].nPrimeira;
              respondeu = got > 0;
              if (got) origem = tarefas[k].primeira;
              printf("[desc] catalogo lento: %s (%s); primeira pagina: %d titulos depois de %llu ms\n",
                     d->titulo, d->nomeAddon, got,
                     (unsigned long long)(descAgoraMs() - tarefas[k].inicioMs));
            } else {
              got = tarefas[k].n;
              respondeu = tarefas[k].respondeu;
            }
            if (respondeu) responderam++;
            else { pthread_mutex_lock(&cargaTrava); carga.falhas++; pthread_mutex_unlock(&cargaTrava); }
            if (respondeu && !got) {
              // It answered WITHOUT `metas`: the catalog exists and is empty today. It is not an error, and it cannot become a
              // hanging title on the home. The next round requests another one in its place.
              vazios++;
              fil_registrar_de(&passadaVolta, d->chave, d->titulo, d->nomeAddon, d->tipo, 0);
              printf("[desc] catalogo vazio: %s\n", d->titulo);
              // Valid empty: the key stays in the STRUCTURE (snapshot, via pendSnap), but does not occupy a place on screen
              // (#195). Since 9b17d38 it became a row only with a title and no card, and it counted against the limit. In
              // @tonyh89's .tpk 1.6.1 the 6 catalogs requested came back empty and the home was left with six titles and
              // nothing in them. Bharat Binge serves "Netflix India" empty today. The next round requests another one in its
              // place, as the loop was designed to do.
              pendSnapGuardar(d->chave, nFil);
              continue;
            }
            if (!respondeu && !got) {
              // ISSUE #42(a): before this, the log only had the summary at the end of the round ("N pedidos, M responderam").
              // Whoever wanted to know WHICH row had disappeared had to guess by subtraction. Naming the catalog here, as in
              // "catalogo vazio" above, is what is missing to answer "why did this row not appear" per row requested, and not
              // only by total.
              if (!largado)
                printf("[desc] catalogo sem resposta a tempo: %s (%s)\n",
                       d->titulo, d->nomeAddon);
              // A timeout keeps the last good batch of this key. At the first startup, with no snapshot, it stays omitted in a
              // safe way.
              got = linhaAnterior(d->chave, daLinhaAnterior, HOME_VISTOS_MAX, NULL);
              origem = daLinhaAnterior;
              // With no previous batch the place goes to the next one, but the key stays in the snapshot: the next cycle
              // requests this one again (#195).
              if (!got) { pendSnapGuardar(d->chave, nFil); continue; }
            }
            { int restam = teto - nFil - 1;
              int candidatos = nTarefas - k - 1 + nOrdem - cursor;
              if (candidatos < restam) restam = candidatos;
              got = homeVistosLimitar(got, n, restam, homeVistosReserva()); }
            GARANTE(got + 2);
            if (got > cap - n) got = cap - n;
            if (got > 0) {
              int primeiros = origem == tarefas[k].itens && got > MAX_POR_FILEIRA
                             ? MAX_POR_FILEIRA : got;
              memcpy(lote + n, origem, sizeof(CatItem) * (size_t)primeiros);
              if (primeiros < got)
                memcpy(lote + n + primeiros, tarefas[k].extras,
                       sizeof(CatItem) * (size_t)(got - primeiros));
            }
          {
            CatFileira *f = &fil[nFil++];
            memset(f, 0, sizeof *f);
            snprintf(f->chave,  sizeof f->chave,  "%s", d->chave);
            snprintf(f->titulo, sizeof f->titulo, "%s", d->titulo);
            snprintf(f->tipo,   sizeof f->tipo,   "%s", d->tipo);
            snprintf(f->base,   sizeof f->base,   "%s", d->base);
            snprintf(f->catId,  sizeof f->catId,  "%s", d->id);
            f->ini = n; f->n = got; f->estado = estadoLinha;
          }
          n += got;
          pthread_mutex_lock(&cargaTrava); carga.fileiras++; pthread_mutex_unlock(&cargaTrava);
          printf("[desc] fileira %d: %s (%d)\n", nFil - 1, d->titulo, got);
          // PUBLISH AFTER EACH ROW, instead of only at the end.
          //
          // Measured on the Mac: the network catalog only appeared at 12,991 ms, and until then the home showed
          // only the package's static catalog. On the TV it is worse. The reference shows content at 1.7 s, not
          // because its network is faster, but because it shows what it already has.
          //
          // cat_definir_tudo swaps the whole block at once (catalogo.c), so publishing N times is safe for whoever
          // is drawing. The cost is one copy of the vector per row, which happens on the discovery thread and not
          // on the drawing one.
          // It only publishes in parts with the screen EMPTY (or partial). Over the cache, or over the previous
          // cycle's home, it would be a visible step backwards: 16 rows become 1. See `progressivo` at the start
          // of montar().
          // filsMontadas only changes TOGETHER WITH the publication: without it, the screen's block is a different
          // one. A structure that changed midway does NOT interrupt: these rows belong to the right account, profile
          // and addons, and the end of the cycle rearranges them.
          if (progressivo && minhaGeracao == montagemGeracao && fonteIntacta(&ctxIni)) {
            nFileirasMontadas = nFil;
            memcpy(filsMontadas, fil, sizeof(CatFileira) * (size_t)nFil);
            nPublicado = n;
            publicarParcial(&lote, &cap, n, filsMontadas, nFileirasMontadas,
                            listas, &listasNaTela);
          }
          // A flag of its own: `nFil == 1` never happens here, because the "Continuar assistindo" row has already
          // taken position 0 before the loop.
          if (!marcouPrimeira) { marcouPrimeira = 1;
                                 marco(progressivo ? "primeira fileira da rede na tela"
                                                  : "primeira fileira da rede pronta (publicacao pendente)"); }
          }
          rodadaSoltar(rod);
        }
      }   /* fim da rodada */
      // WHAT THE LIMIT LEFT OUT. `cursor` stopped where the ceiling filled, so the rest of `ordem` was never even
      // considered. It counts only what is NOT disabled: a row the person turned off by hand is not a surprise,
      // and must not become an invitation to raise the limit.
      // IT IS NOT THE RAW COUNT OF WHAT WAS LEFT, and the difference matters.
      //
      // The first version of this counted everything the cursor did not reach, and the home said "240 more
      // catalogs available": true (Xperience declares 605) and useless. It reads as an alarm and promises what
      // raising the limit does not deliver, because the row vector's ceiling is CAT_FIL_MAX. The number that is
      // useful is HOW MANY MORE ROWS the person would see by taking the limit to its maximum, which is what they
      // can do about it.
      { int k, sobraram = 0, cabem = CAT_FIL_MAX - teto;
        for (k = cursor; k < nOrdem; k++)
          if (!desligada(&decls[ordem[k]])) sobraram++;
        if (cabem < 0) cabem = 0;
        catalogosFora = sobraram < cabem ? sobraram : cabem;
        // THE RAW COUNT ALSO SERVES, for another question. `catalogosFora` is clamped by `cabem` and becomes 0 when
        // the limit is already at its maximum: right for the home's invitation, useless for knowing whether a catalog
        // was left out by the ceiling from being REQUESTED. Whoever needs that is desc_remontar_fileiras.
        catalogosNaoPedidos = sobraram; }
      // #327: THE HIGHLIGHT CANNOT DEPEND ON A DRAWN ROW. With all catalogs inside collection folders (or off the
      // Home), no catalog row was requested, the catalog stayed empty, and the highlight opened without an image.
      // Here ONE catalog is downloaded just to feed the highlight: the one chosen in "Catalogos do destaque", or,
      // with no catalog row at all, the first one in the order. The row enters marked as outside the Home (it is
      // swallowed, hidden or queued), so the home does not draw it: only the highlight uses its titles.
      heroAlimChave[0] = 0;
      if (nFil < CAT_FIL_MAX - (nContinuar ? 0 : 1) - 1) {
        const char *hf = fil_hero_fonte();
        const Decl *dh = NULL;
        int temCat = 0, q, ja = 0;
        for (q = 0; q < nFil; q++) if (fil[q].base[0]) { temCat = 1; break; }
        if (hf[0] && !(hf[0] == '*' && !hf[1])) {
          for (q = 0; q < nFil && !ja; q++) ja = !strcmp(fil[q].chave, hf);
          if (!ja) for (q = 0; q < nDecl; q++)
            if (!strcmp(decls[q].chave, hf)) { dh = &decls[q]; break; }
        } else if (!temCat) {
          for (q = 0; q < nOrdem && !dh; q++) if (!fil_oculta(decls[ordem[q]].chave)) dh = &decls[ordem[q]];
          for (q = 0; q < nOrdem && !dh; q++) dh = &decls[ordem[q]];
        }
        if (dh && dh->base[0] && (fil_estado_chave(dh->chave) == FIL_FORA ||
                                              fil_estado_chave(dh->chave) == FIL_NA_FILA)) {
          static CatItem hItens[HOME_VISTOS_MAX];
          int resp = 0, qtd = ajustes_itens_fileira(), got;
          if (qtd > MAX_POR_FILEIRA) qtd = MAX_POR_FILEIRA;
          got = lerCatalogoHome(dh->base, dh->tipo, dh->id, hItens,
                                HOME_VISTOS_MAX, qtd, dh->paginavel, &resp);
          got = homeVistosLimitar(got, n, 0, homeVistosReserva());
          printf("[desc] destaque: catalogo %s so para o destaque (%d titulo(s))\n", dh->titulo, got);
          if (got > 0) {
            GARANTE(got);
            if (got <= cap - n) {
              CatFileira *f = &fil[nFil++];
              memset(f, 0, sizeof *f);
              snprintf(f->chave,  sizeof f->chave,  "%s", dh->chave);
              snprintf(f->titulo, sizeof f->titulo, "%s", dh->titulo);
              snprintf(f->tipo,   sizeof f->tipo,   "%s", dh->tipo);
              snprintf(f->base,   sizeof f->base,   "%s", dh->base);
              snprintf(f->catId,  sizeof f->catId,  "%s", dh->id);
              memcpy(lote + n, hItens, sizeof(CatItem) * (size_t)got);
              f->ini = n; f->n = got;
              n += got;
              snprintf(heroAlimChave, sizeof heroAlimChave, "%s", dh->chave);
            }
          }
        }
      }
      nFilsLote = nFil;
      memcpy(filsLote, fil, sizeof(CatFileira) * (size_t)nFil);
      // A LINE THAT ANSWERS "what failed at startup". The four counts are the four possible answers of a catalog,
      // and without separating them the only number available was the total of rows, which is the same whether the
      // addon is down or the catalog is empty.
      printf("[desc] catalogos: %d pedido(s) em %d rodada(s), %d responderam, "
             "%d sem resposta, %d vazio(s), %d repetido(s); %d de %d fileira(s) "
             "no limite\n",
             pedidos, rodadas, responderam, pedidos - responderam, vazios,
             duplicados, nFil, teto);
      if (nFil < teto)
        printf("[desc] o limite de %d fileiras nao foi preenchido: acabaram os "
               "catalogos disponiveis (%d declarados, %d na ordem)\n",
               teto, nDecl, nOrdem);
      fflush(stdout);
      if (CONDENADA("depois dos catalogos")) goto condenada;
    }
  }

  // The rows and their posters may already have arrived while the social feed worked. Its result enters at the
  // same position as before, without holding back the first catalog publication. The buffer belongs to the
  // request: a profile switch abandons it without waiting for the network of the profile that left.
  if (social) {
    if (social->semFio) socialLer(social);
    else while (!__atomic_load_n(&social->pronto, __ATOMIC_ACQUIRE)) {
      if (CONDENADA("waiting for friends activity")) goto condenada;
      LISTAS_SE_PRONTAS();
      SDL_Delay(10);
    }
    if (CONDENADA("after friends activity")) goto condenada;
    nSocial = social->n;
    if (nSocial > 0 && nFilsLote < CAT_FIL_MAX - (nContinuar ? 0 : 1)) {
      GARANTE(nSocial);
      if (nSocial <= cap - n) {
        CatFileira *fs;
        memcpy(lote + n, social->itens, sizeof(CatItem) * (size_t)nSocial);
        int pos = nContinuar > 0 ? 1 : 0;
        memmove(filsLote + pos + 1, filsLote + pos,
                sizeof(CatFileira) * (size_t)(nFilsLote - pos));
        fs = &filsLote[pos]; memset(fs, 0, sizeof *fs);
        snprintf(fs->chave, sizeof fs->chave, "social_activity");
        snprintf(fs->titulo, sizeof fs->titulo, "Amigos assistindo");
        snprintf(fs->tipo, sizeof fs->tipo, "social");
        fs->ini = n; fs->n = nSocial; fs->socialGeracao = socialGeracao;
        n += nSocial; nFilsLote++;
      }
    }
    socialSoltar(social); social = NULL;
    marco("trakt atividade dos amigos");
  }

  // Casa (05/12/2026): Scout enters as the hidden row "scout", read only by the
  // hero. Waits 3 s at most: if it is still working, the next
  // assembly picks the result up from its cache.
  {
    Uint32 desde = SDL_GetTicks();
    while (scoutOcupado() && SDL_GetTicks() - desde < 3000) {
      if (CONDENADA("waiting for scout")) goto condenada;
      LISTAS_SE_PRONTAS();
      SDL_Delay(10);
    }
    if (nFilsLote < CAT_FIL_MAX - (nContinuar ? 0 : 1)) {
      int nScout;
      GARANTE(SCOUT_MAX);
      nScout = SCOUT_MAX <= cap - n ? scoutCopiar(lote + n, SCOUT_MAX) : 0;
      if (nScout > 0) {
        CatFileira *fs = &filsLote[nFilsLote];
        memset(fs, 0, sizeof *fs);
        snprintf(fs->chave, sizeof fs->chave, "scout");
        snprintf(fs->titulo, sizeof fs->titulo, "Escolhidos para você");
        snprintf(fs->tipo, sizeof fs->tipo, "scout");
        fs->ini = n; fs->n = nScout;
        n += nScout; nFilsLote++;
        printf("[scout] %d titulos no destaque\n", nScout);
        fflush(stdout);
      }
    }
  }

  // Watchlist and collection enter AFTER the recommendations, not before. The home uses the FIRST positions of
  // the catalog in its rows. With the Trakt lists in front (and they exceed 60 items each), the rows became the
  // entire watchlist and the recommendations never appeared. The library scans the whole catalog looking for the
  // marks, so for it, it does not matter where they are.
  //
  // Fetched at the START of the cycle by fioListas (see ListasTrakt). Here one only waits for what has not yet
  // arrived, and copies it to the same place as always. Without the thread (pthread_create failed), it fetches
  // here, as it always did.
  if (listas) {
    while (!listasProntas(listas)) SDL_Delay(10);
    if (listas->nWl) {
      GARANTE(listas->nWl);
      if (listas->nWl <= cap - n) {
        memcpy(lote + n, listas->wl, sizeof(CatItem) * (size_t)listas->nWl);
        n += listas->nWl;
      }
    }
    if (listas->nCol) {
      GARANTE(listas->nCol);
      if (listas->nCol <= cap - n) {
        memcpy(lote + n, listas->col, sizeof(CatItem) * (size_t)listas->nCol);
        n += listas->nCol;
      }
    }
    listasLiberar(listas);
    listas = NULL;
  } else {
    GARANTE(TRAKT_LISTA_MAX);
    for (int t = 0; t < 2; t++) {
      int count = 0;
      CatItem *saved = listaBuscar(t ? "collection" : "watchlist", &count);
      GARANTE(count);
      if (count <= cap - n && count > 0) {
        memcpy(lote + n, saved, sizeof *saved * (size_t)count);
        n += count;
      }
      free(saved);
    }
  }
  // PLAN TO WATCH FROM SIMKL (issue #110), ONLY WHEN THE "+" SAVES THERE. It is the same naLista mark as Trakt's
  // watchlist, so the Saved panel and the Saved tab of the Library show Plan to Watch without knowing where it came
  // from. Whoever only linked Simkl for the Lists tab does not see Plan to Watch mixed into Saved without asking,
  // and does not pay for the two GETs.
  //
  // A TITLE ALREADY IN THE BATCH (in the Trakt watchlist, or in a row) ONLY GETS THE MARK; it does not enter again:
  // two CatItem with the same imdb would put the title twice in the Library.
  if (ajustes_fonte_biblioteca() == AJ_SALVOS_SIMKL) {
    // DIRECTLY INTO THE BATCH, and not in a separate vector: 300 CatItem are 4.7 MB, and Samsung runs with a 128 MiB
    // ceiling. The batch already grows as a guarantee; the duplicates leave in the compaction below.
    int k, w, np, novos;
    GARANTE(300);
    np = simkl_plantowatch(lote + n, cap - n < 300 ? cap - n : 300);
    int accepted = np >= 0;
    if (np < 0 && descSessaoAtual())
      np = listaGuardada(lote + n, cap - n < 300 ? cap - n : 300, AJ_SALVOS_SIMKL, 0);
    if (np < 0) np = 0;
    int before = 0, kept = 0;
    for (int i = 0; i < cat_n(); i++) {
      const CatItem *c = cat_item(i);
      if (!c || !(c->listaFontes & (1u << AJ_SALVOS_SIMKL))) continue;
      int j;
      for (j = 0; j < i; j++) {
        const CatItem *p = cat_item(j);
        if (p && (p->listaFontes & (1u << AJ_SALVOS_SIMKL)) && !strcmp(p->imdb, c->imdb)) break;
      }
      if (j < i) continue;
      before++;
      for (j = 0; j < np; j++) if (!strcmp(lote[n + j].imdb, c->imdb)) { kept++; break; }
    }
    printf("[library-sync] source=simkl profile=%d added=%d removed=%d kept=%d accepted=%d\n",
           perfis_ativo(), np - kept, before - kept, kept, accepted);
    for (k = n, w = n; k < n + np; k++) {
      int jj, ja = 0;
      for (jj = 0; jj < n; jj++)
        if (!strcmp(lote[jj].imdb, lote[k].imdb)) {
          lote[jj].naLista = 1; lote[jj].listaFontes |= lote[k].listaFontes; ja = 1; break;
        }
      if (ja) continue;
      if (w != k) lote[w] = lote[k];
      w++;
    }
    novos = w - n;
    n = w;
    if (np) printf("[desc] plantowatch do Simkl: %d, %d novo(s) no catalogo\n", np, novos);
  }
  // Casa (2026-12-12): FLOPPY "TO WATCH" AS THE LIBRARY, when it is the effective source (linked and chosen). Same
  // shape as the Simkl block above: straight into the batch, a title already there only gets the mark, and a failed
  // read keeps the titles of the last good one (floppy_lista returns -1; half a list is never published).
  if (ajustes_fonte_biblioteca() == AJ_SALVOS_FLOPPY) {
    int k, w, np, novos;
    GARANTE(600);
    np = floppy_lista(lote + n, cap - n < 300 ? cap - n : 300);
    int accepted = np >= 0;
    if (np < 0 && descSessaoAtual())
      np = listaGuardada(lote + n, cap - n < 300 ? cap - n : 300, AJ_SALVOS_FLOPPY, 0);
    if (np < 0) np = 0;
    // Casa (2026-12-12): titles still waiting for their IMDb id must not vanish from the library in the
    // meantime: the ones of the previous read stay (the loop below drops the repeats).
    if (accepted && floppy_lista_parcial() && descSessaoAtual())
      np += listaGuardada(lote + n + np, cap - n - np < 300 ? cap - n - np : 300, AJ_SALVOS_FLOPPY, 0);
    printf("[library-sync] source=floppy profile=%d count=%d accepted=%d\n", perfis_ativo(), np, accepted);
    for (k = n, w = n; k < n + np; k++) {
      int jj, ja = 0;
      for (jj = 0; jj < w; jj++)
        if (!strcmp(lote[jj].imdb, lote[k].imdb)) {
          lote[jj].naLista = 1; lote[jj].listaFontes |= lote[k].listaFontes; ja = 1; break;
        }
      if (ja) continue;
      if (w != k) lote[w] = lote[k];
      w++;
    }
    novos = w - n;
    n = w;
    if (np) printf("[desc] lista do Floppy: %d, %d novo(s) no catalogo\n", np, novos);
  }
  preservarFileirasAusentes(&lote, &n, &cap, filsLote, &nFilsLote);
  // Keeping an old line also respects the Continue slot in flight.
  if (!nContinuar && nFilsLote == CAT_FIL_MAX) nFilsLote--;
  // Reattaching lines without a response happens after the network calls. Applying the saved order to the whole set
  // stops a partial response from shifting those lines to the end of the Home.
  ordenarPorSnapshot(filsLote, nFilsLote);
  // Casa (2026-12-15): "Filmes em breve" (embreve.inc). AFTER the snapshot order on purpose: a key the snapshot does
  // not know sinks to the end there, and on every TV that already has a Home this row would be born below all the
  // catalogs. Placed here it lands in the same spot for everybody; the person's own order (Settings > rows, fil_unir
  // in home.c) still wins. A fixed row (empty base): it takes no slot of the catalog limit and asks nothing of the
  // addons. The first list ever may still be on the network: it waits 3 s at most, then the next cycle has it.
  {
    Uint32 desde = SDL_GetTicks();
    int nEb;
    while (emBreveEsperando() && SDL_GetTicks() - desde < 3000) {
      if (CONDENADA("waiting for upcoming movies")) goto condenada;
      SDL_Delay(20);
    }
    if (nFilsLote < CAT_FIL_MAX - (nContinuar ? 0 : 1)) {
      GARANTE(EMBREVE_MAX);
      nEb = EMBREVE_MAX <= cap - n ? emBreveCopiar(lote + n, EMBREVE_MAX) : 0;
      if (nEb > 0) {
        int pos = emBrevePosicao(filsLote, nFilsLote);
        CatFileira *fe;
        memmove(filsLote + pos + 1, filsLote + pos, sizeof(CatFileira) * (size_t)(nFilsLote - pos));
        fe = &filsLote[pos];
        memset(fe, 0, sizeof *fe);
        snprintf(fe->chave, sizeof fe->chave, "%s", DESC_EM_BREVE_CHAVE);
        snprintf(fe->titulo, sizeof fe->titulo, "Filmes em breve");
        snprintf(fe->tipo, sizeof fe->tipo, "movie");
        fe->ini = n; fe->n = nEb;
        n += nEb; nFilsLote++;
      }
    }
  }
  // PERSONAL SERVER ROWS (jellyfin.h). Copied from the module's snapshot, no
  // network here; the module fetched them on its own worker. Fixed rows
  // (empty base) so they never take an addon row's place in the limit, placed
  // right after the leading fixed rows (Continue watching, social).
  if (ajustes_jellyfin_ligado() && servidores_conectado()) {
    int cabe = SRV_ITENS_MAX, jn = 0, jnf, k, pos = 0;
    CatItem *jfItens = malloc(sizeof(CatItem) * (size_t)cabe);
    CatFileira jfFils[SRV_FIL_MAX];
    jnf = jfItens ? servidores_fileiras_copiar(jfItens, cabe, jfFils, SRV_FIL_MAX, &jn) : 0;
    for (k = 0; k < nFilsLote; k++)
      if (servidores_chave_fileira(filsLote[k].chave)) { jnf = 0; break; }
    // Over the row cap: keep the first rows that fit instead of dropping all.
    if (jnf > CAT_FIL_MAX - (nContinuar ? 0 : 1) - nFilsLote) {
      jnf = CAT_FIL_MAX - (nContinuar ? 0 : 1) - nFilsLote;
      jn = jnf > 0 ? jfFils[jnf - 1].ini + jfFils[jnf - 1].n : 0;
    }
    if (jnf > 0) {
      GARANTE(jn);
      if (jn <= cap - n) {
        memcpy(lote + n, jfItens, sizeof(CatItem) * (size_t)jn);
        for (k = 0; k < jnf; k++) jfFils[k].ini += n;
        n += jn;
        while (pos < nFilsLote && !filsLote[pos].base[0]) pos++;
        memmove(filsLote + pos + jnf, filsLote + pos, sizeof(CatFileira) * (size_t)(nFilsLote - pos));
        memcpy(filsLote + pos, jfFils, sizeof(CatFileira) * (size_t)jnf);
        nFilsLote += jnf;
        printf("[desc] %d personal-server row(s)\n", jnf);
      }
    }
    free(jfItens);
  }
#undef GARANTE

  if (n || nFilsLote > 0) {
    // PUBLISHES ONLY IF CHANGED. The same home assembled again (5 min cycle, a sync with nothing new) has the same
    // signature as the one on screen. Republishing would swap the vector, bump the revision, and the home would rebuild
    // itself, with focus, scrolling and art back to zero, to show exactly what it already showed.
    unsigned long antes = cat_assinatura();
    unsigned long depois = cat_assinatura_de(lote, n, filsLote, nFilsLote);
    // WHAT CHANGED SINCE THIS CYCLE STARTED, in parts. Only the SOURCE (owner, profile, language, addons) discards; see
    // the structure block further below.
    unsigned estadoFim = homeestado_geracao();
    HomeContexto ctxFim;
    int mudou;
    homeestado_contexto(&ctxFim);
    mudou = homeestado_mudancas(&ctxIni, &ctxFim);
    if (!descSessaoAtual() || minhaGeracao != montagemGeracao || (mudou & HOMEESTADO_MUDOU_FONTE)) {
      // DISCARDED WITHOUT PUBLISHING, and therefore RESTARTS. The generation changes on its own at startup (profile chosen,
      // catordem, collections or addons of the account arriving: everything goes into the homeestado signature), and in the
      // LG log both assemblies of the session died here. Without restarting, nobody else assembled and the home stayed with
      // the package. The desc_repetir request that changed montagemGeracao also passed through here and was lost
      // (repetirAoFim was never read). The new cycle reads the current context. It only discards again if the context
      // changes AGAIN, so there is no loop.
      //
      // SINCE 1.4.5 ONLY THE SOURCE DISCARDS, and the line says which of the two causes it was: a reassembly request
      // (desc_repetir: credential, addons, language) or the source as seen by homeestado. Collections, order and limit
      // arriving midway no longer pass through here.
      { char txt[96];
        if (minhaGeracao != montagemGeracao)
          printf("[desc] montagem descartada: remontagem pedida no meio "
                 "(credencial/addons/idioma); recomecando\n");
        else
          printf("[desc] montagem descartada: %s mudou no meio; recomecando\n",
                 homeestado_mudancas_texto(mudou & HOMEESTADO_MUDOU_FONTE,
                                           txt, sizeof txt)); }
      fflush(stdout);
      free(lote); repetirAoFim = 0; buscandoSoltar();
      // RESTARTS RIGHT AWAY, without the minimum between cycles: the source (account, profile, addons) changed or the
      // person asked, and the cycle is only condemned when the minimum has already passed (repetirInterno). Waiting 10 s
      // here would leave the Home with the package, or with the profile that left.
      desc_iniciar();
      return NULL;
    }
    // The screen now has the COMPLETE cycle (published now, or equal to it).
    parcialNaTela = 0;
    // From here on filsMontadas describes the screen block in both branches: published now, or equal (same signature)
    // to what was already there.
    nFileirasMontadas = nFilsLote;
    memcpy(filsMontadas, filsLote, sizeof(CatFileira) * (size_t)nFilsLote);
    if (depois != antes || cat_do_cache()) {
      publicarMontagem(lote, n, filsMontadas, nFileirasMontadas);
      marco("catalogo da rede publicado");
      printf("[desc] catalogo montado com %d titulos\n", n);
    } else {
      marco("catalogo da rede igual ao da tela: nao republicado");
      printf("[desc] catalogo montado com %d titulos, igual ao que esta na tela; mantido\n", n);
    }
    DESC_PUBLICAR(cat_cache_substituido());
    localizarContinuarPublicado();
    if (!(mudou & HOMEESTADO_MUDOU_ESTRUTURA))
      salvarSnapshot(filsMontadas, nFileirasMontadas, estadoFim);

    // THE LAST WORD ON COLLECTIONS IS HERE. Issue #18, third attempt, and this time the problem was not the RULE but WHEN
    // it runs.
    //
    // dentroDeColecaoVisivelBase (whoever decides that a catalog belongs to a collection and does not deserve its own row)
    // only exists inside desc_remontar_fileiras(), and the only caller of that function was the sync, at the instant the
    // account's collections arrive. MEASURED on this LG: the collections arrive around 2 s, and the addons' manifests only
    // at 13 s. An account collection source comes with addonId and WITHOUT a URL, and the URL only comes out of the manifest.
    // So at 2 s no source matches anything, and the swallowing runs at the only moment it cannot work. After that nobody
    // called it again, and the collection's catalogs stayed loose on the home forever. That is why the v1.0.21 fix (resolve
    // the base before comparing) was correct and never fired, and why the reporter saw the same defect with Xperience AND
    // with Ultra Max: it is not the addon's, it is the order of arrival.
    //
    // Here the manifests HAVE already been read ("manifestos lidos" comes before this, always), so the bases resolve. The call
    // is in memory, with no HTTP and no new thread (see the note in the function itself), and it happens once per discovery
    // cycle, not in a loop.
    //
    // BEFORE cat_gravar_cache, on purpose: this way the cache stores the rows ALREADY grouped, and the next startup is born
    // right, instead of repeating the split until the network answers again.
    if (!(mudou & HOMEESTADO_MUDOU_ESTRUTURA)) {
      if (col_n() > 0) desc_remontar_fileiras();
    } else {
      // THE STRUCTURE CHANGED IN THE MIDDLE, AND WHAT ARRIVED STILL HOLDS.
      //
      // Up to 1.4.4 this was "discarded assembly" and a whole network cycle. MEASURED in the @rawldon log (Tizen 6, 241
      // collections): the account's collections arrived at 29.6 s, the assembly had already fetched 16 of 16 rows at 48.8 s
      // and threw everything away. The account's home only appeared at 85 s, and the cache of this second cycle was also refused.
      //
      // The items do not depend on the structure: only the choice and the arrangement of the rows depend on it. So it
      // publishes (above), rearranges without network, and only asks for network if the new structure wants a catalog that
      // this cycle did not fetch. Even then, what arrived stays on screen and in the cache.
      char txt[96], qual[96];
      printf("[desc] estrutura mudou durante a montagem (%s): o que chegou "
             "vale; remontando sem rede\n",
             homeestado_mudancas_texto(mudou & HOMEESTADO_MUDOU_ESTRUTURA,
                                       txt, sizeof txt));
      fflush(stdout);
      desc_remontar_fileiras();
      if (estruturaNovaPedeRede(filsLote, nFilsLote, qual, sizeof qual)) {
        printf("[desc] a estrutura nova pede catalogo que esta volta nao "
               "buscou (%s): ciclo de rede depois deste\n", qual);
        fflush(stdout);
        desc_repetir_silencioso();
      }
      // With a network cycle requested (here, or by the reassembly itself, when a collection swallowed rows and a catalog
      // remained outside the ceiling), the snapshot is NOT saved. It would filter the next assembly to the keys of now, and
      // the missing one would never be requested.
      if (!repetirAoFim) {
        // Snapshot under the FINAL structure, and with the generation read NOW: the one from before the reassembly is no longer
        // the current one.
        HomeContexto ctxSalvo;
        unsigned estadoSalvo = homeestado_geracao();
        homeestado_contexto(&ctxSalvo);
        if (!(homeestado_mudancas(&ctxIni, &ctxSalvo) & HOMEESTADO_MUDOU_FONTE))
          salvarSnapshot(filsMontadas, nFileirasMontadas, estadoSalvo);
      }
    }
    // Saves only the COMPLETE result, not the partial publications: a cache with three rows would make the next startup be
    // born half-done and only complete when the network answered, which is exactly what the cache exists to avoid.
    //
    // THE CACHE ONLY ASKS ABOUT THE SOURCE. It stores the screen block as it is (already rearranged above), and cat_ler_cache
    // only checks owner, profile and language. Structure is not its business. Requiring the whole homeestado generation, as up
    // to 1.4.4 did, refused the cache over any change of structure between the start and the end (in @rawldon's log, 0.9 s after
    // the home published and registered the collection rows: a probable candidate, not measured), and the next startup was born
    // without cache.
    // Owner and profile are those of the START of this cycle, and cat_gravar_cache_se_identidade checks them against the current
    // ones before and after writing.
    { HomeContexto ctxCache;
      homeestado_contexto(&ctxCache);
      if (!(homeestado_mudancas(&ctxIni, &ctxCache) & HOMEESTADO_MUDOU_FONTE))
        cat_gravar_cache_se_sessao(dirArteDesc, donoIni, ctxIni.perfil, descSessao());
      else
        printf("[desc] cache descartado: conta/perfil/addons mudou durante a montagem\n");
    }
  } else {
    printf("[desc] nada veio da rede; segue o catalogo do pacote\n");
  }
  fflush(stdout);
  free(lote);
  listasAbandonar(listas);   // only left over if the batch came in empty before using them
  buscandoSoltar();
  // A request that arrived WITH the cycle already in the air runs now, with the credentials that came in midway. Zeroing the mark
  // before firing prevents a pthread_create failure from leaving the request stuck forever.
  if (repetirAoFim) {
    repetirAoFim = 0;
    // ALREADY SERVED REQUEST: no other one arrived after this cycle read the addon list, so repeating would give the same result.
    // See geracaoPedida.
    if (geracaoLida == geracaoPedida)
      printf("[desc] remontagem dispensada: a lista nova entrou nesta volta\n");
    else
      descIniciarAdiado();
  }
  return NULL;

condenada:
  // CONDEMNED CYCLE: see CONDEMNED at the start. Nothing of this cycle has been published since it was condemned (partial
  // publications check the generation), and the new cycle reads the credentials, language and addon list of now. The request
  // that condemned it is served by it, so the "repeat at the end" mark drops.
  printf("[desc] montagem interrompida (%s): remontagem pedida "
         "(credencial/addons/idioma); recomecando ja\n", ondeParou);
  fflush(stdout);
  socialSoltar(social);
  listasAbandonar(listas);
  free(lote);
  repetirAoFim = 0;
  buscandoSoltar();
  desc_iniciar();   // condemned one only passes the minimum between cycles (see above)
  return NULL;
#undef CONDENADA
#undef LISTAS_SE_PRONTAS
}

// ATOMIC CYCLE START. The `buscando` test and the mark are under listaTrava, in the same section. Before, the test came WITHOUT
// the lock and the mark only afterwards, so two callers (the postponed thread waking up, the condemned cycle restarting, and the
// frame loop) passed together and launched two montar() calls. No network under the lock; pthread_create stays outside it
// (montar takes listaTrava right away).
// `conferirVoltas`: starts only if no cycle has started since `voltasAoAgendar` (the postponed thread).
// `repetirSeOcupado`: with a cycle in the air, it repeats at the end instead of the request being ignored. tests/desc_iniciar_corrida.sh.
enum { DESC_INICIOU, DESC_OCUPADO, DESC_ATENDIDO };
static int descIniciarTravado(int conferirVoltas, unsigned voltasAoAgendar,
                              int repetirSeOcupado, int apenasAbertura) {
  pthread_t th;
  NvPerfilSessao sessao;
  unsigned long long agora = descAgoraMs();
  pthread_mutex_lock(&listaTrava);
  sessao = nv_perfil_sessao_ler();
  if (apenasAbertura && (!descobertaInicializada || !aberturaPendente ||
      aberturaSessao != sessao || !aberturaFontesProntas || agora < aberturaRetentarEm)) {
    pthread_mutex_unlock(&listaTrava);
    return DESC_ATENDIDO;
  }
  // An old condemned worker cannot restart under the target identity before
  // its addon/configuration cache has been installed on the drawing thread.
  if (descobertaInicializada && (aberturaSessao != sessao ||
      (aberturaPendente && !aberturaFontesProntas))) {
    int semAbertura = aberturaSessao != sessao;
    aberturaPendente = 1;  // The drawing thread opens/prepares before retrying.
    pthread_mutex_unlock(&listaTrava);
    printf("[desc] volta recusada: %s\n", semAbertura
           ? "sessao do perfil ainda nao aberta (desc_abrir_sessao)"
           : "abertura do perfil esperando os addons da conta");
    fflush(stdout);
    return DESC_ATENDIDO;
  }
  if (conferirVoltas && descVoltas != voltasAoAgendar) {
    pthread_mutex_unlock(&listaTrava);
    printf("[desc] volta adiada dispensada: outra volta ja comecou depois do pedido\n");
    fflush(stdout);
    return DESC_ATENDIDO;
  }
  if (buscando) {
    if (apenasAbertura && montagemSessao == sessao) aberturaPendente = 0;
    else if (repetirSeOcupado) { descDeb.adiado = 0; repetirAoFim = 1; }   // the cycle in the air repeats at the end
    pthread_mutex_unlock(&listaTrava);
    if (!repetirSeOcupado) { printf("[desc] ja montando; pedido ignorado\n"); fflush(stdout); }
    return DESC_OCUPADO;
  }
  if (aberturaPendente) {
    printf("[desc] retry discovery: profile session opened and sources ready\n");
    fflush(stdout);
  }
  buscando = 1;
  listaLidaNaVolta = 0;
  nv_desc_iniciou(&descDeb, agora);
  descVoltas++;
  descPedidoPessoa = 0;   // this cycle serves the person's request
  montagemGeracao++;
  montagemSessao = sessao;
  descobertaInicializada = 1;
  if (!aberturaPendente) aberturaSessao = sessao;
  if (aberturaSessao == sessao) aberturaPendente = 0;
  pthread_mutex_unlock(&listaTrava);
  if (pthread_create(&th, NULL, montar, NULL) != 0) {
    // DO NOT FAIL SILENTLY. On webOS a pthread_create never failed, and the error path was just a flag. On the WASM target the thread
    // is a browser Worker, which is a limited resource and CAN run out. When it runs out, the home stays with the package catalog
    // forever, and there is no line in the log saying why.
    pthread_mutex_lock(&listaTrava);
    buscando = 0;
    if (aberturaSessao == sessao && nv_perfil_sessao_atual(sessao)) {
      aberturaPendente = 1;
      aberturaRetentarEm = agora + 1000;
    }
    pthread_mutex_unlock(&listaTrava);
    printf("[desc] discovery refused: pthread_create failed; retry pending in 1000 ms\n");
    fflush(stdout);
  }
  else pthread_detach(th);
  return DESC_INICIOU;
}
void desc_iniciar(void) { (void)descIniciarTravado(0, 0, 0, 0); }

static void descTentarAbertura(void) {
  (void)descIniciarTravado(0, 0, 1, 1);
}

int desc_sessao_aberta(void) {
  int aberta;
  pthread_mutex_lock(&listaTrava);
  aberta = aberturaSessao == nv_perfil_sessao_ler();
  pthread_mutex_unlock(&listaTrava);
  return aberta;
}

void desc_sessao_passo(void) { descTentarAbertura(); }

void desc_sessao_preparada(void) {
  NvPerfilSessao sessao = nv_perfil_sessao_ler();
  pthread_mutex_lock(&listaTrava);
  if (aberturaPendente && aberturaSessao == sessao) {
    aberturaFontesProntas = 1;
    montSilenciosa = 0;
    descPedidoPessoa = 1;
  }
  pthread_mutex_unlock(&listaTrava);
  descTentarAbertura();
}

// Rebuild after a credential change (linking Trakt, receiving the TMDB key through the account). Calling desc_iniciar() directly
// does NOT solve it: if a cycle is in the air, it returns silently, and the request is lost in exactly the common case. The person
// links Trakt while the startup sync is still running, and the Trakt rows only appear at the next startup. That was the report
// "ativa o trakt e nao atualiza" ("turn on trakt and it does not update").
int desc_catalogos_fora(void) { return catalogosFora; }

// REBUILDS THE ROWS WITHOUT TOUCHING THE NETWORK.
//
// A change of ORDER (of the account or here), of COLLECTION or of the LIMIT does not change a single
// item: it changes which rows exist and in what sequence. Until now all of that went through
// desc_repetir(), which redoes the WHOLE cycle: Trakt, manifests and every catalog again. The cost was not
// only time: since the second cycle publishes a different set of rows from the first, the home loaded one
// catalog, swapped it for another, and only then settled on the final order. That is what the owner
// described, and the fix for issue #18 would have made it MORE visible, because from there on the two cycles
// differ even more (in the first the collections have not arrived yet, so their catalogs become loose rows;
// in the second, they have not).
//
// Here the row list of the last assembly is reordered and filtered in memory, and republished by
// cat_republicar_fileiras. No HTTP, no new thread.
//
// THE SYNTHESIZED ROWS STAY WHERE THEY ARE. "Continuar assistindo" and "Amigos assistindo" have no `base`:
// they are not an addon catalog and do not take part in the order, or the union would push them to the end as
// unknown keys.
void desc_remontar_fileiras(void) {
  if (!nv_perfil_sessao_atual(montagemSessao)) return;
  static CatFileira saidaFil[CAT_FIL_MAX];
  const char *chaves[CAT_FIL_MAX];
  int idxCat[CAT_FIL_MAX], ordem[CAT_FIL_MAX], antes[CAT_FIL_MAX];
  int i, k, q, nCat = 0, nOut = 0, teto, engolidas = 0;
  if (nFileirasMontadas < 1) return;

  // 1. the fixed ones first, in the order they already had.
  // Casa (2026-12-15): except "Filmes em breve", which goes back below the first catalogs (emBrevePosicao) after step 3.
  int emBreve = -1;
  for (i = 0; i < nFileirasMontadas && nOut < CAT_FIL_MAX; i++) {
    if (!strcmp(filsMontadas[i].chave, DESC_EM_BREVE_CHAVE)) { emBreve = i; continue; }
    if (!filsMontadas[i].base[0]) saidaFil[nOut++] = filsMontadas[i];
  }

  // 2. as de catalogo, filtradas pelas mesmas regras de desligada().
  for (i = 0; i < nFileirasMontadas; i++) {
    const CatFileira *f = &filsMontadas[i];
    if (!f->base[0]) continue;
    if (heroAlimChave[0] && !strcmp(f->chave, heroAlimChave) &&
        fil_estado_chave(f->chave) != FIL_NA_HOME) continue;   // #327: back to the end
    if (fil_oculta(f->chave) || (catordem_oculta(f->chave, f->chave) && !fil_adicionada_na_tv(f->chave))) continue;
    if (dentroDeColecaoVisivelBase(f->base, f->tipo, f->catId) &&
        !fil_adicionada_na_tv(f->chave)) { engolidas++; continue; }
    if (nCat < CAT_FIL_MAX) { chaves[nCat] = f->chave; idxCat[nCat] = i; nCat++; }
  }
  // ALWAYS, and not only when it swallowed: the line exists for the case where it SHOULD have swallowed and did not,
  // which is #18. With "colecoes=0" the reporter has no collection; with "colecoes>0 sem-base>0" the collections
  // arrived but the addon's manifest did not yet, so none matches; with "sem-base=0 engolidas=0" the match failed for
  // another reason, and the problem is the comparison, not the order of arrival.
  printf("[col] fileiras de catalogo=%d engolidas=%d (%d na declaracao) | "
         "colecoes=%d fontes-sem-base=%d\n", nCat, engolidas,
         engolidasNaDeclaracao, col_n(), col_fontes_sem_base());
  // WITH engolidas=0 AND colecoes>0, what is missing is to see BOTH sides of the comparison. The base is REDACTED by
  // rede_url_publica: the Xperience one carries a JWT inside the path, and this log is read and pasted into defect reports.
  // THE BLIND DUMP DID NOT ANSWER THE QUESTION and was replaced.
  //
  // It printed the first 8 rows and the first 6 sources. With 137 folders, the 6 all come from the FIRST folder, and the
  // #18 reporter sent exactly that: six sources of "Streaming/Netflix" next to rows of Cinemeta and Xperience that have
  // nothing to do with them. Two sides that do not touch do not say which field failed.
  //
  // Now the question is per row: how far it got (see col_diagnostico). The level separates the causes that look alike
  // today: addon outside a collection, a changed `type`, a different `catId`, and the case where the match worked and the
  // hidden group is what hid the row.
  if (!engolidas && !engolidasNaDeclaracao && col_n() > 0) {
    int i2;
    for (i2 = 0; i2 < nCat && i2 < 12; i2++) {
      const CatFileira *f2 = &filsMontadas[idxCat[i2]];
      char grupo[64];
      int nivel = col_diagnostico(f2->base, f2->tipo, f2->catId,
                                  grupo, sizeof grupo);
      static const char *porque[4] = {
        "nenhuma colecao usa este addon",
        "colecao tem o addon, mas com outro tipo",
        "colecao tem addon e tipo, mas outro id de catalogo",
        "CASOU — nao engoliu porque o grupo esta oculto"
      };
      printf("[col]   %s (%s): nivel=%d %s%s%s\n",
             f2->catId, f2->tipo, nivel, porque[nivel],
             grupo[0] ? " | grupo=" : "", grupo[0] ? grupo : "");
      // LEVEL 3 MUST SAY WHO HID IT. There are two independent lists with the same effect on screen: the choice made on this TV
      // (fileiras.txt) and the one that came from the account. Without separating them the reporter does not know where to
      // undo, and I already spent one round assuming it was the local one when the file did not even exist on the device.
      if (nivel == 3) {
        char ch[96];
        col_chave_grupo(grupo, ch, sizeof ch);
        printf("[col]     %s oculto por: %s%s\n", ch,
               fil_oculta(ch) ? "esta TV " : "",
               catordem_oculta(ch, ch) ? "a conta" : "");
      }
    }
  }
  fflush(stdout);

  for (k = 0; k < nCat; k++) ordem[k] = k;
  if (catordem_tem_ordem() && nCat > 0) {
    memcpy(antes, ordem, sizeof(int) * (size_t)nCat);
    q = catordem_unir(chaves, nCat, ordem, CAT_FIL_MAX);
    for (k = 0; k < q; k++) ordem[k] = antes[ordem[k]];
    nCat = q;
  }
  if (fil_tem_ordem() && nCat > 0) {
    const char *c2[CAT_FIL_MAX];
    for (k = 0; k < nCat; k++) c2[k] = filsMontadas[idxCat[ordem[k]]].chave;
    memcpy(antes, ordem, sizeof(int) * (size_t)nCat);
    q = fil_unir(c2, nCat, ordem, CAT_FIL_MAX);
    for (k = 0; k < q; k++) ordem[k] = antes[ordem[k]];
    nCat = q;
  }

  teto = fil_limite() + nOut;
  if (teto < 1 || teto > CAT_FIL_MAX) teto = CAT_FIL_MAX;
  for (k = 0; k < nCat && nOut < teto && nOut < CAT_FIL_MAX; k++)
    saidaFil[nOut++] = filsMontadas[idxCat[ordem[k]]];
  // Casa (2026-12-15): see step 1.
  if (emBreve >= 0 && nOut < CAT_FIL_MAX) {
    int pos = emBrevePosicao(saidaFil, nOut);
    memmove(saidaFil + pos + 1, saidaFil + pos, sizeof(CatFileira) * (size_t)(nOut - pos));
    saidaFil[pos] = filsMontadas[emBreve];
    nOut++;
  }

  // #327: the row that is only for the highlight stays, outside the limit's count.
  if (heroAlimChave[0] && nOut < CAT_FIL_MAX) {
    int ja = 0;
    for (i = 0; i < nOut && !ja; i++) ja = !strcmp(saidaFil[i].chave, heroAlimChave);
    for (i = 0; !ja && i < nFileirasMontadas; i++)
      if (!strcmp(filsMontadas[i].chave, heroAlimChave)) { saidaFil[nOut++] = filsMontadas[i]; break; }
  }
  printf("[desc] fileiras remontadas sem rede: %d de %d%s\n",
         nOut, nFileirasMontadas,
         engolidas ? " (algumas engolidas por colecao)" : "");
  fflush(stdout);
  nFileirasMontadas = nOut;
  memcpy(filsMontadas, saidaFil, sizeof(CatFileira) * (size_t)nOut);
  DESC_PUBLICAR(cat_republicar_fileiras(saidaFil, nOut));

  // THE SLOT THE COLLECTION FREED MUST BE FILLED, and only the network has what to fill it with.
  //
  // The second half of #18 is this: "they still take up the 16-row limit and push other collections". During assembly the
  // filter runs BEFORE a task is created, so a catalog inside a collection takes no slot at all: checked in
  // tests/colfileiras.sh. But when the collections arrive AFTER the assembly has finished (slow sync, or a collection
  // created in the web app with the TV on), the ceiling was already spent: here the swallowed rows leave and the home is left
  // with FEWER rows than the limit, with the catalogs that the ceiling had cut lost for good. They were never downloaded, so
  // there is nothing to reorder.
  //
  // That is why the republishing comes first (the screen improves at once, without waiting for the network), and the cycle is
  // only requested when both conditions hold: some row left because of a collection AND there was a catalog the ceiling
  // stopped from being requested. There is no loop: the new cycle already assembles with the collections loaded, so the next
  // pass through here no longer swallows anything. Zeroing the count makes this explicit instead of relying on the value the
  // next assembly will write.
  if (engolidas && catalogosNaoPedidos > 0) {
    printf("[desc] %d fileira(s) sairam por estarem dentro de colecao e %d "
           "catalogo(s) ficaram fora do teto: pedindo ciclo para preencher\n",
           engolidas, catalogosNaoPedidos);
    fflush(stdout);
    catalogosNaoPedidos = 0;
    desc_repetir_silencioso();
  }
}

static void repetirInterno(void);
void desc_repetir(void) {
  montSilenciosa = 0;
  descPedidoPessoa = 1;
  repetirInterno();
}
// Same request, without lighting the island alert: sync, a reassembly that the discovery itself asks for, an addon list that
// changed on its own.
void desc_repetir_silencioso(void) {
  if (!buscando) montSilenciosa = 1;
  repetirInterno();
}
// The deferred thread carries in its argument what it needs (how long to sleep and the cycle mark of the SCHEDULING): reading the
// global descVoltasAoAgendar after sleeping read the mark of a LATER scheduling, and let a cycle go before the minimum.
typedef struct { unsigned ms, voltas; } DescAdiado;
static void *adiadoFio(void *arg) {
  DescAdiado a = *(DescAdiado *)arg;
  struct timespec t = { a.ms / 1000u, (long)(a.ms % 1000u) * 1000000L };
  free(arg);
  nanosleep(&t, NULL);
  (void)descIniciarTravado(1, a.voltas, 1, 0);
  return NULL;
}
// Starts a cycle respecting the minimum between cycles; requests within the interval become ONE scheduling. It never blocks
// the caller.
static void descIniciarAdiado(void) {
  long w;
  pthread_t th;
  DescAdiado *a;
  unsigned voltas;
  if (descPedidoPessoa) { descPedidoPessoa = 0; desc_iniciar(); return; }
  pthread_mutex_lock(&listaTrava);
  w = nv_desc_pedido(&descDeb, descAgoraMs());
  voltas = descVoltas;
  pthread_mutex_unlock(&listaTrava);
  if (w == 0) { desc_iniciar(); return; }
  if (w < 0) {
    printf("[desc] remontagem coalescida: ja ha uma agendada (minimo %llu s entre voltas)\n",
           NV_DESC_MIN_MS / 1000ull);
    fflush(stdout); return;
  }
  printf("[desc] remontagem adiada %ld ms (minimo %llu s entre voltas)\n", w, NV_DESC_MIN_MS / 1000ull);
  fflush(stdout);
  a = malloc(sizeof *a);
  if (a) { a->ms = (unsigned)w; a->voltas = voltas; }
  if (!a || pthread_create(&th, NULL, adiadoFio, a) != 0) {
    free(a);
    pthread_mutex_lock(&listaTrava); descDeb.adiado = 0; pthread_mutex_unlock(&listaTrava);
    desc_iniciar(); return;
  }
  pthread_detach(th);
}
static void repetirInterno(void) {
  geracaoPedida++;
  if (!buscando) { montagemGeracao++; descIniciarAdiado(); return; }
  repetirAoFim = 1;
  // It only condemns the cycle in the air if it has already run the minimum: before that the request waits for its end (which
  // publishes what it already has) and becomes ONE new cycle. The person's request always condemns (descPedidoPessoa).
  if (!descPedidoPessoa && !nv_desc_pode_condenar(&descDeb, descAgoraMs())) {
    printf("[desc] remontagem pedida; volta em curso e recente: termina e repete uma vez\n");
    fflush(stdout);
    return;
  }
  montagemGeracao++;
  printf("[desc] remontagem pedida; a volta em curso para no proximo ponto seguro e recomeca\n");
  fflush(stdout);
}

// #319: THE ADDON LIST CHANGED (removed from the account, turned off on the TV): ITS ROWS LEAVE THE SCREEN AT ONCE, without waiting
// for the network cycle (~20 s on the TV, and the Home from a start taken from the cache (catalogo-rede.bin) has the rows of the
// old set until then). Only an addon catalog row (base != "") is a candidate; the fixed ones (continue, social, personal servers)
// have no base. It matches on the base, the same one the assembly recorded in CatFileira.base. With no list (no known addon) nothing
// leaves: an empty list is "I do not know yet", not "I removed them all". The cycle that comes next publishes the right set on top.
static int baseDeAddonLigado(const char *base) {
  int i, n = addons_n();
  for (i = 0; i < n; i++)
    if (addons_ativo(i) && !strcmp(addons_base(i), base)) return 1;
  return 0;
}
int desc_tirar_fileiras_de_addons_ausentes(void) {
  static CatFileira publicadas[CAT_FIL_MAX], restam[CAT_FIL_MAX];
  int i, np = 0, nr = 0, tirou = 0;
  if (addons_n() < 1) return 0;
  { int n = cat_n_fileiras();
    for (i = 0; i < n && np < CAT_FIL_MAX; i++) {
      const CatFileira *f = cat_fileira(i);
      if (f) publicadas[np++] = *f;
    } }
  for (i = 0; i < np; i++) {
    if (publicadas[i].base[0] && !baseDeAddonLigado(publicadas[i].base)) { tirou++; continue; }
    restam[nr++] = publicadas[i];
  }
  if (!tirou) return 0;
  // The cycle in progress owns filsMontadas: touching it here races with it, and it ends by publishing the new set anyway.
  if (!buscando) {
    int w = 0;
    for (i = 0; i < nFileirasMontadas; i++)
      if (!filsMontadas[i].base[0] || baseDeAddonLigado(filsMontadas[i].base))
        filsMontadas[w++] = filsMontadas[i];
    nFileirasMontadas = w;
  }
  DESC_PUBLICAR(cat_republicar_fileiras(restam, nr));
  printf("[desc] %d fileira(s) de addon removido/desligado sairam da tela na hora\n", tirou);
  fflush(stdout);
  return tirou;
}

// See descoberta.h and listaLidaNaVolta. Only the LIST changed: the cycle that has not read it yet will read the new one, and the
// Trakt it already fetched stays valid.
void desc_repetir_addons(void) {
  int atendido;
  desc_tirar_fileiras_de_addons_ausentes();
  pthread_mutex_lock(&listaTrava);
  atendido = buscando && !listaLidaNaVolta;
  if (atendido) { geracaoPedida++; repetirAoFim = 1; }
  pthread_mutex_unlock(&listaTrava);
  if (!atendido) { desc_repetir_silencioso(); return; }
  printf("[desc] addons novos: a volta em curso ainda nao leu a lista; atendido por ela\n");
  fflush(stdout);
}

// #294: PROFILE SWITCH. The published block and the mounted windows (filsMontadas) belong to the profile that left: until the new
// discovery finishes, the Home showed the rows of the other profile (logs 2KGKSE/DSWQTX: "19 fileiras na tela, 40 no catalogo"
// right after "perfil ativo: 1") and the screen recorded those keys in the rows file of the new profile. It empties both; the cycle
// that runs next publishes the right catalog. catalogo-rede.bin is already per user+profile (CacheCab) and is refused when it does
// not match.
void desc_esquecer_catalogo_perfil(void) {
  // With a cycle in progress it owns filsMontadas and publishes the new set.
  if (!buscando) nFileirasMontadas = 0;
  cat_definir_tudo(NULL, 0, NULL, 0);
}

// Logout: releases the manifest cache (and that of the account that left) and resets the discovery state so the next session starts
// clean. The manifest cache is the only persistent allocation between cycles that belongs to this module.
void desc_esquecer(void) {
  maniCacheLimpar();
}

void desc_ocultar_vistos_atualizar(void) {
  static int anterior = -1;
  int ocultar = ajustes_ocultar_filmes_vistos();
  if (anterior == ocultar) return;
  // Startup already assembles with the saved value. Only the transition requested on screen needs an extra cycle; a progress review
  // does not trigger anything here.
  int preencher = anterior == 0 && ocultar;
  anterior = ocultar;
  if (preencher) desc_repetir_silencioso();
}

// --- episodios sob demanda ---------------------------------------------------

// SERIES /meta LRU CACHE.
//
// ONE Cinemeta response brings ALL the seasons: the `videos` arrive whole and the filter by season happens here below, for free.
// Even so, each season change was downloading the whole body again: on a long series that is hundreds of kilobytes of JSON per tap
// on a season pill, and that was what the owner felt as "slow to update when changing seasons".
//
// Keeping only the last series made going back to the previous title repeat the whole transfer. Four responses cover normal
// back-and-forth navigation without letting memory use grow without limit.
//
// 12 and not 4 since the "catalog first" sheet (metaCatalogo) keeps up to four responses per open title (source addon, another
// addon, Cinemeta, ARM): with 4 slots a single title would take the whole cache. The id stayed at 96 because "xperience:<long id>"
// went past 40, and two ids with the same beginning would share the key.
#define META_CACHE_N 12
static struct { char id[256]; char *corpo; unsigned uso; time_t quando; } metaCache[META_CACHE_N];
static unsigned metaRelogio;
static pthread_mutex_t metaTrava = PTHREAD_MUTEX_INITIALIZER;
#define META_TTL_S (6 * 60 * 60)
#ifdef __EMSCRIPTEN__
#include "dados.h"
#define META_FS_TRAVAR() dados_fs_travar()
#define META_FS_LIBERAR() dados_fs_liberar()
#else
#define META_FS_TRAVAR() ((void)0)
#define META_FS_LIBERAR() ((void)0)
#endif
const char *dados_dir(void);
static void metaChaveContexto(const char *id, char *dst, size_t n) {
  const char *usuario = sessao_usuario();
  snprintf(dst, n, "%s/%d/%s/%s", usuario ? usuario : "", perfis_ativo(), desc_tmdb_idioma(), id);
}
static int metaDiscoNome(const char *chave, char *dst, size_t n) {
  char nome[32];
  snprintf(nome, sizeof nome, "meta-%02u.txt", hashBaseAddon(chave) % 64);
  if (!dados_caminho(dst, (unsigned)n, nome)) return 0;
  return 1;
}
// ponytail: 64 slots (a collision becomes a miss), up to 256 KiB per body and a 6 h validity.
// No new index: enlarge the slots only if the miss rate justifies it.
static char *metaDiscoLer(const char *chave) {
  char nome[700], linha[300]; long quando;
  char *corpo = NULL;
  if (!metaDiscoNome(chave, nome, sizeof nome)) return NULL;
  META_FS_TRAVAR();
  FILE *f = fopen(nome, "rb");
  if (!f) { META_FS_LIBERAR(); return NULL; }
  if (fgets(linha, sizeof linha, f) && sscanf(linha, "%ld", &quando) == 1 &&
      quando <= (long)time(NULL) && time(NULL) - quando < META_TTL_S &&
      fgets(linha, sizeof linha, f)) {
    linha[strcspn(linha, "\n")] = 0;
    if (!strcmp(linha, chave)) {
      long ini = ftell(f), fim;
      if (!fseek(f, 0, SEEK_END) && (fim = ftell(f)) > ini && fim - ini <= 256 * 1024 &&
          !fseek(f, ini, SEEK_SET)) {
        corpo = malloc((size_t)(fim - ini) + 1);
        if (corpo) {
          if (fread(corpo, 1, (size_t)(fim - ini), f) == (size_t)(fim - ini)) corpo[fim - ini] = 0;
          else { free(corpo); corpo = NULL; }
        }
      }
    }
  }
  fclose(f);
  META_FS_LIBERAR();
  return corpo;
}
static void metaDiscoGravar(const char *chave, const char *corpo) {
  char nome[700], tmp[720];
  if (!corpo || strlen(corpo) > 256 * 1024 || !metaDiscoNome(chave, nome, sizeof nome)) return;
  snprintf(tmp, sizeof tmp, "%s.tmp", nome);
  META_FS_TRAVAR();
  FILE *f = fopen(tmp, "wb");
  if (!f) { META_FS_LIBERAR(); return; }
  int ok = fprintf(f, "%ld\n%s\n%s", (long)time(NULL), chave, corpo) > 0;
  if (fclose(f)) ok = 0;
  if (ok) ok = rename(tmp, nome) == 0;
  if (!ok) remove(tmp);
  META_FS_LIBERAR();
#ifdef __EMSCRIPTEN__
  if (ok) dados_marcar_sujo(1);
#endif
}
static char *metaCacheObter(const char *id) {
  char chave[256], msg[220];
  metaChaveContexto(id, chave, sizeof chave);
  char *r = NULL;
  pthread_mutex_lock(&metaTrava);
  for (int i = 0; i < META_CACHE_N; i++)
    if (metaCache[i].corpo && !strcmp(metaCache[i].id, chave) &&
        metaCache[i].quando <= time(NULL) && time(NULL) - metaCache[i].quando < META_TTL_S) {
      metaCache[i].uso = ++metaRelogio;
      r = strdup(metaCache[i].corpo);
      break;
    }
  const char *fonte = r ? "memoria" : "disco";
  if (!r) r = metaDiscoLer(chave);
  pthread_mutex_unlock(&metaTrava);
  if (r) {
    snprintf(msg, sizeof msg, "meta: origem chave=%s fonte=%s", id, fonte);
    marco(msg);
  }
  return r;
}

static void metaCacheGuardar(const char *id, const char *corpo) {
  char chave[256];
  metaChaveContexto(id, chave, sizeof chave);
  int vaga = 0;
  char *copia = strdup(corpo);
  if (!copia) return;
  pthread_mutex_lock(&metaTrava);
  for (int i = 0; i < META_CACHE_N; i++) {
    if (metaCache[i].corpo && !strcmp(metaCache[i].id, chave)) { vaga = i; break; }
    if (!metaCache[i].corpo || metaCache[i].uso < metaCache[vaga].uso) vaga = i;
  }
  free(metaCache[vaga].corpo);
  metaCache[vaga].corpo = copia;
  metaCache[vaga].uso = ++metaRelogio;
  metaCache[vaga].quando = time(NULL);
  snprintf(metaCache[vaga].id, sizeof metaCache[vaga].id, "%s", chave);
  metaDiscoGravar(chave, corpo);
  pthread_mutex_unlock(&metaTrava);
  char msg[220];
  snprintf(msg, sizeof msg, "meta: recebida chave=%s fonte=rede", id);
  marco(msg);
}

// --- LOCALIZED TEXT (#176) ---------------------------------------------------
//
// Cinemeta, Trakt and Simkl only speak English. Whoever has a localized metadata addon and/or TMDB in a language other than English
// asked for localized text and received English: the setting "Prefere a ficha do addon de metadados" (ajustes_meta_externo) was read
// by nobody, and Continue Watching never asked any source other than Trakt.

// Is the configured TMDB language not English?
static int idiomaNaoIngles(void) {
  const char *l = desc_tmdb_idioma();
  return l && l[0] && strncmp(l, "en", 2) != 0;
}

// REMEMBERED FAILURE. An addon that did not answer (or answered 404) to this /meta is not asked again for 5 min: the title's sheet
// queries the same source in more than one place (text, episodes, genres) and a slow addon cost the WHOLE timeout every time, so the
// detail page stopped responding for it.
#define META_NEG_N 24
static struct { char chave[96]; long quando; } metaNeg[META_NEG_N];
static int metaNegProx;

static int metaNegAtiva(const char *chave) {
  int i, r = 0;
  pthread_mutex_lock(&metaTrava);
  for (i = 0; i < META_NEG_N; i++)
    if (metaNeg[i].chave[0] && !strcmp(metaNeg[i].chave, chave) &&
        time(NULL) - metaNeg[i].quando < 300) { r = 1; break; }
  pthread_mutex_unlock(&metaTrava);
  return r;
}
static void metaNegGuardar(const char *chave) {
  pthread_mutex_lock(&metaTrava);
  snprintf(metaNeg[metaNegProx].chave, sizeof metaNeg[0].chave, "%s", chave);
  metaNeg[metaNegProx].quando = (long)time(NULL);
  metaNegProx = (metaNegProx + 1) % META_NEG_N;
  pthread_mutex_unlock(&metaTrava);
}
__attribute__((unused))   // so o teste limpa (tests/detalheanime.c)
static void metaNegLimpar(void) {
  pthread_mutex_lock(&metaTrava);
  memset(metaNeg, 0, sizeof metaNeg);
  pthread_mutex_unlock(&metaTrava);
}

// /meta/<type>/<id>.json from addon `i` (cache per addon+type+id), or NULL when the addon does not serve it (turned off, without the
// "meta" resource, and Cinemeta, which the caller already has) or did not answer. The URL carries a credential: nothing here logs it.
// `prazo` in seconds: localized text waits 15; the catalog sheet 8, so that a slow addon does not hold up the page.
static char *metaDoAddonT(int i, const char *tipo, const char *id, int prazo) {
  char url[NV_ADDON_PEDIDO_MAX], chave[96], idUrl[768], *c;
  const char *base;
  unsigned h;
  if (!addons_ativo(i) || !addons_sondado(i) || !addons_fornece(i, ADD_META)) return NULL;
  if (!nv_addon_id(idUrl, sizeof idUrl, id) || !idUrl[0]) return NULL;
  base = addons_base(i);
  if (!base || !base[0] || strstr(base, "cinemeta")) return NULL;
  h = hashBaseAddon(base);
  snprintf(chave, sizeof chave, "%08x/%s/%s", h, tipo, id);
  c = metaCacheObter(chave);
  if (c) return c;
  if (metaNegAtiva(chave)) return NULL;
  if (!descPedidoCoube(base, nv_addon_url(url, sizeof url, base, "/meta/%s/%s.json", tipo, idUrl),
                       sizeof url)) return NULL;
  c = metaprov_get_rede(url, prazo, NULL, NULL);
  if (c) metaCacheGuardar(chave, c);
  else metaNegGuardar(chave);
  return c;
}
static char *metaDoAddon(int i, const char *tipo, const char *id) {
  return metaDoAddonT(i, tipo, id, 15);
}

// Name and description of the ROOT of the "meta" object (js_texto would find the "name" of a video). 1 when there is a name; "meta":null
// and error responses give 0.
static int metaTextos(const char *corpo, char *tit, size_t nt, char *sin, size_t ns) {
  const char *m = corpo ? strstr(corpo, "\"meta\"") : NULL;
  if (tit && nt) tit[0] = 0;
  if (sin && ns) sin[0] = 0;
  if (!m) return 0;
  m += 6;
  while (*m == ' ' || *m == ':' || *m == '\n' || *m == '\t' || *m == '\r') m++;
  if (*m != '{') return 0;
  if (!js_texto_raiz_em(m, NULL, "name", tit, nt) || !tit[0]) return 0;
  if (sin && ns) { js_texto_raiz_em(m, NULL, "description", sin, ns); descSinopseLingua(sin); }
  return 1;
}

// Title and synopsis from the first active metadata addon that knows `id`.
static int textoDoAddon(const char *tipo, const char *id, char *tit, size_t nt,
                        char *sin, size_t ns, const char **nomeAddon) {
  int i, n = addons_n();
  for (i = 0; i < n; i++) {
    char *c = metaDoAddon(i, tipo, id);
    int ok;
    if (!c) continue;
    ok = metaTextos(c, tit, nt, sin, ns);
    free(c);
    if (ok) { if (nomeAddon) *nomeAddon = addons_nome(i); return 1; }
  }
  return 0;
}

// Title and synopsis from TMDB in the configured language: /find + /tv|movie/<id>.
// `logo` (may be NULL): with "Arte localizada" on, the TMDB logo IN THE LANGUAGE of the metadata, in the same request
// (append_to_response=images). Only the one in that language: the no-language one and the English one are what Continue Watching
// already has (metahub).
// Casa (2026-12-15): `poster` (may be NULL) gets the root poster_path of the same localized response, the poster TMDB
// picks for the language; `semLogo` is set when the language logo was looked for, none exists and the localized title
// differs from the original one, i.e. any logo the catalog sends is written in another language ("Proxies" vs
// "In nome di altri").
static int textoDoTmdb(const char *tipo, const char *id, char *tit, size_t nt,
                       char *sin, size_t ns, char *logo, size_t nl,
                       char *poster, size_t np, int *semLogo) {
  const char *chave = desc_chave_tmdb();
  int serie = !strcmp(tipo, "series");
  int querLogo = logo && nl && ajustes_tmdb_arte();
  char url[460], *c;
  long idT = 0;
  if (logo && nl) logo[0] = 0;
  if (poster && np) poster[0] = 0;
  if (semLogo) *semLogo = 0;
  if (!chave[0] || (!ajustes_tmdb_basico() && !querLogo)) return 0;
  snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id",
           TMDB, id, chave);
  c = rede_baixar(url, 8);
  if (!c) return 0;
  { const char *p = js_array(c, NULL, serie ? "tv_results" : "movie_results");
    if (p) idT = (long)js_num(p, js_fim(p), "id", 0.0); }
  free(c);
  if (idT <= 0) return 0;
  { char incImg[80] = "";
    if (querLogo)
      snprintf(incImg, sizeof incImg,
               "&append_to_response=images&include_image_language=%.2s",
               desc_tmdb_idioma());
    snprintf(url, sizeof url, "%s/%s/%ld?api_key=%s&language=%s%s",
             TMDB, serie ? "tv" : "movie", idT, chave, desc_tmdb_idioma(), incImg); }
  c = rede_baixar(url, 8);
  if (!c) return 0;
  tit[0] = sin[0] = 0;
  if (ajustes_tmdb_basico()) {
    js_texto_raiz(c, serie ? "name" : "title", tit, nt);
    js_texto_raiz(c, "overview", sin, ns);
  }
  if (querLogo) {
    const char *im = strstr(c, "\"images\"");
    const char *imObj = im ? strchr(im, '{') : NULL;
    const char *imFim = imObj ? js_fim(imObj) : NULL;
    const char *p = (imObj && imFim) ? js_array(imObj, imFim, "logos") : NULL;
    char base[3];
    snprintf(base, sizeof base, "%.2s", desc_tmdb_idioma());
    while (p && !logo[0]) {
      const char *f = js_fim(p);
      char iso[8] = "", fp[160] = "";
      js_texto(p, f, "iso_639_1", iso, sizeof iso);
      js_texto(p, f, "file_path", fp, sizeof fp);
      if (fp[0] == '/' && !ehSvg(fp) && !strcmp(iso, base))
        snprintf(logo, nl, "https://image.tmdb.org/t/p/w500%s", fp);
      p = js_prox(f);
    }
    if (!logo[0] && semLogo) {
      char tl[160] = "", to[160] = "";
      if (js_texto_raiz(c, serie ? "name" : "title", tl, sizeof tl) && tl[0] &&
          js_texto_raiz(c, serie ? "original_name" : "original_title", to, sizeof to) &&
          to[0] && strcmp(tl, to))
        *semLogo = 1;
    }
  }
  if (poster && np) {
    char pp[160] = "";
    if (js_texto_raiz(c, "poster_path", pp, sizeof pp) && pp[0] == '/' && !ehSvg(pp))
      snprintf(poster, np, "https://image.tmdb.org/t/p/w500%s", pp);
  }
  free(c);
  return tit[0] || sin[0] || (logo && nl && logo[0]) || (poster && np && poster[0]);
}

// Logo and background of the ROOT of the meta of the first metadata addon that knows `id` (#213). It is the addon the person chose with
// a language (AIOMetadata with ru, for example): its logo comes in their language. Continue Watching is born from Trakt with art from
// metahub/Cinemeta, so the English logo of the highlight at startup. Root and not first key: AIOMetadata's _providerArt comes first
// (#200). SVG does not decode and is left out.
static int arteDoAddon(const char *tipo, const char *id, char *logo, size_t nl,
                       char *fundo, size_t nf) {
  int i, n = addons_n();
  logo[0] = fundo[0] = 0;
  for (i = 0; i < n; i++) {
    char *c = metaDoAddon(i, tipo, id);
    const char *m = c ? strstr(c, "\"meta\"") : NULL;
    if (m) {
      m += 6;
      while (*m == ' ' || *m == ':' || *m == '\n' || *m == '\t' || *m == '\r') m++;
      if (*m == '{') {
        urlArteInteira(m, NULL, "logo", 1, logo, nl, id);
        urlArteInteira(m, NULL, "background", 1, fundo, nf, id);
        if (ehSvg(logo) || strncmp(logo, "http", 4)) logo[0] = 0;
        if (ehSvg(fundo) || strncmp(fundo, "http", 4)) fundo[0] = 0;
      }
    }
    free(c);
    if (logo[0] || fundo[0]) return 1;
  }
  return 0;
}

// Cache of the localized text: one request per title and per language, not one per row rebuild. A negative response is valid for 10 min
// (a network failure does not turn into "no translation" for the whole session).
//
// SAVED TO DISK (#213). Only in memory, it was born empty at every opening: Continue Watching from Trakt came out with Cinemeta's text
// (English), and the highlight, which reads the first item, showed the English synopsis until the network response swapped it 1-2 s
// later. Measured in the G5 log (ru): "[t] 2110 trakt continuar assistindo" with aplicarLocCache empty, and the Russian text only after
// fioLocalizar. With the file, the first frame is already in the language; the disk entry serves to paint, and the network still redoes
// it once per session (`doDisco`) so as not to freeze.
// Casa (2026-12-15): 256 entries (was 64) and two more fields, the language poster and "no logo in the language":
// the Top 10 rows of the home ask for them too now (desc_loc_arte), not only Continue Watching.
#define LOC_N 256
static struct { char chave[64]; char titulo[160]; char sinopse[900];
                char logo[512]; char fundo[512]; char poster[160]; int semLogo;
                int ok, doDisco; long quando; }
  locCache[LOC_N];
static int locProx;
static pthread_mutex_t locTrava = PTHREAD_MUTEX_INITIALIZER;

static void locChave(char *dst, size_t n, const char *tipo, const char *id) {
  snprintf(dst, n, "%s/%s/%s/%d", tipo, id, desc_tmdb_idioma(), ajustes_meta_externo());
}

// 1 = found a valid entry; *ok says whether there is text. An expired negative entry = 0.
// `disco` 0 refuses the entry that only came from the file (the network is the one that asks).
static int locLerEx(const char *chave, char *tit, size_t nt, char *sin, size_t ns,
                    char *logo, size_t nl, char *fundo, size_t nf, int *ok, int disco) {
  int i, achou = 0;
  pthread_mutex_lock(&locTrava);
  for (i = 0; i < LOC_N; i++) {
    if (!locCache[i].chave[0] || strcmp(locCache[i].chave, chave)) continue;
    if (!locCache[i].ok && time(NULL) - locCache[i].quando > 600) break;
    if (locCache[i].doDisco && !disco) break;
    *ok = locCache[i].ok;
    if (*ok) {
      snprintf(tit, nt, "%s", locCache[i].titulo);
      snprintf(sin, ns, "%s", locCache[i].sinopse);
      if (logo && nl) snprintf(logo, nl, "%s", locCache[i].logo);
      if (fundo && nf) snprintf(fundo, nf, "%s", locCache[i].fundo);
    }
    achou = 1;
    break;
  }
  pthread_mutex_unlock(&locTrava);
  return achou;
}

static void locGuardar(const char *chave, const char *tit, const char *sin,
                       const char *logo, const char *fundo, const char *poster,
                       int semLogo, int ok) {
  int i, vaga = -1;
  pthread_mutex_lock(&locTrava);
  for (i = 0; i < LOC_N; i++)
    if (!strcmp(locCache[i].chave, chave)) { vaga = i; break; }
  if (vaga < 0) { vaga = locProx; locProx = (locProx + 1) % LOC_N; }
  snprintf(locCache[vaga].chave, sizeof locCache[vaga].chave, "%s", chave);
  snprintf(locCache[vaga].titulo, sizeof locCache[vaga].titulo, "%s", ok ? tit : "");
  snprintf(locCache[vaga].sinopse, sizeof locCache[vaga].sinopse, "%s", ok ? sin : "");
  snprintf(locCache[vaga].logo, sizeof locCache[vaga].logo, "%s", ok && logo ? logo : "");
  snprintf(locCache[vaga].fundo, sizeof locCache[vaga].fundo, "%s", ok && fundo ? fundo : "");
  snprintf(locCache[vaga].poster, sizeof locCache[vaga].poster, "%s", ok && poster ? poster : "");
  locCache[vaga].semLogo = ok && semLogo;
  locCache[vaga].ok = ok;
  locCache[vaga].doDisco = 0;
  locCache[vaga].quando = (long)time(NULL);
  pthread_mutex_unlock(&locTrava);
}

// --- THE FILE (loc-texto.txt in the data folder) ----------------------------
// One line per entry with text: key, title, synopsis, logo, background, separated by TAB; TAB, newline and backslash escaped. The first
// line is the identity (account and profile), as in the catalog cache: an addon's art URL may carry configuration, and a file from another
// account is discarded. Without a writable folder (dados_dir empty, the tests) there is no file and everything stays in memory only.
#ifdef __EMSCRIPTEN__
#include "dados.h"
#define LOC_FS_TRAVAR()   dados_fs_travar()
#define LOC_FS_LIBERAR()  dados_fs_liberar()
#define LOC_MARCAR_SUJO() dados_marcar_sujo(1)
#else
#define LOC_FS_TRAVAR()   ((void)0)
#define LOC_FS_LIBERAR()  ((void)0)
#define LOC_MARCAR_SUJO() ((void)0)
#endif
const char *dados_dir(void);
static int locDiscoLido;

static int locCaminho(char *dst, size_t n) {
  if (!dados_caminho(dst, (unsigned)n, "loc-texto.txt")) return 0;
  return 1;
}

static void locEscapar(FILE *f, const char *s) {
  for (; *s; s++) {
    if (*s == '\t') fputs("\\t", f);
    else if (*s == '\n') fputs("\\n", f);
    else if (*s == '\r') continue;
    else if (*s == '\\') fputs("\\\\", f);
    else fputc(*s, f);
  }
}

// Corta o campo em `p` ate o proximo TAB, desescapando. Devolve o resto.
static char *locCampo(char *p, char *dst, size_t n) {
  size_t k = 0;
  while (*p && *p != '\t' && *p != '\n') {
    char c = *p++;
    if (c == '\\' && *p) { c = *p++; c = c == 't' ? '\t' : c == 'n' ? '\n' : c; }
    if (k + 1 < n) dst[k++] = c;
  }
  if (n) dst[k] = 0;
  return *p == '\t' ? p + 1 : p;
}

static void locIdentidade(char *dst, size_t n) {
  const char *u = sessao_usuario();
  snprintf(dst, n, "loc1 %s %d", u ? u : "", perfis_ativo());
}

static void locSalvarDisco(void) {
  char caminho[600], tmp[620], ident[128];
  __typeof__(locCache[0]) *copia;
  FILE *f;
  int i, n = 0;
  if (!locCaminho(caminho, sizeof caminho)) return;
  snprintf(tmp, sizeof tmp, "%s.tmp", caminho);
  locIdentidade(ident, sizeof ident);
  LOC_FS_TRAVAR();
  f = fopen(tmp, "w");
  if (!f) { LOC_FS_LIBERAR(); return; }
  fprintf(f, "%s\n", ident);
  // Casa (2026-12-15): copy under the lock, write outside it. The draw thread reads this cache (desc_loc_arte) and
  // must not wait for a slow flash write of up to 256 entries.
  copia = malloc(sizeof locCache);
  if (!copia) { fclose(f); remove(tmp); LOC_FS_LIBERAR(); return; }
  pthread_mutex_lock(&locTrava);
  memcpy(copia, locCache, sizeof locCache);
  pthread_mutex_unlock(&locTrava);
  for (i = 0; i < LOC_N; i++) {
    if (!copia[i].chave[0] || !copia[i].ok) continue;
    locEscapar(f, copia[i].chave);   fputc('\t', f);
    locEscapar(f, copia[i].titulo);  fputc('\t', f);
    locEscapar(f, copia[i].sinopse); fputc('\t', f);
    locEscapar(f, copia[i].logo);    fputc('\t', f);
    locEscapar(f, copia[i].fundo);   fputc('\t', f);
    locEscapar(f, copia[i].poster);  fputc('\t', f);
    fputs(copia[i].semLogo ? "1" : "", f); fputc('\n', f);
    n++;
  }
  free(copia);
  if (fclose(f) != 0 || rename(tmp, caminho) != 0) remove(tmp);
  LOC_FS_LIBERAR();
  LOC_MARCAR_SUJO();
  printf("[desc] texto localizado gravado: %d titulo(s)\n", n);
  fflush(stdout);
}

// Once per process, on first use. It does not overwrite an entry the network has already given.
static void locLerDisco(void) {
  char caminho[600], ident[128], linha[3000];
  FILE *f;
  int n = 0;
  if (__atomic_exchange_n(&locDiscoLido, 1, __ATOMIC_ACQ_REL)) return;
  if (!locCaminho(caminho, sizeof caminho)) return;
  LOC_FS_TRAVAR();
  f = fopen(caminho, "r");
  if (!f) { LOC_FS_LIBERAR(); return; }
  locIdentidade(ident, sizeof ident);
  if (!fgets(linha, sizeof linha, f) || strncmp(linha, ident, strlen(ident)) ||
      (linha[strlen(ident)] != '\n' && linha[strlen(ident)] != 0)) {
    fclose(f);
    remove(caminho);
    LOC_FS_LIBERAR();
    printf("[desc] texto localizado do disco descartado (outra conta/perfil)\n");
    fflush(stdout);
    return;
  }
  pthread_mutex_lock(&locTrava);
  while (fgets(linha, sizeof linha, f) && n < LOC_N) {
    char chave[64], *p = linha;
    int i, vaga = -1;
    p = locCampo(p, chave, sizeof chave);
    if (!chave[0]) continue;
    for (i = 0; i < LOC_N; i++)
      if (!strcmp(locCache[i].chave, chave)) { vaga = -2; break; }
    if (vaga == -2) continue;
    vaga = locProx; locProx = (locProx + 1) % LOC_N;
    snprintf(locCache[vaga].chave, sizeof locCache[vaga].chave, "%s", chave);
    p = locCampo(p, locCache[vaga].titulo, sizeof locCache[vaga].titulo);
    p = locCampo(p, locCache[vaga].sinopse, sizeof locCache[vaga].sinopse);
    descSinopseLingua(locCache[vaga].sinopse);
    p = locCampo(p, locCache[vaga].logo, sizeof locCache[vaga].logo);
    p = locCampo(p, locCache[vaga].fundo, sizeof locCache[vaga].fundo);
    // Casa (2026-12-15): poster and no-language-logo flag, absent in files written before.
    { char flag[4] = "";
      p = locCampo(p, locCache[vaga].poster, sizeof locCache[vaga].poster);
      locCampo(p, flag, sizeof flag);
      locCache[vaga].semLogo = flag[0] == '1'; }
    locCache[vaga].ok = 1;
    locCache[vaga].doDisco = 1;
    locCache[vaga].quando = (long)time(NULL);
    n++;
  }
  pthread_mutex_unlock(&locTrava);
  fclose(f);
  LOC_FS_LIBERAR();
  printf("[desc] texto localizado do disco: %d titulo(s)\n", n);
  fflush(stdout);
}

void desc_loc_apagar(void) {
  char caminho[600];
  pthread_mutex_lock(&locTrava);
  memset(locCache, 0, sizeof locCache);
  locProx = 0;
  pthread_mutex_unlock(&locTrava);
  if (!locCaminho(caminho, sizeof caminho)) return;
  LOC_FS_TRAVAR();
  if (remove(caminho) == 0) LOC_MARCAR_SUJO();
  LOC_FS_LIBERAR();
}

// Title id ("tt123" from "tt123:1:2") and meta type ("movie"/"series") of an item. 0 when there is nothing to ask (channel, an id that is
// not from IMDb).
static int locChaveDoItem(const CatItem *c, char *id, size_t nid, const char **tipo) {
  const char *dp;
  if (!c || strncmp(c->imdb, "tt", 2) || ehCanal(c->tipo)) return 0;
  snprintf(id, nid, "%s", c->imdb);
  dp = strchr(id, ':');
  if (dp) *(char *)dp = 0;
  *tipo = (!strcmp(c->tipo, "movie")) ? "movie" : "series";
  return 1;
}

// Resolves (with network) the localized title and synopsis. In a language other than English, TMDB goes first and the addon when it has
// nothing (#209). In English, the order follows the preference:
// with "Prefere a ficha do addon de metadados" the addon comes first; without it, TMDB in the configured language, and the addon only when
// TMDB has nothing (or is turned off). In English and without the preference there is nothing to localize.
//
// THE ART (#213) is another rule: the metadata addon FIRST (logo and background of its root), TMDB's logo in the language only as a fallback.
// The text keeps the order of #209 because there the English addon (Ultra MAX, Bingecat) is measured; an English addon logo makes nothing
// worse, since the one on Continue Watching is already the English metahub one.
static int localizarTexto(const char *tipo, const char *id, char *tit, size_t nt,
                          char *sin, size_t ns, char *logo, size_t nl,
                          char *fundo, size_t nf) {
  char chave[64], logoTmdb[512] = "", poster[160] = "";
  int ok = 0, externo = ajustes_meta_externo(), naoIng = idiomaNaoIngles(), lido, semLogo = 0;
  logo[0] = fundo[0] = 0;
  if (!externo && !naoIng) return 0;
  locLerDisco();
  locChave(chave, sizeof chave, tipo, id);
  if (locLerEx(chave, tit, nt, sin, ns, logo, nl, fundo, nf, &lido, 0)) return lido;
  tit[0] = sin[0] = 0;
  // With the preference the addon comes first ONLY in English (#209): in a language other than English, TMDB translates first, as on the
  // title's sheet.
  if (externo && !naoIng) {
    ok = textoDoAddon(tipo, id, tit, nt, sin, ns, NULL);
  } else {
    ok = textoDoTmdb(tipo, id, tit, nt, sin, ns,
                     naoIng ? logoTmdb : NULL, sizeof logoTmdb,
                     naoIng ? poster : NULL, sizeof poster, &semLogo);
    if (!tit[0] && !sin[0]) ok = textoDoAddon(tipo, id, tit, nt, sin, ns, NULL);
  }
  if (arteDoAddon(tipo, id, logo, nl, fundo, nf)) ok = 1;
  if (!logo[0] && logoTmdb[0]) { snprintf(logo, nl, "%s", logoTmdb); ok = 1; }
  DESC_PUBLICAR(locGuardar(chave, tit, sin, logo, fundo, poster, semLogo, ok));
  return ok;
}

// Applies to the item what the cache already knows (no network). An empty field does not erase. The art only replaces the item's own: logo
// and background go to `logo`/`backdrop` (the landscape card and the highlight read from there); the addon background also stays as
// backdropCatalogo, which is the "catalog art" for the chosen source.
// What the cache knows of the item (no network); 0 = nothing.
static int locValoresDoItem(const CatItem *c, char *tit, size_t nt, char *sin, size_t ns,
                            char *logo, size_t nl, char *fundo, size_t nf) {
  char id[24], chave[64];
  const char *tipo;
  int ok = 0;
  if (!locChaveDoItem(c, id, sizeof id, &tipo)) return 0;
  locLerDisco();
  locChave(chave, sizeof chave, tipo, id);
  return locLerEx(chave, tit, nt, sin, ns, logo, nl, fundo, nf, &ok, 1) && ok;
}
static int aplicarLocItem(CatItem *c) {
  char tit[160], sin[900], logo[512], fundo[512];
  int ok = 0;
  if (!locValoresDoItem(c, tit, sizeof tit, sin, sizeof sin, logo, sizeof logo,
                        fundo, sizeof fundo)) return 0;
  if (tit[0] && strcmp(tit, c->titulo)) { snprintf(c->titulo, sizeof c->titulo, "%s", tit); ok = 2; }
  if (sin[0] && strcmp(sin, c->sinopse)) { snprintf(c->sinopse, sizeof c->sinopse, "%s", sin); ok = 2; }
  if (logo[0] && strcmp(logo, c->logo)) { snprintf(c->logo, sizeof c->logo, "%s", logo); ok = 2; }
  if (fundo[0] && strcmp(fundo, c->backdrop)) {
    snprintf(c->backdrop, sizeof c->backdrop, "%s", fundo);
    snprintf(c->backdropCatalogo, sizeof c->backdropCatalogo, "%s", fundo);
    ok = 2;
  }
  return ok == 2;
}
static int aplicarLocCache(CatItem *v, int n) {
  int i, mudou = 0;
  if (!ajustes_meta_externo() && !idiomaNaoIngles()) return 0;
  for (i = 0; i < n; i++) mudou += aplicarLocItem(&v[i]);
  return mudou;
}

// THE CATALOG READ FROM THE CACHE AT STARTUP (#213) goes through the same localized text from disk before the first frame: the Continue Watching
// saved there may have come out before the translation arrived. No network; only the main thread, at opening (home_iniciar), before discovery
// starts publishing.
int desc_localizar_catalogo_cache(void) {
  int i, n = cat_n(), mudou = 0, loc = ajustes_meta_externo() || idiomaNaoIngles();
  CatItem *e;
  e = malloc(sizeof *e);
  if (!e) return 0;
  for (i = 0; i < n; i++) {
    const CatItem *o = cat_item(i);
    if (!o) continue;
    *e = *o;
    // Casa (2026-12-14): the saved catalog may still hold plots in the original language.
    int limpo = descSinopseLingua(e->sinopse);
    if ((loc && aplicarLocItem(e)) || limpo) { descCatAtualizar(cat_atualizar_item, i, e); mudou++; }
  }
  free(e);
  if (mudou) {
    printf("[desc] cache do catalogo: %d titulo(s) no idioma ja no primeiro quadro\n", mudou);
    fflush(stdout);
  }
  return mudou;
}

// One thread at a time; a request that arrives while the thread is in the air swaps the pending list and gets one more cycle (only the last
// state matters, as in the Continue Watching rebuild).
#define LOC_LOTE 32
static int locIdx[LOC_LOTE], locNIdx;
// Casa (2026-12-18): 1 = queued by the hero (localizarJuntar): only title and plot change, the art only fills an empty field.
static unsigned char locSoTexto[LOC_LOTE];
// Casa (2026-12-15): titles asked by id from the drawing (desc_loc_arte), outside the index list.
#define LOC_PED_N 48
static struct { char id[24]; char tipo[8]; } locPed[LOC_PED_N];
static int locPedN;
static NvPerfilSessao locSessao;
static volatile int locVivo, locDeNovo;
static pthread_mutex_t locFilaTrava = PTHREAD_MUTEX_INITIALIZER;

static void *fioLocalizar(void *u) {
  int novos = 0;
  (void)u;
  for (;;) {
    int lista[LOC_LOTE], n, k;
    unsigned char soTexto[LOC_LOTE];
    pthread_mutex_lock(&locFilaTrava);
    n = locNIdx;
    NvPerfilSessao sessao = locSessao;
    memcpy(lista, locIdx, sizeof(int) * (size_t)n);
    memcpy(soTexto, locSoTexto, (size_t)n);
    locDeNovo = 0;
    pthread_mutex_unlock(&locFilaTrava);
    if (!descSessaoVincular(sessao)) {
      n = 0;
      pthread_mutex_lock(&locFilaTrava); locPedN = 0; pthread_mutex_unlock(&locFilaTrava);
    }
    // Casa (2026-12-15): the titles the drawing asked for by id. Each one leaves the list only after its answer is in the
    // cache, so the drawing does not queue it again meanwhile.
    for (;;) {
      char pid[24], ptipo[8], tit[160], sin[900], logo[512], fundo[512];
      int j;
      pthread_mutex_lock(&locFilaTrava);
      if (!locPedN) { pthread_mutex_unlock(&locFilaTrava); break; }
      snprintf(pid, sizeof pid, "%s", locPed[0].id);
      snprintf(ptipo, sizeof ptipo, "%s", locPed[0].tipo);
      pthread_mutex_unlock(&locFilaTrava);
      if (localizarTexto(ptipo, pid, tit, sizeof tit, sin, sizeof sin,
                         logo, sizeof logo, fundo, sizeof fundo)) novos++;
      pthread_mutex_lock(&locFilaTrava);
      for (j = 0; j < locPedN; j++)
        if (!strcmp(locPed[j].id, pid) && !strcmp(locPed[j].tipo, ptipo)) {
          memmove(&locPed[j], &locPed[j + 1], sizeof locPed[0] * (size_t)(locPedN - j - 1));
          locPedN--;
          break;
        }
      pthread_mutex_unlock(&locFilaTrava);
    }
    for (k = 0; k < n; k++) {
      // Copy under the catalog's lock: this thread does not become a frame, so a cat_item() pointer here could point to a block already freed
      // (revision 2.0.3, like fioSinopseHero; tests/localizar_corrida.sh).
      CatItem *e = malloc(sizeof *e);
      char id[24], imdb[64], tit[160], sin[900], logo[512], fundo[512];
      const char *tipo;
      if (!e) continue;
      if (!cat_copiar_item(lista[k], e) || !locChaveDoItem(e, id, sizeof id, &tipo)) {
        free(e); continue; }
      snprintf(imdb, sizeof imdb, "%s", e->imdb);
      if (!localizarTexto(tipo, id, tit, sizeof tit, sin, sizeof sin,
                          logo, sizeof logo, fundo, sizeof fundo)) { free(e); continue; }
      novos++;
      // The item may have moved or changed its text while the network was responding: only title, synopsis, logo and background go in, and only if
      // the index still points to this title. Nothing else of the item is rewritten.
      if (locValoresDoItem(e, tit, sizeof tit, sin, sizeof sin, logo, sizeof logo,
                           fundo, sizeof fundo)) {
        // Casa (2026-12-18): a hero title already on screen keeps its logo and background (review: the localized art
        // would swap them a moment after they appeared); the localized art only fills a field that is still empty.
        // After locValoresDoItem, which rewrites logo and fundo from the cache.
        if (soTexto[k]) { if (e->logo[0]) logo[0] = 0;
                          if (e->backdrop[0]) fundo[0] = 0; }
        descCatLocalizado(lista[k], imdb, tit, sin, logo, fundo);
      }
      free(e);
    }
    pthread_mutex_lock(&locFilaTrava);
    if (locDeNovo) { pthread_mutex_unlock(&locFilaTrava); continue; }
    pthread_mutex_unlock(&locFilaTrava);
    // One write per batch, OUTSIDE the queue's lock and before releasing locVivo (whoever waits for the thread, the test, sees the file ready).
    if (novos && descSessaoAtual()) locSalvarDisco();
    pthread_mutex_lock(&locFilaTrava);
    if (locDeNovo) { pthread_mutex_unlock(&locFilaTrava); novos = 0; continue; }
    locVivo = 0;
    pthread_mutex_unlock(&locFilaTrava);
    return NULL;
  }
}

void desc_localizar_indices(const int *idx, int n) {
  pthread_t t;
  if (!idx || n < 1) return;
  if (!ajustes_meta_externo() && !idiomaNaoIngles()) return;
  if (n > LOC_LOTE) n = LOC_LOTE;
  pthread_mutex_lock(&locFilaTrava);
  memcpy(locIdx, idx, sizeof(int) * (size_t)n);
  memset(locSoTexto, 0, sizeof locSoTexto);
  locNIdx = n;
  locSessao = nv_perfil_sessao_ler();
  if (locVivo) { locDeNovo = 1; pthread_mutex_unlock(&locFilaTrava); return; }
  locVivo = 1;
  pthread_mutex_unlock(&locFilaTrava);
  if (pthread_create(&t, NULL, fioLocalizar, NULL) != 0) locVivo = 0;
  else pthread_detach(t);
}

// Casa (2026-12-18): the hero's titles in the app language (Gomorra showed Cinemeta's English plot in the hero while
// TMDB has the Italian one). Until now only the Continue Watching row asked fioLocalizar for its texts; the hero
// candidates and the focused card only got a plot when theirs was EMPTY or in a third language, so an English one
// stayed. Unlike desc_localizar_indices this ADDS to the pending list instead of replacing it, so it never drops the
// Continue Watching cards the thread has not reached yet. Cheap to repeat: localizarTexto reads its cache first and
// cat_aplicar_localizado changes nothing when the text is already the same.
static void localizarJuntar(const int *idx, int n) {
  pthread_t t;
  int i, j;
  if (!idx || n < 1 || !idiomaNaoIngles()) return;
  pthread_mutex_lock(&locFilaTrava);
  if (!locVivo) locNIdx = 0;   // an idle thread already went through the old list
  for (i = 0; i < n; i++) {
    if (idx[i] < 0) continue;
    for (j = 0; j < locNIdx && locIdx[j] != idx[i]; j++) {}
    if (j < locNIdx) continue;
    // Full while the thread keeps running (the user keeps moving): the oldest HERO entry leaves (review: not the first
    // Continue Watching cards, the most visible ones); with none, the oldest entry.
    if (locNIdx == LOC_LOTE) {
      int v = 0;
      while (v < locNIdx && !locSoTexto[v]) v++;
      if (v == locNIdx) v = 0;
      memmove(locIdx + v, locIdx + v + 1, sizeof(int) * (size_t)(LOC_LOTE - 1 - v));
      memmove(locSoTexto + v, locSoTexto + v + 1, (size_t)(LOC_LOTE - 1 - v));
      locNIdx--;
    }
    locSoTexto[locNIdx] = 1;
    locIdx[locNIdx++] = idx[i];
  }
  if (!locNIdx) { pthread_mutex_unlock(&locFilaTrava); return; }
  locSessao = nv_perfil_sessao_ler();
  if (locVivo) { locDeNovo = 1; pthread_mutex_unlock(&locFilaTrava); return; }
  locVivo = 1;
  pthread_mutex_unlock(&locFilaTrava);
  if (pthread_create(&t, NULL, fioLocalizar, NULL) != 0) locVivo = 0;
  else pthread_detach(t);
}

// Casa (2026-12-15): what the localized cache knows of the item's art, for the drawing (no network, never waits on it).
// A title the cache does not know yet, or knows only from a file written before the poster field existed, goes to the
// thread's queue. The Top X rows send a wide cover with the rank printed on it, the portrait card swaps it for the title's
// own poster (artehero_poster_vertical), and metahub's is TMDB's default, which for "In nome di altri" is the Spanish
// one: the language one comes from here. 1 = known; `poster` and `titulo` may come back empty.
int desc_loc_arte(const CatItem *c, char *poster, size_t np, char *titulo, size_t nt,
                  int *semLogo) {
  char id[24], chave[64];
  const char *tipo;
  int i, achou = 0, pedir = 0, lido;
  if (poster && np) poster[0] = 0;
  if (titulo && nt) titulo[0] = 0;
  if (semLogo) *semLogo = 0;
  if (!idiomaNaoIngles()) return 0;
  if (!locChaveDoItem(c, id, sizeof id, &tipo)) return 0;
  // Casa (2026-12-15): this runs on the draw thread, so it never reads the file itself: until a network thread has
  // loaded it (locLerDisco in localizarTexto) the title just goes to the queue.
  lido = __atomic_load_n(&locDiscoLido, __ATOMIC_ACQUIRE);
  locChave(chave, sizeof chave, tipo, id);
  pthread_mutex_lock(&locTrava);
  for (i = 0; lido && i < LOC_N; i++) {
    if (!locCache[i].chave[0] || strcmp(locCache[i].chave, chave)) continue;
    if (!locCache[i].ok && time(NULL) - locCache[i].quando > 600) { pedir = 1; break; }
    achou = 1;
    if (locCache[i].ok) {
      if (poster && np) snprintf(poster, np, "%s", locCache[i].poster);
      if (titulo && nt) snprintf(titulo, nt, "%s", locCache[i].titulo);
      if (semLogo) *semLogo = locCache[i].semLogo;
    }
    if (locCache[i].doDisco && !locCache[i].poster[0]) pedir = 1;
    break;
  }
  pthread_mutex_unlock(&locTrava);
  if (!achou) pedir = 1;
  if (pedir) {
    pthread_t t;
    int j, novo = 1;
    pthread_mutex_lock(&locFilaTrava);
    for (j = 0; j < locPedN; j++)
      if (!strcmp(locPed[j].id, id) && !strcmp(locPed[j].tipo, tipo)) { novo = 0; break; }
    if (novo && locPedN < LOC_PED_N) {
      snprintf(locPed[locPedN].id, sizeof locPed[0].id, "%s", id);
      snprintf(locPed[locPedN].tipo, sizeof locPed[0].tipo, "%s", tipo);
      locPedN++;
      if (locVivo) locDeNovo = 1;
      else {
        locSessao = nv_perfil_sessao_ler();
        locVivo = 1;
        pthread_mutex_unlock(&locFilaTrava);
        if (pthread_create(&t, NULL, fioLocalizar, NULL) != 0) locVivo = 0;
        else pthread_detach(t);
        return achou;
      }
    }
    pthread_mutex_unlock(&locFilaTrava);
  }
  return achou;
}

// The "Continue Watching" row is already on screen: it asks for the localized text of the cards. This is what the highlight (hero) reads when
// the catalog's first item is Continue.
static void localizarContinuarPublicado(void) {
  int r, nf = cat_n_fileiras(), idx[LOC_LOTE], k, n = 0;
  if (!ajustes_meta_externo() && !idiomaNaoIngles()) return;
  for (r = 0; r < nf; r++) {
    const CatFileira *f = cat_fileira(r);
    if (!f || strcmp(f->chave, "continue_watching")) continue;
    for (k = 0; k < f->n && n < LOC_LOTE; k++) idx[n++] = f->ini + k;
    break;
  }
  desc_localizar_indices(idx, n);
}

// SYNOPSIS OF THE HIGHLIGHT CANDIDATES (08/10, LG C9 2.0.3). With "hero *" the highlight draws up to 10 titles from the WHOLE catalog, and about
// 28% of it are SHALLOW items (Trakt list: only the name and the synthetic metahub art, see completarRaso). They went into the highlight without a
// synopsis, because /meta was only requested when the detail page OPENED. Here the text comes from the SAME /meta as the detail page
// (metaprov_meta: Nuvio catalog, Cinemeta only as a fallback), on its own thread, ONE request at a time and with a pause between them: never a burst
// of 10.
//
// Synopsis, logo, year and rating only fill gaps: existing background/art stays.
// The body is shared with the detail page, in memory and on disk.
// The result goes to the CATALOG (cat_atualizar_item), so the detail page, which reads the same item, reuses it without asking again. A title that
// could not get a synopsis (network, sheet without description) does NOT leave the highlight: it appears without one, and the failure goes to the log,
// with the id, so that it is not silent.
static void completarRaso(CatItem *dst, const char *corpo, const char *tipo);
// Casa (2026-12-15): a wide picture of its own (not the poster stretched). The hero needs one, so a title without it
// is fetched too, not only one without plot or logo.
static int hsTemFundo(const CatItem *c) {
  return (c->backdrop[0] && strcmp(c->backdrop, c->poster)) || c->backdropCatalogo[0] ||
         c->backdropTmdb[0] || c->backdropTrakt[0];
}
#define HSIN_LOTE 20   // Casa (2026-12-15): was 10; the hero now gathers up to 20 candidates (HOME_HERO_CAP) and keeps those with art
#define HSIN_PAUSA_MS 150
#define HSIN_NEG_N 32
#define HSIN_NEG_S 600
static int hsIdx[HSIN_LOTE], hsNIdx;
static NvPerfilSessao hsSessao;
static volatile int hsVivo, hsDeNovo;
static pthread_mutex_t hsTrava = PTHREAD_MUTEX_INITIALIZER;
// Recent failures: the highlight's set is rebuilt on every catalog change, and without this memory a title with no description would
// become one request per rebuild.
static struct { char imdb[24]; long ate; } hsNeg[HSIN_NEG_N];

static int hsNegativo(const char *imdb) {
  int i, r = 0;
  pthread_mutex_lock(&hsTrava);
  for (i = 0; i < HSIN_NEG_N; i++)
    if (hsNeg[i].imdb[0] && !strcmp(hsNeg[i].imdb, imdb) && hsNeg[i].ate > (long)time(NULL)) { r = 1; break; }
  pthread_mutex_unlock(&hsTrava);
  return r;
}
static void hsNegGuardar(const char *imdb) {
  static int prox;
  int i, vaga = -1;
  pthread_mutex_lock(&hsTrava);
  for (i = 0; i < HSIN_NEG_N; i++) if (!strcmp(hsNeg[i].imdb, imdb)) { vaga = i; break; }
  if (vaga < 0) { vaga = prox; prox = (prox + 1) % HSIN_NEG_N; }
  snprintf(hsNeg[vaga].imdb, sizeof hsNeg[vaga].imdb, "%s", imdb);
  hsNeg[vaga].ate = (long)time(NULL) + HSIN_NEG_S;
  pthread_mutex_unlock(&hsTrava);
}

// The English plot starting from the IMDb id.
static int descSinopseInglesaImdb(const char *tipo, const char *id, char *sin, size_t ns) {
  const char *chave = desc_chave_tmdb();
  int serie = !strcmp(tipo, "series");
  char url[320], *c;
  long idT = 0;
  if (!chave || !chave[0] || !ajustes_tmdb_basico()) return 0;
  snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id", TMDB, id, chave);
  c = rede_baixar(url, 8);
  if (!c) return 0;
  { const char *p = js_array(c, NULL, serie ? "tv_results" : "movie_results");
    if (p) idT = (long)js_num(p, js_fim(p), "id", 0.0); }
  free(c);
  return descSinopseInglesa(idT, serie, sin, ns);
}

// Completes the text and logo of ONE shallow item. -1 = nothing to do (already has both, channel, id that is not from IMDb); 1 = filled
// in; 0 = tried and lacked text/logo.
// `get` is the network provider (NULL = the usual one); the test passes its own.
// Casa (2026-12-19): an item whose id only an add-on knows ("mediaset:SE...", an Italian show) came back
// from the account with a bare name and no art, and Nuvio/Cinemeta cannot answer for it. The add-ons whose idPrefixes
// claim the id are asked for /meta instead, so the card gets its poster, background, logo, text and genres.
static int completarPorAddon(CatItem *c) {
  char id[sizeof c->imdb], tit[160], sin[900];
  const char *tipo;
  int i, n = addons_n();
  if (!c || ehCanal(c->tipo) || !c->imdb[0] || !strncmp(c->imdb, "tt", 2) || !strchr(c->imdb, ':')) return -1;
  idbase_copiar(c->imdb, id, sizeof id);
  if (!id[0]) return -1;
  tipo = !strcmp(c->tipo, "movie") ? "movie" : "series";
  for (i = 0; i < n; i++) {
    char *corpo;
    CatItem *cheio;
    if (addons_aceita_id(i, tipo, id) != 1) continue;
    corpo = metaDoAddonT(i, tipo, id, 8);
    if (!corpo) continue;
    if (!metaTextos(corpo, tit, sizeof tit, sin, sizeof sin)) { free(corpo); continue; }
    if (!c->sinopse[0] && sin[0]) snprintf(c->sinopse, sizeof c->sinopse, "%s", sin);
    completarRaso(c, corpo, tipo);
    cheio = malloc(sizeof *cheio);
    if (cheio) {
      const char *m = strstr(corpo, "\"meta\"");
      memset(cheio, 0, sizeof *cheio);
      if (m && deMeta(m, NULL, tipo, cheio)) {
        if (!c->poster[0] && cheio->poster[0]) snprintf(c->poster, sizeof c->poster, "%s", cheio->poster);
        if (!strstr(c->genero, "\xc2\xb7") && strstr(cheio->genero, "\xc2\xb7"))
          snprintf(c->genero, sizeof c->genero, "%s", cheio->genero);
      }
      free(cheio);
    }
    free(corpo);
    // The account sent the type label as the name ("Serie TV" for an Italian show): the add-on's name replaces it.
    if (tit[0] && (!c->titulo[0] || !strcmp(c->titulo, i18n(rotuloTipoSing(c->tipo)))))
      snprintf(c->titulo, sizeof c->titulo, "%s", tit);
    printf("[hero] arte do addon %s para %s\n", addons_nome(i), id);
    fflush(stdout);
    return 1;
  }
  printf("[hero] nenhum addon com meta para %s\n", id);
  fflush(stdout);
  return 0;
}

int desc_sinopse_completar_item(CatItem *c, MetaprovGet get, void *ctx) {
  char id[24], tit[160], sin[900];
  const char *tipo;
  char *corpo;
  int prov = -1;
  if (!c || (c->sinopse[0] && c->logo[0] && hsTemFundo(c))) return -1;   // Casa (2026-12-15): + backdrop
  if (!locChaveDoItem(c, id, sizeof id, &tipo)) return get ? -1 : completarPorAddon(c);   // Casa (2026-12-19)
  int tinhaSinopse = c->sinopse[0] != 0;
  char chave[96];
  // Casa (2026-12-14): the language of the app first (the text cache, then TMDB, then the add-ons), then the catalog sheet,
  // which falls back to English, then TMDB in English. The test that passes its own network skips the two TMDB steps.
  if (!get && !c->sinopse[0] && idiomaNaoIngles()) {
    char logo[512], fundo[512];
    if (localizarTexto(tipo, id, tit, sizeof tit, sin, sizeof sin, logo, sizeof logo, fundo, sizeof fundo) && sin[0])
      snprintf(c->sinopse, sizeof c->sinopse, "%s", sin);
  }
  desc_meta_chave(chave, sizeof chave, tipo, id);
  corpo = metaCacheObter(chave);
  if (!corpo) {
    corpo = get ? metaprov_meta_com(tipo, id, 10, get, ctx, &prov)
                : metaprov_meta(tipo, id, 10, &prov);
    if (corpo) metaCacheGuardar(chave, corpo);
  }
  tit[0] = sin[0] = 0;
  int temFicha = corpo && metaTextos(corpo, tit, sizeof tit, sin, sizeof sin);
  if (!get && !sin[0] && !c->sinopse[0]) descSinopseInglesaImdb(tipo, id, sin, sizeof sin);
  if (!temFicha && !sin[0] && !c->sinopse[0]) {
    const char *porque = corpo ? "a ficha nao tem descricao" : "sem resposta da rede";
    free(corpo);
    printf("[hero] sinopse NAO preenchida %s (%s)\n", id, porque);
    fflush(stdout);
    return 0;
  }
  if (!c->sinopse[0] && sin[0]) snprintf(c->sinopse, sizeof c->sinopse, "%s", sin);
  if (temFicha) completarRaso(c, corpo, tipo);
  free(corpo);
  if (!c->logo[0] && !hsTemFundo(c) && (tinhaSinopse || !c->sinopse[0])) return 0;   // Casa (2026-12-15): a backdrop alone is worth publishing
  if (!c->titulo[0] && tit[0]) snprintf(c->titulo, sizeof c->titulo, "%s", tit);
  printf("[hero] sinopse preenchida %s (%d caracteres, %s)\n", id, (int)strlen(c->sinopse),
         prov == METAPROV_CINEMETA ? "Cinemeta" : "catalogo do Nuvio/cache");
  fflush(stdout);
  return 1;
}

static void *fioSinopseHero(void *u) {
  (void)u;
  for (;;) {
    int lista[HSIN_LOTE], n, k;
    pthread_mutex_lock(&hsTrava);
    n = hsNIdx;
    NvPerfilSessao sessao = hsSessao;
    memcpy(lista, hsIdx, sizeof(int) * (size_t)n);
    hsDeNovo = 0;
    pthread_mutex_unlock(&hsTrava);
    if (!descSessaoVincular(sessao)) n = 0;
    for (k = 0; k < n; k++) {
      // Copy under the catalog's lock: this thread does not become a frame, so a cat_item() pointer here could point to a block already freed
      // (revision 2.0.3, finding 2; tests/herosinopse_corrida.sh).
      CatItem *e = malloc(sizeof *e);
      char imdb[64];
      int r;
      if (!e) continue;
      // Casa (2026-12-15): a catalog plot in a language nobody asked for counts as missing (owner: Korean and
      // Japanese plots in the hero); it is swapped below only while the item still holds it.
      char alheia[sizeof e->sinopse];
      alheia[0] = 0;
      if (!cat_copiar_item(lista[k], e)) { free(e); continue; }
      if (e->sinopse[0] && lt_estrangeiro(e->sinopse, desc_tmdb_idioma())) {
        snprintf(alheia, sizeof alheia, "%s", e->sinopse);
        e->sinopse[0] = 0;
      }
      if (e->sinopse[0] && e->logo[0] && hsTemFundo(e)) { free(e); continue; }   // Casa (2026-12-15): + backdrop
      snprintf(imdb, sizeof imdb, "%s", e->imdb);
      if (hsNegativo(imdb)) { free(e); continue; }
      r = desc_sinopse_completar_item(e, NULL, NULL);
      if (r == 0 || !e->sinopse[0] || !e->logo[0] || !hsTemFundo(e)) DESC_PUBLICAR(hsNegGuardar(imdb));   // Casa (2026-12-15): + backdrop
      // Publica somente lacunas, revalidando identidade; preserva outros escritores.
      if (r == 1) {
        if (alheia[0] && e->sinopse[0]) DESC_PUBLICAR(cat_trocar_sinopse(lista[k], imdb, alheia, e->sinopse));
        else descCatSinopse(lista[k], imdb, e->sinopse, e->titulo);
        descCatBasico(lista[k], e);
      }
      free(e);
      SDL_Delay(HSIN_PAUSA_MS);   // one request at a time, with room between them
      pthread_mutex_lock(&hsTrava);
      int mudouFoco = hsDeNovo;
      pthread_mutex_unlock(&hsTrava);
      if (mudouFoco) break;       // foco novo nao espera todo o lote antigo
    }
    pthread_mutex_lock(&hsTrava);
    if (hsDeNovo) { pthread_mutex_unlock(&hsTrava); continue; }
    hsVivo = 0;
    pthread_mutex_unlock(&hsTrava);
    return NULL;
  }
}

// Requests the synopsis for the indices `idx` (the highlight's set). Cheap and repeatable: whoever already has a synopsis, or failed
// a moment ago, is skipped on the thread.
void desc_sinopse_hero(const int *idx, int n) {
  pthread_t t;
  int i, falta = 0;
  if (!idx || n < 1) return;
  if (n > HSIN_LOTE) n = HSIN_LOTE;
  localizarJuntar(idx, n);   // Casa (2026-12-18): an English plot is replaced by the app language one (Gomorra)
  for (i = 0; i < n; i++) {
    const CatItem *o = idx[i] >= 0 && idx[i] < cat_n() ? cat_item(idx[i]) : NULL;
    // Review fix: titles already in the negative cache do not count, so a title without a backdrop does not start a
    // useless thread at every focus change.
    if (o && !hsNegativo(o->imdb) && (!o->sinopse[0] || !o->logo[0] || !hsTemFundo(o) ||
              lt_estrangeiro(o->sinopse, desc_tmdb_idioma()))) { falta = 1; break; }   // Casa (2026-12-15)
  }
  if (!falta) return;
  pthread_mutex_lock(&hsTrava);
  memcpy(hsIdx, idx, sizeof(int) * (size_t)n);
  hsNIdx = n;
  hsSessao = nv_perfil_sessao_ler();
  if (hsVivo) { hsDeNovo = 1; pthread_mutex_unlock(&hsTrava); return; }
  hsVivo = 1;
  pthread_mutex_unlock(&hsTrava);
  if (pthread_create(&t, NULL, fioSinopseHero, NULL) != 0) hsVivo = 0;
  else pthread_detach(t);
}

// Casa (2026-12-15): THE PLOT OF ONE EPISODE, for the hero over "Continue watching". The row only knows the
// name of the episode. TMDB in the metadata language, then in English; kept on disk so that the next opening
// has it at the first frame. 1 = `dst` filled; 0 = not known (yet): the call itself puts it in the queue.
// Called from the drawing, so it never touches the network and the lock is held only for a copy.
#define EPS_MAX 96
#define EPS_ARQ "ep-sinopse.txt"
enum { EPS_VAZIO, EPS_PEDIDO, EPS_TEM, EPS_NAO };
static struct { char chave[56]; char sin[900]; int estado; long quando; unsigned uso; } epsT[EPS_MAX];
static unsigned epsUso;
static int epsVivo, epsLido;
static pthread_mutex_t epsTrava = PTHREAD_MUTEX_INITIALIZER;

static void epsLer(void) {   // under epsTrava
  char *t, *p;
  int n = 0;
  if (epsLido) return;
  epsLido = 1;
  t = dados_ler(EPS_ARQ);
  for (p = t; p && *p && n < EPS_MAX; ) {
    char *fim = strchr(p, '\n'), *tab;
    if (fim) *fim = 0;
    tab = strchr(p, '\t');
    if (tab && tab > p && tab[1]) {
      *tab = 0;
      snprintf(epsT[n].chave, sizeof epsT[n].chave, "%s", p);
      snprintf(epsT[n].sin, sizeof epsT[n].sin, "%s", tab + 1);
      epsT[n++].estado = EPS_TEM;
    }
    p = fim ? fim + 1 : NULL;
  }
  free(t);
}
static void epsGravar(void) {
  size_t cap = EPS_MAX * (sizeof epsT[0].chave + sizeof epsT[0].sin + 2) + 1, w = 0;
  char *t = malloc(cap);
  int i;
  if (!t) return;
  t[0] = 0;
  pthread_mutex_lock(&epsTrava);
  for (i = 0; i < EPS_MAX; i++)
    if (epsT[i].estado == EPS_TEM)
      w += (size_t)snprintf(t + w, cap - w, "%s\t%s\n", epsT[i].chave, epsT[i].sin);
  pthread_mutex_unlock(&epsTrava);
  dados_gravar_leve(EPS_ARQ, t);
  free(t);
}
// Only the worker calls it, and there is one worker at a time.
static int epsBaixar(const char *id, int temp, int ep, const char *lingua, char *sin, size_t ns) {
  static struct { char id[24]; long tv; } serie[32];
  static int giro;
  const char *k = desc_chave_tmdb();
  char url[360], *c;
  long tv = 0;
  int i;
  sin[0] = 0;
  if (!k || !k[0] || !ajustes_tmdb_basico()) return 0;
  for (i = 0; i < 32 && !tv; i++) if (!strcmp(serie[i].id, id)) tv = serie[i].tv;
  if (!tv) {
    snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id", TMDB, id, k);
    c = rede_baixar(url, 8);
    if (!c) return 0;
    { const char *p = js_array(c, NULL, "tv_results");
      if (p) tv = (long)js_num(p, js_fim(p), "id", 0.0); }
    free(c);
    if (tv <= 0) return 0;
    snprintf(serie[giro].id, sizeof serie[giro].id, "%s", id);
    serie[giro].tv = tv;
    giro = (giro + 1) % 32;
  }
  for (i = 0; i < 2 && !sin[0]; i++) {
    if (i && !strncmp(lingua, "en", 2)) break;
    snprintf(url, sizeof url, "%s/tv/%ld/season/%d/episode/%d?api_key=%s&language=%s",
             TMDB, tv, temp, ep, k, i ? "en-US" : lingua);
    c = rede_baixar(url, 8);
    if (!c) continue;
    js_texto_raiz(c, "overview", sin, ns);
    free(c);
  }
  for (char *p = sin; *p; p++) if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
  return sin[0] != 0;
}
static void *fioSinopseEp(void *u) {
  int novos = 0;
  (void)u;
  for (;;) {
    char chave[56], id[24], lingua[16], sin[900];
    int i, q = -1, temp = 0, ep = 0, ok;
    pthread_mutex_lock(&epsTrava);
    for (i = 0; i < EPS_MAX; i++)   // the last one looked at first: it is the one on screen
      if (epsT[i].estado == EPS_PEDIDO && (q < 0 || epsT[i].uso > epsT[q].uso)) q = i;
    if (q < 0 && !novos) { epsVivo = 0; pthread_mutex_unlock(&epsTrava); return NULL; }
    if (q >= 0) snprintf(chave, sizeof chave, "%s", epsT[q].chave);
    pthread_mutex_unlock(&epsTrava);
    if (q < 0) { epsGravar(); novos = 0; continue; }
    ok = sscanf(chave, "%23[^:]:%d:%d|%15s", id, &temp, &ep, lingua) == 4 &&
         epsBaixar(id, temp, ep, lingua, sin, sizeof sin);
    pthread_mutex_lock(&epsTrava);
    if (!strcmp(epsT[q].chave, chave)) {
      snprintf(epsT[q].sin, sizeof epsT[q].sin, "%s", ok ? sin : "");
      epsT[q].estado = ok ? EPS_TEM : EPS_NAO;
      epsT[q].quando = (long)time(NULL);
      novos += ok;
    }
    pthread_mutex_unlock(&epsTrava);
  }
}
int desc_sinopse_episodio(const char *imdb, int temporada, int episodio, char *dst, size_t n) {
  char chave[56];
  size_t ni;
  int i, vaga = 0, tem = 0, abrir = 0;
  if (!imdb || strncmp(imdb, "tt", 2) || temporada <= 0 || episodio <= 0 || !dst || !n) return 0;
  ni = strcspn(imdb, ":");
  if (ni > 20) return 0;
  snprintf(chave, sizeof chave, "%.*s:%d:%d|%.15s", (int)ni, imdb, temporada, episodio, desc_tmdb_idioma());
  pthread_mutex_lock(&epsTrava);
  epsLer();
  for (i = 0; i < EPS_MAX && strcmp(epsT[i].chave, chave); i++)
    if (epsT[i].uso < epsT[vaga].uso) vaga = i;
  if (i < EPS_MAX) {
    vaga = i;
    tem = epsT[i].estado == EPS_TEM;
    if (tem) snprintf(dst, n, "%s", epsT[i].sin);
    // Nothing found (or no network): asked again after ten minutes.
    else if (epsT[i].estado == EPS_NAO && (long)time(NULL) - epsT[i].quando > 600) { epsT[i].estado = EPS_PEDIDO; abrir = 1; }
  } else {
    snprintf(epsT[vaga].chave, sizeof epsT[vaga].chave, "%s", chave);
    epsT[vaga].sin[0] = 0;
    epsT[vaga].estado = EPS_PEDIDO;
    abrir = 1;
  }
  epsT[vaga].uso = ++epsUso;
  if (abrir && !epsVivo) {
    pthread_t t;
    epsVivo = 1;
    if (pthread_create(&t, NULL, fioSinopseEp, NULL) != 0) epsVivo = 0;
    else pthread_detach(t);
  }
  pthread_mutex_unlock(&epsTrava);
  return tem;
}

// Publishes the critical part before any optional enrichment. That way the episodes row appears after the first response, without waiting for
// the two trips to TMDB used for the cast's photo and character.
// EPISODE RATINGS coming from TMDB (issue #87). Cinemeta has no per-episode vote; TMDB has one, in the response of /tv/<id>/season/<n>:
// episodes[] with episode_number and vote_average (0..10). PURE function, also called by the test (tests/cateps.c): it matches by number and
// only writes to the episodes of the season requested; a missing or zero vote leaves rating=0, which on screen simply does not draw a badge.
// Returns how many episodes gained a rating or a synopsis (#150).
// TMDB CAST MATCHED BY NAME (#153). Here it was by POSITION: the photo, role and id of the Nth TMDB entry went to the Nth name of Cinemeta,
// on the assumption that both sources sort the cast the same way. They do not: in the photo of #153 the row showed Jacob Tremblay with the face
// and role of Shailene Woodley, and her with his: wrong data that looked right.
//
// The comparison uses only letters and digits, in lowercase and without Latin accents (normElenco): "Zoë", "Zoe" and "ZOE" match; "J. K. Simmons"
// and "JK Simmons" too. Other UTF-8 characters stay: "李明 Lee" is not "王强 Lee".
// A name that matches nobody gets NO photo and no role: better than someone else's. The TMDB entries that did not match go at the end, in TMDB
// order, up to the ceiling (#94: Cinemeta stops at 3-5 names), without repeating anyone already in the list. Pure; returns how many names gained a
// photo or a role by matching.
static char normDobra(unsigned char segundo) {
  unsigned cp = (unsigned)segundo + 0x40u;
  if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) cp += 0x20;
  if (cp >= 0xE0 && cp <= 0xE6) return 'a';
  if (cp == 0xE7)               return 'c';
  if (cp >= 0xE8 && cp <= 0xEB) return 'e';
  if (cp >= 0xEC && cp <= 0xEF) return 'i';
  if (cp == 0xF1)               return 'n';
  if ((cp >= 0xF2 && cp <= 0xF6) || cp == 0xF8) return 'o';
  if (cp >= 0xF9 && cp <= 0xFC) return 'u';
  if (cp == 0xFD || cp == 0xFF) return 'y';
  return 0;
}
static void normElenco(const char *s, char *dst, size_t tam) {
  const unsigned char *p = (const unsigned char *)(s ? s : "");
  size_t k = 0;
  while (*p && k + 1 < tam) {
    unsigned char c = *p++;
    char o = 0;
    if (c >= 'A' && c <= 'Z') o = (char)(c + 32);
    else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) o = (char)c;
    else if (c == 0xC3 && *p && (o = normDobra(*p))) p++;
    else if ((c == 0xCC && *p >= 0x80 && *p <= 0xBF) ||
             (c == 0xCD && *p >= 0x80 && *p <= 0xAF)) { p++; continue; }
    else if (c >= 0x80) { dst[k++] = (char)c; continue; }
    if (o) dst[k++] = o;
  }
  dst[k] = 0;
}

// Reads only direct members: the "cast" of videos/app_extras is not the root's cast. Returns a borrowed pointer, without copying or limiting the
// size of the sheet.
static const char *elencoCampo(const char *obj, const char *chave) {
  const char *p, *f;
  size_t n = strlen(chave);
  if (!obj || *obj != '{') return NULL;
  f = js_fim(obj);
  for (p = obj + 1; p < f && *p;) {
    const char *q, *v;
    while (p < f && (*p == ',' || (unsigned char)*p <= ' ')) p++;
    if (p >= f || *p != '"') break;
    q = p + 1;
    while (q < f && *q && *q != '"') { if (*q == '\\' && q + 1 < f) q++; q++; }
    if (q >= f || !*q) break;
    v = q + 1;
    while (v < f && (unsigned char)*v <= ' ') v++;
    if (v >= f || *v++ != ':') break;
    while (v < f && (unsigned char)*v <= ' ') v++;
    if ((size_t)(q - p - 1) == n && !memcmp(p + 1, chave, n)) return v;
    if (v >= f) break;
    if (*v == '{' || *v == '[') p = js_fim(v);
    else if (*v == '"') {
      p = v + 1;
      while (p < f && *p && *p != '"') { if (*p == '\\' && p + 1 < f) p++; p++; }
      if (p < f && *p) p++;
    } else { p = v; while (p < f && *p && *p != ',' && *p != '}') p++; }
    if (p <= v) break;
  }
  return NULL;
}

static int elencoMesmoNome(const char *a, const char *b) {
  char na[64], nb[64];
  if (!a[0] || !b[0]) return 0;
  if (!strcmp(a, b)) return 1;  // non-Latin names also have an identity
  normElenco(a, na, sizeof na);
  normElenco(b, nb, sizeof nb);
  return na[0] && !strcmp(na, nb);
}

typedef struct { char nome[64], papel[64], foto[512]; } ElencoMeta;

static int elencoIndice(const CatItem *d, const char *nome) {
  int i;
  for (i = 0; i < d->nElenco; i++)
    if (elencoMesmoNome(d->elenco[i].nome, nome)) return i;
  return -1;
}
static int elencoLerPessoa(const char *p, ElencoMeta *e) {
  const char *f;
  char foto[513] = "";
  memset(e, 0, sizeof *e);
  if (*p == '"') return js_cadeia(p, e->nome, sizeof e->nome);
  if (*p != '{') return 0;
  f = js_fim(p);
  js_texto_raiz_em(p, f, "name", e->nome, sizeof e->nome);
  js_texto_raiz_em(p, f, "character", e->papel, sizeof e->papel);
  js_texto_raiz_em(p, f, "photo", foto, sizeof foto);
  // URL incompleta, null ou outro esquema deixa o fallback de iniciais.
  if (strlen(foto) < sizeof e->foto &&
      ((!strncmp(foto, "https://", 8) && foto[8]) || (!strncmp(foto, "http://", 7) && foto[7])) &&
      !strpbrk(foto, " \t\r\n"))
    memcpy(e->foto, foto, strlen(foto) + 1);
  return e->nome[0] != 0;
}
static const char *elencoProximo(const char *p, const char *fim) {
  const char *q = p;
  if (*p == '{' || *p == '[') q = js_fim(p);
  else if (*p == '"') {
    q = p + 1;
    while (q < fim && *q && *q != '"') { if (*q == '\\' && q + 1 < fim) q++; q++; }
    if (q >= fim || *q != '"') return NULL;
    q++;
  } else while (q < fim && *q && *q != ',' && *q != ']') q++;
  if (!q || q <= p || q >= fim) return NULL;
  while (q < fim && (unsigned char)*q <= ' ') q++;
  if (q >= fim || *q++ != ',') return NULL;
  while (q < fim && (unsigned char)*q <= ' ') q++;
  return q < fim && *q && *q != ']' ? q : NULL;
}

// Stremio cast (names) + app_extras.cast from Nuvio/AIOMetadata (name, role, photo). No network. The root defines the order; the extra matches BY
// NAME, never by index. Complements only fill gaps. The new base preserves known data of the SAME person, including their TMDB id, without
// transferring ids from another provider.
int desc_meta_elenco(const char *json, CatItem *d, int soVazios) {
  const char *m = json, *extra, *raiz, *rico, *p;
  struct { char nome[64], papel[64], foto[512]; long tmdb; } antigos[CAT_ELENCO_MAX];
  int nAntigos, i;
  if (!json || !d) return 0;
  while (*m && (unsigned char)*m <= ' ') m++;
  p = elencoCampo(m, "meta");
  if (p) { if (*p != '{') return 0; m = p; }
  raiz = elencoCampo(m, "cast");
  extra = elencoCampo(m, "app_extras");
  rico = elencoCampo(extra, "cast");
  nAntigos = d->nElenco;
  if (nAntigos < 0 || nAntigos > CAT_ELENCO_MAX) return 0;
  for (i = 0; i < nAntigos; i++) {
    memcpy(antigos[i].nome, d->elenco[i].nome, sizeof antigos[i].nome);
    memcpy(antigos[i].papel, d->elenco[i].papel, sizeof antigos[i].papel);
    memcpy(antigos[i].foto, d->elenco[i].foto, sizeof antigos[i].foto);
    antigos[i].tmdb = d->elenco[i].tmdb;
  }
  if (!soVazios) d->nElenco = 0;
  for (i = 0; i < 4; i++) {
    // With no new cast, keeps the list BEFORE completing the crew's photos.
    if (i == 2 && !d->nElenco && nAntigos) {
      d->nElenco = nAntigos;
      for (int j = 0; j < nAntigos; j++) {
        memcpy(d->elenco[j].nome, antigos[j].nome, sizeof antigos[j].nome);
        memcpy(d->elenco[j].papel, antigos[j].papel, sizeof antigos[j].papel);
        memcpy(d->elenco[j].foto, antigos[j].foto, sizeof antigos[j].foto);
        d->elenco[j].tmdb = antigos[j].tmdb;
      }
    }
    const char *a = i == 0 ? raiz : i == 1 ? rico :
                    elencoCampo(extra, i == 2 ? "directors" : "writers");
    if (!a || *a != '[') continue;
    const char *fim = js_fim(a);
    if (fim <= a || fim[-1] != ']') continue;
    p = a + 1;
    while (*p && (unsigned char)*p <= ' ') p++;
    while (p && p < fim && *p && *p != ']') {
      ElencoMeta e;
      if ((*p == '"' || *p == '{') && elencoLerPessoa(p, &e)) {
        int k = elencoIndice(d, e.nome);
        // The crew only completes the photo of someone who is ALREADY in the row. It does not change the actors' ceiling or order; the crew's character is
        // usually the name.
        if (i >= 2) e.papel[0] = 0;
        if (k < 0 && i < 2 && d->nElenco < CAT_ELENCO_MAX) {
          int j;
          k = d->nElenco++;
          memset(&d->elenco[k], 0, sizeof d->elenco[k]);
          snprintf(d->elenco[k].nome, sizeof d->elenco[k].nome, "%s", e.nome);
          for (j = 0; j < nAntigos; j++) if (elencoMesmoNome(e.nome, antigos[j].nome)) {
            snprintf(d->elenco[k].papel, sizeof d->elenco[k].papel, "%s", antigos[j].papel);
            snprintf(d->elenco[k].foto, sizeof d->elenco[k].foto, "%s", antigos[j].foto);
            d->elenco[k].tmdb = antigos[j].tmdb;
            break;
          }
        }
        if (k >= 0) {
          if (e.papel[0] && (!soVazios || !d->elenco[k].papel[0]))
            snprintf(d->elenco[k].papel, sizeof d->elenco[k].papel, "%s", e.papel);
          if (e.foto[0] && ((!soVazios && i < 2) || !d->elenco[k].foto[0]))
            snprintf(d->elenco[k].foto, sizeof d->elenco[k].foto, "%s", e.foto);
        }
      }
      p = elencoProximo(p, fim);
      if (!p) break;
    }
  }
  if (!soVazios || !d->direcao[0]) {
    const char *a = elencoCampo(m, "director");
    char nome[128] = "";
    if (a && *a == '[') {
      a++; while (*a && (unsigned char)*a <= ' ') a++;
      if (*a == '"') js_cadeia(a, nome, sizeof nome);
    }
    if (!nome[0]) {
      a = elencoCampo(extra, "directors");
      if (a && *a == '[') {
        a++; while (*a && (unsigned char)*a <= ' ') a++;
        if (*a == '{') js_texto_raiz_em(a, js_fim(a), "name", nome, sizeof nome);
      }
    }
    if (nome[0]) snprintf(d->direcao, sizeof d->direcao, "%s", nome);
  }
  return d->nElenco;
}

static int tmdbElenco(const char *json, CatItem *d, int soVazios) {
  struct { char nome[64], papel[64], foto[512]; long id; int usado; } *t;
  const char *p;
  int n = 0, i, k, casados = 0;
  if (!json || !d) return 0;
  for (p = js_array(json, NULL, "cast"); p; p = js_prox(js_fim(p))) n++;
  if (!n) return 0;
  t = calloc((size_t)n, sizeof *t);
  if (!t) return 0;
  n = 0;
  for (p = js_array(json, NULL, "cast"); p; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    char caminhoFoto[128] = "";
    js_texto(p, f, "name", t[n].nome, sizeof t[n].nome);
    if (!t[n].nome[0]) continue;   // without a name it does not become a person in the row
    js_texto_raiz_em(p, f, "character", t[n].papel, sizeof t[n].papel);
    if (!t[n].papel[0]) {
      const char *papel = js_array(p, f, "roles");
      if (papel) js_texto_raiz_em(papel, js_fim(papel), "character", t[n].papel, sizeof t[n].papel);
    }
    t[n].id = (long)js_num(p, f, "id", 0.0);
    if (js_texto(p, f, "profile_path", caminhoFoto, sizeof caminhoFoto) &&
        caminhoFoto[0] == '/')
      snprintf(t[n].foto, sizeof t[n].foto, "https://image.tmdb.org/t/p/w185%s", caminhoFoto);
    n++;
  }
  // The names already in the list (from Cinemeta, or from an earlier pass).
  for (k = 0; k < d->nElenco; k++) {
    for (i = 0; i < n; i++) {
      if (t[i].usado) continue;
      if (!elencoMesmoNome(d->elenco[k].nome, t[i].nome)) continue;
      if (d->elenco[k].tmdb > 0 && t[i].id > 0 && d->elenco[k].tmdb != t[i].id) continue;
      t[i].usado = 1;
      if (t[i].papel[0] && (!soVazios || !d->elenco[k].papel[0]))
        snprintf(d->elenco[k].papel, sizeof d->elenco[k].papel, "%s", t[i].papel);
      if (t[i].foto[0] && (!soVazios || !d->elenco[k].foto[0]))
        snprintf(d->elenco[k].foto, sizeof d->elenco[k].foto, "%s", t[i].foto);
      if (t[i].id > 0) d->elenco[k].tmdb = t[i].id;
      casados++;
      break;
    }
  }
  // AND THE LIST GROWS (#94), with those left over from TMDB.
  for (i = 0; i < n && d->nElenco < CAT_ELENCO_MAX; i++) {
    int j = d->nElenco;
    if (t[i].usado) continue;
    snprintf(d->elenco[j].nome, sizeof d->elenco[j].nome, "%s", t[i].nome);
    snprintf(d->elenco[j].papel, sizeof d->elenco[j].papel, "%s", t[i].papel);
    snprintf(d->elenco[j].foto, sizeof d->elenco[j].foto, "%s", t[i].foto);
    d->elenco[j].tmdb = t[i].id;
    d->nElenco++;
  }
  free(t);
  return casados;
}

// Blocking lookup for the detail worker. Never confuse transport errors with absence.
// Casa (2026-12-16): the app's key even with "TMDB data" off, because this runs only on an explicit OK on a
// face (see resolverId in pessoa.c). Before, those accounts got "try again" on every actor.
long desc_buscar_pessoa(const char *nome, long titulo, const char *tipo) {
  char termo[193], url[600];
  const char *chave = desc_chave_tmdb_reserva(), *p, *resultados;
  long melhor = 0;
  int melhorTitulo = 0;
  double popularidade = -1;
  if (!nome || !nome[0] || !chave || !chave[0]) return -1;
  urlEscapar(nome, termo, sizeof termo);
  snprintf(url, sizeof url, "%s/search/person?api_key=%s&language=%s&query=%s",
           TMDB, chave, desc_tmdb_idioma(), termo);
  char *corpo = rede_baixar(url, 20);
  if (!corpo) return -1;
  resultados = elencoCampo(corpo, "results");
  if (!resultados || *resultados != '[' || js_fim(resultados)[-1] != ']') {
    free(corpo); return -1;
  }
  for (p = js_array(corpo, NULL, "results"); p; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *v = elencoCampo(p, "id");
    long id = v ? strtol(v, NULL, 10) : 0;
    char n[80] = "";
    int mesmoTitulo = 0;
    js_texto_raiz_em(p, f, "name", n, sizeof n);
    const char *a = elencoCampo(p, "known_for");
    for (const char *k = a && *a == '[' ? js_array(p, f, "known_for") : NULL;
         k; k = js_prox(js_fim(k))) {
      char media[16] = "";
      const char *tid = elencoCampo(k, "id");
      js_texto_raiz_em(k, js_fim(k), "media_type", media, sizeof media);
      if (titulo > 0 && tid && strtol(tid, NULL, 10) == titulo && !strcmp(media, tipo))
        mesmoTitulo = 1;
    }
    if (id <= 0 || (!mesmoTitulo && !elencoMesmoNome(nome, n))) continue;
    v = elencoCampo(p, "popularity");
    double pop = v ? strtod(v, NULL) : 0;
    if (!melhor || mesmoTitulo > melhorTitulo ||
        (mesmoTitulo == melhorTitulo && pop > popularidade)) {
      melhor = id; melhorTitulo = mesmoTitulo; popularidade = pop;
    }
  }
  free(corpo);
  return melhor;
}

int desc_tmdb_elenco(const char *json, CatItem *d) {
  return tmdbElenco(json, d, 0);
}

// The name TMDB returns when it has NO translation is "Episodio 3" (or the equivalent in the requested language): worse than the original title.
// Generic = the episode number as a whole word and, with it removed, at most ONE word remains ("Episode 3", "Серія 3", "Episodul 3", "#3 Episodio").
// A real title with more than one word left over ("Season Finale 3") does not fall here.
int desc_nome_episodio_generico(const char *nome, int episodio) {
  char num[16];
  const char *p = nome;
  size_t nn;
  int palavras = 0, achou = 0, emPalavra = 0;
  if (!nome || !nome[0]) return 1;
  snprintf(num, sizeof num, "%d", episodio);
  nn = strlen(num);
  for (; *p; p++) {
    unsigned char c = (unsigned char)*p;
    if (c >= '0' && c <= '9') {
      const char *q = p;
      while (*q >= '0' && *q <= '9') q++;
      if ((size_t)(q - p) == nn && !strncmp(p, num, nn)) achou = 1;
      else if (!emPalavra) { palavras++; emPalavra = 1; }
      p = q - 1;
      continue;
    }
    if (c == ' ' || c == '#' || c == '.' || c == ':' || c == '-' || c == ',') {
      emPalavra = 0;
      continue;
    }
    if (!emPalavra) { palavras++; emPalavra = 1; }
  }
  return achou && palavras <= 1;
}

int desc_tmdb_notas_temporada(const char *json, CatEp *eps, int n,
                              int temporada) {
  return desc_tmdb_notas_temporada_ex(json, eps, n, temporada, DESC_EPT_SINOPSE);
}

int desc_tmdb_notas_temporada_ex(const char *json, CatEp *eps, int n,
                                 int temporada, int textos) {
  const char *p;
  int feitos = 0, i;
  if (!json || !eps || n < 1) return 0;
  p = js_array(json, NULL, "episodes");
  while (p) {
    const char *f = js_fim(p);
    int num = (int)js_num(p, f, "episode_number", -1);
    if (num >= 0) {
      for (i = 0; i < n; i++)
        if (eps[i].temporada == temporada && eps[i].episodio == num) {
          double v = js_num(p, f, "vote_average", 0.0);
          char sin[sizeof eps[i].sinopse], nome[sizeof eps[i].nome];
          int mudou = 0, soVazio = (textos & DESC_EPT_SO_VAZIO) != 0;
          int runtime = (int)js_num(p, f, "runtime", 0);
          // TMDB HAS THIS PAIR: it is the number that TheIntroDB understands without
          // remapping (2.0.3). It does not count in `feitos` (it is not new text).
          eps[i].tmdbT = temporada; eps[i].tmdbE = num;
          if (!eps[i].duracao[0] && runtime > 0 && runtime < 1440) {
            snprintf(eps[i].duracao, sizeof eps[i].duracao, "%d min", runtime);
            mudou = 1;
          }
          if (v > 0.0) { eps[i].nota = (int)(v * 10.0 + 0.5); mudou = 1; }
          // SYNOPSIS IN THE CHOSEN LANGUAGE (#150). The request already goes with
          // language=desc_tmdb_idioma(), and the `overview` was being thrown away: the
          // row's synopsis was Cinemeta's, always in English. Empty (TMDB with no translation)
          // leaves the one that was already there.
          if ((textos & DESC_EPT_SINOPSE) &&
              js_texto(p, f, "overview", sin, sizeof sin) && sin[0] &&
              strcmp(sin, eps[i].sinopse) && (!soVazio || !eps[i].sinopse[0])) {
            snprintf(eps[i].sinopse, sizeof eps[i].sinopse, "%s", sin);
            mudou = 1;
          }
          // THE NAME (#176: "the episode names stay in English"). With no translation TMDB returns
          // "Episodio 3", worse than the original title: that is why the generic one does not
          // go in (desc_nome_episodio_generico), and the name that was already there stays.
          if ((textos & DESC_EPT_NOME) &&
              js_texto(p, f, "name", nome, sizeof nome) && nome[0] &&
              !desc_nome_episodio_generico(nome, num) &&
              strcmp(nome, eps[i].nome) && (!soVazio || !eps[i].nome[0])) {
            snprintf(eps[i].nome, sizeof eps[i].nome, "%s", nome);
            mudou = 1;
          }
          feitos += mudou;
          break;
        }
    }
    p = js_prox(f);
  }
  return feitos;
}

// Which type(s) to ask Cinemeta's /meta for, in order. Movie and series are certain: one
// request only. Any other ("anime" from the AIOMetadata catalogs, an empty source that did not
// say) is uncertain: series first, since anime is almost always series, and only the series
// response can PROVE the type (seasons); the movie one is accepted without proof, and that is
// how an anime became "My Way Home".
int desc_meta_tipos(const char *tipo, const char *saida[2]) {
  if (tipo && !strcmp(tipo, "series")) { saida[0] = "series"; return 1; }
  if (tipo && !strcmp(tipo, "movie"))  { saida[0] = "movie";  return 1; }
  saida[0] = "series";
  saida[1] = "movie";
  return 2;
}

// /meta cache key: type + id, never the id alone.
void desc_meta_chave(char *dst, size_t n, const char *tipo, const char *id) {
  // provedor + idioma + tipo + id: trocar o idioma dos metadados refaz o pedido.
  metaprov_chave(dst, n, tipo, id);
}

// Season of a video. Anime addons sometimes send "episode" without "season" (the Kitsu entry is already the
// season); without the field the video was discarded and the series ended up with no episodes at all. Missing with
// episode > 0 counts as 1. Season 0 is a real season (specials), with its own episode. Without an episode
// number, zero does not prove this is a series list.
static int videoTemporada(const char *p, const char *f) {
  int t = (int)js_num(p, f, "season", -1);
  if (t < 0 && js_num(p, f, "episode", -1) > 0) t = 1;
  if (t == 0 && js_num(p, f, "episode", 0) <= 0) return -1;
  return t;
}

// Does the /meta response have at least one video of a season, including 0?
int desc_meta_tem_temporadas(const char *corpo) {
  const char *v = corpo ? js_array(corpo, NULL, "videos") : NULL;
  while (v) {
    const char *f = js_fim(v);
    if (videoTemporada(v, f) >= 0) return 1;
    v = js_prox(f);
  }
  return 0;
}

// Casa (2026-12-18): the set of regular seasons (1..63) a /meta response lists, one bit each; see buscarEps.
static unsigned long long metaTemporadas(const char *corpo) {
  unsigned long long vistas = 0;
  const char *v = corpo ? js_array(corpo, NULL, "videos") : NULL;
  while (v) {
    const char *f = js_fim(v);
    int t = videoTemporada(v, f);
    if (t >= 1 && t <= 63) vistas |= 1ull << t;
    v = js_prox(f);
  }
  return vistas;
}

// SET OF (season, episode) ALREADY SEEN in a videos[]. A SOURCES addon can answer /meta with one video per torrent FILE (report from an LG TV,
// Breaking Bad: 18529 entries for 62 episodes), so counting and deduplicating has to be over DISTINCT episodes. Open addressing, doubles when past
// half load: O(n) over the whole body. Memory by DISTINCT pairs, not by entries: 8 KiB (1024 slots) up to 511 pairs, the report's case (62);
// 18 thousand distinct pairs reach 512 KiB, with 768 KiB at the moment of the copy.
typedef struct { unsigned long long *v; unsigned cap, n; } EpSet;

static unsigned epSetCasa(const EpSet *s, unsigned long long k) {
  unsigned i = (unsigned)((k * 0x9E3779B97F4A7C15ull) >> 40) & (s->cap - 1);
  while (s->v[i] && s->v[i] != k) i = (i + 1) & (s->cap - 1);
  return i;
}

// 1 = new pair (inserted); 0 = repeated. The key is looked up BEFORE growing: lacking memory for the larger table must not turn a pair that
// is already in it into "new". Without growing, new pairs keep going in until an empty slot remains (the one that ends the probe); only from then on
// does a pair that did not fit answer "new" without being stored: the worst case is the one from before the set.
static int epSetNovo(EpSet *s, int t, int e) {
  // Zero is reserved for the empty slot, including in the set of seasons (0,0).
  unsigned long long k = ((unsigned long long)((unsigned)t + 1u) << 32) | (unsigned)e;
  unsigned i;
  if (!s->v) {
    s->cap = 1024; s->n = 0;
    s->v = calloc(s->cap, sizeof *s->v);
    if (!s->v) return 1;
  }
  i = epSetCasa(s, k);
  if (s->v[i]) return 0;
  if (s->n * 2 >= s->cap) {
    EpSet g = { calloc((size_t)s->cap * 2, sizeof *s->v), s->cap * 2, s->n };
    if (g.v) {
      unsigned j;
      for (j = 0; j < s->cap; j++)
        if (s->v[j]) g.v[epSetCasa(&g, s->v[j])] = s->v[j];
      free(s->v);
      *s = g;
      i = epSetCasa(s, k);
    } else if (s->n + 2 > s->cap) return 1;   // cheia: fica a casa vazia
  }
  s->v[i] = k; s->n++;
  return 1;
}

// How many DISTINCT episodes (season >= 0) the /meta response brings; in `brutos` (optional), how many videos with season >= 0, repeats included.
// A video without an episode number is not a repeat of another (rule of #328): each one counts.
//
// VIDEOS[] WITH A FALSE SEASON: an addon that numbers the season by the episode index ("season":N,"episode":1 on each video, "released" only with the year)
// creates one tab per episode (The Blacklist: Season 20+, each with 1 episode).
// Reject only the episode-1/year-only pattern shared by all videos[] readers.
// Sparse catalogs and missing dates alone do not prove malformed numbering.
static int metaContarEpisodios(const char *corpo, int *brutos) {
  const char *v = corpo ? js_array(corpo, NULL, "videos") : NULL;
  EpSet set = { 0 };
  int n = 0, b = 0;
  if (js_videos_temporadas_falsas(corpo)) { if (brutos) *brutos = 0; return 0; }
  while (v) {
    const char *f = js_fim(v);
    int t = videoTemporada(v, f);
    if (t >= 0) {
      int e = (int)js_num(v, f, "episode", 0);
      b++;
      if (e <= 0 || epSetNovo(&set, t, e)) n++;
    }
    v = js_prox(f);
  }
  free(set.v);
  if (brutos) *brutos = b;
  return n;
}

int desc_meta_n_episodios(const char *corpo) { return metaContarEpisodios(corpo, NULL); }

// The videos[] is a list of FILES, not of episodes? On average more than three entries per episode only happens in a sources addon (the anime
// aggregator of #328 repeats one or two). A small list never is.
// A file list does NOT discard the body by itself: it loses the tie and the preference for the addon's sheet, and is only refused when it does not
// know MORE distinct episodes than the list it is competing with, preserving its seasons and at least 90% of the (season, episode) pairs.
static int metaListaDeArquivos(int distintos, int brutos) {
  return brutos >= 60 && brutos > distintos * 3;
}

// Paired with CAT_EP_MAX (catalogo.c): a title that fits in the store must not be truncated on parse, and one that does not fit is truncated here
// instead of zeroing the others.
#define VIDEOS_MAX 2400

// A file list may only widen the catalog's numbering, never redo it (One Piece anime vs live-action). It compares the whole body, before the cut.
static int metaArquivosCompativeis(const char *arquivos, const char *catalogo) {
  const char *corpos[2] = { arquivos, catalogo };
  EpSet pares[2] = {{0}}, temps[2] = {{0}};
  int i, ok = 1;
  unsigned j, contidos = 0;
  for (i = 0; i < 2; i++) {
    const char *v = js_array(corpos[i], NULL, "videos");
    while (v) {
      const char *f = js_fim(v);
      int t = videoTemporada(v, f), e = (int)js_num(v, f, "episode", 0);
      if (t >= 0) {
        unsigned antes = temps[i].n;
        if (epSetNovo(&temps[i], t, 0) && temps[i].n == antes) ok = 0;
        if (e > 0) {
          antes = pares[i].n;
          if (epSetNovo(&pares[i], t, e) && pares[i].n == antes) ok = 0;
        }
      }
      v = js_prox(f);
    }
  }
  // Full-body coverage is meaningless if publication will truncate the list.
  if (pares[0].n > VIDEOS_MAX) ok = 0;
  if (temps[1].n > 1 && temps[0].n < temps[1].n) ok = 0;
  for (j = 0; j < pares[1].cap && pares[1].v; j++) {
    unsigned long long k = pares[1].v[j];
    if (k && pares[0].v && pares[0].v[epSetCasa(&pares[0], k)]) contidos++;
  }
  if ((unsigned long long)contidos * 10 < (unsigned long long)pares[1].n * 9) ok = 0;
  for (i = 0; i < 2; i++) { free(pares[i].v); free(temps[i].v); }
  return ok;                             // sem memoria, conserva o catalogo
}

// videos[] of a /meta -> list of CatEp SORTED by (season, episode). Includes specials (season 0) without renumbering the pair or the video's id.
static int parsearEpisodios(const char *corpo, CatEp *eps, int max) {
  int n = 0;
  unsigned char parAmbiguo[VIDEOS_MAX] = {0};
  const char *p = metaContarEpisodios(corpo, NULL) ? js_array(corpo, NULL, "videos") : NULL;
  EpSet set = { 0 };
  while (p) {
    const char *f = js_fim(p);
    int t = videoTemporada(p, f);
    int ne = t >= 0 ? (int)js_num(p, f, "episode", 0) : 0;
    int tvdb = metaep_tvdb_video(p, f);
    int novo = t >= 0 && (ne <= 0 || epSetNovo(&set, t, ne));
    // Duplicate files for one displayed episode can disagree about identity.
    // Keep the first source URL, but do not let either ID become a Trakt proof.
    if (t >= 0 && !novo)
      for (int i = 0; i < n; i++)
        if (eps[i].temporada == t && eps[i].episodio == ne) {
          if (!parAmbiguo[i] && eps[i].tvdbEp > 0 && tvdb > 0 && eps[i].tvdbEp != tvdb) {
            eps[i].tvdbEp = 0; parAmbiguo[i] = 1;
          } else if (!parAmbiguo[i] && eps[i].tvdbEp <= 0 && tvdb > 0)
            eps[i].tvdbEp = tvdb;
        }
    // A repetition leaves RIGHT HERE, before the cut at `max`: discarded only after sorting, the slots would go to copies of the first episodes and the
    // rest of the series would never even be read. The first in the response is kept; with no episode number it is not a repetition.
    if (novo && n < max) {
      CatEp *e = &eps[n];
      char d[24] = "";
      memset(e, 0, sizeof *e);
      e->temporada = t;
      e->episodio = ne;
      e->tvdbEp = tvdb;
      { double rating = js_num(p, f, "imdbRating", 0.0);
        // Cinemeta videos use `rating`; other metadata providers use `imdbRating`.
        if (rating<=0) rating=js_num(p,f,"rating",0.0);
        if (rating > 0.0 && rating <= 10.0)
          e->notaImdb = (int)(rating * 10.0 + 0.5); }
      js_texto(p, f, "name", e->nome, sizeof e->nome);
      // The video's id (cat_id_stream): it is what is sent to the sources addons when the title is not from IMDb. An addon that uses "title" instead of "name"
      // (Kitsu) also has its name read.
      js_texto_raiz_em(p, f, "id", e->vid, sizeof e->vid);
      if (!e->nome[0]) js_texto(p, f, "title", e->nome, sizeof e->nome);
      js_texto(p, f, "overview", e->sinopse, sizeof e->sinopse);
      if (!e->sinopse[0]) js_texto(p, f, "description", e->sinopse, sizeof e->sinopse);
      descSinopseLingua(e->sinopse);
      js_texto(p, f, "thumbnail", e->thumb, sizeof e->thumb);
      js_texto(p, f, "runtime", e->duracao, sizeof e->duracao);
      metaprov_duracao(e->duracao, sizeof e->duracao);   // "25min" -> "25 min"
      if (!e->duracao[0]) {
        int runtime = (int)js_num(p, f, "runtime", 0);
        if (runtime > 0 && runtime < 1440)
          snprintf(e->duracao, sizeof e->duracao, "%d min", runtime);
      }
      js_texto(p, f, "released", e->dataIso, sizeof e->dataIso);
      js_texto(p, f, "released", d, sizeof d);
      desc_data_extenso(d, e->data, sizeof e->data);
      n++;
    }
    p = js_prox(f);
  }
  free(set.v);
  // The same exact ID assigned to different source pairs is ambiguous. Keep
  // both playable cards, but never translate or scrobble either by that ID.
  { unsigned char ambiguo[VIDEOS_MAX] = {0};
    for (int i = 0; i < n; i++) if (eps[i].tvdbEp > 0)
      for (int j = i + 1; j < n; j++)
        if (eps[j].tvdbEp == eps[i].tvdbEp &&
            (eps[j].temporada != eps[i].temporada || eps[j].episodio != eps[i].episodio))
          ambiguo[i] = ambiguo[j] = 1;
    for (int i = 0; i < n; i++) if (ambiguo[i]) eps[i].tvdbEp = 0;
  }
  for (int i = 1; i < n; i++) {
    CatEp k = eps[i];
    int j;
    for (j = i - 1; j >= 0 &&
         (eps[j].temporada > k.temporada ||
          (eps[j].temporada == k.temporada && eps[j].episodio > k.episodio)); j--)
      eps[j + 1] = eps[j];
    eps[j + 1] = k;
  }
  // A /meta can bring the same (season, episode) more than once (anime aggregator with several entries, #328): each repetition became an identical card.
  // The sort above is stable, so keeping the first of the neighbourhood is keeping the first of the response.
  if (n > 1) {
    int w = 1;
    for (int i = 1; i < n; i++) {
      // No episode number (0) is not a repetition: all the videos without "episode" would fall into a single card.
      if (eps[i].episodio > 0 &&
          eps[i].temporada == eps[w - 1].temporada &&
          eps[i].episodio == eps[w - 1].episodio) continue;
      if (w != i) eps[w] = eps[i];
      w++;
    }
    n = w;
  }
  return n;
}

void desc_mesclar_episodios(CatEp *base, int nb, const CatEp *outro, int no, int modo) {
  int i = 0, j = 0;
  while (i < nb && j < no) {
    int c = base[i].temporada != outro[j].temporada
          ? (base[i].temporada < outro[j].temporada ? -1 : 1)
          : (base[i].episodio < outro[j].episodio ? -1
             : base[i].episodio > outro[j].episodio ? 1 : 0);
    if (c < 0) { i++; continue; }
    if (c > 0) { j++; continue; }
    if (modo == DESC_MESCLA_TEXTO) {
      if (outro[j].nome[0])    snprintf(base[i].nome, sizeof base[i].nome, "%s", outro[j].nome);
      if (outro[j].sinopse[0]) snprintf(base[i].sinopse, sizeof base[i].sinopse, "%s", outro[j].sinopse);
    } else {
      if (!base[i].nome[0])    snprintf(base[i].nome, sizeof base[i].nome, "%s", outro[j].nome);
      if (!base[i].sinopse[0]) snprintf(base[i].sinopse, sizeof base[i].sinopse, "%s", outro[j].sinopse);
    }
    // What the addon does not bring (still, duration, date) comes from the other list in both modes: a list without images is worse than one with English images.
    if (!base[i].thumb[0])   snprintf(base[i].thumb, sizeof base[i].thumb, "%s", outro[j].thumb);
    if (!base[i].duracao[0]) snprintf(base[i].duracao, sizeof base[i].duracao, "%s", outro[j].duracao);
    if (!base[i].data[0])    snprintf(base[i].data, sizeof base[i].data, "%s", outro[j].data);
    if (!base[i].dataIso[0]) snprintf(base[i].dataIso, sizeof base[i].dataIso, "%s", outro[j].dataIso);
    if (!base[i].notaImdb) base[i].notaImdb = outro[j].notaImdb;
    i++; j++;
  }
}

// `sobre` (optional) is the /meta of the OTHER source, merged by `modo` (desc_mesclar_episodios) before publishing.
// THE EPISODE THREAD'S TITLE (#190). buscarEps stores the INDEX and then spends seconds on the network; if the catalog is rebuilt in the middle
// (the rebuild of "Continuar assistindo" runs with the player open), cat_definir_episodios and cat_atualizar_item wrote to the old position: the list
// and the sheet of one title ended up in another. epAlvo re-resolves by id before each write; -1 = the title left the catalog or the request was replaced.
static char epAlvoId[64], epPedidoId[64];
typedef struct { int item; unsigned geracao; char id[64]; CatItem base; NvPerfilSessao sessao; } EpPedido;
static pthread_key_t epPedidoKey;
static pthread_once_t epPedidoOnce = PTHREAD_ONCE_INIT;
static pthread_mutex_t epPedidoTrava = PTHREAD_MUTEX_INITIALIZER;
static unsigned epGeracao;
static void epPedidoKeyCriar(void) { pthread_key_create(&epPedidoKey, NULL); }
static EpPedido *epPedidoAtual(void) {
  pthread_once(&epPedidoOnce, epPedidoKeyCriar);
  return pthread_getspecific(epPedidoKey);
}
static int epPedidoSaiu(void) {
  EpPedido *p = epPedidoAtual();
  int saiu;
  pthread_mutex_lock(&epPedidoTrava);
  saiu = p && p->geracao != epGeracao;
  pthread_mutex_unlock(&epPedidoTrava);
  return saiu;
}
static void epConcluir(void) {
  pthread_mutex_lock(&epPedidoTrava);
  EpPedido *p = epPedidoAtual();
  if (!p || p->geracao == epGeracao) fioEpVivo = 0;
  pthread_mutex_unlock(&epPedidoTrava);
}
// With the id of the thread ITSELF: the tail of buscarEps (TMDB season ratings, dozens of requests on a long series) runs after fioEpVivo is released, and
// the next title had already rewritten epAlvoId (no _Thread_local on Tizen 4/5).
static int epAlvoDe(int alvoItem, const char *id) {
  if (!descSessaoAtual()) return -1;
  int i = cat_indice_vivo(alvoItem, id);
  if (i != alvoItem) {
    printf("[desc] episodios de %s: catalogo remontou no meio do pedido (%d -> %d)\n",
           id, alvoItem, i);
    fflush(stdout);
  }
  return i;
}
static int epAlvo(int alvoItem) {
  EpPedido *p = epPedidoAtual();
  if (epPedidoSaiu()) return -1;
  return epAlvoDe(alvoItem, p ? p->id : epAlvoId);
}

// The generation and the writes use the same lock; network and parse stay outside. It returns with epPedidoTrava acquired, including when the target left.
static int epPublicacaoIniciar(int alvoItem) {
  EpPedido *p = epPedidoAtual();
  pthread_mutex_lock(&epPedidoTrava);
  if (p && p->geracao != epGeracao) return -1;
  return epAlvoDe(alvoItem, p ? p->id : epAlvoId);
}

// THE SEASON TABS ARE THOSE OF THE LIST THAT WAS PUBLISHED (#372). They were read from the sheet's body (Nuvio's) even when the list that came in was an
// addon's: Apothecary Diaries published 72 episodes from AIOMetadata in seasons 1-3 with ONE tab (Nuvio puts everything in 1), and detail.c only shows a
// season's episode that has a tab. Each publication rewrites these tabs; whoever publishes last is the one that defines them.
typedef struct { int n, t[CAT_TEMP_MAX]; } TempsPub;

static void temporadasDosEps(const CatEp *eps, int n, TempsPub *tp) {
  int i, j, k;
  tp->n = 0;
  for (i = 0; i < n; i++) {
    int t = eps[i].temporada;
    if (t < 0) continue;
    // Temporadas regulares primeiro; especiais continuam sendo a temporada 0.
    for (j = 0; j < tp->n && tp->t[j] > 0 && (t == 0 || tp->t[j] < t); j++) {}
    if (j < tp->n && tp->t[j] == t) continue;
    if (tp->n >= CAT_TEMP_MAX) continue;
    for (k = tp->n; k > j; k--) tp->t[k] = tp->t[k - 1];
    tp->t[j] = t;
    tp->n++;
  }
}

static int publicarEpisodiosEscolhidos(const char *corpo, int alvoItem,
                                       const char *titulo, const char *sobre,
                                       int modo, TempsPub *tp, int cedo,
                                       int substituir, int pendente) {
  CatEp *eps = malloc(sizeof(CatEp) * VIDEOS_MAX);
  int n = 0;
  if (!eps) return 0;
  n = parsearEpisodios(corpo, eps, VIDEOS_MAX);
  if (tp && n) temporadasDosEps(eps, n, tp);
  if (sobre && n) {
    CatEp *o = malloc(sizeof(CatEp) * VIDEOS_MAX);
    if (o) {
      int no = parsearEpisodios(sobre, o, VIDEOS_MAX);
      desc_mesclar_episodios(eps, n, o, no, modo);
      free(o);
    }
  }
  alvoItem = epPublicacaoIniciar(alvoItem);
  if (n && alvoItem >= 0 && (!cedo || !cat_n_episodios(alvoItem))) {
    int antigos = cat_n_episodios(alvoItem);
    CatItem atual;
    int parcial = !cedo && cat_copiar_item(alvoItem, &atual) && atual.epsParciais;
    int trocarTopologia = !cedo && (parcial || substituir);
    int provisorio = cedo || pendente;
    CatEp *estavel = antigos > 0 && epPedidoAtual() && !trocarTopologia
                   ? malloc(sizeof(CatEp) * VIDEOS_MAX) : NULL;
    // The flag goes up before the list: CW and the player must never see
    // provisional video IDs as final, not even between two writes.
    if (provisorio && cat_copiar_item(alvoItem, &atual) && !atual.epsParciais) {
      atual.epsParciais = 1;
      descCatAtualizar(cat_atualizar_item, alvoItem, &atual);
    }
    if (trocarTopologia) {
      // A provisional list, or a complete list that lost source selection,
      // must not contribute extra topology to the selected final list:
      // continuous S1E13 and split S2E1 can be the same episode. Text/art
      // enrichment was already applied above to matching final pairs.
      descCatEpisodios(alvoItem, eps, n);
      if (tp) temporadasDosEps(eps, n, tp);
      if (cat_copiar_item(alvoItem, &atual)) {
        atual.epsParciais = provisorio;
        if (tp) {
          atual.nTemporadas = tp->n;
          memcpy(atual.temporadas, tp->t, sizeof(int) * (size_t)tp->n);
        }
        descCatAtualizar(cat_atualizar_item, alvoItem, &atual);
      }
    } else if (estavel) {
      int k = 0;
      // Keeps the pairs and the order already seen; new pairs go at the end.
      // ponytail: O(n²) search, limited to 2400 pairs; index it if the ceiling grows.
      for (int i = 0; i < antigos && k < VIDEOS_MAX; i++) {
        const CatEp *e = cat_episodio(alvoItem, i);
        if (!e) continue;
        estavel[k] = *e;
        for (int j = 0; j < n; j++)
          if (e->temporada == eps[j].temporada && e->episodio == eps[j].episodio) {
            estavel[k] = eps[j]; break;
          }
        k++;
      }
      for (int j = 0; j < n && k < VIDEOS_MAX; j++) {
        int i;
        for (i = 0; i < k; i++)
          if (estavel[i].temporada == eps[j].temporada &&
              estavel[i].episodio == eps[j].episodio) break;
        if (i == k) estavel[k++] = eps[j];
      }
      descCatEpisodios(alvoItem, estavel, k);
      if (tp) temporadasDosEps(estavel, k, tp);
      free(estavel);
    } else if (!antigos || !epPedidoAtual()) descCatEpisodios(alvoItem, eps, n);
    else if (tp) {
      // With no memory to merge, keeps the visible list and its tabs.
      CatItem atual;
      if (cat_copiar_item(alvoItem, &atual)) {
        tp->n = atual.nTemporadas;
        memcpy(tp->t, atual.temporadas, sizeof tp->t);
      }
    }
    // Casa (2026-12-18): the provisional (Cinemeta-first) list writes its season tabs too. They were only written
    // after every metadata addon answered (Tomato Metadata took 3.2 s on the Mi Box), so the page showed the episodes
    // with no season row for ~4 s. The list stays flagged provisional (epsParciais) for CW and the player; the final
    // publication rewrites the tabs, and detail.c keeps the chosen season by number when they change.
    if (tp && (cedo || (pendente && tp->n > 0))) {
      CatItem edit;
      if (cat_copiar_item(alvoItem, &edit)) {
        edit.epsParciais = 1;
        edit.nTemporadas = tp->n;
        memcpy(edit.temporadas, tp->t, sizeof(int) * (size_t)tp->n);
        descCatAtualizar(cat_atualizar_item, alvoItem, &edit);
      }
    }
  }
  pthread_mutex_unlock(&epPedidoTrava);
  free(eps);
  marco("episodios na tela");
  printf("[desc] %s: %d episodios publicados antes dos extras\n", titulo, n);
  fflush(stdout);
  return n;
}

static int publicarEpisodiosEx(const char *corpo, int alvoItem, const char *titulo,
                               const char *sobre, int modo, TempsPub *tp, int cedo) {
  return publicarEpisodiosEscolhidos(corpo, alvoItem, titulo, sobre, modo, tp,
                                     cedo, 0, 0);
}

static int publicarEpisodios(const char *corpo, int alvoItem, const char *titulo,
                             const char *sobre, int modo, TempsPub *tp) {
  return publicarEpisodiosEx(corpo, alvoItem, titulo, sobre, modo, tp, 0);
}

// A source selected as the better episode list owns the topology. This is
// distinct from ordinary enrichment: merging the old numeric pairs would keep
// both S1E13 and S2E1 when two providers number the same episode differently.
static int publicarEpisodiosSubstituir(const char *corpo, int alvoItem,
                                       const char *titulo, const char *sobre,
                                       int modo, TempsPub *tp) {
  return publicarEpisodiosEscolhidos(corpo, alvoItem, titulo, sobre, modo, tp,
                                     0, 1, 0);
}

// Cinemeta before the episode addons answer: visible, but not final until the
// addon selection ends (cleared with the basic meta below).
static int publicarEpisodiosPendentes(const char *corpo, int alvoItem,
                                      const char *titulo, TempsPub *tp) {
  return publicarEpisodiosEscolhidos(corpo, alvoItem, titulo, NULL, 0, tp,
                                     0, 0, 1);
}

// Cinemeta sometimes knows FEWER episodes than the user's metadata addon (#174: "Mis muertos tristes" had 1 of 4; #175: the series was only complete on
// another source). It asks /meta/series of each active addon that declares the "meta" resource and, if any brings more episodes than Cinemeta, publishes
// its list in its place. It only swaps for a BIGGER list: whoever was already complete stays as it was. The addon's URL carries a credential, so the log
// says only the name.
//
// WITH `aplicar` (#176: the preferred addon's sheet, or a language other than English with no TMDB to translate) the addon also decides the TEXT: if its list
// is not smaller, it becomes the base (Cinemeta fills in the missing still/duration/date); if it is smaller, Cinemeta's stays and takes the name and synopsis
// from the addon on the episodes both have. Returns 1 when the addon's text went in.
static int episodiosDoAddon(int alvoItem, const char *serie, const char *titulo,
                            const char *corpoCine, int nCine, int aplicar, TempsPub *tp) {
  char *melhorCorpo = NULL;
  const char *melhorNome = "";
  int melhor = 0, melhorArq = 0, i, n = addons_n(), usouTexto = 0;
  for (i = 0; i < n; i++) {
    char *c2 = metaDoAddon(i, "series", serie);
    int n2, brutos = 0, arq;
    if (!c2) continue;
    // DISTINCT episodes: by the raw count, a sources addon's file list (18529 "episodes" against 62) beat any real list.
    n2 = metaContarEpisodios(c2, &brutos);
    arq = metaListaDeArquivos(n2, brutos);
    // A FILE LIST ONLY GOES IN IF IT KNOWS MORE EPISODES than Cinemeta (20 in 4 variants against 12: the 8 extra are not lost). On a tie or with fewer, it serves
    // neither as a list nor as text: its "name" is a file name.
    if (arq && n2 <= nCine) {
      printf("[desc] %s: %s respondeu %d videos para %d episodios (lista de arquivos) "
             "contra %d do Cinemeta; nao serve de lista de episodios\n",
             titulo, addons_nome(i), brutos, n2, nCine);
      fflush(stdout);
      free(c2);
      continue;
    }
    if (arq && !metaArquivosCompativeis(c2, corpoCine)) {
      printf("[desc] %s: %s respondeu lista de arquivos com menos temporadas ou "
             "cobertura inferior a 90%%; mantendo a lista do Cinemeta\n", titulo, addons_nome(i));
      fflush(stdout);
      free(c2);
      continue;
    }
    // Between addons, more episodes wins; on a tie, the real list beats the file list.
    if (n2 > melhor || (n2 == melhor && melhorArq && !arq)) {
      free(melhorCorpo);
      melhorCorpo = c2; melhor = n2; melhorArq = arq; melhorNome = addons_nome(i);
    } else free(c2);
  }
  if (!melhorCorpo) return 0;
  if (melhorArq) {
    // It only got here by knowing MORE episodes. The list is its own; the text is not: Cinemeta's name goes over the top on the episodes both have, and the addon's
    // text does not count as applied (TMDB can still translate).
    printf("[desc] %s: %s tem %d episodios (lista de arquivos) contra %d do Cinemeta; "
           "usando a lista do addon com os nomes do Cinemeta\n",
           titulo, melhorNome, melhor, nCine);
    fflush(stdout);
    publicarEpisodiosSubstituir(melhorCorpo, alvoItem, titulo, corpoCine,
                                DESC_MESCLA_TEXTO, tp);
    arte_reserva_episodios(serie, melhorCorpo);
  } else if (melhor > nCine || (aplicar && melhor >= nCine)) {
    printf("[desc] %s: %s tem %d episodios contra %d do Cinemeta; usando a lista do addon\n",
           titulo, melhorNome, melhor, nCine);
    fflush(stdout);
    publicarEpisodiosSubstituir(melhorCorpo, alvoItem, titulo,
                                aplicar ? corpoCine : NULL,
                                DESC_MESCLA_VAZIOS, tp);
    arte_reserva_episodios(serie, melhorCorpo);
    usouTexto = aplicar;
  } else if (aplicar) {
    printf("[desc] %s: %s tem %d episodios contra %d do Cinemeta; nome e sinopse do addon\n",
           titulo, melhorNome, melhor, nCine);
    fflush(stdout);
    publicarEpisodios(corpoCine, alvoItem, titulo, melhorCorpo, DESC_MESCLA_TEXTO, tp);
    usouTexto = 1;
  }
  free(melhorCorpo);
  return usouTexto;
}

// genres[] of a /meta -> "A · B · C" (the web's separator). Empty with no genres.
static void generosDe(const char *corpo, char *lista, size_t tam, const char *tipo) {
  const char *g = js_array(corpo, NULL, "genres");
  size_t n3 = 0;
  int nGen = 0;
  lista[0] = 0;
  // "Filme  ·  Drama  ·  Misterio", in the format that deMeta and the package catalog record: the FIRST segment is the type, and the screens (the detail's hero,
  // compartilhaGenero) discard it for being the type. Without it the first GENRE was discarded in its place: "Action · Adventure" came out as just "Adventure",
  // and a title with a single genre ("Drama") had no genre at all on screen.
  // Each genre goes through desc_genero_pt: Cinemeta sends them in English.
  if (tipo) n3 = (size_t)snprintf(lista, tam, "%s", i18n(rotuloTipoSing(tipo)));
  if (n3 >= tam) n3 = tam - 1;
  while (g && *g == '"' && n3 + 1 < tam) {
    const char *p2 = g + 1;
    char nome[64];
    // Casa (2026-12-19): decoded with the JSON escapes (a raw copy put "Variet\u00e0" on screen).
    js_cadeia_curta(g, nome, sizeof nome);
    while (*p2 && *p2 != '"') { if (*p2 == '\\' && p2[1]) p2++; p2++; }
    { const char *pt = desc_genero_pt(nome);
      int w = snprintf(lista + n3, tam - n3, "%s%s", n3 ? "  \xc2\xb7  " : "", pt);
      if (w < 0 || (size_t)w >= tam - n3) { lista[n3] = 0; break; }
      n3 += (size_t)w; nGen++; }
    if (*p2 == '"') p2++;
    while (*p2 == ' ') p2++;
    g = (*p2 == ',') ? p2 + 1 : NULL;
    while (g && *g == ' ') g++;
  }
  if (!nGen) lista[0] = 0;   // only the type is not a list of genres: the caller keeps what it had
}

// SHALLOW ITEM (#176). A title opened from "Saved"/Library does not arrive like one from search: SalvoItem only keeps title, poster and meta, and the Trakt list
// (trakt_lista) only title, imdb and the SYNTHETIC metahub art. No synopsis, no TMDB id, with background and logo built from the id (which search does not have)
// and a rating of "14" stuck on. Search and the rows come in through deMeta, which reads all of that from the same /meta that buscarEps already has in hand, so
// what is missing is to copy it from there, and the sheet ends up the same whatever the entry point.
//
// Synopsis ready: fills gaps in logo/year/rating and the background while it is still just the seed's poster. Text ready does not mean the art has arrived.
// No synopsis: follows the shallow enrichment rule. Poster and genres stay (the poster is already on screen; buscarEps already rewrites the genres).
static void completarRaso(CatItem *dst, const char *corpo, const char *tipo) {
  const char *m = corpo ? strstr(corpo, "\"meta\"") : NULL;
  CatItem *cheio;
  int raso;
  if (!m || !dst) return;
  {
    // Logo/year/rating do not depend on a synopsis or a poster on the sheet.
    const char *raiz = strchr(m, '{');
    if (!raiz) return;
    if (!dst->logo[0]) {
      urlArteInteira(raiz, NULL, "logo", 0, dst->logo, sizeof dst->logo, dst->titulo);
      if (ehSvg(dst->logo) || !strcmp(dst->logo, dst->poster)) dst->logo[0] = 0;
    }
    if (!dst->meta[0]) js_texto_raiz_em(raiz, NULL, "releaseInfo", dst->meta, sizeof dst->meta);
    if (!dst->nota) {
      double nota = js_num(raiz, NULL, "imdbRating", 0);
      if (nota > 0) {
        int n10 = (int)(nota * 10 + .5);
        dst->nota = n10 > 99 ? n10 / 10 : n10;
      }
    }
  }
  raso = !dst->sinopse[0];
  if (!raso && dst->backdrop[0] && strcmp(dst->backdrop, dst->poster)) return;
  cheio = malloc(sizeof *cheio);
  if (!cheio) return;
  if (deMeta(m, NULL, tipo, cheio)) {
    if (raso) {
      snprintf(dst->sinopse, sizeof dst->sinopse, "%s", cheio->sinopse);
      if (!dst->meta[0] && cheio->meta[0]) snprintf(dst->meta, sizeof dst->meta, "%s", cheio->meta);
      if (!dst->nota && cheio->nota > 0) dst->nota = cheio->nota;
      if (cheio->tmdb > 0 && dst->tmdb <= 0) dst->tmdb = cheio->tmdb;
    }
    // Background and logo from the /meta DO SEND, including an empty logo: the one from metahub that the shallow item built may not even exist, and the search would
    // draw the name instead. With the addon's art turned on (Settings), the background and logo that the addon's catalog already brought stay: the /meta only fills what is missing.
    int fundoAddon = ajustes_fundo_addon() && dst->origem[0] &&
                     dst->backdropCatalogo[0] && strcmp(dst->backdropCatalogo, dst->poster);
    int logoAddon = ajustes_logo_addon() && dst->origem[0] && dst->logo[0];
    // The complementary source may bring the landscape after the synopsis. Only a real landscape releases the reserve; another poster is not an improvement.
    if (cheio->backdrop[0] && !fundoAddon &&
        (raso || strcmp(cheio->backdrop, cheio->poster))) {
      snprintf(dst->backdrop, sizeof dst->backdrop, "%s", cheio->backdrop);
      snprintf(dst->backdropCatalogo, sizeof dst->backdropCatalogo, "%s", cheio->backdropCatalogo);
      snprintf(dst->backdropTmdb, sizeof dst->backdropTmdb, "%s", cheio->backdropTmdb);
      snprintf(dst->backdropTrakt, sizeof dst->backdropTrakt, "%s", cheio->backdropTrakt);
    }
    if (raso && !logoAddon && cheio->logo[0]) snprintf(dst->logo, sizeof dst->logo, "%s", cheio->logo);
    if (raso && !strcmp(dst->classificacao, "14")) dst->classificacao[0] = 0;
  }
  free(cheio);
}

// ============================================================================
// TITLE SHEET: CATALOG FIRST (metaCatalogo)
// ============================================================================
//
// THE PROBLEM (the owner's report). An anime addon's catalog title arrives with its OWN id, such as "kitsu:123", "mal:456", "anilist:789", "xperience:...", "tmdb:...",
// and opened with no episodes and no sheet: buscarEps only asked Cinemeta for /meta, which only knows "tt". Kitsu/AniList came in only as an ART source (artefontes.c).
// But the addon that PUBLISHED the item almost always serves /meta/<type>/<id>.json for its own ids, with title, synopsis and the episode list (and the stream id of each one).
//
// THE ORDER, and why each step is there:
//   a) the item's ORIGIN addon (CatItem.origem), if its manifest did not declare that this type/prefix is not its own. It is the owner of the id: the only one known to know it.
//   b) other addons with "meta" ACTIVE, in the user's list order, whose idPrefixes match the id (addons_aceita_id == 1). An IMDb id is also accepted by an addon that declared no prefix (-1), because "tt" is the id everyone speaks. An addon that does NOT serve the item's id gets the id of the same title
//      that it does serve, through ARM (armIdParaAddon: kitsu -> mal, anidb -> kitsu, "tt"/"tmdb:" of anime -> kitsu...). Only if something is still missing: a source that has already delivered a complete sheet (synopsis + episodes) ends the search.
//   c) Cinemeta, for an IMDb id, and for the "tt" that the addon's own sheet revealed (imdb_id, imdbId, an IMDb link).
//   d) an id that is not from IMDb, with no "tt" in sight, means the sheet is incomplete: the ARM API (arm.haglund.dev, public, no key, checked on 22/10/2026) converts any anime site id (and tmdb/tvdb of an anime series) into imdb, and from there Cinemeta comes in as in (c).
//
// THE MERGE RULE: the first source that answers with a valid sheet is the BASE (title, synopsis, episodes, genres, cast). The following ones only fill what the base left EMPTY (cast, direction, rating, country, genres, synopsis; and the whole episode list when the base has none). They never overwrite.
// Episode by episode (still, date, duration) is only merged when both lists are in the SAME id space (Cinemeta and IMDb); "kitsu:41370" is a season, and Cinemeta's T2E5 is not its E5.
//
// "Always use Cinemeta" (ajustes_meta_so_cinemeta) turns all of this off and the app goes back to the earlier behavior.
#define META_FONTES_MAX 4
typedef struct {
  char *corpo[META_FONTES_MAX];    // each /meta, in priority order
  char  nome[META_FONTES_MAX][64];
  int   cine[META_FONTES_MAX];     // 1 = veio do Cinemeta
  int   n;
  int   ehFilme;
  char  tt[24];                    // the title's known IMDb ("" = none)
} MetaFontes;

static void metaFontesLiberar(MetaFontes *mf) {
  int i;
  for (i = 0; i < mf->n; i++) { free(mf->corpo[i]); mf->corpo[i] = NULL; }
  mf->n = 0;
}

static void metaFontesAdd(MetaFontes *mf, char *corpo, const char *nome, int cine) {
  if (mf->n >= META_FONTES_MAX) { free(corpo); return; }
  mf->corpo[mf->n] = corpo;
  snprintf(mf->nome[mf->n], sizeof mf->nome[0], "%s", nome ? nome : "");
  mf->cine[mf->n] = cine;
  mf->n++;
}

// O objeto "meta" tem nome? (resposta de erro e "meta":null dao 0)
static int metaValida(const char *corpo) {
  char tit[160];
  return metaTextos(corpo, tit, sizeof tit, NULL, 0);
}

// The type the sheet itself gives ("movie"/"series"); "" if it gave none or gave something else ("anime").
static void metaTipoProprio(const char *corpo, char *dst, size_t n) {
  const char *m = corpo ? strstr(corpo, "\"meta\"") : NULL;
  char t[16] = "";
  if (n) dst[0] = 0;
  if (!m) return;
  m += 6;
  while (*m == ' ' || *m == ':' || *m == '\n' || *m == '\t' || *m == '\r') m++;
  if (*m != '{') return;
  if (js_texto_raiz_em(m, NULL, "type", t, sizeof t) &&
      (!strcmp(t, "movie") || !strcmp(t, "series")))
    snprintf(dst, n, "%s", t);
}

// Does the sheet already give everything the detail page asks for? Synopsis and, if it is a series, episodes.
// Whoever is complete does not need to ask more sources.
static int metaCompleta(const char *corpo) {
  char tit[160], sin[900], tp[16];
  if (!metaTextos(corpo, tit, sizeof tit, sin, sizeof sin) || !sin[0]) return 0;
  metaTipoProprio(corpo, tp, sizeof tp);
  if (!strcmp(tp, "movie")) return 1;
  return desc_meta_n_episodios(corpo) > 0;
}

// The IMDb that the sheet reveals: imdb_id / imdbId at the root of the "meta", the id itself if it is "tt", or a link imdb.com/title/tt... Empty if there is none.
static void metaImdbDaFicha(const char *corpo, char *dst, size_t n) {
  const char *m = corpo ? strstr(corpo, "\"meta\"") : NULL;
  const char *lk;
  char v[32] = "";
  if (n) dst[0] = 0;
  if (!m || n < 4) return;
  m += 6;
  while (*m == ' ' || *m == ':' || *m == '\n' || *m == '\t' || *m == '\r') m++;
  if (*m == '{') {
    if (!js_texto_raiz_em(m, NULL, "imdb_id", v, sizeof v) || strncmp(v, "tt", 2))
      if (!js_texto_raiz_em(m, NULL, "imdbId", v, sizeof v) || strncmp(v, "tt", 2))
        js_texto_raiz_em(m, NULL, "id", v, sizeof v);
    if (!strncmp(v, "tt", 2) && strlen(v) >= 5) { snprintf(dst, n, "%s", v); return; }
  }
  lk = strstr(corpo, "imdb.com/title/tt");
  if (lk) {
    size_t k = 0;
    lk = strstr(lk, "/tt") + 1;                 // the "tt..." that comes after /title/
    while (lk[k] && lk[k] != '/' && lk[k] != '"' && lk[k] != '?' && k + 1 < n && k < 20) {
      dst[k] = lk[k]; k++;
    }
    dst[k] = 0;
    if (k < 5) dst[0] = 0;
  }
}

// Cinemeta as a complementary source: /meta/<type>/<tt>.json, with the SAME cache key that the old path uses (the usual buscarEps reuses the response if the catalog's sheet does not serve). An uncertain `tipoItem` asks for series and, without a season, movie (desc_meta_tipos).
static char *cinemetaMeta(const char *tipoItem, const char *tt, int *ehFilme) {
  const char *tipos[2];
  int nTipos = desc_meta_tipos(tipoItem, tipos), ti;
  char *corpo = NULL;
  for (ti = 0; ti < nTipos; ti++) {
    char chave[96];
    int ultimo = ti == nTipos - 1;
    free(corpo);
    corpo = NULL;
    desc_meta_chave(chave, sizeof chave, tipos[ti], tt);
    corpo = metaCacheObter(chave);
    if (!corpo) {
      corpo = metaprov_meta(tipos[ti], tt, 10, NULL);   // Nuvio, depois Cinemeta
      if (!corpo) { if (ultimo) break; continue; }
      metaCacheGuardar(chave, corpo);
    }
    if (ehFilme) *ehFilme = strcmp(tipos[ti], "series") != 0;
    if (ultimo || desc_meta_tem_temporadas(corpo)) break;
  }
  if (corpo && !metaValida(corpo)) { free(corpo); corpo = NULL; }
  return corpo;
}

// ARM: see armids.h (the same anime on each site; also used by the sources).

// Is it worth asking ARM about this title? An anime site id, always. "tt", "tmdb:" and "tvdb:" only when the title is anime by the same rule as
// artehero_eh_anime (genre Animacao/Anime AND country Japan): ARM only knows anime, and an ordinary movie would pay a query for nothing.
static int armVale(const CatItem *c, const char *id) {
  if (arm_id_anime(id)) return 1;
  if (!arm_id_conhecido(id)) return 0;
  if (!strstr(c->genero, "Anima") && !strstr(c->genero, "Anime")) return 0;
  return strstr(c->pais, "Jap") != NULL;
}

// The same title in the id space that addon `i` declares it serves, when it is not the item's own: "kitsu:41370" in an addon of "mal:" only becomes "mal:38000"; an anime "tt" in an addon of "kitsu:" only becomes "kitsu:41370" (only if unambiguous). The query is made ONCE per opening (`feito`/`a`), only if some addon needs it; an addon that already serves the item's id does not even get here. 1 with the id in `dst`.
static int armIdParaAddon(int i, const char *tipo, const char *id, ArmIds *a, int *feito,
                          char *dst, size_t n) {
  size_t k;
  // It is only worth querying if the addon declares one of the prefixes that ARM returns: a sources-only addon, a "tt"-only one, or one with no manifest read would never accept it.
  for (k = 0; k < ARM_COLS; k++) {
    snprintf(dst, n, "%s1", arm_prefixo((int)k));
    if (addons_aceita_id(i, tipo, dst) == 1) break;
  }
  if (k == ARM_COLS) return 0;
  if (!*feito) { *feito = 1; arm_consultar(id, tipo, a); }
  for (k = 0; k < ARM_COLS; k++) {
    if (!a->id[k]) continue;
    snprintf(dst, n, "%s%lu", arm_prefixo((int)k), a->id[k]);
    if (!strcmp(dst, id)) continue;
    if (addons_aceita_id(i, tipo, dst) == 1) return 1;
  }
  return 0;
}

// Sheet requested with a TRANSLATED id ("mal:38000" for an item "kitsu:41370"): its video ids ("mal:38000:5") belong to the metadata addon, and cat_id_stream would send them to the SOURCE addons, which speak the item's id. The "id" key of those videos becomes "_id": the episode goes without its own id and cat_id_stream builds the item's ("kitsu:41370:5", or "tt...:T:E"). Returns a new body (or NULL).
static char *armSemIdsDeVideo(const char *corpo, const char *qid) {
  size_t nq = strlen(qid), extra = 0;
  const char *p;
  char *novo, *d;
  for (p = strstr(corpo, "\"id\""); p; p = strstr(p + 4, "\"id\"")) extra++;
  novo = malloc(strlen(corpo) + extra + 1);
  if (!novo) return NULL;
  for (p = corpo, d = novo; *p; ) {
    if (!strncmp(p, "\"id\"", 4)) {
      const char *v = p + 4;
      while (*v == ' ' || *v == ':' || *v == '\t' || *v == '\n' || *v == '\r') v++;
      if (*v == '"' && !strncmp(v + 1, qid, nq) && v[1 + nq] == ':') {
        memcpy(d, "\"_id\"", 5); d += 5; p += 4;
        continue;
      }
    }
    *d++ = *p++;
  }
  *d = 0;
  return novo;
}

// Tries the sheet of addon `i`; keeps it in `mf` if valid. One request, for the declared type (or the item's).
static int tentarFichaDoAddon(MetaFontes *mf, int i, const char *tipoItem, const char *id) {
  const char *cand[3];
  int nc = 0, k;
  char *c = NULL;
  if (tipoItem && tipoItem[0]) cand[nc++] = tipoItem;
  if (!tipoItem || strcmp(tipoItem, "series")) cand[nc++] = "series";
  if (!tipoItem || strcmp(tipoItem, "movie")) cand[nc++] = "movie";
  // The first type that the manifest does not refuse. With nothing declared, the item's.
  for (k = 0; k < nc; k++) if (addons_aceita_id(i, cand[k], id) != 0) break;
  if (k >= nc) return 0;
  c = metaDoAddonT(i, cand[k], id, 8);
  if (!c) return 0;
  if (!metaValida(c)) { free(c); return 0; }
  printf("[desc] ficha do addon %s\n", addons_nome(i));
  fflush(stdout);
  metaFontesAdd(mf, c, addons_nome(i), 0);
  return 1;
}

// Does the title-first catalog apply to this item? Not for a channel, nor with the "Always use Cinemeta" setting. The IMDb id only when the item came from an addon that is not Cinemeta (otherwise the origin ALREADY is Cinemeta and nothing changes).
static int catalogoPrimeiro(const CatItem *c) {
  if (!c || !c->imdb[0] || ehCanal(c->tipo) || ajustes_meta_so_cinemeta()) return 0;
  if (strncmp(c->imdb, "tt", 2)) return 1;
  return addonDaOrigem(c->origem) >= 0;
}

// Resolves the sources in the order above. Returns 1 when the detail page should follow the catalog path: there is an addon's sheet, or (for an id that is not from IMDb) at least Cinemeta's, found through the mapping. 0 = nothing useful; the caller follows the old path (Cinemeta for "tt", nothing for the rest).
static void fichaDe(CatItem *d, const char *corpo, int soVazios);
static void metaPublicarPrimario(const CatItem *orig, const char *corpo, int indice) {
  CatItem *cedo = malloc(sizeof *cedo);
  if (!cedo) return;
  *cedo = *orig;
  completarRaso(cedo, corpo, orig->tipo);
  fichaDe(cedo, corpo, 1);
  indice = epPublicacaoIniciar(indice);
  if (indice >= 0) {
    descCatSinopse(indice, orig->imdb, cedo->sinopse, cedo->titulo);
    descCatBasico(indice, cedo);
  }
  pthread_mutex_unlock(&epPedidoTrava);
  marco("detalhe: ficha primaria publicada antes do complemento");
  free(cedo);
}
typedef struct {
  const CatItem *orig;
  int indice, fil;
  EpPedido *pedido;
  char *corpo;
} EpCine;
static void epPublicarCedo(const CatItem *orig, const char *corpo, int indice) {
  TempsPub tp = {0};
  int brutos = 0, distintos = metaContarEpisodios(corpo, &brutos);
  if (!corpo || !distintos || metaListaDeArquivos(distintos, brutos)) return;
  publicarEpisodiosEx(corpo, indice, orig->titulo, NULL, 0, &tp, 1);
}
static void *epCineBuscar(void *u) {
  EpCine *c = u;
  pthread_once(&epPedidoOnce, epPedidoKeyCriar);
  pthread_setspecific(epPedidoKey, c->pedido);
  char id[64];
  idbase_copiar(c->orig->imdb, id, sizeof id);
  c->corpo = cinemetaMeta(c->orig->tipo, id, &c->fil);
  epPublicarCedo(c->orig, c->corpo, c->indice);
  pthread_setspecific(epPedidoKey, NULL);
  return NULL;
}
static int metaCatalogoResolver(const CatItem *orig, MetaFontes *mf, int indice) {
  char id[64];
  int origem = addonDaOrigem(orig->origem), i, n = addons_n(), extras = 0;
  int ehImdb = !strncmp(orig->imdb, "tt", 2);
  ArmIds arm;
  int armFeito = 0;
  char armAlt[64];
  const char *cid;
  EpCine cedo = { orig, indice, 1, epPedidoAtual(), NULL };
  pthread_t cineFio;
  int paralelo = ehImdb && strcmp(orig->tipo, "movie") &&
                 pthread_create(&cineFio, NULL, epCineBuscar, &cedo) == 0;
  memset(mf, 0, sizeof *mf);
  idbase_copiar(orig->imdb, id, sizeof id);
  // a) quem publicou
  if (origem >= 0) tentarFichaDoAddon(mf, origem, orig->tipo, id);
  if (mf->n && !epPedidoSaiu()) {
    epPublicarCedo(orig, mf->corpo[0], indice);
    indice = epAlvo(indice);
    if (indice >= 0) metaPublicarPrimario(orig, mf->corpo[0], indice);
  }
  // b) other metadata addons, in the user's order
  for (i = 0; i < n && !epPedidoSaiu() && extras < 2 && (!mf->n || !metaCompleta(mf->corpo[0])); i++) {
    int r;
    const char *qid = id;
    if (i == origem) continue;
    r = addons_aceita_id(i, orig->tipo, id);
    // An id that this addon does not serve: ARM says which id of the SAME title it does serve (kitsu -> mal, anidb -> kitsu, tt/tmdb of anime -> kitsu...). For "tt" only when the addon declared that it does not speak IMDb (r == 0) and the title is anime: an ordinary movie does not cost a query.
    if (r != 1 && (!ehImdb || r == 0) && armVale(orig, id) &&
        armIdParaAddon(i, orig->tipo, id, &arm, &armFeito, armAlt, sizeof armAlt)) {
      qid = armAlt;
      r = 1;
      if (epPedidoSaiu()) break;   // the ARM query may have waited up to 8 s
    }
    if (r == 1 || (r == -1 && ehImdb && addons_sondado(i) && addons_fornece(i, ADD_META))) {
      if (tentarFichaDoAddon(mf, i, orig->tipo, qid)) {
        if (qid != id) {
          char *limpo = armSemIdsDeVideo(mf->corpo[mf->n - 1], qid);
          if (limpo) { free(mf->corpo[mf->n - 1]); mf->corpo[mf->n - 1] = limpo; }
        }
        if (mf->n == 1 && !epPedidoSaiu()) {
          int alvo = epAlvo(indice);
          if (alvo >= 0) {
            epPublicarCedo(orig, mf->corpo[0], alvo);
            metaPublicarPrimario(orig, mf->corpo[0], alvo);
          }
        }
        extras++;
      }
    }
  }
  if (paralelo) pthread_join(cineFio, NULL);
  if (epPedidoSaiu()) { free(cedo.corpo); return 0; }
  // The title's IMDb: the id itself, or the one the sheet revealed.
  if (ehImdb) snprintf(mf->tt, sizeof mf->tt, "%s", id);
  else for (i = 0; i < mf->n && !mf->tt[0]; i++) metaImdbDaFicha(mf->corpo[i], mf->tt, sizeof mf->tt);
  // d) with no IMDb in sight the sheet is incomplete: the ARM API (the query from b, if there was one)
  if (!mf->tt[0] && !ehImdb && armVale(orig, id) && (!mf->n || !metaCompleta(mf->corpo[0]))) {
    if (!armFeito) { armFeito = 1; arm_consultar(id, orig->tipo, &arm); }
    snprintf(mf->tt, sizeof mf->tt, "%s", arm.imdb);
  }
  // c) Cinemeta completes whatever is missing (or is the base, if no addon served). "tmdb:" with no IMDb in the sheet: Nuvio's catalog resolves its own id (#555).
  cid = mf->tt[0] ? mf->tt : (!strncmp(id, "tmdb:", 5) ? id : "");
  if (cid[0]) {
    int fil = 1;
    char tp[16] = "";
    char *cm;
    if (mf->n) metaTipoProprio(mf->corpo[0], tp, sizeof tp);
    if (paralelo) { cm = cedo.corpo; fil = cedo.fil; }
    else cm = cinemetaMeta(tp[0] ? tp : orig->tipo, cid, &fil);
    if (cm) {
      printf("[desc] ficha do catalogo Nuvio/Cinemeta (%s)\n", mf->n ? "complemento" : "por mapeamento");
      fflush(stdout);
      metaFontesAdd(mf, cm, "Cinemeta", 1);
      if (mf->n == 1) mf->ehFilme = fil;
    }
  }
  if (!mf->n) return 0;
  // The base's type. The sheet decides; then the item's; last, having episodes.
  { char tp[16];
    metaTipoProprio(mf->corpo[0], tp, sizeof tp);
    if (tp[0]) mf->ehFilme = !strcmp(tp, "movie");
    else if (!strcmp(orig->tipo, "movie")) mf->ehFilme = 1;
    else if (!strcmp(orig->tipo, "series")) mf->ehFilme = 0;
    else mf->ehFilme = !desc_meta_tem_temporadas(mf->corpo[0]);
  }
  // An IMDb id only with Cinemeta as the base does not change the old path.
  if (ehImdb && mf->cine[0]) return 0;
  return 1;
}

// Cast/direction/genres/rating/country from a sheet, only in the fields that `d` still has empty (`soVazios`=1) or all of those the sheet brings (0).
static void fichaDe(CatItem *d, const char *corpo, int soVazios) {
  desc_meta_elenco(corpo, d, soVazios);
  { char lista[160];
    generosDe(corpo, lista, sizeof lista, strcmp(d->tipo, "movie") ? "series" : "movie");
    // The genre the catalog brought ("Programa de TV") is the type's label, not a genre: it only counts as "already has" if it came from a sheet.
    if (lista[0] && (!soVazios || !d->genero[0])) snprintf(d->genero, sizeof d->genero, "%s", lista); }
  if (!soVazios || d->nota <= 0) {
    double nota = js_num(corpo, NULL, "imdbRating", 0.0);
    if (nota > 0.0) {
      int n10 = (int)(nota * 10.0 + 0.5);
      if (n10 > 99) n10 /= 10;
      d->nota = n10;
    }
  }
  if (!soVazios || !d->pais[0]) js_texto(corpo, NULL, "country", d->pais, sizeof d->pais);
}

// The COMPLEMENTARY sources (from the second one on) fill what the base left empty: sheet and synopsis/background/logo (completarRaso also completes a shallow background).
static void completarFicha(CatItem *d, const MetaFontes *mf, const char *tipo) {
  int i;
  for (i = 0; i < mf->n; i++) {
    // The synopsis on its own: completarRaso requires a poster on the sheet (deMeta), and an addon's sheet with no poster still has the description.
    if (!d->sinopse[0]) {
      char tit[160], sin[900];
      if (metaTextos(mf->corpo[i], tit, sizeof tit, sin, sizeof sin) && sin[0])
        snprintf(d->sinopse, sizeof d->sinopse, "%s", sin);
    }
    if (!i) continue;                    // the base was already read by buscarEps
    fichaDe(d, mf->corpo[i], 1);
    completarRaso(d, mf->corpo[i], tipo);
  }
}

// Episodes on the catalog path. The base decides the text; the bigger list of the same IMDb keeps the episodes the addon does not know yet. Merges episode by episode (still, date, duration; only empty ones) only when both lists speak the same id: IMDb.
// Returns 1 when the published episodes come from an addon (TMDB, afterwards, only fills what is missing in them). A FILE list that is kept returns 0: its name is not text worth protecting from translation.
static int episodiosDoCatalogo(int alvoItem, const char *titulo, const char *serie,
                               const MetaFontes *mf, TempsPub *tp) {
  int i, fonte = -1, outro = -1, mesmoId = idbase_e_imdb(serie);
  int nEp[META_FONTES_MAX], arq[META_FONTES_MAX];
  for (i = 0; i < mf->n; i++) {
    int brutos = 0;
    nEp[i] = metaContarEpisodios(mf->corpo[i], &brutos);
    arq[i] = metaListaDeArquivos(nEp[i], brutos);
    if (nEp[i] > 0 && fonte < 0) fonte = i;
  }
  if (fonte < 0) return 0;
  // FILE LIST IN THE BASE (a sources addon that also publishes a catalog): the base decides the sheet's text, but its list only stays when it knows MORE distinct episodes and preserves seasons/coverage. Otherwise the bigger real list wins. Only between lists of the same id space (an IMDb item): "kitsu:1" is a season, and Cinemeta's whole series does not replace it.
  if (arq[fonte] && mesmoId) {
    int melhor = -1;
    for (i = 0; i < mf->n; i++)
      if (i != fonte && !arq[i] && nEp[i] > 0 &&
          (nEp[i] >= nEp[fonte] || !metaArquivosCompativeis(mf->corpo[fonte], mf->corpo[i])) &&
          (melhor < 0 || nEp[i] > nEp[melhor]))
        melhor = i;
    if (melhor >= 0) {
      printf("[desc] %s: %s respondeu uma lista de arquivos com %d episodios; "
             "sem ampliar temporadas/cobertura do catalogo; usando os %d de %s\n", titulo, mf->nome[fonte], nEp[fonte], nEp[melhor],
             mf->nome[melhor]);
      fflush(stdout);
      fonte = melhor;
    }
  }
  // Same id space: Cinemeta's (IMDb) list over an addon's only makes sense when the item is also IMDb. Looks for Cinemeta among ALL the other sources: stopping at the first one with episodes left the list without a complement when another addon was in between.
  for (i = 0; mesmoId && i < mf->n && outro < 0; i++)
    if (i != fonte && nEp[i] > 0 && mf->cine[i]) outro = i;
  // A smaller real list from the addon keeps Cinemeta's pairs and applies the localized text, as episodiosDoAddon does.
  int modo = arq[fonte] ? DESC_MESCLA_TEXTO : DESC_MESCLA_VAZIOS;
  if (outro >= 0 && !arq[fonte] && nEp[outro] > nEp[fonte]) {
    int addon = fonte; fonte = outro; outro = addon;
    modo = DESC_MESCLA_TEXTO;
  }
  // A file list that was kept (it knows more episodes): its name is a file name, so Cinemeta's goes over the top on the episodes both have.
  publicarEpisodiosSubstituir(mf->corpo[fonte], alvoItem, titulo,
                              outro >= 0 ? mf->corpo[outro] : NULL,
                              modo, tp);
  arte_reserva_episodios(serie, mf->corpo[fonte]);
  // A file list is not "the addon's text" (as in episodiosDoAddon): with 1 TMDB would only fill empties and the leftover file names would stay.
  return (!mf->cine[fonte] && !arq[fonte]) ||
         (outro >= 0 && !mf->cine[outro] && !arq[outro]);
}

// Each new title invalidates the previous request. The network in flight may finish and feed the cache, but it neither publishes nor holds the current title.
static int preCede(const char *id) {
  if (!descSessaoAtual()) return 1;
  if (!epPedidoSaiu()) return 0;
  printf("[desc] pedido de %s cedeu ao titulo em cena\n", id);
  fflush(stdout);
  return 1;
}

static void *buscarEps(void *u) {
  EpPedido *pedido = epPedidoAtual();
  int alvoItem = pedido ? pedido->item : epItem;
  const CatItem *orig;
  CatItem base;
  const CatItem *it;
  char *corpo = NULL;
  char serie[64];
  char meuId[64];
  MetaFontes mf;
  int viaCatalogo = 0, solto = 0;
  (void)u;
  memset(&mf, 0, sizeof mf);
  if (!descSessaoVincular(pedido ? pedido->sessao : nv_perfil_sessao_ler())) { epConcluir(); return NULL; }
  if (pedido) base = pedido->base;
  else if (!cat_copiar_item(alvoItem, &base)) { epConcluir(); return NULL; }
  if (!base.imdb[0]) { epConcluir(); return NULL; }
  orig = &base;
  if (preCede(orig->imdb)) { epConcluir(); return NULL; }
  if (!pedido) snprintf(epAlvoId, sizeof epAlvoId, "%s", orig->imdb);
  snprintf(meuId, sizeof meuId, "%s", orig->imdb);
  // Copia sob a trava antes de sair para a rede; nenhum ponteiro de quadro.
  // Live channels use only their publishing addon, with the exact ID/type.
  // Never resolve them through Cinemeta or the movie/series metadata pipeline.
  if (ehCanal(orig->tipo)) {
    int addon = addonDaOrigem(orig->origem);
    char *meta = addon >= 0 ? metaDoAddonT(addon, orig->tipo, orig->imdb, 8) : NULL;
    if (meta && metaValida(meta) && !epPedidoSaiu())
      metaPublicarPrimario(orig, meta, alvoItem);
    free(meta);
    epConcluir(); return NULL;
  }
  // PERSONAL SERVER ITEM: the server is the only source of its page. No
  // Cinemeta, TMDB or addon /meta gets an opaque server id.
  if (jfid_e(orig->imdb)) {
    CatEp *eps = malloc(sizeof(CatEp) * VIDEOS_MAX);
    CatItem ed = base;
    int ne = eps ? servidores_ficha(&ed, eps, VIDEOS_MAX) : -1;
    alvoItem = epPublicacaoIniciar(alvoItem);
    if (ne >= 0 && alvoItem >= 0) {
      descCatAtualizar(cat_atualizar_item, alvoItem, &ed);
      if (ne > 0) descCatEpisodios(alvoItem, eps, ne);
    }
    pthread_mutex_unlock(&epPedidoTrava);
    free(eps);
    epConcluir();
    return NULL;
  }
  // MOVIES GO THROUGH HERE TOO. The /meta/movie brings cast, direction, genres and rating: before, only titles enriched in the catalog had a cast, and the
  // movie page opened without the row. What is series-only (episodes, seasons) is skipped below.
  //
  // Cinemeta only knows IMDb ids. "kitsu:123"/"mal:456" (anime addons) were cut at the ':' and requested as /meta/movie/kitsu.json, and "kitsu"
  // became the cache key of ALL of them, the same leak as #37.
  // CATALOG FIRST (metaCatalogo, logo above): the sheet of the addon that PUBLISHED the item, with Cinemeta only as a complement. Returns 0 when there is
  // nothing useful, then the usual path: Cinemeta for "tt", nothing for the rest.
  if (catalogoPrimeiro(orig)) viaCatalogo = metaCatalogoResolver(orig, &mf, alvoItem);
  if (epPedidoSaiu()) { metaFontesLiberar(&mf); epConcluir(); return NULL; }
  if (!viaCatalogo && strncmp(orig->imdb, "tt", 2) && strncmp(orig->imdb, "tmdb:", 5)) {
    metaFontesLiberar(&mf);
    epConcluir();
    return NULL;
  }
  // AN UNCERTAIN TYPE ("anime" from the AIOMetadata catalog, or any other that is neither movie nor series) DOES NOT BECOME A MOVIE BY DEFAULT: it asks as a series
  // and, with no season at all, as a movie. What the /meta answers decides, and the resolved type is recorded on the item (the page, the extras and TMDB read it
  // from there). See desc_meta_tipos.
  const char *tipos[2];
  int nTipos = desc_meta_tipos(orig->tipo, tipos), ti, ehFilme = 1;
  base = *orig;
  it = &base;
  // idbase_copiar: "kitsu:41370" stays whole (cutting at the first ':' gave "kitsu"); for IMDb it is the same cut as always.
  idbase_copiar(it->imdb, serie, sizeof serie);

  if (viaCatalogo) {
    corpo = strdup(mf.corpo[0]);   // the rest of the thread releases `corpo` as always
    ehFilme = mf.ehFilme;
  } else
  for (ti = 0; ti < nTipos; ti++) {
    char chave[96];
    int ultimo = ti == nTipos - 1;
    // THE CACHE KEY CARRIES THE TYPE. It was only the id, and /meta/movie/tt13293588 and /meta/series/tt13293588 are DIFFERENT titles in Cinemeta: opened once as a
    // movie, the wrong body stayed in the cache and the next opening, now as a series, read "meta from cache" with 0 episodes (log 2043).
    desc_meta_chave(chave, sizeof chave, tipos[ti], serie);
    free(corpo);
    corpo = metaCacheObter(chave);
    marco(corpo ? "episodios: meta do cache" : "episodios: baixando meta");
    if (!corpo) {
      // Casa (2026-12-18): SEASONS FIRST FROM CINEMETA. metaprov_meta waits for catalog.nuvio.tv (up to
      // METAPROV_NUVIO_S) before Cinemeta, and on the Mi Box it took 2-5 s: Report showed its season row after
      // 5.3 s. When Nuvio would be asked, Cinemeta (~0.3 s) goes first and its list is published as provisional
      // (the same path Tomato Metadata already uses); the Nuvio sheet then replaces it, and detail.c keeps the
      // chosen season and fades new tabs in, so nothing jumps. Without Nuvio first, nothing changes.
      char *cine = NULL;
      if (!strcmp(tipos[ti], "series") && !strncmp(serie, "tt", 2) && metaprov_nuvio_primeiro(serie)) {   // Cinemeta knows only tt
        MetaprovCineResult rc;
        cine = metaprov_meta_cinemeta_com(tipos[ti], serie, 10, NULL, NULL, &rc);
        if (cine && desc_meta_tem_temporadas(cine) && !preCede(meuId) && !epPedidoSaiu()) {
          TempsPub tp0 = {0};
          publicarEpisodiosPendentes(cine, alvoItem, it->titulo, &tp0);
          marco("episodios: temporadas do Cinemeta antes do catalogo do Nuvio");
        }
      }
      corpo = metaprov_meta(tipos[ti], serie, 25, NULL);   // Nuvio, depois Cinemeta
      // Casa (2026-12-18): a Nuvio sheet without seasons must not undo the provisional list Cinemeta already published.
      // Casa (2026-12-18): nor one missing a season Cinemeta has. Nuvio's it-IT sheet of Gomorra lacked season 3: the
      // pill vanished for ~8 s and the others slid left until a fuller sheet came back.
      if (cine && desc_meta_tem_temporadas(cine) &&
          (!corpo || !desc_meta_tem_temporadas(corpo) || (metaTemporadas(cine) & ~metaTemporadas(corpo)))) {
        free(corpo); corpo = cine; cine = NULL;
      }
      free(cine);
      if (!corpo) { if (ultimo) break; continue; }
      metaCacheGuardar(chave, corpo);
    }
    ehFilme = strcmp(tipos[ti], "series") != 0;
    if (ultimo || desc_meta_tem_temporadas(corpo)) break;
  }
  if (!corpo || preCede(meuId)) { metaFontesLiberar(&mf); free(corpo); epConcluir(); return NULL; }
  if (nTipos > 1) {
    const char *resolvido = ehFilme ? "movie" : "series";
    printf("[desc] %s: tipo '%s' do catalogo resolvido como '%s' pelo /meta\n",
           it->titulo, orig->tipo, resolvido);
    snprintf(base.tipo, sizeof base.tipo, "%s", resolvido);
    // A TMDB id is only valid with the right type (/movie/94664 and /tv/94664 are different works); the /find below resolves it again by the new type.
    base.tmdb = 0;
  }
  // WHO DECIDES THE TEXT (#176). With "Prefere a ficha do addon de metadados" (ajustes_meta_externo, which no code read) the addon decides; with the app in a
  // language other than English and without TMDB to translate, the localized addon is also the only source that has the text in the person's language.
  // With TMDB on and without the preference, it is TMDB that translates (further below).
  int externo = ajustes_meta_externo();
  int tmdbTraduz = desc_chave_tmdb()[0] && ajustes_tmdb_basico();
  // In the catalog's sheet the text is ALREADY the addon's; the preference has nothing to swap.
  int aplicar = !viaCatalogo && (externo || (idiomaNaoIngles() && !tmdbTraduz));
  int epsDoAddon = 0;
  TempsPub tp = {0};
  if (!ehFilme && viaCatalogo)
    epsDoAddon = episodiosDoCatalogo(alvoItem, it->titulo, serie, &mf, &tp);
  else if (!ehFilme) {
    int nCine = publicarEpisodiosPendentes(corpo, alvoItem, it->titulo, &tp);
    // The season and date of each episode for the still's reserve: when TMDB splits the series into other seasons (One Piece), that is how TMDB's still is found
    // (artereserva.h).
    arte_reserva_episodios(serie, corpo);
    // The dispute is distinct against distinct, both over the WHOLE body: the published nCine stops at VIDEOS_MAX, and against it a list with the same episodes above
    // the ceiling "knew more" only because it was not cut.
    if (nCine >= VIDEOS_MAX) nCine = desc_meta_n_episodios(corpo);
    epsDoAddon = episodiosDoAddon(alvoItem, serie, it->titulo, corpo, nCine, aplicar, &tp);
  }
  // THE WATCHED-EPISODES MAP IS NOT REQUESTED HERE, and this line exists to say why: extras.c ALREADY downloads /shows/<id>/progress/watched when the title opens,
  // and now feeds vistoep from there. A version of this file once requested it again: two identical requests per title, the second overwriting the first with the same data.
  // THE SAME response brings the cast, direction and the list of seasons. Fetching it again for each would be three trips to the same place.
  {
    CatItem edit = *it;
    int manter = (externo || viaCatalogo) ? DESC_MANTER_ELENCO : 0;
    desc_meta_elenco(corpo, &edit, 0);
    // GENRES, RATING AND COUNTRY. They came ONLY from the CATALOG, and Cinemeta's catalog brings none of the three: the meta line was showing the TYPE ("Programa de TV")
    // in place of the genres, with no IMDb badge and no country. The /meta brings all three, and this function already has the response in hand; not reading it was
    // wasting a trip that had already been paid for.
    { char lista[160];
      generosDe(corpo, lista, sizeof lista, ehFilme ? "movie" : "series");
      if (lista[0]) snprintf(edit.genero, sizeof edit.genero, "%s", lista); }
    { double nota = js_num(corpo, NULL, "imdbRating", 0.0);
      // The field comes as "8.1" (string or number); we store it times 10 so it fits in an int without losing the decimal place, as the rest of the catalog already does.
      if (nota > 0.0) {
        int n10 = (int)(nota * 10.0 + 0.5);
        if (n10 > 99) n10 /= 10;      // ja veio multiplicado
        edit.nota = n10;
      } }
    js_texto(corpo, NULL, "country", edit.pais, sizeof edit.pais);
    // Seasons present, without repeats and in order: those of the published list (TempsPub, #372); the body only when nothing was published.
    if (tp.n > 0) {
      edit.nTemporadas = tp.n;
      memcpy(edit.temporadas, tp.t, sizeof(int) * (size_t)tp.n);
    } else
    { const char *v = desc_meta_n_episodios(corpo) ? js_array(corpo, NULL, "videos") : NULL;
      edit.nTemporadas = 0;
      while (v) {
        const char *fv = js_fim(v);
        int t2 = videoTemporada(v, fv);
        if (t2 >= 0) {
          int j, achou = 0;
          for (j = 0; j < edit.nTemporadas; j++)
            if (edit.temporadas[j] == t2) { achou = 1; break; }
          if (!achou && edit.nTemporadas < CAT_TEMP_MAX) edit.temporadas[edit.nTemporadas++] = t2;
        }
        v = js_prox(fv);
      }
      { int i2, j2, tmp;
        for (i2 = 0; i2 < edit.nTemporadas; i2++)
          for (j2 = i2 + 1; j2 < edit.nTemporadas; j2++)
            if (edit.temporadas[j2] > 0 &&
                (edit.temporadas[i2] == 0 || edit.temporadas[j2] < edit.temporadas[i2])) {
              tmp = edit.temporadas[i2];
              edit.temporadas[i2] = edit.temporadas[j2];
              edit.temporadas[j2] = tmp;
            } } }
    completarRaso(&edit, corpo, ehFilme ? "movie" : "series");
    if (viaCatalogo) completarFicha(&edit, &mf, ehFilme ? "movie" : "series");
    // A logo e a ficha basica nao esperam a traducao/fotos opcionais.
    alvoItem = epPublicacaoIniciar(alvoItem);
    if (alvoItem >= 0) {
      descCatSinopse(alvoItem, edit.imdb, edit.sinopse, edit.titulo);
      descCatBasico(alvoItem, &edit);
      marco("detalhe: campos primarios publicados antes dos extras");
    }
    pthread_mutex_unlock(&epPedidoTrava);
    // TITLE, SYNOPSIS AND GENRES FROM THE METADATA ADDON (#176). Only a field the addon filled replaces Cinemeta's; what it does not have stays as it was.
    if (aplicar) {
      char tA[160], sA[900];
      const char *nomeA = "";
      const char *tipoA = ehFilme ? "movie" : "series";
      if (textoDoAddon(tipoA, serie, tA, sizeof tA, sA, sizeof sA, &nomeA)) {
        char *cA = NULL;
        int i3, n3 = addons_n();
        // TMDB IN A LANGUAGE OTHER THAN ENGLISH STILL TRANSLATES OVER IT (#209). The preference is on by default from the factory (and preferExternalMetaAddonDetail=true
        // on the web), and the addon here is the FIRST one that declares "meta": Ultra MAX, Bingecat, which speak English. Locking TMDB left the series in English
        // in an app with a Portuguese TMDB. On the web (metaDetailsScreen.js) TMDB's "Titulo e sinopse" beats any addon's sheet; TMDB being empty (no translation)
        // still leaves the addon's text.
        int tmdbPorCima = tmdbTraduz && idiomaNaoIngles();
        snprintf(edit.titulo, sizeof edit.titulo, "%s", tA);
        if (!tmdbPorCima) manter |= DESC_MANTER_TITULO;
        if (sA[0]) {
          snprintf(edit.sinopse, sizeof edit.sinopse, "%s", sA);
          if (!tmdbPorCima) manter |= DESC_MANTER_SINOPSE;
        }
        // Genres from the same addon (Cinemeta only has them in English).
        for (i3 = 0; i3 < n3 && !cA; i3++) {
          char *c5 = metaDoAddon(i3, tipoA, serie);
          char lista[160];
          if (!c5) continue;
          if (metaTextos(c5, tA, sizeof tA, NULL, 0)) {
            generosDe(c5, lista, sizeof lista, tipoA);
            if (lista[0]) snprintf(edit.genero, sizeof edit.genero, "%s", lista);
            desc_meta_elenco(c5, &edit, 0);
            cA = c5;
          } else free(c5);
        }
        free(cA);
        printf("[desc] %s: texto do addon %s\n", edit.titulo, nomeA);
        fflush(stdout);
      }
    }
    // Publishes text, genres and seasons before the image enrichment.
    edit.epsParciais = 0;
    alvoItem = epPublicacaoIniciar(alvoItem);
    if (alvoItem >= 0) descCatAtualizar(cat_atualizar_item, alvoItem, &edit);
    pthread_mutex_unlock(&epPedidoTrava);
    marco("detalhe: meta basico na tela");
    // THE SHEET IS ON SCREEN: THIS THREAD NO LONGER HOLDS THE NEXT TITLE (R2). What remains (cast photos and the TMDB ratings per season, one trip per season: 20+ on a long
    // series, seconds) ONLY decorates the page. With fioEpVivo held until the very end, opening another title in the middle (a recommendation from the details) left
    // its sheet request stored in pendItem until the whole tail finished: the page open and empty. The tail writes by the id stored in meuId (epAlvoDe), not by the global.
    solto = 1;
    epConcluir();
    { char idBase[24];
      const char *dp;
      snprintf(idBase, sizeof idBase, "%s", it->imdb);
      dp = strchr(idBase, ':');
      if (dp) *(char *)dp = 0;
      // TMDB matches by IMDb. An id from another space ("kitsu:41370") would have no cast of photos, and on purpose it does not use the mapped "tt": Kitsu's entry is
      // ONE season, and the TMDB title/synopsis of the whole series would overwrite its own.
      if (idbase_e_imdb(it->imdb))
        fotosDoElenco(&edit, idBase, !strcmp(it->tipo, "series"), manter);
      else {
        // TVDB / TMDB (addon search result: Ted Lasso from Spotlight arrived as "tvdb:383203", MEASURED on the TCL on 05/10/2026, and came out with no photo and no click
        // on the cast). These ids are of the WHOLE SERIES, so the "tt" that the sheet itself reveals is valid. Kitsu stays out (above).
        char tt[32] = "";
        if (strncmp(it->imdb, "kitsu:", 6)) metaImdbDaFicha(corpo, tt, sizeof tt);
        if (tt[0]) {
          printf("[desc] elenco %s: fotos pelo IMDb da ficha (%s)\n", it->imdb, tt); fflush(stdout);
          // ART FROM THE SAME IMDb: the search item with an outside id only brings the POSTER, and the page opened with it stretched in the background (there was no wide
          // background to swap). metahub builds the URLs from the "tt", as the hero already does (artehero.c).
          if (!edit.backdrop[0] || !strcmp(edit.backdrop, edit.poster)) {
            snprintf(edit.backdrop, sizeof edit.backdrop, "https://images.metahub.space/background/medium/%s/img", tt);
            printf("[desc] %s: fundo pelo IMDb da ficha\n", it->imdb); fflush(stdout);
          }
          if (!edit.logo[0])
            snprintf(edit.logo, sizeof edit.logo, "https://images.metahub.space/logo/medium/%s/img", tt);
          fotosDoElenco(&edit, tt, !strcmp(it->tipo, "series"), manter);
        } else { printf("[desc] elenco %s: id fora do IMDb, sem fotos (meta pedido como %s)\n", it->imdb, serie); fflush(stdout); }
      } }
    // THE TABS ARE NOT FROM THIS TAIL (#372). It runs with fioEpVivo already released: the same title reopened (recycled episode block) publishes another list with other
    // tabs, and republishing the whole `edit` returned the old tabs (T1 with 72 episodes across T1-T3: T2/T3 loaded and hidden). The tabs stay those on the item; the rest
    // (cast, art, text) belongs to this tail.
    alvoItem = epPublicacaoIniciar(alvoItem);
    if (alvoItem >= 0) descCatAtualizar(cat_atualizar_item_sem_abas, alvoItem, &edit);
    pthread_mutex_unlock(&epPedidoTrava);
    printf("[desc] %s: %d atores, dir='%s', %d temporadas\n",
           edit.titulo, edit.nElenco, edit.direcao, edit.nTemporadas);
    fflush(stdout);

    // TMDB episode scores: one request per season, independent of optional
    // title/synopsis translation. Cinemeta's `rating` remains the IMDb score.
    if (!ehFilme && (ajustes_tmdb_basico() || ajustes_nota_episodio(EX_TMDB)) &&
        (idbase_e_imdb(serie) || !strncmp(serie,"tmdb:",5))) {
      const char *chave2 = desc_chave_tmdb();
      long tmdbId = edit.tmdb;
      if (tmdbId<=0 && !strncmp(serie,"tmdb:",5)) tmdbId=strtol(serie+5,NULL,10);
      if (chave2[0] && tmdbId <= 0 && idbase_e_imdb(serie)) {
        char u2[400];
        char *c3;
        snprintf(u2, sizeof u2,
                 "%s/find/%s?api_key=%s&external_source=imdb_id",
                 TMDB, serie, chave2);
        c3 = rede_baixar(u2, 20);
        if (c3) {
          const char *p3 = js_array(c3, NULL, "tv_results");
          if (p3) tmdbId = (long)js_num(p3, js_fim(p3), "id", 0.0);
          free(c3);
        }
      }
      if (chave2[0] && tmdbId > 0 && alvoItem >= 0 && (alvoItem = epAlvo(alvoItem)) >= 0) {
        int neps = cat_n_episodios(alvoItem);
        if (neps > 0) {
          CatEp *tmp = malloc(sizeof(CatEp) * (size_t)neps);
          if (tmp) {
            int preenchidas = 0, i2;
            // Synopsis always (#150). The NAME only in a language other than English (#176): in English Cinemeta's already is TMDB's. With the addon's text in the list, TMDB only
            // fills what was left empty.
            int textosEp = ajustes_tmdb_basico() ? DESC_EPT_SINOPSE | (idiomaNaoIngles() ? DESC_EPT_NOME : 0) |
                           (epsDoAddon ? DESC_EPT_SO_VAZIO : 0) : 0;
            for (i2 = 0; i2 < neps; i2++) {
              const CatEp *e0 = cat_episodio(alvoItem, i2);
              if (e0) tmp[i2] = *e0; else memset(&tmp[i2], 0, sizeof tmp[i2]);
            }
            for (i2 = 0; i2 < neps; i2++) {
              int s = tmp[i2].temporada, j2, jaFoi = 0;
              for (j2 = 0; j2 < i2; j2++)
                if (tmp[j2].temporada == s) { jaFoi = 1; break; }
              if (jaFoi) continue;
              { char u3[400];
                char *c4;
                snprintf(u3, sizeof u3,
                         "%s/tv/%ld/season/%d?api_key=%s&language=%s",
                         TMDB, tmdbId, s, chave2, desc_tmdb_idioma());
                c4 = rede_baixar(u3, 15);
                if (c4) {
                  preenchidas += desc_tmdb_notas_temporada_ex(c4, tmp, neps, s, textosEp);
                  free(c4);
                } }
            }
            { int marcados = 0;
              for (i2 = 0; i2 < neps; i2++)
                if (tmp[i2].tmdbE > 0) {
                  const CatEp *e0 = cat_episodio(alvoItem, i2);
                  tmp[i2].tmdbSerie = tmdbId;
                  if (e0 && (e0->tmdbSerie != tmdbId || e0->tmdbE != tmp[i2].tmdbE)) marcados++;
                }
              if (marcados > 0 && preenchidas == 0) preenchidas = -marcados; }
            alvoItem = epPublicacaoIniciar(alvoItem);
            if (preenchidas != 0 && alvoItem >= 0 &&
                cat_n_episodios(alvoItem) == neps) {
              descCatEpisodios(alvoItem, tmp, neps);
              printf("[desc] %s: nota/sinopse TMDB em %d episodios\n",
                     edit.titulo, preenchidas);
              fflush(stdout);
            }
            pthread_mutex_unlock(&epPedidoTrava);
            free(tmp);
          }
        }
      }
    }
  }

  free(corpo);
  metaFontesLiberar(&mf);
  if (!solto) epConcluir();   // released before: a newer thread may be alive
  return NULL;
}

static void *buscarEpsPedido(void *u) {
  pthread_once(&epPedidoOnce, epPedidoKeyCriar);
  pthread_setspecific(epPedidoKey, u);
  buscarEps(NULL);
  pthread_setspecific(epPedidoKey, NULL);
  free(u);
  return NULL;
}

// REQUEST NOT YET SERVED, when one arrives while a thread is in the air. Before, this was `if (fioEpVivo) return;`: the request was dropped on the floor, and switching
// season while the previous one was loading left the list on the WRONG season forever, with no retry. Keeping the last one (not queuing them all) is the right thing:
// the owner wants the season where he STOPPED, not the ones he passed through.
static int pendItem = -1, pendTemp;

// --- SEE ALL ----------------------------------------------------------------
//
// A list SEPARATE from the home catalog, on purpose: the home keeps 12 per row and that is what the library and search scan. Dumping 200 items of a catalog in there
// would change what those two screens see, because of a browse the owner can close the next second.
#define VT_PASSO 100        // the web's default `skipStep` when the addon does not say

static CatItem  vtItens[VT_MAX];
static int      vtN;
static char     vtBase[NV_ADDON_URL_MAX], vtTipo[8], vtCat[96], vtGenre[96];
static int      vtPagina, vtFim, vtFioVivo, vtErro;
static unsigned vtGeracao;
static NvPerfilSessao vtSessao;
// Non-addon source opened by desc_vertudo_fonte (issue #44): vtProvedor 1 is TMDB, 2 is Trakt; vtFonte is a zeroed copy of the ColSource so that memcmp for "same source"
// is safe (the struct has padding).
static ColSource vtFonte;
static int      vtProvedor;
static pthread_mutex_t vtTrava = PTHREAD_MUTEX_INITIALIZER;

// #366: the filter is a PROJECTION of the list received, never a removal from it. Turning the setting off or unchecking a movie returns the same title, in the addon's order,
// with no other network trip. vtN/skip/limits keep counting the raw list; a page full of watched items must not be mistaken for the end of the catalog.
static int vtVisiveis[VT_MAX], vtNVisiveis;
static int vtProjN = -1, vtProjOcultar;
static unsigned vtProjGeracao, vtProjItens, vtProjRevisao;

// Called under vtTrava. History and progress use the same sources as the poster badge; uncertain types, series and channels never enter the MOVIES filter.
static int vtProjetar(void) {
  int ocultar = ajustes_ocultar_filmes_vistos();
  unsigned itens = cat_revisao_itens();
  if (vtProjN == vtN && vtProjGeracao == vtGeracao &&
      vtProjOcultar == ocultar && (!ocultar || vtProjItens == itens)) return vtNVisiveis;
  vtNVisiveis = 0;
  for (int i = 0; i < vtN; i++)
    if (!ocultar || !desc_filme_visto(&vtItens[i]))
      vtVisiveis[vtNVisiveis++] = i;
  vtProjN = vtN; vtProjGeracao = vtGeracao; vtProjOcultar = ocultar;
  vtProjItens = itens;
  vtProjRevisao++;
  return vtNVisiveis;
}

// A request may go through some pages that were entirely seen in order to find something to show. The ceiling limits that fill-in even when an addon ignores
// skip; duplicates and the raw limits still end the reading.
#define VT_VISTOS_PAGINAS_MAX 3
static int vtPaginaSoDeVistos(int antes, int adicionados, int paginas) {
  return ajustes_ocultar_filmes_vistos() && adicionados > 0 && !vtFim &&
         !vtErro && paginas < VT_VISTOS_PAGINAS_MAX && vtProjetar() == antes;
}

// A TMDB result item (results[], items[], cast[], crew[], parts[]) becomes a CatItem. The id stays "tmdb:<n>"; it is not imdb, and whoever opens it resolves it
// through desc_pedir_titulo_tmdb (vertudo checks the prefix). The type comes from the item's media_type when it exists (combined_credits mixes movie and series);
// without it, the source's default type applies.
static int deMetaTmdb(const char *p, const char *f, const char *tipoPadrao,
                      CatItem *d) {
  char v[512];
  memset(d, 0, sizeof *d);
  long id = (long)js_num(p, f, "id", 0.0);
  if (id <= 0) return 0;
  if (!js_texto(p, f, "title", d->titulo, sizeof d->titulo) &&
      !js_texto(p, f, "name", d->titulo, sizeof d->titulo)) return 0;
  if (!js_texto(p, f, "poster_path", v, sizeof v) || v[0] != '/') return 0;
  snprintf(d->poster, sizeof d->poster, "https://image.tmdb.org/t/p/w342%s", v);
  if (js_texto(p, f, "backdrop_path", v, sizeof v) && v[0] == '/')
    // w1280 and not original: see the calculation in the same stretch in deMeta: 33 MB decoded per art on the TV's weak core.
    snprintf(d->backdrop, sizeof d->backdrop, "https://image.tmdb.org/t/p/w1280%s", v);
  else snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  if (js_texto(p, f, "backdrop_path", v, sizeof v) && v[0] == '/')
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb,
             "https://image.tmdb.org/t/p/w1280%s", v);
  { char mt[12] = "";
    js_texto(p, f, "media_type", mt, sizeof mt);
    snprintf(d->tipo, sizeof d->tipo, "%s",
             !strcmp(mt, "tv") ? "series" : mt[0] ? "movie" : tipoPadrao); }
  snprintf(d->imdb, sizeof d->imdb, "tmdb:%ld", id);
  d->tmdb = id;
  { char dt[16] = "";
    if (!js_texto(p, f, "release_date", dt, sizeof dt))
      js_texto(p, f, "first_air_date", dt, sizeof dt);
    snprintf(d->meta, sizeof d->meta, "%.4s", dt); }
  snprintf(d->genero, sizeof d->genero, "%s", i18n(rotuloTipoSing(d->tipo)));
  d->nota = (int)(js_num(p, f, "vote_average", 0.0) * 10.0 + 0.5);
  js_texto(p, f, "overview", d->sinopse, sizeof d->sinopse);
  return 1;
}

// Trakt list entry ({type, movie:{...}} / {type, show:{...}}). Only an entry with ids.imdb gets in; without it there is no way to resolve the title in any catalog.
// The poster does NOT come in the list response (the web reads entity.images, which only arrives with extended=full; even then not every list brings them), it is
// filled by trakt_enfeitar_lote after the page is parsed.
static int deMetaTrakt(const char *p, const char *f, const char *midia,
                       CatItem *d) {
  char bruto[1400], ids[400], v[64];
  const char *e, *fe;
  int serie;
  memset(d, 0, sizeof *d);
  // The title object sits under "movie" or "show"; the source's media says which, but both are accepted because mixed lists exist. js_bruto returns the raw object,
  // with its keys; the parse happens on that copy.
  serie = !strcasecmp(midia, "TV");
  if (!js_bruto(p, f, serie ? "show" : "movie", bruto, sizeof bruto)) {
    serie = !serie;
    if (!js_bruto(p, f, serie ? "show" : "movie", bruto, sizeof bruto))
      return 0;
  }
  e = bruto; fe = bruto + strlen(bruto);
  if (!js_bruto(e, fe, "ids", ids, sizeof ids) ||
      !js_texto(ids, ids + strlen(ids), "imdb", v, sizeof v) || !v[0])
      return 0;
  snprintf(d->imdb, sizeof d->imdb, "%s", v);
  if (!js_texto(e, fe, "title", d->titulo, sizeof d->titulo) &&
      !js_texto(e, fe, "name", d->titulo, sizeof d->titulo)) return 0;
  { long ano = (long)js_num(e, fe, "year", 0.0);
    if (ano) snprintf(d->meta, sizeof d->meta, "%ld", ano); }
  snprintf(d->tipo, sizeof d->tipo, "%s", serie ? "series" : "movie");
  snprintf(d->genero, sizeof d->genero, "%s", i18n(rotuloTipoSing(d->tipo)));
  return 1;
}

// Translates the site editor's "filters" object into TMDB /discover parameters, with the same key list as applyTmdbDiscoverFilters on the web.
static void tmdbFiltros(char *q, size_t n, const char *filtros, int isTv) {
  const char *fim = filtros ? filtros + strlen(filtros) : NULL;
  static const struct { const char *js, *url; int tipo; /* 0 string, 1 TV string, 2 number */ } M[] = {
    {"withGenres","with_genres",0}, {"withoutGenres","without_genres",0},
    {"voteAverageGte","vote_average.gte",2}, {"voteAverageLte","vote_average.lte",2},
    {"voteCountGte","vote_count.gte",2},
    {"withOriginalLanguage","with_original_language",0},
    {"withOriginCountry","with_origin_country",0},
    {"withKeywords","with_keywords",0}, {"withoutKeywords","without_keywords",0},
    {"withCompanies","with_companies",0}, {"withoutCompanies","without_companies",0},
    {"withNetworks","with_networks",1},
    {"withRuntimeGte","with_runtime.gte",2}, {"withRuntimeLte","with_runtime.lte",2},
  };
  char v[128];
  size_t u;
  if (!filtros || *filtros != '{') return;
  for (u = 0; u < sizeof M / sizeof *M; u++) {
    if (M[u].tipo == 1 && !isTv) continue;
    if (M[u].tipo == 2) {
      double valor = js_num(filtros, fim, M[u].js, -1);
      if (valor >= 0)
        snprintf(q + strlen(q), n - strlen(q), "&%s=%g", M[u].url, valor);
      continue;
    }
    if (js_texto(filtros, fim, M[u].js, v, sizeof v) && v[0])
      snprintf(q + strlen(q), n - strlen(q), "&%s=%s", M[u].url, v);
  }
  if (js_texto(filtros, fim, "releaseDateGte", v, sizeof v) && v[0])
    snprintf(q + strlen(q), n - strlen(q), "&%s.gte=%s",
             isTv ? "first_air_date" : "primary_release_date", v);
  if (js_texto(filtros, fim, "releaseDateLte", v, sizeof v) && v[0])
    snprintf(q + strlen(q), n - strlen(q), "&%s.lte=%s",
             isTv ? "first_air_date" : "primary_release_date", v);
  { long ano = (long)js_num(filtros, fim, "year", 0.0);
    if (ano > 0)
      snprintf(q + strlen(q), n - strlen(q), "&%s=%ld",
               isTv ? "first_air_date_year" : "year", ano); }
  { char sem[128] = "", reg[8] = "";
    v[0] = 0;
    js_texto(filtros, fim, "withWatchProviders", v, sizeof v);
    js_texto(filtros, fim, "withoutWatchProviders", sem, sizeof sem);
    if (v[0] || sem[0]) {
      js_texto(filtros, fim, "watchRegion", reg, sizeof reg);
      snprintf(q + strlen(q), n - strlen(q), "&watch_region=%s", reg[0] ? reg : "US");
    }
    if (v[0])
      snprintf(q + strlen(q), n - strlen(q),
               "&with_watch_providers=%s&with_watch_monetization_types=flatrate|free|ads|rent|buy", v);
    if (sem[0])
      snprintf(q + strlen(q), n - strlen(q), "&without_watch_providers=%s", sem);
  }
}

// Builds the URL of page `pagina` of the TMDB source. Mirrors the web's fetchTmdbSourceItems: COLLECTION, LIST, PERSON/DIRECTOR and discover. Returns the name of
// the items array in the response through `vetor` ("results", "items", "cast", "crew" or "parts") and 0 when the API key is missing.
static const char *tmdbMontarUrl(const ColSource *f, int pagina,
                                 char *url, size_t n) {
  int isTv = !strcasecmp(f->midia, "TV") || !strcasecmp(f->tmdbTipo, "NETWORK");
  const char *mt = isTv ? "tv" : "movie";
  const char *chave = desc_chave_tmdb();
  if (!chave[0]) return NULL;
  if (!strcasecmp(f->tmdbTipo, "COLLECTION") && f->tmdbId > 0) {
    snprintf(url, n, "%s/collection/%ld?api_key=%s&language=%s",
             TMDB, f->tmdbId, chave, desc_tmdb_idioma());
    return "parts";
  }
  if (!strcasecmp(f->tmdbTipo, "LIST") && f->tmdbId > 0) {
    snprintf(url, n, "%s/list/%ld?api_key=%s&language=%s&page=%d",
             TMDB, f->tmdbId, chave, desc_tmdb_idioma(), pagina);
    return "items";
  }
  if ((!strcasecmp(f->tmdbTipo, "PERSON") || !strcasecmp(f->tmdbTipo, "DIRECTOR"))
      && f->tmdbId > 0) {
    snprintf(url, n, "%s/person/%ld/combined_credits?api_key=%s&language=%s",
             TMDB, f->tmdbId, chave, desc_tmdb_idioma());
    return !strcasecmp(f->tmdbTipo, "DIRECTOR") ? "crew" : "cast";
  }
  { char q[1400] = "";
    snprintf(q, sizeof q, "&sort_by=%s",
             f->ordenar[0] ? f->ordenar
                           : isTv ? "first_air_date.desc" : "popularity.desc");
    tmdbFiltros(q, sizeof q, f->filtros, isTv);
    if (!strcasecmp(f->tmdbTipo, "COMPANY") && f->tmdbId > 0)
      snprintf(q + strlen(q), sizeof q - strlen(q), "&with_companies=%ld", f->tmdbId);
    else if (!strcasecmp(f->tmdbTipo, "NETWORK") && f->tmdbId > 0) {
      // Network: same as the web, only what has already come out, and com_status excludes cancelled pilots and productions with no date.
      char hoje[12] = "";
      { time_t t = time(NULL); struct tm tmv;
        if (localtime_r(&t, &tmv))
          snprintf(hoje, sizeof hoje, "%04d-%02d-%02d",
                   tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday); }
      snprintf(q + strlen(q), sizeof q - strlen(q),
               "&with_networks=%ld&first_air_date.lte=%s&with_status=0|3|4",
               f->tmdbId, hoje[0] ? hoje : "9999-12-31");
    } else if (f->tmdbId > 0)
      snprintf(q + strlen(q), sizeof q - strlen(q), "&%s=%ld",
               isTv ? "with_networks" : "with_companies", f->tmdbId);
    snprintf(url, n, "%s/discover/%s?api_key=%s&language=%s&page=%d%s",
             TMDB, mt, chave, desc_tmdb_idioma(), pagina, q);
    return "results";
  }
}

// The Vitrine (showcase) has several sources at the same time; the tab loader below keeps its single list. Only the page's ids are stored here: 72 KiB at the ceiling,
// instead of another vector of a thousand CatItems per thread.
typedef struct {
  char imdb[sizeof(((CatItem *)0)->imdb)];
  char tipo[sizeof(((CatItem *)0)->tipo)];
} ColecaoId;

static const char *colecaoTextoFim(const char *p, const char *fim) {
  for (p++; p < fim; p++) {
    if (*p == '"') return p + 1;
    if (*p == '\\') { if (p + 1 >= fim) return NULL; p++; }
  }
  return NULL;
}

static int colecaoArray(const char *corpo, const char *chave, const char **primeiro) {
  const char *p = corpo, *fim, *fimArray;
  if (!corpo) return 0;
  while (*p && (unsigned char)*p <= ' ') p++;
  fim = js_fim(p);
  if (!fim || fim <= p) return 0;
  if (chave) {
    if (*p != '{' || fim[-1] != '}') return 0;
    // Only the root field; do not confuse nested arrays or text with the page. Skipping values without copying accepts [] with any whitespace.
    p++;
    for (;;) {
      const char *nome, *depois;
      while (p < fim && ((unsigned char)*p <= ' ' || *p == ',')) p++;
      if (p >= fim || *p != '"') return 0;
      nome = p + 1; depois = colecaoTextoFim(p, fim);
      if (!depois) return 0;
      p = depois;
      while (p < fim && (unsigned char)*p <= ' ') p++;
      if (p >= fim || *p++ != ':') return 0;
      while (p < fim && (unsigned char)*p <= ' ') p++;
      if ((size_t)(depois - nome - 1) == strlen(chave) &&
          !memcmp(nome, chave, (size_t)(depois - nome - 1))) break;
      if (p >= fim) return 0;
      if (*p == '"') p = colecaoTextoFim(p, fim);
      else if (*p == '[' || *p == '{') p = js_fim(p);
      else while (p < fim && *p != ',' && *p != '}') p++;
      if (!p || p >= fim) return 0;
    }
  }
  if (p >= fim || *p != '[') return 0;
  fimArray = js_fim(p);
  if (!fimArray || fimArray > fim || fimArray <= p || fimArray[-1] != ']') return 0;
  p++;
  while (p < fimArray && (unsigned char)*p <= ' ') p++;
  if (*p == ']') { *primeiro = NULL; return 1; }
  if (*p != '{' && *p != '"') return 0;
  *primeiro = p;
  return 1;
}

// Collection diagnostics deliberately omit the addon base/query and response body.
static const char *colecaoLogCampo(const char *s) {
  return s && !strstr(s, "://") ? s : "<redacted>";
}
static void colecaoLog(const char *nome, const char *base, const char *tipo, const char *id,
                        const char *genre, int skip, int status, int itens,
                        const char *motivo) {
  char aba[128] = "";
  if (nome && *nome) snprintf(aba, sizeof aba, "%s", nome);
  else {
    pthread_mutex_lock(&nomeCatTrava);
    for (int i = 0; i < nNomeCat; i++)
      if (nomeCatBase(i, base) && !strcmp(nomeCat[i].tipo, tipo) && !strcmp(nomeCat[i].id, id)) {
        snprintf(aba, sizeof aba, "%s", nomeCat[i].nome); break;
      }
    pthread_mutex_unlock(&nomeCatTrava);
  }
  printf("[colecao] aba=%.127s catalogo=%.7s/%.95s extra=genre:%.95s,skip:%d rc=%d itens=%d motivo=%s\n",
         colecaoLogCampo(aba[0] ? aba : id), colecaoLogCampo(tipo),
         colecaoLogCampo(id), colecaoLogCampo(genre), skip, status, itens, motivo);
  fflush(stdout);
}
static char *colecaoBaixar(const char *url, int *status) {
  char *corpo = rede_baixar_st(url, 10, NULL, status);
  if (*status < 200 || *status >= 300) { free(corpo); return NULL; }
  return corpo;
}

static int colecaoTeto(const char *id) {
  return strstr(id, "top100") ? 100 : strstr(id, "top250") ? 250 :
         strstr(id, "top10") ? 10 : VT_MAX;
}

static int colecaoTipo(const ColSource *fonte, const CatItem *item) {
  const char *tipo = fonte->prov[0] ?
    (!strcasecmp(fonte->midia, "TV") ? "series" : "movie") : fonte->type;
  if (!strcmp(tipo, item->tipo)) return 1;
  if (!strcmp(tipo, "tv")) tipo = "series";
  return (strcmp(tipo, "movie") && strcmp(tipo, "series")) || !strcmp(tipo, item->tipo);
}

int desc_colecao_inicial(const ColSource *fonte, const char *base,
                         NvPerfilSessao sessao, CatItem *itens, int limite,
                         DescColecaoResultado *resultado) {
  DescColecaoResultado r = {0};
  ColSource f;
  ColecaoId *ids;
  CatItem item;
  char origem[NV_ADDON_URL_MAX], url[NV_ADDON_PEDIDO_MAX];
  int prov, nIds = 0, total = 0, prefixoVistos = 0, visiveis = 0;
  int ocultar, pagina, skip = 0, teto;
  if (resultado) *resultado = r;
  if (!fonte || !itens || !resultado || limite < 1 || limite > 20 ||
      !descSessaoVincular(sessao)) return 0;
  f = *fonte;
  prov = !f.prov[0] ? 0 : !strcmp(f.prov, "tmdb") ? 1 :
         !strcmp(f.prov, "trakt") ? 2 : -1;
  r.pagina = prov ? 1 : 0;
  snprintf(origem, sizeof origem, "%s", base ? base : f.base);
  if (prov < 0 || (!prov && (!origem[0] || !f.type[0] || !f.catId[0] ||
                            strlen(base ? base : f.base) >= sizeof origem))) {
    r.erro = 1; *resultado = r; return nv_perfil_sessao_atual(sessao);
  }
  ids = calloc(VT_MAX, sizeof *ids);
  if (!ids) { r.erro = 1; *resultado = r; return nv_perfil_sessao_atual(sessao); }
  teto = colecaoTeto(f.catId);
  if (!nv_perfil_sessao_travar(sessao)) { free(ids); return 0; }
  ocultar = ajustes_ocultar_filmes_vistos();
  nv_perfil_sessao_destravar();

  for (pagina = 1; pagina <= VT_VISTOS_PAGINAS_MAX; pagina++) {
    char *corpo = NULL, cabChave[160];
    const char *vetor = "metas", *p = NULL;
    const char *cab[] = { "trakt-api-version: 2", NULL, NULL };
    int raw = 0, aceitos = 0, novos = 0, fim = 0, pronta = 1, status = 0;
    // Freezes the URL/key/language while the profile is still the owner's. The lock ends before any HTTP, including the Trakt query.
    if (!nv_perfil_sessao_travar(sessao)) { free(ids); return 0; }
    if (prov == 1) {
      vetor = tmdbMontarUrl(&f, pagina, url, sizeof url);
      pronta = vetor && strlen(url) < sizeof url - 1;
    } else if (prov == 2) {
      const char *cli = nuvem_trakt_cliente();
      int w = snprintf(cabChave, sizeof cabChave, "trakt-api-key: %s", cli);
      cab[1] = cabChave;
      vetor = NULL;
      pronta = cli[0] && w >= 0 && (size_t)w < sizeof cabChave;
      w = snprintf(url, sizeof url,
        "https://api.trakt.tv/lists/%ld/items/%s?page=%d&limit=40&sort_by=%s&sort_how=%s",
        f.traktLista, !strcasecmp(f.midia, "TV") ? "show" : "movie", pagina,
        f.ordenar[0] ? f.ordenar : "rank", f.ordem[0] ? f.ordem : "asc");
      pronta = pronta && w >= 0 && (size_t)w < sizeof url;
    } else {
      char encoded[sizeof f.genre * 3 + 1], extra[340] = "";
      int z = 0, w;
      for (const unsigned char *c = (const unsigned char *)f.genre; *c; c++) {
        if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
            (*c >= '0' && *c <= '9') || *c == '-' || *c == '_') encoded[z++] = *c;
        else { snprintf(encoded + z, 4, "%%%02X", *c); z += 3; }
      }
      encoded[z] = 0;
      if (encoded[0]) snprintf(extra, sizeof extra, "genre=%s&skip=%d", encoded, skip);
      else if (skip) snprintf(extra, sizeof extra, "skip=%d", skip);
      w = catalogoUrl(url, sizeof url, origem, f.type, f.catId, extra);
      pronta = !addons_base_desligada(origem) && descPedidoCoube(origem, w, sizeof url);
    }
    nv_perfil_sessao_destravar();
    if (!pronta) {
      if (!prov) colecaoLog(f.title, origem, f.type, f.catId, f.genre, skip, 0, 0, "request_unavailable");
      r.erro = 1; break;
    }
    if (!descSessaoAtual()) { free(ids); return 0; }
    corpo = !prov ? colecaoBaixar(url, &status) :
            prov == 2 ? rede_baixar_com(url, 12, cab) : rede_baixar(url, 12);
    if (!descSessaoAtual()) { free(corpo); free(ids); return 0; }
    if (!colecaoArray(corpo, vetor, &p)) {
      if (!prov) colecaoLog(f.title, origem, f.type, f.catId, f.genre, skip, status, 0,
                             corpo ? "invalid_metas" : "http_or_transport");
      free(corpo); r.erro = 1; break;
    }
    if (prov == 1) {
      fim = !strcasecmp(f.tmdbTipo, "COLLECTION") || !strcasecmp(f.tmdbTipo, "PERSON") ||
            !strcasecmp(f.tmdbTipo, "DIRECTOR");
      if (!fim) {
        long tp = (long)js_num(corpo, NULL, "total_pages", 0);
        long pg = (long)js_num(corpo, NULL, "page", pagina);
        fim = !tp || pg >= tp;
      }
    }
    for (; p && (!prov || aceitos < 48); p = js_prox(js_fim(p))) {
      const char *fimItem = js_fim(p);
      int ok, visto, repetido = 0;
      raw++;
      if (total >= teto) continue;
      if (*p != '{') continue;
      if (!nv_perfil_sessao_travar(sessao)) { free(corpo); free(ids); return 0; }
      if (prov == 1 && !strcasecmp(f.tmdbTipo, "DIRECTOR")) {
        char trabalho[48] = "";
        js_texto(p, fimItem, "job", trabalho, sizeof trabalho);
        if (strcasecmp(trabalho, "director")) { nv_perfil_sessao_destravar(); continue; }
      }
      ok = prov == 1 ? deMetaTmdb(p, fimItem, !strcasecmp(f.midia, "TV") ? "series" : "movie", &item) :
           prov == 2 ? deMetaTrakt(p, fimItem, f.midia, &item) : deMeta(p, fimItem, f.type, &item);
      if (!ok || !colecaoTipo(&f, &item)) { nv_perfil_sessao_destravar(); continue; }
      if (descOcultaNaoLancado(&item)) { novos++; nv_perfil_sessao_destravar(); continue; }
      if (!prov) origemDaBase(origem, item.origem, sizeof item.origem);
      visto = desc_filme_visto(&item);
      nv_perfil_sessao_destravar();
      aceitos++;
      for (int j = 0; item.imdb[0] && j < nIds; j++)
        if (!strcmp(ids[j].imdb, item.imdb) && !strcmp(ids[j].tipo, item.tipo)) { repetido = 1; break; }
      if (repetido) continue;
      if (item.imdb[0] && nIds < VT_MAX) {
        snprintf(ids[nIds].imdb, sizeof ids[nIds].imdb, "%s", item.imdb);
        snprintf(ids[nIds++].tipo, sizeof ids[0].tipo, "%s", item.tipo);
      }
      total++; novos++;
      if (!visto) visiveis++;
      if (r.n < limite) {
        itens[r.n++] = item;
        prefixoVistos += visto;
      } else if (prefixoVistos && !visto && r.extraN < limite) itens[limite + r.extraN++] = item;
    }
    if (!prov) colecaoLog(f.title, origem, f.type, f.catId, f.genre, skip, status, aceitos,
                           !raw ? "empty_page" : !novos ? "no_new_items" : "ok");
    free(corpo);
    if (prov == 2 && raw < 40) fim = 1;
    r.mais = raw > 0 && novos > 0 && total < teto && !fim;
    r.pagina = prov ? pagina + (r.mais ? 1 : 0) : skip + raw;
    if (!raw || !novos || total >= teto || fim || !ocultar || visiveis) break;
    skip += raw;
  }
  free(ids);
  if (r.erro) r.mais = 0;
  if (!descSessaoAtual()) return 0;
  if (prov == 2) {
    // Only the two windows that will be shown need art. The helper uses the same session request and its own decoration threads/buffers.
    if (r.n) r.n = descEnfeitar(itens, r.n);
    if (!descSessaoAtual()) return 0;
    if (r.extraN) r.extraN = descEnfeitar(itens + limite, r.extraN);
  }
  if (!nv_perfil_sessao_travar(sessao)) return 0;
  *resultado = r;
  nv_perfil_sessao_destravar();
  return 1;
}

static void *fioVerTudo(void *u) {
  (void)u;
  unsigned geracaoPaginas = 0;
  int paginas = 0;
  for (;;) {
  char url[NV_ADDON_PEDIDO_MAX], base[NV_ADDON_URL_MAX], type[8], id[96], genre[96], encoded[290], *corpo;
  int raw=0, ocultos=0, skip, cap, prov, antes, status=0;unsigned generation;
  ColSource fonte;
  pthread_mutex_lock(&vtTrava);
  skip=vtPagina;generation=vtGeracao;prov=vtProvedor;
  if (geracaoPaginas != generation) { geracaoPaginas = generation; paginas = 0; }
  paginas++;
  antes = vtProjetar();
  NvPerfilSessao sessao = vtSessao;
  memset(&fonte,0,sizeof fonte);fonte=vtFonte;
  snprintf(base,sizeof base,"%s",vtBase);snprintf(type,sizeof type,"%s",vtTipo);
  snprintf(id,sizeof id,"%s",vtCat);snprintf(genre,sizeof genre,"%s",vtGenre);
  pthread_mutex_unlock(&vtTrava);
  if (!descSessaoVincular(sessao)) {
    pthread_mutex_lock(&vtTrava); vtFioVivo = 0; pthread_mutex_unlock(&vtTrava); return NULL;
  }

  // NON-ADDON SOURCE (issue #44): a site collection folder whose content comes from TMDB or Trakt, not from an addon catalog. vtPagina here is the page NUMBER (starts at 1),
  // not the item skip.
  if (prov) {
    CatItem *lote=malloc(sizeof *lote*48); int nl=0, semMais=0, ok=0;
    if(!lote){pthread_mutex_lock(&vtTrava);vtErro=1;vtFioVivo=0;pthread_mutex_unlock(&vtTrava);return NULL;}
    corpo=NULL;
    if (prov==1) {
      const char *vetor=tmdbMontarUrl(&fonte,skip,url,sizeof url);
      if (vetor) corpo=rede_baixar(url,12);
      if (corpo) {
        const char *padrao=!strcasecmp(fonte.midia,"TV")?"series":"movie";
        const char *p=js_array(corpo,NULL,vetor);
        for(;p&&nl<48;p=js_prox(js_fim(p))) {
          const char *f=js_fim(p);raw++;
          // DIRECTOR: the response is the whole crew[] and only those with job=Director get in, the web filters the same way.
          if (!strcasecmp(fonte.tmdbTipo,"DIRECTOR")) {
            char job[48]="";
            js_texto(p,f,"job",job,sizeof job);
            if (strcasecmp(job,"director")) continue;
          }
          if (deMetaTmdb(p,f,padrao,&lote[nl]) && colecaoTipo(&fonte, &lote[nl])) {
            if (descOcultaNaoLancado(&lote[nl])) ocultos++; else nl++;
          }
        }
        if (!strcasecmp(fonte.tmdbTipo,"COLLECTION")||
            !strcasecmp(fonte.tmdbTipo,"PERSON")||
            !strcasecmp(fonte.tmdbTipo,"DIRECTOR")) semMais=1;
        else {
          long tp=(long)js_num(corpo,NULL,"total_pages",0);
          long pg=(long)js_num(corpo,NULL,"page",skip);
          if (!tp||pg>=tp||(!nl&&!ocultos)) semMais=1;
        }
        ok=1;
      }
    } else {
      // Public Trakt list: it only needs the app's client id, not the person's token (the web does the same: buildTraktHeaders).
      const char *cli=nuvem_trakt_cliente();
      if (cli[0]) {
        char chave[160];
        const char *cab[]={"trakt-api-version: 2",NULL,NULL};
        snprintf(chave,sizeof chave,"trakt-api-key: %s",cli);
        cab[1]=chave;
        snprintf(url,sizeof url,
          "https://api.trakt.tv/lists/%ld/items/%s?page=%d&limit=40&sort_by=%s&sort_how=%s",
          fonte.traktLista,!strcasecmp(fonte.midia,"TV")?"show":"movie",
          skip,fonte.ordenar[0]?fonte.ordenar:"rank",
          fonte.ordem[0]?fonte.ordem:"asc");
        corpo=rede_baixar_com(url,12,cab);
        if (corpo) {
          const char *p=*corpo=='['?js_raiz_array(corpo):NULL;
          for(;p&&nl<48;p=js_prox(js_fim(p))) {
            const char *f=js_fim(p);raw++;
            if (deMetaTrakt(p,f,fonte.midia,&lote[nl]) && colecaoTipo(&fonte, &lote[nl])) {
              if (descOcultaNaoLancado(&lote[nl])) ocultos++; else nl++;
            }
          }
          // rede_baixar does not return headers; fewer than a full page is the end of the list (the web reads X-Pagination-Page-Count, same effect).
          if (raw<40) semMais=1;
          ok=1;
        }
      }
    }
    free(corpo);
    // Trakt items arrive without a poster: the whole batch gets its art from Cinemeta at once, as the "Continue Watching" row already does.
    if (prov==2&&nl) descEnfeitar(lote,nl);
    pthread_mutex_lock(&vtTrava);
    if(generation!=vtGeracao || !descSessaoAtual()){pthread_mutex_unlock(&vtTrava);free(lote);continue;}
    int seguir = 0;
    { int added=ocultos;   // a page of only future items does not end the pagination
      for(int i=0;i<nl&&vtN<colecaoTeto(fonte.catId);i++){
        int dup=0;
        for(int j=0;j<vtN;j++)
          if(lote[i].imdb[0]&&!strcmp(vtItens[j].imdb,lote[i].imdb)
             &&!strcmp(vtItens[j].tipo,lote[i].tipo)){dup=1;break;}
        if(!dup){vtItens[vtN++]=lote[i];added++;}
      }
      vtErro=!ok;
      if(ok){if(semMais||!added||vtN>=colecaoTeto(fonte.catId))vtFim=1;else vtPagina=skip+1;}
      seguir = vtPaginaSoDeVistos(antes, added, paginas);
      if (!seguir) vtFioVivo=0; }
    pthread_mutex_unlock(&vtTrava);
    free(lote);
    if (seguir) continue;
    return NULL;
  }

  int z=0;
  for(const unsigned char *c=(const unsigned char *)genre;*c&&z<(int)sizeof encoded-4;c++) {
    if((*c>='a'&&*c<='z')||(*c>='A'&&*c<='Z')||(*c>='0'&&*c<='9')||*c=='-'||*c=='_')encoded[z++]=*c;
    else {snprintf(encoded+z,4,"%%%02X",*c);z+=3;}
  }encoded[z]=0;
  { int w; char extra[340] = "";
  if(genre[0])snprintf(extra,sizeof extra,"genre=%s&skip=%d",encoded,skip);
  else if(skip)snprintf(extra,sizeof extra,"skip=%d",skip);
  w=catalogoUrl(url,sizeof url,base,type,id,extra);
  corpo=(!addons_base_desligada(base)&&descPedidoCoube(base,w,sizeof url))?colecaoBaixar(url,&status):NULL; }
  cap=colecaoTeto(id);
  pthread_mutex_lock(&vtTrava);
  if(generation!=vtGeracao || !descSessaoAtual()){pthread_mutex_unlock(&vtTrava);free(corpo);continue;}
  pthread_mutex_unlock(&vtTrava);
  const char *first=corpo?js_array(corpo,NULL,"metas"):NULL;
  int valid=corpo&&strstr(corpo,"\"metas\"");
  int added=0;
  snprintf(fonte.type, sizeof fonte.type, "%s", type);
  fonte.prov[0] = 0;
  for(const char *p=first;p;p=js_prox(js_fim(p))) {
    const char *f=js_fim(p);raw++;
    CatItem it;
    if (deMeta(p, f, type, &it) && colecaoTipo(&fonte, &it)) {
      // A hidden item still counts as "page with news": otherwise a page of only future items would end the catalog's pagination.
      if (descOcultaNaoLancado(&it)) { added++; continue; }
      origemDaBase(base, it.origem, sizeof it.origem);
      it.ranking = skip + raw;
      pthread_mutex_lock(&vtTrava);
      int duplicate=0;
      for(int i=0;i<vtN;i++)if(it.imdb[0]&&!strcmp(vtItens[i].imdb,it.imdb)&&!strcmp(vtItens[i].tipo,it.tipo)){duplicate=1;break;}
      if(generation==vtGeracao&&descSessaoAtual()&&vtN<cap&&!duplicate){vtItens[vtN++]=it;added++;}
      pthread_mutex_unlock(&vtTrava);
    }
  }
  colecaoLog("", base, type, id, genre, skip, status, added,
             !corpo ? "http_or_transport" : !valid ? "invalid_metas" :
             !raw ? "empty_page" : !added ? "no_new_items" : "ok");
  free(corpo);
  pthread_mutex_lock(&vtTrava);
  if(generation!=vtGeracao || !descSessaoAtual()){pthread_mutex_unlock(&vtTrava);continue;}
  vtErro=!valid;
  // Skip uses the quantity received, not 100 assumed. Many addons deliver 20/50 per page. A repetition with no new ids also ends the pagination.
  if(valid){vtPagina+=raw;if(!raw||!added||vtN>=cap)vtFim=1;}
  int seguir = vtPaginaSoDeVistos(antes, added, paginas);
  if (!seguir) vtFioVivo=0;
  pthread_mutex_unlock(&vtTrava);
  if (seguir) continue;
  return NULL;
  }
}

static void vtDisparar(void) {
  pthread_t t;
  pthread_attr_t at;
  pthread_mutex_lock(&vtTrava);
  if (vtFioVivo || vtFim || (!vtBase[0] && !vtProvedor)) {pthread_mutex_unlock(&vtTrava);return;}
  vtFioVivo = 1;
  vtSessao = nv_perfil_sessao_ler();
  vtErro=0;
  // fioVerTudo stacks large buffers; on macOS the pthread default stack overflows (collections.sh: Bus error in ___chkstk_darwin).
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 2u * 1024u * 1024u);
  if (pthread_create(&t, &at, fioVerTudo, NULL) != 0) vtFioVivo = 0;
  else pthread_detach(t);
  pthread_attr_destroy(&at);
  pthread_mutex_unlock(&vtTrava);
}

void desc_vertudo_abrir(const char *base, const char *tipo, const char *catId) {
  desc_vertudo_filtro(base,tipo,catId,"");
}
void desc_vertudo_filtro(const char *base, const char *tipo, const char *catId,const char *genre) {
  desc_vertudo_filtro_desde(base, tipo, catId, genre, 0);
}
void desc_vertudo_filtro_desde(const char *base, const char *tipo, const char *catId, const char *genre, int pagina) {
  if (!base || !tipo || !catId) return;
  pthread_mutex_lock(&vtTrava);
  // The same catalog that is already open: keeps what was already read instead of starting from zero (the owner may have gone back and entered again).
  if (!vtProvedor && !strcmp(vtBase, base) && !strcmp(vtTipo, tipo) && !strcmp(vtCat, catId)
      && !strcmp(vtGenre,genre?genre:"") && vtN > 0) {
    // Reopening is an explicit request: if the previous limited batch only had watched items, it lets the search continue through more pages without an endless automatic cycle.
    int preencher = ajustes_ocultar_filmes_vistos() && !vtProjetar() && !vtFim && !vtErro;
    pthread_mutex_unlock(&vtTrava);
    if (preencher) vtDisparar();
    return;
  }
  snprintf(vtBase, sizeof vtBase, "%s", base);
  snprintf(vtTipo, sizeof vtTipo, "%s", tipo);
  snprintf(vtCat,  sizeof vtCat,  "%s", catId);
  snprintf(vtGenre,sizeof vtGenre,"%s",genre?genre:"");
  vtProvedor=0;
  vtN = 0; vtPagina = pagina; vtFim = 0;vtErro=0;vtGeracao++;
  pthread_mutex_unlock(&vtTrava);
  vtDisparar();
}

// Opens a non-addon source of a collection folder (issue #44): "tmdb" or "trakt". Same protocol as the addon catalog: new generation, memory kept between openings of the
// same source; only who answers changes.
void desc_vertudo_fonte(const ColSource *s) {
  desc_vertudo_fonte_desde(s, 1);
}
void desc_vertudo_fonte_desde(const ColSource *s, int pagina) {
  ColSource copia;
  if (!s || !s->prov[0]) return;
  memset(&copia, 0, sizeof copia); copia = *s;
  pthread_mutex_lock(&vtTrava);
  if (vtProvedor && !memcmp(&vtFonte, &copia, sizeof copia) && vtN > 0) {
    int preencher = ajustes_ocultar_filmes_vistos() && !vtProjetar() && !vtFim && !vtErro;
    pthread_mutex_unlock(&vtTrava);
    if (preencher) vtDisparar();
    return;
  }
  vtFonte = copia;
  vtProvedor = !strcmp(s->prov, "trakt") ? 2 : 1;
  vtBase[0] = 0;
  vtN = 0; vtPagina = pagina; vtFim = 0; vtErro = 0; vtGeracao++;
  pthread_mutex_unlock(&vtTrava);
  vtDisparar();
}

int desc_vertudo_pagina(void) { pthread_mutex_lock(&vtTrava); int p=vtPagina; pthread_mutex_unlock(&vtTrava); return p; }
void desc_vertudo_mais(void) { vtDisparar(); }
int  desc_vertudo_n(void) { pthread_mutex_lock(&vtTrava);int n=vtProjetar();pthread_mutex_unlock(&vtTrava);return n; }
int  desc_vertudo_n_bruto(void) { pthread_mutex_lock(&vtTrava);int n=vtN;pthread_mutex_unlock(&vtTrava);return n; }
unsigned desc_vertudo_revisao(void) { pthread_mutex_lock(&vtTrava);vtProjetar();unsigned r=vtProjRevisao;pthread_mutex_unlock(&vtTrava);return r; }
int  desc_vertudo_carregando(void) { pthread_mutex_lock(&vtTrava);int n=vtFioVivo;pthread_mutex_unlock(&vtTrava);return n; }
int  desc_vertudo_fim(void) { pthread_mutex_lock(&vtTrava);int n=vtFim;pthread_mutex_unlock(&vtTrava);return n; }
int  desc_vertudo_erro(void) { pthread_mutex_lock(&vtTrava);int n=vtErro;pthread_mutex_unlock(&vtTrava);return n; }
void desc_vertudo_fechar(void) { /* keeps what was read; see desc_vertudo_abrir */ }

int desc_vertudo_item(int i, CatItem *dst) {
  int ok = 0;
  pthread_mutex_lock(&vtTrava);
  int n = vtProjetar();
  if (dst && i >= 0 && i < n) { memcpy(dst, &vtItens[vtVisiveis[i]], sizeof *dst); ok = 1; }
  pthread_mutex_unlock(&vtTrava);
  return ok;
}

int desc_vertudo_item_bruto(int i, CatItem *dst) {
  int ok = 0;
  pthread_mutex_lock(&vtTrava);
  if (dst && i >= 0 && i < vtN) { memcpy(dst, &vtItens[i], sizeof *dst); ok = 1; }
  pthread_mutex_unlock(&vtTrava);
  return ok;
}

void desc_episodios(int indiceItem, int temporada) {
  pthread_mutex_lock(&epPedidoTrava);
  CatItem identidade;
  int mesmo = fioEpVivo && cat_copiar_item(indiceItem, &identidade) &&
              !strcmp(epPedidoId, identidade.imdb);
  pthread_mutex_unlock(&epPedidoTrava);
  if (mesmo) return;
  // An early list stays visible, but it has to resume the merge.
  CatItem atual;
  if (!cat_copiar_item(indiceItem, &atual)) return;
  if (cat_n_episodios(indiceItem) > 0 && !atual.epsParciais) return;
  EpPedido *p = calloc(1, sizeof *p);
  if (!p) return;
  p->item = indiceItem;
  if (!cat_copiar_item(indiceItem, &p->base)) { free(p); return; }
  snprintf(p->id, sizeof p->id, "%s", p->base.imdb);
  pthread_mutex_lock(&epPedidoTrava);
  p->geracao = ++epGeracao;
  p->sessao = nv_perfil_sessao_ler();
  snprintf(epPedidoId, sizeof epPedidoId, "%s", p->id);
  epItem = indiceItem; epTemp = temporada;
  fioEpVivo = 1;
  pthread_mutex_unlock(&epPedidoTrava);
  if (pthread_create(&fioEp, NULL, buscarEpsPedido, p) != 0) {
    pthread_mutex_lock(&epPedidoTrava);
    if (p->geracao == epGeracao) fioEpVivo = 0;
    pthread_mutex_unlock(&epPedidoTrava);
    free(p);
  } else pthread_detach(fioEp);
}

// Cast with names but no TMDB person id for anyone: it came from the in-memory catalog (elenco.txt only has name~role~photo) and never went through the /credits matching,
// the OK on an actor opens nothing (#205).
static int descElencoPrecisaPessoas(const CatItem *ci) {
  int i;
  if (!ci || !ci->nElenco || !ajustes_tmdb_elenco() || !desc_chave_tmdb()[0]) return 0;
  for (i = 0; i < ci->nElenco; i++) if (ci->elenco[i].tmdb > 0) return 0;
  return 1;
}

int desc_elenco_precisa_pessoas(const CatItem *ci) { return descElencoPrecisaPessoas(ci); }

// Single entry point (details, player, resume) and of the app.c router: requests the title's episode list if it is missing. Same rule and arguments as the router:
// series, uncertain type, or a movie with no cast (the thread brings the /meta).
// No duplicate request: list already loaded or thread already on its way to the item = nothing.
void desc_episodios_garantir(int indiceItem) {
  const CatItem *ci = cat_item(indiceItem);
  if (!ci || !ci->imdb[0]) return;
  if (!(!strcmp(ci->tipo, "series") || strcmp(ci->tipo, "movie") ||
        ci->nElenco == 0 || descElencoPrecisaPessoas(ci))) return;
  if (desc_episodios_carregando(indiceItem)) return;
  desc_episodios(indiceItem, 0);
}

// PRE-FETCH of the carousel (detail.c): the same rule as desc_episodios_garantir, but it NEVER queues nor takes the place of a real request. Thread in the air or a stored
// request = -1 (try again); nothing to ask = 0; request went out = 1.
int desc_episodios_precarregar(int indiceItem) {
  const CatItem *ci = cat_item(indiceItem);
  if (!ci || !ci->imdb[0]) return 0;
  if (!(!strcmp(ci->tipo, "series") || strcmp(ci->tipo, "movie") ||
        ci->nElenco == 0 || descElencoPrecisaPessoas(ci))) return 0;
  if (cat_n_episodios(indiceItem) > 0 && !ci->epsParciais) return 0;
  if (fioEpVivo || pendItem >= 0) return -1;
  desc_episodios(indiceItem, 0);
  return fioEpVivo ? 1 : 0;
}

int desc_episodios_carregando(int indiceItem) {
  pthread_mutex_lock(&epPedidoTrava);
  CatItem identidade;
  int carregando = (fioEpVivo && cat_copiar_item(indiceItem, &identidade) &&
                    !strcmp(epPedidoId, identidade.imdb)) || pendItem == indiceItem;
  pthread_mutex_unlock(&epPedidoTrava);
  return carregando;
}

// Called every frame by whoever draws, so the stored request goes out as soon as the previous thread frees up.
void desc_episodios_pendente(void) {
  int i, t;
  if (fioEpVivo || pendItem < 0) return;
  i = pendItem; t = pendTemp;
  pendItem = -1;
  desc_episodios(i, t);
}

// --- ON-DEMAND TITLE ----------------------------------------------------------
//
// Opening a credit in an actor's filmography, or an item of "More like this", needs the meta of a title that the owner's catalog does NOT have. Before, those items
// stayed dead and did not open, which left the filmography decorative.
//
// The meta comes from Cinemeta, the same source as the rest of the catalog, and the item goes
// at the END of the vector (cat_acrescentar). The TMDB type and the episode suffix are preserved: movie and tv can share the number on TMDB, but they are different works.
// With no known type, desc_meta_tipos applies: series with a season first. Accepting the movie first is what recorded tt9054364 as
// "Chasing Mavericks" (#524): the /meta/movie for that id is another film.
static char sobId[24];
static long sobTmdb;          // when > 0, the IMDb id still has to be resolved
static char sobTipo[8];
static int  sobIndice = -1;   // resultado, consumido por desc_titulo_pronto
static int  sobFioVivo;
static NvPerfilSessao sobSessao;
static pthread_t sobFio;
// SEED (R2): what the click already knew about the title (name, year, poster). With it the page opens RIGHT AWAY, with the normal layout, and buscarEps fills in the rest.
static CatItem sobSemente;
static int  sobTemSemente;

// A complete episode suffix proves the request is for a series, even after cutting the id to fetch the sheet. Without converting numbers: there is no overflow.
static int sobIdTemEpisodio(const char *id) {
  const char *p = strchr(id, ':'), *inicio;
  int positivo = 0;
  if (!p) return 0;
  inicio = ++p;
  while (*p >= '0' && *p <= '9') p++;
  if (p == inicio || *p != ':') return 0;
  inicio = ++p;
  while (*p >= '0' && *p <= '9') { if (*p != '0') positivo = 1; p++; }
  return p > inicio && !*p && positivo;
}

static int sobIndiceDoTipo(const char *id) {
  return sobTipo[0] ? cat_indice_por_imdb_tipo(id, sobTipo) : cat_indice_por_imdb(id);
}

static void *buscarTitulo(void *arg) {
  char url[200], id[24], *corpo;
  int achou = -1, passo;
  (void)arg;
  if (!descSessaoVincular(sobSessao)) { sobFioVivo = 0; return NULL; }
  snprintf(id, sizeof id, "%s", sobId);

  // An actor's credit arrives with the TMDB id, not the IMDb one; combined_credits does not bring imdb_id. `external_ids` does the translation, and it is a single call,
  // made only when the owner opens the credit.
  if (sobTmdb > 0) {
    // ID TRANSLATION IS NOT INTEGRATION (#187), the same rule as the art reserve: with the TMDB setting off the key was "" and every star in Explorar (the map is built with
    // the reserve) died in "sem imdb" with no request at all.
    const char *chave = desc_chave_tmdb()[0] ? desc_chave_tmdb() : desc_chave_tmdb_reserva();
    id[0] = 0;
    if (chave && chave[0]) {
      snprintf(url, sizeof url, "%s/%s/%ld/external_ids?api_key=%s", TMDB,
               !strcmp(sobTipo, "series") ? "tv" : "movie", sobTmdb, chave);
      corpo = rede_baixar(url, 15);
      if (corpo) { js_texto(corpo, NULL, "imdb_id", id, sizeof id); free(corpo); }
    }
    // No IMDb mapping: Nuvio still serves the native TMDB id and its videos.
    if (!idbase_e_imdb(id)) snprintf(id, sizeof id, "tmdb:%ld", sobTmdb);
    // Already have it? Then just open it.
    { int j = sobIndiceDoTipo(id);
      if (j >= 0) { sobIndice = j; sobFioVivo = 0; return NULL; } }
    // With the seed, the /meta is NOT awaited here: the title enters the catalog with only what the click knew, the page opens, and buscarEps (fired on opening) fetches
    // the sheet just once, and its cache stops it from repeating.
    if (sobTemSemente) {
      CatItem s = sobSemente;
      snprintf(s.imdb, sizeof s.imdb, "%s", id);
      s.tmdb = sobTmdb;
      sobIndice = descCatAcrescentar(&s);
      printf("[desc] sob demanda tmdb %ld -> %s com semente, indice %d\n", sobTmdb, id, sobIndice);
      fflush(stdout);
      sobFioVivo = 0;
      return NULL;
    }
  }

  const char *tiposPedido[2];
  int nTipos = sobTipo[0] ? 1 : desc_meta_tipos("", tiposPedido);
  if (sobTipo[0]) tiposPedido[0] = sobTipo;
  for (passo = 0; passo < nTipos && achou < 0; passo++) {
    const char *tipo = tiposPedido[passo];
    int ultimo = passo == nTipos - 1;
    corpo = metaprov_meta(tipo, id, 20, NULL);   // Nuvio, depois Cinemeta
    if (!corpo) continue;
    // A series with no season does not prove the type (the movie falls to the next step). With a season, the movie with the same id does not get in: it is the #524 collision.
    if (!ultimo && !desc_meta_tem_temporadas(corpo)) { free(corpo); continue; }
    { const char *m = strstr(corpo, "\"meta\"");
      CatItem it;
      if (m && deMeta(m, NULL, tipo, &it) &&
          (!sobTipo[0] || (!strcmp(it.tipo, sobTipo) &&
                          (!it.imdb[0] || !strcmp(it.imdb, id) ||
                           (sobTmdb > 0 && !strncmp(id, "tmdb:", 5) &&
                            idbase_e_imdb(it.imdb) && it.imdb[2] &&
                            strspn(it.imdb + 2, "0123456789") == strlen(it.imdb + 2)))))) {
        // The request's own id takes priority: Cinemeta sometimes returns the field empty, and without it the title would enter the catalog with no key and could not be reopened
        // or matched with progress.
        if (!it.imdb[0]) snprintf(it.imdb, sizeof it.imdb, "%s", id);
        achou = descCatAcrescentar(&it);
      } }
    free(corpo);
  }
  printf("[desc] sob demanda %s -> indice %d\n", id, achou); fflush(stdout);
  sobIndice = achou;
  sobFioVivo = 0;
  return NULL;
}

static void pedirTmdb(long tmdbId, const char *tipo, int semente) {
  if (tmdbId <= 0 || sobFioVivo) return;
  sobTemSemente = semente;
  sobTmdb = tmdbId;
  snprintf(sobTipo, sizeof sobTipo, "%s", tipo &&
           (!strcmp(tipo, "tv") || !strcmp(tipo, "series") || !strcmp(tipo, "show")) ? "series" : "movie");
  sobId[0] = 0;
  sobIndice = -1;
  sobFioVivo = 1;
  sobSessao = nv_perfil_sessao_ler();
  if (pthread_create(&sobFio, NULL, buscarTitulo, NULL) != 0) sobFioVivo = 0;
  else pthread_detach(sobFio);
}
void desc_pedir_titulo_tmdb(long tmdbId, const char *tipo) { pedirTmdb(tmdbId, tipo, 0); }

void desc_pedir_titulo(const char *imdb) {
  char id[24];
  const char *dp;
  if (!imdb || imdb[0] != 't' || sobFioVivo) return;
  // Cuts the episode suffix, if there is one: the meta is for the TITLE.
  dp = strchr(imdb, ':');
  if (dp) { size_t k = (size_t)(dp - imdb);
            if (k >= sizeof id) k = sizeof id - 1;
            memcpy(id, imdb, k); id[k] = 0; }
  else snprintf(id, sizeof id, "%s", imdb);
  snprintf(sobTipo, sizeof sobTipo, "%s", sobIdTemEpisodio(imdb) ? "series" : "");
  if (sobIndiceDoTipo(id) >= 0) return;   // we already have it in the requested type
  sobTemSemente = 0;
  snprintf(sobId, sizeof sobId, "%s", id);
  sobTmdb = 0;
  sobIndice = -1;
  sobFioVivo = 1;
  sobSessao = nv_perfil_sessao_ler();
  if (pthread_create(&sobFio, NULL, buscarTitulo, NULL) != 0) sobFioVivo = 0;
  else pthread_detach(sobFio);
}

// Like desc_pedir_titulo/_tmdb, but with what the click already knew. With no poster or no name it falls back to the usual path (the page waits for the /meta).
//   imdb "tt...": the title enters the catalog NOW and the router opens it on the next frame. `tipo` is the click's ("movie"/"series"; "tv" also works) and MUST
//   be correct: the catalog refuses to update a movie item into a series (cat_atualizar_item compares tipo_base), so "uncertain" is not an option here.
//   tmdb > 0: one request only (external_ids) to find the IMDb, then the same as above.
void desc_pedir_titulo_semente(const char *imdb, long tmdb, const char *tipo,
                               const char *titulo, const char *ano, const char *poster) {
  CatItem s;
  char id[24];
  const char *dp;
  if (sobFioVivo) return;
  if (!titulo || !*titulo || !poster || !*poster || !tipo ||
      (strcmp(tipo, "tv") && strcmp(tipo, "series") && strcmp(tipo, "movie"))) {
    if (tmdb > 0) desc_pedir_titulo_tmdb(tmdb, tipo);
    else desc_pedir_titulo(imdb);
    return;
  }
  memset(&s, 0, sizeof s);
  snprintf(s.titulo, sizeof s.titulo, "%s", titulo);
  snprintf(s.meta, sizeof s.meta, "%.4s", ano ? ano : "");
  snprintf(s.poster, sizeof s.poster, "%s", poster);
  // The list's poster does NOT become the background (#502/#503): recommendations and filmographies bring the small poster (w185/w342) and, in `backdrop`, it 1) does not pass
  // the w1280/w780 upgrade -> original of artehero_url (the detail page would keep the stretched thumbnail) and 2) keeps arteFixaPoster at 0 on the detail page, so the
  // frozen art never releases when the sheet brings the real background. With no background, arteDeViva falls back to the poster (contained art, not stretched) and marks
  // arteFixaPoster; the /meta writes the w1280 and the page swaps by itself.
  s.backdrop[0] = 0;
  if (tipo && (!strcmp(tipo, "tv") || !strcmp(tipo, "series"))) snprintf(s.tipo, sizeof s.tipo, "series");
  else if (tipo && !strcmp(tipo, "movie")) snprintf(s.tipo, sizeof s.tipo, "movie");
  if (s.tipo[0]) snprintf(s.genero, sizeof s.genero, "%s", i18n(rotuloTipoSing(s.tipo)));
  s.tmdb = tmdb > 0 ? tmdb : 0;
  if (tmdb > 0) {
    sobSemente = s;
    pedirTmdb(tmdb, tipo, 1);
    return;
  }
  if (!imdb || imdb[0] != 't') { desc_pedir_titulo(imdb); return; }
  dp = strchr(imdb, ':');
  { size_t k = dp ? (size_t)(dp - imdb) : strlen(imdb);
    if (k >= sizeof id) k = sizeof id - 1;
    memcpy(id, imdb, k); id[k] = 0; }
  sobSessao = nv_perfil_sessao_ler();
  { int j = cat_indice_por_imdb_tipo(id, s.tipo);
    if (j >= 0) { sobIndice = j; return; } }
  snprintf(s.imdb, sizeof s.imdb, "%s", id);
  sobIndice = descCatAcrescentar(&s);
  printf("[desc] sob demanda %s com semente, indice %d\n", id, sobIndice);
  fflush(stdout);
}

int desc_titulo_pronto(void) { int v = nv_perfil_sessao_atual(sobSessao) ? sobIndice : -1; sobIndice = -1; return v; }
int desc_titulo_buscando(void) { return sobFioVivo; }

// Language of the TMDB texts. It used to be only the interface language; now the account can choose another in Settings -> Integrations (tmdb_language), and
// "Da interface" stays the default; see ajustes_tmdb_idioma().
const char *desc_tmdb_idioma(void) { return ajustes_tmdb_idioma(); }

// The epoch was advanced before this hook. No network mutex or job join here.
void desc_abrir_sessao(void) {
  NvPerfilSessao sessao = nv_perfil_sessao_ler();
  tmdbChaveConta[0] = 0;
  tmdbChaveEscolher();
  // The drawing thread uses the live session; only detached jobs keep a token.
  pthread_once(&descSessaoUma, descSessaoCriar);
  free(pthread_getspecific(descSessaoChave));
  pthread_setspecific(descSessaoChave, NULL);
  pthread_mutex_lock(&listaTrava);
  aberturaSessao = sessao;
  aberturaPendente = 1;
  aberturaFontesProntas = 0;
  aberturaRetentarEm = 0;
  montagemGeracao++;
  geracaoPedida++;
  descVoltas++;
  descDeb.adiado = 0;
  repetirAoFim = buscando ? 1 : 0;
  descPedidoPessoa = 1;
  parcialNaTela = 0;
  if (!buscando) nFileirasMontadas = 0;
  pthread_mutex_unlock(&listaTrava);
  desc_alvos_busca_zerar();
  pthread_mutex_lock(&cwFilaTrava);
  cwDeNovo = cwVivo ? 1 : 0;
  pthread_mutex_unlock(&cwFilaTrava);
  pthread_mutex_lock(&cwPubTrava);
  cwGerNaTela = 0;
  pthread_mutex_unlock(&cwPubTrava);
  pthread_mutex_lock(&locFilaTrava);
  locNIdx = 0; locDeNovo = 0; locSessao = sessao;
  pthread_mutex_unlock(&locFilaTrava);
  pthread_mutex_lock(&locTrava);
  memset(locCache, 0, sizeof locCache); locProx = 0;
  __atomic_store_n(&locDiscoLido, 0, __ATOMIC_RELEASE);
  pthread_mutex_unlock(&locTrava);
  pthread_mutex_lock(&hsTrava);
  hsNIdx = 0; hsDeNovo = 0; hsSessao = sessao;
  memset(hsNeg, 0, sizeof hsNeg);
  pthread_mutex_unlock(&hsTrava);
  pendItem = -1;
  // The episode request in flight belongs to the previous session: it yields and does not publish.
  pthread_mutex_lock(&epPedidoTrava);
  epGeracao++; fioEpVivo = 0;
  pthread_mutex_unlock(&epPedidoTrava);
  pthread_mutex_lock(&vtTrava);
  vtGeracao++; vtN = 0; vtPagina = 0; vtFim = 1; vtErro = 0;
  vtBase[0] = vtTipo[0] = vtCat[0] = vtGenre[0] = 0;
  vtProvedor = 0;
  pthread_mutex_unlock(&vtTrava);
  sobIndice = -1;
  cwo_conta_definir(NULL, 0);
  cwo_ajustados_definir(NULL, 0);
  cwo_publicar_futuros(NULL, 0);
  cat_definir_tudo(NULL, 0, NULL, 0);
}

#include "scout.inc"
#include "embreve.inc"   // Casa (2026-12-15): upcoming movies row
