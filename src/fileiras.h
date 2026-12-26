// Home rows: the choice the person makes ON THE TV.
//
// Until now the order and hiding of the rows only existed when they came from the ACCOUNT
// (catordem.c), and the native app had no screen at all: to change the TV home you had to open
// the phone app. Here live the four things the Settings screen now offers: the ROW LIMIT, the
// ORDER, the on/off switch per row, and the shape and size of each row's card.
//
// NONE OF THIS IS SENT TO THE ACCOUNT, and it is not forgetfulness or half-done work. The guard
// is written at the top of catordem.h: the list the TV can build is SMALLER than the real one
// whenever an addon takes time to answer, and pushing it back would erase the person's setup on
// their other devices. This was measured as `{"localItems":54,"remoteItems":43}` on every startup
// on the OLED65C9. That is why the choice made here is LOCAL, it lives in dados_dir()/fileirasui.txt
// and WINS over the account's when one exists.
//
// FOR WHOEVER "COMPLETES THE SYNC" LATER: what is missing is not the push call. It is a COMPLETE
// list of catalogs to push: while the TV only knows the addons that answered in this startup, every
// push erases what it did not see. Without solving that, adding the send swaps a local feature that
// works for a silent data loss on the other devices.
#ifndef NV_FILEIRAS_H
#define NV_FILEIRAS_H

// 64 like PREF_MAX in descoberta.c and CATORD_MAX in catordem.c. Xperience alone declares 605
// catalogs: the Settings screen lists the FIRST 64 in the effective home order, which are the only
// ones competing for the (at most 16) drawn positions. Listing hundreds in a D-pad list would be
// unusable, and the rest would never come close to becoming a row.
// How many rows the Settings sheet can LIST for the person to sort.
//
// It was 64 and became too small when the per-addon quota (descoberta.c) started letting every addon
// declare: in that measurement 135 catalogs were declared, and those of the addon read last (Bingecat)
// did not make it into the list. So, besides not showing on the home screen, they could not even be
// TURNED ON, which is the other half of the report.
//
// 192 DID NOT COVER IT, and the symptom came back in a different form. Measured on the C9 on
// 15/09/2026: the account declares 279 catalogs, `fileirasui-p1.txt` had exactly 192 lines (the cap,
// full), and SIX rows that were drawn on the home screen (In Theaters, Dragon Ball (film and series),
// Evangelion (film and series) and Ghost in the Shell) were not on the rows screen. They could not be
// moved or turned off. The owner's report was exactly that: "algumas fileiras que aparecem na home sao
// diferentes das que estao na tela de reordenar" (some rows on the home screen differ from the ones on
// the reorder screen).
//
// 320 is today's cap (~96 KB of table, ~38 KB of file), but the number alone never solves it: Xperience
// declares 605 catalogs on its own. That is why fil_registrar now EVICTS a disposable entry when the
// table fills up, instead of silently refusing the new one: the rule is there.
// 768 since 20/09/2026: the owner's C9 filled the 320 with Xperience alone (283 lines, all with a shape
// that came from the account and so counted as "chosen"), and the eviction had nothing to evict. ~230 KB
// of table; it fits on both targets.
#define FIL_MAX      768
#define FIL_CHAVE   192
#define FIL_TITULO   96

