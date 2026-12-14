// TRAILER INSIDE THE APP. Owner request, 20/09/2026, and issue #82 from rawldon:
// "when I open a trailer it takes me into a browser view and I can't get back". Two
// engines, one interface:
//
//   Samsung  the app is a page, and the YouTube player exists as an <iframe> embed
//            with the IFrame API: controllable by postMessage and positionable BEHIND
//            the canvas. `fonte` is the YouTube id.
//   LG       native app, no web view. The trailer is the IMDb MP4 (trailerimdb.h) on the
//            TV's video plane, the same as the player. `fonte` is the MP4 URL.
//
// On both, the canvas opens a hole (gfx_furo, the same as the player) where the video
// should appear, and the app's text stays on top.
//
// TWO USES:
//   autoplay   muted, in the background area of the title page, after the page settles
//              ("Trailer automático" setting);
//   full screen via the trailer button: OK pauses/resumes, Back closes.
//              With sound only on LG; on Samsung always muted (trailerfonte.h,
//              trailerfonte_com_som). Before, the button opened the TV's browser.
//
// WHICH SOURCE (Apple, IMDb, YouTube) is decided by trailerfonte.h, through the
// "Fonte do trailer" setting; here only what comes is played.
//
// On Mac there is neither a page nor a pipeline: trailer_suportado() is 0 and the button
// keeps opening the browser (extras_trailer_abrir).
#ifndef NV_TRAILER_H
#define NV_TRAILER_H
#include <SDL2/SDL.h>
#include "gfx.h"

int  trailer_suportado(void);
// Opens (or repositions) the trailer `fonte` in rectangle `r` (screen coordinates
// 1920x1080). `som` 0 = muted (autoplay; on Samsung it is always forced to 0). `cheia`
// marks the full-screen mode with its own keyboard.
void trailer_abrir(const char *fonte, GfxRect r, int som, int cheia);
void trailer_rect(GfxRect r);
// The next trailer_abrir (and its trailer_rect) plays INSIDE A POSTER on the home screen
// ("No card" mode). It only changes something in the .tpk: there the source crop becomes
// an ROI bigger than the destination, and on the poster the ROI has to be the rectangle
// itself (the caller fits the frame, LetterBox). trailer_fechar resets it.
void trailer_no_cartao(int sim);
// The SOURCE crop (sx,sy,sw,sh) that the video plane receives for a vw x vh frame with
// the zoom `z` from the setting, into a dw x dh destination: the zoom is the usual
// letterbox, then "cover" in the destination's proportion, from the centre. Without it the
// plane stretched the source into the destination (the 1920x528 banner of the Default
// one squashed the trailer in half). Pure arithmetic: the tests call it directly.
void trailer_recorte(int vw, int vh, float z, float dw, float dh,
                     int *sx, int *sy, int *sw, int *sh);
void trailer_fechar(void);
// Casa (2026-12-14): fades the black foot of a slid-up trailer into the page background (no-op otherwise).
void trailer_base_desenhar(GfxRect r, float alfa);
// Music page owns the shared media backend, including between previews.
void trailer_bloquear_musica(int sim);
int  trailer_aberto(void);
// Tests (desktop): fake native trailer. -1 off, 0 open but no image (stall), 1 playing.
void trailer_teste_falso(int tocando);
// Changes on each opened trailer source: a previous main session lost the pipeline, even
// if that trailer had already ended or used the same URL.
unsigned trailer_geracao(void);
int  trailer_cheia(void);
// 1 when there is video actually playing: only then does the page open the hole. Before
// that, a black hole on screen would be worse than the art.
int  trailer_tocando(void);
// #338: 1 while a trailer plays FOR REAL, and 0 on the pause of the native full screen,
// where trailer_tocando stays stuck at 1 (the performance meter comes back; see trailer.c).
// The main feeds desempenho_trailer with this.
int  trailer_medidor_esconde(void);
// 1 when the PLANE can appear: whoever draws the hole (background, highlight, full screen)
// asks this besides trailer_tocando. On the .tpk (#178) the zoom crop is only requested
// ~800 ms after playing starts; until it settles, the whole frame with its letterbox would
// be on screen, and the person would see "letterbox for 1 s, then zoom". Until then the
// art stays (or black in full screen). Safety: 2 s after playing starts it shows anyway,
// it never holds the trailer back. On LG and .wgt it is always 1.
int  trailer_mostra_video(void);
// 1 when the last element closed by the updater ended with an error. It lets the hero try
// the next source (Apple -> YouTube) only once, without confusing a voluntary close with a
// network failure.
int  trailer_falhou(void);
// Raw element state, for LOG only: -2 no element, -1 created, 1 playing, 3 buffering,
// 0 ended, -3 error (Samsung). On LG it returns -9 (there is no element).
int  trailer_estado(void);
// Current rectangle, for whoever draws the hole.
GfxRect trailer_retangulo(void);
// WHO OPENED the open trailer, and for which title (imdb). The home highlight marks
// TRAILER_DONO_HOME right after opening; the title page, when it ADOPTS this trailer
// (trailerfonte.h, NV_TRAILER_CONTINUA_DETALHE), changes the mark to TRAILER_DONO_DETALHE,
// and the home stops closing what is no longer its own. trailer_fechar resets it. Without
// a mark (any other caller) it is NONE, as before.
enum { TRAILER_DONO_NENHUM = 0, TRAILER_DONO_HOME = 1, TRAILER_DONO_DETALHE = 2,
       TRAILER_DONO_EXPLORAR = 3 };   // Casa (2026-12-12): the Discover page
void        trailer_marcar_dono(int dono, const char *imdb);
int         trailer_dono(void);
const char *trailer_dono_imdb(void);
// Takes the open trailer (outside full screen) to `r` with `som`, WITHOUT changing the
// source or reopening the player. 0 when there is nothing to take.
int  trailer_continuar(GfxRect r, int som);
// 1 with the trailer open and with sound (the effective `som` of the last trailer_abrir).
int  trailer_com_som(void);
// Full-screen mode keyboard. 1 when it consumed the key.
int  trailer_evento(const SDL_Event *e);
void trailer_atualizar(Uint32 agora);

// The full-screen trailer is paused (the OSD only appears then).
int  trailer_pausado(void);
// The minimal full-screen trailer OSD, above the hole: a pill "Trailer · title", a thin
// bar, time and Continue. It only draws while the trailer is paused.
void trailer_osd_desenhar(const char *titulo, float a);
#ifdef NV_SHOT_HOOKS
void trailer_shot_pausado(int sim);
#endif

#endif
