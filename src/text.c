#ifdef NV_ANDROID
#include <unistd.h>   // access (fontes de /system/fonts)
#endif
#include "text.h"
#include "legfontes.h"
#include "sdlcompat.h"
#include "dobra.h"
#include "idioma.h"
#include "ajustes.h"
#include "gfx.h"
#include "uisizing.h"
#include "layout.h"
#include "marco.h"
#include "bidi.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// How many text lines are kept cached at the same time.
//
// 256 was reached when the title page gained the comments section: each card is ~7 lines (name, five of text and the footer), and they share the screen with episodes, cast, tabs, synopsis and the two meta lines. Past that ceiling, the LRU evicts lines that the SCREEN itself is still going to draw in the same frame; they come back through the TXT_POR_QUADRO queue, two at a time, and are evicted again. This loop is what shows up as the text "flickering".
//
// 512 does not change the search cost (the probe starts at the hash and stops at the first gap) nor the rasterization cost. It costs texture memory for lines that are not on screen: the price of not re-rasterizing the ones that are.
#define MAX_LINHAS 512

typedef struct {
  char chave[288];
  unsigned long hash;   // FNV-1a of the key, to skip the strcmp
  TxtLinha linha;
  float larg;           // txt_tracking: a largura com o espacamento
  unsigned long uso;
  unsigned long quadroUso;
  int ocupado;
} Entrada;

// Factor between the BUFFER pixel and the layout pixel. The fonts are opened at `corpo * escala`, and the cached line stores the measure DIVIDED by it, so the rest of the app keeps measuring at 1920x1080 while the glyph has the real resolution of the screen.
//
// Without this, text was rasterized at 1080p and enlarged twice on the 4K TV, which is exactly the blur the owner saw when comparing with the web app, where the browser rasterizes at the devicePixelRatio.
static float escalaTxt = 1.0f;
// ENLARGED LAYER (gfx.h, "Interface size"). Inside a layer with gfx_escala() != 1, text is rasterized at `corpo * escalaTxt * s` and the line stores the measure divided by that factor: the layer lays out in virtual units and the glyph comes out at the resolution of the final size, never a 1x texture stretched. Layer 0 is the usual path, untouched; layer 1 has its own fonts, opened on demand over the same bytes, and its own lines in the cache (the key carries the factor).
//
// SEVERAL LAYERS AT THE SAME TIME (04/10). There were two (1x and "the enlarged one"), and the enlarged one closed everything when the factor changed. But one frame can draw at TWO different factors other than 1: Settings at 80% and, on top, the menu pill at its fixed factor (0.9, Dinamica layout). Each frame switched 0.8 -> 0.9 -> 0.8, closed the fonts and evicted the other's lines: 62 lines re-rasterized PER FRAME (tests/ajustes_shot.c, NUVIO_SHOT_TXT). On the Mac the budget holds; on the TV the per-frame budget (TXT_MS_QUADRO) runs out first, and what comes later in the drawing order (the summary chips, the hints, the pill label) stayed without text forever. Now each factor has its own slot (TXT_NCAM - 1 live factors); the least used slot is only reused when a new factor appears.
// 18/10: four live factors in one frame only in the Library with the interface at 85% (top 1.02, grid 0.85, menu 0.78, layers ESCALA_INI 0.723): with three slots they evicted each other every frame and the "Assistido" badge text vanished/flickered on the C9. Five live factors.
#define TXT_NCAM 6
static int camada;
static char arabeBoldCaminho[600];   // Real Sans Arabic Bold (#335), set by txt_iniciar
static char naskhBoldCaminho[600];   // Matching Bold for the Naskh fallback
static int arabeCorpo;
static void arabeBoldFechar(void);
static int pisoCam[TXT_NCAM];
static float escCamSlot[TXT_NCAM];   // the factor of each slot (0 = free; slot 0 is always 1x)
static unsigned long usoCam[TXT_NCAM];
static unsigned long relogioCam;
#define escCam (escCamSlot[camada])
#define ESC_T (camada ? escalaTxt * escCam : escalaTxt)
static TTF_Font *fontesCam[TXT_NCAM][TXT_FAMILIA_N][TXT_NFONTES];
#define fontes (fontesCam[camada])
static TxtFamilia fonteInterface = TXT_FAMILIA_INTER;
static TxtFamilia fonteInterfaceFallback = TXT_FAMILIA_INTER;

// The TTF files of the three weights, READ ONCE and kept alive while the app runs: the FreeType faces read from them on demand, so freeing them here would be reading freed memory at the first new glyph. They are ~900 KB in total.
// `donoPeso` marks which pointers are owned: weights that point to the same file share the buffer and only one of them frees it.
static unsigned char *bytesPeso[TXT_FAMILIA_N][3];
static size_t         tamPeso[TXT_FAMILIA_N][3];
static int            donoPeso[TXT_FAMILIA_N][3];
static int            familiaCarregada[TXT_FAMILIA_N];
static int            familiaTentada[TXT_FAMILIA_N];
static char           caminhoPeso[TXT_FAMILIA_N][3][512];
// The RWops of each style. Kept because we open with freesrc=0 (the buffer is shared, the font must not close it), and someone has to close it in txt_encerrar.
static SDL_RWops     *rwFonteCam[TXT_NCAM][TXT_FAMILIA_N][TXT_NFONTES];
#define rwFonte (rwFonteCam[camada])
// The registry's JetBrains Mono (PESO_MONO_R/B): two files read once, on the first family that opens a TXT_MONO* style, and alive until txt_encerrar.
// THE THIRD is the thin numeral of the screensaver clock (PESO_FINO, fonts/Montserrat-ExtraLight-Relogio.ttf, digits and ':' only), by the same path: one file, in every family.
static char           caminhoMono[3][512];
static unsigned char *bytesMono[3];
static size_t         tamMono[3];
static int            monoTentada[3];