// Row limit of the home. 7 is the owner's request; the cap is CAT_FIL_MAX (40, the desktop browser's),
// and below 3 the home stops being a home.
// It was 16. Above FIL_LIMITE_SEGURO (the old cap, which ran on a real TV) the Settings screen shows the
// memory warning and the safe mode (seguro.h) starts watching the change.
#define FIL_LIMITE_MIN     3
// The cap on TVs (webOS, Tizen, .wgt, .tpk). It is also the historical number that the 1.6 news screen shows.
#define FIL_LIMITE_MAX_TV 40
// ANDROID: "Ilimitado" (owner, 2.0.4). It is not infinite: it is the largest value the structure can hold
// (CAT_FIL_MAX 224 minus the fixed ones), and Ajustes shows it as "Ilimitado". In practice no account turns on
// 200 catalogs, so the queue (FIL_NA_FILA) stops appearing; it only comes back above 200 turned on.
// MEMORY ACCOUNT, for 100 rows with 24 items: 2400 CatItem x 15.6 KB = ~37 MB of published catalog. When the
// catalog is swapped, the new block and the old one coexist for a frame (retire, catalogo.c): ~75 MB peak. The
// round of requests is sliced into CAT_RODADA_MAX (24) rows, so the thread buckets add up to at most
// 24 x 375 KB = ~9 MB, whatever the limit.
#ifdef NV_ANDROID
#define FIL_LIMITE_MAX    200
#define FIL_LIMITE_ILIMITADO FIL_LIMITE_MAX
#else
#define FIL_LIMITE_MAX    FIL_LIMITE_MAX_TV
#endif
// Casa (18/12/2026): Reddit B6, "add-on catalogs I add never show up". With 7 rows a fresh install already
// fills the home with the default catalogs, and every catalog of a newly added add-on lands past the limit.
// On Android the default is the old safe cap (16, no memory warning); TVs keep the owner's 7. A limit
// already saved on disk (fileirasui-p<N>.txt) is kept: only profiles that never saved one get 16.
#ifdef NV_ANDROID
#define FIL_LIMITE_PADRAO 16
#else
#define FIL_LIMITE_PADRAO  7
#endif
// Up to here it is what was always allowed without a warning.
#define FIL_LIMITE_SEGURO 16
// Above this the change goes into the safe mode journal (it reverts on its own if the app crashes right after).
#define FIL_LIMITE_VIGIADO 12

// Card shapes the home ALREADY implements (the TipoFileira enum of home.h). The Settings screen only offers what
// the drawing knows how to do, and the translation to TipoFileira happens in home.c, the only place that knows the
// measurements.
typedef enum {
  FIL_TIPO_AUTO = 0,   // how the home decides today (catalog name + prefs)
  FIL_TIPO_CARTAZ,     // FILEIRA_NORMAL   — cartaz em pe 2:3
  FIL_TIPO_DESTAQUE,   // FILEIRA_DESTAQUE — arte deitada grande
  FIL_TIPO_COLECAO,    // FILEIRA_COLECAO  — deitada intermediaria
  FIL_TIPO_SERVICO,    // FILEIRA_SERVICO  — deitada compacta
  FIL_TIPO_TOP10,      // FILEIRA_TOP10    — ranking
  // It stays at the end so as not to change the numbers already saved for the types above.
  FIL_TIPO_DESTAQUE_QUADRADO, // FILEIRA_DESTAQUE_QUADRADO — 4:3 maior
  // Issue #201: the large-numeral ranking that Dinamica only gave to the first "Top"/"Em alta" catalog in Automatico is
  // now selectable on any catalog row and in any layout. At the end for the same reason.
  FIL_TIPO_RANKING,           // FILEIRA_TOP10_NUM: large numeral next to the poster
  // The landscape strip with the title inside that Dinamica alternates with the poster in Automatico. Drawn in any layout
  // (home.c does not tie it to Dinamica); it just had no number to be chosen by. At the end for the same reason.
  FIL_TIPO_LARGA,             // FILEIRA_LARGA: 16:9 with the name inside the card
  // The two LARGER sizes of Destaque 4:3 (owner, 01/10: "o maior do tamanho dos cards da Apple TV", the largest card size
  // of Apple TV). The same shape (FILEIRA_DESTAQUE_QUADRADO), only wider and taller: the factor lives in fil_tipo_fator. At
  // the end for the same reason as the others: the saved 6 still means the usual 4:3.
  FIL_TIPO_DESTAQUE_QUADRADO_M, // 4:3 x1,25 — dois cards e meio por tela
  FIL_TIPO_DESTAQUE_QUADRADO_G, // 4:3 x1,5  — dois cards e um pedaco
  // The three rows of 06/10 (owner: "3 fileiras novas bonitonas", three nice new rows). At the end for the same reason:
  // the saved number of the types above does not change.
  FIL_TIPO_LINHA_TEMPO,  // FILEIRA_LINHA_TEMPO — cartazes por ano sobre a linha animada
  FIL_TIPO_FICHA,        // FILEIRA_FICHA: poster with the details (year, rating, synopsis) alongside
  FIL_TIPO_PALCO,        // FILEIRA_PALCO — o foco grande no centro, vizinhos menores
  FIL_TIPO_REDONDA,      // FILEIRA_REDONDA — avatar circular com o nome embaixo (fileiras de pessoas)
  // "Herói" (#205): FILEIRA_HEROI, a single card the size of the row, with background, badge, title and two lines. At the
  // end for the same reason as the others.
  FIL_TIPO_HEROI,        // source: the row itself; Nuvio Legacy curation; random draw
  // 14/10 (owner): "o pôster só que do tamanho do grande tipo o 3:4 grande", the poster only, the size of the large type, the
  // 3:4 large, with more information at the base and the veil in the dominant color. At the end, for the same reason: the saved
  // number of the types above does not change.
  FIL_TIPO_POSTER_GRANDE, // FILEIRA_POSTER_GRANDE: large 3:4 poster with details at the base
  // 16/10 (owner): "Hero dividido", split hero: the focus panel on the left, the queue on the right. At the end for the same reason.
  FIL_TIPO_HEROI_DIVIDIDO, // FILEIRA_HEROI_DIVIDIDO — painel deitado com a ficha + cartazes
  // owner: "esse estilo de fileira pode ter 3 tamanhos tb", this row style can have 3 sizes too. The usual large poster
  // (FIL_TIPO_POSTER_GRANDE, 16) stays as the MEDIUM one; the other two go at the end, like the larger 4:3s, so the saved number does not change.
  FIL_TIPO_POSTER_GRANDE_P, // FILEIRA_POSTER_GRANDE x0,8  — menor, uma linha de sinopse
  FIL_TIPO_POSTER_GRANDE_G, // FILEIRA_POSTER_GRANDE x1,25 — maior, tres linhas de sinopse
  FIL_TIPO_N
} FilTipo;

