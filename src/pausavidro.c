// Casa (2026-12-18): the paused frame behind the player's glass. See pausavidro.h for the why.
#include "pausavidro.h"
#include "gfx.h"
#include "video.h"
#include "layout.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The copy waits for the pause to settle (the OSD fade, the decoder's last frame) and is never taken
// during a quick pause/play.
#define PV_ESPERA_MS 250u
// Thumbnail of the whole screen the frame is laid on, at 1/10 of the layout.
#define PV_MINI_W 192
#define PV_MINI_H 108
// A copy that never comes back (the host dropped the request) gives up instead of waiting the whole pause.
#define PV_PEDIDO_MS 1500u

enum { PV_LIVRE, PV_ESPERA, PV_PEDIDO, PV_CRU, PV_PRONTO, PV_DESISTIU };
static int estado;
static Uint32 desde, ultTique;
static GLuint cru, desf;
static GfxMini mini;
static GfxRect videoFeito;
static double posFeita;
static unsigned serie;
static float alfa;
static char chave[48];   // gfx_desfocado's key: its slot can be reused by another blur, so it is asked again every frame

#ifdef NV_ANDROID
#define pedir   video_quadro_pausa_pedir
#define pegar   video_quadro_pausa_pegar
#define largar  video_quadro_pausa_soltar
#else
static unsigned char *shotPx;
static int shotW, shotH;
#ifdef NV_SHOT_HOOKS
void pausavidro_shot_quadro(const unsigned char *rgba, int w, int h) {
  free(shotPx); shotPx = NULL;
  if (!rgba || w <= 0 || h <= 0) return;
  shotPx = malloc((size_t)w * h * 4);
  if (!shotPx) return;
  memcpy(shotPx, rgba, (size_t)w * h * 4); shotW = w; shotH = h;
}
#endif
static int pedir(void) { return shotPx != NULL; }
static unsigned char *pegar(int *w, int *h) {
  unsigned char *b;
  if (!shotPx) return NULL;
  b = malloc((size_t)shotW * shotH * 4);
  if (b) { memcpy(b, shotPx, (size_t)shotW * shotH * 4); *w = shotW; *h = shotH; }
  return b;
}
static void largar(void) {}
#endif

void pausavidro_soltar(void) {
  if (estado == PV_PEDIDO || estado == PV_CRU || estado == PV_PRONTO) largar();
  // gfx remembers the last bound texture and skips the bind: forget the name before GL can hand it out again.
  if (cru) { gfx_tex_esquecer(cru); glDeleteTextures(1, &cru); cru = 0; }
  // The blurred copy's cache entry is dropped by gfx_mini_liberar below (gfx_tex_esquecer of the source).
  desf = 0; chave[0] = 0;
  gfx_mini_liberar(&mini);
  estado = PV_LIVRE; alfa = 0.0f;
}

static int mesmoRect(GfxRect a, GfxRect b) {
  return SDL_fabsf(a.x - b.x) < 1.0f && SDL_fabsf(a.y - b.y) < 1.0f &&
         SDL_fabsf(a.w - b.w) < 1.0f && SDL_fabsf(a.h - b.h) < 1.0f;
}

static GLuint subir(const unsigned char *px, int w, int h) {
  GLuint t = 0;
  glGenTextures(1, &t);
  if (!t) return 0;
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
  gfx_tex_esquecer(0);   // the bind above went around gfx_rect's bind cache
  return t;
}

// Black screen-sized thumbnail with the sharp frame where the video sits, then gfx_desfocado on it: the
// blur also spreads into the letterbox bars a little, as real frosted glass over the picture's edge would.
static int assar(GfxRect video) {
  if (gfx_mini_ativo()) return 0;   // already inside someone else's thumbnail: try next frame
  if (!mini.fbo && !gfx_mini_alvo(&mini, PV_MINI_W, PV_MINI_H)) return -1;
  gfx_mini_comecar(&mini, 0.0f, 0.0f, (float)PV_MINI_W / NV_TELA_W);
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0, 0, 0, 0, 1.0f);
  gfx_textura_uv(video, 0, cru, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f);
  gfx_mini_terminar();
  snprintf(chave, sizeof chave, "pausavidro:%u", ++serie);
  desf = gfx_desfocado(mini.tex, chave);
  return desf ? 1 : 0;   // 0 = per-frame budget spent: try again next frame
}

