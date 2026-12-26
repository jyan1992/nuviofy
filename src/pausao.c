#include "pausao.h"
#include "catalogo.h"
#include "ajustes.h"
#include "gfx.h"
#include "text.h"
#include "sinopse.h"
#include "anim.h"
#include "layout.h"
#include "telefoneui.h"
#include "idioma.h"
#include "relogiofim.h"
#include "plrui.h"
#include "plrilha.h"
#include "artehero.h"
#include "pausacom.h"
#include "extras.h"
#include "notasui.h"
#include "polegar.h"   // Casa (2026-12-18): the green thumb
#include "imdbnota.h"
#include "agendaui.h"
#include "comentordem.h"
#include "idiomacod.h"
#include "tex_cache.h"
#define NV_ESCALA_TELA   // the whole file is measured by the virtual screen (escala.h)
#include "escala.h"
#include "ponteiro.h"
#include <time.h>
#include <stdio.h>
#include <string.h>

// The four seconds (the web uses five, playerScreen.js:567; the owner asked for 4).
// It is not a matter of taste: it is what separates "I paused for a moment" from "I paused to read". Shortening it
// makes the panel jump in the face of whoever only adjusted the volume.
#define PAUSAO_ESPERA_MS  4000u

// GLASS UI (mockup approved on 03/10, frame "pausa"): the veil is a gradient from the LEFT (the .34 leaves the whole
// screen), the title is the LOGO, the cast gets faces, and the bar is the SAME as the OSD (plrui_barra), at the player margin.
// The time goes to the island's pill, which says "Pausado". Everything is anchored to the base: the block ends 150 px
// above it.
// Casa (2026-12-14): it said 96 while the player moved to 64, so the bar stepped 32 px when the panel came in.
#define PAUSAO_X          NV_ILHA_MARGEM_D   // same indent as the player content (PLR_MARGEM)
#define PAUSAO_BASE      150.0f    // margem inferior da ficha
#define PAUSAO_LARG      900.0f    // largura da sinopse
#define PAUSAO_LD_SIN     36.0f    // 23 px x 1,55
#define PAUSAO_SIN_LINHAS     3
#define PAUSAO_CHIP_H     56.0f
// NOTES: all the ones the title has (IMDb, TMDB, Rotten Tomatoes, Metacritic, Letterboxd...), on their own line below
// the meta, with a gap of 40 between them (the title page uses 24; here the panel is calmer). If they do not fit, the
// lowest-priority one drops; it never squeezes.
#define PAUSAO_NOTAS_H    34.0f
#define PAUSAO_NOTAS_VAO  40.0f
#define PAUSAO_BARRA_Y   (NV_TELA_H - 90.0f)   // 990 em 1080; tela virtual (escala.h)

// How many cast names fit: what the CatItem stores; the layout cuts by the screen width.
#define PAUSAO_ELENCO_MAX CAT_ELENCO_MAX
// CAST and COMMENTS speak the language of the title page (detail.c: desenhaElenco and desenhaComentarios): round avatar
// with name and role centred; glass card with user, text, and the footer "9/10   17 curtidas" (same colours, same fonts,
// same i18n phrases). The comments rotate every 6.5 s with fades at the edges: with no interaction, the panel is only
// there to be looked at.
#define PAUSAO_FOTO       112.0f
#define PAUSAO_FOTO_VAO    38.0f
#define PAUSAO_CARTA_H    (PAUSAO_FOTO + 10.0f + 26.0f + 48.0f)   // name and up to two lines of role
#define PAUSAO_COM_PAD     24.0f
#define PAUSAO_COM_LINHAS      2
#define PAUSAO_COM_H      142.0f   // 24 + 2 x 30 + 12 + rodape 22 + 24
#define PAUSAO_COM_MS    6500u
#define PAUSAO_COM_FADE   350.0f

static int    visivel;
static float  anim;            // 0..1, a entrada por mola
static int    silencio;        // Casa (2026-12-14): dismissed with Back, waits for the next key (pausao_dispensar)
static Uint32 desdeQuando;     // when the condition started to hold; 0 = does not hold
static Uint32 comT0;           // when the panel rose: clock of the comment rotation
static int    comProntos;      // there were comments when the panel rose (it does not jump later)
static int    idxItem = -1;
static char   idItem[64];      // o titulo de idxItem (#190; ver pausao.h)
static char   epLinha[220];
static int    epTemp, epEp;  // temporada/episodio em cena (0 = filme)
static char   epSinopse[420];  // EPISODE synopsis; empty falls back to the series one

