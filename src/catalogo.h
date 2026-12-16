#include "arteurl.h"
// Catalog of titles coming from a file, in place of the fixed lists in the code.
//
// It exists because testing layout with invented names hides real problems: the real
// titles have very different sizes ("CODA" against "Assassinos
// da Lua das Flores"), accents, and synopses that do not fit in three lines. Each
// item also carries the title's LOGO, which is what the Apple app draws in
// place of the name in text.
#ifndef NV_CATALOGO_H
#define NV_CATALOGO_H
#include "addonurl.h"
#include <stdint.h>

// 40 titles today (14 from the owner's history + 26 from the catalogs). The margin avoids
// the silent cut that already happened: with 32 the last eight disappeared without warning.
// There is no catalog ceiling any more: the vector grows as the network delivers. A
// fixed number here was always arbitrary: it started at 32, became 48, 160, 260,
// and the owner's watchlist kept hitting the limit. What really limits
// is the TEXTURE cache, which has its own ceiling and only keeps what is on screen;
// the item itself costs ~3.5 KB of text.
//
// CAT_MAX survives only as a safety ceiling against an absurd response.
//
// ANDROID: 8000. The owner allowed "unlimited" rows only on Android (2.0.4):
// CAT_FIL_MAX there is 224, and 224 rows x 24 items = 5376 titles, plus
// "Continuar assistindo" and the lists. The vector keeps growing ON DEMAND
// (garantirEspaco doubles from 64), so the bigger number costs nothing to
// whoever has 7 rows; it only stops cutting off whoever has 150.
#ifdef NV_ANDROID
#define CAT_MAX 8000
#else
#define CAT_MAX 2000
#endif
#define CAT_TEMP_MAX 64
// Cast stored per title. Cinemeta brings 3-5 names in the meta's `cast` and
// that was what the screen showed (issue #94); TMDB completes the row, with
// fotosDoElenco adding it after enriching the ones that came already. The detail
// page draws up to NV_DETF_EL_MAX (18), so 12 does not yet fill the whole
// row: it is the ceiling that fits without inflating the CatItem that the cache writes to disk.
#define CAT_ELENCO_MAX 12

