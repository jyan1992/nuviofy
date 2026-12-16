// First-time card for SOCIAL: three pages, one per new feature.
//
// WHY IT EXISTS: recommending a title to a friend is not one more button, it is a
// new way of using the app. It is hidden in three different places (the Social tab
// behind the BLUE key, the paper-plane icon on the title page, the poster's context
// menu) and, worse, it starts EMPTY: with no contacts the tab has nothing to show,
// and the feature looks broken. The owner asked for "a modal explaining the new
// features, all well laid out and with images".
//
// SIBLING OF novidades.c and pipintro.c: same anatomy (central card over the home,
// figure on the left, features on the right, marker file in the data folder). What
// changes is that here there are THREE PAGES, because these are three distinct
// features, and stacking twelve lines in one card would give a leaflet, not an
// explanation. Left/right move between pages, the three dots show where the person
// is, and Back closes from any point: nobody is forced to read to the end.
//
// OK ADVANCES, it does not close as it does in the siblings with ONE page. On a
// three-page card, an OK that closes is a trap: the most natural gesture of the
// controller would wipe out two screens the person never got to see. On the LAST
// page it closes, and the footer says which of the two it is at each moment.
//
// THE MARKER IS PER CONTENT, not per version (the same rule as novidades.c):
// "recintro-social.txt" covers THIS round. The next new feature gets its own file
// and its own card.
//
// THE FIGURES ARE NOT IMAGES. There is no SVG renderer in this app (see gfx.h), so
// each page draws a MINIATURE of the real screen with the same primitives, in the
// same proportions: the BLUE-key panel comes out at 0.62 of the 776x1032 of
// salvospainel.c, the circular buttons come out in the glyph/circle proportion of
// detail.c, and the six boxes of the code come out in the shape of recenviar.c.
// The LABELS inside the miniatures are the i18n keys those screens already use
// ("SALVOS", "SOCIAL", "Recomendar a um amigo"), not new text, so the figure cannot
// diverge from the screen in another language.
//
// WITHOUT NUVIO_REC_URL THE CARD DOES NOT EXIST. Announcing a feature that is not in
// that package is worse than silence: recomenda_ativo() decides, here and in
// salvospainel.c, and both surfaces disappear together.
#include "recintro.h"
#include "recomenda.h"
#include "dados.h"
#include "ajustes.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "idioma.h"
#include "teclach.h"   // Casa (2026-12-15)
#define NV_ESCALA_TELA_ATIVA   // measures by the screen of the active factor (escala.h)
#include "escala.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RI_ARQ "recintro-social.txt"

// Same geometry as novidades.c and pipintro.c: the family of announcements is
// recognizable from afar, and anyone who has seen one knows where to look in this one.
#define RI_W        1440.0f
#define RI_H         800.0f
#define RI_X        ((NV_TELA_W - RI_W) * 0.5f)
#define RI_Y        ((NV_TELA_H - RI_H) * 0.5f)
#define RI_PAD        64.0f
#define RI_FIG_W     560.0f
#define RI_TXT_X     (RI_X + RI_PAD + RI_FIG_W + 56.0f)
#define RI_TXT_W     (RI_X + RI_W - RI_PAD - RI_TXT_X)
#define RI_FEAT_H    124.0f
#define RI_FEAT_ICO   64.0f
#define RI_ABRIR_MS  280.0f
#define RI_FECHAR_MS 160.0f
#define RI_PAG_MS    170.0f
#define RI_PAGINAS       3

static int   aberto, decidido, pagina, sentido;
static float entrada, passo = 1.0f;

int recintro_aberto(void) { return aberto; }

// Writes the marker. Without a writable folder this is a no-op and the card comes
// back on the next start. That is honest: dados.c already said in the log why
// there is no folder. Same choice as novidades.c and registro.c.
static void marcarVisto(void) { dados_gravar(RI_ARQ, "1\n"); }

void recintro_primeira_vez(void) {
  char *s;
  if (decidido) return;
  decidido = 1;
  // A PACKAGE WITHOUT A SERVICE ANNOUNCES NOTHING, and writes no marker either: if the
  // owner later publishes a package WITH NUVIO_REC_URL, the card still has to appear
  // on that TV.
  if (!recomenda_ativo()) { decidido = 0; return; }
  s = dados_ler(RI_ARQ);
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
  if (nova < 0 || nova >= RI_PAGINAS) return;
  pagina = nova;
  sentido = d;
  passo = 0.0f;
}

