// Visual tokens of the native port. The reference is Nuvio 1.0.1 legacy (webOS):
// modern hero, fixed rail and rows of posters. The Apple TV prototype lives in
// another build and does not define these values.
//
// Type scale: FACT from the tvOS HIG. At 1080p, 1pt = 1px, so the values are
// literal. Title1 76 / Title2 57 / Title3 48 / Headline 38 / Body 29 / Caption 25.
// Body never below 29.
#ifndef NV_LAYOUT_H
#define NV_LAYOUT_H

#define NV_TELA_BASE_W   1920.0f
#define NV_TELA_BASE_H   1080.0f
#ifdef NV_TOUCH_UI
extern float nv_layout_w;
extern float nv_layout_h;
#define NV_TELA_W        nv_layout_w
#define NV_TELA_H        nv_layout_h
#else
#define NV_TELA_W        NV_TELA_BASE_W
#define NV_TELA_H        NV_TELA_BASE_H
#endif

// TV starts with the original 1920x1080 canvas. Mobile preserves the physical
// aspect ratio, with a virtual short edge of 1080. Changing mode reuses the
// last valid drawable size, including when Android does not emit a resize.
// TV=0 and Mobile=1 are retained; all other choices follow device detection.
int layout_modo_resolver(int preferencia, int automaticoMobile);
void layout_tela_definir(int width, int height);
void layout_modo_definir(int mobile);
int layout_modo_mobile(void);

// The legacy shell uses a 72dp rail (144px on the 1080p canvas) and starts the
// content 104px after it, as in the CSS .home-main + --home-content-start.
#define NV_LEGACY_RAIL_W        144.0f
#define NV_LEGACY_CONTENT_X     248.0f
#define NV_LEGACY_CONTENT_RIGHT 104.0f
// The real rule, measured in both states: the content ALWAYS has an inset of 104,
// and the rail adds its 144 when it is open. They are not two layouts: it is
// `collapseSidebar` in layoutPreferences.js, which is true in the owner's profile.
// With the rail collapsed the home starts at 104.
#define NV_CONTENT_PAD          104.0f
// THE MENU OF THE CLASSIC LAYOUTS with the fixed rail (menu.c, Glass UI mockup
// "ilha"): the right edge of the icon pill, in px of the REAL screen (the menu is
// drawn at a fixed scale, it does not follow the Interface size), and the gap up to
// the content. Modern: island of base 88 enlarged 20%, at x 48. Default: the same
// pill stuck to the edge (edge 88). ajustes_rail_largura_fixa reserves edge + gap
// minus NV_CONTENT_PAD, and the content starts 64 px after it.
#define NV_MENU_MODERNA_AUMENTO      1.20f
#define NV_MENU_RAIL_BORDA_MODERNA (48.0f + 88.0f * NV_MENU_MODERNA_AUMENTO)
#define NV_MENU_RAIL_BORDA_PADRAO   88.0f
#define NV_MENU_RAIL_VAO            64.0f

// Hero FULL SCREEN (`modernHeroFullScreenBackdropEnabled`, also true in the owner's
// profile). MEASURED: .home-modern-hero-media 1920x1062 at (0,0), image in
// `object-fit: cover` with `object-position: 100% 0`. The text block keeps a width
// of 640, but at x = NV_CONTENT_PAD and starting at y=40.
// 1080 and not 1062. The 1062 came from measuring `.home-modern-hero-media` in the
// WEB app, where 18px were left over because the browser window had a bar. On this
// TV the screen is exactly 1080, and the 18px the art did not cover showed up as a
// BAND at the bottom: that was the "buraco/margem no final do background" ("hole /
// margin at the end of the background") the owner saw.
//
// MEASURED on the device capture: y=1060 gave (13,13,13), y=1064 jumped to
// (37,38,41) and stayed like that to the end of the screen, in any column.
//
// INVESTIGATED to the end, and the conclusion matters for whoever touches this
// later: the last 18px are NOT OURS. Proof, in this order:
//   - with the hero at 1062 there was a band; raising it to 1080 the band STAYED the
//     same, at the same y, so it was not the size of the hero;
//   - changing the glClear color to magenta did not paint that region;
//   - drawing an opaque rectangle there did not paint either;
//   - SDL_GL_GetDrawableSize answers 1920x1080 (it is in /tmp/nuvio-fps.txt).
// So: SDL reports 1080 and the real GL surface has 1062. The band is the webOS
// compositor background showing through, and no drawing of the app reaches it.
//
// It stays at 1080 anyway: it is the CORRECT value for the screen, the excess is
// discarded at no cost, and if a firmware returns the whole surface the art will
// cover it by itself.
#define NV_HERO_CHEIO_H        1080.0f
#define NV_HERO_CHEIO_COPY_Y     40.0f
// With the hero in FULL SCREEN the text block moves up: the web puts the logo at
// y=65 and the meta line at 257, against 135 and 327 of the band hero. MEASURED in
// the logged-in session, which is the one that has `modernHeroFullScreenBackdropEnabled`.
// The port used the band numbers in both modes, and so the whole text sat 70px too
// low: it is what the owner described as the wrong margin.
// The synopsis stays at 411 in BOTH modes; only what is above it moves.
#define NV_HERO_CHEIO_LOGO_Y     65.0f
#define NV_HERO_CHEIO_META_Y    257.0f
// In full screen the logo can be MUCH bigger: 640 wide against the 440 of the band
// hero. MEASURED in the logged-in session (.home-hero-logo = 640x160 at 104,65).
// The port capped it at 440 in both modes, and that is what kept the title art
// small: one of the points the owner raised looking at the reference.
#define NV_LOGO_HERO_CHEIO_MAX_W 640.0f
// SECONDARY LINE, which only exists in full screen: "2H RESTANTES • 6.3 • EN".
// y=341, height 38, font 18 weight 600, rgba(255,255,255,0.88). It sits BETWEEN the
// meta line (257) and the synopsis (411); without it there was a gap in the middle of
// the block, which is part of what read as wrong spacing.
#define NV_HERO_CHEIO_SEC_Y     341.0f
// Breathing room between the base of the hero text block and the title of the first
// row, and between the lines of the block itself. It comes from the difference measured
// in the captures: the synopsis ends ~48px above the row title, and the lines of the
// block are ~52 apart.
// Hero text block, READ from the CSS of the web app and not estimated from the captures.
// `.home-modern-hero-copy` (components.css:6723) is a flex column with
// justify-content:flex-end and gap:16, that is ANCHORED AT THE BOTTOM, and the lines are
// 16 apart, not the 52/84 I had deduced from the image. The base:
//   bottom: var(--modern-rows-viewport-height) + var(--modern-hero-copy-bottom-gap)
//         = 52% of 1080 + 40 = 601.6  ->  base of the block at y = 478.4
// and the top of the rows falls at the same 518.4 that NV_SHELF_TOP already uses.
#define NV_HERO_COPY_GAP        40.0f   // --modern-hero-copy-bottom-gap
#define NV_HERO_COPY_LINHA      16.0f   // gap do flex column
#define NV_AMIGOS_HERO_H        36.0f   // friends line (faces + phrase) above the hero's meta

// Scancode of BACK on the LG SDL (SDL_SCANCODE_WEBOS_BACK). It is not in the standard
// SDL_scancode.h, which is why it comes as a number.
#define NV_SCANCODE_BACK 482
#define NV_SCANCODE_BLUE 489 // SDL_webOS.h: SDL_WEBOS_SCANCODE_BLUE
// YELLOW: opens the Spotlight (spotlight.h) outside the Guide, which uses it to switch
// the view. 488 MEASURED on the D1: "[tecla] scancode=488" in 34 webOS log sends.
#define NV_SCANCODE_YELLOW 488 // SDL_WEBOS_SCANCODE_YELLOW
// CH+/CH- of the LG remote. They existed in the SDL_webOS.h of the sysroot and had no
// consumer: now they change channel in the player when a channel is on air.
#define NV_SCANCODE_CH_UP   480 // SDL_WEBOS_SCANCODE_CH_UP
#define NV_SCANCODE_CH_DOWN 481 // SDL_WEBOS_SCANCODE_CH_DOWN
// How long OK has to stay pressed to count as a long press.
//
// 700 ms, not the 500 from before. The report was "seguro e ele acaba clicando duas
// vezes" ("I hold it and it ends up clicking twice"): on a TV remote OK sinks with
// force and the release is slow, so an ordinary tap easily went past 500 and became
// a long press. 700 is the threshold of Android TV, and the difference can be felt.
//
// THERE WAS NOT ONE THRESHOLD. The home used NV_HOLD_FEEDBACK_MS, a separate value of
// 110 ms whose name said "feedback" but which was the TRIGGER (`okHold >= 1.0f`): so
// the home opened the poster menu in 110 ms, while the same gesture on the title page
// waited 500. A tenth of a second is less than a normal tap, and that was the "speed"
// of the report. The value was deleted: one measure, one place.
#define NV_HOLD_MS       700
// slice of the neighboring row that is visible above/below the focused row
#define NV_ESPIA_VIZINHA 0.10f

// Safe area: the HIG asks for >=60pt from the edges; classic overscan uses 80-90 on the
// sides. Measured on the reference photos: it matches 90.
// The OFFICIAL tvOS safe area: 80px on the sides, 60px at the top and bottom (HIG
// Layout). The 90 value that was here was my own guess.
#define NV_MARGEM_X      80.0f
#define NV_MARGEM_Y      60.0f

