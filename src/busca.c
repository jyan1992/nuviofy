// Search, aligned with the web app's screen (MEASURED while running, owner's profile).
//
// ------------------------------------------------------------------------
// WHAT CHANGED, AND WHY
//
// The port had a GRID keyboard on the left and a 4-column GRID of posters on the right.
// Measured against the web screen, neither of the two matches:
//
//   1. The web has no results grid. It has horizontal ROWS, one per addon catalog, with
//      the catalog name at 48/600 and the origin ("from Xperience") at 20/400 just below.
//      Card 248 wide, poster 248x372, name 28/500 and year 20/400 underneath; step 280
//      between cards and 562.4 between rows.
//   2. The web has no keyboard at all: it has a wide <input> at the top, and whoever raises
//      the keyboard is the TV's SYSTEM.
//
// (1) was ported in full. (2) CANNOT be ported: this app is pure SDL and there is no IME to
// call. Without an on-screen keyboard there is no way to type, and a search where you cannot
// type is not a search. The keyboard stays, now BELOW the header and on the left, taking the
// band where the web draws the empty state; the result rows run to the right of it. It is the
// only deliberate divergence of this screen, and it is noted here so it is not mistaken for carelessness.
//
// DESIGN DECISION: the keyboard is a GRID, not the single line of tvOS.
// The tvOS horizontal strip is pretty and fits in little height, but it is expensive on the
// D-pad: 38 keys in ONE dimension, so the average distance between two letters is ~13 presses
// and the worst case goes past 37. The 6x7 grid puts any key at most 5+6 presses away and ~5 on average.
#include "menu.h"
#include "busca.h"
#include "posterprov.h"
#include "idioma.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "artehero.h"
#include "focus.h"
#include "teclado.h"
#include "anim.h"
#include "revela.h"
#include "layout.h"
#define NV_TXT_TELA
#include "escala.h"
#include "segurar.h"
#include "ajustes.h"
#include "catalogo.h"
#include "descoberta.h"
#include "buscasrec.h"
#include "buscanorm.h"
#include "botoes.h"
#include "sistexto.h"
#include "ponteiro.h"
#include "celbotao.h"
#include "spotpessoa.h"
#include "spotlight.h"
#include "ctxlista.h"
#include <string.h>
#include <stdio.h>

// --- GLASS UI "ILHA" (approved mockup, section 10 of design/glass-ilha) ---------
// The field and the keyboard are TWO ISLANDS in the left column (520 wide); on the right are the
// best result, the titles and the recent searches. Margin 96 (the mockup's .pg), the fixed rail goes in first.
// No outline: focus = a lighter surface (rows, cards) or a pill in the accent (key, chip).
//   field   520 x 76, radius 38, padding 28, magnifier 28, text 28/500
//   keyboard island 520, radius 32, padding 20, keys 62 (radius 18) with a gap of 12
//   hint    16, 16 below the keyboard
// Discovery does not appear: there is no discovery action on this native screen. WHERE THE TV
// HAS A SYSTEM KEYBOARD AND VOICE (Android, sistexto.h) the field becomes a focus target (ABOVE
// the first row of the keyboard), and OK on it calls the TV's keyboard; the microphone (Falar) and
// the phone (Celular) come inside the field, at the end.
#define BU_MARG        96.0f
#define BU_COL_W      buColW()
#define BU_COL_GAP     56.0f
#define BU_CAMPO_H     buCampoH()
#define BU_ILHA_GAP    22.0f
#define BU_KB_PAD      20.0f
#define BU_CAMPO_PADX  28.0f
static int buRetrato(void) {
#ifdef NV_TOUCH_UI
  return layout_modo_mobile() && NV_TELA_H > NV_TELA_W;
#else
  return 0;
#endif
}
static int buTelefone(void) {
#ifdef NV_TOUCH_UI
  return layout_modo_mobile();
#else
  return 0;
#endif
}
static int buRetratoTelefone(void) { return buRetrato() && buTelefone(); }
static int buTecladoNativo(void) { return buTelefone() && st_ime_disponivel(); }
static int buUmaColuna(void) { return buRetrato() || buTecladoNativo(); }
static float buCampoH(void) { return buTecladoNativo() ? 104.0f : 76.0f; }
static float buMargem(void) { return buTelefone() ? 48.0f : ANC(BU_MARG); }
static float buX(void)   { return ANC(ajustes_rail_largura_fixa()) + buMargem(); }
static float buDir(void) { return NV_TELA_W - (buRetratoTelefone() ? buX() : buMargem()); }
static float buColW(void) { return buUmaColuna() ? buDir() - buX() : fminf(520.0f, ANC(520.0f)); }
static float buResY(void);
// The left column moves down when the Dinamica pill occupies the corner. The pill comes in REAL px
// and this screen measures in virtual px (real / text scale): without the conversion the field stuck
// to the pill with text smaller than 100%.
#define BU_TOPO_VAO 28.0f
static float buTopoEsq(void) {
  float px, py, pw, ph;
  if (menu_pilula_rect(&px, &py, &pw, &ph)) return ANC(fmaxf(64.0f, py + ph + BU_TOPO_VAO));
  return ANC(64.0f);
}

// --- Teclado -----------------------------------------------------------------
#define BU_TECLA_W     66.0f
#define BU_TECLA_GAP   10.0f
#define BU_KB_COLS      6
// LETTER KEY ROWS, at most (the Latin layout uses 6; the Cyrillic, 7) plus the bottom one
// (space/delete/clear/layout). The live number is kbFil.
#define BU_KB_MAX_FIL   8
#define BU_KB_PASSO   (BU_TECLA_W + BU_TECLA_GAP)
#define BU_KB_W       (BU_KB_COLS * BU_TECLA_W + (BU_KB_COLS - 1) * BU_TECLA_GAP)
#define BU_KB_X       buX()
#define BU_KB_Y       (buTopoEsq() + BU_CAMPO_H + BU_ILHA_GAP)   // top of the keyboard island
#define BU_TECLA_RAIO   20.0f
#define BU_MAX_CONSULTA 48

// --- Coluna da direita --------------------------------------------------------
#define BU_RES_X       (buUmaColuna() ? buX() : buX() + ANC(520.0f + BU_COL_GAP))
#define BU_RES_Y       buResY()
#define BU_DIR         buDir()
#define BU_RES_AREA_H  (NV_TELA_H - 48.0f - BU_RES_Y)
// 32 fixed, not FOCUS_MAX_FILEIRAS: that cap went up so the Library grid fits whole, and search
// does not need more rows for that.
#define BU_MAX_FILEIRAS 32
#define BU_MAX_POR_FIL  DESC_BUSCA_POR_ALVO
// Rotulo em caixa alta (15/700) 18 acima do conteudo; melhor resultado 226 de
// altura (capa 330x186 + padding 20); cartaz 180x270, nome 17 a 10 abaixo.
#define BU_KICK_H       34.0f
#define BU_MELHOR_H    fmaxf(226.0f, 186.0f * gfx_poster_k() + 40.0f)
#define BU_CARTAZ_W    (180.0f * gfx_poster_k())
#define BU_CARTAZ_H    (270.0f * gfx_poster_k())
// Casa (2026-12-15): room for TWO title lines under the poster (long titles were cut with "…" on one line).
#define BU_NOME_ALT     (buTecladoNativo() ? 74.0f : 58.0f)
#define BU_SECAO_GAP    34.0f
// Casa (2026-12-14): the focus of a result (Gianluca: "zoom a bit more, more fluid, and a white outline"). The same
// white ring on the best result, a person and a poster, so the three read as one gesture.
#define BU_MOLA_RES     16.0f
#define BU_ZOOM_FOCO    0.08f
#define BU_ANEL_FOLGA   3.0f
#define BU_ANEL_ESP     3.0f

// --- Recent searches (empty field; rules in buscasrec.h) ---------------------
// Chips of 56 (the mockup's .chip) starting at BU_RES_Y + 34, in LINES that wrap at the right edge,
// because ten terms of free size do not fit in a scrollable row without hiding "Limpar" (clear) at the end.
#define BU_REC_Y       (BU_RES_Y + BU_KICK_H)
#define BU_REC_H       56.0f
#define BU_REC_PADX    22.0f
#define BU_REC_GAP     14.0f
#define BU_REC_LINHA   (BU_REC_H + 16.0f)
#define BU_REC_ITENS   (BUSCASREC_MAX + 1)   // termos + "Limpar"

// --- Estado ------------------------------------------------------------------
static Foco  focoKb;
static Foco  focoRes;
// 0 = keyboard, 1 = results, 2 = recent searches (only with the field empty).
static int   painel = 0;
static char  consulta[BU_MAX_CONSULTA];
static int   nConsulta = 0;
static char consultaFiltrada[BU_MAX_CONSULTA];
// Results grouped by CATALOG, as on the web: one row per catalog that had at least one title matching.
// We keep indices of the global catalog.
static struct {
  const char *titulo;      // nome do catalogo ("Top 100 Today - Filme")
  const char *origem;      // "from <addon>"; empty when not known
  int itens[BU_MAX_POR_FIL];
  int n;
  int melhor;              // 1 = a entrada do MELHOR RESULTADO (1 item, tile grande)
  int pessoas;             // 1 = PEOPLE row: itens[] indexes pess[], not the catalog
  int filtro;              // Casa (2026-12-14): 1 = the filter chips of the unified layout; itens[] = chip number
  int grade;               // Casa (2026-12-14): 1 = one line of the unified grid: no header, up/down keep the column
} fil[BU_MAX_FILEIRAS];
// Casa (2026-12-14): UNIFIED LAYOUT (ajustes_busca_estilo). Instead of one row per catalog: the filter chips,
// the best result, the people, and every other title in ONE grid ordered by how well the title answers the
// text (busca_pontuar), each title once. The chips keep to one kind. The classic layout only gains the
// scored best result. A row that is not a list of catalog titles is "special" for whoever reads itens[].
enum { BU_F_TUDO = 0, BU_F_FILMES, BU_F_SERIES, BU_F_PESSOAS, BU_F_N };
static int   filtroSel = BU_F_TUDO;
static float filtX[BU_F_N], filtW[BU_F_N];   // filled in by the drawing, as pessX/pessW
#define filEspecial(r) (fil[r].pessoas || fil[r].filtro)
// PEOPLE: actors and directors matching the query. The cast of the titles already loaded comes first;
// TMDB (spotpessoa.h, the same search as Spotlight) completes it when its answer arrives. Opening a
// person returns the SAME request that Spotlight returns (SpotPedido), and the app opens the filmography by the same path.
#define BU_MAX_PESS 8
static struct {
  long tmdb, tituloTmdb;
  char tituloTipo[8];
  int  ref2;               // catalog index from where the cast came; -1 = TMDB
  char nome[96];
  char foto[200];
} pess[BU_MAX_PESS];
static int nPess = 0;
static unsigned gerPessoa = 0;
// 1 = empty field (or 1 letter): fil[] holds SUGGESTIONS (Populares), not results. Both use the same
// focus, scrolling and opening machinery.
static int sugestao = 0;
// Height that the recent searches block occupies above the suggestions (filled in by the drawing, read by the scrolling).
static float sugDesloc = 0.0f;
static int   pedidoPessoa = 0;
static SpotPedido pedidoP;
static int nFil = 0;
static int sair = 0;
static int pedido = -1;             // indice de catalogo escolhido, -1 = nenhum
static float animTecla[BU_KB_MAX_FIL + 1][BU_KB_COLS];
static float animRes[BU_MAX_FILEIRAS][BU_MAX_POR_FIL];
// Arriving artwork and the focus light, the same as on the home (revela.h).
static RevelaArte  revRes[BU_MAX_FILEIRAS][BU_MAX_POR_FIL];
static RevelaVarre revVarre = { -1, 0, 0 };
// WAVE of the result rows (revela.h). A row enters ONCE, the first time it appears for the query: its
// identity is the title + origin, so a letter typed that only refines a row already on screen does not make
// it enter again. Only the new row (an addon that answered just now) enters.
static char   filChave[BU_MAX_FILEIRAS][96];
static int    filNova[BU_MAX_FILEIRAS];
static Uint32 filEntraEm[BU_MAX_FILEIRAS];
static float scrollY = 0.0f, scrollAlvo = 0.0f;
static float scrollX[BU_MAX_FILEIRAS];
#ifdef NV_TOUCH_UI
static int toqueLivreY, toqueLivreX[BU_MAX_FILEIRAS], toqueFileira = -1;
static void toqueBuscaLimpar(void) {
  toqueLivreY = 0; toqueFileira = -1;
  memset(toqueLivreX, 0, sizeof toqueLivreX);
}
static void toqueBuscaRetomarFoco(void);
#endif
// Speed of the scrolling's second-order spring (anim_mola2): a soft start and an exponential tail, the SAME
// curve the home measures. The first-order one that was here started at full speed and the first frame already jumped 12%.
static float velY = 0.0f, velX[BU_MAX_FILEIRAS];
static float animCampo = 0.0f;
static HomeItem itemFoco;
static int   temItemFoco = 0;
// HOLDING OK ON A RESULT = the poster menu (ctxlista.h). Title only: the people row opens the filmography, which has no menu.
static CtxHold holdRes;

// Recent searches. focoRec goes from 0 to n (n = the "Limpar"). recRect/recLin are filled in by the DRAWING (the
// width of each pill depends on the rasterized text) and read by the navigation: up/down look for the pill with the
// closest x on the neighboring line, and that can only be known with the real geometry.
static int     focoRec = 0;
static float   animRec[BU_REC_ITENS];
static GfxRect recRect[BU_REC_ITENS];
static int     recLin[BU_REC_ITENS];
static int     nRecLayout = 0;
// Long press on the pill: the timer runs from the KEYDOWN and the removal FIRES in busca_atualizar when NV_HOLD_MS is
// crossed, with the finger still on the button, as in the guide (guia.c). Waiting for the KEYUP would leave the owner
// holding without knowing whether they can let go. okLongo makes the KEYUP of that press not also turn into a short OK.
static int     okPress = 0, okLongo = 0;
static Uint32  okDesde = 0;
// Focus on the bar: 0 = keyboard, 1 = field, 2 = Falar (these two only with sistexto), 3 = Digitar from the phone (celbotao.h, where there is a server).
static int     campoFoco = 0;
static float   animFocoCampo = 0.0f, animMic = 0.0f;

// Lowercase as on the device: the field shows what was typed, and a query in capitals reads as shouting. The comparison
// ignores case in any case.
//
// THE ALPHABET LIVES IN teclado.c since the typing modal exists. It was written here, and this file was the reference
// that the recommendations server cites to say the pairing code is `a-z0-9` (servidor/recomendacoes/src/index.js): with two
// copies, the second one to gain a letter would leave a code that cannot be typed on one of the two screens.

// KEYBOARD LAYOUTS OF THE SCREEN. The Latin (a-z0-9) is the usual one; the Cyrillic (Russian + Ukrainian) exists because
// a person who has a metadata addon in Russian or Ukrainian and a keyboard of only a-z had no way to write the name the addon
// knows (#176: "para achar um filme romeno preciso do nome em ingles", to find a Romanian film I need the English name). The
// layout key only appears when the metadata language is Cyrillic. The keys live in kbTeclas as UTF-8, one per cell.
#define BU_KB_MAX_TECLAS (BU_KB_MAX_FIL * BU_KB_COLS)
static const char LAYOUT_CIRILICO[] =
  "\xd0\xb0" "\xd0\xb1" "\xd0\xb2" "\xd0\xb3" "\xd2\x91" "\xd0\xb4"   /* а б в г ґ д */
  "\xd0\xb5" "\xd1\x94" "\xd0\xb6" "\xd0\xb7" "\xd0\xb8" "\xd1\x96"   /* е є ж з и і */
  "\xd1\x97" "\xd0\xb9" "\xd0\xba" "\xd0\xbb" "\xd0\xbc" "\xd0\xbd"   /* ї й к л м н */
  "\xd0\xbe" "\xd0\xbf" "\xd1\x80" "\xd1\x81" "\xd1\x82" "\xd1\x83"   /* о п р с т у */
  "\xd1\x84" "\xd1\x85" "\xd1\x86" "\xd1\x87" "\xd1\x88" "\xd1\x89"   /* ф х ц ч ш щ */
  "\xd1\x8c" "\xd1\x8e" "\xd1\x8f" "\xd1\x8b" "\xd1\x8d" "\xd1\x8a"   /* ь ю я ы э ъ */
  "\xd1\x91";                                                              /* ё */
static int  layoutCir = 0;                 // 0 latino, 1 cirilico
// Accents and signs page (key ?!#): the accents the catalog uses in titles ("Amélie") and the punctuation of "WALL·E" and
// "Spider-Man: ...". Typing the accent goes in as UTF-8; buscanorm folds it to the base when matching.
static const char SIMBOLOS[] =
  "\xc3\xa1\xc3\xa0\xc3\xa2\xc3\xa3\xc3\xa9\xc3\xaa\xc3\xad\xc3\xb3\xc3\xb4\xc3\xb5\xc3\xba\xc3\xa7\xc3\xb1\xc3\xbc"
  ".,:;'\"!?-_&()/@#+=*\xc2\xb7";
