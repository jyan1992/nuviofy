// "More options" on the title page, see detmais.h.
#include "detmais.h"
#include "ajustes.h"
#include "anim.h"
#include "idioma.h"
#include "layout.h"
#include "plrui.h"
#include "ponteiro.h"
#include "text.h"
#include <string.h>

// THE ISLAND IS THE POSTER MENU's (ctxmenu.c, CTX_*): 420 wide, lines of 60 with a 4 gap, 14 of
// breathing room, radius 32, icon from 24 to 20 from the edge and 18 to the label. The same
// measure so the person recognises the piece from another screen.
#define DM_W      420.0f
#define DM_LINHA   60.0f
#define DM_GAP      4.0f
#define DM_PAD     14.0f
#define DM_RAIO    32.0f
#define DM_ICONE   24.0f
#define DM_VAO     16.0f    // from the circular to the island
#define DM_BORDA   40.0f    // minimum margin from the screen

static int aberto, n, foco, okArmado;
static int linhas[DMAIS_N];
static float vis, visV, focoAnim[DMAIS_N];
static Uint32 tickAnt;

void detmais_abrir(const int disp[DMAIS_N]) {
  int i;
  n = 0;
  for (i = 0; i < DMAIS_N; i++) if (disp && disp[i]) linhas[n++] = i;
  if (!n) return;
  aberto = 1; foco = 0; okArmado = 0;
  for (i = 0; i < DMAIS_N; i++) focoAnim[i] = 0.0f;
}
void detmais_fechar(void) { aberto = 0; okArmado = 0; }
void detmais_zerar(void) { detmais_fechar(); vis = visV = 0.0f; }
int detmais_aberto(void) { return aberto; }
float detmais_visivel(void) { return vis; }
int detmais_n(void) { return n; }
int detmais_acao(int l) { return l >= 0 && l < n ? linhas[l] : -1; }
int detmais_foco(void) { return foco; }

const char *detmais_rotulo(int acao) {
  switch (acao) {
    case DMAIS_TRAILER:    return "Assistir trailer";
    case DMAIS_EXPLORAR:   return "Explorar a partir daqui";
    case DMAIS_ARTE:       return "Trocar arte";
    case DMAIS_RECOMENDAR: return "Recomendar a um amigo";
    case DMAIS_SINOPSE:    return "Ler sinopse";
    case DMAIS_ESTRELAS:   return "Avaliar com estrelas";   // Casa (2026-12-15): item 50
  }
  return "";
}
// The same glyphs the circulars had in the row: whoever knew the trailer by the clapperboard finds
// it by the clapperboard.
const char *detmais_icone(int acao) {
  switch (acao) {
    case DMAIS_TRAILER:    return "aj_clapperboard";
    case DMAIS_EXPLORAR:   return "aj_compass";
    case DMAIS_ARTE:       return "arte";
    case DMAIS_RECOMENDAR: return "recomendar";
    case DMAIS_SINOPSE:    return "aj_file-text";
    case DMAIS_ESTRELAS:   return "aj_star";   // Casa (2026-12-15): item 50, the star of the rating card
  }
  return "";
}

int detmais_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto) return -1;
  k = e->type == SDL_KEYDOWN || e->type == SDL_KEYUP ? e->key.keysym.sym : 0;
  if (e->type == SDL_KEYUP && (k == SDLK_RETURN || k == SDLK_KP_ENTER)) {
    // Only the OK pressed down HERE counts: the KEYUP of the OK that opened the island does not choose.
    if (!okArmado) return -1;
    okArmado = 0; aberto = 0;
    return detmais_acao(foco);
  }
  if (e->type != SDL_KEYDOWN) return -1;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { okArmado = 1; return -1; }
  if (k == SDLK_UP && foco > 0) foco--;
  else if (k == SDLK_DOWN && foco + 1 < n) foco++;
  else if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
           k == SDLK_DELETE || k == SDLK_LEFT ||
           e->key.keysym.scancode == NV_SCANCODE_BACK) detmais_fechar();
  return -1;
}

