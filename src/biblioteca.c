// Library, aligned with the web app screen (MEASURED running, owner profile).
//
// ------------------------------------------------------------------------
// WHAT CHANGED, AND WHY
//
// The port had three CENTERED pills ("Minha Lista" / "Comprados" /
// "Gêneros") and a grid of 6 columns of 212. Measuring the web screen, the
// structure is another one and has FOUR bands, all left-aligned at x=96:
//
//   .library-page-title    "Biblioteca" 56/600, letter-spacing 1, at (96,48)
//   .library-page-source   "NUVIO" badge 28/500 rgb(128,128,128) ls 4, on the RIGHT
//   .library-view-mode-row y=136: tabs, the active one highlighted and the
//                          others plain text only
//   .library-picker-row    y=212: compact pills in a row, 56 tall, with label
//                          and value on the same line
//   .library-grid          6 columns of 268 (auto-fill with minimum 252 over
//                          the 1728 usable px, gutter 24), poster 2:3 =
//                          268x402 radius 24 with a 4px border INSIDE, title
//                          32/500 at 16 below the poster; row step 487.8
//
// ------------------------------------------------------------------------
// THE RENEWAL OF 16/09/2026: owner's request, word for word: "manda um
// subagent pra biblioteca dar uma renovada, colocar a opcao de ver listas do
// traktv, do simkl, do nuvio, ter a opcao de ver em card ou em lista. e tb
// procurar nas listas publicas do traktv. com a opcao de fixar ela na
// biblioteca ou adicionar a home"
//
// THREE THINGS CAME IN, and none of them is a new screen:
//
//   1. A THIRD VIEW MODE, "Listas". Salvos and Coleção keep showing TITLES;
//      Listas shows SETS: the Trakt lists, the five Simkl states, the
//      collection folders of the Nuvio account, the public Trakt lists and
//      what has already been pinned here. Opening one of them swaps the grid
//      for its items, on the SAME screen: pushing that into a new screen would
//      cost an entry in app.c and gain nothing that a breadcrumb does not
//      solve.
//
//   2. DISPLAY: poster or list. It is the third selector, and it applies to
//      the three grids (titles, lists and the items of a list). The choice is
//      LOCAL and PER PROFILE (bibliotecaui-p<N>.txt), for the same reason
//      written at the top of fileiras.h: the TV has no way to push this back
//      to the account without risking erasing the settings of the other
//      devices.
//
//      MEMORY, which is not a detail here: the list asks for the art with
//      tex_obter_larg(url, 64) and not tex_obter. The decoding ceiling comes
//      from the drawn width (see tex_cache.h), so the 64 px thumbnail costs a
//      fraction of the 268 poster, and only the VISIBLE rows request a texture,
//      because the drawing loop already rejects what is off screen. A list that
//      kept every poster alive would be a regression in the 96 MB budget of
//      tex_cache, which the owner's own report already saturates.
//
//   3. PIN and ADD TO HOME, inside an open list. Pinning keeps the list in the
//      profile file (src/listas.c). Adding to home does NOT invent a mechanism:
//      the Trakt list becomes a collection folder with source `prov="trakt"` +
//      `traktLista`, which is exactly what the website editor writes and what
//      descoberta.c already fetches from /lists/<id>/items. The Nuvio folder
//      already has its own row: what changes is the on/off switch for it in
//      fileiras.c.
//
// Two decisions that came from mistakes already made in other screens of this app:
//
//   1. The CHOSEN pill stays marked when the focus moves down to the grid. It
//      was the same problem as the season tabs of the detail screen: without a
//      chosen state separate from the focus, the user loses track of where
//      they are.
//   2. Scrolling moves the MINIMUM needed for the focused row to fit. Aligning
//      the focused row to the top pushes the header off screen on the first
//      descent.
#include "menu.h"
#include "biblioteca.h"
#include "posterprov.h"
#include "contalib.h"
#include "salvos.h"
#include "artemetahub.h"
#include "extras.h"
#include "detail.h"
#include "badges.h"
#include "listas.h"
#include "teclado.h"
#include "trakt.h"
#include "simkl.h"
#include "gfx.h"
#include "text.h"
#include "sinopse.h"
#include "tex_cache.h"
#include "focus.h"
#include "anim.h"
#include "revela.h"
#include "layout.h"
#include "segurar.h"
#include "ajustes.h"
#include "nlanc.h"
#include "ctxmenu.h"
#define NV_TXT_TELA   // NV_TELA_W/H = virtual screen size of the text scale (escala.h)
#include "escala.h"
#include "telefoneui.h"
#include "ponteiro.h"

// Text ink over the focus: in glass the focus is only an outline over a dark
// surface, so the text stays LIGHT even with the white highlight (which calls
// for dark). GLASS UI (owner, 02/10, mockup "ilha" screen 9): the LINE focus is
// a light surface in both materials, so the text of the focused line is always
// light (255 / 205). Only the BUTTON focus (chips, tabs) is a full pill in the
// accent, and there the ink is the one from ajustes_tinta_foco (tintaBotao).
static int bibTinta(void) { return 255; }
static int bibTinta2(void) { return 205; }
#include "catalogo.h"
#include "dados.h"
#include "perfis.h"
#include "idioma.h"
#include "artehero.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <time.h>

// Focus rows: 0 = modes (or the actions, inside an open list), 1 = selectors,
// 2.. = grid. Inside an open list the grid starts at 1: there are no selectors
// there, the actions take the top band.
#define BIB_FIL_MODO   0
#define BIB_FIL_PICK   1
#define BIB_FIL_GRADE  2
#define BIB_MAX_LINHAS (FOCUS_MAX_FILEIRAS - BIB_FIL_GRADE)
#define BIB_GRADE_BASE (NV_TELA_H - NV_MARGEM_Y)
// How many px a poster disappears over when it scrolls up under the header.
// Scissor clipping would solve it, but gfx_recorte assumes a 1:1 target with
// the screen and the Mac in retina delivers double; the fade does not depend
// on the drawable.
#define BIB_FADE       90.0f
// How far above the grid origin the clip starts: 284 - 28 = 256, 8 px under
// the tab pills (193 + 55 = 248).
#define BIB_CLIP_SOBE  28.0f

// COMPACT SELECTORS (21/09/2026, owner's photo of the Salvos tab in list
// view: "aumentar o tamanho dos cards, diminuir a largura do botao, usar o
// espaco para enriquecer com informacoes").
//
// They were THREE BOXES of 560x110 filling the full width, each with a label on
// top, a value below and "OK: alterar" repeated three times. A selector is a
// one-line button: "Tipo · Todos" in a 56-tall pill whose width COMES FROM THE
// TEXT (plus 2x24 of inset), placed left to right one after the other. The OK
// hint is no longer repeated: it goes ONCE to the summary line, on the right,
// only while the focus is on this band. The band drops from 110 to 56 and the
// grid rises from 354 to BIB_GRADE_Y_TITULOS.
#define BIB_PICK_H      56.0f
#define BIB_PICK_RAIO   28.0f
#define BIB_PICK_PADX   24.0f
#define BIB_PICK_GAP    12.0f
// Explicit gap on both sides of the dot: the font's space alone vanishes at
// three meters, and "Display·Artwork" turns into one stuck word. The dot stays
// the visual separator, not a comma nor a second label.
#define BIB_PICK_SEP_GAP 7.0f
// Onde a grade de titulos/listas comeca: ver BIB_GRADE_Y (o mockup).
#define BIB_GRADE_Y_TITULOS BIB_GRADE_Y

// LIST (the alternative view): one line per title, 2:3 poster on the left,
// title + rich meta in the middle and the RATING COLUMN on the right.
//
// THE HEIGHT WENT FROM 96 TO 168 (owner's photo, 21/09/2026). The 96 line had
// a 60x90 poster that at 3 m is a smudge, and the subtitle only said "Filme"
// for people who came from the watchlist. With 168 there is room for a 96x144
// poster (2:3, still readable as a poster and not as an icon), the title in
// TXT_HEADLINE and a meta line built from everything the CatItem already
// carries, and, only on the focused line, a one-line synopsis. A 12 px gap
// between lines: the lines became surfaces with their own color and need a
// gap so they do not turn into a table.
//
// MEMORY: the poster asks tex_obter_larg with the REAL 96. capDeLargura is
// ceil32(larg * escala * 1.25) with a floor of 128, so 96 (-> 120, floor 128)
// costs the SAME as the 60 of before: MEASURED at 48 KB per art against 363 KB
// for the grid poster. The line grew without costing a single extra byte.
#define BIB_LIN_H       168.0f
#define BIB_LIN_GAP      12.0f
#define BIB_LIN_PASSO   (BIB_LIN_H + BIB_LIN_GAP)
#define BIB_LIN_MINI_W  (96.0f * gfx_poster_k())
#define BIB_LIN_MINI_H  (144.0f * gfx_poster_k())
#define BIB_LIN_PAD      12.0f
#define BIB_LIN_TX_GAP   24.0f    // from poster to text
// A line of a LIST (Listas mode in list view) has no poster and no meta: it
// keeps the 96 from before. Growing it along with the others just for symmetry
// would leave a lone line of text floating in 168 px.
#define BIB_LL_H         96.0f
#define BIB_LL_PASSO    112.0f
// THE RATING COLUMN, anchored on the right of the line. Fixed width: it is what
// makes the eye run down the column of numbers instead of hunting for the rating
// on each line. The group is the same badge as the detail screen (NV_DETW2_IMDB_*),
// reused measure by measure.
#define BIB_COL_DIR      30.0f    // folga entre a coluna e a borda da linha
// THE CHEVRON "›" in the bottom right corner of the FOCUSED line, in place of
// the dash that was on every line without a rating. The dash held the column,
// but the owner read it as "a loss": an absence sign repeated on half the lines
// becomes noise. The column stays aligned because the chevron's space is
// RESERVED on every line; it is drawn only on the focused one, where it answers
// "OK opens". Without a rating the column stays empty: with a 168 px line and
// the meta full, empty there reads as "no rating", no longer as a hole.
#define BIB_CHEV_W       22.0f
// Resume progress bar. It appears ONLY when there is progress: see the note in
// the drawing about why it does not reserve a column and the rating does.
#define BIB_COL_PROG_W  132.0f
#define BIB_COL_PROG_H    8.0f
#define BIB_COL_PROG_GAP 44.0f

// LIST CARD (Listas mode in poster view): FIVE per row.
// (1728 - 4*24)/5 = 326.4, rounded to 326.
//
// THERE WERE FOUR OF 414x200 and the owner asked "podia mostrar mais listas":
// six lists took two thirds of the screen and the bottom third was black. The
// density here was NOT made by shrinking everything 20%: it was deciding what a
// list card needs in order to be CHOSEN at three meters, and letting the count
// follow from that:
//
//   KEPT: the name (in up to TWO lines, because "Harry Potter e o Prisioneiro de
//         Azkaban" cut to "Harry Potter…" distinguishes nothing from a Harry
//         Potter shelf) and the size of the list with the owner.
//   DROPPED: the description. It came cut to two lines ALWAYS ending in ellipsis
//         in the middle of a sentence: a sentence that never ends is decoration,
//         not information, and it cost 60 px of height per card.
//   DROPPED: the Trakt wordmark repeated on EVERY card. When every piece of the
//         grid carries the same brand, the brand stops identifying anything, and
//         the "Fonte" selector just above already says where the grid came from.
//         It comes back ONLY where the grid is MIXED (the Fixadas tab), the only
//         place where it answers a question.
//
// Measured result on the 726 px of usable area: 726/156 = 4.6 rows of 5 = 20
// visible cards, against 726/224 = 3.2 rows of 4 = 12. 67% more.
#define BIB_LC_COLS       5
#define BIB_LC_W        326.0f
#define BIB_LC_H        132.0f
#define BIB_LC_PASSO    350.0f
#define BIB_LC_LINHA    156.0f
// 16 and not 20, and the number came from an ACCOUNT, not from taste: the
// support line is anchored at the BOTTOM of the card to form a column with its
// neighbors, and with pad 20 plus two title lines (2x32 of line height) the
// block above invaded that bottom: the guard pushed the support line 5 px down
// and the capture showed the long-title cards with the support line out of
// line with the rest of the row.
// 16 + 64 + 8 + 25 + 16 = 129 fits the 132 without the guard firing.
#define BIB_LC_PAD       16.0f
#define BIB_LC_ENTRE     32.0f    // line height of the two-line title

// --- THE APPROVED MOCKUP (Glass UI "ilha", screen 9; out/2026) ---------------
//
// Owner, next to the capture: "o mockup ta bem mais polido que a build, nao
// podemos errar" ("the mockup is much more polished than the build, we cannot
// get it wrong"). The page becomes the one from glass-ilha.html, at pixel size
// 1920x1080:
//   - title 56/800 at y 64 and, right below it, the summary ("14 titulos · sua
//     watchlist") in place of a subtitle; the origin badge on the right, on the
//     baseline of the summary;
//   - ONE band at y 193: the segmented selector of the modes WITH THE COUNT of
//     each one, a vertical line, and the three filters as glass chips "gray
//     label + white value";
//   - poster grid of 220x330 with 26 gap in up to SEVEN columns, 36 below the
//     band; the focused poster rises (scale 1.08 from the center) with a long
//     shadow, and its title brightens and opens to up to two lines.
// The bodies are calibrated by the WIDTH measured in the mockup capture (see the
// same note in agendaui.c, escTitulo): the browser's variable Inter is ~9%
// wider below 24 px than the static Inter used here.
#define BIB_TOPO          64.0f
#define BIB_FAIXA_Y      193.0f
#define BIB_SEG_H         55.0f   // .seg: 5 + (23 + 2 x 11) + 5
#define BIB_SEG_PAD        5.0f
#define BIB_SEG_ITEM_PADX 20.0f
#define BIB_SEG_ITEM_GAP   4.0f
#define BIB_CHIP_H        45.0f   // .vid dos filtros: 12 + 21 + 12
#define BIB_CHIP_PADX     20.0f
#define BIB_FAIXA_GAP     16.0f   // entre seletor, fio e chips
#define BIB_GRADE_Y      284.0f   // faixa + 36
#define BIB_COLUNAS_MAX      7
// Posters keep the real size (Text scale does not change them): k compensates
// for the virtual screen of the text layer (gfx_poster_k, 1 at 100%).
#define BIB_CARD_W       (220.0f * gfx_poster_k())
#define BIB_POSTER_H     (330.0f * gfx_poster_k())
#define BIB_CARD_GAP      26.0f
#define BIB_TIT_GAP       10.0f
#define BIB_LINHA_PASSO  (BIB_POSTER_H * (1.0f + BIB_FOCO_ESCALA * 0.5f) + BIB_TIT_GAP + 14.0f + 52.0f + 2.8f)
#define BIB_FOCO_ESCALA    0.08f
// Where the grid starts in each state: the same y, with or without an open list:
// the list's actions take the band of the filters.
#define BIB_GRADE_Y_ABERTA BIB_GRADE_Y

// "Salvos" = WANT TO WATCH, and it has TWO sources that land on the same mark
// (CatItem.naLista): the Trakt watchlist, posted there by discovery, and the
// ACCOUNT library (sync_pull_library), posted there by contalib.c.
// "Coleção" = OWN, and only Trakt has it. "Listas" = sets, not titles.
enum { MODO_SALVOS, MODO_NUVEM, MODO_LISTAS, BIB_N_MODOS };
static const char *ROT_MODO[BIB_N_MODOS] = { "Salvos", "Coleção", "Listas" };

// Seletor "Tipo": os mesmos valores do web.
enum { TIPO_TODOS, TIPO_FILME, TIPO_SERIE, BIB_N_TIPOS };
static const char *ROT_TIPO[BIB_N_TIPOS] = { "Todos", "Filmes", "Séries" };
// Seletor "Ordenar".
enum { ORD_ADICIONADOS, ORD_TITULO, ORD_ANO, ORD_VISTO, ORD_NAO_VISTO, BIB_N_ORD };
static const char *ROT_ORD[BIB_N_ORD] = { "Ordem da lista", "Título: A a Z", "Ano: mais recentes",
                                          "Assistidos primeiro", "Não assistidos primeiro" };
// "Exibição" selector.
enum { VIS_CARTAZ, VIS_LISTA, BIB_N_VIS };
static const char *ROT_VIS[BIB_N_VIS] = { "Cartazes", "Lista" };
// "Fonte" selector, in Listas mode. "Públicas" is the search: it lives in the same
// wheel because it is one more source of lists, not a separate place.
enum { FONTE_TRAKT, FONTE_SIMKL, FONTE_NUVIO, FONTE_FIXADAS, FONTE_PUB, BIB_N_FONTES };
static const char *ROT_FONTE[BIB_N_FONTES] =
  { "Trakt", "Simkl", "Nuvio", "Fixadas", "Públicas" };

// Which grid has the focus. It is not one more mode: it is the same Listas mode
// with an open list on top.
enum { EST_TITULOS, EST_LISTAS, EST_ITENS };

static int modo = MODO_SALVOS;
static int tipo = TIPO_TODOS;
static int ordem = ORD_ADICIONADOS;
static int exibicao = VIS_CARTAZ;
static int fonte = FONTE_TRAKT;
static int fonteSalvos = -1; // Shared snapshot for the grid, badge and membership.
static int pickSel = 0;          // which of the three selectors has the focus

static LstLista aberta;          // lista aberta (EST_ITENS)
static int  temAberta;
static char abertaMidia[8] = "MOVIE";
static int  acaoSel = 0;

static char recado[160];         // answer to an action ("Fixada", the why of the no)
static float recadoAte;

// Visible indices. >= 0 is an index of the CATALOG; < 0 is a title of the LOCAL
// saved list that is not in the catalog right now, encoded as -(index + 1) in
// salvos_item(). See itemFiltro.
static int filtro[CAT_MAX + SALVOS_MAX];
static int nFiltro = 0;
static int totalModo = 0;
// How many titles each title mode has (Salvos, Colecao), for the count of the
// segmented selector. Rebuilt in reconstruir(), never per frame.
static int contaModo[2];
static Foco foco;

