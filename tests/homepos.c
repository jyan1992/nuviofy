// Where the person was on the home screen: it survives REMOUNTING and dies on CLOSING.
//
// Two things this file checks, which no other test sees:
//   (a) `colunaLembrada[]` and `scrollX[]` cross a remount. That is what died in the
//       memset of focus_iniciar, the defect focus.h says the structure exists to avoid.
//       This covers "go to the detail and come back", and also the ~16 republications
//       that discovery makes at startup;
//   (b) #95: REOPENING THE APP returns no column at all. Every row starts at the first
//       poster and nothing is written to disk about it, neither by home_encerrar nor by
//       an idle focus.
//
// No window, network or TV, like tests/home_layout.c: it includes src/home.c directly.
#include <assert.h>
#include "../src/home.c"
void desc_sinopse_hero(const int *idx, int n) { (void)idx; (void)n; }
int contalib_tem_conta(void) { return 0; }
int trakt_ativo(void) { return 0; }
int simkl_ativo(void) { return 0; }
unsigned addons_versao(void) { return 0; }
float gfx_escala(void) { return 1.0f; }
float gfx_escala_txt(void) { return 1.0f; }
float gfx_escala_tela_txt(void) { return 1.0f; }
float gfx_poster_k(void) { return 1.0f; }
const char *i18n(const char *s) { return s; }
int prox_seguinte(const CatItem *ci, const CatEp *eps, int n, int limiarPct,
                  long long agoraMs, ProxSugestao *saida) {
  (void)ci; (void)eps; (void)n; (void)limiarPct; (void)agoraMs; (void)saida;
  return 0;
}

// #204: o "Ocultar filmes assistidos" da descoberta, parado neste teste.
void desc_ocultar_vistos_atualizar(void) {}
void cachearte_marcar_grupo(int grupo, const char *url, int variante, int essencial, int emUso) {
  (void)grupo; (void)url; (void)variante; (void)essencial; (void)emUso;
}
void cachearte_limpar_referencias_grupo(int grupo) { (void)grupo; }
void cachearte_estatisticas_pedir(void) {}
void tex_cache_marcar_larg(int grupo, const char *url, float larg, int essencial, int emUso) {
  (void)grupo; (void)url; (void)larg; (void)essencial; (void)emUso;
}
int tex_falhou(const char *url) { (void)url; return 0; }
int tex_largura_fonte(const char *url) { (void)url; return 0; }
float tex_aspecto(const char *c) { (void)c; return 0.0f; }
Uint32 SDL_GetTicks(void) { return 0; }

// IN-MEMORY DISK DOUBLE, not the empty doubles of home_layout.c: here the write/read
// cycle IS the subject of the test, so dados_gravar must later return what it received
// before. A real file in /tmp would give the same proof and still leave junk between runs.
#define TESTE_MAX_ARQ 8
static char *arqNome[TESTE_MAX_ARQ], *arqDado[TESTE_MAX_ARQ];
static int   nArq;

char *dados_ler(const char *nome) {
  for (int i = 0; i < nArq; i++)
    if (!strcmp(arqNome[i], nome)) return strdup(arqDado[i]);
  return NULL;
}
// How many times home-pos.txt (or any successor of it) was written. #95 requires ZERO:
// see block (b).
static int gravouPos;
int dados_gravar(const char *nome, const char *conteudo) {
  if (strstr(nome, "home-pos")) gravouPos++;
  for (int i = 0; i < nArq; i++)
    if (!strcmp(arqNome[i], nome)) {
      free(arqDado[i]); arqDado[i] = strdup(conteudo); return 1;
    }
  if (nArq >= TESTE_MAX_ARQ) return 0;
  arqNome[nArq] = strdup(nome); arqDado[nArq] = strdup(conteudo); nArq++;
  return 1;
}
// The home position is saved HERE, not through dados_gravar: the only difference between
// the two is when Tizen flushes to IndexedDB (see dados_gravar_leve), which does not exist
// in this test. The double delegates so there are not two copies of the fake disk: with
// two, writing by one path and reading by the other would start returning NULL, and the
// test would blame the home, not the double.
int dados_gravar_leve(const char *nome, const char *conteudo) {
  return dados_gravar(nome, conteudo);
}
// NULL on purpose, as in home_layout.c: fileiras.c exits early in carregar(), so the
// local choice is born empty, which is the state of someone who never opened the app.
char *dados_caminho(char *dst, unsigned tam, const char *nome) {
  (void)dst; (void)tam; (void)nome; return NULL;
}
int   dados_apagar(const char *nome) { (void)nome; return 1; }
void  dados_marcar_sujo(int leve) { (void)leve; }
void  sync_proteger_ajustes_locais(void) {}
int   perfis_ativo(void) { return 1; }
const char *addons_base_por_id(const char *id) { (void)id; return ""; }
const char *addons_nome_por_id(const char *id) { (void)id; return ""; }