typedef struct {
  char backdrop[512];
  // Artwork variants kept for the hero. `backdrop` remains the effective catalog
  // artwork, while these three keep the origins when they arrive separately,
  // without forcing the TV to query the network when the
  // source is changed in Ajustes.
  char backdropCatalogo[512]; // background vindo do addon/Cinemeta
  char backdropTmdb[512];     // backdrop vindo do TMDB
  char backdropTrakt[512];    // fanart vindo do Trakt
  // #433: PostersPlus sends 1173 bytes; up to 2047 bytes plus NUL.
  // Same ceiling in the copies and in the texture cache (arteurl.h).
  char poster[NV_ARTE_URL_MAX];
  char logo[512];      // empty when the title has no logo
  // Language evidence belongs to this exact logo, never to another selection.
  char logoIdioma[8];
  char logoIdiomaUrl[512];
  char titulo[160];
  char genero[160];    // "Programa de TV · Drama · Misterio"
  char meta[96];       // "2022 · 3 temporadas"
  char classificacao[8];
  char sinopse[900];
  // Real cast: name, role and the photo (when TMDB has one). Without this the
  // "Elenco e equipe" section keeps invented names, and invented names do not test
  // the layout: the real ones have sizes that break the column.
  // `tmdb` is the PERSON's id on TMDB, not the title's: it is the key to open
  // their filmography (/person/<id>?append_to_response=combined_credits), which
  // is what the web does in `openCastDetail`. Without it the only path would be to search
  // by name, which errs on namesakes and on names with accents.
  struct { char nome[64]; char papel[64]; char foto[512]; long tmdb; } elenco[CAT_ELENCO_MAX];
  int nElenco;
  char direcao[128];
  // Critics' score as a percentage and the logo of the service where the title is. These are
  // the two things the Apple app's technical line shows besides the year and
  // the duration: without them the line has half the information.
  int  nota;              // 0 = desconhecida
  // Production country, for the last meta line of the detail (the web shows
  // 'United States of America' there). It comes from /meta, not from the catalog.
  char pais[64];
  char provLogo[512];
  char provNome[64];
  // Where to watch besides the subscription: rent and buy in TMDB's BR region.
  // Empty = the service does not offer the title by that means here. The detail
  // shrinks the section accordingly: a card with no data is worse than its absence.
  char alugLogo[512];
  char alugNome[64];
  char compLogo[512];
  char compNome[64];
  // Title identifier on IMDb ("tt11280740") and the type the addons use
  // ("movie"/"series"). It comes from art/ids.txt, resolved by Cinemeta; without it
  // there is no way to ask sources of any addon.
  // How much of the title the owner has already watched, 0..100. It comes from the web app
  // (key watchProgressItems), fourth column of extra.txt. 0 = not started.
  int  progresso;
  // Caption of the card in "Continue Assistindo". A series shows "T1, E8 · 16 min";
  // a movie shows only the time left. Season/episode stay at 0 for a movie,
  // and that is what separates the two cases in the drawing.
  int  temporada, episodio;
  // Exact remote episode identity. The visible/source season and episode stay
  // in their provider's numbering; this field is only a proven bridge.
  int  tvdbEp;
  int  restanteMin;
  char nomeEpisodio[120]; // title of the episode in progress, never the file name
  // Seasons the series has, in order. Comes from the `videos` field of Cinemeta,
  // fetched when the title opens. 0 = not known yet (or it is a movie), and the
  // tabs fall back to the default of 3 that existed fixed.
  //
  // 64 AND NOT 12 (#79, Owlphibia: South Park and The Simpsons stopped at season 12).
  // 12 was what fit in the tab row without scrolling; South Park has 27
  // seasons, The Simpsons 37, SNL 50. The row scrolls; the ceiling only has to
  // fit in the struct. Changing the size invalidates the disk cache on its own (see
  // the note on sizeof(CatItem) below).
  int  temporadas[CAT_TEMP_MAX];
  int  nTemporadas;
  int  epsParciais; // lista antecipada visivel; ainda falta concluir a mescla
  // Comes from Trakt: 1 if it is on the owner's watchlist, 1 if it is in their collection.
  // They stay in the item and not in a separate library table because the catalog is
  // rebuilt from the network: a table by index would point to another title
  // after the first update.
  int  naLista, naColecao;
  unsigned listaFontes; // AJ_SALVOS_* bits; naLista remains shared with Agenda.
  // 64 AND NOT 16. The field was born for "tt11280740", and 16 was enough. The id of a
  // channel addon is "cs:channel:globo-tv-integracao-ituiutaba": 16 bytes
  // cut EVERY Globo channel down to "cs:channel:glob": they all became the same
  // item (clicking one opened another), and /stream/channel/cs:channel:glob.json
  // came back empty ("source error"). Measured on the Mac with the owner's account, #37.
  // The disk cache carries sizeof(CatItem) in its header and invalidates
  // itself with this change.
  char imdb[64];
  char tipo[8];
  // Authorship of the social feed, separate from the film's metadata.
  char socialNome[96], socialSlug[128], socialAvatar[768], socialAcao[64];
  // Title id on TMDB, when the search by imdb_id has already resolved it (see
  // fotosDoElenco in descoberta.c). It was discarded; and it is through it that one reaches the
  // film's COLLECTION, which TMDB only exposes by its own id.
  long tmdb;
  int posCreditos; // TMDB 179430/179431: manter o video ate o fim real
  // WHEN this was last seen, in ms since the epoch. 0 = not known.
  //
  // It exists to sort the "Continuar assistindo" row, which now merges TWO
  // sources (Trakt's /sync/playback and the Nuvio account progress, which is what
  // arrives from the phone). Without an instant that travels WITH the item there is no way to decide
  // which of the two versions of the same work is the current one, and the row would come out in the
  // order of whoever answered first.
  //
  // It has to live in the CatItem, and not in a parallel vector, because
  // trakt_enfeitar_lote COMPACTS the batch (removes whoever has no poster or a
  // "a seguir" without confirmation): a vector of instants indexed by position
  // gets out of sync there, silently.
  long long retomadoMs;
  // WHICH ADDON THIS ITEM CAME FROM (the catalog or the search that brought it): the "id" of the
  // manifest, or "#<hash of the base>" while the manifest has not been read. Never the
  // URL (it carries a credential and this struct goes to the disk cache).
  //
  // It is what lets the detail ask the entry (/meta) first of WHOEVER PUBLISHED the
  // title: "kitsu:41370" only the one who published it can open, and Cinemeta never
  // knew it. Empty = unknown origin (Trakt, Salvos, progress, package).
  // Changing the size invalidates the disk cache on its own (see sizeof(CatItem)).
  char origem[96];
  int ranking; // Original position in the catalog, before the filters.
} CatItem;

