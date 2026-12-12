// Card with the 1.1 NEW FEATURES: seven pages, one per topic.
//
// WHY IT EXISTS: 1.1 is not "one more screen". It brings the Agenda, the Library lists,
// the panels of the title page, the Social consent question and the update through the
// app itself. Alongside that, it touches things that depend on the DEVICE: what each
// coloured button does (or does not do) on each remote, what the Tizen package cannot do,
// what changes with and without the Homebrew Channel, and how far this binary reaches on
// webOS 3, 4 and 5+. The owner asked for all of it at once: "a modal when entering the
// app saying about the new 1.1 update, explaining everything, remembering the difference
// in buttons".
//
// SIBLING OF recintro.c AND novidades.c: same anatomy (central card over the home, figure
// on the left, four feature lines on the right, a marker file in the data folder, left and
// right move between pages, and SEVEN dots, not three, say where the person is). Whoever
// has seen one of the others knows how to read this one without learning anything.
//
// SEVEN PAGES AND NOT ONE LONG ONE. The rule is that of recintro.c taken seriously: a TV
// card is read standing up, and a page that needs more than four lines became a leaflet.
// Each page here answers ONE question ("what is the Agenda?", "what does the yellow button
// do?"), and the one that would not fit in four lines was cut, not squeezed.
//
// OK ADVANCES, and it only closes on the LAST one: the same decision as recintro.c, for the
// same reason. On a multi-page card an OK that closes is a trap, because the most natural
// gesture on the remote would wipe six screens the person would never know existed. Back
// closes at any point; nobody is forced to read everything.
//
// THE MARK IS BY CONTENT, not by version. "novidades-11.txt" covers THIS round. It neither
// reuses nor overwrites "novidades-guia.txt": whoever saw the TV Guide card does not see
// that one again, and whoever never saw either of the two gets only this one.
//
// NO FIGURE IS AN IMAGE. There is no SVG renderer in this app (see gfx.h), and the texture
// budget already sits against the ceiling on the owner's TV (tex_cache.c). So each page
// draws a MINIATURE of the real screen with that screen's primitives: the timeline comes
// out with the axis, the node and the numeral of agendaui.c; the quality curve comes out
// with the SAME technique as serieaud.c (the shader has no rotation, so a polyline is a
// sequence of vertical rectangles); the progress bar comes out with the track and the fill
// of atualizacao.c; and the labels inside the miniatures are the i18n keys those screens
// already use ("Exibição", "Lista", "Atualizar agora"), never new text, so the figure
// cannot diverge from the screen in another language.
//
// EVERY CLAIM ABOUT THE DEVICE WAS CHECKED IN THE CODE BEFORE BEING WRITTEN, and those that
// did not pass the test were left out. Where the source is:
//   red button       registro.c:26 (scancode 486) and tools/tizen-shell.html:546
//                    (403 becomes a synthetic F9). registro.c:19-24 says that the
//                    ARRIVAL of the key on LG was never confirmed, so page 6 says that
//                    instead of promising.
//   green button     only exists in the Tizen shell (tizen-shell.html:522), and it never
//                    reaches the C. On LG there is no scancode 487 in src/.
//   yellow button    registered on Tizen (tizen-shell.html:349) and WITH NO HANDLER
//                    anywhere. It does nothing on either.
//   blue button      NV_SCANCODE_BLUE 489 (layout.h:87): app.c:405, app.c:460,
//                    player.c:1285, guia.c:575. On Tizen, what does this is CH+
//                    (tizen-shell.html:529), and salvosintro.c:296 already writes
//                    "CANAL +" under __EMSCRIPTEN__.
//   no root          atualizacao.c:266-272: the app writes with uid 5152,
//                    /usr/bin/luna-send is rwx------ root, and what is left is
//                    luna-send-pub talking to the Homebrew Channel. It is the channel
//                    that downloads the 36 MB, not us (atualizacao.c:273).
//   no installer     temInstalador() (atualizacao.c:349) opens the appinfo.json of
//                    hbchannel; without it the card loses its buttons and keeps only
//                    the address (atualizacao.c:536).
//   Tizen            AT_INSTALA 0 (atualizacao.c:70): there the card is always just a
//                    notice; no HDR/Dolby badge (video_tizen.c:846) and no zoom that
//                    cuts the black bar (video_tizen.c:68).
//   webOS 3/4/5+     README.md:19-99. The 4 is MEASURED (C9, 60 fps); the 5+ is REPORTED
//                    by whoever has one (issue #26, B4 of 2024); the 3 is a separate
//                    package from the webos3 branch. UPDATED on 16/09: the README still
//                    says "nobody here has a webOS 3", which remains true, but it is NO
//                    LONGER the only evidence: a tester ran it on a 3.4.3 and reported,
//                    and four pre-releases (exp.1..exp.4) came out of what he found. That
//                    is why this page's line says "reported", the same level as webOS 5+,
//                    and not "experimental": both cases are the same thing, it works on
//                    someone else's device, not on mine. What nobody here has is the
//                    device. Page 7 uses these three words on purpose.
//
// WHAT DID NOT GO IN, because it could not be confirmed: any performance number beyond the
// C9, and the promise that red opens the panel on an LG.
#include "novidades11.h"
#include "agendaui.h"
#include "dados.h"
#include "ajustes.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "idioma.h"
#define NV_ESCALA_TELA_ATIVA   // measures by the screen of the active factor (escala.h)
#include "escala.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N11_ARQ "novidades-11.txt"

// Same geometry as novidades.c and recintro.c: the family of announcements is recognisable
// from afar, and whoever has seen one knows where to look on this one.
#define N11_W        1440.0f
#define N11_H         800.0f
#define N11_X        ((NV_TELA_W - N11_W) * 0.5f)
#define N11_Y        ((NV_TELA_H - N11_H) * 0.5f)
#define N11_PAD        64.0f
#define N11_FIG_W     560.0f
#define N11_TXT_X     (N11_X + N11_PAD + N11_FIG_W + 56.0f)
#define N11_TXT_W     (N11_X + N11_W - N11_PAD - N11_TXT_X)
#define N11_FEAT_H    124.0f
#define N11_FEAT_ICO   64.0f
#define N11_ABRIR_MS  280.0f
#define N11_FECHAR_MS 160.0f
#define N11_PAG_MS    170.0f
#define N11_PAGINAS       7

static int   aberto, decidido, pagina, sentido;
static float entrada, passo = 1.0f;

int novidades11_aberto(void) { return aberto; }

// Writes the mark. Without a writable folder this is a no-op and the card comes back on the
// next startup; it is honest, and dados.c already said in the log why there is no folder.
// Same choice as novidades.c and recintro.c.
static void marcarVisto(void) { dados_gravar(N11_ARQ, "1\n"); }

void novidades11_abrir(int pag) {
  aberto = 1;
  decidido = 1;
  pagina = (pag < 0 || pag >= N11_PAGINAS) ? 0 : pag;
  sentido = 0;
  passo = 1.0f;
  entrada = 1.0f;
}