// In the legacy modern layout the art takes the top band (72% of the width and
// ~650px of height); the rows viewport stays fixed in the bottom 52%.
#define NV_HERO_H       650.0f
// Measured on the device photo: the hero's button line ends at ~65% of the height, and
// the first row starts right below it, showing cut off. With the base at 150 the buttons
// went down to where the row header starts, and the two overlapped.
// Measured on the device photo: the hero's button line ends at ~69% of the height and
// the row header comes ~100px later. With the base at 380 there was too much room
// between the block and the cards.
#define NV_HERO_BASE     570.0f
// A partir de quanta rolagem o bloco do hero comeca a sumir, e em quantos px
// ele desaparece por completo.
#define NV_HERO_FADE_INI 420.0f
#define NV_HERO_FADE_EXT 260.0f
#define NV_FUNDO_ESCURO   0.40f   // quanto o fundo da home escurece a arte
// From how much scrolling the hero ART starts to disappear, and over how many px it
// vanishes. After that, what is seen is the blurred background.
#define NV_HERO_ARTE_INI 300.0f
#define NV_HERO_ARTE_EXT 520.0f
#define NV_HERO_BOTAO_H   68.0f
// Hero button of the home as a COMPACT pill (owner, 06/10, Apple TV reference): white
// with dark text, ~46 px. It applies to all three layouts.
#define NV_HERO_BOTAO_COMPACTO_H 72.0f   // = NV_DETW2_BTN_H (primario do detalhe)
#define NV_HERO_NBOTOES      3
// MEASURED in the web app: .home-modern-hero-media at x=555, y=0, 1421x670, with the
// art in object-fit:cover. The gradients that dissolve the left edge and the base are
// in the GFX_HERO shader, with the stops noted there.
#define NV_HERO_ARTE_X   555.0f
#define NV_HERO_ARTE_W  1421.0f
#define NV_HERO_ARTE_H   670.0f
// CSS (components.css:6755): .home-hero-logo in modern has height AND max-height
// --modern-hero-logo-max-height (200px), width min(100%, 440px), object-fit contain
// with object-position LEFT TOP. So the box always measures 440x200 and the art
// touches its TOP: it does not grow from the base, which is what the port did. 160
// was measured on one concrete art, not on the box.
#define NV_LOGO_HERO_H   200.0f

// When a logo is the DARK VARIANT of TMDB and needs to be tinted white.
//
// TWO conditions, and the second matters as much as the first. The numbers come from
// measuring the 40 logos of art/logo (average of the opaque pixels, chroma =
// max(RGB)-min(RGB)):
//
//   file      lum  chroma   decision
//   08, 19     0      0   TINT   pure black, the wrong variant
//   07        17     19   TINT   almost black
//   27        74     21   TINT   dark gray, unreadable over the backdrop
//   01        63    124   pass   DARK RED: brand color, deliberate
//   24        76    255   pass   pure red
//   38        84     43   pass
//   20       129      0   pass   achromatic, but light
//
// So luminance alone does not work: it would reject 01 along with the blacks, and
// tinting a dark-red logo white trades one defect for another. Chroma alone does not
// either: it would reject 20, which is LIGHT gray and reads well. The conjunction is
// what isolates exactly the wrong variant: dark AND without its own color.
//
// The luminance threshold is 80 and not 70 because of 27, which measures 74: at 70 it
// slipped through by four points and kept disappearing on screen.
#define NV_LOGO_LUM_MIN     80
#define NV_LOGO_CROMA_MAX   45
#define NV_LOGO_HERO_MAX_W 440.0f
// ABSOLUTE positions of the hero text block, measured in the web app with the home at
// the top. Before, this was anchored at the BASE (base = 1080 - NV_HERO_BASE) and
// stacked upwards, which is how Apple's app does it: the side effect was the text
// moving down as the synopsis grew and touching the title of the first row. On the web
// each line has a fixed place:
//   logo      y=135  (h 160)
//   meta      y=327  (font 21, weight 500, rgb(179,179,179))
//   synopsis  y=411  (width 640, font 22, h 89 in 2 lines)
// and row 0 starts at 518, right below the 500 where the synopsis ends.
#define NV_HERO_LOGO_Y   135.0f
#define NV_HERO_META_Y   327.0f
#define NV_HERO_SIN_Y    411.0f
// 560 is the default theme value; the TV falls into the `.legacy-webos` rule
// (components.css:19171), which returns 640 for meta, secondary AND synopsis: with 560
// the meta line of an episode broke into two or three lines.
#define NV_HERO_SIN_W    640.0f

// EDITORIAL HERO OF COLLECTIONS. The art of a collection is already a finished 16:9
// composition (gradient, light and breathing area); the text must not compete with a
// second large cover on the right side. The positions follow the reference of the
// Awards screen: group at the top, the real list logo at the center-left, and the
// action sitting just before the row header.
#define NV_COLLECTION_HERO_GROUP_Y      182.0f
#define NV_COLLECTION_HERO_LOGO_Y       258.0f
#define NV_COLLECTION_HERO_LOGO_MAX_W   520.0f
#define NV_COLLECTION_HERO_LOGO_MAX_H   150.0f
#define NV_COLLECTION_HERO_CAPTION_Y    448.0f
// line-height do CSS: sinopse 22*1.35, meta 21*1.25, secundaria 18*1.35.
#define NV_LD_HERO_SIN   30
#define NV_LD_HERO_META  26
#define NV_LD_HERO_SEC   24
// MEASURED in the web app: the title of the first row sits at y=518 and the cards at
// y=564. The "2/3 of the screen" rule that was here comes from the tvOS productTemplate,
// and it is not ours: on the web the rows rise over the lower part of the hero art
// (which goes down to 670), instead of starting after it.
#define NV_SHELF_TOP     518.0f   // top of the header of the first row
// HOW FAR THE ROWS GO DOWN WHILE THE FOCUS IS ON THE HERO.
//
// The hero stopped being decoration and became the first "row" of the home: it takes
// focus, scrolls sideways and has a button. While it is focused, the rows go down, not
// away, because what has focus must be the subject of the screen and it still has to
// be clear that there is content below.
//
// 260 came from the idea of showing the WHOLE row (46 of header + 236 of card, from 778
// to 1060). On 19/09 the owner asked for the opposite, looking at the TV: "aumentar
// ainda mais a hero, deixar so 15% da proxima fileira aparecendo" ("make the hero even
// bigger, leave only 15% of the next row showing").
// 15% of a 236 card is 35 px: the card starts at 1045, the header 46 above it, at 999,
// and 999 - 518 = 481. The header stays whole (it is what says "there is more below"),
// and only the top edge of the cards peeks in. The text block of the hero goes down
// with it (see desenhaHero), so its distance to the row header does not change.
#define NV_HOME_HERO_EMPURRA 481.0f
// Casa (07/12/2026): the Nuviofy home layout follows mockup D (docs/anteprime/src/home.html).
// The first row header sits at 650 whatever has the focus (no push), the hero copy block
// ends with its button at 540, the clearlogo is at most 120 tall, and the backdrop is 820
// tall and dissolves into the page background above the rows.
#define NV_NUV_SHELF_TOP     650.0f
#define NV_NUV_HERO_EMPURRA  0.0f
#define NV_NUV_COPY_BASE     540.0f
#define NV_NUV_LOGO_H        120.0f
#define NV_NUV_HERO_ARTE_H   820.0f
// Casa (2026-12-14): the compact hero styles of the Nuviofy home ("Estilo do destaque":
// floating carousel, horizon, lineup). The owner asked for a hero under half the screen with
// rows that never move: the art ends at 540, the buttons at 500 and the first row header sits
// at 590 whatever has the focus. The carousel is a rounded card with the neighbours peeking
// on each side (second pass, same day: 192 px, the owner could not tell that more titles were coming). The titles rotate every 15 s (owner's choice) in the three compact styles;
// the full-screen hero keeps its own 7 s.
#define NV_NUV2_SHELF_TOP    590.0f
#define NV_NUV2_ARTE_H       540.0f
#define NV_NUV2_COPY_BASE    514.0f
#define NV_NUV2_LOGO_H        96.0f
#define NV_NUV2_CARD_X       220.0f
#define NV_NUV2_CARD_Y       112.0f
#define NV_NUV2_CARD_W      1480.0f
#define NV_NUV2_CARD_H       430.0f   // the fixed card height before 2026-12-18, kept for reference
// Casa (2026-12-18): Debrid Stream style carousel. With the focus on the hero the card is 600 px tall and the
// rows wait below; with the focus on the rows it shrinks to 300 px and the rows rise by the same 300 px. One
// 150 ms ease-out (cubic) drives both, so card edge and rows never fall out of step. The gap card->rows is 48 px
// (the old 430 card ended at 542 and the shelf sat at 590), so the shelf is 112 + 300 + 48 = 460.
// Casa (2026-12-18): the tall card is 810 px (75% of the screen, as Opera's 813), so the hero reads as the
// screen's subject; it ends at 922 and the first row's title still shows at 112 + 810 + 48 = 970.
#define NV_NUV2_CARD_H_ALTA  810.0f
#define NV_NUV2_CARD_H_BAIXA 300.0f
#define NV_NUV2_CARD_FIL_GAP  48.0f
#define NV_NUV2_ALTA_MS      150.0f
#define NV_NUV2_CARD_RAIO     28.0f
#define NV_NUV2_CARD_GAP      28.0f
#define NV_NUV2_CARD_PAD      52.0f
// Casa (2026-12-18): "Opera" (HOME_LAYOUT_OPERA), Debrid Stream's proportions on a 1080-line screen. The hero is one
// card 65 px from the sides, 813 px tall with the focus on it (75% of the screen) and 296 px with the focus on the
// rows. Corners 36, a 2 px white rim that lights with the focus, the copy 79 px inside. The neighbours are pushed
// out of the screen (gap 72: with 48 a 17 px strip of each stayed on the screen edges). Rows: left margin 65, the ones without the focus at 70%. Same 150 ms ease-out.
#define NV_OPERA_CARD_X        65.0f
#define NV_OPERA_CARD_Y       120.0f
#define NV_OPERA_CARD_W      1790.0f
#define NV_OPERA_CARD_H_ALTA  813.0f
#define NV_OPERA_CARD_H_BAIXA 296.0f
#define NV_OPERA_CARD_FIL_GAP  32.0f
#define NV_OPERA_CARD_RAIO     36.0f
#define NV_OPERA_CARD_GAP      72.0f
#define NV_OPERA_CARD_PAD      79.0f
#define NV_OPERA_ARO           2.0f
#define NV_OPERA_LOGO_H       150.0f
#define NV_OPERA_SIN_W        720.0f
#define NV_OPERA_X             65.0f
#define NV_OPERA_FIL_ALFA      0.70f
// Casa (2026-12-18): measured on Debrid Stream 4.6.0 (Mi Box screenshots, 1920x1080): card 65,120 1790x813, text at x 144,
// one white "Details" pill 80 tall, synopsis about 720 wide, focused row card rim about 3 px.
// Not used yet: the rows' fixed 865x505 focused card of Debrid Stream is still to be done.
#define NV_OPERA_FOCO_ARO      3.0f
// Casa (2026-12-14): the lineup keeps five titles under its buttons, so its text stands higher.
#define NV_NUV2_GRADE_BASE   408.0f
#define NV_NUV2_GRADE_Y      432.0f
// The title change of the compact styles: slow start and slow end (anim_suave), not the 520 ms exit curve.
#define NV_NUV2_DESLIZA_MS   680.0f
// Casa (2026-12-15): the carousel card changing row slides vertically in this time (home.c, heroVertDir).
// Casa (2026-12-15, later): 460 ms with a braking curve read as a hard cut to the owner; 600 ms on a soft
// critically damped curve (heroCurvaCarta) looks like a card being dealt. While it moves, the old card sinks
// to NV_NUV2_VERT_ESCALA and darkens up to NV_NUV2_VERT_VEU; the new one casts a soft shadow of
// NV_NUV2_VERT_SOMBRA px at NV_NUV2_VERT_SOMBRA_A alpha. At rest both are back to 1 and 0.
#define NV_NUV2_VERT_MS      600.0f
#define NV_NUV2_VERT_ESCALA    0.95f
#define NV_NUV2_VERT_VEU       0.60f
#define NV_NUV2_VERT_SOMBRA   44.0f
#define NV_NUV2_VERT_SOMBRA_A  0.55f
#define NV_NUV2_FADE_MS      340.0f   // a change in place: rows, collections, neighbours coming and going
#define NV_NUV2_COL_MS       480.0f   // a collection's card coming in over the title's, and leaving
#define NV_NUV2_MOLA_TECLA     7.5f   // the carousel's spring: after a key press (half way in ~0.22 s)
#define NV_NUV2_MOLA_AUTO      4.8f   // and when it turns by itself, calmer
#define NV_NUV2_PEQ_W        480.0f   // the small picture, for the neighbours and while the big one loads
// Width of the copy on the card, and the least height a logo gives up its synopsis lines for.
#define NV_NUV2_SIN_W        660.0f
#define NV_NUV2_LOGO_MIN      64.0f
#define NV_NUV2_INTERVALO_MS 15000
#define NV_NUV2_TRAILER_MS    3000
// Casa (2026-12-18): the compact hero's trailer waits for the TOTAL time with the focus on the hero (not per title);
// a title must still have been on screen this long, and the carousel is held at most this long waiting for its start.
#define NV_NUV2_TRAILER_TITULO_MS 1000
#define NV_NUV2_SEGURA_MAX_MS    20000
// Casa (2026-12-18): row prefetch while scrolling: the cards covered in this many seconds at the current speed, at most
// NV_PRECARGA_MAX ahead of the one already entering the edge (home.c, tex_lookahead_pedir).
#define NV_PRECARGA_S   0.6f
#define NV_PRECARGA_MAX 6
// Casa (2026-12-18): a focused row with at most this many cards is loaded whole, nearest first, as soon as the focus
// enters it, and stays resident while focused (home.c homeResidencia, tex_precarga_fila): scrolling it fast then shows
// no grey card. Longer rows keep the moving prefetch above.
#define NV_PRECARGA_FILA_MAX 40
// Casa (07/12/2026): with the focus on the rows (Netflix / Nuvio Arc behaviour) the hero
// buttons go away and the rows rise by this much, so the focused row header sits at 470, right
// under the synopsis: logo, data and synopsis of the focused title stay readable on top.
#define NV_NUV_SHELF_SOBE    180.0f
// Casa (07/12/2026): row measures of mockup D: Continue Watching cards 400x225, posters
// 200x300, 32 px between the base of a row and the next header (second header at ~960 with
// the default card size), row titles 28 px.
// Casa (2026-12-13): the focused Continue watching card grows 8%: 16 px a side (24 of gap, 4 of ring)
// and 9 px up, with the row title 15 px above. 13 rad/s settles in about a third of a second.
#define NV_NUV_CW_ZOOM       0.08f
#define NV_NUV_CW_ZOOM_W     16.0f   // Casa (2026-12-14): the opening of the new shapes, ~250 ms
#define NV_NUV_CW_W          400.0f
// Casa (2026-12-15): the "Zoom" shape of Continue watching (owner's items 22-23): closed 320x180, the focused
// card grows to 544x306 (1.7x, both 16:9 so the picture is never cropped again while it grows). The cards
// after it make room on the same spring, so nothing overlaps and nothing jumps.
#define NV_NUV_CWZ_W         320.0f
#define NV_NUV_CWZ_H         180.0f
#define NV_NUV_CWZ_AW        544.0f
#define NV_NUV_CWZ_AH        306.0f
#define NV_NUV_CWZ_GAP        24.0f
#define NV_NUV_CWZ_RAIO       14.0f
#define NV_NUV_CWZ_ARAIO      20.0f
#define NV_NUV_CW_H          225.0f
#define NV_NUV_POSTER_W      200.0f
#define NV_NUV_POSTER_H      300.0f
#define NV_NUV_FILEIRA_GAP    32.0f
// Casa (2026-12-17): the rows without the focus sit under a 30% black veil (they show at 70%), so the eye
// finds the focused row at once; the veil fades with the row's focus spring. Learned from Debrid Stream.
#define NV_NUV_FIL_VEU        0.30f
#define NV_FT_NUV_ROW_TITULO  28
// Height and breathing room of the hero button (the "Ver titulo"), the same measure as
// NV_HERO_BOTAO_H that the hero layout already used for the action line.
#define NV_HOME_HERO_BOTAO_GAP 26.0f
#define NV_LEGACY_ROW_HEAD_H 64.0f // title + margin down to the cards: owner, 14/10: "os titulos tao saindo muito perto da fileira" ("the titles are coming out too close to the row"), in the spacing of the Apple TV reference

