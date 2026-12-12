// THE RULE OF THE PROFILE CHOICE SCREEN, no SDL and no network.
//
// What this test proves, and why each thing matters:
//
//   1. WHEN THE SCREEN APPEARS. Zero profiles and one unlocked profile ask nothing;
//      a LOCKED profile asks (otherwise the PIN would be off); two or more ask ONCE
//      PER SESSION.
//   2. THAT IT COMES BACK ON THE SECOND START. That was the defect: perfil.txt set
//      the "already chose" flag and the screen never appeared again; on a living-room
//      TV that makes the app record progress in the profile of whoever turned it off
//      yesterday.
//   3. THAT IT HAS WHAT TO DRAW ON THE FIRST FRAME. The list comes from a disk cache;
//      without it the screen could only open after the network answers, that is ON TOP
//      of an already visible home.
//   4. WHICH PROFILE IS BORN FOCUSED. The active one, not the first.
//   5. WHAT A WRONG PIN DOES: nothing. The active profile does not move.
//
// Two STAGES, in two processes, because "the second start" is not a state that can
// be fabricated inside the first: the module's memory has to die with the process,
// and only the disk may cross over.
//
//   tests/perfilsel.sh
#include "perfis.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvtmp.h"
static int servidoresTrocas, sessoesEncerradas;
static void encerrarSessao(void) { sessoesEncerradas++; }
void servidores_perfil_trocou(void) { servidoresTrocas++; } // not linked here
void plugins_perfil_mudou(void) {}     // plugins.c is not linked here

// --- pasta de dados de mentira ----------------------------------------------
static const char *pasta(void) {
  const char *p = getenv("NUVIO_TESTE_DIR");
  return p ? p : nvt_dir();
}
static void caminho(char *dst, size_t tam, const char *nome) {
  snprintf(dst, tam, "%s/%s", pasta(), nome);
}
char *dados_ler(const char *nome) {
  char c[512]; long z; char *b; FILE *f;
  caminho(c, sizeof c, nome);
  f = fopen(c, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); z = ftell(f); fseek(f, 0, SEEK_SET);
  b = malloc((size_t)z + 1);
  if (!b) { fclose(f); return NULL; }
  if (fread(b, 1, (size_t)z, f) != (size_t)z) { free(b); fclose(f); return NULL; }
  b[z] = 0; fclose(f); return b;
}
int dados_gravar(const char *nome, const char *conteudo) {
  char c[512]; FILE *f;
  caminho(c, sizeof c, nome);
  f = fopen(c, "wb");
  if (!f) return 0;
  fputs(conteudo, f); fclose(f); return 1;
}
// fileiras.c is not part of this test; the profile only announces the switch.
void fil_definir_perfil(int p) { (void)p; }
// fontepref.c likewise: the remembered source is also per profile, and perfis.c only announces it.
void fontepref_definir_perfil(int p) { (void)p; }
void legmem_definir_perfil(int p) { (void)p; }
void audiomem_definir_perfil(int p) { (void)p; }
// arteescolha.c idem (#142): a arte escolhida a mao e por perfil.
void arteesc_definir_perfil(int p) { (void)p; }
// O ajuste "Usar os addons do perfil principal" (ajustes.c): o teste escolhe.
static int addonsDoPrincipal = 1;
int ajustes_addons_do_principal(void) { return addonsDoPrincipal; }
int dados_apagar(const char *nome) {
  char c[512]; caminho(c, sizeof c, nome); return remove(c) == 0;
}

