// Title detail screen.
//
// The transition is the point: on the Apple TV the card does NOT vanish to make room for a new
// screen. It grows until it becomes the detail's hero, and the rest comes in afterwards. That is
// why detail_abrir receives the card's real source rectangle on screen, and not just the title:
// this rect is what gives continuity to the movement.
#ifndef NV_DETAIL_H
#define NV_DETAIL_H
#include <stddef.h>
#include <SDL2/SDL.h>
#include "home.h"

void detail_abrir(const HomeItem *item);
// Opens a person's FILMOGRAPHY on top of the page already open (the same panel as OK on a cast
// member's face). For Spotlight: the person found in a title's cast opens that title's page and
// their panel on the same key. With no page open it does nothing; Voltar closes the panel and
// leaves the title's page.
void detail_mostrar_pessoa(long tmdb, const char *nome, const char *foto);
int  detail_aberto(void);
const char *detail_transicao(void);   // "sobe", "desce" ou "-" ([quadro])
// Ano solto do campo `meta` ("2025 · 1 h 54 min" -> "2025" e "1 h 54 min").
void partirMeta(const char *meta, char *ano, size_t na, char *resto, size_t nr);
// Closes the page through the same animated exit as Voltar (Spotlight: a collection or a catalogue
// chosen with the page open would open BEHIND it).
void detail_fechar(void);
// Closes without the exit spring (the player left to the home: ilha_minimizar).
void detail_fechar_seco(void);
int  detail_relogio_oculto(void);  // 1 on the title carousel (card with neighbours), not yet stretched: the clock island disappears
int  detail_pediu_social(void);   // always 0 since #407 (UP at the top does not open Salvos/Avisos; BLUE/CH+ does)
int  detail_pediu_menu(void);   // 1 once: LEFT at the edge asked for the side menu (the page does NOT close; Voltar is what exits)
// app.c, every frame: 1 while the side bar is open ABOVE the page. The background trailer stays
// muted (without closing) and gets its sound back afterwards.
void detail_sob_menu(int sim);
int  detail_sob_menu_ativo(void);
// 0..1 of how much the detail took over the screen; the home uses it to lower the rows.
float detail_progresso(void);        // 1 while the screen exists, including while it is leaving
// 1 when the card already covers the whole screen and drawing the home underneath is wasted
// work. Measured: the home costs the full-screen hero plus ~20 cards, and without this cut the
// detail page ran at 20 fps.
int  detail_cobre_tela(void);
// 1 when the card has already stopped in place and is not stretched: in that state the home
// behind only shows through the frame.
int  detail_assentado(void);

// Which catalogue title is on stage, and the requests the screen does not resolve on its own:
// play and mark on the list. The detail does not call the player or the library directly:
// whoever knows the other screens is the router.
int  detail_indice(void);
// Copies this page's selected art only to the same title/type. It does not hand over a catalogue
// pointer or texture; 0 if the page left, changed owner or the URL does not fit. `poster`
// optional indicates the portrait reservation.
int  detail_arte_titulo(const CatItem *titulo, char *saida, size_t tam, int *poster);
// Season and episode in focus (1 = there is an episode; 0 = title with no episodes).
int  detail_ep_foco(int *temporada, int *episodio);
int  detail_pediu_reproduzir(void);   // consome o pedido
void detail_pedir_reproduzir(void);   // arma o pedido (OK no card de retomada)
// Casa (2026-12-11): plays the trailer full screen as soon as a source answers (up to 12 s),
// for the "Trailer" button of the Discover page.
void detail_pedir_trailer(void);

// Index of the title the screen asked to OPEN in place of the current one, or -1. It consumes the
// request. It is born from two places: a credit in an actor's filmography and an item in the
// "Mais como este" tab; both carry an IMDb id, and whoever can turn that into an index is the
// catalogue. Whoever SWITCHES title is the router in app.c, not this screen: reopening itself in
// the middle of its own drawing is the kind of thing that breaks silently.
int  detail_pediu_abrir(void);
// Call BEFORE opening another title with the page open: it stores the current one so that Voltar
// returns to it instead of closing the page.
void detail_volta_notar(int novo);

