// LIVE COLOR: the "Dinâmica" theme of "Cor de destaque" (owner, 25/09/2026: "the
// accent color is the dominant color of the hero [...] it is going to be a live
// interface").
//
// Three pieces, and only three:
//   1. EXTRACTION (corviva_extrair): an accent color and a base color from the
//      pixels that the decode thread of tex_cache.c ALREADY HAS in hand. There is
//      no read-back from the GPU and no extra decode: it is the same surface that
//      becomes the texture, sampled on a 32x18 grid.
//   2. WHO DECIDES THE COLOR (corviva_definir): home, detail and player say, while
//      drawing, which art is the title on stage. The request with the HIGHEST
//      priority of the frame wins (the player beats the detail, which beats the
//      home), and only after it has stayed still for 150 ms, so scrolling the
//      highlight quickly does not make the whole interface flicker.
//   3. MOTION (corviva_quadro): once per frame, in the main loop, the current color
//      moves toward the target over 450 ms with an ease-out, interpolated in
//      OKLab. ajustes_acento() only READS the result: the hot path is still three
//      floats copied.
//
// Outside home, detail and player (Ajustes, guide, search, library) nobody asks
// for anything, and the color STAYS at that of the last title: that is what keeps
// "live" from turning into "flickering" when Ajustes opens. With no title at all
// yet (first start), it is the default color (white), but the last title survives
// the shutdown in corviva.txt, so the first frame of the next start is already
// colored.
//
// AFTER THE OWNER'S REPORT (25/09/2026, "the colors are too similar, it is not
// working properly"), three more things: the accent can come from the title's
// LOGO ("Cor da logo"), the accent surfaces can be a GRADIENT of its colors
// ("Dinâmica gradiente"), and the art's colors can LEAK into the interface as
// ambient light ("Dinâmica imersiva", gfx_ambiente).
//
// This module does NOT depend on ajustes, gfx or SDL: the caller passes the mode
// and the clock. That is what lets tests/corviva.sh compile it alone.
#ifndef NV_CORVIVA_H
#define NV_CORVIVA_H

// Mode, in the order of the "Cor de destaque" options that enable it. Each one
// contains the previous.
//
// ACCENT COLORS 03/10/2026 (acentos-mockup.html, approved): number 2 was the
// "Dinâmica estilizada" (tinted base); it was removed from the list, because the
// tinted base became the "Frost" background (fundo.h), which applies to any
// accent. The number is left vacant so nobody reuses it with another meaning.
#define CORVIVA_DESLIGADA  0
#define CORVIVA_SIMPLES    1   // "Da arte": o destaque segue a arte
#define CORVIVA_GRADIENTE  3   // "Gradiente": + superficies de destaque em degrade
#define CORVIVA_IMERSIVA   4   // "Imersiva": + the art's color leaking in as light
#define CORVIVA_TEXTURA    5   // "Textura": focus/progress made from the title's material
#define CORVIVA_TEXTURA_SUTIL 6 // "Textura sutil": a textura a 35% sobre o Da arte
#define CORVIVA_SIMPLES_CLARO 7 // Pastel art accent; Vivid remains CORVIVA_SIMPLES.

// Priority of the requester (the highest wins within the same frame).
#define CORVIVA_HOME     1
#define CORVIVA_DETALHE  2
#define CORVIVA_PLAYER   3

typedef struct {
  int   ok;           // 0 = art with no usable color (gray, black and white)
  int   transparente; // >= 20% of the samples transparent: it is a LOGO
  float acento[3];    // sRGB 0..1, already at the luminance/chroma limits
  float base[3];      // sRGB 0..1, o fundo escuro tingido (estilizado em diante)
  float grad[3][3];   // three stops of the gradient, from lightest to darkest
  float regiao[4][3]; // luz de esquerda, direita, topo e base (imersiva)
  // TEXTURE: the crop of the art (or of the logo) that becomes the material of the
  // focused pill. x, y, w, h as fractions of the image, window 3.2:1; the relative
  // luminance of the crop at percentiles 10 and 90 (the logo's transparent parts
  // composited over the accent, which is what sits underneath in the pill), and the
  // average color.
  int   txOk;
  float tx[4];
  float txY[2];
  float txMedia[3];
} CorvivaPaleta;

// THE FOUR COLORS THAT COME FROM AN ACCENT (acentos-mockup.html, C.tok): the brand
// on dark (text/badge in the accent color on the island #121316), the tone of the
// group "HDR" (half brand, half gray #a3a19c), the light of Frost and Immersive
// (the same hue with L 0.42 and chroma <= 0.11), and the ink: white when white
// contrasts more with the fill than the dark ink #121316. That is why light colors
// get dark text and deep colors get white text.
typedef struct {
  float marca[3], hdr[3], luz[3];
  int   tintaBranca;
} CorvivaTokens;
void corviva_tokens(const float fill[3], CorvivaTokens *t);
// "Da arte" (from the art): the raw color of the art (the average of the winning
// bucket) passed through the limits of the fixed accents. Chroma 0.08-0.24 (the
// art's own, kept: owner, 14/10: "wider colors"); a yellow hue (70-115 degrees)
// becomes LIGHT (L >= 0.86, dark ink) instead of olive; the rest is DEEP: the
// highest L at which white still reads at 4.6:1. Chroma < 0.04 (gray art) = White.
void corviva_da_arte(const float bruto[3], float fill[3]);
// Contraste WCAG entre duas luminancias relativas.
float corviva_contraste_y(float ya, float yb);

