// 1.8.0 WHAT'S NEW CARD (Glass UI): the whole app in the material of the clock island.
// Mockup approved by the owner (variant A, modal island in the center): a live preview
// on the left with three scenes assembled from the Glass UI pieces (the Sources sheet,
// the island's friend request on the clock, the Settings search with the memory chart),
// the grouped list on the right and three pills: Not now, Open the guide (the main
// one), Glass or solid.
//
// IT IS THE ONLY FIRST-TIME CARD from 1.8.0 onward (novidadesfila.h): whoever installs
// from scratch sees the "Welcome to Nuvio" variant, whoever updates sees
// "What's new in 1.8.0".
#ifndef NV_NOVIDADES180_H
#define NV_NOVIDADES180_H
#include <SDL2/SDL.h>

// The version number lives ONLY here.
#define N180_VERSAO "1.8.0"

void novidades180_dir(const char *dirArte);   // package artwork folder
// Once, with the home on its feet and before the old queue: prepares the queue
// (novidadesfila_preparar) and opens the card if 1.8.0 has not been seen yet.
void novidades180_primeira_vez(void);
int  novidades180_aberto(void);
// Opens on the requested variant: 0 = "What's new in 1.8.0", 1 = "Welcome".
void novidades180_abrir(int boasVindas);
// Back from the Guide ("Back to what's new"): the same variant, focus on the guide.
void novidades180_reabrir(void);
void novidades180_evento(const SDL_Event *e);
void novidades180_atualizar(float dt, Uint32 agora);
void novidades180_desenhar(Uint32 agora);

#define N180_PEDIU_NADA  0
#define N180_PEDIU_GUIA  1   // Ajustes › Sobre e ajuda › Guia de uso (vindo daqui)
#define N180_PEDIU_VIDRO 2   // Settings › Appearance › Glass interface
int novidades180_pedido(void);

// Para a captura e os testes.
int  novidades180_boas_vindas(void);   // a variante aberta
int  novidades180_cenas(void);
int  novidades180_cena(void);
void novidades180_ir(int cena, float t);
int  novidades180_foco(void);           // 0 Not now, 1 Open the guide, 2 Glass or solid
int  novidades180_foco_na_previa(void);
int  novidades180_itens(void);
int  novidades180_item_largura(int i, int *limite, const char **nome);

// The preview scenes, for whoever wants to show one of them (the "See example" of the
// User guide): draws scene `c` in the virtual space of N180_CENA_W x N180_CENA_H units
// starting at (0, 0); the caller puts a thumbnail (gfx_mini_*) around it. `t` in seconds.
#define N180_CENA_W 972.0f
#define N180_CENA_H 1278.0f
enum { N180_CENA_FONTES = 0, N180_CENA_ILHA, N180_CENA_AJUSTES, N180_NCENAS };
void novidades180_cena_desenhar(int c, float t);

#endif