// The eye button: marks the title as ASSISTIDO. It is not the same as detail_pediu_marcar, which
// is "add to the list": the eye used to fall into the same `else` as the sources button and never
// marked anything.
int  detail_pediu_assistido(void);
int  detail_pediu_amigos(char *imdb, size_t tam); // OK on the friends' island: the title's imdb, once
int  detail_pediu_marcar(void);       // botao "+"
int  detail_pediu_fontes_ep(int *temporada, int *episodio);
int  detail_pediu_fontes(void);       // OK segurado, ou o botao "..."
// The episode locked together with the sources request (tap on the card with "Escolher a fonte ao
// reproduzir", or "Fontes deste episodio" in the menu). The sheet steals the row's focus: reading
// detail_ep_foco afterwards pointed at the episode in progress, not the chosen one (#513).
// 0 = the title's sheet.
int  detail_pediu_fontes_ep(int *temporada, int *episodio);
int  detail_pediu_explorar(void);     // circular "Explorar": open the burrow (explorar.h) on this title, once
// Secondary button "Reproduzir desde o inicio", which only exists when there is progress. Today it
// also sets `detail_pediu_reproduzir`, because the router does not yet know how to open the player
// ignoring the saved point.
int  detail_pediu_do_inicio(void);
// --- Title page (below the fold) -------------------------------------
// EVERYTHING from here down was measured in the LOGGED-IN web app, at 1920x1080, on the series
// "Silo" (getBoundingClientRect / getComputedStyle), on 2026-08-31. The numbers do not come from
// the CSS: the sheet declares `clamp(440px, 29vw, 540px)` for the episode card and what the screen
// draws is 640, so reading the sheet is off by 100px.
//
// They live here and not in layout.h because layout.h is being changed by other agents in this
// same session.
//
// The model is the web's: ONE scrollable document 2144px tall, of which the screen shows 1080. The
// hero occupies 0..1080 and SCROLLS along with it: there is no fixed header, nor a logo centred at
// the top (that belonged to the Apple TV app). The sections sit at ABSOLUTE document coordinates,
// and scrolling is just subtracting scrollY.
// Settings > Appearance > Row spacing (ajustes_det_espaco, mockup margem.html): Compact 80 / Normal 96
// (the usual one) / Comfortable 120 of side margin; the gaps between rows (+-16), between cards (+-8)
// and from the title to the row (+-6) move together. Card sizes do not change.
int ajustes_det_espaco(void);
#define NV_DETP_ESP  ((float)(ajustes_det_espaco() - 1))   // -1, 0, +1
#define NV_DETP_X    (ajustes_det_espaco() == 0 ? 80.0f : ajustes_det_espaco() == 2 ? 120.0f : 96.0f)
// End of the scrollable document. It is NOT where the cast ends (2024): it is the scrollable height
// the web has, because below the cast it still builds the comments and production-company sections,
// which this port does not have.
//
// The number comes from the measurement, not from arithmetic: with the cast focused, the web stops at
// scrollTop 1393, and for the top of the group (1749) to land at 33% of the screen (356) the document
// must be at least 1393 + 1080 = 2473. With the 2144 from the "cast + padding" arithmetic, scrolling
// hit the ceiling at 1064 and the cast row stayed at y=693 instead of y=364: half a screen out of
// place, and that is how it showed up in the first capture on the device.
#define NV_DETP_FIM         2473.0f
// Web scroll rule, found in the source and checked with four measurements: the top of the FOCUSED
// GROUP goes to 33% of the usable height (40% in the tabs). Constants DETAIL_ROW_FOCUS_TARGET /
// DETAIL_TAB_FOCUS_TARGET of metaDetailsScreen.js. Checked: seasons -> scrollTop 724, episodes -> 838,
// tabs -> 1248, cast -> 1393. All four match to the pixel.
#define NV_DETP_ALVO_FILEIRA  0.33f
#define NV_DETP_ALVO_ABAS     0.40f
// Gap between items of a meta line. The flex declares 24 and what is measured is 38 (edge to edge) in
// all SIX occurrences: genre->dot, dot->year, year->IMDb, badge->duration, duration->country,
// country->language. Measured, not read.
#define NV_DETP_SEP           38.0f

