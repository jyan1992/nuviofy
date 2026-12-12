// WARM UP CONNECTIONS (2.0.2). When a title's page opens, and when the list of sources
// arrives, DNS + TCP + TLS are opened ahead for the hosts that the choice of source
// is going to request (the debrid API, the host of each of the first sources), so
// that the first real request does not pay the handshake (150 to 500 ms on a TV).
//
// WHAT IT NEVER DOES: it does not resolve a stream link, requests no path other than
// "/" of the origin and creates no file in the debrid panel. It is a HEAD on the root.
//
// The rule lives here, without SDL: tests/aquecer.c swaps the engine (aquecer_definir)
// and checks dedup, the limit per origin, the limit per batch and the single thread.
#ifndef NV_AQUECER_H
#define NV_AQUECER_H

// "https://host[:porta]" of an http(s) URL; 0 for one that is not (and for an empty
// host). Fits in `dst` of `n` bytes.
int aquecer_origem(const char *url, char *dst, unsigned n);

// How many origins per batch, and how often the same origin is warmed again (less
// than the validity of the parked handle, rede.c).
#define AQUECER_LOTE_MAX 4
#define AQUECER_REPETIR_MS 12000UL

// The engine: opens the origins and returns how many opened, with the time of each in
// ms[] (0 = failed). The default is rede_aquecer_lote.
typedef int (*AquecerMotor)(const char *const *origens, int n, unsigned *ms);
void aquecer_definir(AquecerMotor m);

// Decides, WITHOUT network: from the given URLs, the origins worth warming now (http,
// distinct, not warmed for AQUECER_REPETIR_MS yet, at most AQUECER_LOTE_MAX). Marks
// them as warmed. `agora` in ms.
int aquecer_planejar(const char *const *urls, int n, unsigned long agora,
                     char origens[][96]);

// Requests the warm-up on its own disposable thread (at most one at a time; a request
// while another is running is ignored, it is not queued). Returns how many origins
// were planned (0 = nothing to do). Logs "[rede] aquecida: host (ms)".
int aquecer_pedir(const char *const *urls, int n);

#endif
