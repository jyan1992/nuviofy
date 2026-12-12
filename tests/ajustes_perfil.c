// SETTINGS PER PROFILE ON THIS TV (ajustes_perfil_guardar/_restaurar/_esquecer).
//
// Switching profile saves the settings of the profile that leaves and returns those
// of the one that enters (sync_trocar_perfil). What this test proves, without SDL on
// the screen:
//   1. the copy carries what BELONGS TO THE PROFILE and comes back the same;
//   2. what BELONGS TO THIS DEVICE (4K surface) does not go into the copy: switching
//      profile never changes what describes the TV;
//   3. a profile with no copy returns 0 and touches nothing (the caller decides to
//      start from the main one);
//   4. logout erases the copies.
#include "../src/ajustes.c"
#include "nvtmp.h"
#include <assert.h>
#include <string.h>
#include <unistd.h>

int main(void) {
  char dir[NVT_MAX]; nvt_set(dir, sizeof dir, "/nuvio-aj-perfil-XXXXXX");
  assert(mkdtemp(dir));
  setenv("NUVIO_DADOS", dir, 1);
  dados_iniciar(dir);
  ajustes_dir(dir);
  // Without ajustes.txt, "Use the main profile's add-ons" starts OFF (owner, 09/10:
  // each profile with its own add-ons by default).
  assert(ajustes_addons_do_principal() == 0);

  // Automatic sync: persists on this TV, without importing/exporting through the account.
  assert(ajustes_legenda_sync_auto());
  mudarValor(AJ_LEG_SYNC_AUTO, 1); assert(!ajustes_legenda_sync_auto());
  valor[AJ_LEG_SYNC_AUTO] = 0;
  ajustes_dir(dir); assert(!ajustes_legenda_sync_auto());
  ajustes_aplicar_blob("{\"legendaSyncAutoLocal\":0}");
  assert(!ajustes_legenda_sync_auto() && !dePerfil(AJ_LEG_SYNC_AUTO));
  { char *blob = NULL;
    ajustes_mesclar_blob("{}", &blob);
    assert(!blob || !strstr(blob, "\"legendaSyncAutoLocal\"")); free(blob); }

  // Profile 1: highlight off, 4K requested. 2.0.2: it sends the history only to Simkl
  // and does not want the social; profile 2 is the opposite.
  valor[AJ_CW_FONTE] = AJ_CWF_SIMKL;
  valor[AJ_SALVOS_DEST] = AJ_SALVOS_SIMKL;
  valor[AJ_HIST_CONTA] = 1;     // Desligado
  valor[AJ_SOCIAL] = 1;         // Desligado
  valor[AJ_HERO] = 1;
  valor[AJ_RESOLUCAO] = RES_4K;
  valor[AJ_ADDONS_PRINCIPAL] = 0;
  ajustes_definir_ocultar_filmes_vistos(1);
  ajustes_perfil_guardar(1);

  // O perfil 2 mexe nas duas coisas.
  valor[AJ_CW_FONTE] = AJ_CWF_CONTA;
  valor[AJ_SALVOS_DEST] = AJ_SALVOS_LOCAL;
  valor[AJ_HIST_CONTA] = 0;
  valor[AJ_SOCIAL] = 0;
  valor[AJ_HERO] = 0;
  valor[AJ_RESOLUCAO] = 0;
  valor[AJ_ADDONS_PRINCIPAL] = 1;
  ajustes_definir_ocultar_filmes_vistos(0);
  ajustes_perfil_guardar(2);

  // Back to 1: its highlight returns, the TV stays as it is.
  assert(ajustes_perfil_restaurar(1) == 1);
  assert(valor[AJ_HERO] == 1);
  assert(valor[AJ_RESOLUCAO] == 0);
  assert(valor[AJ_ADDONS_PRINCIPAL] == 1);   // setting of this TV, not of the profile
  assert(valor[AJ_CW_FONTE] == AJ_CWF_SIMKL && valor[AJ_SALVOS_DEST] == AJ_SALVOS_SIMKL);
  assert(!ajustes_hist_conta() && !ajustes_social());
  assert(ajustes_ocultar_filmes_vistos());

  // E o 2 de novo.
  assert(ajustes_perfil_restaurar(2) == 1);
  assert(valor[AJ_HERO] == 0);
  assert(valor[AJ_CW_FONTE] == AJ_CWF_CONTA && valor[AJ_SALVOS_DEST] == AJ_SALVOS_LOCAL);
  assert(ajustes_hist_conta() && ajustes_social());
  assert(!ajustes_ocultar_filmes_vistos());

  // Session reset clears the outgoing preference; reload restores its owner.
  ajustes_definir_ocultar_filmes_vistos(1);
  ajustes_perfil_padrao();
  assert(!ajustes_ocultar_filmes_vistos());
  assert(ajustes_perfil_restaurar(3) == 0);
  assert(!ajustes_ocultar_filmes_vistos());
  assert(ajustes_perfil_restaurar(1) == 1);
  assert(ajustes_ocultar_filmes_vistos());
  ajustes_aplicar_blob("{\"hideWatchedMoviesLocal\":1}");
  assert(ajustes_ocultar_filmes_vistos());
  { char *localBlob = NULL;
    ajustes_mesclar_blob("{}", &localBlob);
    assert(localBlob && strstr(localBlob, "c_hideWatchedMoviesLocal"));
    free(localBlob); }

  // Profile never used here: nothing changes.
  valor[AJ_HERO] = 1;
  assert(ajustes_perfil_restaurar(3) == 0);
  assert(valor[AJ_HERO] == 1);

  // #461: copy written BEFORE the menuTopoLocal key. Profile 1 turned the top on;
  // switching to 2 (old file) must return to the default 0, and not inherit 1's.
  valor[AJ_MENU_TOPO] = 1;
  { char *t = dados_ler("ajustes-p2.txt"), *l; FILE *f;
    char nome[600], buf[AJ_N * 56]; size_t u = 0;
    assert(t);
    for (l = t; *l; ) {
      char *fim = strchr(l, '\n'); size_t n = fim ? (size_t)(fim - l + 1) : strlen(l);
      if (strncmp(l, "menuTopoLocal ", 14)) { memcpy(buf + u, l, n); u += n; }
      if (!fim) break; l = fim + 1;
    }
    buf[u] = 0; free(t);
    snprintf(nome, sizeof nome, "%s/ajustes-p2.txt", dir);
    f = fopen(nome, "w"); assert(f); fputs(buf, f); fclose(f); }
  assert(ajustes_perfil_restaurar(2) == 1);
  assert(valor[AJ_MENU_TOPO] == 0);
  assert(ajustes_menu_topo() == 0);

  // The copy carries no device line and no local key with "-".
  { char *t = dados_ler("ajustes-p1.txt");
    assert(t);
    assert(!strstr(t, CHAVE[AJ_RESOLUCAO]));
    assert(!strstr(t, CHAVE[AJ_LEG_SYNC_AUTO]));
    assert(!strstr(t, CHAVE[AJ_ADDONS_PRINCIPAL]));
    assert(!strstr(t, "\n-") && t[0] != '-');
    assert(strstr(t, CHAVE[AJ_HERO]));
    assert(strstr(t, "hideWatchedMoviesLocal 0\n"));
    free(t); }

  // An older or foreign client may upload device-only keys. Pull must
  // protect the same settings that export and profile copies protect.
  valor[AJ_TEX_MB] = 1;
  valor[AJ_QUALIDADE_IMG] = 1;
  valor[AJ_GPU_EFEITOS] = 1;
  valor[AJ_HERO] = 1;
  char blob[1024];
  snprintf(blob, sizeof blob,
           "{\"%s\":2,\"%s\":0,\"%s\":0,\"%s\":0}",
           CHAVE[AJ_TEX_MB], CHAVE[AJ_QUALIDADE_IMG],
           CHAVE[AJ_GPU_EFEITOS], CHAVE[AJ_HERO]);
  ajustes_aplicar_blob(blob);
  assert(valor[AJ_TEX_MB] == 1);
  assert(valor[AJ_QUALIDADE_IMG] == 1);
  assert(valor[AJ_GPU_EFEITOS] == 1);
  assert(valor[AJ_HERO] == 0);  // Person preference still follows the account.

  // The providers' private files (account + profile) go out on logout; the shared ones,
  // and whatever does not end in -pN.txt, stay.
  static const char *const privados[] = {
    "debrid-conta_x-p1.txt", "debrid-conta_x-p12.txt", "provider-scope-conta_x-p2.txt",
    "fontefalha-conta_x-p3.txt", "fontesmortas-00ff00ff00ff00ff-p1.txt",
    "debrid-conta_x-p1.txt.tmp" };
  static const char *const ficam[] = { "debrid.txt", "fontefalha.txt", "fontesmortas.txt",
                                       "debrid-conta_x.txt", "outra-conta_x-p1.txt" };
  for (size_t i = 0; i < sizeof privados / sizeof *privados; i++)
    assert(dados_gravar(privados[i], "x\n"));
  for (size_t i = 0; i < sizeof ficam / sizeof *ficam; i++)
    assert(dados_gravar(ficam[i], "x\n"));

  // Logout: nenhuma copia sobra.
  ajustes_perfil_esquecer();
  for (size_t i = 0; i < sizeof privados / sizeof *privados; i++) {
    char *t = dados_ler(privados[i]);
    assert(!t);
  }
  for (size_t i = 0; i < sizeof ficam / sizeof *ficam; i++) {
    char *t = dados_ler(ficam[i]);
    assert(t); free(t);
  }
  assert(ajustes_perfil_restaurar(1) == 0);
  assert(ajustes_perfil_restaurar(2) == 0);

  puts("ajustes_perfil: tudo ok");
  return 0;
}