// Row card size, as a factor over the type's measurement. It is not a px measurement because each shape has its own: a factor
// keeps the proportion measured in the web app instead of inventing a second set of numbers.
typedef enum {
  FIL_TAM_COMPACTO = 0, FIL_TAM_PADRAO, FIL_TAM_GRANDE, FIL_TAM_N
} FilTam;

const char *fil_tipo_rotulo(int t);
const char *fil_tam_rotulo(int t);
float       fil_tam_escala(int t);
// SIZE factor that the shape itself carries: 1 for all, except the two larger 4:3 Destaques (1.25 / 1.5) and the smaller/larger
// Pôster grande (0.8 / 1.25). It multiplies the row's Size factor (fil_escala).
float       fil_tipo_fator(int t);

// WHERE THE ROW CAME FROM. Without this the Settings screen lists fifteen loose names and there is no way to tell that "A24" is a
// collections group, that "Popular" is a Cinemeta catalog, or that "Entre amigos" comes from no addon at all: that was exactly the
// report ("mostre o que e lista e o que e catalogo", show what is a list and what is a catalog).
//
// IT COMES FROM THE KEY, not from a new field in the file. The three origins are already encoded in it and always were: the rows the
// app builds itself have a SYNTHETIC key (fixed, written in home.c), a collections group has the `collection_` prefix that
// col_chave_grupo writes, and everything else is the homeCatalogKey of a catalog declared by an addon. Deriving instead of storing
// means fileirasui.txt of whoever already uses the app stays valid byte for byte, and the classification cannot go stale.
typedef enum {
  FIL_ORIGEM_APP = 0,   // Continuar assistindo, Entre amigos, Retomar agora
  FIL_ORIGEM_COLECAO,   // grupo de colecoes (chave collection_<id>)
  FIL_ORIGEM_CATALOGO,  // catalogo declarado por um addon
  FIL_ORIGEM_N
} FilOrigem;

