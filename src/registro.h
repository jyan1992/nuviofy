// ON-SCREEN LOG PANEL, and the notice that teaches the gesture to open it.
//
// WHY IN C AND NOT IN THE HTML SHELL. On the Tizen target there is already a diagnostic panel built in DOM
// (tools/tizen-shell.html), and it was born from a real need: the TV showed a black screen and there were no DevTools
// at hand. But on webOS there is NO SHELL AT ALL - the app is a native ARM binary, the printf goes to /tmp/nuvio.log
// because of the freopen at startup, and reading that file requires telnet or photographing the screen. In other words:
// without a C version the owner would have the log on one TV and not on the other, with two different gestures. This
// module is the SAME gesture (red key) on both.
//
// WHERE THE LINES COME FROM: from the log the app ALREADY produces, not from a new mechanism. The app has hundreds of
// scattered printf calls; rewriting them to go through a macro of our own would be the riskiest change possible and,
// worse, a ring fed only by the CONVERTED printf calls would show half a log - and a diagnostic panel that hides half
// the lines lies about what happened. So:
//   - webOS (and Mac with NUVIO_LOG): reads the END of the file when the panel opens. With the panel closed it costs
//     nothing: no file is opened, no line is formatted.
//   - Tizen: there is no useful file (the freopen does not happen there). The printf goes to Module.print, which the shell
//     sends to the console AND keeps as plain text in window.__nvLinhas - and that is where this panel reads from. Same
//     source, with no second capture mechanism.
//
// WHAT IS CUT IN THE DISPLAY. The log of a video app carries the title watched and the source URL, and addon/debrid URLs
// carry the debrid key embedded in the PATH (see debrid.c: "[debrid] %s -> %.60s"). A panel on the living-room TV would
// expose that to whoever is in the room. Decision: the TITLE stays (it is already on the app's screen and it is the
// information that makes the log useful for anything), and the URL is cut to the HOST - from "https://casa.exemplo/d/CHAVE/arquivo.mkv"
// only "https://casa.exemplo/…" remains. The host matters for diagnosis ("which addon answered"), the path is a credential.
#ifndef NV_REGISTRO_H
#define NV_REGISTRO_H
#include <SDL2/SDL.h>

// Path of the file where the app dumps stdout/stderr, or NULL when this build redirects nothing. main.c uses THIS in the startup
// freopen: one place decides the path, and it is the same one the panel reads. Without it the two sides would agree on
// "/tmp/nuvio.log" by coincidence.
const char *registro_arquivo(void);

// 1 when the event was CONSUMED. The caller has to return right away - the same convention as the other layers of app.c.
int  registro_evento(const SDL_Event *e);

// Draws on top of EVERYTHING. With the panel closed and no pending notice, it costs an integer test: no file reading or
// per-frame formatting.
void registro_desenhar(void);

// Opens the first-run notice, if this installation never showed it. It can be called on every frame: the decision happens
// once and is cached.
void registro_aviso_primeira_vez(void);

// 1 while the panel is open. app.c uses it to FREEZE the screen behind: the panel is glass (Glass UI, 03/10), so the last frame
// of the screen is painted ONCE into a texture on opening and the following frames only copy that texture.
int  registro_aberto(void);

// Opens the panel without the red key (Ajustes > Sobre e ajuda > "Ver o registro na tela"): not every LG remote has the color row.
void registro_abrir(void);
// Same reading island; an informative notice after adding a source, once per TV.
void registro_legal_abrir(void);
void registro_aviso_legal(void);
int registro_legal_aberto(void);
// 1 after the panel has been opened from Ajustes once (the "NOVO" on the line).
int  registro_ja_aberto(void);

// THE LOG SENDING PANEL (Ajustes > Sobre e ajuda > Enviar registro, and the "Enviar agora" of the panel): a modal island with the end
// of the log, the progress, the six-character CODE of the receipt (regcodigo.h) or the reason for failure (server, TV without internet,
// deadline). Opening it already triggers the send, except without internet: then it only explains and waits for the network (avisos.h).
void registro_envio_abrir(void);
int  registro_envio_aberto(void);
int  registro_envio_evento(const SDL_Event *e);   // 1 = consumido
void registro_envio_desenhar(void);
// Pointer test (#99): 0 = "Tentar de novo", 1 = "Fechar" (on error).
int  registro_envio_teste_foco(void);
// The end of the log in mono, in a box (the mockup's "package"): the preview of the "Enviar registro" line in the Ajustes inspector
// and the left of the sending panel. `n` = how many lines; `rotDir` is the text to the right of the file name.
void registro_pacote(float x, float y, float w, float h, int n, const char *rotDir, float a);

#endif
