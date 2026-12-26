#include "posplay.h"
#include "intro.h"
#include "proximo.h"
#include "fontecache.h"
#include "proximopreparo.h"
#include "jfid.h"
#include "idioma.h"
#include "catalogo.h"
#include "extras.h"
#include "posterprov.h"
#include "gfx.h"
#include "text.h"
#include "sinopse.h"
#include "tex_cache.h"
#include "layout.h"
#include "anim.h"
#include "ajustes.h"
#include "vistoep.h"
#include "detail.h"
#include "descoberta.h"
#include "video.h"
#include "vistoep.h"
#include "player.h"
#include "plrui.h"
#include "plrilha.h"
#include "velocidade.h"
#define NV_ESCALA_TELA   // the whole file measures by the virtual screen (escala.h)
#include "escala.h"
#include "ponteiro.h"
#include "rolagemtoque.h"
#include "telefoneui.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <time.h>

// Configurable countdown, 5 s factory default, off by default (#256). The web opens the movie panel
// at 90%; here, since 2.0.3, with no marker, it is a FIXED time before the end (intro_fim_estimado_filme,
// intro.h).
// #470: the countdown starts when the card rises, still during the credits.
// The guards of #115 ("More like this shows up too early, at the start of the
// movie"). See posplay_regra_filme.
#define PP_FILME_METADE   0.5     // never before the halfway point of the runtime
#define PP_DUR_ESTAVEL_S  8.0     // duracao parada ha tanto tempo, no minimo
// The file's "real end" for the post-credits scene: the pipeline stops a fraction of a second short of
// the duration (video_pos does not reach it exactly), so an exact >= would never open the card again.
#define PP_FIM_TOL_S      1.5

// Posters of the related titles, at the size of the "Ver tudo" grid.
#define PP_CARD_W  212.0f
#define PP_CARD_H  318.0f
#define PP_GAP      24.0f
#define PP_MAX       8    // how many posters fit on the 1728 island (182 + 30)
#define PP_PAD      32.0f
#define PP_ROTULO_H 44.0f
// Next-episode card, in the mold of the one in episodios.c (thumb 184x130), enlarged for the distance of
// someone lying on the sofa.
#define PP_EP_W     980.0f
#define PP_EP_H     260.0f
#define PP_EP_PAD    18.0f
#define PP_EP_THUMB_W 320.0f
#define PP_EP_RAIO    24.0f
// PASSO entre linhas, nao vao: txt_bloco poe a linha i em y + i*leading.
#define PP_LD_SIN     28.0f

static int    visivel, serie, idx = -1, foco;
#ifdef NV_TOUCH_UI
static ToqueRolagem toquePP;
static float scrollPP;
static int toquePPRolar(const PonteiroRolagem *e) {
  return visivel && !serie && telefoneui_ativo() ? toquerol_evento(&toquePP, e) : 0;
}
#endif
// The title of `idx` (#190). The catalog is rebuilt with the player open and the same position now belongs
// to another title: without the id, the card "A seguir" showed the episode of another series. See fixarTitulo.
static char   idTitulo[64];
// STABLE DURATION. The player passes whatever it has: the duration from the metadata, the 114 min reserve,
// and, as soon as the pipeline answers, its own. At the very first instant the pipeline can report a small,
// provisional duration (the file still arriving: hypothesis behind the 10/09 fix, not measured here).
// With a 30 s duration, half of it and the end of the movie arrive at 15 s, and the series' 2 min rule
// applies right away. Deciding only after the duration has stayed STILL for PP_DUR_ESTAVEL_S takes that
// instant out of play without delaying the real end.
static double durVista;
static double durEstavel;

// DISMISSED STICKS. Without this, Back closed the panel and the next frame reopened it right away, because
// the condition to appear (past 90% of the movie) stays true until the end: this was the "cannot get out,
// it breaks everything" that the owner saw. It only comes back into force when playback LEAVES the zone, or
// when the player opens another title.
static int    dispensado;
static float  anim;
static Uint32 fecharEm;              // 0 = sem contagem
static int    pedT, pedE, pedTitulo = -1;
static int    pedAutomatico, automaticoEntregue, recuou, aguardaBusca;
static int    proxT, proxE;          // proximo episodio, quando ha
static char   proxNome[120];
// Season0 is a special; what tells absence apart is the episode number.
static int temProximo(void) { return serie && proxT >= 0 && proxE > 0; }
static int temPedidoEpisodio(void) { return pedT >= 0 && pedE > 0; }
static char   preEpisodio[64], preAlvo[64];
static int    preTentou;
static int    preVideoTentou, preVideoRenovou;
static FontecacheEscopo preEscopo;

static void cancelarPreparo(int apagar) {
  fontecache_cancelar_proximo();
  if (apagar && preAlvo[0])
    fontecache_vod_apagar(preAlvo, "series", "", &preEscopo);
}
// POST-CREDITS SCENE (TMDB 179430/179431 in CatItem.posCreditos). `aguardaCena`: there is a scene and the
// file has not ended yet: the card stays up but does NOT act (no countdown, no title change). `cenaPendente`:
// the person chose to continue; the card comes back in full at the real end. Only the UI action waits: watched
// state and progress still follow the credits threshold (player.c, concluiuAgora).
static int    cenaPendente, cenaNoFim, aguardaCena;
int posplay_visivel(void) { return visivel; }
// Preserve a pending card/Next; a dismissed card leaves no choice at EOF.
int posplay_aguarda_escolha(void) {
  return !dispensado || visivel || temPedidoEpisodio() || automaticoEntregue;
}
// Next-episode card: OVER the video in fullscreen (the video does not step back). The movie's related titles,
// much taller, still push the video back.
int posplay_sobre_video(void) { return visivel && (serie || aguardaCena); }

