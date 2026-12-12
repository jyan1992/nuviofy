// CAPTURE OF THE QUOTES AND PRODUCTION-CREDITS PANELS, without network.
//
// Same reason as tests/serieaud_shot.c: a long-text panel on a TV is judged by eye, not by an
// assertion. What is under inspection here is (a) whether the focus surface follows the height of
// the line instead of having a fixed height, (b) whether the SELECTED line reads as selected in
// this base's vocabulary (filled light surface, dark text, no outline), (c) whether the quote-mark
// column holds the vertical alignment of lines of 1, 2 and 3 rows, and (d) whether the source
// credit fits.
//
// THE LINES HERE ARE NEUTRAL MEASURING TEXT, and that is ON PURPOSE, not laziness about copying the
// source. Two reasons, both practical:
//
//   1. The capture exists to judge FORM, and a famous line is the worst possible material for that:
//      whoever looks reads the line, recognizes the film and stops looking at the typography. Text
//      that says nothing returns the eye to the line break, the leading and the column, which is what
//      is under judgment.
//   2. The length here is CHOSEN to hit the limits of the design: one line, two, three, and one that
//      overflows the three and has to close with "…". Real lines fall wherever they fall, and do not
//      cover the four cases.
//
// The REAL data path is still covered, by a real test: tests/seriefrases.c uses a response from
// Wikidata and wikitext from Wikiquote copied byte for byte from the thread. This capture is not about
// data, it is about the design.
//
// It does NOT CALL dados_iniciar ON PURPOSE: without it nothing is read or written.
#include "seriefrases.h"
#include "nvtmp.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "layout.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/seriefrases.c"

typedef struct { const char *quem, *texto; } Fx;

// THE FIVE SHAPES THE DESIGN MUST HOLD, one per line, in the order they appear in the capture. The
// NAME of the speaker is generic for the same reason as the text: "Personagem A" does not distract,
// and what matters about it is its length.
//
//   0  three full lines          -> the focus surface must be three lines tall, not a fixed one
//   1  one short line            -> the surface shrinks with it; this is the case where a fixed height
//                                   would show up at once
//   2  two lines WITHOUT THE SPEAKER -> the attribution disappears and leaves no gap, and does not
//                                   push the next quote
//   3  overflows the three lines -> must close with "…" instead of ending in the middle of a word
//   4  two lines with quotes INSIDE -> the Wikiquote line often already carries dialogue quotes in
//                                   the middle; the big quote-mark column must NOT shift because of it
static const Fx FALAS[] = {
  { "Personagem A",
    "Esta primeira fala de medida e comprida o bastante para ocupar tres "
    "linhas inteiras da coluna, e existe para mostrar que a superficie de foco "
    "cresce junto com o texto em vez de ter uma altura combinada de antemao." },
  { "Personagem B", "Uma fala curta de uma linha so." },
  { "",
    "Esta fala nao tem nome de quem falou, que e o caso de perto de metade do "
    "que vem do Wikiquote, e por isso ela termina no fim do texto." },
  { "Personagem C com nome comprido",
    "Esta ultima fala de medida passa das tres linhas de proposito, e enche "
    "muito mais coluna do que cabe, para que o corte apareca na captura: o que "
    "se quer ver aqui e a reticencia fechando a terceira linha no fim de uma "
    "palavra inteira, e nunca no meio de uma, porque quem le precisa saber que "
    "o que falta foi o aplicativo que aparou." },
  { "Personagem D",
    "Uma fala de medida com \"aspas de dialogo\" dentro dela, para conferir "
    "que a coluna da aspa grande continua no mesmo lugar." }
};
// The record comes with the labels already in Portuguese because that is how addFato receives them
// from the module (it goes through i18n first). The values are invented and round; what matters here
// is the LENGTH of the awards list, the field that breaks lines most in the narrow panel.
static const Fx FICHA[] = {
  { "Orçamento", "US$ 185 mi" },
  { "Bilheteria", "US$ 1.01 bi" },
  { "Filmado em", "Cidade Um · Estúdio Dois (estúdios) · Cidade Três · Cidade Quatro" },
  { "Baseado em", "Obra de exemplo" },
  { "Prêmios", "Prêmio de exemplo de melhor ator secundário · Prêmio de exemplo de melhor edição de som · Prêmio de exemplo de melhor vilão" }
};

