// AGENDA screen: the TIMELINE of the series being followed.
//
// ---------------------------------------------------------------------------
// THE FINISHING OF THE MOCKUP (Glass UI "island", screen 8; out/2026)
//
// The owner put the capture beside the approved mockup: "the mockup is much more polished than the build, we cannot get it wrong". The measures are now his (see "THE APPROVED MOCKUP MEASURES" below), and what changed in structure was:
//   - the origin strip "HOJE" and the month headers are gone: today is the point on the thread (accent with a halo) and the label/numeral on the accent; a date from another month is written "4/11" in its own numeral;
//   - the thread became 2 px of white at 8%, without nodes per row, only the today point;
//   - the date sits at the TOP of the row (its header), not centered on the card;
//   - the card runs to the right margin, grows on focus (poster 70x100 -> 90x130, title 27.5 -> 32, synopsis below) and focus is only surface;
//   - the circular bell became the CHIP "Lembrete ativo" (accent at 22%, text in the accent) / "Lembrar-me" (glass), on every row that can have a reminder;
//   - the long date in the corner and the sentence "OK abre as opcoes...", which the mockup does not have, are gone. List/Month alternates between the timeline and the monthly grid; both views use the same dates and series already stored by Agenda.
// The historical notes below still hold as far as DATA is concerned (where each text comes from, what is never invented); the drawing is this one's.
//
// ---------------------------------------------------------------------------
// THE "LESS INK, MORE AIR" STEP (set/2026)
//
// The structure did not change (station, axis, content) because it was already the right answer to the screen's question. What changed was the WEIGHT of each piece, in the direction of the request "more elegant, more minimalist":
//   - the axis got thinner (2px, alpha 0.22) and the nodes shrank (13/21): the timeline holds the screen without shouting;
//   - the small labels (weekday, months, "sem data") became spaced caps, the voice that only "HOJE" had, extended to the whole screen;
//   - the top right corner, empty since forever, got today's date written out: the only calendar piece the station does not give;
//   - the focus slab got a 26px corner and more breathing room around the poster;
//   - the three text lines of the row breathe more (7/6 instead of 5/4).
// No new string: the header date is composed of pieces that already exist translated (agenda_semana_nome, desc_data_extenso).
//
// ---------------------------------------------------------------------------
// WHY AN AXIS, and not the pill list that was here
//
// The screen's question is temporal ("what leaves, and when"). The previous version already got right not being a grid of posters, but it answered with a STACK OF PILLS of equal height: seven dark rectangles, seven loose dates on the left, and nothing saying those dates sit on one line of time. The owner saw the capture and asked for "Agenda more elegant, like a timeline, calendar, minimalist, but with a lot of useful information".
//
// So the screen became what it was already meant to be:
//
//   HOJE  ──────────────────────────────  setembro 2026
//    qui
//     18  ●  [poster]  Fundacao            Ultimo episodio em 12 de     (~)
//  hoje   │            T3E9 · The Last...  setembro de 2026          Lembrete
//         │            Final da temp...    Gaal e Salvor chegam a       ativo
//         │                                Trantor no dia em que o
//     19  ●  [poster]  The Last of Us      Imperio anuncia o fim da…
//  amanha │            T2E4 · Day One
//
// Three fixed columns with an axis between them: the STATION (weekday, day numeral, how much time is left), the AXIS with one node per series, and the CONTENT. The numeral and the node stay at the SAME y, and that is what makes the date column read as a calendar instead of as labels.
//
// MINIMALIST MEANS ABOUT INK, NOT ABOUT INFORMATION. The unfocused row shows three texts (title, episode, support line) and no background rectangle: what draws the structure is the 3px axis, not seven boxes. The FOCUSED row is the only one that gets a surface.
//
// ---------------------------------------------------------------------------
// THE FOCUSED ROW DOES NOT GROW ANYMORE, it FILLS the space it already had empty
//
// Until now the focused row opened 86px downward to fit the synopsis, and the result was a 254px slab with the bottom third empty and the WHOLE RIGHT HALF empty. The owner looked at the screen and said: "when it is selected it does not look good, it clashes, it is too big without information, we can shrink it and put more information in the right corner".
//
// The two complaints have ONE fix, and that is why it is this one: the content that was underneath moved to the right. The focused row now has the SAME height as the unfocused one (177px, measured: 153 of poster + 12 of breathing room on each side), the right column stopped being dead space, and the screen stopped pushing three rows down every time the focus moves one step, which was, at 3 m, the movement that drew the most attention on this screen.
//
// The content column became TWO sub-columns of fixed width in both states (58% / 42% of what is left after the poster and the alarm strip):
//
//   LEFT   title, T<n>E<n> · name, milestone · network · duration · seasons
//   RIGHT  when the PREVIOUS episode aired, and the synopsis of the NEXT one
//
// The left width is the SAME focused or not. Shrinking the column only on focus would make the title fit or not fit depending on the focus, and a title that changes its ellipsis on receiving focus reads as a defect.
//
// WHAT WAS REJECTED ON THE RIGHT, and why:
//   - repeating network/duration/seasons: they are already on the third line of the left, and the request was "more information", not "the same two things twice";
//   - repeating the milestone ("Final da temporada"): it is the reason someone sets the reminder, so it has to appear ALSO on the unfocused row. Taking it from the left to decorate the right would lose information where it matters most;
//   - repeating the full date: the numeral, the weekday and "em 3 dias" are already in the station, 300px away;
//   - filling the right with anything when the series has neither synopsis nor previous episode: then the column is EMPTY on purpose. See PRODUCT.md: metadata is not invented to fill space. The row stays at 177px, which is the right size for what it says.
//
// What was LEFT OVER is what the left never said: the synopsis of the next episode (which only existed in the focused state and lived underneath) and the DATE OF THE PREVIOUS EPISODE, which was already in the cache (`dataUlt`) and was only used when there was no next one: and it is the answer to "am I up to date with this series?".
//
// ---------------------------------------------------------------------------
// FOCUS: a light surface FILLED with DARK text, no outline, the same rule as the side menu and the Settings rows. Light text on a light surface has already disappeared twice in this repository. The change of text colour is a STEP at f > 0.5 and not a continuous blend: txt_linha caches by colour, and interpolating would create a new texture every frame.
//
// The filled surface covers only the CONTENT column. Filling the whole row made the axis and the day numeral vanish inside it, and the screen stopped being a calendar exactly on the row the owner was looking at.
//
// ---------------------------------------------------------------------------
// WHAT THE ROW SAYS, and where each piece comes from
//
// Every text on this screen comes from the /tv/<id> body that agenda.c ALREADY downloads. No new request, no new API, nothing invented:
//   title/poster     local catalog
//   T<n>E<n> · name  next_episode_to_air
//   milestone        next_episode_to_air.episode_type ("Final da temporada")
//   network/duration networks[0].name, runtime / episode_run_time
//   seasons          number_of_seasons
//   synopsis         next_episode_to_air.overview: ONLY on the FOCUSED row
//   previous         last_episode_to_air.air_date: ONLY on the FOCUSED row, in the right column, and only when there is a future date (without it the left column already spends the second line with the same sentence: see desenhaConteudo)
//
// The owner also asked for "news about the series" and "important quotes". This app has no source for either: no news API is connected here, and TMDB has no quote endpoint. What does exist is the episode MILESTONE, which is literally "what matters on this date" said by the source itself: premiere, season finale, midseason return. It is the closest one can get without inventing, and inventing is what PRODUCT.md forbids.
//
// NO DATE DOES NOT BECOME A DATE. Series that have ended, been cancelled or have no announcement fall after a separator, with a DASHED axis and the situation in place of the numeral. "A definir" written where a day should be is invented metadata.
#include "menu.h"
#include "agendaui.h"
#include "agenda.h"
#include "gfx.h"
#include "text.h"
#include "sinopse.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "ajustes.h"
#include "idioma.h"
#include "noticias.h"
#include "idiomacod.h"
#include "catalogo.h"
#include "badges.h"
#include "descoberta.h"
#include "noticia.h"
#include "leitura.h"
#include "qr.h"
#include "visto.h"
#include "vistoep.h"
#include "textogate.h"
#include "layout.h"
#include "escala.h"
#include "ponteiro.h"
#include "rolagemtoque.h"
#include <stdlib.h>
#include <time.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

// INTERFACE SIZE, WITH A FLOOR OF 120% (owner's request: the Agenda starts at 120%). The effective scale is escala_min(1,2) (escala.h): 120% by default, follows the setting above that. The Agenda's virtual screen is always 1920/s x 1080/s, in measures, in the event and in the drawing, and only the public drawing binds the scale (AG_ESC_INI/FIM), as escala.h requires.
#define AG_ESCALA_MIN 1.2f
// Forced scale only while the Social panel draws the Agenda list with the SAME pieces of this screen (agendaui_painel_*): there the unit is already the pixel of the panel's virtual screen, and P() has to be the identity.
static float escForcada;
static float escModal;
static float agEscala(void) { return escForcada > 0.0f ? escForcada : escModal > 0.0f ? escModal : escala_min(AG_ESCALA_MIN); }
static int agColunaUnica(void) {
#ifdef NV_TOUCH_UI
  float w = NV_LAYOUT_REAL_W, h = NV_LAYOUT_REAL_H;
  return layout_modo_mobile() && escForcada <= 0.0f && w > 0.0f && h > 0.0f &&
         fmaxf(w, h) / fminf(w, h) >= 1.7f;
#else
  return 0;
#endif
}
#define AG_ESC_INI() ESCALA_MIN_INI(AG_ESCALA_MIN)
#define AG_ESC_FIM() ESCALA_MIN_FIM()
#undef NV_TELA_W
#undef NV_TELA_H
#define NV_TELA_W (NV_LAYOUT_REAL_W / agEscala())
#define NV_TELA_H (NV_LAYOUT_REAL_H / agEscala())

// --- THE MEASURES OF THE APPROVED MOCKUP (Glass UI "island", screen 8; out/2026) -----
//
// Owner, looking at the capture beside the mockup: "the mockup is much more polished than the build, we cannot get it wrong". The numbers here are those of glass-ilha.html at 1920x1080 pixels, and not a reinterpretation: a page with 64 at the top, a date column of 96 aligned right, 28 of gap up to a 2 px thread and another 28 up to the cards; corner card 26 with inset 16/22; poster of 70x100 at rest and 90x130 on focus; 14 between cards. The card runs to the right margin: the approved mockup (02/10) is later than the request for a narrow card (21/09).
#define AG_TOPO         64.0f
// The MONTH margin: 80 virtual = the 96 real of C1 (see c1()), so the month grid starts in the same column as the title. The fixed rail (144 real) is divided by the scale: the virtual screen is smaller.
#define AG_MARGEM 80.0f
static float agX(void) { return ajustes_rail_largura_fixa() / agEscala() +
                              (agColunaUnica() ? 48.0f / agEscala() : AG_MARGEM); }
static float agFim(void) { return NV_TELA_W - (agColunaUnica() ? 48.0f / agEscala() : AG_MARGEM); }
#define AG_LISTA_Y     218.0f   // reserves a band below the subtitle for the controls
#define AG_EST_W        96.0f   // coluna de datas
#define AG_EIXO_GAP     28.0f
#define AG_EIXO_W        2.0f
#define AG_CARD_RAIO    26.0f
#define AG_CARD_PX      22.0f
#define AG_CARD_PY      16.0f
// THE ROW HEIGHT comes from the poster: 16 + 100 + 16 at rest. On focus the mockup asks for min-height 150 + 2 x 16 = 182, which is where a one-line synopsis and the 130 poster fit; a two-line synopsis or the news hint go beyond that, and then the height is the measured one (alturaFoco).
#define AG_LINHA_H     132.0f
#define AG_FOCO_H      182.0f
#define AG_LINHA_GAP    14.0f
#define AG_CZ_W0        70.0f
#define AG_CZ_H0       100.0f
#define AG_CZ_W1        90.0f
#define AG_CZ_H1       130.0f
#define AG_CZ_RAIO      14.0f
#define AG_CZ_GAP       24.0f   // cartaz -> texto, e texto -> chip
#define AG_CHIP_H       44.0f
#define AG_SIN_W       880.0f   // max-width da sinopse
#define AG_SIN_LD17     25.5f   // 17 px x line-height 1,5
#define AG_FAIXA_H      56.0f   // o separador "SEM DATA PREVISTA"
#define AG_TRACO        10.0f   // traco e vao do fio tracejado
#define AG_PONTO        14.0f   // the today point on the thread; the halo is +6 on each side
// BODIES THAT text.c DOES NOT HAVE. The mockup uses 36/800 for the numeral, 26-30/700 for the title, 17/16/15 for the support lines: none is a table style, and a new style there would conflict with whoever edits text.c in parallel. So the text is rasterized at the closest style ABOVE it, with the same weight, and drawn reduced (txtEsc): shrinking 5-25% with GL_LINEAR does not blur; enlarging would.
#define AG_CIT_MAX          2
// The step of the panels' running text lines (headline, news) and the ceiling of the wrap cache (AG_SIN_MAX, also the size of the agQuebra buffer).
#define AG_SIN_LD       30.0f
#define AG_SIN_MAX         6
// The poster is what makes you recognize the series before reading the name, and at 3 m it needs the size for that. 102x153, 2:3 like every poster in the app.
//
// 102 IS THE FREE CEILING, not a rounding by eye. tex_obter_larg decides the decoding ceiling by capDeLargura: ceil32(width x scale x 1.25), with a FLOOR OF 128. On the TV (scale 1) any drawing width up to 102 falls on the same floor of 128: 102 x 1.25 = 127.5, which rounds to 128. The first real step is 103: 128.75 raises the ceiling to 160, and the art with it.
//
// MEASURED with tex_estatisticas on the captures of this screen (the `[tex]` that tests/agenda_shot.c prints per photo), and the three numbers come from real runs, not from head arithmetic:
//
//   poster 96   capture -hoje: 5 hot textures, 277 KB
//   poster 102  capture -hoje: 5 hot textures, 277 KB   <- the same byte
//   poster 103  capture -hoje: 5 hot textures, 386 KB   <- +109 KB (+39%)
//
// That is: +6px of art per row cost ZERO, and the 7th pixel costs 109 KB. (In -semdata the same step goes from 192 to 300 KB.) One pixel of width is not seen at 3 m; 109 KB on a TV that already runs close to the texture ceiling is seen when the art of the next row does not load.
#define AG_CARTAZ_W    102.0f
#define AG_CARTAZ_H    153.0f
// Poster corner in PIXELS, converted here. The radius of gfx_cor/gfx_rect is a fraction of the rectangle's HEIGHT, not of the smaller side: the fragment normalizes with `p = (uv-0.5) * vec2(asp,1.0)`, so the vertical half-extent is always 0.5 and `raio * h` is the radius in pixels (see FS_SDF in gfx.c and section 5 of DESIGN.md).
//
// WHAT WAS HERE WAS WRONG, and the comment said the opposite of the code: it divided by AG_CARTAZ_W "because the radius is a fraction of the smaller side". At 96x144 that asked for 10/96 = 0.104 of the HEIGHT, that is 15 px of corner: 50% more than the 10 px the comment claimed to have checked in the capture. Dividing by the height, the number becomes what is written. 12 and not 10 because the poster grew: the corner/height ratio from before (10/144) kept at 153 gives 10.6, and 12 is the corner of the app's other posters at this size.
#define AG_CARTAZ_RAIO (12.0f / AG_CARTAZ_H)

void agendaui_cor_lembrete(int ligado, int sobreClaro,
                           float *r, float *g, float *b) {
  // The clock stopped being a coloured disc: the difference between the states is now in the diameter/thickness of the ring and in the caption, so the drawing can be white and quiet like the reference. On focus, the ink still respects the global rule for the rare white highlight theme.
  if (sobreClaro) {
    *r = *g = *b = ajustes_acento_tinta(NULL, NULL, NULL);
    return;
  }
  if (ligado) { *r = *g = *b = 1.0f; return; }
  *r = *g = *b = 170.0f / 255.0f;
}

void agendaui_despertador(GfxRect r, int ligado, float cr, float cg, float cb,
                          float a, Uint32 agora, Uint32 desde) {
  float s = r.w < r.h ? r.w : r.h;
  (void)ligado; (void)agora; (void)desde;
  if (s <= 0.0f || a <= 0.001f) return;
  // The hand-made clock looked like a font symbol. The Lucide bell lives in a rasterized asset, like the app's other glyphs; without an outer frame it breathes and does not look like a button inside a button. The glyph grows to fill the presence that used to come from the circle, without introducing a fill.
  { GfxRect glifo = { r.x + s * 0.04f, r.y, s * 0.92f, s * 0.92f };
    gfx_icone(glifo, "sino", cr, cg, cb, a); }
}

// WORD WRAP, in one place, for whoever MEASURES and whoever DRAWS.
// Fills up to `max - 1` whole lines and returns how many came out; what is left stays in *resto and goes through txt_linha_corta, which is the one that knows how to close with "…".
//
// Wrapping is independent of text color. Cache by font and language as well as text/width so focus changes reuse it and font changes invalidate it.
// WRAPPING IS REMEMBERED. agQuebra measures word by word with txt_linha, and the focused row calls it twice per frame (to measure and to draw) for the synopsis or the quote: on the C9 this was ~11 ms of CPU per frame in agendaui_desenhar (des=11.5 with gfx=0.0 in nuvio-fps.txt of 21/09/2026), and the still screen stayed at 30 fps. Eight entries are enough: the focus is on one row, and the text/width/style only changes when it moves.
#define AGQ_CACHE 8
typedef struct {
  unsigned hash; float larg; int estilo, max, familia, idioma, n;
  char linhas[AG_SIN_MAX][512];
  size_t restoOff;   // deslocamento de `resto` dentro de `s`
  int vivo;
} AgQuebra;
static AgQuebra agqCache[AGQ_CACHE];
static int agqProx;
static unsigned agqHash(const char *s) {
  unsigned h = 2166136261u;
  while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
  return h;
}
static int agQuebraCru(TxtEstilo estilo, const char *s, float larg, int max,
                       char linhas[][512], const char **resto, int r, int g, int b);
static int agQuebra(TxtEstilo estilo, const char *s, float larg, int max,
                    char linhas[][512], const char **resto,
                    int r, int g, int b) {
  unsigned h; int i, n;
  *resto = "";
  if (!s || !s[0] || larg <= 0.0f || max <= 0) return 0;
  if (max > AG_SIN_MAX) max = AG_SIN_MAX;
  h = agqHash(s);
  for (i = 0; i < AGQ_CACHE; i++) {
    AgQuebra *c = &agqCache[i];
    if (c->vivo && c->hash == h && c->larg == larg && c->estilo == (int)estilo &&
        c->max == max && c->familia == (int)txt_fonte_interface() &&
        c->idioma == ajustes_idioma()) {
      int k;
      for (k = 0; k < c->n; k++) memcpy(linhas[k], c->linhas[k], strlen(c->linhas[k]) + 1);
      *resto = s + c->restoOff;
      return c->n;
    }
  }
  n = agQuebraCru(estilo, s, larg, max, linhas, resto, r, g, b);
  { AgQuebra *c = &agqCache[agqProx]; int k;
    agqProx = (agqProx + 1) % AGQ_CACHE;
    c->vivo = 1; c->hash = h; c->larg = larg; c->estilo = (int)estilo; c->max = max;
    c->familia = txt_fonte_interface(); c->idioma = ajustes_idioma(); c->n = n;
    for (k = 0; k < n; k++) memcpy(c->linhas[k], linhas[k], strlen(linhas[k]) + 1);
    // `resto` can be the literal "" (nothing left): store the end of `s`.
    c->restoOff = (**resto) ? (size_t)(*resto - s) : strlen(s); }
  return n;
}
static int agQuebraCru(TxtEstilo estilo, const char *s, float larg, int max,
                       char linhas[][512], const char **resto,
                       int r, int g, int b) {
  const char *p = s;
  int n = 0;
  (void)r; (void)g; (void)b;   // the measure is done by txt_largura, which has no colour
  *resto = "";
  if (!s || !s[0] || larg <= 0.0f || max <= 0) return 0;
  while (*p && n < max - 1) {
    char *l = linhas[n];
    int espacoAntes = 1;     // o token anterior veio separado por espaco? (txt_token_tam)
    l[0] = 0;
    while (*p) {
      const char *ini = p;
      char tent[512];
      size_t nl = strlen(l), np;
      int espaco;
      p += txt_token_tam(p);
      np = (size_t)(p - ini);
      espaco = (*p == ' ' || *p == '\n');
      if (nl + np + 2 >= sizeof tent) { p = ini; break; }
      memcpy(tent, l, nl);
      if (nl && espacoAntes) tent[nl++] = ' ';
      memcpy(tent + nl, ini, np);
      tent[nl + np] = 0;
      // THE MEASURE IS THE SAME ONE THAT WILL DRAW. Estimating with an average glyph width gets proper names and capital letters wrong, and the error shows up as a line overflowing the column, which is the defect this cut exists to prevent. txt_largura and not txt_linha: it measures with the same font WITHOUT rasterizing each prefix (only the final line becomes a texture, when drawn).
      if ((float)txt_largura(estilo, tent) > larg) {
        if (l[0]) { p = ini; break; }
        // ONE WORD WIDER THAN THE COLUMN. It used to be accepted whole, and the line overflowed the component: "Напоминание" (ru) measures ~140 in CAPTION2 and the bell column is 120; a German compound in the quote does the same. Now the word stays alone on its line, and the drawing (agendaui_sinopse and the bell caption, both through txt_linha_corta) closes it with "…" inside the width: the next line goes on with the rest of the sentence.
        memcpy(l, tent, nl + np + 1);
        while (*p == ' ' || *p == '\n') p++;
        break;
      }
      memcpy(l, tent, nl + np + 1);
      while (*p == ' ' || *p == '\n') p++;
      espacoAntes = espaco;
    }
    if (!l[0]) break;
    n++;
    if (!*p) break;
  }
  *resto = p;
  return n;
}

int agendaui_sinopse_linhas(TxtEstilo estilo, const char *s, float larg,
                            int maxLinhas, int r, int g, int b) {
  char linhas[AG_SIN_MAX][512];
  const char *resto;
  int n;
  if (maxLinhas > AG_SIN_MAX) maxLinhas = AG_SIN_MAX;
  n = agQuebra(estilo, s, larg, maxLinhas, linhas, &resto, r, g, b);
  return n + (resto[0] ? 1 : 0);
}