// Topo de cada GRUPO focavel, em coordenada de documento.
#define NV_DETP_G_TEMP      (1080.0f + 16.0f * NV_DETP_ESP)
#define NV_DETP_G_EP        (1194.0f + 32.0f * NV_DETP_ESP)
#define NV_DETP_G_ABAS      (1680.0f + 48.0f * NV_DETP_ESP)
#define NV_DETP_G_ELENCO    (1749.0f + 64.0f * NV_DETP_ESP)

// Season tabs: 269x80 at x=96, step 321 (gap 52), radius 40, font 32/500. The width comes from the
// text plus padding and is not constant: "Especiais" measures 219.
#define NV_DETP_TEMP_Y      (1160.0f + 16.0f * NV_DETP_ESP)
#define NV_DETP_TEMP_H        60.0f   // Compact season selector
#define NV_DETP_TEMP_PADX     26.0f
#define NV_DETP_TEMP_GAP     (20.0f + 8.0f * NV_DETP_ESP)
// Base of the season summary ("12 episódios · 5 assistidos") to the TOP of the pills. The slack lives
// in the space of the "Temporadas" header that was removed: the group starts at NV_DETP_G_TEMP (1080)
// and the pill only at 1160, so there are 80 px free and a line of 23 fits with 20 above and 22 below.
// Less than this and the line sticks to the pill and reads as part of it.
#define NV_DETP_TEMP_RESUMO_DY 22.0f