// --- HOME LAYOUTS (ajustes_home_layout) ------------------------------------------
// MODERN is everything above. The measures below belong to these two NEW layouts and
// do not come from a capture of the web app: the Default follows the `classic` of the
// official app (contained hero, rows on a flat background) and the Dynamic is the Apple
// TV; the numbers are from the design, checked against the captures of
// tests/homelayouts_shot.sh.
//
// DEFAULT: banner at the top, rows below. The banner stays still (it does NOT scroll):
// the focused row anchors at NV_PAD_TOPO_FIL, as in the Modern, only further down, and
// the ones above disappear at the cut just below the banner.
//   banner: y 0..528, FULL SCREEN across the width (no card and no corner); the art
//   dissolves at the base into the background and the text stays in the opaque part
//   rows: title of the focused row at 544 -> 56 px of breathing room
#define NV_PAD_BANNER_Y     0.0f   // full screen: from the top, no card
#define NV_PAD_BANNER_H   528.0f   // ends 16 px before the row title
#define NV_PAD_TOPO_FIL   544.0f
#define NV_PAD_TEXTO_BASE  72.0f   // from the end of the button to the base of the banner
#define NV_PAD_LOGO_H     116.0f
#define NV_PAD_LOGO_MAX_W 380.0f
#define NV_PAD_SIN_W      760.0f
#define NV_PAD_FILEIRA_GAP 80.0f  // vao entre fileiras (a home original respira mais)
// Standing poster of the Default: 260x390 (2:3), the size of the reference (the
// original Nuvio home), in place of the 212x322 of the Modern. It is the FACTORY size:
// "Largura do item" (item width) still applies as a factor over it (home.c,
// escalaCartazPadrao), capped so the focused row fits whole on the screen.
#define NV_PAD_CARTAZ_W   260.0f
#define NV_PAD_CARTAZ_H   390.0f
#define NV_PAD_CARTAZ_FOLGA 40.0f  // from the base of the focused poster to the base of the screen
//
// DYNAMIC: the hero takes 0..780 and SCROLLS with the page: with the focus on the hero
// the first row peeks from below (title at 800); going down, the hero rises and
// disappears, and the focused row anchors at NV_DIN_TOPO_FIL. The difference between the
// two is the "push" of the hero (the same spring as the Modern, with the sign flipped:
// the scroll is NEGATIVE with the focus on the hero).
//
// ALMOST FULL HERO AND CENTERED SCROLL (owner, 01/10: "como o Apple TV"). With the focus
// on the hero only the title of "Continuar assistindo" and the edge of the cards peek at
// the base (title at 980, inside the 54 px safe margin of the TV; cards from 1026 to
// 1080), and the hero block (logo, meta, synopsis, button) goes down with it: the button
// ends NV_DIN_TEXTO_BASE above the end of the text zone, ~76 px above the row title, as
// on the Apple TV. Going down, the focused row stays in the MIDDLE of the screen (its
// center at NV_DIN_CENTRO_FIL) and the list scrolls underneath; the ones above stay in
// view until they leave through the edge.
// At the extremes the scroll stops: the first row does not go down past NV_DIN_TOPO_FIL
// and the last one does not rise beyond NV_DIN_FOLGA_BASE from the base (no gap at the top
// or at the bottom).
#define NV_DIN_HERO_H     960.0f   // TEXT zone of the hero (the art is bigger)
#define NV_DIN_TEXTO_BASE  56.0f   // from the end of the button to the end of the text zone
#define NV_DIN_ARTE_H    1080.0f   // a ARTE e a tela inteira, de borda a borda
#define NV_DIN_ARTE_FADE_A  80.0f  // rolagem em que a arte comeca a apagar
#define NV_DIN_ARTE_FADE_B 560.0f  // ...and where it has already gone
#define NV_DIN_REPOUSO_FIL 980.0f  // title of the 1st row with the hero in focus
#define NV_DIN_TOPO_FIL   150.0f   // title of the 1st row, with the focus on it
#define NV_DIN_CENTRO_FIL 540.0f   // center of the focused row (title + cards)
#define NV_DIN_FOLGA_BASE  96.0f   // from the base of the last row to the base of the screen
#define NV_DIN_FILEIRA_GAP 32.0f   // gap between rows (more rows on the screen)
#define NV_DIN_LOGO_H     168.0f
#define NV_DIN_LOGO_MAX_W 520.0f
#define NV_DIN_DEST_W     640.0f   // cartao de destaque grande (16:9)
#define NV_DIN_DEST_H     360.0f
#define NV_DIN_LARGA_W    384.0f   // faixa deitada
#define NV_DIN_LARGA_H    216.0f
// Casa (2026-12-15): 0.62 -> 0.85. The band's name now takes up to two lines (home.c, desenhaRotuloCard):
// with the old band its upper line stood where the ramp had almost faded, over raw art.
#define NV_DIN_LARGA_VEU  0.85f    // height of the caption veil on the lying band
#define NV_DIN_LARGA_PAD  20.0f    // inset of the caption inside the band
#define NV_DIN_PAINEL_RAIO 36.0f   // corner of the glass panel of each row
// Hero A: 372px at the reference width, two lines below logo and metadata.
#define NV_HEROI_ASPECT  (372.0f / 1744.0f)
#define NV_HEROI_PAD     56.0f
#define NV_HEROI_VEU_F   0.46f
#define NV_HEROI_VEU_A   0.70f
#define NV_HEROI_LOGO_W  0.44f