// LEAVING THE SCREEN WHILE KEEPING THE CHOICE, and the difference from posplay_fechar is the whole of issue #14.
//
// posplay_fechar zeroes pedT/pedE/pedTitulo, and that is right in its case: the player opened another title and
// the previous request no longer applies. But the key handlers ARMED the request and then called posplay_fechar on
// the next line, which erased the freshly armed request. posplay_pediu_episodio never returned anything, and the OK
// on the next-episode card NEVER worked, on any platform. The id fix of v1.0.10 (app.c, the `strcspn` on the composed
// `ci->imdb`) sits downstream of this gate: correct code that never ran, which explains the report that "the 1.0.10 fix
// did not solve it".
//
// `dispensado` comes along and is not a detail. Without it the condition to appear (janelaSerie) stays true and the
// panel comes back on the next frame: in the reported video the card does not even disappear after the OK, which was
// this second defect added to the first.
static void esconder(void) {
  automaticoEntregue = 0;
  cancelarPreparo(!temPedidoEpisodio());
  // The Next request is consumed in the router before the player ends. Back/Down discard it; an explicit Next choice
  // keeps the same worker/token.
  if (!temPedidoEpisodio()) proximopreparo_cancelar();
  visivel = 0; fecharEm = 0; foco = 0; dispensado = 1;
}

void posplay_fechar(void) {
  // A list that is ALREADY complete stays available to the next buscarParaPlayer. The thread in flight is cancelled
  // without waiting for HTTP on the UI; it never publishes after this point.
  cancelarPreparo(0);
  proximopreparo_cancelar();
  preTentou = 0; preEpisodio[0] = preAlvo[0] = 0;
  preVideoTentou = preVideoRenovou = 0;
  visivel = 0; fecharEm = 0; foco = 0;
  cenaPendente = cenaNoFim = aguardaCena = 0;
  durVista = 0.0; durEstavel = 0.0;   // titulo novo: a duracao comeca de novo
  pedT = pedE = 0; pedTitulo = -1;
  pedAutomatico = automaticoEntregue = recuou = aguardaBusca = 0;
  dispensado = 0;   // new title: the previous dismissal no longer applies
#ifdef NV_TOUCH_UI
  scrollPP = 0; memset(&toquePP, 0, sizeof toquePP);
#endif
}

static void cancelarAutomatico(void) {
  fecharEm = 0;
  if (pedAutomatico) {
    pedT = pedE = 0;
    pedAutomatico = 0;
    if (temProximo()) {
      visivel = 1;
      dispensado = 0;
    }
  }
}

// An explicit search also revokes a Next that the router was already waiting for. The automatic credits skip uses only
// aguardar_busca and keeps the buffer.
void posplay_busca_usuario(void) {
  cancelarAutomatico();
  if (automaticoEntregue && temProximo()) {
    visivel = 1;
    dispensado = 0;
  }
  automaticoEntregue = 0;
  cancelarPreparo(0);
  proximopreparo_cancelar();
  preTentou = preVideoTentou = preVideoRenovou = 0;
  aguardaBusca = 1;
}

void posplay_troca_manual(void) {
  cancelarPreparo(0);
  pedT = pedE = 0;
  pedAutomatico = automaticoEntregue = 0;
  visivel = 0; fecharEm = 0; foco = 0; dispensado = 1;
  // Do not call proximopreparo_cancelar: consuming/adopting comes before closing the player. A Previous request cancels
  // the different target in the router.
}

// Going back and asking to stay on this episode. The card keeps serving the OK, but the countdown does not come back
// while the person is still in the same window.
void posplay_recuar(void) {
  cancelarAutomatico();
  proximopreparo_cancelar();
  recuou = 1;
}

// The position of the bar may show the destination before the seek reaches the engine. While the player waits for real
// progress, Next stays a choice.
void posplay_aguardar_busca(int aguardar) {
  aguardaBusca = aguardar != 0;
  if (aguardaBusca) cancelarAutomatico();
}

int posplay_pediu_episodio(int *t, int *e) {
  if (!temPedidoEpisodio()) return 0;
  if (t) *t = pedT;
  if (e) *e = pedE;
  pedT = pedE = 0;
  automaticoEntregue = pedAutomatico;
  pedAutomatico = 0;
  return 1;
}
int posplay_pediu_titulo(void) { int v = pedTitulo; pedTitulo = -1; return v; }

// Opening ON REQUEST, through the player's button. It exists because dismissing now sticks: without a way back, whoever
// pressed Back once would never see the related titles for that movie again. It clears the dismissal on purpose: an
// explicit request outweighs the earlier refusal.
// The index the player sends is the CURRENT one (idxAtual); the id is stored alongside it, so that the drawing can check
// (cat_indice_vivo) whether a block change happened between the update and it.
static void fixarTitulo(int idxCatalogo) {
  const CatItem *ci = cat_item(idxCatalogo);
  idx = idxCatalogo;
  snprintf(idTitulo, sizeof idTitulo, "%s", ci ? ci->imdb : "");
}

int posplay_indice(void) { return cat_indice_vivo(idx, idTitulo); }

int posplay_abrir_relacionados(int idxCatalogo) {
  if (extras_n_relacionados() <= 0) return 0;
  fixarTitulo(idxCatalogo);
  serie = 0;
  foco = 0;
  fecharEm = 0;
  dispensado = 0;
  visivel = 1;
  return 1;
}

// The episode AFTER the one playing, in the single list (already sorted by season and episode). Returns 0 when what is
// playing is the last one.
// 2.0.3: the rule is prox_indice_seguinte, the SAME as player_proximo_episodio (which opens the window). It used to be
// "the index after the playing episode": with the episode repeated in the list it offered itself, and with the episode
// outside the list it offered nothing while the window was already open (and the subtitle, raised).
static int acharProximo(int idxItem, int t, int e) {
  int n = cat_n_episodios(idxItem), i;
  const CatEp *base = n > 0 ? cat_episodio(idxItem, 0) : NULL, *px;
  if (!base) return 0;
  i = prox_indice_seguinte(base, n, t, e);
  px = i >= 0 ? cat_episodio(idxItem, i) : NULL;
  if (!px) return 0;
  proxT = px->temporada; proxE = px->episodio;
  snprintf(proxNome, sizeof proxNome, "%s", px->nome);
  return 1;
}