// Episode: card 640x422 at x=96, step 726, radius 32. The structural difference with the previous port
// (which came from the Apple TV app) is that the TEXT STAYS INSIDE the thumbnail, over a vertical
// gradient, and not below it.
#define NV_DETP_EP_Y        (1286.0f + 32.0f * NV_DETP_ESP)
// THE CARD MEASURES WERE REDONE ON THE DEVICE (TCL, 1920x1080, series "Furious", 2026-09-01), because
// the web ones were wrong in almost everything: the step was 726 against the 671 measured (the card
// ended with 86px of gap instead of 31), and the text block came 30px above its place, stuck to the
// middle of the thumbnail.
//
// Reference read: focused card with a 4px ring at x=94..737 and y=245..662, that is box 96..735 x
// 247..660, 640x414. The next card starts at x=767.
#define NV_DETP_EP_W         640.0f
#define NV_DETP_EP_H         414.0f   // a caixa E a miniatura: o texto fica dentro
// MARGIN between the cards of the row (#205, owner: "give a margin between the episode lists"): the
// step is the card PLUS this gap. Entering the step and not the card keeps the measured box intact
// and makes the gap follow the scale of the three sizes of Moderna (and it also applies to the Apple
// layout, with fixed cards).
#define NV_DETP_EP_GAP       (48.0f + 8.0f * NV_DETP_ESP)
#define NV_DETP_EP_PASSO     (NV_DETP_EP_W + NV_DETP_EP_GAP)
// Apple TV style FOCUS PLATE (#205): a light translucent grey plate behind the whole card, which is
// born with the focus spring (alpha up to ~14% white) and grows 3% from the centre. OUTSIDE the
// card's measures: it takes room in the row.
#define NV_DETP_EP_PLACA_PAD 18.0f    // the plate breathes beyond the card box
#define NV_DETP_EPM_PLACA_PAD 26.0f   // Moderna: a placa desce alem do card (respiro de baixo)
#define NV_DETP_EP_PLACA_A   0.14f    // teto do branco translucido (12%~16%)
#define NV_DETP_EP_THUMB_H   414.0f
#define NV_DETP_EP_RAIO       32.0f
#define NV_DETP_EP_PAD        32.0f   // text margin inside the thumbnail
#define NV_DETP_EP_TEXTO_W   576.0f
// "EPISÓDIO n" badge: box 152x43 at (32,155) inside the card, text ink at 147..266, which leaves 19
// of slack on the left. Measured on card 1 of "Furious".
#define NV_DETP_EP_SELO_Y    124.0f
#define NV_DETP_EP_SELO_H     38.0f
#define NV_DETP_EP_SELO_PADX  18.0f
// Gap between the episode-number badge and the "not yet aired" badge, when it exists. 12 is the same
// distance that separates the clock from the duration in the card footer (8) plus half the slack of
// a badge: below that the two fills read as one piece at 3 metres, and above it the pair detaches
// from the corner.
#define NV_DETP_EP_SELO_GAP   12.0f
// The three offsets below are the TOP OF THE LINE'S BOX, not the top of the ink: the measured ink
// (title cap height at +221, synopsis at +274, footer at +349) sits a few pixels below the top of the
// box that SDL_ttf returns, and the discount is the difference between the ascender and the Inter cap
// height in the body of each line.
#define NV_DETP_EP_TIT_Y     174.0f   // title separated from the badge
#define NV_DETP_EP_SIN_Y     224.0f   // three lines before the footer
#define NV_DETP_EP_LD_SIN     ((float)NV_LD_CAPTION)   // entrelinha do TXT_CAPTION (22)
#define NV_DETP_EP_META_Y    344.0f   // relogio + duracao + data, tinta em +349
#define NV_DETP_EP_ICONE      28.0f
#define NV_DETP_EP_BARRA_Y   390.0f   // barra 576x8, raio 999
#define NV_DETP_EP_BARRA_H     8.0f
// Modern variant C: unchanged 16:9 image, then title/ratings, runtime/date,
// and five synopsis lines. Card sizes scale the image; text keeps its scale.
#define NV_DETP_EPM_THUMB_H  360.0f   // of the Medium size: the base of the scale
// "EPISODIO n" badge: its BASE at the same height as the base of the "Assistido" badge (owner, #205:
// "the episode base at the same height as the watched"). The "Assistido" badge is fixed at the corner
// of the thumbnail (NV_DETP_EP_VISTO_*), so the number badge drops 2 px so that both bases fall
// together. It does not scale with the card size, otherwise the base would move along with the
// thumbnail and not with the "Assistido" badge.
#define NV_DETP_EPM_SELO_Y    26.0f   // 26+38 = 18+46: bases alinhadas
#define NV_DETP_EPM_META_DY   62.0f   // below the image: runtime and air date
#define NV_DETP_EPM_BARRA_DY  24.0f   // from the base of the thumbnail to the progress bar
#define NV_DETP_EPM_TIT_DY    16.0f   // base of the thumbnail to the top of the title
#define NV_DETP_EPM_TEXTO_X   24.0f   // panel horizontal padding
#define NV_DETP_EPM_SIN_DY   104.0f   // below title and metadata rows
#define NV_DETP_EPM_SIN_LINHAS 5
// "Assistido" badge: check disc at the top-right corner of the thumbnail. Measured on the usual card;
// fixed across the three sizes (it does not scale), because it is the one that anchors the base of
// the number badge.
#define NV_DETP_EP_VISTO_Y    18.0f
#define NV_DETP_EP_VISTO_H    46.0f
#define NV_DETP_EP_STATUS     48.0f   // circulo tracejado de "nao assistido"
// Focus ring. The web uses 2px on the episode thumbnail and 4px on the hero buttons; here it is 4 on
// both, because the sheet declares CSS pixels and this screen runs at a scale factor of ~1.6 over the
// `clamp`s. So the episode's 2px ring comes out close to 3 real px, and 4 is the whole value closest
// to it that does not vanish on the TV.
#define NV_DETP_ANEL           4.0f

