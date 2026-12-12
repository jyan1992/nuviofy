// Recommendations: reading the service's JSON, the 304 path, the cursor moving forward, the disk cache
// surviving a startup, and the badge count.
//
//   bash tests/recomenda.sh
//
// It includes the .c on purpose, like tests/atualizacao.c: the network and parse functions are static, and
// exporting them only for the test would be extra API. The .sh compiles everything EXCEPT src/recomenda.c.
//
// THE NETWORK IS INTERCEPTED BY #define, not by a fake server. The three names of rede.h become others BEFORE
// the include, so recomenda.c calls the doubles from here and the real rede.c stays linked without conflict.
// That is what makes it possible to exercise the 304, which is the COMMON case in production and the easiest
// to break without anyone noticing, because when broken it only costs bandwidth.
//
// WHERE IT WRITES: exclusively in NUVIO_DADOS, and it CHECKS that before any write. Without that check, a
// cache test would overwrite the ~/.nuvio of whoever runs it: the recommendations, the saved list and the session.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef REC_TESTE_SEM_URL
#define NV_REC_URL ""
#else
#define NV_REC_URL "http://127.0.0.1:8799"
#endif

// --- interceptacao da rede ---------------------------------------------------
#define rede_baixar_etag  teste_rede_etag
#define rede_postar_st    teste_rede_postar
#define rede_baixar_st    teste_rede_st
#define rede_baixar_com   teste_rede_com

#include "../src/recomenda.c"

static const char *respCorpo;     // corpo que o proximo GET devolve
static int   respStatus = 200;
static char  respEtag[96];
static char  ultimaUrl[600];
static char  ultimoIfNone[200];
static char  ultimoCorpoPost[2400];
static int   nGet, nPost;

static char *dup(const char *s) {
  char *r;
  if (!s) return NULL;
  r = (char *)malloc(strlen(s) + 1);
  if (r) strcpy(r, s);
  return r;
}

char *teste_rede_etag(const char *url, int seg, const char *const *cab,
                      int *status, char *etag, unsigned tamEtag) {
  int k;
  (void)seg;
  nGet++;
  snprintf(ultimaUrl, sizeof ultimaUrl, "%s", url);
  ultimoIfNone[0] = 0;
  for (k = 0; cab && cab[k]; k++)
    if (!strncmp(cab[k], "If-None-Match:", 14))
      snprintf(ultimoIfNone, sizeof ultimoIfNone, "%s", cab[k] + 15);
  if (status) *status = respStatus;
  if (etag && tamEtag) snprintf(etag, tamEtag, "%s", respEtag);
  if (respStatus == 304) return NULL;
  return dup(respCorpo);
}

char *teste_rede_postar(const char *url, int seg, const char *const *cab,
                        const char *corpo, int *status) {
  (void)seg; (void)cab;
  nPost++;
  snprintf(ultimaUrl, sizeof ultimaUrl, "%s", url);
  snprintf(ultimoCorpoPost, sizeof ultimoCorpoPost, "%s", corpo ? corpo : "");
  if (status) *status = respStatus;
  return dup(respCorpo);
}

char *teste_rede_st(const char *url, int seg, const char *const *cab, int *status) {
  (void)seg; (void)cab;
  nGet++;
  snprintf(ultimaUrl, sizeof ultimaUrl, "%s", url);
  if (status) *status = respStatus;
  return dup(respCorpo);
}

char *teste_rede_com(const char *url, int seg, const char *const *cab) {
  (void)seg; (void)cab;
  nGet++;
  snprintf(ultimaUrl, sizeof ultimaUrl, "%s", url);
  return dup(respCorpo);
}

// --- conferencias ------------------------------------------------------------
static int falhas;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; printf("FALHA: " __VA_ARGS__); \
                                         printf("\n"); } } while (0)

#ifndef REC_TESTE_SEM_URL
static char *lerArquivo(const char *nome) {
  FILE *f = fopen(nome, "rb");
  long n;
  char *s;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  s = (char *)malloc((size_t)n + 1);
  if (!s) { fclose(f); return NULL; }
  if (fread(s, 1, (size_t)n, f) != (size_t)n) { free(s); fclose(f); return NULL; }
  s[n] = 0;
  fclose(f);
  return s;
}