// Pure: it only looks at the key. An empty key counts as FIL_ORIGEM_APP, which is the same conservative treatment formaFixa already gave.
int         fil_origem_de(const char *chave);
const char *fil_origem_rotulo(int origem);   // "Do app" | "Coleção" | "Catálogo"
// File name in art/icones for the badge of this origin. These are REAL icons (SVG from the web app, rasterized), not hand-drawn
// shapes: see gfx_icone.
const char *fil_origem_icone(int origem);
// Sentence explaining the origin in the help area, already in Portuguese.
const char *fil_origem_ajuda(int origem);

// --- highlight ----------------------------------------------------------------
// WHAT FEEDS THE home's HIGHLIGHT. Three answers, and the third is the one the owner asked for
// ("poder substituir e colocar o que quiser la", being able to replace it and put whatever I want there):
//   ""   automatic: the first titles of the catalog, as it always was
//   "*"  random draw from the catalog
//   ...  the key of ONE row: the highlight now shows that row's titles
//
// The key may point to a row that no longer exists (addon removed). Whoever reads it treats that as
// "automatic" instead of erasing the choice: the addon may come back, and erasing it silently would make
// the preference vanish without anyone asking.
const char *fil_hero_fonte(void);
void        fil_definir_hero_fonte(const char *chave);
// Casa: segunda fonte, misturada com a primeira ("" = nenhuma).
const char *fil_hero_fonte2(void);
int         fil_alternar_hero_fonte2(const char *chave);

// --- limite ------------------------------------------------------------------
int  fil_limite(void);
// What is SAVED, without the safe profile's cap. fil_limite() is what the home uses; the Settings screen shows
// and edits this one, otherwise editing during the safe profile would write the emergency cap over the person's choice.
int  fil_limite_gravado(void);
// Cap for THIS session only (0 = no cap). The safe profile (seguro.h) uses it so the home builds fewer rows
// without touching fileirasui-p<N>.txt.
void fil_definir_teto_sessao(int teto);
// THE STEP OF THE SETTINGS SELECTOR. On TVs, 1 at a time between 3 and 40. On Android (2.0.4) the step after 40
// is "Ilimitado" (FIL_LIMITE_MAX): nobody presses the arrow 160 times, and going back from Ilimitado drops to 40.
int  fil_limite_passo(int v, int dir);
// 1 when going from `de` to `para` asks for the memory sheet (above FIL_LIMITE_SEGURO, going up). On Android never:
// there the sheet became a hint in the line's text, and the safe mode journal keeps watching the same way.
int  fil_limite_pede_aviso(int de, int para);
// 1 when `v` should appear as "Ilimitado" (Android only).
int  fil_limite_ilimitado(int v);
// When LOWERING the limit, the turned-on rows that ended up beyond it become "fora da home" (hidden), not queue.
// The owner's decision; see the comment at the definition.
void fil_definir_limite(int n);
// THE ARROW ON THE SETTINGS SCREEN (issue #197): each step only changes the number; whoever ended up beyond the FINAL
// value becomes "fora" in fil_confirmar_limite, called when the row edit ends. With no burst in progress, confirming does nothing.
void fil_ajustar_limite(int n);
void fil_confirmar_limite(void);

// --- on the home, in the queue, out --------------------------------------------------
// THE ORDER AND THE QUEUE. The first `limite` turned-on rows, in local order, are the ones the home builds; the turned-on
// ones after that are IN THE QUEUE and come in by themselves when someone before them is removed; the hidden ones are out.
// There is no new field in the file: it is the same order and the same `oculta` as always, read another way, and that is
// how the queue survives the old file byte for byte.
typedef enum { FIL_NA_HOME = 0, FIL_NA_FILA, FIL_FORA } FilEstado;
int  fil_estado(int i);
// Reconcile the account collection identities immediately, including an empty
// authoritative snapshot. Only removed collection rows are pruned; local
// catalogue/app choices and styles on surviving collection IDs remain intact.
void fil_colecoes_reconciliar(const char *const *chaves,
                              const char *const *titulos,
                              const int *ocultas, int n, int autoritativo);
