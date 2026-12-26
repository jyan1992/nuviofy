#include "continuar.h"
#include "ajustes.h"
#include "idioma.h"
#include "layout.h"
#include "recomenda.h"
#include "badges.h"
#include "gfx.h"
#include "logotitulo.h"
#include "tex_cache.h"
#include "text.h"
#include "anim.h"
#include "revela.h"
#include "proximo.h"
#include "trakt.h"
#include "simkl.h"
#include "floppy.h"   // Casa (2026-12-12): floppy_e_a_seguir
#include "cwordem.h"
#include "descoberta.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

// The episode list of the finished card. The catalogue only receives episodes
// when the title is OPEN (app.c), so the Continue card, a copy without a
// list, stayed on the episode that had ended forever. Only the FINISHED card asks
// (there is usually only one), and at most once every 30 s per title: without a meta the
// answer comes back empty, and asking every frame would only fight the thread with
// the detail.
//
// ONE CLOCK PER TITLE. There was only one ("last"): with TWO finished cards in the row
// they took turns on the "last", the 30 s limit never applied and both asked again at every
// answer: 47 requests in ~7 min in log 25007 (webOS 1.7.4, tt39304754 and tt33044444 alternating).
#define CW_PEDIDOS 8
static void pedirEpisodios(int idx, const char *imdb) {
  static struct { char imdb[64]; time_t quando; } ped[CW_PEDIDOS];
  time_t agora = time(NULL);
  int i, vaga = 0;
  desc_episodios_pendente();
  if (desc_episodios_carregando(idx)) return;
  for (i = 0; i < CW_PEDIDOS; i++) {
    if (!strcmp(ped[i].imdb, imdb)) {
      if (agora - ped[i].quando < 30) return;
      vaga = i;
      break;
    }
    if (ped[i].quando < ped[vaga].quando) vaga = i;   // o mais antigo cede a vaga
  }
  snprintf(ped[vaga].imdb, sizeof ped[vaga].imdb, "%s", imdb);
  ped[vaga].quando = agora;
  printf("[cw] %s terminado sem lista de episodios: pedindo para achar o proximo\n", imdb);
  desc_episodios(idx, 0);
}

// What a card of the row announces. Episode already finished (Watched percentage setting): the card
// starts to announce the NEXT one (prox_seguinte, proximo.h). The decision only changes what the card
// WRITES: no new row, no extra poster to decode.
//
// The copy WITH episodes, when there is one (cat_indice_titulo): the card's copy usually has no list, and
// the one from the detail opened earlier does.
const CatItem *continuar_efetivo(const CatItem *ci, CatItem *copia) {
  ProxSugestao prox;
  int idx;
  // Casa (2026-12-18): the two catalogue scans only for a finished episode of a series. They ran for every
  // card on every frame (films and cards in progress too), a linear walk of the whole catalogue each time.
  if (strcmp(ci->tipo, "series") || ci->temporada <= 0 || ci->episodio <= 0 ||
      ci->progresso < ajustes_cw_concluido()) return ci;
  idx = cat_indice_titulo(ci->imdb, cat_indice_por_imdb(ci->imdb));
  if (idx >= 0) {
    if (cat_n_episodios(idx) <= 0) pedirEpisodios(idx, ci->imdb);
    else if (prox_seguinte(ci, cat_episodio(idx, 0), cat_n_episodios(idx),
                           ajustes_cw_concluido(),
                           (long long)time(NULL) * 1000LL, &prox)) {
      *copia = *ci;
      copia->temporada = prox.temporada;
      copia->episodio  = prox.episodio;
      snprintf(copia->nomeEpisodio, sizeof copia->nomeEpisodio, "%s", prox.nome);
      // The "N min left" badge belongs to the duration of the PREVIOUS episode and the bar
      // is its progress; neither describes an episode that has not started.
      copia->restanteMin = 0;
      copia->progresso = 0;
      return copia;
    }
  }
  return ci;
}

