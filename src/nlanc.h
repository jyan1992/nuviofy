// "HIDE UNRELEASED" (hideUnreleasedContent) FOR WHAT COMES FROM THE CATALOGUE.
//
// The setting existed and only the Library read it (biblioteca.c). The Home rows and the
// grid of a collection / "Ver tudo" showed a 2099 film even with it on (issue #369, item 1).
//
// The rule is the only one the catalogue proves: the YEAR that opens `CatItem.meta`
// ("2099", "2099  ·  120 min", "2099-") is GREATER than the current year. With no year in
// the meta (many addons do not send releaseInfo) nothing is hidden: there is no way to
// know, and hiding would make good titles disappear. A title that premieres later this
// year also stays: the meta only has the year, not the date.
#ifndef NV_NLANC_H
#define NV_NLANC_H
// 1 = the meta starts with a 4-digit year and it is > anoAtual.
// Header only: descoberta.c is used by many tests with a fixed list of sources.
static inline int nlanc_meta_futuro(const char *meta, int anoAtual) {
  int ano = 0;
  if (!meta) return 0;
  for (int i = 0; i < 4; i++) {
    if (meta[i] < '0' || meta[i] > '9') return 0;
    ano = ano * 10 + (meta[i] - '0');
  }
  // "20245" nao e ano: o quinto digito invalida a leitura.
  if (meta[4] >= '0' && meta[4] <= '9') return 0;
  return ano > anoAtual;
}
#endif