// See pausao.h. Clearing `desdeQuando` makes pausao_atualizar re-arm from NOW
// on the next frame, which is exactly what the web's schedulePauseOverlay() does.
void pausao_activity(void) {
  desdeQuando = 0;
  silencio = 0;
}

void pausao_dispensar(void) {
  visivel = 0;
  desdeQuando = 0;
  silencio = 1;
}

float pausao_anim(void) { return anim; }

void pausao_fechar(void) {
  visivel = 0;
  silencio = 0;
  anim = 0.0f;
  desdeQuando = 0;
  idxItem = -1;
  idItem[0] = 0;
  epLinha[0] = 0;
  epSinopse[0] = 0;
}

int pausao_indice(void) { return cat_indice_vivo(idxItem, idItem); }

void pausao_atualizar(float dt, Uint32 agora, int podeSubir, int idx,
                      const char *imdb, int temporada, int episodio,
                      const char *linhaEp, const char *sinopseEp) {
  idxItem = idx;
  snprintf(idItem, sizeof idItem, "%s", imdb ? imdb : "");
  snprintf(epLinha, sizeof epLinha, "%s", linhaEp ? linhaEp : "");
  snprintf(epSinopse, sizeof epSinopse, "%s", sinopseEp ? sinopseEp : "");
  epTemp = temporada; epEp = episodio;
  // The ratings are also requested during the wait (summary by IMDb, with its own cache and thread).
  if (podeSubir && ajustes_pausa_overlay() && ajustes_pausa_notas() && imdb && !strncmp(imdb, "tt", 2) && episodio <= 0) {
    const CatItem *c = cat_item(pausao_indice());
    if (c) extras_resumo_pedir(imdb, !strcmp(c->tipo, "series"), c->sinopse[0] == 0);
  }
  // The comments are requested while the panel still waits the 4 s: when it rises they are already there. Idempotent by
  // key (pausacom.h). Without an imdb the request clears the list: a comment from another title never stays.
  // Casa (2026-12-15): Trakt comments are the social part of the pause panel: with the profile's social features off
  // (owner, 15/12) they are not fetched nor shown, and the cast keeps the room.
  if (podeSubir && ajustes_pausa_overlay() && ajustes_pausa_comentarios() && ajustes_social()) {
    pausacom_definir_idioma(idioma_iso(ajustes_idioma()));
    pausacom_pedir(imdb, temporada, episodio);
  } else if (!ajustes_pausa_comentarios() || !ajustes_social()) {
    pausacom_limpar();   // switched off with the panel up: nothing stays on screen or in memory
  }

  // The setting is checked HERE and not at opening: switching the option off while the panel is up must drop the panel,
  // not only take effect on the next film.
  if (!podeSubir || !ajustes_pausa_overlay()) {
    // schedulePauseOverlay/syncPauseOverlayState (:7397): a condition that drops takes the panel down and ZEROES the clock.
    // Re-arming from where it stopped would make a sequence of short pauses add up to four seconds, and the panel would rise
    // on its own in the middle of a scene.
    visivel = 0;
    desdeQuando = 0;
    silencio = 0;
  } else if (!silencio) {
    if (!desdeQuando) desdeQuando = agora;
    if (!visivel && agora - desdeQuando >= ajustes_pausa_espera_ms()) {
      visivel = 1; comT0 = agora;
      // Only what has already arrived enters the panel: a late comment would make the whole sheet rise 140 px in the middle of
      // reading.
      comProntos = pausacom_n() > 0;
    }
  }

  anim = anim_mola(anim, visivel ? 1.0f : 0.0f, dt,
                   visivel ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  if (!visivel && anim < 0.004f) anim = 0.0f;
}

// While the panel is still leaving it stays drawn, but it is NO LONGER visible to whoever asks: if it were, the player
// would keep the controls collapsed during the exit, and the bar would only come back after the fade.
int pausao_visivel(void) { return visivel; }

int pausao_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!visivel || !e || e->type != SDL_KEYDOWN) return PAUSAO_LIVRE;
  k = e->key.keysym.sym;

  // player_evento dismisses this panel on Back before reaching this handler.
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) return PAUSAO_LIVRE;

  visivel = 0;
  desdeQuando = 0;

  // playerScreen.js:22212: OK/Play with the panel up takes the panel down AND resumes. It is the obvious gesture: whoever is
  // looking at the sheet and presses the centre wants to go back to the film, not just close a box.
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)
    return PAUSAO_RETOMAR;

  // Any other key (:22218): takes the panel down and gives back the controls. The 5 s clock starts again on its own at the
  // next `pausao_atualizar`, because `desdeQuando` was zeroed, which is `schedulePauseOverlay()` on the web.
  return PAUSAO_CONSUMIU;
}