void biblioteca_teste_foco(int *fileira, int *coluna, int *acao) {
  *fileira = foco.fileira;
  *coluna = foco.coluna;
  *acao = acaoSel;
}
static float animModo[BIB_N_MODOS];
static float animPick[3];
static float animFoco[BIB_MAX_LINHAS][BIB_COLUNAS_MAX];
// Art arriving, the same as the home (revela.h): one record per cell of the grid.
static RevelaArte revArte[BIB_MAX_LINHAS][BIB_COLUNAS_MAX];
// The WAVE of the grid (revela.h): armed when the grid is rebuilt from scratch
// (remap without preserving: entering, changing mode/filter/order) and fired on
// the first frame with cells. A page that arrives over the network preserves the
// focus and does not restart the wave; scrolling does not either.
static Uint32 ondaEm;
static int ondaArmada;
static float scrollY = 0.0f;
static Uint32 okDesde;
#ifdef NV_TOUCH_UI
static int toqueLivre;
#endif
// Speed of the 2nd-order spring of the scroll (anim_mola2): a soft start and an
// exponential tail, the SAME curve the home measures. The 1st-order one that was
// here started at maximum speed and the first frame already jumped 12%.
static float velY = 0.0f;
static int sair = 0, pedido = -1;
static int nCelulas = 0;         // cells of the grid in the current state
static unsigned buscaAberta;     // 1 while the search keyboard is on the screen

// Account state. The real list is the Trakt one, which marks ci->naLista/naColecao
// ON THE ITEM: there is no longer a table by index here. The catalog is rebuilt
// from the network and a saved index points to another title the next time.
// `comprado` survives because there is no source for it yet.
static char comprado[CAT_MAX];

// ---------------------------------------------------------------- preferencia

// THE DISPLAY CHOICE IS PER PROFILE, like fileirasui-p<N>.txt and agenda-p<N>.txt.
// Whoever switches profile on the "Quem esta assistindo?" screen does not inherit
// the display of the other one, and the file without a suffix keeps serving whoever
// never chose a profile.
static int prefPerfil = -1;
static const char *arquivoPref(void) {
  static char nome[64];
  int p = perfis_ativo();
  if (p <= 0) { snprintf(nome, sizeof nome, "bibliotecaui.txt"); return nome; }
  snprintf(nome, sizeof nome, "bibliotecaui-p%d.txt", p);
  return nome;
}
static void lerPref(void) {
  char *b;
  int p = perfis_ativo();
  if (p == prefPerfil) return;
  prefPerfil = p;
  exibicao = VIS_CARTAZ;
  b = dados_ler(arquivoPref());
  if (!b) return;
  { const char *s = strstr(b, "exibicao\t");
    if (s) exibicao = atoi(s + 9) ? VIS_LISTA : VIS_CARTAZ; }
  free(b);
}
static void gravarPref(void) {
  char txt[160];
  snprintf(txt, sizeof txt,
           "# Exibicao da Biblioteca neste perfil. 0 = cartazes, 1 = lista.\n"
           "exibicao\t%d\n", exibicao);
  dados_gravar(arquivoPref(), txt);
}

// ---------------------------------------------------------------- geometria

// THE CORNER RADIUS IS A FRACTION OF THE HEIGHT, not of the smaller side. CHECKED
// in FS_SDF (src/gfx.c): the fragment normalizes with `p = (uv - 0.5) * vec2(asp, 1.0)`,
// and the VERTICAL half-extent is always 0.5, so `raio * h` is the radius in pixels,
// whatever the width. The comments in this repository that say "menor lado" are
// wrong; novidades11.c already records the same finding.
//
// WHAT THIS COST HERE, and it is not theoretical: the poster asked for `24.0f/268`
// (the WIDTH), which over 402 px of height gave a 36 px corner: half as round again
// as the web sheet calls for. The list thumbnail asked for `8/64` and came out at 12.
// Two different forms for the same intent, on the same screen.
static float raioPx(float px, float w, float h) {
  float r;
  if (h <= 0.0f) return 0.0f;
  r = px / h;
  if (r > 0.5f) r = 0.5f;                     // capsula vertical e o maximo
  if (w > 0.0f && r > 0.5f * w / h) r = 0.5f * w / h;   // not more than half the width
  return r;
}

static int estado(void) {
  if (modo != MODO_LISTAS) return EST_TITULOS;
  return temAberta ? EST_ITENS : EST_LISTAS;
}
// First focus row of the grid. With an open list there are no selectors.
static int gradeIni(void) { return estado() == EST_ITENS ? 1 : BIB_FIL_GRADE; }
// THE USABLE AREA COMES OUT FROM THE RAIL (26/09, owner: "quando a sidebar ta no modo
// pinned ela corta a interface" / "when the sidebar is in pinned mode it cuts off the
// interface"). NV_BIB_X/NV_BIB_W are the web measurement with the bar COLLAPSED: an
// inset of 96, 1728 usable. Pinned, the rail covers the first 144 px and the title,
// the tabs and the first column were born under it. Now everything starts from bibX()
// and the right side stays at NV_BIB_DIR: the screen shrinks from the left, and what
// does not fit is a COLUMN, not a pixel.
static float bibX(void) {
  float x;
  ajustes_area_conteudo(NV_BIB_X, NV_TELA_W - NV_BIB_DIR, &x, NULL);
  return x;
}
// Right edge in text-layer units. NV_TELA_W changes with the active layer (the
// header runs at another scale than the grid), so the edge is derived from the
// text scale alone: the same left/right margins at every scale, and the grid,
// the columns and the header badge all agree on it.
static float bibDireita(void) {
  float txtDx = NV_LAYOUT_REAL_W / gfx_escala_txt() - NV_LAYOUT_REAL_W;
#ifdef NV_TOUCH_UI
  if (NV_LAYOUT_REAL_W < NV_LAYOUT_REAL_H) return NV_LAYOUT_REAL_W / gfx_escala_txt() - NV_BIB_X;
#endif
  return NV_BIB_DIR + txtDx;
}
static float bibW(void) {
  float x;
  ajustes_area_conteudo(NV_BIB_X, 0.0f, &x, NULL);
  return bibDireita() - x;
}
// THE TOP (modes, chips, buttons, title, summary and badge) IS BORN AT 120% AND FOLLOWS
// the Interface size above that (owner, 03/10); the poster GRID stays at its usual
// size. The top is measured and drawn on a virtual screen of 1920/hs x 1080/hs
// (escala.h): hdrX/hdrW are the usable area in virtual units, the same left corner
// and the same real width as bibX/bibW, and the grid starts AFTER the enlarged top
// (gradeYBase). Only biblioteca_desenhar turns the scale on.
#define BIB_TOPO_ESCALA_MIN 1.2f
static int bibRetrato(void) {
#ifdef NV_TOUCH_UI
  return NV_TELA_W < NV_TELA_H;
#else
  return 0;
#endif
}
static float bibHS(void) { return escala_min(BIB_TOPO_ESCALA_MIN); }
// Scale of the top in units of the text layer (grid and top sit side by side).
static float bibRel(void) { return bibHS() / gfx_escala_txt(); }
static float hdrX(void) { return bibX() / bibRel(); }
static float hdrW(void) { return bibW() / bibRel(); }
static float hdrDir(void) { return bibDireita() / bibRel(); }
static float bibControleMax(void) { return (hdrW() - BIB_FAIXA_GAP * 2.0f) / 3.0f; }
static float pickerY(void) {
  return BIB_FAIXA_Y + (BIB_SEG_H - BIB_CHIP_H) * 0.5f
       + (bibRetrato() ? BIB_SEG_H + BIB_FAIXA_GAP : 0.0f);
}
// Posters: the poster stays at the measured 268 and one column goes away (6 -> 5 with
// the rail fixed: 5 x 268 + 4 x 24 = 1436 in the 1584). Shrinking the poster to keep
// six would change the radius, the border and the requested art, and the owner has
// already approved this size.
// List cards: they stay FIVE and get narrower (326 -> 297). The card is two lines of
// text, not art, and the five-density was his request (see BIB_LC_COLS).
// GLASS UI: poster of 220 with 26 gap, up to seven columns. The column is 1fr in the
// mockup (the 220 poster placed against the left of a 224.6 cell), so the step is the
// usable width divided by the columns: 250.6 in the 1728.
static int colunasCartaz(void) {
  int n = (int)((bibW() + BIB_CARD_GAP) / (BIB_CARD_W + BIB_CARD_GAP));
  return n < 1 ? 1 : n > BIB_COLUNAS_MAX ? BIB_COLUNAS_MAX : n;
}
static int colunasLista(void) {
#ifdef NV_TOUCH_UI
  if (NV_TELA_W < NV_TELA_H) {
    int n = (int)((bibW() + BIB_LC_PASSO - BIB_LC_W) / BIB_LC_PASSO);
    return n < 1 ? 1 : n > BIB_LC_COLS ? BIB_LC_COLS : n;
  }
#endif
  return BIB_LC_COLS;
}
static float larguraCartaoLista(void) {
  int n = colunasLista();
  float w = (bibW() - (n - 1) * (BIB_LC_PASSO - BIB_LC_W)) / n;
  return w < BIB_LC_W ? w : BIB_LC_W;
}
static int colunas(void) {
  if (exibicao == VIS_LISTA) return 1;
  return estado() == EST_LISTAS ? colunasLista() : colunasCartaz();
}
static float passoColuna(void) {
  return estado() == EST_LISTAS ? larguraCartaoLista() + (BIB_LC_PASSO - BIB_LC_W)
                                : (bibW() + BIB_CARD_GAP) / (float)colunasCartaz();
}
// THE LINE HEIGHT IS THE SCROLL'S: alturaLinha/passoLinha are the ONLY source for the
// drawing loop and for the scrollY calculation in biblioteca_atualizar. A title line
// (168) and a list line (96) do not have the same height, and that is why the list
// view asks for the state.
static float alturaLinha(void) {
  if (exibicao == VIS_LISTA) return estado() == EST_LISTAS ? BIB_LL_H : BIB_LIN_H;
  if (estado() == EST_LISTAS) return BIB_LC_H;
  // poster + 10 + the title in up to two lines (the focused one opens the second)
  return BIB_POSTER_H + BIB_TIT_GAP + 14.0f + 52.0f;
}
static float passoLinha(void) {
  if (exibicao == VIS_LISTA) return estado() == EST_LISTAS ? BIB_LL_PASSO : BIB_LIN_PASSO;
  if (estado() == EST_LISTAS) return BIB_LC_LINHA;
  return BIB_LINHA_PASSO;
}
static float gradeY(void) {
  float y = estado() == EST_ITENS ? BIB_GRADE_Y_ABERTA : BIB_GRADE_Y_TITULOS;
  if (bibRetrato() && estado() != EST_ITENS) y += BIB_SEG_H + BIB_FAIXA_GAP;
  return y * bibRel();
}
static int nLinhas(void) { return (nCelulas + colunas() - 1) / colunas(); }

#ifdef NV_TOUCH_UI
static float toqueBibliotecaMax(void) {
  int linhas = nLinhas();
  if (estado() != EST_ITENS && linhas > BIB_MAX_LINHAS) linhas = BIB_MAX_LINHAS;
  return linhas > 0 ? fmaxf(0.0f, gradeY() + (linhas - 1) * passoLinha() + alturaLinha() - BIB_GRADE_BASE) : 0.0f;
}
static int toqueBibliotecaRolar(const PonteiroRolagem *e) {
  if (!layout_modo_mobile()) { toqueLivre = 0; return 0; }
  if (e->fase == PONT_ROL_INICIO) {
    if (!e->eixoY || e->x < bibX() || e->x >= bibX() + bibW() || e->y < gradeY() || e->y >= BIB_GRADE_BASE || nCelulas < 1 || teclado_aberto()) return 0;
    toqueLivre = 1; velY = 0.0f; okDesde = 0;
    return 1;
  }
  if (e->fase == PONT_ROL_MOVER || e->fase == PONT_ROL_INERCIA) {
    float antes = scrollY;
    scrollY = anim_clamp(scrollY - e->delta, 0.0f, toqueBibliotecaMax());
    if (estado() == EST_ITENS && scrollY >= toqueBibliotecaMax() - 2.0f * passoLinha()) lst_itens_mais();
    return fabsf(scrollY - antes) > 0.001f;
  }
  return 1;
}
static void toqueBibliotecaRetomarFoco(void) {
  if (layout_modo_mobile() && toqueLivre && nCelulas > 0) {
    int r = (int)((scrollY + (BIB_GRADE_BASE - gradeY()) * 0.35f) / passoLinha());
    int i = r * colunas() + foco.coluna;
    if (i >= nCelulas) i = nCelulas - 1;
    if (i < 0) i = 0;
    foco.fileira = gradeIni() + i / colunas(); foco.coluna = i % colunas();
  }
  toqueLivre = 0;
}
#endif

static int ehSerie(const CatItem *ci) {
  return ci && (!strcmp(ci->tipo, "series") || ci->nTemporadas > 0
                || ci->temporada > 0);
}

// ---------------------------------------------------------------- montagem

// How many cells the grid of the current state has. The three sources are different
// and this is where they meet, so the focus map and the scroll are one thing.
static int contarCelulas(void) {
  int n;
  if (estado() == EST_TITULOS) return nFiltro;
  if (estado() == EST_LISTAS)  return lst_n();
  n = lst_itens_n();
  return n;
}

// Rebuilds the focus map. Called on every change of mode, source, type, order,
// display, and when the network adds items, because the number of columns in the
// last row changes with the filter and a focus pointing to a column that no longer
// exists draws an empty rectangle.
// Columns the focus map was built with. The fixed rail changes colunas() from
// outside this screen (the option is in Ajustes); biblioteca_atualizar compares
// and rebuilds the map, otherwise the grid of 5 would walk with the navigation of 6.
static int ncMapa = 0;
static void remapear(int preservar) {
  int linhas, cols[FOCUS_MAX_FILEIRAS], r, ini = gradeIni(), nc = colunas();
  ncMapa = nc;
  int fAntes = foco.fileira, cAntes = foco.coluna;
  nCelulas = contarCelulas();
  linhas = nLinhas();
  if (linhas > FOCUS_MAX_FILEIRAS - ini) linhas = FOCUS_MAX_FILEIRAS - ini;
  if (estado() == EST_ITENS) cols[0] = 3;          // as tres acoes
  else { cols[BIB_FIL_MODO] = BIB_N_MODOS; cols[BIB_FIL_PICK] = 3; }
  for (r = 0; r < linhas; r++) {
    int resto = nCelulas - r * nc;
    cols[ini + r] = resto > nc ? nc : resto;
  }
  focus_iniciar(&foco, ini + linhas, cols);
  if (preservar && fAntes < ini + linhas) {
    foco.fileira = fAntes;
    foco.coluna = cAntes < foco.nColunas[fAntes] ? cAntes
                                                 : foco.nColunas[fAntes] - 1;
    if (foco.coluna < 0) foco.coluna = 0;
    // DOES NOT RESET THE ANIMATIONS when the focus is preserved. remapear(1) is called
    // on EVERY frame in which the network adds items; resetting there made the spring of
    // the focused poster restart at every page that arrived, and the focus flickered
    // while the list loaded.
    return;
  }
  scrollY = 0.0f; velY = 0.0f;
#ifdef NV_TOUCH_UI
  toqueLivre = 0;
#endif
  memset(animFoco, 0, sizeof animFoco); memset(revArte, 0, sizeof revArte);
  ondaArmada = 1; ondaEm = 0;
}

// The item at a position of `filtro`. A local save outside the catalog becomes a
// CatItem built in `tmp` with what the local list stored (title, poster, meta), the
// same way as the item of an open list (lst_item).
static const CatItem *itemFiltro(int v, CatItem *tmp) {
  const SalvoItem *s;
  if (v >= 0) return cat_item(v);
  s = salvos_item(-v - 1);
  if (!s || !tmp) return NULL;
  memset(tmp, 0, sizeof *tmp);
  snprintf(tmp->imdb, sizeof tmp->imdb, "%s", s->id);
  snprintf(tmp->tipo, sizeof tmp->tipo, "%s", s->tipo);
  snprintf(tmp->titulo, sizeof tmp->titulo, "%s", s->titulo);
  snprintf(tmp->poster, sizeof tmp->poster, "%s", s->poster);
  snprintf(tmp->meta, sizeof tmp->meta, "%s", s->meta);
  tmp->nota = s->nota;
  tmp->naLista = 1;
  arte_metahub_preencher(tmp);
  return tmp;
}
// Only the sort keys, WITHOUT building a CatItem: the sort compares O(n^2) times and
// building 15 KB per comparison would cost gigabytes of memset.
static const char *tituloFiltro(int v) {
  const CatItem *c; const SalvoItem *s;
  if (v >= 0) { c = cat_item(v); return c ? c->titulo : ""; }
  s = salvos_item(-v - 1); return s ? s->titulo : "";
}
static const char *metaFiltro(int v) {
  const CatItem *c; const SalvoItem *s;
  if (v >= 0) { c = cat_item(v); return c ? c->meta : ""; }
  s = salvos_item(-v - 1); return s ? s->meta : "";
}
// 1 when the title of a `filtro` position is listed as seen (cat_visto, the SAME state
// as the badge). A local save outside the catalog: only imdb and type matter for the
// history (#352).
static int vistoFiltro(int v) {
  if (v >= 0) return cat_visto(cat_item(v));
  { const SalvoItem *s = salvos_item(-v - 1);
    CatItem tmp;
    if (!s) return 0;
    memset(&tmp, 0, sizeof tmp);
    snprintf(tmp.imdb, sizeof tmp.imdb, "%s", s->id);
    snprintf(tmp.tipo, sizeof tmp.tipo, "%s", s->tipo);
    return cat_visto(&tmp); }
}
static int ehSerieSalvo(const SalvoItem *s) {
  return s && !strcmp(s->tipo, "series");
}

