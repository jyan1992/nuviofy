// #205 "FALSE WATCHES": the TRAILER's duration must not count as the title's.
//
// The path, proven in a TV log (tcl-agora.log, 412.txt) and in #385: the detail
// screen plays the IMDb trailer through the SAME video pipeline as the player
// (trailer.c: video_tocar), the trailer's prepare takes time, and its READY event
// (129 s) arrives AFTER the owner presses Play, without a session tag
// (nv_tpk_video_evento: "tpk evento 1 (129036)"). It falls into the new session and
// becomes the TITLE's duration (duracaoSeg = 129 s for a 106 min film). The real film
// plays; at 69 s of real playback the completion rule (pos >= dur-60 and
// pos >= dur/2) marks the film as WATCHED, pos := duracaoSeg records 100% in the
// catalogue, trakt.c sends /scrobble/stop 100%, and visto_titulo marks the film on
// Simkl and in the account. "Almost all films in the Trending Movies row" were
// marked without anyone having watched anything.
//
// Here the pipeline is fake (same trick as player_fonte_duracao.c: no window, no TV,
// no network) and the test fabricates the poison by hand: video_duracao() returns
// the trailer's 129 s while the "person" watches a few real seconds of the film.
// The watch-marking destinations become counters (renamed in the .sh): no token,
// no network, and the proof is that NO destination is called. The last two cases
// are the opposite controls: a real title watched for real must keep being marked,
// and a film abandoned at the start must keep recording the REAL progress.
#include "player.h"
#include "catalogo.h"
#include "dados.h"
#include "linguas.h"
#include "trakt.h"
#include "traktscrobble.h"
#include "visto.h"
#include "vistoep.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "trailer.h"
#include "video.h"
#include "plrui.h"
#include "text.h"
#include "layout.h"
#include "ajustes.h"
#include "trailerfonte.h"
#include "progresso.h"
#include "intro.h"
#include "perfis.h"
#include "descoberta.h"

// Episode metadata stays under host-test control, without background HTTP.
static int carregando;
void desc_episodios(int idx, int temporada) { (void)idx; (void)temporada; }
void desc_episodios_garantir(int idx) { (void)idx; }
void desc_episodios_pendente(void) {}
int desc_episodios_carregando(int idx) { (void)idx; return carregando; }
// A detached Home refresh publishes a real catalog, which would race the next
// scenario's fixture. This test observes player writes, not rebuilding Home.
void desc_refazer_continuar(void) {}
#include "rede.h"

// Keep background marker lookups offline too.
int rede_pedir(const RedePedido *pedido, RedeResposta *resposta) {
  (void)pedido;
  memset(resposta, 0, sizeof *resposta);
  resposta->erro = REDE_INDISPONIVEL;
  return 0;
}

// Relogio monotono controlado: seek/retomada nao ganham tempo assistido.
static double agoraMono;
int nv_test_clock_gettime(clockid_t id, struct timespec *ts) {
  (void)id;
  ts->tv_sec = (time_t)agoraMono;
  ts->tv_nsec = (long)((agoraMono - ts->tv_sec) * 1e9);
  return 0;
}

// Pipeline falso: pos e dur sob controle total do teste.
static double dur, pos, creditos;
static int ativo, pausado, buffer, terminou, nBuscas, nAberturas;
static char urlAtual[4096];
int video_tocar(const char *url) {
  nAberturas++;
  snprintf(urlAtual, sizeof urlAtual, "%s", url);
  ativo = 1; pausado = buffer = terminou = 0; pos = 0; return 1;
}
void video_parar(void) { ativo = 0; }
void video_pausar(int p) { pausado = p; }
void video_buscar(double p) { nBuscas++; pos = p; }
int video_pausa_confirmada(void) { return pausado; }
int video_tocando(void) { return ativo && !pausado; }
unsigned video_bufferando_ms(void) { return (unsigned)buffer; }
int video_pronto(void) { return ativo; }
int video_ativo(void) { return ativo; }
int video_falhou(void) { return 0; }
int video_terminou(void) { return terminou; }
int video_conflito_recurso(void) { return 0; }
double video_pos(void) { return pos; }
double video_duracao(void) { return dur; }
const char *video_url_atual(void) { return urlAtual; }
static const char *const fonte = "https://example.invalid/teste.mp4";
int video_iniciar_auto(void) { return 1; }
double video_creditos(void) { return creditos; }

