// Casa (2026-12-12): spin-offs with the searched name inside are another work.
#include "../src/trailerbusca.c"
#include <assert.h>
char *rede_postar(const char *u, int t, const char *const *c, const char *b) { (void)u; (void)t; (void)c; (void)b; return NULL; }
static int serie = 1;
static int f(const char *t, const char *n) { char nn[200]; normalizar(n, nn, sizeof nn); int r = outraObra(t, nn, serie); printf("%d %s\n", r, t); return r; }
int main(void) {
  const char *P = "Pretty Little Liars", *D = "The Diplomat";
  assert(f("Pretty Little Liars: Original Sin | Trailer ufficiale", P));
  assert(f("Pretty Little Liars - Original Sin Trailer ITA", P));
  assert(f("Pretty Little Liars: The Perfectionists Trailer", P));
  assert(f("Trailer Pretty Little Liars Original Sin", P));
  assert(!f("Pretty Little Liars | Trailer ufficiale", P));
  assert(!f("Pretty Little Liars - Trailer ITA", P));
  assert(!f("Pretty Little Liars Stagione 2 Trailer italiano", P));
  assert(!f("The Diplomat | Trailer ufficiale | Netflix", D));
  assert(!f("The Diplomat: Stagione 3 | Trailer ufficiale", D));
  assert(!f("THE DIPLOMAT (2023) Trailer italiano della serie Netflix", D));
  assert(!f("The Diplomat Trailer Ufficiale Italiano", D));
  assert(!f("Trailer ITA - The Diplomat", D));
  assert(f("Pretty Little Liars \xe2\x80\x93 Original Sin | Trailer ITA", P));
  assert(!f("Pretty Little Liars \xe2\x80\x93 Trailer ITA", P));
  assert(f("All Is Lost | Trailer Ufficiale Italiano", "Lost"));
  assert(f("Alone in the Dark | Trailer Ufficiale Italiano", "Dark"));
  assert(!f("Dark | Trailer ufficiale | Netflix Italia", "Dark"));
  assert(!f("Dark: Stagione 3 | Trailer ufficiale", "Dark"));
  assert(f("Suits LA | Trailer Ufficiale Italiano", "Suits"));
  assert(f("Suits LA Trailer Ufficiale Italiano", "Suits"));
  assert(!f("Suits - La serie TV | Trailer italiano", "Suits"));
  assert(!f("Stranger Things 4 | Trailer ufficiale", "Stranger Things"));
  assert(f("The Office (Australia) | Trailer Ufficiale", "The Office"));
  assert(f("House of the Dragon | Il Trono di Spade | Trailer Ufficiale", "Il trono di spade"));
  assert(f("Il Trono di Spade - La nuova serie House of the Dragon - Trailer ITA", "Il trono di spade"));
  assert(!f("Netflix | The Diplomat (2023) Trailer", D));
  assert(!f("Marvel's Daredevil | Trailer ITA", "Daredevil"));
  assert(!f("La Casa de Papel | Tr\xc3\xa1iler oficial", "La Casa de Papel"));
  assert(!f("Dark Tr\xc3\xa1iler castellano", "Dark"));
  assert(f("Dark \xc3\x89toile Trailer", "Dark"));
  serie = 0;
  assert(f("Dune - Parte Due | Trailer Ufficiale Italiano", "Dune"));
  assert(f("Dune 2 | Trailer ITA", "Dune"));
  assert(!f("Dune (2021) | Trailer Ufficiale Italiano", "Dune"));
  assert(!f("DUNE - Trailer Ufficiale Italiano", "Dune"));
  assert(!f("Dune - Parte Due | Trailer Ufficiale Italiano", "Dune - Parte due"));
  assert(f("Avatar 3: Fuoco e Cenere | Trailer Ufficiale Italiano", "Avatar"));
  assert(f("Avatar \xe2\x80\x93 Fuoco e Cenere | Trailer Ufficiale", "Avatar"));
  assert(f("Work It | Trailer ufficiale | Netflix Italia", "It"));
  assert(f("It 2 | Trailer Ufficiale Italiano", "It"));
  assert(!f("IT | Trailer Ufficiale Italiano", "It"));
  puts("PASS"); return 0;
}