// 1 when a catalog item already COUNTED is the same title as `id`. It looks at the
// counted ones, not only at those of `filtro`: the type selector hides some, and the
// mode counter also cannot count the same title twice.
static int contados[CAT_MAX];
static int nContados;
static int jaNoFiltro(const char *id) {
  int i;
  if (!id || !id[0]) return 0;
  for (i = 0; i < nContados; i++) {
    const CatItem *c = cat_item(contados[i]);
    if (c && salvos_mesmo_titulo(c->imdb, id)) return 1;
  }
  return 0;
}

// HOW MANY TITLES the mode `m` has, without the type filter: the count of the segmented
// selector ("Salvos 14"). The SAME entry rule and "one poster per title" as reconstruir:
// counting differently from what the grid shows would be the number lying. It uses
// `contados` as a scratch area; reconstruir zeroes it afterwards.
static int salvoNaFonte(const CatItem *ci) {
  // Casa (2026-12-12): the Floppy library is read only, so the "+" writes the local list; both show together.
  unsigned fontes = 1u << fonteSalvos;
  if (fonteSalvos == AJ_SALVOS_FLOPPY) fontes |= 1u << AJ_SALVOS_LOCAL;
  return ci->naLista && (ci->listaFontes & fontes);
}

static int contarModo(int m) {
  int n = cat_n(), total = 0;
  if (n > CAT_MAX) n = CAT_MAX;
  nContados = 0;
  for (int i = 0; i < n; i++) {
    const CatItem *ci = cat_item(i);
    if (!ci) continue;
    if (!(m == MODO_SALVOS ? salvoNaFonte(ci) : (ci->naColecao || comprado[i]))) continue;
    if (jaNoFiltro(ci->imdb)) continue;
    if (nContados < CAT_MAX) contados[nContados++] = i;
    total++;
  }
  if (m == MODO_SALVOS && ajustes_fonte_traz_locais(fonteSalvos))
    for (int k = salvos_n() - 1; k >= 0; k--) {
      const SalvoItem *sv = salvos_item(k);
      if (sv && sv->id[0] && cat_indice_por_imdb(sv->id) < 0) total++;
    }
  return total;
}

// Rebuilds the visible list of TITLES (Salvos and Coleção modes).
static void reconstruirFonte(int novaFonte) {
  fonteSalvos = novaFonte;
  int n = cat_n();
  int exclTipo = 0, exclMeta = 0, locaisFora = 0;
  int anoAtual = 0;
  if (ajustes_ocultar_nao_lancados()) {
    time_t agora = time(NULL);
    struct tm tmv;
    if (gmtime_r(&agora, &tmv)) anoAtual = tmv.tm_year + 1900;
  }
  if (n > CAT_MAX) n = CAT_MAX;
  contaModo[0] = contarModo(MODO_SALVOS);
  contaModo[1] = contarModo(MODO_NUVEM);
  nFiltro = 0;
  totalModo = 0;
  nContados = 0;
  for (int i = 0; i < n; i++) {
    const CatItem *ci = cat_item(i);
    if (!ci) continue;
    // "Salvos" = WANT TO WATCH (Trakt watchlist). "Coleção" = OWN.
    //
    // The two modes showed almost the SAME list: both included ci->naLista, so
    // switching pill changed practically nothing and the two had no reason to exist.
    // The split is now Trakt's own: watchlist (what one intends to watch) and collection
    // (what one owns). They are different questions, and each pill answers one.
    //
    // And it reads from the ITEM, no longer from the naLista[] vector indexed by position.
    // That vector was a known and documented error: the catalog is REBUILT from the network
    // at each discovery, so position 3 today is another title tomorrow, and the "saved" mark
    // migrated on its own to a movie nobody saved.
    int entra = (modo == MODO_SALVOS) ? salvoNaFonte(ci)
                                      : (ci->naColecao || comprado[i]);
    if (!entra) continue;
    // ONE POSTER PER TITLE. The same title lives in several rows, each with its own copy
    // marked, and the series with progress has id "tt123:1:2" next to the "tt123" of the
    // watchlist: the grid showed the title twice. The rule is that of salvos_mesmo_titulo,
    // the same as the Salvos panel.
    if (jaNoFiltro(ci->imdb)) continue;
    if (nContados < CAT_MAX) contados[nContados++] = i;
    totalModo++;
    if (tipo == TIPO_FILME && ehSerie(ci)) { exclTipo++; continue; }
    if (tipo == TIPO_SERIE && !ehSerie(ci)) { exclTipo++; continue; }
    // Same criterion as the Home: only a known future year; without meta it stays.
    if (anoAtual && nlanc_meta_futuro(ci->meta, anoAtual)) { exclMeta++; continue; }
    filtro[nFiltro++] = i;
  }
  // THE LOCAL SAVES THAT THE CATALOG DOES NOT HAVE. salvos_aplicar_catalogo only MARKS
  // those who are in the catalog, on purpose (it does not inflate the catalog with 15 KB
  // per title); but that is why the title saved ON THIS TV disappeared from the Library
  // as soon as the discovery republished the catalog without it: "o que eu adiciono
  // agora nao aparece" (issue from Owlphibia29). The Salvos panel already drew from the
  // local list; now the Library does too. The newest first: the local list is in
  // insertion order, and whoever just saved something looks for what they saved.
  if (modo == MODO_SALVOS && ajustes_fonte_traz_locais(fonteSalvos)) {
    for (int k = salvos_n() - 1; k >= 0 && nFiltro < (int)(sizeof filtro / sizeof filtro[0]); k--) {
      const SalvoItem *s = salvos_item(k);
      if (!s || !s->id[0] || cat_indice_por_imdb(s->id) >= 0) continue;
      totalModo++;
      locaisFora++;
      if (tipo == TIPO_FILME && ehSerieSalvo(s)) { exclTipo++; continue; }
      if (tipo == TIPO_SERIE && !ehSerieSalvo(s)) { exclTipo++; continue; }
      if (anoAtual && nlanc_meta_futuro(s->meta, anoAtual)) { exclMeta++; continue; }
      filtro[nFiltro++] = -k - 1;
    }
  }

  // Sorting by insertion: there are only a few dozen items, once per switch.
  if (ordem == ORD_VISTO || ordem == ORD_NAO_VISTO) {
    // Two bands, STABLE: the order of addition is kept within each one.
    static int tmpF[CAT_MAX + SALVOS_MAX];
    int quer = ordem == ORD_VISTO, k = 0;
    for (int i = 0; i < nFiltro; i++) if (!!vistoFiltro(filtro[i]) == quer) tmpF[k++] = filtro[i];
    for (int i = 0; i < nFiltro; i++) if (!!vistoFiltro(filtro[i]) != quer) tmpF[k++] = filtro[i];
    memcpy(filtro, tmpF, (size_t)nFiltro * sizeof filtro[0]);
  } else if (ordem != ORD_ADICIONADOS) {
    for (int i = 1; i < nFiltro; i++) {
      int v = filtro[i], j = i - 1;
      while (j >= 0) {
        int maior;
        if (ordem == ORD_TITULO)
          maior = strcmp(tituloFiltro(filtro[j]), tituloFiltro(v)) > 0;
        else /* ORD_ANO, decrescente */
          maior = strcmp(metaFiltro(filtro[j]), metaFiltro(v)) < 0;
        if (!maior) break;
        filtro[j + 1] = filtro[j]; j--;
      }
      filtro[j + 1] = v;
    }
  }
  remapear(0);
  // One line per assembly, not per frame: it tells a filter apart from a window/scroll.
  // The remote sources already arrive merged in naLista; do not add their logs up.
  printf("[biblioteca] perfil=%d modo=%d tipo=%d ocultar=%d exibicao=%d "
         "salvos=%d colecao=%d total=%d cat_unicos=%d locais_fora=%d "
         "excl_tipo=%d excl_meta=%d grade=%d colunas=%d linhas=%d teto_linhas=%d\n",
         perfis_ativo(), modo, tipo, ajustes_ocultar_nao_lancados(), exibicao,
         contaModo[0], contaModo[1], totalModo, nContados, locaisFora,
         exclTipo, exclMeta, nCelulas, colunas(), nLinhas(), BIB_MAX_LINHAS);
  fflush(stdout);
}

static void reconstruir(void) {
  reconstruirFonte(ajustes_fonte_biblioteca());
}

static void atualizarFonte(void) {
  int novaFonte = ajustes_fonte_biblioteca();
  if (novaFonte == fonteSalvos) return;
  if (modo != MODO_LISTAS) reconstruirFonte(novaFonte);
  else fonteSalvos = novaFonte;
}

// Asks the chosen source from the lists module. Each one costs at most ONE network
// request (see listas.h).
static void pedirFonte(void) {
  switch (fonte) {
    case FONTE_TRAKT:   lst_pedir(LST_TRAKT); break;
    case FONTE_SIMKL:   lst_pedir(LST_SIMKL); break;
    case FONTE_NUVIO:   lst_pedir(LST_NUVIO); break;
    case FONTE_FIXADAS: lst_pedir_fixadas();  break;
    default:            lst_buscar("");       break;   // tendencias
  }
  remapear(0);
}

static int iniciado;
void biblioteca_abrir_sessao(void) {
  fonte = FONTE_TRAKT;
  pedido = -1; sair = 0; temAberta = 0; buscaAberta = 0;
  okDesde = 0;
  prefPerfil = -1;
}
int biblioteca_iniciar(void) {
  // Zeroed ONCE per process, and not on every entry.
  if (!iniciado) {
    memset(comprado, 0, sizeof comprado);
    iniciado = 1;
  }
  prefPerfil = -1;
  lerPref();
  lst_iniciar();
  modo = MODO_SALVOS; tipo = TIPO_TODOS; ordem = ORD_ADICIONADOS;
  pickSel = 0; temAberta = 0; acaoSel = 0; recado[0] = 0; recadoAte = 0.0f;
  buscaAberta = 0;
  memset(animModo, 0, sizeof animModo);
  memset(animPick, 0, sizeof animPick);
  sair = 0; pedido = -1;
  reconstruir();
  // The focus is born on the mode bar: whoever enters is still choosing the cut.
  foco.fileira = BIB_FIL_MODO;
  foco.coluna = modo;
  return 1;
}

void biblioteca_encerrar(void) {}

int biblioteca_na_lista(int i) {
  // Discovery may mark only one catalog copy; membership belongs to the title.
  atualizarFonte();
  const CatItem *c = cat_item(i);
  return c ? salvoNaFonte(c) || cat_imdb_na_lista_na_fonte(c->imdb, fonteSalvos) : 0;
}
int biblioteca_comprado(int i) { return (i >= 0 && i < CAT_MAX) ? comprado[i] : 0; }
void biblioteca_alternar_lista(int i) {
  // It only reassembles the list. Whoever turns the mark is cat_definir_na_lista, at the
  // same point that talks to Trakt (app.c): having TWO owners of the same state was what
  // made the library disagree with the "+" button of the detail.
  (void)i;
  if (modo != MODO_LISTAS) reconstruir();
}

// Casa (2026-12-15): the request is consumed when read, like explorar/perfil/agenda. Left set, it
// fired again on the next frame after the top bar had opened over the screen, and with the exit key
// already forgotten the app went back to Home: "in Search, Left or Up at the edge goes back".
int biblioteca_quer_sair(void) { int v = sair; sair = 0; return v; }

int biblioteca_pediu_abrir(int *indiceCatalogo) {
  if (pedido < 0) return 0;
  if (indiceCatalogo) *indiceCatalogo = pedido;
  pedido = -1;
  return 1;
}

// ---------------------------------------------------------------- acoes

static void dizer(const char *s) {
  snprintf(recado, sizeof recado, "%s", s ? s : "");
  recadoAte = 4.0f;
}

// OK on an item that comes from a LIST. It is not in the catalog: whoever opens the detail
// needs an index in cat_item(), so either it already exists (same imdb) or it is added at
// the end. It is the same path as the actor filmography and "Mais como este".
static void abrirItemDaLista(int i) {
  CatItem it;
  int idx;
  if (!lst_item(i, &it) || !it.imdb[0]) return;
  idx = cat_indice_por_imdb(it.imdb);
  if (idx < 0) idx = cat_acrescentar(&it);
  if (idx >= 0) pedido = idx;
}

static void alternarExibicao(void) {
  exibicao = (exibicao + 1) % BIB_N_VIS;
  gravarPref();
  remapear(0);
}

static void fecharAberta(void) {
  temAberta = 0;
  // The message was from the action done INSIDE the list ("Adicionada à Home"). Keeping it
  // alive in the list of lists makes it look like a reply to what the person just did; it
  // showed up that way in the capture, over the Simkl tab.
  recado[0] = 0; recadoAte = 0.0f;
  remapear(0);
  foco.fileira = BIB_FIL_GRADE;
  foco.coluna = 0;
}

static void abrirLista(int i) {
  const LstLista *l = lst_lista(i);
  if (!l) return;
  aberta = *l;
  snprintf(abertaMidia, sizeof abertaMidia, "%s",
           l->midia[0] ? l->midia : "MOVIE");
  temAberta = 1;
  acaoSel = 0;
  recado[0] = 0;
  lst_abrir(&aberta, abertaMidia);
  remapear(0);
  foco.fileira = 0;
  foco.coluna = 0;
}

static void executarAcao(int a) {
  const char *porque = "";
  if (!temAberta) return;
  if (a == 0) {
    dizer(lst_alternar_fixada(&aberta) ? "Fixada na Biblioteca"
                                       : "Tirada da Biblioteca");
    return;
  }
  if (a == 1) {
    if (!lst_aceita_home(&aberta, &porque)) { dizer(porque); return; }
    dizer(lst_alternar_home(&aberta) ? "Adicionada à Home"
                                     : "Tirada da Home");
    return;
  }
  // TYPE. /lists/<id>/items asks for ONE type at a time, and that is how descoberta.c
  // builds the URL, and Simkl separates /sync/all-items/movies from /shows in the same way.
  // So the switch is explicit instead of pretending a mixed list.
  snprintf(abertaMidia, sizeof abertaMidia, "%s",
           strcasecmp(abertaMidia, "TV") ? "TV" : "MOVIE");
  lst_abrir(&aberta, abertaMidia);
  remapear(0);
  foco.coluna = acaoSel;
}

// ---------------------------------------------------------------- eventos

// Geometry of the top band, drawn further down in the file.
static float larguraModo(int a);
static float pickerX(int p);
static float pickerLargura(int p);

// WHICH OF THE TWO GROUPS OF THE BAND HAD THE FOCUS last: that is where Up returns to,
// instead of always falling on the same place.
static int faixaNoPicker;
static int ctxListaIdx;   // the list the menu came from; "Abrir" goes back to it

// The grid column that is below the center of the item of the band that has the focus.
// Going down column 0 always made "Ordenar" or "Exibicao" land on the first poster,
// the other side of the screen.
static int colunaSobFaixa(void) {
  float cx, passo = passoColuna();
  if (foco.fileira == BIB_FIL_MODO) {
    float x = hdrX() + BIB_SEG_PAD;
    for (int a = 0; a < foco.coluna && a < BIB_N_MODOS; a++) x += larguraModo(a) + BIB_SEG_ITEM_GAP;
    cx = x + larguraModo(foco.coluna < BIB_N_MODOS ? foco.coluna : 0) * 0.5f;
  } else {
    cx = pickerX(foco.coluna) + pickerLargura(foco.coluna) * 0.5f;
  }
  if (passo < 1.0f) return 0;
  return (int)((cx * bibRel() - bibX()) / passo);  // cx e virtual do topo
}

static void descerDaFaixa(void) {
  int c;
  if (!nCelulas) return;
  faixaNoPicker = foco.fileira == BIB_FIL_PICK;
  c = colunaSobFaixa();
  foco.fileira = BIB_FIL_GRADE;
  if (c >= foco.nColunas[BIB_FIL_GRADE]) c = foco.nColunas[BIB_FIL_GRADE] - 1;
  foco.coluna = c < 0 ? 0 : c;
}

static void subirParaFaixa(void) {
  if (faixaNoPicker) { foco.fileira = BIB_FIL_PICK; foco.coluna = pickSel; }
  else               { foco.fileira = BIB_FIL_MODO; foco.coluna = modo; }
}

// The index in the CATALOG of the title in cell `i` (title grid or items of an open
// list), appending it to the end when it is not there: the detail and the poster menu
// work by index. -1 when there is no title.
static int indiceDaCelula(int i) {
  CatItem it;
  const CatItem *ci;
  int idx;
  if (estado() == EST_LISTAS || i < 0 || i >= nCelulas) return -1;
  if (estado() == EST_ITENS) {
    if (!lst_item(i, &it) || !it.imdb[0]) return -1;
    ci = &it;
  } else {
    if (filtro[i] >= 0) return filtro[i];
    ci = itemFiltro(filtro[i], &it);
    if (!ci || !ci->imdb[0]) return -1;
  }
  idx = cat_indice_por_imdb(ci->imdb);
  if (idx < 0) idx = cat_acrescentar(ci);
  return idx;
}

static int celulaEmFoco(void) {
  int i = (foco.fileira - gradeIni()) * colunas() + foco.coluna;
  return (foco.fileira >= gradeIni() && i >= 0 && i < nCelulas) ? i : -1;
}

// A SHORT OK ON A CELL: opens. It runs on KEYUP (see okDesde): only there is it known
// whether it was a tap or a long press.
static void okNaCelula(int i) {
  if (i < 0 || i >= nCelulas) return;
  if (estado() == EST_ITENS) { abrirItemDaLista(i); return; }
  if (estado() == EST_LISTAS) { abrirLista(i); return; }
  { int idx = indiceDaCelula(i);
    if (idx >= 0) pedido = idx; }
}

