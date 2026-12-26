#ifndef NV_HOME_H
#define NV_HOME_H
#include <SDL2/SDL.h>
#include "gfx.h"
#include "catalogo.h"

// Row types present on the modern home of Nuvio 1.0.1 legacy.
typedef enum {
  FILEIRA_CONTINUE,   // card 16:9 com barra de progresso
  FILEIRA_NORMAL,      // poster retrato 2:3
  FILEIRA_DESTAQUE,    // editorial selection: wide panoramic landscape art 16:9
  FILEIRA_DESTAQUE_QUADRADO, // editorial selection: larger art at 4:3
  FILEIRA_TOP10,       // ranking usa poster retrato no legacy
  FILEIRA_COLECAO,     // awards / collections: intermediate landscape
  FILEIRA_SERVICO,     // catalog by service: compact landscape
  FILEIRA_SOCIAL,      // friends' activity: wide editorial with authorship
  FILEIRA_RETORNO,     // just-interrupted session: compact resume strip
  FILEIRA_CATALOGOS,   // shortcuts to existing catalogs, not titles
  // ONLY IN THE DYNAMIC LAYOUT (ajustes_home_layout): shapes that the Apple TV uses and the
  // Modern home does not have. They are born in dinAtribuirTipos, never from the catalog.
  FILEIRA_TOP10_NUM,   // ranking: large numeral beside each poster
  FILEIRA_LARGA,       // 16:9 landscape card larger than the Modern one
  // Escolhiveis em qualquer layout (06/10):
  FILEIRA_LINHA_TEMPO, // cartazes por ano sobre a linha animada dos anos
  FILEIRA_FICHA,       // poster with the title card beside it
  FILEIRA_PALCO,       // o foco grande no centro, vizinhos diminuindo
  FILEIRA_REDONDA,     // avatar circular com o nome embaixo (pessoas)
  // "Herói" (Hero, #205): ONE card the size of the row, with background, badge, title and two lines: the Apple TV's banner between rows.
  FILEIRA_HEROI,
  // 14/10: the large 3:4 Apple TV poster, with logo, genre, rating and synopsis at the bottom, over the veil of the poster's DOMINANT COLOUR.
  FILEIRA_POSTER_GRANDE,
  // 16/10: the landscape panel of the focus on the left (art, logo and card) and the poster row on the right; the panel follows the row's focus.
  FILEIRA_HEROI_DIVIDIDO,
  FILEIRA_POSTER       // Explicit portrait row style, independent of global landscape.
} TipoFileira;

// The item under focus, with the rectangle it occupies on screen IN THIS FRAME. The transition to the detail starts from there: the card
// does not "open a new screen", it flies until it becomes the hero. Without the real origin rect the animation would have to guess where
// it came from, which is exactly what makes a transition look cheap.
typedef struct {
  // Index IN THE CATALOG of the focused card. It was missing, which is why the detail always opened item 0: the destination screen had no way
  // of knowing what had been opened.
  int indice;
  GfxRect rect;
  const char *arte;
  const char *titulo;
  const char *genero;
  const char *meta;
} HomeItem;

int  home_iniciar(const char *dirArte);
int  home_cartao_foco_por_cima(int indice); // repinta o cartao focado (menu do cartaz)
int  home_item_focado(HomeItem *out);      // 0 if the focus has not been drawn yet
// Rectangle (real screen) of the focused card in any row, stack and folder included. 0 with no focused card in this frame (highlight, empty row).
int  home_ancora_foco(GfxRect *out);
int  home_n_artes(void);                   // acervo de backdrops, usado pelo detalhe
// Is there a row built? It lets the app know the catalog ARRIVED after startup, not only that it existed when opening.
int  home_tem_fileiras(void);
const char *home_arte(int i);
const char *home_backdrop(int i);   // art of the title i of the catalog
void home_evento(const SDL_Event *e);
void home_atualizar(float dt, Uint32 agora);
// Stage: the veil over the whole screen with the light on the focused title; above everything on the home (the bar included), before the
// menus and the title page.
void home_holofote_desenhar(Uint32 agora);
// Puts the home at the top (highlight, row 0, no scroll) and forgets the position remembered for the session. Used when entering a new profile.
void home_ir_topo(void);
const char *home_perf_tag(void);
void home_perf_style_menu(void);
// New session of the confirmed profile: forgets only transient UI state. Catalog, accounts and preferences are loaded by their own owners.
void home_abrir_sessao(void);
// Trailer in the highlight: `topo` = 1 when the home is what is in front (no detail, player, panel, menu or card on top). app.c calls it per frame.
void home_trailer_passo(int topo, float dt, Uint32 agora);
#ifdef NV_SHOT_HOOKS
// Screenshots: fakes a trailer already playing where the real step would open it (highlight, Full screen or On the card), with no video plane. tests/homelayouts_shot.c.
void home_shot_trailer(int sim);
#endif
// Why `topo` is 0 ("profile-choice", "detail"...), or NULL. Only for the
// "[home-trailer] autoplay gate=top-overlay (...)" line; call before the step.
void home_trailer_topo_motivo(const char *motivo);
void home_desenhar(Uint32 agora);
// Rows still visible behind the frozen copy of the panel (salvospainel.c).
void home_fileiras_vistas(Uint32 agora);

