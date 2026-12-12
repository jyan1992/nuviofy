// B6: a trailer (129 s READY on a 1 h 46 title) does not scrobble live: neither start nor
// pause, Trakt or Simkl. A real title still speaks.
// Counters PER EVENT AND SERVICE, checked BEFORE player_encerrar: the EXIT scrobble only
// satisfies a single counter, never the right event.
#define main main_base
#include "player_visto_trailer.c"
#undef main
#include "traktscrobble.h"   // SCR_EV_TOCANDO / SCR_EV_PAUSOU / SCR_EV_SAIU
static int nTk[4], nSk[4];   // [SCR_EV_TOCANDO, SCR_EV_PAUSOU, SCR_EV_SAIU]
static void zera(void) { memset(nTk, 0, sizeof nTk); memset(nSk, 0, sizeof nSk); }
int nv_cnt_trakt_scrobble(int ev, const char *id, double p, double d, double a, int x) {
  (void)id; (void)p; (void)d; (void)a; (void)x; nTk[ev]++; return 0;
}
// Casa (2026-12-13): the player speaks to Trakt through the target variant.
int nv_cnt_trakt_scrobble_alvo(int ev, const TraktScrobbleAlvo *t, double p, double d, double a, int x) {
  return nv_cnt_trakt_scrobble(ev, t->id, p, d, a, x);
}
int nv_cnt_simkl_scrobble(int ev, const char *id, double p, double d, double a, int x) {
  (void)id; (void)p; (void)d; (void)a; (void)x; nSk[ev]++; return 0;
}
// Opens the `imdb` title ("1 h 46 min" in the catalogue) with the pipeline saying `d`.
static void ao_vivo(const char *imdb, double d) {
  CatItem c = {0};
  strcpy(c.titulo, "Fixture"); strcpy(c.imdb, imdb); strcpy(c.tipo, "movie");
  strcpy(c.meta, "1 h 46 min");
  cat_definir(&c, 1); dur = d; zera();
  player_abrir(0, NULL); player_definir_fonte(fonte); quadro();
}
// `seg` SECONDS OF DT (16 ms per frame): >= 5 s crosses the start threshold; 60 frames only
// accumulate 0.96 s and prove nothing about the start branch.
static void tocar_dt(double seg) {
  for (int i = 0, n = (int)(seg / .016) + 1; i < n; i++) { agoraMono += 1; pos += .05; quadro(); }
}
int main(void) {
  assert(SDL_Init(SDL_INIT_TIMER) == 0); dados_iniciar(""); ling_local_legenda("none");

  // (1) TRAILER: READY of 129 s on a 1 h 46 title, more than 5 s of dt.
  // Without the START guard, /scrobble/start would have fired right here.
  ao_vivo("tt22687801", 129.036);
  tocar_dt(5.2);
  assert(nTk[SCR_EV_TOCANDO] == 0 && nSk[SCR_EV_TOCANDO] == 0);
  pausado = 1; quadro(); quadro();
  assert(nTk[SCR_EV_PAUSOU] == 0 && nSk[SCR_EV_PAUSOU] == 0);   // guarda de PAUSE
  player_encerrar(); pausado = 0;
  assert(nTk[SCR_EV_TOCANDO] == 0 && nSk[SCR_EV_TOCANDO] == 0 &&
         nTk[SCR_EV_PAUSOU] == 0 && nSk[SCR_EV_PAUSOU] == 0);

  // (2) CONTROL: a real title (6357 s) scrobbles start and pause on both services.
  ao_vivo("tt22687802", 6357.0);
  tocar_dt(5.2);
  assert(nTk[SCR_EV_TOCANDO] >= 1 && nSk[SCR_EV_TOCANDO] >= 1);
  pausado = 1; quadro(); quadro();
  assert(nTk[SCR_EV_PAUSOU] >= 1 && nSk[SCR_EV_PAUSOU] >= 1);
  player_encerrar(); pausado = 0;

  // (3) THE LATE READY arrives AFTER a valid start: the duration turns into the trailer's
  // while the start is standing (tocouS > 0). No new start, no pause, and the first suspect
  // frame only fails to become a pause because of the guard.
  ao_vivo("tt22687803", 6357.0);
  tocar_dt(5.2);
  assert(nTk[SCR_EV_TOCANDO] >= 1 && nSk[SCR_EV_TOCANDO] >= 1);
  { int t1 = nTk[SCR_EV_TOCANDO], s1 = nSk[SCR_EV_TOCANDO];
    dur = 129.036;                 // the pipeline swaps the duration for the trailer's
    tocar_dt(5.2);                 // continua tocando: start nao fala de novo
    assert(nTk[SCR_EV_TOCANDO] == t1 && nSk[SCR_EV_TOCANDO] == s1);
    assert(nTk[SCR_EV_PAUSOU] == 0 && nSk[SCR_EV_PAUSOU] == 0);
    pausado = 1; quadro(); quadro();
    assert(nTk[SCR_EV_PAUSOU] == 0 && nSk[SCR_EV_PAUSOU] == 0); }
  player_encerrar(); pausado = 0;
  assert(nTk[SCR_EV_PAUSOU] == 0 && nSk[SCR_EV_PAUSOU] == 0);

  puts("ok");
  return 0;
}