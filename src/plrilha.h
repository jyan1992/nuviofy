// THE CLOCK ISLAND INSIDE THE PLAYER (Glass UI, mockup approved on 03/10).
//
// Outside the player the island is ilha.c. Inside it was forbidden (the player
// had its own clock in the corner and an accent toast in the middle of the screen);
// the owner approved the opposite: the hour becomes the PILL of the island (hour · "ends at"),
// in the corner chosen in Settings > Clock position, and everything small
// in the player IS BORN FROM IT, with the island's spring (ILHA_MOLA of ilha.c, the same as
// Spotlight): the notices (aspect ratio, reconnection, "Source 2 of 3") open the pill
// to 64 with icon + phrase; the Audio and Subtitles lists, the subtitle style, the loading and
// the source error make the pill GROW into the body, with the pill's line as the header.
// Reduced animations: it is born ready.
//
// HOW IT IS USED. Each frame, whoever wants the island makes a request (plrilha_pedir);
// the request is valid only for that frame. Without a request, the island shows the hour
// while the OSD is standing (plrilha_relogio) and goes away with it. The BODY
// is drawn by whoever asked, through the function `corpo`, inside the rectangle that the
// island gives; and the island keeps calling the last body while it shrinks, with the
// alpha falling, so that it leaves together with the shape.
//
// app.c draws the island after all the player's layers (plrilha_desenhar).
#ifndef NV_PLRILHA_H
#define NV_PLRILHA_H
#include "gfx.h"
#include <SDL2/SDL.h>

typedef void (*PlrIlhaCorpo)(GfxRect corpo, float a, void *u);

typedef struct {
  const char *icone;        // art/icones (pl_*, aj_*); NULL = nenhum
  int corIcone;             // 0 = branco, 1 = ambar (aviso), 2 = acento
  const char *texto;        // phrase before the hour (already translated); NULL = the hour only
  int semFim;               // 1 = sem "termina as"
  int pontos, ponto;        // > 0: N pontos (o ciclo da proporcao), `ponto` aceso
  const char *direita;      // right end of the body header (already translated)
  float w, h;               // the BODY (below the 64 header); 0 = the pill only
  PlrIlhaCorpo corpo;
  void *u;
  int aberta;               // 1 = pilula aberta de 64 (aviso), 0 = 56
  int modal;                // 1 = miolo do modal (.86)
  int video;                // 1 = video vivo atras (botao/isla translucidos, nunca opacos)
  int ancoraTopo;           // 1 = (centre) the body follows the TOP of the shape while it grows or shrinks, instead of staying centred on the final size
  int centro;               // 1 = card ALONE in the middle of the screen (no clock nor meter); the body only
  int baixa;                // 1 = prioridade baixa: cede a qualquer outro pedido do quadro (a guia parental)
  int respira;              // 1 = the dot that breathes before the phrase (activity: the channel tuning in)
  int voltaRelogio;         // 1 = at the end, the body becomes the HOUR pill, holds for a moment and only then leaves (parental guide). Clock off: it shrinks and disappears in place
  // POINTER (#99): the pill WITHOUT a body is clickable. It becomes the `focar` of a target the size
  // of the settled pill; the click delivers OK to whoever handles its key (the subtitle failure one:
  // faixas_pilula_tecla). NULL = informative only.
  void (*ponteiroOk)(int a, int b);
  float insetEsq;           // left inset of the body header (the title); 0 = 28
  int semSombra;            // 1 = material sem a sombra caida (Fontes)
  int tituloLeve;           // 1 = delicate title (PLR_TIT_*): Medium one step down, polished grey
  // Casa (2026-12-18): alpha of a near-opaque veil in the solid material's colour laid over the glass core
  // (0 = plain glass). The sources sheet over a playing or waiting video was see-through on the Mi Box.
  float opaco;
} PlrIlhaPedido;

// Delicate title (#205, "Central de controle"): #A8ADB5 on the dark glass (~8:1).
#define PLR_TIT_ESTILO TXT_G20M
#define PLR_TIT_R 168
#define PLR_TIT_G 173
#define PLR_TIT_B 181

void plrilha_pedir(const PlrIlhaPedido *p);
// The hour pill following the OSD: `a` is the opacity of the controls.
// `falta` in seconds to the end of the title (< 0 = no "ends at": channel).
void plrilha_relogio(float a, double falta);
// #202: the playback speed in hundredths (velocidade.h). Outside
// 100 the pill shows "1,5x" after the "ends at". Valid until the next call.
void plrilha_velocidade(int cent);
// The open title: with a panel standing, it goes to the left of the clock line
// (owner, 11/10). NULL/"" = nothing. Valid until the next call.
void plrilha_titulo(const char *t);
// 1 = anchored on the right (Clock position), so the OSD puts the format marks in the other corner.
int  plrilha_direita(void);
// Hides the island in this frame (the Sources sheet above everything).
void plrilha_esconder(void);
void plrilha_desenhar(Uint32 agora);
// The rectangle drawn in the last frame; 0 = off the screen.
int  plrilha_rect(GfxRect *r);
// The request of this frame has a body and it is already settled (for whoever needs to know whether the body is standing,
// like the focus of the error).
float plrilha_corpo_alfa(void);

#ifdef NV_SHOT_HOOKS
// Capturas: hora fixa (0 = a do relogio).
void plrilha_shot_hora(time_t t);
int plrilha_shot_centro(GfxRect *r);
// The line of the last frame: x of the text, x of the end of the line, and whether it had "ends at".
void plrilha_shot_linha(float *txtX, float *fimX, int *temFim);
#endif

#endif