// An episode of a series. It comes from art/episodios.txt, generated from the `videos` field
// of Cinemeta (/meta/series/<id>.json): the same episodes the addons index, so what the screen lists is what can be requested from a source.
typedef struct {
  int  temporada, episodio;
  char nome[120];
  char duracao[16];    // "38 min"; empty when Cinemeta does not give it
  // Date WRITTEN OUT, as on the web: "27 de janeiro de 2023". It uses
  // toLocaleDateString with {month:"long", day:"numeric", year:"numeric"}
  // (metaDetailsScreen.js:1387): "27/01/2023" was the port's invention. 16 bytes
  // did not fit: "15 de novembro de 2024" has 22.
  //
  // Whoever draws shortens it to just the year when `showFullReleaseDate` is
  // off (ajustes_data_completa()); the year is the last 4 characters.
  char data[40];
  char sinopse[420];
  char thumb[512];     // still of the episode; empty falls back to the title's artwork
  // Episode rating x10 (83 = 8.3), 0 = unknown. Cinemeta has no vote
  // per episode; TMDB fills it (/tv/<id>/season/<n>), one trip
  // per season, in the desc_episodios thread (issue #87). The field does NOT invalidate
  // any cache: the only binary dump is the CatItem's (catalogo-rede.bin) and
  // episodios.txt is text, field by field: both read what they know how to read.
  int  nota;
  int  notaImdb;       // Episode IMDb rating x10; 0 = unknown, separate from TMDB.
  // THE VIDEO ID as /meta published it ("kitsu:41370:5", "tt123:1:2"). It is with
  // it that a source is requested (/stream/series/<id>.json): the anime addon has its own
  // id per episode, and building "<title>:<S>:<E>" by hand only works for IMDb.
  // Empty = the meta did not bring it; see cat_id_stream.
  char vid[64];
  // THE SAME EPISODE ON TMDB (2.0.3): the series id and the season/episode pair
  // that matched in /tv/<id>/season/<n> (desc_tmdb_notas_temporada_ex). 0 = the
  // TMDB did not confirm. With it TheIntroDB is queried by tmdb_id, without the
  // IMDb->TMDB remapping that the API does (intro.h). It does not go to disk.
  long tmdbSerie;
  int  tmdbT, tmdbE;
  // ORIGINAL metadata date, before desc_data_extenso translates `data`.
  // The air-date rules use this ISO, never the text shown on screen.
  // Episodes from the old package leave it empty and keep the reading of `data`.
  // CatEp has no binary dump; the metadata cache keeps the original JSON.
  char dataIso[32];
  int  tvdbEp; // exact episode identity published by metadata; 0 = unproven
} CatEp;

// Reads <dir>/catalogo.txt. Returns how many items it loaded (0 = none, and the
// caller must carry on with whatever it has).
int  cat_carregar(const char *dirArte);

// --- DISK CACHE OF THE CATALOG BUILT BY THE NETWORK ----------------------------
//
// Measured on the TV: 14.5 s between opening the app and the network catalog being complete, and
// EVERY opening redid the ~30 requests. The PACKAGE catalog (catalogo.txt)
// covered that gap with 40 static titles that are not the owner's.
//
// Here what discovery built is written as it is in memory and read back at the
// next opening, before any network. The network keeps running on top and
// replaces it when it arrives: the cache is not the truth, it is what to show while the
// truth has not arrived.
//
// BINARY format and not text: CatItem is POD (only char vectors and integers,
// no pointers), so writing it as a block is correct and needs no serializer
// that would have to be kept in sync with the struct for every new field. The header
// stores `sizeof(CatItem)` and a version: if the struct changes, the file is
// REFUSED instead of being read crooked. Reading garbage here would be worse than having no cache.
//
// WHERE THE FILE LIVES. `dirArte` stays in the parameter list for compatibility with
// the callers, but it is the LAST resort: both functions prefer dados_dir(),
// the writable folder discovered at startup. On the Tizen target `dirArte` is /app/art,
// which comes from --preload-file and is therefore MEMFS (RAM erased on every reload),
// and there the cache NEVER survived closing the app: every opening redid the ~30
// requests and the 14.5 s measured above. The choice lives inside catalogo.c, and not
// in the callers, because whoever reads (home.c) and whoever writes (descoberta.c) are
// different files and must agree. See the long note at caminhoCache.
// App opt-in keeps one validated disk snapshot per account/profile.
void cat_cache_perfis(int ligado);
int  cat_gravar_cache(const char *dirArte);
int  cat_gravar_cache_se_sessao(const char *dirArte, const char *donoEsperado,
                                  int perfilEsperado, uint64_t sessaoEsperada);
