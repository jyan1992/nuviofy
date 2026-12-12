// LISTS: the third section of the Library, next to "Salvos" and "Coleção".
//
// WHAT A LIST IS HERE. It is not a title nor an addon catalog: it is a NAMED SET that
// someone put together, such as a Trakt list, a collection folder of the Nuvio account,
// or one of the five Simkl states. The Library already knew how to show TITLES; what was
// missing was showing the lists themselves, opening one, and deciding whether it stays
// pinned here or becomes a row on the Home.
//
// WHERE EACH SOURCE COMES FROM, measured in the code that already exists:
//
//   TRAKT: the owner's PERSONAL lists (/users/me/lists, needs the token) and the PUBLIC
//          lists of anyone (/search/list, /lists/trending, /lists/popular). These three
//          only need the APP's client id, as the web does in buildTraktHeaders and as
//          descoberta.c already does in /lists/<id>/items.
//   NUVIO: the collection folders of the account (colecoes.c, fed by sync_pull_collections).
//          There is no network here: they are already in memory.
//   SIMKL: Simkl has NO named lists in its API. What it has are the FIVE TRACKING STATES
//          (/sync/all-items/<tipo>/<estado>). They are real lists and belong to the owner,
//          but they are not "Simkl lists" in the Trakt sense, and this difference shows on
//          screen instead of being hidden. Without the link made in Ajustes there is no
//          token and the source says so, instead of showing an empty tab.
//
// REQUEST COUNT. This runs on a TV: each tab costs AT MOST ONE request (Trakt: one; Nuvio:
// zero; Simkl: zero to LIST, since the five states are fixed and only the one the person
// opens is downloaded). Opening a list costs one page request.
#ifndef NV_LISTAS_H
#define NV_LISTAS_H
#include "catalogo.h"
#include "colecoes.h"

// How many lists the screen shows from a source (or from a search). Trakt returns up to 30
// per page and there is no paging on screen: scrolling through 60 list cards with a D-pad
// is already more than anyone does sitting down.
#define LST_MAX      64
// Pinned to the Library. A small cap on purpose: it is a screen of shortcuts, not a second
// catalog, and each pinned list becomes a line in the profile file.
#define LST_FIX_MAX  24
// Context-menu batch size. Simkl list storage grows with its full response.
#define LST_ITENS_MAX 120

typedef enum { LST_TRAKT = 0, LST_SIMKL, LST_NUVIO, LST_FONTE_N } LstFonte;

typedef struct {
  int  fonte;             // LstFonte
  char titulo[128];
  char autor[64];         // owner of the list on Trakt; "" for the other sources
  char descricao[192];
  long traktId;           // numeric id of the list on Trakt; 0 for the others
  char colId[96];         // id da pasta de colecao (Nuvio)
  char estado[16];        // estado do Simkl ("plantowatch", "watching", ...)
  char midia[8];          // "MOVIE" | "TV": see the note on type in listas.c
  int  itens;             // -1 when the source does not say
  int  curtidas;          // so o Trakt informa; -1 caso contrario
} LstLista;

// --- lifecycle -----------------------------------------------------------------------
// Reads the pinned ones of the ACTIVE profile (perfis_ativo()) and reapplies those that go
// to the Home. Idempotent; call it when opening the Library.
void lst_iniciar(void);
void lst_abrir_sessao(void); // cancela resultados antigos e recarrega fixadas sem apagar arquivos
// Releases what is in MEMORY, without touching the file. The next read reloads from disk,
// and the lst_esquecer/lst_iniciar pair is exactly what an app restart does, which is how
// the test uses it.
void lst_esquecer(void);
// LOGOUT: releases the memory AND DELETES the file of the active profile. The pinned lists
// belong to the account that signed out; leaving them on disk would return them to the next
// person who used the same profile, and that person's Trakt list row would stay on the home,
// the same defect that trakt_esquecer exists to prevent.
//
// A LINE IS MISSING FOR THIS TO HAPPEN ON ITS OWN, and it lives in the logout of ajustes.c,
// next to `fil_esquecer()`:
//
//     fil_esquecer();
//     lst_esquecer_conta();      // <- this one
//
// I tried hooking it into fil_esquecer to avoid touching ajustes.c, and it BROKE
// tests/fileiras.sh: that test compiles fileiras.c ALONE, with test doubles of
// dados_gravar/dados_ler, precisely to avoid dragging in network or disk, and its header
// says so. A dependency from fileiras.c to here would undo that guarantee, which is worth
// more than the convenience of not editing another file.
void lst_esquecer_conta(void);