void pausavidro_quadro(int ativo, GfxRect video, double pos) {
  Uint32 agora = SDL_GetTicks();
  float dt = ultTique ? (float)(agora - ultTique) / 1000.0f : 0.0f;
  ultTique = agora;
  if (!ativo) { if (estado != PV_LIVRE) pausavidro_soltar(); return; }
  // A seek while paused shows another frame: start over (the wait debounces a held key).
  if (estado != PV_LIVRE && estado != PV_ESPERA && SDL_fabs(pos - posFeita) > 0.5) pausavidro_soltar();
  if (estado == PV_LIVRE) { estado = PV_ESPERA; desde = agora; posFeita = pos; }
  if (estado == PV_ESPERA) {
    if (SDL_fabs(pos - posFeita) > 0.5) { desde = agora; posFeita = pos; }
    if (agora - desde < PV_ESPERA_MS) return;
    estado = pedir() ? PV_PEDIDO : PV_DESISTIU;
    if (estado == PV_DESISTIU) printf("[vidro] paused frame: copy not available\n");
  }
  if (estado == PV_PEDIDO) {
    int w = 0, h = 0;
    unsigned char *px = pegar(&w, &h);
    if (!px) {
      if (agora - desde >= PV_ESPERA_MS + PV_PEDIDO_MS) {
        largar(); estado = PV_DESISTIU;
        printf("[vidro] paused frame: no copy came back\n");
      }
      return;
    }
    cru = subir(px, w, h);
    free(px);
    if (!cru) { estado = PV_DESISTIU; return; }
    estado = PV_CRU;
  }
  if (estado == PV_PRONTO && !mesmoRect(video, videoFeito)) { desf = 0; estado = PV_CRU; alfa = 0.0f; }
  // Ask the cache every frame: a hit is free, and if another blur took the slot it is redone from the thumbnail
  // (0 = this frame's blur budget is spent: skip drawing this frame rather than show someone else's picture).
  if (estado == PV_PRONTO) desf = gfx_desfocado(mini.tex, chave);
  if (estado == PV_CRU) {
    int r = assar(video);
    if (r < 0) { printf("[vidro] paused frame: no FBO\n"); estado = PV_DESISTIU; return; }
    if (r == 0) return;
    videoFeito = video;
    estado = PV_PRONTO;
    printf("[vidro] paused frame blurred behind the glass\n");
  }
  if (estado == PV_PRONTO && alfa < 1.0f) {
    // ~150 ms fade in; dt is capped so a long frame does not jump.
    alfa += (dt > 0.05f ? 0.05f : dt) / 0.15f;
    if (alfa > 1.0f) alfa = 1.0f;
  }
}

void pausavidro_desenhar(GfxRect r, float raio, float a) {
  float s, u, v, du, dv;
  if (estado != PV_PRONTO || !desf || alfa <= 0.002f || a <= 0.002f || r.w <= 0.0f || r.h <= 0.0f) return;
  // The glass is drawn in its layer's coordinates (the enlarged interface multiplies them by gfx_escala);
  // the blurred copy is the whole screen, read upside down (it was rendered into an FBO).
  s = gfx_escala();
  u = r.x * s / NV_TELA_W; du = r.w * s / NV_TELA_W;
  v = r.y * s / NV_TELA_H; dv = r.h * s / NV_TELA_H;
  gfx_textura_uv(r, raio, desf, u, 1.0f - v, du, -dv, a * alfa);
  // A dark film over the picture, so the white icons and the label keep their contrast on a bright frame.
  gfx_cor(r, raio, 0, 0, 0, 0.22f * a * alfa);
}