// Casa (2026-12-15): a saved title whose source sends a WIDE image (a backdrop, or a Top X picture) showed in the
// portrait card letterboxed between grey bands. Same rule as the home and search posters: a wide image becomes the
// title's real poster (artehero_poster_vertical).
static const char *arteCartao(const CatItem *ci) {
  const char *a = posterprov_card_addon(ci->origem, ci->imdb, ci->tmdb, ci->tipo, ci->poster);
  if (a && a[0]) a = artehero_poster_vertical(ci, a, tex_aspecto(a));
  return a;
}

// HOLDING OK ON A CELL: the context menu. A title/item poster = the SAME menu as the
// home poster (ctxmenu.c); a list card = the list menu, with the summary of what it holds.
static void menuNaCelula(int i) {
  if (i < 0 || i >= nCelulas) return;
  if (estado() == EST_LISTAS) {
    const LstLista *l = lst_lista(i);
    if (l) { ctxListaIdx = i; ctx_abrir_lista(l); }
    return;
  }
  { int idx = indiceDaCelula(i);
    CatItem tmp;
    const CatItem *ci;
    if (idx < 0) return;
    ctx_fileira(NULL, NULL);
    ci = estado() == EST_ITENS ? (lst_item(i, &tmp) ? &tmp : NULL) : itemFiltro(filtro[i], &tmp);
    if (exibicao == VIS_CARTAZ && ci) {
      // The poster comes back over the veil, where it is on the screen now.
      float esc = 1.0f + BIB_FOCO_ESCALA, w = BIB_CARD_W * esc, h = BIB_POSTER_H * esc;
      int nc = colunas(), r = i / nc, c = i % nc;
      float x = bibX() + c * passoColuna() + (BIB_CARD_W - w) * 0.5f;
      float y = gradeY() + r * passoLinha() - scrollY + (BIB_POSTER_H - h) * 0.5f;
      const char *arte = arteCartao(ci);
      ctx_abrir_cartaz(idx, (GfxRect){ x, y, w, h }, arte);
    } else ctx_abrir(idx);
  }
}

// The grid's OK is measured: KEYDOWN arms, KEYUP decides (tap vs long press), and
// biblioteca_atualizar fires the menu at the threshold with the finger still on the
// button: the same mechanics as the home (home.c), with the same NV_HOLD_MS. Arrows cancel.

static void eventoAberta(SDL_Keycode k) {
  if (foco.fileira == 0) {
    if (k == SDLK_UP) { if (ajustes_menu_topo()) sair = 1; return; }
    if (k == SDLK_RIGHT && acaoSel < 2) { acaoSel++; foco.coluna = acaoSel; return; }
    if (k == SDLK_LEFT  && acaoSel > 0) { acaoSel--; foco.coluna = acaoSel; return; }
    if (k == SDLK_LEFT) { sair = 1; return; }   // start of the row: the app opens the bar
    if (k == SDLK_DOWN) { if (nCelulas) { foco.fileira = 1; foco.coluna = 0; } return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) executarAcao(acaoSel);
    return;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) return;  // KEYUP
  // Open lists can exceed the fixed focus map. Navigate their regular grid
  // directly, without allocating another map per title.
  int row = foco.fileira - 1, nc = colunas();
  int cols = nCelulas - row * nc;
  if (cols > nc) cols = nc;
  if (k == SDLK_RIGHT) { if (foco.coluna + 1 < cols) foco.coluna++; }
  else if (k == SDLK_LEFT) { if (foco.coluna > 0) foco.coluna--; else sair = 1; }
  else if (k == SDLK_DOWN) {
    if (row + 1 < nLinhas()) {
      foco.fileira++;
      int rest = nCelulas - (row + 1) * nc;
      if (foco.coluna >= rest) foco.coluna = rest - 1;
    }
    // Reached the end of what was downloaded: asks for the next page. The module refuses
    // on its own when the previous one came back short.
    if (foco.fileira >= foco.nFileiras - 2) lst_itens_mais();
  } else if (k == SDLK_UP) {
    if (foco.fileira == 1) { foco.fileira = 0; foco.coluna = acaoSel; }
    else foco.fileira--;
  }
}

static void biblioteca_evento_(const SDL_Event *e) {
  // THE SEARCH KEYBOARD IS MODAL: while it is on the screen, it takes ALL the keys.
  // Letting the grid respond underneath was the defect that the friend-code search
  // already had.
  if (teclado_aberto()) { teclado_evento(e); return; }
#ifdef NV_TOUCH_UI
  if (e->type == SDL_KEYDOWN) toqueBibliotecaRetomarFoco();
#endif
  { SDL_Keycode kk = e->key.keysym.sym;
    int ehOk = kk == SDLK_RETURN || kk == SDLK_KP_ENTER || kk == SDLK_SPACE;
    // RELEASING OK: if it was armed on a cell and the menu did not open, it was a tap.
    // Without arming (the KEYDOWN was on the band, or before entering this screen) there
    // is no click at all: the same guard as the home.
    if (e->type == SDL_KEYUP && ehOk) {
      Uint32 desde = okDesde;
      okDesde = 0;
      if (desde) {
        if (ponteiro_ok_longo()) menuNaCelula(celulaEmFoco());
        else okNaCelula(celulaEmFoco());
      }
      return;
    }
    if (e->type == SDL_KEYDOWN && ehOk && !e->key.repeat) {
      int dentro = estado() == EST_ITENS ? foco.fileira >= 1 : foco.fileira >= BIB_FIL_GRADE;
      okDesde = dentro && celulaEmFoco() >= 0 ? (SDL_GetTicks() | 1u) : 0;
    } else if (e->type == SDL_KEYDOWN && !ehOk) okDesde = 0;
  }
  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) {
    // Inside a list, Back returns TO THE LIST OF LISTS before closing the screen: the
    // reverse of the move that took us there.
    if (temAberta) fecharAberta(); else sair = 1;
    return;
  }

  if (estado() == EST_ITENS) { eventoAberta(k); return; }

  // THE TOP BAND IS ONE LINE ONLY (modes + selectors, side by side since the Glass UI),
  // so left/right WALKS along it from end to end: from the last mode to the first
  // selector and back. Up/down are what change the line: down goes to the grid, to the
  // column that is below what had the focus. Internally there are still two focus
  // "rows" (MODO and PICK) because each has its own animation vector; the D-pad treats
  // them as one.
  if (foco.fileira == BIB_FIL_MODO) {
    if (k == SDLK_UP) { if (ajustes_menu_topo()) sair = 1; return; }
    if (k == SDLK_LEFT  && foco.coluna > 0) { foco.coluna--; return; }
    if (k == SDLK_LEFT) { sair = 1; return; }   // 1a aba: o app abre a barra
    if (k == SDLK_RIGHT && foco.coluna < BIB_N_MODOS - 1) { foco.coluna++; return; }
    if (k == SDLK_RIGHT) { pickSel = 0; foco.fileira = BIB_FIL_PICK; foco.coluna = 0; return; }
    if (k == SDLK_DOWN) { descerDaFaixa(); return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      int novo = foco.coluna;
      if (novo != modo) {
        modo = novo;
        recado[0] = 0;
        if (modo == MODO_LISTAS) pedirFonte(); else reconstruir();
        foco.fileira = BIB_FIL_MODO; foco.coluna = modo;
      }
    }
    return;
  }

  // Selectors: left/right walks BETWEEN the three and, at the left end, goes back to the
  // mode bar; OK cycles the value of the one that has the focus. The web opens a drop-down
  // menu; on a D-pad, cycling on the selector itself saves the round trip to the list.
  if (foco.fileira == BIB_FIL_PICK) {
    if (k == SDLK_UP) { if (ajustes_menu_topo()) sair = 1; return; }
    if (k == SDLK_RIGHT && pickSel < 2) { pickSel++; foco.coluna = pickSel; return; }
    if (k == SDLK_LEFT  && pickSel > 0) { pickSel--; foco.coluna = pickSel; return; }
    if (k == SDLK_LEFT)  { foco.fileira = BIB_FIL_MODO; foco.coluna = BIB_N_MODOS - 1; return; }
    if (k == SDLK_DOWN) { descerDaFaixa(); return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      if (modo == MODO_LISTAS) {
        if (pickSel == 0) {
          fonte = (fonte + 1) % BIB_N_FONTES;
          pedirFonte();
        } else if (pickSel == 1) alternarExibicao();
        else {
          // The third selector in Listas mode IS the public search. It opens the typing modal the
          // app already has (src/teclado.c) instead of a second grid of letters: see the note at
          // the top of that file.
          fonte = FONTE_PUB;
          buscaAberta = 1;
          teclado_abrir("Procurar listas públicas",
                        "Listas de qualquer pessoa no Trakt", TECLADO_MAX);
        }
      } else {
        if (pickSel == 0)      { tipo = (tipo + 1) % BIB_N_TIPOS;   reconstruir(); }
        else if (pickSel == 1) { ordem = (ordem + 1) % BIB_N_ORD;   reconstruir(); }
        else                     alternarExibicao();
      }
      foco.fileira = BIB_FIL_PICK; foco.coluna = pickSel;
    }
    return;
  }

  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) return;  // KEYUP
  // The library grid is a GRID: keeping the column when going up and down, and not
  // returning to the column where the cursor was last on that row.
  if (k == SDLK_RIGHT)     focus_mover_grade(&foco, 1, 0);
  else if (k == SDLK_LEFT) { if (!focus_mover_grade(&foco, -1, 0)) sair = 1; }
  else if (k == SDLK_DOWN) focus_mover_grade(&foco, 0, 1);
  else if (k == SDLK_UP) {
    if (foco.fileira == BIB_FIL_GRADE) subirParaFaixa();
    else focus_mover_grade(&foco, 0, -1);
  }
}

// ---------------------------------------------------------------- atualizar

