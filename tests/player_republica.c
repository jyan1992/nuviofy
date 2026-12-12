// #190 (Owlphibia29, LG 65UT73006LA): "after a while the title and the episode list
// swap for another one (Attack on Titan becomes Knights of Guinevere on the pause
// screen and in the player's episode menu)".
//
// The cause measured in her log: "[cat] continuar assistindo refeita" runs with the
// player open (right after loadCompleted). cat_trocar_continuar reorders
// the top row and slides the rest, and whoever stored the INDEX started reading
// the neighbour. This test republishes the catalog with the player open, in the three
// ways the discovery uses, and checks that everything the player shows still
// belongs to the title that is playing.
#include "catalogo.h"
#include "player.h"
#include "pausao.h"
#include "posplay.h"
#include "episodios.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define AOT "tt2560140"
#define KOG "tt35459966"

static CatItem item(const char *imdb, const char *titulo, const char *tipo) {
  CatItem c;
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "%s", imdb);
  snprintf(c.titulo, sizeof c.titulo, "%s", titulo);
  snprintf(c.tipo, sizeof c.tipo, "%s", tipo);
  return c;
}

static CatFileira fileira(const char *chave, int ini, int n) {
  CatFileira f;
  memset(&f, 0, sizeof f);
  snprintf(f.chave, sizeof f.chave, "%s", chave);
  snprintf(f.titulo, sizeof f.titulo, "%s", chave);
  f.ini = ini; f.n = n;
  return f;
}

static void episodios(int idx, const char *prefixo, int qtd) {
  CatEp v[8];
  int i;
  memset(v, 0, sizeof v);
  for (i = 0; i < qtd; i++) {
    v[i].temporada = 1; v[i].episodio = i + 1;
    snprintf(v[i].nome, sizeof v[i].nome, "%s %d", prefixo, i + 1);
  }
  cat_definir_episodios(idx, v, qtd);
}

static const char *titulo(int idx) {
  const CatItem *c = idx >= 0 ? cat_item(idx) : NULL;
  return c ? c->titulo : "(nenhum)";
}

// Everything the player shows, through the path each screen uses.
static void conferir(const char *quando) {
  int ip, ipa, ipp, iep;
  player_atualizar(0.016f, SDL_GetTicks());
  episodios_atualizar(0.016f);
  ip = player_indice(); ipa = pausao_indice(); ipp = posplay_indice(); iep = episodios_titulo();
  printf("  %-38s player=%d(%s) pausa=%d(%s) aseguir=%d(%s) folha=%d(%s)\n", quando,
         ip, titulo(ip), ipa, titulo(ipa), ipp, titulo(ipp), iep, titulo(iep));
  assert(!strcmp(titulo(ip), "Attack on Titan"));
  assert(!strcmp(titulo(ipa), "Attack on Titan"));
  assert(!strcmp(titulo(ipp), "Attack on Titan"));
  assert(!strcmp(titulo(iep), "Attack on Titan"));
  // The OSD line "T1E3 · nome" comes from the list of the playing title.
  assert(strstr(player_linha_episodio(), "Titan 3"));
  // E a folha de episodios lista os episodios DELE.
  assert(cat_n_episodios(iep) == 5);
  assert(!strncmp(cat_episodio(iep, 0)->nome, "Titan", 5));
}

int main(void) {
  CatItem v[6];
  CatFileira f[2];
  int aot;

  // Continue watching = [Silo, AoT (CW card), KoG]; bottom row
  // = [Other, AoT, Movie]. The player opens on the bottom copy (index 4), the one
  // the detail opened and that has the episodes.
  v[0] = item("tt14688458", "Silo", "series");
  v[1] = item(AOT ":3:16", "Attack on Titan", "series");
  v[2] = item(KOG ":1:2", "Knights of Guinevere", "series");
  v[3] = item("tt0000003", "Outro", "series");
  v[4] = item(AOT, "Attack on Titan", "series");
  v[5] = item("tt0000005", "Filme", "movie");
  f[0] = fileira("continue_watching", 0, 3);
  f[1] = fileira("addon_series_top", 3, 3);
  cat_definir_tudo(v, 6, f, 2);
  episodios(4, "Titan", 5);
  episodios(2, "Guinevere", 2);

  player_abrir(4, NULL);
  player_definir_episodio(1, 3);
  episodios_abrir(player_indice(), 1, 3);   // what the Episodes button does
  conferir("aberto");

  // 1) THE REBUILD OF "CONTINUAR ASSISTINDO", the log's case: the row gains a
  //    card and reorders. Everything slides one position: index 4 at opening
  //    becomes the neighbour above (AoT moved to 5).
  { CatItem cw[4];
    cw[0] = item("tt0000009", "Novo", "series");
    cw[1] = v[0]; cw[2] = v[1]; cw[3] = v[2];
    cat_trocar_continuar(cw, 4); }
  assert(strcmp(titulo(4), "Attack on Titan"));   // o indice cru ja e outro
  // The rebuild zeroes ALL the episode tracks; the list comes back through the episode
  // thread (here, by hand, at the index the player says is its own).
  aot = player_indice();
  assert(!strcmp(titulo(aot), "Attack on Titan"));
  episodios(aot, "Titan", 5);
  episodios(3, "Guinevere", 2);                     // o KoG tambem recarrega
  conferir("apos refacao do Continuar");

  // 2) Reordering without a new card: KoG falls exactly into the position where the
  //    player was (the "Knights of Guinevere in place" from the report).
  { CatItem cw[4];
    cw[0] = item("tt0000009", "Novo", "series");
    cw[1] = v[0]; cw[2] = v[2]; cw[3] = v[1];
    cat_trocar_continuar(cw, 4); }
  assert(!strcmp(titulo(2), "Knights of Guinevere"));   // onde o player estava
  aot = player_indice();
  episodios(aot, "Titan", 5);
  conferir("apos reordenar o Continuar");

  // 3) WHOLE CATALOG REPUBLISHED WITHOUT THE TITLE (the row it came from did not
  //    come back): the copy from opening returns through cat_acrescentar.
  { CatItem w[3];
    CatFileira g[1];
    w[0] = v[2]; w[1] = v[3]; w[2] = v[5];
    g[0] = fileira("addon_series_top", 0, 3);
    cat_definir_tudo(w, 3, g, 1); }
  aot = player_indice();
  assert(aot >= 3);                                  // entrou no fim
  assert(!strcmp(titulo(aot), "Attack on Titan"));
  episodios(aot, "Titan", 5);
  episodios(0, "Guinevere", 2);
  conferir("apos republicar sem o titulo");

  // 4) A republish BETWEEN the update and the drawing: the pause checks by id,
  //    and not only by the index it received in the frame.
  player_atualizar(0.016f, SDL_GetTicks());
  { CatItem w[4];
    CatFileira g[1];
    w[0] = v[0]; w[1] = v[4]; w[2] = v[2]; w[3] = v[3];
    g[0] = fileira("addon_series_top", 0, 4);
    cat_definir_tudo(w, 4, g, 1); }
  assert(!strcmp(titulo(pausao_indice()), "Attack on Titan"));
  assert(!strcmp(titulo(posplay_indice()), "Attack on Titan"));
  assert(!strcmp(titulo(episodios_titulo()), "Attack on Titan"));

  puts("PASS: #190 titulo e episodios do player seguem o titulo que toca apos republicar o catalogo");
  return 0;
}