void recintro_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_LEFT)  { ir(-1); return; }
  if (k == SDLK_RIGHT) { ir(+1); return; }
  // OK ADVANCES UNTIL THE LAST ONE, and there it closes. See the note at the top.
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (pagina < RI_PAGINAS - 1) ir(+1);
    else fechar();
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    fechar();
    return;
  }
  // UP/DOWN are swallowed: there is nothing to focus, and letting the key leak to the
  // home would move its focus underneath the card. Same rule as novidades.c.
}

void recintro_atualizar(float dt, Uint32 agora) {
  (void)agora;
  if (passo < 1.0f) passo = anim_rampa(passo, 1.0f, dt, RI_PAG_MS);
  if (!aberto && entrada < 0.002f) { entrada = 0.0f; return; }
  entrada = anim_rampa(entrada, aberto ? 1.0f : 0.0f, dt,
                       aberto ? RI_ABRIR_MS : RI_FECHAR_MS);
}

// --- FIGURE 1: the BLUE-key panel on the Social tab ---------------------------
//
// SINGLE SCALE, 0.62, applied to ALL the measures of salvospainel.c (SP_W 776,
// SP_H 1032, SP_PAD 44, SP_ABAS_Y +56, SP_ABAS_H 52, SP_LISTA_Y 200,
// SP_POSTER_W/H 92x138, SP_PASSO 160). Scaling each piece "by eye" would mean
// drawing A DIFFERENT screen with the same name. The height is the only thing CUT:
// 410 instead of the full 640, because what matters is the tabs and three rows.
static void figPainel(float x, float y, float a) {
  const float e = 0.62f;
  const float pw = 776.0f * e, ph = 410.0f, pad = 44.0f * e;
  float px = x + (RI_FIG_W - pw) * 0.5f;
  float ar, ag, ab, tx, ty, th, ly;
  int i;
  GfxRect p = { px, y, pw, ph };
  ajustes_acento(&ar, &ag, &ab);

  gfx_cor(p, 0.036f, 0.075f, 0.078f, 0.088f, a);
  gfx_rect(p, 0, GFX_ANEL, 0, 2.0f / pw, 0, 0.036f, 0.32f, 0.34f, 0.40f,
           a * 0.7f);

  // --- linha de abas ---------------------------------------------------------
  tx = px + pad;
  ty = y + 56.0f * e;
  th = 52.0f * e;
  for (i = 0; i < 2; i++) {
    int ativa = (i == 1);                       // a foto mostra SOCIAL aberta
    int cor = ativa ? 20 : 176;
    TxtLinha t = txt_linha(TXT_MINI, i18n(i == 0 ? "SALVOS" : "SOCIAL"),
                           cor, cor, cor, 255);
    GfxRect pil = { tx, ty, t.w + 44.0f * e, th };
    // The open tab IS focused: filled in the highlight color with dark text, like the
    // real tab row (salvospainel.c) has drawn since 16/09/2026, see NV_COR_FOCO in
    // layout.h.
    if (ativa) gfx_cor(pil, NV_RAIO_PILL, ar, ag, ab, a);
    else       gfx_cor(pil, NV_RAIO_PILL, 1.0f, 1.0f, 1.0f, 0.04f * a);
    txt_desenhar_alpha(t, pil.x + 22.0f * e, ty + (th - (float)t.h) * 0.5f, a);
    tx += pil.w + 14.0f * e;
  }

  // --- tres linhas da lista --------------------------------------------------
  ly = y + 176.0f * e;
  for (i = 0; i < 3; i++) {
    float ry = ly + (float)i * 160.0f * e;
    float cw = 92.0f * e, ch = 138.0f * e;
    float lx = px + pad, ltx = px + 164.0f * e;
    float ltw = pw - pad - 164.0f * e;
    if (i == 0) {
      // Focus ring on the first row, in the THEME COLOR: this is how the focused row
      // appears on the real panel (salvospainel.c:desenhaRecLinha).
      GfxRect anel = { lx - 7.0f, ry - 6.0f, pw - pad * 2.0f + 14.0f, ch + 12.0f };
      gfx_cor(anel, 0.10f, 0.112f, 0.116f, 0.132f, a);
      gfx_rect(anel, 0, GFX_ANEL, 0, 2.5f / anel.h, 0, 0.10f, ar, ag, ab, a);
    }
    // Poster: a skeleton rectangle, like the real row without a texture. LIGHTER THAN
    // THE FOCUS RING'S FILL (0.112): in the first version both measured 0.16 and the
    // poster of the focused row DISAPPEARED inside its own focus. Only the capture
    // showed it. Same family as the white ring over a light pill, which this feature
    // already paid for once. On the real panel there is no clash, because there the
    // poster is an IMAGE.
    gfx_cor((GfxRect){ lx, ry, cw, ch }, 0.08f, 0.175f, 0.180f, 0.205f, a);
    // Title and "who sent it · how long ago": bars, not fake text.
    gfx_cor((GfxRect){ ltx, ry + 4.0f, ltw * (0.86f - 0.16f * (float)i), 13.0f },
            0.5f, 0.52f, 0.54f, 0.60f, a * 0.95f);
    gfx_cor((GfxRect){ ltx, ry + 30.0f, ltw * (0.50f - 0.08f * (float)i), 9.0f },
            0.5f, 0.32f, 0.34f, 0.39f, a * 0.9f);
    // THE SENTENCE IS REAL TEXT, and the key already exists: it is one of the six
    // templates of recomenda.c, so in English the figure changes along with the screen.
    if (i == 0) {
      char buf[96];
      snprintf(buf, sizeof buf, "\xe2\x80\x9c%s\xe2\x80\x9d",
               i18n("Confia em mim"));
      { TxtLinha t = txt_linha_corta(TXT_MINI, buf, 214, 218, 228, 255, ltw);
        txt_desenhar_alpha(t, ltx, ry + 52.0f, a * 0.95f); }
    } else {
      gfx_cor((GfxRect){ ltx, ry + 56.0f, ltw * (0.42f + 0.10f * (float)i), 9.0f },
              0.5f, 0.42f, 0.44f, 0.50f, a * 0.85f);
    }
    // "Not read yet" dot on the first two.
    if (i < 2)
      gfx_cor((GfxRect){ ltx - 20.0f, ry + 6.0f, 9.0f, 9.0f },
              0.5f, 0.42f, 0.72f, 0.98f, a);
  }

  // --- legend: the two signals the page mentions -----------------------------
  //
  // THE GREEN BADGE LIVES HERE, not on the miniature's tab, because on the real panel
  // it only appears on a CLOSED tab (salvospainel.c: `!ativa &&
  // novas > 0`). Drawing it on an open tab would invent a state the screen never
  // shows. In the legend it says the same thing without lying in the figure.
  { float ry = y + ph + 22.0f, bx = px;
    GfxRect selo = { bx, ry - 2.0f, 30.0f, 30.0f };
    TxtLinha n = txt_linha(TXT_MINI, "2", 12, 26, 16, 255);
    gfx_cor(selo, 0.5f, 0.400f, 0.733f, 0.416f, a);
    txt_desenhar_alpha(n, selo.x + (selo.w - (float)n.w) * 0.5f,
                       selo.y + (selo.h - (float)n.h) * 0.5f, a);
    { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("sem abrir ainda"),
                             176, 180, 190, 255);
      txt_desenhar_alpha(t, bx + 40.0f, ry, a * 0.85f); }
    bx += 40.0f + 150.0f;
    gfx_cor((GfxRect){ bx, ry + 8.0f, 12.0f, 12.0f }, 0.5f,
            0.42f, 0.72f, 0.98f, a);
    { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("não lida"),
                             176, 180, 190, 255);
      txt_desenhar_alpha(t, bx + 24.0f, ry, a * 0.85f); } }
}

