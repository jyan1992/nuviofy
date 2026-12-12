// FUNDO ATRAS DOS PAINEIS. Ver fundo.h.
#include "fundo.h"
#include "ajustes.h"
#include "corviva.h"
#include "layout.h"
#include "tex_cache.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int fundo_modo(void) { return ajustes_fundo(); }

// veu = 1: the full-screen art and the mockup veil go out in a single pass
// (gfx_arte_veu) when the path allows it; returns 1 if the veil was already applied.
static int arte(GfxRect r, float raioPx, const char *c, float a, int veu) {
  GLuint t = (c && c[0]) ? tex_obter_larg(c, r.w > r.h * 1.78f ? r.w : r.h * 1.78f) : 0;
  int feito = 0;
  if (!t) { gfx_cor(r, raioPx / r.h, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a); return 0; }
  gfx_tex_aspect_atual = tex_aspecto(c);
  gfx_arte_opaca_atual = tex_opaca(c);   // opaque full screen: the light underneath is not painted
  // The veil: 40% in the middle, 62% on the left edge (+0.367 of what is missing) and 50% on the right (+0.167).
  if (veu && raioPx <= 0.0f && a >= 0.999f)
    feito = gfx_arte_veu(r, t, 0.40f, 0.367f, 0.167f, a);
  if (!feito) gfx_rect(r, t, GFX_ARTE, 0, 0, 0, raioPx / r.h, 1, 1, 1, a);
  gfx_arte_opaca_atual = 0;
  gfx_tex_aspect_atual = 0;
  return feito;
}
static int telaCheia(GfxRect r) {
  return r.x <= 0.5f && r.y <= 0.5f && r.w >= NV_TELA_W / gfx_escala() - 1 && r.h >= NV_TELA_H / gfx_escala() - 1;
}
// THE FULL-SCREEN BACKGROUND THROUGH THE IMMERSIVE LIGHT PATH (gfx_luz_canal). The usual drawing goes to a
// small frame only when the key changes, through the SAME bake as the immersive light, which the C9 shows
// correctly, and each frame pays ONE opaque quad (GFX_SNAP, the light's screen pass). The 28%
// veil of "Blurred art" goes in the same pass.
// The Frost bakes the whole direct drawing.
//
// BLURRED ART = THE TITLE IMAGE BLURRED (owner, C9, 05/10/2026: "the Blurred art still does not blur, it only darkens the background").
// Before, it was only the LIGHT of the art (the four region colors of the palette, gfx_ambiente) and depended on the
// palette of the corviva: without a palette for that url (the palette is only noted when the art is
// decoded at the highlight's ceiling, tex_cache.c) borrada() returned
// 0 and the background fell back to the SHARP art with the 40-62% veil: dark, not blurred and
// with no line in the log. Now the source is the TEXTURE of the art: the 96x54 copy of gfx_desfocado (two passes of
// GFX_BLUR, the same as "Blur unwatched" that the C9 already draws) is baked in "cover" onto the 320x180 frame;
// the bilinear of the two enlargements (96 -> 320 -> 1920) and the rest of the blur. The shapes and colors of the art stay;
// detail and text disappear. Nothing per frame beyond the usual quad: the copy and the bake are only redone when the art changes.
//
// ONE-TIME CHECK (C9, 05/10/2026: the bake of 1bcd6ebe came out dark on the
// TV and right on the Mac). The first time each background comes out opaque, one pixel of the
// SCREEN, read right after the quad, is compared with the calculation done here (Frost: the
// same calculation on the CPU; Blurred: the pixel of the small frame with the veil, and the small frame
// against the blurred copy). If it is wrong: log "[cor] fundo ... ERRADO" and the direct drawing for the session. One read of a few px per background per session.
#define CANAL_BORRADA 0
#define CANAL_FROST   1
#define K_BORRADA 0
#define K_FROST   1
// The Blurred veil: 28% behind the panels (Settings); the title page asks for more
// (fundo_borrada_veu), because the hero text sits directly on it.
#define VEU_BORRADA_PADRAO 0.28f
static float VEU_BORRADA[4] = { 0.024f, 0.027f, 0.035f, VEU_BORRADA_PADRAO };
void fundo_borrada_veu(float forca) {
  VEU_BORRADA[3] = forca < 0.0f ? VEU_BORRADA_PADRAO : forca > 1.0f ? 1.0f : forca;
}
static const char *const NOME_K[2] = { "borrada", "frost" };
static int conferido[2] = { -1, -1 };   // -1 a conferir, 1 certo, 0 errado (desenho direto)
static int conferidoAssado[2] = { -1, -1 };
int fundo_conferencia(int modo) {
  return modo == FUNDO_FROST ? conferido[K_FROST] : modo == FUNDO_BORRADA ? conferido[K_BORRADA] : -1;
}

