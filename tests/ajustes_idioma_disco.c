// #129: THE LANGUAGE OF SUBTITLES AND AUDIO CHOSEN ON THE TV SURVIVES STARTUP.
//
// The report: "I chose English for subtitles and audio, I leave the settings and it
// is not saved; the next film does not turn on English subtitles". ajustes.txt was
// receiving "legendaIdioma 3" correctly: what was losing was the READING.
// ajustes_dir reads the file passing each value through limita(), which for the two
// language lines queries nValores() -> nLingua. And nLingua was only filled by
// rotulosDeIdioma(), called AFTER the reading loop: at startup the list had
// "1 value", every index >= 1 was refused as out of range, and the subtitles went
// back to "Da conta" and the audio to "Original".
//
// This test writes the file as gravar() would write it, reads it with ajustes_dir in
// a process that never opened the Settings screen (nLingua zeroed, same as at
// startup), and checks the index AND what reaches linguas.c, which is what the
// player queries (ling_legenda/ling_audio).
#include "../src/ajustes.c"
#include "nvtmp.h"
#include <assert.h>
#include <unistd.h>

// The module goes back to the state of a process that has just opened: this is what
// separates one case from the next (the file is the only thing that crosses a startup).
static void reiniciarIdioma(void) {
  valor[AJ_IDIOMA] = 0;
  idiomaEfetivo = IDIOMA_EN;
  idiomaPosArranque = 0;
  idiomaUltimaFonte = -1;
  idiomaFonteGravada = IDA_PADRAO;
  sistemaLoc[0] = contaTmdbLing[0] = contaLegLing[0] = 0;
}
static void escrever(const char *caminho, const char *texto) {
  FILE *f = fopen(caminho, "w");
  assert(f);
  fputs(texto, f);
  fclose(f);
}
// The number of a "key N" line of the file, or -1 if it does not exist.
static int linhaDoArquivo(const char *caminho, const char *chave) {
  char linha[96], k[64];
  int v, achou = -1;
  FILE *f = fopen(caminho, "r");
  assert(f);
  while (fgets(linha, sizeof linha, f))
    if (sscanf(linha, "%63s %d", k, &v) == 2 && !strcmp(k, chave)) achou = v;
  fclose(f);
  return achou;
}

