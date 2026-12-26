// TV guide. See guia.h for the overall design.
//
// WHERE EACH PART COMES FROM:
//   - channels and categories: the catalog of the channel addon (FrostView), read
//     in full on its own thread (the home screen only loads 12 per row, but the
//     guide needs all ~768 to group them by `genre`). Standard Stremio paging:
//     /catalog/<type>/<id>.json, then /skip=100,200,...
//   - what is on now: epg.c (XMLTV from epgshare01, 12 h cache).
//   - favorites: guia-fav-p<N>.txt, one id per line, private to the profile. It has
//     its own file because SalvoItem.id is 24 bytes and FrostView ids are ~45 bytes,
//     so they do not fit the common "saved" system.
//
//   - display mode: guia-modo-p<N>.txt in the data folder ("lista" or "cartoes").
//     Its own file for the same reason as favorites: it is a preference of THIS
//     guide, and the settings system is not mine to edit.
//   - recommended addons: <art folder>/addons-recomendados.txt, maintained by hand
//     by the owner. See the note in recLer().
//
// TWO DISPLAY MODES, one focus state only:
//   - CARDS: category rows with horizontal cards (the original).
//   - LIST: traditional guide, one line per channel, channel name column on the left
//     and a time strip on the right with program blocks in proportion to their
//     duration, a half-hour ruler on top and the "now" line in the highlight color.
//     In both modes the HERO on top (info panel + 16:9 preview) shows the focused
//     channel, see the layout block.
//   focoLin/focoCol are the same in both; switching keeps the focused channel.
//
// HOW YOU SWITCH, and why it is done this way:
//   - segmented control in the HEADER (Cards | List | Addons), reached with UP from
//     the first row. This is the primary path because it is VISIBLE: a key nobody
//     sees is a key nobody discovers.
//   - the LG yellow button as a shortcut. It was the only free colored key: BLUE
//     opens and closes the overlay, CH+/- skip sections, and on Tizen the shell
//     already uses red and green on other screens (tizen-shell.html). Scancode 488
//     is ASSUMED from the SDL_webOS.h sequence (RED..BLUE contiguous, BLUE=489
//     measured); there was no TV on this bench to confirm it. On Tizen yellow is
//     NOT passed through by the shell, so there only the header switches.
//
// CONCURRENCY: the thread writes to s* (staging); when it finishes it raises
// `pendPronto` and the draw thread copies into the published vectors. Readers never
// touch the staging area, same discipline as epg.c.
#include <ctype.h>
#include "teclach.h"
#include "horafmt.h"
#include "guia.h"
#include "idcanal.h"
#include "registro.h"
#include "guiaaddons.h"
#include "guiafiltro.h"
#include "plrui.h"
#include "badges.h"   /* marcas de resolucao no heroi */
#include "aovivo.h"
#include "fontecache.h"
#include "ajustes.h"   /* ajustes_acento: cor do anel de foco */
#include "ponteiro.h"
#include "rolagemtoque.h"
#include "telefoneui.h"
#include "epg.h"
#include "rede.h"
#include "addons.h"
#include "sync.h"        /* sync_iniciar: the cycle that brings the account to this TV */
#include "descoberta.h"  /* desc_repetir: a new addon only gets in with a new cycle */
#include "stalker.h"
#include "xtream.h"
#include "m3u.h"
#include "iptvfontes.h"
#include "iptvid.h"
#if __has_include("backupcategories.h")
#include "backupcategories.h"
#define NV_GUIA_BACKUP_CATEGORIAS 1
#endif
#include "guiacorte.h"   /* tetos e o aviso "Mostrando N de M" */
#include "livecat.h"   /* section suggested by Jev for a channel without a category */
#include "xtepg.h"     /* grade curta por canal do Xtream (#158) */
#include "dados.h"
#include "perfis.h"   /* perfis_ativo: o cache do guia e por perfil */
#include "perfisessao.h"
#include "marco.h"
#include "js.h"
#include "menu.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "segurar.h"
#include "retomamorna.h" /* Casa (2026-12-15): cacheboost_backend_quadro, the zap's held picture in the preview */
#include "idioma.h"
#include "video.h"      /* preview of the focused channel in the corner of the guide */
#include "player.h"     /* the preview is a "mini in the guide" session of the player */
#include "lembrete.h"   /* lembrete de programa futuro */
#include "guialembrete.h"
#include "streams.h"    /* Stream: preview URL coming from the thread */
#include "livetv_regras.h" /* FHD/HD/SD variants of the same channel */
#include "teclado.h"       /* a busca do guia */
#include "buscanorm.h"     /* guia_buscar_canais (Spotlight) */
#include "ltv.h"           /* modelo por fonte: arena, teto, numeracao, M3U */
#include "perfiltv.h"      /* ptv_plataforma: o teto de canais da TV */
#include <stdio.h>
#include <limits.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>


// --- layout ---------------------------------------------------------------
// SINCE 25/09/2026 THE GUIDE IS A "NOW" HERO ON TOP AND THE GRID BELOW, across the
// full width, the shape of reference guides (YouTube TV, Google TV, Samsung TV Plus,
// TiviMate). Owner's request: "increase the guide video, like the original guides".
// Before, the preview was a 320x180 rectangle in a 400 px column on the right, and
// the grid lost that whole column.
//
// At 1920x1080:
//   header     title/clock, four groups of controls, count
//   hero       y 108..558  channel info (x 80..992) + 800x450 16:9 preview
//                          flush with the right margin (x 1040..1840)
//   grid       y 580..1018 half-hour ruler + channel rows
//   help       y 1032      key bar
// The preview is on the RIGHT because the info is read first (left to right) and the
// video, which moves, needs no reading: the eye goes to it anyway. With the preview
// on the left, the program title would fall in the middle of the screen, far from
// the channel column of the grid, which is where the person is.
#define G_AREA_X   NV_MARGEM_X
#define G_AREA_W   (NV_TELA_W - 2.0f * NV_MARGEM_X)
#define G_AREA_DIR (G_AREA_X + G_AREA_W)
static int gRetrato(void) {
#ifdef NV_TOUCH_UI
  return telefoneui_ativo() && NV_TELA_W < NV_TELA_H;
#else
  return 0;
#endif
}
static float gTopoFim = 80.0f;
static void gTopoMedir(void);
static float gPreviewLargura(void);
#define G_HERO_Y   (gRetrato() ? gTopoFim + 60.0f : 204.0f)
// PREVIEW: 800x450 is 41.7% of the width, exact 16:9. The SAME numbers cut the GL
// surface (desenharHero) and position the video plane (the "mini in the guide"
// session of the player gets these numbers via guia_preview_rect). One place only,
// otherwise the cut-out and the video drift apart.
#define G_PREVIEW_W gPreviewLargura()
#define G_PREVIEW_H (G_PREVIEW_W * (9.0f / 16.0f))
#define G_PREVIEW_X (gRetrato() ? G_AREA_X + (G_AREA_W - G_PREVIEW_W) * 0.5f : NV_TELA_W - G_PREVIEW_W)
#define G_INFO_H    450.0f
#define G_PREVIEW_Y (gRetrato() ? G_HERO_Y + G_INFO_H + 24.0f : 0.0f)
#define G_PREVIEW_RAIO (gRetrato() ? 16.0f : 0.0f)          // px; becomes a fraction of the smaller side when used
// Channel info to the left of the preview, with 48 px of gap before it.
#define G_INFO_X   G_AREA_X
#define G_INFO_W   (gRetrato() ? G_AREA_W : G_PREVIEW_X - 48.0f - G_INFO_X)
// Top of the grid (ruler in list mode, first row in cards mode).
#define G_TOPO     (G_PREVIEW_Y + G_PREVIEW_H + 22.0f)
#define G_CARD_W   330.0f
#define G_CARD_H   226.0f
#define G_GAP_X     20.0f
#define G_HEAD_H    48.0f
#define G_PASSO_Y  (G_HEAD_H + G_CARD_H + 36.0f)
// Width of the categories column in "skip section" mode: the strip that rises on the
// left while this mode is armed.
#define G_CAT_W    440.0f     // gaveta de categorias
#define G_CAT_ROW   60.0f
#define G_CAT_TOPO 150.0f
#define G_CAT_BASE (NV_TELA_H - 96.0f)
// webOS may send held keys as separate KEYDOWNs with repeat=0.
// Reuse the 450 ms gap to distinguish those repeats from fresh presses.
#define G_CAT_PASSO_MS 550
#define G_REP_MS     450

// LG yellow button. ASSUMED (see the file header): SDL_webOS.h lists RED, GREEN,
// YELLOW, BLUE in sequence and BLUE is 489.
#define G_SCANCODE_YELLOW 488
#define G_SCANCODE_GREEN  487   // vermelho 486, verde 487, amarelo 488, azul 489

// --- LIST MODE layout -----------------------------------------------------------
// Time ruler at G_TOPO; the rows start 42 px below it. Channel column of 400 px:
// number (48) + logo in an 84x44 box + name in TXT_CW_TITULO (28 px). The rest,
// 1352 px, is the time strip.
#define G_L_TOPO    (G_TOPO + 42.0f)
// Row of 80 (cell of 72 + 8 gap): a 28 px title and a 23 px time fit in two lines
// with room, and FIVE visible channels remain below the hero, the number of
// reference guides with a large preview.
#define G_L_ROW      (gRetrato() ? 120.0f : 80.0f)
#define G_L_CEL      (G_L_ROW - 8.0f)
#define G_L_HEAD     44.0f     // cabecalho de categoria, discreto (22 px)
#define G_L_COL     400.0f
#define G_L_NUM_W   64.0f   // Casa (2026-12-15): column of the channel number, before the logo
#define G_L_FAIXA_X (G_AREA_X + G_L_COL + 8.0f)
#define G_L_FAIXA_W (G_AREA_DIR - G_L_FAIXA_X)
// 120 min window: at 1352 px that is 11.3 px per minute. A half hour measures 338 px,
// and a 5 min block (the smallest grid slot on free-to-air TV) still has 56 px.
#define G_L_JANELA_MIN (gRetrato() ? 60 : 120)
#define G_L_PASSO_MIN   30     // regua de meia em meia hora, como toda grade
#define G_L_DESL_MAX   180     // ate 3 h a frente com DIREITA
// Casa (2026-12-11): and back into the past, only on a channel with catch-up (tv_archive), up to
// its archive or 24 h, whichever is shorter (the EPG keeps 48 h of past programs).
#define G_L_PASSADO_MAX (24 * 60)
#define G_L_BASE    (NV_TELA_H - (gRetrato() ? 62.0f : 0.0f))
#define G_L_FADE     36.0f     // fade at the edges of the scrollable area

// --- header: mode chips, addons and preview -------------------------------------
// CHIPS, not pills: 40 px high and 22 px font, against the 48/25 from before. The
// owner (21/09): "the buttons are too big next to the rest". The header line is
// secondary navigation; what weighs on screen is the hero.
#define G_TOPO_Y     32.0f
#define G_TOPO_H     (gRetrato() ? 72.0f : 48.0f)
#define G_CHIPS_Y    (G_TOPO_Y + G_TOPO_H + 16.0f)
#define G_CHIP_PAD   20.0f
#define G_CHIP_TEXTO (gRetrato() ? TXT_V2_SEG : TXT_PG_ROTULO)
static float gPreviewLargura(void) {
  if (!gRetrato()) return 992.0f;   // 558 px high: same grid position, art reaches top/right.
  // The ruler, one category and three channels stay visible even when the translated
  // controls take up more lines. The video keeps 16:9.
  float h = G_L_BASE - (G_HERO_Y + G_INFO_H + 24.0f + 22.0f + 42.0f) - G_L_HEAD - 3.0f * G_L_ROW;
  return fminf(G_AREA_W, fmaxf(112.5f, h) * (16.0f / 9.0f));
}
// CATEGORIES is the first chip: the VISIBLE door to the categories panel, which used
// to open only by holding the arrow (nobody discovers a gesture they cannot see).
enum { G_TOPO_BUSCAR = 0, G_TOPO_CATEGORIAS, G_TOPO_CARTOES, G_TOPO_LISTA, G_TOPO_OPCOES, G_TOPO_ADDONS, G_TOPO_FILTROS, G_TOPO_DIAG,
       G_TOPO_LIMPAR, G_TOPO_PREVIEW, G_TOPO_N };
#define G_TOPO_PRIMARIOS (G_TOPO_OPCOES + 1)

#ifdef NV_TOUCH_UI
static GfxRect gTopoRects[G_TOPO_N];
/* Chips share their visual and tap rectangles. Keep the display-mode pair
   together while the remaining controls wrap inside the portrait gutters. */
static void gTopoDistribuir(const float *larguras) {
  float x = G_AREA_X, y = G_CHIPS_Y;
  for (int i = 0; i < G_TOPO_PRIMARIOS; i++) {
    float w = fminf(larguras[i], G_AREA_W * 0.5f);
    float grupo = w;
    if (i == G_TOPO_CARTOES)
      grupo += fminf(larguras[G_TOPO_LISTA], G_AREA_W * 0.5f);
    if (i != G_TOPO_LISTA && x > G_AREA_X && x + grupo > G_AREA_DIR) {
      x = G_AREA_X;
      y += G_TOPO_H + 12.0f;
    }
    gTopoRects[i] = (GfxRect){x, y, w, G_TOPO_H};
    x += w + (i == G_TOPO_CARTOES ? 0.0f : 12.0f);
  }
  gTopoFim = y + G_TOPO_H;
}
#endif

// --- painel de addons ---------------------------------------------------------
#define G_PA_W      720.0f
#define G_PA_X      (NV_TELA_W - G_PA_W)
#define G_PA_MARG    48.0f
#define G_PA_ROW     (telefoneui_ativo() ? 152.0f : 92.0f)
// Suggestions have a TWO-line description (the one-line version cut every sentence
// with "…", the owner's photo of 19/09): the row is taller.
#define G_PA_ROW_REC 118.0f
#define G_MAX_REC    12


// --- THE MODEL PER SOURCE (TV guide plan, M1/M2) ---------------------------------
//
// BEFORE: three fixed vectors of 900 GCanal of ~2.4 KB each (char[600] per field)
// and 48 categories merged by name across all sources, in A-Z order. An Xtream list
// of 16 thousand channels became 900 without warning, and the channel in the 49th
// category disappeared.
//
// NOW:
//   - GCanal holds POINTERS into a string arena (ltv.h) and its SOURCE. 30 thousand
//     channels cost ~9 MB, not 72.
//   - SOURCE (GFonteLtv) = addon (by base), Stalker, Xtream, M3U by URL. It has a
//     stable key, health, accounts, ALL its groups (even those that did not fit) and
//     its own disk cache: a source that fails does not erase the others.
//   - GROUP (GCat) belongs to the source: "Esportes" from the addon and from Xtream are
//     two groups (owner decision 2). Provider order, optional A-Z per source
//     (decision 3).
//   - CEILING per platform (ltv_teto_canais) summed over the sources. When exceeded,
//     whole groups get in, in provider order or the ones the person picked, and the
//     source is marked `cortada` so the screen can say so (never silent again).
#define G_MAX_FAV    400
// Each addon can declare SEVERAL channel catalogs in its manifest.
#define G_MAX_FONTE   24
#define G_MAX_LTV     (IPTV_MAX_CONTAS + G_MAX_FONTE + LTV_URLS_MAX)     // fontes da barra (addons + Stalker + Xtream + M3U)
#define G_PAGINA     100

typedef struct {
  const char *id, *nome, *logo, *desc;
  // WHICH ADDON THIS CHANNEL CAME FROM (addon only): the player asks the source only
  // to it. It points to the base of the source (one copy per source, not per channel).
  const char *base;
  const char *tipo;
  const char *epgId;    // tvg-id / epg_channel_id
  const char *tvgNome;  // tvg-name (M3U)
  const char *url;      // M3U: the channel URL (never in logs)
  const char *ua, *ref; // M3U: cabecalhos do canal
  unsigned long long logoId, logoNome;  // donor lookup keys; provider metadata stays intact
  int  cat;             // indice em cats[]
  int  epg;             // -1 = not resolved yet; -2 = no real grid
  int  fav;             // mirror of the file, so drawing does not scan the list
  int  numero;          // from the provider (tvg-chno, num) or the position in the source
  short fonte;          // indice em ltvF[]
  short epgMetodo;      // EPG_M_* do casamento
  unsigned char sug;    // no genre from the source nor from the heuristic: candidate for Jev's section
  const char *grupoOriginal; // fallback before suggestions; persist this in source cache
} GCanal;

typedef struct {
  const char *nome;
  short fonte;
  int   ordem;          // provider order inside the source
} GCat;

// Every group the source offered, including those that did not fit under the ceiling:
// this is the list for "Escolher grupos".
typedef struct { const char *nome; int n, nInventario; unsigned char entra; } GGrupoInfo;

typedef struct {
  char chave[LTV_CHAVE];
  char nome[64];
  int  tipo;                    // LTV_*
  const char *base;             // addon: a base (arena); "" nos outros
  int  saude;                   // LTV_SAUDE_*
  int  nCanais, nGrupos;        // retidos
  int  total;                   // o que a fonte ofereceu
  int  cortada;                 // over the ceiling: only part got in
  int  deCache;                 // a rede falhou e a lista e a do disco
  int  respondeu;               // successful fetch, including filtered-empty results
  long long atualizada;         // epoch da lista
  int  erro;                    // XT_* (Xtream) or 1 = did not respond
  int  ngi; GGrupoInfo *gi;     // malloc, names in the list arena
  // EPG (M5): canais resolvidos e com grade, por metodo
  int  epgResolvidos, epgCom, epgPor[EPG_M_MANUAL + 1];
  char urlTvg[1024];            // M3U: url-tvg from the header (never in logs)
  int  fusoS;                   // grid offset (M6), from the preferences
} GFonteLtv;

// Publicados (so o fio de desenho le).
static GCanal *canais;   static int nCanais, capCanais;
static GCat   *cats;     static int nCats, capCats;
static int    *catIni, *catN;
static GFonteLtv ltvF[G_MAX_LTV]; static int nLtvF;
static LtvArena arena;
static unsigned canaisRevisao;
// Staging (so o fio de carga escreve).
static GCanal *sCanais;  static int sNCanais, sCapCanais;
static GCat   *sCats;    static int sNCats, sCapCats;
static GFonteLtv sLtvF[G_MAX_LTV]; static int sNLtvF;
static LtvArena sArena;
static int sTeto;            // visible channel limit
// Bound the spool even when tmpfile() uses Emscripten's in-memory filesystem.
#define G_RAW_BYTES_MAX (2 * 1024 * 1024)
static size_t sCacheBytes;
#define G_PF_CANAIS_MAX 4000
// Global and per-category limits; category metadata and disk lookup stay available.
#define G_INVENTARIO_POR_CAT 64
#define G_INVENTARIO_MAX 4000
#define G_INVENTARIO_BYTES_MAX (4 * 1024 * 1024)
typedef struct { char id[GF_ID], nome[GF_NOME], cat[GF_NOME], fonte[LTV_CHAVE]; } GInventario;
static GInventario *inventario, *sInventario;
static int nInventario, sNInventario;
// Compact records use source/group indexes instead of repeating their names.
// Circular blocks retain recent controls; overflow pages refetch through the loader.
#define G_INVENTARIO_BLOCO 4096
static FILE *inventarioDisco, *sInventarioDisco;
static int inventarioCortado, sInventarioCortado;
static char fInventarioCat[GF_NOME], sInventarioCat[GF_NOME];
static int fInventarioInicio, sInventarioInicio, sInventarioVistos, sInventarioMais;

static FILE *sCache[G_MAX_LTV];
static int sCacheN[G_MAX_LTV], sCacheErro[G_MAX_LTV], sCacheCortada[G_MAX_LTV];
#define G_MAX_PENDENTES 1200  // One load's suggestion budget.
#define G_CANDIDATOS_MAX 30000 // Bounded input; visible caps apply only in selecionarSecoes().
static int sPendentes;
static size_t sTextoSubstituido;

enum { G_PARADO, G_BAIXANDO, G_PRONTO, G_FALHOU };
static int estado = G_PARADO;
static int fioVivo;
static int recarregarPend;
static GuiaCorte sCorte;       // staging: o que a carga deixou de fora
static GuiaCorte corte;        // published: what the header shows
static int sOk;                 // staging: a carga achou canal (antes de pendPronto)
static atomic_int pendPronto;   // release on the load thread, acquire on the draw thread
// Focus requested while the list is still downloading; publicar() applies it on arrival.
static char focoPend[80];

// Catalogos de canal descobertos na home (tipo "channel"/"tv").
typedef struct { char base[NV_ADDON_URL_MAX], tipo[16], id[96], nome[96]; } GFonte;
static GFonte fontes[G_MAX_FONTE]; static int nFontes, fontesOk;
static GFonte sFontes[G_MAX_FONTE]; static int sNFontes;

static void fontesLtvSoltar(GFonteLtv *f, int n) {
  int i;
  for (i = 0; i < n; i++) { free(f[i].gi); f[i].gi = NULL; f[i].ngi = 0; }
}

// --- Live TV filter: quality, categories and hidden channels ---------------------
// Per profile, default: everything shows, all versions. `fltLive` is what the screen
// edits; the load reads the COPY `sFltLive` taken in iniciarCarga, so changing the
// panel in the middle of a reload does not change the list halfway.
static GuiaFiltro fltLive, sFltLive;
static GuiaFiltroDup sDup;
static int fltPerfil = -1;
static int sFiltrados;
// Other resolutions of the same channel that "Preferir 4K" hid: they become fallback
// sources in guia_variantes. Xtream only (it has its own resolution ids).
typedef struct { const char *dono, *id, *nome; } GAlt;
#define G_ALT_MAX 8192
static GAlt *alts, *sAlts; static int nAlts, sNAlts;

static void fltGarantir(void) {
  int p = perfis_ativo();
  char nome[48], *t;
  if (p == fltPerfil) return;
  fltPerfil = p;
  t = dados_ler(guiafiltro_arquivo(p, nome, sizeof nome));
  guiafiltro_ler(&fltLive, t);
  free(t);
}
static void fltGravar(void) {
  char nome[48], *buf = malloc(sizeof fltLive + 64);
  if (!buf) return;
  if (guiafiltro_texto(&fltLive, buf, sizeof fltLive + 64))
    dados_gravar(guiafiltro_arquivo(fltPerfil, nome, sizeof nome), buf);
  free(buf);
}

// --- staging ---------------------------------------------------------------------
static void stagingZerar(void) {
  for (int i = 0; i < G_MAX_LTV; i++) {
    if (sCache[i]) fclose(sCache[i]);
    sCache[i] = NULL; sCacheN[i] = sCacheErro[i] = sCacheCortada[i] = 0;
  }
  sCacheBytes = 0;
  if (sInventarioDisco) fclose(sInventarioDisco);
  sInventarioDisco = NULL; sInventarioCortado = 0;
  sInventarioVistos = sInventarioMais = 0;
  free(sInventario); sInventario = NULL; sNInventario = 0;
  sFiltrados = 0;
  guiafiltro_dup_zerar(&sDup);
  free(sAlts); sAlts = NULL; sNAlts = 0;
  fontesLtvSoltar(sLtvF, sNLtvF);
  ltv_arena_soltar(&sArena);
  free(sCanais); sCanais = NULL; sNCanais = sCapCanais = 0;
  free(sCats); sCats = NULL; sNCats = sCapCats = 0;
  memset(sLtvF, 0, sizeof sLtvF); sNLtvF = 0;
  sPendentes = 0; sTextoSubstituido = 0;
}

static int sFonteChave(const char *ch, int tipo, const char *nome, const char *base) {
  int i;
  for (i = 0; i < sNLtvF; i++) if (!strcmp(sLtvF[i].chave, ch)) return i;
  if (sNLtvF >= G_MAX_LTV) return -1;
  i = sNLtvF++;
  memset(&sLtvF[i], 0, sizeof sLtvF[i]);
  snprintf(sLtvF[i].chave, sizeof sLtvF[i].chave, "%s", ch);
  snprintf(sLtvF[i].nome, sizeof sLtvF[i].nome, "%s", nome && nome[0] ? nome : ltv_tipo_nome(tipo));
  sLtvF[i].tipo = tipo;
  sLtvF[i].base = ltv_dup(&sArena, base ? base : "");
  sLtvF[i].saude = LTV_SAUDE_OK;
  sLtvF[i].atualizada = (long long)time(NULL);
  return i;
}
static int sFonte(int tipo, const char *ref, const char *nome, const char *base) {
  char ch[LTV_CHAVE];
  ltv_chave_fonte(tipo, ref, ch, sizeof ch);
  return sFonteChave(ch, tipo, nome, base);
}

// Group (with the count of what the source offered) in the full list of the source.
#define G_GRUPOS_MAX 4096
static int sGrupoInfo(int f, const char *nome, int somar) {
  GFonteLtv *F = &sLtvF[f];
  int i;
  for (i = F->ngi - 1; i >= 0; i--) if (!strcmp(F->gi[i].nome, nome)) break;
  if (i < 0) {
    GGrupoInfo *no;
    // Casa (2026-12-18): groups had no cap, and this lookup is linear: a VOD-style M3U with a different
    // group-title on every entry made tens of thousands of groups, quadratic here and again on the draw thread
    // (cache read at startup, filter panel). Past G_GRUPOS_MAX a new group is not listed (-1, as on a failed
    // realloc: every caller handles it); its channels still load and only the group panel misses it.
    if (F->ngi >= G_GRUPOS_MAX) {
      static char avisada[LTV_CHAVE];
      if (strcmp(avisada, F->chave)) {
        snprintf(avisada, sizeof avisada, "%s", F->chave);
        printf("[guia] fonte %s: mais de %d grupos, os outros ficam fora do painel\n", F->chave, G_GRUPOS_MAX);
      }
      return -1;
    }
    if (F->ngi % 64 == 0) {
      no = realloc(F->gi, sizeof *no * (size_t)(F->ngi + 64));
      if (!no) return -1;
      F->gi = no;
    }
    i = F->ngi++;
    F->gi[i].nome = ltv_dup(&sArena, nome);
    F->gi[i].n = F->gi[i].nInventario = 0; F->gi[i].entra = 1;
  }
  F->gi[i].n += somar;
  return i;
}

// Group kept (guide row) of source `f`. The last query is remembered: channels of the
// same group come in sequence in every measured list.
static int sCatDe(int f, const char *nome) {
  static int ult = -1;
  int i;
  if (ult >= 0 && ult < sNCats && sCats[ult].fonte == f && !strcmp(sCats[ult].nome, nome)) return ult;
  for (i = sNCats - 1; i >= 0; i--)
    if (sCats[i].fonte == f && !strcmp(sCats[i].nome, nome)) return ult = i;
  if (sNCats >= sCapCats) {
    int cap = sCapCats ? sCapCats * 2 : 128;
    GCat *no = realloc(sCats, sizeof *no * (size_t)cap);
    if (!no) return -1;
    sCats = no; sCapCats = cap;
  }
  i = sNCats++;
  sCats[i].nome = ltv_dup(&sArena, nome);
  sCats[i].fonte = (short)f;
  sCats[i].ordem = sLtvF[f].nGrupos++;
  return ult = i;
}

static int sCanalPorId(int f, const char *id) {
  int i;
  for (i = sNCanais - 1; i >= 0; i--)
    if (sCanais[i].fonte == f && !strcmp(sCanais[i].id, id)) return i;
  return -1;
}

// Store bounded candidates from JSON, M3U or cache; visible quotas apply later.
typedef struct {
  const char *id, *nome, *logo, *desc, *epgId, *tvgNome, *url, *ua, *ref, *grupo, *tipo;
  int numero;
  int sug;              // 1 = no category (livecat.h suggests one after the load)
} GCru;
static int sGruposEscolhidos(int f, const char **v, int max);
static int nomeNaLista(const char *nome, const char *const *v, int n);
static void cacheCru(int f, const char *grupo, const GCru *c);
static int sCotaCompleta(int f);
static int sCategoriaOculta(int f,const char *nome);
static void categoriasCopiar(void);
static int sCategoriasTemOcultas(void);
static int compactarStaging(void);
// A version hidden by "Prefer 4K" becomes the fallback of the channel that stayed.
static void sAltAdd(const char *dono, const char *id, const char *nome) {
  if (!xtream_e_id(id) || sNAlts >= G_ALT_MAX) return;
  if (!(sNAlts % 256)) {
    GAlt *no = realloc(sAlts, sizeof *no * (size_t)(sNAlts + 256));
    if (!no) return;
    sAlts = no;
  }
  sAlts[sNAlts].dono = dono;
  sAlts[sNAlts].id = ltv_dup(&sArena, id);
  sAlts[sNAlts].nome = ltv_dup(&sArena, nome);
  sNAlts++;
}
static int sCanalAdd(int f, const GCru *c) {
  GCanal *g;
  const char *sel[256], *original = c->grupo && c->grupo[0] ? c->grupo : "Outros";
  int cat, ns = sGruposEscolhidos(f, sel, 256);
  int resolvido = 0;
  const char *sec = c->sug && ajustes_livetv_sugerir() ? livecat_secao(c->nome, &resolvido) : NULL;
  const char *grupo = sec ? sec : original;
  int pendente = ns && c->sug && ajustes_livetv_sugerir() && !resolvido;
  if (sec && strcmp(sec, original)) {
    int gi = sGrupoInfo(f, original, 0);
    sGrupoInfo(f, sec, 1);
    if (gi >= 0 && sLtvF[f].gi[gi].n > 0) sLtvF[f].gi[gi].n--;
  }
  int gi = sGrupoInfo(f, grupo, 0);
  if (sInventarioCat[0]) {
    if (strcmp(grupo, sInventarioCat) || !c->id || !c->id[0] || !c->nome || !c->nome[0]) return 0;
    if (sInventarioVistos++ < sInventarioInicio) return 0;
    if (sNInventario == G_PF_CANAIS_MAX) { sInventarioMais = 1; return 0; }
    if (!sInventario) sInventario = calloc(G_PF_CANAIS_MAX, sizeof *sInventario);
    if (!sInventario) return 0;
    GInventario *v = &sInventario[sNInventario++];
    snprintf(v->id, sizeof v->id, "%s", c->id);
    snprintf(v->nome, sizeof v->nome, "%s", c->nome);
    snprintf(v->cat, sizeof v->cat, "%s", grupo);
    snprintf(v->fonte, sizeof v->fonte, "%s", sLtvF[f].chave);
    return 0;
  }
  if (c->id && c->id[0] && c->nome && c->nome[0] && gi >= 0 && gi <= USHRT_MAX) {
    unsigned short h[] = {(unsigned short)f, (unsigned short)gi,
      (unsigned short)(strnlen(c->id, GF_ID - 1) + 1),
      (unsigned short)(strnlen(c->nome, GF_NOME - 1) + 1)};
    char record[sizeof h + GF_ID + GF_NOME] = {0};
    size_t bytes = sizeof h + h[2] + h[3];
    memcpy(record, h, sizeof h);
    memcpy(record + sizeof h, c->id, h[2] - 1);
    memcpy(record + sizeof h + h[2], c->nome, h[3] - 1);
    if (!sInventarioDisco) sInventarioDisco = tmpfile();
    if (sInventarioDisco) {
      long pos = ftell(sInventarioDisco);
      int ok = pos >= 0;
      if (ok && bytes > G_INVENTARIO_BLOCO - pos % G_INVENTARIO_BLOCO)
        pos += G_INVENTARIO_BLOCO - pos % G_INVENTARIO_BLOCO;
      if (pos >= G_INVENTARIO_BYTES_MAX) { pos = 0; sInventarioCortado = 1; }
      if (ok) ok = fseek(sInventarioDisco, pos, SEEK_SET) == 0;
      if (ok && !(pos % G_INVENTARIO_BLOCO)) {
        char empty[G_INVENTARIO_BLOCO] = {0};
        ok = fwrite(empty, sizeof empty, 1, sInventarioDisco) == 1 &&
             fseek(sInventarioDisco, pos, SEEK_SET) == 0;
      }
      if (!ok || fwrite(record, bytes, 1, sInventarioDisco) != 1) {
        fclose(sInventarioDisco); sInventarioDisco = NULL;
      }
    }
  }
  if (sNInventario >= G_INVENTARIO_MAX && sCotaCompleta(f)) { sLtvF[f].cortada = 1; return 0; }
  if (c->id && c->id[0] && c->nome && c->nome[0] &&
      sNInventario < G_INVENTARIO_MAX &&
      (size_t)(sNInventario + G_INVENTARIO_POR_CAT) * sizeof *sInventario <= G_INVENTARIO_BYTES_MAX &&
      gi >= 0 && sLtvF[f].gi[gi].nInventario < G_INVENTARIO_POR_CAT) {
    GInventario *v = sInventario;
    if (!(sNInventario % G_INVENTARIO_POR_CAT))
      v = realloc(sInventario, sizeof *v * (size_t)(sNInventario + G_INVENTARIO_POR_CAT > G_INVENTARIO_MAX ?
                  G_INVENTARIO_MAX : sNInventario + G_INVENTARIO_POR_CAT));
    if (v) {
      sInventario = v;
      v = &sInventario[sNInventario++];
      snprintf(v->id, sizeof v->id, "%s", c->id);
      snprintf(v->nome, sizeof v->nome, "%s", c->nome);
      snprintf(v->cat, sizeof v->cat, "%s", grupo);
      snprintf(v->fonte, sizeof v->fonte, "%s", sLtvF[f].chave);
      sLtvF[f].gi[gi].nInventario++;
    }
  }
  if (!sLtvF[f].deCache &&
      (sFltLive.modo != GF_TODAS || sFltLive.nCat || sFltLive.nCan || sCategoriasTemOcultas())) cacheCru(f, original, c);
  if (ns && !pendente && !nomeNaLista(grupo, sel, ns)) return 0;
  if (sCategoriaOculta(f,grupo)) { sFiltrados++; return 0; }
  // Skip known invisible entries without spending the bounded candidate budget.
  if (guiafiltro_canal_oculto_fonte(&sFltLive, sLtvF[f].chave, c->id)) { sFiltrados++; return 0; }
  int velho = -1;
  int quem = guiafiltro_avaliar(&sFltLive, &sDup, f, grupo, c->id, c->nome, sLtvF[f].nome, &velho);
  if (quem == GF_FORA) { sFiltrados++; return 0; }
  if (quem == GF_FORA_DUP) {
    if (velho >= 0) sAltAdd(sCanais[velho].id, c->id, c->nome);
    return 0;
  }
  if (quem != GF_TROCA &&
      (sCotaCompleta(f) || sNCanais >= G_CANDIDATOS_MAX ||
       // Casa (2026-12-16): with filters or suggestions the quota above never fills, so one
       // source may take at most two thirds of the candidates and later lists still get in.
       sLtvF[f].nCanais >= G_CANDIDATOS_MAX / 3 * 2 || (pendente && sPendentes >= G_MAX_PENDENTES))) {
    sLtvF[f].cortada = 1; return 0;
  }
  // Stable rows cannot free slots later. Keep scanning for inventory and filters.
  if (quem != GF_TROCA && sFltLive.modo != GF_PREFERIR_4K && !ajustes_livetv_sugerir()) {
    // Casa (2026-12-16): counted per source. A first big provider filled the shared caps and
    // every list added after it was dropped while loading ("M3U 0" on Reddit); the fair
    // split between sources is done later in selecionarSecoes().
    int nc = 0, found = 0;
    for (int i = 0; i < sNCats; i++) {
      if (sCats[i].fonte != f) continue;
      nc++;
      if (!strcmp(sCats[i].nome, grupo)) found = 1;
    }
    if (sLtvF[f].nCanais >= sTeto ||
        (!found && nc >= GUIACORTE_MAX_CAT)) {
      sLtvF[f].cortada = 1; return 0;
    }
  }
  cat = sCatDe(f, grupo);
  if (cat < 0) return 0;
  if (sNCanais >= sCapCanais) {
    int cap = sCapCanais ? sCapCanais * 2 : 512;
    GCanal *no = realloc(sCanais, sizeof *no * (size_t)cap);
    if (!no) return 0;
    sCanais = no; sCapCanais = cap;
  }
  g = &sCanais[quem == GF_TROCA ? velho : sNCanais];
  const char *antigo = quem == GF_TROCA ? g->id : NULL;
  if (antigo) {
    sAltAdd(antigo, antigo, g->nome);
    const char *fields[] = {g->id, g->nome, g->logo, g->desc, g->epgId, g->tvgNome,
                            g->url, g->ua, g->ref, g->tipo, g->grupoOriginal};
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; i++)
      sTextoSubstituido += strlen(fields[i]) + 1;
  }
  memset(g, 0, sizeof *g);
  g->id = ltv_dup(&sArena, c->id);
  // Casa (2026-12-18): a malformed M3U can carry a 16 KB #EXTINF name, copied whole for each of 30000 candidates
  // (and twice during compaction). 255 bytes like GF_NOME, cut on a UTF-8 character boundary.
  { size_t k = c->nome ? strnlen(c->nome, 255) : 0;
    if (k == 255) while (k > 0 && ((unsigned char)c->nome[k] & 0xC0) == 0x80) k--;
    g->nome = ltv_dupn(&sArena, c->nome, k); }
  g->logo = ltv_dup(&sArena, c->logo);
  // Full descriptions belong to display slots, not the 30000-candidate scan.
  // Overflow winners retain playback metadata and may publish without a description.
  int slot = quem == GF_TROCA ? velho : sNCanais;
  g->desc = slot < sTeto ?
    ltv_dupn(&sArena, c->desc, c->desc ? strnlen(c->desc, 1024) : 0) : "";
  g->epgId = ltv_dup(&sArena, c->epgId);
  g->tvgNome = ltv_dup(&sArena, c->tvgNome);
  g->url = ltv_dup(&sArena, c->url);
  g->ua = ltv_dup(&sArena, c->ua);
  g->ref = ltv_dup(&sArena, c->ref);
  g->base = sLtvF[f].base;
  g->tipo = ltv_dup(&sArena, c->tipo);
  g->cat = cat;
  g->sug = c->sug ? 1 : 0;
  g->grupoOriginal = sec ? ltv_dup(&sArena, original) : sCats[cat].nome;
  g->epg = -1;
  g->fonte = (short)f;
  if (antigo) {
    for (int k = 0; k < sNAlts; k++) if (sAlts[k].dono == antigo) sAlts[k].dono = g->id;
  } else {
    guiafiltro_dup_registrar(&sFltLive, &sDup, f, grupo, c->nome, sLtvF[f].nome, sNCanais);
    sLtvF[f].nCanais++;
    sNCanais++; if (pendente) sPendentes++;
  }
  g->numero = c->numero > 0 ? c->numero : sLtvF[f].nCanais;
  // Replacements leave dead arena strings; reclaim them during the scan.
  if (sTextoSubstituido >= 1024 * 1024 && compactarStaging()) sTextoSubstituido = 0;
  return 1;
}

// The groups the person chose for this source (ltv_pref). 0 = no choice.
static int sGruposEscolhidos(int f, const char **v, int max) {
  LtvPref *p = ltv_pref(sLtvF[f].chave, 0);
  return p ? ltv_pref_grupos(p, v, max) : 0;
}
static int nomeNaLista(const char *nome, const char *const *v, int n) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(v[i], nome)) return 1;
  return 0;
}

static void arquivoPerfil(const char *tipo, char *nome, size_t tam) {
  int p = perfis_ativo();
  snprintf(nome, tam, "guia-%s-p%d.txt", tipo, p > 0 ? p : 1);
}

// The old files belonged to the whole device. Only the primary profile inherits that
// choice; the others do not receive another person's favorites.
static char *lerPerfil(const char *tipo) {
  char nome[48], antigo[48];
  char *t;
  arquivoPerfil(tipo, nome, sizeof nome);
  t = dados_ler(nome);
  if (!t && perfis_ativo() <= 1) {
    snprintf(antigo, sizeof antigo, "guia-%s.txt", tipo);
    t = dados_ler(antigo);
    if (t) dados_gravar(nome, t);
  }
  return t;
}

// --- favorites --------------------------------------------------------------
// STABLE ID "source:id" (M1): the same id can exist in two sources, and a favorite
// belongs to ONE of them. New file ltv-fav.txt, "key TAB id" per line. The old
// guia-fav.txt (id only) is read the first time, and each of its lines is valid for
// any source until the first published list says which source the channel is in,
// and then the new file is written with the key (favMigrar). The old one stays on
// disk for two versions (rolling back a version does not lose favorites).
typedef struct { char chave[LTV_CHAVE]; char id[80]; } GFav;
static GFav fav[G_MAX_FAV]; static int nFav, favLido, favLegado;
static int  favOrd[G_MAX_FAV];  static int nFavOrd;   // indices em canais[]

static const char *chaveDo(const GCanal *c) {
  return c->fonte >= 0 && c->fonte < nLtvF ? ltvF[c->fonte].chave : "";
}
static int favIndiceCanal(const GCanal *c) {
  int i;
  const char *ch = chaveDo(c);
  for (i = 0; i < nFav; i++)
    if (!strcmp(fav[i].id, c->id) && (!fav[i].chave[0] || !strcmp(fav[i].chave, ch))) return i;
  return -1;
}
static int favIndice(const char *id) {
  for (int i = 0; i < nFav; i++) if (!strcmp(fav[i].id, id)) return i;
  return -1;
}

static void favLerTexto(const char *t) {
  while (t && *t && nFav < G_MAX_FAV) {
    const char *fim = t + strcspn(t, "\n");
    char linha[200];
    size_t k = (size_t)(fim - t);
    if (k < sizeof linha) {
      memcpy(linha, t, k); linha[k] = 0;
      if (ltv_fav_linha(linha, fav[nFav].chave, sizeof fav[nFav].chave, fav[nFav].id, sizeof fav[nFav].id))
        nFav++;
    }
    t = *fim ? fim + 1 : fim;
  }
}
static void favLer(void) {
  char nome[48];
  arquivoPerfil("ltv-fav", nome, sizeof nome);
  char *t = dados_ler(nome);
  favLido = 1;
  if (t) { favLerTexto(t); free(t); return; }
  t = lerPerfil("fav");
  if (t) { favLerTexto(t); free(t); favLegado = nFav > 0; }
}

static void favGravar(void) {
  char buf[G_MAX_FAV * 110]; size_t n = 0;
  for (int i = 0; i < nFav && n + 110 < sizeof buf; i++)
    n += (size_t)snprintf(buf + n, sizeof buf - n, "%s\t%s\n", fav[i].chave, fav[i].id);
  buf[n] = 0;
  char nome[48];
  arquivoPerfil("ltv-fav", nome, sizeof nome);
  dados_gravar(nome, buf);
}

// MIGRATION: a favorite without a source gets the one of the first channel with that
// id. It is only written when some line changed.
static void favMigrar(void) {
  int i, j, mudou = 0;
  for (i = 0; i < nFav; i++) {
    if (fav[i].chave[0]) continue;
    for (j = 0; j < nCanais; j++)
      if (!strcmp(canais[j].id, fav[i].id)) {
        snprintf(fav[i].chave, sizeof fav[i].chave, "%s", chaveDo(&canais[j]));
        mudou = 1;
        break;
      }
  }
  if (mudou || favLegado) {
    favLegado = 0;
    favGravar();
    printf("[guia] favoritos com fonte: %d\n", nFav);
    fflush(stdout);
  }
}

static void favAplicar(void) {
  for (int i = 0; i < nCanais; i++)
    canais[i].fav = favIndiceCanal(&canais[i]) >= 0;
}

static void vistaMontar(void);
static void favAlternar(GCanal *c) {
  int i = favIndiceCanal(c);
  if (i >= 0) { memmove(&fav[i], &fav[i + 1], (size_t)(nFav - i - 1) * sizeof fav[0]); nFav--; c->fav = 0; }
  else if (nFav < G_MAX_FAV) {
    snprintf(fav[nFav].chave, sizeof fav[nFav].chave, "%s", chaveDo(c));
    snprintf(fav[nFav].id, sizeof fav[nFav].id, "%s", c->id);
    nFav++; c->fav = 1;
  }
  favGravar();
  nFavOrd = 0;
  for (i = 0; i < nCanais && nFavOrd < G_MAX_FAV; i++)
    if (canais[i].fav) favOrd[nFavOrd++] = i;
  vistaMontar();
}

// --- display mode ------------------------------------------------------------
// 1 = list, 0 = cards. Stored per profile: whoever chose list expects to reopen in
// list, otherwise the choice becomes a gesture to repeat every session.
static int modoLista, modoLido;

static void modoLer(void) {
  char *t = lerPerfil("modo");
  modoLido = 1;
  modoLista = 0;
  if (!t) return;
  modoLista = !strncmp(t, "lista", 5);
  free(t);
}

static void modoGravar(void) {
  char nome[48]; arquivoPerfil("modo", nome, sizeof nome);
  dados_gravar(nome, modoLista ? "lista\n" : "cartoes\n");
}

// --- video preview of the focused channel -------------------------------------
//
// WHAT IT IS: when focus RESTS on a channel (full-screen guide), the channel plays
// in the 800x450 hero preview. The person SEES the channel before pressing OK, and
// OK only makes the same video grow to full screen (see "video preview: it is a
// PLAYER SESSION" below; since 25/09/2026 there is no pipeline of its own).
//
// DEFAULT OFF (on in Nuviofy, see previewLer): the preview costs network and CPU on a TV that already competes for
// textures and decoding with the rest of the interface; live HLS takes ~20 s from
// "source chosen" to the first frame (see video.h). Whoever turns it on knows this.
// The channel already on air (Back from full screen) goes to the preview whether the
// preview is on or off: there is no new cost there, the flow is the same.
//
// ONLY FULL SCREEN, never in the mini guide strip: there the video is full screen
// behind the strip, and the pipeline is ONE (a single mediaId on the LS2 bus).
static int previewLigado, previewLido;
static void previewLer(void) {
  char *t = lerPerfil("preview");
  previewLido = 1;
  previewLigado = ajustes_home_nuviofy();   // Casa (2026-12-12): on by default in Nuviofy (owner's request)
  if (!t) return;
  previewLigado = (t[0] == '1');
  free(t);
}
static void previewGravar(void) {
  char nome[48]; arquivoPerfil("preview", nome, sizeof nome);
  dados_gravar(nome, previewLigado ? "1\n" : "0\n");
}

// --- what each account addon declares -----------------------------------------
// "Does this addon provide channels?" is a question only the manifest answers, and
// this guide's probe already downloads it. Keeping the answer PER BASE is what lets
// the addons panel say "provides channels" / "no channel catalog" instead of listing
// the sixteen addons of the account without distinguishing anything. -1 = the
// manifest did not respond (it is not "does not provide": it is "not known").
typedef struct { char base[NV_ADDON_URL_MAX]; int canal; } GSabe;
#define G_MAX_SABE 16
static GSabe sSabe[G_MAX_SABE]; static int sNSabe;   // do fio
static GSabe sabe[G_MAX_SABE];  static int nSabe;    // publicado

typedef struct {
  char base[NV_ADDON_URL_MAX], nome[64];
  int ativo, nCatalogos;
  AddCatCanal catalogos[ADD_CANAL_MAX];
} GAddonCarga;
static GAddonCarga *addonsCarga;
static int nAddonsCarga;
static int fonteAtual=-1;
static NvPerfilSessao cargaSessao;
static LtvUrl cargaUrls[LTV_URLS_MAX]; static int nCargaUrls;
static IptvConta cargaContas[IPTV_MAX_CONTAS]; static int nCargaContas;
static volatile int cargaCancelada;

static int cargaAtual(void) {
  return !cargaCancelada && nv_perfil_sessao_atual(cargaSessao);
}
static int cargaBaseLigada(const char *base) {
  for (int i = 0; i < nAddonsCarga; i++)
    if (!strcmp(addonsCarga[i].base, base)) return addonsCarga[i].ativo;
  return 0;
}
static char *cargaBaixar(const char *url) {
  RedeControle ctl = {0};
  if (!cargaAtual()) return NULL;
  ctl.cancelado = &cargaCancelada;
  return rede_baixar_medido_controle(url, 15, NULL, &ctl, NULL);
}

static int sabeCanal(const char *base) {   // 1, 0, ou -1 = desconhecido
  for (int i = 0; i < nSabe; i++)
    if (!strcmp(sabe[i].base, base)) return sabe[i].canal;
  return -1;
}

// Only an installed, enabled add-on may supply channels. Native IPTV sources
// have an empty base and bypass this add-on check.
static int baseLigada(const char *base) {
  for (int i = 0; i < addons_n(); i++) {
    const char *b = addons_base(i);
    if (b && b[0] && !strcmp(b, base)) return addons_ativo(i);
  }
  return 0;
}

// --- addons hidden ONLY IN THE GUIDE (#283) ---------------------------------------
// Per profile, default: all show. Hiding removes the channels of that addon from
// this screen; it stays on in the home, search and sources. Read on demand, and read
// again when the profile changes.
static GuiaAddonsOcultos ocultos;
static int ocultosPerfil = -1;

static void ocultosGarantir(void) {
  int p = perfis_ativo();
  char nome[48], *t;
  if (p == ocultosPerfil) return;
  ocultosPerfil = p;
  t = dados_ler(guiaaddons_arquivo(p, nome, sizeof nome));
  guiaaddons_ler(&ocultos, t);
  free(t);
}

static int baseOculta(const char *base) {
  ocultosGarantir();
  return guiaaddons_oculto(&ocultos, base);
}

static void ocultosGravar(void) {
  char nome[48], buf[GUIAADDONS_MAX * 2049 + 1];
  guiaaddons_texto(&ocultos, buf, sizeof buf);
  dados_gravar(guiaaddons_arquivo(ocultosPerfil, nome, sizeof nome), buf);
}

// --- recommended addons ---------------------------------------------------------
// PREMISE, written here because it decides what the screen CAN show: there is no
// public ranking of Stremio addons, no install counter, no rating. "Recommended" in
// this guide is OWNER CURATION, a file he edits by hand. That is why the section
// shows no number at all: any "1.2k installs" or star there would be invented data.
//
// Format of addons-recomendados.txt, one line per addon:
//     <name>\t<manifest url>\t<description in Portuguese>\t<description in English>
// The fourth column is optional: without it, the English screen shows the Portuguese
// one, which is better than showing nothing. Missing or empty file = the section does
// not appear.
//
// TWO COLUMNS, NOT i18n(): the description is free text, not a table key. The table
// in idioma_tab.h is for what the app says about itself; what the addon says about
// itself lives in the curated file, in both languages.
typedef struct { char nome[64]; char url[NV_ADDON_URL_MAX]; char desc[200]; char descEn[200]; } GRec;
static GRec rec[G_MAX_REC]; static int nRec;

// WHERE THE art/ FOLDER IS. This module does not receive dirArte (only main.c has it,
// and it does not publish it). The three candidates are the three REAL ways the app
// gets launched, in the order they appear in main.c and tools/mac.sh:
//   1. <SDL_GetBasePath()>/art: the package installed on the LG (SAM passes JSON in
//      argv[1], and main.c falls back to this same calculation);
//   2. relative deploy/app/art: tools/mac.sh does cd to the repo root and passes
//      that path in argv[1];
//   3. /app/art: the --preload-file of the Tizen target.
// A getter in main/app (`const char *app_dir_arte(void)`) would remove this guessing;
// see the report of the delivery.
static FILE *abrirNaArte(const char *nome) {
  char cam[700];
  FILE *f = NULL;
  char *base = SDL_GetBasePath();
  if (base) {
    snprintf(cam, sizeof cam, "%sart/%s", base, nome);
    f = fopen(cam, "r");
    SDL_free(base);
  }
  if (!f) { snprintf(cam, sizeof cam, "deploy/app/art/%s", nome); f = fopen(cam, "r"); }
  if (!f) { snprintf(cam, sizeof cam, "/app/art/%s", nome); f = fopen(cam, "r"); }
  return f;
}

// Reread every time the panel opens: the file is small and the owner edits it
// without restarting the app.
static void recLer(void) {
  char linha[NV_ADDON_URL_MAX + 512];   // nome, URL inteira (addonurl.h) e as duas descricoes
  FILE *f = abrirNaArte("addons-recomendados.txt");
  nRec = 0;
  if (!f) return;
  while (nRec < G_MAX_REC && fgets(linha, sizeof linha, f)) {
    char *a = linha, *b, *c, *fim;
    fim = a + strlen(a);
    while (fim > a && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
    if (!*a || *a == '#') continue;
    b = strchr(a, '\t'); if (!b) continue; *b++ = 0;
    c = strchr(b, '\t'); if (c) *c++ = 0;
    { char *d = c ? strchr(c, '\t') : NULL; if (d) *d++ = 0;
    if (!*a || !*b) continue;
    snprintf(rec[nRec].nome,   sizeof rec[nRec].nome,   "%s", a);
    snprintf(rec[nRec].url,    sizeof rec[nRec].url,    "%s", b);
    snprintf(rec[nRec].desc,   sizeof rec[nRec].desc,   "%s", c ? c : "");
    snprintf(rec[nRec].descEn, sizeof rec[nRec].descEn, "%s", d ? d : ""); }
    nRec++;
  }
  fclose(f);
}

// The same normalization as addons.c (nv_addon_base, addonurl.h). This is what makes
// "installed" match addons_base(i) for the URL the owner wrote in the file.
static void baseDaUrl(const char *url, char *dst, size_t tam) {
  nv_addon_base(url, dst, tam);
}

static int recInstalado(const GRec *r) {
  char base[NV_ADDON_URL_MAX];
  baseDaUrl(r->url, base, sizeof base);
  for (int i = 0; i < addons_n(); i++)
    if (!strcmp(addons_base(i), base)) return 1;
  return 0;
}


// --- lines and the VIEW (source bar, M3) ------------------------------------
// Source FILTER of the bar: -1 "All" (the default at every app opening, decision 1),
// -2 "Favorites", k = only source k. Stored in the session only.
#define G_FILTRO_TODAS (-1)
#define G_FILTRO_FAV   (-2)
static int filtro = G_FILTRO_TODAS;
static int focoLin, focoCol;           // defined again in the screen state
static char filtroChave[LTV_CHAVE];   // a fonte do filtro sobrevive a republicacao
// The visible groups (indexes into cats[]) and the ZAP ORDER of the view: CH+/-, the
// typed number and the mini guide strip move within what the screen shows.
static int *vis;  static int nVis, capVis;
static int *zapL; static int nZapL, capZapL;

#include "guia_grupos.inc"
#include "guia_categorias.inc"

static int mostraFav(void) {
  return nFavOrd > 0 && (filtro == G_FILTRO_TODAS || filtro == G_FILTRO_FAV);
}
static int nLinhas(void) { return nVis + (mostraFav() ? 1 : 0); }
static int linhaEhFav(int l) { return mostraFav() && l == 0; }
static int linhaCatDe(int l) {  // indice em cats[], -1 = favoritos
  return linhaEhFav(l) ? -1 : vis[l - (mostraFav() ? 1 : 0)];
}
static int linhaN(int l) {
  if (l < 0 || l >= nLinhas()) return 0;
  return linhaEhFav(l) ? nFavOrd : catN[linhaCatDe(l)];
}
// "Esportes · Xtream" under All when there is more than one source (decision 2: groups
// with the same name from different sources are different rows, and the screen says
// which one it is).
static const char *linhaNome(int l) {
  static char buf[200];
  int c;
  if (linhaEhFav(l)) return i18n("Favoritos");
  c = linhaCatDe(l);
  if (filtro == G_FILTRO_TODAS && nLtvF > 1 && cats[c].fonte >= 0 && cats[c].fonte < nLtvF) {
    snprintf(buf, sizeof buf, "%s  \xc2\xb7  %s", i18n(cats[c].nome), ltvF[cats[c].fonte].nome);
    return buf;
  }
  return i18n(cats[c].nome);
}
static GCanal *linhaItem(int l, int c) {
  if (c < 0 || c >= linhaN(l)) return NULL;
  if (linhaEhFav(l)) return &canais[favOrd[c]];
  return &canais[catIni[linhaCatDe(l)] + c];
}

static int vetorCabe(int **v, int *cap, int n) {
  if (n <= *cap) return 1;
  { int *no = realloc(*v, sizeof(int) * (size_t)(n + 64));
    if (!no) return 0;
    *v = no; *cap = n + 64; }
  return 1;
}

static void vistaMontar(void) {
  int i;
  if (filtro >= 0) {
    // The source of the filter by its KEY: the republication can change the index.
    for (i = 0; i < nLtvF && strcmp(ltvF[i].chave, filtroChave); i++) {}
    filtro = i < nLtvF ? i : G_FILTRO_TODAS;
  }
  categoriasGarantir();
  nFavOrd=0;
  for(i=0;i<nCanais && nFavOrd<G_MAX_FAV;i++)
    if(canais[i].fav && fonteVisivel(canais[i].fonte) && !categoriaOculta(canais[i].cat))favOrd[nFavOrd++]=i;
  nVis = 0; nZapL = 0;
  if (!vetorCabe(&vis, &capVis, nCats) || !vetorCabe(&zapL, &capZapL, nCanais)) return;
  if (filtro != G_FILTRO_FAV)
    for (i = 0; i < nCats; i++)
      if (catN[i] > 0 && fonteVisivel(cats[i].fonte) && !categoriaOculta(i) && (filtro < 0 || cats[i].fonte == filtro)) vis[nVis++] = i;
  if (filtro == G_FILTRO_FAV) for (i = 0; i < nFavOrd; i++) zapL[nZapL++] = favOrd[i];
  else
    for (i = 0; i < nCanais; i++)
      if (fonteVisivel(canais[i].fonte) && !categoriaOculta(canais[i].cat) && (filtro < 0 || canais[i].fonte == filtro)) zapL[nZapL++] = i;
}

static void filtroDefinir(int f) {
  filtro = f;
  if (f >= 0 && f < nLtvF) snprintf(filtroChave, sizeof filtroChave, "%s", ltvF[f].chave);
  vistaMontar();
}

// --- load --------------------------------------------------------------------
// Catalog types that channel addons use in the Stremio manifest: "channel" (FrostView),
// "tv" (Stremio's native live TV type) and the rare "channels"/"live"/"iptv" from list
// addons. Any new addon that declares such a catalog goes straight into the guide,
// which answers "if another channel addon comes in, it will already end up here".
static int ehCanal(const char *t) {
  static const char *tipos[] = { "channel", "tv", "channels", "live", "iptv" };
  int i;
  if (!t || !t[0]) return 0;
  for (i = 0; i < (int)(sizeof tipos / sizeof tipos[0]); i++)
    if (!strcasecmp(t, tipos[i])) return 1;
  return 0;
}

// Discovers the channel catalogs from the rows that discovery already built.
// Called on the draw thread (cat_fileira is not safe outside it).
static void descobrirFontes(void) {
  nFontes = 0;
  for (int i = 0; i < cat_n_fileiras(); i++) {
    const CatFileira *f = cat_fileira(i);
    int ja = 0;
    if (!f || !ehCanal(f->tipo) || !f->base[0] || !f->catId[0]) continue;
    for (int j = 0; j < nFontes; j++)
      if (!strcmp(fontes[j].base, f->base) && !strcmp(fontes[j].id, f->catId)) ja = 1;
    if (!ja && nFontes < G_MAX_FONTE) {
      snprintf(fontes[nFontes].base, sizeof fontes[nFontes].base, "%s", f->base);
      snprintf(fontes[nFontes].tipo, sizeof fontes[nFontes].tipo, "%s", f->tipo);
      snprintf(fontes[nFontes].id,   sizeof fontes[nFontes].id,   "%s", f->catId);
      snprintf(fontes[nFontes].nome, sizeof fontes[nFontes].nome, "%s", f->titulo);
      nFontes++;
    }
  }
  fontesOk = 1;
}

// CATEGORY BY CHANNEL NAME, when the addon sends no genre at all.
//
// Meu Futebol sends 68 channels and Pluto TV 1,523, all without `genres`; only Fenix
// classifies. Dropping everything into "Outros" (or into the catalog name) left the
// guide without a section for what people use most. The channel name carries the
// classification most of the time: "ESPN 4", "GloboNews", "Cartoon Network". A table
// of words covers the Brazilian and American channels these addons bring. It is a
// HEURISTIC and this is stated here: whatever does not match goes to the catalog name,
// never to a wrong section on a weak guess. THE ORDER OF THE TABLE MATTERS: "BandSports"
// must fall into "Esportes" before "Band" falls into "Abertos", "TNT Sports" before "TNT".
//
// The sections are idioma_tab.h keys: linhaNome passes cats[] through i18n().
static int contemSemCaixa(const char *texto, const char *chave) {
  size_t n = strlen(chave);
  for (; *texto; texto++)
    if (!strncasecmp(texto, chave, n)) return 1;
  return 0;
}
static const char *categoriaPorNome(const char *nome) {
  static const struct { const char *cat; const char *chaves[40]; } tab[] = {
    { "Esportes", { "espn", "sportv", "sport", "premiere", "combate", "dazn", "ufc",
                    "nba", "nfl", "nhl", "mlb", "tyc", "futebol", "golf", "tennis",
                    "motor", "caz", "ge tv", "bein", "fight", "wwe",
                    "racing", "olymp", "paramount+ esport", "goat", "poker", NULL } },
    { "Notícias", { "news", "cnn", "jovem pan", "bloomberg", "msnbc", "cnbc",
                    "euronews", "newsmax", "noticia", "al jazeera",
                    "weather", "tempo", NULL } },
    { "Infantil", { "cartoon", "nick", "disney", "gloob", "boomerang", "kids",
                    "baby", "junior", "tooncast", "cartoonito", "zoomoo",
                    "discovery kids", "pbs kids", NULL } },
    { "Documentários", { "discovery", "history", "nat geo", "national geo",
                    "animal planet", "curta", "investiga", "science", "smithsonian",
                    "docu", "h2", "planet", "nature", "crime", NULL } },
    { "Filmes", { "hbo", "telecine", "cine", "megapix", "tcm", "paramount", "amc",
                  "space", "star channel", "movie", "film", "cinemax", "studio universal",
                  "sony movies", "canal brasil", "syfy", "arte 1", "arte1", NULL } },
    { "Séries", { "warner", "sony", "universal", "fx", "axn", "a&e", "ae ", "series",
                  "tnt", "comedy", "fox", "cw", NULL } },
    { "Música", { "mtv", "music", "vh1", "bis", "radio", "hits", "trace",
                  "sertanejo", "pagode", "rock", "jazz", "classic", NULL } },
    { "Variedades", { "gnt", "multishow", "viva", "off", "tlc", "lifetime", "food",
                      "hgtv", "e!", "reality", "entertainment", "travel", "cooking",
                      "shopping", "bravo", "oxygen", "hallmark", "we tv", NULL } },
    { "Abertos", { "globo", "sbt", "record", "band", "redetv", "rede tv", "cultura",
                   "tv brasil", "rede vida", "futura", "gazeta", "cnt", "aparecida",
                   "cancao nova", "rede brasil", "novo tempo",
                   "abc", "nbc", "cbs", "pbs", "ion", "rede genesis", "rit", "boas novas",
                   "tv escola", "rbi", NULL } },
  };
  int i, k;
  if (!nome || !*nome) return NULL;
  for (i = 0; i < (int)(sizeof tab / sizeof tab[0]); i++)
    for (k = 0; tab[i].chaves[k]; k++)
      if (contemSemCaixa(nome, tab[i].chaves[k])) return tab[i].cat;
  return NULL;
}


// First text element of a JSON array ("genre":["X"] -> "X"). It goes through js_cadeia,
// and it is not copied raw: an addon written in Python (json.dumps) escapes every
// non-ASCII character, and "Not\u00edcias" became the category "Notu00edcias" (measured
// on 01/10/2026 with a test addon).
static int lerStrEl(const char *p, char *dst, int tam) {
  if (tam > 0) dst[0] = 0;
  return js_cadeia(p, dst, (size_t)tam);
}


static int fonteJa(const char *base, const char *id) {   // indice ou -1
  for (int i = 0; i < sNFontes; i++)
    if (!strcmp(sFontes[i].base, base) && !strcmp(sFontes[i].id, id)) return i;
  return -1;
}

// MANIFEST PROBE, on the work thread. The home builds at most CAT_FIL_MAX rows and only
// after each catalog responds. A channel catalog outside the cut (or not yet built)
// left the guide without a source, and that was exactly the "does not have the data of
// all channels". The manifest declares everything; downloading `base/manifest.json` of
// each active addon and scanning catalogs[] covers the case. It is the same pattern as
// lerManifesto in discovery, on the same kind of thread.
// How many channel addons were TRIED and did not respond in this round. Zero with the
// list empty really means "no addon declares a channel". `s` belongs to the thread,
// `falhas` is the published copy, like the rest of this screen's state.
static int sFalhas, falhas;
// THE XTREAM, SEPARATE FROM THE ADDONS (issue #112). A list from Xtream that did not
// respond added zero channels in silence: with a channel addon alongside, the guide
// filled up with the addon's channels and nobody knew the portal had failed. In record
// 1647 (Samsung) the log said "servidor nao respondeu a lista de canais" and the
// screen said "619 canais". XT_OK / XT_SEM_RESPOSTA / XT_RECUSOU from xtream.h; `s`
// belongs to the thread, the other is the published copy, like `falhas`.
static int sXtFalha, xtFalha;
// The HTTP code of the list when xtFalha == XT_HTTP (#158): 403, 429, 458...
static int sXtHttp, xtHttp;
// Casa (2026-12-14): the same for an M3U list. A list that failed left the screen saying "no channel add-on
// and no IPTV portal", which is not what happened.
enum { M3F_OK, M3F_SEM_RESPOSTA, M3F_HTTP, M3F_VAZIA };
static int sM3uFalha, m3uFalha, sM3uHttp, m3uHttp;

// Header text with the warning from the Xtream account; 0 when there is no warning.
// Uses nCanais/nCats, so it is only valid after they are declared, which is why the
// prototype here is next to the definition near the drawing.
static int xtAviso(char *sub, size_t tam);
// Ver a definicao, junto do EPG por canal (#158).
static void epgPaisesEscolher(void);

static void sondaManifestos(void) {
  int a;
  sNSabe = 0;
  for (a = 0; cargaAtual() && a < nAddonsCarga && sNFontes < G_MAX_FONTE; a++) {
    const char *base;
    char url[NV_ADDON_PEDIDO_MAX];
    char *corpo;
    const char *p, *fim;
    const GAddonCarga *ad = &addonsCarga[a];
    int ativo = ad->ativo, temCanal = 0;
    GSabe *sb = sNSabe < G_MAX_SABE ? &sSabe[sNSabe] : NULL;
    base = ad->base;
    if (!base || !base[0]) continue;
    if (sb) { snprintf(sb->base, sizeof sb->base, "%s", base); sb->canal = -1; sNSabe++; }
    // THE MANIFEST WAS ALREADY READ BY DISCOVERY, at startup and in parallel: what it
    // declares as a channel is in addons.c. Rereading it here meant one GET per addon, in
    // series, with a 15 s timeout each: most of the wait for the guide to open on an account
    // with 10-20 addons (most of them without any channel).
    // It only goes to the network when that manifest has not arrived yet.
    { const AddCatCanal *cc = ad->catalogos;
      int nc = ad->nCatalogos, k;
      if (nc >= 0) {
        if (sb) sb->canal = nc > 0;
        if (!ativo) continue;
        for (k = 0; k < nc && sNFontes < G_MAX_FONTE; k++) {
          int ja = fonteJa(base, cc[k].id);
          if (ja < 0) {
            ja = sNFontes++;
            snprintf(sFontes[ja].base, sizeof sFontes[ja].base, "%s", base);
            snprintf(sFontes[ja].tipo, sizeof sFontes[ja].tipo, "%s", cc[k].tipo);
            snprintf(sFontes[ja].id,   sizeof sFontes[ja].id,   "%s", cc[k].id);
            sFontes[ja].nome[0] = 0;
          }
          if (cc[k].nome[0]) snprintf(sFontes[ja].nome, sizeof sFontes[ja].nome, "%s", cc[k].nome);
        }
        continue;
      } }
    // A DISABLED ADDON IS ALSO READ, it just does not become a source. It costs one GET per
    // disabled addon (measured: 0 to 3 on a typical account) and it is what lets the panel
    // tell whether it is worth turning it back on for the guide.
    corpo = nv_addon_pedido_coube(ad->nome, nv_addon_url(url, sizeof url, base, "/manifest.json"),
                                  sizeof url)
            ? cargaBaixar(url) : NULL;
    if (!cargaAtual()) { free(corpo); return; }
    if (!ativo) {
      if (corpo) {
        fim = corpo + strlen(corpo);
        p = js_array(corpo, fim, "catalogs");
        while (p) {
          const char *f = js_fim(p);
          char tipo[16] = "";
          js_texto(p, f, "type", tipo, sizeof tipo);
          if (ehCanal(tipo)) { temCanal = 1; break; }
          p = js_prox(f);
        }
        if (sb) sb->canal = temCanal;
        free(corpo);
      }
      continue;
    }
    // A MANIFEST THAT DOES NOT RESPOND IS NOT "ADDON WITHOUT CHANNELS". The probe used to
    // skip silently, and so the empty screen blamed the person's account ("install a channel
    // addon") precisely when the addon WAS installed and its server was the one that was
    // down. That is what happened with FrostView returning 408 and Minha TV not answering the
    // catalog: the guide said "instale um addon de canais", which was already there. Counting the failure
    // is what lets us say the truth three lines below.
    if (!corpo) { sFalhas++; continue; }
    fim = corpo + strlen(corpo);
    p = js_array(corpo, fim, "catalogs");
    while (p && sNFontes < G_MAX_FONTE) {
      const char *f = js_fim(p);
      char tipo[16] = "", id[96] = "", nome[96] = "";
      int ja;
      js_texto(p, f, "type", tipo, sizeof tipo);
      js_texto(p, f, "id", id, sizeof id);
      js_texto(p, f, "name", nome, sizeof nome);
      if (ehCanal(tipo)) temCanal = 1;
      if (ehCanal(tipo) && id[0]) {
        ja = fonteJa(base, id);
        if (ja < 0) {
          ja = sNFontes++;
          snprintf(sFontes[ja].base, sizeof sFontes[ja].base, "%s", base);
          snprintf(sFontes[ja].tipo, sizeof sFontes[ja].tipo, "%s", tipo);
          snprintf(sFontes[ja].id,   sizeof sFontes[ja].id,   "%s", id);
          sFontes[ja].nome[0] = 0;
        }
        // The clean name of the manifest wins; the row title carries a type suffix. When both
        // exist, the one from the manifest is kept.
        if (nome[0]) snprintf(sFontes[ja].nome, sizeof sFontes[ja].nome, "%s", nome);
      }
      p = js_prox(f);
    }
    if (sb) sb->canal = temCanal;
    free(corpo);
  }
}


// One catalog page of the addon for source `fl`. Returns how many METAS the page brought,
// not how many were added: a source can repeat channels from another, and counting only
// the new ones would end the page one round early.
// `novos` includes cached resolutions skipped by selection, so reloads can
// reach later candidates. Identical consecutive pages stop providers ignoring skip.
static int lerPagina(const GFonte *f, int fl, int skip, int *novos) {
  static unsigned long ultimaPagina;
  char url[NV_ADDON_PEDIDO_MAX];
  char *corpo;
  const char *p, *sel[256];
  int n = 0, w, nsel = sGruposEscolhidos(fl, sel, 256);
  if (skip > 0)
    w = nv_addon_url(url, sizeof url, f->base, "/catalog/%s/%s/skip=%d.json",
                     f->tipo, f->id, skip);
  else
    w = nv_addon_url(url, sizeof url, f->base, "/catalog/%s/%s.json", f->tipo, f->id);
  *novos = 0;
  // A cut request is not sent (addonurl.h); the log carries the catalog name.
  if (!nv_addon_pedido_coube(f->nome, w, sizeof url)) return 0;
  if (!cargaAtual() || !cargaBaseLigada(f->base)) return 0;
  corpo = cargaBaixar(url);
  if (!corpo || !cargaAtual()) { free(corpo); return 0; }
  unsigned long pagina = ltv_hash(corpo);
  if (skip > 0 && pagina == ultimaPagina) { free(corpo); return 0; }
  ultimaPagina = pagina;
  p = js_array(corpo, NULL, "metas");
  while (p) {
    const char *fim = js_fim(p);
    char id[80], idLongo[IDCANAL_LONGO_MAX + 1], nome[200], logo[600], desc[600], gen[64] = "", mtipo[16] = "";
    int temId = js_texto(p, fim, "id", idLongo, sizeof idLongo);
    n++;
    if (temId && idcanal_curto(idLongo, id, sizeof id) &&
        js_texto(p, fim, "name", nome, sizeof nome) && sCanalPorId(fl, id) < 0) {
      GCru c;
      int semCat;
      // The catalog declares itself as channels, but a meta that calls itself a movie or
      // series does not get in: this protects the guide from a badly declared catalog.
      if (js_texto(p, fim, "type", mtipo, sizeof mtipo) &&
          mtipo[0] && !ehCanal(mtipo)) { p = js_prox(fim); continue; }
      logo[0] = desc[0] = 0;
      if (!js_texto(p, fim, "poster", logo, sizeof logo))
        js_texto(p, fim, "logo", logo, sizeof logo);
      js_texto(p, fim, "description", desc, sizeof desc);
      { const char *g = js_array(p, fim, "genre");
        if (!g) g = js_array(p, fim, "genres");
        lerStrEl(g, gen, sizeof gen); }
      // NO GENRE: first the channel name (categoriaPorNome), then the name of the catalog it
      // came from ("Meu Futebol"). "Outros" is kept only for a catalog with no name.
      if (!gen[0]) {
        const char *h = categoriaPorNome(nome);
        if (h) snprintf(gen, sizeof gen, "%s", h);
      }
      semCat = !gen[0];
      if (!gen[0]) snprintf(gen, sizeof gen, "%s", f->nome[0] ? f->nome : "Outros");
      memset(&c, 0, sizeof c);
      c.id = id; c.nome = nome; c.logo = logo; c.desc = desc; c.grupo = gen;
      c.tipo = mtipo[0] ? mtipo : f->tipo;
      c.epgId = c.tvgNome = c.url = c.ua = c.ref = "";
      c.sug = semCat;
      sLtvF[fl].total++;
      { int gi = sGrupoInfo(fl, gen, 1);
        if (nsel && !(semCat && ajustes_livetv_sugerir()) && !nomeNaLista(gen, sel, nsel)) { if (gi >= 0) sLtvF[fl].gi[gi].entra = 0; }
        else if (sCanalAdd(fl, &c)) (*novos)++;
        else {
          int resolvido = 0;
          if (semCat && ajustes_livetv_sugerir()) livecat_secao(nome, &resolvido);
          // Cached negatives must not hide candidates on later pages after reload.
          if (resolvido) (*novos)++;
        } }
    }
    p = js_prox(fim);
  }
  free(corpo);
  return n;
}

// With no filter rules, later pages cannot change a full final visible list.
// Count eligible rows without applying caps or discarding staging candidates.
// Casa (2026-12-16): the quota of one source (f), not of the whole guide, so a full first
// source no longer stops the next ones from being read at all.
static int sCotaCompleta(int f) {
  int nc = 0, n = 0, visiveis[GUIACORTE_MAX_CAT];
  if (sInventarioCat[0]) return sInventarioMais;
  if (sFltLive.modo != GF_TODAS || sFltLive.nCat || sFltLive.nCan || sPendentes || sCategoriasTemOcultas()) return 0;
  if (f >= 0 && sLtvF[f].nCanais < sTeto) return 0;   // cannot be full yet: skip the scan
  for (int i = 0; i < sNCanais; i++) {
    const GCanal *g = &sCanais[i];
    int j;
    if (g->fonte != f) continue;
    // Suggestions can still move a channel into or out of an admitted row.
    if (g->sug && ajustes_livetv_sugerir()) return 0;
    for (j = 0; j < nc && visiveis[j] != g->cat; j++) {}
    if (j == nc) {
      if (nc == GUIACORTE_MAX_CAT) continue;
      visiveis[nc++] = g->cat;
    }
    if (++n >= sTeto) return 1;
  }
  return 0;
}
static int carregarCatalogo(const GFonte *f, int fl) {
  int ok = 0;
  // Casa (2026-12-18): page cap. An addon that ignores skip and alternates pages (A, B, A, B) passed the
  // "same page as before" check and kept the load thread on the network for good; 500 pages is well above
  // G_CANDIDATOS_MAX.
  for (int skip = 0; cargaAtual() && !sCotaCompleta(fl) && skip < 500 * G_PAGINA; skip += G_PAGINA) {
    int novos = 0, n = lerPagina(f, fl, skip, &novos);
    if (n <= 0) break;
    ok = 1;
    sLtvF[fl].respondeu = 1;
    if (n < G_PAGINA) break;
  }
  if (sNCanais >= G_CANDIDATOS_MAX || sPendentes >= G_MAX_PENDENTES || sCotaCompleta(fl))
    sLtvF[fl].cortada = 1;
  return ok;
}

// --- Stalker, Xtream e M3U para o staging ---------------------------------------
static int stCanal(const StalkerCanal *st, void *u) {
  int fl = *(int *)u;
  GCru c = {0};
  if (!cargaAtual()) return 0;
  const char *g = st->categoria[0] ? st->categoria : categoriaPorNome(st->nome);
  int semCat = !g;
  if (!g) g = "Outros";
  sGrupoInfo(fl, g, 1);
  sLtvF[fl].total++;
  if (sCanalPorId(fl, st->id) >= 0) return 1;
  c.id = st->id; c.nome = st->nome; c.logo = st->logo; c.grupo = g;
  c.desc = c.epgId = c.tvgNome = c.url = c.ua = c.ref = "";
  c.sug = semCat;
  sCanalAdd(fl, &c);
  return 1;
}
static int stalkerCarregar(const IptvConta *conta) {
  char chave[LTV_CHAVE]; contaChave(conta, chave, sizeof chave);
  int fl = sFonteChave(chave, LTV_STALKER, conta->nome, "");
  if (fl < 0) return 0;
  int n = stalker_fonte_canais_cb(conta->id, stCanal, &fl, cargaSessao);
  sLtvF[fl].respondeu = n > 0;
  return n;
}

typedef struct {
  int fl, nsel;
  const char *sel[256];
  int *giDe;            // ordem do painel -> indice em gi
  int nOrd;
} XtCtx;
static void xtCat(const char *nome, int ordem, int n, void *u) {
  XtCtx *x = u;
  if (ordem >= x->nOrd) {
    int *no = realloc(x->giDe, sizeof(int) * (size_t)(ordem + 64));
    if (!no) return;
    // Casa (2026-12-18): new places start at -1 (no group); after a failed realloc they were read uninitialized.
    for (int k = x->nOrd; k < ordem + 64; k++) no[k] = -1;
    x->giDe = no; x->nOrd = ordem + 64;
  }
  x->giDe[ordem] = sGrupoInfo(x->fl, nome, n);
  sLtvF[x->fl].total += n;
}
static int xtCanal(const XtreamItem *it, void *u) {
  XtCtx *x = u;
  GFonteLtv *F = &sLtvF[x->fl];
  int gi;
  GCru c;
  // Casa (2026-12-18): stop on cancel like stCanal and the M3U feed; the parser went on over the whole list.
  if (!cargaAtual()) return 0;
  gi = it->catOrdem >= 0 && it->catOrdem < x->nOrd ? x->giDe[it->catOrdem] : -1;

  memset(&c, 0, sizeof c);
  c.id = it->id; c.nome = it->nome; c.logo = it->logo; c.epgId = it->epgId;
  c.grupo = it->semCategoria ? categoriaPorNome(it->nome) : it->categoria;
  c.sug = !c.grupo || !c.grupo[0];
  // Infer and count before filtering: the selector includes omitted channels too.
  if (it->semCategoria && !c.sug &&
      (gi < 0 || strcmp(c.grupo, F->gi[gi].nome))) {
    int inferred = sGrupoInfo(x->fl, c.grupo, 1);
    if (inferred >= 0) {
      if (gi >= 0 && F->gi[gi].n > 0) F->gi[gi].n--;
      gi = inferred;
    }
  }
  c.numero = it->num;
  c.desc = c.tvgNome = c.url = c.ua = c.ref = "";
  sCanalAdd(x->fl, &c);
  return 1;
}
static int xtreamCarregar(const IptvConta *conta) {
  char chave[LTV_CHAVE]; contaChave(conta, chave, sizeof chave);
  XtCtx x;
  int total = 0;
  memset(&x, 0, sizeof x);
  x.fl = sFonteChave(chave, LTV_XTREAM, conta->nome, "");
  if (x.fl < 0) return 0;
  x.nsel = sGruposEscolhidos(x.fl, x.sel, 256);
  xtream_fonte_canais_cb(conta->id, xtCat, xtCanal, &x, &total, cargaSessao);
  sXtFalha = xtream_fonte_estado(conta->id, &sXtHttp);
  sLtvF[x.fl].erro = sXtFalha;
  sLtvF[x.fl].respondeu = sXtFalha == XT_OK;
  free(x.giDe);
  return sLtvF[x.fl].nCanais;
}

// M3U BY URL (M9), streamed: the list of 20 thousand channels never exists whole.
// Groups in the order they appear; past the ceiling, the rest counts but does not get in.
typedef struct {
  int fl, nsel; const char *sel[256];
  int nIdDup, conta; unsigned contaId; const char *origem;
  int *indice; unsigned capIndice;
} M3uCtx;
static uint64_t m3uHash(uint64_t h,const char *s) {
  for(const unsigned char *p=(const unsigned char*)s;*p;p++)h=(h^*p)*UINT64_C(1099511628211);
  return h;
}
// Casa (2026-12-11): same rule as hashUrl in m3u_parse.c (the two ids must match): the URL
// counts only up to '?' or '#', where rotating tokens live.
static uint64_t m3uHashUrl(uint64_t h,const char *s) {
  for(const unsigned char *p=(const unsigned char*)s;*p&&*p!='?'&&*p!='#';p++)h=(h^*p)*UINT64_C(1099511628211);
  return h;
}
static int m3uCanal(const LtvM3uCanal *m, void *u) {
  M3uCtx *x = u;
  char id[80], chave[300];
  const char *g = m->grupo && m->grupo[0] ? m->grupo : categoriaPorNome(m->nome);
  int semCat = !g, gi;
  GCru c;
  if (!g) g = "Outros";
  gi = sGrupoInfo(x->fl, g, 1);
  sLtvF[x->fl].total++;
  if (x->nsel && !(semCat && ajustes_livetv_sugerir()) && !nomeNaLista(g, x->sel, x->nsel)) { if (gi >= 0) sLtvF[x->fl].gi[gi].entra = 0; return 1; }
  // STABLE ID without the URL (which can carry a token that changes, and credentials):
  // tvg-id, name and group. An exact repeat is the same channel listed twice.
  snprintf(chave, sizeof chave, "%s|%s|%s", m->tvgId, m->nome, g);
  unsigned slot=0;
  if(x->conta) {
    uint64_t h=m3uHash(UINT64_C(14695981039346656037),x->origem);
    h=m->tvgId[0]?m3uHash(h,m->tvgId):m3uHashUrl(h,m->url);h=m3uHash(h,m->nome);h=m3uHash(h,m->grupo);
    char original[32];snprintf(original,sizeof original,"nvm3u:%016" PRIx64,h);
    iptvid_montar("nvm3u:",x->contaId,original,id,sizeof id);
    slot=(unsigned)h&(x->capIndice-1);
    while(x->indice[slot] && strcmp(sCanais[x->indice[slot]-1].id,id))slot=(slot+1)&(x->capIndice-1);
    if(x->indice[slot] && strcmp(sCanais[x->indice[slot]-1].url,m->url)) {
      h=m3uHash(h,m->url);/* Casa (2026-12-11): full URL, as in m3u_parse.c */snprintf(original,sizeof original,"nvm3u:%016" PRIx64,h);
      iptvid_montar("nvm3u:",x->contaId,original,id,sizeof id);
      slot=(unsigned)h&(x->capIndice-1);
      while(x->indice[slot] && strcmp(sCanais[x->indice[slot]-1].id,id))slot=(slot+1)&(x->capIndice-1);
    }
    if(x->indice[slot])return 1;
  } else snprintf(id, sizeof id, "m3u:%s:%08lx", sLtvF[x->fl].chave, ltv_hash(chave));
  memset(&c, 0, sizeof c);
  c.id = id; c.nome = m->nome; c.logo = m->logo; c.epgId = m->tvgId; c.tvgNome = m->tvgNome;
  c.url = m->url; c.ua = m->ua; c.ref = m->referer; c.grupo = g; c.numero = m->chno;
  c.desc = "";
  c.sug = semCat;
  int antes=sNCanais;
  if(sCanalAdd(x->fl, &c) && x->conta && sNCanais>antes)x->indice[slot]=antes+1;
  return 1;
}
// Casa (2026-12-16): also keeps the first bytes of the answer, so an empty list can be diagnosed
// without ever logging the playlist address or credentials (see m3uCabecaTipo).
typedef struct { LtvM3u *p; char cabeca[200]; int nc; } M3uFluxo;
static int alimentarM3u(const char *d, size_t n, void *u) {
  M3uFluxo *f = u;
  if (f->nc < (int)sizeof f->cabeca - 1) {
    size_t k = n < sizeof f->cabeca - 1 - (size_t)f->nc ? n : sizeof f->cabeca - 1 - (size_t)f->nc;
    memcpy(f->cabeca + f->nc, d, k); f->nc += (int)k; f->cabeca[f->nc] = 0;
  }
  return cargaAtual() && ltv_m3u_alimentar(f->p, d, n);
}
// Casa (2026-12-16): only the kind of answer goes to the log, never its bytes: a relative path or
// an Xtream JSON answer would carry the user name and password in the clear.
static const char *m3uCabecaTipo(const M3uFluxo *f) {
  int i = 0;
  if (f->nc >= 3 && (unsigned char)f->cabeca[0] == 0xEF && (unsigned char)f->cabeca[1] == 0xBB) i = 3;
  while (i < f->nc && isspace((unsigned char)f->cabeca[i])) i++;
  if (i >= f->nc) return "vazia";
  if (f->cabeca[i] == '<') return "html";
  if (f->cabeca[i] == '{' || f->cabeca[i] == '[') return "json";
  if (!strncasecmp(f->cabeca + i, "#EXTM3U", 7)) return "m3u sem canais";
  if (f->cabeca[i] == '#') return "m3u sem cabecalho";
  return "texto";
}
// VLC User-Agent, same string as m3u.c (UA_VLC): some panels only serve players.
static const char *const sUaVlcGuia[] = { "User-Agent: VLC/3.0.20 LibVLC/3.0.20", NULL };
static int m3uCarregar(const LtvUrl *u, const char *chave, const char *epgUrl) {
  static LtvM3u p;     // ~35 KB: outside the stack of the thread
  M3uCtx x;
  int st = 0, ok;
  long long bytes = 0;
  memset(&x, 0, sizeof x);
  x.fl = chave ? sFonteChave(chave, LTV_M3U, u->nome, "") : sFonte(LTV_M3U, u->url, u->nome, "");
  if (x.fl < 0) return 0;
  x.nsel = sGruposEscolhidos(x.fl, x.sel, 256);
  x.conta=chave && fonteConta(&sLtvF[x.fl],&x.contaId);x.origem=u->url;
  if(x.conta) {
    x.capIndice=1;while(x.capIndice<(unsigned)G_CANDIDATOS_MAX*2+1)x.capIndice*=2;
    x.indice=calloc(x.capIndice,sizeof *x.indice);if(!x.indice)return 0;
  }
  static M3uFluxo fl;   // static for the same reason as p (and one load at a time)
  int tentativa;
  time_t t0;
  // Casa (2026-12-16): the list is asked for once with the default client and, if it was refused
  // (401/403/404/406 or no answer) or came back with no channel, once more as VLC, as m3u.c already
  // does for the Settings list. Nothing was added when p.nCanais is 0, so only the parser restarts.
  for (tentativa = 0; tentativa < 2; tentativa++) {
    memset(&fl, 0, sizeof fl); fl.p = &p;
    st = 0; bytes = 0; t0 = time(NULL);
    ltv_m3u_iniciar(&p, m3uCanal, &x);
    ok = rede_baixar_fluxo(u->url, 120, tentativa ? sUaVlcGuia : NULL, alimentarM3u, &fl, 200LL << 20, &st, &bytes);
    ltv_m3u_fim(&p);
    if (p.nCanais || !cargaAtual()) break;
    if (tentativa == 0 && ok) continue;
    // No answer at all: retry only a quick failure, not a 120 s timeout on a dead host.
    if (tentativa == 0 && st == 0 && time(NULL) - t0 < 20) continue;
    // 404 included: a Reddit user's list answered 404 to the guide while other forks load it.
    if (tentativa == 0 && (st == 401 || st == 403 || st == 404 || st == 406)) continue;
    break;
  }
  free(x.indice);
  snprintf(sLtvF[x.fl].urlTvg, sizeof sLtvF[x.fl].urlTvg, "%s", epgUrl && epgUrl[0] ? epgUrl : p.urlTvg);
  // The source key and the size; never the URL.
  printf("[ltv] m3u %s: %s, %lld KB, %d canais na lista, %d retidos%s\n", sLtvF[x.fl].chave,
         ok ? "ok" : "falhou", bytes / 1024, p.nCanais, sLtvF[x.fl].nCanais,
         p.urlTvg[0] ? ", com url-tvg" : "");
  if (!ok && st) printf("[ltv] m3u %s: HTTP %d\n", sLtvF[x.fl].chave, st);
  if (!p.nCanais && cargaAtual()) {
    printf("[ltv] m3u %s: lista vazia, HTTP %d, %lld bytes, resposta %s\n", sLtvF[x.fl].chave, st, bytes,
           m3uCabecaTipo(&fl));
  }
  fflush(stdout);
  sLtvF[x.fl].respondeu = ok;
  if (!ok && !sLtvF[x.fl].nCanais) sLtvF[x.fl].erro = 1;
  if (cargaAtual() && !p.nCanais) {
    sM3uFalha = ok ? M3F_VAZIA : st >= 400 ? M3F_HTTP : M3F_SEM_RESPOSTA;
    sM3uHttp = st;
  }
  return sLtvF[x.fl].nCanais;
}

// --- CACHE PER SOURCE ON DISK (M1) -----------------------------------------------
//
// WHY: the guide only existed after ONE full round through the network. The last list
// of each source is kept on disk and is what the screen shows RIGHT AWAY; the network
// round keeps going in the background. PER SOURCE (and not one single file): a source
// that fails today shows its own list from yesterday, without erasing or holding back
// the others.
//
// ltv-<key>-p<profile>.bin with the strings as length+bytes (no raw struct: a build that
// changes GCanal reads the same file), and ltv-indice-p<profile>.txt with the keys in
// bar order.
#define GC_MAGIA  0x324c564eu   /* "NVL2" */
#define GC_VERSAO 3u
static int cacheLido;          // ja tentou ler nesta sessao
static unsigned long assinaturaPublicada;

static void cacheNomeFonte(const char *chave, char *d, size_t n) {
  int p = perfis_ativo();
  if (p <= 0) snprintf(d, n, "ltv-%s.bin", chave);
  else        snprintf(d, n, "ltv-%s-p%d.bin", chave, p);
}
static void cacheNomeIndice(char *d, size_t n) {
  int p = perfis_ativo();
  if (p <= 0) snprintf(d, n, "ltv-indice.txt");
  else        snprintf(d, n, "ltv-indice-p%d.txt", p);
}

static int cStr(FILE *f, const char *s) {
  size_t k = s ? strlen(s) : 0;
  unsigned short m = (unsigned short)(k > 65535 ? 65535 : k);
  return fwrite(&m, 2, 1, f) == 1 && (!m || fwrite(s, 1, m, f) == m);
}
static int cInt(FILE *f, long long v) { return fwrite(&v, sizeof v, 1, f) == 1; }

static int cacheGrupoComparar(const void *a, const void *b) {
  return strcmp(((const GGrupoInfo *)a)->nome, ((const GGrupoInfo *)b)->nome);
}

static void cacheCru(int f, const char *grupo, const GCru *c) {
  if (sCacheErro[f]) return;
  size_t bytes = 2 * sizeof(long long) + 11 * sizeof(unsigned short);
  const char *fields[] = {grupo, c->id, c->nome, c->logo, c->desc, c->epgId,
                         c->tvgNome, c->url, c->ua, c->ref, c->tipo};
  for (size_t i = 0; i < sizeof fields / sizeof fields[0]; i++) {
    size_t n = fields[i] ? strlen(fields[i]) : 0;
    bytes += n > 65535 ? 65535 : n;
  }
  if (bytes > G_RAW_BYTES_MAX - sCacheBytes) {
    sCacheCortada[f] = sLtvF[f].cortada = 1;
    return;
  }
  if (!sCache[f]) sCache[f] = tmpfile();
  FILE *fp = sCache[f];
  if (!fp || !(cStr(fp, grupo) && cInt(fp, c->numero) && cStr(fp, c->id) &&
      cStr(fp, c->nome) && cStr(fp, c->logo) && cStr(fp, c->desc) &&
      cStr(fp, c->epgId) && cStr(fp, c->tvgNome) && cStr(fp, c->url) &&
      cStr(fp, c->ua) && cStr(fp, c->ref) && cStr(fp, c->tipo) && cInt(fp, c->sug))) {
    sCacheErro[f] = 1;
    return;
  }
  sCacheN[f]++;
  sCacheBytes += bytes;
}

// Casa (2026-12-15): on the Mi Box the first open of the TV guide froze the screen ("[quadro] pior=3122ms",
// then 1.4 s after a first fix) right before "[guia] cache gravado": every .tmp, its close, the rename and
// the index were written on the draw thread. Now the draw thread only serialises into memory
// (open_memstream) and, for a raw Xtream copy, hands over the staging tmpfile; one detached thread writes
// every file, renames, then writes the index. One save at a time: while one runs, the next does the same
// disk work inline under another .tmp name, so two writers never share a file.
typedef struct { char *buf; size_t n; FILE *src; char tmp[620], caminho[600]; } GravaFonte;
typedef struct { GravaFonte f[G_MAX_LTV]; int n; char nome[48]; char *indice; } GravaCache;
#ifndef __EMSCRIPTEN__
static int gravaCacheOcupada;
#endif

static int gravaFonteDisco(GravaFonte *g) {
  int ok = 0;
  FILE *fp;
#ifdef __EMSCRIPTEN__
  dados_fs_travar();
#endif
  fp = fopen(g->tmp, "wb");
  if (fp) {
    ok = fwrite(g->buf, 1, g->n, fp) == g->n;
    if (ok && g->src) {
      char b[16384]; size_t k;
      if (fflush(g->src) != 0) ok = 0;
      rewind(g->src);
      while (ok && (k = fread(b, 1, sizeof b, g->src)) > 0) ok = fwrite(b, 1, k, fp) == k;
      if (ferror(g->src)) ok = 0;
    }
    ok = (fclose(fp) == 0) && ok;
    if (!ok || rename(g->tmp, g->caminho) != 0) { remove(g->tmp); ok = 0; }
  }
#ifdef __EMSCRIPTEN__
  dados_fs_liberar();
  dados_marcar_sujo(0);
#endif
  if (g->src) { fclose(g->src); g->src = NULL; }
  free(g->buf); g->buf = NULL;
  return ok;
}

static void gravaCacheDisco(GravaCache *gc, int fio) {
  int i, falhas = 0;
  Uint32 t0 = SDL_GetTicks();
  for (i = 0; i < gc->n; i++) if (!gravaFonteDisco(&gc->f[i])) falhas++;
  dados_gravar(gc->nome, gc->indice);
  printf("[guia] cache em disco%s: %d fonte(s), %d falha(s), %u ms\n", fio ? " (segundo plano)" : "",
         gc->n, falhas, (unsigned)(SDL_GetTicks() - t0));
  fflush(stdout);
  free(gc->indice);
  free(gc);
}

#ifndef __EMSCRIPTEN__
static void *fioGravaCache(void *arg) {
  gravaCacheDisco(arg, 1);
  __atomic_store_n(&gravaCacheOcupada, 0, __ATOMIC_RELEASE);
  return NULL;
}
#endif

// Serialises source f into g (memory only). Returns 0 when there is nothing to write.
static int cacheFonteGravar(int f, GravaFonte *g, const char *sufixo) {
  char nome[64];
  const GFonteLtv *F = &ltvF[f];
  FILE *fp;
  GGrupoInfo *originais = NULL;
  int ok, i;
  // A truncated raw prefix may omit admitted channels; save the displayed list instead.
  int raw = sCache[f] != NULL && !sCacheCortada[f];
  memset(g, 0, sizeof *g);
  if (sCacheErro[f]) return 0;
  cacheNomeFonte(F->chave, nome, sizeof nome);
  if (!dados_caminho(g->caminho, sizeof g->caminho, nome)) return 0;
  snprintf(g->tmp, sizeof g->tmp, "%s%s", g->caminho, sufixo);
  fp = open_memstream(&g->buf, &g->n);
  if (!fp) return 0;
  ok = cInt(fp, GC_MAGIA) && cInt(fp, GC_VERSAO) && cInt(fp, F->tipo) && cInt(fp, raw ? sCacheN[f] : F->nCanais) &&
       cInt(fp, F->ngi) && cInt(fp, F->total) && cInt(fp, F->cortada) && cInt(fp, F->atualizada) &&
       cStr(fp, F->nome) && cStr(fp, F->base) && cStr(fp, F->urlTvg);
  // Reverse regrouping once per changed channel; leave published counts intact.
  for (i = 0; ok && !raw && i < nCanais && F->ngi; i++) {
    const GCanal *c = &canais[i];
    if (c->fonte != f || !c->sug || !strcmp(c->grupoOriginal, cats[c->cat].nome)) continue;
    if (!originais) {
      originais = malloc(sizeof *originais * (size_t)F->ngi);
      if (!originais) { ok = 0; break; }
      memcpy(originais, F->gi, sizeof *originais * (size_t)F->ngi);
      qsort(originais, (size_t)F->ngi, sizeof *originais, cacheGrupoComparar);
    }
    GGrupoInfo key = {.nome = c->grupoOriginal};
    GGrupoInfo *gg = bsearch(&key, originais, (size_t)F->ngi, sizeof *originais, cacheGrupoComparar);
    if (gg) gg->n++;
    key.nome = cats[c->cat].nome;
    gg = bsearch(&key, originais, (size_t)F->ngi, sizeof *originais, cacheGrupoComparar);
    if (gg) gg->n--;
  }
  for (i = 0; ok && i < F->ngi; i++) {
    const GGrupoInfo *gg = originais ? bsearch(&F->gi[i], originais, (size_t)F->ngi,
                                               sizeof *originais, cacheGrupoComparar) : &F->gi[i];
    ok = cStr(fp, F->gi[i].nome) && cInt(fp, gg->n) && cInt(fp, F->gi[i].entra);
  }
  for (i = 0; !raw && ok && i < nCanais; i++) {
    const GCanal *c = &canais[i];
    if (c->fonte != f) continue;
    ok = cStr(fp, c->sug ? c->grupoOriginal : cats[c->cat].nome) && cInt(fp, c->numero) && cStr(fp, c->id) && cStr(fp, c->nome) &&
         cStr(fp, c->logo) && cStr(fp, c->desc) && cStr(fp, c->epgId) && cStr(fp, c->tvgNome) &&
         cStr(fp, c->url) && cStr(fp, c->ua) && cStr(fp, c->ref) && cStr(fp, c->tipo) && cInt(fp, c->sug);
  }
  ok = (fclose(fp) == 0) && ok;   // fclose publishes buf/n
  free(originais);
  if (!ok) { free(g->buf); g->buf = NULL; return 0; }
  if (raw) { g->src = sCache[f]; sCache[f] = NULL; }   // the raw rows follow the header; the writer closes it
  return 1;
}

typedef struct { const char *p, *fim; int ok; } CLeitor;
static long long lInt(CLeitor *l) {
  long long v = 0;
  if (!l->ok || l->p + sizeof v > l->fim) { l->ok = 0; return 0; }
  memcpy(&v, l->p, sizeof v); l->p += sizeof v;
  return v;
}
static const char *lStr(CLeitor *l, char *buf, size_t n) {
  unsigned short m;
  if (!l->ok || l->p + 2 > l->fim) { l->ok = 0; return ""; }
  memcpy(&m, l->p, 2); l->p += 2;
  if (l->p + m > l->fim) { l->ok = 0; return ""; }
  { size_t k = m < n - 1 ? m : n - 1; memcpy(buf, l->p, k); buf[k] = 0; }
  l->p += m;
  return buf;
}

// Reads the source `chave` from disk INTO STAGING (from the thread, or from startup with
// the thread stopped). Returns how many channels got in, -1 with no usable cache.
static int cacheFonteLer(const char *chave) {
  char nome[64], caminho[600], *b = NULL;
  long n = 0;
  FILE *fp;
  CLeitor l;
  int tipo, nc, ngi, i, fl, total, cortada, versao, antes = sNCanais;
  long long quando;
  static char s1[1024], s2[1024], s3[1024];
  cacheNomeFonte(chave, nome, sizeof nome);
  if (!dados_caminho(caminho, sizeof caminho, nome)) return -1;
#ifdef __EMSCRIPTEN__
  dados_fs_travar();
#endif
  fp = fopen(caminho, "rb");
  if (fp) {
    fseek(fp, 0, SEEK_END); n = ftell(fp); fseek(fp, 0, SEEK_SET);
    if (n > 0 && (b = malloc((size_t)n)) != NULL && (long)fread(b, 1, (size_t)n, fp) != n) { free(b); b = NULL; }
    fclose(fp);
  }
#ifdef __EMSCRIPTEN__
  dados_fs_liberar();
#endif
  if (!b) return -1;
  l.p = b; l.fim = b + n; l.ok = 1;
  if (lInt(&l) != GC_MAGIA) { free(b); return -1; }
  versao = (int)lInt(&l);
  if (versao != 2 && versao != GC_VERSAO) { free(b); return -1; }
  tipo = (int)lInt(&l); nc = (int)lInt(&l); ngi = (int)lInt(&l);
  total = (int)lInt(&l); cortada = (int)lInt(&l); quando = lInt(&l);
  lStr(&l, s1, sizeof s1); lStr(&l, s2, sizeof s2); lStr(&l, s3, sizeof s3);
  if (!l.ok || nc < 0 || ngi < 0) { free(b); return -1; }
  // The key comes from the file name; the type and the display name come from inside it.
  fl = sFonteChave(chave, tipo, s1, s2);
  if (fl < 0) { free(b); return -1; }
  sLtvF[fl].atualizada = quando;
  sLtvF[fl].deCache = 1;
  snprintf(sLtvF[fl].urlTvg, sizeof sLtvF[fl].urlTvg, "%s", s3);
  for (i = 0; i < ngi && l.ok; i++) {
    int gi = sGrupoInfo(fl, lStr(&l, s1, sizeof s1), 0), cnt = (int)lInt(&l), en = (int)lInt(&l);
    if (gi >= 0) { sLtvF[fl].gi[gi].n = cnt; sLtvF[fl].gi[gi].entra = (unsigned char)en; }
  }
  for (i = 0; i < nc && l.ok; i++) {
    static char g[256], id[256], nm[256], lg[1024], ds[1024], ei[256], tn[256], ur[4096], ua[512], rf[512];
    GCru c;
    memset(&c, 0, sizeof c);
    c.grupo = lStr(&l, g, sizeof g); c.numero = (int)lInt(&l);
    c.id = lStr(&l, id, sizeof id); c.nome = lStr(&l, nm, sizeof nm); c.logo = lStr(&l, lg, sizeof lg);
    c.desc = lStr(&l, ds, sizeof ds); c.epgId = lStr(&l, ei, sizeof ei); c.tvgNome = lStr(&l, tn, sizeof tn);
    c.url = lStr(&l, ur, sizeof ur); c.ua = lStr(&l, ua, sizeof ua); c.ref = lStr(&l, rf, sizeof rf);
    char tipoCanal[16]; c.tipo = lStr(&l, tipoCanal, sizeof tipoCanal);
    if (versao >= 3) c.sug = (int)lInt(&l);
    if (l.ok) sCanalAdd(fl, &c);
  }
  sLtvF[fl].total = total > sLtvF[fl].nCanais ? total : sLtvF[fl].nCanais;
  sLtvF[fl].cortada = cortada || sLtvF[fl].cortada;
  free(b);
  return sNCanais - antes;
}

static void cacheGravar(void) {
  GravaCache *gc = calloc(1, sizeof *gc);
  char buf[G_MAX_LTV * 32];
  size_t u = 0;
  int i, fio = 0;
  Uint32 t0 = SDL_GetTicks();   // Casa (2026-12-15): the draw thread's share, see gravaCacheDisco
  const char *sufixo = ".tmp";
#ifndef __EMSCRIPTEN__
  fio = gc && !__atomic_exchange_n(&gravaCacheOcupada, 1, __ATOMIC_ACQ_REL);
  if (!fio) sufixo = ".tmp2";
#endif
  for (i = 0; i < nLtvF; i++) {
    if (gc && !ltvF[i].deCache && (sCacheN[i] > 0 || ltvF[i].nCanais > 0) &&
        cacheFonteGravar(i, &gc->f[gc->n], sufixo))
      gc->n++;
    if (sCache[i]) { fclose(sCache[i]); sCache[i] = NULL; }
    sCacheN[i] = 0;
    u += (size_t)snprintf(buf + u, sizeof buf - u, "%s\n", ltvF[i].chave);
  }
  buf[u] = 0;
  printf("[guia] cache gravado: %d canais em %d fonte(s) (memoria %u ms)\n", nCanais, nLtvF,
         (unsigned)(SDL_GetTicks() - t0));
  fflush(stdout);
  if (!gc) return;
  cacheNomeIndice(gc->nome, sizeof gc->nome);
  gc->indice = strdup(buf);
  if (!gc->indice) {
    for (i = 0; i < gc->n; i++) { free(gc->f[i].buf); if (gc->f[i].src) fclose(gc->f[i].src); }
    free(gc);
#ifndef __EMSCRIPTEN__
    if (fio) __atomic_store_n(&gravaCacheOcupada, 0, __ATOMIC_RELEASE);
#endif
    return;
  }
#ifndef __EMSCRIPTEN__
  if (fio) {
    pthread_t t;
    if (pthread_create(&t, NULL, fioGravaCache, gc) == 0) { pthread_detach(t); return; }
    __atomic_store_n(&gravaCacheOcupada, 0, __ATOMIC_RELEASE);
    fio = 0;
  }
#endif
  gravaCacheDisco(gc, fio);
}

// Check installed sources directly: disabling an add-on must preserve its saved data.
static int chaveConfigurada(const char *ch) {
  LtvUrl us[LTV_URLS_MAX];
  char atual[LTV_CHAVE];
  int i, nu;
  IptvConta contas[IPTV_MAX_CONTAS];
  int nc = iptv_contas(contas, IPTV_MAX_CONTAS);
  for (i = 0; i < nc; i++) {
    contaChave(&contas[i], atual, sizeof atual);
    if (!strcmp(atual, ch)) return 1;
  }
  for (i = 0; i < addons_n(); i++) {
    const char *b = addons_base(i);
    if (!b || !b[0]) continue;
    ltv_chave_fonte(LTV_ADDON, b, atual, sizeof atual);
    if (!strcmp(atual, ch)) return 1;
  }
  nu = ltv_urls_copiar(us, LTV_URLS_MAX);
  for (i = 0; i < nu; i++) {
    if (us[i].tipo != LTV_URL_M3U) continue;
    ltv_chave_fonte(LTV_M3U, us[i].url, atual, sizeof atual);
    if (!strcmp(atual, ch)) return 1;
  }
  return 0;
}

static void focoValido(void);
static void empacotar(void);
static void epgExtrasMontar(void);
static int gpAberto;
static int focoFontes, fontesCol;
static Uint32 fontesOkDesde; static int fontesOkLongo;
static int fopAberto, fopFoco;            // opcoes da fonte
static GCanal *fopCanal;

// Apaga o arquivo de cache de UMA fonte deste perfil.
static void cacheFonteApagar(const char *ch) {
  char nome[64], caminho[600], *t;
  cacheNomeIndice(nome, sizeof nome);
  t = dados_ler(nome);
  if (t) {
    char *p = t, *w = t;
    while (*p) {
      size_t k = strcspn(p, "\r\n"), linha = k;
      while (p[linha] == '\r' || p[linha] == '\n') linha++;
      if (strlen(ch) != k || strncmp(p, ch, k)) { memmove(w, p, linha); w += linha; }
      p += linha;
    }
    *w = 0; dados_gravar(nome, t); free(t);
  }
  cacheNomeFonte(ch, nome, sizeof nome);
  if (dados_caminho(caminho, sizeof caminho, nome)) remove(caminho);
  snprintf(nome, sizeof nome, "epg-x-%s-p%d.bin", ch, perfis_ativo() > 0 ? perfis_ativo() : 1);
  if (dados_caminho(caminho, sizeof caminho, nome)) remove(caminho);
#ifdef __EMSCRIPTEN__
  dados_marcar_sujo(0);
#endif
}

// A source that left the configuration (addon removed, Xtream/M3U deleted): its channels
// and its disk cache go away RIGHT NOW. Called by Settings/sync on the draw thread.
void guia_fonte_esquecer(const char *chave) {
  int i, w;
  char ch[LTV_CHAVE];
  snprintf(ch, sizeof ch, "%s", chave);
  chave = ch;   // The caller may point to ltvF, which will be compacted.
  if (fioVivo) { cargaCancelada = 1; recarregarPend = 1; }
  cacheFonteApagar(chave);
  if (!favLido) favLer();
  for (i = 0, w = 0; i < nFav; i++)
    if (strcmp(fav[i].chave, chave)) fav[w++] = fav[i];
  if (w != nFav) { nFav = w; favGravar(); }
  for (i = 0; i < nLtvF; i++)
    if (!strcmp(ltvF[i].chave, chave)) {
      int k, w;
      // Source slots and channel pointers become invalid during compaction.
      gpAberto = fopAberto = focoFontes = fontesCol = 0;
      fontesOkDesde = fontesOkLongo = 0;
      fopCanal = NULL;
      // Spool records contain source/group indexes from the old source array.
      if (inventarioDisco) fclose(inventarioDisco);
      inventarioDisco = NULL; inventarioCortado = 0;
      fInventarioCat[0] = 0;
      for (k = 0, w = 0; k < nInventario; k++)
        if (strcmp(inventario[k].fonte, chave)) inventario[w++] = inventario[k];
      nInventario = w;
      for (k = 0, w = 0; k < nCanais; k++)
        if (canais[k].fonte != i) canais[w++] = canais[k];
      nCanais = w;
      for (k = 0; k < nCanais; k++) if (canais[k].fonte > i) canais[k].fonte--;
      for (k = 0; k < nCats; k++) if (cats[k].fonte > i) cats[k].fonte--;
      free(ltvF[i].gi); ltvF[i].gi = NULL;
      memmove(&ltvF[i], &ltvF[i + 1], sizeof ltvF[0] * (size_t)(nLtvF - i - 1));
      nLtvF--;
      break;
    }
  if (filtroChave[0] && !strcmp(filtroChave, chave)) {
    filtro = G_FILTRO_TODAS; filtroChave[0] = 0;
  }
  empacotar();
  focoValido();
  assinaturaPublicada = 0;
  if (!strcmp(chave, "xt")) xtepg_limpar();
  epgExtrasMontar();
  printf("[guia] fonte %s esquecida: %d canais ficam\n", chave, nCanais);
  fflush(stdout);
}

// Assinatura INDEPENDENTE DA ORDEM (soma de hashes por canal).
static unsigned long assinaturaDe(const GCanal *c, int n, const GCat *cs, const GFonteLtv *fs) {
  unsigned long soma = 0;
  int i;
  for (i = 0; i < n; i++) {
    unsigned long h = ltv_hash(c[i].id) ^ (ltv_hash(fs[c[i].fonte].chave) * 31UL);
    if (c[i].cat >= 0) h ^= ltv_hash(cs[c[i].cat].nome) * 7UL;
    soma += h & 0xffffffffUL;
  }
  return soma ^ (unsigned long)n;
}

// --- o fio de carga ----------------------------------------------------------------
static int tetoCarga = 30000;
static char sNomeAddon[64];
static const char *nomeDoAddon(const char *base) {
  int i;
  for (i = 0; i < addons_n(); i++)
    if (addons_base(i) && !strcmp(addons_base(i), base)) {
      snprintf(sNomeAddon, sizeof sNomeAddon, "%s", addons_nome(i));
      return sNomeAddon;
    }
  return "";
}

// Failed source: recover yesterday's list from disk. Successful filtered-empty
// results remain empty. Cached sources are degraded; missing cache means offline.
static void fonteVaziaRecupera(int tipo, const char *ref, const char *nome, const char *base) {
  char ch[LTV_CHAVE];
  int i, r;
  ltv_chave_fonte(tipo, ref, ch, sizeof ch);
  for (i = 0; i < sNLtvF && strcmp(sLtvF[i].chave, ch); i++) {}
  if (i < sNLtvF && (sLtvF[i].nCanais > 0 || sLtvF[i].respondeu)) return;
  r = cacheFonteLer(ch);
  for (i = 0; i < sNLtvF && strcmp(sLtvF[i].chave, ch); i++) {}
  if (i == sNLtvF) i = sFonte(tipo, ref, nome, base);
  if (i < 0) return;
  if (r > 0) {
    sLtvF[i].saude = LTV_SAUDE_DEGRADADA;
    printf("[ltv] fonte %s (%s) nao respondeu: fica a lista do cache, %d canais\n",
           ch, ltv_tipo_nome(tipo), r);
  } else {
    sLtvF[i].saude = LTV_SAUDE_FORA;
    if (!sLtvF[i].erro) sLtvF[i].erro = 1;
    printf("[ltv] fonte %s (%s) nao respondeu e nao ha cache\n", ch, ltv_tipo_nome(tipo));
  }
  fflush(stdout);
}

// SUGGESTED SECTION (Jev, via livecat.c) for a channel that came with neither a category
// nor a match in the local heuristic. It only touches those (g->sug): the category the
// list brought never changes. The channel leaves the leftover group ("Outros" or the
// catalog name) for the section; the group that empties disappears in empacotar().
// Runs on the load thread, before publishing, and only if the person left it on.
static void sugerirSecoes(void) {
  const char **nomes = NULL, **sec = NULL;
  unsigned char *sem = NULL;
  int *idx = NULL, i, n = 0;
  if (!ajustes_livetv_sugerir()) return;
  for (i = 0; i < sNCanais; i++) if (sCanais[i].sug) n++;
  if (!n) return;
  nomes = malloc(sizeof *nomes * (size_t)n); sec = malloc(sizeof *sec * (size_t)n);
  sem = malloc((size_t)n); idx = malloc(sizeof *idx * (size_t)n);
  if (nomes && sec && sem && idx) {
    int k = 0;
    for (i = 0; i < sNCanais; i++)
      if (sCanais[i].sug) { idx[k] = i; nomes[k] = sCanais[i].nome; sem[k] = 1; k++; }
    if (livecat_sugerir(nomes, sem, n, sec, cargaAtual) > 0 && cargaAtual())
      for (k = 0; k < n; k++) {
        int cat;
        if (!sec[k]) continue;
        cat = sCatDe(sCanais[idx[k]].fonte, sec[k]);
        if (cat >= 0) {
          GCanal *g = &sCanais[idx[k]];
          if (cat == g->cat) continue;
          int gi = sGrupoInfo(g->fonte, sCats[g->cat].nome, 0);
          int novo = sGrupoInfo(g->fonte, sec[k], 1);
          if (novo < 0) continue;
          if (gi >= 0 && sLtvF[g->fonte].gi[gi].n > 0) sLtvF[g->fonte].gi[gi].n--;
          g->cat = cat;
        }
      }
  }
  free(nomes); free(sec); free(sem); free(idx);
}

static void *fioGuia(void *u) {
  int ok = 0, i, nu;
  LtvUrl urls[LTV_URLS_MAX];
  (void)u;
  stagingZerar();
  sTeto = tetoCarga;
  sFalhas = 0; sXtFalha = XT_OK; sXtHttp = 0; sM3uFalha = M3F_OK; sM3uHttp = 0;
  // Sources of the rows first: zero extra network. The manifest probe completes with what
  // the home did not build. A DISABLED ADDON DOES NOT GET IN.
  sondaManifestos();
  // ADDONS: one source in the bar per addon (base), with all its catalogs.
  for (i = 0; cargaAtual() && i < sNFontes; i++) {
    int fl = sFonte(LTV_ADDON, sFontes[i].base, nomeDoAddon(sFontes[i].base), sFontes[i].base);
    if (fl < 0) continue;
    if (carregarCatalogo(&sFontes[i], fl)) ok = 1;
  }
  // An addon source with no channels at all (all catalogs failed): the cache.
  for (i = 0; i < sNFontes; i++) {
    int fl = sFonte(LTV_ADDON, sFontes[i].base, "", sFontes[i].base);
    if (fl >= 0 && !sLtvF[fl].nCanais) fonteVaziaRecupera(LTV_ADDON, sFontes[i].base, sLtvF[fl].nome, sFontes[i].base);
  }
  // Native accounts retain the registry order, distinct IDs and cache per source.
  for (i = 0; cargaAtual() && i < nCargaContas; i++) {
    const IptvConta *c = &cargaContas[i];
    char chave[LTV_CHAVE]; int n = 0, tipo;
    if (!c->ativa) continue;
    contaChave(c, chave, sizeof chave);
    tipo = c->tipo == IPTV_XTREAM ? LTV_XTREAM : c->tipo == IPTV_STALKER ? LTV_STALKER : LTV_M3U;
    if (c->tipo == IPTV_XTREAM && xtream_fonte_configurado(c->id)) n = xtreamCarregar(c);
    else if (c->tipo == IPTV_STALKER && stalker_fonte_configurado(c->id)) n = stalkerCarregar(c);
    else if (c->tipo == IPTV_M3U) {
      LtvUrl u = {.tipo=LTV_URL_M3U}; char epgUrl[1024];
      snprintf(u.nome, sizeof u.nome, "%s", c->nome);
      if (!m3u_fonte_urls(c->id, u.url, sizeof u.url, epgUrl, sizeof epgUrl)) continue;
      n = m3uCarregar(&u, chave, epgUrl);
    } else continue;
    if (n > 0) ok = 1;
    else {
      int fl = sFonteChave(chave, tipo, c->nome, "");
      if (fl>=0 && !sLtvF[fl].respondeu) {
        int r=cacheFonteLer(chave);
        sLtvF[fl].saude=r>0?LTV_SAUDE_DEGRADADA:LTV_SAUDE_FORA;
      }
    }
  }
  nu = nCargaUrls; memcpy(urls, cargaUrls, sizeof urls);
  for (i = 0; cargaAtual() && i < nu; i++) {
    int duplicada = 0;
    if (urls[i].tipo != LTV_URL_M3U) continue;
    // The latest URL manager remains available. A URL already managed as an
    // account is loaded once; disabling that account must not resurrect it.
    for (int k = 0; k < nCargaContas; k++) if (cargaContas[k].tipo == IPTV_M3U) {
      char lista[1024], epgUrl[1024];
      if (m3u_fonte_urls(cargaContas[k].id, lista, sizeof lista, epgUrl, sizeof epgUrl) && !strcmp(lista, urls[i].url)) duplicada = 1;
    }
    if (duplicada) continue;
    if (m3uCarregar(&urls[i], NULL, NULL) > 0) ok = 1;
    else fonteVaziaRecupera(LTV_M3U, urls[i].url, urls[i].nome, "");
  }
  if (cargaAtual()) sugerirSecoes();
  for (i = 0; i < sNLtvF; i++) if (sLtvF[i].nCanais > 0) ok = 1;
  // SOURCE FOUND AND NO PAGE RESPONDED is also "did not respond".
  if (sNFontes > 0 && !ok) sFalhas++;
  sOk = ok || sFiltrados > 0;
  free(addonsCarga); addonsCarga = NULL; nAddonsCarga = 0;
  atomic_store_explicit(&pendPronto, 1, memory_order_release);
  return NULL;
}

// Row order: SOURCE in bar order, and inside it the provider's order (or A-Z when the
// person asked for that source, decision 3).
static int *ordAz;   // por fonte: 1 = A-Z
static int cmpCat(const void *a, const void *b) {
  const GCat *x = &cats[*(const int *)a], *y = &cats[*(const int *)b];
  int rx=grupoOrdFonte[x->fonte], ry=grupoOrdFonte[y->fonte];
  if (rx != ry) {
    if (!ajustes_guia_ordem()) {
      int c = strcasecmp(x->nome, y->nome);
      if (c) return c;
    }
    return rx - ry;
  }
  if (x->fonte != y->fonte) return x->fonte - y->fonte;
  if (ordAz && ordAz[x->fonte]) {
    int c = strcasecmp(x->nome, y->nome);
    if (c) return c;
  }
  return x->ordem - y->ordem;
}

// Missing/failed logos borrow loaded M3U metadata, then matched XMLTV, then
// another channel variant. Index once when publishing, not once per grid row.
// Keep all donors so download failures can advance without republishing.
// Channel indexes and keys are rebuilt after every repack.
typedef struct { unsigned long long h; int i; } GLogoK;
static GLogoK *logoM3u, *logoVar;
static int nLogoM3u, nLogoVar;
static unsigned long long hLogo(const char *tag, const char *s) {
  unsigned long long h = 1469598103934665603ULL;
  for (; *tag; tag++) { h ^= (unsigned char)*tag; h *= 1099511628211ULL; }
  for (; *s; s++) { h ^= (unsigned char)tolower((unsigned char)*s); h *= 1099511628211ULL; }
  return h;
}
static int cmpLogoK(const void *a, const void *b) {
  const GLogoK *x = a, *y = b;
  return x->h < y->h ? -1 : x->h > y->h ? 1 : x->i - y->i;
}
static int logoFalhou(const char *logo) {
  if (!tex_falhou(logo)) return 0;
  // Keep the loader's bounded retries alive while this draw uses a fallback.
  (void)tex_obter_larg(logo, 92.0f);
  return 1;
}
static int logoAchar(const GLogoK *v, int n, unsigned long long h, int excluir) {
  int lo = 0, hi = n;
  while (lo < hi) { int m = (lo + hi) / 2; if (v[m].h < h) lo = m + 1; else hi = m; }
  for (; lo < n && v[lo].h == h; lo++)
    if (v[lo].i != excluir && !logoFalhou(canais[v[lo].i].logo)) return v[lo].i;
  return -1;
}
static void logosEmprestar(void) {
  GLogoK *m3u = malloc(sizeof *m3u * (size_t)(nCanais * 2 + 1)), *todos = malloc(sizeof *todos * (size_t)(nCanais + 1));
  int nm = 0, nt = 0, i;
  char b[160];
  free(logoM3u); free(logoVar);
  logoM3u = logoVar = NULL; nLogoM3u = nLogoVar = 0;
  if (!m3u || !todos) { free(m3u); free(todos); return; }
  for (i = 0; i < nCanais; i++) {
    GCanal *c = &canais[i];
    nv_nome_base(c->nome, b, sizeof b);
    c->logoNome = b[0] ? hLogo("n", b) : 0;
    c->logoId = c->epgId && c->epgId[0] ? hLogo("i", c->epgId) : 0;
    if (!c->logo || !c->logo[0]) continue;
    if (c->logoNome) todos[nt++] = (GLogoK){ c->logoNome, i };
    if (c->fonte < 0 || c->fonte >= nLtvF || ltvF[c->fonte].tipo != LTV_M3U) continue;
    if (c->logoId) m3u[nm++] = (GLogoK){ c->logoId, i };
    if (c->logoNome) m3u[nm++] = (GLogoK){ c->logoNome, i };
  }
  qsort(m3u, (size_t)nm, sizeof *m3u, cmpLogoK);
  qsort(todos, (size_t)nt, sizeof *todos, cmpLogoK);
  logoM3u = m3u; nLogoM3u = nm;
  logoVar = todos; nLogoVar = nt;
}

// Sorts the channels by group (stable in arrival order) so that each row is a contiguous
// window, and redoes Favorites, accounts and the view. Runs on publishing and when an
// addon is turned off in the panel (which removes channels without waiting for the thread).
static void empacotar(void) {
  canaisRevisao++;
  grupoNContas = iptv_contas(grupoContas, IPTV_MAX_CONTAS);
  for(int f=0;f<nLtvF;f++)grupoOrdFonte[f]=fonteOrdem(f);
  int i, w, *ordem = NULL, *mapa = NULL, *pos = NULL;
  int az[G_MAX_LTV];
  GCanal *tmp;
  // A channel from a disabled addon does not stay.
  for (i=0;i<nLtvF;i++) {
    int ordem=fonteOrdem(i);
    if(ordem<grupoNContas)snprintf(ltvF[i].nome,sizeof ltvF[i].nome,"%s",grupoContas[ordem].nome);
  }
  nLogoM3u = nLogoVar = 0;  // Invalidate indexes even if repacking runs out of memory.
  // Apply current visibility rules even when an offline refresh keeps this list.
  for (i = 0, w = 0; i < nCanais; i++)
    if (fonteAtiva(canais[i].fonte) && (!canais[i].base[0] || (baseLigada(canais[i].base) && !baseOculta(canais[i].base))) &&
        !guiafiltro_canal_oculto_fonte(&fltLive, ltvF[canais[i].fonte].chave, canais[i].id) &&
        !(canais[i].cat >= 0 && guiafiltro_cat_oculta(&fltLive, cats[canais[i].cat].nome)))
      canais[w++] = canais[i];
  nCanais = w;
  for (i = 0; i < nLtvF; i++) {
    LtvPref *p = ltv_pref(ltvF[i].chave, 0);
    az[i] = p ? p->az : 0;
    ltvF[i].fusoS = p ? p->fusoMin * 60 : 0;
    ltvF[i].nCanais = 0; ltvF[i].nGrupos = 0;
  }
  ordAz = az;
  { int *no = realloc(catN, sizeof(int) * (size_t)(nCats + 1)), *no2;
    if (no) catN = no;
    no2 = realloc(catIni, sizeof(int) * (size_t)(nCats + 1));
    if (no2) catIni = no2; }
  ordem = malloc(sizeof(int) * (size_t)(nCats + 1));
  mapa = malloc(sizeof(int) * (size_t)(nCats + 1));
  pos = malloc(sizeof(int) * (size_t)(nCats + 1));
  tmp = malloc(sizeof(GCanal) * (size_t)(nCanais + 1));
  if (!catN || !catIni || !ordem || !mapa || !pos || !tmp) {
    free(ordem); free(mapa); free(pos); free(tmp); ordAz = NULL; return;
  }
  // Grupo sem canal sai; os outros em ordem.
  for (i = 0; i < nCats; i++) catN[i] = 0;
  for (i = 0; i < nCanais; i++) if (canais[i].cat >= 0) catN[canais[i].cat]++;
  for (i = 0, w = 0; i < nCats; i++) if (catN[i]) ordem[w++] = i;
  qsort(ordem, (size_t)w, sizeof(int), cmpCat);
  ordAz = NULL;
  for (i = 0; i < nCats; i++) mapa[i] = -1;
  for (i = 0; i < w; i++) mapa[ordem[i]] = i;
  { GCat *nc = malloc(sizeof(GCat) * (size_t)(w + 1));
    if (!nc) { free(ordem); free(mapa); free(pos); free(tmp); return; }
    for (i = 0; i < w; i++) nc[i] = cats[ordem[i]];
    free(cats); cats = nc; nCats = w; capCats = w + 1; }
  for (i = 0; i < nCanais; i++) canais[i].cat = canais[i].cat >= 0 ? mapa[canais[i].cat] : -1;
  for (i = 0; i < nCats; i++) catN[i] = 0;
  for (i = 0; i < nCanais; i++) if (canais[i].cat >= 0) catN[canais[i].cat]++;
  if (nCats) catIni[0] = 0;
  for (i = 1; i < nCats; i++) catIni[i] = catIni[i - 1] + catN[i - 1];
  memcpy(pos, catIni, sizeof(int) * (size_t)nCats);
  for (i = 0, w = 0; i < nCanais; i++)
    if (canais[i].cat >= 0) { tmp[pos[canais[i].cat]++] = canais[i]; w++; }
  if(w) memcpy(canais, tmp, sizeof(GCanal) * (size_t)w);
  nCanais = w;
  free(ordem); free(mapa); free(pos); free(tmp);
  for (i = 0; i < nCanais; i++) if (canais[i].fonte >= 0 && canais[i].fonte < nLtvF) ltvF[canais[i].fonte].nCanais++;
  for (i = 0; i < nCats; i++) if (cats[i].fonte >= 0 && cats[i].fonte < nLtvF) ltvF[cats[i].fonte].nGrupos++;
  logosEmprestar();
  favAplicar();
  nFavOrd = 0;
  for (i = 0; i < nCanais && nFavOrd < G_MAX_FAV; i++)
    if (canais[i].fav) favOrd[nFavOrd++] = i;
  vistaMontar();
}

// Resolve final sections before spending either visible-list quota.
static void selecionarSecoes(void) {
  int w = 0, nc = 0, visiveis[GUIACORTE_MAX_CAT];
  for (int f = 0; f < sNLtvF; f++) {
    const char *sel[256];
    int ns = sGruposEscolhidos(f, sel, 256);
    for (int i = 0; i < sLtvF[f].ngi; i++)
      if (ns) sLtvF[f].gi[i].entra = nomeNaLista(sLtvF[f].gi[i].nome, sel, ns);
  }
  for (int i = 0; i < sNCanais; i++) {
    GCanal *g = &sCanais[i];
    const char *sel[256];
    int ns = sGruposEscolhidos(g->fonte, sel, 256);
    if (ns && !nomeNaLista(sCats[g->cat].nome, sel, ns)) continue;
    if (sCategoriaOculta(g->fonte,sCats[g->cat].nome) || guiafiltro_cat_oculta(&sFltLive, sCats[g->cat].nome) ||
        guiafiltro_canal_oculto_fonte(&sFltLive, sLtvF[g->fonte].chave, g->id)) { sFiltrados++; continue; }
    sCanais[w++] = *g;
  }
  guiafiltro_dup_zerar(&sDup);
  sNCanais = w; w = 0;
  // Casa (2026-12-16): admission in two passes. First every source gets its fair share of
  // the category and channel caps (a source that uses less leaves the rest to the others),
  // then what is left is filled in server order as before. Order of the rows is unchanged.
  {
    int nf = 0, catsF[G_MAX_LTV] = {0}, canF[G_MAX_LTV] = {0}, tem[G_MAX_LTV] = {0};
    unsigned char *entra = sNCanais ? calloc((size_t)sNCanais, 1) : NULL;
    for (int i = 0; i < sNCanais; i++)
      if (sCanais[i].fonte >= 0 && sCanais[i].fonte < G_MAX_LTV && !tem[sCanais[i].fonte]) { tem[sCanais[i].fonte] = 1; nf++; }
    int rCat = nf ? GUIACORTE_MAX_CAT / nf : GUIACORTE_MAX_CAT, rCan = nf ? sTeto / nf : sTeto;
    if (rCat < 1) rCat = 1;
    if (rCan < 1) rCan = 1;
    for (int passo = entra ? 0 : 1; passo < 2; passo++)
      for (int i = 0, j; i < sNCanais; i++) {
        GCanal *g = &sCanais[i];
        int fo = g->fonte >= 0 && g->fonte < G_MAX_LTV ? g->fonte : 0;
        if (entra && entra[i]) continue;
        for (j = 0; j < nc && visiveis[j] != g->cat; j++) {}
        if ((j == nc && nc >= GUIACORTE_MAX_CAT) || w >= sTeto) {
          if (!entra) sLtvF[g->fonte].cortada = 1;
          continue;
        }
        if (passo == 0 && ((j == nc && catsF[fo] >= rCat) || canF[fo] >= rCan)) continue;
        if (j == nc) { visiveis[nc++] = g->cat; catsF[fo]++; }
        canF[fo]++; w++;
        if (entra) entra[i] = 1;
        else sCanais[w - 1] = *g;   // no memory: the old single pass, in place
      }
    if (entra) {
      w = 0;
      for (int i = 0; i < sNCanais; i++) {
        if (entra[i]) sCanais[w++] = sCanais[i];
        else sLtvF[sCanais[i].fonte].cortada = 1;
      }
      free(entra);
    }
  }
  sNCanais = w;
}

// Copy only admitted channels, their fallbacks and source/group controls.
// Keep staging intact on allocation failure so the previous list can survive.
// Casa (2026-12-18): the alternatives were matched to their owner channel by two nested scans (up to 8192 alts x
// 30000 channels, twice), on the draw thread when the list is adopted: a long freeze with a big Xtream panel and
// "Prefer 4K". Now an index of the alternatives sorted by owner pointer (ties by position, so each channel keeps its
// alternatives in the old order) and a binary search per channel. Staging is owned by one thread at a time.
static int cmpAltDono(const void *a, const void *b) {
  int x = *(const int *)a, y = *(const int *)b;
  uintptr_t dx = (uintptr_t)sAlts[x].dono, dy = (uintptr_t)sAlts[y].dono;
  if (dx != dy) return dx < dy ? -1 : 1;
  return x < y ? -1 : x > y;
}
// First position in ord (sorted by cmpAltDono) whose owner is dono, or n.
static int altPrimeiro(const int *ord, int n, const char *dono) {
  int lo = 0, hi = n;
  while (lo < hi) {
    int m = lo + (hi - lo) / 2;
    if ((uintptr_t)sAlts[ord[m]].dono < (uintptr_t)dono) lo = m + 1; else hi = m;
  }
  return lo;
}
static int compactarStaging(void) {
  LtvArena texto = {0};
  GFonteLtv fontesNovas[G_MAX_LTV];
  int nc = 0, na = 0, keptAlts = 0;
  int *ord = NULL;
  if (sNAlts > 0) {
    if (!(ord = malloc(sizeof *ord * (size_t)sNAlts))) return 0;
    for (int k = 0; k < sNAlts; k++) ord[k] = k;
    qsort(ord, (size_t)sNAlts, sizeof *ord, cmpAltDono);
    // Counted per channel, exactly as the copy below takes them.
    for (int i = 0; i < sNCanais; i++)
      for (int k = altPrimeiro(ord, sNAlts, sCanais[i].id); k < sNAlts && sAlts[ord[k]].dono == sCanais[i].id; k++)
        keptAlts++;
  }
  int *mapa = malloc(sizeof *mapa * (size_t)(sNCats + 1));
  GCanal *cs = malloc(sizeof *cs * (size_t)(sNCanais ? sNCanais : 1));
  GCat *ct = malloc(sizeof *ct * (size_t)(sNCanais + 1));
  GAlt *as = malloc(sizeof *as * (size_t)(keptAlts ? (keptAlts + 255) / 256 * 256 : 1));
  memcpy(fontesNovas, sLtvF, sizeof fontesNovas);
  for (int f = 0; f < sNLtvF; f++) fontesNovas[f].gi = NULL;
  if (!mapa || !cs || !ct || !as) goto falhou;
#define COPY_TEXT(dst, src) do { \
    const char *old = (src); \
    (dst) = ltv_dup(&texto, old); \
    if (old && old[0] && !(dst)[0]) goto falhou; \
  } while (0)
  for (int f = 0; f < sNLtvF; f++) {
    GFonteLtv *F = &fontesNovas[f];
    COPY_TEXT(F->base, sLtvF[f].base);
    if (!F->ngi) continue;
    F->gi = malloc(sizeof *F->gi * (size_t)((F->ngi + 63) / 64 * 64));
    if (!F->gi) goto falhou;
    memcpy(F->gi, sLtvF[f].gi, sizeof *F->gi * (size_t)F->ngi);
    for (int i = 0; i < F->ngi; i++) COPY_TEXT(F->gi[i].nome, sLtvF[f].gi[i].nome);
  }
  for (int i = 0; i < sNCats; i++) mapa[i] = -1;
  for (int i = 0; i < sNCanais; i++) {
    const GCanal *g = &sCanais[i];
    cs[i] = *g;
    if (mapa[g->cat] < 0) {
      mapa[g->cat] = nc;
      ct[nc] = sCats[g->cat];
      COPY_TEXT(ct[nc].nome, sCats[g->cat].nome);
      nc++;
    }
    cs[i].cat = mapa[g->cat];
    cs[i].base = fontesNovas[g->fonte].base;
#define CHANNEL_TEXT(field) COPY_TEXT(cs[i].field, g->field)
    CHANNEL_TEXT(id); CHANNEL_TEXT(nome); CHANNEL_TEXT(logo); CHANNEL_TEXT(desc);
    CHANNEL_TEXT(epgId); CHANNEL_TEXT(tvgNome); CHANNEL_TEXT(url);
    CHANNEL_TEXT(ua); CHANNEL_TEXT(ref); CHANNEL_TEXT(tipo); CHANNEL_TEXT(grupoOriginal);
#undef CHANNEL_TEXT
    if (ord)
      for (int j = altPrimeiro(ord, sNAlts, g->id); j < sNAlts && sAlts[ord[j]].dono == g->id; j++) {
        int k = ord[j];
        as[na].dono = cs[i].id;
        COPY_TEXT(as[na].id, sAlts[k].id);
        COPY_TEXT(as[na].nome, sAlts[k].nome);
        na++;
      }
  }
#undef COPY_TEXT
  free(mapa); free(ord);
  free(sCanais); sCanais = cs; sCapCanais = sNCanais;
  free(sCats); sCats = ct; sNCats = nc; sCapCats = sNCanais + 1;
  free(sAlts); sAlts = as; sNAlts = na;
  fontesLtvSoltar(sLtvF, sNLtvF);
  memcpy(sLtvF, fontesNovas, sizeof sLtvF);
  ltv_arena_soltar(&sArena); sArena = texto;
  return 1;
falhou:
  free(mapa); free(cs); free(ct); free(as); free(ord);
  fontesLtvSoltar(fontesNovas, sNLtvF);
  ltv_arena_soltar(&texto);
  return 0;
}

// O staging vira a lista publicada (fio parado). O que era publicado e solto.
static void adotarStaging(void) {
  selecionarSecoes();
  if (!compactarStaging()) { stagingZerar(); return; }
  fontesLtvSoltar(ltvF, nLtvF);
  ltv_arena_soltar(&arena);
  // Casa (11/12/2026): the channel options menu points INTO `canais`; a list arriving from the network while it is open
  // would leave it reading freed memory. Close it.
  if (fopCanal) { fopCanal = NULL; fopAberto = 0; }
  free(canais); free(cats); free(alts);
  if (inventarioDisco) fclose(inventarioDisco);
  inventarioDisco = sInventarioDisco; sInventarioDisco = NULL;
  inventarioCortado = sInventarioCortado;
  free(inventario); inventario = sInventario; nInventario = sNInventario;
  sInventario = NULL; sNInventario = 0;
  alts = sAlts; nAlts = sNAlts; sAlts = NULL; sNAlts = 0;
  canais = sCanais; nCanais = sNCanais; capCanais = sCapCanais;
  cats = sCats; nCats = sNCats; capCats = sCapCats;
  memcpy(ltvF, sLtvF, sizeof sLtvF); nLtvF = sNLtvF;
  arena = sArena;
  sCanais = NULL; sNCanais = sCapCanais = 0;
  sCats = NULL; sNCats = sCapCats = 0;
  memset(sLtvF, 0, sizeof sLtvF); sNLtvF = 0;
  memset(&sArena, 0, sizeof sArena);
  sPendentes = 0;
  empacotar();
}

// Reads the disk cache straight into the published list (draw thread, before any load
// thread). 1 if the screen already has a list.
static int cacheLer(void) {
  char nome[48], *t, *p;
  if (fioVivo) return 0;
  // Spotlight can reach the cache before Guide loads the active profile's URLs.
  ltv_urls_carregar(perfis_ativo());
  cacheNomeIndice(nome, sizeof nome);
  t = dados_ler(nome);
  if (!t) return 0;
  fltGarantir(); sFltLive = fltLive;categoriasCopiar();
  stagingZerar();
  sTeto = tetoCarga;
  for (p = t; *p; ) {
    char ch[LTV_CHAVE];
    size_t k = strcspn(p, "\r\n");
    // A source that no longer exists in the configuration does not come back from the cache
    // (addon removed, Xtream/M3U deleted, another account on this profile). One that only
    // FAILED on the network stays configured and enters normally.
    if (k && k < sizeof ch) {
      memcpy(ch, p, k); ch[k] = 0;
      if (chaveConfigurada(ch)) cacheFonteLer(ch);
      else guia_fonte_esquecer(ch);
    }
    p += k; while (*p == '\r' || *p == '\n') p++;
  }
  free(t);
  if (!sNCanais) { stagingZerar(); empacotar(); focoValido(); return 0; }
  adotarStaging();
  assinaturaPublicada = assinaturaDe(canais, nCanais, cats, ltvF);
  printf("[guia] cache lido: %d canais em %d grupos, %d fonte(s)\n", nCanais, nCats, nLtvF);
  fflush(stdout);
  marco("guia: lista do cache na tela");
  return 1;
}

// The grids of each source (M4/M9): the Xtream xmltv.php, the url-tvg of each M3U and the
// XMLTV by URL from Settings, each with the filter of its channels (the one by URL applies
// to all). epg.c only reloads if the URL or the source changed.
static void epgExtrasMontar(void) {
  EpgExtra x[EPG_MAX_EXTRAS];
  LtvUrl us[LTV_URLS_MAX];
  char urlsContas[G_MAX_LTV][1100];
  const char **ids, **nomes;
  int nx = 0, f, i, nu, ni = 0, nn = 0;
  ids = malloc(sizeof(char *) * (size_t)(nCanais + 1));
  nomes = malloc(sizeof(char *) * (size_t)(2 * nCanais + 1));
  if (!ids || !nomes) { free(ids); free(nomes); return; }
  for (f = 0; f < nLtvF && nx < EPG_MAX_EXTRAS; f++) {
    const char *url = NULL;
    int i0 = ni, n0 = nn;
    unsigned contaId=0;
    if (ltvF[f].tipo == LTV_XTREAM && fonteConta(&ltvF[f], &contaId) && xtream_fonte_xmltv(contaId, urlsContas[f], sizeof urlsContas[f])) url = urlsContas[f];
    else if (ltvF[f].tipo == LTV_M3U && ltvF[f].urlTvg[0]) url = ltvF[f].urlTvg;
    if (!url) continue;
    for (i = 0; i < nCanais; i++) {
      if (canais[i].fonte != f) continue;
      if (canais[i].epgId[0]) ids[ni++] = canais[i].epgId;
      nomes[nn++] = canais[i].nome;
      if (canais[i].tvgNome[0] && strcmp(canais[i].tvgNome, canais[i].nome)) nomes[nn++] = canais[i].tvgNome;
    }
    memset(&x[nx], 0, sizeof x[nx]);
    x[nx].chave = ltvF[f].chave; x[nx].url = url;
    x[nx].ids = ids + i0; x[nx].nIds = ni - i0;
    x[nx].nomes = nomes + n0; x[nx].nNomes = nn - n0;
    nx++;
  }
  nu = ltv_urls_copiar(us, LTV_URLS_MAX);
  { static char chaves[LTV_URLS_MAX][LTV_CHAVE];
    const char **todosIds = NULL, **todosNomes = NULL;
    int nti = 0, ntn = 0;
    for (i = 0; i < nu && nx < EPG_MAX_EXTRAS; i++) {
      if (us[i].tipo != LTV_URL_XMLTV) continue;
      if (!todosIds) {
        todosIds = malloc(sizeof(char *) * (size_t)(nCanais + 1));
        todosNomes = malloc(sizeof(char *) * (size_t)(nCanais + 1));
        if (!todosIds || !todosNomes) break;
        for (f = 0; f < nCanais; f++) {
          if (canais[f].epgId[0]) todosIds[nti++] = canais[f].epgId;
          todosNomes[ntn++] = canais[f].nome;
        }
      }
      snprintf(chaves[i], sizeof chaves[i], "x%08lx", ltv_hash(us[i].url));
      memset(&x[nx], 0, sizeof x[nx]);
      x[nx].chave = chaves[i]; x[nx].url = us[i].url;
      x[nx].ids = todosIds; x[nx].nIds = nti; x[nx].nomes = todosNomes; x[nx].nNomes = ntn;
      nx++;
    }
    epg_extras_definir(x, nx);
    free(todosIds); free(todosNomes); }
  free(ids); free(nomes);
}

static void epgCoberturaZerar(void);
static void publicar(void) {
  char idFoco[80] = "";
  unsigned long nova;
  int i, igual;
  // AN EMPTY NETWORK DOES NOT ERASE THE LIST WE HAVE: with no response at all (everything
  // down), yesterday's list stays valid, which beats an empty screen.
  if (sNCanais == 0 && nCanais > 0 && !sFiltrados) {
    falhas = sFalhas; xtFalha = sXtFalha; xtHttp = sXtHttp; m3uFalha = sM3uFalha; m3uHttp = sM3uHttp;
    memcpy(sabe, sSabe, sizeof sSabe); nSabe = sNSabe;
    stagingZerar();
    printf("[guia] rede sem canal nenhum: fica a lista que estava\n");
    fflush(stdout);
    return;
  }
  nova = assinaturaDe(sCanais, sNCanais, sCats, sLtvF);
  igual = nCanais > 0 && nova == assinaturaPublicada;
  { GCanal *f = linhaItem(focoLin, focoCol);
    if (f) snprintf(idFoco, sizeof idFoco, "%s", f->id); }
  memcpy(fontes, sFontes, sizeof sFontes); nFontes = sNFontes;
  falhas = sFalhas; xtFalha = sXtFalha; xtHttp = sXtHttp; m3uFalha = sM3uFalha; m3uHttp = sM3uHttp;
  memcpy(sabe, sSabe, sizeof sSabe); nSabe = sNSabe;
  adotarStaging();
  assinaturaPublicada = nova;
  favMigrar();
  favAplicar();
  // FOCUS STAYS ON THE CHANNEL: the new list (or the same one, reloaded) is reordered
  // inside, and focus by index would land on another channel.
  if (focoPend[0]) {
    char id[80];
    snprintf(id, sizeof id, "%s", focoPend);
    focoPend[0] = 0;
    guia_focar_id(id);
    focoPend[0] = 0;
  } else if (idFoco[0]) { guia_focar_id(idFoco); focoPend[0] = 0; }
  printf("[guia] %d canais em %d grupos, %d fonte(s), teto %d (%d favoritos)%s\n",
         nCanais, nCats, nLtvF, tetoCarga, nFavOrd, igual ? ", igual a da tela" : "");
  // One row per source: key and accounts, never URL or credentials (M6).
  for (i = 0; i < nLtvF; i++)
    printf("[ltv] fonte=%s tipo=%s canais=%d/%d grupos=%d%s%s%s\n", ltvF[i].chave,
           ltv_tipo_nome(ltvF[i].tipo), ltvF[i].nCanais, ltvF[i].total, ltvF[i].nGrupos,
           ltvF[i].cortada ? " cortada=sim" : "", ltvF[i].deCache ? " lista=cache" : "",
           ltvF[i].saude == LTV_SAUDE_FORA ? " estado=fora" : "");
  printf("[ltv] memoria da lista: %lu KB de texto + %lu KB de canais\n",
         (unsigned long)(ltv_arena_bytes(&arena) / 1024),
         (unsigned long)(sizeof(GCanal) * (size_t)capCanais / 1024));
  fflush(stdout);
  if (guiacorte_cortou(&corte))
    printf("[canais] n=%d de %d (corte: %s)\n", nCanais, guiacorte_total(&corte, nCanais),
           guiacorte_motivo(&corte));
  fflush(stdout);
  marco("guia: lista da rede publicada");
  if (nCanais > 0 || sFiltrados > 0) cacheGravar();
  epgPaisesEscolher();
  epgExtrasMontar();
  epgCoberturaZerar();
}

static void iniciarCarga(void) {
  pthread_t t;
  // No gate on nFontes: the manifest probe inside the thread may find a channel catalog
  // that no row built.
  if (fioVivo) return;
  fltGarantir(); sFltLive = fltLive;categoriasCopiar();
  snprintf(sInventarioCat, sizeof sInventarioCat, "%s", fInventarioCat);
  sInventarioInicio = fInventarioInicio;
  // Copy on the draw side: no request will reread the URLs or the manifests of the new
  // profile while the reply from the previous one is still in flight.
  cargaSessao = nv_perfil_sessao_ler(); cargaCancelada = 0;
  nCargaUrls = ltv_urls_copiar(cargaUrls, LTV_URLS_MAX);
  nCargaContas = iptv_contas(cargaContas, IPTV_MAX_CONTAS);
  nAddonsCarga = addons_n();
  addonsCarga = nAddonsCarga > 0 ? calloc((size_t)nAddonsCarga, sizeof *addonsCarga) : NULL;
  if (nAddonsCarga > 0 && !addonsCarga) { nAddonsCarga = 0; estado = G_FALHOU; return; }
  for (int i = 0; i < nAddonsCarga; i++) {
    GAddonCarga *a = &addonsCarga[i];
    snprintf(a->base, sizeof a->base, "%s", addons_base(i));
    snprintf(a->nome, sizeof a->nome, "%s", addons_nome(i));
    a->ativo = addons_ativo(i);
    a->nCatalogos = addons_catalogos_canal(i, a->catalogos, ADD_CANAL_MAX);
  }
  sNFontes = 0;
  for (int i = 0; i < nFontes && sNFontes < G_MAX_FONTE; i++)
    if (cargaBaseLigada(fontes[i].base)) sFontes[sNFontes++] = fontes[i];
  fioVivo = 1;
  estado = G_BAIXANDO;
  if (pthread_create(&t, NULL, fioGuia, NULL) != 0) {
    free(addonsCarga); addonsCarga = NULL; nAddonsCarga = 0;
    fioVivo = 0; estado = G_FALHOU;
  }
  else pthread_detach(t);
}

// The "load" part of opening, without the "show" part. Zapping with CH+/- works with the
// guide never opened: the first touch starts the load and does not change anything (the
// list does not exist yet), the next one already changes.
static int perfilPrefs = -999;
void guia_carregar(void) {
  if (perfilPrefs != perfis_ativo()) {
    perfilPrefs = perfis_ativo();
    ltv_pref_carregar(perfilPrefs);
    ltv_urls_carregar(perfilPrefs);
  }
  if (!favLido) favLer();
  if (!modoLido) modoLer();
  if (!previewLido) previewLer();
  // THE TV CEILING (M2): by the platform and by the RAM that tex_cache already measured.
  { long mem = 0;
    tex_orcamento_info(NULL, &mem, NULL, NULL);
    tetoCarga = ltv_teto_canais((int)ptv_plataforma(), mem); }
  // With no source found, it tries again on every call: the home discovery may not have
  // built the rows yet when the first CH+/- arrives.
  if (!fontesOk) descobrirFontes();
  // Yesterday's list RIGHT AWAY; today's comes after. See the cache block.
  if (!cacheLido) { cacheLido = 1; if (estado == G_PARADO && nCanais == 0) cacheLer(); }
  if (estado == G_PARADO || estado == G_FALHOU) {
    if (fioVivo) recarregarPend = 1;
    else iniciarCarga();
  }
  // The grids of the sources (Xtream, url-tvg, XMLTV by URL) BEFORE the first EPG load, with
  // the cached list already on screen: the grid does not load twice.
  if (nCanais > 0) epgExtrasMontar();
  epgPaisesEscolher();
  epg_iniciar();
}

// --- estado de tela -------------------------------------------------------------
static int   aberta, overlay, querSair;
static int   focoLin, focoCol;
static float rolY, velY;
// Horizontal scroll per row (cards mode). It grows with the rows: with the group ceiling
// per source there is no longer a fixed number of rows.
static float *rolXv; static int capRolX;
static float *rolXde(int l) {
  static float zero;
  if (l < 0) return &zero;
  if (l >= capRolX) {
    int cap = l + 64, i;
    float *no = realloc(rolXv, sizeof(float) * (size_t)cap);
    if (!no) { zero = 0.0f; return &zero; }
    for (i = capRolX; i < cap; i++) no[i] = 0.0f;
    rolXv = no; capRolX = cap;
  }
  return &rolXv[l];
}
static float entrada;
static int   pediuCanal; static CatItem pedido;
// Casa (2026-12-11): CATCH-UP. OK on a program that already ended, on an Xtream channel whose
// panel keeps an archive (tv_archive), asks for that program instead of the live channel. The
// player reads it once, right after the request (guia_arquivo_pedido); any other channel
// request clears it.
static char   arqId[80]; static time_t arqIni; static int arqMin; static Uint32 arqEm;
// CATEGORIES PANEL (left drawer). 0 = closed; 1 = open by HOLDING UP/DOWN (the release
// enters the chosen category); 2 = open by the "Categorias" chip (it stays open, OK enters,
// Back closes). catFoco is the row in focus INSIDE the panel: the guide only changes
// section on confirmation.
static int    catAberto, catFoco;
// THE CATEGORY LIST STAYS (owner, 01/10/2026): opened by holding the arrow (mode 1), on
// release it becomes the navigable list (mode 2) instead of entering by itself. Up/down
// move, OK or right enter, left/Back close; with no key for G_CAT_OCIOSO_MS it closes
// without changing anything.
#define G_CAT_OCIOSO_MS 8000u
static Uint32 catUlt;
static float  catAnim, catRol, catVelRol;
static int    dirSeg;                 // SDLK_UP/DOWN segurado, 0 = solto
static Uint32 dirTick, ultNavCat;

// OK longo = favorito.
static Uint32 okDesde; static int okLongo;

// --- video preview: it is a PLAYER SESSION in the preview -------------------
// SINCE 25/09/2026 the preview has no pipeline of its own. It used to be a thread that
// fetched ONE url and called video_tocar directly, and so OK on the channel already
// playing in the preview RELOADED everything through the player (owner's complaint: "instead
// of just staying full screen, it starts loading again"). Now the preview is the player
// in "mini in the guide" mode (player.h): the guide ASKS (guia_pediu_preview), the app
// opens the session with player_manter_mini, and the same flow goes from full screen to the
// preview and back, changing only the rectangle.
//
// WHO IS IN THE PREVIEW:
//   - guide open with no channel on air, preview on: the FOCUSED channel, after focus has
//     rested for G_PREVIEW_ESPERA_MS;
//   - guide open WITH a channel on air (Back from full screen, full guide opened from the
//     strip, guide opened from the bar with the PiP on air): the channel that WAS playing,
//     and it stays. Navigating does not change what plays, as in YouTube TV and TiviMate.
//     Only OK on another channel changes it (and then it goes to full screen).
//     `previewPreso` keeps this.
// Focus rest before the preview is requested. 600, not the 350 of the old thread: now
// each request is a source search of the player, and moving the arrow across three
// channels must not open three searches.
#define G_PREVIEW_ESPERA_MS 600u
static int      previewPreso;           // channel on air adopted: does not follow focus
static char     previewId[80];          // canal pedido/tocando no preview
static Uint32   previewFocoMudou;       // when focus reached the current channel
static int      previewUltLin = -1, previewUltCol = -1;
static int      pedPreview, pedPararPreview, pedRestaurar, pedGuiaCheio;
static CatItem  pedPreviewItem;

// Focus on the HEADER (segmented control + Addons). 0 = on the rows.
static int   focoTopo, topoCol;
static int   opcoesAberto, opcoesFoco;
static float animTopo[G_TOPO_N];

// HERO: the channel it shows is the opacity of the text. Changing channel drops the text to
// 40% and the spring brings it back (~150 ms): the change reads as a transition, not as a
// flicker. It does not start from zero: holding the arrow, the text would stay faded the
// whole time.
static char  heroId[80];
static float heroA = 1.0f;

// GRID FOCUS RING, which SLIDES from cell to cell instead of jumping. The target is
// measured in the draw (that is where we know where each cell fell) in CONTENT coordinates
// (y without the scroll), and the spring chases the target in the draw itself, with the dt
// taken from the clock that guia_desenhar receives. A target too far away (mode change,
// section jump) is assumed at once.
static GfxRect focoAnel, focoAnelAlvo;
static int     focoAnelOk, focoAnelTem;
static Uint32  focoAnelTick;

// List mode: the offset of the time window (min, multiple of 30) and its own vertical
// scroll. The card mode scrolls in rows, this one in lines of different height, and mixing
// the two in one spring pulled the list to the wrong place when switching modes.
static int   janelaDesl;
static float rolL, velL;
// Casa (15/12/2026): continuous scrolling like TiviMate. janelaDesl stays the integer, logical offset (it picks the
// focused program); janelaVis is the animated one the grid is DRAWN with, so a half-hour step slides instead of
// jumping. focoSupY is the focus surface of the list, in content coordinates (y without the scroll), chasing the
// focused row: the surface glides from row to row instead of hopping 80 px on every key repeat.
static float janelaVis, janelaVelVis;
static float focoSupY, focoSupV; static int focoSupOk;
// When the current Up/Down hold began (0 = not held): the longer the hold, the more rows per key repeat.
static Uint32 dirDesde;
#define G_ROL_ATRASO_MAX 3.0f   // list scroll may lag at most this many rows behind the target (focus stays on screen)

// Painel de addons por cima do guia.
static int   painel, paFoco, paMexeu;
// 0 = addons panel; 1 = Live TV filters (quality, categories, channels). The same drawer,
// same focus/scroll/touch: only the list of items changes.
static int   paModo;
static Uint32 paOkTick;
typedef struct { char id[GF_ID], nome[GF_NOME], fonte[LTV_CHAVE]; int oculto, n; } GFItem;
static GFItem *fIt;            // categories (level 0) or channels of the category (level 1)
static int   fN, fNivel, fSujo, fFocoCat, fProximo;
static char  fCatNome[GF_NOME];
#define G_PF_ROW 100.0f
// 1 when someone TURNED ON an addon (or installed a new one) during this visit. Turning on
// only brings catalog downloaded from the network, so closing requires desc_repetir(), the
// full cycle. Turning off needs no network: the addon's rows leave through a filter
// (desligada() in descoberta.c), and desc_remontar_fileiras() rebuilds the home in memory
// without redoing Trakt, without rereading manifests and without redownloading catalogs.
// Without this flag, turning off an addon in the Guide triggered a ~20 s cycle that
// redownloaded ALL manifests (including those of disabled addons) for nothing.
static int   paLigou;
static float paRol, paVelRol;
#ifdef NV_TOUCH_UI
static ToqueRolagem toqueGradeY, toqueLista, toqueTempo, toqueCat, toqueAddon, toqueBusca, toqueVazio;
static float rolVazio;
static ToqueRolagem *toqueGradeX; static int capToqueGrade;
static ToqueRolagem *toqueXde(int l) {
  static ToqueRolagem vazio;
  if (l < 0) return &vazio;
  if (l >= capToqueGrade) {
    int cap = l + 64;
    ToqueRolagem *v = realloc(toqueGradeX, sizeof *v * (size_t)cap);
    if (!v) return &vazio;
    memset(v + capToqueGrade, 0, sizeof *v * (size_t)(cap - capToqueGrade));
    toqueGradeX = v; capToqueGrade = cap;
  }
  return &toqueGradeX[l];
}
static int toqueLinha = -1;
static float toqueTempoMin, toquePpm;
static ToqueRolagem *toqueAtual;
static int toqueGuiaRolar(const PonteiroRolagem *e);
static int toqueCategoriaRolar(const PonteiroRolagem *e);
static int toqueAddonRolar(const PonteiroRolagem *e);
static int toqueBuscaRolar(const PonteiroRolagem *e);
static void toqueGuiaRetomar(void);
static void toqueLimpar(void) {
  toquerol_limpar(&toqueGradeY); toquerol_limpar(&toqueLista); toquerol_limpar(&toqueTempo);
  toquerol_limpar(&toqueCat); toquerol_limpar(&toqueAddon); toquerol_limpar(&toqueBusca);
  toquerol_limpar(&toqueVazio);
  for (int l = 0; l < capToqueGrade; l++) toquerol_limpar(&toqueGradeX[l]);
  toqueLinha = -1;
  toqueAtual = NULL;
}
#endif
// Casa (2026-12-11): how far (minutes) LEFT may take the list window into the past: the archive of
// the channel in focus, 0 when it has none (LEFT at "now" then goes up to the header, as before).
static int passadoMax(void) {
  GCanal *c = linhaItem(focoLin, focoCol);
  int dias = c && xtream_e_id(c->id) ? xtream_arquivo_dias(c->id) : 0;
  long m = (long)dias * 24 * 60;
  return m > G_L_PASSADO_MAX ? G_L_PASSADO_MAX : (int)m;
}
static float tempoDesloc(void) {
#ifdef NV_TOUCH_UI
  if (toquerol_livre(&toqueTempo)) return toqueTempoMin;
#endif
  return (float)janelaDesl;
}
// Casa (15/12/2026): the offset used only to DRAW the full-screen grid (animated, see janelaVis).
static float tempoDeslocVis(void) {
#ifdef NV_TOUCH_UI
  if (toquerol_livre(&toqueTempo)) return toqueTempoMin;
#endif
  return janelaVis;
}
// The panel row that failed to install (-1 = none) and the reason, so the sentence is the
// right one: "the account is full" and "could not be done" are different things to someone
// on the sofa.
static int   paErro = -1, paErroCheio;
// recarregarPend was declared together with the worker: a new opening can wait for the
// cancelled load to return its staging, without blocking the screen.

// When the last load attempt with the guide empty was. See guia_atualizar.
#define G_RETENTAR_MS 10000u
static Uint32 ultTentativa;

// Snapshot of the OVERLAY OPENING. The firmware repeats the KEYDOWN of a held key, and the
// key that OPENS (blue, or `s` on Tizen) is the same one that CLOSES: without this rest,
// holding the button a little longer opened and closed the overlay in ~130 ms, the reported
// symptom of "the guide does not appear while something is playing".
static Uint32 overlayDesde;
#define G_OVERLAY_REP_MS 400

// ARMS THE NEIGHBORS OF THE FOCUS.
//
// Zapping in the guide used to wait for a query to ALL addons on every channel. The source
// cache (fontecache.c) fetches the neighbors while the person decides, and only when the
// main search is idle: a real request has priority and the prefetch yields.
//
// ONE ON EACH SIDE, not the whole row: each armed channel is a network query to an addon
// that the person may never open. One neighbor covers the common case (down or up by one)
// without turning navigation into a storm of requests.
//
// THIS SHORTENS THE COMMON CASE, IT DOES NOT FIX SLOWNESS. There is an open report of a
// source that takes minutes; the prefetch hides part of it and does not replace finding
// the cause.
static void engatilharVizinhos(void) {
  GCanal *antes  = linhaItem(focoLin, focoCol - 1);
  GCanal *depois = linhaItem(focoLin, focoCol + 1);
  fontecache_engatilhar(antes  ? antes->id  : NULL, antes  ? antes->base  : NULL,
                        depois ? depois->id : NULL, depois ? depois->base : NULL);
}

static void focoValido(void) {
  int l = nLinhas();
  if (focoLin >= l) focoLin = l - 1;
  if (focoLin < 0) focoLin = 0;
  if (focoCol >= linhaN(focoLin)) focoCol = linhaN(focoLin) - 1;
  if (focoCol < 0) focoCol = 0;
  engatilharVizinhos();
}

// --- preview de video: pedidos ao app -----------------------------------------
static void canalParaItem(const GCanal *c, CatItem *dst);
static GCanal *canalPorId(const char *id) {
  int i;
  if (!id || !id[0]) return NULL;
  for (i = 0; i < nCanais; i++) if (!strcmp(canais[i].id, id)) return &canais[i];
  return NULL;
}
// THE SAME id can exist in two sources (M1): the reminder and the Spotlight store the
// base of the addon, which says which one. Empty base or no match: the first one.
static GCanal *canalPorIdBase(const char *id, const char *base) {
  int i;
  GCanal *primeiro = NULL;
  if (!id || !id[0]) return NULL;
  for (i = 0; i < nCanais; i++)
    if (!strcmp(canais[i].id, id)) {
      if (!base || !base[0] || !strcmp(canais[i].base, base)) return &canais[i];
      if (!primeiro) primeiro = &canais[i];
    }
  return primeiro;
}
// VARIANTS OF THE SAME CHANNEL (Live TV > Main resolution). On Xtream each resolution is
// a channel of the list ("RO| CINEMAX FHD", "RO| CINEMAX HD"); the base name
// (livetv_regras.h) joins the ones that are the same channel. The channel itself comes
// first; the others, in list order. Xtream only: on addons the resolutions already
// arrive as sources of the same channel.
int guia_variantes(const char *id, GuiaVariante *out, int max) {
  GCanal *c = canalPorId(id);
  char base[160], outra[160];
  int i, j, k, n = 0;
  if (!c || max < 1 || !xtream_e_id(c->id)) return 0;
  nv_nome_base(c->nome, base, sizeof base);
  snprintf(out[n].id, sizeof out[n].id, "%s", c->id);
  snprintf(out[n].nome, sizeof out[n].nome, "%s", c->nome);
  out[n].altura = nv_res_do_texto(c->nome);
  n++;
  if (!base[0]) return n;
  for (i = 0; i < nCanais && n < max; i++) {
    if (&canais[i] == c || canais[i].fonte != c->fonte ||
        guiafiltro_canal_oculto_fonte(&fltLive, ltvF[canais[i].fonte].chave, canais[i].id) || !xtream_e_id(canais[i].id)) continue;
    nv_nome_base(canais[i].nome, outra, sizeof outra);
    if (strcmp(base, outra)) continue;
    snprintf(out[n].id, sizeof out[n].id, "%s", canais[i].id);
    snprintf(out[n].nome, sizeof out[n].nome, "%s", canais[i].nome);
    out[n].altura = nv_res_do_texto(canais[i].nome);
    n++;
  }
  // Fallbacks that the "Preferir 4K" filter hid, from largest to smallest.
  for (i = 0, k = n; i < nAlts; i++) {
    int altura;
    if (strcmp(alts[i].dono, c->id) || guiafiltro_canal_oculto_fonte(&fltLive, ltvF[c->fonte].chave, alts[i].id)) continue;
    altura = nv_res_do_texto(alts[i].nome);
    // Keep the best reserves while scanning, before applying the caller's cap.
    for (j = k; j < n && out[j].altura >= altura; j++) {}
    if (j >= max) continue;
    if (n < max) n++;
    memmove(&out[j + 1], &out[j], sizeof *out * (size_t)(n - j - 1));
    snprintf(out[j].id, sizeof out[j].id, "%s", alts[i].id);
    snprintf(out[j].nome, sizeof out[j].nome, "%s", alts[i].nome);
    out[j].altura = altura;
  }
  return n;
}

// THE TEST CHANNELS of the Live TV diagnostic (M8). In the 2.0.x logs, 20 of 40
// recommendations measured nothing: the row in focus was empty or short.
// Now: the row in focus, starting at the focused channel and, if it has fewer than `max`,
// the rest comes from the SAME SOURCE as the focused channel, one from each group
// (different groups are often different servers). With no valid focus, the first source
// with a channel.
int guia_canais_para_teste(GuiaVariante *out, char bases[][600], int max, char *grupo, size_t ng) {
  int l = focoLin, c0 = focoCol, n = 0, k, total, f = -1, g;
  GCanal *foco;
  if (l < 0 || l >= nLinhas()) l = 0;
  total = linhaN(l);
  if (c0 < 0 || c0 >= total) c0 = 0;
  foco = linhaItem(l, c0);
  if (foco) f = foco->fonte;
  else if (nCanais) f = canais[0].fonte;
  if (grupo && ng) snprintf(grupo, ng, "%s", nLinhas() ? linhaNome(l) : "");
  #define POE(g_) do { GCanal *g2 = (g_); int j_, ja_ = 0;                          \
      for (j_ = 0; j_ < n; j_++) if (!strcmp(out[j_].id, g2->id)) ja_ = 1;          \
      if (!ja_) { snprintf(out[n].id, sizeof out[n].id, "%s", g2->id);              \
        snprintf(out[n].nome, sizeof out[n].nome, "%s", g2->nome);                  \
        out[n].altura = nv_res_do_texto(g2->nome);                                  \
        if (bases) snprintf(bases[n], 600, "%s", g2->base); n++; } } while (0)
  for (k = 0; k < total && n < max && n < 3; k++) {
    GCanal *g1 = linhaItem(l, (c0 + k) % total);
    if (g1) POE(g1);
  }
  for (g = 0; g < nCats && n < max && f >= 0; g++)
    if (cats[g].fonte == f && catN[g] > 0) POE(&canais[catIni[g]]);
  for (k = 3; k < total && n < max; k++) {
    GCanal *g1 = linhaItem(l, (c0 + k) % total);
    if (g1) POE(g1);
  }
  #undef POE
  if (grupo && ng && f >= 0 && f < nLtvF && n > total)
    snprintf(grupo, ng, "%s", ltvF[f].nome);
  return n;
}

// The diagnostic records what it measured IN THE SOURCE (M8), and not only in the global
// Settings: each provider asks for a different format/mode (#158).
int guia_fonte_do_canal(const char *id, char *chave, size_t n) {
  GCanal *c = canalPorId(id);
  if (!c || c->fonte < 0 || c->fonte >= nLtvF) return 0;
  snprintf(chave, n, "%s", ltvF[c->fonte].chave);
  return 1;
}
void guia_fonte_gravar_diag(const char *id, int formato, int modo, int proxy) {
  char ch[LTV_CHAVE];
  LtvPref *p;
  if (!guia_fonte_do_canal(id, ch, sizeof ch) || !(p = ltv_pref(ch, 1))) return;
  p->formato = formato; p->modo = modo; p->proxy = proxy;
  ltv_pref_gravar();
  printf("[ltv] fonte=%s diagnostico gravado: formato=%d modo=%d proxy=%d\n", ch, formato, modo, proxy);
  fflush(stdout);
}
int guia_proxy_do_canal(const char *id, int padrao) {
  char ch[LTV_CHAVE];
  LtvPref *p;
  if (!guia_fonte_do_canal(id, ch, sizeof ch) || !(p = ltv_pref(ch, 0)) || p->proxy < 0) return padrao;
  return p->proxy;
}
int guia_modo_do_canal(const char *id, int padrao) {
  char ch[LTV_CHAVE];
  LtvPref *p;
  if (!guia_fonte_do_canal(id, ch, sizeof ch) || !(p = ltv_pref(ch, 0)) || p->modo < 0) return padrao;
  return p->modo;
}

static int pedLivetvDiag;
int guia_pediu_livetv_diag(void) { int v = pedLivetvDiag; pedLivetvDiag = 0; return v; }

// Casa (2026-12-12): no channel source at all. That screen was a dead end: it explained where
// channels come from, cut the sentence right where it said where to go, and OK did nothing.
static int pedConfigCanais;
int guia_pediu_config(void) { int v = pedConfigCanais; pedConfigCanais = 0; return v; }
static int guiaSemFonte(void);

static char pedidoBase[600], pedidoTipo[16];
// The video hole opens only for the focused channel, by ID: duplicate
// entries of the same channel (two sources, favorites) share the id but not
// the GCanal*, and canalPorId() always returns the first.
static int previewFocoEh(const char *id) {
  return previewId[0] && id && id[0] && !strcmp(previewId, id);
}

static void previewPedir(GCanal *c) {
  if (!c || !c->id[0]) return;
  canalParaItem(c, &pedPreviewItem);
  snprintf(pedidoBase, sizeof pedidoBase, "%s", c->base);
  snprintf(pedidoTipo, sizeof pedidoTipo, "%s", c->tipo);
  snprintf(previewId, sizeof previewId, "%s", c->id);
  pedPreview = 1;
}
// To leave the preview (turn the preview off). It is the app that stops: the session
// belongs to the player.
static void previewParar(void) {
  pedPreview = 0;
  previewId[0] = 0;
  previewPreso = 0;
  pedPararPreview = 1;
}

// FIRST-TIME TIP: LEFT GOES TO THE GUIDE OPTIONS. Owner's request: the top bar
// (Categorias, Cards/List, Addons, Preview) is only reached with LEFT from the first channel
// of a row (in list mode, with the grid on "now"), or with UP from the first row, and
// nobody discovers that on their own. A discreet pill under the bar, in the first
// G_DICA_VEZES openings of the full guide or until the person uses LEFT to go up once; it
// goes away after G_DICA_MS or at the first key. The count is kept in guia-dica.txt ("N"
// or "usou"), on this TV.
#define G_DICA_ARQ   "guia-dica.txt"
#define G_DICA_VEZES 3
#define G_DICA_MS    4000u
static Uint32 dicaDesde;      // 0 = off screen
static void dicaGravar(const char *v) { dados_gravar(G_DICA_ARQ, v); }
static void dicaUsou(void) {
  if (dicaDesde) dicaDesde = 0;
  dicaGravar("usou\n");
}
static void dicaTalvez(void) {
  char *t = dados_ler(G_DICA_ARQ), buf[16];
  int n = 0;
  if (t && !strncmp(t, "usou", 4)) { free(t); return; }
  if (t) { n = atoi(t); free(t); }
  if (n >= G_DICA_VEZES) return;
  snprintf(buf, sizeof buf, "%d\n", n + 1);
  dicaGravar(buf);
  dicaDesde = SDL_GetTicks();
  if (!dicaDesde) dicaDesde = 1;
}

void guia_abrir(void) {
#ifdef NV_TOUCH_UI
  toqueLimpar();
  rolVazio = 0.0f;
#endif
  guia_carregar();
  if (!previewLido) previewLer();
  aberta = 1; querSair = 0; entrada = 0.0f;
  focoTopo = 0; painel = 0; opcoesAberto = 0;
  previewPreso = 0; previewId[0] = 0;
  previewUltLin = previewUltCol = -1; previewFocoMudou = SDL_GetTicks();
  focoValido();
  dicaTalvez();
}

// THE CHANNEL ON AIR COMES TO THE GUIDE. The app already told the player to shrink into the
// preview (player_minimizar_para_guia or player_mini_no_guia); here the guide only learns
// who is playing, focuses its row and stops following focus.
void guia_adotar_canal(const char *id) {
  if (!id || !id[0]) return;
  snprintf(previewId, sizeof previewId, "%s", id);
  previewPreso = 1; pedPreview = 0; pedPararPreview = 0;
  overlay = 0; aberta = 1;
  guia_focar_id(id);
  previewUltLin = focoLin; previewUltCol = focoCol;
}

int guia_pediu_preview(CatItem *it) {
  if (!pedPreview || !it) return 0;
  pedPreview = 0; *it = pedPreviewItem; return 1;
}
int guia_pediu_parar_preview(void) { int v = pedPararPreview; pedPararPreview = 0; return v; }
int guia_pediu_restaurar(void)     { int v = pedRestaurar; pedRestaurar = 0; return v; }
int guia_pediu_guia_cheio(void)    { int v = pedGuiaCheio; pedGuiaCheio = 0; return v; }
void guia_preview_rect(float *x, float *y, float *w, float *h) {
  gTopoMedir();
  *x = G_PREVIEW_X; *y = G_PREVIEW_Y; *w = G_PREVIEW_W; *h = G_PREVIEW_H;
}

// THE STRIP ("mini guide") over the video in full screen. It goes away on its own after
// G_B_OCIOSO_MS without a key, like the reference mini guides.
#define G_B_OCIOSO_MS 6000u
static Uint32 bandaUlt;
void guia_overlay_abrir(void) {
#ifdef NV_TOUCH_UI
  toqueLimpar();
#endif
  guia_carregar();
  overlay = 1; entrada = 0.0f;
  overlayDesde = bandaUlt = SDL_GetTicks();
  okDesde = 0; okLongo = 0;
  focoTopo = 0; painel = 0; catAberto = 0; opcoesAberto = 0;
  janelaDesl = 0; focoAnelOk = 0;
  janelaVis = janelaVelVis = 0.0f; focoSupOk = 0;   // Casa (15/12/2026)
  focoValido();
}

int guia_aberta(void)         { return aberta; }
int guia_overlay_aberta(void) { return overlay; }
int guia_visivel(void)        { return aberta || overlay; }
int guia_quer_sair(void)      { int q = querSair; querSair = 0; return q; }
// Pointer tests (#99): the chip of the top bar in focus, or -1.
int guia_foco_topo(void) { return focoTopo ? topoCol : -1; }

// Focus requested while the list is still downloading stays pending in focoPend;
// publicar() applies it as soon as the channels arrive: the overlay opened by the player
// focuses the channel on air even if the load only finished later.
void guia_focar_id(const char *id) {
  int l, c, volta;
  if (!id || !*id) return;
  snprintf(focoPend, sizeof focoPend, "%s", id);
  // Channel outside the filtered source (the overlay focusing the channel on air, which came
  // from another source): the filter goes back to All and focus finds the channel.
  for (volta = 0; volta < 2; volta++) {
    for (l = 0; l < nLinhas(); l++)
      for (c = 0; c < linhaN(l); c++)
        if (!strcmp(linhaItem(l, c)->id, id)) { focoLin = l; focoCol = c; return; }
    if (filtro == G_FILTRO_TODAS || !canalPorId(id)) return;
    filtroDefinir(G_FILTRO_TODAS);
  }
}

// Settings changes presentation immediately without re-fetching providers.
void guia_reordenar(void) {
  if(nCanais<1)return;
  char id[80];GCanal *c=linhaItem(focoLin,focoCol);
  snprintf(id,sizeof id,"%s",c?c->id:"");
  empacotar();if(id[0])guia_focar_id(id);
}

int guia_categorias_definir(const GuiaCategoria *categorias,int n) {
  if(n<0 || n>60000 || (n && !categorias))return 0;
  if(!n)return 1;
  uint64_t sessao=categorias[0].sessao;
  if(!nv_perfil_sessao_atual(sessao))return 0;
  for(int i=0;i<n;i++)if(!categorias[i].chave || categorias[i].sessao!=sessao)return 0;
  categoriasGarantir();
  int nNovas=nCategoriasOcultas,nVisiveis=nCategoriasVisiveis,mudou=0;
  int cap=nCategoriasOcultas+n,capVis=nCategoriasVisiveis+n;
  if(cap>G_MAX_OCULTAS)cap=G_MAX_OCULTAS;
  if(capVis>G_MAX_OCULTAS)capVis=G_MAX_OCULTAS;
  uint64_t *novas=malloc((size_t)(cap?cap:1)*sizeof *novas);
  uint64_t *visiveis=malloc((size_t)(capVis?capVis:1)*sizeof *visiveis);
  if(!novas || !visiveis){free(novas);free(visiveis);return 0;}
  memcpy(novas,categoriasOcultas,(size_t)nNovas*sizeof *novas);
  memcpy(visiveis,categoriasVisiveis,(size_t)nVisiveis*sizeof *visiveis);
  // Index only changed draft keys; merge existing overrides in linear time.
  unsigned tabelaCap=1;
  while(tabelaCap<(unsigned)n*2+1)tabelaCap*=2;
  int *indice=calloc(tabelaCap,sizeof *indice);
  if(!indice){free(novas);free(visiveis);return 0;}
  for(int k=0;k<n;k++) {
    unsigned slot=(unsigned)(categorias[k].chave^(categorias[k].chave>>32))&(tabelaCap-1);
    while(indice[slot] && categorias[indice[slot]-1].chave!=categorias[k].chave)slot=(slot+1)&(tabelaCap-1);
    indice[slot]=k+1;
  }
  nNovas=nVisiveis=0;
  for(int lado=0;lado<2;lado++) {
    const uint64_t *antes=lado?categoriasVisiveis:categoriasOcultas;
    int quantos=lado?nCategoriasVisiveis:nCategoriasOcultas;
    uint64_t *depois=lado?visiveis:novas;
    int *nd=lado?&nVisiveis:&nNovas;
    for(int i=0;i<quantos;i++) {
      unsigned slot=(unsigned)(antes[i]^(antes[i]>>32))&(tabelaCap-1);
      while(indice[slot] && categorias[indice[slot]-1].chave!=antes[i])slot=(slot+1)&(tabelaCap-1);
      if(!indice[slot])depois[(*nd)++]=antes[i];
    }
  }
  for(unsigned slot=0;slot<tabelaCap;slot++)if(indice[slot]) {
    const GuiaCategoria *c=&categorias[indice[slot]-1];
    uint64_t *v=c->oculta?novas:visiveis;
    int *nv=c->oculta?&nNovas:&nVisiveis,lim=c->oculta?cap:capVis;
    if(*nv>=lim){free(indice);free(novas);free(visiveis);return 0;}
    v[(*nv)++]=c->chave;
  }
  free(indice);
  mudou=nNovas!=nCategoriasOcultas || nVisiveis!=nCategoriasVisiveis;
  qsort(novas,(size_t)nNovas,sizeof *novas,categoriaComparar);
  qsort(visiveis,(size_t)nVisiveis,sizeof *visiveis,categoriaComparar);
  mudou=mudou || memcmp(novas,categoriasOcultas,(size_t)nNovas*sizeof *novas) ||
    memcmp(visiveis,categoriasVisiveis,(size_t)nVisiveis*sizeof *visiveis);
  if(!mudou){free(novas);free(visiveis);return 1;}
  char *texto=calloc((size_t)nNovas*17+(size_t)nVisiveis*22+1,1);int ok=0;
  if(texto) {
    for(int k=0;k<nNovas;k++)snprintf(texto+(size_t)k*17,18,"%016llx\n",(unsigned long long)novas[k]);
    for(int k=0;k<nVisiveis;k++)snprintf(texto+(size_t)nNovas*17+(size_t)k*22,23,"show %016llx\n",(unsigned long long)visiveis[k]);
    if(nv_perfil_sessao_travar(sessao)) {
      char nome[64];arquivoPerfil("categorias",nome,sizeof nome);
      ok=dados_gravar(nome,texto);
      if(ok) {
        memcpy(categoriasOcultas,novas,(size_t)nNovas*sizeof *novas);nCategoriasOcultas=nNovas;
        memcpy(categoriasVisiveis,visiveis,(size_t)nVisiveis*sizeof *visiveis);nCategoriasVisiveis=nVisiveis;
        categoriasOrdenar();
      }
      nv_perfil_sessao_destravar();
    }
    free(texto);
  }
  free(novas);free(visiveis);
  if(!ok)return 0;
  guia_reordenar();focoPend[0]=0;
  cargaCancelada=1;recarregarPend=1;
  if(focoLin>=nLinhas())focoLin=nLinhas()>0?nLinhas()-1:0;
  if(focoCol>=linhaN(focoLin))focoCol=0;
  catFoco=focoLin;rolY=velY=rolL=velL=0.0f;
  return 1;
}

int guia_categoria_definir(const GuiaCategoria *categoria,int ocultar) {
  if(!categoria)return 0;
  GuiaCategoria c=*categoria;c.oculta=!!ocultar;
  return guia_categorias_definir(&c,1);
}

const char *guia_id_focado(void) {
  GCanal *c = linhaItem(focoLin, focoCol);
  return c ? c->id : "";
}

int guia_pediu_canal(CatItem *saida) {
  if (!pediuCanal || !saida) return 0;
  pediuCanal = 0;
  *saida = pedido;
  return 1;
}

// --- navegacao ------------------------------------------------------------------
static void canalParaItem(const GCanal *c, CatItem *dst) {
  memset(dst, 0, sizeof *dst);
  snprintf(dst->imdb,    sizeof dst->imdb,    "%s", c->id);
  // The CatItem type only knows two channel names (see player.c, home.c and the
  // "channel"/"tv" spread through the app): the declared one stays when it is one of the two,
  // and the others ("live", "channels", "iptv") become "channel". The raw name for the stream
  // query is in GCanal.tipo / guia_canal_tipo().
  snprintf(dst->tipo,    sizeof dst->tipo,    "%s",
           !strcasecmp(c->tipo, "tv") ? "tv" : "channel");
  snprintf(dst->titulo,  sizeof dst->titulo,  "%s", c->nome);
  snprintf(dst->poster,  sizeof dst->poster,  "%s", c->logo);
  snprintf(dst->backdrop,sizeof dst->backdrop,"%s", c->logo);
  snprintf(dst->sinopse, sizeof dst->sinopse, "%s", c->desc);
  snprintf(dst->genero,  sizeof dst->genero,  "%s · %s",
           i18n("Canal"), c->cat >= 0 ? cats[c->cat].nome : "");
}

// The origin of the LAST requested channel, read by app.c together with the CatItem. It
// stays out of the CatItem on purpose: that one is written to disk (catalogo-rede.bin) and a
// new field would invalidate everyone's cache for session data.
const char *guia_canal_origem(void) { return pedidoBase; }
// The DECLARED type of the catalog of the same channel, so that /stream/<type>/ goes by the
// name the addon uses. "channel" without a declaration: what this path always asked for
// before it knew the type.
const char *guia_canal_tipo(void) { return pedidoTipo[0] ? pedidoTipo : "channel"; }

static time_t janelaIni(time_t agoraT);
static time_t instanteFoco(time_t agoraT);
static int epgDo(GCanal *c);
static int gAgora(GCanal *c, time_t t, EpgProg *p);   // ver a definicao (#158)
static int gProximo(GCanal *c, time_t t, int k, EpgProg *p);
static int gFaixa(GCanal *c, time_t de, time_t ate, EpgProg *out, int cap);
static void pedirCanal(GCanal *c);
static void buscaAbrir(void);
static int buscaEvento(const SDL_Event *e);
static void buscaAtualizar(float dt, Uint32 agora);
static void buscaFechar(void);

// The instant that focus points to, on the full grid or on the mini guide strip.
static time_t tFocoAgora(void) {
  time_t t = time(NULL);
  if (overlay) return tempoDesloc() > 0 ? janelaIni(t) + 10 * 60 : t;
  return instanteFoco(t);
}

// The program of the cell in focus (the one covering tFocoAgora), 1 if there is one.
static int programaFocado(GCanal *c, EpgProg *p) {
  if (!c) return 0;
  return gAgora(c, tFocoAgora(), p);
}

// OK ON A CELL OF THE FUTURE MARKS (OR UNMARKS) THE REMINDER: a program that has not started
// has nothing to watch, so OK there can only mean "remind me". Owner's request (25/09/2026):
// "remind me about a program that is still going to start". On any other cell OK is the usual
// one: watch the channel. A cell is in the future only with the grid moved AHEAD (RIGHT),
// which is exactly the gesture of someone looking for what comes next.
static void acaoOk(void) {
  if (guiaSemFonte()) { pedConfigCanais = 1; return; }
  GCanal *c = linhaItem(focoLin, focoCol);
  EpgProg p;
  if (c && programaFocado(c, &p) && p.ini > time(NULL)) {
    char msg[200];
    int r = lembrete_alternar(c->id, c->nome, p.titulo, c->base, p.ini, p.fim);
    if (r == 1) snprintf(msg, sizeof msg, i18n("Lembrete marcado: %s"), p.titulo);
    else if (r == 0) snprintf(msg, sizeof msg, "%s", i18n("Lembrete cancelado"));
    else snprintf(msg, sizeof msg, "%s", i18n("Não cabe mais lembrete"));
    glem_aviso_curto(msg);
    printf("[lembrete] %s\n", r == 1 ? "marcado" : r == 0 ? "cancelado" : "lista cheia");
    fflush(stdout);
    return;
  }
  if (c && !pediuCanal && programaFocado(c, &p) && p.fim <= time(NULL) && p.fim > p.ini &&
      xtream_e_id(c->id)) {
    int dias = xtream_arquivo_dias(c->id);
    if (dias > 0 && p.ini >= time(NULL) - (time_t)dias * 86400) {
      char msg[200];
      // Not pedirCanal: on the channel already playing it only grows the window, and a past
      // program must reopen the player on the recording.
      pedPreview = 0; previewId[0] = 0; previewPreso = 0;
      canalParaItem(c, &pedido);
      snprintf(pedidoBase, sizeof pedidoBase, "%s", c->base);
      snprintf(pedidoTipo, sizeof pedidoTipo, "%s", c->tipo);
      pediuCanal = 1;
      overlay = 0;
      snprintf(arqId, sizeof arqId, "%s", c->id);
      arqIni = p.ini; arqMin = (int)((p.fim - p.ini + 59) / 60) + 5; arqEm = SDL_GetTicks();
      snprintf(msg, sizeof msg, i18n("Do arquivo: %s"), p.titulo);
      glem_aviso_curto(msg);
      printf("[catchup] programa passado pedido (%d min, arquivo de %d dia(s))\n", arqMin, dias);
      fflush(stdout);
      return;
    }
  }
  pedirCanal(c);
}

// The past program asked for this channel, if the request is fresh (the player resolves the
// source within the same second; 20 s covers a slow first frame without leaking into a later
// open of the same channel).
int guia_arquivo_pedido(const char *id, time_t *ini, int *minutos) {
  // Casa (2026-12-11): read ONCE (app.c keeps it for the player session); a stale request
  // (OK never turned into a channel open) does not wait for a later open of the same channel.
  int ok = arqId[0] && id && !strcmp(id, arqId) && SDL_GetTicks() - arqEm <= 60000u;
  if (ok && ini) *ini = arqIni;
  if (ok && minutos) *minutos = arqMin;
  arqId[0] = 0;
  return ok;
}

// THE CHANNEL OF A REMINDER, for the "Watch" of the card: the CatItem of the guide when the
// list is already loaded; otherwise just the stored identity.
int guia_item_do_canal(const char *id, const char *nome, const char *base, CatItem *it) {
  GCanal *c = canalPorIdBase(id, base);
  arqId[0] = 0;
  if (c) { canalParaItem(c, it); snprintf(pedidoBase, sizeof pedidoBase, "%s", c->base); snprintf(pedidoTipo, sizeof pedidoTipo, "%s", c->tipo); return 1; }
  if (!id || !id[0]) return 0;
  memset(it, 0, sizeof *it);
  snprintf(it->imdb, sizeof it->imdb, "%s", id);
  snprintf(it->tipo, sizeof it->tipo, "%s", "channel");
  snprintf(it->titulo, sizeof it->titulo, "%s", nome ? nome : "");
  snprintf(pedidoBase, sizeof pedidoBase, "%s", base ? base : "");
  pedidoTipo[0] = 0;   // identity only: unknown type, the default applies
  return 1;
}

static void pedirCanal(GCanal *c) {
  if (!c || pediuCanal) return;
  // OK ON THE CHANNEL THAT IS ALREADY PLAYING (in the preview, or behind the strip): full screen
  // with the SAME flow, without reloading anything. Any other channel opens the usual way: the
  // player_abrir of the new session releases the preview.
  if (!strcmp(c->id, player_id_canal()) &&
      (player_mini_no_guia_ativo() || player_aberto())) {
    // On the strip, the second OK (on the channel playing) opens the full guide, like BLUE: the
    // path for someone without a colored key.
    if (player_mini_no_guia_ativo()) pedRestaurar = 1;
    else if (overlay) pedGuiaCheio = 1;
    overlay = 0;
    return;
  }
  pedPreview = 0; previewId[0] = 0; previewPreso = 0;
  arqId[0] = 0;
  canalParaItem(c, &pedido);
  snprintf(pedidoBase, sizeof pedidoBase, "%s", c->base);
  snprintf(pedidoTipo, sizeof pedidoTipo, "%s", c->tipo);
  pediuCanal = 1;
  // On the overlay OK CHANGES the channel and returns to the video: staying open over the change
  // would leave the person watching behind a grid they have already used.
  overlay = 0;
}

// The published order is the guide's (channels grouped by category, in the order the addon
// declares them), so CH+/- goes through exactly what is seen on screen. Wrapping at the ends:
// going from "premiere" straight to "globo" is the old way of zapping, not a focus bug.
// ZAP INSIDE THE VIEW (M3): with a source filtered in the bar, CH+/- moves through its channels;
// in Favorites, through the favorites; in All, through the whole list. A channel on air outside
// the view (it came from another source): zap moves through the whole list.
static int zapAlvo(const char *idAtual, int dir, CatItem *saida, int aplicar) {
  int i, alvo = -1, n = nZapL, inteira = 0, idx;
  if (!saida || estado != G_PRONTO || nCanais < 1) return 0;
  for (i = 0; i < n; i++)
    if (!strcmp(canais[zapL[i]].id, idAtual ? idAtual : "")) { alvo = i; break; }
  if (alvo < 0 || n < 1) {
    inteira = 1; n = nCanais; alvo = 0;
    for (i = 0; i < nCanais; i++)
      if (!strcmp(canais[i].id, idAtual ? idAtual : "")) { alvo = i; break; }
  }
  // `dir` can be an offset bigger than 1 (zapping with debounce adds up the touches), and 0
  // returns the channel itself (reloading the source).
  alvo = aovivo_ordem(n, alvo, dir);
  idx = inteira ? alvo : zapL[alvo];
  canalParaItem(&canais[idx], saida);
  // The origin only changes when the zap IS going to play; the zapping banner only peeks.
  if (aplicar) { arqId[0] = 0; snprintf(pedidoBase, sizeof pedidoBase, "%s", canais[idx].base);
    snprintf(pedidoTipo, sizeof pedidoTipo, "%s", canais[idx].tipo); }
  return 1;
}
int guia_zap(const char *idAtual, int dir, CatItem *saida) {
  return zapAlvo(idAtual, dir, saida, 1);
}
int guia_zap_ver(const char *idAtual, int dir, CatItem *saida) {
  return zapAlvo(idAtual, dir, saida, 0);
}


// M3U LIST CHANNEL (M9): the id is "m3u:<source key>:<hash>" and the URL, the User-Agent and the
// Referer stay on the channel (arena), never in the log. 1 = found.
int guia_e_m3u(const char *id) {
  const GCanal *c = id && (!strncmp(id,"m3u:",4) || !strncmp(id,"nvm3u:",6)) ? canalPorId(id) : NULL;
  return c && c->fonte>=0 && c->fonte<nLtvF && ltvF[c->fonte].tipo==LTV_M3U && c->url && c->url[0];
}
int guia_m3u_canal(const char *id, char *url, size_t nu, char *ua, size_t nua, char *ref, size_t nr) {
  const GCanal *c = guia_e_m3u(id) ? canalPorId(id) : NULL;
  if (url && nu) url[0] = 0;
  if (ua && nua) ua[0] = 0;
  if (ref && nr) ref[0] = 0;
  if (!c || !c->url || !c->url[0]) return 0;
  if (url && nu) snprintf(url, nu, "%s", c->url);
  if (ua && nua) snprintf(ua, nua, "%s", c->ua ? c->ua : "");
  if (ref && nr) snprintf(ref, nr, "%s", c->ref ? c->ref : "");
  return 1;
}

// TYPING THE NUMBER (M7, decision 7): the channel that the typed number leads to, by the rule
// in ltv.h (filtered source: only it; "All": favorites first, then the sources in bar order).
// `aplicar` 0 only peeks (the player's badge calls it on every frame: the result stays cached
// until the number, the filter or the list changes). `fonte` receives the source name when the
// same number exists in more than one ("Fonte · 101" on screen). 0 = no channel with that number.
int guia_numero_canal(int numero, CatItem *saida, char *fonte, size_t nf, int aplicar) {
  static int cNum = -1, cFiltro = -9, cN = -1, cIdx = -1, cAmb;
  static const GCanal *cLista;
  static LtvNum *buf; static int capBuf;
  int idx, amb = 0;
  if (fonte && nf) fonte[0] = 0;
  if (estado != G_PRONTO || nCanais < 1 || numero <= 0) return 0;
  if (numero == cNum && filtro == cFiltro && nCanais == cN && canais == cLista) { idx = cIdx; amb = cAmb; }
  else {
    int i, f = filtro >= 0 ? filtro : -1;
    if (nCanais > capBuf) {
      LtvNum *no = realloc(buf, sizeof *no * (size_t)nCanais);
      if (!no) return 0;
      buf = no; capBuf = nCanais;
    }
    for (i = 0; i < nCanais; i++) {
      buf[i].fonte = canais[i].fonte; buf[i].numero = canais[i].numero;
      buf[i].fav = canais[i].fav; buf[i].ordemFonte = canais[i].fonte;
    }
    idx = ltv_numero_achar(buf, nCanais, numero, f, &amb);
    cNum = numero; cFiltro = filtro; cN = nCanais; cLista = canais; cIdx = idx; cAmb = amb;
  }
  if (idx < 0) return 0;
  if (fonte && nf && amb && canais[idx].fonte >= 0 && canais[idx].fonte < nLtvF)
    snprintf(fonte, nf, "%s", ltvF[canais[idx].fonte].nome);
  if (saida) {
    canalParaItem(&canais[idx], saida);
    if (aplicar) {
    snprintf(pedidoBase, sizeof pedidoBase, "%s", canais[idx].base);
    snprintf(pedidoTipo, sizeof pedidoTipo, "%s", canais[idx].tipo);
  }
  }
  return 1;
}

// Where the channel is in the guide order and which category it is in: the number the player's
// OSD shows. 0 while the list is not loaded yet, or the channel is not in it.
int guia_info_canal(const char *id, int *numero, int *total, char *cat, size_t n) {
  int i;
  if (estado != G_PRONTO || nCanais < 1 || !id || !id[0]) return 0;
  for (i = 0; i < nCanais; i++) if (!strcmp(canais[i].id, id)) break;
  if (i >= nCanais) return 0;
  // THE PROVIDER NUMBER (decision 7): tvg-chno / num from Xtream, or the position in the source.
  // The total is the source's.
  if (numero) *numero = canais[i].numero;
  if (total) *total = canais[i].fonte >= 0 && canais[i].fonte < nLtvF ? ltvF[canais[i].fonte].nCanais : nCanais;
  if (cat && n) snprintf(cat, n, "%s", canais[i].cat >= 0 ? cats[canais[i].cat].nome : "");
  return 1;
}

int guia_e_favorito(const char *id) {
  if (!favLido) favLer();
  return id && id[0] && favIndice(id) >= 0;
}

void guia_alternar_favorito(const char *id) {
  GCanal *c = canalPorId(id);
  if (!favLido) favLer();
  if (c) favAlternar(c);
}

// The program ON AIR for channel `id` (the same query as the guide card, with the XMLTV and the
// short Xtream grid). The title pointer is valid until the next epg_passo/xtepg_passo: whoever
// keeps it must copy it.
int guia_programa_agora(const char *id, time_t t, EpgProg *p) {
  GCanal *c = canalPorId(id);
  return c && p && gAgora(c, t, p);
}

// The channel's program strip through the SAME cascade and the SAME timezone as the guide (M6).
int guia_programa_faixa(const char *id, time_t de, time_t ate, EpgProg *out, int cap) {
  GCanal *c = canalPorId(id);
  return c && out ? gFaixa(c, de, ate, out, cap) : 0;
}
int guia_programa_proximo(const char *id, time_t t, int k, EpgProg *p) {
  GCanal *c = canalPorId(id);
  return c && p && gProximo(c, t, k, p);
}

static void moverVertical(int dir) {
  int nl = nLinhas();
  if (nl < 1) return;
  focoLin += dir;
  if (focoLin < 0) focoLin = 0;
  if (focoLin >= nl) focoLin = nl - 1;
  if (focoCol >= linhaN(focoLin)) focoCol = linhaN(focoLin) - 1;
  if (focoCol < 0) focoCol = 0;
}

// Skips a whole CATEGORY. In skip-category mode focus does not go down line by line: it goes
// straight to the first channel of the next section. It is the only reasonable way across
// ~34 sections of a remote control.
static void saltarCat(int dir) {
  int nl = nLinhas();
  if (nl < 1) return;
  focoLin += dir;
  if (focoLin < 0) focoLin = 0;
  if (focoLin >= nl) focoLin = nl - 1;
  focoCol = 0;
}

// --- painel de categorias -------------------------------------------------------
static void catAbrir(int modo, int dir) {
  if (nLinhas() < 1) return;
  if (!catAberto) catFoco = focoLin;
#ifdef NV_TOUCH_UI
  if (!catAberto) toquerol_limpar(&toqueCat);
#endif
  catAberto = modo;
  catUlt = SDL_GetTicks();
  if (dir) {
    catFoco += dir;
    if (catFoco < 0) catFoco = 0;
    if (catFoco >= nLinhas()) catFoco = nLinhas() - 1;
  }
}
static void catMover(int dir) {
  catFoco += dir;
  if (catFoco < 0) catFoco = 0;
  if (catFoco >= nLinhas()) catFoco = nLinhas() - 1;
}
static void catFechar(void) { catAberto = 0; dirSeg = 0; }
// Enters the chosen category: its first channel, focus back on the grid.
static void catConfirmar(void) {
  if (catFoco != focoLin) { focoLin = catFoco; focoCol = 0; }
  focoTopo = 0;
  catFechar();
  focoValido();
}

// In list mode navigation is channel by channel ACROSS the categories: DOWN on the last channel of
// "Filmes" lands on the first of "Esportes". That is what a vertical list promises; stopping at
// the category edge would force the person to discover a "skip section" just to keep going down.
static int passadoMax(void);
static void moverListaFoco(int dir);
// Casa (2026-12-11): a window left in the past follows the archive of the NEW channel in focus,
// so OK never lands on an ended program that cannot be played (it would silently start live).
static void moverLista(int dir) {
  moverListaFoco(dir);
  if (janelaDesl < 0 && janelaDesl < -passadoMax()) {
    int m = passadoMax();
    janelaDesl = m > 0 ? -(m / G_L_PASSO_MIN) * G_L_PASSO_MIN : 0;
  }
}
static void moverListaFoco(int dir) {
  if (nLinhas() < 1) return;
  if (dir > 0) {
    if (focoCol + 1 < linhaN(focoLin)) focoCol++;
    else if (focoLin + 1 < nLinhas()) { focoLin++; focoCol = 0; }
  } else {
    if (focoCol > 0) focoCol--;
    else if (focoLin > 0) { focoLin--; focoCol = linhaN(focoLin) - 1; }
  }
}

static void alternarModo(void) {
#ifdef NV_TOUCH_UI
  toqueLimpar();
#endif
  modoLista = !modoLista;
  modoGravar();
  // The focused channel is the same; only the scroll restarts from the right place for the new
  // mode (the two springs are independent, see the declaration).
  velY = 0.0f; velL = 0.0f;
  janelaDesl = 0;
  janelaVis = janelaVelVis = 0.0f; focoSupOk = 0;   // Casa (15/12/2026)
}

// --- addons panel -------------------------------------------------------------
// Panel items, in order: the account's CHANNEL addons (paIdx[i] = index in addons.c) and then
// the recommended ones (index = paN + k).
//
// ONLY CHANNEL PROVIDERS GET IN. This is the guide's panel, not the addons screen of Settings:
// Cinemeta, TMDB and OpenSubtitles have nothing to do with the channel list, and turning them
// on or off from here only confused people ("I turned it off and nothing changed"). The criterion
// is the manifest that this guide's probe read (sabe[]): provides channels = gets in; does not
// provide = stays out; DID NOT RESPOND = gets in, because a channel addon whose server is down
// (FrostView at 408) is exactly what the person wants to be able to turn off from here. Before the
// first probe everything is "did not respond" and the panel lists everything, for a few seconds only,
// saying "still not checked".
#define G_MAX_PA 16
static int paIdx[G_MAX_PA], paN;
static void painelMontar(void) {
  int i;
  paN = 0;
  for (i = 0; i < addons_n() && paN < G_MAX_PA; i++) {
    const char *b = addons_base(i);
    if (!b || !b[0]) continue;
    if (sabeCanal(b) == 0) continue;
    paIdx[paN++] = i;
  }
  if (paFoco >= paN + nRec) paFoco = paN + nRec - 1;
  if (paFoco < 0) paFoco = 0;
}
static int painelN(void) { return paModo == 1 ? (fNivel ? fN : 3 + fN) : paN + nRec; }

static void painelAbrir(void) {
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueAddon);
#endif
  recLer();
  painel = 1; paModo = 0; paFoco = 0; paMexeu = 0; paLigou = 0; paRol = 0.0f; paVelRol = 0.0f;
  paErro = -1;
  painelMontar();
  // The panel shows what the manifest said; if the Settings probe never ran, it is cheap to ask for it
  // now (once per list, see addons.h).
  addons_sondar_manifestos();
}

// TURNING ON/OFF TAKES EFFECT RIGHT AWAY, not when the panel closes. Turning off removes that addon's
// channels from `canais[]` in this same frame (no network) and asks for a background reload so the
// source list stays consistent; turning on can only bring channels by downloading the catalog, so it
// asks for the reload and the current list stays on screen until it arrives (G_BAIXANDO draws the list
// there is). desc_repetir, the home's cycle (~20 s on the TV), still runs once per visit, on closing.
static void painelAplicar(int i) {
  const char *b = addons_base(i);
  if (!addons_ativo(i) && b && b[0]) {
    int k, w, antes = nCanais;
    empacotar();   // ja descarta os canais de addon desligado
    if (nCanais != antes) focoValido();
    // The sources of that addon also leave here: fioGuia copies `fontes[]` before probing, and baseLigada()
    // already filters them out there. This is only for the "no catalog" label not to count a source from a
    // disabled addon.
    for (k = 0, w = 0; k < nFontes; k++)
      if (strcmp(fontes[k].base, b) != 0) fontes[w++] = fontes[k];
    nFontes = w;
  }
  if (fioVivo) recarregarPend = 1;
  else { estado = G_PARADO; ultTentativa = 0; iniciarCarga(); }
}

// CLOSING IS WHEN THE REST OF THE APP FINDS OUT. Same rule as addonsui.c for TURNING ON: desc_repetir()
// redoes the whole cycle (~20 s on the TV) because turning an addon on only brings the catalog that
// downloads its manifest. On TURNING OFF, however, there is nothing to download: the addon's rows leave
// through a filter (desligada() in descoberta.c), and desc_remontar_fileiras() rebuilds the home in memory,
// with no network, without rereading Trakt and without redownloading the other addons' manifests (the
// overhead the owner saw in the log as "reloads everything again, including the deactivated ones"). It
// runs once per visit, not per key: the guide already updated on every key in painelAplicar.
static int recargaDoPainel;   // ver guia_atualizando_lista

// --- LIVE TV FILTERS (quality, categories, channels) -----------------------------
// Panel items: 0..2 = quality (All / Only 4K / Prefer 4K), then one row per category. Right on a
// category opens its channels; OK shows or hides. Everything applies per profile and is saved at
// once; the list is only rebuilt on closing. The unfiltered cache allows recovering the list without
// network.
static void fMontarCats(void) {
  int i, j, k, cap = fltLive.nCat + 1;
  for (i = 0; i < nLtvF; i++) cap += ltvF[i].ngi;
  free(fIt); fIt = calloc((size_t)cap, sizeof *fIt); fN = 0;
  if (!fIt) return;
  for (i = 0; i < nLtvF; i++) for (j = 0; j < ltvF[i].ngi; j++) {
    const GGrupoInfo *g = &ltvF[i].gi[j];
    for (k = 0; k < fN && strcmp(fIt[k].nome, g->nome); k++) {}
    if (k == fN) {
      snprintf(fIt[k].nome, sizeof fIt[k].nome, "%s", g->nome);
      fN++;
    }
    fIt[k].n += g->n;
  }
  for (i = 0; i < fN; i++) fIt[i].oculto = 0;
  for (i = 0; i < fltLive.nCat; i++) {
    for (k = 0; k < fN && strcmp(fIt[k].nome, fltLive.cat[i]); k++) {}
    if (k == fN) { snprintf(fIt[k].nome, sizeof fIt[k].nome, "%s", fltLive.cat[i]); fN++; }
    fIt[k].oculto = 1;
  }
}
static void fCanalAdd(const char *fonte, const char *id, const char *nome) {
  int i;
  for (i = 0; i < fN; i++) if (!strcmp(fIt[i].fonte, fonte) && !strcmp(fIt[i].id, id)) return;
  if (fN >= G_PF_CANAIS_MAX) return;
  snprintf(fIt[fN].fonte, sizeof fIt[fN].fonte, "%s", fonte);
  snprintf(fIt[fN].id, sizeof fIt[fN].id, "%s", id);
  snprintf(fIt[fN].nome, sizeof fIt[fN].nome, "%s", nome);
  fN++;
}
// Read only this category into the bounded panel, including later raw entries.
static void fCanaisCache(const char *chave, const char *cat) {
  char nome[64], caminho[600], grupo[GF_NOME], id[GF_ID], canal[GF_NOME];
  long long header[8];
  FILE *fp;
  cacheNomeFonte(chave, nome, sizeof nome);
  if (!dados_caminho(caminho, sizeof caminho, nome) || !(fp = fopen(caminho, "rb"))) return;
  if (fread(header, sizeof header, 1, fp) != 1 || header[0] != GC_MAGIA || header[1] != GC_VERSAO ||
      header[3] < 0 || header[3] > INT_MAX || header[4] < 0 || header[4] > INT_MAX) {
    fclose(fp); return;
  }
  // Source strings, then group name/count/visibility records.
  for (long long i = 0; i < 3 + header[4]; i++) {
    unsigned short n;
    if (fread(&n, sizeof n, 1, fp) != 1 || fseek(fp, n, SEEK_CUR) != 0 ||
        (i >= 3 && fseek(fp, 2 * sizeof(long long), SEEK_CUR) != 0)) goto fim;
  }
  for (long long i = 0; i < header[3] && fN < G_PF_CANAIS_MAX; i++) {
    for (int field = 0; field < 11; field++) {
      unsigned short n;
      char *dst = field == 0 ? grupo : field == 1 ? id : field == 2 ? canal : NULL;
      size_t cap = field == 1 ? sizeof id : sizeof grupo;
      if (fread(&n, sizeof n, 1, fp) != 1) goto fim;
      size_t k = dst ? (n < cap - 1 ? n : cap - 1) : 0;
      if ((k && fread(dst, 1, k, fp) != k) || fseek(fp, n - (long)k, SEEK_CUR) != 0) goto fim;
      if (dst) dst[k] = 0;
      if (field == 0 && fseek(fp, sizeof(long long), SEEK_CUR) != 0) goto fim;
    }
    if (header[1] >= 3 && fseek(fp, sizeof(long long), SEEK_CUR) != 0) goto fim;
    if (!strcmp(grupo, cat)) fCanalAdd(chave, id, canal);
  }
fim:
  fclose(fp);
}
static void fMontarCanaisPagina(const char *cat, int inicio) {
  int i, k;
  // Negative cursors address refetched category pages, independent of spool order.
  if (inicio < 0) {
    if (fInventarioCat[0]) return;
    snprintf(fInventarioCat, sizeof fInventarioCat, "%s", cat);
    fInventarioInicio = -(inicio + 1);
    if (fioVivo) recarregarPend = 1;
    else {
      iniciarCarga();
      if (!fioVivo) fInventarioCat[0] = 0;
    }
    return;
  }
  fProximo = 0;
  free(fIt); fIt = calloc(G_PF_CANAIS_MAX + GF_CANAIS_MAX + 1, sizeof *fIt); fN = 0;
  if (!fIt) return;
  if (inventarioDisco) {
    // Preserve the inventory order and reserve room for admitted late channels.
    for (i = 0; !inicio && i < nInventario && fN < G_PF_CANAIS_MAX - nCanais; i++)
      if (!strcmp(inventario[i].cat, cat))
        fCanalAdd(inventario[i].fonte, inventario[i].id, inventario[i].nome);
    for (i = 0; i < nCanais; i++)
      if (canais[i].cat >= 0 && !strcmp(cats[canais[i].cat].nome, cat))
        fCanalAdd(ltvF[canais[i].fonte].chave, canais[i].id, canais[i].nome);
    char block[G_INVENTARIO_BLOCO];
    int pos = 0;
    rewind(inventarioDisco);
    while (!fProximo && fread(block, sizeof block, 1, inventarioDisco) == 1) {
      for (size_t off = 0; off + 4 * sizeof(unsigned short) <= sizeof block;) {
        unsigned short h[4];
        memcpy(h, block + off, sizeof h); off += sizeof h;
        if (!h[2] || !h[3] || h[2] > GF_ID || h[3] > GF_NOME ||
            off + h[2] + h[3] > sizeof block) break;
        const char *id = block + off, *nome = id + h[2];
        off += h[2] + h[3];
        if (h[0] >= nLtvF || h[1] >= ltvF[h[0]].ngi ||
            id[h[2] - 1] || nome[h[3] - 1] || strcmp(ltvF[h[0]].gi[h[1]].nome, cat)) continue;
        if (pos++ < inicio) continue;
        if (fN == G_PF_CANAIS_MAX) { fProximo = pos - 1; break; }
        fCanalAdd(ltvF[h[0]].chave, id, nome);
      }
    }
    if (!fProximo && inventarioCortado) {
      int total = 0;
      for (i = 0; i < nLtvF; i++)
        for (k = 0; k < ltvF[i].ngi; k++)
          if (!strcmp(ltvF[i].gi[k].nome, cat)) total += ltvF[i].gi[k].n;
      if (pos < total) fProximo = -1;
    }
  } else {
  // Reserve room for displayed channels even if this raw category filled the panel.
  for (i = 0; i < nInventario && fN < G_PF_CANAIS_MAX - nCanais; i++)
    if (!strcmp(inventario[i].cat, cat)) fCanalAdd(inventario[i].fonte, inventario[i].id, inventario[i].nome);
  for (i = 0; i < nCanais; i++)
    if (canais[i].cat >= 0 && !strcmp(cats[canais[i].cat].nome, cat))
      fCanalAdd(ltvF[canais[i].fonte].chave, canais[i].id, canais[i].nome);
  for (i = 0; i < nLtvF && fN < G_PF_CANAIS_MAX; i++) fCanaisCache(ltvF[i].chave, cat);
  }
  // Casa (2026-12-18): stored categories are in the filter's normalized form; compare against the same form.
  char catK[GF_NOME];
  guiafiltro_chave(catK, sizeof catK, cat);
  for (i = 0; i < fltLive.nCan; i++) {
    if (strcmp(fltLive.can[i].cat, catK)) continue;
    if (!fltLive.can[i].fonte[0]) {
      for (k = 0; k < nLtvF; k++)
        fCanalAdd(ltvF[k].chave, fltLive.can[i].id, fltLive.can[i].nome);
    } else {
      for (k = 0; k < fN; k++)
        if (!strcmp(fIt[k].fonte, fltLive.can[i].fonte) && !strcmp(fIt[k].id, fltLive.can[i].id)) break;
      if (k == fN) {
        snprintf(fIt[k].fonte, sizeof fIt[k].fonte, "%s", fltLive.can[i].fonte);
        snprintf(fIt[k].id, sizeof fIt[k].id, "%s", fltLive.can[i].id);
        snprintf(fIt[k].nome, sizeof fIt[k].nome, "%s", fltLive.can[i].nome);
        fN++;
      }
    }
  }
  for (i = 0; i < fN; i++)
    fIt[i].oculto = guiafiltro_canal_oculto_fonte(&fltLive, fIt[i].fonte, fIt[i].id);
  if (fProximo) {
    snprintf(fIt[fN].nome, sizeof fIt[fN].nome, "%s", i18n("Carregar mais"));
    fIt[fN++].n = -1;
  }
}
static void fMontarCanais(const char *cat) { fMontarCanaisPagina(cat, 0); }
static void filtrosAbrir(void) {
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueAddon);
#endif
  fltGarantir();
  paOkTick = 0;
  painel = 1; paModo = 1; paFoco = 0; paMexeu = 0; paRol = 0.0f; paVelRol = 0.0f;
  fNivel = 0; fSujo = 0;
  fMontarCats();
}
static void filtrosVoltar(void) {
  fInventarioCat[0] = 0;
  fNivel = 0;
  fMontarCats();
  paFoco = 3 + fFocoCat < 3 + fN ? 3 + fFocoCat : 2;
  paRol = paVelRol = 0.0f;
}
static void filtrosFechar(void) {
  fInventarioCat[0] = 0;
  free(fIt); fIt = NULL; fN = 0; fNivel = 0; paModo = 0;
  if (!fSujo) return;
  fSujo = 0;
  empacotar();
  focoValido();
  assinaturaPublicada = 0;
  if (fioVivo) { cargaCancelada = 1; recarregarPend = 1; }
  else { estado = G_PARADO; ultTentativa = 0; iniciarCarga(); }
  recargaDoPainel = 1;
}
static void filtrosOk(void) {
  if (paFoco < 0 || paFoco >= painelN()) return;
  if (!fNivel && paFoco < 3) {
    if (fltLive.modo != paFoco) { guiafiltro_modo_definir(&fltLive, paFoco); fSujo = 1; fltGravar(); }
    return;
  }
  { GFItem *it = &fIt[fNivel ? paFoco : paFoco - 3];
    if (fNivel && it->n == -1) {
      fMontarCanaisPagina(fCatNome, fProximo);
      paFoco = 0; paRol = paVelRol = 0.0f;
      return;
    }
    if (fNivel) it->oculto = guiafiltro_canal_alternar_fonte(&fltLive, it->fonte, it->id, it->nome, fCatNome);
    else it->oculto = guiafiltro_cat_alternar(&fltLive, it->nome);
    fSujo = 1; fltGravar(); }
}
static void filtrosEvento(SDL_Keycode k, Uint32 agora) {
  int n = painelN();
  if (k == SDLK_UP)   { if (paFoco > 0) paFoco--; return; }
  if (k == SDLK_DOWN) { if (paFoco + 1 < n) paFoco++; return; }
  if (k == SDLK_LEFT && fNivel) { filtrosVoltar(); return; }
  if (k == SDLK_RIGHT && !fNivel && paFoco >= 3 && paFoco < n) {
    fFocoCat = paFoco - 3;
    snprintf(fCatNome, sizeof fCatNome, "%s", fIt[fFocoCat].nome);
    fNivel = 1; fMontarCanais(fCatNome); paFoco = 0; paRol = 0.0f; paVelRol = 0.0f;
    return;
  }
  if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && n > 0 && agora - paOkTick >= G_REP_MS) {
    paOkTick = agora; filtrosOk();
  }
}

static void painelFechar(void) {
  painel = 0;
  if (paModo == 1) { filtrosFechar(); return; }
  // The reload that the panel asked for keeps going after it closes: whoever says "Atualizando a lista
  // de canais…" becomes the island (app.c).
  if (paMexeu && (fioVivo || recarregarPend)) recargaDoPainel = 1;
  if (!paMexeu) return;
  paMexeu = 0;
  if (paLigou) {
    paLigou = 0;
    desc_repetir();
  } else {
    // Only turned off in this visit: rebuilds the rows without touching the network. If discovery has a
    // cycle in the air, desc_remontar_fileiras works on the last completed build and the cycle that arrives
    // later applies on top of it, with no race, because cat_republicar_fileiras and cat_definir_tudo are both
    // atomic on the draw thread.
    desc_remontar_fileiras();
  }
}

static void instalar(int k) {
  // addons_adicionar instead of exportar-acrescentar-definir.
  //
  // The old path worked, with two side effects: addons_definir_lista REBUILDS the list and with that
  // zeroes the `sondado` and the manifest `id` of ALL addons, and that id is the key the account's
  // collections use, so losing it made a collection open empty until the next probe. And the log recorded
  // "vindos da conta" for a list that came from here.
  paErro = -1; paErroCheio = 0;
  if (k < 0 || k >= nRec) return;
  if (!addons_adicionar(rec[k].nome, rec[k].url)) {
    paErro = paN + k;
    paErroCheio = (addons_n() >= 16);
    return;
  }
  registro_aviso_legal();
  // #360 one-way: the installation is valid only on this TV until the next pull from the account.
  paMexeu = 1;
  paLigou = 1;   // instalar e ligar: precisa baixar o manifesto e o catalogo
  // The newly installed one enters the top section (still "not checked") and focus follows the same item,
  // which moved down one line.
  painelMontar();
  if (paFoco < paN + nRec - 1) paFoco++;
  painelAplicar(addons_n() - 1);
}

static void painelOk(void) {
  if (paFoco < paN) {
    int i = paIdx[paFoco];
    int ligado = addons_alternar(i);
    // #360 one-way: turning it off here is valid on this TV until the next pull from the account.
    paMexeu = 1;
    if (ligado) paLigou = 1;   // ligou (ou acabou de instalar): fechar pede ciclo
    painelAplicar(i);
  } else if (paFoco - paN < nRec && !recInstalado(&rec[paFoco - paN])) {
    instalar(paFoco - paN);
  }
}

// HIDE/SHOW ONLY IN THE GUIDE (#283). Hiding removes the addon's channels now, with no network. Showing
// again can only bring them by downloading: the list in memory does not keep them. The addon itself does
// not change state.
static void painelGuia(int i) {
  const char *b = addons_base(i);
  if (!b || !b[0]) return;
  ocultosGarantir();
  if (guiaaddons_alternar(&ocultos, b)) {
    int antes = nCanais;
    empacotar();
    if (nCanais != antes) focoValido();
  } else {
    assinaturaPublicada = 0;   // the network list is the same: without this it would not be republished
    if (fioVivo) recarregarPend = 1;
    else { estado = G_PARADO; ultTentativa = 0; iniciarCarga(); }
  }
  ocultosGravar();
}
#ifdef NV_TOUCH_UI
static void ponteiroAddonGuia(int addon, int linha) {
  if (!telefoneui_ativo() || !painel || linha < 0 || linha >= paN || paIdx[linha] != addon) return;
  painelGuia(addon);
}
#endif

// A HELD OK is NOT several OKs: the firmware repeats the KEYDOWN every ~130 ms, and without this rest,
// holding the key would turn the addon on and off in sequence (addonsui.c inherits this behavior; here it does not).
static void painelEvento(SDL_Keycode k, Uint32 agora) {
  int n = painelN();
  if (paModo == 1) { filtrosEvento(k, agora); return; }
  if (k == SDLK_UP)   { if (paFoco > 0) paFoco--; return; }
  if (k == SDLK_DOWN) { if (paFoco + 1 < n) paFoco++; return; }
  if ((k == SDLK_LEFT || k == SDLK_RIGHT) && paFoco < paN) {
    if (agora - paOkTick >= G_REP_MS) { paOkTick = agora; painelGuia(paIdx[paFoco]); }
    return;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (n > 0 && agora - paOkTick >= G_REP_MS) { paOkTick = agora; painelOk(); }
    return;
  }
}

static void sair(void) {
  if (opcoesAberto) { opcoesAberto = 0; return; }
  if (painel) { if (paModo == 1 && fNivel) filtrosVoltar(); else painelFechar(); return; }
  if (catAberto) { catFechar(); return; }
  if (overlay) overlay = 0;
  else { aberta = 0; querSair = 1; previewParar(); }
  catAberto = 0; dirSeg = 0; okDesde = 0; focoTopo = 0;
}

// --- SOURCE BAR (M3) -----------------------------------------------------------
// "★ Favoritos · Todas · <addon> · Xtream · <M3U>" at the top of the hero's info panel.
// Each source chip has a HEALTH DOT (green ok, amber list from the cache or weak grid, red down) and the count.
// Focusing a chip shows the source's line (channels, groups, grid in %, updated how long ago, and the cut warning).
// OK filters (the choice applies only to the session, decision 1); holding OK opens the source's options: group
// order (provider / A-Z) and the grid time (M6).
#define G_FONTES_H 56.0f
// OPCOES DO CANAL (segurar OK numa linha, M5/M7): Favorito e "Escolher grade
// deste canal". fopModo 0 = fonte, 1 = canal, 2 = lista de grades.
enum { FOP_FONTE = 0, FOP_CANAL, FOP_GRADE };
static int fopModo;
#define G_SUG 8
static int sugN, sug[G_SUG];
static void mapaDefinir(GCanal *c, const char *gf, const char *gid);
static float fontesRol;
static int barraVisivel(void) { return nLtvF > 0 && !overlay; }
static int fontesN(void) { return 2 + nLtvF; }
static int filtroDoChip(int i) { return i == 0 ? G_FILTRO_FAV : i == 1 ? G_FILTRO_TODAS : i - 2; }
static int chipDoFiltro(void) { return filtro == G_FILTRO_FAV ? 0 : filtro == G_FILTRO_TODAS ? 1 : filtro + 2; }
static void fontesEntrar(void) { focoFontes = 1; focoTopo = 0; fontesCol = chipDoFiltro(); fopAberto = 0; }
static void fontesEscolher(int i) {
  filtroDefinir(filtroDoChip(i));
  focoLin = 0; focoCol = 0; focoValido();
  printf("[ltv] filtro: %s\n", i == 0 ? "favoritos" : i == 1 ? "todas" : ltvF[i - 2].chave);
  fflush(stdout);
}
enum { FOP_AZ, FOP_GRUPOS, FOP_FUSO, FOP_RECARREGAR, FOP_LIMPAR, FOP_N };
static void gpAbrir(int f);
static void fopCanalAbrir(GCanal *c) { fopAberto = 1; fopModo = FOP_CANAL; fopFoco = 0; fopCanal = c; }
static int fopItens(void) { return fopModo == FOP_CANAL ? 2 : fopModo == FOP_GRADE ? 2 + sugN : FOP_N; }
static void fopCanalOk(void) {
  GCanal *c = fopCanal;
  if (!c) { fopAberto = 0; return; }
  if (fopModo == FOP_CANAL) {
    if (fopFoco == 0) { favAlternar(c); fopAberto = 0; return; }
    // The suggestions: the grids with programs most similar to the name (fuzzy only SUGGESTS, it never matches
    // on its own), and the current one first when there is one.
    sugN = epg_sugerir(c->tvgNome[0] ? c->tvgNome : c->nome, sug, G_SUG);
    fopModo = FOP_GRADE; fopFoco = 0;
    return;
  }
  if (fopFoco == 0) mapaDefinir(c, NULL, NULL);
  else if (fopFoco == 1) mapaDefinir(c, "", "-");
  else mapaDefinir(c, epg_canal_fonte(sug[fopFoco - 2]), epg_canal_id(sug[fopFoco - 2]));
  epgCoberturaZerar();
  fopAberto = 0;
}
static int limparConfirm, limparFoco;   // confirmacao do "Limpar lista"
static void fopMudar(int dir) {
  int f = fontesCol - 2;
  LtvPref *p;
  if (fopModo != FOP_FONTE) { if (dir == 0) fopCanalOk(); return; }
  if (f < 0 || f >= nLtvF || !(p = ltv_pref(ltvF[f].chave, 1))) return;
  if (fopFoco == FOP_AZ) { p->az = !p->az; ltv_pref_gravar(); empacotar(); focoValido(); }
  else if (fopFoco == FOP_GRUPOS) { if (dir == 0) gpAbrir(f); }
  else if (fopFoco == FOP_FUSO) {
    p->fusoMin += dir * 30;
    if (p->fusoMin < -720) p->fusoMin = -720;
    if (p->fusoMin > 840) p->fusoMin = 840;
    ltvF[f].fusoS = p->fusoMin * 60;
    ltv_pref_gravar();
    printf("[ltv] fonte=%s fuso=%+dmin\n", ltvF[f].chave, p->fusoMin); fflush(stdout);
  } else if (fopFoco == FOP_RECARREGAR && dir == 0) {
    fopAberto = 0;
    if (fioVivo) recarregarPend = 1;
    else { estado = G_PARADO; ultTentativa = 0; iniciarCarga(); }
  } else if (fopFoco == FOP_LIMPAR && dir == 0) {
    fopAberto = 0;
    limparConfirm = 1; limparFoco = 1;
  }
}
// OK on the Limpar confirmation: focus 0 = runs, 1 = cancels.
// --- CHOOSE GROUPS (M2) ---------------------------------------------------------
// A source that goes over the TV ceiling shows only some of its channels; here the person marks the groups
// they want, seeing "N de M canais" live (M = the platform ceiling minus what the OTHER sources already
// occupy). With nothing marked, the automatic applies: whole groups in provider order. Marking is only
// allowed while it fits, so that the screen's count matches the result.
// Apply saves to ltv_pref (groups) and reloads; Back discards.
static int gpFonte, gpFoco, gpN, gpAviso;
static unsigned char *gpMarca;
static float gpRol;
static Uint32 gpAbriuEm, gpAvisoEm;
static int gpCota(void) {
  int j, usado = 0;
  for (j = 0; j < nLtvF; j++) if (j != gpFonte) usado += ltvF[j].nCanais;
  return tetoCarga - usado > 0 ? tetoCarga - usado : 0;
}
// Channels that get in with the current marking (automatic = the provider's rule).
static int gpConta(int *auto_) {
  const GFonteLtv *F = &ltvF[gpFonte];
  int i, soma = 0, marcados = 0;
  for (i = 0; i < gpN; i++) if (gpMarca[i]) { soma += F->gi[i].n; marcados++; }
  if (auto_) *auto_ = !marcados;
  if (marcados) return soma;
  { int *c = malloc(sizeof(int) * (size_t)(gpN ? gpN : 1));
    const char **nm = malloc(sizeof(char *) * (size_t)(gpN ? gpN : 1));
    unsigned char *en = malloc((size_t)(gpN ? gpN : 1));
    if (c && nm && en) {
      for (i = 0; i < gpN; i++) { c[i] = F->gi[i].n; nm[i] = F->gi[i].nome; }
      soma = ltv_grupos_admitir(c, nm, gpN, NULL, 0, gpCota(), en);
    }
    free(c); free(nm); free(en); }
  return soma;
}
static void gpAbrir(int f) {
  const GFonteLtv *F = &ltvF[f];
  LtvPref *p = ltv_pref(F->chave, 0);
  const char *sel[256];
  int i, ns = p ? ltv_pref_grupos(p, sel, 256) : 0;
  if (F->ngi <= 0) return;
  free(gpMarca);
  gpMarca = calloc((size_t)F->ngi, 1);
  if (!gpMarca) return;
  gpFonte = f; gpN = F->ngi; gpFoco = 2; gpRol = 0.0f; gpAviso = 0;
  // There was already a choice: that one. Otherwise what is on screen now (when the source was cut) or nothing
  // (everything fits: automatic).
  for (i = 0; i < gpN; i++)
    gpMarca[i] = ns > 0 ? (unsigned char)nomeNaLista(F->gi[i].nome, sel, ns)
                        : (unsigned char)(F->cortada && F->gi[i].entra);
  fopAberto = 0; gpAberto = 1; gpAbriuEm = SDL_GetTicks();
}
static void gpAplicar(void) {
  const GFonteLtv *F = &ltvF[gpFonte];
  LtvPref *p = ltv_pref(F->chave, 1);
  const char **v = malloc(sizeof(char *) * (size_t)(gpN ? gpN : 1));
  int i, n = 0;
  if (p && v) {
    for (i = 0; i < gpN; i++) if (gpMarca[i]) v[n++] = F->gi[i].nome;
    ltv_pref_definir_grupos(p, v, n);
    ltv_pref_gravar();
    printf("[ltv] fonte=%s grupos escolhidos=%d\n", F->chave, n); fflush(stdout);
    if (fioVivo) recarregarPend = 1;
    else { estado = G_PARADO; ultTentativa = 0; iniciarCarga(); }
  }
  free(v);
  gpAberto = 0; focoFontes = 0;
}
// Keys of the selector; always consumed.
static void gpEvento(SDL_Keycode k, int repete, Uint32 agora) {
  int n = 2 + gpN;
  if (k == SDLK_UP)   { if (gpFoco > 0) gpFoco--; return; }
  if (k == SDLK_DOWN) { if (gpFoco + 1 < n) gpFoco++; return; }
  if (k == SDLK_PAGEUP) { gpFoco = gpFoco > 8 ? gpFoco - 8 : 0; return; }
  if (k == SDLK_PAGEDOWN) { gpFoco = gpFoco + 8 < n ? gpFoco + 8 : n - 1; return; }
  if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !repete && agora - gpAbriuEm > 350u) {
    if (gpFoco == 0) {
      int au; (void)gpConta(&au);
      gpAplicar();
    } else if (gpFoco == 1) memset(gpMarca, 0, (size_t)gpN);
    else {
      int i = gpFoco - 2;
      if (gpMarca[i]) gpMarca[i] = 0;
      else {
        int au, antes = gpConta(&au);
        int livre = au ? 0 : antes;   // o automatico some ao marcar: conta de zero
        if (livre + ltvF[gpFonte].gi[i].n <= gpCota()) gpMarca[i] = 1;
        else { gpAviso = 1; gpAvisoEm = agora; }
      }
    }
  }
}
// Teclas da barra. 1 = consumiu.
static int fontesEvento(SDL_Keycode k, Uint32 agora) {
  if (fopAberto) {
    if (k == SDLK_UP)   { if (fopFoco > 0) fopFoco--; return 1; }
    if (k == SDLK_DOWN) { if (fopFoco + 1 < fopItens()) fopFoco++; return 1; }
    if (k == SDLK_LEFT || k == SDLK_RIGHT) { fopMudar(k == SDLK_RIGHT ? 1 : -1); return 1; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { fopMudar(0); return 1; }
    return 1;
  }
  if (k == SDLK_LEFT)  { if (fontesCol > 0) fontesCol--; return 1; }
  if (k == SDLK_RIGHT) { if (fontesCol + 1 < fontesN()) fontesCol++; return 1; }
  if (k == SDLK_UP)    { focoFontes = 0; focoTopo = 1; topoCol = modoLista ? G_TOPO_LISTA : G_TOPO_CARTOES; return 1; }
  if (k == SDLK_DOWN)  { focoFontes = 0; focoValido(); return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (!fontesOkDesde) { fontesOkDesde = agora ? agora : 1; fontesOkLongo = 0; }
    return 1;
  }
  return 0;
}

// Both the primary row and Options dispatch the existing guide actions.
static void topoAcionar(int item) {
  if (item == G_TOPO_BUSCAR) buscaAbrir();
  else if (item == G_TOPO_CATEGORIAS) catAbrir(2, 0);
  else if (item == G_TOPO_OPCOES) { opcoesAberto = 1; opcoesFoco = G_TOPO_ADDONS; }
  else if (item == G_TOPO_ADDONS) painelAbrir();
  else if (item == G_TOPO_FILTROS) filtrosAbrir();
  else if (item == G_TOPO_DIAG) pedLivetvDiag = 1;
  else if (item == G_TOPO_LIMPAR) { limparConfirm = 1; limparFoco = 1; }
  else if (item == G_TOPO_PREVIEW) {
    previewLigado = !previewLigado;
    previewGravar();
    if (previewLigado) { previewUltLin = previewUltCol = -1; previewFocoMudou = 0; }
    else previewParar();
  }
  else if ((item == G_TOPO_LISTA) != modoLista) alternarModo();
}

void guia_evento(const SDL_Event *e) {
  if (!guia_visivel()) return;
#ifdef NV_TOUCH_UI
  if (toquerol_navegacao(e)) toqueGuiaRetomar();
#endif
  if (buscaEvento(e)) return;

  if (e->type == SDL_KEYUP) {
    SDL_Keycode k = e->key.keysym.sym;
    if (k == SDLK_UP || k == SDLK_DOWN) {
      dirSeg = 0;
      // Released the arrow that opened the panel: the list stays, with focus where it stopped.
      if (catAberto == 1) { catAberto = 2; catUlt = SDL_GetTicks(); }
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (okDesde && !okLongo) {
        if (ponteiro_ok_longo()) { GCanal *c = linhaItem(focoLin, focoCol); if (c) favAlternar(c); }
        else acaoOk();
      }
      okDesde = 0; okLongo = 0;
      if (fontesOkDesde && !fontesOkLongo && focoFontes && !fopAberto) {
        int ch = fontesCol;
        fontesEscolher(ch);
        focoFontes = 0;
      }
      fontesOkDesde = 0; fontesOkLongo = 0;
    }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  Uint32 agora = SDL_GetTicks();
  // A dica sai na primeira tecla; a tecla segue valendo.
  dicaDesde = 0;

  if (opcoesAberto) {
    if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
        k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
      opcoesAberto = 0; return;
    }
    if (k == SDLK_UP && opcoesFoco > G_TOPO_ADDONS) opcoesFoco--;
    if (k == SDLK_DOWN && opcoesFoco < G_TOPO_PREVIEW) opcoesFoco++;
    if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !e->key.repeat) {
      opcoesAberto = 0;
      topoAcionar(opcoesFoco);
    }
    return;
  }
  if (gpAberto) {
    if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
        k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) { gpAberto = 0; return; }
    gpEvento(k, e->key.repeat, agora);
    return;
  }
  // CONFIRMATION OF LIMPAR: only this layer takes keys while it is open.
  if (limparConfirm) {
    if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
        k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) { limparConfirm = 0; return; }
    if (k == SDLK_LEFT || k == SDLK_RIGHT) { limparFoco = !limparFoco; return; }
    if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !e->key.repeat) {
      limparConfirm = 0;
      if (limparFoco == 0) guia_limpar_lista();
    }
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    if (fopAberto) { fopAberto = 0; return; }
    if (focoFontes && !painel && !catAberto) { focoFontes = 0; return; }
    sair(); return;
  }
  // ON THE STRIP, BLUE OPENS THE FULL GUIDE (the channel on air shrinks to the preview; the app does it,
  // through guia_pediu_guia_cheio). The G_OVERLAY_REP_MS rest ignores the firmware repeat of the button
  // that OPENED the strip, otherwise holding blue would jump straight to the full guide.
  if (overlay && (k == SDLK_F10 || k == SDLK_MENU)) {
    overlay = 0; pedGuiaCheio = 1; return;
  }
  if (overlay && (k == SDLK_s || e->key.keysym.scancode == NV_SCANCODE_BLUE)) {
    if (agora - overlayDesde < G_OVERLAY_REP_MS) return;
    overlay = 0; pedGuiaCheio = 1; return;
  }
  // O resto da faixa: CIMA/BAIXO andam de canal em canal (atravessando as
  // categorias), ESQUERDA/DIREITA andam o tempo. OK tunes another channel
  // or opens the full guide on the playing channel. Every key delays hiding.
  if (overlay) {
    bandaUlt = agora;
    if (k == SDLK_UP || k == SDLK_DOWN) {
      if (agora - overlayDesde < G_OVERLAY_REP_MS && k == SDLK_DOWN) return;
      moverLista(k == SDLK_DOWN ? 1 : -1);
      return;
    }
    if (k == SDLK_LEFT)  { if (janelaDesl > 0) janelaDesl -= G_L_PASSO_MIN; return; }
    if (k == SDLK_RIGHT) { if (janelaDesl < G_L_DESL_MAX) janelaDesl += G_L_PASSO_MIN; return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      // Require a fresh press: the opening OK may repeat past the time guard.
      if (e->key.repeat || agora - overlayDesde < G_OVERLAY_REP_MS) return;
      if (!okDesde) { okDesde = agora; okLongo = 0; }
      return;
    }
    if (e->key.keysym.scancode == NV_SCANCODE_CH_UP ||
        e->key.keysym.scancode == NV_SCANCODE_CH_DOWN) {
      saltarCat(e->key.keysym.scancode == NV_SCANCODE_CH_UP ? -1 : 1);
      return;
    }
    return;
  }

  // The addons panel captures everything that is not Back (handled above).
  if (painel) { painelEvento(k, agora); return; }

  // O painel de categorias captura as setas e o OK enquanto aberto.
  if (catAberto) {
    catUlt = agora;
    if (k == SDLK_UP || k == SDLK_DOWN) {
      int dir = k == SDLK_DOWN ? 1 : -1;
      if (catAberto == 1) {
        // Holding: one step every G_CAT_PASSO_MS, not every repeat of the firmware (~130 ms), which would cross
        // ten sections in a blink.
        dirTick = agora;
        if (agora - ultNavCat >= G_CAT_PASSO_MS) { catMover(dir); ultNavCat = agora; }
      } else catMover(dir);
      return;
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_RIGHT) { catConfirmar(); return; }
    if (k == SDLK_LEFT) { catFechar(); return; }
    return;
  }

  // GREEN opens the Live TV diagnostic (`d` on the Mac keyboard). Outside the strip: over the video it is
  // zapping, and the new screen would stop the channel.
  if (!overlay && (e->key.keysym.scancode == G_SCANCODE_GREEN || k == SDLK_d)) {
    pedLivetvDiag = 1; return;
  }
  // YELLOW switches list and cards from anywhere. `l` on the Mac keyboard is the bench equivalent, as `s`
  // is for blue.
  if (e->key.keysym.scancode == G_SCANCODE_YELLOW || k == SDLK_l) {
    dirSeg = 0; catAberto = 0;
    alternarModo();
    return;
  }

  // LG controller CH+/- (scancodes 480/481 of SDL_webOS.h): inside the guide they skip CATEGORY, not channel:
  // it is the same reading as "holding" without requiring the gesture. In the .wgt, CH+ arrives as "s"
  // (tizen-shell.html), a fake blue, and CH- as a raw CH_DOWN.
  if (e->key.keysym.scancode == NV_SCANCODE_CH_UP ||
      e->key.keysym.scancode == NV_SCANCODE_CH_DOWN ||
      (!overlay && k == SDLK_s)) {
    focoTopo = 0;
    saltarCat(e->key.keysym.scancode == NV_SCANCODE_CH_UP ? -1 : 1);
    return;
  }

  if (fopAberto) { dirSeg = 0; fontesEvento(k, agora); return; }
  if (focoFontes && barraVisivel()) { dirSeg = 0; if (fontesEvento(k, agora)) return; }
  else focoFontes = 0;

  // Focus on the header: LEFT/RIGHT between the three controls, DOWN returns to the source bar (or the rows),
  // OK acts. UP does nothing.
  if (focoTopo) {
    dirSeg = 0;
    if (k == SDLK_LEFT)  { if (topoCol > 0) topoCol--; return; }
    if (k == SDLK_RIGHT) { if (topoCol + 1 < G_TOPO_PRIMARIOS) topoCol++; return; }
    if (k == SDLK_DOWN)  { focoTopo = 0; if (barraVisivel()) fontesEntrar(); return; }
    // Casa (2026-12-15): UP from the header goes up to the top bar (app.c opens it: quer_sair + a fresh UP). Same
    // conditions as sidebar_permitida() in app.c, otherwise quer_sair would send the person Home.
    if (k == SDLK_UP) {
      if (!e->key.repeat && ajustes_menu_topo() && !overlay && (!player_mini_ativo() || player_mini_no_guia_ativo()))
        querSair = 1;
      return;
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (!e->key.repeat) topoAcionar(topoCol);
      return;
    }
    return;
  }

  if (k == SDLK_UP || k == SDLK_DOWN) {
    int dir = (k == SDLK_DOWN) ? 1 : -1;
    int fresco = !e->key.repeat && !(dirSeg == k && agora - dirTick < G_REP_MS);
    // Only a fresh Up at the first channel may leave the channel list.
    if (dir < 0 && fresco && focoLin == 0 && (!modoLista || focoCol == 0)) {
      focoTopo = 1; focoFontes = 0;
      topoCol = modoLista ? G_TOPO_LISTA : G_TOPO_CARTOES;
      dirSeg = 0;
      return;
    }
    // Held Up/Down keep scrolling; the movement helpers clamp at the edges.
    // Casa (15/12/2026): the longer the arrow is held, the more rows per repeat (1, then 2 after 0.9 s, 3 after 1.8 s):
    // the scroll accelerates smoothly instead of crawling. The spring (and its lag cap) turn the larger steps into
    // continuous movement.
    // (a gap over 300 ms means taps, not a hold: no acceleration)
    if (fresco || !dirSeg || dirSeg != k || agora - dirTick > 300) dirDesde = agora;
    { Uint32 seg = agora - dirDesde;
      int passos = seg > 1800 ? 3 : seg > 900 ? 2 : 1, p;
      dirSeg = k;
      dirTick = agora;
      for (p = 0; p < passos; p++) { if (modoLista) moverLista(dir); else moverVertical(dir); } }
    return;
  }
  // Qualquer outra tecla desarma a direcao segurada.
  dirSeg = 0;

  // In list mode LEFT/RIGHT move the TIME WINDOW, half an hour per touch, up to 3 h ahead: the question
  // "what is on later" that the traditional grid answers and the card does not.
  //
  // LEFT WITH NOWHERE TO GO (first column, or time window already at "now") GOES UP TO THE HEADER
  // (Cards/List/Addons), from any row. Owner's request (21/09/2026): "if you want to change something you
  // have to go up the whole list". DOWN on the header returns to the row where it was.
  if (modoLista) {
    if (k == SDLK_LEFT)  { if (janelaDesl > 0 || janelaDesl > -passadoMax()) janelaDesl -= G_L_PASSO_MIN;
                           else { if (barraVisivel()) fontesEntrar(); else { focoTopo = 1; topoCol = G_TOPO_LISTA; } dicaUsou(); } return; }
    if (k == SDLK_RIGHT) { if (janelaDesl < G_L_DESL_MAX) janelaDesl += G_L_PASSO_MIN; return; }
  } else {
    if (k == SDLK_LEFT)  { if (focoCol > 0) focoCol--;
                           else { if (barraVisivel()) fontesEntrar(); else { focoTopo = 1; topoCol = G_TOPO_CARTOES; } dicaUsou(); } return; }
    if (k == SDLK_RIGHT) { if (focoCol + 1 < linhaN(focoLin)) focoCol++; return; }
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (!okDesde) { okDesde = agora; okLongo = 0; }
    return;
  }
}

// Ver o prototipo, junto de xtFalha.
static int xtAviso(char *sub, size_t tam) {
  XtreamConta c;
  long long agora = (long long)time(NULL);
  int a;
  if (!xtream_conta(&c)) return 0;
  a = xtream_conta_aviso(&c, agora);
  switch (a) {
    case XA_EXPIRADA:
      snprintf(sub, tam, i18n("%d canais · %d categorias · assinatura Xtream vencida"), nCanais, nCats);
      return 1;
    case XA_DESATIVADA: case XA_RECUSOU:
      snprintf(sub, tam, i18n("%d canais · %d categorias · conta Xtream desativada"), nCanais, nCats);
      return 1;
    case XA_TELAS_CHEIAS:
      snprintf(sub, tam, i18n("%d canais · %d categorias · telas do Xtream em uso (%d de %d)"),
               nCanais, nCats, c.conexoes, c.maxConexoes);
      return 1;
    case XA_VENCE_LOGO:
      snprintf(sub, tam, i18n("%d canais · %d categorias · o Xtream vence em %d dia(s)"),
               nCanais, nCats, (int)((c.expira - agora) / 86400) + 1);
      return 1;
    default: return 0;
  }
}

// --- which country the grid comes from (#158) ---------------------------------------
// The MANUAL CHOICE (Settings > Content > TV Guide) wins. In automatic mode, in this order, up to three countries:
//   1. the country prefix of the Xtream channels and categories ("RO: Pro TV", "RO | SPORT",
//      "|RO| Antena 1") or the country name in the category ("ROMANIA"), when it covers at least 5%
//      of the Xtream channels (and 10 channels). It is the most specific hint there is: it says where the
//      list the person subscribes to comes from, not where the person is.
//   2. the region of the metadata language ("ro-RO" -> RO, "pt-BR" -> BR);
//   3. the app language (Portuguese = the usual five, Romanian = RO).
// None of that = the usual five (epg_paises_definir("")), which is what whoever never touched it already saw.
typedef struct { const char *palavra, *pais; } GPaisPalavra;
static const GPaisPalavra PAIS_PALAVRA[] = {
  { "romania", "RO" }, { "rom\xc3\xa2nia", "RO" }, { "romana", "RO" }, { "romanian", "RO" },
  { "portugal", "PT" }, { "brasil", "BR" }, { "brazil", "BR" }, { "espana", "ES" },
  { "espa\xc3\xb1""a", "ES" }, { "spain", "ES" }, { "italia", "IT" }, { "italy", "IT" },
  { "france", "FR" }, { "deutschland", "DE" }, { "germany", "DE" }, { "turkey", "TR" },
  { "turkiye", "TR" }, { "greece", "GR" }, { "bulgaria", "BG" }, { "hungary", "HU" },
  { "magyar", "HU" }, { "serbia", "RS" }, { "croatia", "HR" }, { "hrvatska", "HR" },
  { "netherlands", "NL" }, { "nederland", "NL" }, { "albania", "AL" }, { "mexico", "MX" },
  { "argentina", "AR" }, { "united kingdom", "UK" },
};

static const char *paisDoTexto(const char *t, char buf[4]) {
  char low[96];
  size_t i;
  int k;
  epg_sem_prefixo(t, buf);
  if (buf[0] && epg_pais_existe(buf)) return buf;
  for (i = 0; t[i] && i < sizeof low - 1; i++)
    low[i] = (char)((t[i] >= 'A' && t[i] <= 'Z') ? t[i] + 32 : t[i]);
  low[i] = 0;
  for (k = 0; k < (int)(sizeof PAIS_PALAVRA / sizeof PAIS_PALAVRA[0]); k++)
    if (strstr(low, PAIS_PALAVRA[k].palavra)) return PAIS_PALAVRA[k].pais;
  return NULL;
}

static void epgPaisesEscolher(void) {
  char lista[24] = "";
  const char *manual = ajustes_epg_pais();
  int n = 0;
  #define ADD(c) do { if ((c) && (c)[0] && n < 3 && !strstr(lista, (c)) && epg_pais_existe(c)) { \
      size_t ln_ = strlen(lista); \
      snprintf(lista + ln_, sizeof lista - ln_, "%s%.2s", ln_ ? "," : "", (c)); n++; } } while (0)
  if (manual[0]) { epg_paises_definir(manual); return; }
  { // 1. hints from the Xtream list
    char cod[8][3]; int cont[8], nc = 0, nXt = 0, i, j;
    for (i = 0; i < nCanais; i++) {
      char b[4]; const char *p;
      if (!xtream_e_id(canais[i].id)) continue;
      nXt++;
      p = paisDoTexto(canais[i].nome, b);
      if (!p && canais[i].cat >= 0 && canais[i].cat < nCats) p = paisDoTexto(cats[canais[i].cat].nome, b);
      if (!p) continue;
      for (j = 0; j < nc && strcmp(cod[j], p); j++) {}
      if (j == nc) { if (nc == 8) continue; snprintf(cod[nc], 3, "%s", p); cont[nc++] = 0; }
      cont[j]++;
    }
    for (;;) {                                   // maior contagem primeiro
      int m = -1;
      for (j = 0; j < nc; j++) if (cont[j] > 0 && (m < 0 || cont[j] > cont[m])) m = j;
      if (m < 0) break;
      if (cont[m] >= 10 && cont[m] * 20 >= nXt) ADD(cod[m]);
      cont[m] = 0;
    } }
  { // 2. region of the metadata language
    const char *t = ajustes_tmdb_idioma();
    if (t && strlen(t) == 5 && t[2] == '-') { char r[3] = { t[3], t[4], 0 }; if (!strcmp(r, "GB")) snprintf(r, 3, "UK"); ADD(r); } }
  // 3. idioma do app
  if (ajustes_idioma() == IDIOMA_RO) ADD("RO");
  #undef ADD
  // Portuguese (and the pt-BR that the "of the interface" returns) falls back to the usual five without saying
  // so: BR alone would be less than what those already using it had.
  if (!strcmp(lista, "BR") || !strcmp(lista, "PT") || !strcmp(lista, "BR,PT") || !strcmp(lista, "PT,BR"))
    lista[0] = 0;
  epg_paises_definir(lista);
}

// --- channel EPG (M5: cascade, manual and coverage; M6: timezone) --------------------
// THE MANUAL CHOICE ("Escolher grade deste canal") applies per SOURCE:CHANNEL and is kept in
// ltv-epgmapa-p<N>.txt: "key TAB id TAB sourceOfGrid TAB idOfGrid" ("-" = no grid). It is the last word:
// it beats the id and the name.
#define G_MAX_MAPA 600
typedef struct { char chave[LTV_CHAVE]; char id[80]; char gf[LTV_CHAVE]; char gid[96]; } GMapa;
static GMapa mapa[G_MAX_MAPA]; static int nMapa, mapaPerfil = -999;
static void mapaNome(char *d, size_t n) {
  int p = perfis_ativo();
  if (p <= 0) snprintf(d, n, "ltv-epgmapa.txt"); else snprintf(d, n, "ltv-epgmapa-p%d.txt", p);
}
static void mapaLer(void) {
  char nome[48], *t, *q;
  if (mapaPerfil == perfis_ativo()) return;
  mapaPerfil = perfis_ativo();
  nMapa = 0;
  mapaNome(nome, sizeof nome);
  t = dados_ler(nome);
  for (q = t; q && *q && nMapa < G_MAX_MAPA; ) {
    char *fim = q + strcspn(q, "\n"), *c[4];
    int k = 0;
    if (*fim) *fim++ = 0;
    c[0] = q;
    while (k < 3 && (c[k + 1] = strchr(c[k], '\t'))) { *c[k + 1]++ = 0; k++; }
    if (k == 3) {
      snprintf(mapa[nMapa].chave, sizeof mapa[0].chave, "%s", c[0]);
      snprintf(mapa[nMapa].id, sizeof mapa[0].id, "%s", c[1]);
      snprintf(mapa[nMapa].gf, sizeof mapa[0].gf, "%s", c[2]);
      snprintf(mapa[nMapa].gid, sizeof mapa[0].gid, "%s", c[3]);
      nMapa++;
    }
    q = fim;
  }
  free(t);
}
static void mapaGravar(void) {
  static char buf[G_MAX_MAPA * 240];
  char nome[48];
  size_t u = 0;
  int i;
  for (i = 0; i < nMapa && u + 240 < sizeof buf; i++)
    u += (size_t)snprintf(buf + u, sizeof buf - u, "%s\t%s\t%s\t%s\n", mapa[i].chave, mapa[i].id,
                          mapa[i].gf, mapa[i].gid);
  buf[u] = 0;
  mapaNome(nome, sizeof nome);
  dados_gravar(nome, buf);
}
static GMapa *mapaDe(const GCanal *c) {
  int i;
  mapaLer();
  for (i = 0; i < nMapa; i++)
    if (!strcmp(mapa[i].id, c->id) && !strcmp(mapa[i].chave, chaveDo(c))) return &mapa[i];
  return NULL;
}
// gid NULL = back to automatic; "-" = no grid; otherwise the channel of the grid.
static void mapaDefinir(GCanal *c, const char *gf, const char *gid) {
  GMapa *m = mapaDe(c);
  if (!gid) {
    if (m) { int i = (int)(m - mapa); memmove(&mapa[i], &mapa[i + 1], sizeof mapa[0] * (size_t)(nMapa - i - 1)); nMapa--; }
  } else {
    if (!m) {
      if (nMapa >= G_MAX_MAPA) { memmove(mapa, mapa + 1, sizeof mapa[0] * (G_MAX_MAPA - 1)); nMapa--; }
      m = &mapa[nMapa++];
      snprintf(m->chave, sizeof m->chave, "%s", chaveDo(c));
      snprintf(m->id, sizeof m->id, "%s", c->id);
    }
    snprintf(m->gf, sizeof m->gf, "%s", gf ? gf : "");
    snprintf(m->gid, sizeof m->gid, "%s", gid);
  }
  mapaGravar();
  c->epg = -1;
  printf("[ltv] grade de um canal da fonte %s: %s\n", chaveDo(c),
         !gid ? "automatica" : !strcmp(gid, "-") ? "nenhuma (escolha)" : "escolhida a mao");
  fflush(stdout);
}

// Resolves and keeps the index of the grid. -2 marks "no real grid" so it is not queried again on every frame.
static int epgDo(GCanal *c) {
  if (c->epg == -1) {
    GMapa *m;
    int met = EPG_M_NENHUM;
    m = mapaDe(c);
    if (m && !strcmp(m->gid, "-")) { c->epg = -2; c->epgMetodo = EPG_M_MANUAL; return -2; }
    if (m && (c->epg = epg_achar(m->gf, m->gid)) >= 0) { c->epgMetodo = EPG_M_MANUAL; return c->epg; }
    c->epg = epg_casar(chaveDo(c), c->epgId, c->tvgNome, c->nome, &met);
    c->epgMetodo = (short)met;
    if (c->epg < 0) {
      int estadoFonte=epg_fonte_estado(chaveDo(c));
      // Casa (11/12/2026): remember the miss; the next grid publication bumps epg_revisao() and clears it. Without it,
      // every visible channel with no match redid the fuzzy match (thousands of strcmp) on every frame.
      if (estadoFonte == EPG_FALHOU) { c->epg = -2; return -2; }
      if (estadoFonte != EPG_PRONTO) return -1;
      c->epg = -2;
    }
  }
  return c->epg;
}

// THE SOURCE'S TIMEZONE (M6): a provider grid with a shifted time (the classic "everything 1 h ahead", or
// 5-8 h on a panel from another continent). The person sets it per source in the source's options; the grid
// keeps the epoch and the offset applies to the query and to the answer.
static int fusoDe(const GCanal *c) {
  return c->fonte >= 0 && c->fonte < nLtvF ? ltvF[c->fonte].fusoS : 0;
}
static void fusoAplicar(EpgProg *p, int off) { if (off) { p->ini += off; p->fim += off; } }

// THE GRID OF A CHANNEL, whatever its origin (#158): first the XMLTV (epg.c: provider, epgshare01 of the
// country), and, for an Xtream channel that did not match it, the short grid of the panel itself (xtepg.c).
static int xtCurta(GCanal *c) {
  if (!xtream_e_id(c->id)) return 0;
  xtepg_querer(c->id);
  return 1;
}
static int gAgora(GCanal *c, time_t t, EpgProg *p) {
  int epg = epgDo(c), off = fusoDe(c), r;
  if (epg >= 0) r = epg_agora(epg, t - off, p);
  else r = xtCurta(c) && xtepg_agora(c->id, t - off, p);
  if (r) fusoAplicar(p, off);
  return r;
}
static int gProximo(GCanal *c, time_t t, int k, EpgProg *p) {
  int epg = epgDo(c), off = fusoDe(c), r;
  if (epg >= 0) r = epg_proximo(epg, t - off, k, p);
  else r = xtCurta(c) && xtepg_proximo(c->id, t - off, k, p);
  if (r) fusoAplicar(p, off);
  return r;
}
// 0 = available, -1 = pending, -2 = no schedule, -3 = failed.
static int gEstadoGrade(GCanal *c) {
  int epg = epgDo(c);
  if (epg >= 0) return 0;
  if (xtCurta(c)) {
    if (xtepg_tem(c->id)) return 0;
    int estadoCurto = xtepg_estado(c->id);
    if (estadoCurto == XTEPG_CARREGANDO) return -1;
    if (estadoCurto == XTEPG_FALHOU) return -3;
    if (estadoCurto == XTEPG_VAZIO) return -2;
  }
  return epg_fonte_estado(chaveDo(c)) == EPG_FALHOU ? -3 : epg;
}
static int gFaixaDesde(GCanal *c, time_t de, time_t ate, int pular, EpgProg *out, int cap) {
  int epg = epgDo(c), off = fusoDe(c), n;
  if (epg >= 0) n = epg_faixa_desde(epg, de - off, ate - off, pular, out, cap);
  else n = xtCurta(c) ? xtepg_faixa_desde(c->id, de - off, ate - off, pular, out, cap) : 0;
  for (int i = 0; out && i < n && i < cap; i++) fusoAplicar(&out[i], off);
  return n;
}
static int gFaixa(GCanal *c, time_t de, time_t ate, EpgProg *out, int cap) {
  int epg = epgDo(c), off = fusoDe(c), n, i;
  if (epg >= 0) n = epg_faixa(epg, de - off, ate - off, out, cap);
  else n = xtCurta(c) ? xtepg_faixa(c->id, de - off, ate - off, out, cap) : 0;
  for (i = 0; out && i < n && i < cap; i++) fusoAplicar(&out[i], off);
  return n;
}

// GRID COVERAGE PER SOURCE (M5/M6): in the background, a few channels per frame (the prefix rules scan the
// whole grid), until the whole list is resolved. Then ONE [ltv] line per source comes out: channels, grid in %,
// by method, age of the grid, timezone. It is the number that measures the plan's changes.
static int cobCursor, cobFeita;
static void epgCoberturaZerar(void) {
  int i, k;
  cobCursor = 0; cobFeita = 0;
  for (i = 0; i < nLtvF; i++) {
    ltvF[i].epgResolvidos = ltvF[i].epgCom = 0;
    for (k = 0; k <= EPG_M_MANUAL; k++) ltvF[i].epgPor[k] = 0;
  }
}
static void epgCoberturaPasso(Uint32 orcamentoMs) {
  Uint32 t0;
  int i;
  if (cobFeita || epg_estado() != EPG_PRONTO || estado != G_PRONTO || !nCanais) return;
  t0 = SDL_GetTicks();
  while (cobCursor < nCanais && SDL_GetTicks() - t0 < orcamentoMs) {
    GCanal *c = &canais[cobCursor++];
    int e = epgDo(c);
    if (c->fonte < 0 || c->fonte >= nLtvF) continue;
    ltvF[c->fonte].epgResolvidos++;
    if (e >= 0 && epg_total(e) > 0) {
      ltvF[c->fonte].epgCom++;
      if (c->epgMetodo >= 0 && c->epgMetodo <= EPG_M_MANUAL) ltvF[c->fonte].epgPor[c->epgMetodo]++;
    }
  }
  if (cobCursor < nCanais) return;
  cobFeita = 1;
  { EpgFonteInfo inf[EPG_MAX_EXTRAS];
    int ni = epg_fontes_info(inf, EPG_MAX_EXTRAS);
    for (i = 0; i < nLtvF; i++) {
      GFonteLtv *F = &ltvF[i];
      int pct = F->nCanais ? F->epgCom * 100 / F->nCanais : 0, k;
      const char *grade = "epgshare01";
      long idade = -1;
      for (k = 0; k < ni; k++)
        if (!strcmp(inf[k].chave, F->chave)) {
          grade = inf[k].ok ? (inf[k].deCache ? "provedor(cache)" : "provedor") : "provedor(falhou)";
          idade = inf[k].idadeS;
        }
      // Health: cache list or a nearly empty grid on a provider with a grid = amber.
      if (F->saude == LTV_SAUDE_OK && (F->deCache || (strncmp(grade, "epgshare", 8) && pct < 20)))
        F->saude = LTV_SAUDE_DEGRADADA;
      printf("[ltv] fonte=%s tipo=%s canais=%d grupos=%d grade=%d%% (id %d, nome %d, apelido %d, manual %d) "
             "fonte_grade=%s idade=%ldh fuso=%+dmin%s\n",
             F->chave, ltv_tipo_nome(F->tipo), F->nCanais, F->nGrupos, pct, F->epgPor[EPG_M_ID],
             F->epgPor[EPG_M_NOME], F->epgPor[EPG_M_ALIAS], F->epgPor[EPG_M_MANUAL], grade,
             idade >= 0 ? idade / 3600 : 0, F->fusoS / 60, F->cortada ? " cortada" : "");
    }
    fflush(stdout); }
}

// When the EPG grid is (re)published, the stored indexes die: replacing the whole vector turns every
// index back into -1.
static int epgRev;
static unsigned epgVista;
static void epgPasso(void) {
  // Trocou o pais em Ajustes com o guia aberto: refaz a escolha (o epg_passo
  // abaixo ve a troca e recarrega).
  { static char ultimo[4] = "?";
    if (strcmp(ultimo, ajustes_epg_pais())) {
      snprintf(ultimo, sizeof ultimo, "%s", ajustes_epg_pais());
      epgPaisesEscolher();
    } }
  epg_passo();
  xtepg_passo();
  GCanal *canalFoco = linhaItem(focoLin, focoCol);
  if (canalFoco) xtepg_priorizar(canalFoco->id);
  if (epgVista != epg_revisao()) {
    epgRev++;
    for (int i = 0; i < nCanais; i++) canais[i].epg = -1;
    epgCoberturaZerar();
  }
  epgVista = epg_revisao();
  epgCoberturaPasso(3);
}

// Vertical position (before the scroll) of channel `c` in row `l` in list mode, and the total height.
// Rows of unequal height prevent the closed count that the cards mode uses.
static float listaYDe(int l, int c) {
  float y = 0.0f;
  for (int i = 0; i < l; i++) y += G_L_HEAD + (float)linhaN(i) * G_L_ROW;
  return y + G_L_HEAD + (float)c * G_L_ROW;
}
static float listaAltura(void) {
  float y = 0.0f;
  for (int i = 0; i < nLinhas(); i++) y += G_L_HEAD + (float)linhaN(i) * G_L_ROW;
  return y;
}

// Position of each item in the addons panel, relative to the top of the list. The fixed numbers are the
// height of the section label (36) and, in the second section, the gap (28) + label (36) + the two-line
// sentence about curation (60). desenharPainelAddons uses the same arithmetic: change it here and there.
static float paItemY(int i) {
  int n = paN;
  if (paModo == 1) {
    if (fNivel || i < 3) return 36.0f + (float)i * G_PF_ROW;
    return 36.0f + 3.0f * G_PF_ROW + 28.0f + 36.0f + (float)(i - 3) * G_PF_ROW;
  }
  if (i < n) return 36.0f + (float)i * G_PA_ROW;
  return 36.0f + (float)n * G_PA_ROW + 28.0f + 36.0f + 60.0f + (float)(i - n) * G_PA_ROW_REC;
}
#define G_PA_LISTA_Y 200.0f
// Base of the scrollable content of the panel (last item + its height).
static float paFim(void) {
  int n = painelN();
  if (n <= 0) return 0.0f;
  return paItemY(n - 1) + (paModo == 1 ? G_PF_ROW : nRec > 0 ? G_PA_ROW_REC : G_PA_ROW);
}

void guia_sugestoes_mudaram(void) {
  if (fioVivo) { cargaCancelada = 1; recarregarPend = 1; }
  else { estado = G_PARADO; ultTentativa = 0; }
}

// Settings changed the M3U lists / XMLTV guides by URL (M9): what is already on screen reloads so the new
// source comes in (or the removed one leaves). With no list loaded there is nothing to redo: the next load
// already reads the URLs.
void guia_fontes_mudaram(void) {
  ltv_urls_carregar(perfis_ativo());
  if (nCanais <= 0 && estado == G_PARADO) return;
  if (fioVivo) recarregarPend = 1;
  else { estado = G_PARADO; ultTentativa = 0; iniciarCarga(); }
}

// Explicit reset: discard this profile's lists, then reload configured sources.
void guia_limpar_lista(void) {
  char nome[48], *t, *p;
  int i;
  if (fioVivo) cargaCancelada = 1;
  cacheNomeIndice(nome, sizeof nome);
  t = dados_ler(nome);
  if (t) {
    for (p = t; *p; ) {
      char ch[LTV_CHAVE];
      size_t k = strcspn(p, "\r\n");
      if (k && k < sizeof ch) {
        memcpy(ch, p, k); ch[k] = 0;
        cacheFonteApagar(ch);
      }
      p += k; while (*p == '\r' || *p == '\n') p++;
    }
    free(t);
  }
  for (i = 0; i < nLtvF; i++) cacheFonteApagar(ltvF[i].chave);
  cacheNomeIndice(nome, sizeof nome);
  dados_gravar(nome, "");
  fontesLtvSoltar(ltvF, nLtvF); nLtvF = 0;
  nCanais = nCats = 0;
  filtro = G_FILTRO_TODAS; filtroChave[0] = 0;
  fopAberto = gpAberto = 0;
  assinaturaPublicada = 0;
  empacotar(); focoValido();
  epg_extras_definir(NULL, 0);
  xtepg_limpar();
  if (fioVivo) recarregarPend = 1;
  else { estado = G_PARADO; ultTentativa = 0; iniciarCarga(); }
}

int guia_atualizando_lista(void) {
  return recargaDoPainel && !painel && (fioVivo || recarregarPend);
}

static void drenarCarga(void) {
  if (atomic_load_explicit(&pendPronto, memory_order_acquire)) {
    int atual = cargaAtual();
    if (sInventarioCat[0]) {
      if (atual && painel && paModo == 1 && fNivel &&
          !strcmp(fCatNome, sInventarioCat) && !strcmp(fInventarioCat, sInventarioCat) &&
          sInventarioInicio == fInventarioInicio && sNInventario > 0) {
        fN = 0;
        for (int i = 0; i < sNInventario; i++) {
          const GInventario *v = &sInventario[i];
          fCanalAdd(v->fonte, v->id, v->nome);
        }
        for (int i = 0; i < fN; i++)
          fIt[i].oculto = guiafiltro_canal_oculto_fonte(&fltLive, fIt[i].fonte, fIt[i].id);
        fProximo = sInventarioMais ? -(sInventarioInicio + sNInventario + 1) : 0;
        if (fProximo) {
          snprintf(fIt[fN].nome, sizeof fIt[fN].nome, "%s", i18n("Carregar mais"));
          fIt[fN++].n = -1;
        }
        paFoco = 0; paRol = paVelRol = 0.0f;
      }
      if (!strcmp(fInventarioCat, sInventarioCat) && sInventarioInicio == fInventarioInicio)
        fInventarioCat[0] = 0;
      sInventarioCat[0] = 0;
      stagingZerar();
      sOk = nLtvF > 0;
    } else if (atual) {
      publicar();
      if (painel && paModo == 1) {
        int item = fNivel ? paFoco : paFoco - 3;
        GFItem foco = {0};
        if (item >= 0 && item < fN) foco = fIt[item];
        if (fNivel) fMontarCanais(fCatNome);
        else fMontarCats();
        for (int i = 0; i < fN; i++) {
          if (fNivel ? (!strcmp(fIt[i].fonte, foco.fonte) && !strcmp(fIt[i].id, foco.id)) :
                       !strcmp(fIt[i].nome, foco.nome)) {
            paFoco = fNivel ? i : 3 + i;
            break;
          }
        }
        if (paFoco >= painelN()) paFoco = painelN() - 1;
        if (paFoco < 0) paFoco = 0;
      }
    }
    // The drawing decides: a failed load stays G_FALHOU, and it is what makes guia_carregar try again.
    estado = atual ? (sOk ? G_PRONTO : G_FALHOU) : G_PARADO;
    atomic_store_explicit(&pendPronto, 0, memory_order_relaxed);
    fioVivo = 0;
    if (atual) {
      focoValido();
      if (painel && paModo == 0) painelMontar();   // sabe[] changed: whoever does not provide channels leaves
    }
  }
}

void guia_atualizar(float dt, Uint32 agora) {
#ifdef NV_TOUCH_UI
  if (!telefoneui_ativo()) toqueLimpar();
#endif
  if (guia_visivel()) gTopoMedir();
  entrada = anim_mola(entrada, guia_visivel() ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  int prontoPend = atomic_load_explicit(&pendPronto, memory_order_acquire);
  if (recargaDoPainel && !fioVivo && !recarregarPend && !prontoPend) recargaDoPainel = 0;
  int escolha=ajustes_guia_fonte();
  if(fonteAtual!=escolha) { fonteAtual=escolha; vistaMontar(); focoValido(); }
  drenarCarga();
  // Configuration changed outside the guide (including an account pull): removes now.
  for (int i = nLtvF - 1; i >= 0; i--)
    if (!chaveConfigurada(ltvF[i].chave)) guia_fonte_esquecer(ltvF[i].chave);
  // The addons panel asked for a reload while the thread was still alive: now that it has ended, it goes.
  if (recarregarPend && !fioVivo) {
    recarregarPend = 0; estado = G_PARADO; ultTentativa = 0; iniciarCarga();
  }
  // PREVIEW: applies the URL the thread fetched (on the draw thread, never on the network thread) and starts the
  // preview when focus rests on a new channel.
  // The app may open the band after capturing this frame's timestamp.
  if (overlay && (Sint32)(agora - bandaUlt) > (Sint32)G_B_OCIOSO_MS) { overlay = 0; okDesde = 0; }
  // O foco mudou de canal: o relogio do descanso recomeca.
  { static int ul = -1, uc = -1;
    if (focoLin != ul || focoCol != uc) { ul = focoLin; uc = focoCol; previewFocoMudou = agora; } }
  // With the preview ON the focus rest changes what plays, including with an adopted channel on air (limited
  // account: the app closes the session before opening the new one: one connection only). Preview off: the
  // channel on air stays.
  if (aberta && !overlay && previewLigado && !player_aberto() &&
      nCanais > 0 && (estado == G_PRONTO || estado == G_BAIXANDO) &&
      (focoLin != previewUltLin || focoCol != previewUltCol) &&
      agora - previewFocoMudou >= G_PREVIEW_ESPERA_MS) {
    GCanal *c = linhaItem(focoLin, focoCol);
    previewUltLin = focoLin; previewUltCol = focoCol;
    if (c && c->id[0] && strcmp(c->id, previewId)) previewPedir(c);
  }
  if (!guia_visivel()) { buscaFechar(); return; }
  buscaAtualizar(dt, agora);

  for (int i = 0; i < G_TOPO_N; i++)
    animTopo[i] = anim_mola(animTopo[i], focoTopo && topoCol == i ? 1.0f : 0.0f,
                            dt, NV_MOLA_FOCO);

  { GCanal *hc = linhaItem(focoLin, focoCol);
    const char *id = hc ? hc->id : "";
    if (strcmp(id, heroId)) {
      snprintf(heroId, sizeof heroId, "%s", id);
      // Casa (2026-12-15): no dip to 40% on every channel change: the owner's rule is no fades, the text just changes.
    }
    heroA = anim_mola(heroA, 1.0f, dt, 16.0f); }

  // List mode scroll: the focused row stays ONE line from the top (the grid below the hero shows five; two lines of
  // context above left the focus almost at the footer), with its category header visible when it is the first.
  if (modoLista && nLinhas() > 0) {
    float areaH = G_L_BASE - G_L_TOPO;
    float alvo = listaYDe(focoLin, focoCol) - G_L_HEAD - 1.0f * G_L_ROW;
    // +G_L_FADE: the last channel stops ABOVE the bottom fade, not under it (see guia_desenhar).
    float maxY = listaAltura() + G_L_FADE - areaH;
    if (maxY < 0.0f) maxY = 0.0f;
    if (alvo > maxY) alvo = maxY;
    if (alvo < 0.0f) alvo = 0.0f;
#ifdef NV_TOUCH_UI
    if (!toquerol_livre(&toqueLista))
#endif
      rolL = anim_mola2(&velL, rolL, alvo, dt, NV_MOLA_SCROLL);
    // Casa (15/12/2026): holding the arrow the spring lags behind a target that keeps moving; cap the lag so the
    // focused row never slides off the visible area (time-based spring, so it is the same at any frame rate).
    // Casa (2026-12-15): only while the arrow is HELD (dirSeg): a single far jump (opening on a distant channel, a new
    // filter) must glide, not snap to 3 rows away; and never during free touch scrolling.
    if (dirSeg
#ifdef NV_TOUCH_UI
        && !toquerol_livre(&toqueLista)
#endif
       ) { float lag = G_ROL_ATRASO_MAX * G_L_ROW;
      if (rolL < alvo - lag) rolL = alvo - lag;
      if (rolL > alvo + lag) rolL = alvo + lag; }
    // The focus surface follows the focused row, a little faster than the scroll, so it glides row to row.
    { float ay = listaYDe(focoLin, focoCol);
      if (!focoSupOk || fabsf(ay - focoSupY) > 8.0f * G_L_ROW) { focoSupY = ay; focoSupV = 0.0f; focoSupOk = 1; }
      else focoSupY = anim_mola2(&focoSupV, focoSupY, ay, dt, 16.0f); }
  }
  // Casa (15/12/2026): the time window slides: janelaVis chases the integer janelaDesl (full grid only; the strip stays on janelaIni).
  if ((modoLista || overlay) && fabsf(janelaVis - (float)janelaDesl) > 0.01f) {
    if (fabsf((float)janelaDesl - janelaVis) > 4.0f * G_L_PASSO_MIN) { janelaVis = (float)janelaDesl; janelaVelVis = 0.0f; }
    else janelaVis = anim_mola2(&janelaVelVis, janelaVis, (float)janelaDesl, dt, 11.0f);
  } else { janelaVis = (float)janelaDesl; janelaVelVis = 0.0f; }

  if (painel) {
    float areaH = NV_TELA_H - 80.0f - G_PA_LISTA_Y;
    float alvo = paItemY(paFoco) - areaH * 0.4f;
    float maxY = paFim() - areaH;
    if (maxY < 0.0f) maxY = 0.0f;
    if (alvo > maxY) alvo = maxY;
    if (alvo < 0.0f) alvo = 0.0f;
#ifdef NV_TOUCH_UI
    if (!toquerol_livre(&toqueAddon))
#endif
      paRol = anim_mola2(&paVelRol, paRol, alvo, dt, NV_MOLA_SCROLL);
  }

  epgPasso();
  // The catalog may have arrived AFTER the opening (discovery still building the rows): try again until a channel
  // source appears.
  //
  // THE RETRY CANNOT DEPEND ON `nFontes`, and that gate was the problem. descobrirFontes() reads only the PUBLISHED
  // ROWS of the home, and the FrostView channel catalog does not become a row: it is found by the manifest probe,
  // which only runs INSIDE the load thread (iniciarCarga itself says so: "sem portaria por nFontes"). So, with the
  // first load having happened before the account's addons arrived, it stayed like that forever:
  //   [guia] 0 canais em 0 categorias
  // and the screen saying "o guia precisa de um addon de canais", with FrostView installed and answering 200.
  // MEASURED on the LG: reopening the guide did not fix it, because nothing here called the load again.
  //
  // Retry missing/failed catalogs every 10 s while visible. Successful filtered
  // emptiness stays ready until configuration changes or an explicit refresh.
  if (!nCanais && estado != G_PRONTO && estado != G_BAIXANDO &&
      (!ultTentativa || agora - ultTentativa > G_RETENTAR_MS)) {
    ultTentativa = agora ? agora : 1;
    descobrirFontes();
    iniciarCarga();
  }

  // Timeout of the skip-category mode and of the held direction. The firmware does not guarantee KEYUP, so silence
  // is what counts.
  if (dirSeg && agora - dirTick > G_REP_MS) dirSeg = 0;
  // The firmware does not guarantee KEYUP: G_REP_MS of silence on the arrow that opened the panel by holding counts
  // as a release.
  if (catAberto == 1 && !dirSeg) { catAberto = 2; catUlt = agora; }
  if (catAberto == 2 && catUlt && agora - catUlt > G_CAT_OCIOSO_MS) catFechar();
  catAnim = anim_mola(catAnim, catAberto ? 1.0f : 0.0f, dt, 12.0f);
  if (catAberto || catAnim > 0.01f) {
    float areaH = G_CAT_BASE - G_CAT_TOPO;
    float alvo = (float)catFoco * G_CAT_ROW - (areaH - G_CAT_ROW) * 0.5f;
    float maxY = (float)nLinhas() * G_CAT_ROW - areaH;
    if (maxY < 0.0f) maxY = 0.0f;
    if (alvo > maxY) alvo = maxY;
    if (alvo < 0.0f) alvo = 0.0f;
#ifdef NV_TOUCH_UI
    if (!toquerol_livre(&toqueCat)) {
#endif
      if (catAnim < 0.02f) { catRol = alvo; catVelRol = 0.0f; }
      else catRol = anim_mola2(&catVelRol, catRol, alvo, dt, NV_MOLA2_SCROLL);
#ifdef NV_TOUCH_UI
    }
#endif
  }

  // HELD OK = favorite.
  // Held OK on a source chip: the source's options (All/Favorites do not have them).
  if (fontesOkDesde && !fontesOkLongo && agora - fontesOkDesde >= NV_HOLD_MS) {
    fontesOkLongo = 1;
    if (focoFontes && fontesCol >= 2) { fopAberto = 1; fopModo = FOP_FONTE; fopFoco = 0; }
  }
  if (!okLongo && segurar_venceu(agora, okDesde, "guia")) {
    GCanal *c = linhaItem(focoLin, focoCol);
    // On the strip over the video, a held OK keeps being the favorite; on the full guide it opens the channel's
    // options (Favorite, Choose grid).
    if (c && overlay) favAlternar(c);
    else if (c) fopCanalAbrir(c);
    okLongo = 1;
  }

  // Vertical scroll of the cards: with the hero on top there is room for ONE whole row and the header of the next,
  // so the focused row anchors at the top of the area. The full channel info is already in the hero; what the row
  // below needs to say is only "there is more".
  { float alvo = (float)focoLin * G_PASSO_Y;
    float maxY = (float)(nLinhas() - 1) * G_PASSO_Y;
    if (maxY < 0.0f) maxY = 0.0f;
    if (alvo > maxY) alvo = maxY;
    if (alvo < 0.0f) alvo = 0.0f;
#ifdef NV_TOUCH_UI
    if (!toquerol_livre(&toqueGradeY))
#endif
      rolY = anim_mola2(&velY, rolY, alvo, dt, NV_MOLA_SCROLL); }
  // Horizontal scroll of the focused row.
  { int l = focoLin;
    float passo = G_CARD_W + G_GAP_X;
    float alvo = (float)focoCol * passo - G_AREA_W * 0.5f + G_CARD_W * 0.5f;
    if (alvo < 0.0f) alvo = 0.0f;
#ifdef NV_TOUCH_UI
    if (!toquerol_livre(toqueXde(l)))
#endif
      *rolXde(l) = anim_mola(*rolXde(l), alvo, dt, 14.0f); }
}

// --- desenho ---------------------------------------------------------------------
static void fmtHora(time_t t, char *dst, size_t n) {
  struct tm lt; localtime_r(&t, &lt);
  hora_tela(dst, n, &lt);
}

// The channel card: logo + name on top, "now" with a progress bar and the next one below. With no real grid the
// channel shows as "AO VIVO": the truth, instead of an invented program.
// THE CHANNEL CARD HAS TWO COLORS, AND ONLY TWO: owner's decision (16/09), looking at the HBO Max capture: "remove
// the border when it is not selected" and "change the channel logo background, leave only black and white, and the
// selected one will also be one or the other".
//
//   not focused:  card ALMOST BLACK, logo and text WHITE
//   focused:      card WHITE,        logo and text ALMOST BLACK
//
// WHAT WAS REMOVED, and why. There was a 92x92 TILE behind the logo, painted in a color derived from the logo itself
// (average of the border or luminance). It was the "border" of the complaint: around the black HBO mark there was a
// light square that belonged to nothing. The derived color also made each card a different background, the opposite
// of "only black and white". There is no tile anymore: the logo is drawn directly on the card, in both states.
//
// THE LOGO DRAWING TRAP. GFX_TEXTO preserves the texture's RGB; GFX_MARCA takes the SHAPE from the ALPHA and paints
// it in the passed color (see gfx.h). Only MARCA makes a one-color logo, but if the file has no cutout (its own opaque
// background), the alpha is full and MARCA would draw a SOLID BLOCK in place of the mark. tex_cor_fundo already tells
// the two cases apart: it returns 1 when the border is opaque. A cut-out logo goes through MARCA and stays one color;
// a logo with its own background keeps going through TEXTO, with the background it already comes with: tinting it
// would erase the mark, which is worse than a black square on a black card (which, on HBO, is exactly the right result).
#define G_LOGO_CLARO 0.965f
#define G_LOGO_ESC   0.08f

// Initials of the channel for the waiting tile: the first letter of the first two words ("Telecine Action" -> "TA",
// "GNT" -> "GN"), whole in UTF-8. A word that starts with a digit counts too ("Canal 24h" -> "C2").
static void iniciaisDe(const char *nome, char *dst, size_t tam) {
  size_t n = 0;
  int palavras = 0, noInicio = 1;
  const unsigned char *p = (const unsigned char *)(nome ? nome : "");
  dst[0] = 0;
  for (; *p && palavras < 2; p++) {
    if (*p == ' ' || *p == '-' || *p == '.' || *p == '|') { noInicio = 1; continue; }
    if (noInicio) {
      int k = (*p < 0x80) ? 1 : (*p >= 0xF0) ? 4 : (*p >= 0xE0) ? 3 : 2, j;
      if (n + (size_t)k >= tam) break;
      if (*p < 0x80) dst[n++] = (char)((*p >= 'a' && *p <= 'z') ? *p - 32 : *p);
      else for (j = 0; j < k && p[j]; j++) dst[n++] = (char)p[j];
      p += k - 1;
      palavras++;
      noInicio = 0;
    }
  }
  // A one-word name only gets the second letter, so the tile does not end up with a lone character ("GNT" -> "GN").
  if (palavras == 1 && nome) {
    const unsigned char *q = (const unsigned char *)nome;
    while (*q == ' ') q++;
    if (q[0] && q[0] < 0x80 && q[1] && q[1] < 0x80 && q[1] != ' ' && n + 1 < tam)
      dst[n++] = (char)((q[1] >= 'a' && q[1] <= 'z') ? q[1] - 32 : q[1]);
  }
  dst[n] = 0;
}

// Draws the channel logo CENTERED in the box `cx`, with no tile, fitting in maxW x maxH. `tom` is the logo color of
// ONE TONE only (light on a dark surface, dark on a light surface). Channel logos are almost always wide (3:1, 4:1);
// the square box of desenharLogo made them tiny in the grid.
//
// THREE PATHS, and the third is the fix of 25/09/2026:
//   - opaque border (own background): GFX_ARTE, the file as it came, rounded corners;
//   - transparent border and ONE TONE (silhouette): GFX_MARCA, the alpha shape painted in `tom`: the owner's
//     rule of 16/09, logo white or black;
//   - transparent border and SEVERAL TONES: GFX_TEXTO, the file as it came. This is the logo on a TILE (light
//     rounded square, the dark mark inside, a transparent margin around it), the format of most IPTV logo packs.
//     By its alpha shape it turned into a flat CREAM SQUARE: the "white logos" in the owner's photo on the C9.
//     The log said ok=1 for these downloads: the image arrived; what erased it was the drawing.
//
// WITHOUT TEXTURE (downloading, or the logo server failed: the C9 log shows "corpo curto" from 24horas.cc and imgur,
// and "sem corpo" from watchplay) the spot is a discreet DARK tile with the channel's initials. Never a light block.
// PUBLIC (guia.h) since 29/09/2026: the live player OSD, the zapping banner and the error card draw the channel mark
// from HERE, so the channel looks the same in the guide and in the player (no tile, white when cut out).
void guia_logo_desenhar(const char *logo, const char *nome, GfxRect cx,
                        float maxW, float maxH, float tom, float a) {
  GLuint t = 0;
  float ap = 0.0f, w, h, fr, fg, fb;
  if (logo && logo[0]) {
    t = tex_obter_larg(logo, cx.w);
    ap = tex_aspecto(logo);
  }
  if (!t || ap <= 0.0f) {
    char ini[16];
    float lado = maxH < maxW ? maxH : maxW;
    GfxRect az = { cx.x + (cx.w - lado) * 0.5f, cx.y + (cx.h - lado) * 0.5f, lado, lado };
    int claro = tom < 0.5f;   // superficie clara (cartao em foco): azulejo claro
    TxtLinha l;
    iniciaisDe(nome ? nome : "", ini, sizeof ini);
    if (claro) gfx_cor(az, 0.22f, 0.0f, 0.0f, 0.0f, 0.10f * a);
    else       gfx_cor(az, 0.22f, 1.0f, 1.0f, 1.0f, 0.075f * a);
    if (ini[0]) {
      l = claro ? txt_linha_corta(lado >= 80.0f ? TXT_HEADLINE : TXT_PG_ROTULO, ini, 70, 72, 80, 255, lado - 8.0f)
                : txt_linha_corta(lado >= 80.0f ? TXT_HEADLINE : TXT_PG_ROTULO, ini, 150, 153, 162, 255, lado - 8.0f);
      txt_desenhar_alpha(l, az.x + (az.w - (float)l.w) * 0.5f, az.y + (az.h - (float)l.h) * 0.5f, a);
    }
    return;
  }
  w = maxW; h = w / ap;
  if (h > maxH) { h = maxH; w = h * ap; }
  { GfxRect lr = { cx.x + (cx.w - w) * 0.5f, cx.y + (cx.h - h) * 0.5f, w, h };
    gfx_tex_aspect_atual = 0.0f;
    // A LOGO WITH ITS OWN BACKGROUND IS A SQUARE, and a square inside a rounded card shows up: that is what the owner
    // saw on HBO Max. GFX_ARTE is GFX_TEXTO with the corner mask: same RGB, same alpha, only cut. The radius is the card's
    // (NV_RAIO_CARD is a fraction of the rectangle's HEIGHT, not pixels), so the logo's corner follows the card's corner.
    if (tex_cor_fundo(logo, &fr, &fg, &fb) == 1)
      gfx_rect(lr, t, GFX_ARTE, 0, 0, 0, NV_RAIO_CARD, 1, 1, 1, a);
    else if (tex_logo_tom_unico(logo) == 1)
      gfx_rect(lr, t, GFX_MARCA, 0, 0, 0, 0.0f, tom, tom, tom, a);
    else
      gfx_rect(lr, t, GFX_TEXTO, 0, 0, 0, 0.0f, 1, 1, 1, a);
  }
}
// Pending images keep their priority; only a confirmed failure falls through.
static const char *logoDe(const GCanal *c) {
  const char *s;
  int i, k;
  if (!c) return NULL;
  if (c->logo && c->logo[0] && !logoFalhou(c->logo)) return c->logo;
  i = (int)(c - canais);
  k = c->logoId ? logoAchar(logoM3u, nLogoM3u, c->logoId, i) : -1;
  if (k < 0 && c->logoNome) k = logoAchar(logoM3u, nLogoM3u, c->logoNome, i);
  if (k >= 0) return canais[k].logo;
  s = c->epg >= 0 ? epg_canal_icone(c->epg) : "";
  if (!s[0]) s = epg_icone_id(chaveDo(c), c->epgId);
  if (s[0] && !logoFalhou(s)) return s;
  k = c->logoNome ? logoAchar(logoVar, nLogoVar, c->logoNome, i) : -1;
  return k >= 0 ? canais[k].logo : NULL;
}
static void logoNaCaixa(const GCanal *c, GfxRect cx, float maxW, float maxH,
                        float tom, float a) {
  guia_logo_desenhar(logoDe(c), c ? c->nome : "", cx, maxW, maxH, tom, a);
}

static void desenharLogo(const GCanal *c, GfxRect cx, float lado, float tom,
                         float a) {
  logoNaCaixa(c, cx, lado, lado, tom, a);
}

static void desenharCard(GCanal *c, float x, float y, float foco, float a,
                         time_t agoraT) {
  GfxRect r = { x, y, G_CARD_W, G_CARD_H };
  float lum = anim_mistura(0.075f, 0.16f, foco);
  EpgProg ag, px;
  int temAgora = gAgora(c, agoraT, &ag);
  int temProx  = gProximo(c, agoraT, 0, &px);
  int epg = gEstadoGrade(c);

  // FOCUS = THE CARD FILLED WITH THE LOGO'S BACKGROUND COLOR, no ring. Owner's request (16/09), looking at the guide
  // capture: "when selected, it should be the color of the channel logo's background", and in the next round "the card
  // background is not the same color as the logo background". So it is THE SAME COLOR, not a similar one: a logo with its
  // own background (Disney+'s gray square) gives the card that gray; a cut-out logo has no background, and the card stays
  // in the color of the TILE the logo is always drawn on, and the tile disappears into the card. While the logo has not
  // loaded, the highlight color, like every button of the app since the same decision (see NV_COR_FOCO in layout.h).
  //
  // The text follows: dark on a light background, light on a dark background, decided by luminance and switched in the
  // middle of the spring (already rasterized text does not change color). The focus switches the card from BLACK to WHITE,
  // and nothing else: no ring, no color derived from the logo. `escuro` says that the text and the logo have to turn dark,
  // and the switch is a STEP in the middle of the spring: rasterized text does not change color, and a color per frame would
  // rasterize the line on every frame (the long note is in ctxmenu.c).
  int escuro = foco > 0.5f;
  gfx_cor(r, 0.08f, lum, lum, lum + 0.01f, a);
  if (foco > 0.01f) gfx_cor(r, 0.08f, G_LOGO_CLARO, G_LOGO_CLARO,
                            G_LOGO_CLARO + 0.004f, foco * a);

  // Logo drawn directly on the card, WITHOUT A TILE in either state: the tile was what drew the "border" around the mark.
  { GfxRect cx = { x + 14.0f, y + 14.0f, 92.0f, 92.0f };
    desenharLogo(c, cx, 80.0f, escuro ? G_LOGO_ESC : G_LOGO_CLARO, a); }

  // Name next to the logo, favorite marked with the star the source already has.
  { float tx = x + 120.0f, tw = r.w - 120.0f - 14.0f;
    if (escuro) txt_bloco(TXT_PAINEL_ITEM, c->nome, 20, 21, 25, tx, y + 16.0f, tw, 30.0f, a, 2);
    else        txt_bloco(TXT_PAINEL_ITEM, c->nome, 240, 241, 245, tx, y + 16.0f, tw, 30.0f, a, 2);
    if (c->fav) {
      TxtLinha s = txt_linha(TXT_CAPTION, "\xe2\x98\x85", 255, 214, 90, 255);
      txt_desenhar_alpha(s, x + r.w - s.w - 14.0f, y + 14.0f, a);
    } }

  // AGORA.
  { float ly = y + 118.0f;
    if (temAgora) {
      char h1[12], h2[12], faixa[40];
      fmtHora(ag.ini, h1, sizeof h1); fmtHora(ag.fim, h2, sizeof h2);
      snprintf(faixa, sizeof faixa, "%s %s\xe2\x80\x93%s", i18n("AGORA"), h1, h2);
      { TxtLinha l = escuro ? txt_linha_corta(TXT_MINI, faixa, 30, 50, 90, 255, r.w - 28.0f)
                            : txt_linha_corta(TXT_MINI, faixa, 148, 200, 255, 255, r.w - 28.0f);
        txt_desenhar_alpha(l, x + 14.0f, ly, a); ly += l.h + 2.0f; }
      { int ct = escuro ? 20 : 236;
        TxtLinha l = txt_linha_corta(TXT_CAPTION, ag.titulo, ct, ct + 1, ct + 6, 255,
                                   r.w - 28.0f);
        txt_desenhar_alpha(l, x + 14.0f, ly, a); }
      // Program bar: how much has already passed within its window.
      { float f = (ag.fim > ag.ini)
                  ? anim_clamp((float)(agoraT - ag.ini) / (float)(ag.fim - ag.ini), 0.0f, 1.0f)
                  : 0.0f;
        GfxRect tr = { x + 14.0f, y + G_CARD_H - 52.0f, r.w - 28.0f, 4.0f };
        GfxRect an = { tr.x, tr.y, tr.w * f, tr.h };
        if (escuro) { gfx_cor(tr, 0.5f, 0, 0, 0, 0.18f * a);
                      gfx_cor(an, 0.5f, 0.06f, 0.08f, 0.14f, a); }
        else        { gfx_cor(tr, 0.5f, 1, 1, 1, 0.18f * a);
                      gfx_cor(an, 0.5f, 0.36f, 0.64f, 1.0f, a); } }
    } else {
      TxtLinha l = escuro ? txt_linha(TXT_MINI, i18n("AO VIVO"), 150, 30, 30, 255)
                          : txt_linha(TXT_MINI, i18n("AO VIVO"), 255, 120, 120, 255);
      txt_desenhar_alpha(l, x + 14.0f, ly, a);
      ly += l.h + 2.0f;
      { int ct = escuro ? 20 : 236;
        TxtLinha t = txt_linha_corta(TXT_CAPTION, c->nome, ct, ct + 1, ct + 6, 255,
                                   r.w - 28.0f);
        txt_desenhar_alpha(t, x + 14.0f, ly, a); }
      { GfxRect tr = { x + 14.0f, y + G_CARD_H - 52.0f, r.w - 28.0f, 4.0f };
        if (escuro) gfx_cor(tr, 0.5f, 0, 0, 0, 0.14f * a);
        else        gfx_cor(tr, 0.5f, 1, 1, 1, 0.10f * a); }
    } }

  // A SEGUIR, numa linha so.
  { char linha[300];
    if (temProx) {
      char h1[12]; fmtHora(px.ini, h1, sizeof h1);
      snprintf(linha, sizeof linha, "%s %s  \xc2\xb7  %s",
               i18n("A seguir"), h1, px.titulo);
    } else {
      // -2 = channel with no real grid (the "24h" ones): this is not "loading", it is "has none".
      snprintf(linha, sizeof linha, "%s",
               epg == -3 ? i18n("Não foi possível carregar a programação")
               : epg == -2 ? i18n("Sem grade de programação")
               : epg >= 0 ? i18n("Sem próximos programas")
                          : i18n("Carregando programação…"));
    }
    { int ct = escuro ? 60 : 160;
      TxtLinha l = txt_linha_corta(TXT_MINI, linha, ct, ct + 2, ct + 10, 255,
                                 r.w - 28.0f);
      txt_desenhar_alpha(l, x + 14.0f, y + G_CARD_H - 36.0f, a); } }
}

// --- "now" hero ---------------------------------------------------------------
// LIVE badge: red pill, white text. Returns the width, so the meta line can continue next to it.
// PUBLIC (guia.h) since 29/09/2026, for the same reason as guia_logo_desenhar: the live OSD badge is THIS badge,
// and not a lookalike.
float guia_selo_ao_vivo(float x, float y, float a) {
  TxtLinha t = txt_linha(TXT_PG_ROTULO, i18n("AO VIVO"), 255, 255, 255, 255);
  GfxRect r = { x, y, (float)t.w + 26.0f, 32.0f };
  gfx_cor(r, 0.5f, 0.84f, 0.15f, 0.19f, a);
  txt_desenhar_alpha(t, r.x + 13.0f, r.y + (r.h - (float)t.h) * 0.5f, a);
  return r.w;
}

// Discreet tag (category): translucent glass, secondary text. The category used to be loose BLUE text below the name,
// and it competed with the title.
float guia_etiqueta(const char *s, float x, float y, float maxW, float a) {
  TxtLinha t;
  GfxRect r;
  if (!s || !s[0]) return 0.0f;
  t = txt_linha_corta(TXT_DET_META2, s, 196, 198, 206, 255, maxW - 24.0f);
  r = (GfxRect){ x, y, (float)t.w + 24.0f, 34.0f };
  gfx_cor(r, 0.5f, 1.0f, 1.0f, 1.0f, 0.085f * a);
  txt_desenhar_alpha(t, r.x + 12.0f, r.y + (r.h - (float)t.h) * 0.5f, a);
  return r.w;
}

// THE DESCRIPTION TEMPLATE of the channel addon, measured on the C9 (25/09/2026), in two forms:
//   "Categoria: HBO Qualidades: 4K, FHD, HD, SD 8 fonte(s)"
//   "Categoria: Canais 24 Horas 1 fonte(s)"
// The category is already a tag on the hero and goes away; the qualities become badges; "8 fonte(s)" becomes "8 fontes".
// What comes before "Categoria:" or after "fonte(s)" stays in `resto`. Without any of the three markers it is not the
// template: it returns 0 and the text goes raw, like any description.
typedef struct { char q[6][8]; int nq; int fontes; char resto[600]; } GDesc;
static void aparar(char *s) {
  size_t n = strlen(s), i = 0;
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\n')) s[--n] = 0;
  while (s[i] == ' ' || s[i] == '\n') i++;
  if (i) memmove(s, s + i, n - i + 1);
}
// "N fonte(s)": returns the start of the number and puts the end of the label into *depois.
static const char *acharFontes(const char *d, int *n, const char **depois) {
  const char *f = d;
  while ((f = strstr(f, " fonte")) != NULL) {
    const char *i = f;
    while (i > d && i[-1] >= '0' && i[-1] <= '9') i--;
    if (i < f && (i == d || i[-1] == ' ')) {
      const char *p = f + 6;
      if (!strncmp(p, "(s)", 3)) p += 3; else if (*p == 's') p++;
      *n = atoi(i); *depois = p;
      return i;
    }
    f += 6;
  }
  return NULL;
}
static int descMolde(const char *d, GDesc *o) {
  const char *qu = strstr(d, "Qualidades:"), *ca = strstr(d, "Categoria:");
  const char *fo, *fimFo = NULL, *ini, *p, *fim = NULL;
  int nf = 0;
  size_t pre;
  memset(o, 0, sizeof *o);
  fo = acharFontes(d, &nf, &fimFo);
  if (!qu && !ca && !fo) return 0;
  ini = d + strlen(d);
  if (ca && ca < ini) ini = ca;
  if (qu && qu < ini) ini = qu;
  if (fo && fo < ini) ini = fo;
  pre = (size_t)(ini - d);
  if (pre >= sizeof o->resto) pre = sizeof o->resto - 1;
  memcpy(o->resto, d, pre); o->resto[pre] = 0;
  if (qu) {
    p = qu + 11;
    for (;;) {
      char tok[16]; int n = 0;
      while (*p == ' ' || *p == ',') p++;
      if (fo && p >= fo) break;
      while (*p && *p != ' ' && *p != ',' && n < 15) tok[n++] = *p++;
      tok[n] = 0;
      if (!n) break;
      if (n < 8 && o->nq < 6) snprintf(o->q[o->nq++], sizeof o->q[0], "%s", tok);
    }
  }
  if (fo) { o->fontes = nf; fim = fimFo; }
  aparar(o->resto);
  if (fim && *fim) {
    char suf[600];
    size_t k = strlen(o->resto);
    snprintf(suf, sizeof suf, "%s", fim);
    aparar(suf);
    if (suf[0]) snprintf(o->resto + k, sizeof o->resto - k, "%s%s", k ? " " : "", suf);
  }
  return 1;
}

const char *guia_desc_livre(const char *desc, char *buf, size_t n) {
  GDesc d;
  if (!desc || !desc[0] || !buf || !n) return "";
  if (!descMolde(desc, &d)) return desc;
  snprintf(buf, n, "%s", d.resto);
  return buf;
}

// THE HERO: the info of the focused channel on the left and the 16:9 preview on the right.
//
// `tFoco` is the instant that focus points to: now, or the start of the window when the person moved the grid ahead
// with RIGHT. The hero shows the program that the focused cell shows, not always the one on air.
//
// WITHOUT GRID (most channels: ~60% of FrostView does not match the XMLTV) the large title is the channel itself and the
// meta line says "Sem grade de programacao". A clean state, instead of the stack of empty bars from before.
static void desenharHero(float a, time_t agoraT, time_t tFoco) {
  GCanal *c = linhaItem(focoLin, focoCol);
  GfxRect pv = { G_PREVIEW_X, G_PREVIEW_Y, G_PREVIEW_W, G_PREVIEW_H };
  float raio = G_PREVIEW_RAIO / G_PREVIEW_H;
  float ha = a * heroA;
  float x = G_INFO_X, w = G_INFO_W, y = G_HERO_Y;
  // Casa (2026-12-13): 8 px lower, and the source chips 8 px higher: the thin line above
  // "next" crossed the chips and the text sat right under them.
  float proxY = gRetrato() ? G_HERO_Y + G_INFO_H - 34.0f : G_PREVIEW_H - 26.0f;
  float proxLin = gRetrato() ? 18.0f : 12.0f;
  float ar, ag, ab;
  int epg, tem = 0, noAr = 0;
  EpgProg p;
  if (!c) return;
  ajustes_acento(&ar, &ag, &ab);
  tem = gAgora(c, tFoco, &p);
  epg = gEstadoGrade(c);
  noAr = tem && p.ini <= agoraT && agoraT < p.fim;

  // The native video plane sits behind GL. TV art reaches the screen edges;
  // portrait retains its existing geometry. In full screen: on the overlay the player
  // is already behind, and there is a single video pipeline.
  //
  // The hole only opens when the pipeline has a frame (video_pronto); before that the
  // plane is empty, and cutting it early would show a BLACK rectangle. Until then the
  // spot of the video is a surface with the logo: the hero never changes shape.
  // While the player window MOVES (shrinking from full screen), the hole is the step
  // one, drawn at the end of guia_desenhar: here there is only the surface.
  //
  // Retained playback keeps running while browsing, but only the focused
  // channel may show through GL. Other channels use their own logo.
  { GCanal *pc = previewId[0] ? canalPorId(previewId) : NULL;
    int sessao = aberta && !overlay && player_mini_no_guia_ativo();
    int anda = player_janela_animando(NULL, NULL, NULL, NULL);
    // Compare IDs, not pointers: the same channel id can occupy two GCanal
    // entries (M3U + addon, favorites dup), and canalPorId returns the FIRST
    // while linhaItem may focus the second, so a pointer compare never opens
    // the hole for it.
    // The hero's video is the one of the preview SESSION, not the one of the focus:
    // browsing the guide while a channel plays keeps the video (and the audio) visible;
    // it only leaves when the preview changes channel or the stream stops. Compare by
    // ID, never by GCanal pointer.
    int focado = sessao || previewFocoEh(c->id);
    if (!focado) pc = c;
    if (!pc) pc = c;
  // Casa (2026-12-15): ZAPPING IN THE GUIDE, as in full screen (owner's request). While the preview changes channel,
  // the old channel's picture is held on the Android side (quadro(8): the kept player or the zap's PixelCopy still
  // frame, armed by app.c before the old session closes; not quadro(3), which is also true for the warm-resume and
  // PiP pictures of other titles): the hole stays open over it until the new first frame, instead of the logo box
  // with "loading" (and the black blink between the two). Off Android quadro() answers 0: as before.
  // Casa (2026-12-15): not after a failed open (review): player_carregando() ignores the source error, so a dead
  // channel would keep the old picture under the new name until the 12 s safety timeout.
  int zapSegura = sessao && focado && !anda && player_carregando() && !player_fonte_falhou() &&
                  cacheboost_backend_quadro(8);
  if (sessao && focado && !anda && ((video_pronto() && !player_carregando()) || zapSegura)) {
    gfx_furo_raio(pv, raio);
    // Casa (2026-12-12): no LIVE badge here: the one on the channel line below said the same
    // thing and this one floated in the middle of the picture.
  } else if (anda && focado) {
    // shrinking: nothing here, the step hole comes above everything
  } else {
    if (gRetrato()) gfx_vidro_ou_solido(pv, raio, GFX_VIDRO_DENS, a, 0.078f, 0.080f, 0.088f, 1.0f);
    else gfx_cor(pv, 0, 0.078f, 0.080f, 0.088f, a);
    // One light only, very faint, in the highlight color: it takes away the look of an empty box.
    if (!ajustes_vidro()) gfx_luz_canto(pv, raio, pv.w * 0.82f, -pv.h * 0.2f, pv.w * 0.85f,
                  ar, ag, ab, 0.10f * a);
    { float lw = gRetrato() ? fminf(320.0f, pv.w - 40.0f) : 320.0f;
      float lh = gRetrato() ? fminf(170.0f, fmaxf(20.0f, pv.h - 120.0f)) : 170.0f;
      GfxRect cx = { pv.x + (pv.w - lw) * 0.5f, pv.y + (pv.h - lh) * 0.5f - (pv.h < 200.0f ? 24.0f : 12.0f), lw, lh };
      logoNaCaixa(pc, cx, fminf(300.0f, lw), fminf(150.0f, lh), G_LOGO_CLARO, pc == c ? ha : a); }
    // "Loading" only while something is on the way: with no session and no request, saying
    // "loading" would be lying forever.
    if ((sessao && player_carregando()) || (aberta && !overlay && pedPreview)) {
      TxtLinha t = gRetrato()
        ? txt_linha_corta(TXT_DET_META2, i18n("carregando canal…"), 160, 163, 172, 255, pv.w - 40.0f)
        : txt_linha(TXT_DET_META2, i18n("carregando canal…"), 160, 163, 172, 255);
      txt_desenhar_alpha(t, pv.x + (pv.w - (float)t.w) * 0.5f, pv.y + pv.h - 60.0f, a);
    }
  } }
  if (!gRetrato()) {
    gfx_rect((GfxRect){pv.x, pv.y, 240.0f, pv.h}, 0, GFX_VEU_CSS, 0, 2, 1, 0,
             NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);
    gfx_rect((GfxRect){pv.x, pv.y + pv.h - 200.0f, pv.w, 200.0f}, 0, GFX_VEU_CSS, 0, 0, 1, 0,
             NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);
    // Casa (2026-12-18): 130 px at 85% -> 190 px opaque at the top. A caption burned into the broadcast (a show title at the
    // top of the frame) read through the top bar, over "Cerca" and the gear, as if it were a leftover of the full screen.
    gfx_rect((GfxRect){pv.x, pv.y, pv.w, 190.0f}, 0, GFX_VEU_CSS, 0, 1, 1, 0,
             NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);
  }

  // Channel identity belongs with LIVE, below the header summary.
  { char num[16];
    float tx = x;
    logoNaCaixa(c, (GfxRect){tx, y - 4.0f, 48.0f, 40.0f}, 48, 40, G_LOGO_CLARO, ha);
    tx += 60.0f;
    snprintf(num, sizeof num, "%d", c->numero);
    TxtLinha n = txt_linha(TXT_DET_META2, num, 150, 153, 162, 255);
    txt_desenhar_alpha(n, tx, y + (32.0f - n.h) * 0.5f, ha);
    tx += n.w + 16.0f;
    // Casa (2026-12-12): a program picked in the past is not live.
    if (!tem || p.fim > agoraT) tx += guia_selo_ao_vivo(tx, y, ha) + 16.0f;
    guia_etiqueta(c->cat >= 0 ? i18n(cats[c->cat].nome) : "", tx, y,
                  fmaxf(0, x + w - tx), ha);
  }
  y += 56.0f;
  if (tem) {
    TxtLinha n = txt_linha_corta(TXT_CW_TITULO, c->nome, 196, 198, 206, 255, w);
    txt_desenhar_alpha(n, x, y, ha);
    y += n.h + 12.0f;
  }

  // TITLE: the program, or the channel when there is no program. 56 px in up to two lines: the
  // step above the channel name (28) is 2x, and the lower one, down to the meta line (25), is
  // 2.2x: the info is read at three levels at a glance.
  // Casa (2026-12-12): a title too long for one line was cut. The line keeps its height and the text
  // steps down: 34 px on one line, then 28 px on two.
  { const char *tt = tem ? p.titulo : c->nome;
    if ((float)txt_largura(TXT_TITULO2, tt) <= w)
      txt_bloco(TXT_TITULO2, tt, 246, 247, 250, x, y - 4.0f, w, 66.0f, ha, 1);
    else if ((float)txt_largura(TXT_LOG_T34, tt) <= w)
      txt_bloco(TXT_LOG_T34, tt, 246, 247, 250, x, y + 10.0f, w, 44.0f, ha, 1);
    else txt_bloco_corta(TXT_V2_28, tt, 246, 247, 250, x, y - 2.0f, w, 33.0f, ha, 2);
    y += 66.0f + 10.0f; }

  // META: selo + faixa de horario + quanto falta, e a barra de progresso.
  { char meta[160], h1[12], h2[12];
    float mx = x;
    meta[0] = 0;
    if (tem) {
      fmtHora(p.ini, h1, sizeof h1); fmtHora(p.fim, h2, sizeof h2);
      if (noAr) {
        int falta = (int)((p.fim - agoraT + 59) / 60);
        char resto[64];
        snprintf(resto, sizeof resto, i18n("%d min restantes"), falta);
        snprintf(meta, sizeof meta, "%s \xe2\x80\x93 %s  \xc2\xb7  %s", h1, h2, resto);
      } else if (p.fim <= agoraT) {
        // Casa (11/12/2026): a finished programme (the guide now scrolls back for catch-up)
        // shows only its times, not "starts in 0 min".
        snprintf(meta, sizeof meta, "%s \xe2\x80\x93 %s", h1, h2);
      } else {
        int em = (int)((p.ini - agoraT + 59) / 60);
        char quando[64];
        snprintf(quando, sizeof quando, i18n("Começa em %d min"), em > 0 ? em : 0);
        snprintf(meta, sizeof meta, "%s \xe2\x80\x93 %s  \xc2\xb7  %s", h1, h2, quando);
      }
    } else if (epg == -1) {
      snprintf(meta, sizeof meta, "%s", i18n("Carregando programação…"));
    } else if (epg == -2) {
      snprintf(meta, sizeof meta, "%s", i18n("Sem grade de programação"));
    }
    if (meta[0]) {
      TxtLinha t = txt_linha_corta(TXT_DET_META, meta, 196, 198, 206, 255, x + w - mx);
      txt_desenhar_alpha(t, mx, y + (32.0f - (float)t.h) * 0.5f, ha);
    }
    y += 32.0f + 18.0f;
    // FUTURE PROGRAM: the line says what OK does here (REMIND, not WATCH) and whether the reminder
    // is already set.
    if (tem && !noAr && p.ini > agoraT) {
      int marcado = lembrete_achar(c->id, p.ini, p.titulo) >= 0;
      TxtLinha t = txt_linha(TXT_DET_META, marcado ? i18n("Lembrete marcado  ·  OK cancela")
                                                   : i18n("OK avisa quando começar"),
                             marcado ? 236 : 196, marcado ? 237 : 198, marcado ? 242 : 206, 255);
      gfx_icone((GfxRect){ x, y + 2.0f, 26.0f, 26.0f }, "sino",
                marcado ? ar : 0.75f, marcado ? ag : 0.76f, marcado ? ab : 0.80f, ha);
      txt_desenhar_alpha(t, x + 38.0f, y + (30.0f - (float)t.h) * 0.5f, ha);
      y += 30.0f + 18.0f;
    }
    if (noAr) {
      float f = (p.fim > p.ini)
                ? anim_clamp((float)(agoraT - p.ini) / (float)(p.fim - p.ini), 0.0f, 1.0f)
                : 0.0f;
      GfxRect tr = { x, y, 440.0f, 4.0f };
      GfxRect an = { tr.x, tr.y, tr.w * f, tr.h };
      if (ajustes_vidro()) gfx_vidro_chip(tr, 0.5f, 0.55f, a);
      else gfx_cor(tr, 0.5f, 1, 1, 1, 0.14f * a);
      gfx_cor(an, 0.5f, ar, ag, ab, a);
      y += 4.0f + 22.0f;
    } }

  // DESCRIPTION of the channel (the XMLTV of this guide does not carry a program synopsis). The
  // addon template ("Categoria: X Qualidades: 4K, FHD 8 fonte(s)") becomes quality badges and
  // the count of sources; what is left over, or text outside the template, goes as it came: at
  // most three lines, and only those that fit before the line "A seguir".
  // "Canal: <nome do canal>" (another addon, seen on the C9 on 25/09) says nothing that the
  // channel line does not already say.
  { char eco[200];
    snprintf(eco, sizeof eco, "Canal: %s", c->nome);
  if (c->desc[0] && strcmp(c->desc, eco)) {
    GDesc d;
    int molde = descMolde(c->desc, &d);
    const char *txt = molde ? d.resto : c->desc;
    if (molde && (d.nq > 0 || d.fontes > 0)) {
      float bx = x;
      int k;
      // QUALITIES AS A MARK (owner, 29/09/2026): they were outlined text boxes ("4K", "FHD", "HD", "SD");
      // now they are the app's resolution marks (badges.h), the same as on the live OSD and on the
      // sources sheet. A name that is not a known resolution goes into the neutral badge of the single table.
      for (k = 0; k < d.nq; k++) {
        int fm = marca_resolucao(d.q[k]);
        if (fm >= 0)
          bx += marca_formato((FormatoMarca)fm, bx, y + 2.0f, 26.0f, 0.86f, 0.87f, 0.90f, ha) + 18.0f;
        else
          bx += badge_desenhar(bx, y + 1.0f, d.q[k], BADGE_NEUTRO, ha) + BADGE_GAP;
      }
      if (d.fontes > 0) {
        char f[48];
        TxtLinha t;
        if (d.fontes == 1) snprintf(f, sizeof f, "%s", i18n("1 fonte"));
        else snprintf(f, sizeof f, i18n("%d fontes"), d.fontes);
        t = txt_linha(TXT_DET_META2, f, 150, 153, 162, 255);
        txt_desenhar_alpha(t, bx + (d.nq ? 8.0f : 0.0f), y + (30.0f - (float)t.h) * 0.5f, ha);
      }
      y += 30.0f + 20.0f;
    }
    if (txt[0]) {
      float descFim = gRetrato() ? proxY : G_PREVIEW_H - 104.0f;
      int linhas = (int)((descFim - 22.0f - y) / 34.0f);
      if (linhas > 3) linhas = 3;
      if (linhas > 0)
        txt_bloco(TXT_DET_SIN, txt, 172, 175, 184, x, y, w, 34.0f, ha * 0.95f, linhas);
    }
  } }

  // A SEGUIR, anchored to the bottom of the hero (aligned to the bottom of the preview).
  { EpgProg q;
    if (gProximo(c, tFoco, 0, &q)) {
      char hh[12];
      TxtLinha l = txt_linha(TXT_PG_ROTULO, i18n("A SEGUIR"), 140, 143, 152, 255);
      TxtLinha hr, tt;
      float lx = x;
      fmtHora(q.ini, hh, sizeof hh);
      gfx_cor((GfxRect){ x, proxY - proxLin, w, 1.0f }, 0.0f, 1, 1, 1, 0.08f * a);
      txt_desenhar_alpha(l, lx, proxY + (30.0f - (float)l.h) * 0.5f, ha);
      lx += (float)l.w + 20.0f;
      hr = txt_linha(TXT_BODY, hh, 180, 183, 192, 255);
      txt_desenhar_alpha(hr, lx, proxY + (30.0f - (float)hr.h) * 0.5f, ha);
      lx += (float)hr.w + 14.0f;
      tt = txt_linha_corta(TXT_BODY, q.titulo, 230, 231, 236, 255, x + w - lx);
      txt_desenhar_alpha(tt, lx, proxY + (30.0f - (float)tt.h) * 0.5f, ha);
    } else {
      // WITHOUT "A SEGUIR", the bottom of the hero says what OK does: the main action written where the eye
      // already is, instead of only in the help bar.
      TxtLinha k = txt_linha(TXT_PG_ROTULO, i18n("OK"), 24, 25, 30, 255);
      TxtLinha l = txt_linha(TXT_BODY, i18n("Assistir"), 222, 224, 230, 255);
      GfxRect kc = { x, proxY, (float)k.w + 24.0f, 30.0f };
      gfx_cor(kc, 0.25f, 0.88f, 0.885f, 0.90f, ha);
      txt_desenhar_alpha(k, kc.x + 12.0f, kc.y + (kc.h - (float)k.h) * 0.5f, ha);
      txt_desenhar_alpha(l, kc.x + kc.w + 14.0f, proxY + (30.0f - (float)l.h) * 0.5f, ha);
    } }
}

// THE CATEGORIES PANEL: an opaque drawer 440 px on the left, with a veil darkening the rest. It used to be
// a TRANSPARENT list drawn over the hero and the cards (owner's photo, 25/09/2026: "PULANDO CATEGORIAS"
// read through the program title): unreadable.
//
// Each row: the section name on the left (cut with "…", there are sections like "Canais Series 24h") and
// the count right-aligned. The CURRENT section has the bar in the highlight color; the row in FOCUS is filled
// in the highlight color with dark text, the same language as the pills of the side menu. The list scrolls
// keeping focus in the middle. It slides in from the left with the spring (ease-out).
//
// OWNER'S SECOND PHOTO (25/09, afternoon), three defects and what changed:
//   - a row CUT THROUGH THE MIDDLE OF THE LETTER at the top ("Canais Esportes" under the title) and at the bottom
//     ("Canais Series 24h"): the clipping was the list's hard edge. Now each row fades out by its own TOP (at the top)
//     and its own BASE (at the bottom) as it reaches the edge, over G_CAT_FADE px, and reaches alpha 0 before
//     touching the clip: no visible row is cut. It only fades on the side where there is more list: at the start and
//     end the list fills the whole area (catRol = 0 / maxY) and the first and last rows stay full.
//   - an ORANGE ARC in the top right corner: it was this drawer, not the immersive one behind it. The corner light in
//     the highlight color, at 10%, with the center in the corner and a reach of 0.8 of the width. The circle's edge
//     fell INSIDE the panel and, without dithering, the first 1/255 step (18->19) drew the outline. Now the light
//     comes from the top left, wide (a reach larger than the panel: the edge falls outside it) and at 6%; with the
//     dither of gfx.c the ramp comes out smooth.
//   - the corner was 28/p.w, in the wrong unit: the SDF measures in a fraction of the HEIGHT, so a corner of 63 px came
//     out, inside the screen, and the background showed through the corner. Now the corners fall outside the screen
//     (straight edge) and the 1.2 px line at 6% of the news card marks the edge.
#define G_CAT_FADE 60.0f
// The guide's drawers use the same sheet as Glass UI. The glass core applies Opacidade and Frost; the solid branch
// stays opaque when the glass interface is turned off.
static void materialPainelGuia(GfxRect p, float raioPx, float a) {
  float raio = raioPx / (p.h > 1.0f ? p.h : 1.0f);
  gfx_rect((GfxRect){ p.x - 18.0f, p.y - 8.0f, p.w + 36.0f, p.h + 40.0f },
           0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, 0, 0, 0, 0.38f * a);
  if (ajustes_vidro()) gfx_vidro_folha(p, raio, a);
  else gfx_cor(p, raio, 0.071f, 0.075f, 0.086f, 0.98f * a);
}

static void ponteiroCategoria(int i, int b);
static void desenharPainelCategorias(float a) {
  float e = catAnim, ar, ag, ab;
  float x0 = -G_CAT_W * 0.18f * (1.0f - e);   // desliza ~80 px enquanto aparece
  float ea = e * a;
  float areaH = G_CAT_BASE - G_CAT_TOPO, maxY, acima, abaixo;
  int nl = nLinhas(), i, tf = 243;
  if (e < 0.01f || nl < 1) return;
  if (catAberto) ponteiro_camada();
#ifdef NV_TOUCH_UI
  if (catAberto) {
    toquerol_vincular(&toqueCat, (GfxRect){ 0, G_CAT_TOPO, G_CAT_W, areaH }, gfx_escala(), 0.0f, fmaxf(0.0f, nl * G_CAT_ROW - areaH), 1, &catRol);
    ponteiro_rolagem(toqueCategoriaRolar);
  }
#endif
  ajustes_acento(&ar, &ag, &ab);
  maxY = (float)nl * G_CAT_ROW - areaH;
  if (maxY < 0.0f) maxY = 0.0f;
  // How much list there is outside the area, on top and below (0..1 of a line): it is what turns on the fade of each edge.
  acima  = catRol / G_CAT_ROW;          acima  = acima  < 0 ? 0 : (acima  > 1 ? 1 : acima);
  abaixo = (maxY - catRol) / G_CAT_ROW; abaixo = abaixo < 0 ? 0 : (abaixo > 1 ? 1 : abaixo);
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, (ajustes_vidro() ? 0.30f : 0.42f) * ea);
  // The panel goes 40 px past the top and bottom edges: the corners fall outside the screen and what is seen is a straight
  // edge from top to bottom. With the rounded corner INSIDE the screen, the background showed through the corner.
  { GfxRect p = { x0 - 40.0f, -40.0f, G_CAT_W + 40.0f, NV_TELA_H + 80.0f };
    materialPainelGuia(p, 28.0f, ea); }
  // Title, rows and footer in the SAME text column (x0 + 56): before, the title and footer were at 48 and the rows' text
  // at 56, and the left edge of the block did not close.
  { TxtLinha t = txt_linha(TXT_HEADLINE, i18n("Categorias"), 242, 243, 247, 255);
    txt_desenhar_alpha(t, x0 + 56.0f, 60.0f, ea); }

  // The cut-out stays G_CAT_FADE/2 beyond the area: only a safety net, because the row that would reach it is already at alpha 0.
  gfx_recorte(0.0f, G_CAT_TOPO - G_CAT_FADE * 0.5f, G_CAT_W,
              areaH + G_CAT_FADE);
  for (i = 0; i < nl; i++) {
    float y = G_CAT_TOPO + (float)i * G_CAT_ROW - catRol;
    int foc = i == catFoco, atual = i == focoLin;
    GfxRect r = { x0 + 32.0f, y, G_CAT_W - 56.0f, G_CAT_ROW - 8.0f };
    float ft, fb, la;
    char n[16];
    TxtLinha tn, tc;
    // Top of the row against the top edge; base of the row against the bottom edge.
    ft = anim_suave((r.y - (G_CAT_TOPO - G_CAT_FADE * 0.5f)) / G_CAT_FADE);
    fb = anim_suave(((G_CAT_BASE + G_CAT_FADE * 0.5f) - (r.y + r.h)) / G_CAT_FADE);
    la = (1.0f - (1.0f - ft) * acima) * (1.0f - (1.0f - fb) * abaixo) * ea;
    if (la < 0.01f) continue;
    if (catAberto && e > 0.99f)
      ponteiro_alvo_faixa(r.x, r.y, r.w, r.h, G_CAT_TOPO, G_CAT_BASE, ponteiroCategoria, NULL, i, 0);
    snprintf(n, sizeof n, "%d", linhaN(i));
    if (foc) plrui_linha_foco(r, 20.0f, la);
    else if (atual) gfx_cor(r, 12.0f / r.h, 1, 1, 1, 0.06f * la);
    // The bar of the current section: 4x22 with a 2 px radius. With radius 0.5 (of the height) on a 4 px rectangle the SDF came
    // out as an oval grain stuck to the edge of the row.
    if (atual && !foc)
      gfx_cor((GfxRect){ r.x + 10.0f, r.y + (r.h - 22.0f) * 0.5f, 4.0f, 22.0f }, 2.0f / 22.0f,
              ar, ag, ab, la);
    tc = foc ? txt_linha(TXT_DET_META2, n, tf, tf, tf, 255)
             : txt_linha(TXT_DET_META2, n, 140, 143, 152, 255);
    txt_desenhar_alpha(tc, r.x + r.w - 16.0f - (float)tc.w, r.y + (r.h - (float)tc.h) * 0.5f, la);
    { float nw = r.w - 24.0f - 16.0f - (float)tc.w - 16.0f;
      int cn = atual ? 245 : 205;
      tn = foc ? txt_linha_corta(TXT_BODY, linhaNome(i), tf, tf, tf, 255, nw)
               : txt_linha_corta(TXT_BODY, linhaNome(i), cn, cn + 1, cn + 5 > 255 ? 255 : cn + 5, 255, nw);
      txt_desenhar_alpha(tn, r.x + 24.0f, r.y + (r.h - (float)tn.h) * 0.5f, la); }
  }
  gfx_sem_recorte();
  { TxtLinha t = txt_linha_corta(TXT_CAPTION, i18n("OK entra  ·  Voltar fecha"),
                                 128, 130, 138, 255, G_CAT_W - 96.0f);
    txt_desenhar_alpha(t, x0 + 56.0f, NV_TELA_H - 60.0f, ea); }
}

// WHERE THE CHANNEL COMES FROM: the two doors, drawn in code.
//
// IN CODE AND NOT IN A PNG, and the reason is one: a label inside an image does not go through i18n. The first version of
// this was a whole diagram rasterized, and to avoid lying in English it had to be SILENT: two pictograms and an arrow,
// without saying what either one was. Drawn here, each card has a title and an explanation in the person's language,
// takes the theme's highlight color, and stays sharp at any interface resolution.
//
// The icons are still files (addon.png, portal.png, menu_guide.png): the shape lives in the alpha and the color comes
// from here, which is the gfx_icone contract.
static int guiaSemFonte(void) {
  return ajustes_home_nuviofy() && aberta && !overlay && !falhas && !xtFalha && !m3uFalha && !nCanais &&
         fontesOk && !nFontes && estado != G_BAIXANDO;
}
// Casa (2026-12-12): one sentence and one button, which opens the settings where channels are added.
static void desenharSemFonte(float a) {
  // Left column, on the same margin as the header.
  const float x = G_AREA_X, w = 980.0f;
  float y = 300.0f;
  gfx_cor((GfxRect){ x, y, 112.0f, 112.0f }, 0.5f, 1, 1, 1, 0.08f * a);
  gfx_icone((GfxRect){ x + 28.0f, y + 28.0f, 56.0f, 56.0f }, "menu_guide", 1, 1, 1, a);
  y += 148.0f;
  { TxtLinha t = txt_linha(TXT_TITULO2, i18n("Nenhum canal ainda"), 240, 242, 248, 255);
    txt_desenhar_alpha(t, x, y, a); y += (float)t.h + 18.0f; }
  y += txt_bloco_corta(TXT_V2_26, i18n("Conecte sua conta de TV (Xtream, lista M3U ou portal) ou instale um addon de canais. Os canais e a programação aparecem aqui."),
                       200, 202, 210, x, y, w, 38.0f, a, 0) + 36.0f;
  plrui_botao(x, y, i18n("Conectar os canais"), NULL, focoTopo ? 0.0f : 1.0f, a);
}
static void desenharDuasPortas(float x, float y, float a) {
  const float CW = 470.0f, CH = 152.0f, GAP = 24.0f;
  const float AR = 104.0f;                /* faixa da seta entre as colunas */
  float ac_r, ac_g, ac_b;
  float x2 = x + CW + AR;
  int i;
  ajustes_acento(&ac_r, &ac_g, &ac_b);

  for (i = 0; i < 2; i++) {
    float cy = y + (float)i * (CH + GAP);
    GfxRect c = { x, cy, CW, CH };
    const char *ic  = i ? "portal" : "addon";
    const char *tit = i ? i18n("Portal IPTV") : i18n("Addon de canais");
    const char *sub = i ? i18n("Cadastrado em Ajustes › Conta")
                        : i18n("Instalado na sua conta");
    /* TWO FIXED COLORS FOR THE ORIGINS, and the highlight one only for the destination.
       The accent is WHITE by default (see NV_COR_FOCO in layout.h), so painting everything with it would give no
       color at all in the configuration most people use. A blue and an amber separate the two doors at a glance,
       survive every theme (none of them is blue or amber) and have plenty of contrast on #141414. */
    float ir = i ? 1.00f : 0.51f, ig = i ? 0.78f : 0.71f, ib = i ? 0.44f : 1.00f;
    gfx_cor(c, 0.12f, 1.0f, 1.0f, 1.0f, 0.05f * a);
    /* Disc behind the icon in the same color, very faint: it is what makes the icon look resting on the card
       instead of loose on top of it. */
    { GfxRect disco = { c.x + 30.0f, c.y + (CH - 72.0f) * 0.5f, 72.0f, 72.0f };
      gfx_cor(disco, 0.5f, ir, ig, ib, 0.14f * a); }
    { GfxRect gi = { c.x + 46.0f, c.y + (CH - 40.0f) * 0.5f, 40.0f, 40.0f };
      gfx_icone(gi, ic, ir, ig, ib, a); }
    /* TXT_HEADLINE and not TXT_TITULO2: "Channel addon" overflowed the 340 usable px in the larger title and came out
       as "Channel…". The two lines stay 56 px apart: TITULO2 at 52 touched the descender of the "g" on the line below. */
    { TxtLinha t = txt_linha_corta(TXT_HEADLINE, tit, 240, 242, 248, 255,
                                   CW - 136.0f);
      txt_desenhar_alpha(t, c.x + 122.0f, c.y + 38.0f, a); }
    { TxtLinha t = txt_linha_corta(TXT_CAPTION, sub, 150, 153, 162, 255,
                                   CW - 136.0f);
      txt_desenhar_alpha(t, c.x + 122.0f, c.y + 94.0f, a * 0.95f); }

    /* THE ARROW IS A WHOLE FILE (fluxo.png), shaft and tip together. Building the tip with diagonal rectangles read as
       an "x": gfx_cor does not rotate, and a diagonal there turns into a staircase; joining a gfx_cor shaft with an
       icon tip left a step at the joint. */
    { float sy = cy + CH * 0.5f;
      GfxRect f = { x + CW + 16.0f, sy - 12.0f, AR - 32.0f, 24.0f };
      gfx_icone(f, "fluxo", 1.0f, 1.0f, 1.0f, 0.42f * a); }
  }

  /* THE DESTINATION, tall enough to embrace both origins: it is the figure that says "both fill the SAME screen",
     which is all the information. */
  { float dh = CH * 2.0f + GAP;
    GfxRect d = { x2, y, CW - 90.0f, dh };
    gfx_cor(d, 0.09f, 1.0f, 1.0f, 1.0f, 0.08f * a);
    { GfxRect disco = { d.x + (d.w - 104.0f) * 0.5f, y + dh * 0.5f - 112.0f,
                        104.0f, 104.0f };
      gfx_cor(disco, 0.5f, ac_r, ac_g, ac_b, 0.12f * a); }
    { GfxRect gi = { d.x + (d.w - 56.0f) * 0.5f, y + dh * 0.5f - 88.0f,
                     56.0f, 56.0f };
      gfx_icone(gi, "menu_guide", ac_r, ac_g, ac_b, a); }
    { TxtLinha t = txt_linha(TXT_HEADLINE, i18n("Guia de TV"), 240, 242, 248, 255);
      txt_desenhar_alpha(t, d.x + (d.w - t.w) * 0.5f, y + dh * 0.5f + 6.0f, a); }
    { TxtLinha t = txt_linha_corta(TXT_CAPTION,
          i18n("As duas enchem a mesma grade"), 150, 153, 162, 255, d.w - 36.0f);
      txt_desenhar_alpha(t, d.x + (d.w - t.w) * 0.5f, y + dh * 0.5f + 56.0f,
                         a * 0.95f); } }
}


// O "atualizado ha" curto da fonte.
static void haQuanto(long long quando, char *d, size_t n) {
  long s = (long)((long long)time(NULL) - quando);
  if (quando <= 0 || s < 0) { d[0] = 0; return; }
  if (s < 120) snprintf(d, n, "%s", i18n("agora"));
  else if (s < 7200) snprintf(d, n, i18n("há %d min"), (int)(s / 60));
  else if (s < 2 * 86400) snprintf(d, n, i18n("há %d h"), (int)(s / 3600));
  else snprintf(d, n, i18n("há %d dias"), (int)(s / 86400));
}

static void desenharFontes(float a) {
  float x0 = G_INFO_X, xm = G_INFO_X + G_INFO_W, y = gRetrato() ? G_HERO_Y + G_INFO_H - 112.0f : G_PREVIEW_H - 90.0f, h = 40.0f, x, alvo, xf = 0, wf = 0;
  float xs[2 + G_MAX_LTV], ws[2 + G_MAX_LTV];
  char rot[2 + G_MAX_LTV][96];
  int i, n = fontesN(), sel = chipDoFiltro(), tf = ajustes_tinta_foco();
  if (!barraVisivel()) return;
  for (i = 0; i < n; i++) {
    if (i == 0) snprintf(rot[i], sizeof rot[i], "\xe2\x98\x85 %s", i18n("Favoritos"));
    else if (i == 1) snprintf(rot[i], sizeof rot[i], "%s", i18n("Todas"));
    else snprintf(rot[i], sizeof rot[i], "%s  %d", ltvF[i - 2].nome, ltvF[i - 2].nCanais);
    ws[i] = (float)txt_linha(TXT_PG_ROTULO, rot[i], 255, 255, 255, 255).w + 2.0f * G_CHIP_PAD + (i >= 2 ? 18.0f : 0.0f);
  }
  for (i = 0, x = 0.0f; i < n; i++) { xs[i] = x; x += ws[i] + 10.0f; }
  // The bar scrolls to bring the chip in focus (or the chosen one) into view.
  { int k = focoFontes ? fontesCol : sel;
    alvo = fontesRol;
    if (xs[k] - fontesRol < 0.0f) alvo = xs[k];
    if (xs[k] + ws[k] - fontesRol > xm - x0) alvo = xs[k] + ws[k] - (xm - x0);
    fontesRol = alvo; }
  gfx_recorte(x0 - 4.0f, y - 6.0f, xm - x0 + 8.0f, h + 12.0f);
  for (i = 0; i < n; i++) {
    GfxRect r = { x0 + xs[i] - fontesRol, y, ws[i], h };
    int foc = focoFontes && fontesCol == i, ct;
    float tx;
    if (r.x + r.w < x0 - 4.0f || r.x > xm + 4.0f) continue;
    if (foc) { plrui_pilula_foco(r, a); xf = r.x; wf = r.w; }
    else if (i == sel) { if (ajustes_vidro()) gfx_cor(r, 0.5f, 1, 1, 1, 0.14f * a); else gfx_cor(r, 0.5f, 0.204f, 0.212f, 0.243f, a); }
    else plrui_botao_repouso(r, a);
    ct = foc ? tf : i == sel ? 245 : 168;
    tx = r.x + G_CHIP_PAD;
    if (i >= 2) {
      // Ponto de saude: verde, ambar, vermelho.
      int sd = ltvF[i - 2].saude;
      GfxRect d = { tx, r.y + (h - 10.0f) * 0.5f, 10.0f, 10.0f };
      if (sd == LTV_SAUDE_FORA) gfx_cor(d, 0.5f, 0.92f, 0.33f, 0.31f, a);
      else if (sd == LTV_SAUDE_DEGRADADA) gfx_cor(d, 0.5f, 0.98f, 0.73f, 0.26f, a);
      else gfx_cor(d, 0.5f, 0.30f, 0.84f, 0.46f, a);
      tx += 18.0f;
    }
    { TxtLinha t = txt_linha(TXT_PG_ROTULO, rot[i], ct, ct < 255 ? ct + 1 : 255, ct + 5 > 255 ? 255 : ct + 5, 255);
      txt_desenhar_alpha(t, tx, r.y + (h - (float)t.h) * 0.5f, a); }
  }
  gfx_sem_recorte();
  // THE SOURCE LINE in focus: what it has, from when, and the cut warning.
  if (focoFontes && fontesCol >= 2 && !fopAberto) {
    const GFonteLtv *F = &ltvF[fontesCol - 2];
    char linha[320], quando[64], grade[64] = "";
    haQuanto(F->atualizada, quando, sizeof quando);
    if (F->epgResolvidos && F->nCanais)
      snprintf(grade, sizeof grade, i18n("grade em %d%%"), F->epgCom * 100 / F->nCanais);
    if (F->saude == LTV_SAUDE_FORA)
      snprintf(linha, sizeof linha, "%s", i18n("Fora do ar agora · sem lista guardada · segure OK para recarregar"));
    else {
      size_t u;
      if (F->cortada) snprintf(linha, sizeof linha, i18n("Mostrando %d de %d canais (o que cabe nesta TV)"),
                               F->nCanais, F->total);
      else snprintf(linha, sizeof linha, i18n("%d canais · %d grupos"), F->nCanais, F->nGrupos);
      u = strlen(linha);
      if (grade[0]) u += (size_t)snprintf(linha + u, sizeof linha - u, " \xc2\xb7 %s", grade);
      snprintf(linha + u, sizeof linha - u, " \xc2\xb7 %s", F->deCache ? i18n("lista guardada") : quando);
    }
    { TxtLinha t = txt_linha_corta(TXT_CAPTION, linha, 196, 198, 206, 255, G_INFO_W);
      GfxRect p = { x0, y - 44.0f, (float)t.w + 28.0f, 36.0f };
      gfx_cor(p, 0.5f, 0.08f, 0.085f, 0.10f, 0.94f * a);
      txt_desenhar_alpha(t, p.x + 14.0f, p.y + (p.h - (float)t.h) * 0.5f, a); }
  }
  if (fopAberto && fopModo != FOP_FONTE && fopCanal) {
    static char it[2 + G_SUG][160];
    int nIt = fopItens(), k, tf2 = ajustes_tinta_foco();
    GfxRect c = { x0, G_HERO_Y + G_FONTES_H + 20.0f, 760.0f, 60.0f + (float)nIt * 58.0f };
    const char *tit = fopModo == FOP_CANAL ? fopCanal->nome : i18n("Escolher grade deste canal");
    if (fopModo == FOP_CANAL) {
      snprintf(it[0], sizeof it[0], "%s%s", fopCanal->fav ? "\xe2\x98\x85 " : "", i18n("Favorito"));
      snprintf(it[1], sizeof it[1], "%s", i18n("Escolher grade deste canal"));
    } else {
      int e = epgDo(fopCanal);
      snprintf(it[0], sizeof it[0], "%s%s%s", i18n("Automática"), e >= 0 ? " \xc2\xb7 " : "",
               e >= 0 ? epg_canal_nome(e) : "");
      snprintf(it[1], sizeof it[1], "%s", i18n("Sem grade de programação"));
      for (k = 0; k < sugN; k++)
        snprintf(it[2 + k], sizeof it[0], "%s%s%s", epg_canal_nome(sug[k]),
                 epg_canal_fonte(sug[k])[0] ? "  \xc2\xb7  " : "", epg_canal_fonte(sug[k]));
    }
    materialPainelGuia(c, 22.0f, a);
    gfx_cor(c, 22.0f / c.h, 0.071f, 0.075f, 0.086f, 0.92f * a);   // the hero does not leak through the glass
    { TxtLinha t = txt_linha_corta(TXT_PG_ROTULO, tit, 150, 153, 162, 255, c.w - 40.0f);
      txt_desenhar_alpha(t, c.x + 24.0f, c.y + 18.0f, a); }
    for (k = 0; k < nIt; k++) {
      GfxRect r = { c.x + 12.0f, c.y + 52.0f + (float)k * 58.0f, c.w - 24.0f, 50.0f };
      int foc = k == fopFoco, cc = foc ? tf2 : 225;
      TxtLinha t;
      if (foc) plrui_linha_foco(r, 18.0f, a);
      t = txt_linha_corta(TXT_BODY, it[k], cc, cc, cc, 255, r.w - 28.0f);
      txt_desenhar_alpha(t, r.x + 14.0f, r.y + (r.h - (float)t.h) * 0.5f, a);
    }
  }
  // THE SOURCE OPTIONS (holding OK): a card under the chip.
  if (fopAberto && fopModo == FOP_FONTE && fontesCol >= 2) {
    const GFonteLtv *F = &ltvF[fontesCol - 2];
    LtvPref *p = ltv_pref(F->chave, 0);
    char it[FOP_N][120];
    GfxRect c = { xf > 0 ? xf : x0, y + h + 10.0f, 560.0f, 52.0f + FOP_N * 58.0f };
    int k;
    snprintf(it[FOP_AZ], sizeof it[0], "%s: %s", i18n("Ordem dos grupos"),
             p && p->az ? "A\xe2\x80\x93Z" : i18n("do provedor"));
    { size_t u = (size_t)snprintf(it[FOP_FUSO], sizeof it[0], i18n("Horário da grade: %+.1f h"),
                                  (p ? p->fusoMin : 0) / 60.0);
      snprintf(it[FOP_FUSO] + u, sizeof it[0] - u, "  \xe2\x97\x82\xe2\x96\xb8"); }
    snprintf(it[FOP_GRUPOS], sizeof it[0], "%s", i18n("Escolher grupos"));
    snprintf(it[FOP_RECARREGAR], sizeof it[0], "%s", i18n("Recarregar"));
    snprintf(it[FOP_LIMPAR], sizeof it[0], "%s", i18n("Limpar lista de canais"));
    if (c.x + c.w > xm) c.x = xm - c.w;
    (void)wf;
    materialPainelGuia(c, 22.0f, a);
    gfx_cor(c, 22.0f / c.h, 0.071f, 0.075f, 0.086f, 0.92f * a);   // the hero does not leak through the glass
    { TxtLinha t = txt_linha_corta(TXT_PG_ROTULO, F->nome, 150, 153, 162, 255, c.w - 40.0f);
      txt_desenhar_alpha(t, c.x + 24.0f, c.y + 16.0f, a); }
    for (k = 0; k < FOP_N; k++) {
      GfxRect r = { c.x + 12.0f, c.y + 48.0f + (float)k * 58.0f, c.w - 24.0f, 50.0f };
      int foc = k == fopFoco, cc = foc ? tf : 225;
      TxtLinha t;
      if (foc) plrui_linha_foco(r, 18.0f, a);
      t = txt_linha_corta(TXT_BODY, it[k], cc, cc, cc, 255, r.w - 28.0f);
      txt_desenhar_alpha(t, r.x + 14.0f, r.y + (r.h - (float)t.h) * 0.5f, a);
    }
  }

}

static void ponteiroLimpar(int i, int b) { (void)b; limparFoco = i; }
static void desenharLimpar(float a) {
  // CONFIRMATION of "Limpar lista de canais": a central card, because the action erases the cache AND the list on screen:
  // without it, one wrong touch on the chip emptied the guide and the person did not know how to go back.
  if (limparConfirm) {
    ponteiro_camada();
    GfxRect c = { (NV_TELA_W - 640.0f) * 0.5f, (NV_TELA_H - 300.0f) * 0.5f, 640.0f, 300.0f };
    TxtLinha t;
    int tf2 = 240; // The focus surface stays dark for every accent.
    gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.55f * a);
    materialPainelGuia(c, 26.0f, a);
    gfx_cor(c, 26.0f / c.h, 0.071f, 0.075f, 0.086f, 0.94f * a);
    t = txt_linha(TXT_HEADLINE, i18n("Limpar a lista de canais?"), 240, 242, 248, 255);
    txt_desenhar_alpha(t, c.x + 36.0f, c.y + 32.0f, a);
    txt_bloco(TXT_BODY,
              i18n("Apaga a lista guardada deste perfil e recarrega dos addons e contas configurados."),
              200, 202, 210, c.x + 36.0f, c.y + 100.0f, c.w - 72.0f, 30.0f, a, 3);
    { GfxRect r0 = { c.x + 36.0f, c.y + 216.0f, (c.w - 84.0f) * 0.5f, 56.0f };
      GfxRect r1 = { r0.x + r0.w + 12.0f, r0.y, r0.w, r0.h };
      int f0 = limparFoco == 0;
      TxtLinha t0, t1;
      ponteiro_alvo(r0.x, r0.y, r0.w, r0.h, ponteiroLimpar, NULL, 0, 0);
      ponteiro_alvo(r1.x, r1.y, r1.w, r1.h, ponteiroLimpar, NULL, 1, 0);
      if (f0) plrui_linha_foco(r0, 18.0f, a); else plrui_linha_foco(r1, 18.0f, a);
      t0 = txt_linha(TXT_BODY, i18n("Limpar"), f0 ? tf2 : 225, f0 ? tf2 : 225, f0 ? tf2 : 225, 255);
      t1 = txt_linha(TXT_BODY, i18n("Cancelar"), !f0 ? tf2 : 225, !f0 ? tf2 : 225, !f0 ? tf2 : 225, 255);
      txt_desenhar_alpha(t0, r0.x + (r0.w - t0.w) * 0.5f, r0.y + (r0.h - t0.h) * 0.5f, a);
      txt_desenhar_alpha(t1, r1.x + (r1.w - t1.w) * 0.5f, r1.y + (r1.h - t1.h) * 0.5f, a);
    }
  }
}

// THE GROUP SELECTOR (M2): a central sheet of glass, one row per group of the source with a check box and the count; the
// "N de M canais" counter at the top turns red if the choice does not fit (the marking that would overflow is refused).
static void desenharGrupos(float a) {
  const GFonteLtv *F;
  float W = 980.0f, H = 840.0f, rowH = 52.0f, listaY, listaH, ar, ag, ab;
  GfxRect c;
  int i, n, vis, au, tf = ajustes_tinta_foco(), cota, conta;
  char tmp[200];
  if (!gpAberto || gpFonte >= nLtvF) return;
  F = &ltvF[gpFonte];
  n = 2 + gpN;
  c = (GfxRect){ (NV_TELA_W - W) * 0.5f, (NV_TELA_H - H) * 0.5f, W, H };
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0, 0, 0, 0, 0.62f * a);
  materialPainelGuia(c, 26.0f, a);
  gfx_cor(c, 26.0f / c.h, 0.071f, 0.075f, 0.086f, 0.94f * a);
  conta = gpConta(&au); cota = gpCota();
  // Cabecalho: titulo, fonte e o contador.
  { TxtLinha t = txt_linha(TXT_CALLOUT, i18n("Escolher grupos"), 240, 241, 246, 255);
    txt_desenhar_alpha(t, c.x + 36.0f, c.y + 26.0f, a); }
  { TxtLinha t = txt_linha_corta(TXT_CAPTION, F->nome, 150, 153, 162, 255, W * 0.4f);
    txt_desenhar_alpha(t, c.x + 36.0f, c.y + 70.0f, a); }
  { int estoura = conta > cota;
    snprintf(tmp, sizeof tmp, i18n("%d de %d"), conta, cota);
    { TxtLinha t = txt_linha(TXT_BODY, tmp, estoura ? 240 : 236, estoura ? 110 : 237, estoura ? 100 : 242, 255);
      GfxRect pl = { c.x + c.w - 36.0f - (float)t.w - 32.0f, c.y + 30.0f, (float)t.w + 32.0f, 44.0f };
      gfx_cor(pl, 0.5f, 1, 1, 1, 0.08f * a);
      txt_desenhar_alpha(t, pl.x + 16.0f, pl.y + (pl.h - (float)t.h) * 0.5f, a); }
    if (au) { TxtLinha t = txt_linha(TXT_CAPTION, i18n("Automático: a ordem do provedor, até onde cabe"), 150, 153, 162, 255);
      txt_desenhar_alpha(t, c.x + c.w - 36.0f - (float)t.w, c.y + 82.0f, a); } }
  // Linhas: 0 Aplicar, 1 Automatico, depois os grupos.
  listaY = c.y + 124.0f; listaH = c.h - 124.0f - 64.0f;
  vis = (int)(listaH / rowH);
  { float alvo = gpRol;
    if ((float)gpFoco < alvo) alvo = (float)gpFoco;
    if ((float)(gpFoco + 1) > alvo + (float)vis) alvo = (float)(gpFoco + 1 - vis);
    if (alvo < 0.0f) alvo = 0.0f;
    { static unsigned ult; gpRol = anim_mola(gpRol, alvo, anim_dt(&ult, SDL_GetTicks()), 26.0f); }
    if (alvo - gpRol < 0.01f && gpRol - alvo < 0.01f) gpRol = alvo; }
  gfx_recorte(c.x, listaY - 4.0f, c.w, listaH + 8.0f);
  for (i = 0; i < n; i++) {
    GfxRect r = { c.x + 16.0f, listaY + ((float)i - gpRol) * rowH, c.w - 32.0f, rowH - 4.0f };
    int foc = i == gpFoco, cc = foc ? tf : 225;
    TxtLinha t;
    float tx = r.x + 18.0f;
    if (r.y + r.h < listaY - 4.0f || r.y > listaY + listaH + 4.0f) continue;
    if (foc) plrui_linha_foco(r, 18.0f, a);
    if (i == 0) {
      t = txt_linha_corta(TXT_BODY, i18n("Aplicar e recarregar"), cc, cc, cc, 255, r.w - 40.0f);
      txt_desenhar_alpha(t, tx, r.y + (r.h - (float)t.h) * 0.5f, a);
    } else if (i == 1) {
      t = txt_linha_corta(TXT_BODY, i18n("Automático (ordem do provedor)"), cc, cc, cc, 255, r.w - 40.0f);
      txt_desenhar_alpha(t, tx, r.y + (r.h - (float)t.h) * 0.5f, a);
    } else {
      int g = i - 2, m = gpMarca[g];
      GfxRect b = { tx, r.y + (r.h - 26.0f) * 0.5f, 26.0f, 26.0f };
      if (m) gfx_cor(b, 0.28f, foc ? 0.10f : ar, foc ? 0.10f : ag, foc ? 0.10f : ab, a);
      else {
        gfx_cor(b, 0.28f, foc ? 0.0f : 1.0f, foc ? 0.0f : 1.0f, foc ? 0.0f : 1.0f, (foc ? 0.45f : 0.30f) * a);
        gfx_cor((GfxRect){ b.x + 2.0f, b.y + 2.0f, b.w - 4.0f, b.h - 4.0f }, 0.26f, 0.071f, 0.075f, 0.086f, 0.96f * a);
      }
      if (m) gfx_cor((GfxRect){ b.x + 7.0f, b.y + 7.0f, 12.0f, 12.0f }, 0.2f, foc ? 1.0f : 0.07f, foc ? 1.0f : 0.07f, foc ? 1.0f : 0.08f, a);
      snprintf(tmp, sizeof tmp, "%d", F->gi[g].n);
      { TxtLinha q = txt_linha(TXT_CAPTION, tmp, foc ? cc : 150, foc ? cc : 153, foc ? cc : 162, 255);
        txt_desenhar_alpha(q, r.x + r.w - 18.0f - (float)q.w, r.y + (r.h - (float)q.h) * 0.5f, a);
        t = txt_linha_corta(TXT_BODY, F->gi[g].nome, cc, cc, cc, 255, r.w - 130.0f - (float)q.w);
        txt_desenhar_alpha(t, tx + 44.0f, r.y + (r.h - (float)t.h) * 0.5f, a); }
    }
  }
  gfx_sem_recorte();
  // Footer: a hint, or the warning that it does not fit.
  { int aviso = gpAviso && SDL_GetTicks() - gpAvisoEm < 2500u;
    TxtLinha t = txt_linha_corta(TXT_CAPTION,
        aviso ? i18n("Esse grupo não cabe nesta TV. Desmarque outro antes.")
              : i18n("OK marca  ·  Voltar descarta"),
        aviso ? 240 : 128, aviso ? 130 : 130, aviso ? 110 : 138, 255, c.w - 72.0f);
    txt_desenhar_alpha(t, c.x + 36.0f, c.y + c.h - 46.0f, a); }
}

// --- header: [Cartoes | Lista]  [Addons]  [Preview]  clock -------------
// CHIPS: translucent glass at rest, one step lighter when selected (current mode, preview on), and FOCUS is a ring in the
// highlight color outside the chip: the language of the poster ring (NV_ANEL_FOCO), not the light fill of the large pills.
// Filling a 40 px chip at the top of the screen with white was the "fat beige button" in the owner's photo.
//
// Cartoes | Lista is ONE segmented control: a single track, with the chosen segment highlighted inside it. Addons and Preview
// are loose chips.
//
// Returns the x where the chips start, so the subtitle does not run past it.
// POINTER (#99) ON THE GUIDE. Through the same variables as the arrows: the chip of the top bar, the channel of the grid (list or
// cards), the row of the categories drawer, the search result and the row of the addons panel. The OK of the click follows the
// usual path. Drawer, search and panel are layers (only they count while open), and only with the animation settled.
static int buscaEstado;   // declared again with the search, further below
static int guiaCamadaAberta(void) { return catAberto || buscaEstado || painel || limparConfirm || opcoesAberto; }
#ifdef NV_TOUCH_UI
static int guiaVazioTelefone(void) {
  return telefoneui_ativo() && aberta && !overlay && !nCanais &&
    (estado == G_FALHOU || (fontesOk && !nFontes && estado != G_BAIXANDO));
}
static void ponteiroConfigGuia(int i, int b) {
  (void)i; (void)b;
  if (!guiaVazioTelefone() || guiaCamadaAberta() || falhas || xtFalha || m3uFalha) return;
  focoTopo = 1; topoCol = G_TOPO_OPCOES;
}
static int toqueVazioRolar(const PonteiroRolagem *e) {
  if (!guiaVazioTelefone() || guiaCamadaAberta()) return 0;
  int r = toquerol_evento(&toqueVazio, e);
  if (r && (e->fase == PONT_ROL_INICIO || e->fase == PONT_ROL_MOVER)) {
    okDesde = 0; okLongo = 0; dirSeg = 0; dicaDesde = 0;
  }
  return r;
}

/* The setup explanation belongs below the wrapped header. Its TV diagram
   uses fixed positions that cross the last phone chip and truncate its text. */
static void desenharVazioTelefone(const char *msg, int configurar, float a) {
  float topo = (gRetrato() ? gTopoFim : G_TOPO_Y + G_TOPO_H) + 40.0f;
  float fim = NV_TELA_H - 80.0f, area = fmaxf(0.0f, fim - topo);
  float textoH = txt_bloco_corta(TXT_V2_26, msg, 200, 202, 210,
                                 G_AREA_X, topo, G_AREA_W, 36.0f, 0, 0);
  float cardH[2] = {0}, tituloH[2] = {0}, subH[2] = {0};
  const char *tit[2] = {i18n("Addon de canais"), i18n("Portal IPTV")};
  const char *sub[2] = {i18n("Instalado na sua conta"), i18n("Cadastrado em Ajustes › Conta")};
  float altura = textoH;
  if (configurar) {
    altura += 28.0f;
    for (int i = 0; i < 2; i++) {
      tituloH[i] = txt_bloco_corta(TXT_HEADLINE, tit[i], 240, 242, 248,
                                   G_AREA_X + 24.0f, 0, G_AREA_W - 48.0f, 48.0f, 0, 0);
      subH[i] = txt_bloco_corta(TXT_V2_26, sub[i], 150, 153, 162,
                                G_AREA_X + 24.0f, 0, G_AREA_W - 48.0f, 36.0f, 0, 0);
      cardH[i] = 48.0f + tituloH[i] + 8.0f + subH[i];
      altura += cardH[i] + (i ? 0.0f : 16.0f);
    }
  }
  toquerol_vincular(&toqueVazio, (GfxRect){G_AREA_X, topo, G_AREA_W, area},
                    gfx_escala(), 0, fmaxf(0, altura - area), 1, &rolVazio);
  rolVazio = toquerol_clamp(rolVazio, 0, toqueVazio.maximo);
  if (!guiaCamadaAberta()) ponteiro_rolagem(toqueVazioRolar);
  gfx_recorte(G_AREA_X, topo, G_AREA_W, area);
  float y = topo - rolVazio;
  y += txt_bloco_corta(TXT_V2_26, msg, 200, 202, 210,
                       G_AREA_X, y, G_AREA_W, 36.0f, a, 0);
  if (configurar) {
    y += 28.0f;
    for (int i = 0; i < 2; i++) {
      GfxRect c = {G_AREA_X, y, G_AREA_W, cardH[i]};
      if (!i) plrui_botao_repouso(c, a);
      else gfx_cor(c, .08f, 1, 1, 1, .04f * a);
      txt_bloco_corta(TXT_HEADLINE, tit[i], 240, 242, 248,
                      c.x + 24.0f, c.y + 24.0f, c.w - 48.0f, 48.0f, a, 0);
      txt_bloco_corta(TXT_V2_26, sub[i], 150, 153, 162,
                      c.x + 24.0f, c.y + 32.0f + tituloH[i], c.w - 48.0f, 36.0f, a, 0);
      if (!i && a > .99f && !guiaCamadaAberta())
        ponteiro_alvo_faixa(c.x, c.y, c.w, c.h, topo, fim, ponteiroConfigGuia, NULL, 0, 0);
      y += cardH[i] + 16.0f;
    }
  }
  gfx_sem_recorte();
}
#endif
static void ponteiroTopo(int i, int b) {
  (void)b;
  if (guiaCamadaAberta() || i < 0 || i >= G_TOPO_N) return;
  focoTopo = 1; topoCol = i;
}
static void ponteiroCanal(int l, int i) {
  if (guiaCamadaAberta() || l < 0 || l >= nLinhas() || i < 0 || i >= linhaN(l)) return;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueGradeY); toquerol_limpar(&toqueLista);
  toquerol_limpar(toqueXde(l));
#endif
  focoTopo = 0; focoLin = l; focoCol = i;
}
#ifdef NV_TOUCH_UI
static void ponteiroCard(float x, float y, int l, int i) {
  float esquerda = fmaxf(x, G_AREA_X), direita = fminf(x + G_CARD_W, G_AREA_DIR);
  if (direita <= esquerda) return;
  ponteiro_alvo_faixa(esquerda, y, direita - esquerda, G_CARD_H, G_TOPO - 8.0f,
                     G_L_BASE, ponteiroCanal, NULL, l, i);
}
static void desenharCardVisivel(GCanal *c, float x, float y, int l, int i,
                                float foco, float a, time_t agoraT) {
  if (x + G_CARD_W <= G_AREA_X || x >= G_AREA_DIR) return;
  if (a > 0.99f) ponteiroCard(x, y, l, i);
  desenharCard(c, x, y, foco, a, agoraT);
}
#endif
static void ponteiroCategoria(int i, int b) {
  (void)b;
  if (!catAberto || i < 0 || i >= nLinhas()) return;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueCat);
#endif
  catFoco = i;
}
static void ponteiroAddon(int i, int b) {
  (void)b;
  if (!painel || i < 0 || i >= painelN()) return;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueAddon);
#endif
  paFoco = i;
}

static void gTopoRotulos(const char **rot) {
  rot[G_TOPO_BUSCAR] = i18n("Buscar");
  rot[G_TOPO_CATEGORIAS] = i18n("Categorias");
  rot[G_TOPO_CARTOES] = i18n("Cartões");
  rot[G_TOPO_LISTA]   = i18n("Lista");
  rot[G_TOPO_OPCOES]  = i18n("Opções");
  rot[G_TOPO_ADDONS]  = i18n("Addons");
  rot[G_TOPO_FILTROS] = i18n("Filtros da Live TV");
  // DIAGNOSTIC on the bar (owner, 01/10: the Android controller has no GREEN key). Green stays as a shortcut where it exists.
  rot[G_TOPO_DIAG]    = i18n("Diagnóstico");
  rot[G_TOPO_LIMPAR]  = i18n("Limpar lista de canais");
  rot[G_TOPO_PREVIEW] = previewLigado ? i18n("Preview: sim") : i18n("Preview: não");
}

static void gTopoLarguras(const char **rot, float *w) {
  for (int i = 0; i < G_TOPO_N; i++)
    w[i] = (float)txt_largura(G_CHIP_TEXTO, rot[i])
           + 2.0f * G_CHIP_PAD
           + (i == G_TOPO_PREVIEW ? 20.0f : (i == G_TOPO_CATEGORIAS || i == G_TOPO_BUSCAR) ? 26.0f : 0.0f);
}

// Four control groups stay below the title and clear of channel art.
static void gTopoAjustar(float *w, float *xs, float right) {
  float x = G_AREA_X;
  right = fminf(right, G_INFO_X + G_INFO_W);
  float available = fmaxf(0.0f, right - x - 12.0f * (G_TOPO_PRIMARIOS - 2));
  float total = 0.0f;
  for (int i = 0; i < G_TOPO_PRIMARIOS; i++) total += w[i];
  if (total > available) {
    // Water-fill: short labels keep their width; only long labels ellipsize.
    float lo = 0.0f, hi = total;
    for (int step = 0; step < 20; step++) {
      float cap = (lo + hi) * 0.5f, used = 0.0f;
      for (int i = 0; i < G_TOPO_PRIMARIOS; i++) used += fminf(w[i], cap);
      if (used > available) hi = cap; else lo = cap;
    }
    for (int i = 0; i < G_TOPO_PRIMARIOS; i++) w[i] = fminf(w[i], lo);
  }
  for (int i = 0; i < G_TOPO_PRIMARIOS; i++) {
    xs[i] = x;
    x += w[i] + (i == G_TOPO_CARTOES ? 0.0f : 12.0f);
  }
}

static void gTopoMedir(void) {
#ifdef NV_TOUCH_UI
  if (gRetrato()) {
    const char *rot[G_TOPO_N];
    float w[G_TOPO_N];
    gTopoRotulos(rot);
    gTopoLarguras(rot, w);
    gTopoDistribuir(w);
  }
#endif
}

static void ponteiroOpcao(int i, int b) {
  (void)b;
  if (opcoesAberto && i >= G_TOPO_ADDONS && i <= G_TOPO_PREVIEW) opcoesFoco = i;
}

static void desenharOpcoes(float a) {
  if (!opcoesAberto) return;
  const char *rot[G_TOPO_N];
  float w[G_TOPO_N], xs[G_TOPO_N];
  gTopoRotulos(rot); gTopoLarguras(rot, w);
  gTopoAjustar(w, xs, G_INFO_X + G_INFO_W);
  float mw = 0;
  for (int i = G_TOPO_ADDONS; i <= G_TOPO_PREVIEW; i++) mw = fmaxf(mw, w[i]);
  // Casa (2026-12-12): as wide as the longer of the two Preview states, so toggling it does not resize the window.
  mw = fmaxf(mw, w[G_TOPO_PREVIEW] - (float)txt_largura(G_CHIP_TEXTO, rot[G_TOPO_PREVIEW]) +
                 fmaxf((float)txt_largura(G_CHIP_TEXTO, "Preview: sim"), (float)txt_largura(G_CHIP_TEXTO, "Preview: não")));
  mw = fminf(mw + 32.0f, gRetrato() ? G_AREA_W : G_INFO_W);
  float x = fmaxf(G_AREA_X, xs[G_TOPO_OPCOES] + w[G_TOPO_OPCOES] - mw);
  float y = G_CHIPS_Y + G_TOPO_H + 12.0f;
#ifdef NV_TOUCH_UI
  if (gRetrato()) { x = G_AREA_X; y = gTopoFim + 12.0f; }
#endif
  GfxRect panel = {x, y, mw, 5 * 56.0f + 24.0f};
  gfx_vidro_ou_solido(panel, 28.0f / panel.h, GFX_VIDRO_DENS, a, .071f, .075f, .086f, .98f);
  for (int i = G_TOPO_ADDONS; i <= G_TOPO_PREVIEW; i++) {
    GfxRect row = {x + 12, y + 12 + (i - G_TOPO_ADDONS) * 56.0f, mw - 24, 56};
    int foco = i == opcoesFoco;
    if (foco) plrui_linha_foco(row, 20.0f, a);
    TxtLinha t = txt_linha_corta(G_CHIP_TEXTO, rot[i], foco ? 243 : 196,
                                foco ? 242 : 198, foco ? 239 : 206, 255, row.w - 32);
    txt_desenhar_alpha(t, row.x + 16, row.y + (row.h - t.h) * .5f, a);
    if (a > .99f) ponteiro_alvo(row.x, row.y, row.w, row.h, ponteiroOpcao, NULL, i, 0);
  }
}

static float desenharTopo(float a) {
  const char *rot[G_TOPO_N];
  float w[G_TOPO_N], xs[G_TOPO_N], x, ar, ag, ab, seg0, tituloDir;
  int i;
  gTopoRotulos(rot);
  gTopoLarguras(rot, w);
  ajustes_acento(&ar, &ag, &ab);

  // Clock on the right margin, at the height of the chips.
  { time_t tt = time(NULL); struct tm lt; char hora[12];
    TxtLinha t;
    localtime_r(&tt, &lt); hora_tela(hora, sizeof hora, &lt);
    t = txt_linha(TXT_CALLOUT, hora, 236, 237, 242, 255);
    x = G_AREA_DIR - (float)t.w;
    txt_desenhar_alpha(t, x, G_TOPO_Y + (G_TOPO_H - (float)t.h) * 0.5f, a);
    // Casa (2026-12-12): the chips stop at a fixed point, not at today's width of the hour.
    x = G_AREA_DIR - txt_largura_fixa(TXT_CALLOUT, hora) - 36.0f; }
  tituloDir = x;

  gTopoAjustar(w, xs, tituloDir);
#ifdef NV_TOUCH_UI
  if (gRetrato()) for (i = 0; i < G_TOPO_PRIMARIOS; i++) {
    xs[i] = gTopoRects[i].x;
    w[i] = gTopoRects[i].w;
  }
#endif
  seg0 = xs[G_TOPO_CARTOES];
  // Trilho do controle segmentado.
  { GfxRect tr = { seg0, G_CHIPS_Y, w[G_TOPO_CARTOES] + w[G_TOPO_LISTA], G_TOPO_H };
#ifdef NV_TOUCH_UI
    if (gRetrato()) tr.y = gTopoRects[G_TOPO_CARTOES].y;
#endif
    if (ajustes_vidro()) gfx_vidro_folha(tr, 0.5f, a);
    else gfx_cor(tr, 0.5f, 0.114f, 0.118f, 0.137f, a); }

  for (i = 0; i < G_TOPO_PRIMARIOS; i++) {
    float f = animTopo[i];
    int seg = i == G_TOPO_CARTOES || i == G_TOPO_LISTA;
    int sel = i == G_TOPO_PREVIEW ? previewLigado
            : i == G_TOPO_CATEGORIAS ? catAberto != 0
            : seg ? ((i == G_TOPO_LISTA) == modoLista) : 0;
    GfxRect r = { xs[i], G_CHIPS_Y, w[i], G_TOPO_H };
#ifdef NV_TOUCH_UI
    if (gRetrato()) r = gTopoRects[i];
#endif
    int ct;
    if (!overlay && !guiaCamadaAberta() && a > 0.99f) ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroTopo, NULL, i, 0);
    if (seg) {
      // Segment: only the chosen one has a surface, 3 px inside the track.
      GfxRect ir = { r.x + 3.0f, r.y + 3.0f, r.w - 6.0f, r.h - 6.0f };
      if (f > 0.5f) plrui_pilula_foco(ir, a);
      else if (sel) {
        if (ajustes_vidro()) gfx_cor(ir, 0.5f, 1, 1, 1, 0.14f * a);
        else gfx_cor(ir, 0.5f, 0.204f, 0.212f, 0.243f, a);
      }
    } else {
      // Glass UI CHIP: white 8% at rest, on 14%, focus = a full pill in the accent (no ring).
      if (f > 0.5f) plrui_pilula_foco(r, a);
      else if (sel) { if (ajustes_vidro()) gfx_cor(r, 0.5f, 1, 1, 1, 0.14f * a);
                      else gfx_cor(r, 0.5f, 0.204f, 0.212f, 0.243f, a); }
      else plrui_botao_repouso(r, a);
    }
    ct = f > 0.5f ? ajustes_tinta_foco() : sel ? 245 : 168;
    { // ct+1 overflowed 255 -> 0 on the green channel (white ink = magenta on focus).
      float iconeW = i == G_TOPO_PREVIEW ? 20.0f
                   : (i == G_TOPO_CATEGORIAS || i == G_TOPO_BUSCAR) ? 26.0f : 0.0f;
      TxtLinha t = txt_linha_corta(G_CHIP_TEXTO, rot[i], ct, ct < 255 ? ct + 1 : 255,
                          ct + 5 > 255 ? 255 : ct + 5, 255, r.w - 2.0f * G_CHIP_PAD - iconeW);
      float tx = r.x + (r.w - (float)t.w) * 0.5f;
      if (i == G_TOPO_PREVIEW) {
        // State dot: green on, gray off. The text already says it, the dot is what is read at a glance.
        GfxRect d = { r.x + G_CHIP_PAD, r.y + (r.h - 10.0f) * 0.5f, 10.0f, 10.0f };
        if (f > 0.5f) { float k = (float)ct / 255.0f; gfx_cor(d, 0.5f, k, k, k, a); }
        else if (previewLigado) gfx_cor(d, 0.5f, 0.30f, 0.84f, 0.46f, a);
        else               gfx_cor(d, 0.5f, 0.42f, 0.43f, 0.47f, a);
        tx = d.x + 20.0f;
      } else if (i == G_TOPO_BUSCAR) {
        // The magnifier of the side menu: the chip reads as search before the text.
        float c = (float)ct / 255.0f;
        gfx_icone((GfxRect){ r.x + G_CHIP_PAD - 2.0f, r.y + (r.h - 20.0f) * 0.5f, 20.0f, 20.0f },
                  "menu_search", c, c, c, a);
        tx = r.x + G_CHIP_PAD + 26.0f;
      } else if (i == G_TOPO_CATEGORIAS) {
        // Three "list" lines: the chip reads as a menu before the text.
        float c = (float)ct / 255.0f, gx = r.x + G_CHIP_PAD, gy = r.y + (r.h - 14.0f) * 0.5f;
        int k;
        for (k = 0; k < 3; k++)
          gfx_cor((GfxRect){ gx, gy + 6.0f * (float)k, 16.0f, 2.0f }, 0.5f, c, c, c, a);
        tx = gx + 26.0f;
      }
      txt_desenhar_alpha(t, tx, r.y + (r.h - (float)t.h) * 0.5f, a); }
  }
  return gRetrato() ? tituloDir : xs[G_TOPO_BUSCAR];
}

// --- list mode ---------------------------------------------------------------------
// Start of the time window: the previous full half hour before now, plus the offset requested with RIGHT. A ruler in half hours,
// because that is how the TV grid has always been read; the eye already knows where to look.
static time_t janelaIni(time_t agoraT) {
  return (agoraT / 1800) * 1800 + (time_t)(tempoDesloc() * 60.0f);
}
// Casa (15/12/2026): same, with the animated offset: only for drawing the grid cells and the ruler.
static time_t janelaIniVis(time_t agoraT) {
  return (agoraT / 1800) * 1800 + (time_t)(tempoDeslocVis() * 60.0f);
}

// The instant that focus points to: now, or TEN MINUTES after the start of the window when it was moved ahead. The focused cell
// is the program covering this instant. The ten minutes exist because the exact start of the window usually falls in the tail of
// the previous program (01:32-02:02 in a window that opens at 02:00), and the ring would embrace a 20 px sliver.
static time_t instanteFoco(time_t agoraT) {
  if (!modoLista || tempoDesloc() == 0) return agoraT;   // Casa (2026-12-11): also in the past
  return janelaIni(agoraT) + 10 * 60;
}

// Casa (2026-12-15): pilX is the centre of the "now" hour pill drawn over the ruler (negative when there is
// none). A half-hour label the pill would cover is skipped: at 17:01 the pill hid "17:00" and only its last
// "0" peeked out on the right.
static void desenharReguaEm(float a, time_t ini, float yR, float pilX);
static void desenharRegua(float a, time_t ini, float pilX) { desenharReguaEm(a, ini, G_TOPO, pilX); }
static void desenharReguaEm(float a, time_t ini, float yR, float pilX) {
  float ppm = G_L_FAIXA_W / (float)G_L_JANELA_MIN;
  int i, n = G_L_JANELA_MIN / G_L_PASSO_MIN;
  // Casa (15/12/2026): ticks are anchored to real half hours and clipped to the time band, so while the window
  // slides (janelaVis) they move with the cells and enter/leave at the edges instead of jumping.
  time_t reguaIni = (ini / (G_L_PASSO_MIN * 60)) * (G_L_PASSO_MIN * 60);
  n++;
  gfx_recorte(G_L_FAIXA_X, yR - 2.0f, G_L_FAIXA_W, 40.0f);
  for (i = 0; i < n; i++) {
    char h[12];
    time_t tick = reguaIni + (time_t)i * G_L_PASSO_MIN * 60;
    float x = G_L_FAIXA_X + (float)(tick - ini) / 60.0f * ppm;
    TxtLinha t;
#ifdef NV_TOUCH_UI
    if (telefoneui_ativo() && (x < G_L_FAIXA_X || x >= G_AREA_DIR)) continue;
#endif
    if (x < G_L_FAIXA_X - (float)G_L_PASSO_MIN * ppm) continue;
    fmtHora(tick, h, sizeof h);
    t = txt_linha(TXT_DET_META2, h, 160, 163, 172, 255);
    // Label just to the right of the tick, as in the reference grids: the tick marks the instant,
    // the label reads together with it.
#ifdef NV_TOUCH_UI
    if (!gRetrato() || (float)t.w <= G_AREA_DIR - x - 10.0f)
#endif
    if (pilX < 0.0f || x + 10.0f + (float)t.w < pilX - 60.0f || x + 10.0f > pilX + 60.0f)
      txt_desenhar_alpha(t, x + 10.0f, yR + 2.0f, a);
    gfx_cor((GfxRect){ x, yR + 4.0f, 1.0f, 30.0f }, 0.0f, 1, 1, 1, 0.20f * a);
    // Meio da meia hora: tique curto.
    if (!gRetrato() || x + 15.0f * ppm < G_AREA_DIR)
      gfx_cor((GfxRect){ x + 15.0f * ppm, yR + 26.0f, 1.0f, 8.0f }, 0.0f,
              1, 1, 1, 0.12f * a);
  }
  gfx_sem_recorte();
  gfx_cor((GfxRect){ G_AREA_X, yR + 34.0f, G_AREA_W, 1.0f }, 0.0f,
          1, 1, 1, 0.08f * a);
}

// Grid surfaces: warm grays in steps, from the deepest to the focused one.
// Only four values, and in STEPS: a text color per frame would rasterize the line on every frame
// (see ctxmenu.c); the surface can vary, the text cannot.
#define G_SUP_COL      0.092f   // coluna do canal
#define G_SUP_COL_FOCO 0.165f
#define G_SUP_FUTURO   0.108f
#define G_SUP_NO_AR    0.150f
#define G_SUP_FOCO     0.235f

// The row of a channel in list mode, in TWO PASSES: `passo` 0 paints the surfaces, 1 paints the logo and
// text. Between the two, guia_desenhar darkens the PAST (the strip before the "now" line) all at once, over
// the surfaces and under the text: the program on air starts in the past and has to stay readable.
//
// With `alvo`, it returns the rectangle that the focus ring must embrace: the cell of the program at `tFoco`,
// or the whole "no grid" strip.
// Cell height: G_L_CEL on the grid, smaller on the mini guide strip.
static float gCel = 72.0f;
// The channel on air gets the highlight-color bar in the column (only on the strip, where focus can be far from it).
static const char *gIdNoAr = "";
static void desenharLinhaLista(GCanal *c, float y, int focada, float a,
                               time_t agoraT, time_t ini, time_t tFoco,
                               int passo, float agoraX, GfxRect *alvo) {
  float h = gCel;
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo() && !overlay) h = G_L_CEL;
#endif
  int textoRetrato = gRetrato() && h >= 70.0f;
  float raioB = 10.0f / h;
  time_t fimJ = ini + (time_t)G_L_JANELA_MIN * 60;
  float ppm = G_L_FAIXA_W / (float)G_L_JANELA_MIN;
  GfxRect col = { G_AREA_X, y, G_L_COL, h };
  // XMLTV grid or, on Xtream, the short one (#158): see gFaixa.
  int epg = gEstadoGrade(c);

  if (passo == 0) {
    // GLASS UI: the channel column has no surface of its own; the focus is the surface of the WHOLE ROW (drawn by the
    // caller). Only the logo gets a plate.
    GfxRect pl = { G_AREA_X + G_L_NUM_W + 8.0f, y + (h - 52.0f) * 0.5f, 96.0f, 52.0f };
    gfx_cor(pl, 0.28f, 1, 1, 1, (focada ? 0.12f : 0.07f) * a);
    if (gIdNoAr[0] && !strcmp(c->id, gIdNoAr)) {
      float ar, ag, ab;
      ajustes_acento(&ar, &ag, &ab);
      gfx_cor((GfxRect){ col.x - 4.0f, col.y + (h - 28.0f) * 0.5f, 4.0f, 28.0f }, 0.5f,
              ar, ag, ab, a);
    }
  } else {
    char num[16];
    TxtLinha n;
    snprintf(num, sizeof num, "%d", c->numero);
    // Casa (2026-12-15): the channel number moved from a small line under the name to its own column before the logo,
    // in the name's size (owner 15/12: "on the left, before the logo, and not so small"). Right-aligned, so 1 and 101
    // line up like on a TV remote's list.
    n = txt_linha(textoRetrato ? TXT_V2_ROT : TXT_ILHA_NOME, num, 172, 171, 169, 255);
    // Casa (2026-12-15): a 4-5 digit number (M3U lists number from 1000 up) would touch the logo plate: it drops
    // to the old small size instead, so the column never grows and the logos stay in line.
    if ((float)n.w > G_L_NUM_W - 4.0f && textoRetrato) n = txt_linha(TXT_ILHA_NOME, num, 172, 171, 169, 255);
    if ((float)n.w > G_L_NUM_W - 4.0f) n = txt_linha(TXT_DET_META2, num, 172, 171, 169, 255);
    txt_desenhar_alpha(n, fmaxf(G_AREA_X, G_AREA_X + G_L_NUM_W - 4.0f - (float)n.w), y + (h - (float)n.h) * 0.5f, a);
    { GfxRect cx = { G_AREA_X + G_L_NUM_W + 14.0f, y + (h - 44.0f) * 0.5f, 84.0f, 44.0f };
      logoNaCaixa(c, cx, 76.0f, 36.0f, G_LOGO_CLARO, a); }
    { float nx = G_AREA_X + G_L_NUM_W + 120.0f;
      float tw = G_L_COL - G_L_NUM_W - 120.0f - 16.0f - (c->fav ? 30.0f : 0.0f);
      int ct = focada ? 255 : 222;
      TxtLinha t = txt_linha_corta(textoRetrato ? TXT_V2_ROT : TXT_ILHA_NOME, c->nome, ct, ct, ct - 4, 255, tw);
      txt_desenhar_alpha(t, nx, y + (h - (float)t.h) * 0.5f, a);
      if (c->fav) {
        TxtLinha st = txt_linha(TXT_DET_META2, "\xe2\x98\x85", 255, 214, 90, 255);
        txt_desenhar_alpha(st, G_AREA_X + G_L_COL - 16.0f - (float)st.w,
                           y + (h - (float)st.h) * 0.5f, a);
      } }
  }
  if (alvo) *alvo = col;

  if (epg >= 0) {
    EpgProg ps[16];
    int n = gFaixa(c, ini, fimJ, ps, 16), k, desenhou = 0;
    if (n > 16) n = 16;
    for (k = 0; k < n; k++) {
      time_t i0 = ps[k].ini > ini ? ps[k].ini : ini;
      time_t i1 = ps[k].fim < fimJ ? ps[k].fim : fimJ;
      float x1 = G_L_FAIXA_X + (float)(i0 - ini) / 60.0f * ppm;
      float x2 = G_L_FAIXA_X + (float)(i1 - ini) / 60.0f * ppm;
      int atual = ps[k].ini <= agoraT && agoraT < ps[k].fim;
      int foc = focada && ps[k].ini <= tFoco && tFoco < ps[k].fim;
      GfxRect b = { x1 + 3.0f, y, x2 - x1 - 6.0f, h };
      if (b.w < 6.0f) continue;
      desenhou = 1;
      if (foc && alvo) *alvo = b;
      if (passo == 0) {
        // Superficie branca em alfa: foco 18%, no ar 8%, futuro 4%.
        float l = foc ? 0.18f : atual ? 0.08f : 0.04f;
        gfx_cor(b, raioB, 1, 1, 1, l * a);
        if (atual && ps[k].fim > ps[k].ini) {
          float f = anim_clamp((float)(agoraT - ps[k].ini) / (float)(ps[k].fim - ps[k].ini), 0.0f, 1.0f);
          float ar3, ag3, ab3, bw = b.w - 28.0f;
          ajustes_acento(&ar3, &ag3, &ab3);
#ifdef NV_TOUCH_UI
          if (!telefoneui_ativo() || bw > 0.0f) {
#endif
          gfx_cor((GfxRect){ b.x + 14.0f, b.y + h - 5.0f, bw, 3.0f }, 0.5f, 1, 1, 1, 0.14f * a);
          if (bw * f > 1.0f)
            gfx_cor((GfxRect){ b.x + 14.0f, b.y + h - 5.0f, bw * f, 3.0f }, 0.5f, ar3, ag3, ab3, a);
#ifdef NV_TOUCH_UI
          }
#endif
        }
        continue;
      }
      // Label only where it fits: the house rule is to draw FEWER labels, never a smaller font. Title above 64 px, time above 150.
      if (b.w > 64.0f) {
        int ct = foc ? 255 : atual ? 238 : 150;
        // The title of a program that started before the window starts at the visible edge of the window. Text comes AFTER the
        // veil of the past, so the program on air stays clear even when it begins before the "now" line.
        float tx = b.x + 14.0f;
        // REMINDER BELL in the right corner of the cell. A grid that moved the program's time takes the reminder with it (see lembrete.h).
        int li = ps[k].ini > agoraT ? lembrete_achar(c->id, ps[k].ini, ps[k].titulo) : -1;
        float sinoW = li >= 0 && b.w > 64.0f ? 30.0f : 0.0f;
        TxtLinha t = txt_linha_corta(textoRetrato ? TXT_V2_ROT : TXT_CW_TITULO, ps[k].titulo, ct, ct, ct, 255,
                                     b.x + b.w - 14.0f - tx - sinoW);
        if (li >= 0) {
          float ar2, ag2, ab2;
          const Lembrete *lm = lembrete_item(li);
          if (lm->ini != ps[k].ini || lm->fim != ps[k].fim) lembrete_ajustar(li, ps[k].ini, ps[k].fim);
          ajustes_acento(&ar2, &ag2, &ab2);
          gfx_icone((GfxRect){ b.x + b.w - 34.0f, y + (h < 70.0f ? (h - 22.0f) * 0.5f : 10.0f),
                               22.0f, 22.0f }, "sino", ar2, ag2, ab2, a);
        }
        if (h < 70.0f) {
          // Low cell (strip): only the title, centered, and the bar of how much has already passed in the program on air: the
          // ruler on top gives the times.
          txt_desenhar_alpha(t, tx, y + (h - (float)t.h) * 0.5f - 2.0f, a);
        } else
        txt_desenhar_alpha(t, tx, y + 7.0f, a);
        if (b.w > 120.0f && h >= 70.0f) {
          char h1[12], h2[12], faixa[24];
          int cm = foc ? 200 : 146;
          TxtLinha m;
          fmtHora(ps[k].ini, h1, sizeof h1); fmtHora(ps[k].fim, h2, sizeof h2);
          snprintf(faixa, sizeof faixa, "%s \xe2\x80\x93 %s", h1, h2);
          // A half-hour time ("00:54 ...") says nothing: whole or nothing.
          m = txt_linha(gRetrato() ? TXT_V2_28 : TXT_DET_META2, faixa, cm, cm + 2, cm + 8, 255);
          if ((float)m.w <= b.x + b.w - 14.0f - tx)
            txt_desenhar_alpha(m, tx, y + (gRetrato() ? 58.0f : 41.0f), a);
        }
      }
    }
    if (desenhou) return;
  }

  // NO GRID (or a grid that does not cover this window): ONE discreet cell across the whole strip, with the sentence starting at
  // the "now" line, instead of the row of empty gray bars that looked like a defect.
  { GfxRect b = { G_L_FAIXA_X + 3.0f, y, G_L_FAIXA_W - 6.0f, h };
    if (focada && alvo) *alvo = b;
    if (passo == 0) {
      if (epg == -1) gfx_esqueleto(b, raioB, 0.095f, 0.097f, 0.105f, a);
      else {
        float l = focada ? 0.105f : 0.068f;
        gfx_cor(b, raioB, l, l, l, a);
      }
    } else {
      int ct = focada ? 176 : 118;
      const char *m = epg == -1 ? i18n("Carregando programação…")
                    : epg == -3 ? i18n("Não foi possível carregar a programação")
               : epg == -2 ? i18n("Sem grade de programação")
                                : i18n("Sem próximos programas");
      float tx = agoraX > b.x + 20.0f ? agoraX + 18.0f : b.x + 20.0f;
      TxtLinha t = txt_linha_corta(TXT_DET_META, m, ct, ct + 2, ct + 8, 255,
                                   b.x + b.w - 20.0f - tx);
      txt_desenhar_alpha(t, tx, y + (h - (float)t.h) * 0.5f, a);
    } }
}

// --- painel de addons -------------------------------------------------------------
static void desenharPainelAddons(float a) {
  float x = G_PA_X + G_PA_MARG, w = G_PA_W - 2.0f * G_PA_MARG;
  float ar, ag, ab, y0 = G_PA_LISTA_Y;
  int n = paN, i, vidro = ajustes_vidro();
  int tf = 243;
  ajustes_acento(&ar, &ag, &ab);

  ponteiro_camada();
#ifdef NV_TOUCH_UI
  if (painel) {
    float area = NV_TELA_H - 80.0f - y0;
    float fim = paFim();
    toquerol_vincular(&toqueAddon, (GfxRect){ G_PA_X, y0, G_PA_W, area }, gfx_escala(), 0.0f, fmaxf(0.0f, fim - area), 1, &paRol);
    ponteiro_rolagem(toqueAddonRolar);
  }
#endif
  { GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, 0, 0, 0, (vidro ? 0.30f : 0.42f) * a); }
  // FLOATING PANEL like the Saved one and the side bar (21/09/2026): 24 px off the top and bottom, corners of 28 px on the smaller
  // side, translucent, ONE diffused light in the highlight color from the top right corner, attached to the corners (GFX_LUZ).
  // The veil of full screen above is already the first layer.
  { GfxRect p = { G_PA_X, 24.0f, G_PA_W, NV_TELA_H - 48.0f };
    materialPainelGuia(p, 28.0f, a); }

  { TxtLinha t = txt_linha(TXT_HEADLINE, i18n("Addons de canais"), 240, 242, 248, 255);
    txt_desenhar_alpha(t, x, 64.0f, a); }
  // WHILE THE GUIDE RELOADS BECAUSE OF A KEY PRESSED HERE, the panel says so in place of the hint. Installing or turning on an addon
  // triggers the background reload (painelAplicar), and without a notice the person saw "Installed" and no new channel, for seconds:
  // the owner's request of 18/09.
  if (paMexeu && (fioVivo || recarregarPend)) {
    TxtLinha t = txt_linha(TXT_CAPTION, i18n("Atualizando a lista de canais…"), ar * 255, ag * 255, ab * 255, 255);
    txt_desenhar_alpha(t, x, 118.0f, a);
  } else
  txt_bloco(TXT_CAPTION,
            i18n("Ligar ou desligar aqui vale para o app inteiro, não só para o guia."),
            150, 153, 162, x, 118.0f, w, 28.0f, a, 2);

  gfx_recorte(G_PA_X, y0 - 8.0f, G_PA_W, NV_TELA_H - 80.0f - y0 + 8.0f);

  { TxtLinha t = txt_linha(TXT_CAPTION, i18n("NA SUA CONTA"), 148, 200, 255, 255);
    txt_desenhar_alpha(t, x, y0 - paRol, a); }
  if (n == 0) {
    TxtLinha t = txt_linha(TXT_CAPTION, i18n("Nenhum addon de canais nesta conta."), 150, 153, 162, 255);
    txt_desenhar_alpha(t, x, y0 + 36.0f - paRol, a);
  }
  for (i = 0; i < painelN(); i++) {
    float yi = y0 + paItemY(i) - paRol;
    GfxRect row = { x, yi, w, (i < n ? G_PA_ROW : G_PA_ROW_REC) - 8.0f };
    int f = i == paFoco;
    if (yi + row.h < y0 - 8.0f || yi > NV_TELA_H - 80.0f) continue;
    if (a > 0.99f) ponteiro_alvo_faixa(row.x, row.y, row.w, row.h, y0 - 8.0f, NV_TELA_H - 80.0f, ponteiroAddon, NULL, i, 0);
    // The resting row is part of the sheet; only the focused row gets the common light surface of the lists, with no glare or accent block.
    if (f) plrui_linha_foco(row, 20.0f, a);
    if (i < n) {
      int ai = paIdx[i];
      int sc = sabeCanal(addons_base(ai));
      int ligado = addons_ativo(ai);
      // MANIFEST THAT DID NOT RESPOND (probe already ran, addon on): the guide says so instead of "still not checked" (#283).
      int semResposta = sc == -1 && ligado && nSabe > 0 && !fioVivo && !recarregarPend;
      const char *sub0 = sc == 1 ? i18n("Fornece canais")
                      : sc == 0 ? i18n("Sem catálogo de canais")
                      : (fioVivo || recarregarPend) ? i18n("Carregando canais…")
                      : semResposta ? i18n("Addon demorou ou não respondeu")
                                : i18n("Ainda não conferido pelo guia");
      char subBuf[200];
      const char *sub = sub0;
      if (baseOculta(addons_base(ai))) {
        snprintf(subBuf, sizeof subBuf, "%s  ·  %s", sub0, i18n("Oculto no guia"));
        sub = subBuf;
      }
      GfxRect pill = { x + w - 24.0f - 136.0f, yi + (row.h - 40.0f) * 0.5f, 136.0f, 40.0f };
#ifdef NV_TOUCH_UI
      if (telefoneui_ativo()) pill.y = yi + 22.0f;
#endif
      float txtW = pill.x - 24.0f - (x + 24.0f);
      {
        TxtLinha t = f ? txt_linha_corta(TXT_BODY, addons_nome(ai), tf, tf, tf, 255, txtW)
                       : txt_linha_corta(TXT_BODY, addons_nome(ai), 240, 241, 245, 255, txtW);
        txt_desenhar_alpha(t, x + 24.0f, yi + 12.0f, a); }
      { TxtLinha t = f ? txt_linha_corta(TXT_CAPTION, sub, 190, 192, 200, 255, txtW)
                       : txt_linha_corta(TXT_CAPTION, sub, 150, 153, 162, 255, txtW);
        txt_desenhar_alpha(t, x + 24.0f, yi + 48.0f, a); }
      // ON = filled pill; OFF = just the ring. Filling is what the app uses for "this one", and the ring is what is left for "could be":
      // without inventing a phone toggle that cannot be read at 3 m.
      if (ligado) {
        if (f) gfx_cor(pill, 0.5f, 0.11f, 0.115f, 0.13f, a);
        else   gfx_cor(pill, 0.5f, 0.86f, 0.865f, 0.88f, a);
        { TxtLinha t = f ? txt_linha(TXT_CAPTION, i18n("Ligado"), 240, 241, 245, 255)
                         : txt_linha(TXT_CAPTION, i18n("Ligado"), 20, 21, 25, 255);
          txt_desenhar_alpha(t, pill.x + (pill.w - t.w) * 0.5f, pill.y + (pill.h - t.h) * 0.5f, a); }
      } else {
        float c = 0.72f;
        gfx_rect(pill, 0, GFX_ANEL, 0, 0.05f, 0, 0.5f, c, c, c + 0.02f, 0.9f * a);
        { TxtLinha t = txt_linha(TXT_CAPTION, i18n("Desligado"), 190, 192, 200, 255);
          txt_desenhar_alpha(t, pill.x + (pill.w - t.w) * 0.5f, pill.y + (pill.h - t.h) * 0.5f, a); }
      }
#ifdef NV_TOUCH_UI
      if (telefoneui_ativo()) {
        int oculto = baseOculta(addons_base(ai));
        GfxRect local = {x + 24, yi + 80, w - 48, 56};
        gfx_cor(local, .5f, .14f, .15f, .17f, a);
        gfx_icone((GfxRect){local.x + 12, local.y + 18, 20, 20}, oculto ? "oculto" : "check", .82f, .84f, .88f, a);
        TxtLinha t = txt_linha_corta(TXT_CAPTION2, i18n(oculto ? "Oculto no guia" : "No guia"), 218, 222, 228, 255, local.w - 56);
        txt_desenhar_alpha(t, local.x + 44, local.y + (local.h - t.h) * .5f, a);
        if (a > .99f) ponteiro_alvo_faixa(local.x, local.y, local.w, local.h, y0 - 8, NV_TELA_H - 80,
                                         NULL, ponteiroAddonGuia, ai, i);
      }
#endif
    } else {
      const GRec *rc = &rec[i - n];
      int inst = recInstalado(rc);
      GfxRect pill = { x + w - 24.0f - 136.0f, yi + (row.h - 40.0f) * 0.5f, 136.0f, 40.0f };
      // The text column ends BEFORE the pill, with room: pill.x - 24.
      float txtW = pill.x - 24.0f - (x + 24.0f);
      // THE FIRST OF THE LIST IS THE HIGHLIGHT: the order of the file is the curation, and the owner asked for Fenix TV at the top
      // (it was the fastest to answer and the only one that already comes classified, measured on 18/09).
      //
      // The badge goes ON THE NAME LINE, right after it, like a label, and not against the pill, where it sat on top of the description
      // (the owner's photo of 19/09: "Spotlight" running through "channels,…").
      int destaque = (i - n == 0);
      TxtLinha selo = txt_linha(TXT_CAPTION2, i18n("Destaque"), 20, 21, 25, 255);
      float seloW = destaque ? selo.w + 20.0f : 0.0f;
      { float nomeW = txtW - (destaque ? seloW + 12.0f : 0.0f);
        TxtLinha t = f ? txt_linha_corta(TXT_BODY, rc->nome, tf, tf, tf, 255, nomeW)
                       : txt_linha_corta(TXT_BODY, rc->nome, 240, 241, 245, 255, nomeW);
        txt_desenhar_alpha(t, x + 24.0f, yi + 12.0f, a);
        if (destaque) {
          GfxRect d = { x + 24.0f + t.w + 12.0f, yi + 12.0f + (t.h - 26.0f) * 0.5f, seloW, 26.0f };
          if (f) gfx_cor(d, 0.5f, 0.11f, 0.115f, 0.13f, a);
          else   gfx_cor(d, 0.5f, ar, ag, ab, a);
          { TxtLinha t2 = f ? txt_linha(TXT_CAPTION2, i18n("Destaque"), 240, 241, 245, 255) : selo;
            txt_desenhar_alpha(t2, d.x + 10.0f, d.y + (d.h - t2.h) * 0.5f, a); }
        } }
      if (paErro == i) {
        const char *m = paErroCheio ? i18n("Não coube: a conta já tem o máximo de addons")
                                    : i18n("Não foi possível instalar");
        TxtLinha t = txt_linha_corta(TXT_CAPTION, m, 237, 77, 77, 255, txtW);
        txt_desenhar_alpha(t, x + 24.0f, yi + 48.0f, a);
      } else if (rc->desc[0]) {
        // In English it uses the fourth column if it exists; otherwise the Portuguese one, which is better than an empty line.
        const char *desc = (ajustes_idioma() != IDIOMA_PT && ajustes_idioma() != IDIOMA_PTPT && rc->descEn[0]) ? rc->descEn : rc->desc;
        if (f) txt_bloco(TXT_CAPTION, desc, 190, 192, 200,     x + 24.0f, yi + 46.0f, txtW, 27.0f, a, 2);
        else   txt_bloco(TXT_CAPTION, desc, 150, 153, 162,  x + 24.0f, yi + 46.0f, txtW, 27.0f, a, 2);
      }
      if (inst) {
        TxtLinha t = f ? txt_linha(TXT_CAPTION, i18n("Instalado"), 190, 192, 200, 255)
                       : txt_linha(TXT_CAPTION, i18n("Instalado"), 150, 153, 162, 255);
        txt_desenhar_alpha(t, pill.x + pill.w - t.w, pill.y + (pill.h - t.h) * 0.5f, a);
      } else {
        float c = f ? tf / 255.0f : 0.72f;
        gfx_rect(pill, 0, GFX_ANEL, 0, 0.05f, 0, 0.5f, c, c, c + 0.02f, 0.9f * a);
        { TxtLinha t = f ? txt_linha(TXT_CAPTION, i18n("Instalar"), tf, tf, tf, 255)
                         : txt_linha(TXT_CAPTION, i18n("Instalar"), 240, 241, 245, 255);
          txt_desenhar_alpha(t, pill.x + (pill.w - t.w) * 0.5f, pill.y + (pill.h - t.h) * 0.5f, a); }
      }
    }
  }
  if (nRec > 0) {
    float yr = y0 + 36.0f + (float)n * G_PA_ROW + 28.0f - paRol;
    TxtLinha t = txt_linha(TXT_CAPTION, i18n("SUGESTÕES DE QUEM PUBLICA O APP"), 148, 200, 255, 255);
    txt_desenhar_alpha(t, x, yr, a);
    // The premise, on the screen and not only in the comment: whoever reads "suggestions" has the right to know there is no ranking behind it.
    txt_bloco(TXT_CAPTION,
              i18n("Lista mantida à mão. Não é ranking: não existe medição pública de popularidade de addons Stremio."),
              150, 153, 162, x, yr + 30.0f, w, 28.0f, a, 2);
  }
  gfx_sem_recorte();

  { TxtLinha t = txt_linha_corta(TXT_CAPTION,
        i18n("OK liga ou desliga no app todo  ·  ← → mostra ou esconde só no guia  ·  Voltar volta ao guia"),
        140, 142, 150, 255, w);
    txt_desenhar_alpha(t, x, NV_TELA_H - 54.0f, a); }
}

// --- Live TV filters panel ---------------------------------------------------------
// Same sheet as the addons panel (veil, material, cut-out, focused row). Level 0: three quality rows and one row per category;
// level 1: the channels of one category.
static void ponteiroFiltroCanais(int i, int b) {
  (void)b;
  if (!painel || paModo != 1 || fNivel || i < 3 || i >= painelN()) return;
  paFoco = i;
  filtrosEvento(SDLK_RIGHT, SDL_GetTicks());
}
static void desenharPainelFiltros(float a) {
  float x = G_PA_X + G_PA_MARG, w = G_PA_W - 2.0f * G_PA_MARG;
  float y0 = G_PA_LISTA_Y;
  int n = painelN(), i, vidro = ajustes_vidro();
  const char *qNome[3] = { i18n("Todas as versões"), i18n("Só 4K"), i18n("Preferir 4K") };
  const char *qSub[3] = { NULL, NULL,
                          i18n("Um por canal: o 4K, ou a maior resolução disponível") };
  ponteiro_camada();
#ifdef NV_TOUCH_UI
  if (painel) {
    float area = NV_TELA_H - 80.0f - y0;
    toquerol_vincular(&toqueAddon, (GfxRect){ G_PA_X, y0, G_PA_W, area }, gfx_escala(), 0.0f, fmaxf(0.0f, paFim() - area), 1, &paRol);
    ponteiro_rolagem(toqueAddonRolar);
  }
#endif
  { GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, 0, 0, 0, (vidro ? 0.30f : 0.42f) * a); }
  { GfxRect p = { G_PA_X, 24.0f, G_PA_W, NV_TELA_H - 48.0f };
    materialPainelGuia(p, 28.0f, a); }
  { TxtLinha t = txt_linha(TXT_HEADLINE, i18n("Filtros da Live TV"), 240, 242, 248, 255);
    txt_desenhar_alpha(t, x, 64.0f, a); }
  txt_bloco(TXT_CAPTION, i18n("As mudanças valem ao fechar este painel."), 150, 153, 162, x, 118.0f, w, 28.0f, a, 2);

  gfx_recorte(G_PA_X, y0 - 8.0f, G_PA_W, NV_TELA_H - 80.0f - y0 + 8.0f);
  if (fNivel) {
    TxtLinha t = txt_linha_corta(TXT_CAPTION, fCatNome, 148, 200, 255, 255, w);
    txt_desenhar_alpha(t, x, y0 - paRol, a);
    if (!fN) {
      TxtLinha vazio = txt_linha(TXT_CAPTION, i18n("Nenhum canal disponível"), 150, 153, 162, 255);
      txt_desenhar_alpha(vazio, x, y0 + 36.0f, a);
    }
  } else {
    TxtLinha t = txt_linha(TXT_CAPTION, i18n("Qualidade"), 148, 200, 255, 255);
    TxtLinha t2 = txt_linha(TXT_CAPTION, i18n("Categorias"), 148, 200, 255, 255);
    txt_desenhar_alpha(t, x, y0 - paRol, a);
    txt_desenhar_alpha(t2, x, y0 + 36.0f + 3.0f * G_PF_ROW + 28.0f - paRol, a);
    if (fN == 0) {
      TxtLinha t3 = txt_linha(TXT_CAPTION, i18n("Nenhum canal disponível"), 150, 153, 162, 255);
      txt_desenhar_alpha(t3, x, y0 + 36.0f + 3.0f * G_PF_ROW + 28.0f + 36.0f - paRol, a);
    }
  }
  for (i = 0; i < n; i++) {
    float yi = y0 + paItemY(i) - paRol;
    GfxRect row = { x, yi, w, G_PF_ROW - 8.0f };
    GfxRect pill = { x + w - 24.0f - 136.0f, yi + (row.h - 40.0f) * 0.5f, 136.0f, 40.0f };
    float txtW = pill.x - 24.0f - (x + 24.0f);
    int f = i == paFoco, q = !fNivel && i < 3, ligado;
    const char *nome, *sub = NULL, *pillTxt;
    char cnt[48];
    if (yi + row.h < y0 - 8.0f || yi > NV_TELA_H - 80.0f) continue;
    if (a > 0.99f) ponteiro_alvo_faixa(row.x, row.y, row.w, row.h, y0 - 8.0f, NV_TELA_H - 80.0f, ponteiroAddon, NULL, i, 0);
    if (f) plrui_linha_foco(row, 20.0f, a);
    if (!q && !fNivel && a > 0.99f) {
      GfxRect abrir = { pill.x - 68.0f, row.y, 64.0f, row.h };
      ponteiro_alvo_faixa(abrir.x, abrir.y, abrir.w, abrir.h, y0 - 8.0f, NV_TELA_H - 80.0f,
                          NULL, ponteiroFiltroCanais, i, 0);
      TxtLinha t = txt_linha(TXT_BODY, ">", 190, 192, 200, 255);
      txt_desenhar_alpha(t, abrir.x + 20.0f, row.y + 22.0f, a);
      txtW -= 68.0f;
    }
    if (q) {
      nome = qNome[i]; sub = qSub[i]; ligado = fltLive.modo == i;
      pillTxt = ligado ? i18n("Ligado") : "";
    } else {
      const GFItem *it = &fIt[fNivel ? i : i - 3];
      nome = it->nome; ligado = !it->oculto;
      if (!fNivel && it->n > 0) { snprintf(cnt, sizeof cnt, i18n("Canais · %d"), it->n); sub = cnt; }
      pillTxt = ligado ? i18n("Ligado") : i18n("Desligado");
    }
    { TxtLinha t = f ? txt_linha_corta(TXT_BODY, nome, 243, 243, 243, 255, txtW)
                     : txt_linha_corta(TXT_BODY, nome, 240, 241, 245, 255, txtW);
      txt_desenhar_alpha(t, x + 24.0f, sub ? yi + 12.0f : yi + (row.h - t.h) * 0.5f, a); }
    if (sub) txt_bloco(TXT_CAPTION, sub, f ? 190 : 150, f ? 192 : 153, f ? 200 : 162,
                        x + 24.0f, yi + 40.0f, txtW, 24.0f, a, 2);
    // As in the addons panel: filled = "this one", ring = "could be".
    if (ligado) {
      if (f) gfx_cor(pill, 0.5f, 0.11f, 0.115f, 0.13f, a);
      else   gfx_cor(pill, 0.5f, 0.86f, 0.865f, 0.88f, a);
      if (pillTxt[0]) { TxtLinha t = f ? txt_linha(TXT_CAPTION, pillTxt, 240, 241, 245, 255)
                                       : txt_linha(TXT_CAPTION, pillTxt, 20, 21, 25, 255);
        txt_desenhar_alpha(t, pill.x + (pill.w - t.w) * 0.5f, pill.y + (pill.h - t.h) * 0.5f, a); }
    } else {
      float c = 0.72f;
      gfx_rect(pill, 0, GFX_ANEL, 0, 0.05f, 0, 0.5f, c, c, c + 0.02f, 0.9f * a);
      if (pillTxt[0]) { TxtLinha t = txt_linha(TXT_CAPTION, pillTxt, 190, 192, 200, 255);
        txt_desenhar_alpha(t, pill.x + (pill.w - t.w) * 0.5f, pill.y + (pill.h - t.h) * 0.5f, a); }
    }
  }
  gfx_sem_recorte();
  txt_bloco(TXT_CAPTION,
      fNivel ? i18n("OK mostra ou esconde o canal  ·  ← ou Voltar volta às categorias")
             : i18n("OK escolhe ou esconde  ·  → abre os canais da categoria  ·  Voltar volta ao guia"),
      140, 142, 150, x, NV_TELA_H - 78.0f, w, 24.0f, a, 2);
}

// The ring that slides. `alvo` in CONTENT coordinates (y + scroll): the spring chases the target with the dt of the draw's clock,
// and the scroll is subtracted only at paint time: scrolling the grid does not make the ring "chase" the cell.
__attribute__((unused)) static void desenharAnelFoco(float a, Uint32 agora, float rol) {
  float dt, ar, ag, ab;
  GfxRect r;
  if (!focoAnelTem) { focoAnelOk = 0; return; }
  dt = focoAnelTick ? (float)(agora - focoAnelTick) / 1000.0f : 0.0f;
  if (dt < 0.0f) dt = 0.0f;
  if (dt > 0.05f) dt = 0.05f;
  focoAnelTick = agora;
  if (!focoAnelOk || fabsf(focoAnelAlvo.y - focoAnel.y) > 3.0f * G_L_ROW) {
    focoAnel = focoAnelAlvo; focoAnelOk = 1;
  } else {
    // 20/s: ~150 ms to 95%, a little slower than the poster ring, which JUMPS; here the slide is what says which cell the focus came from.
    focoAnel.x = anim_mola(focoAnel.x, focoAnelAlvo.x, dt, 20.0f);
    focoAnel.y = anim_mola(focoAnel.y, focoAnelAlvo.y, dt, 20.0f);
    focoAnel.w = anim_mola(focoAnel.w, focoAnelAlvo.w, dt, 20.0f);
    focoAnel.h = anim_mola(focoAnel.h, focoAnelAlvo.h, dt, 20.0f);
  }
  ajustes_acento(&ar, &ag, &ab);
  // Ring OUTSIDE the cell, touching it: 3 px stroke (3/4 of NV_ANEL_FOCO), concentric with the 10 px corner of the cell (raioB).
  r = (GfxRect){ focoAnel.x, focoAnel.y - rol, focoAnel.w, focoAnel.h };
  if (r.h > 0.0f)
    gfx_anel_fora(r, 10.0f / r.h, 0.0f, NV_ANEL_FOCO * 0.75f, ar, ag, ab, a);
}

// --- a faixa do mini guia ------------------------------------------------------
#define G_B_LINHAS   5
#define G_B_ROW     66.0f
#define G_B_CEL     58.0f

// The neighbor of (l, c) in list order, crossing the categories. 0 when there is none.
static int vizinhoLista(int *l, int *c, int dir) {
  if (dir > 0) {
    if (*c + 1 < linhaN(*l)) { (*c)++; return 1; }
    { int k = *l + 1;
      while (k < nLinhas() && linhaN(k) < 1) k++;
      if (k >= nLinhas()) return 0;
      *l = k; *c = 0; return 1; }
  }
  if (*c > 0) { (*c)--; return 1; }
  { int k = *l - 1;
    while (k >= 0 && linhaN(k) < 1) k--;
    if (k < 0) return 0;
    *l = k; *c = linhaN(k) - 1; return 1; }
}

// THE STRIP: the bottom of the screen (~41% of the height) over the video, which stays in full screen and untouched (no video_janela here).
// Dark gradient from bottom to top, the half-hour ruler and five channels: the focused one in the middle whenever possible, two on each side.
// The channel on air has the bar in the highlight color.
static void desenharBanda(float a, Uint32 agora) {
  time_t agoraT = time(NULL);
  time_t ini = janelaIni(agoraT);
  time_t tFoco = tempoDesloc() != 0 ? ini + 10 * 60 : agoraT;   // Casa (2026-12-11): past too
  float topo = NV_TELA_H - 36.0f - (float)G_B_LINHAS * G_B_ROW - 42.0f - 44.0f;
  float yR = topo + 44.0f, y0 = yR + 42.0f, fimY = y0 + (float)G_B_LINHAS * G_B_ROW - 8.0f;
  int ll[G_B_LINHAS], cc[G_B_LINHAS], n = 0, k, passo, subiu = 0;
  int agoraVis = agoraT >= ini && agoraT < ini + (time_t)G_L_JANELA_MIN * 60;
  float agoraX = agoraVis ? G_L_FAIXA_X + (float)(agoraT - ini) / 60.0f
                            * (G_L_FAIXA_W / (float)G_L_JANELA_MIN) : 0.0f;
  float ar, ag, ab;
  if (nLinhas() < 1 || !linhaItem(focoLin, focoCol)) return;
#ifdef NV_TOUCH_UI
  if (!toquerol_livre(&toqueTempo)) toqueTempoMin = (float)janelaDesl;
  toquePpm = G_L_FAIXA_W / G_L_JANELA_MIN;
  toquerol_vincular(&toqueTempo, (GfxRect){ G_L_FAIXA_X, yR, G_L_FAIXA_W, fimY - yR }, gfx_escala(), 0.0f, G_L_DESL_MAX, 0, &toqueTempoMin);
  ponteiro_rolagem(toqueGuiaRolar);
#endif
  ajustes_acento(&ar, &ag, &ab);

  // A continuous ramp instead of eight bands of constant alpha: those created horizontal seams by definition. GFX_VEU_BAIXO applies
  // nv_dither per fragment; keeping the same color is the alpha ceiling (0.94). The video plane stays visible at the top, and the base
  // holds up the text of the grid.
  // GLASS UI (mockup of the player of 03/10, "aovivo-guia"): the band becomes a low ISLAND 40 px from the edges over the light veil
  // (it was a veil at 94% of half the screen), with the title, the key hints and the focused row on a surface: the accent ring around
  // the cell goes away.
  gfx_veu_css((GfxRect){ 0, NV_TELA_H - 300.0f, NV_TELA_W, 300.0f }, 0, 1.0f, 1.0f, 0.60f * a);
  // Casa (2026-12-12): a dark base under the glass: the channel's own captions read through the grid.
  { GfxRect ilhaR = { 40.0f, topo - 26.0f, NV_TELA_W - 80.0f, NV_TELA_H - 40.0f - (topo - 26.0f) };
    gfx_cor(ilhaR, 36.0f / ilhaR.h, 0.04f, 0.04f, 0.05f, 0.62f * a);
    plrui_material(ilhaR, 36.0f, 0, a); }

  // Who enters: goes up to two from the focus and completes going down.
  { int l = focoLin, c = focoCol;
    while (subiu < 2 && vizinhoLista(&l, &c, -1)) subiu++;
    ll[0] = l; cc[0] = c; n = 1;
    while (n < G_B_LINHAS && vizinhoLista(&l, &c, 1)) { ll[n] = l; cc[n] = c; n++; }
    // At the end of the list there are missing rows below: it goes up more so the strip fills.
    while (n < G_B_LINHAS) {
      int l2 = ll[0], c2 = cc[0];
      if (!vizinhoLista(&l2, &c2, -1)) break;
      memmove(ll + 1, ll, sizeof(int) * (size_t)n); memmove(cc + 1, cc, sizeof(int) * (size_t)n);
      ll[0] = l2; cc[0] = c2; n++;
    } }

  { TxtLinha t = txt_linha(TXT_G30B, "Guia de canais", 243, 242, 239, 255);
    const char *k[3] = { "OK", i18n("Segure OK"), i18n("Voltar") },
      *r[3] = { i18n("Troca de canal"), i18n("Favorito"), i18n("Fechar") };
    // Casa (2026-12-12): one hint for OK, and the true one: on the channel already playing it opens
    // the full guide, on any other it changes channel. Held, it marks the favourite.
    { GCanal *fc = linhaItem(focoLin, focoCol);
      if (fc && !strcmp(fc->id, player_id_canal())) r[0] = i18n("Guia completo"); }
    txt_desenhar_alpha(t, G_AREA_X, topo - 2.0f, a);
    plrui_dicas(k, r, 3, G_AREA_DIR, topo - 2.0f + (float)t.h * 0.5f, 1, a); }
  desenharReguaEm(a, ini, yR, agoraVis ? agoraX : -1.0f);

  gCel = G_B_CEL;
  gIdNoAr = player_id_canal();
  focoAnelTem = 0;
  for (k = 0; k < n; k++)
    if (ll[k] == focoLin && cc[k] == focoCol)
      plrui_linha_foco((GfxRect){ G_AREA_X - 14.0f, y0 + (float)k * G_B_ROW - 5.0f,
                                  G_AREA_W + 28.0f, G_B_ROW - 2.0f }, 22.0f, a);
  for (passo = 0; passo < 2; passo++) {
    for (k = 0; k < n; k++) {
      int foc = ll[k] == focoLin && cc[k] == focoCol;
      GfxRect alvo;
      float y = y0 + (float)k * G_B_ROW;
#ifdef NV_TOUCH_UI
      if (passo == 0 && a > 0.99f) ponteiro_alvo(G_AREA_X, y, G_AREA_W, G_B_ROW, ponteiroCanal, NULL, ll[k], cc[k]);
#endif
      desenharLinhaLista(linhaItem(ll[k], cc[k]), y, foc, a, agoraT, ini, tFoco,
                         passo, agoraX, foc ? &alvo : NULL);
      if (foc && passo == 0) { focoAnelAlvo = alvo; focoAnelTem = 1; }
    }
    if (passo == 0 && agoraVis) {
      if (agoraX > G_L_FAIXA_X)
        gfx_cor((GfxRect){ G_L_FAIXA_X, y0 - 4.0f, agoraX - G_L_FAIXA_X, fimY - y0 + 8.0f },
                0.0f, 0.02f, 0.02f, 0.025f, 0.45f * a);
      gfx_cor((GfxRect){ agoraX - 1.0f, yR + 30.0f, 2.0f, fimY - yR - 26.0f }, 0.0f,
              ar, ag, ab, 0.85f * a);
    }
  }
  gCel = G_L_CEL;
  gIdNoAr = "";
  (void)agora;
  focoAnelOk = 0;   // on the strip the focus is the row's surface, no ring
  if (agoraVis) {
    char hora[12];
    int tf = ajustes_tinta_foco();
    TxtLinha t;
    GfxRect pl;
    fmtHora(agoraT, hora, sizeof hora);
    t = txt_linha(TXT_PG_ROTULO, hora, tf, tf, tf, 255);
    // Casa (2026-12-14): the pill as wide as the widest hour, so it keeps its size.
    { float lw = txt_largura_fixa(TXT_PG_ROTULO, hora) + 20.0f;
      pl = (GfxRect){ agoraX - lw * 0.5f, yR + 1.0f, lw, 30.0f }; }
    gfx_cor(pl, 0.5f, ar, ag, ab, a);
    txt_desenhar_alpha(t, pl.x + (pl.w - (float)t.w) * 0.5f, pl.y + (pl.h - (float)t.h) * 0.5f, a);
  }
}

// --- GUIDE SEARCH ------------------------------------------------------------------
// Owner's request (01/10/2026): "Buscar" in the top bar. The app keyboard (teclado.h, with space) collects the text; the search looks for a
// CHANNEL by name (without accents or case, livetv_regras.h) or by number, and a PROGRAM in the now-grid up to G_BUSCA_HORAS ahead. The
// result is a list with two sections:
//   Canais    - OK opens the channel;
//   Programas - OK on what is on air opens the channel; in the future, it takes the guide to the channel with the grid at that time
//               (list mode), where OK sets the reminder as in any future cell.
#define G_BUSCA_CANAIS   24
#define G_BUSCA_PROGS    40
#define G_BUSCA_HORAS     6
#define G_BUSCA_RODADAS  16     // lotes de 24 por canal (#344)
#define G_BUSCA_ROW      (gRetrato() ? 120.0f : 76.0f)
#define G_BUSCA_W       (gRetrato() ? fminf(1180.0f, G_AREA_W) : 1180.0f)
static int buscaEstado;        // 0 fechada, 1 teclado, 2 resultado
static char buscaTexto[TECLADO_MAX + 1];
static int buscaNC, buscaNP, buscaFoco;
static int buscaCanal[G_BUSCA_CANAIS];
typedef struct { int canal; time_t ini, fim; char titulo[112]; } GBuscaProg;
static GBuscaProg buscaProg[G_BUSCA_PROGS];
// The scan keeps running on the guide thread: the EPG titles are borrowed until epg_passo. Small batches let the keyboard close and the
// panel appear without blocking input for seconds on large lists. It publishes the programs together, already sorted, so the line under
// the finger or the focus does not change.
static struct {
  int ativa, canal, vistos, rodada, n, teto;
  unsigned canaisRev, epgRev;
  Uint32 inicio;
  time_t de, ate;
  char agulha[TECLADO_MAX + 1];
  GBuscaProg progs[G_BUSCA_PROGS];
} buscaPendente;
static float buscaRol, buscaAnim;

static void buscaAbrir(void) {
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueBusca);
#endif
  buscaEstado = 1;
  teclado_abrir_com("Buscar no guia", "Nome ou número do canal, ou o nome de um programa",
                    TECLADO_MAX, "abcdefghijklmnopqrstuvwxyz0123456789 ", buscaTexto);
}
static int buscaN(void) { return buscaNC + buscaNP; }
static void ponteiroBuscaItem(int i, int b) {
  (void)b;
  if (buscaEstado != 2 || i < -1 || i >= buscaN()) return;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueBusca);
#endif
  buscaFoco = i;
}

static void buscaConcluir(void) {
  time_t agoraT = buscaPendente.de;
  buscaNP = buscaPendente.n;
  memcpy(buscaProg, buscaPendente.progs, (size_t)buscaNP * sizeof *buscaProg);
  { int a, b;   // order: on air first, then the ones that start first
    for (a = 1; a < buscaNP; a++)
      for (b = a; b > 0; b--) {
        int vivoA = buscaProg[b - 1].ini <= agoraT, vivoB = buscaProg[b].ini <= agoraT;
        if (vivoA > vivoB || (vivoA == vivoB && buscaProg[b - 1].ini <= buscaProg[b].ini)) break;
        { GBuscaProg t = buscaProg[b]; buscaProg[b] = buscaProg[b - 1]; buscaProg[b - 1] = t; }
      } }
  buscaPendente.ativa = 0;
  printf("[guia] busca: %d canal(is), %d programa(s), %u ms\n",
         buscaNC, buscaNP, (unsigned)(SDL_GetTicks() - buscaPendente.inicio));
  fflush(stdout);
}

static void buscaFazer(const char *q) {
  char agulha[TECLADO_MAX + 1];
  int i, numero = 0, soDigito = 1;
  const char *p;
  if (q != buscaTexto) snprintf(buscaTexto, sizeof buscaTexto, "%s", q ? q : "");
  nv_dobrar(buscaTexto, agulha, sizeof agulha);
  { size_t n = strlen(agulha), k = 0;
    while (n && agulha[n - 1] == ' ') agulha[--n] = 0;
    while (agulha[k] == ' ') k++;
    if (k) memmove(agulha, agulha + k, strlen(agulha + k) + 1); }
  buscaNC = buscaNP = 0; buscaFoco = 0; buscaRol = 0.0f;
  memset(&buscaPendente, 0, sizeof buscaPendente);
  buscaPendente.canaisRev = canaisRevisao;
  buscaPendente.epgRev = epg_revisao();
  buscaPendente.inicio = SDL_GetTicks();
  buscaPendente.de = time(NULL);
  buscaPendente.ate = buscaPendente.de + G_BUSCA_HORAS * 3600;
  snprintf(buscaPendente.agulha, sizeof buscaPendente.agulha, "%s", agulha);
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueBusca);
#endif
  if (!agulha[0]) return;
  for (p = agulha; *p; p++) if (*p < '0' || *p > '9') soDigito = 0;
  if (soDigito) numero = atoi(agulha);
  for (i = 0; i < nCanais && buscaNC < G_BUSCA_CANAIS; i++)
    if (fonteVisivel(canais[i].fonte) && !categoriaOculta(canais[i].cat) &&
        ((numero && canais[i].numero == numero) || nv_contem_dobrado(canais[i].nome, agulha)))
      buscaCanal[buscaNC++] = i;
  buscaPendente.ativa = nCanais > 0 && (!soDigito || strlen(agulha) > 3);
  if (!buscaPendente.ativa) buscaConcluir();
}

static void buscaPasso(void) {
  Uint32 inicio = SDL_GetTicks();
  // Limite de tempo E de paginas: relogios de baixa resolucao tambem cedem.
  for (int paginas = 0; buscaPendente.ativa && paginas < 256; paginas++) {
    EpgProg ps[24];
    int i = buscaPendente.canal;
    if (i >= nCanais || buscaPendente.n >= G_BUSCA_PROGS) { buscaConcluir(); break; }
    if(!fonteVisivel(canais[i].fonte) || categoriaOculta(canais[i].cat)) {
      buscaPendente.canal++;buscaPendente.vistos=buscaPendente.rodada=0;continue;
    }
    int n = gFaixaDesde(&canais[i], buscaPendente.de, buscaPendente.ate,
                        buscaPendente.vistos, ps, (int)(sizeof ps / sizeof ps[0]));
    if (n > (int)(sizeof ps / sizeof ps[0])) n = (int)(sizeof ps / sizeof ps[0]);
    for (int k = 0; k < n && buscaPendente.n < G_BUSCA_PROGS; k++) {
      if (!ps[k].titulo || !nv_contem_dobrado(ps[k].titulo, buscaPendente.agulha)) continue;
      GBuscaProg *p = &buscaPendente.progs[buscaPendente.n++];
      p->canal = i; p->ini = ps[k].ini; p->fim = ps[k].fim;
      snprintf(p->titulo, sizeof p->titulo, "%s", ps[k].titulo);
    }
    buscaPendente.rodada++;
    if (n < (int)(sizeof ps / sizeof ps[0]) || buscaPendente.rodada >= G_BUSCA_RODADAS) {
      if (buscaPendente.rodada == G_BUSCA_RODADAS && !buscaPendente.teto) {
        buscaPendente.teto = 1;
        printf("[guia] busca: canal com %d programas ou mais na janela; o resto fica de fora\n",
               G_BUSCA_RODADAS * (int)(sizeof ps / sizeof ps[0]));
      }
      buscaPendente.canal++; buscaPendente.vistos = buscaPendente.rodada = 0;
    } else buscaPendente.vistos += n;
    if (buscaPendente.canal >= nCanais || buscaPendente.n >= G_BUSCA_PROGS) buscaConcluir();
    if (SDL_GetTicks() - inicio >= 4) break;
  }
}

static void buscaFechar(void) { buscaEstado = 0; buscaPendente.ativa = 0; }

// OK num resultado.
static void buscaAgir(void) {
  if (buscaFoco < buscaNC) {
    GCanal *c = &canais[buscaCanal[buscaFoco]];
    buscaFechar();
    guia_focar_id(c->id);
    pedirCanal(c);
    return;
  }
  if (buscaFoco - buscaNC < buscaNP) {
    int k = buscaFoco - buscaNC;
    GCanal *c = &canais[buscaProg[k].canal];
    time_t agoraT = time(NULL);
    buscaFechar();
    guia_focar_id(c->id);
    if (buscaProg[k].ini <= agoraT) { pedirCanal(c); return; }
    // FUTURO: a grade em lista, adiantada ate a meia hora do programa.
    { long min = (long)(buscaProg[k].ini - (agoraT / 1800) * 1800) / 60;
      int passo = (int)(min / G_L_PASSO_MIN) * G_L_PASSO_MIN;
      if (!modoLista) alternarModo();
      janelaDesl = passo < 0 ? 0 : passo > G_L_DESL_MAX ? G_L_DESL_MAX : passo; }
  }
}

// 1 = a tecla era da busca.
static int buscaEvento(const SDL_Event *e) {
  SDL_Keycode k;
  if (buscaEstado == 1) { teclado_evento(e); return 1; }
  if (buscaEstado != 2) return 0;
  if (e->type != SDL_KEYDOWN) return 1;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) { buscaFechar(); return 1; }
  if (k == SDLK_UP) { if (buscaFoco > -1) buscaFoco--; return 1; }
  if (k == SDLK_DOWN) { if (buscaFoco + 1 < buscaN()) buscaFoco++; return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (buscaFoco < 0) buscaAbrir();      // a linha "Nova busca"
    else buscaAgir();
    return 1;
  }
  return 1;
}

static void buscaAtualizar(float dt, Uint32 agora) {
  buscaAnim = anim_mola(buscaAnim, buscaEstado == 2 ? 1.0f : 0.0f, dt, 12.0f);
  if (buscaEstado == 1) {
    int r;
    teclado_atualizar(dt, agora);
    r = teclado_resultado();
    if (r == TECLADO_PRONTO) { buscaFazer(teclado_texto()); buscaEstado = 2; }
    else if (r == TECLADO_CANCELOU) buscaEstado = (buscaN() || buscaPendente.ativa) ? 2 : 0;
  }
  if (buscaEstado == 2) {
    // A publication can reorder the channels without changing how many there are.
    if (buscaPendente.canaisRev != canaisRevisao || buscaPendente.epgRev != epg_revisao())
      buscaFazer(buscaTexto);
    buscaPasso();
    // A linha em foco fica a vista: a lista rola por ela.
    float y = (float)(buscaFoco + 1) * G_BUSCA_ROW + (buscaFoco >= buscaNC ? 56.0f : 0.0f);
    float area = NV_TELA_H - 300.0f;
    float alvo = y - area * 0.5f;
    if (alvo < 0.0f) alvo = 0.0f;
#ifdef NV_TOUCH_UI
    if (!toquerol_livre(&toqueBusca))
#endif
      buscaRol += (alvo - buscaRol) * (dt * 12.0f > 1.0f ? 1.0f : dt * 12.0f);
  }
}

static void buscaDesenhar(Uint32 agora) {
  float ea = buscaAnim, ar, ag, ab, x0 = (NV_TELA_W - G_BUSCA_W) * 0.5f, y;
  int i, tf = ajustes_tinta_foco();
  time_t agoraT = time(NULL);
  char b[200];
  (void)tf;
  if (buscaEstado == 1) { teclado_desenhar(agora); return; }
  if (buscaEstado == 2) {
    // Even on the first frame (alpha zero), do not let a touch reach the guide or turn into OK on the empty list while the targets are still visible.
    ponteiro_camada();
    ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, NULL, 0, 0);
  }
  if (ea < 0.01f) return;
#ifdef NV_TOUCH_UI
  if (buscaEstado == 2) {
    float area = NV_TELA_H - 230.0f;
    float fim = (buscaN() + 1) * G_BUSCA_ROW + (buscaNC > 0 ? 56.0f : 0.0f) + (buscaNP > 0 ? 56.0f : 0.0f);
    toquerol_vincular(&toqueBusca, (GfxRect){ x0, 130.0f, G_BUSCA_W, area }, gfx_escala(), 0.0f, fmaxf(0.0f, fim + 10.0f - area), 1, &buscaRol);
    ponteiro_rolagem(toqueBuscaRolar);
  }
#endif
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.80f * ea);
  { GfxRect p = { x0 - 40.0f, 40.0f, G_BUSCA_W + 80.0f, NV_TELA_H - 80.0f };
    gfx_vidro_ou_solido(p, 28.0f / p.h, GFX_VIDRO_DENS_MODAL, ea, 0.070f, 0.072f, 0.080f, 1.0f);
    if (!ajustes_vidro()) gfx_luz_canto(p, 28.0f / p.h, p.w * 0.30f, -p.w * 0.25f, p.w * 1.45f, ar, ag, ab, 0.06f * ea); }
  snprintf(b, sizeof b, i18n("Busca: “%s”"), buscaTexto);
  txt_desenhar_alpha(txt_linha_corta(TXT_HEADLINE, b, 242, 243, 247, 255, G_BUSCA_W), x0, 72.0f, ea);
  gfx_recorte(x0 - 20.0f, 130.0f, G_BUSCA_W + 40.0f, NV_TELA_H - 230.0f);
  y = 140.0f - buscaRol;
  // "Nova busca": foco -1.
  { GfxRect r = { x0, y, G_BUSCA_W, G_BUSCA_ROW - 10.0f };
    int foc = buscaFoco == -1;
    if (buscaEstado == 2 && ea > 0.99f)
      ponteiro_alvo_faixa(r.x, r.y, r.w, r.h, 130.0f, NV_TELA_H - 100.0f, ponteiroBuscaItem, NULL, -1, 0);
    if (foc) gfx_cor(r, 14.0f / r.h, ar, ag, ab, ea);
    gfx_icone((GfxRect){ r.x + 20.0f, r.y + (r.h - 26.0f) * 0.5f, 26.0f, 26.0f }, "menu_search",
              foc ? 0.06f : 0.9f, foc ? 0.07f : 0.9f, foc ? 0.08f : 0.92f, ea);
    txt_desenhar_alpha(txt_linha(TXT_BODY, i18n("Nova busca"), foc ? 16 : 232, foc ? 18 : 236, foc ? 22 : 244, 255),
                       r.x + 62.0f, r.y + 18.0f, ea);
    y += G_BUSCA_ROW; }
  for (i = 0; i < buscaN(); i++) {
    int foc = buscaFoco == i;
    GfxRect r;
    if (i == 0 && buscaNC) {
      snprintf(b, sizeof b, i18n("Canais · %d"), buscaNC);
      txt_desenhar_alpha(txt_linha(TXT_CAPTION, b, 150, 154, 164, 255), x0, y + 20.0f, ea);
      y += 56.0f;
    }
    if (i == buscaNC && buscaNP) {
      snprintf(b, sizeof b, i18n("Programas · %d"), buscaNP);
      txt_desenhar_alpha(txt_linha(TXT_CAPTION, b, 150, 154, 164, 255), x0, y + 20.0f, ea);
      y += 56.0f;
    }
    r = (GfxRect){ x0, y, G_BUSCA_W, G_BUSCA_ROW - 10.0f };
    if (r.y > NV_TELA_H || r.y + r.h < 120.0f) { y += G_BUSCA_ROW; continue; }
    if (buscaEstado == 2 && ea > 0.99f)
      ponteiro_alvo_faixa(r.x, r.y, r.w, r.h, 130.0f, NV_TELA_H - 100.0f, ponteiroBuscaItem, NULL, i, 0);
    if (foc) gfx_cor(r, 14.0f / r.h, ar, ag, ab, ea);
    else gfx_cor(r, 14.0f / r.h, 1, 1, 1, 0.04f * ea);
    if (i < buscaNC) {
      const GCanal *c = &canais[buscaCanal[i]];
      char n[16];
      guia_logo_desenhar(logoDe(c), c->nome, (GfxRect){ r.x + 14.0f, r.y + 6.0f, 92.0f, r.h - 12.0f },
                         92.0f, r.h - 16.0f, 0.965f, ea);
      snprintf(n, sizeof n, "%d", buscaCanal[i] + 1);
      txt_desenhar_alpha(txt_linha(TXT_CAPTION, n, foc ? 30 : 150, foc ? 32 : 153, foc ? 38 : 162, 255),
                         r.x + 124.0f, r.y + 22.0f, ea);
      txt_desenhar_alpha(txt_linha_corta(gRetrato() ? TXT_V2_ROT : TXT_BODY, c->nome, foc ? 16 : 236, foc ? 18 : 238, foc ? 22 : 244, 255,
                                         G_BUSCA_W - 260.0f), r.x + 190.0f, r.y + 16.0f, ea);
    } else {
      int k = i - buscaNC, vivo = buscaProg[k].ini <= agoraT;
      const GCanal *c = &canais[buscaProg[k].canal];
      char h1[12], h2[12], quando[64];
      struct tm lt;
      localtime_r(&buscaProg[k].ini, &lt); hora_tela(h1, sizeof h1, &lt);
      localtime_r(&buscaProg[k].fim, &lt); hora_tela(h2, sizeof h2, &lt);
      if (vivo) snprintf(quando, sizeof quando, "%s", i18n("Ao vivo"));
      else {
        long m = (long)(buscaProg[k].ini - agoraT) / 60;
        if (m < 60) snprintf(quando, sizeof quando, i18n("daqui a %ld min"), m);
        else snprintf(quando, sizeof quando, i18n("daqui a %ld h %02ld"), m / 60, m % 60);
      }
      txt_desenhar_alpha(txt_linha_corta(gRetrato() ? TXT_V2_ROT : TXT_BODY, buscaProg[k].titulo, foc ? 16 : 236, foc ? 18 : 238,
                                         foc ? 22 : 244, 255, G_BUSCA_W - 360.0f), r.x + 24.0f, r.y + 8.0f, ea);
      snprintf(b, sizeof b, "%s · %s–%s", c->nome, h1, h2);
      txt_desenhar_alpha(txt_linha_corta(gRetrato() ? TXT_V2_28 : TXT_CAPTION, b, foc ? 40 : 150, foc ? 42 : 154, foc ? 48 : 164, 255,
                                         G_BUSCA_W - 360.0f), r.x + 24.0f, r.y + (gRetrato() ? 58.0f : 40.0f), ea);
      { TxtLinha q = vivo ? txt_linha(TXT_CAPTION, quando, 200, 30, 40, 255)
                          : txt_linha(TXT_CAPTION, quando, foc ? 30 : 190, foc ? 32 : 196, foc ? 38 : 206, 255);
        if (vivo && !foc) guia_selo_ao_vivo(r.x + r.w - 24.0f - 120.0f, r.y + (r.h - 32.0f) * 0.5f, ea);
        else txt_desenhar_alpha(q, r.x + r.w - 24.0f - (float)q.w, r.y + (r.h - (float)q.h) * 0.5f, ea); }
    }
    y += G_BUSCA_ROW;
  }
  if (!buscaPendente.ativa && !buscaN())
    txt_desenhar_alpha(txt_linha_corta(TXT_BODY,
        i18n("Nada encontrado nos canais nem na grade das próximas horas."),
        180, 184, 194, 255, G_BUSCA_W), x0, y + 20.0f, ea);
  gfx_sem_recorte();
  txt_desenhar_alpha(txt_linha(TXT_CAPTION, buscaPendente.ativa ? i18n("Carregando programação…") : i18n("OK abre  ·  ↑↓ escolhe  ·  Voltar fecha"), 128, 130, 138, 255),
                     x0, NV_TELA_H - 84.0f, ea);
}

#ifdef NV_TOUCH_UI
static int toqueGuiaRolar(const PonteiroRolagem *e) {
  if (!telefoneui_ativo()) { toqueLimpar(); return 0; }
  PonteiroRolagem local = *e;
  if (e->fase == PONT_ROL_INICIO) {
    toqueAtual = NULL; toqueLinha = -1;
    if (modoLista || overlay) {
      if (!e->eixoY) toqueAtual = &toqueTempo;
      else if (!overlay) toqueAtual = &toqueLista;
    } else if (e->eixoY) toqueAtual = &toqueGradeY;
    else {
      for (int l = 0; l < nLinhas(); l++)
        if (toquerol_evento(toqueXde(l), e)) { toqueLinha = l; toqueAtual = toqueXde(l); break; }
      if (!toqueAtual) return 0;
    }
  }
  if (!toqueAtual) return 0;
  if (toqueAtual == &toqueTempo) {
    if (toquePpm <= 0.0f) return 0;
    local.delta /= toquePpm;
  }
  int r = toquerol_evento(toqueAtual, &local);
  if (r) {
    okDesde = 0; dirSeg = 0;
    if (e->fase == PONT_ROL_INICIO && !e->eixoY) {
      if (modoLista && !overlay) toqueLista.livre = 1;
      else if (!overlay) toqueGradeY.livre = 1;
    }
    if (e->fase == PONT_ROL_INICIO) velY = velL = 0.0f;
    if (overlay) bandaUlt = SDL_GetTicks();
  }
  return r;
}
static int toqueCategoriaRolar(const PonteiroRolagem *e) {
  int r = toquerol_evento(&toqueCat, e);
  if (r) { catUlt = SDL_GetTicks(); catVelRol = 0.0f; dirSeg = 0; }
  return r;
}
static int toqueAddonRolar(const PonteiroRolagem *e) {
  int r = toquerol_evento(&toqueAddon, e);
  if (r && e->fase == PONT_ROL_INICIO) paVelRol = 0.0f;
  return r;
}
static int toqueBuscaRolar(const PonteiroRolagem *e) { return toquerol_evento(&toqueBusca, e); }
static void toqueGuiaRetomar(void) {
  if (!telefoneui_ativo()) { toqueLimpar(); return; }
  if (buscaEstado == 2) {
    if (toquerol_livre(&toqueBusca)) {
      float ponto = buscaRol + toqueBusca.regiao.h * 0.35f, y = G_BUSCA_ROW;
      buscaFoco = -1;
      for (int i = 0; i < buscaN(); i++) {
        if (i == 0 && buscaNC) y += 56.0f;
        if (i == buscaNC && buscaNP) y += 56.0f;
        buscaFoco = i;
        if (y + G_BUSCA_ROW >= ponto) break;
        y += G_BUSCA_ROW;
      }
    }
    toquerol_limpar(&toqueBusca); return;
  }
  if (catAberto) {
    if (toquerol_livre(&toqueCat)) catFoco = (int)((catRol + toqueCat.regiao.h * 0.35f) / G_CAT_ROW);
    if (catFoco >= nLinhas()) catFoco = nLinhas() - 1;
    if (catFoco < 0) catFoco = 0;
    toquerol_limpar(&toqueCat); return;
  }
  if (painel) {
    if (toquerol_livre(&toqueAddon)) {
      float ponto = paRol + toqueAddon.regiao.h * 0.35f;
      paFoco = 0;
      while (paFoco + 1 < painelN() && paItemY(paFoco + 1) <= ponto) paFoco++;
    }
    toquerol_limpar(&toqueAddon); return;
  }
  if (toquerol_livre(&toqueLista) && nLinhas() > 0) {
    float ponto = rolL + toqueLista.regiao.h * 0.35f, y = 0.0f;
    for (int l = 0; l < nLinhas(); l++) {
      float h = G_L_HEAD + linhaN(l) * G_L_ROW;
      if (ponto < y + h || l + 1 == nLinhas()) {
        focoLin = l; focoCol = (int)((ponto - y - G_L_HEAD) / G_L_ROW);
        if (focoCol >= linhaN(l)) focoCol = linhaN(l) - 1;
        if (focoCol < 0) focoCol = 0;
        break;
      }
      y += h;
    }
    focoTopo = 0;
  }
  if (toquerol_livre(&toqueGradeY) && nLinhas() > 0) {
    focoLin = (int)((rolY + toqueGradeY.regiao.h * 0.35f) / G_PASSO_Y);
    if (focoLin >= nLinhas()) focoLin = nLinhas() - 1;
    if (focoCol >= linhaN(focoLin)) focoCol = linhaN(focoLin) - 1;
    if (focoCol < 0) focoCol = 0;
    focoTopo = 0;
  }
  if (toqueLinha >= 0 && toqueLinha < nLinhas() && toquerol_livre(&toqueGradeX[toqueLinha])) {
    focoLin = toqueLinha;
    focoCol = (int)((*rolXde(focoLin) + toqueGradeX[focoLin].regiao.w * 0.35f) / (G_CARD_W + G_GAP_X));
    if (focoCol >= linhaN(focoLin)) focoCol = linhaN(focoLin) - 1;
    if (focoCol < 0) focoCol = 0;
    focoTopo = 0;
  }
  if (toquerol_livre(&toqueTempo)) janelaDesl = (int)((toqueTempoMin + G_L_PASSO_MIN * 0.5f) / G_L_PASSO_MIN) * G_L_PASSO_MIN;
  toqueLimpar();
}
#endif

void guia_desenhar(Uint32 agora) {
#ifdef NV_TOUCH_UI
  if (!telefoneui_ativo()) toqueLimpar();
#endif
  time_t agoraT = time(NULL);
  time_t tFoco = instanteFoco(agoraT);
  float a = entrada;
  int l, i, temLinhas;
  if (a < 0.01f || !guia_visivel()) return;
  if (overlay) { desenharBanda(a, agora); return; }
  gTopoMedir();
  temLinhas = (estado == G_PRONTO || estado == G_BAIXANDO) && nLinhas() > 0;
#ifdef NV_TOUCH_UI
  if (!guiaVazioTelefone()) toqueVazio.offset = NULL;
  if (temLinhas) {
    float area = G_L_BASE - (modoLista ? G_L_TOPO : G_TOPO);
    if (modoLista) {
      toquerol_vincular(&toqueLista, (GfxRect){ G_AREA_X, G_L_TOPO, G_AREA_W, area }, gfx_escala(), 0.0f, fmaxf(0.0f, listaAltura() + G_L_FADE - area), 1, &rolL);
      if (!toquerol_livre(&toqueTempo)) toqueTempoMin = (float)janelaDesl;
      toquePpm = G_L_FAIXA_W / G_L_JANELA_MIN;
      toquerol_vincular(&toqueTempo, (GfxRect){ G_L_FAIXA_X, G_TOPO, G_L_FAIXA_W, G_L_BASE - G_TOPO }, gfx_escala(), 0.0f, G_L_DESL_MAX, 0, &toqueTempoMin);
    } else {
      toquerol_vincular(&toqueGradeY, (GfxRect){ G_AREA_X, G_TOPO, G_AREA_W, area }, gfx_escala(), 0.0f, fmaxf(0.0f, nLinhas() * G_PASSO_Y - area), 1, &rolY);
      for (int k = 0; k < capToqueGrade; k++) toqueGradeX[k].offset = NULL;
    }
    ponteiro_rolagem(toqueGuiaRolar);
  }
#endif

  // Full guide owns every background pixel, including during entry/exit.
  // Only the validated channel video hole can reveal the native plane.
  { GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B,
            1.0f); }

  // Open the native video hole before drawing header text over the hero.
  if (temLinhas) desenharHero(a, agoraT, tFoco);

  // Title and clock stand alone; controls and summary each have their row.
  { float chipsX = desenharTopo(a);
    char sub[160];
    TxtLinha t = txt_linha(TXT_ILHA_TITULO,
                           overlay ? i18n("Guia de canais") : i18n("Guia TV"),
                           243, 242, 239, 255);
    float sx = G_AREA_X + (float)t.w + 20.0f;
    // Casa (2026-12-19): under the top menu bar (Opera, Nuviofy) the profile avatar sits where this title starts
    // and covered "Guida TV" (seen on the Mi Box: "ida TV"); the bar already names the screen (TV), as the other
    // screens that skip their title under it (explorar.c, perfil.c, agendaui.c).
    if (overlay || !menu_pilula_titulo())
      txt_desenhar_alpha(t, G_AREA_X, G_TOPO_Y + (G_TOPO_H - (float)t.h) * 0.5f, a);
    if (estado == G_BAIXANDO && nCanais > 0)   // cache list on screen, network behind
      snprintf(sub, sizeof sub, i18n("%d canais · %d categorias · atualizando…"), nCanais, nCats);
    else if (estado == G_BAIXANDO)
      snprintf(sub, sizeof sub, "%s", i18n("Carregando canais…"));
    else if (falhas && !nCanais)
      snprintf(sub, sizeof sub, "%s",
               i18n("Os addons de canais não responderam."));
    else if (xtFalha == XT_HTTP && !nCanais)
      snprintf(sub, sizeof sub, i18n("O Xtream respondeu com erro HTTP %d."), xtHttp);
    else if (xtFalha && !nCanais)
      snprintf(sub, sizeof sub, "%s", xtFalha == XT_RECUSOU
               ? i18n("O Xtream recusou o usuário e a senha.")
               : xtFalha == XT_PAGINA
               ? i18n("O Xtream devolveu uma página da web em vez da lista.")
               : i18n("A lista do Xtream não respondeu."));
    else if (m3uFalha == M3F_HTTP && !nCanais)
      snprintf(sub, sizeof sub, i18n("O servidor da lista M3U respondeu com erro HTTP %d."), m3uHttp);
    else if (m3uFalha && !nCanais)
      snprintf(sub, sizeof sub, "%s", m3uFalha == M3F_VAZIA ? i18n("A lista M3U não traz nenhum canal.")
                                                            : i18n("A lista M3U não respondeu."));
    else if (guiaSemFonte()) sub[0] = 0;   // the screen below says it
    else if (estado == G_FALHOU || (fontesOk && !nFontes && !nCanais))
      snprintf(sub, sizeof sub, "%s",
               i18n("Nenhum canal: sem addon de canais e sem portal IPTV."));
    // The Xtream failure takes the place of the simple count, and only it: the addon channels stay on screen and work; what is missing is the portal.
    else if (xtFalha == XT_SEM_RESPOSTA || xtFalha == XT_PAGINA || xtFalha == XT_HTTP)
      snprintf(sub, sizeof sub, i18n("%d canais · %d categorias · a lista do Xtream não respondeu"),
               nCanais, nCats);
    else if (xtFalha == XT_RECUSOU)
      snprintf(sub, sizeof sub, i18n("%d canais · %d categorias · o Xtream recusou o usuário e a senha"),
               nCanais, nCats);
    else if (m3uFalha)
      snprintf(sub, sizeof sub, i18n("%d canais · %d categorias · a lista M3U não respondeu"), nCanais, nCats);
    // THE XTREAM ACCOUNT, when there is something to say (#158): expired, disabled, full screens or expiring. It is the cause of "no channel plays"
    // that is known BEFORE trying a channel. Read from what the guide thread kept, with no network.
    else if (xtream_configurado() && xtAviso(sub, sizeof sub)) { }
    // THE CUT SAYS ITSELF: the guide keeps a ceiling of channels/categories (guiacorte.h) and used to cut in silence. Same sentence as the source
    // line (feat/guia-tv).
    else if (guiacorte_cortou(&corte))
      guiacorte_linha(&corte, nCanais,
                      guiacorte_por_canais(&corte) ? i18n("Mostrando %d de %d canais (o que cabe nesta TV)")
                                                   : i18n("Mostrando %d de %d canais (limite de categorias)"),
                      sub, sizeof sub);
    else
      snprintf(sub, sizeof sub, i18n("%d canais · %d categorias · segure %s para pular seção"),
               nCanais, nCats, "\xe2\x86\x91\xe2\x86\x93");
    { float subX = G_AREA_X;
      // Casa (2026-12-12): the small clock size was unreadable from the sofa.
      TxtLinha st = txt_linha_corta(gRetrato() || ajustes_home_nuviofy() ? TXT_DET_META2 : TXT_ILHA_HORA, sub, 150, 153, 162, 255,
                                    gRetrato() ? G_AREA_W : G_INFO_W);
      float subY = (gRetrato() ? gTopoFim : G_CHIPS_Y + G_TOPO_H) + 12.0f;
      (void)chipsX; (void)sx;
      txt_desenhar_alpha(st, subX, subY, a); } }

  // Channel rows. G_BAIXANDO with published rows and the RELOAD requested by the addons panel: the old list stays on screen until the new one
  // arrives, instead of vanishing for seconds (the subtitle already says "Carregando canais…").
  focoAnelTem = 0;
  if (modoLista && temLinhas) {
    time_t ini = janelaIniVis(agoraT);   // Casa (15/12/2026): animated window, the grid slides
    int agoraVis = agoraT >= ini && agoraT < ini + (time_t)G_L_JANELA_MIN * 60;
    float agoraX = agoraVis ? G_L_FAIXA_X + (float)(agoraT - ini) / 60.0f
                              * (G_L_FAIXA_W / (float)G_L_JANELA_MIN)
                            : 0.0f;
    // Where the grid ENDS on screen: the now line and the veil do not go below the last channel when the list is short.
    float fimY = G_L_TOPO - rolL + listaAltura();
    int maisAcima = rolL > 1.0f;
    int passo;
    float ar, ag, ab;
    ajustes_acento(&ar, &ag, &ab);
    if (fimY > G_L_BASE) fimY = G_L_BASE;
    // Rows share the page surface and extend through the screen edges.
    desenharRegua(a, ini, agoraVis ? agoraX : -1.0f);
    gfx_recorte(0.0f, G_L_TOPO - 8.0f, NV_TELA_W, G_L_BASE - G_L_TOPO + 8.0f);
    for (passo = 0; passo < 2; passo++) {
      float y = G_L_TOPO - rolL;
      // Casa (15/12/2026): ONE focus surface that glides (focoSupY, animated in guia_atualizar) instead of one per
      // row appearing at the focused index: holding Up/Down the highlight now moves continuously with the scroll.
      if (passo == 0 && !focoTopo && focoSupOk)
        plrui_linha_foco((GfxRect){0, G_L_TOPO - rolL + focoSupY - 4.0f, NV_TELA_W, G_L_CEL + 8.0f}, 0.0f, a);
      for (l = 0; l < nLinhas(); l++) {
        int n = linhaN(l);
        float dim = 1.0f;
        float bloco = G_L_HEAD + (float)n * G_L_ROW;
        if (y > G_L_BASE) break;
        if (y + bloco < G_L_TOPO - 8.0f) { y += bloco; continue; }
        // DISCREET category header: 22 px in gray. The category is context for the list, not a title: the hero is what leads the screen.
        if (passo == 1) {
          char cab[140];
          int at = 0;
          TxtLinha t;
          snprintf(cab, sizeof cab, "%s  \xc2\xb7  %d", linhaNome(l), n);
          t = txt_linha_corta(TXT_PG_ROTULO, cab, at ? 255 : 150, at ? 255 : 153,
                              at ? 255 : 162, 255, G_L_COL);
          txt_desenhar_alpha(t, G_AREA_X + 4.0f, y + G_L_HEAD - 12.0f - (float)t.h, a * dim);
        }
        y += G_L_HEAD;
        for (i = 0; i < n; i++, y += G_L_ROW) {
          int foc = l == focoLin && i == focoCol && !focoTopo;
          GfxRect alvo;
          if (y + G_L_ROW < G_L_TOPO - 8.0f || y > G_L_BASE) continue;
          if (passo == 0 && a > 0.99f)
            ponteiro_alvo_faixa(G_AREA_X - 14.0f, y - 4.0f, G_AREA_W + 28.0f, G_L_CEL + 8.0f,
                                G_L_TOPO - 8.0f, G_L_BASE, ponteiroCanal, NULL, l, i);
          if (passo == 0) {
            GfxRect row = {0, y - 4.0f, NV_TELA_W, G_L_CEL + 8.0f};
            if (!foc) gfx_cor(row, 0, 1, 1, 1, 0.025f * a * dim);
          }
          desenharLinhaLista(linhaItem(l, i), y, foc, a * dim, agoraT, ini, tFoco,
                             passo, agoraX, foc ? &alvo : NULL);
          if (foc && passo == 0) {
            focoAnelAlvo = alvo; focoAnelAlvo.y += rolL; focoAnelTem = 1;
          }
        }
      }
      // THE PAST, between the two passes: a veil in the color of the strip's border background up to the now line, over the surfaces and under the
      // text. One drawing for the whole grid. The now line goes with it, also under the text: on top, it would cut through the title of the program
      // on air right in the middle.
      if (passo == 0 && agoraVis) {
        gfx_cor((GfxRect){ agoraX - 1.0f, G_L_TOPO - 8.0f, 2.0f, fimY - G_L_TOPO + 8.0f },
                0.0f, ar, ag, ab, 0.85f * a);
      }
    }
    focoAnelOk = 0;   // Glass UI: foco e superficie, sem anel
    (void)agora;
    // Dither the scroll boundary into the page, without stacked alpha strips.
    if (maisAcima)
      gfx_rect((GfxRect){0, G_L_TOPO - 8.0f, NV_TELA_W, G_L_FADE}, 0, GFX_VEU_CSS, 0, 1, 1, 0,
               NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);
    gfx_sem_recorte();
    // The head of the "now" line: the hour in a pill on the ruler.
    if (agoraVis) {
      char hora[12];
      TxtLinha t;
      GfxRect pl;
      int tf = ajustes_tinta_foco();
      gfx_cor((GfxRect){ agoraX - 1.0f, G_TOPO + 30.0f, 2.0f, G_L_TOPO - 8.0f - G_TOPO - 30.0f },
              0.0f, ar, ag, ab, 0.85f * a);
      fmtHora(agoraT, hora, sizeof hora);
      t = txt_linha(TXT_PG_ROTULO, hora, tf, tf, tf, 255);
      { float lw = txt_largura_fixa(TXT_PG_ROTULO, hora) + 20.0f;
        pl = (GfxRect){ agoraX - lw * 0.5f, G_TOPO + 1.0f, lw, 30.0f }; }
      gfx_cor(pl, 0.5f, ar, ag, ab, a);
      txt_desenhar_alpha(t, pl.x + (pl.w - (float)t.w) * 0.5f, pl.y + (pl.h - (float)t.h) * 0.5f, a);
    }

  } else if (temLinhas) {
#ifdef NV_TOUCH_UI
    if (telefoneui_ativo())
      gfx_recorte(G_AREA_X, G_TOPO - 8.0f, G_AREA_W, G_L_BASE - G_TOPO + 8.0f);
    else
#endif
      gfx_recorte(0.0f, G_TOPO - 8.0f, NV_TELA_W, G_L_BASE - G_TOPO + 8.0f);
    for (l = 0; l < nLinhas(); l++) {
      float y = G_TOPO + (float)l * G_PASSO_Y - rolY;
      int n = linhaN(l);
      float dim = 1.0f;
      if (y > G_L_BASE || y + G_PASSO_Y < G_TOPO - 8.0f) continue;
#ifdef NV_TOUCH_UI
      { float topo = fmaxf(y + G_HEAD_H, G_TOPO), base = fminf(y + G_HEAD_H + G_CARD_H, G_L_BASE);
        toquerol_vincular(toqueXde(l), (GfxRect){ G_AREA_X, topo, G_AREA_W, fmaxf(0.0f, base - topo) }, gfx_escala(), 0.0f,
                          fmaxf(0.0f, (n - 1) * (G_CARD_W + G_GAP_X) + G_CARD_W - G_AREA_W), 0, rolXde(l)); }
#endif
      { char cab[140];
        snprintf(cab, sizeof cab, "%s  \xc2\xb7  %d", linhaNome(l), n);
        TxtLinha t = txt_linha_corta(TXT_ROW_TITULO, cab,
                                   220, 221, 224, 255,
                                   G_AREA_W);
        txt_desenhar_alpha(t, G_AREA_X, y, a * dim); }
      { float x = G_AREA_X - *rolXde(l);
        for (i = 0; i < n; i++, x += G_CARD_W + G_GAP_X) {
#ifdef NV_TOUCH_UI
          if (telefoneui_ativo()) {
            desenharCardVisivel(linhaItem(l, i), x, y + G_HEAD_H, l, i,
                               l == focoLin && i == focoCol ? 1.0f : 0.0f, a * dim, agoraT);
            continue;
          }
#endif
          if (x + G_CARD_W < 0.0f || x > NV_TELA_W) continue;
          if (a > 0.99f)
            ponteiro_alvo_faixa(x, y + G_HEAD_H, G_CARD_W, G_CARD_H, G_TOPO - 8.0f, G_L_BASE,
                              ponteiroCanal, NULL, l, i);
          desenharCard(linhaItem(l, i), x, y + G_HEAD_H,
                       l == focoLin && i == focoCol ? 1.0f : 0.0f,
                       a * dim, agoraT);
        } }
    }
    gfx_sem_recorte();

  } else if (estado == G_FALHOU || (fontesOk && !nFontes && !nCanais && estado != G_BAIXANDO)) {
    // TWO SENTENCES, and the difference between them is the difference between blaming the person and stating what happened. `falhas` says that
    // someone was tried and did not respond; without it, the empty list really is a lack of addons.
    // TWO DOORS, and the message has to name both. It said only "instale um addon de canais" since the guide existed; with the IPTV portal coming in
    // through the same screen, whoever configured a portal and saw no channel would read a sentence about something else, and whoever has neither an
    // addon nor a portal does not even know the second door exists.
    char msgHttp[240], msgM3u[240];
    const char *msg;
    snprintf(msgM3u, sizeof msgM3u, i18n("O servidor da lista M3U respondeu com erro HTTP %d. Confira o endereço com o provedor."), m3uHttp);
    snprintf(msgHttp, sizeof msgHttp,
             i18n("O servidor Xtream respondeu com erro HTTP %d. O guia tenta de novo a cada 10 segundos enquanto esta tela estiver aberta."),
             xtHttp);
    msg = xtFalha == XT_HTTP ? msgHttp
      : xtFalha == XT_PAGINA
      ? i18n("O servidor Xtream devolveu uma página da web em vez da lista de canais. Tente mais tarde; se continuar, fale com o provedor.")
      : xtFalha == XT_SEM_RESPOSTA
      ? i18n("A lista de canais do Xtream não respondeu agora. O guia tenta de novo a cada 10 segundos enquanto esta tela estiver aberta.")
      : xtFalha == XT_RECUSOU
      ? i18n("O Xtream recusou o usuário e a senha. Confira o cadastro em Ajustes › Conta.")
      : m3uFalha == M3F_HTTP ? msgM3u
      : m3uFalha == M3F_VAZIA
      ? i18n("O endereço da lista M3U respondeu, mas não traz nenhum canal. Confira o endereço com o provedor.")
      : m3uFalha
      ? i18n("A lista M3U não respondeu agora. O guia tenta de novo a cada 10 segundos enquanto esta tela estiver aberta.")
      : falhas
      ? i18n("Os addons de canais desta conta não responderam agora. O guia tenta de novo a cada 10 segundos enquanto esta tela estiver aberta.")
      : i18n("O guia se enche por dois caminhos: um addon de canais (como o FrostView TV) instalado na conta, ou um portal IPTV cadastrado em Ajustes › Conta.");
#ifdef NV_TOUCH_UI
    if (telefoneui_ativo()) {
      desenharVazioTelefone(msg, !falhas && !xtFalha && !m3uFalha, a);
    } else
#endif
    if (guiaSemFonte()) desenharSemFonte(a);
    else {
      float msgY = 300.0f;
    // THE DRAWING ONLY IN THE CASE OF "NO SOURCE", and not in the case of "did not respond".
    //
    // It explains WHERE channels come from: useful for whoever has neither of the two doors, and no help at all for whoever has an addon that is down
    // at this minute. There the sentence already says everything, and a diagram over it would be decoration getting in the way of reading.
      if (!falhas && !xtFalha && !m3uFalha) {
      // ALIGNED TO THE MARGIN, not centered: the screen reads as a column, aligned to the header title.
        desenharDuasPortas(G_AREA_X, 196.0f, a);
        msgY = 560.0f;
      }
      TxtLinha t = txt_linha_corta(TXT_BODY, msg, 200, 202, 210, 255,
                                   NV_TELA_W - 2 * NV_MARGEM_X);
      txt_desenhar_alpha(t, G_AREA_X, msgY, a);
    }
  }

  if (temLinhas && !gRetrato()) {
    gfx_rect((GfxRect){0, G_L_TOPO, 40, NV_TELA_H - G_L_TOPO}, 0, GFX_VEU_CSS, 0, 2, 1, 0,
             NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);
    gfx_rect((GfxRect){NV_TELA_W - 40, G_L_TOPO, 40, NV_TELA_H - G_L_TOPO}, 0, GFX_VEU_CSS, 0, 3, 1, 0,
             NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);
    gfx_rect((GfxRect){0, NV_TELA_H - 110, NV_TELA_W, 110}, 0, GFX_VEU_CSS, 0, 0, 1, 0,
             NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);
  }

  // (The categories drawer comes after the help bar, above everything.)

  // Help bar: the answer to "explain on the component how to open the overlay": the keys the owner needs to remember are written on the screen.
  // In list mode LEFT/RIGHT gained a function (the time window) and the bar has to say so. Yellow does not appear here on purpose: the segmented control
  // in the header is the path that is seen, and the bar is already long.
#ifdef NV_ANDROID
// Casa (2026-12-14): without a CH+ on the remote the footer does not name it (teclach.h).
#define GUIA_FECHA_L i18n(teclach_existe() ? "OK troca de canal  ·  segure OK = favorito  ·  \xe2\x86\x90\xe2\x86\x92 adianta a grade  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar ou CH+ fecha" \
  : "OK troca de canal  ·  segure OK = favorito  ·  \xe2\x86\x90\xe2\x86\x92 adianta a grade  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar fecha")
#define GUIA_FECHA_G i18n(teclach_existe() ? "OK troca de canal  ·  segure OK = favorito  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar ou CH+ fecha" \
  : "OK troca de canal  ·  segure OK = favorito  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar fecha")
#else
#define GUIA_FECHA_L i18n("OK troca de canal  ·  segure OK = favorito  ·  \xe2\x86\x90\xe2\x86\x92 adianta a grade  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar ou Azul fecha")
#define GUIA_FECHA_G i18n("OK troca de canal  ·  segure OK = favorito  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar ou Azul fecha")
#endif
  { const char *dica = modoLista
      ? (overlay
         ? GUIA_FECHA_L
         : i18n("OK assiste  ·  segure OK = opções  ·  \xe2\x86\x90\xe2\x86\x92 adianta a grade  ·  \xe2\x86\x91 fontes  ·  Voltar sai"))
      : (overlay
         ? GUIA_FECHA_G
         : i18n("OK assiste  ·  segure OK = opções  ·  \xe2\x86\x91 fontes  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar sai"));
    if (guiaSemFonte()) dica = i18n("OK conecta os canais  ·  Voltar sai");
    if (dicaDesde && SDL_GetTicks() - dicaDesde < G_DICA_MS)
      dica = i18n("← no primeiro canal: opções do guia");
    // Casa (2026-12-12): the last channel row showed through the key hints. A solid strip under
    // them, and a size that reads from the sofa.
    if (ajustes_home_nuviofy() && temLinhas && !gRetrato())
      gfx_cor((GfxRect){0, NV_TELA_H - 60.0f, NV_TELA_W, 60.0f}, 0,
              NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);
    TxtLinha t = txt_linha_corta(ajustes_home_nuviofy() ? TXT_DET_META2 : TXT_CAPTION, dica, 150, 152, 160, 255,
                                 G_AREA_W);
    txt_desenhar_alpha(t, G_AREA_X, NV_TELA_H - 30.0f - (float)t.h * 0.5f, a);
    // The GREEN of the Live TV diagnostic, on the right end when it fits: only on the LG, which has the key. On Android and in the browser the path is the
    // Diagnostic button of the top bar.
#if !defined(NV_ANDROID) && !defined(__EMSCRIPTEN__) && !defined(NV_TPK)
    if (!overlay) {
      TxtLinha v = txt_linha(TXT_CAPTION, i18n("Verde: diagnóstico da Live TV"), 128, 130, 138, 255);
      if ((float)t.w + 48.0f + (float)v.w <= G_AREA_W)
        txt_desenhar_alpha(v, G_AREA_X + G_AREA_W - (float)v.w, NV_TELA_H - 48.0f, a);
    }
#endif
    }

  if ((estado == G_PRONTO || estado == G_BAIXANDO) && nLtvF > 0) {
    desenharFontes(a);
    if (filtro == G_FILTRO_FAV && !nFavOrd) {
      TxtLinha t = txt_linha_corta(TXT_BODY, i18n("Nenhum favorito ainda. Segure OK num canal para marcar."),
                                   200, 202, 210, 255, G_INFO_W);
      txt_desenhar_alpha(t, G_INFO_X, G_HERO_Y + G_FONTES_H + 80.0f, a);
    }
  }
  desenharOpcoes(a);
  desenharPainelCategorias(a);
  buscaDesenhar(agora);
  if (painel) { if (paModo == 1) desenharPainelFiltros(a); else desenharPainelAddons(a); }
  desenharGrupos(a);
  desenharLimpar(a);
  // THE CHANNEL ON AIR SHRINKING to the preview: the cut-out follows the step of the player window over everything, and the video "lands" on the preview.
  { float x, y, w, h;
    GCanal *c = linhaItem(focoLin, focoCol);
    if (aberta && c && !strcmp(c->id, previewId) && player_janela_animando(&x, &y, &w, &h))
      gfx_furo_raio((GfxRect){ x, y, w, h }, G_PREVIEW_RAIO / (h > 1.0f ? h : 1.0f)); }
}

// --- Spotlight (spotlight.c) ---------------------------------------------------
// Scans the PUBLISHED list, which only the draw thread reads, the same thread that calls this. No normalized-name cache: with 900 channels that is
// 900 normalizations of ~20 bytes per typed letter, the same cost order as refiltering the search (the whole catalog per letter).
// YESTERDAY'S LIST WITHOUT GOING TO THE NETWORK. Spotlight only finds a channel when the guide was loaded in THIS session (state G_PRONTO): whoever opened
// the app and searched for a channel without going through the guide found none, and with the cache list on screen and the network behind (G_BAIXANDO)
// it did not either. The cache is the same one the guide shows RIGHT AWAY on opening (cacheLer); reading it here starts no load and no EPG.
void guia_preparar_busca(void) {
  if (!favLido) favLer();   // como guia_carregar: empacotar monta os favoritos
  if (!cacheLido) { cacheLido = 1; if (estado == G_PARADO && nCanais == 0) cacheLer(); }
}

int guia_buscar_canais(const char *alvoNorm, int *indices, int max) {
  int i, n = 0;
  char nome[300];
  if (!alvoNorm || !alvoNorm[0] || !indices || max <= 0) return 0;
  // `canais` e a lista PUBLICADA (so o fio de desenho escreve, em publicar e
  // cacheLer); o fio de carga mexe em sCanais. Ter canal basta.
  if (nCanais < 1) return 0;
  for (i = 0; i < nCanais && n < max; i++) {
    busca_normalizar(canais[i].nome, nome, sizeof nome);
    if (strstr(nome, alvoNorm)) indices[n++] = i;
  }
  return n;
}

int guia_canal_campos(int i, const char **id, const char **nome, const char **logo,
                      const char **cat, const char **base) {
  if (i < 0 || i >= nCanais) return 0;
  if (id) *id = canais[i].id;
  if (nome) *nome = canais[i].nome;
  if (logo) { const char *l = logoDe(&canais[i]); *logo = l ? l : ""; }
  if (cat) *cat = canais[i].cat >= 0 ? cats[canais[i].cat].nome : "";
  if (base) *base = canais[i].base;
  return 1;
}

void guia_abrir_sessao(void) {
  // Never touch the staging of a live thread. It goes out at the next request limit, and the draw discards the result by the opening's generation.
  cargaCancelada = 1;
  estado = G_PARADO; recarregarPend = 0; recargaDoPainel = 0;
  nCanais = nCats = nFontes = nSabe = nFav = nFavOrd = 0;
  fontesOk = cacheLido = favLido = modoLido = previewLido = 0;
  modoLista = previewLigado = 0; assinaturaPublicada = 0;
  falhas = xtFalha = xtHttp = m3uFalha = m3uHttp = 0;
  memset(&corte, 0, sizeof corte);
  memset(&ocultos, 0, sizeof ocultos); ocultosPerfil = -1;
  fltPerfil = -1;
  free(fIt); fIt = NULL; fN = fNivel = fSujo = paModo = 0;
  free(alts); alts = NULL; nAlts = 0;
  free(inventario); inventario = NULL; nInventario = 0;
  if (inventarioDisco) fclose(inventarioDisco);
  inventarioDisco = NULL; inventarioCortado = 0;
  fInventarioCat[0] = 0;
  focoPend[0] = pedidoBase[0] = previewId[0] = heroId[0] = 0;
  aberta = overlay = querSair = pediuCanal = 0;
  focoLin = focoCol = focoTopo = topoCol = 0;
  rolY = velY = rolL = velL = entrada = 0.0f;
  janelaVis = janelaVelVis = 0.0f; focoSupOk = 0; dirDesde = 0;   // Casa (15/12/2026)
  free(rolXv); rolXv = NULL; capRolX = 0;
  memset(animTopo, 0, sizeof animTopo);
  nLtvF = nVis = nZapL = 0; filtro = G_FILTRO_TODAS; filtroChave[0] = 0;
  focoFontes = fontesCol = fopAberto = gpAberto = limparConfirm = 0; perfilPrefs = -999;
  opcoesAberto = opcoesFoco = 0;
  catAberto = catFoco = dirSeg = okLongo = 0;
  catUlt = dirTick = ultNavCat = okDesde = 0;
  catAnim = catRol = catVelRol = 0.0f;
  previewPreso = pedPreview = pedPararPreview = pedRestaurar = pedGuiaCheio = 0;
  previewUltLin = previewUltCol = -1; previewFocoMudou = 0;
  memset(&pedido, 0, sizeof pedido); memset(&pedPreviewItem, 0, sizeof pedPreviewItem);
  focoAnelOk = focoAnelTem = 0; focoAnelTick = 0;
  janelaDesl = painel = paFoco = paMexeu = paLigou = paN = paErroCheio = 0;
  paErro = -1; paRol = paVelRol = 0.0f; paOkTick = 0;
  ultTentativa = overlayDesde = bandaUlt = dicaDesde = 0;
  heroA = 1.0f;
  buscaFechar();
  pedLivetvDiag = buscaEstado = buscaNC = buscaNP = buscaFoco = 0;
  buscaTexto[0] = 0; buscaRol = buscaAnim = 0.0f;
  epgVista = epg_revisao(); epgRev++;
#ifdef NV_TOUCH_UI
  toqueLimpar(); rolVazio = toqueTempoMin = toquePpm = 0.0f;
#endif
  epg_abrir_sessao(perfis_ativo()); xtepg_limpar();
  categoriasPerfil = -1; categoriasSessao = 0; fonteAtual=-1;
  mapaPerfil = -999;
  glem_abrir_sessao();
}

// Refresh retains the published source caches until replacements arrive.
void guia_recarregar(int limparLista) {
  cargaCancelada = 1; xtepg_limpar();
  if (limparLista) { guia_limpar_lista(); return; }
  IptvConta contas[IPTV_MAX_CONTAS]; int n = iptv_contas(contas, IPTV_MAX_CONTAS);
  for (int i=0;i<n;i++) if(contas[i].tipo==IPTV_M3U) m3u_fonte_recarregar(contas[i].id);
  epgExtrasMontar(); epg_recarregar();
  recarregarPend = 1; recargaDoPainel = 1; estado = G_PARADO;
}
