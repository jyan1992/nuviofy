#include "botoes.h"
#include "ajustes.h"
#include "anim.h"
#include "text.h"

// Resting surface of the primary: the grey of the floating panel (0.055/0.058/
// 0.068), one step up, tinted towards blue the same way. Never #000 or pure
// neutral grey: over the translucent panel, pure neutral comes out greenish.
#define BT_REP_R 0.14f
#define BT_REP_G 0.15f
#define BT_REP_B 0.17f
// Resting text: 235, the same as the badges (badges.h). 255 over 0.15 vibrates.
#define BT_TEXTO_REP 235

// THE FOCUS COLOUR (owner, 29/09/2026): the DARKENED accent of the film player,
// not the full accent. It was the calculation of corFocoPlayer (player.c), which
// now calls this one: the focus of the round film buttons and that of the live
// pills and the rest of the app are the same colour. The accent goes 74% of the
// way from the dark panel (0.055/0.058/0.068); white and near-white go 88%, so
// they do not turn grey.
// THE TEXT COLOUR stays the owner's rule of 21/09 (ajustes_acento_tinta): only
// white or near-white accents take dark text. Darkening only helps white text
// over colour; darkened white at 88% sits at ~0.89 luminance, and dark text over
// it keeps plenty of contrast.
//
// ACCENTS OF 03/10/2026 (acentos-mockup.html): the focus colour is the accent
// ITSELF, not darkened. The new accents were already measured for this: the deep
// ones sit at the white limit at 4.6:1 and the light ones take dark ink. Darkening
// 74% would leave Dourado brown with dark ink below 7:1, and would take from the
// button the signature that links Gradiente and Textura (gfx_rect).
float botao_cor_foco(float *r, float *g, float *b) {
  return ajustes_acento_tinta(r, g, b);
}

// Focus on the GLASS: the same full pill from gfx_vidro_pilula_cheia, but in the
// darkened colour of botao_cor_foco. With or without glass, the focused button
// is the same colour.
// Casa (2026-12-18): now the Liquid Glass lens (gfx_vidro_botao_foco) with white ink, as everywhere else.
static void vidroFoco(GfxRect r, float foco, float a) {
  gfx_vidro_botao_foco(r, 0.5f, foco, a);
}

void botao_luz(GfxRect r, float foco, float a) {
  float fr, fg, fb;
  GfxRect luz;
  if (foco < 0.01f) return;
  // Vidro: foco e a pilula branca, sem brilho colorido por tras.
  if (ajustes_vidro()) return;
  botao_cor_foco(&fr, &fg, &fb);
  // 0.9x the height of slack on each side and alpha 0.35 x spring: the light of the
  // focused pill in the side menu, copied and not reinterpreted.
  luz.x = r.x - r.h * 0.9f; luz.y = r.y - r.h * 0.9f;
  luz.w = r.w + r.h * 1.8f; luz.h = r.h * 2.8f;
  gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, fr, fg, fb, 0.35f * foco * a);
}

float botao_largura(const char *rotulo, const char *icone, int primario) {
  TxtLinha l = txt_linha(TXT_DET_BOTAO, rotulo, 0, 0, 0, 255);
  float w = (float)l.w + (primario ? BOTAO_PAD_X : BOTAO_PAD_X2) * 2.0f;
  if (icone && icone[0]) w += BOTAO_ICONE + BOTAO_ICONE_GAP;
  return w;
}

int botao_superficie(GfxRect r, float foco, float a) {
  float fr, fg, fb, ti = botao_cor_foco(&fr, &fg, &fb);
  if (ajustes_vidro()) {
    // Main action: at rest the glass takes the wash and the highlight ring (so the
    // theme stays visible); in focus, the same glass pill as the detail's Play
    // (coloured highlights = glass with wash; white = full).
    gfx_vidro_sombra(r, 0.5f, a);   // Casa (2026-12-19): Liquid Glass UI drop shadow under the button (gfx_vidro_sombra).
    gfx_vidro_painel_acento(r, 0.5f, 0.55f, a);
    gfx_vidro_pilula_cheia(r, 0.5f, foco, a);
    return gfx_vidro_tinta(foco);
  }
  botao_luz(r, foco, a);
  gfx_cor(r, 0.5f, anim_mistura(BT_REP_R, fr, foco),
          anim_mistura(BT_REP_G, fg, foco), anim_mistura(BT_REP_B, fb, foco), a);
  return foco >= 0.5f ? (int)(ti * 255.0f + 0.5f) : BT_TEXTO_REP;
}