void novidades11_primeira_vez(void) {
  char *s;
  if (decidido) return;
  decidido = 1;
#ifdef NV_NUVIOFY
  // Casa (2026-12-12): no inherited release-notes card opens by itself in Nuviofy
  // (they describe the original app and carry its donation links). Still reachable
  // from Settings.
  return;
#endif
  s = dados_ler(N11_ARQ);
  if (s) { free(s); return; }
  aberto = 1;
  pagina = 0;
  sentido = 0;
  passo = 1.0f;
}

static void fechar(void) {
  aberto = 0;
  marcarVisto();
}

static void ir(int d) {
  int nova = pagina + d;
  if (nova < 0 || nova >= N11_PAGINAS) return;
  pagina = nova;
  sentido = d;
  // WITH REDUCED ANIMATIONS THE PAGE SWITCH IS ABRUPT. The slide exists to say "you moved";
  // whoever turns animation off still knows it from the dots in the footer, and content that
  // appears shifted and half transparent is exactly what that setting asks to avoid.
  passo = ajustes_animacoes_reduzidas() ? 1.0f : 0.0f;
}

void novidades11_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_LEFT)  { ir(-1); return; }
  if (k == SDLK_RIGHT) { ir(+1); return; }
  // OK ADVANCES UNTIL THE LAST, and there it closes. See the note at the top.
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (pagina < N11_PAGINAS - 1) ir(+1);
    else fechar();
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    fechar();
    return;
  }
  // UP/DOWN are swallowed: there is nothing to focus, and leaking the key to the home would
  // move its focus under the card. Same rule as novidades.c.
}

void novidades11_atualizar(float dt, Uint32 agora) {
  (void)agora;
  if (passo < 1.0f) passo = anim_rampa(passo, 1.0f, dt, N11_PAG_MS);
  if (!aberto && entrada < 0.002f) { entrada = 0.0f; return; }
  if (ajustes_animacoes_reduzidas()) { entrada = aberto ? 1.0f : 0.0f; return; }
  entrada = anim_rampa(entrada, aberto ? 1.0f : 0.0f, dt,
                       aberto ? N11_ABRIR_MS : N11_FECHAR_MS);
}