// THE TITLE'S TEXTURE ON STAGE, decided once per frame in corviva_quadro.
// Source: the logo, if it has color and a crop; otherwise the art. `base` is the
// "Da arte" of the source (the flat color underneath, which brands and chips use).
// The ink is picked from the worst pixel of the crop (p90 for white, p10 for
// dark); below 4.5:1, `veu` is the smallest alpha of a soft veil behind the label
// (black for white ink, white for dark ink) that gets there, in 5% steps.
typedef struct {
  int   ok, logo, tintaBranca, fraca;   // fraca: recorte chapado, sem material
  char  url[512];
  float janela[4];
  float veu, contraste, forca;   // forca: 1 = Textura, 0,35 = Textura sutil
  float base[3], media[3];
} CorvivaTextura;
extern CorvivaTextura nv_textura_viva;
// The ink and the veil of a crop (p10/p90 of relative luminance), over the `base`
// when `forca` < 1 (the texture at `forca` over the flat color).
void corviva_textura_tinta(float p10, float p90, const float base[3], float forca,
                           int *tintaBranca, float *veu, float *contraste);

// R,G,B,A pixels (SDL's ABGR8888 in little endian), `pitch` in bytes. Pure: no
// state, no allocation. Returns p->ok.
int  corviva_extrair(const unsigned char *px, int w, int h, int pitch,
                     CorvivaPaleta *p);
// Stores the palette of `chave` (the art's url, the same as the texture cache).
// It can be called from ANY thread: the decode thread is the one that calls it.
void corviva_anotar(const char *chave, const CorvivaPaleta *p);
// The palette already recorded for `chave`, without asking for anything or
// touching the scene: 1 if there is one. It is what the 1.4.8 card preview
// (novidades148.c) uses to show three titles with each one's colors without
// changing the interface color.
int  corviva_paleta(const char *chave, CorvivaPaleta *p);
// The palette of the title on stage (what corviva_definir settled), from the
// drawing thread.
int  corviva_cena_paleta(CorvivaPaleta *p);
// Says which art is on stage this frame. From the drawing thread. Cheap: a string
// hash and a comparison; calling it every frame is the expected use.
void corviva_definir(const char *chave, int prioridade);
// The LOGO of the same title (the clearlogo url). It counts together with the
// request of the same priority; with "Cor da logo" on, the accent and the gradient
// come out of it, and the art keeps the base and the ambient light. A white or
// black logo falls back to the art.
void corviva_definir_logo(const char *chave, int prioridade);
// Once per frame, before drawing. `dt` in seconds.
void corviva_quadro(float dt, int modo, int usarLogo, int reduzido);

// The current (animated) color. Only meaningful with the mode on.
void corviva_acento(float *r, float *g, float *b);
// The color of the title's logo on stage (or of the art, if the logo is white or
// black), as Immersive picks it, whichever theme applies. 0 = no palette yet.
int  corviva_logo_acento(float *r, float *g, float *b);
// Current background: NV_COR_FUNDO (#0D0D0D) (the stylized one that used to tint it
// was removed). This vector is what NV_COR_FUNDO_R/G/B read (layout.h), and gfx.c
// passes it to the accent and detail ramps, so the tinted background does not
// require editing every screen.
extern float nv_cor_fundo_viva[3];
// The SAME accent that corviva_acento returns, and its gradient: gfx.c paints as a
// gradient every GFX_COR/GFX_ANEL whose color is EXACTLY nv_acento_viva when
// nv_grad_ativo is set. That is how the accent surfaces of about 40 files become
// gradients without any of those files changing. See gfx_rect.
extern float nv_acento_viva[3];
extern float nv_grad_viva[3][3];
extern int   nv_grad_ativo;
// Ambient light (immersive): the four region colors, the strength 0..1 (it fades
// in and out with the mode) and the clock in seconds for the "breathing" (0 with
// reduced animations: the light stays still).
extern float nv_ambiente_viva[4][3];
extern float nv_ambiente_forca;
extern float nv_tempo_viva;
// The light of the current accent (CorvivaTokens.luz), for the Immersive glass:
// the islands gain 16% of this hue along with nv_ambiente_forca.
extern float nv_luz_viva[3];

// corviva.txt: loaded at startup (after dados_iniciar) and written when there is
// something new. Writing limits itself to once every 20 s.
void corviva_carregar(void);
void corviva_gravar_se_preciso(int forcar);

// Para os testes: conversoes e a contagem de retargets.
void corviva_srgb_para_oklab(const float rgb[3], float lab[3]);
void corviva_oklab_para_srgb(const float lab[3], float rgb[3]);
float corviva_contraste(const float a[3], const float b[3]);   // WCAG, >= 1
int  corviva_retargets(void);
void corviva_zerar(void);

#endif
