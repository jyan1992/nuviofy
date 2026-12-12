// Text: SDL_ttf rasterises to a texture, with a cache by (font, size, string).
// Without a cache, every frame would rasterise the same row titles again:
// rasterising text is expensive and the content here changes little.
#ifndef NV_TEXT_H
#define NV_TEXT_H
#include <stddef.h>
#include "gl_compat.h"

// tvOS scale. Each style carries a size AND a weight: on the device the difference
// between a title and a subtitle comes as much from the weight as from the body, and using
// a single weight flattens the whole hierarchy: that is what made the screen look like
// "everything the same size, some bigger".
typedef enum {
  TXT_TITULO1, TXT_TITULO2, TXT_TITULO3, TXT_HEADLINE,
  TXT_BODY, TXT_CALLOUT, TXT_CAPTION, TXT_CAPTION2, TXT_MINI,
  // The two of the player come from the web app, not from the tvOS scale. They sit at the END
  // of the enum on purpose: the ESTILOS table in text.c is indexed by this order, and
  // inserting in the middle silently shifts all the following styles.
  TXT_PLR_TITULO, TXT_PLR_CORPO, TXT_ROW_TITULO, TXT_HERO_SEC,
  // DETAIL screen, measured on the web app. They do not reuse any tvOS style because none
  // matches: the synopsis there is 26/400 and the TXT_CAPTION here is
  // 22/400: four pixels that change how many lines fit in the block.
  TXT_DET_BOTAO,   // .series-primary-btn      25 / 600
  TXT_DET_META,    // .series-detail-support   25 / 400
  TXT_DET_SIN,     // .series-detail-description 26 / 400
  TXT_DET_META2,   // .detail-meta-row.secondary 23 / 400
  // HERO meta line: 21 / 500, rgb(179,179,179). It is neither TXT_CAPTION
  // (22/400) nor TXT_CALLOUT (28/500): one gets the weight wrong, the other the body, and the
  // line came out either too faded or too heavy against the artwork.
  TXT_HERO_META,
  // Hero synopsis: .home-hero-description, 22/400 full white. TXT_CAPTION
  // has the same body but is grey: the colour comes from whoever draws it, not from the style.
  TXT_HERO_SIN,
  // Top corner of the PLAYER, from the #playerUiRoot block of the web:
  //   .player-clock          26 / 600
  //   .player-ends-at        20 / 400
  //   .player-parental-label 22 / 600
  //   .player-parental-severity and .player-parental-separator 22 / 400
  TXT_PG_RELOGIO, TXT_PG_FIM, TXT_PG_ROTULO, TXT_PG_GRAV,
  TXT_PAINEL_TITULO, TXT_PAINEL_ITEM,
  TXT_CW_TITULO, TXT_CW_META, TXT_CW_BADGE,
  TXT_RANK,
  // External caption: 50%..300% (#439), in steps of 10. The C9 firmware offers
  // only five steps; these fonts belong to the app's own overlay.
  TXT_LEG_50, TXT_LEG_60, TXT_LEG_70, TXT_LEG_80,
  TXT_LEG_90, TXT_LEG_100, TXT_LEG_110, TXT_LEG_120,
  TXT_LEG_130, TXT_LEG_140, TXT_LEG_150, TXT_LEG_160,
  TXT_LEG_170, TXT_LEG_180, TXT_LEG_190, TXT_LEG_200,
  TXT_LEG_210, TXT_LEG_220, TXT_LEG_230, TXT_LEG_240, TXT_LEG_250,
  TXT_LEG_260, TXT_LEG_270, TXT_LEG_280, TXT_LEG_290, TXT_LEG_300,
  // Top 10 numeral of the Dynamic home (NV_TOP10_NUM_CORPO). At the END, after the
  // captions: TXT_LEG_* is counted by arithmetic from TXT_LEG_50.
  TXT_RANK_GRANDE,
  // ISLAND SCALE (Glass UI, mockup "ilha" screen 3, the Social panel): the
  // bodies of the approved CSS, in 1080p px, which none of the styles above had. The
  // panel mixed CALLOUT 28, CAPTION 22 and MINI 15 and came out "similar" to the
  // mockup, never the same: the owner compared them side by side and saw it (02/10, "the mockup
  // is much more polished than the build"). At the END, for the same reason as RANK_GRANDE.
  TXT_ILHA_TITULO,   // .ttl            40 / 700  ("Social")
  TXT_ILHA_SECAO,    // .sec b          22 / 800  ("Hoje", "Esta semana")
  TXT_ILHA_NOME,     // name on the row / poster menu header 24 / 600-700
  TXT_ILHA_CORPO,    // verbo na linha  24 / 400  ("te mandou")
  TXT_ILHA_SEG,      // .sg             19 / 600  (abas segmentadas)
  TXT_ILHA_SUB,      // row title 19 / 400
  TXT_ILHA_NUM,      // .sg .n          16 / 400  (contagem da aba)
  TXT_ILHA_HORA,     // when            15 / 400  ("há 15 min")
  TXT_ILHA_INICIAL,  // .av             20 / 700  (inicial no disco de 52)
  // Spotlight and poster menu (mockup screens 6 and 7): the name on a result row
  // (22/600, in Bold: the embedded Inter has no 600), the best result's meta
  // (19/400), the genre (17/400) and the support text of the rows (16/400).
  TXT_ILHA_ITEM, TXT_ILHA_META, TXT_ILHA_GENERO, TXT_ILHA_APOIO,
  // The island's CONFIRMATION (mockup screen 7): the question in 36/700 and the running
  // text in 20/400. QUESTION and not TITLE: the 40/700 of the Social already carries the name.
  TXT_ILHA_PERGUNTA, TXT_ILHA_TEXTO,
  // THE HIGHLIGHTED PART of the clock island's sentence ("Ana recommended
  // Fallout", ilha.c): the TXT_BODY body (25) in Bold, because the 600 of the
  // mockup in light text over the dark centre is Bold by the optical rule of
  // text.c. At the END, for the same reason as TXT_RANK_GRANDE.
  TXT_ILHA_FORTE,
  // SETTINGS IN THE GLASS UI (mockup ajustes-mockup.html, 03/10): the bodies that the island
  // scale did not have. Index 21/500, row label 23/500, value
  // 20/500, On chip 17/600, inspector title 32/700, key 14/700,
  // state 18/400, uppercase 13/700, and the tiny bodies of the home in
  // miniature (9) and the large numbers of the panels. BELOW ~24 px THE BODY
  // IS THE MOCKUP'S + ~8%: the embedded InterDisplay is narrower than the browser's Inter
  // (DESIGN.md §4: measure the width). "Style, rows..." at 19 px
  // measures 399 px against 442 in the mockup.
  TXT_AJ_ITEM, TXT_AJ_ROTULO, TXT_AJ_VALOR, TXT_AJ_CHIP, TXT_AJ_INSP,
  TXT_AJ_KBD, TXT_AJ_ESTADO, TXT_AJ_CAPS13, TXT_AJ_MINI9, TXT_AJ_MINI9B,
  TXT_AJ_VALOR18, TXT_AJ_NUM58, TXT_AJ_NUM64, TXT_AJ_NUM110, TXT_AJ_TIT28,
  TXT_AJ_MINI12, TXT_AJ_MINI13, TXT_AJ_MINI14, TXT_AJ_16B,
  TXT_AJ_SUB, TXT_AJ_SEG, TXT_AJ_18, TXT_AJ_SECAO, TXT_AJ_TEXTO, TXT_AJ_NOME,
  // PLAYER SCALE IN THE GLASS UI (mockup approved on 03/10, player-mockup.html):
  // the CSS body and weight, with 600/800 in Bold by the optical rule of text.c.
  // TXT_G<body><R|M|B> = Regular, Medium, Bold. At the END of the enum, as the
  // comment on TXT_RANK_GRANDE asks.
  TXT_G14B,   // kbd das dicas                    14 / 700
  TXT_G16B,   // language face, grid label 16 / 600-800
  TXT_G18R,   // apoio a direita ("AIOStreams")   18 / 400
  TXT_G18M,   // what is missing in Seekr         18 / 500
  TXT_G19M,   // "termina as" da pilula           19 / 500
  TXT_G20B,   // neighbours' time in Seekr        20 / 600
  TXT_G20M,   // valor a direita na linha         20 / 500
  TXT_G21B,   // rotulo de botao (.pb, .btn)      21 / 600
  TXT_G22M,   // linha do guia parental           22 / 500
  TXT_G23B,   // linha do menu de visto           23 / 600
  TXT_G26B,   // tempo do Seekr, "Abrindo fonte"  26 / 600-700
  TXT_G28B,   // reminder title                   28 / 700
  TXT_G30B,   // "T1 E3" do OSD                   30 / 600
  TXT_G30M,   // "· The Head" do OSD              30 / 500
  TXT_G52B,   // programme on the channel OSD     52 / 700
  // APP LOG IN THE GLASS UI (logs-mockup.html, 03/10). TXT_MONO* are the
  // embedded JetBrains Mono (fonts/JetBrainsMonoNL-*.ttf, the variant WITHOUT ligatures: the "->" of the log has to come out as two characters): ONLY the log lines
  // and what the person types/reads as code use them. Without the file, they fall back to
  // the interface font. The bodies are the CSS ones: the mono is the same font as the mockup,
  // so it does not take the +8% of the InterDisplay. TXT_LOG* are the Inter bodies that the
  // scale above did not have. At the END of the enum, as TXT_RANK_GRANDE asks.
  TXT_MONO18,   // linha do log (.lgl)              18 / 400
  TXT_MONO18B,  // numero da linha "quadros"        18 / 600
  TXT_MONO16,   // area do log (.ar 15,5/500), host 16 / 400
  TXT_MONO15,   // tempo da etapa, linha [tv]       15 / 400
  TXT_MONO14,   // log no pacote (.pacote .lgl)     14 / 400
  TXT_MONO13,   // area no pacote, etiquetas [tex]  13 / 400
  TXT_MONO19,   // comando no painel vazio          19 / 400
  TXT_LOG_N44,  // fps no inspetor                  44 / 800
  TXT_LOG_T34,  // empty-state and tips title       34 / 700
  TXT_LOG_COD,  // codigo do registro (ladrilhos)   88 / 800
  TXT_LOG_19B,  // chip "Enviar agora", contagem    18 / 600
  TXT_LOG_18B,  // numero forte no medidor          17 / 600
  TXT_MONO14B,  // "frames" line number in the package 14 / 600
  TXT_LOG_T31,  // "App log" beside the clock       30 / 700
  // WHAT'S NEW IN 1.8.0 AND USER GUIDE (mockups approved on 03/10). At the END,
  // as the comment on TXT_RANK_GRANDE asks.
  TXT_NOV_TITULO,   // .c-tit do cartao de novidades  50 / 700
  TXT_G28R,   // "Você está na" of the update card (mockup 26/400; the
              // InterDisplay is ~9% narrower than the browser's Inter)
              // SETTINGS V2 (ajustes-v2.html, approved on 03/10): the large menu, the
              // 96 px list and the 40/26 inspector. Bodies measured against the mockup (the
              // InterDisplay is narrower than the browser's Inter). At the END of the enum.
  TXT_V2_MENU,     // rotulo do menu de categorias (36/500)
  TXT_V2_MENU_B,   // rotulo da categoria aberta/em foco (36/600)
  TXT_V2_26,       // descricao, sub, meta, dicas grandes (24/400)
  TXT_V2_TIT,      // list and editor title (52/700)
  TXT_V2_KICK,     // list and inspector kicker (18/700)
  TXT_V2_CHIP,     // chip Ligado/Avancados (22/600)
  TXT_V2_GRUPO,    // cabecalho de grupo (26/800)
  TXT_V2_24,       // group count, inspector tips (22/400)
  TXT_V2_ROT,      // rotulo da linha (32/500)
  TXT_V2_28,       // row value, inspector help (28 and 26/400)
  TXT_V2_SEG,      // segmentado e chips de grupo (24/600)
  TXT_V2_INSP,     // inspector title (40/700)
  TXT_V2_KBD20,    // summary tips key (20/700)
  TXT_V2_KBD18,    // inspector tips key (18/700)
  TXT_V2_NUM,      // contagem do resumo (52/800)
  TXT_V2_NUM150,   // numero do editor (150/800)
  TXT_V2_36B,      // unidade do editor (34/600)
  TXT_V2_18,       // position in the Home order (17/400)
  // Settings A3 (04/10): the compact list and the title of the artwork column.
  TXT_V2_LN,       // rotulo da linha compacta (24/500)
  TXT_V2_LN_B,     // rotulo da linha em foco (24/600)
  TXT_V2_A3TIT,    // option title under the artwork (46/700)
  // COVER LIST of Saved (side panel), ~17% above the island scale.
  TXT_ILHA_NOME_L, TXT_ILHA_SUB_L, TXT_ILHA_HORA_L,
  // GUIDE OF 2.0 (novidades20.c): the "Nuvio 2.0" of the hero (mockup 120/800) and the bold of the
  // chapter sentences (24/600, pair of TXT_V2_24).
  TXT_W20_HERO, TXT_W20_24B,
  TXT_DESC_HORA,   // screensaver clock (230, Montserrat ExtraLight; digits and ':' only)
  // SETTINGS 2.0.3 (mockup v3, approved on 07/10): the mockup bodies at 1920 with
  // the Settings at the 80% standard (body = mockup px / 0.8). At the END of the enum.
  TXT_V3_NOME,     // category card name (33 / 700 in the mockup)
  TXT_V3_VALOR,    // valor do cartao (26 / 400)
  TXT_V3_CHIP,     // pilulas do alto (23 / 600)
  TXT_V3_CHIP_R,   // a parte de estado da pilula (23 / 400)
  TXT_V3_DESC,     // discovery card title (29 / 700)
  TXT_V3_SUB,      // discovery card line, index group (23 / 400)
  TXT_V3_LN,       // rotulo da linha (26 / 500)
  TXT_V3_LN_B,     // rotulo da linha em foco (26 / 700)
  TXT_V3_GRP,      // cabecalho de bloco da lista (26 / 700)
  TXT_V3_VAL,      // valor da linha (26 / 400)
  TXT_V3_BEN,      // frase de beneficio da linha em foco (20 / 400)
  TXT_V3_PILL,     // "Ligado"/"Desligado" escritos (21 / 600)
  TXT_V3_SELO,     // THIS TV, THIS PROFILE, ADVANCED, LG ONLY (14 / 700, uppercase)
  TXT_V3_INSP,     // texto do inspetor (22 / 400)
  TXT_V3_INSP_B,   // "O que muda:" (22 / 700)
  // Detail meta line in the weight of Nuvio Desktop (owner, 12/10/2026): year and
  // duration in Bold white, genres in the middle weight (SemiBold in JetBrains Sans,
  // Medium in the others). Same body as the synopsis (NV_FT_DET_SIN).
  TXT_DET_META_FORTE,   // ano, duracao       26 / 700
  TXT_DET_META_GEN,     // generos            26 / 600
  // APPLE TV BAR (menu.c; owner, 14/10: "the sidebar font has to be
  // heavier and the streaming title can be more striking"). Item label
  // one weight above TXT_DET_META (Regular); larger section header
  // and in Bold, drawn in uppercase with tracking.
  TXT_TV_ROTULO,        // item da barra       25 / 500
  TXT_TV_SECAO,         // "STREAMING"         24 / 700
  TXT_HERO_SIN_GRANDE, // optional hero synopsis, 24/400
  // #477: corpos exclusivos das sinopses; 100% usa o original.
  TXT_SINOPSE_19, TXT_SINOPSE_21, TXT_SINOPSE_22, TXT_SINOPSE_23,
  TXT_SINOPSE_24, TXT_SINOPSE_25, TXT_SINOPSE_26, TXT_SINOPSE_27,
  TXT_SINOPSE_28, TXT_SINOPSE_29, TXT_SINOPSE_30, TXT_SINOPSE_31,
  TXT_SINOPSE_33, TXT_SINOPSE_34, TXT_SINOPSE_35, TXT_SINOPSE_39,
  TXT_SINOPSE_20, // 125% de 16px; append-only, preserva os estilos anteriores
  TXT_MUS_TIT, TXT_MUS_ART, TXT_MUS_TRACK, TXT_MUS_KICK, TXT_MUS_17, TXT_MUS_16,
  TXT_HERO_META_G,  // hero info Grande, 24/500
  TXT_HERO_META_GG, // hero info Muito grande, 27/500
  TXT_NUV_ROW_TITULO, // Casa (07/12/2026): Nuviofy row title, 28/600 (mockup D)
  TXT_NFONTES
} TxtEstilo;

