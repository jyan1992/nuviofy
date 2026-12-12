#ifndef NV_TPK_H
#define NV_TPK_H
// SAMSUNG .tpk TARGET (Tizen 6+). It goes into EVERY unit through `-include src/tpk.h`
// (tools/tpk.sh); outside NV_TPK it is empty.
//
// On a Samsung TV a third-party app is not a C process: it is a .NET app, and only it
// gets a window. The host (tizen-tpk/NuvioTpk) opens a GLWindow and, on every frame,
// calls nv_tpk_quadro() on the NUI drawing thread. Nuvio's C runs the usual main() on
// its own thread, and the GLWindow's EGL context passes from one thread to the other
// on every frame (tpk.c). That is why the SDL here is the "dummy" video one (event
// queue, time, threads, surfaces) and the SDL window/GL calls become these, without
// touching the main.c loop.
#ifdef NV_TPK
#include <SDL2/SDL.h>

void *tpk_gl_criar(void);
void *tpk_gl_corrente(void);
void  tpk_gl_trocar(void);
int   tpk_gl_intervalo(int intervalo);
void  tpk_tamanho(int *w, int *h);
void  tpk_pedir_saida(int w, int h);
int   tpk_gl_atributo(SDL_GLattr a, int *v);

// The window still belongs to SDL (dummy): SDL_GetWindowSize and the event queue
// keep working. Without SDL_WINDOW_OPENGL, which dummy refuses.
#define SDL_CreateWindow(t, x, y, w, h, f) SDL_CreateWindow((t), (x), (y), (w), (h), 0)
#define SDL_GL_CreateContext(w)            ((void)(w), (SDL_GLContext)tpk_gl_criar())
#define SDL_GL_DeleteContext(c)            ((void)(c))
#define SDL_GL_GetCurrentContext()         ((SDL_GLContext)tpk_gl_corrente())
#define SDL_GL_SwapWindow(w)               ((void)(w), tpk_gl_trocar())
#define SDL_GL_SetSwapInterval(i)          tpk_gl_intervalo(i)
#define SDL_GL_SetAttribute(a, v)          ((void)(a), (void)(v), 0)
#define SDL_GL_GetAttribute(a, v)          tpk_gl_atributo((a), (v))
#define SDL_GL_GetDrawableSize(w, a, b)    ((void)(w), tpk_tamanho((a), (b)))
#define SDL_GL_GetCurrentWindow()          ((SDL_Window *)NULL)

// NV_TPK40: ONLY the libnuvio.so of the Tizen 4/5 package (NuvioTpk40), which
// tools/tpk.sh compiles separately, without _Thread_local (rede.c) and with DT_HASH,
// because the host of these TVs may load it through its own ELF loader (Program40.cs).
// The libnuvio.so of the Tizen 6+ hosts does NOT have this macro and does not change.
#ifdef NV_TPK40
// Trail of steps in data/tpk-etapas.txt (#180): a line "begin X" / "ok X ..." /
// "fail X ..." / "note ...", with open/write/close and O_APPEND, no buffer and no
// signal handler. The .NET host writes to the SAME file, and on the next start it
// shows on screen the step that was left without "ok". Before nv_tpk_iniciar there
// is no path: the call is ignored.
void nv_tpk40_etapa(const char *linha);
#endif
#endif

#endif