// --- fake server ------------------------------------------------------------
//
// The answers are those of the contract (PLANO-CONTA-SYNC section 1.5, mapProfileRow)
// and not invented: that is why this test catches it when a new field stops being
// read. `sync_pull_profile_locks` returns ONE ROW PER PROFILE, with pin_enabled false
// where there is no PIN, which was the trap that had already locked all of an
// account's profiles at once.
static const char *PERFIS_JSON =
  "[{\"profile_index\":1,\"name\":\"Henrique\",\"avatar_color_hex\":\"#1E88E5\","
  "\"avatar_id\":\"avatar_lalo\",\"avatar_url\":null,"
  "\"profile_background_id\":\"bg_1\","
  "\"profile_background_url\":\"https://exemplo.invalido/fundo1.jpg\","
  "\"uses_primary_addons\":true,\"uses_primary_plugins\":false,\"is_primary\":true},"
  "{\"profile_index\":2,\"name\":\"Álvaro\",\"avatar_color_hex\":\"#E53935\","
  "\"avatar_url\":\"https://exemplo.invalido/av2.png\","
  "\"profile_background_url\":null,"
  "\"uses_primary_plugins\":true,\"is_primary\":false},"
  "{\"profile_index\":3,\"name\":\"Infantil\",\"avatar_color_hex\":\"#43A047\","
  "\"avatar_url\":null,\"profile_background_url\":null,"
  "\"uses_primary_plugins\":false,\"is_primary\":false}]";

static const char *LOCKS_JSON =
  "[{\"profile_id\":1,\"pin_enabled\":false},"
  "{\"profile_id\":2,\"pin_enabled\":false},"
  "{\"profile_id\":3,\"pin_enabled\":true}]";

static const char *UM_PERFIL_JSON =
  "[{\"profile_index\":1,\"name\":\"Sozinho\",\"avatar_color_hex\":\"#1E88E5\"}]";
static const char *UM_LOCK_LIVRE = "[{\"profile_id\":1,\"pin_enabled\":false}]";
static const char *UM_LOCK_TRAVADO = "[{\"profile_id\":1,\"pin_enabled\":true}]";

// O que o servidor de mentira devolve nesta rodada.
static const char *respPerfis = NULL, *respLocks = NULL;
// The PIN that the "server" accepts. Stored here, in the test, and never in the app.
static const char *pinBom = "4271";
static int pinsPedidos;
// 1 = the server does not answer (TV with no network). It exists to prove that
// "could not ask" is not confused with "you got the PIN wrong".
static int redeCaida;

const char *sessao_usuario(void) { return "usuario-de-teste"; }
int sessao_identidade_local_copiar(char *usuario, size_t nUsuario, char *jwt, size_t nJwt) {
  snprintf(usuario, nUsuario, "%s", sessao_usuario());
  snprintf(jwt, nJwt, "test-token");
  return 1;
}
void sessao_token_recusado(const char *tok) { (void)tok; assert(0); }
char *sessao_rpc(const char *funcao, const char *corpoJson, int *status);

// The official avatar catalog is an ANONYMOUS RPC (get_avatar_catalog). Here it
// returns empty on purpose: the rule this test guards is WHEN the screen appears and
// which profile the cursor is born on, and none of that depends on having a picture.
// Returning NULL exercises the "no catalog" path, which is the path of someone
// without network; then the avatar stays the initial in the coloured circle.
const char *nuvem_url(void) { return "https://exemplo.invalido"; }
char *nuvem_rpc_com(const char *funcao, const char *corpoJson,
                    const char *bearer, int *status) {
  if (bearer) {
    assert(!strcmp(bearer, "test-token"));
    return sessao_rpc(funcao, corpoJson, status);
  }
  if (status) *status = 0;
  return NULL;
}

char *sessao_rpc(const char *funcao, const char *corpoJson, int *status) {
  const char *r = NULL;
  if (status) *status = 200;
  if (!strcmp(funcao, "get_sync_owner")) r = "\"441bf572-0000-4000-8000-000000000000\"";
  else if (!strcmp(funcao, "sync_pull_profiles")) r = respPerfis;
  else if (!strcmp(funcao, "sync_pull_profile_locks")) r = respLocks;
  else if (!strcmp(funcao, "verify_profile_pin")) {
    pinsPedidos++;
    // With no network the transport returns NULL and status 0, which is what sessao_rpc
    // does when the request does not even leave.
    if (redeCaida) { if (status) *status = 0; return NULL; }
    // THE PIN TRAVELS IN THE BODY, and the app has to assemble it with the JSON writer.
    // Here it is enough to look for the right value: if the body were malformed (an
    // unescaped quote, for example), the search would fail and the test would complain.
    r = strstr(corpoJson ? corpoJson : "", pinBom) ? "true" : "false";
  }
  return r ? strdup(r) : NULL;
}

