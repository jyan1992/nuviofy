#include "arteurl.h"
#include "catalogo.h"
// TASTE MAP: what the person watched, crossed with what the stories have in common. It is the DATA layer of the
// Explore screen (explorar.c only draws).
//
// WHERE EACH THING COMES FROM
//   Seeds     local progress (prog_ler, most recent first), catalog items with progress or in the list, salvos.txt. Without any of that,
//             the strongest titles in the catalog: the map never opens empty.
//   Crosses   TMDB, one call per seed with append_to_response of
//             keywords, credits and recommendations (+ /find to leave IMDb).
//             A person who crosses two seeds gets a /combined_credits.
//   Fallback  without a TMDB key (or without network), the same crossing runs only with
//             what the catalog already has: genres, director and cast of the CatItem, and
//             the catalog itself as the source of candidates.
//
// COST. The local assembly runs on the main thread and is cheap (dozens of items,
// no file, no network). Everything that does network or reads/writes the disk cache runs
// on its own thread; the drawing only copies the published portrait when the revision
// changes. The cache (dados_dir()/explorar-mapa.txt) keeps the ALREADY PARSED result of each
// seed for 7 days, so the second opening makes no network call at all.
#ifndef NV_MAPA_H
#define NV_MAPA_H
#include <stddef.h>

#define MAPA_SEM_MAX    8
#define MAPA_PONTE_MAX  6
#define MAPA_FIO_MAX    2
#define MAPA_TEMA_MAX   5
#define MAPA_SORTE_MAX  16

#define MAPA_KW_MAX     20
#define MAPA_GEN_MAX    6
#define MAPA_GENTE_MAX  10
#define MAPA_REC_MAX    16
#define MAPA_CRED_MAX   6

typedef struct {
  char imdb[24];        // "tt..." when known
  long tmdb;            // 0 = desconhecido
  char tipo[8];         // "movie" | "series"
  char titulo[120];
  char poster[NV_ARTE_URL_MAX];     // URL pronta
  char fundo[200];      // backdrop, URL pronta
  char sinopse[300];
  int  ano;             // 0 = desconhecido
  int  nota;            // 0..100 (vote_average * 10)
  int  votos;
  int  catIndice;       // index in cat_item at the time of assembly; -1 = outside
} MapaObra;

// What links two seeds, from the most specific to the vaguest.
enum {
  MAPA_ELO_NADA = 0,
  MAPA_ELO_TEMA,        // TMDB keyword in common ("time travel")
  MAPA_ELO_PESSOA,      // same person in direction or in cast
  MAPA_ELO_GENERO,      // mesmo genero
  MAPA_ELO_DUPLA,       // o TMDB recomenda Z a partir das DUAS
  MAPA_ELO_DECADA       // so a mesma decada
};

enum {
  MAPA_ORIGEM_VISTO = 0,  // progresso >= 90%
  MAPA_ORIGEM_ANDAMENTO,
  MAPA_ORIGEM_LISTA,
  MAPA_ORIGEM_ALTA        // no history: the best of the catalog
};

typedef struct {
  int a, b;             // seeds; a == b when there is only one
  MapaObra obra;        // a historia que cruza as duas
  int elo;              // MAPA_ELO_*
  char motivo[64];      // o valor do elo: tema, nome, genero, decada
  int forca;
} MapaPonte;

typedef struct {
  long id;              // TMDB id of the person; negative = name only (local fallback)
  char nome[64];
  char foto[200];
  int  direcao;         // 1 = direcao/criacao, 0 = atuacao
  int  sementes[MAPA_SEM_MAX];
  int  n;
  MapaObra proxima;     // the next title OF THEIRS that the person has not watched yet
  int  temProxima;
} MapaFio;

typedef struct {
  char nome[48];
  int  n;
  unsigned mascara;     // bit i = semente i
} MapaTema;

enum { MAPA_VAZIO = 0, MAPA_LOCAL, MAPA_CRUZADO };

