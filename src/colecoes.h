#ifndef NV_COLECOES_H
#define NV_COLECOES_H
/* LIMITS (#255). An Xperience account arrives with ~300 folders and ~600 sources in 7 collections. The old limit of 256 folders cut the sixth collection in the middle and threw the seventh away, and their sources became loose rows on the Home.

   Memory now follows the account: the folders live in blocks of 64, allocated when assembly reaches them (and never returned, so the col_folder pointer stays valid), and the sources in a block sized only to what the account sent. Before, it was 256 folders x 32 embedded sources = 13.4 MB fixed, whether the account had 3 folders or 256.

   The remaining limit is a safety limit, not a real account limit. When it is hit, the WHOLE collection is left out (never cut in the middle) and the log says which. */
#define COL_MAX 2048
#define COL_SOURCE_MAX 32
#define COL_FONTES_MAX 4096
typedef struct {
  char title[128], base[600], type[8], catId[96], genre[96]; char addonId[96];
  // NON-ADDON PROVIDER (issue #44). Empty = addon catalogue, identified by base/type/catId as it always was. The site's collection editor also saves "tmdb" and "trakt" sources, which have no equivalent addon catalogue: whoever resolves them is vertudo, asking TMDB or Trakt directly. See desc_vertudo_fonte in descoberta.c.
  char prov[8];
  char tmdbTipo[16];   // LIST|COLLECTION|PERSON|DIRECTOR|COMPANY|NETWORK; vazio = discover
  long tmdbId;         // id da lista/colecao/pessoa/empresa/rede; 0 = discover puro
  char midia[8];       // "MOVIE" | "TV" — escolhe o endpoint e o tipo do item
  char ordenar[48];    // TMDB sort_by / Trakt list sort_by
  char ordem[8];       // sort_how do Trakt: "asc" | "desc"
  long traktLista;     // Trakt list id
  char filtros[1024];  // Web snapshots include every null default (~500 bytes).
} ColSource;
typedef struct {
  char id[96], title[128], group[64], cover[512], hero[512], logo[512];
  /* backdropImageUrl of the COLLECTION (the group): the art that applies to every folder that did not bring its own. `hero` only keeps the heroBackdropUrl of the FOLDER. The choice between them lives in col_banner/col_capa, in the order of the web app. */
  char groupBackdrop[512];
  char groupId[64];   /* id of the collection on the web; the account's order key is collection_<groupId> */
  char frameDir[600];
  char detailHero[512];
  /* Focus GIF that the ACCOUNT sends (focusGifUrl). The PACKAGE keeps no URL: tools/import-collections.mjs already converts the GIF into 001.jpg..090.jpg at import, and what is left of it here is frames+frameDir. Empty when the account did not send the field or sent focusGifEnabled:false. See src/gif.h for where this animates (Tizen) and where it does not (webOS). */
  char focusGif[512];
  int editorial; /* 1: legacy vector export; 2: approved cinematic image pair */
  int local;     /* 1: came from the package's collections.json (art and settings curated here) */
  /* 1: folder ADDED BY THE APP, not from the account nor the package. See col_extra_definir: it is the mark that lets it be reinjected after each rebuild without duplicating. */
  int extra;
  int frames, hideTitle, nSources;
  /* CARD SHAPE of the folder (COL_FORMA_*): the `tileShape` that the web app's collection editor saves per folder. See col_forma_texto. */
  int forma;
  /* SOURCES NO LONGER LIVE IN THE FOLDER (#255): they were 32 x 1512 bytes embedded in each one, for an average of 2 sources per folder. `sources` points to the set's source block (colecoes.c) and is valid to read up to COL_SOURCE_MAX positions: the block ends with that margin zeroed. Whoever builds a folder outside colecoes.c (extras, the detail's synthetic folder) points to a vector of its own; col_extra_definir copies the sources. */
  ColSource *sources;
} ColFolder;
/* The three shapes of the web app (collectionsStore.js, normalizePosterShape: POSTER, LANDSCAPE/WIDE, SQUARE). LANDSCAPE is zero on purpose: it is how native always drew, and it is what the package folder gets (collections.json does not bring the field) and any folder built with memset. */
enum { COL_FORMA_PAISAGEM = 0, COL_FORMA_QUADRADO, COL_FORMA_POSTER, COL_FORMA_N };
/* JSON text -> COL_FORMA_*, by the web's rule: "POSTER" is poster, "LANDSCAPE" or "WIDE" is landscape, and ANY OTHER VALUE (including a missing one) is square, which is what the web draws for an account folder without the field. */
int col_forma_texto(const char *s);
/* The ROW shape of a group. The web draws card by card; the native row has a single step, so the shape of the majority of the group's folders applies (tie: that of the first). COL_FORMA_PAISAGEM when the group does not exist. */
int col_grupo_forma(const char *nome);
int col_carregar(const char *dir);
/* Folders that the APP ITSELF adds (today: the Trakt lists that the Library took to Home, see src/listas.c).

   WHY IT MUST EXIST. col_definir_json REBUILDS folders[] from scratch on each account pull. A folder added from outside would vanish on the first sync, and the symptom would be the pinned list's row disappearing from the home by itself a few seconds after startup: a silent, intermittent defect of the same kind as #18. Kept here, they are REINJECTED after each rebuild.

   Replaces the whole set (n=0 clears). Returns how many were kept. */