// THE DESTINATIONS, turned into counters by the .sh rename. Watch marking starts
// here (fecharSessao) and goes to Trakt (scrobble stop) and to Simkl/account
// (visto_titulo): no network here, only the count.
static int nTrakt, nVisto, concluido = 90, manter, pularAbertura;
int ajustes_cw_concluido(void) { return concluido; }
int ajustes_manter_video(void) { return manter; }
int ajustes_pular_abertura(void) { return pularAbertura; }
static double tkPos, tkDur;   // o que o Trakt recebeu por ultimo
static int tkAssistiu;
void trakt_marcar(const char *imdb, double posSeg, double durSeg, double assistidoSeg, int assistiu) {
  (void)imdb; (void)assistidoSeg; tkPos = posSeg; tkDur = durSeg; tkAssistiu = assistiu; nTrakt++;
}
// Observe the same canonical boundary used by the production player. Keep
// start/pause events separate from the exit counted by these assertions.
int trakt_scrobble_alvo(int evento, const TraktScrobbleAlvo *alvo,
                        double posSeg, double durSeg, double assistidoSeg, int assistiu) {
  assert(alvo && alvo->id[0]);
  if (evento == SCR_EV_SAIU)
    trakt_marcar(alvo->id, posSeg, durSeg, assistidoSeg, assistiu);
  return SCR_NADA;
}
int visto_titulo(const char *imdb, const char *tipo, const int *temporadas,
                 int nt, int visto, int destinos) {
  (void)imdb; (void)tipo; (void)temporadas; (void)nt; (void)visto; (void)destinos;
  nVisto++;
  return 1;
}
int visto_episodios(const char *imdb, const char *tipo, const VistoPar *pares,
                    int n, int visto, int destinos) {
  (void)imdb; (void)tipo; (void)pares; (void)n; (void)visto; (void)destinos;
  nVisto++;
  return 1;
}

// Keeps the macOS SDK headers; selects only the real native implementation.
#undef __APPLE__
#include "../src/trailer.c"
static void quadro(void) { player_atualizar(.016f, SDL_GetTicks()); }

// Opens, watches `p` seconds of real playback with the pipeline reporting `d` as
// the duration (the trailer's, when it is the poison), and exits: the moment
// fecharSessao decides what to record.
static void abrir(int filme, const char *imdb, const char *meta,
                  const char *durEp, double d, double p) {
  CatItem c = {0}; CatEp ep = {0};
  strcpy(c.titulo, "Fixture"); strcpy(c.imdb, imdb);
  strcpy(c.tipo, filme ? "movie" : "series");
  if (meta) snprintf(c.meta, sizeof c.meta, "%s", meta);
  cat_definir(&c, 1);
  if (durEp) {
    ep.temporada = ep.episodio = 1;
    snprintf(ep.duracao, sizeof ep.duracao, "%s", durEp);
    cat_definir_episodios(0, &ep, 1);
  }
  nTrakt = nVisto = 0;
  player_abrir(0, NULL);
  if (durEp) player_definir_episodio(1, 1);
  dur = d;
  player_definir_fonte(fonte);
  quadro();
  // Two frames: the first may fetch the saved point (resume); after that the
  // position is the one the person actually watched.
  // Playback stays real, sampled once per second.
  for (int i = 0; i < (int)p; i++) { agoraMono += 1; pos += 1; quadro(); }
  pos = p; quadro(); quadro();
  player_encerrar();
}

// Film without timing (only the playback proof decides), with the source already
// open and the saved point (`progresso`, in %) resumed.
static void sessao(const char *imdb, int progresso, double d) {
  CatItem c = {0};
  strcpy(c.imdb, imdb); strcpy(c.tipo, "movie"); c.progresso = progresso;
  cat_definir(&c, 1); nTrakt = nVisto = 0; dur = d; creditos = 0;
  player_abrir(0, fonte); quadro(); quadro();
}
// `seg` segundos de relogio tocando a `vel` vezes a velocidade normal.
static void tocar(int seg, double vel) {
  for (int i = 0; i < seg; i++) { agoraMono += 1; pos += vel; quadro(); }
}