// Band of the Top 10 numeral: the numeral lives in the gap to the left of the poster,
// and the poster covers the right tip of it (Apple does it this way), so the row's
// step grows through it.
#define NV_TOP10_NUM_FAIXA 138.0f
// ROWS OF 06/10 (home.c). Timeline: the band of the years under the posters. Card:
// poster 212 + the text card. Stage: the center poster on the measure of the common
// poster; the neighbors fall back to NV_PALCO_VIZ of it.
#define NV_TEMPO_FAIXA_H   96.0f
#define NV_FICHA_W        540.0f  // dono, 14/10: "deixar ele um pouco menor" — 600 transbordava o cartaz
#define NV_FICHA_VAO      22.0f   // from the poster to the card island: the card comes out of the film, like the extension of the menu
#define NV_FICHA_ILHA_DY  12.0f   // the island a little smaller than the poster, inside the row
#define NV_FICHA_RAIO     32.0f   // the same corner as the context menu (CTX_ILHA_RAIO)
#define NV_PALCO_ESC       1.3f
// Round row (people): diameter of the disc. The name goes below, in the label block.
#define NV_REDONDA_D       200.0f
#define NV_PALCO_VIZ       0.66f
// Stage, 17/10 (owner: "mais informacoes do filme a direita do poster, tipo a splitview",
// "more information about the film to the right of the poster, like a splitview"): the card
// lives in the gap to the right of the focus and pushes the neighbors on the right by
// NV_PALCO_INFO_W + NV_PALCO_INFO_VAO. Spotlight: the veil of the whole screen with the
// focused row and the light on the title (GFX_HOLOFOTE).
#define NV_PALCO_INFO_W    480.0f
#define NV_PALCO_INFO_VAO  36.0f
#define NV_PALCO_MOVE_MS   340u
#define NV_PALCO_START_MS   40u
#define NV_PALCO_TEXT_MS   200u
#define NV_PALCO_TEXT_DELAY_MS 80u
#define NV_HOLOFOTE_VEU    0.62f
// "BIG POSTER" ROW (home.c): the big 3:4 card of the request of 14/10 ("o pôster só que
// do tamanho do grande tipo o 3:4 grande", "the poster just at the size of the big one,
// like the big 3:4"). The base of the card carries the logo, genre, rating and two lines of
// synopsis over a veil in the PREDOMINANT COLOR of the poster (corviva), and not in black.
#define NV_POSTER_G_H       460.0f
#define NV_POSTER_G_W       (NV_POSTER_G_H * 3.0f / 4.0f)
#define NV_POSTER_G_VEU_F    0.58f   // how much of the height the base veil covers
#define NV_POSTER_G_VEU_A    0.94f
// "DIVIDED HERO" ROW (home.c, 16/10): the lying panel of the focus takes this fraction of
// the usable width; the row of posters starts after the gap; the card (meta, chips, synopsis,
// cast) lives below the art of the panel.
#define NV_DIV_PAINEL_F     0.45f
#define NV_DIV_VAO          36.0f
#define NV_DIV_META_H       150.0f
// In focus: logo in place of the card, at most this, aligned left/base.
#define NV_DIV_LOGO_W       690.0f
#define NV_DIV_LOGO_H       270.0f
// The numeral: body of TXT_RANK_GRANDE (the Inter figures measure ~0.73 of the body, ~190 px
// against the 322 poster, close to 60%, the Apple proportion), how much of its width stays
// BELOW the poster, and the minimum clearance up to the previous poster (the "10" shrinks to
// fit, instead of invading it).
#define NV_TOP10_NUM_CORPO 260
#define NV_TOP10_NUM_SOB   0.20f
#define NV_TOP10_NUM_FOLGA 14.0f
#define NV_TOP10_NUM_BASE  0.80f   // linha de base / altura da linha (Inter: 0,969 de 1,211)

// The four visual sections that the Apple TV home uses, each with its own proportion,
// OBSERVED in the reference photos:
//  1. HERO      full-bleed 16:9 art that CHANGES BY ITSELF (carousel + dots)
//  2. CARD      common landscape 16:9, the standard row
//  3. POSTER    portrait 2:3, used in the Top 10 next to the numeral
//  4. FEATURE   large card with a metadata block below ("Assista em seguida", "Watch next")
// OFFICIAL widths of the tvOS grid table (they add up to 1760 = usable area):
//   4 columns -> 410   |   5 -> 320   |   6 -> 260   |   8 -> 184
// MEASURED in the web app running at 1920x1080 (getBoundingClientRect, not reading the CSS):
// .home-content-card = 212 x 322, first card at x=248, second at x=520. The previous values
// came from the tvOS grid and were wrong on both counts: height 318 (the "neat" 212 x 1.5 that
// the web does not use) and gap 24.
#define NV_CARD_W        212.0f
#define NV_CARD_H        322.0f
// 24, and the 60 that was here was a MEASUREMENT ERROR. The calculation "520 - 248 = 272 step,
// minus 212 of the card = 60" measured a state with the card EXPANDED by the focus; the resting
// step is another one.
//
// MEASURED in the reference app (com.nuvio.tv on the TCL, 1920x1080, gutter detection column by
// column): card 210, gutter 24.0 px in all the consecutive occurrences, step 234. The web's CSS
// agrees: `--home-track-gap: 24px` in `.home-layout-modern`. Two independent sources against an
// account made on top of the wrong state.
//
// Effect: from ~6.6 to ~7.8 posters per screen, and the row stops looking sparse, which was the
// opposite defect of what the old comment claimed to fix.
#define NV_CARD_GAP      24.0f
// Large editorial cards grow 6% when focused. The common gap was almost entirely consumed by the
// lateral expansion; this value keeps about 24px visible between the large cards even on focus.
#define NV_CARD_GAP_GRANDE 40.0f
// Step between rows: it was 48 (measured in the web app, 518->934). Owner, 14/10: "espacamento que
// nem a da foto" ("spacing like the one in the photo") (Apple TV reference): the wide gap between
// sections, the same breathing room as the Default layout (NV_PAD_FILEIRA_GAP).
#define NV_FILEIRA_GAP  80.0f

// LANDSCAPE POSTER (`modernLandscapePostersEnabled`). MEASURED in the web app with the preference
// on: `.home-poster-card.is-landscape` = 318 wide, frame 314x178.875 (16:9) with a 2px border around
// it -> box 318x182.9.
//
// Where the 318 comes from: the modern layout sheet defines
// `--home-landscape-poster-width: calc(var(--home-poster-width) * 1.5)` and
// `--home-landscape-poster-height: calc(... * 0.5625)` over the `--home-poster-width: 212px` of the
// modern layout itself (components.css:6462).
// It does NOT come from `posterCardWidthDp`: the inline variable that
// `buildModernHomeSizingStyle` writes (399x225 for 120dp) is overridden, and this was CHECKED on the
// running app: changing the variable to 300px did not move a single pixel of the card.
//
// The landscape row also tightens the vertical step: `--home-row-gap` drops from 32 to 24 in
// `.home-modern-landscape-posters` (components.css:6473).
#define NV_CARD_LAND_W   318.0f
#define NV_CARD_LAND_H   182.9f   // 178.875 de moldura + 2px de borda em cima e embaixo
#define NV_CARD_LAND_ART 178.875f
#define NV_FILEIRA_GAP_LAND 24.0f
// The caption of the landscape card stays INSIDE the frame: left/right 14, bottom 12, maximum width
// 76% of the card, over a gradient that covers 54% of the height.
#define NV_LAND_COPY_PAD  14.0f
#define NV_LAND_COPY_BASE 12.0f
#define NV_LAND_COPY_MAXW 0.76f
#define NV_LAND_VEU       0.54f

