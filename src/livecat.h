// livecat: suggested section (Jev, via the recommendations Worker) for a live TV channel
// that the guide's local heuristic (guia.c, categoriaPorNome) did not classify. ONLY the
// channel's base name goes out (nv_nome_base), never a URL or an account.
//
// The reply is one of the sections the guide already uses (the keys of idioma_tab.h);
// "Others" and low-confidence answers come back as "no suggestion". What the Worker
// answered is kept on disk per base name (livecat.txt, 30 days): the guide's second load
// does not ask again.
#ifndef NUVIO_LIVECAT_H
#define NUVIO_LIVECAT_H

#include <stddef.h>

// POST `corpo` (JSON) to `url`; returns the body (freed by the caller) and the HTTP status
// in `*status`. NULL = network = rede_postar_st. It exists for the test.
typedef char *(*LiveCatPostar)(const char *url, const char *corpo, int *status);
void livecat_postar_teste(LiveCatPostar p);

// Cached, unexpired section or NULL; resolvido includes cached negative answers.
// Never requests the network. resolvido may be NULL.
const char *livecat_secao(const char *nome, int *resolvido);

// For each nome[i] with sem[i] != 0 (channel without a category), out[i] = suggested
// section or NULL (no suggestion, network failure or off). A channel with sem[i] == 0 never
// leaves the device and out[i] stays NULL. `ativo` (may be NULL) returns 0 when the load was
// cancelled; it only queries the network in batches.
// Returns how many channels gained a section. Runs on the load thread, never on the UI thread.
int livecat_sugerir(const char *const *nomes, const unsigned char *sem, int n,
                    const char **out, int (*ativo)(void));

#endif
