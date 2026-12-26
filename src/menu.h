// Side menu (the "sidebar" of the Apple TV app on LG).
//
// It is not a screen: it is a layer that shows UP OVER the content and takes the D-pad
// while it is visible. That is why the API departs from the screen pattern in two places,
// on purpose:
//   - there is no menu_encerrar: text and icons use the caches of text.c and gfx.c;
//     the module owns no separate allocations.
//   - there is no menu_quer_sair: closing the menu never closes the app. Back here only
//     returns focus to the content, and whoever decides to exit is still the home.
//
// The cycle on the device: focus is on the first column of a row, the user presses LEFT,
// the bar slides in from the edge and gets focus. RIGHT or OK picks the destination and
// returns focus to the content.
#ifndef NV_MENU_H
#define NV_MENU_H
#include <SDL2/SDL.h>

// The app's destinations, in the order they appear on the bar. MENU_N closes the enum so
// whoever wants to size a vector per destination does not have to repeat the number 4.
// REFERENCE ORDER: Inicio first, then Explorar and the catalog destinations. Discovery sits
// close to Home because it is an entry point, while Biblioteca and Perfil stay further down,
// as in the legacy shell.
typedef enum {
  MENU_INICIO,
  MENU_EXPLORAR,
  MENU_GUIA,
  MENU_BUSCAR,
  MENU_BIBLIOTECA,
  // AGENDA: the calendar of the series being followed. It sits AFTER Biblioteca and before
  // Perfil on purpose: the two talk about the person's collection (what they kept, and when
  // what they kept airs), and Perfil is about the person.
  MENU_AGENDA,
  MENU_PERFIL,
  MENU_AJUSTES,
  // Casa (07/12/2026): Movies and Series only exist in the Nuviofy home layout. They
  // are the home itself with the rows of one kind; added at the end so that the
  // values of the others do not change.
  MENU_FILMES,
  MENU_SERIES,
  MENU_N
} MenuDestino;

// Resets destination and animation. Only needed if the app reinitializes the UI; the initial
// state is already valid without a call (destination = MENU_INICIO, bar out).
int  menu_iniciar(void);

// Slides the bar in AND hands focus to it. Calling it with the menu already open does nothing,
// so it is safe to wire straight to LEFT on the home.
void menu_abrir(void);
// Closes without choosing: the highlight returns to the current destination.
void menu_fechar(void);
// OPENS OVER A LAYER that stays alive underneath (the title page): RIGHT/Back only return
// focus to it; OK on a destination (even the current one) stays in menu_escolheu so the app
// closes the layer and navigates. `semRailFixa` 1 when the layer does not show the rail
// (the title page): the panel is born without it.
void menu_abrir_sobre(int semRailFixa);
// Casa (07/12/2026): Nuviofy home, LEFT on the first column: the glass side panel over the
// top bar (Scout, TV, Home, Movies, Series, Search, Library, Settings). RIGHT and Back close
// it, OK chooses. Outside Nuviofy it is menu_abrir.
void menu_abrir_lateral(void);
// 1 from menu_abrir_sobre until the bar's exit settles: this is what the app uses to draw the
// bar over the layer (including while it retracts).
int  menu_sobre(void);
// 1 once when the person CHOSE something on the bar (destination, footer, folder; not Spotlight,
// which opens over the top): unlike Back/RIGHT over the top. Consumes the flag.
int  menu_escolheu(void);

// 1 while the bar owns the D-pad. Becomes 0 at the moment of the choice, while the exit animation
// is still running: that is the signal the content should use to respond to the keys again,
// otherwise the D-pad stays dead during the retraction.
int  menu_aberto(void);
int  menu_lateral_aberto(void);   // Casa (2026-12-11)
// 1 while there is still pixel to draw (includes the exit). Lets the loop decide whether to call
// menu_desenhar at all.
int  menu_visivel(void);

// Destination in effect (a MenuDestino). menu_definir_destino exists so the app can impose the
// initial state or react to a navigation that did not come from the bar.
int  menu_destino(void);
void menu_definir_destino(int destino);
// 1 only once, in the frame where the user chose a DIFFERENT destination from the one in effect.
// Consumes the flag: whoever reads it handles it. Without it, the app would have to store the
// previous destination just to find out it changed.
int  menu_mudou_destino(void);
int  menu_destino_anterior(void);   // Casa (2026-12-15): the destination before the last change chosen on the bar
int  menu_topo_posicao(int d);       // place of `d` in the top bar, -1 when it is not a pill

const char *menu_rotulo(int destino);

// 1 only once, in the frame where the user chose the footer ("trocar de usuario", switch user).
// Consumes the flag, like menu_mudou_destino. It is not a MenuDestino on purpose: switching
// profile is not an app tab, it is an action that sends the person back to the selection screen.
int  menu_pediu_trocar(void);
void menu_pedir_trocar(void);   // Casa (2026-12-15): Settings > Profile opens the chooser
// Dinamica layout: index of col_folder of the Streaming folder chosen on the bar (the "Streaming"
// row lives there in this layout), once; -1 with no request. Whoever reads it opens the collection
// (vertudo_colecao), like OK on the folder on the home.
int  menu_pediu_colecao(void);
// OK SEGURADO em "Buscar": abrir o Spotlight. Consome a flag.
int  menu_pediu_spotlight(void);