// Caption size band in % (the same one that TXT_LEG_50..TXT_LEG_300
// encodes in steps of 10). The only source of the limits: whoever writes, whoever cycles,
// whoever draws and the second caption clamp here.
#define TXT_LEG_PCT_MIN 50
#define TXT_LEG_PCT_MAX 300

// w/h in layout units. pw/ph = texture size in pixels, filled
// only for lines of the enlarged layer (gfx_escala); 0 on the normal path.
typedef struct { GLuint tex; int w, h; int pw, ph; } TxtLinha;

// A selecao de interface e legenda usa IDs compartilhados, mas preferencias
// independentes. Preserve os IDs legados: ficam gravados em dados existentes.
typedef enum {
  TXT_FAMILIA_INTER = 0,
  TXT_FAMILIA_LG,
  TXT_FAMILIA_DROID,
  TXT_FAMILIA_MONTSERRAT,
  TXT_FAMILIA_ROBOTO,
  TXT_FAMILIA_ATKINSON,
  TXT_FAMILIA_JETBRAINS,
  TXT_FAMILIA_N,
  // Imported identities; never persisted as bundled family IDs.
  TXT_FAMILIA_IMPORTADA1 = 100, TXT_FAMILIA_IMPORTADA2, TXT_FAMILIA_IMPORTADA_UI
} TxtFamilia;