int  cat_gravar_cache_se_identidade(const char *dirArte, const char *donoEsperado,
                                    int perfilEsperado);
// Returns 1 if it loaded. Call AFTER cat_carregar: it replaces the package
// catalog when the cache exists and is valid.
int  cat_ler_cache(const char *dirArte);

// DELETES THE CATALOG CACHE. 1 if there was a file and it went away.
//
// IT MUST BE CALLED AT LOGOUT, in sync_esquecer_usuario, together with the other eleven
// things already forgotten there. Without it, the first opening after switching
// account shows the PREVIOUS account's home: watchlist, continue watching, friends feed with name and avatar, until the network replaces it.
//
// And the damage does not stop at the cosmetic: each CatFileira writes `base` (addonurl.h), a field of that
// size because Xperience embeds a JWT in the addon's PATH (see the note on the
// field). A cache that survives logout is the previous user's credential
// left on disk, of the same kind that got collections.json excluded from the
// package in tools/arm.sh.
//
// The header also records the identity (the JWT's `sub` and the active profile) and
// cat_ler_cache REFUSES AND DELETES whatever does not match; but that is the safety net,
// not the front door: while the file is there, it will be there. The check covers a case that logout
// does not see, switching PROFILE within the same account, which does not go through sync_esquecer_usuario.
int  cat_apagar_cache(void);
// 1 while what is on screen came from the CACHE, and not from this session's network.
//
// Discovery publishes each row as soon as it arrives, which is right on an
// empty screen and WRONG about the cache: the home would go from 16 rows to 1 and
// grow again in front of the owner. With the cache up, it waits for the
// complete catalog. Without a cache, it publishes in parts as before.
int  cat_do_cache(void);
void cat_cache_substituido(void);

int  cat_n(void);
// The returned pointer (and its fields: backdrop, poster, logo) is valid until the
// END OF THE FRAME in which it was requested, even if discovery swaps the catalog
// as many times as it wants in the meantime. Do not keep it from one frame to the next:
// keep the index, or copy it. See cat_quadro.
const CatItem *cat_item(int i);
// FRAME TURNOVER, called by the drawing thread at the start of each frame
// (main.c), at a point where no cat_item() pointer is in hand.
//
// It is what decides when a block swapped out of band may be freed. Before, it died at the
// NEXT swap, and two swaps within one frame (the publication row by row, or the
// assembly alongside the "Continuar assistindo" thread) freed the block the drawing still read:
// `item->backdrop` reached the texture cache as binary garbage ("[tex] decode falhou (Couldn't open ���̑C)").
// Now the block is only freed after the frame following the swap HAS STARTED.
void cat_quadro(void);
// How many swapped-out blocks are still waiting for the frame turnover. For testing.
int  cat_blocos_aposentados(void);

// Index of the title with this IMDb id, or -1. The catalog id may carry an
// episode ("tt123:2:1"); the comparison stops at the first ':' on both sides.
//
// It exists to open a title from an id that came from OUTSIDE the catalog ;
// an actor's filmography and the "Mais como este" tab return tt..., and without this
// search there would be no way to know whether that title is one we already have meta for.
// Where progresso.txt is written. It became necessary with login: the
// progress is the USER's data and cannot live in the package folder, which is the
// same for everyone who uses the device. Call after cat_carregar.
void cat_dir_gravacao(const char *dir);