// Index of the row with key `chave`, or -1.
static int idx(const char *chave) {
  for (int r = 0; r < nFileiras; r++)
    if (!strcmp(fileiras[r].chave, chave)) return r;
  return -1;
}

// "Freshly opened app" state: focus reset and scroll at zero, with the live tables
// empty. This is exactly what home_iniciar leaves before the first mount and, since
// #95, it is ALL it leaves: there is no disk read here to imitate.
static void reabrir(void) {
  memset(&foco, 0, sizeof foco);
  memset(scrollX, 0, sizeof scrollX);
  memset(velX, 0, sizeof velX);
  nPosViva = 0; posVivaFoco[0] = 0; posVivaCol = 0;
}

static void montar(CatItem *itens, CatFileira *fils, int n) {
  cat_definir_tudo(itens, 48, fils, n);
  filsAplicadas = -1;          // forces the remount even with no catalog change
  sincronizarFileiras();
}

int main(void) {
  // The ceiling at the maximum: the factory limit (7) would cut rows and change the set
  // between one mount and the next, which is exactly what case (b) wants to isolate.
  fil_definir_limite(FIL_LIMITE_MAX);

  CatItem *itens = calloc(48, sizeof *itens);
  CatFileira ontem[6] = {0}, hoje[6] = {0};
  assert(itens);
  for (int i = 0; i < 6; i++) {
    snprintf(ontem[i].chave,  sizeof ontem[i].chave,  "pos_%d", i);
    snprintf(ontem[i].titulo, sizeof ontem[i].titulo, "Lista %d", i);
    snprintf(ontem[i].base,   sizeof ontem[i].base,   "https://example.invalid/addon");
    snprintf(ontem[i].tipo,   sizeof ontem[i].tipo,   "movie");
    snprintf(ontem[i].catId,  sizeof ontem[i].catId,  "pos%d", i);
    ontem[i].ini = i * 4; ontem[i].n = 4;
    hoje[i] = ontem[i];
    snprintf(hoje[i].chave, sizeof hoje[i].chave, "outra_%d", i);
    snprintf(hoje[i].catId, sizeof hoje[i].catId, "outra%d", i);
  }
  for (int i = 0; i < 48; i++) snprintf(itens[i].imdb, sizeof itens[i].imdb, "tt-item-%d", i);

  montar(itens, ontem, 6);
  int alvo = idx("pos_3"), vizinha = idx("pos_1");
  assert(alvo > 0 && vizinha >= 0 && alvo != vizinha);

  // The person stopped on column 2 of "pos_3", and had already been on column 3 of "pos_1".
  // That second one only `colunaLembrada[]` knows.
  foco.fileira = alvo; foco.coluna = 2;
  foco.colunaLembrada[alvo] = 2;
  foco.colunaLembrada[vizinha] = 3;
  scrollX[alvo] = 240.0f;

  // --- (a) colunaLembrada crosses the remount ----------------------------
  //
  // Swapping two rows changes the catalog revision, so the mount really runs and the
  // INDEXES shift. That is the point: saving by index would return one row's column into
  // another row.
  { CatFileira t = ontem[1]; ontem[1] = ontem[4]; ontem[4] = t; }
  cat_definir_tudo(itens, 48, ontem, 6);
  sincronizarFileiras();
  alvo = idx("pos_3"); vizinha = idx("pos_1");
  assert(alvo >= 0 && vizinha >= 0);
  assert(foco.fileira == alvo && foco.coluna == 2);
  assert(scrollX[alvo] == 240.0f);
  assert(foco.colunaLembrada[vizinha] == 3);
  // And the column memory does what focus.h promises: going down and back up returns
  // column 3, not column 0.
  foco.fileira = vizinha; foco.coluna = foco.colunaLembrada[vizinha];
  assert(foco.coluna == 3);

  // The incremental answer for the same key inserts another item before the focus. The
  // column changes, but the ID that was focused is still the same.
  { CatItem *mudam = calloc(48, sizeof *mudam);
    assert(mudam);
    memcpy(mudam, itens, sizeof *mudam * 48);
    { CatItem t = mudam[12]; mudam[12] = mudam[14]; mudam[14] = t; }
    foco.fileira = idx("pos_3"); foco.coluna = 2;
    cat_definir_tudo(mudam, 48, ontem, 6);
    sincronizarFileiras();
    assert(foco.coluna == 0);
    free(mudam);
  }

  // --- (b) #95: reopening starts at the first poster -----------------------
  //
  // The person closes the app on column 2 of "pos_3", with the row scrolled 240 px.
  // Reopening must return the WHOLE home to column 0. This was the literal request of the
  // issue: "I would expect the row to start from the first tile again".
  foco.fileira = alvo; foco.coluna = 2;
  foco.colunaLembrada[alvo] = 2;
  scrollX[alvo] = 240.0f;
  home_encerrar();
  // NO home-pos.txt WAS WRITTEN. This is the side of #95 that an assertion about columns
  // does not cover: as long as the file exists, it only takes someone reading it back at
  // startup for the defect to come back in full.
  assert(gravouPos == 0);

  reabrir();
  montar(itens, ontem, 6);
  alvo = idx("pos_3"); vizinha = idx("pos_1");
  assert(alvo >= 0 && vizinha >= 0);
  assert(focoHero);
  assert(foco.fileira == 0 && foco.coluna == 0);
  for (int r = 0; r < nFileiras; r++) {
    assert(foco.colunaLembrada[r] == 0);
    assert(scrollX[r] == 0.0f);
  }
  // And it still writes nothing after the home has mounted.
  home_encerrar();
  assert(gravouPos == 0);

  // --- (c) #95 again ("It's back", 1.4.3): the CACHE against the NETWORK ---------
  //
  // Startup mounts the home first with the catalog from the cache (yesterday's list) and,
  // tens of seconds later on Tizen, with the one from the network. Since the incremental
  // home (9b17d38, 1.4.2), the remount finds each row again by the ID of the item that was
  // in the remembered column. In a row nobody touched, that column is 0, whose item is the
  // FIRST OF YESTERDAY. In a list that changes order every day (Top 100, trends) it now
  // sits in column 3 or 4, and the remembered column went along: going down to the row
  // landed on the 3rd/4th film without the person having touched anything in this session.
  reabrir();
  montar(itens, ontem, 6);                   // cache: pos_3 = 12,13,14,15
  alvo = idx("pos_3");
  assert(alvo >= 0 && foco.colunaLembrada[alvo] == 0);
  { CatItem *rede = calloc(48, sizeof *rede);
    assert(rede);
    memcpy(rede, itens, sizeof *rede * 48);
    posCapturar();                           // o quadro antes de a rede chegar
    // The network brings the same row reordered: yesterday's first (12) fell to column 3.
    { CatItem t = rede[12]; rede[12] = rede[13]; rede[13] = rede[14];
      rede[14] = rede[15]; rede[15] = t; }
    cat_definir_tudo(rede, 48, ontem, 6);
    sincronizarFileiras();
    for (int r = 0; r < nFileiras; r++) {
      if (foco.colunaLembrada[r] != 0)
        fprintf(stderr, "FALHOU: fileira %s abriu na coluna %d depois da rede\n",
                fileiras[r].chave, foco.colunaLembrada[r]);
      assert(foco.colunaLembrada[r] == 0);
      assert(scrollX[r] == 0.0f);
    }
    assert(focoHero && foco.coluna == 0);
    // Going down from the highlight to the row starts at the first poster.
    foco.fileira = idx("pos_3"); foco.coluna = foco.colunaLembrada[foco.fileira];
    assert(foco.coluna == 0);
    // And what the session chose keeps following the item: the person went to column 2
    // (item 14 in the network's order) and the list changed again.
    foco.coluna = 2;
    // The snapshot home_atualizar takes on every frame, before the discovery thread swaps
    // the catalog block.
    posCapturar();
    { CatItem t = rede[12]; rede[12] = rede[14]; rede[14] = t; }
    cat_definir_tudo(rede, 48, ontem, 6);
    sincronizarFileiras();
    assert(foco.fileira == idx("pos_3") && foco.coluna == 0);
    free(rede);
  }

  // #677: repeated snapshots must follow navigation before a rebuild.
  reabrir();
  for (int i = 0; i < 6; i++) ontem[i].n = 8;
  montar(itens, ontem, 6);
  // Rebuild at column 5, then Right must select column 6's next item.
  alvo = idx("pos_3");
  foco.fileira = alvo; foco.coluna = 5;
  posCapturar();
  filsAplicadas = -1;
  sincronizarFileiras();
  assert(focus_mover(&foco, 1, 0));
  assert(foco.coluna == 6);
  assert(!strcmp(cat_item(fileiraItemIndice(&fileiras[alvo], 6))->imdb,
                 "tt-item-18"));

  // Reordering moves the selected ID from 5 to 4. Right returns to 5,
  // which must not resurrect the old snapshot's ID on the next rebuild.
  foco.coluna = 5;
  posCapturar();
  { CatItem t = itens[16]; itens[16] = itens[17]; itens[17] = t; }
  cat_definir_tudo(itens, 48, ontem, 6);
  sincronizarFileiras();
  assert(foco.coluna == 4);
  assert(focus_mover(&foco, 1, 0));
  assert(foco.coluna == 5);
  posCapturar();
  filsAplicadas = -1;
  sincronizarFileiras();
  assert(focus_mover(&foco, 1, 0));
  assert(foco.coluna == 6);
  assert(!strcmp(cat_item(fileiraItemIndice(&fileiras[alvo], foco.coluna))->imdb,
                 "tt-item-18"));
  { CatItem t = itens[16]; itens[16] = itens[17]; itens[17] = t; }
  cat_definir_tudo(itens, 48, ontem, 6);
  sincronizarFileiras();

  for (int ranked = 0; ranked < 2; ranked++) {
    alvo = idx("pos_3");
    if (ranked) fil_definir_tipo("pos_3", FIL_TIPO_RANKING);
    foco.fileira = alvo; foco.coluna = 1;
    posCapturar();
    foco.coluna = 5;
    posCapturar();
    posCapturar();
    filsAplicadas = -1;
    sincronizarFileiras();
    alvo = idx("pos_3");
    assert(foco.fileira == alvo && foco.coluna == 5);
    assert(!strcmp(cat_item(fileiraItemIndice(&fileiras[alvo], foco.coluna))->imdb,
                   "tt-item-17"));
    // A new publication moves the selected ID to another column.
    posCapturar();
    { CatItem t = itens[17]; itens[17] = itens[18]; itens[18] = t; }
    cat_definir_tudo(itens, 48, ontem, 6);
    sincronizarFileiras();
    assert(foco.fileira == alvo && foco.coluna == 6);
    { CatItem t = itens[17]; itens[17] = itens[18]; itens[18] = t; }
    cat_definir_tudo(itens, 48, ontem, 6);
    sincronizarFileiras();
    // The See More tile has no catalogue item identity.
    foco.coluna = fileiras[alvo].n;
    posCapturar();
    assert(!posAchar(posViva, nPosViva, "pos_3")->itemId[0]);
    filsAplicadas = -1;
    sincronizarFileiras();
    assert(foco.coluna == fileiras[alvo].n);
  }

  free(itens);
  for (int i = 0; i < nArq; i++) { free(arqNome[i]); free(arqDado[i]); }
  puts("home pos: PASS (remontagem guarda coluna, reabrir zera e nao grava, cache x rede nao move coluna — #95)");
  return 0;
}
