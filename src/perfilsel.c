#include "perfilsel.h"
#include "login.h"
#include "idioma.h"
#include "perfis.h"
#include "sync.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "gif.h"
#include "anim.h"
#include "layout.h"
#include "ajustes.h"
#include "sessao.h"
#include "catalogo.h"
#include "iconeapp.h"
#include "cachearte.h"
#include "ponteiro.h"
#include "plrui.h"
#include "perfilcont.h"
#include "psparede.h"
#include "psestilos.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <stdatomic.h>

// --- MEASURES -----------------------------------------------------------------
//
// ONE ROW, never a grid. The 4x4 grid that used to be here forced the D-pad to have
// four directions on a screen whose question is linear ("which one of these?"), and
// with 5 profiles it left an orphan alone on the second line. In a row, UP and DOWN
// stay free, which is why the PIN keypad can appear below without competing for a
// key with anything.
//
// The avatar diameter COMES FROM THE SPACE, not from a constant: with 2 profiles the
// screen has room for huge circles, and with 8 it has none. The 288 cap exists
// because above that the name underneath starts to look like a photo caption; the
// 168 floor is the smallest circle where the initial can still be read from 3 m.
#define PS_AV_MAX      288.0f
#define PS_AV_MIN      168.0f
#define PS_VAO_RAZAO     0.34f   // vao entre avatares, em fracao do diametro
#define PS_VAO_MIN       28.0f
// THE GAP GROWS WHEN THERE IS WIDTH TO SPARE. With two profiles the diameter hits the
// 288 cap and more than 1100 px of empty screen is left over, but the gap stayed at
// 0.34*d, so the two circles were squeezed into the middle with the focused halo
// invading the neighbor. Letting the gap use part of the slack separates them without
// touching the size. The 0.62 cap is the point where the row starts to read as two
// loose elements instead of a list.
#define PS_VAO_RAZAO_MAX 0.62f
#define PS_TITULO_Y     148.0f
#define PS_SUB_Y        258.0f
#define PS_FILA_Y       396.0f   // top of the avatar WITHOUT focus
#define PS_NOME_GAP      36.0f   // base of the avatar -> top of the name
#define PS_SELO_GAP      12.0f   // base of the name -> top of the PIN badge
#define PS_DICA_Y       948.0f
#define PS_ILHA_H        68.0f
#define PS_ILHA_PAD      30.0f
#define PS_ARTE_H       648.0f   // band of the background art of the focused profile
// "CONTINUAR" UNDER EACH AVATAR (2.0.3, variant D2 approved by the owner): a small
// block under the name, 2:3 cover on the left, title and "T2 · E5 · 23 min" on the
// right, a 2 px progress thread, faded when not focused. The avatars remain the
// protagonist; no card or material underneath them.
#define PS_CONT_CAPA_W  80.0f   // Casa 11/12/2026: bigger, the owner wanted the block larger and more elegant
#define PS_CONT_CAPA_H 120.0f
#define PS_CONT_CAPA_RAIO 8.0f
#define PS_CONT_GAP     16.0f   // capa -> texto
#define PS_CONT_NOME_GAP 22.0f  // base of the name -> top of the block
#define PS_CONT_FIO      3.0f
#define PS_CONT_TEXTO_MAX 360.0f
#define PS_CONT_APAGADO  0.50f  // opacidade sem foco
#define PS_HALO_N            3   // poucos aneis suaves, sem efeito de alvo
#define PS_HALO_ATE      0.66f   // quanto o ultimo anel passa do avatar
#define PS_HALO_ALFA     0.040f

// COVER MURAL. The profiles screen opens before the first row finishes loading, so
// this is a passing effect, not a new collection: the URLs are copied from the same
// CatItem.poster that the Home uses, and the textures go into the same tex_cache, in
// the same width bucket as the Home's vertical poster.
// An empty catalog lets the dots and the background appear right away; the covers
// come in only when the catalog and the shared texture are ready.
#define PS_MURAL_MAX       9
#define PS_MURAL_CARD_W_A 216.0f
#define PS_MURAL_CARD_H_A 324.0f
#define PS_MURAL_CARD_W_B 240.0f
#define PS_MURAL_CARD_H_B 360.0f
#define PS_MURAL_GAP      40.0f
#define PS_PART_MAX       32
#define PS_BURST_MAX      24
#define PS_MURAL_RAIO    0.080f

typedef struct {
  char url[512];
  float fase;
} PSMuralCapa;

typedef struct {
  float x, y, velocidade, tamanho, fase;
  float orbita, angular, profundidade;
  int cor;
} PSParticula;

typedef struct {
  float x, y, vx, vy, tamanho, cor;
} PSBurst;

static PSMuralCapa muralCapas[PS_MURAL_MAX];
static PSParticula muralParticulas[PS_PART_MAX];
static PSBurst muralBurst[PS_BURST_MAX];
static GLuint muralTexturas[PS_MURAL_MAX];
static float muralFade[PS_MURAL_MAX];
static int muralN;
// The "continue" card of each profile: computed ONCE per opening (or when the profile
// list changes), never per frame.
typedef struct {
  int tem;
  PerfilCont c;
  char meta[96];       // "T2 · E5 · 23 min" / "Filme · 47 min", ja traduzido
  GLuint tex;          // only consulted in the update
} PSCont;
static PSCont contCard[CONTA_PERFIL_MAX];
static int contQuer = 1;   // ultimo valor de ajustes_ps_continuar() visto por contAtualizar
static int contN = -1;
static int muralPartN;
static int muralBurstN;
#ifdef NV_PERFILSEL_TEST
static int muralBurstDesenhado;
#endif
static unsigned muralRevisao;
static float muralTempo;
static float muralBurstTempo;
static float muralCardW, muralCardH;
static float muralPressao;
static int muralAutoCompacto;
static float muralLuz[6]; /* cor atual RGB + vizinho RGB */
static float muralLuzAlvo[6];
static float muralLuzAlvoAnterior[6];
static float muralLuzInicio[6];
static float muralLuzTempo;

// --- PIN ---------------------------------------------------------------------
//
// Teclado 3x4, na ordem do telefone. O que havia aqui era 5 colunas com 12
// teclas: as duas ultimas (apagar e OK) sobravam sozinhas numa terceira linha
// encostada a esquerda, e o olho procurava o OK no canto errado toda vez.
// #289: profile PINs are ALWAYS 4 digits (PROFILE_PIN_LENGTH in the official
// web app, which also creates them), so the 4th digit verifies by itself and
// the OK key is gone. Bottom row is the phone's: blank, 0, delete.
#define PS_PIN_MAX       8
#define PS_PIN_LEN       4
#define PS_TECLA        96.0f
#define PS_TECLA_GAP    18.0f
#define PS_TECLA_COLS       3
#define PS_TECLA_LINS       4
#define PS_PIN_VAZIO        9   // no key: focus never lands here
#define PS_PIN_ZERO        10
#define PS_PIN_APAGAR      11
#define PS_PIN_INICIO       4   // "5", the middle of the pad
#define PS_PONTO        22.0f    // diameter of the dot that masks a digit
#define PS_PONTO_PASSO  40.0f

static int foco;
static int concluido, sair, repetir;
// PREPARING THE CHOSEN PROFILE'S HOME. The choice is already made (done), but the screen
// stays up with the indicator spinning on the chosen card while app.c builds the new
// home behind it. See perfilsel_preparar.
static int preparando;
static int pinDe = -1;
#ifdef NV_TOUCH_UI
static float psToqueX, psToqueMaximo, psToquePasso;
static int psToqueLivre;
static GfxRect psToqueRegiao;
static int psToqueRolar(const PonteiroRolagem *e) {
  if (e->fase == PONT_ROL_INICIO) {
    if (e->eixoY || preparando || pinDe >= 0 || psToqueMaximo <= 0.0f || e->x < psToqueRegiao.x || e->x >= psToqueRegiao.x + psToqueRegiao.w || e->y < psToqueRegiao.y || e->y >= psToqueRegiao.y + psToqueRegiao.h) return 0;
    psToqueLivre = 1; return 1;
  }
  if (e->fase == PONT_ROL_MOVER || e->fase == PONT_ROL_INERCIA) {
    float antes = psToqueX;
    psToqueX = anim_clamp(psToqueX - e->delta, 0.0f, psToqueMaximo);
    return fabsf(psToqueX - antes) > 0.001f;
  }
  return 1;
}
#endif
static Uint32 preparandoDesde;
static float animFoco[CONTA_PERFIL_MAX];
static float animEntrada;        // 0..1: the screen rises and appears only once
static float animPin;            // 0..1: o veu e o teclado do PIN

// PIN state: -1 = no profile asking for a PIN.
static char pin[PS_PIN_MAX + 1];
static int pinFoco;              // indice na grade 3x4; ver PS_PIN_*
static int pinErrado, pinRede;
static float pinTremor;          // s left of the wrong-PIN shake (#289)
static pthread_t fioPin;
static int verificando;
static _Atomic int resultadoPin; // 0 pendente, 1 ok, -1 PIN incorreto, -2 rede
static _Atomic unsigned pinGeracao;
typedef struct { unsigned geracao; int slot, indice; char valor[PS_PIN_MAX + 1]; } PinTarefa;

static unsigned muralSorteio(unsigned *estado) {
  *estado = *estado * 1664525u + 1013904223u;
  return *estado;
}

// The mural asks for a single width, based on the larger plane (1.22x), through the same
// path as the Home poster. This allows reusing the existing item in tex_cache; the draw
// never promotes or decodes a cover.
static float muralPedidoLargura(void) { return muralCardW * 1.22f; }

static void muralConfigurar(void) {
  const char *v = getenv("NUVIO_PERFILSEL_VARIANTE");
  const char *e = getenv("NUVIO_PERFILSEL_EFEITOS");
  int varianteB = v && (!strcmp(v, "B") || !strcmp(v, "b") || !strcmp(v, "240"));
  int compacto = e && (!strcmp(e, "compacto") || !strcmp(e, "20"));
  muralCardW = varianteB ? PS_MURAL_CARD_W_B : PS_MURAL_CARD_W_A;
  muralCardH = varianteB ? PS_MURAL_CARD_H_B : PS_MURAL_CARD_H_A;
  muralPartN = compacto ? 20 : PS_PART_MAX;
  muralBurstN = compacto ? 18 : PS_BURST_MAX;
  muralAutoCompacto = compacto;
}