int cat_indice_por_imdb(const char *imdb);
// Independent copy by base id + type, under the publishers' lock.
// For threads that need to reuse metadata without keeping cat_item().
// Prefers the copy with a poster; 0 when the title is not yet in the catalog.
int cat_copiar_por_id(const char *id, const char *tipo, CatItem *saida);
// Like the IMDb search, but requires a right type (movie/series/show).
// It does not reuse a movie copy for a series request of the same id.
int cat_indice_por_imdb_tipo(const char *imdb, const char *tipo);
// Explicit type and no conflict between the copies of the same title. Copy under
// the lock; unknown or contradictory movie/series return 0.
int cat_tipo_confirmado_por_id(const char *id, char *tipo, unsigned tam);
// Like cat_indice_por_imdb, but stays on `preferido` while it is the same
// title and prefers a copy WITH episodes (#151; see catalogo.c).
int cat_indice_titulo(const char *imdb, int preferido);
// The index of whoever STORED `indice` together with the title's id (#190): the
// `indice` itself while it is still that title (identical id, the cost of one
// strcmp), otherwise cat_indice_titulo. -1 if the title is no longer in the
// catalog. Without an id, it returns `indice` as before.
int cat_indice_vivo(int indice, const char *imdb);

// Appends a title to the END and returns the index, or -1. For a title that came
// from outside the catalog (an actor's filmography, "Mais como este"). See the note on
// the block swap in catalogo.c.
int cat_acrescentar(const CatItem *item);

// Appends `qtd` items in a SINGLE block swap and writes the indices to `saidaIdx`
// (may be NULL). Returns how many went in.
//
// Use this one, and not cat_acrescentar in a loop, whenever there is more than one: that one
// copies the whole catalog per call, and the search was moving tens of MB
// on the drawing thread on every keystroke.
int cat_acrescentar_lote(const CatItem *v, int qtd, int *saidaIdx);
// The Trakt watchlist/collection on top of the screen's block, WITHOUT swapping a row:
// a title already in the catalog only gets the mark (naLista/naColecao, in all
// the copies), the rest goes to the end, like cat_acrescentar_lote. Nothing leaves; the
// full discovery publication is what prunes whatever left the list. Returns
// how many went in.
int cat_mesclar_listas(const CatItem *v, int qtd);

// Update effective-source membership on every copy of the indexed title.
// Keep unrelated remote sources; items without an ID update only this index.
void cat_definir_na_lista(int i, int naLista);
// By TITLE, across all the copies of the catalog (see catalogo.c).
int  cat_definir_na_lista_imdb(const char *imdb, int naLista);
int  cat_imdb_na_lista(const char *imdb);   // some copy of the title is saved
int  cat_imdb_na_lista_fonte(const char *imdb); // saved by the Library source
// Membership using the caller's captured effective source.
int  cat_imdb_na_lista_na_fonte(const char *imdb, int fonte);

// Records where the owner stopped IN THIS app: writes to progresso.c (pending, with the
// web key) and updates the item. It is the player's path.
// Erases the resume position of ONE item, only in the catalog in memory. Whoever
// erases the persisted record is prog_remover; this function exists so that the card
// leaves the "Continuar assistindo" row in the same frame, without waiting for the
// next catalog rebuild.
// Removes an item from the row window that contains it, without touching the others (the
// windows are disjoint). Returns 1 if it found it. See the note in catalogo.c: zeroing
// the progress erases the caption but leaves the card in the row, and that was what made
// the removal from "Continuar assistindo" only show up at the next opening (#22).
int cat_tirar_item_da_fileira(int indice);
// Removes from "Continuar assistindo" all the cards of the WORK of `imdb` (composite or
// not), by identity and under the publishers' lock: the index stored by the
// modal may have changed owner with a rebuild in flight. It raises cat_revisao, so
// the home rebuilds in the same frame. Returns how many cards left.
int cat_tirar_continuar(const char *imdb);
void cat_zerar_progresso(int indice);
// WHOLE TITLE WATCHED (#212): the poster's badge and the detail's eye. Known history
// (Trakt, account, the person's action) wins; without it, progress >= 90 only
// for a movie. O(1), can be called per poster on every frame.
int cat_visto(const CatItem *c);
// A fronteira efetiva de conta/perfil troca o mapa em O(HIST_BALDES), uma
// vez; repetir a mesma identidade conserva provas locais e de outras fontes.
void cat_historico_contexto(const char *usuario, int perfil);
unsigned long long cat_historico_geracao(void);
int cat_historico_estado_id(const char *imdb, const char *tipo);
int cat_historico_estado_item(int indice);
void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);
// Worker captures the generation BEFORE the network. The response only belongs to the map
// if the identity is still the same; verification and writing share the lock.
int cat_historico_definir_se_geracao(const char *imdb, const char *tipo,
                                     int visto, unsigned long long geracao);

