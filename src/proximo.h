// "NEXT UP" rules (Next Up) for the "Continue watching" row.
//
// Ported from the web app, where they live in three modules of PURE RULE (none touches the interface)
// inside js/ui/screens/home/:
//
//   nextUpEpisodeAnchor.js:22    findAbsoluteEpisodeAnchorIndex
//   nextUpWatchingPolicy.js:16   NEXT_UP_NEW_RELEASE_WINDOW_MS
//   nextUpWatchingPolicy.js:29   shouldSurfaceNextUpForUntrackedSeries
//   nextUpCandidateResolver.js:3 resolveNextUpCandidates (ceiling of 24 queries)
//
// and in the sweep that consumes them, homeScreen.js:11416-11482
// (resolveNextUpEpisode), the rule of the three modules only makes sense together with it.
//
// WHAT THE RULE RESOLVES. The history says at which episode the person stopped, not
// which is the next one. When the seeded episode IS ALREADY OVER, the "Continue" card
// is offering something they have already seen; the next item of the single
// list of episodes, which crosses the seasons so the end of one season naturally falls
// at the start of the next, is what they want to watch. Once the last season is over there is no next one, and the right
// thing is to offer nothing.
//
// THE POLICY FOR AN UNTRACKED SERIES exists because the seed comes from the history
// and never from the tracker's list: without it, a series that ended years ago would stay
// forever offering the episode after the last one watched. The tracker models
// a franchise as one entry per season/cour, so "finished" means finished THAT
// entry, while the addon's list goes to the end of the franchise. The only case that counts is NEWS: an episode that premieres within 60
// days from now, in either direction. The rest is archive that the person has already decided
// not to watch.
//
// --- WHAT THE NATIVE APP DOES NOT HAVE, AND THE PATH CHOSEN --------------------------
//
// 1. `watchProgressRepository.isTrackedAsWatching` (homeScreen.js:11563) does not
//    exist here: the native app does not keep the Trakt "watching" list,
//    only the /sync/playback. Without that signal, EVERY series is treated as NOT
//    tracked and the 60 day policy always applies: the conservative path, which errs
//    on the side of not showing.
//
// 2. There is no timestamp of the progress (CatItem does not keep `updatedAt`).
//    It enters as 0, which is the JS default itself (nextUpWatchingPolicy.js:30).
//
// 3. There is no PER-EPISODE progress map nor a set of watched episodes:
//    CatItem keeps ONE season/episode pair and ONE progress. So the deviations of
//    homeScreen.js:11463-11472 (skipping an episode already seen, giving up when the
//    candidate is already in progress) have no data to run on and were left out;
//    the sweep here is the step after the anchor, and nothing more.
//
// 4. `showUnairedNextUp` and the new-season window
//    (shouldShowNextUpEpisodeForContinueWatching, homeScreen.js:1853) were not
//    ported: they are an interface preference, and the 60 day window already limits the
//    future on both sides.
//
// 5. The release date keeps the ISO of the metadata separate from the text translated by
//    desc_data_extenso. The old package only has the date written out in Portuguese. A date that cannot be read becomes "no date", and with no date nothing is
//    shown, the same as the JS, which returns false when `parseReleaseEpochMs`
//    returns null (nextUpWatchingPolicy.js:36).
#ifndef NV_PROXIMO_H
#define NV_PROXIMO_H
#include <limits.h>
#include "catalogo.h"

// Window in which an episode still counts as news, and not as archive.
// nextUpWatchingPolicy.js:16, 60 days.
#define PROX_JANELA_NOVIDADE_MS (60LL * 24LL * 60LL * 60LL * 1000LL)

// Ceiling of queries per round. resolveNextUpCandidates cuts the candidate list at
// `maxLookups` BEFORE going out to the network
// (nextUpCandidateResolver.js:12). Here it works as the ceiling of row items that
// deserve the work, for the same reason: each one costs an episode list.
#define PROX_MAX_BUSCAS 24

// From what percentage the seeded episode counts as FINISHED. It is the
// same threshold the home already uses to hide a finished title from the other
// rows (home.c:1741); two different numbers for "finished" would make the same
// series look finished in one row and in progress in another.
#define PROX_CONCLUIDO 90

typedef struct {
  int  temporada, episodio;
  char nome[120];
  char data[40];
} ProxSugestao;

