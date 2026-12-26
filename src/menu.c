// Fixed side rail of Nuvio 1.0.1 legacy, with an expandable overlay for
// D-pad navigation.
//
// Two independent animations, and keeping them separate is what gives the right motion:
//   - `desliza` moves the bar off the left edge (position);
//   - `expande` changes the width from "icon only" to "icon + label".
// On tvOS the collapsed bar shows only icons and widens only when it gains
// focus. Here it starts off screen, so both happen almost together, but
// with springs of different stiffness, so the width LAGS behind the entry. That lag
// is what produces the "slid in and then opened" reading; with a single
// spring, the bar would appear already at its final size and the effect would vanish.
//
// Icons derived from the original sidebar SVGs, with real alpha and cutouts.
#include "horafmt.h"
#include "menu.h"
#include "ilha.h"
#include "iconeapp.h"
#include "perfis.h"
#include "tex_cache.h"
#include "gfx.h"
#include "text.h"
#include "idioma.h"
#include "anim.h"
#include "layout.h"
#include "segurar.h"
#include "ajustes.h"
#include "botoes.h"
#include "ponteiro.h"
#include "home.h"
#include "colecoes.h"
#define NV_ESCALA_TELA   // the whole file measures by the virtual screen (escala.h)
#include "escala.h"
#include <math.h>
#include <string.h>

// The menu's own scale, independent of "Interface size". Modern enlarges the
// whole island by 20% (including text and targets), keeping the margin.
// Apple TV and Padrao keep the 90% scale and their previous measurements.
// The virtual screen measures 1920/factor x1080/factor; drawing and the pointer use the same
// factor. Whatever talks to the rest of the app (menu_barra_borda,
// menu_pilula_rect) returns px of the REAL screen, already multiplied by the factor.
// The measurements of the classic layouts are those of the mockup ON SCREEN: each one is
// divided here by the factor (MK), and what the user sees is the CSS px.
#define NV_MENU_ESCALA_BASE 0.9f
// Apple TV sidebar: 20% larger at UI scale <= 90%; 100% and up unchanged.
static float tvAumento(void) {
  return ajustes_home_layout() == HOME_LAYOUT_DINAMICA && gfx_escala_ui_base() <= 0.9f + 0.001f ? 1.2f : 1.0f;
}
static float menuEscala(void) {
  return NV_MENU_ESCALA_BASE * (ajustes_home_layout() == HOME_LAYOUT_MODERNA ? NV_MENU_MODERNA_AUMENTO : 1.0f) * tvAumento() * fminf(gfx_escala_ui_base(), 1.0f) * gfx_escala_txt();
}
#define NV_MENU_ESCALA (menuEscala())
#define MK(v) ((v) / NV_MENU_ESCALA_BASE)
#undef NV_TELA_W
#undef NV_TELA_H
#define NV_TELA_W (NV_LAYOUT_REAL_W / NV_MENU_ESCALA)
#define NV_TELA_H (NV_LAYOUT_REAL_H / NV_MENU_ESCALA)

// THE MENU OF THE CLASSIC LAYOUTS (owner, 03/10, based on the "Glass UI, island" mockup,
// design/glass-ilha/glass-ilha.html, screens 1 and 2):
//   "Modern can be this [collapsed rail + open menu] and Normal can be this
//    other one [the open panel], but not floating: sliding out of the side, also from the middle, centered."
//
// MODERN: a floating island at x48, centered vertically, 20% larger.
// Closed, it is the vertical icon pill (base 88 wide, radius 44);
// on focus it GROWS to the 320 panel (radius 32) with icon and label, on the
// underdamped spring of the clock island (the "jump" of the Dynamic Island).
// PADRAO: the SAME panel, stuck to the left edge (left side square, right corners
// rounded) and centered vertically (height = content). Closed, with the
// fixed rail, it is the same narrow pill stuck to the edge; opening, it
// slides out from the side up to the panel width. With the rail collapsed, the whole panel
// slides in from off screen.
// The Dinamica layout (the Apple TV bar, further below) does NOT use any of this.
//
// MEASUREMENTS FROM THE MOCKUP (CSS .ilha, .it and the inline styles of the <nav>):
//   - panel: padding 14, rows of 60 with a 4 gap; rail 88 / open 320;
//   - open row: pill of 292 (radius 30), LINE icon 26 (mt_*.png,
//     tools/icones-menu.sh) with an indent of 20, 18 to the Inter 22/500 label at
//     (243,242,239) at 72%; on focus, solid white;
//   - rail: circle of 60 centered, icon in the middle; the active one solid white;
//   - focus = light surface (glass: white at 14%; solid: #2b2d34 opaque);
//   - active page = dot of 5 px in the accent: open, 6 px from the left tip of the
//     row, vertically centered; on the rail 8 px above the base of the circle;
//   - thin line before the profile: open 1 px at 8% with a 10 margin and 14 indent;
//     on the rail a 40 stroke at 10% with an 8 margin;
//   - profile: open row of 72, avatar of 40, name in solid --fg and the action
//     in gray at 45%; on the rail only the 44 avatar.
#define NV_MENU_X           (48.0f / NV_MENU_ESCALA)
#define NV_MENU_PAD         MK(14.0f)
#define NV_MENU_W_RAIL      MK(88.0f)
#define NV_MENU_W_ABERTO   MK(320.0f)
#define NV_MENU_RAIO_RAIL   MK(44.0f)
#define NV_MENU_RAIO_ABERTO MK(32.0f)
#define NV_MENU_ITEM_H      MK(60.0f)
#define NV_MENU_ITEM_VAO     MK(4.0f)
#define NV_MENU_ICONE       MK(26.0f)
// Center of the icon from the panel edge: on the rail the middle of the
// 60 circle (14 + 30); open, 14 padding + 20 indent + half the icon. The icon moves
// 3 px when the panel grows, as in the mockup.
#define NV_MENU_ICONE_RAIL  (NV_MENU_PAD + NV_MENU_ITEM_H * 0.5f)               // 44
#define NV_MENU_ICONE_ABRE  (NV_MENU_PAD + MK(20.0f) + NV_MENU_ICONE * 0.5f)        // 47
#define NV_MENU_ROTULO_X    (NV_MENU_PAD + MK(20.0f) + NV_MENU_ICONE + MK(18.0f))       // 78
#define NV_MENU_ROTULO_MAX  (NV_MENU_W_ABERTO - NV_MENU_ROTULO_X - NV_MENU_PAD - MK(20.0f))
#define NV_MENU_FIO_RAIL     MK(8.0f)
#define NV_MENU_FIO_ABRE    MK(10.0f)
// Text and icon color at rest: the mockup's --fg at 72%.
#define NV_MENU_FG_R      (243.0f / 255.0f)
#define NV_MENU_FG_G      (242.0f / 255.0f)
#define NV_MENU_FG_B      (239.0f / 255.0f)
#define NV_MENU_INATIVO    0.72f
// THE REST OF THE SCREEN DARKENS A LITTLE: a DARK light (GFX_LUZ, with nv_dither)
// starting off screen to the left and dying before the middle. It touches the panel
// enough for it to stand out from the content and fades without a step. No stacks of
// gfx_cor bands: the 8-bit panel of the OLED shows each one
// as a step.
#define NV_MENU_VEU        0.70f
#define NV_MENU_VEU_ALC  1700.0f
// VEIL TIMING, with its own clock (straight ramp, measured on the context sheet of the
// reference: close about 150 ms, open about 230 ms). The SHAPE of the panel does not use this
// ramp: it moves on the spring of the clock island (NV_MENU_MOLA_*).
#define NV_MOLA_MENU_DESFOCO 60.0f
#define NV_MENU_ABRIR_MS  230.0f
#define NV_MENU_FECHAR_MS 150.0f
// THE ISLAND SPRING (ilha.c, ILHA_MOLA_W / ILHA_MOLA_Z): underdamped, overshoots the
// target a little and comes back. On Modern the panel "jumps" like the clock island; on
// Padrao it is a drawer held at the edge and moves at the same frequency, critically
// damped (no bounce against the edge).
#define NV_MENU_MOLA_W    10.0f
#define NV_MENU_MOLA_Z     0.72f

// "Inicio" without an accent was a Portuguese error ON SCREEN. And it is "Busca", not "Buscar":
// the other three are nouns (Biblioteca, Ajustes) and the verb stood out.
// Labels and order checked against the reference.
static const char *ROTULOS[MENU_N] = { "Início", "Explorar", "Guia TV", "Busca", "Biblioteca", "Agenda", "Perfil e Stats", "Ajustes", "Filmes", "Séries" };

// HIDDEN ITEM (#162): Explorar, Guia, Agenda and Perfil disappear from the bar when
// turned off in Ajustes. Inicio, Busca, Biblioteca and Ajustes always stay, since without Ajustes
// there would be no way to bring the others back. Hiding only removes the row: drawing, pointer
// targets and arrows skip the item, and the panel shrinks.
static int mostra(int i) {
  switch (i) {
    case MENU_EXPLORAR: return ajustes_menu_explorar();
    case MENU_GUIA:     return ajustes_menu_guia();
    case MENU_AGENDA:   return ajustes_menu_agenda();
    case MENU_PERFIL:   return ajustes_menu_perfil();
    case MENU_FILMES:
    case MENU_SERIES:   return ajustes_home_nuviofy();   // Casa (07/12/2026)
    default:            return 1;
  }
}
static int visiveis(void) {
  int i, n = 0;
  for (i = 0; i < MENU_N; i++) n += mostra(i);
  return n;
}
// FOOTER: who is using the app, and the door to switch. It is one extra FOCUS
// item, at index MENU_N. It is not in the enum on purpose: switching profile is not an app tab,
// and nobody should be able to "navigate" to it as a destination.
#define NV_MENU_RODAPE_H    MK(72.0f)
#define NV_MENU_AVATAR      MK(40.0f)
#define NV_MENU_AVATAR_RAIL MK(44.0f)
#define NV_MENU_FOCOS      (MENU_N + 1)
#define MENU_RODAPE         MENU_N
// Dinamica layout: the Streaming folders enter as focus items after the footer
// (MENU_ST0 + k). Only the Apple TV bar uses them; the classic rail does not know them.
#define NV_MENU_ST_MAX      24
#define MENU_ST0            NV_MENU_FOCOS
#define NV_MENU_FOCOS_TV   (NV_MENU_FOCOS + NV_MENU_ST_MAX)

static int   pediuTrocar = 0;
static int   aberto  = 0;
static int   destino = MENU_INICIO;
static int   destinoAnt = MENU_INICIO;   // Casa (2026-12-15): see menu_destino_anterior
static int   linha   = MENU_INICIO;   // highlight; only becomes a destination when chosen
static int   mudou   = 0;
// OVER A LAYER (the title page, owner, 03/10): the bar opens over it without closing it. There RIGHT only
// returns focus (it does not choose the highlight), the fixed rail is not drawn (the panel is born and
// disappears by opacity), and `escolheu` tells the app that a destination was chosen, even the current one,
// so that it closes the layer. `sobre` lasts until the exit settles (menu_sobre).
// `semRail`: the layer has no rail (the title page); the bar is born and disappears
// by opacity instead of growing out of the fixed rail.
static int   sobre   = 0, semRail = 0, escolheu = 0;
// `desliza`: straight ramp of the veil (0 closed .. 1 open). `expande`: the SHAPE
// of the panel (rail -> open), on the island spring; goes past 1 on the bounce.
static float desliza = 0.0f;
static float expande = 0.0f, expandeV = 0.0f;
static float animFoco[NV_MENU_FOCOS_TV];
static int   pediuColecao = -1;   // col_folder of the folder chosen in the bar
// HOLDING OK ON "BUSCAR" opens Spotlight (spotlight.h). This is the LG path,
// where the Magic Remote's microphone is the system one and not every remote has the yellow button.
// So OK on Buscar decides on RELEASE: a short tap = the Search screen, as always;
// held for NV_HOLD_MS = Spotlight, with the finger still on the
// button (menu_atualizar), like the poster menu.
static int    buscaOk, buscaLongo, pediuSpot;
static Uint32 buscaDesde;
static void icone(int d, float cx, float cy, float s, float r, float g, float b, float a);
static void corAvatar(const char *hex, float *r, float *g, float *b);
static int  tvAtivo(void);
static int  tvOrdem(int *lista);
#ifdef NV_TOUCH_UI
static void tvToqueLimpar(void);
#endif
static void tvAtualizar(float dt);
static void tvDesenhar(void);
static void iconeTraco(int d, float cx, float cy, float s, float r, float g, float b, float a);
static void topoAtualizar(float dt);
static void topoDesenhar(void);
static void topoMover(int dir);

static int padrao(void) { return ajustes_home_layout() == HOME_LAYOUT_PADRAO; }
// Casa (07/12/2026): Nuviofy side menu. LEFT on the home opens the Apple TV glass panel
// (the Dinamica one) over the top bar, as on Netflix and Nuvio Arc; `lat` lasts until the
// panel has closed, then the top bar takes over again.
static int lat = 0;
static int topo(void) { return ajustes_menu_topo() && !lat; }   // #461: barra no topo
static float limita01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

