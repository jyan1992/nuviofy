// CONTROL CENTRE (owner, 06/10: "control centre like the Apple TV when you hold CH+"). It IS BORN FROM THE CLOCK ISLAND (owner: "it has to come out of the clock island"): the pill stretches into the panel (ilha_corpo; in the player, the plrilha
// grows from the time pill) and goes back into it on closing. The panel has:
//  - what the app already knows and that is useful to see without searching: time, profile, internet,
//    image memory, version and platform, and the video that is playing
//    (resolution, HDR, Atmos, only what the pipeline said, never a guess);
//  - shortcut buttons for Ajustes options: OK moves to the next value right there,
//    saved as on the Ajustes screen (ajustes_rapido_*);
//  - "Editar atalhos": the catalog list (centrallista.h), OK adds or removes.
//    Stored per profile on this TV (central-p<N>.txt).
//
// THE KEY. Holding CH+ opens it; a short tap keeps the previous owner's behavior
// (Salvos, island, zap), only delivered when the key comes up (chsegura.h). With a channel on
// screen (zap, guide) CH+ does not go through here. With the centre open,
// Back or CH+ close it.
#ifndef NV_CENTRAL_H
#define NV_CENTRAL_H
#include "gfx.h"
#include <SDL2/SDL.h>

void central_abrir(void);
void central_fechar(void);
int  central_aberta(void);
// Aberta: come o teclado todo.
void central_evento(const SDL_Event *e);
// Per frame, before the drawing: asks for the island stretched (outside the player).
void central_atualizar(float dt, Uint32 agora);
// With the player open: the request to the plrilha, just before plrilha_desenhar.
void central_desenhar(Uint32 agora);

// THE KEY (main.c). `ehCh` = this event is the raw CH+ (before the remap
// to Salvos). Returns 1 when the event was swallowed: the short tap comes back
// later, through central_tecla_quadro, which calls `entregar` with the original KEYDOWN and
// KEYUP. `pode` = 0 when the centre cannot open now (login,
// zap): CH+ goes straight through, with no delay.
int  central_tecla(const SDL_Event *e, int pode);
void central_tecla_quadro(Uint32 agora, void (*entregar)(SDL_Event *e));
// 1 while a CH+ gesture is in progress (key down or waiting).
int  central_tecla_ocupada(void);

// HOLD FEEDBACK (owner: "tem que ter animacao de quando segura o botao para
// abrir o control center"). 0..1 exactly along CHS_SEGURAR_MS; a valid early
// release (or a silence-ended short press) retracts through anim_suave over
// CHS_EMENDA_MS. The clock pill calls the renderer, and the existing island
// growth opens from it at 1. No timer, threshold, or short-press path of its
// own.
float central_segurar_progresso(Uint32 agora);
void central_segurar_desenhar(GfxRect r, float raio, float a, Uint32 agora);

// The preview of the news card: the panel open with the factory shortcuts,
// at (x, y), width CENTRAL_PREVIA_W. `foco` = button in focus (-1 none);
// `inverte` = button whose switch appears flipped (the OK of the animation), -1
// none. The time, on the right of the top strip, is the caller's.
#define CENTRAL_PREVIA_W 492.0f
float central_previa_altura(void);
void  central_previa_desenhar(float x, float y, float a, int foco, int inverte);

// Largura util do nome num botao (tests/central_rotulos.sh).
float central_rotulo_w(void);

#ifdef CENTRAL_TESTE
// Capturas: foco num botao (-1 = "Editar atalhos") e modo edicao.
void central_teste_foco(int foco, int editar);
// A fake "Tocando agora" (NULL removes it) and the shortcut list from the file text.
void central_teste_tocando(const char *tit, const char *meta);
void central_teste_lista(const char *texto);
void central_teste_cor(int foco);           // o seletor da cor de destaque aberto
void central_teste_estatisticas(int sim);   // the statistics button, without player
#endif

#endif