GfxRect detmais_caixa(GfxRect anc) {
  GfxRect r;
  float h = DM_PAD * 2.0f + (float)n * DM_LINHA + (float)(n > 0 ? n - 1 : 0) * DM_GAP;
  r.w = DM_W; r.h = h;
  r.x = anc.x;
  if (r.x + r.w > NV_TELA_W - DM_BORDA) r.x = NV_TELA_W - DM_BORDA - r.w;
  // BELOW the circular, like a menu that drops from the button; near the foot of the screen (a film
  // with the four actions) it rises and covers the logo, which is not read right now.
  r.y = anc.y + anc.h + DM_VAO;
  if (r.y + r.h > NV_TELA_H - DM_BORDA) r.y = anc.y - DM_VAO - r.h;
  return r;
}

static void ptrFocar(int a, int b) { (void)b; if (aberto && a >= 0 && a < n) foco = a; }
static void ptrFora(int a, int b) { (void)a; (void)b; detmais_fechar(); }

void detmais_desenhar(GfxRect anc, float a) {
  Uint32 agora = SDL_GetTicks();
  float dt = tickAnt ? (float)(Uint32)(agora - tickAnt) * 0.001f : 0.0f;
  float p, pc, raio;
  GfxRect fim, r;
  int i;
  tickAnt = agora;
  vis = ajustes_animacoes_reduzidas() ? (aberto ? 1.0f : 0.0f)
                                      : anim_mola2(&visV, vis, aberto ? 1.0f : 0.0f, dt, 22.0f);
  for (i = 0; i < DMAIS_N; i++) {
    float alvo = aberto && i == foco ? 1.0f : 0.0f;
    focoAnim[i] = ajustes_animacoes_reduzidas() ? alvo
                  : focoAnim[i] + (alvo - focoAnim[i]) * anim_clamp(dt * 18.0f, 0.0f, 1.0f);
  }
  if (vis < 0.003f || n == 0 || a <= 0.002f) return;
  // THE CIRCULAR BECOMES THE ISLAND: the rectangle comes out of the "..." (a disc) and grows to the
  // final box, and the radius goes from half the height to the island's. The content only comes in
  // during the second half, when there is room for it.
  p = anim_clamp(vis, 0.0f, 1.0f);
  fim = detmais_caixa(anc);
  r.x = anc.x + (fim.x - anc.x) * p;
  r.y = anc.y + (fim.y - anc.y) * p;
  r.w = anc.w + (fim.w - anc.w) * p;
  r.h = anc.h + (fim.h - anc.h) * p;
  raio = anc.h * 0.5f + (DM_RAIO - anc.h * 0.5f) * p;
  ponteiro_camada();
  if (aberto) ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, ptrFora, 0, 0);
  // Casa (2026-12-12): a dark base, or the line of text behind shows through the last entry.
  gfx_cor(r, raio / r.h, 0.05f, 0.05f, 0.06f, 0.62f * a * anim_clamp(p * 2.0f, 0.0f, 1.0f));
  plrui_cartao(r, raio, a * anim_clamp(p * 2.0f, 0.0f, 1.0f));
  pc = anim_clamp((p - 0.45f) / 0.55f, 0.0f, 1.0f) * a;
  if (pc <= 0.002f) return;
  gfx_recorte(r.x, r.y, r.w, r.h);
  for (i = 0; i < n; i++) {
    GfxRect l = { fim.x + DM_PAD, fim.y + DM_PAD + (float)i * (DM_LINHA + DM_GAP),
                  fim.w - DM_PAD * 2.0f, DM_LINHA };
    float f = focoAnim[i], lum = .72f + .28f * f;
    TxtLinha t;
    if (f > 0.01f) plrui_linha_foco(l, DM_LINHA * 0.5f, f * pc);
    gfx_icone((GfxRect){ l.x + 20.0f, l.y + (l.h - DM_ICONE) * 0.5f, DM_ICONE, DM_ICONE },
              detmais_icone(linhas[i]), .953f, .949f, .937f, lum * pc);
    t = txt_linha_corta(TXT_PG_ROTULO, i18n(detmais_rotulo(linhas[i])), 243, 242, 239, 255,
                        l.w - 20.0f - DM_ICONE - 18.0f - 20.0f);
    txt_desenhar_alpha(t, l.x + 20.0f + DM_ICONE + 18.0f, l.y + (l.h - t.h) * 0.5f, lum * pc);
    if (aberto && p > 0.85f) ponteiro_alvo(l.x, l.y, l.w, l.h, ptrFocar, NULL, i, 0);
  }
  gfx_sem_recorte();
}
