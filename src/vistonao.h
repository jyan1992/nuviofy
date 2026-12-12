// WHAT THE PERSON UNMARKED ON THE TV, and that no source may re-mark.
//
// The report (Silo, tt14688458, TCL, 08/10/2026): "I unmark the episodes and they come back
// marked". The watched map (vistoep.c) is rewritten by network readers, and the unmark action
// only lived in two fragile places:
//   - in the map itself, which is memory: the next Trakt read
//     (/shows/<id>/progress/watched) writes `completed` over it;
//   - in the account journal (contapend.c), which only exists with a logged-in Nuvio account,
//     is only consulted by the ACCOUNT pull, and is pruned as soon as it confirms the delete
//     (contapend_podar), from then on nothing remembered the action.
// It was enough for ONE source to keep saying "watched" (remove refused or lost without
// network, a race between the POST of the action and the read, one service mirroring the
// other) for the mark to come back.
//
// THE RULE: UNMARKING WINS. Each unmarked episode becomes an entry with the instant of the
// action, PER PROFILE, on disk. Every source that wants to write "watched" goes through
// vistoep_fonte, which asks here:
//   - the source does not say when it was watched, or says an instant that is not newer than
//     the action: BLOCKED, the episode stays unmarked;
//   - the source says an instant NEWER than the action (watched again on another device after
//     unmarking here): the remote wins and the entry is dropped. It is the same
//     "last change wins" rule as oculto() in contapend.c.
//
// HOW LONG IT LASTS. There is no deadline: "not watched" holds until the person says otherwise.
// The entry goes when (1) they mark or watch the episode again on this TV, (2) a source brings
// a newer watched time, or (3) the cap overflows and the oldest makes room. A deadline in days
// was discarded on purpose: the case that gave rise to this is a source that NEVER applies the
// remove, and with a deadline the mark would come back on its own months later. The cap
// (VISTONAO_MAX, ~40 bytes per entry on disk) is what stops the file from growing without limit.
//
// THE FILE is per account user (vistonao-<sub>.txt; "anon" without an account) with the
// profile on each line, like the journal: only ids, episode and time, no tokens. It exists
// WITHOUT a Nuvio account: someone who only has Trakt also unmarks.
//
// vistoep.c does NOT depend on this module: app.c links the two through
// vistoep_lapides(vistonao_barra, vistonao_gesto), and the tests that link only vistoep.c stay
// as they were.
#ifndef NV_VISTONAO_H
#define NV_VISTONAO_H

#include "vistoep.h"

#define VISTONAO_MAX 2000
// CLOCK TOLERANCE. The instant of the action is from the TV's clock; that of the watched mark
// is from the source's server (Trakt stamps ITS "now" in a /sync/history without watched_at).
// Marking and then unmarking right away with the TV 30 s behind gave a fake "watched newer than
// the action". A watched time only wins if it is newer than the action by more than this.
#define VISTONAO_FOLGA_MS 120000LL

// THE ACTION (main thread). `visto` 0: the person unmarked: creates/renews the entry of each
// pair, with the instant of now. `visto` 1: marked or watched again: the entry is dropped; with
// `pares` NULL ALL of the title's entries are dropped ("mark the whole series"). Profile =
// perfis_ativo() at the moment.
void vistonao_gesto(const char *imdb, const VistoPar *pares, int n, int visto);

// THE QUESTION FROM THE SOURCES (any thread). `remotoMs` is when the source says the episode was
// watched (0 = it does not say).
//   1  blocked: there is an unmark and the remote is not newer than it
//   0  there is no unmark for this episode in this profile
//  -1  there was one, the remote is newer: it wins and the entry is dropped
int  vistonao_barra(const char *imdb, int temporada, int episodio, long long remotoMs);

// THE FIRST UNMARKED EPISODE up to (season, episode) inclusive: the "next" of Continue Watching
// steps back to it when the remote is ahead of what the person left as watched (Silo: remote
// T2E10, unmarked T2E7..E10 -> T2E7). It only counts entries that still hold against `remotoMs`
// (same rule and same tolerance as vistonao_barra); it changes nothing. Season 0 (extras) does
// not pull. Returns 1 with *pt and *pe filled in, or 0.
int  vistonao_primeira(const char *imdb, int temporada, int episodio, long long remotoMs,
                       int *pt, int *pe);

int  vistonao_n(void);          // entries in memory (all the user's profiles)
void vistonao_esquecer(void);   // larga a memoria; o arquivo fica
// Teste: relogio em ms.
void vistonao_relogio(long long (*f)(void));

#endif