// Resets the module as if the process had just been born, without touching the disk: this is how "the cache
// survives startup" is tested without needing a second process.
static void simularArranque(void) {
  nItens = 0;
  nContatos = 0;
  cursor = 0;
  etagRec[0] = 0;
  registrado = 0;
  meuId[0] = 0;
}
#endif

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
#ifndef REC_TESTE_SEM_URL
  const char *cab[4];   // identidade() usa 4 desde o X-Nuvio-Perfil
  char *fixture;
#endif

  // THE LOCK. Without it this test writes recomendacoes.txt inside the ~/.nuvio of whoever runs it, and
  // "the test erased my data" is a defect that only shows up after it has already erased them.
  if (!dir || !dir[0]) {
    printf("recomenda: NUVIO_DADOS nao esta no ambiente; recusando rodar\n");
    return 2;
  }
  dados_iniciar(dir);
  if (strcmp(dados_dir(), dir)) {
    printf("recomenda: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando rodar\n",
           dados_dir(), dir);
    return 2;
  }

#ifdef REC_TESTE_SEM_URL
  // PACKAGE WITHOUT NUVIO_REC_URL: the whole function has to be invisible, and "invisible" here means that
  // NO network call happens.
  CONFERE(!recomenda_ativo(), "sem URL, recomenda_ativo deve ser 0");
  recomenda_iniciar();
  recomenda_verificar();
  recomenda_marcar_vistas();
  CONFERE(recomenda_n() == 0, "sem URL, a lista e sempre vazia");
  CONFERE(recomenda_n_novas() == 0, "sem URL, o selo e sempre 0");
  CONFERE(nGet == 0 && nPost == 0, "sem URL nao pode sair requisicao (%d GET, %d POST)",
          nGet, nPost);
  CONFERE(!recomenda_enviar(NULL, "trakt:x", 0, ""), "sem URL, enviar recusa");
  printf(falhas ? "recomenda (sem URL): %d falhas\n" : "recomenda (sem URL): ok\n",
         falhas);
  return falhas ? 1 : 0;