int agendaui_sinopse(TxtEstilo estilo, const char *s, float x, float y,
                     float larg, float leading, int maxLinhas,
                     int r, int g, int b, float alpha) {
  char linhas[AG_SIN_MAX][512];
  const char *resto;
  int n, i;
  if (maxLinhas > AG_SIN_MAX) maxLinhas = AG_SIN_MAX;
  n = agQuebra(estilo, s, larg, maxLinhas, linhas, &resto, r, g, b);
  for (i = 0; i < n; i++) {
    // corta and not txt_linha: a full line already fits (and corta returns the same texture), but a line of ONE word that is too wide only fits cut.
    TxtLinha l = txt_linha_corta(estilo, linhas[i], r, g, b, 255, larg);
    txt_desenhar_alpha(l, x, y + leading * (float)i, alpha);
  }
  if (resto[0]) {
    TxtLinha l = txt_linha_corta(estilo, resto, r, g, b, 255, larg);
    txt_desenhar_alpha(l, x, y + leading * (float)n, alpha);
    n++;
  }
  return n;
}

// The frame clock and the instant of the last reminder change, kept for the alarm. They live here instead of travelling as a parameter because desenhaLinha already receives five, and the clock belongs to the FRAME, not to the row.
static Uint32 relogio, trocaEm;

static int   foco;
static int   vistaMes, focoCabecalho;
static int   calAno, calMes, calDia, calCelula, calPainel, calEvento;
static int   versaoVista;   // agenda_versao() da ultima montagem; ver agendaui_atualizar
static float animFoco[AG_MAX];
static float scrollY;
static int ctxAberto;
#ifdef NV_TOUCH_UI
static ToqueRolagem toqueAgenda, toqueNoticia, toqueCalendario, toqueManchetes, toqueModal;
static ToqueRolagem *toqueAgAtiva;
static float toqueCalOffset, toqueManchetesOffset, toqueModalOffset;
static unsigned toqueManchetesChave;
static float toqueMancheteY(int i);
static int toqueMancheteIndice(float offset, int n);
static void toqueManchetesReiniciar(void) {
  toqueManchetesOffset = 0.0f; toqueManchetesChave = 0;
  toquerol_limpar(&toqueManchetes);
  if (toqueAgAtiva == &toqueManchetes) toqueAgAtiva = NULL;
}
static int toqueAgendaRolar(const PonteiroRolagem *e) {
  if (!agColunaUnica()) return 0;
  if (e->fase == PONT_ROL_INICIO) {
    toqueAgAtiva = NULL;
    ToqueRolagem *v[2]; int n = 0;
    if (ctxAberto == 2) v[n++] = &toqueManchetes;
    else if (ctxAberto == 3) v[n++] = &toqueNoticia;
    else if (ctxAberto == 1) v[n++] = &toqueModal;
    else if (!ctxAberto) { v[n++] = &toqueCalendario; v[n++] = &toqueAgenda; }
    for (int i = 0; i < n; i++) if (toquerol_evento(v[i], e)) { toqueAgAtiva = v[i]; return 1; }
    return 0;
  }
  if ((ctxAberto == 2 && toqueAgAtiva != &toqueManchetes) ||
      (ctxAberto == 3 && toqueAgAtiva != &toqueNoticia) ||
      (ctxAberto == 1 && toqueAgAtiva != &toqueModal) ||
      (!ctxAberto && (toqueAgAtiva == &toqueManchetes || toqueAgAtiva == &toqueNoticia || toqueAgAtiva == &toqueModal))) {
    toqueAgAtiva = NULL; return 0;
  }
  int r = toqueAgAtiva ? toquerol_evento(toqueAgAtiva, e) : 0;
  if (e->fase == PONT_ROL_FIM || e->fase == PONT_ROL_CANCELAR) toqueAgAtiva = NULL;
  return r;
}
#endif
// Speed of the second-order spring of the scroll (anim_mola2): a soft start and an exponential tail, the SAME curve the home measures. The first-order one that was here started at full speed, and the first frame already jumped 12%.
static float velY;
static int   sair;
// THE ROW MODAL (any OK on a row, see agendaui_evento). `ctxAberto` 1 = the series modal (actions + history), 2 = headlines, 3 = the news item open.
static int    ctxFoco, ctxItem, notFoco;
// The panel that was open last: with ctxAberto already 0, the fade-out still draws IT, and not the series modal on top.
static int    ctxUltimo;
static float  ctxA;
static char   pediuAbrir[40];
// Headlines and news: when focus has stopped on the row (the excerpt is only requested after AGN_ESPERA_MS), the text scroll and the text gates.
static Uint32 notDesde;
static float  notRol, notRolAlvo, notRolMax, notVel;
static TextoGate notGate, notTrechoGate;
static float  notGateA, notTrechoA;
// The height of the news panel moves by spring to the target of the state (900 with text or loading, AGL_H_FALHA in the fallback). 0 = snaps into place on the first frame.
static float  notH, notHAlvo = 900.0f;
// The left of C1: the focused item is the previous one (copies), and the fade between the two artworks (0 = only the previous, 1 = only the current).
static AgItem arteCur, arteAnt;
static float  arteT = 1.0f;

enum { AG_CAB_LISTA = 1, AG_CAB_MES, AG_CAB_ANTERIOR, AG_CAB_HOJE, AG_CAB_PROXIMO };

// Where the MONTH grid ends (the C1 list measures by the island, see c1()).
static float listaBase(void) { return NV_TELA_H - NV_MARGEM_Y; }

static int temData(const AgItem *it) {
  return it && it->dataProx[0] && agenda_dias(it->dataProx) >= 0;
}

static int anoBissexto(int a) {
  return (a % 4 == 0 && (a % 100 != 0 || a % 400 == 0));
}

static int diasNoMes(int a, int m) {
  static const unsigned char dias[] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
  if (m < 1 || m > 12) return 30;
  return dias[m - 1] + (m == 2 && anoBissexto(a));
}

static void dataIso(int a, int m, int d, char *dst, size_t tam) {
  if (!dst || !tam) return;
  snprintf(dst, tam, "%04d-%02d-%02d", a, m, d);
}

static void selecionaData(int a, int m, int d) {
  if (m < 1) { --a; m = 12; }
  if (m > 12) { ++a; m = 1; }
  if (d < 1) d = 1;
  if (d > diasNoMes(a, m)) d = diasNoMes(a, m);
  calAno = a; calMes = m; calDia = d;
  { char primeiro[12];
    dataIso(calAno, calMes, 1, primeiro, sizeof primeiro);
    calCelula = agenda_semana(primeiro) + calDia - 1;
    if (calCelula < 0) calCelula = calDia - 1;
  }
  calEvento = 0;
#ifdef NV_TOUCH_UI
  toqueCalOffset = 0.0f; toquerol_limpar(&toqueCalendario);
#endif
}

static void selecionaCelula(int celula) {
  char primeiro[12];
  int dia, ano = calAno, mes = calMes;
  int semana;
  if (celula < 0) celula = 0;
  if (celula > 41) celula = 41;
  dataIso(ano, mes, 1, primeiro, sizeof primeiro);
  semana = agenda_semana(primeiro);
  if (semana < 0) semana = 0;
  dia = celula - semana + 1;
  if (dia < 1) {
    if (--mes < 1) { mes = 12; --ano; }
    dia += diasNoMes(ano, mes);
  } else if (dia > diasNoMes(ano, mes)) {
    dia -= diasNoMes(ano, mes);
    if (++mes > 12) { mes = 1; ++ano; }
  }
  selecionaData(ano, mes, dia);
}

static void mudaMes(int passo) {
  int a = calAno, m = calMes + passo, d = calDia;
  while (m < 1) { m += 12; --a; }
  while (m > 12) { m -= 12; ++a; }
  if (d > diasNoMes(a, m)) d = diasNoMes(a, m);
  selecionaData(a, m, d);
}

static void dataSelecionada(char *dst, size_t tam) {
  dataIso(calAno, calMes, calDia, dst, tam);
}

static int eventosDoDia(int *indices, int max) {
  char iso[12];
  int i, n = 0;
  dataSelecionada(iso, sizeof iso);
  for (i = 0; i < agenda_n(); i++) {
    const AgItem *it = agenda_lista(i);
    if (temData(it) && !strcmp(it->dataProx, iso)) {
      if (indices && n < max) indices[n] = i;
      ++n;
    }
  }
  return n;
}

// POINTER (#99). It sets focus through the SAME variables that the arrows change in agendaui_evento; the click's OK arrives afterwards through the usual path (row opens the modal, List/Month switches the view, day opens the day panel, modal action acts). All of them validate the state and change nothing if it is already the focus.
static int calIniFixo = -1;   // day panel window held still under the pointer
static void ponteiroCab(int id, int b) {
  (void)b;
  if (ctxAberto || focoCabecalho == id) return;
  if (!vistaMes && id != AG_CAB_LISTA && id != AG_CAB_MES) return;
  if (id < AG_CAB_LISTA || id > AG_CAB_PROXIMO) return;
  focoCabecalho = id;
}
static void ponteiroLinha(int i, int b) {
  (void)b;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueAgenda);
#endif
  if (ctxAberto || vistaMes || i < 0 || i >= agenda_n() || i >= AG_MAX) return;
  if (foco == i && !focoCabecalho) return;
  focoCabecalho = 0; foco = i;
}
static void ponteiroDia(int c, int b) {
  (void)b;
  if (ctxAberto || !vistaMes || c < 0 || c > 41) return;
  if (c == calCelula && !calPainel && !focoCabecalho) return;
  focoCabecalho = 0; calPainel = 0;
  if (c != calCelula) selecionaCelula(c);
}
// `ini` = the first row the panel drew: the window stays still there while the pointer moves within it (centering on focus at every step would put another row under the cursor).
static void ponteiroEvento(int linha, int ini) {
  if (ctxAberto || !vistaMes || linha < 0 || linha >= eventosDoDia(NULL, 0)) return;
  if (calPainel && calEvento == linha && !focoCabecalho) return;
  focoCabecalho = 0; calPainel = 1; calEvento = linha; calIniFixo = ini;
}

// --- C1: THE GEOMETRY OF THE SCREEN (owner approved the C1 variation of agenda-v2.html) --
//
// The same division as the A3 Settings: on the LEFT the episode in focus is shown large (artwork, when, title, episode, synopsis, reminder), and on the RIGHT is an island with the compact grouped list (Hoje / Esta semana / Mais tarde / sem data) over the timeline thread. The measures are those of the mockup in REAL 1920x1080 pixels (Montserrat, the owner's TV font): P() converts to the Agenda's virtual screen, which keeps the 120% floor for the month and the panels. So the list comes out at the size the owner approved at any scale.
static float P(float px) { return px / agEscala(); }
static float agTelefonePx(float px) { return px * gfx_escala_ui(); }

typedef struct {
  float x0;                     // margem esquerda (rail + 96)
  float artY, artW, artH;       // a arte grande
  float infoY;                  // o bloco de texto da esquerda
  float pnX, pnY, pnW, pnH;     // the island on the right
  float lsX, lsY, lsW, lsH;     // the list (inside the island, below the header)
} AgC1;

static AgC1 c1(void) {
  AgC1 L;
  float dir = NV_TELA_W - P(56), avail;
  L.x0 = ajustes_rail_largura_fixa() / agEscala() + P(96);
  avail = dir - L.x0;
  // 760 of art, 74 of gap and 934 of island in the mockup (1768 without the rail): with the fixed rail the three parts shrink together, in the same proportion.
  L.artW = avail * 760.0f / 1768.0f;
  L.artH = L.artW * 428.0f / 760.0f;
  L.artY = P(150);
  L.infoY = L.artY + L.artH + P(28);
  L.pnX = L.x0 + L.artW + avail * 74.0f / 1768.0f;
  L.pnY = P(112);
  L.pnW = dir - L.pnX;
  L.pnH = NV_TELA_H - P(44) - L.pnY;
  if (agColunaUnica()) {
    L.x0 = agX();
    L.artW = L.artH = 0.0f;
    L.pnX = L.x0;
    L.pnW = agFim() - L.pnX;
    L.pnY = P(agTelefonePx(142));
    L.pnH = NV_TELA_H - P(44) - L.pnY;
  }
  L.lsX = L.pnX + P(22);
  L.lsY = L.pnY + P(22) + P(44) + P(8);
  L.lsW = L.pnW - P(44);
  L.lsH = L.pnY + L.pnH - P(22) - L.lsY;
  if (agColunaUnica()) {
    L.lsY = L.pnY + P(agTelefonePx(264));
    L.lsH = L.pnY + L.pnH - P(22) - L.lsY;
  }
  return L;
}

// The GROUP of a row: 0 today, 1 the next six days, 2 later, 3 no date (ended, cancelled, no announcement; they are still real rows, with the modal and the news, only dimmed and at the end).
static int grupoDe(const AgItem *it) {
  int d;
  if (!temData(it)) return 3;
  d = agenda_dias(it->dataProx);
  return d == 0 ? 0 : d < 7 ? 1 : 2;
}
static int grupo(int i) { return grupoDe(agenda_lista(i)); }

#define AG_ROW_H   116.0f   // 96 de miniatura + 10 em cima e embaixo
#define AG_GRP_H    51.0f   // .grp: 18 + texto + 6 + fio + 6
#define AG_GAP       4.0f
// The TV list measures in real pixels. On the phone, text, rows and buttons follow the interface size, without changing the Social panel list.
static float agLinhaH(void) { return P(agColunaUnica() ? agTelefonePx(184) : AG_ROW_H); }
static float agGrupoH(void) { return P(agColunaUnica() ? agTelefonePx(72) : AG_GRP_H); }
static float agLinhaGap(void) { return P(agColunaUnica() ? agTelefonePx(12) : AG_GAP); }

// y of the TOP OF ROW `i` in DOCUMENT coordinates (before scrolling). A group header comes in before the first row of each group.
static float yDe(int i) {
  float y = 0.0f;
  int j, g = -1;
  for (j = 0; j <= i && j < agenda_n(); j++) {
    int gj = grupo(j);
    if (gj != g) { y += agGrupoH() + agLinhaGap(); g = gj; }
    if (j < i) y += agLinhaH() + agLinhaGap();
  }
  return y;
}
static int abreGrupo(int i) { return i == 0 || grupo(i) != grupo(i - 1); }

static float alturaDoc(void) {
  int n = agenda_n();
  if (n <= 0) return 0.0f;
  return yDe(n - 1) + agLinhaH();
}

// Changing the interface discards the free scroll and the measures of the previous screen.
static void agInterfaceAtualizar(void) {
#ifdef NV_TOUCH_UI
  static int modoAnterior = -1;
  int mobile = layout_modo_mobile();
  if (modoAnterior == mobile) return;
  modoAnterior = mobile;
  memset(&toqueAgenda, 0, sizeof toqueAgenda);
  memset(&toqueNoticia, 0, sizeof toqueNoticia);
  memset(&toqueCalendario, 0, sizeof toqueCalendario);
  memset(&toqueManchetes, 0, sizeof toqueManchetes);
  memset(&toqueModal, 0, sizeof toqueModal);
  toqueAgAtiva = NULL;
  toqueCalOffset = toqueManchetesOffset = toqueModalOffset = 0.0f;
  toqueManchetesChave = 0;
  scrollY = velY = 0.0f;
  notRol = notRolAlvo = notRolMax = notVel = 0.0f;
  notH = escModal = 0.0f;
  calIniFixo = -1;
#endif
}

int agendaui_iniciar(void) {
  agInterfaceAtualizar();
  int i;
  sair = 0;
  foco = 0;
  vistaMes = focoCabecalho = calPainel = calEvento = 0;
  { const char *h = agenda_hoje();
    int a = agenda_ano(h), m = agenda_mes(h), d = agenda_dia(h);
    selecionaData(a ? a : 2026, m ? m : 1, d ? d : 1); }
  scrollY = 0.0f; velY = 0.0f;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueAgenda); toquerol_limpar(&toqueNoticia); toquerol_limpar(&toqueCalendario);
  toqueManchetesReiniciar();
  toqueModalOffset = 0; toquerol_limpar(&toqueModal);
#endif
  ctxAberto = 0; ctxUltimo = 0; ctxFoco = 0; ctxA = 0.0f; notFoco = 0;
  notRol = notRolAlvo = notRolMax = notVel = 0.0f;
  for (i = 0; i < AG_MAX; i++) animFoco[i] = 0.0f;
  memset(&arteCur, 0, sizeof arteCur); memset(&arteAnt, 0, sizeof arteAnt);
  arteT = 1.0f;
  agenda_iniciar();
  agenda_montar();
  versaoVista = agenda_versao();
  // One network pass per screen opening, and only for the followed series with a missing or old record. See the long note in agenda.c: this is the only request of the feature that does not come for free.
  agenda_atualizar_seguidas();
  // The headlines of each title, on their own thread and with a 6 h cache: this is what the row's quote and the context menu panel show.
  { int i, n = agenda_n();
    for (i = 0; i < n && i < 16; i++) {
      const AgItem *it = agenda_lista(i);
      if (it && it->imdb[0] && it->titulo[0]) noticias_pedir(it->imdb, it->titulo, it->rede, 1);
    } }
  return 1;
}

int agendaui_quer_sair(void) { int s = sair; sair = 0; return s; }

static void alternarLembrete(void) {
  const AgItem *it = agenda_lista(foco);
  if (it && it->imdb[0]) {
    agenda_alternar_lembrete(it->imdb);
    trocaEm = SDL_GetTicks();
    // Rebuilds to the reminder state so that it comes back on the row in the same frame. The order does not change (the key is the date), so the focus stays where it was.
    agenda_montar();
  }
}

// --- THE ROW MODAL -----------------------------------------------------------
//
// OWNER'S REQUEST (29/09/2026): "always open the contextual modal when I click". Until now the short OK turned the reminder on/off, and only HOLDING OK (NV_HOLD_MS) opened the menu: two actions on the same button, and the one that opens what the row has to say was the hidden one. Now ANY OK opens the modal, and the reminder is one of its actions. Holding still opens the same modal: whoever learned the old gesture does not land somewhere different.
//
// The modal answers the question the row has no room for: "what has come out since I turned the reminder on, and which of that have I seen?". The actions are built from what is TRUE now (montaAcoes), not from a fixed list:
//   Assistir T<n>E<n>        the first one released and NOT seen in the window
//   Abrir o titulo
//   Ultimas noticias
//   Marcar ... como assistido the released ones that the map does not yet have as seen
//   Lembrar-me / Desligar      only when it can be turned on, or when it is on
//                              (a reminder for a past date must be able to go away)
enum { AC_ASSISTIR, AC_ABRIR, AC_NOTICIAS, AC_VISTOS, AC_LEMBRETE, AC_N };

#define AG_HIST_VIS 6

// The history window and the modal's actions, in one place: the drawing and the event call the SAME count, so the focus never points at an action the drawing did not show.
typedef struct {
  AgEp eps[AG_HIST_VIS];
  int  n, estado, proximo;   // proximo = indice em eps, -1 = nada a assistir
  int  naoVistos;            // lancados com visto != 1
  int  ac[AC_N], nAc;
} AgModal;

static void montaModal(const AgItem *it, AgModal *m) {
  memset(m, 0, sizeof *m);
  m->proximo = -1;
  if (!it) return;
  m->n = agenda_historico(it->imdb, m->eps, AG_HIST_VIS, &m->estado);
  if (m->n > 0) {
    int i;
    m->proximo = agenda_historico_proximo(m->eps, m->n);
    for (i = 0; i < m->n; i++) if (m->eps[i].visto != 1) m->naoVistos++;
  }
  if (m->proximo >= 0) m->ac[m->nAc++] = AC_ASSISTIR;
  m->ac[m->nAc++] = AC_ABRIR;
  m->ac[m->nAc++] = AC_NOTICIAS;
  if (m->naoVistos > 0) m->ac[m->nAc++] = AC_VISTOS;
  if (it->lembrete || agenda_pode_lembrar(it->imdb)) m->ac[m->nAc++] = AC_LEMBRETE;
}

static char pediuTocarId[40];
static int  pediuTocarT, pediuTocarE;

static void abrirModal(int i) {
  const AgItem *it = agenda_lista(i);
  if (!it) return;
  ctxAberto = 1; ctxFoco = 0; ctxItem = i;
#ifdef NV_TOUCH_UI
  toqueModalOffset = 0; toquerol_limpar(&toqueModal);
#endif
  // The two network requests of the modal leave HERE and only here: the episode grid (a GET to Cinemeta, 30 min of memory) and the headlines (6 h cache, in practice already requested on opening the screen).
  agenda_historico_pedir(it->imdb);
  noticias_pedir(it->imdb, it->titulo, it->rede, 1);
}

// MARK AS WATCHED: the released ones in the window that the map does not have as seen. Local first (the list redraws in the same frame) and then the linked destinations on a thread, through the same visto_episodios as the episode list of the detail screen: Trakt, Simkl and the account, each one if it is connected.
static void marcarVistos(const AgItem *it, const AgModal *m) {
  VistoPar pares[AG_HIST_VIS];
  int i, n = 0;
  for (i = 0; i < m->n; i++)
    if (m->eps[i].visto != 1) {
      pares[n].temporada = (short)m->eps[i].temporada;
      pares[n].episodio  = (short)m->eps[i].episodio;
      n++;
    }
  if (!n) return;
  printf("[visto] marcado por agenda-manual pos=0 dur=0 assistido=0s id=%s n=%d\n", it->imdb, n);
  fflush(stdout);
  vistoep_marcar_lote(it->imdb, pares, n, 1);
  visto_episodios(it->imdb, "series", pares, n, 1, visto_destinos());
}

static void acaoModal(int ac) {
  const AgItem *it = agenda_lista(ctxItem);
  AgModal m;
  if (!it) return;
  montaModal(it, &m);
  switch (ac) {
    case AC_ASSISTIR:
      if (m.proximo >= 0) {
        snprintf(pediuTocarId, sizeof pediuTocarId, "%s", it->imdb);
        pediuTocarT = m.eps[m.proximo].temporada;
        pediuTocarE = m.eps[m.proximo].episodio;
        ctxAberto = 0;
      }
      break;
    case AC_ABRIR:
      snprintf(pediuAbrir, sizeof pediuAbrir, "%s", it->imdb);
      ctxAberto = 0;
      break;
    case AC_NOTICIAS:
      ctxAberto = 2; notFoco = 0; notDesde = SDL_GetTicks();
#ifdef NV_TOUCH_UI
      toqueManchetesReiniciar();
#endif
      break;
    case AC_VISTOS:
      marcarVistos(it, &m);
      break;
    case AC_LEMBRETE:
      // THE MODAL STAYS OPEN: the history title ("Lancados desde o lembrete" / "Ultimos episodios") and the reminder row change in front of whoever pressed, which is the confirmation the gesture needs.
      foco = ctxItem;
      alternarLembrete();
      break;
  }
}