// --- FIGURE 2: the two doors of sending ---------------------------------------
//
// At the top, the button row of the title page (detail.c), with the circular
// paper-plane button FOCUSED: the focus there is the button GROWING and inverting
// its color, with no ring at all (NV_DETW2_FOCO_*). At the bottom, the poster with
// the context menu, on the only row that matters. These are the two paths that
// open the same modal.
static void figEnviar(float x, float y, float a) {
  static const char *ICO[4] = { "mais", "naovisto", "fontes", "recomendar" };
  float bx, by;
  int i;
  GfxRect tela = { x, y, RI_FIG_W, 186.0f };

  gfx_cor(tela, 0.075f, 0.105f, 0.108f, 0.122f, a);
  gfx_cor((GfxRect){ x + 24.0f, y + 26.0f, 214.0f, 18.0f }, 0.5f,
          0.55f, 0.57f, 0.63f, a * 0.95f);
  gfx_cor((GfxRect){ x + 24.0f, y + 58.0f, 300.0f, 10.0f }, 0.5f,
          0.30f, 0.31f, 0.36f, a * 0.9f);
  // Primary pill: white in both states, as on the device.
  gfx_cor((GfxRect){ x + 24.0f, y + 98.0f, 150.0f, 50.0f }, NV_RAIO_PILL,
          0.96f, 0.96f, 0.97f, a);

  bx = x + 206.0f;
  by = y + 98.0f;
  for (i = 0; i < 4; i++) {
    int foco = (i == 3);
    float d = foco ? 62.0f : 50.0f;
    float cx = bx + (float)i * 72.0f + 25.0f, cy = by + 25.0f;
    GfxRect c = { cx - d * 0.5f, cy - d * 0.5f, d, d };
    float fr = 0.133f, fg = 0.133f, fb = 0.133f, ic = 1.0f;
    float g   = d * 0.333f;                // proportion MEASURED on the device
    GfxRect ig = { cx - g * 0.5f, cy - g * 0.5f, g, g };
    if (foco) ic = ajustes_acento_tinta(&fr, &fg, &fb);   // como detail.c
    gfx_cor(c, NV_RAIO_PILL, fr, fg, fb, a);
    gfx_icone(ig, ICO[i], ic, ic, ic, a);
  }

  // --- o outro caminho: segurar OK no cartaz --------------------------------
  { float y2 = y + 218.0f;
    GfxRect cartaz = { x + 24.0f, y2, 108.0f, 162.0f };
    GfxRect menu   = { x + 156.0f, y2, 380.0f, 200.0f };
    gfx_cor(cartaz, 0.08f, 0.16f, 0.165f, 0.19f, a);
    gfx_cor(menu, 0.07f, 0.115f, 0.118f, 0.132f, a);
    for (i = 0; i < 4; i++) {
      GfxRect l = { menu.x + 16.0f, menu.y + 12.0f + (float)i * 45.0f,
                    348.0f, 40.0f };
      if (i == 3) {
        // INVERTED FOCUS IN A STEP, like the real menu: light background and dark text. The
        // key already exists (ctxmenu.c uses it), so the figure follows the screen's language.
        TxtLinha t = txt_linha_corta(TXT_MINI, i18n("Recomendar a um amigo"),
                                     17, 17, 17, 255, l.w - 32.0f);
        gfx_cor(l, 12.0f / l.h, 0.961f, 0.961f, 0.961f, a);
        txt_desenhar_alpha(t, l.x + 16.0f, l.y + (l.h - (float)t.h) * 0.5f, a);
      } else {
        gfx_cor(l, 12.0f / l.h, 0.176f, 0.180f, 0.196f, a);
        gfx_cor((GfxRect){ l.x + 16.0f, l.y + 15.0f,
                           l.w * (0.52f - 0.10f * (float)i), 10.0f },
                0.5f, 0.42f, 0.44f, 0.50f, a * 0.9f);
      }
    } }
}

