// watch_state v2: the end with network and disk. The contract (body, id, queue, retry)
// lives in watchstate.c and is tested without network; here there is only the disk
// journal and a background thread that delivers. Whoever touches the video never waits for it.
#ifndef NV_WATCHSTATE_ENVIO_H
#define NV_WATCHSTATE_ENVIO_H

#include "watchstate.h"

// Reads the journal and wakes the thread for what was left pending from the previous
// session. Idempotent; call it at start-up (and the first wsenvio_emitir also calls it).
void wsenvio_iniciar(void);

// Delivers `e` to every installed add-on whose manifest asks for that event. Returns at
// once: it only queues. Does nothing without network with POST (WGT), for a profile that
// uses another's add-ons, or for an invalid event.
void wsenvio_emitir(const WsEvento *e);

// Removes from the journal what the CALLER's list no longer authorizes. Only whoever
// applies the user's right list may call: addons_definir_lista (the ACCOUNT's list) and
// addons_esquecer (logout, empty list). The PACKAGE's list (addons_carregar,
// art/addons.txt) may NOT: at start-up it replaces the account's, and pruning against it
// erased the backlog on every boot, whatever the current list does not know stays held
// in the send (WS_AUSENTE) until the account's list comes back.
void wsenvio_podar(void);

// The pending of THIS add-on leaves the journal, and only its. To turn off/remove a specific
// add-on (addons_alternar), where pruning by absence against today's list would catch more
// than it should (the list may be the example one).
void wsenvio_podar_addon(const char *base);

#endif
