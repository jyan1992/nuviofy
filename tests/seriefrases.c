// Quotes (Wikiquote) and the production record (Wikidata): reading the SPARQL response,
// cleaning the wikitext, extracting the lines in the TWO formats Wikiquote uses, and the disk
// cache, including the NEGATIVE CACHE, which is what stops a title with nothing from costing
// two requests per visit forever.
//
//   bash tests/seriefrases.sh
//
// It includes the .c, like tests/recomenda.c: the parse and the thread are static. The .sh
// compiles everything EXCEPT src/seriefrases.c.
//
// THE WIKIDATA RESPONSE IS REAL, copied from query.wikidata.org on 16/09/2026. The WIKITEXT
// of the fixture reproduces the MARKUP FORMS observed on the real pages (a `== Personagem ==`
// heading with lines in `*`, from The Dark Knight (film); dialogue in `: '''Quem''': fala`,
// from Severance (TV series); the credits line in italics; the [[File:…]] line): that is what
// the parser has to cope with. The text of the lines is short and deliberately our own: what
// is under test is the markup, and copying whole Wikiquote pages into the repository is not
// needed for that.
//
// WHERE IT WRITES: exclusively to NUVIO_DADOS, and it CHECKS before writing.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define rede_baixar_com  teste_rede_com

#include "../src/seriefrases.c"

// --- DUBLE DA REDE -----------------------------------------------------------

static int  nPedidos, nSparql, nWiki;
static const char *respSparql, *respWiki;

static char *dup(const char *s) {
  char *r;
  if (!s) return NULL;
  r = (char *)malloc(strlen(s) + 1);
  if (r) strcpy(r, s);
  return r;
}

char *teste_rede_com(const char *url, int seg, const char *const *cab) {
  (void)seg;
  nPedidos++;
  // The identification header is not optional on Wikimedia: a request without it returns 403,
  // and the symptom on screen would be "this title has nothing".
  if (!cab || !cab[0] || !strstr(cab[0], "User-Agent:")) {
    printf("FALHA: pedido sem User-Agent\n");
    return NULL;
  }
  if (strstr(url, "query.wikidata.org")) { nSparql++; return dup(respSparql); }
  if (strstr(url, "wikiquote.org"))      { nWiki++;   return dup(respWiki); }
  return NULL;
}

// --- CONFERENCIAS ------------------------------------------------------------

static int falhas;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; printf("FALHA: " __VA_ARGS__); \
                                         printf("\n"); } } while (0)

static void esperar(void) {
  int k;
  for (k = 0; k < 2000 && seriefrases_carregando(); k++) {
    struct timespec t = { 0, 2000000 };
    nanosleep(&t, NULL);
  }
  CONFERE(!seriefrases_carregando(), "o fio nao terminou em 4 s");
}

static void simularArranque(void) {
  nFrases = nFatos = selecionado = 0;
  imdbAtual[0] = 0;
  imdbPedido[0] = 0;
  paginaWq[0] = 0;
  emPortugues = 0;
  abandonar = 0;
}

// --- FIXTURES ----------------------------------------------------------------

// REAL response from query.wikidata.org for tt0903747 (Breaking Bad), 16/09/2026, COPIED
// BYTE FOR BYTE, pretty-printing and all. The space in `"qe" : {` is NOT a detail: the first
// version of the reader looked for the raw `"qe":{`, passed with a hand-made compact fixture,
// and returned ZERO against the real server, for every title. An invented fixture does not
// catch that kind of defect.
//
// Note also the several `"value"` entries in the document: that is why sparqlCampo has to cut
// out the variable's object before searching.
static const char *SPARQL_BB =
  "{\n  \"head\" : {\n    \"vars\" : [ \"qe\", \"qp\", \"o\", \"ou\", \"b\","
  " \"bu\", \"n\", \"d\", \"loc\", \"pr\", \"em\", \"ba\" ]\n  },\n"
  "  \"results\" : {\n    \"bindings\" : [ {\n"
  "      \"qe\" : {\n        \"type\" : \"uri\",\n"
  "        \"value\" : \"https://en.wikiquote.org/wiki/Breaking_Bad\"\n      },\n"
  "      \"n\" : {\n        \"datatype\" : \"http://www.w3.org/2001/XMLSchema#decimal\",\n"
  "        \"type\" : \"literal\",\n        \"value\" : \"62\"\n      },\n"
  "      \"loc\" : {\n        \"type\" : \"literal\",\n"
  "        \"value\" : \"Albuquerque\"\n      },\n"
  "      \"pr\" : {\n        \"type\" : \"literal\",\n"
  "        \"value\" : \"Pr\xc3\xa9mio Peabody \xc2\xb7 Golden Globe Award de melhor s\xc3\xa9rie dram\xc3\xa1tica\"\n      },\n"
  "      \"em\" : {\n        \"xml:lang\" : \"pt\",\n        \"type\" : \"literal\",\n"
  "        \"value\" : \"AMC\"\n      }\n    } ]\n  }\n}";