static void actionKey(Uint32 type, SDL_Keycode key, int repeat) {
  SDL_Event event = {0};
  event.type = type; event.key.keysym.sym = key; event.key.repeat = repeat;
  player_evento(&event);
}
static void testarRestartReload(void) {
  for (int pause = 0; pause < 2; pause++) {
    sessao(pause ? "tt90000563" : "tt90000562", 0, 1800);
    pos = 240; quadro();
    if (pause) {
      actionKey(SDL_KEYDOWN, SDLK_PAUSE, 0);
      actionKey(SDL_KEYUP, SDLK_PAUSE, 0);
    }
    assert(pausado == pause);
    // The first transport action after movie Play is Restart, reached normally.
    actionKey(SDL_KEYDOWN, SDLK_RIGHT, 0);
    actionKey(SDL_KEYUP, SDLK_RIGHT, 0);
    int seeks = nBuscas, opens = nAberturas;
    actionKey(SDL_KEYDOWN, SDLK_RETURN, 0);
    assert(nBuscas == seeks + 1 && pos == 0);
    assert(pausado == pause && !strcmp(urlAtual, fonte) && nAberturas == opens);
    assert(!player_pediu_recarregar());
    actionKey(SDL_KEYDOWN, SDLK_RETURN, 0);
    actionKey(SDL_KEYDOWN, SDLK_RETURN, 1);
    assert(nBuscas == seeks + 1); // a held key restarts only once
    actionKey(SDL_KEYUP, SDLK_RETURN, 0);
    player_encerrar();
  }

  sessao("tt90000564", 0, 1800);
  pos = 175; quadro();
  unsigned token = player_recarregar_contexto();
  int seeks = nBuscas, opens = nAberturas;
  assert(token && player_recarregar_fonte(token));
  assert(player_pediu_recarregar() && !player_pediu_recarregar());
  assert(pos == 175 && nBuscas == seeks && nAberturas == opens && !strcmp(urlAtual, fonte));
  player_voltar_a_esperar();
  assert(!player_recarregar_contexto() && !player_recarregar_fonte(token));
  player_definir_fonte(fonte); quadro(); quadro();
  unsigned replacement = player_recarregar_contexto();
  assert(replacement && replacement != token && !player_recarregar_fonte(token));
  player_encerrar();
  assert(!player_recarregar_contexto());
  puts("player playback actions: PASS (Restart seek/pause, held key, Reload source ownership)");
}
int main(void) {
  assert(SDL_Init(SDL_INIT_TIMER) == 0); dados_iniciar(""); ling_local_legenda("none");

  // A REGRA (#205): chegou = tocado+3 >= 90% do trecho base->saida; visto =
  // fim, chegou e base+tocado >= 120 s.
  { int chegou;
    assert(!player_regra_visto(0, 70, 70, 1, &chegou) && chegou);            // S1: curto
    assert(!player_regra_visto(2295, 5, 2400, 1, &chegou) && !chegou);       // S2: seek
    assert(player_regra_visto(2295, 105, 2400, 1, &chegou) && chegou);       // S4
    assert(player_regra_visto(5700, 90, 5790, 1, &chegou) && chegou);        // S5
    assert(!player_regra_visto(2295, 105, 2400, 0, &chegou) && chegou);      // sem fim
    player_regra_visto(0, 897, 1000, 0, &chegou); assert(chegou);
    player_regra_visto(0, 896, 1000, 0, &chegou); assert(!chegou);
    assert(!player_regra_visto(0, 1110, 1260, 1, &chegou));                  // pulo nao somado
    assert(player_regra_visto(0, 1260, 1260, 1, &chegou)); }

  // No timing: source ready at the last position, without real playback.
  // Before: fecharSessao rounds 69/129 and calls ALL the destinations.
  CatItem semMeta = {0};
  strcpy(semMeta.imdb, "tt90000001"); strcpy(semMeta.tipo, "movie");
  cat_definir(&semMeta, 1); dur = 129.036;
  player_abrir(0, fonte); quadro(); pos = 69; quadro();
  player_encerrar();
  assert(nTrakt == 0 && nVisto == 0 && cat_item(0)->progresso == 0);

  // (1) THE #205 REPORT, film: meta says 1 h 46 min, the pipeline (the trailer's
  // READY) says 129 s, the person watches 69 s and exits. The old rule: 69 >=
  // 129-60 and 69 >= 129/2: COMPLETED. It must not complete: 69 s are not 90% of
  // 106 minutes.
  abrir(1, "tt22687790", "2023 · 1 h 46 min", NULL, 129.036, 69.0);
  assert(nTrakt == 0);                   // nenhum scrobble, nem pause
  assert(nVisto == 0);                   // nem Simkl, nem conta
  assert(cat_item(0)->progresso == 0);   // 69/129 = 53% de mentira, nada.

  // (2) THE SAME SESSION, the longer stay: it went PAST the false duration. Any exit
  // after 69 s completed it: watching 2 min of a 106 min film is not watching it.
  abrir(1, "tt22687791", "1 h 46 min", NULL, 129.036, 130.0);
  assert(nTrakt == 0 && nVisto == 0 && cat_item(0)->progresso == 0);

  // (3) THE EPISODE from #385, with timing in the list: the same late READY.
  // Completion was already held back by the suspicious duration, but the PROGRESS
  // was recorded with the trailer's duration (69 s of 129 = 53% of the episode).
  abrir(0, "tt22687792", NULL, "43 min", 129.036, 69.0);
  assert(nTrakt == 0 && nVisto == 0);
  assert(vistoep_estado("tt22687792", 1, 1) != 1);   // sem o check local
  assert(cat_item(0)->progresso == 0);

  // (4) POSITIVE CONTROL, film watched for real to the end: the pipeline's duration
  // matches the meta. It must keep marking on every destination.
  abrir(1, "tt22687793", "1 h 46 min", NULL, 6357.0, 6300.0);
  assert(nTrakt == 1 && nVisto == 1);
  assert(cat_item(0)->progresso == 100);

  // (5) CONTROLE POSITIVO, episodio ate o fim.
  abrir(0, "tt22687794", NULL, "43 min", 2580.0, 2525.0);
  assert(nTrakt == 1);
  assert(vistoep_estado("tt22687794", 1, 1) == 1);
  assert(cat_item(0)->progresso == 100);

  // (6) CONTROL: real film abandoned at the start: REAL progress recorded, progress
  // scrobble (pause) sent, nothing marked as watched.
  abrir(1, "tt22687795", "1 h 46 min", NULL, 6357.0, 200.0);
  assert(nTrakt == 1 && nVisto == 0);
  assert(cat_item(0)->progresso > 0 && cat_item(0)->progresso < 10);

  // Seeking to the end is not watched time, even with the right timing.
  semMeta.progresso = 0; strcpy(semMeta.imdb, "tt90000002");
  cat_definir(&semMeta, 1); nTrakt = nVisto = 0; dur = 2580;
  player_abrir(0, fonte); quadro(); agoraMono += 200; pos = 2525; quadro();
  player_encerrar();
  assert(nTrakt == 0 && nVisto == 0 && cat_item(0)->progresso == 0);

  // A trailer replaces the pipeline of a main session still open. It goes through the
  // REAL trailer_abrir; when the session closes it must not copy its end.
  strcpy(semMeta.imdb, "tt90000003"); cat_definir(&semMeta, 1);
  player_abrir(0, fonte); quadro();
  for (int i = 0; i < 130; i++) { agoraMono += 1; pos += 1; quadro(); }
  dur = 180;
  trailer_abrir("https://example.invalid/trailer.mp4", (GfxRect){0,0,100,100}, 0, 0);
  assert(trailer_aberto());
  pos = 180; quadro(); player_encerrar();
  assert(nTrakt == 0 && nVisto == 0 && cat_item(0)->progresso == 0);
  trailer_fechar();

  // Native trailer ends, closes and leaves the old values in the pipeline. The session
  // lost its source; even restoring the URL does not recover its proof.
  strcpy(semMeta.imdb, "tt90000005"); cat_definir(&semMeta, 1); dur = 2580;
  player_abrir(0, fonte); quadro();
  for (int i = 0; i < 2400; i++) { agoraMono += 1; pos += 1; quadro(); }
  trailer_abrir(fonte, (GfxRect){0,0,100,100}, 0, 0);
  dur = pos = 180; terminou = 1;
  trailer_atualizar(SDL_GetTicks()); assert(!trailer_aberto());
  quadro(); player_encerrar();
  assert(nTrakt == 0 && nVisto == 0 && cat_item(0)->progresso == 0);

  // Pausa e buffer nao contam.
  strcpy(semMeta.imdb, "tt90000004"); cat_definir(&semMeta, 1); dur = 2580;
  player_abrir(0, fonte); quadro();
  video_pausar(1);
  for (int i = 0; i < 180; i++) { agoraMono += 1; quadro(); }
  video_pausar(0); buffer = 1;
  for (int i = 0; i < 180; i++) { agoraMono += 1; pos += 1; quadro(); }
  buffer = 0; pos = 2525; quadro(); player_encerrar();
  assert(nTrakt == 0 && nVisto == 0 && cat_item(0)->progresso == 0);

  // Samples in 200 ms steps at 60 fps: do not lose 95% of the real time.
  strcpy(semMeta.imdb, "tt90000006"); cat_definir(&semMeta, 1); dur = 180;
  player_abrir(0, fonte); quadro(); quadro();
  for (int i = 1; i <= 170 * 60; i++) {
    agoraMono += 1.0 / 60.0; pos = (i / 12) * 0.2; quadro();
  }
  player_encerrar();
  assert(nTrakt == 1 && nVisto == 1 && cat_item(0)->progresso == 100);

  // No source (prepare/pre-fetch): the video is from a trailer, not the player.
  nTrakt = nVisto = 0; strcpy(semMeta.imdb, "tt90000007"); cat_definir(&semMeta, 1);
  player_abrir(0, NULL); dur = 180;
  trailer_abrir(fonte, (GfxRect){0,0,100,100}, 0, 0);
  for (int i = 0; i < 180; i++) { agoraMono += 1; pos += 1; quadro(); }
  player_encerrar(); trailer_fechar();
  assert(nTrakt == 0 && nVisto == 0 && cat_item(0)->progresso == 0);

  // Regression without catalogue: 69 s real with a false 129 s duration does not complete.
  abrir(1, "tt90000008", NULL, NULL, 129.036, 69);
  assert(nTrakt == 1 && nVisto == 0 && cat_item(0)->progresso < 90);

  // --- #205 MUST NOT REGRESS #100 (second review) -----------------------
  //
  // The proof required 90% of the DURATION in wall-clock time. Whoever watched
  // everything and left by the way the app itself offers fell below that.

  // Aceitar o proximo no marcador de creditos: 2400 s de 2700 = 88,9%.
  sessao("tt90000010", 0, 2700); creditos = 2400;
  tocar(2400, 1); player_encerrar();
  assert(nTrakt == 1 && nVisto == 1 && cat_item(0)->progresso == 100);
  assert(tkPos == tkDur && tkAssistiu);

  // Opening of 90 s skipped, exit 60 s before the end of a 22 min episode.
  sessao("tt90000011", 0, 1320);
  tocar(30, 1); pos += 90; quadro(); tocar(1140, 1); player_encerrar();
  assert(nTrakt == 1 && nVisto == 1 && cat_item(0)->progresso == 100);

  // 1,5x: o relogio anda 1684 s, a midia tocada sao 2526 s.
  sessao("tt90000012", 0, 2580);
  tocar(1684, 1.5); player_encerrar();
  assert(nTrakt == 1 && nVisto == 1 && cat_item(0)->progresso == 100);

  // Resume at 60% and the rest watched: the new load must not cost the watched mark.
  sessao("tt90000013", 60, 6000); assert(pos == 3600);
  tocar(2350, 1); player_encerrar();
  assert(nTrakt == 1 && nVisto == 1 && cat_item(0)->progresso == 100);

  // The same, exiting 100 s before the end (the review's scenario). PARITY WITH THE
  // OFFICIAL NUVIOTV: 98% passes 90% (WatchProgress.isCompleted): watched, and the
  // Trakt/Simkl receive the completion stop.
  sessao("tt90000014", 60, 6000);
  tocar(2300, 1); player_encerrar();
  assert(nTrakt == 1 && nVisto == 1 && cat_item(0)->progresso == 100);
  assert(tkPos == tkDur && tkAssistiu);

  // SEEK TO THE END (C9 log, Dexter S1E2): 99 s played, seek, another 34 s, exit 19 s
  // before the end. PARITY WITH THE OFFICIAL NUVIOTV: completion is by POSITION (99%),
  // even after a seek: watched, and the completion stop.
  sessao("tt90000015", 0, 2843);
  tocar(99, 1); pos = 2790; quadro(); tocar(34, 1); player_encerrar();
  assert(nVisto == 1 && cat_item(0)->progresso == 100);
  assert(nTrakt == 1 && tkPos == tkDur && tkAssistiu);

  // RESUME NEAR THE END (third review): 85% of 2700 s, plus 285 s up to the credits
  // at 2580 s, and accepts the next one. The proof took half of the way to the END
  // OF THE FILE (202.5 s) without counting the tail: it recorded 96% and Trakt got
  // no stop. The tail only counts after 120 real seconds (sixth review).
  sessao("tt90000016", 85, 2700); creditos = 2580; assert(pos == 2295);
  tocar(285, 1); player_encerrar();
  assert(nTrakt == 1 && nVisto == 1 && cat_item(0)->progresso == 100);
  assert(tkPos == tkDur);
  // The same resume, seeking to the end (98.7%): parity with the official, watched by
  // position.
  sessao("tt90000017", 85, 2700); creditos = 2400;
  tocar(10, 1); pos = 2660; quadro(); tocar(5, 1); player_encerrar();
  assert(nVisto == 1 && cat_item(0)->progresso == 100 && tkPos == tkDur);

  // No timing, false 129 s duration, 70 s real: the rest up to the end (59 s) must not
  // be credited as watched: it recorded 100% and watched.
  creditos = 0; abrir(1, "tt90000018", NULL, NULL, 129.036, 70);
  assert(nVisto == 0 && cat_item(0)->progresso < 90);
  assert(!tkAssistiu);

  // Resume at 85% of 2700 s, 5 s played and seek straight to the credits at 2400 s:
  // the 300 s left over do not become proof of 5 s watched.
  sessao("tt90000019", 85, 2700); creditos = 2400;
  tocar(5, 1); pos = 2400; quadro(); player_encerrar();
  assert(nVisto == 0 && cat_item(0)->progresso < 100);
  assert(tkPos < tkDur && !tkAssistiu && prog_tocou("tt90000019") == 0);

  // Film with no history: 133 s played, seek and exit at 2824/2843 s (99%). PARITY
  // WITH THE OFFICIAL NUVIOTV: completed by POSITION: watched, 100% and the completion
  // stop, even though the end was reached by a seek.
  sessao("tt90000020", 0, 2843);
  tocar(133, 1); pos = 2824; quadro(); player_encerrar();
  assert(nVisto == 1 && cat_item(0)->progresso == 100 && cat_visto(cat_item(0)));
  assert(nTrakt == 1 && tkPos == tkDur && tkAssistiu);

  // THE BADGE WITHOUT PROOF remains a catalogue rule: a record at 99% that was NOT
  // reached by playing (coming from another source) does not light the watched mark,
  // not even after restarting the app or switching profile and coming back.
  assert(prog_gravar_local("tt90000029", 0, 0, 2824, 2843, 0));
  prog_invalidar();
  { CatItem c = {0}; strcpy(c.imdb, "tt90000029"); strcpy(c.tipo, "movie");
    c.progresso = 99; cat_definir(&c, 1); }
  assert(cat_historico_estado_id("tt90000029", "movie") < 0 && !cat_visto(cat_item(0)));
  perfis_definir_ativo(2); prog_invalidar(); assert(prog_tocou("tt90000029") == -1);
  perfis_definir_ativo(1); prog_invalidar();
  assert(!cat_visto(cat_item(0)) && prog_tocou("tt90000029") == 0);
  { ProgRegistro r; assert(prog_por_chave("tt90000029", &r) && r.posSeg == 2824); }

  // No timing, resume at 1% of the false 129.036 s duration, 70 s real, and exit: the
  // tail (57 s) completed the 120 s minimum: 100%, watched and stop. The proof is only
  // the real seconds played.
  sessao("tt90000021", 1, 129.036);
  tocar(70, 1); player_encerrar();
  assert(nVisto == 0 && cat_item(0)->progresso < 90);
  assert(tkPos < tkDur && !tkAssistiu);

  // STOP NEAR THE END AND FINISH LATER (seventh review): the proof is the recorded
  // sum. 85% of 2700 s watched in one session; in another, after restarting, the
  // resume plays 105 s up to the credits and completes.
  sessao("tt90000022", 0, 2700); creditos = 2400; tocar(2295, 1); player_encerrar();
  assert(nVisto == 0 && cat_item(0)->progresso == 85);
  prog_invalidar();
  sessao("tt90000022", 85, 2700); creditos = 2400; assert(pos == 2295);
  tocar(105, 1); player_encerrar();
  assert(nTrakt == 1 && nVisto == 1 && cat_item(0)->progresso == 100 && tkPos == tkDur);

  // 95% of 6000 s watched, exiting before the credits (marker at 5790 s). PARITY WITH
  // THE OFFICIAL NUVIOTV: >= 90% already completes in the FIRST session.
  sessao("tt90000023", 0, 6000); creditos = 5790; tocar(5700, 1); player_encerrar();
  assert(nTrakt == 1 && nVisto == 1 && cat_item(0)->progresso == 100 && tkPos == tkDur);

  // S1 WITH A RECORD: 133 s real of 2843 s recorded in one session; in the next, the
  // trailer's READY (129 s) becomes the duration and 70 s real reach the "end". The
  // 2843 s base does not hold against 129 s: only the 70 s count.
  sessao("tt90000024", 0, 2843); tocar(133, 1); player_encerrar();
  assert(prog_tocou("tt90000024") == 1);
  { int pct = cat_item(0)->progresso;
    sessao("tt90000024", pct, 129.036); }
  tocar(70, 1); player_encerrar();
  assert(nVisto == 0 && !tkAssistiu && cat_item(0)->progresso < 90);

  // S7: a record without the bit (a 10-column line, or one coming from the server) is
  // a reliable base: S4 and S5 keep marking.
  assert(prog_gravar_local("tt90000027", 0, 0, 2295, 2700, -1));
  sessao("tt90000027", 85, 2700); creditos = 2400; assert(pos == 2295);
  tocar(105, 1); player_encerrar();
  assert(nVisto == 1 && tkAssistiu && prog_tocou("tt90000027") == 1);
  assert(prog_gravar_local("tt90000028", 0, 0, 5700, 6000, -1));
  concluido = 98; sessao("tt90000028", 95, 6000); creditos = 5790; assert(pos == 5700);
  tocar(90, 1); player_encerrar(); concluido = 90;
  assert(nVisto == 1 && tkAssistiu);

  // S8: suspend and resume ("Keep the video ready") twice. The suspension records the
  // progress; the base stays the one from the opening, and the seconds already played
  // are not counted again. Base 600 s played; 510 s played and seek to the end (1250
  // of 1300 s, 96%): parity with the official, completed by position.
  sessao("tt90000025", 0, 1300); tocar(600, 1); player_encerrar();
  assert(prog_tocou("tt90000025") == 1 && cat_item(0)->progresso == 46);
  sessao("tt90000025", 46, 1300); assert(pos == 598);
  manter = 1;
  for (int k = 0; k < 2; k++) {
    tocar(170, 1);
    player_preparar_retencao(); assert(player_suspender());
    assert(player_retomar_retido("tt90000025", 0, 0));
    video_pausar(0);
  }
  tocar(170, 1); pos = 1250; quadro(); player_encerrar(); manter = 0;
  assert(nVisto == 1 && tkAssistiu && prog_tocou("tt90000025") == 1);

  // The OFFICIAL SKIP of the opening counts as played: 30 s, skips 150 s on its own
  // (#329) and plays to the end. Without the skip credit, 21 s would be missing from the 90%.
  sessao("tt90000026", 0, 1320); pularAbertura = 1;
  { IntroTrecho t = {30, 180, INTRO_ABERTURA}; intro_definir_capitulos(&t, 1); }
  tocar(30, 1); quadro(); assert(pos > 180);
  tocar(1080, 1); player_encerrar(); pularAbertura = 0;
  intro_definir_capitulos(NULL, 0);
  assert(nVisto == 1 && tkAssistiu);

  // #379: EOF leaves the film or the last episode, never the pause or the channel.
  for (int caso = 0; caso < 4; caso++) {
    CatItem c = {0}; CatEp eps[2] = {{0}};
    strcpy(c.imdb, "tt90000379");
    strcpy(c.tipo, caso == 0 ? "movie" : caso == 3 ? "channel" : "series");
    cat_definir(&c, 1);
    eps[0].temporada = eps[0].episodio = 1;
    eps[1].temporada = 1; eps[1].episodio = 2;
    if (caso == 1 || caso == 2) cat_definir_episodios(0, eps, caso == 2 ? 2 : 1);
    dur = 3600; player_abrir(0, fonte);
    if (caso == 1 || caso == 2) player_definir_episodio(1, 1);
    quadro(); quadro();
    pos = 3599; pausado = 1; quadro();
    assert(!player_quer_sair()); // pause on the last second is not EOF
    terminou = 1; quadro();
    assert(player_quer_sair() == (caso < 2));
    if (caso < 2) {
      for (int i = 0; i < 120 && player_aberto(); i++) quadro();
      assert(!player_aberto() && player_quer_sair());
      assert(!player_suspender()); // EOF does not keep the decoder for resume
    }
    player_encerrar();
    assert(!video_ativo());
  }

  // Trailer EOF while the title waits for a source does not ask to exit.
  player_abrir(0, NULL);
  trailer_abrir(fonte, (GfxRect){0,0,100,100}, 0, 0);
  terminou = 1; quadro();
  assert(!player_quer_sair());
  player_encerrar(); trailer_fechar();

  // KEEP WATCHING DURING THE SESSION (the report: ~16% watched, seek to ~94%). Before,
  // the point only went to the record on EXIT; now it goes ~0.7 s after releasing the
  // seek (scheduleProgressSyncAfterSeek from the official) and on pausing, without
  // waiting for Back.
  sessao("tt90000030", 0, 1449);
  tocar(232, 1);
  { ProgRegistro r;
    player_shot_buscando(1); quadro();
    pos = 1364; player_shot_buscando(0);
    for (int i = 0; i < 20; i++) quadro();   // 0,32 s: debounce ainda armado
    assert(!prog_por_chave("tt90000030", &r) || r.posSeg < 1300);
    for (int i = 0; i < 40; i++) quadro();   // passou dos 0,7 s
    assert(prog_por_chave("tt90000030", &r) && fabs(r.posSeg - 1364) < 1.0);
    // Pause records the point (>= 5 s after the last one).
    tocar(10, 1);
    { SDL_Event e = {0}; e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_PAUSE; player_evento(&e); }
    quadro(); quadro();
    assert(prog_por_chave("tt90000030", &r) && fabs(r.posSeg - 1374) < 1.0); }
  player_encerrar();
  assert(nVisto == 1 && cat_item(0)->progresso == 100);   // 95%: concluido na saida

  // Credits beyond the reported duration disprove percentage completion.
  sessao("tt90000032", 0, 536); creditos = 1335;
  tocar(500, 1);
  { SDL_Event e = {0}; e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_PAUSE; player_evento(&e); }
  quadro(); quadro();
  assert(cat_item(0)->progresso == 93 && !cat_visto(cat_item(0)));
  assert(prog_tocou("tt90000032") == 0);
  player_encerrar();
  assert(nVisto == 0 && nTrakt == 0 && cat_item(0)->progresso == 93);
  assert(!cat_visto(cat_item(0)) && prog_tocou("tt90000032") == 0);
  // Reconstruct the catalogue from the saved record, as after a reload.
  { ProgRegistro r;
    assert(prog_por_chave("tt90000032", &r) && r.tocou == 0);
    CatItem c = {0};
    strcpy(c.imdb, "tt90000032"); strcpy(c.tipo, "movie");
    c.progresso = (int)(100.0 * r.posSeg / r.durSeg);
    cat_definir(&c, 1);
    assert(c.progresso == 93 && !cat_visto(cat_item(0))); }

  // A pause during buffering must persist once buffering clears, before exit.
  sessao("tt90000031", 0, 1449);
  tocar(232, 1);
  buffer = 1; quadro();
  { SDL_Event e = {0}; e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_PAUSE; player_evento(&e); }
  quadro();
  buffer = 0; quadro(); quadro();
  { ProgRegistro r;
    assert(prog_por_chave("tt90000031", &r) && fabs(r.posSeg - 232) < 1.0); }
  player_encerrar();

  testarRestartReload();

  puts("PASS: trailer, pausa, buffer e seek sem reproducao nao marcam; >= 90% pela posicao conclui (oficial)");
  return 0;
}
