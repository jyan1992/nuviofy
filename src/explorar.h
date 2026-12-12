// Explorar 2.0: climas na entrada e, por titulo, a vizinhanca (pessoa, tema,
// recomendados, amigos) com uma trilha de onde a pessoa veio. Os dados vem de
// mapa.c (catalogo local na hora, TMDB num fio, com cache); este modulo so
// desenha e navega.
#ifndef NV_EXPLORAR_H
#define NV_EXPLORAR_H

#include <SDL2/SDL.h>
#include "mapa.h"

void explorar_iniciar(void);
// Comeca a toca no titulo `o` (o circular "Explorar" da pagina do titulo).
// Chamar DEPOIS de explorar_iniciar: Voltar no primeiro degrau pede a pagina
// do titulo de volta (explorar_pediu_abrir).
void explorar_abrir_titulo(const MapaObra *o);
void explorar_encerrar(void);
void explorar_evento(const SDL_Event *e);
void explorar_atualizar(float dt, Uint32 agora);
void explorar_desenhar(Uint32 agora);

// Flags de navegacao no mesmo contrato das outras telas: a leitura consome o
// pedido, evitando reabrir o detalhe ou a barra lateral em todos os quadros.
int explorar_quer_sair(void);
int explorar_pediu_abrir(int *indice);
int explorar_pediu_trailer(void);   // Casa (2026-12-11): read right after explorar_pediu_abrir
// Casa (2026-12-12): every frame, on any screen: finishes the answers of Discover that were waiting for an id.
void explorar_passo(void);
// Casa (2026-12-12): the trailer of Discover, every frame on any screen. `porque` = what is in front of it.
void explorar_trailer_passo(const char *porque, float dt, Uint32 agora);
int  explorar_quer_trailer(void);   // 1 = asked with the button and not open yet

#endif
