// WHICH EPISODES WERE WATCHED: the data the app never had.
//
// The catalog.c history is PER TITLE: id_base() cuts the id at the ':' on purpose, so "tt123:2:8" and
// "tt123" are the same thing to it. That is enough to "mark the series as watched" and not enough for
// anything per episode.
//
// WHY A MODULE OF ITS OWN, and not a field in CatEp: the episode list is loaded ON DEMAND and discarded
// when the title changes (cat_definir_tudo zeroes nEps), while what was watched is valid for the whole
// session and comes from the network before any list exists. Storing it in the episode would make the
// data be born and die together with the screen that shows it.
//
// TWO SOURCES, and both write here:
//   - the Nuvio account, through sync_pull_watched_items, which already returns `season` and `episode`
//     in each row (PLANO-CONTA-SYNC.md section 1.5) and whose episode used to be read and thrown away;
//   - Trakt, through /sync/watched/shows, which returns the COMPLETE map of seasons and episodes. It does
//     not use /sync/history: that one is paginated over the latest plays and answers "what was watched
//     recently", not "what is watched".
//
// THE KEY IS THE TITLE ID, always cut at the ':': whoever calls can pass "tt123" or "tt123:2:8", and the
// second is the format that CatItem.imdb carries in an item of "Continuar assistindo".
#ifndef NV_VISTOEP_H
#define NV_VISTOEP_H
#include <stdint.h>

// -1 not known (never consulted, or the title is not in the map)
//  0 known to be NOT watched
//  1 watched
int  vistoep_estado(const char *imdb, int temporada, int episodio);

// Marks an episode. `visto` 0 or 1. Called both by the network read and by the person's action on the
// TV: the local effect is immediate, and whoever talks to the server is the caller.
void vistoep_definir(const char *imdb, int temporada, int episodio, int visto);

// How many episodes of a title are marked as watched. Serves the list label ("12 de 20") without forcing
// the screen to scan the map.
int  vistoep_contar(const char *imdb);

// Does the title HAVE a map? It tells "series with no watched episode" apart from "we never knew anything
// about this series", which is the difference between drawing zero and drawing nothing.
int  vistoep_conhecido(const char *imdb);

// Reads the body of /shows/<id>/progress/watched from Trakt, which enumerates the WHOLE series with
// `completed` per episode, so this reader writes 0 as well, not only 1. Returns how many episodes went in,
// or -1 for an invalid body.
int  vistoep_ler_progresso(const char *imdb, const char *json);

// One episode, for the batches of the screen's gestures.
typedef struct { short temporada, episodio; } VistoPar;

// ---- what the SOURCES say (Trakt, Nuvio account, account journal) ----------
//
// THE NETWORK READER DOES NOT CALL vistoep_definir: it calls vistoep_fonte, which COUNTS what the source
// did. The Silo report (tt14688458, 08/10/2026) was "I unmark it and it comes back marked" with three linked
// sources, and the log only said "30 episodios no mapa (28 vistos)": the total, without saying WHO marked it.
// Now each read says, per source, how many it marked and how many it tried to mark and were blocked.
#define VE_FONTE_PARES 12
typedef struct {
  int vistos;       // a fonte disse "visto" e entrou no mapa
  int bloqueados;   // the source said "watched" and an unmark by the person blocked it
  int venceu;       // the source's watched was NEWER than the unmark: it fell through
  // Os primeiros barrados (temporada, episodio), para o log dizer QUAIS.
  VistoPar par[VE_FONTE_PARES];
} VistoFonte;

// One episode coming from a source. `visto` 0 or 1; `remotoMs` is WHEN the source says it was watched
// (0 = it does not say). `c` accumulates and can be NULL. Returns 1 when the episode is in the map after
// the call (blocked ones too: they go in with 0, and what was blocked comes out in `c`); 0 only for an
// invalid episode or the cap.
int  vistoep_fonte(const char *imdb, int temporada, int episodio, int visto,
                   long long remotoMs, VistoFonte *c);
// A remote request must keep the session captured before its network work.
int vistoep_fonte_se_sessao(const char *imdb, int temporada, int episodio,
                          int visto, long long remotoMs, VistoFonte *c,
                          uint64_t sessao);
