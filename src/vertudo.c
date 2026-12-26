#include "imdbnota.h"
#include "vertudo_pag.h"
#include "vertudo.h"
#include "marcastream.h"
#include "posterprov.h"
#include "idioma.h"
#include "badges.h"
#include "descoberta.h"
#include "catalogo.h"
#include "gfx.h"
#include "text.h"
#include "sinopse.h"
#include "tex_cache.h"
#include "perfiltv.h"
#include "layout.h"
#include "anim.h"
#include "revela.h"
#include "ajustes.h"
#include "diretor.h"
#include "addons.h"
#include "nuvem.h"
#include "fundo.h"
#include "focoprof.h"
#include "corviva.h"
#include "ctxlista.h"
#include "vistocont.h"
#include "cwordem.h"
#include "progresso.h"
#include <time.h>
#include "ctxmenu.h"
#include "ponteiro.h"
#include "rolagemtoque.h"
#include "telefoneui.h"
#include "escala.h"
#include "anos.h"
#include "salvos.h"
#include "dados.h"
#include "home.h"
#include "fileiras.h"
#include "perfisessao.h"
#include <pthread.h>
#ifdef NV_TOUCH_UI
#include "perfis.h"
#include <limits.h>
#endif
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <unistd.h>
#include <math.h>

// MEASUREMENTS from the web (catalogSeeAllScreen, .seeall-card): poster 248 wide and radius 12. At 1920, 5 columns fit with the screen gutter on both sides.
// #359: with the Moderna's fixed rail the x0 goes to ~218 and the 5th column ran ~42 px under the right panel. How many columns fit now comes out of vtColunas (x0 from ajustes_conteudo_x to the panel); collapsed and Padrao keep 5, as before.
static int vtColunas(void);
static float vtCardLargura(void);
static float vtCardAltura(void);
#define VT_COLS      vtColunas()
#define VT_COLS_MAX  5
#define VT_CARD_BASE_W (248.0f / gfx_escala_txt())
#define VT_CARD_W   vtCardLargura()
#define VT_CARD_H   vtCardAltura()
// .seeall-grid had 16; on the TV the owner asked for more air between the posters (13/10).
#define VT_GAP_X    (vtTelefone() ? 16.0f : 28.0f / gfx_escala_txt())
#define VT_GAP_Y    (20.0f + 40.0f)       // gap + a linha de titulo sob o cartaz
// GRID on the TV: no name under the poster (the panel already says it all), only the gap.
#define VT_GRADE_GAP_Y (vtTelefone() ? VT_GAP_Y : 44.0f)
#define VT_TOPO    (collection ? 332.0f : 244.0f)
// USABLE GRID WIDTH: the usual 5 columns (5 x 248 + 4 x 16). Every display fits in it, and the detail panel on the right is never encroached upon.
#define VT_CW      vtLarguraUtil()
// The filmography line (display "Linha do tempo"): landscape card of 236.
#define VT_LINHA_H 236.0f
#define VT_TL_GAP  28.0f   // gap between the cards of the line = that of the selector at the 1st (253+52 -> 332)

// DETAIL PANEL, on the right. Measurements from the web (.seeall-detail), which anchor it explicitly to the real 1920x1080 screen: top 170, width 336. The right margin is that of the clock island (14/10, "margem componente solto"): the panel ends on the same vertical line as it, not 40 px before.
//
// FIXED and not scrolling along: the CSS itself records that `position: sticky` does not exist in the TV's Chromium 53, and that without `fixed` the panel vanished as soon as the owner scrolled down. There is no flow here at all: it simply does not receive scrollY.
#define VT_PAN_W   336.0f
#define VT_PAN_X   (NV_TELA_W - NV_ILHA_MARGEM_D - VT_PAN_W)
#define VT_PAN_VAO  24.0f   // vao minimo entre a ultima coluna e o painel
#define VT_PAN_Y   VT_TOPO
#define VT_PAN_ART_H (330.0f / gfx_escala_txt())
#define VT_PAN_ART_W (220.0f / gfx_escala_txt())
static int   aberta, foco, pedAbrir = -1;
static float anim, scrollY, velY;
#ifdef NV_TOUCH_UI
static int toqueLivre;
static ToqueRolagem toqueAbas;
static int toqueNasAbas;
#endif
static char  titulo[96];
static const ColFolder *collection;
static void vitCancelar(void);
static void vitManualLiberarSlot(void);
static int source, tabFocus, tabCursor, timeline, ranked;
static float tabRol;
static int vtTelefone(void) {
  return telefoneui_ativo();
}
static float vtEscala(void) { return vtTelefone() ? gfx_escala_ui() : gfx_escala_txt(); }
/* Keep measurements valid outside drawing too (focus, gestures and menus). */
#undef NV_TELA_W
#undef NV_TELA_H
#define NV_TELA_W (NV_LAYOUT_REAL_W / vtEscala())
#define NV_TELA_H (NV_LAYOUT_REAL_H / vtEscala())
static int vtTimelineRetrato(void) { return timeline && vtTelefone() && NV_TELA_H > NV_TELA_W; }
static float vtInicio(void) {
  return vtTelefone() ? 48.0f + ajustes_rail_largura_fixa() / vtEscala() : ajustes_conteudo_x();
}
static float vtFim(void) { return vtTelefone() ? NV_TELA_W - 48.0f : VT_PAN_X - VT_PAN_VAO; }
static float vtCabecalhoLargura(float x, float original) {
  if (!vtTelefone()) return original;
  float fim = NV_TELA_W - 48.0f;
  if (vtTimelineRetrato()) fim -= 180.0f;
  return fminf(original, fim - x);
}
static GfxRect vtTimelineCard(float cy) {
  float x = fminf(vtFim(), vtInicio() + (vtTimelineRetrato() ? 96.0f : 158.0f));
  float w = fmaxf(0.0f, vtFim() - x);
  if (vtTelefone()) w = fminf(1000.0f, w);
  return (GfxRect){x, cy, w, VT_CARD_H};
}
static GfxRect vtTimelineArte(GfxRect card) {
  float w = fminf(376.0f / gfx_escala_txt(), fminf(card.w * 0.36f,
                    (card.h - 24.0f) * 376.0f / 212.0f));
  return (GfxRect){card.x + 12.0f, card.y + 12.0f, w, w * 212.0f / 376.0f};
}
// Columns that fit between the start of the content (the fixed rail enters through ajustes_conteudo_x, the single source of the indent) and the panel, with VT_PAN_VAO of slack. It removes columns, it does not shrink the poster (rule of ajustes_area_conteudo).
static float vtLarguraUtil(void) {
  float w = 5.0f * VT_CARD_W + 4.0f * VT_GAP_X;
  // #521: with the fixed rail only four columns fit left of the panel; the wide
  // layouts must shrink to what is left instead of running under it.
  return vtTelefone() ? w : fminf(w, vtFim() - vtInicio());
}
static int vtColunas(void) {
  if (timeline) return 1;
  if (vtTelefone()) {
    if (NV_TELA_H > NV_TELA_W) return 3;
    int n = (int)((vtFim() - vtInicio() + VT_GAP_X) / (VT_CARD_BASE_W + VT_GAP_X));
    return n < 1 ? 1 : n;
  }
  // #521/#205: they count the columns that fit in REAL px (the poster comes out of the text scale); counting in the enlarged layer would lose a column per frame.
  float livre = (NV_LAYOUT_REAL_W - NV_CHROME_EDGE - VT_PAN_W - VT_PAN_VAO) / gfx_escala_txt() - ajustes_conteudo_x() + VT_GAP_X;
  int n = (int)(livre / (VT_CARD_BASE_W + VT_GAP_X) + 0.001f);
  return n < 1 ? 1 : n > VT_COLS_MAX ? VT_COLS_MAX : n;
}
static float vtCardLargura(void) {
  if (!vtTelefone() || timeline) return VT_CARD_BASE_W;
  return fmaxf(1.0f, (vtFim() - vtInicio() - (VT_COLS - 1) * VT_GAP_X) / VT_COLS);
}
static float vtCardAltura(void) { return timeline ? VT_LINHA_H : VT_CARD_W * 1.5f; }
static float tabAnim[COL_SOURCE_MAX];
static int order[VT_MAX], orderN=-1;
static char catalogId[96];

// --- COLLECTION DISPLAY ------------------------------------------------------
//
// Owner's request (06/10): "in the collections we will put different types where the person can choose, like the directors one, which is a timeline". The timeline filmography was the ONLY variation, and only the Directors had it. Now every collection chooses its own, in the "Exibição" button next to the tabs, and the choice is saved per profile and per folder.
//
// AUTOMATIC (layAuto): Directors = timeline; all the other folders use Grid. The global setting or the folder's choice can use another display.
//
// ALL DISPLAYS ARE THE SAME SCREEN: a table of cells (position and box of each title, relative to the start of the grid) built once per change, and navigation moves through it by ROWS (celLin) and by the nearest centre. No "column" count is left in the drawing or in the D-pad.
//
// COST ON THE TV: no blur pass, no new texture per frame. The art comes out of the same tex_cache per width; Mural asks for the landscape art, which the cache already has from the home rows.
static const char *LAY_NOME[VT_LAY_N] = {
  "Padrão", "Grade", "Linha do tempo", "Ranking", "Saga", "Décadas", "Mural", "Vitrine",
  "Fluxo de capas", "Fileiras"   // Casa (2026-12-18): appended last, like the stored ID
};
static const char *LAY_ICONE[VT_LAY_N] = {
  "aj_sliders-horizontal", "aj_layout-dashboard", "aj_rows-3", "aj_list-ordered", "aj_layers", "aj_calendar", "aj_images",
  "aj_monitor-play", "aj_film", "aj_list-video"
};
// The order of the "Exibição" button: horizontal right after vertical.
static const unsigned char LAY_CICLO[] = {
  VT_LAY_GRADE, VT_LAY_LINHA, VT_LAY_FLUXO, VT_LAY_RANKING, VT_LAY_SAGA,
  VT_LAY_DECADAS, VT_LAY_MURAL, VT_LAY_FILEIRAS, VT_LAY_VITRINE,   // Casa (2026-12-18): Fileiras before the Showcase
  VT_LAY_AUTO   // "Padrão": the folder goes back to following the profile setting (#535)
};
static int layEscolha;            // gravada (VT_LAY_AUTO = nunca escolheu)
static int semVitrineAuto;        // aberta por vertudo_abrir (ver layAuto)
// A row's page is temporary: it never changes the collection's display.
static int vitTudo, vitTudoFiltro, vitTudoGrupo, vitTudoEscolha, vitTudoSemAuto;
static int vitTudoFonteAntes, vitTudoLinha, vitTudoN, vitTudoBruto = -1, vitTudoMaisBruto = -1;
static unsigned vitTudoRev;
static SDL_Keycode vitTudoTecla;
static short vitTudoIdx[VT_MAX];
_Static_assert(VT_MAX <= 32767, "indices da fileira cabem em short");
static const ColFolder *vitTudoOrigem;
static ColFolder vitTudoPasta;
static ColSource vitTudoFonte;
static char vitTudoBase[NV_ADDON_URL_MAX], vitTudoNome[96];
static int vitVoltarTudo(void);
static int lay = VT_LAY_GRADE;    // the one on screen
static float pillAnim;            // focus on the "Exibição" button
// The selector opens collapsed (only the open display); OK opens the whole rail and `exibCursor` moves along it (index into LAY_CICLO). Choosing, Back or leaving collapses it.
static int exibAberta, exibCursor;
// TAB STYLE (#205). Dropdown menu: the open list and the item under the cursor. Central bar: where the sliding highlight is. Pages: the carousel slide (+1 entering from the right, -1 from the left, 0 at rest).
static int   ddAberto, ddCursor;
static float ddAnim, barraX, barraW = -1.0f, barraAlvoX, barraAlvoW, pgSlide;
// SLIDING FOCUS CAPSULE between the usual tabs (chips/top): the same model as the central bar. capA is the alpha (focus on the tab row or not), capX/capW the animated position, capAlvoX/capAlvoW the tab under the cursor.
static float capX, capW = -1.0f, capAlvoX, capAlvoW, capA;
static void abasReiniciar(void);
static float celX[VT_MAX], celY[VT_MAX], celW[VT_MAX], celH[VT_MAX];
static short celLin[VT_MAX], celCol[VT_MAX];
static int   celN = -1, celLay = -1;
static int celTelefone = -1;
static float celAreaW, celTelaH;
static float celFim;              // altura do conteudo inteiro
// ROWS (Fileiras, Casa 2026-12-18): the catalog split into Home-like horizontal rows, one per group (genre, decade or block of titles). celLin is the row; each row keeps its own horizontal scroll (filOff follows filAlvo on a spring) so the poster cells stay in the same table as every other display.
#define VT_FIL_MAX    64
#define VT_FIL_CAB    72.0f     // height of a row header (name + count)
#define VT_FIL_RODAPE 56.0f     // title line under the posters
#define VT_FIL_BLOCO  20        // titles per row when nothing else groups them
static int   filN, filQtd[VT_FIL_MAX];
static char  filNome[VT_FIL_MAX][64];
static float filY[VT_FIL_MAX], filOff[VT_FIL_MAX], filAlvo[VT_FIL_MAX], filLarg[VT_FIL_MAX];
static void filZerar(void) { memset(filOff, 0, sizeof filOff); memset(filAlvo, 0, sizeof filAlvo); }
static float filDesl(int i) { int l = celLin[i]; return l >= 0 && l < VT_FIL_MAX ? filOff[l] : 0.0f; }
// DECADES: the header of each section (the decade year, how many titles, y).
#define VT_DEC_MAX 40
#define VT_DEC_H   96.0f
static int   decN, decAno[VT_DEC_MAX], decQtd[VT_DEC_MAX];
static float decY[VT_DEC_MAX];
// SAGA: a trilha de capitulos acima de cada linha de cartoes.
#define VT_SAGA_TRILHA 44.0f
static float x0Atual;
// SAGA: who has already been watched, checked at build time and every 1.5 s (the player's return marks a chapter). Never per frame: each query copies the CatItem.
static unsigned char celVisto[VT_MAX];
static int sagaVistos;
// "You watched N of M" in the header: distinct titles (tt/tmdb/episode) in the list.
static int vcVistos, vcTotal;
// Geometry of the last drawn header (supertitle, name) and points of the ring: the capture tests check the layout without reading pixels.
static GfxRect cabEb, cabTt, cabSw;
static int cabPontos;
static float cabFim, vitHeroTopo;   // Showcase: foot of the header and top of the highlight block
static float cabCy = 218.0f;        // centre of the ring line and of the selector
static Uint32 vistosEm;             // ajustes_conteudo_x() do quadro (desenho)

// ANIMATED TIMELINE (13/10): the focus of each year (0..1, spring) and the y of the timeline fill (grid coordinate; < 0 = position without animating). Floats per frame, no texture; the spring already respects reduced animation.
static float tlFoco[VT_MAX], tlProg = -1.0f;
#define VT_TL_PONTO (VT_LINHA_H * 0.5f)   // centre of the year dot: the centre of the card

// HORIZONTAL TIMELINE (Cover Flow, 13/10; 14/10 without tilt): the focused poster in the centre, large; the neighbours STRAIGHT behind it, smaller, darker and overlapped (depth by scale only, overlap and veil). The strip runs edge to edge and the title sheet sits BELOW the timeline. `fluxoPos` is the focus on a spring (< 0 = position without animating).
static float fluxoPos = -1.0f;
static float fluxoFim(void) { return vtTelefone() ? vtFim() : NV_TELA_W - 48.0f; }
static float fluxoAltura(void) {
  if (vtTelefone()) return 300.0f / gfx_escala_txt();
  float h = NV_TELA_H - VT_TOPO;
  // Reserve the year label, title/logo, metadata and synopsis below the covers.
  return fminf((fluxoFim() - vtInicio()) * .35f * 1.5f,
               fminf(h * .60f, h * .98f - 76.0f - 158.0f));
}
#define VT_FLX_H fluxoAltura()
#define VT_FLX_W (VT_FLX_H / 1.5f)
static float fluxoTopo(void) { return VT_TOPO + (vtTelefone() ? 40.0f : (NV_TELA_H - VT_TOPO) * .01f); }
static float fluxoCentro(float x0) { return (x0 + fluxoFim()) * 0.5f; }
static float fluxoLinhaY(void) { return fluxoTopo() + VT_FLX_H + (vtTelefone() ? 64.0f : (NV_TELA_H - VT_TOPO) * .01f); }
static float fluxoInfoY(void) { return fluxoLinhaY() + 76.0f; }
// Box of title i and how much it darkens (0 at the focus). The 6th neighbour falls at the edge.
static GfxRect fluxoRect(int i, float x0, float *sombra) {
  float W = VT_FLX_W, H = VT_FLX_H, d = i - fluxoPos, ad = fabsf(d), s = fminf(ad, 1.0f);
  float A = W * 0.78f, alem = fmaxf(0.0f, ad - 1.0f);
  float S = fmaxf(W * 0.3f, (fluxoFim() - x0) * 0.5f - A) / 5.0f * 0.97f;
  float off = ad < 1.0f ? d * A : copysignf(A + alem * S, d);
  float k = fmaxf(0.4f, 1.0f - 0.18f * s - 0.07f * alem), w = W * k, h = H * k;
  if (sombra) *sombra = fminf(0.85f, 0.5f * s + 0.1f * alem);
  return (GfxRect){ fluxoCentro(x0) + off - w * 0.5f, fluxoTopo() + (H - h) * 0.5f, w, h };
}

static int ordenaPorAno(void) {
  // Casa (2026-12-18): Fileiras also reorders (it regroups the catalog by genre/decade/block), so it shares the order[] mapping and the "load every page" rule.
  return lay == VT_LAY_LINHA || lay == VT_LAY_FLUXO || lay == VT_LAY_SAGA || lay == VT_LAY_DECADAS ||
         lay == VT_LAY_FILEIRAS;
}
// MICRO-ANIMATIONS (revela.h): the art arriving per poster and the grid wave. The wave is ARMED when a new grid is requested (opening, changing source) and fires on the first frame that has items; scrolling or returning from the detail does not repeat it.
static RevelaArte revArte[VT_MAX];
static Uint32 ondaEm;
static int ondaArmada;
static void armarOnda(void) {
  ondaArmada = 1; ondaEm = 0;
  memset(revArte, 0, sizeof revArte);
}
// The chosen source does NOT HAVE AN ADDRESS yet: its addon is not installed on this TV, or the manifest probe has not answered yet. See openSource.
static int semFonte;
static int grupo(const char *nome) {
  return collection && !strcmp(collection->group, nome);
}
static void corColecao(float *r,float *g,float *b) {
  col_cor(collection,r,g,b);
  // Services keep their brand. Editorial families with no brand of their own use colour only for selection/state, keeping the neutral surfaces.
  if (grupo("Genres")) {*r=.075f;*g=.34f;*b=.285f;}
  else if (grupo("Themes")) {*r=.34f;*g=.13f;*b=.38f;}
  else if (grupo("Film Collections") || grupo("TV Collections"))
    {*r=.12f;*g=.27f;*b=.40f;}
}

// STREAMING SERVICE (owner's request, 13/10): without the "STREAMING" label at the top, the service's wordmark in place of the title and the gradient in the brand colour. The wordmark is the folder's, or TMDB's; with neither, the title stays as text.
static const MarcaStream *marcaServico(void) {
  return grupo("Streaming") ? marca_stream(collection->title) : NULL;
}
static const char *wordmarkServico(void) {
  const char *u;
  if (!grupo("Streaming")) return "";
  if (collection->logo[0]) return collection->logo;
  u = marca_stream_logo(marcaServico());
  return u;
}
// The highlight's gradient in the brand colour, over the art and under the text. The colour is already dark (marcastream.h): the white text still passes 4.5:1. `h` is the height: the header strip, or the whole screen under the full art of the Dinamica.
static void degradeMarca(float a, float h) {
  const MarcaStream *m = marcaServico();
  float c[3];
  CorvivaPaleta p;
  const char *w;
  if (m) { c[0] = m->r; c[1] = m->g; c[2] = m->b; }
  else {
    // Service outside the table: the colour comes from the wordmark (corviva), darkened.
    if (!grupo("Streaming") || !*(w = wordmarkServico()) || !corviva_paleta(w, &p) || !p.ok) return;
    c[0] = p.grad[2][0] * 0.55f; c[1] = p.grad[2][1] * 0.55f; c[2] = p.grad[2][2] * 0.55f;
  }
  // THE BASE OF THE STRIP FADES TO ALPHA (uPar.x = where the fade starts, as a fraction of the height): the gradient and the brand colour over the Frost; without this the lower edge was a hard step in the middle of the screen (Netflix on the TCL: red on top, teal below, a dry cut at ~48% of the height).
  { float faixas = fminf(240.0f, h * 0.5f);
    gfx_rect((GfxRect){ 0.0f, 0.0f, NV_TELA_W, h }, 0, GFX_FUNDO_DIN, 0.15f,
             1.0f - faixas / h, 0, 0, c[0], c[1], c[2], 0.78f * a); }
}

// The source tabs belong to the same selection flow as the sources sheet. They keep the accent recognizable but blend it into the background, so it does not become a loose blue/white strip over the art. The exception for almost-white tones keeps the dark ink readable in the White and Graphite themes.
// Since the accents of 03/10 it is the accent itself (see botao_cor_foco).
static void corFocoFonte(float *r, float *g, float *b) {
  ajustes_acento(r, g, b);
}

static void focoAbaFonte(GfxRect r, float f, float a) {
  float ar, ag, ab, sr, sg, sb;
  GfxRect luz;
  if (f <= 0.01f) return;
  ajustes_acento(&ar, &ag, &ab);
  luz = (GfxRect){r.x - r.h * 0.45f, r.y - r.h * 0.45f,
                  r.w + r.h * 0.90f, r.h * 2.0f};
  gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f,
           ar, ag, ab, 0.16f * f * a);
  corFocoFonte(&sr, &sg, &sb);
  gfx_cor(r, NV_RAIO_PILL, sr, sg, sb, f * a);
  gfx_rect(r, 0, GFX_BRILHO_TOPO, NV_RAIO_PILL, 0.24f, 0, 0.5f,
           1, 1, 1, 0.10f * f * a);
}
static const char *rotuloGrupo(void) {
  if (grupo("Directors")) return "FILMOGRAFIA";
  if (grupo("Awards")) return "PRÊMIOS E CÂNONE";
  if (grupo("Genres")) return "GÊNERO";
  if (grupo("Themes")) return "TEMA";
  if (grupo("Streaming")) return "STREAMING";
  if (ranked) return "RANKING";
  return "COLEÇÃO";
}
static const char *legendaGrupo(void) {
  if (lay == VT_LAY_LINHA || lay == VT_LAY_FLUXO) return grupo("Directors") ? "Filmografia em ordem cronológica"
                                                    : "Em ordem cronológica";
  if (lay == VT_LAY_SAGA) return "Saga em ordem de lançamento";
  if (lay == VT_LAY_DECADAS) return "Organizado por década";
  if (grupo("Awards")) return ranked ? "Ranking na ordem original" : "Lista de prêmios configurada pelo usuário";
  if (grupo("Genres")) return "Títulos do gênero no seu catálogo";
  if (grupo("Themes")) return "Uma curadoria por tema e atmosfera";
  if (grupo("Streaming")) return "Catálogo organizado por serviço";
  return ranked ? "Ordem original do ranking" : "Seleção do seu catálogo";
}

// 9999 with no year: in chronological order the title with no date goes to the end.
static int yearOf(const CatItem *it) {
  int a = nv_ano_meta(it->meta);
  return a ? a : 9999;
}
static int nItens(void);
static int itemDaLista(int i, CatItem *out) {
  if (vitTudo && vitTudoFiltro) {
    if (i < 0 || i >= nItens()) return 0;
    i = vitTudoIdx[i];
  }
  return desc_vertudo_item(i, out);
}
static int viewItem(int i,CatItem *out) {return itemDaLista(ordenaPorAno()&&i<orderN?order[i]:i,out);}

// The focus belongs to the title, not to the index: hiding a film can change the list without changing its size. Small keys avoid storing another CatItem.
typedef struct { char id[64], tipo[8]; long tmdb; } VtChave;
static VtChave focoChave;
static VtChave fluxoChaves[VT_MAX];
static int fluxoChavesN, fluxoPendente;
static unsigned gradeRevisao, gradePonteiroRevisao;
static int gradeRevisaoValida, gradePonteiroValido, focoLembrado = -1;
static void guardarChave(VtChave *chave, const CatItem *it) {
  memset(chave, 0, sizeof *chave);
  if (!it) return;
  snprintf(chave->id, sizeof chave->id, "%s", it->imdb);
  snprintf(chave->tipo, sizeof chave->tipo, "%s", it->tipo);
  chave->tmdb = it->tmdb;
}
static int mesmaChave(const VtChave *chave, const CatItem *it) {
  if (strcmp(chave->tipo, it->tipo)) return 0;
  if (chave->id[0]) return !strcmp(chave->id, it->imdb);
  return chave->tmdb > 0 && chave->tmdb == it->tmdb;
}
static void lembrarFoco(void) {
  CatItem it;
  if (foco == focoLembrado) return;
  guardarChave(&focoChave, viewItem(foco, &it) ? &it : NULL);
  focoLembrado = foco;
}
static void limparFocoCatalogo(void) {
  memset(&focoChave, 0, sizeof focoChave);
  gradeRevisaoValida = 0;
  gradePonteiroValido = 0;
  focoLembrado = -1;
  fluxoChavesN = fluxoPendente = 0;
}
static int atualizarGrade(void);

// --- THE CHOICE, per profile and per folder ----------------------------------------
// Own file ("<collection id>\t<display>" per line), saved by dados_gravar like the rest: on Tizen it is what carries the choice into IndexedDB. It never goes to the account: it is this device's choice, like the rows.
#define VT_ESC_MAX 160
static const char *arquivoEscolha(void) {
  static char nome[48];
  snprintf(nome, sizeof nome, "colecao-exibicao-p%d.txt", salvos_perfil_atual());
  return nome;
}
static void chavePasta(const ColFolder *f, char *dst, size_t n) {
  snprintf(dst, n, "%s/%s", f->groupId[0] ? f->groupId : f->group,
           f->id[0] ? f->id : f->title);
  for (char *p = dst; *p; p++) if (*p == '\t' || *p == '\n') *p = ' ';
}
// Le o arquivo inteiro: `chaves`/`vals` recebem ate VT_ESC_MAX linhas.
static int lerEscolhas(char (*chaves)[160], int *vals) {
  char cam[600], buf[300];
  int n = 0;
  FILE *f;
  if (!dados_caminho(cam, sizeof cam, arquivoEscolha())) return 0;
  if (!(f = fopen(cam, "r"))) return 0;
  while (n < VT_ESC_MAX && fgets(buf, sizeof buf, f)) {
    char *tab = strrchr(buf, '\t');
    if (!tab || buf[0] == '#') continue;
    *tab = 0;
    snprintf(chaves[n], 160, "%s", buf);
    vals[n] = atoi(tab + 1);
    if (vals[n] > VT_LAY_AUTO && vals[n] < VT_LAY_N) n++;
  }
  fclose(f);
  return n;
}
static int escolhaGravada(const ColFolder *pasta) {
  static char chaves[VT_ESC_MAX][160];
  int vals[VT_ESC_MAX], n, i;
  char k[160];
  if (!pasta) return VT_LAY_AUTO;
  chavePasta(pasta, k, sizeof k);
  n = lerEscolhas(chaves, vals);
  for (i = 0; i < n; i++) if (!strcmp(chaves[i], k)) return vals[i];
  return VT_LAY_AUTO;
}
static void gravarEscolha(const ColFolder *pasta, int v) {
  static char chaves[VT_ESC_MAX][160];
  int vals[VT_ESC_MAX], n, i, achou = 0;
  char k[160], *txt;
  size_t cap = (size_t)(VT_ESC_MAX + 2) * 172, used = 0;
  if (!pasta) return;
  chavePasta(pasta, k, sizeof k);
  n = lerEscolhas(chaves, vals);
  for (i = 0; i < n; i++) if (!strcmp(chaves[i], k)) {
    achou = 1;
    if (v == VT_LAY_AUTO) {
      memmove(chaves + i, chaves + i + 1, sizeof chaves[0] * (size_t)(n - i - 1));
      memmove(vals + i, vals + i + 1, sizeof vals[0] * (size_t)(n - i - 1));
      n--; i--; continue;
    }
    vals[i] = v;
  }
  // Full: the oldest one goes (the list is a history, not a register).
  if (!achou && v != VT_LAY_AUTO) {
    if (n == VT_ESC_MAX) { memmove(chaves, chaves + 1, sizeof chaves[0] * (VT_ESC_MAX - 1));
                           memmove(vals, vals + 1, sizeof vals[0] * (VT_ESC_MAX - 1)); n--; }
    snprintf(chaves[n], 160, "%s", k); vals[n++] = v;
  }
  if (!(txt = malloc(cap))) return;
  used = (size_t)snprintf(txt, cap, "# Exibicao de cada colecao neste perfil (vertudo.c).\n");
  for (i = 0; i < n && used < cap; i++)
    used += (size_t)snprintf(txt + used, cap - used, "%s\t%d\n", chaves[i], vals[i]);
  if (used < cap) dados_gravar(arquivoEscolha(), txt);
  free(txt);
}

