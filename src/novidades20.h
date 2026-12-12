// THE 2.0 WHAT'S NEW GUIDE (approved mockup 05-whatsnew-20.html).
//
// Full screen, in place of the 1.8.0 card as the ONLY "first time" from now on: hero
// (Start the guide / Only what changes for me / See later), ten chapters with a live
// scene on the left (OK changes the scene state), the chapter strip by theme, the
// "What changes for you" summary in three columns, the final screen pointing to
// Settings › About and help › User guide, and the "Leave the guide?" dialog.
//
// WHEN IT OPENS (owner's decision, 05/10): ONCE, on the first opening of 2.0, for
// EVERYONE, whether updating or installing from scratch (the latter also gets the
// "Open the User guide" button on the final screen). The N20_ARQ mark is written when
// the guide opens: "See later" and "Leave" do not bring it back on their own. After
// that, only through Settings › About and help › What's new 2.0 (AJ_NOVIDADES20).
//
// THE DEVICE IS NOT CHOSEN: it comes from the build (ptv_plataforma, NV_TPK40). What
// does not exist here appears greyed out with "Not on this device".
#ifndef NV_NOVIDADES20_H
#define NV_NOVIDADES20_H
#include <SDL2/SDL.h>

#define N20_VERSAO "2.0"
#define N20_ARQ "novidades-20-guia.txt"

void novidades20_dir(const char *dirArte);
// Once, with the home on its feet: prepares the old queue (novidadesfila_preparar),
// writes the 1.8.0 mark (its card no longer appears) and opens the guide if 2.0 has
// not been seen yet.
void novidades20_primeira_vez(void);
int  novidades20_aberto(void);
// `novo` = 1: instalacao nova (a tela final oferece o Guia de uso primeiro).
void novidades20_abrir(int novo);
void novidades20_evento(const SDL_Event *e);
void novidades20_atualizar(float dt, Uint32 agora);
// Draws the guide (full screen) or the end of the exit fade over the app.
void novidades20_desenhar(Uint32 agora);
int  novidades20_visivel(void);

#define N20_PEDIU_NADA 0
#define N20_PEDIU_GUIA 1   // Ajustes › Sobre e ajuda › Guia de uso
int novidades20_pedido(void);

// ---- Para a captura e os testes.
enum { N20_DEV_ANDROID = 0, N20_DEV_LG, N20_DEV_TPK, N20_DEV_WGT, N20_NDEV };
enum { N20_HERO = -1, N20_RESUMO = -2, N20_FIM = -3 };
#define N20_NCAP 11
void novidades20_aparelho(int dev);   // forces the device (-1 = the one from the build)
int  novidades20_dev(void);
int  novidades20_telas(void);         // telas na lista atual (hero..fim)
int  novidades20_tela(void);          // index of the current screen
int  novidades20_tela_tipo(int i);    // capitulo 0..9 ou N20_HERO/RESUMO/FIM
int  novidades20_estado(int cap);     // state of the chapter's scene
int  novidades20_estados(int cap);
int  novidades20_essencial(void);
int  novidades20_saindo(void);        // "Sair do guia?" aberto
int  novidades20_foco(void);          // botao em foco (hero, fim ou dialogo)
// 1 = the line `l` (0..2) or the "Também" `e` (3..) of the chapter exists here.
int  novidades20_disponivel(int cap, int item);
const char *novidades20_cap_nome(int cap);
void novidades20_ir(int tela);        // pula sem transicao (capturas)
#endif