// Tabs "Criador e elenco | Avaliacoes | Mais como este | Trailer": font 32/500, selected in white, the
// others #808080; the "|" divider is 32/700 #808080, with 20 of gap on each side.
#define NV_DETP_ABA_Y       (1758.0f + 48.0f * NV_DETP_ESP)
#define NV_DETP_ABA_H         51.0f
#define NV_DETP_ABA_SEP       20.0f

// Cast: card 220 wide, step 270; avatar 140x140 LEFT-ALIGNED to the card (not centred); name 26/500
// rgb(179,179,179) and role 21/400 rgb(128,128,128) below.
#define NV_DETP_EL_Y        (1817.0f + 64.0f * NV_DETP_ESP)
#define NV_DETP_EL_W         220.0f
#define NV_DETP_EL_PASSO     (270.0f + 8.0f * NV_DETP_ESP)
#define NV_DETP_EL_AVATAR    140.0f
#define NV_DETP_EL_NOME_DY    10.0f   // avatar base -> name top
#define NV_DETP_EL_PAPEL_DY   43.0f   // name top -> role top
// Height of one line of text on the cast card (name or role), and the gap MEASURED between the cast's
// base and the top of the Trakt wordmark in the reference capture (~105 px at 1920). They exist so
// the stacking of the comments section on the SERIES does not have to guess where the cast ends:
// using NV_DETF_EL_ALT, which is the cast height of the MOVIE, put the section ABOVE the avatars.
#define NV_DETP_EL_LINHA      34.0f
#define NV_DETP_EL_GAP_TRAKT 105.0f

// Meta stack badges of the HERO, measured in the same session.
#define NV_DETW_IMDB_W       109.0f   // logo 60x60 + folga + nota 20.7/400
#define NV_DETW_IMDB_H        60.0f
#define NV_DETW_SELO_H        45.0f   // .detail-meta-badge, raio 8, borda 1px
#define NV_DETW_SELO_PADX     10.0f
// Botao secundario "Reproduzir desde o inicio": 345x96, raio 64, fundo #222,
// texto branco; focado vira #f5f5f5 com texto #111 e o anel de 4px.
#define NV_DETW_BTN2_PADX     28.0f   // 34 per the web measure; 28 follows the 72 pill

// --- HERO BLOCK, MEASURED ON THE DEVICE -------------------------------------
//
// Everything with the prefix NV_DETW2_ was measured PIXEL BY PIXEL in captures of the reference app
// running on the TCL at 1920x1080 (adb exec-out screencap), on a SERIES ("Lioness") and a FILM ("Ma"),
// on 2026-09-01. The two captures were read by a PNG decoder of our own, not by eye.
//
// WHY A SECOND SET, and not fixing NV_DETW_*: those came from the WEB app (getBoundingClientRect over
// .series-detail-shell). The web and the TV are two different apps and diverge in almost everything
// here: the column starts at 96 and not 72, the primary button measures 94 tall and not 96, the focus
// is SCALE and not a ring, and the IMDb badge is 60x30 and not 109x60. Where the two disagree, the
// device wins, which is what is actually seen. The NV_DETW_* stay alive because other parts of the
// screen still use them.
//
// They live in detail.h and not in layout.h because layout.h is being changed by other agents in this
// same session.
#define NV_DETW2_X            96.0f   // content column (was 72, from the web)
// Base of the stack: the bottom edge of the rating badge falls at 1047/1048 in BOTH captures, with
// synopses of different sizes. It is the same value NV_DETW_BASE already had, and it is what anchors
// the whole stack.
#define NV_DETW2_BASE       1048.0f