extern const char *const TXT_FAMILIAS_PT[TXT_FAMILIA_N];

// The interface and the caption keep independent preferences. The interface family affects only txt_linha()/the blocks and invalidates the text
// textures when it changes; txt_linha_familia calls keep using the
// family the caller chose for the caption.
void txt_definir_fonte_interface(TxtFamilia familia);
TxtFamilia txt_fonte_interface(void);
// Memory warning: empties the grid of rasterised lines (text textures),
// which come back into existence on demand. Only the drawing thread calls it.
void txt_aliviar(void);
// BODY AND WEIGHT of a style, for testing and diagnostics (the drawing does not use it).
void txt_estilo_medidas(TxtEstilo estilo, int *corpo, int *peso);
// Which font would draw the line `s` in the given style, as text ("principal",
// "inter", "reserva:CJK:/caminho"). For testing and diagnostics; NULL = none.
// A caption line already broken -> visual order, Arabic shaped only if the font has
// the presentation forms (bidi.c). Returns as bidi_visual_utf8.
int txt_bidi_legenda(TxtFamilia familia, TxtEstilo estilo, const char *in, char *out, size_t tam);
const char *txt_fonte_da_linha(TxtFamilia familia, TxtEstilo estilo, const char *s);
// The VISUAL text that the line would draw (Arabic/Hebrew shaped and in right-to-left
// order; Latin the same as `s`), in how many font runs
// (the Arabic fallback has no Latin: the rest comes from the interface font) and, on return,
// how many characters have no glyph (the little square). -1 without a font.
// For testing and diagnostics.
int txt_visual_da_linha(TxtFamilia familia, TxtEstilo estilo, const char *s,
                        char *out, size_t tam, int *nCorridas);

