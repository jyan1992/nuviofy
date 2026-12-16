// First-time explainer of "Salvos". See salvosintro.h for the why.
//
// THE QUESTION IN THE MIDDLE OF THE SCREEN, "Where should the + save?", is the part that deserves
// reading before touching, because its text was WRITTEN AGAINST the mockup.
//
// The mockup (from the sibling tvOS app) describes the option "Nuvio list"
// as "It stays on your account and on every device where you sign in". In this app that
// WOULD BE A LIE. The account only has READ RPCs for the library: sync.c calls
// `sync_pull_library` and its comment says, in plain words, that
// `sync_push_library` does not exist and cannot be added for free: a push of the local list
// before the first pull would send a short list and would DELETE items on the person's other
// devices (PLANO-CONTA-SYNC.md, section 1.6, rule 2).
//
// So the option exists, works and is useful: it is the local list of salvos.c,
// which is what fixes "without Trakt the + saves nothing", but the text on screen
// promises exactly what it delivers: it stays on this TV, and what the account sends
// from the phone keeps arriving (that does exist, and it is the pull). Promising two-way
// sync would be the same family of defect as the "NUVIO" badge stamped on the Library
// and the invented "14" rating: information that looks like data.
#include "teclach.h"
#include "salvosintro.h"
#include "salvos.h"
#include "sessao.h"
#include "catalogo.h"
#include "dados.h"
#include "ajustes.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "idioma.h"
#include "ponteiro.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SI_ARQ "salvos-intro.txt"

// Same style as the Saved panel, on purpose: the card that explains the
// novelty takes the exact place where the novelty will appear. Whoever closes
// the explainer and presses BLUE sees the layer appear in the same frame.
#define SI_X        1120.0f
#define SI_W         776.0f
#define SI_Y          24.0f
#define SI_H        1032.0f
#define SI_PAD        44.0f
#define SI_INT      (SI_W - SI_PAD * 2.0f)
// 112 and not 104: with 104 the TWO-line description ended exactly at the lower edge of the pill
// (title at y+14, description at y+52, two lines of
// 26 = y+104). On the TV capture the descenders of the second line touched
// the limit. The one-line option did not show the problem, which is why it got through.
#define SI_OPCAO_H   112.0f
#define SI_MINI_W     84.0f
#define SI_MINI_H    126.0f
#define SI_N_MINI      6
#define SI_ABRIR_MS  260.0f
#define SI_FECHAR_MS 150.0f

static int aberto, decidido, foco;
static float entrada, animFoco[2];
// Posters of what is already saved, resolved ONCE when opening. Resolving per
// frame would go back to the catalog 60 times per second to draw six images
// that do not change while the card is up.
//
// THE URL IS COPIED, and not pointed into the CatItem. See the long note in
// salvospainel.c: the catalog's item array swaps block at each
// republication and the old block is freed. Keeping the pointer here brought the
// app down on the TV a few seconds after startup, and only on the TV, because on the Mac without an
// account the catalog was never republished.
static char minis[SI_N_MINI][NV_TEX_URL_MAX];   // o poster inteiro (#361)
static int nMinis;

int sintro_aberto(void) { return aberto; }

// Up to six posters of what the person already has saved. The order is the same as the panel:
// first the local list, then what the catalog marked as naLista. With
// none, the whole block disappears from the card (see the drawing): a row of six
// gray rectangles saying "Already in your list" would be worse than not having the row.
static void juntarMinis(void) {
  // THE SAME UNION AS THE PANEL (salvos_uniao): a title with two copies in the
  // catalog ("tt123" and "tt123:1:2") does not become two identical posters here.
  static SalvosEntrada u[SALVOS_MAX + CAT_MAX];
  int i, n = salvos_uniao(u, (int)(sizeof u / sizeof u[0]));
  nMinis = 0;
  for (i = 0; i < n && nMinis < SI_N_MINI; i++) {
    const SalvoItem *s = u[i].local >= 0 ? salvos_item(u[i].local) : NULL;
    const CatItem *c = u[i].local < 0 ? cat_item(u[i].cat) : NULL;
    const char *p = s ? s->poster : (c ? c->poster : "");
    if (p[0]) snprintf(minis[nMinis++], sizeof minis[0], "%s", p);
  }
}

// Writes the mark. Without a writable folder (dados_dir() empty) this is a no-op and the card
// comes back on the next startup; that is honest, and the data log has already said why there is no
// folder. Same choice as registro.c.
static void marcarVisto(void) { dados_gravar(SI_ARQ, "1\n"); }

