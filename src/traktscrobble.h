// TRAKT SCROBBLE (#179): the decision of WHICH call to send and its body, with no
// network and no global state, so that the test can cover it without SDL.
//
// Trakt only shows "Now Watching" with /scrobble/start; /scrobble/pause keeps the point,
// and /scrobble/stop at >= 90% (this client's threshold) closes the history. Up to 1.5.3
// the app only sent pause/stop, once, when LEAVING the player.
#ifndef NV_TRAKTSCROBBLE_H
#define NV_TRAKTSCROBBLE_H
#include <stddef.h>

enum { SCR_NADA = 0, SCR_START, SCR_PAUSE, SCR_STOP };
enum { SCR_EV_TOCANDO = 1, SCR_EV_PAUSOU, SCR_EV_SAIU, SCR_EV_PONTO };

typedef struct { char id[64]; int ativo; } ScrobbleEstado;
typedef struct { char id[64]; int tvdbEp; } TraktScrobbleAlvo;
int scrobble_alvo_congelar(TraktScrobbleAlvo *out, int *pronto, const char *id,
                           int listaFinal, int parFinalExiste, int tvdbEp);

// Returns the call to make (SCR_*) and advances the state.
//   PLAYING: start, unless there is already a start standing for the SAME id (no spam).
//   PAUSED : pause, only if there is a start standing for the id (pausing again is noise).
//   LEFT   : always speaks: stop from SCR_STOP_PCT, otherwise pause.
int scrobble_decidir(ScrobbleEstado *s, int evento, const char *id, double pct);

// PARITY WITH THE OFFICIAL NUVIOTV (PlayerRuntimeController*.kt, WatchProgress.kt):
//   - leaving the player sends STOP; from 80% it is the completion stop, which Trakt
//     and Simkl count as watched (emitStopScrobbleForCurrentProgress);
//   - the LOCAL progress becomes "seen" from 90% (COMPLETED_THRESHOLD), by the
//     POSITION, including after a seek, without requiring the time played.
// Here the "end" of Legacy (credits marker / Up Next card) also completes.
#define SCR_STOP_PCT 80.0
#define SCR_VISTO_PCT 90.0
int scrobble_concluiu(double posSeg, double durSeg, int fimDeLegacy);

// JSON of the body. `id` is "tt123" (film) or "tt123:T:E" (episode: the SHOW id plus
// season/number, which Trakt resolves on its own). The optional `ep` carries the episode
// ids when the add-on's meta already knows them (TVDB/TMDB/Trakt).
typedef struct {
  const char *tvdb;
  const char *tmdb;
  const char *trakt;
  char proprio[3][24];
} ScrobbleEpIds;
// Copies episode ids into proprio[] so the pointers outlive the meta parse.
void scrobble_ids_guardar(ScrobbleEpIds *out, const char *tvdb,
                          const char *tmdb, const char *trakt);
void scrobble_ids_limpar(ScrobbleEpIds *out);
void scrobble_corpo(char *dst, size_t n, const char *id, double pct);
void scrobble_corpo_ep(char *dst, size_t n, const char *id, double pct,
                       const ScrobbleEpIds *ep);
void scrobble_corpo_alvo(char *dst, size_t n, const TraktScrobbleAlvo *alvo, double pct);
const char *scrobble_nome(int acao);
#endif
