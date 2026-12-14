// Casa (2026-12-14): MDBList as a watch tracker, asked on Reddit. The same key that already brings the
// ratings can record what is being watched: /scrobble/start, /pause and /stop (api.mdblist.com/docs/).
// MDBList marks the title watched when a stop arrives at 80% or more. Off unless the person turns it on
// (AJ_MDB_VISTO): a key packed inside a build belongs to whoever built it, not to whoever watches.
#ifndef NV_MDBSCROBBLE_H
#define NV_MDBSCROBBLE_H
#include <stddef.h>

// Pure, covered by tests/mdbscrobble.c. `acao` is SCR_START/SCR_PAUSE/SCR_STOP, `id` is "tt123" (film) or
// "tt123:S:E" (episode). 1 = body written, 0 = the id is not an IMDb one.
int mdb_scrobble_corpo(char *dst, size_t n, const char *id, double pct);

// Same contract as floppy_scrobble: `evento` is SCR_EV_*, returns the call queued (SCR_*) or SCR_NADA.
int  mdb_scrobble(int evento, const char *id, double posSeg, double durSeg, double assistidoSeg);
void mdb_scrobble_drenar(unsigned ms);   // on exit: give a pending stop time to leave
#endif
