// MAGIC REMOTE POINTER (#99) AND DIRECT TOUCH (#216).
//
// HOW IT ARRIVES. On webOS the pointer is a wl_pointer of the compositor, and the LG's SDL
// delivers it as a common mouse: SDL_MOUSEMOTION in window coordinates,
// SDL_MOUSEBUTTONDOWN/UP on the click (the remote's OK with the cursor on screen) and
// SDL_MOUSEWHEEL on the wheel. Besides that, the SDK's SDL_webOS.h defines two
// SYNTHETIC KEYS that are not keys: 484 (SDL_WEBOS_SCANCODE_CURSOR_SHOW) and
// 485 (..._CURSOR_HIDE), sent when the system shows or hides the cursor
// (arrow pressed, cursor fell asleep). And the function SDL_webOSCursorVisibility() asks
// the compositor to show/hide its cursor: RetroArch calls it with 0
// on every direction key. It is looked up by dlsym: the device's SDL is
// another binary from the SDK's, and on a firmware without it the app must not
// fail to open.
//
// THE ARROW IS THE SYSTEM'S ON webOS. The LG's SDL only delivers movement and click
// with SDL_ShowCursor on (MEASURED on the C9, see main.c), so there the arrow
// you see is the compositor's and this module draws none. On the Mac the system cursor
// stays off and the module draws its own circle.
//
// WHAT THIS MODULE DOES. It keeps where the pointer is (LOGICAL coordinates,
// 1920x1080, the same as the layout) and translates the pointer into what the interface
// already understands:
//   - HOVERING focuses. Each screen registers, during the drawing, the
//     focusable rectangles (ponteiro_alvo); on the next movement the topmost one under
//     the cursor gets `focar` called, which puts the focus there through the SAME variable
//     that the arrows change.
//   - CLICK and OK: focuses the target and delivers KEYDOWN RETURN on the button going down and
//     KEYUP on the button going up. The "hold" (poster menu) comes out by itself, because
//     the screens measure the time between the two. A target with its own `ativar` (the
//     player's time bar, the background that closes a sheet) calls it instead
//     of the OK.
//   - WHEEL becomes arrows: up/down, and left/right on the side wheel.
//   - FINGER (#216): touch = focus + OK; dragging delivers deltas to the layer,
//     with inertia on release. In the preview, a drag without a scrollable layer is
//     consumed; on TVs it keeps the arrows. A draggable target calls the ativar.
//     Holding without dragging confirms a long OK once at the threshold; releasing
//     after that does not become another click.
//   - REMOTE ARROW hides the cursor; it comes back with a real movement (short window and
//     distance threshold: the tremor of whoever presses the arrow does not count). Still for a few seconds, it disappears by itself.
//
// ZERO COST WITHOUT A POINTER: with the cursor hidden ponteiro_alvo() returns on the
// first line and nothing is drawn. Whoever never picks up the Magic Remote pays one
// comparison per target.
//
// LAYERS. A sheet or modal calls ponteiro_camada() before drawing: the targets behind it stop
// counting (only whoever has the keyboard may have the pointer). A layer with NO target at all, a screen that does not yet register anything, receives the click
// as a plain OK, so the pointer never leaves the person stuck.
#ifndef NV_PONTEIRO_H
#define NV_PONTEIRO_H
#include <SDL2/SDL.h>

typedef void (*PonteiroFn)(int a, int b);

enum {
  PONT_ROL_INICIO, PONT_ROL_MOVER, PONT_ROL_SOLTAR,
  PONT_ROL_INERCIA, PONT_ROL_FIM, PONT_ROL_CANCELAR
};
typedef struct {
  int fase, eixoY;             // eixo travado: 1 vertical, 0 horizontal
  float delta, velocidade;     // sentido do dedo: px logicos e px/ms
  float x, y;                 // origin of the DOWN, on the current logical screen
} PonteiroRolagem;
typedef int (*PonteiroRolagemFn)(const PonteiroRolagem *e);

typedef struct {
  float x, y, w, h;
  PonteiroFn focar;    // hover (and before the OK of the click). May be NULL.
  PonteiroFn ativar;   // own click in place of the OK. May be NULL.
                       // Both NULL = barrier: absorbs the click, does nothing.
  int a, b;
  int arrasta;         // ponteiro_alvo_arrastavel: o dedo arrasta, nao rola
  PonteiroFn segurar;  // own focus before the long OK of a target with ativar
} PonteiroAlvo;

void ponteiro_iniciar(void);
// New profile opening: cancels the input of the previous screen and waits for its
// new targets. Keeps the device, the system cursor and the window calibration.
void ponteiro_abrir_sessao(void);
// Cancels the finger gesture in the event thread, before a system release.
void ponteiro_cancelar_toque(void);
// Cancels only a pending activation of the target with this focus. Gestures of
// another layer, drags and long touches already consumed stay as they were.
int ponteiro_cancelar_alvo(PonteiroFn focar);
// Diagnostics: logs events that are not keys (see ponteiro.c). Every event.
void ponteiro_diag(const SDL_Event *e);

