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

// Casa (2026-12-19): cubic-bezier(x1, y1, x2, y2) at progress x, as CSS evaluates it (x solved by bisection).
static float dmBezier(float x, float x1, float y1, float x2, float y2) {
  float lo = 0.0f, hi = 1.0f, t = x, u;
  int i;
  if (x <= 0.0f) return 0.0f;
  if (x >= 1.0f) return 1.0f;
  for (i = 0; i < 24; i++) {
    float bx;
    t = (lo + hi) * 0.5f; u = 1.0f - t;
    bx = 3.0f * u * u * t * x1 + 3.0f * u * t * t * x2 + t * t * t;
    if (bx < x) lo = t; else hi = t;
  }
  u = 1.0f - t;
  return 3.0f * u * u * t * y1 + 3.0f * u * t * t * y2 + t * t * t;
}

void detmais_desenhar(GfxRect anc, float a) {
  Uint32 agora = SDL_GetTicks();
  float dt = tickAnt ? (float)(Uint32)(agora - tickAnt) * 0.001f : 0.0f;
  float e, pc, ox, oy;
  GfxRect r;
  int i, escala = 0;
  tickAnt = agora;
  if (dt > 0.05f) dt = 0.05f;
  // Casa (2026-12-19): LIQUID GLASS UI's MENU MOTION (glass-menu.tsx, github.com/bilalgursen/liquid-glass, MIT, (c)
  // 2026 Bilal Abdullah Gursen): the popup comes in from scale 0.97 and opacity 0 in 150 ms on cubic-bezier(0.23, 1,
  // 0.32, 1), around the side that meets its trigger (--transform-origin), and leaves to 0.97 and 0 in 100 ms on the
  // same curve. It replaces our disc-to-island morph, an effect of our own (owner: follow the library, invent
  // nothing). `vis` is now the linear time of the transition; visV is no longer used.
  (void)visV;
  if (ajustes_animacoes_reduzidas()) vis = aberto ? 1.0f : 0.0f;
  else {
    // Turned back midway: vis is moved to where the new direction's curve gives the opacity already on screen, so
    // nothing jumps (the open and close curves differ at the same vis).
    static int dirAnt = -1;
    static float eAnt;
    if (dirAnt >= 0 && dirAnt != aberto && vis > 0.0f && vis < 1.0f) {
      float lo = 0.0f, hi = 1.0f, m = vis;
      int k;
      for (k = 0; k < 20; k++) {
        float em;
        m = (lo + hi) * 0.5f;
        em = aberto ? dmBezier(m, 0.23f, 1.0f, 0.32f, 1.0f) : 1.0f - dmBezier(1.0f - m, 0.23f, 1.0f, 0.32f, 1.0f);
        if (em < eAnt) lo = m; else hi = m;
      }
      vis = m;
    }
    dirAnt = aberto;
    vis = anim_clamp(vis + (aberto ? dt / 0.15f : -dt / 0.10f), 0.0f, 1.0f);
    eAnt = aberto ? dmBezier(vis, 0.23f, 1.0f, 0.32f, 1.0f) : 1.0f - dmBezier(1.0f - vis, 0.23f, 1.0f, 0.32f, 1.0f);
  }
  for (i = 0; i < DMAIS_N; i++) {
    float alvo = aberto && i == foco ? 1.0f : 0.0f;
    focoAnim[i] = ajustes_animacoes_reduzidas() ? alvo
                  : focoAnim[i] + (alvo - focoAnim[i]) * anim_clamp(dt * 18.0f, 0.0f, 1.0f);
  }
  if (vis < 0.003f || n == 0 || a <= 0.002f) return;
  e = aberto ? dmBezier(vis, 0.23f, 1.0f, 0.32f, 1.0f) : 1.0f - dmBezier(1.0f - vis, 0.23f, 1.0f, 0.32f, 1.0f);
  r = detmais_caixa(anc);
  // transform-origin: the point of the popup nearest its trigger.
  ox = anim_clamp(anc.x + anc.w * 0.5f, r.x, r.x + r.w);
  oy = anim_clamp(anc.y + anc.h * 0.5f, r.y, r.y + r.h);
  if (e < 0.999f && !gfx_transformado()) { gfx_transformar(ox, oy, 0.97f + 0.03f * e, 0.0f, 0.0f); escala = 1; }
  ponteiro_camada();
  if (aberto) ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, ptrFora, 0, 0);
  // Casa (2026-12-12): a dark base, or the line of text behind shows through the last entry.
  gfx_cor(r, DM_RAIO / r.h, 0.05f, 0.05f, 0.06f, 0.62f * a * e);
  plrui_cartao(r, DM_RAIO, a * e);
  pc = e * a;
  gfx_recorte(r.x, r.y, r.w, r.h);
  for (i = 0; i < n; i++) {
    GfxRect l = { r.x + DM_PAD, r.y + DM_PAD + (float)i * (DM_LINHA + DM_GAP),
                  r.w - DM_PAD * 2.0f, DM_LINHA };
    float f = focoAnim[i], lum = .72f + .28f * f;
    TxtLinha t;
    if (f > 0.01f) plrui_linha_foco(l, DM_LINHA * 0.5f, f * pc);
    gfx_icone((GfxRect){ l.x + 20.0f, l.y + (l.h - DM_ICONE) * 0.5f, DM_ICONE, DM_ICONE },
              detmais_icone(linhas[i]), .953f, .949f, .937f, lum * pc);
    t = txt_linha_corta(TXT_PG_ROTULO, i18n(detmais_rotulo(linhas[i])), 243, 242, 239, 255,
                        l.w - 20.0f - DM_ICONE - 18.0f - 20.0f);
    txt_desenhar_alpha(t, l.x + 20.0f + DM_ICONE + 18.0f, l.y + (l.h - t.h) * 0.5f, lum * pc);
    if (aberto) ponteiro_alvo(l.x, l.y, l.w, l.h, ptrFocar, NULL, i, 0);
  }
  gfx_sem_recorte();
  if (escala) gfx_sem_transformar();
}