int fil_copiar_chaves(char (*saida)[FIL_CHAVE], int max);
// Complete known-row projection of account order/visibility. Personal local
// order and preferences survive; remote flags are kept only in memory.
void fil_conta_reconciliar(const char *const *chaves, const int *ocultas,
                           const int *emColecao, int n);
void fil_colecao_catalogo_removido(const char *chave);
void fil_colecao_catalogo_restaurado(const char *chave);
// Scope only account-derived automatic flags; does not clear personal settings.
int fil_conta_dono(const char *usuario);
int  fil_linha_sem_addon(int i); // #327: no turned-on addon declares this catalog any more
int  fil_adicionada_na_tv(const char *chave); // #327: adicionada a mao, vence a colecao
int  fil_estado_chave(const char *chave);   // -1 = desconhecida
int  fil_n_na_home(void);
int  fil_n_fila(void);
int  fil_n_capacidade(void); // catalogue slots used, excluding app/collections
// Turns it on and puts it at the end of the turned-on block. Returns the NEW index (the row moves) and writes into `estado`
// where it landed: NA_HOME when it fit, NA_FILA when the home was full. Whoever calls shows "home cheia" (home full) in that case.
int  fil_adicionar(int i, int *estado);
void fil_remover(int i);
// Turned on beyond the limit and NOT put in the queue by the person becomes "fora". Called when the sheet opens. See the
// definition for the protection of the guaranteed slot.
void fil_normalizar(void);

// --- profile and pruning -----------------------------------------------------------
// The choice is PER PROFILE (fileirasui-p<N>.txt; 0 = the old file, which seeds the first file of profile 1, and only that).
// Called when the profile changes.
void fil_definir_perfil(int perfil);
// Bumps on every real profile switch (#294): snapshots taken for the previous
// profile are stale once this changes.
unsigned fil_perfil_geracao(void);

// #392: is the list of addons that descoberta holds from this profile? 0 (package, no account) counts; a profile whose account
// sent the list (addons_perfil_da_lista) different from the profile of the rows, does not: in the window after a switch the list
// is still the one from the profile that left, and registering its catalogs in the new profile's file would evict that profile's
// rows and add the other one's.
int fil_lista_e_deste_perfil(int perfilDaLista);

// #392: SNAPSHOT OF ONE PASS. descoberta takes the snapshot (the list's in-use profile + the generation of the rows' profile) when
// it reads the list and registers with it: the comparison against the current state is made INSIDE the registration mutex, so a
// stale pass (the profile switch happened while it was running) is refused atomically.
typedef struct { int perfilLista; unsigned geracao; } FilPassada;
FilPassada fil_passada_ler(void);
int  fil_passada_valida(const FilPassada *p);
void fil_registrar_de(const FilPassada *p, const char *chave, const char *titulo,
                      const char *addon, const char *conteudo, int itens);
void fil_registrar_se_couber_de(const FilPassada *p, const char *chave,
                                const char *titulo, const char *addon,
                                const char *conteudo);
// Removes from the list the catalogs of addons that are no longer on the account. `ids` and `bases` are the manifest ids and base
// URLs of the CURRENT addons; it only holds after all the manifests of the round have been read. `perfilDaLista` is the profile whose
// ACCOUNT sent that list (addons_perfil_da_lista): if it differs from this choice's profile, or is 0, nothing is pruned. Incomplete
// identity postpones the cleanup. A confirmed uninstall erases the lines and their local choices; an addon that is merely turned off
// keeps them. Returns how many left.
int  fil_podar_catalogos(const char *const *ids, const char *const *bases, int n,
                         int perfilDaLista);
// Production variant: the caller protects the version with addons_travar_lista.
// A list swapped later invalidates the authority, even during pending manifests.
int  fil_podar_catalogos_de(const char *const *ids, const char *const *bases, int n,
                            int perfilDaLista, unsigned versao);
// Only confirms absence after the complete list of this profile. To clean collection references with an explicit owner; without
// id/base, the source is preserved.
int  fil_addon_ausente(const char *id, const char *base);