// Only the trigger is new: identity by the catalog, window by the player, query and thread by fontecache. Everything that
// reads the catalog/account/profile stays on the UI thread.
static void prepararProximo(int ehSerie, double resta) {
  FontecacheEscopo escopo;
  const CatEp *px;
  const CatItem *ci = cat_item(idx);
  long long quando;
  int t = 0, e = 0, n = cat_n_episodios(idx), proximo;
  proximopreparo_passo(preEpisodio);
  if (!ehSerie || !ci || jfid_e(ci->imdb)) {
    proximopreparo_cancelar(); return;
  }
  addons_capturar_escopo(&escopo);
  int video = ajustes_fonte_precarregar() && !ajustes_fonte_manual();
  if ((!ajustes_fonte_preparar() && !video) || ((preTentou || preVideoTentou) &&
      (escopo.geracao != preEscopo.geracao || escopo.addons != preEscopo.addons ||
       escopo.perfil != preEscopo.perfil || escopo.sessao != preEscopo.sessao ||
       strcmp(escopo.conta, preEscopo.conta)))) {
    cancelarPreparo(1);
    proximopreparo_cancelar();
    return;
  }
  // A renewal, 10 s before the final countdown: the preparation done before the credits may have expired. It does not query
  // periodically during the episode. The video gets one minute before the window to query the scrapers and load samples;
  // the old metadata preparation keeps its 10 s.
  if ((!video && (preTentou == 2 || (preTentou && resta > ajustes_proximo_contagem() + 10.0))) ||
      dispensado || recuou || aguardaBusca || durEstavel < PP_DUR_ESTAVEL_S ||
      !player_janela_proximo(video ? 60.0 : 10.0)) return;
  player_episodio_atual(&t, &e);
  if (t < 0 || e <= 0) return;
  proximo = prox_indice_seguinte(n ? cat_episodio(idx, 0) : NULL, n, t, e);
  px = proximo >= 0 ? cat_episodio(idx, proximo) : NULL;
  if (!px) return;
  quando = prox_episodio_data_ms(px);
  // Unknown does not prove it has already premiered: it does not spend speculative network.
  if (quando == PROX_SEM_DATA || quando > (long long)time(NULL) * 1000) return;
  if (!cat_id_stream(idx, px->temporada, px->episodio, preAlvo, sizeof preAlvo) ||
      jfid_e(preAlvo)) return;
  preEscopo = escopo;
  if (video) {
    // The new toggle does not depend on preparing the sources on the title page. It uses its own list/resolver, without
    // replacing the streams of the current episode.
    if (!preVideoTentou) {
      preVideoTentou = 1;
      proximopreparo_agendar(idx, px->temporada, px->episodio,
                             preEpisodio, preAlvo, &preEscopo);
    } else if (!preVideoRenovou && resta <= ajustes_proximo_contagem() + 10.0) {
      if (proximopreparo_renovar(preEpisodio, preAlvo)) preVideoRenovou = 1;
    }
    return;
  }
  if (preTentou) {
    Stream *l = NULL;
    Uint32 idade = 0;
    int n;
    int acerto = fontecache_vod_pegar(preAlvo, "series", "", &preEscopo, &l, &n, &idade);
    free(l);
    if (acerto == FC_ACERTO && idade + fmax(resta, 0.0) * 1000 < FONTECACHE_VOD_VALIDADE_MS) {
      preTentou = 2;
      return;
    }
  }
  if (fontecache_precarregar_proximo(preAlvo, &preEscopo)) preTentou++;
}

// Credits marker that the MOVIE accepts. See posplay_regra_filme.
// 2.0.3: the final part of the MOVIE is intro_creditos_janela_filme (12%, 5-15 min), the same one as the skip-credits
// button; it used to be the last quarter.
static int credAceito(double durSeg, double cred) {
  return cred > 1.0 && cred < durSeg && durSeg - cred <= intro_creditos_janela_filme(durSeg);
}

// THE MOVIE RULE, stateless (the test calls it directly).
//
// #115, Owlphibia29: "More like this shows up too early, at the start of the movie". The estimate without a
// marker no longer rises at the first second (half-window cap, 10/09), but the MARKER passed with no check at all:
// `posSeg >= creditos` was enough. And both markers can point at the start of the movie:
//   - Matroska chapter: mkv_creditos_nomeados matched the FIRST name with "credit", and "Opening Credits" at 90 s
//     is a common chapter in remuxes;
//   - TheIntroDB: third-party data, and intro_creditos_seg returned the FIRST credits segment (a movie can have
//     both an opening one and a closing one).
// With either of the two, the panel rose at 90 s into the movie. The next-episode card had a sanity check for this
// since #34 (credJanela, in player.c); the movie one never did.
//
// Now, in order:
//   1. NEVER BEFORE HALFWAY through the runtime: applies to the marker and to the estimate.
//   2. A marker only counts in the LAST QUARTER (the same rule video_creditos already uses for the unnamed chapter).
//      Outside that it is refused and falls back to the estimate, instead of silencing the panel forever.
//   3. An accepted marker decides, and only it (before it, the estimate does not rise).
//   4. Without a marker, the usual proportional estimate.
int posplay_regra_filme(double posSeg, double durSeg, double creditosSeg) {
  double janela, resta;
  if (durSeg <= 1.0) return 0;
  if (posSeg < durSeg * PP_FILME_METADE) return 0;
  if (credAceito(durSeg, creditosSeg)) return posSeg >= creditosSeg;
  // MOVIE WITHOUT A MARKER (MP4 has no chapters; TheIntroDB does not cover every movie): a FIXED time before the end,
  // intro_fim_estimado_filme: 3 min, 90 s for a movie under 1 h, never less than 10 min. Owner's decision on 07/10/2026:
  // no percentages (it was 4.5% of the runtime, between 150 and 330 s).
  janela = intro_fim_estimado_filme(durSeg);
  if (janela <= 0.0) return 0;
  resta = durSeg - posSeg;
  return resta > 0.0 && resta <= janela;
}