static int muralTemUrl(const char *url) {
  int i;
  for (i = 0; i < muralN; i++)
    if (!strcmp(muralCapas[i].url, url)) return 1;
  return 0;
}

static int corDe(const char *hex, float *r, float *g, float *b);
static void corLegivel(float *r, float *g, float *b);

static void muralRecriar(void) {
  unsigned rev = cat_revisao();
  PSMuralCapa anteriores[PS_MURAL_MAX];
  float fades[PS_MURAL_MAX];
  int anteriorN = muralN, total, i, mesmoConjunto;
  if (muralRevisao == rev) return;
  memcpy(anteriores, muralCapas, sizeof anteriores);
  memcpy(fades, muralFade, sizeof fades);
  muralRevisao = rev;
  muralN = 0;
  memset(muralTexturas, 0, sizeof muralTexturas);
  memset(muralFade, 0, sizeof muralFade);
  total = cat_n();
  for (i = 0; i < total && muralN < PS_MURAL_MAX; i++) {
    const CatItem *item = cat_item(i);
    if (!item || !item->poster[0] || muralTemUrl(item->poster)) continue;
    snprintf(muralCapas[muralN].url, sizeof muralCapas[muralN].url, "%s",
             item->poster);
    muralCapas[muralN].fase = (float)muralN * 0.83f;
    { int j;
      for (j = 0; j < anteriorN; j++) {
        if (!strcmp(anteriores[j].url, muralCapas[muralN].url)) {
          muralCapas[muralN].fase = anteriores[j].fase;
          muralFade[muralN] = fades[j];
          break;
        }
      }
    }
    muralN++;
  }
  mesmoConjunto = muralN == anteriorN;
  if (mesmoConjunto) {
    for (i = 0; i < muralN; i++) {
      int j, achou = 0;
      for (j = 0; j < anteriorN; j++)
        if (!strcmp(muralCapas[i].url, anteriores[j].url)) { achou = 1; break; }
      if (!achou) { mesmoConjunto = 0; break; }
    }
  }
  if (!mesmoConjunto) {
    cachearte_limpar_referencias_grupo(NV_CACHE_ARTE_GRUPO_PERFIL);
    for (i = 0; i < muralN; i++) {
      // Keep the variant actually requested, including scale/quality.
      // The mural is part of the essential set even outside this screen.
      tex_cache_marcar_larg(NV_CACHE_ARTE_GRUPO_PERFIL, muralCapas[i].url,
                           muralPedidoLargura(), 1, 0);
    }
  }
}

static void muralAtualizarAlvosLuz(void) {
  int m = perfis_n();
  int idx = foco >= 0 && foco < m ? foco : 0;
  int vizinho = m > 1 ? (idx + 1) % m : idx;
  const ContaPerfil *p = m > 0 ? perfis_item(idx) : NULL;
  const ContaPerfil *q = m > 0 ? perfis_item(vizinho) : NULL;
  float cr = 0.43f, cg = 0.18f, cb = 0.92f;
  float vr = cr, vg = cg, vb = cb;
  if (p && corDe(p->corHex, &cr, &cg, &cb)) corLegivel(&cr, &cg, &cb);
  if (q && corDe(q->corHex, &vr, &vg, &vb)) corLegivel(&vr, &vg, &vb);
  muralLuzAlvo[0] = cr; muralLuzAlvo[1] = cg; muralLuzAlvo[2] = cb;
  muralLuzAlvo[3] = vr; muralLuzAlvo[4] = vg; muralLuzAlvo[5] = vb;
}

static void muralParticulasIniciar(void) {
  unsigned estado = 0x1c7a3d29u;
  int i;
  for (i = 0; i < muralPartN; i++) {
    unsigned r = muralSorteio(&estado);
    muralParticulas[i].x = (float)(r % 1920u);
    muralParticulas[i].y = 96.0f + (float)((r >> 8) % 846u);
    muralParticulas[i].profundidade = 0.34f + (float)((r >> 16) % 67u) * 0.01f;
    muralParticulas[i].velocidade = 9.0f + muralParticulas[i].profundidade * 25.0f;
    muralParticulas[i].tamanho = 2.2f + muralParticulas[i].profundidade * 4.8f;
    muralParticulas[i].fase = (float)(r % 1000u) * 0.001f;
    muralParticulas[i].orbita = 18.0f + (float)((r >> 20) % 72u);
    muralParticulas[i].angular = 0.18f + muralParticulas[i].profundidade * 0.24f;
    muralParticulas[i].cor = (int)((r >> 27) % 4u);
  }
}

static void muralBurstIniciar(void) {
  unsigned estado = 0x7d4a12c3u;
  int i;
  for (i = 0; i < muralBurstN; i++) {
    unsigned r = muralSorteio(&estado);
    float angulo = (float)i * 6.2831853f / (float)muralBurstN
                 + (float)(r % 100u) * 0.0062831853f;
    float velocidade = 150.0f + (float)((r >> 8) % 190u);
    muralBurst[i].x = NV_TELA_W * 0.5f + cosf(angulo) * 8.0f;
    muralBurst[i].y = 332.0f + sinf(angulo) * 8.0f;
    muralBurst[i].vx = cosf(angulo) * velocidade;
    muralBurst[i].vy = sinf(angulo) * velocidade * 0.68f;
    muralBurst[i].tamanho = 3.0f + (float)((r >> 20) % 4u);
    muralBurst[i].cor = (float)((r >> 26) % 4u);
  }
}

static void muralParticulaCor(int cor, float *r, float *g, float *b) {
  static const float paleta[][3] = {
    { 0.43f, 0.18f, 0.92f }, // violeta profundo
    { 0.68f, 0.30f, 1.00f }, // ametista
    { 0.86f, 0.43f, 1.00f }, // lilas
    { 0.31f, 0.12f, 0.66f }  // anil
  };
  *r = paleta[cor & 3][0];
  *g = paleta[cor & 3][1];
  *b = paleta[cor & 3][2];
}

static void muralDesenharParticulas(float alfa, int reduzida) {
  int i;
  for (i = 0; i < muralPartN; i++) {
    const PSParticula *p = &muralParticulas[i];
    float t = reduzida ? 0.0f : muralTempo;
    float angulo = p->fase * 6.2831853f + t * p->angular;
    float ciclo = NV_TELA_W + p->orbita * 2.0f;
    float deriva = fmodf(p->velocidade * t, ciclo);
    float x = p->x + deriva - p->orbita;
    float y;
    float campo;
    float r, g, b;
    x += cosf(angulo) * p->orbita;
    y = p->y + sinf(angulo * 0.91f) * p->orbita * 0.72f
            + cosf(t * 0.24f + p->fase * 6.2831853f) * 18.0f;
    while (x < -p->orbita) x += ciclo;
    while (x > NV_TELA_W + p->orbita) x -= ciclo;
    // The field stays present over the covers, but moves away from the scrim where the title,
    // subtitle and avatars live, so the text stays dominant.
    campo = 1.0f;
    if (fabsf(x - NV_TELA_W * 0.5f) < 500.0f && y > 112.0f && y < 714.0f)
      campo = 0.30f;
    muralParticulaCor(p->cor, &r, &g, &b);
    // The trail follows the orbital curve with a lower tip; it stays vector and cheap, with no
    // blur, texture or render target.
    {
      float rastro = 22.0f + p->profundidade * 42.0f;
      float inicio = x - rastro;
      float curva = y + sinf(angulo - 0.55f) * p->orbita * 0.18f;
      while (inicio < -rastro) inicio += ciclo;
      gfx_cor((GfxRect){ inicio, curva, rastro, 1.2f + p->profundidade * 1.8f },
              0.28f, r, g, b, alfa * campo * (0.12f + p->profundidade * 0.10f));
    }
    // A single halo, wide and translucent, gives depth without turning the field into blotches.
    // The core stays a small, sharp shape.
    gfx_cor((GfxRect){ x - p->tamanho * 0.85f, y - p->tamanho * 0.85f,
                       p->tamanho * 1.7f, p->tamanho * 1.7f },
            0.46f, r, g, b, alfa * campo * (0.06f + p->profundidade * 0.08f));
    gfx_cor((GfxRect){ x, y, p->tamanho, p->tamanho * 0.68f },
            0.38f, r, g, b, alfa * campo * (0.42f + p->profundidade * 0.30f));
  }
}

static void muralDesenharBurst(float alfa, int reduzida) {
  float t = reduzida ? 0.0f : muralBurstTempo;
  int i;
  if (!reduzida && t > 2.6f) return;
  if (t > 2.6f) t = 2.6f;
  for (i = 0; i < muralBurstN; i++) {
    const PSBurst *p = &muralBurst[i];
    float x = p->x + p->vx * t;
    float y = p->y + p->vy * t + 42.0f * t * t;
    float r, g, b;
    float fade = reduzida ? 0.58f : 1.0f - t / 2.6f;
    muralParticulaCor((int)p->cor, &r, &g, &b);
    if (x < -24.0f || x > NV_TELA_W + 24.0f || y < -24.0f || y > NV_TELA_H + 24.0f)
      continue;
    // Short burst, vector and without FBO: a light halo plus a sharp core. After 2.6 s it
    // disappears so the orbital field takes over the screen.
    gfx_cor((GfxRect){ x - p->tamanho * 0.95f, y - p->tamanho * 0.95f,
                       p->tamanho * 1.9f, p->tamanho * 1.9f },
            0.46f, r, g, b, alfa * fade * 0.13f);
    gfx_cor((GfxRect){ x, y, p->tamanho, p->tamanho * 0.74f },
            0.38f, r, g, b, alfa * fade * 0.84f);
  }
}