// -----------------------------------------------------------------------------
static void etapaUm(void) {
  const ContaPerfil *p;

  // A) Nothing pulled yet: with no profiles there is no question. This is the case of
  //    someone WITHOUT AN ACCOUNT: the list never arrives, and the screen must never appear.
  assert(perfis_n() == 0);
  assert(perfis_sem_escolha() == 1);
  assert(perfis_precisa_escolher() == 0);
  assert(perfis_pode_dispensar() == 0);
  assert(perfis_acao(0) == PERFIL_ACAO_NADA);

  // B) One profile only, unlocked: still no question. A screen with one possible answer
  //    and a click charged for nothing on every opening.
  respPerfis = UM_PERFIL_JSON; respLocks = UM_LOCK_LIVRE;
  assert(perfis_puxar() == 1);
  assert(perfis_sem_escolha() == 1);
  assert(perfis_precisa_escolher() == 0);

  // C) The SAME profile, now with PIN: the question comes back. Skipping here would be
  //    the same as turning off the lock.
  respLocks = UM_LOCK_TRAVADO;
  assert(perfis_puxar() == 1);
  assert(perfis_item(0)->temPin == 1);
  assert(perfis_sem_escolha() == 0);
  assert(perfis_precisa_escolher() == 1);
  assert(perfis_acao(0) == PERFIL_ACAO_PIN);
  // And Back cannot serve as a key: with no recorded choice, it does not dismiss.
  assert(perfis_pode_dispensar() == 0);

  // D) A conta de verdade: tres perfis, o terceiro travado.
  respPerfis = PERFIS_JSON; respLocks = LOCKS_JSON;
  assert(perfis_puxar() == 3);
  p = perfis_item(0);
  assert(!strcmp(p->nome, "Henrique") && !strcmp(p->corHex, "#1E88E5"));
  assert(p->primario == 1 && p->temPin == 0);
  // profile_background_url is the new field: the art behind the screen comes from it.
  // Without this line the field could stop being read without anyone noticing.
  assert(!strcmp(p->fundoUrl, "https://exemplo.invalido/fundo1.jpg"));
  p = perfis_item(1);
  assert(!strcmp(p->nome, "Álvaro"));
  assert(!strcmp(p->avatarUrl, "https://exemplo.invalido/av2.png"));
  assert(p->fundoUrl[0] == 0 && p->usaAddonsDoPrimario == 1);
  p = perfis_item(2);
  assert(!strcmp(p->nome, "Infantil") && p->temPin == 1);

  assert(perfis_sem_escolha() == 0);
  assert(perfis_precisa_escolher() == 1);
  assert(perfis_acao(0) == PERFIL_ACAO_ENTRAR);
  assert(perfis_acao(2) == PERFIL_ACAO_PIN);
  assert(perfis_acao(3) == PERFIL_ACAO_NADA);

  // E) With nothing recorded, the cursor is born on the first one.
  assert(perfis_ativo() == 1 && perfis_indice_sugerido() == 0);

  // F) WRONG PIN DOES NOT GET IN. Nor does it change the active profile: that is the
  //    difference between a lock and a warning.
  assert(perfis_verificar_pin(3, "0000") == 0);
  assert(perfis_ativo() == 1);
  assert(perfis_verificar_pin(3, pinBom) == 1);
  assert(pinsPedidos == 2);

  //    AND THE DEFECT THIS GUARDS: without network, the result has to be -1 and NOT 0.
  //    With both together, the disconnected TV said "PIN incorreto" to whoever typed
  //    the right PIN: the screen even had the "Sem conexao" warning, only no path
  //    reached it.
  redeCaida = 1;
  assert(perfis_verificar_pin(3, pinBom) == -1);
  assert(pinsPedidos == 3);
  redeCaida = 0;
  assert(perfis_verificar_pin(3, pinBom) == 1);
  // The PIN only counts after the screen records the profile, and that is explicit.
  assert(perfis_ativo() == 1);

  // G) Escolher encerra a pergunta DESTA sessao, e so dela.
  perfis_ao_abrir_sessao(encerrarSessao);
  perfis_definir_ativo(2);
  assert(perfis_ativo() == 2);
  assert(perfis_precisa_escolher() == 0);
  assert(perfis_sem_escolha() == 0);      // a lista nao mudou
  assert(perfis_pode_dispensar() == 1);
  assert(perfis_indice_sugerido() == 1);
  // Reopening the same profile intentionally starts a fresh session, including
  // player teardown and personal-server reload; old publications are rejected.
  { uint64_t anterior = perfis_sessao_geracao();
    int encerradas = sessoesEncerradas, trocas = servidoresTrocas;
    perfis_definir_ativo(2);
    assert(perfis_ativo() == 2 && !perfis_sessao_atual(anterior));
    assert(!perfis_sessao_travar(anterior));
    assert(sessoesEncerradas == encerradas + 1 && servidoresTrocas == trocas + 1); }

  // G2) ADDONS OF THE MAIN ONE. Profile 2 has the account's mark: it reads the ones
  //     from 1 with the local setting on or off. Profile 3 does NOT have the mark: only
  //     the local setting (default on) sends it to 1; off, it is its own.
  addonsDoPrincipal = 0;
  assert(perfis_ativo_addons() == 1);
  perfis_definir_ativo(3);
  assert(perfis_ativo_addons() == 3);
  addonsDoPrincipal = 1;
  assert(perfis_ativo_addons() == 1);
  perfis_definir_ativo(1);
  assert(perfis_ativo_addons() == 1);
  perfis_definir_ativo(2);

  // H) The cache must not store secrets. It exists to draw the screen, and the PIN
  //    never reaches this module in text, much less the disk.
  { char *c = dados_ler("perfis.txt");
    assert(c && strstr(c, "Henrique") && strstr(c, "Infantil"));
    assert(!strstr(c, pinBom));
    free(c); }

  puts("etapa 1 (a conta chega pela rede): OK");
}