// AUTOMATIC, by the folder's content. See the header of VtLayout.
static int layAuto(void) {
  if (!collection) return VT_LAY_GRADE;
  // An explicit collection choice is resolved first. A single-catalog
  // See all must stay on its own list, even if it belongs to a collection.
  if (!semVitrineAuto) {
    int padrao = ajustes_colecao_exibicao();
    if (padrao > VT_LAY_AUTO && padrao < VT_LAY_N) return padrao;
  }
  if (grupo("Directors")) return VT_LAY_LINHA;
  // THE DEFAULT IS THAT OF 2.0.3: Grid for every folder (with or without tabs); only the Director goes to the Timeline, as before. Ranking, Saga, Decades, Mural and Showcase come in through the global choice or the "Exibição" button.
  return VT_LAY_GRADE;
}
static void resolverLayout(void) {
  int novo = layEscolha > VT_LAY_AUTO && layEscolha < VT_LAY_N ? layEscolha : layAuto();
  if (novo != lay) {
    if (lay == VT_LAY_VITRINE) vitCancelar();
    lay = novo; celLay = -1; orderN = -1;
  }
  timeline = lay == VT_LAY_LINHA;
}
// THE SOURCE ADDRESS, which may not exist yet.
//
// A folder that came from the ACCOUNT stores the addonId (the manifest's "id") and, often, no URL: the resolver is the addons map, and it only knows the id after the probe has read that addon's manifest. A folder that came from the PACKAGE already carries the base written in.
static const char *baseDaFonte(const ColSource *s) {
#if defined(NV_TPK40) || defined(NV_UM_FIO)
  static char base[NV_ADDON_URL_MAX]; // no compiler TLS on Tizen 4/5 (rede.h)
#else
  static _Thread_local char base[NV_ADDON_URL_MAX];
#endif
  if (s->base[0]) return s->base;
  addons_base_por_id_copiar(s->addonId, base, sizeof base);
  return base;
}
static const char *mensagemSemFonte(const ColSource *s) {
  if (s && !strcmp(s->prov, "tmdb")) return i18n("O TMDB não está configurado nesta TV.");
  if (s && !strcmp(s->prov, "trakt")) return i18n("O Trakt não está configurado nesta TV.");
  AddonIdentidadeEstado estado = addons_identidade_estado(s ? s->addonId : "");
  if (estado == ADD_IDENTIDADE_PENDENTE || estado == ADD_IDENTIDADE_PRONTA)
    return i18n("Carregando…");
  if (estado == ADD_IDENTIDADE_FALHOU)
    return i18n("Não deu para carregar");
  return i18n("O addon desta coleção não está instalado nesta TV.");
}

static void vitIniciar(void);
static float vitPasso(void);
static void carregarFonte(void);
static int vitPaginaFonte(void);
static void vitPedirMais(void);
static void vitFocarLinha(int linha);
static void openSource(void) {
  const ColSource *s=&collection->sources[source];
  snprintf(catalogId,sizeof catalogId,"%s",s->catId);
  ranked=strstr(s->catId,"top100")||strstr(s->catId,"top250")||strstr(s->catId,"top10");
  foco=0;scrollY=velY=0;orderN=-1;celLay=-1;filZerar();armarOnda();
  limparFocoCatalogo();
  resolverLayout();
  // SHOWCASE: each tab becomes a row, with independent and bounded requests.
  if (lay == VT_LAY_VITRINE) { vitIniciar(); return; }
  carregarFonte();
}
// Asks the discovery loader for the catalog of `source` (without touching the screen).
static void carregarFonte(void) {
  const ColSource *s=&collection->sources[source];
  const char *base=vitTudo ? vitTudoBase : baseDaFonte(s);
  snprintf(catalogId,sizeof catalogId,"%s",s->catId);
#ifdef NV_TOUCH_UI
  toqueLivre = 0;
  toquerol_limpar(&toqueAbas);
#endif
  // NON-ADDON SOURCE (issue #44): "tmdb"/"trakt" coming from the site. It has no catalog base: the content is requested straight from the service through desc_vertudo_fonte. "No source" here means the service is not configured on this TV (no TMDB key / no Trakt client id), not a missing addon.
  if (s->prov[0]) {
    semFonte = !strcmp(s->prov,"tmdb") ? !desc_chave_tmdb()[0]
                                      : !nuvem_trakt_cliente()[0];
    snprintf(catalogId,sizeof catalogId,"%s",s->title);
    if (semFonte) {
      printf("[vertudo] fonte %s sem servico configurado: %s\n",
             s->prov, s->title);
      fflush(stdout);
      return;
    }
    desc_vertudo_fonte_desde(s, vitPaginaFonte());
    return;
  }
  // EMPTY BASE IS NOT A REQUEST.
  //
  // desc_vertudo_filtro only refuses a NULL pointer, and `base` is a vector inside the ColSource: never null, sometimes empty. With it empty, the URL built became "/catalog/movie/<id>.json", a RELATIVE path: on Tizen the XHR resolves that against the widget's own origin, the response is index.html and nothing decodes. The result on screen was the collection opening with not a single poster and no explanation (issue #10). Now the screen SAYS what is missing.
  semFonte = !base[0];
  if (semFonte) {
    printf("[vertudo] fonte sem endereco: addonId=\"%s\" cat=%s/%s\n",
           s->addonId, s->type, s->catId);
    fflush(stdout);
    return;
  }
  desc_vertudo_filtro_desde(base,s->type,s->catId,s->genre,vitPaginaFonte());
}

static int cursorInicial(void);
void vertudo_colecao(const ColFolder *folder) {
  int i;
  if(!folder||!folder->nSources)return;
  vitTudo = 0; vitTudoTecla = 0;
  vitCancelar();
  memset(tabAnim, 0, sizeof tabAnim);
  tabRol = 0.0f;   // the strip is reborn at the logo, without inheriting the scroll of the previous folder
  collection=folder;source=tabCursor=0;tabFocus=folder->nSources>1;aberta=1;pedAbrir=-1;
  pillAnim=0;exibAberta=0;vcTotal=0;abasReiniciar();layEscolha=escolhaGravada(folder);semVitrineAuto=0;
  // START ON THE FIRST SOURCE THAT HAS AN ADDRESS, not stubbornly on source 0. In a folder with several tabs it is common that only some addons are installed here; opening the dead tab makes the whole folder look empty.
  for (i = 0; i < folder->nSources; i++)
    if (folder->sources[i].prov[0] || baseDaFonte(&folder->sources[i])[0])
      { source = tabCursor = i; break; }
  snprintf(titulo,sizeof titulo,"%s",folder->title);openSource();
  // The header cursor is born in the right place (in the Dropdown it is the catalog button, not the index of the open source), otherwise OK is born on "Exibição" when the first source with an address is the fifth or later (#205).
  tabCursor = cursorInicial();
  if(lay==VT_LAY_VITRINE)tabFocus=0;   // no tab bar: focus is born on the rows
}

void vertudo_abrir(const char *base, const char *tipo, const char *catId,
                   const char *tit) {
  vitTudo = 0; vitTudoTecla = 0;
  vitCancelar();
  aberta = 1; foco = 0; scrollY = 0.0f; velY = 0.0f; pedAbrir = -1;
#ifdef NV_TOUCH_UI
  toqueLivre = 0;
  toquerol_limpar(&toqueAbas);
#endif
  tabRol = 0.0f;
  memset(tabAnim, 0, sizeof tabAnim);
  snprintf(titulo, sizeof titulo, "%s", tit ? tit : "");
  collection=col_por_catalogo(base,tipo,catId);
  limparFocoCatalogo();
  source=tabCursor=tabFocus=0;orderN=-1;celLay=-1;pillAnim=0;exibAberta=0;vcTotal=0;abasReiniciar();
  layEscolha=escolhaGravada(collection);semVitrineAuto=1;
  if(layEscolha==VT_LAY_VITRINE)layEscolha=VT_LAY_AUTO;   // "Ver tudo" is a single row
  if(collection) {
    for(int i=0;i<collection->nSources;i++)if(!strcmp(collection->sources[i].catId,catId)&&!strcmp(collection->sources[i].type,tipo)){source=tabCursor=i;break;}
    snprintf(titulo,sizeof titulo,"%s",collection->title);
  }
  snprintf(catalogId,sizeof catalogId,"%s",catId);
  ranked=strstr(catId,"top100")||strstr(catId,"top250")||strstr(catId,"top10");
  armarOnda();
  // With no folder (the "Ver tudo" of a catalog row) the screen is the usual grid: the choice of display belongs to the collection.
  resolverLayout();
  desc_vertudo_abrir(base, tipo, catId);
}

int vertudo_aberta(void) { return aberta; }
int vertudo_foco(void) { return foco; }
void vertudo_fechar_seco(void) { vitTudo = 0; vitTudoTecla = 0; vitCancelar(); aberta = 0; anim = 0.0f; }
int vertudo_pediu_abrir(void) { int v = pedAbrir; pedAbrir = -1; return v; }
// LEFT on column 0 of the grid (or on the collection's first tab): the side bar opens ON TOP of the list (owner, 03/10). Before, column 0 went back to the last one of the row above. app.c reads it in the same event.
static int pedMenu;
int vertudo_pediu_menu(void) { int v = pedMenu; pedMenu = 0; return v; }

static int nItens(void) {
  int n = desc_vertudo_n();
  if (!vitTudo || !vitTudoFiltro) return n;
  unsigned rev = desc_vertudo_revisao();
  if (n == vitTudoBruto && rev == vitTudoRev) return vitTudoN;
  vitTudoN = 0; vitTudoBruto = n; vitTudoRev = rev;
  if (n > VT_MAX) n = VT_MAX;
  for (int i = 0; i < n; i++) {
    CatItem it;
    if (!desc_vertudo_item(i, &it)) continue;
    int grupo = vitTudoFiltro == 1 ? !strcmp(it.tipo, "series") : nv_ano_meta(it.meta) / 10 * 10;
    if (grupo == vitTudoGrupo) vitTudoIdx[vitTudoN++] = (short)i;
  }
  return vitTudoN;
}
// A page with no members is not yet an empty row. It continues through the normal cursor, but does not repeat automatically if the reader stops growing.
static void vitTudoAvancar(int n) {
  int bruto = desc_vertudo_n_bruto();
  if (vitTudo && vitTudoFiltro && bruto < VT_MAX && bruto != vitTudoMaisBruto &&
      vertudo_quer_mais(0, n, foco, VT_MAX, desc_vertudo_carregando(),
                        desc_vertudo_fim(), desc_vertudo_erro())) {
    vitTudoMaisBruto = bruto;
    desc_vertudo_mais();
  }
}

// The automatic fill of watched items is limited. If none of these pages brought a visible poster, only the person can ask for the next block of pages.
static int vitTemMaisVistos(void);
static void vitFocarMais(void);
static int temMaisVistos(void) {
  if (lay == VT_LAY_VITRINE) return vitTemMaisVistos();
  return ajustes_ocultar_filmes_vistos() &&
         !semFonte && (lay == VT_LAY_VITRINE ? vitTemMaisVistos() : !nItens()) && desc_vertudo_n_bruto() > 0 &&
         !desc_vertudo_fim() && !desc_vertudo_erro() && !desc_vertudo_carregando();
}
static void ponteiroMaisVistos(int a, int b) {
  (void)b;
  if (temMaisVistos()) {
    tabFocus = 0;
    if (lay == VT_LAY_VITRINE) vitFocarLinha(a);
  }
}
static void carregarMaisVistos(int a, int b) {
  (void)b;
  if (!aberta || !temMaisVistos()) return;
  tabFocus = 0;
  if (lay == VT_LAY_VITRINE) { vitFocarLinha(a); vitPedirMais(); }
  else desc_vertudo_mais();
}

// OK ON A CARD: opens the title's page (the short tap) or, HOLDING, the poster's menu (ctxlista.h). The grid item is NOT in the global catalog: it came from a page that only this screen read. It goes in through cat_acrescentar so the title screen can open it by index, which is how the whole app works.
static CtxHold hold;

static void abrirItem(const CatItem *src);
static void abrirFocado(void) {
  CatItem it;
  if (viewItem(foco, &it)) abrirItem(&it);
}

// Rectangle and art of the focused card, on the virtual screen: the menu is born beside it and the poster comes back over the veil, as on the home. It reads the cell table, the same one used for drawing, so it works for every display.
static GfxRect celulaRect(int i, const CatItem *it, const char **arte) {
  float x0 = vtInicio();
  float cx = x0 + celX[i], cy = VT_TOPO + celY[i] - scrollY;
  if (lay == VT_LAY_FILEIRAS) cx -= filDesl(i);   // Casa (2026-12-18): the row's own horizontal scroll
  if (lay == VT_LAY_LINHA) {
    *arte = posterprov_card_formato(it->origem, it->imdb, it->tmdb, it->tipo,
                                   it->backdrop[0] ? it->backdrop : it->poster, 1);
    return vtTimelineArte(vtTimelineCard(cy));
  }
  { const char *pp = posterprov_card_addon(it->origem, it->imdb, it->tmdb, it->tipo, it->poster);
    *arte = pp[0] ? pp : it->backdrop; }
  if (lay == VT_LAY_FLUXO) return fluxoRect(i, x0, NULL);
  return (GfxRect){ cx, cy, celW[i], celH[i] };
}

// 1 if the menu opened. A title outside the catalog with no way in (a TMDB id that no item knows) returns 0: the KEYUP turns into a tap, as it always did.
static int menuNoFocado(void) {
  CatItem it;
  GfxRect r;
  const char *arte = "";
  int idx;
  if (!viewItem(foco, &it)) return 0;
  if (!strncmp(it.imdb, "tmdb:", 5)) idx = ctxlista_indice(it.imdb, it.tmdb);
  else {
    idx = it.imdb[0] ? cat_indice_por_imdb(it.imdb) : -1;
    if (idx < 0 && it.imdb[0]) idx = cat_acrescentar(&it);
  }
  r = celulaRect(foco, &it, &arte);
  return ctxlista_abrir(idx, r, arte);
}

static int celulaAceitaMenu(void) {
  CatItem it;
  if (collection && tabFocus) return 0;
  if (lay == VT_LAY_VITRINE) return 0;   // a Vitrine trata o OK sozinha (vitEvento)
  if (nItens() < 1 || desc_vertudo_erro()) return 0;
  return viewItem(foco, &it);
}
static int vistoItem(const CatItem *it) { return cat_visto(it) || desc_filme_visto(it); }
static void contarVistos(int n) {
  static VcEntrada ent[VT_MAX];
  static char ids[VT_MAX][64], tipos[VT_MAX][8];
  int ne = 0;
  sagaVistos = 0;
  for (int i = 0; i < n && i < VT_MAX; i++) {
    CatItem it;
    int ok = viewItem(i, &it);
    celVisto[i] = ok && vistoItem(&it);
    sagaVistos += celVisto[i];
    if (!ok) continue;
    snprintf(ids[ne], sizeof ids[ne], "%s", it.imdb);
    snprintf(tipos[ne], sizeof tipos[ne], "%s", it.tipo);
    ent[ne] = (VcEntrada){ ids[ne], it.tmdb, tipos[ne], celVisto[i] };
    ne++;
  }
  vcTotal = vistocont_contar(ent, ne, &vcVistos);
}
// The list of people (Directors) shows the counter and the timeline's marks.
static int listaDePessoa(void) { return collection && !strcasecmp(collection->group, "Directors"); }

// --- A TABELA DE CELULAS ------------------------------------------------------
static void cel(int i, float x, float y, float w, float h, int lin, int col) {
  celX[i] = x; celY[i] = y; celW[i] = w; celH[i] = h;
  celLin[i] = (short)lin; celCol[i] = (short)col;
  if (y + h > celFim) celFim = y + h;
}
// ROWS (Casa 2026-12-18): first genre of an item. `genero` is "Filme  ·  Drama  ·  Crime": the first piece is the type label, the genre is the second one.
static int primeiroGenero(const CatItem *it, char *out, size_t cap) {
  const char *p = strstr(it->genero, "\xc2\xb7"), *q;
  size_t n;
  out[0] = 0;
  if (!p) return 0;
  p += 2;
  while (*p == ' ') p++;
  q = strstr(p, "\xc2\xb7");
  n = q ? (size_t)(q - p) : strlen(p);
  while (n && p[n - 1] == ' ') n--;
  if (!n) return 0;
  if (n >= cap) n = cap - 1;
  memcpy(out, p, n); out[n] = 0;
  return 1;
}
// Writes order[] (stable counting sort by group) and the row table (name, count) from gid[0..n) in [0,G). Empty groups disappear.
static void agruparEmitir(int n, int G, const int *gid, char nomes[][64]) {
  int cnt[VT_FIL_MAX] = {0}, ini[VT_FIL_MAX], g, i, pos = 0;
  for (i = 0; i < n; i++) cnt[gid[i]]++;
  filN = 0;
  for (g = 0; g < G; g++) {
    ini[g] = pos;
    if (!cnt[g]) continue;
    pos += cnt[g];
    filQtd[filN] = cnt[g];
    snprintf(filNome[filN], sizeof filNome[0], "%s", nomes[g]);
    filN++;
  }
  for (i = 0; i < n; i++) order[ini[gid[i]]++] = i;
}
// Groups the catalog for the rows: by first genre when most titles have one (biggest genres first, small ones into "Outros"), else by decade, else blocks of VT_FIL_BLOCO titles in the catalog's order. Inside a row the catalog's order is kept.
static void agrupar(int n) {
  static int gid[VT_MAX], ano[VT_MAX];
  static char gen[VT_MAX][48], nomes[VT_FIL_MAX][64];
  char dn[VT_FIL_MAX][48];
  int dc[VT_FIL_MAX] = {0}, rank[VT_FIL_MAX], dN = 0, nGen = 0, nAno = 0, i, G = 0, ok = 0;
  for (i = 0; i < n; i++) {
    CatItem it;
    int viu = itemDaLista(i, &it);
    gen[i][0] = 0; ano[i] = 9999;
    if (!viu) continue;
    if (primeiroGenero(&it, gen[i], sizeof gen[i])) nGen++;
    ano[i] = yearOf(&it);
    if (ano[i] != 9999) nAno++;
  }
  if (n > 0 && nGen * 10 >= n * 6) {
    int tmp[VT_MAX], k, topo = 0, outros = 0;
    for (i = 0; i < n; i++) {
      tmp[i] = -1;
      if (!gen[i][0]) continue;
      for (k = 0; k < dN; k++) if (!strcmp(dn[k], gen[i])) break;
      if (k == dN && dN < VT_FIL_MAX) { snprintf(dn[dN], sizeof dn[0], "%s", gen[i]); dN++; }
      if (k < dN) { tmp[i] = k; dc[k]++; }
    }
    for (k = 0; k < dN; k++) rank[k] = -1;
    // The biggest genres (at least 3 titles, at most 12 rows) get their own row, the rest goes to "Outros".
    while (topo < 12) {
      int b = -1;
      for (k = 0; k < dN; k++) if (rank[k] < 0 && dc[k] >= 3 && (b < 0 || dc[k] > dc[b])) b = k;
      if (b < 0) break;
      rank[b] = topo; snprintf(nomes[topo], sizeof nomes[0], "%s", dn[b]); topo++;
    }
    for (i = 0; i < n; i++) {
      gid[i] = tmp[i] >= 0 && rank[tmp[i]] >= 0 ? rank[tmp[i]] : topo;
      if (gid[i] == topo) outros++;
    }
    if (outros) snprintf(nomes[topo], sizeof nomes[0], "%s", i18n("Outros"));
    G = topo + (outros ? 1 : 0);
    ok = G >= 2;
  }
  if (!ok && n > 0 && nAno * 10 >= n * 6) {
    int minD = 9999, maxD = 0, d;
    for (i = 0; i < n; i++) if (ano[i] != 9999) {
      d = ano[i] / 10 * 10;
      if (d < minD) minD = d;
      if (d > maxD) maxD = d;
    }
    G = (maxD - minD) / 10 + 2;                    // the decades and "Sem data" at the end
    if (G <= VT_FIL_MAX && maxD > minD) {
      for (d = 0; d < G - 1; d++) snprintf(nomes[d], sizeof nomes[0], i18n("Anos %d"), minD + d * 10);
      snprintf(nomes[G - 1], sizeof nomes[0], "%s", i18n("Sem data"));
      for (i = 0; i < n; i++) gid[i] = ano[i] == 9999 ? G - 1 : (ano[i] / 10 * 10 - minD) / 10;
      ok = 1;
    }
  }
  if (!ok) {
    G = (n + VT_FIL_BLOCO - 1) / VT_FIL_BLOCO;
    if (G > VT_FIL_MAX) G = VT_FIL_MAX;
    for (int g = 0; g < G; g++) {
      int ate = (g + 1) * VT_FIL_BLOCO;
      snprintf(nomes[g], sizeof nomes[0], i18n("Títulos %d a %d"), g * VT_FIL_BLOCO + 1, ate < n ? ate : n);
    }
    // More than VT_FIL_MAX blocks only happens past VT_MAX/VT_FIL_BLOCO: the tail joins the last row.
    for (i = 0; i < n; i++) gid[i] = i / VT_FIL_BLOCO < G ? i / VT_FIL_BLOCO : G - 1;
  }
  if (n <= 0) { filN = 0; return; }
  agruparEmitir(n, G, gid, nomes);
}
// The chronological order (Timeline, Saga, Decades). Stable insertion: two titles from the same year stay in the order the catalog gave them.
static void ordenar(int n) {
  static int years[VT_MAX];
  int old = orderN > 0 && foco < orderN ? order[foco] : (orderN < 0 ? -1 : foco);
  // Keep the displayed prefix intact until the catalog reaches its end.
  if (lay == VT_LAY_FLUXO && !desc_vertudo_fim() && !desc_vertudo_erro()) {
    if (orderN > 0) {
      for (int i = orderN; i < n; i++) order[i] = i;
      orderN = n;
      fluxoPendente = 1;
      return;
    }
    fluxoPendente = 1;
  } else if (lay == VT_LAY_FLUXO) fluxoPendente = 0;
  if (lay == VT_LAY_FILEIRAS) agrupar(n);
  else {
    for (int i = 0; i < n; i++) { CatItem it; order[i] = i;
      years[i] = itemDaLista(i, &it) ? yearOf(&it) : 9999; }
    for (int i = 1; i < n; i++) { int v = order[i], j = i;
      while (j > 0 && years[order[j - 1]] > years[v]) { order[j] = order[j - 1]; j--; }
      order[j] = v; }
  }
  orderN = n;
  if (old >= 0) for (int i = 0; i < n; i++) if (order[i] == old) { foco = i; break; }
}
static int decadaDe(int i) {
  CatItem it;
  int y = viewItem(i, &it) ? yearOf(&it) : 9999;
  return y == 9999 ? 0 : y / 10 * 10;
}
// BUILDS the table of the current display. Cheap (one pass over the items), and it only runs when the number of items or the display changes: never per frame.
static void montar(int n) {
  int i;
  if (n > VT_MAX) n = VT_MAX;
  celFim = 0.0f; decN = 0;
  if (ordenaPorAno() && n != orderN) ordenar(n);
  switch (lay) {
    case VT_LAY_FLUXO:
      // One row only: left/right move through time, up goes to the tabs.
      fluxoPos = -1.0f;
      for (i = 0; i < n; i++) cel(i, i * (VT_FLX_W + VT_GAP_X), 0, VT_FLX_W, VT_FLX_H, 0, i);
      break;
    case VT_LAY_LINHA: {
      GfxRect card = vtTimelineCard(0);
      tlProg = -1.0f;
      for (i = 0; i < n; i++) cel(i, card.x - vtInicio(), i * (VT_LINHA_H + VT_TL_GAP), card.w, VT_LINHA_H, i, 0);
      break; }
    case VT_LAY_FILEIRAS: {
      // Casa (2026-12-18): one row per group, whole 2:3 posters at the Grid size. x is relative to the row start (filOff scrolls it), y stacks header + posters + title line.
      float w = VT_CARD_W, h = vtCardAltura(), passo = VT_FIL_CAB + h + VT_FIL_RODAPE;
      int lin = 0, col = 0;
      for (i = 0; i < filN && i < VT_FIL_MAX; i++) { filY[i] = i * passo; filLarg[i] = filQtd[i] * (w + VT_GAP_X) - VT_GAP_X; }
      // Casa (2026-12-18): regrouping (catalog growing by pages) can shorten a row; keep every row's scroll inside its new width.
      for (i = 0; i < VT_FIL_MAX; i++) {
        float mx = i < filN ? fmaxf(0.0f, filLarg[i] - (vtFim() - vtInicio())) : 0.0f;
        if (filOff[i] > mx) filOff[i] = mx;
        if (filAlvo[i] > mx) filAlvo[i] = mx;
      }
      for (i = 0; i < n; i++) {
        while (lin + 1 < filN && lin + 1 < VT_FIL_MAX && col >= filQtd[lin]) { lin++; col = 0; }
        cel(i, col * (w + VT_GAP_X), VT_FIL_CAB + (lin < VT_FIL_MAX ? lin : VT_FIL_MAX - 1) * passo, w, h, lin, col);
        col++;
      }
      if (n > 0) celFim += VT_FIL_RODAPE;   // Casa (2026-12-18): the title line under the last row counts as content, so it scrolls above the bottom veil
      break; }
    case VT_LAY_RANKING: {
      // Four per row: the numeral sits in the gap on the LEFT of the poster, like the Dinamica's Top 10, and the poster covers its right tip.
      const float faixa = 100.0f, w = 218.0f / gfx_escala_txt(), h = w * 1.5f;
      int cols = 4;
      float passo = VT_CW / 4.0f + 4.0f;
      if (vtTelefone()) {
        float livre = vtFim() - vtInicio();
        cols = (int)((livre + VT_GAP_X) / (faixa + w + VT_GAP_X));
        if (cols < 1) cols = 1;
        if (cols > 4) cols = 4;
        passo = (livre + VT_GAP_X) / cols;
      }
      for (i = 0; i < n; i++)
        cel(i, (i % cols) * passo + faixa, (i / cols) * (h + VT_GAP_Y), w, h, i / cols, i % cols);
      break; }
    case VT_LAY_SAGA: {
      // Tres capitulos deitados por linha, com a trilha de progresso por cima.
      float w = 424.0f / gfx_escala_txt(), h = 238.0f / gfx_escala_txt();
      int cols = 3;
      if (vtTelefone()) {
        float livre = vtFim() - vtInicio();
        w = fminf(w, livre); h = w * 238.0f / 424.0f;
        cols = (int)((livre + VT_GAP_X) / (w + VT_GAP_X));
        if (cols < 1) cols = 1;
        if (cols > 3) cols = 3;
      }
      float passoY = VT_SAGA_TRILHA + h + 108.0f;
      for (i = 0; i < n; i++)
        cel(i, (i % cols) * (w + VT_GAP_X), VT_SAGA_TRILHA + (i / cols) * passoY, w, h, i / cols, i % cols);
      break; }
    case VT_LAY_DECADAS: {
      // One section per decade: the header and then six posters per row.
      int cols = 6;
      float w = (VT_CW - 5.0f * VT_GAP_X) / 6.0f;
      if (vtTelefone()) {
        cols = VT_COLS < 6 ? VT_COLS : 6;
        w = (vtFim() - vtInicio() - (cols - 1) * VT_GAP_X) / cols;
      }
      float h = w * 1.5f, passoY = h + 56.0f;
      float y = 0.0f;
      int lin = -1, col = 0, dec = -1;
      for (i = 0; i < n; i++) {
        int d = decadaDe(i);
        if (i == 0 || d != dec) {
          if (i) y += passoY;              // closes the last row of the previous section
          dec = d; col = 0; lin++;
          if (decN < VT_DEC_MAX) { decAno[decN] = d; decQtd[decN] = 0; decY[decN] = y; decN++; }
          y += VT_DEC_H;
        } else if (col == cols) { col = 0; lin++; y += passoY; }
        if (decN) decQtd[decN - 1]++;
        cel(i, col * (w + VT_GAP_X), y, w, h, lin, col);
        col++;
      }
      break; }
    case VT_LAY_MURAL: {
      // Blocks of five: one large (2x2) and four small, the large one switching side on each block. Top row: the large one and the two small ones at the top; bottom row: the other two.
      // Solve the five-tile block from available width: big = two rows + gap.
      float g = VT_GAP_X,
            sh = (vtFim() - vtInicio() - (2.0f + 16.0f / 9.0f) * g) / (64.0f / 9.0f),
            sw = sh * 16.0f / 9.0f,
            bh = 2.0f * sh + g, bw = bh * 16.0f / 9.0f, folga = 28.0f;
      for (i = 0; i < n; i++) {
        int b = i / 5, k = i % 5;
        float y = b * (bh + g + folga);
        if (!(b & 1)) {
          if (k == 0) cel(i, 0, y, bw, bh, 2 * b, 0);
          else { int q = k - 1; cel(i, bw + g + (q & 1) * (sw + g), y + (q >> 1) * (sh + g), sw, sh,
                                   2 * b + (q >> 1), 1 + (q & 1)); }
        } else {
          if (k == 2) cel(i, 2 * (sw + g), y, bw, bh, 2 * b, 2);
          else { int q = k < 2 ? k : k - 1;
                 cel(i, (q & 1) * (sw + g), y + (q >> 1) * (sh + g), sw, sh, 2 * b + (q >> 1), q & 1); }
        }
      }
      break; }
    default: {  // GRADE: preserva o recuo da rail fixa (#359).
      int cols = VT_COLS;
      CatItem first;
      int channel = n > 0 && viewItem(0, &first) &&
        (!strcmp(first.tipo, "tv") || !strcmp(first.tipo, "channel") ||
         !strcmp(first.tipo, "channels") || !strcmp(first.tipo, "live") || !strcmp(first.tipo, "iptv"));
      float h = channel ? VT_CARD_W * 9.0f / 16.0f : VT_CARD_H;
      for (i = 0; i < n; i++)
        cel(i, (i % cols) * (VT_CARD_W + VT_GAP_X), (i / cols) * (h + VT_GRADE_GAP_Y),
            VT_CARD_W, h, i / cols, i % cols);
      break; }
  }
  celN = n; celLay = lay;
  celTelefone = vtTelefone(); celAreaW = vtFim() - vtInicio(); celTelaH = NV_TELA_H;
  if (foco >= n) foco = n ? n - 1 : 0;
  if (lay == VT_LAY_SAGA || listaDePessoa()) { contarVistos(n); vistosEm = SDL_GetTicks(); }
}
static int precisaMontar(int n);
static int atualizarGrade(void) {
  unsigned revisao = desc_vertudo_revisao();
  int n = nItens(), mudou = gradeRevisaoValida && gradeRevisao != revisao;
  if (n > VT_MAX) n = VT_MAX;
  if (mudou) {
    int acrescentou = lay == VT_LAY_FLUXO && orderN > 0 &&
                      n >= orderN && fluxoChavesN == orderN;
    for (int i = 0; acrescentou && i < fluxoChavesN; i++) {
      CatItem it;
      if (!itemDaLista(i, &it) || !mesmaChave(&fluxoChaves[i], &it)) acrescentou = 0;
    }
    if (!acrescentou) orderN = -1;
    celLay = -1;
    ctxhold_cancelar(&hold);
  }
  if (lay == VT_LAY_FLUXO && fluxoPendente &&
      (desc_vertudo_fim() || desc_vertudo_erro())) {
    ordenar(n); celLay = -1;
  }
  if (precisaMontar(n)) { montar(n); focoLembrado = -1; }
  if (mudou && (focoChave.id[0] || focoChave.tmdb > 0)) {
    for (int i = 0; i < n; i++) {
      CatItem it;
      if (viewItem(i, &it) && mesmaChave(&focoChave, &it)) { foco = i; break; }
    }
  }
  if (lay == VT_LAY_FLUXO && (!gradeRevisaoValida || mudou)) {
    for (int i = 0; i < n; i++) {
      CatItem it;
      guardarChave(&fluxoChaves[i], itemDaLista(i, &it) ? &it : NULL);
    }
    fluxoChavesN = n;
  }
  gradeRevisao = revisao; gradeRevisaoValida = 1;
  lembrarFoco();
  return n;
}
// The neighbour in row `lin` (above or below) with the centre nearest the centre of the focused item. The rows are contiguous in index in every display.
static int precisaMontar(int n) {
  return celLay != lay || celN != n || celTelefone != vtTelefone() ||
    ((vtTelefone() || lay == VT_LAY_MURAL || lay == VT_LAY_FLUXO || lay == VT_LAY_LINHA || lay == VT_LAY_FILEIRAS) &&
     (celAreaW != vtFim() - vtInicio() || celTelaH != NV_TELA_H));
}
static int vizinhoNaLinha(int n, int lin) {
  float cx = celX[foco] + celW[foco] * 0.5f, melhor = 1e9f;
  int achou = -1;
  for (int i = 0; i < n; i++) {
    float d;
    if (celLin[i] != lin) { if (celLin[i] > lin) break; continue; }
    d = fabsf(celX[i] + celW[i] * 0.5f - cx);
    if (d < melhor) { melhor = d; achou = i; }
  }
  return achou;
}
// Casa (2026-12-18): Fileiras up/down: the card of row `lin` that lands nearest to the focused one ON SCREEN (each row has its own scroll).
static int filVizinho(int n, int lin) {
  float cx, melhor = 1e9f;
  int achou = -1;
  if (lin < 0 || lin >= VT_FIL_MAX) return -1;
  cx = celX[foco] + celW[foco] * 0.5f - filAlvo[celLin[foco] < VT_FIL_MAX ? celLin[foco] : 0];
  for (int i = 0; i < n; i++) {
    float d;
    if (celLin[i] != lin) { if (celLin[i] > lin) break; continue; }
    d = fabsf(celX[i] + celW[i] * 0.5f - filAlvo[lin] - cx);
    if (d < melhor) { melhor = d; achou = i; }
  }
  return achou;
}
// The "Exibição" button lives in the tab strip: cursor = nAbas.
static int nAbas(void) {
  return collection && collection->nSources > 1 && lay != VT_LAY_VITRINE ? collection->nSources : 0;
}