// `escala` and `veloc` give the DEPTH: the bottom band is larger, brighter and faster
// (near), the top one is smaller, more faded and slow (far). Without this the three bands
// read as a flat wallpaper: "give more of a sense of space" (owner, 21/09/2026).
static void muralDesenharFaixa(float alfa, int reduzida, float y, int sentido,
                               float desvio, float escala, float veloc) {
  float cw = muralCardW * escala, ch = muralCardH * escala;
  float passo = cw + PS_MURAL_GAP * escala;
  float ciclo = passo * (float)muralN;
  float deslocamento = fmodf((reduzida ? 0.0f : muralTempo * veloc) + desvio, ciclo);
  int i;
  // The two bands repeat the SAME covers, in opposite directions. The fixed limit covers
  // 1920 without creating a new vector or asking the catalog for another item.
  for (i = -2; i < 16; i++) {
    int pos = i % muralN;
    float x, yy;
    GLuint tex;
    GfxRect card;
    if (pos < 0) pos += muralN;
    x = sentido > 0 ? (float)i * passo - deslocamento
                    : NV_TELA_W - (float)(i + 1) * passo + deslocamento;
    if (x > NV_TELA_W + cw || x < -cw) continue;
    yy = y + sinf(muralTempo * 0.45f + muralCapas[pos].fase) * 3.0f * escala;
    tex = muralTexturas[pos];
    if (!tex || muralFade[pos] <= 0.001f) continue;
    card = (GfxRect){ x, yy, cw, ch };
    gfx_tex_aspect_atual = tex_aspecto(muralCapas[pos].url);
    // The GFX_CARD SDF clips the four corners without an extra texture or mask. The radius
    // follows the glow/shadow so there are no sharp corners left.
    // The cover's brightness is the `alfa` of the band: the caller decides how close it is
    // (it was a fixed 0.52, and the whole screen read as faded).
    gfx_rect(card, tex, GFX_CARD, 0, 0, 0, PS_MURAL_RAIO, 1, 1, 1,
             alfa * muralFade[pos]);
    gfx_tex_aspect_atual = 0;
  }
}

static void muralDesenharCapas(float alfa, int reduzida) {
  if (muralN <= 0) return;
  // Three planes, from back to front: smaller, faded and slow covers behind; larger, bright and
  // fast ones in front. The three passes repeat the same covers with different offsets so they
  // do not stack into columns.
  muralDesenharFaixa(alfa * 0.55f, reduzida,  64.0f,  1,   0.0f, 0.78f, 13.0f);
  // The middle plane passes behind the avatars: it is the most faded, so the name and the disc
  // remain the first thing the eye finds.
  muralDesenharFaixa(alfa * 0.30f, reduzida,
                     64.0f + muralCardH * 0.78f + 74.0f,
                     -1, 118.0f, 1.00f, 20.0f);
  muralDesenharFaixa(alfa * 0.92f, reduzida,
                     NV_TELA_H - muralCardH * 1.22f - 15.0f,
                     1, 244.0f, 1.22f, 31.0f);
}

// AMBIENT LIGHT AND DEPTH over the covers and under everything else: two diffuse glows in the
// profiles' color (the focused one to the left of center, the neighbor to the right) tint the
// mural ("more colorful"), and the two dark ramps at the top and bottom make the covers fade to
// black at the edges, which is what gives the feeling of space instead of wallpaper.
static void muralDesenharLuz(float alfa) {
  float cr = muralLuz[0], cg = muralLuz[1], cb = muralLuz[2];
  float vr = muralLuz[3], vg = muralLuz[4], vb = muralLuz[5];
  { GfxRect a = { -380.0f, 120.0f, 1500.0f, 1500.0f };
    GfxRect b = {  800.0f, -520.0f, 1500.0f, 1500.0f };
    gfx_rect(a, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, cr, cg, cb, 0.55f * alfa);
    gfx_rect(b, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, vr, vg, vb, 0.38f * alfa); }
  { GfxRect topo = { 0, 0, NV_TELA_W, 250.0f };
    GfxRect base = { 0, NV_TELA_H - 230.0f, NV_TELA_W, 230.0f };
    gfx_rect(topo, 0, GFX_VEU_TOPO,  0, 0, 0, 0, 0, 0, 0, 0.90f * alfa);
    gfx_rect(base, 0, GFX_VEU_BAIXO, 0, 0, 0, 0, 0, 0, 0, 0.90f * alfa); }
  // No dark patch in the middle: the owner removed it ("remove this overlay around the
  // profiles", 21/09/2026). The title's shadow and the avatar's solid disc already guarantee
  // legibility over the covers.
}

static void muralDesenhar(float alfa, int reduzida) {
#ifdef NV_PERFILSEL_TEST
  muralBurstDesenhado = 0;
#endif
  muralDesenharCapas(alfa, reduzida);
  muralDesenharLuz(alfa);
  // The particles sit above the mural and below the text/avatars, so the black stays immersive
  // even when the posters are moving.
  muralDesenharParticulas(alfa, reduzida);
  if (!reduzida) {
    muralDesenharBurst(alfa, 0);
#ifdef NV_PERFILSEL_TEST
    muralBurstDesenhado = 1;
#endif
  }
}

static int corDe(const char *hex, float *r, float *g, float *b) {
  unsigned v = 0;
  if (!hex || hex[0] != '#' || strlen(hex) < 7) return 0;
  if (sscanf(hex + 1, "%6x", &v) != 1) return 0;
  *r = ((v >> 16) & 255) / 255.0f;
  *g = ((v >> 8) & 255) / 255.0f;
  *b = (v & 255) / 255.0f;
  return 1;
}

// An account color can be too dark to see against the #0D0D0D background (MEASURED: some
// profiles have #1A1A1A on the server). Without a luminance floor, the avatar of those profiles
// disappears and the screen shows a hole where the person should be. It brightens
// proportionally, preserving the hue.
static void corLegivel(float *r, float *g, float *b) {
  float lum = 0.2126f * *r + 0.7152f * *g + 0.0722f * *b;
  if (lum >= 0.16f) return;
  { float k = lum > 0.001f ? 0.16f / lum : 0.0f;
    if (k > 6.0f) k = 6.0f;
    *r = anim_clamp(*r * k + 0.10f, 0.0f, 1.0f);
    *g = anim_clamp(*g * k + 0.10f, 0.0f, 1.0f);
    *b = anim_clamp(*b * k + 0.10f, 0.0f, 1.0f); }
}

// First CHARACTER, not first byte: "Álvaro" has two bytes in its first letter, and cutting at the
// byte produces an invalid glyph.
static void inicialDe(const char *nome, char *dst, size_t tam) {
  size_t z = 1;
  if (tam < 5) { if (tam) dst[0] = 0; return; }
  if (!nome || !nome[0]) { dst[0] = '?'; dst[1] = 0; return; }
  while (z < 4 && (nome[z] & 0xc0) == 0x80) z++;
  memcpy(dst, nome, z);
  dst[z] = 0;
}

static float diametro(int m) {
  float util = NV_TELA_W - 2.0f * NV_MARGEM_X;
  float d;
  if (m <= 0) return PS_AV_MAX;
  d = util / ((float)m + PS_VAO_RAZAO * (float)(m - 1));
  return anim_clamp(d, PS_AV_MIN, PS_AV_MAX);
}

static float vaoDe(int m, float d) {
  float util = NV_TELA_W - 2.0f * NV_MARGEM_X;
  float g = d * PS_VAO_RAZAO;
  if (m <= 1) return g;
  { float sobra = (util - (float)m * d) / (float)(m - 1);
    // If there is room to spare, the gap stretches up to PS_VAO_RAZAO_MAX; if not, it shrinks down to
    // PS_VAO_MIN. It is the same calculation in both directions.
    float teto = d * PS_VAO_RAZAO_MAX;
    if (sobra > g) g = sobra > teto ? teto : sobra;
    else g = sobra; }
  return g < PS_VAO_MIN ? PS_VAO_MIN : g;
}

// --- FUNDOS NOVOS (2.0): Filmes, Luz, Projetor (psestilos.h) -----------------
// Keep the selected background when automatic GPU adaptation changes effects.
// psestilos already omits decorative light and extra veils on lighter tiers.
static int modoFundo(void) {
  return ajustes_ps_fundo();
}

static const char *muralUrls[PS_MURAL_MAX];
static void montarCena(PSCena *c, int reduzida) {
  int m = perfis_n(), i;
  const ContaPerfil *p = m > 0 && foco >= 0 && foco < m ? perfis_item(foco) : NULL;
  memcpy(c->luz, muralLuz, sizeof c->luz);
  { float d = diametro(m), vao = vaoDe(m, d), larg = (float)m * d + (float)(m - 1) * vao;
    c->xFoco = m > 0 ? (NV_TELA_W - larg) * 0.5f + (float)foco * (d + vao) + d * 0.5f
                     : NV_TELA_W * 0.5f; }
  c->perfil = p ? p->indice : 0;
  c->semParede = p ? p->temPin : 1;
  for (i = 0; i < muralN && i < PS_MURAL_MAX; i++) muralUrls[i] = muralCapas[i].url;
  c->mural = muralUrls;
  c->muralN = muralN;
  c->reduzida = reduzida;
  c->parado = pinDe >= 0;
}

// --- CONTINUAR SOB O AVATAR (2.0.3, variante D2) -----------------------------
static void contMontar(PSCont *k) {
  const PerfilCont *c = &k->c;
  char tempo[32];
  int mi = c->restanteMin < 1 ? 1 : c->restanteMin;
  if (mi >= 60) snprintf(tempo, sizeof tempo, i18n("%d h %02d"), mi / 60, mi % 60);
  else snprintf(tempo, sizeof tempo, i18n("%d min"), mi);
  if (c->serie && c->t > 0 && c->e > 0)
    snprintf(k->meta, sizeof k->meta, i18n("T%d \xc2\xb7 E%d \xc2\xb7 %s"), c->t, c->e, tempo);
  else snprintf(k->meta, sizeof k->meta, i18n("Filme \xc2\xb7 %s"), tempo);
}

static void contAtualizar(void) {
  int i, m = perfis_n(), quer = ajustes_ps_continuar();
  // #303: "Continue on the profile choice" turned off = no card mounted (not even the requested poster
  // texture). Changing the setting rebuilds the set.
  if (contN != m || quer != contQuer) {
    memset(contCard, 0, sizeof contCard);
    if (quer) {
      perfilcont_registrar();
      for (i = 0; i < m && i < CONTA_PERFIL_MAX; i++) {
        contCard[i].tem = perfilcont_de(perfis_item(i), &contCard[i].c);
        if (contCard[i].tem) contMontar(&contCard[i]);
      }
    }
    contN = m;
    contQuer = quer;
  }
  // The texture request stays here (the draw only reads a GLuint). Now every profile with an item
  // shows the cover (faded), and the poster comes from the same tex_cache.
  for (i = 0; i < m && i < CONTA_PERFIL_MAX; i++)
    contCard[i].tex = contCard[i].tem && contCard[i].c.poster[0]
      ? tex_obter_larg(contCard[i].c.poster, 108.0f) : 0;
}