static char kbTeclas[BU_KB_MAX_TECLAS][5];
static int  kbN;                           // teclas de letra do layout ativo
static int  kbFil = 6;                     // fileiras de letra do layout ativo
static int  kbTemLayout;                   // a tecla de layout aparece?
static int  pagSim;                        // 1 = pagina de acentos e sinais (?!#)
static int  KB_COLUNAS[BU_KB_MAX_FIL + 1] = { 6, 6, 6, 6, 6, 6, 3 };
static float buResY(void) {
  if (buTecladoNativo()) return buTopoEsq() + BU_CAMPO_H + 44.0f;
  // Casa (2026-12-15): with the top bar (y 32..92) the results column starts below it, like the field and the keyboard.
  if (!buRetrato()) return ajustes_menu_topo() ? buTopoEsq() : ANC(64.0f);
  return BU_KB_Y + 2.0f * BU_KB_PAD + (kbFil + 1) * BU_TECLA_W
       + kbFil * BU_TECLA_GAP + 92.0f;
}

// O idioma dos metadados usa cirilico? (ru, uk, be, bg, sr, mk)
static int idiomaCirilico(void) {
  const char *l = desc_tmdb_idioma();
  return l && (!strncmp(l, "ru", 2) || !strncmp(l, "uk", 2) || !strncmp(l, "be", 2) ||
               !strncmp(l, "bg", 2) || !strncmp(l, "sr", 2) || !strncmp(l, "mk", 2));
}

// Splits `texto` (UTF-8) into keys of one cell each.
static void kbCarregar(const char *texto) {
  const unsigned char *p = (const unsigned char *)texto;
  kbN = 0;
  while (*p && kbN < BU_KB_MAX_TECLAS) {
    int len = *p < 0x80 ? 1 : (*p >= 0xF0 ? 4 : (*p >= 0xE0 ? 3 : 2)), i;
    for (i = 0; i < len; i++) kbTeclas[kbN][i] = (char)p[i];
    kbTeclas[kbN][len] = 0;
    kbN++;
    p += len;
  }
}

// Builds the keys and columns of the active layout. Leaves the layout key when it stops existing (the metadata language
// changed outside this screen).
static void kbMontar(void) {
  int r, resto;
  kbTemLayout = idiomaCirilico();
  if (!kbTemLayout) layoutCir = 0;
  kbCarregar(pagSim ? SIMBOLOS : layoutCir ? LAYOUT_CIRILICO : teclado_alfabeto());
  kbFil = (kbN + BU_KB_COLS - 1) / BU_KB_COLS;
  resto = kbN - (kbFil - 1) * BU_KB_COLS;
  for (r = 0; r < kbFil; r++) KB_COLUNAS[r] = (r == kbFil - 1) ? resto : BU_KB_COLS;
  KB_COLUNAS[kbFil] = kbTemLayout && !pagSim ? 5 : 4;
}

// --- Normalization -----------------------------------------------------------
// Lives in buscanorm.c (tested on its own). Here only the short name.
#define normalizar busca_normalizar

// --- People and suggestions -------------------------------------------------------
// The name matches when the query is the start of the name or of some word in it (name or surname), as Spotlight does.
// Both already come normalized.
static int nomeCasa(const char *nome, const char *alvo) {
  const char *p;
  size_t n = strlen(alvo);
  if (!n) return 0;
  if (!strncmp(nome, alvo, n)) return 1;
  for (p = nome; (p = strstr(p, alvo)) != NULL; p++)
    if (p > nome && (p[-1] == ' ' || p[-1] == '-' || p[-1] == ':')) return 1;
  return 0;
}

static int pessoaJa(long tmdb) {
  for (int i = 0; i < nPess; i++) if (pess[i].tmdb == tmdb) return 1;
  return 0;
}

static void pessoaAcrescentar(long tmdb, const char *nome, const char *foto, int ref2,
                              long tituloTmdb, const char *tituloTipo) {
  if (nPess >= BU_MAX_PESS) return;
  pess[nPess].tmdb = tmdb;
  pess[nPess].tituloTmdb = tituloTmdb;
  snprintf(pess[nPess].tituloTipo, sizeof pess[nPess].tituloTipo, "%s", tituloTipo ? tituloTipo : "");
  pess[nPess].ref2 = ref2;
  snprintf(pess[nPess].nome, sizeof pess[nPess].nome, "%s", nome);
  snprintf(pess[nPess].foto, sizeof pess[nPess].foto, "%s", foto ? foto : "");
  nPess++;
}

// What matches: first the cast of the titles that are already in the catalog (opens instantly), then TMDB in its popularity
// order (spotpessoa.h). With no answer yet (debounce, network) only the cast ones stay, and the row is rebuilt when the answer
// arrives (busca_atualizar watches spotpessoa_geracao).
static void montarPessoas(const char *alvo) {
  int n = cat_n(), i, j, deElenco = 0;
  char nome[160];
  nPess = 0;
  for (i = 0; i < n && deElenco < 4; i++) {
    const CatItem *ci = cat_item(i);
    if (!ci || ci->nElenco <= 0) continue;
    for (j = 0; j < ci->nElenco && deElenco < 4; j++) {
      if (ci->elenco[j].tmdb <= 0 || !ci->elenco[j].nome[0] || pessoaJa(ci->elenco[j].tmdb)) continue;
      busca_normalizar(ci->elenco[j].nome, nome, sizeof nome);
      if (!nomeCasa(nome, alvo)) continue;
      pessoaAcrescentar(ci->elenco[j].tmdb, ci->elenco[j].nome, ci->elenco[j].foto, i, 0, NULL);
      deElenco++;
    }
  }
  { int nt = spotpessoa_n(consulta);
    for (i = 0; i < nt && nPess < SPP_MAX && nPess < BU_MAX_PESS; i++) {
      SpotPessoa sp;
      if (!spotpessoa_item(consulta, i, &sp)) break;
      if (pessoaJa(sp.tmdb)) continue;
      pessoaAcrescentar(sp.tmdb, sp.nome, sp.foto, -1, sp.tituloTmdb, sp.tituloTipo);
    } }
}

// EMPTY FIELD: no empty space in the middle of the screen. The POPULARES are the first film/series rows the catalog already has
// (the same as on the home), with the same machinery as the results: focus, scrolling, opening. The first one carries the label
// "Populares"; the second, the catalog's own name.
static void montarSugestoes(void) {
  int nCat = cat_n_fileiras(), r;
  for (r = 0; r < nCat && nFil < 2; r++) {
    const CatFileira *cf = cat_fileira(r);
    int achou = 0, i;
    if (!cf || !cf->titulo[0] || !strcmp(cf->tipo, "channel") || !strcmp(cf->tipo, "tv") ||
        !strcmp(cf->tipo, "channels") || !strcmp(cf->tipo, "live") || !strcmp(cf->tipo, "iptv") ||
        !strcmp(cf->tipo, "scout")) continue;   // Casa (05/12/2026): hidden row that only feeds the hero
    // Casa (2026-12-12): under "Popular" the person found their own Continue watching.
    if (!strcmp(cf->chave, "continue_watching")) continue;
    for (i = 0; i < cf->n && achou < BU_MAX_POR_FIL; i++) {
      const CatItem *ci = cat_item(cf->ini + i);
      if (!ci || !ci->titulo[0] || (!ci->poster[0] && !ci->backdrop[0])) continue;
      if (!strcmp(ci->tipo, "channel")) continue;
      fil[nFil].itens[achou++] = cf->ini + i;
    }
    if (achou < 3) continue;
    fil[nFil].titulo = nFil == 0 ? i18n("Populares") : cf->titulo;
    fil[nFil].origem = NULL;
    fil[nFil].n = achou;
    fil[nFil].melhor = 0; fil[nFil].pessoas = 0; fil[nFil].filtro = 0; fil[nFil].grade = 0;
    nFil++;
  }
}

// --- Filter ------------------------------------------------------------------
// One row per CATALOG, exactly as the web builds `.search-results-row`.
// Before, this was a flat list of the whole stock, which lost the information of WHERE each result was found, and that is the
// information the subtitle "from <addon>" shows.
// NETWORK DEBOUNCE (#368). Each key press called desc_buscar: new generation, counts reset, ALL the targets (up to 16 + Nuvio)
// redone in 3 threads. On an old TV that made typing stutter. Now refiltering only NOTES the term; the request goes out when the
// text settles (BU_ESPERA_REDE_MS). The LOCAL filter stays immediate.
#define BU_ESPERA_REDE_MS 300
#define BU_COALESCE_MS    150
static int    redeImediata;        // 1 = this call fires the network without waiting
static int    redePend;            // there is a noted term that has not fired yet
static Uint32 redePendDesde;
static char   redePendTermo[BU_MAX_CONSULTA];
static char   redeDisparado[BU_MAX_CONSULTA];   // ultimo termo entregue a desc_buscar
// Addon rows of the PREVIOUS term, kept until the first answer of the new one.
static struct { const char *titulo, *origem; int itens[BU_MAX_POR_FIL]; int n; } velho[BU_MAX_FILEIRAS];
static int    nVelho;
static Uint32 ultimoRefiltro;

static void refiltrar(void);
static int  buGradeCols(void);
static void refiltrarJa(void) { redeImediata = 1; refiltrar(); redeImediata = 0; }

static void redeDisparar(void) {
  redePend = 0;
  snprintf(redeDisparado, sizeof redeDisparado, "%s", consulta);
  desc_buscar(consulta);
}