static void etapaDois(void) {
  const ContaPerfil *p;

  // NEW process: nothing in memory, server silent (planes in the air, TV turned back on).
  respPerfis = NULL; respLocks = NULL;
  assert(perfis_n() == 0);

  perfis_carregar_ativo();

  // 1. THE LIST CAME FROM THE DISK. This is what lets the screen open on the first frame
  //    instead of appearing on top of an already assembled home.
  assert(perfis_n() == 3);
  p = perfis_item(0);
  assert(!strcmp(p->nome, "Henrique"));
  assert(!strcmp(p->corHex, "#1E88E5"));
  assert(!strcmp(p->fundoUrl, "https://exemplo.invalido/fundo1.jpg"));
  assert(!strcmp(perfis_item(1)->nome, "Álvaro"));
  assert(perfis_item(1)->usaAddonsDoPrimario == 1);
  // THE LOCK survives the cache. If it did not survive, the locked profile would open
  // without a PIN whenever the app started without network, which is exactly when
  // nobody can verify anything.
  assert(perfis_item(2)->temPin == 1);

  // 2. THE QUESTION COMES BACK. This is the defect fixed: before, perfil.txt set the
  //    "already chose" flag and the screen never appeared again.
  assert(perfis_ativo() == 2);
  assert(perfis_precisa_escolher() == 1);

  // 3. And it opens with the cursor on whoever was there, not on the first of the list.
  assert(perfis_indice_sugerido() == 1);

  // 4. Back dismisses: there is a yesterday's answer and it is not behind a PIN.
  assert(perfis_pode_dispensar() == 1);
  perfis_manter_ativo();
  assert(perfis_precisa_escolher() == 0);
  assert(perfis_ativo() == 2);            // manter nao troca ninguem

  // 5. Signing out of the account takes the list away. Leaving the cache on the device
  //    would make the next account open showing the names of the previous family.
  perfis_esquecer();
  assert(perfis_n() == 0 && perfis_ativo() == 1);
  assert(dados_ler("perfis.txt") == NULL);
  assert(dados_ler("perfil.txt") == NULL);

  puts("etapa 2 (o segundo arranque, sem rede): OK");
}

int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "dois")) { etapaDois(); return 0; }
  etapaUm();
  return 0;
}