void cat_salvar_progresso(int indice, double posSeg, double durSeg);
// `tocou`: ver ProgRegistro (progresso.h).
int cat_salvar_progresso_ep(int indice, double posSeg, double durSeg, int temporada, int episodio,
                             int tocou);

// ONLY the item's MEMORY (bar, minutes left, episode in progress), without touching a file. It is what the sync uses for what came from the account: the decision to write or not was already made in progresso.c.
void cat_aplicar_progresso(int indice, double posSeg, double durSeg, int temporada, int episodio);

// The item now points to another episode, without touching progress. Post-play
// uses it when skipping to the next one: that is where the player's label comes from.
void cat_apontar_episodio(int indice, int temporada, int episodio);

// Episodes of the title `indiceItem`. A movie returns 0: it is what the screen uses to
// decide whether to show the episodes section.
// Replaces the whole catalog with what came from the network. The artwork paths
// become URLs: tex_cache downloads and keeps them on disk on its own.
void cat_definir(const CatItem *lista, int n);

// --- HOME ROWS --------------------------------------------------------
// The web app has no fixed row. Each row is ONE CATALOG from ONE addon, and the
// list comes from `homeCatalogPrefs` (per profile), applied in
// `sortAndFilterRowsInternal` (js/ui/screens/home/homeScreen.js:9856):
//
//   1. joins catalogs and collections into a map indexed by `homeCatalogKey`
//   2. `ensureOrderKeysWithPrefs` returns the saved order with the NEW keys
//      appended at the END: a catalog that appeared later goes in last
//   3. removes the disabled ones, checking TWO keys: `homeCatalogDisableKey`
//      (<baseUrl>_<type>_<catalogId>_<name>) and `homeCatalogKey`
//   4. applies `customTitles[homeCatalogKey]` over the catalog's name
//   5. collections with `pinToTop` go to the front and are never cut
//   6. cuts the total at `getHomeRowLimit()`
//
// The ceiling for ROWS was 16: `HOME_MAX_ROWS_LEGACY_TV` in homeConstants.js, the branch
// that `isLegacyTvRuntime()` picks; and this TV is exactly that case. The 40 of
// `HOME_MAX_ROWS_DEFAULT` is the desktop browser's.
//
// 40 since "Fileiras da home" up to 40 (owner's request, with a memory warning):
// the same number as the desktop browser, and the largest the structure handles
// without changing anything else. ACCOUNTING, not a measurement on the TV: the cost of a row is that of
// its items, and CatItem weighs 15.6 KB; 40 rows x 24 items = 960 titles
// (~15 MB of catalog) against CAT_MAX = 2000, so the item vector remains
// the real ceiling and does not overflow. Each CatFileira weighs ~2.5 KB (it was ~1 KB
// until the base moved to NV_ADDON_URL_MAX, #201): the row
// vectors (40 x 2.5 KB = 100 KB) are static where they used to be on the stack; see
// cat_ler_cache, cat_trocar_continuar and montar().
//
// ANDROID (2.0.4, owner's request: "deixar ilimitado para android as fileiras"):
// 224 = FIL_LIMITE_MAX on Android (200, the "Ilimitado" of Ajustes) + 24 spare for the
// fixed ones (Continuar, social, personal server). The row vectors
// stay static (BSS, never the stack): 224 x 2.5 KB = 560 KB per vector, and only the
// pages of the rows actually written become resident memory. The real cost is that
// of the items: 100 rows x 24 x 15.6 KB = ~37 MB of catalog (see fileiras.h).
// webOS, Tizen, .wgt and .tpk stay at 40; the _Static_assert in descoberta.c
// holds on both sides.
#ifdef NV_ANDROID
#define CAT_FIL_MAX 224
#else
#define CAT_FIL_MAX 40
#endif