// ACTIONS LINE. Resting pill 321x94 (x=96..417, y=512..606 on the series), circles of 96 with 24 of gap
// between neighbours (centres at 488.5 and 608.5, step 120). The pill's width comes from the label:
// 54 + 28 + 21 + text + 54 = 319 for "Assistir T1:E1", against the 321 measured.
//
// REDUCED ON 19/09/2026, at the owner's request looking at the TV: "buttons too big next to the rest of
// the UI". The web measure (94/96) was made for a page where the button is the only large element; here
// it sits 40 px from a 22 px line and a 25 px synopsis, and weighed almost four times the text beside
// it. 72 is the height the home hero already uses for "Ver titulo" (68 + 4 of breathing room around the
// 25 px label), so the two screens now have the same button. Padding, icon and gap drop in the same
// proportion (~0.75); the label stays at 25, which is this interface's reading floor. The focus is
// still by SCALE, with the same measured factors: 72 becomes 83 when focused.
#define NV_DETW2_BTN_H        72.0f
#define NV_DETW2_BTN_PADX     38.0f
#define NV_DETW2_BTN_ICONE_W  22.0f   // triangulo 22x24, centrado na vertical
#define NV_DETW2_BTN_ICONE_H  24.0f
#define NV_DETW2_BTN_GAPI     16.0f   // end of the triangle -> label ink
#define NV_DETW2_CIRC         72.0f
#define NV_DETW2_BTN_GAP      18.0f
// Glyph inside the circular: 32 in a 96 circle at rest and 36 in a 110 one when focused: 0.333 of the
// diameter in both. It was 0.45, which came from a loose capture of the owner's and made the "+" grow
// until it almost touched the edge.
#define NV_DETW2_CIRC_GLIFO    0.333f
// FOCUS: the device does NOT draw a ring. The focused item GROWS, with the centre fixed, and the dark
// circular still changes colour (#222 -> #f5f5f5, white glyph -> #111). The white pill stays white in
// both states: it is the size that says what is focused.
//
// The two factors are measured and are NOT equal, which is surprising but repeats: the pill goes from
// 321x94 to 357.6x107.8 (1.114 in x, 1.147 in y) and the circle from 96 to 110 (1.146 on both axes).
// Writing a single factor would make the pill grow 10px more than the reference; both stay, as measured.
#define NV_DETW2_FOCO_SX       1.114f
#define NV_DETW2_FOCO_SY       1.147f

// TEXT STACK. Both captures give the same absolute coordinates for what sits BELOW the synopsis (IMDb
// badge at y=938, rating badge at y=999), and the synopsis grows UPWARDS: 5 lines on the series, 4 on
// the film, and the LAST line falls at the same y in both. That is why the stack is built from the
// bottom up, and not from the logo down.
#define NV_DETW2_LD_SIN       42.0f   // passo entre linhas da sinopse (medido)
#define NV_DETW2_SIN_LINHAS       3   // dono, 12/10/2026: 5 linhas pesavam; o resto vira "..."
#define NV_DETW2_TEXTO_W    1040.0f   // sinopse e linha de apoio (96..1136)
// Distance between the TOPS OF THE BOXES of neighbouring lines, already discounting the font's metric:
// between the ink of the reference at 62 from the top of the "R" of "Roteirista" to the top of the "C"
// of the synopsis, and the two lines use the same body.
#define NV_DETW2_GAP_SUP      62.0f
// End of the synopsis box -> top of the IMDb badge. The ink of the last line ends at 890 and the badge
// starts at 938; the rest is the font's descent.
#define NV_DETW2_GAP_SIN      33.0f
// Base of the resting pill (606) -> top of the supporting line's box. The ink of the "R" starts at 649,
// and the box starts ~6 above it at body 26.
#define NV_DETW2_GAP_ACOES    37.0f