// Instrumentation: how many lines were RASTERISED (not from the cache) in the
// frame and how long that cost. Rasterising text is the most expensive operation
// that happens inside a frame, and without a counter there is no telling whether a
// jank came from there or from the texture upload.
extern int    txt_rasterizadas;
// Evictions of the line cache. Non-zero with the screen still = the table
// does not fit what the screen draws, and the text flickers.
extern int    txt_despejos;
extern double txt_ms;
// Lines refused for lack of rasterisation budget (they came back empty).
// Read the difference before/after drawing a block: zero = the block is
// whole on screen; non-zero = lines are still missing (next frame).
extern int    txt_pendentes;
// Width in layout units that txt_linha() would give, WITHOUT rasterising or
// spending budget. To measure/break text; it draws nothing.
int  txt_largura(TxtEstilo estilo, const char *s);
int  txt_largura_familia(TxtEstilo estilo, const char *s, TxtFamilia familia);
// Casa (2026-12-12): the width a text with numbers may ever need with that many digits. The digits of
// the interface font are proportional ("10:11" is narrower than "10:08"), so every pill measured on a
// clock or a counter grew and shrank by a few pixels. Use it for the BOX, never for the text itself.
static inline float txt_largura_fixa(TxtEstilo estilo, const char *s) {
  static const char LARGO[3] = { '0', '4', '8' };
  char b[192];
  int k, i, w, m = 0;
  for (k = 0; k < 3; k++) {
    for (i = 0; s[i] && i < (int)sizeof b - 1; i++) b[i] = s[i] >= '0' && s[i] <= '9' ? LARGO[k] : s[i];
    b[i] = 0;
    if ((w = txt_largura(estilo, b)) > m) m = w;
  }
  return (float)m;
}