// THE NEXT-EPISODE COUNTDOWN, stateless (the test calls it directly). Returns the new `fecharEm` (0 = no countdown).
// Rule (#470):
//   - autoplay off: never counts, the card waits for the person;
//   - already counting: keeps the instant (cancelling and hiding the card, which zeroes it);
//   - card appeared: arms contagemSeg now, capped at what remains.
// `restaReal` is what remains of the episode in seconds of the clock.
Uint32 posplay_contagem(Uint32 agora, Uint32 fecharEm, double restaReal, int autoplay, int contagemSeg) {
  Uint32 alvo = 0;
  int armou = 0;
  if (!autoplay) return 0;
  if (fecharEm) return fecharEm;
  if (contagemSeg < 1) contagemSeg = 1;
  if (contagemSeg > 60) contagemSeg = 60;
  if (restaReal <= (double)contagemSeg) {
    if (restaReal < 0.0) restaReal = 0.0;
    alvo = agora + (Uint32)(restaReal * 1000.0); armou = 1;
  } else {
    alvo = agora + (Uint32)contagemSeg * 1000u; armou = 1;
  }
  if (armou && !alvo) alvo = 1;   // 0 quer dizer "sem contagem"
  return alvo;
}

void posplay_atualizar(float dt, Uint32 agora, double posSeg, double durSeg,
                       int ehSerie, int idxCatalogo, int janelaSerie) {
  int deveAparecer = 0;
  // TWO SOURCES OF MARKER, in this order and for this reason: the Matroska chapter comes from the file that is playing
  // itself, so it describes this copy; TheIntroDB describes the RELEASE, and a copy with a different opening or with an
  // announcement at the front comes out shifted. When the file says so, it wins.
  //
  // The second covers the case that used to have only an estimate: a movie in MP4, which has no chapter at all to read.
  double creditosSeg = video_creditos();
  if (creditosSeg <= 1.0) creditosSeg = intro_creditos_seg();
  anim = anim_mola(anim, visivel ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  // EVERY FRAME, not only when the panel opens (#190): with the card on air the stored `idx` aged along with the catalog.
  { char episodio[64] = "";
    int t = 0, e = 0;
    player_episodio_atual(&t, &e);
    if (ehSerie && t >= 0 && e > 0)
      cat_id_stream(idxCatalogo, t, e, episodio, sizeof episodio);
    if (preEpisodio[0] && strcmp(preEpisodio, episodio)) {
      cancelarPreparo(1);
      posplay_fechar();
    }
    snprintf(preEpisodio, sizeof preEpisodio, "%s", episodio);
  }
  fixarTitulo(idxCatalogo);
  if (durSeg - durVista > 2.0 || durVista - durSeg > 2.0) {
    durVista = durSeg;
    durEstavel = 0.0;
  } else {
    durEstavel += dt;
  }
  prepararProximo(ehSerie, vel_tempo_real(durSeg - posSeg, player_velocidade_efetiva()));
  if (durSeg <= 1.0) return;

  if (ehSerie && !janelaSerie && !aguardaBusca && recuou) {
    recuou = 0;
    preVideoTentou = preVideoRenovou = 0;
  }

  if (ehSerie) {
    // The WINDOW is decided by the player: it is the only one that knows whether the credits have started
    // (intro_ativo/INTRO_CREDITOS) beyond the final two minutes. It was the same condition the old "Próximo episódio" box
    // used, and switching to it here is what allowed that box to be deleted: there were TWO next-episode interfaces on the
    // same screen, one ugly and one new.
    //
    // The countdown starts with the card if autoplay is on.
    deveAparecer = janelaSerie && durEstavel >= PP_DUR_ESTAVEL_S;
  } else {
    // Casa (2026-12-18): one cat_item() read: a catalog swap between two calls gave NULL.
    const CatItem *ciP = cat_item(idx);
    // MOVIE: the whole rule lives in posplay_regra_filme, just above, which the test calls without a player or network.
    // Only the STABLE DURATION enters here: see durEstavel.
    deveAparecer = durEstavel >= PP_DUR_ESTAVEL_S &&
                   (posplay_regra_filme(posSeg, durSeg, creditosSeg) ||
                    (ciP && ciP->posCreditos && durSeg - posSeg <= PP_FIM_TOL_S));
  }

  // Left the zone (the owner went back in the movie): the dismissal loses its validity and the panel can rise again when
  // it reaches the end once more.
  if (!deveAparecer) dispensado = 0;
  { const CatItem *ci = cat_item(idx);
    cenaNoFim = ci && ci->posCreditos && durSeg - posSeg <= PP_FIM_TOL_S;
    aguardaCena = ci && ci->posCreditos && !cenaNoFim;
    if (cenaNoFim && cenaPendente) { cenaPendente = 0; dispensado = 0; }
  }

  if (deveAparecer && !visivel && !dispensado) {
    if (!ehSerie)
      printf("[posplay] relacionados em %.0fs de %.0fs (%s)\n", posSeg, durSeg,
             credAceito(durSeg, creditosSeg) ? "marcador de creditos"
             : creditosSeg > 1.0 ? "estimativa, marcador recusado"
             : "estimativa, sem marcador");
    serie = ehSerie;
    foco = 0;
    proxT = proxE = 0; proxNome[0] = 0;
    if (serie) {
      int t = 0, e = 0;
      const CatItem *ci = cat_item(idx);
      // WHICH EPISODE IS PLAYING: asks the PLAYER, not the catalog item.
      //
      // MEASURED ON THE TV, and that is the only reason it was found: playing Silo T2E8, the panel offered T2E7 and the log
      // confirmed it ("automatico (verificado): Silo S02 E07"). The item still pointed at T2E6 (the series got in through the
      // "Continuar assistindo" row, and nothing moves it when playback starts from the title page's button). "The next after
      // E6" is E7, and that was literally what the code asked for.
      //
      // The player's epT/epE are the only source that really tracks playback: player_definir_episodio writes them on every path
      // that opens an episode. The item stays as a fallback for the case where the player has no episode at all (idx swapped,
      // incomplete data).
      player_episodio_atual(&t, &e);
      if (!(t >= 0 && e > 0) && ci) { t = ci->temporada; e = ci->episodio; }
      if (t >= 0 && e > 0 && acharProximo(idx, t, e)) {
        fecharEm = 0;            // arma neste quadro, depois de abrir o cartao
        visivel = 1;
      }
      // No next episode (end of the series): nothing appears. Showing an empty panel on the last episode would be worse than not
      // showing one.
    } else if (extras_n_relacionados() > 0) {
      fecharEm = 0;              // movies have no countdown: the owner chooses
      visivel = 1;
    }
  }

  // Arma ao abrir o cartao. Desligado, espera OK.
  // Recuo e busca pendente suspendem a mesma contagem configuravel.
  if (visivel && serie && janelaSerie && !recuou && !aguardaBusca) {
    // #202: at 1.5x the file's seconds pass faster than the clock's.
    double resta = vel_tempo_real(durSeg - posSeg, player_velocidade_efetiva());
    if (aguardaCena) fecharEm = 0;
    else fecharEm = posplay_contagem(agora, fecharEm, resta, ajustes_proximo_auto(), ajustes_proximo_contagem());
  }

  // The countdown only counts for the next episode.
  if (visivel && fecharEm && agora >= fecharEm) {
    pedT = proxT; pedE = proxE;
    pedAutomatico = 1;
    esconder();
  }
}

int posplay_evento(const SDL_Event *e) {
  int k;
  if (!visivel || e->type != SDL_KEYDOWN) return 0;
#ifdef NV_TOUCH_UI
  if (toquerol_navegacao(e)) toquerol_limpar(&toquePP);
#endif
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) {
    // Dismissing CANCELS the countdown and lets the video finish in peace. And it STICKS: closing without marking made the panel
    // come back on the next frame. And it hides, and does not call posplay_fechar, precisely because the mark has to survive:
    // the "close; mark again" pair that was here was the same stumble that erased the OK request just below.
    esconder();
    return 1;
  }
  // DOWN takes the panel out of the way AND gives the controls back. The owner's request: with the panel on air he wants to be
  // able to go down to the time bar without losing playback. Back only dismisses; DOWN dismisses and shows the player.
  if (k == SDLK_DOWN) {
    esconder();
    return 2;
  }
  // Post-credits scene (series or movie): OK = keep watching, without changing title. The whole card comes back at the real end
  // of the file. Series with a next episode: a second button takes you to the next episode by hand.
  if (aguardaCena) {
    int temProx = temProximo();
    if (temProx && k == SDLK_RIGHT && foco == 0) { foco = 1; return 1; }
    if (temProx && k == SDLK_LEFT && foco == 1)  { foco = 0; return 1; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (temProx && foco == 1) { player_aprender_creditos(); pedT = proxT; pedE = proxE; }
      else cenaPendente = 1;
      esconder(); return 1;
    }
    return 0;
  }
  if (serie) {
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      player_aprender_creditos(); pedT = proxT; pedE = proxE; pedAutomatico = 0; esconder(); return 1;
    }
    return 0;
  }
  { int n = extras_n_relacionados();
    if (n > PP_MAX) n = PP_MAX;
    if (k == SDLK_RIGHT && foco + 1 < n) { foco++; return 1; }
    if (k == SDLK_LEFT  && foco > 0)     { foco--; return 1; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      const char *id = extras_relacionado_imdb(foco);
      int alvo = id[0] ? cat_indice_por_imdb(id) : -1;
      if (alvo >= 0) { pedTitulo = alvo; esconder(); }
      // NOT IN THE LOCAL CATALOG, which is the NORMAL case: the related title comes from Trakt/TMDB. Same path as the detail
      // (detail.c, desc_pedir_titulo_semente): "tmdb:<n>" (a TMDB recommendation, with no imdb) opens by the TMDB id. desc_pedir_titulo
      // used to cut at the ':' and look up the id "tmdb", so OK died silently.
      else if (!strncmp(id, "tmdb:", 5))
        { desc_pedir_titulo_semente("", atol(id + 5), "movie", extras_relacionado_titulo(foco),
                                    extras_relacionado_ano(foco), extras_relacionado_poster(foco));
          esconder(); }
      else if (id[0])
        { desc_pedir_titulo_semente(id, 0, "movie", extras_relacionado_titulo(foco),
                                    extras_relacionado_ano(foco), extras_relacionado_poster(foco));
          esconder(); }
      return 1;
    } }
  return 0;
}