void sintro_primeira_vez(void) {
  char *s;
  if (decidido) return;
  decidido = 1;
  s = dados_ler(SI_ARQ);
  if (s) { free(s); return; }
  // WHOEVER ALREADY CHOSE SIMKL in Settings (#110) does not see this card: it only
  // offers Nuvio and Trakt, and OK would write one of the two over that choice.
  if (ajustes_salvos_no_simkl()) return;
  aberto = 1;
  // The focus STARTS on the option in force, and not always on the first one: the card is a
  // map of where the person is, and starting on another row would make them read that
  // the choice had already changed. Same rule as menu_abrir.
  foco = ajustes_salvos_no_trakt() ? 1 : 0;
  memset(animFoco, 0, sizeof animFoco);
  juntarMinis();
}

void sintro_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_DOWN) { if (foco < 1) foco++; return; }
  if (k == SDLK_UP)   { if (foco > 0) foco--; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    ajustes_definir_salvos_no_trakt(foco == 1);
    aberto = 0;
    marcarVisto();
    return;
  }
  // BACK ALSO CLOSES, and also writes the mark. A welcome card that reappears at every startup until
  // it is answered stops being an explanation and becomes an obstacle; whoever dismissed it keeps the setting that was already in effect, and the
  // row in Settings > Interface and account is still there to change it later.
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    aberto = 0;
    marcarVisto();
  }
}