// Height of the block, for the touch target.
static float contAltura(void) { return PS_CONT_CAPA_H; }

// Draws the block of profile i centered at cx, with the top at yTopo. `f` is the focus (0..1):
// faded to PS_CONT_APAGADO when not focused, full when focused. `larg` is the width of the profile
// column (diameter + gap), the cap for the text.
static void contDesenhar(int i, float cx, float yTopo, float f, float a, float larg,
                         int nada) {
  const PSCont *k = &contCard[i];
  float af = a * (PS_CONT_APAGADO + (1.0f - PS_CONT_APAGADO) * (f > 1.0f ? 1.0f : f));
  float avail, tw, bw, x, y;
  TxtLinha tit, meta;
  if (af < 0.01f) return;
  if (!k->tem) {
    if (nada) {
      TxtLinha l = txt_linha(TXT_CAPTION, "Nada a continuar", 160, 163, 174, 255);
      txt_desenhar_alpha(l, cx - (float)l.w * 0.5f,
                         yTopo + (PS_CONT_CAPA_H - (float)l.h) * 0.5f, af);
    }
    return;
  }
  avail = larg - PS_CONT_CAPA_W - PS_CONT_GAP - 12.0f;
  if (avail > PS_CONT_TEXTO_MAX) avail = PS_CONT_TEXTO_MAX;
  if (avail < 110.0f) avail = 110.0f;
  tit = txt_linha_corta(TXT_G28B, k->c.titulo, 246, 246, 248, 255, avail);
  meta = txt_linha_corta(TXT_G22M, k->meta, 196, 198, 206, 255, avail);
  tw = (float)(tit.w > meta.w ? tit.w : meta.w);
  { float kw = plrui_kicker("Continuar assistindo", -1.0f, 0, 0, 0, 0, 0); if (tw < kw) tw = kw; }
  if (tw < 96.0f) tw = 96.0f;
  bw = PS_CONT_CAPA_W + PS_CONT_GAP + tw;
  x = cx - bw * 0.5f;
  { GfxRect capa = { x, yTopo, PS_CONT_CAPA_W, PS_CONT_CAPA_H };
    GfxRect sombra = { x - 14.0f, yTopo - 6.0f, PS_CONT_CAPA_W + 28.0f, PS_CONT_CAPA_H + 28.0f };
    gfx_rect(sombra, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, 0, 0, 0, 0.55f * af);
    if (k->tex) {
      gfx_tex_aspect_atual = tex_aspecto(k->c.poster);
      gfx_card_forcar_cover_atual = 1.0f;
      gfx_rect(capa, k->tex, GFX_CARD, 0.0f, 0.0f, 0.0f, PS_CONT_CAPA_RAIO / PS_CONT_CAPA_H,
               0, 0, 0, af);
      gfx_card_forcar_cover_atual = 0.0f;
      gfx_tex_aspect_atual = 0.0f;
    } else gfx_cor(capa, PS_CONT_CAPA_RAIO / PS_CONT_CAPA_H, NV_COR_ESQUELETO_R,
                   NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, af); }
  x += PS_CONT_CAPA_W + PS_CONT_GAP;
  // Text centered vertically against the cover, the thread just below the goal.
  // Casa (11/12/2026): a spaced small-caps kicker names the block, in the profile's own light.
  y = yTopo + (PS_CONT_CAPA_H - (18.0f + 8.0f + (float)tit.h + 4.0f + (float)meta.h + 12.0f + PS_CONT_FIO)) * 0.5f;
  plrui_kicker("Continuar assistindo", x, y, 243, 242, 239, af * 0.55f);
  y += 18.0f + 8.0f;
  txt_desenhar_alpha(tit, x, y, af);
  y += (float)tit.h + 4.0f;
  txt_desenhar_alpha(meta, x, y, af);
  y += (float)meta.h + 12.0f;
  { float pr = k->c.progresso > 1.0f ? 1.0f : (k->c.progresso < 0.0f ? 0.0f : k->c.progresso);
    gfx_cor((GfxRect){ x, y, tw, PS_CONT_FIO }, 0.5f, 1, 1, 1, 0.22f * af);
    if (pr > 0.0f)
      gfx_cor((GfxRect){ x, y, tw * pr, PS_CONT_FIO }, 0.5f, 1, 1, 1, 0.95f * af); }
}

// --- AMBIENTE DO PERFIL (2.0, variante A) ------------------------------------
//
// Com AJ_PS_FUNDO = 2 o fundo e a arte propria do perfil em foco
// (ContaPerfil.fundoUrl), desfocada e com veu, e a troca de foco e um
// cross-fade de 0,45 s. O desfoque vem de gfx_desfocado (copia 96x54 guardada
// por arte), entao o quadro nao aloca nem refaz nada: so desenha duas texturas.
// #295: a profile WITHOUT background art used to fall back to the poster wall,
// which is exactly the "Filmes" screen — the setting looked broken. The art
// now falls back to the profile's own AVATAR, blurred and enlarged through the
// same gfx_desfocado copy, under a wash of the profile colour; with no avatar
// either, the uncovered part is the "Luz" style (the profile colour as light),
// never the movie wall.
#define PS_AMB_FADE_S  0.45f
#define PS_AMB_VEU     0.55f   // brightness .6 + veil .34 of the mockup, in a single black
// A blurred avatar is a saturated colour field, much brighter than a backdrop:
// it gets a darker veil and a wash of the profile colour on top.
#define PS_AMB_VEU_AV  0.62f
#define PS_AMB_COR_AV  0.22f
#define PS_AMB_LARG    480.0f
static int   ambAtual = -1, ambAnt = -1;
static float ambT = 1.0f;                       // 0..1: de ambAnt para ambAtual
static GLuint ambFonte[CONTA_PERFIL_MAX];       // textura nitida (pedida no update)
static int   ambAtualPronto;                    // o desenho conseguiu a copia desfocada

// The image behind profile i: its background art, else its avatar (#295).
static const char *ambUrl(int i) {
  const ContaPerfil *p = i >= 0 && i < CONTA_PERFIL_MAX ? perfis_item(i) : NULL;
  if (!p) return NULL;
  if (p->fundoUrl[0]) return p->fundoUrl;
  if (p->avatarUrl[0]) return p->avatarUrl;
  return NULL;
}
static int ambEhAvatar(int i) {
  const ContaPerfil *p = i >= 0 && i < CONTA_PERFIL_MAX ? perfis_item(i) : NULL;
  return p && !p->fundoUrl[0] && p->avatarUrl[0];
}

static int ambTemUrl(int i) { return ambUrl(i) != NULL; }

// Ready blurred copy of a profile, or 0 (no art, still downloading, or the per-frame generation
// limit of gfx_desfocado).
static GLuint ambDesfocada(int i) {
  const char *u = ambUrl(i);
  if (!u || !ambFonte[i]) return 0;
  return gfx_desfocado(ambFonte[i], u);
}

// One profile's layer: the blurred image, plus the colour wash on an avatar.
static void ambCamada(int i, GLuint t, float alfa) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  float r, g, b;
  const ContaPerfil *p = perfis_item(i);
  // A square (or portrait) avatar would be letterboxed by GFX_CARD's contain
  // rule; the ambient must fill the screen, so it is forced to cover.
  gfx_tex_aspect_atual = tex_aspecto(ambUrl(i));
  gfx_card_forcar_cover_atual = ambEhAvatar(i) ? 1.0f : 0.0f;
  gfx_rect(tela, t, GFX_CARD, 0, 0, 0, 0.0f, 1, 1, 1, alfa);
  gfx_card_forcar_cover_atual = 0.0f;
  gfx_tex_aspect_atual = 0;
  if (ambEhAvatar(i) && p && corDe(p->corHex, &r, &g, &b)) {
    corLegivel(&r, &g, &b);
    gfx_cor(tela, 0.0f, r, g, b, PS_AMB_COR_AV * alfa);
  }
}

static void ambTrocar(int novo) {
  if (novo == ambAtual) return;
  ambAnt = ambAtual;
  ambAtual = novo;
  ambT = 0.0f;
}

static void ambAtualizar(float dt, int reduzida) {
  int i, m = perfis_n();
  if (ajustes_ps_fundo() != 2) { ambAtual = ambAnt = -1; ambT = 1.0f; return; }
  // The request stays in the update, like the mural's: the draw only consults a GLuint.
  for (i = 0; i < CONTA_PERFIL_MAX; i++) {
    const ContaPerfil *p = i < m ? perfis_item(i) : NULL;
    const char *u = p ? ambUrl(i) : NULL;
    ambFonte[i] = u ? tex_obter_larg_qualquer(u, PS_AMB_LARG) : 0;
  }
  if (ambAtual < 0) { ambAtual = ambAnt = foco; ambT = 1.0f; }
  else ambTrocar(foco);
  if (reduzida) { ambT = 1.0f; return; }
  // The clock only runs once the new art is ready: otherwise the fade would spend the 0.45 s
  // downloading and the art would appear suddenly at the end.
  if (ambT < 1.0f && (!ambTemUrl(ambAtual) || ambAtualPronto)) {
    ambT += dt / PS_AMB_FADE_S;
    if (ambT > 1.0f) ambT = 1.0f;
  }
}

// Draws the art layer and returns how much of it covers the screen (0..1), so the mural fills
// the rest.
static float ambDesenhar(float a) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  float te = ambT < 1.0f ? ambT * ambT * (3.0f - 2.0f * ambT) : 1.0f;
  GLuint ta = ambAnt != ambAtual ? ambDesfocada(ambAnt) : 0;
  GLuint tn = ambDesfocada(ambAtual);
  // The previous one stays underneath, full, while the new one covers it; if the new one has no art,
  // the previous one LEAVES (and the mural takes its place).
  float pa = ta && te < 1.0f ? (tn ? 1.0f : 1.0f - te) : 0.0f;
  float na = tn ? te : 0.0f;
  float cob = 1.0f - (1.0f - pa) * (1.0f - na);
  ambAtualPronto = tn != 0 || !ambTemUrl(ambAtual);
  if (pa > 0.0f) ambCamada(ambAnt, ta, a * pa);
  if (na > 0.0f) ambCamada(ambAtual, tn, a * na);
  if (cob > 0.0f) {
    // The veil follows whichever layer dominates, so the cross-fade between a
    // backdrop and an avatar does not pump in brightness.
    float vAt = ambEhAvatar(ambAtual) ? PS_AMB_VEU_AV : PS_AMB_VEU;
    float vAn = ambEhAvatar(ambAnt) ? PS_AMB_VEU_AV : PS_AMB_VEU;
    float veu = (pa > 0.0f && na > 0.0f) ? vAn + (vAt - vAn) * te
              : (na > 0.0f ? vAt : vAn);
    gfx_cor(tela, 0.0f, 0.0f, 0.0f, 0.0f, veu * a * cob);
  }
  return cob;
}