int main(void) {
  char dir[NVT_MAX]; nvt_set(dir, sizeof dir, "/nuvio-aj-idioma-XXXXXX");
  char caminho[700];
  FILE *f;
  int en = -1, es = -1, i, failures = 0;
  assert(mkdtemp(dir));
  // Real data folder: the brand migrations (resolution, appearance, depth...) record
  // the brand on the first pass and stop running, and their gravar() runs AFTER the
  // restored language. Without a folder they rewrote the file on every reading and
  // would hide the wrong write of an earlier migration (the trailer sound one, #509).
  { char dirDados[NVT_MAX]; nvt_set(dirDados, sizeof dirDados, "/nuvio-aj-dados-XXXXXX");
    assert(mkdtemp(dirDados));
    setenv("NUVIO_DADOS", dirDados, 1);
    dados_iniciar(dirDados); }
  for (i = 0; i < ling_opcao_n(); i++) {
    if (!strcmp(ling_opcao_codigo(i), "en")) en = i;
    if (!strcmp(ling_opcao_codigo(i), "es")) es = i;
  }
  assert(en > 1 && es > 1);
  assert(nLingua == 0);   // the startup state: the screen never opened

  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);
  f = fopen(caminho, "w");
  assert(f);
  fprintf(f, "legendaIdioma %d\naudioIdioma %d\n", en, es);
  fclose(f);

  ajustes_dir(dir);
  assert(valor[AJ_LEG_LINGUA] == en);
  assert(valor[AJ_AUD_LINGUA] == es);
  assert(!strcmp(ling_legenda(), "en"));
  assert(!strcmp(ling_audio(), "es"));

  // The account with another language does not undo this TV's choice (linguas.c: the
  // local one wins). And the blob of the "[ajustes] idiomas da conta" line from the report.
  ajustes_aplicar_blob("{\"features\":{\"player_settings\":{"
    "\"subtitle_preferred_language\":{\"type\":\"string\",\"value\":\"pt-br\"},"
    "\"preferred_audio_language\":{\"type\":\"string\",\"value\":\"\"}}}}");
  assert(valor[AJ_LEG_LINGUA] == en);
  assert(valor[AJ_AUD_LINGUA] == es);
  assert(!strcmp(ling_legenda(), "en"));
  assert(!strcmp(ling_audio(), "es"));

  // OPENING THE SETTINGS SCREEN does not reset the choice (#129, the field cause):
  // conferirPadroes compared the language against n=2 of the table and sent everything
  // back to "Da conta": "padrao fora da lista em 4 (\"Idioma do áudio\")".
  ajustes_iniciar();
  assert(valor[AJ_LEG_LINGUA] == en);
  assert(valor[AJ_AUD_LINGUA] == es);
  ajustes_iniciar();
  assert(valor[AJ_LEG_LINGUA] == en);

  // What stayed on disk is still the choice, for the next startup.
  { char linha[96]; int achouLeg = 0;
    f = fopen(caminho, "r");
    assert(f);
    while (fgets(linha, sizeof linha, f)) {
      int v;
      if (sscanf(linha, "legendaIdioma %d", &v) == 1) { assert(v == en); achouLeg = 1; }
    }
    fclose(f);
    assert(achouLeg); }

  // ---- AUTOMATIC INTERFACE LANGUAGE -------------------------------------
  // Each case starts from a file written by hand, like one from an earlier version or
  // from a new TV, and reads it with ajustes_dir in a clean state.
  unlink(caminho);

  // (1) New TV: no file -> automatic, and with no account nor TV, English.
  reiniciarIdioma();
  ajustes_dir(dir);
  assert(valor[AJ_IDIOMA] == 0 && ajustes_idioma() == IDIOMA_EN);

  // (2) FILE FROM BEFORE THE MARK: "idioma 0" (or 1) without idiomaAutoLocal and a
  // manual choice, no matter what the account says afterwards.
  escrever(caminho, "idioma 0\n");
  reiniciarIdioma();
  ajustes_dir(dir);
  assert(valor[AJ_IDIOMA] == 1 && ajustes_idioma() == IDIOMA_PT);
  ajustes_aplicar_blob("{\"features\":{\"tmdb_settings\":{"
    "\"tmdb_language\":{\"type\":\"string\",\"value\":\"ro-RO\"}}}}");
  assert(ajustes_idioma() == IDIOMA_PT);          // a conta nao desfaz a escolha
  assert(valor[AJ_IDIOMA] == 1);
  escrever(caminho, "idioma 1\n");
  reiniciarIdioma();
  ajustes_dir(dir);
  assert(valor[AJ_IDIOMA] == 2 && ajustes_idioma() == IDIOMA_EN);
  escrever(caminho, "idioma 7\nidiomaAutoLocal 0\n");
  reiniciarIdioma();
  ajustes_dir(dir);
  assert(valor[AJ_IDIOMA] == 8 && ajustes_idioma() == IDIOMA_ES);   // marca 0 = manual

  // #509: migrating trailer sound must preserve language on disk and reload.
  for (i = 0; i < 3; i++) {
    escrever(caminho, i == 0 ?
      "idioma 0\nidiomaAutoLocal 0\ntrailerDetalheSomLocal 0\n" : i == 1 ?
      "idioma 0\ntrailerDetalheSomLocal 0\n" :
      "idioma 0\nidiomaAutoLocal 1\ntrailerDetalheSomLocal 0\n");
    reiniciarIdioma();
    ajustes_dir(dir);
    assert(ajustes_idioma() == IDIOMA_PT);
    assert(linhaDoArquivo(caminho, "idioma") == IDIOMA_PT);
    assert(linhaDoArquivo(caminho, "idiomaAutoLocal") == (i == 2));
    assert(linhaDoArquivo(caminho, "trailerDetalheSomLocal") == 1);
    assert(ajustes_trailer_som());
    reiniciarIdioma();
    ajustes_dir(dir);
    assert(ajustes_idioma() == IDIOMA_PT);
    assert((valor[AJ_IDIOMA] == 0) == (i == 2));
    assert(ajustes_trailer_som());
  }

  // (3) AUTOMATIC: the saved one is the last resolved (the TV opens on it), and the
  // account corrects it when it arrives. Order: tmdb_language, then subtitle.
  escrever(caminho, "idioma 2\nidiomaAutoLocal 1\nidiomaFonteLocal 3\n");
  reiniciarIdioma();
  ajustes_dir(dir);
  assert(valor[AJ_IDIOMA] == 0 && ajustes_idioma() == IDIOMA_RO);
  ajustes_aplicar_blob("{\"features\":{\"tmdb_settings\":{"
    "\"tmdb_language\":{\"type\":\"string\",\"value\":\"pt-BR\"}}}}");
  assert(ajustes_idioma() == IDIOMA_PT);
  assert(valor[AJ_IDIOMA] == 0);                  // continua automatico
  assert(!strcmp(contaTmdbLing, "pt-BR"));
  // Em disco: idioma em vigor, marca de automatico ligada e a fonte (tmdb = 0).
  assert(linhaDoArquivo(caminho, "idioma") == IDIOMA_PT);
  assert(linhaDoArquivo(caminho, "idiomaAutoLocal") == 1);
  assert(linhaDoArquivo(caminho, "idiomaFonteLocal") == IDA_TMDB);
  // The same blob again changes nothing (no re-resolution loop).
  ajustes_aplicar_blob("{\"features\":{\"tmdb_settings\":{"
    "\"tmdb_language\":{\"type\":\"string\",\"value\":\"pt-BR\"}}}}");
  assert(ajustes_idioma() == IDIOMA_PT);
  // Sem tmdb_language (nulo), o idioma de legenda decide.
  ajustes_aplicar_blob("{\"features\":{\"tmdb_settings\":{"
    "\"tmdb_language\":{\"type\":\"string\",\"value\":null}},"
    "\"player_settings\":{\"subtitle_preferred_language\":"
    "{\"type\":\"string\",\"value\":\"ukr\"}}}}");
  assert(ajustes_idioma() == IDIOMA_UK);
  assert(linhaDoArquivo(caminho, "idiomaFonteLocal") == IDA_LEGENDA);
  // With neither of the two, it falls back to the TV's locale and then English.
  strcpy(sistemaLoc, "fr-FR");
  ajustes_aplicar_blob("{\"features\":{\"player_settings\":{"
    "\"subtitle_preferred_language\":{\"type\":\"string\",\"value\":\"none\"}}}}");
  assert(ajustes_idioma() == IDIOMA_FR);
  assert(linhaDoArquivo(caminho, "idiomaFonteLocal") == IDA_SISTEMA);
  sistemaLoc[0] = 0;
  ajustes_aplicar_blob("{\"features\":{\"player_settings\":{"
    "\"subtitle_preferred_language\":{\"type\":\"string\",\"value\":\"\"}}}}");
  assert(ajustes_idioma() == IDIOMA_EN);

  // (4) Came from the ACCOUNT in the previous startup: in the next one, ajustes_dir plus
  // the last resolved, and the TV's locale does not knock it down before the blob arrives.
  escrever(caminho, "idioma 3\nidiomaAutoLocal 1\nidiomaFonteLocal 1\n");
  reiniciarIdioma();
  ajustes_dir(dir);
  setenv("NUVIO_LOCALE", "en-US", 1);
  ajustes_idioma_auto_iniciar(NULL);
  assert(ajustes_idioma() == IDIOMA_UK);          // of the account's subtitle, saved
  assert(idiomaFonteGravada == IDA_LEGENDA);
  // What came from the TV, however, is redone at startup (the TV may have changed language).
  escrever(caminho, "idioma 3\nidiomaAutoLocal 1\nidiomaFonteLocal 2\n");
  reiniciarIdioma();
  ajustes_dir(dir);
  setenv("NUVIO_LOCALE", "de-DE", 1);
  ajustes_idioma_auto_iniciar(NULL);
  assert(ajustes_idioma() == IDIOMA_DE);

  // (5) THE MANUAL CHOICE WINS AND TURNS THE AUTOMATIC OFF; "Automático" turns it back on.
  escrever(caminho, "idioma 2\nidiomaAutoLocal 1\nidiomaFonteLocal 0\n");
  reiniciarIdioma();
  ajustes_dir(dir);
  strcpy(contaTmdbLing, "es-419");
  idiomaResolver(0);
  assert(ajustes_idioma() == IDIOMA_ES);
  valor[AJ_IDIOMA] = 1 + IDIOMA_DE;               // a pessoa escolheu Deutsch
  idiomaEscolhido();
  gravar();
  assert(ajustes_idioma() == IDIOMA_DE);
  assert(linhaDoArquivo(caminho, "idioma") == IDIOMA_DE);
  assert(linhaDoArquivo(caminho, "idiomaAutoLocal") == 0);
  ajustes_aplicar_blob("{\"features\":{\"tmdb_settings\":{"
    "\"tmdb_language\":{\"type\":\"string\",\"value\":\"fr\"}}}}");
  assert(ajustes_idioma() == IDIOMA_DE);          // the account no longer changes it
  reiniciarIdioma();
  ajustes_dir(dir);                               // e sobrevive ao reinicio
  assert(valor[AJ_IDIOMA] == 1 + IDIOMA_DE && ajustes_idioma() == IDIOMA_DE);
  valor[AJ_IDIOMA] = 0;                           // chose "Automático" again
  strcpy(contaTmdbLing, "fr");
  idiomaEscolhido();
  gravar();
  assert(ajustes_idioma() == IDIOMA_FR);          // resolve na hora
  assert(linhaDoArquivo(caminho, "idiomaAutoLocal") == 1);
  // The manual choice goes through the account's layout blob without being rewritten:
  // "idioma" is local and never goes up.
  assert(!somenteDesteAparelho(AJ_IDIOMA) && ajustePortavel(AJ_IDIOMA));

  // (6) THE 22 OF 2026-09. The number saved on disk is the IDIOMA_* (the old ones do not
  // move), and the manual choice of any of them survives the restart.
  escrever(caminho, "idioma 27\nidiomaAutoLocal 0\n");
  reiniciarIdioma();
  ajustes_dir(dir);
  assert(valor[AJ_IDIOMA] == 1 + IDIOMA_JA && ajustes_idioma() == IDIOMA_JA);
  escrever(caminho, "idioma 29\nidiomaAutoLocal 0\n");
  reiniciarIdioma();
  ajustes_dir(dir);
  assert(ajustes_idioma() == IDIOMA_ZHTW);
  escrever(caminho, "idioma 31\nidiomaAutoLocal 0\n");       // outside the append-only language range
  reiniciarIdioma();
  ajustes_dir(dir);
  assert(ajustes_idioma() == IDIOMA_EN);
  // Automatic with the account in European Portuguese, traditional Chinese and Norwegian.
  escrever(caminho, "");
  reiniciarIdioma();
  ajustes_dir(dir);
  strcpy(contaTmdbLing, "pt-PT");   idiomaResolver(0);   assert(ajustes_idioma() == IDIOMA_PTPT);
  strcpy(contaTmdbLing, "zh-Hant"); idiomaResolver(0);   assert(ajustes_idioma() == IDIOMA_ZHTW);
  strcpy(contaTmdbLing, "zh");      idiomaResolver(0);   assert(ajustes_idioma() == IDIOMA_ZHCN);
  strcpy(contaTmdbLing, "nb");      idiomaResolver(0);   assert(ajustes_idioma() == IDIOMA_NO);
  strcpy(contaTmdbLing, "");        strcpy(contaLegLing, "gre"); idiomaResolver(0);
  assert(ajustes_idioma() == IDIOMA_EL);
  // "Da interface" in the language of the metadata: the code TMDB understands, one per
  // language (bokmal is "nb", not "no"; Brazilian and European Portuguese differ).
  { static const char *const TMDB[IDIOMA_N] = {
      "pt-BR", "en-US", "ro-RO", "uk-UA", "ru-RU", "fr-FR", "de-DE", "es-ES", "it-IT",
      "nl-NL", "pl-PL", "tr-TR", "pt-PT", "sv-SE", "da-DK", "nb-NO", "cs-CZ", "sk-SK",
      "sl-SI", "hu-HU", "lt-LT", "bs-BA", "sr-RS", "bg-BG", "el-GR", "id-ID", "vi-VN",
      "ja-JP", "zh-CN", "zh-TW", "ar-SA" };
    int i;
    valor[AJ_TMDB_IDIOMA] = 0;
    for (i = 0; i < IDIOMA_N; i++) {
      valor[AJ_IDIOMA] = 1 + i;
      assert(ajustes_idioma() == i);
      assert(!strcmp(ajustes_tmdb_idioma(), TMDB[i]));
    } }
  // The "Idioma dos metadados" list grew at the end: the 14 old indexes still point at
  // the same codes.
  valor[AJ_IDIOMA] = 1 + IDIOMA_EN;
  valor[AJ_TMDB_IDIOMA] = 1;  assert(!strcmp(ajustes_tmdb_idioma(), "pt-BR"));
  valor[AJ_TMDB_IDIOMA] = 7;  assert(!strcmp(ajustes_tmdb_idioma(), "pt-PT"));
  valor[AJ_TMDB_IDIOMA] = 13; assert(!strcmp(ajustes_tmdb_idioma(), "ru-RU"));
  valor[AJ_TMDB_IDIOMA] = 31; assert(!strcmp(ajustes_tmdb_idioma(), "zh-TW"));
  valor[AJ_TMDB_IDIOMA] = 0;

  // ---- MIGRATION idiomas-206 (#429) --------------------------------------
  // A build that put hr/sr/bs IN THE MIDDLE of the list (16-18) could write indexes up
  // to 33; only those three numbers identify it without ambiguity. 33 goes back to
  // being "~" (-3) and the file is rewritten. Indexes 17-30 existed before with another
  // language: changing them would switch the language of whoever never saw the window,
  // so they stay as they are.
  { char marca[700];
    snprintf(marca, sizeof marca, "%s/idiomas-206.txt", getenv("NUVIO_DADOS"));
    unlink(marca);
    escrever(caminho, "legendaIdioma 33\naudioIdioma 31\nlegendaSecundariaIdioma 16\n");
    reiniciarIdioma();
    ajustes_dir(dir);
    assert(valor[AJ_LEG_LINGUA] == LING_OPC_ORIGINAL);            // 33 -> "~"
    assert(valor[AJ_AUD_LINGUA] == LING_OPC_ORIGINAL - 2);        // 31 -> 28 ("vi")
    assert(valor[AJ_LEG_LINGUA2] == 16);                          // ambiguo: fica
    assert(linhaDoArquivo(caminho, "legendaIdioma") == LING_OPC_ORIGINAL);
    assert(linhaDoArquivo(caminho, "audioIdioma") == LING_OPC_ORIGINAL - 2);
    // A marca impede segunda passagem: reescrever 33 e ler de novo nao mexe.
    escrever(caminho, "legendaIdioma 33\n");
    reiniciarIdioma();
    ajustes_dir(dir);
    assert(valor[AJ_LEG_LINGUA] == 33);
    // An old file (up to index 30) passes intact, even without the mark: removing the
    // mark and reading a real language index shifts nothing.
    unlink(marca);
    escrever(caminho, "legendaIdioma 16\naudioIdioma 30\n");
    reiniciarIdioma();
    ajustes_dir(dir);
    assert(valor[AJ_LEG_LINGUA] == 16 && !strcmp(ling_legenda(), "id"));
    assert(valor[AJ_AUD_LINGUA] == LING_OPC_ORIGINAL);       // "~" intacto
  }

  // es-419 in the account: read + merge keeps "es-419" (it does not shrink to "es");
  // Official NuvioTV 9f17e8bf4abc799dc8c832d2894a8b3b166e4353 maps
  // es-419 to es-MX in TmdbMetadataService.normalizeTmdbLanguage (line 1215),
  // then passes it to getMovieDetails/getTvDetails (lines 100-101).
  // https://github.com/NuvioMedia/NuvioTV/blob/9f17e8bf4abc799dc8c832d2894a8b3b166e4353/app/src/main/java/com/nuvio/tv/core/tmdb/TmdbMetadataService.kt#L1202
  {
    const char *blob = "{\"features\":{\"tmdb_settings\":{\"tmdb_language\":\"es-419\"}}}";
    char *m = NULL;
    valor[AJ_TMDB_IDIOMA] = 0;
    ajustes_aplicar_blob(blob);
    assert(valor[AJ_TMDB_IDIOMA] == 33 && !strcmp(ajustes_tmdb_idioma(), "es-MX"));
    ajustes_mesclar_blob(blob, &m);
    assert(!m || strstr(m, "\"es-419\""));
    free(m); m = NULL;
    assert(definirValorDireto(AJ_TMDB_IDIOMA, 3)); // Explicit Spanish choice.
    ajustes_mesclar_blob(blob, &m);
    assert(m && strstr(m, "\"tmdb_language\":\"es\""));
    free(m); m = NULL;
    assert(definirValorDireto(AJ_TMDB_IDIOMA, 33));
    ajustes_mesclar_blob("{\"features\":{\"tmdb_settings\":{\"tmdb_language\":\"pt\"}}}", &m);
    assert(m && strstr(m, "\"es-419\""));
    free(m); m = NULL;
    // Isolated preservation guard: "pt-BR" only falls back to "pt".
    escrever(caminho, "");
    ajustes_dir(dir);
    valor[AJ_TMDB_IDIOMA] = 0;
    ajustes_aplicar_blob("{\"features\":{\"tmdb_settings\":{\"tmdb_language\":\"pt-BR\"}}}");
    assert(valor[AJ_TMDB_IDIOMA] == 1);
    ajustes_mesclar_blob("{\"features\":{\"tmdb_settings\":{\"tmdb_language\":\"pt-BR\"}}}", &m);
    assert(!m || strstr(m, "\"pt-BR\""));
    free(m);
  }

  // P1: a prior explicit choice (including its persisted marker) must not
  // authorize shortening a later regional language imported from the account.
  {
    const char *codes[] = { "pt-BR", "es-ES", "PT-br", "ES-es" };
    for (int wrapped = 0; wrapped < 2; wrapped++) {
      for (int i = 0; i < 4; i++) {
        char blob[256], actual[128];
        char *m = NULL;
        escrever(caminho, "tmdb_language 2\ntmdbIdiomaEscolhaLocal 1\n");
        ajustes_dir(dir);
        assert(definirValorDireto(AJ_TMDB_IDIOMA, 3));
        ajustes_dir(dir);
        snprintf(blob, sizeof blob, wrapped
          ? "{\"features\":{\"tmdb_settings\":{\"tmdb_language\":{\"type\":\"string\",\"value\":\"%s\"}}}}"
          : "{\"features\":{\"tmdb_settings\":{\"tmdb_language\":\"%s\"}}}", codes[i]);
        ajustes_aplicar_blob(blob);
        assert(valor[AJ_TMDB_IDIOMA] == (i % 2 ? 3 : 1));
        ajustes_dir(dir); // The imported value must also survive a restart.
        ajustes_mesclar_blob(blob, &m);
        if (m && (!textoCruDoBlob(m, m + strlen(m), "tmdb_language", actual, sizeof actual) ||
                  strcmp(actual, codes[i]))) {
          fprintf(stderr, "FAIL P1: prior explicit choice shortened %s (wrapped=%d)\n", codes[i], wrapped);
          failures++;
        }
        free(m);
      }
    }
  }

  // P2: pre-update choices have no marker. A differing saved choice still
  // pushes, including when protected local settings prevent account import.
  {
    const int indices[] = { 1, 2, 3, 33 };
    const char *codes[] = { "pt", "en", "es", "es-419" };
    for (int i = 0; i < 4; i++) {
      char saved[80], expected[80];
      char *m = NULL;
      snprintf(saved, sizeof saved, "tmdb_language %d\n", indices[i]);
      escrever(caminho, saved);
      ajustes_dir(dir);
      ajustes_mesclar_blob("{\"features\":{\"tmdb_settings\":{\"tmdb_language\":\"fr\"}}}", &m);
      snprintf(expected, sizeof expected, "\"tmdb_language\":\"%s\"", codes[i]);
      if (!m || !strstr(m, expected)) {
        fprintf(stderr, "FAIL P2: pre-update choice %s did not push\n", codes[i]);
        failures++;
      }
      free(m);
    }
  }

  // A differing protected Legacy choice must push without reselecting it.
  escrever(caminho, "tmdb_language 3\n");
  ajustes_dir(dir);
  valor[AJ_TMDB_IDIOMA] = 3;
  assert(definirValorDireto(AJ_TMDB_ARTE, !valor[AJ_TMDB_ARTE]));
  {
    const char *blob = "{\"features\":{\"tmdb_settings\":{\"tmdb_language\":{\"type\":\"string\",\"value\":\"es-419\"}}}}";
    char *m = NULL;
    ajustes_mesclar_blob(blob, &m);
    if (!m || !strstr(m, "\"value\":\"es\"")) {
      fputs("FAIL P2: protected pre-update choice did not push\n", stderr);
      failures++;
    }
    free(m);
    assert(definirValorDireto(AJ_TMDB_IDIOMA, 2));
    ajustes_mesclar_blob(blob, &m);
    assert(m && strstr(m, "\"value\":\"en\""));
    free(m);
    ajustes_dir(dir); // Explicit choice must survive a restart.
    ajustes_mesclar_blob(blob, &m);
    assert(m && strstr(m, "\"value\":\"en\""));
    free(m);
  }
  valor[AJ_IDIOMA] = 1 + IDIOMA_PT;
  idiomaEscolhido();
  if (strcmp(i18n(V_TMDB_LING[33]), "Espanhol (América Latina)")) {
    fputs("FAIL P2: pt-BR metadata label is not Portuguese\n", stderr);
    failures++;
  }
  valor[AJ_IDIOMA] = 1 + IDIOMA_EN;
  idiomaEscolhido();
  assert(!strcmp(i18n(V_TMDB_LING[33]), "Spanish (Latin America)"));
  valor[AJ_IDIOMA] = 1 + IDIOMA_ES;
  idiomaEscolhido();
  assert(!strcmp(i18n(V_TMDB_LING[33]), "Español (Latinoamérica)"));

  unlink(caminho);
  { char tmp[700]; snprintf(tmp, sizeof tmp, "%s/ajustes.tmp", dir); unlink(tmp); }
  rmdir(dir);
  puts(failures ? "ajustes_idioma_disco: FAILED" : "ajustes_idioma_disco: ok");
  return failures ? 1 : 0;
}
