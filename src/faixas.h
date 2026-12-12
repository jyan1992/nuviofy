// AUDIO AND SUBTITLE sheet, opened by the player's icons.
//
// Two columns in one panel, as on the device: audio on the left, subtitles on the
// right. Splitting into two screens would force leaving and coming back to check the
// chosen pair, which is exactly what one wants to compare.
//
// The subtitle list joins the ones EMBEDDED in the file (the pipeline sees them) with
// the ones from OpenSubtitles (downloaded by the addon). They are different at the source and
// the same thing for whoever watches, so they appear together, marked.
#ifndef NV_FAIXAS_H
#define NV_FAIXAS_H
#include <SDL2/SDL.h>
#include "addons.h"

// Clears what belongs to the SESSION and not to the device: today, which external subtitle
// is in effect. Called by the player when a new playback starts.
void faixas_reiniciar(void);
#ifdef NV_ANDROID
void faixas_reiniciar_preparada(void);
#endif

void faixas_abrir(void);
// Opens with the focus ALREADY on the requested column: 0 = audio, 1 = subtitle. The player has an
// icon for each, and always opening on audio made both look like the same button.
void faixas_abrir_em(int col);
int  faixas_aberta(void);
// The subtitle sheet is shown as a STYLE BAR at the top (focus on the Estilo
// column): the player draws the subtitle where it will play, with a preview line
// when there is no speech at that moment.
int  faixas_estilo_topo(void);
// Abertura animada da folha (0..1): o player apaga o OSD por baixo dela.
float faixas_anim(void);
void faixas_evento(const SDL_Event *e);
void faixas_atualizar(float dt, Uint32 agora);
// OK on the "Nenhuma legenda em ..." pill: opens the subtitle list. 1 = handled the key.
int  faixas_pilula_tecla(const SDL_Event *e);
void faixas_desenhar(Uint32 agora);
// POINTER (#99): the "Faixas | Estilo" tabs of the subtitle sheet (the same as
// LEFT/RIGHT between the list and the style bar). 0 = list, 1 = style.
void faixas_aba_estilo(int estilo);
// Tests: the focus of the sheet. Returns the focused line of the current column (-1 = sheet
// closed); `col` 0 = audio, 1 = subtitle list, 2 = style bar;
// `vol`/`vel` = focus on the volume/speed lines of the audio sheet.
int  faixas_teste_foco(int *col, int *vol, int *vel);
// Tests: the item on the Estilo tab whose control (slider, palette, fonts) is open; -1 = the grid.
int  faixas_estilo_controle(void);

// F04: what the subtitle selector (legendasui.c) needs from the primary.
// Combined index of the active primary (embedded first, then addons; -1 none).
int  faixas_legenda_ativa(void);
// Primary collector rendering waits until native fallback hands over ownership.
int  faixas_legenda_overlay(void);
// Opaque identity of the active external primary ("" = none).
const char *faixas_legenda_externa_id(void);
// Choose the primary: embedded track `i` (-1 = off) / an addon entry COPY.
void faixas_escolher_embutida(int i);
void faixas_escolher_externa(const Legenda *copia);
// The ASS/collector state label of embedded track `i` (NULL = nothing to say).
const char *faixas_legenda_marca(int i);

#endif
