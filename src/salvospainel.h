// "SAVED" PANEL: the layer that slides in from the right on the BLUE key.
//
// It REPLACES the "Sua atividade" panel that perfil.c drew in the same place (perfil_abrir_lateral /
// perfil_lateral, removed). The change was asked for this way: the controller's fastest shortcut now
// answers "what did I save to watch?" instead of "how many minutes did I watch this month?". The first
// is a question that leads to an action, the second is a report, and a report has its own screen
// (MENU_PERFIL, now opening TELA_PERFIL directly).
//
// It is not a screen: it is a layer over the content, and while it is visible it takes the D-pad. Same
// discipline as menu.h: no teardown (it uses the caches of text.c/tex_cache.c) and no quer_sair (closing
// the panel never closes the app).
#ifndef NV_SALVOSPAINEL_H
#define NV_SALVOSPAINEL_H
#include <SDL2/SDL.h>
#include <stddef.h>

void spainel_abrir(void);
void spainel_fechar(void);
// BORN FROM THE ISLAND (ilha.h, with the clock on screen): the panel opens by growing out of the rectangle
// (x, y, w, h), the pill or its modal, until its shape, instead of sliding in from the edge.
// `spainel_recolher_para` is called per frame with the pill's current rectangle (ok = 0 when it is not on
// screen): that is where it shrinks to when closing. Without the island, the panel is the usual one.
void spainel_abrir_de(float x, float y, float w, float h);
void spainel_recolher_para(int ok, float x, float y, float w, float h);
// 1 while the visible panel was born from the island (the pill is covered by it).
int  spainel_da_ilha(void);
// 1 while the layer owns the D-pad. It falls to 0 at the moment of choice, with the exit animation still
// running: that is the signal for the content to answer the keys again, otherwise the D-pad stays dead
// during the retraction (the same rule as menu_aberto).
int  spainel_aberto(void);
// 1 while there is still pixel to draw, including the exit.
int  spainel_visivel(void);

void spainel_evento(const SDL_Event *e);
void spainel_atualizar(float dt, Uint32 agora);
void spainel_desenhar(Uint32 agora);

// What stays BEHIND the panel. Call it in place of drawing the background directly: with the whole panel
// on screen and `podeParar`, `fundo` is painted once into an FBO with the veil on top, and the following
// frames only copy; a `rev` different from the last one redoes the copy. Otherwise, `fundo` is drawn
// directly. See the note in salvospainel.c.
void spainel_fundo(int podeParar, unsigned rev, void (*fundo)(void *), void *ctx);
// Quantas vezes a lista foi montada desde o arranque (tests/salvospainel.sh).
int  spainel_n_reconstrucoes(void);
// For the capture tests: the type of the focused line on the Friends tab ("pedido", "encontrar", "adicionar",
// "previa", "alcance", "trakt", "simkl", "letterboxd", "aparecer", "amigo", "rec", "sug", "" outside the list).
const char *spainel_foco_social(void);
// How many times the still background was painted into the FBO.
int  spainel_n_fundos(void);
// How many lines of the Saved tab are in "Continuar" (with progress). Tests.
int  spainel_n_continuar(void);

// IMDb of the title the owner chose, or NULL. Consumed once. Whoever resolves the id in the catalog and opens
// the detail is the router (app.c): the panel knows neither detail.c nor discovery, exactly as perfil.c did not.
const char *spainel_pediu_abrir(void);
// OK on a friend's line (Friends tab): the person's id, once, for app.c to open the profile (amigoperfil.h).
// The panel has already closed.
int spainel_pediu_perfil(char *id, size_t tam);
// 1 once when the person asked for the full Agenda screen through the Agenda tab.
int spainel_pediu_agenda(void);
// For tests: opens directly on a tab (0 Saved, 1 Activity, 2 Friends, 3 Notices), with focus on the first
// line of the list.
void spainel_ir_aba(int aba);
// Tests: the open tab and the focus index (< 0: tabs or bar).
int spainel_aba_atual(void);
int spainel_foco_indice(void);
// Opens (if needed) on the Activity tab and puts focus on the first friend event of the title `imdb` (the list
// scrolls to it). With no event for that title, only the tab.
void spainel_abrir_titulo(const char *imdb);

#endif