// #319: marks (in memory only) the catalog lines whose addon left the account or was turned off, so they do not take a slot from
// the limit nor appear on the home screen. `ativos[k]` = addon k turned on. Returns how many lines changed state.
// #204: `chaves[0..n)` = the catalogs the manifests read DECLARE NOW (call BEFORE the registration of the cycle). A catalog line not on
// the list, with no explicit choice by the person, becomes evictable when the table fills; if they are more than 25% of FIL_MAX, they
// leave right away. Returns how many left.
int  fil_marcar_declaradas(const char *const *chaves, int n, int perfilDaLista);

int  fil_marcar_sem_addon(const char *const *ids, const char *const *bases,
                          const int *ativos, int n, int perfilDaLista);

// The addon (manifest id, or base when there is no id) is NEW for this profile on this TV: none of its rows came from the profile's file
// and none carries a choice. This is what decides the guaranteed slot (cota_vaga_garantida, cotacat.h).
int  fil_addon_novo(const char *id, const char *base);

// --- registration of the rows that EXIST --------------------------------------
// Called by whoever builds the list (descoberta.c with the declared catalogs, home.c with the collection groups). Idempotent, and the
// FIRST registered name is the one that stays: see the note inside fil_registrar. It exists because the Settings screen also has to show
// the TURNED-OFF rows: without the registration, turning one off would be irreversible from the TV, since it stops appearing in cat_fileira().
//
// `addon` is the NAME of the addon that declares the catalog ("Xperience"); `conteudo` is the catalog's "movie"/"series"; `itens` is how many
// titles the row has NOW (-1 when whoever registers does not know yet: discovery registers the candidates before asking for any of them).
// The three are empty/-1 for what is not a catalog, and the three can arrive from two different registrars: whoever knows first fills them in.
//
// THESE THREE DO NOT GO TO THE FILE, on purpose, for two reasons:
//   1. The format of fileirasui.txt is positional by tab with the title at the end; adding fields would make the file of whoever already uses
//      the app get DISCARDED line by line (see carregar), losing order and on/off.
//   2. `itens` changes every sync cycle. Writing it here would rewrite the file and bump `revisao` for nothing: the same defect that the
//      blinking name had already caused. That is why none of the three marks `registroSujo`.
void fil_registrar(const char *chave, const char *titulo,
                   const char *addon, const char *conteudo, int itens);

// The same as fil_registrar, but it NEVER evicts: with the table full the new key stays out, silently. It is for the catalogs that
// descoberta.c's per-addon quota did not read in this round (issue #126, Ultra MAX with 174 catalogs and 32 of quota): they enter the
// list so the person can choose one, and choosing is what makes the quota of the following round read it. They do not take anyone's slot.
void fil_registrar_se_couber(const char *chave, const char *titulo,
                             const char *addon, const char *conteudo);

// Did the person CHOOSE this row on the TV? Returns its position among the turned-on ones (0 = first) when it is on the home screen by
// local choice (turned on and within the limit, or put in the queue by the person), and -1 when not (unknown, hidden, or turned on only
// because it joined at the end). It is the question that descoberta.c's declaration quota asks before deciding which catalogs of a big
// addon to read. Explicit additions and queue placement retain this priority even when quota-excluded; unavailable catalogs still consume no Home slots.
int fil_escolhida(const char *chave);

// Saves what fil_registrar accumulated, if anything. Call ONCE at the end of the sweep that registers: registering 64 new keys with a write
// on each one is 64 rewrites of the file on the first startup, and on webOS each one also goes through the flush of dados.c. The mutations of
// the Settings screen keep writing right away: there it is one key press, one write.
void fil_gravar_registro(void);

