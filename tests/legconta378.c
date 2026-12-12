// #378: "FROM ACCOUNT" SUBTITLE BECAME "NONE" AT PLAYBACK TIME.
//
// The report (S90C, .tpk 2.0.2): with the subtitle language set to "From account" the
// film opens without subtitles; choosing the language by hand in Settings, it works.
//
// THE MEASURED DEFECT: the account languages (subtitle_preferred_language and
// company) only reached linguas.c inside ajustes_aplicar_blob. With the local
// settings protected (ajustes-locais.txt = 1, written by ANY change made in Settings
// on this TV, including switching the subtitle language and going back to "From
// account"), sync.c does not apply the blob, the account was never read, and "From
// account" was "" (no preference) = nothing turns on. The account value does not
// overwrite a local choice (emVigor), so feeding linguas.c with it while protected
// undoes nothing the person chose here.
//
// This test uses the real functions: ajustes.c (the blob parser), linguas.c
// (ling_legenda, ling_legenda_auto_tipo) and legmemoria.c (legmem_preferencia).
// The sync.c part (calling with the protected blob) is in tests/syncordem.c,
// session "legconta".
#include "../src/ajustes.c"
#include "../src/legmemoria.h"
#include <assert.h>

static int falhas;
static void confere(const char *o_que, int ok) {
  printf("  %s %s\n", ok ? "ok    " : "FALHOU", o_que);
  if (!ok) falhas++;
}

static char blobBuf[512];
static const char *blob(const char *leg) {
  snprintf(blobBuf, sizeof blobBuf,
           "{\"features\":{\"player_settings\":{"
           "\"subtitle_preferred_language\":{\"type\":\"string\",\"value\":\"%s\"}}}}", leg);
  return blobBuf;
}

// The player's decision (faixas.c, legendaAutomatica) with the list closed: index of
// the embedded one that turns on, or LING_AUTO_NADA.
static int liga(const char *pref, const char *const *emb, int n) {
  return ling_legenda_auto_tipo(pref, "", 0, emb, NULL, n, 1, NULL, 0, 1);
}