// --- TAB STYLE (#205, Ajustes > Home > "Estilo das abas") -----------------------
// Owner's request: "other options too, more elegant, either a dropdown (Movies or TV Shows and then the options), the bar centred at the top, or pages with a carousel effect". Each style is only the drawing plus what the D-pad does on the header; the model is the usual one (tabFocus, tabCursor, source), so the grid, the panel and the rest of the page do not know which style is on.
//   Chips   cursor = the tab; a row of pills (the usual one).
//   Menu    cursor = [Filmes] [Séries] [catalog v]; OK on the catalog opens the list.
//   Bar     cursor = the tab; glass pill in the centre at the top, the highlight slides.
//   Pages   cursor = the page; Left/Right change page immediately.
// In all of them cursor == cabN() and the "Exibição" button.
enum { VT_AB_CHIPS, VT_AB_MENU, VT_AB_BARRA, VT_AB_PAGINAS, VT_AB_TOPO };
static int estiloAbas(void) {
  int e = ajustes_abas_estilo();
  return nAbas() && e > VT_AB_CHIPS && e <= VT_AB_TOPO ? e : VT_AB_CHIPS;
}
static int abaSerie(int i) { return !strcmp(collection->sources[i].type, "series"); }
// Only the first level (Filmes/Séries) appears when the collection has both types.
static int doisTipos(void) {
  int f = 0, s = 0;
  for (int i = 0; collection && i < collection->nSources; i++) { if (abaSerie(i)) s = 1; else f = 1; }
  return f && s;
}
// Os catalogos de um tipo (serie 0/1), em ordem; devolve quantos.
static int abasDoTipo(int serie, int *idx) {
  int n = 0;
  for (int i = 0; collection && i < collection->nSources; i++) if (abaSerie(i) == serie) idx[n++] = i;
  return n;
}
// How many cursor positions there are before the "Exibição" button.
static int cabN(void) {
  if (estiloAbas() == VT_AB_MENU) return doisTipos() ? 3 : 1;
  return nAbas();
}
static int cursorInicial(void) {
  if (estiloAbas() == VT_AB_MENU) return cabN() - 1;   // o botao do catalogo
  return nAbas() ? source : 0;
}
static void abasReiniciar(void) {
  ddAberto = ddCursor = 0; ddAnim = pgSlide = 0.0f; barraW = -1.0f;
  capW = -1.0f; capA = 0.0f;
}
// The focus capsule on the usual tabs: it chases the tab under the cursor with the spring of the rest of the focus (NV_MOLA_FOCO), instead of lighting up and going out in place (the "all a bit stiff" of Netflix on the TCL). In the other styles it stays out.
static void abasCapsulaAtualizar(float dt) {
  int est = estiloAbas();
  float alvoA = collection && tabFocus && tabCursor < cabN() &&
                (est == VT_AB_CHIPS || est == VT_AB_TOPO) ? 1.0f : 0.0f;
  capA = anim_mola(capA, alvoA, dt, alvoA > capA ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  if (capW < 0.0f) { capX = capAlvoX; capW = capAlvoW; }
  else { capX = anim_mola(capX, capAlvoX, dt, NV_MOLA_FOCO * 0.6f);
         capW = anim_mola(capW, capAlvoW, dt, NV_MOLA_FOCO * 0.6f); }
}
static void alternarEstiloAbas(void) {
  ajustes_definir_abas_estilo((ajustes_abas_estilo() + 1) % (VT_AB_TOPO + 1));
  abasReiniciar(); tabRol = 0;
  tabFocus = 1; tabCursor = cabN() + 1;
}
#define VT_DD_RH 48.0f   // linha do menu suspenso
// WINDOW OF THE DROPDOWN MENU (#205): with 16 catalogs the list stopped past the foot of the screen and the focus vanished when going down. The height is taken from the usable space and the window follows the cursor; it returns in *vis how many rows fit.
static int ddJanela(int n, int cursor, float py, int *vis) {
  int v = (int)((NV_TELA_H - py - 24.0f - 12.0f) / VT_DD_RH), base;
  if (v < 1) v = 1;
  if (v > n) v = n;
  *vis = v;
  base = v < n ? cursor - v + 1 : 0;
  if (base < 0) base = 0;
  if (base > n - v) base = n - v;
  return base;
}
// Pages: changing page opens the source; the slide belongs only to the new page.
static void irPagina(int novo) {
  pgSlide = anim_politica_reduzida ? 0.0f : (novo > source ? 1.0f : -1.0f);
  source = novo; openSource();
}
// Dropdown menu: OK on a type button picks the first catalog of that type (if the type is already the open source's, it keeps it) and opens the list; OK on a catalog opens it.
static void menuOk(void) {
  int cat = cabN() - 1, idx[COL_SOURCE_MAX], n;
  if (tabCursor < cat) {
    n = abasDoTipo(tabCursor, idx);
    if (!n) return;
    if (abaSerie(source) != tabCursor) { source = idx[0]; openSource(); }
    tabCursor = cat;
  }
  n = abasDoTipo(abaSerie(source), idx);
  if (n < 2) { tabFocus = 0; if (desc_vertudo_erro()) desc_vertudo_mais(); return; }
  ddAberto = 1; ddCursor = 0;
  for (int i = 0; i < n; i++) if (idx[i] == source) ddCursor = i;
}
static void ddEvento(SDL_Keycode k) {
  int idx[COL_SOURCE_MAX], n = abasDoTipo(abaSerie(source), idx);
  if (k == SDLK_UP) { if (ddCursor > 0) ddCursor--; }
  else if (k == SDLK_DOWN) { if (ddCursor < n - 1) ddCursor++; }
  else if (k == SDLK_LEFT || k == SDLK_RIGHT) ddAberto = 0;
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    ddAberto = 0;
    if (ddCursor < n && (idx[ddCursor] != source || desc_vertudo_erro())) { source = idx[ddCursor]; openSource(); }
    tabFocus = 0;
  }
}

// --- SHOWCASE ----------------------------------------------------------------
//
// Request from a user (Reddit): "can the collection view be like a home screen with a hero poster? Tabs are not the best view". The Showcase is the Home in miniature: the highlight of the focused title at the top (the same art, logo, meta and synopsis as the Home highlight) and, below, ONE ROW PER TAB of the collection, with the posters of the Home rows. Without tabs, the rows come from the catalog itself: by type (films and series mixed) or by decade.
//
// DATA. Up to three sources read their first pages in parallel; each one publishes to its own row as soon as it answers. The grid keeps its own reader and its own paging. What is left is a copy of up to VIT_LIN_MAX x VIT_ITENS CatItems. Collection row metadata has no fixed cap; scrolling reloads rows outside this bounded item cache.
//
// COST ON THE TV: the same as the Home with the focus on the rows. ONE full-screen art (the highlight's, in the GFX_HERO_CHEIO layer) and the posters; no blur pass. During the 250 ms of a highlight change the previous art stays underneath (two layers, only there, as the Home does).
#define VIT_LIN_MAX 12
#define VIT_ITENS   20   // cap per row (the space the buffer reserves)
#define VIT_ITENS_FRACA 12   // TV with little RAM or a weak GPU: buffer about 40% smaller
// Items per row IN FORCE, fixed when the buffer is born (vitIniciar).
static int vitCap = VIT_ITENS;
enum { VIT_PEND = 0, VIT_CARREGANDO, VIT_PRONTA, VIT_VAZIA };
typedef struct { char nome[96]; int n, brutoN, extraN, estado, semFonte, mais, pagina, grupo, porTipo; } VitLin;
static VitLin *vitLin;
static int vitLinCap;
static CatItem *vitBuf;
// Keeps the original first row. If it has watched films, it keeps up to another row of candidates already received to fill the visible slots. The extra reserve is only allocated where there are slots; it never triggers a new request.
static CatItem **vitExtra;
static short (*vitVis)[VIT_ITENS];
static unsigned vitRevisao;
static int vitOcultar = -1, vitProjetoSujo;
static VtChave vitFocoChave;
static int vitN, vitMulti, vitCarga, vitFR, vitFC, vitMexeu, vitUnicoN = -1;
static int *vitColLemb;
static Uint32 vitNomeEm, vitReleEm;
static float vitScroll, vitScrollV, *vitSx, *vitSv;
// The highlight: what is on screen, what left, and what the focus asks for.
static int vitHeroAtual = -1, vitHeroAnt = -1, vitHeroDes = -1;
static Uint32 vitHeroDesde;
static float vitHeroEntra = 1.0f;

// Each row has its own request; the unique catalog of "Ver tudo" stays separate. The screen and the thread each hold one reference. Closing or switching does not wait for the network, and abandoned requests keep counting against the global limit of three requests.
#define VIT_PEDIDOS_MAX 3
typedef struct {
  int refs, pronto, atual, limite;
  unsigned geracao;
  NvPerfilSessao sessao;
  ColSource fonte;
  char base[NV_ADDON_URL_MAX];
  DescColecaoResultado resultado;
  CatItem itens[];
} VitPedido;
static VitPedido **vitPedidos;
static ColSource *vitFontes;
static char (*vitBases)[NV_ADDON_URL_MAX], vitColecaoChave[160];
static unsigned vitGeracao, vitColecoesRev;
static Uint32 *vitRetentarEm;
static unsigned char *vitDesligada;
static NvPerfilSessao vitSessao;
static pthread_mutex_t vitPedidosTrava = PTHREAD_MUTEX_INITIALIZER;
static int vitEmVoo;
// The explicit continuation keeps the existing page reader. Its slot is only released when that thread finishes, even if the screen has already been closed.
static int vitManualFonte = -1, vitManualVivo;
static unsigned char *vitManualPendente;
static unsigned vitManualGeracao;
static NvPerfilSessao vitManualSessao;
static ColSource vitManualCopia;
static char vitManualBase[NV_ADDON_URL_MAX];
static Uint32 vitManualDesde;

static void vitManualLiberarSlot(void) {
  if (vitManualVivo && !desc_vertudo_carregando()) {
    pthread_mutex_lock(&vitPedidosTrava); vitEmVoo--; pthread_mutex_unlock(&vitPedidosTrava);
    vitManualVivo = 0;
  }
}

static void vitPedidoSoltar(VitPedido *p) {
  if (p && __atomic_sub_fetch(&p->refs, 1, __ATOMIC_ACQ_REL) == 0) free(p);
}
static void vitCancelar(void) {
  vitGeracao++;
  vitManualFonte = -1;
  if (vitLinCap) memset(vitManualPendente, 0, (size_t)vitLinCap * sizeof *vitManualPendente);
  vitManualLiberarSlot();
  for (int r = 0; r < vitLinCap; r++) {
    VitPedido *p = vitPedidos[r]; vitPedidos[r] = NULL;
    vitPedidoSoltar(p);
  }
}
static void *vitPedidoLer(void *u) {
  VitPedido *p = u;
  p->atual = desc_colecao_inicial(&p->fonte, p->base, p->sessao,
                                 p->itens, p->limite, &p->resultado);
  __atomic_store_n(&p->pronto, 1, __ATOMIC_RELEASE);
  pthread_mutex_lock(&vitPedidosTrava);
  vitEmVoo--;
  pthread_mutex_unlock(&vitPedidosTrava);
  vitPedidoSoltar(p);
  return NULL;
}
static int vitPedidoLargar(int r) {
  pthread_t fio;
  VitPedido *p;
  pthread_mutex_lock(&vitPedidosTrava);
  if (vitEmVoo >= VIT_PEDIDOS_MAX) { pthread_mutex_unlock(&vitPedidosTrava); return 0; }
  vitEmVoo++;
  pthread_mutex_unlock(&vitPedidosTrava);
  p = calloc(1, sizeof *p + sizeof(CatItem) * (size_t)(2 * vitCap));
  if (p) {
    p->refs = 2; p->limite = vitCap; p->geracao = vitGeracao;
    p->sessao = vitSessao; p->fonte = vitFontes[r];
    snprintf(p->base, sizeof p->base, "%s", vitBases[r]);
    if (pthread_create(&fio, NULL, vitPedidoLer, p) == 0) {
      vitPedidos[r] = p; vitLin[r].estado = VIT_CARREGANDO;
      pthread_detach(fio);
      printf("[vertudo] vitrine: fonte %d iniciada\n", r + 1);
      return 1;
    }
    free(p);
  }
  pthread_mutex_lock(&vitPedidosTrava); vitEmVoo--; pthread_mutex_unlock(&vitPedidosTrava);
  return -1;
}
static int vitManualLargar(int r, Uint32 agora) {
  vitManualLiberarSlot();
  if (vitManualFonte >= 0 || vitManualVivo || desc_vertudo_carregando()) return 0;
  pthread_mutex_lock(&vitPedidosTrava);
  if (vitEmVoo >= VIT_PEDIDOS_MAX) { pthread_mutex_unlock(&vitPedidosTrava); return 0; }
  vitEmVoo++;
  pthread_mutex_unlock(&vitPedidosTrava);
  vitManualVivo = 1; vitManualFonte = r; vitManualPendente[r] = 0;
  vitManualGeracao = vitGeracao; vitManualSessao = vitSessao;
  vitManualCopia = vitFontes[r];
  snprintf(vitManualBase, sizeof vitManualBase, "%s", vitBases[r]);
  vitManualDesde = agora ? agora : 1u;
  source = r; carregarFonte(); vitLin[r].estado = VIT_CARREGANDO;
  return 1;
}
#ifdef NV_TOUCH_UI
// A target belongs to the rendered title and projection, never just a row index.
static VtChave (*vitPonteiroChave)[VIT_ITENS];
static unsigned char (*vitPonteiroVisivel)[VIT_ITENS];
static unsigned char *vitPonteiroTudoVisivel;
static int vitPonteiroGeracao, vitPonteiroPronto;
static uint64_t vitPonteiroSessao;
static ToqueRolagem vitToqueY, *vitToqueX;
static int vitToqueLinha = -1, vitToqueGeracao;
static void vitPonteiroInvalidar(int reiniciarRolagem) {
  vitPonteiroGeracao = vitPonteiroGeracao == INT_MAX ? 1 : vitPonteiroGeracao + 1;
  vitPonteiroPronto = 0;
  if (reiniciarRolagem) {
    vitToqueLinha = -1; vitToqueGeracao = 0;
    memset(&vitToqueY, 0, sizeof vitToqueY);
    memset(vitToqueX, 0, (size_t)vitLinCap * sizeof *vitToqueX);
  } else if (vitToqueGeracao) vitToqueGeracao = vitPonteiroGeracao;
  memset(vitPonteiroVisivel, 0, (size_t)vitLinCap * sizeof *vitPonteiroVisivel);
  memset(vitPonteiroTudoVisivel, 0, (size_t)vitLinCap * sizeof *vitPonteiroTudoVisivel);
}
#endif


static CatItem *vitItem(int r, int c) {
  if (!vitBuf || r < 0 || r >= vitN || c < 0 || c >= vitLin[r].n) return NULL;
  int i = vitVis[r][c];
  return i < vitCap ? &vitBuf[(r % VIT_LIN_MAX) * vitCap + i] : &vitExtra[r][i - vitCap];
}
static CatItem *vitChave(int k) { return k < 0 ? NULL : vitItem(k / vitCap, k % vitCap); }
static int vitTemVerTudo(int r) { return r >= 0 && r < vitN && vitLin[r].n > 0 && !vitLin[r].semFonte; }
static int vitColunas(int r) { return vitLin[r].n + vitTemVerTudo(r); }
static int vitPaginaFonte(void) {
  return lay == VT_LAY_VITRINE && vitMulti ? vitLin[source].pagina :
         (collection->sources[source].prov[0] ? 1 : 0);
}
static int vitMaisLinha(void) {
  for (int r = 0; r < vitN; r++)
    if (vitLin[r].mais && !vitLin[r].n) return r;
  return vitN;
}
static void vitFocarLinha(int linha) { vitFR = linha; vitFC = 0; }
static void vitFocarMais(void) { vitFocarLinha(vitMaisLinha()); }
static int vitTemMaisVistos(void) {
  return vitMaisLinha() < vitN;
}
static void vitPedirMais(void) {
  if (vitFR >= vitN || !vitLin[vitFR].mais) return;
  vitLin[vitFR].mais = 0;
  if (vitMulti) {
    vitManualPendente[vitFR] = 1;
    vitLin[vitFR].estado = VIT_PEND;
    return;
  }
  if ((!vitMulti || source == vitFR) && !desc_vertudo_carregando()) {
    vitCarga = vitFR; vitLin[vitFR].estado = VIT_CARREGANDO;
    desc_vertudo_mais();
  } else vitLin[vitFR].estado = VIT_PEND;
}
static int vitTemItens(void) {
  for (int r = 0; r < vitN; r++) if (vitLin[r].n > 0) return 1;
  return 0;
}
// The row with items nearest to `r` in direction `d` (+1 / -1); -1 if there is none.
static int vitLinhaVizinha(int r, int d) {
  for (r += d; r >= 0 && r < vitN; r += d)
    if (vitLin[r].n > 0 || vitLin[r].mais ||
        (vitMulti && (vitLin[r].estado == VIT_PEND || vitLin[r].estado == VIT_CARREGANDO))) return r;
  return -1;
}
static void vitFocoInicial(void) {
  if (vitFR < vitN && vitLin[vitFR].mais && !vitLin[vitFR].n) return;
  if (vitLin[vitFR < vitN ? vitFR : 0].n > 0 && vitFR < vitN) return;
  for (int r = 0; r < vitN; r++) if (vitLin[r].n > 0) { vitFR = r; vitFC = 0; return; }
}
static void vitLembrarFoco(void) { guardarChave(&vitFocoChave, vitItem(vitFR, vitFC)); }
static void vitProjetar(void) {
  int ocultar = ajustes_ocultar_filmes_vistos();
  unsigned revisao = cat_revisao_itens();
  if (!vitProjetoSujo && ocultar == vitOcultar && (!ocultar || revisao == vitRevisao)) return;
  int linha = vitFR, coluna = vitFC;
  int noTudo = vitTemVerTudo(linha) && coluna == vitLin[linha].n;
  for (int r = 0; r < vitN; r++) {
    VitLin *l = &vitLin[r];
    int antesN = l->n;
    short antesVis[VIT_ITENS];
    memcpy(antesVis, vitVis[r], sizeof antesVis);
    int lembradoTudo = vitTemVerTudo(r) && vitColLemb[r] == l->n;
    int lembrado = vitColLemb[r] < l->n ? vitVis[r][vitColLemb[r]] : -1;
    l->n = 0;
    for (int i = 0; i < l->brutoN + (ocultar ? l->extraN : 0) && l->n < vitCap; i++) {
      int bruto = i < l->brutoN ? i : vitCap + i - l->brutoN;
      CatItem *it = bruto < vitCap ? &vitBuf[(r % VIT_LIN_MAX) * vitCap + bruto] : &vitExtra[r][bruto - vitCap];
      if (ocultar && desc_filme_visto(it)) continue;
      vitVis[r][l->n] = (short)bruto;
      if (bruto == lembrado) vitColLemb[r] = l->n;
      l->n++;
    }
    if (lembradoTudo && vitTemVerTudo(r)) vitColLemb[r] = l->n;
    else if (vitColLemb[r] >= vitColunas(r)) vitColLemb[r] = l->n ? l->n - 1 : 0;
    // Receiving another row/page must not cancel an unchanged mobile swipe.
    int manter = vtTelefone() && l->n >= antesN;
    for (int i = 0; manter && i < antesN; i++)
      if (antesVis[i] != vitVis[r][i]) manter = 0;
    if (!manter) vitSx[r] = vitSv[r] = 0.0f;
  }
  vitFR = linha < vitN ? linha : (vitN ? vitN - 1 : 0);
  vitFC = coluna;
  // Searches the same row first: distinct catalogs can repeat the work.
  int achou = 0;
  for (int passo = 0; !noTudo && passo < vitN && !achou; passo++) {
    int r = (vitFR + passo) % vitN;
    for (int c = 0; c < vitLin[r].n; c++)
      if (mesmaChave(&vitFocoChave, vitItem(r, c))) { vitFR = r; vitFC = c; achou = 1; break; }
  }
  if (vitN && !vitLin[vitFR].n && !vitLin[vitFR].mais &&
      !(vitMulti && (vitLin[vitFR].estado == VIT_PEND || vitLin[vitFR].estado == VIT_CARREGANDO))) {
    int r = vitLinhaVizinha(vitFR, 1);
    if (r < 0) r = vitLinhaVizinha(vitFR, -1);
    if (r >= 0) { vitFR = r; vitFC = vitColLemb[r]; }
  }
  if (!vitN) vitFR = vitFC = 0;
  else if (noTudo && vitTemVerTudo(vitFR)) vitFC = vitLin[vitFR].n;
  else if (vitFC >= vitColunas(vitFR)) vitFC = vitLin[vitFR].n ? vitLin[vitFR].n - 1 : 0;
  // The highlight indices belonged to the previous projection; they must not let a hidden film appear in the hero nor point to the neighbour that took its place.
  vitHeroAtual = vitHeroAnt = vitHeroDes = -1; vitHeroEntra = 1.0f;
  vitOcultar = ocultar; vitRevisao = revisao; vitProjetoSujo = 0;
  vitLembrarFoco();
#ifdef NV_TOUCH_UI
  vitPonteiroInvalidar(0);
#endif
}

// The text of each tab: the same as the tab bar (see the note in themeHeader).
static void rotulosAbas(char (*rot)[180]) {
  int n = collection->nSources;
  char (*nomeAba)[128] = calloc((size_t)n, sizeof *nomeAba);
  if (!nomeAba) return;
  for (int i = 0; i < n; i++) {
    const ColSource *s = &collection->sources[i];
    col_nome_fonte(s, desc_nome_catalogo(baseDaFonte(s), s->type, s->catId), nomeAba[i], sizeof nomeAba[i]);
    if (!strcasecmp(nomeAba[i], collection->title)) nomeAba[i][0] = 0;
  }
  for (int i = 0; i < n; i++) {
    const ColSource *s = &collection->sources[i];
    const char *tipo = i18n(!strcmp(s->type, "series") ? "Séries" : "Filmes");
    int repete = 0;
    for (int j = 0; j < n && nomeAba[i][0]; j++) if (j != i && !strcmp(nomeAba[i], nomeAba[j])) repete = 1;
    if (!nomeAba[i][0]) snprintf(rot[i], 180, "%s", tipo);
    else if (repete) snprintf(rot[i], 180, "%s · %s", nomeAba[i], tipo);
    else snprintf(rot[i], 180, "%s", nomeAba[i]);
  }
  free(nomeAba);
}
static void vitNomes(void) {
  if (!vitMulti || !collection) return;
  char (*rot)[180] = calloc((size_t)vitN, sizeof *rot);
  if (!rot) return;
  rotulosAbas(rot);
  for (int r = 0; r < vitN; r++) snprintf(vitLin[r].nome, sizeof vitLin[r].nome, "%s", rot[r]);
  free(rot);
}

// Only row metadata grows with the collection. Item storage stays at 12 rows.
static int vitReservar(int n) {
  if (n <= vitLinCap) return 1;
#define VIT_RESERVAR(p) do { \
    void *novo = realloc(p, (size_t)n * sizeof *p); \
    if (!novo) return 0; \
    p = novo; \
    memset(p + vitLinCap, 0, (size_t)(n - vitLinCap) * sizeof *p); \
  } while (0)
  VIT_RESERVAR(vitLin); VIT_RESERVAR(vitExtra); VIT_RESERVAR(vitVis);
  VIT_RESERVAR(vitColLemb); VIT_RESERVAR(vitSx); VIT_RESERVAR(vitSv);
  VIT_RESERVAR(vitPedidos); VIT_RESERVAR(vitFontes); VIT_RESERVAR(vitBases);
  VIT_RESERVAR(vitRetentarEm); VIT_RESERVAR(vitDesligada); VIT_RESERVAR(vitManualPendente);
#ifdef NV_TOUCH_UI
  VIT_RESERVAR(vitPonteiroChave); VIT_RESERVAR(vitPonteiroVisivel);
  VIT_RESERVAR(vitPonteiroTudoVisivel); VIT_RESERVAR(vitToqueX);
#endif
#undef VIT_RESERVAR
  vitLinCap = n;
  return 1;
}

static void vitIniciar(void) {
  vitCancelar();
  int linhas = collection && collection->nSources > VIT_LIN_MAX ? collection->nSources : VIT_LIN_MAX;
  if (!vitReservar(linhas)) { lay = VT_LAY_GRADE; celLay = -1; carregarFonte(); return; }
  vitSessao = nv_perfil_sessao_ler();
  vitColecoesRev = col_revisao();
  vitColecaoChave[0] = 0;
  if (collection) col_chave_pasta(collection, vitColecaoChave, sizeof vitColecaoChave);
#ifdef NV_TOUCH_UI
  vitPonteiroInvalidar(1);
  vitPonteiroSessao = perfis_sessao_geracao();
#endif
  if (!vitBuf) {
    // RAM <= 1.5 GB (MemTotal/deviceMemory) or weak GPU: 12 items per row.
    long memMb = 0; int mb = 0, fixo = 0, slots = 0;
    tex_orcamento_info(&mb, &memMb, &fixo, &slots);
    vitCap = (memMb > 0 && memMb <= 1536) || ptv_gpu_fraca_atual() ? VIT_ITENS_FRACA : VIT_ITENS;
    vitBuf = calloc((size_t)VIT_LIN_MAX * vitCap, sizeof(CatItem));
  }
  memset(vitLin, 0, (size_t)vitLinCap * sizeof *vitLin);
  memset(vitRetentarEm, 0, (size_t)vitLinCap * sizeof *vitRetentarEm);
  memset(vitDesligada, 0, (size_t)vitLinCap * sizeof *vitDesligada);
  for (int r = 0; r < vitLinCap; r++) { free(vitExtra[r]); vitExtra[r] = NULL; }
  memset(vitVis, 0, (size_t)vitLinCap * sizeof *vitVis);
  memset(&vitFocoChave, 0, sizeof vitFocoChave);
  vitOcultar = -1; vitProjetoSujo = 1;
  memset(vitColLemb, 0, (size_t)vitLinCap * sizeof *vitColLemb);
  memset(vitSx, 0, (size_t)vitLinCap * sizeof *vitSx); memset(vitSv, 0, (size_t)vitLinCap * sizeof *vitSv);
  vitN = 0; vitCarga = 0; vitFR = vitFC = 0; vitMexeu = 0; vitUnicoN = -1;
  vitScroll = vitScrollV = 0.0f;
  vitHeroAtual = vitHeroAnt = vitHeroDes = -1; vitHeroEntra = 1.0f;
  vitNomeEm = vitReleEm = 0;
  if (!vitBuf || !collection) { lay = VT_LAY_GRADE; celLay = -1; carregarFonte(); return; }
  vitMulti = collection->nSources > 1;
  if (vitMulti) {
    vitN = collection->nSources;
    for (int r = 0; r < vitN; r++) {
      vitFontes[r] = collection->sources[r];
      snprintf(vitBases[r], sizeof vitBases[r], "%s", baseDaFonte(&vitFontes[r]));
    }
    vitNomes();
    for (int r = 0; r < vitN; r++) vitLin[r].pagina = collection->sources[r].prov[0] ? 1 : 0;
  } else {
    vitFontes[0] = collection->sources[source];
    snprintf(vitBases[0], sizeof vitBases[0], "%s", baseDaFonte(&vitFontes[0]));
    carregarFonte();
  }
}