static void gifReset(void);

void perfilsel_iniciar(void) {
  int i;
  gifReset();
#ifdef NV_TOUCH_UI
  psToqueX = 0.0f; psToqueLivre = 0;
#endif
  concluido = sair = repetir = 0;
  preparando = 0;
  pinDe = -1;
  pin[0] = 0;
  pinFoco = PS_PIN_INICIO;
  pinErrado = 0;
  pinRede = 0;
  verificando = 0;
  animEntrada = 0.0f;
  animPin = 0.0f;
  cachearte_limpar_referencias_grupo(NV_CACHE_ARTE_GRUPO_PERFIL);
  muralN = 0;
  muralConfigurar();
  muralRevisao = ~0u;
  muralTempo = 0.0f;
  muralBurstTempo = 0.0f;
  muralPressao = 0.0f;
  muralParticulasIniciar();
  muralBurstIniciar();
  atomic_fetch_add(&pinGeracao, 1);
  atomic_store(&resultadoPin, 0);
  // The cursor starts on the active profile. The rule lives in perfis.c because it is the one thing a
  // test without SDL can prove.
  foco = perfis_indice_sugerido();
  contN = -1;
  ambAtual = ambAnt = -1; ambT = 1.0f; ambAtualPronto = 0;
  // The wall of the profile that was active is written to disk now, with its catalog in memory
  // (psparede.h).
  psparede_registrar();
  psestilos_iniciar();
  for (i = 0; i < CONTA_PERFIL_MAX; i++) animFoco[i] = (i == foco) ? 1.0f : 0.0f;
  muralAtualizarAlvosLuz();
  memcpy(muralLuz, muralLuzAlvo, sizeof muralLuz);
  memcpy(muralLuzInicio, muralLuzAlvo, sizeof muralLuzInicio);
  memcpy(muralLuzAlvoAnterior, muralLuzAlvo, sizeof muralLuzAlvoAnterior);
  muralLuzTempo = 0.30f;
}

static void *fioVerificar(void *u) {
  PinTarefa *t = u;
  // The verification lives in perfis.c, the only place that builds the RPC body. There used to be a
  // second copy here with snprintf, and it did not escape the PIN: a typed quote broke the JSON and the
  // server refused everything.
  // Three answers: 1 accepted, 0 refused, -1 could not ask. The last case becomes -2 here (this
  // screen's "no connection" code), not -1: telling someone without network "incorrect PIN" would blame
  // them for a fault of the device.
  int v = perfis_verificar_pin(t->indice, t->valor);
  // The PIN leaves memory as soon as it is no longer needed. There is no log of it anywhere in this
  // file, and there must not be one.
  memset(t->valor, 0, sizeof t->valor);
  if (t->geracao == atomic_load(&pinGeracao) && pinDe == t->slot && verificando)
    atomic_store(&resultadoPin, v > 0 ? 1 : (v < 0 ? -2 : -1));
  free(t);
  return NULL;
}

static void escolher(int i) {
  const ContaPerfil *p = perfis_item(i);
  switch (perfis_acao(i)) {
    case PERFIL_ACAO_PIN:
      pinDe = i; pin[0] = 0; pinFoco = PS_PIN_INICIO; pinErrado = pinRede = 0;
      return;
    case PERFIL_ACAO_ENTRAR:
      if (p) perfis_definir_ativo(p->indice);
      concluido = 1;
      return;
    default:
      return;
  }
}

// Starts the async check of the typed PIN (one server round trip, in a thread
// so the screen does not freeze).
static void pinVerificar(void) {
  PinTarefa *t;
  const ContaPerfil *p = perfis_item(pinDe);
  if (!pin[0]) return;
  t = malloc(sizeof *t);
  if (!t || !p) { free(t); pinRede = 1; return; }
  t->geracao = atomic_load(&pinGeracao); t->slot = pinDe; t->indice = p->indice;
  snprintf(t->valor, sizeof t->valor, "%s", pin);
  verificando = 1;
  pinErrado = pinRede = 0;
  atomic_store(&resultadoPin, 0);
  if (pthread_create(&fioPin, NULL, fioVerificar, t) == 0) pthread_detach(fioPin);
  else { memset(t->valor, 0, sizeof t->valor); free(t); verificando = 0; pinRede = 1; }
}

// One digit, from the pad or the remote's number keys. The 4th one verifies.
static void pinDigito(int digito) {
  size_t z = strlen(pin);
  if (z >= PS_PIN_LEN) return;
  pin[z] = (char)('0' + digito); pin[z + 1] = 0;
  pinErrado = pinRede = 0;
  if (z + 1 == PS_PIN_LEN) pinVerificar();
}

static void eventoPin(SDL_Keycode k) {
  if (verificando) {
    if (k == SDLK_AC_BACK || k == SDLK_ESCAPE) {
      atomic_fetch_add(&pinGeracao, 1); atomic_store(&resultadoPin, 0);
      verificando = 0; pinRede = 0; pinErrado = 0;
    }
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE) {
    if (pin[0]) { pin[strlen(pin) - 1] = 0; pinErrado = pinRede = 0; }
    else pinDe = -1;
    return;
  }
  // The remote's number keys type straight in, wherever the focus is.
  if (k >= SDLK_0 && k <= SDLK_9) { pinDigito((int)(k - SDLK_0)); return; }
  if (k >= SDLK_KP_1 && k <= SDLK_KP_9) { pinDigito((int)(k - SDLK_KP_1) + 1); return; }
  if (k == SDLK_KP_0) { pinDigito(0); return; }
  if (k == SDLK_BACKSPACE) { if (pin[0]) { pin[strlen(pin) - 1] = 0; pinErrado = pinRede = 0; } return; }
  if (k == SDLK_LEFT) {
    if (pinFoco % PS_TECLA_COLS > 0 && pinFoco - 1 != PS_PIN_VAZIO) pinFoco--;
    return;
  }
  if (k == SDLK_RIGHT) { if (pinFoco % PS_TECLA_COLS < PS_TECLA_COLS - 1) pinFoco++; return; }
  if (k == SDLK_UP)    { if (pinFoco >= PS_TECLA_COLS) pinFoco -= PS_TECLA_COLS; return; }
  if (k == SDLK_DOWN)  {
    if (pinFoco + PS_TECLA_COLS < PS_TECLA_COLS * PS_TECLA_LINS) {
      pinFoco += PS_TECLA_COLS;
      if (pinFoco == PS_PIN_VAZIO) pinFoco = PS_PIN_ZERO;   // "7" goes down to "0"
    }
    return;
  }
  if (k != SDLK_RETURN && k != SDLK_KP_ENTER) return;

  if (pinFoco == PS_PIN_APAGAR) { if (pin[0]) pin[strlen(pin) - 1] = 0; return; }
  if (pinFoco == PS_PIN_VAZIO) return;
  pinDigito(pinFoco == PS_PIN_ZERO ? 0 : pinFoco + 1);
}

static void perfilFocar(int slot, int indice) {
  const ContaPerfil *p = perfis_item(slot);
  if (!preparando && pinDe < 0 && p && p->indice == indice) {
#ifdef NV_TOUCH_UI
    psToqueLivre = 0;
#endif
    foco = slot;
  }
}
static void perfilAtivar(int slot, int indice) {
  const ContaPerfil *p = perfis_item(slot);
  if (!preparando && pinDe < 0 && p && p->indice == indice) {
    foco = slot;
    escolher(slot);
  }
}
static void pinFocar(int tecla, int b) {
  (void)b;
  if (pinDe >= 0 && !verificando && !preparando &&
      tecla >= 0 && tecla < PS_TECLA_COLS * PS_TECLA_LINS && tecla != PS_PIN_VAZIO)
    pinFoco = tecla;
}
static void perfisRetentar(int a, int b) {
  (void)a; (void)b;
  if (!preparando && !perfis_n() && sync_estado() == SYNC_FALHOU) repetir = 1;
}

void perfilsel_evento(const SDL_Event *e) {
  SDL_Keycode k;
  int m = perfis_n();
  if (e->type != SDL_KEYDOWN) return;
#ifdef NV_TOUCH_UI
  if (psToqueLivre && psToquePasso > 0.0f && m > 0) {
    foco = (int)((psToqueX + (NV_TELA_W - 2.0f * NV_MARGEM_X) * 0.35f) / psToquePasso);
    if (foco >= m) foco = m - 1;
  }
  psToqueLivre = 0;
#endif
  // The choice is already made: no key changes the card while the profile's home is being prepared.
  // The time cap in app.c guarantees that this ends.
  if (preparando) return;
  k = e->key.keysym.sym;
  if (pinDe >= 0) { eventoPin(k); return; }

  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE) { sair = 1; return; }
  // With the list on screen, OK chooses. Without it (network down), OK is the only action that makes
  // sense: try again.
  if (m == 0 && sync_estado() == SYNC_FALHOU &&
      (k == SDLK_RETURN || k == SDLK_KP_ENTER)) { repetir = 1; return; }
  if (k == SDLK_RIGHT) { if (foco < m - 1) foco++; }
  else if (k == SDLK_LEFT) { if (foco > 0) foco--; }
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) escolher(foco);
}