// THE PANEL GEOMETRY at a width `e` (0 = rail, 1 = open; the spring bounce goes a bit past 1).
// Everything is measured from the panel corner (x, y).
typedef struct {
  float x, y, w, h, raio;
  float fioY, fioM;          // fio do rodape: y e margem
  float rodY, rodH;          // linha do rodape
} MenuGeo;
static float itensFim(void) {   // base of the last row, from the top of the panel
  return NV_MENU_PAD + visiveis() * (NV_MENU_ITEM_H + NV_MENU_ITEM_VAO) - NV_MENU_ITEM_VAO;
}
// The height follows the bounce of the width (`e` can go past 1): the whole
// island "jumps", not only the width.
static float alturaEm(float e) {
  float m = anim_mistura(NV_MENU_FIO_RAIL, NV_MENU_FIO_ABRE, e < 0.0f ? 0.0f : e);
  return itensFim() + NV_MENU_ITEM_VAO + 2.0f * m + MK(1.0f) + NV_MENU_ITEM_VAO
       + anim_mistura(NV_MENU_AVATAR_RAIL, NV_MENU_RODAPE_H, e < 0.0f ? 0.0f : e) + NV_MENU_PAD;
}
// `entrada` (0..1) only counts on Padrao with the rail collapsed: the panel slides
// in from off screen on the left.
static MenuGeo geoEm(float e, float entrada) {
  MenuGeo g;
  float ec = limita01(e);
  g.w = anim_mistura(NV_MENU_W_RAIL, NV_MENU_W_ABERTO, e);
  g.h = alturaEm(e);
  g.raio = anim_mistura(NV_MENU_RAIO_RAIL, NV_MENU_RAIO_ABERTO, ec);
  if (padrao()) {
    // Centered by the OPEN height: the rows stay at the same y in both widths
    // (only the footer grows), so nothing moves vertically when opening.
    g.x = -(1.0f - entrada) * g.w;
    g.y = floorf((NV_TELA_H - alturaEm(1.0f)) * 0.5f);
  } else {
    g.x = NV_MENU_X;
    g.y = (NV_TELA_H - g.h) * 0.5f;
  }
  g.fioM = anim_mistura(NV_MENU_FIO_RAIL, NV_MENU_FIO_ABRE, ec);
  g.fioY = g.y + itensFim() + NV_MENU_ITEM_VAO + g.fioM;
  g.rodY = g.fioY + MK(1.0f) + g.fioM + NV_MENU_ITEM_VAO;
  g.rodH = anim_mistura(NV_MENU_AVATAR_RAIL, NV_MENU_RODAPE_H, ec);
  return g;
}
static float linhaY(const MenuGeo *g, int k) {
  return g->y + NV_MENU_PAD + k * (NV_MENU_ITEM_H + NV_MENU_ITEM_VAO);
}
// THE ROW PILL IN BOTH WIDTHS: on the rail the circle of 60 (the same x as the
// padding), open the pill of 292. Focus grows from the circle into the pill
// together with the panel.
static GfxRect linhaRect(const MenuGeo *g, float y, float h, float e) {
  float lw = anim_mistura(h, g->w - 2.0f * NV_MENU_PAD, limita01(e));
  return (GfxRect){ g->x + NV_MENU_PAD, y, lw, h };
}

// ROW FOCUS = SURFACE ONE STEP LIGHTER (rule 2 of Glass UI):
// white at 14% over the glass (the mockup's .it.foco), #2b2d34 opaque over the
// solid. No ring, no solid block in the accent: the accent is kept for the STATE (the
// active page dot). It disappears by OPACITY (the `f` spring), never by color:
// mixing two colors at full alpha left the pill that lost focus like a dragged plate
// (25/09, C9).
// On the SOLID the mockup still gives the row a short shadow (0 10 30 at 40%) and a
// 1 px light line inside the top edge (inset 0 1px 0 at 6%): the light pill below and the
// opaque one 1 px lower leave only the line, following the rounded corner.
static void focoLinha(GfxRect r, float f, float alpha) {
  if (f <= 0.01f || alpha <= 0.01f) return;
  if (gfx_foco_placa(r, 0.5f, f, alpha)) return;
  if (ajustes_vidro()) { gfx_cor(r, 0.5f, 1, 1, 1, .14f * f * alpha); return; }
  { GfxRect s = { r.x - MK(30.0f), r.y + MK(10.0f - 30.0f), r.w + MK(60.0f), r.h + MK(60.0f) };
    gfx_rect(s, 0, GFX_SOMBRA, 1.0f, MK(42.0f) * gfx_escala(), 0, (r.h * 0.5f + MK(30.0f)) / s.h,
             0, 0, 0, .40f * f * alpha); }
  gfx_cor(r, 0.5f, .169f + .06f * (1.0f - .169f), .176f + .06f * (1.0f - .176f),
          .204f + .06f * (1.0f - .204f), f * alpha);
  gfx_cor((GfxRect){ r.x, r.y + MK(1.0f), r.w, r.h - MK(1.0f) }, 0.5f, .169f, .176f, .204f, f * alpha);
}

// POINTER (#99). Moving over the rail OPENS the panel already with the highlight on the
// row under the cursor, the same as LEFT and then up/down. The click is the usual
// OK (choose). With the panel open, clicking outside it closes it, like Back.
static void ponteiroLinha(int i, int b) {
  (void)b;
  if (i < 0 || i >= NV_MENU_FOCOS_TV) return;
#ifdef NV_TOUCH_UI
  tvToqueLimpar();
#endif
  if (!aberto) menu_abrir();
  linha = i;
}
static void ponteiroFora(int a, int b) { (void)a; (void)b; menu_fechar(); }
static void alvosDasLinhas(const MenuGeo *g, float x, float w) {
  int k = 0;
  if (!ponteiro_ativo()) return;
  for (int i = 0; i < MENU_N; i++) {
    if (!mostra(i)) continue;
    ponteiro_alvo(x, linhaY(g, k++), w, NV_MENU_ITEM_H, ponteiroLinha, NULL, i, 0);
  }
  ponteiro_alvo(x, g->rodY, w, g->rodH, ponteiroLinha, NULL, MENU_RODAPE, 0);
}

// THE ISLAND MATERIAL (mockup CSS .ilha), the same in both shapes:
//   glass:  core rgba(14,15,18,.80), so the art shows through it, and the wide, weak light of the
//           ::before (white radial at 10%, centered at 22% of the width, 40% ABOVE the top,
//           dying at 60% of the 80% radius of the height); shadow 0 14 40 at 36%;
//   solid:  #15161a opaque, without the light; shadow 0 10 30 at 45%.
// With "Vidro" it is the glass of PlxNative (gfx_vidro): the top bar in the bar profile,
// the rail in the panel profile; it obeys "Opacidade do vidro", "Vidro
// fosco" and "Contorno do vidro" like the other islands. On Padrao the rectangle starts
// OFF screen to the left (the extra radius), and the left corners never
// show: the side against the edge is square.
static void desenhaMaterial(const MenuGeo *g, float a) {
  GfxRect r = { g->x, g->y, g->w, g->h };
  float raio;
  if (a <= 0.01f) return;
  if (padrao() && !topo()) { r.x -= g->raio; r.w += g->raio; }
  raio = g->raio / r.h;
  // The CSS box-shadow: the rectangle offset by `dy` and enlarged by `b` (the blur)
  // on each side, with the falloff in PIXELS (GFX_SOMBRA with uPar.x): half the strength
  // at the panel edge, like the browser's gaussian.
  { int vidro = ajustes_vidro();
    // The top chrome shares the island shadow: 0 10 30 at 34 %.
    float b = MK(vidro && !topo() ? 40.0f : 30.0f), dy = MK(vidro && !topo() ? 14.0f : 10.0f);
    GfxRect s = { r.x - b, r.y + dy - b, r.w + 2.0f * b, r.h + 2.0f * b };
    gfx_sombra_sob(s, 1.0f, b * 1.41f * gfx_escala(), (g->raio + b) / s.h,
                   0, 0, 0, (topo() ? 0.34f : vidro ? 0.36f : 0.45f) * a, r, g->raio, vidro ? 0.0f : a); }
  if (topo()) { gfx_vidro_camada = 1; gfx_chrome(r, raio, a); gfx_vidro_camada = 0; }
  else if (ajustes_vidro()) {
    // Closed, the .80 of the mockup (the rail sits over the art of the highlight).
    // Open, the panel covers the TEXT of the home (title, synopsis, "Continuar
    // assistindo" at x 152..400), and at 80% it showed through legibly between the labels
    // (capture of tests/homelayouts_shot.sh): it goes up to 86%.
    float al = anim_mistura(.80f, .86f, limita01((g->w - NV_MENU_W_RAIL) / (NV_MENU_W_ABERTO - NV_MENU_W_RAIL)));
    gfx_vidro_camada = 1;   // frost over page glass too (detail pills, tabs, cards)
    gfx_vidro_material(r, raio, al, a);
    gfx_vidro_camada = 0;
  } else {
    gfx_cor(r, raio, 21.0f / 255.0f, 22.0f / 255.0f, 26.0f / 255.0f, a);
  }
}

static void desenhaRodape(const MenuGeo *g, float e, float alpha, float foco, float aTexto);

// THE PANEL in both widths. `e` goes from 0 (rail: icons only) to 1 (open, with
// labels; it goes a little past 1 on the bounce); `a` is the opacity of the whole panel;
// `focos` says whether the focus springs apply (the rail at rest has no focus: the first
// key opens the panel); `entrada` is the slide of collapsed Padrao.
static void desenhaBarra(float e, float a, int focos, float entrada) {
  float ar, ag, ab;
  float ec = limita01(e);
  MenuGeo g = geoEm(e, entrada);
  // The label enters with the width, not before it: `e` squared holds the word until the
  // panel has real room, otherwise it is born squeezed against the icon.
  float aRot = ec * ec * a;
  float icx = g.x + anim_mistura(NV_MENU_ICONE_RAIL, NV_MENU_ICONE_ABRE, ec);
  int k = 0;
  ajustes_acento(&ar, &ag, &ab);
  desenhaMaterial(&g, a);

  // Everything from here down stays attached to the panel. Without the clip, the label, which is
  // drawn at the fixed x of the text, leaks into the content while the panel is still narrow.
  gfx_recorte(g.x, g.y, g.w, g.h);
  for (int i = 0; i < MENU_N; i++) {
    if (!mostra(i)) continue;
    float y = linhaY(&g, k++);
    float f = focos ? animFoco[i] : 0.0f;
    float cy = y + NV_MENU_ITEM_H * 0.5f;
    GfxRect linhaR = linhaRect(&g, y, NV_MENU_ITEM_H, e);
    int atual = (i == destino);
    focoLinha(linhaR, f, a);
    // WHERE YOU ARE: a dot of 5 px in the accent (rule 4: accent only for state). Open, 6 px from the
    // left tip of the row, vertically centered (.it.ativo::after); on the rail, 8 px above the base of the
    // circle, centered (mockup 2). The dot moves between the two places together with the width.
    if (atual) {
      float px = anim_mistura(icx - MK(2.5f), linhaR.x + MK(6.0f), ec);
      float py = anim_mistura(y + NV_MENU_ITEM_H - MK(8.0f + 5.0f), cy - MK(2.5f), ec);
      gfx_cor((GfxRect){ px, py, MK(5.0f), MK(5.0f) }, 0.5f, ar, ag, ab, a);
    }
    // RENDERED MOCKUP TONES (what the owner approved, not only the CSS read):
    //   - rail: icons at --fg at 72% (inline style), the active one solid white;
    //   - open: icon and label at SOLID --fg, since in the mockup the rule `.quadro a
    //     {color:inherit}` beats the 72% `.it`, so every row comes out at
    //     (243,242,239) at 100%; the active page has no tone of its own, the dot is what says "you are here";
    //   - on focus: solid white (.it.foco).
    { float base = atual ? 1.0f : anim_mistura(NV_MENU_INATIVO, 1.0f, ec);
      float op = anim_mistura(base, 1.0f, f);
      float br = atual ? 1.0f - ec : 0.0f;   // o ativo da rail e branco puro
      float bw = br > f ? br : f;
      float tr = anim_mistura(NV_MENU_FG_R, 1.0f, bw), tg = anim_mistura(NV_MENU_FG_G, 1.0f, bw),
            tb = anim_mistura(NV_MENU_FG_B, 1.0f, bw);
      iconeTraco(i, icx, cy, NV_MENU_ICONE, tr, tg, tb, op * a);
      if (aRot > 0.01f) {
        // Already rasterized text does not change color: it switches in the middle of the spring, and the
        // opacity moves with it.
        int emFoco = f > 0.5f;
        TxtLinha l = emFoco
          ? txt_linha_corta(TXT_BODY, ROTULOS[i], 255, 255, 255, 255, NV_MENU_ROTULO_MAX)
          : txt_linha_corta(TXT_BODY, ROTULOS[i], 243, 242, 239, 255, NV_MENU_ROTULO_MAX);
        txt_desenhar_alpha(l, g.x + NV_MENU_ROTULO_X, cy - l.h * 0.5f, aRot * op);
      } }
  }
  // The footer line: on the rail a 40 stroke centered on the icon (at 10%);
  // open, it goes from 14 to 14 of the row pill (at 8%).
  { float fw = anim_mistura(MK(40.0f), g.w - 2.0f * (NV_MENU_PAD + MK(14.0f)), ec);
    float fx = anim_mistura(icx - MK(20.0f), g.x + NV_MENU_PAD + MK(14.0f), ec);
    gfx_cor((GfxRect){ fx, g.fioY, fw, MK(1.0f) }, 0, 1, 1, 1, anim_mistura(.10f, .08f, ec) * a); }
  desenhaRodape(&g, e, a, focos ? animFoco[MENU_RODAPE] : 0.0f, aRot);
  gfx_sem_recorte();
}

int menu_iniciar(void) {
#ifdef NV_TOUCH_UI
  tvToqueLimpar();
#endif
  aberto = 0; destino = MENU_INICIO; linha = MENU_INICIO; mudou = 0;
  desliza = 0.0f; expande = 0.0f; expandeV = 0.0f;
  for (int i = 0; i < MENU_N; i++) animFoco[i] = 0.0f;
  return 1;
}