typedef struct {
  unsigned revisao;
  int estado;           // MAPA_VAZIO | MAPA_LOCAL | MAPA_CRUZADO
  int carregando;       // 1 while the TMDB thread works
  int nSem;
  MapaObra sem[MAPA_SEM_MAX];
  int semOrigem[MAPA_SEM_MAX];
  int nPontes;          // pontes[0] e a "proxima historia" do centro
  MapaPonte pontes[MAPA_PONTE_MAX];
  int nFios;
  MapaFio fios[MAPA_FIO_MAX];
  int nTemas;
  MapaTema temas[MAPA_TEMA_MAX];
  int nSorte;
  MapaObra sorte[MAPA_SORTE_MAX];
  int anoMin, anoMax;
} Mapa;

// Builds the local map right away (main thread) and, if there is a TMDB key,
// fires the thread that really crosses. Call it when opening the screen. Repeating it with the same
// seeds makes no network call.
void mapa_pedir(void);

// Copies the published portrait when the revision differs from `*revisao`.
// 1 when it copied (and updates `*revisao`).
int  mapa_copiar(Mapa *dst, unsigned *revisao);

// Logout: apaga o cache em disco e o retrato em memoria.
void mapa_esquecer(void);

// ---------------------------------------------------------------------------
// NEIGHBORHOOD OF A TITLE (Explore 2.0, the "rabbit hole").
//
// The map above is a portrait of 8 seeds. The neighborhood is the same idea for
// ANY title, on demand: four link groups, each with up to
// MAPA_VIZ_ITENS titles, and no title repeated between groups.
//
//   position          with TMDB                        without key / without network
//   MAPA_VIZ_PESSOA   /person/<id>/combined_credits    director/cast of the catalog;
//                                                      with no common person, the
//                                                      same decade (MAPA_GR_EPOCA)
//   MAPA_VIZ_TEMA     /discover with the keyword       common genre from the catalog
//                                                      (MAPA_GR_GENERO)
//   MAPA_VIZ_REC      recommendations of the title     genres + year from the catalog
//   MAPA_VIZ_AMIGOS   what friends liked (amigostitulo.h), in both cases
//
// COST. mapa_vizinhos_pedir runs on the main thread and publishes the local portrait RIGHT AWAY
// (catalog, no file, no network); with a TMDB key its own thread
// swaps the groups for the real ones and publishes again. Each title is cached
// (dados_dir()/explorar-viz.txt, 7 days, and the latest in memory: going up one step
// of the trail makes no network or disk access). Whoever draws only copies the portrait
// when the revision changes.
#define MAPA_VIZ_GRUPOS 4
#define MAPA_VIZ_ITENS  5
enum { MAPA_VIZ_PESSOA = 0, MAPA_VIZ_TEMA, MAPA_VIZ_REC, MAPA_VIZ_AMIGOS };
enum { MAPA_GR_PESSOA = 0, MAPA_GR_EPOCA, MAPA_GR_TEMA, MAPA_GR_GENERO,
       MAPA_GR_REC, MAPA_GR_AMIGOS };

typedef struct {
  MapaObra obra;
  char motivo[64];      // the "why" of this title: person, theme, genre, decade, friend
  int  visto;           // the person has already started this title
} MapaVizItem;

typedef struct {
  int  tipo;            // MAPA_GR_*
  char sub[64];         // group label: person's name, theme (pt key), "2000", friends
  char kw[48];          // MAPA_GR_TEMA: the TMDB keyword (English), to keep the thread
  long ref;             // TMDB id of the person / of the keyword; friends: how many
  int  n;               // 0 = the group does not exist for this title
  MapaVizItem itens[MAPA_VIZ_ITENS];
} MapaVizGrupo;

typedef struct {
  unsigned revisao;
  int  carregando;      // 1 while the TMDB thread works
  int  remoto;          // 1 = the groups came from TMDB (0 = catalog only)
  MapaObra foco;        // the requested title, with what TMDB completed
  char generos[120];    // "Drama · Mistério", for the meta line
  int  focoVisto;
  MapaVizGrupo g[MAPA_VIZ_GRUPOS];
} MapaVizinhos;

