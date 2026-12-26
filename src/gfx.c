#include "gfx.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include "gfx_smartphone_png.h"
#include "layout.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "anim.h"
#include "corviva.h"
#include "gpunivel.h"
#include "ajustes.h"
#include "esmaecer.h"

// THE BLEND, with its remembered state. gfx_rect turns blending off for an
// opaque drawing and restores it to what it was, not to "on", because whoever
// generates the blur and the baked light already turned it off around several
// drawings.
static int blendLigado = 1;
static void gfxBlend(int on) {
  if (on) glEnable(GL_BLEND); else glDisable(GL_BLEND);
  blendLigado = on ? 1 : 0;
}

// One program per mode, and the uniforms of each one: the positions do NOT
// match between programs, so keeping a single set would return garbage in the
// second shader that used the same variable.
// The GFX_VIDRO own uniforms, in the order of Programa.vid.
enum { VID_V0, VID_V1, VID_UVPX, VID_SCRT, VID_SCRB, VID_ARO, VID_AROLUZ, VID_LUZBORDA,
       VID_LUZDIR, VID_ESPEC, VID_DENS, VID_AMOSTRA, VID_RUIDO, VID_RUIDOESC, VID_IRIS, VID_BRILHO, VID_NU };
static const char *const VID_NOMES[VID_NU] = {
  "uV0", "uV1", "uUvPx", "uScrT", "uScrB", "uAro", "uAroLuz", "uLuzBorda",
  "uLuzDir", "uEspec", "uDens", "uAmostra", "uRuido", "uRuidoEsc", "uIris", "uBrilho" };
typedef struct {
  GLuint prog;
  GLint rect, tela, tex, foco, reflexo, par, raio, cor, asp, texAsp, forcarCover, veuTela, heroiVeu, borda, varre, veu, desl, fundo,
        grad0, grad1, grad2, tempo, reg0, reg1, reg2, reg3, vaza, acento;
  GLint amb, ambOn;         // uAmb/uAmbOn: only the three art modes with a ramp
  GLint texB, texAspB, alfaB;   // camadas do destaque (gfx_hero_camadas)
  GLint alt;     // uAlt: height of the rect in target pixels (the 1 px ramp of the SDF)
  GLint margem;  // uMargem of the VS: 1 px of slack on the quad of the SDF modes
  GLint jan;     // uJan: janela do GFX_JANELA
  GLint peso;    // uPeso: GFX_TEXTO faux-bold scale/offsets in highp
  GLint dither;  // uDither: amplitude, 0 disables colour and alpha noise
  GLint leve;    // uLeve: 1 = efeitos leves (sem dither), ver gfx_definir_efeitos_leves
  GLint sub;     // uSub of the VS: the part of the rect that gets drawn (gfx_sombra_vazada)
  float subAtual[4];
  GLint din;     // uDin: top color and fall of the bottom of the Dynamic (GFX_VITRINE_DIN)
  GLint vid[VID_NU];   // os uniforms do GFX_VIDRO (VID_NOMES), postos por gfx_vidro
  GLint giro;    // uGiro do VS: rotacao de grupo (gfx_girar)
  float giroAtual[4];
  float ditherAtual;
  float altAtual, margemAtual, leveAtual;  // the last value sent: only calls GL if it changes
  float telaAtual[2];       // the uTela sent (changes only inside a thumbnail)
} Programa;
static Programa progs[GFX_NMODOS];
static int progAtual = -1;
// Aspect of the current texture, for the "cover". It is global because the
// drawing is immediate: the caller sets it before each rect with a texture.
float gfx_tex_aspect_atual = 0.0f;
int gfx_arte_opaca_atual = 0;
float gfx_janela_atual[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
// TEXTURE (highlight color "Textura"): the one of the title on stage, set once
// per frame by ajustes_textura_quadro. 0 = off.
static GLuint txTex;
static float txJan[4], txAsp, txForca, txVeu, txVeuBranco, txUv[4];
void gfx_textura_definir(GLuint tex, const float janela[4], float aspecto,
                         float forca, float veu, int veuBranco) {
  txTex = tex;
  if (!tex || !janela) return;
  memcpy(txJan, janela, sizeof txJan);
  txAsp = aspecto; txForca = forca; txVeu = veu; txVeuBranco = veuBranco ? 1.0f : 0.0f;
}
int gfx_textura_ativa(void) { return txTex != 0; }
// Casa (2026-12-18): a crop of ANY texture inside a rounded rect, through the GFX_TEXTURA shader (uJan = the crop,
// no veil, full strength). Used by pausavidro.c for the paused frame behind the player's glass. A negative dv reads
// the crop upside down (FBO targets). Drawing is immediate, so the title's crop (txUv) is restored right after.
void gfx_textura_uv(GfxRect r, float raio, GLuint tex, float u, float v, float du, float dv, float a) {
  float ant[4];
  if (!tex || a <= 0.002f) return;
  memcpy(ant, txUv, sizeof ant);
  txUv[0] = u; txUv[1] = v; txUv[2] = du; txUv[3] = dv;
  gfx_rect(r, tex, GFX_TEXTURA, 1.0f, 0, 0, raio, 0, 0, 0, a);
  memcpy(txUv, ant, sizeof ant);
}
float gfx_card_forcar_cover_atual = 0.0f;
float gfx_card_veu_tela_atual = 0.0f;
float gfx_card_heroi_veu_atual[4];
// The part of the rect that the next gfx_rect draws (uSub). Only gfx_sombra_vazada
// touches it, and it returns (0,0,1,1) before leaving.
static float subAtual[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
// Layers of the highlight (gfx_hero_camadas): layer B is the background, read by
// gfx_rect in the immediate drawing that the function triggers.
static GLuint camTexB;
static float  camAspB, camAlfaB;
// 1 = draw the light edge that marks the poster in focus; 0 = do not draw it.
// It lives here, and not in a parameter of gfx_rect, for the same reason as the
// texture aspect: there are dozens of calls and the answer is the same for all
// of them within the same frame. The screen sets it, from the person's setting.
float gfx_borda_foco_atual = 1.0f;
// Offset of the specular band of the poster in focus (revela.h): 0 = at the
// resting place. Same regime as the edge: global, and whoever moves it returns it to 0.
float gfx_varre_atual = 0.0f;
// THE BASE VEIL INSIDE THE ART (gfx.h, gfx_veu_card_atual).
float gfx_veu_card_atual[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
int gfx_veu_na_arte = 0;
// Horizontal slide of the ART inside the highlight rectangle (GFX_HERO,
// GFX_HERO_CHEIO, GFX_VITRINE), as a fraction of its width: the image moves while
// the ramps/veil stay still; what goes out of the rectangle is not painted. 0 = in place.
// Same regime as the edge: global, and whoever moves it returns it to 0.
float gfx_desliza_atual = 0.0f;
float gfx_opacidade_grupo = 1.0f;
float gfx_osd_mult = 1.0f;
float gfx_hdr_ui = 1.0f;
int gfx_hdr_output;
// Real size of the screen target (in retina, larger than 1920x1080). Kept here
// because every FBO switch has to restore the viewport with it.
static int telaW = (int)NV_TELA_BASE_W, telaH = (int)NV_TELA_BASE_H;
// THUMBNAIL (gfx_mini_*): the layout space that the VS maps to the viewport and
// the scale of the target. Outside it, the full screen as usual.
static float uTelaW = NV_TELA_BASE_W, uTelaH = NV_TELA_BASE_H;
static int   miniAtiva, miniPxW, miniPxH;
static float miniX0, miniY0, miniEsc;
// The SCREEN target (the last gfx_tamanho_alvo): the unit of gfx_fill_gpu. The
// small targets (baked light, snapshot) change telaW internally and count by
// their own size.
static int telaRealW = (int)NV_TELA_BASE_W, telaRealH = (int)NV_TELA_BASE_H;
// A tesoura ligada por gfx_recorte, em pixels do alvo (origem embaixo).
static int recorteAtivo;
static GLint recorteBox[4];
// Pixels that the quad `r` (layout) paints on the current target: clipped by the
// target and by the scissor, in screen-target units. Ignores rotation and
// thumbnail (approximate).
static double fillGpuArea(GfxRect r, const float sub[4]) {
  float ex = (float)telaW / NV_TELA_W, ey = (float)telaH / NV_TELA_H;
  float x0 = (r.x + r.w * sub[0]) * ex, x1 = (r.x + r.w * sub[2]) * ex;
  float y0 = (NV_TELA_H - (r.y + r.h * sub[3])) * ey, y1 = (NV_TELA_H - (r.y + r.h * sub[1])) * ey;
  if (x0 < 0.0f) x0 = 0.0f;
  if (y0 < 0.0f) y0 = 0.0f;
  if (x1 > (float)telaW) x1 = (float)telaW;
  if (y1 > (float)telaH) y1 = (float)telaH;
  if (recorteAtivo) {
    float sx0 = (float)recorteBox[0], sy0 = (float)recorteBox[1];
    float sx1 = sx0 + (float)recorteBox[2], sy1 = sy0 + (float)recorteBox[3];
    if (x0 < sx0) x0 = sx0;
    if (y0 < sy0) y0 = sy0;
    if (x1 > sx1) x1 = sx1;
    if (y1 > sy1) y1 = sy1;
  }
  if (x1 <= x0 || y1 <= y0 || telaRealW <= 0 || telaRealH <= 0) return 0.0;
  return (double)(x1 - x0) * (double)(y1 - y0) / ((double)telaRealW * (double)telaRealH);
}
/* Screen target pixels per layout unit (1920 wide): 1 at 1080p, 2 at 4K. */
float gfx_px_por_unidade(void) { return (float)telaRealW / NV_TELA_W; }
void gfx_tamanho_alvo(int w, int h) {
  telaW = w; telaH = h; telaRealW = w; telaRealH = h;
#ifdef NV_TOUCH_UI
  uTelaW = NV_TELA_W; uTelaH = NV_TELA_H;
#endif
}
void gfx_tamanho_tela(int *w, int *h) { *w = telaRealW; *h = telaRealH; }
// Interface size (gfx.h). escAtiva multiplies the layout rectangle before
// anything else: the SDF, the radii and the thicknesses are fractions of the rect
// itself, and uAlt comes out of the height ALREADY enlarged, so the edge ramp keeps
// 1 px of the target. The internal full-screen passes (baked light, snapshot, blurs)
// turn the factor off: they work in real screen, not in layer layout.
static float escUi = 1.0f, escTxt = 1.0f, escAtiva = 1.0f, miniEscAnt = 1.0f;
static int escUiFixa;   // NUVIO_TAMANHO_UI (capturas): Ajustes nao sobrescreve
// TEXT AND COMPONENT SCALE (gfx.h): multiplies what the "Interface size" does not
// cover. The enlarged layers use the product (gfx_escala_ui); home, detail and
// library only enable it (gfx_escala_txt_entrar).
void gfx_escala_ui_definir(float s) { if (!escUiFixa) escUi = (s >= 0.8f && s <= 2.0f) ? s : 1.0f; }
// Home: temporary boost of the enlarged layer (the player OSD in the Netflix
// style). Returns the previous value for gfx_escala_ui_restaurar.
float gfx_escala_ui_reforcar(float k) { float a = escUi; escUi = escUi * k; return a; }
void gfx_escala_ui_restaurar(float anterior) { escUi = anterior; }
void gfx_escala_txt_definir(float s) { escTxt = (s >= 0.8f && s <= 1.5f) ? s : 1.0f; }
float gfx_escala_ui(void) { return escUi * escTxt; }
float gfx_escala_ui_base(void) { return escUi; }
float gfx_escala_txt(void) { return escTxt; }
float gfx_poster_k(void) { return escAtiva != 1.0f ? 1.0f / escTxt : 1.0f; }
float gfx_escala(void) { return escAtiva; }
float gfx_escala_entrar(void) { float a = escAtiva; escAtiva = escUi * escTxt; return a; }
float gfx_escala_tela_txt(void) { return (escTxt != 1.0f && escAtiva == escTxt) ? escTxt : 1.0f; }
float gfx_escala_txt_entrar(void) { float a = escAtiva; escAtiva = escTxt; return a; }
void gfx_escala_sair(float anterior) { escAtiva = anterior; }
// GROUP TRANSFORM (gfx_transformar): scale around (ox, oy) and offset, in layout
// coordinates, BEFORE the layer factor. The internal passes (ESC_REAL, thumbnail)
// turn it off together with the factor.
static struct { int on; float ox, oy, s, dx, dy; } gfxTr, miniTrAnt, vidConteudoAnt;   // Casa (2026-12-19): + gfx_vidro_conteudo_ini
static float miniDeslAnt;   // Casa (2026-12-15): see gfx_deslocar_tela
static float miniDeslAntY;
void gfx_transformar(float ox, float oy, float s, float dx, float dy) {
  gfxTr.on = !(s == 1.0f && dx == 0.0f && dy == 0.0f);
  gfxTr.ox = ox; gfxTr.oy = oy; gfxTr.s = s; gfxTr.dx = dx; gfxTr.dy = dy;
}
void gfx_sem_transformar(void) { gfxTr.on = 0; }
// Casa (2026-12-15): SCREEN SLIDE (item 30, the section change slides like the hero). A horizontal offset in
// layout units applied AFTER the group transform, so the screens that use gfx_transformar inside (and call
// gfx_sem_transformar) still slide as a whole. Off in the internal passes, like the group transform.
static float gfxDeslX;
// Casa (2026-12-15): and a vertical one, for the hero that changes row (the old title leaves upwards, the new
// one comes from below). Same rules as gfxDeslX.
static float gfxDeslY;
// Casa (2026-12-15): while the photo of the outgoing section is taken, video holes are not punched (gfx_foto_comecar).
static int furosSuprimidos;
void gfx_furos_suprimir(int on) { furosSuprimidos = on; }
void gfx_deslocar_tela(float dx) { gfxDeslX = dx; }
void gfx_deslocar_tela_y(float dy) { gfxDeslY = dy; }
int gfx_transformado(void) { return gfxTr.on; }
// GROUP ROTATION (gfx_girar): cos, sin and the pivot in target pixels. Identity
// = (1, 0, 0, 0). Applied at the vertex, after the layer factor.
static float giroLayout[3];          // angle and pivot as the caller asked
static int   giroOn;
void gfx_girar(float rad, float cx, float cy) {
  giroOn = rad != 0.0f;
  giroLayout[0] = rad; giroLayout[1] = cx; giroLayout[2] = cy;
}
void gfx_sem_girar(void) { giroOn = 0; }
#define GFX_TR_RECT(x, y, w, h) do { if (gfxTr.on) { \
    x = gfxTr.ox + ((x) - gfxTr.ox) * gfxTr.s + gfxTr.dx; \
    y = gfxTr.oy + ((y) - gfxTr.oy) * gfxTr.s + gfxTr.dy; \
    w *= gfxTr.s; h *= gfxTr.s; } \
    x += gfxDeslX; y += gfxDeslY; } while (0)
#define ESC_REAL_INI() float escGuard_ = escAtiva, deslGuard_ = gfxDeslX, deslGuardY_ = gfxDeslY; int trGuard_ = gfxTr.on, giGuard_ = giroOn; escAtiva = 1.0f; gfxTr.on = 0; giroOn = 0; gfxDeslX = 0.0f; gfxDeslY = 0.0f
#define ESC_REAL_FIM() escAtiva = escGuard_; gfxTr.on = trGuard_; giroOn = giGuard_; gfxDeslX = deslGuard_; gfxDeslY = deslGuardY_

static GLuint snapFbo = 0, snapTex = 0;
static int snapW = 0, snapH = 0;
// The screen target saved while the drawing goes to the snapshot: gfx_recorte
// converts layout to pixels using the size of the TARGET, and with the screen's
// one the clip of a row fell in the wrong place of the FBO.
static int snapTelaW = 0, snapTelaH = 0, snapAtivo = 0;
// The target that was bound before: it goes back to THAT one, not to 0. Same
// discipline as gfx_desfocado: whoever draws the screen into an FBO (the capture
// tests with a hidden window) does not lose the target in the middle of the frame.
static GLint snapFboAnt = 0, snapVpAnt[4];
// Two targets: the gaussian blur is separable, so one pass writes to the second
// and the other goes back to the first.
static GLuint borFbo[4] = {0,0,0,0}, borTex[4] = {0,0,0,0};
static int borW = 0, borH = 0;

static const char *VS =
  NV_GLSL_PREFIXO
  "attribute vec2 aPos;\n"
  "uniform vec4 uRect;\n"
  "uniform vec2 uTela;\n"
  // 1 PX MARGIN IN THE SDF MODES. The quad used to be the rect itself, so everything
  // the SDF painted with d > 0 fell outside it and was cut: the outer half of the
  // edge ramp vanished on the straight sides (the edge came out hard, with a pixel
  // step when the rect moves in fractions), and GFX_ANEL, which is centered on the
  // edge, lost the outer half of the stroke on the straight sides but kept it at
  // the corners: a 1 px stroke on the straight parts and 2 px on the curve, a
  // "broken" outline.
  // With the margin the whole ramp fits in the quad; vUv stays 0..1 ON THE RECT (the
  // margin comes out with vUv slightly outside that, and the SDF gives coverage 0 there).
  // uMargem is 0 in the modes without SDF (text, icons, ramps) and in the sharp-corner
  // rect (radius 0), which stay the same: see gfx_rect.
  // An empty or inverted rect does not grow: the division below must never see zero.
  "uniform float uMargem;\n"
  "varying highp vec2 vUv;\n"
  // vAmb: the position of the fragment ON SCREEN, in 0..1 (x from the left, y from
  // the bottom, the orientation of gl_FragCoord), to read the baked ambient light.
  // It is the same number that gl_FragCoord.xy divided by the target size gives,
  // only interpolated from the vertex. MEASURED on the C9 (Mali-G71): deriving the
  // texture coordinate from gl_FragCoord in the fragment cost ~15 ms per full-screen
  // pass (home rows at 45 fps; 60 only with this change); interpolated, nothing.
  // At pixel centers both numbers are equal.
  "varying highp vec2 vAmb;\n"
  // uSub: the PART of the rect that the quad covers (x0, y0, x1, y1 as a fraction of
  // it; (0,0,1,1) = the whole rect). vUv stays measured on the whole rect, so the
  // fragment of a part is the SAME as in the whole drawing, and that is what lets
  // gfx_sombra_vazada skip the middle of a shadow that an opaque panel covers.
  // The 1 px margin only grows on the sides of the part that are edges of the rect.
  "uniform vec4 uSub;\n"
  // uGiro: group rotation (gfx_girar), cos, sin and the pivot in pixels. The default
  // of a freshly linked uniform is 0, so gfx_iniciar sends (1, 0, 0, 0) to every
  // program: with cos 0 everything would collapse onto the pivot.
  "uniform vec4 uGiro;\n"
  "void main(){\n"
  "  vec2 a = mix(uSub.xy, uSub.zw, aPos);\n"
  "  vec2 sg = mix(-step(uSub.xy, vec2(0.0)), step(vec2(1.0), uSub.zw), aPos);\n"
  "  vec2 e = sg * uMargem * step(0.5, min(uRect.z, uRect.w));\n"
  "  vUv = a + e / max(uRect.zw, vec2(0.5));\n"
  "  vec2 p = uRect.xy + a * uRect.zw + e;\n"
  "  vec2 dg = p - uGiro.zw;\n"
  "  p = uGiro.zw + vec2(dg.x*uGiro.x - dg.y*uGiro.y, dg.x*uGiro.y + dg.y*uGiro.x);\n"
  "  vAmb = vec2(p.x/uTela.x, 1.0-p.y/uTela.y);\n"
  "  gl_Position = vec4(p.x/uTela.x*2.0-1.0, 1.0-p.y/uTela.y*2.0, 0.0, 1.0);\n"
  "}\n";

// The SDF corrects for the aspect of the rect (uAspect), otherwise the corner of a
// landscape card comes out oval.
// ONE PROGRAM PER MODE. This used to be a single shader with a `uniform int
// uModo` and eight paths. Even with the if being coherent for the whole drawing,
// the GPU reserves registers for the WORST path of the shader, and fewer free
// registers means fewer fragments in flight at the same time: the Mali-G71 of this
// TV delivered ~40 fps with only two full-screen layers.
// With a lean program per mode each drawing uses only what it needs.
// Size of the blurred copy (gfx_desfocado); GFX_SNAP needs it in the shader.
#define NV_DESF_W 96
#define NV_DESF_H 54
#define NV_STR_(x) #x
#define NV_STR(x) NV_STR_(x)

#include "gfx_sgsr.h"
#include "gfx_upscale.h"

static const char *FS_CABECA =
  NV_GLSL_PREFIXO
  "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
  "varying highp vec2 vUv;\n"
  "varying highp vec2 vAmb;\n"
  "#else\n"
  "varying mediump vec2 vUv;\n"
  "varying mediump vec2 vAmb;\n"
  "#endif\n"
  "uniform sampler2D uTex;\n"
  "uniform float uFoco;\n"
  "uniform float uBorda;\n"
  "uniform float uVarre;\n"
  "uniform vec4  uVeu;     // GFX_CARD: dois veus da base (fracao, alfa)\n"
  "uniform float uDesliza;\n"
  "#if !defined(GL_ES) || defined(GL_FRAGMENT_PRECISION_HIGH)\n"
  "uniform highp vec2 uPar;\n"
  "#else\n"
  "uniform mediump vec2 uPar;\n"
  "#endif\n"
  "uniform float uRaio;\n"
  "uniform vec4  uCor;\n"
  "uniform float uAspect;\n"
  "uniform float uTexAsp;   // w/h da TEXTURA; 0 = nao ajustar\n"
  "uniform float uForceCover;\n"
  "uniform float uVeuTela;   // GFX_CARD: os veus de borda da tela de perfis, no fragmento (gfx.h)\n"
  "uniform vec4  uJan;\n"
  // THE PAGE BACKGROUND COLOR, for the ramps that dissolve the art into it (highlight,
  // full highlight, detail). It was vec3(0.051) hardcoded in each one; with the
  // stylized dynamic theme the background is tinted (layout.h, NV_COR_FUNDO_R), and
  // a hardcoded ramp would leave a seam where the art ends.
  "uniform vec3  uFundo;\n"
  "uniform vec3  uAcento;\n"
  // Live color: gradient stops, clock, region lights and the "fade out" of the ramps
  // (immersive: the art fades in alpha instead of merging into the background, and
  // what shows through is the ambient light). Each program only declares what it
  // actually uses; the rest disappears at link and goes back to -1.
  "uniform vec3  uGrad0;\n"
  "uniform vec3  uGrad1;\n"
  "uniform vec3  uGrad2;\n"
  "uniform float uTempo;\n"
  "uniform vec3  uReg0;\n"
  "uniform vec3  uReg1;\n"
  "uniform vec3  uReg2;\n"
  "uniform vec3  uReg3;\n"
  "uniform float uVaza;\n"
  "uniform vec4  uDin;\n"
  // THE BAKED AMBIENT LIGHT, READ BY THE ART'S OWN SHADER (30/09/2026).
  //
  // With the immersive theme the full-screen highlight comes out with alpha = 1 - ramp
  // (uVaza) and is MIXED over the ambient light painted before it: two full-screen
  // layers, one of them with the screen read that the mixing requires. MEASURED on the
  // C9 (Mali-G71, home idle, immersive): 44 fps; without the highlight, 60; without the
  // light, 53. Here the light enters as a SECOND TEXTURE (uAmb, unit 1, in screen
  // coordinates) and the mixing is done in the fragment: mix(c, amb, ramp) is exactly
  // c*a + amb*(1-a) with a = 1 - ramp, the same pixel as the blend, only OPAQUE and
  // without reading the screen. The light quad underneath stops being painted
  // (gfx_ambiente "pendente", see gfx_rect). uAmbOn enables the path; the UV of the
  // light is vAmb, the screen position coming from the vertex shader, not gl_FragCoord
  // (see the VS).
  "uniform sampler2D uAmb;\n"
  "uniform float uAmbOn;\n"
  // HIGHLIGHT LAYERS IN A SINGLE PASS (gfx_hero_camadas, GFX_*_CAM). During the
  // crossfade the art that leaves and the one that enters were TWO full-screen passes
  // mixed over the light painted before: three screens, two of them reading the
  // screen. MEASURED on the C9 (Mali-G71): 42 ms per frame while it lasted, on every
  // highlight change in navigation; the same opaque pass, ~4 ms. Here the fragment does
  // the math the blend did, in order: background (baked light or background color),
  // then layer B (uTexB/uAlfaB, the art that leaves), then layer A (uTex/uCor.a). Each
  // layer goes through the same nv_dither it went through alone, so the pixel is the
  // blend's one, except for the rounding of the 8 bit mixer.
  "uniform sampler2D uTexB;\n"
  "uniform float uTexAspB;\n"
  "uniform float uAlfaB;\n"
  // GRADIENT DITHER (25/09/2026, owner's photo: "o gradiente fica duro").
  //
  // MEASURED in the framebuffer capture of the C9 (Mali-G71, R8G8B8A8): the light in the
  // corner of the Categories drawer goes from (18,18,20) to (23,28,33) in 43 bands of
  // 1/255 of ~10 px each; the light of the preview panel, (20,20,22)->(21,21,24) in
  // bands of up to 171 px. The step is ALWAYS 1/255, never 2 inside a ramp, so it is
  // not shader precision nor a 16 bit surface: it is the 8 bits of the framebuffer on a
  // dark gradient with little contrast, which the OLED shows as a contour. Remedy:
  // half-step noise before quantizing.
  //
  // The noise goes INTO the color, divided by the alpha. With the SRC_ALPHA/ONE_MINUS_SRC_ALPHA
  // blend the result is c*a + dst*(1-a): adding n/a to c shifts the final pixel by exactly
  // n, without knowing the destination. Noise on the alpha would not fix the RGB over GL:
  // the shift would be n*|c-dst|, different per channel and almost zero in a veil over a
  // dark background. The clamp limits the shift to what is physically possible
  // ([-c*a, (1-c)*a]): on a black veil the noise can only lighten, which still undoes the
  // contour. Opaque (a = 1) is pure noise.
  //
  // Noise: interleaved gradient noise (Jimenez) over gl_FragCoord, still in time: temporal
  // noise would flicker. It needs highp (the fract of 52.98*x in fp16 turns into a pattern);
  // without highp, Bayer 4x4, exact in fp16. Cost: ~6 ALU.
  "float nv_bayer2(vec2 a){ a = floor(a); return fract(dot(a, vec2(0.5, a.y * 0.75))); }\n"
  "float nv_ruido_bayer(){\n"
  "  vec2 p = mod(gl_FragCoord.xy, 4.0);\n"
  "  return nv_bayer2(p * 0.5) * 0.25 + nv_bayer2(p) + 0.03125;\n"
  "}\n"
  "#if defined(GL_FRAGMENT_PRECISION_HIGH) || !defined(GL_ES)\n"
  "float nv_ruido(){\n"
  "  highp float f = fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)));\n"
  "  return fract(52.9829189 * f);\n"
  "}\n"
  "#else\n"
  "float nv_ruido(){ return nv_ruido_bayer(); }\n"
  "#endif\n"
  // 2x2 BAYER (levels 0, .5, .75, .25 — the classic matrix), ~7 ALU ops. The
  // 4x4 above costs ~23 ops (two mod/floor/dot/fract rounds plus the tail), and
  // on the GPUs that run with light effects every op per pixel is what the
  // frame is made of: MEASURED on the TCL Smart TV Pro (Mali-G52, GPU timer
  // query, 06/10/2026) ~0.25 ms per shader op per full screen, so a dithered
  // full-screen veil paid ~4 ms for the dither alone. With a 1/255 amplitude
  // four levels already break the band into steps the eye does not resolve.
  "float nv_ruido_leve(){\n"
  "  vec2 p = fract(gl_FragCoord.xy * 0.5);\n"
  "  return p.x + 1.5 * p.y - 4.0 * p.x * p.y + 0.125;\n"
  "}\n"
  // uLeve > 0.5 = LIGHT EFFECTS (gpunivel.h, level 1): the noise becomes the BAYER 4x4
  // (mediump, exact in fp16, few ALU) instead of the highp one. Before this the color came
  // out WITHOUT any noise, and the 8 bit bands came back precisely on the weakest TVs:
  // MEASURED on the TCL Smart TV Pro (Mali-G52, stays at level 1:
  // "[gpu-nivel] decidido: fica no nivel 1", 40 fps), owner 02/10: "o fundo ta com o degrade ruim na TCL".
  // The switch is uniform for the whole drawing, so every fragment takes the same side.
  "uniform float uLeve;\n"
  "uniform float uDither;\n"
  "vec4 nv_dither(vec3 c, float a){\n"
  "  if (uDither == 0.0) return vec4(c, a);\n"
  "  float n = ((uLeve > 0.5 ? nv_ruido_leve() : nv_ruido()) - 0.5) * (uDither / 255.0);\n"
  // The TV mixes the video plane using framebuffer alpha. RGB noise alone
  // cannot break its bands. Opaque/transparent endpoints must stay exact;
  // over opaque GL content the separate alpha blend still yields one.
  "  float ad = (a > 0.0 && a < 1.0) ? clamp(a + 2.0*n, 0.0, 1.0) : a;\n"
  "  return vec4(clamp(c + n / max(a, 0.004), 0.0, 1.0), ad);\n"
  "}\n"
  // uAlt = height of the rect in TARGET PIXELS. The SDF measures in a fraction of the
  // height, so 1 px there is 1/uAlt; that is what keeps the edge ramp at 1 px at any
  // size (see borda() in FS_SDF).
  "uniform float uAlt;\n"
  "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
  "#define NV_HP highp\n"
  "#else\n"
  "#define NV_HP mediump\n"
  "#endif\n"
  // GFX_TEXTO faux bold: line scale and copy offsets. mediump would put a
  // ~1000-texel line up to half a texel off (soft or shimmering glyphs).
  "uniform NV_HP vec3 uPeso;\n"
  // The social background (GFX_SOCIAL), as a function of the screen position (y downward),
  // for the SOCIAL mode and to serve as background in gfx_hero_camadas.
  "vec3 nv_social(vec2 p){\n"
  "  float glow = 1.0-smoothstep(0.0,0.95,length((p-vec2(0.88,0.18))*vec2(1.0,1.25)));\n"
  "  float ribbon = 1.0-smoothstep(0.04,0.40,abs(p.y-0.12-p.x*0.44));\n"
  "  vec3 c = mix(vec3(0.105,0.065,0.095),vec3(0.40,0.14,0.18),glow);\n"
  "  c += vec3(0.065,0.028,0.020)*ribbon*glow;\n"
  "  c = mix(c,vec3(0.047,0.045,0.055),smoothstep(0.44,1.0,p.y));\n"
  "  return c;\n"
  "}\n";

// SDF of a rounded rectangle, corrected for the aspect ratio: without the correction the
// corner of a landscape card comes out oval.
//
// p AND q IN highp (where the GPU has it): the parameter was mediump and downgraded the
// highp vUv to fp16 on entry. fp16 has 11 mantissa bits: on a 1500x900 card p.x moves in
// steps of 1/2048 of the height, and the edge position is off by up to 0.4 px (simulated in
// fp16; 0.3 px on a 1200x96 Settings line, 0.1 px on a pill): with a 1 px ramp that is a
// jittery edge. q = |p| - b is small near the edge, so from there on mediump is enough: only
// the two lines pay for highp (error simulated afterwards: 0.02 px).
//
// borda(d) is the coverage with a ONE PIXEL ramp centered on the edge. It was
// smoothstep(0.006,-0.006,d): 1.2% of the HEIGHT, which on a 56 px pill gives 0.7 px (jagged
// at the tips) and on a 900 px panel gives 11 px (blurred edge). A linear clamp over the
// distance in pixels is the textbook SDF antialias, and it costs less than the smoothstep.
static const char *FS_SDF =
  "float sdf(NV_HP vec2 uv, float r, float asp){\n"
  "  NV_HP vec2 p = (uv - 0.5) * vec2(asp, 1.0);\n"
  "  NV_HP vec2 qh = abs(p) - (vec2(0.5*asp, 0.5) - r);\n"
  "  vec2 q = qh;\n"
  "  return min(max(q.x,q.y),0.0) + length(max(q,0.0)) - r;\n"
  "}\n"
  "float borda(float d){ return clamp(0.5 - d * uAlt, 0.0, 1.0); }\n"
  // Rect with square corners (uRaio 0, the full-screen passes): the SDF would
  // give 1 in every pixel of the quad (uAlt is 8192 there, the ramp is a step
  // at the rect edge, and the quad IS the rect). ~15 ops per pixel saved on
  // every full-screen veil, destaque and background; a uniform branch costs
  // nothing on Mali. The rounded case is untouched.
  "float bordaR(NV_HP vec2 uv, float r, float asp){ return r > 0.0 ? borda(sdf(uv, r, asp)) : 1.0; }\n";

// "cover": recorta o excedente em vez de deformar a arte.
static const char *FS_COVER =
  "vec2 coverAsp(vec2 uv, float asp){\n"
  "  if (asp <= 0.0) return uv;\n"
  "  float ra = uAspect / asp;\n"
  "  if (ra > 1.0) uv.y = (uv.y - 0.5) / ra + 0.5;\n"
  "  else          uv.x = (uv.x - 0.5) * ra + 0.5;\n"
  "  return uv;\n"
  "}\n"
  "vec2 cover(vec2 uv){ return coverAsp(uv, uTexAsp); }\n"
  "";

static const char *FS_CORPO[GFX_NMODOS] = {
  // GFX_CARD: full art with corners and specular on focus (no zoom, no crop)
  "uniform float uReflexo;\n"
  "#ifdef HERO_CARD\n"
  "uniform vec4 uHeroiVeu;\n"
  "#endif\n"
  "void main(){\n"
  // Modern episode images keep square lower corners above the text panel.
  "  float d = sdf(vUv, uVeu.x < -1.5 && vUv.y > 0.5 ? 0.0 : uRaio, uAspect);\n"
  "  float m = borda(d);\n"
  "  if (m <= 0.001) discard;\n"
  // COVER BECOMES CONTAIN when the art strays far from the frame (issue #89): the catalog
  // of Xperience declares a landscape row but serves the portrait poster as always: cover
  // on a 16:9 card cut ~60% of the height. Here the sampling opens along the opposite axis
  // and the band gets the color of the skeleton, the same as the empty card. Within
  // +/-25% of aspect it stays cover.
  "#ifdef HERO_CARD\n"
  "  vec3 cor = texture2D(uTex, clamp(cover(vUv), 0.0, 1.0)).rgb;\n"
  "#else\n"
  "  float ra = uAspect / max(uTexAsp, 0.01);\n"
  "  float contem = (uForceCover < 0.5 && uTexAsp > 0.05 && (ra < (uAspect > 1.0 ? 0.70 : 0.80) || ra > 1.25)) ? 1.0 : 0.0;\n"
  "  vec2 uv0 = cover(vUv);\n"
  // Casa (2026-12-12): above 1 the rest is how far the cover window climbs (1 = top of the art): a
  // portrait poster blown up into a wide card was cut through the middle and lost the faces. With
  // ra near 1 (closed card) the shift is nothing, so the opening stays continuous.
  "  if (uForceCover > 1.0 && ra > 1.0) uv0.y -= (uForceCover - 1.0) * (0.5 - 0.5 / ra);\n"
  "  if (contem > 0.5) {\n"
  "    uv0 = vUv;\n"
  "    if (ra > 1.0) uv0.x = (uv0.x - 0.5) * ra + 0.5;\n"
  "    else          uv0.y = (uv0.y - 0.5) / ra + 0.5;\n"
  "  }\n"
  // NO OVER-SCAN AND NO ZOOM ON FOCUS (issue #176). There used to be a sampling at 0.94 at
  // rest and 0.89 with focus (3% and up to 5.5% cut off each edge, the Apple Top Shelf
  // "parallax reserve") plus the uPar offset. But the art that arrives is the full poster,
  // and providers such as TopPosters write the note at the BOTTOM of the image: the focus
  // cut it exactly where it lives. What grows on focus is the whole card (frame + art,
  // home.c), never the art inside it. uPar stays only on the light, which cuts nothing.
  "  vec2 uv = uv0;\n"
  "  vec3 cor = (contem > 0.5 && (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0))\n"
  "    ? vec3(0.173)\n"
  "    : texture2D(uTex, clamp(uv, 0.0, 1.0)).rgb;\n"
  "#endif\n"
  "  if (uFoco > 0.004) {\n"
  // uVarre = the LIGHT ENTERING (revela.h): the band is born outside the lower left corner
  // and slides to rest; at 0 it is the usual specular. A bit stronger while it moves, so the
  // eye follows the passage.
  "    float e = (dot(vUv-0.5, vec2(0.5029,-0.8644)) + uPar.x*3.0 + uVarre) * 3.0;\n"
  "    cor += exp(-e*e) * (0.16 + 0.10*min(abs(uVarre),1.0)) * uFoco * uReflexo;\n"
  "    cor *= (0.80 + 0.20*uFoco);\n"
  // THE EDGE IS OPTIONAL (Settings > Edge on the poster in focus). The rest of the focus block
  // stays: the poster in focus is still lighter and with the specular, so turning the edge off
  // does not make the focus invisible.
  "    cor += smoothstep(0.010,0.0,abs(d)) * uFoco * 0.35 * uBorda;\n"
  "  } else cor *= 0.80;\n"
  // THE EDGE VEILS OF THE PROFILE PICKER, IN THE CARD (gfx_card_veu_tela_atual).
  // Over a black background a black veil of alpha v is cor *= (1 - v), so the
  // poster wall can carry the two veils itself: the same ramps as GFX_VEU_TOPO
  // (0..330 px, 0.92) and GFX_VEU_BAIXO (780..1080 px, 0.95), measured on the
  // screen (vAmb.y counts from the bottom). Same pixel, two full-width passes
  // less per frame (0.59 screens). MEASURED on the TCL Smart TV Pro
  // (Mali-G52): the picker frame is fill-bound at ~7-8 ms per screen.
  "#ifndef HERO_CARD\n"
  "  if (uVeuTela > 0.5) {\n"
  "    float sy = 1.0 - vAmb.y;\n"
  "    float vt = smoothstep(1.0, 0.15, sy / 0.3055556) * 0.92;\n"
  "    float tb = clamp((sy - 0.7222222) / 0.2777778, 0.0, 1.0);\n"
  "    float gb = tb * tb * (3.0 - 2.0 * tb); gb = gb * gb * 0.95;\n"
  "    cor *= (1.0 - vt) * (1.0 - gb);\n"
  "  }\n"
  "#endif\n"
  // THE BASE VEIL IN THE SAME FRAGMENT AS THE ART (gfx_veu_card_atual). Drawn as a separate
  // pass, the veil and the art shared the SAME edge coverage: on the edge pixel the art came
  // in with m and the veil darkened only m of it, so there was almost unveiled art left there,
  // a light thread at the base and on the lower curve of the card (owner's photos, 01/10/2026).
  // Here the veil darkens the whole art and only then the edge cuts it. Same ramp as
  // GFX_BRILHO_TOPO with uPar = (1, 0.42) over a rectangle of `fracao` of the height.
  // Compile the tint only for Hero artwork; ordinary cards keep their shader.
  "#ifdef HERO_CARD\n"
  "  float a = (1.0-smoothstep(0.30,0.66,vUv.x))*uHeroiVeu.a;\n"
  "  cor = mix(cor, uHeroiVeu.rgb, a);\n"
  "#endif\n"
  // Opaque episode art carries its black veil and watched tint in one pass.
  "  if (uVeu.x < 0.0) {\n"
  "    float t = clamp(vUv.y, 0.0, 1.0);\n"
  "    float g = mix(0.06, 0.18, smoothstep(0.00, 0.22, t));\n"
  "    g = mix(g, 0.62, smoothstep(0.22, 0.52, t));\n"
  "    g = mix(g, 0.86, smoothstep(0.52, 0.82, t));\n"
  "    g = mix(g, 0.95, smoothstep(0.82, 1.00, t));\n"
  "    if (uVeu.x < -1.5) g = smoothstep(0.55, 1.0, t) * 0.65;\n"
  "    cor = mix(vec3(0.133), cor, uVeu.y) * (1.0 - g) * (1.0 - uVeu.z);\n"
  "  } else if (uVeu.y > 0.0 || uVeu.w > 0.0) {\n"
  "    float yb = 1.0 - vUv.y;\n"
  "    float t1 = 1.0 - smoothstep(0.42, 1.0, yb / max(uVeu.x, 0.001));\n"
  "    float t2 = 1.0 - smoothstep(0.42, 1.0, yb / max(uVeu.z, 0.001));\n"
  "    float v = 1.0 - (1.0 - uVeu.y * t1 * t1) * (1.0 - uVeu.w * t2 * t2);\n"
  "    cor = mix(cor, vec3(0.02, 0.02, 0.03), v);\n"
  "  }\n"
  "  gl_FragColor = uVeu.x < 0.0 ? nv_dither(cor, m * uCor.a) : vec4(cor, m * uCor.a);\n"
  "}\n",

  // GFX_SOMBRA — mancha difusa atras do item em foco
  "void main(){\n"
  // Casa (2026-12-19): uPar.y < 0 is Liquid Glass UI's drop shadow under a glass (engine.ts FRAGMENT, "Drop shadow:
  // tight + ambient"; MIT, (c) 2026 Bilal Abdullah Gursen), drawn by vidroSombra. The quad is the glass grown by
  // -uPar.y of the quad height on every side; uRaio is the glass corner in quad heights; uCor.r/g are their
  // softness and offset and uFoco their amount, in design units (1/120 of the glass height); uCor.a the alpha.
  // Two copies of the shape pushed down (offset, 1.6 x offset), faded above the middle (vFade), kept off the body
  // (outside) and before the quad edge (border), and their dim() curve: 1 - (1 - sh)^(1/2.2).
  "  if (uPar.y < 0.0) {\n"
  "    float m = -uPar.y;\n"
  "    NV_HP vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  "    vec2 hg = vec2(0.5 * uAspect - m, 0.5 - m);\n"
  "    float u = (1.0 - 2.0 * m) / 120.0;\n"
  "    float rg = min(uRaio, min(hg.x, hg.y));\n"
  "    vec2 q0 = abs(p) - (hg - rg);\n"
  "    float dist = (min(max(q0.x, q0.y), 0.0) + length(max(q0, 0.0)) - rg) / u;\n"
  "    vec2 q1 = abs(p - vec2(0.0, uCor.g * u)) - (hg - rg);\n"
  "    float d1 = (min(max(q1.x, q1.y), 0.0) + length(max(q1, 0.0)) - rg) / u;\n"
  "    vec2 q2 = abs(p - vec2(0.0, 1.6 * uCor.g * u)) - (hg - rg);\n"
  "    float d2 = (min(max(q2.x, q2.y), 0.0) + length(max(q2, 0.0)) - rg) / u;\n"
  "    float near = 1.0 - smoothstep(-6.0, uCor.r, d1);\n"
  "    float far = 1.0 - smoothstep(-10.0, uCor.r * 1.5, d2);\n"
  "    float outside = smoothstep(-4.0, 14.0, dist);\n"
  "    float vFade = smoothstep(-0.1, 0.9, p.y / hg.y) * 0.92 + 0.08;\n"
  "    float border = min(0.5 * uAspect - abs(p.x), 0.5 - abs(p.y)) / u;\n"
  "    float sh = clamp((near + far) * uFoco * vFade * outside, 0.0, 0.85) * smoothstep(0.0, 14.0, border);\n"
  "    gl_FragColor = nv_dither(vec3(0.0), (1.0 - pow(1.0 - sh, 1.0 / 2.2)) * uCor.a);\n"
  "    return;\n"
  "  }\n"
  "  float d = sdf(vUv, uRaio, uAspect);\n"
  // RADIAL DROP SHADOW: 1 in the center, 0 at the edge of the rectangle, with the
  // curve squared so the light dies down slowly. It was smoothstep(0.22,-0.03,d):
  // a solid disc with 20% penumbra, which on the profiles screen came out like a
  // colored slab. The color comes from uCor (black = shadow; the color of a profile
  // = ambient light in perfilsel.c). There was no caller in src/ before this.
  // uPar.x > 0: the falloff is uPar.x PIXELS from the edge (the CSS box-shadow),
  // and not half the height. On a TALL and narrow piece (the menu rail, 88 x 700)
  // the distance as a fraction of the height never got past ~0.06 and the shadow
  // did not appear. uAlt is the height in target px.
  "  float t = uPar.x > 0.0 ? clamp(-d * uAlt / uPar.x, 0.0, 1.0)\n"
  "                         : clamp(-d * 2.0, 0.0, 1.0);\n"
  "  gl_FragColor = nv_dither(uCor.rgb, t * t * uFoco * uCor.a);\n"
  "}\n",

  // GFX_COR — retangulo/pilula de cor solida
  "void main(){\n"
  "  float m = bordaR(vUv, uRaio, uAspect);\n"
  "  if (m <= 0.001) discard;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a*m);\n"
  "}\n",

  // GFX_HERO: art of the top band, dissolving into the background.
  //
  // The two ramps are those of the web app, MEASURED on the pseudo-elements of
  // .home-modern-hero-media (getComputedStyle, not reading the stylesheet):
  //
  //   ::before  horizontal, covering the LEFT 639px of 1421 (= 45% of the UV):
  //             #0d0d0d -> 0.86 at 22% -> 0.56 at 46% -> 0.16 at 76% -> 0
  //   ::after   vertical, full height:
  //             0 up to 82% -> 0.25 at 89.2% -> 0.65 at 95.5% -> solid at the end
  //
  // They are PIECEWISE LINEAR ramps, so the math uses clamp and not smoothstep:
  // a single smoothstep does not pass through the intermediate points (at 89.2% it
  // gave 0.35 instead of 0.25), and the middle of the ramp is exactly what is seen.
  //
  // What was here before came from the Apple app: the vertical fade started at
  // 45% of the height, almost twice as early, and the horizontal one MULTIPLIED the
  // color (c*0.35) instead of blending it into the background, which left the hard
  // edge visible instead of dissolving it.
  "void main(){\n"
  "  float xd = vUv.x - uDesliza;\n"
  "  float dentro = step(0.0, xd) * step(xd, 1.0);\n"
  "  vec3 c = texture2D(uTex, clamp(cover(vec2(xd, vUv.y)), 0.0, 1.0)).rgb;\n"
  "  vec3 bg = uFundo;\n"   // #0d0d0d fora do estilizado
  "  float y = vUv.y;\n"
  "  float av = clamp((y-0.820)/0.072,0.0,1.0)*0.25\n"
  "           + clamp((y-0.892)/0.063,0.0,1.0)*0.40\n"
  "           + clamp((y-0.955)/0.045,0.0,1.0)*0.35;\n"
  "  float t = vUv.x/0.45;\n"
  "  float ah = 1.0 - clamp(t/0.22,0.0,1.0)*0.14\n"
  "                 - clamp((t-0.22)/0.24,0.0,1.0)*0.30\n"
  "                 - clamp((t-0.46)/0.30,0.0,1.0)*0.40\n"
  "                 - clamp((t-0.76)/0.24,0.0,1.0)*0.16;\n"
  "  ah *= step(vUv.x, 0.45);\n"
  // uPar.x > 0.5 = ONLY THE RAMPS, as a veil with alpha: over the trailer that plays
  // behind the canvas in place of the art (trailer.h). Same rule as GFX_DETALHE.
  "  if (uPar.x > 0.5) { vec3 vb = (uAmbOn > 0.5) ? texture2D(uAmb, vAmb).rgb : bg;\n"
  "    gl_FragColor = nv_dither(vb, clamp(ah + av - ah*av, 0.0, 1.0) * uCor.a); return; }\n"
  "  if (uAmbOn > 0.5) { vec3 amb = texture2D(uAmb, vAmb).rgb;\n"
  "    gl_FragColor = nv_dither(mix(c, amb, clamp(ah + av - ah*av, 0.0, 1.0)), 1.0); return; }\n"
  "  if (uVaza > 0.5) { gl_FragColor = nv_dither(c, uCor.a * dentro * (1.0 - clamp(ah + av - ah*av, 0.0, 1.0))); return; }\n"
  "  c = mix(c, bg, clamp(ah + av - ah*av, 0.0, 1.0));\n"
  "  gl_FragColor = nv_dither(c, uCor.a * dentro);\n"
  "}\n",

  // GFX_VEU: darkens the base AND the left, where the overlaid text sits
  "void main(){\n"
  "  float m = bordaR(vUv, uRaio, uAspect);\n"
  "  if (m <= 0.001) discard;\n"
  "  float gb = smoothstep(0.34, 1.0, vUv.y);\n"
  "  float ge = smoothstep(0.62, 0.0, vUv.x) * 0.78;\n"
  // Hero A uses a tinted horizontal veil; other callers keep the original ramp.
  "  float a = uPar.x > 0.5 ? 1.0-smoothstep(0.30,0.66,vUv.x) : clamp(gb+ge-gb*ge,0.0,1.0);\n"
  "  gl_FragColor = nv_dither(uPar.x > 0.5 ? uCor.rgb : vec3(0.0), a*uCor.a*m);\n"
  "}\n",

  // GFX_TEXTO: the shape of the letter comes from the ALPHA of the texture, never from the RGB
  "void main(){\n"
  // uFoco = 1 - gfx_hdr_ui (UI em HDR, esmaecer.h); 0 fora do HDR.
  "  vec4 g = texture2D(uTex, vUv);\n"
  // Home (owner, 01/12/2026: "numeros estilo glass Apple"): uPar.y > 1.5 turns the
  // glyph into a GLASS FIGURE in the Apple style: an almost transparent body, a thread
  // of light on the edge (strong at the top, weak at the bottom), a wide glow inside
  // and a fine diagonal reflection. uRaio = thickness of the ring as a fraction of
  // the width; y comes out of uAspect (the rect has the proportion of the glyph).
  "  if (uPar.y > 1.5 && uPar.x >= 0.0) {\n"
  "    float a = g.a;\n"
  "    if (a < 0.004) discard;\n"
  "    vec2 t = vec2(uRaio, uRaio * uAspect);\n"
  // Two rings: a thin, bright thread on the edge and a wide, weak glow inward, like
  // the thickness of the glass. Almost transparent body.
  "    float m1 = min(min(texture2D(uTex, vUv + vec2(t.x, 0.0)).a, texture2D(uTex, vUv - vec2(t.x, 0.0)).a),\n"
  "                   min(texture2D(uTex, vUv + vec2(0.0, t.y)).a, texture2D(uTex, vUv - vec2(0.0, t.y)).a));\n"
  "    vec2 T = t * 4.0;\n"
  "    float m2 = min(min(texture2D(uTex, vUv + vec2(T.x, 0.0)).a, texture2D(uTex, vUv - vec2(T.x, 0.0)).a),\n"
  "                   min(texture2D(uTex, vUv + vec2(0.0, T.y)).a, texture2D(uTex, vUv - vec2(0.0, T.y)).a));\n"
  "    float fio = a * (1.0 - m1);\n"
  "    float dentro = a * (1.0 - m2);\n"
  // A luz vem de cima: o aro de cima acende, o de baixo quase some.
  "    float topo = a * (1.0 - texture2D(uTex, vUv - vec2(t.x * 0.6, t.y * 2.0)).a);\n"
  "    float luzV = mix(1.0, 0.38, smoothstep(0.15, 0.95, vUv.y));\n"
  "    float corpo = a * mix(0.13, 0.04, vUv.y);\n"
  "    float refl = a * (1.0 - smoothstep(0.0, 0.06, abs(vUv.y - 0.30 + vUv.x * 0.45))) * 0.10;\n"
  "    float w = clamp(corpo + dentro * 0.16 * luzV + fio * 0.62 * luzV + topo * 0.30 + refl, 0.0, 1.0);\n"
  "    gl_FragColor = vec4(vec3(1.0) * (1.0 - uFoco), w * uCor.a); return;\n"
  "  }\n"
  // Negative uPar.x composes snapped faux-bold copies of the cached glyphs.
  "  if (uPar.x < 0.0) {\n"
  "    NV_HP vec2 uv = vec2(vUv.x / uPeso.x, vUv.y);\n"
  "    g = texture2D(uTex, uv);\n"
  "    g.a *= step(uv.x, 1.0) * uCor.a;\n"
  "    vec3 rgb = g.rgb * g.a;\n"
  "    if (uPeso.y >= 0.0) {\n"
  "      NV_HP vec2 p = uv - vec2(uPeso.y, 0.0);\n"
  "      vec4 h = texture2D(uTex, p);\n"
  "      float a = h.a * uCor.a * step(0.0, p.x) * step(p.x, 1.0);\n"
  "      rgb = h.rgb * a + rgb * (1.0-a); g.a = a + g.a * (1.0-a);\n"
  "    }\n"
  "    if (uPeso.z >= 0.0) {\n"
  "      NV_HP vec2 p = uv - vec2(uPeso.z, 0.0);\n"
  "      vec4 h = texture2D(uTex, p);\n"
  "      float a = h.a * uCor.a * step(0.0, p.x) * step(p.x, 1.0);\n"
  "      rgb = h.rgb * a + rgb * (1.0-a); g.a = a + g.a * (1.0-a);\n"
  "    }\n"
  "    gl_FragColor = vec4(rgb / max(g.a, 0.00001) * (1.0-uFoco), g.a); return;\n"
  "  }\n"
  // uPar.x liga o tint RGB do texto em cache; logos mantem a cor original.
  "  vec3 tint = uPar.x > 0.5 ? uCor.rgb : vec3(1.0);\n"
  "  gl_FragColor = vec4(g.rgb * tint * (1.0 - uFoco), g.a * uCor.a);\n"
  "}\n",

  // GFX_FUNDO: art blurred by mipmap (uFoco carries the bias), with the gradient
  // measured on the device: light at the top, almost black at the base, vignette
  "void main(){\n"
  "  // A textura ja chega desfocada pelo gaussiano de duas passadas.\n"
  "  vec3 cb = texture2D(uTex, vec2(vUv.x, 1.0 - vUv.y)).rgb;\n"
  // Curve checked against a capture of the Apple app on the same TV: its base is
  // much darker than mine was (L~39 against L~84 at 5/6 of the height) and the side
  // vignette is much deeper (L~55 at the edge against L~139 at the center, at the top).
  // Without darkening the base, the white text of the lower sections loses contrast;
  // without the vignette the page has no center.
  // The fall starts late: in the original the background stays light until near the
  // middle and only then darkens. Chasing the ABSOLUTE brightness of the reference
  // would be a mistake, because it depends on the art of the title, which is another
  // one, so what is copied here is the shape of the curve.
  // It starts falling earlier and from lower down: with the peak at 1.12 the middle band
  // was too light and the gray text of the unfocused cards disappeared inside it.
  // The background exists to give color to the page, not to compete with the text.
  "  float ky = mix(0.92, 0.05, smoothstep(0.16, 0.98, vUv.y));\n"
  "  float vg = 1.0 - 0.66 * smoothstep(0.46, 0.0, min(vUv.x, 1.0 - vUv.x));\n"
  "  gl_FragColor = nv_dither(cb * ky * vg, uCor.a);\n"
  "}\n",

  // GFX_VEU_TOPO — degrade de cima para baixo, sob o cabecalho fixo
  "void main(){\n"
  "  gl_FragColor = nv_dither(vec3(0.0), smoothstep(1.0,0.15,vUv.y)*uCor.a);\n"
  "}\n",

  // GFX_SNAP: image already finished: no SDF, no effect, just the quad.
  // uPar.y > 0.5 says the source is an FBO: since the render target has its origin
  // at the LOWER corner and the rest of the app works with y growing downward, the
  // image comes out upside down if read directly.
  // uFoco > 0: a veil of color uCor.rgb with that strength in the SAME pass (the
  // 28% veil of "Arte borrada", gfx_luz_canal_desenhar); mix with 0 returns the exact
  // texture. uPar.x > 0.5: the color goes through nv_dither (the Frost). The other
  // callers pass 0 for both.
  // uPar.x > 1.5: the source is the blurred copy of NV_DESF_W x NV_DESF_H stretched
  // over the full screen (the Cinema background). Pure bilinear, ~20x magnified,
  // leaves the texel seams visible as diamonds that the dither does not erase; the
  // cubic B-spline with 4 bilinear reads (GPU Gems 2, ch. 20) has a continuous
  // derivative and the ramp comes out smooth.
  "vec3 nv_bspline(vec2 uv){\n"
  "  vec2 ts = vec2(" NV_STR(NV_DESF_W) ".0, " NV_STR(NV_DESF_H) ".0);\n"
  "  vec2 p = uv * ts - 0.5, f = fract(p), c = p - f + 0.5;\n"
  "  vec2 f2 = f * f, f3 = f2 * f, e = 1.0 - f;\n"
  "  vec2 w0 = e * e * e / 6.0, w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;\n"
  "  vec2 w3 = f3 / 6.0, w2 = 1.0 - w0 - w1 - w3;\n"
  "  vec2 g0 = w0 + w1, g1 = w2 + w3;\n"
  "  vec2 a = (c - 1.0 + w1 / g0) / ts, b = (c + 1.0 + w3 / g1) / ts;\n"
  "  return g0.y * (g0.x * texture2D(uTex, a).rgb + g1.x * texture2D(uTex, vec2(b.x, a.y)).rgb)\n"
  "       + g1.y * (g0.x * texture2D(uTex, vec2(a.x, b.y)).rgb + g1.x * texture2D(uTex, b).rgb);\n"
  "}\n"
  "void main(){\n"
  "  vec2 uv = (uPar.y > 0.5) ? vec2(vUv.x, 1.0 - vUv.y) : vUv;\n"
  "  vec3 t = uPar.x > 1.5 ? nv_bspline(uv) : texture2D(uTex, uv).rgb;\n"
  "  vec3 c = mix(t, uCor.rgb, uFoco);\n"
  "  gl_FragColor = uPar.x > 0.5 ? nv_dither(c, uCor.a) : vec4(c, uCor.a);\n"
  "}\n",

  // GFX_PLAY: triangle pointing right. It exists as a primitive because relying on
  // the U+25B6 glyph of the font is a lottery: if the bundled family does not have
  // the character, the symbol simply does not appear, and drawing a rectangle in its
  // place (what I had done) is worse than nothing.
  "void main(){\n"
  "  float dy = abs(vUv.y - 0.5) * 2.0;\n"
  "  float m = smoothstep(0.02, -0.02, vUv.x - (1.0 - dy));\n"
  "  if (m <= 0.001) discard;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_BLUR: one pass of a 9-sample gaussian blur. uPar gives the direction and the
  // step (horizontal in one pass, vertical in the other). Splitting it into two passes
  // costs 18 reads instead of the 81 of a 9x9 kernel.
  "void main(){\n"
  "  vec3 c = texture2D(uTex, vUv).rgb * 0.1633;\n"
  "  c += (texture2D(uTex, vUv + uPar).rgb        + texture2D(uTex, vUv - uPar).rgb)        * 0.1531;\n"
  "  c += (texture2D(uTex, vUv + uPar*2.0).rgb    + texture2D(uTex, vUv - uPar*2.0).rgb)    * 0.1224;\n"
  "  c += (texture2D(uTex, vUv + uPar*3.0).rgb    + texture2D(uTex, vUv - uPar*3.0).rgb)    * 0.0836;\n"
  "  c += (texture2D(uTex, vUv + uPar*4.0).rgb    + texture2D(uTex, vUv - uPar*4.0).rgb)    * 0.0477;\n"
  "  gl_FragColor = vec4(c, 1.0);\n"
  "}\n",

  // GFX_DETALHE: backdrop of the title screen, already with the vignette.
  //
  // MEASURED on the web app (getComputedStyle on .series-detail-vignette, not reading
  // the stylesheet): a linear-gradient(90deg) from #0d0d0d to transparent, with NINE
  // stops: 0%:1.00  7.8%:0.95  17.16%:0.84  28.08%:0.70  40.56%:0.52
  // 51.48%:0.34  60.84%:0.18  70.2%:0.07  78%:0. After 78% the art appears clean.
  // As with the home hero, these are PIECEWISE LINEAR ramps: a single smoothstep
  // misses the middle, which is exactly where the white text rests.
  //
  // The art enters in "cover" with CENTRAL anchoring, which is what the web does in
  // practice: the rule is `background-position:100% 0`, but the backdrop is 16:9 in a
  // 16:9 frame and there is nothing left to shift.
  "void main(){\n"
  "  vec3 c = texture2D(uTex, clamp(cover(vUv), 0.0, 1.0)).rgb;\n"
  "  vec3 bg = uFundo;\n"   // #0d0d0d fora do estilizado
  "  float x = vUv.x;\n"
  // SMOOTH CURVE IN PLACE OF THE RAMPS (owner, 29/09/2026: "o gradiente do detalhe
  // ainda esta duro"). The eight piecewise linear ramps of the web have slope corners
  // at each stop; on the TV, with 8 bits per channel, each corner turns into a visible
  // band, and the last one (78%) ends with a non-zero slope: the art "starts" at a
  // line. 1 - smoothstep(0, 0.82, x) passes through the same stops with an error
  // <= 0.05 (0.975/0.887/0.507/0.166/0.055 against 0.95/0.84/0.52/0.18/0.07) and
  // reaches zero with zero slope.
  //
  // And the BASE: the art ended abruptly at the bottom edge, where the page keeps
  // going on the flat background. A vertical ramp over the last 30% takes the art into
  // the background with no edge; the two combine as layers (1-(1-a)(1-b)).
  "  float a = 1.0 - smoothstep(0.0, 0.82, x);\n"
  "  float ab = smoothstep(0.70, 1.0, vUv.y) * 0.92;\n"
  "  a = 1.0 - (1.0 - a) * (1.0 - ab);\n"
  // uFoco = STRENGTH of the vignette: 1 at the top, 0 with the page scrolled. On the web
  // the vignette is a SIBLING LAYER of the backdrop and has its own opacity: on scroll,
  // `.detail-scrolled` takes the art to 0.15 AND the vignette to 0 (components.css:17348).
  // Here both are merged into one mode, for fill rate (see gfx.h:21-25), so the vignette
  // opacity has to come in as a uniform. Without this it stayed at FULL strength over an
  // art already at 15%, and the 78% on the left, which is exactly where the text rests,
  // turned into solid black.
  // uPar.x > 0.5 = ONLY THE VIGNETTE, as a veil with alpha, no texture. It is what the
  // page draws over the trailer (trailer.h): the video is a plane BEHIND the canvas, seen
  // through a hole, and the title text needs the same darkness on the left that it would
  // have over the art. Same profile, same uFoco.
  "  if (uPar.x > 0.5) { gl_FragColor = nv_dither(bg, clamp(a,0.0,1.0) * uFoco * uCor.a); return; }\n"
  "  if (uAmbOn > 0.5) { vec3 amb = texture2D(uAmb, vAmb).rgb;\n"
  "    gl_FragColor = nv_dither(mix(c, amb, clamp(a,0.0,1.0) * uFoco), 1.0); return; }\n"
  "  if (uVaza > 0.5) { gl_FragColor = nv_dither(c, uCor.a * (1.0 - clamp(a,0.0,1.0) * uFoco)); return; }\n"
  "  c = mix(c, bg, clamp(a,0.0,1.0) * uFoco);\n"
  "  gl_FragColor = nv_dither(c, uCor.a);\n"
  "}\n",

  // GFX_HERO_CHEIO: hero filling the whole screen.
  //
  // MEASURED on the pseudo-elements of .home-modern-hero-media with
  // `modernHeroFullScreenBackdropEnabled` on (1920x1062 at 0,0):
  //
  //   ::before  horizontal, covering the LEFT 1248px of 1920 (= 65%):
  //             #0d0d0d -> 0.90 at 22% -> 0.80 at 46% -> 0.42 at 76% -> 0
  //   ::after   vertical, full height:
  //             0 up to 64% -> 0.35 at 74.8% -> 0.75 at 85.6% -> solid at the end
  //
  // The percentage stops are the SAME as the band hero; what changes is the coverage
  // (65% of the width instead of 45%) and the depth. It makes sense: with the art
  // filling the whole screen, the text needs more dark background under it.
  "void main(){\n"
  "  float xd = vUv.x - uDesliza;\n"
  "  float dentro = step(0.0, xd) * step(xd, 1.0);\n"
  "  vec3 c = texture2D(uTex, clamp(cover(vec2(xd, vUv.y)), 0.0, 1.0)).rgb;\n"
  "  vec3 bg = uFundo;\n"
  "  float y = vUv.y;\n"
  "  float av = clamp((y-0.640)/0.108,0.0,1.0)*0.35\n"
  "           + clamp((y-0.748)/0.108,0.0,1.0)*0.40\n"
  "           + clamp((y-0.856)/0.144,0.0,1.0)*0.25;\n"
  "  float t = vUv.x/0.65;\n"
  "  float ah = 1.0 - clamp(t/0.22,0.0,1.0)*0.10\n"
  "                 - clamp((t-0.22)/0.24,0.0,1.0)*0.10\n"
  "                 - clamp((t-0.46)/0.30,0.0,1.0)*0.38\n"
  "                 - clamp((t-0.76)/0.24,0.0,1.0)*0.42;\n"
  "  ah *= step(vUv.x, 0.65);\n"
  "  if (uPar.x > 0.5) { vec3 vb = (uAmbOn > 0.5) ? texture2D(uAmb, vAmb).rgb : bg;\n"
  "    gl_FragColor = nv_dither(vb, clamp(ah + av - ah*av, 0.0, 1.0) * uCor.a); return; }\n"
  "  if (uAmbOn > 0.5) { vec3 amb = texture2D(uAmb, vAmb).rgb;\n"
  "    gl_FragColor = nv_dither(mix(c, amb, clamp(ah + av - ah*av, 0.0, 1.0)), 1.0); return; }\n"
  "  if (uVaza > 0.5) { gl_FragColor = nv_dither(c, uCor.a * dentro * (1.0 - clamp(ah + av - ah*av, 0.0, 1.0))); return; }\n"
  "  c = mix(c, bg, clamp(ah + av - ah*av, 0.0, 1.0));\n"
  "  gl_FragColor = nv_dither(c, uCor.a * dentro);\n"
  "}\n",

  // GFX_ANEL: outline, filled or dashed, without a center.
  //
  // It exists because the "unwatched episode" badge of the title page is a RING, and
  // with GFX_COR it came out as a gray disc. Painting the center in the background color
  // does not solve it: there the veil is at 0.06 and the background shows through it, so
  // the "plug" would be visible as a lighter stain.
  //
  // The existing SDF already gives the signed distance to the edge; a ring is simply
  // `abs(d) < thickness`. That is why this mode costs the same as GFX_COR and serves a
  // rounded rectangle as well as a circle (radius 0.5 on the smaller side = circle).
  //
  // Parameters, reusing uPar so as not to create a new uniform:
  //   uPar.x = stroke thickness, on the same normalized scale as uRaio
  //            (fraction of the HEIGHT of the rect: 2 px = 2.0/r.h, gfx_anel does the math)
  //   uPar.y = number of dashes of the dotted line; 0 (or <0.5) = continuous ring
  //
  // THE STROKE STAYS INSIDE THE RECT, from d = -thickness to d = 0, with a 1 px ramp on
  // both edges. It was `smoothstep(esp, esp*0.55, abs(d))`: a stroke CENTERED on the edge,
  // with the outer half falling outside the quad. On the straight sides that half was cut
  // (the inner side remained, with a hard outer edge) and at the corners it showed.
  // Measured: on the "Depois" pill (56 px, 1.5 px stroke) one pixel line on the straight
  // part and two on the diagonal of the curve; on the 3 px ring of Reproduzir, 2.3 px on the
  // straight part and 4.4 px at 45 degrees. It is the same "squircle" that agendaui.c and
  // salvospainel.c describe on a circle: straight on the four sides (the cut of the quad)
  // and full on the diagonals. And the ramp was 45% of the thickness: below ~2 px it was
  // less than 1 px and jagged.
  // Now the thickness is the same all around and equal to the requested one, and the outer
  // edge of the ring coincides with the rect's: ring and core drawn on the same rect give
  // ONE edge only. Ring outside another piece: gfx_anel_fora.
  "void main(){\n"
  "  float d = sdf(vUv, uRaio, uAspect);\n"
  "  float esp = max(uPar.x, 0.0015);\n"
  "  float m = borda(d) * clamp(0.5 + (d + esp) * uAlt, 0.0, 1.0);\n"
  "  if (m <= 0.002) discard;\n"
  "  if (uPar.y > 0.5) {\n"
  "    vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  "    float t = fract((atan(p.y, p.x) / 6.2831853 + 0.5) * uPar.y);\n"
  // 50% cycle: half stroke, half gap, with the ends smoothed so the dotted line does not
  // flicker when the circle is small.
  "    m *= smoothstep(0.56, 0.44, t);\n"
  "    if (m <= 0.002) discard;\n"
  "  }\n"
  // ARC (gfx_arco): uPar.y < 0 = length in turns, starting from uDesliza
  // (fraction of a turn, 0 = top), clockwise.
  "  if (uPar.y < 0.0) {\n"
  "    vec2 q = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  "    float ta = fract(atan(q.x, -q.y) / 6.2831853 - uDesliza);\n"
  "    m *= smoothstep(0.0, 0.01, ta) * smoothstep(-uPar.y, -uPar.y - 0.01, ta);\n"
  "    if (m <= 0.002) discard;\n"
  "  }\n"
  // Casa (2026-12-18): uFoco > 0.5 = the Liquid Glass rim of the player bar (gfx_anel_luz): the alpha follows a
  // 135-degree linear gradient, as CSS draws it (t = (x + y) / (w + h) in pixels), bright at the top-left corner,
  // almost gone in the middle and bright again at the bottom-right. Every other ring passes uFoco = 0.
  "  if (uFoco > 0.5) {\n"
  "    float t = (vUv.x * uAspect + vUv.y) / (uAspect + 1.0);\n"
  "    float g = t < 0.22 ? mix(0.95, 0.25, t / 0.22) : t < 0.50 ? mix(0.25, 0.06, (t - 0.22) / 0.28)\n"
  "            : t < 0.78 ? mix(0.06, 0.22, (t - 0.50) / 0.28) : mix(0.22, 0.70, (t - 0.78) / 0.22);\n"
  "    m *= g;\n"
  "    if (m <= 0.002) discard;\n"
  "  }\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_OLHO: the "mark as watched" eye.
  //
  // The lens is the INTERSECTION of two large-radius discs offset up and down; it is the
  // classic construction of the almond shape, and it costs less (two distances) than trying
  // two Bezier arcs. The outline is `abs(d) < esp`, as in GFX_ANEL, and the iris is a solid
  // disc in the center.
  //
  // uPar.x > 0.5 adds the diagonal slash ("unwatched" state): a band around the line
  // y = x, with the edge faded on both sides so the stroke does not jag.
  "void main(){\n"
  "  vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  // Centers at +-0.62 and radius 0.78: the resulting almond is about 1.0 wide by 0.32
  // high, which is the proportion of the glyph on the web.
  "  float d = max(length(p - vec2(0.0, 0.62)) - 0.78,\n"
  "                length(p + vec2(0.0, 0.62)) - 0.78);\n"
  // Stroke of 0.055 and not 0.038: next to a 5px "+" the thin outline made the eye look
  // like it belonged to another icon family. The iris also grew.
  "  float esp = 0.055;\n"
  "  float m = smoothstep(esp, esp*0.45, abs(d));\n"
  "  m = max(m, smoothstep(0.185, 0.160, length(p)));\n"
  // The slash: it erases a groove in the eye and draws the bar inside it, so that the
  // stroke reads over the lens as in the SVG (which uses two paths).
  // The slash crosses the whole eye, with a background groove so it stands out over the
  // lens: what the SVG does with two paths.
  "  if (uPar.x > 0.5) {\n"
  "    float r = (p.x - p.y) * 0.7071;\n"
  "    m *= smoothstep(0.045, 0.075, abs(r));\n"
  "    float lim = step(max(abs(p.x), abs(p.y) * 1.6), 0.60);\n"
  "    m = max(m, smoothstep(0.045, 0.026, abs(r)) * lim);\n"
  "  }\n"
  "  if (m <= 0.002) discard;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_FONTES: three stacked bars, the bottom one shorter: it is the "list of fonts"
  // symbol. It replaced the YouTube glyph on the third round button: the app does not
  // play YouTube trailers, and a button that promises what it does not do is worse than
  // a button with another function.
  "void main(){\n"
  "  vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  // Three bars 0.12 high, centered at -0.28, 0 and +0.28. The bottom one is half the
  // width, which is what makes the symbol read as a list and not as a grid.
  "  float m = 0.0;\n"
  "  for (int i = 0; i < 3; i++) {\n"
  "    float cy = (float(i) - 1.0) * 0.28;\n"
  "    float larg = (i == 2) ? 0.24 : 0.46;\n"
  "    vec2 q = abs(p - vec2(0.0, cy)) - vec2(larg, 0.06) + 0.06;\n"
  "    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 0.06;\n"
  "    m = max(m, smoothstep(0.012, -0.012, d));\n"
  "  }\n"
  "  if (m <= 0.002) discard;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_MARCA — a forma vem do ALPHA, a cor de uCor. Ver a nota em gfx.h.
  "void main(){\n"
  "  float m = texture2D(uTex, vUv).a;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_VEU_BAIXO: pure vertical, transparent at the top. See the note in gfx.h.
  //
  // THE COLOR COMES FROM uCor.rgb and is no longer hardcoded black. A hardcoded black
  // forces whoever uses the veil to ERASE art against the page background to leave a
  // seam: the veil converges to (0,0,0), the background is #0D0D0D, and where the art
  // ends there is a straight step across the whole screen. That is what the capture of
  // the profile choice screen showed. The three previous callers already passed
  // 0,0,0, so for them nothing changes.
  "void main(){\n"
  "  float t = clamp(vUv.y, 0.0, 1.0);\n"
  "  float g = t * t * (3.0 - 2.0 * t);\n"
  "  g = g * g;\n"
  "  gl_FragColor = nv_dither(uCor.rgb, g * uCor.a);\n"
  "}\n",
  // GFX_SOCIAL: broad off-centre light, quiet left side for copy.
  "void main(){\n"
  "  gl_FragColor = nv_dither(nv_social(vUv),uCor.a);\n"
  "}\n",

  // GFX_AVATAR: exact radial mask. GFX_CARD uses the SDF of a rounded rectangle and
  // parallax over-scan; on a small circle that left the edge irregular and shifted the
  // photo inside the disc.
  "void main(){\n"
  "  vec2 p=(vUv-0.5)*vec2(uAspect,1.0);\n"
  "  float d=length(p);\n"
  // 1 px ramp INSIDE the disc (the quad of this mode has no margin).
  // It was smoothstep(0.500,0.486): 1.4% of the height, 0.4 px on a disc of 27.
  "  float m=clamp((0.5-d)*uAlt,0.0,1.0);\n"
  "  if(m<=0.001) discard;\n"
  // uPar.y raises the cover window (fraction of the texture): face at the top of the portrait.
  "  vec2 uvc=cover(vUv); uvc.y-=uPar.y;\n"
  "  vec3 c=texture2D(uTex,clamp(uvc,0.0,1.0)).rgb;\n"
  "  gl_FragColor=vec4(c,m*uCor.a);\n"
  "}\n",

  // GFX_RETRATO: keeps the vertical framing of the profile still and anchors it to the
  // right. Outside the photo the shader is transparent, letting the base hero show
  // through without the seam of a second panel.
  "void main(){\n"
  // The pipeline can deliver JPEG/RGB or PNG with real alpha. We do not try to guess the
  // background by luminance: dark hair and clothes are also valid pixels and a heuristic
  // chroma-key would erase them. Without a matte, the fallback is the whole photo with a
  // safe edge dissolve; with alpha, the silhouette supplied by the source stays intact.
  // Editorial zoom: the reference does not show the whole portrait; it shows the head
  // filling the hero and leaving through the right edge. The vertical crop enlarges the
  // face without stretching the texture.
  "  float cropY=0.05;\n"
  "  float cropH=0.78;\n"
  "  float dispW=clamp((uTexAsp/uAspect)/cropH,0.46,0.90);\n"
  "  float x0=1.0-dispW;\n"
  "  float localX=clamp((vUv.x-x0)/dispW,0.0,1.0);\n"
  "  vec2 uv=vec2(localX,cropY+vUv.y*cropH);\n"
  "  float inside=step(x0,vUv.x)*step(vUv.x,1.0);\n"
  "  vec4 pix=texture2D(uTex,clamp(uv,0.0,1.0));\n"
  "  vec3 c=pix.rgb;\n"
  // Wide dissolve on the four edges: the portrait blends into the banner instead of
  // revealing a gray rectangle. The center stays whole so the face keeps its detail and contrast.
  "  float left=smoothstep(0.0,0.28,localX);\n"
  "  float right=1.0-smoothstep(0.82,1.0,localX);\n"
  "  float top=smoothstep(0.0,0.12,vUv.y);\n"
  "  float bottom=1.0-smoothstep(0.68,0.99,vUv.y);\n"
  "  float mask=inside*left*right*top*bottom*pix.a;\n"
  "  if(mask<=0.001) discard;\n"
  "  gl_FragColor=vec4(c,uCor.a*mask);\n"
  "}\n",

  // GFX_DISCO: circular fill with antialias. When it sits behind the avatar it produces a
  // perfect ring without hiding pixels of the image or creating jagged edges.
  "void main(){\n"
  "  vec2 p=(vUv-0.5)*vec2(uAspect,1.0);\n"
  "  float m=clamp((0.5-length(p))*uAlt,0.0,1.0);\n"
  "  if(m<=0.001) discard;\n"
  "  gl_FragColor=vec4(uCor.rgb,uCor.a*m);\n"
  "}\n",

  // Production illustration: do not crop, recolor, flatten or add fake detail.
  // The caller fits the source aspect within the header, anchored right.
  "void main(){\n"
  "  vec4 c=texture2D(uTex,vUv);\n"
  "  float edge=smoothstep(0.0,0.32,vUv.x);\n"
  "  edge*=smoothstep(0.0,0.045,vUv.y);\n"
  "  edge*=1.0-smoothstep(0.84,1.0,vUv.y);\n"
  "  gl_FragColor=vec4(c.rgb,c.a*uCor.a*edge);\n"
  "}\n",

  // GFX_VEU_CARD: the five-stop ramp of the episode card, per pixel.
  //
  // Written as three chained mix() calls instead of a loop: GLSL ES 1.00 does not guarantee
  // a loop with a variable limit, and three mix calls compile to the same handful of
  // instructions that a loop would generate.
  "void main(){\n"
  "  float m = bordaR(vUv, uRaio, uAspect);\n"
  "  if (m <= 0.001) discard;\n"
  "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
  "  highp float t = clamp(vUv.y, 0.0, 1.0);\n"
  "  highp float g = mix(0.06, 0.18, smoothstep(0.00, 0.22, t));\n"
  "  g = mix(g, 0.62, smoothstep(0.22, 0.52, t));\n"
  "  g = mix(g, 0.86, smoothstep(0.52, 0.82, t));\n"
  "  g = mix(g, 0.95, smoothstep(0.82, 1.00, t));\n"
  "#else\n"
  "  mediump float t = clamp(vUv.y, 0.0, 1.0);\n"
  "  float g = mix(0.06, 0.18, smoothstep(0.00, 0.22, t));\n"
  "  g = mix(g,   0.62, smoothstep(0.22, 0.52, t));\n"
  "  g = mix(g,   0.86, smoothstep(0.52, 0.82, t));\n"
  "  g = mix(g,   0.95, smoothstep(0.82, 1.00, t));\n"
  "#endif\n"
  "  gl_FragColor = nv_dither(uCor.rgb, uCor.a * g * m);\n"
  "}\n",

  // GFX_BRILHO_TOPO: light highlight at the top, per-pixel ramp, corners of the card.
  //
  // The ramp is the smoothstep SQUARED, for the same reason written in GFX_VEU_BAIXO: with a
  // linear ramp the eye sees the second derivative and a seam appears where it starts, which
  // is exactly the "line" that a flat rectangle already made, only weaker.
  "void main(){\n"
  "  float d = sdf(vUv, uRaio, uAspect);\n"
  "  float m = borda(d);\n"
  "  if (m <= 0.001) discard;\n"
  // uPar.y > 0 TURNS THE RAMP BOTTOM-UP (dark veil under the caption of the landscape card):
  // full from the base up to uPar.y and zero at uPar.x, measured from the base. With
  // uPar.y = 0 the math is the usual one, the top highlight.
  "  float yy = uPar.y > 0.0 ? 1.0 - vUv.y : vUv.y;\n"
  "  float t = 1.0 - smoothstep(uPar.y, max(uPar.x, uPar.y + 0.001), yy);\n"
  "  gl_FragColor = nv_dither(uCor.rgb, uCor.a * t * t * m);\n"
  "}\n",

  // GFX_ARTE — a textura intacta, recortada pelos cantos. Ver a nota em gfx.h.
  "void main(){\n"
  "  float m = bordaR(vUv, uRaio, uAspect);\n"
  "  if (m <= 0.001) discard;\n"
  "  vec4 t = texture2D(uTex, vUv);\n"
  // uFoco > 0 = FULL-SCREEN ART WITH THE SETTINGS VEIL IN THE SAME PASS (only with opaque
  // art and alpha 1, see gfx_arte_veu): black with alpha V(x), V = uFoco in the middle,
  // rising to uFoco + (1-uFoco)*uPar.x at the left edge and uFoco + (1-uFoco)*uPar.y on the
  // right: the same gradient as the two halves of GFX_VEU_CSS, with the same noise (it only
  // lightens, like the black veil).
  "  if (uFoco > 0.0) {\n"
  "    float v = uFoco + (1.0 - uFoco) * (vUv.x < 0.5 ? uPar.x * (1.0 - 2.0 * vUv.x) : uPar.y * (2.0 * vUv.x - 1.0));\n"
  "    gl_FragColor = vec4(t.rgb * (1.0 - v) + nv_dither(vec3(0.0), 1.0).rgb, 1.0);\n"
  "    return;\n"
  "  }\n"
  "  gl_FragColor = vec4(t.rgb, t.a * uCor.a * m);\n"
  "}\n",

  // GFX_LUZ: the radial falloff of GFX_SOMBRA, pinned to the corners of the panel. The
  // distance is measured as a fraction of the HEIGHT on both axes (x is multiplied by
  // uAspect), otherwise the light comes out oval on a landscape panel.
  "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
  "#define GFX_LUZ_PREC highp\n"
  "#else\n"
  "#define GFX_LUZ_PREC mediump\n"
  "#endif\n"
  "void main(){\n"
  "  float m = bordaR(vUv, uRaio, uAspect);\n"
  "  if (m <= 0.001) discard;\n"
  "  GFX_LUZ_PREC vec2 p = (vUv - uPar) * vec2(uAspect, 1.0);\n"
  // The linear falloff squared still showed a circular boundary on TVs with low fragment
  // precision. Using highp when the GPU offers it keeps mediump from rounding the alpha
  // bands; the cubic easing opens the penumbra and keeps the falloff in the same shape on
  // the GLES2 TVs without highp.
  "  GFX_LUZ_PREC float t = clamp(1.0 - length(p) / max(uFoco, 0.001), 0.0, 1.0);\n"
  "  GFX_LUZ_PREC float suave = t * t * (3.0 - 2.0 * t);\n"
  "  gl_FragColor = nv_dither(uCor.rgb, suave * suave * uCor.a * m);\n"
  "}\n",

  // GFX_SINO: small bell outline resolved in the fragment. It is used by the toast because
  // a new texture could still be in the decode thread when the notice comes in; a native
  // glyph has to be present in the first frame and stays clean when the TV scales it down.
  "void main(){\n"
  "  vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  "  float dome = length((p - vec2(0.0, 0.035)) / vec2(0.275, 0.285)) - 1.0;\n"
  "  float shell = 1.0 - smoothstep(0.008, 0.045, abs(dome));\n"
  "  shell *= 1.0 - step(0.225, p.y);\n"
  "  vec2 qb = abs(p - vec2(0.0, 0.225)) - vec2(0.31, 0.035);\n"
  "  float bd = length(max(qb, 0.0)) + min(max(qb.x, qb.y), 0.0) - 0.035;\n"
  "  float base = 1.0 - smoothstep(0.008, 0.026, bd);\n"
  "  float top = 1.0 - smoothstep(0.010, 0.028, length((p - vec2(0.0, -0.285)) / vec2(0.045, 0.045)) - 1.0);\n"
  "  float clapper = 1.0 - smoothstep(0.010, 0.028, length((p - vec2(0.0, 0.300)) / vec2(0.055, 0.040)) - 1.0);\n"
  "  float m = max(max(shell, base), max(top, clapper));\n"
  "  if (m <= 0.002) discard;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_ESQUELETO: the card LOADING: the #2C2C2C surface with a light band that crosses the
  // SCREEN (not each card on its own). uPar.x = where the wave is, as a fraction of the
  // screen width; uPar.y = x of the card, on the same fraction; uFoco = width of the card,
  // likewise. That way the cards of a row light up in sequence, like one single light
  // passing, and the math is the same as GFX_COR plus an exp: no extra drawing.
  "void main(){\n"
  "  float m = bordaR(vUv, uRaio, uAspect);\n"
  "  if (m <= 0.001) discard;\n"
  "  float x = uPar.y + vUv.x * uFoco + (1.0 - vUv.y) * 0.05 - uPar.x;\n"
  "  float b = exp(-x*x*70.0);\n"
  "  gl_FragColor = vec4(uCor.rgb + b * 0.05, uCor.a * m);\n"
  "}\n",

  // GFX_LINHA: distance to the segment; smooth core and quadratic halo. Everything in units
  // of the rectangle's height, which is the only scale the shader has.
  "void main(){\n"
  "  vec2 p = vUv * vec2(uAspect, 1.0);\n"
  "  float g = uRaio;\n"
  "  vec2 a = vec2(g, uPar.x > 0.5 ? 1.0 - g : g);\n"
  "  vec2 b = vec2(uAspect - g, uPar.x > 0.5 ? g : 1.0 - g);\n"
  "  vec2 ab = b - a;\n"
  "  float t = clamp(dot(p - a, ab) / max(dot(ab, ab), 0.000001), 0.0, 1.0);\n"
  "  float d = length(p - a - ab * t);\n"
  "  float nucleo = 1.0 - smoothstep(uFoco * 0.5, uFoco * 1.6, d);\n"
  "  float h = clamp(1.0 - d / max(g, 0.0001), 0.0, 1.0);\n"
  "  float m = max(nucleo, h * h * 0.32);\n"
  "  if (m <= 0.003) discard;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_CEU: cell hash without sine (the sine of a large number in mediump turns into
  // stripes on the Mali); highp only where it exists.
  "\n#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#endif\n#endif\n"
  "float h12(vec2 c){\n"
  "  vec3 p3 = fract(vec3(c.xyx) * 0.1031);\n"
  "  p3 += dot(p3, p3.yzx + 33.33);\n"
  "  return fract((p3.x + p3.y) * p3.z);\n"
  "}\n"
  "void main(){\n"
  "  vec2 q = vUv * vec2(uAspect, 1.0);\n"
  "  vec2 gr = q * 58.0 + uPar;\n"
  "  vec2 c = floor(gr);\n"
  "  vec2 f = fract(gr) - 0.5;\n"
  "  float h = h12(c);\n"
  "  float h2 = fract(h * 17.13);\n"
  "  vec2 o = (vec2(h2, fract(h * 31.7)) - 0.5) * 0.55;\n"
  "  float d = length(f - o);\n"
  "  float tw = 0.62 + 0.38 * sin(uFoco * (0.6 + 1.8 * h2) + h * 40.0);\n"
  "  float s = step(0.972, h) * (1.0 - smoothstep(0.02, 0.07 + 0.10 * h2 * h2, d)) * tw * (0.35 + 0.65 * h2);\n"
  "  float s2 = step(0.996, h) * (1.0 - smoothstep(0.0, 0.40, d)) * 0.20;\n"
  // The reading column (right) keeps half of the stars.
  "  s *= 1.0 - 0.55 * smoothstep(0.68, 0.72, vUv.x);\n"
  "  float n1 = 1.0 - smoothstep(0.0, 0.95, length((q - vec2(uAspect * 0.36, 0.50)) * vec2(0.62, 1.0)));\n"
  "  float n2 = 1.0 - smoothstep(0.0, 0.70, length((q - vec2(uAspect * 0.80, 0.18)) * vec2(0.80, 1.0)));\n"
  "  vec3 base = vec3(0.018, 0.019, 0.030) + uCor.rgb * (0.20 * n1 * n1) + vec3(0.20, 0.24, 0.42) * (0.07 * n2 * n2);\n"
  "  gl_FragColor = nv_dither(base + vec3(0.82, 0.86, 1.0) * (s + s2), 1.0);\n"
  "}\n",

  // GFX_COR_GRAD: GFX_COR with the three gradient stops in place of the color.
  // The direction is almost horizontal (78/22): on a flat button the whole gradient fits in
  // what the eye sees, and the shadow falls in the bottom right corner, where the light of a
  // surface lit from the top-left would fall. The slow offset (uTempo) is the light moving
  // across the material, ~9 s per turn; the 6% highlight at the top is what makes the surface
  // read as material and not as paint.
  "vec3 grad3(float t){\n"
  "  t = clamp(t, 0.0, 1.0);\n"
  "  return t < 0.5 ? mix(uGrad0, uGrad1, t * 2.0) : mix(uGrad1, uGrad2, t * 2.0 - 1.0);\n"
  "}\n"
  "void main(){\n"
  "  float m = bordaR(vUv, uRaio, uAspect);\n"
  "  if (m <= 0.001) discard;\n"
  "  float t = vUv.x * 0.78 + vUv.y * 0.22 + 0.10 * sin(uTempo * 0.7);\n"
  "  vec3 c = grad3(t) + (1.0 - vUv.y) * 0.06;\n"
  "  gl_FragColor = nv_dither(c, uCor.a * m);\n"
  "}\n",

  // GFX_ANEL_GRAD: the GFX_ANEL ring with the gradient ROTATING around it: the light stop
  // moves along the outline (one turn every ~7 s). It is the "live" focus ring; still with
  // reduced animations.
  "vec3 grad3(float t){\n"
  "  t = clamp(t, 0.0, 1.0);\n"
  "  return t < 0.5 ? mix(uGrad0, uGrad1, t * 2.0) : mix(uGrad1, uGrad2, t * 2.0 - 1.0);\n"
  "}\n"
  "void main(){\n"
  "  float d = sdf(vUv, uRaio, uAspect);\n"
  "  float esp = max(uPar.x, 0.0015);\n"
  "  float m = borda(d) * clamp(0.5 + (d + esp) * uAlt, 0.0, 1.0);\n"
  "  if (m <= 0.002) discard;\n"
  "  vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  "  if (uPar.y > 0.5) {\n"
  "    float tt = fract((atan(p.y, p.x) / 6.2831853 + 0.5) * uPar.y);\n"
  "    m *= smoothstep(0.56, 0.44, tt);\n"
  "    if (m <= 0.002) discard;\n"
  "  }\n"
  "  if (uPar.y < 0.0) {\n"   // o arco do GFX_ANEL
  "    float ta = fract(atan(p.x, -p.y) / 6.2831853 - uDesliza);\n"
  "    m *= smoothstep(0.0, 0.01, ta) * smoothstep(-uPar.y, -uPar.y - 0.01, ta);\n"
  "    if (m <= 0.002) discard;\n"
  "  }\n"
  "  float g = 0.5 + 0.5 * cos(atan(p.y, p.x) - uTempo * 0.9);\n"
  "  gl_FragColor = vec4(grad3(g), uCor.a * m);\n"
  "}\n",

  // GFX_AMBIENTE: four large, soft region lights, breathing.
  //
  // The centers sit OUTSIDE the screen (the light enters from the edges, like the light of a
  // wall behind the TV) and oscillate by a few percent at different periods, and so does the
  // intensity of each one: no two ever beat together, so the screen does not "pulse", it
  // breathes. The color is the WEIGHTED AVERAGE of the lights and the alpha their sum, at most
  // 0.72 (it was 0.5 and the light hardly showed): it tints strongly, but the white text on
  // top still reads.
  //
  // DITHER: the nv_dither from the header. This one added n/255 to the color AND to the alpha
  // without dividing by the alpha, and with the alpha at most 0.5 the final pixel moved by a
  // quarter of a step: too little to undo the band that the C9 showed.
  // highp where it exists: the sum of the four lights is wide and slow.
  "\n#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#endif\n#endif\n"
  "float luz(vec2 q, vec2 c, float r){\n"
  "  float k = 1.0 - smoothstep(0.0, r, length(q - c));\n"
  "  return k * k;\n"
  "}\n"
  "void main(){\n"
  "  float A = uAspect;\n"
  "  vec2 q = vUv * vec2(A, 1.0);\n"
  "  float b = uTempo * 0.35;\n"
  "  float wE = luz(q, vec2(-0.12*A + 0.03*sin(b),         0.55 + 0.06*sin(b*0.7)), 1.30) * (0.85 + 0.15*sin(b*0.9));\n"
  "  float wD = luz(q, vec2( 1.12*A + 0.03*sin(b+2.0),     0.45 + 0.06*cos(b*0.8)), 1.30) * (0.85 + 0.15*sin(b*1.1+1.7));\n"
  "  float wT = luz(q, vec2( 0.55*A + 0.08*sin(b*0.5+1.0), -0.28), 1.15) * (0.85 + 0.15*sin(b*0.7+3.1));\n"
  "  float wB = luz(q, vec2( 0.45*A + 0.08*cos(b*0.6),     1.28), 1.15) * (0.85 + 0.15*sin(b*1.3+4.4));\n"
  "  float w = wE + wD + wT + wB;\n"
  "  vec3 c = (uReg0*wE + uReg1*wD + uReg2*wT + uReg3*wB) / max(w, 0.001);\n"
  "  gl_FragColor = nv_dither(c, min(w, 1.0) * 0.72 * uCor.a);\n"
  "}\n",

  // GFX_VITRINE: see gfx.h. The veil darkens TO BLACK (the page background is #0D0D0D,
  // indistinguishable from it), without depending on uFundo. The two ramps are those of GFX_VEU
  // (base and left), with the left one wider: on Dinamica the text takes 40% of the width and on
  // the Padrao banner, 45%.
  "void main(){\n"
  "  float m = bordaR(vUv, uRaio, uAspect);\n"
  "  if (m <= 0.001) discard;\n"
  "  vec2 uv = vec2(vUv.x - uDesliza, vUv.y);\n"
  "  float dentro = step(0.0, uv.x) * step(uv.x, 1.0);\n"
  "  float ra = uAspect / max(uTexAsp, 0.01);\n"
  "  if (uTexAsp > 0.0) {\n"
  "    if (ra > 1.0) uv.y = uv.y / ra + uPar.x * (1.0 - 1.0 / ra);\n"
  "    else          uv.x = (uv.x - 0.5) * ra + 0.5;\n"
  "  }\n"
  "  vec3 c = texture2D(uTex, clamp(uv, 0.0, 1.0)).rgb;\n"
  "  float ge = smoothstep(0.62, 0.0, vUv.x) * 0.80 * uFoco;\n"
  "  float gb = smoothstep(uCor.r > 0.0 ? uCor.r : 0.38, 1.0, vUv.y) * 0.72 * uFoco;\n"
  "  c *= 1.0 - clamp(ge + gb - ge * gb, 0.0, 1.0);\n"
  "  float d = smoothstep(0.66, 1.0, vUv.y);\n"
  "  float a = uCor.a * m * dentro * (1.0 - uPar.y * d * d);\n"
  "  gl_FragColor = (uLeve > 0.5 && a > 0.5) ? vec4(c, a) : nv_dither(c, a);\n"   // see GFX_VITRINE_DIN
  "}\n",

  // GFX_FUNDO_DIN: see gfx.h. COLOR ONLY: a vertical gradient of a single color. The top is
  // uCor.rgb, the base is that color times uFoco (the "fall"), with a smooth curve, and the usual
  // dither so the dark ramp does not turn into a step on the C9. No texture, no loop, no SDF:
  // one multiplication per pixel. uPar.x > 0 is the ALPHA fade of the base of the band (the brand
  // gradient on the collection page): without it the bottom edge of the rect is a hard step.
  "void main(){\n"
  "  vec3 c = uCor.rgb * mix(1.0, uFoco, smoothstep(0.0, 1.0, vUv.y));\n"
  "  float a = uCor.a;\n"
  "  if (uPar.x > 0.0) a *= 1.0 - smoothstep(uPar.x, uPar.y > uPar.x ? uPar.y : 1.0, vUv.y);\n"
  "  gl_FragColor = nv_dither(c, a);\n"
  "}\n",

  // GFX_COPIA: enlargement of the internal target (gpunivel.c). RGB AND ALPHA of the texture,
  // which is what sets it apart from GFX_SNAP (there the alpha comes from uCor): the alpha-0 hole
  // through which the video plane shows has to survive.
  NV_SGSR_SHADER,

  // GFX_HERO_CAM / GFX_HERO_CHEIO_CAM: THE LAYERS OF THE HIGHLIGHT IN A SINGLE PASS
  // (gfx_hero_camadas). Their OWN programs, not a branch in the highlight shaders: the GPU reserves
  // registers for the worst path of the program, and with the branch inside them the common
  // highlight pass also got slower (MEASURED on the C9: idle row 60 -> 49 fps; the social one, 30).
  //
  // The fragment does the math the blend did, in order: background (baked light in uAmb or the
  // background color), layer B (uTexB/uAlfaB, the art that leaves) and layer A (uTex/uCor.a). Each
  // layer goes through the same nv_dither and the same ramp it went through alone, so the pixel is
  // the blend's one, except for the rounding of the 8 bit mixer. The ramps are those of GFX_HERO and
  // GFX_HERO_CHEIO, copied.
  "void main(){\n"
  "  float xd = vUv.x - uDesliza;\n"
  "  float dentro = step(0.0, xd) * step(xd, 1.0);\n"
  "  vec3 c = texture2D(uTex, clamp(cover(vec2(xd, vUv.y)), 0.0, 1.0)).rgb;\n"
  "  vec3 bg = uFundo;\n"
  "  float y = vUv.y;\n"
  "  float av = clamp((y-0.820)/0.072,0.0,1.0)*0.25\n"
  "           + clamp((y-0.892)/0.063,0.0,1.0)*0.40\n"
  "           + clamp((y-0.955)/0.045,0.0,1.0)*0.35;\n"
  "  float t = vUv.x/0.45;\n"
  "  float ah = 1.0 - clamp(t/0.22,0.0,1.0)*0.14\n"
  "                 - clamp((t-0.22)/0.24,0.0,1.0)*0.30\n"
  "                 - clamp((t-0.46)/0.30,0.0,1.0)*0.40\n"
  "                 - clamp((t-0.76)/0.24,0.0,1.0)*0.16;\n"
  "  ah *= step(vUv.x, 0.45);\n"
  "  float rampa = clamp(ah + av - ah*av, 0.0, 1.0);\n"
  "  vec3 dst = (uAmbOn > 0.5) ? texture2D(uAmb, vAmb).rgb : bg;\n"
  "  vec3 cB = texture2D(uTexB, clamp(coverAsp(vec2(xd, vUv.y), uTexAspB), 0.0, 1.0)).rgb;\n"
  "  vec4 dB = (uVaza > 0.5) ? nv_dither(cB, uAlfaB * dentro * (1.0 - rampa)) : nv_dither(mix(cB, bg, rampa), uAlfaB * dentro);\n"
  "  vec4 dA = (uVaza > 0.5) ? nv_dither(c, uCor.a * dentro * (1.0 - rampa)) : nv_dither(mix(c, bg, rampa), uCor.a * dentro);\n"
  "  dst = mix(dst, dB.rgb, dB.a);\n"
  "  dst = mix(dst, dA.rgb, dA.a);\n"
  "  gl_FragColor = vec4(dst, 1.0);\n"
  "}\n",

  "void main(){\n"
  "  float xd = vUv.x - uDesliza;\n"
  "  float dentro = step(0.0, xd) * step(xd, 1.0);\n"
  "  vec3 c = texture2D(uTex, clamp(cover(vec2(xd, vUv.y)), 0.0, 1.0)).rgb;\n"
  "  vec3 bg = uFundo;\n"
  "  float y = vUv.y;\n"
  "  float av = clamp((y-0.640)/0.108,0.0,1.0)*0.35\n"
  "           + clamp((y-0.748)/0.108,0.0,1.0)*0.40\n"
  "           + clamp((y-0.856)/0.144,0.0,1.0)*0.25;\n"
  "  float t = vUv.x/0.65;\n"
  "  float ah = 1.0 - clamp(t/0.22,0.0,1.0)*0.10\n"
  "                 - clamp((t-0.22)/0.24,0.0,1.0)*0.10\n"
  "                 - clamp((t-0.46)/0.30,0.0,1.0)*0.38\n"
  "                 - clamp((t-0.76)/0.24,0.0,1.0)*0.42;\n"
  "  ah *= step(vUv.x, 0.65);\n"
  "  float rampa = clamp(ah + av - ah*av, 0.0, 1.0);\n"
  "  vec3 dst = (uAmbOn > 0.5) ? texture2D(uAmb, vAmb).rgb : bg;\n"
  "  vec3 cB = texture2D(uTexB, clamp(coverAsp(vec2(xd, vUv.y), uTexAspB), 0.0, 1.0)).rgb;\n"
  "  vec4 dB = (uVaza > 0.5) ? nv_dither(cB, uAlfaB * dentro * (1.0 - rampa)) : nv_dither(mix(cB, bg, rampa), uAlfaB * dentro);\n"
  "  vec4 dA = (uVaza > 0.5) ? nv_dither(c, uCor.a * dentro * (1.0 - rampa)) : nv_dither(mix(c, bg, rampa), uCor.a * dentro);\n"
  "  dst = mix(dst, dB.rgb, dB.a);\n"
  "  dst = mix(dst, dA.rgb, dA.a);\n"
  "  gl_FragColor = vec4(dst, 1.0);\n"
  "}\n",
  // GFX_JANELA: the carousel card. See the note in gfx.h.
  // uFoco = strength of the veil, uPar.x = fade of the scrolled page, uPar.y = which veil.
  "void main(){\n"
  "  float m = bordaR(vUv, uRaio, uAspect);\n"
  "  if (m <= 0.001) discard;\n"
  "  vec2 u = uJan.xy + vUv * uJan.zw;\n"
  // In the CARD state the veil is only the bottom left corner, under the text (uPar.y = 0); on the
  // full page, the vignette of GFX_DETALHE (uPar.y = 1).
  // ONLY THE VEIL OF THE CURRENT STATE IS COMPUTED: when settled (uPar.y 0 or 1) the other set of
  // ramps was computed and thrown away, ~18 ops per pixel on a card of 0.8 of the screen. MEASURED on
  // the TCL Smart TV Pro (Mali-G52, GPU timer): the title card cost 15.5 ms, ~90 ops per pixel.
  // Uniform branch.
  "  float a;\n"
  "  if (uPar.y < 0.001) {\n"
  "    float ac = (1.0 - smoothstep(0.18, 0.72, u.x)) * smoothstep(0.18, 0.68, u.y);\n"
  "    float base = smoothstep(0.56, 1.0, u.y) * 0.60;\n"
  "    a = 1.0 - (1.0 - ac) * (1.0 - base);\n"
  "  } else if (uPar.y > 0.999) {\n"
  "    a = 1.0 - smoothstep(0.0, 0.82, u.x);\n"
  "    float ab = smoothstep(0.70, 1.0, u.y) * 0.92;\n"
  "    a = 1.0 - (1.0 - a) * (1.0 - ab);\n"
  "  } else {\n"
  "    float ap = 1.0 - smoothstep(0.0, 0.82, u.x);\n"
  "    float ab = smoothstep(0.70, 1.0, u.y) * 0.92;\n"
  "    ap = 1.0 - (1.0 - ap) * (1.0 - ab);\n"
  "    float ac = (1.0 - smoothstep(0.18, 0.72, u.x)) * smoothstep(0.18, 0.68, u.y);\n"
  "    float base = smoothstep(0.56, 1.0, u.y) * 0.60;\n"
  "    ac = 1.0 - (1.0 - ac) * (1.0 - base);\n"
  "    a = mix(ac, ap, uPar.y);\n"
  "  }\n"
  // VEIL ONLY (uCor.r < 0.5): the trailer plays on the card, behind the canvas, through the hole; the
  // veil stays on top with alpha, so the text follows in the same darkness.
  "  if (uCor.r < 0.5) { float va = clamp(a, 0.0, 1.0) * uFoco;\n"
  "    va = 1.0 - (1.0 - va) * (1.0 - uPar.x * (1.0 - uPar.y));\n"
  "    gl_FragColor = nv_dither(uFundo, va * uCor.a * m * (1.0 - uPar.x * uPar.y)); return; }\n"
  "  vec2 uv = u;\n"
  "  if (uTexAsp > 0.0) { float ra = 1.7777778 / uTexAsp;\n"
  "    if (ra > 1.0) uv.y = (uv.y - 0.5) / ra + 0.5; else uv.x = (uv.x - 0.5) * ra + 0.5; }\n"
  "  vec3 c = texture2D(uTex, clamp(uv, 0.0, 1.0)).rgb;\n"
  // The window converges to the same composition as GFX_DETALHE: the vignette reveals the ambient
  // base/Frost, and the scroll erases the art by alpha. On the closed card (uPar.y=0) it keeps the
  // previous opaque veil.
  "  float v = clamp(a, 0.0, 1.0) * uFoco;\n"
  "  float e = clamp(uPar.y, 0.0, 1.0);\n"
  "  float vaz = uVaza > 0.5 ? e : 0.0;\n"
  "  c = mix(c, uFundo, v * (1.0 - vaz));\n"
  "  c = mix(c, uFundo, uPar.x * (1.0 - e));\n"
  // Light effects: no dither where the art dominates (v < 0.5), as in the highlight.
  "  float aj = uCor.a * m * (1.0 - v * vaz) * (1.0 - uPar.x * e);\n"
  "  gl_FragColor = (uLeve > 0.5 && v < 0.5) ? vec4(c, aj) : nv_dither(c, aj);\n"
  "}\n",

  // GFX_VEU_CSS: a gradient from one edge to the other (see gfx.h). No SDF: the veil is always a
  // rectangle at the screen edge.
  "void main(){\n"
  "  float d = uPar.x < 0.5 ? 1.0 - vUv.y : uPar.x < 1.5 ? vUv.y : uPar.x < 2.5 ? vUv.x : 1.0 - vUv.x;\n"
  "  d = clamp(d / max(uPar.y, 0.001), 0.0, 1.0);\n"
  "  float g = uFoco > 0.0 ? pow(1.0 - d, uFoco) : 1.0 - smoothstep(0.0, 1.0, d);\n"
  // uRaio (which this mode does not use for the corner) = a flat layer of the SAME color under the
  // gradient, already composed: 1-(1-base)(1-veu). 0 = just the gradient.
  "  gl_FragColor = nv_dither(uCor.rgb, uRaio + (1.0 - uRaio) * uCor.a * g);\n"
  "}\n",

  // GFX_MINI: the target of a thumbnail (gfx_mini_*): the texture is an FBO (origin at the bottom),
  // clipped by the corners.
  "void main(){\n"
  "  float m = bordaR(vUv, uRaio, uAspect);\n"
  "  if (m <= 0.001) discard;\n"
  "  vec4 t = texture2D(uTex, vec2(vUv.x, 1.0 - vUv.y));\n"
  "  gl_FragColor = vec4(t.rgb / max(t.a, 0.004), t.a * uCor.a * m);\n"
  "}\n",

  // GFX_TEXTURA: the pill/bar made of the title's MATERIAL (highlight color "Textura", accents-mockup.html
  // frames 8-10). uJan = crop of the texture in UV (origin xy, size zw) already in "cover" for this rect;
  // uCor.rgb = the flat color underneath (the transparent part of the logo shows it) and uCor.a the alpha;
  // uFoco = strength of the texture (1 Textura, 0.35 subtle); uPar.x = alpha of the veil behind the label
  // (ellipse 62% x 78% at 56%/50%, like the radial-gradient of the mockup) and uPar.y = 1 white veil (dark
  // ink), 0 black. Corners by the SDF, grain by nv_dither.
  "void main(){\n"
  "  float m = bordaR(vUv, uRaio, uAspect);\n"
  "  if (m <= 0.001) discard;\n"
  "  vec4 t = texture2D(uTex, uJan.xy + vUv * uJan.zw);\n"
  "  vec3 c = mix(uCor.rgb, t.rgb, t.a * uFoco);\n"
  "  vec2 q = (vUv - vec2(0.56, 0.5)) / vec2(0.62, 0.78);\n"
  "  c = mix(c, vec3(uPar.y), uPar.x * clamp(1.0 - length(q), 0.0, 1.0));\n"
  "  gl_FragColor = nv_dither(c, uCor.a * m);\n"
  "}\n",

  // GFX_VIDRO: port of fs_glass.frag from PlxNative (GPL-3.0-or-later, (c) 2026 Gleb Linnik and
  // contributors; see gfx_vidro). uTex = the BLURRED backdrop (half resolution, read at screen
  // coordinates through vAmb); without it (uV1.w = 0: nested, video, "Vidro fosco" off) the surface
  // comes out flat: the translucent scrim over the screen, with the same rim. Everything in target
  // pixels: uV0 = half width, half height, radius, bevel; uV1 = lens, how much of the scrim the chamfer
  // releases, rim width, font. Non-premultiplied output, coverage only in the alpha (as theirs does).
  "uniform vec4 uV0;\n"
  "uniform vec4 uV1;\n"
  "uniform NV_HP vec2 uUvPx;\n"
  "uniform vec4 uScrT;\n"
  "uniform vec4 uScrB;\n"
  "uniform vec4 uAro;\n"
  "uniform vec4 uAroLuz;\n"
  "uniform vec4 uLuzBorda;\n"
  "uniform vec3 uLuzDir;\n"
  "uniform vec4 uEspec;\n"
  // Density resolved by the background (their "density solve"): x = maximum luminance behind the text,
  // y/z = scrim ceiling at the top/bottom, w = enable.
  // uAmostra = center of the panel and half a step of the 4 samples, in screen UV.
  "uniform vec4 uDens;\n"
  "uniform NV_HP vec4 uAmostra;\n"
  // Their dither (dither.glsl): 256x256 TPDF tile on unit 3, GL_REPEAT + GL_NEAREST, +-1 LSB.
  // uRuidoEsc = target size / 256.
  "uniform sampler2D uRuido;\n"
  "uniform NV_HP vec2 uRuidoEsc;\n"
  // Casa (2026-12-18): Liquid Glass iridescence. The rim and the specular hairline take a faint
  // hue that turns with the edge normal (blue/lilac on one side, green/gold on the other), mixed
  // with white by uIris (0 = the old white rim, byte for byte). Only rim fragments pay for it.
  "uniform float uIris;\n"
  // Casa (2026-12-19): the GLOW of a press (Liquid Glass UI engine.ts, uGlow): centre in glass pixels, radius, amount.
  "uniform vec4 uBrilho;\n"
  "vec3 vd_iris(NV_HP vec2 n){\n"
  "  float h = atan(n.y, n.x + 1e-4) * 0.159155;\n"
  "  vec3 c = 0.5 + 0.5 * cos(6.2832 * (h + vec3(0.0, 0.33, 0.67)));\n"
  "  return mix(vec3(1.0), 0.62 + 0.38 * c, uIris);\n"
  "}\n"
  "vec3 vd_dither(vec3 c){ return c + (texture2D(uRuido, vAmb * uRuidoEsc).r - 0.5) * (2.0 / 255.0); }\n"
  // Casa (2026-12-19): the top reflection of Liquid Glass UI (github.com/bilalgursen/liquid-glass, MIT,
  // (c) 2026 Bilal Abdullah Gursen; engine.ts, FRAGMENT): the upper half a few percent darker, less in blue, over
  // the whole glass. Their dim() is pow(k, 1/2.2); for k > 0.8 it is 1 - 0.4545 (1 - k) within 0.6 %.
  "vec3 vd_topo(NV_HP vec2 p){\n"
  "  float top = (1.0 - smoothstep(-0.05, 0.75, p.y / uV0.y)) * (1.0 - 0.12 * p.x / uV0.x) * 0.18 + 0.02;\n"
  "  return 1.0 - 0.4545 * top * vec3(1.0, 1.0, 0.72);\n"
  "}\n"
  "NV_HP float vd_box(NV_HP vec2 p, NV_HP vec2 b, NV_HP float r){\n"
  "  NV_HP vec2 q = abs(p) - b + vec2(r);\n"
  "  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;\n"
  "}\n"
  "NV_HP vec2 vd_normal(NV_HP vec2 p, NV_HP vec2 b, NV_HP float r){\n"
  "  NV_HP vec2 s = sign(p);\n"
  "  NV_HP vec2 q = abs(p) - b + vec2(r);\n"
  "  NV_HP vec2 m = max(q, 0.0);\n"
  "  if (m.x > 0.0 || m.y > 0.0) return s * normalize(m + vec2(1e-5));\n"
  "  return s * (q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0));\n"
  "}\n"
  "float vd_lum(vec3 c){ return dot(c * c, vec3(0.2126, 0.7152, 0.0722)); }\n"
  "vec4 vd_scrim(float fy, float need){\n"
  "  vec4 s = mix(uScrT, uScrB, fy);\n"
  "  s.a = max(s.a, min(need + (uScrB.a - uScrT.a) * fy, mix(uDens.y, uDens.z, fy)));\n"
  "  return s;\n"
  "}\n"
  // Casa (2026-12-19): the light stack of Liquid Glass UI (engine.ts FRAGMENT, after the bend; MIT, see main below),
  // shared by the clear and the tinted glass as in their shader: inner shading, studio rim light, warm caustic.
  "vec3 vd_luz(vec3 rgb, NV_HP vec2 p, NV_HP float d, NV_HP vec2 nrm, NV_HP float bev, float g){\n"
  "  float up = max(-nrm.y, 0.0), dn = max(nrm.y, 0.0), lf = max(-nrm.x, 0.0), rt = max(nrm.x, 0.0);\n"
  "  float hx = (d + 0.45 * bev) / (0.26 * bev);\n"
  "  float shade = smoothstep(-0.19 * bev, -0.024 * bev, d) * (up + lf * 0.6 + rt * 0.3 + dn * 0.15) * 0.22\n"
  "              + smoothstep(-0.73 * bev, -0.13 * bev, d) * lf * 0.2\n"
  "              + exp(-hx * hx) * (rt * 0.9 + up * 0.5 + lf * 0.4 + dn * 0.3) * 0.15;\n"
  "  rgb *= 1.0 - 0.4545 * min(shade, 0.55);\n"
  "  NV_HP float rw = clamp(uV0.y / 60.0, 1.1 * uV1.z, 2.0 * uV1.z);\n"
  "  float rl = 1.0 - smoothstep(0.0, rw * 1.6, abs(d + rw * 1.8));\n"
  "  float fall = p.y / (0.5 * uV0.y);\n"
  "  rgb += vec3(rl * (rt * rt * exp(-fall * fall) * 0.9 + dn * dn * 0.2 + lf * lf * 0.55) * 0.55);\n"
  // Casa (2026-12-19): their glow, after the rim light and before the caustic: the luminance L becomes L^(1/(1+g)).
  "  if (g > 0.0) { float L = max(dot(rgb, vec3(0.2126, 0.7152, 0.0722)), 1e-4); rgb *= pow(L, 1.0 / (1.0 + g)) / L; }\n"
  "  float tl = pow(clamp(-d / bev, 0.0, 1.0), 0.714);\n"
  "  rgb += vec3(1.0, 0.92, 0.86) * (smoothstep(0.72, 0.98, 1.0 - sqrt(1.0 - (1.0 - tl) * (1.0 - tl))) * dn * 0.08);\n"
  "  return rgb;\n"
  "}\n"
  "void main(){\n"
  "  NV_HP vec2 p = (vUv - 0.5) * 2.0 * uV0.xy;\n"
  "  NV_HP float d = vd_box(p, uV0.xy, uV0.z);\n"
  "  float cov = 1.0 - smoothstep(-1.0, 1.0, d);\n"
  "  float rimShape = smoothstep(-uV1.z - 0.75, -uV1.z + 0.75, d) * (1.0 - smoothstep(-0.5, 0.5, d));\n"
  "  if (cov <= 0.0 && rimShape <= 0.0) discard;\n"
  // Casa (2026-12-19): TINTED glass of Liquid Glass UI (uEspec.w = 1, gfx_vidro_tinto): their `glass = mix(uSurface,
  // uColor, 1.0 - edge * uEdgeClear)`, edgeClear 0.2, uSurface = what lies under it (the blurred backdrop), then the
  // top reflection and the light stack. No bend: tinted glass reads no picture through it.
  "  if (uEspec.w > 0.5) {\n"
  "    NV_HP float bev = uV0.w;\n"
  "    float edge = 1.0 - smoothstep(0.0, 0.35 * bev, -d);\n"
  "    vec3 sf = uV1.w >= 0.5 ? texture2D(uTex, vAmb).rgb : uEspec.rgb;\n"
  "    vec3 rgb = mix(sf, uEspec.rgb, 1.0 - edge * 0.2) * vd_topo(p);\n"
  "    NV_HP vec2 gd = (p - uBrilho.xy) / max(uBrilho.z, 1.0);\n"
  "    float g = uBrilho.w > 0.0 ? uBrilho.w * exp(-dot(gd, gd)) : 0.0;\n"
  "    if (d > -bev || g > 0.0) rgb = vd_luz(rgb, p, d, vd_normal(p, uV0.xy, uV0.z), bev, g);\n"
  "    gl_FragColor = vec4(vd_dither(rgb), cov * uCor.a);\n"
  "    return;\n"
  "  }\n"
  "  float fy = clamp(p.y / uV0.y * 0.5 + 0.5, 0.0, 1.0);\n"
  "  float need = 0.0;\n"
  "  vec4 sc = vec4(0.0);\n"
  "  if (uV1.w >= 0.5) {\n"
  "    if (uDens.w > 0.5) {\n"
  "      float lg = vd_lum(texture2D(uTex, uAmostra.xy).rgb);\n"
  "      lg = max(lg, vd_lum(texture2D(uTex, uAmostra.xy + uAmostra.zw).rgb));\n"
  "      lg = max(lg, vd_lum(texture2D(uTex, uAmostra.xy - uAmostra.zw).rgb));\n"
  "      lg = max(lg, vd_lum(texture2D(uTex, uAmostra.xy + vec2(uAmostra.z, -uAmostra.w)).rgb));\n"
  "      lg = max(lg, vd_lum(texture2D(uTex, uAmostra.xy - vec2(uAmostra.z, -uAmostra.w)).rgb));\n"
  "      need = lg > uDens.x ? 1.0 - sqrt(uDens.x / lg) : 0.0;\n"
  "    }\n"
  "    sc = vd_scrim(fy, need);\n"
  // Casa (2026-12-19): CLEAR GLASS of Liquid Glass UI (button-sized pills, see gfx_vidro): a WHITE scrim
  // (uScrT.r > 0.5) is the engine's tint over a dark page, so the glass reads lighter than what is behind it, as
  // in the approved preview. A bright backdrop is first dimmed by the density solve, so white text still reads.
  "    if (uScrT.r > 0.5) { vec4 sw = mix(uScrT, uScrB, fy); sc = vec4(sw.rgb, sw.a); need = min(need, uDens.y); }\n"
  "    else need = 0.0;\n"
  // Core, after the bevel: no lens, no edge light, just the scrim. Before the normal and the rim,
  // which it does not use: that is almost the whole panel.
  "    if (d < -uV0.w) {\n"
  "      vec3 f = mix(texture2D(uTex, vAmb).rgb * vd_topo(p) * (1.0 - need), sc.rgb, sc.a);\n"
  "      gl_FragColor = vec4(vd_dither(f), uCor.a);\n"
  "      return;\n"
  "    }\n"
  "  }\n"
  "  NV_HP vec2 nrm = vd_normal(p, uV0.xy, uV0.z);\n"
  "  float rimw = clamp(rimShape * uAro.a, 0.0, 1.0);\n"
  "  float litw = clamp(rimShape * uAroLuz.a * max(-nrm.y, 0.0), 0.0, 1.0);\n"
  "  if (uV1.w < 0.5) {\n"
  // CHAPADO: o scrim e a camada translucida; o aro e a luz dele por cima,
  // compostos aqui ("B sobre A": alfa = aA + aB - aA*aB).
  "    vec4 s = mix(uScrT, uScrB, fy);\n"
  "    float a0 = s.a * cov;\n"
  "    vec3 c = s.rgb;\n"
  "    float w = max(rimw, litw);\n"
  "    vec3 rc = mix(uAro.rgb * (uIris > 0.0 && w > 0.001 ? vd_iris(nrm) : vec3(1.0)), uAroLuz.rgb, litw / max(w, 0.001));\n"
  "    float al = a0 + w - a0 * w;\n"
  "    c = (rc * w + c * a0 * (1.0 - w)) / max(al, 0.001);\n"
  "    gl_FragColor = vec4(vd_dither(c), al * uCor.a);\n"
  "    return;\n"
  "  }\n"
  // Casa (2026-12-19): THE BEVEL OF LIQUID GLASS UI (github.com/bilalgursen/liquid-glass, MIT, (c) 2026 Bilal
  // Abdullah Gursen; engine.ts FRAGMENT, the "Refraction" branch and the lighting after it), the look the owner
  // approved in the web preview built on their engine (19/12: "molto meglio"). It replaces PlxNative's outward
  // push, edge band and specular hairline. In design units of a 120-high glass, scaled here to target px by C
  // (vidroAplicar): uV0.w = the bevel, uV1.x = the pull at the very rim.
  // - the bend pulls the backdrop INWARD, as a convex lens does, over the outer 35 % of the bevel with a 1.6
  //   curve, and splits the colours by 0.12 x 0.35 of the pull (their default dispersion); the middle is untouched;
  // - inner shading: a band just inside the rim, a deeper one on the left, a ring at 45 % of the bevel (uInner 0.1);
  // - studio rim light: a ~2 px line that lights the right side (around its middle), the left and a little the
  //   bottom (uRim 0.55), and a warm caustic just inside the bottom edge (uCaustic 0.08).
  // Their dim(k) = pow(k, 1/2.2) is taken as 1 - 0.4545 (1 - k): all factors stay above 0.75.
  "  NV_HP float bev = uV0.w;\n"
  "  float t = clamp(1.0 + d / bev, 0.0, 1.0);\n"
  "  float edge = 1.0 - smoothstep(0.0, 0.35 * bev, -d);\n"
  "  vec3 rgb;\n"
  "  if (edge > 0.002) {\n"
  "    NV_HP vec2 bend = nrm * (-uV1.x * pow(edge, 1.6)) * uUvPx;\n"
  "    rgb = vec3(texture2D(uTex, vAmb + bend * 1.042).r, texture2D(uTex, vAmb + bend).g,\n"
  "               texture2D(uTex, vAmb + bend * 0.958).b);\n"
  "  } else rgb = texture2D(uTex, vAmb).rgb;\n"
  "  rgb *= vd_topo(p) * (1.0 - need);\n"
  "  rgb = mix(rgb, sc.rgb, sc.a * (1.0 - t * uV1.y));\n"
  "  rgb = vd_luz(rgb, p, d, nrm, bev, 0.0);\n"
  "  rgb = mix(rgb, uAro.rgb * (uIris > 0.0 && rimw > 0.001 ? vd_iris(nrm) : vec3(1.0)), rimw);\n"
  "  rgb = mix(rgb, uAroLuz.rgb, litw);\n"
  "  gl_FragColor = vec4(vd_dither(rgb), max(cov, max(rimw, litw)) * uCor.a);\n"
  "}\n",

  // GFX_VITRINE_DIN: the body of GFX_VITRINE (copied: a branch in its program would reserve registers
  // for the worst path, see GFX_HERO_CAM) and, underneath, the gradient of GFX_FUNDO_DIN at the SCREEN
  // height of the fragment (vAmb.y counted from the bottom). The art is blended into the background
  // here, and the pixel comes out opaque: mix(background, art, alpha) is what the GFX_VITRINE blend did
  // over the background already painted.
  "void main(){\n"
  "  float m = bordaR(vUv, uRaio, uAspect);\n"
  "  vec2 uv = vec2(vUv.x - uDesliza, vUv.y);\n"
  "  float dentro = step(0.0, uv.x) * step(uv.x, 1.0);\n"
  "  float ra = uAspect / max(uTexAsp, 0.01);\n"
  "  if (uTexAsp > 0.0) {\n"
  "    if (ra > 1.0) uv.y = uv.y / ra + uPar.x * (1.0 - 1.0 / ra);\n"
  "    else          uv.x = (uv.x - 0.5) * ra + 0.5;\n"
  "  }\n"
  "  vec3 c = texture2D(uTex, clamp(uv, 0.0, 1.0)).rgb;\n"
  "  float ge = smoothstep(0.62, 0.0, vUv.x) * 0.80 * uFoco;\n"
  "  float gb = smoothstep(uCor.r > 0.0 ? uCor.r : 0.38, 1.0, vUv.y) * 0.72 * uFoco;\n"
  "  c *= 1.0 - clamp(ge + gb - ge * gb, 0.0, 1.0);\n"
  "  float d = smoothstep(0.66, 1.0, vUv.y);\n"
  "  float a = clamp(uCor.a * m * dentro * (1.0 - uPar.y * d * d), 0.0, 1.0);\n"
  "  vec3 bg = uDin.rgb * mix(1.0, uDin.a, smoothstep(0.0, 1.0, 1.0 - vAmb.y));\n"
  // Light effects: no dither where the art dominates (a > 0.5). Photo content
  // has its own noise; the band the dither fights lives in the background
  // gradient and the dissolve, which keep it. The regions are large and
  // contiguous, so the branch only diverges along one line.
  "  vec3 o = mix(bg, c, a);\n"
  "  gl_FragColor = (uLeve > 0.5 && a > 0.5) ? vec4(o, 1.0) : nv_dither(o, 1.0);\n"
  "}\n",

  // GFX_HOLOFOTE — see gfx.h. Distances in units of the height (x * uAspect).
  "void main(){\n"
  "  vec2 p = (vUv - uPar) * vec2(uAspect, 1.0);\n"
  "  vec2 q = p / vec2(max(uRaio, 0.001), max(uFoco, 0.001));\n"
  "  float luz = 1.0 - smoothstep(0.5184, 1.6384, dot(q, q));\n"
  // tan(12 degrees), with a soft edge and a source above the viewport.
  "  float meia = (vUv.y + 0.24) * 0.21256;\n"
  "  float dx = abs(vUv.x - uCor.g) * uAspect;\n"
  "  float feixe = (1.0 - smoothstep(meia * 0.65, meia, dx))\n"
  "              * (1.0 - smoothstep(0.0, max(uCor.r, 0.001), vUv.y));\n"
  "  vec2 pool = vec2(dx / max(uCor.b * 1.7, 0.001), (vUv.y - uCor.r - 0.018) / 0.035);\n"
  "  float luzChao = 1.0 - smoothstep(0.0, 1.0, dot(pool, pool));\n"
  "  float l = (uLeve > 0.5 ? 0.0 : 1.0) * uCor.a * max(0.25 * feixe, 0.42 * luzChao);\n"
  // One horizontal neighbour ramp, fused into the existing fullscreen quad.
  "  float posterH = uFoco * 1.25;\n"
  "  float edge = uCor.g - uCor.b / uAspect / 1.1;\n"
  "  float band = step(uCor.r - posterH * 0.83, vUv.y) * step(vUv.y, uCor.r - posterH * 0.17);\n"
  "  float ramp = band * step(vUv.x, edge) * mix(0.80, 0.18, clamp(vUv.x / max(edge, 0.001), 0.0, 1.0));\n"
  "  float d = uCor.a * (1.0 - luz);\n"
  "  d = 1.0 - (1.0 - d) * (1.0 - ramp * uCor.a);\n"
  "  float a = d + l * (1.0 - d);\n"
  "  vec3 c = uAcento * l * (1.0 - d) / max(a, 0.001)\n"
  "         + vec3(0.012, 0.014, 0.022) * d / max(a, 0.001);\n"
  "  gl_FragColor = nv_dither(c, a);\n"
  "}\n",

  "", // GFX_CARD_HERO reuses GFX_CARD in the shader compiler.
  // GFX_PALCO_CHAO: only the floor pool; scissored to its narrow band.
  "void main(){\n"
  "  float dx = abs(vUv.x - uCor.g) * uAspect;\n"
  "  vec2 p = vec2(dx / max(uCor.b * 1.7, 0.001), (vUv.y - uCor.r - 0.018) / 0.035);\n"
  "  float l = (uLeve > 0.5 ? 0.0 : 1.0) * uCor.a * 0.42 * (1.0 - smoothstep(0.0, 1.0, dot(p, p)));\n"
  "  gl_FragColor = nv_dither(uAcento, l);\n"
  "}\n",
  // GFX_PALCO_ARTE — see gfx.h. Cover anchored 30% from the top, like the
  // approved CSS (object-position: center 30%).
  "void main(){\n"
  "  float v = uPar.x, a = uCor.a;\n"
  "  vec2 uv = vUv;\n"
  "  float ra = uAspect / max(uTexAsp, 0.01);\n"
  "  if (ra > 1.0) uv.y = uv.y / ra + 0.3 * (1.0 - 1.0 / ra);\n"
  "  else          uv.x = uv.x * ra + uPar.y * (1.0 - ra);\n"
  "  vec3 c = texture2D(uTex, clamp(uv, 0.0, 1.0)).rgb;\n"
  "  float l = dot(c, vec3(0.299, 0.587, 0.114));\n"
  "  if (v < 0.5) a *= smoothstep(0.0, 0.3, vUv.x) * (1.0 - smoothstep(0.55, 1.0, vUv.y));\n"
  "  else if (v < 1.5) {\n"
  "    c = clamp(mix(vec3(l), c, 1.5), 0.0, 1.0);\n"
  "    a *= 0.75 * (1.0 - smoothstep(0.2, 0.75, length((vUv - vec2(0.5, 0.15)) / vec2(1.2, 0.9))));\n"
  "  } else if (v < 3.5) {\n"
  "    float q = (vUv.x - uFoco * (1.0 - vUv.y)) / (1.0 - uFoco);\n"
  "    a *= smoothstep(0.0, 0.004, q) * (1.0 - smoothstep(0.996, 1.0, q)) * (1.0 - smoothstep(0.5, 1.0, vUv.y));\n"
  "    if (v > 2.5) c = mix(c, vec3(l), 0.6) * 0.55;\n"
  "  } else {\n"
  "    l = clamp((l - 0.5) * 1.15 + 0.5, 0.0, 1.0);\n"
  "    c = mix(vec3(0.05, 0.02, 0.04), uAcento, l) * 0.75;\n"
  "    a *= 1.0 - smoothstep(0.2, 0.58, vUv.y);\n"
  "  }\n"
  "  gl_FragColor = nv_dither(c, a);\n"
  "}\n",
  NV_SHARP_BILINEAR_SHADER,
  // Explicit slots keep independently merged output passes aligned with GfxModo.
  // Decode sRGB, convert primaries for PQ, and anchor SDR white at 203 nits.
  [GFX_HDR_OUTPUT] = "void main(){\n"
  "  vec4 t=texture2D(uTex,vec2(vUv.x,1.0-vUv.y));\n"
  "  vec3 s=clamp(t.rgb/max(t.a,0.00001),0.0,1.0);\n"
  "  vec3 c=mix(s/12.92,pow((s+0.055)/1.055,vec3(2.4)),step(vec3(0.04045),s));\n"
  "  if(abs(uFoco-2.0)>0.1)\n"
  "    c=mat3(0.627404,0.069097,0.016392,0.329283,0.919540,0.088013,0.043313,0.011362,0.895595)*c;\n"
  "  if(uFoco<1.5||uFoco>4.5){\n"
  "    vec3 p=pow(c*0.0203,vec3(0.1593017578125));\n"
  "    c=pow((0.8359375+18.8515625*p)/(1.0+18.6875*p),vec3(78.84375));\n"
  "    if(uFoco>4.5)c=(vec3(64.0)+c*876.0)/1023.0;\n"
  "  }else if(abs(uFoco-3.0)<0.1){\n"
  "    float y=max(dot(c,vec3(0.2627,0.6780,0.0593)),0.000001);\n"
  "    vec3 e=c*pow(0.203,1.0/1.2)*pow(y,1.0/1.2-1.0);\n"
  "    c=mix(sqrt(3.0*e),0.17883277*log(max(12.0*e-0.28466892,vec3(0.000001)))+0.55991073,step(vec3(1.0/12.0),e));\n"
  "  }else c*=203.0/80.0;\n"
  "  gl_FragColor=vec4(c*t.a,t.a);\n"
  "}\n",
  [GFX_COPIA_EASU] = NV_EASU_SHADER,
  [GFX_COPIA_LANCZOS] = NV_LANCZOS_SHADER,
  [GFX_RCAS] = NV_RCAS_SHADER,
  // Casa (2026-12-13): distance to the nearest edges, each fading with a cube (no flat band at the border, no visible
  // end) and joined like "screen", so the corners turn without a seam; three long waves change the depth and the colour along the way.
  [GFX_AURA] = "void main(){\n"
  "#if !defined(GL_ES) || defined(GL_FRAGMENT_PRECISION_HIGH)\n"
  "  highp vec2 u = vUv * 2.0 - 1.0, d;\n"
  "  highp float n, m, w, g;\n"
  "#else\n"
  "  mediump vec2 u = vUv * 2.0 - 1.0, d;\n"
  "  mediump float n, m, w, g;\n"
  "#endif\n"
  "  d = vec2((1.0 - abs(u.x)) * uAspect, 1.0 - abs(u.y));\n"
  "  if (min(d.x, d.y) > 0.92) discard;\n"
  "  n = 0.5 + 0.17 * (sin(u.x * 2.1 + uFoco) + sin(u.y * 2.4 + uPar.x) + sin((u.x - u.y) * 1.5 + uPar.y));\n"
  "  m = 0.5 + 0.25 * (sin((u.x + u.y) * 1.7 - uFoco) + sin(u.x * 1.2 - u.y * 2.0 + uPar.x));\n"
  "  w = mix(0.30, 0.92, n);\n"
  "  d = max(1.0 - d / w, 0.0);\n"
  "  d = d * d * d;\n"
  "  g = d.x + d.y - d.x * d.y;\n"
  "  vec3 c = mix(vec3(0.46, 0.03, 0.09), vec3(0.90, 0.07, 0.08), smoothstep(0.1, 0.6, m));\n"
  "  c = mix(c, vec3(1.0, 0.46, 0.30), smoothstep(0.55, 1.0, m) * 0.75);\n"
  "  gl_FragColor = nv_dither(c, uCor.a * g * (0.50 + 0.50 * n));\n"
  "}\n",
  // Casa (2026-12-12): distance to r(angle), divided by the slope so the thickness stays even.
  [GFX_PLASMA] = "void main(){\n"
  "#if !defined(GL_ES) || defined(GL_FRAGMENT_PRECISION_HIGH)\n"
  "  highp vec2 p = (vUv - 0.5) * 200.0;\n"
  "  highp float c = length(p), a, r, s, d, w, m;\n"
  "#else\n"
  "  mediump vec2 p = (vUv - 0.5) * 200.0;\n"
  "  mediump float c = length(p), a, r, s, d, w, m;\n"
  "#endif\n"
  "  if (c < 4.0 || c > 100.0) discard;\n"
  "  a = atan(p.y, p.x);\n"
  "  r = uRaio + 9.0 * sin(3.0 * a + uPar.x) + 5.0 * sin(2.0 * a + uPar.y);\n"
  "  s = (27.0 * cos(3.0 * a + uPar.x) + 10.0 * cos(2.0 * a + uPar.y)) / max(c, 20.0);\n"
  "  d = abs(c - r);\n"
  "  if (uCor.r + uCor.g + uCor.b < 0.01) { m = clamp(1.0 - d / 30.0, 0.0, 1.0); m *= m; }\n"
  "  else { d /= sqrt(1.0 + s * s); w = 3.9 + 1.9 * sin(a + uFoco); m = 1.0 - smoothstep(w - 0.8, w + 0.8, d); }\n"
  "  gl_FragColor = nv_dither(uCor.rgb, uCor.a * m);\n"
  "}\n",
};

// Each body declares what it uses; assembling only what is needed keeps the shader lean.
static const struct { int sdf, cover; } PRECISA[GFX_NMODOS] = {
  {1,1}, {1,0}, {1,0}, {0,1}, {1,0}, {0,0}, {0,0}, {0,0}, {0,0}, {0,0}, {0,0},
  {0,1}, {0,1},
  {1,0},   /* GFX_ANEL */
  {0,0},   /* GFX_OLHO    : own SDF, not the rectangle one */
  {0,0},   /* GFX_FONTES  — idem */
  {0,0},   /* GFX_MARCA   : only the texture alpha: no SDF, no cover */
  {0,0},   /* GFX_VEU_BAIXO — degrade vertical puro */
  {0,0},   /* GFX_SOCIAL */
  {0,1},   /* GFX_AVATAR */
  {0,0},   /* GFX_RETRATO */
  {0,0},   /* GFX_DISCO */
  {0,0},   /* GFX_EDITORIAL */
  {1,0},   /* GFX_VEU_CARD : needs the SDF: the veil follows the corners of the card */
  {1,0},   /* GFX_BRILHO_TOPO : same, and for the same reason */
  {1,0},   /* GFX_ARTE : SDF for the corners; without cover, the art is not cropped */
  {1,0},   /* GFX_LUZ : SDF for the corners of the panel */
  {0,0},   /* GFX_SINO — glifo vetorial, sem textura nem SDF de retangulo */
  {1,0}    /* GFX_ESQUELETO : SDF for the corners of the card */,
  {0,0},   /* GFX_LINHA : distance to the segment, no rectangle SDF */
  {0,0},   /* GFX_CEU — procedural, sem textura */
  {1,0},   /* GFX_COR_GRAD — SDF do GFX_COR */
  {1,0},   /* GFX_ANEL_GRAD — SDF do GFX_ANEL */
  {0,0},   /* GFX_AMBIENTE — procedural, tela cheia */
  {1,0},   /* GFX_VITRINE — SDF para os cantos; o cover e proprio (ancoragem) */
  {0,0},   /* GFX_FUNDO_DIN : procedural, color only, full screen */
  {0,0},   /* GFX_COPIA : only the texture read */
  {0,1},   /* GFX_HERO_CAM */
  {0,1},   /* GFX_HERO_CHEIO_CAM */
  {1,0},   /* GFX_JANELA : SDF of the opening; the cover is the one of the screen frame */
  {0,0},   /* GFX_VEU_CSS — degrade puro, sem SDF */
  {1,0},   /* GFX_MINI : SDF of the corners; the texture is an FBO */
  {1,0},   /* GFX_TEXTURA — SDF dos cantos; o recorte vem pronto em uJan */
  {1,0},   /* GFX_VIDRO : own SDF in pixels; the {1,..} only enables the 1 px margin of the quad */
  {1,0},   /* GFX_VITRINE_DIN — o do GFX_VITRINE */
  {0,0},   /* GFX_HOLOFOTE — procedural, tela cheia */
  {1,1},   /* GFX_CARD_HERO — same artwork, compiled with the reading tint */
  {0,0},   /* GFX_PALCO_CHAO — procedural floor pool */
  {0,0},   /* GFX_PALCO_ARTE — own anchored cover */
  {0,0},   /* GFX_COPIA_NITIDA */
  {0,0}, {0,0}, {0,0},   /* GFX_COPIA_EASU, GFX_COPIA_LANCZOS, GFX_RCAS */
  {0,0},   /* GFX_HDR_OUTPUT */
  {0,0},   /* GFX_PLASMA */
  {0,0}    /* GFX_AURA */
};

static GLuint compila(GLenum tipo, const char *src) {
  GLuint s = glCreateShader(tipo);
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) { char log[700]; glGetShaderInfoLog(s, 700, NULL, log); printf("gfx shader: %s\n", log); }
  return s;
}

// Builds the program of one mode. Almost all of them are created in gfx_iniciar; the glass (the
// heaviest fragment shader) only on its first drawing, because on a Mali-G52 without cache the link of
// all of them together held the black screen for 12 s, and whoever turned the glass off (the default)
// never draws it.
static GLuint vsProg;
static int progMontar(int m) {
  GLuint vs = vsProg;
  char fonte[12000];   // cabeca + sdf/cover + corpo; o maior (camadas) passa de 6000
  snprintf(fonte, sizeof fonte, "%s%s%s%s%s",
           FS_CABECA, m == GFX_CARD_HERO ? "#define HERO_CARD\n" : "",
           PRECISA[m].sdf ? FS_SDF : "", PRECISA[m].cover ? FS_COVER : "",
           FS_CORPO[m == GFX_CARD_HERO ? GFX_CARD : m]);
  GLuint p = glCreateProgram();
  glAttachShader(p, vs);
  glAttachShader(p, compila(GL_FRAGMENT_SHADER, fonte));
  glBindAttribLocation(p, 0, "aPos");
  glLinkProgram(p);
  GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok) { char log[700]; glGetProgramInfoLog(p, 700, NULL, log);
             printf("gfx link modo %d: %s\n", m, log); return 0; }
  progs[m].prog = p;
  progs[m].rect = glGetUniformLocation(p, "uRect");
  progs[m].tela = glGetUniformLocation(p, "uTela");
  progs[m].tex  = glGetUniformLocation(p, "uTex");
  progs[m].foco = glGetUniformLocation(p, "uFoco");
  progs[m].reflexo = glGetUniformLocation(p, "uReflexo");
  progs[m].par  = glGetUniformLocation(p, "uPar");
  progs[m].raio = glGetUniformLocation(p, "uRaio");
  progs[m].peso = glGetUniformLocation(p, "uPeso");
  progs[m].cor  = glGetUniformLocation(p, "uCor");
  progs[m].asp  = glGetUniformLocation(p, "uAspect");
  progs[m].texAsp = glGetUniformLocation(p, "uTexAsp");
  progs[m].forcarCover = glGetUniformLocation(p, "uForceCover");
  progs[m].veuTela = glGetUniformLocation(p, "uVeuTela");
  progs[m].heroiVeu = glGetUniformLocation(p, "uHeroiVeu");
  progs[m].borda  = glGetUniformLocation(p, "uBorda");
  progs[m].varre  = glGetUniformLocation(p, "uVarre");
  progs[m].veu    = glGetUniformLocation(p, "uVeu");
  progs[m].desl   = glGetUniformLocation(p, "uDesliza");
  progs[m].fundo  = glGetUniformLocation(p, "uFundo");
  progs[m].acento = glGetUniformLocation(p, "uAcento");
  progs[m].grad0  = glGetUniformLocation(p, "uGrad0");
  progs[m].grad1  = glGetUniformLocation(p, "uGrad1");
  progs[m].grad2  = glGetUniformLocation(p, "uGrad2");
  progs[m].tempo  = glGetUniformLocation(p, "uTempo");
  progs[m].reg0   = glGetUniformLocation(p, "uReg0");
  progs[m].reg1   = glGetUniformLocation(p, "uReg1");
  progs[m].reg2   = glGetUniformLocation(p, "uReg2");
  progs[m].reg3   = glGetUniformLocation(p, "uReg3");
  progs[m].vaza   = glGetUniformLocation(p, "uVaza");
  progs[m].amb    = glGetUniformLocation(p, "uAmb");
  progs[m].ambOn  = glGetUniformLocation(p, "uAmbOn");
  progs[m].texB   = glGetUniformLocation(p, "uTexB");
  progs[m].texAspB = glGetUniformLocation(p, "uTexAspB");
  progs[m].alfaB  = glGetUniformLocation(p, "uAlfaB");
  progs[m].alt    = glGetUniformLocation(p, "uAlt");
  progs[m].margem = glGetUniformLocation(p, "uMargem");
  progs[m].dither = glGetUniformLocation(p, "uDither");
  progs[m].leve   = glGetUniformLocation(p, "uLeve");
  progs[m].jan    = glGetUniformLocation(p, "uJan");
  progs[m].sub    = glGetUniformLocation(p, "uSub");
  progs[m].giro   = glGetUniformLocation(p, "uGiro");
  progs[m].din    = glGetUniformLocation(p, "uDin");
  for (int v = 0; v < VID_NU; v++) progs[m].vid[v] = glGetUniformLocation(p, VID_NOMES[v]);
  progs[m].altAtual = -1.0f;
  progs[m].telaAtual[0] = NV_TELA_W; progs[m].telaAtual[1] = NV_TELA_H;
  progs[m].margemAtual = 0.0f;   // o default de um uniform recem-linkado e 0
  progs[m].leveAtual = 0.0f;
  progs[m].ditherAtual = -1.0f;
  glUseProgram(p);
  glUniform2f(progs[m].tela, NV_TELA_W, NV_TELA_H);
  // The default of a freshly linked uniform is 0: the piece has to be born whole.
  if (progs[m].sub >= 0) glUniform4f(progs[m].sub, 0.0f, 0.0f, 1.0f, 1.0f);
  progs[m].subAtual[0] = progs[m].subAtual[1] = 0.0f;
  progs[m].subAtual[2] = progs[m].subAtual[3] = 1.0f;
  if (progs[m].giro >= 0) glUniform4f(progs[m].giro, 1.0f, 0.0f, 0.0f, 0.0f);
  progs[m].giroAtual[0] = 1.0f;
  progs[m].giroAtual[1] = progs[m].giroAtual[2] = progs[m].giroAtual[3] = 0.0f;
  glUniform1i(progs[m].tex, 0);
  if (progs[m].amb >= 0) glUniform1i(progs[m].amb, 1);
  if (progs[m].texB >= 0) glUniform1i(progs[m].texB, 2);
  if (progs[m].vid[VID_RUIDO] >= 0) glUniform1i(progs[m].vid[VID_RUIDO], 3);
  return 1;
}

int gfx_iniciar(void) {
  vsProg = compila(GL_VERTEX_SHADER, VS);
  // Captures (tests/*_shot): NUVIO_TAMANHO_UI=1.2 turns on the "Tamanho da interface" without going
  // through Settings. In the app, ajustes.c is what sets it.
  { const char *t = getenv("NUVIO_TAMANHO_UI"); if (t && *t) { gfx_escala_ui_definir((float)atof(t)); escUiFixa = 1; } }
  for (int m = 0; m < GFX_NMODOS; m++) {
    if (m == GFX_VIDRO || m >= GFX_COPIA_EASU) continue;   // sob demanda   // sob demanda: progMontar em gfx_rect
    if (m == GFX_VIDRO || m >= GFX_COPIA_EASU) continue;   // sob demanda: progMontar em gfx_rect
    if (!progMontar(m)) return 0;
  }
  glUseProgram(progs[GFX_CARD].prog);
  progAtual = GFX_CARD;

  // The quad goes in a BUFFER, not in a pointer to process memory.
  //
  // GLES2 and desktop GL accept a client-side array in glVertexAttribPointer, and that is why this
  // worked on the LG TV and on the Mac during the whole project. WebGL does NOT accept it: the Tizen
  // target runs inside Chromium, which refuses every drawing with "INVALID_OPERATION: drawArrays: no
  // buffer is bound to enabled attribute" as a WARNING, without stopping anything. The app came up,
  // measured the frame, wrote telemetry, and the screen stayed BLACK. It was the first defect of the port.
  //
  // The buffer is single and stays bound forever: every drawing of the app is this same quad of 4
  // vertices, deformed by the uRect uniform in the vertex shader. No other point of the code binds
  // GL_ARRAY_BUFFER, so there is nothing to restore per frame.
  {
    static const GLfloat quad[] = { 0,0, 1,0, 0,1, 1,1 };
    GLuint vbo = 0;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, (const void *)0);
  }
  gfxBlend(1);
  // SEPARATE blend for color and alpha, and the GL_ONE of the alpha is not a detail.
  //
  // With GL_SRC_ALPHA on both channels, each translucent drawing computes dst.a = a*a + dst.a*(1-a),
  // that is, it PUNCHES A HOLE in its own surface. A 40% veil drops the destination alpha from 1.0 to
  // 0.76. On the TV the compositor blends the window with what is behind it using that alpha, so the
  // hole shows up as a dark stain; in a capture by glReadPixels it is invisible, because the capture
  // reads the color and not the composition. This holds for ALL the veils and fades of the app, not
  // only for the video screen.
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  return 1;
}

static GfxMini warmAlvo;
static void desfEncerrar(void);
static void iconesEncerrar(void);
static void vidLiberar(void);
void gfx_encerrar(void) {
  gfx_mini_liberar(&warmAlvo);
  iconesEncerrar();
  desfEncerrar();
  vidLiberar();
  for (int m = 0; m < GFX_NMODOS; m++)
    if (progs[m].prog) { glDeleteProgram(progs[m].prog); progs[m].prog = 0; }
  progAtual = -1;
}

// Last texture seen in the bind. The driver even ignores a rebind of the same name, but only after
// paying the entry cost in the call, and in a frame full of text the SAME glyph texture is drawn
// several times in a row.
static GLuint texAtual = 0;

// Call it when a texture is destroyed (the name can be reused by glGenTextures) or when someone called
// glBindTexture from outside gfx_rect (art upload, glyph raster): in both cases the cache would lie.
// tex = 0 means "forget everything": that is what the uploads use.
static void desfEsquecerFonte(GLuint tex);
static void vidroEsquecerFonte(GLuint tex);
void gfx_tex_esquecer(GLuint tex) {
  if (tex == 0 || texAtual == tex) texAtual = 0;
  // Art texture about to be destroyed: its blurred copy is no longer valid, because the name can come
  // back from glGenTextures with ANOTHER image.
  if (tex) desfEsquecerFonte(tex);
  // The name comes back from glGenTextures with another image and the same hash: the saved backdrop of
  // the glass is no longer valid. (tex = 0 is the outside bind, every frame on the internal target of
  // gpunivel: it does not change content.)
  if (tex) vidroEsquecerFonte(tex);
}

int    gfx_n_rect = 0, gfx_n_prog = 0, gfx_n_bind = 0, gfx_n_outros = 0;
int    gfx_furo_reto = 0, gfx_barras_rect = 0, gfx_barras_outros = 0;   // Casa (2026-12-17): see gfx.h
GfxRect gfx_furo_ret;
double gfx_ms_rect = 0.0, gfx_ms_outros = 0.0;
// SUBMITTED FILL in the frame, on full screens (1920x1080 = 1.0). On this Mali the cost is in the
// fragments, not in the calls: the note at the top of this file says that TWO full-screen layers dropped
// the frame to ~40fps. Without counting the area, "how many full-screen layers this screen has" is a
// guess; with the counter it is a per-frame measurement.
double gfx_fill = 0.0;
double gfx_fill_vis = 0.0;
double gfx_fill_gpu = 0.0, gfx_fill_gpu_mist = 0.0;
double gfx_fill_gpu_ult = 0.0, gfx_fill_gpu_mist_ult = 0.0;
unsigned long long gfx_modos_desligados = 0;
#ifdef NV_SHOT_HOOKS
unsigned gfx_shot_sombras = 0;  // sheet-sized GFX_SOMBRA draws, for tests
#endif
int    gfx_n_cheio = 0;   // draws that cover >= 50% of the screen
// Only in the measurement (tests/fluidez_perf.c, -DNV_FLUIDEZ_PERF): how many of these were drawn WITH
// blending, which is the screen read that the Mali pays extra for.
int    gfx_n_cheio_mistura = 0;
double gfx_fill_modo[GFX_NMODOS];
int gfx_rastro_grandes;
double gfx_fill_modo_ult[GFX_NMODOS];   // the one from the previous frame (the log reads this)
static int efeitosLeves = 0;
// Inside the BAKED light of a background (gfx_luz_canal) the GFX_LUZ still count even with light
// effects: the baked light is painted once per color, not per frame. Without this, the Frost of every
// TV at level 1 (TCL, Samsung Q80A: "[cor] fundo frost lido:
// esperado 61,60,59 ... tela 20,21,25") came out only with the base, almost black.
static int assandoCanal = 0;
void gfx_definir_efeitos_leves(int leves) { efeitosLeves = leves ? 1 : 0; }
int  gfx_efeitos_leves(void) { return efeitosLeves; }
int gfx_veu_card_por(float fracao, float alfa) {
  int i;
  if (fracao <= 0.0f || alfa <= 0.001f) return 0;
  if (fracao > 1.0f) fracao = 1.0f;
  for (i = 0; i < 4; i += 2)
    if (gfx_veu_card_atual[i + 1] <= 0.0f) {
      gfx_veu_card_atual[i] = fracao; gfx_veu_card_atual[i + 1] = alfa; return 1; }
  return 0;
}
void gfx_veu_card_limpar(void) {
  memset(gfx_veu_card_atual, 0, sizeof gfx_veu_card_atual);
  gfx_veu_na_arte = 0;
}
void gfx_veu_base(GfxRect card, float raio, float fracao, float alfa) {
  GfxRect v;
  if (fracao <= 0.0f || alfa <= 0.001f) return;
  if (fracao > 1.0f) fracao = 1.0f;
  // It already went along with the art (gfx_veu_na_arte): only the veil that IS in the list comes out;
  // an unplanned request is still drawn as before.
  if (gfx_veu_na_arte) {
    int i;
    for (i = 0; i < 4; i += 2)
      if (gfx_veu_card_atual[i + 1] > 0.0f &&
          fabsf(gfx_veu_card_atual[i] - fracao) < 1e-4f &&
          fabsf(gfx_veu_card_atual[i + 1] - alfa) < 1e-4f) return;
  }
  v = (GfxRect){ card.x, card.y + card.h * (1.0f - fracao), card.w, card.h * fracao };
  // GFX_BRILHO_TOPO with uPar.y > 0: full from the BASE up to 42% and zero at the top of the rectangle.
  // The radius becomes a fraction of THIS rectangle's height (the shader measures by the height),
  // otherwise the corner of the veil closes more than the one of the card.
  gfx_rect(v, 0, GFX_BRILHO_TOPO, 0, 1.0f, 0.42f, raio / fracao,
           0.02f, 0.02f, 0.03f, alfa);
}
// TOP HIGHLIGHT ONLY IN THE BAND THAT THE RAMP COVERS. GFX_BRILHO_TOPO was requested with the WHOLE
// card rectangle and the ramp was cut inside (uPar.x): below it the fragment came out with alpha 0,
// and yet it was still executed and blended, over ~90% of the card area. MEASURED on the C9
// (30/09/2026, Moderna, immersive): 0.76 screen of GFX_BRILHO_TOPO per frame, and without it the home
// went from 44 to 60 fps.
//
// Here the rectangle is the band of the ramp PLUS the corner radius: the bottom corners of the
// sub-rectangle fall where the ramp is already zero, so the rounded SDF there erases nothing, and the
// top corners are those of the card (same radius in pixels, same edge). The pixel is the same; the
// submitted area drops to `alcance` + radius.
void gfx_brilho_topo(GfxRect r, float raio, float alcance,
                     float cr, float cg, float cb, float ca) {
  float rpx, h2;
  GfxRect f;
  if (r.w <= 0.0f || r.h <= 0.0f || ca <= 0.001f || alcance <= 0.0f) return;
  if (alcance > 1.0f) alcance = 1.0f;
  rpx = raio * r.h;   // o shader mede o raio pela ALTURA (ver sdf em FS_SDF)
  if (rpx < 0.0f) rpx = 0.0f;
  h2 = r.h * alcance + rpx + 1.0f;
  if (h2 >= r.h) { gfx_rect(r, 0, GFX_BRILHO_TOPO, 0, alcance, 0, raio, cr, cg, cb, ca); return; }
  f = (GfxRect){ r.x, r.y, r.w, h2 };
  // The same radius in pixels, now as a fraction of THIS rectangle's height.
  gfx_rect(f, 0, GFX_BRILHO_TOPO, 0, r.h * alcance / h2, 0, rpx / h2, cr, cg, cb, ca);
}
// THE FULL-SCREEN ART OF THE SETTINGS WITH THE VEIL IN THE SAME PASS. Returns 0 (and draws nothing)
// when it is not possible to guarantee the same pixel from both passes: separate art and veil, the usual
// path: non-opaque texture, alpha < 1, group opacity, corner, slide. `base` = alpha of the veil in the
// middle; `aEsq` and `aDir` = what the gradient adds at the edges (as in gfx_veu_css_base).
int gfx_arte_veu(GfxRect r, GLuint tex, float base, float aEsq, float aDir, float a) {
  if (!tex || !gfx_arte_opaca_atual || gfx_opacidade_grupo < 0.999f || a < 0.999f ||
      gfx_desliza_atual != 0.0f || snapAtivo || base <= 0.002f || base >= 1.0f) return 0;
  if (!(r.x <= 0.0f && r.y <= 0.0f && r.x + r.w >= NV_TELA_W && r.y + r.h >= NV_TELA_H)) return 0;
  if (progs[GFX_ARTE].foco < 0 || progs[GFX_ARTE].par < 0) return 0;
  gfx_rect(r, tex, GFX_ARTE, base, aEsq, aDir, 0.0f, 1, 1, 1, 1.0f);
  return 1;
}
void gfx_veu_css(GfxRect r, int borda, float curva, float fim, float a) {
  if (r.w <= 0.0f || r.h <= 0.0f || a <= 0.002f) return;
  gfx_rect(r, 0, GFX_VEU_CSS, curva, (float)borda, fim > 0.0f ? fim : 1.0f, 0.0f, 0, 0, 0, a);
}
// The veil with a flat black of alpha `base` underneath, in the same pass: what was gfx_cor(r, 0, 0,0,0,
// base) + gfx_veu_css(...) becomes a single layer. The group opacity goes into the flat part here (in
// the gradient it goes in through uCor).
void gfx_veu_css_base(GfxRect r, int borda, float curva, float fim, float a, float base) {
  float b = base * gfx_opacidade_grupo;
  if (r.w <= 0.0f || r.h <= 0.0f || (a <= 0.002f && b <= 0.002f)) return;
  if (b > 1.0f) b = 1.0f;
  if (b < 0.0f) b = 0.0f;
  gfx_rect(r, 0, GFX_VEU_CSS, curva, (float)borda, fim > 0.0f ? fim : 1.0f, b, 0, 0, 0, a);
}
static int efeitosMinimos = 0;
void gfx_definir_efeitos_minimos(int m) { efeitosMinimos = m ? 1 : 0; }
int  gfx_efeitos_minimos(void) { return efeitosMinimos; }
static double gfxFreqMs = 0.0;
static int desfGeradosQuadro = 0;   // ver gfx_desfocado
// Estado da luz ambiente (ver a nota "A LUZ AMBIENTE PENDENTE", em gfx_rect).
static GLuint ambTex;          // the one that is READ in this frame (ambTexPar[ambLado])
#define AMB_N 4
static GLuint ambTexPar[AMB_N], ambFboPar[AMB_N];
static int ambLado;
int gfx_n_assados;
static float ambChave[20];
static int ambPendente, ambIntacta;
// THE INTACT SOURCE: the texture that IS the screen now (ambIntacta = 1), read by the uAmb of the art
// modes. The immersive light (ambTex) or a full-screen background deferred by gfx_luz_canal_adiar (the
// baked Frost). 0 = none.
static GLuint ambFonte;
// What gfx_ambiente_descarregar paints: the texture, and it goes through nv_dither.
static GLuint ambPendTex;
static int ambPendPont;
// THE DEFERRED DYNAMIC BACKGROUND (gfx_fundo_din_desenhar): top color and fall.
static int dinPendente;
// DYNAMIC BACKGROUND DEFERRED TO THE END OF THE FRAME, UNDERNEATH WHAT WAS ALREADY DRAWN (Android). The
// screen is cleared transparent (alpha 0); every drawing blends with SRC_ALPHA/ONE_MINUS_SRC_ALPHA and
// the destination alpha becomes the COVERAGE of what is already painted (premultiplied, because the
// background was black with alpha 0). At the end, the gradient enters with (ONE_MINUS_DST_ALPHA, ONE):
// the same pixel as the painter's order, only now it is painted AFTER the cards, and every opaque poster
// left a mark in the depth buffer (gfx_mascara_opaca), so the background fragment under it is discarded
// before it is shaded. MEASURED on the TCL Smart TV Pro (Mali-G52, GPU timer): the full-screen gradient
// cost 6.4 ms per frame and ~70% of it was hidden under the rows. Any read of the screen or video hole
// calls dinDescarregar first, which resolves the background at that point (correct at any moment).
// Outside Android (no way to measure it) the old path stays.
static int dinAdiado, dinAdiadoOk = -1;
// The OPAQUE rectangles painted in this frame (gfx_mascara_opaca): the deferred background is only
// painted on THEIR COMPLEMENT. No depth buffer: MEASURED on the TCL (06/10), marking the posters in depth
// cost more fragments than it saved, because on this GPU the cost is per invoked fragment, not per byte
// written, and the CPU clipping invokes none.
#define DIN_NOP 160
static GfxRect dinOp[DIN_NOP];
static int dinNOp;
static void dinResolverAdiado(void);
static float dinPend[4];
static void dinDescarregar(void);
static void dinPintar(float y0);
static int foscoBloq; // this frame has live video underneath (gfx_vidro_fosco_bloquear)
unsigned gfx_quadro_n;
// THE GLASS BACKDROP (gfx_vidro): a blurred snapshot at half resolution, split by the surfaces of the
// frame and reused between frames while what was painted before each glass does not change. vidroHash
// summarizes EVERY drawing of the frame up to here (vidroDesenho, called by gfx_rect and by the holes).
// Regions in screen layout (x0, y0, x1, y1).
#define VID_N 16
#define VID_NFUROS 4
static int vidroNVidros, vidroNFuros;
static unsigned vidroHash;
// One shared full-screen backdrop per frame for every glass, every target,
// reused while nothing under the glasses changes. The old per-region path
// (Android until 2.0.5) cost the TCL home 4 copies + 20 blur passes per
// animated frame (tests/vidro_c9.sh, android tier).
// Capture slots: a frame whose glasses need several captures (a draw between
// them reaches the next one's read region, e.g. detail cards under a section
// title) keeps each in its own half-res target, so a static frame reuses all
// of them. Slot k is vidSlot[k], quarter res like vidFundo.
#define VID_NSLOTS 8
static unsigned vidroSlotHash[VID_NSLOTS];
static int vidroSlotValido[VID_NSLOTS], vidroSlot, vidroRecapturou;
// Conservative texture dependencies: collisions only cause extra captures.
// Retiring a foreground label must not invalidate an unrelated backdrop.
#define VID_DEP_WORDS 32
static unsigned vidroDep[VID_DEP_WORDS], fundoDep[VID_DEP_WORDS], vidroSlotDep[VID_NSLOTS][VID_DEP_WORDS];
static void vidroDepAnotar(GLuint tex) {
  if (tex) vidroDep[(tex / 32) % VID_DEP_WORDS] |= 1u << (tex % 32);
}
static float vidroLeAnt[4], vidroLeCur[4];   // union of what the glasses read, last/this frame
// The same as up to VID_NREG boxes, merged where they overlap: what the backdrop
// capture copies and blurs (vidroFundoFechar).
#define VID_NREG 4
static float vidroRegAnt[VID_NREG][4], vidroRegCur[VID_NREG][4];
static int vidroNRegAnt, vidroNRegCur;
static float vidroDesde[4];   // box of what was painted on the screen since the last capture
static float vidroVidros[VID_N][4], vidroFuros[VID_NFUROS][4];
int gfx_vidro_capturas, gfx_vidro_passadas;
int gfx_vidro_camada;
int gfx_vidro_liso;
double gfx_vidro_fill, gfx_vidro_copia;
// BACKDROP-ONLY SOURCE (docs/fosco-nova.md): the glasses read a blurred copy
// of the backdrop layer alone (art, light, veils: every draw before the
// frame's first content draw), captured when that layer changes. Rows
// scrolling and focus moving under the glass no longer recapture. Off
// (-DNV_VIDRO_SO_FUNDO=0) = the old capture of everything under each glass.
#ifndef NV_VIDRO_SO_FUNDO
#define NV_VIDRO_SO_FUNDO 1
#endif
int gfx_vidro_so_fundo = NV_VIDRO_SO_FUNDO;
// fundoFim: 0 layer still open, 1 closed and vidFundo holds it, 2 closed
// without it (old path). fundoDepois: a full-screen draw (modal veil) came
// after the layer, so the glasses need the old path to see it.
static int fundoFim, fundoDepois, fundoValido;
static unsigned fundoHash;
// A backdrop crossfading under moving glass (detail page title <-> episodes,
// #205): every frame changed the hash and recaptured + reblurred it, a copy
// that flushes the tiles on Mali (C9/TCL lag both ways). While the caller sets
// a step key, one full-screen capture serves every frame of the same step; the
// exact hash path resumes once the key is cleared (-1, every frame).
static int fundoPasso = -1, fundoPassoCap = -1;
void gfx_vidro_fundo_passo(int passo) { fundoPasso = passo; }
static void vidroFundoFechar(void);
static int vidroFundoModo(GfxRect r, GfxModo m) {
  static const unsigned long long FUNDO =
    1ull << GFX_HERO | 1ull << GFX_FUNDO | 1ull << GFX_VEU_TOPO | 1ull << GFX_SNAP | 1ull << GFX_DETALHE |
    1ull << GFX_HERO_CHEIO | 1ull << GFX_VEU_BAIXO | 1ull << GFX_SOCIAL | 1ull << GFX_EDITORIAL |
    1ull << GFX_BRILHO_TOPO | 1ull << GFX_LUZ | 1ull << GFX_CEU | 1ull << GFX_AMBIENTE | 1ull << GFX_VITRINE |
    1ull << GFX_FUNDO_DIN | 1ull << GFX_HERO_CAM | 1ull << GFX_HERO_CHEIO_CAM | 1ull << GFX_VEU_CSS |
    1ull << GFX_VITRINE_DIN | 1ull << GFX_PALCO_ARTE;
  return ((FUNDO >> (unsigned)m) & 1ull) ||
         (m != GFX_VIDRO && r.x <= 0.0f && r.y <= 0.0f && r.x + r.w >= NV_TELA_W && r.y + r.h >= NV_TELA_H);
}
static void vidroSoma(const void *p, size_t n) {
  const unsigned char *b = p;
  while (n--) vidroHash = (vidroHash ^ *b++) * 16777619u;
}
static void vidroUne(float a[4], float x0, float y0, float x1, float y1) {
  if (a[2] <= a[0]) { a[0] = x0; a[1] = y0; a[2] = x1; a[3] = y1; return; }
  if (x0 < a[0]) a[0] = x0;
  if (y0 < a[1]) a[1] = y0;
  if (x1 > a[2]) a[2] = x1;
  if (y1 > a[3]) a[3] = y1;
}
static int vidroCruza(const float a[4], const float b[4]) {
  return a[2] > a[0] && b[2] > b[0] && a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3];
}
static int vidroContem(const float a[4], const float b[4]) {
  return a[2] > a[0] && a[0] <= b[0] && a[1] <= b[1] && a[2] >= b[2] && a[3] >= b[3];
}
static void vidroRegUne(float r[][4], int *n, const float b[4]) {
  float u[4];
  int i;
  memcpy(u, b, sizeof u);
  for (i = 0; i < *n; i++)
    if (vidroCruza(r[i], u)) {
      vidroUne(u, r[i][0], r[i][1], r[i][2], r[i][3]);
      memcpy(r[i], r[--*n], sizeof u); i = -1;
    }
  if (*n == VID_NREG) { vidroUne(r[*n - 1], u[0], u[1], u[2], u[3]); return; }
  memcpy(r[(*n)++], u, sizeof u);
}
static int vidroRegContem(const float r[][4], int n, const float b[4]) {
  int i;
  for (i = 0; i < n; i++) if (vidroContem(r[i], b)) return 1;
  return 0;
}
#ifdef NV_SHOT_HOOKS
// tests/dina_pisca_shot.c: the copy of the backdrop has to happen with the deferred Dynamic background
// ALREADY resolved on the screen (dinAdiado = 0). 1 = read the transparent framebuffer of the clear: the
// band that flickered on the Apple TV+frost.
int gfx_vidro_copia_com_din_adiado;
#endif
static int vidroDentro(GfxRect r) {
  float b[4] = { r.x, r.y, r.x + r.w, r.y + r.h };
  int i;
  for (i = 0; i < vidroNVidros; i++) if (vidroContem(vidroVidros[i], b)) return 1;
  return 0;
}
// Content that changes without going through the hash (texture re-sent in place, texture name reused):
// no glass reuses the old capture.
void gfx_vidro_sujar(void) { memset(vidroSlotValido, 0, sizeof vidroSlotValido); fundoValido = 0; }
static void vidroEsquecerFonte(GLuint tex) {
  unsigned word = (tex / 32) % VID_DEP_WORDS, bit = 1u << (tex % 32);
  if (fundoDep[word] & bit) fundoValido = 0;
  for (int i = 0; i < VID_NSLOTS; i++)
    if (vidroSlotDep[i][word] & bit) vidroSlotValido[i] = 0;
}
// Every drawing of the frame, already in screen layout (r after GFX_TR_RECT and the scale): it enters the
// hash, and whatever falls on the screen enters the vidroDesde box.
static void vidroDesenho(GfxRect r, GLuint tex, GfxModo modo, float foco, float parx, float pary,
                         float raio, float cr, float cg, float cb, float ca) {
  const Programa *P = &progs[modo];
  float v[24] = { r.x, r.y, r.w, r.h, foco, parx, pary, raio, cr, cg, cb, ca, gfx_opacidade_grupo,
                  subAtual[0], subAtual[1], subAtual[2], subAtual[3], gfx_tex_aspect_atual,
                  gfx_desliza_atual, gfx_varre_atual, gfx_borda_foco_atual, nv_ambiente_forca,
                  gfx_card_forcar_cover_atual, gfx_card_veu_tela_atual };
  int e[9] = { (int)modo, (int)tex, recorteAtivo, blendLigado, giroOn, miniAtiva, snapAtivo,
               efeitosLeves, telaW };
  int conta = 1;
  // Only what can reach the pixels the glasses read decides reuse. Unsettled
  // easing drifts below 1/256 forever (detail veil, logo, island shadow), a
  // draw wholly off the screen paints nothing, a draw outside what last
  // frame's glasses read changes no blurred pixel (the player's progress bar
  // under a clock island in the letterbox band of 2.39:1 video), and the
  // Explore sky's clock rides in `foco`: hashed raw, each made every frame
  // "changed" and recaptured the backdrop at 60 fps.
  if (!snapAtivo && !miniAtiva && !giroOn && telaW == telaRealW && telaH == telaRealH) {
    float b[4] = { r.x, r.y, r.x + r.w, r.y + r.h };
    if (r.x >= NV_TELA_W || r.y >= NV_TELA_H || r.x + r.w <= 0.0f || r.y + r.h <= 0.0f) return;
    conta = vidroCruza(vidroLeAnt, b);
    // The first content draw closes the backdrop layer: vidroHash is its hash.
    // Every backdrop draw enters it, wherever it lands: the copy is then
    // valid for a glass anywhere on the screen (the focus glass moving).
    if (gfx_vidro_so_fundo && modo != GFX_SOMBRA) {
      if (!fundoFim && !vidroFundoModo(r, modo)) vidroFundoFechar();
      else if (fundoFim && modo != GFX_VIDRO && r.x <= 0.0f && r.y <= 0.0f &&
               r.x + r.w >= NV_TELA_W && r.y + r.h >= NV_TELA_H) fundoDepois = 1;
      if (!fundoFim) conta = 1;
    }
  }
  {
    int i;
    if (modo == GFX_CEU) v[4] = v[5] = floorf(v[4] * 2.0f);   // sky: twice a second
    for (i = 0; i < 24; i++) v[i] = floorf(v[i] * 256.0f + 0.5f);
  }
  if (conta) {
    if (P->tex >= 0) vidroDepAnotar(tex);
    if (P->texB >= 0) vidroDepAnotar(camTexB);
    if (P->ambOn >= 0) vidroDepAnotar(ambFonte);
    vidroSoma(v, sizeof v);
    vidroSoma(e, sizeof e);
    if (recorteAtivo) vidroSoma(recorteBox, sizeof recorteBox);
    if (giroOn) vidroSoma(giroLayout, sizeof giroLayout);
    if (P->jan >= 0) vidroSoma(modo == GFX_TEXTURA ? txUv : gfx_janela_atual, sizeof txUv);
    if (P->veu >= 0) vidroSoma(gfx_veu_card_atual, sizeof gfx_veu_card_atual);
    if (P->heroiVeu >= 0) vidroSoma(gfx_card_heroi_veu_atual, sizeof gfx_card_heroi_veu_atual);
    if (P->tempo >= 0) vidroSoma(&nv_tempo_viva, sizeof nv_tempo_viva);
    if (P->reg0 >= 0) vidroSoma(nv_ambiente_viva, sizeof nv_ambiente_viva);
    if (P->grad0 >= 0) vidroSoma(nv_grad_viva, sizeof nv_grad_viva);
    if (P->din >= 0) vidroSoma(dinPend, sizeof dinPend);
    if (P->texB >= 0) { vidroSoma(&camTexB, sizeof camTexB); vidroSoma(&camAlfaB, sizeof camAlfaB); }
  }
  // Only what falls on the SCREEN (not in a bake, snapshot or thumbnail), and not the glass itself: two
  // glasses that cross each other already go flat. Neither the drop SHADOW of each glass, nor the content
  // INSIDE an already painted glass (label, capsule, icon): with them the glasses of the frame converge into
  // a single capture, as in PlxNative (gfx::blur_region_union, a blur cache per frame; widgets_glass_budget_tests.rs).
  // Without this the bar, the profile, the island and the panel recaptured one by one: 4 captures, 20 passes
  // per frame.
  if (modo != GFX_VIDRO && modo != GFX_SOMBRA && !snapAtivo && !miniAtiva &&
      telaW == telaRealW && telaH == telaRealH && !vidroDentro(r))
    vidroUne(vidroDesde, r.x, r.y, r.x + r.w, r.y + r.h);
}
// Hole for the video (alpha 0): the glass that crosses it goes flat, because what is behind it is the video
// plane, which the capture does not see.
static void vidroFuro(GfxRect r) {
  float *f;
  if (vidroNFuros >= VID_NFUROS) { f = vidroFuros[VID_NFUROS - 1]; f[0] = f[1] = -1e9f; f[2] = f[3] = 1e9f; return; }
  f = vidroFuros[vidroNFuros++];
  f[0] = r.x; f[1] = r.y; f[2] = r.x + r.w; f[3] = r.y + r.h;
}
static void vidroAplicar(Programa *P, GfxRect r);
void gfx_novo_quadro(void) {
  gfx_quadro_n++;
  gfx_n_rect = gfx_n_prog = gfx_n_bind = gfx_n_outros = 0;
  gfx_furo_reto = gfx_barras_rect = gfx_barras_outros = 0;
  gfx_ms_rect = gfx_ms_outros = 0.0;
  gfx_fill = 0.0; gfx_fill_vis = 0.0; gfx_n_cheio = 0; gfx_n_cheio_mistura = 0;
  gfx_fill_gpu_ult = gfx_fill_gpu; gfx_fill_gpu_mist_ult = gfx_fill_gpu_mist;
  gfx_fill_gpu = 0.0; gfx_fill_gpu_mist = 0.0;
  memcpy(gfx_fill_modo_ult, gfx_fill_modo, sizeof gfx_fill_modo);
  memset(gfx_fill_modo, 0, sizeof gfx_fill_modo);
  desfGeradosQuadro = 0;
  ambPendente = 0; ambIntacta = 0; foscoBloq = 0;
  memset(vidroDesde, 0, sizeof vidroDesde);
  vidroHash = 2166136261u; vidroNVidros = 0; vidroNFuros = 0;
  memset(vidroDep, 0, sizeof vidroDep);
  memcpy(vidroLeAnt, vidroLeCur, sizeof vidroLeAnt); memset(vidroLeCur, 0, sizeof vidroLeCur);
  memcpy(vidroRegAnt, vidroRegCur, sizeof vidroRegAnt); vidroNRegAnt = vidroNRegCur; vidroNRegCur = 0;
  vidroSlot = -1; vidroRecapturou = 0;
  fundoFim = fundoDepois = 0; fundoPasso = -1;
  gfx_vidro_capturas = 0; gfx_vidro_passadas = 0; gfx_vidro_com_fonte = 0; gfx_vidro_chapados = 0; gfx_vidro_area = 0;
  gfx_vidro_fill = gfx_vidro_copia = 0.0;
  ambFonte = 0; dinPendente = 0; dinAdiado = 0; dinNOp = 0;
  gfx_n_assados = 0;
}
// Clock of the GL points that are NOT gfx_rect: clipping, the snapshot FBO and the three blur passes.
// On a tile-based GPU, switching the render target in the middle of the frame forces a tile flush, and it
// is the natural suspect for the CPU cost left inside app_desenhar after subtracting gfx_rect and text.
#define GFX_OUTRO_INI() \
  if (gfxFreqMs == 0.0) gfxFreqMs = 1000.0 / (double)SDL_GetPerformanceFrequency(); \
  Uint64 tO_ = SDL_GetPerformanceCounter()
#define GFX_OUTRO_FIM() do { \
  gfx_ms_outros += (double)(SDL_GetPerformanceCounter() - tO_) * gfxFreqMs; \
  gfx_n_outros++; } while (0)

// THE PENDING AMBIENT LIGHT (see the note on uAmb in the header of the shaders).
//
// main.c asks for the light right after the clear, with alpha 1. Instead of painting the full-screen quad
// right away, gfx_ambiente NOTES the request; the first gfx_rect of the frame decides: if it is itself an
// OPAQUE FULL-SCREEN drawing (the full highlight or the background of the detail reading the light through
// uAmb, or the Dynamic background), the light underneath would not appear in any pixel and the quad is
// dropped; otherwise the light is painted BEFORE it, as it always was. Whoever finishes the frame calls
// gfx_ambiente_descarregar, so that a frame with no drawing at all does not go without it. The result on
// screen is the same; what changes is one full-screen layer fewer.
static float ambPendAlfa;
// ambIntacta = 1: the screen is still only the clear + the light (nothing was painted on top), a condition
// for the shader to blend with the light instead of with the screen. Any drawing drops it; gfx_ambiente raises it.
static void ambPintar(float alfa);
void gfx_ambiente_descarregar(void) {
  int rec;
  float g;
  dinDescarregar();
  if (!ambPendente) return;
  ambPendente = 0;
  // The request was made without scissor (full screen): the one that is on now belongs to the drawing that
  // triggered it, not to the background.
  // The same goes for the group opacity: the request was made with it at 1.
  rec = recorteAtivo;
  g = gfx_opacidade_grupo;
  if (rec) { glDisable(GL_SCISSOR_TEST); recorteAtivo = 0; }
  gfx_opacidade_grupo = 1.0f;
  ambPintar(ambPendAlfa);
  gfx_opacidade_grupo = g;
  if (rec) { glEnable(GL_SCISSOR_TEST); recorteAtivo = 1; }
}
// The pending background ONLY OUTSIDE `furo` (coordinates of the caller), which an opaque panel paints
// next with alpha 1: the same uSub bands of gfx_sombra_vazada, each one a piece of the SAME full-screen
// quad, so every visible pixel is the one from ambPintar. The Settings without glass (the owner's C9) painted
// the whole Frost underneath the 0.82 screen island. Without a way to cut it, it is discharged whole.
static int ambCmpF(const void *a, const void *b) {
  float x = *(const float *)a, y = *(const float *)b;
  return x < y ? -1 : x > y;
}
void gfx_ambiente_descarregar_fora(const GfxRect *furos, int n) {
  float fx[4][4], ys[10], sub[4];
  int rec, i, k, ny = 0;
  float g;
  dinDescarregar();
  if (!ambPendente) return;
  if (n > 4 || giroOn || ambPendAlfa < 0.999f || progs[GFX_SNAP].sub < 0) { gfx_ambiente_descarregar(); return; }
  for (i = 0; i < n; i++) {   // as a fraction of the screen, like uSub
    GfxRect f = furos[i];
    GFX_TR_RECT(f.x, f.y, f.w, f.h);
    if (escAtiva != 1.0f) { f.x *= escAtiva; f.y *= escAtiva; f.w *= escAtiva; f.h *= escAtiva; }
    fx[i][0] = fmaxf(f.x / NV_TELA_W, 0.0f); fx[i][2] = fminf((f.x + f.w) / NV_TELA_W, 1.0f);
    fx[i][1] = fmaxf(f.y / NV_TELA_H, 0.0f); fx[i][3] = fminf((f.y + f.h) / NV_TELA_H, 1.0f);
    if (fx[i][2] <= fx[i][0] || fx[i][3] <= fx[i][1]) fx[i][0] = fx[i][2] = fx[i][1] = fx[i][3] = 0.0f;
  }
  ambPendente = 0;
  rec = recorteAtivo;
  g = gfx_opacidade_grupo;
  if (rec) { glDisable(GL_SCISSOR_TEST); recorteAtivo = 0; }
  gfx_opacidade_grupo = 1.0f;
  memcpy(sub, subAtual, sizeof sub);
  ys[ny++] = 0.0f; ys[ny++] = 1.0f;
  for (i = 0; i < n; i++) { ys[ny++] = fx[i][1]; ys[ny++] = fx[i][3]; }
  qsort(ys, (size_t)ny, sizeof ys[0], ambCmpF);
  // Horizontal bands between the edges of the holes; in each one, the gaps between the holes that cross it
  // become pieces of the quad (few holes: sweep).
  for (k = 0; k + 1 < ny; k++) {
    float y0 = ys[k], y1 = ys[k + 1], x = 0.0f;
    if (y1 - y0 <= 0.0f) continue;
    for (;;) {
      float prox = 1.0f, fim = x;
      for (i = 0; i < n; i++)
        if (fx[i][1] <= y0 && fx[i][3] >= y1 && fx[i][2] > x) {
          if (fx[i][0] <= x) { if (fx[i][2] > fim) fim = fx[i][2]; }
          else if (fx[i][0] < prox) prox = fx[i][0];
        }
      if (fim > x) { x = fim; continue; }   // dentro de um furo: pula
      subAtual[0] = x; subAtual[1] = y0; subAtual[2] = prox; subAtual[3] = y1;
      if (prox > x) ambPintar(1.0f);
      if (prox >= 1.0f) break;
      x = prox;
    }
  }
  memcpy(subAtual, sub, sizeof sub);
  gfx_opacidade_grupo = g;
  if (rec) { glEnable(GL_SCISSOR_TEST); recorteAtivo = 1; }
}
// The pending one is ALREADY painted with a color veil (cr, cg, cb) at `va` on top, in an opaque pass:
// GFX_SNAP does mix(texture, color, uFoco), which is the pixel of the veil mixed over it. See the full-screen
// veil in gfx_rect.
static void ambPintarVeu(float cr, float cg, float cb, float va);


int gfx_cortar_invisiveis;
void gfx_rect_furos(GfxRect r, GLuint tex, GfxModo modo, float foco,
                    float parx, float pary, float raio, float cr, float cg,
                    float cb, float ca, const GfxRect *furos, int n) {
  float saved[4], y = r.y;
  GfxRect t = r;   // as gfx_rect will draw it: group transform, then text scale
  GFX_TR_RECT(t.x, t.y, t.w, t.h);
  if (escAtiva != 1.0f) { t.x *= escAtiva; t.y *= escAtiva; t.w *= escAtiva; t.h *= escAtiva; }
  memcpy(saved, subAtual, sizeof saved);
  while (y < r.y + r.h) {
    float end = r.y + r.h, x = r.x;
    for (int i = 0; i < n; i++) {
      if (furos[i].y > y) end = fminf(end, furos[i].y);
      if (furos[i].y + furos[i].h > y) end = fminf(end, furos[i].y + furos[i].h);
    }
    while (x < r.x + r.w) {
      float next = r.x + r.w, skip = x;
      for (int i = 0; i < n; i++) if (furos[i].y <= y && furos[i].y + furos[i].h >= end) {
        if (furos[i].x <= x) skip = fmaxf(skip, furos[i].x + furos[i].w);
        else next = fminf(next, furos[i].x);
      }
      if (skip > x) { x = skip; continue; }
      subAtual[0] = (x-r.x)/r.w; subAtual[1] = (y-r.y)/r.h;
      subAtual[2] = (next-r.x)/r.w; subAtual[3] = (end-r.y)/r.h;
      if (fillGpuArea(t, subAtual) > 0.0)
        gfx_rect(r, tex, modo, foco, parx, pary, raio, cr, cg, cb, ca);
      x = next;
    }
    y = end;
  }
  memcpy(subAtual, saved, sizeof saved);
}

void gfx_rect(GfxRect r, GLuint tex, GfxModo modo, float foco,
              float parx, float pary, float raio,
              float cr, float cg, float cb, float ca) {
  int comAmb = 0, veuAmb = 0, opaco = 0, cheia, clearCor, duplo = 0;
  float din[4] = { 0.0f, 0.0f, 0.0f, 0.0f }, dinResto = -1.0f;
  if ((int)modo < 0 || (int)modo >= GFX_NMODOS) return;
  if (modo == GFX_VIDRO && !progs[modo].prog) return;   // gfx_vidro only gets here with the program ready
  if (modo >= GFX_COPIA_EASU && !progs[modo].prog) {
    // Opt-in upscaler: link on first use; a failed link falls back to the bilinear copy.
    static int falhou[GFX_NMODOS];
    if (falhou[modo] || !progMontar(modo)) {
      falhou[modo] = 1;
      if (modo == GFX_PLASMA || modo == GFX_AURA) { progAtual = -1; return; }   // Casa: no texture to copy here
      modo = GFX_COPIA; parx = 0.0f; pary = 1.0f; }
    progAtual = -1;
  }
  if (modo == GFX_CARD && gfx_card_heroi_veu_atual[3] > 0.0f) modo = GFX_CARD_HERO;
  // Group at 0 = "draw without showing" (whoever measures a preview or requests the textures of a scene that
  // has not come in yet): every mode multiplies the alpha by the group, so nothing would reach the screen,
  // and the GPU is not spent on it.
  if (gfx_opacidade_grupo <= 0.0f) return;
  // PLAYER INTERFACE BRIGHTNESS: multiplies the color, not the alpha (esmaecer.h).
  if (gfx_osd_mult < 0.999f &&
      (modo == GFX_COR || modo == GFX_TEXTO || modo == GFX_ANEL || modo == GFX_MARCA)) {
    cr *= gfx_osd_mult; cg *= gfx_osd_mult; cb *= gfx_osd_mult;
  }
  // HDR UI (esmaecer.h): the text by the uFoco of the shader itself (its RGB comes from the texture);
  // color rectangles and logos by the color. Art does not change.
  if (modo == GFX_TEXTO) foco = 1.0f - gfx_hdr_ui;
  // Casa (2026-12-19): not for the glass drop shadow (GFX_SOMBRA, pary < 0): its uCor.rg are softness and offset, not a colour.
  else if (gfx_hdr_ui < 0.999f && (!tex || modo == GFX_MARCA) && !(modo == GFX_SOMBRA && pary < 0.0f))
    esmaecer_cor_hdr(gfx_hdr_ui, &cr, &cg, &cb, &ca);
  GFX_TR_RECT(r.x, r.y, r.w, r.h);
  if (escAtiva != 1.0f) { r.x *= escAtiva; r.y *= escAtiva; r.w *= escAtiva; r.h *= escAtiva; }
  if (gfx_cortar_invisiveis && !giroOn && !miniAtiva && fillGpuArea(r, subAtual) == 0.0) return;
  // THE HIGHLIGHT COLOR IS THE SIGNATURE. With the gradient on, every rectangle or ring painted EXACTLY with
  // the live highlight (the three floats that ajustes_acento returned, with no arithmetic in between) is a
  // highlight surface, and it becomes a gradient here. Whoever darkens or mixes the highlight (ar*0.8) does
  // not match and stays flat, which is correct: that is already another color. Three comparisons per
  // rectangle, and only with the gradient on.
  if (nv_grad_ativo && (modo == GFX_COR || modo == GFX_ANEL) &&
      cr == nv_acento_viva[0] && cg == nv_acento_viva[1] && cb == nv_acento_viva[2])
    modo = modo == GFX_COR ? GFX_COR_GRAD : GFX_ANEL_GRAD;
  // TEXTURE, by the same signature: every full GFX_COR (alpha >= 0.9) in the exact color of the highlight is
  // a focus/state surface (focused pill, progress bar, warning disc) and becomes the title crop. A chip on
  // (22%) and the focus wash do not match: they stay in the flat color, which is the art's own color.
  // The crop enters in "cover" on the rect: the whole title window (3.2:1) in a pill, a strip of it in a thin bar.
  else if (txTex && modo == GFX_COR && ca * gfx_opacidade_grupo >= 0.9f && r.w > 0.0f && r.h > 0.0f &&
           cr == nv_acento_viva[0] && cg == nv_acento_viva[1] && cb == nv_acento_viva[2]) {
    float A = r.w / r.h, vw = txJan[2], vh;
    if (vw * txAsp / txJan[3] > A) vw = txJan[3] * A / txAsp;   // crop wider than the rect
    vh = vw * txAsp / A;
    txUv[0] = txJan[0] + (txJan[2] - vw) * 0.5f; txUv[1] = txJan[1] + (txJan[3] - vh) * 0.5f;
    txUv[2] = vw; txUv[3] = vh;
    modo = GFX_TEXTURA; tex = txTex; foco = txForca;
    parx = r.h >= 30.0f ? txVeu : 0.0f;   // the veil is behind the LABEL: bar and disc have none
    pary = txVeuBranco;
  }
  // Light effects: the two highlights that only decorate (the light at the top of a card, the corner light of a
  // panel) are not drawn. Neither carries information: the focus is still marked by the ring and the specular of GFX_CARD.
  //
  // ONLY THE LIGHT HIGHLIGHT GOES. GFX_BRILHO_TOPO also draws a DARK VEIL (gfx_veu_base, the veils of the
  // preview in novidades160.c): the same ramp in black, behind text. That one carries information: without it
  // the "Temporada 1 · Episodio 2" of Continuar assistindo disappears on the light art. MEASURED on the TCL Smart
  // TV Pro (Android 14, Mali-G52, D1 14886: "[gpu-nivel] nivel 1 -> 1 (salvo)"): at level 1 the CW card came out
  // without a veil. The highlights are white (sum >= 2.6); the veils, almost black.
  if (efeitosLeves && ((modo == GFX_LUZ && !assandoCanal) ||
      (modo == GFX_BRILHO_TOPO && cr + cg + cb > 1.5f))) return;
  // Efeitos minimos: sombra e halo tambem saem (o anel continua marcando o foco).
  if (efeitosMinimos && (modo == GFX_SOMBRA || modo == GFX_HOLOFOTE || modo == GFX_PALCO_CHAO)) return;
#ifdef NV_SHOT_HOOKS
  if (modo == GFX_SOMBRA && r.w > 600.0f && r.h > 600.0f) gfx_shot_sombras++;
#endif
  if (gfx_modos_desligados && ((gfx_modos_desligados >> (unsigned)modo) & 1ull)) return;
  // THE DEFERRED DYNAMIC BACKGROUND (gfx_fundo_din_desenhar) AND THE HIGHLIGHT ON TOP OF IT IN A SINGLE PASS.
  // The full-width highlight (GFX_VITRINE), from the top, alpha 1 and without a corner, covers the background
  // with alpha 1 over ~2/3 of the height and dissolves it at the base: the whole background was an opaque screen
  // painted and almost entirely hidden, and the highlight, a full screen blended on top. Here GFX_VITRINE_DIN
  // computes the gradient of the background in the fragment itself and comes out OPAQUE; what is left below the
  // rectangle (highlight scrolled) takes the background at the end of this drawing. Any other first drawing paints
  // the background before, as always.
  if (dinPendente) {
    if (modo == GFX_VITRINE && tex && !giroOn && !snapAtivo && !miniAtiva && !recorteAtivo &&
        raio <= 0.0f && ca * gfx_opacidade_grupo >= 0.999f && gfx_desliza_atual == 0.0f &&
        progs[GFX_VITRINE_DIN].din >= 0 && !((gfx_modos_desligados >> (unsigned)GFX_FUNDO_DIN) & 1ull)) {
      float rx = r.x, ry = r.y, rw = r.w, rh = r.h;   // r already in screen coordinates
      if (rx <= 0.0f && rx + rw >= NV_TELA_W && ry <= 0.0f && rh > 0.0f) {
        memcpy(din, dinPend, sizeof din);
        dinPendente = 0; dinAdiado = 0;
        modo = GFX_VITRINE_DIN;
        if (ry + rh < NV_TELA_H) dinResto = (ry + rh) / NV_TELA_H;
      }
    }
    if (modo != GFX_VITRINE_DIN && !dinAdiado) dinDescarregar();   // deferred: stays for the end
  }
  // FULL-SCREEN VEIL OVER THE PENDING BACKGROUND (the ambient light, or the deferred Frost): the "dt-cobre" of
  // 55% of the scrolled title page was a full screen blended over the opaque pass of the background. Here the
  // background comes out with the veil in the SAME opaque pass (GFX_SNAP: mix(background, color, alpha)), which
  // is the pixel of the mix, and the veil is not drawn.
  if (ambPendente && modo == GFX_COR && raio <= 0.0f && !giroOn && !recorteAtivo) {
    float va = ca * gfx_opacidade_grupo, rx = r.x, ry = r.y, rw = r.w, rh = r.h;
    if (va > 0.001f && va < 0.999f && rx <= 0.0f && ry <= 0.0f && rx + rw >= NV_TELA_W && ry + rh >= NV_TELA_H) {
      ambPendente = 0;
      ambPintarVeu(cr, cg, cb, va);
      return;
    }
  }
  // ART WITH A RAMP OVER THE INTACT AMBIENT LIGHT, opaque: the shader reads the light (uAmb) and does the mix.
  // Only with alpha 1, without slide (the `dentro` of the shader would leave the outside transparent), without
  // the "ramp only" mode (uPar.x) and outside a snapshot. The conditions are the same ones under which the
  // blend would give final alpha 1 on every pixel of the rectangle.
  if ((modo == GFX_HERO || modo == GFX_HERO_CHEIO || modo == GFX_DETALHE) &&
      ambIntacta && ambFonte &&
      nv_ambiente_forca > 0.001f && !efeitosMinimos && !snapAtivo &&
      parx <= 0.5f && ca * gfx_opacidade_grupo >= 0.999f && gfx_desliza_atual == 0.0f &&
      progs[modo].ambOn >= 0)
    comAmb = 1;
  // ONLY THE RAMP (uPar.x) OVER THE HERO TRAILER (#290): the veil has to blend into the SAME background the
  // still art blends into. With the ambient light that background is the light (the comAmb path above mixes
  // into it), so the veil reads the light as color; the mix stays on (the veil is alpha over the video hole).
  else if ((modo == GFX_HERO || modo == GFX_HERO_CHEIO) && parx > 0.5f && ambFonte &&
           nv_ambiente_forca > 0.001f && !efeitosMinimos && !snapAtivo &&
           progs[modo].ambOn >= 0)
    veuAmb = 1;
  // WITHOUT ambient light, the same art with alpha 1 already came out with alpha 1 on every pixel (c mixed into
  // the background by the shader itself): the mix was a no-op that still read the screen. Turning it off does not
  // change a single pixel.
  else if ((modo == GFX_HERO || modo == GFX_HERO_CHEIO || modo == GFX_DETALHE) &&
           nv_ambiente_forca <= 0.001f && parx <= 0.5f &&
           ca * gfx_opacidade_grupo >= 0.999f && gfx_desliza_atual == 0.0f)
    opaco = 1;
  // OPAQUE FULL-SCREEN ART, sharp corner, alpha 1: the fragment comes out with alpha 1 on every pixel of the
  // rectangle (which covers the screen), so the mix was a no-op that still read the screen. Same condition as
  // arteCobre below.
  else if (modo == GFX_ARTE && gfx_arte_opaca_atual && raio <= 0.0f &&
           r.x <= 0.0f && r.y <= 0.0f && r.x + r.w >= NV_TELA_W && r.y + r.h >= NV_TELA_H &&
           ca * gfx_opacidade_grupo >= 0.999f && gfx_desliza_atual == 0.0f && !snapAtivo)
    opaco = 1;
  // Modes whose output alpha is the uCor.a itself (or 1): with alpha 1 the mix was also a no-op with a screen
  // read. Social background, Explorar sky, snapshot/baked light and the blurred art of the background.
  else if ((modo == GFX_SOCIAL || modo == GFX_CEU || modo == GFX_SNAP || modo == GFX_FUNDO ||
            (modo == GFX_JANELA && raio <= 0.0f && cr > 0.5f &&
             nv_ambiente_forca <= 0.001f && parx <= 0.0f)) &&
           ca * gfx_opacidade_grupo >= 0.999f)
    opaco = 1;
  // HIGHLIGHT LAYERS (gfx_hero_camadas): the pass is opaque and the fragment composes background + B + A. The
  // light enters as uAmb when it is the background (the conditions were already checked in gfx_hero_camadas).
  if (modo == GFX_HERO_CAM || modo == GFX_HERO_CHEIO_CAM) {
    duplo = 1; opaco = 1;
    comAmb = nv_ambiente_forca > 0.001f;
  }
  if (modo == GFX_VITRINE_DIN) opaco = 1;
  cheia = !giroOn && r.x <= 0.0f && r.y <= 0.0f && r.x + r.w >= NV_TELA_W && r.y + r.h >= NV_TELA_H;
  // FLAT FULL-SCREEN COLOR, sharp corner, alpha 1 (the opaque background that several screens paint over the clear):
  // it is a glClear with that color: the same pixel (mixing with alpha 1 returns the color and alpha 1), without
  // pushing two million fragments through the pipeline. It respects the scissor, like the quad.
  clearCor = modo == GFX_COR && cheia && raio <= 0.0f && ca * gfx_opacidade_grupo >= 0.999f;
  if (ambPendente) {
    // Full screen and opaque: the light underneath would not appear. Otherwise, it goes first.
    // THE OPAQUE FULL-SCREEN ART (the background of the Settings and of the title page, fundo.c) also hides the
    // light: every texel has alpha 255 (tex_opaca) and the sharp-corner GFX_ARTE reads the whole texture in the
    // rectangle. The mix stays on: only the 1 px fringe of the SCREEN edge, if it has partial coverage, now mixes
    // with the clear instead of the light. One full screen fewer per frame in the Settings with Immersive
    // (tests/fluidez_perf.sh, owner scenario).
    int arteCobre = modo == GFX_ARTE && gfx_arte_opaca_atual && raio <= 0.0f &&
                    ca * gfx_opacidade_grupo >= 0.999f && gfx_desliza_atual == 0.0f;
    if (cheia && (comAmb || clearCor || opaco || arteCobre || modo == GFX_FUNDO_DIN)) ambPendente = 0;
    else gfx_ambiente_descarregar();
  }
  if (gfxFreqMs == 0.0) gfxFreqMs = 1000.0 / (double)SDL_GetPerformanceFrequency();
  (void)gfxFreqMs;
#ifdef NV_PERF_FINO
  Uint64 t0 = SDL_GetPerformanceCounter();
#endif
  gfx_n_rect++;
  vidroDesenho(r, tex, modo, foco, parx, pary, raio, cr, cg, cb, ca);
  { float area = (r.w * r.h) / (NV_TELA_W * NV_TELA_H) *
                 (subAtual[2] - subAtual[0]) * (subAtual[3] - subAtual[1]);
    if (gfx_rastro_grandes && (area >= 0.12f || (modo == GFX_COR && area >= 0.01f)))
      printf("[qd-rect] modo=%d %.0fx%.0f@%.0f,%.0f a=%.2f raio=%.0f tex=%u\n", (int)modo, r.w, r.h, r.x, r.y,
             ca * gfx_opacidade_grupo, raio, (unsigned)tex);
    gfx_fill += area;
    gfx_fill_modo[modo] += area;
    { float sx0 = r.x + r.w * subAtual[0], sy0 = r.y + r.h * subAtual[1];
      float sx1 = r.x + r.w * subAtual[2], sy1 = r.y + r.h * subAtual[3];
      float x0 = sx0 < 0.0f ? 0.0f : sx0, y0 = sy0 < 0.0f ? 0.0f : sy0;
      float x1 = sx1 > NV_TELA_W ? NV_TELA_W : sx1;
      float y1 = sy1 > NV_TELA_H ? NV_TELA_H : sy1;
      if (x1 > x0 && y1 > y0) {
        double vis = (double)((x1 - x0) * (y1 - y0)) / (NV_TELA_W * NV_TELA_H);
        gfx_fill_vis += vis;
        // "Full" = covers half the screen ON THE SCREEN: the part of a neighboring card that leaves
        // through the edge does not cost fill, so it does not count.
        if (vis < 0.5) area = 0.0f;
      } else area = 0.0f; }
    if (area >= 0.5f) { gfx_n_cheio++;
#ifdef NV_FLUIDEZ_PERF
      if (!comAmb && !opaco && !clearCor && glIsEnabled(GL_BLEND)) gfx_n_cheio_mistura++;
#endif
    } }
  if (clearCor) {
    GFX_OUTRO_INI();
    glClearColor(cr, cg, cb, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    GFX_OUTRO_FIM();
    ambIntacta = 0;
    return;
  }
  if (!miniAtiva) {
    double ag = fillGpuArea(r, subAtual);
    gfx_fill_gpu += ag;
    if (blendLigado && !comAmb && !opaco) gfx_fill_gpu_mist += ag;
  }
  Programa *P = &progs[modo];
  if (progAtual != (int)modo) { glUseProgram(P->prog); progAtual = (int)modo; gfx_n_prog++; }
  // A uniform that the shader of the mode does not declare comes back as -1 from the link; passing
  // -1 to glUniform is a valid no-op but still pays the GL call crossing. In a typical home frame
  // there are hundreds of gfx_rect, most in modes that do not use focus/parallax/texAsp, so the
  // cheap test here saves the expensive call.
  glUniform4f(P->rect, r.x, r.y, r.w, r.h);
  if (P->foco >= 0)   glUniform1f(P->foco, foco);
  // #410: the art's specular also obeys Reflexo/Profundidade.
  // uFoco stays whole: contrast and edge are not reflection intensity.
  if (P->reflexo >= 0)
    glUniform1f(P->reflexo, ajustes_profundidade() ? ajustes_profundidade_brilho() : 0.0f);
  if (P->par >= 0)    glUniform2f(P->par, parx, pary);
  if (P->raio >= 0)   glUniform1f(P->raio, raio);
  if (P->peso >= 0 && parx < 0) glUniform3f(P->peso, -parx, pary, raio);
  if (P->asp >= 0)    glUniform1f(P->asp, r.h > 0 ? r.w / r.h : 1.0f);
  if (P->texAsp >= 0) glUniform1f(P->texAsp, gfx_tex_aspect_atual);
  if (P->jan >= 0) {
    const float *j = modo == GFX_TEXTURA ? txUv : gfx_janela_atual;
    glUniform4f(P->jan, j[0], j[1], j[2], j[3]);
  }
  if (P->forcarCover >= 0) glUniform1f(P->forcarCover, gfx_card_forcar_cover_atual);
  if (P->veuTela >= 0)     glUniform1f(P->veuTela, gfx_card_veu_tela_atual);
  if (P->heroiVeu >= 0) glUniform4fv(P->heroiVeu, 1, gfx_card_heroi_veu_atual);
  if (P->borda >= 0)  glUniform1f(P->borda, gfx_borda_foco_atual);
  if (P->varre >= 0)  glUniform1f(P->varre, gfx_varre_atual);
  // After the art (gfx_veu_na_arte) the list only serves gfx_veu_base to skip the same veils: no
  // other GFX_CARD of the card (thumbnail) gets a veil.
  if (P->veu >= 0) {
    static const float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    glUniform4fv(P->veu, 1, gfx_veu_na_arte ? zero : gfx_veu_card_atual);
  }
  if (P->desl >= 0)   glUniform1f(P->desl, gfx_desliza_atual);
  // Only the three ramp modes declare uFundo: it is one call per highlight or detail background
  // drawn, not per rectangle.
  if (P->fundo >= 0)  glUniform3f(P->fundo, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B);
  if (P->acento >= 0) {
    float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
    glUniform3f(P->acento, ar, ag, ab);
  }
  // Live color: only the modes that declare it (gradient, light, ramps) pay the call.
  if (P->grad0 >= 0) {
    glUniform3fv(P->grad0, 1, nv_grad_viva[0]);
    glUniform3fv(P->grad1, 1, nv_grad_viva[1]);
    glUniform3fv(P->grad2, 1, nv_grad_viva[2]);
  }
  if (P->tempo >= 0)  glUniform1f(P->tempo, nv_tempo_viva);
  if (P->reg0 >= 0) {
    glUniform3fv(P->reg0, 1, nv_ambiente_viva[0]);
    glUniform3fv(P->reg1, 1, nv_ambiente_viva[1]);
    glUniform3fv(P->reg2, 1, nv_ambiente_viva[2]);
    glUniform3fv(P->reg3, 1, nv_ambiente_viva[3]);
  }
  if (P->vaza >= 0)   glUniform1f(P->vaza, nv_ambiente_forca > 0.001f ? 1.0f : 0.0f);
  if (P->din >= 0)    glUniform4f(P->din, din[0], din[1], din[2], din[3]);
  if (duplo) {
    glUniform1f(P->texAspB, camAspB);
    glUniform1f(P->alfaB, camAlfaB * gfx_opacidade_grupo);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, camTexB);
    glActiveTexture(GL_TEXTURE0);
  }
  if (P->ambOn >= 0) {
    glUniform1f(P->ambOn, comAmb || veuAmb ? 1.0f : 0.0f);
    if (comAmb || veuAmb) {
      glActiveTexture(GL_TEXTURE1);
      glBindTexture(GL_TEXTURE_2D, ambFonte);
      glActiveTexture(GL_TEXTURE0);
    }
  }
  // Height in pixels of the TARGET (the layout is 1920x1080; on retina or in a snapshot the target
  // has another size): the SDF edge ramp measures 1 px of it.
  //
  // SHARP-CORNER RECT (radius 0) STAYS AS IT WAS: edge on the pixel, no margin and no ramp (a huge
  // uAlt = a step). A 1 px line, clock hand and divider fall at fractional positions; with the ramp
  // they turn into two lines at half strength: blurred. Only the curve needs antialias.
  // Both values are cached per program: a row of identical cards does not repeat the call.
  if (P->tela >= 0 && (P->telaAtual[0] != uTelaW || P->telaAtual[1] != uTelaH)) {
    glUniform2f(P->tela, uTelaW, uTelaH);
    P->telaAtual[0] = uTelaW; P->telaAtual[1] = uTelaH;
  }
  { float alt = r.h * (miniAtiva ? miniEsc : (float)telaH / NV_TELA_H), mg = 0.0f;
    if (PRECISA[modo].sdf) {
      if (raio > 0.0f) mg = 1.0f; else alt = 8192.0f;
    }
    if (P->alt >= 0 && alt != P->altAtual) { glUniform1f(P->alt, alt); P->altAtual = alt; }
    if (P->margem >= 0 && mg != P->margemAtual) { glUniform1f(P->margem, mg); P->margemAtual = mg; } }
  if (P->giro >= 0) {
    float g[4] = { 1.0f, 0.0f, 0.0f, 0.0f };
    if (giroOn) {
      float e = escAtiva;
      g[0] = cosf(giroLayout[0]); g[1] = sinf(giroLayout[0]);
      g[2] = giroLayout[1] * e;   g[3] = giroLayout[2] * e;
    }
    if (memcmp(P->giroAtual, g, sizeof g)) {
      glUniform4f(P->giro, g[0], g[1], g[2], g[3]);
      memcpy(P->giroAtual, g, sizeof g);
    }
  }
  if (P->sub >= 0 && memcmp(P->subAtual, subAtual, sizeof subAtual)) {
    glUniform4f(P->sub, subAtual[0], subAtual[1], subAtual[2], subAtual[3]);
    memcpy(P->subAtual, subAtual, sizeof subAtual);
  }
  if (P->dither >= 0) {
    float amplitude = ajustes_suavizar_degrades();
    if (P->ditherAtual != amplitude) {
      P->ditherAtual = amplitude;
      glUniform1f(P->dither, amplitude);
    }
  }
  if (P->leve >= 0 && (float)efeitosLeves != P->leveAtual) {
    P->leveAtual = (float)efeitosLeves;
    glUniform1f(P->leve, P->leveAtual);
  }
  if (P->cor >= 0)    glUniform4f(P->cor, cr, cg, cb, ca * gfx_opacidade_grupo);
  if (modo == GFX_VIDRO) vidroAplicar(P, r);
  if (tex && tex != texAtual) {
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    texAtual = tex;
    gfx_n_bind++;
  }
  { int semMistura = (comAmb || opaco) && blendLigado;
    if (semMistura) glDisable(GL_BLEND);
    if (perftv_enabled) {
      perftv_blur += modo == GFX_BLUR;
      perftv_glass += modo == GFX_VIDRO;
    }
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    if (semMistura) glEnable(GL_BLEND); }
  if (comAmb || veuAmb) {
    // Releases the light from unit 1: it becomes a TARGET again in gfx_ambiente_preparar, and a target
    // bound to a unit is the loop that GLES leaves undefined.
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
  }
  ambIntacta = 0;
#ifdef NV_PERF_FINO
  gfx_ms_rect += (double)(SDL_GetPerformanceCounter() - t0) * gfxFreqMs;
#endif
  // The highlight did not reach the bottom of the screen: the Dynamic background in the rest.
  if (dinResto >= 0.0f) {
    memcpy(dinPend, din, sizeof dinPend);
    dinPintar(dinResto);
  }
}

void gfx_cor(GfxRect r, float raio, float cr, float cg, float cb, float ca) {
  // Casa (2026-12-12): the radius is a fraction of the height, so a thin upright bar asking for 0.5
  // came out as a splinter (two pointed ends). Half the width is the most a corner can take.
  if (r.w < r.h && r.h > 0.0f && raio > 0.5f * r.w / r.h) raio = 0.5f * r.w / r.h;
  gfx_rect(r, 0, GFX_COR, 0, 0, 0, raio, cr, cg, cb, ca);
}
// SHADOW UNDER AN OPAQUE PANEL, WITHOUT THE CORE. The shadow (GFX_SOMBRA) of an island covers the
// whole rectangle of the island, and the opaque island painted right after hides everything that fell
// inside it: it was blended fill thrown away. MEASURED (tests/fluidez_perf.sh, Settings): 0.90 screen
// of GFX_SOMBRA per frame, ~0.7 of it under the two islands. Here the same shadow comes out in up to
// four bands around `furo` (the core of the island that it surely covers, already discounting the
// rounded corner). Each band is the SAME rect with another uSub, so every drawn fragment is identical
// to that of the whole drawing.
// Only call it if what comes on top paints the whole `furo` with alpha 1.
void gfx_sombra_vazada(GfxRect s, float foco, float parx, float raio, float cr, float cg, float cb, float ca,
                       GfxRect furo) {
  float x0, y0, x1, y1;
  if (s.w <= 0.0f || s.h <= 0.0f) return;
  x0 = (furo.x - s.x) / s.w; x1 = (furo.x + furo.w - s.x) / s.w;
  y0 = (furo.y - s.y) / s.h; y1 = (furo.y + furo.h - s.y) / s.h;
  if (furo.w <= 0.0f || furo.h <= 0.0f || x0 <= 0.0f || y0 <= 0.0f || x1 >= 1.0f || y1 >= 1.0f ||
      progs[GFX_SOMBRA].sub < 0) {
    gfx_rect(s, 0, GFX_SOMBRA, foco, parx, 0, raio, cr, cg, cb, ca);
    return;
  }
  // The pending ambient light comes out BEFORE, with the whole quad: otherwise it would be painted from
  // inside the first gfx_rect below, already with the uSub of the band (the C9 Agenda came out with the
  // light only on the top band).
  gfx_ambiente_descarregar();
  { const float f[4][4] = { { 0, 0, 1, y0 }, { 0, y1, 1, 1 }, { 0, y0, x0, y1 }, { x1, y0, 1, y1 } };
    int k;
    for (k = 0; k < 4; k++) {
      memcpy(subAtual, f[k], sizeof subAtual);
      gfx_rect(s, 0, GFX_SOMBRA, foco, parx, 0, raio, cr, cg, cb, ca);
    }
    subAtual[0] = subAtual[1] = 0.0f; subAtual[2] = subAtual[3] = 1.0f; }
}
// The shadow of an ISLAND/sheet (`painel`, corner `raioPx` in pixels) that is going to be painted on
// top with alpha `alfaPainel`. With the opaque core (>= 0.98 after the group opacity) the shadow comes
// out without what it covers. At 0.98 there is 2% of the shadow left behind the core: at most
// 0.02 x 0.45 of the background, less than 1 level of 8 bits over the dark background of these screens.
void gfx_sombra_sob(GfxRect s, float foco, float parx, float raio, float cr, float cg, float cb,
                    float ca, GfxRect painel, float raioPx, float alfaPainel) {
  float m = raioPx + 2.0f;
  if (alfaPainel * gfx_opacidade_grupo >= 0.98f && painel.w > 2.0f * m && painel.h > 2.0f * m)
    gfx_sombra_vazada(s, foco, parx, raio, cr, cg, cb, ca,
                      (GfxRect){ painel.x + m, painel.y + m, painel.w - 2.0f * m, painel.h - 2.0f * m });
  else gfx_rect(s, 0, GFX_SOMBRA, foco, parx, 0, raio, cr, cg, cb, ca);
}
// THE HIGHLIGHT LAYERS IN A SINGLE PASS (GFX_HERO_CAM / GFX_HERO_CHEIO_CAM). Returns 0 when it cannot
// guarantee the same pixel as the two-pass path, and in that case it draws NOTHING; the caller follows
// the usual path.
//   texA/aspA/alfaA: the art that enters (or the only one); texB/aspB/alfaB: the one that leaves
//   (texB 0 = only one layer). The background is the baked ambient light (immersive) or the background
//   color. (A social background underneath was tried and MEASURED on the C9: the pass got slower than the
//   painted background + blended art, 30 fps against 38-45; the social row keeps the usual path.)
int gfx_hero_camadas(GfxRect r, GfxModo modo, GLuint texA, float aspA, float alfaA,
                     GLuint texB, float aspB, float alfaB) {
  GfxModo cam;
  if (modo == GFX_HERO) cam = GFX_HERO_CAM;
  else if (modo == GFX_HERO_CHEIO) cam = GFX_HERO_CHEIO_CAM;
  else return 0;
  if (!texA && !texB) return 0;
  if (efeitosMinimos || snapAtivo || gfx_desliza_atual != 0.0f || progs[cam].texB < 0) return 0;
  if (gfx_modos_desligados && ((gfx_modos_desligados >> (unsigned)modo) & 1ull)) return 0;
  // With the immersive light the background is the baked light: it has to exist and be intact (nothing
  // drawn on top of it yet in this frame).
  if (nv_ambiente_forca > 0.001f && !(ambIntacta && ambFonte && progs[cam].ambOn >= 0))
    return 0;
  if (!texA) { texA = texB; aspA = aspB; alfaA = alfaB; texB = 0; }
  camTexB = texB ? texB : texA;
  camAspB = texB ? aspB : aspA;
  camAlfaB = texB ? alfaB : 0.0f;
  gfx_tex_aspect_atual = aspA;
  gfx_rect(r, texA, cam, 0, 0, 0, 0, 0, 0, 0, alfaA);
  gfx_tex_aspect_atual = 0.0f;
  // Releases layer B from unit 2: the texture may be that of a card right below, and an object bound to
  // two units at the same time is not guaranteed to be the same on every driver.
  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, 0);
  glActiveTexture(GL_TEXTURE0);
  return 1;
}
// THE LIGHT OF THE "IMMERSIVE DYNAMIC" IS BAKED INTO A SMALL FRAME. MEASURED on the owner's C9 on
// 26/09/2026: with the theme on, the idle home fell to 34 fps, worst frame 50 ms: GFX_AMBIENTE ran four
// smoothsteps, a hash and highp on EACH of the 2 million pixels, every frame, twice when the detail was
// on top. The light is huge and soft: 320x180 keeps all of it, and the bilinear magnification is the
// blur itself. The small frame is redrawn only when something changes (colors, strength, the tinted
// background) or every 1/12 s for the breathing, which is slow (periods of tens of seconds). The cost
// per frame becomes a quad with ONE texture read.
//
// The bake already includes the BACKGROUND underneath (clear in the NV_COR_FUNDO color) and comes out
// OPAQUE: in both callers the light enters right above a flat background of that same color (the clear
// of main.c; the gfx_cor of the detail with the same alpha), so painting background+light with the caller's
// alpha gives the same result.
#define AMB_W 320
#define AMB_H 180
static GLuint ambFbo;
static int ambFalhou;

// THE TARGET BOUND NOW, to return to it, and not to 0, after creating an FBO. With the internal target of
// level 2 (gpunivel.c) the "screen" of the frame is an FBO, and going blindly back to 0 in the middle of
// the drawing would send the rest of the frame to the window, outside the enlargement.
static GLint fboLigado(void) {
  GLint f = 0;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &f);
  return f;
}

// THE LIGHT'S SMALL FRAMES: creation and bake, the SAME for the immersive light and for the background
// channels (gfx_luz_canal: "Arte borrada" and "Frost"). On the C9 this is the path the immersive light
// has used since 26/09 and that comes out right: GL_RGB target 320x180, LINEAR + CLAMP, clear in the
// background color and the drawing on top.
// Creates `n` texture+FBO pairs. Returns 1 if they were all complete; otherwise it deletes what it
// created and returns 0. No texture stays bound to unit 0: they are going to be targets (target bound
// for reading and the loop that GLES leaves undefined).
static int ambCriarAlvos(GLuint *tex, GLuint *fbo, int n) {
  GLint ant = fboLigado();
  int k, ok = 1;
  glActiveTexture(GL_TEXTURE0);
  for (k = 0; k < n; k++) {
    glGenTextures(1, &tex[k]);
    glBindTexture(GL_TEXTURE_2D, tex[k]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, AMB_W, AMB_H, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &fbo[k]);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo[k]);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[k], 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) ok = 0;
  }
  glBindTexture(GL_TEXTURE_2D, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)ant);
  gfx_tex_esquecer(0);  // os binds acima foram por fora do gfx_rect
  if (!ok) {
    glDeleteFramebuffers(n, fbo); glDeleteTextures(n, tex);
    memset(fbo, 0, sizeof(GLuint) * (size_t)n); memset(tex, 0, sizeof(GLuint) * (size_t)n);
  }
  return ok;
}
// Paints `pintar(ctx)` (full-screen layout coordinates) into the small frame `fbo`, on top of the clear
// in the background color. The state of the surrounding frame does not enter the bake (scissor, group
// opacity, slide, pending light, layer scale, blend) and it returns as it was.
static void ambAssarEm(GLuint fbo, void (*pintar)(void *), void *ctx) {
  GLint fboAnt, vpAnt[4];
  int twAnt = telaW, thAnt = telaH, pend = ambPendente, intacta = ambIntacta, blendAnt = blendLigado, recAnt, dinAnt;
  float g = gfx_opacidade_grupo, desl = gfx_desliza_atual;
  GLboolean tesoura;
  GFX_OUTRO_INI();
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fboAnt);
  glGetIntegerv(GL_VIEWPORT, vpAnt);
  tesoura = glIsEnabled(GL_SCISSOR_TEST);
  if (tesoura) glDisable(GL_SCISSOR_TEST);
  recAnt = recorteAtivo; recorteAtivo = 0;
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, 0);
  texAtual = 0;
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  telaW = AMB_W; telaH = AMB_H;
  glViewport(0, 0, AMB_W, AMB_H);
  // The blend is set, not remembered: whoever turns it off from outside (gpunivel, player) does not go
  // through gfxBlend, and the cache can lie. Without it the light REPLACES the clear instead of adding
  // to it (tests/fundo_assado.sh, case 3).
  gfxBlend(1);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glClearColor(NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  ambPendente = 0; ambIntacta = 0;   // the pending light belongs to the screen, not to the bake
  dinAnt = dinPendente; dinPendente = 0;
  gfx_opacidade_grupo = 1.0f; gfx_desliza_atual = 0.0f;
  { ESC_REAL_INI();
    pintar(ctx);
    ESC_REAL_FIM(); }
  gfx_opacidade_grupo = g; gfx_desliza_atual = desl;
  ambPendente = pend; ambIntacta = intacta; dinPendente = dinAnt;
  gfxBlend(blendAnt);
  telaW = twAnt; telaH = thAnt;
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fboAnt);
  glViewport(vpAnt[0], vpAnt[1], vpAnt[2], vpAnt[3]);
  if (tesoura) glEnable(GL_SCISSOR_TEST);
  recorteAtivo = recAnt;
  GFX_OUTRO_FIM();
}
// The drawing of a light bake: the four region lights (nv_ambiente_viva) with the current strength.
static void ambPintarLuz(void *ctx) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  (void)ctx;
  gfx_rect(tela, 0, GFX_AMBIENTE, 0, 0, 0, 0, 1, 1, 1, nv_ambiente_forca);
}

static int ambPreparar(void) {
  if (ambFbo) return 1;
  if (ambFalhou) return 0;
  // FOUR SMALL FRAMES, in rotation: the bake of one frame writes into the one that was NOT read in the
  // previous frames (see ambAssar).
  if (!ambCriarAlvos(ambTexPar, ambFboPar, AMB_N)) {
    printf("[cor] luz imersiva sem quadro pequeno (fbo incompleto): desenho direto\n");
    ambFbo = ambTex = 0; ambFalhou = 1;
    return 0;
  }
  ambLado = 0; ambTex = ambTexPar[0]; ambFbo = ambFboPar[0];
  memset(ambChave, 0, sizeof ambChave);
  ambChave[0] = -1.0f;
  return 1;
}

static void ambAssar(void) {
  float k[20];
  int i, j, n = 0;
  k[n++] = floorf(nv_tempo_viva * 12.0f);
  k[n++] = nv_ambiente_forca;
  k[n++] = NV_COR_FUNDO_R; k[n++] = NV_COR_FUNDO_G; k[n++] = NV_COR_FUNDO_B;
  for (i = 0; i < 4; i++) for (j = 0; j < 3; j++) k[n++] = nv_ambiente_viva[i][j];
  if (!memcmp(k, ambChave, sizeof(float) * (size_t)n)) return;
  memcpy(ambChave, k, sizeof(float) * (size_t)n);
  // IT ALTERNATES THE TARGET: the GPU may still be reading the bake of the previous frame (the art on top
  // of it) when this new one begins; writing into the SAME target forces the driver to wait for that drawing
  // to finish before baking.
  ambLado = (ambLado + 1) % AMB_N; ambTex = ambTexPar[ambLado]; ambFbo = ambFboPar[ambLado];
  gfx_n_assados++;
  ambAssarEm(ambFbo, ambPintarLuz, NULL);
}

void gfx_ambiente_preparar(void) {
  if (nv_ambiente_forca <= 0.003f || efeitosMinimos || snapAtivo || !ambPreparar()) return;
  ambAssar();
}

void gfx_ambiente(float alfa) {
  float a = nv_ambiente_forca * alfa;
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  // Minimal effects: one full screen fewer per frame; the clear already paints the background.
  if (a <= 0.003f || efeitosMinimos) return;
  // Inside a snapshot (another active FBO) or with no FBO: the old path.
  if (snapAtivo || !ambPreparar() || ambChave[0] < 0.0f) {
    gfx_ambiente_descarregar();
    { ESC_REAL_INI();
      gfx_rect(tela, 0, GFX_AMBIENTE, 0, 0, 0, 0, 1, 1, 1, a);
      ESC_REAL_FIM(); }
    return;
  }
  // The request from main.c (alpha 1, right after the clear): it stays pending until the first drawing
  // decides (see gfx_rect). The screen is only the clear up to here.
  if (alfa >= 0.999f && gfx_opacidade_grupo >= 0.999f && !ambPendente) {
    ambPendente = 1; ambPendAlfa = alfa; ambIntacta = 1;
    ambPendTex = ambTex; ambPendPont = 0; ambFonte = ambTex;
    return;
  }
  gfx_ambiente_descarregar();
  ambPendTex = ambTex; ambPendPont = 0;
  ambPintar(alfa);
}
// THE DEFERRED FULL-SCREEN BACKGROUND (gfx.h). Same regime as the pending light: the first drawing decides
// whether the background is painted before it, read through the uAmb of the art, or carried along with a
// full-screen color veil.
int gfx_luz_canal_adiar(GLuint tex, int pontilhar) {
  if (!tex || snapAtivo || miniAtiva || recorteAtivo || giroOn || dinPendente ||
      gfx_opacidade_grupo < 0.999f) return 0;
  // An opaque full-screen background: the light that was pending would not appear.
  ambPendente = 1; ambPendAlfa = 1.0f; ambIntacta = 1;
  ambPendTex = tex; ambPendPont = pontilhar ? 1 : 0; ambFonte = tex;
  return 1;
}
static void ambPintarVeu(float cr, float cg, float cb, float va) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  float aspAnt = gfx_tex_aspect_atual, deslAnt = gfx_desliza_atual,
        coverAnt = gfx_card_forcar_cover_atual, g = gfx_opacidade_grupo;
  int bl = blendLigado;
  ESC_REAL_INI();
  gfx_desliza_atual = 0.0f; gfx_card_forcar_cover_atual = 0.0f; gfx_tex_aspect_atual = 0.0f;
  gfx_opacidade_grupo = 1.0f;
  gfxBlend(0);
  gfx_rect(tela, ambPendTex, GFX_SNAP, va, ambPendPont ? 1.0f : 0.0f, 1.0f, 0.0f, cr, cg, cb, 1.0f);
  gfxBlend(bl);
  ambIntacta = 0;   // the screen is now the background WITH the veil, not the source
  gfx_opacidade_grupo = g;
  gfx_tex_aspect_atual = aspAnt; gfx_desliza_atual = deslAnt;
  gfx_card_forcar_cover_atual = coverAnt;
  ESC_REAL_FIM();
}
static void ambPintar(float alfa) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  // THE STATE OF THE CALLER'S DRAWING COMES BACK AS IT WAS. With the pending light
  // (gfx_ambiente_descarregar), this quad is painted FROM INSIDE the gfx_rect of the first drawing of the
  // frame: the highlight of the Padrao (GFX_VITRINE), which had already set the texture aspect in
  // gfx_tex_aspect_atual. Zeroing it here without restoring sent uTexAsp = 0 to the art: no cover, the
  // whole image stretched across the 1920x528 band (owner, 01/10/2026, C9 with the "Dinamica imersiva";
  // circles became ellipses in tests/homelayouts_shot).
  float aspAnt = gfx_tex_aspect_atual, deslAnt = gfx_desliza_atual,
        coverAnt = gfx_card_forcar_cover_atual;
  ESC_REAL_INI();
  gfx_desliza_atual = 0.0f; gfx_card_forcar_cover_atual = 0.0f;
  // The bake lives in gfx_ambiente_preparar, BEFORE the clear of the screen: switching target with the
  // screen already cleared forces the tile GPU to write and reread the screen.
  // (Measured on the C9: that was not what cost it; it was the blend, below; but the right place to switch
  // target is still before the clear.)
  gfx_tex_aspect_atual = 0.0f;
  // OPAQUE WITHOUT BLENDING when the caller is the clear of main.c (alpha 1): the bake already brings the
  // background underneath, so it REPLACES the clear and the GPU does not need to read the screen to blend.
  // MEASURED on the C9: the same quad with blending cost enough for the idle home to drop from 60 to 48 fps.
  if (alfa >= 0.999f && gfx_opacidade_grupo >= 0.999f) {
    int intacta = ambIntacta;
    gfxBlend(0);
    gfx_rect(tela, ambPendTex, GFX_SNAP, 0, ambPendPont ? 1.0f : 0.0f, 1.0f, 0.0f, 0, 0, 0, 1.0f);
    gfxBlend(1);
    // Light painted over the clear is still "only the light": the highlight that comes after can still blend
    // with it through uAmb.
    ambIntacta = intacta;
    if (intacta) ambFonte = ambPendTex;
  } else {
    gfx_rect(tela, ambPendTex, GFX_SNAP, 0, ambPendPont ? 1.0f : 0.0f, 1.0f, 0.0f, 0, 0, 0, alfa);
  }
  gfx_tex_aspect_atual = aspAnt; gfx_desliza_atual = deslAnt;
  gfx_card_forcar_cover_atual = coverAnt;
  ESC_REAL_FIM();
}
// --- HOME DYNAMIC BACKGROUND ---------------------------------------------------
//
// COLOR ONLY. The old background baked the title art blurred at 160x90 (four passes per change, plus a
// full-screen quad with a texture read and, in the dissolve, a SECOND full-screen quad with blending) and
// cost too much on the C9. Now it is a single OPAQUE quad, without blending and without texture: a vertical
// gradient of ONE color (the one of the title in focus, crossed on the CPU by home.c). Nothing is baked,
// nothing is decoded, no FBO.
// DEFERRED: the request stays pending until the first drawing of the frame (see GFX_VITRINE_DIN in gfx_rect).
// The background is opaque and full-screen, so the pending light under it would not appear in any pixel.
void gfx_fundo_din_desenhar(const float topo[3], float queda) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  if (!snapAtivo && !miniAtiva && !recorteAtivo && !giroOn && gfx_opacidade_grupo >= 0.999f) {
    dinDescarregar();
    dinPend[0] = topo[0]; dinPend[1] = topo[1]; dinPend[2] = topo[2]; dinPend[3] = queda;
    dinPendente = 1;
    ambPendente = 0; ambIntacta = 0;
    // Deferred to the end of the frame (see dinAdiado): only while the screen is still empty and the window has
    // a real alpha channel. Without alpha (reserve EGL RGB888 or RGB565, main.c) ONE_MINUS_DST_ALPHA always reads
    // 0 and the gradient would never appear: the old path stays.
    // #318: it stays on. The Xiaomi from the report was on layout 0 (without the Dynamic background) and was fixed
    // with teste-318.1 in the same way; what was switched off for good were the discard (gpunivel.c) and gputempo.
    if (dinAdiadoOk < 0) {
#ifdef NV_ANDROID
      GLint fboAnt = fboLigado(), bitsA = 0;
      if (fboAnt) glBindFramebuffer(GL_FRAMEBUFFER, 0);
      glGetIntegerv(GL_ALPHA_BITS, &bitsA);
      if (fboAnt) glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fboAnt);
      dinAdiadoOk = bitsA >= 8;
      printf("[fundo-din] adiado para o fim do quadro: %s (alfa da janela %d bits)\n",
             dinAdiadoOk ? "sim" : "nao", (int)bitsA);
#else
      dinAdiadoOk = 0;
      printf("[fundo-din] adiado para o fim do quadro: nao\n");
#endif
    }
    dinAdiado = dinAdiadoOk && gfx_n_rect == 0 && !gfx_modos_desligados;
    if (dinAdiado) {
      GFX_OUTRO_INI();
      glClearColor(0.0f, 0.0f, 0.0f, 0.0f);   // alfa 0: a cobertura comeca vazia
      glClear(GL_COLOR_BUFFER_BIT);
      GFX_OUTRO_FIM();
      dinNOp = 0;
    }
    return;
  }
  gfx_tex_aspect_atual = 0.0f;
  ESC_REAL_INI();
  gfxBlend(0);   // replaces the clear: the GPU does not read the screen to blend
  gfx_rect(tela, 0, GFX_FUNDO_DIN, queda, 0, 0, 0.0f, topo[0], topo[1], topo[2], 1.0f);
  gfxBlend(1);
  ESC_REAL_FIM();
}
// The pending background (dinPend) from `y0` (fraction of the height) down to the base: the same full-screen
// quad with uSub, so the gradient is the same pixel as the whole one. Without scissor and with the state of
// whoever triggered it restored.
static void dinPintar(float y0) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  float aspAnt = gfx_tex_aspect_atual, deslAnt = gfx_desliza_atual, g = gfx_opacidade_grupo, sub[4];
  int bl = blendLigado, rec = recorteAtivo;
  if (y0 >= 1.0f) return;
  ESC_REAL_INI();
  if (rec) { glDisable(GL_SCISSOR_TEST); recorteAtivo = 0; }
  memcpy(sub, subAtual, sizeof sub);
  subAtual[0] = 0.0f; subAtual[1] = y0 > 0.0f ? y0 : 0.0f; subAtual[2] = 1.0f; subAtual[3] = 1.0f;
  gfx_tex_aspect_atual = 0.0f; gfx_desliza_atual = 0.0f; gfx_opacidade_grupo = 1.0f;
  gfxBlend(0);
  gfx_rect(tela, 0, GFX_FUNDO_DIN, dinPend[3], 0, 0, 0.0f, dinPend[0], dinPend[1], dinPend[2], 1.0f);
  gfxBlend(bl);
  memcpy(subAtual, sub, sizeof sub);
  gfx_tex_aspect_atual = aspAnt; gfx_desliza_atual = deslAnt; gfx_opacidade_grupo = g;
  if (rec) { glEnable(GL_SCISSOR_TEST); recorteAtivo = 1; }
  ESC_REAL_FIM();
}
static void dinDescarregar(void) {
  if (!dinPendente) return;
  dinPendente = 0;
  if (dinAdiado) { dinAdiado = 0; dinResolverAdiado(); return; }
  dinPintar(0.0f);
}
// The deferred background, underneath what was already painted (see dinAdiado): blends with
// (ONE_MINUS_DST_ALPHA, ONE), only on the complement of the opaque rectangles. The complement comes out in
// horizontal bands between the edges of the rectangles; in each band, the gaps between the intervals (sorted
// and merged) become a piece of the SAME full-screen quad (uSub), so the gradient is the same pixel.
static int dinCmpF(const void *a, const void *b) {
  float x = *(const float *)a, y = *(const float *)b;
  return x < y ? -1 : x > y;
}
static void dinQuad(float x0, float y0, float x1, float y1) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  if (x1 - x0 < 0.5f || y1 - y0 < 0.5f) return;
  subAtual[0] = x0 / NV_TELA_W; subAtual[1] = y0 / NV_TELA_H;
  subAtual[2] = x1 / NV_TELA_W; subAtual[3] = y1 / NV_TELA_H;
  gfx_rect(tela, 0, GFX_FUNDO_DIN, dinPend[3], 0, 0, 0.0f, dinPend[0], dinPend[1], dinPend[2], 1.0f);
}
static void dinResolverAdiado(void) {
  float aspAnt = gfx_tex_aspect_atual, deslAnt = gfx_desliza_atual, g = gfx_opacidade_grupo, sub[4];
  float ys[2 * DIN_NOP + 2];
  int bl = blendLigado, rec = recorteAtivo, ny = 0, i, k;
  ESC_REAL_INI();
  if (rec) { glDisable(GL_SCISSOR_TEST); recorteAtivo = 0; }
  memcpy(sub, subAtual, sizeof sub);
  gfx_tex_aspect_atual = 0.0f; gfx_desliza_atual = 0.0f; gfx_opacidade_grupo = 1.0f;
  gfxBlend(1);
  glBlendFuncSeparate(GL_ONE_MINUS_DST_ALPHA, GL_ONE, GL_ONE_MINUS_DST_ALPHA, GL_ONE);
  ys[ny++] = 0.0f; ys[ny++] = NV_TELA_H;
  for (i = 0; i < dinNOp; i++) {
    float a = dinOp[i].y, b = dinOp[i].y + dinOp[i].h;
    if (a > 0.0f && a < NV_TELA_H) ys[ny++] = a;
    if (b > 0.0f && b < NV_TELA_H) ys[ny++] = b;
  }
  qsort(ys, (size_t)ny, sizeof ys[0], dinCmpF);
  for (k = 0; k + 1 < ny; k++) {
    float y0 = ys[k], y1 = ys[k + 1], x = 0.0f;
    float xs[DIN_NOP][2]; int nx = 0;
    if (y1 - y0 < 0.5f) continue;
    for (i = 0; i < dinNOp; i++)
      if (dinOp[i].y <= y0 + 0.01f && dinOp[i].y + dinOp[i].h >= y1 - 0.01f) {
        float a = dinOp[i].x, b = dinOp[i].x + dinOp[i].w;
        if (a < 0.0f) a = 0.0f;
        if (b > NV_TELA_W) b = NV_TELA_W;
        if (b > a) { xs[nx][0] = a; xs[nx][1] = b; nx++; }
      }
    // ordena por x0 (insercao: poucos por faixa) e varre os vaos
    for (i = 1; i < nx; i++) {
      float t0 = xs[i][0], t1 = xs[i][1]; int j = i - 1;
      while (j >= 0 && xs[j][0] > t0) { xs[j + 1][0] = xs[j][0]; xs[j + 1][1] = xs[j][1]; j--; }
      xs[j + 1][0] = t0; xs[j + 1][1] = t1;
    }
    for (i = 0; i < nx; i++) {
      if (xs[i][0] > x) dinQuad(x, y0, xs[i][0], y1);
      if (xs[i][1] > x) x = xs[i][1];
    }
    if (x < NV_TELA_W) dinQuad(x, y0, NV_TELA_W, y1);
  }
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  // ALPHA 1 UNDER THE POSTERS (#318). Outside them the gradient (alpha 1) has already closed the alpha at 1;
  // inside, the alpha is what the poster left, and an "opaque" poster with aArte 0.999 or art with transparency
  // would leave alpha < 1 on a TRANSLUCENT surface (NuvioActivity: PixelFormat.TRANSLUCENT, media overlay), and
  // the compositor would show what is behind it. A clear of the alpha only, with scissor, on each rectangle: no
  // shaded fragment, the RGB (already premultiplied over black) stays the same. No hole lives there: the two holes
  // resolve the background before opening the gap (gfx_furo, gfx_furo_raio).
  if (dinNOp > 0) {
    float ex = (float)telaW / NV_TELA_W, ey = (float)telaH / NV_TELA_H;
    glEnable(GL_SCISSOR_TEST);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    for (i = 0; i < dinNOp; i++) {
      int x0 = (int)floorf(dinOp[i].x * ex + 0.5f), x1 = (int)floorf((dinOp[i].x + dinOp[i].w) * ex + 0.5f);
      int y0 = (int)floorf((NV_TELA_H - (dinOp[i].y + dinOp[i].h)) * ey + 0.5f);
      int y1 = (int)floorf((NV_TELA_H - dinOp[i].y) * ey + 0.5f);
      if (x1 <= x0 || y1 <= y0) continue;
      glScissor(x0, y0, x1 - x0, y1 - y0);
      glClear(GL_COLOR_BUFFER_BIT);
    }
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (rec) glScissor(recorteBox[0], recorteBox[1], recorteBox[2], recorteBox[3]);
    else glDisable(GL_SCISSOR_TEST);
  }
  gfxBlend(bl);
  memcpy(subAtual, sub, sizeof sub);
  gfx_tex_aspect_atual = aspAnt; gfx_desliza_atual = deslAnt; gfx_opacidade_grupo = g;
  if (rec) { glEnable(GL_SCISSOR_TEST); recorteAtivo = 1; }
  dinNOp = 0;
  ESC_REAL_FIM();
}
// AN OPAQUE POSTER over the deferred background (see dinAdiado): it keeps two rectangles in a cross, 1 px
// inward and without the corners (radius + 1 px), so that the edge ramp of the SDF and the rounded corners
// keep seeing the background. With the scissor active it keeps only the visible part. No GL call.
void gfx_mascara_opaca(GfxRect r, float raioPx) {
  float c = (raioPx > 0.0f ? raioPx : 0.0f) + 1.0f;
  GfxRect a, b;
  if (!dinPendente || !dinAdiado || miniAtiva || snapAtivo || giroOn || escAtiva != 1.0f ||
      gfx_opacidade_grupo < 0.999f) return;
  if (r.w < 2.0f * c + 4.0f || r.h < 2.0f * c + 4.0f || dinNOp + 2 > DIN_NOP) return;
  a = (GfxRect){ r.x + c, r.y + 1.0f, r.w - 2.0f * c, r.h - 2.0f };
  b = (GfxRect){ r.x + 1.0f, r.y + c, r.w - 2.0f, r.h - 2.0f * c };
  if (recorteAtivo) {
    // recorteBox is in pixels of the buffer, origin at the bottom: it goes back to layout.
    float ex = (float)telaW / NV_TELA_W, ey = (float)telaH / NV_TELA_H;
    GfxRect rc = { (float)recorteBox[0] / ex, NV_TELA_H - (float)(recorteBox[1] + recorteBox[3]) / ey,
                   (float)recorteBox[2] / ex, (float)recorteBox[3] / ey };
    GfxRect t[2] = { a, b };
    int i;
    for (i = 0; i < 2; i++) {
      float x0 = t[i].x > rc.x ? t[i].x : rc.x;
      float y0 = t[i].y > rc.y ? t[i].y : rc.y;
      float x1 = t[i].x + t[i].w < rc.x + rc.w ? t[i].x + t[i].w : rc.x + rc.w;
      float y1 = t[i].y + t[i].h < rc.y + rc.h ? t[i].y + t[i].h : rc.y + rc.h;
      if (x1 > x0 && y1 > y0) dinOp[dinNOp++] = (GfxRect){ x0, y0, x1 - x0, y1 - y0 };
    }
    return;
  }
  dinOp[dinNOp++] = a;
  dinOp[dinNOp++] = b;
}

// LARGE OPAQUE PANEL (the solid core of the Settings islands, without glass): the interior is a glClear
// scissored to the exact color (mixing with alpha 1 returns the same color and alpha 1), and only the edge
// band goes through the shader, in up to four uSub pieces of the SAME rect (the same pixel as the whole
// drawing, as in gfx_sombra_vazada). On the owner's C9 the core of the island (0.82 screen) was the largest
// BLENDED layer per frame in the Settings. Without the conditions, the usual gfx_cor.
void gfx_cor_painel(GfxRect r, float raio, float cr, float cg, float cb, float ca) {
  GfxRect r0 = r;   // gfx_cor/gfx_rect aplicam a transformacao e a escala sozinhos
  float m, sub[4], ex, ey, area, x0, y0, x1, y1;
  int sx0, sy0, sx1, sy1;
  if (r.w <= 0.0f || r.h <= 0.0f) return;
  GFX_TR_RECT(r.x, r.y, r.w, r.h);
  if (escAtiva != 1.0f) { r.x *= escAtiva; r.y *= escAtiva; r.w *= escAtiva; r.h *= escAtiva; }
  m = raio * r.h + 2.0f;
  if (raio <= 0.0f || ca * gfx_opacidade_grupo != 1.0f || snapAtivo || miniAtiva || giroOn ||
      gfxTr.on || gfxDeslX != 0.0f || gfxDeslY != 0.0f || recorteAtivo || progs[GFX_COR].sub < 0 ||
      (nv_grad_ativo && cr == nv_acento_viva[0] && cg == nv_acento_viva[1] && cb == nv_acento_viva[2]) ||
      gfx_osd_mult < 0.999f || gfx_hdr_ui < 0.999f ||
      r.w - 2.0f * m < 64.0f || r.h - 2.0f * m < 64.0f) {
    gfx_cor(r0, raio, cr, cg, cb, ca);
    return;
  }
  // The clear and the bands only meet without a gap when the core is aligned to pixels.
  ex = (float)telaW / NV_TELA_W; ey = (float)telaH / NV_TELA_H;
  x0 = (r.x + m) * ex; x1 = (r.x + r.w - m) * ex;
  y0 = (NV_TELA_H - (r.y + r.h - m)) * ey;
  y1 = (NV_TELA_H - (r.y + m)) * ey;
  sx0 = (int)floorf(x0 + 0.5f); sx1 = (int)floorf(x1 + 0.5f);
  sy0 = (int)floorf(y0 + 0.5f); sy1 = (int)floorf(y1 + 0.5f);
  if (x0 != sx0 || x1 != sx1 || y0 != sy0 || y1 != sy1 || sx1 <= sx0 || sy1 <= sy0) {
    gfx_cor(r0, raio, cr, cg, cb, ca);
    return;
  }
  dinDescarregar();
  if (ambPendente) gfx_ambiente_descarregar();   // o clear do miolo cobriria o fundo
  // the interior: clear in the panel color
  { float cc[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, cc);
    glEnable(GL_SCISSOR_TEST);
    glScissor(sx0, sy0, sx1 - sx0, sy1 - sy0);
    glClearColor(cr, cg, cb, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glClearColor(cc[0], cc[1], cc[2], cc[3]);
    glDisable(GL_SCISSOR_TEST); }
  area = ((r.w - 2.0f * m) * (r.h - 2.0f * m)) / (NV_TELA_W * NV_TELA_H);
  gfx_fill += area; gfx_fill_modo[GFX_COR] += area;
  if (area >= 0.5f) gfx_n_cheio++;
  ambIntacta = 0;
  // the edge band, in pieces of the same rect
  memcpy(sub, subAtual, sizeof sub);
  { // uSub counts from the top, like the rect.
    const float f[4][4] = {
      { 0, 0, 1, m / r.h }, { 0, 1 - m / r.h, 1, 1 },
      { 0, m / r.h, m / r.w, 1 - m / r.h }, { 1 - m / r.w, m / r.h, 1, 1 - m / r.h } };
    int k;
    for (k = 0; k < 4; k++) {
      memcpy(subAtual, f[k], sizeof subAtual);
      gfx_rect(r0, 0, GFX_COR, 0, 0, 0, raio, cr, cg, cb, ca);
    }
    subAtual[0] = subAtual[1] = 0.0f; subAtual[2] = subAtual[3] = 1.0f; }
}

// Casa (2026-12-18): gfx_anel and gfx_anel_luz share the ring; `luz` turns on the Liquid Glass rim gradient.
static void anelModo(GfxRect r, float raio, float esp, float luz,
                     float cr, float cg, float cb, float ca);
void gfx_anel(GfxRect r, float raio, float esp,
              float cr, float cg, float cb, float ca) {
  anelModo(r, raio, esp, 0.0f, cr, cg, cb, ca);
}
// Casa (2026-12-18): white ring with the Liquid Glass 135-degree gradient (see the GFX_ANEL shader); the peak alpha is 0.95 * ca.
void gfx_anel_luz(GfxRect r, float raio, float esp, float ca) {
  anelModo(r, raio, esp, 1.0f, 1.0f, 1.0f, 1.0f, ca);
}
static void anelModo(GfxRect r, float raio, float esp, float luz,
                     float cr, float cg, float cb, float ca) {
  if (r.h <= 0.0f || esp <= 0.0f) return;
  // A ring has no fill: past max(corner, stroke) + 2 px inside the rect the
  // shader writes alpha 0. Large rings draw only the four border strips (same
  // rect, other uSub, so each fragment is identical to the whole draw). Only
  // the corners need the radius; between them the edges are stroke + 2 thick.
  { float m = (raio * r.h > esp ? raio * r.h : esp) + 2.0f, e = esp + 2.0f;
    if (r.w * r.h >= 40000.0f && r.w > 4.0f * m && r.h > 4.0f * m && progs[GFX_ANEL].sub >= 0) {
      float x0 = m / r.w, x1 = 1.0f - x0, y0 = m / r.h, y1 = 1.0f - y0;
      float ex = e / r.w, ey = e / r.h;
      const float f[8][4] = { { 0, 0, x0, y0 }, { x1, 0, 1, y0 }, { 0, y1, x0, 1 }, { x1, y1, 1, 1 },
                              { x0, 0, x1, ey }, { x0, 1 - ey, x1, 1 },
                              { 0, y0, ex, y1 }, { 1 - ex, y0, 1, y1 } };
      int k;
      if (ambPendente) gfx_ambiente_descarregar();   // keeps a deferred Dynamic background deferred
      for (k = 0; k < 8; k++) {
        memcpy(subAtual, f[k], sizeof subAtual);
        gfx_rect(r, 0, GFX_ANEL, luz, esp / r.h, 0, raio, cr, cg, cb, ca);
      }
      subAtual[0] = subAtual[1] = 0.0f; subAtual[2] = subAtual[3] = 1.0f;
      return;
    } }
  gfx_rect(r, 0, GFX_ANEL, luz, esp / r.h, 0, raio, cr, cg, cb, ca);
}
void gfx_arco(GfxRect r, float esp, float ini, float frac,
              float cr, float cg, float cb, float ca) {
  if (r.h <= 0.0f || frac <= 0.0f) return;
  gfx_desliza_atual = ini;
  gfx_rect(r, 0, GFX_ANEL, 0, esp / r.h, frac >= 0.999f ? 0.0f : -frac, 0.5f, cr, cg, cb, ca);
  gfx_desliza_atual = 0.0f;
}
// CONCENTRIC: the rect grows g = slack + thickness on each side and the radius in pixels grows the SAME g.
// With the normalized radius copied from the piece (the common mistake), the corner of the ring comes out
// tighter than the piece's, and the gap between the two thickens on the diagonal, or thins when the piece is
// rounder than the ring.
void gfx_anel_fora(GfxRect peca, float raio, float folga, float esp,
                   float cr, float cg, float cb, float ca) {
  float g = folga + esp;
  GfxRect r = { peca.x - g, peca.y - g, peca.w + 2.0f * g, peca.h + 2.0f * g };
  if (peca.h <= 0.0f) return;
  gfx_anel(r, (raio * peca.h + g) / r.h, esp, cr, cg, cb, ca);
}
void gfx_cartao_foco_vidro(GfxRect r, float raio, float foco, float alfa,
                           float cr, float cg, float cb) {
  float f, luminancia, lavagem, baseR, baseG, baseB;
  GfxRect halo;
  if (r.w <= 0.0f || r.h <= 0.0f || alfa <= 0.001f) return;
  f = foco < 0.0f ? 0.0f : (foco > 1.0f ? 1.0f : foco);
  if (ajustes_vidro()) {   // vidro: superficie fina + contorno branco, sem mancha
    gfx_vidro_painel(r, raio, 0.45f, alfa);
    if (f > 0.01f) gfx_anel(r, raio, 3.0f, cr, cg, cb, 0.96f * f * alfa);
    return;
  }
  luminancia = cr * 0.2126f + cg * 0.7152f + cb * 0.0722f;
  lavagem = 0.29f * (1.0f - 0.48f * (luminancia > 0.65f ? (luminancia - 0.65f) / 0.35f : 0.0f));
  baseR = 0.057f + cr * 0.028f;
  baseG = 0.062f + cg * 0.028f;
  baseB = 0.078f + cb * 0.032f;
  if (f > 0.001f) {
    float folga = 0.38f;
    halo.x = r.x - r.h * folga;
    halo.y = r.y - r.h * folga;
    halo.w = r.w + r.h * folga * 2.0f;
    halo.h = r.h * (1.0f + folga * 2.0f);
    gfx_rect(halo, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f,
             cr, cg, cb, 0.44f * f * alfa);
  }
  // O fundo deixa transparecer o painel de tras; duas passadas leves criam a
  // lavagem de cor e a reflexao larga de vidro sem contorno nem degraus.
  gfx_cor(r, raio, baseR, baseG, baseB, alfa * (0.93f - 0.08f * f));
  if (f > 0.001f) {
    gfx_rect(r, 0, GFX_VEU_CARD, 0, 0, 0, raio,
             cr, cg, cb, lavagem * f * alfa);
    gfx_brilho_topo(r, raio, 0.38f, 0.88f, 0.92f, 1.0f, 0.13f * f * alfa);
  }
}
// Glass core color: 0.16 is one step ABOVE the dark page background, not black: over #0D0D0D a black core
// disappears and only the rim is left.
#define VIDRO_MIOLO 0.16f
static float vidroTom(float cinza);
// GLASS WITHOUT OUTLINE (owner, 29-30/09: "tirar o contorno", "bem glass mesmo"). The 1.5 px line made
// each component read as a drawn box; the separation comes from the translucent core and, on focus, from
// the rim in the highlight color.
// THE GLASS: port of the glass pipeline of PlxNative (github.com/GLinnik21/plx-native, commit 9d2777fe;
// GPL-3.0-or-later, Copyright (c) 2026 Gleb Linnik and contributors; see docs/CREDITS.md). From
// rust-modules/gfx/src/gfx.rs: the capture of the region behind the surfaces (glCopyTexSubImage2D,
// BLUR_REACH 68 and the 20 slack of BLUR_MARGIN), two halving reductions, the 4-sample Kawase of
// shaders/fs_blur.frag at 1/4 (BLUR_TAPS 0.35 and 0.75 texel) and the step up to 1/2 (BLUR_UP_TAP 1.25 texel
// of the target), 5 passes in all, and the TPDF dither tile (noise_tex, lowbias32). From shaders/fs_glass.frag:
// the body of GFX_VIDRO. From here: the targets in screen coordinates (vAmb reads the backdrop without
// counting), reuse between frames through the hash of the drawings (vidroDesenho) and the flat path.
//
// THE OLD FROST read the 320x180 light of the title's PALETTE, not what is behind the panel: with a green
// title the glass over gray came out green (owner, 14/10: "o glass UI no frost ta tendo aberracao de cor,
// ficando meio verde"). Now the source is the screen itself (tests/vidro_neutro.sh).
//
// WITH LIVE VIDEO UNDERNEATH the screen is not the background (the video plane sits behind it, through the
// alpha 0 of the hole): the player signals it per frame and the glass comes out flat.
#define VID_ALCANCE 68.0f   // BLUR_REACH: how far the lens and the blur read outside the glass
#define VID_FOLGA 64.0f     // slack around last frame's glass regions (scroll per frame)
#define VID_RUIDO_N 256
static GLuint vidGrab, vidH2, vidH2Fbo, vidQa, vidQaFbo, vidQb, vidQbFbo, vidRuido, vidProg;
static GLuint vidSlot[VID_NSLOTS], vidSlotFbo[VID_NSLOTS], vidFundo, vidFundoFbo;
static float vidroSlotReg[VID_NSLOTS][4];
static GLint vidLocR, vidLocT, vidLocO;
static int vidW, vidH, vidFalhou;
// Blur budget: the half-res target never exceeds 960x540 (the 1080p chain), so
// a 4K screen pays the 1080p fill and blurs the same in layout units.
static int vidBw, vidBh;
void gfx_vidro_fosco_bloquear(void) { foscoBloq = 1; }
// A full-screen veil was just drawn over the glasses so far: they are now plain
// backdrop, so a modal island over them frosts instead of going flat.
void gfx_vidro_cobrir(void) { vidroNVidros = 0; }
int gfx_vidro_com_fonte, gfx_vidro_chapados;

// GLASS GOVERNOR ("Qualidade do vidro" = Automatica). Frames are counted in
// windows of GOV_JANELA frames that drew blurred glass; a window is janky when
// >= 20% of its frames took over 1.5x the target frame time. GOV_SEGUIDAS janky
// windows in a row start ONE trial: the glass drops to smoked glass for a window.
// If the mean frame time improves (< 80% of the janky one) the drop stays until
// the app restarts; if not, the glass was not the cost (a slow TV is slow with or
// without it): the frost comes back and the governor stops for the session.
// Only equivalent workloads are compared: every frame carries a signature (how
// many glasses, how much glass area). A window whose frames mix signatures says
// nothing; consecutive janky windows must share one signature; a trial window must
// match the baseline's. A trial that was interrupted by a scene change is dropped
// (frost back, no verdict): at most one trial, so the governor stops too.
#define GOV_JANELA 150
#define GOV_SEGUIDAS 4
int gfx_vidro_area;   // glass area (px^2) drawn this frame
static int govN, govLentos, govSeguidas, vidroDegradou, govProva, govFim, govSig, govSigBase, govDifere;
static double govSoma, govBase;
int gfx_vidro_degradado(void) { return vidroDegradou; }
void gfx_vidro_governar_zerar(void) { govN = govLentos = govSeguidas = vidroDegradou = govProva = govFim = govSig = govSigBase = govDifere = 0; govSoma = govBase = 0.0; }   // tests
static int govAssinatura(void) {
  int a = gfx_vidro_area / 250000;
  return (gfx_vidro_com_fonte + gfx_vidro_chapados) * 64 + (a > 63 ? 63 : a);
}
void gfx_vidro_governar(double ms, double alvo_ms) {
  int sig, comparavel;
  if (govFim || ajustes_vidro_qualidade() != 0) return;
  if (govProva ? gfx_vidro_chapados <= 0 : (vidroDegradou || gfx_vidro_com_fonte <= 0)) return;
  sig = govAssinatura();
  if (govN == 0) govSig = sig; else govDifere += sig != govSig;
  govN++; govSoma += ms; govLentos += ms > alvo_ms * 1.5;
  if (govN < GOV_JANELA) return;
  comparavel = govDifere <= GOV_JANELA / 10;
  if (govProva) {
    double m = govSoma / govN;
    govProva = 0;
    if (!comparavel || govSig != govSigBase) {
      vidroDegradou = 0; govSeguidas = 0; govFim = 1;
      printf("[vidro] governador: prova interrompida (carga mudou), frost de volta, sem nova prova\n");
    } else {
      govFim = 1; vidroDegradou = m < govBase * 0.8;
      printf("[vidro] governador: prova %.1f ms (frost %.1f ms) -> %s\n", m, govBase, vidroDegradou ? "desempenho" : "frost mantido");
    }
  } else if (!comparavel) {
    govSeguidas = 0;
  } else {
    if (govSig != govSigBase) govSeguidas = 0;
    govSigBase = govSig;
    govSeguidas = govLentos * 5 >= govN ? govSeguidas + 1 : 0;
    govBase = govSoma / govN;
    if (govSeguidas >= GOV_SEGUIDAS) { vidroDegradou = govProva = 1; printf("[vidro] governador: prova do desempenho\n"); }
  }
  govN = govLentos = govDifere = 0; govSoma = 0.0;
}

static const char *VID_VS =
  NV_GLSL_PREFIXO
  "#define NV_HP highp\n"
  "attribute vec2 aPos;\n"
  "uniform NV_HP vec4 uR;\n"
  "varying NV_HP vec2 vC;\n"
  "void main(){ vC = mix(uR.xy, uR.zw, aPos); gl_Position = vec4(vC * 2.0 - 1.0, 0.0, 1.0); }\n";
static const char *VID_FS =
  NV_GLSL_PREFIXO
  "#ifdef GL_FRAGMENT_PRECISION_HIGH\n#define NV_HP highp\n#else\n#define NV_HP mediump\n#endif\n"
  "varying NV_HP vec2 vC;\n"
  "uniform sampler2D uT;\n"
  "uniform NV_HP vec2 uO;\n"
  "void main(){\n"
  "  vec4 c = texture2D(uT, vC + vec2( uO.x,  uO.y));\n"
  "  c += texture2D(uT, vC + vec2(-uO.x,  uO.y));\n"
  "  c += texture2D(uT, vC + vec2( uO.x, -uO.y));\n"
  "  c += texture2D(uT, vC + vec2(-uO.x, -uO.y));\n"
  "  gl_FragColor = c * 0.25;\n"
  "}\n";

static void vidLiberar(void) {
  GLuint t[5] = { vidGrab, vidH2, vidQa, vidQb, vidRuido }, f[3] = { vidH2Fbo, vidQaFbo, vidQbFbo };
  glDeleteTextures(5, t); glDeleteFramebuffers(3, f);
  vidGrab = vidH2 = vidQa = vidQb = vidRuido = vidH2Fbo = vidQaFbo = vidQbFbo = 0;
  if (vidProg) glDeleteProgram(vidProg);
  vidProg = 0; vidW = vidH = 0;
  glDeleteTextures(VID_NSLOTS, vidSlot); glDeleteFramebuffers(VID_NSLOTS, vidSlotFbo);
  memset(vidSlot, 0, sizeof vidSlot); memset(vidSlotFbo, 0, sizeof vidSlotFbo);
  memset(vidroSlotValido, 0, sizeof vidroSlotValido);
  glDeleteTextures(1, &vidFundo); glDeleteFramebuffers(1, &vidFundoFbo);
  vidFundo = vidFundoFbo = 0; fundoValido = 0;
  gfx_tex_esquecer(0);
}
static GLuint vidTex(int w, int h, GLenum fmt) {
  GLuint t = 0;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, fmt, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  return t;
}
// Render target: GL_RGB, the format the C9 draws correctly (ambCriarAlvos); RGBA only if the RGB does not
// complete the FBO.
static int vidAlvo(GLuint *t, GLuint *f, int w, int h) {
  static const GLenum fmt[2] = { GL_RGB, GL_RGBA };
  int i;
  for (i = 0; i < 2; i++) {
    *t = vidTex(w, h, fmt[i]);
    glGenFramebuffers(1, f);
    glBindFramebuffer(GL_FRAMEBUFFER, *f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *t, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) return 1;
    glDeleteFramebuffers(1, f); glDeleteTextures(1, t); *f = *t = 0;
  }
  return 0;
}
// lowbias32 (Chris Wellons), as in their noise_tex.
static unsigned vidHash32(unsigned x) {
  x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
  return x;
}
// O tile TPDF: a media de dois hashes independentes e triangular em [0, 255];
// o shader o centra e escala a +-1 LSB (2/255).
static void vidRuidoPreparar(void) {
  unsigned char *px;
  unsigned i;
  if (vidRuido) return;
  px = malloc(VID_RUIDO_N * VID_RUIDO_N * 4);
  if (!px) return;
  for (i = 0; i < VID_RUIDO_N * VID_RUIDO_N; i++) {
    unsigned a = vidHash32(i ^ 0x9E3779B9u) >> 24, b = vidHash32(i ^ 0x85EBCA6Bu) >> 24;
    px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = (unsigned char)((a + b + 1) / 2); px[i * 4 + 3] = 255;
  }
  glActiveTexture(GL_TEXTURE0);
  glGenTextures(1, &vidRuido);
  glBindTexture(GL_TEXTURE_2D, vidRuido);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, VID_RUIDO_N, VID_RUIDO_N, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
  glBindTexture(GL_TEXTURE_2D, 0);
  gfx_tex_esquecer(0);
  free(px);
}
static int vidPreparar(void) {
  GLint ant;
  GLuint vs, fs;
  GLint ok = 0;
  if (vidFalhou) return 0;
  if (vidW == telaW && vidH == telaH && vidH2) return 1;
  if (vidW) vidLiberar();
  ant = fboLigado();
  glActiveTexture(GL_TEXTURE0);
  if (!vidProg) {
    vidProg = glCreateProgram();
    vs = compila(GL_VERTEX_SHADER, VID_VS); fs = compila(GL_FRAGMENT_SHADER, VID_FS);
    glAttachShader(vidProg, vs); glAttachShader(vidProg, fs);
    glBindAttribLocation(vidProg, 0, "aPos");
    glLinkProgram(vidProg);
    glDeleteShader(vs); glDeleteShader(fs);
    glGetProgramiv(vidProg, GL_LINK_STATUS, &ok);
    if (!ok) { printf("[vidro] desfoque sem programa: vidro chapado\n"); vidFalhou = 1; return 0; }
    vidLocR = glGetUniformLocation(vidProg, "uR");
    vidLocT = glGetUniformLocation(vidProg, "uT");
    vidLocO = glGetUniformLocation(vidProg, "uO");
  }
  // The copy of the screen is always GL_RGB: glCopyTexSubImage2D accepts a destination with fewer channels than
  // the read target, from RGB565 to RGBA8.
  vidGrab = vidTex(telaW, telaH, GL_RGB);
  vidBw = telaW / 2 < 960 ? telaW / 2 : 960; vidBh = telaH / 2 < 540 ? telaH / 2 : 540;
  ok = vidAlvo(&vidH2, &vidH2Fbo, vidBw, vidBh) &&
       vidAlvo(&vidQa, &vidQaFbo, vidBw / 2, vidBh / 2) &&
       vidAlvo(&vidQb, &vidQbFbo, vidBw / 2, vidBh / 2);
  glBindTexture(GL_TEXTURE_2D, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)ant);
  gfx_tex_esquecer(0);
  vidW = telaW; vidH = telaH;
  if (!ok) { printf("[vidro] alvos do desfoque incompletos: vidro chapado\n"); vidLiberar(); vidFalhou = 1; return 0; }
  return 1;
}
// One blur pass: `src` -> target `fbo` (w x h), only in the uv region (x0, y0, x1, y1, origin at the bottom),
// samples at +-o in UV.
static void vidPassada(GLuint src, GLuint fbo, int w, int h, const float uv[][4], int n, float ox, float oy) {
  int i;
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glViewport(0, 0, w, h);
  // Nothing outside the regions is read (vidroFundoFechar), so a tiler need not
  // load the old target. A clear, not the discard: defined contents (#318).
  glClear(GL_COLOR_BUFFER_BIT);
  glUniform2f(vidLocO, ox, oy);
  glBindTexture(GL_TEXTURE_2D, src);
  for (i = 0; i < n; i++) {
    glUniform4f(vidLocR, uv[i][0], uv[i][1], uv[i][2], uv[i][3]);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gfx_vidro_fill += (double)w * h * (uv[i][2] - uv[i][0]) * (uv[i][3] - uv[i][1]) /
                      ((double)telaRealW * telaRealH);
  }
  gfx_vidro_passadas++;
  if (perftv_enabled) perftv_blur++;
}
// Captura e desfoca as `n` regioes `reg` (layout de tela) da tela atual em
// `dst` (vidFundo or a slot, 1/4 of the 1080p chain). Each pass binds its
// target once and draws every region.
static int vidCapturar(const float reg[][4], int n, GLuint dst, GLuint dstFbo, GLuint source) {
  float ex = (float)telaW / NV_TELA_W, ey = (float)telaH / NV_TELA_H, uv[VID_NREG][4], fq;
  int x0, y0, x1, y1, qw, qh, tesoura, i, k = 0;
  double copia = 0.0;
  GLint fboAnt, vp[4];
  if (!vidPreparar()) return 0;
  // The region with the 4-texel slack of 1/4: each pass reads up to 1.25 texel beyond what it writes, and what is
  // outside it belongs to another capture.
  qw = vidBw / 2; qh = vidBh / 2;
  fq = 4.0f;
  for (i = 0; i < n && k < VID_NREG; i++) {
    float *u = uv[k];
    x0 = (int)floorf(reg[i][0] * ex); x1 = (int)ceilf(reg[i][2] * ex);
    y0 = (int)floorf((NV_TELA_H - reg[i][3]) * ey); y1 = (int)ceilf((NV_TELA_H - reg[i][1]) * ey);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > telaW) x1 = telaW;
    if (y1 > telaH) y1 = telaH;
    if (x1 <= x0 || y1 <= y0) continue;
    u[0] = (float)x0 / telaW - fq / qw; u[1] = (float)y0 / telaH - fq / qh;
    u[2] = (float)x1 / telaW + fq / qw; u[3] = (float)y1 / telaH + fq / qh;
    if (u[0] < 0.0f) u[0] = 0.0f;
    if (u[1] < 0.0f) u[1] = 0.0f;
    if (u[2] > 1.0f) u[2] = 1.0f;
    if (u[3] > 1.0f) u[3] = 1.0f;
    k++;
  }
  if (!k) return 0;
  GFX_OUTRO_INI();
  fboAnt = fboLigado();
  glGetIntegerv(GL_VIEWPORT, vp);
  tesoura = glIsEnabled(GL_SCISSOR_TEST);
  if (tesoura) glDisable(GL_SCISSOR_TEST);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, vidGrab);
  // A saved backdrop excludes foreground even when this frame adds a region.
  for (i = 0; !source && i < k; i++) {
    x0 = (int)floorf(uv[i][0] * telaW); x1 = (int)ceilf(uv[i][2] * telaW);
    y0 = (int)floorf(uv[i][1] * telaH); y1 = (int)ceilf(uv[i][3] * telaH);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, x0, y0, x0, y0, x1 - x0, y1 - y0);
    copia += (double)(x1 - x0) * (y1 - y0);
  }
  glDisable(GL_BLEND);
  glUseProgram(vidProg);
  glUniform1i(vidLocT, 0);
  // Down to 1/4 of the 1080p chain as box filters: four bilinear taps at +-o
  // texels average a 2o+2 square. Uncapped, the old 2x2 to 1/2 then 2x2 to
  // 1/4 is one 4x4 box (one pass); capped (4K) a 4x4 box to 960x540 first.
  if (telaW > 2 * vidBw) {
    float o = (float)telaW / vidBw * 0.5f - 1.0f;
    vidPassada(source ? source : vidGrab, vidH2Fbo, vidBw, vidBh, uv, k, o / telaW, o / telaH);
    vidPassada(vidH2, vidQaFbo, qw, qh, uv, k, 0.0f, 0.0f);
  } else {
    float o = (float)telaW / qw * 0.5f - 1.0f;
    vidPassada(source ? source : vidGrab, vidQaFbo, qw, qh, uv, k, o / telaW, o / telaH);
  }
  if (efeitosLeves) {
    // One Kawase instead of two; sqrt(.35^2 + .75^2) keeps the blur spread.
    // Glass stays frosted at native UI resolution; level 2 keeps its old rule.
    vidPassada(vidQa, dstFbo, qw, qh, uv, k, 0.828f / qw, 0.828f / qh);
  } else {
    vidPassada(vidQa, vidQbFbo, qw, qh, uv, k, 0.35f / qw, 0.35f / qh);
    vidPassada(vidQb, dstFbo, qw, qh, uv, k, 0.75f / qw, 0.75f / qh);
  }
  glBindTexture(GL_TEXTURE_2D, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fboAnt);
  glViewport(vp[0], vp[1], vp[2], vp[3]);
  if (tesoura) glEnable(GL_SCISSOR_TEST);
  if (blendLigado) glEnable(GL_BLEND);
  progAtual = -1; texAtual = 0;
  gfx_vidro_capturas++;
  gfx_vidro_copia += copia / ((double)telaRealW * telaRealH);
  GFX_OUTRO_FIM();
  return 1;
}

// Blur last frame's regions from the backdrop before foreground draws. Every
// changed backdrop captures immediately, including cuts during fades.
static float fundoReg[VID_NREG][4];
static int fundoNReg;
static void vidroFundoFechar(void) {
  // Last frame's read regions plus VID_FOLGA: a glass that scrolled a few px
  // (detail page, title -> season tabs) stays inside them instead of forcing a
  // second, full-screen capture every frame of the scroll.
  float reg[VID_NREG][4];
  int n = vidroNRegAnt, i, fora = 0;
  for (i = 0; i < n; i++) {
    reg[i][0] = vidroRegAnt[i][0] - VID_FOLGA; reg[i][1] = vidroRegAnt[i][1] - VID_FOLGA;
    reg[i][2] = vidroRegAnt[i][2] + VID_FOLGA; reg[i][3] = vidroRegAnt[i][3] + VID_FOLGA;
  }
  fundoFim = 2;
  if (foscoBloq || !ajustes_vidro_fosco() || efeitosMinimos) return;
  if (!vidPreparar()) return;
  // No glass last frame (frost just resumed or appeared): its regions are
  // unknown, so blur the whole screen once, before foreground, instead of one
  // capture per glass. Not for smoked glass or over a video hole: no backdrop read.
  if (!n && !vidroNFuros && ajustes_vidro() && (ajustes_vidro_qualidade() == 2 || (ajustes_vidro_qualidade() == 0 && !vidroDegradou))) { reg[0][0] = reg[0][1] = 0; reg[0][2] = NV_TELA_W; reg[0][3] = NV_TELA_H; n = 1; }
  // The copy READS the SCREEN: the deferred Dynamic background has to come out on it first (dinAdiado), otherwise
  // the copy gets the transparent framebuffer of the clear and the glass reads black/garbage until the next hash
  // change: the band that flickers on "Apple TV + frost". The other screen-read points (hole, mini, target) already
  // resolve the background; this one was missing it.
  dinDescarregar();
  if (fundoPasso < 0) fundoPassoCap = -1;   // a later crossfade starts with a fresh capture
  if (fundoPasso >= 0) { reg[0][0] = reg[0][1] = 0; reg[0][2] = NV_TELA_W; reg[0][3] = NV_TELA_H; n = 1; }
  for (i = 0; i < vidroNRegAnt; i++) fora |= !vidroRegContem(fundoReg, fundoNReg, vidroRegAnt[i]);
  if (!fundoValido || fora || (fundoPasso >= 0 ? fundoPasso != fundoPassoCap : fundoHash != vidroHash)) {
#ifdef NV_SHOT_HOOKS
    if (!fundoValido || fundoHash != vidroHash) gfx_vidro_copia_com_din_adiado += dinAdiado;
#endif
    fundoValido = 0;
    if (!vidFundo) {
      GLint ant = fboLigado();
      int ok = vidAlvo(&vidFundo, &vidFundoFbo, vidBw / 2, vidBh / 2);
      glBindTexture(GL_TEXTURE_2D, 0);
      glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)ant);
      gfx_tex_esquecer(0);
      if (!ok) return;
    }
    // Copy only the regions it blurs: a full-screen copy on every changed
    // frame (each Home hero crossfade frame) cost a screen of bandwidth.
    if (n && !vidCapturar((const float (*)[4])reg, n, vidFundo, vidFundoFbo, 0)) return;
    memcpy(fundoReg, reg, n * sizeof fundoReg[0]); fundoNReg = n;
    for (i = 0; i < n; i++) {   // past a screen edge there is nothing to read
      float *f = fundoReg[i];
      if (f[0] <= 0.0f) f[0] = -1e9f;
      if (f[1] <= 0.0f) f[1] = -1e9f;
      if (f[2] >= NV_TELA_W) f[2] = 1e9f;
      if (f[3] >= NV_TELA_H) f[3] = 1e9f;
    }
    memcpy(fundoDep, vidroDep, sizeof fundoDep);
    fundoHash = vidroHash; fundoPassoCap = fundoPasso; fundoValido = 1;
  }
  fundoFim = 1;
}

// The blurred backdrop for the glass `r` (screen layout), or 0 = flat.
static GLuint vidroFonte(GfxRect r) {
  // The home chrome can draw between glass regions: its bounding box defeats
  // region sharing and causes four copies + twenty blur draws per frame.
  // Share the backdrop only until an intervening backdrop draw reaches the
  // next glass's sampling region (for example, a modal's full-screen veil).
  // Cross-frame reuse only while vidroHash matches and this glass reads only
  // what last frame's glasses read (the hash covers just that): any change
  // there forces a recapture, so a stale backdrop is never sampled after a
  // transition.
  // Each capture point of the frame is a slot: a glass whose read region an
  // intervening draw reached moves to the next slot. A slot is reused across
  // frames while vidroHash at its point matches and no earlier slot was
  // recaptured this frame (its pixels may sit under this one's read region).
  float lido[4] = { r.x - VID_ALCANCE, r.y - VID_ALCANCE, r.x + r.w + VID_ALCANCE, r.y + r.h + VID_ALCANCE };
  int sl;
  GLuint *tex, *fbo;
  vidroUne(vidroLeCur, lido[0], lido[1], lido[2], lido[3]);
  vidroRegUne(vidroRegCur, &vidroNRegCur, lido);
  // Backdrop-only source; the old path below only for a glass over a
  // full-screen draw after the backdrop (modal veil) or without a copy.
  if (gfx_vidro_so_fundo) {
    if (!fundoFim) vidroFundoFechar();
    // A new region misses for one frame and takes the slot path below.
    if (fundoFim == 1 && !fundoDepois && vidroRegContem(fundoReg, fundoNReg, lido)) return vidFundo;
  }
  if (!vidH2 || vidW != telaW || vidH != telaH) { if (!vidPreparar()) return 0; }
  else if (vidroSlot >= 0 && vidroContem(vidroSlotReg[vidroSlot], lido) && !vidroCruza(vidroDesde, lido))
    return vidSlot[vidroSlot];
  sl = vidroSlot + 1 < VID_NSLOTS ? vidroSlot + 1 : VID_NSLOTS - 1;
  tex = &vidSlot[sl]; fbo = &vidSlotFbo[sl];
  if (!*tex) {
    GLint ant = fboLigado();
    int ok = vidAlvo(tex, fbo, vidBw / 2, vidBh / 2);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)ant);
    gfx_tex_esquecer(0);
    if (!ok) return 0;
  }
  memset(vidroDesde, 0, sizeof vidroDesde);
  if (!(!vidroRecapturou && vidroSlotValido[sl] && vidroSlotHash[sl] == vidroHash && vidroContem(vidroSlotReg[sl], lido))) {
    const float full[4] = { 0, 0, NV_TELA_W, NV_TELA_H };
    const float *reg = fundoDepois ? lido : full;
    vidroSlotValido[sl] = 0;
    // Modal veils need the live framebuffer, but only the island's sampling region.
    if (!vidCapturar((const float (*)[4])reg, 1, *tex, *fbo, 0)) return 0;
    memcpy(vidroSlotReg[sl], reg, sizeof vidroSlotReg[sl]);
    memcpy(vidroSlotDep[sl], vidroDep, sizeof vidroDep);
    vidroSlotHash[sl] = vidroHash; vidroSlotValido[sl] = 1; vidroRecapturou = 1;
  }
  vidroSlot = sl;
  return *tex;
}

// The parameters of the next GFX_VIDRO, set by gfx_vidro and sent by gfx_rect (vidroAplicar) with the rect
// already in screen layout.
static struct {
  int tipo;
  GLuint fonte;   // the blurred backdrop, 0 = chapado
  float raio, scrT[4], scrB[4], aro, aroLuz, dens[4], iris;
  float tinto[4];   // Casa (2026-12-19): Liquid Glass UI's tinted material: colour, and w = 1 (gfx_vidro_tinto)
  float brilho[2];  // Casa (2026-12-19): the press glow on it: radius (layout units) and amount (0 = none)
} vidPend;
static float vidTintoProx[4], vidBrilhoProx[2];
static float vidClaroK = 0.20f;   // Casa (2026-12-19): the clear glass tint (Liquid Glass UI TvButton: 0.2, primary 0.45)
static void vidroAplicar(Programa *P, GfxRect r) {
  const GLint *u = P->vid;
  float sx = miniAtiva ? miniEsc : (float)telaW / NV_TELA_W;
  float sy = miniAtiva ? miniEsc : (float)telaH / NV_TELA_H;
  float hw = r.w * sx * 0.5f, hh = r.h * sy * 0.5f, rp = vidPend.raio * r.h * sy;
  int barra = vidPend.tipo == GFX_VIDRO_BARRA;
  float bevel, lente;
  if (rp > hw) rp = hw;
  if (rp > hh) rp = hh;
  // Casa (2026-12-19): Liquid Glass UI's bevel (MIT, see the shader): 0.42 of the glass height (DESIGN_HEIGHT 120
  // x 0.42), kept within 1.2 x the corner radius on a rounded box (glass-layer.tsx: min(bevel, radius / unit * 1.2)),
  // so a dialog gets a rim, not a 250 px ramp. The pull at the rim is 44 of 120 of the height (their `refract`), no
  // more than 2.5 x the 35 % band it acts in, which is what a pill gets anyway.
  bevel = 0.84f * hh;
  if (bevel > 1.2f * rp) bevel = 1.2f * rp;
  // Casa (2026-12-19): large glass (settings columns, sheets, dialogs) keeps a thin rim: the 1.2 x radius bevel
  // made a 40-50 px grey chrome frame around them on the TV, where the preview's cards have a fine edge.
  if (hh > 100.0f * sy && bevel > 14.0f * sy) bevel = 14.0f * sy;
  lente = 0.733f * hh;
  if (lente > 0.875f * bevel) lente = 0.875f * bevel;
  glUniform4f(u[VID_V0], hw, hh, rp, bevel > 1.0f ? bevel : 1.0f);
  glUniform4f(u[VID_V1], lente, barra ? 0.6f : 0.0f, sy > 1.0f ? sy : 1.0f, vidPend.fonte ? 1.0f : 0.0f);
  glUniform2f(u[VID_UVPX], 1.0f / (float)telaW, -1.0f / (float)telaH);
  glUniform4fv(u[VID_SCRT], 1, vidPend.scrT);
  glUniform4fv(u[VID_SCRB], 1, vidPend.scrB);
  glUniform4f(u[VID_ARO], 1.0f, 1.0f, 1.0f, vidPend.aro);
  glUniform4f(u[VID_AROLUZ], 1.0f, 1.0f, 1.0f, vidPend.aroLuz);
  glUniform4f(u[VID_LUZBORDA], 1.0f, 1.0f, 1.0f, 0.14f);
  glUniform3f(u[VID_LUZDIR], -0.35f, -0.94f, 0.0f);
  // Casa (2026-12-19): uEspec (the old specular hairline, no longer read by the shader) carries the tinted material.
  glUniform4fv(u[VID_ESPEC], 1, vidPend.tinto);
  glUniform4fv(u[VID_DENS], 1, vidPend.dens);
  glUniform1f(u[VID_IRIS], vidPend.iris);
  glUniform4f(u[VID_BRILHO], 0.0f, 0.0f, vidPend.brilho[0] * sy, vidPend.brilho[1]);
  glUniform4f(u[VID_AMOSTRA], (r.x + r.w * 0.5f) / NV_TELA_W, 1.0f - (r.y + r.h * 0.5f) / NV_TELA_H,
              r.w * 0.25f / NV_TELA_W, r.h * 0.25f / NV_TELA_H);
  glUniform2f(u[VID_RUIDOESC], (float)telaW / VID_RUIDO_N, (float)telaH / VID_RUIDO_N);
  glActiveTexture(GL_TEXTURE3);
  glBindTexture(GL_TEXTURE_2D, vidRuido);
  glActiveTexture(GL_TEXTURE0);
}

// Tint alpha of glass over live video: low enough to see the picture through it,
// dark enough to keep the labels readable over a bright frame. "Opacidade do
// vidro" still scales it (k = 1 at the default 78 %).
static float vidroVideoAlfa(void) {
  float t = ajustes_vidro_opacidade();
  float d = 0.30f + t * 0.45f;   // 65 % at the default 78 %
  return d;}
static int vidroSobreVideo(const float tela[4]) {
  int i, video = foscoBloq;
  for (i = 0; !video && i < vidroNFuros; i++) video = vidroCruza(vidroFuros[i], tela);
  return video;
}
int gfx_vidro_ha_video(GfxRect r) {
  float k = escAtiva;
  float t[4] = { r.x * k, r.y * k, (r.x + r.w) * k, (r.y + r.h) * k };
  return vidroSobreVideo(t);
}
// The glass program is built here, from the 3rd frame on: the heavy link does not hold the first frame, and until
// then (or if the driver refuses it) the panel comes out as the solid of gfx_chrome, never without a background.
static int vidroPronto(void) {
  static int falhou;
  if (progs[GFX_VIDRO].prog) return 1;
  if (falhou || gfx_quadro_n < 3) return 0;
  if (progMontar(GFX_VIDRO)) { progAtual = -1; return 1; }   // o link deixou o programa do vidro em uso
  falhou = 1;
  return 0;
}
static GLuint vidroFonteFixa;
GLuint gfx_vidro_fonte_fixa(GLuint tex) {
  GLuint anterior = vidroFonteFixa;
  vidroFonteFixa = tex;
  return anterior;
}
void gfx_vidro(GfxRect r, float raio, int tipo, float cinza, float dens, float a) {
  GfxRect t = r;
  float d = dens, tela[4];
  int chapado, video, fumaca, i, contorno = ajustes_vidro_contorno(), claro = 0;
  if (r.w <= 0.0f || r.h <= 0.0f || a <= 0.001f) return;
  if (!vidroPronto()) {
    gfx_cor(r, raio, 0x1a / 255.0f, 0x1c / 255.0f, 0x21 / 255.0f, 0.94f * a);
    gfx_anel(r, raio, 1.0f, 1.0f, 1.0f, 1.0f, 0.22f * a);
    return;
  }
  GFX_TR_RECT(t.x, t.y, t.w, t.h);
  if (escAtiva != 1.0f) { t.x *= escAtiva; t.y *= escAtiva; t.w *= escAtiva; t.h *= escAtiva; }
  tela[0] = t.x; tela[1] = t.y; tela[2] = t.x + t.w; tela[3] = t.y + t.h;
  // Wholly off the screen (detail hero buttons scrolled away) paints nothing:
  // no capture for it.
  chapado = !ajustes_vidro_fosco() || efeitosMinimos || snapAtivo || miniAtiva || giroOn ||
            gfx_opacidade_grupo < 0.999f ||
            t.x >= NV_TELA_W || t.y >= NV_TELA_H || t.x + t.w <= 0.0f || t.y + t.h <= 0.0f;
  // A layer over the page (sidebar) frosts even where page glass (pills, cards)
  // sits under it: it reads the blurred backdrop, not those glasses.
  for (i = 0; !chapado && !gfx_vidro_camada && i < vidroNVidros; i++) chapado = vidroCruza(vidroVidros[i], tela);
  video = !gfx_vidro_liso && vidroSobreVideo(tela);
  // Flat glass: over live video (the video is a hardware plane behind the GL
  // surface: no blur is possible, but the glass is translucent, alpha < 1 over
  // the alpha-0 hole, so the video shows through) — translucent by design
  // (Nuvio Arc): the real glass look is the tint plus the in-shader rim/top
  // highlight, never an art stand-in or a flat opaque box. With quality =
  // Desempenho, or once the governor dropped the tier.
  fumaca = video || ajustes_vidro_qualidade() == 1 || (vidroDegradou && ajustes_vidro_qualidade() == 0);
  // The frost hides the page text below; the flat tint has to do it by density alone.
  if (gfx_vidro_liso == 1) { fumaca = 0; chapado = 1; }
  if (gfx_vidro_liso && (fumaca || chapado) && d < 0.90f) d = 0.90f;
  if (fumaca) chapado = 1;
  if (vidroNVidros < VID_N) memcpy(vidroVidros[vidroNVidros++], tela, sizeof tela);
  memset(&vidPend, 0, sizeof vidPend);
  vidPend.tipo = tipo; vidPend.raio = raio;
  memcpy(vidPend.tinto, vidTintoProx, sizeof vidPend.tinto);
  memcpy(vidPend.brilho, vidBrilhoProx, sizeof vidPend.brilho);
  vidRuidoPreparar();   // the dither also applies to the flat fill
  if (vidroFonteFixa) vidPend.fonte = vidroFonteFixa;
  else if (!chapado) {
    gfx_ambiente_descarregar();   // a luz e o fundo pendentes ficam ATRAS do vidro
    vidPend.fonte = vidroFonte(t);
  }
  // Scrim CINZA NEUTRO (o verde vinha da fonte, nao daqui; R = G = B): a
  // barra 14/255 como a deles. Sem fonte, o scrim e o vidro inteiro.
  // A BARRA is the A27 top chrome (bar, avatar chip, clock island): scrim
  // #121418 at gfx_chrome_tinta(), lighter on top (x.90) than below (x1.06).
  // Without a backdrop (efeitos minimos, fosco off, old TVs) it is the flat
  // opaque #1A1C21 of mockup-A27-sem-transparencia.
  if (tipo == GFX_VIDRO_BARRA) {
    float al = gfx_chrome_tinta();
    // Frost off: no blur source, but the bar stays see-through. Same tint on
    // the live scene, alpha floored (no luma solve here) to keep text readable.
    int claro = !vidPend.fonte && (fumaca || (!ajustes_vidro_fosco() && !efeitosMinimos));
    if (video) al = vidroVideoAlfa();
    else if (claro && al < 0.62f) al = 0.62f;
    if (vidPend.fonte || claro) {
      vidPend.scrT[0] = vidPend.scrB[0] = 0x12 / 255.0f;
      vidPend.scrT[1] = vidPend.scrB[1] = 0x14 / 255.0f;
      vidPend.scrT[2] = vidPend.scrB[2] = 0x18 / 255.0f;
      vidPend.scrT[3] = 0.90f * al; vidPend.scrB[3] = 1.06f * al;
    } else {
      vidPend.scrT[0] = vidPend.scrB[0] = 0x1a / 255.0f;
      vidPend.scrT[1] = vidPend.scrB[1] = 0x1c / 255.0f;
      vidPend.scrT[2] = vidPend.scrB[2] = 0x21 / 255.0f;
      vidPend.scrT[3] = vidPend.scrB[3] = 1.0f;
    }
  } else {
    float c = vidroTom(cinza);
    if (d > 1.0f) d = 1.0f;
    if (video) d = vidroVideoAlfa();   // over video: light tint, the video shows through
    else if (fumaca && !gfx_vidro_liso) d = d < 0.50f ? 0.50f : d > 0.86f ? 0.86f : d;   // smoked glass: tinted, see-through
    vidPend.scrT[0] = vidPend.scrT[1] = vidPend.scrT[2] = c; vidPend.scrT[3] = vidPend.fonte ? d * 0.85f : d;
    vidPend.scrB[0] = vidPend.scrB[1] = vidPend.scrB[2] = c; vidPend.scrB[3] = d;
    // Casa (2026-12-19): CLEAR GLASS for buttons, circles and chips (button-sized pills). The approved preview
    // draws them with Liquid Glass UI's `clear` material, tint 0.2 (glass-layer.tsx), and on the TV they came out
    // DARKER than the picture behind them (the dark panel scrim plus the text density solve), so the owner did not
    // recognise the glass. Here they take a white tint over the blurred backdrop, a little stronger at the top
    // (the light), and the solve only dims a bright backdrop (shader). Over live video the dark smoked glass stays.
    // Casa (2026-12-19, later): measured on the approved preview itself (frames of its title page): over the dark page
    // the engine picks the DARK tone (glass-layer.tsx: surface luminance < 0.5 -> black tint), so the clear glass is
    // the backdrop under a BLACK tint of 0.2 (0.45 on the primary button, vidClaroK), even top to bottom, with its
    // bright rim: not the white wash of the morning, which made the TV buttons milky grey.
    if (tipo == GFX_VIDRO_PAINEL && raio >= 0.49f && r.h <= 130.0f && !video) {
      vidPend.scrT[0] = vidPend.scrT[1] = vidPend.scrT[2] = 0.0f; vidPend.scrT[3] = vidClaroK;
      vidPend.scrB[0] = vidPend.scrB[1] = vidPend.scrB[2] = 0.0f; vidPend.scrB[3] = vidClaroK;
      claro = 1;
    }
  }
  // The density resolved by the background: the text #cdd3dd with contrast 4 requires luminance <= 0.125 behind it;
  // ceilings of 0.72 at the top and 0.82 at the bottom.
  vidPend.dens[0] = 0.125f; vidPend.dens[1] = 0.72f; vidPend.dens[2] = 0.82f; vidPend.dens[3] = 1.0f;
  if (claro) { vidPend.dens[0] = 0.09f; vidPend.dens[1] = vidPend.dens[2] = 0.60f; }   // y = the most a bright backdrop is dimmed
  // A27 chrome: the same solve, scaled by "Opacidade do vidro" (gfx_chrome_dens).
  if (tipo == GFX_VIDRO_BARRA) gfx_chrome_dens(vidPend.dens);
  vidPend.aro = 0.14f + (contorno ? 0.0f : video ? 0.04f : 0.0f);
  vidPend.aroLuz = 0.28f;
  // Casa (2026-12-18): every glass surface takes the faint iridescent rim (owner: "una punta di
  // iridescenza sui pulsanti glass"). A rim tint only: no extra pass, no extra fill.
  vidPend.iris = GFX_VIDRO_IRIS;
  gfx_vidro_com_fonte += vidPend.fonte != 0;
  gfx_vidro_chapados += vidPend.fonte == 0;
  gfx_vidro_area += (int)(r.w * r.h);
  gfx_rect(r, vidPend.fonte, GFX_VIDRO, 0, 0, 0, raio, 1, 1, 1, a);
  if (vidPend.tinto[3] > 0.5f) return;   // Casa (2026-12-19): tinted glass has its own light, in the shader
  gfx_vidro_matiz(r, raio, a);
  if (tipo == GFX_VIDRO_PAINEL) gfx_vidro_luz(r, raio, a);
}

// THE BACKGROUND CHANNELS OF THE BAKED LIGHT (fundo.c: full-screen "Arte borrada" and "Frost"). MEASURED on the Mac
// (tests/fluidez_perf.sh, Settings): the direct Frost paints per frame a clear, a GFX_VEU_CSS and three full-size
// GFX_LUZ, all with blending; the direct "Arte borrada" reused the frame of the immersive light, and with the
// Immersive on the two keys took turns (two bakes per frame) plus a light quad with blending and the 28% veil on top.
//
// C9 (Mali-G71), 05/10/2026: the own bake of 1bcd6ebe (gfx_fundo_assado: RGBA, drawn by GFX_FOSCO) came out dark on
// the TV: the Borrada with the veil only, the Frost with the base only, with a color pattern passing as a check and the
// Mac and the ANGLE identical to the direct path. The cause on the TV was not proven. So here the backgrounds use the
// path of the IMMERSIVE LIGHT, which the C9 already shows correctly: the SAME ambCriarAlvos/ambAssarEm (GL_RGB 320x180,
// clear in the background color) and the same screen pass of ambPintar (GFX_SNAP, opaque and without blending with
// alpha 1). Each channel has its own frames and its own key, so the Borrada does not compete for the frame of the
// Immersive. The veil of the Borrada is not baked: it enters in the same pass (uFoco of GFX_SNAP), and the frame
// without the veil is the source of the frosted glass.
// fundo.c still checks ONCE the screen pixel against the computation done on the CPU and, if it fails, goes back to
// the direct drawing for the session (see fundo.c).
#define CAN_N 2      // canais: 0 Arte borrada, 1 Frost (a imersiva e o ambTex)
#define CAN_ALVOS 2  // conteudo parado: dois alvos alternados bastam
static GLuint canTex[CAN_N][CAN_ALVOS], canFbo[CAN_N][CAN_ALVOS];
static int canLado[CAN_N], canPronto[CAN_N], canLeve[CAN_N], canFalhou;
static unsigned long long canModos[CAN_N];
static float canChave[CAN_N][24];
int gfx_n_fundo_assados;
int gfx_fundo_assado_desligado;
GLuint gfx_luz_canal(int canal, const float *chave, int n, void (*pintar)(void *), void *ctx) {
  if (canal < 0 || canal >= CAN_N || n > 24 || canFalhou || gfx_fundo_assado_desligado ||
      snapAtivo || miniAtiva) return 0;
  // Contexto perdido/refeito: o nome deixou de ser textura. Refaz os alvos.
  if (canTex[canal][0] && !glIsTexture(canTex[canal][0])) {
    memset(canTex[canal], 0, sizeof canTex[canal]); memset(canFbo[canal], 0, sizeof canFbo[canal]);
    canPronto[canal] = 0;
  }
  if (!canTex[canal][0]) {
    if (!ambCriarAlvos(canTex[canal], canFbo[canal], CAN_ALVOS)) {
      printf("[cor] fundo de luz sem quadro pequeno (fbo incompleto): desenho direto\n");
      fflush(stdout);
      canFalhou = 1;
      return 0;
    }
    canPronto[canal] = 0;
  }
  // The light effects remove the GFX_LUZ from the drawing; the field instrument turns modes off: both enter the key.
  if (canPronto[canal] && canLeve[canal] == efeitosLeves && canModos[canal] == gfx_modos_desligados &&
      !memcmp(chave, canChave[canal], sizeof(float) * (size_t)n))
    return canTex[canal][canLado[canal]];
  memcpy(canChave[canal], chave, sizeof(float) * (size_t)n);
  canPronto[canal] = 1; canLeve[canal] = efeitosLeves; canModos[canal] = gfx_modos_desligados;
  canLado[canal] = (canLado[canal] + 1) % CAN_ALVOS;
  gfx_n_fundo_assados++;
  assandoCanal = 1;
  ambAssarEm(canFbo[canal][canLado[canal]], pintar, ctx);
  assandoCanal = 0;
  return canTex[canal][canLado[canal]];
}
// The screen pass of ambPintar: full-screen GFX_SNAP (FBO source), opaque and without blending with alpha 1. `veu`
// (rgb + strength) enters the fragment; `pontilhar` runs the color through nv_dither (the direct Frost was dotted).
void gfx_luz_canal_desenhar(GLuint tex, float a, const float *veu, int pontilhar) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  float aspAnt = gfx_tex_aspect_atual, deslAnt = gfx_desliza_atual, coverAnt = gfx_card_forcar_cover_atual;
  if (!tex || a <= 0.003f) return;
  gfx_tex_aspect_atual = 0.0f; gfx_desliza_atual = 0.0f; gfx_card_forcar_cover_atual = 0.0f;
  { ESC_REAL_INI();
    if (veu) gfx_rect(tela, tex, GFX_SNAP, veu[3], pontilhar ? 1.0f : 0.0f, 1.0f, 0.0f, veu[0], veu[1], veu[2], a);
    else gfx_rect(tela, tex, GFX_SNAP, 0.0f, pontilhar ? 1.0f : 0.0f, 1.0f, 0.0f, 0, 0, 0, a);
    ESC_REAL_FIM(); }
  gfx_tex_aspect_atual = aspAnt; gfx_desliza_atual = deslAnt; gfx_card_forcar_cover_atual = coverAnt;
}
// DIAGNOSTIC (fundo.c, the dump once per background per run): readings once, never per frame.
static int bmpGravar(const char *caminho, unsigned char *px, int w, int h) {
  // 32 bits, rows from bottom to top (the glReadPixels order), R<->B swapped.
  unsigned char cab[54] = { 0 };
  unsigned int n = (unsigned int)w * (unsigned int)h * 4u, tam = 54u + n, i;
  char tmp[600];
  FILE *f;
  for (i = 0; i < n; i += 4) { unsigned char t = px[i]; px[i] = px[i + 2]; px[i + 2] = t; }
  cab[0] = 'B'; cab[1] = 'M';
  cab[2] = tam & 255; cab[3] = (tam >> 8) & 255; cab[4] = (tam >> 16) & 255; cab[5] = (tam >> 24) & 255;
  cab[10] = 54; cab[14] = 40;
  cab[18] = w & 255; cab[19] = (w >> 8) & 255;
  cab[22] = h & 255; cab[23] = (h >> 8) & 255;
  cab[26] = 1; cab[28] = 32;
  cab[34] = n & 255; cab[35] = (n >> 8) & 255; cab[36] = (n >> 16) & 255; cab[37] = (n >> 24) & 255;
  snprintf(tmp, sizeof tmp, "%s.tmp", caminho);
  f = fopen(tmp, "wb");
  if (!f) return 0;
  fwrite(cab, 1, 54, f); fwrite(px, 1, n, f); fclose(f);
  return rename(tmp, caminho) == 0;
}
int gfx_luz_canal_bmp(GLuint tex, const char *caminho) {
  int canal, k, ok = 0;
  unsigned char *px;
  GLint ant;
  for (canal = 0; canal < CAN_N; canal++) for (k = 0; k < CAN_ALVOS; k++)
    if (tex && canTex[canal][k] == tex) goto achou;
  return 0;
achou:
  px = malloc((size_t)AMB_W * AMB_H * 4);
  if (!px) return 0;
  ant = fboLigado();
  glBindFramebuffer(GL_FRAMEBUFFER, canFbo[canal][k]);
  glReadPixels(0, 0, AMB_W, AMB_H, GL_RGBA, GL_UNSIGNED_BYTE, px);
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)ant);
  ok = bmpGravar(caminho, px, AMB_W, AMB_H);
  free(px);
  return ok;
}
int gfx_luz_canal_px(GLuint tex, float u, float v, unsigned char rgb[3]) {
  int canal, k;
  unsigned char px[4];
  GLint ant;
  for (canal = 0; canal < CAN_N; canal++) for (k = 0; k < CAN_ALVOS; k++)
    if (tex && canTex[canal][k] == tex) goto achou;
  return 0;
achou:
  ant = fboLigado();
  glBindFramebuffer(GL_FRAMEBUFFER, canFbo[canal][k]);
  // u from the left, v from the top (layout); the FBO has its origin at the bottom.
  glReadPixels((int)(u * AMB_W), (int)((1.0f - v) * AMB_H), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)ant);
  rgb[0] = px[0]; rgb[1] = px[1]; rgb[2] = px[2];
  return 1;
}
int gfx_tela_px(float u, float v, unsigned char rgb[3]) {
  unsigned char px[4];
  int x = (int)(u * (float)telaW), y = (int)((1.0f - v) * (float)telaH);
  if (snapAtivo || miniAtiva || telaW <= 0 || telaH <= 0) return 0;
  if (x >= telaW) x = telaW - 1;
  if (y >= telaH) y = telaH - 1;
  glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
  rgb[0] = px[0]; rgb[1] = px[1]; rgb[2] = px[2];
  return 1;
}
int gfx_tela_bmp(const char *caminho) {
  // The whole screen is read once and written at half size (one pixel out of each 2x2): ~2 MB at 1080p, in the TV's /tmp.
  int w = telaW, h = telaH, w2, h2, x, y, ok;
  unsigned char *px, *meio;
  if (snapAtivo || miniAtiva || w <= 1 || h <= 1) return 0;
  w2 = w / 2; h2 = h / 2;
  px = malloc((size_t)w * h * 4);
  meio = malloc((size_t)w2 * h2 * 4);
  if (!px || !meio) { free(px); free(meio); return 0; }
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
  for (y = 0; y < h2; y++) for (x = 0; x < w2; x++)
    memcpy(meio + ((size_t)y * w2 + x) * 4, px + ((size_t)(y * 2) * w + x * 2) * 4, 4);
  ok = bmpGravar(caminho, meio, w2, h2);
  free(px); free(meio);
  return ok;
}
// 78% is the usual glass: the factor scales the alpha of the core (sheet and panel).
float gfx_vidro_opacidade(void) { return ajustes_vidro_opacidade() / 0.78f; }
// The tone of the core also follows the opacity: below 78% it lightens (frosted), above it darkens. Alpha alone did not
// show on the dark glass over a dark page (owner, 15/10: "todos acompanhando a opacidade, visivelmente"). 78% = the
// usual tone.
static float vidroTom(float cinza) {
  float c = cinza + (0.78f - ajustes_vidro_opacidade()) * 0.5f;
  return c < 0.0f ? 0.0f : c > 1.0f ? 1.0f : c;
}
// A LUZ DE BORDA DE TODO VIDRO (a do player: radial-gradient(120% 80% at 22%
// -40%, branco 10% -> 0 a 60%)). gfx_vidro (painel) e gfx_vidro_chip a
// desenham; ninguem desenha outra por cima.
void gfx_vidro_luz(GfxRect r, float raio, float a) {
  gfx_luz_canto(r, raio, r.w * 0.22f, -r.h * 0.40f, (r.w > r.h ? r.w : r.h) * 0.62f,
                1, 1, 1, 0.10f * a);
}
// The glass without a background pass (chip, badge, track, focus background): the flat core of gfx_vidro_painel, in the
// same tone and alpha through the opacity, with the rim and the edge light. Cheap: one fits per row.
void gfx_vidro_chip(GfxRect r, float raio, float fundo, float a) {
  float c = vidroTom(VIDRO_MIOLO), d = fundo * gfx_vidro_opacidade(), tela[4];
  GfxRect t = r;
  if (r.w <= 0.0f || r.h <= 0.0f || a <= 0.001f) return;
  GFX_TR_RECT(t.x, t.y, t.w, t.h);
  if (escAtiva != 1.0f) { t.x *= escAtiva; t.y *= escAtiva; t.w *= escAtiva; t.h *= escAtiva; }
  tela[0] = t.x; tela[1] = t.y; tela[2] = t.x + t.w; tela[3] = t.y + t.h;
  if (vidroSobreVideo(tela)) d = vidroVideoAlfa();   // over video: light tint
  gfx_cor(r, raio, c, c, c, (d > 1.0f ? 1.0f : d) * a);
  gfx_vidro_aro(r, raio, 1.0f, 1, 1, 1, 0.14f * a);
  gfx_vidro_luz(r, raio, a);
}
// A27 tint: the existing "Opacidade do vidro" (60..92 %) is the clear->tinted
// parameter t (78 % -> 0.5), scrim alpha 0.16 + 0.62 t, never below the floor
// that keeps the clock and the tab labels legible over bright art.
float gfx_chrome_tinta(void) {
  float t = (ajustes_vidro_opacidade() - 0.52f) / 0.52f, al;
  t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
  al = 0.16f + 0.62f * t;
  return al < GFX_CHROME_TINTA_MIN ? GFX_CHROME_TINTA_MIN : al;
}
// k = opacidade/0.78. Below 78% the old 0.125/(k*k) raised the luma ceiling
// (0.211 at 60%) and dropped the caps, so over white the scrim thinned and the
// clock fell to ~1.9:1. The clear end must not go thinner than the 78% glass:
// clamp k up to 1. Above 78% the ceiling still falls and the caps still rise,
// so more opacity keeps adding tint. At 78% the numbers stay 0.125/0.72/0.82.
void gfx_chrome_dens(float out[3]) {
  float k = gfx_vidro_opacidade();
  if (k < 1.0f) k = 1.0f;
  out[0] = 0.125f / (k * k); out[1] = 0.72f * k; out[2] = 0.82f * k;
}
void gfx_chrome(GfxRect r, float raio, float a) {
  if (ajustes_vidro()) { gfx_vidro(r, raio, GFX_VIDRO_BARRA, 0.0f, 0.0f, a); return; }
  gfx_cor(r, raio, 0x1a / 255.0f, 0x1c / 255.0f, 0x21 / 255.0f, a);
  gfx_anel(r, raio, 1.0f, 1.0f, 1.0f, 1.0f, 0.22f * a);
}
void gfx_vidro_material(GfxRect r, float raio, float dens, float a) {
  gfx_vidro(r, raio, GFX_VIDRO_PAINEL, 0.06f, dens * gfx_vidro_opacidade(), a);
}
void gfx_vidro_ou_solido(GfxRect r, float raio, float dens, float a,
                         float sr, float sg, float sb, float sa) {
  if (ajustes_vidro()) gfx_vidro_material(r, raio, dens, a);
  else gfx_cor(r, raio, sr, sg, sb, sa * a);
}
void gfx_vidro_painel(GfxRect r, float raio, float fundo, float a) {
  gfx_vidro(r, raio, GFX_VIDRO_PAINEL, VIDRO_MIOLO, fundo * gfx_vidro_opacidade(), a);
}
// Casa (2026-12-19): Liquid Glass UI's TINTED material (engine.ts FRAGMENT, the last branch: `glass = mix(uSurface,
// uColor, 1.0 - edge * uEdgeClear)` with edgeClear 0.2, then the same light stack as the clear glass; MIT, (c) 2026
// Bilal Abdullah Gursen). Their uSurface is what the glass lies on: here the blurred backdrop, so it is read as a
// layer (gfx_vidro_camada) even over the button's own glass. Without the glass program: the flat colour.
void gfx_vidro_tinto(GfxRect r, float raio, float cr, float cg, float cb, float a) {
  int camada = gfx_vidro_camada;
  if (r.w <= 0.0f || r.h <= 0.0f || a <= 0.001f) return;
  if (!vidroPronto()) { gfx_cor(r, raio, cr, cg, cb, a); return; }
  vidTintoProx[0] = cr; vidTintoProx[1] = cg; vidTintoProx[2] = cb; vidTintoProx[3] = 1.0f;
  gfx_vidro_camada = 1;
  gfx_vidro(r, raio, GFX_VIDRO_PAINEL, VIDRO_MIOLO, 1.0f, a);
  gfx_vidro_camada = camada;
  memset(vidTintoProx, 0, sizeof vidTintoProx);
}
// Casa: GLASS FIGURE (ranking numeral). The ring has `aro` layout units at any size of number.
void gfx_texto_vidro(GfxRect r, GLuint tex, float aro, float a) {
  if (!tex || r.w <= 0.0f) return;
  gfx_rect(r, tex, GFX_TEXTO, 0, 0.0f, 2.0f, aro / r.w, 1, 1, 1, a);
}
// IMMERSIVE IN THE GLASS (acentos-mockup.html, frame 5): the island takes 16% of the highlight's light (L 0.42,
// chroma <= 0.11), coming and going with the ambient light. Outside the Immersive, nv_ambiente_forca is 0 and
// this draws nothing.
void gfx_vidro_matiz(GfxRect r, float raio, float a) {
  float f = 0.16f * nv_ambiente_forca * a;
  if (f <= 0.002f || r.w <= 0.0f || r.h <= 0.0f) return;
  gfx_cor(r, raio, nv_luz_viva[0], nv_luz_viva[1], nv_luz_viva[2], f);
}
// TINT + CORE IN A SINGLE PASS. The two layers are a flat color on the SAME rectangle with the SAME corners, and
// "B over A over the background" is, by the blend math (SRC_ALPHA/ONE_MINUS_SRC_ALPHA on the color,
// ONE/ONE_MINUS_SRC_ALPHA on the alpha), a single layer with
//   alpha = aA + aB - aA*aB   and   color = (cB*aB + cA*aA*(1-aB)) / alpha.
// On this GPU the cost is the fill: each glass island with the Immersive was two blended layers of its own size
// (tests/fluidez_perf.sh, Settings in the owner's scenario: 0.84 screen per frame from the tint alone). The pixel
// changes only by the 8 bit rounding of the intermediate layer (1 level) and at the 1 px fringe of the corner, where
// the partial coverage enters once instead of twice.
// The group opacity enters THE MATH (each layer used to receive it alone).
void gfx_vidro_miolo(GfxRect r, float raio, float cr, float cg, float cb, float ca, float a) {
  float f = 0.16f * nv_ambiente_forca * a, g = gfx_opacidade_grupo, aA, aB, al;
  if (r.w <= 0.0f || r.h <= 0.0f) return;
  // Without tint, or with the tint in the exact highlight color with the gradient on (gfx_rect would swap it for the
  // gradient): the usual two passes.
  if (f <= 0.002f || g <= 0.001f ||
      (nv_grad_ativo && nv_luz_viva[0] == nv_acento_viva[0] &&
       nv_luz_viva[1] == nv_acento_viva[1] && nv_luz_viva[2] == nv_acento_viva[2])) {
    gfx_cor(r, raio, cr, cg, cb, ca);
    gfx_vidro_matiz(r, raio, a);
    return;
  }
  aA = ca * g; if (aA > 1.0f) aA = 1.0f; if (aA < 0.0f) aA = 0.0f;
  aB = f * g;  if (aB > 1.0f) aB = 1.0f;
  al = aA + aB - aA * aB;
  if (al <= 0.0f) return;
  gfx_cor(r, raio,
          (nv_luz_viva[0] * aB + cr * aA * (1.0f - aB)) / al,
          (nv_luz_viva[1] * aB + cg * aA * (1.0f - aB)) / al,
          (nv_luz_viva[2] * aB + cb * aA * (1.0f - aB)) / al,
          al / g);
}
// Painel lateral/flutuante (menu, Fontes, Salvos): o material padrao.
void gfx_vidro_folha(GfxRect r, float raio, float a) {
  gfx_vidro_material(r, raio, GFX_VIDRO_DENS, a);
}
void gfx_vidro_borda(GfxRect r, float raio, float a) {
  if (efeitosMinimos || r.w <= 0.0f || r.h <= 0.0f || a <= 0.001f) return;
  gfx_vidro_aro(r, raio, 1.0f, 1, 1, 1, 0.22f * a);
  gfx_brilho_topo(r, raio, 0.50f, 1.0f, 1.0f, 1.0f, 0.18f * a);
}
void gfx_vidro_aro(GfxRect r, float raio, float esp, float cr, float cg, float cb, float ca) {
  if (!ajustes_vidro_contorno()) return;
  gfx_anel(r, raio, esp, cr, cg, cb, ca);
}
// Card/row at rest inside a glass sheet: a light veil, no rim.
void gfx_vidro_superficie(GfxRect r, float raio, float a) {
  if (r.w <= 0.0f || r.h <= 0.0f || a <= 0.001f) return;
  gfx_cor(r, raio, 1, 1, 1, 0.05f * gfx_vidro_opacidade() * a);
}
// THE FOCUS COLOR IN THE GLASS IS THE CHOSEN HIGHLIGHT. The glass changes the SURFACE (thin, translucent, with no
// shine or shadow), not the color of whoever is selected: with the default theme the highlight is white and the
// result is that of the reference (white outline / pill); with "Cor de destaque" or the dynamic themes the outline
// and the pill follow the color. Forcing white here erased the highlight on all the screens.
void gfx_vidro_foco(GfxRect r, float raio, float foco, float a) {
  float f = foco < 0.0f ? 0.0f : (foco > 1.0f ? 1.0f : foco), cr, cg, cb;
  if (f <= 0.01f || a <= 0.001f) return;
  if (gfx_foco_placa(r, raio, f, a)) return;
  ajustes_acento(&cr, &cg, &cb);
  // "Contorno do vidro" OFF (owner's request, 30/09: "o contorno que eu queria desligar e esse quando ta em foco, mais
  // minimalista"): no ring, so focus is just the background: a light step and the highlight wash, strong enough to read
  // at 3 m. The poster (gfx_vidro_cartao) does not go through here: without its own surface and ring it would have no
  // focus at all.
  if (!ajustes_vidro_contorno()) {
    gfx_cor(r, raio, 1, 1, 1, 0.07f * f * a);
    gfx_cor(r, raio, cr, cg, cb, 0.20f * f * a);
    return;
  }
  gfx_cor(r, raio, cr, cg, cb, 0.09f * f * a);
  gfx_anel(r, raio, 2.0f, cr, cg, cb, 0.96f * f * a);
}
// Accent focus keeps the caller's geometry and light foreground. Without glass,
// use an opaque dark tint, limited by the accent's contrast ink. With glass,
// keep the existing translucent treatment. OFF draws nothing.
float gfx_foco_placa_alfa(float cr, float cg, float cb) {
  // Light accents (yellow, white) get less tint so the light text keeps contrast.
  float l = 0.2126f * cr * cr + 0.7152f * cg * cg + 0.0722f * cb * cb;
  return 0.30f - 0.16f * l;
}
int gfx_foco_placa(GfxRect r, float raio, float foco, float a) {
  float f = foco < 0.0f ? 0.0f : (foco > 1.0f ? 1.0f : foco), cr, cg, cb;
  if (!ajustes_foco_acento()) return 0;
  if (f <= 0.01f || a <= 0.001f) return 1;
  ajustes_acento(&cr, &cg, &cb);
  if (!ajustes_vidro()) {
    float tint = ajustes_tinta_foco() == 18 ? 0.22f : 0.38f;
    gfx_cor(r, raio, 0.055f + cr * tint, 0.055f + cg * tint, 0.055f + cb * tint, f * a);
    return 1;
  }
  gfx_cor(r, raio, 1, 1, 1, 0.05f * f * a);
  gfx_cor(r, raio, cr, cg, cb, gfx_foco_placa_alfa(cr, cg, cb) * f * a);
  if (!efeitosMinimos) gfx_brilho_topo(r, raio, 0.45f, 1.0f, 1.0f, 1.0f, 0.07f * f * a);
  // The accent ring only exists with "Contorno do vidro" on (owner 21/10).
  if (ajustes_vidro_contorno()) gfx_anel(r, raio, 2.0f, cr, cg, cb, 0.90f * f * a);
  return 1;
}
void gfx_vidro_cartao(GfxRect r, float raio, float foco, float a) {
  float f = foco < 0.0f ? 0.0f : (foco > 1.0f ? 1.0f : foco), cr, cg, cb;
  if (f <= 0.01f || a <= 0.001f) return;
  ajustes_acento(&cr, &cg, &cb);
  // "Contorno do vidro" OFF: no wire on the card, only a weak halo outside (the art covers the inside, so the highlight
  // stays outside, in the same drawing order as the caller). Before this, the outline was not read here: Home, Biblioteca
  // and Amigos ignored the option.
  if (!ajustes_vidro_contorno()) {
    gfx_anel_fora(r, raio, 1.0f, 9.0f, cr, cg, cb, 0.22f * f * a);
    return;
  }
  gfx_anel_fora(r, raio, 2.0f, 3.0f, cr, cg, cb, 0.96f * f * a);
}
// Casa (2026-12-18): LIQUID GLASS FOCUS AND SELECTION of buttons, pills and menu items. The light lens with white ink
// of 18/12 was replaced on 19/12 by the solid pill of the approved preview (see vidroBotaoFoco); the selection step
// (gfx_vidro_botao_sel) stays.
// Casa (2026-12-19): THE PRESS of Liquid Glass UI (glass-layer.tsx PRESS_SCALE 1.08 and PULSE 0.16 s, engine.ts
// SPRINGS.press omega 16 zeta 0.6; MIT, (c) 2026 Bilal Abdullah Gursen, see the GFX_VIDRO shader), which the owner
// asked for with the preview ("Quando si clicca o le animazioni"): OK down swells the focused glass button 8 % with a
// little bounce, OK up lets it settle back. A tap holds the swell at least PULSE, as theirs does, so a quick press
// still shows. Closed form between the events (their stepSpring), so it needs no step per frame.
#define VID_PRESS_W 16.0f
#define VID_PRESS_Z 0.6f
#define VID_PRESS_PULSO 160u
#define PRESS_ESCALA 1.08f
static struct { float x0, v0, alvo; Uint32 t0, baixoEm, soltarEm; } vidPress;
static void vidroPressEm(Uint32 agora, float *x, float *v) {
  float t = (float)(Uint32)(agora - vidPress.t0) / 1000.0f, d = vidPress.x0 - vidPress.alvo;
  float wd = VID_PRESS_W * sqrtf(1.0f - VID_PRESS_Z * VID_PRESS_Z), b, e, c, sn;
  if (t > 2.0f) { *x = vidPress.alvo; *v = 0.0f; return; }
  b = (vidPress.v0 + VID_PRESS_Z * VID_PRESS_W * d) / wd;
  e = expf(-VID_PRESS_Z * VID_PRESS_W * t); c = cosf(wd * t); sn = sinf(wd * t);
  *x = vidPress.alvo + e * (d * c + b * sn);
  *v = e * wd * (b * c - d * sn) - VID_PRESS_Z * VID_PRESS_W * (*x - vidPress.alvo);
}
static void vidroPressAlvo(Uint32 agora, float alvo) {
  float x, v;
  vidroPressEm(agora, &x, &v);
  vidPress.x0 = x; vidPress.v0 = v; vidPress.alvo = alvo; vidPress.t0 = agora;
}
// Casa (2026-12-19): on the TV the OK action runs on key DOWN (the engine waits for the pointer up), so the focus
// usually leaves the button in the same frame and the swell above is never seen (filmed on the Mi Box: menu Home,
// hero Dettagli, the detail "..."). So OK down also leaves a PULSE where the focus was: the Liquid Glass rim ring
// grows out of the pressed pill and fades, drawn at the end of the frame (gfx_vidro_press_desenhar), whatever the
// key does next. The pill is the last solid focus drawn in the previous frame (the topmost one: dialogs come later).
#define VID_PULSO_MS 420u
static struct { GfxRect r; float raio; unsigned quadro; } vidUltFoco;
static struct { GfxRect r; float raio; Uint32 t0; int ativo; } vidPulso;
// Casa (2026-12-19): THE GLOW OF A PRESS, ported from Liquid Glass UI (engine.ts flash/stepFlash/flashOf, GLOW and
// GLOW_SMALL; MIT, (c) 2026 Bilal Abdullah Gursen). Enter on a focused button lets light in at its centre: `glow`
// rises on a critically damped spring (omega riseSpeed) to the press level while the key is held and for at least
// `hold` 0.2 s, then fades (fadeSpeed 5.5); `spread` widens it (spreadSpeed 5). Presses before the last has faded add
// up, to 3. Radius = height x (reach + spread x far), amount = glow x 3.55 (shader: L^(1/(1+amount))). Small (round)
// buttons take GLOW_SMALL: reach 0.7, spread 0.7, riseSpeed 24 (mixed by `small` = 1 - smooth(2, 2.4, w / h)).
static struct { float glow, glowV, spread, spreadV, hold, level, pequeno, cx, cy; int tecla; Uint32 ult; } vidBrilho;
// The free-standing focused button of this frame (its resting rect, before the swell) and its content scale.
static struct { GfxRect r; float s; unsigned quadro; } vidConteudo;
static float vidroBrilhoAfinar(float pequeno, int qual) {
  // qual 0 = reach, 1 = spread, 2 = riseSpeed
  static const float G[3] = { 1.65f, 3.0f, 60.0f }, P[3] = { 0.7f, 0.7f, 24.0f };
  return G[qual] + (P[qual] - G[qual]) * pequeno;
}
// Their stepSpring for zeta = 1 (critically damped), closed form over dt.
static void vidroMolaCritica(float *x, float *v, float alvo, float w, float dt) {
  float d = *x - alvo, b = *v + w * d, e = expf(-w * dt);
  *x = alvo + (d + b * dt) * e;
  *v = (*v - w * b * dt) * e;
}
static void vidroBrilhoPasso(void) {
  Uint32 agora = SDL_GetTicks();
  float dt = (float)(Uint32)(agora - vidBrilho.ult) / 1000.0f;
  int aceso;
  if (vidBrilho.ult == agora) return;
  vidBrilho.ult = agora;
  if (vidBrilho.glow <= 0.0005f && vidBrilho.hold <= 0.0f && !vidBrilho.tecla) { vidBrilho.glow = vidBrilho.glowV = 0.0f; return; }
  if (dt > 0.05f) dt = 0.05f;
  aceso = vidBrilho.tecla || vidBrilho.hold > 0.0f;
  vidBrilho.hold -= dt; if (vidBrilho.hold < 0.0f) vidBrilho.hold = 0.0f;
  vidroMolaCritica(&vidBrilho.glow, &vidBrilho.glowV, aceso ? vidBrilho.level : 0.0f,
                   aceso ? vidroBrilhoAfinar(vidBrilho.pequeno, 2) : 5.5f, dt);
  vidroMolaCritica(&vidBrilho.spread, &vidBrilho.spreadV, aceso || vidBrilho.glow > 0.004f ? 1.0f : 0.0f, 5.0f, dt);
}
void gfx_vidro_premir(int baixo) {
  Uint32 agora = SDL_GetTicks();
  if (anim_politica_reduzida) { memset(&vidPress, 0, sizeof vidPress); vidPulso.ativo = 0; memset(&vidBrilho, 0, sizeof vidBrilho); return; }
  if (baixo && ajustes_vidro() && vidConteudo.quadro == gfx_quadro_n && vidConteudo.r.h > 0.0f) {
    GfxRect b = vidConteudo.r;
    float q = b.w / b.h, t = (q - 2.0f) / 0.4f;
    vidroBrilhoPasso();
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    if (vidBrilho.glow < 0.08f) vidBrilho.spread = vidBrilho.spreadV = 0.0f;
    vidBrilho.cx = b.x + b.w * 0.5f; vidBrilho.cy = b.y + b.h * 0.5f;
    vidBrilho.pequeno = 1.0f - t * t * (3.0f - 2.0f * t);
    vidBrilho.level = (vidBrilho.glow > 0.0f ? vidBrilho.glow : 0.0f) + 1.0f;
    if (vidBrilho.level > 3.0f) vidBrilho.level = 3.0f;
    vidBrilho.hold = 0.2f; vidBrilho.tecla = 1;
  }
  if (!baixo) vidBrilho.tecla = 0;
  if (baixo) { vidPress.baixoEm = agora; vidPress.soltarEm = 0; vidroPressAlvo(agora, 1.0f); return; }
  if (vidPress.alvo <= 0.0f) return;
  if ((Uint32)(agora - vidPress.baixoEm) < VID_PRESS_PULSO) vidPress.soltarEm = vidPress.baixoEm + VID_PRESS_PULSO;
  else { vidPress.soltarEm = 0; vidroPressAlvo(agora, 0.0f); }
}
// How swollen the pressed glass is now: 0 at rest, 1 held, a little past it on the bounce.
static float vidroPressAgora(void) {
  Uint32 agora = SDL_GetTicks();
  float x, v;
  if (anim_politica_reduzida) return 0.0f;
  // A key up that never came (OK opened the player or the app went to the background) must not leave the next
  // focused button swollen: after 2 s held the swell lets go by itself.
  if (vidPress.alvo > 0.0f && !vidPress.soltarEm && (Uint32)(agora - vidPress.baixoEm) > 2000u)
    vidroPressAlvo(agora, 0.0f);
  if (vidPress.soltarEm && (int)(agora - vidPress.soltarEm) >= 0) {
    Uint32 em = vidPress.soltarEm;
    vidPress.soltarEm = 0;
    vidroPressAlvo(em, 0.0f);
  }
  vidroPressEm(agora, &x, &v);
  return x;
}
// Casa (2026-12-19): THE HOVER SWELL of Liquid Glass UI (glass-layer.tsx HOVER_SCALE 1.04, HOVER_GROW 0.08 of the
// height, engine.ts SPRINGS.hoverX omega 17 zeta 0.42, hoverY omega 12 zeta 0.34, scale on SPRINGS.press; MIT, (c) 2026
// Bilal Abdullah Gursen). On the TV the focus is the hover: when it lands on a free-standing button the glass swells
// with the same wobbly springs (wider first, then taller), and stays swollen while focused. Step response from rest,
// closed form, keyed to the moment the focus arrived.
static float vidroMolaDegrau(float t, float w, float z) {
  float wd = w * sqrtf(1.0f - z * z);
  if (t <= 0.0f) return 0.0f;
  if (t > 2.0f) return 1.0f;
  return 1.0f - expf(-z * w * t) * (cosf(wd * t) + (z * w / wd) * sinf(wd * t));
}
static struct { float cx, cy; unsigned quadro; Uint32 t0; } vidHover;
// Casa (2026-12-19): the content of the focused button (label, glyph) takes their host scale: 1.04 on hover, 1.08
// held (glass-layer.tsx `target`, spring SPRINGS.press). The GLASS does not: the engine divides it by that scale
// (`k = lerp(1, 1.08, press) / s`), so on screen it only grows by 0.08 h per half axis and by the press. Callers wrap
// the content in gfx_vidro_conteudo_ini/fim; the scale is kept (vidConteudo) for the button drawn this frame.
static float vidHoverEscala = 1.0f;
static void vidroHover(GfxRect *r) {
  float cx = r->x + r->w * 0.5f, cy = r->y + r->h * 0.5f, t, gx, gy, g;
  Uint32 agora = SDL_GetTicks();
  if (anim_politica_reduzida) return;
  if (gfx_quadro_n - vidHover.quadro > 2u || fabsf(cx - vidHover.cx) > 6.0f || fabsf(cy - vidHover.cy) > 6.0f)
    vidHover.t0 = agora;
  vidHover.cx = cx; vidHover.cy = cy; vidHover.quadro = gfx_quadro_n;
  t = (float)(Uint32)(agora - vidHover.t0) / 1000.0f;
  gx = vidroMolaDegrau(t, 17.0f, 0.42f); gy = vidroMolaDegrau(t, 12.0f, 0.34f);
  vidHoverEscala = 1.0f + 0.04f * vidroMolaDegrau(t, 16.0f, 0.6f);
  g = r->h * 0.08f;
  { float hw = r->w * 0.5f + g * gx, hh = r->h * 0.5f + g * gy;
    r->x = cx - hw; r->y = cy - hh; r->w = 2.0f * hw; r->h = 2.0f * hh; }
}
// Casa (2026-12-19): LIQUID GLASS UI's DROP SHADOW under a button (github.com/bilalgursen/liquid-glass, MIT, (c) 2026
// Bilal Abdullah Gursen). Their values (glass-layer.tsx): amount 0.12 x lerp(0.55, 1, press), softness 34 x
// lerp(0.6, 1, press), offset 22 x lerp(0.5, 1, press), in design units of 1/120 of the glass height; the shape is
// GFX_SOMBRA's glass branch (uPar.y < 0). The quad is the glass grown by the room the far copy needs (1.5 x softness
// + 1.6 x offset, plus their 14-unit edge fade), so the shadow ends before the quad does. `quanto` scales the amount:
// 1 at rest; vidroBotaoFoco adds the press share on top.
static void vidroSombra(GfxRect r, float raio, float press, float quanto, float a) {
  float p = press < 0.0f ? 0.0f : (press > 1.0f ? 1.0f : press);
  float soft = 34.0f * (0.6f + 0.4f * p), off = 22.0f * (0.5f + 0.5f * p), u, M;
  GfxRect q;
  if (r.w <= 0.0f || r.h <= 0.0f || a <= 0.001f || quanto <= 0.0f || !vidroPronto()) return;
  u = r.h / 120.0f;
  M = (soft * 1.5f + off * 1.6f + 16.0f) * u;
  q.x = r.x - M; q.y = r.y - M; q.w = r.w + 2.0f * M; q.h = r.h + 2.0f * M;
  if (raio > 0.5f) raio = 0.5f;
  gfx_rect(q, 0, GFX_SOMBRA, 0.12f * 0.55f * quanto, 0.0f, -M / q.h, raio * r.h / q.h, soft, off, 0.0f, a);
}
void gfx_vidro_sombra(GfxRect r, float raio, float a) {
  if (!ajustes_vidro()) return;
  vidroSombra(r, raio, 0.0f, 1.0f, a);
}
static void vidroBotaoFoco(GfxRect r, float raio, float foco, float a, int halo) {
  float f = foco < 0.0f ? 0.0f : (foco > 1.0f ? 1.0f : foco), cr, cg, cb;
  // Casa (2026-12-19): `halo` marks the free-standing buttons, the only ones that swell (the clipped ones would be cut
  // by their strip).
  if (f <= 0.01f || a <= 0.001f || r.w <= 0.0f || r.h <= 0.0f) return;
  ajustes_acento(&cr, &cg, &cb);
  // Casa (2026-12-19): THE FOCUS OF LIQUID GLASS UI, ported (github.com/bilalgursen/liquid-glass, MIT, (c) 2026 Bilal
  // Abdullah Gursen). The approved preview turns focus into hover (main.tsx) and draws the focused TvButton with
  // material 'tinted', white, dark label: their tinted glass is NOT a flat fill but the colour thinning a little
  // towards the rim, with the whole light stack of the engine (top reflection, inner shading, rim light, caustic):
  // gfx_vidro_tinto, the TINTED branch of the GFX_VIDRO shader. On a free-standing button it swells with their hover
  // springs (vidroHover) and with their press scale 1.08 on OK. The owner rejected the invented "reflective" focus
  // ("Devi seguire le linee guida della libreria e adattare il loro codice"): nothing here is our own effect.
  if (halo && f >= 0.5f) {
    GfxRect r0 = r;
    float p = vidroPressAgora(), k = p * (PRESS_ESCALA - 1.0f);
    vidHoverEscala = 1.0f;
    vidroHover(&r);
    if (k > 0.0005f || k < -0.0005f) {
      float dx = r0.w * k * 0.5f, dy = r0.h * k * 0.5f;
      r.x -= dx; r.y -= dy; r.w += 2.0f * dx; r.h += 2.0f * dy;
    }
    vidConteudo.r = r0; vidConteudo.quadro = gfx_quadro_n;
    vidConteudo.s = vidHoverEscala + (PRESS_ESCALA - vidHoverEscala) * (p < 0.0f ? 0.0f : p);
    vidroBrilhoPasso();
    if (vidBrilho.glow > 0.004f && fabsf(r0.x + r0.w * 0.5f - vidBrilho.cx) < 4.0f &&
        fabsf(r0.y + r0.h * 0.5f - vidBrilho.cy) < 4.0f) {
      float tr = vidroBrilhoAfinar(vidBrilho.pequeno, 0), te = vidroBrilhoAfinar(vidBrilho.pequeno, 1);
      float sp = vidBrilho.spread < 0.0f ? 0.0f : vidBrilho.spread > 1.0f ? 1.0f : vidBrilho.spread;
      vidBrilhoProx[0] = r0.h * (tr + te * sp);
      vidBrilhoProx[1] = vidBrilho.glow * 3.55f;
    }
  }
  // Casa (2026-12-19): pressed, their shadow grows (amount 0.55 -> 1, softer, further): the share above the rest
  // shadow the button already cast (gfx_vidro_sombra), under the swollen glass.
  if (halo && f >= 0.5f && vidConteudo.quadro == gfx_quadro_n) {
    float pp = vidroPressAgora();
    if (pp > 0.01f) vidroSombra(r, raio, pp, (0.45f / 0.55f) * pp, f * a);
  }
  gfx_vidro_tinto(r, raio, cr, cg, cb, f * a);
  vidBrilhoProx[0] = vidBrilhoProx[1] = 0.0f;
  gfx_vidro_foco_visto(r, raio, f * a);
}
int gfx_vidro_conteudo_ini(GfxRect r) {
  float k = vidConteudo.s, cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
  if (vidConteudo.quadro != gfx_quadro_n || anim_politica_reduzida || (k > 0.9995f && k < 1.0005f)) return 0;
  if (fabsf(cx - (vidConteudo.r.x + vidConteudo.r.w * 0.5f)) > 2.0f ||
      fabsf(cy - (vidConteudo.r.y + vidConteudo.r.h * 0.5f)) > 2.0f) return 0;
  vidConteudoAnt = gfxTr;
  // Composed with the group transform the caller may be under (p -> o + (p - o) s + d), as one transform about the
  // button centre: s' = s k, d' = o + (c - o) s + d - c.
  { float s0 = gfxTr.on ? gfxTr.s : 1.0f, ox = gfxTr.on ? gfxTr.ox : cx, oy = gfxTr.on ? gfxTr.oy : cy;
    float dx = gfxTr.on ? gfxTr.dx : 0.0f, dy = gfxTr.on ? gfxTr.dy : 0.0f;
    gfxTr.on = 1; gfxTr.s = s0 * k;
    gfxTr.dx = ox + (cx - ox) * s0 + dx - cx; gfxTr.dy = oy + (cy - oy) * s0 + dy - cy;
    gfxTr.ox = cx; gfxTr.oy = cy; }
  return 1;
}
void gfx_vidro_conteudo_fim(int ini) { if (ini) gfxTr = vidConteudoAnt; }
void gfx_vidro_foco_visto(GfxRect r, float raio, float f) {
  if (f < 0.9f || r.w <= 0.0f || r.h <= 0.0f || giroOn || miniAtiva) return;
  // Kept in REAL screen pixels (the menu and the minis draw through a transform and a scale): the pulse is
  // drawn later, outside them.
  GFX_TR_RECT(r.x, r.y, r.w, r.h);
  if (escAtiva != 1.0f) { r.x *= escAtiva; r.y *= escAtiva; r.w *= escAtiva; r.h *= escAtiva; }
  // Only a pill seen whole: one cut by its list's clip or by the screen edge would get a ring around the hidden part.
  { const float sub[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
    double inteiro = (double)r.w * r.h * ((double)telaW / NV_TELA_W) * ((double)telaH / NV_TELA_H) /
                     ((double)telaRealW * (double)telaRealH);
    if (inteiro <= 0.0 || fillGpuArea(r, sub) < 0.97 * inteiro) return; }
  vidUltFoco.r = r; vidUltFoco.raio = raio; vidUltFoco.quadro = gfx_quadro_n;
}
// The press pulse (see gfx_vidro_premir): once per frame, after the app and before the overlays of main.c.
void gfx_vidro_press_desenhar(void) {
  // Casa (2026-12-19): the ring was our own effect, not the library's (Enter there is the press scale and the GLOW
  // light inside the glass): the owner wants their code only, so no ring is drawn. What is left is to keep the glow's
  // springs moving once per frame even when the pressed button is no longer drawn.
  vidPulso.ativo = 0;
  vidroBrilhoPasso();
}
void gfx_vidro_botao_foco(GfxRect r, float raio, float foco, float a) { vidroBotaoFoco(r, raio, foco, a, 1); }
// The same pill without the press swell, for pieces clipped inside a bar (the swell would end on a hard edge).
void gfx_vidro_botao_lente(GfxRect r, float raio, float foco, float a) { vidroBotaoFoco(r, raio, foco, a, 0); }
// Selected but not focused (current tab, chosen season, open settings group): a quiet white step and a faint ring.
void gfx_vidro_botao_sel(GfxRect r, float raio, float sel, float a) {
  float s = sel < 0.0f ? 0.0f : (sel > 1.0f ? 1.0f : sel);
  if (s <= 0.01f || a <= 0.001f || r.w <= 0.0f || r.h <= 0.0f) return;
  gfx_cor(r, raio, 1, 1, 1, (ajustes_vidro_contorno() ? 0.12f : 0.16f) * s * a);
  if (ajustes_vidro_contorno()) gfx_anel(r, raio, 1.5f, 1, 1, 1, 0.35f * s * a);
}
void gfx_vidro_pilula_cheia(GfxRect r, float raio, float foco, float a) {
  float f = foco < 0.0f ? 0.0f : (foco > 1.0f ? 1.0f : foco), cr, cg, cb;
  if (f <= 0.01f || a <= 0.001f) return;
  // Casa (2026-12-18): with glass on, the full pill becomes the Liquid Glass lens (every screen that used it
  // inherits it: seasons, shuffle, detail buttons, Library tabs, comments...). Since 19/12 that is the solid pill
  // with the contrast ink of gfx_vidro_tinta.
  // The lens WITHOUT the halo here: many callers sit in clipped strips and panels, where it would end on a hard
  // edge. The big free-standing buttons (detail, hero, botoes.c) call gfx_vidro_botao_foco themselves.
  if (ajustes_vidro()) { gfx_vidro_botao_lente(r, raio, f, a); return; }
  ajustes_acento(&cr, &cg, &cb);
  // Coloured accents supply their own frost, including Library tabs/chips
  // without a glass backing. 0.92 preserves >= 90 % of solid accent chroma.
  // White/grey keeps the solid pill of the reference.
  if (ajustes_vidro() && !efeitosMinimos) {
    float mx = cr > cg ? (cr > cb ? cr : cb) : (cg > cb ? cg : cb);
    float mn = cr < cg ? (cr < cb ? cr : cb) : (cg < cb ? cg : cb);
    if (mx - mn > 0.1f) {
      gfx_vidro_painel(r, raio, 0.55f, f * a);
      gfx_cor(r, raio, cr, cg, cb, GFX_VIDRO_ACENTO_ALFA * f * a);
      gfx_vidro_aro(r, raio, 1.0f, 1, 1, 1, 0.30f * f * a);
      gfx_brilho_topo(r, raio, 0.45f, 1.0f, 1.0f, 1.0f, 0.16f * f * a);
      return;
    }
  }
  gfx_cor(r, raio, cr, cg, cb, f * a);
}
// Text on the full pill: the ink that contrasts with the highlight (dark on a light highlight, white on a dark one);
// outside focus, the usual light gray.
int gfx_vidro_tinta(float foco) {
  if (foco < 0.5f) return 235;
  // Casa (2026-12-19): the glass focus is Liquid Glass UI's tinted glass in the accent colour (vidroBotaoFoco), with
  // the dark label of the approved preview (text-neutral-900) on white: the accent's contrast ink.
  return ajustes_acento_tinta(NULL, NULL, NULL) < 0.5f ? 20 : 255;
}
// Surface of a panel/pill IN THE HIGHLIGHT COLOR (main action at rest): the ordinary glass with a wash of the highlight
// and a rim in its color. With no highlight (white theme) it is one step lighter than the glass, with no color at all.
void gfx_vidro_painel_acento(GfxRect r, float raio, float fundo, float a) {
  float cr, cg, cb;
  if (r.w <= 0.0f || r.h <= 0.0f || a <= 0.001f) return;
  ajustes_acento(&cr, &cg, &cb);
  // Casa (2026-12-19): with a white or grey highlight the main action is the preview's primary TvButton: the same
  // clear glass with a stronger tint (0.45), no wash, no coloured rim. Only where gfx_vidro really draws the clear
  // pill (same size test, not over video): elsewhere vidClaroK is not read and the old wash and rim stay.
  if (raio >= 0.49f && r.h <= 130.0f && (gfx_vidro_liso || !gfx_vidro_ha_video(r))) { float mx = cr > cg ? (cr > cb ? cr : cb) : (cg > cb ? cg : cb);
    float mn = cr < cg ? (cr < cb ? cr : cb) : (cg < cb ? cg : cb);
    if (mx - mn <= 0.1f) { vidClaroK = 0.45f; gfx_vidro_painel(r, raio, fundo, a); vidClaroK = 0.20f; return; } }
  gfx_vidro_painel(r, raio, fundo, a);
  gfx_cor(r, raio, cr, cg, cb, 0.20f * a);
  gfx_vidro_aro(r, raio, 1.5f, cr, cg, cb, 0.55f * a);
}
void gfx_luz_canto(GfxRect r, float raio, float cx, float cy, float alcance,
                   float cr, float cg, float cb, float ca) {
  float x0, y0, x1, y1, dy, dx;
  if (r.w <= 0.0f || r.h <= 0.0f || ca <= 0.001f) return;
  // Outside the circle of radius `alcance` the shader writes alpha 0: draw
  // only the piece of the rect the circle can reach (uSub keeps vUv, so every
  // drawn fragment is the same). 2 px of slack; the glass light reaches about
  // a fifth of a side sheet, so most of its fill was alpha-0 fragments.
  x0 = (cx - alcance - 2.0f) / r.w; x1 = (cx + alcance + 2.0f) / r.w;
  y0 = (cy - alcance - 2.0f) / r.h; y1 = (cy + alcance + 2.0f) / r.h;
  dy = cy < 0.0f ? -cy : cy > r.h ? cy - r.h : 0.0f;   // nearest row inside the rect
  if (dy >= alcance) return;
  dx = sqrtf(alcance * alcance - dy * dy) + 2.0f;
  if ((cx - dx) / r.w > x0) x0 = (cx - dx) / r.w;
  if ((cx + dx) / r.w < x1) x1 = (cx + dx) / r.w;
  x0 = x0 < 0.0f ? 0.0f : x0; y0 = y0 < 0.0f ? 0.0f : y0;
  x1 = x1 > 1.0f ? 1.0f : x1; y1 = y1 > 1.0f ? 1.0f : y1;
  if (x1 <= x0 || y1 <= y0) return;
  if (progs[GFX_LUZ].sub < 0 || (x0 <= 0.0f && y0 <= 0.0f && x1 >= 1.0f && y1 >= 1.0f)) {
    gfx_rect(r, 0, GFX_LUZ, alcance / r.h, cx / r.w, cy / r.h, raio, cr, cg, cb, ca);
    return;
  }
  if (ambPendente) gfx_ambiente_descarregar();   // pending light first; deferred background stays deferred
  subAtual[0] = x0; subAtual[1] = y0; subAtual[2] = x1; subAtual[3] = y1;
  gfx_rect(r, 0, GFX_LUZ, alcance / r.h, cx / r.w, cy / r.h, raio, cr, cg, cb, ca);
  subAtual[0] = subAtual[1] = 0.0f; subAtual[2] = subAtual[3] = 1.0f;
}
// Transparent hole through which the device's video plane shows.
//
// It has to be with blending OFF. With blending on, writing alpha 0 only mixes with what is already in the destination
// and the final alpha stays 1: the surface stays opaque and the video stays invisible, with no error at all. And the alpha
// here is the compositing channel of the window, so this only has an effect with SDL_GL_ALPHA_SIZE 8 requested before the
// window is created.
// THE STRAIGHT HOLE IS A SCISSORED CLEAR, not a quad. The opaque full-screen quad (the video plane in the player, the
// trailer in the full highlight) went through the whole pipeline only to write (0,0,0,0); on a tile GPU the clear of a
// rectangle is the cheap path to the same result. The scissor covers exactly the pixels the quad would cover (pixel center
// inside the rect: from round(x0) to round(x1)), and the clip that was active comes back afterwards.
void gfx_furo(GfxRect r) {
  if (furosSuprimidos) return;
  float ex = (float)telaW / NV_TELA_W, ey = (float)telaH / NV_TELA_H;
  int x0, x1, y0, y1, cheia;
  GFX_TR_RECT(r.x, r.y, r.w, r.h);
  if (escAtiva != 1.0f) { r.x *= escAtiva; r.y *= escAtiva; r.w *= escAtiva; r.h *= escAtiva; }
  if (r.w <= 0.0f || r.h <= 0.0f) return;
  if (gfx_modos_desligados && ((gfx_modos_desligados >> (unsigned)GFX_COR) & 1ull)) return;
  cheia = r.x <= 0.0f && r.y <= 0.0f && r.x + r.w >= NV_TELA_W && r.y + r.h >= NV_TELA_H;
  // The pending light would stay on top of the hole if it came out after it; under a full-screen hole it would not appear in
  // any pixel.
  if (dinPendente) { if (cheia) dinPendente = 0; else dinDescarregar(); }
  if (ambPendente) { if (cheia) ambPendente = 0; else gfx_ambiente_descarregar(); }
  ambIntacta = 0;
  gfx_n_rect++;
  gfx_furo_reto = 1; gfx_furo_ret = r;
  vidroDesenho(r, 0, GFX_COR, 0, 0, 0, -1.0f, 0, 0, 0, 0);
  vidroFuro(r);
  { float area = (r.w * r.h) / (NV_TELA_W * NV_TELA_H) *
                 (subAtual[2] - subAtual[0]) * (subAtual[3] - subAtual[1]);
    if (gfx_rastro_grandes) printf("[qd-rect] furo %.0fx%.0f@%.0f,%.0f\n", r.w, r.h, r.x, r.y);
    gfx_fill += area; gfx_fill_modo[GFX_COR] += area;
    if (area >= 0.5f) gfx_n_cheio++; }
  x0 = (int)floorf(r.x * ex + 0.5f); x1 = (int)floorf((r.x + r.w) * ex + 0.5f);
  y0 = (int)floorf((NV_TELA_H - (r.y + r.h)) * ey + 0.5f);
  y1 = (int)floorf((NV_TELA_H - r.y) * ey + 0.5f);
  if (x1 <= x0 || y1 <= y0) return;
  GFX_OUTRO_INI();
  glEnable(GL_SCISSOR_TEST);
  glScissor(x0, y0, x1 - x0, y1 - y0);
  glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  if (recorteAtivo) glScissor(recorteBox[0], recorteBox[1], recorteBox[2], recorteBox[3]);
  else glDisable(GL_SCISSOR_TEST);
  GFX_OUTRO_FIM();
}

void gfx_furo_raio(GfxRect r, float raio) {
  if (furosSuprimidos) return;
  // The deferred background comes out BEFORE the hole, as in gfx_furo: resolved afterwards, ONE_MINUS_DST_ALPHA would paint
  // the gradient inside the hole and the video would vanish.
  GfxRect t = r;
  dinDescarregar();
  GFX_TR_RECT(t.x, t.y, t.w, t.h);
  if (escAtiva != 1.0f) { t.x *= escAtiva; t.y *= escAtiva; t.w *= escAtiva; t.h *= escAtiva; }
  vidroFuro(t);
  gfxBlend(0);
  gfx_rect(r, 0, GFX_COR, 0, 0, 0, raio, 0, 0, 0, 0);
  gfxBlend(1);
}

// The hole with corners AND the card's veil in a single pass. gfx_furo_raio + the veil-only GFX_JANELA were two layers of
// the card's size over the live video: the hole erases the pixel (0,0,0,0) and the veil mixes over zero, which is rgb*a and
// a. This one writes that result directly (SRC_ALPHA, ZERO / ONE, ZERO: the destination is ignored, it was going to be
// erased anyway). Same SDF, same discard of the corners, same pixel. `veu`, `rolada` and `exp` are those of gfx_rect/JANELA.
void gfx_furo_raio_veu(GfxRect r, float raio, float veu, float rolada, float exp, float ca) {
  if (furosSuprimidos) return;
  GfxRect t = r;
  dinDescarregar();
  GFX_TR_RECT(t.x, t.y, t.w, t.h);
  if (escAtiva != 1.0f) { t.x *= escAtiva; t.y *= escAtiva; t.w *= escAtiva; t.h *= escAtiva; }
  vidroFuro(t);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ZERO, GL_ONE, GL_ZERO);
  gfx_rect(r, 0, GFX_JANELA, veu, rolada, exp, raio, 0, 0, 0, ca);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

// PARTIAL HOLE: multiplies the color and alpha of the rectangle by 1 - a (a = 1 is gfx_furo). The highlight's trailer
// coming in and going out: the whole hole with the art at (1 - a) on top left the ramps of the art (alpha < 1 in the
// "vazar" over the Frost) open to the video plane down to a = 0.005, and then the Frost came back all at once
// (tests/pisca3_shot.c, home-stall: jump of 35 against 0.9).
void gfx_furo_alfa(GfxRect r, float a) {
  if (furosSuprimidos) return;
  GfxRect t = r;
  if (a >= 0.995f) { gfx_furo(r); return; }
  if (a <= 0.0f) return;
  if (dinPendente) dinDescarregar();
  if (ambPendente) gfx_ambiente_descarregar();
  ambIntacta = 0;
  GFX_TR_RECT(t.x, t.y, t.w, t.h);
  if (escAtiva != 1.0f) { t.x *= escAtiva; t.y *= escAtiva; t.w *= escAtiva; t.h *= escAtiva; }
  vidroFuro(t);
  glBlendFuncSeparate(GL_ZERO, GL_SRC_ALPHA, GL_ZERO, GL_SRC_ALPHA);
  gfx_rect(r, 0, GFX_COR, 0, 0, 0, 0.0f, 0, 0, 0, 1.0f - a);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

// Multiplies EVERYTHING already drawn in this frame (color and alpha, which is premultiplied on the surface) by `a`: where
// there was an opaque home there becomes home * a over the video plane * (1 - a). One full-screen quad.
void gfx_dissolver_tela(float a) {
  GfxRect t = { 0, 0, NV_TELA_W, NV_TELA_H };
  if (a >= 0.999f) return;
  if (a < 0.0f) a = 0.0f;
  glBlendFuncSeparate(GL_ZERO, GL_SRC_ALPHA, GL_ZERO, GL_SRC_ALPHA);
  { ESC_REAL_INI();
    gfx_rect(t, 0, GFX_COR, 0, 0, 0, 0.0f, 0, 0, 0, a);
    ESC_REAL_FIM(); }
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

void gfx_esqueleto(GfxRect r, float raio, float cr, float cg, float cb, float ca) {
  // With reduced animations, the surface stays still: it is the same "loading" with nothing passing over it.
  if (anim_politica_reduzida) { gfx_cor(r, raio, cr, cg, cb, ca); return; }
  // 1.8 s cycle: 1.35 s crossing (from -0.25 to 1.35 of the screen) and the rest with the wave outside, so the screen
  // breathes between one pass and the next.
  Uint32 ms = SDL_GetTicks() % 1800u;
  float onda = -0.25f + 1.60f * ((float)ms / 1350.0f);
  gfx_rect(r, 0, GFX_ESQUELETO, r.w / NV_TELA_W, onda, r.x / NV_TELA_W, raio,
           cr, cg, cb, ca);
}

void gfx_textura(GfxRect r, GLuint tex) {
  gfx_rect(r, tex, GFX_CARD, 0, 0, 0, 0.0f, 0, 0, 0, 1);
}

int gfx_snap_iniciar(int w, int h) {
  snapW = w; snapH = h;
  glGenTextures(1, &snapTex);
  glBindTexture(GL_TEXTURE_2D, snapTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);  // the bind above was from outside gfx_rect
  glGenFramebuffers(1, &snapFbo);
  GLint ant = fboLigado();
  glBindFramebuffer(GL_FRAMEBUFFER, snapFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, snapTex, 0);
  GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)ant);
  if (st != GL_FRAMEBUFFER_COMPLETE) {
    printf("snapshot indisponivel (fbo 0x%x) — seguindo sem ele\n", st);
    glDeleteFramebuffers(1, &snapFbo); glDeleteTextures(1, &snapTex);
    snapFbo = snapTex = 0;
    return 0;
  }
  return 1;
}

int gfx_snap_ok(void) { return snapFbo != 0; }

static unsigned snapGeracao;
int gfx_snap_ativo(void) { return snapAtivo; }
unsigned gfx_snap_geracao(void) { return snapGeracao; }
void gfx_snap_comecar(void) {
  if (!snapFbo || snapAtivo) return;
  snapGeracao++;
  gfx_ambiente_descarregar();   // the light is from the screen, not from the snapshot
  GFX_OUTRO_INI();
  snapTelaW = telaW; snapTelaH = telaH;
  telaW = snapW; telaH = snapH;
  snapAtivo = 1;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &snapFboAnt);
  glGetIntegerv(GL_VIEWPORT, snapVpAnt);
  glBindFramebuffer(GL_FRAMEBUFFER, snapFbo);
  // uTela stays in full-screen coordinates: the smaller viewport does the reduction by itself, and no layout code needs to
  // know that an FBO exists.
  glViewport(0, 0, snapW, snapH);
  GFX_OUTRO_FIM();
}

// 1 if the snapshot (still bound as the target) came out BLACK in the bottom bands of the left half, where there is home
// underneath the panel. Three lines of 1100 px read from the FBO: about 13 KB, only when the copy is (re)painted. It exists
// because the still copy of the Saved panel came out black on the TCL (Android) with no GL error: the owner's symptom is the
// home missing behind the Social.
int gfx_snap_vazio(int *maxCanal) {
  static unsigned char lin[1100 * 4];
  int k, i, mx = 0, n = snapW < 1100 ? snapW : 1100;
  if (!snapFbo || !snapAtivo) return 0;
  for (k = 0; k < 3; k++) {
    int y = snapH * (k == 0 ? 3 : k == 1 ? 5 : 7) / 10;
    glReadPixels(0, y, n, 1, GL_RGBA, GL_UNSIGNED_BYTE, lin);
    for (i = 0; i < n * 4; i += 4) {
      if (lin[i] > mx) mx = lin[i];
      if (lin[i + 1] > mx) mx = lin[i + 1];
      if (lin[i + 2] > mx) mx = lin[i + 2];
    }
  }
  if (maxCanal) *maxCanal = mx;
  return mx <= 3;
}

void gfx_snap_terminar(void) {
  if (!snapFbo || !snapAtivo) return;
  GFX_OUTRO_INI();
  telaW = snapTelaW; telaH = snapTelaH;
  snapAtivo = 0;
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)snapFboAnt);
  glViewport(snapVpAnt[0], snapVpAnt[1], snapVpAnt[2], snapVpAnt[3]);
  GFX_OUTRO_FIM();
}

void gfx_snap_desenhar(void) {
  if (!snapTex) return;
  GfxRect r = { 0, 0, NV_TELA_W, NV_TELA_H };
  gfx_tex_aspect_atual = 0.0f;
  { ESC_REAL_INI();
    gfx_rect(r, snapTex, GFX_SNAP, 0, 0.0f, 1.0f, 0.0f, 0, 0, 0, 1.0f);
    ESC_REAL_FIM(); }
}

void gfx_foto_liberar(void);
void gfx_snap_encerrar(void) {
  gfx_foto_liberar();   // Casa (2026-12-15): the section photo lives beside the snapshot and goes with it
#ifdef NV_TOUCH_UI
  snapGeracao++;
#endif
  if (snapFbo) glDeleteFramebuffers(1, &snapFbo);
  if (snapTex) glDeleteTextures(1, &snapTex);
  snapFbo = snapTex = 0;
}

// Casa (2026-12-15): THE PHOTO OF THE OUTGOING SECTION (top-bar section change slides like a card, owner 15/12). A
// second still copy, separate from the snapshot: the Discover sky and the Saved panel own that one and repaint it
// whenever they like, and the photo must survive the whole slide. It reuses the snapshot code by swapping the two
// targets for the length of the capture, so the viewport, clip and glass rules are the same tested ones.
static GLuint fotoFbo, fotoTex;
static int fotoW, fotoH, fotoTroca, fotoOk;
static void fotoTrocarAlvo(void) {
  GLuint f = snapFbo, t = snapTex; int w = snapW, h = snapH;
  snapFbo = fotoFbo; snapTex = fotoTex; snapW = fotoW; snapH = fotoH;
  fotoFbo = f; fotoTex = t; fotoW = w; fotoH = h;
}
int gfx_foto_comecar(void) {
  if (snapAtivo || fotoTroca) return 0;
  fotoOk = 0;
  fotoTrocarAlvo();
  if (!snapFbo && !gfx_snap_iniciar((int)NV_TELA_W, (int)NV_TELA_H)) { fotoTrocarAlvo(); return 0; }
  gfx_snap_comecar();
  if (!snapAtivo) { fotoTrocarAlvo(); return 0; }
  fotoTroca = 1;
  furosSuprimidos = 1;   // a video hole would come out black in the photo: keep what is painted under it
  return 1;
}
void gfx_foto_terminar(void) {
  if (!fotoTroca) return;
  gfx_snap_terminar();
  fotoTrocarAlvo();
  fotoTroca = 0;
  furosSuprimidos = 0;
  fotoOk = 1;
}
int gfx_foto_ok(void) { return fotoOk && fotoTex; }
void gfx_foto_desenhar(float dx) {
  if (!fotoOk || !fotoTex) return;
  GfxRect r = { dx, 0, NV_TELA_W, NV_TELA_H };
  gfx_tex_aspect_atual = 0.0f;
  { ESC_REAL_INI();
    gfx_rect(r, fotoTex, GFX_SNAP, 0, 0.0f, 1.0f, 0.0f, 0, 0, 0, 1.0f);
    ESC_REAL_FIM(); }
}
// 6 MB of texture: given back as soon as the slide ends.
void gfx_foto_liberar(void) {
  if (fotoTroca) return;
  if (fotoFbo) glDeleteFramebuffers(1, &fotoFbo);
  if (fotoTex) glDeleteTextures(1, &fotoTex);
  fotoFbo = fotoTex = 0; fotoOk = 0;
}

// --- icones ------------------------------------------------------------------
static char dirIcones[512];
static GLuint smartphoneTex;
static int smartphoneTentou;

// The TPK updates only libnuvio.so: res/art may still come from a package older than the phone button. A new essential icon
// has to go along with the core. It is the SAME Lucide PNG of the package, with no approximate drawing; 1244 bytes in the
// binary and 64 KiB of texture, only when used for the first time. It does not go through the file cache: the absence of old
// art does not enter the decode/fallback cycle, nor leave the button empty. A decode or allocation failure does not turn into
// per-frame work either; closing the context allows another attempt.
static GLuint smartphoneObter(void) {
  SDL_RWops *rw;
  SDL_Surface *s, *rgba;
  if (smartphoneTentou) return smartphoneTex;
  smartphoneTentou = 1;
  rw = SDL_RWFromConstMem(gfx_smartphone_png, sizeof gfx_smartphone_png);
  s = rw ? IMG_Load_RW(rw, 1) : NULL;
  if (!s) return 0;
  rgba = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0);
  SDL_FreeSurface(s);
  if (!rgba) return 0;
  glGenTextures(1, &smartphoneTex);
  if (smartphoneTex) {
    glBindTexture(GL_TEXTURE_2D, smartphoneTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, rgba->w, rgba->h, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, rgba->pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gfx_tex_esquecer(0);
  }
  SDL_FreeSurface(rgba);
  return smartphoneTex;
}

// Casa (2026-12-18): UI icons are RESIDENT. Through the art cache (tex_obter_larg) they competed with the
// backdrops: on the Mi Box the cache lives at its ceiling (120/128 MB), each carousel slide evicted the
// small icons and they came back a few frames after the labels, so "Resume" showed without its play
// triangle and the "more" button showed empty (owner photo of the Opera hero, 18/12). Now each icon
// is read once from the local package (a 128 px PNG, about 1 ms) and kept for the whole GL context,
// so an icon is drawn in the same frame as its label. 64 KiB of texture each; the app uses a few dozen.
#define ICONES_FIXAS_MAX 96
typedef struct { char nome[40]; GLuint tex; } IconeFixa;
static IconeFixa iconesFixas[ICONES_FIXAS_MAX];
static int nIconesFixas;

static GLuint iconeFixaObter(const char *nome, int *cheia) {
  char cam[600];
  SDL_Surface *s, *rgba;
  IconeFixa *f;
  int i, pot;
  *cheia = 0;
  for (i = 0; i < nIconesFixas; i++)
    if (!strcmp(iconesFixas[i].nome, nome)) return iconesFixas[i].tex;
  if (nIconesFixas >= ICONES_FIXAS_MAX || strlen(nome) >= sizeof iconesFixas[0].nome) { *cheia = 1; return 0; }
  f = &iconesFixas[nIconesFixas++];
  snprintf(f->nome, sizeof f->nome, "%s", nome);
  f->tex = 0;   // one attempt per context: a missing file does not become per-frame disk work
  snprintf(cam, sizeof cam, "%s/%s.png", dirIcones, nome);
  s = IMG_Load(cam);
  if (!s) { printf("[icone] not found: %s\n", nome); return 0; }
  rgba = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0);
  SDL_FreeSurface(s);
  if (!rgba) return 0;
  // Power-of-two icons get mipmaps: a 128 px file drawn at 26 px with plain LINEAR sampling aliases
  // (the art cache used to shrink it to the drawing width instead).
  pot = rgba->w > 0 && rgba->h > 0 && !(rgba->w & (rgba->w - 1)) && !(rgba->h & (rgba->h - 1));
  glGenTextures(1, &f->tex);
  if (f->tex) {
    glBindTexture(GL_TEXTURE_2D, f->tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, rgba->w, rgba->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba->pixels);
    if (pot) {   // the pyramid is built on the CPU, as the art cache does on Android (see "CPU PYRAMID" in tex_cache.c)
      SDL_Surface *ant = rgba, *niv;
      int lv = 1, w = rgba->w, h = rgba->h;
      while ((w > 1 || h > 1) && (niv = tex_reduzir(ant, w > 1 ? w / 2 : 1, h > 1 ? h / 2 : 1)) != NULL) {
        w = niv->w; h = niv->h;
        glTexImage2D(GL_TEXTURE_2D, lv++, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, niv->pixels);
        if (ant != rgba) SDL_FreeSurface(ant);
        ant = niv;
      }
      if (ant != rgba) SDL_FreeSurface(ant);
      if (w > 1 || h > 1) pot = 0;   // incomplete pyramid: sample level 0 only
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, pot ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gfx_tex_esquecer(0);
  }
  SDL_FreeSurface(rgba);
  return f->tex;
}

static void iconesEncerrar(void) {
  int i;
  if (smartphoneTex) {
    gfx_tex_esquecer(smartphoneTex);
    glDeleteTextures(1, &smartphoneTex);
  }
  smartphoneTex = 0;
  smartphoneTentou = 0;
  for (i = 0; i < nIconesFixas; i++)
    if (iconesFixas[i].tex) {
      gfx_tex_esquecer(iconesFixas[i].tex);
      glDeleteTextures(1, &iconesFixas[i].tex);
    }
  nIconesFixas = 0;
}

void gfx_icones_dir(const char *dirArte) {
  snprintf(dirIcones, sizeof dirIcones, "%s/icones", dirArte ? dirArte : ".");
}

void gfx_icone(GfxRect r, const char *nome, float cr, float cg, float cb, float ca) {
  char cam[600];
  GLuint t;
  int cheia = 0;
  if (!nome || !nome[0] || ca <= 0.0f || r.w <= 0.0f || r.h <= 0.0f) return;
  if (!strcmp(nome, "aj_smartphone")) t = smartphoneObter();
  else if (dirIcones[0] && ((t = iconeFixaObter(nome, &cheia)) != 0 || !cheia)) {
    // resident icon (see iconeFixaObter); a name that failed once stays absent, as before
  } else {
    if (!dirIcones[0]) return;
    // ABSOLUTE path: the app's working directory is not the art folder, and with a relative path IMG_Load fails and the icon
    // disappears with no error. The same trap is already documented in extras_caminho_marca.
    snprintf(cam, sizeof cam, "%s/%s.png", dirIcones, nome);
    // Requests it by drawing width: a 38px icon does not need the 128 of the file, and the per-use cap is what keeps the cache
    // out of the red.
    t = tex_obter_larg(cam, r.w);
  }
  if (!t) return;
  gfx_tex_aspect_atual = 0.0f;   // o arquivo ja e quadrado
  gfx_rect(r, t, GFX_MARCA, 0, 0, 0, 0.0f, cr, cg, cb, ca);
}

void gfx_recorte(float x, float y, float w, float h) {
  GFX_OUTRO_INI();
  if (w <= 0.0f || h <= 0.0f) { glEnable(GL_SCISSOR_TEST); glScissor(0, 0, 0, 0);
                                recorteAtivo = 1; memset(recorteBox, 0, sizeof recorteBox);
                                GFX_OUTRO_FIM(); return; }
  // Two conversions happen here, and nowhere else in the app:
  //
  // 1. glScissor counts from the BOTTOM LEFT corner; the rest works with y growing downward.
  // 2. glScissor speaks in BUFFER PIXELS, not layout coordinates. On a retina screen the buffer is twice the size, and
  //    without the scale the scissor covered a quarter of the requested area: the side menu lost its first two items and
  //    the labels came out cut in the middle of the word.
  float ex = (float)telaW / NV_TELA_W, ey = (float)telaH / NV_TELA_H;
  GFX_TR_RECT(x, y, w, h);
  if (escAtiva != 1.0f) { x *= escAtiva; y *= escAtiva; w *= escAtiva; h *= escAtiva; }
  int yy = (int)((NV_TELA_H - (y + h)) * ey);
  if (miniAtiva) {   // layout -> pixel of the thumbnail target
    ex = ey = miniEsc;
    x -= miniX0;
    yy = (int)((float)miniPxH - (y + h - miniY0) * miniEsc);
  }
  glEnable(GL_SCISSOR_TEST);
  glScissor((int)(x * ex), yy, (int)(w * ex), (int)(h * ey));
  recorteAtivo = 1;
  recorteBox[0] = (int)(x * ex); recorteBox[1] = yy;
  recorteBox[2] = (int)(w * ex); recorteBox[3] = (int)(h * ey);
  GFX_OUTRO_FIM();
}
void gfx_sem_recorte(void) { glDisable(GL_SCISSOR_TEST); recorteAtivo = 0; }

static int criaAlvo(int i, int w, int h) {
  glGenTextures(1, &borTex[i]);
  glBindTexture(GL_TEXTURE_2D, borTex[i]);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);  // the bind above was from outside gfx_rect
  glGenFramebuffers(1, &borFbo[i]);
  GLint ant = fboLigado();
  glBindFramebuffer(GL_FRAMEBUFFER, borFbo[i]);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, borTex[i], 0);
  GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)ant);
  return st == GL_FRAMEBUFFER_COMPLETE;
}

int gfx_borrao_iniciar(int w, int h) {
  borW = w; borH = h;
  // 0/1 = detail pair (Gaussian ping-pong), 2/3 = home pair
  if (!criaAlvo(0, w, h) || !criaAlvo(1, w, h) ||
      !criaAlvo(2, w, h) || !criaAlvo(3, w, h)) {
    gfx_borrao_encerrar();
    printf("desfoque indisponivel: seguindo sem ele\n");
    return 0;
  }
  return 1;
}

// Draws the art into the target and runs the Gaussian twice. It only runs when the art changes: the result stays stored
// in the texture.
void gfx_borrao_gerar(int via, unsigned int tex, float texAspecto) {
  int a0 = via ? 2 : 0, a1 = via ? 3 : 1;
  if (!borFbo[a0] || !tex) return;
  GfxRect cheio = { 0, 0, NV_TELA_W, NV_TELA_H };
  gfx_ambiente_descarregar();   // pending and of the screen, not of this target
  { static int nLog;   // #318: the FBO blur runs when the new screen brings new art
    if (nLog < 40) { nLog++; printf("[transicao] desfoque de fundo (FBO %s) t=%u\n", via ? "home" : "detalhe", (unsigned)SDL_GetTicks()); } }
  ESC_REAL_INI();
  GFX_OUTRO_INI();
  GLint fboAnt = fboLigado(), vpAnt[4];
  glGetIntegerv(GL_VIEWPORT, vpAnt);
  gfxBlend(0);
  glViewport(0, 0, borW, borH);

  glBindFramebuffer(GL_FRAMEBUFFER, borFbo[a0]);
  // The three passes cover the whole target, opaque: what was in it does not matter, and saying so to the tile GPU saves
  // reading it.
  gpun_descartar_cor(0);
  gfx_tex_aspect_atual = texAspecto;
  gfx_rect(cheio, tex, GFX_SNAP, 0, 0, 0, 0.0f, 0, 0, 0, 1.0f);
  gfx_tex_aspect_atual = 0.0f;

  // The step is bigger than one texel: with a one-texel step the blur barely covers 4px of the target, which stretched 4x
  // still leaves the structure of the image visible.
  float px = NV_BLUR_PASSO / (float)borW, py = NV_BLUR_PASSO / (float)borH;
  glBindFramebuffer(GL_FRAMEBUFFER, borFbo[a1]);
  gpun_descartar_cor(0);
  gfx_rect(cheio, borTex[a0], GFX_BLUR, 0, px, 0.0f, 0.0f, 0, 0, 0, 1.0f);
  glBindFramebuffer(GL_FRAMEBUFFER, borFbo[a0]);
  gpun_descartar_cor(0);
  gfx_rect(cheio, borTex[a1], GFX_BLUR, 0, 0.0f, py, 0.0f, 0, 0, 0, 1.0f);

  gfxBlend(1);
  // Goes back to the target from BEFORE (the window, or the internal target of level 2), not to 0.
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fboAnt);
  glViewport(vpAnt[0], vpAnt[1], vpAnt[2], vpAnt[3]);
  GFX_OUTRO_FIM();
  ESC_REAL_FIM();
}

void gfx_borrao_desenhar(int via, GfxRect r, float alpha) {
  int a0 = via ? 2 : 0;
  if (!borTex[a0]) return;
  gfx_tex_aspect_atual = 0.0f;
  gfx_rect(r, borTex[a0], GFX_FUNDO, 0, 0, 0, 0.0f, 0, 0, 0, alpha);
}

void gfx_borrao_encerrar(void) {
  for (int i = 0; i < 4; i++) {
    if (borFbo[i]) { glDeleteFramebuffers(1, &borFbo[i]); borFbo[i] = 0; }
    if (borTex[i]) { glDeleteTextures(1, &borTex[i]); borTex[i] = 0; }
  }
}

// --- BLURRED THUMBNAIL (blurUnwatchedEpisodes, #133) ------------------------
//
// The "Desfocar nao assistidos" setting was read from the account and the Settings screen and WAS NOT USED ANYWHERE:
// ajustes_desfocar_nao_assistidos() had only one caller, the account test. On the LG, the Mac and the Tizen the card
// came out sharp.
//
// WHY IT IS DONE THIS WAY, and not as a direct blur shader on the card: a 2D kernel per pixel would cost dozens of
// texture reads in each of the 640x414 pixels of each card, every frame, and the detail page is already the screen that
// moves close to the fill limit (see gfx_fill). Not even mipmap with bias helps: on Tizen, WebGL 1 refuses a pyramid on
// an NPOT texture (tex_cache.c), and the episode still is almost never a power of two.
//
// Here the art is reduced ONCE to a 96x54 target by the two GFX_BLUR passes that the detail background already uses, and
// the result is stored. In the frame, the card draws that tiny texture stretched with linear filtering: the same cost as a
// sharp card. The generation is two 96x54 quads, limited to NV_DESF_POR_QUADRO per frame.
#define NV_DESF_N 16            // cards visiveis + folga para a rolagem
#define NV_DESF_POR_QUADRO 2
// Gaussian step in texels of the target. With 9 samples the blur reaches +-4 steps: 1.6 * 4 / 96 = ~6.7% of the width to
// each side, ~43 px on a 640 card. The face and text of the still disappear; the color and the composition remain.
#define NV_DESF_PASSO 1.6f
// The art arrives 480 px wide (16:9 -> 270 high). The reduction goes in two passes, 480x270 -> 96x270 -> 96x54, each one
// shrinking only one axis, with taps one texel apart in the art. A direct pass read one line in five (aliasing): the
// background became a sparse sample of the image, with blotches and stripes.
#define NV_DESF_SRC_W 480
#define NV_DESF_MID_H 270

typedef struct { GLuint src, tex; unsigned long chave, uso; } Desf;
static Desf desf[NV_DESF_N];
static GLuint desfFbo = 0, desfTmp = 0, desfTmp2 = 0, desfMid = 0;
static int desfFalhou = 0;
static unsigned long desfRelogio = 0;

static unsigned long desfHash(const char *s) {
  unsigned long h = 5381;
  if (s) while (*s) h = h * 33u + (unsigned char)*s++;
  return h;
}

static void desfEsquecerFonte(GLuint tex) {
  for (int i = 0; i < NV_DESF_N; i++)
    if (desf[i].src == tex) { desf[i].src = 0; desf[i].chave = 0; }
}

static GLuint desfNovaTex(int w, int h) {
  GLuint t = 0;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  // RGBA and not RGB: it is the only format that WebGL 1 GUARANTEES to be renderable.
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA,
               GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);  // the bind above was from outside gfx_rect
  return t;
}

static int desfPreparar(void) {
  GLenum st;
  if (desfFbo) return 1;
  if (desfFalhou) return 0;
  desfMid = desfNovaTex(NV_DESF_W, NV_DESF_MID_H);
  desfTmp = desfNovaTex(NV_DESF_W, NV_DESF_H);
  desfTmp2 = desfNovaTex(NV_DESF_W, NV_DESF_H);
  glGenFramebuffers(1, &desfFbo);
  glBindFramebuffer(GL_FRAMEBUFFER, desfFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, desfTmp, 0);
  st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if (st != GL_FRAMEBUFFER_COMPLETE) {
    printf("[desfoque] alvo da miniatura incompleto (0x%x): cards sem desfoque\n",
           (unsigned)st);
    fflush(stdout);
    desfFalhou = 1;
    desfEncerrar();
    return 0;
  }
  return 1;
}

// One blur/reduction pass from src to dst (w x h). ux/uy: step in uv.
static void desfPasso(GLuint src, GLuint dst, int w, int h, float ux, float uy) {
  GfxRect cheio = { 0, 0, NV_TELA_W, NV_TELA_H };
  glBindFramebuffer(GL_FRAMEBUFFER, desfFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst, 0);
  glViewport(0, 0, w, h);
  gpun_descartar_cor(0);
  gfx_rect(cheio, src, GFX_BLUR, 0, ux, uy, 0.0f, 0, 0, 0, 1.0f);
}

GLuint gfx_desfocado(GLuint src, const char *chave) {
  unsigned long h = desfHash(chave);
  int i, vago = -1;
  if (!src) return 0;
  desfRelogio++;
  for (i = 0; i < NV_DESF_N; i++)
    if (desf[i].tex && desf[i].src == src && desf[i].chave == h) {
      desf[i].uso = desfRelogio;
      return desf[i].tex;
    }
  if (desfGeradosQuadro >= NV_DESF_POR_QUADRO) return 0;
  gfx_ambiente_descarregar();   // pending and of the screen, not of this target
  { static int nLog;   // #318: idem, a copia desfocada de um cartaz
    if (nLog < 40) { nLog++; printf("[transicao] copia desfocada (FBO) t=%u\n", (unsigned)SDL_GetTicks()); } }
  // Victim: the first one without a source, otherwise the one used longest ago.
  for (i = 0; i < NV_DESF_N; i++)
    if (!desf[i].src) { vago = i; break; }
  if (vago < 0) {
    vago = 0;
    for (i = 1; i < NV_DESF_N; i++)
      if (desf[i].uso < desf[vago].uso) vago = i;
  }
  {
    GLint fboAnt = 0, vp[4];
    GLboolean tesoura = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean mistura = glIsEnabled(GL_BLEND);
    GLuint dst;
    float aspAnt = gfx_tex_aspect_atual;
    // State read from GL on purpose, and only here: the card may be drawn inside the home snapshot or under gfx_recorte, and
    // blindly going back to framebuffer 0 with the screen viewport would spoil both. It costs one glGet per NEW thumbnail, not
    // per frame.
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fboAnt);
    glGetIntegerv(GL_VIEWPORT, vp);
    if (!desfPreparar()) { glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fboAnt); return 0; }
    if (!desf[vago].tex) desf[vago].tex = desfNovaTex(NV_DESF_W, NV_DESF_H);
    dst = desf[vago].tex;
    ESC_REAL_INI();
    GFX_OUTRO_INI();
    glDisable(GL_SCISSOR_TEST);
    gfxBlend(0);
    gfx_tex_aspect_atual = 0.0f;   // a arte INTEIRA, esticada; o card recorta depois
    // Writing into an FBO flips the y axis (see GFX_SNAP): each pass flips it, and the four leave the result upright for the
    // GFX_CARD, like an ordinary art.
    // 1-2: reduction, horizontal and then vertical, taps one texel apart in the art.
    desfPasso(src, desfMid, NV_DESF_W, NV_DESF_MID_H, 1.0f / NV_DESF_SRC_W, 0.0f);
    desfPasso(desfMid, desfTmp, NV_DESF_W, NV_DESF_H, 0.0f, 1.0f / NV_DESF_MID_H);
    // 3-4: Gaussian blur, horizontal and then vertical, on the 96x54 target.
    desfPasso(desfTmp, desfTmp2, NV_DESF_W, NV_DESF_H, NV_DESF_PASSO / (float)NV_DESF_W, 0.0f);
    desfPasso(desfTmp2, dst, NV_DESF_W, NV_DESF_H, 0.0f, NV_DESF_PASSO / (float)NV_DESF_H);
    gfx_tex_aspect_atual = aspAnt;
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fboAnt);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    gfxBlend(mistura);
    if (tesoura) glEnable(GL_SCISSOR_TEST);
    GFX_OUTRO_FIM();
    ESC_REAL_FIM();
  }
  desf[vago].src = src;
  desf[vago].chave = h;
  desf[vago].uso = desfRelogio;
  desfGeradosQuadro++;
  return desf[vago].tex;
}

// ONE-TIME DIAGNOSTIC (fundo.c, "Arte borrada"): one pixel of the blurred copy `tex` (u from the left, v from the top, 0..1).
// The copy comes out upright, so row 0 of the target is the top of the image. Returns 0 if `tex` is not a copy.
int gfx_desfocado_px(GLuint tex, float u, float v, unsigned char rgb[3]) {
  unsigned char px[4];
  GLint ant;
  int i, x, y, achou = 0;
  for (i = 0; i < NV_DESF_N; i++) if (tex && desf[i].tex == tex) achou = 1;
  if (!achou || !desfFbo) return 0;
  x = (int)(u * NV_DESF_W); y = (int)(v * NV_DESF_H);
  if (x < 0) x = 0; if (x >= NV_DESF_W) x = NV_DESF_W - 1;
  if (y < 0) y = 0; if (y >= NV_DESF_H) y = NV_DESF_H - 1;
  ant = fboLigado();
  glBindFramebuffer(GL_FRAMEBUFFER, desfFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
  glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, desfTmp, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)ant);
  rgb[0] = px[0]; rgb[1] = px[1]; rgb[2] = px[2];
  return 1;
}

static void desfEncerrar(void) {
  for (int i = 0; i < NV_DESF_N; i++) {
    if (desf[i].tex) { gfx_tex_esquecer(desf[i].tex); glDeleteTextures(1, &desf[i].tex); }
    desf[i].tex = desf[i].src = 0; desf[i].chave = desf[i].uso = 0;
  }
  if (desfFbo) { glDeleteFramebuffers(1, &desfFbo); desfFbo = 0; }
  if (desfTmp) { gfx_tex_esquecer(desfTmp); glDeleteTextures(1, &desfTmp); desfTmp = 0; }
  if (desfTmp2) { gfx_tex_esquecer(desfTmp2); glDeleteTextures(1, &desfTmp2); desfTmp2 = 0; }
  if (desfMid) { gfx_tex_esquecer(desfMid); glDeleteTextures(1, &desfMid); desfMid = 0; }
}

// --- THUMBNAIL ---------------------------------------------------------------------
// A real screen drawn on its own target and shown reduced (the preview of Novidades, the inspector of the Guia de uso). The
// drawing stays in layout coordinates: uTela and the viewport do the reduction, as in the snapshot, and the region
// [x0, x0 + w/esc] x [y0, y0 + h/esc] of the layout covers the whole target.
static GLint miniFboAnt, miniVpAnt[4];
static int miniRecAnt;
int gfx_mini_alvo(GfxMini *m, int w, int h) {
  GLint ant;
  GLenum st;
  if (m->fbo && m->w == w && m->h == h) return 1;
  gfx_mini_liberar(m);
  glGenTextures(1, &m->tex);
  glBindTexture(GL_TEXTURE_2D, m->tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);
  glGenFramebuffers(1, &m->fbo);
  ant = fboLigado();
  glBindFramebuffer(GL_FRAMEBUFFER, m->fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m->tex, 0);
  st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)ant);
  m->w = w; m->h = h;
  if (st != GL_FRAMEBUFFER_COMPLETE) { gfx_mini_liberar(m); return 0; }
  return 1;
}
int gfx_mini_ativo(void) { return miniAtiva; }
void gfx_mini_comecar(GfxMini *m, float x0, float y0, float esc) {
  if (!m->fbo || miniAtiva || esc <= 0.0f) return;
  // The pending background (light, deferred Frost, Dynamic background) belongs to the SCREEN: it comes out on it before the
  // drawing goes to the thumbnail target.
  gfx_ambiente_descarregar();
  GFX_OUTRO_INI();
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &miniFboAnt);
  glGetIntegerv(GL_VIEWPORT, miniVpAnt);
  miniRecAnt = recorteAtivo;
  glBindFramebuffer(GL_FRAMEBUFFER, m->fbo);
  glDisable(GL_SCISSOR_TEST);
  recorteAtivo = 0;
  glClearColor(0, 0, 0, 0);
  glClear(GL_COLOR_BUFFER_BIT);
  // The thumbnail is a REAL 1920x1080 screen reduced: inside it there is no enlarged layer (escala.h), whoever draws it.
  miniEscAnt = escAtiva; escAtiva = 1.0f;
  miniTrAnt = gfxTr; gfxTr.on = 0; miniDeslAnt = gfxDeslX; gfxDeslX = 0.0f; miniDeslAntY = gfxDeslY; gfxDeslY = 0.0f;
  miniAtiva = 1; miniPxW = m->w; miniPxH = m->h;
  miniX0 = x0; miniY0 = y0; miniEsc = esc;
  uTelaW = x0 + (float)m->w / esc;
  uTelaH = y0 + (float)m->h / esc;
  glViewport((GLint)(-x0 * esc), 0, (GLsizei)(uTelaW * esc + 0.5f), (GLsizei)(uTelaH * esc + 0.5f));
  GFX_OUTRO_FIM();
}
void gfx_mini_terminar(void) {
  if (!miniAtiva) return;
  GFX_OUTRO_INI();
  miniAtiva = 0;
  escAtiva = miniEscAnt;
  gfxTr = miniTrAnt; gfxDeslX = miniDeslAnt; gfxDeslY = miniDeslAntY;
  uTelaW = NV_TELA_W; uTelaH = NV_TELA_H;
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)miniFboAnt);
  glViewport(miniVpAnt[0], miniVpAnt[1], miniVpAnt[2], miniVpAnt[3]);
  glDisable(GL_SCISSOR_TEST);
  if (miniRecAnt) { glEnable(GL_SCISSOR_TEST); glScissor(recorteBox[0], recorteBox[1], recorteBox[2], recorteBox[3]); }
  recorteAtivo = miniRecAnt;
  GFX_OUTRO_FIM();
}
void gfx_tex_aquecer(GLuint tex) {
  if (!tex || !progs[GFX_SNAP].prog || miniAtiva || snapAtivo) return;
  if (!gfx_mini_alvo(&warmAlvo, 1, 1)) return;
  GLfloat clear[4];
  float grupo = gfx_opacidade_grupo, aspecto = gfx_tex_aspect_atual;
  glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
  gfx_mini_comecar(&warmAlvo, 0, 0, 1.0f / NV_TELA_W);
  gfx_opacidade_grupo = 1.0f; gfx_tex_aspect_atual = 0.0f;
  gfx_rect((GfxRect){0, 0, NV_TELA_W, NV_TELA_W}, tex, GFX_SNAP,
           0, 0, 1, 0, 1, 1, 1, 1);
  gfx_mini_terminar();
  gfx_opacidade_grupo = grupo; gfx_tex_aspect_atual = aspecto;
  glClearColor(clear[0], clear[1], clear[2], clear[3]);
}

void gfx_mini_desenhar(const GfxMini *m, GfxRect r, float raioPx, float a) {
  if (!m->tex || r.w < 1.0f || r.h < 1.0f) return;
  gfx_tex_aspect_atual = 0.0f;
  gfx_rect(r, m->tex, GFX_MINI, 0, 0, 0, raioPx / r.h, 1, 1, 1, a);
}
// Inside the thumbnail: the image disappears in the `r` rectangle (layout), from nothing at the top to `alfa` at the base:
// the mask-image of the mockup. Multiplies the color and alpha of the target (the GFX_MINI undoes the color on reading).
void gfx_mini_esvanecer(GfxRect r, float alfa) {
  if (!miniAtiva) return;
  glBlendFuncSeparate(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);
  gfx_veu_css(r, 0, 1.0f, 1.0f, alfa);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}
void gfx_mini_liberar(GfxMini *m) {
  if (m->fbo) glDeleteFramebuffers(1, &m->fbo);
  if (m->tex) { glDeleteTextures(1, &m->tex); gfx_tex_esquecer(m->tex); }
  m->fbo = m->tex = 0; m->w = m->h = 0;
}