// #177: the same rule as the episode list (#133). The next episode is, by definition, the one the person has not seen yet: it stays
// blurred while the setting is on, unless the map says it has already been watched (rewatching).
int posplay_desfocar_thumb(int idxCatalogo, int temporada, int episodio) {
  const CatItem *ci;
  if (!ajustes_desfocar_nao_assistidos()) return 0;
  ci = cat_item(idxCatalogo);
  return !(ci && vistoep_estado(ci->imdb, temporada, episodio) == 1);
}

// THE COUNTDOWN RING (26, stroke 3): the track at 16% and what remains in the accent, as dots along the circle (gfx has no arc).
static void anelContagem(float cx, float cy, float frac, float a) {
  float ar, ag, ab;
  int k, n = 36;
  ajustes_acento(&ar, &ag, &ab);
  gfx_anel((GfxRect){ cx - 12.0f, cy - 12.0f, 24.0f, 24.0f }, 0.5f, 3.0f, 1, 1, 1, 0.16f * a);
  for (k = 0; k < n; k++) {
    float t = (float)k / (float)n, ang = t * 6.2831853f;
    if (t > frac) break;
    gfx_cor((GfxRect){ cx + sinf(ang) * 10.5f - 1.5f, cy - cosf(ang) * 10.5f - 1.5f, 3.0f, 3.0f }, 0.5f, ar, ag, ab, a);
  }
}