static int tvDinamica(void);
static int topoLista(int *ordem);
static int topoIndice(const int *ordem, int n, int id);
void menu_abrir(void) {
  if (aberto) return;
#ifdef NV_TOUCH_UI
  tvToqueLimpar();
#endif
  // The highlight always starts on the destination in force, never where it was left last time: the bar is a map
  // of where you are, and opening with the highlight on another item would make the user read that the screen has already changed.
  linha = mostra(destino) ? destino : MENU_INICIO;
  // Casa (2026-12-15): Library, Agenda and Profile are not pills of the Nuviofy top bar. Opening it from those
  // screens (Up at their top edge) left the focus on an item that is never drawn: the bar took the D-pad with
  // nothing lit, and Left/Right walked an invisible cursor. Start on Home instead (the side panel resets it).
  if (ajustes_menu_topo() && !tvDinamica()) {
    int ordem[NV_MENU_FOCOS], n = topoLista(ordem);
    if (topoIndice(ordem, n, linha) < 0) linha = MENU_INICIO;
  }
  aberto = 1;
  buscaOk = buscaLongo = 0;
  sobre = semRail = 0;   // abertura comum; menu_abrir_sobre liga depois
}
void menu_fechar(void) { aberto = 0; linha = destino; }
static float tvPilAlfa = 1.0f, tvPilAlvo = 1.0f, tvAbre = 0.0f, tvAbreV = 0.0f;   // Apple TV bar (defined here for menu_abrir_lateral)
static float latPilAlvo = 1.0f;
static int latMedida;   // Casa (2026-12-12): the width of the side panel holds until the next opening
void menu_abrir_lateral(void) {
  if (aberto) return;
  if (!ajustes_home_nuviofy() || tvDinamica()) { menu_abrir(); return; }
  menu_abrir();
  if (!lat) { latPilAlvo = tvPilAlvo; tvAbre = tvAbreV = 0.0f; }
  if (!lat) latMedida = 0;
  lat = 1;
  // No closed pill: the panel is born by opacity from the top-left corner.
  tvPilAlfa = tvPilAlvo = 0.0f;
  linha = destino;
}
void menu_abrir_sobre(int semRailFixa) {
  if (aberto) return;
  menu_abrir();
  sobre = 1;
  semRail = semRailFixa;
}
static int assentado(void);
int menu_sobre(void) {
  if (sobre && !aberto && assentado()) sobre = semRail = 0;
  return sobre;
}
int menu_escolheu(void) { int v = escolheu; escolheu = 0; return v; }

int menu_aberto(void)  { return aberto; }
// Casa (2026-12-11): the Nuviofy side panel is open (it floats over a home that stays alive).
int menu_lateral_aberto(void) { return aberto && lat; }
int menu_visivel(void) { return 1; }
int menu_destino(void) { return destino; }
void menu_definir_destino(int d) {
  if (d < 0 || d >= MENU_N) return;
  destino = d;
  if (!aberto) linha = d;
}
int menu_mudou_destino(void) { int m = mudou; mudou = 0; return m; }
// Casa (2026-12-15): the section slide needs where the bar came FROM and the place of each item in the bar, so the
// new page enters from the side of the pill that was chosen (owner, 15/12: Home -> Discover right to left).
int menu_destino_anterior(void) { return destinoAnt; }
int menu_topo_posicao(int d) {
  int ordem[NV_MENU_FOCOS + 1], n = topoLista(ordem);
  return topoIndice(ordem, n, d);
}
const char *menu_rotulo(int d) {
  // Casa (07/12/2026): Nuviofy names, as in Nuvio Arc.
  // Casa (2026-12-11): the owner renamed Scout to "Discover" everywhere (key already translated).
  if (ajustes_home_nuviofy() && d == MENU_EXPLORAR) return "Descobrir";
  if (ajustes_home_nuviofy() && d == MENU_GUIA) return "TV";
  return (d >= 0 && d < MENU_N) ? ROTULOS[d] : "";
}

// Confirms the highlight and collapses. RIGHT also goes through here: on the device the
// bar does not "cancel" when leaving to the right. The highlighted item is the one the user is
// looking at, and undoing the choice on the way back would be a surprise.
static int tvPastaDoFoco(int foco);
static int tvPastasTotal(const int **v);
static void escolher(void) {
  escolheu = 1;
  if (linha >= MENU_ST0) {
    // Streaming folder (Dinamica layout): opens the collection, without switching tab.
    pediuColecao = tvPastaDoFoco(linha);
    aberto = 0;
    linha = destino;
    return;
  }
  if (linha == MENU_RODAPE) {
    // The footer does not switch destination: it asks for the profile choice screen.
    pediuTrocar = 1;
    aberto = 0;
    linha = destino;
    return;
  }
  if (linha != destino) { destinoAnt = destino; destino = linha; mudou = 1; }
  aberto = 0;
}

int menu_pediu_trocar(void) { int p = pediuTrocar; pediuTrocar = 0; return p; }
// Casa (2026-12-15): Settings > Profile showed the active profile and OK on it did nothing; the owner
// expected the profile chooser. Settings asks for it through the same request the side menu uses.
void menu_pedir_trocar(void) { pediuTrocar = 1; }
int menu_pediu_colecao(void) { int c = pediuColecao; pediuColecao = -1; return c; }
int menu_pediu_spotlight(void) { int p = pediuSpot; pediuSpot = 0; return p; }

void menu_evento(const SDL_Event *e) {
  if (!aberto) return;
  if (e->type == SDL_KEYUP && buscaOk &&
      (e->key.keysym.sym == SDLK_RETURN || e->key.keysym.sym == SDLK_KP_ENTER)) {
    int longo = buscaLongo;
    buscaOk = buscaLongo = 0;
    if (ponteiro_ok_longo() && linha == MENU_BUSCAR) {
      pediuSpot = 1; aberto = 0; linha = destino;
    } else if (!longo && linha == MENU_BUSCAR) escolher();
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
#ifdef NV_TOUCH_UI
  tvToqueLimpar();
#endif
  SDL_Keycode k = e->key.keysym.sym;
  // OK on Buscar only arms; the firmware's repeat (holding OK sends separate KEYDOWNs)
  // does not re-arm it.
  if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && linha == MENU_BUSCAR) {
    if (!buscaOk) { buscaOk = 1; buscaLongo = 0; buscaDesde = SDL_GetTicks(); }
    return;
  }
  buscaOk = 0;

  // Same set of "back" keys that the detail screen accepts: on the remote it is the Back,
  // on the keyboard each person reaches a different one.
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) { menu_fechar(); return; }

  // TOP BAR (#461): LEFT/RIGHT move between the items (they are the UP/DOWN of the rail), DOWN gives focus
  // back to the content, UP is already the edge of the screen.
  if (topo()) {
    if (k == SDLK_DOWN) { menu_fechar(); return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { escolher(); return; }
    if (k == SDLK_RIGHT || k == SDLK_LEFT) topoMover(k == SDLK_RIGHT ? 1 : -1);
    return;
  }

  // Over the title page, RIGHT is the way back to it (owner, 03/10):
  // choosing there would close the page just by leaving the bar.
  if (k == SDLK_RIGHT && (sobre || lat)) { menu_fechar(); return; }
  if (k == SDLK_RIGHT || k == SDLK_RETURN || k == SDLK_KP_ENTER) { escolher(); return; }
  if (tvAtivo()) {
    // Order of the Apple TV bar: header (profile), Buscar, Inicio, ...
    int lista[NV_MENU_FOCOS_TV], n = tvOrdem(lista), p = 0, i;
    for (i = 0; i < n; i++) if (lista[i] == linha) p = i;
    if (k == SDLK_DOWN && p + 1 < n) linha = lista[p + 1];
    else if (k == SDLK_DOWN && linha < MENU_ST0 && tvPastasTotal(NULL)) linha = MENU_ST0;   // opens Streaming
    else if (k == SDLK_UP && p > 0) linha = lista[p - 1];
    return;
  }
  // No wrap-around at the ends: the bar is short and the user sees all four rows
  // at once, so going around at the end reads as a failure, not as a shortcut.
  if (k == SDLK_DOWN) {
    int j = linha + 1;
    while (j < MENU_N && !mostra(j)) j++;
    if (j < NV_MENU_FOCOS) linha = j;
  } else if (k == SDLK_UP) {
    int j = linha - 1;
    while (j >= 0 && !mostra(j)) j--;
    if (j >= 0) linha = j;
  }
  // LEFT dies here on purpose: the bar is already the edge of the screen.
}

void menu_atualizar(float dt, Uint32 agora) {
  if (buscaOk && !buscaLongo && aberto && segurar_venceu(agora, buscaDesde ? buscaDesde : 1, "menu busca")) {
    buscaLongo = 1;
    pediuSpot = 1;   // Spotlight opens over everything: it does not close the layer
    aberto = 0;
    linha = destino;
  }
  if (!aberto) buscaOk = buscaLongo = 0;
  if (lat && !aberto && tvAbre < 0.002f && tvAbreV == 0.0f) {
    lat = 0; tvPilAlvo = latPilAlvo; tvPilAlfa = 0.0f;
  }
  if (tvAtivo()) { tvAtualizar(dt); return; }
  if (topo()) topoAtualizar(dt);
  // Collapsed and settled costs nothing: no spring, no loop over the destinations.
  // The shape (`expande`, underdamped spring) and the veil (`desliza`, straight ramp)
  // settle at different times; zeroing only "if desliza == 0" left a remainder of
  // `expande` and the profile name stayed visible next to the avatar on the rail (#210).
  // It zeroes both, always, and the velocity with them.
  if (!aberto && desliza < 0.002f && fabsf(expande) < 0.004f && fabsf(expandeV) < 0.05f) {
    desliza = 0.0f; expande = 0.0f; expandeV = 0.0f;
    return;
  }
  float alvo = aberto ? 1.0f : 0.0f;
  float ms   = aberto ? NV_MENU_ABRIR_MS : NV_MENU_FECHAR_MS;
  desliza = anim_rampa(desliza, alvo, dt, ms);
  // THE ISLAND SPRING (ilha.c, molaIlhaWZ): four substeps, dt at most 50 ms.
  // With Reduced motion it goes straight to the target.
  if (anim_politica_reduzida || ajustes_animacoes_reduzidas()) { expande = alvo; expandeV = 0.0f; }
  else {
    float z = padrao() ? 1.0f : NV_MENU_MOLA_Z, w = NV_MENU_MOLA_W, h;
    int k;
    if (dt > 0.05f) dt = 0.05f;
    h = dt * 0.25f;
    for (k = 0; k < 4; k++) {
      float ac = w * w * (alvo - expande) - 2.0f * z * w * expandeV;
      expandeV += ac * h;
      expande += expandeV * h;
    }
    // Closing, the shape does not go from the rail to less (shrinking below 88
    // would be a defect, not an overshoot).
    if (!aberto && expande < 0.0f) { expande = 0.0f; if (expandeV < 0.0f) expandeV = 0.0f; }
  }
  for (int i = 0; i < NV_MENU_FOCOS; i++) {
    float a = (aberto && i == linha) ? 1.0f : 0.0f;
    // THE ITEM THAT LEAVES FADES IN ~50 ms, not in the 120 ms of NV_MOLA_DESFOCO.
    // Here the pill is SOLID in the highlight color, with a glow around it: moving down the
    // menu with the remote, the 120 ms left two or three pills lit
    // behind the focus, the "trail" the owner saw (25/09, C9), with the FPS at 60.
    // Same value as the Salvos panel (SP_MOLA_DESFOCO).
    animFoco[i] = anim_mola(animFoco[i], a, dt,
                            a > animFoco[i] ? NV_MOLA_FOCO : NV_MOLA_MENU_DESFOCO);
  }
}

// Same vectors as the official sidebar, rasterized at build time and tinted by the shader.
static void icone(int d, float cx, float cy, float s, float r, float g, float b, float a) {
  // `portal` is already an embedded SVG and reads as an entry to a discovery;
  // keeping the real icon avoids inventing an SDF glyph and duplicating the one for Busca.
  static const char *nomes[MENU_N] = {"menu_home", "portal", "menu_guide", "menu_search", "menu_library", "menu_agenda", "menu_profile", "menu_settings", "aj_film", "aj_tv-minimal-play"};
  if (d < 0 || d >= MENU_N) return;
  gfx_icone((GfxRect){cx-s*.5f, cy-s*.5f, s, s}, nomes[d], r, g, b, a);
}


// The icons of the CLASSIC bar: the line ones from the mockup (tools/icones-menu.sh).
// The Dinamica still calls icone(), with the usual menu_*.png.
static void iconeTraco(int d, float cx, float cy, float s, float r, float g, float b, float a) {
  static const char *nomes[MENU_N] = {"mt_inicio", "mt_explorar", "mt_guia", "mt_busca", "mt_biblioteca", "mt_agenda", "mt_perfil", "mt_ajustes", "aj_film", "aj_tv-minimal-play"};
  if (d < 0 || d >= MENU_N) return;
  gfx_icone((GfxRect){cx-s*.5f, cy-s*.5f, s, s}, nomes[d], r, g, b, a);
}

// Avatar color from the "#RRGGBB" the account stores. Without a readable color, the
// blue of the web default.
static void corAvatar(const char *hex, float *r, float *g, float *b) {
  unsigned v = 0;
  *r = 0.12f; *g = 0.53f; *b = 0.90f;
  if (!hex || hex[0] != '#' || strlen(hex) < 7) return;
  if (sscanf(hex + 1, "%6x", &v) != 1) return;
  *r = ((v >> 16) & 255) / 255.0f;
  *g = ((v >> 8) & 255) / 255.0f;
  *b = (v & 255) / 255.0f;
}

// The INITIAL of the name, respecting UTF-8: a name starting with an accented letter has two
// bytes, and cutting at the first one draws garbage.
static void inicialDe(const char *nome, char *dst, size_t tam) {
  if (tam < 3) { if (tam) dst[0] = 0; return; }
  dst[0] = (nome && nome[0]) ? nome[0] : '?';
  dst[1] = 0;
  if (nome && (unsigned char)nome[0] >= 0xC0 && nome[1]) { dst[1] = nome[1]; dst[2] = 0; }
}