// Reads the whole file into a new buffer. NULL if it does not open.
static unsigned char *lerTudo(const char *caminho, size_t *tam) {
  FILE *f = fopen(caminho, "rb");
  unsigned char *b;
  long n;
  *tam = 0;
  if (!f) return NULL;
  if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
  n = ftell(f);
  if (n <= 0) { fclose(f); return NULL; }
  rewind(f);
  b = malloc((size_t)n);
  if (!b) { fclose(f); return NULL; }
  if (fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
  fclose(f);
  *tam = (size_t)n;
  return b;
}
// Weights of legacy system fonts that do not have three real faces use synthesis. New fonts and Inter load the real faces, one family at a time and on demand.
#define TXT_LEG_N (TXT_LEG_300 - TXT_LEG_50 + 1)
static TTF_Font *fontesLegendaLGCam[TXT_NCAM][TXT_LEG_N];
#define fontesLegendaLG (fontesLegendaLGCam[camada])
static int avisoFallback[TXT_FAMILIA_N];
static unsigned char tentouLegendaLGCam[TXT_NCAM][TXT_LEG_N];
#define tentouLegendaLG (tentouLegendaLGCam[camada])
const char *const TXT_FAMILIAS_PT[TXT_FAMILIA_N] = {
  "Inter", "LG Display", "Droid Sans", "Montserrat", "Roboto",
  "Atkinson Hyperlegible Next", "JetBrains Sans"
};

static Entrada cache[MAX_LINHAS];

static void limparCacheTexto(void) {
  for (int i = 0; i < MAX_LINHAS; i++) {
    if (cache[i].ocupado && cache[i].linha.tex) {
      gfx_tex_esquecer(cache[i].linha.tex);
      glDeleteTextures(1, &cache[i].linha.tex);
    }
    memset(&cache[i], 0, sizeof cache[i]);
  }
}

void txt_definir_fonte_interface(TxtFamilia familia) {
  if (familia < TXT_FAMILIA_INTER || (familia >= TXT_FAMILIA_N && familia != TXT_FAMILIA_IMPORTADA_UI) ||
      familia == fonteInterface) return;
  fonteInterface = familia;
  limparCacheTexto();
}

TxtFamilia txt_fonte_interface(void) { return fonteInterface; }

// #415: under a memory warning (tex_aliviar/app.c) the whole grid of rasterized lines goes out: they are resident text textures that the art cache does not see. Each line is rasterized again on demand; the cost is one extra frame of text after the scare, never a grey screen.
void txt_aliviar(void) { limparCacheTexto(); }

// How many NEW lines may be rasterized per frame.
//
// Measured on the device: entering the detail page rasterizes 12 lines at once and costs 12 ms, a whole frame, and the hitch appears exactly at the transition that should be smooth. Rasterizing a trickle makes the text settle one or two frames later, which nobody sees; the hitch, everyone sees.
// 2 and not 4: with 4 the worst frame averaged 6 ms of text alone, and the goal here is that NO single part eats more than a third of the frame.
// FOUR, the number is MEASURED and not chosen.
//
// It used to be two, and the ceiling exists for a real reason: rasterizing costs, and a new screen asks for dozens of unseen lines at once. But with two, OPENING A MODAL left most of the text blank for several frames: the lines came in two at a time, and on a slower device that reads as "the text disappears". It was the owner's report on the Tizen, and the same thing the photo of the options modal showed with an empty line.
//
// MEASURED on the LG OLED65C9 before changing anything: "texto 2.5ms em 2 linhas", worst frame 23.6 ms, 0 jank. Four lines cost ~5 ms in the frame the screen opens, and ONLY then: in steady state the telemetry says "texto 0.0ms em 0 linhas". The jank counter decides whether this number may go up further; if it leaves zero when opening a screen, the right move is to go back to three, not to ignore it.
#define TXT_POR_QUADRO 4
static int rastNesteQuadro;
static unsigned long quadroTxt = 1;
extern double txt_ms;
static double msIniQuadro;

// TEXT AT ONCE (#172: "the text appears little by little, it is not fluid"; owner, 29/09/2026: "can it load all at once?"). With a fixed ceiling of 4 lines per frame, a new screen showed the text entering in steps over several frames. Now the 4 is the FLOOR: past it the rasterizer keeps going while the frame has spent less than TXT_MS_QUADRO on text (and up to TXT_MAX_QUADRO lines). The cost is ONE longer frame at the moment the screen opens, covered by the entry animation itself, in exchange for the whole text appearing together. In steady state nothing changes: without new lines, nothing is rasterized.
#define TXT_MS_QUADRO  24.0
#define TXT_MAX_QUADRO 64

void txt_novo_quadro(void) {
  rastNesteQuadro = 0; quadroTxt++;
  msIniQuadro = txt_ms;
}
static unsigned long relogio = 1;
int    txt_rasterizadas = 0;
// How many lines were EVICTED to make room for others. Zero is the healthy state. If it climbs again with the screen still, the table has filled up again and the text will flicker: better to read that in a counter than to find out from the complaint of whoever is looking at the screen.
int    txt_despejos = 0;
double txt_ms = 0.0;
// Lines REFUSED for lack of budget in the frame (they come back empty and enter in a later frame). Whoever wants to show a whole screen at once reads the before/after difference after drawing: zero = everything requested exists.
int    txt_pendentes = 0;

// Weight per style. Each weight is a real FILE of Inter Display (Regular 400, Medium 500, Bold 700): there is no repeated pass nor sub-pixel offset to fake the weight. The synthetic bold (TTF_SetFontStyle) only goes into the FALLBACK families (LG, Droid), which have no Bold file of their own; see the `if (c > 0 && ...)` in txt_iniciar. This matters because synthetic bold thickens the strokes without redrawing anything, and next to a real Bold the difference shows at once in the large titles.
//
// HOW THE WEB'S WEIGHT 600 IS RESOLVED, and why there is no single value.
// The embedded Inter has no SemiBold, and adding the file is out of the question (the ipk is already 166 MB). What is left is choosing between Medium (errs 100 downward) and Bold (errs 100 upward), and the choice is OPTICAL, not arithmetic:
//
//   LIGHT text on a dark background looks thinner than it is  -> Bold
//   DARK text on a light pill looks thicker than it is        -> Medium
//
// That is why `.home-row-title` (600, white on dark) stays Bold and `.series-primary-btn` (600, black on the 96px white pill) stays Medium. They are two different destinations for the same 600 on purpose, not an oversight: without the rule written here, the next person "fixes" one of the two and misaligns the screen.
enum { PESO_REGULAR, PESO_MEDIUM, PESO_BOLD,
       // THE REGISTRY'S MONO (JetBrains Mono, OFL, fonts/JetBrainsMonoNL-*.ttf, the variant WITHOUT ligatures: the "->" in the log has to come out as two characters).
       // It is not a choosable family: it is the same in every family, because only the log lines use it and a log column only lines up in monospace.
       // Without the file, the style falls back to the family's Regular/Bold (see carregarFamilia): the text stays readable, it just misaligns.
       PESO_MONO_R, PESO_MONO_B,
       // Thin numeral of the screensaver clock (descanso.c). Without the file it falls back to the family's Regular.
       PESO_FINO };
static const struct { int corpo, peso; } ESTILOS[TXT_NFONTES] = {
  { NV_FT_TITULO1,  PESO_BOLD   },   // the film title on the detail screen
  // WAS PESO_REGULAR, after the spaced header of the title page of the Apple app. That header NO LONGER EXISTS: the web's detail screen is a scrollable document without a fixed header, and the Apple app's one was dropped from the port. Today TXT_TITULO2 is used only by "Biblioteca" (.library-page-title 56/600) and by the titles of the empty states of search and library: all THREE at weight 600 on the web. Regular was 200 too low on all of them.
  { NV_FT_TITULO2,  PESO_BOLD    },  // .library-page-title e estados vazios
  { NV_FT_TITULO3,  PESO_BOLD   },   // nome dentro do card destaque
  { NV_FT_HEADLINE, PESO_MEDIUM },   // cabecalho de fileira
  { NV_FT_BODY,     PESO_MEDIUM },   // rotulo de botao, titulo de episodio
  { NV_FT_CALLOUT,  PESO_MEDIUM },   // linha de genero
  { NV_FT_CAPTION,  PESO_REGULAR },  // sinopse, texto corrido
  { NV_FT_CAPTION2, PESO_REGULAR },  // creditos, datas, rotulos
  // Below the 23px minimum that tvOS sets for TEXT, but this is not text to read: it is an age-rating badge, which on the device has the size of an icon.
  { NV_FT_MINI,     PESO_BOLD    },  // badge de classificacao
  // Player, from the web app: title at 700 and body at 400 (.player-title has font-weight 700; .player-subtitle and .player-time-label do not declare a weight and inherit the normal).
  { NV_FT_PLR_TITULO, PESO_BOLD    },
  { NV_FT_PLR_CORPO,  PESO_REGULAR },
  { NV_FT_ROW_TITULO, PESO_BOLD    },  // .home-row-title (600)
  // Secondary line of the full-screen hero. 600 on a dark background: Bold, by the same optical rule written above.
  { NV_FT_HERO_SEC,   PESO_BOLD    },
  // Detail screen, measured on the web app. The button label's weight 600 does not exist in the embedded Inter package (only Regular, Medium and Bold): it goes to MEDIUM, which errs 100 downward, and not to Bold, which would err 100 upward and visibly thicken a light pill 96px tall.
  { NV_FT_DET_BOTAO, PESO_MEDIUM  },
  { NV_FT_DET_META,  PESO_REGULAR },
  { NV_FT_DET_SIN,   PESO_REGULAR },
  { NV_FT_DET_META2, PESO_REGULAR },
  { NV_FT_HERO_META, PESO_MEDIUM  },   // .home-modern-hero-meta-line (21/500)
  { NV_FT_HERO_SIN,  PESO_REGULAR },   // .home-hero-description (22/400)
  { NV_FT_PG_RELOGIO, PESO_MEDIUM  },  // .player-clock (26/600)
  { NV_FT_PG_FIM,     PESO_REGULAR },  // .player-ends-at (20/400)
  { NV_FT_PG_ROTULO,  PESO_MEDIUM  },  // .player-parental-label (22/600)
  { NV_FT_PG_GRAV,    PESO_REGULAR },  // .player-parental-severity (22/400)
  // PANEL SCALE (30/09, proportion review): title 34, item 26, support 22 (NV_FT_PG_FIM). They were 36 Regular / 24 Bold / 20: the item in Bold weighed more than the title, and the support line sat below the reading floor.
  { NV_FT_SHEET_TITLE, PESO_MEDIUM }, // headers
  { NV_FT_SHEET_BODY, PESO_MEDIUM },  // episode/source/track rows
  { 28, PESO_MEDIUM },              // title on the Continue watching card
  { 23, PESO_REGULAR },             // temporada e nome do episodio
  { 20, PESO_MEDIUM },              // remaining time on the card badge
  { 110, PESO_BOLD },               // real position in the ranking
  { 20, PESO_REGULAR }, { 24, PESO_REGULAR }, { 28, PESO_REGULAR },
  { 32, PESO_REGULAR }, { 36, PESO_REGULAR }, { 40, PESO_REGULAR },
  { 44, PESO_REGULAR }, { 48, PESO_REGULAR }, { 52, PESO_REGULAR },
  { 56, PESO_REGULAR }, { 60, PESO_REGULAR }, { 64, PESO_REGULAR },
  { 68, PESO_REGULAR }, { 72, PESO_REGULAR }, { 76, PESO_REGULAR },
  { 80, PESO_REGULAR },
  { 84, PESO_REGULAR }, { 88, PESO_REGULAR }, { 92, PESO_REGULAR },
  { 96, PESO_REGULAR }, { 100, PESO_REGULAR },   // 210..250% (#335)
  { 104, PESO_REGULAR }, { 108, PESO_REGULAR }, { 112, PESO_REGULAR },
  { 116, PESO_REGULAR }, { 120, PESO_REGULAR },  // 260..300% (#439)
  { NV_TOP10_NUM_CORPO, PESO_BOLD },   // numeral of the Dinamica Top 10
  // Scale of the islands (text.h). Light 600 and 800 over dark glass go to Bold by the optical rule written above; 400 stays Regular.
  { NV_FT_SHEET_BODY * 20 / 13, PESO_BOLD }, // TXT_ILHA_TITULO
  { 22, PESO_BOLD    },   // TXT_ILHA_SECAO
  { 24, PESO_BOLD    },   // TXT_ILHA_NOME
  { 24, PESO_REGULAR },   // TXT_ILHA_CORPO
  { 19, PESO_BOLD    },   // TXT_ILHA_SEG
  { 19, PESO_REGULAR },   // TXT_ILHA_SUB
  { 16, PESO_REGULAR },   // TXT_ILHA_NUM
  { 15, PESO_REGULAR },   // TXT_ILHA_HORA
  { 20, PESO_BOLD    },   // TXT_ILHA_INICIAL
  { 22, PESO_BOLD    },   // TXT_ILHA_ITEM: nome numa linha de resultado (600)
  { 19, PESO_REGULAR },   // TXT_ILHA_META: ano · duracao · tipo do melhor resultado
  { 17, PESO_REGULAR },   // TXT_ILHA_GENERO
  { 16, PESO_REGULAR },   // TXT_ILHA_APOIO: row meta, footer hints
  { 36, PESO_BOLD    },   // TXT_ILHA_PERGUNTA: a pergunta da confirmacao
  { 20, PESO_REGULAR },   // TXT_ILHA_TEXTO: o texto corrido da confirmacao
  { NV_FT_BODY, PESO_BOLD },           // highlight in the island sentence (TXT_ILHA_FORTE)
  // Ajustes no Glass UI (text.h). 600/800 claros sobre o miolo escuro: Bold.
  { 23, PESO_MEDIUM  },   // TXT_AJ_ITEM: categoria no indice (mockup 21/500)
  { 25, PESO_MEDIUM  },   // TXT_AJ_ROTULO: nome na linha (23/500)
  { 22, PESO_MEDIUM  },   // TXT_AJ_VALOR: valor na linha (20/500)
  { 18, PESO_BOLD    },   // TXT_AJ_CHIP: "Ligado" / "Desligado" (17/600)
  { 33, PESO_BOLD    },   // TXT_AJ_INSP: inspector title (32/700)
  { 15, PESO_BOLD    },   // TXT_AJ_KBD: tecla das dicas (14/700)
  { 18, PESO_REGULAR },   // TXT_AJ_ESTADO: meta e texto de apoio (17/400)
  { 14, PESO_BOLD    },   // TXT_AJ_CAPS13: marca pequena em caixa alta (13/700)
  {  9, PESO_REGULAR },   // TXT_AJ_MINI9: texto da home em miniatura
  {  9, PESO_BOLD    },   // TXT_AJ_MINI9B
  { 19, PESO_MEDIUM  },   // TXT_AJ_VALOR18: celulas da folha de fileiras (18/500)
  { 58, PESO_BOLD    },   // TXT_AJ_NUM58: numero do painel de memoria
  { 64, PESO_BOLD    },   // TXT_AJ_NUM64: codigo do vinculo
  { 110, PESO_BOLD   },   // TXT_AJ_NUM110: numbers of the editors and of the test
  { 29, PESO_BOLD    },   // TXT_AJ_TIT28: side panel title (28/700)
  { 13, PESO_BOLD    },   // TXT_AJ_MINI12 (12/700)
  { 14, PESO_REGULAR },   // TXT_AJ_MINI13: eixos dos graficos (13/400)
  { 15, PESO_REGULAR },   // TXT_AJ_MINI14 (14/400)
  { 17, PESO_BOLD    },   // TXT_AJ_16B: rotulo das miniaturas (16/600)
  { 20, PESO_REGULAR },   // TXT_AJ_SUB: subtitulo e ajuda (19/400)
  { 20, PESO_BOLD    },   // TXT_AJ_SEG: segmentado e chip (19/600)
  { 19, PESO_REGULAR },   // TXT_AJ_18: estado curto da acao (18/400)
  { 23, PESO_BOLD    },   // TXT_AJ_SECAO: cabecalho de grupo (22/800)
  { 22, PESO_REGULAR },   // TXT_AJ_TEXTO: texto corrido dos modais (20/400)
  { 25, PESO_BOLD    },   // TXT_AJ_NOME: botao e nome forte (24/600)
  // Player scale in Glass UI (text.h, TXT_G*), in the same order as the enum.
  { 14, PESO_BOLD    },   // TXT_G14B
  { 16, PESO_BOLD    },   // TXT_G16B
  { 18, PESO_REGULAR },   // TXT_G18R
  { 18, PESO_MEDIUM  },   // TXT_G18M
  { 19, PESO_MEDIUM  },   // TXT_G19M
  { 20, PESO_BOLD    },   // TXT_G20B
  { 20, PESO_MEDIUM  },   // TXT_G20M
  { 21, PESO_BOLD    },   // TXT_G21B
  { 22, PESO_MEDIUM  },   // TXT_G22M
  { 23, PESO_BOLD    },   // TXT_G23B
  { 26, PESO_BOLD    },   // TXT_G26B
  { 28, PESO_BOLD    },   // TXT_G28B
  { 30, PESO_BOLD    },   // TXT_G30B
  { 30, PESO_MEDIUM  },   // TXT_G30M
  { 52, PESO_BOLD    },   // TXT_G52B
  // App log (text.h, TXT_MONO* and TXT_LOG*), in the same order as the enum.
  { 18, PESO_MONO_R  },   // TXT_MONO18
  { 18, PESO_MONO_B  },   // TXT_MONO18B
  { 16, PESO_MONO_R  },   // TXT_MONO16
  { 15, PESO_MONO_R  },   // TXT_MONO15
  { 14, PESO_MONO_R  },   // TXT_MONO14
  { 13, PESO_MONO_R  },   // TXT_MONO13
  { 19, PESO_MONO_R  },   // TXT_MONO19
  { 44, PESO_BOLD    },   // TXT_LOG_N44
  { 35, PESO_BOLD    },   // TXT_LOG_T34 (34 in the CSS; InterDisplay is narrower)
  { 88, PESO_BOLD    },   // TXT_LOG_COD
  { 19, PESO_BOLD    },   // TXT_LOG_19B
  { 18, PESO_BOLD    },   // TXT_LOG_18B
  { 14, PESO_MONO_B  },   // TXT_MONO14B
  { 31, PESO_BOLD    },   // TXT_LOG_T31
  { 51, PESO_BOLD    },   // TXT_NOV_TITULO (mockup 50/700)
  { 28, PESO_REGULAR },   // TXT_G28R
  { 33, PESO_MEDIUM  },   // TXT_V2_MENU
  { 33, PESO_BOLD    },   // TXT_V2_MENU_B
  { 26, PESO_REGULAR },   // TXT_V2_26
  { 54, PESO_BOLD    },   // TXT_V2_TIT
  { 19, PESO_BOLD    },   // TXT_V2_KICK
  { 23, PESO_BOLD    },   // TXT_V2_CHIP
  { 29, PESO_BOLD    },   // TXT_V2_GRUPO
  { 24, PESO_REGULAR },   // TXT_V2_24
  { 34, PESO_MEDIUM  },   // TXT_V2_ROT
  { 28, PESO_REGULAR },   // TXT_V2_28
  { 25, PESO_BOLD    },   // TXT_V2_SEG
  { 42, PESO_BOLD    },   // TXT_V2_INSP
  { 21, PESO_BOLD    },   // TXT_V2_KBD20
  { 19, PESO_BOLD    },   // TXT_V2_KBD18
  { 53, PESO_BOLD    },   // TXT_V2_NUM
  { 172, PESO_BOLD    },   // TXT_V2_NUM150
  { 36, PESO_BOLD    },   // TXT_V2_36B
  { 18, PESO_REGULAR },   // TXT_V2_18
  { 26, PESO_MEDIUM  },   // TXT_V2_LN
  { 26, PESO_BOLD    },   // TXT_V2_LN_B
  { 48, PESO_BOLD    },   // TXT_V2_A3TIT
  { 28, PESO_BOLD    },   // TXT_ILHA_NOME_L (24 + 17 %)
  { 22, PESO_REGULAR },   // TXT_ILHA_SUB_L (19 + 16 %)
  { 17, PESO_REGULAR },   // TXT_ILHA_HORA_L (15 + 13 %)
  { 124, PESO_BOLD   },   // TXT_W20_HERO (mockup 120/800)
  { 24, PESO_BOLD    },   // TXT_W20_24B (24/600)
  { 230, PESO_FINO   },   // TXT_DESC_HORA: numeral of the screensaver clock
  { 41, PESO_BOLD    },   // TXT_V3_NOME
  { 33, PESO_REGULAR },   // TXT_V3_VALOR
  { 29, PESO_BOLD    },   // TXT_V3_CHIP
  { 29, PESO_REGULAR },   // TXT_V3_CHIP_R
  { 36, PESO_BOLD    },   // TXT_V3_DESC
  { 29, PESO_REGULAR },   // TXT_V3_SUB
  { 32, PESO_MEDIUM  },   // TXT_V3_LN
  { 32, PESO_BOLD    },   // TXT_V3_LN_B
  { 32, PESO_BOLD    },   // TXT_V3_GRP
  { 32, PESO_REGULAR },   // TXT_V3_VAL
  { 25, PESO_REGULAR },   // TXT_V3_BEN
  { 26, PESO_BOLD    },   // TXT_V3_PILL
  { 18, PESO_BOLD    },   // TXT_V3_SELO
  { 28, PESO_REGULAR },   // TXT_V3_INSP
  { 28, PESO_BOLD    },   // TXT_V3_INSP_B
  { 26, PESO_BOLD   },   // TXT_DET_META_FORTE (meta fica em 26)
  { 26, PESO_MEDIUM },   // TXT_DET_META_GEN
  { 25, PESO_MEDIUM },   // TXT_TV_ROTULO: item da barra Apple TV (25/500)
  { 24, PESO_BOLD   },   // TXT_TV_SECAO: "STREAMING" em caixa alta (24/700)
  { 24, PESO_REGULAR },  // TXT_HERO_SIN_GRANDE
  { 19, PESO_REGULAR }, { 21, PESO_REGULAR }, { 22, PESO_REGULAR }, { 23, PESO_REGULAR },
  { 24, PESO_REGULAR }, { 25, PESO_REGULAR }, { 26, PESO_REGULAR }, { 27, PESO_REGULAR },
  { 28, PESO_REGULAR }, { 29, PESO_REGULAR }, { 30, PESO_REGULAR }, { 31, PESO_REGULAR },
  { 33, PESO_REGULAR }, { 34, PESO_REGULAR }, { 35, PESO_REGULAR }, { 39, PESO_REGULAR },
  { 20, PESO_REGULAR }, // TXT_SINOPSE_20
  { 58, PESO_BOLD }, { 27, PESO_REGULAR }, { 25, PESO_MEDIUM },
  { 16, PESO_BOLD }, { 17, PESO_REGULAR }, { 16, PESO_REGULAR },
  { 24, PESO_MEDIUM },  // TXT_HERO_META_G
  { 27, PESO_MEDIUM },  // TXT_HERO_META_GG
  { NV_FT_NUV_ROW_TITULO, PESO_BOLD },  // TXT_NUV_ROW_TITULO
};

// BODY AND WEIGHT of a style, for testing and diagnostics (drawing does not use it: it goes straight to the per-style cache).
void txt_estilo_medidas(TxtEstilo estilo, int *corpo, int *peso) {
  int i = (int)estilo;
  if (i < 0 || i >= TXT_NFONTES) i = 0;
  if (corpo) *corpo = ESTILOS[i].corpo;
  if (peso) *peso = ESTILOS[i].peso;
}

// One base per style, shared by measuring and rasterizing. Legacy 100% stays exact.
static float corpoAtual(int style) {
  return pisoCam[camada] ? ui_size_text(ESTILOS[style].corpo, escCam) : ESTILOS[style].corpo;
}

// FALLBACK FOR WHAT INTER DOES NOT HAVE.
//
// Inter covers Latin, and only that. A Japanese title in an actor's filmography (the new person screen shows several) came out as a row of little squares: the font has no glyph and SDL_ttf draws .notdef without complaint. The TV carries /usr/share/fonts/DroidSansFallback.ttf, which covers CJK; we open it ON DEMAND, at the same size as the style, and only for the lines that need it.
//
// It is not a per-glyph fallback (that would mean composing the line character by character and losing kerning): the WHOLE line goes to the fallback when the first non-ASCII character is missing from the main font. A mixed title "Deadpool & ウルヴァリン" would come out entirely in the fallback, which is ugly but readable; that is the rare case, the common one being a line written in a single script.
// One fallback PER SCRIPT. The first version had a single file, chosen as "the CJK one", and an Iranian actress's name stayed in squares: DroidSansFallback has no Arabic. The TV carries a separate file for each writing family, and that is why the choice is by codepoint range.
//
// CJK HAS THREE VARIANTS, and the one that counts is the one of the INTERFACE LANGUAGE: the same hanzi (骨, 直, 値) has a Japanese, a simplified Chinese and a traditional form, and the wrong system font does not give tofu, it gives the drawing of another language. ESC_CJK is the default (Japanese first, which was the only one), and ESC_CJK_SC and ESC_CJK_TC come in when the interface is in simplified/traditional Chinese.
//
// EACH SCRIPT HAS A LIST of fonts (RES_CAND), in order of preference, and the line goes to the first one that draws it WHOLE, or, if none does, to the one that leaves the fewest characters out. The single list used before picked "the first file that exists": LG_Display_JP exists on every LG and does not have 303 of the simplified hanzi, so a Chinese title came out in squares next to DroidSansFallback (which has them).
typedef enum { ESC_CJK, ESC_CJK_SC, ESC_CJK_TC, ESC_ARABE, ESC_TAILANDES, ESC_CIRILICO_ETC, ESC_N } Escrita;
#define RES_CAND 9
static TTF_Font *reservasCam[TXT_NCAM][ESC_N][RES_CAND][TXT_NFONTES];
static unsigned char reservaFalhouCam[TXT_NCAM][ESC_N][RES_CAND][TXT_NFONTES];
#define reservas (reservasCam[camada])
#define reservaFalhou (reservaFalhouCam[camada])
static char caminhoReserva[ESC_N][RES_CAND][512];

// A DECORATIVE codepoint: symbol, arrow, pictograph, emoji, variation selector. It belongs to no writing system, so it cannot decide which font the WHOLE LINE is drawn with.
//
// WHY THIS EXISTS, with Inter's coverage MEASURED and not assumed.
//
// fonteDe sends the whole line to the fallback font when the first non-ASCII character is not in Inter. The rule is right for writing ("Deadpool & ウルヴァリン" comes out readable in DroidSansFallback) and WRONG for symbols. The font names the addons return are full of decoration, and one symbol that Inter lacks was enough for the WHOLE font list to switch to DroidSansFallback, a CJK font: its Latin is heavier and hinted differently, which on screen reads exactly like issue #7, "all the text appears in bold, the information is pixelated". It was also extra work (opening a second font file per style and rasterizing with a much larger font) on a screen that the same report describes as slow.
//
// CHECKED on the three weights of the embedded InterDisplay, with TTF_GlyphIsProvided:
//   HAS      ← ↑ → ↓  •  …  U+2013  U+2014  " '  ★  ▶  ✓  ·
//   DOES NOT ⚡  ⚙  ⭐
// So what knocked the line down were the characters Inter lacks, and "⚡" is the most common one in the names from Torrentio and AIOStreams. The arrows and the "▶" that the interface itself uses in its labels always passed, and they keep passing: this function decides by available glyph, not by codepoint range.
//
// Emoji had the OTHER symptom: fonteDe returned the main font for a codepoint outside the BMP, so "💾" and "🇧🇷" never switched the font of the line, and came out as the .notdef rectangle. Both cases end here.
static int decorativo(Uint32 cp) {
  if (cp >= 0x2000  && cp <= 0x2BFF)  return 1;  // pontuacao, setas, simbolos, dingbats
  if (cp >= 0x2E00  && cp <= 0x2E7F)  return 1;  // pontuacao suplementar
  if (cp >= 0xFE00  && cp <= 0xFE0F)  return 1;  // seletores de variacao
  if (cp >= 0x1F000 && cp <= 0x1FAFF) return 1;  // emoji e pictogramas
  return 0;
}

// Decodes a UTF-8 codepoint and says how many bytes it took. An invalid sequence returns the raw byte with size 1, so the loop never hangs.
static Uint32 decodifica(const unsigned char *p, int *n) {
  if (*p < 0x80) { *n = 1; return *p; }
  if ((*p & 0xE0) == 0xC0 && p[1]) { *n = 2; return (Uint32)((*p & 0x1F) << 6 | (p[1] & 0x3F)); }
  if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { *n = 3;
    return (Uint32)((*p & 0x0F) << 12 | (p[1] & 0x3F) << 6 | (p[2] & 0x3F)); }
  if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { *n = 4;
    return (Uint32)((*p & 0x07) << 18 | (p[1] & 0x3F) << 12 |
                    (p[2] & 0x3F) << 6 | (p[3] & 0x3F)); }
  *n = 1; return *p;
}

// Removes from the line the decorative characters that the main font does NOT have, and only those.
//
// Without this, two bad outputs remained: keep the character and draw the .notdef rectangle (which is what happened with emoji, already today), or switch the font of the whole line (which is what happened with the BMP symbols). Removing is the third way: "⚡ 1080p · 4.2 GB" becomes "1080p · 4.2 GB", in Inter, with no little square.
//
// What the font HAS stays: the en dash, the ellipsis, curly quotes and the "·" itself are in Inter and pass intact. The decision is by available glyph, not by range. Emoji outside the BMP always go: TTF_GlyphIsProvided takes a Uint16 and cannot reach those codepoints, and none of this app's fonts has them.
//
// COST: one pass per line, and it only happens when the line has a byte outside ASCII. The common path exits at the first comparison. The rasterized line is cached by text.c, but the cache KEY is built from the already cleaned text, so this pass runs every frame; that is why the fast exit matters.
static const char *semDecorativoSemGlifo(TTF_Font *fonte, TTF_Font *alt, TTF_Font *alt2,
                                         const char *s, char *dst, size_t tam) {
  const unsigned char *p = (const unsigned char *)s;
  size_t k = 0;
  int algum = 0;
  for (; *p; p++) if (*p >= 0x80) { algum = 1; break; }
  if (!algum) return s;
  // A line longer than the buffer stays as it is. Cutting visible text to fit a buffer of mine would trade a visual defect for lost information.
  if (strlen(s) + 1 > tam) return s;
  p = (const unsigned char *)s;
  while (*p) {
    int n = 1;
    Uint32 cp = decodifica(p, &n);
    int tirar = 0, falta = 0;
    char comum = 0;
    if (cp >= 0x80)
      falta = cp >= 0x10000 || (!TTF_GlyphIsProvided(fonte, (Uint16)cp) &&
                                !(alt && TTF_GlyphIsProvided(alt, (Uint16)cp)) &&
                                !(alt2 && TTF_GlyphIsProvided(alt2, (Uint16)cp)));
    // A STYLIZED LETTER WITHOUT A GLYPH BECOMES THE PLAIN LETTER (#144): "RᴇLᴇAꜱᴇ" comes out as "RELEASE", not as "R▯L▯AS▯" nor as the whole line in the fallback font.
    if (falta) comum = nv_dobra_estilizada(cp);
    if (comum) { dst[k++] = comum; p += n; continue; }
    if (decorativo(cp)) tirar = falta;
    if (!tirar) { int i; for (i = 0; i < n; i++) dst[k++] = (char)p[i]; }
    p += n;
  }
  dst[k] = 0;
  // Double spaces and spaces at the edge are leftovers from what was removed, not part of the text.
  { size_t r = 0, w = 0;
    while (dst[r] == ' ') r++;
    for (; dst[r]; r++) {
      if (dst[r] == ' ' && w && dst[w - 1] == ' ') continue;
      dst[w++] = dst[r];
    }
    while (w && dst[w - 1] == ' ') w--;
    dst[w] = 0; }
  return dst;
}

// Which fallback covers this codepoint. The ranges are the usual Unicode ones; anything that is not Arabic/Hebrew or CJK falls to the third, which is DroidSansFallback (it covers Cyrillic, Greek, Thai and more).
static Escrita escritaDe(Uint32 cp) {
  if (cp >= 0x0590 && cp <= 0x07FF) return ESC_ARABE;       // hebraico + arabe
  if (cp >= 0xFB50 && cp <= 0xFEFF) return ESC_ARABE;       // formas de apresentacao
  if (cp >= 0x0E00 && cp <= 0x0E7F) return ESC_TAILANDES;   // #369: tailandes (tofu antes)
  if (cp >= 0x2E80 && cp <= 0x9FFF) return ESC_CJK;
  if (cp >= 0xAC00 && cp <= 0xD7AF) return ESC_CJK;         // hangul
  if (cp >= 0xF900 && cp <= 0xFAFF) return ESC_CJK;
  if (cp >= 0xFF00 && cp <= 0xFFEF) return ESC_CJK;         // largura total: "（）：～"
  return ESC_CIRILICO_ETC;
}

static int carregarFamilia(TxtFamilia familia);
static void abrirEstiloCamada(TxtFamilia familia, int i);
static void camadaAtualizar(void);
// Compositing target of the subtitle outline (see txt_desenhar_borda).
static GfxMini bordaMini;

// How many characters of the line `s` the font does NOT draw, and the first of them in *primeiro. It counts only what is missing: ASCII never, the DECORATIVE ones the font lacks (arrows, ⚡, emoji: semDecorativoSemGlifo removes them from the line) do not count either, and neither do the stylized letters that nv_dobra_estilizada replaces with the plain one.
// Outside the BMP we do not handle it (TTF_GlyphIsProvided takes a Uint16), as before.
static int faltantes(TTF_Font *fonte, const char *s, Uint32 *primeiro) {
  const unsigned char *p = (const unsigned char *)s;
  int n = 0;
  if (primeiro) *primeiro = 0;
  while (*p) {
    int tam = 1;
    Uint32 cp;
    if (*p < 0x80) { p++; continue; }
    cp = decodifica(p, &tam);
    p += tam;
    if (cp >= 0x10000 || decorativo(cp)) continue;
    if (TTF_GlyphIsProvided(fonte, (Uint16)cp)) continue;
    if (nv_dobra_estilizada(cp)) continue;
    if (!n && primeiro) *primeiro = cp;
    n++;
  }
  return n;
}

// A variante CJK que a INTERFACE pede (ver Escrita).
static Escrita variacaoCjk(void) {
  int lg = ajustes_idioma();
  return lg == IDIOMA_ZHCN ? ESC_CJK_SC : lg == IDIOMA_ZHTW ? ESC_CJK_TC : ESC_CJK;
}

// The fallback font of `e` that draws `s` best, from the writing system's list: the first one that draws everything, or the one that leaves the least out. NULL if none opened.
static TTF_Font *reservaDe(Escrita e, TxtEstilo estilo, const char *s) {
  TTF_Font *melhor = NULL;
  int menos = 0x7fffffff;
  for (int c = 0; c < RES_CAND && caminhoReserva[e][c][0]; c++) {
    TTF_Font *f = reservas[e][c][estilo];
    int falta;
    if (!f && !reservaFalhou[e][c][estilo]) {
      f = reservas[e][c][estilo] = TTF_OpenFont(caminhoReserva[e][c],
                                                (int)(corpoAtual(estilo) * ESC_T + 0.5f));
      if (!f) reservaFalhou[e][c][estilo] = 1;
    }
    if (!f) continue;
    falta = faltantes(f, s, NULL);
    if (!falta) return f;
    if (falta < menos) { menos = falta; melhor = f; }
  }
  return melhor;
}

// MEMORY OF THE CHOICE. fonteDe runs for EACH line of EACH frame (linhaFamilia calls it twice, the width measure two more times). Since the choice looks at ALL the characters, not just the first non-ASCII one, the cost of an accented line is one TTF_GlyphIsProvided per character, per call. On an ARM TV with 300 lines on screen that is tens of thousands of queries per frame. The answer only changes with the font (family, style), with the CJK variant (interface language) and with the text, so it fits in a direct table keyed by the text hash, like the i18n one. Pure ASCII does not even enter: it exits in the scan.
#define FD_MEM 512
static struct { unsigned long long h; unsigned n; unsigned char fam, estilo, var, cam; TTF_Font *f; } fdMem[FD_MEM];
// MEASURED WIDTH, STORED (#191). larguraLinha (below) is TTF_SizeUTF8, which passes the whole text through HarfBuzz. txt_bloco measures EACH prefix of EACH paragraph, and txt_linha_corta measures each cut, on every frame. Native costs little; on the Samsung's WASM it was the whole frame: a Chrome profile (4x slower) on the login screen with the news panel, 88% of the time in larguraLinha -> hb_shape, c-max 20 ms against 3 ms of 1.5.3 (which measured through the rasterized and stored line). On the TV (QE65Q80A, record 11855) c-max 300 ms and 3-5 FPS. The answer only changes with the text, the font and the CJK variant, and the table is forgotten together with fonteDe's.
#define LG_MEM 4096
#define LG_VIAS 4
static struct { unsigned long long h; unsigned n; unsigned char fam, estilo, enf, var, ok, cam; int w; unsigned uso; } lgMem[LG_MEM];
static unsigned lgRelogio;
// COVERAGE OF THE ARABIC PRESENTATION FORMS (bidi.c). One bit per codepoint of FB50-FEFF, per font: "already asked" and "has it". Keyed by the font pointer, and forgotten together with the other tables (the font may be closed and reopened).
#define AR_INI 0xFB50u
#define AR_N   (0xFF00u - AR_INI)
#define AR_FONTES 8
static struct { TTF_Font *f; unsigned char viu[(AR_N + 7) / 8], tem[(AR_N + 7) / 8]; } arMem[AR_FONTES];
static TTF_Font *arLogada;
static void fdEsquecer(void) { memset(fdMem, 0, sizeof fdMem); memset(lgMem, 0, sizeof lgMem); memset(arMem, 0, sizeof arMem); arLogada = NULL; }

// Font with which the line `s` must be drawn. Returns the main one when it covers the line, which is the case for the vast majority of lines.
//
// THE WHOLE LINE changes font when ANY character is missing (not just the first non-ASCII one, as it was): "OK · 再生" starts with a "·", which Inter has, and the first-character test let the rest be drawn in squares. Order of the switch:
//   1. the EMBEDDED Inter, if the chosen family is not Inter and it draws everything. It covers extended Latin, Vietnamese (stacks of diacritics), Greek and Cyrillic in the three weights (checked by tools/idiomas.py), and it is the only font that exists on EVERY platform, including the Samsung WASM, which has no system font at all. Before that, Montserrat/Roboto without Greek or Atkinson without Vietnamese/Cyrillic went to the system fallback, which does not exist in WASM.
//   2. the fallback list of the writing system of the first character that Inter does not have either (Japanese/Chinese/Hangul, Arabic, the rest); then the TV's system fonts; and last, the embedded CJK (DroidSansFallback-Subset.ttf).
static TTF_Font *fonteDeLento(TxtFamilia familia, TxtEstilo estilo, const char *s,
                              TTF_Font *principal);
// Subtitle slots need only one size each. The interface uses several styles
// in the same frame, so keep its faces per style and scale, opened lazily.
// FreeType reads the private file lazily; no extra font-byte copies are kept.
static struct { TTF_Font *face; int corpo; } importadas[TXT_NCAM][2];
static struct { TTF_Font *face; int corpo; } interfaceImportada[TXT_NCAM][TXT_NFONTES];
static unsigned importadasRevisao;
static int familiaImportada(TxtFamilia f) {
  return f == TXT_FAMILIA_IMPORTADA1 || f == TXT_FAMILIA_IMPORTADA2 || f == TXT_FAMILIA_IMPORTADA_UI;
}
static void importadasFechar(int k) {
  for (int i = 0; i < TXT_NFONTES; i++) {
    if (interfaceImportada[k][i].face) TTF_CloseFont(interfaceImportada[k][i].face);
    memset(&interfaceImportada[k][i], 0, sizeof interfaceImportada[k][i]);
  }
  for (int slot = 0; slot < 2; slot++) {
    if (importadas[k][slot].face) TTF_CloseFont(importadas[k][slot].face);
    memset(&importadas[k][slot], 0, sizeof importadas[k][slot]);
  }
}
static void importadasAtualizar(void) {
  unsigned rev = legfontes_revisao();
  if (rev == importadasRevisao) return;
  for (int k = 0; k < TXT_NCAM; k++) importadasFechar(k);
  importadasRevisao = rev;
  arabeBoldFechar();
  limparCacheTexto(); fdEsquecer();
}
static TTF_Font *importadaDe(TxtFamilia familia, TxtEstilo estilo) {
  int ui = familia == TXT_FAMILIA_IMPORTADA_UI;
  int slot = ui ? LEGFONTE_INTERFACE : familia == TXT_FAMILIA_IMPORTADA2;
  int corpo = (int)(corpoAtual(estilo) * ESC_T + 0.5f);
  importadasAtualizar();
  if (ui) {
    // Keep the diagnostic log's fixed-width columns aligned.
    if (ESTILOS[estilo].peso == PESO_MONO_R || ESTILOS[estilo].peso == PESO_MONO_B) return NULL;
    if (corpo != interfaceImportada[camada][estilo].corpo) {
      const char *caminho = legfontes_caminho(slot);
      if (!caminho) return NULL;
      if (interfaceImportada[camada][estilo].face) TTF_CloseFont(interfaceImportada[camada][estilo].face);
      TTF_Font *f = TTF_OpenFont(caminho, corpo);
      if (f && ESTILOS[estilo].peso == PESO_BOLD) TTF_SetFontStyle(f, TTF_STYLE_BOLD);
      interfaceImportada[camada][estilo].face = f;
      interfaceImportada[camada][estilo].corpo = corpo;
      arabeBoldFechar(); fdEsquecer();
    }
    return interfaceImportada[camada][estilo].face;
  }
  const char *caminho = legfontes_caminho(slot);
  if (!caminho) return NULL;
  if (corpo != importadas[camada][slot].corpo) {
    if (importadas[camada][slot].face) TTF_CloseFont(importadas[camada][slot].face);
    importadas[camada][slot].face = TTF_OpenFont(caminho, corpo);
    importadas[camada][slot].corpo = corpo;
    arabeBoldFechar(); fdEsquecer();
  }
  return importadas[camada][slot].face;
}
static TTF_Font *fonteDe(TxtFamilia familia, TxtEstilo estilo, const char *s) {
  TTF_Font *principal = NULL, *r;
  if (familiaImportada(familia)) {
    principal = importadaDe(familia, estilo);
    if (principal) return fonteDeLento(familia, estilo, s, principal);
  }
  if (familia < TXT_FAMILIA_INTER || familia >= TXT_FAMILIA_N)
    familia = TXT_FAMILIA_INTER;
  if (!fontes[familia][estilo] && !familiaTentada[familia])
    carregarFamilia(familia);
  if (!fontes[familia][estilo] && familiaCarregada[familia])
    abrirEstiloCamada(familia, estilo);
  if (!fontes[familia][estilo]) {
    if (familia == fonteInterface && !avisoFallback[familia]) {
      printf("fonte de interface %s indisponivel; usando %s\n",
             TXT_FAMILIAS_PT[familia], TXT_FAMILIAS_PT[fonteInterfaceFallback]);
      avisoFallback[familia] = 1;
    }
    familia = familiaCarregada[familia] ? familia : fonteInterfaceFallback;
    if (!fontes[familia][estilo] && familiaCarregada[familia])
      abrirEstiloCamada(familia, estilo);
    if (!fontes[familia][estilo]) familia = TXT_FAMILIA_INTER;
    if (!fontes[familia][estilo] && familiaCarregada[familia])
      abrirEstiloCamada(familia, estilo);
  }
  principal = fontes[familia][estilo];
  if (!principal) return NULL;
  unsigned long long h = 1469598103934665603ull;
  unsigned n = 0, slot;
  { const unsigned char *p = (const unsigned char *)s;
    while (*p && *p < 0x80) p++;
    if (!*p) return principal;              // ASCII puro: o caminho de quase toda linha
    for (p = (const unsigned char *)s; *p; p++, n++) { h ^= *p; h *= 1099511628211ull; } }
  slot = (unsigned)(h % FD_MEM);
  { const unsigned char var = (unsigned char)variacaoCjk();
    if (fdMem[slot].f && fdMem[slot].h == h && fdMem[slot].n == n && fdMem[slot].fam == familia &&
        fdMem[slot].estilo == estilo && fdMem[slot].var == var && fdMem[slot].cam == camada)
      return fdMem[slot].f;
    r = fonteDeLento(familia, estilo, s, principal);
    fdMem[slot].h = h; fdMem[slot].n = n; fdMem[slot].fam = (unsigned char)familia;
    fdMem[slot].estilo = (unsigned char)estilo; fdMem[slot].var = var; fdMem[slot].f = r;
    fdMem[slot].cam = (unsigned char)camada;
    return r; }
}

// The choice itself (see fonteDe), for a line with a non-ASCII character.
static TTF_Font *fonteDeLento(TxtFamilia familia, TxtEstilo estilo, const char *s,
                              TTF_Font *principal) {
  Uint32 cp = 0;
  Escrita e;
  TTF_Font *r;
  if (!faltantes(principal, s, &cp)) return principal;
  if (familia != TXT_FAMILIA_INTER) {
    if (!fontes[TXT_FAMILIA_INTER][estilo] && !familiaTentada[TXT_FAMILIA_INTER])
      carregarFamilia(TXT_FAMILIA_INTER);
    if (!fontes[TXT_FAMILIA_INTER][estilo] && familiaCarregada[TXT_FAMILIA_INTER])
      abrirEstiloCamada(TXT_FAMILIA_INTER, estilo);
    r = fontes[TXT_FAMILIA_INTER][estilo];
    if (r) {
      Uint32 cpInter = 0;
      if (!faltantes(r, s, &cpInter)) return r;
      cp = cpInter;
    }
  }
  if (!cp) return principal;
  e = escritaDe(cp);
  if (e == ESC_CJK) e = variacaoCjk();
  r = reservaDe(e, estilo, s);
  return r ? r : principal;
}

typedef struct { TTF_Font *f; int slot; } ArCtx;
static int arTemGlifo(unsigned cp, void *u) {
  ArCtx *c = (ArCtx *)u;
  unsigned i;
  if (!c->f || cp < AR_INI || cp >= 0xFF00u) return 1;
  i = cp - AR_INI;
  if (!(arMem[c->slot].viu[i >> 3] & (1u << (i & 7)))) {
    arMem[c->slot].viu[i >> 3] |= (unsigned char)(1u << (i & 7));
    if (TTF_GlyphIsProvided(c->f, (Uint16)cp)) arMem[c->slot].tem[i >> 3] |= (unsigned char)(1u << (i & 7));
  }
  return (arMem[c->slot].tem[i >> 3] >> (i & 7)) & 1;
}

// The arTemGlifo context for the font `f` (the one that draws Arabic): one arMem slot per font. Logs once per FAMILY if the join is enabled.
static void arCtxDe(TTF_Font *f, ArCtx *c) {
  int i, livre = -1;
  c->f = f; c->slot = 0;
  if (!f) return;
  for (i = 0; i < AR_FONTES; i++) {
    if (arMem[i].f == f) { c->slot = i; livre = -2; break; }
    if (!arMem[i].f && livre == -1) livre = i;
  }
  if (livre != -2) {
    if (livre < 0) { livre = 0; memset(&arMem[0], 0, sizeof arMem[0]); }
    arMem[livre].f = f; c->slot = livre;
  }
  // One line per FAMILY, not per font switch: each size is its own TTF_Font, and alternating between them repeated the line 113 times in a 200 KB log (Samsung, 05/10/2026).
  if (arLogada != f) {
    const char *nome = TTF_FontFaceFamilyName(f);
    static char familiaLogada[64];
    arLogada = f;
    if (strcmp(familiaLogada, nome ? nome : "?")) {
      snprintf(familiaLogada, sizeof familiaLogada, "%s", nome ? nome : "?");
      if (arTemGlifo(0xFEFB, c) && arTemGlifo(0xFEE1, c) && arTemGlifo(0xFEB3, c))
        printf("[bidi] arabic: shaping on (font %s)\n", nome ? nome : "?");
      else
        printf("[bidi] arabic: reorder only, font %s lacks presentation forms\n", nome ? nome : "?");
    }
  }
}

// Does it have letters of a right-to-left script (Hebrew, Arabic, presentation forms)? Only then does the text go through bidi.
static int temRtl(const char *s) {
  const unsigned char *p = (const unsigned char *)s;
  while (*p) {
    int n = 1;
    Uint32 cp;
    if (*p < 0x80) { p++; continue; }
    cp = decodifica(p, &n);
    p += n;
    if ((cp >= 0x0590 && cp <= 0x08FF) || (cp >= 0xFB1D && cp <= 0xFDFF) ||
        (cp >= 0xFE70 && cp <= 0xFEFC)) return 1;
  }
  return 0;
}

// Direction and format controls that TMDB and the addons send in the middle of Arabic text (LRM/RLM, LRE..RLO/PDF, isolates, ALM, BOM). No font in this app has a glyph for almost all of them: they came out as the little square "next to the sentence". bidi.c does not implement embedding, so they would not help the order either.
// The EMBEDDING ones (LRE..RLO/PDF, isolates) and the BOM come out before bidi. The MARKS (LRM, RLM, ALM) go into it as strong letters, which "John Wick‎ (2014)" depends on, and come out afterwards, together with ZWJ/ZWNJ.
static int formatoInvisivel(Uint32 cp) {
  return (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069) || cp == 0xFEFF;
}
static int marcaInvisivel(Uint32 cp) {
  return cp == 0x200C || cp == 0x200D || cp == 0x200E || cp == 0x200F || cp == 0x061C;
}

// RTL TEXT IN VISUAL ORDER, FOR EVERY LINE (TMDB, addons, subtitles). The SDL_ttf of the .tpk 4/5 (2.22, without HarfBuzz) draws one codepoint at a time from left to right: the synopsis, cast and meta in Arabic came out with the letters loose and backwards. Before, only the subtitle went through bidi.c; now linhaFamilia and the measure go through here, so every path (txt_linha, the ellipsis cut, txt_bloco) gets the same treatment. The wrapping and the cut stay on the LOGICAL text, line by line, as bidi.h asks.
// Latin (no RTL letters) returns its own `s`, byte for byte identical.
static const char *visualDe(TTF_Font *f, const char *s, char *dst, size_t tam) {
  char tmp[1024];
  size_t k = 0;
  const unsigned char *p;
  ArCtx c;
  int r;
  if (!temRtl(s) || strlen(s) >= sizeof tmp) return s;
  for (p = (const unsigned char *)s; *p;) {
    int n = 1;
    Uint32 cp = decodifica(p, &n);
    if (!formatoInvisivel(cp)) { memcpy(tmp + k, p, (size_t)n); k += (size_t)n; }
    p += n;
  }
  tmp[k] = 0;
  arCtxDe(f, &c);
  r = bidi_visual_utf8_ex(tmp, dst, tam, c.f ? arTemGlifo : NULL, &c);
  if (r < 0) return s;
  // As marcas ja fizeram o seu trabalho (juncao, direcao); desenhadas, viram caixa.
  { char *w = dst; const unsigned char *q = (const unsigned char *)dst;
    while (*q) {
      int n = 1;
      Uint32 cp = decodifica(q, &n);
      if (!marcaInvisivel(cp)) { memmove(w, q, (size_t)n); w += n; }
      q += n;
    }
    *w = 0; }
  return dst;
}

// Subtitle line, already wrapped. This is where the subtitle used to get its visual order. Since linhaFamilia does this for EVERY line (visualDe), applying it again would reverse the text a second time. The copy stays so that callers (player.c, legendasui.c) do not change.
int txt_bidi_legenda(TxtFamilia familia, TxtEstilo estilo, const char *in, char *out, size_t tam) {
  size_t n;
  (void)familia; (void)estilo;
  if (!tam) return 0;
  n = in ? strlen(in) : 0;
  if (n >= tam) {
    n = tam - 1;
    while (n && ((unsigned char)in[n] & 0xC0) == 0x80) n--;
  }
  if (n) memcpy(out, in, n);
  out[n] = 0;
  return 0;
}

// Which font would draw the line, as text: "principal", "inter" (the embedded Inter in place of the chosen family) or "reserva:<script>:<file>". NULL if no font loaded. It exists for the test and the diagnostics: the result of fonteDe only shows up on screen, and a .notdef square cannot be measured.
const char *txt_fonte_da_linha(TxtFamilia familia, TxtEstilo estilo, const char *s) {
  static char buf[640];
  static const char *NOME[ESC_N] = { "CJK", "CJK-sc", "CJK-tc", "arabe", "tailandes", "resto" };
  camadaAtualizar();
  TTF_Font *f = (s && estilo >= 0 && estilo < TXT_NFONTES) ? fonteDe(familia, estilo, s) : NULL;
  if (!f) return NULL;
  for (int fam = 0; fam < TXT_FAMILIA_N; fam++)
    if (fontes[fam][estilo] == f)
      return fam == (int)familia || familia < 0 || familia >= TXT_FAMILIA_N ? "principal" : "inter";
  for (int e = 0; e < ESC_N; e++)
    for (int c = 0; c < RES_CAND; c++)
      if (reservas[e][c][estilo] == f) {
        snprintf(buf, sizeof buf, "reserva:%s:%s", NOME[e], caminhoReserva[e][c]);
        return buf;
      }
  return "principal";
}

static TTF_Font *fonteLegendaDe(TxtEstilo estilo, const char *s,
                                TxtFamilia familia) {
  if (familia == TXT_FAMILIA_LG && estilo >= TXT_LEG_50 && estilo <= TXT_LEG_300) {
    int i = estilo - TXT_LEG_50;
    if (!fontesLegendaLG[i] && !tentouLegendaLG[i]) {
      tentouLegendaLG[i] = 1;
#ifdef NV_ANDROID
      fontesLegendaLG[i] = TTF_OpenFont("/system/fonts/Roboto-Regular.ttf",
#else
      fontesLegendaLG[i] = TTF_OpenFont("/usr/share/fonts/LG_Display-Regular.ttf",
#endif
          (int)(corpoAtual(estilo) * ESC_T + 0.5f));
      if (!fontesLegendaLG[i] && !avisoFallback[TXT_FAMILIA_LG]) {
        printf("fonte de legenda LG Display indisponivel; usando fallback\n");
        avisoFallback[TXT_FAMILIA_LG] = 1;
      }
    }
    // #369: the subtitle's LG Display/Roboto has no Thai (nor Arabic nor CJK); a line with a glyph it does not draw goes to the fallback by script.
    if (fontesLegendaLG[i] && !faltantes(fontesLegendaLG[i], s, NULL)) return fontesLegendaLG[i];
  }
  return fonteDe(familia, estilo, s);
}

// SUBTITLE BOLD WITH THE REAL BOLD FACE. The subtitle sheet turns bold on with TTF_STYLE_BOLD over the Regular face. Neither the SDL_ttf of the C9 (2.0.14, /usr/lib: no FT_*Embolden among the symbols it loads) nor the 2.24 of the Mac embolden the outline: the synthetic bold comes out of the already rasterized BITMAP, the glyph thickens ONLY horizontally and the antialias ramp disappears (tests/legenda_negrito_shot.c). Measured in Montserrat 36 px ("Nao depois do que aconteceu no vale."): 789 px wide against 718 for Montserrat-Bold (+9.9%, the "stretched subtitle"), an edge ramp of 1.20 px against 1.55, and 26% intermediate edge pixels against 35% (the "pixelated subtitle"). Where the family ships the Bold file, the bold line uses THAT face, opened on demand over the bytes already read and at the same size. LG Display, Droid and the fallbacks (CJK, Arabic) do not have the file and stay on the synthetic one.
static TTF_Font  *fontesNegCam[TXT_NCAM][TXT_FAMILIA_N][TXT_LEG_N];
static SDL_RWops *rwNegCam[TXT_NCAM][TXT_FAMILIA_N][TXT_LEG_N];
static unsigned char tentouNegCam[TXT_NCAM][TXT_FAMILIA_N][TXT_LEG_N];

static void fecharNegrito(int c, int f) {
  for (int i = 0; i < TXT_LEG_N; i++) {
    if (fontesNegCam[c][f][i]) TTF_CloseFont(fontesNegCam[c][f][i]);
    if (rwNegCam[c][f][i]) SDL_FreeRW(rwNegCam[c][f][i]);
    fontesNegCam[c][f][i] = NULL; rwNegCam[c][f][i] = NULL; tentouNegCam[c][f][i] = 0;
  }
}

// #440: equal sizes do not guarantee equal heights between faces. For Arabic, compare the isolated mim that bidi.c draws; for the families, the ascent.
static int corpoNegrito(TTF_Font *regular, TTF_Font *bold, int corpo, Uint16 glifo) {
  int r = TTF_FontAscent(regular), b = TTF_FontAscent(bold);
  int rmin, rmax, bmin, bmax;
  if (glifo && TTF_GlyphIsProvided(regular, glifo) && TTF_GlyphIsProvided(bold, glifo) &&
      TTF_GlyphMetrics(regular, glifo, NULL, NULL, &rmin, &rmax, NULL) == 0 &&
      TTF_GlyphMetrics(bold, glifo, NULL, NULL, &bmin, &bmax, NULL) == 0) {
    r = rmax - rmin; b = bmax - bmin;
  }
  return r > 0 && b > 0 ? (corpo * r + b / 2) / b : corpo;
}

// The Bold face that replaces the TTF_STYLE_BOLD of `fonte`, or NULL (the synthetic one stays). Only when `fonte` is the family's main face in that style.
static TTF_Font *fonteNegritoReal(TxtFamilia familia, TxtEstilo estilo, TTF_Font *fonte) {
  int i = estilo - TXT_LEG_50;
  if (familia < TXT_FAMILIA_INTER || familia >= TXT_FAMILIA_N ||
      familia == TXT_FAMILIA_LG || familia == TXT_FAMILIA_DROID) return NULL;
  if (estilo < TXT_LEG_50 || estilo > TXT_LEG_300 || ESTILOS[estilo].peso == PESO_BOLD) return NULL;
  if (!fonte || fonte != fontes[familia][estilo]) return NULL;
  if (!bytesPeso[familia][PESO_BOLD] ||
      bytesPeso[familia][PESO_BOLD] == bytesPeso[familia][PESO_REGULAR]) return NULL;
  if (!fontesNegCam[camada][familia][i] && !tentouNegCam[camada][familia][i]) {
    SDL_RWops *rw = SDL_RWFromConstMem(bytesPeso[familia][PESO_BOLD], (int)tamPeso[familia][PESO_BOLD]);
    tentouNegCam[camada][familia][i] = 1;
    if (rw) {
      int corpo = (int)(corpoAtual(estilo) * ESC_T + 0.5f);
      TTF_Font *bold = TTF_OpenFontRW(rw, 0, corpo);
      int ajustado = bold ? corpoNegrito(fonte, bold, corpo, 0) : corpo;
      if (bold && ajustado != corpo && ajustado >= 4) {
        TTF_CloseFont(bold);
        SDL_RWseek(rw, 0, RW_SEEK_SET);
        bold = TTF_OpenFontRW(rw, 0, ajustado);
      }
      fontesNegCam[camada][familia][i] = bold;
      if (fontesNegCam[camada][familia][i]) {
        rwNegCam[camada][familia][i] = rw;
        // Once per family/size: the proof on the TV that the bold came from the Bold face and not from the SDL_ttf blur.
        printf("[leg] negrito: face Bold real de %s, %d px (nao TTF_STYLE_BOLD)\n",
               TXT_FAMILIAS_PT[familia], ajustado);
        fflush(stdout);
      } else SDL_FreeRW(rw);
    }
  }
  return fontesNegCam[camada][familia][i];
}

// The font and the TTF style of an emphasized line: it swaps the Regular for the real Bold when there is one, and removes the bold bit from it (the face is already bold).
static TTF_Font *fonteComEnfase(TxtFamilia familia, TxtEstilo estilo, TTF_Font *fonte,
                                int enfase, int *estiloTtf) {
  int novo = TTF_GetFontStyle(fonte);
  if (enfase & TXT_ENF_NEGRITO) {
    TTF_Font *real = fonteNegritoReal(familia, estilo, fonte);
    if (real) { fonte = real; novo = TTF_GetFontStyle(fonte); }
    else novo |= TTF_STYLE_BOLD;
  }
  if (enfase & TXT_ENF_ITALICO) novo |= TTF_STYLE_ITALIC;
  *estiloTtf = novo;
  return fonte;
}

// The TTF bits of an emphasis, for the run fonts (see renderCorridas).
static int enfaseTtf(int enfase) {
  return ((enfase & TXT_ENF_NEGRITO) ? TTF_STYLE_BOLD : 0) |
         ((enfase & TXT_ENF_ITALICO) ? TTF_STYLE_ITALIC : 0);
}

static void liberarFamilia(TxtFamilia familia) {
  fdEsquecer();
  for (int c = 0; c < TXT_NCAM; c++) fecharNegrito(c, familia);
  for (int c = 0; c < TXT_NCAM; c++)
    for (int i = 0; i < TXT_NFONTES; i++) {
      if (fontesCam[c][familia][i]) TTF_CloseFont(fontesCam[c][familia][i]);
      fontesCam[c][familia][i] = NULL;
      if (rwFonteCam[c][familia][i]) SDL_FreeRW(rwFonteCam[c][familia][i]);
      rwFonteCam[c][familia][i] = NULL;
    }
  for (int p = 0; p < 3; p++) {
    if (donoPeso[familia][p]) free(bytesPeso[familia][p]);
    bytesPeso[familia][p] = NULL;
    tamPeso[familia][p] = 0;
    donoPeso[familia][p] = 0;
  }
  familiaCarregada[familia] = 0;
}

// Each family reads only its three files, and only when a line starts using that family. The dozens of TTF_Font per size are opened over the same in-memory buffers; the TV does not reread each file for each style.
static int carregarFamilia(TxtFamilia familia) {
  if (familia < TXT_FAMILIA_INTER || familia >= TXT_FAMILIA_N) return 0;
  if (familiaCarregada[familia]) return 1;
  if (familiaTentada[familia]) return 0;
  familiaTentada[familia] = 1;
  for (int p = 0; p < 3; p++) {
    int j;
    for (j = 0; j < p; j++)
      if (!strcmp(caminhoPeso[familia][p], caminhoPeso[familia][j])) break;
    if (j < p) {
      bytesPeso[familia][p] = bytesPeso[familia][j];
      tamPeso[familia][p] = tamPeso[familia][j];
      continue;
    }
    bytesPeso[familia][p] = lerTudo(caminhoPeso[familia][p], &tamPeso[familia][p]);
    donoPeso[familia][p] = bytesPeso[familia][p] != NULL;
    if (!bytesPeso[familia][p]) {
      printf("fonte %s indisponivel: %s\n", TXT_FAMILIAS_PT[familia],
             caminhoPeso[familia][p]);
      liberarFamilia(familia);
      familiaTentada[familia] = 1;
      return 0;
    }
  }
  for (int i = 0; i < TXT_NFONTES; i++) {
    int peso = ESTILOS[i].peso;
    const unsigned char *buf;
    size_t tam;
    SDL_RWops *rw;
    if (peso >= PESO_MONO_R) {
      int m = peso - PESO_MONO_R;
      if (!monoTentada[m]) {
        monoTentada[m] = 1;
        bytesMono[m] = lerTudo(caminhoMono[m], &tamMono[m]);
        if (!bytesMono[m]) printf("fonte mono indisponivel: %s\n", caminhoMono[m]);
      }
      if (bytesMono[m]) { buf = bytesMono[m]; tam = tamMono[m]; }
      else { peso = m == 1 ? PESO_BOLD : PESO_REGULAR; buf = bytesPeso[familia][peso]; tam = tamPeso[familia][peso]; }
    } else { buf = bytesPeso[familia][peso]; tam = tamPeso[familia][peso]; }
    rw = SDL_RWFromConstMem(buf, (int)tam);
    fontes[familia][i] = rw
      ? TTF_OpenFontRW(rw, 0, (int)(corpoAtual(i) * ESC_T + 0.5f))
      : NULL;
    rwFonte[familia][i] = rw;
    if (!fontes[familia][i]) {
      if (rw) SDL_FreeRW(rw);
      rwFonte[familia][i] = NULL;
      printf("TTF_OpenFont %s: %s\n", TXT_FAMILIAS_PT[familia], TTF_GetError());
      liberarFamilia(familia);
      familiaTentada[familia] = 1;
      return 0;
    }
    // Legacy system fonts do not carry faces for every weight.
    if ((familia == TXT_FAMILIA_LG || familia == TXT_FAMILIA_DROID) &&
        peso == PESO_BOLD)
      TTF_SetFontStyle(fontes[familia][i], TTF_STYLE_BOLD);
  }
  familiaCarregada[familia] = 1;
  printf("fonte: %s (%d estilos, 3 arquivos)\n", TXT_FAMILIAS_PT[familia], TXT_NFONTES);
  return 1;
}

// A style of the CURRENT layer, opened over the bytes already read from the family. This is the path for the enlarged layer (which is born empty) and for a family loaded first inside it. Failing here only leaves the style without a font (fonteDe falls back); it never brings the family down.
static void abrirEstiloCamada(TxtFamilia familia, int i) {
  int peso = ESTILOS[i].peso;
  const unsigned char *buf;
  size_t tam;
  SDL_RWops *rw;
  // The registry's mono: the same bytes carregarFamilia read (or, without the file, the family's Regular/Bold, as there).
  if (peso >= PESO_MONO_R) {
    int m = peso - PESO_MONO_R;
    if (bytesMono[m]) { buf = bytesMono[m]; tam = tamMono[m]; }
    else { peso = m == 1 ? PESO_BOLD : PESO_REGULAR; buf = bytesPeso[familia][peso]; tam = tamPeso[familia][peso]; }
  } else { buf = bytesPeso[familia][peso]; tam = tamPeso[familia][peso]; }
  if (!buf) return;
  rw = SDL_RWFromConstMem(buf, (int)tam);
  if (!rw) return;
  fontes[familia][i] = TTF_OpenFontRW(rw, 0, (int)(corpoAtual(i) * ESC_T + 0.5f));
  if (!fontes[familia][i]) { SDL_FreeRW(rw); return; }
  rwFonte[familia][i] = rw;
  if ((familia == TXT_FAMILIA_LG || familia == TXT_FAMILIA_DROID) && peso == PESO_BOLD)
    TTF_SetFontStyle(fontes[familia][i], TTF_STYLE_BOLD);
}

// Closes everything that the enlarged layer opened and forgets its lines: the factor changed (the setting was swapped) and the fonts of that size no longer serve.
static void fecharCamadaAmpliada(int k) {
  char pre[16];
  size_t np;
  if (k <= 0 || k >= TXT_NCAM) return;
  importadasFechar(k);
  for (int f = 0; f < TXT_FAMILIA_N; f++)
    for (int i = 0; i < TXT_NFONTES; i++) {
      if (fontesCam[k][f][i]) TTF_CloseFont(fontesCam[k][f][i]);
      fontesCam[k][f][i] = NULL;
      if (rwFonteCam[k][f][i]) SDL_FreeRW(rwFonteCam[k][f][i]);
      rwFonteCam[k][f][i] = NULL;
    }
  for (int f = 0; f < TXT_FAMILIA_N; f++) fecharNegrito(k, f);
  for (int i = 0; i < TXT_LEG_N; i++) {
    if (fontesLegendaLGCam[k][i]) TTF_CloseFont(fontesLegendaLGCam[k][i]);
    fontesLegendaLGCam[k][i] = NULL;
  }
  memset(tentouLegendaLGCam[k], 0, sizeof tentouLegendaLGCam[k]);
  for (int e = 0; e < ESC_N; e++)
    for (int c = 0; c < RES_CAND; c++)
      for (int i = 0; i < TXT_NFONTES; i++)
        if (reservasCam[k][e][c][i]) { TTF_CloseFont(reservasCam[k][e][c][i]); reservasCam[k][e][c][i] = NULL; }
  memset(reservaFalhouCam[k], 0, sizeof reservaFalhouCam[k]);
  // Remove only this factor and floor policy from the text cache.
  snprintf(pre, sizeof pre, "E%dF%d:", (int)(escCamSlot[k] * 100.0f + 0.5f), pisoCam[k]);
  np = strlen(pre);
  for (int i = 0; i < MAX_LINHAS; i++)
    if (cache[i].ocupado && escCamSlot[k] > 0.0f && !strncmp(cache[i].chave, pre, np)) {
      if (cache[i].linha.tex) {
        gfx_tex_esquecer(cache[i].linha.tex);
        glDeleteTextures(1, &cache[i].linha.tex);
      }
      memset(&cache[i], 0, sizeof cache[i]);
    }
  escCamSlot[k] = 0.0f;
  fdEsquecer();
}

// Which layer applies now: the slot of the gfx factor (gfx_escala). Cheap, one comparison per slot, and called at the entry of whoever rasterizes, measures or draws.
static void camadaAtualizar(void) {
  float e = gfx_escala();
  int floor = e < 1 && gfx_escala_ui() < 1;
  int k, livre = -1, velha = 1;
  if (e == 1.0f) { camada = 0; return; }
  if (camada > 0 && escCamSlot[camada] == e && pisoCam[camada] == floor) { usoCam[camada] = ++relogioCam; return; }
  for (k = 1; k < TXT_NCAM; k++) {
    if (escCamSlot[k] == e && pisoCam[k] == floor) { camada = k; usoCam[k] = ++relogioCam; return; }
    if (escCamSlot[k] <= 0.0f && livre < 0) livre = k;
    if (usoCam[k] < usoCam[velha]) velha = k;
  }
  // New factor: a free slot, or the least used one (closed before reuse).
  k = livre > 0 ? livre : velha;
  if (livre < 0) fecharCamadaAmpliada(k);
  escCamSlot[k] = e;
  pisoCam[k] = floor;
  usoCam[k] = ++relogioCam;
  camada = k;
}

int txt_iniciar(const char *dirRecursos, float escala) {
  if (escala < 0.5f) escala = 1.0f;
  escalaTxt = escala;
  if (TTF_Init() != 0) { printf("TTF_Init: %s\n", TTF_GetError()); return 0; }
  char base[512] = "";
  if (dirRecursos && *dirRecursos) snprintf(base, sizeof base, "%s/", dirRecursos);
  else {
    char *bp = SDL_GetBasePath();
    if (bp) { snprintf(base, sizeof base, "%s", bp); SDL_free(bp); }
  }

  snprintf(caminhoPeso[TXT_FAMILIA_INTER][0], 512, "%sfonts/InterDisplay-Regular.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_INTER][1], 512, "%sfonts/InterDisplay-Medium.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_INTER][2], 512, "%sfonts/InterDisplay-Bold.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_MONTSERRAT][0], 512, "%sfonts/Montserrat-Regular.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_MONTSERRAT][1], 512, "%sfonts/Montserrat-Medium.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_MONTSERRAT][2], 512, "%sfonts/Montserrat-Bold.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_ROBOTO][0], 512, "%sfonts/Roboto-Regular.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_ROBOTO][1], 512, "%sfonts/Roboto-Medium.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_ROBOTO][2], 512, "%sfonts/Roboto-Bold.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_ATKINSON][0], 512, "%sfonts/AtkinsonHyperlegibleNext-Regular.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_ATKINSON][1], 512, "%sfonts/AtkinsonHyperlegibleNext-Medium.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_ATKINSON][2], 512, "%sfonts/AtkinsonHyperlegibleNext-Bold.ttf", base);
  // JetBrains Sans (the one in Nuvio Desktop) has no Medium: the middle weight is the SemiBold.
  snprintf(caminhoPeso[TXT_FAMILIA_JETBRAINS][0], 512, "%sfonts/JetBrainsSans-Regular.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_JETBRAINS][1], 512, "%sfonts/JetBrainsSans-SemiBold.ttf", base);
  snprintf(caminhoPeso[TXT_FAMILIA_JETBRAINS][2], 512, "%sfonts/JetBrainsSans-Bold.ttf", base);
  snprintf(caminhoMono[0], 512, "%sfonts/JetBrainsMonoNL-Regular.ttf", base);
  snprintf(caminhoMono[1], 512, "%sfonts/JetBrainsMonoNL-SemiBold.ttf", base);
  snprintf(caminhoMono[2], 512, "%sfonts/Montserrat-ExtraLight-Relogio.ttf", base);
#ifdef NV_ANDROID
  // Android: there is no LG_Display nor /usr/share/fonts. The "LG" becomes the system Roboto and the "Droid" the DroidSans (only in the older versions) or Roboto.
  snprintf(caminhoPeso[TXT_FAMILIA_LG][0], 512, "%s", "/system/fonts/Roboto-Light.ttf");
  snprintf(caminhoPeso[TXT_FAMILIA_LG][1], 512, "%s", "/system/fonts/Roboto-Regular.ttf");
  snprintf(caminhoPeso[TXT_FAMILIA_LG][2], 512, "%s", "/system/fonts/Roboto-Regular.ttf");
  for (int p = 0; p < 3; p++)
    snprintf(caminhoPeso[TXT_FAMILIA_DROID][p], 512, "%s",
             access("/system/fonts/DroidSans.ttf", R_OK) == 0 ? "/system/fonts/DroidSans.ttf"
                                                              : "/system/fonts/Roboto-Regular.ttf");
#else
  snprintf(caminhoPeso[TXT_FAMILIA_LG][0], 512, "%s", "/usr/share/fonts/LG_Display-Light.ttf");
  snprintf(caminhoPeso[TXT_FAMILIA_LG][1], 512, "%s", "/usr/share/fonts/LG_Display-Regular.ttf");
  snprintf(caminhoPeso[TXT_FAMILIA_LG][2], 512, "%s", "/usr/share/fonts/LG_Display-Regular.ttf");
  for (int p = 0; p < 3; p++)
    snprintf(caminhoPeso[TXT_FAMILIA_DROID][p], 512, "%s", "/usr/share/fonts/DroidSans.ttf");
#endif

  // Fallback fonts, in preference order per script. Arabic and Thai prefer bundled UI sans faces; CJK prefers TV system fonts before its subset.
  // RES_CAND width: the lists below have at most 7 paths, and the loop stops at NULL. With a vector smaller than the list, the terminator was silently discarded and the search kept reading the line below.
  char cjkEmbarcada[600];
  snprintf(cjkEmbarcada, sizeof cjkEmbarcada, "%sfonts/DroidSansFallback-Subset.ttf", base);
  // Arabic: Samsung does not ship an Arabic font (#253, #258). The subset has the presentation forms that bidi.c produces (tools/fonte-arabe.py).
  char arabeEmbarcada[600], naskhEmbarcada[600];
  snprintf(arabeEmbarcada, sizeof arabeEmbarcada, "%sfonts/NotoSansArabic-Regular-Subset.ttf", base);
  snprintf(naskhEmbarcada, sizeof naskhEmbarcada, "%sfonts/NotoNaskhArabic-Subset.ttf", base);
  // Thai (#369): no other embedded font has the glyphs U+0E01-0E5B, and DroidSansFallback-Subset and Roboto/Inter do not either. Noto Sans Thai v2.002 Regular (OFL), whole, 21 KB.
  char tailandesEmbarcada[600];
  snprintf(tailandesEmbarcada, sizeof tailandesEmbarcada, "%sfonts/NotoSansThai-Regular.ttf", base);
  snprintf(arabeBoldCaminho, sizeof arabeBoldCaminho, "%sfonts/NotoSansArabic-Bold-Subset.ttf", base);
  snprintf(naskhBoldCaminho, sizeof naskhBoldCaminho, "%sfonts/NotoNaskhArabic-Bold.ttf", base);
  { const char *cand[ESC_N][RES_CAND + 1] = {
      /* ESC_CJK (japones)  */ { "/usr/share/fonts/LG_Display_JP.ttf",
                                 "/usr/share/fonts/DroidSansFallback.ttf",
                                 "/usr/share/fonts/LG_Display-Regular.ttf",
                                 "/System/Library/Fonts/ヒラギノ角ゴシック W3.ttc",
                                 "/System/Library/Fonts/Hiragino Sans GB.ttc",
                                 "/system/fonts/NotoSansCJK-Regular.ttc",
                                 "/system/fonts/NotoSansCJKjp-Regular.otf",
                                 cjkEmbarcada, NULL },
      /* ESC_CJK_SC (zh-CN) */ { "/usr/share/fonts/DroidSansFallback.ttf",
                                 "/usr/share/fonts/LG_Display-Regular.ttf",
                                 "/System/Library/Fonts/Hiragino Sans GB.ttc",
                                 "/System/Library/Fonts/STHeiti Light.ttc",
                                 "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
                                 "/system/fonts/NotoSansCJK-Regular.ttc",
                                 "/system/fonts/NotoSansSC-Regular.otf",
                                 cjkEmbarcada, NULL },
      /* ESC_CJK_TC (zh-TW) */ { "/usr/share/fonts/LG_Display_HK-Regular.ttf",
                                 "/usr/share/fonts/DroidSansFallback.ttf",
                                 "/usr/share/fonts/LG_Display-Regular.ttf",
                                 "/System/Library/Fonts/STHeiti Light.ttc",
                                 "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
                                 "/system/fonts/NotoSansCJK-Regular.ttc",
                                 "/system/fonts/NotoSansTC-Regular.otf",
                                 cjkEmbarcada, NULL },
      /* ESC_ARABE          */ { arabeEmbarcada,
                                 "/usr/share/fonts/DroidNaskh-Regular.ttf",
                                 "/usr/share/fonts/LG_Display_Urdu.ttf",
                                 "/System/Library/Fonts/Supplemental/GeezaPro.ttc",
                                 "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
                                 "/system/fonts/NotoNaskhArabic-Regular.ttf",
                                 "/system/fonts/NotoSansArabic-Regular.ttf",
                                 naskhEmbarcada, NULL },
      /* ESC_TAILANDES      */ { tailandesEmbarcada,
                                 "/system/fonts/NotoSansThai-Regular.ttf",
                                 "/system/fonts/NotoSansThaiUI-Regular.ttf",
                                 "/System/Library/Fonts/Supplemental/Thonburi.ttc", NULL },
      /* ESC_CIRILICO_ETC   */ { "/usr/share/fonts/DroidSansFallback.ttf",
                                 "/usr/share/fonts/DroidSans.ttf",
                                 "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
                                 "/system/fonts/NotoSansCJK-Regular.ttc",
                                 "/system/fonts/Roboto-Regular.ttf", NULL },
    };
    const char *nomeEsc[ESC_N] = { "CJK", "CJK-sc", "CJK-tc", "arabe", "tailandes", "resto" };
    // NUVIO_SEM_RESERVA_DE_SISTEMA=1 pretends to be the Samsung WASM, where only what goes into deploy/app/fonts exists: the system fonts drop out of the list. It serves to see, on the Mac, what that platform draws (and for the test).
    const int soEmbarcada = getenv("NUVIO_SEM_RESERVA_DE_SISTEMA") != NULL;
    for (int e = 0; e < ESC_N; e++) {
      int n = 0;
      for (int i = 0; cand[e][i] && n < RES_CAND; i++) {
        FILE *fr;
        if (soEmbarcada && cand[e][i] != cjkEmbarcada && cand[e][i] != arabeEmbarcada &&
            cand[e][i] != naskhEmbarcada && cand[e][i] != tailandesEmbarcada) continue;
        fr = fopen(cand[e][i], "rb");
        if (fr) { fclose(fr);
                  snprintf(caminhoReserva[e][n], sizeof caminhoReserva[e][n], "%s", cand[e][i]);
                  n++; }
      }
      printf("reserva %s: %d fonte(s)%s%s\n", nomeEsc[e], n, n ? ", 1a " : "",
             n ? caminhoReserva[e][0] : "");
    } }

  marco("fontes: inicio");
  const TxtFamilia fallback[] = { TXT_FAMILIA_INTER, TXT_FAMILIA_LG, TXT_FAMILIA_DROID };
  for (int i = 0; i < (int)(sizeof fallback / sizeof fallback[0]); i++)
    if (carregarFamilia(fallback[i])) {
      fonteInterfaceFallback = fallback[i];
      if (!familiaImportada(fonteInterface) && (fonteInterface < TXT_FAMILIA_INTER || fonteInterface >= TXT_FAMILIA_N))
        fonteInterface = fallback[i];
      marco("fontes: prontas");
      return 1;
    }
  printf("txt: nenhuma fonte carregou\n");
  marco("fontes: nenhuma carregou");
  TTF_Quit();
  return 0;
}

