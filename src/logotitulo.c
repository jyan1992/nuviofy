// Ver logotitulo.h.
#include "logotitulo.h"
#include "artehero.h"
#include "gfx.h"
#include "tex_cache.h"
#include "anim.h"
#include <SDL.h>

// Casa (2026-12-18): when the logo file lands while its written name is on screen, the two cross-fade in 180 ms
// instead of swapping in one frame. A small ring remembers, per logo url, the last frame the name stood in for it.
#define LT_MEM 32
static struct { unsigned h; Uint32 nomeTick, logoDesde; } ltMem[LT_MEM];
static int ltProx;
static unsigned ltHash(const char *s) {
  unsigned h = 2166136261u;
  while (*s) h = (h ^ (unsigned char)*s++) * 16777619u;
  return h ? h : 1u;
}
static int ltAchar(unsigned h, int criar) {
  for (int i = 0; i < LT_MEM; i++) if (ltMem[i].h == h) return i;
  if (!criar) return -1;
  int i = ltProx; ltProx = (ltProx + 1) % LT_MEM;
  ltMem[i].h = h; ltMem[i].nomeTick = 0; ltMem[i].logoDesde = 0;
  return i;
}

const char *logotitulo_url(const CatItem *ci, float maxW) {
  const char *u;
  if (!ci) return NULL;
  u = artehero_logo_sessao_larg(ci, maxW);
  return u && u[0] ? u : NULL;
}

int logotitulo_desenhar(const CatItem *ci, const char *nome, TxtEstilo estilo,
                        float x, float y, float maxW, float maxH,
                        float largTexto, float a) {
  const char *u = logotitulo_url(ci, maxW);
  // A textura menor que ja existe serve enquanto a do tamanho certo decodifica
  // (o mesmo do hero): abrir o menu em cima do destaque nao pisca o nome.
  GLuint t = u ? tex_obter_logo_larg_qualquer(u, maxW) : 0;
  float asp = t ? tex_aspecto(u) : 0.0f;
  float pLogo = 1.0f;
  if (u) {
    const Uint32 agora = SDL_GetTicks();
    // Keyed by url and width: the same logo asked at two widths in one frame must not reset the other's fade.
    const unsigned h = (ltHash(u) ^ ((unsigned)(maxW + 0.5f) * 2654435761u)) | 1u;
    if (!(t && asp > 0.01f)) { int i = ltAchar(h, 1); ltMem[i].nomeTick = agora; ltMem[i].logoDesde = 0; }
    else {
      int i = ltAchar(h, 0);
      if (i >= 0 && !anim_politica_reduzida) {
        if (!ltMem[i].logoDesde && ltMem[i].nomeTick && agora - ltMem[i].nomeTick < 300u) ltMem[i].logoDesde = agora;
        if (ltMem[i].logoDesde && agora - ltMem[i].logoDesde < 180u) pLogo = (float)(agora - ltMem[i].logoDesde) / 180.0f;
        else ltMem[i].nomeTick = 0;
      }
    }
  }
  if (t && asp > 0.01f) {
    if (pLogo < 1.0f && nome && nome[0]) {
      TxtLinha l = txt_linha_corta(estilo, nome, 245, 248, 255, 255, largTexto > 0.0f ? largTexto : maxW);
      txt_desenhar_alpha(l, x, y + (maxH - (float)l.h) * 0.5f, a * (1.0f - pLogo));
    }
    float w = maxW, h = w / asp;
    GfxModo m;
    if (h > maxH) { h = maxH; w = h * asp; }
    m = tex_marca_escura(u) ? GFX_MARCA : GFX_TEXTO;
    gfx_tex_aspect_atual = 0.0f;
    gfx_rect((GfxRect){ x, y + (maxH - h) * 0.5f, w, h }, t, m,
             0, 0, 0, 0.0f, 1, 1, 1, a * pLogo);
    return 1;
  }
  if (nome && nome[0]) {
    TxtLinha l = txt_linha_corta(estilo, nome, 245, 248, 255, 255,
                                 largTexto > 0.0f ? largTexto : maxW);
    txt_desenhar_alpha(l, x, y + (maxH - (float)l.h) * 0.5f, a);
  }
  return 0;
}