// Footer: who is using it, and the door to switch. It draws in BOTH widths: on the rail only the
// avatar (44, at the center of the icon, mockup 2); open, the avatar of 40 on the row of 72 with the name and the action
// (mockup 1). aTexto is the same ramp as the labels. Focus = the same light surface as the rows.
static void desenhaRodape(const MenuGeo *g, float e, float alpha, float foco, float aTexto) {
  const ContaPerfil *p = perfis_item_ativo();
  float ec = limita01(e);
  float cy = g->rodY + g->rodH * 0.5f;
  float cr, cg, cb;
  float tam = anim_mistura(NV_MENU_AVATAR_RAIL, NV_MENU_AVATAR, ec);
  // Open, the avatar starts at the same indent of 20 as the icon (.it padding).
  float cx = g->x + anim_mistura(NV_MENU_ICONE_RAIL, NV_MENU_PAD + MK(20.0f) + NV_MENU_AVATAR * 0.5f, ec);
  float tx = g->x + NV_MENU_PAD + MK(20.0f) + NV_MENU_AVATAR + MK(18.0f);
  float txMax = NV_MENU_W_ABERTO - (NV_MENU_PAD + MK(20.0f) + NV_MENU_AVATAR + MK(18.0f)) - NV_MENU_PAD - MK(20.0f);
  char ini[4];
  GfxRect av;

  if (alpha <= 0.01f) return;
  focoLinha(linhaRect(g, g->rodY, g->rodH, e), foco, alpha);

  av.x = cx - tam * 0.5f;
  av.y = cy - tam * 0.5f;
  av.w = av.h = tam;

  // PHOTO when the account has one; otherwise the circle with the initial, which is the same
  // thing the web app shows when `avatar_url` is null. The initial is 19 Bold
  // (TXT_V2_KBD18) at 90% = 17 on screen: the mockup uses 16/700 on the 40
  // avatar and 17/700 on the 44 one.
  // The photo is requested by the width it is drawn at (tex_obter_larg): the single cap
  // of 640 decoded up to 1.6 MB of avatar for a 44 circle. See tests/artemenor.c.
  { GLuint tex = (p && p->avatarUrl[0]) ? tex_obter_larg(p->avatarUrl, av.w) : 0;
    if (tex) {
      // Real aspect of the photo (#388): with 1.0 a rectangular photo was stretched
      // into the square; GFX_AVATAR crops in cover without falling back to contain.
      gfx_tex_aspect_atual = tex_aspecto(p->avatarUrl);
      gfx_rect(av, tex, GFX_AVATAR, 0, 0, 0, 0.5f, 0, 0, 0, alpha);
      gfx_tex_aspect_atual = 0.0f;
    } else {
      corAvatar(p ? p->corHex : NULL, &cr, &cg, &cb);
      gfx_cor(av, 0.5f, cr, cg, cb, alpha);
      inicialDe(p ? p->nome : NULL, ini, sizeof ini);
      { TxtLinha l = txt_linha(TXT_V2_KBD18, ini, 255, 255, 255, 255);
        txt_desenhar_alpha(l, av.x + (av.w - l.w) * 0.5f,
                           av.y + (av.h - l.h) * 0.5f, alpha); } } }

  if (aTexto > 0.01f) {
    // Name in the body of the labels (TXT_BODY 25/500 at 90% = 22.5 on screen, the
    // 22/500 of the mockup) in solid --fg; the action in gray at 45%. The mockup asks for
    // 16 px for the action; TXT_CAPTION2 (21) at 90% gives 19 on screen, the closest to it that the app's
    // reading floor at 3 m still accepts for a sentence.
    int emFoco = foco > 0.5f;
    int c = emFoco ? 255 : 243;
    TxtLinha nome = txt_linha_corta(TXT_BODY, p ? p->nome : "Sua conta", c, c - (emFoco ? 0 : 1),
                                    c - (emFoco ? 0 : 4), 255, txMax);
    TxtLinha acao = txt_linha_corta(TXT_CAPTION2, "Trocar de perfil", 243, 242, 239, 255, txMax);
    float alto = nome.h + MK(2.0f) + acao.h, y0 = cy - alto * 0.5f;
    txt_desenhar_alpha(nome, tx, y0, aTexto);
    txt_desenhar_alpha(acao, tx, y0 + nome.h + MK(2.0f), aTexto * (emFoco ? .62f : .45f));
  }
}

// IS THE PANEL ON SCREEN? And in what shape. Closed and settled, with the fixed rail,
// it is the rail (e = 0); collapsed and closed, nothing.
static int railFixa(void) { return !topo() && !ajustes_rail_recolhida() && !(sobre && semRail); }

// Right edge of the classic menu, in px of the REAL screen (the menu is an enlarged layer,
// escala.h), for the clock island. When opening, it immediately returns the open width;
// when closing, the width that is still on screen. 0 with no menu on screen or in the
// Dinamica layout.
float menu_barra_borda(void) {
  MenuGeo g;
  float e;
  if (tvAtivo() || topo()) return 0.0f;
  if (aberto) e = 1.0f;
  else if (desliza >= 0.002f || expande > 0.004f) e = limita01(expande);
  else if (railFixa()) e = 0.0f;
  else return 0.0f;
  g = geoEm(e, railFixa() ? 1.0f : (aberto ? 1.0f : anim_suave(desliza)));
  return (g.x + g.w) * NV_MENU_ESCALA;
}

static void menu_desenharCorpo_(Uint32 agora);
// Enlarged layer at the fixed factor of the menu (NV_MENU_ESCALA): the body draws in its
// own virtual screen.
void menu_desenhar(Uint32 agora) {
  float ant = gfx_escala();
  gfx_escala_sair(NV_MENU_ESCALA);   // FIXED factor, not the one of the Interface size
  menu_desenharCorpo_(agora);
  gfx_escala_sair(ant);
}
static void menu_desenharCorpo_(Uint32 agora) {
#ifdef NV_TOUCH_UI
  if (layout_modo_mobile() && !aberto && !ponteiro_borda_registrada()) return;
#endif
  (void)agora;
  if (tvAtivo()) { tvDesenhar(); return; }
  if (topo()) { topoDesenhar(); return; }
  // Fixed rail always present, as in the legacy shell: the narrow pill, icons only.
  // `collapseSidebar`: with the bar COLLAPSED the web draws no rail at all; the panel
  // only appears when it gains focus.
  int fixa = railFixa();
  if (!aberto && desliza < 0.002f && expande <= 0.004f) {
    if (fixa) {
      MenuGeo g = geoEm(0.0f, 1.0f);
      desenhaBarra(0.0f, 1.0f, 0, 1.0f);
      alvosDasLinhas(&g, g.x, g.w);
    } else {
      // Collapsed, the rail does not exist on screen; a strip on the edge does its job
      // for the pointer, like LEFT in the first column.
      MenuGeo g = geoEm(0.0f, 1.0f);
      alvosDasLinhas(&g, 0.0f, MK(28.0f));
    }
    return;
  }

  // THE VEIL uses the RAW ramp: the reference measurement is a straight line (see
  // NV_MENU_ABRIR_MS). The SHAPE moves on the island spring (`expande`).
  float entrada = anim_suave(desliza);
  float e = expande;
  // DARK light starting 600 px off screen, at mid height: it is almost a horizontal ramp (the center is far away),
  // zeroed by around x = 1100. A quad the size of the area it reaches, not of the whole screen.
  gfx_luz_canto((GfxRect){ 0, 0, NV_MENU_VEU_ALC - 600.0f, NV_TELA_H }, 0.0f,
                -600.0f, NV_TELA_H * 0.5f, NV_MENU_VEU_ALC, 0, 0, 0, NV_MENU_VEU * desliza);
  // With the fixed rail the panel is already on screen and only grows; collapsed, on Modern
  // it is born (and disappears) by opacity in the same place, on Padrao
  // it slides in from off screen on the left.
  { float a = fixa ? 1.0f : (padrao() ? 1.0f : entrada);
    float ent = (fixa || !padrao()) ? 1.0f : entrada;
    MenuGeo g = geoEm(e, ent);
    if (aberto) {
      ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, ponteiroFora, 0, 0);
      ponteiro_alvo(g.x, g.y, g.w, g.h, NULL, NULL, 0, 0);
      alvosDasLinhas(&g, g.x, g.w);
    }
    desenhaBarra(e, a, 1, ent); }
}

// ===========================================================================
// APPLE TV BAR (only in the Dinamica layout of the home; the other layouts use the
// top rail, with no change at all).
//
// Reference: photos of the Apple TV app (tvOS 26) on the owner's TV, 01/10/2026.
//   CLOSED: there is no side bar. At the top left, over the content, only
//   a glass pill "‹ (icon) Inicio" with the current section.
//   OPEN: the pill GROWS until it becomes a rounded floating panel, with a margin from the edge and a height only up to the last item. Header with the avatar, the name and the clock; items with the icon in a circle; the CURRENT item has a translucent gray pill and the item IN FOCUS a light pill with dark text (here: the highlight color, with the ink from its contrast, white on the default).
//   The content behind darkens only on the left side, without blur.
//
// Cost: closed, 3 SDF quads and 2 glyphs; open, 1 radial shadow quad (half the screen, no full-screen veil), 1 panel and ~2 quads per item.
// ===========================================================================
#include <time.h>
#include <ctype.h>

// MEASUREMENTS OF THE ORIGINAL (print of the official app in the Apple TV layout, measured by the
// coordinator at 2000 px and converted x0.96 to 1920; owner, 01/10: "very heavy", "the letter is too big";
// reopened 14/10 against the photo fotos1014/appletv-sidebar.jpg: margin, width, chip and focus go back to the measured values):
//   panel x 38, top 38, about 355 wide, radius about 40, translucent dark glass with a thin
//   rim; avatar 44, name 26 Medium, clock about 24 Regular; line icon in a translucent CIRCLE (46),
//   label 25 Regular, step 79, focus = solid WHITE pill of 74, a little LARGER (grows 3 px per side);
//   current item without focus = translucent light pill; "Streaming" 22 medium gray;
//   folder logo in a circle of 48.
#define TV_PAINEL_X     38.0f
#define TV_PAINEL_Y     38.0f
// Casa (2026-12-12): the Nuviofy side panel (`lat`) is as wide as its longest label and has
// shorter rows; the fonts do not change. Asked by the owner: 355 left a lot of empty space.
#define TV_PAINEL_W    (lat ? latLargura() : 355.0f)
#define TV_RAIO        (lat ? 32.0f : 40.0f)
#define TV_CAB_H       (lat ? 100.0f : 120.0f)    // cabecalho: avatar, nome, relogio
#define TV_LINHA_H     (lat ? 66.0f : 79.0f)
#define TV_PILULA_H    (lat ? 60.0f : 74.0f)
#define TV_PAD_X       (lat ? 12.0f : 18.0f)    // pill of the row inside the panel
#define TV_PAD_BASE     14.0f
#define TV_ICONE        28.0f
#define TV_COL_CX       32.0f    // center of the icon column, from the pill
#define TV_ROT_X        66.0f    // label x, from the pill
#define TV_LOGO         48.0f    // circulo da pasta de Streaming
#define TV_AVATAR       44.0f
#define TV_ROTULO_H     78.0f    // rotulo da secao "Streaming" (vaio maior
                                // acima: separacao clara do item de cima)
#define TV_SECAO_TRK     1.5f    // tracking do cabecalho (caixa alta)
// THE PANEL BODY HAS A FLOOR: the "Opacidade do vidro" (78%) let the titles of the Home rows
// show THROUGH the glass on the TCL (capture fotos1014/tcl-sidebar-now.png: "Continuar assistindo" under the
// labels). Without frost the floor is what guarantees legibility.
#define TV_MIOLO_MIN    0.88f
// THE CHIP: in the reference photo (appletv-sidebar.jpg) each row icon sits in a
// translucent circle, almost faded when the white focus pill takes over and
// the icon/label ink darkens.
#define TV_CHIP        (lat ? 42.0f : 46.0f)
#define TV_CHIP_REPOUSO  0.16f    // circulo claro translucido em repouso
#define TV_CHIP_FOCO     0.07f    // almost faded on the focus pill
#define TV_FOCO_CRESC    3.0f     // a pilula em foco cresce 3 px por lado
// Closed pill: lower, and with the item's text (25), not the title one.
#define TV_PIL_CIRC     46.0f
#define TV_ALTURA_MAX  (NV_TELA_H - 2.0f * TV_PAINEL_Y)
#define TV_MOLA_ROLAR   14.0f
// Springs (anim_mola2, rad/s): opening a little slower than closing, like the
// device bar; with Reduced motion it goes straight to the target.
#define TV_MOLA_ABRE    13.0f
#define TV_MOLA_FECHA   17.0f
#define TV_MOLA_PILULA  10.0f
// STREAMING HINT AND OPENING (dono, 19/10): collapsed, a quiet hint row ends
// the list under Settings; opening, the panel grows on an exponential ease-out
// and the label and services rise in one by one. Only alpha, a y offset and
// the drawn panel height move: tvLayout is final from the first frame.
#define TV_DICA_H       76.0f    // hint row: up to two lines of TXT_DET_META2
#define TV_ST_DUR       0.42f    // each row, s
#define TV_ST_PASSO     0.05f    // stagger between rows, s
#define TV_ST_DY        22.0f    // rows rise from 22 px below
#define TV_ST_ALTURA    10.0f    // panel height: e^(-10 t) approach
static float tvStT = 1e3f, tvAltura;   // s since Streaming opened/closed; drawn panel height
static int tvStAberta;
static float tvDicaY = -1.0f;          // hint row top (tvLayout), -1 = none
static float tvExpo(float t) { t = limita01(t); return t >= 1.0f ? 1.0f : 1.0f - powf(2.0f, -10.0f * t); }

// Nothing from the bar on screen and no spring moving (both versions of the bar).
static int assentado(void) {
  if (aberto) return 0;
  if (tvAtivo()) return tvAbre < 0.002f && tvAbreV == 0.0f;
  return desliza < 0.002f && expande <= 0.004f && fabsf(expandeV) < 0.05f;
}
static float latLargura(void);
static float tvRolar = 0.0f, tvRolarV = 0.0f;
#ifdef NV_TOUCH_UI
static float tvLayout(float *ys, float *yRotulo);
static int tvToqueLivre;
static void tvToqueLimpar(void) { tvToqueLivre = 0; }
static GfxRect tvToqueRegiao;
static float tvToqueEscala = 1.0f, tvToqueMaximo;
static int tvToqueRolar(const PonteiroRolagem *e) {
  if (!layout_modo_mobile()) { tvToqueLimpar(); return 0; }
  if (e->fase == PONT_ROL_INICIO) {
    if (!e->eixoY || !aberto || e->x < tvToqueRegiao.x || e->x >= tvToqueRegiao.x + tvToqueRegiao.w || e->y < tvToqueRegiao.y || e->y >= tvToqueRegiao.y + tvToqueRegiao.h) return 0;
    tvToqueLivre = 1; tvRolarV = 0.0f; buscaOk = buscaLongo = 0; return 1;
  }
  if (e->fase == PONT_ROL_MOVER || e->fase == PONT_ROL_INERCIA) {
    float antes = tvRolar, proxima = tvRolar - e->delta / tvToqueEscala;
    int expandir = proxima > tvToqueMaximo && linha < MENU_ST0 && tvPastasTotal(NULL);
    if (expandir) {
      float ys[NV_MENU_FOCOS_TV];
      linha = MENU_ST0;  // Swiping past Settings opens Streaming, like Down.
      tvToqueMaximo = fmaxf(0.0f, tvLayout(ys, NULL) - TV_ALTURA_MAX);
    }
    tvRolar = anim_clamp(proxima, 0.0f, tvToqueMaximo);
    return expandir || fabsf(tvRolar - antes) > 0.001f;
  }
  return 1;
}
#endif