// --- FIGURE 3: the code and the two doors of "add friend" ----------------
//
// The six boxes come out in the shape of recenviar.c (RE_COD_W/H 96x116, gap 14),
// scaled down to fit the column. THE gfx_cor RADIUS IS A FRACTION OF THE HEIGHT, not
// pixels: the same stone the first version of that screen tripped over.
static void figCodigo(float x, float y, float a) {
  static const char COD[7] = "k7m2xq";
  const float bw = 68.0f, bh = 82.0f, vao = 10.0f;
  float total = bw * 6.0f + vao * 5.0f;
  float cx = x + (RI_FIG_W - total) * 0.5f, i;
  GfxRect cartao = { x, y, RI_FIG_W, 168.0f };
  int k;

  gfx_cor(cartao, 16.0f / cartao.h, 0.105f, 0.108f, 0.122f, a);
  i = y + (cartao.h - bh) * 0.5f;
  for (k = 0; k < 6; k++) {
    GfxRect b = { cx + (float)k * (bw + vao), i, bw, bh };
    char ch[2];
    TxtLinha t;
    gfx_cor(b, 12.0f / bh, 1.0f, 1.0f, 1.0f, 0.10f * a);
    ch[0] = COD[k]; ch[1] = 0;
    t = txt_linha(TXT_HEADLINE, ch, 246, 248, 255, 255);
    txt_desenhar_alpha(t, b.x + (b.w - (float)t.w) * 0.5f,
                       b.y + (b.h - (float)t.h) * 0.5f, a);
  }

  // The two rows of the "Add a friend" screen, with the same inverted focus in a step
  // as recenviar.c. The two labels are that screen's keys.
  for (k = 0; k < 2; k++) {
    GfxRect l = { x + 40.0f, y + 204.0f + (float)k * 68.0f,
                  RI_FIG_W - 80.0f, 56.0f };
    int foco = (k == 0);
    float fr = 0.176f, fg = 0.176f, fb = 0.176f;
    int cor = 240;
    if (foco) cor = (int)(ajustes_acento_tinta(&fr, &fg, &fb) * 255.0f + 0.5f);
    TxtLinha t = txt_linha_corta(TXT_CAPTION2,
        i18n(k == 0 ? "Procurar amigos do Trakt agora"
                    : "Digitar o código de um amigo"),
        cor, cor, cor, 255, l.w - 60.0f);
    gfx_cor(l, 14.0f / l.h, fr, fg, fb, a);
    txt_desenhar_alpha(t, l.x + 30.0f, l.y + (l.h - (float)t.h) * 0.5f, a);
  }
}

