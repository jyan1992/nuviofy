// PERFORMANCE METER ON THE CLOCK ISLAND (registry mockup, frames 15 and 16, approved on
// 03/10; inside the island at the owner's request, 03/10 evening). The numbers are those
// of the FPS= line that main.c already writes every 3 s: frames per second, the worst
// frame of the window, janks, textures on screen, the queue and the texture dumps, the
// app's memory and the image cache. Enabled in Settings > Desempenho desta TV >
// "Medidor de desempenho" (off by default). It costs one sample every 3 s, not per frame.
//
// IT IS NO LONGER A LOOSE LAYER: it was its own island in the corner opposite the clock and
// covered the island's animations. Now it is CONTENT of the clock island (ilha.c outside
// the player, plrilha.c inside it), in its material:
//   Minimo  on the SAME line as the time: thread, dot, "60 fps", worst frame and RAM;
//   Menor   the time line with the fps, and a second compact line underneath;
//   Grande  the island grows below the time with the whole panel (worst-frame graph,
//           memory, textures, cache).
// Whoever draws the island decides when there is room: with a notice, activity, modal,
// an island flight or the trailer playing (Home highlight, title page), the meter goes
// away (Minimo beside a card, if it fits) and comes back when the island is free again.
// Below 45 fps (the cutoff of the slow [gpu-modos] mode) the dot and the number turn
// amber, the only colour.
#ifndef NV_DESEMPENHO_H
#define NV_DESEMPENHO_H
#include <SDL2/SDL.h>
#include "gfx.h"

// O indice e o de Ajustes (V_MEDIDOR, ajustes_medidor_desempenho).
enum { DS_DESLIGADO = 0, DS_MINIMO, DS_MENOR, DS_GRANDE };

void desempenho_amostra(float fps, float piorMs, int janks, int texTela, float texTelaMb,
                        int filaTex, int despejos, int despejosTela, float rssMb);
// The shape chosen in Settings; DS_DESLIGADO while there is no sample yet.
int   desempenho_forma(void);
// With a trailer playing (Home highlight or title page; main.c sends it every frame) the
// meter goes away: the shape becomes DS_DESLIGADO until the trailer stops.
void  desempenho_trailer(int tocando);
// THE STRIP ON THE TIME LINE, just after it: width (with the gap and the front line; 0 =
// nothing) and drawing, with `x` at the right tip of the time and `yc` the middle of the
// line. In Menor/Grande it is only the dot and the fps.
float desempenho_linha_w(int forma);
void  desempenho_linha(int forma, float x, float yc, float a);
// THE BODY, below the time line (Menor and Grande; 0 x 0 in Minimo). `r` is the whole area
// below the line, at the island's width.
void  desempenho_corpo_tam(int forma, float *w, float *h);
void  desempenho_corpo(int forma, GfxRect r, float a);

#ifdef DESEMPENHO_TESTE
void desempenho_teste_serie(const float *pior, int n);
// Forma fixa para capturas (-1 = a de Ajustes).
void desempenho_teste_forma(int forma);
#endif
#endif
