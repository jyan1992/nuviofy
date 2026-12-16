#include "arteurl.h"
// Library and watched items OF THE ACCOUNT: the two surfaces that sync was downloading and throwing away.
//
// THE DEFECT THIS FIXES (issue from @Haylefal, LG webOS 4): "Library is empty and not carrying over from other instances running on other devices. Top right of library says 'Local'." That was right: `puxarSoLeitura` in sync.c called `sync_pull_library` and `sync_pull_watched_items`, COUNTED the lines and freed the body. The account answered, the number went into the settings summary, and the Library screen kept showing only what Trakt had brought. Without a linked Trakt it stayed empty with the "LOCAL" seal, which was the only honest part of the screen.
//
// THE CONTRACT, READ FROM THE WEB APP and not assumed (NuvioWeb-0.3.38-beta, js/core/profile/savedLibrarySyncService.js and watchedItemsSyncService.js):
//
//   library:    RPC `sync_pull_library`, parameters
//               { p_profile_id, p_limit, p_offset }, paginated: the web uses
//               p_limit=500 and adds up pages until one comes back incomplete.
//               Row: { content_id, content_type, name, poster, poster_shape,
//               background, description, release_info, imdb_rating, genres,
//               addon_base_url, added_at }.
//   watched:    RPC `sync_pull_watched_items`, parameters
//               { p_profile_id, p_page, p_page_size }, p_page starts at 1.
//               Row: { content_id, content_type, title, season, episode,
//               watched_at }.
//
// AND THE MOST IMPORTANT CORRECTION OF ALL: `sync_pull_saved_library` DOES NOT EXIST, and it is not just "this server does not have it": the function exists nowhere. The web's savedLibrarySyncService calls `sync_pull_library`. Section 1.4 of PLANO-CONTA-SYNC.md lists "Biblioteca" and "Biblioteca salva" as two surfaces; they are the SAME one, and the paginated parameters the table assigns to the second (`p_limit`/`p_offset`) are those of the first. The old code had the two halves separated, and both wrong: it called `sync_pull_library` WITHOUT p_limit/p_offset and `sync_pull_saved_library` (which answers PGRST202) WITH them.
//
// WHERE THIS MODULE STOPS: it reads and stores, and knows how to apply to the catalogue. It does NOT talk to the network: sync.c, on its own thread, fetches, and hands the raw body here on the main thread (same discipline as colBlob/catHomeBlob). This way this file compiles and is tested without SDL, without network and without discovery.
#ifndef NV_CONTALIB_H
#define NV_CONTALIB_H

// Cap on stored items. NOT arbitrary: each item below costs ~1.5 KB, and each one missing from the catalogue becomes a CatItem of ~15 KB (contalib_aplicar_catalogo). This TV already hit the 128 MiB WebAssembly limit with the published catalogue (TIZEN-MEMORIA.md). 500 items are ~750 KB here, allocated ONLY when there is an account, and it is the page size of the web app (p_limit=500).
//
// IT WAS 200, AND IT WAS THE Owlphibia29 ISSUE: "the counter never went past 205; what I add now does not appear nor replace the old ones". 200 from the account + the few local/Trakt saved items that were in the catalogue = 205, and the cut was made in the order of the reply, which is not the order of addition: the new title was the one that fell out. Now the cut, when there is one, keeps the MOST RECENT by `added_at` and the log says how many were left out.
#define CONTALIB_MAX        500
// Paging of `sync_pull_library`, as the web does: pages of CONTALIB_PAGINA until one comes back incomplete. Only this way is it possible to know which are the most recent when the account has more than the cap: the server does not promise an order. Up to CONTALIB_PAGINAS pages (2000 lines, ~2 MB of transient body in the sync thread); what goes beyond that is not downloaded, and the log says so.
#define CONTALIB_PAGINA     500
#define CONTALIB_PAGINAS    4
// Watched items cost 48 bytes each; the cap here can be generous.
#define CONTALIB_VISTO_MAX  2700
// Paging of `sync_pull_watched_items`, as the web does (pullRemoteWatchedItems, watchedItemsSyncService.js:146): pages of 900 until one comes back incomplete. It was ONLY the first page: the account in issue #199 replied exactly 900 lines, one full page, and the rest was never requested. Three pages fit under the cap above.
#define CONTALIB_VISTO_PAGINA   900
#define CONTALIB_VISTO_PAGINAS  3

typedef struct {
  char id[24];        // content_id, "tt0111161"
  char tipo[8];       // "movie" | "series", ja normalizado
  char titulo[160];
  // poster with the cap of CatItem.poster (#433): a provider poster with a note goes past 500 characters. The backdrop stays at 512, the size of the CatItem.backdrop it feeds; anything longer is discarded with a line in the record.
  char poster[NV_ARTE_URL_MAX];
  char backdrop[512];
  char meta[96];      // release_info ("1994", "2008–2013")
  char genero[160];   // "Filme · Drama · Crime", ja composto
  long long addedMs;  // added_at, for the "Ordem da lista" order
  int  nota;          // imdb_rating em porcentagem; 0 = desconhecida
} ContaLibItem;

typedef struct {
  char id[24];
  char tipo[8];
  int  temporada, episodio;   // 0 when the line is for the WHOLE title
  long long vistoMs;
} ContaVisto;

