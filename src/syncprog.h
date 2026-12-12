// Playback progress <-> account (sync_pull_watch_progress /
// sync_push_watch_progress). Separate from sync.c so it can be tested without starting the
// whole cycle: the three functions only depend on sessao_rpc, progresso.c and the
// catalog, and all three can be doubled.
//
// Line format, the SAME as the web app (watchProgressSyncService.js):
//   content_id (plain title), content_type movie|series,
//   video_id ("__nuvio_episode__:S:E" in series, content_id in film),
//   season/episode (null in film), position/duration in MS,
//   last_watched in ms, progress_key "tt123_s4e9" | "tt123".
// This is where this app diverged (PLANO-PROGRESSO.md 1.1, 1.2, 1.7).
#include "vistoep.h"
#ifndef NV_SYNCPROG_H
#define NV_SYNCPROG_H
#include <stdint.h>

// SYNC THREAD. Pulls the lines of the active profile into an internal box. Applies nothing:
// applying touches progresso.c and the catalog, which belong to the main thread. Returns how many lines
// came; -1 on a network error.
int  syncprog_puxar(void);
int syncprog_puxar_sessao(int perfil, uint64_t sessao);

// SYNC THREAD. Pushes the PENDING lines of the active profile. Empty never becomes a
// push. On 2xx, marks the keys sent as pushed. Returns how many it
// sent; -1 on error.
int  syncprog_empurrar(void);
int syncprog_empurrar_sessao(int perfil, uint64_t sessao);

// MAIN THREAD. Applies the pulled box: prog_aplicar_remoto decides (a local pending one wins;
// otherwise the newer), and what it accepted goes to the catalog item when the title is there.
// Empties the box. Returns how many lines the progress accepted; `casaram`, if not NULL, receives how many of those found
// an item in the catalog.
int  syncprog_aplicar(int *casaram);

// How many lines are in the box (for the summary on the settings screen).
int  syncprog_puxadas(void);

// Empties the box without applying (logout).
// Erases a progress entry IN THE ACCOUNT (sync_delete_watch_progress), by the
// key of prog_chave. See the long note in syncprog.c.
typedef struct {
  uint64_t sessao; int perfil, autenticada; char usuario[80], jwt[3000];
} SyncProgRemocao;
int syncprog_remocao_capturar(SyncProgRemocao *);
int syncprog_remover_pedido(const SyncProgRemocao *, const char *chave);
int syncprog_remover_sessao(const char *chave, int perfil, uint64_t sessao, const char *usuario);
int  syncprog_remover(const char *chave);
void syncprog_esquecer(void);

#endif