// Keeps the first page of the open catalog in row `r`.
static void vitGuardarPagina(int r) {
  int n = semFonte ? 0 : desc_vertudo_n_bruto(), k = 0, vistos = 0, skip = 0;
  vitLin[r].extraN = 0;
  k = vitLin[r].brutoN;
  if (!k) {
    for (; skip < n && k < vitCap; skip++)
      if (desc_vertudo_item_bruto(skip, &vitBuf[(r % VIT_LIN_MAX) * vitCap + k])) k++;
    vitLin[r].brutoN = k;
  }
  for (int i = 0; i < k; i++) vistos += desc_filme_visto(&vitBuf[(r % VIT_LIN_MAX) * vitCap + i]);
  if (vistos && n > skip && !vitExtra[r]) vitExtra[r] = calloc((size_t)vitCap, sizeof(CatItem));
  if (vistos && vitExtra[r]) {
    CatItem it;
    for (int i = skip; i < n && vitLin[r].extraN < vitCap; i++)
      if (desc_vertudo_item_bruto(i, &it) && !desc_filme_visto(&it)) {
        int j;
        for (j = 0; j < k; j++)
          if (it.imdb[0] && !strcmp(it.imdb, vitBuf[(r % VIT_LIN_MAX) * vitCap + j].imdb) &&
              !strcmp(it.tipo, vitBuf[(r % VIT_LIN_MAX) * vitCap + j].tipo)) break;
        if (j == k) vitExtra[r][vitLin[r].extraN++] = it;
      }
  }
  vitLin[r].estado = k ? VIT_PRONTA : VIT_VAZIA;
  vitLin[r].semFonte = semFonte;
  vitLin[r].mais = !semFonte && !desc_vertudo_fim() && !desc_vertudo_erro();
  vitLin[r].pagina = desc_vertudo_pagina();
  vitProjetoSujo = 1;
#ifdef NV_TOUCH_UI
  vitPonteiroInvalidar(0);
#endif
}

// Only the main one publishes: the thread buckets are never the memory that is drawn.
static void vitGuardarInicial(int r, const VitPedido *p) {
  int n = p->resultado.n, extra = p->resultado.extraN;
  if (n < 0) n = 0;
  if (n > vitCap) n = vitCap;
  if (extra < 0) extra = 0;
  if (extra > vitCap) extra = vitCap;
  memcpy(vitBuf + (r % VIT_LIN_MAX) * vitCap, p->itens, sizeof(CatItem) * (size_t)n);
  vitLin[r].brutoN = n; vitLin[r].extraN = 0;
  if (extra && !vitExtra[r]) vitExtra[r] = calloc((size_t)vitCap, sizeof(CatItem));
  if (extra && vitExtra[r]) {
    memcpy(vitExtra[r], p->itens + vitCap, sizeof(CatItem) * (size_t)extra);
    vitLin[r].extraN = extra;
  }
  vitLin[r].estado = n || vitLin[r].extraN ? VIT_PRONTA : VIT_VAZIA;
  vitLin[r].semFonte = 0;
  vitLin[r].pagina = p->resultado.pagina;
  vitLin[r].mais = !p->resultado.erro && p->resultado.mais;
  vitProjetoSujo = 1;
  printf("[vertudo] vitrine: fonte %d recebida: %d titulos, %d reservas%s\n",
         r + 1, n, vitLin[r].extraN, p->resultado.erro ? " (falha)" : "");
}

// WITHOUT TABS: the rows come from the titles read. Mixed types = one row per type; otherwise one per decade (newest first, "no date" last).
static void vitAgrupar(int n) {
  static short chave[VT_MAX];
  static CatItem tmp;
  int chaves[VIT_LIN_MAX + 1], nc = 0, filmes = 0, series = 0;
  int focoTudo = vitTemVerTudo(vitFR) && vitFC == vitLin[vitFR].n;
  char focoNome[96] = "";
  if (focoTudo) snprintf(focoNome, sizeof focoNome, "%s", vitLin[vitFR].nome);
#ifdef NV_TOUCH_UI
  // Later pages can insert a new decade before existing rows. Touch positions
  // belong to those groups, not to the array slots they happened to occupy.
  struct { char nome[96]; float x, v; int coluna, livre, n; VtChave itens[VIT_ITENS]; } antes[VIT_LIN_MAX];
  int antesN = vtTelefone() ? vitN : 0, ancora = -1, gesto = vitToqueLinha;
  VtChave focoAntes; guardarChave(&focoAntes, vitItem(vitFR, vitFC));
  for (int r = 0; r < antesN; r++) {
    snprintf(antes[r].nome, sizeof antes[r].nome, "%s", vitLin[r].nome);
    antes[r].x = vitSx[r]; antes[r].v = vitSv[r];
    antes[r].coluna = vitColLemb[r]; antes[r].livre = vitToqueX[r].livre;
    antes[r].n = vitLin[r].n;
    for (int c = 0; c < antes[r].n; c++) guardarChave(&antes[r].itens[c], vitItem(r, c));
  }
  if (antesN && vitToqueY.livre) {
    ancora = (int)(vitScroll / vitPasso());
    if (ancora < 0) ancora = 0;
    if (ancora >= antesN) ancora = antesN - 1;
  }
#endif
  if (n > VT_MAX) n = VT_MAX;
  for (int i = 0; i < n; i++)
    if (desc_vertudo_item_bruto(i, &tmp)) { if (!strcmp(tmp.tipo, "series")) series = 1; else filmes = 1; }
  for (int i = 0; i < n; i++) {
    int k;
    chave[i] = -1;
    if (!desc_vertudo_item_bruto(i, &tmp)) continue;
    if (filmes && series) k = !strcmp(tmp.tipo, "series") ? 1 : 0;
    else { int a = nv_ano_meta(tmp.meta); k = a ? a / 10 * 10 : 0; }
    chave[i] = (short)k;
    { int j; for (j = 0; j < nc && chaves[j] != k; j++) {}
      if (j == nc && nc < VIT_LIN_MAX) chaves[nc++] = k; }
  }
  // Order of the rows: types films, series; decades from newest to oldest.
  for (int i = 1; i < nc; i++) {
    int v = chaves[i], j = i;
    int mistos = filmes && series;
    for (; j > 0; j--) {
      int a = chaves[j - 1], antes = mistos ? a > v : (v == 0 ? 0 : (a == 0 ? 1 : a < v));
      if (!antes) break;
      chaves[j] = chaves[j - 1];
    }
    chaves[j] = v;
  }
  memset(vitLin, 0, (size_t)vitLinCap * sizeof *vitLin);
  vitN = nc;
  for (int r = 0; r < nc; r++) {
    VitLin *l = &vitLin[r];
    l->grupo = chaves[r]; l->porTipo = filmes && series;
    if (filmes && series) snprintf(l->nome, sizeof l->nome, "%s", i18n(chaves[r] ? "Séries" : "Filmes"));
    else if (chaves[r]) snprintf(l->nome, sizeof l->nome, i18n("Anos %d"), chaves[r]);
    else snprintf(l->nome, sizeof l->nome, "%s", i18n("Sem data"));
    int vistos = 0;
    for (int i = 0; i < n; i++) {
      if (chave[i] != chaves[r] || !desc_vertudo_item_bruto(i, &tmp)) continue;
      if (l->brutoN < vitCap) {
        vistos += desc_filme_visto(&tmp);
        vitBuf[(r % VIT_LIN_MAX) * vitCap + l->brutoN++] = tmp;
      } else if (vistos && l->extraN < vitCap && !desc_filme_visto(&tmp)) {
        if (!vitExtra[r]) vitExtra[r] = calloc((size_t)vitCap, sizeof(CatItem));
        if (vitExtra[r]) vitExtra[r][l->extraN++] = tmp;
      }
    }
    l->estado = VIT_PRONTA;
  }
  vitProjetoSujo = 1;
  vitProjetar();
  if (vitFR >= vitN) vitFR = vitN ? vitN - 1 : 0;
  if (vitN && vitFC >= vitColunas(vitFR)) vitFC = vitLin[vitFR].n ? vitLin[vitFR].n - 1 : 0;
#ifdef NV_TOUCH_UI
  if (antesN) {
    vitToqueLinha = -1;
    memset(vitToqueX, 0, (size_t)vitLinCap * sizeof *vitToqueX);
    for (int r = 0; r < vitN; r++) {
      vitSx[r] = vitSv[r] = 0.0f; vitColLemb[r] = 0;
      for (int i = 0; i < antesN; i++) if (!strcmp(vitLin[r].nome, antes[i].nome)) {
        int manter = antes[i].n <= vitLin[r].n;
        for (int c = 0; manter && c < antes[i].n; c++)
          if (!mesmaChave(&antes[i].itens[c], vitItem(r, c))) manter = 0;
        vitColLemb[r] = antes[i].n > 0 && antes[i].coluna == antes[i].n ? vitLin[r].n :
                        antes[i].coluna < vitLin[r].n ? antes[i].coluna :
                        (vitLin[r].n ? vitLin[r].n - 1 : 0);
        if (manter) {
          vitSx[r] = antes[i].x; vitSv[r] = antes[i].v;
          vitToqueX[r].livre = antes[i].livre;
          if (i == gesto) vitToqueLinha = r;
        }
        if (i == ancora) { vitScroll += (r - i) * vitPasso(); vitScrollV = 0.0f; }
        break;
      }
    }
    if (gesto >= 0 && vitToqueLinha < 0) vitToqueGeracao = 0;
    for (int r = 0; r < vitN; r++)
      for (int c = 0; c < vitLin[r].n; c++)
        if (mesmaChave(&focoAntes, vitItem(r, c))) { vitFR = r; vitFC = c; r = vitN; break; }
    // The highlight's encoded row/column belongs to the previous grouping.
    vitHeroAtual = vitHeroAnt = vitHeroDes = -1; vitHeroEntra = 1.0f;
  }
  vitPonteiroInvalidar(0);
#endif
  if (focoTudo) for (int r = 0; r < vitN; r++)
    if (!strcmp(vitLin[r].nome, focoNome)) {
      vitFR = r; vitFC = vitColLemb[r] = vitLin[r].n; break;
    }
}

// One step of the load, per frame: the parallel sources, the pages of the unique catalog, and the re-read of the sources whose addon did not yet have an address.
static void vitCarregar(Uint32 agora) {
  if (!vitBuf) return;
  if (!vitMulti) {
    int n = desc_vertudo_n_bruto();
    if (n != vitUnicoN) { vitUnicoN = n; if (n > 0) vitAgrupar(n); }
    for (int r = 0; r < vitN; r++)
      vitLin[r].mais = !semFonte && !desc_vertudo_carregando() &&
                       !desc_vertudo_fim() && !desc_vertudo_erro();
    // The catalog brings 100 per page: asks for more until there is something to group.
    if (n > 0 && n < 300 && !desc_vertudo_carregando() && !desc_vertudo_fim() &&
        !desc_vertudo_erro()) desc_vertudo_mais();
    if (semFonte && baseDaFonte(&collection->sources[source])[0]) vitIniciar();
    return;
  }
  if (!nv_perfil_sessao_atual(vitSessao)) {
    vitCancelar(); aberta = 0; return;
  }
  // The account may replace the sources block while the folder is open. Find it again by key before reading sources; the requests keep copies.
  unsigned revisao = col_revisao();
  int nomesNovos = revisao != vitColecoesRev;
  if (revisao != vitColecoesRev) {
    const ColFolder *atual = NULL;
    for (int i = 0; i < col_n(); i++) {
      const ColFolder *f = col_folder(i);
      char chave[160];
      if (!f) continue;
      col_chave_pasta(f, chave, sizeof chave);
      if (!strcmp(chave, vitColecaoChave)) { atual = f; break; }
    }
    if (!atual) { vitCancelar(); aberta = 0; return; }
    collection = atual; vitColecoesRev = revisao;
  }
  if (collection->nSources > vitLinCap) { vitIniciar(); return; }
  int novas = collection->nSources;
  for (int r = novas; r < vitN; r++) {
    if (vitManualFonte == r) vitManualFonte = -1;
    vitManualPendente[r] = 0;
    vitPedidoSoltar(vitPedidos[r]); vitPedidos[r] = NULL;
    free(vitExtra[r]); vitExtra[r] = NULL;
    memset(&vitLin[r], 0, sizeof vitLin[r]);
  }
  int antigas = vitN;
  vitN = novas;
  // A contiguous window maps to the fixed item buffer without collisions.
  int inicio = vitFR > 2 ? vitFR - 2 : 0;
  if (inicio + VIT_LIN_MAX > vitN) inicio = vitN > VIT_LIN_MAX ? vitN - VIT_LIN_MAX : 0;
  int fim = inicio + VIT_LIN_MAX;
  for (int r = 0; r < vitN; r++) if (r < inicio || r >= fim) {
    vitPedidoSoltar(vitPedidos[r]); vitPedidos[r] = NULL;
    if (vitManualFonte == r) vitManualFonte = -1;
    vitManualPendente[r] = 0;
    free(vitExtra[r]); vitExtra[r] = NULL;
    if (vitLin[r].brutoN || vitLin[r].estado == VIT_CARREGANDO) {
      vitLin[r].n = vitLin[r].brutoN = vitLin[r].extraN = 0;
      vitLin[r].mais = 0; vitLin[r].estado = VIT_PEND;
      vitProjetoSujo = 1;
    }
  }
  if (antigas != vitN) vitProjetoSujo = 1;
  int rever = (Sint32)(agora - vitReleEm) > 1500;
  if (rever) vitReleEm = agora;
  if (rever || nomesNovos || antigas != vitN) vitNomes();
  for (int r = 0; r < vitN; r++) {
    const ColSource *s = &collection->sources[r];
    char base[NV_ADDON_URL_MAX];
    snprintf(base, sizeof base, "%s", baseDaFonte(s));
    if (r >= antigas || memcmp(&vitFontes[r], s, sizeof *s) || strcmp(vitBases[r], base)) {
      if (vitManualFonte == r) vitManualFonte = -1;
      vitManualPendente[r] = 0;
      vitPedidoSoltar(vitPedidos[r]); vitPedidos[r] = NULL;
      free(vitExtra[r]); vitExtra[r] = NULL;
      vitLin[r].n = vitLin[r].brutoN = vitLin[r].extraN = 0;
      vitLin[r].mais = 0; vitLin[r].pagina = s->prov[0] ? 1 : 0;
      vitLin[r].estado = VIT_PEND; vitLin[r].semFonte = 0;
      vitRetentarEm[r] = 0;
      vitDesligada[r] = 2;   // the new source has not been checked yet
      vitFontes[r] = *s;
      snprintf(vitBases[r], sizeof vitBases[r], "%s", base);
      vitProjetoSujo = 1;
    }
    int desligada = !s->prov[0] && base[0] && addons_base_desligada(base);
    if (vitDesligada[r] != desligada) {
      if (vitManualFonte == r) vitManualFonte = -1;
      vitManualPendente[r] = 0;
      vitDesligada[r] = (unsigned char)desligada;
      vitPedidoSoltar(vitPedidos[r]); vitPedidos[r] = NULL;
      free(vitExtra[r]); vitExtra[r] = NULL;
      vitLin[r].n = vitLin[r].brutoN = vitLin[r].extraN = 0;
      vitLin[r].mais = 0; vitLin[r].pagina = s->prov[0] ? 1 : 0;
      vitLin[r].estado = desligada ? VIT_VAZIA : VIT_PEND;
      vitLin[r].semFonte = 0; vitRetentarEm[r] = 0;
      vitProjetoSujo = 1;
    }
    // Turned off in the account: empty, no network and no repeated attempt. Turning it back on only changes this row to pending, including with the folder open.
    if (desligada || r < inicio || r >= fim) continue;
    VitPedido *p = vitPedidos[r];
    if (p && __atomic_load_n(&p->pronto, __ATOMIC_ACQUIRE)) {
      vitPedidos[r] = NULL;
      if (p->geracao == vitGeracao && p->sessao == vitSessao && p->atual &&
          (p->fonte.prov[0] || !addons_base_desligada(p->base)))
        vitGuardarInicial(r, p);
      else {
        vitLin[r].estado = VIT_PEND;
        vitRetentarEm[r] = agora + 1500u;
      }
      vitPedidoSoltar(p);
    }
    VitLin *l = &vitLin[r];
    if (l->semFonte && !rever) continue;
    if (l->semFonte) l->estado = VIT_PEND;
    if (l->estado != VIT_PEND) continue;
    if (vitRetentarEm[r] && (Sint32)(agora - vitRetentarEm[r]) < 0) continue;
    vitRetentarEm[r] = 0;
    int disponivel = s->prov[0]
        ? (!strcmp(s->prov, "tmdb") ? desc_chave_tmdb()[0] != 0 : nuvem_trakt_cliente()[0] != 0)
        : base[0] != 0;
    if (!disponivel) {
      l->estado = VIT_VAZIA; l->semFonte = 1; continue;
    }
    l->semFonte = 0;
    if (vitManualPendente[r]) { vitManualLargar(r, agora); continue; }
    // Casa (2026-12-15): "platform hero slow to load" (owner). The hero comes from the focus row: the other rows wait
    // until it has arrived (or failed, or is waiting to retry), so its catalogue gets the whole bandwidth first.
    if (r != vitFR && vitFR >= inicio && vitFR < fim && vitFR < vitN && !vitDesligada[vitFR] &&
        !vitLin[vitFR].semFonte && !vitRetentarEm[vitFR] && !vitManualPendente[vitFR] && !vitLin[vitFR].n &&
        (vitLin[vitFR].estado == VIT_PEND || vitLin[vitFR].estado == VIT_CARREGANDO)) continue;
    if (vitPedidoLargar(r) < 0) vitRetentarEm[r] = agora + 1500u;
  }
  // The pages requested by the button keep the row's canonical prefix; the other initial requests keep publishing independently.
  if (vitManualFonte >= 0 && !desc_vertudo_carregando() &&
      (desc_vertudo_n_bruto() > 0 || desc_vertudo_fim() || desc_vertudo_erro() || semFonte ||
       (Sint32)(agora - vitManualDesde) > 2500)) {
    int r = vitManualFonte;
    if (r < vitN && vitManualGeracao == vitGeracao &&
        nv_perfil_sessao_atual(vitManualSessao) &&
        !memcmp(&vitManualCopia, &vitFontes[r], sizeof vitManualCopia) &&
        !strcmp(vitManualBase, vitBases[r]) && !vitDesligada[r])
      vitGuardarPagina(r);
    vitManualFonte = -1;
  }
  vitManualLiberarSlot();
  // Keeps the indicator of the first pending row, without serializing the queue.
  for (vitCarga = 0; vitCarga < vitN; vitCarga++)
    if (vitLin[vitCarga].estado == VIT_PEND || vitLin[vitCarga].estado == VIT_CARREGANDO) break;

}

// OPENING A TITLE (the grid and the Showcase). The item is NOT in the global catalog: it came from a page that only this screen read. It goes in through cat_acrescentar so the title screen can open it by index, which is how the whole app works.
static void abrirItem(const CatItem *src) {
  CatItem it = *src;
  // TMDB source item (issue #44): the id is "tmdb:<n>", not imdb. What resolves it is the on-demand path already used by the cast filmography: external_ids -> imdb -> Cinemeta meta -> cat_acrescentar, and the main loop's desc_titulo_pronto opens the detail.
  if (!strncmp(it.imdb, "tmdb:", 5)) {
    desc_pedir_titulo_tmdb(atol(it.imdb + 5), !strcmp(it.tipo, "series") ? "tv" : "movie");
  } else {
    int idx = it.imdb[0] ? cat_indice_por_imdb(it.imdb) : -1;
    if (idx < 0) idx = cat_acrescentar(&it);
    if (idx >= 0) pedAbrir = idx;
  }
}

// The whole source keeps its genre/provider/filters. In the synthetic rows, the same group as the Showcase is projected locally over the pages received.
static int vitAbrirTudo(int r) {
  if (!aberta || lay != VT_LAY_VITRINE || !vitTemVerTudo(r) || !collection ||
      !nv_perfil_sessao_atual(vitSessao) || col_revisao() != vitColecoesRev) return 0;
  int f = vitMulti ? r : source;
  if (f < 0 || f >= collection->nSources) return 0;
  int snapshot = vitMulti ? r : 0;
  if (memcmp(&vitFontes[snapshot], &collection->sources[f], sizeof(ColSource)) ||
      strcmp(vitBases[snapshot], baseDaFonte(&collection->sources[f]))) return 0;
  vitTudoOrigem = collection; vitTudoPasta = *collection;
  vitTudoFonte = collection->sources[f];
  snprintf(vitTudoBase, sizeof vitTudoBase, "%s", baseDaFonte(&vitTudoFonte));
  vitTudoPasta.sources = &vitTudoFonte; vitTudoPasta.nSources = 1;
  vitTudoFonteAntes = source; vitTudoLinha = r;
  snprintf(vitTudoNome, sizeof vitTudoNome, "%s", vitLin[r].nome);
  vitTudoFiltro = vitMulti ? 0 : vitLin[r].porTipo ? 1 : 2;
  vitTudoGrupo = vitLin[r].grupo; vitTudoEscolha = layEscolha; vitTudoSemAuto = semVitrineAuto;
  vitTudoN = 0; vitTudoBruto = vitTudoMaisBruto = -1;
  for (int i = 0; i < vitN; i++)
    if (vitLin[i].estado == VIT_CARREGANDO) vitLin[i].estado = VIT_PEND;
  ctxhold_cancelar(&hold);
  snprintf(titulo, sizeof titulo, "%s", vitTudoNome);
  vitTudo = 1; collection = &vitTudoPasta; source = tabCursor = tabFocus = 0;
  layEscolha = VT_LAY_GRADE; semVitrineAuto = 1;
  openSource();
  return 1;
}
static int vitVoltarTudo(void) {
  if (!vitTudo) return 0;
  const ColFolder *f = vitTudoOrigem;
  if (!nv_perfil_sessao_atual(vitSessao)) { vitTudo = 0; vitCancelar(); aberta = 0; return 1; }
  int mudou = col_revisao() != vitColecoesRev;
  if (mudou) {
    f = NULL;
    for (int i = 0; i < col_n(); i++) {
      const ColFolder *atual = col_folder(i); char chave[160];
      if (!atual) continue;
      col_chave_pasta(atual, chave, sizeof chave);
      if (!strcmp(chave, vitColecaoChave) && !strcmp(atual->id, vitTudoPasta.id)) { f = atual; break; }
    }
  }
  vitTudo = 0; vitTudoTecla = 0;
  if (!f || !f->nSources) { vitCancelar(); aberta = 0; return 1; }
  collection = f; source = vitTudoFonteAntes < f->nSources ? vitTudoFonteAntes : 0;
  layEscolha = vitTudoEscolha; semVitrineAuto = vitTudoSemAuto;
  resolverLayout(); celLay = orderN = -1; tabFocus = exibAberta = ddAberto = 0;
  snprintf(titulo, sizeof titulo, "%s", collection->title);
  // Rebuild after replacement: preview rows still belong to the old sources.
  if (mudou) vitIniciar();
  vitFR = vitTudoLinha < vitN ? vitTudoLinha : 0;
  if (vitMulti) {
    // Tab names can repeat; the return belongs to the source, not to the label.
    for (int r = 0; r < f->nSources && r < vitN; r++)
      if (!memcmp(&f->sources[r], &vitTudoFonte, sizeof vitTudoFonte)) { vitFR = r; break; }
  } else {
    for (int r = 0; r < vitN; r++)
      if (vitLin[r].grupo == vitTudoGrupo && vitLin[r].porTipo == (vitTudoFiltro == 1)) { vitFR = r; break; }
  }
  vitFC = vitLin[vitFR].n; vitColLemb[vitFR] = vitFC; vitMexeu = 1;
  ctxhold_cancelar(&hold);
#ifdef NV_TOUCH_UI
  vitPonteiroInvalidar(0);
#endif
  return 1;
}

static int primeiraFonte(void) {
  for (int i = 0; i < collection->nSources; i++)
    if (collection->sources[i].prov[0] || baseDaFonte(&collection->sources[i])[0]) return i;
  return 0;
}
// THE CHOSEN DISPLAY in the open rail, and it is saved for this folder.
static void escolherExibicao(int prox) {
  if (vitTudo && prox == VT_LAY_VITRINE) { vitVoltarTudo(); return; }
  int antes = lay;
  exibAberta = 0;
  layEscolha = prox; if (!vitTudo && !perftv_enabled) gravarEscolha(collection, prox);
  resolverLayout(); foco = 0; scrollY = velY = 0; filZerar(); armarOnda();
  if (lay != antes && (lay == VT_LAY_VITRINE || antes == VT_LAY_VITRINE)) {
    // The Showcase has no open tab and the other displays need one: the source goes back to the first one that has an address, and the cursor goes to the button.
    source = primeiraFonte(); openSource();
  }
  tabCursor = cabN();   // the "Exibição" button, in any tab style
}

// OK on the collapsed button: opens the rail with the cursor on the open display.
static void abrirSeletor(void) {
  for (int k = 0; k < (int)sizeof LAY_CICLO; k++) if (LAY_CICLO[k] == lay) exibCursor = k;
  // Phone: the open rail is not drawn, so OK switches straight to the next one.
  if (vtTelefone()) { escolherExibicao(LAY_CICLO[(exibCursor + 1) % (int)sizeof LAY_CICLO]); return; }
  exibAberta = 1;
}
// THE NEXT DISPLAY, and it is saved for this folder (perftv shortcut). Part of the saved choice: after "Padrão" comes the first one.
static void alternarExibicao(void) {
  int de = layEscolha >= VT_LAY_AUTO && layEscolha < VT_LAY_N ? layEscolha : lay;
  for (int k = 0; k < (int)sizeof LAY_CICLO; k++)
    if (LAY_CICLO[k] == de) { escolherExibicao(LAY_CICLO[(k + 1) % (int)sizeof LAY_CICLO]); return; }
}

const char *vertudo_perf_tag(void) {
  static const char *const tags[] = {
    "collection-auto", "collection-grid", "collection-timeline", "collection-ranking",
    "collection-saga", "collection-decades", "collection-wall", "collection-showcase",
    "collection-cover-flow", "collection-rows"
  };
  return lay >= 0 && lay < VT_LAY_N ? tags[lay] : "collection-unknown";
}
void vertudo_perf_cycle(void) {
  if (!perftv_enabled) return;
  if (!aberta || !collection) {
    const ColFolder *f = col_folder(0);
    if (!f || !f->nSources) return;
    vertudo_colecao(f);
    layEscolha = VT_LAY_GRADE; resolverLayout();
    source = primeiraFonte(); openSource();
  } else alternarExibicao();
  tabFocus = 0;
}

static void vitEvento(int k) {
  int enter = k == SDLK_RETURN || k == SDLK_KP_ENTER;
  VitLin *l;
  vitProjetar();
  vitMexeu = 1;
  if (tabFocus) {   // the "Exibição" button, above the highlight
    if (k == SDLK_LEFT) { if (tabCursor > cabN()) tabCursor--; else pedMenu = 1; }
    else if (k == SDLK_UP) { if (ajustes_menu_topo()) pedMenu = 1; }
    else if (k == SDLK_DOWN && (vitTemItens() || temMaisVistos())) {
      tabFocus = 0;
      if (!vitTemItens()) vitFocarMais();
    }
    else if (enter) abrirSeletor();   // no tabs, no style button
    return;
  }
  if (vitFR >= vitN) { if (k == SDLK_UP) tabFocus = 1, tabCursor = nAbas(); return; }
  l = &vitLin[vitFR];
  if (k == SDLK_LEFT) { if (vitFC > 0) vitFC--; else pedMenu = 1; }
  else if (k == SDLK_RIGHT) { if (vitFC + 1 < vitColunas(vitFR)) vitFC++; }
  else if (k == SDLK_DOWN) {
    int r = vitLinhaVizinha(vitFR, 1);
    if (r >= 0) { vitColLemb[vitFR] = vitFC; vitFR = r; vitFC = vitColLemb[r]; }
  } else if (k == SDLK_UP) {
    int r = vitLinhaVizinha(vitFR, -1);
    if (r >= 0) { vitColLemb[vitFR] = vitFC; vitFR = r; vitFC = vitColLemb[r]; }
    else tabFocus = 1, tabCursor = cabN();
  } else if (enter) {
    const CatItem *it = vitItem(vitFR, vitFC);
    if (it) abrirItem(it);
    else if (vitFC == l->n && vitTemVerTudo(vitFR)) {
      if (vitAbrirTudo(vitFR)) vitTudoTecla = k;
      return;
    }
    else if (l->mais) carregarMaisVistos(vitFR, 0);
  }
  if (vitFR < vitN && vitFC >= vitColunas(vitFR)) vitFC = vitLin[vitFR].n ? vitLin[vitFR].n - 1 : 0;
  vitLembrarFoco();
}

// Row measurements: those of the Home rows (home_vitrine_medida). The top of the first one is that of the Modern Home; the focused row rises to it and the next one peeks below.
#define VIT_TITULO_H 46.0f
#define VIT_CAB_FOLGA 24.0f   // between the foot of the header and the highlight block
static int vitRedonda(void) {
  char chave[FIL_CHAVE];
  if (!collection) return 0;
  col_chave_pasta(collection, chave, sizeof chave);
  return fil_tipo(chave) == FIL_TIPO_REDONDA;
}
static float vitPasso(void) {
  float w, h, p, rot;
  home_vitrine_medida(&w, &h, &p, &rot, vitRedonda());
  return VIT_TITULO_H + h + rot + 40.0f;
}
// Top of the first row: that of the Home layout (home_vitrine_topo).
static float vitTopo(void) { return home_vitrine_topo(vitPasso()); }