// Reads the reply of `sync_pull_library`. Returns how many items came in.
//
// -1 WHEN THE REPLY WAS REFUSED, and refusing is part of the contract: rule 1 of section 1.6 of PLANO-CONTA-SYNC.md ("empty remote list is not a deletion") is implemented here. A reply that is not an array, or an empty array with items already stored, does NOT replace anything: an empty reply may be the wrong profile, a badly handled 401 or the server being down, and the web does exactly this (`if (!remoteItems.length && localItems.length) return localItems;`).
int contalib_ler_biblioteca(const char *json);

// Same for `sync_pull_watched_items`, with the same refusal of an empty list.
int contalib_ler_vistos(const char *json);

int contalib_n(void);
const ContaLibItem *contalib_item(int i);   // NULL fora da faixa
int contalib_n_vistos(void);
const ContaVisto *contalib_visto(int i);

// 1 when the ACCOUNT has already answered with at least one library item. This is what decides the origin seal on the Library screen: without this the seal would say "CONTA" while the account has not yet answered, which is the same family of lie as the hard-coded "NUVIO" it had before.
int contalib_tem_conta(void);

// Marks the account's items in the catalogue (naLista) and adds the missing ones. Returns how many catalogue items ended up marked. MAIN THREAD ONLY: it changes the vector the drawing reads.
//
// Complete nonempty replacements clear previous account membership during parsing. Empty responses remain non-destructive; provider bits survive.
int contalib_aplicar_catalogo(void);

// Reapplies if the catalogue was REPLACED since the last application. Call per frame; costs one integer comparison and a 16-byte strcmp in the common case.
//
// WHY IT MUST EXIST. Discovery republishes the whole catalogue (cat_definir_tudo) several times per cycle, and each republication erases everything that did not come from it, including the account items this module added. Without reconciliation the library worked for ~20 s at startup and went empty again when discovery finished, which is the worst of the possible defects: intermittent and with no log.
void contalib_reconciliar(void);

// Feeds the catalogue history (cat_historico_definir_id) with the account's watched items. Returns how many titles were marked. MAIN THREAD ONLY.
//
// WHOLE-TITLE LINES ONLY, with no season/episode. It is the same rule that trakt.c already applies when reading /sync/history (it skips the line that has "episode"): the history here answers "is this work marked as watched?", and an episode does not answer that for a series of eight seasons.
int contalib_aplicar_vistos(void);
// For the per-source LOG (vistoep_fonte_log): how many EPISODE lines the account has for this title in the last pull, and in `*desmarcados` (may be NULL) how many of them are marked as NOT watched in this TV's map. Any thread.
int contalib_vistos_do_titulo(const char *id, int *desmarcados);
// Filters for the account journal (contapend.h), enabled by app.c: 1 = the remote line is left out because the person removed or unmarked the item on this TV after it. NULL turns it off (this module's tests do not enable it).
void contalib_filtros(int (*lista)(const char *id, long long ms),
                      int (*visto)(const char *id, int t, int e, long long ms));

void contalib_esquecer(void);

// --- SEEDS OF THE ACCOUNT'S "A SEGUIR" (next up) (issue #199) ----------------------------
// One per series from the account's watched items: the next episode after the anchor watched item (the highest, or the most recent with `doMaisAlto` 0, the nextUpFromFurthestEpisode setting). Following episodes that the account ALREADY marked as watched are skipped (resolveNextUpEpisode, homeScreen.js:11973). Most recent first, up to `max`. This is selectNextUpProgressCandidates with includeWatchedItemSeeds (homeScreen.js:11786), without the 60-day cut, which the web only applies with the Trakt source.
//
// The episode suggested here may not exist (end of the season, end of the series): whoever checks it is the decoration (trakt.c), in the Cinemeta meta.
//
// It can be called from ANY thread: it copies under the lock that contalib_ler_vistos and contalib_esquecer also take to swap the vector.
typedef struct {
  char id[24];
  int  temporada, episodio;   // o episodio SUGERIDO, nao o visto
  long long vistoMs;          // when the anchor episode was watched
} ContaSemente;
// Validity of the watched items snapshot: 24 h. Past that, without a good pull (network down, 401), the account's "next up" is not reliable and the function below returns -1.
#define CONTALIB_VISTOS_VALIDADE_S (24 * 3600)
// Returns -1 when the watched items were not pulled or are old.
int contalib_sementes_a_seguir(ContaSemente *saida, int max, int doMaisAlto);
// Goes up when contalib_ler_vistos brought watched items DIFFERENT from the stored ones. The sync rebuilds "Continuar assistindo" only then: the account's "next up" depends on them, and the watched items usually arrive after the row's first build.
unsigned contalib_vistos_revisao(void);

// Casa (2026-12-13): 1 when the account has an episode of this series watched AFTER `ms`. With
// `doMaisAlto`, only one at or past (temporada, episodio) counts. It says that a paused episode was
// left behind (Nuvio: shouldTreatAsActiveInProgressForNextUpSuppression). Any thread.
int contalib_visto_supera(const char *id, int temporada, int episodio, long long ms, int doMaisAlto);

// The rule above applied to any vector, without a lock: for the test.
int contalib_sementes_de(const ContaVisto *v, int n, ContaSemente *saida, int max,
                         int doMaisAlto);

// Casa (2026-12-15): genre translator for the account items ("Sci-Fi & Fantasy" stayed in English in the
// Nuviofy hero). A pointer and not a call, so this module and its test do not link the discovery (main.c sets it).
typedef const char *(*ContaLibGeneroFn)(const char *g);
void contalib_definir_genero(ContaLibGeneroFn f);

#endif
