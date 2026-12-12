// WHAT THE PERSON MARKED ON THE TV AND HAS NOT YET REACHED THE ACCOUNT (persisted journal).
//
// The owner's request: "there is a problem with the watched we save, we have to sync with the profile
// so nothing gets lost, watched, marked etc".
//
// WHERE IT WAS LOST, measured in the code before this module:
//   - "Mark as watched" (visto.c) sent ONE synchronous RPC on a loose thread. Without network, 401, 5xx
//     or the app closed in the middle: the mark only existed in memory (vistoep.c and the catalog's title
//     history do NOT go to disk) and was never tried again. Closed the app, lost it.
//   - Unmarking without network was also lost, and the account's next pull re-marked the item (the old
//     line came back on its own).
//   - The "+" (Saved) never went up to the account: only the local salvos.txt and Trakt/Simkl. Reinstalling,
//     switching TV or opening another Nuvio app = list lost. And removing a title that came from the account
//     came back in the next cycle.
//
// WHAT THIS MODULE GUARANTEES:
//   - Each gesture becomes ONE entry (per profile, per item), written to disk before any network. The last
//     intention per item wins (marking and unmarking the same episode offline becomes just "unmark").
//   - Sending is per ITEM, never "the whole local list": watched items via sync_push_watched_items /
//     sync_delete_watched_items with exactly what changed. An entry leaves the journal only after 2xx; a
//     failure waits for the next cycle (the sync runs every few minutes) or for the next gesture.
//   - The library only has sync_push_library (no delete RPC, see contapend.c). Its push is done as
//     READ-MERGE-WRITE: it pulls the WHOLE list from the account, applies only the journal's entries, and
//     uploads the result. If any page fails, the remote list is empty while a saved copy is not, or the
//     result is empty, NOTHING goes up. A list is never sent smaller than the remote one, except for the
//     items the person removed.
//   - The pull respects the journal: a remote line for an item the person unmarked/removed (and which is no
//     newer than the gesture) does not re-mark anything; a remote line NEWER than the gesture wins (last change
//     wins) and the entry drops.
//
// THE FILE is per USER (conta-pend-<sub>.txt) and survives logout: it only has ids, profile and time, no
// token. Another user never reads the previous one's.
#ifndef NV_CONTAPEND_H
#define NV_CONTAPEND_H

#include "vistoep.h"

#define CONTAPEND_MAX 4000

// ---- record (MAIN THREAD or whoever calls visto_*_ja) ----------------------
// Episodes (season >= 0, episode >= 1) or the whole title (n == 0 with NULL pairs: use contapend_titulo).
// `visto` 1 marks, 0 unmarks. Profile = perfis_ativo() at the moment of the gesture. Returns how many
// entries changed.
int  contapend_episodios(const char *imdb, const char *tipo,
                         const VistoPar *pares, int n, int visto);
int  contapend_titulo(const char *imdb, const char *tipo, int visto);
// "+" / remove from the list. `nome`/`poster` only serve the new item on the account.
int  contapend_lista(const char *imdb, const char *tipo, const char *nome,
                     const char *poster, int salvo);

// Persist local watched intent even without a Nuvio account. Destinations are
// retried independently; seasons are retained for safe Simkl series removal.
long long contapend_gesto(const char *id, const char *tipo, const VistoPar *pares, int n,
                          int visto, int destinos, const int *temporadas, int nt);
long long contapend_gesto_alvos(const char *id, const char *tipo,
                          const VistoPar *pares, const int *tvdbEps, int n,
                          int visto, int destinos, const int *temporadas, int nt);
// Check queued intent after acquiring the profile write gate.
int contapend_gesto_atual(const char *id, int t, int e, long long ms);
void contapend_confirmar_gesto(const char *id, const VistoPar *pares, int n,
                              long long ms, int destinos);
// Resolve against the latest local gesture (including whole-series intent).
// Unknown/older remote timestamps cannot undo it; a strictly newer one wins.
int contapend_estado(const char *id, const char *tipo, int t, int e, long long remotoMs, int remoto);

// ---- sending ------------------------------------------------------------------
// SYNCHRONOUS. Sends everything pending (all profiles of the logged-in user). Returns how many entries were
// confirmed, or -1 if any failed (what failed stays pending).
int  contapend_enviar(void);
// Replay newer episode overrides rearmed by a successful whole-series write.
int contapend_reenviar_overrides(const char *id, long long ms);
int  contapend_reenviar(void); // Retry pending Trakt/Simkl for the active profile.
void contapend_reenviar_com(int (*f)(const char *, const char *, const VistoPar *,
                                     int, int, int, const int *, int,
                                     const int *));
// Starts contapend_enviar on a thread, if none is running (if one is, it repeats a round when it finishes).
void contapend_chutar(void);

// ---- pull (MAIN THREAD) ----------------------------------------------------
// 1 when the remote line (active profile) must be IGNORED because the person unmarked/removed the item on this
// TV after `remotoMs`. A remote line newer than the gesture drops the entry and returns 0.
int  contapend_visto_oculto(const char *imdb, int temporada, int episodio,
                            long long remotoMs);
int  contapend_lista_oculta(const char *imdb, long long remotoMs);
// 1 when there is a PENDING list '+' (not confirmed) for the title in this profile: the account snapshot must
// not delete its local mirror.
int  contapend_lista_pendente(const char *imdb);
// Reapplies to the local state (vistoep + title history) what is in the journal for the active profile. Cheap;
// called on each applied cycle.
int  contapend_aplicar_local(void);
// Prune confirmed library entries before `desdeMs`. Watched intent stays
// until a newer remote timestamp supersedes it or the bounded journal fills.
void contapend_podar(long long desdeMs);

// ---- estado -------------------------------------------------------------------
int  contapend_pendentes(void);      // nao confirmadas, todos os perfis
void contapend_esquecer(void);       // logout: larga a memoria, arquivo fica
// Teste: relogio em ms e o "fio" (0 = chutar roda sincrono).
void contapend_relogio(long long (*f)(void));
void contapend_sem_fio(int sim);
long long contapend_agora_ms(void);

#endif