// Casa (2026-12-18): the next episode is still being worked out. A finished episode whose series has no episode
// list yet is announced as itself ("Resume S1E5") until the list arrives and continuar_efetivo turns it into
// "Watch S1E6": on the Mi Box that swap was visible under the focused card. While the list is loading, or for
// the first CW_PENDENTE_S seconds after the card is first seen without one, callers keep the label empty.
// After that the finished episode is shown as it is, so a list that never comes cannot leave a blank forever.
#define CW_PENDENTE_S 5
#define CW_PENDENTE_MAX_S 15
int continuar_pendente(const CatItem *ci) {
  static struct { char imdb[64]; time_t desde; } vis[CW_PEDIDOS];
  static int prox;
  int idx, i;
  time_t agora;
  if (!ci || strcmp(ci->tipo, "series") || ci->temporada <= 0 || ci->episodio <= 0 ||
      ci->progresso < ajustes_cw_concluido() || !ci->imdb[0]) return 0;
  idx = cat_indice_titulo(ci->imdb, cat_indice_por_imdb(ci->imdb));
  if (idx < 0 || cat_n_episodios(idx) > 0) return 0;
  // The clock starts at the first ask (not when loading ends), and an expired wait stays expired even when
  // pedirEpisodios asks again every 30 s for a series whose list never comes (else the line would blink).
  agora = time(NULL);
  for (i = 0; i < CW_PEDIDOS; i++)
    if (!strcmp(vis[i].imdb, ci->imdb)) {
      time_t d = agora - vis[i].desde;
      if (d < 0) { vis[i].desde = agora; d = 0; }   // the clock jumped back (NTP after boot)
      // A list still on its way gets a little longer (slow network), never past CW_PENDENTE_MAX_S.
      return d < CW_PENDENTE_S || (d < CW_PENDENTE_MAX_S && desc_episodios_carregando(idx));
    }
  snprintf(vis[prox].imdb, sizeof vis[prox].imdb, "%s", ci->imdb);
  vis[prox].desde = agora;
  prox = (prox + 1) % CW_PEDIDOS;
  return 1;
}

// Casa (2026-12-14): an episode that came out after the last one watched. montarContinuar brings those
// series back with the instant of the premiere, so the two dates being the same IS the sign. Only for a
// month: after that it is just the next episode.
// Casa (2026-12-15): the window is now CWO_NOVIDADE_DIAS (7) and not a month, the same one that puts the
// card at the top of the row (cwo_novidade): a badge on a card that no longer leads the row said "new" about
// an episode out for weeks.
int continuar_novidade(const CatItem *ci) {
  long long agora = (long long)time(NULL) * 1000LL;
  if (!ci || ci->progresso > 0 || ci->episodio <= 0 || strcmp(ci->tipo, "series")) return 0;
  if (!cwo_novidade(cwo_estreia(ci->imdb), ci->retomadoMs, agora)) return 0;
  return ci->episodio == 1 && ci->temporada > 1 ? 2 : 1;
}