#ifdef NV_TOUCH_UI
static float vitToqueMaxY(void) {
  return fmaxf(0.0f, NV_SHELF_TOP + vitN * vitPasso() - NV_TELA_H + 48.0f);
}
static float vitToqueMaxX(int r) {
  float w, h, passo, rot;
  home_vitrine_medida(&w, &h, &passo, &rot, vitRedonda());
  return fmaxf(0.0f, (vitColunas(r) - 1) * passo + w - (NV_TELA_W - vtInicio() - 48.0f));
}
#endif
static void vitAtualizar(float dt, Uint32 agora) {
  float w, h, passo, rot, alvo;
  vitCarregar(agora);
  vitProjetar();
  if (!vitMexeu) vitFocoInicial();
  vitLembrarFoco();
  // Highlight: the item under the focus; it only changes after 140 ms at rest and with the new art decoded (or after a 700 ms wait), and the new art comes in within 250 ms.
  { int des = !vitItem(vitFR, vitFC) ? -1 : vitFR * vitCap + vitFC;
    CatItem *it = vitChave(des);
    if (des != vitHeroDes) { vitHeroDes = des; vitHeroDesde = agora; }
    if (it && des != vitHeroAtual) {
      Uint32 parado = agora - vitHeroDesde;
      if (vitHeroAtual < 0 || (parado >= 140 && (home_vitrine_arte_pronta(it) || parado >= 700))) {
        vitHeroAnt = vitHeroAtual; vitHeroAtual = des;
        vitHeroEntra = vitHeroAnt < 0 ? 1.0f : 0.0f;
      }
    } else if (!it) { vitHeroAtual = vitHeroAnt = -1; vitHeroEntra = 1.0f; }
    if (vitHeroEntra < 1.0f) {
      vitHeroEntra += dt / 0.25f;
      if (vitHeroEntra >= 1.0f) { vitHeroEntra = 1.0f; vitHeroAnt = -1; }
    } }
  home_vitrine_medida(&w, &h, &passo, &rot, vitRedonda());
  alvo = (float)vitFR * vitPasso();
#ifdef NV_TOUCH_UI
  if (!vtTelefone()) {
    toquerol_limpar(&vitToqueY);
    for (int r = 0; r < vitLinCap; r++) toquerol_limpar(&vitToqueX[r]);
    vitToqueLinha = -1; vitToqueGeracao = 0;
  }
  if (vitToqueY.livre) vitScroll = anim_clamp(vitScroll, 0.0f, vitToqueMaxY());
  else
#endif
  vitScroll = anim_mola2(&vitScrollV, vitScroll, alvo, dt, NV_MOLA2_SCROLL);
  for (int r = 0; r < vitN; r++) {
    // The focused row scrolls until the poster fits with a neighbour in view.
#ifdef NV_TOUCH_UI
    if (vitToqueX[r].livre) vitSx[r] = anim_clamp(vitSx[r], 0.0f, vitToqueMaxX(r));
    else
#endif
    if (r == vitFR)
      vitSx[r] = anim_mola2(&vitSv[r], vitSx[r], vitFC > 1 ? (vitFC - 1) * passo : 0.0f,
                            dt, NV_MOLA2_SCROLL);
  }
}

#ifdef NV_TOUCH_UI
static int vitToqueDono(void) {
  return vtTelefone() && aberta && lay == VT_LAY_VITRINE &&
         perfis_sessao_atual(vitPonteiroSessao);
}
static int vitPonteiroFocar(int i, int geracao) {
  if (!vitToqueDono()) return 0;
  vitProjetar();
  int r = i / VIT_ITENS, c = i % VIT_ITENS;
  if (!vitPonteiroPronto || geracao != vitPonteiroGeracao ||
      r < 0 || r >= vitN || c < 0 || c >= vitLin[r].n ||
      !vitPonteiroVisivel[r][c] || !mesmaChave(&vitPonteiroChave[r][c], vitItem(r, c))) return 0;
  tabFocus = 0; vitFR = r; vitFC = vitColLemb[r] = c; vitMexeu = 1;

  return 1;
}
static void ponteiroVitrine(int i, int geracao) { (void)vitPonteiroFocar(i, geracao); }
static void abrirVitrine(int i, int geracao) {
  // An explicit activation consumes a stale tap; rejecting focus alone would
  // still let the pointer synthesize Return and open the previously focused title.
  if (vitPonteiroFocar(i, geracao)) abrirItem(vitItem(vitFR, vitFC));
}
static int vitPonteiroTudoFocar(int r, int geracao) {
  if (!vitToqueDono()) return 0;
  vitProjetar();
  if (!vitPonteiroPronto || geracao != vitPonteiroGeracao ||
      !vitTemVerTudo(r) || !vitPonteiroTudoVisivel[r] || col_revisao() != vitColecoesRev) return 0;
  tabFocus = 0; vitFR = r; vitFC = vitColLemb[r] = vitLin[r].n; vitMexeu = 1;
  return 1;
}
static void ponteiroVitrineTudo(int r, int geracao) { (void)vitPonteiroTudoFocar(r, geracao); }
static void abrirVitrineTudo(int r, int geracao) {
  if (vitPonteiroTudoFocar(r, geracao)) vitAbrirTudo(r);
}
#endif
// CURSOR ON THE TV (#658): without the touch layer the Showcase registered no target at all: the Magic Remote had nowhere to focus and the cursor "vanished" when scrolling. The click becomes the usual OK on the focused item, as in the Grid (ponteiroCartaz).
static void vitFocoTv(int i, int b) {
  (void)b;
  vitProjetar();
  int r = i / VIT_ITENS, c = i % VIT_ITENS;
  if (r < 0 || r >= vitN || c < 0 || c >= vitLin[r].n) return;
  tabFocus = 0; vitFR = r; vitFC = vitColLemb[r] = c; vitMexeu = 1;
}
static void vitTudoFocoTv(int r, int b) {
  (void)b;
  vitProjetar();
  if (!vitTemVerTudo(r)) return;
  tabFocus = 0; vitFR = r; vitFC = vitColLemb[r] = vitLin[r].n; vitMexeu = 1;
}
static void vitRegistraAlvoTv(int r, int c, float left, float right,
                              float top, float bottom, float clipTopo) {
  if (right <= left || bottom <= top || top + (bottom - top) <= clipTopo || top >= NV_TELA_H) return;
  if (c == vitLin[r].n)
    ponteiro_alvo_faixa(left, top, right - left, bottom - top,
                        clipTopo, NV_TELA_H, vitTudoFocoTv, NULL, r, 0);
  else
    ponteiro_alvo_faixa(left, top, right - left, bottom - top,
                        clipTopo, NV_TELA_H, vitFocoTv, NULL, r * VIT_ITENS + c, 0);
}
#ifdef NV_TOUCH_UI
static int toqueVitrineRolar(const PonteiroRolagem *e) {
  if (!vitToqueDono() || !vitPonteiroPronto) return 0;
  if (e->fase == PONT_ROL_INICIO) {
    vitToqueLinha = -1;
    if (e->eixoY) {
      if (!toquerol_evento(&vitToqueY, e)) return 0;
      vitScrollV = 0.0f;
    } else {
      for (int r = 0; r < vitN; r++)
        if (toquerol_evento(&vitToqueX[r], e)) {
          vitToqueLinha = vitFR = r; vitFC = vitColLemb[r]; vitSv[r] = 0.0f; break;
        }
      if (vitToqueLinha < 0) return 0;
    }
    tabFocus = 0; vitMexeu = 1;
    vitToqueGeracao = vitPonteiroGeracao; ctxhold_cancelar(&hold);
    return 1;
  }
  if (vitToqueGeracao != vitPonteiroGeracao) return 0;
  ToqueRolagem *rol = e->eixoY ? &vitToqueY :
    vitToqueLinha >= 0 && vitToqueLinha < vitN ? &vitToqueX[vitToqueLinha] : NULL;
  if (!rol) return 0;
  int ret = toquerol_evento(rol, e);
  if (e->fase == PONT_ROL_FIM || e->fase == PONT_ROL_CANCELAR) vitToqueLinha = -1;
  return ret;
}
static void toqueVitrineRetomarFoco(void) {
  if (!vitToqueDono()) return;
  float w, h, passo, rot;
  home_vitrine_medida(&w, &h, &passo, &rot, vitRedonda());
  if (vitToqueY.livre) {
    float melhor = 1e9f, centro = (NV_SHELF_TOP - 8.0f + NV_TELA_H) * .5f;
    for (int r = 0; r < vitN; r++) if (vitLin[r].n > 0) {
      float d = fabsf(NV_SHELF_TOP + r * vitPasso() - vitScroll + VIT_TITULO_H + h * .5f - centro);
      if (d < melhor) { melhor = d; vitFR = r; vitFC = vitColLemb[r]; tabFocus = 0; }
    }
  }
  for (int r = 0; r < vitN; r++) {
    if (vitToqueX[r].livre && vitLin[r].n > 0) {
      int c = (int)((vitSx[r] + (NV_TELA_W - vtInicio()) * .35f) / passo);
      vitColLemb[r] = c < 0 ? 0 : c < vitColunas(r) ? c : vitColunas(r) - 1;
      if (vitFR == r) vitFC = vitColLemb[r];
    }
    toquerol_limpar(&vitToqueX[r]);
  }
  toquerol_limpar(&vitToqueY); vitToqueLinha = -1;

}
#endif
#ifdef NV_TOUCH_UI
static float toqueVertudoMax(void) {
  return fmaxf(0.0f, VT_TOPO + celFim + VT_GAP_Y - NV_TELA_H + 120.0f);
}
static int toqueVertudoRolar(const PonteiroRolagem *e) {
  if (!layout_modo_mobile()) { toqueLivre = toqueNasAbas = 0; return 0; }
  float escala = vtEscala();
  if (e->fase == PONT_ROL_INICIO) {
    toqueNasAbas = 0;
    if (toquerol_evento(&toqueAbas, e)) { toqueNasAbas = 1; ctxhold_cancelar(&hold); return 1; }
    float x = e->x / escala, y = e->y / escala;
    if (!e->eixoY || x < vtInicio() || x >= (vtTelefone() ? vtFim() : VT_PAN_X) || y < VT_TOPO - 12.0f || y >= NV_TELA_H || nItens() < 1) return 0;
    toqueLivre = 1; velY = 0.0f; ctxhold_cancelar(&hold);
    return 1;
  }
  if (toqueNasAbas) return toquerol_evento(&toqueAbas, e);
  if (e->fase == PONT_ROL_MOVER || e->fase == PONT_ROL_INERCIA) {
    float antes = scrollY;
    scrollY = anim_clamp(scrollY - e->delta / escala, 0.0f, toqueVertudoMax());
    if (scrollY + NV_TELA_H >= VT_TOPO + celFim - 2.0f * (VT_CARD_H + VT_GAP_Y)) desc_vertudo_mais();
    return fabsf(scrollY - antes) > 0.001f;
  }
  return 1;
}
static void toqueVertudoRetomarFoco(void) {
  if (layout_modo_mobile() && toqueLivre && nItens() > 0) {
    float alvo = scrollY + NV_TELA_H * 0.30f - VT_TOPO, distancia = 1e9f;
    int coluna = celCol[foco];
    for (int i = 0; i < celN; i++) {
      float d = fabsf(celY[i] - alvo);
      if (d < distancia || (d == distancia && celCol[i] == coluna)) {
        distancia = d; foco = i;
      }
    }
    tabFocus = 0;
  }
  toqueLivre = 0;
}
#endif

void vertudo_evento(const SDL_Event *e) {
  int n, k;
  if (!aberta) return;
  if (vitTudo && !nv_perfil_sessao_atual(vitSessao)) { vitTudo = 0; vitCancelar(); aberta = 0; return; }
  n = nItens();
  // The OK that opened the grid ends here, without activating its first poster.
  if (vitTudoTecla && (e->type == SDL_KEYDOWN || e->type == SDL_KEYUP) &&
      e->key.keysym.sym == vitTudoTecla) {
    if (e->type == SDL_KEYUP) vitTudoTecla = 0;
    return;
  }
  if (lay != VT_LAY_VITRINE) n = atualizarGrade();
#ifdef NV_TOUCH_UI
  if (toquerol_navegacao(e)) toquerol_limpar(&toqueAbas);
  if (e->type == SDL_KEYDOWN) {
    if (lay == VT_LAY_VITRINE) toqueVitrineRetomarFoco();
    else toqueVertudoRetomarFoco();
  }
#endif
  if (lay != VT_LAY_VITRINE) lembrarFoco();
  switch (ctxhold_evento(&hold, e, celulaAceitaMenu())) {
    case CTXH_LONGO: if (!menuNoFocado()) abrirFocado(); return;
    case CTXH_CONSUMIDO: return;
    case CTXH_TOQUE: abrirFocado(); return;
    default: break;
  }
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) {
    if (ddAberto) { ddAberto = 0; return; }   // Back closes the list, not the page
    if (exibAberta) { exibAberta = 0; return; }   // e recolhe o seletor
    if (vitVoltarTudo()) return;
    vitCancelar(); aberta = 0; return;
  }
  if (n > VT_MAX) n = VT_MAX;
  exibAberta = exibAberta && tabFocus && tabCursor == cabN();   // o ponteiro tirou o foco
  if (exibAberta) {   // the open rail keeps the arrows until one is chosen or the screen is left
    if (k == SDLK_RIGHT) { if (exibCursor + 1 < (int)sizeof LAY_CICLO) exibCursor++; return; }
    if (k == SDLK_LEFT && exibCursor > 0) { exibCursor--; return; }
    exibAberta = 0;
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { escolherExibicao(LAY_CICLO[exibCursor]); return; }
  }
  if (lay == VT_LAY_VITRINE) { vitEvento(k); return; }
  // #414: OK on the current catalog retries even while the header has focus.
  // Other tabs, the layout button and the Menu selector (menuOk) keep theirs.
  if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && desc_vertudo_erro() &&
      (!collection || !tabFocus || (estiloAbas() != VT_AB_MENU && tabCursor < cabN() && tabCursor == cursorInicial()))) {
    desc_vertudo_mais(); return;
  }
  if(collection&&tabFocus) {
    int na = cabN(), est = estiloAbas();
    if(ddAberto) { ddEvento(k); return; }
    if(k==SDLK_LEFT||(k==SDLK_UP&&ajustes_menu_topo())){ if(k==SDLK_LEFT&&tabCursor>0)tabCursor--; else pedMenu=1; }
    if(k==SDLK_RIGHT&&tabCursor<na+(nAbas()>0))tabCursor++;   // the style only with tabs
    // Paginas: a seta ja troca de pagina (o deslize e o feedback).
    if((k==SDLK_LEFT||k==SDLK_RIGHT)&&est==VT_AB_PAGINAS&&tabCursor<na&&tabCursor!=source)irPagina(tabCursor);
    if(k==SDLK_RETURN||k==SDLK_KP_ENTER) {
      if(tabCursor>na) alternarEstiloAbas();
      else if(tabCursor==na) {
        abrirSeletor();
      } else if(est==VT_AB_MENU) menuOk();
      else if(est==VT_AB_PAGINAS) {
        // A click on an arrow/dot only moves the cursor; the OK that follows it switches.
        if(tabCursor!=source)irPagina(tabCursor); else tabFocus=0;
      } else {source=tabCursor;openSource();tabFocus=0;}
    }
    if(k==SDLK_DOWN&&(n>0||temMaisVistos()))tabFocus=0;
    return;
  }
  if (precisaMontar(n)) montar(n);
  if(k==SDLK_UP&&collection&&(n<1||celLin[foco]==0)){tabFocus=1;tabCursor=cursorInicial();return;}
  if((k==SDLK_RETURN||k==SDLK_KP_ENTER)&&desc_vertudo_erro()){desc_vertudo_mais();return;}
  if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !e->key.repeat && temMaisVistos()) {
    carregarMaisVistos(0, 0); return;
  }
  // LEFT on the first item of a row: the side bar (see pedMenu).
  if (k == SDLK_LEFT && (n < 1 || foco == 0 || celLin[foco - 1] != celLin[foco])) { pedMenu = 1; return; }
  if (n < 1) { return; }
  // Casa (2026-12-18): in Fileiras a row ends where it ends; RIGHT never jumps to the next row's first poster.
  if (k == SDLK_RIGHT && foco + 1 < n && (lay != VT_LAY_FILEIRAS || celLin[foco + 1] == celLin[foco])) foco++;
  else if (k == SDLK_LEFT) foco--;
  else if (k == SDLK_DOWN && lay == VT_LAY_FLUXO) return;
  else if (lay == VT_LAY_FILEIRAS && (k == SDLK_DOWN || k == SDLK_UP)) {
    int v = filVizinho(n, celLin[foco] + (k == SDLK_DOWN ? 1 : -1));
    if (v >= 0) foco = v; else if (k == SDLK_UP && ajustes_menu_topo()) pedMenu = 1;   // the last row stays put
  }
  else if (k == SDLK_DOWN) { int v = vizinhoNaLinha(n, celLin[foco] + 1);
                             foco = v >= 0 ? v : n - 1; }
  else if (k == SDLK_UP) { int v = vizinhoNaLinha(n, celLin[foco] - 1);
                           if (v >= 0) foco = v; else if (ajustes_menu_topo()) pedMenu = 1; }
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) abrirFocado();
  lembrarFoco();
  // Near the end, it asks for the next page. Before the owner sees the empty space, and not when he is already looking at it.
  if (vitTudo && vitTudoFiltro) vitTudoAvancar(n);
  else if (vertudo_quer_mais(ordenaPorAno(), n, foco, 600, desc_vertudo_carregando(),
                        desc_vertudo_fim(), desc_vertudo_erro())) desc_vertudo_mais();
}

// SCROLL CEILING FOR THE FOCUSED ROW (vertudo_atualizar): the largest scroll that keeps the TOP of the focused poster entirely below the header's clip (VT_TOPO - 12), with slack for everything the focus pulls out of the box (focoprof.h). Row 0 returns a negative value: zero scroll, poster stuck at VT_TOPO.
static float tetoScrollFoco(float celY, float celH) {
  return celY + 12.0f - (celH * FOCO_ZOOM * 0.5f + NV_ANEL_FOCO);
}