#define COL_EXTRA_MAX 24
int col_extra_definir(const ColFolder *v, int n);
// Account COLLECTIONS (sync_pull_collections), in the shape of the web's collectionsStore.js: collections[{id,title,backdropImageUrl,folders[{id,title,coverImageUrl,
// heroBackdropUrl,titleLogoUrl,hideTitle,sources[{provider,addonBaseUrl,type,
// catalogId,title,genre}]}]}]. Accepts the array, the {collections} object, the RPC row ({collections_json}) and collections_json as an ESCAPED STRING. An
// explicit empty snapshot clears account/package folders, retaining extras.
// Missing/null/truncated replies retain the current snapshot. Returns folders;
// callers use col_revisao(), including deletions and unchanged nonempty pulls.
int col_definir_json(const char *json);
// Removes references to an addon verifiably uninstalled; a folder with no source leaves. TMDB/Trakt sources and the rest of a mixed folder remain.
int col_podar_fontes_addon(int (*ausente)(const char *id, const char *base));
// Pure validation, safe on the sync worker before caching an account reply.
int col_resposta_valida(const char *json);
// PROFILE SWITCH: removes the collections of the previous profile from the screen (the account's and the package's). The new profile's come in when sync brings them; if it has none, the home is left with no collections. The extras (pinned lists) stay.
void col_esquecer_perfil(void);
/* "Art of the account's folders" (Settings, off by default): 1 = the account folder that matches a package one uses the account's cover/background/logo where the account has them (the cover takes the account's GIF; the background turns off the editorial mode). 0 = the package's curated art, as always. Changing it redoes the matching with the account's last reply, immediately (the revision changes and the home rebuilds). */
void col_arte_conta(int sim);
// Row key of a group: collection_<collection id> when the collection has an id (web and catordem use the id), otherwise collection_<group title>.
void col_chave_grupo(const char *group, char *dst, unsigned n);
int col_n(void);
// Changes whenever the set of folders changes. Whoever decides to rebuild the screen must look at THIS and not col_n(): swapping N folders for N others keeps the number.
unsigned col_revisao(void);
// A complete account snapshot was accepted for this profile, even when empty.
int col_tem_conta(void);
const ColFolder *col_folder(int i);
// STRUCTURE PRINT of the collections for the Home snapshot (homeestado.c): group, id and sources of each folder, WITHOUT art (an art URL changes without creating a new row). Computed whole under the collections lock (#203): it can be called from any thread. Before, homeestado read col_folder(i)->sources[s] on the assembly thread with no lock, while the sync on the main loop was freeing the sources block (fecharMontagem / col_esquecer_perfil): reading memory already freed. Same value as the old hashColecoes in homeestado.c.
unsigned col_hash_estrutura(void);
// Identity-based grouping: two collections can have the same display title.
void col_chave_pasta(const ColFolder *pasta, char *dst, unsigned n);
int col_grupo_chave(const char *chave, int *indices, int max);
// Casa (2026-12-17): kinds of content in a folder, from its sources: bit 1 = movies, bit 2 = series.
// A source of unknown kind counts as both, so a folder is never hidden from a tab by mistake.
int col_pasta_tipos(int i);
int col_grupo_forma_chave(const char *chave);
int col_grupo(const char *nome, int *indices, int max);
// THE FOLDER ORDER of a group's row, by the row's choice (fil_ordem, fileiras.h): receives the indices as col_grupo_chave returns them and sorts them IN PLACE. FIL_ORD_LISTA does nothing. The YEAR is that of the folder's TITLE (nv_ano_meta): the folder has no date field, and without a year it goes to the end, in the order it already had. The seed fixes the shuffle: the home assembly uses its own and the test its own, so the random order is stable from one frame to the next and reproducible.
void col_ordenar_pastas(int *indices, int n, int ordem, unsigned semente);
// The group's dominant addonId (1), or "" when the sources are from different addons or are not from an addon (0). See the definition.
int col_grupo_addon(const char *nome, char *dst, unsigned n);
const ColFolder *col_por_catalogo(const char *base, const char *type, const char *id);
// Collection sources whose base is not yet resolved. See the note in colecoes.c: zero means every collection can already swallow its catalogue.
int col_fontes_sem_base(void);
// Dumps up to `max` sources with the base REDACTED, to compare both sides.
void col_despejar_fontes(int max);
// How far the row (base,type,id) got when looking for a collection: 0 no matching base, 1 only the base, 2 base+type, 3 all three (and then it is the group that is hidden). Fills `grupo` with the group name of the best match.
int col_diagnostico(const char *base, const char *type, const char *id,
                    char *grupo, unsigned n);
// The art that the FOLDER shows, in the order of the web app (homeScreen.js, normalizeCollectionFolderItem): the BANNER (highlight background and collection screen background) is heroBackdropUrl, then coverImageUrl, then the collection's backdropImageUrl; the poster COVER is coverImageUrl, then the collection's backdropImageUrl. "" when no field came: nothing is invented.
const char *col_banner(const ColFolder *f);
const char *col_capa(const ColFolder *f);
void col_cor(const ColFolder *f, float *r, float *g, float *b);
// READABLE NAME OF A SOURCE, for the tab on the collection page: the title the account gave the source, otherwise the catalogue name in the manifest (`manifesto`, may be NULL/""). Empty when neither serves: the same as catId, or looking like an id ("streaming_netflix_movies": underscores and no spaces). The caller puts only the type (Filmes/Series) in its place.
void col_nome_fonte(const ColSource *s, const char *manifesto, char *dst, unsigned n);
#endif
