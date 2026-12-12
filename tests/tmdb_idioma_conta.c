// #187: "FROM THE INTERFACE" DOES NOT GO UP TO THE ACCOUNT.
//
// The report: Guide in Korean on an account with tmdb_language "ru". The 1.5.3 record
// (29/09) showed, on the same startup, `tmdb_language="ru" nao reconhecido; mantido` and
// `1 ajuste(s) desta TV entram no blob da conta`: the TV stayed at index 0 ("Da interface",
// From the interface) and the stitching wrote the sentinel "interface" over the "ru". This
// test pins both ends:
//   1. local value 0 never writes "interface" into the blob (the key stays intact);
//   2. a language really chosen still goes up ("ko" for 한국어);
//   3. the account's "ru" still arrives as Русский / ru-RU;
//   4. the record's diagnostic line says what the TV asks for and what the account has.
#include "../src/ajustes.c"
#include <assert.h>

static const char *BLOB =
  "{\"tmdb_settings\":{\"tmdb_enabled\":{\"type\":\"boolean\",\"value\":true},"
  "\"tmdb_language\":{\"type\":\"string\",\"value\":\"ru\"}}}";

int main(void) {
  char *out = NULL;

  // 1. Local "From the interface", account "ru": nothing goes up.
  valor[AJ_TMDB_IDIOMA] = 0;
  assert(ajustes_mesclar_blob(BLOB, &out) == 0);
  assert(out == NULL);

  // 2. A really chosen local value goes up with the web's code.
  valor[AJ_TMDB_IDIOMA] = 9;   // 한국어
  assert(!strcmp(ajustes_tmdb_idioma(), "ko-KR"));
  assert(ajustes_mesclar_blob(BLOB, &out) == 1);
  assert(out && strstr(out, "\"value\":\"ko\"") && !strstr(out, "interface"));
  free(out); out = NULL;
  ajustes_tmdb_idioma_relatar(BLOB);

  // 3. A conta manda "ru": vira Русский e o TMDB recebe ru-RU.
  valor[AJ_TMDB_IDIOMA] = 0;
  ajustes_aplicar_blob(BLOB);
  assert(valor[AJ_TMDB_IDIOMA] == 13);
  assert(!strcmp(ajustes_tmdb_idioma(), "ru-RU"));
  assert(ajustes_mesclar_blob(BLOB, &out) == 0);   // igual a conta: nada sobe
  ajustes_tmdb_idioma_relatar(BLOB);

  // 4. Old account with a region ("pt-br", 22 logs in D1): becomes Portugues (Brasil), not
  // "not recognised; kept". "pt-pt" stays exact.
  valor[AJ_TMDB_IDIOMA] = 0;
  ajustes_aplicar_blob("{\"tmdb_settings\":{\"tmdb_language\":{\"type\":\"string\",\"value\":\"pt-br\"}}}");
  assert(valor[AJ_TMDB_IDIOMA] == 1);
  assert(!strcmp(ajustes_tmdb_idioma(), "pt-BR"));
  ajustes_aplicar_blob("{\"tmdb_settings\":{\"tmdb_language\":{\"type\":\"string\",\"value\":\"pt-pt\"}}}");
  assert(valor[AJ_TMDB_IDIOMA] == 7);

  printf("ok: tmdb_idioma_conta\n");
  return 0;
}