// The "Pausado" BADGE (56 px pill with the icon). Public since 29/09/2026: the OSD of the paused live channel uses this same
// badge, not a look-alike.
float pausao_selo(float x, float y, int direita, float a) {
  TxtLinha lp = txt_linha(TXT_PLR_CORPO, "Pausado", 246, 247, 250, 255);
  float d = PAUSAO_SELO_H, pw = d + 18.0f + (float)lp.w + 26.0f;
  GfxRect pil, ic;
  if (direita) x -= pw;
  pil = (GfxRect){ x, y, pw, d };
  ic  = (GfxRect){ x + 8.0f, y + 8.0f, d - 16.0f, d - 16.0f };
  if (ajustes_vidro()) gfx_vidro_painel(pil, 0.5f, 0.55f, a);
  else                 gfx_cor(pil, 0.5f, 1, 1, 1, 0.16f * a);
  gfx_icone(ic, "pause", 0.96f, 0.96f, 0.96f, 0.94f * a);
  txt_desenhar_alpha(lp, x + d + 6.0f, y + (d - (float)lp.h) * 0.5f, a);
  return pw;
}


// The catalog meta fields with the 4 px dot between them (21/400 at 66%).
static float metaPontos(const char *meta, float x, float y, float maxW, float a) {
  char m[192];
  char *q = m, *f;
  float x0 = x;
  int prim = 1;
  snprintf(m, sizeof m, "%s", meta);
  while (q && *q) {
    TxtLinha l;
    f = strstr(q, " \xc2\xb7 ");
    if (f) *f = 0;
    if (!*q) { q = f ? f + 4 : NULL; continue; }   // campo vazio: sem ponto solto
    l = txt_linha(TXT_CAPTION2, q, 243, 242, 239, 168);
    if (!prim) {
      gfx_cor((GfxRect){ x + 10.0f, y + l.h * 0.5f - 2.0f, 4.0f, 4.0f }, 0.5f, 0.953f, 0.949f, 0.937f, 0.40f * a);
      x += 24.0f;
    }
    if (x + l.w > x0 + maxW) break;
    txt_desenhar_alpha(l, x, y, a);
    x += l.w; prim = 0;
    q = f ? f + 4 : NULL;
  }
  return (float)txt_linha(TXT_CAPTION2, "Ag", 0, 0, 0, 255).h;
}

// POINTER (#99): the sheet has no focusable item (the player stops registering the controls while it is up). A full-screen
// target, with a focus that changes nothing, makes the click the usual OK (pausao_evento: takes the sheet down and resumes,
// the web gesture) even with the island's pill registering its own.
static void ponteiroFicha(int a, int b) { (void)a; (void)b; }

static void pausao_desenharCorpo_(Uint32 agora, const PausaoCena *cena);
// Enlarged layer (escala.h): the body draws on the virtual screen.
void pausao_desenhar(Uint32 agora, const PausaoCena *cena) {
  ESCALA_INI();
  pausao_desenharCorpo_(agora, cena);
  ESCALA_FIM();
}
// The role of one cast member, centred under the name: one line when it fits, otherwise split at the
// space that lets the first line hold the most; only the second one may end with "…".
static void pausaoPapel(const char *s, float x, float y, float w, float a) {
  char l1[128];
  size_t corte = 0, k;
  TxtLinha l;
  if (txt_largura(TXT_CAPTION2, s) > w) {
    for (k = 1; s[k] && k < sizeof l1; k++) {
      if (s[k] != ' ') continue;
      memcpy(l1, s, k); l1[k] = 0;
      if (txt_largura(TXT_CAPTION2, l1) > w) break;
      corte = k;
    }
  }
  if (corte) {
    memcpy(l1, s, corte); l1[corte] = 0;
    l = txt_linha(TXT_CAPTION2, l1, 196, 196, 196, 255);
    txt_desenhar_alpha(l, x + (w - (float)l.w) * 0.5f, y, a);
    y += 24.0f;
    s += corte + 1;
  }
  l = txt_linha_corta(TXT_CAPTION2, s, 196, 196, 196, 255, w);
  txt_desenhar_alpha(l, x + (w - (float)l.w) * 0.5f, y, a);
}