// Label below the poster (`posterLabelsEnabled`). `.home-poster-copy`: padding 8px 2px 0, fixed height
// `--home-poster-copy-height: 74px`, title 16/500 and subtitle 13/400 rgba(255,255,255,0.7).
//
// ATTENTION: in the MODERN layout the sheet hides this block: `.home-screen-shell.home-layout-modern
// .home-poster-copy { display: none }` (components.css:7334), and that is why the web's Settings screen
// does not even show the option when the layout is modern (`!isModernLayout` in settingsScreen.js:4050).
// The port draws the block when the preference is on; see the note in home.c.
// Casa (2026-12-15): owner, "the title under some cards is written in a normal font" and in the rows of big
// cards it could not be read: ONE line of 21/400, cut with an ellipsis. The block under the poster now
// ALWAYS reserves two lines of the name plus the genre line, in a medium weight, with a larger body on
// big posters (home.c, rotuloGrande). The height is fixed per row (it depends only on the row's card
// width, never on the item, the focus or the name arriving), and every row position comes from
// alturaTotalFil, which adds it, so the vertical scroll stays coherent.
#define NV_POSTER_COPY_LEAD    25.0f   // TXT_HERO_META (21/500), standard posters
#define NV_POSTER_COPY_LEAD_G  30.0f   // TXT_BODY (25/500), posters at least NV_POSTER_COPY_W_G wide
#define NV_POSTER_COPY_W_G     236.0f  // card width (before gfx_poster_k) from which the body grows
#define NV_POSTER_COPY_SUB_H   24.0f   // genre line (TXT_G18M) under the name
#define NV_POSTER_COPY_H   (NV_POSTER_COPY_PADT + 2.0f * NV_POSTER_COPY_LEAD + 2.0f + NV_POSTER_COPY_SUB_H)    // 84, was 74
#define NV_POSTER_COPY_H_G (NV_POSTER_COPY_PADT + 2.0f * NV_POSTER_COPY_LEAD_G + 2.0f + NV_POSTER_COPY_SUB_H)  // 94
// Casa (2026-12-15): the "episode" shape of Continue watching writes the title UNDER the closed card
// (home_continua.inc): 12 px gap + two lines of 24 Bold (lead 28) + 10 px margin. Was 48 (one line of 21).
#define NV_CW_EP_NOME_GAP  12.0f
#define NV_CW_EP_NOME_LEAD 28.0f   // TXT_W20_24B (24/600), was 21 px in 25
#define NV_CW_EP_NOME_H    (NV_CW_EP_NOME_GAP + 2.0f * NV_CW_EP_NOME_LEAD + 10.0f)
#define NV_POSTER_COPY_PADT 8.0f
#define NV_POSTER_COPY_PADX 2.0f

#define NV_POSTER_W      212.0f
#define NV_POSTER_H      322.0f
// The Top 10 reserves space below the poster for the genre label.
#define NV_TOP10_ROTULO   38.0f
#define NV_POSTER_NUM_W  118.0f   // band of the giant Top 10 numeral

// CORRECTED after a reference photo: on the Apple TV the metadata of the large card sits INSIDE the
// art, overlaid at the base over a dark veil, not below it. The title logo appears embedded in the
// key art itself.
// Measured by proportion in the photos: the large card takes ~40% of the screen width (~760px at 1920).
// And it is NOT 16:9: comparing the height in the Apple TV photo, the proportion is close to 3:2. As our
// source art is a 16:9 backdrop, the shader crops (cover) instead of stretching; without that the image
// distorts, which was exactly the defect that showed up in the first attempt.
#define NV_DESTAQUE_W    419.0f
#define NV_CW_PAD          18.0f
#define NV_CW_LOGO_W      230.0f   // Casa (2026-12-13): logo box on the Nuviofy card
#define NV_CW_LOGO_H       64.0f
#define NV_CW_BAR_H         4.0f
#define NV_CW_BAR_BOTTOM   10.0f
#define NV_CW_BADGE_PAD_X  14.0f
#define NV_CW_BADGE_PAD_Y   8.0f
#define NV_CW_BADGE_RADIUS  7.0f
#define NV_DESTAQUE_H    236.0f   // continue watching: 419 x 236
                                  // (16:9 -> 3:2 -> 4:3 -> +20%: each step was
                                  //  compared side by side on the TV)

// Panoramic editorial row "Destaques" (Highlights). This is the option that already existed; the 4:3
// format below is an addition and does not replace this card.
#define NV_DESTAQUE_EDITORIAL_H 320.0f
#define NV_DESTAQUE_EDITORIAL_W 568.0f

// Larger editorial variant, seen in the "For You - Movie" row: the card is almost square, but keeps 4:3.
// The frame uses cover to fill everything.
#define NV_DESTAQUE_QUADRADO_H 405.0f
#define NV_DESTAQUE_QUADRADO_W (NV_DESTAQUE_QUADRADO_H * 4.0f / 3.0f)

// Hero carousel: time on each art and duration of the crossfade.
#define NV_HERO_INTERVALO_MS  7000
// ERASE the old art, do NOT dissolve one into the other.
//
// MEASURED on the reference (screenrecord of the device, frames with timestamp, three hero changes on the
// home, RIGHT key on "Continuar assistindo"):
//   - the art stays intact until ~90 ms after the key (input latency);
//   - from there it ERASES, and reaches alpha 0 at ~450 ms after the key, that is ~330 ms of fade out;
//   - the screen is REALLY EMPTY (only the background) for a time that depends on loading: I measured
//     120 ms with the art cached and 780 ms without;
//   - the new art enters as a HARD CUT, in ONE SINGLE FRAME. In one of the changes the luminance of the
//     art region jumped from 20.5 to 93.1 between two consecutive frames (+72.5), and in the next 1.8 s the
//     recorder emitted not even one frame: nothing moved. There is no fade-in.
// There is no crossfade at any moment: the old art and the new one never appear together. There were 900 ms
// of blending, almost three times the time and the wrong shape.
#define NV_HERO_FADE_MS       220.0f
// REST BEFORE CHANGING THE HERO. The background only follows the focus after it has STOOD STILL for this time.
//
// Without this, crossing a row of 12 cards changed the hero 12 times: the art flickered at every step (the owner:
// "no outro aplicativo, se eu passar rapido pelos posteres, ele mantem a arte que estava ate eu parar no filme"
// "in the other app, if I go quickly through the posters, it keeps the art that was there until I stop on the
// film") and, worse, every change ASKED FOR A 1920 TEXTURE, ~8 MB each. Twelve of them in two seconds blew the
// cache budget and evicted exactly the posters on screen, which was the other complaint ("continua nao aparecendo
// todos os posteres", "still not all the posters show up"). Both were the same defect.
//
// 220 ms: above the repeat interval of a held D-pad (~130 ms on this TV), so crossing the row fires no change; and
// short enough that stopping on the card and seeing the background respond feels immediate.
#define NV_HERO_REPOUSO_MS    220
// CEILING OF THE WAIT FOR THE HERO ART, after the rest.
//
// The hero only changed when the new texture was ALREADY DECODED, and while waiting the OLD art stayed on screen.
// For 200 ms that is right: it avoids flickering while moving along the row. For three seconds it is a LIE: the card
// in focus is already another title and the hero still shows the previous one. It was issue #21, reported with a
// video: "the title that is focused and the hero image shown on screen don't match for a moment".
//
// Past this deadline the change happens anyway and the hero shows the PLACEHOLDER of the new title (desenhaPlaceholderHero),
// which already existed for the case of an item without art. A neutral placeholder of the CORRECT title is better than a
// perfect art of the WRONG title: the screen stops asserting something false, which is the real defect here; the slowness is
// only the cause.
//
// 400 ms: with the art cached, the change happens before that and the deadline is never reached; it only appears when there is
// network on the way. Added to the 620 ms rest between the focus stopping and the hero matching.
//
// 600 and not 400 since 19/09: MEASURED on the C9 after the scaled decode, the hero art coming from the network arrived at
// 405-415 ms, fifteen milliseconds AFTER the deadline. The neutral placeholder appeared for one frame and the art on top of it:
// the person saw a flicker on every focus. With 600 the same art enters directly, and the case "truly slow network" still
// switches to the placeholder.
#define NV_HERO_ESPERA_MS     600
#define NV_HERO_DOT           9.0f
#define NV_HERO_DOT_GAP      14.0f

// Typography (px at 1080p)
// tvOS type scale at 1080p (1pt = 1px). The weights come from the file: the TV only has Light and Regular of the LG font,
// so the bold is synthetic.
#define NV_FT_TITULO1    76
// 56 and not the 57 of the tvOS scale: today this style only serves `.library-page-title` and the empty-state titles of
// search and of the library, and the three measure 56 on the web. The header of the Apple title page, which was the owner
// of the 57, no longer exists in the port.
#define NV_FT_TITULO2    56
#define NV_FT_TITULO3    48
#define NV_FT_HEADLINE   38
// The small bodies are BELOW the tvOS table on purpose. The official scale assumes SF Pro, and Inter, which is the possible
// substitute here, is visibly wider: at the same body, the same sentence took 336px against 225px in the device capture.
// Keeping the official numbers would make the text blot of each card half again as large as the original. The titles stay
// at the official values, where the measure matched (cap 40 against 41).
#define NV_FT_BODY       25
#define NV_FT_CALLOUT    28
#define NV_FT_CAPTION    22
#define NV_FT_CAPTION2   21
#define NV_FT_MINI       15   // selo de classificacao (icone, nao texto)
// PLAYER bodies. They do not come out of the tvOS scale: they come out of the web app, which is the reference of this variant.
// The values are resolved for 1920x1080, which is where the app runs; in the CSS they are min(2.92vw,56px) and min(1.67vw,32px),
// and the TV always hits the ceiling. 56 does not become TITULO2 (57) nor 32 become HEADLINE (38) because the difference shows:
// the subtitle at 38 pushes the progress bar out of the place the web reserves for it.
// .home-row-title of the web: 26px, weight 600. The native one used HEADLINE (38), and that is what made the row title invade
// the card just below it.
// 33 and not 26. MEASURED by comparing the SAME string ("Top 100 Today - Filme") present in both captures: ink width 258 px
// in ours against 329 in the reference, height 25.2 against 32.0, a ratio of 1.27 on both axes. 26 x 1.27 = 33. The 26 came from
// the web's `.home-row-title`; the web and the TCL diverge here and the TCL wins, because it is the device.
#define NV_FT_ROW_TITULO 33
// .home-modern-hero-secondary: 18/600 na sessao logada.
#define NV_FT_HERO_SEC   18   // --modern-hero-secondary-size (212*0.085)
#define NV_FT_HERO_META  21   // --modern-hero-meta-size (212*0.1), peso 500
#define NV_FT_HERO_SIN   22   // original hero synopsis, peso 400
// DETAIL screen, measured on the running web app (getBoundingClientRect and getComputedStyle over .series-detail-shell),
// not read from the sheet.
#define NV_FT_DET_BOTAO  25   // .series-primary-btn (peso 600)
#define NV_FT_DET_META   25   // .series-detail-support e .detail-meta-row
#define NV_FT_DET_SIN    28   // era 26 (#477, sinopse pequena na TV)
#define NV_FT_DET_META2  23   // .detail-meta-row.secondary
#define NV_FT_PLR_TITULO 56   // .player-title
#define NV_FT_PLR_CORPO  32   // .player-subtitle e .player-time-label
// Top corner of the player. The clock and the "Termina as" come from the ATV block (components.css:15282), already converted
// to the 1920 canvas; the parental guide is not redone there and keeps the 22 of the base rule.
#define NV_FT_PG_RELOGIO 26   // .player-clock
// Side-sheet typography derives from one body size; text.c applies the readable floor.
#define NV_FT_SHEET_BODY 26
#define NV_FT_SHEET_TITLE (NV_FT_SHEET_BODY * 17 / 13)
#define NV_FT_SHEET_META (NV_FT_SHEET_BODY * 11 / 13)
#define NV_FT_PG_FIM     NV_FT_SHEET_META   // .player-ends-at
#define NV_FT_PG_ROTULO  22   // .player-parental-label
#define NV_FT_PG_GRAV    22   // .player-parental-severity
// Official leading (line spacing) of each style. Using the height that SDL_ttf returns is not the same thing: it varies with the
// accents of the line, so a paragraph gets uneven spacing line by line.
#define NV_LD_TITULO1    96
#define NV_LD_TITULO2    72
#define NV_LD_TITULO3    56
#define NV_LD_HEADLINE   46
#define NV_LD_CALLOUT    36
#define NV_LD_BODY       32
#define NV_LD_CAPTION    29
#define NV_LD_CAPTION2   30

