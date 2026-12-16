// PAUSE PANEL: the overlay that the web app shows when the film stays paused.
//
// WHERE IT LIVES ON THE WEB: inside playerScreen.js, not in the file that carries its name. There is a
// js/ui/screens/player/pauseOverlay.js of 16 lines that creates a <div> written "Paused" and that NOBODY imports: a dead
// shell from an earlier version. The real feature is the methods schedulePauseOverlay, canShowPauseOverlay,
// buildPauseOverlayMeta and renderPauseOverlay, and this module was taken from them.
//
// THE RULES, one by one, with the source line:
//
//   playerScreen.js:567   PAUSE_OVERLAY_DELAY_MS = 5000. The panel does NOT come up at the instant of the pause: it comes up four
//                         seconds later. A short pause (getting up, fetching water) does not deserve a card in the face; a long
//                         pause is someone who stopped to read.
//   playerScreen.js:568   MAX_PAUSE_OVERLAY_CAST = 8 cast names.
//   playerScreen.js:7299  canShowPauseOverlay: only with the setting on, only while paused, and with NO other sheet open. The panel
//                         is the last in the queue: anything the user opened on purpose wins.
//   playerScreen.js:7381  the 5 s clock restarts from zero at every state change; if the condition no longer holds when it fires,
//                         it does not come up.
//   playerScreen.js:7397  with the panel up, any condition that falls takes it down at once.
//   playerScreen.js:7459  buildPauseOverlayMeta() WITHOUT data: the panel is built with what is already known about the title and
//                         comes up anyway. There is never a "loading" state here: half a card is better than an empty card waiting
//                         for the network.
//   playerScreen.js:22212 OK/Play with the panel up: takes the panel down AND resumes. Any other key: takes the panel down, brings
//                         back the controls and RE-ARMS the 5 s (:22218).
//
// WHAT WAS LEFT OUT, and why:
//
//   - NETWORK HYDRATION (hydratePauseOverlayMeta, :7264). The web asks every add-on for the meta when the panel is about to come
//     up. Here the title already came in full with the CatItem when the detail page opened: title, genre, meta, synopsis and even
//     six cast names, and extras.c already talked to Trakt. Making a new query to rewrite what is already in memory would be network
//     on top of a paused app, which is exactly when it is not needed. Accepted consequence: the cast stops at SIX names
//     (CatItem.elenco[6]), not eight. There is no eighth name stored anywhere in this port.
//   - TITLE LOGO in place of the name (:7466). The CatItem has `logo`, but it is fetched as a texture, and the panel comes up exactly
//     when the app is idle: it is not worth loading new art to replace text that is already right.
//   - "Are you still watching?" (:7154). This is another feature that shares the same <div> on the web (stillWatchingPromptVisible),
//     with a countdown and two buttons. It is not the pause panel and it is not ported here.
#ifndef NV_PAUSAO_H
#define NV_PAUSAO_H
#include <SDL2/SDL.h>

// What `pausao_evento` returns. The module does not touch playback: whoever pauses and resumes is still the player, otherwise there
// would be two owners of the `tocando` state.
enum { PAUSAO_LIVRE = 0,     // nao consumiu: trate a tecla normalmente
       PAUSAO_CONSUMIU = 1,  // o painel caiu e a tecla morre aqui
       PAUSAO_RETOMAR = 2 }; // the panel went away and the player must resume playback

// Once per frame, BEFORE the drawing. `podeSubir` is the translation of canShowPauseOverlay (:7299), and the player builds it, since
// it is the only one that knows which sheets are open. `idx` is the catalog item being played, `imdb` ITS id (#190: the drawing checks
// that the index still points at that title, because the catalog can be swapped between this frame and the drawing), and `linhaEp`
// the "S1 · E4 · Name" line that the player already builds (empty for a film). `sinopseEp` is the synopsis of the episode on screen;
// only when it is empty does the series synopsis apply. `temporada`/`episodio` (<= 0 for a film) key the Trakt comments.
void pausao_atualizar(float dt, Uint32 agora, int podeSubir, int idx,
                      const char *imdb, int temporada, int episodio,
                      const char *linhaEp, const char *sinopseEp);

// 1 from the frame in which the panel appears until the frame in which it disappears completely.
int  pausao_visivel(void);
// Casa (2026-12-14): 0..1, how much of the sheet is on screen (the controls fade their own title by it).
float pausao_anim(void);
// Casa (2026-12-14): Back over a paused film: the sheet fades out and stays away until the next key, so the
// still picture can be looked at with nothing on it. Call it AFTER pausao_activity(), which re-arms it.
void  pausao_dispensar(void);

// SOMEONE TOUCHED THE CONTROL. Restarts the 4 s clock that makes the panel come
// up, and that is what stops it returning over someone who is still using the
// player. Without it: the panel rises, a key dismisses it, its clock restarts
// from zero, and the panel is back 4 s later - taking away the controls the
// person just brought up.
//
// Call on EVERY key, not only the ones the panel consumes.
void pausao_activity(void);

// Only call this with the panel up. See the enum above.
int  pausao_evento(const SDL_Event *e);

// What the player knows and the panel does not: where the film stopped and the player's accent colour (already with the contrast
// handled by corFocoPlayer). `dur` <= 0 removes the bar and the "ends at".
// Casa (2026-12-14): barraY > 0 = the sheet shares the screen with the controls: it sits above their bar
// (barraY is its y), draws no bar, time or lower veil of its own and registers no pointer target. vaoCentro =
// half the width taken by the big buttons in the middle of the screen (0 = none): the text stays left of them.
// Casa (2026-12-16): semComentario = the player's cast panel is open on the right: the comment card stays away.
typedef struct { float pos, dur; float fr, fg, fb; float barraY, vaoCentro; int semComentario; } PausaoCena;

// The panel is a FULL-SCREEN LAYER (1920x1080 in layout units, whatever the drawable): a veil edge to edge, a "Paused" badge and clock
// at the top, the card anchored to the bottom margin and, under it, the bar of where the film stopped (a 4 px track on the content
// margin, the time at the right end). The frame stays visible behind it, only darkened.
//
// HISTORY: up to 1.5.2 it was a strip anchored by `baseY` (the top of what the player already drew), with a veil only from the top of
// the text downwards and text 1160 wide. The owner reported: "when the player is paused, the info it shows with the overlay does not
// cover the whole screen". Since the controls leave the scene while the panel is up, it no longer needs to dodge them.
void pausao_desenhar(Uint32 agora, const PausaoCena *cena);

// The "Paused" badge at the top of the panel, for anyone else who shows a pause (the live channel OSD). `direita` = 1 anchors it by
// the right edge at `x`. Returns the width.
#define PAUSAO_SELO_H 56.0f
float pausao_selo(float x, float y, int direita, float a);

// End of playback: resets the clock and the panel. Without this, the next film would open with the previous one's stopwatch already
// half run.
void pausao_fechar(void);
// The item the panel would draw now, already checked against the title (-1 = none). For tests (#190).
int  pausao_indice(void);

#endif