// The Frost drawn directly at (u, v) of a full screen: base, top gradient and the three
// lights (GFX_LUZ: soft quadratic falloff).
static void refFrost(const float *ac, float u, float v, int luz, float o[3]) {
  static const float L[3][3] = { { 0.14f, 0.08f, 1.05f }, { 0.92f, 0.96f, 0.90f }, { 0.70f, 0.30f, 0.60f } };
  static const float B[3] = { 0.043f, 0.047f, 0.055f }, T[3] = { 0.082f, 0.086f, 0.102f };
  const float A = 1920.0f / 1080.0f;
  float g = v / 0.70f;
  int i, j;
  g = 1.0f - (g < 0.0f ? 0.0f : g > 1.0f ? 1.0f : g);
  for (j = 0; j < 3; j++) o[j] = B[j] * (1.0f - g) + T[j] * g;
  if (!luz) return;
  for (i = 0; i < 3; i++) {
    float px = (u - L[i][0]) * A, py = v - L[i][1], t = 1.0f - sqrtf(px * px + py * py) / L[i][2], sv, al;
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    sv = t * t * (3.0f - 2.0f * t);
    al = sv * sv * ac[9 + i];
    for (j = 0; j < 3; j++) o[j] = o[j] * (1.0f - al) + ac[i * 3 + j] * al;
  }
}
static int nivel(float c) { return (int)(c * 255.0f + 0.5f); }
// Point where the Frost light weighs most among the candidates. Returns the deviation
// (levels) between "with light" and "without light" and fills u, v and the two references.
static int pontoDeLuz(const float *ac, float *u, float *v, int ref[3], int base[3]) {
  static const float CF[3][2] = { { 0.14f, 0.08f }, { 0.92f, 0.94f }, { 0.5f, 0.5f } };
  int i, j, melhor = -1;
  for (i = 0; i < 3; i++) {
    float c[3], b[3];
    int dev = 0;
    refFrost(ac, CF[i][0], CF[i][1], 1, c); refFrost(ac, CF[i][0], CF[i][1], 0, b);
    for (j = 0; j < 3; j++) { int d = abs(nivel(c[j]) - nivel(b[j])); if (d > dev) dev = d; }
    if (dev > melhor) {
      melhor = dev; *u = CF[i][0]; *v = CF[i][1];
      for (j = 0; j < 3; j++) { ref[j] = nivel(c[j]); base[j] = nivel(b[j]); }
    }
  }
  return melhor;
}
// ONE-TIME DUMP (owner, 05/10/2026: to see on the TV what was actually drawn).
// On the FIRST time per run that each full-screen background comes out opaque, it writes
// /tmp/nuvio-fundo-<frost|borrada>.bmp (the screen right after the background, at half
// resolution) and /tmp/nuvio-fundo-<...>-assado.bmp (the 320x180 small frame,
// when there is one), and logs the checked pixel. No request file: a request the app could not
// delete dropped the C9 to 9 fps. The mark is set BEFORE writing, so a write that fails does not repeat either;
// without a writable /tmp (Android) nothing is read. NUVIO_DUMP_FUNDO_DIR replaces the /tmp (tests on the Mac).
static const char *dumpDir(void) {
  const char *d = getenv("NUVIO_DUMP_FUNDO_DIR");
  return d && d[0] ? d : "/tmp";
}
static int despejado[2];
static int despejoDevido(int k, float a) {
  if (despejado[k] || a * gfx_opacidade_grupo < 0.999f) return 0;
  if (access(dumpDir(), W_OK) != 0) { despejado[k] = 1; return 0; }
  return 1;
}
static void despejar(int k, GLuint t) {
  char cam[640];
  snprintf(cam, sizeof cam, "%s/nuvio-fundo-%s.bmp", dumpDir(), NOME_K[k]);
  printf("[fundo-dump] %s: %s", cam, gfx_tela_bmp(cam) ? "gravado" : "FALHOU");
  if (t) {
    snprintf(cam, sizeof cam, "%s/nuvio-fundo-%s-assado.bmp", dumpDir(), NOME_K[k]);
    printf(", %s: %s", cam, gfx_luz_canal_bmp(t, cam) ? "gravado" : "FALHOU");
  }
  printf("\n");
  fflush(stdout);
}
static int podeConferir(int k, GLuint t, float a) {
  return t && conferido[k] < 0 && conferidoAssado[k] != gfx_n_fundo_assados &&
         a * gfx_opacidade_grupo >= 0.999f && !gfx_efeitos_leves() && !gfx_modos_desligados;
}
// After the Frost quad (t = the small frame, 0 in the direct drawing): the one-time
// check and the one-time dump.
static void depoisDoFrost(GLuint t, const float *ac, float a) {
  const int k = K_FROST;
  int despejar_ = despejoDevido(k, a), conferir = podeConferir(k, t, a), dev, ref[3], base[3], j, erro = 0, tol;
  unsigned char tela[3] = { 0, 0, 0 }, pq[3] = { 0, 0, 0 };
  float u = 0.5f, v = 0.5f;
  if (!conferir && !despejar_) return;
  dev = pontoDeLuz(ac, &u, &v, ref, base);
  tol = 5 + dev / 5;
  if (!gfx_tela_px(u, v, tela)) return;   // inside a snapshot: nothing was read, it waits for the next one
  if (despejar_) despejado[k] = 1;
  if (t) gfx_luz_canal_px(t, u, v, pq);
  for (j = 0; j < 3; j++) { int d = abs((int)tela[j] - ref[j]); if (d > erro) erro = d; }
  if (conferir) {
    if (dev < 12) conferidoAssado[k] = gfx_n_fundo_assados;   // luz fraca demais: confere no proximo assado
    else conferido[k] = erro <= tol;
  }
  if ((conferir && dev >= 12) || despejar_) {
    printf("[cor] fundo frost %s: em %.2f,%.2f esperado %d,%d,%d (sem luz %d,%d,%d); tela %d,%d,%d; "
           "quadro pequeno %d,%d,%d%s\n",
           !t ? "direto" : conferido[k] == 1 ? "conferido" : conferido[k] == 0 ? "CONFERIDO ERRADO (desenho direto)" : "lido",
           u, v, ref[0], ref[1], ref[2], base[0], base[1], base[2], tela[0], tela[1], tela[2], pq[0], pq[1], pq[2],
           t ? "" : " (sem quadro pequeno)");
    fflush(stdout);
  }
  if (despejar_) despejar(k, t);
}