// `dirRecursos` is the folder that contains fonts/. On the device it is the app folder; on the
// Mac, the bundle folder: without this parameter the font was only looked for beside the
// executable, and running locally fell straight back to the fallback.
// `escala` is the ratio between the buffer and the layout canvas (2 on a 4K TV, 1 at
// 1080p). The fonts are opened at this size and the returned line keeps
// measuring in layout units: see text.c.
int  txt_iniciar(const char *dirRecursos, float escala);
void txt_encerrar(void);

// Returns the cached line. Colour in 0..255. Never returns NULL; on failure, w/h = 0.
// Resets the frame's rasterisation budget. Call it once per frame, before
// drawing; without it the budget runs out and the text disappears.
void txt_novo_quadro(void);

TxtLinha txt_linha(TxtEstilo estilo, const char *s, int r, int g, int b, int a);

// Same as txt_linha, but chooses an explicit family. Used by the caption
// to keep its preference independent of the interface. An unavailable family
// falls back to the active one and logs the problem once.
TxtLinha txt_linha_familia(TxtEstilo estilo, const char *s, int r, int g,
                           int b, int a, TxtFamilia familia);

// A line that NEVER goes past `maxW`: it cuts by word (or by character, if a
// single word already overflows) and closes with "…". Content that comes from outside (addon name,
// TMDB genre) has no guaranteed length, and without a cut it invades
// the neighbouring column: that is what showed up in the Top 10 and in the track sheet.
TxtLinha txt_linha_corta(TxtEstilo estilo, const char *s, int r, int g, int b,
                         int a, float maxW);
