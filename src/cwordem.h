// Cap of "Continuar assistindo" (issue #205). descoberta.c (CONT_MAX) and home.c (CW_TETO)
// repeat this number; the future table does too.
#define CWO_FILEIRA_MAX 40

// ORDERING OF "CONTINUAR ASSISTINDO" (issue #127).
//
// Ajustes -> Continuar assistindo -> Ordenacao has always existed (AJ_CW_ORDEM, the
// `continueWatchingSortMode` key of the account), but NOBODY read ajustes_cw_ordem():
// the three choices gave the same row. "Separar futuros" promised a row of next episodes
// that never appeared.
//
// THE RULE IS THE WEB'S (NuvioWeb 0.3.38, js/ui/screens/home/homeScreen.js):
//   sortContinueWatchingItemsForDisplay (line 1771) and
//   partitionContinueWatchingRows (line 1817).
// There an item is "upcoming" when it is NEXT UP (isNextUp) and the episode has not aired
// yet (hasAired === false, which resolveNextUpReleaseState derives from the release date:
// `released <= Date.now()`; with no date, it counts as shown).
//
//   default          -> most recently watched first, across both groups (#610).
//   streaming_style  -> paused, suggestions shown and upcoming, in that order;
//                       recency within each group.
//   split_upcoming   -> the same list, but the upcoming items leave the row and become
//                       their own row just below ("Proximos", the web's
//                       `upcoming_section`, title upcoming_section_title).
//
// Note that streaming_style and split_upcoming give the SAME order: the web builds
// [...main, ...upcoming] in both. The only difference is where the upcoming items appear.
//
// WHAT THE NATIVE APP CALLS "A SEGUIR" (up next) is the progress-0 item that Trakt (from
// the history) or Simkl (next_to_watch) sent as the next episode: trakt_e_a_seguir /
// simkl_e_a_seguir. THE RELEASE DATE comes from the episode's `released` in the Cinemeta
// meta, read in trakt.c in the same GET that already confirmed the episode exists. It lives
// in a side table here, and not in CatItem, because sizeof(CatItem) is the disk cache header.
//
// Module with no dependency on network, SDL or catalog: the rule runs in a host test
// (tests/cwordem.sh) the way it runs on the TV.
#ifndef NV_CWORDEM_H
#define NV_CWORDEM_H
#include <limits.h>
#include <stddef.h>

// Os valores de AJ_CW_ORDEM, na ordem de V_CW_ORDEM/W_CW_ORDEM em ajustes.c.
enum { CWO_PADRAO = 0, CWO_STREAMING = 1, CWO_SEPARAR = 2 };

// "No date known". LLONG_MIN for the same reason as PROX_SEM_DATA: 0 is a legitimate
// date (1/1/1970).
#define CWO_SEM_DATA LLONG_MIN

// A candidate for the row, already in instant order (most recent first) as montarContinuar
// produced it. Only what the rule needs.
typedef struct {
  int aSeguir;          // 1 = "a seguir" (progresso 0, proximo episodio)
  long long estreiaMs;  // episode release date, CWO_SEM_DATA if not known
  // Casa (2026-12-15): 1 = a NEW episode came out in the last CWO_NOVIDADE_DIAS (cwo_novidade). Last
  // field on purpose: the tests that write { aSeguir, estreiaMs } get 0 here.
  int novo;
} CwoItem;

// Casa (2026-12-15): THE NEW EPISODE GOES TO THE TOP OF THE ROW (owner's request, item 16). A series whose
// next episode aired AFTER the last one watched comes back with retomadoMs equal to the premiere
// (montarContinuar), so `estreiaMs == retomadoMs` is the sign. For this many days from the premiere it
// goes first in the row, ahead of the paused items, and the card says "New episode" / "New season";
// after that it keeps only its place by date. One window for both, so badge and position never disagree.
#define CWO_NOVIDADE_DIAS 7
int cwo_novidade(long long estreiaMs, long long retomadoMs, long long agoraMs);

// 1 when the item is upcoming: "up next" with a known release date AFTER now.
// With no date it counts as shown, like the web's `hasAired !== false`.
int cwo_futuro(const CwoItem *it, long long agoraMs);

// Reorders `perm` (indices into `v`, which arrive in instant order) according to the mode.
// Paused first; within each group the received recency is kept.
// Casa (2026-12-15): in the streaming/split modes the `novo` items go before the paused ones (in the
// default mode montarContinuar already put them first).
// In the streaming/split modes the upcoming items go at the end. Returns how many items
// stayed in the main part: the rest, from perm[principal] onward, are the upcoming ones.
// In the default mode the return is `n`.
int cwo_ordenar(const CwoItem *v, int n, int modo, long long agoraMs, int *perm);