void txt_encerrar(void) {
  for (int k = 0; k < TXT_NCAM; k++) importadasFechar(k);
  importadasRevisao = 0;
  arabeBoldFechar();
  gfx_mini_liberar(&bordaMini);
  limparCacheTexto();
  // ORDER: the font first, the RWops after, the buffer last. The FreeType face still references the stream, and the stream the bytes.
  for (int f = 0; f < TXT_FAMILIA_N; f++) liberarFamilia((TxtFamilia)f);
  for (int i = 0; i < TXT_LEG_N; i++) {
    if (fontesLegendaLG[i]) TTF_CloseFont(fontesLegendaLG[i]);
    fontesLegendaLG[i] = NULL;
  }
  memset(tentouLegendaLG, 0, sizeof tentouLegendaLG);
  for (int i = 0; i < TXT_NFONTES; i++)
    for (int e = 0; e < ESC_N; e++)
      for (int c = 0; c < RES_CAND; c++)
        if (reservas[e][c][i]) { TTF_CloseFont(reservas[e][c][i]); reservas[e][c][i] = NULL; }
  memset(reservaFalhou, 0, sizeof reservaFalhou);
  for (int k = 1; k < TXT_NCAM; k++) fecharCamadaAmpliada(k);
  fdEsquecer();
  memset(familiaTentada, 0, sizeof familiaTentada);
  memset(avisoFallback, 0, sizeof avisoFallback);
  memset(caminhoReserva, 0, sizeof caminhoReserva);
  for (int m = 0; m < 3; m++) { free(bytesMono[m]); bytesMono[m] = NULL; tamMono[m] = 0; monoTentada[m] = 0; }
  TTF_Quit();
}