static int tvDinamica(void) { return ajustes_home_layout() == HOME_LAYOUT_DINAMICA; }
static int tvAtivo(void) { return tvDinamica() || lat; }

// Order of the original: Inicio, Busca, Explorar... (the rest follows the order of the app).
static const int TV_ORDEM[MENU_N] = {
  MENU_INICIO, MENU_FILMES, MENU_SERIES, MENU_BUSCAR, MENU_EXPLORAR, MENU_GUIA, MENU_AGENDA,
  MENU_BIBLIOTECA, MENU_PERFIL, MENU_AJUSTES
};
// Casa (07/12/2026): the Nuviofy side menu follows Nuvio Arc: Scout, TV, Home, Movies,
// Series, Search, Library, Settings. Agenda and Profile stay on the top bar only.
static const int LAT_ORDEM[MENU_N] = {
  MENU_EXPLORAR, MENU_GUIA, MENU_INICIO, MENU_FILMES, MENU_SERIES, MENU_BUSCAR,
  MENU_BIBLIOTECA, MENU_AJUSTES, MENU_AGENDA, MENU_PERFIL
};
static int tvOrd(int i) { return lat ? LAT_ORDEM[i] : TV_ORDEM[i]; }
static int tvMostra(int d) { return lat ? (d != MENU_AGENDA && d != MENU_PERFIL) : mostra(d); }
static const char *tvRotulo(int d) { return menu_rotulo(d); }
// Focus in navigation order: header (switch user) and the visible items.
// STREAMING FOLDERS (home_streaming_barra): the "Streaming" row that the Dinamica layout takes out of the home. col_folder indices, in the order of the row.
static int tvPastasTotal(const int **v) {
  const int *t;
  int n = home_streaming_barra(&t);
  if (v) *v = t;
  return n > NV_MENU_ST_MAX ? NV_MENU_ST_MAX : (n < 0 ? 0 : n);
}
// Streaming stays collapsed until focus or a mobile swipe passes Settings.
static int tvPastas(const int **v) {
  int n = tvPastasTotal(v);
  return linha >= MENU_ST0 ? n : 0;
}
static int tvPastaDoFoco(int foco) {
  const int *v;
  int n = tvPastasTotal(&v), k = foco - MENU_ST0;
  return (k >= 0 && k < n) ? v[k] : -1;
}
static int tvOrdem(int *lista) {
  const int *v;
  int n = 0, i, np = tvPastas(&v);
  lista[n++] = MENU_RODAPE;
  for (i = 0; i < MENU_N; i++) if (tvMostra(tvOrd(i))) lista[n++] = tvOrd(i);
  for (i = 0; i < np; i++) lista[n++] = MENU_ST0 + i;
  return n;
}
// The panel content in its OWN coordinates (0 = top of the panel, before scrolling): `ys[foco]` is the top of each
// row (-1 = not on the bar). Returns the total height; `yRotulo` receives the top of the "Streaming" label.
static float tvLayout(float *ys, float *yRotulo) {
  const int *v;
  int i, np = tvPastas(&v);
  float y = TV_CAB_H;
  for (i = 0; i < NV_MENU_FOCOS_TV; i++) ys[i] = -1.0f;
  ys[MENU_RODAPE] = 0.0f;
  for (i = 0; i < MENU_N; i++)
    if (tvMostra(tvOrd(i))) { ys[tvOrd(i)] = y; y += TV_LINHA_H; }
  if (yRotulo) *yRotulo = -1.0f;
  if (np) {
    if (yRotulo) *yRotulo = y;
    y += TV_ROTULO_H;
    for (i = 0; i < np; i++) { ys[MENU_ST0 + i] = y; y += TV_LINHA_H; }
  }
  tvDicaY = -1.0f;
  if (!np && tvPastasTotal(NULL)) { tvDicaY = y; y += TV_DICA_H; }
  return y + TV_PAD_BASE;
}
// Height on screen: up to the last item, at most the screen minus the margins (from there
// down the bar SCROLLS, with the focus always visible).
static GfxRect tvPainel(void) {
  float ys[NV_MENU_FOCOS_TV], h = tvLayout(ys, NULL);
  GfxRect r = { TV_PAINEL_X, TV_PAINEL_Y, TV_PAINEL_W, h < TV_ALTURA_MAX ? h : TV_ALTURA_MAX };
  return r;
}

// Closed pill anchors stay fixed while its label follows text scale (#205).
#define TV_PIL_X (NV_MENU_PILULA_X / gfx_escala_txt())
#define TV_PIL_SETA (NV_MENU_PILULA_SETA / gfx_escala_txt())
// A PILULA FECHADA: "‹" + circulo + rotulo da secao atual.
static float tvPilulaLargura(void) {
  return 7.0f + TV_PIL_CIRC + 14.0f + (float)txt_largura(TXT_BODY, tvRotulo(destino)) + 24.0f;
}
static GfxRect tvPilula(void) {
  GfxRect r = { TV_PIL_X + TV_PIL_SETA, NV_MENU_PILULA_Y / gfx_escala_txt(),
                tvPilulaLargura(), NV_MENU_PILULA_H / gfx_escala_txt() };
  return r;
}

// Casa (2026-12-15): rectangle of the top bar track in REAL px, filled by topoAtualizar (that already measures the strip
// every frame, so the screens asking for it pay nothing). 0 until the first update: the screens then use the fixed band.
static float topoRetaCache[4];
// Casa (2026-12-18): when the top bar was last really drawn (alpha > 0), its left edge and the right edge of the
// profile circle, in REAL px, for Opera's clock island (menu_topo_esquerda).
static Uint32 topoVistoEm;
static float topoVistoX, topoVistoAv, topoVistoXD;
// Casa (2026-12-19): the right edge of the bar, same rules: the pill is centred again (ff5ae118a), so Opera's wide
// island opens from its corner up to here instead of jumping to the left of the pill, next to the profile circle.
int menu_topo_direita(float *xd) {
  if (!topoVistoEm || SDL_GetTicks() - topoVistoEm > 150u) return 0;
  if (xd) *xd = topoVistoXD;
  return 1;
}
int menu_topo_esquerda(float *x, float *avatarDir) {
  if (!topoVistoEm || SDL_GetTicks() - topoVistoEm > 150u) return 0;
  if (x) *x = topoVistoX;
  if (avatarDir) *avatarDir = topoVistoAv;
  return 1;
}
int menu_pilula_rect(float *x, float *y, float *w, float *h) {
  GfxRect r;
  // Casa (2026-12-15): with the top bar the "pill" of the screens is the bar itself: busca, biblioteca and perfil
  // move their content below it (y 32..92) and the screens with a title drop it, as on the Dinamica layout.
  if (ajustes_menu_topo()) {
    if (x) *x = topoRetaCache[2] > 0.0f ? topoRetaCache[0] : NV_CHROME_EDGE;
    if (w) *w = topoRetaCache[2] > 0.0f ? topoRetaCache[2] : NV_TELA_W - 2.0f * NV_CHROME_EDGE;
    if (y) *y = ajustes_home_opera() ? NV_CHROME_TOP + NV_CHROME_H * 0.5f - 37.0f : NV_CHROME_TOP;   // Casa (2026-12-18): Opera's 74 px bar
    if (h) *h = ajustes_home_opera() ? 74.0f : NV_CHROME_H;
    return 1;
  }
  if (!tvDinamica()) { if (x) *x = 0; if (y) *y = 0; if (w) *w = 0; if (h) *h = 0; return 0; }
  r = tvPilula();
  // The returned rectangle INCLUDES the arrow, which sits to the left of the pill. In pixels of the REAL
  // screen: the pill is an enlarged layer (escala.h), and whoever asks (Busca, Biblioteca, the island) converts it to its own screen.
  { float e = NV_MENU_ESCALA;
    if (x) *x = TV_PIL_X * e;
    if (y) *y = r.y * e;
    if (w) *w = (r.x + r.w - TV_PIL_X) * e;
    if (h) *h = r.h * e; }
  return 1;
}
int menu_pilula_titulo(void) { return tvDinamica() || ajustes_menu_topo(); }   // Casa (2026-12-15): the top bar names the screen too
float menu_pilula_alfa(void) {
  if (!tvDinamica()) return 0.0f;
  { float a = tvPilAlfa * (1.0f - tvAbre); return a < 0.0f ? 0.0f : a; }
}
// The header of the Apple TV bar has its own clock: open, the corner island duplicated the time
// (11:29 + 11:29 in the TCL capture).
int menu_relogio_cabe(void) { return !(aberto && tvAtivo()); }
void menu_pilula_mostrar(float alvo) {
  // Negative = disappears RIGHT AWAY, no spring: when switching to a screen with a title in the corner,
  // the pill must not stay for 300 ms over it.
  if (alvo < 0.0f) { tvPilAlvo = tvPilAlfa = 0.0f; return; }
  tvPilAlvo = alvo > 1.0f ? 1.0f : alvo;
}
static void tvRelogio(char *buf, size_t tam);
// The widest row of the side panel: header (name and clock), destinations, Streaming folders.
static float latLargura(void) {
  const ContaPerfil *p = perfis_item_ativo();
  const int *v;
  int i, np = tvPastasTotal(&v);
  char hora[12];
  float larg, w;
  static float guardada;   // a dozen measures, asked several times per frame
  // Casa (2026-12-12): measured once per opening. It used to be measured again every half second, and the
  // caller was now the update (scale 1) and now the drawing (scale of the menu): the glyphs round to
  // different widths, and the panel jumped by a few pixels while moving between the rows.
  float ant = gfx_escala();
  if (guardada > 0.0f && latMedida) return guardada;
  latMedida = 1;
  gfx_escala_sair(NV_MENU_ESCALA);
  tvRelogio(hora, sizeof hora);
  for (i = 0; hora[i]; i++) if (hora[i] >= '0' && hora[i] <= '9') hora[i] = '8';   // the widest minute
  larg = (float)txt_largura(TXT_PG_RELOGIO, p ? p->nome : "Sua conta") + 14.0f +
         (float)txt_largura(TXT_DET_META2, hora);
  for (i = 0; i < MENU_N; i++)
    if (tvMostra(tvOrd(i)) && (w = (float)txt_largura(TXT_TV_ROTULO, tvRotulo(tvOrd(i)))) > larg) larg = w;
  gfx_escala_sair(ant);
  larg = ceilf(larg) + 2.0f * TV_PAD_X + TV_ROT_X + 24.0f;
  if (np && larg < 290.0f) larg = 290.0f;   // the two-line hint and the folder names
  return guardada = larg < 220.0f ? 220.0f : larg > 355.0f ? 355.0f : larg;
}

static void tvAtualizar(float dt) {
#ifdef NV_TOUCH_UI
  if (!layout_modo_mobile()) tvToqueLimpar();
#endif
  int i;
  float alvo = aberto ? 1.0f : 0.0f;
  desliza = 0.0f; expande = 0.0f; expandeV = 0.0f;
  tvPilAlfa = anim_mola(tvPilAlfa, tvPilAlvo, dt, TV_MOLA_PILULA);
  if (!aberto && tvAbre < 0.002f && tvAbreV == 0.0f) {
    tvAbre = 0.0f; tvRolar = 0.0f; tvRolarV = 0.0f;
    tvStT = 1e3f; tvAltura = 0.0f; tvStAberta = tvPastas(NULL) > 0; return;
  }
  { int st = tvPastas(NULL) > 0;
    int pousa = anim_politica_reduzida || ajustes_animacoes_reduzidas() || gfx_efeitos_minimos();
    float h = tvPainel().h;
    if (st != tvStAberta) { tvStAberta = st; tvStT = 0.0f; }
    tvStT = pousa ? 1e3f : fminf(tvStT + dt, 1e3f);
    tvAltura = pousa || tvAltura <= 0.0f ? h : h + (tvAltura - h) * expf(-TV_ST_ALTURA * dt);
    if (fabsf(tvAltura - h) < 0.5f) tvAltura = h; }
  tvAbre = anim_mola2(&tvAbreV, tvAbre, alvo, dt, aberto ? TV_MOLA_ABRE : TV_MOLA_FECHA);
  if (!aberto && tvAbre < 0.002f) { tvAbre = 0.0f; tvAbreV = 0.0f; }
  // SCROLLING: the focused row stays fully inside the panel, with a margin of half a row
  // (the next one shows cut off, which is the warning that there is more).
  { float ys[NV_MENU_FOCOS_TV], total = tvLayout(ys, NULL), alvoR = tvRolar;
    float vis = total < TV_ALTURA_MAX ? total : TV_ALTURA_MAX;
    float y0 = (linha >= 0 && linha < NV_MENU_FOCOS_TV) ? ys[linha] : 0.0f;
    float h0 = linha == MENU_RODAPE ? TV_CAB_H : TV_LINHA_H, folga = TV_LINHA_H * 0.5f;
    if (y0 >= 0.0f) {
      if (y0 - folga < alvoR) alvoR = y0 - folga;
      if (y0 + h0 + folga > alvoR + vis) alvoR = y0 + h0 + folga - vis;
    }
    if (alvoR > total - vis) alvoR = total - vis;
    if (alvoR < 0.0f) alvoR = 0.0f;
    if (!aberto && tvAbre <= 0.002f) { tvRolar = 0.0f; tvRolarV = 0.0f; }
    else {
#ifdef NV_TOUCH_UI
      if (tvToqueLivre) tvRolar = anim_clamp(tvRolar, 0.0f, total - vis);
      else
#endif
      tvRolar = anim_mola2(&tvRolarV, tvRolar, alvoR, dt, TV_MOLA_ROLAR);
    } }
  for (i = 0; i < NV_MENU_FOCOS_TV; i++) {
    float a = (aberto && i == linha) ? 1.0f : 0.0f;
    animFoco[i] = anim_mola(animFoco[i], a, dt,
                            a > animFoco[i] ? NV_MOLA_FOCO : NV_MOLA_MENU_DESFOCO);
  }
}

