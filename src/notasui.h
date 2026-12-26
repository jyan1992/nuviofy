// RATINGS DRAWING on the title page: the hero line (brand + value on the site's
// scale), the "Notas" section (rating card + blocks per source) and the "Notas
// por episodio" card of the "Numeros da temporada" block (serieaud.c). The
// decisions (scale, colour, order, fit) live in notasfontes.c; here it only draws.
#ifndef NV_NOTASUI_H
#define NV_NOTASUI_H
#include "extras.h"
#include "notasfontes.h"
#include "gfx.h"
#include <SDL2/SDL.h>   // Casa (2026-12-15): item 25, the sheet takes SDL events and ticks

// --- title line ---------------------------------------------------------------
typedef struct {
  int   n;                       // itens que ficaram
  int   fonte[EX_NFONTES];
  int   cru[EX_NFONTES];
  float larg[EX_NFONTES];        // item width, WITHOUT the gap before it
} NotasPlano;

// Chooses the sources (ajustes_nota_titulo AND nota > 0), in the fixed order of
// the line, and drops the lowest-priority ones until they fit in `disp` (free
// width from the point where the line starts). `leadPrimeiro` is what comes
// before the FIRST item (the separator dot, or 0 at the start of the line); the
// others take 24 px. `cru[f]` is extras_nota(f): 0 = no rating. `querer`
// (optional, EX_NFONTES bytes) replaces ajustes_nota_titulo: it serves the test.
void  notasui_planejar(NotasPlano *p, const int cru[EX_NFONTES], float disp,
                       float leadPrimeiro, const unsigned char *querer);
// Draws the line with the vertical centre at `yc`. Returns the x where it stopped.
float notasui_desenhar_linha(const NotasPlano *p, float x, float yc, float a);
// 1 = Trakt goes by its logo (red check) and Metacritic by its logo (until switched off).
void notasui_modo_icone(int ligado);
// The same with another gap between the ratings (the pause panel breathes more).
float notasui_desenhar_linha_vao(const NotasPlano *p, float x, float yc, float vao, float a);
// Width of the line with that gap.
float notasui_plano_largura(const NotasPlano *p, float vao);
// Casa (2026-12-18): the green thumb and its percentage (polegar.h), for the pause panel and the long-press info.
// `yc` is the line's centre; `a` 0 only measures. 0 = nothing (returns 0).
float notasui_polegar(float x, float yc, int pct, float a);

// --- secao "Notas" -------------------------------------------------------------
typedef struct {
  int cru[EX_NFONTES];           // extras_nota(f) (IMDb already with the catalogue reserve)
  // Notas por episodio (serie). nTemp 0 = sem grade. Decimos: 72 = 7.2.
  int nTemp;
  int (*tempNum)(int t);
  int (*nEps)(int t);
  int (*epNum)(int t, int i);
  int (*epNota)(int t, int i);
  int notaPessoal;              // Half-star value, 0 when unrated.
} NotasSecao;

// The section (Glass UI 1.8): rating card on the left (average, critic vs public,
// lowest/highest) and a TWO-column grid with a block per source. Each block is
// only drawing: focus stops at the average card (the big number).
int   notasui_fontes_tem(const NotasSecao *s);
int   notasui_fontes_n(const NotasSecao *s);      // blocos de fonte (desenho)
// CONTENT height (without the header that detail.c draws). Cheap: it rasterises nothing.
float notasui_fontes_altura(const NotasSecao *s);
// Draws with the top-left corner at (x, y); `y` may be off screen (costs
// nothing). `foco[0]` is the focus spring 0..1 of the average card (NULL = none).
// Returns the height used.
float notasui_fontes_desenhar(const NotasSecao *s, float x, float y, float a,
                              const float *foco);

// Casa (2026-12-15): item 25, the RATINGS SHEET. OK on the average card opens it over the page, on the
// right: one row per source (logo, name, critics/audience and votes, 0..100 bar with the average tick,
// score in the site's format in a square coloured by nf_cor_nota). UP/DOWN move row by row and the list
// scrolls on a spring; Back closes; OK/LEFT/RIGHT are eaten. The title page owns the timing: it opens it,
// hands over every event while notasui_folha_aberta(), and calls notasui_folha_desenhar on top of
// everything on every frame (it returns at once when nothing is on screen, and keeps drawing while the
// sheet slides out after Back).
void notasui_folha_abrir(const NotasSecao *s);
int  notasui_folha_aberta(void);
// `ja` = 1 hides it at once with no slide (the page is closing); 0 slides it out.
void notasui_folha_fechar(int ja);
void notasui_folha_evento(const SDL_Event *e);
void notasui_folha_desenhar(Uint32 agora);
// TEST: the row in focus; -1 with the sheet closed.
int  notasui_folha_teste_foco(void);

// "Notas por episodio" card of the "Numeros da temporada" block (series): seasons
// x episodes inside `card`; (selT, selI) is the episode in focus in the block
// (season index in `s`, episode index), -1 = none.
void  notasui_mapa_card(const NotasSecao *s, GfxRect card, int selT, int selI, float a);

// ESCALA DE COR comum as notas e aos graficos: laranja < 70, amarelo 70..82,
// verde > 82 (0..100). A rampa e a mesma paleta, continua, para nota de
// episodio em decimos (6,0 laranja .. 9,0+ menta).
void  notasui_cor_faixa(int n100, float *r, float *g, float *b);
void  notasui_cor_rampa(int decimos, float *r, float *g, float *b);
// Material of the cards (glass or solid, as set in Ajustes), the same as the blocks.
void  notasui_painel(GfxRect r, float raio, float a);
// Returns the text gate (new title page).
void  notasui_reiniciar(void);

// THE SOURCE LOGO, on its own (PNG from art/marcas): on the left at `x`, centred
// on `yc`, with height `h`. Returns the width; 0 when the source has no PNG.
// notasui_marca_largura measures without drawing: the same width before and after
// the texture loads, so the badge does not change size on the second frame.
float notasui_marca_largura(int fonte, float h);
float notasui_marca(int fonte, float x, float yc, float h, float a);

// A single mark (for the cards of the ratings tab): centred at (xc, yc) inside a
// box `h` high. Returns the width used.
float notasui_marca_cartao(int fonte, int cru, float xc, float yc, float h, float a);

#endif
