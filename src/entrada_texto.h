#ifndef NV_ENTRADA_TEXTO_H
#define NV_ENTRADA_TEXTO_H
// SYSTEM KEYBOARD (AND DICTATION), per platform, behind a single API.
//
// Whoever has a text field (Spotlight, Search) asks whether there is a system keyboard, opens it,
// and receives the WHOLE VALUE of the field through an SDL event of its own. Without a system
// keyboard nothing changes: the keyboard drawn by the app stays.
//
//   if (texto_sistema_disponivel() & TS_TECLADO) show the field as clickable;
//   OK on the field:       texto_sistema_abrir(consulta, 0);
//   Speak button (TS_VOZ): texto_sistema_abrir(consulta, 1);
//   in the event loop:
//     if (e->type == texto_sistema_evento()) {
//       if (e->user.code == TS_EV_TEXTO)  spot_texto_externo(texto_sistema_valor());
//       if (e->user.code == TS_EV_FIM)    ...the keyboard closed (e->user.data1 != 0: confirmed)
//       return;
//     }
//     if (texto_sistema_aberto() && texto_sistema_engole(e)) return;
//   when closing the screen: texto_sistema_fechar();
//
// WHY THE WHOLE VALUE, and not letter by letter: on .wgt and .tpk, what edits is Samsung's IME, on
// a field OF ITS OWN (the hidden <input>, the host's Entry), and what comes out of it is the whole
// text, including correction, deleting in the middle, dictation that replaces everything. On LG and
// Android, SDL delivers SDL_TEXTINPUT and Backspace; this module accumulates them over `atual` and
// returns the same whole value. The app's field becomes a MIRROR of texto_sistema_valor() while
// texto_sistema_aberto(): one rule on the four platforms.
//
// texto_sistema_engole(e): 1 for the events that ALREADY went into the value (SDL_TEXTINPUT,
// SDL_TEXTEDITING, and the KEYDOWN/KEYUP of letter, digit, space and Backspace that the IME generates
// together). The field must not handle them again, otherwise the letter goes in twice. Arrows, OK and
// Back are NOT swallowed.
//
// main.c calls texto_sistema_observar(&e) for each event (BEFORE the app) and texto_sistema_quadro()
// once per frame: that is how the module sees the text and notices that the system keyboard closed from
// outside (Back on the TV keyboard).
//
// WHAT EACH PLATFORM DOES (details and what was measured: entrada_texto.c)
//   LG webOS  SDL_StartTextInput from the TV's SDL (libsdl2-webos, with text_model).
//   Android   SDL_StartTextInput (system IME; Gboard has a microphone).
//   .wgt      hidden <input> in tizen-shell.html: focus() calls Samsung's keyboard to type
//             (TS_TECLADO) and for the search microphone button (TS_VOZ, depending on the setting).
//   .tpk      .NET host. Release: the same button (Voz.cs). Canary: keyboard and dictation (Texto.cs).
//   Mac       nothing (the physical keyboard already types).
#include <SDL2/SDL.h>

enum { TS_TECLADO = 1, TS_VOZ = 2 };
enum { TS_EV_TEXTO = 1, TS_EV_FIM = 2, TS_EV_ERRO = 3 };

// TS_* bits. 0 = use the app's keyboard. TS_VOZ only where THIS module starts the voice (today: the
// microphone button of .tpk and .wgt). On Android the dictation stays with android_ditado_* of Spotlight.
int  texto_sistema_disponivel(void);
// `atual` is the text the field already has (the IME starts from it). voz=1 asks for dictation where
// there is one; without dictation, it only opens the keyboard.
void texto_sistema_abrir(const char *atual, int voz);
void texto_sistema_fechar(void);
int  texto_sistema_aberto(void);
// MICROPHONE BUTTON OF THE SEARCHES (.tpk and .wgt). Setting "Microphone button in search" (values in
// the order of the setting): Automatic hides the button only on TVs that say they have no microphone.
// main.c passes it on every frame.
enum { TS_MIC_AUTO = 0, TS_MIC_LIGADO = 1, TS_MIC_DESLIGADO = 2 };
void texto_sistema_mic_modo(int modo);
// 1 = the voice here is Samsung's keyboard opened by the microphone button: it does not listen yet
// (the person presses the remote's microphone), and the modal keyboard (teclado.c) does not show "Speak".
int  texto_sistema_voz_pelo_teclado(void);
// SDL type of the notices (SDL_RegisterEvents, once). user.code = TS_EV_*; in TS_EV_FIM, user.data1 != NULL
// when the person confirmed (OK/Done).
Uint32 texto_sistema_evento(void);
// Whole value of the field, UTF-8, up to 255 bytes. Valid on the app's thread.
const char *texto_sistema_valor(void);
int  texto_sistema_engole(const SDL_Event *e);

// Ganchos do laco (main.c).
void texto_sistema_observar(const SDL_Event *e);
void texto_sistema_quadro(void);

// BRIDGES (called by whoever talks to the IME from outside SDL: the .wgt JS via texto_sistema_quadro, the
// .tpk .NET host). Safe from any thread.
void texto_sistema_ponte_valor(const char *valor);
// 1 confirms, 0 cancels, -1 reports a keyboard startup failure.
void texto_sistema_ponte_fim(int confirmou);
#endif
