#ifndef NV_CONTINUAR_H
#define NV_CONTINUAR_H
#include "catalogo.h"
#include "gfx.h"

// Conteudo sobre a capa; a home continua responsavel por imagem e foco.
// `raio`: o MESMO raio da arte do cartao (fracao da altura, raioDe em home.c).
void continuar_desenhar(const CatItem *item, GfxRect card, float raio);
// Casa (2026-12-14): what the card announces: `item`, or `copia` filled with the next episode when the
// item's own is over. And whether that episode is a novelty: 1 = new episode, 2 = new season.
const CatItem *continuar_efetivo(const CatItem *item, CatItem *copia);
int continuar_novidade(const CatItem *item);
// Casa (2026-12-18): 1 while the next episode of a finished card is still unknown (episode list loading): keep the
// label empty instead of announcing the finished one and then swapping it.
int continuar_pendente(const CatItem *item);
// O veu da base que continuar_desenhar pede (gfx_veu_base): a home o poe
// dentro da arte (gfx_veu_card_por) antes de desenha-la.
#define NV_CW_VEU_F 0.66f
#define NV_CW_VEU_A 0.88f
#endif
