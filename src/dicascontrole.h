#ifndef NV_DICASCONTROLE_H
#define NV_DICASCONTROLE_H
#include <SDL2/SDL.h>

// Content version: bump the marker only when a new set of tips ships.
#define DICASCONTROLE_ARQUIVO "dicas-controle-205.txt"

// Controller art and gestures of each platform: Google TV (Android), Magic
// Remote (webOS), Smart Remote SolarCell (Samsung .tpk/.wgt) and touch.
enum { DICAS_TV_GTV, DICAS_TV_LG, DICAS_TV_SAM, DICAS_TOQUE };

void dicascontrole_depois_novidades(void);
void dicascontrole_home_livre(int livre, float dt);
void dicascontrole_abrir(void);
int dicascontrole_aberto(void);
int dicascontrole_visivel(void);
int dicascontrole_ocupado(void);
int dicascontrole_pagina(void);
int dicascontrole_modo(void);
const char *dicascontrole_tecla(int pagina);
void dicascontrole_evento(const SDL_Event *e);
void dicascontrole_atualizar(float dt, Uint32 agora);
// Draws on top of the app (app_desenhar calls it last): the hint opens the
// component FOR REAL through the normal path and only adds the controller, the
// caption and the little dots.
void dicascontrole_desenhar(Uint32 agora);
// Screenshot harness: -1 restores the actual platform/device mode.
void dicascontrole_teste_modo(int modo);
// 1 = opens no component at all (logic tests without GL).
void dicascontrole_teste_seco(int seco);
void dicascontrole_teste_gravar(int ligar);
int dicascontrole_teste_teclas(const char **rot, int *on, int max);
#endif