void perfilsel_atualizar(float dt, Uint32 agora) {
  int i, reduzida = ajustes_animacoes_reduzidas();
  float dtCru = dt;
  (void)agora;

  // Measure before the limit to detect real slowness. A long interval is a pause/resume, not sustained
  // pressure; it clears the accumulator.
  if (dtCru < 0.0f || dtCru >= 0.25f) muralPressao = 0.0f;
  else if (!reduzida && dtCru > (1.0f / 30.0f)) {
    muralPressao += dtCru;
    if (muralPressao >= 1.0f && !muralAutoCompacto) {
      muralAutoCompacto = 1;
      muralPartN = 20;
      muralBurstN = 18;
      muralParticulasIniciar();
      muralBurstIniciar();
    }
  } else {
    muralPressao -= dtCru * 2.0f;
    if (muralPressao < 0.0f) muralPressao = 0.0f;
  }
  // The same clamped dt drives fade, spring, focus, PIN and effects. Clamping once at entry prevents the
  // keyboard branch from receiving a jump when resuming.
  if (dt < 0.0f) dt = 0.0f;
  if (dt > 0.05f) dt = 0.05f;

  ambAtualizar(dt, reduzida);
  muralRecriar();
  contAtualizar();
  // The request happens in the update cycle, never in the draw. This way the cover shares the Home's
  // tex_cache and the frame only consults a ready GLuint.
  for (i = 0; i < muralN; i++) {
    // Revalidating on every update marks the item as hot in the LRU and replaces the GLuint if the cache
    // evicted it. `qualquer` keeps a smaller version during the promotion; the hit allocates and downloads
    // nothing, and the promotion happens once.
    muralTexturas[i] = tex_obter_larg_qualquer(muralCapas[i].url,
                                               muralPedidoLargura());
    if (muralTexturas[i]) {
      if (reduzida) muralFade[i] = 1.0f;
      else if (muralFade[i] < 1.0f) {
        muralFade[i] += dt / 0.30f;
        if (muralFade[i] > 1.0f) muralFade[i] = 1.0f;
      }
    }
  }
  // The visual only moves while the choice screen is alive and no PIN is in front. When leaving, app.c
  // stops calling this cycle; when entering again, perfilsel_iniciar resets the clock. Reduced motion keeps
  // the mural and the dots visible, but static.
  if (reduzida) {
    muralTempo = 0.0f;
    muralBurstTempo = 0.0f;
    muralPressao = 0.0f;
  }
  else if (pinDe < 0) {
    muralTempo += dt;
    muralBurstTempo += dt;
  }

  muralAtualizarAlvosLuz();
  { PSCena cena;
    int modo = modoFundo();
    if (modo == PS_FUNDO_FILMES || modo == PS_FUNDO_LUZ || modo == PS_FUNDO_PROJETOR) {
      montarCena(&cena, reduzida);
      psestilos_atualizar(dt, &cena, modo);
    } else if (modo == PS_FUNDO_ARTE) {
      // The light behind a profile with no art and no avatar (#295).
      montarCena(&cena, reduzida);
      psestilos_atualizar(dt, &cena, PS_FUNDO_LUZ);
    } }
  { int mudou = 0;
    for (i = 0; i < 6; i++)
      if (fabsf(muralLuzAlvo[i] - muralLuzAlvoAnterior[i]) > 0.0001f) { mudou = 1; break; }
    if (mudou) {
      memcpy(muralLuzInicio, muralLuz, sizeof muralLuzInicio);
      memcpy(muralLuzAlvoAnterior, muralLuzAlvo, sizeof muralLuzAlvoAnterior);
      muralLuzTempo = 0.0f;
    }
  }
  if (reduzida) {
    memcpy(muralLuz, muralLuzAlvo, sizeof muralLuz);
    memcpy(muralLuzInicio, muralLuzAlvo, sizeof muralLuzInicio);
    memcpy(muralLuzAlvoAnterior, muralLuzAlvo, sizeof muralLuzAlvoAnterior);
    muralLuzTempo = 0.30f;
  } else {
    float t;
    muralLuzTempo += dt;
    t = anim_clamp(muralLuzTempo / 0.30f, 0.0f, 1.0f);
    for (i = 0; i < 6; i++)
      muralLuz[i] = muralLuzInicio[i] + (muralLuzAlvo[i] - muralLuzInicio[i]) * t;
  }

  animEntrada = anim_reduzida(anim_mola(animEntrada, 1.0f, dt, NV_MOLA_TELA),
                              1.0f, reduzida);
  animPin = anim_reduzida(anim_mola(animPin, pinDe >= 0 ? 1.0f : 0.0f, dt, NV_MOLA_TELA),
                          pinDe >= 0 ? 1.0f : 0.0f, reduzida);
  for (i = 0; i < CONTA_PERFIL_MAX; i++) {
    float alvo = (i == foco && pinDe < 0) ? 1.0f : 0.0f;
    animFoco[i] = anim_mola(animFoco[i], alvo, dt,
                            alvo > animFoco[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
    if (reduzida) animFoco[i] = alvo;
  }

  if (pinTremor > 0.0f) { pinTremor -= dt; if (pinTremor < 0.0f) pinTremor = 0.0f; }
  { int resultado = atomic_load(&resultadoPin);
  if (verificando && resultado) {
    atomic_store(&resultadoPin, 0);
    verificando = 0;
    if (resultado == 1) {
      const ContaPerfil *p = perfis_item(pinDe);
      // Writes the active profile and the drawing thread, never the network thread: it is the one that writes
      // to disk and the rest of the app reads it every frame.
      if (p) perfis_definir_ativo(p->indice);
      memset(pin, 0, sizeof pin);
      pinDe = -1;
      concluido = 1;
    } else if (resultado == -2) {
      pinRede = 1;
      memset(pin, 0, sizeof pin);
    } else {
      pinErrado = 1;
      memset(pin, 0, sizeof pin);
      pinTremor = reduzida ? 0.0f : 0.40f;
    }
  }
  }
  if (foco >= perfis_n()) foco = perfis_n() > 0 ? perfis_n() - 1 : 0;

  // Do NOT conclude while the cycle that FETCHES the profiles is still running AND the list is still empty.
  //
  // The defect this fixes: app.c switches to this screen right after calling sync_iniciar(), which is
  // asynchronous. On the first frame perfis_n() is 0 because the response has not arrived, and "0 profiles"
  // is indistinguishable from "a single-person account". The screen dismissed itself BEFORE it existed, and
  // a two-person account fell silently into profile 1: the app synced and WROTE progress to the wrong profile,
  // without ever asking.
  //
  // With the disk cache the list usually exists on the first frame, and then the screen is already useful
  // while the cycle confirms. That is why the guard also looks at perfis_n(), and not only at the sync state.
  if (sync_estado() == SYNC_RODANDO && perfis_n() == 0) return;

  // Once the cycle is done, "none or one unlocked" is a real answer: go straight on. A network error is never
  // the same as "an account without profiles", so this only happens with SYNC_PRONTO. The question is
  // perfis_sem_escolha() and not perfis_precisa_escolher(): this screen is also opened ON PURPOSE by the
  // "switch profile" entry of the menu, and there the session flag is already set, so the screen would close
  // itself on the next frame.
  if (sync_estado() == SYNC_PRONTO && perfis_sem_escolha() && pinDe < 0) concluido = 1;
}

void perfilsel_preparar(int ligado, Uint32 agora) {
  preparando = ligado;
  preparandoDesde = agora;
}
int perfilsel_preparando(void) { return preparando; }

int perfilsel_quer_sair(void) { int v=sair; sair=0; return v; }
int perfilsel_pediu_repetir(void) { int v=repetir; repetir=0; return v; }
void perfilsel_continuar_ativo(void) {
  // Back only gets here after perfis_pode_dispensar(): there is a saved profile and it is not protected by a
  // PIN. It is the same conclusion as an explicit choice, so the Home and the trailer are not left in an
  // intermediate state after keeping the previous profile.
  concluido = 1;
}

// --- DESENHO -----------------------------------------------------------------

// GIF ON THE AVATAR (issue #45). The profile photo can be a .gif uploaded by the account, and until now it
// became the first still frame: every file goes through the ONE-frame decoder. Only the focused profile
// animates (gif.c holds ONE animation at a time) and only on Tizen: on webOS gif_textura returns 0 and the
// photo stays still, the same rule as the collection covers (#29).
static const ContaPerfil *gifDono;
static int    gifAnima = -1;
static GLuint gifTex;

static void gifReset(void) {
  gifDono = NULL;
  gifAnima = -1;
  gifTex = 0;
  gif_parar();
}

// The profile circle: a dark socket, the account color on top and, when there is one, the photo. Three
// layers and not one, because the color has to DIM when not focused without turning into a black hole over
// the background art: the socket is what guarantees the dimming is the same with and without art.
static void disco(GfxRect a, const ContaPerfil *p, float f, float alfa,
                  int focado) {
  float cr = 0.12f, cg = 0.53f, cb = 0.90f;
  float vivo = 0.55f + 0.45f * f;
  GLuint foto;
  corDe(p->corHex, &cr, &cg, &cb);
  corLegivel(&cr, &cg, &cb);
  gfx_rect(a, 0, GFX_DISCO, 0, 0, 0, 0, 0.09f, 0.09f, 0.10f, alfa);
  gfx_rect(a, 0, GFX_DISCO, 0, 0, 0, 0, cr, cg, cb, vivo * alfa);
  foto = p->avatarUrl[0] ? tex_obter_larg(p->avatarUrl, a.w) : 0;
  // Static avatars also end the previous focus session (#660).
  if (focado && gifDono != p) { gifReset(); gifDono = p; }
  if (focado && gif_pode_animar() && !ajustes_animacoes_reduzidas()
      && p->avatarUrl[0] && strstr(p->avatarUrl, ".gif")) {
    // The file is requested on every frame in which this profile is the focus: outside it, no download starts
    // (see the note on gif_pode_animar in gif.h).
    const char *arq = tex_arquivo(p->avatarUrl);
    if (gifAnima < 0 && arq) gifAnima = gif_animado(arq);
    if (arq && gifAnima > 0) {
      // On every draw: the clock belongs to gif.c, and without an expired frame the call uploads nothing
      // (1.4.7; the 67 ms step held the GIF at 15 fps).
      GLuint m = gif_textura(arq, (int)a.w);
      if (m) gifTex = m;
      if (gifTex) foto = gifTex;
    }
  }
  if (foto) {
    // Both decoders preserve the source aspect; share the static cover crop (#621).
    gfx_tex_aspect_atual = tex_aspecto(p->avatarUrl);
    gfx_rect(a, foto, GFX_AVATAR, 0, 0, 0, 0, 1, 1, 1, vivo * alfa);
    gfx_tex_aspect_atual = 0;
  } else {
    char ini[8];
    TxtLinha l;
    inicialDe(p->nome, ini, sizeof ini);
    l = txt_linha(a.w >= 230.0f ? TXT_TITULO1 : TXT_TITULO2, ini, 255, 255, 255, 255);
    txt_desenhar_alpha(l, a.x + (a.w - l.w) * 0.5f, a.y + (a.h - l.h) * 0.5f,
                       (0.80f + 0.20f * f) * alfa);
  }
}

// Glow of the profile color behind the focused circle. Concentric rings of low alpha instead of a gradient:
// the shader does not have one, and the alternative (a large translucent disc) shows its own edge. With
// PS_HALO_ALFA per ring, the step between one and the next stays below what can be seen on a TV.
static void halo(GfxRect a, const ContaPerfil *p, float f) {
  float cr = 0.12f, cg = 0.53f, cb = 0.90f;
  int i;
  if (f <= 0.02f) return;
  corDe(p->corHex, &cr, &cg, &cb);
  corLegivel(&cr, &cg, &cb);
  // A DIFFUSE LIGHT in the profile color, not concentric rings ("remove this overlay around the profiles",
  // owner, 21/09/2026): the radial falloff blob of GFX_SOMBRA, twice the avatar's size, only lights up with
  // focus.
  { float cresce = a.w * 1.1f;
    GfxRect r = { a.x - cresce * 0.5f, a.y - cresce * 0.5f, a.w + cresce, a.h + cresce };
    gfx_rect(r, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, cr, cg, cb, 0.45f * f);
    return; }
  for (i = PS_HALO_N; i >= 1; i--) {
    float k = PS_HALO_ATE * (float)i / (float)PS_HALO_N * f;
    float cresce = a.w * k;
    GfxRect r = { a.x - cresce * 0.5f, a.y - cresce * 0.5f, a.w + cresce, a.h + cresce };
    gfx_rect(r, 0, GFX_DISCO, 0, 0, 0, 0, cr, cg, cb, PS_HALO_ALFA * f);
  }
}

// THE LOADING INDICATOR over the chosen avatar: the same twelve-dot ring as the player (anelCarregando), on a
// dark veil so it reads over any photo. With reduced animations the dots stay still and only the brightness
// pulses: it still says "waiting" without any spinning motion.
static void giro(GfxRect av, Uint32 agora, float alfa, int reduzida) {
  float cx = av.x + av.w * 0.5f, cy = av.y + av.h * 0.5f;
  float raio = av.w * 0.24f, ponto = av.w * 0.05f;
  float t = (float)(agora - preparandoDesde);
  float giroAng = reduzida ? 0.0f : t * 0.006f;
  float pulso = reduzida ? 0.75f + 0.25f * sinf(t * 0.004f) : 1.0f;
  float ar, ag, ab;
  int k;
  if (ponto < 6.0f) ponto = 6.0f;
  gfx_rect(av, 0, GFX_DISCO, 0, 0, 0, 0, 0.0f, 0.0f, 0.0f, 0.70f * alfa);
  ajustes_acento(&ar, &ag, &ab);
  for (k = 0; k < 12; k++) {
    float ang = k * 6.2831853f / 12.0f + giroAng;
    float br = .18f + .82f * k / 11.0f;
    GfxRect pt = { cx + cosf(ang) * raio - ponto * 0.5f,
                   cy + sinf(ang) * raio - ponto * 0.5f, ponto, ponto };
    gfx_cor(pt, .5f, ar, ag, ab, br * pulso * alfa);
  }
}

static void desenhaFundo(void) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  // With the mural (Settings, AJ_PS_FUNDO on) the screen is true black and the mural is the only background;
  // profiles without a catalog yet still get particles. When off, the background is the login stripes (1.7.2),
  // the same family as the opening.
  if (ajustes_ps_fundo() == 1 && login_fundo_desenhar(1.0f)) return;
  gfx_cor(tela, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
}

static TxtLinha pinTitulo(const char *nome) {
  char t[128];
  snprintf(t, sizeof t, i18n("PIN de %s"), nome && nome[0] ? nome : i18n("perfil"));
#ifdef NV_TOUCH_UI
  if (layout_modo_mobile()) return txt_linha_corta(TXT_TITULO3, t, 255, 255, 255, 255, fmaxf(1.0f, NV_TELA_W - 96.0f));
#endif
  return txt_linha(TXT_TITULO3, t, 255, 255, 255, 255);
}

static void desenhaPin(void) {
  static const char *ROT[PS_TECLA_COLS * PS_TECLA_LINS] =
    { "1","2","3", "4","5","6", "7","8","9", "","0","←" };
  const ContaPerfil *p = perfis_item(pinDe);
  float largura = PS_TECLA_COLS * PS_TECLA + (PS_TECLA_COLS - 1) * PS_TECLA_GAP;
  float x0 = (NV_TELA_W - largura) * 0.5f;
  float y0 = 540.0f;
  float a = animPin;
  int i;
  size_t n = strlen(pin), mostrar;
  // The PIN is a modal layer: a tap on the background cannot choose another profile.
  ponteiro_camada();
  ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, NULL, 0, 0);

  { GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, 0.02f, 0.02f, 0.025f, 0.88f * a); }
  if (!p) return;

  // Who is being unlocked, with their face. Without the avatar here, the keypad could belong to any profile, and
  // on a numeric keypad there is nothing on screen that says whose lock it is.
  { GfxRect av = { (NV_TELA_W - 132.0f) * 0.5f, 176.0f, 132.0f, 132.0f };
    disco(av, p, 1.0f, a, 1); }

  { TxtLinha l = pinTitulo(p->nome);
    txt_desenhar_alpha(l, (NV_TELA_W - l.w) * 0.5f, 344.0f, a); }

  // Dots, never the digits: someone walking through the room does not need to read the PIN. Discs and not
  // asterisks: the font's '*' sits at the CAPITAL HEIGHT, that is, floating at the top of the line, and the row
  // read as dirt instead of a password.
  mostrar = n > 4 ? n : 4;
  if (mostrar > PS_PIN_MAX) mostrar = PS_PIN_MAX;
  { float total = (float)mostrar * PS_PONTO_PASSO - (PS_PONTO_PASSO - PS_PONTO);
    float px = (NV_TELA_W - total) * 0.5f;
    // Wrong PIN: the dots shake sideways and settle (decaying sine, 0.4 s).
    if (pinTremor > 0.0f) px += sinf(pinTremor * 50.0f) * 18.0f * (pinTremor / 0.40f);
    size_t k;
    for (k = 0; k < mostrar; k++) {
      GfxRect d = { px + (float)k * PS_PONTO_PASSO, 434.0f, PS_PONTO, PS_PONTO };
      gfx_rect(d, 0, GFX_DISCO, 0, 0, 0, 0, 1, 1, 1, (k < n ? 0.96f : 0.20f) * a);
    } }

  { const char *aviso = NULL;
    int cr = 236, cg = 108, cb = 108;
    if (verificando)   { aviso = "verificando…"; cr = 200; cg = 202; cb = 210; }
    else if (pinRede)  { aviso = "Sem conexão. Tente novamente."; cg = 150; cb = 150; }
    else if (pinErrado){ aviso = "PIN incorreto"; }
    if (aviso) {
      TxtLinha l = txt_linha(TXT_BODY, aviso, cr, cg, cb, 255);
      txt_desenhar_alpha(l, (NV_TELA_W - l.w) * 0.5f, 486.0f, a);
    } }

  for (i = 0; i < PS_TECLA_COLS * PS_TECLA_LINS; i++) {
    int col = i % PS_TECLA_COLS, lin = i / PS_TECLA_COLS;
    GfxRect r = { x0 + col * (PS_TECLA + PS_TECLA_GAP),
                  y0 + lin * (PS_TECLA + PS_TECLA_GAP), PS_TECLA, PS_TECLA };
    int f = (i == pinFoco && !verificando);
    if (i == PS_PIN_VAZIO) continue;
    if (pinDe >= 0 && !verificando && !preparando)
      ponteiro_alvo(r.x, r.y, r.w, r.h, pinFocar, NULL, i, pinDe);
    TxtLinha l;
    // SURFACE FOCUS: dark background (--focus-bg #303030) with white text and a 4px ring outside. This screen used
    // to do the opposite: a white pill with black text, which is exactly the pattern that the NV_COR_FOCO note in
    // layout.h describes as wrong and says not to repeat.
    if (f) {
      gfx_cor(r, NV_RAIO_PILL, NV_COR_FOCO_R, NV_COR_FOCO_G, NV_COR_FOCO_B, a);
      float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
      gfx_anel_fora(r, NV_RAIO_PILL, 0.0f, NV_ANEL_FOCO, ar, ag, ab, a);
    } else {
      gfx_cor(r, NV_RAIO_PILL, 1.0f, 1.0f, 1.0f, 0.09f * a);
    }
    l = txt_linha(TXT_TITULO3, ROT[i], f ? 255 : 214, f ? 255 : 216, f ? 255 : 224, 255);
    txt_desenhar_alpha(l, r.x + (r.w - l.w) * 0.5f, r.y + (r.h - l.h) * 0.5f, a);
  }
}