void vertudo_atualizar(float dt, Uint32 agora) {
  vitManualLiberarSlot();
#ifdef NV_TOUCH_UI
  if (!layout_modo_mobile()) toqueLivre = toqueNasAbas = 0;
#endif
  float alvo, maxY;
  int n = nItens();
  anim = anim_mola(anim, aberta ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  if (!aberta) { ctxhold_cancelar(&hold); return; }
  if (vitTudo && !nv_perfil_sessao_atual(vitSessao)) { vitTudo = 0; vitCancelar(); aberta = 0; return; }
  if (lay != VT_LAY_VITRINE) n = atualizarGrade();
  // HOLDING OK ON A CARD UP TO THE THRESHOLD: the poster's menu, with the finger still on the button (ctxlista.h).
  if (ctxhold_passo(&hold, agora, 1) && menuNoFocado()) ctxhold_cancelar(&hold);
  if (n > VT_MAX) n = VT_MAX;
  vitTudoAvancar(n);
  // The chronological screen requests all the pages without waiting for the focus to go down.
  if (!(vitTudo && vitTudoFiltro) && ordenaPorAno() && vertudo_quer_mais(1, n, foco, VT_MAX, desc_vertudo_carregando(),
                                          desc_vertudo_fim(), desc_vertudo_erro()))
    desc_vertudo_mais();
  // THE PROBE CAN ARRIVE AFTER THE SCREEN. While the source has no address, re-checking per frame costs a scan of a few strings (addons_n is in the tens, not thousands) and ONLY happens in the error state: this way the collection fills itself when the manifest answers, instead of requiring a leave and re-enter.
  if (semFonte && collection && lay != VT_LAY_VITRINE) {
    const ColSource *s = &collection->sources[source];
    if (baseDaFonte(s)[0]) openSource();
  }
  for (int i = 0; i < COL_SOURCE_MAX; i++) {
    float alvoTab = collection && tabFocus && i == tabCursor && i < cabN() ? 1.0f : 0.0f;
    tabAnim[i] = anim_mola(tabAnim[i], alvoTab, dt,
                           alvoTab > tabAnim[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
  { float alvoP = collection && tabFocus && tabCursor == cabN() ? 1.0f : 0.0f;
    pillAnim = anim_mola(pillAnim, alvoP, dt, alvoP > pillAnim ? NV_MOLA_FOCO : NV_MOLA_DESFOCO); }
  abasCapsulaAtualizar(dt);
  if (!tabFocus) ddAberto = 0;
  ddAnim = anim_mola(ddAnim, ddAberto ? 1.0f : 0.0f, dt, NV_MOLA_FOCO);
  pgSlide = anim_mola(pgSlide, 0.0f, dt, NV_MOLA_TELA);
  if (barraW < 0.0f) { barraX = barraAlvoX; barraW = barraAlvoW; }
  else { barraX = anim_mola(barraX, barraAlvoX, dt, NV_MOLA_FOCO * 0.6f);
         barraW = anim_mola(barraW, barraAlvoW, dt, NV_MOLA_FOCO * 0.6f); }
  if (lay == VT_LAY_VITRINE) { vitAtualizar(dt, agora); return; }
  n = atualizarGrade();
  if (lay == VT_LAY_LINHA && celN > 0) {
    float alvoP = celY[foco < celN ? foco : celN - 1] + VT_TL_PONTO;
    for (int i = 0; i < celN; i++) {
      float alvoF = i == foco && !tabFocus ? 1.0f : 0.0f;
      tlFoco[i] = anim_mola(tlFoco[i], alvoF, dt, alvoF > tlFoco[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
    }
    tlProg = tlProg < 0.0f ? alvoP : anim_mola(tlProg, alvoP, dt, NV_MOLA_FOCO);
  }
  if (lay == VT_LAY_FLUXO && celN > 0)
    fluxoPos = fluxoPos < 0.0f ? (float)foco : anim_mola(fluxoPos, (float)foco, dt, NV_MOLA_FOCO);
  if ((lay == VT_LAY_SAGA || listaDePessoa()) && n <= 200 && (Sint32)(agora - vistosEm) > 1500)
    { contarVistos(n); vistosEm = agora; }
  // Casa (2026-12-18): Fileiras. Each row scrolls sideways just enough to keep the focused poster in view (one poster per press, with a peek of the next one), all rows follow their target on a spring.
  if (lay == VT_LAY_FILEIRAS && celN > 0) {
    int l = celLin[foco < celN ? foco : celN - 1];
    float x0v = vtInicio(), larg = vtFim() - x0v, x = celX[foco], w = celW[foco], peek = w * 0.35f + VT_GAP_X;
    if (l >= 0 && l < VT_FIL_MAX && !tabFocus) {
      float a = filAlvo[l], maxOff = fmaxf(0.0f, filLarg[l] - larg);
      if (x < a) a = x - (x > 0.0f ? peek : 0.0f);
      else if (x + w > a + larg) a = x + w + peek - larg;
      filAlvo[l] = a < 0.0f ? 0.0f : a > maxOff ? maxOff : a;
    }
    for (int r = 0; r < filN && r < VT_FIL_MAX; r++) filOff[r] = anim_mola(filOff[r], filAlvo[r], dt, NV_MOLA_FOCO);
  }
  // Aims the focused row at 30% of the usable height, as the rest of the app does.
  alvo = n ? VT_TOPO + celY[foco] - NV_TELA_H * 0.30f : 0.0f;
  // Fileiras: the row header goes right under the header clip, so the next row peeks from below as on the Home.
  if (lay == VT_LAY_FILEIRAS && n) alvo = celY[foco] - VT_FIL_CAB;
  // Decades: the first poster of a section carries the header with it. Saga: the chapter trail sits above the line and comes in with it.
  if (lay == VT_LAY_SAGA) alvo -= VT_SAGA_TRILHA;
  if (lay == VT_LAY_DECADAS && n)
    for (int k = 0; k < decN; k++) if (decY[k] + VT_DEC_H == celY[foco]) { alvo -= VT_DEC_H; break; }
  if(tabFocus)alvo=0;
  // THE FOCUSED POSTER DOES NOT GO UNDER THE HEADER'S CLIP. Aiming at 30% leaves the top of the focused row 4 px from the cut (VT_TOPO - 12), and what the focus has outside its box (the growth of FOCO_ZOOM or the NV_ANEL_FOCO ring, focoprof.h) was cut at the top (owner, 14/10: "when it is focused it gets cut at the top"). The ceiling guarantees the slack; the Home solves the same problem by keeping the focused row always at the same Y, below its own clip.
  if (n && celN > 0 && foco >= 0 && foco < celN) { float teto = tetoScrollFoco(celY[foco], celH[foco]);
    if (alvo > teto) alvo = teto; }
  maxY = VT_TOPO + celFim + VT_GAP_Y - NV_TELA_H + 120.0f;
  if (maxY < 0.0f) maxY = 0.0f;
  if (alvo < 0.0f) alvo = 0.0f;
  if (alvo > maxY) alvo = maxY;
#ifdef NV_TOUCH_UI
  if (toqueLivre) scrollY = anim_clamp(scrollY, 0.0f, maxY);
  else
#endif
    scrollY = anim_mola2(&velY, scrollY, alvo, dt, NV_MOLA2_SCROLL);
}

// RIGHT PANEL: what the grid alone does not say: synopsis, genres, rating.
//
// Without it the owner sees 50 posters and no information; that was what was missing for the screen to stop being just a wall of images.
//
// LAID-OUT SHEET (owner, 13/10: "on the side do not put the poster again, let's put more information about the title"). Only the Grid (the poster display), the Cover Flow, the Ranking and the Decades do without the side poster, because there the poster is already in the large cell. Decades also applies to streaming, the same screen (owner, 14/10: "in the ranking mode of the streaming it still shows the poster, it has to go, decades too"); in the others the poster stays.
// With the poster in the sheet, the LOGO does not go in either: only the name written out (owner, 14/10: "when there is a poster in the info do not put the logo"). Order: logo/title, year and duration with the rating, genres, ratings, synopsis and, when the catalog already brought them, director and cast. Nothing here requires network: it is only what the CatItem has.
static int painelComCartaz(void) {
  return lay != VT_LAY_GRADE && lay != VT_LAY_FLUXO && lay != VT_LAY_RANKING &&
         lay != VT_LAY_DECADAS && lay != VT_LAY_FILEIRAS;   // Casa (2026-12-18): the whole poster is already in the row
}
static float painelCredito(const char *rot, const char *val, float y, float a) {
  TxtLinha r = txt_linha(TXT_MINI, rot, 160, 168, 182, 255);
  txt_desenhar_alpha(r, VT_PAN_X, y, a);
  y += r.h + 4.0f;
  return y + txt_bloco_corta(TXT_DET_META2, val, 226, 230, 238, VT_PAN_X, y, VT_PAN_W, 30.0f, a, 2) + 14.0f;
}
static void painel(float a) {
  CatItem it;
  // The base stays the same distance from the edge as the right side (that of the island).
  float y = VT_PAN_Y, base = NV_TELA_H - NV_ILHA_MARGEM_D;
  int cartaz = painelComCartaz();
  char elenco[200] = "";
  if (!viewItem(foco, &it)) return;

  if (cartaz) {
    // Keeps the 2:3 geometry even with no art, so the metadata does not shift.
    GfxRect r = { VT_PAN_X, y, VT_PAN_ART_W, VT_PAN_ART_H };
    const char *arte = posterprov_card_addon(it.origem, it.imdb, it.tmdb, it.tipo,
                                              it.poster[0] ? it.poster : it.backdrop);
    float raio = ajustes_raio_poster_px() / VT_PAN_ART_H;   // o raio de cartaz do app
    GLuint t = arte[0] ? tex_obter_larg(arte, VT_PAN_ART_W) : 0;
    gfx_cor(r, raio, 1, 1, 1, 0.05f * a);
    if (t) {
      gfx_tex_aspect_atual = tex_aspecto(arte);
      gfx_rect(r, t, GFX_CARD, 0, 0, 0, raio, 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
    } else {
      TxtLinha falta = txt_linha_corta(TXT_HERO_META, "Sem pôster", 185, 191, 204, 255, r.w-24);
      txt_desenhar_alpha(falta, r.x+(r.w-falta.w)*.5f, r.y+(r.h-falta.h)*.5f, a);
    }
    y += VT_PAN_ART_H + 20.0f;
  } else y += 8.0f;

  // LOGO only when the sheet does NOT have the poster: with the poster beside it the name is written out in the interface font (owner, 14/10: "when there is a poster in the info do not put the logo"). Without the poster it grows and is the anchor of the sheet.
  { float maxW = VT_PAN_W, maxH = cartaz ? 82.0f : 128.0f;
    GLuint tl = !cartaz && it.logo[0] ? tex_obter_logo_larg(it.logo, maxW) : 0;
    float ap = tl ? tex_aspecto(it.logo) : 0.0f;
    if (tl && ap > 0.0f) {
      float wL = maxW, hL = wL / ap;
      if (hL > maxH) { hL = maxH; wL = hL * ap; }
      { GfxRect rl = { VT_PAN_X, y, wL, hL };
        GfxModo m = tex_marca_escura(it.logo) ? GFX_MARCA : GFX_TEXTO;
        gfx_tex_aspect_atual = 0.0f;
        gfx_rect(rl, tl, m, 0, 0, 0, 0.0f, 1, 1, 1, a); }
      y += hL + 16.0f;
    } else {
      // A long title does not get cut on the 2nd line ("The Beat of the..."): it drops one step of the scale and gets the 3rd.
      TxtEstilo es = cartaz ? TXT_HEADLINE : TXT_TITULO2;
      float ld = cartaz ? 38.0f : 58.0f;
      int nl = 2;
      if (txt_bloco(es, it.titulo, 0, 0, 0, 0, 0, VT_PAN_W, ld, 0.0f, 0) > 2.0f * ld + 1.0f) {
        es = cartaz ? TXT_CALLOUT : TXT_HEADLINE; ld = cartaz ? 34.0f : 44.0f; nl = 3; }
      y += txt_bloco_corta(es, it.titulo, 245, 245, 245, VT_PAN_X, y, VT_PAN_W, ld, a, nl) + 18.0f;
    } }

  // Year · duration (or seasons) and the rating badge on the same line.
  { float x = VT_PAN_X;
    if (it.meta[0]) {
      TxtLinha t = txt_linha_corta(TXT_DET_META2, it.meta, 240, 241, 244, 255, VT_PAN_W - 90.0f);
      txt_desenhar_alpha(t, x, y + (BADGE_H - t.h) * 0.5f, a);
      x += t.w + 14.0f;
    }
    // Casa (2026-12-17): R9, "Age badge" off hides it here too.
    int comIdade = it.classificacao[0] && ajustes_selo_idade();
    if (comIdade) badge_desenhar(x, y, it.classificacao, BADGE_NEUTRO, a);
    if (it.meta[0] || comIdade) y += BADGE_H + 12.0f; }
  if (it.genero[0])
    y += txt_bloco_corta(TXT_CAPTION, it.genero, 196, 205, 219, VT_PAN_X, y, VT_PAN_W, 28.0f, a * 0.9f, 2) + 14.0f;

  // Ratings: IMDb (the brand's yellow) and the services where the title is.
  { int nota = imdbnota_obter(it.imdb, it.nota, !strcmp(it.tipo, "series"));
    float x = VT_PAN_X, w = badge_imdb(x, y, nota, 0, a);
    if (w > 0) x += w + 18.0f;
    w = badges_desenhar(badges_provedor(it.provNome), x, y, VT_PAN_X + VT_PAN_W - x, BADGE_H, a);
    if (x > VT_PAN_X || w > 0) y += BADGE_H + 20.0f; }

  // The credits stay at the base; the synopsis takes what is left between the two.
  for (int k = 0, m = 0; k < it.nElenco && k < 3; k++)
    if (it.elenco[k].nome[0])
      m += snprintf(elenco + m, sizeof elenco - (size_t)m, "%s%s", m ? ", " : "", it.elenco[k].nome);
  { float creditos = (it.direcao[0] ? 92.0f : 0.0f) + (elenco[0] ? 92.0f : 0.0f);
    if (it.sinopse[0]) {
      // With no room for everything, the credits go before the three synopsis lines.
      float ld = sinopse_entrelinha(TXT_DET_META2, 32.0f);
      int linhas = (int)((base - creditos - y) / ld), cabe = (int)((base - y - 12.0f) / ld);
      if (linhas < 3) linhas = cabe < 3 ? cabe : 3;
      if (linhas > (cartaz ? 6 : 9)) linhas = cartaz ? 6 : 9;
      if (linhas > 0) {
        y += 6.0f;
        y += txt_bloco_corta(sinopse_estilo(TXT_DET_META2), it.sinopse, 226, 229, 236,
                             VT_PAN_X, y, VT_PAN_W, ld, a * 0.9f, linhas) + 18.0f;
      }
    }
    if (it.direcao[0] && y + 70.0f <= base) y = painelCredito(i18n("Direção"), it.direcao, y, a);
    if (elenco[0] && y + 70.0f <= base) painelCredito(i18n("Elenco"), elenco, y, a); }
}
// COLLECTION BACKGROUND: always Frost or the folder's blurred art, never the raw art ("in collections keep the background always frost or blur", 04/10/2026). Ajustes > Fundo = Frost stays Frost; otherwise the blurred art (fundo.c), and without the art it falls back to Frost. The header art (editorial) comes ON TOP.
static void fundoColecao(float a) {
  GfxRect tela={0,0,NV_TELA_W,NV_TELA_H};
  GLuint t=0;
  const char *art=collection?(collection->editorial&&collection->detailHero[0]
                              ?collection->detailHero:col_banner(collection)):"";
  int modo=fundo_modo()==FUNDO_FROST?FUNDO_FROST:FUNDO_BORRADA;
  if(art&&art[0])t=tex_obter_hero(art);   /* a Borrada desfoca esta textura */
  if(modo==FUNDO_BORRADA&&!t)modo=FUNDO_FROST;
  fundo_desenhar_modo(modo,tela,0.0f,art,a);
}
static void themeBackground(float a) {
  fundoColecao(a);
  degradeMarca(a, NV_SHELF_TOP);
  if(collection) {
    if(collection->editorial) {
      GLuint art=tex_obter_hero(collection->detailHero);
      /* The content starts at 332; the separate detail illustration ends at 320. */
      float telaW = vtTelefone() ? NV_TELA_W : 1920.0f;
      GfxRect header={0,0,telaW,320};
      if(collection->editorial==2&&tex_aspecto(collection->detailHero)>0) {
        float aspect=tex_aspecto(collection->detailHero);
        header.w=fminf(telaW,header.h*aspect);header.h=header.w/aspect;
        header.x=telaW-header.w;
      }
      if(art)gfx_rect(header,art,collection->editorial==2?GFX_EDITORIAL:GFX_TEXTO,0,0,0,0,1,1,1,a);
      return;
    }
  }
}

// POINTER (#99). The same variables as the arrows: the tab under the cursor gets the tab cursor, the poster gets the grid focus; the OK of the click follows the usual path (a tab opens the source, a poster opens the title or, held, the poster's menu).
static void ponteiroAba(int i, int b) {
  (void)b;
  if (!collection || i < 0 || i >= collection->nSources) return;
#ifdef NV_TOUCH_UI
  toqueLivre = 0;
  toquerol_limpar(&toqueAbas);
#endif
  tabFocus = 1; tabCursor = i;
}
// Dropdown menu: one item of the list. The click's OK chooses it (ddEvento).
static void ponteiroDd(int i, int b) {
  (void)b;
  tabFocus = 1; tabCursor = cabN() - 1; ddAberto = 1; ddCursor = i;
}
static void ponteiroCartaz(int i, int b) {
  (void)b;
  atualizarGrade();
  // The target was registered on the last drawing. If the projection has changed since then, this index belongs to another poster: the next frame registers new targets.
  if (!gradePonteiroValido || gradePonteiroRevisao != gradeRevisao) return;
  if (i < 0 || i >= nItens()) return;
#ifdef NV_TOUCH_UI
  toqueLivre = 0;
#endif
  tabFocus = 0; foco = i; ddAberto = 0;
  lembrarFoco();
  if (vitTudo && vitTudoFiltro) vitTudoAvancar(nItens());
  else if (foco >= nItens() - VT_COLS * 2) desc_vertudo_mais();
}

// Streaming with the list ready: the count "organised by service" only cluttered the header under the wordmark. Loading/error/no source still say their piece.
static int legendaOculta(void) {
  return grupo("Streaming")&&nItens()>0&&!semFonte&&!desc_vertudo_erro();
}
#define VT_ABA_FADE 72.0f
// TAB LABELS, IN THE CATALOG'S ORDER (sources[0..n]). TAB NAME (01/10, the Netflix folder showed "streaming_netflix_movies · Movies"): the readable name of the source (the account's title, otherwise the manifest's, #76) and NEVER the raw id. With no name, or with the same name as the folder ("Netflix" in the Netflix folder), only the type: "Filmes" / "Séries". The type only comes along when two tabs would have the same text.
static void abaRotulos(char rot[][180], int nAbas) {
  static char nomeAba[COL_SOURCE_MAX][128];
  if(nAbas>COL_SOURCE_MAX)nAbas=COL_SOURCE_MAX;
  for(int i=0;i<nAbas;i++) {
    const ColSource *s=&collection->sources[i];
    col_nome_fonte(s,desc_nome_catalogo(baseDaFonte(s),s->type,s->catId),nomeAba[i],sizeof nomeAba[i]);
    if(!strcasecmp(nomeAba[i],collection->title))nomeAba[i][0]=0;
  }
  for(int i=0;i<nAbas;i++) {
    const ColSource *s=&collection->sources[i];
    const char *tipo=i18n(!strcmp(s->type,"series")?"Séries":"Filmes");
    int repete=0;
    for(int j=0;j<nAbas&&nomeAba[i][0];j++) if(j!=i&&!strcmp(nomeAba[i],nomeAba[j]))repete=1;
    if(!nomeAba[i][0])snprintf(rot[i],180,"%s",tipo);
    else if(repete)snprintf(rot[i],180,"%s · %s",nomeAba[i],tipo);
    else snprintf(rot[i],180,"%s",nomeAba[i]);
  }
}
// The strip scrolls the minimum needed for the target tab to come in whole, outside the fade zone. Going back to the first tabs, if the target fits whole without scrolling, the row SNAPS TO THE LOGO (rol 0): the fixed gap from before hid the first tab behind the fade and the row seemed to start at the second one, out of line with the header.
static float abaRolRecentrar(float rol,float ini,float fim,float fimMax,float W) {
  if(fim-rol>W-VT_ABA_FADE)rol=fim-(W-VT_ABA_FADE);
  if(ini-rol<VT_ABA_FADE)rol=fim<=W-VT_ABA_FADE?0.0f:fmaxf(0.0f,ini-VT_ABA_FADE);
  if(rol>fimMax)rol=fimMax;
  return rol<0?0:rol;
}
// Opacity of a tab near the edges of the strip: it vanishes before reaching the "Exibição" button (or the scrolled left edge) instead of being cut off dead. The fade follows the edge that ENTERS/LEAVES: from the inner edge, a tab half-way over the edge vanished WHOLE; the Netflix's first tab scrolled back behind the fade and the row seemed to start at the second one.
static float abaFade(float x,float larg,float x0,float W,int maisEsq,int maisDir) {
  float f=1.0f;
  if(maisDir)f=fminf(f,(x0+W-x)/VT_ABA_FADE);
  if(maisEsq)f=fminf(f,(x+larg-x0)/VT_ABA_FADE);
  return f<0?0:f;
}

// --- TAB STYLE: drawing (#205) -----------------------------------------------
// The three new styles use the same height and line as the usual pills (Y=253, H=52) and the same colours (corFocoFonte + the theme's inks); they only change the layout.
#define VT_AB_Y 253.0f
#define VT_AB_H 52.0f
#define VT_AB_PAD 22.0f
// 0 = baixo, 1 = esquerda, 2 = direita; triangulo cheio feito de tiras.
static void abaSeta(float cx, float cy, int dir, float r, float g, float b, float a) {
  for (int k = 0; k < 5; k++) {
    float t = 10.0f - 2.0f * k;
    if (dir == 0) gfx_cor((GfxRect){cx - t * .5f, cy - 4.0f + 2.0f * k, t, 2}, 0, r, g, b, a);
    else gfx_cor((GfxRect){dir == 2 ? cx - 4.0f + 2.0f * k : cx + 2.0f - 2.0f * k, cy - t * .5f, 2, t}, 0, r, g, b, a);
  }
}
static float abaTexto(const char *s, float maxw) {
  return txt_linha_corta(TXT_HERO_META, s, 176, 176, 176, 255, maxw).w;
}
static void ponteiroCab(int i, int b) {
  (void)b;
#ifdef NV_TOUCH_UI
  toqueLivre = 0;
  toquerol_limpar(&toqueAbas);
#endif
  tabFocus = 1; tabCursor = i;
}
// Centred text pill: highlight in the theme colour when `sel`, light glass on the rest; the focus (fa) lights up on top, as on the usual tabs.
static void abaPilula(GfxRect p, const char *s, int f, int sel, float fa, float a, float tw) {
  if (sel) {
    float sr, sg, sb; corFocoFonte(&sr, &sg, &sb);
    gfx_cor(p, NV_RAIO_PILL, sr, sg, sb, a * (0.62f + 0.38f * fa));
  } else if (ajustes_vidro()) gfx_vidro_folha(p, NV_RAIO_PILL, a * (1 - fa));
  else gfx_cor(p, NV_RAIO_PILL, 1, 1, 1, .04f * a * (1 - fa));
  if (fa > .001f) focoAbaFonte(p, fa, a);
  int cor = f ? ajustes_tinta_foco() : sel ? ajustes_tinta_foco2() : 176;
  TxtLinha t = txt_linha_corta(TXT_HERO_META, s, cor, cor, cor, 255, tw);
  txt_desenhar_alpha(t, p.x + (p.w - t.w) * .5f, p.y + (p.h - t.h) * .5f, a);
}

// DROPDOWN MENU: [Filmes] [Séries] [catalog v] and the list falling from the catalog.
static void abasMenu(float x0, float W, char rot[][180], float a) {
  const float H = VT_AB_H, PAD = VT_AB_PAD, GAP = 12.0f, Y = VT_AB_Y, SETA = 30.0f;
  int cat = cabN() - 1, tipos = doisTipos();
  float x = x0, catX = x0, catW = 0;
  for (int i = 0; i <= cat; i++) {
    int isCat = i == cat;
    const char *s = isCat ? rot[source] : i18n(i ? "Séries" : "Filmes");
    float tw = fminf(420.0f, W - PAD * 2 - (isCat ? SETA : 0));
    float w = abaTexto(s, tw) + PAD * 2 + (isCat ? SETA : 0);
    GfxRect p = {x, Y, w, H};
    int f = tabFocus && tabCursor == i, sel = !isCat && tipos && abaSerie(source) == i;
    ponteiro_alvo(p.x, p.y, p.w, p.h, ponteiroCab, NULL, i, 0);
    abaPilula(p, s, f, sel, tabAnim[i], a, tw);
    if (isCat) {
      int cor = f ? ajustes_tinta_foco() : 176;
      abaSeta(p.x + p.w - PAD - 5.0f, p.y + H * .5f + ddAnim * -1.0f, 0, cor / 255.0f, cor / 255.0f, cor / 255.0f, a);
      catX = p.x; catW = p.w;
    }
    x += w + GAP;
  }
  if (ddAnim < .01f) return;
  int idx[COL_SOURCE_MAX], n = abasDoTipo(abaSerie(source), idx);
  if (!n) return;
  const float RH = VT_DD_RH, RPAD = 18.0f;
  float pw = catW;
  for (int k = 0; k < n; k++) pw = fmaxf(pw, abaTexto(rot[idx[k]], 420.0f) + RPAD * 2);
  float px = catX, py = Y + H + 8.0f - (1.0f - ddAnim) * 10.0f;
  int vis, base = ddJanela(n, ddCursor, py, &vis);   // limitada, segue o foco
  float ph = vis * RH + 12.0f, aa = a * ddAnim;
  if (px + pw > x0 + W) px = fmaxf(x0, x0 + W - pw);
  gfx_vidro_material((GfxRect){px, py, pw, ph}, 22.0f, GFX_VIDRO_DENS, aa);
  for (int k = base; k < base + vis; k++) {
    GfxRect row = {px + 6.0f, py + 6.0f + (k - base) * RH, pw - 12.0f, RH};
    int f = ddAberto && ddCursor == k, atual = idx[k] == source;
    if (ddAberto) ponteiro_alvo(row.x, row.y, row.w, row.h, ponteiroDd, NULL, k, 0);
    if (f) {
      float sr, sg, sb; corFocoFonte(&sr, &sg, &sb);
      gfx_cor(row, NV_RAIO_PILL, sr, sg, sb, aa * .85f);
    } else if (atual) gfx_cor(row, NV_RAIO_PILL, 1, 1, 1, .07f * aa);
    int cor = f ? ajustes_tinta_foco() : atual ? 245 : 190;
    TxtLinha t = txt_linha_corta(TXT_HERO_META, rot[idx[k]], cor, cor, cor, 255, pw - RPAD * 2);
    txt_desenhar_alpha(t, row.x + RPAD, row.y + (RH - t.h) * .5f, aa);
  }
}

// CENTRAL BAR: all the tabs in one glass pill in the middle; the highlight slides. Returns 0 when it does not fit (the caller falls back to the scrollable pills).
static int abasBarra(float x0, float W, char rot[][180], int n, float a) {
  const float H = VT_AB_H - 8.0f, PAD = 20.0f, GAP = 4.0f, Y = VT_AB_Y, IN = 4.0f;
  float larg[COL_SOURCE_MAX], total = 0;
  for (int i = 0; i < n; i++) {
    larg[i] = abaTexto(rot[i], 240.0f) + PAD * 2;
    total += larg[i] + (i ? GAP : 0);
  }
  float cw = total + IN * 2;
  if (cw > W) return 0;
  float cx = x0 + (W - cw) * .5f, x = cx + IN;
  int alvo = tabFocus ? tabCursor : source;
  if (alvo >= n) alvo = source;
  float ax = x, aw = larg[0], pos[COL_SOURCE_MAX];
  for (int i = 0; i < n; i++) {
    pos[i] = x;
    if (i == alvo) { ax = x; aw = larg[i]; }
    x += larg[i] + GAP;
  }
  barraAlvoX = ax; barraAlvoW = aw;
  if (barraW < 0.0f) { barraX = ax; barraW = aw; }
  gfx_vidro_painel((GfxRect){cx, Y, cw, VT_AB_H}, VT_AB_H * .5f, .55f, a);
  float fo = 0;
  for (int i = 0; i < n; i++) fo = fmaxf(fo, tabAnim[i]);
  float sr, sg, sb; corFocoFonte(&sr, &sg, &sb);
  GfxRect hl = {barraX, Y + IN, barraW, H};
  gfx_cor(hl, NV_RAIO_PILL, sr, sg, sb, a * (0.62f + 0.38f * fo));
  if (fo > .001f) focoAbaFonte(hl, fo, a);
  for (int i = 0; i < n; i++) {
    GfxRect p = {pos[i], Y + IN, larg[i], H};
    ponteiro_alvo(p.x, p.y, p.w, p.h, ponteiroAba, NULL, i, 0);
    // The highlight is only over the tab under the cursor once it arrives; until then the ink follows the highlight by its distance to the highlight's centre.
    float cobre = 1.0f - fminf(1.0f, fabsf((p.x + p.w * .5f) - (barraX + barraW * .5f)) / (p.w * .5f + barraW * .5f));
    int sobre = cobre > .5f;
    int cor = sobre ? (tabFocus ? ajustes_tinta_foco() : ajustes_tinta_foco2()) : 176;
    TxtLinha t = txt_linha_corta(TXT_HERO_META, rot[i], cor, cor, cor, 255, larg[i] - PAD * 2);
    txt_desenhar_alpha(t, p.x + (p.w - t.w) * .5f, p.y + (H - t.h) * .5f, a);
    // The open one, when the cursor is on another: a dot under the name.
    if (i == source && alvo != source)
      gfx_cor((GfxRect){p.x + p.w * .5f - 2.0f, Y + VT_AB_H - 7.0f, 4, 4}, .5f, sr, sg, sb, a);
  }
  return 1;
}

// PAGINAS: [<] [ nome ] [>] e pontos; o nome desliza como num carrossel.
static void abasPaginas(float x0, float W, char rot[][180], int n, float a) {
  const float H = VT_AB_H, PAD = VT_AB_PAD, GAP = 10.0f, Y = VT_AB_Y;
  float pw = 0;
  for (int i = 0; i < n; i++) pw = fmaxf(pw, abaTexto(rot[i], 420.0f));
  pw = fminf(pw + PAD * 2, fmaxf(120.0f, W - H * 2 - GAP * 2 - n * 20.0f));
  float tw = pw - PAD * 2, x = x0;
  int f = tabFocus && tabCursor < n;
  float sr, sg, sb; corFocoFonte(&sr, &sg, &sb);
  for (int lado = 0; lado < 2; lado++) {
    int alvo = source + (lado ? 1 : -1), ok = alvo >= 0 && alvo < n;
    GfxRect b = {lado ? x0 + H + GAP + pw + GAP : x0, Y, H, H};
    gfx_vidro_painel(b, H * .5f, .55f, a * (ok ? 1.0f : .45f));
    int cor = ok ? 226 : 110;
    abaSeta(b.x + H * .5f, Y + H * .5f, lado ? 2 : 1, cor / 255.0f, cor / 255.0f, cor / 255.0f, a);
    if (ok) ponteiro_alvo(b.x, b.y, b.w, b.h, ponteiroCab, NULL, alvo, 0);
  }
  x = x0 + H + GAP;
  GfxRect p = {x, Y, pw, H};
  float fa = tabAnim[source < n ? source : 0];
  if (f) gfx_cor(p, NV_RAIO_PILL, sr, sg, sb, a * (0.62f + 0.38f * fa));
  else gfx_vidro_painel(p, NV_RAIO_PILL, .55f, a);
  if (fa > .001f) focoAbaFonte(p, fa, a);
  int cor = f ? ajustes_tinta_foco() : 240;
  TxtLinha t = txt_linha_corta(TXT_HERO_META, rot[source], cor, cor, cor, 255, tw);
  gfx_recorte(p.x, p.y, p.w, p.h);
  txt_desenhar_alpha(t, p.x + (p.w - t.w) * .5f + pgSlide * 56.0f, p.y + (H - t.h) * .5f,
                     a * (1.0f - fminf(1.0f, fabsf(pgSlide))));
  gfx_sem_recorte();
  // Dots: the open page is the widest, in the theme colour.
  float dx = x0 + H + GAP + pw + GAP + H + 18.0f;
  for (int i = 0; i < n; i++) {
    float dw = i == source ? 22.0f : 8.0f;
    if (dx + dw > x0 + W) break;
    GfxRect d = {dx, Y + H * .5f - 4.0f, dw, 8};
    if (i == source) gfx_cor(d, .5f, sr, sg, sb, a);
    else gfx_cor(d, .5f, 1, 1, 1, .28f * a);
    ponteiro_alvo(d.x - 6.0f, Y, dw + 12.0f, H, ponteiroCab, NULL, i, 0);
    dx += dw + 12.0f;
  }
}

// --- HEADER, DIRECTION A (owner, 14/10) -----------------------------------------
// Supertitle on the line of the clock island, the large name underneath and, on the next line, the watched ring + count on the left and the display selector on the right, flush with the edge of the island. No box: the glass stays only on the control.
//
// RING: one dot per title, up to VT_ANEL_MAX; above that the ring lights up the fraction and the number says the rest. Nothing watched = only the sheet with the total (a dark ring read as a broken bar). Everything watched = dots in the accent + check.
#define VT_ANEL_MAX 24
static void anelVistos(float cx, float cy, float a) {
  const float R = 26.0f;
  float ar, ag, ab;
  char num[12];
  int n = vcTotal < VT_ANEL_MAX ? vcTotal : VT_ANEL_MAX, todo = vcVistos >= vcTotal;
  int acesos = vcTotal <= VT_ANEL_MAX ? vcVistos : vcVistos * VT_ANEL_MAX / vcTotal;
  ajustes_acento(&ar, &ag, &ab);
  cabPontos = 0;
  if (!vcVistos) {
    GfxRect f = { cx - R - 4.0f, cy - R - 4.0f, (R + 4.0f) * 2.0f, (R + 4.0f) * 2.0f };
    gfx_cor(f, 0.5f, 1, 1, 1, 0.10f * a);
    gfx_anel(f, 0.5f, 1.5f, 1, 1, 1, 0.16f * a);
    snprintf(num, sizeof num, "%d", vcTotal);
  } else {
    float s = n > 16 ? 5.0f : 7.0f;
    if (!todo) acesos = acesos < 1 ? 1 : acesos >= n ? n - 1 : acesos;
    else gfx_rect((GfxRect){ cx - R * 2.2f, cy - R * 2.2f, R * 4.4f, R * 4.4f }, 0, GFX_SOMBRA, 1, 0, 0,
                  0.5f, ar, ag, ab, 0.22f * a);
    for (int i = 0; i < n; i++) {
      float t = -1.5707963f + 6.2831853f * i / n;
      GfxRect d = { cx + R * cosf(t) - s * 0.5f, cy + R * sinf(t) - s * 0.5f, s, s };
      if (todo) gfx_cor(d, 0.5f, ar, ag, ab, a);
      else gfx_cor(d, 0.5f, 1, 1, 1, (i < acesos ? 0.96f : 0.20f) * a);
    }
    cabPontos = n;
    if (todo) { gfx_icone((GfxRect){ cx - 14.0f, cy - 14.0f, 28, 28 }, "aj_check", ar, ag, ab, a); return; }
    snprintf(num, sizeof num, "%d", vcVistos);
  }
  TxtLinha t = txt_linha(TXT_ILHA_NOME, num, 242, 243, 247, 255);
  txt_desenhar_alpha(t, cx - t.w * 0.5f, cy - t.h * 0.5f, a);
}
// Ring + "N of M watched" and, underneath, the caption (in the accent when complete).
static void linhaVistos(float x0, float cy, float a) {
  char forte[64], meta[200];
  int todo = vcVistos >= vcTotal;
  anelVistos(x0 + 30.0f, cy, a);
  if (vcVistos) snprintf(forte, sizeof forte, i18n("%d de %d assistidos"), vcVistos, vcTotal);
  else snprintf(forte, sizeof forte, i18n("%d títulos"), vcTotal);
  snprintf(meta, sizeof meta, todo ? "%s  ·  %s" : "%.0s%s", i18n("Completo"), i18n(legendaGrupo()));
  TxtLinha f = txt_linha(TXT_ILHA_NOME, forte, 242, 243, 247, 255);
  TxtLinha m = txt_linha_corta(TXT_DET_META2, meta, 186, 192, 203, 255, 760.0f);
  txt_desenhar_alpha(f, x0 + 84.0f, cy - f.h - 1.0f, a);
  if (todo) { float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
              txt_desenhar_tom(txt_linha_corta(TXT_DET_META2, meta, 255, 255, 255, 255, 760.0f),
                               x0 + 84.0f, cy + 3.0f, ar, ag, ab, a); }
  else txt_desenhar_alpha(m, x0 + 84.0f, cy + 3.0f, a);
  cabFim = fmaxf(cabFim, fmaxf(cy + 30.0f, cy + 3.0f + m.h));   // anel (R + 4) e legenda
}

static void themeHeader(float a,float x0) {
  TxtLinha eyebrow=vtTelefone()
    ?txt_linha_corta(TXT_HERO_META,rotuloGrupo(),197,202,211,255,vtCabecalhoLargura(x0,960))
    :txt_linha(TXT_HERO_META,rotuloGrupo(),197,202,211,255);
  float ey=NV_ILHA_Y+(NV_ILHA_H-eyebrow.h)*.5f,fim;
  if(!grupo("Streaming"))txt_desenhar_alpha(eyebrow,x0,ey,a);
  cabEb=(GfxRect){x0,ey,eyebrow.w,eyebrow.h};
  int ehDiretor=collection&&!strcasecmp(collection->group,"Directors");
  // The wordmark of a directors' collection may contain a head or a composed lettering. In the filmography header, the textual name and the clean portrait keep the identity readable without duplicating the same visual information.
  const char *wm=grupo("Streaming")?wordmarkServico():collection?collection->logo:"";
  GLuint logo=!ehDiretor&&collection&&!collection->editorial&&wm[0]
             ?tex_obter_logo_larg(wm,560):0;
  float aspect=logo?tex_aspecto(wm):0;
  if(logo&&aspect>0) {
    // Official wordmark, large enough to read at a distance. The transparent PNG is imported at up to 800px, so 560px does not upscale or lose the brand's original silhouette.
    float w=vtCabecalhoLargura(x0,560),h=w/aspect,y=grupo("Streaming")?56:83;if(h>108){h=108;w=h*aspect;}
    gfx_rect((GfxRect){x0,y,w,h},logo,tex_marca_escura(wm)?GFX_MARCA:GFX_TEXTO,0,0,0,0,.96f,.97f,.98f,a);
    fim=y+h;
  } else {
    // Name at 76; what does not fit drops to 56, in up to two lines (only one with tabs: their row sits right below).
    float lw=vtCabecalhoLargura(x0,940);
    if(vtTelefone()||txt_linha(TXT_TITULO1,titulo,242,243,247,255).w<=lw) {
      TxtLinha title=txt_linha_corta(TXT_TITULO1,titulo,242,243,247,255,lw);
      txt_desenhar_alpha(title,x0,80,a);
      cabTt=(GfxRect){x0,80,title.w,title.h};fim=80+title.h;
    } else {
      float h=txt_bloco_corta(TXT_TITULO2,titulo,242,243,247,x0,86,lw,62,a,nAbas()?1:2);
      cabTt=(GfxRect){x0,86,lw,h};fim=86+h;
    }
  }
  cabCy=fmaxf(218.0f,fim+40.0f);
  if(nAbas())cabCy=fminf(cabCy,VT_AB_Y-NV_CTRL_H*.5f-6.0f);   // above the row of tabs
  char caption[180];int n=nItens();
  if(semFonte) {
    snprintf(caption,sizeof caption,"%s",
      mensagemSemFonte(collection&&source<collection->nSources?&collection->sources[source]:NULL));
  }
  else if(desc_vertudo_erro())snprintf(caption,sizeof caption,"Não foi possível carregar. OK para tentar novamente.");
  else if(!n)snprintf(caption,sizeof caption,"%s",desc_vertudo_carregando()?"Carregando títulos…":"Nenhum título nesta lista.");
  else snprintf(caption,sizeof caption,i18n("%d títulos%s  ·  %s"),n,"",i18n(legendaGrupo()));
  // SAGA: how much of the franchise has been watched, on the same line.
  if(lay==VT_LAY_SAGA&&n>0&&!semFonte&&!desc_vertudo_erro()) {
    char vis[64]; size_t k=strlen(caption);
    snprintf(vis,sizeof vis,i18n("%d de %d assistidos"),sagaVistos,n>VT_MAX?VT_MAX:n);
    snprintf(caption+k,sizeof caption-k,"  ·  %s",vis);
  }
  if(listaDePessoa()&&vcTotal>0&&!semFonte&&!desc_vertudo_erro()&&!vtTelefone()) linhaVistos(x0,cabCy,a);
  else if(!legendaOculta()){TxtLinha sub=txt_linha_corta(TXT_DET_META2,caption,196,202,213,255,vtTelefone()?fminf(960.0f,NV_TELA_W-x0-48.0f):760.0f);txt_desenhar_alpha(sub,x0,cabCy-sub.h*.5f,a);}
  if(collection&&collection->nSources>1) {
    // TABS IN THE APP'S STANDARD (19/09/2026, "make it more like the rest"). Before: a fixed 304x58 pill with a ring, an underline and scale on focus, three signs the rest of the app had already dropped (see NV_COR_FOCO in layout.h and the tabs of the Saved panel). Now it is the same grammar as the Saved panel's tabs: width from the text, 52 high, FOCUS = fill in the graded highlight colour, with contrasting ink and no ring; OPEN without focus keeps a lower mark of the same family; the others stay almost transparent. `tabAnim` crosses between rest and focus instead of scaling.
    // The strip ends before the panel's column: that is where the "Exibição" button lives.
    const float H=52.0f,PAD=22.0f,GAP=12.0f,W=vtFim()-x0-64;
    float margem = vtTelefone() ? 0.0f : 6.0f;
    float textoW = vtTelefone() ? fminf(420.0f, W-PAD*2) : 420.0f;
    float larg[COL_SOURCE_MAX],pos[COL_SOURCE_MAX],px=0;
    static char rot[COL_SOURCE_MAX][180];
    int nAbas=collection->nSources;
    if(nAbas>COL_SOURCE_MAX)nAbas=COL_SOURCE_MAX;
    abaRotulos(rot,nAbas);
    for(int i=0;i<nAbas;i++) {
      // Measured with the rest colour; the right colour is applied again at drawing (the row cache keeps both).
      larg[i]=txt_linha_corta(TXT_HERO_META,rot[i],176,176,176,255,textoW).w+PAD*2;pos[i]=px;px+=larg[i]+GAP;
    }
    // New styles (#205): they draw their own layout; the bar that does not fit the width falls back to the scrollable pills (the usual ones), without changing the D-pad.
    int est=estiloAbas();
    // Where the focus capsule goes: the tab under the cursor, in the styles that use it.
    if(est==VT_AB_CHIPS||est==VT_AB_TOPO) {
      int focoAba=tabFocus&&tabCursor<nAbas?tabCursor:-1;
      if(focoAba>=0){capAlvoX=pos[focoAba];capAlvoW=larg[focoAba];}
    }
    {
      if(est==VT_AB_MENU){abasMenu(x0,W,rot,a);return;}
      if(est==VT_AB_PAGINAS){abasPaginas(x0,W,rot,nAbas,a);return;}
      if(est==VT_AB_BARRA&&abasBarra(x0,W,rot,nAbas,a))return; }
    // SCROLLING BY THE CURSOR, not by index: the tabs have different widths, so "six at a time" no longer exists. The tab under the cursor (or the open one, when the cursor is on the grid) comes in whole; the scroll only moves what it needs to, and the rest of the strip stays where it was.
    int alvo=tabFocus && tabCursor>=0 && tabCursor<nAbas ? tabCursor : source;
    if(alvo<0 || alvo>=nAbas)alvo=0;
    float ini=pos[alvo],fim=pos[alvo]+larg[alvo];
#ifdef NV_TOUCH_UI
    if (!toquerol_livre(&toqueAbas))
#endif
      tabRol=abaRolRecentrar(tabRol,ini,fim,fmaxf(0.0f,px-GAP-W),W);
#ifdef NV_TOUCH_UI
    tabRol = anim_clamp(tabRol, 0.0f, fmaxf(0.0f, px-GAP-W));
    toquerol_vincular(&toqueAbas, (GfxRect){x0-margem,244,W+2*margem,H+12}, gfx_escala(),
                     0.0f, fmaxf(0.0f, px-GAP-W), 0, &tabRol);
#endif
    gfx_recorte(x0-margem,244,W+2*margem,H+12);
    // THE FOCUS CAPSULE SLIDES from the old tab to the new one (spring, like the central bar): on Top it is an underline in the accent colour; on the pills it is the fill with the usual light. Without focus on the tabs it fades out.
    // COMES BEFORE the tabs: the labels sit on top of it. Drawn last, the capsule covered the text of the focused tab (Chips, Netflix on the TCL).
    if(capA>.01f) {
      // capX is relative to the strip (pos[]); the tabs draw at x0+pos-tabRol. Without the +x0 the capsule is born x0 px to the left of the tab (under the logo).
      float cx=x0+capX-tabRol;
      float ca=a*abaFade(cx,capW,x0,W,tabRol>0.5f,px-GAP-tabRol>W+0.5f)*capA;
      if(ca>.005f) {
        if(est==VT_AB_TOPO) {
          float sr,sg,sb;corFocoFonte(&sr,&sg,&sb);
          gfx_cor((GfxRect){cx+PAD,253.0f+H-4.0f,fmaxf(4.0f,capW-PAD*2),3.0f},.5f,sr,sg,sb,ca);
        } else focoAbaFonte((GfxRect){cx,253.0f,capW,H},1.0f,ca);
      }
    }
    for(int i=0;i<nAbas;i++) {
      float x=x0+pos[i]-tabRol;
      if(x+larg[i]<=x0-margem||x>=x0+W+margem)continue;
      int f=tabFocus&&tabCursor==i,selecionada=source==i;
      float fa=tabAnim[i];
      float ah=a*abaFade(x,larg[i],x0,W,tabRol>0.5f,px-GAP-tabRol>W+0.5f);
      GfxRect pill={x,253,larg[i],H};
      if(ah<.005f)continue;
      ponteiro_alvo(fmaxf(pill.x,x0-margem),pill.y,fminf(pill.x+pill.w,x0+W+margem)-fmaxf(pill.x,x0-margem),pill.h,ponteiroAba,NULL,i,0);
      if(est==VT_AB_TOPO) {
        // Button focus = a solid pill in the accent, no ring (layout.h).
        int cor=f?ajustes_tinta_foco():selecionada?255:160;
        if(f)focoAbaFonte(pill,1,ah);
        TxtLinha t=txt_linha_corta(selecionada?TXT_ILHA_SECAO:TXT_HERO_META,rot[i],cor,cor,cor,255,textoW);
        txt_desenhar_alpha(t,x+PAD,pill.y+(H-t.h)*.5f,ah);
        // A mark only for the open tab: the sliding capsule is already the focus, so it does not light up when the cursor is on top (same as Chips).
        if(selecionada&&!f)gfx_cor((GfxRect){x+PAD,pill.y+H-4,fminf(t.w,32.0f),3},.5f,1,1,1,ah);
        continue;
      }
      if(ajustes_vidro())gfx_vidro_folha(pill,NV_RAIO_PILL,ah*(1-fa));
      else gfx_cor(pill,NV_RAIO_PILL,1,1,1,.04f*ah*(1-fa));
      int cor=f?ajustes_tinta_foco():selecionada?255:176;
      TxtLinha t=txt_linha_corta(TXT_HERO_META,rot[i],cor,cor,cor,255,textoW);
      txt_desenhar_alpha(t,x+PAD,pill.y+(H-t.h)*.5f,ah);
      // The open tab, without the focus on top: the same short mark of the Top style, white. Over the brand's gradient the pill in the theme colour alone marked nothing (Netflix on the TCL, "no indicator of the open tab").
      if(selecionada)gfx_cor((GfxRect){x+PAD,pill.y+H-4,fminf(t.w,32.0f),3},.5f,1,1,1,.85f*ah*(1.0f-fa));
    }
    gfx_sem_recorte();
  }
}

// TITLE STATE ON THE CARD (U4): the app's single check (badges.c) when watched, otherwise the thin "stopped at" bar. It serves every display.
static void marcaEstado(GfxRect r, const CatItem *it, float a) {
  if (vistoItem(it)) {
    if (ajustes_selo_visto()) badges_check_cartao(r, 0, a);
  } else if (it->progresso > 0) badges_progresso(r, it->progresso / 100.0f, a);
}

// TIMELINE STATE LINE (U5): "Watched on 12 Mar 2024" (the last time the app knew about: lastWatchedMs of the progress, which Nuvio/Trakt/Simkl feed), "Watched" with no date, or "Stopped at 47 min". Empty when there is no state. The play count ("2x") does not exist in the app's data, so it does not go in.
static void estadoLinha(const CatItem *it, int visto, char *dst, size_t cap) {
  ProgRegistro rec;
  char key[64];
  int tem;
  dst[0] = 0;
  prog_chave(key, sizeof key, it->imdb, 0, 0);
  tem = it->imdb[0] && prog_por_chave(key, &rec);
  if (visto) {
    char dt[48];
    if (tem && rec.lastWatchedMs > 0 &&
        cwo_data_curta(rec.lastWatchedMs, (long long)time(NULL) * 1000, ajustes_idioma(), 0, dt, sizeof dt)) {
      snprintf(dst, cap, i18n("Visto em %s"), dt);
    } else snprintf(dst, cap, "%s", i18n("Visto"));
  } else if (it->progresso > 0 && tem && rec.posSeg >= 60.0) {
    snprintf(dst, cap, i18n("Parou em %d min"), (int)(rec.posSeg / 60.0));
  }
}

static void timelineCard(int i,float cy,float a,float x0) {
  CatItem it;if(!viewItem(i,&it))return;
  int sel=i==foco&&!tabFocus;float r,g,b;corColecao(&r,&g,&b);
  // The line organises the chronology; it is not a decorative card border. The stretch up to the year in focus is filled (the time that has already passed), with ticks between one year and the next.
  float rail = vtTimelineRetrato() ? 64.0f : 109.0f, rx = x0 + rail;
  // Each card's stretch runs from half a gap above to half a gap below: the stretches join and the dot falls in the middle. No loose ticks between the years.
  float t = i < VT_MAX ? tlFoco[i] : 0.0f, segY = cy - VT_TL_GAP * 0.5f, segH = VT_LINHA_H + VT_TL_GAP;
  float fim = tlProg < 0.0f ? segY : tlProg + cy - celY[i];   // the same offset as the card
  gfx_cor((GfxRect){rx,segY,2,segH},0,.48f,.47f,.46f,a*.45f);
  if(fim>segY)gfx_cor((GfxRect){rx-1,segY,4,fminf(segH,fim-segY)},0,r,g,b,a*.95f);
  int visto=vistoItem(&it);
  float ar,ag,ab;ajustes_acento(&ar,&ag,&ab);
  // Watched: a disc in the accent with the check; not watched: a dot on the chronology.
  { float d=16.0f+10.0f*t,pc=cy+VT_TL_PONTO,passou=fim>=pc;
    if(visto)badges_check_disco(rx+1,pc,26.0f,a);
    else{
      if(t>.01f)gfx_cor((GfxRect){rx+1-(d+14)*.5f,pc-(d+14)*.5f,d+14,d+14},.5f,r,g,b,a*.28f*t);
      gfx_cor((GfxRect){rx+1-d*.5f,pc-d*.5f,d,d},.5f,sel?.95f:passou?r:.30f,sel?.95f:passou?g:.30f,
              sel?.97f:passou?b:.32f,a); } }
  // The year in focus goes UP one step of the scale (21 -> 28) and lights up; the others stay dim. Centred on the dot, anchored to the right, flush with the line.
  char year[16];int y=yearOf(&it);if(y==9999)snprintf(year,sizeof year,"—");else snprintf(year,sizeof year,"%d",y);
  if(vtTimelineRetrato()){TxtLinha yr=txt_linha(TXT_DET_META2,year,219,210,195,255);txt_desenhar_alpha(yr,x0,cy+14,a);}
  else{
    TxtLinha yp=txt_linha(TXT_HERO_META,year,219,210,195,255);
    if(t<.99f)txt_desenhar_alpha(yp,rx-22-yp.w,cy+VT_TL_PONTO-yp.h*.5f,a*.55f*(1-t));
    if(t>.01f){TxtLinha yg=txt_linha(TXT_CALLOUT,year,245,240,230,255);
      txt_desenhar_alpha(yg,rx-22-yg.w,cy+VT_TL_PONTO-yg.h*.5f,a*t);}
  }
  // Cards out of focus recede a little (with no focus on the grid, they are all equal).
  if(!tabFocus)a*=.70f+.30f*t;
  GfxRect card=vtTimelineCard(cy), artRect=vtTimelineArte(card);
  float tx=artRect.x+artRect.w+24.0f;
  float tw=fmaxf(1.0f,card.x+card.w-tx-(vtTelefone()?24.0f:32.0f));
  // LINE FOCUS (layout.h, NV_COR_FOCO and the island's material): the card is a line that can be filled, so the surface goes up one step and NO outline (owner, 14/10: "the outline on the component we no longer use"). Concentric radii: that of the app's poster in the art, plus the inset on the card.
  float rp=ajustes_raio_poster_px(),rc=(rp+12.0f)/card.h,ra=rp/artRect.h,k=tabFocus?0.0f:t;
  if(ajustes_vidro()){gfx_vidro_painel(card,rc,.55f,a);gfx_cor(card,rc,1,1,1,.13f*k*a);}
  else gfx_cor(card,rc,.09f+.08f*k,.095f+.081f*k,.105f+.099f*k,a);
  if(visto){gfx_cor(card,rc,ar,ag,ab,.07f*a);
    gfx_cor((GfxRect){card.x,card.y+12,3,card.h-24},.5f,ar,ag,ab,a);}
  // THE ART FILLS THE 16:9 FRAME (cover). With no backdrop: the blurred poster fills and the sharp poster stays in the middle; never a grey frame.
  const char *art=posterprov_card_formato(it.origem,it.imdb,it.tmdb,it.tipo,it.backdrop[0]?it.backdrop:it.poster,1);GLuint tex=art[0]?tex_obter_larg(art,390):0;
  GLuint fundo=tex&&!it.backdrop[0]?gfx_desfocado(tex,art):tex;
  if(fundo){gfx_card_forcar_cover_atual=1;gfx_tex_aspect_atual=tex_aspecto(art);
    gfx_rect(artRect,fundo,GFX_CARD,0,0,0,ra,0,0,0,a);gfx_card_forcar_cover_atual=0;gfx_tex_aspect_atual=0;}
  else gfx_cor(artRect,ra,NV_COR_ESQUELETO_R,NV_COR_ESQUELETO_G,NV_COR_ESQUELETO_B,a);
  if(tex&&!it.backdrop[0]){float pw=artRect.h*fminf(1.0f,tex_aspecto(art));
    gfx_cor(artRect,ra,0,0,0,.25f*a);
    gfx_tex_aspect_atual=tex_aspecto(art);
    gfx_rect((GfxRect){artRect.x+(artRect.w-pw)*.5f,artRect.y,pw,artRect.h},tex,GFX_CARD,0,0,0,ra,0,0,0,a);
    gfx_tex_aspect_atual=0;}
  else if(!tex){TxtLinha sa=txt_linha(TXT_MINI,"Sem arte",184,188,198,255);
    txt_desenhar_alpha(sa,artRect.x+(artRect.w-sa.w)*.5f,artRect.y+(artRect.h-sa.h)*.5f,a*.9f);}
  marcaEstado(artRect,&it,a);
  TxtLinha name=txt_linha_corta(TXT_CW_TITULO,it.titulo,242,243,247,255,tw);txt_desenhar_alpha(name,tx,cy+22,a);
  TxtLinha genre=txt_linha_corta(TXT_HERO_META,it.genero,187,194,207,255,tw);txt_desenhar_alpha(genre,tx,cy+64,a);
  char est[80];estadoLinha(&it,visto,est,sizeof est);
  if(est[0]){
    float ix=tx;
    if(visto){gfx_icone((GfxRect){tx,cy+102,22,22},"check",ar,ag,ab,a);ix=tx+28.0f;}
    TxtLinha el=txt_linha_corta(TXT_HERO_META,est,visto?ar*255:226,visto?ag*255:230,visto?ab*255:238,255,tw-(ix-tx));
    txt_desenhar_alpha(el,ix,cy+102+(22-el.h)*.5f,a);
  }
  sinopse_bloco_corta(TXT_DET_META2,it.sinopse,209,214,225,tx,cy+(est[0]?138:106),tw,30,a,est[0]?2:3);
}

// --- COMMON PIECES OF THE DISPLAYS -------------------------------------------
// The card's radius as a fraction of the HEIGHT, which is what the shader measures (see raioDe in home.c); the cap is half the width.
static float raioCard(float w, float h) {
  float r = ajustes_raio_poster_px() / h, teto = 0.5f * w / h;
  return r > teto ? teto : r;
}
// THE ART OF A CARD, with the app's focus (ring or growth, focoprof.h), the skeleton while the art has not arrived, and the arrival fading in (revela.h). Returns the drawn box (larger than r0 when the focus grows).
static GfxRect cartaoArte(int i, GfxRect r0, const char *arte, float ac, Uint32 agora, int sel) {
  GfxRect r = r0;
  float raio = raioCard(r0.w, r0.h), aArte;
  GLuint t;
  if (sel) {
    if (ajustes_borda_foco()) foco_anel(r0, ajustes_raio_poster_px() / (r0.w < r0.h ? r0.w : r0.h), 1.0f, ac);
    else r = foco_zoom(r0, 1.0f);
  }
  t = arte && arte[0] ? tex_obter_larg(arte, r0.w) : 0;
  // Reveal state belongs to the poster, even after the final chronological sort.
  int arteIdx = (lay == VT_LAY_FLUXO || lay == VT_LAY_FILEIRAS) && i < orderN ? order[i] : i;   // Casa (2026-12-18): Fileiras regroups too
  aArte = arteIdx < VT_MAX ? revela_arte(&revArte[arteIdx], t != 0, agora) : 1.0f;
  if (!t || aArte < 0.999f)
    gfx_cor(r, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, ac);
  if (t) {
    gfx_tex_aspect_atual = tex_aspecto(arte);
    gfx_rect(r, t, GFX_CARD, sel ? 1.0f : 0.0f, 0, 0, raio, 0, 0, 0, ac * aArte);
    gfx_tex_aspect_atual = 0.0f;
  }
  return r;
}
static const char *artePoster(const CatItem *it) {
  const char *pp = posterprov_card_addon(it->origem, it->imdb, it->tmdb, it->tipo, it->poster);
  return pp[0] ? pp : it->backdrop;
}

static void fluxoCartaz(int i, float x0, float a, Uint32 agora) {
  CatItem it;
  float sombra;
  GfxRect r = fluxoRect(i, x0, &sombra), c;
  // The same clip as fluxoDesenhar: discard before asking for art or texture.
  if (r.x + r.w <= x0 - 24.0f || r.x >= fluxoFim() + 24.0f ||
      r.y + r.h <= VT_TOPO - 12.0f || r.y >= NV_TELA_H) return;
  if (!viewItem(i, &it)) return;
  ponteiro_alvo_faixa(r.x, r.y, r.w, r.h, VT_TOPO - 12.0f, NV_TELA_H, ponteiroCartaz, NULL, i, 0);
  c = cartaoArte(i, r, artePoster(&it), a, agora, i == foco && !tabFocus);   // o foco da Home
  if (sombra > 0.01f) gfx_cor(c, raioCard(c.w, c.h), 0.0f, 0.0f, 0.0f, a * sombra);
}
static void fluxoDesenhar(int n, float x0, float a, Uint32 agora) {
  float ax = x0, aw = fluxoFim() - x0, cx = fluxoCentro(x0), ly = fluxoLinhaY();
  float r, g, b;
  int c = (int)lroundf(fluxoPos), k;
  int vizinhos = ptv_gpu_fraca_atual() || gfx_efeitos_leves() ? 2 : 6;
  if (n <= 0 || fluxoPos < 0.0f) return;
  corColecao(&r, &g, &b);
  gfx_recorte(ax - 24.0f, VT_TOPO - 12.0f, aw + 48.0f, NV_TELA_H - VT_TOPO + 12.0f);
  // From the farthest to the focus: the nearest neighbour covers the one behind.
  for (k = vizinhos; k >= 1; k--) {
    if (c - k >= 0) fluxoCartaz(c - k, x0, a, agora);
    if (c + k < n) fluxoCartaz(c + k, x0, a, agora);
  }
  if (c >= 0 && c < n) fluxoCartaz(c, x0, a, agora);
  // The timeline: filled up to the centre (the time that has already passed), a tick and the year under each title; the one in focus grows as in the vertical one.
  gfx_cor((GfxRect){ ax, ly, aw, 2 }, 0, .48f, .47f, .46f, a * .45f);
  if (fluxoPos > 0.0f) gfx_cor((GfxRect){ ax, ly - 1, (cx - ax) * fminf(fluxoPos, 1.0f), 4 }, 0, r, g, b, a * .95f);
  for (k = c - vizinhos; k <= c + vizinhos; k++) {
    CatItem it;
    char ano[16];
    float sombra, t, tx;
    GfxRect q;
    int y;
    if (k < 0 || k >= n || !viewItem(k, &it)) continue;
    q = fluxoRect(k, x0, &sombra); tx = q.x + q.w * 0.5f;
    if (tx < ax || tx > ax + aw) continue;
    t = 1.0f - fminf(fabsf(k - fluxoPos), 1.0f);
    gfx_cor((GfxRect){ tx - 1.0f, ly - 6.0f, 2, 14 }, 0, .62f, .61f, .60f, a * (1.0f - sombra));
    y = yearOf(&it);
    if (y == 9999) snprintf(ano, sizeof ano, "—"); else snprintf(ano, sizeof ano, "%d", y);
    if (t < 0.99f) { TxtLinha yp = txt_linha(TXT_HERO_META, ano, 219, 210, 195, 255);
      txt_desenhar_alpha(yp, tx - yp.w * 0.5f, ly + 18.0f, a * 0.55f * (1.0f - t) * (1.0f - sombra * 0.5f)); }
    if (t > 0.01f) { TxtLinha yg = txt_linha(TXT_TITULO2, ano, 245, 240, 230, 255);
      txt_desenhar_alpha(yg, tx - yg.w * 0.5f, ly + 14.0f + (1.0f - t) * 10.0f, a * t); }
  }
  gfx_cor((GfxRect){ cx - 9.0f, ly - 8.0f, 18, 18 }, .5f, .95f, .95f, .97f, a);
  gfx_sem_recorte();
}

// The title sheet of the Cover Flow, BELOW the timeline and flush to the left: logo (or name), year · duration, genres, IMDb and the synopsis, compact.
static void fluxoInfo(float a, float x0) {
  CatItem it;
  float y = fluxoInfoY(), x = x0, w = fminf(1000.0f, fluxoFim() - x0);
  int nota;
  GLuint tl;
  if (!viewItem(foco, &it)) return;
  tl = it.logo[0] ? tex_obter_logo_larg(it.logo, 360.0f) : 0;
  if (tl && tex_aspecto(it.logo) > 0.0f) {
    float ap = tex_aspecto(it.logo), hL = 52.0f, wL = hL * ap;
    if (wL > 360.0f) { wL = 360.0f; hL = wL / ap; }
    gfx_rect((GfxRect){ x, y, wL, hL }, tl, tex_marca_escura(it.logo) ? GFX_MARCA : GFX_TEXTO,
             0, 0, 0, 0.0f, 1, 1, 1, a);
    y += hL + 10.0f;
  } else y += txt_bloco_corta(TXT_HEADLINE, it.titulo, 245, 245, 245, x, y, w, 38.0f, a, 1) + 10.0f;
  if (it.meta[0]) {
    TxtLinha t = txt_linha_corta(TXT_DET_META2, it.meta, 240, 241, 244, 255, 260.0f);
    txt_desenhar_alpha(t, x, y + (BADGE_H - t.h) * 0.5f, a);
    x += t.w + 14.0f;
  }
  if (it.classificacao[0] && ajustes_selo_idade()) { badge_desenhar(x, y, it.classificacao, BADGE_NEUTRO, a); x += 70.0f; }   // Casa (2026-12-17): R9
  if (it.genero[0]) {
    TxtLinha g = txt_linha_corta(TXT_CAPTION, it.genero, 196, 205, 219, 255, 420.0f);
    txt_desenhar_alpha(g, x, y + (BADGE_H - g.h) * 0.5f, a * 0.9f);
    x += g.w + 18.0f;
  }
  nota = imdbnota_obter(it.imdb, it.nota, !strcmp(it.tipo, "series"));
  badge_imdb(x, y, nota, 0, a);
  y += BADGE_H + 8.0f;
  if (it.sinopse[0])
    txt_bloco_corta(TXT_DET_META2, it.sinopse, 226, 229, 236, x0, y, w, 30.0f, a * 0.9f, 2);
}
static const char *arteDeitada(const CatItem *it) {
  return posterprov_card_formato(it->origem, it->imdb, it->tmdb, it->tipo,
                                 it->backdrop[0] ? it->backdrop : it->poster, 1);
}

// THE GRID POSTER (Grid and Decades): 2:3 art, title underneath, and in a ranking's Grid the small outlined number as always.
static void cartazGrade(int i, const CatItem *it, float cx, float cy, float w, float h,
                        float ac, Uint32 agora, int sel) {
  int c = sel ? 255 : 214;
  if (lay == VT_LAY_GRADE) {
    // THE USUAL GRID, pixel by pixel: the same radius and the same focus as before.
    GfxRect r0 = { cx, cy, w, h }, r = r0;
    float raio = ajustes_raio_poster_px() / VT_CARD_W, aArte;
    const char *arteCard = artePoster(it);
    GLuint t;
    if (sel && !ajustes_borda_foco()) r = foco_zoom(r0, 1.0f);
    if (sel && ajustes_borda_foco()) {
      GfxRect anel = { cx - NV_ANEL_FOCO, cy - NV_ANEL_FOCO,
                       w + 2 * NV_ANEL_FOCO, h + 2 * NV_ANEL_FOCO };
      float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
      if (ajustes_vidro()) gfx_vidro_cartao(r, raio, 1.0f, ac);
      else gfx_cor(anel, (ajustes_raio_poster_px() + NV_ANEL_FOCO) / (w + 2 * NV_ANEL_FOCO), ar, ag, ab, ac);
    }
    t = arteCard[0] ? tex_obter_larg(arteCard, w) : 0;
    aArte = i < VT_MAX ? revela_arte(&revArte[i], t != 0, agora) : 1.0f;
    if (!t || aArte < 0.999f)
      gfx_cor(r, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, ac);
    if (t) {
      gfx_tex_aspect_atual = tex_aspecto(arteCard);
      gfx_rect(r, t, GFX_CARD, sel ? 1.0f : 0.0f, 0, 0, raio, 0, 0, 0, ac * aArte);
      gfx_tex_aspect_atual = 0.0f;
    }
  } else cartaoArte(i, (GfxRect){ cx, cy, w, h }, artePoster(it), ac, agora, sel);
  marcaEstado((GfxRect){ cx, cy, w, h }, it, ac);
  if (lay != VT_LAY_GRADE || vtTelefone()) { TxtLinha l = txt_linha_corta(TXT_DET_META2, it->titulo, c, c, c, 255, w);
    txt_desenhar_alpha(l, cx, cy + h + 10.0f, ac * (sel ? 1.0f : 0.86f)); }
  if (ranked && lay == VT_LAY_GRADE) {
    char rank[8];snprintf(rank,sizeof rank,"%d",it->ranking > 0 ? it->ranking : i+1);
    TxtLinha edge=txt_linha(TXT_RANK,rank,234,236,241,255),ink=txt_linha(TXT_RANK,rank,17,18,22,255);
    float x=cx-10,y=cy+h-edge.h;
    for(int dx=-2;dx<=2;dx+=2)for(int dy=-2;dy<=2;dy+=2)txt_desenhar_alpha(edge,x+dx,y+dy,ac);
    txt_desenhar_alpha(ink,x,y,ac);
  }
}

// RANKING: large numeral in the gap on the left, the poster over its tip (the Dinamica's Top 10, full page). Casa: glass cipher, as on the home.
static void rankingCard(int i, const CatItem *it, float cx, float cy, float w, float h,
                        float ac, Uint32 agora, int sel) {
  char num[8];
  TxtLinha nu;
  snprintf(num, sizeof num, "%d", it->ranking > 0 ? it->ranking : i + 1);
  nu = txt_linha(TXT_RANK_GRANDE, num, 255, 255, 255, 255);
  if (nu.tex && nu.w > 0) {
    // It fits in the gap (100 px) plus the part the poster covers; "100" shrinks.
    float vao = 100.0f + 0.22f * w, e = vao / (float)nu.w, nw, nh;
    if (e > h * 0.86f / (float)nu.h) e = h * 0.86f / (float)nu.h;
    nw = nu.w * e; nh = nu.h * e;
    gfx_texto_vidro((GfxRect){ cx + 0.22f * w - nw, cy + h - nh * NV_TOP10_NUM_BASE, nw, nh },
                    nu.tex, 1.6f, ac);
  }
  cartaoArte(i, (GfxRect){ cx, cy, w, h }, artePoster(it), ac, agora, sel);
  marcaEstado((GfxRect){ cx, cy, w, h }, it, ac);
  { int c = sel ? 255 : 214;
    TxtLinha l = txt_linha_corta(TXT_DET_META2, it->titulo, c, c, c, 255, w);
    txt_desenhar_alpha(l, cx, cy + h + 10.0f, ac * (sel ? 1.0f : 0.86f)); }
}

// SAGA: the chapter lying down with its number and, above the line, the TRAIL: one node per chapter, solid in the accent when already watched, and the stretch between two watched chapters lit. It is the franchise's "where I stopped" without opening anything.
static void sagaCard(int i, const CatItem *it, float cx, float cy, float w, float h,
                     float ac, Uint32 agora, int sel, int n) {
  float ar, ag, ab, ty = cy - VT_SAGA_TRILHA * 0.5f - 2.0f;
  int visto = celVisto[i];
  char cap[48];
  ajustes_acento(&ar, &ag, &ab);
  // Trecho ate o proximo capitulo da MESMA linha.
  if (i + 1 < n && celLin[i + 1] == celLin[i]) {
    int aceso = visto && celVisto[i + 1];
    float x1 = cx + w * 0.5f, x2 = x0Atual + celX[i + 1] + celW[i + 1] * 0.5f;
    if (aceso) gfx_cor((GfxRect){ x1, ty - 2.0f, x2 - x1, 4.0f }, 0.5f, ar, ag, ab, ac * 0.9f);
    else gfx_cor((GfxRect){ x1, ty - 1.0f, x2 - x1, 2.0f }, 0.5f, 1, 1, 1, ac * 0.20f);
  }
  { float d = sel ? 22.0f : 16.0f;
    GfxRect no = { cx + w * 0.5f - d * 0.5f, ty - d * 0.5f, d, d };
    if (visto) gfx_cor(no, 0.5f, ar, ag, ab, ac);
    else { gfx_cor(no, 0.5f, 0.12f, 0.13f, 0.15f, ac);
           gfx_rect(no, 0, GFX_ANEL, 0, 2.0f / d, 0, 0.5f, 1, 1, 1, ac * (sel ? 0.95f : 0.45f)); } }
  { GfxRect r = cartaoArte(i, (GfxRect){ cx, cy, w, h }, arteDeitada(it), ac, agora, sel);
    char nn[8];
    TxtLinha l;
    float raio = raioCard(r.w, r.h);
    gfx_veu_base(r, raio, 0.5f, 0.75f * ac);
    snprintf(nn, sizeof nn, "%02d", i + 1);
    l = txt_linha(TXT_TITULO2, nn, 246, 247, 250, 255);
    txt_desenhar_alpha(l, r.x + 20.0f, r.y + r.h - l.h - 14.0f, ac * 0.96f);
    if (visto) badges_check_cartao(r, 0, ac);
    else if (it->progresso > 0) badges_progresso(r, it->progresso / 100.0f, ac); }
  snprintf(cap, sizeof cap, i18n("Capítulo %d"), i + 1);
  { TxtLinha e = txt_linha(TXT_MINI, cap, 170, 176, 188, 255);
    int c = sel ? 255 : 226;
    TxtLinha t = txt_linha_corta(TXT_CW_TITULO, it->titulo, c, c, c, 255, w);
    char ano[16]; int y = yearOf(it);
    txt_desenhar_alpha(e, cx, cy + h + 12.0f, ac * 0.9f);
    txt_desenhar_alpha(t, cx, cy + h + 12.0f + e.h + 4.0f, ac);
    if (y != 9999) {
      TxtLinha a; snprintf(ano, sizeof ano, "%d", y);
      a = txt_linha(TXT_MINI, ano, 170, 176, 188, 255);
      txt_desenhar_alpha(a, cx + w - a.w, cy + h + 12.0f, ac * 0.9f);
    } }
}

// MURAL: a landscape tile with the name inside, over the base veil. In the large one, the title's logo (when there is one) and the meta line.
static void muralTile(int i, const CatItem *it, float cx, float cy, float w, float h,
                      float ac, Uint32 agora, int sel) {
  GfxRect r = cartaoArte(i, (GfxRect){ cx, cy, w, h }, arteDeitada(it), ac, agora, sel);
  int grande = i % 5 == ((i / 5) & 1 ? 2 : 0);
  float pad = grande ? 28.0f : 18.0f, yb = r.y + r.h - pad;
  gfx_veu_base(r, raioCard(r.w, r.h), grande ? 0.55f : 0.62f, 0.85f * ac);
  int nome = ajustes_mural_titulos();   // #521
  if (grande && it->meta[0]) {
    TxtLinha m = txt_linha_corta(TXT_HERO_META, it->meta, 222, 226, 234, 255, r.w - 2 * pad);
    yb -= m.h; txt_desenhar_alpha(m, r.x + pad, yb, ac * 0.92f); yb -= 8.0f;
  }
  if (nome) { GLuint tl = grande && it->logo[0] ? tex_obter_logo_larg(it->logo, 320.0f) : 0;
    float ap = tl ? tex_aspecto(it->logo) : 0.0f;
    if (tl && ap > 0.0f) {
      float wl = vtTelefone() ? fminf(320.0f, r.w - 2 * pad) : 320.0f, hl = wl / ap;
      if (hl > 96.0f) { hl = 96.0f; wl = hl * ap; }
      gfx_rect((GfxRect){ r.x + pad, yb - hl, wl, hl }, tl,
               tex_marca_escura(it->logo) ? GFX_MARCA : GFX_TEXTO, 0, 0, 0, 0, 1, 1, 1, ac);
    } else {
      int c = sel ? 255 : 236;
      TxtLinha t = txt_linha_corta(grande ? TXT_TITULO2 : TXT_DET_META2, it->titulo, c, c, c, 255,
                                   r.w - 2 * pad);
      txt_desenhar_alpha(t, r.x + pad, yb - t.h, ac);
    } }
}

// DECADES: the section header. Large numeral, the count is a thread running to the end of the grid. `fixo` = the copy pinned to the top while the section scrolls underneath.
// Section header (accent bar, name, count and a hairline up to `fim`): shared by the Decades and the Fileiras (Casa 2026-12-18).
static void cabecalhoSecao(const char *ano, int total, float x0, float y, float a, float fim) {
  char qtd[48];
  float ar, ag, ab;
  TxtLinha t, q;
  snprintf(qtd, sizeof qtd, i18n(total == 1 ? "%d título" : "%d títulos"), total);
  ajustes_acento(&ar, &ag, &ab);
  t = txt_linha(TXT_TITULO2, ano, 244, 245, 248, 255);
  q = txt_linha(TXT_HERO_META, qtd, 176, 182, 194, 255);
  gfx_cor((GfxRect){ x0, y + 16.0f, 6.0f, t.h - 14.0f }, 3.0f / (t.h - 14.0f), ar, ag, ab, a);
  txt_desenhar_alpha(t, x0 + 22.0f, y + 8.0f, a);
  txt_desenhar_alpha(q, x0 + 22.0f + t.w + 20.0f, y + 8.0f + (t.h - q.h) * 0.6f, a * 0.9f);
  gfx_cor((GfxRect){ x0 + 22.0f + t.w + q.w + 44.0f, y + 8.0f + t.h * 0.55f,
                     fmaxf(0.0f, fim - (x0 + 22.0f + t.w + q.w + 44.0f)), 1.0f }, 0, 1, 1, 1, a * 0.16f);
}
static void cabecalhoDecada(int k, float x0, float y, float a) {
  char ano[24];
  if (decAno[k]) snprintf(ano, sizeof ano, i18n("Anos %d"), decAno[k]);
  else snprintf(ano, sizeof ano, "%s", i18n("Sem data"));
  cabecalhoSecao(ano, decQtd[k], x0, y, a, x0 + VT_CW);
}

// THE DISPLAY SELECTOR (direction A, 14/10): glass segmented control with one icon per display, in the cycle's order; the open one shows its name. It sits on the ring's line (`cy`), ending at the right edge of the clock island. FOCUS = the solid pill of the top bar; the "OK troca" hint only appears then, on the left.
// ONE CONTROL ONLY (owner, 14/10: "this style tab button is loose"): the tab style, when there are tabs, is the last segment of the SAME rail.
#ifdef NV_TOUCH_UI
// Phone: tapping the selector switches to the next display (the open rail is not drawn there).
static void toqueExibicao(int a, int b) {
  (void)a; (void)b;
  if (!vtTelefone() || !collection || !aberta) return;
  toqueLivre = 0; toquerol_limpar(&toqueAbas);
  tabFocus = 1; tabCursor = cabN();
  alternarExibicao();
}
#endif
static void botaoExibicao(float a, float cy) {
  const float H = NV_CTRL_H, S = 52.0f, P = 4.0f;
  float f = pillAnim, xd = NV_TELA_W - (vtTelefone() ? 48.0f : NV_ILHA_MARGEM_D);
  int est = nAbas() > 0, fe = tabFocus && tabCursor == cabN() + 1, nl = (int)sizeof LAY_CICLO;
  // RECOLHIDO (dono, 15/10): so a exibicao aberta, ate o OK abrir o trilho.
  int aberto = exibAberta && tabFocus && tabCursor == cabN() && !vtTelefone(), so = !aberto;
  int tinta = gfx_vidro_tinta(f), tn = gfx_vidro_tinta(aberto && LAY_CICLO[exibCursor] != lay ? 0.0f : f);
  TxtLinha nome = txt_linha_corta(TXT_AJ_SEG, LAY_NOME[lay], tn, tn, tn, 255, 260.0f);
  float selW = 50.0f + nome.w + 20.0f, w = P * 2.0f + S * ((so ? 0 : nl - 1) + est) + selW;
  float x = xd - w, sx = x + P;
  GfxRect trilho = { x, cy - H * 0.5f, w, H };
  cabSw = trilho; cabFim = fmaxf(cabFim, trilho.y + trilho.h);
#ifdef NV_TOUCH_UI
  if (vtTelefone()) {
    // The drawing stays unchanged; reserve a 48dp touch target in the header.
    float minimo = 144.0f / vtEscala();
    float hitW = fmaxf(trilho.w, minimo), hitH = fmaxf(trilho.h, minimo);
    float hitX = fminf(trilho.x, NV_TELA_W - 48.0f - hitW);
    float hitY = fmaxf(0.0f, trilho.y + (trilho.h - hitH) * .5f);
    if (lay != VT_LAY_VITRINE) hitY = fminf(hitY, VT_TOPO - 12.0f - hitH);
    ponteiro_alvo(hitX, hitY, hitW, hitH, NULL, toqueExibicao, 0, 0);
  }
#endif
  // The material of the clock island (ilha.c): glass, or the flat panel with a rim when glass is off (minimum effects, old TVs).
  if (ajustes_vidro()) gfx_vidro_painel(trilho, NV_RAIO_PILL, 0.62f, a);
  else { gfx_cor(trilho, NV_RAIO_PILL, 0.12f, 0.124f, 0.143f, 0.92f * a);
         gfx_anel(trilho, NV_RAIO_PILL, 1.5f, 1, 1, 1, 0.085f * a); }
  for (int k = 0; k < nl; k++) {
    int sel = LAY_CICLO[k] == lay, cur = aberto ? k == exibCursor : sel;
    if (so && !sel) continue;
    GfxRect s = { sx, trilho.y + P, sel ? selW : S, H - P * 2.0f };
    float ic = cur && f > 0.5f ? tinta / 255.0f : 1.0f;
    if (sel) gfx_cor(s, NV_RAIO_PILL, 1, 1, 1, 0.14f * (1.0f - (cur ? f : 0.0f)) * a);
    if (cur) gfx_vidro_pilula_cheia(s, NV_RAIO_PILL, f, a);
    if (sel) txt_desenhar_alpha(nome, s.x + 50.0f, s.y + (s.h - nome.h) * 0.5f, a);
    gfx_icone((GfxRect){ s.x + 15.0f, s.y + (s.h - 22.0f) * 0.5f, 22, 22 }, LAY_ICONE[LAY_CICLO[k]],
              ic, ic, ic, (sel || cur ? 1.0f : 0.58f) * a);
    sx += s.w;
  }
  if (est) {   // the tab style: the last segment of the same rail
    GfxRect seg = { sx, trilho.y + P, S, H - P * 2.0f };
    float c = fe ? gfx_vidro_tinta(1.0f) / 255.0f : 1.0f;
    if (fe) gfx_vidro_pilula_cheia(seg, NV_RAIO_PILL, 1.0f, a);
    else gfx_cor((GfxRect){ seg.x, seg.y + 10.0f, 1.0f, seg.h - 20.0f }, 0, 1, 1, 1, 0.14f * a);
    gfx_icone((GfxRect){ seg.x + 15.0f, seg.y + (seg.h - 22.0f) * 0.5f, 22, 22 }, "aj_layout-list", c, c, c,
              (fe ? 1.0f : 0.58f) * a);
    ponteiro_alvo(seg.x, seg.y, seg.w, seg.h, ponteiroCab, NULL, cabN() + 1, 0);
  }
  if (f > 0.05f) {   // the hint only on focus, on the same line: the grid stays clear
    TxtLinha d = txt_linha(TXT_ILHA_SUB, "OK troca a exibição", 225, 228, 235, 255);
    txt_desenhar_alpha(d, x - 20.0f - d.w, cy - d.h * 0.5f, 0.72f * f * a);
  }
}

static void botaoMaisVistos(float a, float x0, float y, int linha) {
  if (!temMaisVistos()) return;
  float f = !tabFocus && (lay != VT_LAY_VITRINE || (vitFR < vitN && vitLin[vitFR].mais)) ? 1.0f : 0.0f, h = 60.0f;
  int cor = f > 0.5f ? ajustes_tinta_foco() : 214;
  float livre = fmaxf(1.0f, vtFim() - x0 - 44.0f);
  TxtLinha t = txt_linha_corta(TXT_HERO_META, i18n("Carregar mais"), cor, cor, cor, 255, livre);
  GfxRect botao = { x0, y, t.w + 44.0f, h };
  gfx_cor(botao, NV_RAIO_PILL, 1, 1, 1, 0.07f * a);
  focoAbaFonte(botao, f, a);
  txt_desenhar_alpha(t, botao.x + 22.0f, botao.y + (h - t.h) * 0.5f, a);
  ponteiro_alvo(botao.x, botao.y, botao.w, botao.h,
                ponteiroMaisVistos, carregarMaisVistos, linha, 0);
}

static void vitDesenhar(float a, float x0) {
  vitProjetar();
  float w, h, passo, rot, pas = vitPasso(), topo = vitTopo();
  CatItem *hero = vitChave(vitHeroAtual), *ant = vitChave(vitHeroAnt);
  int arte = 0;
  const int redonda = vitRedonda();
  home_vitrine_medida(&w, &h, &passo, &rot, redonda);
#ifdef NV_TOUCH_UI
  if (vtTelefone()) {
    vitPonteiroPronto = 0;
    memset(vitPonteiroVisivel, 0, (size_t)vitLinCap * sizeof *vitPonteiroVisivel);
    memset(vitPonteiroTudoVisivel, 0, (size_t)vitLinCap * sizeof *vitPonteiroTudoVisivel);
    for (int r = 0; r < VIT_LIN_MAX; r++) vitToqueX[r].offset = NULL;
    toquerol_vincular(&vitToqueY, (GfxRect){x0, NV_SHELF_TOP - 8.0f,
      NV_TELA_W - x0, NV_TELA_H - NV_SHELF_TOP + 8.0f}, vtEscala(), 0.0f, vitToqueMaxY(), 1, &vitScroll);
    ponteiro_rolagem(toqueVitrineRolar);
  }
#endif
  // The whole screen is already painted by the highlight's art (and the frame's clear): only the opening/exit, with the Home underneath, needs the dark background.
  if (a < 0.99f) { GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a); }
  if (hero) {
    if (ant && vitHeroEntra < 1.0f) arte |= home_vitrine_arte(ant, a);
    arte |= home_vitrine_arte(hero, a * (ant ? vitHeroEntra : 1.0f));
  }
  if (!arte) fundoColecao(a);
  degradeMarca(a, home_vitrine_layout() == HOME_LAYOUT_DINAMICA ? NV_TELA_H : NV_SHELF_TOP);
  // The highlight block starts below the header (ring and caption go down to ~34 px from the centre of the line), with slack: a wide logo, tall or a name in text.
  cabCy = NV_ILHA_Y + NV_ILHA_H + 14.0f + NV_CTRL_H * 0.5f;
  if (hero) vitHeroTopo = home_vitrine_texto(hero, topo, cabCy + 34.0f + VIT_CAB_FOLGA, a);

  // The rows, clipped below the highlight's text.
  gfx_recorte(0.0f, topo - 8.0f, NV_TELA_W, NV_TELA_H - topo + 8.0f);
  for (int r = 0; r < vitN; r++) {
    float y = topo + r * pas - vitScroll, cy = y + VIT_TITULO_H;
    float ac = a * (r == vitFR ? 1.0f : 0.78f);
    VitLin *l = &vitLin[r];
    TxtLinha tt;
    if (y > NV_TELA_H) break;
    if (y + pas < topo - 8.0f) continue;
    tt = txt_linha_corta(TXT_ROW_TITULO, l->nome[0] ? l->nome : "—", 245, 246, 249, 255, 900);
    txt_desenhar_alpha(tt, x0, y, ac);
    if (l->n > 0) {
#ifdef NV_TOUCH_UI
      if (vtTelefone()) {
        float top = fmaxf(cy, NV_SHELF_TOP - 8.0f), bottom = fminf(cy + h + rot, NV_TELA_H);
        toquerol_vincular(&vitToqueX[r], (GfxRect){x0, top, NV_TELA_W - x0, fmaxf(0.0f, bottom - top)},
                         vtEscala(), 0.0f, vitToqueMaxX(r), 0, &vitSx[r]);
      }
#endif
      for (int c = 0; c < vitColunas(r); c++) {
        float cx = x0 + c * passo - vitSx[r];
        GfxRect base = { cx, cy, w, h }, card = base;
        int sel = r == vitFR && c == vitFC && !tabFocus;
        if (cx + w < 0.0f) continue;
        if (cx > NV_TELA_W) break;
        float left = fmaxf(base.x, x0), right = fminf(base.x + base.w, NV_TELA_W);
        if (sel) {
          if (ajustes_borda_foco()) {
            if (!redonda || c == l->n)
              foco_anel(base, ajustes_raio_poster_px() / (w < h ? w : h), 1.0f, a);
          } else card = foco_zoom(base, 1.0f);
        }
        if (c == l->n) {
          float raio = ajustes_raio_poster_px() / h;
          gfx_cor(card, raio, 1, 1, 1, ac * (sel ? .16f : .06f));
          gfx_rect(card, 0, GFX_ANEL, 0, 2.0f / h, 0, raio, 1, 1, 1, ac * (sel ? .82f : .12f));
          TxtLinha seta = txt_linha(TXT_TITULO2, "→", 236, 237, 242, 255);
          TxtLinha rotulo = txt_linha_corta(TXT_ROW_TITULO, i18n("Ver tudo"), 238, 240, 245, 255, w - 24.0f);
          float by = card.y + (card.h - seta.h - 14.0f - rotulo.h) * .5f;
          txt_desenhar_alpha(seta, card.x + (card.w - seta.w) * .5f, by, ac);
          txt_desenhar_alpha(rotulo, card.x + (card.w - rotulo.w) * .5f, by + seta.h + 14.0f, ac);
        } else home_vitrine_cartao(vitItem(r, c), base, card, ac, redonda, sel ? 1.0f : 0.0f);
#ifdef NV_TOUCH_UI
        if (vtTelefone() && right > left && base.y + base.h > NV_SHELF_TOP - 8.0f && base.y < NV_TELA_H) {
            if (c == l->n) {
              vitPonteiroTudoVisivel[r] = 1;
              ponteiro_alvo_faixa(left, base.y, right - left, base.h,
                NV_SHELF_TOP - 8.0f, NV_TELA_H, ponteiroVitrineTudo, abrirVitrineTudo,
                r, vitPonteiroGeracao);
              continue;
            }
            guardarChave(&vitPonteiroChave[r][c], vitItem(r, c));
            vitPonteiroVisivel[r][c] = 1;
            ponteiro_alvo_faixa(left, base.y, right - left, base.h,
              NV_SHELF_TOP - 8.0f, NV_TELA_H, ponteiroVitrine, abrirVitrine,
              r * VIT_ITENS + c, vitPonteiroGeracao);
        }
#endif
        if (!vtTelefone() && right > left && base.y + base.h > topo - 8.0f && base.y < NV_TELA_H)
          vitRegistraAlvoTv(r, c, left, right, base.y, base.y + base.h, topo - 8.0f);
      }
    } else if (l->estado == VIT_VAZIA || l->estado == VIT_PRONTA ||
               (vitLin[r].mais && !vitLin[r].n)) {
      const ColSource *s = vitMulti && collection && r < collection->nSources
                            ? &collection->sources[r] : NULL;
      const char *msg = l->semFonte ? mensagemSemFonte(s)
                                    : i18n("Nenhum título nesta lista.");
      TxtLinha m = txt_linha_corta(TXT_DET_META2, msg, 196, 202, 213, 255, 1200);
      txt_desenhar_alpha(m, x0, cy + 12.0f, ac * 0.9f);
      if (l->mais) botaoMaisVistos(ac, x0, cy + 60.0f, r);
    } else {
      // Skeleton while the row waits its turn or the network.
      for (int c = 0; c < 8; c++) {
        GfxRect e = { x0 + c * passo, cy, w, h };
        if (e.x > NV_TELA_W) break;
        gfx_cor(e, ajustes_raio_poster_px() / h, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                NV_COR_ESQUELETO_B, ac * 0.7f);
      }
    }
  }
  if (!vitN) {   // nothing to split into rows yet: says why
    const char *msg = semFonte
      ? mensagemSemFonte(collection && source < collection->nSources ? &collection->sources[source] : NULL)
      : desc_vertudo_erro() ? "Não foi possível carregar. OK para tentar novamente."
      : desc_vertudo_carregando() ? "Carregando títulos…" : "Nenhum título nesta lista.";
    txt_desenhar_alpha(txt_linha_corta(TXT_DET_META2, msg, 196, 202, 213, 255, 1200),
                       x0, topo + 20.0f, a);
  }
  gfx_sem_recorte();

  // The top strip: the collection this belongs to and the "Exibição" button.
  { TxtLinha eb = txt_linha(TXT_HERO_META, rotuloGrupo(), 214, 219, 227, 255);
    const char *wm = wordmarkServico();
    GLuint tl = wm[0] ? tex_obter_logo_larg(wm, 420.0f) : 0;
    float ap = tl ? tex_aspecto(wm) : 0.0f;
    if (tl && ap > 0.0f) {   // the wordmark fits on the island's line
      float wl = 420.0f, hl = wl / ap;
      if (hl > NV_ILHA_H) { hl = NV_ILHA_H; wl = hl * ap; }
      gfx_rect((GfxRect){ x0, NV_ILHA_Y, wl, hl }, tl, tex_marca_escura(wm) ? GFX_MARCA : GFX_TEXTO,
               0, 0, 0, 0, .96f, .97f, .98f, a);
    } else {
      // ONE LINE ONLY (owner, 14/10): supertitle and name side by side, on the same baseline, centred on the clock island; the name cuts off before it.
      float ex = grupo("Streaming") ? x0 : x0 + eb.w + 20.0f;
      TxtLinha tt = txt_linha_corta(TXT_TITULO3, titulo, 246, 247, 250, 255,
                                    NV_TELA_W - NV_ILHA_MARGEM_D - NV_ILHA_REP_W - 40.0f - ex);
      float ty = NV_ILHA_Y + (NV_ILHA_H - tt.h) * 0.5f, base = ty + tt.h * 0.8f;
      if (!grupo("Streaming")) txt_desenhar_alpha(eb, x0, base - eb.h * 0.8f, a * 0.85f);
      txt_desenhar_alpha(tt, ex, ty, a);
      cabEb = (GfxRect){ x0, base - eb.h * 0.8f, eb.w, eb.h }; cabTt = (GfxRect){ ex, ty, tt.w, tt.h };
    } }
  // Ring and selector on the bottom line, as in the other displays.
  cabFim = 0.0f;
  if (listaDePessoa() && vcTotal > 0 && !vtTelefone()) linhaVistos(x0, cabCy, a);
  botaoExibicao(a, cabCy);
#ifdef NV_TOUCH_UI
  if (vtTelefone()) vitPonteiroPronto = 1;
#endif
}

void vertudo_desenhar(Uint32 agora) {
  float a = anim, x0 = vtInicio();
  int n = nItens(), i, lin0 = -1;
  float corteTopo = VT_TOPO - 12.0f;
  if (a < 0.01f) return;
  float escalaAnterior = gfx_escala();
  gfx_escala_sair(vtEscala());
#ifdef NV_TOUCH_UI
  toqueAbas.offset = NULL;
  ponteiro_rolagem(toqueVertudoRolar);
#endif
  if (n > VT_MAX) n = VT_MAX;
  if (lay == VT_LAY_VITRINE) {
    vitDesenhar(a, x0);
    gfx_escala_sair(escalaAnterior);
    return;
  }
  n = atualizarGrade();
  x0Atual = x0;
  if (ondaArmada && n > 0) { ondaEm = agora ? agora : 1u; ondaArmada = 0; }
  if (ondaEm && revela_onda_fim(ondaEm, agora)) ondaEm = 0;
  { GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a); }
  themeBackground(a);

  // DECADES: the header of the section above stays PINNED to the top while it scrolls; the posters now clip below it. The next section, on arriving, erases the pinned copy (without pushing up against the tabs).
  int presa = -1; float presaA = 0.0f;
  if (lay == VT_LAY_DECADAS && decN) {
    for (int k = 0; k < decN; k++) if (VT_TOPO + decY[k] - scrollY <= VT_TOPO + 0.5f) presa = k;
    if (presa >= 0) {
      float prox = presa + 1 < decN ? VT_TOPO + decY[presa + 1] - scrollY : 1e9f;
      presaA = anim_clamp((prox - VT_TOPO) / VT_DEC_H - 0.25f, 0.0f, 1.0f);
      corteTopo = VT_TOPO + VT_DEC_H - 24.0f;
    }
  }

  // THE GRID IS CLIPPED BELOW THE HEADER.
  //
  // The header was already drawn in a fixed position, but the posters went BEHIND it when scrolling: the title sat on moving image and became "background". The clip solves it without needing an opaque strip: whatever rises above the top is simply not drawn.
  if (lay == VT_LAY_DECADAS) {
    gfx_recorte(0.0f, VT_TOPO - 12.0f, NV_TELA_W, NV_TELA_H - VT_TOPO + 12.0f);
    for (int k = 0; k < decN; k++) {
      float hy = VT_TOPO + decY[k] - scrollY;
      if (k == presa || hy > NV_TELA_H || hy + VT_DEC_H < VT_TOPO) continue;
      cabecalhoDecada(k, x0, hy, a);
    }
    if (presa >= 0 && presaA > 0.01f) cabecalhoDecada(presa, x0, VT_TOPO, a * presaA);
    gfx_sem_recorte();
  }
  if (lay == VT_LAY_FLUXO) fluxoDesenhar(n, x0, a, agora);
  // Casa (2026-12-18): Fileiras also clips on the sides: posters slide under the left edge and are cut at the panel's gap, never over the panel.
  if (lay == VT_LAY_FILEIRAS) gfx_recorte(x0 - 24.0f, corteTopo, vtFim() - x0 + 24.0f, NV_TELA_H - corteTopo);
  else gfx_recorte(0.0f, corteTopo, NV_TELA_W, NV_TELA_H - corteTopo);
  for (int r = 0; lay == VT_LAY_FILEIRAS && r < filN && r < VT_FIL_MAX; r++) {
    float hy = VT_TOPO + filY[r] - scrollY;
    if (hy > NV_TELA_H || hy + VT_FIL_CAB < corteTopo) continue;
    cabecalhoSecao(filNome[r], filQtd[r], x0, hy, a, vtFim());
  }
  gradePonteiroRevisao = gradeRevisao; gradePonteiroValido = 1;
  for (i = 0; lay != VT_LAY_FLUXO && i < n; i++) {
    float cx = x0 + celX[i], cy = VT_TOPO + celY[i] - scrollY;
    float w = celW[i], h = celH[i];
    CatItem it;
    int sel = (i == foco) && !tabFocus;
    if (cy > NV_TELA_H) { if (lay != VT_LAY_MURAL) break; else continue; }
    if (cy + h + 120.0f < corteTopo) continue;
    if (lay == VT_LAY_FILEIRAS) {
      cx -= filDesl(i);
      if (cx + w < x0 - 24.0f || cx > vtFim()) continue;   // outside the row's window
    }
    if (lin0 < 0) lin0 = celLin[i];
    // WAVE: each poster rises a few pixels and gains opacity with a delay per visible column and row (revela.h). Only on the first appearance.
    float entra = ondaEm ? revela_entra(ondaEm, revela_onda_atraso(lay == VT_LAY_FILEIRAS && celCol[i] > 7 ? 7 : celCol[i],
                                         celLin[i] - lin0), agora) : 1.0f;
    // PAGES (#205): the new page slides in from the side it came from.
    float desl = pgSlide * 72.0f;
    float ac = a * entra * (1.0f - 0.8f * fminf(1.0f, fabsf(pgSlide)));
    if (ac < 0.005f) continue;
    cx += desl;
    cy += (1.0f - entra) * NV_ENTRA_DY;
    if (lay == VT_LAY_LINHA) { GfxRect r=vtTimelineCard(cy); ponteiro_alvo_faixa(r.x,r.y,r.w,r.h,corteTopo,NV_TELA_H,ponteiroCartaz,NULL,i,0); }
    else ponteiro_alvo_faixa(cx,cy,w,h+40.0f,corteTopo,NV_TELA_H,ponteiroCartaz,NULL,i,0);
    if (lay == VT_LAY_LINHA) { timelineCard(i, cy, ac, x0 + desl); continue; }
    if (!viewItem(i, &it)) continue;
    switch (lay) {
      case VT_LAY_RANKING: rankingCard(i, &it, cx, cy, w, h, ac, agora, sel); break;
      case VT_LAY_SAGA:    sagaCard(i, &it, cx, cy, w, h, ac, agora, sel, n); break;
      case VT_LAY_MURAL:   muralTile(i, &it, cx, cy, w, h, ac, agora, sel); break;
      default:             cartazGrade(i, &it, cx, cy, w, h, ac, agora, sel);
    }
  }
  if (!n) botaoMaisVistos(a, x0, VT_TOPO + 32.0f, 0);
  if(!n&&desc_vertudo_carregando())for(int i=0;i<VT_COLS;i++) {
    float w=vtTelefone()&&!timeline?VT_CARD_W:248.0f;
    float h=vtTelefone()&&!timeline?VT_CARD_H:372.0f;
    gfx_cor((GfxRect){x0+i*(w+VT_GAP_X),VT_TOPO,w,h},.06f,.12f,.13f,.15f,a);
  }
  // What passes the base fades into the background, it is not cut dead at the edge of the screen. The panel comes after and sits on top.
  if (n > 0 && lay != VT_LAY_FLUXO)
    gfx_rect((GfxRect){ 0, NV_TELA_H - 120.0f, NV_TELA_W, 120.0f }, 0, GFX_VEU_BAIXO,
             0, 0, 0, 0, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 0.92f * a);
  gfx_sem_recorte();

  // HEADER on top of the clip, so it never competes with the art.
  themeHeader(a,x0);
  if (collection) botaoExibicao(a, cabCy);

  if (n > 0 && !vtTelefone()) { if (lay == VT_LAY_FLUXO) fluxoInfo(a, x0); else painel(a); }
  gfx_escala_sair(escalaAnterior);
}