// FOCUS RING, in pixels, for the WHOLE app. MEASURED on the reference: 4 solid px of pure white, no ramp, outside the element's box.
// It applies to the home card, episode card, detail button and keyboard key: one number. NV_DETW_ANEL was already 4 and was only
// applied on the detail screen.
#define NV_ANEL_FOCO      4.0f

// Explicit usable area of the home: the rail may vary, but the text and the focus never touch the right safe area.
#define NV_HOME_SAFE_RIGHT    NV_LEGACY_CONTENT_RIGHT
#define NV_HOME_TEXT_GUTTER   24.0f

// RESTING BUTTON SURFACE (pill, menu item, chip, settings line): #303030, the --focus-bg token of the reference, MEASURED on the TCL.
//
// THE NAME IS OUT OF DATE. Until 16/09/2026 this was the FOCUS color, with a ring in the highlight color around it, and the note here
// called "light pill with dark text" the wrong default. The owner, looking at the TV, decided the opposite: "os botoes quando
// selecionados ficar brancos com o texto preto, na sidebar tambem, e pode tirar o contorno, fica mais bonito fill do que contorno"
// ("the buttons when selected turn white with black text, in the sidebar too, and the outline can go: fill looks better than outline").
// So today: RESTING = this color; FOCUS = fill in the HIGHLIGHT COLOR (ajustes_acento, white by default) with dark text, WITHOUT a ring.
// The focus ring stays only where filling is not possible: poster, card with art, text field.
//
// Whoever still draws a ring on a button is behind this decision.
#define NV_COR_FOCO_R     0.188f
#define NV_COR_FOCO_G     0.188f
#define NV_COR_FOCO_B     0.188f

// Radii, as a fraction of the smaller side (the shader uses a normalized SDF)
// PANEL SCALE (proportion review, 30/09). Every side sheet and every panel over the player use the same
// numbers: screen margin, inner inset, control height (pill/tab), gap between controls and between lines,
// line radius in PIXELS (convert to a fraction of the height when drawing).
#define NV_FOLHA_MARGEM   24.0f   // from the sheet to the edges of the screen, on all three sides
#define NV_FOLHA_PAD      40.0f   // inset of the content inside the sheet
#define NV_FOLHA_RAIO     28.0f
#define NV_CTRL_H         56.0f   // pilula de acao e aba de filtro
#define NV_CTRL_VAO       12.0f   // entre pilulas/abas vizinhas
#define NV_LINHA_VAO      12.0f   // entre linhas/cartoes de uma lista
#define NV_LINHA_RAIO_PX  18.0f
#define NV_RAIO_CARD     0.055f
#define NV_RAIO_PILL     0.5f
#define NV_RAIO_BADGE    0.18f

// ISLAND MATERIAL: GLASS UI (02/10/2026, mockups in design/glass-ilha and design/ilha; full rules in
// DESIGN.md). Every panel is an island in the material of the clock island. The values live in the drawing
// of each screen (streams.c is the model); these are the ones they all repeat:
//   body    glass: gfx_vidro_folha (~80%)   solid: .071/.075/.086 at ~0.98
//   light   gfx_luz_canto weak at the top corner (~5% glass, ~4% solid)
//   shadow  GFX_SOMBRA short; NO outline; radius NV_FOLHA_RAIO
//   veil    screen behind the sheet: black 30% (glass) / 42% (solid)
//   focus   LINE = a surface one step lighter (glass white 12-14%, solid .17/.176/.204); BUTTON/CHIP = full
//           pill in the accent
//   chip    NV_CTRL_H, white 8% (solid .14/.148/.17); segmented: track white 5%, selected 12-14%
//   accent  only for state and the key element; quality logos all white
//   gradient only by shader with nv_dither (8-bit panel), never bands
//
// CLOCK ISLAND (ilha.h). Top at 36 px: inside the TVs' action safe area (5% of 1080 = 54 px for the TEXT; the pill
// starts before that, its text sits at ~50). Closed it measures 60 high; open for a notice, 64.
// TOP CHROME A27 (tvOS 27, glassdesign/brief.md 3a): avatar chip, top bar and clock island share one line: top 32,
// height 60, capsule radius 30, edges 64; the bar track wraps its 48 px tab capsules with a 6 px inset.
#define NV_CHROME_TOP      32.0f
#define NV_CHROME_H        60.0f
#define NV_CHROME_EDGE     64.0f
#define NV_CHROME_INSET     6.0f
#define NV_ILHA_Y          NV_CHROME_TOP
#define NV_ILHA_H          NV_CHROME_H
#define NV_ILHA_H_ABERTA   64.0f
#define NV_ILHA_MARGEM_D   NV_CHROME_EDGE   // from the right edge, when anchored to the right
#define NV_ILHA_REP_W     190.0f   // pilula em repouso (12 h AM/PM e a mais larga) + respiro
#define NV_ILHA_TEXTO_MAX 760.0f   // notice phrase: more than this, ellipsis

// Background: #0D0D0D. It was #252629 here, with the justification that "o quase-preto fazia os cards flutuarem no
// vazio" ("the near-black made the cards float in the void"), but the reference IS near-black: MEASURED #0D0D0D on the
// home of the TCL and #020202 on the scrolled home, and `--bg-color: #0D0D0D` in the web's CSS. The two sources agree.
//
// It is not cosmetic. With #252629 the placeholder of a card without art (#242429) sat at a distance of (1,2,0) from the
// background: contrast 1.0:1, that is, INVISIBLE. The posters "that did not appear" did appear: as rectangles of the exact
// color of the background. See NV_COR_ESQUELETO just below.
//
// IT IS NO LONGER CONSTANT, on purpose: with the "Dinâmica estilizada" theme (corviva.h) the background gains a breath of the
// hue of the art on the scene, and THIS is the point where all the screens paint it: the glClear of main.c, the gfx_cor of
// full-screen fills and, through the uFundo uniform of gfx.c, the ramps of the hero and of the detail, which dissolve the art
// in THIS color. Outside the stylized theme the vector is exactly 0.051, the number it always was. Do not use these three in a
// static initializer: they are read per frame.
extern float nv_cor_fundo_viva[3];   // corviva.c
#define NV_COR_FUNDO_R   (nv_cor_fundo_viva[0])
#define NV_COR_FUNDO_G   (nv_cor_fundo_viva[1])
#define NV_COR_FUNDO_B   (nv_cor_fundo_viva[2])

// Surface of a CARD WITHOUT ART (#2C2C2C). MEASURED on the reference, which draws it solid in the exact box of the card while the
// image does not arrive: luminance ~22x that of the background, impossible not to see. It is what makes "loading" read as loading
// rather than as broken.
#define NV_COR_ESQUELETO_R 0.173f
#define NV_COR_ESQUELETO_G 0.173f
#define NV_COR_ESQUELETO_B 0.173f

// Focus: scale 1.05-1.10x in the HIG. We use 1.09 on the card.
// The focus scale is DERIVED from the official Top Shelf tables, which publish focused and unfocused size: the 2:3 poster and the
// square grow ~14%, the 16:9 card grows ~9%. I used 9% for everything, which left the poster under-scaled.
#define NV_FOCO_ESCALA   0.09f    // cards 16:9
#define NV_FOCO_ESCALA_P 0.14f    // posters 2:3 e circulos
// The focused item also RISES, it does not just grow: on tvOS it lifts toward the viewer and the shadow falls below it. Without the
// offset, scale and shadow together read as "the image swelled", not as "this item came forward".
#define NV_FOCO_LIFT      8.0f
// Shadow of the focused item. Numbers from third-party reimplementations of the tvOS effect (Apple does not publish its own): radius
// 25px, offset 16px downwards, black at 30%. The vertical offset matters more than it seems: a centered shadow reads as a halo, a
// dropped shadow reads as a lifted object.
#define NV_FOCO_SOMBRA   25.0f
#define NV_SOMBRA_DY     16.0f
#define NV_SOMBRA_ALFA   0.30f

