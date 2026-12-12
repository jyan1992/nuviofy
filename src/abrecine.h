// CINEMA OPENING (#205, owner request 11/10): the title stays on the Play
// screen until the first frame, with episode, stage and provider in short lines.
// The art pulls back (blurs and darkens), the logo stays in the middle, and the video comes in
// by crossfade. The Detailed screen (the island card) still exists: it is the setting
// "Tela de abertura do video" and, in Cinema, Up/Down shows it.
// Only the rule lives here (no GL): the drawing is in player.c.
#ifndef NV_ABRECINE_H
#define NV_ABRECINE_H
#include <SDL2/SDL.h>

// After this, ONE short, calm line appears under the logo.
#define ABRECINE_DEMORA_MS 8000u
// Ceiling of the wait for the real frame after the player reports the source as open:
// an audio-only source, or a host that does not move the position, do not stay on the art.
#define ABRECINE_SEGURA_MS 4000u

typedef struct {
  int viva;        // o quadro anterior estava abrindo
  int detalhada;   // this opening shows the detailed card
  Uint32 desde;    // inicio desta abertura
  Uint32 fim;      // quando o player deu a fonte por aberta
  float veu;       // 1 = the cinema screen covers; drops to 0 (crossfade) only with a real image
  float foco;      // 0 = a arte nitida do detalhe, 1 = recuada (desfocada e escura)
  int calado;      // 1 = sem OSD desde a abertura ate a primeira tecla (inclusive DV pausado)
} AbreCine;

// Per frame. opening = the player waits for the source/the first frame; image = the
// first real frame already shows (in the .tpk, the hole only opens with the position
// moving); detailedDefault = the setting. A new opening starts again from zero.
void abrecine_passo(AbreCine *a, int abrindo, int imagem, int detalhadaPadrao,
                    Uint32 agora, float dt, int reduzidas);
// 1 = draw the cinema screen in this frame (and hide the island card).
int abrecine_cinema(const AbreCine *a);
int abrecine_demorando(const AbreCine *a, Uint32 agora);
// The player's OSD stays off from the opening (the film comes in smoothly, without controls)
// until the PERSON presses a key with the source already open; a key during the opening
// does not count. 1 = keep the controls hidden in this frame.
int abrecine_osd_calado(const AbreCine *a);
void abrecine_acordou(AbreCine *a, int carregando);
// Key during the opening: Up/Down in cinema turns it into detailed.
// 1 = consumed the key.
int abrecine_tecla(AbreCine *a, SDL_Keycode k);
// The stage shown under the track: the URL still comes from the addon, or it has arrived and the
// video fills the buffer. The drawing uses VideoStats.bufferPct when provided.
typedef enum { ABRECINE_RESOLVENDO, ABRECINE_CARREGANDO } AbreCineEtapa;
AbreCineEtapa abrecine_etapa(int esperandoFonte);
#endif