// META LINE 1: genres, date and the IMDb badge, all in rgb(179,179,179). The badge's height comes from
// the single table in badges.h (28 px).
#define NV_DETW2_M1_H         30.0f
#define NV_DETW2_META_GAP     31.0f   // 999 - 968
// Separator dot. There are TWO different dots and the difference is only the colour: between genres it
// is rgb(179,179,179) with 11 of gap on each side, and between GROUPS (genres | date | rating) it is
// rgb(128,128,128) with 30. Both measure 6x7.
#define NV_DETW2_PONTO_D       6.0f
#define NV_DETW2_SEP          30.0f
#define NV_DETW2_BULLET_SEP   11.0f

// META LINE 2: an OUTLINED badge with rating and status together, then duration (films only) and
// countries. Box 49 tall at y=999, radius 8, 2px border rgb(107,107,107): a true outline, with no
// painted fill inside.
#define NV_DETW2_SELO_H       49.0f
#define NV_DETW2_SELO_R        8.0f
#define NV_DETW2_SELO_PADX    16.0f
#define NV_DETW2_SELO_BORDA    2.0f
// Inner divider: a 2x24 bar in the same colour as the border, with 18 of gap on each side. It is what
// separates "TV-MA" from "RENOVADA" inside the same badge.
#define NV_DETW2_DIV_W         2.0f
#define NV_DETW2_DIV_H        24.0f
#define NV_DETW2_DIV_PAD      18.0f

// --- Title page of type FILM, below the fold ---------------------------
//
// A film does NOT reuse the series' absolute coordinates. Those were measured on a series page (seasons
// + episodes) and, on a film, they left a 600px hole. Here the sections STACK: each one knows its own
// height and the next starts where the previous one ended.
//
// ORIGIN OF THESE MEASURES, worth writing down because there are TWO sources:
//
// SIZES (card, avatar, typography) come from the WEB app, measured with getBoundingClientRect at
// 1920x1080. It is the TV reference, made to be seen from afar, so it wins here.
//
// STRUCTURE (stacked sections, each with its own header) comes from the NATIVE MAC APP,
// /Applications/Nuvio.app, com.nuvio.media.desktop 1.1.22, built in Compose Multiplatform. The
// reference captures came from there, and the classes confirm the design: DetailCastSectionKt,
// DetailTrailersSectionKt, DetailAdditionalInfoSectionKt, DetailProductionSectionKt. The WEB app does
// not have this: there it is a row of tabs that swaps the content in place.
//
// The sizes of that app were NOT copied: it is a desktop app (breakpoints 600/840/1200dp) and at its
// largest the cast avatar measures 100dp, against the 140 of the TV web app. Only the internal
// proportion of the details table came from there, because there was no other source: see the note
// at NV_DETF_DET_*.
//
// THE FOUR GAPS BELOW remain a proportion taken from the captures, not measured: the Mac parametrises
// the spacing per call (DetailSectionContainer(horizontalPadding, contentMaxWidth, bottomPadding)), so
// there is no single constant to read in the bytecode.
#define NV_DETF_HERO_FIM     1080.0f   // o hero ocupa 0..1080, igual a serie
#define NV_DETF_CAB_H          46.0f   // linha do cabecalho (TXT_HEADLINE, 38)
#define NV_DETF_CAB_GAP        (20.0f + 6.0f * NV_DETP_ESP)  // cabecalho -> conteudo
#define NV_DETF_SEC_GAP        (64.0f + 16.0f * NV_DETP_ESP)  // end of one section -> header of the next
#define NV_DETF_PAD_FIM       130.0f   // padding-bottom do scroller (clamp(116,12vh,168))