// The same format, with an UNKNOWN currency in the budget and dollars at the box office: it
// proves that a fact with no recognised unit is OMITTED instead of coming out as a nine-digit
// number with no currency.
static const char *SPARQL_MOEDA =
  "{\n  \"results\" : {\n    \"bindings\" : [ {\n"
  "      \"o\" : { \"type\" : \"literal\", \"value\" : \"185000000\" },\n"
  "      \"ou\" : { \"type\" : \"uri\", \"value\" : \"http://www.wikidata.org/entity/Q999999\" },\n"
  "      \"b\" : { \"type\" : \"literal\", \"value\" : \"1006234167\" },\n"
  "      \"bu\" : { \"type\" : \"uri\", \"value\" : \"http://www.wikidata.org/entity/Q4917\" }\n"
  "    } ]\n  }\n}";

// Title with no item in Wikidata: a result row with ALL the variables without a value. This is
// the case for most series (see the measurement in seriefrases.h).
static const char *SPARQL_VAZIO =
  "{\n  \"head\" : { \"vars\" : [ \"qe\" ] },\n"
  "  \"results\" : { \"bindings\" : [ { } ] }\n}";

// Wikitext: the markup forms of the real pages, with short lines. Note what MUST be refused:
// the credits line in italics, the file line, and the "Taglines" section.
static const char *WIKI =
  "{\"parse\":{\"title\":\"Fixture\",\"wikitext\":{\"*\":\""
  "{{italic title}}\\n"
  "[[File:Alguma imagem.jpg|thumb|upright|uma legenda de imagem bem comprida]]\\n"
  ": ''Directed by [[Alguem]]. Written by [[Alguem]] and [[Outro]].''\\n"
  "\\n== Comissario Gordon ==\\n"
  "* A cidade precisa de alguem em quem confiar, e nao de mais um vigilante.\\n"
  "* Ele aguenta, porque nao e o heroi de que precisamos <ref>nota</ref> agora.\\n"
  "\\n== Dialogo ==\\n"
  ": '''Detetive''': [olhando pela janela] Voce sabe o que vai acontecer aqui.\\n"
  ": '''Gordon''': {{small|Sei}} Sei, e mesmo assim vou ficar ate o fim disso.\\n"
  "\\n== Taglines ==\\n"
  "* Uma frase de cartaz que nao e fala de personagem nenhum, e sim publicidade.\\n"
  "\"}}}";

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");

  if (!dir || !dir[0]) {
    printf("seriefrases: NUVIO_DADOS nao esta no ambiente; recusando rodar\n");
    return 2;
  }
  dados_iniciar(dir);
  if (strcmp(dados_dir(), dir)) {
    printf("seriefrases: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando\n",
           dados_dir(), dir);
    return 2;
  }

  CONFERE(strstr(CAB[0], "https://github.com/iqui27/nuvio-native-legacy") &&
          strstr(CAB_WQ[0], "https://github.com/iqui27/nuvio-native-legacy"),
          "Wikimedia User-Agent needs a public contact URL");

  // --- 1. sparqlCampo PICKS THE RIGHT VARIABLE ---------------------------------
  // The document has a "value" in every variable. A raw js_texto would return the first of them
  // for any question, and the box office would appear as "filming location" without anyone
  // noticing.
  { char v[300];
    CONFERE(sparqlCampo(SPARQL_BB, "qe", v, sizeof v) &&
            !strcmp(v, "https://en.wikiquote.org/wiki/Breaking_Bad"),
            "qe saiu \"%s\"", v);
    CONFERE(sparqlCampo(SPARQL_BB, "em", v, sizeof v) && !strcmp(v, "AMC"),
            "em saiu \"%s\"", v);
    CONFERE(sparqlCampo(SPARQL_BB, "n", v, sizeof v) && !strcmp(v, "62"),
            "n saiu \"%s\"", v);
    CONFERE(!sparqlCampo(SPARQL_BB, "o", v, sizeof v),
            "orcamento ausente virou \"%s\"", v);
    CONFERE(!sparqlCampo(SPARQL_VAZIO, "qe", v, sizeof v),
            "resultado vazio devolveu valor"); }

  // --- 2. LIMPEZA DE WIKITEXTO ----------------------------------------------
  { char s[SF_TEXTO];
    snprintf(s, sizeof s, "%s", "A [[w:Gotham|cidade]] precisa de [[Batman]].");
    limparWiki(s, sizeof s);
    CONFERE(!strcmp(s, "A cidade precisa de Batman."), "ligacoes: \"%s\"", s);
    snprintf(s, sizeof s, "%s", "'''Muito''' ''bem'' {{small|dito}} agora<ref>x</ref>.");
    limparWiki(s, sizeof s);
    CONFERE(!strcmp(s, "Muito bem agora."), "marcacao: \"%s\"", s);
    snprintf(s, sizeof s, "%s", "[olhando pela janela] Voce sabe.");
    limparWiki(s, sizeof s);
    CONFERE(!strcmp(s, "Voce sabe."), "rubrica: \"%s\"", s); }

  // --- 3. EXTRACTION OF THE LINES, IN BOTH FORMATS -----------------------------
  { SfFrase c[32];
    int n, i, temGordonSecao = 0, temDetetive = 0;
    // It goes through the SAME unescaping as the thread, not through a copy of it in the test.
    char *corpo = dup(WIKI);
    char *w = desescapar(corpo);
    CONFERE(w != NULL, "desescapar nao achou o wikitexto");
    n = w ? extrairFalas(w, c, 32) : 0;
    for (i = 0; i < n; i++) {
      if (!strcmp(c[i].quem, "Comissario Gordon")) temGordonSecao = 1;
      if (!strcmp(c[i].quem, "Detetive")) temDetetive = 1;
      // NOTHING that was refused may have got through.
      CONFERE(!strstr(c[i].texto, "Directed by"), "credito virou fala: %s", c[i].texto);
      CONFERE(!strstr(c[i].texto, "thumb"), "imagem virou fala: %s", c[i].texto);
      CONFERE(!strstr(c[i].texto, "cartaz"), "tagline virou fala: %s", c[i].texto);
      CONFERE(!strstr(c[i].texto, "[["), "sobrou marcacao: %s", c[i].texto);
      CONFERE(!strstr(c[i].texto, "{{"), "sobrou modelo: %s", c[i].texto);
      CONFERE(!strchr(c[i].texto, '\''), "sobrou aspa de marcacao: %s", c[i].texto);
    }
    CONFERE(n == 4, "extraiu %d falas, esperava 4", n);
    CONFERE(temGordonSecao, "a secao nao virou o nome de quem fala");
    CONFERE(temDetetive, "o negrito antes dos dois-pontos nao virou quem fala");
    free(corpo); }

  // --- 4. AN UNKNOWN CURRENCY OMITS THE FACT ------------------------------------
  // A nine-digit number with no unit is worse than no fact at all.
  nPedidos = nSparql = nWiki = 0;
  respSparql = SPARQL_MOEDA;
  respWiki = NULL;
  simularArranque();
  seriefrases_abrir("tt0468569");
  esperar();
  // THE LABEL IS STORED IN PORTUGUESE (the table key) and whoever translates it is the drawing:
  // the fact goes to the 30-day cache, and an already translated label would stay stuck in the
  // language of the moment it was fetched. That is why the test checks the raw Portuguese word,
  // in any language. History: measured on 16/09/2026: the test runs with ajustes_idioma_ingles()
  // = 1 (nothing called ajustes_iniciar, so the default holds), and on the day the language table
  // gained { "Bilheteria", "Box office" } this CONFERE check started failing without a single line
  // of seriefrases.c having changed. A test that breaks when someone TRANSLATES a word is checking
  // the language, not the behaviour, and the behaviour here is "the dollar box office appears,
  // the budget in an unknown currency disappears".
  { int i, temOrc = 0, temBil = 0;
    for (i = 0; i < seriefrases_n_fatos(); i++) {
      if (!strcmp(seriefrases_fato_rotulo(i), "Orçamento")) temOrc = 1;
      if (!strcmp(seriefrases_fato_rotulo(i), "Bilheteria")) temBil = 1;
    }
    CONFERE(!temOrc, "orcamento em moeda desconhecida foi mostrado");
    CONFERE(temBil, "bilheteria em dolar nao apareceu"); }

  // --- 5. FULL FLOW: TWO REQUESTS, NOT ONE MORE -----------------------
  nPedidos = nSparql = nWiki = 0;
  respSparql = SPARQL_BB;
  respWiki = WIKI;
  simularArranque();
  seriefrases_abrir("tt0903747:1:1");   // aceita a chave composta
  esperar();
  CONFERE(nSparql == 1 && nWiki == 1, "pedidos: %d sparql, %d wikiquote",
          nSparql, nWiki);
  CONFERE(seriefrases_n() == 4, "frases %d", seriefrases_n());
  CONFERE(!strcmp(seriefrases_pagina(), "Breaking Bad"), "pagina \"%s\"",
          seriefrases_pagina());
  CONFERE(seriefrases_em_portugues() == 0, "marcou pt numa pagina en");
  CONFERE(seriefrases_n_fatos() >= 4, "fatos %d", seriefrases_n_fatos());

  // --- 6. O CACHE SOBREVIVE AO ARRANQUE -------------------------------------
  simularArranque();
  nPedidos = nSparql = nWiki = 0;
  seriefrases_abrir("tt0903747");
  esperar();
  CONFERE(nPedidos == 0, "a segunda visita gastou %d pedidos", nPedidos);
  CONFERE(seriefrases_n() == 4, "frases do cache %d", seriefrases_n());
  CONFERE(!strcmp(seriefrases_pagina(), "Breaking Bad"),
          "pagina do cache \"%s\"", seriefrases_pagina());
  { int i, achou = 0;
    for (i = 0; i < seriefrases_n_fatos(); i++)
      if (!strcmp(seriefrases_fato_valor(i), "AMC")) achou = 1;
    CONFERE(achou, "a emissora nao voltou do cache"); }

  // --- 7. NEGATIVE CACHE ----------------------------------------------------
  // The common case, measured: most series have nothing. Without saving the "nothing", every
  // visit to those series pays the two requests again.
  nPedidos = nSparql = nWiki = 0;
  respSparql = SPARQL_VAZIO;
  respWiki = NULL;
  simularArranque();
  seriefrases_abrir("tt7777777");
  esperar();
  CONFERE(nSparql == 1 && nWiki == 0,
          "titulo sem nada: %d sparql, %d wikiquote (esperava 1 e 0)",
          nSparql, nWiki);
  CONFERE(seriefrases_n() == 0 && seriefrases_n_fatos() == 0,
          "titulo sem nada trouxe %d frases e %d fatos",
          seriefrases_n(), seriefrases_n_fatos());
  simularArranque();
  nPedidos = 0;
  seriefrases_abrir("tt7777777");
  esperar();
  CONFERE(nPedidos == 0, "o cache negativo nao pegou (%d pedidos)", nPedidos);

  // --- 8. A TRANSPORT FAILURE IS NOT NEGATIVE CACHE -----------------------
  // IT REALLY HAPPENED in the live check: query.wikidata.org timed out (libcurl error 28) and the
  // previous version saved "this title has nothing", which would last 30 days. With no response
  // there is no fact to keep, and the next visit HAS to try again.
  nPedidos = nSparql = nWiki = 0;
  respSparql = NULL;                 /* rede_baixar_com devolve NULL em falha */
  respWiki = NULL;
  simularArranque();
  seriefrases_abrir("tt5555555");
  esperar();
  CONFERE(nSparql == 1, "%d pedidos na falha, esperava 1", nSparql);
  simularArranque();
  nPedidos = nSparql = 0;
  respSparql = SPARQL_VAZIO;
  seriefrases_abrir("tt5555555");
  esperar();
  CONFERE(nSparql == 1, "a falha virou cache negativo (%d pedidos na 2a visita)",
          nSparql);

  // --- 9. CACHE VENCIDO ------------------------------------------------------
  { char nome[64], caminho[600], buf[200];
    FILE *f;
    nomeArquivo(nome, sizeof nome, "tt6666666");
    snprintf(buf, sizeof buf, "%s\n%lld\t\t0\n", SF_ARQ_V,
             (long long)time(NULL) - (long long)(SF_VALIDADE_DIAS + 1) * 86400);
    dados_caminho(caminho, sizeof caminho, nome);
    f = fopen(caminho, "w");
    CONFERE(f != NULL, "nao consegui gravar o cache vencido");
    if (f) { fputs(buf, f); fclose(f); }
    simularArranque();
    nPedidos = 0;
    respSparql = SPARQL_VAZIO;
    seriefrases_abrir("tt6666666");
    esperar();
    CONFERE(nPedidos == 1, "cache vencido foi usado (%d pedidos)", nPedidos); }

  printf(falhas ? "seriefrases: %d falha(s)\n" : "seriefrases: ok\n", falhas);
  return falhas ? 1 : 0;
}