// ONE LINE, MORE THAN ONE FONT. A line with Arabic goes entirely to the fallback font (fonteDe), preferring the embedded NotoSansArabic-Regular-Subset.ttf, which HAS NO LATIN: only space, digits and ", . : !". A "·" in the meta line, parentheses, «» quotes, the hyphen, the "…" of the cut and any Latin name ("Breaking Bad") in the middle of the synopsis came out as .notdef: the "squares next to the sentences" of the .tpk 4/5 report. Now the line is drawn in RUNS: each character the fallback does not have goes to the interface font (or Inter) that has it, and the runs are glued side by side on the same baseline. This only happens when the line's font is a fallback; the common line (the main font or Inter) does not pass here and comes out identical to before.
#define TXT_CORR_MAX 32
typedef struct { int ini, fim; TTF_Font *f; } Corrida;

// The fonts that complete the fallback `f`: the family's main one and Inter.
// NULL for both when `f` is already one of them.
static void altDe(TxtFamilia familia, TxtEstilo estilo, TTF_Font *f,
                  TTF_Font **a, TTF_Font **b) {
  *a = *b = NULL;
  if (familia < TXT_FAMILIA_INTER || familia >= TXT_FAMILIA_N) familia = TXT_FAMILIA_INTER;
  if (!f || estilo < 0 || estilo >= TXT_NFONTES) return;
  if (f == fontes[familia][estilo] || f == fontes[TXT_FAMILIA_INTER][estilo]) return;
  if (estilo >= TXT_LEG_50 && estilo <= TXT_LEG_300 && f == fontesLegendaLG[estilo - TXT_LEG_50]) return;
  *a = fontes[familia][estilo];
  *b = fontes[TXT_FAMILIA_INTER][estilo];
  if (*b == *a) *b = NULL;
}