// Index of `episodio` read as an ABSOLUTE number, or -1 when that reading is not valid.
// 1:1 port of findAbsoluteEpisodeAnchorIndex (nextUpEpisodeAnchor.js:22).
//
// It only exists for the case of Simkl without TVDB mapping, which reports the anime's
// running count as season 1 (One Piece episode 66 arrives as S1E66,
// while season 1 of the addon ends at 8). Absolute numbering ALWAYS arrives
// as season 1, and the episode list already comes sorted and without specials,
// so the absolute number is a 1-based index in it. Never call it for a series
// whose numbering already matches the addon's.
int prox_ancora_absoluta(const CatEp *eps, int n, int temporada, int episodio);

// Index of the seeded episode in the list, or -1. It tries the season/episode pair and,
// only when `absolutaSimkl`, falls back to the absolute reading above
// (homeScreen.js:11421-11433).
int prox_ancora(const CatEp *eps, int n, int temporada, int episodio,
                int absolutaSimkl);

// "No date". It cannot be -1 nor 0: a date BEFORE 1970 is a
// legitimate negative number, and 0 is January 1, 1970, so both would look like
// absence of a date if the sentinel were one of them.
#define PROX_SEM_DATA LLONG_MIN

// Written-out date ("27 de janeiro de 2023") or ISO ("2023-01-27") in ms since
// the epoch, UTC. Returns PROX_SEM_DATA when it cannot be read, including when
// only the year is left, which is what desc_data_extenso lets through with a short ISO.
long long prox_data_ms(const char *data);

// An episode's premiere: prefers the original ISO, regardless of the interface language. Present but invalid ISO is unknown; it does not fall back to the text
// on screen. Only the legacy package, without ISO, uses the Portuguese/ISO date in `data`.
long long prox_episodio_data_ms(const CatEp *ep);

// shouldSurfaceNextUpForUntrackedSeries (nextUpWatchingPolicy.js:29), 1:1.
// `lancamentoMs` == PROX_SEM_DATA e o `null` do parseReleaseEpochMs de la.
int prox_mostrar_nao_acompanhada(long long semeadoEmMs, long long lancamentoMs,
                                 long long agoraMs);

// The whole rule applied to an item of the "Continue" row. Returns 1 and
// fills `saida` when the card should start offering the NEXT episode; 0
// when nothing changes.
int prox_para_item(const CatItem *ci, const CatEp *eps, int n,
                   long long agoraMs, ProxSugestao *saida);

// THE "CONTINUE WATCHING" CARD whose episode the person FINISHED. The same sweep as prox_para_item (the anchor and the next valid episode), with two differences, both for the same reason: this item is not a history seed,
// it is the episode they have just watched:
//   - the "finished" threshold is the Watched percentage setting (`limiarPct`), and
//     not PROX_CONCLUIDO;
//   - the untracked series policy (60 day window) does NOT apply: whoever is binge-watching
//     an old series has the next episode released years ago, and the window would leave the card
//     stuck on the finished episode. Only an episode that has not aired yet is not offered (a readable date in the future); with no readable date, it is offered: the addon's list already says the episode exists.
// Returns 0 when nothing changes: in progress, no list, end of the series, or the
// next one has not premiered yet.
int prox_seguinte(const CatItem *ci, const CatEp *eps, int n, int limiarPct,
                  long long agoraMs, ProxSugestao *saida);

// THE EPISODE AFTER the (season, episode) that is playing: the smallest pair STRICTLY greater,
// not "the next index" (2.0.3). Index in `eps` or -1.
//   - the end of a season falls on the first episode of the next one that exists;
//   - an episode missing from the list (E5 absent) skips to E6;
//   - a repeated entry of the SAME episode (two videos in the /meta) is not the next one:
//     with "index + 1" the card offered the episode that was playing;
//   - season 0 (specials) is only the next one of another special;
//   - the current episode does not even need to be in the list (numbering the addon
//     does not have): the next one is the first greater than it.
// The card (posplay.c) and the window (player.c) use this same rule: before, each
// had its own and they could disagree.
int prox_indice_seguinte(const CatEp *eps, int n, int temporada, int episodio);
// Strict predecessor, by the same order and specials policy as the next one.
// It does not depend on the anchor being in the list, on contiguity or on numbers without gaps.
int prox_indice_anterior(const CatEp *eps, int n, int temporada, int episodio);
#endif
