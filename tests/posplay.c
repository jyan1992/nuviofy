// THE NEXT EPISODE CARD, from OK until the request reaches the router.
//
// Issue #14: "the next episode notice appears, I press OK, and the next one does not
// start". The report came with a video, and in the video the card does NOT EVEN DISAPPEAR: it stays
// on screen after OK. This test covers the whole path that app.c consumes:
// posplay_evento -> posplay_pediu_episodio.
#include "posplay.h"
#include "nvtmp.h"
#include "catalogo.h"
#include "player.h"
#include "ajustes.h"
#include "vistoep.h"
#include "intro.h"
#include "descoberta.h"
#include "extras.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include "../src/posplay.c"

static Uint32 dedoAgora556 = 50000;
static Uint32 relogioDedo556(void) { return dedoAgora556; }
static void entregarDedo556(const SDL_Event *e) { (void)posplay_evento(e); }

static int tecla(int k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  return posplay_evento(&e);
}

// STABLE DURATION (#115): the panel only decides after the duration has stayed still for
// a few seconds. The cases below fake that time with ten frames of 1 s
// at the start of the title, where nothing can go up.
static void aquecer(double dur, int ehSerie) {
  int i;
  for (i = 0; i < 10; i++) posplay_atualizar(1.0f, 500, 0.0, dur, ehSerie, 0, 0);
}

// THE FILM DECISION, through the log line (see the long note in main: without related titles,
// posplay_visivel() would say "no" in every case). It runs one frame with the output redirected and says whether
// "[posplay] relacionados em" came out.
static int quadroFilmeDecide(float dt, double pos, double dur) {
  char linha[256];
  FILE *f;
  int decidiu = 0, salvo, arq;
  fflush(stdout);
  salvo = dup(fileno(stdout));
  arq = open(nvt("/nuvio-posplay-log.txt"), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (arq >= 0) {
    dup2(arq, fileno(stdout));
    close(arq);
    posplay_atualizar(dt, 1000, pos, dur, 0, 0, 0);
    fflush(stdout);
    dup2(salvo, fileno(stdout));
  }
  close(salvo);
  f = fopen(nvt("/nuvio-posplay-log.txt"), "r");
  if (f) {
    while (fgets(linha, sizeof linha, f))
      if (strstr(linha, "[posplay] relacionados em")) decidiu = 1;
    fclose(f);
  }
  remove(nvt("/nuvio-posplay-log.txt"));
  return decidiu;
}

// Leaves the panel up with the series at T5E3, whose next one is T5E4.
static void abrirPainel(void) {
  posplay_fechar();
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3000.0, 3600.0, 1, 0, 1);
  assert(posplay_visivel());
}