int         fil_n(void);
const char *fil_chave(int i);
const char *fil_titulo(int i);
int         fil_linha_oculta(int i);
int         fil_linha_tipo(int i);
int         fil_linha_tam(int i);
// Origin of this line, and what goes with it. `fil_linha_addon` returns "" when no registrar knew how to say (an addon that left the account, a row
// read only from the file); `fil_linha_conteudo` returns "Filmes"/"Séries"/""; `fil_linha_itens` returns -1 when the row has not been built in this session yet.
int         fil_linha_origem(int i);
const char *fil_linha_addon(int i);
const char *fil_linha_conteudo(int i);
int         fil_linha_itens(int i);
// `fil_linha_na_home`: the last home that was built had this row.
// `fil_linha_vista`: some registrar saw it in this session. A catalog that discovery declared but the limit cut has vista=1 and naHome=0; a line from an addon
// that is gone has both zeroed and the sheet marks it "Fora da Home".
int         fil_linha_na_home(int i);
int         fil_linha_vista(int i);
// 0 when the card SHAPE is NOT a choice for this row: "Continuar assistindo" takes the shape from `continueWatchingCardStyle`, and the friends' feed needs
// the card with authorship. A collection group ACCEPTS, but only its own shapes (landscape, square, poster; see fil_estilos).
int         fil_aceita_tipo(int i);

// --- mutacao (tela de Ajustes) ----------------------------------------------
void fil_alternar(int i);
// In a collection the cycle is only its own shapes (fil_estilos).
void fil_ciclar_tipo(int i);

// --- ROW STYLE from the poster menu (ctxmenu.c) ----------------------------------
// The same `tipo` that the Settings screen saves, in the same fileirasui-p<N>.txt: both screens read and write the same field, so they never disagree.
//
// The menu options for this key, in display order, with the Portuguese label (goes through i18n in the drawing). Catalog: ALL the FilTipo shapes:
// Automatico, Posteres, small, medium and large Paisagem, Faixa com titulo, Destaque 4:3 (and the medium and large), Ranking numerado and empilhado.
// Collection: Automatico (the shape the account sent), Paisagem, Quadrado, Poster (FIL_TIPO_COLECAO/DESTAQUE_QUADRADO/CARTAZ). App row: 0 options.
int  fil_estilos(const char *chave, int *tipos, const char **rotulos, int max);

// THE LINES OF THE STYLE MODAL. Shapes that differ only in SIZE share a single line (owner, 01/10: "Paisagem pequena/media/grande vira UM item", small/medium/large
// landscape becomes ONE item): the line states the shape's name and its sizes, from smallest to largest, and the modal picks the size with left/right. `nomes`
// is the full name of each size ("Paisagem grande"), in Portuguese; it is the preview's title. fil_estilos is this same list flattened, in the same order.
#define FIL_ESTILO_TAMS 3
typedef struct {
  const char *rotulo;
  int n;
  int tipos[FIL_ESTILO_TAMS];
  const char *nomes[FIL_ESTILO_TAMS];
} FilEstiloLinha;
int  fil_estilo_linhas(const char *chave, FilEstiloLinha *linhas, int max);
// The word for size k (0 small, 1 medium, 2 large) in Portuguese. The modal only draws the FIRST LETTER of the translation (P M G, S M L, K M G...).
const char *fil_estilo_tam_palavra(int k);
// The label for type `t` FOR THIS KEY: in a collection the number means another word (FIL_TIPO_CARTAZ is "Pôster", not "Cartaz em pé").
const char *fil_estilo_rotulo(const char *chave, int t);
// --- ORDER OF THE ITEMS in the collection row (2.0.5: "alem do estilo da fileira, ordenar elas por ano, ordem alfabetica, ordem da lista ou
// aleatorio", beyond the row's style, sort them by year, alphabetical order, list order or random) ---------------------------------------------------
// Applies to the row of a collection GROUP: its items are the folders. The chosen order belongs to the ROW (key collection_<id>), saved in the same
// fileirasui-p<N>.txt as the other options: it is local like them and never goes up to the account. Applied by the home build (col_ordenar_pastas, colecoes.c).
typedef enum {
  FIL_ORD_LISTA = 0,   // the collection's own order, the usual one
  FIL_ORD_ANO,         // newest folder first; no year at the end
  FIL_ORD_AZ,          // alphabetical order of the folder name
  FIL_ORD_ALEATORIA,   // shuffled; the seed comes from the build, not from the frame
  FIL_ORD_N
} FilOrdem;
int         fil_ordem(const char *chave);                 // FIL_ORD_LISTA padrao
int         fil_definir_ordem(const char *chave, int o);  // 0 fora de colecao
const char *fil_ordem_rotulo(int o);                      // pt; i18n no desenho

