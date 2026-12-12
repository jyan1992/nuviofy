// POST-PLAY: what appears when the title is ending.
//
// Ported from `postPlayRecommendationController` of the web app 1.0.6, which in turn
// came from Android TV. The rules for WHEN it appears are those there, measured in the
// source and not chosen here:
//   - MOVIE: when the progress passes 90% of the duration
//     (DEFAULT_POST_PLAY_MOVIE_THRESHOLD_PERCENT).
//   - SERIES: in the credits; optional autoplay with a configurable countdown
//     (off by default, 5 s as the initial value).
//   - In any case, at the end of the flow.
//
// WHAT IT SHOWS differs from the web, on purpose:
//   - SERIES -> the NEXT EPISODE, with a countdown to play by itself. It is what
//     matters most in a series, and we have the data: the episode list is now single
//     and covers all the seasons.
//   - MOVIE -> the RELATED titles that extras.c already fetches from Trakt when the
//     title opens. No trailer: there is no YouTube player in this port, and the web uses
//     a local proxy that we do not have.
#ifndef NV_POSPLAY_H
#define NV_POSPLAY_H
#include <SDL2/SDL.h>

// Called every frame by the player, with the current position and duration.
// `janelaSerie` says whether the series is already in the "next episode" window: the
// credits rolling or the last two minutes. Only the player knows this, because it reads
// the intro markers; the panel only decides what to show.
void posplay_atualizar(float dt, Uint32 agora, double posSeg, double durSeg,
                       int ehSerie, int idxCatalogo, int janelaSerie);
int  posplay_visivel(void);
int  posplay_aguarda_escolha(void); // pending choice/Next; false after dismissal
int  posplay_sobre_video(void);   // 1 = cartao de proximo episodio sobre o video cheio
// The MOVIE rule alone, with no state: 1 when the related titles should come up.
// `creditosSeg` is the marker (0 = none). Never before half the duration;
// a marker outside the last quarter is refused (#115). posplay_atualizar adds to it
// the requirement that the duration be stable.
int  posplay_regra_filme(double posSeg, double durSeg, double creditosSeg);

// Opens the related titles on request (the player's button), without waiting for the end of the
// movie. Returns 0 when there is no related title to show. Needed
// because the dismissal sticks: without this door, a Back would erase the related titles of
// that movie forever.
int  posplay_abrir_relacionados(int idxCatalogo);
// 0 did not consume; 1 consumed; 2 consumed AND the player must show the controls
// (and DOWN: takes the panel out of the way and gives back the time bar).
int  posplay_evento(const SDL_Event *e);
// `baseY` is the line ABOVE which the panel fits entirely: the top of what the
// player already draws. Anchoring by the base, and not by a fixed y, is what stops the
// panel from falling on top of the time bar.
// 1 when the still of the next episode must come out blurred (#177).
int  posplay_desfocar_thumb(int idxCatalogo, int temporada, int episodio);
void posplay_desenhar(Uint32 agora, float baseY);
// The top of what the panel occupies (baseY when it is not on air).
float posplay_topo(float baseY);
// Teste do ponteiro (#99): o cartaz em foco (filme).
int  posplay_teste_foco(void);
// Closes and resets. Called when the player opens something else.
void posplay_fechar(void);
// Manual back-off: cancels the countdown and the automatic request, keeping the manual OK.
// The countdown is valid again on leaving the final window or opening another title.
void posplay_recuar(void);
// Explicit start of a search: revokes the pending Next and suspends a new preparation
// until the player confirms. Does not mark a back-off nor change the manual OK.
void posplay_busca_usuario(void);
// Explicit change through the bar: discards the old countdown/request, keeping the
// independent worker. The router adopts the Next of the same target or cancels another.
void posplay_troca_manual(void);
// Automatic seek in flight: suspends only the automatic countdown/request. OK stays
// available; the player releases it when the video progresses or really ends.
void posplay_aguardar_busca(int aguardar);
// The title of the card, already checked by the id (-1 = none). For the test (#190).
int  posplay_indice(void);

// Requests to the router, consumed once:
// next episode (season/episode) or related title (index).
int  posplay_pediu_episodio(int *temporada, int *episodio);
int  posplay_pediu_titulo(void);
// Countdown since the card opened (#470). Instant of firing, 0 = no countdown.
Uint32 posplay_contagem(Uint32 agora, Uint32 fecharEm, double restaReal, int autoplay, int contagemSeg);
#ifdef NV_SHOT_HOOKS
void posplay_shot(int idxCatalogo, int ehSerie, int t, int e, Uint32 fecha);
#endif

#endif