TxtLinha txt_linha_corta_familia(TxtEstilo estilo, const char *s, int r, int g,
                                 int b, int a, float maxW, TxtFamilia familia);

// EMPHASIS, only for the ASS caption. Bold and italic here are SYNTHETIC (the
// package does not ship an italic face); see the long note in linhaFamilia, in
// text.c. For the rest of the app the weight still comes from the style, which is a
// source-of-truth font file: do not use this to make a title bold.
#define TXT_ENF_NEGRITO 1
#define TXT_ENF_ITALICO 2
TxtLinha txt_linha_corta_enfase(TxtEstilo estilo, const char *s, int r, int g,
                                int b, int a, float maxW, TxtFamilia familia,
                                int enfase);

// Desenha no canto superior esquerdo (x,y).
void txt_desenhar(TxtLinha l, float x, float y);
void txt_desenhar_alpha(TxtLinha l, float x, float y, float alpha);
void txt_desenhar_peso(TxtLinha l, float x, float y, float alpha, float peso);
// Caption border (b = texture in the border colour): 1 = opaque outline in 8
// directions, 2 = offset shadow. Draw BEFORE the text.
void txt_desenhar_borda(TxtLinha b, float x, float y, int borda, float alpha);
// Multiplies only the RGB of the texture (0..1); keeps the alpha and the pixel fit.
void txt_desenhar_tom(TxtLinha l, float x, float y, float cr, float cg, float cb, float alpha);

