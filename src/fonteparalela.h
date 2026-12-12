// CHECK SEVERAL SOURCES AT THE SAME TIME (2.0.2, on by default, only for sources already ready on the debrid).
//
// The automatic check runs IN SERIES on purpose (issue #130, fonteauto.h): checking a debrid
// source makes the service add the file to the panel, and one at a time is what guarantees that
// only the source that will play becomes a file. With "Conferir varias fontes ao mesmo tempo"
// (Check several sources at the same time) on, only those already cached on the debrid (checking
// one of them downloads nothing) leave the series for speed: the first `k` of the queue (all
// cached) are checked TOGETHER, and the one chosen is the first that serves IN QUEUE ORDER. The
// fastest answer from a worse source never gets ahead of a better one still being checked. This
// only changes how long one waits, never the quality chosen.
//
// No network and no list of streams: whoever checks is the callback (the same FonteVerificar of
// fonteauto.h, which here runs on several threads and must be safe for that).
#ifndef NV_FONTEPARALELA_H
#define NV_FONTEPARALELA_H
#include "fonteauto.h"

#define FONTEPARALELA_MAX 4

// Checks fila[0..k-1] in parallel (k limited to n and to FONTEPARALELA_MAX) and returns the first,
// in queue order, that serves, as soon as it is known, without waiting for those after it. Returns
// -1 if none of the k serves. falhou(), if not NULL, is called (on a checking thread) for each one
// that did not serve. Threads still checking when the function returns end on their own.
// *tocadas (if not NULL) receives how many checks started. `prazoMs` > 0 treats whatever has not
// answered by then as "did not serve".
int fonteparalela(const int *fila, int n, int k, FonteVerificar verificar,
                  FonteFalhou falhou, void *u, int *tocadas, unsigned prazoMs);

// THE SAME, for when `u` must live until the LAST thread finishes. The threads still checking when
// the function returns keep using `u`; with `u` on the stack of the caller, they read and wrote a
// frame already undone (ASAN caught it on the Mac: SEGV in verificarOuParar reading the Conferencia
// of stream_primeira_boa, whose thread had already finished). soltarU(u), if not NULL, is called
// ONCE, on the thread that releases the last reference, after no thread uses `u` any more.
int fonteparalela_soltando(const int *fila, int n, int k, FonteVerificar verificar,
                           FonteFalhou falhou, void *u, int *tocadas, unsigned prazoMs,
                           void (*soltarU)(void *u));

// How many of the first in the queue join the joint check: the PREFIX of fila[] (up to `max`) in
// which pronta(fila[i]) is true, that is, sources already cached on the debrid. The first one that
// is not ready cuts the run: from then on everything is checked in series, one at a time (#130),
// and no extra download starts.
int fonteparalela_prefixo(const int *fila, int n, int max, int (*pronta)(int i, void *u), void *u);

#endif