int main(void) {
  static const char *const emb[] = { "spa", "eng", "por", "chi" };
  const char *p;
  int origem;

  setvbuf(stdout, NULL, _IOLBF, 0);
  if (getenv("NV_T_DIR")) ajustes_dir(getenv("NV_T_DIR"));   // ajustes.txt fora do repo
  ling_local_legenda("");                         // Ajustes desta TV: "Da conta"

  printf("-- ajustes protegidos: o blob nao e aplicado, so os idiomas da conta\n");
  ling_conta_legenda("");
  ajustes_idiomas_da_conta(blob("en"));
  confere("\"Da conta\" vale o idioma da conta (en)", !strcmp(ling_legenda(), "en"));
  confere("a legenda automatica liga a embutida em ingles", liga(ling_legenda(), emb, 4) == 1);
  confere("a escolha local continua ganhando da conta",
          (ling_local_legenda("es"), !strcmp(ling_legenda(), "es")));
  ling_local_legenda("");

  printf("-- variantes de codigo da conta\n");
  { static const struct { const char *conta; int faixa; } V[] = {
      { "pt-BR", 2 }, { "pt-br", 2 }, { "por", 2 }, { "pt", 2 },
      { "es-419", 0 }, { "zh-CN", 3 }, { "eng", 1 },
    };
    size_t k;
    for (k = 0; k < sizeof V / sizeof *V; k++) {
      char o[64];
      ajustes_aplicar_blob(blob(V[k].conta));
      snprintf(o, sizeof o, "conta \"%s\" liga a faixa %d", V[k].conta, V[k].faixa);
      confere(o, liga(ling_legenda(), emb, 4) == V[k].faixa);
    } }

  printf("-- conta sem idioma: cai na ultima escolha a mao, nunca \"nenhuma\" calada\n");
  ajustes_aplicar_blob(blob(""));
  p = legmem_preferencia(ling_legenda(), NULL, "en", &origem);
  confere("conta vazia -> ultima escolha a mao (en)", !strcmp(p, "en") && origem == LEGMEM_DE_ULTIMA);
  // "forced" is a sentinel of the official app ("Use forced subtitles"), not a language:
  // as code it matches no track, and the island said "no subtitle in FORCED". It counts
  // as an account with no language.
  ajustes_aplicar_blob(blob("forced"));
  confere("conta \"forced\" nao vira idioma", !strcmp(ling_legenda(), ""));
  p = legmem_preferencia(ling_legenda(), NULL, "pt", &origem);
  confere("conta \"forced\" -> ultima escolha a mao (pt)", !strcmp(p, "pt") && origem == LEGMEM_DE_ULTIMA);
  // "none" in the account is the person asking for none; it still applies without a manual choice.
  ajustes_aplicar_blob(blob("none"));
  confere("conta \"none\" sem escolha a mao: nenhuma", liga(legmem_preferencia(ling_legenda(), NULL, "", &origem), emb, 4) == LING_AUTO_NADA);

  printf("-- troca de perfil: A com en/fr/es, B sem as chaves (revisao P2)\n");
  ling_local_legenda(""); ling_local_legenda2(""); ling_local_audio("");
  ajustes_idiomas_da_conta("{\"features\":{\"player_settings\":{"
    "\"subtitle_preferred_language\":\"en\",\"subtitle_secondary_language\":\"fr\","
    "\"preferred_audio_language\":\"es\"}}}");
  confere("perfil A: legenda en, secundaria fr, audio es",
          !strcmp(ling_legenda(), "en") && !strcmp(ling_legenda2(), "fr") && !strcmp(ling_audio(), "es"));
  ajustes_idiomas_da_conta("{}");
  confere("blob do B sem as chaves: nada do A sobra",
          !ling_legenda()[0] && !ling_legenda2()[0] && !ling_audio()[0]);
  ajustes_idiomas_da_conta("{\"features\":{\"player_settings\":{"
    "\"subtitle_preferred_language\":\"en\",\"preferred_audio_language\":\"es\"}}}");
  ajustes_aplicar_blob("{\"features\":{}}");
  confere("blob APLICADO sem as chaves tambem limpa", !ling_legenda()[0] && !ling_audio()[0]);
  ajustes_idiomas_da_conta("{\"features\":{\"player_settings\":{"
    "\"subtitle_preferred_language\":\"en\",\"preferred_audio_language\":\"es\"}}}");
  ajustes_idiomas_da_conta(NULL);                  // sync_reaplicar_ajustes (troca de perfil)
  confere("troca de perfil limpa os idiomas da conta antes do blob novo",
          !ling_legenda()[0] && !ling_audio()[0]);
  ling_local_audio("de");
  ajustes_idiomas_da_conta("{}");
  confere("a escolha local de audio sobrevive a limpeza", !strcmp(ling_audio(), "de"));
  ling_local_audio("");

  printf("-- chaves parciais: so o audio, so a secundaria\n");
  ajustes_idiomas_da_conta("{\"features\":{\"player_settings\":{"
    "\"subtitle_preferred_language\":\"en\",\"subtitle_secondary_language\":\"fr\","
    "\"preferred_audio_language\":\"es\"}}}");
  ajustes_idiomas_da_conta("{\"features\":{\"player_settings\":{\"preferred_audio_language\":\"ja\"}}}");
  confere("so audio: audio ja, legendas da conta vazias",
          !strcmp(ling_audio(), "ja") && !ling_legenda()[0] && !ling_legenda2()[0]);
  ajustes_idiomas_da_conta("{\"features\":{\"player_settings\":{\"subtitle_secondary_language\":\"it\"}}}");
  confere("so secundaria: secundaria it, principal e audio vazios",
          !strcmp(ling_legenda2(), "it") && !ling_legenda()[0] && !ling_audio()[0]);

  printf("-- segundo idioma de audio (secondary_preferred_audio_language)\n");
  ling_local_legenda(""); ling_local_legenda2(""); ling_local_audio(""); ling_local_audio2("");
  ajustes_idiomas_da_conta("{\"features\":{\"player_settings\":{"
    "\"preferred_audio_language\":\"es\",\"secondary_preferred_audio_language\":\"en\"}}}");
  confere("conta: audio es, segundo en", !strcmp(ling_audio(), "es") && !strcmp(ling_audio2(), "en"));
  ajustes_idiomas_da_conta("{}");
  confere("blob sem a chave: segundo vazio", !ling_audio2()[0]);
  ajustes_idiomas_da_conta("{\"features\":{\"player_settings\":{\"secondary_preferred_audio_language\":\"DEVICE\"}}}");
  confere("sentinela DEVICE: segundo vazio", !ling_audio2()[0]);

  printf("-- o log separa o que a conta diz do que vale\n");
  ling_local_legenda("es");
  ajustes_idiomas_da_conta(blob("en"));           // a linha sai daqui (grep no .sh)
  ling_local_legenda("");

  printf("%s\n", falhas ? "FALHOU" : "PASSOU");
  return falhas ? 1 : 0;
}