// Initials as in the reference ("HR"): the first letter of the first two words of the name,
// respecting UTF-8. A one-word name: one letter.
static void tvIniciais(const char *nome, char *dst, size_t tam) {
  size_t n = 0;
  int palavras = 0;
  const char *p = nome && nome[0] ? nome : "?";
  while (*p && palavras < 2 && n + 5 < tam) {
    while (*p == ' ') p++;
    if (!*p) break;
    { size_t len = 1;
      unsigned char c = (unsigned char)*p;
      if (c >= 0xF0) len = 4; else if (c >= 0xE0) len = 3; else if (c >= 0xC0) len = 2;
      if (len == 1) dst[n++] = (char)toupper(c);
      else { size_t k; for (k = 0; k < len && p[k]; k++) dst[n++] = p[k]; } }
    palavras++;
    while (*p && *p != ' ') p++;
  }
  dst[n] = 0;
}

static void tvRelogio(char *buf, size_t tam) {
  time_t t = time(NULL);
  struct tm tmv;
#ifdef _WIN32
  localtime_s(&tmv, &t);
#else
  localtime_r(&t, &tmv);
#endif
  hora_tela(buf, tam, &tmv);
}

// THE FOCUS PILL IS A LITTLE LARGER (reference: the focused item grows over its neighbors).
// The spring overshoot goes past 1; the geometry accepts a little.
static GfxRect tvPillFoco(GfxRect p, float f) {
  if (f < 0.0f) f = 0.0f;
  if (f > 1.15f) f = 1.15f;
  return (GfxRect){ p.x - TV_FOCO_CRESC * f, p.y - TV_FOCO_CRESC * f,
                    p.w + 2.0f * TV_FOCO_CRESC * f, p.h + 2.0f * TV_FOCO_CRESC * f };
}

// THE CHIP of the row icon: translucent circle at rest, almost faded (and dark) when the
// white focus pill takes over.
static void tvChip(float cx, float cy, float foco, float alfa) {
  float c = 1.0f - limita01(foco);   // white at rest, dark on focus
  float a = anim_mistura(TV_CHIP_REPOUSO, TV_CHIP_FOCO, limita01(foco));
  gfx_cor((GfxRect){ cx - TV_CHIP * 0.5f, cy - TV_CHIP * 0.5f, TV_CHIP, TV_CHIP },
          0.5f, c, c, c, a * alfa);
}

// Row icon, no bubble behind it: white at 85% at rest, the dark ink
// on the white focus pill.
static void tvIcone(int d, float cx, float cy, float foco, float alfa) {
  float lum = foco > 0.5f ? 0.08f : 1.0f;
  icone(d, cx, cy, TV_ICONE, lum, lum, lum, alfa * (foco > 0.5f ? 1.0f : 0.85f));
}

// FOLDER circle of Streaming: its cover cropped into a circle (cover).
// With no cover yet (network), the folder color with the initial of the name.
static void tvCirculoPasta(const ColFolder *pf, float cx, float cy, float alfa) {
  GfxRect c = { cx - TV_LOGO * 0.5f, cy - TV_LOGO * 0.5f, TV_LOGO, TV_LOGO };
  const char *capa = pf ? col_capa(pf) : NULL;
  // Requested by the width of the circle (TV_LOGO=48, cap 128 by the floor), not by the single
  // 640. See tests/artemenor.c.
  GLuint tex = (capa && capa[0]) ? tex_obter_larg(capa, TV_LOGO) : 0;
  if (tex) {
    float asp = tex_aspecto(capa);
    gfx_tex_aspect_atual = asp > 0.0f ? asp : 1.0f;
    gfx_card_forcar_cover_atual = 1.0f;
    gfx_rect(c, tex, GFX_CARD, 0, 0, 0, 0.5f, 0, 0, 0, alfa);
    gfx_card_forcar_cover_atual = 0.0f;
  } else {
    float r = 0.3f, g = 0.3f, b = 0.34f;
    char ini[8];
    if (pf) col_cor(pf, &r, &g, &b);
    gfx_cor(c, 0.5f, r, g, b, alfa);
    inicialDe(pf ? pf->title : NULL, ini, sizeof ini);
    { TxtLinha l = txt_linha(TXT_CAPTION, ini, 255, 255, 255, 255);
      txt_desenhar_alpha(l, c.x + (c.w - l.w) * 0.5f, c.y + (c.h - l.h) * 0.5f, alfa); }
  }
}

static void tvAvatar(GfxRect av, float alfa) {
  const ContaPerfil *p = perfis_item_ativo();
  // As the menu avatar: by the width it is drawn at (tex_obter_larg).
  GLuint tex = (p && p->avatarUrl[0]) ? tex_obter_larg(p->avatarUrl, av.w) : 0;
  if (tex) {
    gfx_tex_aspect_atual = tex_aspecto(p->avatarUrl);
    gfx_rect(av, tex, GFX_AVATAR, 0, 0, 0, 0.5f, 0, 0, 0, alfa);
    gfx_tex_aspect_atual = 0.0f;
  } else {
    float cr, cg, cb;
    char ini[16];
    corAvatar(p ? p->corHex : NULL, &cr, &cg, &cb);
    gfx_cor(av, 0.5f, cr, cg, cb, alfa);
    tvIniciais(p ? p->nome : NULL, ini, sizeof ini);
    { TxtLinha l = txt_linha(TXT_CAPTION2, ini, 255, 255, 255, 255);
      txt_desenhar_alpha(l, av.x + (av.w - l.w) * 0.5f, av.y + (av.h - l.h) * 0.5f, alfa); }
  }
}

// Darkens ONLY the left side: vertical bands of solid color with the alpha falling in small
// steps until it vanishes at x ~ 900. Each pixel is painted ONCE and by the cheapest
// shader (GFX_COR). MEASURED on the C9 (01/10): with a radial shadow (GFX_LUZ, 1000x1080) + rim
// on the panel the open bar ran at 47-49 fps against 60 closed.
static void tvSombra(float a) {
  int i;
  float x = 0.0f;
  if (a <= 0.01f) return;
  // SOFT veil behind the panel (the original does not darken the screen): 0.22 up to the end of the panel and falling
  // to zero in about 300 px.
  // Steps of 20 px and about 0.014 of alpha: with 50 px the steps showed as vertical bands on a light sky
  // (capture on the Mac).
  float edge = TV_PAINEL_X + TV_PAINEL_W + 12.0f;
  gfx_cor((GfxRect){ 0, 0, edge, NV_TELA_H }, 0.0f, 0, 0, 0, 0.22f * a);
  x = edge;
  for (i = 1; i <= 15; i++, x += 20.0f)
    gfx_cor((GfxRect){ x, 0, 20, NV_TELA_H }, 0.0f, 0, 0, 0, 0.22f * a * (1.0f - i / 16.0f));
}

static void tvPonteiroPilula(int a, int b) {
  (void)a; (void)b;
#ifdef NV_TOUCH_UI
  if (layout_modo_mobile()) ponteiro_borda_ativar();
  else menu_abrir();
#else
  menu_abrir();
#endif
}

// The hint row: chevron in the icon column, up to two lines of secondary text.
static void tvDica(GfxRect Q, float y, float a) {
  float x = Q.x + TV_PAD_X + TV_ROT_X, larg = Q.w - TV_PAD_X * 2.0f - TV_ROT_X - 16.0f;
  float cy = y + TV_DICA_H * 0.5f, ic = TV_ICONE * 0.8f;
  float h = txt_bloco_corta(TXT_DET_META2, "Role para baixo para os streamings", 200, 202, 208, 0, 0, larg, 28.0f, 0.0f, 2);
  if (a <= 0.01f) return;
  gfx_icone((GfxRect){ Q.x + TV_PAD_X + TV_COL_CX - ic * 0.5f, cy - ic * 0.5f, ic, ic }, "aj_chevrons-down",
            .78f, .79f, .82f, a * 0.85f);
  txt_bloco_corta(TXT_DET_META2, "Role para baixo para os streamings", 200, 202, 208, x, cy - h * 0.5f, larg, 28.0f, a, 2);
}

static void tvDesenhar(void) {
  float s = tvAbre < 0.0f ? 0.0f : (tvAbre > 1.0f ? 1.0f : tvAbre);
  GfxRect P = tvPilula(), Q = tvPainel(), R;
  float qh = tvAltura > 0.0f ? tvAltura : Q.h;
  float pa = lat ? 0.0f : tvPilAlfa;   // app.c asks for the pill every frame; the side panel has none
  float A, raioPx;
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);

  // Closed and with the pill hidden (page scrolled): nothing on screen. The click
  // on the pill area still opens, like LEFT in the first column.
  if (s <= 0.001f) {
    // Pill visible: clicking it opens. Hidden, its target would cover what the screen has in the corner
    // (the Busca field); only the edge strip stays, which opens on hover, like the collapsed rail.
    if (ponteiro_ativo()) {
      if (pa > 0.5f)
        ponteiro_alvo(TV_PIL_X, P.y, P.x + P.w - TV_PIL_X, P.h,
                      NULL, tvPonteiroPilula, 0, 0);
      else
#ifdef NV_TOUCH_UI
        ponteiro_alvo(0, 0, 28.0f, NV_TELA_H,
                      layout_modo_mobile() ? NULL : tvPonteiroPilula,
                      layout_modo_mobile() ? tvPonteiroPilula : NULL, 0, 0);
#else
        ponteiro_alvo(0, 0, 28.0f, NV_TELA_H, tvPonteiroPilula, NULL, 0, 0);
#endif
    }
    if (pa <= 0.01f) return;
  }

  tvSombra(s);

  // The panel is BORN from the pill: the rectangle and the radius go from one to the other on the spring.
  R.x = anim_mistura(P.x, Q.x, s);
  R.y = anim_mistura(P.y, Q.y, s);
  R.w = anim_mistura(P.w, Q.w, s);
  R.h = anim_mistura(P.h, qh, s);
  raioPx = anim_mistura(P.h * 0.5f, TV_RAIO, s);
  A = pa + (1.0f - pa) * (s * 3.0f > 1.0f ? 1.0f : s * 3.0f);
  // Casa (2026-12-12): the side panel does NOT morph from the pill. It kept shrinking into the
  // "< Home" pill on close and left it on screen before the top bar came back. Fixed size here,
  // only a fade and a short slide from the left edge.
  if (lat) {
    Q.x -= (1.0f - s) * 36.0f;
    R = (GfxRect){ Q.x, Q.y, Q.w, qh };
    raioPx = TV_RAIO; A = s;
  }

  if (aberto) {
    ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, ponteiroFora, 0, 0);
    ponteiro_alvo(Q.x, Q.y, Q.w, Q.h, NULL, NULL, 0, 0);
#ifdef NV_TOUCH_UI
    { float ys[NV_MENU_FOCOS_TV];
      tvToqueEscala = gfx_escala();
      tvToqueRegiao = (GfxRect){Q.x * tvToqueEscala, Q.y * tvToqueEscala, Q.w * tvToqueEscala, Q.h * tvToqueEscala};
      tvToqueMaximo = fmaxf(0.0f, tvLayout(ys, NULL) - Q.h);
      ponteiro_rolagem(tvToqueRolar);
    }
