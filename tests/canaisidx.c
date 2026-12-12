// #37: a channel (FrostView, Stremio type "channel") opened ANOTHER channel when clicked,
// followed by "source error". The cause is in mesmoTitulo() (catalogo.c):
// it compares ids only UP TO THE FIRST ':', a rule meant for "tt1234567:2:1"
// (season:episode). A channel id is "cs:channel:<hash>", so the ':' comes right
// after the two-letter prefix, and EVERY channel was truncated to "cs", and
// cat_indice_por_imdb() always returned the FIRST channel of the catalog,
// no matter which one was clicked.
//
// This test proves both sides the report requires:
//   (a) two channels with DIFFERENT ids, without the "tt" prefix (so without the
//       season:episode rule), do NOT collide in cat_indice_por_imdb: each one
//       finds its OWN index.
//   (b) the behavior for an IMDb id with a season:episode suffix, which the
//       function exists to serve, stays intact.
//
// Only src/catalogo.c is linked, with doubles for the rest, for the same reason as
// tests/catcache.c and tests/catordem.c: cache and progress do not matter here.
#include <assert.h>
#include "nvtmp.h"
#include <stdio.h>
#include <string.h>
#include "../src/catalogo.h"
#include "../src/progresso.h"

int ajustes_idioma_ingles(void) { return 0; }
int ajustes_idioma(void) { return 0; }
const char *i18n(const char *s) { return s; }
const char *idioma_mes_data(int mes, const char *nomePt) { (void)mes; return nomePt; }
const char *dados_dir(void)     { return nvt(""); }
// tendencia.c (pulled in by catalogo.c) writes the order history: here there is no disk
// and no history, the doubles say "no folder" and "nothing written".
char *dados_caminho(char *dst, unsigned tam, const char *nome) { (void)dst; (void)tam; (void)nome; return 0; }
int   dados_gravar_leve(const char *nome, const char *conteudo) { (void)nome; (void)conteudo; return 0; }
char *dados_ler(const char *nome) { (void)nome; return 0; }
const char *sessao_usuario(void){ return "teste"; }
int         perfis_ativo(void)  { return 1; }
const char *desc_genero_pt(const char *g) { return g; }
int prog_ler(ProgRegistro *saida, int max) { (void)saida; (void)max; return 0; }
int prog_gravar_local(const char *imdb, int t, int e, double p, double d, int tocou) {
  (void)imdb; (void)t; (void)e; (void)p; (void)d; (void)tocou; return 0;
}

static int falhas;
static void confere(const char *o_que, int ok) {
  printf("  %-66s %s\n", o_que, ok ? "ok" : "FALHOU");
  if (!ok) falhas++;
}

static void semear(CatItem *itens, int n, const char *imdbs[]) {
  CatFileira fil;
  int i;
  memset(itens, 0, sizeof(CatItem) * (size_t)n);
  memset(&fil, 0, sizeof fil);
  for (i = 0; i < n; i++) {
    snprintf(itens[i].imdb, sizeof itens[i].imdb, "%s", imdbs[i]);
    snprintf(itens[i].tipo, sizeof itens[i].tipo, "channel");
    snprintf(itens[i].titulo, sizeof itens[i].titulo, "Canal %d", i);
  }
  snprintf(fil.titulo, sizeof fil.titulo, "Canais");
  fil.n = n;
  cat_definir_tudo(itens, n, &fil, 1);
}

int main(void) {
  CatItem itens[4];
  // Three channels of the SAME addon FrostView: identical prefix "cs:channel:",
  // different hash after it. It is exactly the form measured in the real manifest.
  // imdb[16] in the catalog (14 usable + NUL): "cs:channel:" already takes 11, leaving
  // only 1 byte to tell them apart, enough to prove the collision, which is
  // exactly where it bit.
  // REAL FROSTVIEW IDS, LONG ON PURPOSE. With CatItem.imdb[16] all three were cut to
  // "cs:channel:glob" and became the same item: this is the "jumps to another channel"
  // measured on the Mac with the owner's account (#37). A short id here would pass
  // without covering the defect.
  const char *canais[] = {
    "cs:channel:globo-tv-integracao-ituiutaba",
    "cs:channel:globo-tv-liberal-maraba",
    "cs:channel:globo-tv-sao-francisco",
  };
  semear(itens, 3, canais);

  int i0 = cat_indice_por_imdb(canais[0]);
  int i1 = cat_indice_por_imdb(canais[1]);
  int i2 = cat_indice_por_imdb(canais[2]);
  confere("canal 0 acha o proprio indice", i0 == 0);
  confere("canal 1 acha o proprio indice (nao o 0)", i1 == 1);
  confere("canal 2 acha o proprio indice (nao o 0 nem o 1)", i2 == 2);
  confere("os tres indices sao DIFERENTES entre si",
          i0 != i1 && i1 != i2 && i0 != i2);

  // The season:episode rule, which mesmoTitulo() exists to serve,
  // still works for a real IMDb id.
  {
    CatItem series[2];
    const char *ids[] = { "tt1234567:2:1", "tt7654321:1:1" };
    semear(series, 2, ids);
    int achado = cat_indice_por_imdb("tt1234567");
    confere("id de IMDb ainda casa sem o sufixo temporada:episodio",
            achado == 0);
  }

  // SERIES WITH AN ID THAT IS NOT FROM IMDB. The ":temporada:episodio" suffix is the only
  // one this code creates, so it is the discriminator, not the "tt" prefix.
  // With the rule tied to "tt", "kitsu:12345:2:1" would stop matching the title
  // "kitsu:12345"; with the blind cut at the first ':' it would match ANY
  // other "kitsu:...", which is the same defect as the channels.
  {
    CatItem anime[2];
    const char *ids[] = { "kitsu:12345:2:1", "kitsu:99999:1:1" };
    semear(anime, 2, ids);
    confere("serie sem id de IMDb casa com o proprio titulo",
            cat_indice_por_imdb("kitsu:12345") == 0);
    confere("e nao casa com outra serie do mesmo provedor",
            cat_indice_por_imdb("kitsu:99999") == 1);
  }

  if (falhas) { printf("FALHOU: %d checagem(ns)\n", falhas); return 1; }
  puts("PASS: canais com ids distintos nao colidem em cat_indice_por_imdb; "
       "id de IMDb com temporada:episodio continua casando.");
  return 0;
}