static void carregar(const Fx *q, int nq, const Fx *f, int nf,
                     const char *pagina, int pt, int sel) {
  int i;
  nFrases = nFatos = 0;
  for (i = 0; i < nq && i < SF_FRASE_MAX; i++) {
    snprintf(frases[i].quem, SF_QUEM, "%s", q[i].quem);
    snprintf(frases[i].texto, SF_TEXTO, "%s", q[i].texto);
    nFrases++;
  }
  // It goes through the real addFato: it is what decides the cut of a long list, and the capture exists
  // precisely to look at that cut.
  for (i = 0; i < nf; i++) {
    char v[300];
    snprintf(v, sizeof v, "%s", f[i].texto);
    primeirosItens(v, 3);
    addFato(f[i].quem, v);
  }
  snprintf(paginaWq, sizeof paginaWq, "%s", pagina);
  emPortugues = pt;
  selecionado = sel;
}

static void gravar(const char *nome, SDL_Window *win) {
  unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  int y;
  assert(pix);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
  assert(SDL_SaveBMP(s, nome) == 0);
  SDL_FreeSurface(s);
  free(pix);
  SDL_GL_SwapWindow(win);
  printf("captura: %s  (%d desenhos gfx no quadro)\n", nome, gfx_n_rect);
}

static void tela(void) {
  GfxRect a = { NV_CONTENT_PAD, 70.0f, 1060.0f, 0 };
  GfxRect b = { NV_CONTENT_PAD + 1120.0f, 70.0f,
                NV_TELA_W - NV_CONTENT_PAD * 2 - 1120.0f, 0 };
  seriefrases_desenhar(a);
  seriefrases_desenhar_fatos(b);
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : nvt("/nuvio-seriefrases");
  char nome[600];
  SDL_Window *w;
  SDL_GLContext gl;
  int i;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  w = SDL_CreateWindow("Nuvio: frases e ficha", SDL_WINDOWPOS_CENTERED,
                       SDL_WINDOWPOS_CENTERED, 1920, 1080,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(16);

  // ONE CAPTURE PER FOCUS SHAPE, not just one. The focus surface is the only rectangle of the list and
  // its height comes from the text break: if it is wrong, it is wrong DIFFERENTLY for each line shape,
  // and a single capture would hide three of the four errors. The first three show the SAME list with
  // the focus moving, so each one also serves as a capture of the UNFOCUSED state of the other four lines.
  { static const struct { int sel; const char *nome; } CASOS[] = {
      { 0, "foco-longo"    },  // foco numa fala de tres linhas
      { 1, "foco-curto"    },  // foco numa fala de uma linha
      { 2, "foco-sem-nome" },  // focus on a line with no speaker
      { 3, "foco-cortado"  }   // focus on the line that overflows and closes with "…"
    };
    size_t c;
    for (c = 0; c < sizeof CASOS / sizeof *CASOS; c++) {
      carregar(FALAS, 5, FICHA, 5, "Título de Exemplo (filme)", 1, CASOS[c].sel);
      for (i = 0; i < 60; i++) {
        SDL_PumpEvents();
        txt_novo_quadro();
        tex_novo_quadro();
        gfx_novo_quadro();
        glClearColor(NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        tela();
        if (i < 59) SDL_GL_SwapWindow(w);
      }
      snprintf(nome, sizeof nome, "%s-%s.bmp", saida, CASOS[c].nome);
      gravar(nome, w);
    } }

  // THE EMPTY STATE, which is the common one in series: the section has to SAY that the source does not
  // have the page, and not stay blank looking like a defect.
  nFrases = nFatos = 0;
  paginaWq[0] = 0;
  for (i = 0; i < 40; i++) {
    SDL_PumpEvents();
    txt_novo_quadro();
    tex_novo_quadro();
    gfx_novo_quadro();
    glClearColor(NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    tela();
    if (i < 39) SDL_GL_SwapWindow(w);
  }
  snprintf(nome, sizeof nome, "%s-vazio.bmp", saida);
  gravar(nome, w);

  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  return 0;
}
