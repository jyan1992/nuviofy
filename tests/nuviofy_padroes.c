// Casa (2026-12-13): the factory values of Nuviofy (see ajustes_ux_padrao.inc) must survive the
// first two starts. The one-time migrations of older versions used to run on the second one.
#undef NDEBUG
#include <assert.h>
#include "../src/ajustes.c"

int main(void) {
  char dir[] = "/tmp/nuviofy-padroes.XXXXXX", path[700];
  int start, i, bad = 0;
  assert(mkdtemp(dir));
  setenv("NUVIO_DADOS", dir, 1);   // otherwise the files land in the home folder
  dados_iniciar(dir);
  for (start = 0; start < 3; start++) {
    ajustes_dir(dir);
    for (i = 0; i < AJ_N; i++) {
      if (OPCOES[i].tipo == OP_ACAO || OPCOES[i].tipo == OP_LEITURA) continue;
      if (i == AJ_FIL_LIMITE) continue;   // a mirror of fileiras.c
      if (valor[i] != valorPadrao[i]) {
        printf("start %d: %s is %d, factory %d\n", start, CHAVE[i], valor[i], valorPadrao[i]);
        bad++;
      }
    }
    assert(ajustes_nota_fonte(0) == 3 && ajustes_nota_fonte(1) == 1 && ajustes_nota_fonte(5) == 0);
  }
  assert(!bad);
  assert(ajustes_home_nuviofy());
  assert(valor[AJ_IDIOMA] == 0 && valor[AJ_AUDIO_OFFSET] == 0);
  assert(!strcmp(CHAVE[AJ_TMDB_CHAVE], "-tmdbChave") && OPCOES[AJ_TMDB_CHAVE].tipo == OP_ACAO);

  // The key: refused when it is not 32 hex digits, kept across a start, never shown whole.
  assert(!tmdbChaveDefinir("abc") && !desc_chave_tmdb_reserva()[0]);
  assert(tmdbChaveDefinir("0123456789abcdef0123456789abcdef"));
  desc_tmdb_definir("ffffffffffffffffffffffffffffffff");   // the account's key does not win
  assert(!strcmp(desc_chave_tmdb_reserva(), "0123456789abcdef0123456789abcdef"));
  tmdbChaveTela[0] = 0; tmdbChaveCarregar();
  assert(!strcmp(tmdbChaveMascarada(), "····cdef"));
  assert(tmdbChaveDefinir(""));
  assert(!strcmp(desc_chave_tmdb_reserva(), "ffffffffffffffffffffffffffffffff"));
  snprintf(path, sizeof path, "rm -rf '%s'", dir);
  return system(path) ? 1 : (puts("nuviofy_padroes: ok"), 0);
}