// Cuts `s` into runs of a single font. A space stays at the end of the previous run (it does not become a run of its own). More runs than `max`: just one, in the line's font.
static int corridasDe(TTF_Font *f, TTF_Font *a, TTF_Font *b, const char *s,
                      Corrida *c, int max) {
  const unsigned char *p = (const unsigned char *)s;
  int n = 0;
  if (!a && !b) { c[0].ini = 0; c[0].fim = (int)strlen(s); c[0].f = f; return 1; }
  while (*p) {
    int tam = 1, pos = (int)((const char *)p - s);
    Uint32 cp = decodifica(p, &tam);
    TTF_Font *g = f;
    if (cp == ' ' && n) g = c[n - 1].f;
    else if (cp < 0x10000 && !TTF_GlyphIsProvided(f, (Uint16)cp)) {
      if (a && TTF_GlyphIsProvided(a, (Uint16)cp)) g = a;
      else if (b && TTF_GlyphIsProvided(b, (Uint16)cp)) g = b;
    }
    if (n && c[n - 1].f == g) c[n - 1].fim = pos + tam;
    else if (n == max) { c[0].ini = 0; c[0].fim = (int)strlen(s); c[0].f = f; return 1; }
    else { c[n].ini = pos; c[n].fim = pos + tam; c[n].f = g; n++; }
    p += tam;
  }
  return n;
}