void perfilsel_desenhar(Uint32 agora) {
  int i, m = perfis_n();
  float d, vao, largura, x, subida, a;
  int reduzida = ajustes_animacoes_reduzidas();

  ponteiro_camada();
  ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, NULL, 0, 0);

  // Filmes/Luz/Projetor (psestilos) open by painting the whole screen opaque: the black here would be a glClear
  // covered by another one, without changing a single pixel.
  { int m0 = modoFundo();
    if (m0 != PS_FUNDO_FILMES && m0 != PS_FUNDO_LUZ && m0 != PS_FUNDO_PROJETOR) desenhaFundo(); }

  // The whole screen RISES a few pixels when it appears. It is the same gesture as the rest of the app (spring
  // NV_MOLA_TELA) and it is what stops the switch from the login/home to this screen from reading as a video cut.
  subida = (1.0f - animEntrada) * 28.0f;
  a = animEntrada;

  // The covers are context at low opacity; the profile row remains the first thing the eye finds and receives
  // all the legibility. AJ_PS_FUNDO off: no mural. The setting existed and was not being read.
  { int modo = modoFundo();
    if (modo == PS_FUNDO_FILMES || modo == PS_FUNDO_LUZ || modo == PS_FUNDO_PROJETOR) {
      PSCena cena;
      montarCena(&cena, reduzida);
      psestilos_desenhar(&cena, modo, a * (pinDe >= 0 ? 0.30f : 1.0f));
    } else {
      float cob = modo == PS_FUNDO_ARTE ? ambDesenhar(a) : 0.0f;
      // "Profile art": where the art does not cover (no art and no avatar, or
      // still downloading) the profile's colour light shows — never the movie
      // wall, which made this option look identical to "Filmes" (#295).
      if (modo == PS_FUNDO_ARTE && cob < 0.999f) {
        PSCena cena;
        montarCena(&cena, reduzida);
        psestilos_desenhar(&cena, PS_FUNDO_LUZ,
                           a * (1.0f - cob) * (pinDe >= 0 ? 0.30f : 1.0f));
      } else if (modo != PS_FUNDO_LISTRAS && modo != PS_FUNDO_ARTE && cob < 0.999f)
        muralDesenhar(a * (1.0f - cob) * (pinDe >= 0 ? 0.30f : 1.0f), reduzida);
    } }

  { TxtLinha t = txt_linha(TXT_TITULO1, "Quem está assistindo?", 255, 255, 255, 255);
    TxtLinha sombra = txt_linha(TXT_TITULO1, "Quem está assistindo?", 0, 0, 0, 230);
    txt_desenhar_alpha(sombra, (NV_TELA_W - sombra.w) * 0.5f + 2.0f,
                       PS_TITULO_Y + subida + 3.0f, a * 0.78f);
    txt_desenhar_alpha(t, (NV_TELA_W - t.w) * 0.5f, PS_TITULO_Y + subida, a); }

  // No mark in the corner (owner, 05/10): the screen is only the question and the people.

  // While the list has not arrived, say so. A screen with a title and nothing below it reads as a freeze.
  if (m == 0) {
    const char *msg = sync_estado() == SYNC_FALHOU
      ? "Não foi possível carregar os perfis. OK: tentar novamente"
      : "Carregando os perfis da sua conta…";
    TxtLinha e = txt_linha(TXT_BODY, msg, 176, 179, 190, 255);
    if (!preparando && sync_estado() == SYNC_FALHOU)
      ponteiro_alvo((NV_TELA_W - e.w) * 0.5f, 450.0f + subida,
                    (float)e.w, (float)e.h + 40.0f, NULL, perfisRetentar, 0, 0);
    txt_desenhar_alpha(e, (NV_TELA_W - e.w) * 0.5f, 470.0f + subida, a);
    return;
  }

  { TxtLinha s = txt_linha(TXT_CALLOUT,
                           "Cada perfil tem sua própria lista e seu progresso.",
                           166, 169, 180, 255);
    TxtLinha sombra = txt_linha(TXT_CALLOUT,
                                "Cada perfil tem sua própria lista e seu progresso.",
                                0, 0, 0, 230);
    txt_desenhar_alpha(sombra, (NV_TELA_W - sombra.w) * 0.5f + 2.0f,
                       PS_SUB_Y + subida + 3.0f, a * 0.78f);
    txt_desenhar_alpha(s, (NV_TELA_W - s.w) * 0.5f, PS_SUB_Y + subida, a); }

  d = diametro(m);
  vao = vaoDe(m, d);
  largura = (float)m * d + (float)(m - 1) * vao;
  x = (NV_TELA_W - largura) * 0.5f;