static void refiltrar(void) {
  char alvo[BU_MAX_CONSULTA * 2];
  int anterior = -1, mesmaConsulta = !strcmp(consultaFiltrada, consulta);
  // Casa (2026-12-14): the focus was on a filter chip: keep it there.
  int chipAntes = -1;
  if (mesmaConsulta && painel == 1 && focoRes.fileira < nFil && fil[focoRes.fileira].filtro)
    chipAntes = focoRes.coluna;
  if (mesmaConsulta && painel == 1 && focoRes.fileira < nFil && !filEspecial(focoRes.fileira) &&
      focoRes.coluna < fil[focoRes.fileira].n)
    anterior = fil[focoRes.fileira].itens[focoRes.coluna];
  snprintf(consultaFiltrada, sizeof consultaFiltrada, "%s", consulta);
  // Casa (2026-12-14): a changed text starts unfiltered, or "People" kept from the last search would leave
  // the new one looking empty with nothing on screen explaining why.
  if (!mesmaConsulta) filtroSel = BU_F_TUDO;
  normalizar(consulta, alvo, sizeof alvo);
  nFil = 0; nPess = 0;
  // Fewer than 2 characters = empty state, as on the web ("Digite ao menos 2 caracteres", type at least 2 characters). Searching
  // with one letter returns the whole stock and does not help. Instead of empty, the SUGGESTIONS (Populares). It only drops the
  // RESULTS panel: the recent-searches one lives precisely with the field empty.
  if (busca_codepoints(alvo) < 2) {
    if (painel == 1 && !sugestao) painel = 0;
    sugestao = 1;
    filtroSel = BU_F_TUDO;   // Casa (2026-12-14): a new search starts unfiltered
    redePend = 0; nVelho = 0; redeDisparado[0] = 0;
    montarSugestoes();
    goto montado;
  }
  sugestao = 0;
  spotpessoa_pedir(consulta, SDL_GetTicks());
  gerPessoa = spotpessoa_geracao();

  // NETWORK SEARCH. The screen only filtered what was already in memory (the first ~12 rows of each home catalog), so any title
  // outside that simply did not exist for the search. It fires and returns at once; the result appears by itself when it arrives,
  // because refiltering runs on every key and desc_busca_n only answers for the current term.
  // THE TERM THAT GOES TO THE ADDONS IS WHAT THE PERSON WROTE (#176), not the folded one. `alvo` is the form without accent and
  // without case, good for the LOCAL filter; sent to a localized addon it loses precisely what the addon indexes ("Ștefan",
  // "Друзья"). The addon does its own matching.
  if (!strcmp(consulta, redeDisparado)) { redePend = 0; desc_buscar(consulta); }   // same term: only checks the switch
  else if (redeImediata) redeDisparar();
  else {
    // The clock only restarts when the TEXT changes; an answer that redraws the screen with the same text may not postpone the request.
    if (!redePend || strcmp(consulta, redePendTermo)) {
      redePendDesde = SDL_GetTicks();
      snprintf(redePendTermo, sizeof redePendTermo, "%s", consulta);
    }
    redePend = 1;
  }

  // ONE ROW PER QUERIED CATALOG, with the origin underneath, the same as the web, which builds a `.search-results-row` per catalog
  // instead of a single list.
  //
  // Before, only Cinemeta was queried and everything fell into one row called "Resultados da busca". With ten targets in one list the
  // owner could not tell where anything came from, and the results of the slow addon seemed never to arrive (they did arrive; they
  // sat at the end of a row of 12 that was already full of Cinemeta).
  //
  // The items enter the global catalog through cat_acrescentar_lote because the screen opens a title by CATALOG INDEX: a result that lived
  // only here would not be openable.
  // #311: the Nuvio catalog can go to the END of the targets (step 1) or not be queried at all (desc_busca_*); Continuar assistindo, which comes
  // from the local rows below, does not change place. The "source" under the group disappears with the setting or when there is only one active search source.
  // ONE cat_acrescentar_lote PER refilter (#368): each call copies the whole catalog (CatItem = 16 KB) under the lock, on the drawing thread.
  // Before, it was one per target with a new title. Phase A builds the rows and gathers the new ones from ALL the targets (marker -(k+2) in itens[]);
  // phase B appends them all at once and resolves.
  { int alvoIdx, passo, nAlvos = desc_busca_n_alvos();
    // Only the remote targets add items in this batch. The local rows use existing indices: do not reserve 32 rows of CatItem for them.
    int capNovos = (nAlvos < BU_MAX_FILEIRAS ? nAlvos : BU_MAX_FILEIRAS) * BU_MAX_POR_FIL;
    int nuvioDepois = ajustes_busca_nuvio() == 1;
    int mostraFonte = ajustes_busca_origem() && desc_busca_n_fontes() > 1;
    int chegou = desc_busca_chegou(consulta);
    int fil0 = nFil, nNovos = 0, k;
    CatItem *novos = NULL;
    int *idxNovos = NULL;
    for (passo = 0; passo < (nuvioDepois ? 2 : 1); passo++)
     for (alvoIdx = 0; alvoIdx < nAlvos && nFil < BU_MAX_FILEIRAS; alvoIdx++) {
      int nRem = desc_busca_alvo_n(alvoIdx, consulta), i, achou = 0;
      if (nRem <= 0) continue;
      if (nuvioDepois && (desc_busca_alvo_nuvio(alvoIdx) != 0) != (passo == 1)) continue;
      for (i = 0; i < nRem && achou < BU_MAX_POR_FIL; i++) {
        CatItem it;
        int idx;
        if (!desc_busca_alvo_item(alvoIdx, i, &it)) continue;
        idx = it.imdb[0] ? cat_indice_por_imdb(it.imdb) : -1;
        if (idx < 0 && it.imdb[0]) {   // ja juntado por outro alvo neste refiltrar?
          for (k = 0; k < nNovos; k++)
            if (!strcmp(novos[k].imdb, it.imdb)) { idx = -(k + 2); break; }
        }
        if (idx >= 0 || idx <= -2) {
          fil[nFil].itens[achou++] = idx;
        } else {
          if (!novos) {
            novos = malloc(sizeof(CatItem) * (size_t)capNovos);
            idxNovos = malloc(sizeof(int) * (size_t)capNovos);
            if (!novos || !idxNovos) { free(novos); free(idxNovos); novos = NULL; idxNovos = NULL; break; }
          }
          if (nNovos >= capNovos) break;
          novos[nNovos] = it;
          fil[nFil].itens[achou++] = -(nNovos + 2);
          nNovos++;
        }
      }
      if (achou > 0) {
        fil[nFil].titulo = desc_busca_alvo_titulo(alvoIdx);
        fil[nFil].origem = mostraFonte ? desc_busca_alvo_addon(alvoIdx) : NULL;
        fil[nFil].n = achou;
        nFil++;
      }
    }
    if (nNovos > 0) {
      int entraram = cat_acrescentar_lote(novos, nNovos, idxNovos);
      for (k = fil0; k < nFil; k++) {
        int r, w = 0;
        for (r = 0; r < fil[k].n; r++) {
          int v = fil[k].itens[r];
          if (v <= -2) { int q = -v - 2; v = q < entraram ? idxNovos[q] : -1; }
          // The ones that did not fit (catalog at the cap) come out COMPACTED: a hole in the middle would point the card at the wrong item.
          if (v >= 0) fil[k].itens[w++] = v;
        }
        fil[k].n = w;
      }
      { int w = fil0;
        for (k = fil0; k < nFil; k++) if (fil[k].n > 0) { if (w != k) fil[w] = fil[k]; w++; }
        nFil = w; }
    }
    free(novos); free(idxNovos);
    // WITHOUT FLICKERING: until the first answer of the new term, the rows of the previous term stay. With an answer (even an empty one), only what belongs to the current term.
    if (chegou) {
      nVelho = 0;
      for (k = fil0; k < nFil && nVelho < BU_MAX_FILEIRAS; k++, nVelho++) {
        velho[nVelho].titulo = fil[k].titulo; velho[nVelho].origem = fil[k].origem;
        velho[nVelho].n = fil[k].n;
        memcpy(velho[nVelho].itens, fil[k].itens, sizeof velho[nVelho].itens);
      }
    } else if (nFil == fil0) {
      for (k = 0; k < nVelho && nFil < BU_MAX_FILEIRAS; k++, nFil++) {
        fil[nFil].titulo = velho[k].titulo; fil[nFil].origem = velho[k].origem;
        fil[nFil].n = velho[k].n;
        memcpy(fil[nFil].itens, velho[k].itens, sizeof velho[k].itens);
      }
    }
  }

  int nCat = cat_n_fileiras();
  for (int r = 0; r < nCat && nFil < BU_MAX_FILEIRAS; r++) {
    const CatFileira *cf = cat_fileira(r);
    if (!cf) break;
    if (!strcmp(cf->tipo, "scout")) continue;   // Casa (05/12/2026): hidden hero row, its titles are already elsewhere
    if (desc_busca_base_oculta(cf->base)) continue;   // "Buscar no Cinemeta" desligado
    int achou = 0;
    for (int i = 0; i < cf->n && achou < BU_MAX_POR_FIL; i++) {
      const CatItem *ci = cat_item(cf->ini + i);
      if (!ci) continue;
      char titulo[320];
      normalizar(ci->titulo, titulo, sizeof titulo);
      if (strstr(titulo, alvo)) fil[nFil].itens[achou++] = cf->ini + i;
    }
    if (!achou) continue;
    fil[nFil].titulo = cf->titulo;
    // `catalogAddonNameEnabled` decides the "de <addon>" line under the row's title. The data does NOT exist on this side: `CatFileira` holds the key,
    // title, type and the window in the vector; the addon name stays in addons.c and the row does not carry it. Until descoberta.c passes this field on,
    // the line is not drawn; writing the TYPE ("movie") in its place would be worse than the absence, because it would read as if it were the origin.
    fil[nFil].origem = NULL;
    fil[nFil].n = achou;
    nFil++;
  }

  // THE BEST RESULT (mockup): one title leaves its row and becomes an entry of its own, of one item, drawn like the large tile.
  // Focus, opening and wave treat this entry like any row.
  // Casa (2026-12-14): it used to be the first title of the first row, whatever it was. Now every title is scored against the
  // text (same text, starts with it, a word starts with it...) and the best one wins; a tie goes to whoever its addon listed
  // first, which is the addon's own relevance. With no title matching the text (the addon matched on something else) that is
  // again the first title of the first row.
  for (int i = 0; i < nFil; i++) { fil[i].melhor = 0; fil[i].pessoas = 0; fil[i].filtro = 0; fil[i].grade = 0; }
  if (!ajustes_busca_estilo()) {
    int br = -1, bc = 0, bp = -1;
    filtroSel = BU_F_TUDO;
    for (int r = 0; r < nFil; r++)
      for (int c = 0; c < fil[r].n; c++) {
        const CatItem *ci = cat_item(fil[r].itens[c]);
        char titulo[320];
        int p;
        if (!ci) continue;
        normalizar(ci->titulo, titulo, sizeof titulo);
        p = busca_pontuar(titulo, alvo) * 100000 - c * 100 - r;
        if (br < 0 || p > bp) { br = r; bc = c; bp = p; }
      }
    if (br >= 0 && nFil < BU_MAX_FILEIRAS) {
      int melhorIdx = fil[br].itens[bc], w = 1;
      memmove(&fil[1], &fil[0], (size_t)nFil * sizeof fil[0]);
      nFil++;
      memset(&fil[0], 0, sizeof fil[0]);
      fil[0].itens[0] = melhorIdx; fil[0].n = 1; fil[0].melhor = 1;
      // The chosen title leaves EVERY row it was in, and a row left empty goes away.
      for (int r = 1; r < nFil; r++) {
        int k = 0;
        for (int c = 0; c < fil[r].n; c++)
          if (fil[r].itens[c] != melhorIdx) fil[r].itens[k++] = fil[r].itens[c];
        fil[r].n = k;
        if (k > 0) { if (w != r) fil[w] = fil[r]; w++; }
      }
      nFil = w;
    }

    // PEOPLE (mockup): the row comes in right after the first titles row.
    montarPessoas(alvo);
    if (nPess > 0 && nFil < BU_MAX_FILEIRAS) {
      int pos = nFil < (fil[0].melhor ? 2 : 1) ? nFil : (fil[0].melhor ? 2 : 1);
      if (nFil == 0) pos = 0;
      memmove(&fil[pos + 1], &fil[pos], (size_t)(nFil - pos) * sizeof fil[0]);
      nFil++;
      memset(&fil[pos], 0, sizeof fil[pos]);
      fil[pos].titulo = i18n("Pessoas");
      fil[pos].pessoas = 1;
      fil[pos].n = nPess;
      for (int i = 0; i < nPess; i++) fil[pos].itens[i] = i;
    }
  } else {
    // UNIFIED: flatten the rows into one list (each catalog index once), keep the chosen kind, order by score.
    static int plano[BU_MAX_FILEIRAS * BU_MAX_POR_FIL], pontos[BU_MAX_FILEIRAS * BU_MAX_POR_FIL];
    // Casa (2026-12-14): the same film arrives from two addons under two ids ("tt1160419" and "tmdb:438631") and so as
    // two catalog entries: "dune" showed the 2021 film four times. What was kept, in arrival order, for
    // busca_mesma_obra (cautious on purpose: see buscanorm.h). vistoTit is the normalised title.
    static int vistoIdx[BU_MAX_FILEIRAS * BU_MAX_POR_FIL], vistoAno[BU_MAX_FILEIRAS * BU_MAX_POR_FIL];
    static char vistoTit[BU_MAX_FILEIRAS * BU_MAX_POR_FIL][160];
    int nPl = 0, cols, pl;
    if (filtroSel < 0 || filtroSel >= BU_F_N) filtroSel = BU_F_TUDO;
    if (filtroSel != BU_F_PESSOAS)
      for (int r = 0; r < nFil; r++)
        for (int c = 0; c < fil[r].n; c++) {
          int idx = fil[r].itens[c], k, p;
          const CatItem *ci = cat_item(idx);
          char titulo[320];
          if (!ci) continue;
          if (filtroSel == BU_F_FILMES && strcmp(ci->tipo, "movie")) continue;
          if (filtroSel == BU_F_SERIES && strcmp(ci->tipo, "series") && strcmp(ci->tipo, "anime")) continue;
          for (k = 0; k < nPl; k++) if (plano[k] == idx) break;
          if (k < nPl) continue;
          normalizar(ci->titulo, titulo, sizeof titulo);
          { int ano = busca_ano(ci->meta), j;
            for (j = 0; j < nPl; j++) {
              const CatItem *cj = cat_item(vistoIdx[j]);
              if (cj && busca_mesma_obra(cj->imdb, cj->tipo, cj->tmdb, vistoTit[j], vistoAno[j],
                                         ci->imdb, ci->tipo, ci->tmdb, titulo, ano)) break;
            }
            if (j < nPl) {
              // The copy with an IMDb id wins the place of the one without: it is the id every addon answers to, so
              // the detail and the sources open best from it. The position (the score) stays that of the first.
              const CatItem *cj = cat_item(vistoIdx[j]);
              if (cj && strncmp(cj->imdb, "tt", 2) && !strncmp(ci->imdb, "tt", 2)) {
                for (k = 0; k < nPl; k++) if (plano[k] == vistoIdx[j]) { plano[k] = idx; break; }
                vistoIdx[j] = idx;
              }
              continue;
            }
            vistoIdx[nPl] = idx; vistoAno[nPl] = ano;
            snprintf(vistoTit[nPl], sizeof vistoTit[nPl], "%s", titulo); }
          p = busca_pontuar(titulo, alvo) * 100000 - c * 100 - r;
          // Insertion keeps the list ordered; equal scores cannot happen (row and column are in the score).
          for (k = nPl; k > 0 && pontos[k - 1] < p; k--) { plano[k] = plano[k - 1]; pontos[k] = pontos[k - 1]; }
          plano[k] = idx; pontos[k] = p;
          nPl++;
        }
    montarPessoas(alvo);
    nFil = 0;
    // Nothing at all and no filter chosen: the empty state of the screen, as in the classic layout. With a filter chosen
    // the chips stay, or there would be no way back to "Tudo".
    if (nPl > 0 || nPess > 0 || filtroSel != BU_F_TUDO) {
      memset(&fil[0], 0, sizeof fil[0]);
      fil[0].filtro = 1; fil[0].n = BU_F_N;
      for (int i = 0; i < BU_F_N; i++) fil[0].itens[i] = i;
      nFil = 1;
      pl = 0;
      if (nPl > 0) {
        memset(&fil[nFil], 0, sizeof fil[nFil]);
        fil[nFil].itens[0] = plano[pl++]; fil[nFil].n = 1; fil[nFil].melhor = 1;
        nFil++;
      }
      if (nPess > 0 && (filtroSel == BU_F_TUDO || filtroSel == BU_F_PESSOAS)) {
        memset(&fil[nFil], 0, sizeof fil[nFil]);
        fil[nFil].titulo = i18n("Pessoas");
        fil[nFil].pessoas = 1; fil[nFil].n = nPess;
        for (int i = 0; i < nPess; i++) fil[nFil].itens[i] = i;
        nFil++;
      }
      cols = buGradeCols();
      while (pl < nPl && nFil < BU_MAX_FILEIRAS) {
        int k = 0;
        memset(&fil[nFil], 0, sizeof fil[nFil]);
        fil[nFil].grade = 1;
        while (k < cols && pl < nPl) fil[nFil].itens[k++] = plano[pl++];
        fil[nFil].n = k;
        nFil++;
      }
    }
  }
montado:
  // Whoever was already on screen inherits the wave state; whoever was not is new.
  { char chaveAntes[BU_MAX_FILEIRAS][96];
    Uint32 entraAntes[BU_MAX_FILEIRAS];
    int novaAntes[BU_MAX_FILEIRAS];
#ifdef NV_TOUCH_UI
    int livresAntes[BU_MAX_FILEIRAS], toqueAntes = toqueFileira;
    float scrollAntes[BU_MAX_FILEIRAS];
    memcpy(livresAntes, toqueLivreX, sizeof livresAntes);
    memcpy(scrollAntes, scrollX, sizeof scrollAntes);
    memset(toqueLivreX, 0, sizeof toqueLivreX); toqueFileira = -1;
#endif
    memcpy(chaveAntes, filChave, sizeof chaveAntes);
    memcpy(entraAntes, filEntraEm, sizeof entraAntes);
    memcpy(novaAntes, filNova, sizeof novaAntes);
    for (int r = 0; r < BU_MAX_FILEIRAS; r++) {
      filChave[r][0] = 0; filNova[r] = 0; filEntraEm[r] = 0;
      if (r >= nFil) continue;
      // Casa (2026-12-14): the chips and the grid lines have no title; they get a key of their own so a line already on
      // screen does not enter again on every letter.
      if (fil[r].filtro) snprintf(filChave[r], sizeof filChave[r], "#chips");
      else if (fil[r].grade) snprintf(filChave[r], sizeof filChave[r], "#grade%d", r);
      else
      snprintf(filChave[r], sizeof filChave[r], "%s|%s",
               fil[r].titulo ? fil[r].titulo : "", fil[r].origem ? fil[r].origem : "");
      filNova[r] = 1;
      for (int k = 0; k < BU_MAX_FILEIRAS; k++)
        if (chaveAntes[k][0] && !strcmp(chaveAntes[k], filChave[r])) {
          filNova[r] = novaAntes[k]; filEntraEm[r] = entraAntes[k];
#ifdef NV_TOUCH_UI
          if (buTelefone() && mesmaConsulta && livresAntes[k]) {
            toqueLivreX[r] = 1; scrollX[r] = scrollAntes[k]; velX[r] = 0.0f;
          }
          if (buTelefone() && mesmaConsulta && k == toqueAntes) toqueFileira = r;
#endif
          break;
        }
    } }

  int cols[BU_MAX_FILEIRAS];
  for (int i = 0; i < nFil; i++) cols[i] = fil[i].n;
  focus_iniciar(&focoRes, nFil > 0 ? nFil : 1, nFil > 0 ? cols : (int[]){ 1 });
  if (anterior >= 0) {
    int encontrado = 0;
    for (int r = 0; r < nFil && !encontrado; r++)
      for (int c = 0; c < fil[r].n; c++)
        if (fil[r].itens[c] == anterior) {
          focoRes.fileira = r; focoRes.coluna = c;
          focoRes.colunaLembrada[r] = c;
          encontrado = 1; break;
        }
  }
  // Casa (2026-12-14): unified layout. The focus that was on a chip stays on it; otherwise the first time the chips
  // show up the focus waits on the row below them, so coming from the keyboard lands on the best result, not on a filter.
  if (nFil > 0 && fil[0].filtro) {
    if (chipAntes >= 0) { focoRes.fileira = 0; focoRes.coluna = chipAntes < fil[0].n ? chipAntes : 0; }
    else if (focoRes.fileira == 0 && nFil > 1) { focoRes.fileira = 1; focoRes.coluna = 0; }
    // Going back up to the chips lands on the one that is selected.
    focoRes.colunaLembrada[0] = chipAntes >= 0 ? focoRes.coluna : filtroSel;
  }
  if (nFil == 0 && painel == 1) painel = 0;
  memset(animRes, 0, sizeof animRes); memset(revRes, 0, sizeof revRes);
  if (!mesmaConsulta) {
#ifdef NV_TOUCH_UI
    toqueBuscaLimpar();
#endif
    memset(scrollX, 0, sizeof scrollX); memset(velX, 0, sizeof velX);
    scrollY = scrollAlvo = 0.0f; velY = 0.0f;
  }
}

static float buPasso(void);
static float buCartazW(void);

// --- Recent searches --------------------------------------------------------
// WHEN A SEARCH COUNTS AS DONE. Not on every letter: refiltering runs per key, and recording there would fill the list with "ma", "mat", "matr".
// It counts when the owner SHOWS that the search served: entered the results, opened a title, left the screen or erased the field with a result on screen
// (saw it and gave up; what they saw is still what they searched), or redid it through the pill. The 2-character limit and the dedupe live in buscasrec.c.
static void registrarConsulta(void) {
  if (nConsulta >= 2 && nFil > 0) buscasrec_registrar(consulta);
}

static int recentesVisiveis(void) { return nConsulta == 0 && buscasrec_n() > 0; }
// REAL results (and not the suggestions of the empty field).
static int temResultados(void) { return !sugestao && nFil > 0; }

static void recentesAjustarFoco(void) {
  int n = buscasrec_n();
  if (focoRec > n) focoRec = n;
  if (focoRec < 0) focoRec = 0;
  if (n == 0 && painel == 2) painel = 0;
}

// Entering the list from the keyboard: the pill of the nearest line, at the height of the focused key, the same continuity the keyboard->results bridge has.
// Without geometry yet (first frame), the first pill.
static void recentesEntrar(void) {
  float ky = BU_KB_Y + BU_KB_PAD + focoKb.fileira * BU_KB_PASSO + BU_TECLA_W * 0.5f;
  float melhor = 1e9f;
  int i;
  painel = 2;
  focoRec = 0;
  for (i = 0; i < nRecLayout; i++) {
    float d = recRect[i].y + recRect[i].h * 0.5f - ky;
    if (d < 0) d = -d;
    if (d < melhor - 0.5f) { melhor = d; focoRec = i; }
  }
  recentesAjustarFoco();
}

