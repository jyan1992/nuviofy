// 1.3 NEWS CARD: one page. IPTV through Xtream Codes.
//
// WHY IT EXISTS: the rule in RELEASE.md. 1.3 opens a door that did not exist
// before: the Xtream server, user and password in Ajustes, and the channels in the TV Guide.
// Whoever arrived with "I pasted my Xtream address and nothing happens" needs to
// know that there is now a right place for it, and that the field from before was the one for the
// Stalker portal (MAC).
//
// THE MOLD IS THAT OF novidades12.c, reduced to one page: central card, figure on the
// left with the gfx.h primitives, column of features on the right. It is a copy
// and not a call because the functions there are `static`, and one card must not
// be able to break the other.
//
// THE MARK IS BY CONTENT: "novidades-13.txt". Whoever saw the one for 1.2 and not this one
// sees only this one.
#include "novidades13.h"
#include "dados.h"
#include "ajustes.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "idioma.h"
#define NV_ESCALA_TELA_ATIVA   // measured against the screen with the active factor (escala.h)
#include "escala.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N13_ARQ "novidades-13.txt"
#define N13_W        1440.0f
#define N13_H         800.0f
#define N13_X        ((NV_TELA_W - N13_W) * 0.5f)
#define N13_Y        ((NV_TELA_H - N13_H) * 0.5f)
#define N13_PAD        64.0f
#define N13_FIG_W     620.0f
#define N13_TXT_X     (N13_X + N13_PAD + N13_FIG_W + 56.0f)
#define N13_TXT_W     (N13_X + N13_W - N13_PAD - N13_TXT_X)
#define N13_FEAT_H    124.0f
#define N13_FEAT_ICO   64.0f
#define N13_ABRIR_MS  280.0f
#define N13_FECHAR_MS 160.0f

static int   aberto, decidido;
static float entrada;

int novidades13_aberto(void) { return aberto; }
static void marcarVisto(void) { dados_gravar(N13_ARQ, "1\n"); }

void novidades13_abrir(void) { aberto = 1; decidido = 1; entrada = 1.0f; }

void novidades13_primeira_vez(void) {
  char *s;
  if (decidido) return;
  decidido = 1;
#ifdef NV_NUVIOFY
  // Casa (2026-12-12): no inherited release-notes card opens by itself in Nuviofy
  // (they describe the original app and carry its donation links). Still reachable
  // from Settings.
  return;
#endif
  s = dados_ler(N13_ARQ);
  if (s) { free(s); return; }
  aberto = 1; entrada = 0.0f;
}

static void fechar(void) { aberto = 0; marcarVisto(); }

void novidades13_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE ||
      k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    fechar();
    return;
  }
  // Arrows swallowed: leaking would move the home's focus under the card.
}

void novidades13_atualizar(float dt, Uint32 agora) {
  (void)agora;
  if (!aberto && entrada < 0.002f) { entrada = 0.0f; return; }
  if (ajustes_animacoes_reduzidas()) { entrada = aberto ? 1.0f : 0.0f; return; }
  entrada = anim_rampa(entrada, aberto ? 1.0f : 0.0f, dt,
                       aberto ? N13_ABRIR_MS : N13_FECHAR_MS);
}

// --- FIGURE: three Ajustes lines and a guide row --------------------------------

static void focoPilula(GfxRect r, float raioPx, float a) {
  gfx_cor(r, raioPx / (r.h > 0 ? r.h : 1.0f), 0.96f, 0.96f, 0.97f, a);
}

static void linhaAjuste(float x, float y, const char *rotulo, const char *valor,
                        int foco, float a) {
  const float H = 62.0f;
  GfxRect fundo = { x, y, N13_FIG_W, H };
  if (foco) focoPilula(fundo, 10.0f, a);
  else      gfx_cor(fundo, 0.16f, 0.11f, 0.12f, 0.14f, a * 0.9f);
  { TxtLinha t = txt_linha(TXT_BODY, i18n(rotulo), foco ? 20 : 230, foco ? 21 : 232,
                           foco ? 25 : 238, 255);
    txt_desenhar_alpha(t, x + 18.0f, y + 17.0f, a); }
  { TxtLinha t = txt_linha(TXT_BODY, valor, foco ? 80 : 150, foco ? 82 : 154,
                           foco ? 90 : 165, 255);
    txt_desenhar_alpha(t, x + N13_FIG_W - 18.0f - t.w, y + 17.0f, a * 0.95f); }
}