// #335: synthetic Arabic bold merges joined glyphs and blurs dots. Use the
// real Arabic Bold face; Latin in mixed lines keeps its own emphasis.
static int txtTemLatim(const char *s) {
  for (; s && *s; s++) if ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')) return 1;
  return 0;
}

// Real Arabic Bold face, opened on demand and matched to the height of the
// regular da linha (#440). Sem o arquivo: arabe sem negrito sintetico.
// Cache por camada, corpo da linha e face regular.
#define ARABE_BOLD_N 32
static struct { int corpo; TTF_Font *regular, *f; } arabeBoldCache[TXT_NCAM][ARABE_BOLD_N];
static TTF_Font *arabeBoldFace(TTF_Font *regular) {
  int i;
  if (!regular || !arabeBoldCaminho[0] || arabeCorpo < 4) return NULL;
  const char *family = TTF_FontFaceFamilyName(regular);
  const char *path = family && !strcmp(family, "Noto Sans Arabic") ? arabeBoldCaminho : naskhBoldCaminho;
  for (i = 0; i < ARABE_BOLD_N; i++) {
    if (arabeBoldCache[camada][i].corpo == arabeCorpo &&
        arabeBoldCache[camada][i].regular == regular) return arabeBoldCache[camada][i].f;
    if (!arabeBoldCache[camada][i].corpo) {
      arabeBoldCache[camada][i].corpo = arabeCorpo;   // tentou: f NULL = arquivo ausente
      arabeBoldCache[camada][i].regular = regular;
      arabeBoldCache[camada][i].f = TTF_OpenFont(path, arabeCorpo);
      int corpo = arabeBoldCache[camada][i].f ?
          corpoNegrito(regular, arabeBoldCache[camada][i].f, arabeCorpo, 0xFEE1) : arabeCorpo;
      if (arabeBoldCache[camada][i].f && corpo != arabeCorpo && corpo >= 4) {
        TTF_CloseFont(arabeBoldCache[camada][i].f);
        arabeBoldCache[camada][i].f = TTF_OpenFont(path, corpo);
      }
      if (arabeBoldCache[camada][i].f)
        printf("[leg] negrito arabe: face Bold real, %d px\n", corpo);
      return arabeBoldCache[camada][i].f;
    }
  }
  return NULL;
}
static void arabeBoldFechar(void) {
  int c, i;
  for (c = 0; c < TXT_NCAM; c++)
    for (i = 0; i < ARABE_BOLD_N; i++) {
      if (arabeBoldCache[c][i].f) TTF_CloseFont(arabeBoldCache[c][i].f);
      arabeBoldCache[c][i].f = NULL; arabeBoldCache[c][i].corpo = 0;
      arabeBoldCache[c][i].regular = NULL;
    }
}

// TTF style added to a run font (the subtitle's bold/italic), and given back afterwards.
static int estiloSoma(TTF_Font *g, TTF_Font *f, int extra) {
  int ant = TTF_GetFontStyle(g);
  if (g != f && extra && (ant | extra) != ant) TTF_SetFontStyle(g, ant | extra);
  return ant;
}
static void estiloVolta(TTF_Font *g, TTF_Font *f, int ant) {
  if (g != f && TTF_GetFontStyle(g) != ant) TTF_SetFontStyle(g, ant);
}

static int medirCorridas(TTF_Font *f, TTF_Font *a, TTF_Font *b, const char *s,
                         int extra, int *w) {
  Corrida c[TXT_CORR_MAX];
  int n = corridasDe(f, a, b, s, c, TXT_CORR_MAX), i, soma = 0;
  if (n <= 1) { int h; return TTF_SizeUTF8(f, s, w, &h); }
  for (i = 0; i < n; i++) {
    char pedaco[1600];
    int cw = 0, ch = 0, ant, len = c[i].fim - c[i].ini;
    if (len <= 0 || len >= (int)sizeof pedaco) continue;
    memcpy(pedaco, s + c[i].ini, (size_t)len); pedaco[len] = 0;
    { TTF_Font *g = c[i].f; int ex = extra;
      if (bidi_tem_arabe(pedaco)) {
        TTF_Font *bf = arabeBoldFace(g);
        if (bf) { g = bf; ex &= ~TTF_STYLE_BOLD; }
      }
      ant = estiloSoma(g, f, ex);
      if (TTF_SizeUTF8(g, pedaco, &cw, &ch) == 0) soma += cw;
      estiloVolta(g, f, ant); }
  }
  *w = soma;
  return 0;
}

static SDL_Surface *renderCorridas(TTF_Font *f, TTF_Font *a, TTF_Font *b,
                                   const char *s, SDL_Color cor, int extra) {
  Corrida c[TXT_CORR_MAX];
  SDL_Surface *sf[TXT_CORR_MAX], *out;
  TTF_Font *gf[TXT_CORR_MAX];
  int n = corridasDe(f, a, b, s, c, TXT_CORR_MAX), i, asc = 0, abaixo = 0, w = 0, x = 0;
  if (n <= 1) return TTF_RenderUTF8_Blended(f, s, cor);
  for (i = 0; i < n; i++) {
    char pedaco[1600];
    int ant, len = c[i].fim - c[i].ini, as, ex = extra;
    TTF_Font *g = c[i].f;
    sf[i] = NULL; gf[i] = g;
    if (len <= 0 || len >= (int)sizeof pedaco) continue;
    memcpy(pedaco, s + c[i].ini, (size_t)len); pedaco[len] = 0;
    if (bidi_tem_arabe(pedaco)) {
      TTF_Font *bf = arabeBoldFace(g);
      if (bf) { g = bf; ex &= ~TTF_STYLE_BOLD; }
    }
    gf[i] = g; as = TTF_FontAscent(g);
    ant = estiloSoma(g, f, ex);
    sf[i] = TTF_RenderUTF8_Blended(g, pedaco, cor);
    estiloVolta(g, f, ant);
    if (!sf[i]) continue;
    if (as > asc) asc = as;
    if (sf[i]->h - as > abaixo) abaixo = sf[i]->h - as;
    w += sf[i]->w;
  }
  out = w > 0 && asc + abaixo > 0
      ? nv_superficie(0, w, asc + abaixo, 32, SDL_PIXELFORMAT_ARGB8888) : NULL;
  if (out) SDL_FillRect(out, NULL, 0);
  for (i = 0; i < n; i++) {
    if (!sf[i]) continue;
    if (out) {
      SDL_Rect d = { x, asc - TTF_FontAscent(gf[i]), sf[i]->w, sf[i]->h };
      // Raw copy (alpha included): the runs do not overlap.
      SDL_SetSurfaceBlendMode(sf[i], SDL_BLENDMODE_NONE);
      SDL_BlitSurface(sf[i], NULL, out, &d);
    }
    x += sf[i]->w;
    SDL_FreeSurface(sf[i]);
  }
  return out;
}

// What linhaFamilia would draw for `s` (see text.h): the visual string, in how many runs, and how many characters go without a glyph in the run's font (the little square). For the test and the diagnostics, like txt_fonte_da_linha.
int txt_visual_da_linha(TxtFamilia familia, TxtEstilo estilo, const char *s,
                        char *out, size_t tam, int *nCorridas) {
  char limpo[1024], vis[1600];
  Corrida c[TXT_CORR_MAX];
  TTF_Font *fl, *a1, *a2;
  const char *v;
  int n, i, falta = 0;
  if (out && tam) out[0] = 0;
  if (nCorridas) *nCorridas = 0;
  camadaAtualizar();
  importadasAtualizar();
  if (!familiaImportada(familia) && (familia < TXT_FAMILIA_INTER || familia >= TXT_FAMILIA_N)) familia = TXT_FAMILIA_INTER;
  if (!s || estilo < 0 || estilo >= TXT_NFONTES || !(fl = fonteDe(familia, estilo, s))) return -1;
  altDe(familia, estilo, fl, &a1, &a2);
  s = semDecorativoSemGlifo(fl, a1, a2, s, limpo, sizeof limpo);
  v = visualDe(fl, s, vis, sizeof vis);
  n = corridasDe(fl, a1, a2, v, c, TXT_CORR_MAX);
  for (i = 0; i < n; i++) {
    const unsigned char *p = (const unsigned char *)v + c[i].ini;
    while ((const char *)p < v + c[i].fim) {
      int k = 1;
      Uint32 cp = decodifica(p, &k);
      if (cp != ' ' && (cp >= 0x10000 || !TTF_GlyphIsProvided(c[i].f, (Uint16)cp))) falta++;
      p += k;
    }
  }
  if (out && tam) snprintf(out, tam, "%s", v);
  if (nCorridas) *nCorridas = n;
  return falta;
}

// `enfase` is the TXT_ENF_* combination requested by the ASS SUBTITLE, and only by it.
//
// BOLD AND ITALIC HERE ARE SYNTHETIC, and that is a choice, not an oversight: the package ships Regular, Medium and Bold of Inter Display and NO italic (see the note on the STYLES above; adding a font file is out of the question with the 166 MB ipk). SDL_ttf slants and thickens the glyph on its own, which is worse than a drawn face and better than losing the distinction: in an anime ASS the italic is what separates thought from speech, and the bold is what separates the sign from the dialogue.
//
// THE EMPHASIS GOES INTO THE CACHE KEY. Without it, the same phrase in italic and in roman would share one texture, and which of the two the screen shows would depend on who rasterized first.
static SDL_Surface *rasterLinha(TxtEstilo estilo, const char *s, SDL_Color cor,
                                TxtFamilia familia, int enfase);
static SDL_Surface *rasterTracking(TxtEstilo estilo, const char *s, SDL_Color cor,
                                   TxtFamilia familia, float trk, float *larg);
// `trk` != NULL: the txt_tracking line, letter by letter with *trk between them, in a single texture (the width comes back in *larg).
static TxtLinha linhaCache(TxtEstilo estilo, const char *s, int r, int g, int b,
                           int a, TxtFamilia familia, int enfase,
                           const float *trk, float *larg) {
  TxtLinha vazia = {0, 0, 0, 0, 0};
  char limpo[1024], pre[16] = "";
  if (larg) *larg = 0.0f;
  camadaAtualizar();
  importadasAtualizar();
  if (!familiaImportada(familia) && (familia < TXT_FAMILIA_INTER || familia >= TXT_FAMILIA_N))
    familia = TXT_FAMILIA_INTER;
  if (!s || !*s || estilo < 0 || estilo >= TXT_NFONTES ||
      !fonteDe(familia, estilo, s)) return vazia;

  // BEFORE THE CACHE KEY, so that the clean line is the one stored: two entries that differ only by an emoji nobody draws become the same, which also relieves the table on the fonts screen.
  // It applies to EVERY interface family (#186): the cleaning decides by glyph, so the symbol the face can draw stays, and only what would become a square goes. It used to be Inter only, and with "LG Display" or "Droid Sans" the ⚡ from addon font names showed up as a box.
  // Letter by letter, each letter is cleaned with its own font (rasterTracking).
  if (!trk) {
    TTF_Font *fl = fonteDe(familia, estilo, s), *a1, *a2;
    altDe(familia, estilo, fl, &a1, &a2);
    s = semDecorativoSemGlifo(fl, a1, a2, s, limpo, sizeof limpo);
    if (!*s) return vazia;
  } else snprintf(pre, sizeof pre, "T%d|", (int)(*trk * 100.0f + (*trk < 0 ? -0.5f : 0.5f)));

  char chave[288];
  // THE CJK VARIANT goes into the key: the same hanzi has a Japanese, a simplified Chinese and a traditional form (see Escrita), and changing the interface language must not return the texture of the previous language.
  if (camada)
    snprintf(chave, sizeof chave, "%sE%dF%d:%d:%d:%d:%d|%02x%02x%02x|%.226s", pre, (int)(escCam * 100.0f + 0.5f), pisoCam[camada],
             (int)familia, (int)estilo, enfase & 3, (int)variacaoCjk(), r & 255, g & 255, b & 255, s);
  else
    snprintf(chave, sizeof chave, "%s%d:%d:%d:%d|%02x%02x%02x|%.232s", pre, (int)familia,
             (int)estilo, enfase & 3, (int)variacaoCjk(), r & 255, g & 255, b & 255, s);

  // Hash of the key, to avoid strcmp on almost every entry: the lookup runs for EACH line of EACH frame, and comparing 288 bytes hundreds of times per frame costs more than the drawing.
  unsigned long h = 2166136261UL;
  { const char *p = chave;
    for (; *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; } }

  // Probing from h % MAX_LINHAS, not scanning all 256 entries. This lookup runs for EACH line of EACH frame; the full scan averaged 128 comparisons per hit. Probing from the hash point, the hit comes in the first few slots, and the lookup STOPS at the first empty slot: whatever was inserted by this same rule is never after a gap.
  //
  // LRU eviction can open a gap in the middle of an old chain; the effect is at most one re-rasterization of that line (which goes back in closer to its hash), never a wrong result, because the key is checked with strcmp anyway.
  int livre = -1;
  for (int k = 0; k < MAX_LINHAS; k++) {
    int i = (int)((h + (unsigned long)k) % MAX_LINHAS);
    if (!cache[i].ocupado) { livre = i; break; }
    if (cache[i].hash == h && strcmp(cache[i].chave, chave) == 0) {
      cache[i].uso = ++relogio;
      cache[i].quadroUso = quadroTxt;
      if (larg) *larg = cache[i].larg;
      return cache[i].linha;
    }
  }

  // Budget exceeded: returns empty and tries again on the next frame. The line appears one frame late instead of stalling the current one.
  if (rastNesteQuadro >= TXT_POR_QUADRO &&
      (rastNesteQuadro >= TXT_MAX_QUADRO || txt_ms - msIniQuadro >= TXT_MS_QUADRO)) {
    txt_pendentes++;
    return vazia;
  }
  rastNesteQuadro++;
  int slot = livre;
  if (slot < 0) {
    // Table full: only now does the full scan behind the LRU apply. This happens at most TXT_POR_QUADRO times per frame, not once per line.
    unsigned long menor = ~0UL;
    for (int i = 0; i < MAX_LINHAS; i++)
      if (cache[i].ocupado && cache[i].quadroUso != quadroTxt &&
          cache[i].uso < menor) {
        menor = cache[i].uso;
        slot = i;
      }
  }
  if (slot < 0) { txt_pendentes++; return vazia; }
  if (cache[slot].ocupado) txt_despejos++;
  if (cache[slot].ocupado && cache[slot].linha.tex) {
    // tells gfx: the name may be reused by the glGenTextures right below
    gfx_tex_esquecer(cache[slot].linha.tex);
    glDeleteTextures(1, &cache[slot].linha.tex);
  }

  Uint64 t0 = SDL_GetPerformanceCounter();
  SDL_Color cor = { (Uint8)r, (Uint8)g, (Uint8)b, (Uint8)a };
  float w = 0.0f;
  SDL_Surface *cv = trk ? rasterTracking(estilo, s, cor, familia, *trk, &w)
                        : rasterLinha(estilo, s, cor, familia, enfase);
  // The slot has already lost its texture: without a new line it leaves the table.
  if (!cv) { cache[slot].ocupado = 0; return vazia; }

  GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, cv->w, cv->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, cv->pixels);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);  // the upload's bind went past gfx_rect

  cache[slot].ocupado = 1;
  cache[slot].hash = h;
  strncpy(cache[slot].chave, chave, sizeof cache[slot].chave - 1);
  // Measured in LAYOUT units, not in pixels of the buffer.
  cache[slot].linha.tex = t;
  cache[slot].linha.w = (int)(cv->w / ESC_T + 0.5f);
  cache[slot].linha.h = (int)(cv->h / ESC_T + 0.5f);
  // Texture size, only in the enlarged layer: there the quad is drawn at the exact pixel of the glyph (txt_desenhar_alpha), and not at w*s rounded.
  cache[slot].linha.pw = camada ? cv->w : 0;
  cache[slot].linha.ph = camada ? cv->h : 0;
  cache[slot].larg = w;
  txt_rasterizadas++;
  txt_ms += (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)SDL_GetPerformanceFrequency();
  cache[slot].uso = ++relogio;
  cache[slot].quadroUso = quadroTxt;
  SDL_FreeSurface(cv);
  return cache[slot].linha;
}