// GLASS UI (mockup of 03/10, "proximo" and "mais-como-este"): ONE ISLAND. For the movie the video steps back to the top (player.c)
// and the island sits below it; for the series the video stays fullscreen and the island goes on top (posplay_sobre_video, #249).
// For the series, the next-episode card without the accent rectangle that faked an outline: a large still with "T1E4 · 56 min",
// "A seguir em 8 s" with the countdown ring, name, date and duration, synopsis and "Comecar agora" (what OK does); the Down/Back
// hints go INSIDE the island (they fall at y~1046, overscan).
// For the movie, the related titles at the 96 margin (it was 64), the focused poster rises with scale and shadow (the 4 px ring is
// gone) and its name goes to the header.
// POINTER (#99). The panel sits above the player's controls (which stop registering with it on air): a full-screen BARRIER absorbs
// the click on empty space; without it the player layer would have no targets and any click would become an OK, starting the next
// episode by accident. Hover only moves focus: on the series the "Comecar agora" button is the only item (already focused) and focusing
// changes nothing: the episode only starts with the OK of one click ON THAT BUTTON. The automatic countdown is not touched. On the movie
// the focus follows the arrow variable (the poster); OK opens the title, it does not play anything.
static void ponteiroComecar(int a, int b) { (void)a; (void)b; }
static void ponteiroCena(int i, int b) { (void)b; if (visivel && aguardaCena && temProximo()) foco = i; }
static void ponteiroCartaz(int i, int b) {
  int n = extras_n_relacionados();
  (void)b;
  if (n > PP_MAX) n = PP_MAX;
  if (!visivel || serie || i < 0 || i >= n || foco == i) return;
  foco = i;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toquePP);
#endif
}
int posplay_teste_foco(void) { return foco; }

static const char *const dicasTeclas[2] = { "\xe2\x86\x93", "Voltar" };
static const char *const dicasRotulos[2] = { "Voltar ao player", "Ficar nos créditos" };

// Keep the approved row until it needs more room; cap at the existing 40px margin.
static int ilhaDicas(GfxRect *ilha, float buttonX, const char *button) {
  float hints = plrui_dicas_video(dicasTeclas, dicasRotulos, 2, -1, 0, 0, 0);
  float needed = buttonX + plrui_botao_largura(button, "pl_play-f") + 22 + hints + 28;
  ilha->w = fminf(fmaxf(ilha->w, needed), NV_TELA_W - 80);
  if (ilha->x + ilha->w > NV_TELA_W - 40) ilha->x = (NV_TELA_W - ilha->w) * .5f;
  if (needed <= ilha->w) return 0;
  ilha->h += 52;
  return 1;
}