// Filters one SDL event. Returns 1 when the event was the pointer's and has already been
// handled (the caller must not pass it on). `entregar` receives the keys the pointer synthesizes (OK, wheel arrows).
int  ponteiro_evento(const SDL_Event *e, void (*entregar)(const SDL_Event *));

// Once per frame, BEFORE the drawing: clears the list that the drawing is going to build
// and puts the cursor to sleep due to inactivity.
void ponteiro_quadro(Uint32 agora);

// Draws the cursor, last in the frame, and CLOSES the frame: the list built
// becomes the one that the events of the next loop query. Always call it, even without
// cursor (without it, it is only the list swap).
void ponteiro_desenhar(void);

// Is it worth registering targets? Cursor on screen or touch device. On Android the targets
// exist before the first finger, without drawing a cursor.
int  ponteiro_ativo(void);

void ponteiro_alvo(float x, float y, float w, float h,
                   PonteiroFn focar, PonteiroFn ativar, int a, int b);
void ponteiro_camada(void);
// Continuous scroll of the current layer, registered during the drawing. START
// receives delta/speed zero: returning 1 captures the gesture. MOVE delivers the
// full displacement since the DOWN and then each piece on the locked axis;
// subtract delta from the offset so the content follows the finger. RELEASE precedes
// INERTIA/END. Returning 0 on INERTIA stops at the limit; on the other events, apart from
// START, the return is ignored. CANCEL ends a captured gesture that was invalidated.
// Captured never becomes an arrow or OK. ponteiro_camada discards the registration from
// behind. In the preview, with no registration or with START refused, the drag is consumed
// with no navigation or click. On TVs, it keeps the scrolling by arrows.
void ponteiro_rolagem(PonteiroRolagemFn fn);
#ifdef NV_TOUCH_UI
// Pulling the left edge of the layer to the right opens the navigation directly.
// The width follows the drawing scale. A new layer discards the registration.
typedef void (*PonteiroBordaFn)(void);
void ponteiro_borda_esquerda(float largura, PonteiroBordaFn ativar);
// The pill/rail only receives touch while the same layer allows opening the menu.
int ponteiro_borda_registrada(void);
void ponteiro_borda_ativar(void);
#endif
// The same target, clipped to the vertical band [y0, y1): the window of a grid
// that scrolls under a fixed header. The part of the card that the scroll hid does not receive the pointer (the header lives over it). It is the only path
// for grids: each screen only states its band.
void ponteiro_alvo_faixa(float x, float y, float w, float h, float y0, float y1,
                         PonteiroFn focar, PonteiroFn ativar, int a, int b);
// Marks the LAST registered target as draggable by finger (#216): dragging over it calls the `ativar` on each movement, instead of scrolling the screen. That is the player's
// time bar.
void ponteiro_alvo_arrastavel(void);
// Target with its own ativar: optionally allows a long OK by finger using
// this focus (the season tab, for example). It does not change click or hover.
void ponteiro_alvo_segurar(PonteiroFn focar);
// 1 only during the RETURN pair that confirms a held finger. The screens
// decide by the long OK path; keyboard and mouse keep their own clock.
int  ponteiro_ok_longo(void);
// 1 while focus/ativar are running because of a FINGER (and not of the Magic
// Remote). The player uses it for touch = show controls and drag = seek.
int  ponteiro_toque(void);
// There is a touch screen (Android, or a finger has already arrived): small targets grow.
int  ponteiro_tem_toque(void);

// When the pointer last moved, by the pointer's own clock (0 = never). A touch
// counts too: a finger resting on the screen is still a hand on the remote.
//
// It exists because motion does NOT reach the player as an event: main.c consumes
// it in the pointer, and inside a single target `mover()` returns early (the hover
// only fires when the target CHANGES), so a hand resting on a button produces
// nothing at all. Whoever needs "is the person still moving the remote?" asks here.
Uint32 ponteiro_last_motion(void);

// Current logical position (for whoever activates by coordinate, such as the time bar).
float ponteiro_x(void);
float ponteiro_y(void);

// --- pure, for tests/ponteiro.c ------------------------------------------
// Index of the target ON TOP (the last registered: ponteiro_camada has already discarded
// the ones behind) that contains (x, y); -1 if none.
int  ponteiro_achar(const PonteiroAlvo *v, int n, float x, float y);
// Injectable clock: 0 goes back to SDL_GetTicks.
void ponteiro_teste_relogio(Uint32 (*fn)(void));
// Window size for the window -> logical conversion (0 = SDL_GetWindowSize).
void ponteiro_teste_janela(int w, int h);
// Injectable touch availability, without needing hardware in the test.
void ponteiro_teste_toque(int ligado);
// The list that the hit-test reads now (the one from the last closed frame): the
// screen tests check what each screen registered, without knowing its geometry.
int  ponteiro_teste_lista(const PonteiroAlvo **v);
// Fake SDL_webOSCursorVisibility (only with -DNV_PONT_WEBOS_TESTE).
void ponteiro_teste_cursor_sistema(SDL_bool (*fn)(SDL_bool));

#endif