// Draws with SPACING between letters (tracking) and returns the total width.
// SDL_ttf has no tracking, and the tvOS page title depends on it: without the wide
// spacing the same text in uppercase looks like shouting, not like a header. Pass
// x = -1 just to measure, without drawing.
float txt_tracking(TxtEstilo estilo, const char *s, int r, int g, int b,
                   float x, float y, float alpha, float tracking);

// LIVE TEXT: draws `s` glyph by glyph, each character a line of ONE letter
// rasterised in WHITE and tinted on the spot (GFX_TEXTO takes the colour in the uniform,
// not from the texture's RGB). For text that changes with the scene's clock: seek
// time, percentages, the IP being typed: a new value reuses glyphs that are already
// in the cache instead of rasterising and uploading a new texture (~2.4 ms on the C9,
// measured) in the middle of the scroll. It loses the kerning BETWEEN characters, which does not
// show in digits and short badges; a sentence with words goes through txt_linha.
void txt_glifos(TxtEstilo estilo, const char *s, int r, int g, int b,
                float x, float y, float alpha);
// The width of what txt_glifos would draw, WITHOUT drawing: whoever centres live text
// has to measure in the same way it draws.
float txt_glifos_largura(TxtEstilo estilo, const char *s);

// Draws BROKEN text in lines that fit in `larg`, returning the height
// used. Without it, any text of variable size (episode synopsis,
// title name) leaks into the neighbouring column: there is no "write short enough"
// when the content comes from outside.
// Size in bytes of the next TOKEN of a line break that starts at `s` (0 if
// `s` ends, or starts at a space or \n): the word up to the space, or ONE CJK
// character with the punctuation that cannot open a line. Whoever breaks text on its
// own (agendaui.c) uses this instead of looking for the space, otherwise Japanese and
// Chinese become a single "word" and overflow the column. When joining tokens, it only puts a
// space between two that came separated by a space in the text.
size_t txt_token_tam(const char *s);

// With alpha = 0, the blocks only measure: same break, no rasterisation or GL.
float txt_bloco(TxtEstilo estilo, const char *s, int r, int g, int b,
                float x, float y, float larg, float leading, float alpha, int maxLinhas);

// Same as txt_bloco, but indicates with an ellipsis when `maxLinhas` omits text.
// A word longer than the line is also cut with an ellipsis without overflowing
// the width. maxLinhas <= 0 keeps the behaviour with no line limit.
float txt_bloco_corta(TxtEstilo estilo, const char *s, int r, int g, int b,
                      float x, float y, float larg, float leading,
                      float alpha, int maxLinhas);

// Same block, but RIGHT-ALIGNED: each line ends at `xDir`. The credits in the
// bottom-right corner need this: left-aligned, they come out with a jagged edge
// against the card's margin.
float txt_bloco_dir(TxtEstilo estilo, const char *s, int r, int g, int b,
                    float xDir, float y, float larg, float leading,
                    float alpha, int maxLinhas);

#endif