static void pausao_desenharCorpo_(Uint32 agora, const PausaoCena *cena) {
  const CatItem *c;
  float a = anim, y, sobe, alt = 0.0f, hSin = 0.0f, hMeta = 0.0f, lw = 0.0f, lh = 0.0f;
  const char *marca, *sin;
  GLuint logo = 0;
  TxtLinha lEp = { 0 };
  int temEp = 0, temCast, nCom, i;
  NotasPlano notas;
  int polegar = 0;   // Casa (2026-12-18): the green thumb's frozen average (polegar.h)
  int polEspera = 0;   // Casa (2026-12-18): 1 while a title's thumb may still land (polegar_espera): keep its slot
  float wPol = 0.0f;
  // Casa (2026-12-14): with the controls on screen (see PausaoCena) the text column ends before the buttons in
  // the middle, the cast passes below them, and the comment moves to the free side on the right.
  int comControles = cena && cena->barraY > 0.0f;
  float larg = PAUSAO_LARG, baseY = NV_TELA_H - PAUSAO_BASE;
  float comX = PAUSAO_X, comW = PAUSAO_LARG;
  int comLado = 0;
  if (comControles) {
    baseY = cena->barraY - 36.0f;
    if (cena->vaoCentro > 0.0f) {
      float livre = NV_TELA_W * 0.5f - cena->vaoCentro - 24.0f - PAUSAO_X;
      larg = livre < 360.0f ? 360.0f : livre > PAUSAO_LARG ? PAUSAO_LARG : livre;
      comLado = 1; comW = larg; comX = NV_TELA_W - PAUSAO_X - larg;
    }
  }

  if (a <= 0.004f) return;
  if (visivel && !comControles) ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, ponteiroFicha, NULL, 0, 0);
  // BY TITLE, and not only by index (#190): a block swap between pausao_atualizar and this drawing puts another title in the
  // same position.
  { int i = cat_indice_vivo(idxItem, idItem);
    if (i < 0) return;
    idxItem = i; }
  c = cat_item(idxItem);
  if (!c) return;

  // --- VEILS: the left gradient (.78 -> 0 at 80%) and the light one from below, via the dithered shader. The art stays alive
  // on the right.
  gfx_veu_css((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 2, 0.0f, 0.80f, 0.78f * a);
  if (!comControles) gfx_veu_css((GfxRect){ 0, NV_TELA_H - 300.0f, NV_TELA_W, 300.0f }, 0, 1.0f, 1.0f, 0.60f * a);

  // --- THE ISLAND'S PILL says "Pausado" (the time and "termina as" come from the player) ----
  { PlrIlhaPedido p;
    memset(&p, 0, sizeof p);
    p.icone = "pl_pause-f"; p.texto = i18n("Pausado");
    plrilha_pedir(&p); }

  // --- SHEET: measured first, anchored to the base -----------------------------------
  marca = artehero_logo_sessao(c);
  logo = marca ? tex_obter_larg_qualquer(marca, 420) : 0;
  if (logo) {
    float ar = tex_aspecto(marca);
    lw = 420.0f; lh = ar > 0.0f ? lw / ar : 120.0f;
    if (lh > 120.0f) { lh = 120.0f; lw = lh * ar; }
  } else lh = (float)txt_linha_corta(TXT_TITULO2, c->titulo, 255, 255, 255, 255, larg).h;
  alt = 18.0f + 18.0f + lh;                         // kicker + vao + logo
  if (epLinha[0]) {
    lEp = txt_linha_corta(TXT_G30B, epLinha, 243, 242, 239, 255, larg);
    temEp = 1;
    alt += 20.0f + (float)lEp.h;
  }
  if (c->meta[0]) { hMeta = 25.0f; alt += 12.0f + hMeta; }
  { int f, cru[EX_NFONTES];
    unsigned char querer[EX_NFONTES];
    float disp = larg;
    memset(cru, 0, sizeof cru);
    for (f = 0; f < EX_NFONTES; f++)
      querer[f] = epEp > 0 ? ajustes_nota_episodio(f) : ajustes_nota_titulo(f);
    if (!ajustes_pausa_notas()) {
      /* off in the Options: no row, no request */
    } else if (epEp > 0) {
      // EPISODE: only what EXISTS PER EPISODE (IMDb and TMDB, in the catalog). The series rating is not the episode's, and a
      // source with no rating does not appear.
      int k;
      for (k = 0; k < cat_n_episodios(idxItem); k++) {
        const CatEp *ep = cat_episodio(idxItem, k);
        if (ep && ep->temporada == epTemp && ep->episodio == epEp) {
          cru[EX_IMDB] = ep->notaImdb;      // x10, like the title's IMDb
          cru[EX_TMDB] = ep->nota * 10;     // a escala do site (79 = 7,9 -> 790)
          // Casa (2026-12-18): the episode's thumb, under the same key as its card on the title page (detail.c epPol).
          { char kp[40]; const int dp[2] = { ep->notaImdb, ep->nota };
            snprintf(kp, sizeof kp, "%.24s:%d:%d", c->imdb, epTemp, epEp);
            polegar = polegar_fixo(kp);
            if (!polegar) polegar = polegar_valor(kp, polegar_media_decimos(dp, 2), 1, SDL_GetTicks()); }
          break;
        }
      }
    } else {
      ExResumo r;
      if (idItem[0] && extras_resumo_obter(idItem, &r))
        for (f = 0; f < EX_NFONTES; f++) cru[f] = r.cru[f];
      if (!cru[EX_IMDB] && ajustes_mdblist_fonte(EX_IMDB) && c->imdb[0])
        cru[EX_IMDB] = imdbnota_obter(c->imdb, c->nota, !strcmp(c->tipo, "series"));
      // Casa (2026-12-18): the title's thumb, the same frozen value as the title page and the home hero.
      { ExResumo rp; int pronto = idItem[0] && extras_resumo_obter(idItem, &rp) && rp.pronto;
        polegar = polegar_fixo(c->imdb);
        if (!polegar) polegar = polegar_valor(c->imdb, polegar_media(cru), pronto, SDL_GetTicks());
        polEspera = !polegar && polegar_espera(c->imdb, pronto, SDL_GetTicks()); }
    }
    // Casa (2026-12-18): the green thumb opens the row (owner: only the thumb by default, everywhere); the sources
    // turned on in Settings share what is left of the width.
    // A fixed slot (the width of "100%") whenever the row may have a thumb, so neither the row nor the sheet above it
    // moves when the average lands (owner's rule: nothing jumps).
    wPol = ajustes_pausa_notas() && (polegar > 0 || polEspera) ? notasui_polegar(0.0f, 0.0f, 100, 0.0f) : 0.0f;
    if (wPol > 0.0f) disp -= wPol + PAUSAO_NOTAS_VAO;
    notasui_modo_icone(1);
    // The layout fits with a 24 gap; with 40 it may not: it squeezes the space until it fits (one rating drops), instead of
    // joining the ones that remain.
    do {
      notasui_planejar(&notas, cru, disp, 0.0f, querer);
      disp -= 16.0f;
    } while (notas.n > 0 && notasui_plano_largura(&notas, PAUSAO_NOTAS_VAO) > larg - (wPol > 0.0f ? wPol + PAUSAO_NOTAS_VAO : 0.0f));
    notasui_modo_icone(0);
    if (notas.n > 0 || wPol > 0.0f) alt += 14.0f + PAUSAO_NOTAS_H; }
  sin = epSinopse[0] ? epSinopse : c->sinopse;
  if (sin[0]) {
    hSin = sinopse_bloco_corta(TXT_DET_META2, sin, 0, 0, 0, -1.0f, 0.0f,
                           larg, PAUSAO_LD_SIN, 0.0f, PAUSAO_SIN_LINHAS);
    alt += 16.0f + hSin;
  }
  temCast = c->nElenco > 0 && ajustes_pausa_elenco();
  nCom = comProntos && ajustes_social() ? pausacom_n() : 0;
  if (comLado && comW < 500.0f) nCom = 0;   // too narrow for the card
  if (cena && cena->semComentario) nCom = 0;   // Casa (2026-12-16): the cast panel covers that corner
  if (nCom > 0 && !comLado) alt += 16.0f + PAUSAO_COM_H;
  // Casa (2026-12-15): the estimate uses the same card height as the bottom anchor of the cast row (photo, name,
  // two role lines), otherwise a short estimate pushed the cast up onto the synopsis or the comments.
  if (temCast) alt += 28.0f + 18.0f + 14.0f + (PAUSAO_FOTO + 10.0f + 26.0f + 24.0f + 30.0f);
  // Interface or large-text scale shrinks the virtual screen (escala.h): the sheet REFLOWS instead of leaving through the top:
  // first the comment drops, then the cast.
  { float teto = baseY - 24.0f;
    if (alt > teto && nCom > 0 && !comLado) { alt -= 16.0f + PAUSAO_COM_H; nCom = 0; }
    if (alt > teto && temCast) { alt -= 28.0f + 18.0f + 14.0f + (PAUSAO_FOTO + 10.0f + 26.0f + 24.0f + 30.0f); temCast = 0; } }

  // Sobe 24px entrando. E o unico movimento do painel.
  sobe = (1.0f - a) * 24.0f;
  y = baseY - alt + sobe;

  plrui_kicker("Você está assistindo", PAUSAO_X, y, 243, 242, 239, a * 0.62f);
  y += 18.0f + 18.0f;
  if (logo) {
    gfx_rect((GfxRect){ PAUSAO_X, y, lw, lh }, logo,
             tex_marca_escura(marca) ? GFX_MARCA : GFX_TEXTO, 0, 0, 0, 0, .95f, .95f, .97f, a);
  } else txt_desenhar_alpha(txt_linha_corta(TXT_TITULO2, c->titulo, 255, 255, 255, 255, larg), PAUSAO_X, y, a);
  y += lh;
  if (temEp) { y += 20.0f; txt_desenhar_alpha(lEp, PAUSAO_X, y, a); y += lEp.h; }
  if (hMeta > 0.0f) { y += 12.0f; metaPontos(c->meta, PAUSAO_X, y, larg, a); y += hMeta; }
  if (notas.n > 0 || wPol > 0.0f) {
    float xn = PAUSAO_X;
    y += 14.0f;
    if (wPol > 0.0f) { notasui_polegar(xn, y + PAUSAO_NOTAS_H * 0.5f, polegar, a);   // Casa (2026-12-18), 0 draws nothing
                       xn += wPol + PAUSAO_NOTAS_VAO; }
    notasui_modo_icone(1);
    if (notas.n > 0) notasui_desenhar_linha_vao(&notas, xn, y + PAUSAO_NOTAS_H * 0.5f, PAUSAO_NOTAS_VAO, a);
    notasui_modo_icone(0);
    y += PAUSAO_NOTAS_H;
  }
  if (hSin > 0.0f) {
    y += 16.0f;
    sinopse_bloco_corta(TXT_DET_META2, sin, 243, 242, 239, PAUSAO_X, y, larg,
                    PAUSAO_LD_SIN, a * 0.78f, PAUSAO_SIN_LINHAS);
    y += hSin;
  }

  // TRAKT COMMENT: one at a time; the card has a fixed height (two lines) so the panel does not jump at each change. With no
  // comments, nothing is reserved. Drawing from the issue's mockup: Trakt disc on the left, quotes, the text and, below it,
  // "- autor", the yellow star of the ratings and the rotation dots.
  if (nCom > 0) {
    Uint32 t = agora - comT0;
    int k = (int)((t / PAUSAO_COM_MS) % (Uint32)nCom);
    float fase = (float)(t % PAUSAO_COM_MS), af = 1.0f;
    PcComentario cm;
    if (nCom > 1 && fase < PAUSAO_COM_FADE) af = fase / PAUSAO_COM_FADE;
    else if (nCom > 1 && fase > (float)PAUSAO_COM_MS - PAUSAO_COM_FADE) af = ((float)PAUSAO_COM_MS - fase) / PAUSAO_COM_FADE;
    float yVolta = y;
    // Casa (2026-12-16): the owner found the card "badly placed": floating at mid height, against the +10 icon.
    // It now sits bottom-right, its lower edge on the same line where the synopsis ends, above the bar.
    if (comLado) y = baseY + sobe - PAUSAO_COM_H;
    else y += 16.0f;
    plrui_cartao((GfxRect){ comX, y, comW, PAUSAO_COM_H }, 20.0f, a);
    if (pausacom_obter(k, &cm)) {
      char rodape[64], autor[96];
      float px = comX + PAUSAO_COM_PAD, larg = comW - 2.0f * PAUSAO_COM_PAD;
      float disco = 44.0f, x0 = px + disco + 20.0f, tx = x0 + 28.0f, tw = larg - (tx - px) - 36.0f;
      float ca = a * af;
      notasui_modo_icone(1);
      notasui_marca(EX_TRAKT, px, y + PAUSAO_COM_H * 0.5f, disco, ca);   // o logotipo do Trakt
      notasui_modo_icone(0);
      { TxtLinha lq = txt_linha(TXT_TITULO3, "\xE2\x80\x9C", 132, 138, 150, 255);
        txt_desenhar_alpha(lq, x0, y + PAUSAO_COM_PAD - 2.0f, ca * 0.9f); }
      { TxtLinha lq = txt_linha(TXT_TITULO3, "\xE2\x80\x9D", 132, 138, 150, 255);
        txt_desenhar_alpha(lq, px + larg - (float)lq.w, y + PAUSAO_COM_PAD + 26.0f, ca * 0.9f); }
      agendaui_sinopse(TXT_DET_META2, cm.texto, tx, y + PAUSAO_COM_PAD, tw, 30.0f,
                       PAUSAO_COM_LINHAS, 215, 219, 228, ca * 0.95f);
      snprintf(autor, sizeof autor, "\xE2\x80\x94 %s", cm.autor);
      if (cm.nota > 0) snprintf(rodape, sizeof rodape, i18n("%d/10   %d curtidas"), cm.nota, cm.curtidas);
      else snprintf(rodape, sizeof rodape, i18n("%d curtidas"), cm.curtidas);
      { TxtLinha la = txt_linha_corta(TXT_CAPTION2, autor, 190, 195, 205, 255, 300.0f);
        TxtLinha lr = txt_linha(TXT_CAPTION2, rodape, 150, 156, 168, 255);
        float yr = y + PAUSAO_COM_H - PAUSAO_COM_PAD - (float)lr.h, fx = x0, dotsW = 0.0f;
        txt_desenhar_alpha(la, fx, yr, ca * 0.95f);
        fx += (float)la.w + 18.0f;
        if (cm.nota > 0) {
          gfx_icone((GfxRect){ fx, yr + ((float)lr.h - 18.0f) * 0.5f, 18.0f, 18.0f }, "aj_star", 0.96f, 0.77f, 0.09f, ca);
          fx += 24.0f;
        }
        txt_desenhar_alpha(lr, fx, yr, ca * 0.9f);
        if (nCom > 1) dotsW = (float)nCom * 14.0f;
        // Comment language when it differs from the interface's: the text belongs to a person and is not translated, but it says
        // why it is in another language.
        if (cm.lingua[0] && !coment_mesmo_idioma(cm.lingua, idioma_iso(ajustes_idioma()))) {
          char tag[8]; size_t q;
          for (q = 0; q < sizeof tag - 1 && cm.lingua[q]; q++)
            tag[q] = (char)((cm.lingua[q] >= 'a' && cm.lingua[q] <= 'z') ? cm.lingua[q] - 32 : cm.lingua[q]);
          tag[q] = 0;
          { TxtLinha lt = txt_linha(TXT_CAPTION2, tag, 132, 138, 150, 255);
            txt_desenhar_alpha(lt, px + larg - dotsW - (float)lt.w - (dotsW > 0.0f ? 8.0f : 0.0f), yr, ca * 0.9f); }
        }
        for (i = 0; nCom > 1 && i < nCom; i++)
          gfx_cor((GfxRect){ px + larg - (float)(nCom - i) * 14.0f + 6.0f, yr + ((float)lr.h - 8.0f) * 0.5f, 8.0f, 8.0f },
                  0.5f, .95f, .95f, .97f, a * (i == k ? 0.9f : 0.3f)); }
    }
    y = comLado ? yVolta : y + PAUSAO_COM_H;
  }

  // CAST: the round avatar of the title page (GFX_AVATAR), name and role centred. With no photo, the initial over #222: never
  // a broken image.
  if (temCast) {
    float x = PAUSAO_X;
    // Casa (2026-12-15): the owner saw the second role line ("Kate Wyler", "Grace Penn") lying on the progress
    // bar: the estimate of the blocks above can fall short. The cast row is now also anchored from the bottom,
    // so its lowest line (photo, name, two role lines of 24 + one line height) always ends above baseY.
    { float cartaReal = PAUSAO_FOTO + 10.0f + 26.0f + 24.0f + 30.0f;
      y = fminf(y + 28.0f, baseY + sobe - 18.0f - 14.0f - cartaReal); }
    plrui_kicker("Elenco", PAUSAO_X, y, 243, 242, 239, a * 0.45f);
    y += 18.0f + 14.0f;
    for (i = 0; i < c->nElenco && i < PAUSAO_ELENCO_MAX; i++) {
      const char *nome = c->elenco[i].nome, *foto = c->elenco[i].foto;
      float cw = PAUSAO_FOTO + PAUSAO_FOTO_VAO - 6.0f;
      GfxRect av = { x + (PAUSAO_FOTO + PAUSAO_FOTO_VAO - 6.0f - PAUSAO_FOTO) * 0.5f, y, PAUSAO_FOTO, PAUSAO_FOTO };
      GLuint tf;
      float ai = a;
      if (!nome[0]) continue;
      if (x + cw > NV_TELA_W - PAUSAO_X) break;   // one row only
      tf = foto[0] ? tex_obter_larg(foto, PAUSAO_FOTO) : 0;
      // Casa (11/12/2026): faces enter one after the other (90 ms apart) with a thin light ring, so the cast reads as
      // a row of circles and not as a list. Reduced motion: all at once.
      { float t = ajustes_animacoes_reduzidas() ? 1.0f : ((float)(agora - comT0) - 250.0f - (float)i * 90.0f) / 320.0f;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        t = t * t * (3.0f - 2.0f * t);
        ai = a * t; av.y += (1.0f - t) * 14.0f; }
      gfx_cor((GfxRect){ av.x - 3.0f, av.y - 3.0f, av.w + 6.0f, av.h + 6.0f }, 0.5f, 1, 1, 1, ai * 0.55f);
      if (tf) {
        gfx_tex_aspect_atual = tex_aspecto(foto);
        gfx_rect(av, tf, GFX_AVATAR, 0, 0, 0, 0.0f, 0, 0, 0, ai);
        gfx_tex_aspect_atual = 0.0f;
      } else {
        char ini[5] = {0};
        gfx_cor(av, 0.5f, 0.133f, 0.133f, 0.133f, ai);
        for (int q = 0; q < 4 && nome[q] && (unsigned char)nome[q] >= 0x20; q++) {
          ini[q] = nome[q];
          if ((nome[q] & 0xC0) != 0x80) { if (q) { ini[q] = 0; break; } }
        }
        { TxtLinha li = txt_linha(TXT_TITULO3, ini, 210, 212, 220, 255);
          txt_desenhar_alpha(li, av.x + (av.w - li.w) * 0.5f, av.y + (av.h - li.h) * 0.5f, ai * 0.9f); }
      }
      { TxtLinha ln = txt_linha_corta(TXT_G19M, nome, 240, 240, 240, 255, cw);
        txt_desenhar_alpha(ln, x + (cw - (float)ln.w) * 0.5f, y + PAUSAO_FOTO + 10.0f, ai); }
      if (c->elenco[i].papel[0]) {
        // Casa (2026-12-13): long roles were cut to "Ambassador Kat..."; a second line has room.
        pausaoPapel(c->elenco[i].papel, x, y + PAUSAO_FOTO + 10.0f + 26.0f, cw, ai * 0.95f);
      }
      x += PAUSAO_FOTO + PAUSAO_FOTO_VAO;
    }
  }

  // --- BAR: the SAME as the OSD, with the time above it on the right -----------------
  if (cena && !comControles && cena->dur > 0.0f) {
    char t1[24], t2[32], d[24];
    plrui_tempo(t1, sizeof t1, cena->pos);
    plrui_tempo(d, sizeof d, cena->dur);
    snprintf(t2, sizeof t2, "/ %s", d);
    plrui_barra(PAUSAO_X, PAUSAO_BARRA_Y, NV_TELA_W - 2.0f * PAUSAO_X, cena->pos / cena->dur, 0.0f, 0, NULL, 0, a);
    { TxtLinha l2 = txt_linha(TXT_ILHA_NOME, t2, 243, 242, 239, 128);
      // Casa (2026-12-14): drawn like the OSD, or the time would step aside on pause.
      float w1 = plrui_tempo_fixo(TXT_ILHA_NOME, t1, 0, 0, 243, 242, 239, 0.0f);
      float xr = NV_TELA_W - PAUSAO_X - l2.w;
      float timeY = telefoneui_ativo() ? PAUSAO_BARRA_Y - 52.0f : 938.0f;
      txt_desenhar_alpha(l2, xr, timeY, a);
      plrui_tempo_fixo(TXT_ILHA_NOME, t1, xr - 8.0f - w1, timeY, 243, 242, 239, a * 0.92f); }
  }
}