// Requests the neighborhood of `foco`. `pessoaPref` (TMDB id, 0 = either is fine) and
// `temaPref` (English keyword, NULL = either is fine) keep the SAME thread
// when the person goes down the hole along it. Repeating the request for the title that is already
// published does nothing.
void mapa_vizinhos_pedir(const MapaObra *foco, long pessoaPref, const char *temaPref);
int  mapa_vizinhos_copiar(MapaVizinhos *dst, unsigned *revisao);
// The catalog title `indice` as a MapaObra (entry through the Detail). 1 = ok.
int  mapa_obra_do_catalogo(int indice, MapaObra *o);
void mapa_obra_do_item(const CatItem *ci, MapaObra *o);

// ---------------------------------------------------------------------------
// MOODS (Explore 2.0, the entry portal). An EDITORIAL table: each mood
// has a name and a description (i18n keys) and a rule about genres and
// TMDB keywords. The local catalog feeds all of them right away; a mood's
// /discover/movie|tv is only requested when it is OPENED
// (mapa_clima_abrir), and it is cached for 7 days (explorar-climas.txt).
#define MAPA_CLIMA_N      11
#define MAPA_CLIMA_ITENS  24

typedef struct {
  int id;               // posicao na tabela editorial (mapa_clima_nome)
  int total, vistos;    // titles in the mood / how many the person has already watched
  int afinidade;        // 0..100: share of what the person watched that falls in this mood
  int remoto;           // 1 = o /discover ja entrou
  int carregando;
  int n;
  MapaObra itens[MAPA_CLIMA_ITENS];
  unsigned char visto[MAPA_CLIMA_ITENS];
} MapaClima;

typedef struct {
  unsigned revisao;
  int n;                        // MAPA_CLIMA_N, already in affinity order
  MapaClima c[MAPA_CLIMA_N];
} MapaClimas;

const char *mapa_clima_nome(int id);        // chave pt de i18n()
const char *mapa_clima_descricao(int id);
// Builds the catalog moods (main thread) and sorts them by affinity. The order
// is fixed here and does not change when the /discover arrives: the tile does not jump.
void mapa_climas_pedir(void);
void mapa_clima_abrir(int id);
int  mapa_climas_copiar(MapaClimas *dst, unsigned *revisao);

// ---------------------------------------------------------------------------
// FROM HERE DOWN: pure parts, exposed for tests/mapa.c.

typedef struct { long id; char nome[48]; } MapaEtiqueta;
typedef struct { long id; char nome[64]; char foto[200]; int direcao; } MapaPessoa;
typedef struct { MapaObra o; long generos[MAPA_GEN_MAX]; int nGen; } MapaRec;

typedef struct {
  MapaObra obra;
  int origem;
  long long quando;                     // time() of the reading from TMDB; 0 = local
  MapaEtiqueta gen[MAPA_GEN_MAX]; int nGen;
  MapaEtiqueta kw[MAPA_KW_MAX];   int nKw;
  MapaPessoa gente[MAPA_GENTE_MAX]; int nGente;
  MapaRec rec[MAPA_REC_MAX];      int nRec;
} MapaSemente;

typedef struct {
  long pessoa;
  MapaObra obras[MAPA_CRED_MAX];
  int n;
} MapaCreditos;

// Reads the response from /movie|tv/<id>?append_to_response=keywords,credits,
// recommendations. `serie` picks the TV field names. It keeps what was already in
// `s->obra` when the response does not carry the field. 1 when it read.
int  mapa_ler_detalhe(const char *json, int serie, MapaSemente *s);
// /person/<id>/combined_credits: up to MAPA_CRED_MAX works, the most voted,
// from the right department (crew/Director when `direcao`, otherwise cast).
int  mapa_ler_creditos(const char *json, int direcao, MapaCreditos *c);
// The crossing. `vistos` are title hashes (mapa_hash_titulo) that can never
// become a suggestion: what the person has already started outside the seeds.
void mapa_cruzar(const MapaSemente *s, int n, const MapaCreditos *cred,
                 int nCred, const unsigned *vistos, int nVistos, Mapa *m);