static TxtLinha linhaFamilia(TxtEstilo estilo, const char *s, int r, int g,
                             int b, int a, TxtFamilia familia, int enfase) {
  return linhaCache(estilo, s, r, g, b, a, familia, enfase, NULL, NULL);
}

// The surface of an already cleaned line, in the texture's format.
static SDL_Surface *rasterLinha(TxtEstilo estilo, const char *s, SDL_Color cor,
                                TxtFamilia familia, int enfase) {
  TTF_Font *fonte = fonteLegendaDe(estilo, s, familia), *alt1, *alt2;
  if (!fonte) return NULL;
  altDe(familia, estilo, fonte, &alt1, &alt2);
  char vis[1600];
  const char *v = visualDe(fonte, s, vis, sizeof vis);
  // ADDS to the style the font already has, and RESTORES it afterwards. The fallback families are born with TTF_STYLE_BOLD on (see txt_iniciar); zeroing it here would take from them the weight the whole app counts on.
  int estiloAnt, novo = 0;
  arabeCorpo = (int)(corpoAtual(estilo) * ESC_T + 0.5f);
  if (bidi_tem_arabe(v) && !txtTemLatim(v)) {   // #335, #205: Naskh Bold em todo peso
    TTF_Font *bf = arabeBoldFace(fonte);
    if (bf) { fonte = bf; enfase &= ~TXT_ENF_NEGRITO; }
    // Keep synthetic bold when the bundled Bold face is unavailable.
  }
  if (enfase) fonte = fonteComEnfase(familia, estilo, fonte, enfase, &novo);
  estiloAnt = TTF_GetFontStyle(fonte);
  if (enfase && novo != estiloAnt) TTF_SetFontStyle(fonte, novo);
  SDL_Surface *sf = renderCorridas(fonte, alt1, alt2, v, cor, enfaseTtf(enfase));
  if (enfase && novo != estiloAnt) TTF_SetFontStyle(fonte, estiloAnt);
  if (!sf) return NULL;
  SDL_Surface *cv = SDL_ConvertSurfaceFormat(sf, SDL_PIXELFORMAT_ABGR8888, 0);
  SDL_FreeSurface(sf);
  return cv;
}


// TRACKING IN A SINGLE TEXTURE. txt_tracking used to draw one line per LETTER: a 12-letter kicker was 12 cache lookups and 12 draws, every frame. On the Settings screen that was 45% of the draws (tests/ajustes_perf.sh). Here the letters are rasterized as before, one by one and cleaned by each one's font, and pasted where they would have been drawn: letter x = sum of the layout widths + trk. The returned width is the same calculation as before.
static SDL_Surface *rasterTracking(TxtEstilo estilo, const char *s, SDL_Color cor,
                                   TxtFamilia familia, float trk, float *larg) {
  SDL_Surface *sf[128], *out;
  int px[128], n = 0, i, w = 0, h = 0;
  float lx = 0.0f;
  const unsigned char *p = (const unsigned char *)s;
  while (*p && n < 128) {
    char c[5], limpo[32];
    int k = 0, nb = (*p & 0xF8) == 0xF0 ? 4 : (*p & 0xF0) == 0xE0 ? 3 : (*p & 0xE0) == 0xC0 ? 2 : 1;
    const char *cs = c;
    TTF_Font *fl, *a1, *a2;
    SDL_Surface *g = NULL;
    while (k < nb && p[k]) { c[k] = (char)p[k]; k++; }
    c[k] = 0; p += k ? k : 1;
    if ((fl = fonteDe(familia, estilo, c))) {
      altDe(familia, estilo, fl, &a1, &a2);
      cs = semDecorativoSemGlifo(fl, a1, a2, c, limpo, sizeof limpo);
      if (*cs) g = rasterLinha(estilo, cs, cor, familia, 0);
    }
    if (g) {
      sf[n] = g; px[n] = (int)(lx * ESC_T + 0.5f);
      if (px[n] + g->w > w) w = px[n] + g->w;
      if (g->h > h) h = g->h;
      n++;
      lx += (float)(int)(g->w / ESC_T + 0.5f);
    }
    lx += trk;
  }
  *larg = lx > 0.0f ? lx - trk : 0.0f;
  out = w > 0 && h > 0 ? nv_superficie(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888) : NULL;
  if (out) SDL_FillRect(out, NULL, (Uint32)cor.r | (Uint32)cor.g << 8 | (Uint32)cor.b << 16);
  for (i = 0; i < n; i++) {
    int x, y;
    // "Over" in alpha: the letters were blended quads, and the box of one could invade its neighbour with the small spacing.
    for (y = 0; out && y < sf[i]->h; y++) {
      Uint32 *d = (Uint32 *)((Uint8 *)out->pixels + y * out->pitch) + px[i];
      const Uint32 *o = (const Uint32 *)((const Uint8 *)sf[i]->pixels + y * sf[i]->pitch);
      for (x = 0; x < sf[i]->w; x++) {
        Uint32 sa = o[x] >> 24, da = d[x] >> 24;
        if (!sa) continue;
        d[x] = (o[x] & 0xFFFFFFu) | (sa + da * (255 - sa) / 255) << 24;
      }
    }
    SDL_FreeSurface(sf[i]);
  }
  return out;
}

// WIDTH WITHOUT RASTERIZING. The line break (txt_bloco) and the cut with ellipsis (txt_linha_corta) measured each attempt with txt_linha, and txt_linha RASTERIZES AND STORES the line: a 60-word synopsis rasterized ~60 prefixes ("A", "A vida", "A vida de"...) just to find where to break, and each costs ~2.4 ms on the C9 (measured for one line). Besides being expensive, it filled the cache with lines nobody draws. Worse: once the frame budget was exceeded, the measure returned 0, the text "fit" on one line and the break came out wrong until the frame where everything fit. The words came in little by little, which is the defect of #172. Here it is only TTF_SizeUTF8: no texture, no budget.
//
// Returns 0 where linhaFamilia would return empty (missing font, empty string).
// HYPOTHESIS not measured on the TV: TTF_SizeUTF8 is the routine that TTF_RenderUTF8_Blended uses to size the surface, so the widths coincide; tests/text_largura.sh checks this on the Mac.
static int larguraLinhaMedir(TxtEstilo estilo, const char *s, TxtFamilia familia,
                             int enfase);
static int larguraLinha(TxtEstilo estilo, const char *s, TxtFamilia familia,
                        int enfase) {
  unsigned long long h = 1469598103934665603ull;
  unsigned n = 0, slot;
  unsigned char var;
  int w;
  camadaAtualizar();
  importadasAtualizar();
  if (!familiaImportada(familia) && (familia < TXT_FAMILIA_INTER || familia >= TXT_FAMILIA_N))
    familia = TXT_FAMILIA_INTER;
  if (!s || !*s || estilo < 0 || estilo >= TXT_NFONTES) return 0;
  { const unsigned char *p = (const unsigned char *)s;
    for (; *p; p++, n++) { h ^= *p; h *= 1099511628211ull; } }
  // FOUR SLOTS PER KEY, the least used one goes. It was a direct mapping: two live lines in the SAME slot kicked each other out every frame, and both went back to HarfBuzz, forever. MEASURED on the Mac (06/10/2026): on the home screen, the highlight's synopsis ("A science teacher wakes" is the whole sentence, slot 3379), thousands of measures every 2 s; on the Settings screen, 26% of the drawing in larguraLinha -> TTF_SizeUTF8, with no cleaning of the table in between.
  { unsigned base = (unsigned)(h % (LG_MEM / LG_VIAS)) * LG_VIAS, k, velha = base;
    var = (unsigned char)variacaoCjk();
    for (k = base; k < base + LG_VIAS; k++) {
      if (lgMem[k].ok && lgMem[k].h == h && lgMem[k].n == n &&
          lgMem[k].fam == familia && lgMem[k].estilo == estilo &&
          lgMem[k].enf == (unsigned char)enfase && lgMem[k].var == var &&
          lgMem[k].cam == (unsigned char)camada) {
        lgMem[k].uso = ++lgRelogio;
        return lgMem[k].w;
      }
      if (!lgMem[k].ok) { if (lgMem[velha].ok) velha = k; }
      else if (lgMem[velha].ok && lgMem[k].uso < lgMem[velha].uso) velha = k;
    }
    slot = velha; }
  w = larguraLinhaMedir(estilo, s, familia, enfase);
  lgMem[slot].h = h; lgMem[slot].n = n; lgMem[slot].fam = (unsigned char)familia;
  lgMem[slot].estilo = (unsigned char)estilo; lgMem[slot].enf = (unsigned char)enfase;
  lgMem[slot].var = var; lgMem[slot].w = w; lgMem[slot].ok = 1;
  lgMem[slot].uso = ++lgRelogio;
  lgMem[slot].cam = (unsigned char)camada;
  return w;
}

static int larguraLinhaMedir(TxtEstilo estilo, const char *s, TxtFamilia familia,
                             int enfase) {
  char limpo[1024], vis[1600];
  TTF_Font *fl = fonteDe(familia, estilo, s), *a1, *a2;
  if (!fl) return 0;
  {
    altDe(familia, estilo, fl, &a1, &a2);
    s = semDecorativoSemGlifo(fl, a1, a2, s, limpo, sizeof limpo);
    if (!*s) return 0;
  }
  TTF_Font *fonte = fonteLegendaDe(estilo, s, familia);
  if (!fonte) return 0;
  altDe(familia, estilo, fonte, &a1, &a2);
  const char *v = visualDe(fonte, s, vis, sizeof vis);
  int estiloAnt, novo = 0;
  arabeCorpo = (int)(corpoAtual(estilo) * ESC_T + 0.5f);
  if (bidi_tem_arabe(v) && !txtTemLatim(v)) {   // #335, #205: Naskh Bold em todo peso
    TTF_Font *bf = arabeBoldFace(fonte);
    if (bf) { fonte = bf; enfase &= ~TXT_ENF_NEGRITO; }
    // Keep synthetic bold when the bundled Bold face is unavailable.
  }
  if (enfase) fonte = fonteComEnfase(familia, estilo, fonte, enfase, &novo);
  estiloAnt = TTF_GetFontStyle(fonte);
  if (enfase && novo != estiloAnt) TTF_SetFontStyle(fonte, novo);
  int w = 0;
  int ok = medirCorridas(fonte, a1, a2, v, enfaseTtf(enfase), &w);
  if (enfase && novo != estiloAnt) TTF_SetFontStyle(fonte, estiloAnt);
  if (ok != 0) return 0;
  return (int)(w / ESC_T + 0.5f);
}

int txt_largura_familia(TxtEstilo estilo, const char *s, TxtFamilia familia) {
  // Layout queries before txt_iniciar must not mark fonts as missing forever, nor store a zero width in the cache.
  if (!TTF_WasInit()) return 0;
  return larguraLinha(estilo, s, familia, 0);
}
int txt_largura(TxtEstilo estilo, const char *s) {
  return txt_largura_familia(estilo, i18n(s), fonteInterface);
}

TxtLinha txt_linha(TxtEstilo estilo, const char *s, int r, int g, int b, int a) {
  return linhaFamilia(estilo, i18n(s), r, g, b, a, fonteInterface, 0);
}

TxtLinha txt_linha_familia(TxtEstilo estilo, const char *s, int r, int g,
                           int b, int a, TxtFamilia familia) {
  return linhaFamilia(estilo, i18n(s), r, g, b, a, familia, 0);
}

void txt_desenhar(TxtLinha l, float x, float y) { txt_desenhar_alpha(l, x, y, 1.0f); }

// PIXEL-SNAPPING ON THE SCREEN.
//
// The glyph texture has exactly the resolution it will be drawn at, but the CORNER kept falling on fractional coordinates all the time: centering (`(r.h - l.h) * 0.5f`), stacks anchored at the baseline, scroll springs. With the corner at 478.4, GL_LINEAR samples BETWEEN two texels, and each letter comes out spread over two pixel columns: the whole text is half a pixel out of focus, across the whole screen, all the time.
//
// That was what remained of the "blur" after 4K was proven impossible: the resolution is not missing, the text is not landing on the pixel. The web does not have this problem because the browser already places glyphs on the device grid.
//
// The rounding is done on the DRAWABLE's grid, not the layout's: on the Mac retina half a layout pixel is one whole screen pixel, and rounding on the wrong grid would throw the text out of place instead of seating it.
//
// Only the TEXT snaps. Snapping cards and art would turn the springs into visible steps; the glyph does not suffer from this because the letter itself does not deform, it only moves from one pixel to the next.
static float encaixa(float v) {
  float e = ESC_T;
  return (float)((int)(v * e + (v < 0.0f ? -0.5f : 0.5f))) / e;
}

void txt_desenhar_alpha(TxtLinha l, float x, float y, float alpha) {
  txt_desenhar_tom(l, x, y, 1, 1, 1, alpha);
}

// Compose the approved snapped overdraw in one submission of the cached line.
void txt_desenhar_peso(TxtLinha l, float x, float y, float alpha, float peso) {
  if (!l.tex || alpha <= 0.0f) return;
  camadaAtualizar();
  float x0 = encaixa(x);
  float d1 = peso > .05f ? encaixa(x + peso * .5f) - x0 : -1;
  float d2 = peso > .9f ? encaixa(x + peso) - x0 : -1;
  GfxRect r = {x0, encaixa(y), (float)l.w, (float)l.h};
  if (camada && l.pw > 0) { r.w = (float)l.pw / ESC_T; r.h = (float)l.ph / ESC_T; }
  float width = r.w;
  r.w += d2 >= 0 ? d2 : (d1 >= 0 ? d1 : 0);
  gfx_rect(r, l.tex, GFX_TEXTO, 0, -width / r.w,
           d1 >= 0 ? d1 / width : -1, d2 >= 0 ? d2 / width : -1,
           1, 1, 1, alpha);
}

// COMPOSED OUTLINE, not stacked. The 8 stamps of the border overlap on the straight edges of the glyph (a 2 px column is seen by 3 of them, a corner by all of them). Stamping each one with the user's `alpha` compounds the overlapping coverage N times: with the subtitle at 25% the middle of the ring comes out at ~58% and the corner at ~90%, much darker than requested, at any fade. So the outline is composed OPAQUE on its own target (a GfxMini 1:1 at screen pixel) and only then drawn ONCE with `alpha`: the final coverage is that of a single draw. Without an FBO (target unavailable) it goes back to the stacked version as before.
void txt_desenhar_borda(TxtLinha b, float x, float y, int borda, float alpha) {
  static const int dir[8][2] = { {-1,-1}, {0,-1}, {1,-1}, {-1,0}, {1,0}, {-1,1}, {0,1}, {1,1} };
  int i;
  if (borda == 2) { txt_desenhar_alpha(b, x + 4.f, y + 4.f, .82f * alpha); return; }
  if (!b.tex || alpha <= 0.0f) return;
  const float m = 4.f;  // margem para a estampa de +-2 e o canto AA
  float esc = gfx_px_por_unidade();
  int mw = (int)((b.w + 2.f * m) * esc + 0.5f), mh = (int)((b.h + 2.f * m) * esc + 0.5f);
  // Casa (2026-12-18): inside another thumbnail target (home_aquecer) the nested one would end the outer one early.
  if (esc <= 0.0f || mw < 4 || mh < 4 || gfx_mini_ativo() || !gfx_mini_alvo(&bordaMini, mw, mh)) {
    for (i = 0; i < 8; i++) txt_desenhar_alpha(b, x + dir[i][0] * 2.f, y + dir[i][1] * 2.f, alpha);
    return;
  }
  gfx_mini_comecar(&bordaMini, x - m, y - m, esc);
  for (i = 0; i < 8; i++) txt_desenhar_alpha(b, x + dir[i][0] * 2.f, y + dir[i][1] * 2.f, 1.0f);
  gfx_mini_terminar();
  gfx_mini_desenhar(&bordaMini, (GfxRect){ x - m, y - m, (float)mw / esc, (float)mh / esc }, 0.0f, alpha);
}

void txt_desenhar_tom(TxtLinha l, float x, float y, float cr, float cg, float cb, float alpha) {
  // Layout probes use alpha zero to measure cached lines without drawing.
  if (!l.tex || alpha <= 0.0f) return;
  camadaAtualizar();
  GfxRect r = { encaixa(x), encaixa(y), (float)l.w, (float)l.h };
  if (camada && l.pw > 0) { r.w = (float)l.pw / ESC_T; r.h = (float)l.ph / ESC_T; }
#ifdef ESTATVIVO_TESTE
  extern void estatvivo_teste_texto(GfxRect r);
  if (alpha > 0.5f) estatvivo_teste_texto(r);
#endif
  gfx_rect(r, l.tex, GFX_TEXTO, 0, cr != 1 || cg != 1 || cb != 1, 0, 0.0f, cr, cg, cb, alpha);
}

float txt_tracking(TxtEstilo estilo, const char *s, int r, int g, int b,
                   float x, float y, float alpha, float tracking) {
  float larg;
  TxtLinha l;
  if (!s || !*s) return 0.0f;
  // RTL captions must stay a joined, reordered line; tracking individual
  // codepoints breaks Arabic shaping and reverses the reading order.
  if (temRtl(s)) {
    l = txt_linha(estilo, s, r, g, b, 255);
    larg = (float)txt_largura(estilo, s);
  } else l = linhaCache(estilo, s, r, g, b, 255, fonteInterface, 0, &tracking, &larg);
  if (x >= 0.0f) txt_desenhar_alpha(l, x, y, alpha);
  return larg;
}