void botao_pilula(GfxRect r, const char *rotulo, const char *icone,
                  float foco, int primario, int alinhar, float a) {
  float fr, fg, fb, ti = botao_cor_foco(&fr, &fg, &fb);
  int emFoco = foco >= 0.5f;
  int c = emFoco ? (int)(ti * 255.0f + 0.5f) : BT_TEXTO_REP;
  int vidro = ajustes_vidro();
  float raio = 0.5f;
  TxtLinha l;
  float temIcone = (icone && icone[0]) ? 1.0f : 0.0f;
  float grupo, x0, padx = primario ? BOTAO_PAD_X : BOTAO_PAD_X2;

  if (vidro) {
    // The same glass in both sizes: the hierarchy remains the height (72 x 56), and
    // the highlight wash only goes on the primary. Focus is the full pill in the
    // highlight (white in the default theme) with the contrasting ink.
    if (primario) c = botao_superficie(r, foco, a);
    else {
      gfx_vidro_sombra(r, 0.5f, a);   // Casa (2026-12-19): Liquid Glass UI drop shadow under the button (gfx_vidro_sombra).
      gfx_vidro_painel(r, 0.5f, 0.55f, a);
      vidroFoco(r, foco, a);
      c = gfx_vidro_tinta(foco);
    }
  } else if (primario) {
    botao_superficie(r, foco, a);
  } else {
    botao_luz(r, foco, a);
    // The centre only exists at focus size; at rest it is the outline. The ring
    // thickness is a fraction of the HEIGHT (the SDF normalises by it): 1.5 px at 56 px.
    // (23/09) At rest there is a centre too: the dark surface of the neighbouring
    // circular buttons (BT_REP), slightly translucent. The outline alone vanished
    // over light and coloured art: "Play from beginning" was unreadable over One Piece.
    gfx_cor(r, raio, anim_mistura(BT_REP_R, fr, foco),
            anim_mistura(BT_REP_G, fg, foco), anim_mistura(BT_REP_B, fb, foco),
            (0.82f + 0.18f * foco) * a);
    if (foco < 0.99f)
      gfx_anel(r, raio, 1.5f, 1, 1, 1, 0.22f * (1.0f - foco) * a);
  }

  l = txt_linha(TXT_DET_BOTAO, rotulo, c, c, c, 255);
  // Casa (2026-12-19): the label and glyph scale with the focused glass (Liquid Glass UI host scale).
  int cont = gfx_vidro_conteudo_ini(r);
  grupo = (float)l.w + temIcone * (BOTAO_ICONE + BOTAO_ICONE_GAP);
  x0 = alinhar ? r.x + padx : r.x + (r.w - grupo) * 0.5f;
  if (temIcone > 0.0f) {
    float ic = (float)c / 255.0f;
    GfxRect ig = { x0, r.y + (r.h - BOTAO_ICONE) * 0.5f, BOTAO_ICONE, BOTAO_ICONE };
    gfx_icone(ig, icone, ic, ic, ic, a);
    x0 += BOTAO_ICONE + BOTAO_ICONE_GAP;
  }
  txt_desenhar_alpha(l, x0, r.y + (r.h - (float)l.h) * 0.5f, a);
  gfx_vidro_conteudo_fim(cont);
}

void botao_disco(GfxRect r, const char *icone, float foco, float a) {
  float fr, fg, fb, ti = botao_cor_foco(&fr, &fg, &fb);
  float ic = foco >= 0.5f ? ti : 1.0f;
  int vidro = ajustes_vidro();
  // The glyph measures a third of the disc: a proportion measured on the device
  // (detail.h, NV_DETW2_CIRC_GLIFO).
  float g = r.w * 0.333f;
  GfxRect ig = { r.x + (r.w - g) * 0.5f, r.y + (r.h - g) * 0.5f, g, g };
  if (vidro) {
    ic = foco >= 0.5f ? (float)gfx_vidro_tinta(foco) / 255.0f : 1.0f;
    gfx_vidro_sombra(r, 0.5f, a);   // Casa (2026-12-19): Liquid Glass UI drop shadow under the button (gfx_vidro_sombra).
    gfx_vidro_painel(r, 0.5f, 0.55f, a);
    vidroFoco(r, foco, a);
  } else {
    botao_luz(r, foco, a);
    gfx_cor(r, 0.5f, anim_mistura(BT_REP_R, fr, foco),
            anim_mistura(BT_REP_G, fg, foco), anim_mistura(BT_REP_B, fb, foco), a);
  }
  { int cont = gfx_vidro_conteudo_ini(r);   // Casa (2026-12-19): the label and glyph scale with the focused glass (Liquid Glass UI host scale).
    gfx_icone(ig, icone, ic, ic, ic, a);
    gfx_vidro_conteudo_fim(cont); }
}