// CAST. Card 220x193, step 270, avatar 140 LEFT-ALIGNED to the card. Measured on the web
// (.movie-cast-card / .movie-cast-track).
#define NV_DETF_EL_ALT        193.0f
#define NV_DETF_EL_MAX           18    // .slice(0, 18) do web
// HOW MANY FIT ON THE ROW, measured in the capture tests/detail_secoes_shot.sh
// (/tmp/nuvio-detsec-10-filme-chamada.png): the row starts at the gutter NV_DETP_X=96, the step is
// NV_DETP_EL_PASSO=270 and the card measures NV_DETP_EL_W=220, so the avatar `c` ends at 96+270c+220.
// SIX fit whole within the 1920 (c=5 ends at 1666), and the seventh starts at 1716 and would end at
// 1936: it appears cut by the edge. The capture confirms it: six faces and a slice of the seventh.
//
// That is why this cap of 18 is NOT what decides what the owner sees: there are THREE horizontal
// scrolling rows. Who limits it today is the data: CAT_ELENCO_MAX (12, catalogo.h), and before it
// Cinemeta itself, which sends 3-5 names in `cast` and only grows to 12 when the TMDB integration is
// on (issue #94).
//
// THE IMAGE COST IS ALREADY CONTAINED and does not depend on this number: the column loop of
// desenhaSecao cuts in x (`if (x > NV_TELA_W || x + w < -w) continue;`) BEFORE calling desenhaElenco,
// and the tex_obter_larg of the photo lives inside desenhaElenco. A face off-screen does not request a
// texture; the photo comes in when the column comes in. Raising the cap no longer downloads more
// photos at once.

// TRAILERS. Card 520 wide, thumbnail 520x292 radius 24, step 582.
// The play badge is a circle of 96 at rgba(0,0,0,.48) with the 44 triangle.
#define NV_DETF_TR_W          520.0f
#define NV_DETF_TR_PASSO      (582.0f + 8.0f * NV_DETP_ESP)
#define NV_DETF_TR_VIDEO_H    292.0f
#define NV_DETF_TR_RAIO        24.0f
#define NV_DETF_TR_NOME_DY    302.0f   // topo do card -> nome (28/500 branco)
#define NV_DETF_TR_TIPO_DY    344.6f   // topo do card -> subrotulo (24/400 cinza)
#define NV_DETF_TR_ALT        377.0f
#define NV_DETF_TR_PLAY_D      96.0f

// FILM DETAILS. Two-column table with a divider per row.
//
// THE STRUCTURE IS REAL, and it was checked: the native Mac app (/Applications/Nuvio.app,
// com.nuvio.media.desktop 1.1.22, Compose Multiplatform) has the classes DetailCastSectionKt,
// DetailTrailersSectionKt and DetailAdditionalInfoSectionKt. That is, sections STACKED with their own
// header, not the tab row of NuvioWeb-0.3.38-beta. The reference captures came from that app.
//
// THE SIZES ARE NOT COPIED FROM THERE, and that is a decision. That is a desktop app, with breakpoints
// at 600/840/1200dp; at its largest the cast avatar measures 100dp, against the 140 measured in the
// TV web app. Copying the Mac's dp would shrink the screen for someone watching from afar. What is
// reused is the INTERNAL PROPORTION, which had no source at all before:
//
//   Mac DetailInfoRow: label column 176dp in a 720dp content = 24.4%
//
// The width comes from the TV measure (the hero's text block, 1040), and the value column starts at the
// same 24.4% of it. The line step of 68 matches the Mac calculation rescaled to this screen's body of 25
// (25*1.4 + 2*15.6 = 66).
//
// The key aligns left at NV_DETP_X; the value starts at a FIXED column, and not after the key's text:
// otherwise the second column would zigzag from line to line.
#define NV_DETF_DET_LINHA      68.0f   // passo vertical de uma linha
#define NV_DETF_DET_W        1040.0f   // table and divider width
#define NV_DETF_DET_CHAVE_W   254.0f   // 24,4% de NV_DETF_DET_W (proporcao do Mac)
#define NV_DETF_DET_MAXL         16    // Status, Lancamento, Duracao, Classif., Pais + Wikidata + parents guide (Casa 2026-12-15: was 10)

void detail_evento(const SDL_Event *e);
void detail_atualizar(float dt, Uint32 agora);
void detail_desenhar(Uint32 agora);   // draw AFTER the home: it covers it

#endif