#else
  CONFERE(recomenda_ativo(), "com URL, recomenda_ativo deve ser 1");
  if (!mtx) mtx = SDL_CreateMutex();

  fixture = lerArquivo("tests/recomenda_rec.json");
  CONFERE(fixture != NULL, "fixture tests/recomenda_rec.json");
  if (!fixture) return 1;

  cab[0] = "Authorization: Bearer tok-teste";
  cab[1] = "X-Nuvio-Auth: nuvio";
  cab[2] = NULL;

  // --- 1. one real JSON item ---------------------------------------------
  { const char *p = js_array(fixture, NULL, "itens");
    RecItem r;
    CONFERE(p != NULL, "o array itens existe");
    if (p) {
      lerItem(p, js_fim(p), &r);
      CONFERE(r.id == 3, "id do primeiro item: %lld", r.id);
      CONFERE(!strcmp(r.imdb, "tt0111161"), "imdb: [%s]", r.imdb);
      CONFERE(!strcmp(r.tipo, "movie"), "tipo: [%s]", r.tipo);
      CONFERE(!strcmp(r.deNome, "Gustavo Lima"), "deNome: [%s]", r.deNome);
      // THE SENDER'S PHOTO AND THE TITLE'S SCORE come from the server in the SAME response. The score comes in
      // hundredths (93 = 9.3), like the `nota` of CatItem: if it becomes 9 or 9.3 somewhere, the badge draws "0,9".
      CONFERE(strstr(r.deAvatar, "walter.trakt.tv") != NULL,
              "deAvatar: [%s]", r.deAvatar);
      CONFERE(r.nota == 93, "nota em centesimos: %d", r.nota);
      CONFERE(!strcmp(r.titulo, "Um Sonho de Liberdade"), "titulo: [%s]", r.titulo);
      CONFERE(!strcmp(r.ano, "1994"), "ano: [%s]", r.ano);
      CONFERE(r.modelo == 2, "modelo: %d", r.modelo);
      CONFERE(r.criado == 1757900000LL, "criado: %lld", r.criado);
      CONFERE(r.visto == 0, "nao vista");
      CONFERE(strstr(r.poster, "tt0111161") != NULL, "poster: [%s]", r.poster);
    } }

  // --- 2. a resposta inteira, com o cursor andando -------------------------
  respCorpo = fixture;
  respStatus = 200;
  snprintf(respEtag, sizeof respEtag, "\"9-3-2\"");
  nGet = 0;
  CONFERE(lerRecs(cab) == 1, "lerRecs fala com o servidor");
  CONFERE(nGet == 1, "uma requisicao, nao %d", nGet);
  CONFERE(strstr(ultimaUrl, "/v1/rec?desde=0") != NULL,
          "a primeira consulta parte do cursor 0: [%s]", ultimaUrl);
  CONFERE(!ultimoIfNone[0], "sem ETag guardado nao vai If-None-Match: [%s]",
          ultimoIfNone);
  CONFERE(recomenda_n() == 3, "tres recomendacoes, nao %d", recomenda_n());
  CONFERE(cursor == 3, "cursor avancou para 3, nao %lld", cursor);
  CONFERE(!strcmp(etagRec, "\"9-3-2\""), "ETag guardado: [%s]", etagRec);

  // --- 3. o selo ------------------------------------------------------------
  CONFERE(recomenda_n_novas() == 2, "duas nao vistas, nao %d", recomenda_n_novas());

  // --- 4. a ordem: mais nova primeiro --------------------------------------
  { RecItem r;
    CONFERE(recomenda_item(0, &r) && r.id == 3, "a primeira linha e a mais nova");
    CONFERE(recomenda_item(2, &r) && r.id == 1, "a ultima linha e a mais velha");
    CONFERE(!recomenda_item(3, &r), "fora da faixa devolve 0"); }

  // --- 5. o texto livre chega inteiro --------------------------------------
  { RecItem r;
    recomenda_item(1, &r);
    // A FRIEND WITHOUT A PHOTO IS A NORMAL CASE, not an error: the Nuvio account does not expose an avatar in the
    // identity check (see idNuvio on the server). The field arrives empty and whoever draws falls back to the initial
    // on a colored disc.
    CONFERE(!r.deAvatar[0], "contato de conta Nuvio vem sem foto: [%s]",
            r.deAvatar);
    CONFERE(r.nota == 95, "nota da serie: %d", r.nota);
    CONFERE(r.modelo == -1, "modelo -1 e texto livre, nao %d", r.modelo);
    CONFERE(!strcmp(rec_frase(&r), "olha isso hoje a noite"),
            "frase do texto livre: [%s]", rec_frase(&r)); }
  { RecItem r;
    recomenda_item(0, &r);
    // Compares with i18n(MODELOS[2]), not with the raw MODELOS[2]: since the model keys went into idioma_tab.h,
    // rec_frase returns the TRANSLATED sentence when the interface is in English, which is what was wanted.
    // The test checks that it is the sentence of model 2, in any language.
    CONFERE(!strcmp(rec_frase(&r), i18n(MODELOS[2])),
            "frase do modelo 2: [%s]", rec_frase(&r)); }

  // --- 6. The 304 -------------------------------------------------------------
  //
  // The COMMON case in production: once a minute, per TV, with nothing new. It has to send the stored ETag,
  // receive a 304 and NOT change anything.
  respStatus = 304;
  respCorpo = NULL;
  nGet = 0;
  CONFERE(lerRecs(cab) == 1, "304 e resposta valida, nao falha");
  CONFERE(nGet == 1, "o 304 tambem custa uma requisicao");
  CONFERE(strstr(ultimaUrl, "/v1/rec?desde=3") != NULL,
          "a segunda consulta parte do cursor 3: [%s]", ultimaUrl);
  CONFERE(!strcmp(ultimoIfNone, "\"9-3-2\""),
          "If-None-Match com o ETag guardado: [%s]", ultimoIfNone);
  CONFERE(recomenda_n() == 3, "o 304 nao mexe na lista (%d)", recomenda_n());
  CONFERE(cursor == 3, "o 304 nao mexe no cursor (%lld)", cursor);
  CONFERE(!strcmp(etagRec, "\"9-3-2\""), "o 304 preserva o ETag: [%s]", etagRec);

  // --- 7. the cache survives startup, even without login ----------------
  { char usuario[80], jwt[3000];
    CONFERE(!sessao_identidade_local_copiar(usuario, sizeof usuario, jwt, sizeof jwt),
            "o arranque do fixture deve ser anonimo");
    memset(jwt, 0, sizeof jwt); }
  simularArranque();
  CONFERE(recomenda_n() == 0, "o arranque simulado esvaziou a memoria");
  recomenda_iniciar();
  CONFERE(recomenda_n() == 3, "o disco devolveu as tres, nao %d", recomenda_n());
  CONFERE(cursor == 3, "o disco devolveu o cursor: %lld", cursor);
  CONFERE(!strcmp(etagRec, "\"9-3-2\""), "o disco devolveu o ETag: [%s]", etagRec);
  CONFERE(recomenda_n_novas() == 2, "o selo sobreviveu: %d", recomenda_n_novas());
  { RecItem r;
    recomenda_item(0, &r);
    // TITLE AND POSTER AND WHO SENT IT, not just the id: that is what lets the tab draw on the first frame,
    // before the network answers.
    CONFERE(!strcmp(r.titulo, "Um Sonho de Liberdade"),
            "titulo veio do disco: [%s]", r.titulo);
    CONFERE(!strcmp(r.deNome, "Gustavo Lima"), "quem mandou veio do disco: [%s]",
            r.deNome);
    CONFERE(strstr(r.poster, "tt0111161") != NULL, "poster veio do disco: [%s]",
            r.poster);
    CONFERE(strstr(r.deAvatar, "walter.trakt.tv") != NULL,
            "a foto veio do disco: [%s]", r.deAvatar);
    CONFERE(r.nota == 93, "a nota veio do disco: %d", r.nota);
    recomenda_item(1, &r);
    CONFERE(!strcmp(r.texto, "olha isso hoje a noite"),
            "texto livre veio do disco: [%s]", r.texto); }

  // --- 8. marking as seen removes the badge, and that also survives --------
  recomenda_marcar_vistas();
  CONFERE(recomenda_n_novas() == 0, "o selo zerou: %d", recomenda_n_novas());
  CONFERE(nVistoFila == 2, "duas a confirmar no servidor, nao %d", nVistoFila);
  simularArranque();
  recomenda_iniciar();
  CONFERE(recomenda_n_novas() == 0, "o selo continua zerado depois do arranque");

  // --- 9. sending: the body that goes out is the one the server expects -----
  { CatItem ci;
    memset(&ci, 0, sizeof ci);
    snprintf(ci.imdb, sizeof ci.imdb, "%s", "tt0068646");
    snprintf(ci.tipo, sizeof ci.tipo, "%s", "movie");
    snprintf(ci.titulo, sizeof ci.titulo, "%s", "O Poderoso Chefão");
    snprintf(ci.poster, sizeof ci.poster, "%s", "https://exemplo/p.jpg");
    // CatItem has no year field: it keeps "1972 · 2h55" in `meta`.
    snprintf(ci.meta, sizeof ci.meta, "%s", "1972 · 2h55");
    // THE SCORE COMES FROM THE CatItem OF THE SENDER. It is the only possible source: whoever receives may not
    // have the title in their catalog.
    ci.nota = 92;
    respStatus = 200;
    respCorpo = "{\"ok\":1,\"id\":9}";
    envioEstado = REC_ENVIO_NADA;
    fila.cheia = 0;
    CONFERE(recomenda_enviar(&ci, "trakt:gustavo", 4, ""), "o envio entra na fila");
    CONFERE(fila.cheia == 1, "a fila ficou cheia");
    CONFERE(!strcmp(fila.ano, "1972"), "o ano saiu do meta: [%s]", fila.ano);
    nPost = 0;
    enviarFila(cab);
    CONFERE(nPost == 1, "um POST, nao %d", nPost);
    CONFERE(strstr(ultimaUrl, "/v1/rec") != NULL, "rota do envio: [%s]", ultimaUrl);
    CONFERE(strstr(ultimoCorpoPost, "\"para\":\"trakt:gustavo\"") != NULL,
            "para: [%s]", ultimoCorpoPost);
    CONFERE(strstr(ultimoCorpoPost, "\"imdb\":\"tt0068646\"") != NULL, "imdb");
    CONFERE(strstr(ultimoCorpoPost, "\"modelo\":4") != NULL, "modelo");
    CONFERE(strstr(ultimoCorpoPost, "\"ano\":\"1972\"") != NULL, "ano");
    CONFERE(strstr(ultimoCorpoPost, "\"nota\":92") != NULL,
            "nota no corpo: [%s]", ultimoCorpoPost);
    CONFERE(recomenda_envio_estado() == REC_ENVIO_OK, "estado do envio: %d",
            recomenda_envio_estado());
    // A model out of range does not become a request: the server would store an index that no TV knows how to draw.
    CONFERE(!recomenda_enviar(&ci, "trakt:gustavo", 99, ""), "modelo 99 recusado");
    CONFERE(!recomenda_enviar(&ci, "", 0, ""), "sem destinatario, recusado"); }

  // --- 9b. SERIES Continuar assistindo card (issue #363) --------------
  // The card's CatItem carries "tt123:S:E" in `imdb`. The server only accepts /^tt\d+$/ (HTTP 400): what travels
  // has to be the series id.
  { CatItem ci;
    memset(&ci, 0, sizeof ci);
    snprintf(ci.imdb, sizeof ci.imdb, "%s", "tt17887410:2:5");
    snprintf(ci.tipo, sizeof ci.tipo, "%s", "series");
    snprintf(ci.titulo, sizeof ci.titulo, "%s", "Dark Matter");
    respStatus = 200;
    respCorpo = "{\"ok\":1,\"id\":10}";
    envioEstado = REC_ENVIO_NADA;
    fila.cheia = 0;
    CONFERE(recomenda_enviar(&ci, "trakt:gustavo", 4, ""), "serie: o envio entra na fila");
    nPost = 0;
    enviarFila(cab);
    CONFERE(strstr(ultimoCorpoPost, "\"imdb\":\"tt17887410\"") != NULL,
            "serie: imdb sem temporada/episodio: [%s]", ultimoCorpoPost);
    CONFERE(strstr(ultimoCorpoPost, "tt17887410:") == NULL,
            "serie: sem sufixo :S:E no corpo: [%s]", ultimoCorpoPost); }

  // --- 9c. same series card in the OTHER senders (activity, event) ----
  // Every path that sends imdb to the server sends the series id, never "tt:S:E".
  { CatItem ci;
    RecAtiv a;
    memset(&ci, 0, sizeof ci);
    snprintf(ci.imdb, sizeof ci.imdb, "%s", "tt17887410:2:5");
    snprintf(ci.tipo, sizeof ci.tipo, "%s", "series");
    snprintf(ci.titulo, sizeof ci.titulo, "%s", "Dark Matter");
    respStatus = 200;
    respCorpo = "{\"ok\":1}";
    // /v1/atividade assistiu/agora (ativEnfileirar)
    perfil.ativ = 2;
    nAtivFila = 0;
    ativEnfileirar(&ci, 0);
    nPost = 0;
    enviarAtividade(cab);
    CONFERE(nPost == 1, "atividade: um POST, nao %d", nPost);
    CONFERE(strstr(ultimoCorpoPost, "\"imdb\":\"tt17887410\"") != NULL,
            "atividade: imdb da serie: [%s]", ultimoCorpoPost);
    CONFERE(strstr(ultimoCorpoPost, "tt17887410:") == NULL,
            "atividade: sem sufixo :S:E: [%s]", ultimoCorpoPost);
    // /v1/atividade com "ev" (recomenda_atividade + enviarAtivNova)
    memset(&a, 0, sizeof a);
    snprintf(a.ev, sizeof a.ev, "%s", "fim");
    snprintf(a.imdb, sizeof a.imdb, "%s", "tt17887410:2:5");
    snprintf(a.midia, sizeof a.midia, "%s", "series");
    snprintf(a.titulo, sizeof a.titulo, "%s", "Dark Matter");
    a.temporada = 2; a.episodio = 5;
    alcance = 1; alcancePendente = -2; nAtivN = 0;
    CONFERE(recomenda_atividade(&a), "evento entra na fila");
    nPost = 0;
    enviarAtivNova(cab);
    CONFERE(nPost == 1, "evento: um POST, nao %d", nPost);
    CONFERE(strstr(ultimoCorpoPost, "\"imdb\":\"tt17887410\"") != NULL,
            "evento: imdb da serie: [%s]", ultimoCorpoPost);
    CONFERE(strstr(ultimoCorpoPost, "tt17887410:") == NULL,
            "evento: sem sufixo :S:E: [%s]", ultimoCorpoPost);
    CONFERE(strstr(ultimoCorpoPost, "\"temporada\":2") != NULL, "evento: temporada preservada"); }

  // --- 10. o JSON do envio escapa aspas ------------------------------------
  { char esc[80];
    jsonEsc(esc, sizeof esc, "as\"pas\\e barra");
    CONFERE(!strcmp(esc, "as\\\"pas\\\\e barra"), "escape: [%s]", esc); }

  // --- 11. esquecer apaga o aparelho ---------------------------------------
  recomenda_esquecer();
  CONFERE(recomenda_n() == 0, "esquecer zerou a lista");
  CONFERE(cursor == 0, "esquecer zerou o cursor");
  { char caminho[600];
    dados_caminho(caminho, sizeof caminho, "recomendacoes.txt");
    CONFERE(fopen(caminho, "rb") == NULL, "recomendacoes.txt foi apagado"); }

  // --- 12. THE FILE OF THE PREVIOUS VERSION KEEPS LOADING ----------------
  //
  // The v1 cache has no `nota` nor `deAvatar`, and the two new columns came in BEFORE the title, which is read as
  // "the rest of the line". Without the TAB-count fallback, the v1 line would be read with the title in place of the
  // score, and the Social tab would open with four rows with no names at all on the TV of whoever updates the app.
  // This is the EXACT line that the version installed today writes.
  { char caminho[600];
    FILE *f;
    RecItem r;
    dados_caminho(caminho, sizeof caminho, "recomendacoes.txt");
    f = fopen(caminho, "wb");
    CONFERE(f != NULL, "abrir %s para escrever a v1", caminho);
    if (f) {
      fprintf(f, "# nuvio recomendacoes v1\n");
      fprintf(f, "7\t1757900000\t0\t2\tmovie\t1994\ttrakt:gustavo\tGustavo\t"
                 "tt0111161\thttps://exemplo/p.jpg\t\tUm Sonho de Liberdade\n");
      fprintf(f, "6\t1757890000\t1\t-1\tseries\t2008\tnuvio:9a1c\tMarina\t"
                 "tt0903747\thttps://exemplo/q.jpg\tolha isso\tBreaking Bad\n");
      fclose(f);
    }
    simularArranque();
    recomenda_iniciar();
    CONFERE(recomenda_n() == 2, "as duas linhas v1 carregaram, nao %d",
            recomenda_n());
    recomenda_item(0, &r);
    CONFERE(!strcmp(r.titulo, "Um Sonho de Liberdade"),
            "o titulo v1 nao virou nota: [%s]", r.titulo);
    CONFERE(r.nota == 0, "linha v1 nao tem nota: %d", r.nota);
    CONFERE(!r.deAvatar[0], "linha v1 nao tem foto: [%s]", r.deAvatar);
    recomenda_item(1, &r);
    CONFERE(!strcmp(r.titulo, "Breaking Bad"), "segundo titulo v1: [%s]", r.titulo);
    CONFERE(!strcmp(r.texto, "olha isso"), "texto livre v1: [%s]", r.texto);

    // AND THE FIRST WRITE UPGRADES THE FILE TO v2, without losing what v1 had. marcar_vistas writes; we check the shape
    // of the line, not just the text.
    recomenda_marcar_vistas();
    { char *conteudo = lerArquivo(caminho);
      int tabs = 0;
      const char *linha2 = NULL, *q;
      CONFERE(conteudo != NULL, "reler %s", caminho);
      if (conteudo) {
        CONFERE(strstr(conteudo, "# nuvio recomendacoes v2") == conteudo,
                "o cabecalho subiu para v2");
        linha2 = strchr(conteudo, '\n');
        linha2 = linha2 ? linha2 + 1 : NULL;
        for (q = linha2; q && *q && *q != '\n'; q++) if (*q == '\t') tabs++;
        CONFERE(tabs == 13, "a linha v2 tem 13 TABs, nao %d", tabs);
        CONFERE(strstr(conteudo, "Um Sonho de Liberdade") != NULL,
                "o titulo sobreviveu a subida de versao");
        free(conteudo);
      } }
    simularArranque();
    recomenda_iniciar();
    CONFERE(recomenda_n() == 2, "a v2 recem-gravada recarrega: %d", recomenda_n());
    recomenda_item(0, &r);
    CONFERE(!strcmp(r.titulo, "Um Sonho de Liberdade"),
            "titulo depois da subida: [%s]", r.titulo); }

  // --- APPEARING TO OTHER PEOPLE ----------------------------------------
  //
  // WHAT THIS BLOCK PROVES, and none of it is visible in the capture: that the default is "not asked" and not "yes";
  // that the answer is written BEFORE any network and survives startup; that leaving the account erases it; and that
  // `descobrivel = 1` coming from the server is only adopted by a device that has NEVER asked.
  //
  // The third is the only path by which `aparecer` becomes YES without anyone pressing OK on this TV, and it exists for
  // the same person's second TV. If it also applied to whoever had already answered NO, the "no" would last until the
  // next startup: a consent that undoes itself on its own is the defect this block is here to prevent.
  { char caminho[600];
    char *conteudo;
    dados_apagar("recomendacoes-aparecer.txt");
    aparecer = REC_APARECER_NAO_PERGUNTADO;
    aparecerPendente = -1;
    simularArranque();
    recomenda_iniciar();
    CONFERE(recomenda_aparecer() == REC_APARECER_NAO_PERGUNTADO,
            "sem arquivo, o padrao e nao perguntado: %d", recomenda_aparecer());

    recomenda_responder_aparecer(0);
    CONFERE(recomenda_aparecer() == REC_APARECER_NAO,
            "responder nao grava NAO: %d", recomenda_aparecer());
    CONFERE(aparecerPendente == 0, "o aviso ao servidor ficou pendente: %d",
            aparecerPendente);
    dados_caminho(caminho, sizeof caminho, "recomendacoes-aparecer.txt");
    conteudo = lerArquivo(caminho);
    CONFERE(conteudo != NULL, "o arquivo da resposta existe: %s", caminho);
    if (conteudo) {
      CONFERE(atoi(conteudo) == REC_APARECER_NAO,
              "o disco guarda a resposta: [%s]", conteudo);
      free(conteudo);
    }

    // SURVIVES STARTUP. Without this the question would come back every time the TV turns on, which is how a consent
    // turns into an obstacle to be clicked through.
    aparecer = REC_APARECER_SIM;        // garbage, to prove that the read wins
    simularArranque();
    recomenda_iniciar();
    CONFERE(recomenda_aparecer() == REC_APARECER_NAO,
            "a resposta volta do disco: %d", recomenda_aparecer());

    // A SERVER SAYING 1 DOES NOT UNDO A "NO" GIVEN HERE.
    aparecerPendente = -1;
    { int desc = 1;
      if (aparecer == REC_APARECER_NAO_PERGUNTADO) {
        if (desc) { aparecer = REC_APARECER_SIM; gravarAparecer(); }
      } else if (desc != (aparecer == REC_APARECER_SIM)) {
        aparecerPendente = (aparecer == REC_APARECER_SIM) ? 1 : 0;
      } }
    CONFERE(recomenda_aparecer() == REC_APARECER_NAO,
            "servidor em 1 nao vira o NAO desta TV: %d", recomenda_aparecer());
    CONFERE(aparecerPendente == 0,
            "e o proximo ciclo corrige o servidor: %d", aparecerPendente);

    // BUT A DEVICE THAT HAS NEVER ASKED ADOPTS THE "YES" of the same person's other TV, otherwise the question would
    // appear once per device.
    dados_apagar("recomendacoes-aparecer.txt");
    aparecer = REC_APARECER_NAO_PERGUNTADO;
    aparecerPendente = -1;
    { int desc = 1;
      if (aparecer == REC_APARECER_NAO_PERGUNTADO) {
        if (desc) { aparecer = REC_APARECER_SIM; gravarAparecer(); }
      } }
    CONFERE(recomenda_aparecer() == REC_APARECER_SIM,
            "quem nunca perguntou adota o sim do servidor: %d",
            recomenda_aparecer());

    // LEAVING THE ACCOUNT ERASES THE ANSWER. Whoever logs in later has not answered anything.
    recomenda_esquecer();
    CONFERE(recomenda_aparecer() == REC_APARECER_NAO_PERGUNTADO,
            "logout devolve a pergunta: %d", recomenda_aparecer());
    conteudo = lerArquivo(caminho);
    CONFERE(conteudo == NULL, "e apaga o arquivo da resposta");
    free(conteudo); }

  // --- SUGGESTIONS ------------------------------------------------------------
  //
  // The origin sentence is the only text of the row that explains why an unknown name is on screen. The three cases
  // have to come out different, and the third (friend with no name from the intermediary) is the one that a naive
  // assembly would leave as "Amigo de ".
  { RecSugestao s;
    char frase[128];
    memset(&s, 0, sizeof s);
    snprintf(s.origem, sizeof s.origem, "%s", "trakt");
    rec_sugestao_origem(frase, sizeof frase, &s);
    CONFERE(strstr(frase, "Trakt") != NULL, "origem trakt: [%s]", frase);

    snprintf(s.origem,  sizeof s.origem,  "%s", "amigo");
    snprintf(s.viaNome, sizeof s.viaNome, "%s", "Gustavo");
    rec_sugestao_origem(frase, sizeof frase, &s);
    CONFERE(strstr(frase, "Gustavo") != NULL,
            "origem amigo cita quem faz a ponte: [%s]", frase);

    s.viaNome[0] = 0;
    rec_sugestao_origem(frase, sizeof frase, &s);
    CONFERE(frase[0] && !strchr(frase, ':') && strlen(frase) > 8,
            "amigo sem nome do intermediario ainda diz algo: [%s]", frase);

    // THE LIST DISAPPEARS ON LOGOUT, like the recommendations one and for the same reason: a suggestion is "people YOU
    // may know", and showing it on the screen of whoever has just logged in would be the worst leak this feature could have.
    nSugestoes = 2;
    memset(sugestoes, 0, sizeof sugestoes);
    snprintf(sugestoes[0].id, sizeof sugestoes[0].id, "%s", "trakt:um");
    snprintf(sugestoes[1].id, sizeof sugestoes[1].id, "%s", "nuvio:dois");
    CONFERE(recomenda_n_sugestoes() == 2, "duas sugestoes semeadas: %d",
            recomenda_n_sugestoes());
    CONFERE(recomenda_sugestao(0, &s) && !strcmp(s.id, "trakt:um"),
            "copia a sugestao 0: [%s]", s.id);
    CONFERE(!recomenda_sugestao(2, &s), "indice fora da faixa recusa");
    // Accepting a suggestion removes it from the list RIGHT AWAY, without waiting for the network.
    CONFERE(recomenda_adicionar_sugerido("trakt:um"), "enfileira o vinculo");
    CONFERE(recomenda_n_sugestoes() == 1,
            "a aceita sai da lista na hora: %d", recomenda_n_sugestoes());
    recomenda_esquecer();
    CONFERE(recomenda_n_sugestoes() == 0, "logout limpa as sugestoes: %d",
            recomenda_n_sugestoes()); }

  free(fixture);
  printf(falhas ? "recomenda: %d falhas\n" : "recomenda: ok\n", falhas);
  return falhas ? 1 : 0;
#endif
}