typedef struct {
  char chave[192];   // homeCatalogKey: <addonId>_<tipo>_<catalogoId>
  char titulo[96];   // already formatted, with the type suffix
  char tipo[16];     // "movie" | "series" | tipos de canal ("channels" tem 9)
  // WHERE THE ROW CAME FROM. The key above identifies the catalog but is no use for
  // CALLING it again: it carries the ADDON's id, not its address.
  // Without these two there is no way to ask for the continuation of the list, which is what the
  // "Ver tudo" screen does; it calls the same catalog with `skip`.
  // 600 and not 300: Xperience embeds a JWT in the PATH and its base is 367
  // characters long. With 300 it was silently truncated, the URL built here became
  // something else and the catalog answered without `metas`; the "Ver tudo" screen opened
  // empty with no error at all. addons.c already uses 600 for the same reason.
  // 600 WAS NOT ENOUGH EITHER (#201): the Comet URL is 870. The size is now the one from
  // addonurl.h, the same as whoever keeps the list. The field goes RAW into
  // catalogo-rede.bin; the file header carries sizeof(CatFileira)
  // (tamFileira), so a cache from a 600 build is refused and deleted on the
  // first read, and the home for that opening comes from the network.
  char base[NV_ADDON_URL_MAX];
  char catId[96];
  // Window in the item vector. The rows do NOT have a vector of their own: they point to
  // the single catalog, which is what the library and the search sweep. Duplicating the
  // items per row would cost ~3.5 KB per repeated title.
  int  ini, n;
  // 1 = an explicitly empty valid response. The row stays in the
  // structure so that a partial response does not shift the following ones.
  int estado;
  // Social-only account generation captured BEFORE fetching its source data.
  // Metadata/progress revisions never make an old account row current.
  unsigned socialGeracao;
} CatFileira;

int cat_n_fileiras(void);
const CatFileira *cat_fileira(int r);   // NULL fora da faixa
// Empty or only Continue Watching/social: startup may publish catalogue rows
// as they arrive. Any other row, saved-list marker or unassigned item is warm.
// One coherent snapshot under the publication mutex; no transient n==0 read.
int cat_home_apenas_fixas(void);
int cat_copiar_fileira(const char *chave, CatItem *itens, int max,
                       CatFileira *meta);

// Redoes ONLY the "continue_watching" row (issue #38): the new items take the place of its window in the single vector, the other rows slide in `ini` and the revision goes up so the home rebuilds. Called by discovery's dedicated thread; montarContinuar does network and cannot run on the drawing.
void cat_trocar_continuar(const CatItem *lista, int qtd);

// Swaps items AND rows at once. It has to be a single call: with two, the drawing
// thread catches a frame with the new rows pointing to the old items, and the window (ini,n) falls
// outside the vector.
// SWAPS ONLY THE LIST OF ROWS, keeping the items where they are.
//
// The rows are windows (ini,n) into the item vector, so reordering them, filtering some or changing
// the limit does NOT require touching the items; and therefore requires no new network
// fetch. It exists to separate "refetching" from "rebuilding": a change of order, collection or
// limit is only a rebuild, and triggering a whole discovery cycle because of it was what made
// the home load one catalog, swap it for another and only then settle in the right order.
//
// Same discipline as cat_definir_tudo, so no lock is needed: it zeroes the
// count first (the drawing sees zero rows for one frame), fills it in, and only
// then raises the count. The items do not move, so the windows stay
// valid the whole time.
void cat_republicar_fileiras(const CatFileira *fils, int nNovas);

// Signature of what the home draws (rows + identity of the items). Discovery compares the
// candidate's with the screen's and ONLY publishes if it changed.
unsigned long cat_assinatura(void);
unsigned long cat_assinatura_de(const CatItem *lista, int qtd,
                                const CatFileira *fl, int nf);
void cat_definir_tudo(const CatItem *lista, int qtd,
                      const CatFileira *fils, int nFils);


// Replaces the episodes of ONE title. Called when the detail opens.
void cat_definir_episodios(int indiceItem, const CatEp *lista, int n);
// Only the post-credits scene bit (TMDB 179430/179431), by the title's id.
void cat_marcar_pos_creditos(const char *imdb, int pos);
// Cache a resolved cast ID only if title and person still match; no other edits.
int cat_elenco_tmdb(int indice, const char *imdb, const char *tipo,
                    const char *nome, long tmdb);