// A feature row: disc icon + title + description of up to 2 lines. Same drawing and
// same measures as novidades.c and pipintro.c.
static float feature(float x, float y, float w, const char *icone,
                     const char *tit, const char *desc, float a) {
  gfx_cor((GfxRect){ x, y + 6.0f, RI_FEAT_ICO, RI_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icone((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icone, 0.62f, 0.80f, 0.96f, a);
  { TxtLinha t = txt_linha_corta(TXT_CALLOUT, i18n(tit), 246, 247, 252, 255,
                                 w - RI_FEAT_ICO - 20.0f);
    txt_desenhar_alpha(t, x + RI_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_bloco(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + RI_FEAT_ICO + 20.0f, y + 40.0f,
                        w - RI_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 2);
    return h > RI_FEAT_H - 40.0f ? h + 40.0f : RI_FEAT_H; }
}

// The three dots. The active one is BIGGER and comes out in the theme color; the
// others are gray, never a fixed white, which is the defect already fixed in other
// places in this app.
static void pontos(float x, float y, float a) {
  float ar, ag, ab;
  int i;
  ajustes_acento(&ar, &ag, &ab);
  for (i = 0; i < RI_PAGINAS; i++) {
    float d = (i == pagina) ? 16.0f : 11.0f;
    GfxRect p = { x + (float)i * 30.0f + (16.0f - d) * 0.5f,
                  y + (16.0f - d) * 0.5f, d, d };
    if (i == pagina) gfx_cor(p, 0.5f, ar, ag, ab, a);
    else             gfx_cor(p, 0.5f, 0.34f, 0.35f, 0.40f, a * 0.9f);
  }
}

static void recintro_desenharCorpo_(Uint32 agora);
// Card of an almost full screen: enlarged only if it still fits (escala.h).
void recintro_desenhar(Uint32 agora) {
  ESCALA_SE_COUBER_INI(RI_W, RI_H);
  recintro_desenharCorpo_(agora);
  ESCALA_SE_COUBER_FIM();
}
static void recintro_desenharCorpo_(Uint32 agora) {
  float a = anim_suave(entrada), dy, y, ap, dx;
  (void)agora;
  if (entrada < 0.002f) return;

  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0,
          0.72f * entrada);

  dy = (1.0f - a) * 36.0f;
  { GfxRect p = { RI_X, RI_Y + dy, RI_W, RI_H };
    gfx_vidro_ou_solido(p, 0.030f, GFX_VIDRO_DENS_MODAL, a, 0.075f, 0.078f, 0.088f, 0.98f); }
  gfx_recorte(RI_X, RI_Y + dy, RI_W, RI_H);

  // THE PAGE CHANGE IS A SHORT SLIDE, in the direction of the key: without it the three
  // pages look like the SAME screen flickering different text, and the person loses
  // track of having moved. The card and the footer stay still; only the content moves.
  { float s = anim_suave(passo);
    dx = (1.0f - s) * 44.0f * (float)(sentido >= 0 ? 1 : -1);
    ap = a * (0.30f + 0.70f * s); }

  // --- coluna da figura ------------------------------------------------------
  { float fx = RI_X + RI_PAD + dx;
    const char *titulo = pagina == 0 ? "A aba Social"
                       : pagina == 1 ? "Recomendar um título"
                                     : "Adicionar um amigo";
    { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("NOVO NO NUVIO"),
                             150, 154, 165, 255);
      txt_desenhar_alpha(t, fx, RI_Y + dy + 64.0f, ap * 0.92f); }
    { TxtLinha t = txt_linha_corta(TXT_TITULO3, i18n(titulo),
                                   246, 247, 252, 255, RI_FIG_W);
      txt_desenhar_alpha(t, fx, RI_Y + dy + 96.0f, ap); }
    if      (pagina == 0) figPainel(fx, RI_Y + dy + 176.0f, ap);
    else if (pagina == 1) figEnviar(fx, RI_Y + dy + 192.0f, ap);
    else                  figCodigo(fx, RI_Y + dy + 230.0f, ap);
  }

  // --- coluna de recursos ----------------------------------------------------
  y = RI_Y + dy + 96.0f;
  if (pagina == 0) {
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "menu_library",
          // Casa (2026-12-15): CH+ is only named when the remote has it (teclach.h).
          teclach_existe() ? "Está no CH+" : "Está em Salvos",
          "O painel de Salvos ganhou uma segunda aba, Social — é ali que chega "
          "o que os seus amigos mandaram.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "recomendar",
          "Quem mandou, e o que disse",
          "Cada linha traz o cartaz, o nome de quem enviou, há quanto tempo e a "
          "frase que ele escolheu.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "play",
          "OK abre o título",
          "Da lista você vai direto para a página do filme ou da série, sem "
          "procurar de novo.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "avancar",
          "Chega sem você pedir",
          "O app confere ao abrir e a cada minuto. O número verde na aba conta "
          "o que você ainda não leu.", ap);
  } else if (pagina == 1) {
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "recomendar",
          "Um botão na página do título",
          "Ao lado de assistir, o botão do aviãozinho manda aquele filme ou "
          "série para um amigo.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "mais",
          "Ou direto do cartaz",
          "Segure OK em cima de qualquer cartaz e escolha \"Recomendar a um "
          "amigo\" no menu que abre.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "avancar",
          "Escolha o amigo, depois a frase",
          "Duas telas curtas: a sua lista de contatos e seis frases prontas, "
          "de \"Confia em mim\" a \"Terminei, sua vez\".", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "visto",
          "Ele recebe em até um minuto",
          "Com o app aberto, o aviso aparece na TV dele em até um minuto; "
          "fechado, assim que ele abrir.", ap);
  } else {
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "menu_profile",
          "Seu código tem seis caracteres",
          "Só letras e números, nada de símbolo — dá para ditar por telefone. "
          "Ele fica na aba Social.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "mais",
          "Um código, e os dois viram contatos",
          "Quem digitar o seu entra na sua lista e você entra na dele. Ninguém "
          "precisa fazer o caminho de volta.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "menu_search",
          "Amigos do Trakt entram sozinhos",
          "Quem você segue no Trakt vira contato automaticamente — mas só "
          "depois de ele também instalar o app.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "oculto",
          "Dá para desfazer",
          "Remover um amigo apaga o vínculo dos dois lados, junto com o que ele "
          "mandou e você ainda não leu.", ap);
  }

  // --- footer: where I am and what the key does -------------------------------
  pontos(RI_TXT_X, RI_Y + dy + RI_H - 104.0f, a);
  { const char *dica = pagina < RI_PAGINAS - 1
        ? "OK ou → para continuar · Voltar fecha"
        : "OK para começar";
    TxtLinha t = txt_linha_corta(TXT_CAPTION2, i18n(dica),
                                 140, 144, 154, 255, RI_TXT_W);
    txt_desenhar_alpha(t, RI_TXT_X, RI_Y + dy + RI_H - 62.0f, a * 0.85f); }

  gfx_sem_recorte();
}
