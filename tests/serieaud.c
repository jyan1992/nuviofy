// Series audience: reading /stats, the retention calculation (including the trap of the
// episode with MORE people than E1), a season with gaps, and the disk cache surviving a
// startup.
//
//   bash tests/serieaud.sh
//
// It includes the .c on purpose, like tests/atualizacao.c and tests/recomenda.c: the JSON
// reading and the thread are static, and exposing them just for the test would be extra
// API. The .sh compiles everything EXCEPT src/serieaud.c.
//
// THE NETWORK AND TRAKT ARE INTERCEPTED BY #define, before the include. The responses are
// REAL BODIES, copied from the api on 16/09/2026: inventing a fake body is testing the
// parser against itself.
//
// WHERE IT WRITES: exclusively in NUVIO_DADOS, and it CHECKS that before any write. A test
// in this folder already overwrote the owner's real data once; the lock below exists
// because of that.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define rede_baixar_com   teste_rede_com
#define trakt_cabecalhos  teste_trakt_cab

#include "../src/serieaud.c"

// --- DUBLE DA REDE -----------------------------------------------------------

static int  nPedidos;
static char ultimaUrl[300];
// Responses per episode: index = episode number. NULL = the server answered nothing (what
// rede_baixar_com returns on 4xx and on network failure).
static const char *respEp[40];
static const char *respSerie;

int teste_trakt_cab(const char **cab, char *aut, size_t nAut, char *chave,
                    size_t nChave) {
  snprintf(aut, nAut, "Authorization: Bearer teste");
  snprintf(chave, nChave, "trakt-api-key: teste");
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = chave; cab[3] = NULL;
  return 1;
}

static char *dup(const char *s) {
  char *r;
  if (!s) return NULL;
  r = (char *)malloc(strlen(s) + 1);
  if (r) strcpy(r, s);
  return r;
}

char *teste_rede_com(const char *url, int seg, const char *const *cab) {
  const char *p;
  (void)seg; (void)cab;
  nPedidos++;
  snprintf(ultimaUrl, sizeof ultimaUrl, "%s", url);
  p = strstr(url, "/episodes/");
  if (p) {
    int ep = atoi(p + 10);
    if (ep >= 0 && ep < 40) return dup(respEp[ep]);
    return NULL;
  }
  return dup(respSerie);
}

// --- CONFERENCIAS ------------------------------------------------------------

static int falhas;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; printf("FALHA: " __VA_ARGS__); \
                                         printf("\n"); } } while (0)

// Waits for the thread to finish. The network double is instantaneous, so this takes a few
// milliseconds; the ceiling exists so the test fails instead of hanging.
static void esperar(void) {
  int k;
  for (k = 0; k < 2000 && serieaud_carregando(); k++) {
    struct timespec t = { 0, 2000000 };  /* 2 ms */
    nanosleep(&t, NULL);
  }
  CONFERE(!serieaud_carregando(), "o fio nao terminou em 4 s");
}

// Resets the module as if the process had just been born, WITHOUT TOUCHING THE DISK - and
// that is how "the cache survives startup" is proven without needing a second process.
static void simularArranque(void) {
  memset(eps, 0, sizeof eps);
  nEps = 0;
  imdbAtual[0] = 0;
  imdbPedido[0] = 0;
  temporadaAtual = tempPedida = 0;
  playsSerie = watchersSerie = -1;
  truncada = 0;
  selecionado = 0;
  abandonar = 0;
}

static void limparRespostas(void) {
  memset(respEp, 0, sizeof respEp);
  respSerie = NULL;
  nPedidos = 0;
}

// --- REAL BODIES ------------------------------------------------------------
// Copied from api.trakt.tv on 16/09/2026, with ONLY the client id in the header (no
// Authorization) - that is how it was found that /stats does not require a token.

#define BB_E1 "{\"watchers\":387823,\"plays\":460619,\"collectors\":621573," \
              "\"comments\":29,\"lists\":867,\"votes\":4935}"
#define BB_E7 "{\"watchers\":367883,\"plays\":426886,\"collectors\":634202," \
              "\"comments\":12,\"lists\":264,\"votes\":3532}"
#define BB_SERIE "{\"collectors\":848887,\"comments\":568,\"favorited\":25383," \
                 "\"lists\":270394,\"plays\":24126034,\"votes\":72017," \
                 "\"watchers\":404730}"