void continuar_desenhar(const CatItem *ci, GfxRect r, float raio) {
  CatItem copia;
  if (!ci) return;
  ci = continuar_efetivo(ci, &copia);

  // Casa (2026-12-18): Opera, as Debrid Stream's row: the card is the title's own poster (or, opened, the episode's
  // still with the home's logo on it), so nothing is written on it. Only the progress, as a glass strip along the
  // foot, and a "New episode" / "New season" badge at the top. The rest (resume line, plot) goes under the
  // focused card (home.c, operaCw). Fixed sizes: the strip and the badge do not grow with the opening card.
  if (ajustes_home_opera()) {
    int novo = continuar_novidade(ci);
    if (novo) {
      const char *selo = i18n(novo == 2 ? "Nova temporada" : "Novo episódio");
      if (badge_largura(selo) <= r.w - 24.0f)
        badge_desenhar(r.x + 12.0f, r.y + 12.0f, selo, BADGE_REALCE_CHEIO, 1.0f);
    }
    if (ci->progresso > 0) {
      float prog = revela_progresso(ci->imdb, ci->temporada, ci->episodio,
                                    (float)ci->progresso, SDL_GetTicks());
      // Dark glass capsule 14 px tall, 8 px in from the card's edges, with the white fill 4 px inside it.
      GfxRect vidro = { r.x + 8.0f, r.y + r.h - 8.0f - 14.0f, r.w - 16.0f, 14.0f };
      float in = 4.0f, cheio = (vidro.w - in * 2) * anim_clamp(prog / 100.f, 0, 1);
      if (vidro.w > 40.0f) {
        gfx_cor(vidro, .5f, .05f, .055f, .065f, .62f);
        gfx_cor((GfxRect){vidro.x + in, vidro.y + in, vidro.w - in * 2, vidro.h - in * 2}, .5f, 1, 1, 1, .18f);
        if (cheio < vidro.h - in * 2) cheio = vidro.h - in * 2;
        gfx_cor((GfxRect){vidro.x + in, vidro.y + in, cheio, vidro.h - in * 2}, .5f, .97f, .97f, .98f, .96f);
      }
    }
    return;
  }

  {
  float esc = r.w / NV_DESTAQUE_W;
  float pad = NV_CW_PAD * esc, largura = r.w - pad * 2;
  // Veil only at the bottom (gfx.h, gfx_veu_base): the name and the episode stay below;
  // the badge at the top has its own background.
  //
  // THE RADIUS IS THE ART'S (#144). It was a fixed NV_RAIO_CARD (~13 px on this card),
  // while the art uses the radius from Settings: with a larger radius the corners of the veil
  // went past the curve of the art and showed as dark, "cut" corners at the bottom of the card.
  gfx_veu_base(r, raio, NV_CW_VEU_F, NV_CW_VEU_A);

  // Casa (2026-12-13): the Nuviofy card shows the LOGO of the title instead of its name in the
  // interface font (owner's request), a line with the season/episode capsule under it and the red
  // bar on a light track. The logo lives in a fixed box, anchored at the bottom left, so nothing
  // moves when the file arrives; the written name stands in the same place when there is no logo.
  if (ajustes_home_nuviofy()) {
    char linha[256];
    float barH = 5.0f * esc, barY = r.y + r.h - 14.0f * esc - barH;
    float prog = revela_progresso(ci->imdb, ci->temporada, ci->episodio,
                                  (float)ci->progresso, SDL_GetTicks());
    float base = barY - 11.0f * esc, chipH = 32.0f * esc;
    float livreL = largura;
    // Time left, at the right end of the line above the bar. Same place on films and series.
    if (ci->restanteMin > 0 && ci->progresso > 0) {
      int h = ci->restanteMin / 60, min = ci->restanteMin % 60;
      if (h) snprintf(linha, sizeof linha, i18n("%dh %dmin"), h, min);
      else snprintf(linha, sizeof linha, i18n("%d min"), min);
      TxtLinha t = txt_linha(TXT_ILHA_SEG, linha, 214, 217, 224, 255);
      txt_desenhar_alpha(t, r.x + r.w - pad - t.w, base - (chipH + t.h) * .5f, 1);
      livreL -= t.w + 14.0f * esc;
    }
    // A film has no capsule: its written name shares this line with the time left.
    float nomeL = livreL;
    // Season and episode as one small capsule: the season on dark glass and the episode, which
    // is what changes every evening, on the white half. The episode name follows when known.
    if (!strcmp(ci->tipo, "series") && ci->temporada > 0 && ci->episodio > 0) {
      float x = r.x + pad, y = base - chipH, folga = 11.0f * esc, aro = 3.0f * esc;
      TxtLinha s, e;
      snprintf(linha, sizeof linha, "S%d", ci->temporada);
      s = txt_linha(TXT_ILHA_SEG, linha, 240, 241, 245, 255);
      snprintf(linha, sizeof linha, "E%d", ci->episodio);
      e = txt_linha(TXT_ILHA_SEG, linha, 16, 17, 21, 255);
      float sw = folga + s.w + folga * .7f, ew = e.w + folga * 1.6f;
      gfx_cor((GfxRect){x, y, sw + ew + aro, chipH}, .5f, .07f, .075f, .09f, .78f);
      gfx_cor((GfxRect){x + sw, y + aro, ew, chipH - aro * 2}, .5f, .96f, .965f, .98f, 1.0f);
      txt_desenhar_alpha(s, x + folga, y + (chipH - s.h) * .5f, 1);
      txt_desenhar_alpha(e, x + sw + (ew - e.w) * .5f, y + (chipH - e.h) * .5f, 1);
      livreL -= sw + ew + aro + 12.0f * esc;
      if (ci->nomeEpisodio[0] && livreL > 60.0f * esc) {
        TxtLinha m = txt_linha_corta(TXT_CW_META, ci->nomeEpisodio, 230, 232, 238, 255, livreL);
        txt_desenhar_alpha(m, x + sw + ew + aro + 12.0f * esc, y + (chipH - m.h) * .5f, 1);
      }
      base = y - 10.0f * esc;
      nomeL = largura;
    }
    {
      float maxW = NV_CW_LOGO_W * esc, maxH = NV_CW_LOGO_H * esc;
      const char *u = logotitulo_url(ci, maxW);
      GLuint tex = u ? tex_obter_logo_larg_qualquer(u, maxW) : 0;
      float asp = tex ? tex_aspecto(u) : 0.0f;
      if (asp > 0.01f) {
        float w = maxW, h = w / asp;
        if (h > maxH) { h = maxH; w = h * asp; }
        gfx_tex_aspect_atual = 0.0f;
        gfx_rect((GfxRect){r.x + pad, base - h, w, h}, tex,
                 tex_marca_escura(u) ? GFX_MARCA : GFX_TEXTO, 0, 0, 0, 0.0f, 1, 1, 1, 1);
      } else {
        TxtLinha t = txt_linha_corta(TXT_CW_TITULO, ci->titulo, 247, 248, 250, 255, nomeL);
        txt_desenhar_alpha(t, r.x + pad, base - t.h, 1);
      }
    }
    if (ci->progresso > 0) {
      float cheio = largura * anim_clamp(prog / 100.f, 0, 1);
      if (cheio < barH) cheio = barH;
      gfx_cor((GfxRect){r.x + pad, barY, largura, barH}, .5f, 1.0f, 1.0f, 1.0f, .30f);
      gfx_cor((GfxRect){r.x + pad, barY, cheio, barH}, .5f, 0xE5 / 255.0f, 0x09 / 255.0f, 0x14 / 255.0f, 1.0f);
    }
    return;
  }

  // A compact rectangle, not a pill. Never invent a premiere status.
  if (ci->restanteMin > 0 || (ci->progresso == 0 && (trakt_e_a_seguir(ci->imdb) || simkl_e_a_seguir(ci->imdb) || floppy_e_a_seguir(ci->imdb) || cwo_conta_a_seguir(ci->imdb)))) {
    char selo[48];
    int h = ci->restanteMin / 60, m = ci->restanteMin % 60;
    // "A SEGUIR" and not "53min Restantes": progress item 0 is the next
    // episode of a series whose last one ended (issue #66), nobody has started
    // watching it, so "remaining" would be a lie.
    // The "a seguir" that IS NOT YET ON AIR (issue #127) says when it premieres:
    // "A seguir" there promised an episode that cannot be played. Whether it is
    // in the future is the single decision of the assembly (cwo_e_futuro), the same one that puts it in
    // "Proximos episodios".
    char quando[32];
    if (ci->progresso == 0 && cwo_e_futuro(ci->imdb) &&
        cwo_data_curta(cwo_estreia(ci->imdb), (long long)time(NULL) * 1000LL,
                       ajustes_idioma(), 0, quando, sizeof quando))
      snprintf(selo, sizeof selo, i18n("Estreia %s"), quando);
    else if (ci->progresso == 0 && (trakt_e_a_seguir(ci->imdb) || simkl_e_a_seguir(ci->imdb) || floppy_e_a_seguir(ci->imdb) || cwo_conta_a_seguir(ci->imdb)))
      snprintf(selo, sizeof selo, "%s", i18n("A seguir"));
    else if (h && m) snprintf(selo, sizeof selo, i18n("%dh %dmin Restantes"), h, m);
    else if (h) snprintf(selo, sizeof selo, i18n("%dh Restantes"), h);
    else snprintf(selo, sizeof selo, i18n("%dmin Restantes"), m);
    float bw = badge_largura(selo);
    if (bw <= largura)
      badge_desenhar(r.x + r.w - pad - bw, r.y + pad, selo,
                     BADGE_NEUTRO, 1.0f);
  }

  // The IMDb mark, in the BOTTOM RIGHT CORNER (issue #87): the card already had the
  // rating in the CatItem; whoever did not read it was the decoration of Trakt, and the row is the
  // only place on the home where it did not appear. The drawing is the same mark as the
  // Saved tab (rec_selo_imdb), at the bottom of the title line and with the same
  // side `pad` as the "remaining" badge. Its width is measured BEFORE the
  // text and comes out of the track of the lines, which get shorter instead of passing underneath.
  float seloLarg = 0.0f;
  if (ci->nota > 0 && ajustes_notas_home())
    seloLarg = badge_imdb_largura(ci->nota);
  // When the mark exists, the text lines lose seloLarg + a margin of
  // 16*esc: the price is already out of the width, because rec_selo_imdb anchors on the
  // left and only returns the measure after drawing.
  float livre = largura - (seloLarg > 0 ? seloLarg + 16.0f * esc : 0.0f);
  if (livre < 40.0f) livre = 40.0f;   // text always gets a minimum track width

  float base = r.y + r.h - 30*esc;
  int serie = !strcmp(ci->tipo, "series") && ci->temporada > 0 && ci->episodio > 0;
  if (serie && ci->nomeEpisodio[0]) {
    TxtLinha ep = txt_linha_corta(TXT_CW_META, ci->nomeEpisodio, 230, 232, 238, 255, livre);
    base -= ep.h;
    txt_desenhar_alpha(ep, r.x + pad, base, 1);
    base -= 4*esc;
  }
  if (seloLarg > 0)
    badge_imdb(r.x + r.w - pad - seloLarg, base - BADGE_H, ci->nota, 0, 1.0f);
  TxtLinha titulo = txt_linha_corta(TXT_CW_TITULO, ci->titulo, 247, 248, 250, 255, livre);
  base -= titulo.h;
  txt_desenhar_alpha(titulo, r.x + pad, base, 1);
  if (serie) {
    // No "T1:E2" code: whoever sees the card does not know what T and E mean.
    // They are two ready keys of the table ("Temporada %d", "Episodio %d")
    // composed here; in English it comes out as "Season 1 · Episode 2".
    char tmpT[24], tmpE[24], te[64];
    snprintf(tmpT, sizeof tmpT, i18n("Temporada %d"), ci->temporada);
    snprintf(tmpE, sizeof tmpE, i18n("Episódio %d"), ci->episodio);
    snprintf(te, sizeof te, "%s · %s", tmpT, tmpE);
    TxtLinha ep = txt_linha(TXT_CW_META, te, 230, 232, 238, 255);
    txt_desenhar_alpha(ep, r.x + pad, base - ep.h - 4*esc, 1);
  }

  // Thin line, set in from the frame. The empty part does not become a grey strip.
  // The MOVING bar is the value it showed until the new one (revela.h): on the return from
  // the player the card grows up to where the person stopped, instead of jumping.
  // Zero is also recorded: the "up next" that starts to be watched grows from nothing
  // to the new value.
  float prog = revela_progresso(ci->imdb, ci->temporada, ci->episodio,
                                (float)ci->progresso, SDL_GetTicks());
  if (ci->progresso > 0) {
    float h = NV_CW_BAR_H * esc;
    float preenchido = largura * anim_clamp(prog / 100.f, 0, 1);
    if (preenchido < h) preenchido = h;
    GfxRect barra = {r.x + pad, r.y + r.h - NV_CW_BAR_BOTTOM*esc - h, preenchido, h};
    gfx_cor(barra, .5f, .96f, .965f, .98f, .98f);
  }
  }
}
