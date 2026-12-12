// WHO TRIGGERS THE ISLAND'S "HOME LOADING" ALERT (owner, 03/10: "there is always something
// triggering the loading alert on the clock island on home").
//
// app.c opens the alert while desc_home_carga().ativo is 1. Until now `ativo` was
// desc_montando(): the return of catalogues OR the rebuild of "Continue watching"
// (cwVivo/cwDeNovo) OR a return requested by sync. Those three fire in the background,
// every 10 min on home, on each exit from the player, on each sync, and the island
// announced "Loading rows..." without the person having asked for anything. Here: only the
// VISIBLE return (startup, or a request from the person) turns it on.
//
// It reuses the doubles of montagem_cedo.c (all of descoberta.c, fake network).
#define main cedo_main
#include "montagem_cedo.c"
#include "jellyfin_stub.inc"
#include "nvtmp.h"
// descoberta.c now records the manifest and the watch-state destination; this
// fixture links neither addons.c nor watchstate.c.
__attribute__((weak)) void addons_manifesto_lido_base(int i, const char *b, const char *d, unsigned v, const char *c) {
  (void)i; (void)b; (void)d; (void)v; (void)c; }
__attribute__((weak)) void ws_destino(const char *b, const char *u, int p, char out[20]) {
  (void)b; (void)u; (void)p; out[0] = 0; }
#undef main


static volatile unsigned segurarMs;
static void segurar(const char *id) { (void)id; if (segurarMs) usleep(segurarMs * 1000); }

static int ativo(void) { DescHomeCarga c; desc_home_carga(&c); return c.ativo; }
static void esperarFim(void) { esperarQuieto(); }

int main(void) {
  const char *tmp = getenv("TMPDIR");
  snprintf(dirDados, sizeof dirDados, "%snuvio-homecarga-%d", nvt("/"), (int)getpid());
  assert(mkdir(dirDados, 0700) == 0);
  desc_tmdb(dirDados);
  homeestado_iniciar();
  fixtureCatalogo = segurar;

  // 1. arranque: visivel, e apaga no fim.
  segurarMs = 150;
  desc_iniciar();
  usleep(80 * 1000);
  assert(desc_montando() && ativo());
  esperarFim();
  assert(!desc_montando() && !ativo());
  puts("ok  volta do arranque acende o alerta e apaga no fim");

  // 2. "Continue watching" rebuilt in the background (10 min on home, exit from the player,
  // sync): desc_montando() stays 1, the alert does NOT. The flag is the same one that
  // fioContinuar turns on/off.
  cwVivo = 1;
  assert(desc_montando());
  printf("    refazer Continuar: desc_montando=%d alerta=%d\n", desc_montando(), ativo());
  assert(!ativo());
  cwVivo = 0; cwDeNovo = 1;
  assert(!ativo());
  cwDeNovo = 0;
  puts("ok  refazer o Continuar assistindo nao acende o alerta");

#ifndef ANTES
  // 3. return requested in the background (sync): it runs and does NOT light up.
  desc_repetir_silencioso();
  usleep(80 * 1000);
  assert(desc_montando() && !ativo());
  esperarFim();
  assert(!ativo());
  puts("ok  volta silenciosa (sync) nao acende o alerta");

  // 4. pedido da pessoa (idioma, addons, ordem): acende.
  desc_repetir();
  usleep(80 * 1000);
  assert(ativo());
  esperarFim();
  assert(!ativo());
  puts("ok  volta pedida pela pessoa acende o alerta");

  // 5. silent one in progress + request from the person: it becomes visible; the opposite
  // (a silent request over a visible one) does not hide it.
  desc_repetir_silencioso();
  usleep(80 * 1000);
  assert(!ativo());
  desc_repetir();
  assert(ativo());
  desc_repetir_silencioso();
  assert(ativo());
  esperarFim();
  assert(!ativo());
  puts("ok  silenciosa promovida por pedido da pessoa; silenciosa nao esconde visivel");
#endif
  puts("\nTODOS OS CASOS PASSARAM");
  return 0;
}
