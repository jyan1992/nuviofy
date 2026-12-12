// #551: THE CONDEMNED RETURN AFTER A PIN NEVER STARTED AGAIN.
//
// Log Q9TFVA (LG, 2.0.6): profile with a PIN chosen on the profiles screen, the return from
// startup (old session) is condemned "reading the manifests" and desc_iniciar silently
// refuses: the new session was never opened (app.c only called perfilAbrirSessao when the
// choice came from the key, not from the PIN checked in perfilsel_atualizar). No return
// after that, the Home with no catalogues.
//
//   1. session switched with no opening: the condemned return is refused WITH a line in the log;
//   2. session opened (what app.c now does), a new return starts.
// montar() does not run: the pthread_create hook counts it and swaps it for an empty thread.
//
//   bash tests/desc_sessao_pin.sh
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#define NV_PERFIL_SESSAO_FORTE
#define NV_TEST_SESSAO_PROPRIA
static void *montar(void *u);
static int testeCriar(pthread_t *t, const pthread_attr_t *a, void *(*f)(void *), void *arg);
#define pthread_create(t, a, f, arg) testeCriar(t, a, f, arg)
#define main montagem_cedo_main
#include "montagem_cedo.c"
#undef main
#undef pthread_create

static _Atomic uint64_t sessaoG = 1;
uint64_t perfis_sessao_geracao(void) { return atomic_load(&sessaoG); }
int perfis_sessao_atual(uint64_t g) { return g == perfis_sessao_geracao(); }
int perfis_sessao_travar(uint64_t g) { return perfis_sessao_atual(g); }
void perfis_sessao_destravar(void) {}

static atomic_int montares;
static void *fioVazio(void *u) { (void)u; return NULL; }
static int testeCriar(pthread_t *t, const pthread_attr_t *a, void *(*f)(void *), void *arg) {
  if (f == montar) { atomic_fetch_add(&montares, 1); return pthread_create(t, a, fioVazio, NULL); }
  return pthread_create(t, a, f, arg);
}

static int falhas;
#define CONFERE(c, ...) do { if (!(c)) { printf("FALHOU: "); falhas++; } else printf("ok: "); \
                             printf(__VA_ARGS__); printf("\n"); } while (0)

#ifndef NV_DESC_RECOVERY_TEST
int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  // startup: perfilAbrirSessao + sync_iniciar, then main.c releases the return
  desc_abrir_sessao();
  desc_sessao_preparada();
  desc_iniciar();
  CONFERE(atomic_load(&montares) == 1, "arranque larga uma volta");

  // PIN checked: perfis_definir_ativo advances the session; the old return is condemned and
  // does what montar()'s `condenada` label does.
  atomic_fetch_add(&sessaoG, 1);
  buscandoSoltar();
  desc_iniciar();
  CONFERE(atomic_load(&montares) == 1, "sessao nao aberta: a volta condenada e recusada");

  // app.c opens the session on the next frame (perfilAbrirSessao + sync_iniciar)
  desc_abrir_sessao();
  desc_sessao_preparada();
  CONFERE(atomic_load(&montares) == 2, "sessao aberta: a volta recomeca (foram %d)", atomic_load(&montares));
  printf(falhas ? "desc_sessao_pin: %d falha(s)\n" : "desc_sessao_pin: ok\n", falhas);
  return falhas ? 1 : 0;
}
#endif
