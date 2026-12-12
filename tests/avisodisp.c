// Dismissed notices (avisodisp.h): persisted per profile, the key and the event
// (the next episode still notifies), and the session set does not go to disk.
// No window and no network; it writes only to NUVIO_DADOS (a temporary folder).
//
//   bash tests/avisodisp.sh
#include "avisodisp.h"
#include "dados.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The active profile is the test's: the module only asks perfis_ativo().
static int perfilTeste = 1;
int perfis_ativo(void) { return perfilTeste; }

int main(void) {
  const char *d = getenv("NUVIO_DADOS");
  char *s;
  int i;
  assert(d && strstr(d, "nuvio-avisodisp"));   // never in the real data folder
  dados_iniciar(d);

  // 1. Nothing dismissed; dismissing saves it, and repeating does not duplicate it.
  assert(!avisodisp_tem("agenda:tt0903747:2026-10-05"));
  avisodisp_por("agenda:tt0903747:2026-10-05");
  avisodisp_por("agenda:tt0903747:2026-10-05");
  assert(avisodisp_tem("agenda:tt0903747:2026-10-05"));
  s = dados_ler(AVD_ARQ);
  assert(s && !strcmp(s, "1 agenda:tt0903747:2026-10-05\n"));
  free(s);

  // 2. A new event from the same series (another date = another episode) still notifies.
  assert(!avisodisp_tem("agenda:tt0903747:2026-10-12"));

  // 3. Persiste: esquecida a RAM (o app reiniciou), o arquivo traz de volta.
  avisodisp_por("crash:2026-09-19 18:57");          // chave com espaco
  avisodisp_esquecer();
  assert(avisodisp_tem("agenda:tt0903747:2026-10-05"));
  assert(avisodisp_tem("crash:2026-09-19 18:57"));

  // 4. Per profile: profile 2 does not inherit what profile 1 dismissed, and vice versa.
  perfilTeste = 2;
  assert(!avisodisp_tem("agenda:tt0903747:2026-10-05"));
  avisodisp_por("update:1.8.1");
  assert(avisodisp_tem("update:1.8.1") && !avisodisp_tem("update:1.8.2"));
  perfilTeste = 1;
  assert(!avisodisp_tem("update:1.8.1"));
  avisodisp_esquecer();
  perfilTeste = 2;
  assert(avisodisp_tem("update:1.8.1"));
  perfilTeste = 1;

  // 5. Session: RAM only, per profile, and it disappears on restart.
  assert(!avisodisp_sessao_tem("agenda:tt1:2026-10-01"));
  avisodisp_sessao_por("agenda:tt1:2026-10-01");
  assert(avisodisp_sessao_tem("agenda:tt1:2026-10-01"));
  assert(!avisodisp_tem("agenda:tt1:2026-10-01"));   // adiar nao e dispensar
  perfilTeste = 2;
  assert(!avisodisp_sessao_tem("agenda:tt1:2026-10-01"));
  perfilTeste = 1;
  avisodisp_esquecer();
  assert(!avisodisp_sessao_tem("agenda:tt1:2026-10-01"));

  // 6. Ceiling: the oldest one leaves first, so the file does not grow without end.
  for (i = 0; i < AVD_MAX + 5; i++) { char k[32]; snprintf(k, sizeof k, "canal:%d", i); avisodisp_por(k); }
  assert(!avisodisp_tem("agenda:tt0903747:2026-10-05"));   // a primeira caiu
  assert(avisodisp_tem("canal:204"));
  avisodisp_esquecer();
  assert(avisodisp_tem("canal:204") && !avisodisp_tem("canal:0"));

  // 7. An empty or NULL key saves nothing.
  avisodisp_por(""); avisodisp_por(NULL);
  assert(!avisodisp_tem("") && !avisodisp_tem(NULL));

  printf("avisodisp: ok\n");
  return 0;
}