static void figXtream(float x, float y, float a) {
  const float H = 62.0f, GAP = 8.0f;
  int i;
  // The server value is fictitious on purpose: a real address on the screen
  // would be a real address in a photo. The password is just dots, as on the screen.
  linhaAjuste(x, y,                    "Servidor Xtream", "meu-servidor.tv:8080", 1, a);
  linhaAjuste(x, y + (H + GAP),        "Usuário Xtream",  "joao",  0, a);
  linhaAjuste(x, y + 2.0f * (H + GAP), "Senha Xtream",    "\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2", 0, a);
  // One guide row, with the channels the server sent.
  { float ly = y + 3.0f * (H + GAP) + 26.0f;
    static const char *CATS[3] = { "Esportes", "Notícias", "Filmes" };
    { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("NO GUIA DE TV"), 120, 124, 134, 255);
      txt_desenhar_alpha(t, x, ly, a * 0.9f); }
    ly += 30.0f;
    for (i = 0; i < 3; i++) {
      float cx = x + (float)i * ((N13_FIG_W - 2.0f * 12.0f) / 3.0f + 12.0f);
      float cw = (N13_FIG_W - 2.0f * 12.0f) / 3.0f;
      gfx_cor((GfxRect){ cx, ly, cw, 96.0f }, 0.10f, 0.13f, 0.15f, 0.19f, a * 0.95f);
      { TxtLinha t = txt_linha(TXT_CAPTION2, i18n(CATS[i]), 200, 203, 212, 255);
        txt_desenhar_alpha(t, cx + 14.0f, ly + 12.0f, a); }
      // Three "channels" per category, just bars: real names would be real
      // brands, and the card is not an advert for any provider.
      { int k;
        for (k = 0; k < 3; k++)
          gfx_cor((GfxRect){ cx + 14.0f, ly + 42.0f + (float)k * 16.0f,
                             cw * (0.40f + 0.18f * (float)((k + i) % 3)), 8.0f },
                  0.5f, 0.30f, 0.32f, 0.38f, a * 0.9f); }
    } }
}

// --- COLUNA DE RECURSOS -----------------------------------------------------

static float feature(float x, float y, float w, const char *icone,
                     const char *tit, const char *desc, float a) {
  gfx_cor((GfxRect){ x, y + 6.0f, N13_FEAT_ICO, N13_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icone((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icone, 0.62f, 0.80f, 0.96f, a);
  { TxtLinha t = txt_linha_corta(TXT_CALLOUT, i18n(tit), 246, 247, 252, 255,
                                 w - N13_FEAT_ICO - 20.0f);
    txt_desenhar_alpha(t, x + N13_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_bloco(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + N13_FEAT_ICO + 20.0f, y + 40.0f,
                        w - N13_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 3);
    return h > N13_FEAT_H - 40.0f ? h + 40.0f : N13_FEAT_H; }
}

static void novidades13_desenharCorpo_(Uint32 agora);
// Almost full-screen card: enlarged only if it still fits (escala.h).
void novidades13_desenhar(Uint32 agora) {
  ESCALA_SE_COUBER_INI(N13_W, N13_H);
  novidades13_desenharCorpo_(agora);
  ESCALA_SE_COUBER_FIM();
}
static void novidades13_desenharCorpo_(Uint32 agora) {
  float a = anim_suave(entrada), dy, y;
  (void)agora;
  if (entrada < 0.002f) return;

  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.72f * entrada);
  dy = (1.0f - a) * 36.0f;
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): corners of 28 px
  // on the smaller side (the height), translucent background and ONE diffuse light in the highlight colour
  // coming in from the top-left corner, held to the card's corners
  // (GFX_LUZ). With the full-screen veil already paid for, it is the last large layer here.
  { GfxRect p = { N13_X, N13_Y + dy, N13_W, N13_H };
    float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
    gfx_vidro_ou_solido(p, 28.0f / N13_H, GFX_VIDRO_DENS_MODAL, a, 0.055f, 0.058f, 0.068f, 0.94f);
    gfx_luz_canto(p, 28.0f / N13_H, N13_H * 0.1f, -N13_H * 0.1f, N13_H * 0.65f, ar, ag, ab, 0.22f * a);
    gfx_recorte(N13_X, N13_Y + dy, N13_W, N13_H); }

  { float fx = N13_X + N13_PAD, fy = N13_Y + dy + 176.0f;
    { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("NOVO NA 1.3"), 150, 154, 165, 255);
      txt_desenhar_alpha(t, fx, N13_Y + dy + 64.0f, a * 0.92f); }
    { TxtLinha t = txt_linha_corta(TXT_TITULO3, i18n("Sua lista IPTV, por Xtream"),
                                   246, 247, 252, 255, N13_FIG_W + 40.0f);
      txt_desenhar_alpha(t, fx, N13_Y + dy + 96.0f, a); }
    figXtream(fx, fy, a); }

  y = N13_Y + dy + 96.0f;
  { float fx = N13_TXT_X, fw = N13_TXT_W;
    y += feature(fx, y, fw, "menu_settings",
          "Servidor, usuário e senha",
          "Em Ajustes › Interface e conta. Os três que o provedor mandou, "
          "como vieram. A senha nunca aparece em claro.", a);
    y += feature(fx, y, fw, "menu_guide",
          "Os canais entram no Guia de TV",
          "Por categoria, junto com os dos addons e do portal. OK toca, "
          "CH+ e CH− zapeiam, favoritos valem.", a);
    y += feature(fx, y, fw, "portal",
          "Portal Stalker continua onde estava",
          "O campo de antes é o do portal por MAC, agora com esse nome. "
          "Xtream é outra coisa e tem os campos dele.", a);
  }

  { TxtLinha t = txt_linha_corta(TXT_CAPTION2, i18n("OK para começar"),
                                 140, 144, 154, 255, N13_TXT_W);
    txt_desenhar_alpha(t, N13_TXT_X, N13_Y + dy + N13_H - 62.0f, a * 0.85f); }
  gfx_sem_recorte();
}
