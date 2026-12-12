#ifndef NV_EPISODIOS_H
#define NV_EPISODIOS_H
#include <SDL2/SDL.h>
#include "vistoep.h"
#include "gfx.h"
void episodios_abrir(int titulo, int temporada, int episodio);
int episodios_aberto(void);
float episodios_anim(void);   // 0..1, a entrada da folha
void episodios_evento(const SDL_Event *e);
void episodios_atualizar(float dt);
void episodios_desenhar(void);
int episodios_escolheu(int *temporada, int *episodio);

// FOR TESTS: the focused line and the scroll already applied. Issue #102 (the sheet
// opening on the first episode of the season and jumping back to it on its own)
// could not be proven by assertion without these two: the only observable was the
// screenshot, which does not fail by itself.
int   episodios_foco_linha(void);
float episodios_rolagem(void);

// THE WATCHED MENU, ALONE, over the screen of whoever calls it.
//
// It was born inside the episodes sheet and could only be used there, and the sheet
// only opens FROM INSIDE THE PLAYER (episodios_abrir is called from player.c and
// nowhere else). So "mark this / up to here / the whole season" existed and was out
// of reach for whoever was on the detail page, which is where anyone would look.
// This opens the same thing from outside.
//
// `temporada` is the season NUMBER, not the index of a tab.
void episodios_menu_visto(int idxCat, int temporada, int episodio, const char *nome);
int  episodios_menu_aberto(void);
void episodios_menu_evento(const SDL_Event *e);
void episodios_menu_desenhar(void);
// 1 once, when the person chose "Sources for this episode" in the menu. Whoever
// called decides what to open: the menu does not know the sources sheet.
int  episodios_menu_pediu_fontes(void);
// T/E of the episode the menu had as its target when the sheet was requested
// (0/0 in the season menu). The choice in the sheet applies to it, not to the focus
// the detail page has already lost (#513).
int  episodios_menu_fontes(int *temporada, int *episodio);
// THE SEASON MENU (issue #108), alone over the screen of whoever calls it: the
// detail page opens it with a long press on the tab. Two lines: "Mark season as
// watched" and "Unmark season". `temporada` is the NUMBER. Events and drawing go
// through the same episodios_menu_evento/desenhar.
void episodios_menu_temporada(int idxCat, int temporada);
// THE MENU HAS A SPRING (opens, closes, focus of the lines): whoever hosts it on
// its own screen calls it once per frame. Inside the player's sheet, whoever
// carries it is episodios_atualizar.
void episodios_menu_atualizar(float dt);
// 1 while there is something to draw: open, or closing (the spring has not settled
// yet). episodios_menu_aberto drops at the moment of Back and gives the keys back to
// the page; this one holds the drawing until the end of the return path.
int  episodios_menu_visivel(void);
// WHERE THE MENU CAME FROM, on the virtual screen (escala.h), every frame and before
// episodios_menu_desenhar. For the EPISODE menu it is the card: the island sits beside
// it, as the poster's island does on the home, and whoever called it redraws the card
// over the veil. For the SEASON menu it is the tab: it opens downward in a panel with
// the actions (episodios_menu_painel() = 1), and whoever called it redraws the tab
// over it, as a header. Without an anchor the menu goes to the middle of the screen.
void episodios_menu_ancora(GfxRect r);
int  episodios_menu_painel(void);
// For testing: the box (virtual screen) of the menu or of the panel OPEN at the last
// drawn frame, the opening spring 0..1 and the focused line.
int   episodios_menu_caixa(GfxRect *r);
float episodios_menu_anim(void);
int   episodios_menu_foco(void);
int episodios_menu_trocou(int *temporada,int *episodio);
float episodios_menu_transicao(int *direcao);
// 1 with the menu open in season mode (for testing).
int  episodios_menu_modo_temporada(void);
// The batch that "whole season" applies: catalog + map, without what has not aired.
// `saida` null counts. Public for the test.
int  episodios_lote(int idxCat, int temporada, VistoPar *saida, int max);
void episodios_fechar(void);
// The title of the sheet, already checked by id. For testing (#190).
int  episodios_titulo(void);
// The watched menu is open, whether it came from the sheet or from the detail page.
// For testing; the detail page uses episodios_menu_aberto, which only sees its own.
int  episodios_menu_aberto_qualquer(void);

#ifdef NV_SHOT_HOOKS
void episodios_shot_menu(void);
void episodios_shot_foco(int linha);
#endif

#endif
