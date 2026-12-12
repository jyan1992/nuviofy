#include "arteurl.h"
// SAVED: the "want to watch" list that survives the next startup.
//
// THE DEFECT THIS FIXES, and it is a big one. The "+" in the detail (app.c, detail_pediu_marcar) and
// the "Adicionar a biblioteca" of the poster menu (ctxmenu.c, OP_LISTA) did exactly three things:
//
//   biblioteca_alternar_lista(i)  -> only rebuilds the grid, stores nothing
//   trakt_watchlist(imdb, ...)    -> needs the Trakt token
//   cat_definir_na_lista(i, ...)  -> marks the item IN MEMORY
//
// None of the three writes to disk. And `CatItem.naLista` is erased at every republication of the catalog
// (cat_definir_tudo), which discovery does several times per cycle: the same reason contalib.c needed
// contalib_reconciliar. In other words: WHOEVER DID NOT HAVE TRAKT LINKED COULD NOT SAVE ANYTHING. The
// button lit up, the item entered the Library, and it vanished by itself at the first discovery cycle or
// when the app closed. No log, no error.
//
// This module is the missing backbone: a local list, written to salvos.txt by the same atomic dados_gravar
// the session uses, reapplied to the catalog by salvos_reconciliar on every frame. It does NOT replace Trakt
// or the account: it is the third source that falls on the SAME mark `CatItem.naLista`, together with Trakt's
// watchlist (descoberta.c) and the account's library (contalib.c).
//
// WHY NOT A FOURTH SURFACE. The owner's sibling app (tvOS) once had four "+" buttons writing to four different
// places, and the symptom was a saved title appearing on one screen and not on another. Here the rule is
// explicit: there is ONE reading destination (`CatItem.naLista`) and everyone writes to it. This module only
// guarantees that the mark survives the disk.
//
// WHERE IT STOPS: it does not talk to the network. Whoever publishes to Trakt is still app.c/ctxmenu.c, and
// whoever reads the account is still contalib.c.
#ifndef NV_SALVOS_H
#define NV_SALVOS_H

#include "catalogo.h"
#include <stddef.h>

// Cap of the local list. IT WAS 300 IN A STATIC ARRAY, and the 301st saved title was REFUSED: just one line in
// the log, with the "+" button lighting up the same way. The person saw exactly what the issue from
// Owlphibia29 describes: "o que eu adiciono agora nao aparece". Now the list lives on the heap and grows with
// use (~800 bytes per title, nothing allocated for whoever does not save), and this number is only the safety
// ceiling. When it is reached THE OLDEST entry of the local list LEAVES, never the one just saved, and the log
// says which one left.
#define SALVOS_MAX 2000

typedef struct {
  char id[24];        // IMDb ("tt0111161"). An empty value never enters the list.
  char tipo[8];       // "movie" | "series"
  char titulo[160];
  // Same ceiling as CatItem.poster (#433): a provider poster with a rating goes over 500 characters, and the silent
  // cut was a 404. The file is text with TAB, so a list saved earlier reads the same; only the memory grows, and
  // only per item.
  char poster[NV_ARTE_URL_MAX];
  char meta[96];      // "2002" or "2022 · 3 temporadas", as it comes from the catalog
  int  nota;          // imdb_rating em porcentagem; 0 = desconhecida
  long long quandoS;  // time(NULL) of the save, for "Salvo há 2 horas"
} SalvoItem;

// Which profile the list in memory represents (default 1). Switching profile empties the list and reads
// salvos-p<N>.txt of the new one. Call with perfis_ativo() before salvos_iniciar and at each profile switch.
void salvos_perfil(int perfil);
int  salvos_perfil_atual(void);
// The old list (salvos.txt) was adopted by a profile on this TV and has NOT YET GONE UP to the account: 1 is the
// profile in *perfil. After handing it to the account's journal, call salvos_migracao_conta_feita(), and it never
// repeats.
int  salvos_migracao_conta(int *perfil);
void salvos_migracao_conta_feita(void);

// Reads the profile's list. Call ONCE at startup, after dados_iniciar: without a data folder this is a silent
// no-op and the list starts empty (dados.c's log already explained why there is no folder).
void salvos_iniciar(void);

int  salvos_n(void);
// Rises at every change of the local list. Cheap to read per frame.
unsigned salvos_revisao(void);
const SalvoItem *salvos_item(int i);        // NULL fora da faixa

// 1 when `imdb` is in the LOCAL list. It does not answer for Trakt's watchlist nor for the account's library: for
// "is this title saved?" in the interface, the right one is still `CatItem.naLista`, which merges the three sources.
int  salvos_tem(const char *imdb);

// Adds or removes the title from the local list and WRITES. Idempotent in both directions. Returns 1 if the list
// changed.
//
// It takes the whole CatItem because the list has to store title, poster and meta to be able to draw ITSELF before
// discovery brings the catalog back: at the next startup the panel opens before any catalog exists, and a list of
// bare ids would draw eight grey rectangles with no name.
int  salvos_definir(const CatItem *ci, int salvo);
void salvos_remover_remoto(const char *id); // No outbound gesture.
// For whoever needs to know about EACH save/remove gesture (app.c hooks up the account's journal, contapend.h).
// Called before the local list changes, even when it does not change.
void salvos_ao_definir(void (*f)(const CatItem *ci, int salvo));

// Marks in the catalog (naLista) everything in the local list. Returns how many were marked. MAIN THREAD only.
//
// NEVER UNMARKS, for the same reason contalib_aplicar_catalogo does not unmark: an absence here does not prove an
// absence on Trakt or in the account.
int  salvos_aplicar_catalogo(void);

// Reapplies if the catalog was REPLACED since the last application. Call per frame; in the common case it costs one
// integer comparison and a short strcmp. Same mechanism and same reason as contalib_reconciliar: see the long note
// there, it applies word for word to this module.
void salvos_reconciliar(void);

// THE SAME TITLE WITH TWO IDS. The catalog stores the series with progress as "tt123:1:2" (the "Continuar assistindo"
// card, see descoberta.c/trakt.c), and the local list, the account and the watchlist store "tt123". Comparing with
// strcmp made the Salvos panel show Widows Bay TWICE, both on the same episode (the local row pulls the progress from
// the catalog's "tt123:1:2" copy, and the copy comes in again as its own row). The rule is catalogo.c's (mesmoTitulo):
// the only suffix ignored is ":<temporada>:<episodio>" in digits. "tmdb:55" and "kitsu:12" remain whole ids: cutting at
// the first ':' already made every "cs:channel:..." channel become the same title (#37).
int  salvos_mesmo_titulo(const char *a, const char *b);
// `id` without the ":<t>:<e>" suffix in `out`. An id without that suffix comes out the same.
void salvos_id_titulo(const char *id, char *out, size_t tam);

// Saved rows follow the effective Library source: local insertion order for
// Nuvio, then catalog titles marked for that source, once per title.
// Catalog duplicates and episode IDs collapse into the same title.
//   local >= 0: indice em salvos_item(); `cat` e a copia do catalogo que tem o
//               progresso dele (-1 sem nenhuma).
//   local <  0: so o catalogo tem; `cat` e o indice.
// Devolve quantas entradas escreveu (no maximo `cap`). FIO PRINCIPAL apenas.
typedef struct { int local, cat; } SalvosEntrada;
int  salvos_uniao(SalvosEntrada *out, int cap);

// Erases the list from the device. Call from sync_esquecer_usuario: the "want to watch" list is as personal as the
// token, and on a living-room TV, signing out must really erase it.
void salvos_esquecer(void);

#endif