// Up/down: the pill of the neighboring line whose CENTER in x is closest.
static int recentesVertical(int dy) {
  int alvoLin, i, melhorI = -1;
  float cx, melhor = 1e9f;
  if (focoRec >= nRecLayout) return 0;
  alvoLin = recLin[focoRec] + dy;
  cx = recRect[focoRec].x + recRect[focoRec].w * 0.5f;
  for (i = 0; i < nRecLayout; i++) {
    float d;
    if (recLin[i] != alvoLin) continue;
    d = recRect[i].x + recRect[i].w * 0.5f - cx;
    if (d < 0) d = -d;
    if (d < melhor) { melhor = d; melhorI = i; }
  }
  if (melhorI >= 0) { focoRec = melhorI; return 1; }
  // Below the last line of pills: the Populares row, in the nearest column. Above the first, nothing (the keyboard is on the left).
  else if (dy > 0 && sugestao && nFil > 0) {
    float passo = buPasso();
    int c = (int)((cx - BU_RES_X + scrollX[0]) / passo);
    if (c < 0) c = 0;
    if (c >= fil[0].n) c = fil[0].n - 1;
    painel = 1; focoRes.fileira = 0; focoRes.coluna = c;
    return 1;
  } else if (dy < 0 && buTecladoNativo()) {
    painel = 0; campoFoco = 1; return 1;
  } else if (dy < 0 && !ajustes_menu_topo()) { return 1; }
  return 0;
}

// Short OK: redoes the search with the term (and it moves up to the top), or, on "Limpar", erases everything. Focus goes back to the KEYBOARD after redoing: the results
// arrive from the network right after and the bridge -> is the same as always; leaving focus on a list that has just vanished would put it nowhere.
static void recentesAcionar(void) {
  int n = buscasrec_n();
  if (focoRec >= n) { buscasrec_limpar(); recentesAjustarFoco(); return; }
  snprintf(consulta, sizeof consulta, "%s", buscasrec_termo(focoRec));
  nConsulta = (int)strlen(consulta);
  buscasrec_registrar(consulta);
  painel = 0;
  refiltrarJa();
}

// Long press: removes the focused term; on "Limpar", the same as the short OK.
static void recentesRemover(void) {
  if (focoRec >= buscasrec_n()) buscasrec_limpar();
  else buscasrec_remover(focoRec);
  recentesAjustarFoco();
}

// --- Keys ------------------------------------------------------------------
// Appends UTF-8 text to the field if it fits whole (never half a sequence).
static void campoAcrescentar(const char *t) {
  size_t n = strlen(t);
  if ((size_t)nConsulta + n + 1 > BU_MAX_CONSULTA) return;
  memcpy(consulta + nConsulta, t, n);
  nConsulta += (int)n;
  consulta[nConsulta] = 0;
}

static void campoApagar(void) {
  nConsulta = (int)busca_apagar_ultimo(consulta, (size_t)nConsulta);
}

// The WHOLE field coming from the system keyboard/voice. Cut without half a UTF-8 sequence; `aparar` strips the spaces at the ends (voice sometimes sends them).
static void campoDefinir(const char *t, int aparar) {
  size_t i, w = 0;
  if (aparar) while (*t == ' ') t++;
  for (i = 0; t[i] && w + 1 < sizeof consulta; i++)
    consulta[w++] = (t[i] == '\n' || t[i] == '\t') ? ' ' : t[i];
  // cut in the middle of a character: goes back to its start (i == w, copies 1:1)
  if (t[w]) while (w > 0 && ((unsigned char)t[w] & 0xC0) == 0x80) w--;
  if (aparar) while (w > 0 && consulta[w - 1] == ' ') w--;
  consulta[w] = 0;
  nConsulta = (int)w;
}

// A query coming from outside (deeplink): like the typed field, results right away.
void busca_definir_consulta(const char *t) {
  campoDefinir(t, 1);
  refiltrarJa();
  campoFoco = 0;
}

static int vozBusca(void) {
  return st_dono() == ST_BUSCA && (st_estado() == ST_OUVINDO || st_estado() == ST_PERMISSAO ||
                                   st_estado() == ST_VOZ_SISTEMA);
}
static void campoOk(void) {
  if (campoFoco == 3) { st_fechar(ST_BUSCA); celb_abrir(CELB_BUSCA, "Buscar filmes e séries"); }
  else if (campoFoco == 2) st_voz_iniciar(ST_BUSCA);
  else st_ime_abrir(ST_BUSCA, consulta, BU_MAX_CONSULTA - 1);
}
static void focarCampoPonteiro(int a, int b) {
  (void)b;
#ifdef NV_TOUCH_UI
  toqueBuscaLimpar();
#endif
  painel = 0; campoFoco = a;
}

// POINTER (#99) ON THE KEYBOARD AND THE RESULTS: the key or the title under the cursor gains focus through the same variables as the arrows; the OK
// of the click types the key or opens the title, by the usual path.
static void ponteiroTecla(int f, int c) {
  if (f < 0 || f > kbFil || c < 0 || c >= KB_COLUNAS[f]) return;
#ifdef NV_TOUCH_UI
  toqueBuscaLimpar();
#endif
  painel = 0; campoFoco = 0; focoKb.fileira = f; focoKb.coluna = c; focoKb.colunaLembrada[f] = c;
}
static void ponteiroResultado(int r, int c) {
  if (r < 0 || r >= nFil || c < 0 || c >= fil[r].n) return;
#ifdef NV_TOUCH_UI
  toqueBuscaLimpar();
#endif
  painel = 1; focoRes.fileira = r; focoRes.coluna = c; focoRes.colunaLembrada[r] = c;
}
#ifdef NV_TOUCH_UI
static void ponteiroRecente(int i, int b) {
  (void)b;
  if (!buTelefone()) return;
  if (i < 0 || i >= nRecLayout) return;
  toqueBuscaLimpar();
  painel = 2; focoRec = i;
}
#endif

static void aplicarTecla(void) {
  if (focoKb.fileira < kbFil) {
    int k = focoKb.fileira * BU_KB_COLS + focoKb.coluna;
    if (k < kbN) campoAcrescentar(kbTeclas[k]);
  } else if (focoKb.coluna == 0) {
    // A leading space does not get in: it does not change the filter and only piles up junk in the field.
    if (nConsulta > 0) campoAcrescentar(" ");
  } else if (focoKb.coluna == 1) {
    campoApagar();
  } else if (focoKb.coluna == 2) {
    registrarConsulta();
    nConsulta = 0;
  } else {
    // Page switch (?!#/abc, column 3) or layout switch (Cyrillic, column 4): the switch key stays in the same place in the bottom row.
    int col = focoKb.coluna;
    if (col == 3) pagSim = !pagSim; else { layoutCir = !layoutCir; pagSim = 0; }
    kbMontar();
    focus_iniciar(&focoKb, kbFil + 1, KB_COLUNAS);
    focoKb.fileira = kbFil; focoKb.coluna = col == 3 ? 3 : 4;
    memset(animTecla, 0, sizeof animTecla);
    return;
  }
  consulta[nConsulta] = 0;
  refiltrar();
}

static GfxRect retanguloTecla(int fileira, int coluna) {
  GfxRect r;
  // The key grid stays centered on the island (the mockup's justify-content:center).
  float fit = fminf(1.0f, (BU_COL_W - 2.0f * BU_KB_PAD) / BU_KB_W);
  float gx = BU_KB_X + (BU_COL_W - BU_KB_W * fit) * 0.5f;
  r.y = BU_KB_Y + BU_KB_PAD + fileira * BU_KB_PASSO;
  r.h = BU_TECLA_W;
  if (fileira < kbFil) {
    r.x = gx + coluna * BU_KB_PASSO;
    r.w = BU_TECLA_W;
  } else {
    int n = KB_COLUNAS[kbFil];
    r.w = (BU_KB_W - (n - 1) * BU_TECLA_GAP) / (float)n;
    r.x = gx + coluna * (r.w + BU_TECLA_GAP);
  }
  r.x = gx + (r.x - gx) * fit;
  r.w *= fit;
  return r;
}

// --- Lifecycle -----------------------------------------------------------
// The change of interface abandons offsets and editor measured on the other screen.
static void buInterfaceAtualizar(void) {
#ifdef NV_TOUCH_UI
  static int modoAnterior = -1;
  int mobile = buTelefone();
  if (modoAnterior == mobile) return;
  if (modoAnterior == 1 && !mobile) st_fechar(ST_BUSCA);
  modoAnterior = mobile;
  toqueBuscaLimpar();
  scrollY = scrollAlvo = velY = 0.0f;
  memset(scrollX, 0, sizeof scrollX); memset(velX, 0, sizeof velX);
  nRecLayout = 0; sugDesloc = 0.0f; temItemFoco = 0;
  campoFoco = 0;
#endif
}

int busca_iniciar(void) {
  buInterfaceAtualizar();
#ifdef NV_TOUCH_UI
  toqueBuscaLimpar();
#endif
  layoutCir = pagSim = 0;
  kbMontar();
  focus_iniciar(&focoKb, kbFil + 1, KB_COLUNAS);
  painel = 0; sair = 0; pedido = -1; pedidoPessoa = 0;
  sugestao = 0; nPess = 0; sugDesloc = 0.0f;
  nConsulta = 0; consulta[0] = 0;
  consultaFiltrada[0] = 0;
  scrollY = scrollAlvo = 0.0f; velY = 0.0f;
  animCampo = 0.0f;
  temItemFoco = 0;
  memset(animTecla, 0, sizeof animTecla);
  memset(animRes, 0, sizeof animRes); memset(revRes, 0, sizeof revRes);
  memset(scrollX, 0, sizeof scrollX); memset(velX, 0, sizeof velX);
  memset(animRec, 0, sizeof animRec);
  focoRec = 0; nRecLayout = 0;
  okPress = okLongo = 0; okDesde = 0;
  campoFoco = buTecladoNativo() ? 1 : 0; animFocoCampo = animMic = 0.0f;
  // "Do sistema" in the Teclado setting: opens the IME as soon as you enter the search.
  // Matches: on TV, Automatico keeps the app's keyboard; the system one only with OK on the field (campoOk). On the phone it keeps opening by itself.
  if (st_ime_disponivel() && st_teclado_modo() != 1 &&
      (buTelefone() || st_teclado_modo() == 2)) {
    campoFoco = 1;
    st_ime_abrir(ST_BUSCA, consulta, BU_MAX_CONSULTA - 1);
  }
  refiltrar();
  return 1;
}

void busca_encerrar(void) { temItemFoco = 0; st_fechar(ST_BUSCA); celb_fechar_dono(CELB_BUSCA); }
const char *busca_consulta(void) { return consulta; }
int busca_foco_campo(void) { return painel == 0 ? campoFoco : 0; }
#ifdef NV_TESTE
void busca_teste_layout_recentes(void) {
  int n = buscasrec_n();
  nRecLayout = n + 1 < BU_REC_ITENS ? n + 1 : BU_REC_ITENS;
  for (int i = 0; i < nRecLayout; i++) {
    recRect[i] = (GfxRect){ BU_RES_X + i * 180.0f, BU_REC_Y, 160.0f, BU_REC_H };
    recLin[i] = 0;
  }
}
#endif
// Casa (2026-12-15): the request is consumed when read, like explorar/perfil/agenda. Left set, it
// fired again on the next frame after the top bar had opened over the screen, and with the exit key
// already forgotten the app went back to Home: "in Search, Left or Up at the edge goes back".
int  busca_quer_sair(void) { int v = sair; sair = 0; return v; }

int busca_pediu_abrir(int *indiceCatalogo) {
  if (pedido < 0) return 0;
  if (indiceCatalogo) *indiceCatalogo = pedido;
  pedido = -1;
  return 1;
}

int busca_pediu_pessoa(SpotPedido *p) {
  if (!pedidoPessoa) return 0;
  pedidoPessoa = 0;
  if (p) *p = pedidoP;
  return 1;
}

int busca_item_focado(HomeItem *out) {
  if (!out || painel != 1 || focoRes.fileira < 0 || focoRes.fileira >= nFil ||
      filEspecial(focoRes.fileira) || focoRes.coluna < 0 ||
      focoRes.coluna >= fil[focoRes.fileira].n) return 0;
  int i = fil[focoRes.fileira].itens[focoRes.coluna];
  const CatItem *ci = cat_item(i);
  if (!ci) return 0;
  // Events can select another card before the next draw. Only reuse its rect
  // when the cached card matches; title identity always comes from selection.
  memset(out, 0, sizeof *out);
  out->indice = i;
  out->rect = temItemFoco && itemFoco.indice == i ? itemFoco.rect
            : (GfxRect){0, 0, NV_TELA_W, NV_TELA_H};
  out->arte = ci->backdrop[0] ? ci->backdrop : ci->poster;
  out->titulo = ci->titulo; out->genero = ci->genero; out->meta = ci->meta;
  return 1;
}

// The OK on a result (short touch). Title: the index request; person: their filmography, which app.c opens.
static void abrirResultado(void) {
  if (focoRes.fileira < nFil && focoRes.coluna < fil[focoRes.fileira].n) {
    // Casa (2026-12-14): OK on a filter chip only changes what the grid shows.
    if (fil[focoRes.fileira].filtro) {
      if (filtroSel != focoRes.coluna) {
        filtroSel = focoRes.coluna;
        refiltrar();
        scrollAlvo = 0.0f;
      }
      return;
    }
    registrarConsulta();
    if (fil[focoRes.fileira].pessoas) {
      int q = fil[focoRes.fileira].itens[focoRes.coluna];
      memset(&pedidoP, 0, sizeof pedidoP);
      pedidoP.tipo = SPOT_PESSOA; pedidoP.indice = pess[q].ref2; pedidoP.tmdb = pess[q].tmdb;
      pedidoP.tituloTmdb = pess[q].tituloTmdb;
      snprintf(pedidoP.tituloTipo, sizeof pedidoP.tituloTipo, "%s", pess[q].tituloTipo);
      snprintf(pedidoP.nome, sizeof pedidoP.nome, "%s", pess[q].nome);
      snprintf(pedidoP.arte, sizeof pedidoP.arte, "%s", pess[q].foto);
      pedidoPessoa = 1;
    } else pedido = fil[focoRes.fileira].itens[focoRes.coluna];
  }
}

// Casa (2026-12-14): up and down in the results. Between two lines of the unified grid the column is kept (a grid);
// everywhere else each row remembers its own column, as before.
static int buVertical(int dy) {
  int r = focoRes.fileira, d = r + dy;
  if (r >= 0 && r < nFil && d >= 0 && d < nFil && fil[r].grade && fil[d].grade)
    return focus_mover_grade(&focoRes, 0, dy);
  return focus_mover(&focoRes, 0, dy);
}

// O resultado em foco aceita o menu do cartaz?
static int resultadoAceitaMenu(void) {
  return painel == 1 && temItemFoco && focoRes.fileira >= 0 && focoRes.fileira < nFil &&
         !filEspecial(focoRes.fileira) && focoRes.coluna < fil[focoRes.fileira].n &&
         itemFoco.indice >= 0 && itemFoco.indice < cat_n();
}
static int menuNoResultado(void) {
  const CatItem *ci;
  const char *arte;
  if (!resultadoAceitaMenu()) return 0;
  ci = cat_item(itemFoco.indice);
  if (!ci) return 0;
  // "Melhor resultado" mostra o backdrop deitado; o cartaz em pe usa o poster.
  arte = itemFoco.rect.w > itemFoco.rect.h ? itemFoco.arte
       : posterprov_card_addon(ci->origem, ci->imdb, ci->tmdb, ci->tipo, ci->poster);
  if (!arte || !arte[0]) arte = itemFoco.arte;
  registrarConsulta();
  return ctxlista_abrir(itemFoco.indice, itemFoco.rect, arte);
}