static void biblioteca_atualizar_(float dt, Uint32 agora) {
  int linhas, r, c, ini = gradeIni();
#ifdef NV_TOUCH_UI
  if (!layout_modo_mobile()) toqueLivre = 0;
#endif
  (void)agora;
  lerPref();
  atualizarFonte();
  if (teclado_aberto()) teclado_atualizar(dt, agora);
  if (buscaAberta && !teclado_aberto()) {
    // The result is CONSUMED ON READ (contract of teclado.h): asking twice would start two
    // searches for the same OK.
    int r2 = teclado_resultado();
    buscaAberta = 0;
    if (r2 == TECLADO_PRONTO) { lst_buscar(teclado_texto()); remapear(0); }
  }
  if (recadoAte > 0.0f) recadoAte -= dt;
  // HELD OK ON THE CELL UP TO THE THRESHOLD: opens the menu now, with the finger still on
  // the button, and disarms. The next KEYUP is not a tap. The modal ignores the OK that is
  // still pressed down (ctxmenu.c, esperandoSoltura).
  if (!ctx_aberto() && segurar_venceu(SDL_GetTicks(), okDesde, "biblioteca")) {
    int i = celulaEmFoco();
    okDesde = 0;
    menuNaCelula(i);
  }
  // The list was pinned/unpinned from the menu: the Fixadas grid is rebuilt.
  if (ctx_lista_alterou() && modo == MODO_LISTAS && !temAberta && fonte == FONTE_FIXADAS)
    pedirFonte();
  if (ctx_pediu_lista()) abrirLista(ctxListaIdx);

  // THE GRID GROWS BY ITSELF when the network delivers more. Without a remap, the new rows
  // exist in the module and the focus reaches none of them.
  if (contarCelulas() != nCelulas || colunas() != ncMapa) remapear(1);

  for (int a = 0; a < BIB_N_MODOS; a++) {
    float alvo = (estado() != EST_ITENS && foco.fileira == BIB_FIL_MODO
                  && foco.coluna == a) ? 1.0f : 0.0f;
    animModo[a] = anim_mola(animModo[a], alvo, dt,
                            alvo > animModo[a] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
  for (int p = 0; p < 3; p++) {
    float alvo = (foco.fileira == (estado() == EST_ITENS ? 0 : BIB_FIL_PICK)
                  && foco.coluna == p) ? 1.0f : 0.0f;
    animPick[p] = anim_mola(animPick[p], alvo, dt,
                            alvo > animPick[p] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
  linhas = nLinhas();
  if (linhas > BIB_MAX_LINHAS) linhas = BIB_MAX_LINHAS;
  for (r = 0; r < linhas; r++)
    for (c = 0; c < colunas() && c < BIB_COLUNAS_MAX; c++) {
      float alvo = focus_indice(&foco, ini + r, c) ? 1.0f : 0.0f;
      animFoco[r][c] = anim_mola(animFoco[r][c], alvo, dt,
                                 alvo > animFoco[r][c] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
    }

  // Scrolls the MINIMUM for the focused row to fit whole in the usable area. With the focus
  // on the header the target is 0: returning to the top is part of returning to the bar.
  float alvo = scrollY;
  if (foco.fileira >= ini) {
    float topo = gradeY() + (foco.fileira - ini) * passoLinha();
    float base = topo + alturaLinha();
    if (base - alvo > BIB_GRADE_BASE)  alvo = base - BIB_GRADE_BASE;
    if (topo - alvo < gradeY())        alvo = topo - gradeY();
  } else {
    alvo = 0.0f;
  }
  if (alvo < 0.0f) alvo = 0.0f;
#ifdef NV_TOUCH_UI
  if (toqueLivre) scrollY = anim_clamp(scrollY, 0.0f, toqueBibliotecaMax());
  else
#endif
    scrollY = anim_mola2(&velY, scrollY, alvo, dt, NV_MOLA2_SCROLL);
}

// ---------------------------------------------------------------- desenho

// TRANSLATION: THERE IS NO i18n() IN THIS DRAWING BLOCK, and it is not an oversight. Whoever
// translates is text.c: every txt_linha/txt_linha_corta/txt_bloco passes the string through
// i18n before rasterizing (see the note at the top of idioma.h). Calling i18n here would
// translate twice. The ONLY calls to i18n in this file are inside snprintf: an ASSEMBLED
// sentence never matches a key, so there the PARTS have to be translated before being glued.
//
// THE FOCUS SURFACE OF THIS APP, in a single function: a FILLED pill in the highlight color
// with DARK text, no ring. Decision of the owner on 16/09/2026, recorded in menu.c ("os
// botoes quando selecionados ficar brancos com o texto preto ... e pode tirar o contorno",
// "the buttons when selected turn white with black text ... and the outline can go").
// Here it applies to modes, selectors and actions.
//
// Chosen-but-not-focused keeps a #303030 background and a discreet ring: without this third
// state, moving the focus down to the grid erases the indication of which cut is in effect,
// the defect of the season tabs in the detail.
// THE SECONDARY INK on both sides of the surface, from the text scale in DESIGN.md. #9699A2
// (150,153,162) is the contrast FLOOR over the dark background (~5.6:1), and it is the
// spelling the document asks to use in new code: this file had 179,179,179 and 168 pure gray,
// which is drift.
//
// On the HIGHLIGHT surface the secondary ink comes from bibTinta2(): 238 over a colored
// highlight (at 3 m, 225 already read as gray over pink, owner, 21/09) and 60 over a white
// highlight. The primary one is bibTinta(), 255 or 20, and only it arrives here as 255 or 20:
// the resting surfaces write at 235/200, so the value of the primary says on which surface the
// text is.
static void tintaSecundaria(int principal, int *r, int *g, int *b) {
  if (principal == bibTinta()) {
    *r = *g = *b = bibTinta2();
    return;
  }
  *r = 150; *g = 153; *b = 162;
}

// THERE IS NO RING HERE, and that is the correction of 16/09 (second pass). The owner looked at
// the capture and went straight to the point: "o botao selecionado tem ser fill sem contorno"
// ("the selected button has to be filled, without an outline"). The house rule allows no
// exception for "chosen but without focus": that was exactly what this file drew, a #303030
// pill with a light ring around it, and it was the only outline left on a fillable surface.
//
// THE THREE STATES BECOME THREE FILLS of the SAME family, which is what allows removing the
// ring without losing the distinction:
//
//   chosen + focus    -> the highlight color FULL
//   chosen, no focus  -> the same color at 60%, mixed with the page background
//   not chosen        -> #222, as it always was
//
// THE INK OF THE TEXT ON THE HIGHLIGHT IS bibTinta(), and not a local calculation. This file
// had its own luminance with a step at 0.42, which put BLACK text over pink and over yellow;
// the owner's rule (21/09/2026) is one single rule for the whole app: white over any highlight,
// dark only over a white highlight, and it lives in ajustes.c so there are not two versions of it.
//
// Over the 60% highlight (chosen but not focused) the same ink is still right: 60% of a color is
// darker than the color, so white wins the contrast; and 60% of white is gray 153, where the dark
// that ajustes_tinta_foco returns for the white highlight still reads.

// How much of the highlight is left in the state "chosen, but the focus is elsewhere". 0.60 measured
// in the capture: below this it gets too close to the #222 of the unchosen ones at 3 m; above it,
// it stays too close to the focused one.
#define BIB_ESCOLHIDA_DIM 0.60f

// THE GLOW BEHIND THE FOCUS: the diffuse haze in the highlight color that makes the pill "light up"
// instead of only changing color, the same measure as the side menu and the top of the guide (0.9x
// the height of slack per side, 2.8x the height in total, alpha 0.35 x spring). GFX_SOMBRA is a radial
// haze, so on a wide and low pill it comes out stronger at the ends than in the middle, and it is like
// that in the menu too. FILL-RATE: the haze of a 1728x168 line measures ~2030x470, almost half a screen:
// only ONE line has the focus at a time, which fits the rule in gfx.h of at most one extra full screen
// per frame.
//
// `folga` is how far the haze goes beyond the pill, as a fraction of its height: 0.9 for the 56 pills
// (the menu measure) and 0.3 for the 168 lines. With 0.9 the haze of a line climbed 150 px into the
// neighbor above and went down another 150 px into the one below, and both came out with a light band
// across the middle, seen in the capture. 0.3 (50 px) stops above the 12 px gap and the rim.
static void brilhoFoco(GfxRect r, float folga, float f, float a) {
  float ar, ag, ab;
  GfxRect luz;
  if (f <= 0.01f) return;
  if (ajustes_vidro()) return;   // vidro: a pilula cheia sem mancha
  ajustes_acento(&ar, &ag, &ab);
  luz.x = r.x - r.h * folga; luz.y = r.y - r.h * folga;
  luz.w = r.w + r.h * folga * 2.0f; luz.h = r.h * (1.0f + folga * 2.0f);
  gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * f * a);
}

// CHIP (filter, list action): the chipFolha of the Fontes sheet. Resting in white at 8% (glass) or opaque
// gray (solid); `escolhida` (on state: "Fixada", "Na Home") in the accent at 22% with the text in the accent;
// FOCUS = full pill in the accent with the focus ink. Returns the ink of the text.
static int pilula(GfxRect r, float raio, float f, int escolhida) {
  float ar, ag, ab, v = anim_clamp(f, 0.0f, 1.0f);
  ajustes_acento(&ar, &ag, &ab);
  if (escolhida) gfx_cor(r, raio, ar, ag, ab, .22f * (1.0f - v));
  else if (ajustes_vidro()) gfx_vidro_folha(r, raio, 1.0f - v);
  else gfx_cor(r, raio, .082f, .086f, .102f, 1.0f - v);
  if (v > 0.01f) {
    if (ajustes_vidro()) gfx_vidro_pilula_cheia(r, raio, v, 1.0f);
    else { brilhoFoco(r, 0.9f, v, 1.0f); gfx_cor(r, raio, ar, ag, ab, v); }
  }
  if (v > 0.5f) return ajustes_tinta_foco();
  return escolhida ? 250 : 245;
}

// THE SURFACE OF ONE LINE OF THE LIST: at rest one step above the page (white at 5% in glass, 0.10/0.11/0.13
// in solid); on focus the surface one step lighter (white 12% / opaque gray), with no highlight and no glow.
// Returns the primary ink of the text (light in both states).
static int superficieLinha(GfxRect r, float raio, float f, float a) {
  float v = anim_clamp(f, 0.0f, 1.0f);
  if (ajustes_foco_acento()) {
    if (ajustes_vidro()) gfx_cor(r, raio, 1, 1, 1, .05f * a);
    else gfx_cor(r, raio, .10f, .11f, .13f, a);
    gfx_foco_placa(r, raio, v, a);
    return v > .5f ? bibTinta() : 235;
  }
  if (ajustes_vidro()) gfx_cor(r, raio, 1, 1, 1, (.05f + .07f * v) * a);
  else {
    gfx_cor(r, raio, 0.10f, 0.11f, 0.13f, a);
    if (v > 0.01f) gfx_cor(r, raio, .17f, .176f, .204f, v * a);
  }
  return v > 0.5f ? bibTinta() : 235;
}

// THE TRAKT WORDMARK, in place of the word "TRAKT" set with the interface font. Owner's request: "vamos usar
// a logo do trakt a que e escrito trakt" ("let's use the Trakt logo, the one where it is written trakt"). The
// art is already versioned in art/marcas/trakt_wordmark.png.
//
// GFX_MARCA, and not a common image drawing, is justified by the file: MEASURED, it has ONE single opaque color
// (255,255,255) over alpha. It is a monochrome cutout, which is how Trakt distributes the wordmark. In a cutout
// like that, the shape comes from the ALPHA and the color comes from whoever draws it, so it can take the INK OF
// THE SURFACE it sits on. This is not recoloring a brand for whim: without tinting, the white wordmark over the
// light focus pill VANISHES, the same light-on-light this app already hit twice. With the RGB of the file
// (GFX_CARD) it would be worse: card mode ignores the alpha and paints a BOX behind the letters, the defect that
// detail.c already recorded.
//
// THE HEIGHT DECIDES and the width comes from the REAL aspect of the file: nailing both would distort the drawing
// if the art is replaced. It returns the drawn width, or 0 while the texture has not arrived: then whoever calls
// it writes the word, because a badge that blinks while decoding is worse than a text badge.
// Width the wordmark takes at a given height, or 0 while the texture has not arrived. Separate from the drawing
// because the header badge is aligned to the RIGHT: it needs the width before knowing where to start drawing.
static float marcaTraktLargura(float h) {
  const char *cam = extras_caminho_marca_nome("trakt_wordmark");
  float ap;
  if (!cam || !cam[0] || !tex_obter_larg(cam, 220.0f)) return 0.0f;
  ap = tex_aspecto(cam);
  if (ap <= 0.0f) ap = 320.0f / 122.0f;
  return h * ap;
}

static float marcaTrakt(float x, float y, float h, int tinta, float alpha) {
  const char *cam = extras_caminho_marca_nome("trakt_wordmark");
  GLuint t;
  float w, c;
  if (!cam || !cam[0]) return 0.0f;
  t = tex_obter_larg(cam, 220.0f);
  if (!t) return 0.0f;
  w = marcaTraktLargura(h);
  c = (float)tinta / 255.0f;
  gfx_tex_aspect_atual = 0.0f;
  gfx_rect((GfxRect){ x, y, w, h }, t, GFX_MARCA, 0, 0, 0, 0.0f, c, c, c, alpha);
  return w;
}

// REDUCED TEXT: the texture of a style drawn at `esc` of the size. The mockup uses bodies that text.c does not
// have (17, 18, 19.5); a new style there would conflict with whoever edits text.c in parallel, so it is rasterized
// at the nearest style ABOVE and reduced: reducing 5-15% with GL_LINEAR does not blur.
static void txtEsc(TxtLinha l, float x, float y, float esc, float a) {
  GfxRect r;
  if (!l.tex || a <= 0.001f) return;
  r.x = floorf(x + 0.5f); r.y = floorf(y + 0.5f);
  r.w = (float)l.w * esc; r.h = (float)l.h * esc;
  gfx_rect(r, l.tex, GFX_TEXTO, 0, 0, 0, 0.0f, 1, 1, 1, a);
}
// Bodies of the band (measured in the mockup, see BIB_TOPO): label and value of the chips 18.5 (17 in the CSS),
// mode name 20.5 (19), count 17.5 (16), poster title 19.5 (18). The 600s of the CSS (chip value, mode name) come
// out in BOLD, by the text.c rule for 600 over dark: Bold at 18 for the value and the Bold of 33 reduced for the
// mode name. The Medium made the selector look thin next to the mockup.
#define BIB_ESC_ROT  (18.5f / NV_FT_CAPTION2)
#define BIB_ESC_VAL  1.0f   /* TXT_HERO_SEC, 18 bold */
#define BIB_ESC_MODO (20.5f / NV_FT_ROW_TITULO)
#define BIB_ESC_N    (17.5f / NV_FT_CAPTION2)
#define BIB_ESC_TIT  (19.5f / NV_FT_HERO_META)

// THE SEGMENTED SELECTOR OF THE MODES (.seg of the mockup, the same as in Fontes and Social): a pill container
// with 5 inset, each mode with 20 inset and the COUNT in gray beside it ("Salvos 14"), the open mode on a segment
// one step lighter and, with the focus on it, the full pill in the accent. The widths come from the text. The
// count of Listas only appears when the module already has the lists from the source; before that a "0" would
// be a lie.
static void textoModo(int a, char *num, size_t n) {
  int v = a == MODO_LISTAS ? lst_n() : contaModo[a];
  num[0] = 0;
  if (a != MODO_LISTAS || v > 0) snprintf(num, n, "%d", v);
}
static float larguraModo(int a) {
  char num[16];
  float w = (float)txt_linha(TXT_ROW_TITULO, ROT_MODO[a], 140, 140, 140, 255).w * BIB_ESC_MODO;
  textoModo(a, num, sizeof num);
  if (num[0]) w += 9.0f + (float)txt_linha(TXT_CAPTION2, num, 93, 93, 93, 255).w * BIB_ESC_N;
  w += BIB_SEG_ITEM_PADX * 2.0f;
  return bibRetrato() ? fminf(w, (hdrW() - BIB_SEG_PAD * 2.0f - BIB_SEG_ITEM_GAP * (BIB_N_MODOS - 1)) / BIB_N_MODOS) : w;
}
static float larguraSeletor(void) {
  float w = BIB_SEG_PAD * 2.0f + BIB_SEG_ITEM_GAP * (BIB_N_MODOS - 1);
  for (int a = 0; a < BIB_N_MODOS; a++) w += larguraModo(a);
  return w;
}
// POINTER (#99). It sets the focus through the SAME variables that the arrows change in biblioteca_evento; the
// click's OK arrives later, by the usual path (tab chooses, selector cycles, cell opens or, if held, opens the
// poster menu).
static void ponteiroModo(int a, int b) {
#ifdef NV_TOUCH_UI
  toqueLivre = 0;
#endif
  (void)b;
  if (estado() == EST_ITENS || a < 0 || a >= BIB_N_MODOS) return;
  foco.fileira = BIB_FIL_MODO; foco.coluna = a;
}
static void ponteiroPicker(int p, int b) {
#ifdef NV_TOUCH_UI
  toqueLivre = 0;
#endif
  (void)b;
  if (estado() == EST_ITENS || p < 0 || p > 2) return;
  pickSel = p; foco.fileira = BIB_FIL_PICK; foco.coluna = p;
}
static void ponteiroAcao(int a, int b) {
#ifdef NV_TOUCH_UI
  toqueLivre = 0;
#endif
  (void)b;
  if (estado() != EST_ITENS || a < 0 || a > 2) return;
  acaoSel = a; foco.fileira = 0; foco.coluna = a;
}
static void ponteiroCelula(int i, int b) {
  int nc = colunas();
  (void)b;
  if (i < 0 || i >= nCelulas || nc < 1) return;
#ifdef NV_TOUCH_UI
  toqueLivre = 0;
#endif
  foco.fileira = gradeIni() + i / nc; foco.coluna = i % nc;
}

static void desenhaModos(void) {
  GfxRect c = { hdrX(), BIB_FAIXA_Y, larguraSeletor(), BIB_SEG_H };
  float x = c.x + BIB_SEG_PAD, ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  if (ajustes_vidro()) gfx_vidro_folha(c, 0.5f, 1.0f);
  else gfx_cor(c, 0.5f, .113f, .118f, .137f, 1.0f);          // #1d1e23
  for (int a = 0; a < BIB_N_MODOS; a++) {
    float w = larguraModo(a), v = anim_clamp(animModo[a], 0.0f, 1.0f);
    GfxRect r = { x, c.y + BIB_SEG_PAD, w, BIB_SEG_H - BIB_SEG_PAD * 2.0f };
    int sel = a == modo, t, tn;
    char num[16];
    TxtLinha l, ln;
    ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroModo, NULL, a, 0);
    if (sel) {
      if (ajustes_vidro()) gfx_cor(r, 0.5f, 1, 1, 1, .14f * (1.0f - v));
      else gfx_cor(r, 0.5f, .204f, .212f, .243f, 1.0f - v);  // #34363e
    }
    // THE FOCUS IS INDEPENDENT OF THE CHOICE: the tab with the focus lights up even when it is not the chosen
    // one (the arrow only moves the focus; OK chooses).
    if (v > 0.01f) {
      if (ajustes_vidro()) gfx_vidro_pilula_cheia(r, 0.5f, v, 1.0f);
      else { brilhoFoco(r, 0.9f, v, 1.0f); gfx_cor(r, 0.5f, ar, ag, ab, v); }
    }
    t  = v > 0.5f ? ajustes_tinta_foco() : sel ? 255 : 140;
    tn = v > 0.5f ? ajustes_tinta_foco2() : sel ? 118 : 93;
    textoModo(a, num, sizeof num);
    ln = (TxtLinha){0};
    if (bibRetrato()) {
      float util = r.w - BIB_SEG_ITEM_PADX * 2.0f;
      if (num[0]) ln = txt_linha_corta(TXT_CAPTION2, num, tn, tn, tn, 255, util * .4f / BIB_ESC_N);
      l = txt_linha_corta(TXT_ROW_TITULO, ROT_MODO[a], t, t, t, 255,
                          (util - (num[0] ? 9.0f + (float)ln.w * BIB_ESC_N : 0.0f)) / BIB_ESC_MODO);
    } else l = txt_linha(TXT_ROW_TITULO, ROT_MODO[a], t, t, t, 255);
    txtEsc(l, r.x + BIB_SEG_ITEM_PADX, r.y + (r.h - (float)l.h * BIB_ESC_MODO) * 0.5f,
           BIB_ESC_MODO, 1.0f);
    if (num[0]) {
      // On the BASELINE of the name (align-items: baseline), not in the middle of it.
      if (!bibRetrato()) ln = txt_linha(TXT_CAPTION2, num, tn, tn, tn, 255);
      txtEsc(ln, r.x + BIB_SEG_ITEM_PADX + (float)l.w * BIB_ESC_MODO + 9.0f,
             r.y + (r.h + (float)l.h * BIB_ESC_MODO) * 0.5f - (float)ln.h * BIB_ESC_N - 1.0f,
             BIB_ESC_N, 1.0f);
    }
    x += w + BIB_SEG_ITEM_GAP;
  }
  // O fio vertical entre o seletor e os filtros (1 x 34, branco a 12%).
  if (!bibRetrato())
    gfx_cor((GfxRect){ c.x + c.w + BIB_FAIXA_GAP, c.y + (c.h - 34.0f) * 0.5f, 1.0f, 34.0f },
            0.0f, 1, 1, 1, .12f);
}

static void pickerTexto(int p, const char **rot, const char **val) {
  if (modo == MODO_LISTAS) {
    *rot = p == 0 ? "Fonte" : p == 1 ? "Exibição" : "Listas públicas";
    *val = p == 0 ? ROT_FONTE[fonte] : p == 1 ? ROT_VIS[exibicao] : "Procurar";
  } else {
    *rot = p == 0 ? "Tipo" : p == 1 ? "Ordenar" : "Exibição";
    *val = p == 0 ? ROT_TIPO[tipo] : p == 1 ? ROT_ORD[ordem] : ROT_VIS[exibicao];
  }
}

// THE FILTER CHIP (.vid of the mockup, radius 24, 12/20 inset): the label in gray and the value in white 600,
// separated by a space: the "·" that existed here went away with the mockup. The width comes from the text.
static float pickerLargura(int p) {
  const char *rot, *val;
  pickerTexto(p, &rot, &val);
  float w = (float)txt_linha(TXT_CAPTION2, rot, 117, 117, 117, 255).w * BIB_ESC_ROT + 6.0f
       + (float)txt_linha(TXT_HERO_SEC, val, 245, 245, 245, 255).w * BIB_ESC_VAL
       + BIB_CHIP_PADX * 2.0f;
  return bibRetrato() ? fminf(w, bibControleMax()) : w;
}

static float pickerX(int p) {
  float x = hdrX() + (bibRetrato() ? 0.0f : larguraSeletor() + BIB_FAIXA_GAP * 2.0f + 1.0f);
  int i;
  for (i = 0; i < p; i++) x += pickerLargura(i) + BIB_FAIXA_GAP;
  return x;
}

static void desenhaPicker(int p, float f) {
  const char *rot, *val;
  float w = pickerLargura(p);
  GfxRect r = { pickerX(p), pickerY(), w, BIB_CHIP_H };
  float v = anim_clamp(f, 0.0f, 1.0f);
  ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroPicker, NULL, p, 0);
  // Rest uses the shared frosted sheet; solid mode keeps #15161a.
  // Focus keeps the full accent fill, like every app button.
  if (ajustes_vidro()) gfx_vidro_folha(r, 0.5f, 1.0f - v);
  else gfx_cor(r, 0.5f, .082f, .086f, .102f, 1.0f - v);
  if (v > 0.01f) {
    float ar, ag, ab;
    ajustes_acento(&ar, &ag, &ab);
    if (ajustes_vidro()) gfx_vidro_pilula_cheia(r, 0.5f, v, 1.0f);
    else { brilhoFoco(r, 0.9f, v, 1.0f); gfx_cor(r, 0.5f, ar, ag, ab, v); }
  }
  { int valor = v > 0.5f ? ajustes_tinta_foco() : 245;
    int rotulo = v > 0.5f ? ajustes_tinta_foco2() : 117;
    TxtLinha tr, tv;
    float x = r.x + BIB_CHIP_PADX;
    pickerTexto(p, &rot, &val);
    if (bibRetrato()) {
      float util = r.w - BIB_CHIP_PADX * 2.0f;
      tr = txt_linha_corta(TXT_CAPTION2, rot, rotulo, rotulo, rotulo, 255, util * .45f / BIB_ESC_ROT);
      tv = txt_linha_corta(TXT_HERO_SEC, val, valor, valor, valor, 255,
                           (util - (float)tr.w * BIB_ESC_ROT - 6.0f) / BIB_ESC_VAL);
    } else {
      tr = txt_linha(TXT_CAPTION2, rot, rotulo, rotulo, rotulo, 255);
      tv = txt_linha(TXT_HERO_SEC, val, valor, valor, valor, 255);
    }
    txtEsc(tr, x, r.y + (r.h - (float)tr.h * BIB_ESC_ROT) * 0.5f, BIB_ESC_ROT, 1.0f);
    x += (float)tr.w * BIB_ESC_ROT + 6.0f;
    txtEsc(tv, x, r.y + (r.h - (float)tv.h * BIB_ESC_VAL) * 0.5f, BIB_ESC_VAL, 1.0f); }
}

// Action bar of an open list: pin, send to the Home and change the media type. On the band of the filters, as
// CHIPS of the same body as those (the width comes from the text). They were three pills of 520/520/300 x 72,
// twice the size of any button in the mockup.
static float larguraAcao(const char *rot) {
  float w = (float)txt_linha(TXT_HERO_SEC, rot, 245, 245, 245, 255).w * BIB_ESC_VAL
          + BIB_CHIP_PADX * 2.0f + 8.0f;
  return bibRetrato() ? fminf(w, bibControleMax()) : w;
}
static void desenhaAcoes(void) {
  float x = hdrX();
  int a;
  for (a = 0; a < 3; a++) {
    GfxRect r = { x, BIB_FAIXA_Y + (BIB_SEG_H - BIB_CHIP_H) * 0.5f, 0.0f, BIB_CHIP_H };
    const char *rot;
    int ligada;
    int cor;
    if (a == 0)      { ligada = lst_fixada(&aberta);
                       rot = ligada ? "Fixada na Biblioteca" : "Fixar na Biblioteca"; }
    else if (a == 1) { const char *porque;
                       ligada = lst_na_home(&aberta);
                       rot = !lst_aceita_home(&aberta, &porque) ? "Adicionar à Home"
                           : ligada ? "Na Home" : "Adicionar à Home"; }
    else             { ligada = 0;
                       rot = strcasecmp(abertaMidia, "TV") ? "Filmes" : "Séries"; }
    r.w = larguraAcao(rot);
    ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroAcao, NULL, a, 0);
    cor = pilula(r, 0.5f, animPick[a], ligada);
    { TxtLinha l = bibRetrato()
        ? txt_linha_corta(TXT_HERO_SEC, rot, cor, cor, cor, 255, (r.w - BIB_CHIP_PADX * 2.0f) / BIB_ESC_VAL)
        : txt_linha(TXT_HERO_SEC, rot, cor, cor, cor, 255);
      txtEsc(l, r.x + (r.w - (float)l.w * BIB_ESC_VAL) * 0.5f,
             r.y + (r.h - (float)l.h * BIB_ESC_VAL) * 0.5f, BIB_ESC_VAL, 1.0f); }
    x += r.w + BIB_FAIXA_GAP;
  }
}

// The origin badge is drawn in UPPERCASE (letter-spacing 4, as on the web). "TRAKT" and "LOCAL" are already
// uppercase in any language; "Conta" is not.
//
// WHY NOT WRITE "CONTA" DIRECTLY. The key of the translation table is the Portuguese as it is written, and
// "Conta" is already there (idioma_tab.h -> "Account"). A literal "CONTA" would be a SECOND key for the same
// word, which someone would have to remember to translate again, and tools/varredura-i18n.py flags exactly that.
// Translate first, raise the case afterwards.
//
// The raising is only a..z: the two translations of today are ASCII, and an accented letter that is not raised
// stays lowercase instead of turning into another letter, which is what would happen by changing UTF-8 bytes one by one.
static const char *seloCaixaAlta(const char *chave) {
  static char buf[32];
  const char *s = i18n(chave);
  size_t k = 0;
  for (; s[k] && k + 1 < sizeof buf; k++)
    buf[k] = (s[k] >= 'a' && s[k] <= 'z') ? (char)(s[k] - 'a' + 'A') : s[k];
  buf[k] = 0;
  return buf;
}

// Empty state: 46/500 white and 28/400 rgb(179,179,179), centered on the usable width. A blank grid looks like a
// broken screen.
static void desenhaVazio(void) {
  const char *l1, *l2, *dica = "↑ Voltar aos filtros   ·   Voltar: menu";
  if (estado() == EST_ITENS) {
    // INSIDE A LIST the SOURCE warning does not apply: it talks about the request that brings the lists, not about the
    // items of this one. Reusing it here said "conecte sua conta do Trakt" ("connect your Trakt account") inside a public
    // list that needs no account at all: seen in the capture, not deduced.
    dica = "↑ Voltar às ações   ·   Voltar: lista de listas";
    if (lst_itens_carregando()) { l1 = "Carregando os títulos"; l2 = "Um instante."; }
    else { l1 = "Nada nesta lista";
           l2 = "Uma lista do Trakt vem por tipo: experimente trocar entre Filmes e Séries."; }
  } else if (estado() == EST_LISTAS) {
    // THE SOURCE WARNING COMES FROM THE MODULE and says what is missing (no Trakt account, no Simkl link, nothing
    // pinned). A generic sentence here would hide exactly the information that solves it.
    const char *av = lst_aviso();
    if (lst_carregando()) { l1 = "Carregando listas"; l2 = "Um instante."; }
    else if (av[0])       { l1 = "Nada para mostrar aqui"; l2 = av; }
    else                  { l1 = "Nada para mostrar aqui";
                            l2 = "Escolha outra fonte no seletor acima."; }
  } else {
    // "Salvos" with the "+" pointed at Simkl and no link (issue #110): the empty tab says what is missing, and not
    // "sua proxima sessao comeca aqui" ("your next session starts here").
    const char *semSimkl = modo == MODO_SALVOS && !totalModo
        ? simkl_aviso_sem_vinculo(ajustes_salvos_no_simkl()) : NULL;
    l1 = semSimkl ? semSimkl
        : totalModo ? "Nenhum título neste filtro"
        : modo == MODO_NUVEM ? "Sua coleção aparece aqui" : "Sua próxima sessão começa aqui";
    l2 = semSimkl
        ? "O + salva no Plan to Watch do Simkl, e ele ainda não está vinculado nesta TV."
        : totalModo
        ? "Em Tipo, escolha Todos. Confira também os filtros em Ajustes."
        : modo == MODO_NUVEM
          // Casa (2026-12-12): without a linked Trakt, say where to link it instead of a dead end.
          ? (trakt_ativo() ? "Os filmes e séries da sua coleção no Trakt ficam reunidos nesta aba."
                           : "É a coleção da sua conta Trakt: vincule o Trakt em Ajustes, na seção Você.")
          : "Abra um filme ou série e escolha Adicionar à lista para guardar.";
  }
  { TxtLinha t1 = txt_linha(TXT_TITULO2, l1, 255, 255, 255, 255);
    TxtLinha t2 = txt_linha_corta(TXT_CALLOUT, l2, 150, 153, 162, 255, bibW());
    float cx = bibX() + bibW() * 0.5f;
    float y = gradeY() + 190.0f;
    gfx_icone((GfxRect){cx - 32.0f, y - 100.0f, 64.0f, 64.0f},
               "menu_library", 0.70f, 0.70f, 0.72f, 1.0f);
    txt_desenhar_alpha(t1, cx - t1.w * 0.5f, y, 0.96f);
    txt_desenhar_alpha(t2, cx - t2.w * 0.5f, y + t1.h + 18.0f, 0.85f);
    { TxtLinha d = txt_linha(TXT_CAPTION2, dica, 150, 153, 162, 255);
      txt_desenhar(d, cx - d.w * 0.5f, y + t1.h + t2.h + 58.0f); } }
}

// A TITLE, in poster view (mockup: 220x330, corner 14, title 18/500 at 62% at 10 from the poster). THE FOCUS
// LIFTS THE POSTER: scale 1.08 from the CENTER (CSS transform: scale) with the long shadow underneath (0 22 50 at
// 55%), and the title brightens, gains weight and opens to up to two lines, pushing down the 14 that the poster grew.
//
// THE OUTLINE: the mockup does not have one. It only appears if Ajustes > Foco no cartaz ("Borda no cartaz em foco",
// outline on the poster in focus) is on, and that setting belongs to the person and is respected here as on the Home.
// Its factory default is ON (ajustes.c, valor[]), so whoever wants the mockup's Glass UI turns it off there.
static void desenhaCartaz(const CatItem *ci, GfxRect base, float f, float a,
                          RevelaArte *rv, Uint32 agora) {
  float esc = 1.0f + BIB_FOCO_ESCALA * f;
  float bw = base.w * esc, bh = base.h * esc;
  GfxRect card = { base.x - (bw - base.w) * 0.5f, base.y - (bh - base.h) * 0.5f, bw, bh };
  float raio = raioPx(14.0f * esc, card.w, card.h);
  const char *arte = ci ? arteCartao(ci) : NULL;
  if (arte && !arte[0]) arte = NULL;
  // The decoding ceiling comes from the requested width: the one of the poster IN FOCUS (238), so the art does not
  // go soft when it rises.
  GLuint tex = arte ? tex_obter_larg(arte, BIB_CARD_W * (1.0f + BIB_FOCO_ESCALA)) : 0;
  // Arriving art fades in over the skeleton (revela.h), as on the home.
  float aArte = rv ? revela_arte(rv, tex != 0, agora) : 1.0f;
  if (f > 0.01f)
    gfx_rect((GfxRect){ card.x - 50.0f, card.y + 22.0f - 50.0f, card.w + 100.0f, card.h + 100.0f }, 0,
             GFX_SOMBRA, 1.0f, 0, 0, 0.5f, 0, 0, 0, .55f * f * a);
  if (tex) {
    if (aArte < 0.999f)
      gfx_cor(card, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
              NV_COR_ESQUELETO_B, a);
    gfx_tex_aspect_atual = tex_aspecto(arte);
    gfx_rect(card, tex, GFX_CARD, f, 0.0f, 0.0f, raio, 0, 0, 0, a * aArte);
    gfx_tex_aspect_atual = 0.0f;
  } else {
    // Skeleton VISIBLE, the same as the home: #2C2C2C. A placeholder in the tone of the background reads as a broken
    // card, not as loading. With the light passing while the art may still arrive.
    if (arte && !tex_falhou(arte))
      gfx_esqueleto(card, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                    NV_COR_ESQUELETO_B, a);
    else
      gfx_cor(card, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
              NV_COR_ESQUELETO_B, a);
  }
  if (f > 0.01f && ajustes_borda_foco()) {
    float ar, ag, ab;
    ajustes_acento(&ar, &ag, &ab);
    if (ajustes_vidro()) gfx_vidro_cartao(card, raio, f, a);
    else gfx_anel(card, raio, NV_BIB_POSTER_BORDA, ar, ag, ab, f * a);
  }
  // Watched badge: the one from the Home (badges_selo_visto), on the poster ALREADY SCALED, so it follows the focus of
  // 1.08. A local save outside the catalog arrives as a temporary CatItem with imdb/type: the history answers the same.
  if (ci && ajustes_selo_visto() && cat_visto(ci))
    badges_selo_visto(card.x, card.y, card.w, a * aArte);
  if (ci) {
    float ty = base.y + base.h + BIB_TIT_GAP + 14.0f * f;
    if (f > 0.5f) {
      // In focus: 18/600 white (the Bold of 18, without reduction), in up to two lines: "Killers of the Flower Moon" whole,
      // as in the mockup.
      txt_bloco_corta(TXT_HERO_SEC, ci->titulo, 255, 255, 255, base.x, ty, base.w,
                      22.0f, a, 2);
    } else {
      TxtLinha tl = txt_linha_corta(TXT_HERO_META, ci->titulo, 156, 156, 156, 255,
                                    base.w / BIB_ESC_TIT);
      txtEsc(tl, base.x, ty, BIB_ESC_TIT, a);
    }
  }
}

// THE META LINE, built from FIELDS and not by gluing `meta` with `genero`.
//
// THE DEFECT, seen in the owner's capture: two lines said "2025 · Movie · Action · Crime · Thriller · Drama" and the
// next three said only "Movie". It is not a reading bug: it is ABSENCE of data, and the cause is in trakt.c: an item
// that arrives through the watchlist receives `genero` = "Filme"/"Programa de TV" and NO `meta`, because trakt_lista
// does not query Cinemeta item by item (a decision documented there: one query per item cost ~0.3 s and limited the
// list to ten). Whoever was enriched by discovery has the six fields; whoever was not has one.
//
// Gluing the two strings propagated that whole difference onto the screen. Building from fields, the line has a
// STABLE SHAPE:
//   - the TYPE is derived (ehSerie), so it ALWAYS exists: the minimum is "Filme";
//   - the year comes from `meta` when there is one;
//   - the genres enter AT MOST TWO, and the segment that only repeats the type ("Movie", "Programa de TV") is dropped.
// The maximum becomes "2025 · Filme · Ação · Crime" and the minimum "Filme": the line varies in length, not in nature,
// and none of them looks broken.
static int ehPalavraDeTipo(const char *seg) {
  static const char *T[] = { "Filme", "Movie", "Série", "Serie", "Series",
                             "Programa de TV", "TV Show", "Show" };
  size_t i;
  for (i = 0; i < sizeof T / sizeof T[0]; i++)
    if (!strcasecmp(seg, T[i])) return 1;
  return 0;
}

// The metadata separators are the UTF-8 middle dot. Do not use strtok: it treats the two bytes of "·" as separate
// delimiters and can cut an accented character in half.
static int proximoMeta(const char **cursor, char *dst, size_t n) {
  const char *p = *cursor, *sep, *fim;
  size_t m = 0;
  if (!p || !*p || !n) return 0;
  sep = p;
  while (*sep && !((unsigned char)sep[0] == 0xC2 &&
                   (unsigned char)sep[1] == 0xB7)) sep++;
  // The cursor advances from the SEPARATOR, not from the trimmed end: trimming the space before the "·" moved `fim` back
  // one byte, and `fim + 2` fell on the B7: every segment after the first came out with a stray continuation byte in front,
  // which the font draws as tofu. Seen in the capture ("▯ Drama").
  fim = sep;
  while (p < fim && *p == ' ') p++;
  while (fim > p && fim[-1] == ' ') fim--;
  while (p < fim && m + 1 < n) dst[m++] = *p++;
  dst[m] = 0;
  *cursor = *sep ? sep + 2 : sep;
  return dst[0] != 0;
}

static int ehAnoMeta(const char *s) {
  int i;
  if (!s || strlen(s) != 4) return 0;
  for (i = 0; i < 4; i++) if (s[i] < '0' || s[i] > '9') return 0;
  return s[0] == '1' || s[0] == '2';
}

static int ehTemporadasMeta(const char *s) {
  return s && (strstr(s, "season") || strstr(s, "temporada"));
}

static int numeroMeta(const char *s) {
  const char *p;
  if (!s) return 0;
  for (p = s; *p; p++)
    if (*p >= '0' && *p <= '9') return atoi(p);
  return 0;
}

static void acrescentarMeta(char *dst, size_t n, size_t *k, const char *s) {
  int escreveu;
  if (!s || !s[0] || !n || *k >= n - 1) return;
  if (*k) {
    escreveu = snprintf(dst + *k, n - *k, "   ·   ");
    *k += (size_t)(escreveu > 0 ? escreveu : 0);
    if (*k >= n - 1) { *k = n - 1; dst[*k] = 0; return; }
  }
  escreveu = snprintf(dst + *k, n - *k, "%s", s);
  *k += (size_t)(escreveu > 0 ? escreveu : 0);
  if (*k >= n) *k = n - 1;
  dst[*k] = 0;
}

static void linhaMeta(const CatItem *ci, char *dst, size_t n) {
  char ano[8] = "", complemento[96] = "", item[96], temporadas[64];
  int nGen = 0, nTemporadas = 0;
  size_t k = 0;
  const char *p, *g;
  if (!n) return;
  dst[0] = 0;
  if (!ci) return;
  // First it reads what the catalog already brought: year, seasons and a real duration when there is one. The field is
  // optional; do not invent "1 h" when we only have progress or restanteMin.
  for (p = ci->meta; proximoMeta(&p, item, sizeof item); ) {
    if (ehAnoMeta(item)) snprintf(ano, sizeof ano, "%s", item);
    else if (ehTemporadasMeta(item) && !nTemporadas) nTemporadas = numeroMeta(item);
    else if (!ehPalavraDeTipo(item) && !complemento[0])
      snprintf(complemento, sizeof complemento, "%s", item);
  }
  if (!nTemporadas && ci->nTemporadas > 0) nTemporadas = ci->nTemporadas;

  acrescentarMeta(dst, n, &k, i18n(ehSerie(ci) ? "Série" : "Filme"));
  if (ano[0]) acrescentarMeta(dst, n, &k, ano);
  if (nTemporadas > 0) {
    snprintf(temporadas, sizeof temporadas, i18n(nTemporadas == 1
                                                  ? "%d temporada"
                                                  : "%d temporadas"),
             nTemporadas);
    acrescentarMeta(dst, n, &k, temporadas);
  } else if (complemento[0]) acrescentarMeta(dst, n, &k, complemento);

  // Genres come after the technical part, at most two so the line stays scannable. The first segment from Trakt usually
  // repeats the type.
  g = ci->genero;
  while (proximoMeta(&g, item, sizeof item) && nGen < 2) {
    if (!ehPalavraDeTipo(item)) {
      acrescentarMeta(dst, n, &k, i18n(item));
      nGen++;
    }
  }
  // RestanteMin only enters with the right label. Progress without remaining time becomes a percentage, never an
  // invented duration.
  if (ci->restanteMin > 0 && ci->progresso > 0 && ci->progresso < 100) {
    snprintf(item, sizeof item, i18n("%d min restantes"), ci->restanteMin);
    acrescentarMeta(dst, n, &k, item);
  } else if (ci->progresso > 0 && ci->progresso < 100) {
    snprintf(item, sizeof item, i18n("%d%% assistido"), ci->progresso);
    acrescentarMeta(dst, n, &k, item);
  }
}

// The IMDb badge is the same helper used on the other screens. Without a rating, the column does not get a decorative
// dash: the focused line only gets a chevron, which visually answers the OK that opens; at rest the space stays clean.
static float larguraNota(const CatItem *ci) {
  return ci && ci->nota > 0 ? badge_imdb_largura(ci->nota) : BIB_CHEV_W;
}

static void desenhaNota(const CatItem *ci, float xDir, float yCentro,
                        int tinta, float f, float a) {
  if (ci && ci->nota > 0) {
    float w = badge_imdb_largura(ci->nota);
    badge_imdb(xDir - w, yCentro - BADGE_H * 0.5f, ci->nota,
               0, a);
    return;
  }
  if (f > 0.5f) {
    int c = bibTinta2();
    TxtLinha t = txt_linha(TXT_HEADLINE, "›", c, c, c, 255);
    txt_desenhar_alpha(t, xDir - t.w, yCentro - t.h * 0.5f, a);
  } else {
    (void)tinta;
  }
}

// A TITLE, in list view. The whole line filled, thumbnail on the left, text in the middle and the RATING COLUMN anchored
// on the right.
//
// WHAT CAME IN ON THE RIGHT, and what was refused. The owner asked for "mais informacoes no canto direito, falta as
// notas" ("more information in the right corner, the ratings are missing"). Everything that came in was already at hand,
// at ZERO network cost: no new field, no query:
//
//   RATING (ci->nota)      came in. It is the explicit request and the only number that answers "is it worth it?"
//                          without opening the title.
//   PROGRESS               came in, as a bar, and ONLY when there is progress. In a library the second question is
//   (ci->progresso)        "where did I stop?".
//
//   DURATION               refused: CatItem has no total duration, only `restanteMin`, which is "how much is left" and
//                          only exists for whoever is in progress. Showing "restante" as if it were duration would be
//                          data with the label swapped.
//   WATCHED (check)        refused: there is no per-item "watched" mark in CatItem, only progress. A check derived from
//                          progress >= 100 is inference, not data.
//   SEASONS                refused: it already lives in `meta`, and enters the meta line when the field exists. The same
//                          thing twice.
//   AGE RATING             REFUSED AND IT IS THE MOST IMPORTANT CASE: trakt.c writes `classificacao = "14"` FIXED on every
//                          list item. It is a constant disguised as data, the defect that PRODUCT.md forbids and that
//                          descoberta.c already fixed on its side. It does not go on the screen.
//   ORIGIN ADDON           refused: it does not follow the item, and it is the provenance of the CATALOG, not of the title.
//                          Repeated on every line it becomes noise, for the same reason that removed the wordmark from the cards.
//
// WHY THE RATING RESERVES A COLUMN AND THE PROGRESS DOES NOT: the rating is meant to be READ IN A COLUMN, going down the list;
// it has a fixed position and a dash where it is missing. Progress is a state of a few items; reserving 132 px on every line
// to show nothing on most of them would be the emptiness this correction came to remove.
//
// MEMORY: the thumbnail asks tex_obter_larg(96), not tex_obter: the decoding ceiling comes from the drawn width, and only the
// VISIBLE line gets here.
static void desenhaLinhaTitulo(const CatItem *ci, float y, float f, float a) {
  GfxRect r = { bibX(), y, bibW(), BIB_LIN_H };
  int cor = superficieLinha(r, raioPx(18.0f, r.w, r.h), f, a);
  int sr, sg, sb;
  float yc = y + BIB_LIN_H * 0.5f;
  float xNotaDir = r.x + bibW() - BIB_COL_DIR;
  float xNotaIni = xNotaDir - larguraNota(ci);
  float xProgDir = xNotaIni - BIB_COL_PROG_GAP;
  GfxRect mini = { r.x + BIB_LIN_PAD, y + (BIB_LIN_H - BIB_LIN_MINI_H) * 0.5f,
                   BIB_LIN_MINI_W, BIB_LIN_MINI_H };
  const char *arte = ci ? arteCartao(ci) : NULL;
  if (arte && !arte[0]) arte = NULL;
  GLuint tex = arte ? tex_obter_larg(arte, BIB_LIN_MINI_W) : 0;
  float raioMini = raioPx(8.0f, mini.w, mini.h);
  tintaSecundaria(cor, &sr, &sg, &sb);
  if (tex) {
    gfx_tex_aspect_atual = tex_aspecto(arte);
    gfx_rect(mini, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, raioMini, 0, 0, 0, a);
    gfx_tex_aspect_atual = 0.0f;
  } else gfx_cor(mini, raioMini, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                 NV_COR_ESQUELETO_B, a);
  if (!ci) return;
  if (ajustes_selo_visto() && cat_visto(ci))
    badges_selo_visto(mini.x, mini.y, mini.w, a);

  // RESUME BAR.
  //
  // THE TRACK CONTRASTS WITH THE LINE, NOT WITH THE PAGE: this is the correction the capture forced. I had put the #202124 that
  // DESIGN.md calls "calha" (gutter), but that value was measured against the PAGE background (#0D0D0D); over the resting line
  // (#222) it is DARKER than the surface, it disappears, and the bar becomes a white stub floating in the air. The document states
  // the right rule ("o leito tem de ser visivelmente mais claro que o painel", "the bed has to be visibly lighter than the panel"),
  // and the rule is only met by deriving the track from the surface it sits on.
  //
  // 100% DRAWS NOTHING: a finished title is not "in progress", and a full bar would be read as stalled progress at the end.
  if (ci->progresso > 0 && ci->progresso < 100) {
    GfxRect calha = { xProgDir - BIB_COL_PROG_W, yc - BIB_COL_PROG_H * 0.5f,
                      BIB_COL_PROG_W, BIB_COL_PROG_H };
    GfxRect ativo = calha;
    float raioB = raioPx(BIB_COL_PROG_H * 0.5f, calha.w, calha.h);
    float c = (float)cor / 255.0f;
    float t = (cor > 128) ? 0.26f : 0.62f;   // linha escura: trilho mais claro
    ativo.w = calha.w * (float)ci->progresso / 100.0f;
    if (ativo.w < BIB_COL_PROG_H) ativo.w = BIB_COL_PROG_H;
    gfx_cor(calha, raioB, t, t, t * 1.04f, a * 0.9f);
    gfx_cor(ativo, raioPx(BIB_COL_PROG_H * 0.5f, ativo.w, ativo.h), c, c, c, a);
  }

  desenhaNota(ci, xNotaDir, yc, cor, f, a);

  { float tx = mini.x + mini.w + BIB_LIN_TX_GAP;
    float larg = xProgDir - BIB_COL_PROG_W - 28.0f - tx;
    char sub[220];
    TxtLinha t, sl, ss = { 0, 0, 0 };
    linhaMeta(ci, sub, sizeof sub);
    if (larg < 80.0f) larg = 80.0f;
    t = txt_linha_corta(TXT_HEADLINE, ci->titulo, cor, cor, cor, 255, larg);
    sl = txt_linha_corta(TXT_CAPTION2, sub, sr, sg, sb, 255, larg);
    if (f > 0.5f && ci->sinopse[0])
      ss = txt_linha_corta(sinopse_estilo(TXT_CAPTION), ci->sinopse, sr, sg, sb, 255, larg);
    { float hBloco = (float)t.h + 7.0f + (float)sl.h;
      if (ss.h) hBloco += 6.0f + (float)ss.h;
      // The block is centered on the line: the synopsis only appears when the line is really already in focus, without stealing
      // height from the lines at rest.
      float ty = yc - hBloco * 0.5f;
      txt_desenhar_alpha(t, tx, ty, a);
      txt_desenhar_alpha(sl, tx, ty + (float)t.h + 7.0f, a * 0.95f);
      if (ss.h)
        txt_desenhar_alpha(ss, tx, ty + (float)t.h + 7.0f + (float)sl.h + 6.0f,
                           a * 0.90f); } }
}

static const char *rotuloFonte(int f) {
  return f == LST_TRAKT ? "TRAKT" : f == LST_SIMKL ? "SIMKL" : "NUVIO";
}

// THE SOURCE MARK ONLY APPEARS WHEN IT TELLS SOMETHING.
//
// It was on EVERY card of the grid, always the same. A mark repeated on each piece of a homogeneous grid identifies nothing:
// it is wallpaper, and the "Fonte" selector just above already says where that grid came from. What is left is the only case
// where it answers a question: the FIXADAS tab, which mixes lists from Trakt, Simkl and Nuvio in the same grid. Only there does
// the card need to say where it comes from.
//
// The rule is "is the grid mixed?", not "is the source Trakt?": if tomorrow another tab mixes origins, it gets the mark by itself.
static int gradeMista(void) {
  return !temAberta && modo == MODO_LISTAS && fonte == FONTE_FIXADAS;
}

// Support line of a list card: who made it and how many items it has. The count ONLY APPEARS WHEN THE SOURCE REPORTS IT (-1 = does
// not report): writing "0 títulos" where the data does not exist is inventing data.
static void subtituloLista(const LstLista *l, char *dst, size_t n) {
  char qt[48] = "";
  if (l->itens >= 0)
    snprintf(qt, sizeof qt, "%d %s", l->itens,
             i18n(l->itens == 1 ? "título" : "títulos"));
  if (l->autor[0] && qt[0]) snprintf(dst, n, "%s   ·   %s", l->autor, qt);
  else if (l->autor[0])     snprintf(dst, n, "%s", l->autor);
  else                      snprintf(dst, n, "%s", qt);
}

// The source mark, drawn in the corner of the card/line when the grid is mixed. Returns the width it takes (0 when there is no
// mark to draw).
static float seloFonte(const LstLista *l, float x, float y, float h,
                       int tinta, float a) {
  int sr, sg, sb;
  if (!gradeMista()) return 0.0f;
  if (l->fonte == LST_TRAKT) {
    float w = marcaTrakt(x, y, h, tinta, a * 0.95f);
    if (w > 0.0f) return w;
  }
  tintaSecundaria(tinta, &sr, &sg, &sb);
  { TxtLinha t = txt_linha(TXT_CAPTION2, rotuloFonte(l->fonte), sr, sg, sb, 255);
    txt_desenhar_alpha(t, x, y + (h - (float)t.h) * 0.5f, a * 0.95f);
    return (float)t.w; }
}

// LIST CARD. See the note on the measures at the top for what went and why. What is left answers the only question the grid asks,
// "is this it?": the NAME, in up to two lines, and the size of the list with the owner.
static void desenhaCartaoLista(const LstLista *l, GfxRect r, float f, float a) {
  int cor = pilula(r, raioPx(20.0f, r.w, r.h), f, 0);
  int sr, sg, sb;
  char sub[220];
  float larg = r.w - BIB_LC_PAD * 2.0f;
  float y = r.y + BIB_LC_PAD;
  if (!l) return;
  tintaSecundaria(cor, &sr, &sg, &sb);
  subtituloLista(l, sub, sizeof sub);
  if (telefoneui_ativo()) {
    int fixada = lst_fixada(l);
    TxtLinha fx = fixada ? txt_linha_corta(TXT_CAPTION2, i18n("FIXADA"), cor, cor, cor, 255, larg * .45f)
                        : (TxtLinha){0};
    TxtLinha medida = txt_linha(TXT_CAPTION2, sub, sr, sg, sb, 255);
    float rodapeH = fmaxf(medida.h, fx.h), rodapeY = r.y + r.h - BIB_LC_PAD - rodapeH;
    float marca = seloFonte(l, r.x + BIB_LC_PAD, rodapeY, rodapeH, cor, a);
    float apoioX = r.x + BIB_LC_PAD + (marca > 0 ? marca + 12 : 0);
    float apoioW = r.x + r.w - BIB_LC_PAD - apoioX - (fixada ? fx.w + 12 : 0);
    TxtLinha apoio = txt_linha_corta(TXT_CAPTION2, sub, sr, sg, sb, 255, apoioW);
    int linhas = (int)floorf((rodapeY - y - 6) / BIB_LC_ENTRE);
    if (linhas < 1) linhas = 1;
    if (linhas > 2) linhas = 2;
    txt_bloco(TXT_CALLOUT, l->titulo, cor, cor, cor, r.x + BIB_LC_PAD, y, larg, BIB_LC_ENTRE, a, linhas);
    txt_desenhar_alpha(apoio, apoioX, rodapeY, a * .95f);
    if (fixada) txt_desenhar_alpha(fx, r.x + r.w - BIB_LC_PAD - fx.w, rodapeY, a * .95f);
    return;
  }
  { float wMarca = seloFonte(l, r.x + BIB_LC_PAD, y, 22.0f, cor, a);
    if (wMarca > 0.0f) y += 28.0f; }
  // TITLE IN UP TO TWO LINES. With four cards of 414 the name already came out cut ("Harry Potter…"), and narrowing to five would
  // make that worse, so the density was only possible AFTER the title could break. `txt_bloco` returns the height used, so a one-line
  // name leaves no gap: the support line moves up with it.
  y += txt_bloco(TXT_CALLOUT, l->titulo, cor, cor, cor,
                 r.x + BIB_LC_PAD, y, larg, BIB_LC_ENTRE, a, 2);
  // FIXADA is a WORD to read, so it goes in TXT_CAPTION2 and not in the TXT_MINI of 15 px: the DESIGN.md is explicit: that size is for
  // a BADGE, not for text, and the reading floor of this base is 21/22 px.
  { TxtLinha s2 = txt_linha_corta(TXT_CAPTION2, sub, sr, sg, sb, 255, larg);
    float yBase = r.y + r.h - BIB_LC_PAD - (float)s2.h;
    if (yBase < y + 4.0f) yBase = y + 4.0f;
    txt_desenhar_alpha(s2, r.x + BIB_LC_PAD, yBase, a * 0.95f);
    if (lst_fixada(l)) {
      TxtLinha fx = txt_linha(TXT_CAPTION2, i18n("FIXADA"), cor, cor, cor, 255);
      txt_desenhar_alpha(fx, r.x + r.w - BIB_LC_PAD - (float)fx.w, yBase, a * 0.95f);
    } }
}

static void desenhaLinhaLista(const LstLista *l, float y, float f, float a) {
  GfxRect r = { bibX(), y, bibW(), BIB_LL_H };
  int cor = superficieLinha(r, raioPx(14.0f, r.w, r.h), f, a);
  int sr, sg, sb;
  char sub[220];
  float tx = r.x + 24.0f;
  if (!l) return;
  tintaSecundaria(cor, &sr, &sg, &sb);
  subtituloLista(l, sub, sizeof sub);
  { float w = seloFonte(l, tx, y + (BIB_LL_H - 26.0f) * 0.5f, 26.0f, cor, a);
    if (w > 0.0f) tx += w + 26.0f; }
  { TxtLinha s2 = txt_linha_corta(TXT_CAPTION2, sub, sr, sg, sb, 255, 340.0f);
    float xDir = r.x + bibW() - 24.0f;
    if (telefoneui_ativo() && lst_fixada(l)) {
      TxtLinha fx = txt_linha_corta(TXT_CAPTION2, i18n("FIXADA"), cor, cor, cor, 255, (xDir - tx) * .25f);
      float fxX = xDir - s2.w - 24 - fx.w;
      TxtLinha t = txt_linha_corta(TXT_CALLOUT, l->titulo, cor, cor, cor, 255, fxX - 24 - tx);
      txt_desenhar_alpha(t, tx, y + (BIB_LL_H - t.h) * .5f, a);
      txt_desenhar_alpha(fx, fxX, y + (BIB_LL_H - fx.h) * .5f, a * .95f);
      txt_desenhar_alpha(s2, xDir - s2.w, y + (BIB_LL_H - s2.h) * .5f, a * .95f);
      return;
    }
    TxtLinha t = txt_linha_corta(TXT_CALLOUT, l->titulo, cor, cor, cor, 255,
                                 xDir - (float)s2.w - 60.0f - tx);
    txt_desenhar_alpha(t, tx, y + (BIB_LL_H - (float)t.h) * 0.5f, a);
    txt_desenhar_alpha(s2, xDir - (float)s2.w,
                       y + (BIB_LL_H - (float)s2.h) * 0.5f, a * 0.95f);
    if (lst_fixada(l)) {
      TxtLinha fx = txt_linha(TXT_CAPTION2, i18n("FIXADA"), cor, cor, cor, 255);
      txt_desenhar_alpha(fx, xDir - (float)s2.w - (float)fx.w - 32.0f,
                         y + (BIB_LL_H - (float)fx.h) * 0.5f, a * 0.95f);
    } }
}

// Header of the screen. With an open list it becomes the way back ("Listas › name"), and no longer the screen's title: whoever is three
// levels deep needs to see where they are, not the app's name.
static void desenhaCabecalho(void) {
  char caminho[260];
  const char *tit = "Biblioteca";
  if (temAberta) {
    snprintf(caminho, sizeof caminho, "%s  ›  %s", i18n("Listas"), aberta.titulo);
    tit = caminho;
  }
  // Layout Dinamica: "Biblioteca" is in the menu pill of the bar. With an open list, the name of the list is left over, beside the pill
  // and centered on it.
  { float px, py, pw, ph;
    if (menu_pilula_rect(&px, &py, &pw, &ph)) {
      // The menu pill is measured in real px; the header draws on the virtual screen.
      float hs = bibHS();
      px /= hs; py /= hs; pw /= hs; ph /= hs;
      if (ajustes_menu_topo()) {
        // Casa (2026-12-15): the top bar is centred, so the list name cannot sit beside it: with a list open the
        // "Lists > name" path stays at the left corner, cut short before the bar; otherwise the bar names the screen.
        if (temAberta) {
          TxtLinha t = txt_linha_corta(TXT_TITULO2, tit, 245, 245, 243, 255, fmaxf(120.0f, px - 24.0f - hdrX()));
          txt_desenhar(t, hdrX(), BIB_TOPO);
        }
      } else if (temAberta) {
        float x0 = px + pw + NV_MENU_PILULA_VAO / hs;
        TxtLinha t = txt_linha_corta(TXT_HEADLINE, aberta.titulo, 255, 255, 255, 255,
                                     hdrX() + hdrW() - 320.0f - x0);
        txt_desenhar(t, x0, py + (ph - t.h) * 0.5f);
      }
    } else {
      TxtLinha t = txt_linha_corta(TXT_TITULO2, tit,
                                   245, 245, 243, 255, hdrW() - 320.0f);
      txt_desenhar(t, hdrX(), BIB_TOPO);
    } }

  // Origin badge, aligned to the right of the usable area. Spaced on purpose: on the web it has letter-spacing 4 and reads as a label,
  // not as a word.
  //
  // THE BADGE SAYS THE TRUE ORIGIN. It was nailed to "NUVIO", which is the name of the app and not the source of the data. Without a
  // Trakt credential the library is local, and the badge says so. With an account AND Trakt at the same time, "Salvos" is a MIX of the
  // two lists and no single complete label exists: the account goes in front, since it answers the question the badge exists to answer,
  // "does this follow my other devices?".
  { const char *f =
        temAberta ? rotuloFonte(aberta.fonte)
      : modo == MODO_LISTAS ? (fonte == FONTE_NUVIO ? "NUVIO"
                             : fonte == FONTE_SIMKL ? "SIMKL"
                             : fonte == FONTE_FIXADAS ? "LOCAL"
                             : "TRAKT")
      : modo == MODO_NUVEM ? "TRAKT"   // Casa (2026-12-12): this tab is always Trakt's, linked or not
      : fonteSalvos == AJ_SALVOS_LOCAL && contalib_tem_conta() ? seloCaixaAlta("Conta")
      : ajustes_fonte_selo(fonteSalvos);
    // TRAKT COMES OUT AS A LOGO, not as a word. The other sources stay as spaced text because there is no wordmark for them in the package:
    // written "SIMKL" and "NUVIO" are what exists, and inventing a drawing would be worse.
    //
    // 38 px OF BOX, and not the ~19 of the text badge. The number came from looking at the enlarged capture: the file has ascender and
    // descender room, so the 30 box I tried first left the letters with ~17 px of visible height, less than the "LOCAL" it replaces. At
    // 38 the letters are at ~22 px, with the same presence as the old text, and the ~100 px of width still fit comfortably in the right margin.
    //
    // GLASS UI (mockup screen 9): the badge is a discreet label (16/700, spacing .14em, white at 40%) on the BASELINE of the summary, and no
    // longer a 38 logo next to the title. The Trakt wordmark stays, at the size where its letters measure the same as those of the text
    // badge (box of 24 -> ~13 px of letter) and in the same faded ink.
    { float yBase = BIB_TOPO + 81.0f;   // the end of the summary box
      if (!strcmp(f, "TRAKT")) {
        float w = marcaTraktLargura(24.0f);
        if (w > 0.0f) {
          marcaTrakt(hdrDir() - w, yBase - 24.0f + 3.0f, 24.0f, 255, 0.42f);
          return;
        }
      }
      { TxtLinha m = txt_linha(TXT_HERO_SEC, "Hg", 104, 104, 104, 255);
        float w = txt_tracking(TXT_HERO_SEC, f, 104, 104, 104, -1.0f, 0.0f, 0.0f, 2.2f);
        txt_tracking(TXT_HERO_SEC, f, 104, 104, 104,
                     hdrDir() - w, yBase - (float)m.h, 1.0f, 2.2f); } } }
}

// Summary to the right of the mode bar, and the message of the last action when there is one.
static void desenhaResumo(void) {
  char resumo[220];
  const char *txt = resumo;
  if (recadoAte > 0.0f && recado[0]) txt = recado;
  else if (temAberta) {
    snprintf(resumo, sizeof resumo, "%d %s   ·   %s", nCelulas,
             i18n(nCelulas == 1 ? "título" : "títulos"),
             i18n(lst_itens_carregando() ? "Carregando" : "Voltar: lista de listas"));
  } else if (modo == MODO_LISTAS) {
    snprintf(resumo, sizeof resumo, "%d %s", nCelulas,
             i18n(nCelulas == 1 ? "lista" : "listas"));
  } else {
    // THE PARTS go through i18n, not the ready-made sentence: the key of the table is the WHOLE Portuguese of a string, and "0 títulos
    //    ·   Sua lista para assistir" will never exist as a key. This was the defect seen in the library with the interface in English (issue #3).
    snprintf(resumo, sizeof resumo, "%d %s   ·   %s", nFiltro,
             i18n(nFiltro == 1 ? "título" : "títulos"),
             i18n(modo == MODO_SALVOS ? "Sua lista para assistir"
                                      : "Sua coleção no Trakt"));
  }
  // THE CEILING OF THE GRID IS NEVER SILENT. With the list view (one column) the grid stops at BIB_MAX_LINHAS titles; the counter above
  // keeps saying how many exist, and this part says where the rest is.
  if (estado() != EST_ITENS && txt == resumo && nCelulas > BIB_MAX_LINHAS * colunas()) {
    size_t k = strlen(resumo);
    snprintf(resumo + k, sizeof resumo - k, "   ·   %s",
             i18n("o resto na exibição em grade"));
  }
  // THE OK HINT, ONCE ONLY. It was repeated inside the three selector boxes; now it goes in front of the summary, and ONLY while
  // the focus is on the selector band, which is when it answers something. A line of its own below the band (tried first) fell on
  // top of the top of the grid.
  if (!temAberta && foco.fileira == BIB_FIL_PICK && txt == resumo) {
    char comDica[260];
    snprintf(comDica, sizeof comDica, "%s   ·   %s",
             i18n(modo == MODO_LISTAS && pickSel == 2 ? "OK: digitar" : "OK: alterar"),
             resumo);
    snprintf(resumo, sizeof resumo, "%s", comDica);
  }
  // GLASS UI: the summary is the SUBTITLE of the page (mockup: "14 titulos · sua watchlist do Trakt", 19 at 55% right below the
  // title) and no longer a squeezed text to the right of the filter band. 21 here, by the measure of BIB_TOPO. The ceiling leaves
  // the right margin for the origin badge.
  { TxtLinha t = txt_linha(TXT_TITULO2, "Hg", 255, 255, 255, 255);
    TxtLinha info = txt_linha_corta(TXT_CAPTION2, txt, 140, 140, 140, 255,
                                    hdrW() - 280.0f);
    txt_desenhar(info, hdrX(), BIB_TOPO + (float)t.h + 2.0f); }
}

// LONG-PRESS BAR ON THE CARD, the same as the Home (home.c: a 4 px track near the base, a light fill and the hint "Segure para
// opcoes", "Hold for options"): it fills in NV_HOLD_MS, the same clock that opens the menu in biblioteca_atualizar. Only on the
// focused card is OK being held; it disarms together with okDesde.
static void barraHold(GfxRect r, float a) {
  float h;
  if (!okDesde || ctx_aberto()) return;
  h = anim_clamp((float)(SDL_GetTicks() - okDesde) / (float)NV_HOLD_MS, 0.0f, 1.0f);
  if (h <= 0.0f) return;
  { float g = r.w > 400.0f ? 28.0f : 16.0f;
    float bx = r.x + g, bw = r.w - g * 2.0f;
    GfxRect trilho = { bx, r.y + r.h - 16.0f, bw, 4.0f };
    if (ajustes_vidro()) gfx_vidro_chip(trilho, 0.5f, 0.92f, a);
    else gfx_cor(trilho, 0.5f, 0.18f, 0.19f, 0.22f, 0.92f * a);
    gfx_cor((GfxRect){ bx, trilho.y, bw * h, trilho.h }, 0.5f, 0.92f, 0.93f, 0.96f, a);
    { TxtLinha dica = txt_linha(TXT_MINI, h >= 1.0f ? "Solte para abrir opções"
                                                     : "Segure para opções",
                                225, 228, 235, 255);
      txt_desenhar_alpha(dica, bx, trilho.y - 8.0f - (float)dica.h, 0.92f * a); } }
}

static void biblioteca_desenhar_(Uint32 agora) {
  int linhas, r, c, nc = colunas();
  float passoC, passoL, gy, gcy;
#ifdef NV_TOUCH_UI
  if (!teclado_aberto()) ponteiro_rolagem(toqueBibliotecaRolar);
#endif
  // Same adjustment, same discipline as the home: the light rim of GFX_CARD is turned on here and RETURNED at the end, because the
  // variable is global and the other screens draw cards too.
  gfx_borda_foco_atual = ajustes_borda_foco() ? 1.0f : 0.0f;
  // The screen has already been cleared with the background color by glClearColor/glClear in main.c before app_desenhar. Painting over
  // it would be a full-screen layer thrown away per frame, and the dominant cost on this GPU is fill rate (gfx.c records that TWO
  // full-screen layers dropped the Mali-G71 to ~40 fps).

  { ESCALA_MIN_INI(BIB_TOPO_ESCALA_MIN);   // only the top; the grid stays at 100%
    desenhaCabecalho();
    if (temAberta) desenhaAcoes();
    else {
      desenhaModos();
      for (int p = 0; p < 3; p++)           desenhaPicker(p, animPick[p]);
    }
    desenhaResumo();
    ESCALA_MIN_FIM(); }

  if (nCelulas == 0) {
    desenhaVazio();
    if (teclado_aberto()) teclado_desenhar(agora);
    gfx_borda_foco_atual = 1.0f;
    return;
  }

  linhas = nLinhas();
  if (estado() != EST_ITENS && linhas > BIB_MAX_LINHAS) linhas = BIB_MAX_LINHAS;
  passoC = passoColuna(); passoL = passoLinha(); gy = gradeY();
  if (ondaArmada) { ondaEm = agora ? agora : 1u; ondaArmada = 0; }
  if (ondaEm && revela_onda_fim(ondaEm, agora)) ondaEm = 0;
  // Keep the visible part of the previous row until it leaves the grid.
  // The renderer maps this layout clip to the drawable (including Retina).
  // The boundary sits just under the tab pills (faixa ends at y 248), not at
  // the grid origin (284): art scrolls up close to the buttons, no black band.
  gcy = gy - BIB_CLIP_SOBE * bibRel();
  gfx_recorte(0.0f, gcy, NV_TELA_W, BIB_GRADE_BASE - gcy);
  { int lin0 = passoL > 0.0f ? (int)(scrollY / passoL) : 0;

  // ITEM 4 (plx): refusal at the point of the request. The grid tells the cache whether it is moving; a still frame refuses nothing
  // (the lookahead of item 1 covers the neighborhood), which is why a short scroll keeps revealing ready posters. The threshold is
  // theirs: MOVING_SPEED = 120 px/s measured on the TV (card_motion.rs).
  tex_grade_movendo(fabsf(velY) > 120.0f);
  tex_grade_velocidade(velY / passoL);

  // Two passes: the focused item scales 2% and has to be drawn LAST, otherwise the right-hand neighbor cuts off its edge.
  for (int passe = 0; passe < 2; passe++)
    for (r = 0; r < linhas; r++) {
      float topo = gy + r * passoL - scrollY;
      float a;
      if (topo > NV_TELA_H || topo + alturaLinha() < -80.0f) continue;
      // Fade only the final visible strip, not the entire row as its top
      // crosses the header. The clip above protects the header itself.
      a = anim_clamp((topo + alturaLinha() - gcy) / BIB_FADE, 0.0f, 1.0f);
      if (a <= 0.005f) continue;
      // CARD OUTSIDE THE WINDOW: a row cut by the top or the bottom. It is still drawn (the fade band), so it is LEVEL 1 (border): the
      // cache only refuses while moving. The card in FOCUS is never treated as outside.
      int fora = (topo < gcy || topo + alturaLinha() > NV_TELA_H) ? 1 : 0;
      // A row CUT on the side where the scroll comes in (scrolling): LEVEL 3, its cards become visible in the next frames; refusing them
      // is the poster that loads in front. At rest they count as a common border (level 1).
      if (fora && tex_grade_direcao() > 0.0f && topo > NV_TELA_H - 4.0f) fora = 3;
      else if (fora && tex_grade_direcao() < 0.0f && topo + alturaLinha() < gcy + 4.0f) fora = 3;

      for (c = 0; c < nc; c++) {
        int i = r * nc + c;
        float f, entra, ac, ty;
        if (i >= nCelulas) break;
        f = (r < BIB_MAX_LINHAS && c < BIB_COLUNAS_MAX) ? animFoco[r][c]
            : (float)focus_indice(&foco, gradeIni() + r, c);
        tex_pedido_fora(fora && f <= 0.01f ? fora : 0);
        // The target is the cell at REST (without the focus scale or the wave), once per cell, clipped to the window of the grid.
        if (passe == 0) {
          GfxRect ra = exibicao == VIS_LISTA
            ? (GfxRect){ bibX(), topo, bibW(), estado() == EST_LISTAS ? BIB_LL_H : BIB_LIN_H }
            : estado() == EST_LISTAS
              ? (GfxRect){ bibX() + c * passoC, topo, larguraCartaoLista(), BIB_LC_H }
              : (GfxRect){ bibX() + c * passoC, topo, BIB_CARD_W, BIB_POSTER_H };
          ponteiro_alvo_faixa(ra.x, ra.y, ra.w, ra.h, gy, BIB_GRADE_BASE, ponteiroCelula, NULL, i, 0);
        }
        if ((passe == 0) == (f > 0.01f)) continue;
        // WAVE: delay by column and by visible row (revela.h).
        entra = ondaEm ? revela_entra(ondaEm, revela_onda_atraso(c, r - lin0), agora)
                       : 1.0f;
        ac = a * entra;
        if (ac <= 0.005f) continue;
        ty = topo + (1.0f - entra) * NV_ENTRA_DY;

        if (estado() == EST_LISTAS) {
          const LstLista *l = lst_lista(i);
          if (exibicao == VIS_LISTA) {
            desenhaLinhaLista(l, ty, f, ac);
            if (i == celulaEmFoco()) barraHold((GfxRect){ bibX(), ty, bibW(), BIB_LL_H }, ac);
          } else {
            GfxRect rc = { bibX() + c * passoC, ty, larguraCartaoLista(), BIB_LC_H };
            desenhaCartaoLista(l, rc, f, ac);
            if (i == celulaEmFoco()) barraHold(rc, ac);
          }
          continue;
        }
        { CatItem tmp;
          const CatItem *ci;
          if (estado() == EST_ITENS) ci = lst_item(i, &tmp) ? &tmp : NULL;
          else                       ci = itemFiltro(filtro[i], &tmp);
          if (exibicao == VIS_LISTA) {
            desenhaLinhaTitulo(ci, ty, f, ac);
            if (i == celulaEmFoco()) barraHold((GfxRect){ bibX(), ty, bibW(), BIB_LIN_H }, ac);
          } else {
            GfxRect rp = { bibX() + c * passoC, ty, BIB_CARD_W, BIB_POSTER_H };
            desenhaCartaz(ci, rp, f, ac,
                          (r < BIB_MAX_LINHAS && c < BIB_COLUNAS_MAX)
                            ? &revArte[r][c] : NULL, agora);
            if (i == celulaEmFoco()) {
              float e = 1.0f + BIB_FOCO_ESCALA * f, bw = rp.w * e, bh = rp.h * e;
              barraHold((GfxRect){ rp.x - (bw - rp.w) * 0.5f, rp.y - (bh - rp.h) * 0.5f, bw, bh }, ac);
            }
          } }
      }
      tex_pedido_fora(0);
    }
  }
  tex_pedido_fora(0);
  gfx_sem_recorte();
  if (teclado_aberto()) teclado_desenhar(agora);
  gfx_borda_foco_atual = 1.0f;

  static TexLookahead adiante;
  if (tex_lookahead_parado(&adiante, scrollY) && !ondaEm &&
      !teclado_aberto() && estado() != EST_LISTAS) {
    int primeira = -1, ultima = -1, pediu = 0;
    for (r = 0; r < linhas; r++) {
      float topo = gy + r * passoL - scrollY;
      if (topo <= NV_TELA_H && topo + alturaLinha() > gcy) {
        if (primeira < 0) primeira = r;
        ultima = r;
      }
    }
    int dir = adiante.direcao < 0 ? -1 : 1;
    for (int passo = 1; primeira >= 0 && passo <= 3 && !pediu; passo++) {
      r = (dir > 0 ? ultima : primeira) + passo * dir;
      if (r < 0 || r >= linhas) break;
      for (c = 0; c < nc && !pediu; c++) {
        int i = r * nc + c;
        CatItem tmp;
        if (i >= nCelulas) break;
        const CatItem *ci = estado() == EST_ITENS
          ? (lst_item(i, &tmp) ? &tmp : NULL) : itemFiltro(filtro[i], &tmp);
        const char *cam = ci ? arteCartao(ci) : NULL;
        pediu = tex_lookahead_pedir(cam, exibicao == VIS_LISTA ? 96 : (int)(BIB_CARD_W * gfx_escala_txt()));
      }
    }
  } else if (!ondaEm && !teclado_aberto() && estado() != EST_LISTAS) {
    // WHILE MOVING: the row that enters at the edge was already requested as level 3; it warms the FIRST art of the next row, in the
    // direction of the scroll.
    static TexLookahead fileira;
    int d = tex_lookahead_mover(&fileira);
    if (d && passoL > 0.0f) {
      int r = (int)(scrollY / passoL) +
              (d > 0 ? (int)((NV_TELA_H - gy) / passoL) + 2 : -2);
      if (r >= 0 && r < linhas) {
        for (c = 0; c < nc; c++) {
          int i = r * nc + c;
          if (i >= nCelulas) break;
          CatItem tmp;
          const CatItem *ci = estado() == EST_ITENS
            ? (lst_item(i, &tmp) ? &tmp : NULL) : itemFiltro(filtro[i], &tmp);
          const char *cam = ci ? arteCartao(ci) : NULL;
          if (tex_lookahead_pedir(cam, exibicao == VIS_LISTA ? 96 : (int)(BIB_CARD_W * gfx_escala_txt())))
            break;
        }
      }
    }
  }
}

// TEXT SCALE AND COMPONENTS (escala.h): the public entries turn the text layer on; the body measures NV_TELA_W/H on its virtual screen.
void biblioteca_evento(const SDL_Event *e) { TXT_INI(); biblioteca_evento_(e); TXT_FIM(); }
void biblioteca_atualizar(float dt, Uint32 agora) { TXT_INI(); biblioteca_atualizar_(dt, agora); TXT_FIM(); }
void biblioteca_desenhar(Uint32 agora) { TXT_INI(); biblioteca_desenhar_(agora); TXT_FIM(); }