int main(void) {
  CatItem c = { 0 };
  CatEp eps[10] = { 0 };
  int i, t = 0, e = 0;

  snprintf(c.tipo, sizeof c.tipo, "series");
  snprintf(c.titulo, sizeof c.titulo, "Game of Thrones");
  snprintf(c.imdb, sizeof c.imdb, "tt0944947");
  c.temporada = 5; c.episodio = 3;      // what is playing
  cat_definir(&c, 1);
  for (i = 0; i < 10; i++) {
    eps[i].temporada = 5; eps[i].episodio = i + 1;
    snprintf(eps[i].nome, sizeof eps[i].nome, "Episodio %d", i + 1);
  }
  cat_definir_episodios(0, eps, 10);
  assert(cat_n_episodios(0) == 10);

  // 1. OK ARMA O PEDIDO. E o issue #14: posplay_evento gravava pedT/pedE e
  //    chamava posplay_fechar em seguida, que zerava os dois.
  abrirPainel();
  assert(tecla(SDLK_RETURN) == 1);
  assert(!posplay_visivel());
  assert(posplay_pediu_episodio(&t, &e));
  assert(t == 5 && e == 4);
  assert(!posplay_pediu_episodio(&t, &e));   // consumed only once
  puts("ok  OK arma o proximo episodio");

  // 2. AND THE CARD DOES NOT COME BACK. Without marking it dismissed, the condition to appear
  //    stays true and the panel reopens on the next frame, which is
  //    exactly what the video of the report shows.
  posplay_atualizar(0.016f, 1016, 3016.0, 3600.0, 1, 0, 1);
  assert(!posplay_visivel());
  puts("ok  o cartao nao reabre depois do OK");

  // 3. BACK stays on the episode: dismisses without requesting anything.
  posplay_fechar();
  abrirPainel();
  assert(tecla(SDLK_AC_BACK) == 1);
  assert(!posplay_visivel() && !posplay_pediu_episodio(&t, &e));
  posplay_atualizar(0.016f, 1016, 3016.0, 3600.0, 1, 0, 1);
  assert(!posplay_visivel());
  puts("ok  Voltar dispensa sem pedir episodio");

  // 4. DOWN gives back the controls (2) and also does not request anything.
  posplay_fechar();
  abrirPainel();
  assert(tecla(SDLK_DOWN) == 2);
  assert(!posplay_visivel() && !posplay_pediu_episodio(&t, &e));
  puts("ok  Baixo devolve o player sem pedir episodio");

  // Owner #256: factory default waits for OK, even at the end.
  assert(!ajustes_proximo_auto() && ajustes_proximo_contagem() == 5);
  posplay_fechar();
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
  posplay_atualizar(0.016f, 10000, 3600.0, 3600.0, 1, 0, 1);
  assert(posplay_visivel() && !posplay_pediu_episodio(&t, &e));
  ajustes_shot_valor("proximoAutoLocal", 0); // Enable for countdown cases below.

  // 4b. 2.0.3, SAMSUNG: THE SUBTITLE FOLLOWS THE CARD. It was raised by ofertaProximo()
  //     (the WINDOW, true until the end of the episode) and stayed in the middle of the screen
  //     after the card disappeared. Now it rises only with the card ON SCREEN and goes back on the frame
  //     where it disappears: Back, Down, OK, countdown.
  { const float normal = 1000.0f;
    int tec[3] = { SDLK_AC_BACK, SDLK_DOWN, SDLK_RETURN }, k;
    for (k = 0; k < 3; k++) {
      posplay_fechar();
      abrirPainel();
      assert(posplay_sobre_video());
      assert(player_base_legenda(normal, posplay_sobre_video()) == 690.0f);
      tecla(tec[k]);
      posplay_pediu_episodio(&t, &e);
      // a janela continua aberta (janelaSerie = 1) nos quadros seguintes
      posplay_atualizar(0.016f, 1016, 3016.0, 3600.0, 1, 0, 1);
      posplay_atualizar(0.016f, 1032, 3032.0, 3600.0, 1, 0, 1);
      assert(!posplay_sobre_video());
      assert(player_base_legenda(normal, posplay_sobre_video()) == normal);
    }
    // Contagem encerrada: o cartao some e a legenda desce junto.
    posplay_fechar();
    aquecer(3600.0, 1);
    posplay_atualizar(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
    assert(player_base_legenda(normal, posplay_sobre_video()) == 690.0f);
    posplay_atualizar(0.016f, 1000 + 3100, 3600.0, 3600.0, 1, 0, 1);
    assert(player_base_legenda(normal, posplay_sobre_video()) == normal);
    posplay_pediu_episodio(&t, &e);
    posplay_fechar();
  }
  puts("ok  2.0.3: a legenda sobe com o cartao e desce no quadro em que ele some");

  // 5. FINAL COUNTDOWN. The header "A seguir em %d s", the 5 s constant and the block
  //    that consumes `fecharEm` existed from the start; the line that arms the clock was missing, so the
  //    panel stayed on "A seguir" forever and nothing started by itself. In the video of the report
  //    that is what you see.
  posplay_fechar();
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);   // faltam 3 s
  assert(posplay_visivel());
  posplay_atualizar(0.016f, 1000 + 3100, 3600.0, 3600.0, 1, 0, 1);
  assert(!posplay_visivel());
  assert(posplay_pediu_episodio(&t, &e) && t == 5 && e == 4);
  puts("ok  a contagem final toca o proximo sozinha");

  // Stepping back during the countdown cancels without removing the manual card. Even a step back that
  // stays in the final window cannot re-arm the old clock.
  posplay_fechar();
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
  posplay_recuar();
  posplay_atualizar(0.016f, 6000, 3596.0, 3600.0, 1, 0, 1);
  posplay_atualizar(0.016f, 11000, 3600.0, 3600.0, 1, 0, 1);
  assert(posplay_visivel() && !posplay_pediu_episodio(&t, &e));
  puts("ok  recuo cancela a contagem e nao a rearma na mesma janela");

  // Leaving the window releases a new pass through the end, and so does another title.
  posplay_atualizar(0.016f, 12000, 3000.0, 3600.0, 1, 0, 0);
  posplay_atualizar(0.016f, 13000, 3597.0, 3600.0, 1, 0, 1);
  posplay_atualizar(0.016f, 16100, 3600.0, 3600.0, 1, 0, 1);
  assert(posplay_pediu_episodio(&t, &e) && t == 5 && e == 4);
  posplay_fechar();
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
  posplay_atualizar(0.016f, 4100, 3600.0, 3600.0, 1, 0, 1);
  assert(!posplay_visivel());

  // The router may not have consumed the automatic request yet. Stepping back
  // cancels that already queued request and gives the manual choice back on the card.
  posplay_recuar();
  assert(!posplay_pediu_episodio(&t, &e) && posplay_visivel());
  posplay_atualizar(0.016f, 10000, 3598.0, 3600.0, 1, 0, 1);
  assert(!posplay_pediu_episodio(&t, &e));
  assert(tecla(SDLK_RETURN) == 1);
  posplay_recuar();                    // pedido explicito nao e automatico
  assert(posplay_pediu_episodio(&t, &e) && t == 5 && e == 4);
  assert(!posplay_pediu_episodio(&t, &e));
  puts("ok  recuo cancela Next automatico pendente e preserva o OK manual");

  // 6. OUTSIDE THE WINDOW it arms no countdown at all.
  posplay_fechar();
  posplay_atualizar(0.016f, 1000, 1800.0, 3600.0, 1, 0, 0);
  assert(!posplay_visivel());
  posplay_atualizar(0.016f, 1000 + 9000, 1809.0, 3600.0, 1, 0, 0);
  assert(!posplay_pediu_episodio(&t, &e));
  puts("ok  fora da janela nada e armado");

  // 7. LAST EPISODE: there is no next one, the panel does not come up.
  posplay_fechar();
  { CatItem u = *cat_item(0);
    u.temporada = 5; u.episodio = 10;
    cat_definir(&u, 1);
    cat_definir_episodios(0, eps, 10); }
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
  assert(!posplay_visivel());
  // 2.0.3: janela aberta SEM cartao: a legenda nem sobe.
  assert(player_base_legenda(1000.0f, posplay_sobre_video()) == 1000.0f);
  posplay_atualizar(0.016f, 1000 + 9000, 3600.0, 3600.0, 1, 0, 1);
  assert(!posplay_pediu_episodio(&t, &e));
  puts("ok  ultimo episodio nao oferece proximo");

  // 8. THE PLAYER IS IN CHARGE, not the catalog item. Seen only on the TV:
  //    playing T2E8 with the item still pointing to T2E6 (that is how the
  //    series came in, through "Continue watching"), the panel offered T2E7.
  posplay_fechar();
  { CatItem u = *cat_item(0);
    u.temporada = 5; u.episodio = 2;      // o item ficou para tras
    cat_definir(&u, 1);
    cat_definir_episodios(0, eps, 10); }
  player_abrir(0, NULL);
  player_definir_episodio(5, 8);          // o player esta em T5E8
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3000.0, 3600.0, 1, 0, 1);
  assert(posplay_visivel());
  assert(tecla(SDLK_RETURN) == 1);
  assert(posplay_pediu_episodio(&t, &e));
  assert(t == 5 && e == 9);               // e nao 3, o "proximo" de E2
  puts("ok  o proximo sai do episodio que o player toca");

  // THE FILM PANEL CANNOT COME UP AT THE START. Report: "More Like This
  // appears when the film starts".
  //
  // The credits estimate had a 150 s floor. Without a ceiling, that
  // floor became the rule for anything shorter: at the very ZERO second there was already less
  // left than the window and the panel decided to come up. The same at the initial instant in
  // which the pipeline still reports a small duration.
  //
  // THE ASSERTION IS ABOUT THE LOG LINE, and not about posplay_visivel(). The film
  // path only becomes visible when there are related titles, which come from the network and
  // here are zero, so visibility would say "did not appear" in ALL cases and the test
  // would pass with anything, even with the function turned off. The
  // line "[posplay] relacionados em ..." is printed exactly when the decision
  // fires, which is what this test wants to measure.
  { struct { double dur, pos; int esperado; const char *nome; } casos[] = {
      { 3600.0,    0.0, 0, "filme de 1h no segundo zero" },
      { 3600.0,   30.0, 0, "filme de 1h aos 30 s" },
      {  120.0,    0.0, 0, "video de 2 min no zero — mais curto que o piso" },
      {   80.0,    5.0, 0, "video de 80 s logo no comeco" },
      { 3600.0, 3550.0, 1, "filme de 1h faltando 50 s" },
      // 2.0.3: no marker, fixed time (intro_fim_estimado_filme): 3 min for a film of 1 h or more, 90 s below 1 h, nothing below 10 min.
      {  120.0,  115.0, 0, "video de 2 min faltando 5 s: curto demais" },
      { 3600.0, 3430.0, 1, "filme de 1h faltando 170 s" },
      { 3600.0, 3400.0, 0, "filme de 1h faltando 200 s" },
      { 3000.0, 2915.0, 1, "filme de 50 min faltando 85 s" },
      { 3000.0, 2880.0, 0, "filme de 50 min faltando 120 s" },
    };
    size_t k2;
    for (k2 = 0; k2 < sizeof casos / sizeof casos[0]; k2++) {
      char linha[256] = "";
      FILE *f;
      int decidiu = 0, salvo, arq;
      posplay_fechar();
      aquecer(casos[k2].dur, 0);
      // dup/dup2 and not freopen("/dev/tty"): the test runs in a pipe in
      // testa-tudo.sh, where /dev/tty does not exist; reopening it there would lose the
      // output of the rest of the file, which is what happened in the first version.
      fflush(stdout);
      salvo = dup(fileno(stdout));
      arq = open(nvt("/nuvio-posplay-log.txt"), O_WRONLY | O_CREAT | O_TRUNC, 0600);
      if (arq >= 0) {
        dup2(arq, fileno(stdout));
        close(arq);
        posplay_atualizar(0.016f, 1000, casos[k2].pos, casos[k2].dur, 0, 0, 0);
        fflush(stdout);
        dup2(salvo, fileno(stdout));
      }
      close(salvo);
      f = fopen(nvt("/nuvio-posplay-log.txt"), "r");
      if (f) {
        while (fgets(linha, sizeof linha, f))
          if (strstr(linha, "[posplay] relacionados em")) decidiu = 1;
        fclose(f);
      }
      if (decidiu != casos[k2].esperado) {
        fprintf(stderr, "FALHOU: %s -> decidiu=%d, esperava %d\n",
                casos[k2].nome, decidiu, casos[k2].esperado);
        assert(0);
      }
    }
    remove(nvt("/nuvio-posplay-log.txt"));
    posplay_fechar(); }
  puts("ok  o painel de filme nao sobe no comeco, e ainda sobe no fim");

  // #115, Owlphibia29: "More like this appears too early, at the start of the
  // film". The film's credits marker passed without a check: a "Opening Credits" chapter at 90 s (or an
  // opening credits segment in TheIntroDB) opened the panel at 90 s. The pure rule first.
  { struct { const char *nome; double pos, dur, cred; int esperado; } cf[] = {
      // The defect: a marker at the start. Before this it gave 1.
      { "creditos de abertura aos 90 s, em 95 s",  95.0, 7200.0,   90.0, 0 },
      { "creditos de abertura aos 90 s, em 1 h", 3600.0, 7200.0,   90.0, 0 },
      // A refused marker does not silence the panel: the estimate counts at the end.
      { "marcador recusado, estimativa no fim",  7050.0, 7200.0,   90.0, 1 },
      { "marcador recusado, 200 s do fim",       7000.0, 7200.0,   90.0, 0 },
      // 2.0.3: credits at 15 min from the end of a 3 h film count (film window).
      { "3 h, creditos a 14 min do fim",        9960.0, 10800.0, 9960.0, 1 },
      { "2 h, creditos a 20 min do fim",        6000.0, 7200.0, 6000.0, 0 },
      // A marker in the middle of the film is not a final credit either.
      { "marcador no meio do filme",             3700.0, 7200.0, 3600.0, 0 },
      // Good marker: it rules, and before it nothing goes up (not even the estimate).
      { "marcador aceito, antes dele",           6800.0, 7200.0, 6900.0, 0 },
      { "marcador aceito, chegou nele",          6900.0, 7200.0, 6900.0, 1 },
      // Never before the halfway point, even in a short video where floor and window
      // get mixed up.
      { "video de 30 s aos 10 s",                  10.0,   30.0,    0.0, 0 },
      { "video de 30 s aos 16 s: curto, sem estimativa", 16.0, 30.0, 0.0, 0 },
      { "sem duracao",                              0.0,    0.0,    0.0, 0 },
    };
    size_t k4;
    for (k4 = 0; k4 < sizeof cf / sizeof *cf; k4++) {
      int r = posplay_regra_filme(cf[k4].pos, cf[k4].dur, cf[k4].cred);
      if (r != cf[k4].esperado) {
        fprintf(stderr, "FALHOU: %s -> %d, esperava %d\n",
                cf[k4].nome, r, cf[k4].esperado);
        assert(0);
      }
    } }
  puts("ok  #115: marcador de creditos no comeco do filme e recusado");

  // Film: the scene keeps the compact card over the video, never the posters that
  // push the image back. OK continues the film, without opening another title.
  { CatItem filme = {0};
    const char *titulos[] = {"Relacionado"}, *anos[] = {"2026"}, *posters[] = {""};
    snprintf(filme.imdb, sizeof filme.imdb, "tt0000100");
    snprintf(filme.tipo, sizeof filme.tipo, "movie");
    filme.posCreditos = 1;
    cat_definir(&filme, 1);
    extras_shot_relacionados(titulos, anos, posters, 1);
    posplay_fechar();
    aquecer(7200, 0);
    posplay_atualizar(.016f, 1000, 7100, 7200, 0, 0, 0);
    assert(posplay_visivel() && posplay_sobre_video());
    assert(posplay_teste_foco() == 0);
    assert(tecla(SDLK_RETURN) == 1);
    assert(!posplay_visivel() && posplay_pediu_titulo() < 0);
    posplay_atualizar(.016f, 2000, 7150, 7200, 0, 0, 0);
    assert(!posplay_visivel());
    posplay_atualizar(.016f, 3000, 7200, 7200, 0, 0, 0);
    assert(posplay_visivel() && !posplay_sobre_video());
    assert(tecla(SDLK_RETURN) == 1 && posplay_pediu_titulo() == 0);
    filme.posCreditos = 0;
    cat_definir(&filme, 1);
    posplay_fechar(); aquecer(7200, 0);
    posplay_atualizar(.016f, 1000, 7100, 7200, 0, 0, 0);
    assert(posplay_visivel() && !posplay_sobre_video());
    assert(tecla(SDLK_RETURN) == 1 && posplay_pediu_titulo() == 0);
    extras_shot_relacionados(titulos, anos, posters, 0);
    cat_definir(&c, 1); cat_definir_episodios(0, eps, 10);
    posplay_fechar();
  }
  puts("ok  filme com cena pos-creditos oferece continuar; sem sinal abre relacionado");

  // OK on a related title OUTSIDE the catalog opens the title (seed, like the detail):
  // before, it went through desc_pedir_titulo, a network thread, and nothing opened on the frame.
  { CatItem filme = {0};
    const char *titulos[] = {"Um", "Fora"}, *anos[] = {"2026", "2025"},
               *posters[] = {"", "https://x/p.jpg"};
    snprintf(filme.imdb, sizeof filme.imdb, "tt0000100");
    snprintf(filme.tipo, sizeof filme.tipo, "movie");
    cat_definir(&filme, 1);
    extras_shot_relacionados(titulos, anos, posters, 2);
    posplay_fechar(); aquecer(7200, 0);
    posplay_atualizar(.016f, 1000, 7100, 7200, 0, 0, 0);
    assert(posplay_visivel());
    assert(tecla(SDLK_RIGHT) == 1 && tecla(SDLK_RETURN) == 1);
    assert(!posplay_visivel() && desc_titulo_pronto() >= 0);
    extras_shot_relacionados(titulos, anos, posters, 0);
    cat_definir(&c, 1); cat_definir_episodios(0, eps, 10);
    posplay_fechar();
  }
  puts("ok  OK em relacionado fora do catalogo abre o titulo");

  // #419: TMDB recommendation ("tmdb:<id>") in the post-play opens with the seed we
  // already have, even without IMDb in the catalog and without depending on the immediate /meta.
  { CatItem filme = {0};
    const char *titulos[] = {"Recomendado"}, *anos[] = {"2026"},
               *posters[] = {"https://image.tmdb.org/t/p/w342/rec.jpg"},
               *ids[] = {"tmdb:778"};
    snprintf(filme.imdb, sizeof filme.imdb, "tt0000100");
    snprintf(filme.tipo, sizeof filme.tipo, "movie");
    cat_definir(&filme, 1);
    extras_shot_relacionados_ids(titulos, anos, posters, ids, 1);
    posplay_fechar(); aquecer(7200, 0);
    posplay_atualizar(.016f, 1000, 7100, 7200, 0, 0, 0);
    assert(posplay_visivel());
    assert(tecla(SDLK_RETURN) == 1);
    { int w = 0, k;
      while (desc_titulo_buscando() && w++ < 500) usleep(10 * 1000);
      k = desc_titulo_pronto();
      assert(k >= 0);
      assert(!strcmp(cat_item(k)->imdb, "tmdb:778"));
      assert(cat_item(k)->tmdb == 778);
      assert(!strcmp(cat_item(k)->titulo, "Recomendado")); }
    extras_shot_relacionados(titulos, anos, posters, 0);
    cat_definir(&c, 1); cat_definir_episodios(0, eps, 10);
    posplay_fechar();
  }
  puts("ok  #419: OK em recomendacao tmdb abre com semente");

  // And the PROVISIONAL DURATION: if the pipeline reports 30 s at the first instant,
  // "30 s video at 16 s" above is true for the rule: what holds it back is the
  // requirement of a stable duration. A frame with a new duration decides nothing,
  // neither in the film nor in the series (whose 2 min rule would apply right away).
  posplay_fechar();
  aquecer(7200.0, 0);
  assert(!quadroFilmeDecide(0.5f, 16.0, 30.0));   // duracao mudou agora
  assert(!quadroFilmeDecide(0.5f, 16.5, 30.0));
  // And the lock is not forever: with the duration still, the end decides.
  posplay_fechar();
  aquecer(1200.0, 0);
  assert(quadroFilmeDecide(0.5f, 1150.0, 1200.0));   // 2.0.3: video < 10 min is not estimated; 20 min, 50 s from the end
  posplay_fechar();
  aquecer(3600.0, 1);
  posplay_atualizar(0.5f, 1000, 16.0, 60.0, 1, 0, 1);   // serie: 60 s provisorios
  assert(!posplay_visivel());
  posplay_fechar();
  puts("ok  #115: duracao que acabou de mudar nao abre painel nenhum");

  // O CARTAO DE PROXIMO EPISODIO, issue #34: "the play next option kicks in
  // before the show has got to the credits". A causa era ordem de regras, nao
  // marcador ausente: o marcador era lido e aprovado, e a regra dos 2 minutos
  // logo abaixo dele abria o cartao primeiro em todo episodio cujos creditos
  // comecassem a menos de 120 s do fim — que e a maioria.
  { struct { const char *nome; double pos, dur, cred; int esperado; } cs[] = {
      // 22.5 min with credits at 60 s from the end. At 110 s from the end the old rule
      // already opened the card; the marker says a minute of episode is still missing.
      { "marcador aceito, ainda antes dele",   1240.0, 1350.0, 1290.0, 0 },
      { "marcador aceito, chegou nele",        1290.0, 1350.0, 1290.0, 1 },
      { "marcador aceito, depois dele",        1330.0, 1350.0, 1290.0, 1 },
      // WITHOUT MARKER (2.0.3): FIXED time before the end, never a percentage:
      // 50 s (intro_fim_estimado, it was 40 s until 08/10); it was "the final 2 min".
      { "sem marcador, 40 s finais",           1311.0, 1350.0,    0.0, 1 },
      { "sem marcador, 50 s finais",           1300.0, 1350.0,    0.0, 1 },
      { "sem marcador, 110 s do fim (antes: 2 min)", 1240.0, 1350.0, 0.0, 0 },
      { "sem marcador, 1 h, 39 s do fim",      3561.0, 3600.0,    0.0, 1 },
      { "sem marcador, 1 h, 51 s do fim",      3549.0, 3600.0,    0.0, 0 },
      // SILO T2E6 ON THE OWNER'S TCL (08/10): TheIntroDB marks the credits at
      // 2519 s, the file is 3077 s long and the real credits start ~50 s before the
      // end. The marker is REFUSED (558 s are left) and the card falls back to the fixed estimate:
      // with the marker nothing goes up, in the final 50 s it goes up.
      { "Silo T2E6, no marcador recusado",     2519.0, 3077.0, 2519.0, 0 },
      { "Silo T2E6, 51 s do fim",              3026.0, 3077.0, 2519.0, 0 },
      { "Silo T2E6, 50 s do fim",              3027.0, 3077.0, 2519.0, 1 },
      // Episodio < 10 min: 15 s.
      { "8 min, 15 s finais",                   465.0,  480.0,    0.0, 1 },
      { "8 min, 20 s do fim",                   460.0,  480.0,    0.0, 0 },
      // 22 min with "credits" at 5 min from the end (17:00): the old window (300 s)
      // accepted it; the new one (15% = 198 s) refuses it, and the card would be in the middle of the episode.
      { "22 min, marcador a 5 min do fim",     1020.0, 1320.0, 1020.0, 0 },
      { "22 min, marcador a 3 min do fim",     1140.0, 1320.0, 1140.0, 1 },
      // An absurd marker (credits in the middle of the episode) is REFUSED by the
      // sanity check and must not silence the rule below, otherwise the card would
      // never appear in that episode.
      { "marcador recusado, meio do episodio", 2000.0, 3000.0, 1000.0, 0 },
      { "marcador recusado, fim do episodio",  2951.0, 3000.0, 1000.0, 1 },
      { "marcador recusado, 100 s do fim",     2900.0, 3000.0, 1000.0, 0 },
      // Invalid duration: decides nothing.
      { "sem duracao",                            0.0,    0.0,    0.0, 0 },
      // 2.0.1, casos tirados de log. TCL: "2 min finais: pos 0s de 30s".
      { "30 s informados, segundo zero",          0.0,   30.0,    0.0, 0 },
      { "30 s informados, fim",                  29.0,   30.0,    0.0, 0 },
      // webOS: fonte MP4 com "duration":536033 e creditos em 1335 s.
      { "536 s falsos, marcador adiante",       416.0,  536.0, 1335.0, 0 },
      { "536 s falsos, chegou no marcador",    1335.0,  536.0, 1335.0, 1 },
      // An hour with credits at 369 s from the end: more is left than the window, so the
      // fixed 50 s estimate decides.
      { "1 h, marcador fora da janela",        3231.0, 3600.0, 3231.0, 0 },
      { "1 h, 2 min finais (antes abria)",     3480.0, 3600.0, 3231.0, 0 },
      { "1 h, 40 s finais",                    3560.0, 3600.0, 3231.0, 1 },
    };
    for (size_t k3 = 0; k3 < sizeof cs / sizeof *cs; k3++) {
      int r = player_regra_proximo(cs[k3].pos, cs[k3].dur, cs[k3].cred);
      if (r != cs[k3].esperado) {
        fprintf(stderr, "FALHOU: %s -> %d, esperava %d\n",
                cs[k3].nome, r, cs[k3].esperado);
        assert(0);
      }
    } }
  puts("ok  o cartao de proximo episodio obedece ao marcador de creditos");

  // 2.0.1: a false duration also cannot count the episode as watched.
  assert(!player_regra_concluiu(476.0, 536.0, 1335.0));
  assert( player_regra_concluiu(1335.0, 536.0, 1335.0));
  assert(!player_regra_concluiu(0.0, 30.0, 0.0));
  assert( player_regra_concluiu(1300.0, 1350.0, 0.0));
  assert( player_duracao_suspeita(536.0, 38.0 * 60.0));
  assert(!player_duracao_suspeita(1290.0, 38.0 * 60.0));   // catalogo arredondado
  assert(!player_duracao_suspeita(536.0, 0.0));            // sem minutagem
  assert(!player_duracao_suspeita(200.0, 10.0 * 60.0));    // catalogo curto demais
  puts("ok  duracao falsa nao abre o cartao nem conclui o episodio");

  // #177: the still of the next episode keeps "blur unwatched".
  ajustes_aplicar_blob("{\"features\":{\"layout_settings\":{"
    "\"blur_unwatched_episodes\":{\"type\":\"boolean\",\"value\":false}}}}");
  assert(posplay_desfocar_thumb(0, 5, 4) == 0);            // ajuste desligado
  ajustes_aplicar_blob("{\"features\":{\"layout_settings\":{"
    "\"blur_unwatched_episodes\":{\"type\":\"boolean\",\"value\":true}}}}");
  assert(posplay_desfocar_thumb(0, 5, 4) == 1);            // nao visto: desfoca
  vistoep_definir("tt0944947", 5, 4, 0);
  assert(posplay_desfocar_thumb(0, 5, 4) == 1);            // sabido NAO visto
  vistoep_definir("tt0944947", 5, 4, 1);
  assert(posplay_desfocar_thumb(0, 5, 4) == 0);            // reassistindo: nitido
  puts("ok  o still do proximo episodio obedece a desfocar nao assistidos");

  // Real player window brought forward: same guards/markers as the card.
  player_definir_episodio(5, 3);
  intro_shot_definir(NULL, 0);
  player_shot_estado(1000, 3539, 3600, 1, 0, 0, 0);
  assert(!player_janela_proximo(10));
  player_shot_estado(1000, 3540, 3600, 1, 0, 0, 0);
  assert(player_janela_proximo(10) && !player_janela_proximo(0));
  intro_definir_duracao(3600, 0);
  { IntroTrecho cred = {3500, 3600, INTRO_CREDITOS};
    intro_shot_definir(&cred, 1);
    player_shot_estado(1000, 3489, 3600, 1, 0, 0, 0);
    assert(!player_janela_proximo(10));
    player_shot_estado(1000, 3490, 3600, 1, 0, 0, 0);
    assert(player_janela_proximo(10) && !player_janela_proximo(0));
  }
  intro_shot_definir(NULL, 0);
  puts("ok  prefetch antecipa a janela real em 10 s, com e sem creditos");
  // #470: the countdown starts with the card, for every source the player accepts.
  assert(posplay_contagem(1000, 0, 120.0, 1, 5) == 6000);        // conta ao subir
  assert(posplay_contagem(4999, 0, 120.0, 1, 5) == 9999);        // sem atraso
  assert(posplay_contagem(5000, 0, 120.0, 1, 5) == 10000);       // marcador real: 5 s a partir de agora
  assert(posplay_contagem(5000, 0, 120.0, 1, 5) == 10000);       // mesma janela aceita pelo cartao
  assert(posplay_contagem(60000, 0, 100.0, 1, 5) == 65000);       // estimativa tambem conta
  assert(posplay_contagem(5500, 10000, 100.0, 1, 5) == 10000);   // armed: does not move
  assert(posplay_contagem(5000, 0, 120.0, 0, 5) == 0);           // autoplay desligado: nunca
  assert(posplay_contagem(2000, 0, 3.0, 1, 5) == 5000);          // estimativa, 3 s de episodio: so o fim
  assert(posplay_contagem(2000, 0, -1.0, 1, 5) == 2000);         // went past the end: fires right away
  assert(posplay_contagem(5000, 0, 120, 1, 12) == 17000);
  assert(posplay_contagem(5000, 0, 120, 1, 1) == 6000);
  assert(posplay_contagem(5000, 17000, 100, 0, 12) == 0);
  assert(posplay_contagem(5000, 0, 3, 1, 12) == 8000);
  puts("ok  contagem do proximo episodio: imediata, configuravel, autoplay desligado");

  // Scene after the credits: the card offers to continue, but does not switch the episode
  // while the scene is still running. Without a signal, the old countdown applies.
  { CatItem u = *cat_item(0);
    u.temporada = 5; u.episodio = 3;
    u.posCreditos = desc_tmdb_pos_creditos("{\"keywords\":{\"keywords\":[{\"id\":179431,\"name\":\"aftercreditsstinger\"}]}}");
    assert(u.posCreditos);
    assert(desc_tmdb_pos_creditos("{\"keywords\":{\"keywords\":[{\"id\":179430,\"name\":\"duringcreditsstinger\"}]}}"));
    assert(desc_tmdb_pos_creditos("{\"keywords\":{\"results\":[{\"id\":179431,\"name\":\"aftercreditsstinger\"}]}}"));
    assert(!desc_tmdb_pos_creditos("{\"keywords\":null,\"results\":[{\"id\":179431}]}"));
    assert(!desc_tmdb_pos_creditos("{\"keywords\":null,\"recommendations\":{\"results\":[{\"id\":179431}]}}"));
    assert(!desc_tmdb_pos_creditos("{\"keywords\" : null , \"x\":{\"keywords\":[{\"id\":179430}]}}"));
    assert(!desc_tmdb_pos_creditos("{\"keywords\":{\"keywords\":[{\"id\":1,\"name\":\"credits\"}]}}"));
    cat_definir(&u, 1);
    cat_definir_episodios(0, eps, 10);
    posplay_fechar();
    aquecer(3600.0, 1);
    posplay_atualizar(0.016f, 1000, 3450.0, 3600.0, 1, 0, 1);
    assert(posplay_visivel() && posplay_sobre_video());
    posplay_atualizar(0.016f, 12000, 3470.0, 3600.0, 1, 0, 1);
    assert(posplay_visivel() && !posplay_pediu_episodio(&t, &e));
    assert(tecla(SDLK_RETURN) == 1); // continuar assistindo, nao trocar
    assert(!posplay_visivel() && !posplay_pediu_episodio(&t, &e));
    posplay_atualizar(0.016f, 15000, 3480.0, 3600.0, 1, 0, 1);
    assert(!posplay_visivel());
    posplay_atualizar(0.016f, 16000, 3598.8, 3600.0, 1, 0, 1);   // pipeline stops before 3600
    assert(posplay_visivel() && !posplay_pediu_episodio(&t, &e)); // whole return, counts what is left
    posplay_atualizar(0.016f, 17300, 3600.0, 3600.0, 1, 0, 1);
    assert(!posplay_visivel() && posplay_pediu_episodio(&t, &e) && e == 4);
    posplay_fechar();   // during the scene the person can still go to the next one by hand
    aquecer(3600.0, 1);
    posplay_atualizar(0.016f, 1000, 3450.0, 3600.0, 1, 0, 1);
    assert(posplay_visivel() && posplay_teste_foco() == 0);
    assert(tecla(SDLK_RIGHT) == 1 && posplay_teste_foco() == 1);
    assert(tecla(SDLK_RETURN) == 1);
    assert(!posplay_visivel() && posplay_pediu_episodio(&t, &e) && e == 4);
    posplay_fechar();
    { CatItem dup[2] = { u, u }, velha = u;   // marca chega depois, em todas as fileiras
      dup[0].posCreditos = dup[1].posCreditos = 0;
      cat_definir(dup, 2);
      cat_marcar_pos_creditos(u.imdb, 1);
      assert(cat_item(0)->posCreditos && cat_item(1)->posCreditos);
      velha.posCreditos = 0;
      cat_atualizar_item(1, &velha);
      cat_atualizar_item_sem_abas(0, &velha);
      assert(cat_item(0)->posCreditos && cat_item(1)->posCreditos); }
    u.posCreditos = 0;
    cat_definir(&u, 1);
    cat_definir_episodios(0, eps, 10);
    aquecer(3600.0, 1);
    posplay_atualizar(0.016f, 1000, 3450.0, 3600.0, 1, 0, 1);
    posplay_atualizar(0.016f, 12000, 3470.0, 3600.0, 1, 0, 1);
    posplay_atualizar(0.016f, 18000, 3490.0, 3600.0, 1, 0, 1);
    assert(!posplay_visivel() && posplay_pediu_episodio(&t, &e) && e == 4);
    assert(player_regra_concluiu(3450.0, 3600.0, 3450.0)); // visto segue nos creditos
  }
  puts("ok  cena pos-creditos espera o fim; sem sinal avanca; visto permanece nos creditos");

  // #556: zero e uma temporada real em todos os caminhos de Next.
  {
    CatItem u = {0}; CatEp esp[2] = {{0}};
    strcpy(u.imdb, "tt12409194"); strcpy(u.tipo, "series"); u.episodio = 1;
    esp[0].episodio = 1; esp[1].episodio = 2;
    cat_definir(&u, 1); cat_definir_episodios(0, esp, 2);
    player_abrir(0, NULL); player_definir_episodio(0, 1);
    extras_teste_progresso(u.imdb, 0, 21, 0, 2);
    assert(extras_proximo_episodio(&t, &e) && t == 0 && e == 2);

    posplay_fechar(); aquecer(3600, 1);
    posplay_atualizar(.016f, 1000, 3450, 3600, 1, 0, 1);
    assert(posplay_visivel() && temProximo());
    assert(tecla(SDLK_RETURN) == 1);
    assert(posplay_pediu_episodio(&t, &e) && t == 0 && e == 2);
    assert(!posplay_pediu_episodio(NULL, NULL));

    posplay_fechar(); aquecer(3600, 1);
    posplay_atualizar(.016f, 1000, 3597, 3600, 1, 0, 1);
    posplay_atualizar(.016f, 4100, 3600, 3600, 1, 0, 1);
    assert(posplay_pediu_episodio(&t, &e) && t == 0 && e == 2);
    posplay_busca_usuario(); // a Next already delivered can also be revoked
    assert(posplay_visivel());

    posplay_fechar(); aquecer(3600, 1);
    posplay_atualizar(.016f, 1000, 3597, 3600, 1, 0, 1);
    posplay_atualizar(.016f, 4100, 3600, 3600, 1, 0, 1);
    posplay_recuar(); // revokes the request not yet consumed, keeping the OK
    assert(posplay_visivel() && !posplay_pediu_episodio(NULL, NULL));
    assert(tecla(SDLK_RETURN) == 1);
    assert(posplay_pediu_episodio(&t, &e) && t == 0 && e == 2);

    u.posCreditos = 1; cat_definir(&u, 1); cat_definir_episodios(0, esp, 2);
    posplay_fechar(); aquecer(3600, 1);
    posplay_atualizar(.016f, 1000, 3450, 3600, 1, 0, 1);
    assert(aguardaCena && temProximo());
    assert(tecla(SDLK_RIGHT) == 1 && posplay_teste_foco() == 1);
    assert(tecla(SDLK_RETURN) == 1);
    assert(posplay_pediu_episodio(&t, &e) && t == 0 && e == 2);

    // The finger goes through the real router and the real scene callback, without GL.
    posplay_fechar(); aquecer(3600, 1);
    posplay_atualizar(.016f, 1000, 3450, 3600, 1, 0, 1);
    ponteiro_iniciar(); ponteiro_teste_janela(1920, 1080);
    ponteiro_teste_relogio(relogioDedo556); ponteiro_teste_toque(1);
    ponteiro_quadro(dedoAgora556);
    assert(aguardaCena && temProximo()); // the same guard that registers the two buttons
    ponteiro_alvo(100, 100, 100, 80, ponteiroCena, NULL, 0, 0);
    ponteiro_alvo(300, 100, 100, 80, ponteiroCena, NULL, 1, 0);
    ponteiro_desenhar();
    { SDL_Event ev = {0};
      ev.type = SDL_FINGERDOWN; ev.tfinger.x = 350.0f / 1920; ev.tfinger.y = 140.0f / 1080;
      ev.tfinger.touchId = 1; ev.tfinger.fingerId = 1;
      assert(ponteiro_evento(&ev, entregarDedo556));
      dedoAgora556 += 40; ev.type = SDL_FINGERUP;
      assert(ponteiro_evento(&ev, entregarDedo556)); }
    assert(posplay_pediu_episodio(&t, &e) && t == 0 && e == 2);
    ponteiro_teste_relogio(NULL); ponteiro_teste_toque(0);
    player_encerrar(); posplay_fechar();
  }
  puts("ok  #556: S00 Next por OK, contagem, recuo, cena e toque");
  puts("posplay: tudo ok");
  return 0;
}