// Springs: stiffness used in anim_mola(). ~250-350ms to settle, no overshoot.
// Gaining focus is faster than losing it: an asymmetry that Apple declares in the HIG ("focusing animations should be prominent,
// unfocusing subtler"). With the same stiffness in both directions the navigation has a uniform weight that does not exist on the
// device.
// FOCUS RING: MEASURED on the reference: it does not fade, it JUMPS.
//
// I tracked the white edge of the focused card frame by frame. On the first frame drawn after the key (16-49 ms) the ring is already
// on the new card at full white, and the web app's sheet declares 120 ms `ease` for focus/border. The 13.0 / 8.5 that were here gave
// 230 ms and 350 ms to reach 95%: double and triple. 25.0 closes 95% in 120 ms, which is the measure. The focus/unfocus asymmetry that
// was here came from the tvOS HIG, not from this interface: in the reference both sides take the same time, and with different times
// there is a moment with TWO rings on the screen, which the reference never shows.
#define NV_MOLA_FOCO     25.0f    // entrando no foco  (95% em 120ms)
#define NV_MOLA_DESFOCO  25.0f    // saindo dele       (mesmo tempo: ver acima)
#define NV_MOLA_SCROLL    8.0f
// How long the detail page waits, settled and at the top, before swapping the art for the muted trailer (trailer.h). Time to read the
// title and the synopsis.
#define NV_TRAILER_ESPERA_MS 2500
// Deadline for the automatic trailer of the detail page to produce `playing` before the page gives up on the source and tries the next
// one (Apple -> YouTube). Measured on the Tizen 10 emulator: the media playlist of an Apple variant plays in 1.1 to 3.2 s; the whole master
// took 10.5 s. 8 s covers the worst good case with room for the network of a TV without waiting forever.
#define NV_TRAILER_PREPARA_MS 8000
// On the home hero the WAIT before opening is an adjustment ("Espera do trailer no destaque", ajustes_trailer_hero_espera_ms: 0.2 to 10 s,
// default 2.2 s; it was a fixed 1200). Once it expires, Apple still gets this short window before the YouTube fallback, counted from the
// wait: waiting four seconds made the hero look frozen on the Samsung, and the total window stays finite so that the rotation never
// depends on the network.
#define NV_TRAILER_HERO_JANELA_MS 2000
// After creating the element, we hold the card while it prepares. If the network/browser does not produce `playing` within this deadline,
// the art comes back and the carousel may move on to the next title. 5000 and not 3500: on the Tizen 10 emulator the 1916 px variant from
// Apple gave `playing` in 3.3 s and the C only saw the state 0.7 s later (+4.0 s from trailer_abrir): with 3.5 s the hero gave up on the
// Apple that was already arriving and fell back to YouTube, which fails on the TV (#82/#86).
#define NV_TRAILER_HERO_PREPARA_MS 5000
// Each source gets its own preparation deadline. The ceiling is explicit, beyond the wait of the setting: resolution (2 s) + Apple (5 s) +
// YouTube (5 s) = 12 s, even if Apple fails at the last instant of the window and the fallback needs to prepare.
#define NV_TRAILER_HERO_MAX_TOTAL_ESPERA_MS (NV_TRAILER_HERO_JANELA_MS + 2 * NV_TRAILER_HERO_PREPARA_MS)
// The enlargement of the trailer became a setting ("Proporção do trailer", ajustes_trailer_zoom).
// Frequency (rad/s) of the 2nd-order spring that rolls the home rows. It uses the k of the TAIL measured in the reference's slide (~12.5 /s);
// 11.5 is the value that makes the whole curve match, because in this spring the tail is only half of the adjustment:
// p(t)=1-(1+wt)e^-wt crosses the half at 1.678/w = 146 ms with w=11.5, and the measured one was ~145 ms. See anim_mola2() in anim.h for why
// the spring was changed.
#define NV_MOLA2_SCROLL  11.5f
#define NV_MOLA_TELA      9.0f
// Opening the detail's SECTIONS PAGE. MEASURED in the web app's sheet: `.series-detail-shell.detail-scrolled .series-detail-backdrop` goes to
// `opacity: 0.15` in 0.8s cubic-bezier(0.4, 0, 0.2, 1). exp(-3.8*0.8) = 0.05, that is 95% of the way in 800ms. With NV_MOLA_TELA (9.0) the spring
// settles in ~330ms and the art fades in a blink, which is less than half the web's time.
#define NV_MOLA_PAGINA    3.8f

// Detail screen: a CARD of the art covering almost everything, with the home showing through the frame. The card's flight uses NV_MOLA_TELA,
// slower than the focus spring on purpose: a screen change is a bigger movement, and at the focus stiffness it would become a cut.
// MEASURED on the Apple app's video: the central card takes ~88% of the width and ~94% of the height. The SIDE margin is large on purpose: it is
// through it that the neighboring cards appear, ~95px on each side. With a small margin the card becomes full screen and the slide stops looking
// like a card change: it looks like a frame change in a film, which is exactly what the owner saw in the first version.
// MEASURED by homography rectification of a device frame (the TV screen mapped to exactly 1920x1080; validation: the center of the card fell at
// 957 of the 960 expected). Card 1674x?? with a side margin of 120 and a top margin of 38, and it has NO bottom margin: it is cut off by the base of the screen.
// ---------------------------------------------------------------------------
// DETAIL screen: FULL-BLEED layout of the web app.
//
// Everything MEASURED on the web app running at 1920x1080, with the title "The Whisper Man" open (getBoundingClientRect). What existed here before
// (a card with a 120px frame, a neighbors carousel, three zoom levels) is the Apple TV app's pattern, and not this variant's. The web has no card:
// it has the backdrop covering 1920x1080 at (0,0), the horizontal vignette on top, and ONE column of content anchored at the base.
//
//   .detail-hero-section   padding 0 96 32 72, justify-content: flex-end
//   .series-detail-logo    261x104 at (72, 445)   [fixed height 104, max-w 710]
//   .series-detail-actions 1752x108 at (72, 589), padding 6, gap 24
//     .series-primary-btn  298x96  at (78, 595)  radius 64, font 25/600
//                          side padding 48, icon-text gap 16, icon 36
//     .series-circle-btn   84x84   at (439|586|734, 601)  radius 999, bg #222
//   .series-detail-support 1040x36  at (72, 727)  font 25/400 rgb(179,179,179)
//   .series-detail-descr.  1040x117 at (72, 787)  font 26/400 white, lh 39
//   .detail-meta-stack     1752x120 at (72, 928)  gap 16
//     .detail-meta-row     y=928 h=49, font 25/400 rgb(179,179,179);
//                          genres on the left, YEAR pushed to the right (1824)
//     .detail-meta-row.sec y=1003 h=45, font 23/400 WHITE; duration and countries
//
// The spaces between blocks (30, 24, 24) are CSS margins and not layout leftovers: with a shorter synopsis the web shrinks from the base,
// because the column is flex-end. That is why here too it stacks FROM BOTTOM TO TOP.
#define NV_DETW_X          72.0f   // coluna de conteudo
#define NV_DETW_DIR      1824.0f   // borda direita util (1920 - 96)
#define NV_DETW_BASE     1048.0f   // base do bloco (1080 - 32 de padding)
// 104x710 was the MEASURED value in the web app (.series-detail-logo 261x104 at 72,445), but that measure came from a narrow window. On the
// 1920 screen the title art took a quarter of the width, and the owner pointed it out side by side with his reference, where it takes more than
// two thirds. 200x1000 doubles the size without letting the logo dominate the text column below it.
//
// DELIBERATE DIVERGENCE from the web measure, and not an oversight.
#define NV_DETW_LOGO_H    200.0f
#define NV_DETW_LOGO_MAXW 1000.0f
#define NV_DETW_LOGO_GAP   40.0f   // base of the logo to the top of the action line
#define NV_DETW_ACOES_H   108.0f   // inclui os 6px de padding do anel de foco
#define NV_DETW_BTN_H      96.0f
#define NV_DETW_BTN_PADX   48.0f
// 34 and not the 16 that the flex `gap` declares. MEASURED in both states: the icon starts at 126 and the label at 196, and the icon is 36 wide:
// 34 is left over. The sheet lies here, as it lied in the body of the player's title.
#define NV_DETW_BTN_GAPI   34.0f   // icone -> rotulo
#define NV_DETW_BTN_ICONE  36.0f
#define NV_DETW_CIRC       84.0f
// The buttons stay in FLOW, with 63px between one and the other. The x=439/586/734 positions that were here are not constants: they are what the
// arithmetic gives when the label is "Reproduzir" and there is no secondary button. Measured on two different screens (Whisper Man logged out, Silo
// logged in): in both the gap between neighboring buttons is 63, and the primary changes width with the label: "Retomar T2E3" takes 334 instead of
// 298, and everything to the right moves along with it.
#define NV_DETW_BTN_GAP    63.0f
#define NV_DETW_ANEL        4.0f   // box-shadow 0 0 0 4px #fff do item focado
#define NV_DETW_GAP_ACOES  30.0f   // acoes -> "Diretor:"
#define NV_DETW_GAP_SUP    24.0f   // "Diretor:" -> sinopse
#define NV_DETW_GAP_SIN    24.0f   // sinopse -> pilha de meta
#define NV_DETW_TEXTO_W  1040.0f   // largura de sinopse e linha de apoio
#define NV_DETW_LD_SUP     36.0f   // line-height da linha de apoio
#define NV_DETW_LD_SIN     39.0f   // line-height da sinopse
#define NV_DETW_SIN_LINHAS    3    // 117 / 39
#define NV_DETW_META_GAP   26.0f   // gap 16 + margin-top 10 da segunda linha
// Resume line, only when the title has progress. MEASURED in the logged-in session (Silo, 45%): 1720x37 at (72,633), font 22.66/400
// rgba(255,255,255,0.82), between the action line and the support line.
#define NV_DETW_RETOM_H    37.0f
#define NV_DETW_GAP_RETOM  22.0f   // acoes -> retomada (633 - 611)
#define NV_DETW_LD_META    35.0f
#define NV_DETW_LD_META2   31.0f
#define NV_DETW_META_SEP   24.0f   // flex gap, on both sides of the dot