// --- PRIMITIVES ---------------------------------------------------------------
//
// The polyline is the SAME TECHNIQUE as serieaud.c: the shader has no rotation, so a sloped
// stretch becomes a sequence of overlapping vertical rectangles. Copied and not called from
// there because there it is `static` and lives together with the real panel, and this
// miniature must not be able to break that file.
// THE QUALITY ARC CURVE: smooth and continuous; the two words cost different things.
//
// CONTINUED: the previous version drew each stretch as a STACK OF UP TO 10 horizontal
// rectangles. Ten steps to cover a 60 px drop are 6 px steps, and at 3 metres that does not
// read as a line: it reads as a staircase. The owner saw it in the capture. Here the step is
// 1 px in x, and each sample is a rectangle that goes from this sample's y to the next one's
// y: with a 1 px step the steps disappear inside the stroke's own thickness.
//
// SMOOTH: even with a 1 px step, joining the points with STRAIGHT LINES leaves a beak at each
// episode. Catmull-Rom passes exactly through the points (it is not an approximation, unlike
// Bezier: episode 4's note is still drawn at the height of episode 4's note) and arrives at
// them with the tangent given by the neighbours, so the beak becomes an inflection. At the
// ends the point is mirrored, otherwise the curve enters and leaves straight and the first and
// last rises differ from the middle ones.
//
// THE `alt` IS NOT WHAT DECIDES THE COST: it is ~330 rectangles per curve, all gfx_cor with no
// texture, and the C9's image panel already measures fill cost as the scarce resource. If this
// ever weighs, the place to save is the step (2 px still reads as a line), not the number of points.
static float cr1(float p0, float p1, float p2, float p3, float t) {
  float t2 = t * t, t3 = t2 * t;
  return 0.5f * ((2.0f * p1) + (-p0 + p2) * t +
                 (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                 (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

static void curva(float x0, float passoX, const float *ys, int n, float esp,
                  float r, float g, float b, float a) {
  float largura = passoX * (float)(n - 1);
  int amostras = (int)largura, k;
  float ant = ys[0];
  if (n < 2 || amostras < 2) return;
  for (k = 1; k <= amostras; k++) {
    float u = (float)k / (float)amostras * (float)(n - 1);
    int i = (int)u;
    float t = u - (float)i, yv;
    int i0, i3;
    if (i > n - 2) { i = n - 2; t = 1.0f; }
    i0 = i - 1; i3 = i + 2;
    // ESPELHAR a ponta em vez de repetir o extremo: repetindo, a tangente de
    // entrada nasce zero e o primeiro trecho sai horizontal.
    yv = cr1(i0 < 0 ? 2.0f * ys[0] - ys[1] : ys[i0], ys[i], ys[i + 1],
             i3 > n - 1 ? 2.0f * ys[n - 1] - ys[n - 2] : ys[i3], t);
    { float cx = x0 + (float)(k - 1) / (float)amostras * largura;
      GfxRect s = { cx, (ant < yv ? ant : yv) - esp * 0.5f,
                    largura / (float)amostras + 1.0f,
                    fabsf(yv - ant) + esp };
      gfx_cor(s, 0.0f, r, g, b, a); }
    ant = yv;
  }
}

static void disco(float cx, float cy, float d, float r, float g, float b,
                  float a) {
  GfxRect p = { cx - d * 0.5f, cy - d * 0.5f, d, d };
  gfx_cor(p, 0.5f, r, g, b, a);
}

// Fake-text bar. Every figure here uses this for what is PROSE on the real screen: writing
// made-up text in a miniature at 0.3 scale gives an unreadable line that the eye tries to
// read and cannot, which is worse than a bar nobody tries to read.
static void barra(float x, float y, float w, float h, float lum, float a) {
  gfx_cor((GfxRect){ x, y, w, h }, 0.5f, lum, lum + 0.01f, lum + 0.05f, a);
}

// The focus pill of this family: a filled LIGHT surface, no ring. Whoever draws text on top
// uses 17,17,17. See the FOCUS note in agendaui.c.
// Ink that contrasts with the focus pill (0..255).
static int tintaFoco(void) { float r,g,b; return (int)(ajustes_acento_tinta(&r,&g,&b)*255.0f+0.5f); }
static void focoPilula(GfxRect r, float raioPx, float a) {
  float fr, fg, fb;
  ajustes_acento_tinta(&fr, &fg, &fb);
  gfx_cor(r, raioPx / (r.w < r.h ? r.w : r.h), fr, fg, fb, a);
}

// --- FIGURE 1: the Agenda timeline -------------------------------------
//
// The three columns of agendaui.c in miniature: STATION (the day's numeral + the weekday),
// AXIS with one node per series, and CONTENT. The numeral and the node stay at the SAME y,
// which is what makes the column read as a calendar instead of a label. If this miniature
// loses that, it becomes the "pile of pills" that the screen stopped being.
//
// THE ALARM IS THE REAL ONE: agendaui_despertador, the same function the screen and the
// reminder card call. Redrawing it by hand here would be a second alarm with the same name,
// free to diverge from the first.
static void figAgenda(float x, float y, float a, Uint32 agora) {
  static const char *DIA[3] = { "16", "17", "19" };
  const float passoY = 104.0f, eixoX = x + 92.0f, cx = x + 132.0f;
  const float cw = N11_FIG_W - 132.0f;
  float cr, cg, cb;
  int i;
  agendaui_cor_lembrete(1, 0, &cr, &cg, &cb);

  // The whole axis first, so the nodes fall over it.
  //
  // ZERO RADIUS, learned the hard way in a capture: on a rectangle 3 px wide by 232 tall, the
  // SDF with a 0.5 rounded radius eroded the whole bar and left a 50 px sliver at the height of
  // the second node. Thin line and straight rectangle: what serieaud.c already does for its polyline.
  gfx_cor((GfxRect){ eixoX - 2.0f, y + 16.0f, 4.0f, passoY * 2.0f + 28.0f },
          0.0f, 0.34f, 0.35f, 0.41f, a * 0.95f);

  for (i = 0; i < 3; i++) {
    float ry = y + (float)i * passoY;
    int foco = (i == 0);
    float ny = ry + 30.0f;
    GfxRect linha = { cx, ry, cw, 84.0f };
    float lumTexto = foco ? 0.10f : 0.46f;

    // STATION: the numeral is real text (a digit needs no translation), and the word "hoje" only
    // on the first, as on the screen.
    { TxtLinha t = txt_linha(TXT_TITULO3, DIA[i],
                             foco ? 240 : 150, foco ? 242 : 154,
                             foco ? 248 : 165, 255);
      txt_desenhar_alpha(t, eixoX - 30.0f - (float)t.w, ny - (float)t.h * 0.5f,
                         a); }
    if (foco) {
      TxtLinha t = txt_linha(TXT_MINI, i18n("hoje"),
                             (int)(cr * 255.0f), (int)(cg * 255.0f),
                             (int)(cb * 255.0f), 255);
      txt_desenhar_alpha(t, eixoX - 30.0f - (float)t.w, ny + 20.0f, a * 0.95f);
    }

    // FOCUSED LINE: a filled LIGHT surface, and only on the content column. Filling up to the axis
    // would make the axis and the numeral vanish inside it: the defect that agendaui.c describes
    // and avoids.
    if (foco) focoPilula(linha, 14.0f, a);

    // Axis NODE: filled and larger on today's premiere. The other two need to win over the axis
    // they sit on: at 11 px and 0.42 they vanished into the line.
    disco(eixoX, ny, foco ? 20.0f : 14.0f,
          foco ? cr : 0.56f, foco ? cg : 0.58f, foco ? cb : 0.64f, a);

    // CONTENT: 2:3 poster and three bars (title, episode, support).
    // THE FOCUSED LINE'S POSTER IS DARK, not light: at 0.80 over the 0.961 pill it became a ghost,
    // the same stone recintro.c documents ("the focused line's poster VANISHED inside its own focus").
    gfx_cor((GfxRect){ cx + 14.0f, ry + 12.0f, 40.0f, 60.0f }, 0.16f,
            foco ? 0.62f : 0.175f, foco ? 0.62f : 0.180f,
            foco ? 0.66f : 0.205f, a);
    barra(cx + 68.0f, ry + 18.0f, (cw - 160.0f) * (0.92f - 0.16f * (float)i),
          11.0f, lumTexto, a * 0.95f);
    barra(cx + 68.0f, ry + 38.0f, (cw - 160.0f) * (0.60f - 0.10f * (float)i),
          8.0f, foco ? 0.30f : 0.34f, a * 0.9f);
    barra(cx + 68.0f, ry + 54.0f, (cw - 160.0f) * (0.46f + 0.08f * (float)i),
          8.0f, foco ? 0.42f : 0.28f, a * 0.85f);

    // REMINDER ALARM: only on the two with the reminder on, as on the screen.
    if (i != 1) {
      GfxRect ic = { cx + cw - 56.0f, ry + 24.0f, 36.0f, 36.0f };
      float dr = cr, dg = cg, db = cb;
      // On the light pill the solid emerald disappears; agendaui_cor_lembrete already returns the
      // dark variant when the background is light (second argument).
      if (foco) agendaui_cor_lembrete(1, 1, &dr, &dg, &db);
      agendaui_despertador(ic, 1, dr, dg, db, a, agora, 0);
    }
  }
}

// --- FIGURE 2: the Library in LIST display -------------------------------------
//
// On top, the strip of three biblioteca.c selectors, with the middle one focused; the pill
// carries the LABEL and the real VALUE ("Exibição" / "Lista"), which are that screen's keys:
// in English the figure changes along with it. Below, three lines of the new display (2:3
// thumbnail on the left, the whole line filled on focus), which is the difference the page announces.
static void figListas(float x, float y, float a) {
  const float pw = (N11_FIG_W - 2.0f * 12.0f) / 3.0f, ph = 62.0f;
  int i;
  for (i = 0; i < 3; i++) {
    GfxRect p = { x + (float)i * (pw + 12.0f), y, pw, ph };
    int foco = (i == 1);
    int cor = foco ? tintaFoco() : 179;
    if (foco) focoPilula(p, 14.0f, a);
    else      gfx_cor(p, 14.0f / ph, 1.0f, 1.0f, 1.0f, 0.06f * a);
    { TxtLinha r = txt_linha_corta(TXT_MINI,
        i18n(i == 0 ? "Fonte" : i == 1 ? "Exibição" : "Listas públicas"),
        cor, cor, cor, 255, pw - 32.0f);
      txt_desenhar_alpha(r, p.x + 16.0f, p.y + 10.0f, a * 0.9f); }
    { int c2 = foco ? tintaFoco() : 236;
      TxtLinha v = txt_linha_corta(TXT_CAPTION2,
        i18n(i == 0 ? "Trakt" : i == 1 ? "Lista" : "Procurar"),
        c2, c2, c2, 255, pw - 32.0f);
      txt_desenhar_alpha(v, p.x + 16.0f, p.y + 30.0f, a); }
  }

  // THE LINE IS THE NEW DISPLAY, so it is the subject of the figure and gets the size: 84 px tall
  // with the 44x66 2:3 thumbnail, which are the measures of biblioteca.c (BIB_LIN_H 108, mini
  // 64x96) reduced by the same factor.
  for (i = 0; i < 3; i++) {
    float ry = y + ph + 28.0f + (float)i * 96.0f;
    GfxRect l = { x, ry, N11_FIG_W, 84.0f };
    int foco = (i == 0);
    float lum = foco ? 0.12f : 0.48f;
    if (foco) focoPilula(l, 14.0f, a);
    gfx_cor((GfxRect){ x + 14.0f, ry + 9.0f, 44.0f, 66.0f }, 0.18f,
            foco ? 0.62f : 0.175f, foco ? 0.62f : 0.180f,
            foco ? 0.66f : 0.205f, a);
    barra(x + 74.0f, ry + 24.0f, (N11_FIG_W - 160.0f) * (0.88f - 0.18f * (float)i),
          12.0f, lum, a * 0.95f);
    barra(x + 74.0f, ry + 50.0f, (N11_FIG_W - 160.0f) * (0.44f + 0.09f * (float)i),
          9.0f, foco ? 0.34f : 0.30f, a * 0.85f);
  }
}

// --- FIGURE 3: the quality arc and the drop-off radar -------------------
//
// The two panels of serieaud.c stacked, with the SHAPE they would have in a real season: a
// rating that dips in the middle and rises at the end, retention that falls monotonously.
// The two series are invented and can only be (there is no network here); what cannot be
// invented is the FORMAT, and that is the one from there.
//
// BOTH SCALES ARE NORMALISED, and this was the correction the first capture demanded: drawn
// on an absolute scale (0 to 10 and 0 to 100%), the two series used a third of the panel's
// height and came out FLAT. Two almost straight lines do not say "the season got better" or
// "people dropped out", which is the only thing this figure has to say. serieaud.c does the
// same on the real panels, for the same reason.
static void figAudiencia(float x, float y, float a) {
  // BOTH VECTORS COME ALREADY NORMALISED from 0 to 1, the panel's usable height. In the first
  // capture they carried the raw magnitude (rating 5.8 to 9.8 out of 10; retention 100% to 64%)
  // and the two series used less than half the height: they came out FLAT, and a flat curve does
  // not say "the season improved". Normalising here is what serieaud.c does on the real panels.
  static const float NOTA[8] = { 0.34f, 0.10f, 0.52f, 0.42f,
                                 0.66f, 0.58f, 0.86f, 1.00f };
  static const float RET[8]  = { 1.00f, 0.78f, 0.66f, 0.60f,
                                 0.54f, 0.49f, 0.45f, 0.41f };
  const float pw = N11_FIG_W, altA = 176.0f, altB = 168.0f;
  const float px = x + 26.0f, plw = pw - 52.0f, passoX = plw / 7.0f;
  float ar, ag, ab;
  int i;
  ajustes_acento(&ar, &ag, &ab);

  // --- ARCO DE QUALIDADE ----------------------------------------------------
  gfx_cor((GfxRect){ x, y, pw, altA }, 18.0f / altA, 0.105f, 0.108f, 0.122f, a);
  { TxtLinha t = txt_linha(TXT_MINI, i18n("nota do episódio"),
                           150, 154, 165, 255);
    txt_desenhar_alpha(t, px, y + 14.0f, a * 0.9f); }
  { float base = y + altA - 34.0f, topo = y + 62.0f, alt = base - topo;
    // Dashed reference: the season's average. Without it the curve is just a pretty drawing, and
    // with it you can see WHICH episodes stayed above.
    float media = 0.0f;
    for (i = 0; i < 8; i++) media += NOTA[i];
    media /= 8.0f;
    { float k, ym = base - media * alt;
      for (k = 0.0f; k < plw; k += 20.0f) {
        float lg = 11.0f;
        if (k + lg > plw) lg = plw - k;
        gfx_cor((GfxRect){ px + k, ym, lg, 2.0f }, 0.0f,
                0.42f, 0.44f, 0.50f, a * 0.45f);
      } }
    { float ys[8];
      for (i = 0; i < 8; i++) ys[i] = base - NOTA[i] * alt;
      curva(px, passoX, ys, 8, 5.0f, ar, ag, ab, a); }
    // ALL POINTS THE SAME SIZE. The last one was drawn at 18 px against 11 for the others, to
    // "finish" the curve, and in a miniature that does not read as emphasis: it reads as a bubble
    // out of place at the end of a line that already ends by itself. A smooth curve does not need
    // a fat end point.
    for (i = 0; i < 8; i++)
      disco(px + (float)i * passoX, base - NOTA[i] * alt,
            9.0f, 0.95f, 0.96f, 0.98f, a); }

  // --- RADAR DE DESISTENCIA -------------------------------------------------
  { float by = y + altA + 20.0f;
    // THE BASE GOES DOWN AND THE TOP GOES UP: before, the bars lived in a 76 px band in the middle
    // of a 168 px panel, and half the panel stayed empty beneath them. A short bar in empty space
    // does not read as a bar; it reads as a smudge.
    float base = by + altB - 22.0f, topo = by + 46.0f, alt = base - topo;
    float bw = passoX * 0.44f;
    gfx_cor((GfxRect){ x, by, pw, altB }, 18.0f / altB, 0.105f, 0.108f, 0.122f, a);
    { TxtLinha t = txt_linha(TXT_MINI, i18n("quem continua"),
                             150, 154, 165, 255);
      txt_desenhar_alpha(t, px, by + 14.0f, a * 0.9f); }
    for (i = 0; i < 8; i++) {
      // E1 IS THE DENOMINATOR: it is worth 100% by definition, which is why it is the only full bar.
      // The others are the same colour with less alpha: the drop has to be read in the HEIGHT, not
      // in the hue.
      float h = RET[i] * alt;
      GfxRect b = { px + (float)i * passoX - bw * 0.5f, base - h, bw, h };
      // THE RADIUS IS A FRACTION OF THE HEIGHT, not of the smaller side. The previous version divided
      // by min(width, height) thinking that would give a constant pixel size, and the result is in the
      // capture the owner sent: the first bar came out as a whole capsule and the last ones almost as
      // rectangles. The `r` of the SDF (see FS_SDF in gfx.c) lives in a space where the HEIGHT is worth
      // 1, so 8/min() on a tall, narrow bar asks for 8/29 of the HEIGHT, which is 20 px, not 8. Divide
      // by the height to get 8 px on any bar.
      //
      // The cap is not 0.5 but half the WIDTH, measured on the same scale: on a bar wider than it is
      // tall, 0.5 of the height would still leave the corner square on the horizontal.
      float raio = h > 0.1f ? 8.0f / h : 0.5f;
      float teto = h > 0.1f ? 0.5f * bw / h : 0.5f;
      if (raio > 0.5f) raio = 0.5f;
      if (raio > teto) raio = teto;
      gfx_cor(b, raio, ar, ag, ab, a * (i == 0 ? 0.92f : 0.50f));
    } }
}

// --- FIGURE 4: the Social consent question --------------------------------
//
// The SOCIAL tab open with the question filling the whole list, as salvospainel.c builds it: no
// recommendation underneath, because "a question that can be ignored by scrolling the screen was
// not asked". The "NAO" comes FIRST and takes the focus: the default answer is there, and
// reversing that here would teach the opposite of the screen.
static void figSocial(float x, float y, float a) {
  const float e = 0.62f, pw = 776.0f * e, pad = 44.0f * e;
  float px = x + (N11_FIG_W - pw) * 0.5f, tx, ty, th;
  int i;
  float ar, ag, ab;
  GfxRect p = { px, y, pw, 396.0f };
  ajustes_acento(&ar, &ag, &ab);

  gfx_cor(p, 0.036f, 0.075f, 0.078f, 0.088f, a);
  gfx_rect(p, 0, GFX_ANEL, 0, 2.0f / pw, 0, 0.036f, 0.32f, 0.34f, 0.40f,
           a * 0.7f);

  // Linha de abas, com SOCIAL aberta — mesma escala de recintro.c:figPainel.
  tx = px + pad; ty = y + 56.0f * e; th = 52.0f * e;
  for (i = 0; i < 2; i++) {
    int ativa = (i == 1), cor = ativa ? 20 : 176;
    TxtLinha t = txt_linha(TXT_MINI, i18n(i == 0 ? "SALVOS" : "SOCIAL"),
                           cor, cor, cor, 255);
    GfxRect pil = { tx, ty, (float)t.w + 44.0f * e, th };
    if (ativa) gfx_cor(pil, NV_RAIO_PILL, ar, ag, ab, a);
    else       gfx_cor(pil, NV_RAIO_PILL, 1.0f, 1.0f, 1.0f, 0.04f * a);
    txt_desenhar_alpha(t, pil.x + 22.0f * e, ty + (th - (float)t.h) * 0.5f, a);
    tx += pil.w + 14.0f * e;
  }

  // The statement, in two bars: the question is prose on the real screen.
  barra(px + pad, y + 118.0f, pw - pad * 2.0f, 12.0f, 0.52f, a * 0.95f);
  barra(px + pad, y + 142.0f, (pw - pad * 2.0f) * 0.72f, 9.0f, 0.32f, a * 0.9f);

  // Both answers, with the REAL labels and the "NAO" option in focus.
  for (i = 0; i < 2; i++) {
    GfxRect l = { px + pad, y + 190.0f + (float)i * 76.0f,
                  pw - pad * 2.0f, 62.0f };
    int foco = (i == 0), cor = foco ? tintaFoco() : 236;
    TxtLinha t = txt_linha_corta(TXT_CAPTION2,
        i18n(foco ? "Não, não quero aparecer" : "Sim, pode me mostrar"),
        cor, cor, cor, 255, l.w - 56.0f);
    if (foco) focoPilula(l, 14.0f, a);
    else      gfx_cor(l, 14.0f / l.h, 0.176f, 0.180f, 0.196f, a);
    txt_desenhar_alpha(t, l.x + 28.0f, l.y + (l.h - (float)t.h) * 0.5f, a);
  }
}

// --- FIGURE 5: the TWO states of the update card -----------------------------
//
// This is the figure that carries the whole page, because the difference between having and not
// having the Homebrew Channel is not a sentence: it is a card with buttons and a bar versus a card
// with an address. Both drawn together, one above the other, with the track and the fill of
// atualizacao.c (NV_RAIO_PILL, accent on the fill).
static void figAtualizar(float x, float y, float a) {
  const float pw = N11_FIG_W;
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);

  // --- COM instalador: barra de progresso e os dois botoes.
  { GfxRect c = { x, y, pw, 236.0f };
    float bx = x + 24.0f;
    int i;
    gfx_cor(c, 16.0f / c.h, 0.105f, 0.108f, 0.122f, a);
    barra(bx, y + 26.0f, 190.0f, 14.0f, 0.55f, a * 0.95f);
    { TxtLinha t = txt_linha(TXT_MINI, i18n("Instalando..."),
                             232, 236, 246, 255);
      txt_desenhar_alpha(t, bx, y + 58.0f, a * 0.95f); }
    { GfxRect trilho = { bx, y + 92.0f, pw - 48.0f - 70.0f, 10.0f };
      GfxRect cheio  = { bx, y + 92.0f, (pw - 48.0f - 70.0f) * 0.62f, 10.0f };
      gfx_cor(trilho, NV_RAIO_PILL, 1.0f, 1.0f, 1.0f, 0.14f * a);
      gfx_cor(cheio, NV_RAIO_PILL, ar, ag, ab, a);
      { TxtLinha t = txt_linha(TXT_MINI, "62%", 200, 204, 214, 255);
        txt_desenhar_alpha(t, trilho.x + trilho.w + 16.0f, y + 86.0f,
                           a * 0.95f); } }
    for (i = 0; i < 2; i++) {
      int foco = (i == 0), cor = foco ? tintaFoco() : 236;
      TxtLinha t = txt_linha(TXT_MINI,
          i18n(foco ? "Atualizar agora" : "Depois"), cor, cor, cor, 255);
      GfxRect b = { bx, y + 142.0f, (float)t.w + 48.0f, 54.0f };
      if (foco) focoPilula(b, 27.0f, a);
      else      gfx_cor(b, NV_RAIO_PILL, 0.176f, 0.176f, 0.196f, a);
      txt_desenhar_alpha(t, b.x + 24.0f, b.y + (54.0f - (float)t.h) * 0.5f, a);
      bx += b.w + 14.0f;
    } }

  // --- WITHOUT an installer: the same card with no button at all. Lower and more faded on purpose:
  // the page says this is the poor case, and the figure must not give the two the same weight.
  { float y2 = y + 258.0f;
    GfxRect c = { x, y2, pw, 132.0f };
    gfx_cor(c, 16.0f / c.h, 0.085f, 0.088f, 0.098f, a);
    barra(x + 24.0f, y2 + 24.0f, 190.0f, 14.0f, 0.38f, a * 0.85f);
    { TxtLinha t = txt_linha_corta(TXT_MINI,
        "github.com/iqui27/nuvio-native-legacy/releases",
        150, 154, 165, 255, pw - 48.0f);
      txt_desenhar_alpha(t, x + 24.0f, y2 + 58.0f, a * 0.85f); }
    { TxtLinha t = txt_linha(TXT_MINI, i18n("OK para fechar"),
                             132, 136, 146, 255);
      txt_desenhar_alpha(t, x + pw - 24.0f - (float)t.w, y2 + 92.0f,
                         a * 0.8f); } }
}

// --- FIGURE 6: the coloured row of the remote ---------------------------------
//
// Remote with D-pad, red/green and the CH−/CH+ shortcuts. The colours keep working; the hints use
// the channel keys.
static void figControle(float x, float y, float a) {
  static const float COR[2][3] = { { 0.86f, 0.24f, 0.24f },
                                   { 0.30f, 0.74f, 0.38f } };
  const float ctlW = 176.0f, ctlH = 350.0f;
  float cx = x + (N11_FIG_W - ctlW) * 0.5f, meio = cx + ctlW * 0.5f;
  GfxRect corpo = { cx, y, ctlW, ctlH };
  int i;

  // THE RADIUS IS A FRACTION OF THE HEIGHT (see FS_SDF in gfx.c: the `r` lives in a space where the
  // height is 1). This comment said "smaller side" and was wrong: 40/176 here does not ask for 40 px,
  // it asks for 0.227 of the height, which is 79 px. Since the aim was precisely a well-rounded tip,
  // the NUMBER stayed: what changes is to stop telling a lie about it to whoever comes after.
  gfx_cor(corpo, 40.0f / ctlW, 0.125f, 0.128f, 0.142f, a);

  // The D-pad ring and the OK in the middle, only so the object is recognisable as a control before
  // anyone reads any word.
  //
  // THREE DISCS, not one GFX_ANEL. The owner watched the screen running and said this ring "is not
  // smooth and round": it came out with a straight side, an octagon. The note ten lines below already
  // said that about the coloured buttons, and I left the D-pad out thinking 8 px on 124 was thin
  // enough: it was not. Here there is nothing to adjust: a filled disc with a background disc inside
  // it makes an exact ring at any diameter, because both sides of the thickness are the same circle
  // edge that GFX_COR already draws smoothly.
  { disco(meio, y + 108.0f, 124.0f, 0.30f, 0.31f, 0.36f, a);
    disco(meio, y + 108.0f, 108.0f, 0.125f, 0.128f, 0.142f, a);
    disco(meio, y + 108.0f, 54.0f, 0.20f, 0.21f, 0.24f, a); }

  // Vermelho/verde mantidos; os dois atalhos agora sao CH−/CH+.
  for (i = 0; i < 4; i++) {
    float bx = meio - 54.0f + (float)i * 36.0f, by = y + 232.0f;
    if (i >= 2) {
      TxtLinha t = txt_linha(TXT_MINI, i == 2 ? "CH−" : "CH+", 236, 236, 236, 255);
      gfx_cor((GfxRect){ bx - 17, by - 15, 34, 30 }, 0.25f, .20f, .21f, .24f, a);
      txt_desenhar_alpha(t, bx - t.w * .5f, by - t.h * .5f, a);
    } else {
      disco(bx, by, 30.0f, COR[i][0], COR[i][1], COR[i][2], a);
    }
  }
  // Two anonymous keys below, only so the colour row does not become the end of the remote: on a real
  // remote it never is.
  for (i = 0; i < 2; i++)
    gfx_cor((GfxRect){ meio - 62.0f + (float)i * 68.0f, y + 288.0f, 56.0f, 22.0f },
            0.5f, 0.20f, 0.21f, 0.24f, a * 0.8f);

  // CAPTION: what filled and hollow mean. In TXT_CAPTION2 and not TXT_MINI: it is the only thing that
  // explains the figure, and at 3 m the MINI here is already the limit.
  { float ly = y + ctlH + 30.0f;
    disco(x + 16.0f, ly + 11.0f, 22.0f, 0.86f, 0.87f, 0.90f, a * 0.95f);
    { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("faz alguma coisa"),
                             186, 190, 200, 255);
      txt_desenhar_alpha(t, x + 40.0f, ly, a * 0.9f); }
    disco(x + 268.0f, ly + 11.0f, 22.0f, 0.86f, 0.87f, 0.90f, a * 0.95f);
    disco(x + 268.0f, ly + 11.0f, 14.0f, 0.075f, 0.078f, 0.088f, a);
    { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("não faz nada"),
                             186, 190, 200, 255);
      txt_desenhar_alpha(t, x + 292.0f, ly, a * 0.9f); } }
}

// --- FIGURE 7: the app inside the TV, and the caption of the three certainties -------------
//
// The TV with the app in miniature names the subject ("este app, no seu aparelho") and the CAPTION
// below says the one thing the right-hand column cannot say on its own: that MEASURED, REPORTED and
// EXPERIMENTAL are three different degrees of certainty, and not three synonyms for "it works".
//
// The first version of this figure repeated, below the TV, the four platform names already in the
// titles on the right. Two identical lists side by side do not inform twice as much: they inform
// half, because the eye reads the second one looking for the difference and finds none.
static void figAparelhos(float x, float y, float a) {
  // TWO DEGREES, not three. The caption had "experimental" for webOS 3; it became "reported" on 16/09,
  // when a tester confirmed on a 3.4.3, and a caption with a level that none of the lines on the right
  // uses is worse than no caption: the eye looks for what it refers to and does not find it.
  static const char *NIVEL[2] = { "medido aqui", "relatado" };
  const float tvW = 448.0f, tvH = 262.0f;
  float tx = x + (N11_FIG_W - tvW) * 0.5f;
  float ar, ag, ab;
  int i;
  ajustes_acento(&ar, &ag, &ab);

  gfx_cor((GfxRect){ tx, y, tvW, tvH }, 12.0f / tvH, 0.20f, 0.21f, 0.24f, a);
  gfx_cor((GfxRect){ tx + 9.0f, y + 9.0f, tvW - 18.0f, tvH - 18.0f },
          8.0f / (tvH - 18.0f), 0.055f, 0.057f, 0.065f, a);
  gfx_cor((GfxRect){ tx + tvW * 0.5f - 50.0f, y + tvH + 3.0f, 100.0f, 11.0f },
          0.5f, 0.20f, 0.21f, 0.24f, a);

  // The app inside it: hero on top and a row of posters below.
  { float sx = tx + 24.0f, sy = y + 24.0f, sw = tvW - 48.0f;
    gfx_cor((GfxRect){ sx, sy, sw, 100.0f }, 0.06f, 0.14f, 0.145f, 0.17f, a);
    barra(sx + 16.0f, sy + 28.0f, sw * 0.44f, 13.0f, 0.60f, a * 0.95f);
    barra(sx + 16.0f, sy + 54.0f, sw * 0.28f, 9.0f, 0.34f, a * 0.9f);
    for (i = 0; i < 5; i++) {
      GfxRect c = { sx + (float)i * 78.0f, sy + 118.0f, 66.0f, 66.0f };
      // THE FIVE POSTERS ARE THE SAME COLOUR. In the first capture I varied only the RED channel with the
      // index, and the row came out fading to brown: a colour that does not exist anywhere in this
      // interface. Varying luminance means varying the three channels together.
      float lum = 0.19f + 0.022f * (float)i;
      if (i == 1)
        gfx_cor((GfxRect){ c.x - 5.0f, c.y - 5.0f, c.w + 10.0f, c.h + 10.0f },
                0.14f, ar, ag, ab, a);
      gfx_cor(c, 0.14f, lum, lum + 0.005f, lum + 0.035f, a);
    } }

  // THE DOUBLE-DEGREE CAPTION: a FILLED disc for what was measured on this device, a HOLLOW disc for
  // what exists only as someone else's report. The difference between the two is the whole thing this
  // figure has to say.
  for (i = 0; i < 2; i++) {
    float ly = y + tvH + 42.0f + (float)i * 44.0f;
    disco(x + 16.0f, ly + 11.0f, 22.0f, ar, ag, ab, a);
    if (i) disco(x + 16.0f, ly + 11.0f, 14.0f, 0.075f, 0.078f, 0.088f, a);
    { TxtLinha t = txt_linha(TXT_CAPTION2, i18n(NIVEL[i]), 200, 200, 200, 255);
      txt_desenhar_alpha(t, x + 40.0f, ly, a * 0.95f); }
  }
}

// A feature line: icon in a disc + title + description of up to 2 lines. Same drawing and same
// measures as novidades.c and recintro.c.
static float feature(float x, float y, float w, const char *icone,
                     const char *tit, const char *desc, float a) {
  gfx_cor((GfxRect){ x, y + 6.0f, N11_FEAT_ICO, N11_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icone((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icone, 0.62f, 0.80f, 0.96f, a);
  { TxtLinha t = txt_linha_corta(TXT_CALLOUT, i18n(tit), 246, 247, 252, 255,
                                 w - N11_FEAT_ICO - 20.0f);
    txt_desenhar_alpha(t, x + N11_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_bloco(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + N11_FEAT_ICO + 20.0f, y + 40.0f,
                        w - N11_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 2);
    return h > N11_FEAT_H - 40.0f ? h + 40.0f : N11_FEAT_H; }
}

// The seven dots. The active one is LARGER and comes out in the theme colour; the others are grey,
// never a hard-coded white. Same rule as recintro.c; only the step shrank, from 30 to 26, because
// seven dots at 30 touched the footer on the right.
static void pontos(float x, float y, float a) {
  float ar, ag, ab;
  int i;
  ajustes_acento(&ar, &ag, &ab);
  for (i = 0; i < N11_PAGINAS; i++) {
    float d = (i == pagina) ? 16.0f : 10.0f;
    GfxRect p = { x + (float)i * 26.0f + (16.0f - d) * 0.5f,
                  y + (16.0f - d) * 0.5f, d, d };
    if (i == pagina) gfx_cor(p, 0.5f, ar, ag, ab, a);
    else             gfx_cor(p, 0.5f, 0.34f, 0.35f, 0.40f, a * 0.9f);
  }
}

// THE PAGE TITLE AND THE TOP OF THE FIGURE move together: each miniature has its own height, and a
// single origin would leave the control's one touching the footer and the Agenda's one floating.
// The table lives here, and is not spread across seven `if`s.
//
// THE SEVEN GOT +36 on 16/09: the owner saw the capture and said the title was stuck to the figure.
// The title is TXT_TITULO3 drawn from N11_Y+96, so with the figure starting at 152 there were just
// over 20 px of slack under the baseline, and the figure read as part of the title. You cannot change
// only the smallest one: the distance has to be the SAME on all seven, otherwise switching pages
// makes the title jump.
static const float FIG_Y[N11_PAGINAS] = {
  232.0f, 208.0f, 200.0f, 212.0f, 208.0f, 190.0f, 188.0f
};

static const char *tituloPagina(int p) {
  switch (p) {
    case 0:  return "Agenda e lembretes";
    case 1:  return "Listas na Biblioteca";
    case 2:  return "Na página do título";
    case 3:  return "Quem pode te encontrar";
    case 4:  return "Atualizar pelo app";
    case 5:  return "Os botões coloridos";
    default: return "A sua TV";
  }
}

static void novidades11_desenharCorpo_(Uint32 agora);
// Nearly full-screen card: enlarged only if it still fits (escala.h).
void novidades11_desenhar(Uint32 agora) {
  ESCALA_SE_COUBER_INI(N11_W, N11_H);
  novidades11_desenharCorpo_(agora);
  ESCALA_SE_COUBER_FIM();
}
static void novidades11_desenharCorpo_(Uint32 agora) {
  float a = anim_suave(entrada), dy, y, ap, dx;
  if (entrada < 0.002f) return;

  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0,
          0.72f * entrada);

  dy = (1.0f - a) * 36.0f;
  // FLOATING CARD in the "cara nova" (new look) (menu.c, 21/09/2026): corners of 28 px by the smaller
  // side (the height), translucent background and ONE diffuse light in the highlight colour coming in
  // from the top-left corner, pinned to the card's corners (GFX_LUZ). With the full-screen veil already
  // paid for, this is the last large layer here.
  { GfxRect p = { N11_X, N11_Y + dy, N11_W, N11_H };
    float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
    gfx_vidro_ou_solido(p, 28.0f / N11_H, GFX_VIDRO_DENS_MODAL, a, 0.055f, 0.058f, 0.068f, 0.94f);
    gfx_luz_canto(p, 28.0f / N11_H, N11_H * 0.1f, -N11_H * 0.1f, N11_H * 0.65f, ar, ag, ab, 0.22f * a);
    gfx_recorte(N11_X, N11_Y + dy, N11_W, N11_H); }

  // THE PAGE SWITCH IS A SHORT SLIDE, in the direction of the key: without it seven pages look like the
  // SAME screen flashing different text, and the person loses the sense of having moved. With
  // "reduzir animacoes" the `passo` is already born as 1 (see ir()), so dx is 0 and ap is `a`: the page
  // switches dry, with no transparency.
  { float s = anim_suave(passo);
    dx = (1.0f - s) * 44.0f * (float)(sentido >= 0 ? 1 : -1);
    ap = a * (0.30f + 0.70f * s); }

  // --- coluna da figura ------------------------------------------------------
  { float fx = N11_X + N11_PAD + dx, fy = N11_Y + dy + FIG_Y[pagina];
    { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("NOVO NA 1.1"),
                             150, 154, 165, 255);
      txt_desenhar_alpha(t, fx, N11_Y + dy + 64.0f, ap * 0.92f); }
    { TxtLinha t = txt_linha_corta(TXT_TITULO3, i18n(tituloPagina(pagina)),
                                   246, 247, 252, 255, N11_FIG_W);
      txt_desenhar_alpha(t, fx, N11_Y + dy + 96.0f, ap); }
    switch (pagina) {
      case 0:  figAgenda(fx, fy, ap, agora); break;
      case 1:  figListas(fx, fy, ap);        break;
      case 2:  figAudiencia(fx, fy, ap);     break;
      case 3:  figSocial(fx, fy, ap);        break;
      case 4:  figAtualizar(fx, fy, ap);     break;
      case 5:  figControle(fx, fy, ap);      break;
      default: figAparelhos(fx, fy, ap);     break;
    } }

  // --- coluna de recursos ----------------------------------------------------
  y = N11_Y + dy + 96.0f;
  { float fx = N11_TXT_X + dx, fw = N11_TXT_W;
    switch (pagina) {
      case 0:
        y += feature(fx, y, fw, "menu_agenda",
              "Uma linha do tempo",
              "As séries que você acompanha em ordem de estreia, com o dia, o "
              "episódio e quanto falta.", ap);
        y += feature(fx, y, fw, "lembrete",
              "Lembrar-me, na página da série",
              "O despertador ao lado de assistir marca o próximo episódio. "
              "Verde quando está ligado.", ap);
        y += feature(fx, y, fw, "oculto",
              "O aviso é dentro do app",
              "Nenhuma TV acorda um app fechado. No dia do episódio, o aviso "
              "aparece assim que você abrir o Nuvio.", ap);
        y += feature(fx, y, fw, "check",
              "O foco ficou mais claro",
              "O que está selecionado agora é preenchido, sem contorno, em "
              "toda a interface.", ap);
        break;
      case 1:
        y += feature(fx, y, fw, "menu_library",
              "Três fontes, um lugar",
              "As listas do Trakt, as pastas da sua conta Nuvio e o que você "
              "acompanha no Simkl.", ap);
        y += feature(fx, y, fw, "menu_search",
              "Procure a lista de qualquer pessoa",
              "As listas públicas do Trakt entram pela busca. Não precisa "
              "vincular conta.", ap);
        y += feature(fx, y, fw, "mais",
              "Fixe, ou mande para a Home",
              "Uma lista boa fica fixada na Biblioteca, ou vira uma fileira na "
              "tela inicial.", ap);
        y += feature(fx, y, fw, "aspecto",
              "Cartazes ou lista",
              "O seletor Exibição troca a grade por uma linha por título, e "
              "guarda a escolha.", ap);
        break;
      case 2:
        y += feature(fx, y, fw, "menu_profile",
              "Arco de qualidade",
              "A nota de cada episódio da temporada, em curva, direto do "
              "Trakt.", ap);
        y += feature(fx, y, fw, "naovisto",
              "Radar de desistência",
              "Quantas pessoas ainda marcam o episódio N depois de terem "
              "marcado o primeiro.", ap);
        y += feature(fx, y, fw, "legenda",
              "Frases marcantes",
              "As falas que ficaram, vindas do Wikiquote. Título sem página "
              "não mostra a seção.", ap);
        y += feature(fx, y, fw, "menu_guide",
              "Ficha de produção",
              "Orçamento, bilheteria, prêmios e onde foi filmado, tudo vindo "
              "do Wikidata.", ap);
        break;
      case 3:
        y += feature(fx, y, fw, "visto",
              "O app pergunta antes",
              "Na primeira vez que você abre a aba Social ele faz a pergunta, "
              "e \"não\" é a primeira opção.", ap);
        y += feature(fx, y, fw, "recomendar",
              "Só quem já te conhece",
              "Dizendo sim, você aparece para quem tem o seu contato ou te "
              "segue no Trakt. Para mais ninguém.", ap);
        y += feature(fx, y, fw, "oculto",
              "Ninguém vê o que você assiste",
              "Nome e foto, e nada mais. O que você assistiu, salvou ou "
              "recomendou não sai desta TV.", ap);
        y += feature(fx, y, fw, "menu_settings",
              "Mude quando quiser",
              "O interruptor fica no fim da aba Social. Um OK desliga.", ap);
        break;
      case 4:
        y += feature(fx, y, fw, "menu_settings",
              "O app avisa da versão nova",
              "Ele confere o GitHub com a tela inicial já de pé, e mostra o "
              "que mudou.", ap);
        y += feature(fx, y, fw, "addon",
              "Com o Homebrew Channel, ele se instala sozinho",
              "Atualizar agora entrega o pacote ao Homebrew Channel. A barra "
              "mostra o andamento até o fim.", ap);
        y += feature(fx, y, fw, "oculto",
              "Sem ele, o aviso e o endereço",
              "O Nuvio não roda como root e não alcança o instalador da TV. O "
              "cartão mostra onde baixar.", ap);
        y += feature(fx, y, fw, "pause",
              "No Samsung, sempre manual",
              "O .wgt vive dentro do navegador da TV, que não instala widget. "
              "Lá o cartão é só aviso.", ap);
        break;
      case 5:
        // THE PHRASES ARE SHORT because txt_bloco cuts at the SECOND line.
        //
        // And they say what the key DOES, not how much proof I have that it arrives: the owner read the first
        // version ("confirmed on Samsung; on LG the key is wired but without confirmation") and said it was
        // amateur stuff. Degree of evidence is my problem, not that of whoever is on the sofa.
        y += feature(fx, y, fw, "menu_settings",
#ifdef NV_ANDROID
              "Info · o registro",
#else
              "VERMELHO · o registro",
#endif
              "Abre o painel de log por cima de qualquer tela. É dali que sai "
              "o print quando alguma coisa dá errado.", ap);
        y += feature(fx, y, fw, "menu_library",
              "CH+ na Home",
              "CH+ abre o painel com o que você guardou. As abas são Salvos, Atividade, Amigos e Avisos.", ap);
        y += feature(fx, y, fw, "addon",
              "VERDE · só no Samsung",
              "Traz de volta o painel de diagnóstico do navegador, que fica "
              "fora do app.", ap);
        y += feature(fx, y, fw, "oculto",
              "CH− · a busca",
              "A tecla CH− abre a busca em qualquer tela. A lista muda a cada "
              "letra.", ap);
        break;
      default:
        y += feature(fx, y, fw, "check",
              "webOS 4",
              "A referência do projeto: uma C9 de 2019, 60 quadros por segundo "
              "na tela inicial.", ap);
        y += feature(fx, y, fw, "play",
              "webOS 5 e mais novas",
              "A LG tirou a libAcbAPI na 5 e o app passou a usar a janela "
              "exportada do SDL. Roda até os aparelhos de 2024.", ap);
        // SAME ICON as webOS 5, because now it is the SAME degree of certainty. While this line said
        // "experimental" it used the icon for "hidden", the same as the YELLOW that does nothing; with
        // "reported" in the title, that icon would contradict the text.
        y += feature(fx, y, fw, "play",
              "webOS 3",
              "Tem pacote próprio, do ramo webos3 — não é o mesmo arquivo. "
              "Essas TVs não têm H.265 nem HDR.", ap);
        y += feature(fx, y, fw, "aspecto",
              "Samsung Tizen",
              "O mesmo app em WebAssembly, com vídeo pelo AVPlay. Sem selo de "
              "HDR ou Dolby e sem o zoom que corta a barra preta.", ap);
        break;
    } }

  // --- footer: where I am and what the key does -------------------------------
  pontos(N11_TXT_X, N11_Y + dy + N11_H - 104.0f, a);
  { const char *dica = pagina < N11_PAGINAS - 1
        ? "OK ou → para continuar · Voltar fecha"
        : "OK para começar";
    TxtLinha t = txt_linha_corta(TXT_CAPTION2, i18n(dica),
                                 140, 144, 154, 255, N11_TXT_W);
    txt_desenhar_alpha(t, N11_TXT_X, N11_Y + dy + N11_H - 62.0f, a * 0.85f); }

  gfx_sem_recorte();
}