// Where the hero's ART was drawn in the last frame. The detail screen uses this to start with the backdrop in the same place: the detail
// background IS the art of the focused title, and it must not reappear, it must carry on.
void home_hero_rect(float *x, float *y, float *w, float *h);
// Casa (2026-12-15): the short click's wave, 1 -> 0 (0 = none). The title page that grows out of the card covers the
// card on the next frame, so the page draws the wave around its own growing rectangle.
float home_clique_onda(void);
// The META LINE of the top highlight: episode in progress, genre, year and duration, each under its own setting, with no gap (whatever
// disappears closes the space). Kept apart from the drawing for the test of the settings combinations (tests/herometa.c).
void hero_meta_linha(const CatItem *ci, char *dst, size_t n);
// 1 with the page at the top (Dynamic layout), falling to 0 on scroll; 1 in the others.
float home_topo_fracao(void);
// Casa (2026-12-13): bottom edge for the mini PiP (real px), and whether the hero has the focus.
float home_pip_base(void);
int home_foco_hero(void);
// Dynamic layout: the folders (col_folder indices) of the "Streaming" collection row, which leave the home and go to the open bar. 0 without
// the row or in the other layouts.
int home_streaming_barra(const int **pastas);
// The home keeps assembling but is NOT on screen (profile choice): the highlight neither rotates nor prefetches while it is hidden.
void home_oculta(int oculta);
// Casa (2026-12-18): draws Home into an invisible thumbnail behind the profile choice, so its art is decoded before it opens.
void home_aquecer(Uint32 agora);
int home_abertura_pronta(void);
void home_aquecer_invalidar(void);
void home_aquecer_soltar(void);
void home_painel_aberto(int aberto);   // Saved/Social panel in front: the carousel does not rotate
void home_encerrar(void);
// Records the interrupted title for the contextual "Retomar agora" (Resume now) strip. The strip exists only while the progress makes sense
// (neither at the start nor at the end).
void home_registrar_retorno(int indice, double posSeg, double durSeg);
// The strip's criterion, on its own: between 1% and the watched percentage. The island (ilhacart.c) uses the same, so that the live activity
// lasts as long as it does.
int  home_proximo_desfocar(const CatItem *ci, const char *arte);   // #232
int  home_retorno_vale(int indice, double posSeg, double durSeg);
// The title of the "Retomar agora" (Resume now) strip (clock off); "" with no session. See cwretido.h.
const char *home_retomar_imdb(void);
// Dismissing the "Retomar agora" (Resume now) card (the card menu) and forgetting it on account/profile change.
void home_retomar_dispensar(void);
void home_retomar_esquecer(void);
int  home_quer_sair(void);
int  home_pediu_abrir(void);   // OK pressionado: consome o pedido
void home_pedir_abrir(void);   // asks for the focused title's page (card menu)
int  home_foco_retomada(void); // card focado e de retomada (OK nele toca)
int  home_pediu_tocar(void);   // OK on a resume card with "OK on the card" = Resume
int  home_pediu_menu(void);    // LEFT in the first column: calls the menu
int home_pediu_social(void);
int home_pediu_pessoa_social(CatItem *saida);
// OK on a channel row ("See all" of it, or on a channel card, which then receives the id so the guide opens already focused on it). `id` may be NULL.
int  home_pediu_guia(char *id, int tam);

// OK on the "See all" of the Library row (#672): the router switches to TELA_BIBLIOTECA.
int  home_pediu_biblioteca(void);

// SHOWCASE OF THE COLLECTIONS (vertudo.c): highlight and poster from the Home for a CatItem that is not in the global catalog. See home.c.
void home_vitrine_medida(float *w, float *h, float *passo, float *rotH, int redonda);
int  home_vitrine_arte_pronta(const CatItem *ci);
int  home_vitrine_arte(const CatItem *ci, float alfa);
int  home_vitrine_layout(void);
float home_vitrine_topo(float filH);
float home_vitrine_texto(const CatItem *ci, float topo, float teto, float alfa);
void home_vitrine_cartao(const CatItem *ci, GfxRect base, GfxRect card, float alfa, int redonda, float foco);
// Casa (2026-12-14): the background that follows the hero (ajustes_fundo_nuv); main.c, before the clear.
void home_fundo_quadro(float dt);
#endif
const char *home_rastro_foco(void);
// DYNAMIC CAROUSEL: titles (catalog indices) of the row in focus and the position of the focused one; 0 outside the Dynamic layout or in a row that is not of titles.
int  home_fileira_titulos(int *out, int max, int *pos);
// Puts the current row's focus on title `indice` (the carousel's return).
void home_focar_titulo(int indice);