static void posplay_desenharCorpo_(Uint32 agora, float baseY);
// Enlarged layer (escala.h): the body draws in the virtual screen.
void posplay_desenhar(Uint32 agora, float baseY) {
  ESCALA_INI();
  posplay_desenharCorpo_(agora, baseY);
  ESCALA_FIM();
}
static void posplay_desenharCorpo_(Uint32 agora, float baseY) {
  float a = anim, x = NV_ILHA_MARGEM_D;   // a margem do player (PLR_MARGEM)
  (void)baseY;
  if (a < 0.01f) return;
  if (visivel) ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, NULL, 0, 0);   // anteparo
  { int i = cat_indice_vivo(idx, idTitulo);
    if (i < 0) return;
    idx = i; }

  // MOVIE WITH A POST-CREDITS SCENE: an island with just the button, over the full video (the related posters would push the image back
  // and cover the scene).
  if (!serie && aguardaCena) {
    float sobe = (1.0f - a) * 20.0f;
    GfxRect ilha = { x, NV_TELA_H - 252.0f + sobe, 1180.0f, 140.0f };
    float by, bw;
    int wrap = ilhaDicas(&ilha, 28, "Cena pós-créditos — continuar assistindo");
    by = ilha.y + 40.0f;
    gfx_rect((GfxRect){ 0.0f, NV_TELA_H - 400.0f, NV_TELA_W, 400.0f }, 0, GFX_VEU_BAIXO,
             0, 0, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.62f * a);
    plrui_material_video(ilha, 36.0f, a);
    bw = plrui_botao_video(ilha.x + 28.0f, by, "Cena pós-créditos — continuar assistindo", "pl_play-f", 1.0f, a);
    if (visivel && a > 0.99f && a < 1.01f)
      ponteiro_alvo(ilha.x + 28.0f, by, bw, 60.0f, ponteiroComecar, NULL, 0, 0);
    plrui_dicas_video(dicasTeclas, dicasRotulos, 2,
                      ilha.x + 28 + (wrap ? 0 : bw + 22), by + (wrap ? 82 : 30), 0, a);
    return;
  }

  if (serie) {
    const CatItem *ci = cat_item(idx);
    const CatEp *px = NULL;
    int i, n = cat_n_episodios(idx);
    float sobe = (1.0f - a) * 20.0f;
    // Anchored to the bottom of the virtual screen (escala.h): 660 at 1080.
    GfxRect ilha = { x, NV_TELA_H - 420.0f + sobe, 1180.0f, 308.0f }, tr;
    int resta = fecharEm > agora ? (int)((fecharEm - agora + 999) / 1000) : 0;
    char cab[64], num[64], dur[32];
    int wrap = 0;
    if (!aguardaCena || !temProximo())
      wrap = ilhaDicas(&ilha, 28 + 448 + 30,
                      aguardaCena ? "Cena pós-créditos — continuar assistindo" : "Começar agora");
    if (ilha.x + ilha.w > NV_TELA_W - 40.0f) ilha.x = (NV_TELA_W - ilha.w) * 0.5f;
    for (i = 0; i < n; i++) {
      const CatEp *e = cat_episodio(idx, i);
      if (e && e->temporada == proxT && e->episodio == proxE) { px = e; break; }
    }
    // THE VIDEO STAYS FULLSCREEN behind the card (R8): a soft veil at the bottom ensures legibility over any scene, without darkening the whole video.
    gfx_rect((GfxRect){ 0.0f, NV_TELA_H - 560.0f, NV_TELA_W, 560.0f }, 0, GFX_VEU_BAIXO,
             0, 0, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.62f * a);
    plrui_material_video(ilha, 36.0f, a);
    tr = (GfxRect){ ilha.x + 28.0f, ilha.y + 28.0f, 448.0f, 252.0f };
    { const char *arte = (px && px->thumb[0]) ? px->thumb : (ci ? ci->backdrop : "");
      GLuint t = arte[0] ? tex_obter_larg(arte, tr.w) : 0;
      gfx_cor(tr, 22.0f / tr.h, 0.102f, 0.106f, 0.125f, a);
      // BLUR THE UNWATCHED (#177): the next one is the one the person has not seen.
      if (t && posplay_desfocar_thumb(idx, proxT, proxE))
        t = gfx_desfocado(t, arte);
      // Without a ready blurred copy, gfx_desfocado returns 0 and the background stays. The returned texture is already blurred: never send it to the cache again.
      if (t) {
        gfx_tex_aspect_atual = tex_aspecto(arte);
        gfx_rect(tr, t, GFX_CARD, 0, 0, 0, 22.0f / tr.h, 0, 0, 0, a);
        gfx_tex_aspect_atual = 0.0f;
      } }
    dur[0] = 0;
    if (px) desc_duracao_txt(px->duracao, dur, sizeof dur);
    snprintf(num, sizeof num, i18n("T%dE%d"), proxT, proxE);
    if (dur[0]) { size_t k = strlen(num); snprintf(num + k, sizeof num - k, " \xc2\xb7 %s", dur); }
    { TxtLinha l = txt_linha(TXT_MINI, num, 243, 242, 239, 255);
      GfxRect chip = { tr.x + 14.0f, tr.y + tr.h - 14.0f - 32.0f, (float)l.w + 24.0f, 32.0f };
      if (ajustes_vidro()) gfx_vidro_chip(chip, 0.5f, 0.80f, a);
      else gfx_cor(chip, 0.5f, 0.082f, 0.086f, 0.102f, a);
      txt_desenhar_alpha(l, chip.x + 12.0f, chip.y + (32.0f - (float)l.h) * 0.5f, a); }
    { float tx = tr.x + tr.w + 30.0f, tw = ilha.x + ilha.w - 28.0f - tx, ty = ilha.y + 28.0f;
      if (aguardaCena) snprintf(cab, sizeof cab, "%s", i18n("Cena pós-créditos"));
      else if (resta > 0) snprintf(cab, sizeof cab, i18n("A seguir em %d s"), resta);
      else snprintf(cab, sizeof cab, "%s", i18n("A seguir"));
      anelContagem(tx + 13.0f, ty + 13.0f, resta > 0 ? (float)resta / (float)ajustes_proximo_contagem() : 1.0f, a);
      plrui_kicker(cab, tx + 26.0f + 12.0f, ty + 4.0f, 243, 242, 239, a * 0.62f);
      ty += 26.0f + 12.0f;
      { TxtLinha t = txt_linha_corta(TXT_ILHA_TITULO, (px && px->nome[0]) ? px->nome : num, 243, 242, 239, 255, tw);
        txt_desenhar_alpha(t, tx, ty, a); ty += (float)t.h + 6.0f; }
      if (px && (px->data[0] || dur[0])) {
        char est[96];
        snprintf(est, sizeof est, "%s%s%s", px->data, px->data[0] && dur[0] ? " \xc2\xb7 " : "", dur);
        { TxtLinha l = txt_linha_corta(TXT_ILHA_SUB, est, 243, 242, 239, 140, tw);
          txt_desenhar_alpha(l, tx, ty, a); ty += (float)l.h + 10.0f; } }
      if (px && px->sinopse[0])
        sinopse_bloco_corta(TXT_ILHA_SUB, px->sinopse, 243, 242, 239, tx, ty, tw, 28.5f, a * 0.68f, 2);
      { float by = ilha.y + ilha.h - 28.0f - 60.0f - (wrap ? 52 : 0);
        if (aguardaCena && temProximo()) {   // continuar | proximo episodio, foco no OK
          float b0 = plrui_botao_video(tx, by, "Continuar assistindo", "pl_play-f", foco == 0 ? 1.0f : 0.0f, a);
          float b1 = plrui_botao_video(tx + b0 + 16.0f, by, "Próximo episódio", NULL, foco == 1 ? 1.0f : 0.0f, a);
          if (visivel && a > 0.99f && a < 1.01f) {
            ponteiro_alvo(tx, by, b0, 60.0f, ponteiroCena, NULL, 0, 0);
            ponteiro_alvo(tx + b0 + 16.0f, by, b1, 60.0f, ponteiroCena, NULL, 1, 0);
          }
          return;
        }
        float bw = plrui_botao_video(tx, by, aguardaCena ? "Cena pós-créditos — continuar assistindo" : "Começar agora", "pl_play-f", 1.0f, a);
        if (visivel && a > 0.99f && a < 1.01f)   // only once settled (without the rise)
          ponteiro_alvo(tx, by, bw, 60.0f, ponteiroComecar, NULL, 0, 0);
        plrui_dicas_video(dicasTeclas, dicasRotulos, 2,
                          wrap ? ilha.x + 28 : tx + bw + 22, by + (wrap ? 82 : 30), 0, a); } }
    return;
  }

  // MOVIE: the related titles that Trakt already gave when the title was opened.
  { int n = extras_n_relacionados(), i;
    float sobe = (1.0f - a) * 20.0f;
    float extra = telefoneui_ativo() ? 40.0f : 0;
    GfxRect ilha = { x, NV_TELA_H - 444.0f - extra + sobe, NV_TELA_W - 2.0f * x, 444.0f + extra - 40.0f };
    float y = ilha.y + 26.0f, cx;
    if (n > PP_MAX) n = PP_MAX;
    plrui_material_video(ilha, 36.0f, a);
    { float kx = ilha.x + 34.0f, yc = y + 15.0f;
      float kickerW = plrui_kicker("Mais como este", kx, yc - 9.0f, 243, 242, 239, a * 0.45f);
      if (telefoneui_ativo()) yc += 34;
      else kx += kickerW + 16;
      if (foco < n) {
        float nomeW = 700;
        TxtLinha ano = txt_linha(TXT_G18R, extras_relacionado_ano(foco), 243, 242, 239, 128);
        if (telefoneui_ativo()) nomeW = ilha.w - 68 - (ano.w ? ano.w + 16 : 0);
        TxtLinha t = txt_linha_corta(TXT_ILHA_SECAO, extras_relacionado_titulo(foco), 243, 242, 239, 255, nomeW);
        txt_desenhar_alpha(t, kx, yc - (float)t.h * 0.5f, a);
        kx += (float)t.w + 16.0f;
        if (extras_relacionado_ano(foco)[0]) {
          txt_desenhar_alpha(ano, kx, yc - (float)ano.h * 0.5f + 2.0f, a);
        }
      }
      { const char *k[3] = { "OK", "\xe2\x86\x93", "Voltar" }, *r[3] = { "Abrir", "Voltar ao player", "Dispensar" };
        if (!telefoneui_ativo()) plrui_dicas_video(k, r, 3, ilha.x + ilha.w - 34.0f, yc, 1, a); } }
    y += 30.0f + 22.0f + extra;
    cx = ilha.x + 34.0f;
#ifdef NV_TOUCH_UI
    if (telefoneui_ativo()) {
      float vista = ilha.w - 54.0f, max = fmaxf(0, n * 212.0f - 22.0f - vista);
      toquerol_vincular(&toquePP, (GfxRect){cx, y - 20, vista, 313}, gfx_escala(), 0, max, 0, &scrollPP);
      if (!toquerol_livre(&toquePP)) {
        float esq = foco * 212.0f, dir = esq + 190;
        if (esq < scrollPP) scrollPP = esq;
        if (dir > scrollPP + vista) scrollPP = dir - vista;
        scrollPP = toquerol_clamp(scrollPP, 0, max);
      }
      if (visivel && a > .99f) ponteiro_rolagem(toquePPRolar);
      cx -= scrollPP;
    }
#endif
    gfx_recorte(ilha.x, ilha.y - 40.0f, ilha.w, ilha.h + 40.0f);
    for (i = 0; i < n; i++) {
      const char *po = posterprov_card(extras_relacionado_imdb(i), 0, "movie",
                                      extras_relacionado_poster(i));
      GLuint t = po[0] ? tex_obter_larg(po, 200.0f) : 0;
      int sel = (i == foco);
      float k = sel ? 1.08f : 1.0f, w = 182.0f * k, h = 273.0f * k;
      GfxRect r = { cx + (182.0f - w) * 0.5f, y + 273.0f - h, w, h };
      if (!telefoneui_ativo() && cx + 182.0f > ilha.x + ilha.w - 20.0f) break;
      // The whole poster strip, gap included: the strips touch each other and the focused item's offset (+8) does not make the focus wobble at the edge.
      if (visivel && a > 0.99f && a < 1.01f) {
        float ax = cx, aw = 182.0f + 30.0f + (sel ? 8.0f : 0.0f);
        if (telefoneui_ativo()) {
          float right = fminf(ax + aw, ilha.x + ilha.w - 20);
          ax = fmaxf(ax, ilha.x + 34); aw = right - ax;
        }
        if (aw > 0) ponteiro_alvo(ax, y - 20.0f, aw, 313.0f, ponteiroCartaz, NULL, i, 0);
      }
      if (sel) gfx_rect((GfxRect){ r.x - 20.0f, r.y + 4.0f, r.w + 40.0f, r.h + 40.0f }, 0, GFX_SOMBRA,
                        1.0f, 0, 0, 0.5f, 0, 0, 0, 0.55f * a);
      if (t) {
        gfx_tex_aspect_atual = tex_aspecto(po);
        gfx_rect(r, t, GFX_CARD, 0, 0, 0, 14.0f / r.h, 0, 0, 0, a * (sel ? 1.0f : 0.82f));
        gfx_tex_aspect_atual = 0.0f;
      } else gfx_cor(r, 14.0f / r.h, .133f, .133f, .133f, a);
      cx += 182.0f + 30.0f + (telefoneui_ativo() ? 0 : sel ? 8.0f : 0.0f);
    }
    gfx_sem_recorte(); }
}

// The TOP of what the panel occupies, for whoever stacks above it (the reaction card, reacao.h). The calculations are those of posplay_desenhar,
// without the spring.
float posplay_topo(float baseY) {
  if (anim < 0.01f) return baseY;
  return serie ? NV_TELA_H - 420.0f - 16.0f : aguardaCena ? NV_TELA_H - 252.0f - 16.0f : NV_TELA_H - 444.0f - (telefoneui_ativo() ? 40 : 0) - 16.0f;
}

#ifdef NV_SHOT_HOOKS
// Captures: the next-episode card (series) or the related titles (movie) on air, without waiting for the end of the title. `fecha` = the instant of the countdown.
void posplay_shot(int idxCatalogo, int ehSerie, int t, int e, Uint32 fecha) {
  fixarTitulo(idxCatalogo);
  visivel = 1; anim = 1.0f; serie = ehSerie; foco = 0; dispensado = 0;
  proxT = t; proxE = e; fecharEm = fecha;
}
#endif