// UNMARKS WIN (vistonao.h). app.c plugs the unmark judge in here:
//   barra(imdb, t, e, remotoMs): 1 = there is an unmark by the person and the source's watched is not newer
//     than it (blocked); 0 = there is none; -1 = there was one and the remote, being newer, won. Consulted by
//     vistoep_fonte on every "watched".
//   gesto(imdb, pares, n, visto): notified of the local gestures: vistoep_aplicar and vistoep_marcar_lote
//     (the whole batch) and vistoep_definir(..., 1).
//     With `pares` NULL and visto 1: ALL the unmarks of the title fall (vistoep_titulo_gesto, "marcar a serie inteira",
//     mark the whole series).
// NULL turns it off (and it is the state of the tests that link only this file).
void vistoep_lapides(int (*barra)(const char *imdb, int temporada, int episodio,
                                  long long remotoMs),
                     void (*gesto)(const char *imdb, const VistoPar *pares, int n,
                                   int visto));
// The gesture on the WHOLE TITLE (visto.c): marking the series releases its unmarks; unmarking keeps the one of
// each episode that the map has as watched.
void vistoep_titulo_gesto(const char *imdb, int visto);
// THE LOG LINE, one per title per read (never per episode):
//   [vistoep] tt14688458: trakt +24 (bloqueados 4: T2E7 T2E8 T2E9 T2E10; remoto mais novo 0)
void vistoep_fonte_log(const char *imdb, const char *fonte, const VistoFonte *c);

// Marks a batch at once, LOCALLY. Whoever talks to the server is the caller: the local effect has to be
// immediate (the list redraws in the same frame) and the network takes seconds. Returns how many actually
// changed state.
int  vistoep_marcar_lote(const char *imdb, const VistoPar *pares, int n, int visto);

// APPLIES A GESTURE: changes the local state and returns in `envio` ONLY the episodes whose state actually
// changed (what gets sent to Trakt, Simkl and the account). Sending what was already watched creates duplicate
// "right now" plays on Trakt (/sync/history without watched_at).
// An episode of UNKNOWN state (-1) counts as changed, so the empty map keeps repairing the remote.
// `*ja` = how many were already like that. Returns how many went into `envio` (`n` fits).
// Watched of the series = what Trakt said (baseTrakt) plus what the map changed since then
// (contarAgora - contarBase), held to [0, exibidos].
int  vistoep_ajustar_vistos(int baseTrakt, int contarBase, int contarAgora, int exibidos);
// First episode NOT watched (season >= 1, order by season/number). 0 = none.
int  vistoep_primeiro_nao_visto(const char *imdb, int *temporada, int *episodio);
// Entradas do mapa DESTA serie (vistoep_n e o total de todas as series).
int  vistoep_total(const char *imdb);
int  vistoep_aplicar(const char *imdb, const VistoPar *lote, int n, int visto,
                     VistoPar *envio, int *ja);

// Builds the batch "up to here": every episode in the map of THIS series at a position less than or equal to
// (season, episode), in order. Returns how many fit in `saida`; `max` limits it. It comes from the MAP and not
// from the catalog because the map is what knows which episodes exist for Trakt: an episode the catalog has
// and Trakt does not know cannot be marked there.
int  vistoep_ate_aqui(const char *imdb, int temporada, int episodio,
                      VistoPar *saida, int max);
// The same for a whole season.
int  vistoep_temporada(const char *imdb, int temporada, VistoPar *saida, int max);

enum { VE_LOTE_TEMPORADA = 0, VE_LOTE_ATE, VE_LOTE_DAQUI };
// ponytail: mapa inteiro + CAT_EP_MAX (1200); acompanhar se o catalogo crescer.
#define VE_MAX 8000
#define VE_LOTE_MAX (VE_MAX + 1200)
// THE BATCH OF A GESTURE (season, up to here or from here on INCLUSIVE), from the MAP and the CATALOG together,
// without repeating. The map alone only enumerates the series when Trakt answered; without Trakt it only has
// what was already watched, and the whole season was "0 episodes". `cat` are the episodes the catalog lists.
// (agT, agE) is the next episode to air (TMDB schedule; 0 = not known): nothing from it onward goes in.
// Season 0 of the catalog stays out of "up to here" (a special only goes in if the map brings it). `saida` null counts.
// From here on it respects the schedule in the map too, so that only released ones get unmarked.
// Cap VE_LOTE_MAX; whoever sends splits it according to the destination's limit.
int  vistoep_lote(const char *imdb, int modo, int temporada, int episodio,
                  const VistoPar *cat, int nCat, int agT, int agE,
                  VistoPar *saida, int max);
// It goes up on every episode that changes state (or enters the map) and on logout: whoever summarizes the
// map (the seasons chart) only recalculates when it changes.
unsigned vistoep_revisao(void);
int  vistoep_n(void);          // total of episodes in the map, for the log and the test
void vistoep_esquecer(void);   // logout

#endif