#endif
  }

  // Keep the polished Apple TV shape and focus. THE MATERIAL IS ALWAYS
  // GLASS (fotos1014/appletv-sidebar.jpg): this layout mimics the tvOS
  // sidebar, and the reference panel is translucent tinted glass regardless
  // of the global "Interface de vidro" switch; gfx_vidro_folha still honors
  // the Opacity/Frost/effect settings internally.
  // The shared material at TV_MIOLO_MIN (88 % at the default "Opacity"): at
  // 78 % the Home row titles read through the panel (TCL print). It follows
  // the slider like every other glass surface.
  gfx_vidro_camada = 1;   // frost over page glass too (detail pills, tabs, cards)
  // Casa (2026-12-11): the owner wants the Nuviofy side panel see-through; the hero and the
  // trailer behind stay visible, the labels keep their own dark chip for legibility.
  // Casa (2026-12-12): one material for the whole life of the panel. The frost turned off as soon
  // as the panel touched the trailer's hole, so the opening jumped from blurred to sharp and the
  // row titles read through the labels. Chosen when the opening starts and kept until it closes.
  { static float sAntes;
    static int modo = 2;
    if (sAntes < 0.02f) modo = gfx_vidro_ha_video(tvPainel()) ? 1 : 2;
    sAntes = s;
    gfx_vidro_liso = lat ? modo : 0; }
  gfx_vidro_material(R, raioPx / R.h, lat ? 0.84f : TV_MIOLO_MIN, A);
  gfx_vidro_liso = gfx_vidro_camada = 0;
  gfx_vidro_matiz(R, raioPx / R.h, A);

  // Content of the closed pill: disappears at the start of the opening.
  { float ap = A * (1.0f - s * 3.0f);
    if (ap > 0.01f) {
      // The "‹" arrow floats over the art: a 1 px dark shadow
      // keeps it legible when the background is light (sky, snow).
      TxtLinha seta = txt_linha(TXT_HEADLINE, "\xE2\x80\xB9", 245, 245, 248, 255);
      TxtLinha sombra = txt_linha(TXT_HEADLINE, "\xE2\x80\xB9", 0, 0, 0, 255);
      float cy = P.y + P.h * 0.5f;
      float sx = TV_PIL_X + (TV_PIL_SETA - seta.w) * 0.5f - 3.0f;
      float sy = cy - seta.h * 0.5f - 2.0f;
      txt_desenhar_alpha(sombra, sx + 1.0f, sy + 2.0f, ap * 0.35f);
      txt_desenhar_alpha(seta, sx, sy, ap * 0.90f);
      { GfxRect c = { P.x + 7.0f, cy - TV_PIL_CIRC * 0.5f, TV_PIL_CIRC, TV_PIL_CIRC };
        gfx_cor(c, 0.5f, 1.0f, 1.0f, 1.0f, 0.22f * ap);
        icone(destino, c.x + TV_PIL_CIRC * 0.5f, cy, 24.0f, 0.97f, 0.97f, 0.98f, ap); }
      { TxtLinha l = txt_linha(TXT_BODY, tvRotulo(destino), 245, 245, 248, 255);
        txt_desenhar_alpha(l, P.x + 7.0f + TV_PIL_CIRC + 14.0f, cy - l.h * 0.5f, ap); }
    } }

  // Content of the open panel, attached to the rectangle that grows and offset by the scroll (tvRolar). A row outside the panel does not draw and does not become a target.
  { float ac = lat ? s : (s - 0.22f) / 0.70f;
    float ys[NV_MENU_FOCOS_TV], yRot, f, topo;
    const int *pastas;
    int i, np = tvPastas(&pastas);
    // Focus: a solid WHITE pill a little larger, text and icon dark
    // (as in the original; the photo shows bluish white, not gray).
    const float FR = 0.97f, FG = 0.97f, FB = 1.00f;
    const int TINTA_FOCO = 22;
    if (ac <= 0.01f) return;
    if (ac > 1.0f) ac = 1.0f;
    tvLayout(ys, &yRot);
    topo = Q.y - tvRolar;
    gfx_recorte(R.x, R.y, R.w, R.h);

    // Cabecalho: avatar 44, nome 26 Medium, relogio 23 Regular cinza claro.
    // Focavel: e o "trocar de usuario".
    { float cyCab = topo + (lat ? 46.0f : 50.0f);
      int emFoco, c, cRel;
      const ContaPerfil *p = perfis_item_ativo();
      char hora[12];
      GfxRect av = { Q.x + TV_PAD_X + TV_COL_CX - TV_AVATAR * 0.5f, cyCab - TV_AVATAR * 0.5f,
                     TV_AVATAR, TV_AVATAR };
      TxtLinha rel, nome;
      f = animFoco[MENU_RODAPE];
      if (f > 0.01f) {
        GfxRect pill = { Q.x + TV_PAD_X, cyCab - TV_PILULA_H * 0.5f, Q.w - TV_PAD_X * 2.0f, TV_PILULA_H };
        gfx_cor(tvPillFoco(pill, f), 0.5f, FR, FG, FB, f * ac);
        gfx_vidro_foco_visto(tvPillFoco(pill, f), 0.5f, f * ac);   // Casa (2026-12-19): OK press pulse
      }
      emFoco = f > 0.5f;
      c = emFoco ? TINTA_FOCO : 240;
      cRel = emFoco ? 70 : 200;
      tvAvatar(av, ac);
      tvRelogio(hora, sizeof hora);
      rel = txt_linha(TXT_DET_META2, hora, cRel, cRel, cRel, 255);
      nome = txt_linha_corta(TXT_PG_RELOGIO, p ? p->nome : "Sua conta", c, c, c, 255,
                             Q.x + Q.w - 24.0f - txt_largura_fixa(TXT_DET_META2, hora) - 16.0f - (Q.x + TV_PAD_X + TV_ROT_X));
      txt_desenhar_alpha(nome, Q.x + TV_PAD_X + TV_ROT_X, cyCab - nome.h * 0.5f, ac);
      txt_desenhar_alpha(rel, Q.x + Q.w - 24.0f - rel.w, cyCab - rel.h * 0.5f, ac);
      if (aberto && ponteiro_ativo() && cyCab - TV_PILULA_H * 0.5f >= Q.y - 1.0f)
        ponteiro_alvo(Q.x, cyCab - TV_PILULA_H * 0.5f, Q.w, TV_PILULA_H, ponteiroLinha, NULL, MENU_RODAPE, 0); }

    // Label of the Streaming section, more prominent (owner, 14/10): a body above the label,
    // Bold, in UPPERCASE with tracking, the tvOS section style, and more space above
    // (TV_ROTULO_H) to separate it from Ajustes.
    if (np && yRot >= 0.0f) {
      float e = tvStAberta ? tvExpo((tvStT - TV_ST_PASSO) / TV_ST_DUR) : 1.0f;
      TxtLinha l = txt_linha(TXT_TV_SECAO, "STREAMING", 235, 237, 243, 255);
      // The hint hands over to the label: it fades where the label rises.
      if (tvStT < TV_ST_DUR) tvDica(Q, topo + yRot, ac * (1.0f - tvExpo(tvStT / 0.10f)));
      txt_tracking(TXT_TV_SECAO, "STREAMING", 235, 237, 243,
                   Q.x + TV_PAD_X + TV_COL_CX - TV_ICONE * 0.5f,
                   topo + yRot + TV_ROTULO_H - l.h - 6.0f + TV_ST_DY * (1.0f - e), ac * e, TV_SECAO_TRK);
    }
    if (tvDicaY >= 0.0f) {
      float e = tvExpo(tvStT / TV_ST_DUR);
      tvDica(Q, topo + tvDicaY + TV_ST_DY * 0.5f * (1.0f - e), ac * e);
    }

    for (i = 0; i < MENU_N + np; i++) {
      int d = i < MENU_N ? tvOrd(i) : MENU_ST0 + (i - MENU_N);
      int atual = (d == destino);
      float y, cy, ac0 = ac;
      GfxRect pill;
      if (ys[d] < 0.0f) continue;
      y = topo + ys[d];
      if (y + TV_LINHA_H < Q.y || y > Q.y + Q.h) continue;
      cy = y + TV_LINHA_H * 0.5f;
      if (d >= MENU_ST0 && tvStAberta) {   // staggered rise, label first
        float e = tvExpo((tvStT - (d - MENU_ST0 + 2) * TV_ST_PASSO) / TV_ST_DUR);
        cy += TV_ST_DY * (1.0f - e); ac = ac0 * e;
      }
      pill = (GfxRect){ Q.x + TV_PAD_X, cy - TV_PILULA_H * 0.5f, Q.w - TV_PAD_X * 2.0f, TV_PILULA_H };
      f = animFoco[d];
      // CURRENT without focus: translucent light pill, subtle (the gray "bar" of the photo), no heavy pill.
      if (atual && f < 0.99f) gfx_cor(pill, 0.5f, 1.0f, 1.0f, 1.0f, 0.12f * (1.0f - f) * ac);
      if (f > 0.01f) {
        gfx_cor(tvPillFoco(pill, f), 0.5f, FR, FG, FB, f * ac);
        gfx_vidro_foco_visto(tvPillFoco(pill, f), 0.5f, f * ac);   // Casa (2026-12-19): OK press pulse
      }
      { int emFoco = f > 0.5f;
        int c = emFoco ? TINTA_FOCO : 235;
        const char *rot;
        float ccx = pill.x + TV_COL_CX;
        if (d < MENU_ST0) {
          tvChip(ccx, cy, f, ac);
          tvIcone(d, ccx, cy, f, ac);
          rot = tvRotulo(d);
        } else {
          const ColFolder *pf = col_folder(pastas[d - MENU_ST0]);
          tvCirculoPasta(pf, ccx, cy, ac);
          rot = pf ? pf->title : "";
        }
        { TxtLinha l = txt_linha_corta(TXT_TV_ROTULO, rot, c, c, c, 255,
                                       pill.w - TV_ROT_X - 16.0f);
          txt_desenhar_alpha(l, pill.x + TV_ROT_X, cy - l.h * 0.5f, ac); } }
      ac = ac0;
      if (aberto && ponteiro_ativo() && y >= Q.y - 1.0f && y + TV_LINHA_H <= Q.y + Q.h + 1.0f)
        ponteiro_alvo(Q.x, y, Q.w, TV_LINHA_H, ponteiroLinha, NULL, d, 0);
    }
    gfx_sem_recorte();
  }
}


// ===========================================================================
// TOP BAR (#461, ajustes_menu_topo; Moderna and Padrao layouts): the tab strip of
// PlxNative (rust-modules/ui/src/widgets.rs, draw_tab_row,
// TabStrip, Capsule; GPL-3.0-or-later, (c) 2026 Gleb Linnik and contributors,
// commit 9d2777fe; see docs/CREDITS.md). The PROFILE is a standalone circle in the left corner,
// the glass TRACK sits in the center embracing the pills (text label; Busca is a square pill
// with only the icon, at the right end), and the clock island, in the right corner, shares the same
// center line with both. Closed it only appears on the HOME with the focus on the highlight
// (home_topo_fracao, via menu_pilula_mostrar): on other screens the corner belongs to their title and the bar opens over it. With no fixed rail the content uses the full width.
// ===========================================================================
// Their measurements (screen of 1920, ours) at 0.9: their body label is 28 and ours
// TXT_BODY 25. TK takes px of the REAL screen to the bar's screen.
#define TK(v)          ((v) / NV_MENU_ESCALA)
#define TP(v)          TK((v) * 0.9f)
// A27: the track, the avatar chip and the clock island are one 60 px line
// (NV_CHROME_*), the tab capsules 48 inside a 6 px inset, pad 22, gap 2.
#define TOPO_X         TK(NV_CHROME_EDGE)
// Casa (2026-12-18): Opera's bar is Debrid Stream's 74 px line (profile circle and track), kept on the clock's
// centre line (62) so the clock island stays aligned with it.
#define TOPO_CHROME_H  (ajustes_home_opera() ? 74.0f : NV_CHROME_H)
#define TOPO_CY        TK(NV_CHROME_TOP + NV_CHROME_H * 0.5f)   // center line of the island
#define TOPO_PILULA_H  TK(TOPO_CHROME_H - 2.0f * NV_CHROME_INSET)
#define TOPO_PAD       TK(22.0f)    // on each side of the label
#define TOPO_VAO       TK(2.0f)     // entre duas pilulas
#define TOPO_TRILHA    TK(NV_CHROME_INSET)   // trilha -> pilula, igual nos 4 lados
#define TOPO_ICONE     TK(26.0f)    // a pilula da Busca e quadrada
#define TOPO_H         (TOPO_PILULA_H + 2.0f * TOPO_TRILHA)
#define TOPO_Y         (TOPO_CY - TOPO_H * 0.5f)
// Without space up to the clock island, it tightens the gap first, then the breathing room;
// only below both minimums would the label be cut off.
#define TOPO_VAO_MIN   TOPO_VAO
#define TOPO_PAD_MIN   TP(10.0f)
#define TOPO_TXT       TXT_BODY     // the body of the rail labels
#define TOPO_RELOGIO   ((NV_ILHA_MARGEM_D * gfx_escala_ui_base() + ilha_relogio_largura() + 16.0f) / NV_MENU_ESCALA)

// THE CAPSULES TRAVEL between the pills (their Capsule::step): a critically damped spring on the left
// edge AND on the width (a wide pill becomes narrow without jumping) and another on the alpha, which is how it enters and leaves the row. The SELECTION one marks the page (destination), the FOCUS one follows the control. Stiffness 240
// (K_TAB_CAP = K_TAB_SCROLL) and 300 (K_APPEAR); their spring is w = sqrt(k).
// Below CAP_LAND_A it is not on screen, so it LANDS on the new pill instead of crossing the row. Reduced motion: always lands.
#define TOPO_K_CAP     15.4919f     // sqrt(240)
#define TOPO_K_CAP_A   17.3205f     // sqrt(300)
#define TOPO_POUSA_A   0.02f
typedef struct { float x, vx, w, vw, a, va; int em; } TopoCapsula;
static TopoCapsula topoSel = { .em = -1 }, topoFoc = { .em = -1 };

// Items of the pill, from left to right: the destinations in enum order, and Busca last. The profile is not included: it is the standalone circle.
// Casa (07/12/2026): the Nuviofy layout shows only Home, Movies, Series and Search (text
// pills), plus Settings as a gear icon, since without it there is no way back into the
// settings. The other destinations stay reachable from inside the app.
static int topoLista(int *ordem) {
  int n = 0, i;
  if (ajustes_home_opera()) {
    // Casa (2026-12-18): Opera, Debrid Stream's pill: search first, then the destinations, Settings as a gear
    // (the only way back to the settings). TV stays: the live channels have no other door.
    // Discover (Scout) too, after Home: it is reachable from nowhere else (review of 2026-12-18).
    static const int OPE[] = { MENU_BUSCAR, MENU_INICIO, MENU_EXPLORAR, MENU_FILMES, MENU_SERIES, MENU_GUIA, MENU_BIBLIOTECA, MENU_AJUSTES };
    for (i = 0; i < (int)(sizeof OPE / sizeof OPE[0]); i++) if (mostra(OPE[i])) ordem[n++] = OPE[i];
    return n;
  }
  if (ajustes_home_nuviofy()) {
    // Casa (2026-12-11): Discover (the Scout page) joins the top bar, right after Home.
    // Casa (2026-12-12): and so does TV, which from the top of the home could not be reached at all.
    static const int NUV[] = { MENU_INICIO, MENU_EXPLORAR, MENU_GUIA, MENU_FILMES, MENU_SERIES, MENU_BUSCAR, MENU_AJUSTES };
    for (i = 0; i < (int)(sizeof NUV / sizeof NUV[0]); i++) if (mostra(NUV[i])) ordem[n++] = NUV[i];
    return n;
  }
  for (i = 0; i < MENU_N; i++) if (i != MENU_BUSCAR && mostra(i)) ordem[n++] = i;
  if (mostra(MENU_BUSCAR)) ordem[n++] = MENU_BUSCAR;
  return n;
}
// The Search pill is a square icon, except in the Nuviofy layout, where it is a word and
// Settings is the only icon.
static int topoBuscaIcone(int i) {
  if (ajustes_home_opera()) return i == MENU_AJUSTES || i == MENU_BUSCAR;   // Casa (2026-12-18): Opera, two icons
  return ajustes_home_nuviofy() ? i == MENU_AJUSTES : i == MENU_BUSCAR;
}

static int topoIndice(const int *ordem, int n, int id) {
  int k;
  for (k = 0; k < n; k++) if (ordem[k] == id) return k;
  return -1;
}

// LEFT/RIGHT: the profile circle is the first in the row, the pill comes after.
static void topoMover(int dir) {
  int ordem[NV_MENU_FOCOS + 1], n = 0, k, p = 0;
  if (!ajustes_home_nuviofy() || ajustes_home_opera()) ordem[n++] = MENU_RODAPE;   // Nuviofy has no profile circle; Opera has it (Casa 2026-12-18)
  n += topoLista(ordem + n);
  for (k = 0; k < n; k++) if (ordem[k] == linha) p = k;
  p += dir;
  if (p >= 0 && p < n) linha = ordem[p];
}


