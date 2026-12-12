// THE LIVE STATISTICS CARD in the player (mockup stats-velocidade, screens
// 2 and 3, approved on 07/10). It opens through the "Estatisticas" shortcut of the Central de
// controle; the account and the origin of each number are in estatvivo.h.
//
// Three sizes: Completo (all the measures), Compacto (the main ones) and Minimo
// (a thin line). The panel uses the glass and the measures of the player's sides and
// shares the clock's top/inset and stays fixed at the selected size and side ("Ajustes",
// "Lado das estatisticas"). Modal: OK changes the size; Left/Right change the
// side; DOWN pins and returns focus to the player. UP focuses a pinned panel;
// OK resizes, LEFT/RIGHT change side, UP unpins, Back/DOWN return to the player.
// Back closes an unpinned panel; the Central also unpins.
// The opening size is the one from Ajustes (or the last one used). Everything moves on the spring
// (anim.h): opening/closing, changing size and side, and the numbers. The sample runs 1x/s
// while there is video in the player, open or not: it is what gives the peak, the average and
// the reconnections "since the film opened".
//
// COST IN THE PLAYER (TCL/Mali are limited by the GPU): solid rectangles, no blur
// or large shadow; the texts change 1x/s and live in the text cache.
#ifndef NV_ESTATVIVOUI_H
#define NV_ESTATVIVOUI_H
#include <SDL2/SDL.h>
#include "estatvivo.h"
#ifdef ESTATVIVO_TESTE
#include "gfx.h"
#endif

enum { EV_TAM_COMPLETO, EV_TAM_COMPACTO, EV_TAM_MINIMO, EV_TAM_N };

void estatvivo_abrir(void);
void estatvivo_fechar(void);
int  estatvivo_aberto(void);       // panel owns focus (modal)
int  estatvivo_fixado(void);       // pinned; UP can focus it without unpinning
int  estatvivo_tamanho(void);      // EV_TAM_*
// Rectangle (x y w h) in the virtual canvas for each size and side: fixed dimensions
// das laterais do player, FIXAS por tamanho (nao dependem de numero nenhum).
void estatvivo_retangulo(int tam, int esquerda, float *g);
void estatvivo_retangulo_atual(float *g);   // of the current size and side
// Keyboard of the open card. `cimaDela` = another layer/focus uses UP in this
// frame (sheet, notices, guide overlay, time bar, "Pular abertura"):
// the UP that would focus the pinned panel is theirs. 1 = consumed.
int  estatvivo_evento(const SDL_Event *e, int cimaDela);
// Once per frame (cheap: it only works 1x/s).
void estatvivo_atualizar(Uint32 agora);
void estatvivo_desenhar(Uint32 agora);
// The most recent speed (kbps) for the "Tocando agora" line of the central;
// -1 without a number. `*estimada` = 1 when it is not measured.
int  estatvivo_kbps(int *estimada);

#ifdef ESTATVIVO_TESTE
// Captures: the state and the card's lines, without player or video.
typedef struct {
  char titulo[160], sub[160], addon[64], resolucao[32], codecHdr[64], taxa[24], audio[96], legenda[64];
  int plataforma;   // PtvPlataforma
} EvTelaTeste;
void estatvivo_teste(const EvEstado *e, const EvTelaTeste *t);
void estatvivo_teste_layout(float *painel, float *dicas);
int estatvivo_teste_tiles(int *ids);
typedef struct {
  GfxRect header, meta, tiles[6], keys[5], separator;
  int nTiles, nKeys;
  float hintTextH, bodyTextH;
  char dicas[256];   // the hint row text, as drawn
  // Every text box drawn this frame and the card (or panel) that owns it;
  // `cortes` counts single lines cut with an ellipsis.
  GfxRect textos[96], donos[96];
  int nTextos, cortes;
  float escala;      // gfx scale the panel was drawn at
} EvGeometriaTeste;
void estatvivo_teste_geometria(EvGeometriaTeste *g);
#endif

#endif