static void ponteiroAcao(int i, int b) {
  AgModal m;
  (void)b;
  if (ctxAberto != 1 || i == ctxFoco || i < 0) return;
  montaModal(agenda_lista(ctxItem), &m);
  if (i < m.nAc) ctxFoco = i;
}
static void ponteiroManchete(int i, int b) {
  const AgItem *it = agenda_lista(ctxItem);
  (void)b;
  if (ctxAberto != 2 || !it || i == notFoco || i < 0 || i >= noticias_n(it->imdb)) return;
  notFoco = i;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueManchetes);
#endif
  notDesde = SDL_GetTicks();
  textogate_reiniciar(&notTrechoGate); notTrechoA = 0.0f;
}

void agendaui_teste_foco(int *linha, int *cabecalho, int *modal, int *modalFoco,
                         int *celula, int *evento) {
  if (linha) *linha = foco;
  if (cabecalho) *cabecalho = focoCabecalho;
  if (modal) *modal = ctxAberto;
  if (modalFoco) *modalFoco = ctxAberto == 2 ? notFoco : ctxFoco;
  if (celula) *celula = calPainel ? -1 : calCelula;
  if (evento) *evento = calPainel ? calEvento : -1;
}

void agendaui_evento(const SDL_Event *e) {
  agInterfaceAtualizar();
#ifdef NV_TOUCH_UI
  if (agColunaUnica() && toquerol_navegacao(e)) {
    if (toquerol_livre(&toqueAgenda)) {
      for (int i = 0; i < agenda_n() && i < AG_MAX; i++)
        if (yDe(i) + agLinhaH() > scrollY) { foco = i; break; }
    }
    if (toquerol_livre(&toqueCalendario) && !agColunaUnica()) calEvento = (int)(toqueCalOffset / 78.0f);
    if (toquerol_livre(&toqueNoticia)) notRolAlvo = notRol;
    if (ctxAberto == 2 && toquerol_livre(&toqueManchetes)) {
      const AgItem *it = agenda_lista(ctxItem);
      int nn = noticias_n(it ? it->imdb : "");
      if (nn > 0) notFoco = toqueMancheteIndice(toqueManchetesOffset, nn);
    }
    toquerol_limpar(&toqueAgenda); toquerol_limpar(&toqueNoticia); toquerol_limpar(&toqueCalendario);
    toquerol_limpar(&toqueManchetes);
    toquerol_limpar(&toqueModal);
  }
#endif
  SDL_Keycode k;
  int n = agenda_n();
  int volta = 0, ok;
  k = e->key.keysym.sym;
  volta = (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || k == SDLK_DELETE);
  ok = (k == SDLK_RETURN || k == SDLK_KP_ENTER);
  if (e->type != SDL_KEYDOWN) return;
  if (!ok) calIniFixo = -1;   // arrow: the day window goes back to following the focus
  if (ctxAberto == 3) {           // a noticia aberta
    if (volta || k == SDLK_LEFT) { ctxAberto = 2; return; }
    if (k == SDLK_DOWN) notRolAlvo += 132.0f;
    else if (k == SDLK_UP) { notRolAlvo -= 132.0f; if (notRolAlvo < 0.0f) notRolAlvo = 0.0f; }
    return;
  }
  if (ctxAberto == 2) {           // a lista de manchetes
    const AgItem *it = agenda_lista(ctxItem);
    int nn = noticias_n(it ? it->imdb : "");
    if (volta) { ctxAberto = 1; return; }
    if ((k == SDLK_DOWN && notFoco < nn - 1) || (k == SDLK_UP && notFoco > 0)) {
      notFoco += k == SDLK_DOWN ? 1 : -1;
      notDesde = SDL_GetTicks();
      textogate_reiniciar(&notTrechoGate); notTrechoA = 0.0f;
    }
    else if (ok && !e->key.repeat && it) {
      const Noticia *nt = noticias_item(it->imdb, notFoco);
      if (nt) {
        ctxAberto = 3;
        notRol = notRolAlvo = 0.0f;
        notH = 0.0f;
        textogate_reiniciar(&notGate);
        if (nt->link[0]) noticia_pedir(nt->link);
      }
    }
    return;
  }
  if (ctxAberto == 1) {
    const AgItem *it = agenda_lista(ctxItem);
    AgModal m;
    montaModal(it, &m);
    if (volta) { ctxAberto = 0; return; }
    if (k == SDLK_DOWN && ctxFoco < m.nAc - 1) ctxFoco++;
    else if (k == SDLK_UP && ctxFoco > 0) ctxFoco--;
    else if (ok && !e->key.repeat && ctxFoco < m.nAc) {
      int ac = m.ac[ctxFoco], j;
      acaoModal(ac);
      // THE FOCUS FOLLOWS THE ACTION, not the index. "Marcar como assistido" disappears from the list when nothing is left to mark, and "Assistir" can go with it: the old index fell on "Desligar o lembrete", so one extra OK turned the reminder off without the person having gone to it (capture -fx-modal-vistos).
      // If the same action still exists, it stays; otherwise, the first one.
      if (ctxAberto == 1) {
        montaModal(agenda_lista(ctxItem), &m);
        ctxFoco = 0;
        for (j = 0; j < m.nAc; j++) if (m.ac[j] == ac) { ctxFoco = j; break; }
      }
    }
    return;
  }
  if (vistaMes) {
    int itens[AG_MAX], qtd = eventosDoDia(itens, AG_MAX);
    if (focoCabecalho) {
      int ordemLista[] = { AG_CAB_ANTERIOR, AG_CAB_HOJE, AG_CAB_PROXIMO,
                           AG_CAB_LISTA, AG_CAB_MES };
      int ordemListaN = vistaMes ? 5 : 2;
      int pos = 0, j;
      if (volta || k == SDLK_DOWN) { focoCabecalho = 0; return; }
      if (k == SDLK_UP) { if (ajustes_menu_topo()) sair = 1; return; }
      if (k == SDLK_LEFT || k == SDLK_RIGHT) {
        for (j = 0; j < ordemListaN; j++) {
          int id = vistaMes ? ordemLista[j] : (j == 0 ? AG_CAB_LISTA : AG_CAB_MES);
          if (id == focoCabecalho) { pos = j; break; }
        }
        // LEFT on the first chip opens the side bar over the Agenda (owner, 03/10), instead of wrapping round to the last chip.
        if (k == SDLK_LEFT && pos == 0) { sair = 1; return; }
        pos += k == SDLK_RIGHT ? 1 : -1;
        if (pos < 0) pos = ordemListaN - 1;
        if (pos >= ordemListaN) pos = 0;
        focoCabecalho = vistaMes ? ordemLista[pos]
                                  : (pos == 0 ? AG_CAB_LISTA : AG_CAB_MES);
        return;
      }
      if (ok && !e->key.repeat) {
        switch (focoCabecalho) {
          case AG_CAB_LISTA: vistaMes = 0; calPainel = 0; focoCabecalho = 0; break;
          case AG_CAB_MES: vistaMes = 1; calPainel = 0; focoCabecalho = 0; break;
          case AG_CAB_HOJE: {
            const char *h = agenda_hoje();
            selecionaData(agenda_ano(h), agenda_mes(h), agenda_dia(h));
            focoCabecalho = 0;
            break;
          }
          case AG_CAB_ANTERIOR: mudaMes(-1); focoCabecalho = 0; break;
          case AG_CAB_PROXIMO: mudaMes(1); focoCabecalho = 0; break;
        }
      }
      return;
    }
    if (volta) {
      if (calPainel) { calPainel = 0; return; }
      sair = 1; return;
    }
    if (calPainel) {
      if (k == SDLK_LEFT) { calPainel = 0; return; }
      if (k == SDLK_UP) {
        if (calEvento > 0) calEvento--;
        else calPainel = 0;
      } else if (k == SDLK_DOWN && calEvento < qtd - 1) calEvento++;
      else if (ok && !e->key.repeat && calEvento < qtd)
        abrirModal(itens[calEvento]);
      return;
    }
    if (k == SDLK_UP && calCelula < 7) {
      focoCabecalho = AG_CAB_HOJE;
      return;
    }
    // GRID COLUMN 0 (Sunday): the side bar over it (owner, 03/10). Before, LEFT there jumped to the last day of the week above.
    if (k == SDLK_LEFT) {
      if (calCelula % 7 == 0) sair = 1;
      else selecionaCelula(calCelula - 1);
      return;
    }
    if (k == SDLK_RIGHT) {
      if (calCelula < 41) selecionaCelula(calCelula + 1);
      return;
    }
    if (k == SDLK_UP) {
      if (calCelula >= 7) selecionaCelula(calCelula - 7);
      return;
    }
    if (k == SDLK_DOWN) {
      if (calCelula < 35) selecionaCelula(calCelula + 7);
      return;
    }
    if (ok && !e->key.repeat && qtd > 0) {
#ifdef NV_TOUCH_UI
      if (agColunaUnica()) toquerol_limpar(&toqueCalendario);
#endif
      calPainel = 1; calEvento = 0;
    }
    return;
  }
  if (focoCabecalho) {
    if (volta || k == SDLK_DOWN) { focoCabecalho = 0; return; }
    if (k == SDLK_UP) { if (ajustes_menu_topo()) sair = 1; return; }
    if (k == SDLK_LEFT && focoCabecalho == AG_CAB_LISTA) { sair = 1; return; }
    if (k == SDLK_LEFT || k == SDLK_RIGHT) {
      focoCabecalho = focoCabecalho == AG_CAB_LISTA ? AG_CAB_MES : AG_CAB_LISTA;
      return;
    }
    if (ok && !e->key.repeat) {
      vistaMes = focoCabecalho == AG_CAB_MES;
      focoCabecalho = 0;
      calPainel = 0;
    }
    return;
  }
  if (volta || k == SDLK_LEFT) { sair = 1; return; }
  if (k == SDLK_UP && foco == 0) { focoCabecalho = AG_CAB_LISTA; return; }
  if (k == SDLK_DOWN && foco < n - 1) foco++;
  else if (k == SDLK_UP && foco > 0)  foco--;
  // ON KEYDOWN, and not on KEYUP as the hold gesture required: without two actions on the same button there is no duration to measure, and the modal appears the instant it is pressed. The KEYUP that comes after falls on the `return` at the top (only KEYDOWN passes), and the repeat of a held OK is ignored both here and in the actions.
  else if (ok && !e->key.repeat) abrirModal(foco);
  // LEFT leaves from here and reaches the side menu, as on the other screens.
}

const char *agendaui_pediu_tocar(int *temporada, int *episodio) {
  static char s[40];
  if (!pediuTocarId[0]) return NULL;
  snprintf(s, sizeof s, "%s", pediuTocarId);
  if (temporada) *temporada = pediuTocarT;
  if (episodio) *episodio = pediuTocarE;
  pediuTocarId[0] = 0;
  return s;
}

const char *agendaui_pediu_abrir(void) {
  static char s[40];
  if (!pediuAbrir[0]) return NULL;
  snprintf(s, sizeof s, "%s", pediuAbrir);
  pediuAbrir[0] = 0;
  return s;
}
int agendaui_menu_aberto(void) { return ctxAberto != 0; }