unsigned mapa_hash_titulo(const char *titulo);
// TMDB keyword (always in English) in Portuguese, which is the i18n() key. NULL when the word is not in the table:
// better not to show it than to mix raw English into a Portuguese sentence.
const char *mapa_tema_nome(const char *kw);

// Only for screenshots (tests/explorar_shot.c): publishes a ready crossing, with no
// network, as if the TMDB thread had finished.
void mapa_publicar_teste(const MapaSemente *s, int n, const MapaCreditos *c, int nc);

// --- vizinhanca e climas: as partes puras --------------------------------------

// A title from the local catalog seen from afar: only what the crossing compares.
// Genres and people go by hash of the NAME (mapa_hash_titulo): the catalog
// does not have the TMDB ids.
typedef struct {
  MapaObra obra;
  unsigned gen[MAPA_GEN_MAX];     int nGen;
  unsigned gente[MAPA_GENTE_MAX]; int nGente;
} MapaVizCand;
typedef struct { MapaObra obra; char quem[32]; } MapaVizAmigo;

typedef struct {
  const MapaSemente *foco;
  const MapaCreditos *cred;       // credits of the chosen person, or NULL
  const char *credNome;
  const MapaObra *tema; int nTema; // /discover of the keyword, or 0
  const char *temaNome;           // em portugues (mapa_tema_nome)
  const char *temaKw;             // a mesma palavra em ingles
  long temaId;
  const MapaVizCand *pool; int nPool;
  const MapaVizAmigo *amigos; int nAmigos;
  const unsigned *vistos; int nVistos;   // title hashes already started
  unsigned pessoaPref;            // hash of the preferred name in the local fallback (0 = none)
  unsigned generoPref;            // hash of the preferred genre in the local fallback (0 = none)
} MapaVizEntrada;
// Monta os quatro grupos. Preserva v->revisao.
void mapa_vizinhos_montar(const MapaVizEntrada *e, MapaVizinhos *v);

// {"results":[...],"total_results":N} de /discover e afins. `serie` fixa o
// tipo (o /discover nao manda media_type). Devolve quantas obras leu.
int  mapa_ler_lista(const char *json, int serie, MapaObra *o, int max, int *total);
// /search/keyword: the id of the word with the EXACT name `nome` (no case). 0 = none.
long mapa_ler_keyword_id(const char *json, const char *nome);

// Canonical genres of the mood rule (bit = 1 << MAPA_G_*).
enum { MAPA_G_ACAO = 1, MAPA_G_AVENTURA, MAPA_G_COMEDIA, MAPA_G_CRIME, MAPA_G_DRAMA,
       MAPA_G_FAMILIA, MAPA_G_FANTASIA, MAPA_G_FICCAO, MAPA_G_MISTERIO,
       MAPA_G_TERROR, MAPA_G_SUSPENSE, MAPA_G_N };
// Mask of a genre name ("Sci-Fi & Fantasy" turns on two bits). Accepts the
// English, Portuguese and Spanish names that the catalog and TMDB send.
unsigned mapa_genero_mascara(const char *nome);
// 1 = the title falls in mood `id`. `kws` are TMDB keywords in English;
// with nKw == 0 (catalog title, no words) the genre rule applies.
int  mapa_clima_casa(int id, unsigned generos, const char *const *kws, int nKw, int serie);
// Quantas palavras-chave a regra do clima usa, e a i-esima (ingles).
int  mapa_clima_n_kw(int id);
const char *mapa_clima_kw(int id, int i);
// The "with_genres=..&with_keywords=a|b" part of /discover. `ids` are the ids
// of the words of the rule already resolved (0 = not resolved, left out).
// 0 = this mood has no query for that type (e.g. series only, asking for a film).
int  mapa_clima_consulta(int id, int serie, const long *ids, int nIds, char *dst, size_t n);

#endif