// THE ROW CUT with upcoming items. `principal` shown and `nFut` upcoming, in the order of
// cwo_ordenar, must fit in `max` places: returns in *nPrincipal how many shown ones stay
// (the first ones) and in *nFuturos how many upcoming (those with the nearest release date).
//
// WHY THERE IS A RESERVE (Brothers, C9, 24/09): the cut was a plain slice of the list
// [shown..., upcoming...], and the owner's row has 22 candidates for 12 places, so the
// upcoming ones, always at the end, were ALWAYS the ones cut. "Separar futuros" and
// "Estilo streaming" changed nothing: the episode not yet aired disappeared from the screen
// instead of going to the end or to "Proximos episodios". The web does not have this
// problem because its slice is 300 (CW_MAX_VISIBLE_ITEMS); here the row is 40 (CONT_MAX),
// so the upcoming ones get up to a third of it (minimum 1).
// Places the upcoming items do not use go to the shown ones, and vice versa.
// montarContinuar reserves the paused ones BEFORE calling this with the remaining places.
void cwo_corte(int principal, int nFut, int max, int *nPrincipal, int *nFuturos);

// --- Release dates (written by trakt.c, read by descoberta.c) ----------------
// `id` is the composite "tt123:2:5". Called from several threads at the same time
// (the decoration); protected by a lock.
void      cwo_marcar_estreia(const char *id, long long ms);
// Casa (2026-12-14): the i-th registered date, for whoever saves them; 0 when there are no more.
int       cwo_estreia_em(int i, char *id, size_t cap, long long *ms);
long long cwo_estreia(const char *id);   // CWO_SEM_DATA if not registered
void      cwo_teste_novidade(const char *serie, long long ms);   // Casa (2026-12-16): test hook, see cwordem.c

// --- Who is in the upcoming row (written by descoberta.c, read by the home)
// montarContinuar decides ONCE who is upcoming and publishes the ids here before it
// publishes the row; the home only asks. Two decisions (one at assembly, another at
// drawing) could disagree at the moment of the release.
void cwo_publicar_futuros(const char *const *ids, int n);
int  cwo_e_futuro(const char *id);
// Goes up when the SET changes. The home puts it in the hash of the rows: the published
// list can be identical (same ids, same order) and only the split change, a release that
// has passed, for example, and without this term the guard in sincronizarFileiras would
// think nothing had changed.
unsigned cwo_revisao(void);

// --- The label of the upcoming card ------------------------------------------
// The "Proximos episodios" card said "A seguir", the same as the episode that already
// aired and may be playing now, and the hero said "A SEGUIR" (the owner's C9, Brothers
// T1E6, 24/09). The upcoming one says WHEN: "Estreia 21 out" / "Airs Oct 21".
// This is just the date: "21 out" (PT) / "Oct 21" (EN), with the year when it is not the
// year of `agoraMs` ("21 out 2027" / "Oct 21, 2027"); `maiusc` for the hero ("21 OUT").
// Day by the UTC calendar. Returns 0, with dst empty, when there is no date.
//
// `idioma` is an IDIOMA_* (idiomacod.h). 0 = pt and 1 = en, like the `ingles` this
// parameter used to be: whoever passes 0/1 is still right. Romanian, Ukrainian and Russian
// write "21 окт" (day first, as in Portuguese).
int cwo_data_curta(long long estreiaMs, long long agoraMs, int idioma, int maiusc,
                   char *dst, size_t cap);

// --- "A seguir" FROM THE NUVIO ACCOUNT (issue #199) --------------------------
// Without Trakt and without Simkl, the "a seguir" comes from the account's watched items
// (watched_items), as on the web with the Nuvio Sync source (getContinueWatchingNextUpSeedOptions,
// homeScreen.js:2202, includeWatchedItemSeeds). Before, the "conta" source only gave the
// paused ones: 804 watched episodes in the account and no "a seguir" in the row (log from
// the issue's C9, 01/10). The ids ("tt:S:E") live here, next to the release dates, because
// trakt.c (which checks on Cinemeta that the episode exists) and the home (which writes
// "A seguir"/"Estreia") both read them, and the two already link this file. Replaced whole
// at once, under a lock: no empty window.
void cwo_conta_definir(const char *const *ids, int n);
// It also says yes to the ones adjusted by unmarking (cwo_ajustados_definir).
int  cwo_conta_a_seguir(const char *id);
void cwo_ajustados_definir(const char *const *ids, int n);
// A season rollover of the decoration (S3E10 does not exist, becomes S4E1) changes the id.
void cwo_conta_trocar(const char *velho, const char *novo);
// Casa (2026-12-13): the guide ANSWERED and this series (id without episode) has no next episode.
// Told apart from a lookup that failed on the network, so that only a real answer is remembered.
// cwo_conta_definir clears it.
void cwo_conta_fim_marcar(const char *serie);
int  cwo_conta_fim(const char *serie);

// An "a seguir" that ROLLED OVER TO A NEW SEASON only gets in when the release has already
// passed or is within 7 days; without a date it does not get in. shouldShowNextUpEpisodeForContinue
// Watching (homeScreen.js:1845, CW_NEXT_UP_NEW_SEASON_UNAIRED_WINDOW_DAYS):
// without this, every finished series with the next season announced on Cinemeta (with no
// date, or a year away) would become an "a seguir" card.
// Days counted by the UTC calendar, like cwo_data_curta.
int cwo_virada_aceita(long long estreiaMs, long long agoraMs);

#endif
