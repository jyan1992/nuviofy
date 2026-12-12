// AGENDA SCREEN: the TIMELINE of the series the owner follows.
//
// Layout C1 (the same as Settings A3): on the left the focused episode, large; on the right an island with the list grouped over the
// timeline thread. The D-pad only goes up and down; OK opens the line's MODAL (actions, reminder, history, news).
// See agendaui.c.
//
// The data comes whole from agenda.c: this screen knows nothing of the network, of TMDB or of files. It asks for agenda_montar() on
// opening and draws what comes back.
#ifndef NV_AGENDAUI_H
#define NV_AGENDAUI_H
#include <SDL2/SDL.h>
#include "gfx.h"
#include "text.h"
#include "agenda.h"

int  agendaui_iniciar(void);
void agendaui_evento(const SDL_Event *e);
void agendaui_atualizar(float dt, Uint32 agora);
void agendaui_desenhar(Uint32 agora);
int  agendaui_quer_sair(void);   // 1 when Back should close the screen
// IMDb of the title that the context menu (hold OK) asked to open, or NULL. Consumed once: the same contract as avisos_pediu_abrir.
const char *agendaui_pediu_abrir(void);
int  agendaui_menu_aberto(void);
// "Assistir T<n>E<n>" (Watch S<n>E<n>) of the modal: the series' IMDb and the episode to play, or NULL. Consumed once. Whoever opens the
// title and asks for playback is the router (app.c), by the same path as the Continue Watching card.
const char *agendaui_pediu_tocar(int *temporada, int *episodio);
// TEST (#99): the focus of now, to check the pointer from outside. NULL = does not want it. `modal` 0 list/month, 1 modal, 2 headlines,
// 3 news item; `modalFoco` is the action (1) or the headline (2); `celula` -1 with the day's panel in focus; `evento` -1 outside it.
void agendaui_teste_foco(int *linha, int *cabecalho, int *modal, int *modalFoco,
                         int *celula, int *evento);

// THE ALARM CLOCK, drawn on any screen that speaks of a reminder (the agenda's station, the hero's button, the opening card). It lives
// here because all three need the SAME drawing: three copies diverge, and the divergence shows up as "the bell on screen X is another one".
//
// Owner request: "the reminder one also has to be an alarm-clock watch and it has to be animated, so it is not the same as the other
// buttons". The icon is a PNG in deploy/app/art/icones (art/icones/lembrete.svg versioned alongside, same stroke as its neighbours:
// there is no SVG renderer in this app); what animates is its POSITION and the sound waves beside it, drawn with the gfx primitives.
//
// THE DRAWING WAS REDONE after "it is too heavy, I want minimalist and elegant": the solid circle bells became the two slanted strokes
// at the top, and the glyph went back to the row's scale. The why, with the measurements that led to it, is in lembrete.svg and in
// detail.c: here it only matters that it is the SAME file on the three screens, so nobody has to check three times.
//
// `ligado` = the reminder is set. The COLOUR comes through cr/cg/cb, and no longer through a single luminance: since the ON state is
// GREEN (owner request, "when it is active it should be a nice little green"), one channel cannot express it. Use agendaui_cor_lembrete
// so the green does not spread through the code.
// `desde` is the SDL_GetTicks at which the owner switched it on: 0 when not known; it serves the strong shake at the instant of the change,
// which is the only moment he is looking at it.
//
// With "reduce animations" on it neither shakes nor pulses, and the state stays readable: the waves stay still and opaque. See
// ajustes_animacoes_reduzidas.
void agendaui_despertador(GfxRect r, int ligado, float cr, float cg, float cb,
                          float a, Uint32 agora, Uint32 desde);

// THE ALARM CLOCK'S COLOUR, in one place.
//
// The green is the EMERALD #66bb6a that is already in the accent palette (ajustes.c:204), not a new green: the same argument that the
// Social badge already records in salvospainel.c. On a LIGHT SURFACE (the focused button, the focused station) it does not work:
// #66bb6a against #f5f5f5 is 2.2:1, below the 3:1 that AA asks even for a large symbol. There the SAME green, darkened, goes in: it gives
// 8:1 and is still green; darkening does not change the hue, and the hue is what the owner asked for.
//
// COLOUR IS NEVER THE ONLY SIGNAL: the alarm clock when on also gets the sound waves and the shake, and when off it has neither. Someone
// who cannot tell green from grey still reads the state from the SHAPE. On a TV three metres away this is not theory: it is the difference
// between seeing the state and guessing it.
void agendaui_cor_lembrete(int ligado, int sobreClaro,
                           float *r, float *g, float *b);

// THE EPISODE SYNOPSIS, UP TO `maxLinhas` lines, ending in an ellipsis when it does not fit. It lives here because the two screens that
// show an episode synopsis are this one and the reminder card, and they must cut it the same way. Returns how many lines were drawn
// (0 when there is no text).
//
// Why not txt_bloco: it cuts DRY at the number of lines, with no ellipsis (text.c is maintained by another agent, and this job does not
// change the primitive). In five lines, the use on the title screen, nobody notices. In TWO the sentence ends mid-way ("...precisa decidir
// se o") and reads as a drawing defect, not as a summary. Here the full lines are filled word by word with the same measure as txt_linha,
// and what is left goes to txt_linha_corta, which already knows how to close with "…".
//
// `maxLinhas` IS A PARAMETER since the Agenda started drawing the synopsis in a narrow column to the right of the line: three lines of 30 px
// fit there within the height of the line itself, while the reminder card stays at two. Fixing two here would force the Agenda to cut the
// sentence at the wrong comma.
int agendaui_sinopse(TxtEstilo estilo, const char *s, float x, float y,
                     float larg, float leading, int maxLinhas,
                     int r, int g, int b, float alpha);

// HOW MANY LINES the call above will draw, without drawing anything. It exists because the Agenda's right block is CENTRED on the line's
// height, and centring requires knowing the height beforehand. Pass the SAME colour that will be drawn: the width does not depend on it,
// but the txt_linha cache is indexed by colour, and measuring in another colour rasterizes a second copy of each line.
int agendaui_sinopse_linhas(TxtEstilo estilo, const char *s, float larg,
                            int maxLinhas, int r, int g, int b);

// The C1 list of this screen, drawn by the Social panel (Agenda tab) with the same pieces: line (with the dot on the thread), group
// header and the thread. Unit = pixel of 1920x1080. The panel's line draws its own focus highlight (`f` 0..1).
float agendaui_painel_linha_h(void);
float agendaui_painel_grupo_h(void);
int   agendaui_painel_grupo_de(const AgItem *it);
void  agendaui_painel_grupo(float lsX, float lsW, int g, float y);
void  agendaui_painel_linha(float lsX, float lsW, const AgItem *it, float y, float f);
void  agendaui_painel_fio(float lsX, float clipY, float clipH, float y0, float y1);
#endif