static void busca_evento_(const SDL_Event *e) {
  buInterfaceAtualizar();
  if (e->type == SDL_QUIT) { sair = 1; return; }
#ifdef NV_TOUCH_UI
  if (buTelefone() && e->type == SDL_KEYDOWN) toqueBuscaRetomarFoco();
#endif
  if (st_evento(e)) return;   // teclado da TV: o valor inteiro vem por sistexto
  // PHYSICAL KEYBOARD OR IME TEXT (#176): what is not ASCII (Cyrillic, ș, ț, ă...) arrives as SDL_TEXTINPUT. The ASCII stays with the SDL_KEYDOWN below:
  // the same character arrives through both, and entering it through both would double the letter.
  if (e->type == SDL_TEXTINPUT) {
    if (painel == 0 && (unsigned char)e->text.text[0] >= 0x80) {
      campoAcrescentar(e->text.text);
      refiltrar();
    }
    return;
  }
  SDL_Keycode k = e->key.keysym.sym;

  // OK ON A RESULT DECIDES ON RELEASE, like the pill: a touch opens the title, holding opens the poster menu.
  switch (ctxhold_evento(&holdRes, e, resultadoAceitaMenu())) {
    case CTXH_LONGO: if (!menuNoResultado()) abrirResultado(); return;
    case CTXH_CONSUMIDO: return;
    case CTXH_TOQUE: abrirResultado(); return;
    default: break;
  }

  // OK ON THE PILL DECIDES ON RELEASE: only there is it known whether it was a touch or a long press. A KEYUP without a KEYDOWN seen here is not a click (the side bar
  // decides on KEYDOWN and the KEYUP of the same touch lands on this screen: issue #8 of the home).
  if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && painel == 2) {
    if (e->type == SDL_KEYDOWN) {
      if (!okPress) { okPress = 1; okLongo = 0; okDesde = SDL_GetTicks(); }
    } else if (e->type == SDL_KEYUP && okPress) {
      Uint32 dur = ponteiro_ok_longo() ? NV_HOLD_MS : SDL_GetTicks() - okDesde;
      okPress = 0; okDesde = 0;
      if (okLongo) okLongo = 0;
      else if (dur >= NV_HOLD_MS) recentesRemover();
      else recentesAcionar();
    }
    return;
  }
  if (e->type == SDL_KEYUP && (k == SDLK_RETURN || k == SDLK_KP_ENTER)) {
    okPress = 0; okLongo = 0; okDesde = 0;
  }
  if (e->type != SDL_KEYDOWN) return;
  if (buTecladoNativo() && painel == 0 && !campoFoco) campoFoco = 1;

  if (k == SDLK_BACKSPACE && painel == 0) {
    if (nConsulta > 0) { campoApagar(); refiltrar(); }
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) {
    // On the results, Back returns to the keyboard: it is the reverse of the movement that got there. Only from the keyboard does it close the screen.
    if (painel != 0) painel = 0;
    else { registrarConsulta(); sair = 1; }
    return;
  }

  if (painel == 2) {
    // A PHYSICAL keyboard letter with focus on the pills: goes to the screen's keyboard and types: the owner started a new search, does not want to pick a pill.
    if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) &&
        e->key.keysym.scancode != NV_SCANCODE_BLUE &&   // the remote's BLUE/CH+ arrives with sym "s"
        ((k >= SDLK_a && k <= SDLK_z) || (k >= SDLK_0 && k <= SDLK_9))) {
      painel = 0;
    } else {
      switch (k) {
        case SDLK_TAB: painel = 0; break;
        case SDLK_LEFT:
          // The first pill of the LINE gives back to the keyboard, like the first column of the results. On the others, it moves to the previous one.
          if (focoRec == 0 || focoRec >= nRecLayout || focoRec - 1 >= nRecLayout ||
              recLin[focoRec - 1] != recLin[focoRec]) painel = 0;
          else focoRec--;
          break;
        case SDLK_RIGHT:
          // End of the line to the right: jumping to the line below from the right does not match LEFT, which at the start of the line goes back to the keyboard.
          if (focoRec + 1 < nRecLayout && recLin[focoRec + 1] == recLin[focoRec])
            focoRec++;
          break;
        case SDLK_UP:
          if (!recentesVertical(-1) && ajustes_menu_topo()) sair = 1;
          break;
        case SDLK_DOWN: recentesVertical(1);  break;
        default: break;
      }
      return;
    }
  }

  if (painel == 0 && campoFoco) {
    switch (k) {
      case SDLK_DOWN:
        if (buTecladoNativo()) {
          if (nFil > 0 && !sugestao) { registrarConsulta(); painel = 1; }
          else if (recentesVisiveis()) recentesEntrar();
          else if (nFil > 0) painel = 1;
        } else campoFoco = 0;
        return;
      // RIGHT moves field -> Falar -> Celular, whichever exist here.
      case SDLK_RIGHT:
        if (campoFoco == 1 && st_voz_disponivel()) campoFoco = 2;
        else if (campoFoco < 3 && celb_disponivel()) campoFoco = 3;
        return;
      case SDLK_LEFT:
        if (campoFoco == 3 && st_voz_disponivel()) campoFoco = 2;
        else if (campoFoco >= 2 && st_ime_disponivel()) campoFoco = 1;
        else if (campoFoco >= 2) campoFoco = 0;
        else { registrarConsulta(); sair = 1; }
        return;
      case SDLK_UP:
        if (ajustes_menu_topo()) sair = 1;
        return;
      case SDLK_RETURN: case SDLK_KP_ENTER: if (!e->key.repeat) campoOk(); return;
      default: break;
    }
  }
  if (painel == 0) {
    if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) &&
        e->key.keysym.scancode != NV_SCANCODE_BLUE &&
        ((k >= SDLK_a && k <= SDLK_z) || (k >= SDLK_0 && k <= SDLK_9) || k == SDLK_SPACE)) {
      if (nConsulta + 1 < BU_MAX_CONSULTA && (k != SDLK_SPACE || nConsulta)) {
        char um[2] = { (char)k, 0 };
        campoAcrescentar(um); refiltrar();
      }
      return;
    }
    if (k == SDLK_TAB && temResultados()) { registrarConsulta(); painel = 1; return; }
    if (k == SDLK_TAB && recentesVisiveis()) { recentesEntrar(); return; }
    if (k == SDLK_TAB && nFil > 0) { painel = 1; return; }
    switch (k) {
      case SDLK_LEFT:
        if (!focus_mover_grade(&focoKb, -1, 0)) { registrarConsulta(); sair = 1; }
        break;
      case SDLK_RIGHT:
        // Going past the LAST column of the keyboard enters the results. It is the only bridge between the two panels, so it cannot fail silently: with no results at all,
        // focus stays where it is. With the field empty the bridge leads to the recent searches, which occupy the same place as the rows.
        if (focoKb.coluna >= KB_COLUNAS[focoKb.fileira] - 1) {
          if (temResultados()) { registrarConsulta(); painel = 1; }
          else if (recentesVisiveis()) recentesEntrar();
          else if (nFil > 0) painel = 1;   // Populares
        } else focus_mover_grade(&focoKb, 1, 0);
        break;
      // GRID, not rows: see focus_mover_grade. This is where the jump to a random letter came from when going up or down the keyboard.
      // UP from the first row: the field, where there is the system keyboard.
      case SDLK_UP:
        // Without the system keyboard the field is not a target: up goes to the Samsung microphone, or to the phone where there is no voice. Without those targets,
        // the first row opens the top bar.
        if (!focus_mover_grade(&focoKb, 0, -1)) {
          if (st_ime_disponivel()) campoFoco = 1;
          else if (st_voz_disponivel()) campoFoco = 2;
          else if (celb_disponivel()) campoFoco = 3;
          else if (ajustes_menu_topo()) sair = 1;
          else { /* Up at the top: the clock is not focusable */ }
        }
        break;
      case SDLK_DOWN:   focus_mover_grade(&focoKb, 0,  1); break;
      case SDLK_RETURN: case SDLK_KP_ENTER: aplicarTecla(); break;
      default: break;
    }
    return;
  }

  switch (k) {
    case SDLK_TAB: painel = 0; break;
    case SDLK_LEFT:
      // Going back from the first column of the results returns focus to the keyboard.
      if (focoRes.coluna == 0) painel = 0;
      else focus_mover(&focoRes, -1, 0);
      break;
    case SDLK_RIGHT:
      // `fastHorizontalNavigationEnabled`: the web jumps 3 at a time within the row when the preference is on. In a row of 12 cards, 4 presses instead of 12 to reach the end.
      focus_mover(&focoRes, 1, 0);
      if (ajustes_navegacao_horizontal_rapida()) {
        focus_mover(&focoRes, 1, 0);
        focus_mover(&focoRes, 1, 0);
      }
      break;
    case SDLK_UP: {
      int moveu = buVertical(-1);
      if (!moveu && sugestao && focoRes.fileira == 0 && recentesVisiveis()) {
        // From the first Populares back to the pills: the nearest in x.
        float cx = BU_RES_X + focoRes.coluna * buPasso() - scrollX[0] + buCartazW() * 0.5f;
        float melhor = 1e9f;
        int i;
        painel = 2; focoRec = 0;
        for (i = 0; i < nRecLayout; i++) {
          float d = recRect[i].x + recRect[i].w * 0.5f - cx;
          if (recLin[i] != recLin[nRecLayout - 1]) continue;
          if (d < 0) d = -d;
          if (d < melhor) { melhor = d; focoRec = i; }
        }
        recentesAjustarFoco();
      } else if (!moveu && buTecladoNativo()) { painel = 0; campoFoco = 1; }
      else if (!moveu) { if (ajustes_menu_topo()) sair = 1; }
      break;
    }
    case SDLK_DOWN: buVertical(1); break;
    case SDLK_RETURN: case SDLK_KP_ENTER: abrirResultado(); break;
    default: break;
  }
}

// --- Geometry of the right-hand entries ---------------------------------------
// Five columns at 100%; scaled text keeps enough stride for preserved artwork.
static float buPasso(void) {
  float larg = BU_DIR - BU_RES_X;
  if (buTelefone()) {
    if (buTecladoNativo()) {
      int cols = buRetrato() ? 3 : (int)((larg + 22.0f) / 270.0f);
      if (cols < 1) cols = 1;
      if (cols > 8) cols = 8;
      return (fmaxf(1.0f, larg) - (cols - 1) * 22.0f) / cols + 22.0f;
    }
    int cols = (int)((larg + 22.0f) / 182.0f);
    if (cols < 1) cols = 1;
    if (cols > 5) cols = 5;
    return (fmaxf(1.0f, larg) - (cols - 1) * 22.0f) / cols + 22.0f;
  } else {
    float passo = (larg - 4.0f * 22.0f) / 5.0f + 22.0f;
    return gfx_escala_txt() != 1.0f ? fmaxf(passo, BU_CARTAZ_W + 22.0f) : passo;
  }
}
static float buCartazW(void) {
  if (gfx_escala_txt() != 1.0f) {
    if (!buTelefone()) return BU_CARTAZ_W;
    float old = gfx_escala();
    gfx_escala_sair(1.0f);
    float w = buPasso() - 22.0f;
    if (!buTecladoNativo() && w > BU_CARTAZ_W) w = BU_CARTAZ_W;
    gfx_escala_sair(old);
    return w * gfx_poster_k();
  }
  float w = buPasso() - 22.0f;
  return buTecladoNativo() || w < BU_CARTAZ_W ? w : BU_CARTAZ_W;
}
// Casa (2026-12-14): how many posters fit side by side: the width of one line of the unified grid.
static int buGradeCols(void) {
  float larg = BU_DIR - BU_RES_X, passo = buPasso();
  int cols = passo > 1.0f ? (int)((larg + 22.0f + 0.5f) / passo) : 1;
  if (cols < 1) cols = 1;
  if (cols > BU_MAX_POR_FIL) cols = BU_MAX_POR_FIL;
  return cols;
}
// PESSOAS: avatar 64 + 14 + nome (18), vao 26 entre pessoas (o .av do mockup).
#define BU_PESS_AV     (buTecladoNativo() ? 96.0f : 64.0f)
#define BU_PESS_GAP    26.0f
#define BU_PESS_NOMEMAX 230.0f
// x (relative to the column) and width of each person, filled in by the drawing (the name's width comes from the rasterized text) and read by the scrolling.
static float pessX[BU_MAX_PESS], pessW[BU_MAX_PESS];
static float filKickH(int r) {
  if (fil[r].filtro || fil[r].grade) return 0.0f;   // Casa (2026-12-14): no header above the chips or a grid line
  if (buTelefone()) {
    int origem = !fil[r].melhor && fil[r].origem && fil[r].origem[0];
    if (origem && (buRetrato() || BU_DIR - BU_RES_X < 760.0f))
      return buTecladoNativo() ? 78.0f : 58.0f;
    if (buTecladoNativo()) return 46.0f;
  }
  return BU_KICK_H;
}
// Casa (2026-12-15): splits a result title at the last word that still fits `w`. l2 is empty when the whole
// title fits; a first word wider than `w` alone keeps everything on one cut line. Measured once per title and
// width: a small cache keeps txt_largura out of every frame.
static void buTituloDuasLinhas(TxtEstilo est, const char *t, float w, char *l1, size_t n1, char *l2, size_t n2) {
  static struct { unsigned h; float w; int est; size_t corte; } cache[256];
  unsigned h = 2166136261u;
  for (const char *q = t; *q; q++) h = (h ^ (unsigned char)*q) * 16777619u;
  int i = (int)(h % 256u);
  size_t corte = 0;
  if (cache[i].h == h && cache[i].w == w && cache[i].est == (int)est) corte = cache[i].corte;
  else {
    if ((float)txt_largura(est, t) > w) {
      char tent[200];
      for (size_t k = 0; t[k] && k < sizeof tent - 1; k++) {
        if (t[k] != ' ') continue;
        snprintf(tent, sizeof tent, "%.*s", (int)k, t);
        if ((float)txt_largura(est, tent) <= w) corte = k; else break;
      }
    }
    cache[i].h = h; cache[i].w = w; cache[i].est = (int)est; cache[i].corte = corte;
  }
  if (!corte) { snprintf(l1, n1, "%s", t); l2[0] = 0; return; }
  snprintf(l1, n1, "%.*s", (int)corte, t);
  while (t[corte] == ' ') corte++;
  snprintf(l2, n2, "%s", t + corte);
}

static float filAlt(int r) {
  // The target and the focus pill arrive 8px below the avatar on the phone.
  if (fil[r].filtro) return BU_REC_H;
  if (fil[r].pessoas) return filKickH(r) + BU_PESS_AV + (buTelefone() ? 8.0f : 0.0f);
  if (fil[r].melhor) return filKickH(r) + BU_MELHOR_H;
  return filKickH(r) + buCartazW() * 1.5f + BU_NOME_ALT;
}
static float filTopo(int r) {
  float y = sugestao ? sugDesloc : 0.0f;
  for (int i = 0; i < r; i++) y += filAlt(i) + BU_SECAO_GAP;
  return y;
}

#ifdef NV_TOUCH_UI
static float toqueBuscaMaxY(void) {
  float fim = nFil > 0 ? filTopo(nFil - 1) + filAlt(nFil - 1)
                      : recentesVisiveis() ? sugDesloc - BU_SECAO_GAP : 0.0f;
  return fmaxf(0.0f, fim - BU_RES_AREA_H);
}
static float toqueBuscaMaxX(int r) {
  int n = fil[r].n;
  float fim;
  if (n < 1 || fil[r].melhor || fil[r].filtro || fil[r].grade) return 0.0f;
  fim = fil[r].pessoas ? pessX[n - 1] + pessW[n - 1]
                      : (n - 1) * buPasso() + buCartazW();
  return fmaxf(0.0f, fim - (BU_DIR - BU_RES_X));
}
static int toqueBuscaRolar(const PonteiroRolagem *e) {
  if (!buTelefone()) { toqueBuscaLimpar(); return 0; }
  if (e->fase == PONT_ROL_INICIO) {
    if (e->x < BU_RES_X || e->x >= BU_DIR || e->y < BU_RES_Y - 20.0f ||
        e->y >= BU_RES_Y + BU_RES_AREA_H || (nFil < 1 && !recentesVisiveis())) return 0;
    toqueFileira = -1;
    if (!e->eixoY) {
      for (int r = 0; r < nFil; r++) {
        float y = BU_RES_Y + filTopo(r) - scrollY;
        if (e->y >= y && e->y < y + filAlt(r)) { toqueFileira = r; break; }
      }
      if (toqueFileira < 0) return 0;
      toqueLivreX[toqueFileira] = 1; velX[toqueFileira] = 0.0f;
    }
    toqueLivreY = 1; velY = 0.0f; scrollAlvo = scrollY;
    ctxhold_cancelar(&holdRes);
    return 1;
  }
  if (e->fase == PONT_ROL_MOVER || e->fase == PONT_ROL_INERCIA) {
    float *s, antes, maximo;
    if (e->eixoY) { s = &scrollY; maximo = toqueBuscaMaxY(); }
    else {
      if (toqueFileira < 0 || toqueFileira >= nFil) return 0;
      s = &scrollX[toqueFileira]; maximo = toqueBuscaMaxX(toqueFileira);
    }
    antes = *s; *s = anim_clamp(*s - e->delta, 0.0f, maximo);
    if (e->eixoY) scrollAlvo = scrollY;
    return fabsf(*s - antes) > 0.001f;
  }
  if (e->fase == PONT_ROL_FIM || e->fase == PONT_ROL_CANCELAR) toqueFileira = -1;
  return 1;
}
static void toqueBuscaRetomarFoco(void) {
  if (!buTelefone()) { toqueBuscaLimpar(); return; }
  if (toqueLivreY && nFil > 0) {
    float ponto = scrollY + BU_RES_AREA_H * 0.35f;
    int r = 0;
    while (r + 1 < nFil && filTopo(r) + filAlt(r) < ponto) r++;
    painel = 1; focoRes.fileira = r; focoRes.coluna = focoRes.colunaLembrada[r];
  }
  for (int r = 0; r < nFil; r++) if (toqueLivreX[r] && fil[r].n > 0) {
    float ponto = scrollX[r] + (BU_DIR - BU_RES_X) * 0.35f;
    int c = (int)(ponto / buPasso());
    if (fil[r].pessoas) { c = 0; while (c + 1 < fil[r].n && pessX[c] + pessW[c] < ponto) c++; }
    if (c >= fil[r].n) c = fil[r].n - 1;
    if (c < 0) c = 0;
    focoRes.colunaLembrada[r] = c;
    if (focoRes.fileira == r) focoRes.coluna = c;
  }
  toqueBuscaLimpar();
}
#endif