// The UTF-8 step of one character (the same calculation as in rasterTracking).
static int glifoUtf8(const unsigned char *p, char *c) {
  int nb = (*p & 0xF8) == 0xF0 ? 4 : (*p & 0xF0) == 0xE0 ? 3 : (*p & 0xE0) == 0xC0 ? 2 : 1, k = 0;
  while (k < nb && p[k]) { c[k] = (char)p[k]; k++; }
  c[k] = 0;
  return k ? k : 1;
}

void txt_glifos(TxtEstilo estilo, const char *s, int r, int g, int b,
                float x, float y, float alpha) {
  const unsigned char *p = (const unsigned char *)(s ? s : "");
  if ((int)estilo < 0 || estilo >= TXT_NFONTES) return;
  while (*p) {
    char c[5];
    p += glifoUtf8(p, c);
    if (c[0] != ' ') {
      // Every glyph surface of the same font has the same height (the ascent+descent box; measured on the Mac: ':' comes out 49px like '0'), so the glyphs sit on the same y and the baselines stay on the line.
      TxtLinha l = txt_linha(estilo, c, 255, 255, 255, 255);
      if (l.w > 0) txt_desenhar_tom(l, x, y, r / 255.0f, g / 255.0f, b / 255.0f, alpha);
    }
    x += (float)txt_largura(estilo, c);
  }
}

float txt_glifos_largura(TxtEstilo estilo, const char *s) {
  const unsigned char *p = (const unsigned char *)(s ? s : "");
  float w = 0.0f;
  if ((int)estilo < 0 || estilo >= TXT_NFONTES) return 0.0f;
  while (*p) {
    char c[5];
    p += glifoUtf8(p, c);
    w += (float)txt_largura(estilo, c);
  }
  return w;
}

// Declared in text.h from the start and NEVER implemented. Nobody called it, so the link passed; the first call broke the ARM build with "undefined reference". On the Mac this does NOT show up: `cc -fsyntax-only` on a loose file links nothing.
TxtLinha txt_linha_corta(TxtEstilo estilo, const char *s, int r, int g, int b,
                         int a, float maxW) {
  return txt_linha_corta_familia(estilo, s, r, g, b, a, maxW,
                                 fonteInterface);
}

static TxtLinha cortaFamilia(TxtEstilo estilo, const char *s, int r, int g,
                             int b, int a, float maxW, TxtFamilia familia,
                             int enfase) {
  // Translate BEFORE cutting: the cut measures the width and inserts the ellipsis, and measuring the Portuguese to draw the English puts the ellipsis in the wrong place, or cuts a text that would have fit whole.
  s = i18n(s);
  // Measures without rasterizing: only the FINAL line becomes a texture (see larguraLinha).
  if (!s || !*s || (float)larguraLinha(estilo, s, familia, enfase) <= maxW)
    return linhaFamilia(estilo, s, r, g, b, a, familia, enfase);
  char buf[512];
  size_t n = strlen(s);
  if (n >= sizeof buf - 4) n = sizeof buf - 4;
  memcpy(buf, s, n); buf[n] = 0;
  // Cuts by WORD while there is space; only when a single word is left does the cut go through the middle of it. Always cutting by character leaves half a word before the ellipsis, and that reads as corrupted text, not as a cut.
  while (n > 0) {
    size_t corte = n;
    while (corte > 0 && buf[corte - 1] != ' ') corte--;
    if (corte > 1) n = corte - 1; else n--;
    // never stop in the middle of a UTF-8 character: half a character becomes tofu
    while (n > 0 && ((unsigned char)buf[n] & 0xC0) == 0x80) n--;
    buf[n] = 0;
    if (!n) break;
    char t[520];
    snprintf(t, sizeof t, "%s\xe2\x80\xa6", buf);
    if ((float)larguraLinha(estilo, t, familia, enfase) <= maxW)
      return linhaFamilia(estilo, t, r, g, b, a, familia, enfase);
  }
  return linhaFamilia(estilo, "\xe2\x80\xa6", r, g, b, a, familia, enfase);
}

TxtLinha txt_linha_corta_familia(TxtEstilo estilo, const char *s, int r, int g,
                                 int b, int a, float maxW,
                                 TxtFamilia familia) {
  return cortaFamilia(estilo, s, r, g, b, a, maxW, familia, 0);
}

TxtLinha txt_linha_corta_enfase(TxtEstilo estilo, const char *s, int r, int g,
                                int b, int a, float maxW, TxtFamilia familia,
                                int enfase) {
  return cortaFamilia(estilo, s, r, g, b, a, maxW, familia, enfase);
}

static void desenhaBlocoLinha(TxtEstilo estilo, const char *s, int r, int g, int b,
                              float x, float y, float larg, float alpha,
                              int reticencias) {
  if (alpha <= 0.0f) return; // medida de bloco sem rasterizar
  if (!reticencias) {
    TxtLinha l = txt_linha(estilo, s, r, g, b, 255);
    txt_desenhar_alpha(l, x, y, alpha);
    return;
  }
  {
    char fim[512];
    size_t n = strlen(s);
    if (n >= sizeof fim - 4) {
      n = sizeof fim - 4;
      while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    }
    memcpy(fim, s, n); fim[n] = 0;
    for (;;) {
      char teste[512];
      snprintf(teste, sizeof teste, "%s\xe2\x80\xa6", fim);
      if (txt_largura(estilo, teste) <= larg) {
        txt_desenhar_alpha(txt_linha(estilo, teste, r, g, b, 255), x, y, alpha);
        return;
      }
      // Removes whole words first; a single long word falls back to UTF-8 codepoints, so an accent is never left half-done.
      size_t corte = n;
      while (corte > 0 && fim[corte - 1] != ' ') corte--;
      if (corte > 0) n = corte - 1;
      else {
        if (!n) break;
        n--;
        while (n > 0 && ((unsigned char)fim[n] & 0xC0) == 0x80) n--;
      }
      fim[n] = 0;
      if (!n) break;
    }
    { TxtLinha l = txt_linha(estilo, "\xe2\x80\xa6", r, g, b, 255);
      txt_desenhar_alpha(l, x, y, alpha); }
  }
}

// LINE BREAK IN UNSPACED WRITING. Japanese and Chinese do not separate words with spaces, so a whole paragraph was ONE "word" for the breaks in this file (and in agendaui.c) and spilled over the edge of the column. Here the paragraph is cut into TOKENS: a word of a spaced script (Latin, Cyrillic, Greek, Hangul) is still the run up to the space, and each CJK character is a token of its own, with two typography rules that apply in both languages (kinsoku): CLOSING punctuation ("、。）」") never opens a line, so it sticks to the previous token; OPENING punctuation ("（「") never closes a line, so it takes the next character along.
// Whoever joins the tokens does NOT put a space between two that were stuck together in the text.
static int cjkLivre(Uint32 cp) {
  return (cp >= 0x2E80 && cp <= 0x9FFF) || (cp >= 0xFF00 && cp <= 0xFFEF);
}
static int naoComecaLinha(Uint32 cp) {
  switch (cp) {
    case 0x3001: case 0x3002: case 0xFF0C: case 0xFF0E: case 0x30FB: case 0xFF1A:
    case 0xFF1B: case 0xFF1F: case 0xFF01: case 0x30FC: case 0x3005: case 0x3009:
    case 0x300B: case 0x300D: case 0x300F: case 0x3011: case 0x3015: case 0xFF09:
    case 0xFF3D: case 0xFF5D: case 0xFF5E: case 0xFF65: return 1;
    default: return 0;
  }
}
static int abreCjk(Uint32 cp) {
  switch (cp) {
    case 0x3008: case 0x300A: case 0x300C: case 0x300E: case 0x3010: case 0x3014:
    case 0xFF08: case 0xFF3B: case 0xFF5B: return 1;
    default: return 0;
  }
}
size_t txt_token_tam(const char *s) {
  const unsigned char *q = (const unsigned char *)s;
  int n = 1;
  Uint32 cp;
  if (!s || !*q || *q == ' ' || *q == '\n') return 0;
  cp = decodifica(q, &n);
  if (cjkLivre(cp) && !naoComecaLinha(cp)) {
    q += n;
    if (abreCjk(cp) && *q && *q != ' ' && *q != '\n') { decodifica(q, &n); q += n; }
    while (*q && *q != ' ' && *q != '\n') {
      cp = decodifica(q, &n);
      if (!naoComecaLinha(cp)) break;
      q += n;
    }
    return (size_t)((const char *)q - s);
  }
  for (;;) {
    q += n;
    if (!*q || *q == ' ' || *q == '\n') break;
    cp = decodifica(q, &n);
    if (cjkLivre(cp) && !naoComecaLinha(cp)) break;
  }
  return (size_t)((const char *)q - s);
}

static float txt_bloco_impl(TxtEstilo estilo, const char *s, int r, int g, int b,
                            float x, float y, float larg, float leading,
                            float alpha, int maxLinhas, int reticencias) {
  // Same reason as the cut: the line break is done on the final text.
  s = i18n(s);
  if (!s || !*s) return 0.0f;
  char linha[512]; linha[0] = 0;
  float usado = 0.0f;
  int nLinhas = 0;
  const char *p = s;
  int espacoAntes = 1;     // o token anterior foi separado deste por espaco? (ver txt_token_tam)
  while (*p && (maxLinhas <= 0 || nLinhas < maxLinhas)) {
    // takes the next token (a word, or one CJK character)
    const char *ini = p;
    int quebra, espaco;
    p += txt_token_tam(p);
    size_t np = (size_t)(p - ini);
    // HARD BREAK AT \n, and this is a fix for a defect seen in a photo.
    //
    // This loop separated words ONLY by space. A \n in the middle of the text became part of the "word", went whole to TTF_RenderUTF8_Blended and came out as .notdef: the little square. Whoever wrote the Settings help footer ("Navegar\nOK Abrir\nVoltar Ir para as categorias") saw three lines in the code and one run-on line with two squares on the TV. The reporter of issue #12 photographed exactly that, and I read the photo as untranslated text, which was something else: these are two defects on the same screen.
    quebra = (*p == '\n');
    espaco = (*p == ' ' || *p == '\n');
    while (*p == ' ' || *p == '\n') { if (*p == '\n') quebra = 1; p++; }

    char tentativa[512];
    size_t nl = strlen(linha);
    if (nl + np + 2 >= sizeof tentativa) {
      if (reticencias) {
        desenhaBlocoLinha(estilo, linha[0] ? linha : ini, r, g, b,
                          x, y + usado, larg, alpha, 1);
        return usado + leading;
      }
      break;
    }
    memcpy(tentativa, linha, nl);
    if (nl && espacoAntes) tentativa[nl++] = ' ';
    memcpy(tentativa + nl, ini, np);
    tentativa[nl + np] = 0;

    int mw = txt_largura(estilo, tentativa);
    if (mw > larg && linha[0]) {
      if (reticencias && maxLinhas > 0 && nLinhas + 1 >= maxLinhas) {
        desenhaBlocoLinha(estilo, linha, r, g, b, x, y + usado, larg,
                          alpha, 1);
        return usado + leading;
      }
      // did not fit: closes the current line and restarts with the word
      if (alpha > 0.0f) {
        TxtLinha l = txt_linha(estilo, linha, r, g, b, 255);
        txt_desenhar_alpha(l, x, y + usado, alpha);
      }
      usado += leading; nLinhas++;
      if (maxLinhas > 0 && nLinhas >= maxLinhas) return usado;
      memcpy(linha, ini, np); linha[np] = 0;
      // A lone "·" separator at the start of the new line is left over from the line above ("... RELEASE ·" / "· NETFLIX"): whoever separates has already stayed up there. It disappears.
      if (np == 2 && (unsigned char)ini[0] == 0xC2 && (unsigned char)ini[1] == 0xB7)
        linha[0] = 0;
      if (reticencias && txt_largura(estilo, linha) > larg) {
        desenhaBlocoLinha(estilo, linha, r, g, b, x, y + usado, larg,
                          alpha, 1);
        return usado + leading;
      }
    } else if (mw > larg && reticencias) {
      // A word without spaces can be bigger than the column. The normal path of txt_bloco keeps the old behaviour; this variant marks the cut and limits the glyph by width, including in long UTF-8 text.
      desenhaBlocoLinha(estilo, ini, r, g, b, x, y + usado, larg, alpha, 1);
      return usado + leading;
    } else {
      memcpy(linha, tentativa, nl + np + 1);
    }
    // Closes the line HERE when the TEXT asked for it, instead of waiting for the width to run out. `linha` may be empty (two \n in a row): then the blank line is drawn on purpose, and it is the gap that whoever wrote the text asked for.
    if (quebra && (maxLinhas <= 0 || nLinhas < maxLinhas)) {
      if (reticencias && maxLinhas > 0 && nLinhas + 1 >= maxLinhas && *p) {
        desenhaBlocoLinha(estilo, linha, r, g, b, x, y + usado, larg,
                          alpha, 1);
        return usado + leading;
      }
      if (linha[0] && alpha > 0.0f) {
        TxtLinha l = txt_linha(estilo, linha, r, g, b, 255);
        txt_desenhar_alpha(l, x, y + usado, alpha);
      }
      usado += leading; nLinhas++;
      linha[0] = 0;
    }
    espacoAntes = espaco;
  }
  if (linha[0] && (maxLinhas <= 0 || nLinhas < maxLinhas)) {
    if (reticencias && maxLinhas > 0 && *p)
      desenhaBlocoLinha(estilo, linha, r, g, b, x, y + usado, larg,
                        alpha, 1);
    else {
      if (alpha > 0.0f) {
        TxtLinha l = txt_linha(estilo, linha, r, g, b, 255);
        txt_desenhar_alpha(l, x, y + usado, alpha);
      }
    }
    usado += leading;
  }
  return usado;
}

float txt_bloco(TxtEstilo estilo, const char *s, int r, int g, int b,
                float x, float y, float larg, float leading, float alpha,
                int maxLinhas) {
  return txt_bloco_impl(estilo, s, r, g, b, x, y, larg, leading, alpha,
                        maxLinhas, 0);
}

float txt_bloco_corta(TxtEstilo estilo, const char *s, int r, int g, int b,
                      float x, float y, float larg, float leading,
                      float alpha, int maxLinhas) {
  return txt_bloco_impl(estilo, s, r, g, b, x, y, larg, leading, alpha,
                        maxLinhas, 1);
}

// Break the same as txt_bloco, but positions each line by its RIGHT EDGE. The duplication with txt_bloco is small and deliberate: unifying the two would need an alignment parameter in every call, and only this case needs it.
float txt_bloco_dir(TxtEstilo estilo, const char *s, int r, int g, int b,
                    float xDir, float y, float larg, float leading,
                    float alpha, int maxLinhas) {
  // Same reason as the cut: the line break is done on the final text.
  s = i18n(s);
  if (!s || !*s) return 0.0f;
  char linha[512]; linha[0] = 0;
  float usado = 0.0f;
  int nLinhas = 0;
  const char *p = s;
  int espacoAntes = 1;
  while (*p && (maxLinhas <= 0 || nLinhas < maxLinhas)) {
    const char *ini = p;
    int quebra, espaco;
    p += txt_token_tam(p);
    size_t np = (size_t)(p - ini);
    // HARD BREAK AT \n, and this is a fix for a defect seen in a photo.
    //
    // This loop separated words ONLY by space. A \n in the middle of the text became part of the "word", went whole to TTF_RenderUTF8_Blended and came out as .notdef: the little square. Whoever wrote the Settings help footer ("Navegar\nOK Abrir\nVoltar Ir para as categorias") saw three lines in the code and one run-on line with two squares on the TV. The reporter of issue #12 photographed exactly that, and I read the photo as untranslated text, which was something else: these are two defects on the same screen.
    quebra = (*p == '\n');
    espaco = (*p == ' ' || *p == '\n');
    while (*p == ' ' || *p == '\n') { if (*p == '\n') quebra = 1; p++; }

    char tentativa[512];
    size_t nl = strlen(linha);
    if (nl + np + 2 >= sizeof tentativa) break;
    memcpy(tentativa, linha, nl);
    if (nl && espacoAntes) tentativa[nl++] = ' ';
    memcpy(tentativa + nl, ini, np);
    tentativa[nl + np] = 0;

    int mw = txt_largura(estilo, tentativa);
    if (mw > larg && linha[0]) {
      TxtLinha l = txt_linha(estilo, linha, r, g, b, 255);
      if (xDir >= 0.0f) txt_desenhar_alpha(l, xDir - l.w, y + usado, alpha);
      usado += leading; nLinhas++;
      if (maxLinhas > 0 && nLinhas >= maxLinhas) return usado;
      memcpy(linha, ini, np); linha[np] = 0;
    } else {
      memcpy(linha, tentativa, nl + np + 1);
    }
    // Closes the line HERE when the TEXT asked for it, instead of waiting for the width to run out. `linha` may be empty (two \n in a row): then the blank line is drawn on purpose, and it is the gap that whoever wrote the text asked for.
    if (quebra && (maxLinhas <= 0 || nLinhas < maxLinhas)) {
      if (linha[0]) {
        TxtLinha l = txt_linha(estilo, linha, r, g, b, 255);
        if (xDir >= 0.0f) txt_desenhar_alpha(l, xDir - l.w, y + usado, alpha);
      }
      usado += leading; nLinhas++;
      linha[0] = 0;
    }
    espacoAntes = espaco;
  }
  if (linha[0] && (maxLinhas <= 0 || nLinhas < maxLinhas)) {
    TxtLinha l = txt_linha(estilo, linha, r, g, b, 255);
    if (xDir >= 0.0f) txt_desenhar_alpha(l, xDir - l.w, y + usado, alpha);
    usado += leading;
  }
  return usado;
}