// One sentence, in Portuguese, saying what shape `t` is IN THIS key (goes through i18n in the drawing). It is the caption of the style modal's
// preview (ctxmenu.c).
const char *fil_estilo_ajuda(const char *chave, int t);
const char *fil_linha_tipo_rotulo(int i);
// Saves the row's shape. 0 when the key is not known, or fixed, or the type is not valid for it.
int  fil_definir_tipo(const char *chave, int t);
void fil_ciclar_tam(int i);
// Casa (2026-12-12): one style for several rows at once ("select several and give them all the same style"). Saves the shape `t` and the size `tam` in
// every line of `idx` with ONE write; -1 in either leaves that field alone, and a row with a fixed shape only takes the size. Returns how many rows changed
// or already had it.
int  fil_definir_estilo_varias(const int *idx, int n, int t, int tam);
// Swaps the line with its neighbor and returns its new index (the same one if it could not move). It is the "pick up and move" gesture of the reorder screen.
// Aligns the Settings list with the order the home draws. With no local order it reorders the screen's block in the home's order; with a local order the
// person's order stays and the new keys come at the end. Lines the home does not have stay where they were and get naHome=0: moving a collection that only
// builds late to the end would erase the position the person gave it (the sheet marks them "Fora da Home").
// A screen key the list does not know (table full) takes the slot of a dead line with no choice. `titulos` can be NULL: without it the rescued line shows
// the key until the next registration.
void fil_espelhar_ordem(const char *const *chaves,
                        const char *const *titulos, int n);
int  fil_mover(int i, int direcao);
// Moves the WHOLE block of an addon up or down, swapping with the whole neighboring block. Returns the new index of line `i`, or `i` if it could not move.
int  fil_mover_grupo(int i, int direcao);
// Reorders the whole list by addon: fixed app rows, collections, then catalogs grouped by addon name. Marks ordemLocal: the ordering is the person's choice.
void fil_ordenar_por_addon(void);

// --- consulta por chave (descoberta.c e home.c) ------------------------------
int   fil_oculta(const char *chave);
int   fil_tipo(const char *chave);    // FIL_TIPO_AUTO when none was chosen
float fil_escala(const char *chave);  // 1.0 when none was chosen
// The factor the row would have WITH the shape `t`: its Size times the shape's factor (fil_tipo_fator). This is what the modal's preview needs: the focused
// shape has not been saved yet. fil_escala(chave) == fil_escala_tipo(chave, its type).
float fil_escala_tipo(const char *chave, int t);

// 1 when a saved LOCAL order exists. Without it, fil_unir is the identity and the account's order (catordem.c) keeps working on its own.
int  fil_tem_ordem(void);

// Goes up on every change to this choice. Whoever caches the list of rows rebuilds when this number changes: without this, turning a row off in Settings would
// only take effect after the network swapped the catalog, which is the same defect the preferences signature of home.c already had.
unsigned fil_revisao(void);

// The rule, in the same format as catordem_unir: it receives the keys in the order they already have and writes into `saida` their INDICES in the final order:
// first the ones the local choice knows, in local order; then all the others, at the end, in the original order. Nothing is discarded.
int  fil_unir(const char *const *chaves, int n, int *saida, int max);

// Forgets the choice and the registration. Call on logout together with the rest: the home belongs to the account of whoever signed out.
void fil_esquecer(void);
// Reload the active profile after its cloud preferences were restored.
void fil_recarregar(void);

// ONE-TIME CLEANUP OF #197 (see the definition): undoes, only in a file with the exact pattern of the defect, the burst of the limit and the catalogs beyond the
// quota that came in turned on. `contaLigadas` are the keys the ACCOUNT's order has and did not turn off. Runs once per profile file (mark "migracao 197");
// returns how many lines changed.
int fil_migrar_197(const char *const *contaLigadas, int n);

#endif