static const char *topoRotulo(int i) {
  // "Perfil e Stats" does not fit in the top pill in pt-BR; on the bar only "Perfil" is used.
  return i == MENU_PERFIL ? i18n("Perfil") : menu_rotulo(i);   // Casa (2026-12-11): Nuviofy names
}

// The measured strip: pill widths (label + 2 x breathing room; Busca square), the gap between them and the width of the pill area (without the track), all in px of the bar's screen. Their tab_metrics_from + tab_content_w, with the tightening in place of scrolling: our strip never scrolls.
typedef struct { int n, ordem[NV_MENU_FOCOS], cortado; float ws[NV_MENU_FOCOS], vao, pad, rotMax, larg; } TopoTira;

static void topoMedir(TopoTira *t) {
  int k, nl = 0, ni = 0;
  float txt = 0.0f, disp, fixo;
  // Casa (2026-12-12): always at the menu's own scale. The update measured at scale 1 and the drawing at
  // the menu's, so the capsule never sat exactly on its pill (same bug as the side panel's width).
  float ant = gfx_escala();
  gfx_escala_sair(NV_MENU_ESCALA);
  t->n = topoLista(t->ordem);
  for (k = 0; k < t->n; k++) {
    if (topoBuscaIcone(t->ordem[k])) ni++;
    else { txt += (float)txt_largura(TOPO_TXT, topoRotulo(t->ordem[k])); nl++; }
  }
  disp = NV_TELA_W - 2.0f * TOPO_RELOGIO - 2.0f * TOPO_TRILHA;
  fixo = txt + ni * TOPO_PILULA_H;
  t->vao = TOPO_VAO; t->pad = TOPO_PAD; t->rotMax = 1e6f; t->cortado = 0;
  if (t->n > 1 && fixo + 2.0f * nl * t->pad + (t->n - 1) * t->vao > disp)
    t->vao = fmaxf(TOPO_VAO_MIN, (disp - fixo - 2.0f * nl * t->pad) / (t->n - 1));
  if (nl && fixo + 2.0f * nl * t->pad + (t->n - 1) * t->vao > disp)
    t->pad = fmaxf(TOPO_PAD_MIN, (disp - fixo - (t->n - 1) * t->vao) / (2.0f * nl));
  if (nl && fixo + 2.0f * nl * t->pad + (t->n - 1) * t->vao > disp) {
    t->rotMax = (disp - ni * TOPO_PILULA_H - (t->n - 1) * t->vao - 2.0f * nl * t->pad) / nl;
    t->cortado = 1;
  }
  t->larg = t->n > 1 ? (t->n - 1) * t->vao : 0.0f;
  for (k = 0; k < t->n; k++) {
    t->ws[k] = topoBuscaIcone(t->ordem[k]) ? TOPO_PILULA_H
             : 2.0f * t->pad + txt_linha_corta(TOPO_TXT, topoRotulo(t->ordem[k]), 255, 255, 255, 255, t->rotMax).w;
    t->larg += t->ws[k];
  }
  gfx_escala_sair(ant);
}

// Left edge of the strip: centred on the screen, Nuviofy included (owner 07/12/2026:
// "in mezzo come faceva Nuvio RS").
static float topoX0(const TopoTira *t) {
  // Casa (2026-12-18): Opera kept the pill at the top right, just left of the clock, as Debrid Stream; the owner wants it
  // centred like every other home, so Opera now uses the same centre. The island still opens left of the pill
  // when it is wide (ilha.c, operaEspaco), in the room between the profile circle and the pill.
  return floorf((NV_TELA_W - t->larg) * 0.5f);
}

// x of pill k in the strip (0 = start of it): their tab_pill_x.
static float topoPilulaX(const TopoTira *t, int k) {
  float x = 0.0f;
  int i;
  for (i = 0; i < k && i < t->n; i++) x += t->ws[i] + t->vao;
  return x;
}

static void topoCapsulaPasso(TopoCapsula *c, const TopoTira *t, int k, int pousa, float dt) {
  if (k >= 0) {
    float x = topoPilulaX(t, k), w = t->ws[k];
    if (pousa || c->em < 0 || c->a < TOPO_POUSA_A) { c->x = x; c->w = w; c->vx = c->vw = 0.0f; }
    c->em = k;
    c->x = anim_mola2(&c->vx, c->x, x, dt, TOPO_K_CAP);
    c->w = anim_mola2(&c->vw, c->w, w, dt, TOPO_K_CAP);
    c->a = anim_mola2(&c->va, c->a, 1.0f, dt, TOPO_K_CAP_A);
  } else {
    // Nothing to mark: HOLD the position and fade, so that leaving and coming back to the same
    // pill is a fade and not a round trip.
    c->em = -1;
    c->a = anim_mola2(&c->va, c->a, 0.0f, dt, TOPO_K_CAP_A);
  }
}

// How much of the pill (x, w) the capsule covers, 0..1 (their cap_cover): the ONLY rule for where the label ink comes from, so it never disagrees with the background sliding under it.
static float topoCobre(float px, float pw, const TopoCapsula *c) {
  float lo, hi;
  if (pw <= 0.0f) return 0.0f;
  lo = fmaxf(px, c->x);
  hi = fminf(px + pw, c->x + c->w);
  return limita01((hi - lo) / pw);
}

static void topoAtualizar(float dt) {
  TopoTira t;
  int pousa = anim_politica_reduzida || ajustes_animacoes_reduzidas();
  tvPilAlfa = anim_mola(tvPilAlfa, tvPilAlvo, dt, TV_MOLA_PILULA);
  topoMedir(&t);
  { float e = NV_MENU_ESCALA;   // Casa (2026-12-15): track rectangle for menu_pilula_rect
    topoRetaCache[0] = (topoX0(&t) - TOPO_TRILHA) * e; topoRetaCache[2] = (t.larg + 2.0f * TOPO_TRILHA) * e; }
  topoCapsulaPasso(&topoSel, &t, topoIndice(t.ordem, t.n, destino), pousa, dt);
  topoCapsulaPasso(&topoFoc, &t, aberto ? topoIndice(t.ordem, t.n, linha) : -1, pousa, dt);
}

void menu_topo_geo(MenuTopoGeo *o) {
  TopoTira t;
  float e = NV_MENU_ESCALA, x0;
  int k;
  topoMedir(&t);
  memset(o, 0, sizeof *o);
  x0 = topoX0(&t);
  o->n = t.n; o->cortado = t.cortado;
  o->y = (TOPO_CY - TOPO_PILULA_H * 0.5f) * e; o->h = TOPO_PILULA_H * e;
  for (k = 0; k < t.n && k < MENU_TOPO_MAX; k++) {
    o->x[k] = (x0 + topoPilulaX(&t, k)) * e; o->w[k] = t.ws[k] * e;
    o->busca[k] = topoBuscaIcone(t.ordem[k]);
    o->foco[k] = topoFoc.a * topoCobre(topoPilulaX(&t, k), t.ws[k], &topoFoc);
  }
  o->trilha[0] = (x0 - TOPO_TRILHA) * e; o->trilha[1] = TOPO_Y * e;
  o->trilha[2] = (t.larg + 2.0f * TOPO_TRILHA) * e; o->trilha[3] = TOPO_H * e;
  o->avatar[0] = TOPO_X * e; o->avatar[1] = TOPO_Y * e; o->avatar[2] = o->avatar[3] = TOPO_H * e;
  o->sel[0] = (x0 + topoSel.x) * e; o->sel[1] = topoSel.w * e; o->sel[2] = limita01(topoSel.a);
  o->foc[0] = (x0 + topoFoc.x) * e; o->foc[1] = topoFoc.w * e; o->foc[2] = limita01(topoFoc.a);
}

// One capsule (A27): the selection one is only a fill of #F3F2EF at 18%, with no rim, blur or shadow; the focus one, #F3F2EF opaque, is the exception to the material.
static void topoCapsula(const TopoCapsula *c, float x0, float y, int foco, float a) {
  GfxRect r = { x0 + c->x, y, c->w, TOPO_PILULA_H };
  float ca = limita01(c->a) * a;
  if (ca <= 0.004f || c->w <= 0.5f) return;
  // Casa (2026-12-18): with glass on, both capsules are Liquid Glass: the focus a light lens (no halo: the bar
  // clips it) and the selection the quiet white step with a faint ring. The ink stays light (topoDesenhar).
  // Casa (2026-12-19): the focus capsule is the solid #F3F2EF one again, with dark ink (approved preview); with glass
  // the selection keeps the quiet glass step.
  if (ajustes_vidro() && !foco) {
    gfx_vidro_botao_sel(r, 0.5f, 1.0f, ca);
    return;
  }
  gfx_cor(r, 0.5f, 0xf3 / 255.0f, 0xf2 / 255.0f, 0xef / 255.0f, (foco ? 1.0f : .18f) * ca);
  if (foco) gfx_vidro_foco_visto(r, 0.5f, ca);   // Casa (2026-12-19): OK press pulse
}

static void topoDesenhar(void) {
  TopoTira t;
  int k;
  float a, x0, y, fAv;
  int focos = aberto || desliza >= 0.002f || expande > 0.004f;
  MenuGeo g = { 0 }, gAv = { 0 };
  topoMedir(&t);
  x0 = topoX0(&t);   // compact and centered on the screen
  y = TOPO_CY - TOPO_PILULA_H * 0.5f;
  g.x = x0 - TOPO_TRILHA; g.y = TOPO_Y; g.w = t.larg + 2.0f * TOPO_TRILHA; g.h = TOPO_H; g.raio = TOPO_H * 0.5f;
  gAv.x = TOPO_X; gAv.y = TOPO_Y; gAv.w = gAv.h = TOPO_H; gAv.raio = TOPO_H * 0.5f;
  // Closed, the opacity the screen asked for applies (0 outside the home); when opening it is born on the veil ramp,
  // and when closing it goes back there.
  a = fmaxf(tvPilAlfa, anim_suave(desliza));
  if (a > 0.01f) {   // Casa (2026-12-18): see menu_topo_esquerda
    topoVistoEm = SDL_GetTicks();
    topoVistoX = (x0 - TOPO_TRILHA) * NV_MENU_ESCALA;
    topoVistoAv = (TOPO_X + TOPO_H) * NV_MENU_ESCALA;
    topoVistoXD = (g.x + g.w) * NV_MENU_ESCALA;   // Casa (2026-12-19): see menu_topo_direita
  }
  if (a <= 0.01f) {
    // Hidden: a strip on the top edge opens on hover, like the collapsed rail.
    if (ponteiro_ativo()) ponteiro_alvo(0, 0, NV_TELA_W, MK(20.0f), ponteiroLinha, NULL, destino, 0);
    return;
  }
  // The veil comes down from the top: a DARK light centered above the bar, dying in the middle of the screen.
  if (desliza > 0.002f)
    gfx_luz_canto((GfxRect){ 0, 0, NV_TELA_W, 760.0f }, 0.0f, g.x + g.w * 0.5f, -700.0f, 1400.0f,
                  0, 0, 0, NV_MENU_VEU * desliza);
  if (aberto) {
    ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, ponteiroFora, 0, 0);
    ponteiro_alvo(g.x, g.y, g.w, g.h, NULL, NULL, 0, 0);
  }
  desenhaMaterial(&g, a);
  if (!ajustes_home_nuviofy() || ajustes_home_opera()) {   // Casa (07/12/2026): Nuviofy has no profile circle; Opera has it, top left (2026-12-18)
    desenhaMaterial(&gAv, a);
    // The profile: the avatar is the size of a pill, inside its track circle
    // (CHIP_D = TAB_PILL_H); on focus it gets the light ring.
    fAv = focos ? animFoco[MENU_RODAPE] : 0.0f;
    tvAvatar((GfxRect){ gAv.x + TOPO_TRILHA, gAv.y + TOPO_TRILHA, TOPO_PILULA_H, TOPO_PILULA_H }, a);
    if (fAv > 0.01f) gfx_vidro_borda((GfxRect){ gAv.x, gAv.y, gAv.w, gAv.h }, 0.5f, .75f * fAv * a);
    if (ponteiro_ativo() && a > 0.5f) ponteiro_alvo(gAv.x, gAv.y, gAv.w, gAv.h, ponteiroLinha, NULL, MENU_RODAPE, 0);
  }
  gfx_recorte(g.x, g.y, g.w, g.h);
  // As capsulas por BAIXO dos rotulos: selecao, e o foco por cima dela.
  topoCapsula(&topoSel, x0, y, 0, a);
  if (focos) topoCapsula(&topoFoc, x0, y, 1, a);
  for (k = 0; k < t.n; k++) {
    GfxRect r = { x0 + topoPilulaX(&t, k), y, t.ws[k], TOPO_PILULA_H };
    int i = t.ordem[k];
    float px = topoPilulaX(&t, k), fm, sm, tr, tg, tb, ta;
    // A27 ink: #F3F2EF at .74 idle (.80 on the opaque fallback) -> 1.0 as the
    // selection arrives, then #121316 as the focus capsule covers the pill.
    fm = focos ? limita01(topoFoc.a) * topoCobre(px, t.ws[k], &topoFoc) : 0.0f;
    sm = limita01(topoSel.a) * topoCobre(px, t.ws[k], &topoSel);
    // Casa (2026-12-19): the focus capsule is solid again with glass too, so the ink goes dark as before 18/12.
    tr = anim_mistura(0xf3, 0x12, fm) / 255.0f;
    tg = anim_mistura(0xf2, 0x13, fm) / 255.0f;
    tb = anim_mistura(0xef, 0x16, fm) / 255.0f;
    ta = a * anim_mistura(ajustes_vidro() && !gfx_efeitos_minimos() ? .74f : .80f, 1.0f, fmaxf(sm, fm));
    if (ponteiro_ativo() && a > 0.5f) ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroLinha, NULL, i, 0);
    if (topoBuscaIcone(i)) iconeTraco(i, r.x + r.w * 0.5f, y + TOPO_PILULA_H * 0.5f, TOPO_ICONE, tr, tg, tb, ta);
    else {
      TxtLinha l = txt_linha_corta(TOPO_TXT, topoRotulo(i), 255, 255, 255, 255, t.rotMax);
      txt_desenhar_tom(l, r.x + (r.w - l.w) * 0.5f, y + (TOPO_PILULA_H - l.h) * 0.5f, tr, tg, tb, ta);
    }
  }
  gfx_sem_recorte();
}