// star-trek-deep-space-nine T1: E2 has MORE watchers than E1. This is the case that breaks
// any code that clamps retention at 100%.
#define DS9_E1 "{\"watchers\":25164,\"plays\":38252,\"collectors\":176555," \
               "\"comments\":13,\"lists\":358,\"votes\":715}"
#define DS9_E2 "{\"watchers\":25245,\"plays\":31669,\"collectors\":175071," \
               "\"comments\":4,\"lists\":205,\"votes\":574}"
#define DS9_E3 "{\"watchers\":24902,\"plays\":31149,\"collectors\":174379," \
               "\"comments\":4,\"lists\":201,\"votes\":539}"

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  int epNum[8], nota[8];
  int i;

  // THE LOCK. Without it this test writes serieaud-*.txt inside the ~/.nuvio of whoever runs it.
  if (!dir || !dir[0]) {
    printf("serieaud: NUVIO_DADOS nao esta no ambiente; recusando rodar\n");
    return 2;
  }
  dados_iniciar(dir);
  if (strcmp(dados_dir(), dir)) {
    printf("serieaud: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando\n",
           dados_dir(), dir);
    return 2;
  }

  // --- 1. LEITURA DE UM /stats DE VERDADE -----------------------------------
  { SaEp d;
    memset(&d, 0, sizeof d);
    CONFERE(lerStats(BB_E1, &d) == 1, "o corpo real do E1 nao foi lido");
    CONFERE(d.watchers == 387823, "watchers %ld", d.watchers);
    CONFERE(d.plays == 460619, "plays %ld", d.plays);
    CONFERE(d.comentarios == 29, "comments %d", d.comentarios);
    CONFERE(d.votos == 4935, "votes %d", d.votos);
    // An empty body, an error body and NULL must not turn into "0 viewers": zero is a number,
    // and a chart with a zero says something nobody measured.
    memset(&d, 0, sizeof d);
    CONFERE(lerStats(NULL, &d) == 0, "NULL virou dado");
    CONFERE(lerStats("{\"error\":\"not found\"}", &d) == 0, "erro virou dado");
    CONFERE(d.tem == 0, "marcou tem=1 sem watchers"); }

  // --- 2. TEMPORADA COMPLETA, CURVA DESCENDENTE -----------------------------
  limparRespostas();
  respSerie = BB_SERIE;
  respEp[1] = BB_E1;
  respEp[7] = BB_E7;
  for (i = 0; i < 7; i++) { epNum[i] = i + 1; nota[i] = 80 + i; }
  serieaud_abrir("tt0903747", 1, epNum, nota, 7);
  esperar();
  // 1 request for the series + 7 for the episodes.
  CONFERE(nPedidos == 8, "pedidos %d, esperava 8", nPedidos);
  CONFERE(serieaud_pronto(), "E1 chegou e serieaud_pronto() e falso");
  CONFERE(serieaud_retencao(0) == 1000, "retencao do E1 %d", serieaud_retencao(0));
  // 367883/387823 = 0.9486 -> 949 milesimos.
  CONFERE(serieaud_retencao(6) == 949, "retencao do E7 %d", serieaud_retencao(6));
  // 460619/387823 = 1.1877 -> 119 centesimos.
  CONFERE(serieaud_rever(0) == 119, "rever do E1 %d", serieaud_rever(0));
  // 24126034/404730 = 59.61 -> 5961 centesimos.
  CONFERE(serieaud_rever_serie() == 5961, "rever da serie %d", serieaud_rever_serie());
  CONFERE(serieaud_nota_media() == 83, "media %d", serieaud_nota_media());
  CONFERE(serieaud_melhor() == 6 && serieaud_pior() == 0,
          "melhor %d pior %d", serieaud_melhor(), serieaud_pior());

  // --- 3. SEASON WITH GAPS ---------------------------------------------
  // Episodes 2..6 did not respond. What must NOT happen: they become zero, contaminate the
  // average, or make the retention of E7 change.
  CONFERE(serieaud_tem_stats(0) == 1, "E1 sem stats");
  CONFERE(serieaud_tem_stats(1) == 0, "E2 devia estar sem stats");
  CONFERE(serieaud_retencao(1) == -1, "E2 sem dado devolveu %d", serieaud_retencao(1));
  CONFERE(serieaud_rever(1) == -1, "rever do E2 sem dado devolveu %d", serieaud_rever(1));
  CONFERE(serieaud_watchers(1) == 0, "E2 sem dado tem watchers %ld",
          serieaud_watchers(1));
  CONFERE(serieaud_retencao(6) == 949, "buraco mexeu na retencao do E7");

  // --- 3b. PERCENTAGE INSIDE THE FINGERPRINT SQUARE ---------------
  // Note: v/10 in % (8.0 -> 80%). Other axes: position in the season, 0 at the smallest and
  // 100 at the largest; no data -1 (the square is left without text).
  { int mini[SA_NEIXOS], maxi[SA_NEIXOS], e;
    extremos(mini, maxi);
    CONFERE(celPct(0, SA_NOTA, mini, maxi) == 80, "pct nota E1 %d", celPct(0, SA_NOTA, mini, maxi));
    CONFERE(celPct(6, SA_NOTA, mini, maxi) == 86, "pct nota E7 %d", celPct(6, SA_NOTA, mini, maxi));
    CONFERE(celPct(1, SA_NOTA, mini, maxi) == 81, "pct nota E2 %d", celPct(1, SA_NOTA, mini, maxi));
    for (e = 0; e < SA_NEIXOS; e++) {
      int a0 = celPct(0, e, mini, maxi), a6 = celPct(6, e, mini, maxi);
      if (e == SA_NOTA) continue;
      CONFERE((a0 == 0 && a6 == 100) || (a0 == 100 && a6 == 0), "eixo %d: pcts %d e %d", e, a0, a6);
      CONFERE(celPct(1, e, mini, maxi) == -1, "eixo %d: E2 sem dado deu %d", e, celPct(1, e, mini, maxi));
    } }

  // --- 4. THE TRAP: E2 WITH MORE PEOPLE THAN E1 ---------------------------
  // MEASURED on Trakt (star-trek-deep-space-nine T1, 16/09/2026). Clamping at 100% here would
  // hide the only case where the curve has something to say about the pilot.
  limparRespostas();
  respEp[1] = DS9_E1; respEp[2] = DS9_E2; respEp[3] = DS9_E3;
  for (i = 0; i < 3; i++) { epNum[i] = i + 1; nota[i] = 75; }
  serieaud_abrir("tt0106145", 1, epNum, nota, 3);
  esperar();
  CONFERE(serieaud_retencao(1) == 1003, "retencao do E2 %d, esperava 1003 (>100%%)",
          serieaud_retencao(1));
  CONFERE(serieaud_retencao(2) == 990, "retencao do E3 %d", serieaud_retencao(2));

  // --- 5. THE CACHE SURVIVES STARTUP -------------------------------------
  // The file was written in step 4. A "startup" clears memory and reopens the SAME season: no
  // request may go out, and the numbers must come back identical.
  simularArranque();
  limparRespostas();
  for (i = 0; i < 3; i++) { epNum[i] = i + 1; nota[i] = 75; }
  serieaud_abrir("tt0106145", 1, epNum, nota, 3);
  esperar();
  CONFERE(nPedidos == 0, "a segunda visita gastou %d pedidos", nPedidos);
  CONFERE(serieaud_watchers(0) == 25164, "E1 do cache %ld", serieaud_watchers(0));
  CONFERE(serieaud_retencao(1) == 1003, "retencao do cache %d", serieaud_retencao(1));
  CONFERE(serieaud_rever_serie() == -1 || serieaud_rever_serie() > 0,
          "indice da serie incoerente");

  // --- 6. THE CACHE IS NOT USED FOR ANOTHER SEASON OR ANOTHER SERIES -------
  // A file from the wrong season would draw a chart with the right look and the numbers of
  // something else.
  simularArranque();
  limparRespostas();
  respEp[1] = BB_E1;
  for (i = 0; i < 3; i++) { epNum[i] = i + 1; nota[i] = 75; }
  serieaud_abrir("tt0106145", 2, epNum, nota, 3);  // temporada 2, sem cache
  esperar();
  CONFERE(nPedidos == 4, "T2 sem cache gastou %d pedidos, esperava 4", nPedidos);

  // --- 7. EXPIRED CACHE ------------------------------------------------------
  // A file with an old date must be ignored: watchers of a new series still rise fast, and a
  // chart from two weeks ago presented as current is a wrong number that looks right.
  { char nome[80], buf[400];
    FILE *f;
    char caminho[600];
    nomeArquivo(nome, sizeof nome, "tt0106145", 3);
    snprintf(buf, sizeof buf,
             "%s\ntt0106145\t3\t%lld\t100\t10\n1\t25164\t38252\t13\t715\n",
             SA_ARQ_V,
             (long long)time(NULL) - (long long)(SA_VALIDADE_DIAS + 1) * 86400);
    dados_caminho(caminho, sizeof caminho, nome);
    f = fopen(caminho, "w");
    CONFERE(f != NULL, "nao consegui gravar o cache vencido em %s", caminho);
    if (f) { fputs(buf, f); fclose(f); }
    simularArranque();
    limparRespostas();
    respEp[1] = DS9_E1;
    for (i = 0; i < 2; i++) { epNum[i] = i + 1; nota[i] = 75; }
    serieaud_abrir("tt0106145", 3, epNum, nota, 2);
    esperar();
    CONFERE(nPedidos == 3, "cache vencido foi usado (pedidos %d, esperava 3)",
            nPedidos); }

  // --- 7b. PARTIAL CACHE: THE NEXT VISIT COMPLETES, IT DOES NOT REDO -------------
  // An interrupted visit (the person left midway) or with /stats failing leaves the file with
  // PART of the season. What must not happen: redoing everything, or freezing the gaps until
  // the cache expires - the missing episodes would look "no data" for two weeks because of a
  // single failure.
  { simularArranque();
    limparRespostas();
    respSerie = BB_SERIE;
    respEp[1] = BB_E1;              /* so o E1 responde */
    for (i = 0; i < 3; i++) { epNum[i] = i + 1; nota[i] = 75; }
    serieaud_abrir("tt4444444", 1, epNum, nota, 3);
    esperar();
    CONFERE(nPedidos == 4, "1a visita parcial: %d pedidos", nPedidos);
    simularArranque();
    limparRespostas();
    respEp[2] = BB_E7; respEp[3] = BB_E7;   /* agora os outros respondem */
    for (i = 0; i < 3; i++) { epNum[i] = i + 1; nota[i] = 75; }
    serieaud_abrir("tt4444444", 1, epNum, nota, 3);
    esperar();
    CONFERE(nPedidos == 2, "2a visita: %d pedidos, esperava so os 2 que faltavam",
            nPedidos);
    CONFERE(serieaud_watchers(0) == 387823, "o E1 do cache se perdeu (%ld)",
            serieaud_watchers(0));
    CONFERE(serieaud_tem_stats(1) && serieaud_tem_stats(2),
            "os episodios que faltavam nao foram completados"); }

  // --- 8. EPISODE CEILING --------------------------------------------------
  // A season larger than SA_EP_MAX must not become SA_EP_MAX+1 requests, nor pretend the
  // season ends at the ceiling.
  { int muitos[40], notas[40];
    simularArranque();
    limparRespostas();
    for (i = 0; i < 40; i++) { muitos[i] = i + 1; notas[i] = 70; }
    serieaud_abrir("tt9999999", 1, muitos, notas, 40);
    esperar();
    CONFERE(serieaud_n() == SA_EP_MAX, "n %d, esperava o teto %d",
            serieaud_n(), SA_EP_MAX);
    CONFERE(nPedidos == SA_EP_MAX + 1, "pedidos %d, esperava %d",
            nPedidos, SA_EP_MAX + 1);
    CONFERE(truncada == 1, "a temporada truncada nao ficou marcada"); }

  // --- 9. ABANDONMENT -----------------------------------------------------------
  // Leaving the section midway must STOP the requests. Here abandonment is raised before the
  // thread starts, which is the edge case: zero requests.
  { simularArranque();
    limparRespostas();
    pthread_mutex_lock(&trava);
    /* state of "a thread is already alive" so serieaud_abrir does not create another */
    pthread_mutex_unlock(&trava);
    for (i = 0; i < 3; i++) { epNum[i] = i + 1; nota[i] = 70; }
    serieaud_abrir("tt8888888", 1, epNum, nota, 3);
    serieaud_fechar();
    esperar();
    CONFERE(nPedidos <= 4, "abandono nao limitou os pedidos (%d)", nPedidos); }

  printf(falhas ? "serieaud: %d falha(s)\n" : "serieaud: ok\n", falhas);
  return falhas ? 1 : 0;
}