static void busca_atualizar_(float dt, Uint32 agora) {
  buInterfaceAtualizar();
  // TECLADO/VOZ DO SISTEMA (sistexto.h): o texto vem inteiro e substitui o campo.
  { char t[BU_MAX_CONSULTA * 2];
    int voz = vozBusca();
    int r;
    // FROM THE PHONE: the whole field, as if the person had typed it; with a result, focus goes to them, as with "Concluir" on the TV keyboard.
    if (celb_pegar(CELB_BUSCA, t, sizeof t)) {
      st_fechar(ST_BUSCA);
      campoDefinir(t, 1);
      memset(t, 0, sizeof t);
      refiltrarJa();
      campoFoco = 0;
      if (temResultados()) { registrarConsulta(); painel = 1; }
    }
    r = st_ler(ST_BUSCA, t, sizeof t);
    if (r == ST_PEDE_TECLADO) { campoFoco = 1; st_ime_abrir(ST_BUSCA, consulta, BU_MAX_CONSULTA - 1); }
    else if (r == ST_TEXTO || r == ST_FIM) {
      campoDefinir(t, voz || r == ST_FIM);
      // Concluir / voz entregam o texto FINAL: sem esperar o debounce.
      if (voz || r == ST_FIM) refiltrarJa(); else refiltrar();
      if (r == ST_FIM && temResultados()) { registrarConsulta(); painel = 1; campoFoco = 0; }
    } }
  // THE NETWORK RESULT ARRIVES AFTER THE KEY. refiltrar() only runs when the owner types, so without this the Cinemeta answer arrived, was stored and NEVER appeared:
  // the screen kept showing the local filter from the moment the last letter was pressed. Here the count of the current term is watched per frame, and a change
  // rebuilds the list once.
  // PEOPLE: the request to TMDB goes out when the text settles (debounce); the answer rebuilds the row. With the field empty, a catalog that arrives after opening
  // rebuilds the Populares.
  // NETWORK DEBOUNCE: has the text settled? Then the request goes out (once per word).
  if (redePend && agora - redePendDesde >= BU_ESPERA_REDE_MS) {
    redeDisparar();
  }
  // Casa (2026-12-14): fil[] keeps indices of the global catalog, and a swap of the whole catalog (cat_revisao) makes
  // every one of them point at another title. Seen on the Mi Box: searching "dune" right after choosing the profile,
  // the account's Continue watching arrived, the catalog was swapped and the best result became a series of the
  // library. Rebuild the list from the new catalog.
  // The rows kept from the previous answer (velho[]) hold old indices too: drop them.
  { static unsigned ultimaRev;
    unsigned rev = cat_revisao();
    if (rev != ultimaRev) { ultimaRev = rev; nVelho = 0; refiltrar(); } }
  { static int ultimoCat = -1;
    spotpessoa_atualizar(agora);
    if (!sugestao && spotpessoa_geracao() != gerPessoa) refiltrar();
    if (sugestao && cat_n() != ultimoCat) { ultimoCat = cat_n(); refiltrar(); } }
  { char alvo[BU_MAX_CONSULTA * 2];
    static int ultimoRemoto = -1, ultimoChegou = -1;
    normalizar(consulta, alvo, sizeof alvo);
    if (busca_codepoints(alvo) >= 2) {
      int n = desc_busca_n(consulta);
      // THE COUNT ALONE IS NOT ENOUGH: "matrix" -> "matrixs" stays at 0 items while the answer does not arrive (old rows kept on purpose) and stays 0 when it arrives EMPTY:
      // n does not change, the refilter does not run, and the "matrix" cards would stay clickable forever. Arrival is part of the key: the transition "no answer" -> "empty answer"
      // also rebuilds.
      int chegou = desc_busca_chegou(consulta);
      // Answers from several targets at the same instant become ONE refiltrar per BU_COALESCE_MS; `ultimoRemoto` only advances when it runs, so the rest is not lost
      // (it runs on the next frame after the window).
      if ((n != ultimoRemoto || chegou != ultimoChegou) && agora - ultimoRefiltro >= BU_COALESCE_MS) {
        ultimoRemoto = n; ultimoChegou = chegou; ultimoRefiltro = agora; refiltrar();
      }
    } else {
      ultimoRemoto = -1; ultimoChegou = -1;
    } }
  for (int f = 0; f <= kbFil; f++)
    for (int c = 0; c < KB_COLUNAS[f]; c++) {
      float alvo = (painel == 0 && !campoFoco && focus_indice(&focoKb, f, c)) ? 1.0f : 0.0f;
      animTecla[f][c] = anim_mola(animTecla[f][c], alvo, dt,
                                  alvo > animTecla[f][c] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
    }
  for (int r = 0; r < BU_MAX_FILEIRAS; r++)
    for (int c = 0; c < BU_MAX_POR_FIL; c++) {
      float alvo = (painel == 1 && focus_indice(&focoRes, r, c)) ? 1.0f : 0.0f;
      // Casa (2026-12-14): Gianluca asked for a more fluid focus on the results. The poster now grows 8% and gets a
      // white ring, and at the 120 ms of NV_MOLA_FOCO that read as a jump: BU_MOLA_RES settles in about 190 ms.
      animRes[r][c] = anim_mola(animRes[r][c], alvo, dt, BU_MOLA_RES);
    }
  animCampo = anim_mola(animCampo, painel == 0 ? 1.0f : 0.0f, dt, NV_MOLA_FOCO);
  if (painel != 0) campoFoco = 0;
  animFocoCampo = anim_mola(animFocoCampo, painel == 0 && campoFoco == 1 ? 1.0f : 0.0f, dt, NV_MOLA_FOCO);
  animMic = anim_mola(animMic, painel == 0 && campoFoco == 2 ? 1.0f : 0.0f, dt, NV_MOLA_FOCO);
  if (painel != 1) ctxhold_cancelar(&holdRes);
  else if (ctxhold_passo(&holdRes, agora, 1) && menuNoResultado()) ctxhold_cancelar(&holdRes);
  if (painel == 2 && okPress && !okLongo && segurar_venceu(agora, okDesde ? okDesde : 1, "busca recentes")) {
    okLongo = 1;
    recentesRemover();
  }
  if (painel != 2) { okPress = 0; okLongo = 0; }
  for (int i = 0; i < BU_REC_ITENS; i++) {
    float alvo = (painel == 2 && i == focoRec) ? 1.0f : 0.0f;
    animRec[i] = anim_mola(animRec[i], alvo, dt,
                           alvo > animRec[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }

  // Scrolls only what is needed for the focused row to fit whole in the usable area: proportional scrolling by index would hide the first row before the user had reached it.
  if (painel == 1 && nFil > 0) {
    int r = focoRes.fileira;
    float topo = filTopo(r);
    float base = topo + filAlt(r);
#ifdef NV_TOUCH_UI
    if (!buTelefone() || !toqueLivreY) {
#endif
      if (topo - scrollAlvo < 0.0f)             scrollAlvo = topo;
      if (base - scrollAlvo > BU_RES_AREA_H)    scrollAlvo = base - BU_RES_AREA_H;
#ifdef NV_TOUCH_UI
    }
#endif

    // Horizontal scrolling of the focused row, same rule as the home.
    float util = BU_DIR - BU_RES_X;
    float passo = buPasso();
    float esq = focoRes.coluna * passo;
    float dir = esq + buCartazW();
    if (fil[r].pessoas && focoRes.coluna < BU_MAX_PESS) {
      esq = pessX[focoRes.coluna]; dir = esq + pessW[focoRes.coluna];
    }
    if (fil[r].filtro && focoRes.coluna < BU_F_N) {
      esq = filtX[focoRes.coluna]; dir = esq + filtW[focoRes.coluna];
    }
    float alvoX = scrollX[r];
    if (dir - alvoX > util) alvoX = dir - util;
    if (esq - alvoX < 0.0f) alvoX = esq;
    if (alvoX < 0.0f) alvoX = 0.0f;
#ifdef NV_TOUCH_UI
    if (!buTelefone() || !toqueLivreX[r])
#endif
      scrollX[r] = anim_mola2(&velX[r], scrollX[r], alvoX, dt, NV_MOLA2_SCROLL);
  } else {
#ifdef NV_TOUCH_UI
    if (!buTelefone() || !toqueLivreY)
#endif
    scrollAlvo = 0.0f;
  }
  if (scrollAlvo < 0.0f) scrollAlvo = 0.0f;
#ifdef NV_TOUCH_UI
  if (buTelefone()) {
    for (int r = 0; r < nFil; r++)
      scrollX[r] = anim_clamp(scrollX[r], 0.0f, toqueBuscaMaxX(r));
    scrollAlvo = anim_clamp(scrollAlvo, 0.0f, toqueBuscaMaxY());
  }
  if (buTelefone() && toqueLivreY) scrollY = scrollAlvo = anim_clamp(scrollY, 0.0f, toqueBuscaMaxY());
  else
#endif
    scrollY = anim_mola2(&velY, scrollY, scrollAlvo, dt, NV_MOLA2_SCROLL);
#ifdef NV_TOUCH_UI
  if (buTelefone()) scrollY = anim_clamp(scrollY, 0.0f, toqueBuscaMaxY());
#endif
}

// --- Drawing -----------------------------------------------------------------
// Everything in the island material (ajustes_ui_*): glass or solid by the owner's choice.
// No outline anywhere: focus = a lighter surface (field, tile) or a pill in the accent (key, chip). The body text is the mockup's #F3F2EF.
#define BU_TX 243, 242, 239, 255

static void buAlvoResultado(GfxRect r, PonteiroFn focar, int a, int b) {
  if (buTelefone()) {
    float x = fmaxf(r.x, BU_RES_X), y = fmaxf(r.y, BU_RES_Y - 20.0f);
    float dir = fminf(r.x + r.w, BU_DIR);
    float base = fminf(r.y + r.h, BU_RES_Y + BU_RES_AREA_H);
    if (dir > x && base > y) ponteiro_alvo(x, y, dir - x, base - y, focar, NULL, a, b);
  } else {
    ponteiro_alvo_faixa(r.x, r.y, r.w, r.h, BU_RES_Y - 20.0f,
                        BU_RES_Y + BU_RES_AREA_H + 20.0f, focar, NULL, a, b);
  }
}

static void buCabecalho(int r, float y, float larg) {
  const char *titulo = fil[r].melhor ? i18n("Melhor resultado") : fil[r].titulo;
  if (fil[r].filtro || fil[r].grade || !titulo) return;   // Casa (2026-12-14): rows without a header
#ifdef NV_TOUCH_UI
  if (buTelefone()) {
  int origem = !fil[r].melhor && fil[r].origem && fil[r].origem[0];
  int empilhado = origem && (buRetrato() || larg < 760.0f);
  float reserva = origem && !empilhado ? fminf(360.0f, larg * 0.32f) + 16.0f : 0.0f;
  TxtLinha t = txt_linha_corta(buTecladoNativo() ? TXT_ILHA_SECAO : TXT_MINI,
                              titulo, BU_TX, fmaxf(1.0f, larg - reserva));
  txt_desenhar_alpha(t, BU_RES_X, y, 0.45f);
  if (origem) {
    char org[96];
    float x = empilhado ? BU_RES_X : BU_RES_X + fminf((float)t.w, larg - reserva) + 16.0f;
    float w = BU_DIR - x;
    snprintf(org, sizeof org, i18n("de %s"), fil[r].origem);
    if (w > 24.0f) {
      TxtLinha ts = txt_linha_corta(buTecladoNativo() ? TXT_ILHA_CORPO : TXT_ILHA_APOIO,
                                   org, BU_TX, w);
      txt_desenhar_alpha(ts, x, y + (empilhado ? (buTecladoNativo() ? 32.0f : 24.0f) : 0.0f), 0.36f);
    }
  }
  return;
  }
#endif
  {
  // Casa (2026-12-14): 19 bold instead of the 15 of Settings: "Miglior risultato" and "Persone" were hard to read from the sofa.
  float kw = ajustes_ui_kicker_grande(titulo, BU_RES_X, y - 3.0f, 1.0f);
  if (!fil[r].melhor && fil[r].origem) {
    char org[96];
    snprintf(org, sizeof org, i18n("de %s"), fil[r].origem);
    TxtLinha ts = txt_linha_corta(TXT_ILHA_APOIO, org, BU_TX, larg - kw - 16.0f);
    txt_desenhar_alpha(ts, BU_RES_X + kw + 16.0f, y, 0.36f);
  }
  }
}

static void buPilulaAcento(GfxRect r, float raioPx, float a) {
  float ar, ag, ab;
  if (a <= 0.003f) return;
  ajustes_acento(&ar, &ag, &ab);
  gfx_rect((GfxRect){ r.x - 14, r.y - 2, r.w + 28, r.h + 30 }, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f,
           ar, ag, ab, 0.32f * a);
  gfx_cor(r, raioPx / r.h, ar, ag, ab, a);
}

// Neutral of the key/chip at rest: white 7-8% on glass, #202127/#24262C on solid.
static void buNeutro(GfxRect r, float raioPx, float vidA, float a) {
  const float g = gfx_opacidade_grupo;
  gfx_opacidade_grupo = g * a;
  ajustes_ui_neutro(r, raioPx, vidA);
  gfx_opacidade_grupo = g;
}

static void buArte(GfxRect r, const char *url, float raioPx, float a) {
  float raio = raioPx / r.h;
  GLuint tex = (url && url[0]) ? tex_obter_larg(url, r.w) : 0;
  if (tex) {
    gfx_tex_aspect_atual = tex_aspecto(url);
    gfx_rect(r, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, raio, 0, 0, 0, a);
    gfx_tex_aspect_atual = 0.0f;
  } else if (url && url[0] && !tex_falhou(url))
    gfx_esqueleto(r, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
  else
    gfx_cor(r, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
}

// Field island: magnifier, text 28/500, cursor in the accent; with the system keyboard/voice (Android) the field is a focus target and the microphone/phone come in at the end.
static void desenhaCampo(Uint32 agora) {
  GfxRect c = { buX(), buTopoEsq(), BU_COL_W, BU_CAMPO_H };
  // Casa (2026-12-15): same large style with and without the system keyboard, readable from the sofa (38 px fits the 76 px field).
  TxtEstilo estilo = TXT_HEADLINE;
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  ajustes_ui_ilha(c, 38.0f, 0);
  { int temIme = st_ime_disponivel(), temVoz = st_voz_disponivel(), temCel = celb_disponivel();
    float d = c.h - 20.0f, my = c.y + 10.0f;
    float cx = c.x + c.w - 10.0f - d;
    float mx = temCel ? cx - 10.0f - d : cx;
    float fim = temVoz ? mx - 10.0f : temCel ? cx - 10.0f : c.x + c.w;
    if (temIme && animFocoCampo > 0.01f) {
      const float g = gfx_opacidade_grupo;
      gfx_opacidade_grupo = g * animFocoCampo;
      ajustes_ui_foco_linha(c, 38.0f);
      gfx_opacidade_grupo = g;
    }
    if (temIme && ponteiro_ativo())
      ponteiro_alvo(c.x, c.y, (buUmaColuna() ? fminf(fim + 4.0f, c.x + c.w) : fim + 4.0f) - c.x,
                    c.h, focarCampoPonteiro, NULL, 1, 0);
    if (temCel)
      celb_botao(CELB_BUSCA, (GfxRect){ cx, my, d, d }, painel == 0 && campoFoco == 3,
                 focarCampoPonteiro, 3, 0, 1.0f);
    if (temVoz) {
      int ouve = vozBusca();
      float k = ouve ? 1.0f : animMic;
      GfxRect m = { mx, my, d, d };
      if (ponteiro_ativo()) ponteiro_alvo(mx - 4, c.y, d + 14, c.h, focarCampoPonteiro, NULL, 2, 0);
      buNeutro(m, d * 0.5f, 0.08f, 1.0f - k);
      if (k > 0.01f) {
        if (ouve) gfx_rect((GfxRect){ mx - 12, my - 12, d + 24, d + 24 }, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f,
                           ar, ag, ab, 0.4f * st_nivel() * k);
        buPilulaAcento(m, d * 0.5f, k);
      }
      { int t = k > 0.5f ? ajustes_tinta_foco() : 220;
        gfx_icone((GfxRect){ mx + d * 0.27f, my + d * 0.27f, d * 0.46f, d * 0.46f }, "aj_mic",
                  t / 255.0f, t / 255.0f, t / 255.0f, 1.0f); }
    }
    { float ci = 0.62f + 0.30f * animCampo;
      gfx_icone((GfxRect){ c.x + BU_CAMPO_PADX, c.y + (c.h - 28.0f) * 0.5f, 28.0f, 28.0f },
                "menu_search", ci, ci, ci + 0.01f, 1.0f); }
    { float tx = c.x + BU_CAMPO_PADX + 28.0f + 16.0f;
      float maxW = fim - tx - 14.0f;
      if (buUmaColuna()) gfx_recorte(tx - 8.0f, c.y + 4.0f, fim - tx, c.h - 8.0f);
      const char *av = st_dono() == ST_BUSCA ? st_aviso() : "";
      if (nConsulta && !av[0]) {
        TxtLinha l = txt_linha_corta(estilo, consulta, BU_TX, maxW);
        txt_desenhar(l, tx, c.y + (c.h - l.h) * 0.5f);
        tx += (buUmaColuna() ? fminf((float)l.w, maxW) : (float)l.w) + 2.0f;
      } else {
        const char *ph = vozBusca() ? i18n("Ouvindo…") : av[0] ? i18n(av) : "Buscar filmes e séries";
        TxtLinha l = txt_linha_corta(estilo, ph, 255, av[0] && !vozBusca() ? 200 : 243,
                                     av[0] && !vozBusca() ? 140 : 239, 255, maxW);
        txt_desenhar_alpha(l, tx, c.y + (c.h - l.h) * 0.5f, av[0] ? 0.9f : 0.42f);
      }
      if (painel == 0 && (nConsulta > 0 || campoFoco == 1) && (agora / 500) % 2 == 0)
        gfx_cor((GfxRect){ nConsulta ? tx + 2.0f : tx - 6.0f, c.y + (c.h - 30.0f) * 0.5f, 2.0f, 30.0f }, 0.5f, ar, ag, ab, 1.0f);
      if (buUmaColuna()) gfx_sem_recorte();
    }
  }
}

// Keyboard island: keys of 62 (radius 18), the focused one on the accent pill.
static void desenhaTeclado(void) {
  if (buTecladoNativo()) return;
  char rotulo[8];
  int linhas = kbFil + 1;
  GfxRect ilha = { BU_KB_X, BU_KB_Y, BU_COL_W,
                   2.0f * BU_KB_PAD + linhas * BU_TECLA_W + (linhas - 1) * BU_TECLA_GAP };
  ajustes_ui_ilha(ilha, 32.0f, 0);
  for (int f = 0; f <= kbFil; f++) {
    for (int c = 0; c < KB_COLUNAS[f]; c++) {
      float k = animTecla[f][c];
      GfxRect t = retanguloTecla(f, c);
      ponteiro_alvo(t.x, t.y, t.w, t.h, ponteiroTecla, NULL, f, c);
      buNeutro(t, BU_TECLA_RAIO, 0.07f, 1.0f - k);
      buPilulaAcento(t, BU_TECLA_RAIO, k);
      const char *s;
      if (f < kbFil) {
        snprintf(rotulo, sizeof rotulo, "%s", kbTeclas[f * BU_KB_COLS + c]);
        s = rotulo;
      } else s = (c == 0) ? i18n("espaço") : (c == 1 ? i18n("apagar")
               : (c == 2 ? i18n("limpar") : c == 3 ? (pagSim ? "abc" : "?!#")
               : (layoutCir ? "ABC" : "\xd0\x90\xd0\x91\xd0\x92")));
      // The tone eases every frame while focus moves: tint the cached white
      // line at draw time instead of rasterizing one line per tone.
      float tom = anim_mistura(243.0f, (float)ajustes_tinta_foco(), k) / 255.0f;
      // Casa (2026-12-15): key letters 26 -> 28 px (keys stay 66 px wide).
      TxtLinha l = f < kbFil ? txt_linha(TXT_G28B, s, 255, 255, 255, 255)
                             : txt_linha_corta(TXT_AJ_SEG, s, 255, 255, 255, 255, t.w - 8.0f);
      txt_desenhar_tom(l, t.x + (t.w - l.w) * 0.5f, t.y + (t.h - l.h) * 0.5f, tom, tom, tom, 1.0f);
    }
  }
  // Remote hints, 16 px, 16 below the island (the mockup's muted text).
  { float y = ilha.y + ilha.h + 16.0f;
    const char *d1 = campoFoco == 1 ? i18n("OK   Teclado da TV")
                   : campoFoco == 2 ? i18n("OK   Falar")
                   : campoFoco == 3 ? i18n("OK   Digitar pelo celular")
                   : temResultados() ? i18n("→   Resultados")
                   : recentesVisiveis() ? i18n("→   Buscas recentes")
                   : nFil ? i18n("→   Populares")
                   : st_ime_disponivel() ? i18n("↑   Campo de busca")
                   : celb_disponivel() ? i18n("↑   Digitar pelo celular")
                   : i18n("OK   Digitar");
    const char *d2 = i18n("Voltar   Menu");
    // Casa (2026-12-15): 22 px, alpha 0.78, always cut to the column so a long translation never leaves it; the height comes from the real lines.
    TxtLinha a1 = txt_linha_corta(TXT_G22M, d1, BU_TX, BU_COL_W - 12.0f);
    TxtLinha a2 = txt_linha_corta(TXT_G22M, d2, BU_TX, BU_COL_W - 12.0f);
    txt_desenhar_alpha(a1, BU_KB_X + 12.0f, y, 0.78f);
    txt_desenhar_alpha(a2, BU_KB_X + 12.0f, y + a1.h + 6.0f, 0.78f); }
}

static void desenhaVazio(void) {
  // Casa (2026-12-13): while the add-ons are still answering say so, "nothing received" was shown from the first letter on.
  const int cerca = nConsulta >= 2 && (redePend || desc_buscando());
  const char *t1 = cerca ? "Procurando…" : nConsulta >= 2 ? "Nenhum título recebido" : "O que vamos assistir?";
  const char *t2 = nConsulta >= 2 ? "Os resultados dos addons aparecem aqui."
                             : "Digite ao menos 2 letras de um filme ou série.";
  float larg = fmaxf(1.0f, BU_DIR - BU_RES_X);
  TxtLinha l1 = buTelefone() ? txt_linha_corta(TXT_ILHA_TITULO, t1, BU_TX, larg)
                            : txt_linha(TXT_ILHA_TITULO, t1, BU_TX);
  TxtLinha l2 = buTelefone() ? txt_linha_corta(TXT_ILHA_CORPO, t2, BU_TX, larg)
                            : txt_linha(TXT_ILHA_CORPO, t2, BU_TX);
  float cx = BU_RES_X + (BU_DIR - BU_RES_X) * 0.5f;
  float y = BU_RES_Y + 220.0f;
  txt_desenhar(l1, cx - l1.w * 0.5f, y);
  txt_desenhar_alpha(l2, cx - l2.w * 0.5f, y + l1.h + 14.0f, 0.72f);
  if (nConsulta >= 2 && !cerca) {
    // Casa (2026-12-15): 22 px, alpha 0.78 (was 18 px, 0.66).
    TxtLinha ajuda = txt_linha_corta(TXT_G22M,
        "Se não aparecerem, confira a conexão ou tente outro nome.", BU_TX, larg);
    txt_desenhar_alpha(ajuda, cx - ajuda.w * 0.5f, y + l1.h + l2.h + 36.0f, 0.78f);
  }
}

// Recent searches: chips of 56 (the mockup's .chip), in lines that wrap at the edge; focus = pill in the accent; the fillet fills while OK is held.
static void desenhaRecentes(Uint32 agora, float dy) {
  int n = buscasrec_n(), i, lin = 0;
  float x = BU_RES_X, y = BU_REC_Y + dy, maxW = BU_DIR - BU_RES_X;
  const char *limpar = i18n("Limpar");
#ifdef NV_TOUCH_UI
  if (buTelefone()) {
    TxtLinha t = txt_linha_corta(TXT_MINI, i18n("Buscas recentes"), BU_TX, maxW);
    txt_desenhar_alpha(t, BU_RES_X, BU_RES_Y + dy, 0.45f);
  } else
#endif
  ajustes_ui_kicker(i18n("Buscas recentes"), BU_RES_X, BU_RES_Y + dy, 1.0f);
  nRecLayout = 0;
  for (i = 0; i <= n && i < BU_REC_ITENS; i++) {
    float f = animRec[i];
    int tinta = f > 0.5f ? ajustes_tinta_foco() : 235;
    float w;
    TxtLinha l = i < n
      // Casa (2026-12-15): chips 20 -> 24 px (TXT_ILHA_NOME), always cut to the panel width so none leaves it.
      ? txt_linha_corta(TXT_ILHA_NOME, buscasrec_termo(i), tinta, tinta, tinta, 255, maxW - 2.0f * BU_REC_PADX)
      : txt_linha_corta(TXT_ILHA_NOME, limpar, tinta, tinta, tinta, 255, maxW - 2.0f * BU_REC_PADX);
    w = (float)l.w + 2.0f * BU_REC_PADX;
    if (buTelefone()) w = fminf(w, maxW);
    if (x > BU_RES_X && x + w > BU_DIR) { x = BU_RES_X; y += BU_REC_LINHA; lin++; }
    recRect[i] = (GfxRect){ x, y, w, BU_REC_H };
    recLin[i] = lin;
    nRecLayout = i + 1;
#ifdef NV_TOUCH_UI
    if (buTelefone()) buAlvoResultado(recRect[i], ponteiroRecente, i, 0);
#endif
    buNeutro(recRect[i], 28.0f, 0.08f, 1.0f - f);
    buPilulaAcento(recRect[i], 28.0f, f);
    txt_desenhar_alpha(l, x + BU_REC_PADX, y + (BU_REC_H - l.h) * 0.5f, i < n || f > 0.5f ? 1.0f : 0.85f);
    if (painel == 2 && i == focoRec && okPress && !okLongo) {
      float p = anim_clamp((agora - okDesde) / (float)NV_HOLD_MS, 0.0f, 1.0f);
      int t = ajustes_tinta_foco();
      GfxRect barra = { x + BU_REC_PADX, y + BU_REC_H - 10.0f, (w - 2.0f * BU_REC_PADX) * p, 4.0f };
      if (barra.w > 1.0f) gfx_cor(barra, 0.5f, t / 255.0f, t / 255.0f, t / 255.0f, 0.9f);
    }
    x += w + BU_REC_GAP;
  }
  {
    // Casa (2026-12-15): hint 16 px alpha 0.42 -> 22 px alpha 0.78, always cut; sugDesloc below uses the real d.h.
    TxtLinha d = txt_linha_corta(TXT_G22M, i18n("OK   Buscar de novo      Segure OK   Remover"), BU_TX, maxW);
    txt_desenhar_alpha(d, BU_RES_X, y + BU_REC_H + 22.0f, 0.78f);
    // Where the suggestions start (relative to the top of the column, without the scrolling).
    sugDesloc = (y - dy) + BU_REC_H + 22.0f + d.h + BU_SECAO_GAP - BU_RES_Y; }
}

static void desenhaResultados(Uint32 agora) {
  float varreFoco = revela_varre(&revVarre, painel == 1
                                 ? focoRes.fileira * 64 + focoRes.coluna : -1, agora);
  int movel = 0;
  temItemFoco = 0;
#ifdef NV_TOUCH_UI
  // Mobile: drawing, gesture and targets share the same results window.
  movel = buTelefone();
  if (movel) {
    // Casa (2026-12-14): 14 px each side and above, the room of the focus ring and of the poster zoom.
    gfx_recorte(BU_RES_X - 14.0f, BU_RES_Y - 34.0f, BU_DIR - BU_RES_X + 28.0f, BU_RES_AREA_H + 34.0f);
    scrollY = anim_clamp(scrollY, 0.0f, toqueBuscaMaxY());
    scrollAlvo = anim_clamp(scrollAlvo, 0.0f, toqueBuscaMaxY());
    for (int r = 0; r < nFil; r++) scrollX[r] = anim_clamp(scrollX[r], 0.0f, toqueBuscaMaxX(r));
  }
#endif
  if (nFil == 0 && recentesVisiveis()) {
    sugDesloc = 0.0f;
    desenhaRecentes(agora, movel ? -scrollY : 0.0f);
    if (movel) gfx_sem_recorte();
    return;
  }
  nRecLayout = 0;
  if (nFil == 0) {
    desenhaVazio();
    if (movel) gfx_sem_recorte();
    return;
  }

  if (!movel)
    // Casa (2026-12-14): 34 above instead of 20: a focused poster of the line at the top grows 22 px upwards
    // and its ring takes 6 more, and they were cut.
    gfx_recorte(BU_RES_X - 30.0f, BU_RES_Y - 34.0f,
                (BU_DIR - BU_RES_X) + 60.0f, BU_RES_AREA_H + 54.0f);
  // EMPTY FIELD: the recent-search pills at the top and the Populares just below, in the same column and the same scrolling.
  if (sugestao && recentesVisiveis()) desenhaRecentes(agora, -scrollY);
  else sugDesloc = 0.0f;
  const float grupo = gfx_opacidade_grupo;
  const float larg = BU_DIR - BU_RES_X;
  int ordemFil = 0;
  for (int r = 0; r < nFil; r++) {
    float ry = BU_RES_Y + filTopo(r) - scrollY;
    if (ry > NV_TELA_H + 100.0f || ry + filAlt(r) < -100.0f) {
      filNova[r] = 0; filEntraEm[r] = 0;   // settles off screen
      continue;
    }
    if (filNova[r]) {
      filEntraEm[r] = anim_politica_reduzida ? 0u
                    : (agora ? agora : 1u) + (Uint32)(ordemFil * NV_ENTRA_FIL_MS);
      filNova[r] = 0;
    }
    if (filEntraEm[r]) ordemFil++;
    if (filEntraEm[r] && revela_onda_fim(filEntraEm[r], agora)) filEntraEm[r] = 0;
    gfx_opacidade_grupo = grupo * revela_entra(filEntraEm[r], 0.0f, agora);

    // Label of the entry: "Melhor resultado" (best result) or the catalog's name (+ origin).
    buCabecalho(r, ry + ANC(4.0f), larg);
    gfx_opacidade_grupo = grupo;
    float cy = ry + filKickH(r);

    if (fil[r].filtro) {
      // Casa (2026-12-14): FILTER CHIPS of the unified layout, the same pill as the recent searches. The chosen one is
      // the bright pill; the focus is the accent pill. Widths come from the words alone, so nothing moves while typing.
      static const char *const ROT[BU_F_N] = { "Tudo", "Filmes", "Séries", "Pessoas" };
      float x = 0.0f;
      for (int c = 0; c < BU_F_N; c++) {
        float f = animRes[r][c];
        int sel = c == filtroSel;
        int tinta = f > 0.5f ? ajustes_tinta_foco() : 235;
        TxtLinha l = txt_linha(TXT_AJ_SEG, i18n(ROT[c]), tinta, tinta, tinta, 255);
        float w = (float)l.w + 2.0f * BU_REC_PADX;
        GfxRect pil = { BU_RES_X + x - scrollX[r], cy, w, BU_REC_H };
        filtX[c] = x; filtW[c] = w;
        x += w + BU_REC_GAP;
        buAlvoResultado(pil, ponteiroResultado, r, c);
        buNeutro(pil, 28.0f, sel ? 0.24f : 0.08f, 1.0f - f);
        buPilulaAcento(pil, 28.0f, f);
        txt_desenhar_alpha(l, pil.x + BU_REC_PADX, pil.y + (BU_REC_H - l.h) * 0.5f,
                           sel || f > 0.5f ? 1.0f : 0.70f);
      }
      // The chosen kind has nothing (yet): say so under the chips, so the screen is not just four pills.
      if (nFil == 1) {
        const int cerca = redePend || desc_buscando();
        TxtLinha v = txt_linha(TXT_ILHA_CORPO, i18n(cerca ? "Procurando…" : "Nenhum título recebido"), BU_TX);
        txt_desenhar_alpha(v, BU_RES_X, cy + BU_REC_H + BU_SECAO_GAP, 0.72f);
      }
      gfx_opacidade_grupo = grupo;
      continue;
    }

    if (fil[r].pessoas) {
      // PEOPLE (mockup): round avatar of 64, name 18 to 14 beside it, gap 26.
      // The focus is the pill of a lighter surface around the group.
      float x = 0.0f;
      for (int c = 0; c < fil[r].n && c < BU_MAX_PESS; c++) {
        int q = fil[r].itens[c];
        float f = animRes[r][c];
        float entra = filEntraEm[r] ? revela_entra(filEntraEm[r], revela_onda_atraso(c, 0), agora) : 1.0f;
        // Casa (2026-12-14): the name at 24 instead of 19 (hard to read on the TV).
        TxtLinha nm = txt_linha_corta(buTecladoNativo() ? TXT_ILHA_NOME : TXT_ILHA_CORPO,
                                     pess[q].nome, BU_TX, BU_PESS_NOMEMAX);
        float w = BU_PESS_AV + 14.0f + (float)nm.w;
        float px = BU_RES_X + x - scrollX[r];
        GfxRect av = { px, cy + (1.0f - entra) * NV_ENTRA_DY, BU_PESS_AV, BU_PESS_AV };
        pessX[c] = x; pessW[c] = w;
        x += w + BU_PESS_GAP;
        if (px > BU_DIR + 30.0f || px + w < BU_RES_X - 30.0f) continue;
        buAlvoResultado((GfxRect){av.x - 12.0f, cy - 8.0f, w + 30.0f, BU_PESS_AV + 16.0f},
                        ponteiroResultado, r, c);
        gfx_opacidade_grupo = grupo * entra;
        if (f > 0.01f) {
          GfxRect pil = { av.x - 12.0f, av.y - 8.0f, w + 30.0f, BU_PESS_AV + 16.0f };
          gfx_opacidade_grupo = grupo * entra * f;
          ajustes_ui_foco_linha(pil, pil.h * 0.5f);
          gfx_anel_fora(pil, 0.5f, BU_ANEL_FOLGA, BU_ANEL_ESP, 1, 1, 1, 0.95f);
          gfx_opacidade_grupo = grupo * entra;
        }
        if (pess[q].foto[0] && !tex_falhou(pess[q].foto)) buArte(av, pess[q].foto, BU_PESS_AV * 0.5f, 1.0f);
        else {
          // No photo on TMDB: the disc with the person icon, not a hole.
          gfx_cor(av, 0.5f, 0.20f, 0.205f, 0.225f, 1.0f);
          gfx_icone((GfxRect){ av.x + av.w * 0.25f, av.y + av.h * 0.25f, av.w * 0.5f, av.h * 0.5f },
                    "aj_user-round", 0.78f, 0.79f, 0.82f, 1.0f);
        }
        txt_desenhar_alpha(nm, av.x + BU_PESS_AV + 14.0f, av.y + (BU_PESS_AV - nm.h) * 0.5f,
                           anim_mistura(0.85f, 1.0f, f));
      }
      gfx_opacidade_grupo = grupo;
      continue;
    }

    if (fil[r].melhor) {
      // THE BEST RESULT: tile of 226 (island), cover 330x186, title 40/700.
      const CatItem *ci = cat_item(fil[r].itens[0]);
      float f = animRes[r][0];
      float entra = filEntraEm[r] ? revela_entra(filEntraEm[r], 0.0f, agora) : 1.0f;
      if (!ci) continue;
      GfxRect t = { BU_RES_X, cy + (1.0f - entra) * NV_ENTRA_DY, larg, BU_MELHOR_H };
      buAlvoResultado((GfxRect){BU_RES_X, cy, larg, BU_MELHOR_H}, ponteiroResultado, r, 0);
      gfx_opacidade_grupo = grupo * entra;
      ajustes_ui_ilha(t, 26.0f, 0);
      if (f > 0.01f) {
        gfx_opacidade_grupo = grupo * entra * f;
        ajustes_ui_foco_linha(t, 26.0f);
        gfx_anel_fora(t, 26.0f / t.h, BU_ANEL_FOLGA, BU_ANEL_ESP, 1, 1, 1, 0.95f);
        gfx_opacidade_grupo = grupo * entra;
      }
      { const char *url = ci->backdrop[0] ? ci->backdrop : ci->poster;
        GfxRect art = { t.x + 20.0f, t.y + 20.0f, 330.0f * gfx_poster_k(), 186.0f * gfx_poster_k() };
        float tx, ty, bloco;
        if (!ci->backdrop[0]) art.w = art.h * 2.0f / 3.0f;
        if (buTelefone()) art.w = fminf(art.w, fmaxf(1.0f, (t.w - 68.0f) * 0.45f));
        buArte(art, posterprov_card_formato(ci->origem, ci->imdb, ci->tmdb, ci->tipo, url, ci->backdrop[0] != 0),
               14.0f, 1.0f);
        tx = art.x + art.w + 28.0f;
        { float tw = t.x + t.w - tx - 26.0f;
          TxtLinha nome = txt_linha_corta(TXT_ILHA_TITULO, ci->titulo, BU_TX, tw);
          // Casa (2026-12-14): year and genres at 24 and 19 instead of 19 and 17, and less faded.
          TxtLinha meta = txt_linha_corta(TXT_ILHA_CORPO, ci->meta, BU_TX, tw);
          TxtLinha gen = { 0, 0, 0 };
          if (ci->genero[0]) gen = txt_linha_corta(TXT_ILHA_META, ci->genero, BU_TX, tw);
          bloco = nome.h + 6.0f + (ci->meta[0] ? meta.h + 6.0f : 0.0f) + gen.h;
          ty = t.y + (t.h - bloco) * 0.5f;
          txt_desenhar(nome, tx, ty);
          ty += nome.h + 6.0f;
          if (ci->meta[0]) { txt_desenhar_alpha(meta, tx, ty, 0.75f); ty += meta.h + 6.0f; }
          if (gen.h) txt_desenhar_alpha(gen, tx, ty, 0.60f); }
        if (painel == 1 && focus_indice(&focoRes, r, 0)) {
          itemFoco.indice = fil[r].itens[0];
          itemFoco.rect   = art;
          itemFoco.arte   = ci->backdrop[0] ? ci->backdrop : ci->poster;
          itemFoco.titulo = ci->titulo;
          itemFoco.genero = ci->genero;
          itemFoco.meta   = ci->meta;
          temItemFoco = 1;
        } }
      gfx_opacidade_grupo = grupo;
      continue;
    }

    // TITLES: posters 180x270 (radius 14), name 17/400 at 10 below. The focus lifts the poster with a shadow, no outline.
    { float passo = buPasso(), cw = buCartazW(), ch = cw * 1.5f;
      int c0 = (int)(scrollX[r] / passo);
      for (int passe = 0; passe < 2; passe++)
        for (int c = 0; c < fil[r].n && c < BU_MAX_POR_FIL; c++) {
          float f = animRes[r][c];
          if ((passe == 1) != (f > 0.01f)) continue;
          const CatItem *ci = cat_item(fil[r].itens[c]);
          if (!ci) continue;
          float px = BU_RES_X + c * passo - scrollX[r];
          if (px > BU_DIR + 30.0f || px + cw < BU_RES_X - passo) continue;
          if (passe == 0 || f > 0.01f) {
            if (buTelefone()) buAlvoResultado((GfxRect){px, cy - 6.0f, cw, ch + 10.0f + BU_NOME_ALT}, ponteiroResultado, r, c);
            else {
              float ax = px < BU_RES_X - 30.0f ? BU_RES_X - 30.0f : px;
              float aw = (px + cw > BU_DIR + 30.0f ? BU_DIR + 30.0f : px + cw) - ax;
              if (aw > 0.0f) ponteiro_alvo_faixa(ax, cy - 6.0f, aw, ch + 10.0f + BU_NOME_ALT, BU_RES_Y - 20.0f,
                                                 BU_RES_Y + BU_RES_AREA_H + 20.0f, ponteiroResultado, NULL, r, c);
            }
          }
          float entra = filEntraEm[r]
                      ? revela_entra(filEntraEm[r], revela_onda_atraso(c - c0, 0), agora) : 1.0f;
          // Casa (2026-12-14): the poster grows UPWARDS and to the sides, from its bottom edge: the title under it
          // stays where it is (it used to slide with the poster) and the neighbours do not move. 8% of 270 is 22 px,
          // inside the 34 of BU_SECAO_GAP, so it never reaches the title of the line above; capped in pixels
          // because larger posters (gfx_poster_k) keep the same gap.
          float esc = 1.0f + fminf(BU_ZOOM_FOCO, 22.0f / ch) * f;
          GfxRect p = { px - cw * (esc - 1.0f) * 0.5f, cy - ch * (esc - 1.0f)
                          + (1.0f - entra) * NV_ENTRA_DY, cw * esc, ch * esc };
          float raio = 14.0f / p.h;
          gfx_opacidade_grupo = grupo * entra;
          if (f > 0.01f)
            gfx_rect((GfxRect){ p.x - 16, p.y - 4, p.w + 32, p.h + 40 }, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f,
                     0, 0, 0, 0.50f * f);
          { const char *arte = posterprov_card_addon(ci->origem, ci->imdb, ci->tmdb, ci->tipo, ci->poster);
            // Casa (07/12/2026): same rule as the home poster rows, so a Top X image with the printed rank is not squeezed into the portrait card.
            if (arte[0]) arte = artehero_poster_vertical(ci, arte, tex_aspecto(arte));
            if (!arte[0]) arte = ci->backdrop[0] ? ci->backdrop : NULL;
            GLuint tex = arte ? tex_obter_larg(arte, p.w) : 0;
            float aArte = revela_arte(&revRes[r][c], tex != 0, agora);
            if (tex) {
              if (aArte < 0.999f)
                gfx_cor(p, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, 1.0f);
              gfx_tex_aspect_atual = tex_aspecto(arte);
              if (painel == 1 && focoRes.fileira == r && focoRes.coluna == c)
                gfx_varre_atual = varreFoco;
              gfx_rect(p, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, raio, 0, 0, 0, aArte);
              gfx_varre_atual = 0.0f;
              gfx_tex_aspect_atual = 0.0f;
            } else if (arte && !tex_falhou(arte))
              gfx_esqueleto(p, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, 1.0f);
            else
              gfx_cor(p, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, 1.0f); }
          if (f > 0.01f) gfx_anel_fora(p, raio, BU_ANEL_FOLGA, BU_ANEL_ESP, 1, 1, 1, 0.95f * f);
          // Casa (2026-12-14): the title at 19 instead of 17, at a fixed place (see the zoom above).
          // Casa (2026-12-15): a title wider than the poster wraps onto a second line (cut with "…" only there).
          { TxtEstilo en = buTecladoNativo() ? TXT_ILHA_NOME : TXT_ILHA_META;
            char l1[200], l2[200];
            float ty = cy + ch + (1.0f - entra) * NV_ENTRA_DY + 10.0f, ta = anim_mistura(0.72f, 1.0f, f);
            buTituloDuasLinhas(en, ci->titulo, cw, l1, sizeof l1, l2, sizeof l2);
            TxtLinha tn = txt_linha_corta(en, l1, BU_TX, cw);
            txt_desenhar_alpha(tn, px, ty, ta);
            if (l2[0]) txt_desenhar_alpha(txt_linha_corta(en, l2, BU_TX, cw), px, ty + (float)tn.h - 2.0f, ta); }
          if (painel == 1 && focus_indice(&focoRes, r, c)) {
            itemFoco.indice = fil[r].itens[c];
            itemFoco.rect   = p;
            itemFoco.arte   = ci->backdrop[0] ? ci->backdrop : ci->poster;
            itemFoco.titulo = ci->titulo;
            itemFoco.genero = ci->genero;
            itemFoco.meta   = ci->meta;
            temItemFoco = 1;
          }
        }
    }
    gfx_opacidade_grupo = grupo;
  }
  gfx_opacidade_grupo = grupo;
  gfx_sem_recorte();
}

// Casa (2026-12-15): item 33, the dictation glow "in the Apple style" the owner asked for: while the search
// listens, a band of coloured light breathes along the bottom of the screen with the voice (st_nivel, the
// recogniser's RMS) and the words heard so far appear large above it. Fixed geometry: only heights and
// alphas move, so nothing on the page shifts. On the weakest GPUs (minimum effects) the soft glows are
// skipped by gfx and the thin light line alone carries the level.
static void desenhaOndaVoz(Uint32 agora) {
  static float ondaA, nivelS;
  static Uint32 ant;
  static const float COR[5][3] = {
    { 0.24f, 0.52f, 1.00f }, { 0.62f, 0.36f, 1.00f }, { 1.00f, 0.36f, 0.62f },
    { 1.00f, 0.62f, 0.26f }, { 0.20f, 0.84f, 0.90f } };
  float dt = ant ? (float)(agora - ant) / 1000.0f : 0.016f;
  // Only while the recogniser really listens: the permission dialog and the system voice screen have no level.
  int ouve = st_dono() == ST_BUSCA && st_estado() == ST_OUVINDO;
  ant = agora;
  if (dt > 0.1f) dt = 0.1f;
  ondaA = anim_mola(ondaA, ouve ? 1.0f : 0.0f, dt, ouve ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  { float alvo = ouve ? st_nivel() : 0.0f;
    if (alvo < 0.0f) alvo = 0.0f;
    if (alvo > 1.0f) alvo = 1.0f;
    nivelS += (alvo - nivelS) * fminf(1.0f, dt * (alvo > nivelS ? 14.0f : 5.0f)); }
  if (ondaA < 0.01f) return;
  // Casa (2026-12-15): on the TV the large words landed over the result posters, half transparent, and read
  // as a rendering glitch: dim the page while listening so the glow and the words sit on a calm background.
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0, 0, 0, 0, 0.62f * ondaA);
  { const float t = (float)(agora % 600000u) / 1000.0f, base = NV_TELA_H;
    const float lv = 0.18f + 0.82f * nivelS;
    // Light effects (weaker GPUs): three glows instead of five, half the fill.
    const int passo = gfx_efeitos_leves() ? 2 : 1;
    for (int i = 0; i < 5; i += passo) {
      float fase = t * (0.9f + 0.23f * i) + i * 1.7f;
      // Casa (2026-12-15): the owner saw each colour as its own blob with a visible edge. Wider glows that
      // overlap their neighbours by more than half, taller and fainter, so the colours melt into each other
      // and the light fades out slowly instead of ending in a contour.
      float w = NV_TELA_W * (0.52f + 0.08f * sinf(fase * 0.6f));
      float cx = NV_TELA_W * (0.10f + 0.20f * i) + 60.0f * sinf(fase * 0.5f);
      float h = 160.0f + 380.0f * lv * (0.55f + 0.45f * sinf(fase));
      GfxRect g = { cx - w * 0.5f, base - h * 0.5f, w, h };
      gfx_rect(g, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, COR[i][0], COR[i][1], COR[i][2], 0.40f * ondaA);
    }
    // The bright core line at the very bottom, its thickness following the voice.
    // Casa (2026-12-15): it was five solid segments, read on the TV as five separate bars. Now 64 thin slices
    // whose colour is interpolated (smoothstep) around the palette, which drifts slowly sideways, and whose
    // alpha fades out towards both screen edges: one continuous gradient line.
    { const int FATIAS = 64;
      const float lh = 3.0f + 5.0f * nivelS, fw = (float)NV_TELA_W / FATIAS, deriva = t * 0.08f;
      for (int k = 0; k < FATIAS; k++) {
        float u = (k + 0.5f) / FATIAS, p = fmodf(u * 4.0f + deriva * 5.0f, 5.0f);
        int a = (int)p, b = (a + 1) % 5;
        float f = p - a, borda = fminf(1.0f, fminf(u, 1.0f - u) * 6.0f);
        f = f * f * (3.0f - 2.0f * f);
        gfx_cor((GfxRect){ fw * k, base - lh, fw, lh }, 0.0f,
                COR[a][0] + (COR[b][0] - COR[a][0]) * f, COR[a][1] + (COR[b][1] - COR[a][1]) * f,
                COR[a][2] + (COR[b][2] - COR[a][2]) * f, 0.80f * ondaA * (0.35f + 0.65f * borda));
      } }
    // The words heard so far (the recogniser's partials land in the field), large and centred above the glow.
    { const char *frase = nConsulta ? consulta : i18n("Ouvindo…");
      TxtLinha l = txt_linha_corta(TXT_HEADLINE, frase, 255, 255, 255, 255, NV_TELA_W - 320.0f);
      txt_desenhar_alpha(l, (NV_TELA_W - l.w) * 0.5f, base - 250.0f - l.h * 0.5f, (nConsulta ? 1.0f : 0.6f) * ondaA); }
  }
}

static void busca_desenhar_(Uint32 agora) {
  buInterfaceAtualizar();
#ifdef NV_TOUCH_UI
  if (buTelefone()) ponteiro_rolagem(toqueBuscaRolar);
#endif
  ajustes_ui_fundo();
  // The page .fundo in the mockup (black 70% at the top, 92% at 60%): the results and the keyboard read over the artwork without competing with it.
  { GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0, 0, 0, 0, 0.45f);
    gfx_veu_css(tela, 0, 1.0f, 1.0f, 0.60f); }
  desenhaCampo(agora);
  desenhaTeclado();
  desenhaResultados(agora);
  desenhaOndaVoz(agora);   // Casa (2026-12-15): item 33, above everything else of the page
}

void busca_evento(const SDL_Event *e) { TXT_INI(); busca_evento_(e); TXT_FIM(); }
void busca_atualizar(float dt, Uint32 agora) { TXT_INI(); busca_atualizar_(dt, agora); TXT_FIM(); }
void busca_desenhar(Uint32 agora) { TXT_INI(); busca_desenhar_(agora); TXT_FIM(); }

#ifdef NV_BUSCA_TESTE
// Test hook (tests/busca_debounce.sh): sum of the items of the title rows.
int busca_teste_itens(void) {
  int i, t = 0;
  for (i = 0; i < nFil; i++) if (!filEspecial(i)) t += fil[i].n;
  return t;
}
#endif