// ---------------------------------------------------------------------------
// SEARCH screen: MEASURED in the web app running (owner's profile, 1920x1080).
//
// The port had a 6x7 GRID KEYBOARD on the left and a grid of results on the right. The web has no keyboard at all: it has a wide text field at the
// top (the TV's system opens its keyboard) and the results come in horizontal ROWS, one per addon catalog, with the title and the origin below it.
//
//   .search-header        y=22  h=110, padding 0 104
//     .search-discover-btn 110x110 at (104,22)  bg #222, border 1px #333, radius 22
//     .search-voice-btn    110x110 at (262,22)  -> step 158 (gap 48)
//     .search-input-field  1396x110 at (420,22) bg #222, radius 22, 34/500,
//                          padding 0 32; focused: border #f5f5f5 and
//                          box-shadow 0 0 0 2px rgba(245,245,245,.22)
//   .search-empty-state   y=148 h=400, centered: icon 136 at y=220.5,
//                          title 56/600 at y=378.5, support 24/400 at y=446.7
//   .search-results-row   title 48/600 lh 51.84; subtitle 20/400 rgb(179)
//                          with margin-top 4; track 88.3 below the title
//     .search-result-card  248 wide, poster 248x372 radius 22 border 2px
//                          name 28/500 lh 33.6 (margin-top 8)
//                          date 20/400 rgb(179) (margin-top 4)
//                          horizontal step 280 (248 + 32)
//   step between rows 562.4
#define NV_BUSCA_HEAD_Y     22.0f
#define NV_BUSCA_HEAD_H    110.0f
#define NV_BUSCA_BTN       110.0f
#define NV_BUSCA_BTN_GAP    48.0f
#define NV_BUSCA_BTN_ICONE  54.0f
#define NV_BUSCA_RAIO       22.0f
#define NV_BUSCA_CAMPO_PADX 32.0f
#define NV_BUSCA_VAZIO_Y   148.0f
#define NV_BUSCA_VAZIO_ICO 136.0f
#define NV_BUSCA_VAZIO_TIT 378.5f
#define NV_BUSCA_VAZIO_SUB 446.7f
#define NV_BUSCA_ROW_SUB    55.8f   // top of the title -> top of the subtitle
#define NV_BUSCA_ROW_TRILHO 92.3f   // top of the title -> top of the cards
#define NV_BUSCA_ROW_PASSO 562.4f
#define NV_BUSCA_CARD_W    248.0f
#define NV_BUSCA_CARD_PASSO 280.0f
#define NV_BUSCA_POSTER_H  372.0f
#define NV_BUSCA_NOME_GAP    8.0f
#define NV_BUSCA_DATA_GAP    4.0f

// ---------------------------------------------------------------------------
// LIBRARY screen: MEASURED in the web app running.
//
// The port had three centered tabs ("Minha Lista", "Comprados", "Generos") and a grid of 6 columns of 212. The web has: the title on the left
// with an origin badge on the right, TWO mode pills ("Salvos" / "Nuvem") and TWO wide selectors ("Tipo" and "Ordenar"), and only then the grid.
//
//   .library-main       padding 48 96 64 -> content at x=96, y=48, width 1728
//   .library-page-title 56/600, letter-spacing 1px, at (96,48)
//   .library-page-source 28/500 rgb(128,128,128) ls 4px, right-aligned (1824)
//   .library-view-mode-row y=136 h=56, gap 16: pills 150x56 radius 999,
//                        14/24 padding, 21/400; chosen bg #303030 border
//                        2px #fff; the others bg #222 border 2px #333
//   .library-picker-row  y=212 h=110: two selectors 840x110 at x=96 and x=984,
//                        radius 36, padding 18/28; focused bg #303030 border 1px
//                        #fff, the others bg #222 border 1px rgba(255,255,255,.1)
//     .library-picker-title 19/500 rgb(128,128,128) ls 0.45 lh 24
//     .library-picker-value 30/500 white ls 0.3 lh 40, margin-top 4
//   .library-empty-state y=354, padding-top 38, gap 18: title 46/500 lh 49.68,
//                        support 28/400 rgb(179,179,179) lh 35
//   .library-grid       6 columns of 268 (auto-fill over a minimum of 252 in 1728,
//                        with 24 gutter), poster 2:3 = 268x402 radius 24 with a
//                        4px border INSIDE, title 32/500 lh 1.18 at 16 from the
//                        poster; row step 487.8 (455.8 + 32)
#define NV_BIB_X            96.0f
#define NV_BIB_Y            48.0f
#define NV_BIB_W          1728.0f
#define NV_BIB_DIR        1824.0f
#define NV_BIB_MODO_Y      136.0f
#define NV_BIB_MODO_W      150.0f
#define NV_BIB_MODO_H       56.0f
#define NV_BIB_MODO_PASSO  182.0f
#define NV_BIB_PICK_Y      212.0f
#define NV_BIB_PICK_W      840.0f
#define NV_BIB_PICK_H      110.0f
#define NV_BIB_PICK_PASSO  888.0f
#define NV_BIB_PICK_RAIO    36.0f
#define NV_BIB_PICK_PADX    28.0f
#define NV_BIB_PICK_PADY    18.0f
#define NV_BIB_VAZIO_Y     354.0f
#define NV_BIB_GRADE_Y     354.0f
#define NV_BIB_COLUNAS         6
#define NV_BIB_CARD_W      268.0f
#define NV_BIB_CARD_GAP     24.0f
#define NV_BIB_POSTER_H    402.0f
#define NV_BIB_POSTER_BORDA  4.0f
#define NV_BIB_TIT_GAP      16.0f
#define NV_BIB_LINHA_PASSO 487.8f
// `.library-grid-card.focused { transform: scale(1.02) }` with origin at the top: it is the ONLY focus scale left on any screen of this app,
// and it comes from the web: the others came from the tvOS Top Shelf tables and were removed.
#define NV_BIB_FOCO_ESCALA  0.02f

#define NV_DET_MARGEM_X  120.0f
#define NV_DET_MARGEM_Y   38.0f
#define NV_DET_PAD        44.0f   // measured: text 44px from the card's edge
#define NV_DET_BOTAO_H    70.0f   // medido: pilula 254x70, raio = h/2
#define NV_DET_BASE      163.0f   // measured: end of the button to the base of the screen
// Height of the title logo. Matches the ink height measured in the reference (cap 83px), with room for the letters that descend.
#define NV_LOGO_H        104.0f
#define NV_LOGO_MAX_W    620.0f
// In the page header the logo appears smaller than on the card: there it is the screen's label, not the protagonist.
#define NV_LOGO_CAB_H     62.0f
#define NV_LOGO_CAB_MAX_W 420.0f
// Logo inside the home's feature card, at the size of the unfocused card. It grows together with the card, otherwise the title "detaches"
// from the art when it gains focus.
#define NV_LOGO_CARD_H    54.0f
// How much the art LAGS inside the frame during the slide, as a fraction of the texture. 0 = art glued to the frame (looks like a single
// panorama passing); 0.12 = the window runs over it and the art almost stays: the effect of the fair's panel where the person puts their
// face in and the picture changes.
#define NV_DET_PARALLAX  0.12f
// How much the art grows when it becomes the stretched page background, and how much it darkens. Together they turn it from a photo into a color field.
#define NV_DET_ZOOM_FUNDO  1.35f
#define NV_DET_ESCURO_FUNDO 0.62f
// Mipmap level sampled in the page background: the higher, the blurrier. Measured: in the page background NO structure smaller than ~250px
// survives, it is practically a gradient of blotches. Bias 5.5 kept too much detail.
#define NV_BLUR_PASSO       2.4f   // gaussian step, in texels of the target
// Memory ceiling of the textures. The TV has a quota, and real art is large: a 1920x1080 backdrop takes 8 MB once decoded.
// 72 MB was the ceiling put in place after a "double free", but that overflow came from the cache having NO ceiling at all (it went past 104 MB
// and kept growing), not from 96 being too much. With the dynamic catalog there are ~48 titles x 2 images, and at 72 the cache lived pressed
// against the limit (measured: 70.7 MB with 46 textures), evicting and reloading non-stop: 12 to 15 jank frames per second during navigation.
//
// THIS IS THE DEFAULT when the device's RAM cannot be read (Mac without /proc, Tizen without navigator.deviceMemory). With a reading, the number
// is decided at startup (orcamentoMB in tex_cache.c: 48/64/96/128/192 MB by MemTotal band on the LG; 64/96/128 by deviceMemory on the Tizen),
// because a webOS 3 from 2016 and a C3 with 3 GB do not fit under the same ceiling. MEASURED on the C9 on 16/09/2026: the home needs 40-47 hot
// textures, 44-50 MB; at 96 MB each focus brought in an 8.3 MB hero and evicted twelve posters. The Tizen stays at 96 because there the heap is
// fixed at 256 MiB and the disk and RAM cache (see tex_cache.c).
#define NV_TEX_ORCAMENTO_MB 96
// Sections of the title page.
#define NV_ABA_W          236.0f   // medido
#define NV_ABA_H           63.0f   // medido; capsule (raio = h/2)
#define NV_ABA_PITCH      277.0f   // medido: texto a texto
// Measured: thumbnail 410x228, text BELOW it, from the base of the thumbnail to the label "EPISODIO n" 18px, and from the end of the text to the
// next header 143px.
#define NV_EP_H           512.0f   // miniatura + rotulo + titulo + 5 linhas + data
#define NV_EP_THUMB_GAP    18.0f
#define NV_AVATAR         168.0f
// Tracking: on tvOS it is SLIGHTLY POSITIVE on the small bodies (+0.4px) and practically zero on the large titles: the opposite of the
// tightening reflex that comes from web design. The page header is the exception: it is uppercase and spaced on purpose, and you can see that
// in the device photo.
#define NV_TRACKING_CAB     9.0f   // measured against the device capture
// Vertical spacings MEASURED on the expanded page.
// 64 and not 84: the measured value (84) is where the ink of the capitals starts, and the text drawing starts from the top of the line box, about
// 20px above that.
#define NV_PG_TOPO         64.0f
#define NV_PG_TIT_ABAS     82.0f   // base of the title to the top of the tabs
#define NV_PG_SEC_CARDS    22.0f   // section header to the top of the cards
#define NV_PG_ENTRE_SEC   143.0f   // end of a section to the header of the next one
#define NV_ONDE_W         420.0f
#define NV_ONDE_H         106.0f
#define NV_SOBRE_H        150.0f
#define NV_DET_GAP        35.0f   // medido: gutter entre cartao e vizinho
// How much the card overshoots its final size before settling. Without this overshoot the opening looks like it "appears bigger"; with it, it
// looks like it comes forward.
#define NV_DET_ESTOURO   0.035f

#endif