void agendaui_atualizar(float dt, Uint32 agora) {
  agInterfaceAtualizar();
  int i, n;
  float alvoY, topo, base, y, h;
  (void)agora;
  // THE THREAD FINISHED: rebuilds, so what it brought shows AT ONCE. Until now the result only came in on the next opening of the screen: the owner opened the Agenda, the thread filled in name, poster and date in the cache, and the screen kept showing "TV Show" and the grey rectangle until he left and came back. The order can change (the series gained a date), so the focus follows the TITLE, not the index.
  { int v = agenda_versao();
    if (v != versaoVista) {
      char id[24] = "";
      const AgItem *f = agenda_lista(foco);
      versaoVista = v;
      if (f) snprintf(id, sizeof id, "%s", f->imdb);
      agenda_montar();
      for (i = 0; id[0] && i < agenda_n(); i++)
        if (!strcmp(agenda_lista(i)->imdb, id)) { foco = i; break; }
    } }
  n = agenda_n();
  // REDUCE ANIMATIONS: the target jumps in directly, with no spring, both in focus and in scrolling. Same approach as ajustes.c: the final state is the same and nothing on the screen depends on being halfway. It still applies now that the row no longer grows: what the spring still moves is the SCROLL, and that is what the setting asked not to slide.
  int reduz = ajustes_animacoes_reduzidas();
  ctxA = reduz ? (ctxAberto ? 1.0f : 0.0f) : anim_mola(ctxA, ctxAberto ? 1.0f : 0.0f, dt, 18.0f);
  if (ctxAberto) ctxUltimo = ctxAberto;
  // The news scroll: the target moves 132 px per key and stops at the end of the text (notRolMax, measured on the drawing); the same spring 2 as the list.
  if (notRolAlvo > notRolMax) notRolAlvo = notRolMax;
  if (notRolAlvo < 0.0f) notRolAlvo = 0.0f;
#ifdef NV_TOUCH_UI
  if (agColunaUnica() && toquerol_livre(&toqueNoticia)) { notRolAlvo = notRol; notVel = 0.0f; }
  else
#endif
    notRol = anim_mola2_reduzida(&notVel, notRol, notRolAlvo, dt, NV_MOLA2_SCROLL, reduz);
  notH = (reduz || notH <= 0.0f) ? notHAlvo : anim_mola(notH, notHAlvo, dt, 18.0f);
  if (foco >= n) foco = n > 0 ? n - 1 : 0;
  for (i = 0; i < n && i < AG_MAX; i++) {
    float a = (i == foco) ? 1.0f : 0.0f;
    animFoco[i] = reduz ? a
                        : anim_mola(animFoco[i], a, dt,
                                    a > animFoco[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
  // MINIMUM SCROLL so the focused row fits, and not "align to the top": same rule as the Library. When the row opens a group, the group's header comes in with it: "Qui 17" without "Esta semana" above it loses its context.
  { AgC1 L = c1();
    topo = 0.0f; base = L.lsH;
    y = yDe(foco);
    h = agLinhaH();
    if (abreGrupo(foco)) { y -= agGrupoH() + agLinhaGap(); h += agGrupoH() + agLinhaGap(); }
    if (foco == 0) { h += y; y = 0.0f; } }
  alvoY = scrollY;
  if (y - alvoY < 0.0f) alvoY = y;
  if (y + h - alvoY > base - topo) alvoY = y + h - (base - topo);
  { float maxY = alturaDoc() - (base - topo);
    if (maxY < 0.0f) maxY = 0.0f;
    if (alvoY > maxY) alvoY = maxY;
    if (alvoY < 0.0f) alvoY = 0.0f; }
  // THE LEFT FOLLOWS THE FOCUS with a short fade of the art: the previous one stays underneath until the new one covers it. Kept by COPY (the agenda_lista pointer does not survive a rebuild).
  { const AgItem *f = agenda_lista(foco);
    if (f && strcmp(f->imdb, arteCur.imdb)) {
      if (arteCur.imdb[0]) { arteAnt = arteCur; arteT = 0.0f; }
      else arteT = 1.0f;
    }
    if (f) arteCur = *f;
    else memset(&arteCur, 0, sizeof arteCur);
    arteT = reduz ? 1.0f : arteT + dt * 5.0f;
    if (arteT > 1.0f) arteT = 1.0f; }
#ifdef NV_TOUCH_UI
  if (!agColunaUnica() || !toquerol_livre(&toqueAgenda))
#endif
    scrollY = anim_mola2_reduzida(&velY, scrollY, alvoY, dt, NV_MOLA2_SCROLL, reduz);
}

// UPPERCASE that does not break accents. The month name comes in lowercase from agenda.c (the SAME as desc_data_extenso) and the calendar header wants upper case; toupper() byte by byte would turn the 0xC3 of "marco" into garbage. The Latin-1 block rule is one: 0xC3 0xAn/0xBn -> 0xC3 (0xAn - 0x20); Romanian and Cyrillic go through the same function (idiomacod.h).
static void maiusc(char *dst, size_t tam, const char *s) {
  // Latin-1, Latin Estendido-A, vietnamita, grego e cirilico (ver idioma_maiusc_em
  // em idiomacod.h): o mes chega em qualquer dos idiomas. O turco muda o "i".
  idioma_maiusc_em(ajustes_idioma(), dst, tam, s);
}

// A 1px rule (the modal's history).
static void regua(float x0, float x1, float y, float lum, float a) {
  GfxRect r = { x0, y, x1 - x0, 1.0f };
  if (r.w <= 0.0f) return;
  gfx_cor(r, 0.0f, lum, lum, lum, a);
}

// REDUCED TEXT: the texture of a style drawn at `esc` of the size (see "BODIES THAT text.c DOES NOT HAVE"). The corner snaps to the pixel as in txt_desenhar_alpha; outside the grid, GL_LINEAR would spread each letter over two columns.
static void txtEsc(TxtLinha l, float x, float y, float esc, float a) {
  GfxRect r;
  if (!l.tex || a <= 0.001f) return;
  r.x = floorf(x + 0.5f); r.y = floorf(y + 0.5f);
  r.w = (float)l.w * esc; r.h = (float)l.h * esc;
  gfx_rect(r, l.tex, GFX_TEXTO, 0, 0, 0, 0.0f, 1, 1, 1, a);
}
static float altLinha(TxtEstilo e, int c);
// THE UPPERCASE LABEL of the mockup (.cap2: 15/600, letter-spacing .06em): the spaced TXT_MINI (15 bold). `x` < 0 only measures.
static float kicker(const char *s, int r, int g, int b, float x, float y, float a) {
  return txt_tracking(TXT_MINI, s, r, g, b, x, y, a, 0.9f);
}
static void acentoInt(int *r, int *g, int *b) {
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  *r = (int)(ar * 255.0f + 0.5f); *g = (int)(ag * 255.0f + 0.5f);
  *b = (int)(ab * 255.0f + 0.5f);
}

// --- C1: THE PIECES OF THE SCREEN ----------------------------------------------
//
// Mockup bodies at real pixels, rasterized at the closest style ABOVE and drawn reduced (txtEsc), like the rest of this file: reducing with GL_LINEAR does not blur. `S` is the body of the style in the text.c table.
#define AG_INK    244, 245, 247
#define AG_INK2   179, 183, 191
#define AG_INK3   117, 122, 132

// ROW BOX HEIGHT of a style, measured on the active font. "Hg" has ascender and descender: measuring the real string would make the baseline oscillate between rows. The colour is the drawer's, so it falls on the same cache entry.
static float altLinha(TxtEstilo e, int c) {
  float h = (float)txt_linha(e, "Hg", c, c, c, 255).h;
  return h > 0.0f ? h : 28.0f;
}
static float escDe(float realPx, float S) { return P(realPx) / S; }
// A line cut to `larg` and drawn at `realPx`. Returns the width on screen; `x` < 0 only measures.
static float txC1(TxtEstilo e, float S, const char *s, int r, int g, int b,
                  float x, float y, float realPx, float larg, float a) {
  float esc = escDe(realPx, S);
  TxtLinha l;
  if (!s || !s[0]) return 0.0f;
  l = txt_linha_corta(e, s, r, g, b, 255, larg / esc);
  if (x >= 0.0f) txtEsc(l, x, y, esc, a);
  return (float)l.w * esc;
}
static float hC1(TxtEstilo e, float S, float realPx, int c) {
  return altLinha(e, c) * escDe(realPx, S);
}
// Running text in up to `max` lines, with "…" on the last one (agQuebra, the same wrap as the reminder card's synopsis). Returns the lines drawn.
static int blocoC1(TxtEstilo e, float S, const char *s, float x, float y,
                   float realPx, float larg, float leadReal, int max,
                   int r, int g, int b, float a) {
  char lin[AG_SIN_MAX][512];
  const char *resto;
  float esc = escDe(realPx, S);
  int n, k;
  if (!s || !s[0] || max <= 0) return 0;
  n = agQuebra(e, s, larg / esc, max, lin, &resto, r, g, b);
  for (k = 0; k < n; k++)
    txtEsc(txt_linha_corta(e, lin[k], r, g, b, 255, larg / esc),
           x, y + P(leadReal) * (float)k, esc, a);
  if (resto[0]) {
    txtEsc(txt_linha_corta(e, resto, r, g, b, 255, larg / esc),
           x, y + P(leadReal) * (float)n, esc, a);
    n++;
  }
  return n;
}

// The lightened accent of the mockup (color-mix with white): kicker at 45%, badge at 50%.
static void acentoClaro(float fr, int *r, int *g, int *b) {
  int ar, ag, ab;
  acentoInt(&ar, &ag, &ab);
  *r = (int)(ar * fr + 255.0f * (1.0f - fr) + 0.5f);
  *g = (int)(ag * fr + 255.0f * (1.0f - fr) + 0.5f);
  *b = (int)(ab * fr + 255.0f * (1.0f - fr) + 0.5f);
}

// FIRST LETTER UPPERCASE ("qui" -> "Qui"), without breaking accents or Cyrillic: the first UTF-8 sequence goes through the same maiusc as the rest of the file.
static void capital(char *dst, size_t tam, const char *s) {
  size_t n = 1;
  char ini[8], up[16];
  if (!tam) return;
  dst[0] = 0;
  if (!s || !s[0]) return;
  while (s[n] && ((unsigned char)s[n] & 0xC0) == 0x80 && n < 4) n++;
  memcpy(ini, s, n); ini[n] = 0;
  maiusc(up, sizeof up, ini);
  snprintf(dst, tam, "%s%s", up, s + n);
}

// A DATA CURTA da linha: "Hoje", "Qui 17", "Qua 4/11" (outro mes leva o mes).
static void dataLinha(const AgItem *it, char *dst, size_t tam) {
  char sem[24];
  const char *hj = agenda_hoje();
  int d = agenda_dia(it->dataProx), m = agenda_mes(it->dataProx);
  dst[0] = 0;
  if (!temData(it)) return;
  if (agenda_dias(it->dataProx) == 0) { snprintf(dst, tam, "%s", i18n("Hoje")); return; }
  capital(sem, sizeof sem, i18n(agenda_semana_nome(agenda_semana(it->dataProx))));
  if (hj && (agenda_mes(hj) != m || agenda_ano(hj) != agenda_ano(it->dataProx)))
    snprintf(dst, tam, "%s %d/%d", sem, d, m);
  else
    snprintf(dst, tam, "%s %d", sem, d);
}

static const char *situacaoTxt(const AgItem *it) {
  switch (it->situacao) {
    case AG_ENCERRADA: return i18n("Encerrada");
    case AG_CANCELADA: return i18n("Cancelada");
    case AG_PRODUCAO:  return i18n("Em produção");
  }
  return NULL;
}

// Second line of the content: the episode. Empty when there is nothing true to say, and then the line disappears.
static void linhaEpisodio(const AgItem *it, char *dst, size_t tam) {
  dst[0] = 0;
  if (it->dataProx[0] && it->temporada > 0 && it->episodio > 0) {
    if (it->nomeEp[0])
      snprintf(dst, tam, "T%d E%d \xc2\xb7 %s", it->temporada, it->episodio, it->nomeEp);
    else
      snprintf(dst, tam, "T%d E%d", it->temporada, it->episodio);
    return;
  }
  if (it->dataUlt[0]) {
    char q[64];
    agenda_quando(it->dataUlt, q, sizeof q);
    if (q[0]) snprintf(dst, tam, i18n("Último episódio em %s"), q);
    return;
  }
  // NO DATE, NOT EVEN THE LAST ONE, after all sources (owner's request, 22/09/2026: "warn on the agenda too so that the user knows"). The empty line left the card with only the name and looked like a loading defect; this sentence says what is true: no source confirmed a day. While the thread is still fetching, the sentence stays out: there "no date" would only mean "has not arrived yet".
  // The known situation (ended, cancelled) is already written in the station.
  if (it->situacao == AG_DESCONHECIDA && !agenda_atualizando())
    snprintf(dst, tam, "%s", i18n("Sem data confirmada"));
}

// THE ART OF A ROW, "cover" in the rectangle: the landscape one (still/backdrop) when there is one; otherwise the WHOLE poster, sharp and centred, over a blurred copy of itself: cropping a standing poster to 16:9 would show only the middle of a face.
// With nothing loaded, the neutral rectangle (and it is what stays underneath the fade).
static void arteItem(GfxRect r, const AgItem *it, float raioPx, float a) {
  float raio = raioPx / r.h;
  gfx_cor(r, raio, 0.16f, 0.17f, 0.19f, a);
  if (!it || a <= 0.001f) return;
  if (it->fundo[0]) {
    GLuint t = tex_obter_larg(it->fundo, r.w);
    float asp = tex_aspecto(it->fundo);
    if (t && asp > 0.0f) {
      gfx_tex_aspect_atual = asp;
      gfx_rect(r, t, GFX_CARD, 0, 0, 0, raio, 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
      return;
    }
  }
  if (it->poster[0]) {
    float ch = r.h - 2.0f * P(r.h > P(200) ? 24.0f : 8.0f);
    GLuint t = tex_obter_larg(it->poster, ch * 2.0f / 3.0f);
    float asp = tex_aspecto(it->poster);
    if (t && asp > 0.0f) {
      GLuint d = gfx_desfocado(t, it->poster);
      GfxRect cz = { 0, 0, ch * asp, ch };
      if (d) {
        gfx_tex_aspect_atual = asp;
        gfx_rect(r, d, GFX_CARD, 0, 0, 0, raio, 0, 0, 0, a);
        gfx_tex_aspect_atual = 0.0f;
        gfx_cor(r, raio, 0, 0, 0, 0.35f * a);
      }
      if (cz.w > r.w - P(16)) { cz.w = r.w - P(16); cz.h = cz.w / asp; }
      cz.x = r.x + (r.w - cz.w) * 0.5f; cz.y = r.y + (r.h - cz.h) * 0.5f;
      gfx_tex_aspect_atual = asp;
      gfx_rect(cz, t, GFX_CARD, 0, 0, 0, P(raioPx > 16.0f ? 14.0f : 8.0f) / cz.h, 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
    }
  }
}

// THE MILESTONE BADGE: "Final da temporada" on the art (dark pill), "Final" / "Estreia" on the row (pill in the accent at 16%). Returns the width.
static float seloC1(const char *s, float x, float y, int escuro, float a, int desenhar) {
  float w, h, padX = P(10), padY = P(4);
  int r, g, b;
  if (!s || !s[0]) return 0.0f;
  if (escuro) { r = g = b = 255; } else acentoClaro(0.5f, &r, &g, &b);
  w = txC1(TXT_AJ_CAPS13, 14, s, r, g, b, -1.0f, 0, 15.0f, P(600), 1.0f) + 2.0f * padX;
  h = hC1(TXT_AJ_CAPS13, 14, 15.0f, r) + 2.0f * padY;
  if (desenhar && a > 0.001f) {
    GfxRect pr = { x, y, w, h };
    if (escuro) gfx_cor(pr, 0.5f, 0, 0, 0, 0.55f * a);
    else {
      float ar, ag, ab;
      ajustes_acento(&ar, &ag, &ab);
      gfx_cor(pr, 0.5f, ar, ag, ab, 0.16f * a);
    }
    txC1(TXT_AJ_CAPS13, 14, s, r, g, b, x + padX, y + padY, 15.0f, P(600), a);
  }
  return w;
}

// THE CHIP of the mockup (.chip / .chip.on): pill of 22/600; `on` = solid white with dark text. The Lucide bell (aj_bell) comes in when `sino`.
static float chipC1(const char *s, float x, float y, int on, int sino, float a) {
  float padX = P(22), padY = P(12), ic = sino ? P(23) + P(10) : 0.0f;
  int c = on ? 17 : 244;
  float tw = txC1(TXT_AJ_SEG, 20, s, c, c, c, -1.0f, 0, 22.0f, P(400), 1.0f);
  float th = hC1(TXT_AJ_SEG, 20, 22.0f, c);
  GfxRect r = { x, y, padX * 2.0f + ic + tw, padY * 2.0f + th };
  if (on) gfx_cor(r, 0.5f, 1, 1, 1, a);
  else if (ajustes_vidro()) gfx_cor(r, 0.5f, 1, 1, 1, 0.07f * a);
  else gfx_cor(r, 0.5f, .141f, .149f, .173f, a);
  if (sino)
    gfx_icone((GfxRect){ x + padX, y + (r.h - P(23)) * 0.5f, P(23), P(23) }, "aj_bell",
              c / 255.0f, c / 255.0f, c / 255.0f, a);
  txC1(TXT_AJ_SEG, 20, s, c, c, c, x + padX + ic, y + padY, 22.0f, P(400), a);
  return r.w;
}

static int temChip(const AgItem *it) {
  return it->lembrete || agenda_pode_lembrar(it->imdb);
}

// THE SOURCE WARNING, only when TMDB is out AND data is missing from the list. Without TMDB the thread falls back to Trakt and Cinemeta (agenda.c, "AS TRES FONTES"), which have no network and no season milestone and sometimes no date at all, and the owner asked for the screen to say so. Two sentences because they are two causes with different ways out: a setting turned off has a fix in Settings; a package with no key at all has none, and sending the person to a setting that does not solve it would be lying.
static const char *avisoFonte(void) {
  const char *chave = desc_chave_tmdb_reserva();   /* ver fioAgenda em agenda.c */
  int i, n = agenda_n(), falta = 0;
  if (chave && chave[0]) return NULL;
  for (i = 0; i < n && !falta; i++) {
    const AgItem *it = agenda_lista(i);
    if (it && (!it->poster[0] || !it->titulo[0] ||
               (!it->dataProx[0] && !it->dataUlt[0] && it->situacao == AG_DESCONHECIDA)))
      falta = 1;
  }
  if (!falta) return NULL;
  { const char *res = desc_chave_tmdb_reserva();
    return (res && res[0])
      ? i18n("TMDB desligado: datas e cartazes vêm do Cinemeta e podem faltar em algumas séries · Ajustes › Integrações › TMDB")
      : i18n("Sem chave do TMDB: datas e cartazes vêm do Cinemeta e podem faltar em algumas séries"); }
}

// ON THE LEFT: the large art of the focused item (with the fade from the previous one), the badge, and below it the when, the title, the episode, the synopsis and the chips.
static void desenhaEsquerda(const AgC1 *L, float a) {
  const AgItem *it = arteCur.imdb[0] ? &arteCur : NULL;
  GfxRect art = { L->x0, L->artY, L->artW, L->artH };
  float t = arteT * arteT * (3.0f - 2.0f * arteT);
  float y = L->infoY, w = L->artW;
  const char *aviso = avisoFonte();
  char buf[400], marco[64];
  int maxSin;

  if (t < 1.0f && arteAnt.imdb[0]) arteItem(art, &arteAnt, 24.0f, a);
  arteItem(art, it, 24.0f, a * (arteAnt.imdb[0] ? t : 1.0f));
  if (!it) return;
  a *= 0.25f + 0.75f * t;

  // The badge: the episode's milestone; without a date, the series' situation.
  marco[0] = 0;
  if (!agenda_marco(it, marco, sizeof marco) && !temData(it) && situacaoTxt(it))
    snprintf(marco, sizeof marco, "%s", situacaoTxt(it));
  if (marco[0]) seloC1(marco, art.x + P(26), art.y + P(26), 1, a, 1);

  // THE WHEN, in the lightened accent and upper case: "QUA 16 · HOJE", "QUA 4/11 · EM 7 SEMANAS". Without a date: "SEM DATA PREVISTA".
  { char cru[160], dl[48], falta[64];
    int kr, kg, kb;
    acentoClaro(0.45f, &kr, &kg, &kb);
    cru[0] = 0;
    if (temData(it)) {
      char sem[24];
      const char *hj = agenda_hoje();
      int d = agenda_dia(it->dataProx), m = agenda_mes(it->dataProx);
      snprintf(sem, sizeof sem, "%s", i18n(agenda_semana_nome(agenda_semana(it->dataProx))));
      if (hj && (agenda_mes(hj) != m || agenda_ano(hj) != agenda_ano(it->dataProx)))
        snprintf(dl, sizeof dl, "%s %d/%d", sem, d, m);
      else snprintf(dl, sizeof dl, "%s %d", sem, d);
      agenda_falta(it->dataProx, falta, sizeof falta);
      snprintf(cru, sizeof cru, falta[0] ? "%s \xc2\xb7 %s" : "%s", dl, falta);
    } else {
      // The situation is already on the art's badge: here goes what it means.
      snprintf(cru, sizeof cru, "%s", i18n("Sem data prevista"));
    }
    maiusc(buf, sizeof buf, cru);
    txt_tracking(TXT_AJ_CAPS13, buf, kr, kg, kb, L->x0, y, 0.8f * a, 1.8f);
    y += altLinha(TXT_AJ_CAPS13, kr) + P(10); }

  // O titulo, 46/700.
  txC1(TXT_ILHA_TITULO, 40, it->titulo[0] ? it->titulo : i18n("Série"), AG_INK,
       L->x0, y, 46.0f, w, a);
  y += hC1(TXT_ILHA_TITULO, 40, 46.0f, 244) + P(8);

  // "T3 E9 · The Last Empress · Apple TV+ · 58 min" (the milestone is already on the badge).
  { char ep[220], apoio[240];
    linhaEpisodio(it, ep, sizeof ep);
    agenda_apoio(it, apoio, sizeof apoio);
    if (ep[0] && apoio[0]) snprintf(buf, sizeof buf, "%s \xc2\xb7 %s", ep, apoio);
    else snprintf(buf, sizeof buf, "%s", ep[0] ? ep : apoio);
    if (buf[0]) {
      txC1(TXT_V2_24, 24, buf, AG_INK2, L->x0, y, 24.0f, w, a);
      y += hC1(TXT_V2_24, 24, 24.0f, 179) + P(12);
    } }

  // The synopsis (21, up to 3 lines) and, when there is one, the latest headline as a quote with the hint to open it: what the focused card said before. OK opens the row's modal, and "Ultimas noticias" lives in it.
  { const Noticia *nt = noticias_item(it->imdb, 0);
    int temNot = nt && nt->titulo[0];
    maxSin = temNot ? 2 : 3;
    if (aviso) maxSin--;
    if (it->sinopse[0]) {
      float lead = sinopse_entrelinha(TXT_AJ_ESTADO, 30);
      float px = sinopse_entrelinha(TXT_AJ_ESTADO, 21);
      int max = sinopse_linhas(TXT_AJ_ESTADO, 30, maxSin);
      int k = blocoC1(TXT_AJ_ESTADO, 18, it->sinopse, L->x0, y, px, w, lead, max, AG_INK2, a);
      y += P(lead) * (float)k + P(6);
    }
    if (temNot) {
      const char *dica = i18n("OK para ler mais");
      float dw = txC1(TXT_ILHA_APOIO, 16, dica, AG_INK3, -1.0f, 0, 18.0f, w, 1.0f);
      float qw;
      snprintf(buf, sizeof buf, "\xe2\x80\x9c%s\xe2\x80\x9d", nt->titulo);
      qw = txC1(TXT_AJ_ESTADO, 18, buf, 205, 208, 214, L->x0, y, 21.0f, w - dw - P(14), a);
      txC1(TXT_ILHA_APOIO, 16, dica, AG_INK3, L->x0 + qw + P(14), y + P(3), 18.0f, dw + 1.0f, a);
      y += P(30) + P(6);
    } }

  // The chips: the reminder state is "Ver serie". They are STATE, not focus: the D-pad lives in the list; OK opens the modal, where turning on/off and opening the title remain actions (same path as before).
  y += P(10);
  { float x = L->x0;
    if (temChip(it))
      x += chipC1(it->lembrete ? i18n("Lembrete ativo") : i18n("Lembrar-me"), x, y,
                  it->lembrete, 1, a) + P(12);
    chipC1(i18n("Ver série"), x, y, 0, 0, a); }

  if (aviso) {
    // Dim amber and not the accent: it is information, not an error. At the foot of the column.
    float lh = P(23);
    int nl = agendaui_sinopse_linhas(TXT_ILHA_HORA, aviso, w / escDe(16.0f, 15), 2, 214, 178, 110);
    if (nl < 1) nl = 1;
    blocoC1(TXT_ILHA_HORA, 15, aviso, L->x0, NV_TELA_H - P(44) - lh * (float)nl,
            16.0f, w, 23.0f, 2, 214, 178, 110, a);
  }
}

// The Lista/Mes segmented control of the mockup (.seg): glass track, the ACTIVE item in solid white with dark text. With focus on the header, the FOCUSED item is the white one; the active unfocused item stays on the light step with the text in the accent: the state stays readable without a focus ring.
static float segC1(float xDir, float yc, int desenhar) {
  const char *rot[2] = { i18n("Lista"), i18n("Mês") };
  int id[2] = { AG_CAB_LISTA, AG_CAB_MES };
  int telefone = agColunaUnica();
  float corpo = telefone ? agTelefonePx(32) : 21;
  TxtEstilo estilo = telefone ? TXT_G30M : TXT_AJ_SEG;
  float fonte = telefone ? 30 : 20;
  float padX = P(telefone ? agTelefonePx(24) : 16), padY = P(telefone ? agTelefonePx(16) : 6);
  float pad = P(4), gap = P(telefone ? agTelefonePx(8) : 4), w[2], h, total, x;
  int k, ar, ag, ab;
  acentoInt(&ar, &ag, &ab);
  h = hC1(estilo, fonte, corpo, 17) + 2.0f * padY;
  if (telefone && h < P(agTelefonePx(120))) h = P(agTelefonePx(120));
  for (k = 0; k < 2; k++) {
    w[k] = txC1(estilo, fonte, rot[k], 17, 17, 17, -1.0f, 0, corpo, P(300), 1.0f) + 2.0f * padX;
    // One pixel of the font stops the scale rounding from clipping the label.
    if (telefone) w[k] += escDe(corpo, fonte);
  }
  total = pad * 2.0f + w[0] + gap + w[1];
  if (!desenhar) return total;
  { GfxRect tr = { xDir - total, yc - h * 0.5f - pad, total, h + pad * 2.0f };
    if (ajustes_vidro()) gfx_vidro_folha(tr, 0.5f, 1.0f);
    else gfx_cor(tr, 0.5f, .141f, .149f, .173f, 1.0f);
    x = tr.x + pad; }
  for (k = 0; k < 2; k++) {
    int ativo = (id[k] == AG_CAB_MES) == (vistaMes != 0);
    int foc = focoCabecalho == id[k];
    int branco = focoCabecalho ? foc : ativo;
    GfxRect ir = { x, yc - h * 0.5f, w[k], h };
    if (!ctxAberto) ponteiro_alvo(ir.x, ir.y, ir.w, ir.h, ponteiroCab, NULL, id[k], 0);
    if (branco) gfx_cor(ir, 0.5f, 1, 1, 1, 1.0f);
    else if (ativo) gfx_cor(ir, 0.5f, 1, 1, 1, 0.12f);
    if (branco)
      txC1(estilo, fonte, rot[k], 17, 17, 17, x + padX,
           telefone ? ir.y + (ir.h - hC1(estilo, fonte, corpo, 17)) * .5f : ir.y + padY, corpo, telefone ? w[k] - padX * 2 : P(300), 1.0f);
    else if (ativo)
      txC1(estilo, fonte, rot[k], ar, ag, ab, x + padX,
           telefone ? ir.y + (ir.h - hC1(estilo, fonte, corpo, ar)) * .5f : ir.y + padY, corpo, telefone ? w[k] - padX * 2 : P(300), 1.0f);
    else
      txC1(telefone ? TXT_G30M : TXT_AJ_SUB, fonte, rot[k], AG_INK2, x + padX,
           telefone ? ir.y + (ir.h - hC1(estilo, fonte, corpo, 179)) * .5f : ir.y + padY, corpo, telefone ? w[k] - padX * 2 : P(300), 1.0f);
    x += w[k] + gap;
  }
  return total;
}

// THE RIGHT ISLAND: the material of the islands (salvospainel.c, painelFlutuante): short shadow, glass core (gfx_vidro_folha) or solid, and the wide faint light in the top corner. No rim.
static void ilhaC1(GfxRect p) {
  const int vid = ajustes_vidro();
  float raio = P(36) / p.h;
  gfx_sombra_sob((GfxRect){ p.x - 18.0f, p.y - 8.0f, p.w + 36.0f, p.h + 40.0f }, 1.0f, 0, 0.5f,
                 0, 0, 0, .38f, p, raio * p.h, vid ? 0.0f : .98f);
  if (vid) gfx_vidro_folha(p, raio, 1.0f);
  else gfx_cor(p, raio, .071f, .075f, .086f, .98f);
  if (!vid) gfx_luz_canto(p, raio, p.w * .25f, -p.h * .25f, p.w * .9f, 1, 1, 1, .04f);
}

// The island header: the count on the left and the selector on the right.
static void seletorAgendaTelefone(float x, float xDir, float y);
static void cabecalhoIlha(const AgC1 *L) {
  char sub[200];
  int i, n = agenda_n(), comData = 0;
  float yc = L->pnY + P(22) + P(22);
  float segW = 0;
  if (!agColunaUnica()) segW = segC1(L->pnX + L->pnW - P(22), yc, 1);
  for (i = 0; i < n; i++) if (temData(agenda_lista(i))) comData++;
  if (n == 0)
    snprintf(sub, sizeof sub, "%s", i18n("Salve uma série ou comece a assistir para ela aparecer aqui"));
  else if (comData == 1)
    snprintf(sub, sizeof sub, i18n("%d série com data confirmada · %d acompanhadas"), comData, n);
  else
    snprintf(sub, sizeof sub, i18n("%d séries com data confirmada · %d acompanhadas"), comData, n);
  if (agColunaUnica()) {
    blocoC1(TXT_G28R, 28, sub, L->pnX + P(22), L->pnY + P(agTelefonePx(24)),
            agTelefonePx(28), L->pnW - P(44), agTelefonePx(40), 2, AG_INK2, 1);
    seletorAgendaTelefone(L->pnX + P(22), L->pnX + L->pnW - P(22), L->pnY + P(agTelefonePx(120)));
    return;
  }
  txC1(TXT_AJ_ESTADO, 18, sub, AG_INK2, L->pnX + P(22),
       yc - hC1(TXT_AJ_ESTADO, 18, 20.0f, 179) * 0.5f, 20.0f,
       L->pnW - P(44) - segW - P(20), 1.0f);
}

// THE TIME THREAD: 3 px at 18 from the start of the list, in the accent at the top and fading to neutral (white at 12%): the mockup's gradient in bands. It follows the DOCUMENT: the accent is the start of the agenda (today), not the top of the island.
static void fioC1(const AgC1 *L, float y0, float y1) {
  float ar, ag, ab, x = L->lsX + P(18) - P(1.5f), passo = P(8), y, gr;
  ajustes_acento(&ar, &ag, &ab);
  gr = (y1 - y0) * 0.4f;
  if (gr > P(420)) gr = P(420);
  if (gr < 1.0f) gr = 1.0f;
  for (y = y0; y < y1; y += passo) {
    float h = y + passo > y1 ? y1 - y : passo;
    float t = (y - y0) / gr;
    if (y + h < L->lsY || y > L->lsY + L->lsH) continue;
    if (t > 1.0f) t = 1.0f;
    gfx_cor((GfxRect){ x, y, P(3), h }, 0.0f,
            ar + (1.0f - ar) * t, ag + (1.0f - ag) * t, ab + (1.0f - ab) * t,
            1.0f - 0.88f * t);
  }
}

// THE POINT of each row on the thread: 14 px, core #2a2d33 and a 3 rim at 35%; the focused row's lights up (white core, accent rim, 6 halo at 30%).
static void pontoC1(float cx, float cy, float f) {
  float ar, ag, ab, d = P(14), aro = P(20);
  ajustes_acento(&ar, &ag, &ab);
  if (f > 0.01f) {
    float hd = aro + P(12);
    gfx_cor((GfxRect){ cx - hd * 0.5f, cy - hd * 0.5f, hd, hd }, 0.5f, ar, ag, ab, 0.30f * f);
  }
  gfx_cor((GfxRect){ cx - aro * 0.5f, cy - aro * 0.5f, aro, aro }, 0.5f, 1, 1, 1, 0.35f * (1.0f - f));
  gfx_cor((GfxRect){ cx - aro * 0.5f, cy - aro * 0.5f, aro, aro }, 0.5f, ar, ag, ab, f);
  gfx_cor((GfxRect){ cx - d * 0.5f, cy - d * 0.5f, d, d }, 0.5f,
          .165f + .835f * f, .176f + .824f * f, .2f + .8f * f, 1.0f);
}

// The group header (.grp): spaced caps at 17 in light grey, a 1 px line below: the same voice as the section headers of the Settings.
static void grupoC1(const AgC1 *L, int g, int qtd, float y) {
  char cru[80], rot[120];
  const char *nome = g == 0 ? i18n("Hoje") : g == 1 ? i18n("Esta semana")
                   : g == 2 ? i18n("Mais tarde") : i18n("Sem data prevista");
  float ty = y + P(18);
  if (g == 3) snprintf(cru, sizeof cru, "%s \xc2\xb7 %d", nome, qtd);
  else snprintf(cru, sizeof cru, "%s", nome);
  maiusc(rot, sizeof rot, cru);
  if (agColunaUnica())
    txC1(TXT_G28B, 28, rot, AG_INK2, L->lsX + P(46), y + P(agTelefonePx(18)),
         agTelefonePx(28), L->lsW - P(46), 1);
  else txt_tracking(TXT_AJ_CAPS13, rot, AG_INK2, L->lsX + P(46), ty, 1.0f, 1.6f);
  gfx_cor((GfxRect){ L->lsX, y + agGrupoH() - P(7), L->lsW, P(1) }, 0, 1, 1, 1, 0.08f);
}

static void metaTelefone(const AgItem *it, char *meta, size_t tam) {
  char dl[48], ep[220];
  const char *selo = !strcmp(it->tipoEp, "premiere") ? i18n("Estreia") :
                     !strcmp(it->tipoEp, "finale") ? i18n("Final") : "";
  if (temData(it)) {
    size_t u;
    dataLinha(it, dl, sizeof dl);
    u = (size_t)snprintf(meta, tam, "%s", dl);
    if (it->temporada > 0 && it->episodio > 0 && u < tam)
      u += (size_t)snprintf(meta + u, tam - u, " \xc2\xb7 T%d E%d", it->temporada, it->episodio);
    if (selo[0] && u < tam) u += (size_t)snprintf(meta + u, tam - u, " \xc2\xb7 %s", selo);
    if (it->rede[0] && u < tam) snprintf(meta + u, tam - u, " \xc2\xb7 %s", it->rede);
  } else {
    const char *sit = situacaoTxt(it);
    linhaEpisodio(it, ep, sizeof ep);
    snprintf(meta, tam, "%s%s%s", sit ? sit : "", sit && ep[0] ? " \xc2\xb7 " : "",
             ep[0] ? ep : sit ? "" : i18n("Sem data"));
  }
}

// ONE ROW (.ar): thumbnail 170x96, name (+ Estreia/Final badge), meta and the bell on the right: solid and bright with a reminder, outline and dim without. The focused row gets the mockup's surface (accent at 14% over white at 12%). Those with no date are at 55% when unfocused.
static void linhaC1(const AgC1 *L, const AgItem *it, float y, float f) {
  float x = L->lsX + P(46), w = L->lsW - P(46);
  float tx = x + P(14) + P(170) + P(18), sinoW = P(26), tw;
  float apaga = grupoDe(it) == 3 ? 0.55f + 0.45f * f : 1.0f;
  char meta[300], dl[48], selo[32];
  GfxRect r = { x, y, w, P(AG_ROW_H) };
  if (agColunaUnica()) {
    float pad = P(agTelefonePx(14)), artW = P(agTelefonePx(200)), artH = P(agTelefonePx(112));
    float corpo = agTelefonePx(42), apoio = agTelefonePx(34), lead = agTelefonePx(44);
    float nh = hC1(TXT_TITULO3, 48, corpo, 244), mh = P(lead * 2);
    float textY;
    r.h = agLinhaH();
    sinoW = P(agTelefonePx(32));
    tx = x + pad + artW + P(agTelefonePx(20));
    tw = x + w - pad - sinoW - P(agTelefonePx(18)) - tx;
    if (f > .01f) {
      float ar, ag, ab;
      ajustes_acento(&ar, &ag, &ab);
      gfx_cor(r, P(18) / r.h, .14f * ar + .86f, .14f * ag + .86f, .14f * ab + .86f, .243f * f);
    }
    arteItem((GfxRect){x + pad, y + (r.h - artH) * .5f, artW, artH}, it, 16, apaga);
    if (temChip(it)) gfx_icone((GfxRect){x + w - pad - sinoW, y + (r.h - sinoW) * .5f, sinoW, sinoW},
                              it->lembrete ? "sino" : "aj_bell", .88f, .9f, .94f, apaga);
    textY = y + (r.h - nh - P(agTelefonePx(8)) - mh) * .5f;
    txC1(TXT_TITULO3, 48, it->titulo[0] ? it->titulo : i18n("Série"), AG_INK,
         tx, textY, corpo, tw, apaga);
    metaTelefone(it, meta, sizeof meta);
    blocoC1(TXT_G28R, 28, meta, tx, textY + nh + P(agTelefonePx(8)), apoio, tw,
            lead, 2, AG_INK2, apaga);
    return;
  }
  if (f > 0.01f) {
    float ar, ag, ab;
    ajustes_acento(&ar, &ag, &ab);
    gfx_cor(r, P(18) / r.h, .14f * ar + .86f, .14f * ag + .86f, .14f * ab + .86f, .243f * f);
  }
  arteItem((GfxRect){ x + P(14), y + P(10), P(170), P(96) }, it, 16.0f, apaga);

  // The bell: only on items that can have a reminder.
  if (temChip(it)) {
    GfxRect ic = { x + w - P(14) - sinoW, y + (r.h - sinoW) * 0.5f, sinoW, sinoW };
    if (it->lembrete) gfx_icone(ic, "sino", 244 / 255.0f, 245 / 255.0f, 247 / 255.0f, apaga);
    else gfx_icone(ic, "aj_bell", 179 / 255.0f, 183 / 255.0f, 191 / 255.0f, 0.55f * apaga);
  }
  tw = x + w - P(14) - sinoW - P(18) - tx;

  // Nome + selo curto.
  selo[0] = 0;
  if (!strcmp(it->tipoEp, "premiere")) snprintf(selo, sizeof selo, "%s", i18n("Estreia"));
  else if (!strcmp(it->tipoEp, "finale")) snprintf(selo, sizeof selo, "%s", i18n("Final"));
  { float sw = selo[0] ? seloC1(selo, 0, 0, 0, 1.0f, 0) : 0.0f;
    float nh = hC1(TXT_ILHA_NOME, 24, 24.0f, 244), mh = hC1(TXT_ILHA_APOIO, 16, 18.0f, 179);
    float ny = y + (r.h - nh - P(2) - mh) * 0.5f, nw;
    nw = txC1(TXT_ILHA_NOME, 24, it->titulo[0] ? it->titulo : i18n("Série"), AG_INK,
              tx, ny, 24.0f, sw > 0.0f ? tw - sw - P(10) : tw, apaga);
    if (sw > 0.0f)
      seloC1(selo, tx + nw + P(10), ny + (nh - hC1(TXT_AJ_CAPS13, 14, 15.0f, 255) - P(8)) * 0.5f,
             0, apaga, 1);

    // The meta: "Qui 17 · T2 E4 · HBO"; later it takes "em 7 semanas"; with no date, the situation and the last episode.
    meta[0] = 0;
    if (temData(it)) {
      size_t u;
      dataLinha(it, dl, sizeof dl);
      u = (size_t)snprintf(meta, sizeof meta, "%s", dl);
      if (grupoDe(it) == 2) {
        char fal[64];
        agenda_falta(it->dataProx, fal, sizeof fal);
        if (fal[0] && u < sizeof meta) u += (size_t)snprintf(meta + u, sizeof meta - u, " \xc2\xb7 %s", fal);
      }
      if (it->temporada > 0 && it->episodio > 0 && u < sizeof meta)
        u += (size_t)snprintf(meta + u, sizeof meta - u, " \xc2\xb7 T%d E%d", it->temporada, it->episodio);
      if (it->rede[0] && u < sizeof meta)
        snprintf(meta + u, sizeof meta - u, " \xc2\xb7 %s", it->rede);
    } else {
      char ep[220];
      const char *sit = situacaoTxt(it);
      linhaEpisodio(it, ep, sizeof ep);
      if (sit && ep[0]) snprintf(meta, sizeof meta, "%s \xc2\xb7 %s", sit, ep);
      else snprintf(meta, sizeof meta, "%s", sit ? sit : ep[0] ? ep : i18n("Sem data"));
    }
    txC1(TXT_ILHA_APOIO, 16, meta, AG_INK2, tx, ny + nh + P(2), 18.0f, tw, apaga); }
}

// The WHOLE list inside the island, scrolled and clipped to it.
static void desenhaLista(const AgC1 *L) {
  int n = agenda_n(), i, semData = 0;
  float top;
#ifdef NV_TOUCH_UI
  if (agColunaUnica()) {
    toquerol_vincular(&toqueAgenda, (GfxRect){L->pnX, L->lsY, L->pnW, L->lsH}, gfx_escala(),
                     0.0f, alturaDoc() - L->lsH, 1, &scrollY);
    ponteiro_rolagem(toqueAgendaRolar);
  }
#endif
  top = L->lsY - scrollY;
  for (i = 0; i < n; i++) if (grupo(i) == 3) semData++;
  gfx_recorte(L->pnX, L->lsY, L->pnW, L->lsH);
  if (n > 0) fioC1(L, top + P(10), top + alturaDoc() - P(10));
  for (i = 0; i < n && i < AG_MAX; i++) {
    const AgItem *it = agenda_lista(i);
    float y = top + yDe(i);
    if (!it) continue;
    if (abreGrupo(i)) {
      float gy = y - agGrupoH() - agLinhaGap();
      if (gy < L->lsY + L->lsH && gy + agGrupoH() > L->lsY)
        grupoC1(L, grupo(i), semData, gy);
    }
    if (y > L->lsY + L->lsH || y + agLinhaH() < L->lsY) continue;
    if (!ctxAberto)
      ponteiro_alvo_faixa(L->lsX + P(46), y, L->lsW - P(46), agLinhaH(), L->lsY, L->lsY + L->lsH,
                          ponteiroLinha, NULL, i, 0);
    linhaC1(L, it, y, animFoco[i]);
    pontoC1(L->lsX + P(18), y + agLinhaH() * 0.5f, animFoco[i]);
  }
  gfx_sem_recorte();
}


// --- the floating panels: the row modal, the headlines, the news ------------
//
// IN THE LANGUAGE OF THE FLOATING PANELS (menu.c, 21/09/2026): surface 0.055/0.058/0.068, almost opaque with a 28 corner, the light in the highlight colour entering from the top (gfx_luz_canto, clipped by the corner itself) and the focused row as a highlight PILL with the diffuse glow behind it (GFX_SOMBRA 0.35).
//
// WITH THE GLASS INTERFACE (ajustes_vidro), the SAME drawing as the menu with glass: the panel is gfx_vidro_painel (translucent, 1.5 px rim) and the focused row is the solid pill of gfx_vidro_pilula_cheia: the highlight is still the theme's, and the ink comes from gfx_vidro_tinta. No surface gets a gradient.
#define AGC_W      1320.0f
#define AGC_PAD      44.0f
#define AGC_ACAO_W  500.0f
#define AGC_LINHA    76.0f
#define AGC_HIST_L   60.0f
#define AGN_W      1040.0f
#define AGN_LINHA    96.0f
#define AGN_FOCO    236.0f
#define AGL_W      1200.0f
#define AGL_H       700.0f
// With no text (the QR fallback), the panel shrinks to what it has: a headline of up to three lines, the sentence and the QR. With a fixed 900 there was half a screen of empty space below the QR (capture -fx-noticia-qr, 29/09/2026).
#define AGL_H_FALHA 560.0f
#define AGL_IMG_W   360.0f
#define AGL_QR      124.0f

// GLASS UI: the floating panels (the row modal, the headlines, the news) are ISLANDS: short shadow, glass or solid core, wide faint WHITE light in the top corner (it was the light in the highlight colour), no rim. With glass the dark underlay still stays below: behind there is TEXT (the Agenda's rows), and text behind text reads as dirt (capture -fx-modal-vidro, 29/09/2026).
static void painelFlutuante(GfxRect r, float ar, float ag, float ab, float a) {
  const int vid = ajustes_vidro();
  float raio = 36.0f / r.h;
  (void)ar; (void)ag; (void)ab;
  gfx_rect((GfxRect){ r.x - 18.0f, r.y - 8.0f, r.w + 36.0f, r.h + 40.0f }, 0, GFX_SOMBRA,
           1.0f, 0, 0, 0.5f, 0, 0, 0, .42f * a);
  if (vid) gfx_vidro_folha(r, raio, a);
  else gfx_cor(r, raio, .071f, .075f, .086f, .99f * a);
  if (!vid) gfx_luz_canto(r, raio, r.w * .25f, -r.h * .25f, r.w * .9f, 1, 1, 1, .04f * a);
}
// THE FOCUSED ROW of the panels (modal actions, opened headline): a surface one step lighter, like the menu and Social, with no highlight pill.
static void pilulaFoco(GfxRect lr, float ar, float ag, float ab, float a) {
  (void)ar; (void)ag; (void)ab;
  float rf = 0.5f > 22.0f / lr.h ? 22.0f / lr.h : 0.5f;
  if (gfx_foco_placa(lr, rf, 1.0f, a)) return;
  if (ajustes_vidro()) gfx_cor(lr, rf, 1, 1, 1, .12f * a);
  else gfx_cor(lr, rf, .17f, .176f, .204f, a);
}
// Text ink over the focused row: light, the surface is not the highlight.
static GfxRect agModalR(float w, float h, float a) {
  float margem = agColunaUnica() ? P(48) : NV_MARGEM_Y;
  if (agColunaUnica()) w = fminf(w, NV_TELA_W - 2 * margem);
  h = fminf(h, NV_TELA_H - 2 * margem);
  return (GfxRect){(NV_TELA_W - w) * .5f, (NV_TELA_H - h) * .5f + (1 - a) * 24, w, h};
}
static GfxRect agModalCorpo(GfxRect r) {
  float y = r.y + AGC_PAD + AG_CARTAZ_H + 44;
  return (GfxRect){r.x + AGC_PAD, y, r.w - 2 * AGC_PAD, r.y + r.h - AGC_PAD - y};
}
static int tintaF(void)  { return 255; }
static int tintaF2(void) { return 200; }

// "12 set" / "12 Sep" / "12 вер" from an ISO date. "" when it is not a date.
static void dataCurtaIso(const char *iso, char *dst, size_t tam) {
  int d = agenda_dia(iso), m = agenda_mes(iso), a = agenda_ano(iso);
  dst[0] = 0;
  if (d < 1 || m < 1) return;
  // THE YEAR only when it is not the current one, the same rule as the news dates in noticias.c.
  if (a && a != agenda_ano(agenda_hoje()))
    snprintf(dst, tam, "%d %s %d", d, idioma_mes_curto(ajustes_idioma(), m - 1), a);
  else
    snprintf(dst, tam, "%d %s", d, idioma_mes_curto(ajustes_idioma(), m - 1));
}

// Height of a text stack, measured and not hard-coded: "Hg" gives the whole box.
static float hEstilo(TxtEstilo e) { return altLinha(e, 238); }

// Panel title and subtitle STACKED BY THE MEASURED HEIGHT. The headlines panel put the subtitle at a fixed +58 below a TXT_TITULO2 of ~68 box: "Ultimas noticias" touched the foot of the title (capture -ctx-noticias, before this revision). Returns the y just below the subtitle.
static float cabecalho(float x, float y, float w, const char *titulo,
                       const char *sub, float a) {
  TxtLinha t = txt_linha_corta(TXT_TITULO3, titulo, 246, 247, 250, 255, w);
  txt_desenhar_alpha(t, x, y, a);
  y += (float)t.h + 4.0f;
  if (sub && sub[0]) {
    TxtLinha s = txt_linha_corta(TXT_CAPTION, sub, 150, 153, 162, 255, w);
    txt_desenhar_alpha(s, x, y, a);
    y += (float)s.h;
  }
  return y;
}

static const char *rotuloAcao(const AgItem *it, const AgModal *m, int ac,
                              char *buf, size_t tam) {
  switch (ac) {
    case AC_ASSISTIR:
      snprintf(buf, tam, i18n("Assistir T%dE%d"), m->eps[m->proximo].temporada,
               m->eps[m->proximo].episodio);
      return buf;
    case AC_ABRIR:    return i18n("Abrir o título");
    case AC_NOTICIAS: return i18n("Últimas notícias");
    case AC_VISTOS:
      if (m->naoVistos == 1) {
        int i;
        for (i = 0; i < m->n; i++)
          if (m->eps[i].visto != 1) {
            snprintf(buf, tam, i18n("Marcar T%dE%d como assistido"),
                     m->eps[i].temporada, m->eps[i].episodio);
            return buf;
          }
      }
      snprintf(buf, tam, i18n("Marcar %d episódios como assistidos"), m->naoVistos);
      return buf;
    case AC_LEMBRETE:
      return it->lembrete ? i18n("Desligar o lembrete") : i18n("Lembrar-me");
  }
  return "";
}

// THE HISTORY COLUMN: header in spaced caps (the voice of the month labels on the timeline), one row per episode (code, name, day, state), and the empty states said in one sentence, never a blank list.
//
// THE STATE IS NOT ONLY COLOUR: watched gets the check and the word, not watched gets the dot in the highlight and the word, unknown only the word, dimmer. Whoever cannot tell colours apart reads the shape, as with the bell on the row.
static void desenhaHistorico(const AgItem *it, const AgModal *m, float x, float y,
                             float w, float a) {
  char rot[160], resumo[64];
  const char *desde = agenda_lembrete_desde(it->imdb);
  float ar, ag, ab;
  int i;
  ajustes_acento(&ar, &ag, &ab);
  if (it->lembrete && desde[0]) {
    char d[32];
    dataCurtaIso(desde, d, sizeof d);
    snprintf(rot, sizeof rot, i18n("Lançados desde o lembrete · %s"), d);
  } else snprintf(rot, sizeof rot, "%s", i18n("Últimos episódios"));
  { char caps[200];
    idioma_maiusc(caps, sizeof caps, rot);
    txt_tracking(TXT_CAPTION2, caps, 132, 134, 142, x, y, a, 2.0f); }
  // "2 de 3 assistidos" on the right of the header, only when the map knows all of them.
  resumo[0] = 0;
  if (m->estado == AG_HIST_PRONTO && m->n > 0) {
    int vistos = 0, sabidos = 0;
    for (i = 0; i < m->n; i++) { if (m->eps[i].visto >= 0) sabidos++; if (m->eps[i].visto == 1) vistos++; }
    if (sabidos == m->n) snprintf(resumo, sizeof resumo, i18n("%d de %d assistidos"), vistos, m->n);
  }
  if (resumo[0]) {
    TxtLinha l = txt_linha(TXT_CAPTION2, resumo, 150, 153, 162, 255);
    txt_desenhar_alpha(l, x + w - (float)l.w, y, a);
  }
  y += hEstilo(TXT_CAPTION2) + 14.0f;
  regua(x, x + w, y, 0.62f, 0.12f * a);
  y += 10.0f;

  if (m->estado != AG_HIST_PRONTO) {
    const char *msg = m->estado == AG_HIST_FALHOU ? i18n("Não foi possível carregar os episódios.")
                                                  : i18n("Carregando episódios…");
    TxtLinha l = txt_linha_corta(TXT_CALLOUT, msg, 170, 174, 184, 255, w);
    txt_desenhar_alpha(l, x, y + (AGC_HIST_L - (float)l.h) * 0.5f, a);
    if (m->estado != AG_HIST_FALHOU) {
      // THE SKELETON of three rows where the list is going to enter: it says the shape of what is coming, and the list enters whole at once.
      int k;
      for (k = 1; k <= 3; k++) {
        GfxRect sk = { x, y + AGC_HIST_L * (float)k + 20.0f, w * (k == 2 ? 0.62f : 0.78f), 18.0f };
        gfx_esqueleto(sk, 0.5f, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
      }
    }
    return;
  }
  if (m->n == 0) {
    const char *msg = it->lembrete ? i18n("Nada foi lançado desde o lembrete.")
                                   : i18n("Nenhum episódio lançado ainda.");
    TxtLinha l = txt_linha_corta(TXT_CALLOUT, msg, 170, 174, 184, 255, w);
    txt_desenhar_alpha(l, x, y + (AGC_HIST_L - (float)l.h) * 0.5f, a);
    return;
  }
  // FIXED columns on every row (code 92, state 196, day 104): this is what lines the days up on one line and leaves the name with the remainder, cut with "…". The STATE column is the width of the longest label OF THE ACTIVE LANGUAGE: with a hard-coded 196, "Не просмотрено" (ru) came out as "Не…" (capture -fx-ru-modal).
  { const float wCod = 80.0f, wDia = 90.0f;
    float wEst = 0.0f, wNome;
    { const char *R[3] = { i18n("Assistido"), i18n("Não assistido"), i18n("Desconhecido") };
      int k;
      for (k = 0; k < 3; k++) { float lw = (float)txt_largura(TXT_CAPTION2, R[k]); if (lw > wEst) wEst = lw; }
      wEst += 44.0f + 12.0f;
      if (wEst < 170.0f) wEst = 170.0f;
      if (wEst > w * 0.34f) wEst = w * 0.34f; }
    wNome = w - wCod - wEst - wDia - 24.0f;
    for (i = 0; i < m->n; i++) {
      const AgEp *e = &m->eps[i];
      float ly = y + AGC_HIST_L * (float)i, cy = ly + AGC_HIST_L * 0.5f;
      char cod[24], dia[32];
      const char *est;
      int c = e->visto == 1 ? 150 : 236;
      TxtLinha l;
      snprintf(cod, sizeof cod, i18n("T%dE%d"), e->temporada, e->episodio);
      l = txt_linha_corta(TXT_CAPTION2, cod, 132, 134, 142, 255, wCod - 8.0f);
      txt_desenhar_alpha(l, x, cy - (float)l.h * 0.5f, a);
      l = txt_linha_corta(TXT_CALLOUT, e->nome[0] ? e->nome : cod, c, c, c + 4 > 255 ? 255 : c + 4, 255, wNome);
      txt_desenhar_alpha(l, x + wCod, cy - (float)l.h * 0.5f, a);
      dataCurtaIso(e->data, dia, sizeof dia);
      l = txt_linha_corta(TXT_CAPTION2, dia, 150, 153, 162, 255, wDia);
      txt_desenhar_alpha(l, x + w - wEst - (float)l.w - 12.0f, cy - (float)l.h * 0.5f, a);
      { float xe = x + w - wEst + 12.0f;
        if (e->visto == 1) {
          GfxRect ic = { xe, cy - 11.0f, 22.0f, 22.0f };
          gfx_icone(ic, "check", 0.72f, 0.73f, 0.76f, a);
          est = i18n("Assistido");
          l = txt_linha_corta(TXT_CAPTION2, est, 170, 172, 180, 255, wEst - 44.0f);
          txt_desenhar_alpha(l, xe + 32.0f, cy - (float)l.h * 0.5f, a);
        } else if (e->visto == 0) {
          GfxRect pt = { xe + 5.0f, cy - 6.0f, 12.0f, 12.0f };
          gfx_cor(pt, 0.5f, ar, ag, ab, a);
          est = i18n("Não assistido");
          l = txt_linha_corta(TXT_CAPTION2, est, 238, 240, 244, 255, wEst - 44.0f);
          txt_desenhar_alpha(l, xe + 32.0f, cy - (float)l.h * 0.5f, a);
        } else {
          est = i18n("Desconhecido");
          // At the floor of 150 (DESIGN.md): dimmed, but readable at 3 m.
          l = txt_linha_corta(TXT_CAPTION2, est, 150, 152, 160, 255, wEst - 44.0f);
          txt_desenhar_alpha(l, xe + 32.0f, cy - (float)l.h * 0.5f, a);
        } }
    } }
}

static void desenhaModalSerie(const AgItem *it, float a) {
  float ar, ag, ab;
  AgModal m;
  float h, x, y, xTxt, wTxt, yCorpo, xHist, wHist;
  GfxRect r;
  int i, tf = tintaF();
  ajustes_acento(&ar, &ag, &ab);
  montaModal(it, &m);
  if (ctxFoco >= m.nAc) ctxFoco = m.nAc > 0 ? m.nAc - 1 : 0;
  // Height: the poster header (153) + breathing room + the LARGER of the two blocks below. Fixed by the full list (AG_HIST_VIS rows) and not by what has arrived, so the panel does not grow in front of the person when Cinemeta answers.
  int telefone = agColunaUnica();
  float hHist;
  { float hAc = (float)m.nAc * AGC_LINHA;
    hHist = hEstilo(TXT_CAPTION2) + 24.0f + AGC_HIST_L * (float)AG_HIST_VIS;
    h = AGC_PAD + AG_CARTAZ_H + 44.0f +
        (telefone ? hAc + 24 + hHist : hAc > hHist ? hAc : hHist) + AGC_PAD; }
  r = agModalR(AGC_W, h, a);
  painelFlutuante(r, ar, ag, ab, a);
  x = r.x + AGC_PAD; y = r.y + AGC_PAD;

  // --- header: poster, title, episode, reminder -------------------------
  // The poster at the SAME width as the row (AG_CARTAZ_W): it is the same texture, with no second decode (see the measure of tex_obter_larg at the top).
  { GfxRect cz = { x, y, AG_CARTAZ_W, AG_CARTAZ_H };
    GLuint tex = it->poster[0] ? tex_obter_larg(it->poster, AG_CARTAZ_W) : 0;
    if (tex) {
      gfx_tex_aspect_atual = AG_CARTAZ_W / AG_CARTAZ_H;
      gfx_rect(cz, tex, GFX_CARD, 0, 0, 0, AG_CARTAZ_RAIO, 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
    } else gfx_cor(cz, AG_CARTAZ_RAIO, 0.18f, 0.19f, 0.21f, a); }
  xTxt = x + AG_CARTAZ_W + 32.0f;
  wTxt = r.x + r.w - AGC_PAD - xTxt;
  { char ep[220], linha[300], falta[64];
    float yt = y + 6.0f;
    TxtLinha t = txt_linha_corta(TXT_TITULO3, it->titulo[0] ? it->titulo : i18n("Série"),
                                 246, 247, 250, 255, wTxt);
    txt_desenhar_alpha(t, xTxt, yt, a);
    yt += (float)t.h + 6.0f;
    linhaEpisodio(it, ep, sizeof ep);
    falta[0] = 0;
    if (temData(it)) agenda_falta(it->dataProx, falta, sizeof falta);
    if (ep[0] && falta[0]) snprintf(linha, sizeof linha, "%s \xc2\xb7 %s", ep, falta);
    else snprintf(linha, sizeof linha, "%s", ep[0] ? ep : falta);
    if (linha[0]) {
      TxtLinha l = txt_linha_corta(TXT_CALLOUT, linha, 206, 208, 214, 255, wTxt);
      txt_desenhar_alpha(l, xTxt, yt, a);
      yt += (float)l.h + 10.0f;
    }
    // THE REMINDER in one line: the bell and the sentence. "Sem lembrete" only when it can be turned on: a series that has ended has no reminder to offer, and the sentence would be noise.
    if (it->lembrete || agenda_pode_lembrar(it->imdb)) {
      char lb[120];
      const char *desde = agenda_lembrete_desde(it->imdb);
      int c = it->lembrete ? 236 : 150;
      GfxRect ic = { xTxt, yt + 1.0f, 26.0f, 26.0f };
      TxtLinha l;
      if (it->lembrete && desde[0]) {
        char d[32]; dataCurtaIso(desde, d, sizeof d);
        snprintf(lb, sizeof lb, i18n("Lembrete ativo desde %s"), d);
      } else snprintf(lb, sizeof lb, "%s", it->lembrete ? i18n("Lembrete ativo") : i18n("Sem lembrete"));
      agendaui_despertador(ic, it->lembrete, (float)c / 255.0f, (float)c / 255.0f,
                           (float)c / 255.0f, a, relogio, trocaEm);
      l = txt_linha_corta(TXT_CAPTION, lb, c, c, c + 4 > 255 ? 255 : c + 4, 255, wTxt - 40.0f);
      txt_desenhar_alpha(l, xTxt + 38.0f, yt + 14.0f - (float)l.h * 0.5f, a);
    } }

  // --- corpo: acoes a esquerda, historico a direita -------------------------
  yCorpo = y + AG_CARTAZ_H + 44.0f;
#ifdef NV_TOUCH_UI
  GfxRect corpo = agModalCorpo(r);
  if (telefone) {
    if (!toquerol_livre(&toqueModal)) {
      float fy = ctxFoco * AGC_LINHA;
      if (fy < toqueModalOffset) toqueModalOffset = fy;
      if (fy + AGC_LINHA > toqueModalOffset + corpo.h) toqueModalOffset = fy + AGC_LINHA - corpo.h;
    }
    toquerol_vincular(&toqueModal, corpo, gfx_escala(), 0,
                     m.nAc * AGC_LINHA + 24 + hHist - corpo.h, 1, &toqueModalOffset);
    toqueModalOffset = toquerol_clamp(toqueModalOffset, 0, toqueModal.maximo);
    ponteiro_rolagem(toqueAgendaRolar);
    yCorpo -= toqueModalOffset;
    gfx_recorte(corpo.x, corpo.y, corpo.w, corpo.h);
  }
#endif
  for (i = 0; i < m.nAc; i++) {
    char buf[160];
    int f = (i == ctxFoco);
    GfxRect lr = { telefone ? x : x - 20.0f, yCorpo + (float)i * AGC_LINHA,
                   telefone ? r.w - 2 * AGC_PAD : AGC_ACAO_W, AGC_LINHA - 12.0f };
    const char *rot = rotuloAcao(it, &m, m.ac[i], buf, sizeof buf);
    TxtLinha t;
    if (a > 0.99f && ctxAberto == 1) {
#ifdef NV_TOUCH_UI
      if (telefone) ponteiro_alvo_faixa(lr.x, lr.y, lr.w, lr.h, corpo.y, corpo.y + corpo.h, ponteiroAcao, NULL, i, 0);
      else
#endif
        ponteiro_alvo(lr.x, lr.y, lr.w, lr.h, ponteiroAcao, NULL, i, 0);
    }
    if (f) pilulaFoco(lr, ar, ag, ab, a);
    t = txt_linha_corta(TXT_CALLOUT, rot, f ? tf : 238, f ? tf : 240, f ? tf : 244, 255,
                        lr.w - 48.0f);
    txt_desenhar_alpha(t, lr.x + 24.0f, lr.y + (lr.h - (float)t.h) * 0.5f, a);
  }
  xHist = telefone ? x : x + AGC_ACAO_W + 32.0f;
  wHist = r.x + r.w - AGC_PAD - xHist;
  desenhaHistorico(it, &m, xHist, telefone ? yCorpo + m.nAc * AGC_LINHA + 24 : yCorpo + 4, wHist, a);
#ifdef NV_TOUCH_UI
  if (telefone) gfx_sem_recorte();
#endif
}

// --- THE HEADLINES ------------------------------------------------------------------
//
// OWNER'S REQUEST (29/09/2026): "when we are focused, let's improve the layout, make it prettier, with the header and the text". The focused row became a READING CARD: the headline as the header (TXT_HEADLINE, up to two lines), outlet and when ("IMDb · há 3 h") and an excerpt of the text in two lines. The other rows stay as a headline and an outlet, at 96 px.
//
// THE EXCERPT COMES FROM THE OUTLET'S PAGE, so it arrives later: the Google RSS only gives the headline again in the <description>. Requesting each headline's page when the panel opens would be a dozen downloads of 500 KB; so the excerpt is requested (noticia_pedir) when the focus STOPS for 350 ms on a row: the same page the OK is going to open, so nothing is downloaded for nothing. Until it arrives, the card already has its final height and the excerpt's place is a two-line skeleton; the text enters WHOLE at once (text gate, textgate.h). A page that gave no text: the card keeps the headline and the outlet, without an excerpt.
#define AGN_ESPERA_MS 350u

static int alturaManchete(int f) { return f ? (int)AGN_FOCO : (int)AGN_LINHA; }

#ifdef NV_TOUCH_UI
static float toqueMancheteY(int i) {
  return i * AGN_LINHA + (i > notFoco ? AGN_FOCO - AGN_LINHA : 0.0f);
}
static int toqueMancheteIndice(float offset, int n) {
  for (int i = 0; i < n; i++)
    if (toqueMancheteY(i + 1) > offset) return i;
  return n > 0 ? n - 1 : 0;
}
static unsigned toqueMancheteHash(unsigned h, const char *s) {
  for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
  return (h ^ 0xffu) * 16777619u;
}
static float toqueManchetePreparar(const AgItem *it, int n, GfxRect regiao, int ini, int ativa) {
  unsigned chave = toqueMancheteHash(2166136261u, it->imdb);
  chave = (chave ^ (unsigned)n) * 16777619u;
  for (int i = 0; i < n; i++) {
    const Noticia *nt = noticias_item(it->imdb, i);
    if (!nt) continue;
    chave = toqueMancheteHash(chave, nt->titulo);
    chave = toqueMancheteHash(chave, nt->link);
    chave = toqueMancheteHash(chave, nt->fonte);
  }
  if (chave != toqueManchetesChave) {
    toqueManchetesReiniciar(); toqueManchetesChave = chave;
  }
  if (!toquerol_livre(&toqueManchetes)) toqueManchetesOffset = toqueMancheteY(ini);
  if (ativa) {
    toquerol_vincular(&toqueManchetes, regiao, gfx_escala(), 0.0f,
                     toqueMancheteY(n) - regiao.h, 1, &toqueManchetesOffset);
    toqueManchetesOffset = toquerol_clamp(toqueManchetesOffset, 0.0f, toqueManchetes.maximo);
    ponteiro_rolagem(toqueAgendaRolar);
  }
  return toqueManchetesOffset;
}
#endif

static void desenhaManchetes(const AgItem *it, float a) {
  float ar, ag, ab;
  int n = noticias_n(it->imdb), i, resp = noticias_respondeu(it->imdb);
  int tf = tintaF(), tf2 = tintaF2();
  float h = 160.0f + (float)(n > 0 ? (n - 1) * AGN_LINHA + AGN_FOCO : AGN_LINHA) + 40.0f;
  float maxH = NV_TELA_H - 2.0f * NV_MARGEM_Y, y, yFim;
  long long agora = (long long)time(NULL);
  GfxRect r;
  ajustes_acento(&ar, &ag, &ab);
  if (h > maxH) h = maxH;
  r = agModalR(AGN_W, h, a);
  painelFlutuante(r, ar, ag, ab, a);
  y = cabecalho(r.x + 48.0f, r.y + 40.0f, r.w - 96.0f, it->titulo,
                i18n("Últimas notícias · Google News"), a) + 40.0f;
  if (!resp || n == 0) {
    TxtLinha t = txt_linha_corta(TXT_BODY, !resp ? i18n("Procurando…")
                                 : i18n("Nada publicado recentemente sobre este título."),
                                 170, 174, 184, 255, r.w - 96.0f);
    txt_desenhar_alpha(t, r.x + 48.0f, y + 20.0f, a);
    return;
  }
  if (notFoco >= n) notFoco = n - 1;
  yFim = r.y + r.h - 24.0f;
  // THE FIRST VISIBLE ROW: the smallest one that still leaves the focused one entirely inside the panel, adding up the real heights (the focused one is taller).
  { int ini = notFoco;
    float soma = (float)alturaManchete(1);
    while (ini > 0 && soma + (float)alturaManchete(0) <= yFim - y) { ini--; soma += (float)alturaManchete(0); }
#ifdef NV_TOUCH_UI
    float yTopo = y;
    if (agColunaUnica()) {
      y -= toqueManchetePreparar(it, n, (GfxRect){r.x, yTopo, r.w, yFim - yTopo}, ini, a > 0.99f && ctxAberto == 2);
      ini = 0;
    }
    gfx_recorte(r.x, yTopo, r.w, yFim - yTopo);
#else
    gfx_recorte(r.x, y, r.w, yFim - y);
#endif
    for (i = ini; i < n && y < yFim; i++) {
      const Noticia *nt = noticias_item(it->imdb, i);
      int f = (i == notFoco);
      float lh = (float)alturaManchete(f);
      // WHOLE ROWS ONLY: the one that does not fit down to the foot of the panel is left for scrolling, instead of coming out cut in the middle of the letters.
#ifdef NV_TOUCH_UI
      if (agColunaUnica()) {
        if (y + lh < yTopo) { y += lh; continue; }
      } else
#endif
      if (y + lh - 12.0f > yFim) break;
      GfxRect lr = { r.x + 28.0f, y, r.w - 56.0f, lh - 12.0f };
      char sub[160], quando[48];
      float tx = lr.x + 24.0f, tw = lr.w - 48.0f, ty;
      if (!nt) { y += lh; continue; }
      if (a > 0.99f && ctxAberto == 2) {
#ifdef NV_TOUCH_UI
        if (agColunaUnica()) ponteiro_alvo_faixa(lr.x, lr.y, lr.w, lr.h, yTopo, yFim, ponteiroManchete, NULL, i, 0);
        else
#endif
          ponteiro_alvo(lr.x, lr.y, lr.w, lr.h, ponteiroManchete, NULL, i, 0);
      }
      noticias_quando(nt, agora, quando, sizeof quando);
      if (quando[0] && nt->fonte[0]) snprintf(sub, sizeof sub, "%s \xc2\xb7 %s", nt->fonte, quando);
      else snprintf(sub, sizeof sub, "%s%s", nt->fonte, quando);
      if (!f) {
        TxtLinha t = txt_linha_corta(TXT_CALLOUT, nt->titulo, 238, 240, 244, 255, tw);
        txt_desenhar_alpha(t, tx, y + 14.0f, a);
        t = txt_linha_corta(TXT_CAPTION, sub, 150, 153, 162, 255, tw);
        txt_desenhar_alpha(t, tx, y + 14.0f + 40.0f, a);
        y += lh;
        continue;
      }
      pilulaFoco(lr, ar, ag, ab, a);
      // The excerpt is requested when the focus stops here (see the note above).
      if (nt->link[0] && SDL_GetTicks() - notDesde >= AGN_ESPERA_MS) noticia_pedir(nt->link);
      ty = y + 22.0f;
      { int nl = agendaui_sinopse(TXT_HEADLINE, nt->titulo, tx, ty, tw, 40.0f, 2, tf, tf, tf, a);
        ty += 40.0f * (float)(nl > 0 ? nl - 1 : 0) + hEstilo(TXT_HEADLINE) + 6.0f; }
      { TxtLinha s = txt_linha_corta(TXT_CAPTION, sub, tf2, tf2, tf2, 255, tw);
        txt_desenhar_alpha(s, tx, ty, a);
        ty += (float)s.h + 12.0f; }
      { int est = NTC_NADA;
        const NoticiaTexto *nx = nt->link[0] ? noticia_texto(nt->link, &est) : NULL;
        const char *trecho = NULL;
        if (nx && est == NTC_PRONTA) trecho = nx->l.resumo[0] ? nx->l.resumo : (nx->l.n ? nx->l.par[0] : NULL);
        if (trecho && trecho[0]) {
          int antes = txt_pendentes;
          float ga = f ? a * notTrechoA : 0.0f;
          // The last frame of the gate was already drawn with almost no opacity; the block appears together (NV_TXTGATE_AQUECER while it closes).
          agendaui_sinopse(TXT_CAPTION, trecho, tx, ty, tw, AG_SIN_LD, 2, tf2, tf2, tf2,
                           ga > NV_TXTGATE_AQUECER ? ga : NV_TXTGATE_AQUECER);
          notTrechoA = textogate_passo(&notTrechoGate, txt_pendentes - antes, SDL_GetTicks());
        } else if (nt->link[0] && (est == NTC_BUSCANDO ||
                                   (est == NTC_NADA && SDL_GetTicks() - notDesde < AGN_ESPERA_MS + 50u))) {
          int k;
          textogate_reiniciar(&notTrechoGate); notTrechoA = 0.0f;
          for (k = 0; k < 2; k++) {
            GfxRect sk = { tx, ty + AG_SIN_LD * (float)k + 6.0f, tw * (k ? 0.58f : 0.86f), 16.0f };
            // Esqueleto em cima do realce: a propria tinta secundaria a 22%.
            gfx_esqueleto(sk, 0.5f, (float)tf2 / 255.0f, (float)tf2 / 255.0f,
                          (float)tf2 / 255.0f, 0.22f * a);
          }
        } else { textogate_reiniciar(&notTrechoGate); notTrechoA = 0.0f; } }
      y += lh;
    }
    gfx_sem_recorte(); }
}

// --- THE NEWS ITEM -------------------------------------------------------------------
//
// THE READING MODAL: the cover (og:image) and the outlet on the left, the text on the right. The cover goes through tex_obter_larg AT THE DRAWN WIDTH (560), the same rule as every poster in the app: decoding stops at the screen size.
//
// THREE STATES, and none of them fakes it:
//   FETCHING  headline from the RSS + a skeleton of paragraphs; the text enters whole through the text gate when it arrives.
//   READY     summary (og:description) highlighted and up to six paragraphs, scrolled UP/DOWN inside the column (clipped, no gradient).
//   FAILED    the headline, a sentence saying the page did not allow reading, and the large "Abrir no celular" QR: the path that really remains.
// The QR appears in the last two states whenever the URL fits it (without the query, up to 134 bytes: leitura_url_qr); with no URL, "Leia em <veiculo>".
static GLuint texQrNot;
static char   qrNotDe[160];

static GLuint qrTextura(const char *texto) {
  Qr q; int lado, xq, yq; unsigned char *px;
  if (!texto || !texto[0]) return 0;
  if (!strcmp(qrNotDe, texto) && texQrNot) return texQrNot;
  if (!qr_gerar(&q, texto)) return 0;
  lado = q.lado + 8;                    // 4 modulos de silencio por lado
  px = (unsigned char *)malloc((size_t)lado * lado * 3);
  if (!px) return 0;
  memset(px, 255, (size_t)lado * lado * 3);
  for (yq = 0; yq < q.lado; yq++)
    for (xq = 0; xq < q.lado; xq++)
      if (qr_modulo(&q, xq, yq)) {
        size_t k = ((size_t)(yq + 4) * lado + (xq + 4)) * 3;
        px[k] = px[k + 1] = px[k + 2] = 0;
      }
  if (!texQrNot) glGenTextures(1, &texQrNot);
  glBindTexture(GL_TEXTURE_2D, texQrNot);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, lado, lado, 0, GL_RGB, GL_UNSIGNED_BYTE, px);
  // NEAREST: a blurred module with its neighbour is unreadable for the camera.
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);   // the bind above was outside gfx_rect
  free(px);
  snprintf(qrNotDe, sizeof qrNotDe, "%s", texto);
  return texQrNot;
}

static void desenhaNoticia(const AgItem *it, float a) {
  const Noticia *nt = noticias_item(it->imdb, notFoco);
  float ar, ag, ab, xL, xR, wR, y, yTopo, yFim;
  int est = NTC_NADA;
  const NoticiaTexto *nx;
  GfxRect r;
  char qrUrl[160] = "", host[120] = "", quando[48] = "";
  int semCapa = 0;
  if (!nt) return;
  ajustes_acento(&ar, &ag, &ab);
  nx = nt->link[0] ? noticia_texto(nt->link, &est) : NULL;
  if (!nt->link[0]) est = NTC_FALHOU;
  notHAlvo = est == NTC_FALHOU ? AGL_H_FALHA : AGL_H;
  { float h = notH > 0.0f ? notH : notHAlvo;
    r = agModalR(AGL_W, h, a); }
  painelFlutuante(r, ar, ag, ab, a);
  xL = r.x + 48.0f;
  xR = xL + AGL_IMG_W + 44.0f;
  int empilhado = agColunaUnica() && NV_TELA_H > NV_TELA_W;
  if (empilhado) xR = xL;
  wR = r.x + r.w - 56.0f - xR;
  yTopo = r.y + 48.0f;
  yFim = r.y + r.h - 48.0f;
#ifdef NV_TOUCH_UI
  if (agColunaUnica()) {
    toquerol_vincular(&toqueNoticia, (GfxRect){xR, yTopo, wR, yFim - yTopo}, gfx_escala(),
                     0.0f, notRolMax, 1, &notRol);
    ponteiro_rolagem(toqueAgendaRolar);
  }
#endif
  noticias_quando(nt, (long long)time(NULL), quando, sizeof quando);
  if (nx && nx->url[0]) { leitura_url_qr(nx->url, qrUrl, sizeof qrUrl); leitura_host(nx->url, host, sizeof host); }

  // --- coluna da esquerda: capa, veiculo, QR -----------------------------------
  if (!empilhado) {
  y = yTopo;
  { const char *img = nx ? nx->l.imagem : "";
    GfxRect cap = { xL, y, AGL_IMG_W, AGL_IMG_W * 9.0f / 16.0f };
    GLuint tex = img[0] ? tex_obter_larg(img, AGL_IMG_W) : 0;
    if (tex) {
      gfx_tex_aspect_atual = 16.0f / 9.0f;
      gfx_rect(cap, tex, GFX_CARD, 0, 0, 0, 20.0f / cap.h, 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
      y += cap.h + 28.0f;
    } else if (est == NTC_BUSCANDO || (img[0] && !tex_falhou(img))) {
      // The cover still arriving: its place is already there.
      gfx_esqueleto(cap, 20.0f / cap.h, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
      y += cap.h + 28.0f;
    } else {
      semCapa = 1;
      // NO COVER (page with no og:image, or that did not even let us read): the outlet's name as a NEWSPAPER HEADLINE in place of the photo, on the neutral surface of the cards. The column is not an empty space with two words at the top, and nothing there pretends to be the article's image.
      const char *fonte = (nx && nx->l.site[0]) ? nx->l.site : nt->fonte;
      TxtLinha t = txt_linha_corta(TXT_TITULO2, fonte, 214, 216, 222, 255, cap.w - 64.0f);
      gfx_cor(cap, 20.0f / cap.h, 0.10f, 0.11f, 0.13f, a);
      // The "when" goes along, just below the name: alone at the bottom of the card it would be orphaned, a loose word 100 px away from everything.
      { TxtLinha q = txt_linha_corta(TXT_CAPTION, quando, 150, 153, 162, 255, cap.w - 64.0f);
        float hb = (float)t.h + (quando[0] ? 6.0f + (float)q.h : 0.0f);
        float yb = cap.y + (cap.h - hb) * 0.5f;
        txt_desenhar_alpha(t, cap.x + (cap.w - (float)t.w) * 0.5f, yb, a);
        if (quando[0]) txt_desenhar_alpha(q, cap.x + (cap.w - (float)q.w) * 0.5f, yb + (float)t.h + 6.0f, a); }
      y += cap.h + 28.0f;
    } }
  { const char *fonte = (nx && nx->l.site[0]) ? nx->l.site : nt->fonte;
    TxtLinha t = txt_linha_corta(TXT_CALLOUT, fonte, 238, 240, 244, 255, AGL_IMG_W);
    // With a HEADLINE cover (no og:image) the outlet is already written on it: repeating it below would be the same name twice 300 px apart.
    if (semCapa) t.w = t.h = 0;
    else txt_desenhar_alpha(t, xL, y, a);
    y += (float)t.h + 4.0f;
    if (quando[0] && !semCapa) {
      t = txt_linha_corta(TXT_CAPTION, quando, 150, 153, 162, 255, AGL_IMG_W);
      txt_desenhar_alpha(t, xL, y, a);
      y += (float)t.h;
    } }
  if (est == NTC_PRONTA) {
    GLuint q = qrUrl[0] ? qrTextura(qrUrl) : 0;
    float lado = AGL_QR;
    float yq = yFim - lado;
    if (q && yq > y + 24.0f) {
      GfxRect rq = { xL, yq, lado, lado };
      TxtLinha t;
      gfx_rect(rq, q, GFX_SNAP, 0, 0.0f, 0.0f, 0.0f, 0, 0, 0, a);
      t = txt_linha_corta(TXT_CALLOUT, i18n("Abrir no celular"), 238, 240, 244, 255, AGL_IMG_W - lado - 28.0f);
      txt_desenhar_alpha(t, xL + lado + 28.0f, yq + lado * 0.5f - (float)t.h, a);
      if (host[0]) {
        t = txt_linha_corta(TXT_CAPTION, host, 150, 153, 162, 255, AGL_IMG_W - lado - 28.0f);
        txt_desenhar_alpha(t, xL + lado + 28.0f, yq + lado * 0.5f + 4.0f, a);
      }
    } else if (host[0] || nt->fonte[0]) {
      char leia[200];
      TxtLinha t;
      snprintf(leia, sizeof leia, i18n("Leia em %s"), host[0] ? host : nt->fonte);
      t = txt_linha_corta(TXT_CAPTION, leia, 150, 153, 162, 255, AGL_IMG_W);
      txt_desenhar_alpha(t, xL, yFim - (float)t.h, a);
    }
  }

  }
  // --- coluna da direita: manchete, resumo, paragrafos -------------------------
  gfx_recorte(xR, yTopo - 4.0f, wR + 24.0f, yFim - yTopo + 8.0f);
  { float yy = yTopo - notRol;
    int antes = txt_pendentes;
    float ga = est == NTC_PRONTA ? notGateA : 1.0f;
    const char *titulo = (nx && nx->l.titulo[0]) ? nx->l.titulo : nt->titulo;
    float gAlpha = a * (ga > NV_TXTGATE_AQUECER ? ga : NV_TXTGATE_AQUECER);
    if (empilhado) {
      char origem[256];
      snprintf(origem, sizeof origem, "%s%s%s", nx && nx->l.site[0] ? nx->l.site : nt->fonte,
               quando[0] ? " \xc2\xb7 " : "", quando);
      TxtLinha l = txt_linha_corta(TXT_CAPTION, origem, 150, 153, 162, 255, wR);
      txt_desenhar_alpha(l, xR, yy, a); yy += l.h + 16;
    }
    // The RSS headline first (it is already in hand); with the page ready, the og:title, which comes without the " - Veiculo" and is sometimes more complete.
    yy += txt_bloco_corta(TXT_TITULO3, est == NTC_PRONTA ? titulo : nt->titulo,
                          246, 247, 250, xR, yy, wR, 58.0f, est == NTC_PRONTA ? gAlpha : a, 3);
    yy += 22.0f;
    if (est == NTC_PRONTA && nx) {
      int k;
      if (nx->l.resumo[0]) {
        yy += txt_bloco_corta(TXT_CALLOUT, nx->l.resumo, 214, 216, 222, xR, yy, wR, 38.0f, gAlpha, 4);
        yy += 26.0f;
      }
      for (k = 0; k < nx->l.n; k++) {
        yy += txt_bloco_corta(TXT_BODY, nx->l.par[k], 196, 198, 206, xR, yy, wR, 36.0f, gAlpha, 0);
        yy += 22.0f;
      }
      if (empilhado) {
        GLuint q = qrUrl[0] ? qrTextura(qrUrl) : 0;
        if (q) {
          gfx_rect((GfxRect){xR, yy, AGL_QR, AGL_QR}, q, GFX_SNAP, 0, 0, 0, 0, 0, 0, 0, a);
          TxtLinha l = txt_linha_corta(TXT_CALLOUT, i18n("Abrir no celular"), 238, 240, 244, 255, wR - AGL_QR - 28);
          txt_desenhar_alpha(l, xR + AGL_QR + 28, yy + 24, a);
          if (host[0]) {
            l = txt_linha_corta(TXT_CAPTION, host, 150, 153, 162, 255, wR - AGL_QR - 28);
            txt_desenhar_alpha(l, xR + AGL_QR + 28, yy + 66, a);
          }
          yy += AGL_QR + 22;
        } else if (host[0] || nt->fonte[0]) {
          char leia[200];
          snprintf(leia, sizeof leia, i18n("Leia em %s"), host[0] ? host : nt->fonte);
          TxtLinha l = txt_linha_corta(TXT_CAPTION, leia, 150, 153, 162, 255, wR);
          txt_desenhar_alpha(l, xR, yy, a); yy += l.h + 22;
        }
      }
      notGateA = textogate_passo(&notGate, txt_pendentes - antes, SDL_GetTicks());
      // The scroll ceiling: the end of the text touches the foot of the column.
      { float total = yy + notRol - yTopo, cabe = yFim - yTopo;
        notRolMax = total > cabe ? total - cabe : 0.0f; }
    } else if (est == NTC_BUSCANDO || est == NTC_NADA) {
      int k;
      TxtLinha t = txt_linha_corta(TXT_CAPTION, i18n("Carregando a notícia…"), 150, 153, 162, 255, wR);
      txt_desenhar_alpha(t, xR, yy, a);
      yy += (float)t.h + 22.0f;
      for (k = 0; k < 7; k++) {
        GfxRect sk = { xR, yy + 40.0f * (float)k, wR * (k % 3 == 2 ? 0.64f : 0.94f), 20.0f };
        gfx_esqueleto(sk, 0.5f, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
      }
      notRolMax = 0.0f;
    } else {
      // THE FALLBACK: the sentence, and the LARGE QR right below it, in the text column: it is the only way left to read the article, so it takes the place of the text. With no URL that fits in the QR, "Leia em <veiculo>".
      GLuint q = qrUrl[0] ? qrTextura(qrUrl) : 0;
      yy += txt_bloco_corta(TXT_CALLOUT, i18n("Não deu para trazer o texto desta página."),
                            214, 216, 222, xR, yy, wR, 38.0f, a, 2);
      yy += 36.0f;
      if (q) {
        float lado = AGL_QR + 40.0f, xq = xR + lado + 32.0f, wq = wR - lado - 32.0f;
        float blocoH = lado;
        GfxRect rq = { xR, yy, lado, lado };
        TxtLinha t;
        gfx_rect(rq, q, GFX_SNAP, 0, 0.0f, 0.0f, 0.0f, 0, 0, 0, a);
        t = txt_linha_corta(TXT_HEADLINE, i18n("Abrir no celular"), 238, 240, 244, 255, wq);
        txt_desenhar_alpha(t, xq, yy + 20.0f, a);
        { float hb = txt_bloco_corta(TXT_CAPTION, i18n("Aponte a câmera do celular para ler a matéria completa."),
                                     150, 153, 162, xq, yy + 20.0f + (float)t.h + 10.0f, wq, 32.0f, a, 3);
          blocoH = fmaxf(blocoH, 20 + t.h + 10 + hb);
          if (host[0]) {
            TxtLinha hl = txt_linha_corta(TXT_CAPTION, host, 150, 153, 162, 255, wq);
            txt_desenhar_alpha(hl, xq, yy + 20.0f + (float)t.h + 10.0f + hb + 8.0f, a);
            blocoH = fmaxf(blocoH, 20 + t.h + 10 + hb + 8 + hl.h);
          } }
        yy += blocoH + 16;
      } else if (host[0] || nt->fonte[0]) {
        char leia[200];
        TxtLinha t;
        snprintf(leia, sizeof leia, i18n("Leia em %s"), host[0] ? host : nt->fonte);
        t = txt_linha_corta(TXT_CALLOUT, leia, 170, 174, 184, 255, wR);
        txt_desenhar_alpha(t, xR, yy, a);
        yy += t.h;
      }
      notRolMax = empilhado ? fmaxf(0, yy + notRol - yTopo - (yFim - yTopo)) : 0;
    } }
  gfx_sem_recorte();
  // THE SCROLL RAIL: only when there is something to scroll, thin and neutral, on the edge of the column: it says "there is more" with no gradient over the text.
  if (notRolMax > 1.0f) {
    float trilho = yFim - yTopo, fr = trilho / (trilho + notRolMax);
    GfxRect tr = { r.x + r.w - 30.0f, yTopo, 4.0f, trilho };
    GfxRect ba = { tr.x, yTopo + (trilho - trilho * fr) * (notRol / notRolMax), 4.0f, trilho * fr };
    // The radius is a FRACTION OF THE HEIGHT: 0.5 on a 4 x 700 rail made a lens tapering at the ends (rail gone, bar in two pieces). 2 px / h is the half-width: the 4 px capsule that was intended.
    if (ajustes_vidro()) gfx_vidro_chip(tr, 2.0f / tr.h, 0.55f, a);
    else gfx_cor(tr, 2.0f / tr.h, 1.0f, 1.0f, 1.0f, 0.14f * a);
    gfx_cor(ba, 2.0f / ba.h, 0.59f, 0.59f, 0.59f, a);
  }
}

static void desenhaContexto(float a) {
  const AgItem *it = agenda_lista(ctxItem);
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  if (!it) return;
  // POINTER (#99): the modal is a layer, so the list behind it no longer counts. The open news item (3) records nothing: the click is the OK, which does nothing there, and the wheel scrolls the text.
  if (ctxAberto) ponteiro_camada();
  // The veil went up from 0.62 to 0.74: with the modal open, "Agenda" and the rows behind still read as competing text at the edges of the panel (review of 29/09/2026). With glass, even more so: the panel lets the background through.
  gfx_cor(tela, 0.0f, 0.0f, 0.0f, 0.0f, (ajustes_vidro() ? 0.82f : 0.74f) * a);
  int telefone = agColunaUnica();
  float escalaAnt = gfx_escala();
  if (telefone) { escModal = 1; gfx_escala_sair(1); }
  if (ctxAberto == 3 || (ctxAberto == 0 && ctxUltimo == 3)) desenhaNoticia(it, a);
  else if (ctxAberto == 2 || (ctxAberto == 0 && ctxUltimo == 2)) desenhaManchetes(it, a);
  else desenhaModalSerie(it, a);
  if (telefone) { escModal = 0; gfx_escala_sair(escalaAnt); }
}

static void botaoAgenda(GfxRect r, const char *rotulo, int ativo, int foco,
                        int acento) {
  float ar, ag, ab;
  TxtLinha t;
  int c = ajustes_vidro() ? 230 : 220;
  ajustes_acento(&ar, &ag, &ab);
  if (ajustes_vidro()) {
    gfx_vidro_painel(r, 0.5f, ativo ? 0.58f : 0.36f, 1.0f);
    if (ativo) gfx_cor(r, 0.5f, ar, ag, ab, 0.17f);
    if (foco) gfx_vidro_foco(r, 0.5f, 1.0f, 1.0f);
  } else {
    gfx_cor(r, 0.5f, ativo ? ar : 0.09f, ativo ? ag : 0.095f,
            ativo ? ab : 0.11f, ativo ? 0.24f : 0.92f);
    if (foco) gfx_anel(r, 0.5f, 2.0f, ar, ag, ab, 0.92f);
  }
  if (acento || (ativo && !foco))
    t = txt_linha(TXT_HERO_SEC, rotulo,
                  (int)(ar * 255.0f + 0.5f), (int)(ag * 255.0f + 0.5f),
                  (int)(ab * 255.0f + 0.5f), 255);
  else
    t = txt_linha(TXT_HERO_SEC, rotulo, c, c, c, 255);
  if (agColunaUnica()) {
    int cr = acento || (ativo && !foco) ? (int)(ar * 255.0f + .5f) : c;
    int cg = acento || (ativo && !foco) ? (int)(ag * 255.0f + .5f) : c;
    int cb = acento || (ativo && !foco) ? (int)(ab * 255.0f + .5f) : c;
    float corpo = agTelefonePx(32);
    float w = txC1(TXT_G30M, 30, rotulo, cr, cg, cb, -1, 0, corpo, r.w - P(24), 1);
    txC1(TXT_G30M, 30, rotulo, cr, cg, cb, r.x + (r.w - w) * .5f,
         r.y + (r.h - hC1(TXT_G30M, 30, corpo, cr)) * .5f, corpo, r.w - P(24), 1);
    return;
  }
  txt_desenhar_alpha(t, r.x + (r.w - t.w) * 0.5f,
                     r.y + (r.h - t.h) * 0.5f, 1.0f);
}

static void seletorAgendaTelefone(float x, float xDir, float y) {
  float gap = P(agTelefonePx(12)), h = P(agTelefonePx(112));
  float w = fminf(P(agTelefonePx(180)), (xDir - x - gap) * .5f);
  GfxRect lista = {xDir - w * 2 - gap, y, w, h};
  GfxRect mes = {xDir - w, y, w, h};
  if (!ctxAberto) {
    ponteiro_alvo(lista.x, lista.y, lista.w, lista.h, ponteiroCab, NULL, AG_CAB_LISTA, 0);
    ponteiro_alvo(mes.x, mes.y, mes.w, mes.h, ponteiroCab, NULL, AG_CAB_MES, 0);
  }
  botaoAgenda(lista, i18n("Lista"), !vistaMes, focoCabecalho == AG_CAB_LISTA,
              !vistaMes && focoCabecalho != AG_CAB_LISTA);
  botaoAgenda(mes, i18n("Mês"), vistaMes, focoCabecalho == AG_CAB_MES,
              vistaMes && focoCabecalho != AG_CAB_MES);
}

static void desenhaBarraCalendario(float x, float xDir) {
  if (agColunaUnica()) {
    float h = P(agTelefonePx(112)), gap = P(agTelefonePx(12)), y;
    seletorAgendaTelefone(x, xDir, P(agTelefonePx(192)));
    if (vistaMes) {
      char rot[96], cru[96];
      float seta = P(agTelefonePx(112));
      y = P(agTelefonePx(320));
      GfxRect ant = {x, y, seta, h}, prox = {xDir - seta, y, seta, h};
      GfxRect centro = {x + seta + gap, y, xDir - x - 2 * (seta + gap), h};
      snprintf(cru, sizeof cru, "%s %d", i18n(agenda_mes_nome(calMes)), calAno);
      maiusc(rot, sizeof rot, cru);
      if (!ctxAberto) {
        ponteiro_alvo(ant.x, ant.y, ant.w, ant.h, ponteiroCab, NULL, AG_CAB_ANTERIOR, 0);
        ponteiro_alvo(centro.x, centro.y, centro.w, centro.h, ponteiroCab, NULL, AG_CAB_HOJE, 0);
        ponteiro_alvo(prox.x, prox.y, prox.w, prox.h, ponteiroCab, NULL, AG_CAB_PROXIMO, 0);
      }
      botaoAgenda(ant, "‹", focoCabecalho == AG_CAB_ANTERIOR, focoCabecalho == AG_CAB_ANTERIOR, 0);
      botaoAgenda(centro, rot, 1, focoCabecalho == AG_CAB_HOJE, 0);
      botaoAgenda(prox, "›", focoCabecalho == AG_CAB_PROXIMO, focoCabecalho == AG_CAB_PROXIMO, 0);
    }
    return;
  }
  const float u = agColunaUnica() ? P(1) : 1.0f;
  const float y = (AG_LISTA_Y - 46.0f) * u, h = 42.0f * u;
  int focandoMes = focoCabecalho == AG_CAB_HOJE;
  if (vistaMes) {
    char mes[96], mesBruto[96];
    GfxRect ant = { x, y, 46.0f * u, h };
    GfxRect centro = { x + 54.0f * u, y, 238.0f * u, h };
    GfxRect prox = { x + 300.0f * u, y, 46.0f * u, h };
    snprintf(mesBruto, sizeof mesBruto, "%s %d", i18n(agenda_mes_nome(calMes)), calAno);
    maiusc(mes, sizeof mes, mesBruto);
    if (!ctxAberto) {
      ponteiro_alvo(ant.x, ant.y, ant.w, ant.h, ponteiroCab, NULL, AG_CAB_ANTERIOR, 0);
      ponteiro_alvo(centro.x, centro.y, centro.w, centro.h, ponteiroCab, NULL, AG_CAB_HOJE, 0);
      ponteiro_alvo(prox.x, prox.y, prox.w, prox.h, ponteiroCab, NULL, AG_CAB_PROXIMO, 0);
    }
    botaoAgenda(ant, "‹", focoCabecalho == AG_CAB_ANTERIOR, focoCabecalho == AG_CAB_ANTERIOR, 0);
    botaoAgenda(centro, mes, 1, focandoMes, 0);
    botaoAgenda(prox, "›", focoCabecalho == AG_CAB_PROXIMO, focoCabecalho == AG_CAB_PROXIMO, 0);
  }
  { float w = 94.0f * u, gap = 8.0f * u;
    GfxRect lista = { xDir - w * 2.0f - gap, y, w, h };
    GfxRect mes = { xDir - w, y, w, h };
    if (!ctxAberto) {
      ponteiro_alvo(lista.x, lista.y, lista.w, lista.h, ponteiroCab, NULL, AG_CAB_LISTA, 0);
      ponteiro_alvo(mes.x, mes.y, mes.w, mes.h, ponteiroCab, NULL, AG_CAB_MES, 0);
    }
    botaoAgenda(lista, i18n("Lista"), !vistaMes, focoCabecalho == AG_CAB_LISTA,
                !vistaMes && focoCabecalho != AG_CAB_LISTA);
    botaoAgenda(mes, i18n("Mês"), vistaMes, focoCabecalho == AG_CAB_MES,
                vistaMes && focoCabecalho != AG_CAB_MES);
  }
}

static void desenhaDiaCalendario(GfxRect r, int dia, int mesmoMes,
                                 int hoje, int eventos, int selecionado) {
  float ar, ag, ab;
  int cor = mesmoMes ? 232 : 116;
  char num[8], qtd[16];
  TxtLinha t;
  ajustes_acento(&ar, &ag, &ab);
  if (ajustes_vidro()) {
    gfx_cor(r, 0.14f, 1, 1, 1, selecionado ? 0.12f : 0.035f);
    if (selecionado) gfx_vidro_foco(r, 0.14f, 1.0f, 1.0f);
  } else {
    gfx_cor(r, 0.14f, selecionado ? ar : 0.13f,
            selecionado ? ag : 0.14f, selecionado ? ab : 0.16f,
            selecionado ? 0.32f : 0.92f);
    if (selecionado) gfx_anel(r, 0.14f, 2.0f, ar, ag, ab, 0.9f);
  }
  snprintf(num, sizeof num, "%d", dia);
  if (agColunaUnica()) {
    float corpo = agTelefonePx(36);
    float nw = txC1(TXT_G30B, 30, num, cor, cor, cor, -1, 0, corpo, r.w - P(16), 1);
    txC1(TXT_G30B, 30, num,
         hoje ? (int)(ar * 255) : cor, hoje ? (int)(ag * 255) : cor,
         hoje ? (int)(ab * 255) : cor, r.x + (r.w - nw) * .5f, r.y + P(agTelefonePx(18)),
         corpo, r.w - P(16), 1);
    if (hoje) gfx_cor((GfxRect){r.x + r.w * .5f - P(4), r.y + r.h - P(agTelefonePx(22)), P(8), P(8)}, .5f, ar, ag, ab, 1);
    if (eventos > 0) {
      int vis = eventos > 3 ? 3 : eventos;
      for (int i = 0; i < vis; i++)
        gfx_cor((GfxRect){r.x + P(14 + i * 14), r.y + r.h - P(agTelefonePx(12)), P(8), P(8)}, .5f, ar, ag, ab, .9f);
      if (eventos > 3) {
        snprintf(qtd, sizeof qtd, "+%d", eventos - 3);
        float w = txC1(TXT_G20M, 20, qtd, 190, 190, 193, -1, 0, agTelefonePx(20), r.w - P(58), 1);
        txC1(TXT_G20M, 20, qtd, 190, 190, 193, r.x + r.w - w - P(8),
             r.y + r.h - P(agTelefonePx(32)), agTelefonePx(20), r.w - P(58), 1);
      }
    }
    return;
  }
  t = txt_linha(TXT_HERO_SEC, num,
                hoje ? (int)(ar * 255.0f) : cor,
                hoje ? (int)(ag * 255.0f) : cor,
                hoje ? (int)(ab * 255.0f) : cor, 255);
  txt_desenhar_alpha(t, r.x + 14.0f + (hoje ? 12.0f : 0.0f), r.y + 10.0f, 1.0f);
  if (hoje)
    gfx_cor((GfxRect){ r.x + 14.0f, r.y + 20.0f, 7.0f, 7.0f }, 0.5f, ar, ag, ab, 1.0f);
  if (eventos > 0) {
    int i, vis = eventos > 3 ? 3 : eventos;
    for (i = 0; i < vis; i++)
      gfx_cor((GfxRect){ r.x + 14.0f + i * 11.0f, r.y + r.h - 14.0f,
                         5.0f, 5.0f }, 0.5f, ar, ag, ab, 0.9f);
    if (eventos > 3) {
      snprintf(qtd, sizeof qtd, "+%d", eventos - 3);
      t = txt_linha(TXT_MINI, qtd, 190, 190, 193, 255);
      txt_desenhar_alpha(t, r.x + r.w - t.w - 10.0f, r.y + r.h - t.h - 7.0f, 1.0f);
    }
  }
}

static void desenhaEventoCalendario(GfxRect r, const AgItem *it, int foco) {
  char ep[220];
  TxtLinha t, subt;
  GfxRect cartaz;
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor(r, 0.16f, 1, 1, 1, foco ? 0.095f : 0.035f);
  if (foco) gfx_vidro_foco(r, 0.16f, 1.0f, 1.0f);
  const float u = agColunaUnica() ? P(1) : 1.0f;
  cartaz = (GfxRect){ r.x + 9.0f * u, r.y + 7.0f * u, 38.0f * u, r.h - 14.0f * u };
  if (it->poster[0] && !agColunaUnica()) {
    GLuint tex = tex_obter_larg(it->poster, 42);
    if (tex) {
      gfx_tex_aspect_atual = cartaz.w / cartaz.h;
      gfx_rect(cartaz, tex, GFX_CARD, 0, 0, 0, 12.0f / cartaz.h, 0, 0, 0, 1.0f);
      gfx_tex_aspect_atual = 0.0f;
    }
  }
  if (agColunaUnica()) {
    cartaz = (GfxRect){r.x + P(agTelefonePx(14)), r.y + P(agTelefonePx(14)),
                       P(agTelefonePx(76)), r.h - P(agTelefonePx(28))};
    if (it->poster[0]) {
      GLuint tex = tex_obter_larg(it->poster, cartaz.w);
      if (tex) {
        gfx_tex_aspect_atual = cartaz.w / cartaz.h;
        gfx_rect(cartaz, tex, GFX_CARD, 0, 0, 0, P(12) / cartaz.h, 0, 0, 0, 1);
        gfx_tex_aspect_atual = 0;
      }
    }
    txC1(TXT_TITULO3, 48, it->titulo[0] ? it->titulo : i18n("Série"),
         foco ? 250 : 224, foco ? 250 : 224, foco ? 250 : 224,
         r.x + P(agTelefonePx(112)), r.y + P(agTelefonePx(14)),
         agTelefonePx(40), r.w - P(agTelefonePx(132)), 1);
    linhaEpisodio(it, ep, sizeof ep);
    if (!ep[0]) snprintf(ep, sizeof ep, "%s", i18n("Próximo episódio"));
    txC1(TXT_G28R, 28, ep, (int)(ar * 220), (int)(ag * 220), (int)(ab * 220),
         r.x + P(agTelefonePx(112)), r.y + P(agTelefonePx(78)), agTelefonePx(32),
         r.w - P(agTelefonePx(132)), 1);
    return;
  }
  t = txt_linha_corta(TXT_HERO_SEC, it->titulo[0] ? it->titulo : i18n("Série"),
                      foco ? 250 : 224, foco ? 250 : 224, foco ? 250 : 224, 255,
                      r.w - 68.0f);
  txt_desenhar_alpha(t, r.x + 58.0f, r.y + 9.0f, 1.0f);
  linhaEpisodio(it, ep, sizeof ep);
  if (!ep[0]) snprintf(ep, sizeof ep, "%s", i18n("Próximo episódio"));
  subt = txt_linha_corta(TXT_CAPTION2, ep, (int)(ar * 220), (int)(ag * 220),
                         (int)(ab * 220), 255, r.w - 68.0f);
  txt_desenhar_alpha(subt, r.x + 58.0f, r.y + 12.0f + t.h, 1.0f);
}

typedef struct {
  float x, semanaY, gradeY, gradeW, celW, celH, espacX, espacY;
  GfxRect painel;
} AgMes;

static AgMes agMesMedir(void) {
  AgMes M;
  const float x = agX(), xDir = agFim();
  const float painelW = 366.0f, vao = 22.0f;
  const float semanaY = AG_LISTA_Y + 4.0f;
  const float gradeY = semanaY + 34.0f;
  const float base = listaBase() - 8.0f;
  float disponivel = xDir - x;
  float gradeW = disponivel - painelW - vao;
  float espacX = 8.0f, espacY = 8.0f;
  float celW = (gradeW - espacX * 6.0f) / 7.0f;
  float celH = (base - gradeY - espacY * 5.0f) / 6.0f;
  float painelX = x + gradeW + vao, painelH = base - semanaY;
  if (gradeW < 450.0f) { gradeW = disponivel * 0.68f; celW = (gradeW - espacX * 6.0f) / 7.0f; }
  if (celH < 44.0f) celH = 44.0f;
  M = (AgMes){x, semanaY, gradeY, gradeW, celW, celH, espacX, espacY,
              {painelX, semanaY, painelW, painelH}};
  if (agColunaUnica()) {
    M.semanaY = P(agTelefonePx(456)); M.gradeY = M.semanaY + P(agTelefonePx(46));
    M.gradeW = disponivel; M.espacX = M.espacY = P(8);
    M.celW = (M.gradeW - M.espacX * 6) / 7; M.celH = P(agTelefonePx(128));
    float y = M.gradeY + M.celH * 6 + M.espacY * 5 + P(24);
    int qtd = eventosDoDia(NULL, 0);
    float docH = P(agTelefonePx(144)) + fmaxf(P(agTelefonePx(156)), qtd * P(agTelefonePx(156))) + P(20);
    M.painel = (GfxRect){x, y, disponivel, docH};
  }
  return M;
}

static GfxRect agMesEventos(const AgMes *M) {
  if (agColunaUnica()) {
    float topo = P(agTelefonePx(144));
    return (GfxRect){M->painel.x, M->painel.y + topo, M->painel.w, M->painel.h - topo - P(20)};
  }
  float u = agColunaUnica() ? P(1) : 1.0f;
  return (GfxRect){M->painel.x, M->painel.y + 104 * u, M->painel.w, M->painel.h - 114 * u};
}

static void desenhaCalendarioMensal(void) {
  AgMes M = agMesMedir();
#ifdef NV_TOUCH_UI
  GfxRect corpo = {M.x, M.semanaY, M.gradeW, NV_TELA_H - P(44) - M.semanaY};
  if (agColunaUnica()) {
    float max = M.painel.y + M.painel.h - corpo.y - corpo.h;
    if (!toquerol_livre(&toqueCalendario)) {
      if (!calPainel) {
        float topoDia = M.gradeY + (calCelula / 7) * (M.celH + M.espacY);
        if (topoDia - toqueCalOffset < corpo.y) toqueCalOffset = topoDia - corpo.y;
        if (topoDia + M.celH - toqueCalOffset > corpo.y + corpo.h)
          toqueCalOffset = topoDia + M.celH - corpo.y - corpo.h;
      } else {
        float topoEp = agMesEventos(&M).y + calEvento * P(agTelefonePx(156));
        if (topoEp - toqueCalOffset < corpo.y) toqueCalOffset = topoEp - corpo.y;
        if (topoEp + P(agTelefonePx(142)) - toqueCalOffset > corpo.y + corpo.h)
          toqueCalOffset = topoEp + P(agTelefonePx(142)) - corpo.y - corpo.h;
      }
    }
    if (toqueCalOffset > max) toqueCalOffset = max;
    if (toqueCalOffset < 0) toqueCalOffset = 0;
    toquerol_vincular(&toqueCalendario, corpo, gfx_escala(), 0, max, 1, &toqueCalOffset);
    ponteiro_rolagem(toqueAgendaRolar);
    M.semanaY -= toqueCalOffset; M.gradeY -= toqueCalOffset; M.painel.y -= toqueCalOffset;
    gfx_recorte(corpo.x, corpo.y, corpo.w, corpo.h);
  }
#endif
  const float x = M.x, semanaY = M.semanaY, gradeY = M.gradeY;
  const float celW = M.celW, celH = M.celH, espacX = M.espacX, espacY = M.espacY;
  const float u = agColunaUnica() ? P(1) : 1.0f;
  char datas[42][12], selecionada[12], rot[112], tmp[96];
  int cont[42] = { 0 }, total[AG_MAX], nTotal, i, c, linha;
  static const int DIAS[] = { 0,1,2,3,4,5,6 };
  float ar, ag, ab;
  GfxRect painel = M.painel;
  const char *h = agenda_hoje();
  ajustes_acento(&ar, &ag, &ab);
  dataSelecionada(selecionada, sizeof selecionada);
  for (c = 0; c < 42; c++) {
    char primeiro[12];
    int semana, dia, ano = calAno, mes = calMes;
    dataIso(calAno, calMes, 1, primeiro, sizeof primeiro);
    semana = agenda_semana(primeiro);
    if (semana < 0) semana = 0;
    dia = c - semana + 1;
    if (dia < 1) {
      if (--mes < 1) { mes = 12; --ano; }
      dia += diasNoMes(ano, mes);
    } else if (dia > diasNoMes(ano, mes)) {
      dia -= diasNoMes(ano, mes);
      if (++mes > 12) { mes = 1; ++ano; }
    }
    dataIso(ano, mes, dia, datas[c], sizeof datas[c]);
  }
  for (i = 0; i < agenda_n(); i++) {
    const AgItem *it = agenda_lista(i);
    if (!temData(it)) continue;
    for (c = 0; c < 42; c++)
      if (!strcmp(it->dataProx, datas[c])) { ++cont[c]; break; }
  }

  // The month is navigable with arrows at the top; the columns follow the local calendar (Sunday to Saturday), and the adjacent dates stay visible as context.
  for (c = 0; c < 7; c++) {
    char sem[24];
    maiusc(sem, sizeof sem, i18n(agenda_semana_nome(DIAS[c])));
    if (agColunaUnica())
      txC1(TXT_G28B, 28, sem, 135, 138, 146, x + c * (celW + espacX) + P(8),
           semanaY, agTelefonePx(28), celW - P(16), 1);
    else kicker(sem, 135, 138, 146, x + c * (celW + espacX) + 12.0f, semanaY, 1.0f);
  }
  for (c = 0; c < 42; c++) {
    int linha = c / 7, coluna = c % 7;
    int dia = agenda_dia(datas[c]);
    int mesmoMes = agenda_mes(datas[c]) == calMes && agenda_ano(datas[c]) == calAno;
    int hoje = !strcmp(datas[c], h);
    GfxRect cel = { x + coluna * (celW + espacX),
                    gradeY + linha * (celH + espacY), celW, celH };
    // ONLY the days OF THE MONTH: a neighbouring day would change the month under the cursor.
    if (mesmoMes && !ctxAberto) {
#ifdef NV_TOUCH_UI
      if (agColunaUnica()) ponteiro_alvo_faixa(cel.x, cel.y, cel.w, cel.h, corpo.y, corpo.y + corpo.h, ponteiroDia, NULL, c, 0);
      else
#endif
        ponteiro_alvo(cel.x, cel.y, cel.w, cel.h, ponteiroDia, NULL, c, 0);
    }
    desenhaDiaCalendario(cel, dia, mesmoMes, hoje, cont[c], c == calCelula && !calPainel);
  }

  // The detail column makes the calendar's dots actionable: entering it and choosing a series opens the same action panel as the timeline.
  gfx_rect((GfxRect){ painel.x - 9.0f, painel.y - 7.0f, painel.w + 18.0f,
                      painel.h + 24.0f }, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f,
           0, 0, 0, 0.42f);
  if (ajustes_vidro()) gfx_vidro_folha(painel, 28.0f / painel.h, 1.0f);
  else gfx_cor(painel, 28.0f / painel.h, .065f, .07f, .082f, .96f);
  snprintf(rot, sizeof rot, "%d %s %d", calDia,
           idioma_mes_data(calMes, agenda_mes_nome(calMes)), calAno);
  if (agColunaUnica())
    txC1(TXT_TITULO3, 48, rot, 246, 247, 250, painel.x + P(22), painel.y + P(agTelefonePx(18)),
         agTelefonePx(40), painel.w - P(44), 1);
  else { TxtLinha titulo = txt_linha_corta(TXT_HERO_SEC, rot, 246, 247, 250, 255,
                                       painel.w - 44.0f);
    txt_desenhar_alpha(titulo, painel.x + 22.0f, painel.y + 18.0f, 1.0f); }
  nTotal = eventosDoDia(total, AG_MAX);
  snprintf(tmp, sizeof tmp, i18n(nTotal == 1 ? "%d episódio" : "%d episódios"), nTotal);
  if (agColunaUnica())
    txC1(TXT_G28R, 28, tmp, 150, 153, 162, painel.x + P(22), painel.y + P(agTelefonePx(84)),
         agTelefonePx(28), painel.w - P(44), 1);
  else { TxtLinha sub = txt_linha_corta(TXT_CAPTION2, tmp, 150, 153, 162, 255,
                                    painel.w - 44.0f);
    txt_desenhar_alpha(sub, painel.x + 22.0f, painel.y + 66.0f, 1.0f); }
  if (nTotal == 0) {
#ifdef NV_TOUCH_UI
    if (agColunaUnica()) gfx_sem_recorte();
#endif
    return;
  }
  { GfxRect eventos = agMesEventos(&M);
    float y = eventos.y;
    float passo = 78.0f * u;
    int maxLinhas = (int)(eventos.h / passo);
    int inicio = calEvento - maxLinhas / 2;
    if (maxLinhas < 1) maxLinhas = 1;
    if (calIniFixo >= 0 && calPainel && calEvento >= calIniFixo && calEvento < calIniFixo + maxLinhas)
      inicio = calIniFixo;
    else calIniFixo = -1;
    if (inicio < 0) inicio = 0;
    if (inicio > nTotal - maxLinhas) inicio = nTotal - maxLinhas;
    if (inicio < 0) inicio = 0;
#ifdef NV_TOUCH_UI
    if (agColunaUnica()) {
      inicio = 0; maxLinhas = nTotal; passo = P(agTelefonePx(156));
    }
#endif
    for (linha = inicio; linha < nTotal && linha < inicio + maxLinhas; linha++, y += passo) {
      GfxRect r = { painel.x + 12.0f * u, y, painel.w - 24.0f * u, 70.0f * u };
      if (agColunaUnica()) r.h = P(agTelefonePx(142));
      int emFoco = calPainel && linha == calEvento;
#ifdef NV_TOUCH_UI
      if (agColunaUnica()) {
        if (r.y + r.h <= corpo.y || r.y >= corpo.y + corpo.h) continue;
        if (!ctxAberto) ponteiro_alvo_faixa(r.x, r.y, r.w, r.h, corpo.y, corpo.y + corpo.h,
                                          ponteiroEvento, NULL, linha, inicio);
      } else
#endif
      {
        if (r.y + r.h > painel.y + painel.h - 4.0f) break;
        if (!ctxAberto) ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroEvento, NULL, linha, inicio);
      }
      desenhaEventoCalendario(r, agenda_lista(total[linha]), emFoco);
    }
#ifdef NV_TOUCH_UI
    if (agColunaUnica()) gfx_sem_recorte();
#endif
  }
}

static void desenharNaEscala(Uint32 agora) {
  AgC1 L = c1();
  int n = agenda_n();
  relogio = agora;

  // The small TITLE in the corner (C1, as in Settings A3): 40/700. On the Dinamica it lives in the pill of the bar.
  if (!menu_pilula_titulo())
    txC1(agColunaUnica() ? TXT_TITULO2 : TXT_ILHA_TITULO,
         agColunaUnica() ? 57 : 40, i18n("Agenda"), AG_INK, L.x0, P(agColunaUnica() ? 44 : 56),
         agColunaUnica() ? agTelefonePx(52) : 40.0f,
         agColunaUnica() ? L.pnW : L.artW, 1.0f);

  // MONTH: the usual grid (the same layout and the same navigation as before), with the count and the source warning under the title. See the C1 report: the grid did not fit inside the island without redoing the month navigation.
  if (vistaMes) {
    float x = agX(), xDir = agFim(), yc = P(agColunaUnica() ? agTelefonePx(124) : 110);
    char sub[200];
    const char *aviso = avisoFonte();
    int i, comData = 0;
    for (i = 0; i < n; i++) if (temData(agenda_lista(i))) comData++;
    if (n == 0)
      snprintf(sub, sizeof sub, "%s", i18n("Salve uma série ou comece a assistir para ela aparecer aqui"));
    else
      snprintf(sub, sizeof sub, i18n(comData == 1 ? "%d série com data confirmada · %d acompanhadas"
                                                  : "%d séries com data confirmada · %d acompanhadas"),
               comData, n);
    txC1(agColunaUnica() ? TXT_G28R : TXT_AJ_ESTADO, agColunaUnica() ? 28 : 18,
         sub, AG_INK2, x, yc, agColunaUnica() ? agTelefonePx(28) : 20.0f, xDir - x, 1.0f);
    if (aviso)
      txC1(TXT_ILHA_HORA, 15, aviso, 214, 178, 110, x,
           yc + P(agColunaUnica() ? agTelefonePx(40) : 30),
           agColunaUnica() ? agTelefonePx(20) : 16.0f, xDir - x, 1.0f);
    desenhaBarraCalendario(x, xDir);
    if (n > 0) desenhaCalendarioMensal();
    if (ctxA > 0.01f) desenhaContexto(ctxA);
    return;
  }

  ilhaC1((GfxRect){ L.pnX, L.pnY, L.pnW, L.pnH });
  cabecalhoIlha(&L);

  // EMPTY STATE: the large dimmed bell in place of the art, and the usual sentence (in the island header). The screen says what it is about before you read it.
  if (n == 0) {
    if (agColunaUnica()) return;
    GfxRect art = { L.x0, L.artY, L.artW, L.artH };
    float lado = L.artH * 0.42f;
    gfx_cor(art, P(24) / art.h, 1, 1, 1, ajustes_vidro() ? 0.05f : 0.04f);
    agendaui_despertador((GfxRect){ art.x + (art.w - lado) * 0.5f, art.y + (art.h - lado) * 0.5f,
                                    lado, lado }, 0, 0.30f, 0.30f, 0.30f, 0.55f, agora, 0);
    blocoC1(TXT_AJ_ESTADO, 18,
            i18n("Salve uma série ou comece a assistir para ela aparecer aqui"),
            L.x0, L.infoY, 21.0f, L.artW, 30.0f, 3, AG_INK2, 1.0f);
    return;
  }

  if (!agColunaUnica()) desenhaEsquerda(&L, 1.0f);
  desenhaLista(&L);
  if (ctxA > 0.01f) desenhaContexto(ctxA);
}

// The public drawing binds the scale (120% floor) and the layout measures by the virtual screen: the same module that measures is the one that binds, as escala.h requires.
void agendaui_desenhar(Uint32 agora) {
  agInterfaceAtualizar();
#ifdef NV_TOUCH_UI
  toqueAgenda.offset = toqueNoticia.offset = toqueCalendario.offset = toqueManchetes.offset = toqueModal.offset = NULL;
#endif
  AG_ESC_INI();
  desenharNaEscala(agora);
  AG_ESC_FIM();
}


// --- THE AGENDA LIST IN THE SOCIAL PANEL ---------------------------------------
//
// The Agenda tab of the panel draws EXACTLY the pieces of this screen's C1 list (the row, the group header, the thread and the point), through these entries, so that the two are equal by construction. The panel measures in 1920x1080 pixels, so the scale is 1. `lsX`/`lsW` are the left and the width of the list.
static AgC1 lPainel(float lsX, float lsW, float clipY, float clipH) {
  AgC1 L;
  memset(&L, 0, sizeof L);
  L.lsX = lsX; L.lsW = lsW; L.lsY = clipY; L.lsH = clipH;
  return L;
}
float agendaui_painel_linha_h(void)  { return AG_ROW_H + AG_GAP; }
float agendaui_painel_grupo_h(void)  { return AG_GRP_H + AG_GAP; }
int   agendaui_painel_grupo_de(const AgItem *it) { return grupoDe(it); }
void agendaui_painel_grupo(float lsX, float lsW, int g, float y) {
  AgC1 L = lPainel(lsX, lsW, 0, 0);
  escForcada = 1.0f;
  grupoC1(&L, g, 0, y);
  escForcada = 0.0f;
}
void agendaui_painel_linha(float lsX, float lsW, const AgItem *it, float y, float f) {
  AgC1 L = lPainel(lsX, lsW, 0, 0);
  escForcada = 1.0f;
  linhaC1(&L, it, y, f);
  pontoC1(lsX + 18.0f, y + AG_ROW_H * 0.5f, f);
  escForcada = 0.0f;
}
void agendaui_painel_fio(float lsX, float clipY, float clipH, float y0, float y1) {
  AgC1 L = lPainel(lsX, 0, clipY, clipH);
  escForcada = 1.0f;
  fioC1(&L, y0, y1);
  escForcada = 0.0f;
}