// --- THE MENU OF THE CLASSIC LAYOUTS -----------------------------------------
// MODERNA: a floating island on the edge of the clock island (x NV_MENU_MODERNA_X, centered
// vertically and enlarged by 20%): closed, the vertical pill of icons; open, the panel with labels.
// PADRAO: the same panel stuck to the left edge and centered vertically (closed, the same narrow
// pill at the edge). In Moderna the clock island positions itself on the menu's edge
// (ilha_posicionar). Returns the right edge of the menu in REAL screen px (0 with no menu on screen,
// or in the Dinamica layout, which has the pill below). When opening it already returns the open
// width; when closing, the one still on screen. The width that the CONTENT reserves for the fixed
// rail is ajustes_rail_largura_fixa (NV_MENU_RAIL_BORDA_* in layout.h).
// The menu uses its own scale (90%, enlarged 20% in Moderna), not the Tamanho da interface setting;
// everything this API returns already comes in REAL screen px.
#define NV_MENU_MODERNA_X 48.0f   // REAL screen px
float menu_barra_borda(void);
// Top bar: the geometry of the strip as now drawn, in REAL screen px (rectangles x, y, w, h).
// `sel`/`foc` are the selection and focus capsules (x, w, alpha); `foco[k]` is how much the
// focus covers pill k (the label's ink); `cortado` 1 if some label did not fit whole. Only the
// tests read these.
#define MENU_TOPO_MAX 16
typedef struct {
  int n, cortado, busca[MENU_TOPO_MAX];
  float y, h, x[MENU_TOPO_MAX], w[MENU_TOPO_MAX], foco[MENU_TOPO_MAX];
  float trilha[4], avatar[4], sel[3], foc[3];
} MenuTopoGeo;
void menu_topo_geo(MenuTopoGeo *g);

// --- PILL OF THE DINAMICA LAYOUT (Apple TV style bar) -----------------------
// In the home's Dinamica layout there is no rail: closed, the bar is a pill "‹ (icon) Section"
// at the top left, over the content. This corner is ITS. Whoever wants something at the top
// (e.g. the clock/notices pill) positions itself BESIDE it (x >= x+w+NV_MENU_PILULA_VAO, same
// y/h) or BELOW it (y >= y+h+vao).
//   - menu_pilula_rect: 1 and the current rectangle (includes the "‹" arrow; the width changes
//     with the section label) when the layout is Dinamica; 0 and everything zero in the other
//     layouts (there the top left is free).
//   - menu_pilula_alfa: the opacity with which it is on screen in this frame (0 with the page
//     scrolled down or while the open panel replaces it).
//   - menu_pilula_mostrar: whoever owns the screen says whether the pill should appear
//     (0..1; negative = vanishes at once); the bar animates up to there. app.c calls it every
//     frame: only on the HOME, and only with it at the top (home_topo_fracao); 0 on the other
//     screens, which have their own title in that corner. In other words, outside the home the
//     corner is free.
#define NV_MENU_PILULA_X     40.0f
#define NV_MENU_PILULA_Y     44.0f
#define NV_MENU_PILULA_H     60.0f
#define NV_MENU_PILULA_SETA  26.0f   // arrow width before the pill
#define NV_MENU_PILULA_VAO   16.0f
int   menu_pilula_rect(float *x, float *y, float *w, float *h);
// Casa (2026-12-18): 1 if the top bar was drawn in the last frames, with its left edge (track included) and the right
// edge of the profile circle, in REAL px. Opera's clock island opens its wide states (greeting, premiere and friend
// cards) in the room between the two.
int   menu_topo_esquerda(float *x, float *avatarDir);
int   menu_topo_direita(float *xd);   // Casa (2026-12-19): right edge of the top bar, REAL px
// 1 in the Dinamica layout: the pill says the section name, so the menu screens (Explorar, Busca,
// Biblioteca, Agenda, Perfil, Ajustes) do NOT draw their own large title: it would be duplicated
// behind it.
int   menu_pilula_titulo(void);
float menu_pilula_alfa(void);
void  menu_pilula_mostrar(float alvo);
// 0 while the APPLE TV BAR is open: the panel's header already shows the clock, and the corner
// island would draw the same time twice (capture from the TCL: 11:29 over 11:29). Only the
// Dinamica layout; on the classic rail the island stays beside it (menu_aberto does not hide it there).
int   menu_relogio_cabe(void);

void menu_evento(const SDL_Event *e);
void menu_atualizar(float dt, Uint32 agora);
// Draw LAST: the menu darkens and covers everything that came before.
void menu_desenhar(Uint32 agora);

#endif