// --- ARTE BORRADA ------------------------------------------------------------
typedef struct {
  GLuint d;     // a copia desfocada de 96x54 (a arte INTEIRA, esticada)
  float asp;    // w/h da arte (0 = desconhecido: estica)
} Borrada;
// The "cover" rectangle of the art `asp` on the full screen (it may go past the edges).
static GfxRect coverTela(float asp) {
  float W = NV_TELA_W, H = NV_TELA_H, w = W, h = H;
  if (asp > 0.01f) { if (asp > W / H) w = H * asp; else h = W / asp; }
  return (GfxRect){ (W - w) * 0.5f, (H - h) * 0.5f, w, h };
}
static void pintarBorradaArte(const Borrada *b, float a) {
  float aspAnt = gfx_tex_aspect_atual;
  int opAnt = gfx_arte_opaca_atual;
  gfx_tex_aspect_atual = 0.0f; gfx_arte_opaca_atual = 0;
  gfx_rect(coverTela(b->asp), b->d, GFX_ARTE, 0, 0, 0, 0.0f, 1, 1, 1, a);
  gfx_tex_aspect_atual = aspAnt; gfx_arte_opaca_atual = opAnt;
}
// THE BAKE: the 96x54 copy stretched to the screen shows the seams of the bilinear
// (each texel becomes a 20 px ramp with a corner at both ends, and high-contrast art came out in
// bands: owner, 05/10: "hard gradient"). Here it is painted 25 times on a
// grid of +-32 px, each with alpha 1/n: the average of all of them, a box filter of about 3 texels that
// undoes the corners. Only in the bake, which is redone when the art changes; the direct drawing keeps one pass.
static void pintarBorrada(void *ctx) {
  const Borrada *b = ctx;
  float aspAnt = gfx_tex_aspect_atual;
  int opAnt = gfx_arte_opaca_atual, i, n = 0;
  GfxRect cv = coverTela(b->asp);
  gfx_tex_aspect_atual = 0.0f; gfx_arte_opaca_atual = 0;
  for (i = 0; i < 25; i++) {
    GfxRect r = cv;
    r.x += (float)(i % 5 - 2) * 16.0f; r.y += (float)(i / 5 - 2) * 16.0f;
    // the edge of the shifted copy must not let the clear show through
    r.x -= 40.0f; r.y -= 40.0f; r.w += 80.0f; r.h += 80.0f;
    gfx_rect(r, b->d, GFX_ARTE, 0, 0, 0, 0.0f, 1, 1, 1, 1.0f / (float)++n);
  }
  gfx_tex_aspect_atual = aspAnt; gfx_arte_opaca_atual = opAnt;
}
// One-time warnings per session: why Blurred did not come out through the normal path.
static void avisoBorrada(int *visto, const char *msg) {
  if (*visto) return;
  *visto = 1;
  printf("[cor] fundo borrada: %s\n", msg);
  fflush(stdout);
}
// After the Blurred quad (t = the small frame, 0 in the direct drawing).
// Checks at three points: screen == small frame with the veil (the screen pass) and
// small frame == blurred copy at the same spot of the art (the bake). The deviation of the small frame
// from the flat background goes to the log: a bake that only has
// the clear (the "almost black" of 1bcd6ebe) shows up there and in the dump.
static void depoisDaBorrada(GLuint t, const Borrada *b, float a) {
  static const float P[3][2] = { { 0.25f, 0.30f }, { 0.50f, 0.50f }, { 0.75f, 0.70f } };
  const int k = K_BORRADA;
  int despejar_ = despejoDevido(k, a), conferir = podeConferir(k, t, a), i, j;
  int erroTela = 0, erroAssado = 0, desvio = 0, iPior = 1;
  unsigned char tela[3][3], pq[3][3], cd[3][3];
  float ref[3][3];
  GfxRect cv = coverTela(b->asp);
  if (!conferir && !despejar_) return;
  memset(pq, 0, sizeof pq); memset(cd, 0, sizeof cd);
  for (i = 0; i < 3; i++) if (!gfx_tela_px(P[i][0], P[i][1], tela[i])) return;   // snapshot: waits for the next one
  if (despejar_) despejado[k] = 1;
  for (i = 0; i < 3; i++) {
    float au = (P[i][0] * NV_TELA_W - cv.x) / cv.w, av = (P[i][1] * NV_TELA_H - cv.y) / cv.h;
    int temPq = t && gfx_luz_canal_px(t, P[i][0], P[i][1], pq[i]);
    int temCd = gfx_desfocado_px(b->d, au, av, cd[i]);
    const float F[3] = { NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B };
    for (j = 0; j < 3; j++) {
      float fonte = temPq ? pq[i][j] / 255.0f : temCd ? cd[i][j] / 255.0f : F[j];
      int dt, da, dv;
      ref[i][j] = (fonte * (1.0f - VEU_BORRADA[3]) + VEU_BORRADA[j] * VEU_BORRADA[3]) * 255.0f;
      dt = abs((int)tela[i][j] - (int)(ref[i][j] + 0.5f));
      da = temPq && temCd ? abs((int)pq[i][j] - (int)cd[i][j]) : 0;
      dv = abs((int)(fonte * 255.0f + 0.5f) - nivel(F[j]));
      if (dt > erroTela) erroTela = dt;
      if (da > erroAssado) { erroAssado = da; iPior = i; }
      if (dv > desvio) desvio = dv;
    }
  }
  // The copy (96x54) and the bake (320x180) are read at the nearest texel: near an
  // edge of the blurred art they differ by a few levels because of the bilinear.
  if (conferir) conferido[k] = erroTela <= 6 && erroAssado <= 72;   // 72: o assado e a MEDIA de 25 copias deslocadas (pintarBorrada), nao a copia
  printf("[cor] fundo borrada %s: tela %d,%d,%d esperado %.0f,%.0f,%.0f (erro %d); quadro pequeno %d,%d,%d, "
         "copia desfocada %d,%d,%d (erro %d); desvio do fundo liso %d%s\n",
         !t ? "direto" : conferido[k] == 1 ? "conferido" : conferido[k] == 0 ? "CONFERIDO ERRADO (desenho direto)" : "lido",
         tela[iPior][0], tela[iPior][1], tela[iPior][2], ref[iPior][0], ref[iPior][1], ref[iPior][2], erroTela,
         pq[iPior][0], pq[iPior][1], pq[iPior][2], cd[iPior][0], cd[iPior][1], cd[iPior][2], erroAssado, desvio,
         t ? "" : " (sem quadro pequeno)");
  fflush(stdout);
  if (despejar_) despejar(k, t);
}
// The blurred copy of art `c`, or 0 (no texture yet, or the per-frame copy limit). It asks for the art
// at the screen width, like the sharp art.
static GLuint borradaCopia(GfxRect r, const char *c, float *asp) {
  GLuint src = tex_obter_larg(c, r.w > r.h * 1.78f ? r.w : r.h * 1.78f);
  *asp = src ? tex_aspecto(c) : 0.0f;
  return src ? gfx_desfocado(src, c) : 0;
}
static unsigned long hashUrl(const char *s) {
  unsigned long h = 2166136261u;
  while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
  return h & 0xffffffffu;
}
static int borrada(GfxRect r, float raioPx, const char *c, float a) {
  static int avisoSemCopia, avisoDireto;
  static GLuint ultimo;          // o ultimo quadro pequeno desenhado, e de quem
  static unsigned long ultimoH;
  Borrada b;
  unsigned long h;
  if (!c || !c[0]) return 0;
  h = hashUrl(c);
  b.d = borradaCopia(r, c, &b.asp);
  if (telaCheia(r) && raioPx <= 0.0f) {
    GLuint t = 0;
    if (!b.d) {
      // The art has not arrived yet, or the copy waits for the next frame: the small frame of this same
      // art, if there is one; otherwise the flat background with the veil.
      // DITHERED like the usual bake (below): without the noise the slow gradient of the blurred art
      // comes out in 8-bit bands on the OLED (owner, 11/10,
      // fotos1014/gradiente-banding.jpg).
      if (ultimo && ultimoH == h && glIsTexture(ultimo)) {
        gfx_luz_canal_desenhar(ultimo, a, VEU_BORRADA, 1);
        return 1;
      }
      avisoBorrada(&avisoSemCopia, "sem a copia desfocada da arte ainda (arte nao decodificada?): fundo liso");
      gfx_cor(r, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);
      gfx_cor(r, 0.0f, VEU_BORRADA[0], VEU_BORRADA[1], VEU_BORRADA[2], VEU_BORRADA[3] * a);
      return 1;
    }
    if (conferido[K_BORRADA] != 0) {
      float k[9];
      k[0] = (float)(b.d & 0xffffu); k[1] = (float)(b.d >> 16);
      k[2] = (float)(h & 0xffffu);   k[3] = (float)(h >> 16);
      k[4] = b.asp;
      k[5] = NV_COR_FUNDO_R; k[6] = NV_COR_FUNDO_G; k[7] = NV_COR_FUNDO_B;
      k[8] = 1.0f;   // versao do desenho: 1 = a copia desfocada
      t = gfx_luz_canal(CANAL_BORRADA, k, 9, pintarBorrada, &b);
    }
    if (t) {
      // DITHERED (uPar.x = 1 in GFX_SNAP, the nv_dither of gfx.c): the 320x180 small frame
      // stretched to the screen is 8 bits, and the dark gradient of the blurred art
      // was quantizing in wide bands on the OLED: the same path as the
      // Frost (dither 1) and the Cinema (dfae93b2). Noise of +-1/255, still, about
      // 6 ALU: cheap on the GLES2 of webOS/Tizen/Android.
      gfx_luz_canal_desenhar(t, a, VEU_BORRADA, 1);
      ultimo = t; ultimoH = h;
    } else {
      // DIRECT DRAWING: the cover copy on the screen and the veil on top (one more mixed screen). Without a
      // small frame, or if the check got it wrong.
      avisoBorrada(&avisoDireto, conferido[K_BORRADA] == 0 ? "desenho direto (conferencia errou)"
                                                            : "desenho direto (sem quadro pequeno)");
      pintarBorradaArte(&b, a);
      gfx_cor(r, 0.0f, VEU_BORRADA[0], VEU_BORRADA[1], VEU_BORRADA[2], VEU_BORRADA[3] * a);
    }
    depoisDaBorrada(t, &b, a);
    return 1;
  }
  // PREVIEWS (Settings > Background cards, rounded corners): the copy stretched onto the card
  // (the catalog art is 16:9, like the card) and the veil.
  if (b.d) {
    float aspAnt = gfx_tex_aspect_atual;
    gfx_tex_aspect_atual = 0.0f;
    gfx_rect(r, b.d, GFX_ARTE, 0, 0, 0, raioPx / r.h, 1, 1, 1, a);
    gfx_tex_aspect_atual = aspAnt;
  } else gfx_cor(r, raioPx / r.h, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);
  gfx_cor(r, raioPx / r.h, VEU_BORRADA[0], VEU_BORRADA[1], VEU_BORRADA[2], VEU_BORRADA[3] * a);
  return 1;
}
// FROST (acentos-mockup.html, frame 6): the light is NOT the raw accent, it is the same hue
// with L 0.42 and chroma <= 0.11 (ajustes_acento_luz): White becomes a neutral
// mist and Jade does not light up the screen. Background linear(165deg, #15161A, #0B0C0E 70%)
// and the three lights at 70%, 45% and 18%.
// THE THREE LIGHTS: color (9) and strength (3). Outside the Immersive, the highlight's light in all three, at 70/45/18%. IN THE IMMERSIVE
// (owner, 05/10: "the frost background in immersive is always black, it is not showing the immersive color") each light is a REGION of the scene (the
// same colors the Home paints), and stronger, because here they are only three
// patches and not the whole screen.
static void frostLuzes(float c[12]) {
  static const float F[3] = { 0.70f, 0.45f, 0.18f }, FI[3] = { 0.90f, 0.70f, 0.45f };
  float ac[3], k = nv_ambiente_forca < 0.0f ? 0.0f : nv_ambiente_forca > 1.0f ? 1.0f : nv_ambiente_forca;
  int i, j;
  ajustes_acento_luz(&ac[0], &ac[1], &ac[2]);
  for (i = 0; i < 3; i++) {
    for (j = 0; j < 3; j++) c[i * 3 + j] = ac[j] + (nv_ambiente_viva[i][j] - ac[j]) * k;
    c[9 + i] = F[i] + (FI[i] - F[i]) * k;
  }
}
static void frost(GfxRect r, float raioPx, float a) {
  float c[12], rr = raioPx / r.h;
  frostLuzes(c);
  gfx_cor(r, rr, 0.043f, 0.047f, 0.055f, a);   // #0B0C0E
  gfx_rect(r, 0, GFX_VEU_CSS, 1.0f, 1.0f, 0.70f, rr, 0.082f, 0.086f, 0.102f, a);   // #15161A em cima
  gfx_luz_canto(r, rr, r.w * 0.14f, r.h * 0.08f, r.h * 1.05f, c[0], c[1], c[2], c[9] * a);
  gfx_luz_canto(r, rr, r.w * 0.92f, r.h * 0.96f, r.h * 0.90f, c[3], c[4], c[5], c[10] * a);
  gfx_luz_canto(r, rr, r.w * 0.70f, r.h * 0.30f, r.h * 0.60f, c[6], c[7], c[8], c[11] * a);
}
static void pintarFrost(void *ctx) {
  (void)ctx;
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  float k = fminf(fmaxf(nv_ambiente_forca, 0.0f), 1.0f);
  frost(tela, 0.0f, 1.0f);
  // Blend toward the immersive base inside the small bake. Switching at 0.5
  // replaced the entire background in one frame while corviva was easing.
  if (k > 0.0f) {
    gfx_cor(tela, 0, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, k);
    gfx_rect(tela, 0, GFX_AMBIENTE, 0, 0, 0, 0, 1, 1, 1, k * k);
  }
}
static void frostTela(GfxRect r, float raioPx, float a) {
  float k[20];
  GLuint t = 0;
  if (!telaCheia(r) || raioPx > 0.0f) { frost(r, raioPx, a); return; }
  // IN THE IMMERSIVE THE FROST IS THE AMBIENT LIGHT (owner, 05/10: "I wanted the frost background
  // to follow the same dynamics as the Apple TV layout background in the film"). It is what the title page
  // already paints without Frost: the app's floor and the light of the scene's regions on top (gfx_ambiente, the Home bake). The three
  // Frost patches were nearly black next to that.
  if (nv_ambiente_forca >= 1.0f) {
    gfx_cor(r, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);
    // Opaque (alpha 1): the light goes through the gfx_ambiente path WITHOUT blending, the same as the
    // Home frame. At 0.998 a full screen was blended one extra time per frame, and the TCL fell to 34 fps on the title page (log of 05/10).
    gfx_ambiente(a >= 0.999f ? 1.0f : a * 0.998f);
    return;
  }
  frostLuzes(k);
  k[12] = NV_COR_FUNDO_R; k[13] = NV_COR_FUNDO_G; k[14] = NV_COR_FUNDO_B;
  k[15] = nv_ambiente_forca;
  k[16] = nv_ambiente_forca > 0.0f ? floorf(nv_tempo_viva * 12.0f) : 0.0f;
  for (int i = 0; i < 3; i++) k[17 + i] = nv_ambiente_forca > 0.0f ? nv_ambiente_viva[3][i] : 0.0f;
  if (conferido[K_FROST] != 0) t = gfx_luz_canal(CANAL_FROST, k, 20, pintarFrost, NULL);
  // DEFERRED (gfx_luz_canal_adiar): the full-screen art that comes on top (the top of the title page) reads the Frost through uAmb and comes out
  // opaque, or the scroll veil goes in the same pass as it. It does not defer when the one-time check or the one-time dump will read the screen right after the quad.
  if (t && a >= 0.999f && !podeConferir(K_FROST, t, a) && !despejoDevido(K_FROST, a) &&
      gfx_luz_canal_adiar(t, 1))
    return;
  if (t) gfx_luz_canal_desenhar(t, a, NULL, 1);
  else {
    frost(r, raioPx, a);
    if (nv_ambiente_forca > 0.0f) {
      gfx_cor(r, 0, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, nv_ambiente_forca * a);
      gfx_rect(r, 0, GFX_AMBIENTE, 0, 0, 0, 0, 1, 1, 1, nv_ambiente_forca * nv_ambiente_forca * a);
    }
  }
  if (nv_ambiente_forca <= 0.0f) depoisDoFrost(t, k, a);
}
void fundo_desenhar_modo(int modo, GfxRect r, float raioPx, const char *c, float a) {
  if (r.w < 1 || r.h < 1 || a <= 0.003f) return;
  if (modo == FUNDO_FROST) {
    frostTela(r, raioPx, a);
    return;
  }
  if (modo == FUNDO_BORRADA && borrada(r, raioPx, c, a)) return;
  if (arte(r, raioPx, c, a, raioPx <= 0.0f)) return;
  if (raioPx > 0.0f) { gfx_cor(r, raioPx / r.h, 0, 0, 0, 0.42f * a); return; }
  // The mockup veil: linear-gradient(90deg, 62%, 40% in the middle, 50%). A flat 40% and, on top, the two
  // gradient halves (GFX_VEU_CSS, nv_dither) with what is missing to reach 62% and 50% at the edges.
  // The flat part goes INSIDE the two halves (gfx_veu_css_base): a full-screen layer blended one less time per frame, the same pixel.
  gfx_veu_css_base((GfxRect){ r.x, r.y, r.w * 0.5f, r.h }, 2, 1.0f, 1.0f, 0.367f * a, 0.40f * a);
  gfx_veu_css_base((GfxRect){ r.x + r.w * 0.5f, r.y, r.w * 0.5f, r.h }, 3, 1.0f, 1.0f, 0.167f * a, 0.40f * a);
}
void fundo_desenhar(GfxRect area, const char *arteUrl, float a) {
  fundo_desenhar_modo(fundo_modo(), area, 0.0f, arteUrl, a);
}
