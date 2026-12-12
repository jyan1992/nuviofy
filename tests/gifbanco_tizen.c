// GIF BENCH IN THE BROWSER (tests/gifbanco-tizen.sh, #84): the real gif_textura,
// with WebGL and pthreads, playing each GIF until the first complete loop.
// Compiles against the NEW gif.c or against the one from 1.4.6 (-DNV_BANCO_ANTIGO,
// with its decodificador.js), and measures the same on both:
//
//   volta     ms of the first complete loop (the "[gif] deu a volta" line)
//   fio       ms spent INSIDE gif_textura on the main thread, per GIF frame
//   pior      the longest call (ms)
//   quadros   screen frames (rAF) in the period, and how many went past 50 ms
//
// The OLD one is called every 67 ms, as home.c and perfilsel.c called it (and, with
// -DPASSO_MS=0, on every draw, to separate the step from the decode); the NEW one on
// every draw, as they call it now.
#include "../src/gif.h"
#include <emscripten.h>
#include <emscripten/html5.h>
#include <stdio.h>
#include <string.h>

#ifdef NV_BANCO_ANTIGO
// The gif.c from 1.4.6 asks the art cache whether there is art in the queue; there is none here.
void tex_estatisticas(int *itens, int *pend, long *bytes, int *quentes, long *bq) {
  if (itens) *itens = 0;
  if (pend) *pend = 0;
  if (bytes) *bytes = 0;
  if (quentes) *quentes = 0;
  if (bq) *bq = 0;
}
#define NOME "antigo"
#ifndef PASSO_MS
#define PASSO_MS 67.0
#endif
#else
#define NOME "novo"
#endif
#ifndef PASSO_MS
#define PASSO_MS 0.0
#endif

EM_JS(int, voltas, (), { return Module.nvVoltas | 0; });
EM_JS(void, fim, (), { Module.nvFim && Module.nvFim(); });

static const struct { const char *arq; int larg; } G[] = {
  { "/a35.gif", 200 }, { "/b75.gif", 480 }, { "/c198.gif", 200 },
};
static int gi, voltasAntes, chamadas, quadrosTela, lentos;
static double inicio, ultimaChamada, ultimoQuadro, fioMs, pior;

static void laco(void) {
  double t = emscripten_get_now();
  if (gi >= (int)(sizeof G / sizeof G[0])) return;
  if (ultimoQuadro > 0.0) { quadrosTela++; if (t - ultimoQuadro > 50.0) lentos++; }
  ultimoQuadro = t;
  if (!inicio) { inicio = t; voltasAntes = voltas(); gif_parar(); }
  if (t - ultimaChamada >= PASSO_MS) {
    double a = emscripten_get_now(), d;
    gif_textura(G[gi].arq, G[gi].larg);
    d = emscripten_get_now() - a;
    fioMs += d;
    if (d > pior) pior = d;
    chamadas++;
    ultimaChamada = t;
  }
  if (voltas() > voltasAntes || t - inicio > 60000.0) {
    printf("BANCO %s(passo %.0f) %s chamadas=%d fio_total=%.1fms pior=%.2fms quadros_tela=%d acima_50ms=%d periodo=%.0fms\n",
           NOME, PASSO_MS, G[gi].arq, chamadas, fioMs, pior, quadrosTela, lentos, t - inicio);
    fflush(stdout);
    gif_parar();
    gi++;
    inicio = 0.0; chamadas = 0; fioMs = 0.0; pior = 0.0; quadrosTela = 0; lentos = 0; ultimoQuadro = 0.0;
    if (gi >= (int)(sizeof G / sizeof G[0])) { printf("FIM\n"); fflush(stdout); fim(); }
  }
}

int main(void) {
  EmscriptenWebGLContextAttributes at;
  EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx;
  emscripten_webgl_init_context_attributes(&at);
  at.majorVersion = 1;
  ctx = emscripten_webgl_create_context("#canvas", &at);
  if (ctx <= 0) { printf("BANCO sem WebGL\nFIM\n"); fflush(stdout); fim(); return 0; }
  emscripten_webgl_make_context_current(ctx);
  emscripten_set_main_loop(laco, 0, 0);
  return 0;
}