// Replaces ONE item, keeping the rest. Used when the detail opens and brings cast,
// direction and seasons that the row's catalog did not have.
void cat_atualizar_item(int indice, const CatItem *novo);
// The same, but the season tabs (temporadas/nTemporadas) stay as the item
// ALREADY has them, read under the lock. For the enrichment tail (cast, artwork) of the
// detail, which runs after releasing the episodes thread: a newer thread for
// the same title may have published another list with other tabs (#372).
void cat_atualizar_item_sem_abas(int indice, const CatItem *novo);
// Copy of the item `indice` under the publishers' lock; 0 if the index does not exist.
// For threads outside the drawing (the cat_item() pointer is only valid in the frame).
int  cat_copiar_item(int indice, CatItem *saida);
// Only the synopsis (and the title, if empty) of `indice`, if it is still `imdb` and
// does not have a synopsis yet. It touches nothing else. 1 = it wrote.
int  cat_completar_sinopse(int indice, const char *imdb, const char *sinopse,
                           const char *titulo);
// Casa (2026-12-15): swaps the synopsis only while it is still `antiga` (a plot in a language nobody asked for).
int  cat_trocar_sinopse(int indice, const char *imdb, const char *antiga, const char *sinopse);
// Logo, ano, nota e elenco primarios, apenas onde faltam; revalida id+tipo.
int  cat_completar_basico(int indice, const CatItem *item);
// Localized text of `indice` (title, synopsis, logo, background), if it is still
// `imdb`. An empty field does not erase; nothing else in the item is touched. 1 = it changed.
int  cat_aplicar_localizado(int indice, const char *imdb, const char *titulo,
                            const char *sinopse, const char *logo, const char *fundo);

// Titles similar to `indice`: same type (movie/series) and at least one genre in
// common, the highest-rated first. Returns how many it wrote.
//
// The addon protocol has no "similar" endpoint; Cinemeta does not have one and
// Xperience only offers "More Like X" for the owner's recent titles, not for an arbitrary one.
// Crossing the genre within the catalog that is already loaded answers at once, with no
// network, and is accurate enough for the row to be worth it.
int           cat_similares(int indice, int *saida, int max);

// Quantas vezes o catalogo INTEIRO foi trocado. Muda => todo indice guardado
// fora daqui deixou de valer, e as faixas de episodio foram zeradas.
unsigned      cat_revisao(void);
// Rises whenever any episode track is erased (block swap OR the return of the common episode vector, which does NOT touch cat_revisao). Whoever shows a series' list rebuilds
// when it changes and his list is empty.
unsigned      cat_geracao_episodios(void);
// CONTENT version of the episodes: it rises on EVERY write (redefining the list, item taken out of the middle, zerarFaixas, wrap). For a cache derived from the
// episodes (expected source duration) to be recalculated in O(1); without asking the
// network for anything, unlike cat_geracao_episodios.
unsigned      cat_versao_episodios(void);
// Monotonic clock in ms, for the [perf] markers of the publication.
double        cat_relogio_ms(void);
// Rises on every change to ANY item (list mark, progress, new item, replaced or removed), besides every block swap. Cheap to read per frame; whoever derives a list from the catalog rebuilds only when it changes.
unsigned      cat_revisao_itens(void);
int           cat_n_episodios(int indiceItem);
const CatEp  *cat_episodio(int indiceItem, int i);   // circular index; NULL if the catalog is empty
// The id requested from the SOURCE addons for episode (t,e) of the item. IMDb series:
// "tt:T:E" (the video id is only valid if it is also "tt"); series from another id
// space ("kitsu:41370"): the video id that /meta brought, and failing that
// "<id>:<E>" (the Kitsu/MAL convention). t<=0 or e<=0 = no episode: returns the id
// of the title. 1 if it wrote something.
int           cat_id_stream(int indiceItem, int t, int e, char *dst, unsigned tam);
// Exact-identity lookups are accepted only after the final episode list has
// replaced any provisional early list. Conflicting assignments return 0.
int           cat_episodios_finais(int indiceItem, const char *id);
int           cat_episodio_tvdb(int indiceItem, const char *id, int t, int e);
int           cat_episodio_tvdb_qualquer(int indiceItem, const char *id, int t, int e);
int           cat_episodio_existe_final(int indiceItem, const char *id, int t, int e);
int           cat_episodio_por_tvdb(int indiceItem, const char *id, int tvdb,
                                    int *t, int *e);

#endif