// --- list catalog --------------------------------------------------------------------
// Requests the lists of `fonte`. Does not block: it starts a thread when there is network
// work to do and returns at once. Repeating the same source with the result in hand does
// not redo the request.
void lst_pedir(int fonte);
// Searches the PUBLIC lists of Trakt. An empty `termo` requests /lists/trending.
void lst_buscar(const char *termo);
// The PINNED ones of the profile, in place of a source. No network.
void lst_pedir_fixadas(void);

int  lst_carregando(void);
int  lst_n(void);
const LstLista *lst_lista(int i);
// Reason why the list came back empty, already in Portuguese and ready for i18n: "" = no
// reason to show (it came back full, or it is still loading).
const char *lst_aviso(void);

// --- fixar e levar para a Home -----------------------------------------------
int  lst_fixada(const LstLista *l);
int  lst_na_home(const LstLista *l);
// Pins (or unpins) in the Library. Saves right away. Returns the NEW state.
int  lst_alternar_fixada(const LstLista *l);
// Turns the list on (or off) on the Home. Returns the NEW state.
//
// REUSES THE PATH THAT ALREADY EXISTS, and does not invent a second one: a Trakt list becomes
// a collection folder with source `prov="trakt"` + `traktLista`, which is exactly what the
// website editor saves (colecoes.c) and what desc_vertudo_fonte already knows how to fetch
// (descoberta.c, /lists/<id>/items). A Nuvio folder IS already a collection: what changes is
// only the on/off of its row in fileiras.c.
//
// SIMKL DOES NOT GO TO THE HOME, and the screen says why: the collection row can only ask for
// addon catalogs, TMDB or Trakt. Pushing Simkl there would require a fourth provider in
// descoberta.c, which is not this screen's business.
int  lst_alternar_home(const LstLista *l);
// 0 when this list cannot go to the Home, with the reason in `porque`.
int  lst_aceita_home(const LstLista *l, const char **porque);

// --- opening a list -------------------------------------------------------------------
// Starts loading the items of `l`. Trakt and Nuvio go through desc_vertudo_fonte /
// desc_vertudo_filtro; Simkl has its own thread (there is no Simkl provider in vertudo).
// `midia` overrides l->midia ("MOVIE"/"TV"). See the note on the single type per request
// in listas.c.
void lst_abrir(const LstLista *l, const char *midia);
int  lst_itens_n(void);
int  lst_item(int i, CatItem *dst);
int  lst_itens_carregando(void);
// Only for tests and captures: fake items in the open list; see listas.c.
void lst_teste_itens(const CatItem *v, int n);
// Requests the next page, when the source pages. No effect on Simkl (one pass only), and
// when the previous page came back short.
void lst_itens_mais(void);

// --- JSON reading, exposed for the tests --------------------------------------------
// Formats that Trakt returns for lists. All three carry the SAME list object; only what
// comes around it changes.
enum { LST_JS_MINHAS = 0,   // /users/me/lists -> [ {lista} ]
       LST_JS_ENVELOPE };   // /search/list, /lists/trending -> [ {"list":{...}} ]
// Replaces the table with what is in `json`. Returns how many entered.
int lst_ler_trakt(const char *json, int envelope);
// Items from Simkl's /sync/all-items/<tipo>/<estado> into `dst`. `serie` = 0 reads movies
// plus anime movies; 1 reads shows plus non-movie anime. Returns the count.
int lst_ler_simkl_itens(const char *json, int serie, CatItem *dst, int max);

// Name of the pinned-lists file of the active profile. Exposed so the test can prove WHERE
// it writes.
const char *lst_arquivo(void);

#endif