void sintro_atualizar(float dt, Uint32 agora) {
  int i;
  (void)agora;
  if (!aberto && entrada < 0.002f) { entrada = 0.0f; return; }
  entrada = anim_rampa(entrada, aberto ? 1.0f : 0.0f, dt,
                       aberto ? SI_ABRIR_MS : SI_FECHAR_MS);
  for (i = 0; i < 2; i++) {
    float a = (aberto && i == foco) ? 1.0f : 0.0f;
    animFoco[i] = ajustes_animacoes_reduzidas()
      ? a
      : anim_mola(animFoco[i], a, dt,
                  a > animFoco[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
}

// THE ILLUSTRATION. There is no SVG renderer in this app (see gfx.h), so "figure"
// means composed primitives: three posters in a fan, each a little
// lighter than the one behind, and the white disc of the "+" touching the front one.
//
// Three rectangles and a disc cost four small-area draws. The arithmetic
// matters: gfx.c records that TWO full-screen layers already brought this
// Mali-G71 down to ~40 fps, and this card already pays a full-screen veil.
// THE BUTTON, DRAWN, next to the phrase that names it.
//
// The name alone is not enough on a TV: "CH+" is a rocker that not everyone associates with
// the word. The drawing answers before reading, and that is what the owner asked for when asking about the notice image.
//
// One shape on all platforms (owner: "standardize ... the ch+"): the neutral pill with the
// label "CH+". Before, there were three drawings: the LG blue button, the Samsung rocker and this pill on Android.
void sintro_tecla_atalho(float x, float y, float lado, float a) {
  float h = lado * 0.56f;
  GfxRect corpo = { x, y + (lado - h) * 0.5f, lado, h };
  GfxRect tecla = { corpo.x + 3.0f, corpo.y + 3.0f, corpo.w - 6.0f, corpo.h - 6.0f };
  gfx_cor(corpo, 0.42f, 0.16f, 0.17f, 0.20f, a);
  gfx_cor(tecla, 0.40f, 0.26f, 0.32f, 0.33f, a);
  { TxtLinha t = txt_linha(TXT_MINI, "CH+", 240, 242, 248, 255);
    txt_desenhar_alpha(t, tecla.x + (tecla.w - (float)t.w) * 0.5f,
                       tecla.y + (tecla.h - (float)t.h) * 0.5f, a); }
}

static void desenhaFigura(float cx, float y, float a) {
  static const float lum[3] = { 0.15f, 0.20f, 0.27f };
  int i;
  // The fan goes from cx-135 to cx+105 and the disc from cx+67 to cx+135: the set is symmetric
  // around cx, and the disc TOUCHES the front card. In the first version
  // it started at cx+96, after the edge of the last card: on the TV capture
  // the "+" looked loose in the air, with no visible relation to the stack, and the whole
  // set pulled to the right.
  for (i = 0; i < 3; i++) {
    float w = 86.0f, h = 124.0f + (float)i * 6.0f;
    GfxRect c = { cx - 126.0f + (float)i * 69.0f, y + (float)(2 - i) * 6.0f, w, h };
    gfx_cor(c, 0.09f, lum[i], lum[i] + 0.004f, lum[i] + 0.014f, a);
  }
  { GfxRect d = { cx + 60.0f, y + 84.0f, 66.0f, 66.0f };
    gfx_cor(d, 0.5f, 0.95f, 0.96f, 0.98f, a);
    gfx_icone((GfxRect){ d.x + 18.0f, d.y + 18.0f, 30.0f, 30.0f },
              "mais", 0.07f, 0.07f, 0.09f, a); }
}

// One of the two destination options. The one in force stays marked EVEN WITHOUT
// FOCUS: these are two different states and both must exist, otherwise moving the focus
// erases the indication of which one is in effect, the same mistake the detail's
// season tabs had already made.
// POINTER (#99): focus through the same variable as the arrows; the OK of a click records the
// choice through sintro_evento.
static void ponteiroOpcao(int i, int b) { (void)b; if (aberto && (i == 0 || i == 1)) foco = i; }
int sintro_teste_foco(void) { return foco; }

static void desenhaOpcao(int id, float x, float y, float f, int vigor,
                         const char *tit, const char *desc, float a) {
  GfxRect r = { x, y, SI_INT, SI_OPCAO_H };
  if (aberto && entrada > 0.99f)   // only settled (without the entry slide)
    ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroOpcao, NULL, id, 0);
  float lum = vigor ? 0.155f : 0.115f;
  int emFoco = f > 0.5f;
  gfx_cor(r, 0.16f, lum, lum + 0.004f, lum + 0.016f, a);
  // Focus = filled in the highlight color with dark text, no ring (the rule of
  // NV_COR_FOCO in layout.h). What is IN FORCE and without focus keeps the
  // gray border: it is the "where you are" separate from "where the focus is".
  if (f > 0.01f) { float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
                   gfx_cor(r, 0.16f, ar, ag, ab, f * a); }
  else if (vigor)
    gfx_rect(r, 0, GFX_ANEL, 0, 1.5f / r.w, 0, 0.16f, 0.55f, 0.56f, 0.60f, a);
  { int c = emFoco ? ajustes_tinta_foco() : 245;
    TxtLinha t = txt_linha_corta(TXT_CALLOUT, tit, c, c + 1, c + 5, 255, SI_INT - 44.0f);
    txt_desenhar_alpha(t, x + 22.0f, y + 14.0f, a); }
  if (emFoco) txt_bloco(TXT_CAPTION, desc, 60, 62, 70, x + 22.0f, y + 50.0f,
                        SI_INT - 44.0f, 25.0f, a * 0.95f, 2);
  else txt_bloco(TXT_CAPTION, desc, 166, 170, 180, x + 22.0f, y + 50.0f,
                 SI_INT - 44.0f, 25.0f, a * 0.95f, 2);
}

void sintro_desenhar(Uint32 agora) {
  float a = anim_suave(entrada), dx, x, y;
  int i;
  (void)agora;
  if (entrada < 0.002f) return;

  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.66f * entrada);

  dx = (1.0f - a) * (NV_TELA_W - SI_X);
  x = SI_X + dx + SI_PAD;
  { GfxRect p = { SI_X + dx, SI_Y, SI_W, SI_H };
    gfx_vidro_ou_solido(p, 0.035f, GFX_VIDRO_DENS_MODAL, a, 0.075f, 0.078f, 0.088f, 0.98f); }
  gfx_recorte(SI_X + dx, SI_Y, SI_W, SI_H);

  // In the mockup the place of this label is the name of the open title behind the card.
  // Here the explainer is born on the HOME, not over a title, and there is no name
  // to borrow. The label therefore says what it really is.
  { TxtLinha t = txt_linha(TXT_CAPTION2, "NOVO NO NUVIO", 150, 154, 165, 255);
    txt_desenhar_alpha(t, x, SI_Y + 38.0f, a * 0.92f); }
  { TxtLinha t = txt_linha(TXT_TITULO2, "Salvando com +", 246, 247, 252, 255);
    txt_desenhar_alpha(t, x, SI_Y + 70.0f, a); }

  y = SI_Y + 152.0f;
  desenhaFigura(SI_X + dx + SI_W * 0.5f, y, a);
  y += 160.0f;

  y += txt_bloco(TXT_CAPTION,
        "+ põe um título na sua lista para você achar de novo sem procurar. "
        "Ele não marca nada como assistido.",
        196, 200, 210, x, y, SI_INT, 30.0f, a * 0.95f, 3);
  y += 24.0f;

  // WHICH KEY REOPENS THE LIST, and it is NOT THE SAME on both devices.
  //
  // Without this line the explainer taught how to save and not how to find: the person
  // saved and did not know how to see what they saved. It was the owner who noticed.
  //
  // CH+ on every platform (owner: "standardize ... the ch+"): it is physical on every
  // remote: the LG has the blue one, but the new Samsung One Remote has no row of colors. See tools/tizen-shell.html.
  //
  // The button on the LEFT and the text indented beside it: the two form a single
  // line, and the eye catches the drawing before reading the phrase.
  //
  // THE PHRASE IS SHORT ON PURPOSE. Indented in `rec` to make room for the drawing,
  // it loses 62 px of width; with the long wording ("from the remote, opens your
  // list at any time") it started to break into two lines and pushed
  // EVERYTHING 30 px down: on the TV capture the footer tip fell on top of
  // the Trakt pill and the Settings row came out cut off by the card's edge.
  // Casa (2026-12-14): nothing about CH+ on a remote without it (teclach.h).
  if (teclach_existe()) { const float lado = 46.0f, rec = 62.0f;
    float alturaTexto;
    sintro_tecla_atalho(x, y - 2.0f, lado, a);
    alturaTexto = txt_bloco(TXT_CAPTION,
          "Depois, o CH+ abre sua lista quando quiser.",
          196, 200, 210, x + rec, y, SI_INT - rec, 30.0f, a * 0.95f, 2);
    // THE TALLER ONE DECIDES. `y` is an absolute coordinate, so the arithmetic is about the HEIGHT this line
    // occupies: the button has `lado`, the text has what txt_bloco returned. Comparing `y` with 46 (it was my first
    // reflex) tests the position on screen, not the height, and would let the next block rise
    // over the drawing.
    y += (alturaTexto > lado ? alturaTexto : lado) + 24.0f; }

  // The poster block ONLY EXISTS if there is a poster. See juntarMinis.
  if (nMinis > 0) {
    float px = x, passo = (SI_INT - SI_MINI_W) / (float)(SI_N_MINI - 1);
    { TxtLinha t = txt_linha(TXT_CAPTION2, "Já na sua lista", 150, 154, 165, 255);
      txt_desenhar_alpha(t, x, y, a * 0.9f); }
    y += 30.0f;
    for (i = 0; i < nMinis; i++) {
      GfxRect r = { px, y, SI_MINI_W, SI_MINI_H };
      // Mini requested by the width it is drawn at (SI_MINI_W=84, cap 128 by the floor): the single 640 decoded a whole poster per badge. See
      // tests/artemenor.c.
      GLuint tex = tex_obter_larg(minis[i], SI_MINI_W);
      if (tex) {
        gfx_tex_aspect_atual = tex_aspecto(minis[i]);
        gfx_rect(r, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 0.08f, 0, 0, 0, a);
        gfx_tex_aspect_atual = 0.0f;
      } else {
        gfx_cor(r, 0.08f, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                NV_COR_ESQUELETO_B, a);
      }
      px += passo;
    }
    y += SI_MINI_H + 30.0f;
  }

  { TxtLinha t = txt_linha(TXT_CAPTION2, "Onde o + deve salvar?", 150, 154, 165, 255);
    txt_desenhar_alpha(t, x, y, a * 0.9f); }
  y += 36.0f;

  desenhaOpcao(0, x, y, animFoco[0], !ajustes_salvos_no_trakt(),
               "Lista do Nuvio",
               // With an account, the "+" also goes to the profile (contapend.c).
               sessao_logada()
                 ? "Fica nesta TV e no seu perfil da conta, em todo aparelho onde você entrar."
                 : "Fica guardada nesta TV. O que você salvar no celular continua "
                   "chegando aqui pela sua conta.", a);
  y += SI_OPCAO_H + 12.0f;
  desenhaOpcao(1, x, y, animFoco[1], ajustes_salvos_no_trakt(),
               "Watchlist do Trakt",
               "Aparece também nos apps e no site que leem essa conta.", a);

  { TxtLinha t = txt_linha_corta(TXT_CAPTION,
        "Você pode mudar isso depois em Ajustes › Interface e conta.",
        144, 148, 158, 255, SI_INT);
    txt_desenhar_alpha(t, x, SI_Y + SI_H - 84.0f, a * 0.85f); }
  { TxtLinha t = txt_linha(TXT_CAPTION2, "↑ ↓ Escolher   ·   OK Confirmar",
                           132, 136, 146, 255);
    txt_desenhar_alpha(t, x, SI_Y + SI_H - 52.0f, a * 0.8f); }

  gfx_sem_recorte();
}