#ifdef NV_TOUCH_UI
  psToqueMaximo = fmaxf(0.0f, largura - (NV_TELA_W - 2.0f * NV_MARGEM_X));
  psToquePasso = d + vao;
  psToqueX = anim_clamp(psToqueX, 0.0f, psToqueMaximo);
  if (psToqueMaximo > 0.0f) {
    if (!psToqueLivre) {
      float esq = foco * psToquePasso, dir = esq + d, util = NV_TELA_W - 2.0f * NV_MARGEM_X;
      if (dir - psToqueX > util) psToqueX = dir - util;
      if (esq - psToqueX < 0.0f) psToqueX = esq;
    }
    x = NV_MARGEM_X - psToqueX;
    psToqueRegiao = (GfxRect){NV_MARGEM_X, PS_FILA_Y - 40.0f, NV_TELA_W - 2.0f * NV_MARGEM_X, 560.0f};
    if (!preparando && pinDe < 0) ponteiro_rolagem(psToqueRolar);
  }
#endif

  for (i = 0; i < m; i++) {
    const ContaPerfil *p = perfis_item(i);
    float f = animFoco[i];
    float px = x + (float)i * (d + vao);
    float cresce = d * NV_FOCO_ESCALA_P * f;
    float y = PS_FILA_Y + subida;
    GfxRect av = { px - cresce * 0.5f, y - cresce * 0.5f - NV_FOCO_LIFT * f,
                   d + cresce, d + cresce };
    TxtLinha nome, sombra;
    int c;
    if (!p) continue;

    halo(av, p, f);
    // CONCENTRIC RING, not an outline painted over: a white disc behind, slightly larger. It is the pattern the home
    // already uses for the social avatar, and the only one that keeps the thickness uniform at any size.
    if (f > 0.02f) {
      float e = NV_ANEL_FOCO * f;
      gfx_rect((GfxRect){ av.x - e, av.y - e, av.w + e * 2, av.h + e * 2 },
               0, GFX_DISCO, 0, 0, 0, 0, 0.97f, 0.97f, 0.99f, f * a);
    }
    // Only the focused avatar animates, and not while the PIN keypad is on top: gif.c holds one animation at a time,
    // and the two discs would fight over the texture.
    disco(av, p, f, a, i == foco && pinDe < 0);
    if (preparando && i == foco) giro(av, agora, a, reduzida);

    // 176 and not 140 in the unfocused state: the contrast note is worth 3 m, and dark gray on near-black is
    // unreadable from the sofa.
    c = 176 + (int)(79.0f * f);
    nome = txt_linha_corta(d >= 230.0f ? TXT_TITULO3 : TXT_HEADLINE, p->nome,
                           c, c, c + 6 > 255 ? 255 : c + 6, 255, d + vao * 0.9f);
    if (!preparando && pinDe < 0)
      ponteiro_alvo(av.x, av.y, av.w,
                    av.h + PS_NOME_GAP + (float)nome.h + PS_CONT_NOME_GAP + contAltura(),
                    perfilFocar, perfilAtivar, i, p->indice);
    sombra = txt_linha_corta(d >= 230.0f ? TXT_TITULO3 : TXT_HEADLINE, p->nome,
                             0, 0, 0, 220, d + vao * 0.9f);
    txt_desenhar_alpha(sombra, px + (d - sombra.w) * 0.5f + 2.0f,
                       y + d + PS_NOME_GAP + 3.0f - NV_FOCO_LIFT * f * 0.5f,
                       a * 0.90f);
    txt_desenhar_alpha(nome, px + (d - nome.w) * 0.5f,
                       y + d + PS_NOME_GAP - NV_FOCO_LIFT * f * 0.5f, a);

    if (p->temPin) {
      // THE WORD in a pill, not a padlock. The emoji U+1F512 does not exist in the embedded font and comes out as an
      // empty rectangle: the same trap that gfx.h already records about U+25B6 ("depending on the font glyph is a
      // lottery"). Text that the font has always draws.
      TxtLinha sel = txt_linha(TXT_CAPTION, "PIN", 226, 228, 236, 255);
      float sy = y + d + PS_NOME_GAP + (float)nome.h + PS_SELO_GAP
                 - NV_FOCO_LIFT * f * 0.5f;
      GfxRect pilula = { px + (d - ((float)sel.w + 32.0f)) * 0.5f, sy,
                         (float)sel.w + 32.0f, (float)sel.h + 10.0f };
      gfx_cor(pilula, NV_RAIO_PILL, 1.0f, 1.0f, 1.0f, (0.10f + 0.10f * f) * a);
      txt_desenhar_alpha(sel, pilula.x + 16.0f, pilula.y + 5.0f, a);
    }
    // The "continue" block only exists for a profile without a PIN (perfilcont_de: what someone watched is the
    // profile's content). "Nothing to continue" only when the setting is on and the profile is opened.
    if (!preparando && pinDe < 0 && contQuer) {
      float cy = y + d + PS_NOME_GAP + (float)nome.h + PS_CONT_NOME_GAP
                 - NV_FOCO_LIFT * f * 0.5f;
      contDesenhar(i, px + d * 0.5f, cy, f, a, d + vao, !p->temPin);
    }
  }

  // NO TIP BAR IN THE FOOTER (owner, 05/10). Only "Preparando o perfil…" stays, because it is a state and not an
  // instruction.
  if (preparando) {
    TxtLinha l = txt_linha(TXT_ILHA_APOIO, i18n("Preparando o perfil…"), 209, 207, 204, 255);
    float ilhaW = (float)l.w + PS_ILHA_PAD * 2.0f;
    GfxRect ilha = { (NV_TELA_W - ilhaW) * 0.5f, PS_DICA_Y, ilhaW, PS_ILHA_H };
    plrui_material(ilha, PS_ILHA_H * 0.5f, 0, a);
    txt_desenhar_alpha(l, ilha.x + PS_ILHA_PAD, ilha.y + (ilha.h - (float)l.h) * 0.5f, a);
  }

  if (animPin > 0.004f) desenhaPin();
}

#ifdef NV_PERFILSEL_TEST
void perfilsel_teste_estado(PerfilSelTesteEstado *e) {
  int i;
  if (!e) return;
  memset(e, 0, sizeof *e);
  for (i = 0; i < 8; i++) e->foco[i] = animFoco[i];
  e->pin = animPin;
  memcpy(e->luz, muralLuz, sizeof e->luz);
  memcpy(e->luz_alvo, muralLuzAlvo, sizeof e->luz_alvo);
  memcpy(e->fade, muralFade, sizeof e->fade);
  e->mural_tempo = muralTempo;
  e->burst_tempo = muralBurstTempo;
  e->mural_n = muralN;
  e->particulas = muralPartN;
  e->burst = muralBurstN;
#ifdef NV_PERFILSEL_TEST
  e->burst_desenhado = muralBurstDesenhado;
#endif
  for (i = 0; i < 8; i++) e->cont_tem[i] = contCard[i].tem;
  e->amb_t = ambT; e->amb_atual = ambAtual; e->amb_ant = ambAnt;
  e->amb_fonte = !ambTemUrl(ambAtual) ? 0 : ambEhAvatar(ambAtual) ? 2 : 1;
}
#endif

int perfilsel_concluido(void) { return concluido; }
