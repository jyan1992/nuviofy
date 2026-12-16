// LOCALIZED TEXT x CATALOG SWAPPED (review 2.0.3, same pattern as finding 2,
// tests/herosinopse_corrida.c).
//
// fioLocalizar (descoberta.c) runs outside the drawing. Two possible defects:
//   1. USE AFTER FREE: it took `o = cat_item(i)` without a lock and read/copied
//      `*o` (locChaveDoItem, o->imdb, `*e = *o`). Whoever publishes two catalogs
//      and runs cat_quadro() in the middle frees the block of `o`. Here the main
//      thread plays the drawing's role: it publishes and runs cat_quadro() non-stop
//      while the thread localizes batches of 32 (no network: the text is already in
//      the cache). Under ASAN the old code aborts with heap-use-after-free in
//      fioLocalizar in most runs (it is a race, not a barrier; part 2 is deterministic).
//   2. LOST UPDATE: it copied the whole item and returned the whole item through
//      cat_atualizar_item. A change made by another thread between the copy and the
//      write (here: naLista, through the NV_CAT_TEST_ANTES_TRAVA hook, which runs on
//      the localization thread before it takes the lock) was reverted.
//
//   bash tests/localizar_corrida.sh            (ASAN+UBSAN, the default)
//   SANITIZE=0 bash tests/localizar_corrida.sh
#define main detalheanime_main
#include "detalheanime.c"
#undef main

static pthread_t fioTeste;
static _Atomic int ganchoArmado, ganchoRodou, ganchoAlvo;
void nv_cat_teste_antes_trava(void) {
  if (!ganchoArmado || pthread_equal(pthread_self(), fioTeste)) return;
  ganchoArmado = 0;                       // cat_definir_na_lista chama o gancho de novo
  cat_definir_na_lista(ganchoAlvo, 1);    // outro escritor muda o item no meio
  ganchoRodou = 1;
}

static void esperar(void) {
  int i;
  for (i = 0; i < 2000 && locVivo; i++) usleep(5000);
  assert(!locVivo);
}

static void item(CatItem *c, const char *imdb, const char *titulo) {
  memset(c, 0, sizeof *c);
  snprintf(c->imdb, sizeof c->imdb, "%s", imdb);
  snprintf(c->tipo, sizeof c->tipo, "movie");
  snprintf(c->titulo, sizeof c->titulo, "%s", titulo);
  c->poster[0] = 'x';
}

// Localized text already in the cache (no network): the thread only reads, copies and writes.
static void semear(const char *imdb, const char *tit) {
  char chave[64];
  locChave(chave, sizeof chave, "movie", imdb);
  locGuardar(chave, tit, "Sinopse no idioma.", "https://l.test/logo.png",
             "https://l.test/fundo.jpg", "https://l.test/poster.jpg", 0, 1);
}

#define NLOTE 32
int main(void) {
  static CatItem a[NLOTE], b[NLOTE];
  int idx[NLOTE], i, volta;
  fioTeste = pthread_self();
  fakeMetaExterno = 0;
  fakeIdioma = "pt-BR";
  assert(idiomaNaoIngles());
  memset(locCache, 0, sizeof locCache);
  for (i = 0; i < NLOTE; i++) {
    char id[24];
    snprintf(id, sizeof id, "tt%07d", 100 + i);
    semear(id, "Titulo traduzido");
    item(&a[i], id, "English title");
    item(&b[i], id, "English title B");
    idx[i] = i;
  }

  // 1. Catalogo trocado e liberado (cat_quadro) enquanto o fio localiza.
  cat_definir_tudo(a, NLOTE, NULL, 0);
  cat_quadro();
  // The thread stays alive the whole time: each request with it alive is worth one more
  // lap (locDeNovo). The main thread publishes and frees non-stop, for ~3 s.
  { double t0 = cat_relogio_ms();
    for (volta = 0; cat_relogio_ms() - t0 < 3000.0; volta++) {
      desc_localizar_indices(idx, NLOTE);
      cat_definir_tudo((volta & 1) ? a : b, NLOTE, NULL, 0);
      cat_definir_tudo((volta & 1) ? b : a, NLOTE, NULL, 0);
      cat_quadro();                       // libera o bloco em que o fio podia ler
    } }
  esperar();
  cat_quadro();
  puts("ok  catalogo trocado no meio: o fio nao le bloco liberado");

  // 2. Outro escritor muda o item entre a leitura e a escrita do fio.
  memset(locCache, 0, sizeof locCache);
  semear("tt0000003", "Titulo traduzido");
  item(&a[0], "tt0000003", "English title");
  a[0].naLista = 0;
  cat_definir_tudo(a, 1, NULL, 0);
  cat_quadro();
  ganchoAlvo = 0; ganchoRodou = 0; ganchoArmado = 1;
  { int um[1] = { 0 }; desc_localizar_indices(um, 1); }
  esperar();
  ganchoArmado = 0;
  assert(ganchoRodou);
  assert(!strcmp(cat_item(0)->titulo, "Titulo traduzido"));
  assert(!strcmp(cat_item(0)->sinopse, "Sinopse no idioma."));
  assert(!strcmp(cat_item(0)->logo, "https://l.test/logo.png"));
  assert(!strcmp(cat_item(0)->backdrop, "https://l.test/fundo.jpg"));
  assert(!strcmp(cat_item(0)->backdropCatalogo, "https://l.test/fundo.jpg"));
  assert(cat_item(0)->naLista == 1);                   // the other thread's change stays
  puts("ok  titulo/sinopse/logo/fundo entram sem reverter o que outro fio mudou no item");

  puts("localizar_corrida: PASS");
  return 0;
}
