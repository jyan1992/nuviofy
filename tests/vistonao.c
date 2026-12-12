// UNCHECKING AN EPISODE MUST WIN FROM ANY SOURCE (Silo, tt14688458).
//
// The owner's report on the TCL: unchecks T2E7..E10 (wants T2 seen only up to E6) and the episodes COME
// BACK checked. The map of watched items (vistoep.c) is rewritten by three readers, and none of them knew
// about the gesture after a while:
//   - Trakt (/shows/<id>/progress/watched): writes `completed` raw. If Trakt still says "watched" (remove
//     refused, no network, a race with the gesture's POST, another service re-sending), the mark comes back
//     when the page opens;
//   - the Nuvio account (sync_pull_watched_items): respected the journal (contapend.c), but the journal is
//     PRUNED as soon as the account confirms the delete, so a row that still comes in the next pull re-marked it;
//   - none of this survived closing the app.
//
// FAKE SOURCES, no network: the Trakt body is built here with the real shape
// (seasons[].episodes[].completed/last_watched_at), the account is the same fake server as tests/contapend.c,
// and the "disk" is an in-memory map.
//
// THIS FILE COMPILES ON THE PARENT COMMIT on purpose (only API that already existed), and there it FAILS the
// assertions: that is the proof the defect exists. With src/vistonao.c present, the .sh enables TEM_VISTONAO
// and the judge comes in.
#include "vistoep.h"
#include <stdint.h>
#include "contapend.h"
#include "contalib.h"
#include "catalogo.h"
#include "js.h"
#ifdef TEM_VISTONAO
#include "vistonao.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SILO "tt14688458"

static int falhas;
static void confere(const char *o_que, int obtido, int esperado) {
  int ok = obtido == esperado;
  printf("  %-62s %s (obtido %d, esperado %d)\n", o_que, ok ? "ok    " : "FALHOU",
         obtido, esperado);
  if (!ok) falhas++;
}

// ---------------------------------------------------------------- dubles
static int perfil = 1, logada = 0;
static long long agora = 1759000000000LL;   // 27/09/2025 19:06:40 UTC
static long long relogio(void) { return agora; }
int perfis_ativo(void) { return perfil; }
int perfis_sessao_travar(uint64_t g) { return g == 0; }
uint64_t perfis_sessao_geracao(void) { return 0; }
int perfis_sessao_atual(uint64_t g) { return !g; }
void perfis_sessao_destravar(void) {}
int sessao_logada(void) { return logada; }
const char *sessao_usuario(void) { return logada ? "u-123" : ""; }
const char *dados_cliente_id(void) { return "cliente-teste"; }

// "Disco": a few files by name (the account's journal and the unchecks).
#define DISCO_MAX 6
static struct { char nome[128]; char *txt; } disco[DISCO_MAX];
static int discoAcha(const char *n) {
  int i;
  for (i = 0; i < DISCO_MAX; i++) if (disco[i].txt && !strcmp(disco[i].nome, n)) return i;
  return -1;
}
char *dados_ler(const char *n) {
  int i = discoAcha(n);
  return i < 0 ? NULL : strdup(disco[i].txt);
}
int dados_gravar(const char *n, const char *c) {
  int i = discoAcha(n);
  if (i < 0) for (i = 0; i < DISCO_MAX && disco[i].txt; i++) {}
  if (i >= DISCO_MAX) return 0;
  snprintf(disco[i].nome, sizeof disco[i].nome, "%s", n);
  free(disco[i].txt);
  disco[i].txt = strdup(c);
  return 1;
}
int dados_apagar(const char *n) {
  int i = discoAcha(n);
  if (i >= 0) { free(disco[i].txt); disco[i].txt = NULL; }
  return 1;
}

char *contacache_ler(const char *s, int p, const char *u, long *q) {
  (void)s; (void)p; (void)u; (void)q; return NULL;
}
void cat_historico_definir_id(const char *i, const char *t, int v) { (void)i; (void)t; (void)v; }
// The catalog, which contalib.c asks of the LIBRARY (not used here).
const char *i18n(const char *s) { return s; }
int cat_n(void) { return 0; }
const CatItem *cat_item(int i) { (void)i; return NULL; }
int cat_indice_por_imdb(const char *imdb) { (void)imdb; return -1; }
void cat_definir_na_lista(int i, int n) { (void)i; (void)n; }
int cat_acrescentar_lote(const CatItem *v, int q, int *s) { (void)v; (void)q; (void)s; return 0; }

// THE ACCOUNT: accepts everything with 200 and counts the deletes. What it RETURNS on the pull is the test that
// decides (body passed to contalib_ler_vistos): this is how "the account confirmed the delete and the row still
// came" gets assembled.
static int nDelVis;
char *sessao_rpc(const char *fn, const char *corpo, int *st) {
  (void)corpo;
  *st = 200;
  if (!strcmp(fn, "sync_delete_watched_items")) nDelVis++;
  return strdup("[]");
}

// ---------------------------------------------------------------- fontes

// ISO-8601 of an instant in ms, as Trakt sends it in last_watched_at.
static const char *iso(long long ms, char *b, size_t tam) {
  time_t s = (time_t)(ms / 1000);
  struct tm tm;
  gmtime_r(&s, &tm);
  strftime(b, tam, "%Y-%m-%dT%H:%M:%S.000Z", &tm);
  return b;
}

// /shows/tt14688458/progress/watched with the real shape: 3 seasons of 10, T1 and T2 fully watched and T3 up to
// E8, the "30 no mapa (28 vistos)" of the TCL log. `vistoEm` is the last_watched_at of every watched episode;
// (tNovo, eNovo, novoEm) changes the one of ONE episode (0 = none); semData removes the field (a source that
// does not say when).
static char prog[16384];
static const char *progresso(long long vistoEm, int tNovo, int eNovo, long long novoEm,
                             int semData) {
  size_t u = 0;
  int t, e;
  char b[40];
  u += (size_t)snprintf(prog + u, sizeof prog - u, "{\"aired\":30,\"completed\":28,\"seasons\":[");
  for (t = 1; t <= 3; t++) {
    u += (size_t)snprintf(prog + u, sizeof prog - u,
                          "%s{\"number\":%d,\"aired\":10,\"completed\":%d,\"episodes\":[",
                          t > 1 ? "," : "", t, t < 3 ? 10 : 8);
    for (e = 1; e <= 10; e++) {
      int visto = t < 3 || e <= 8;
      long long em = (t == tNovo && e == eNovo) ? novoEm : vistoEm;
      u += (size_t)snprintf(prog + u, sizeof prog - u, "%s{\"number\":%d,\"completed\":%s",
                            e > 1 ? "," : "", e, visto ? "true" : "false");
      if (visto && !semData)
        u += (size_t)snprintf(prog + u, sizeof prog - u, ",\"last_watched_at\":\"%s\"",
                              iso(em, b, sizeof b));
      else
        u += (size_t)snprintf(prog + u, sizeof prog - u, ",\"last_watched_at\":null");
      u += (size_t)snprintf(prog + u, sizeof prog - u, "}");
    }
    u += (size_t)snprintf(prog + u, sizeof prog - u, "]}");
  }
  snprintf(prog + u, sizeof prog - u, "],\"next_episode\":{\"season\":3,\"number\":9}}");
  return prog;
}

// THE PERSON'S GESTURE, as episodios.c does it: vistoep_aplicar (local, right away) and then the destinations.
// Here only the account's matters (the journal); Trakt and Simkl are POSTs that do not return to the map.
static int gesto(const VistoPar *p, int n, int visto, int comConta) {
  VistoPar envio[32];
  int ja = 0, k = vistoep_aplicar(SILO, p, n, visto, envio, &ja);
  if (comConta && k) contapend_episodios(SILO, "series", envio, k, visto);
  return k;
}

static const VistoPar T2E7_10[4] = { {2, 7}, {2, 8}, {2, 9}, {2, 10} };

static int t2Vistos(void) {
  int e, k = 0;
  for (e = 1; e <= 10; e++) k += vistoep_estado(SILO, 2, e) == 1;
  return k;
}

// "Fechou e abriu o app" ("closed and reopened the app"): the memory goes away, the disk stays.
static void reabrir(void) {
  vistoep_esquecer();
  contapend_esquecer();
#ifdef TEM_VISTONAO
  vistonao_esquecer();
#endif
}

// Hypothesis player for the unchecking report ON THE SITE. It does not assert which of them happened on the TV:
// the episode and the remote response of that gesture are missing.
static int site(void) {
  const char *antes =
    "[{\"content_id\":\"tt14688458\",\"season\":2,\"episode\":6},"
    "{\"content_id\":\"tt14688458\",\"season\":2,\"episode\":5}]";
  const char *depois = "[{\"content_id\":\"tt14688458\",\"season\":2,\"episode\":5}]";
  const char *traktNao =
    "{\"seasons\":[{\"number\":2,\"episodes\":[{\"number\":6,\"completed\":false}]}]}";
  VistoPar par = {2, 6};
  logada = 1;
  contapend_relogio(relogio);

  puts("SITE: conta sem Trakt, snapshot perdeu T2E6 (nenhum gesto local)");
  contalib_ler_vistos(antes);
  contalib_aplicar_vistos();
  contalib_ler_vistos(depois);
  contalib_aplicar_vistos();
  confere("ausente do snapshot deixa de contar como visto",
          vistoep_estado(SILO, 2, 6) == 1, 0);

  puts("SITE: Trakt explicita false, sem jornal: remove do mapa");
  vistoep_ler_progresso(SILO, traktNao);
  confere("Trakt false remove o visto", vistoep_estado(SILO, 2, 6), 0);

  puts("SITE: gesto local ainda nao enviado deve sobreviver");
  vistoep_definir(SILO, 2, 6, 1);
  contapend_episodios(SILO, "series", &par, 1, 1);
  vistoep_ler_progresso(SILO, traktNao);
  contapend_aplicar_local();
  confere("jornal preserva visto local pendente", vistoep_estado(SILO, 2, 6), 1);
  confere("pendente continua na fila", contapend_pendentes(), 1);

  puts("SITE: gesto confirmado na conta, depois Trakt false, antes da poda");
  contapend_enviar();
  confere("nao ha envio pendente", contapend_pendentes(), 0);
  vistoep_ler_progresso(SILO, traktNao);
  contapend_aplicar_local();
  confere("confirmado antigo nao devolve visto retirado no Trakt",
          vistoep_estado(SILO, 2, 6), 0);
  printf("SITE: %d falha(s) de reconciliacao reproduzida(s); nao e captura da TV\n", falhas);
  return falhas ? 1 : 0;
}

int main(int argc, char **argv) {
  const long long DIA = 86400000LL;
  long long antes = agora - 7 * DIA;      // when Trakt says it was watched
  long long gestoMs;

  if (argc == 2 && !strcmp(argv[1], "--site")) return site();

  contapend_relogio(relogio);
  contapend_sem_fio(1);
  contalib_filtros(contapend_lista_oculta, contapend_visto_oculto);
#ifdef TEM_VISTONAO
  vistonao_relogio(relogio);
  vistoep_lapides(vistonao_barra, vistonao_gesto);   // o que app.c liga
#endif

  // ------------------------------------------------------------ Trakt
  printf("\nTrakt ainda diz 'visto' depois de a pessoa desmarcar (sem conta Nuvio):\n");
  confere("o progresso do Trakt entra inteiro (30 episodios)",
          vistoep_ler_progresso(SILO, progresso(antes, 0, 0, 0, 0)), 30);
  confere("28 vistos, como no log da TCL", vistoep_contar(SILO), 28);
  confere("desmarcar T2E7..E10 muda 4", gesto(T2E7_10, 4, 0, 0), 4);
  gestoMs = agora;
  confere("local na hora: T2 vista ate o E6", t2Vistos(), 6);
  agora += 60000;   // the person reopens the page a minute later
  vistoep_ler_progresso(SILO, progresso(antes, 0, 0, 0, 0));
  confere("o MESMO corpo do Trakt nao re-marca: T2 continua em 6", t2Vistos(), 6);
  confere("e a serie fica com 24 vistos, nao 28", vistoep_contar(SILO), 24);
  confere("o que nao foi desmarcado segue visto (T2E6)", vistoep_estado(SILO, 2, 6), 1);
  confere("desmarcado e 0 (sabe-se que NAO), e nao -1", vistoep_estado(SILO, 2, 7), 0);

  printf("\nfonte SEM data (last_watched_at nulo): a desmarcacao ganha:\n");
  vistoep_ler_progresso(SILO, progresso(antes, 0, 0, 0, 1));
  confere("T2 continua em 6", t2Vistos(), 6);

  printf("\nrelogio do servidor um pouco a frente do da TV nao e 'visto mais novo':\n");
  vistoep_ler_progresso(SILO, progresso(antes, 2, 9, gestoMs + 30000, 0));
  confere("visto 30 s 'depois' do gesto continua barrado (T2E9)", vistoep_estado(SILO, 2, 9), 0);

  printf("\ntocar um episodio POSTERIOR (T3E9) nao marca os anteriores:\n");
  vistoep_definir(SILO, 3, 9, 1);   // what player.c does on finishing: only the episode
  confere("T3E9 marcado", vistoep_estado(SILO, 3, 9), 1);
  confere("T2 continua em 6", t2Vistos(), 6);
  vistoep_ler_progresso(SILO, progresso(antes, 0, 0, 0, 0));
  confere("e o Trakt, relido depois disso, ainda nao re-marca", t2Vistos(), 6);

  printf("\nfechar e abrir o app: a desmarcacao esta em disco:\n");
  reabrir();
  vistoep_ler_progresso(SILO, progresso(antes, 0, 0, 0, 0));
  confere("T2 continua em 6 depois de reabrir", t2Vistos(), 6);

  printf("\ne por PERFIL: o outro perfil ve o que o Trakt dele diz:\n");
  perfil = 2;
  vistoep_esquecer();
  vistoep_ler_progresso(SILO, progresso(antes, 0, 0, 0, 0));
  confere("perfil 2: T2 inteira vista", t2Vistos(), 10);
  perfil = 1;
  vistoep_esquecer();
  vistoep_ler_progresso(SILO, progresso(antes, 0, 0, 0, 0));
  confere("de volta ao perfil 1: T2 em 6", t2Vistos(), 6);

  printf("\nvisto de novo em OUTRO aparelho, DEPOIS do gesto: o remoto mais novo ganha:\n");
  vistoep_ler_progresso(SILO, progresso(antes, 2, 7, gestoMs + DIA, 0));
  confere("T2E7 (visto um dia depois) volta a marcado", vistoep_estado(SILO, 2, 7), 1);
  confere("T2E8..E10 continuam desmarcados", t2Vistos(), 7);
  vistoep_ler_progresso(SILO, progresso(antes, 0, 0, 0, 0));
  confere("e T2E7 nao e barrado de novo por uma leitura mais velha", vistoep_estado(SILO, 2, 7), 1);

  printf("\nmarcar de novo na TV desfaz a desmarcacao:\n");
  { VistoPar um = { 2, 8 };
    confere("marcar T2E8 muda 1", gesto(&um, 1, 1, 0), 1); }
  vistoep_definir(SILO, 2, 8, 0);   // any reader zeroes it without being the gesture
  vistoep_ler_progresso(SILO, progresso(antes, 0, 0, 0, 0));
  confere("T2E8 volta com o Trakt (nao ha mais desmarcacao)", vistoep_estado(SILO, 2, 8), 1);
  confere("T2E9 e E10 seguem desmarcados", t2Vistos(), 8);

  // ------------------------------------------------------------ conta
  printf("\nconta Nuvio: a linha volta DEPOIS de o delete ser confirmado e da poda:\n");
  reabrir();
  logada = 1;
  { static const char *CONTA_ANTES =
      "[{\"content_id\":\"tt14688458\",\"content_type\":\"series\",\"season\":2,\"episode\":5,\"watched_at\":1758000000000},"
      "{\"content_id\":\"tt14688458\",\"content_type\":\"series\",\"season\":2,\"episode\":6,\"watched_at\":1758000000000}]";
    static char contaNova[400];
    static const VistoPar T2E5_6[2] = { {2, 5}, {2, 6} };
    static const VistoPar T2E6[1] = { {2, 6} };
    confere("a conta entrega 2 linhas", contalib_ler_vistos(CONTA_ANTES), 2);
    contalib_aplicar_vistos();
    confere("T2E5 e T2E6 vistos pela conta",
            (vistoep_estado(SILO, 2, 5) == 1) + (vistoep_estado(SILO, 2, 6) == 1), 2);
    (void)T2E5_6;
    confere("desmarcar T2E6 muda 1", gesto(T2E6, 1, 0, 1), 1);
    confere("o delete sobe e a conta confirma", contapend_enviar(), 1);
    confere("um sync_delete_watched_items saiu", nDelVis, 1);
    // Still in the journal: the pull is blocked by it (it was already like this).
    contalib_ler_vistos(CONTA_ANTES);
    contalib_aplicar_vistos();
    confere("com a entrada no jornal, a linha nao re-marca", vistoep_estado(SILO, 2, 6), 0);
    // Watched intent survives pruning: confirmation cannot make a stale pull win.
    agora += 10 * 60000;
    contapend_podar(agora);
    reabrir();
    contapend_aplicar_local();  // Sync restores the map from retained intent.
    confere("confirmed watched intent survives pruning and restart",
            contapend_visto_oculto(SILO, 2, 6, 1758000000000LL), 1);
    // ... and the row STILL comes (a stored copy, an old page, a delete the server accepted and did not apply).
    contalib_ler_vistos(CONTA_ANTES);
    contalib_aplicar_vistos();
    confere("a linha velha da conta NAO re-marca T2E6", vistoep_estado(SILO, 2, 6), 0);
    confere("T2E5, que ninguem desmarcou, segue visto", vistoep_estado(SILO, 2, 5), 1);
    // Reapplying the journal (sync.c does it on every cycle) does not touch it either.
    contapend_aplicar_local();
    confere("e o jornal reaplicado nao muda isso", vistoep_estado(SILO, 2, 6), 0);
    // Watched again on the phone AFTER the gesture: the newer watched_at wins.
    snprintf(contaNova, sizeof contaNova,
             "[{\"content_id\":\"tt14688458\",\"content_type\":\"series\",\"season\":2,\"episode\":6,\"watched_at\":%lld}]",
             agora + DIA);
    contalib_ler_vistos(contaNova);
    contalib_aplicar_vistos();
    confere("linha da conta MAIS NOVA que o gesto volta a marcar", vistoep_estado(SILO, 2, 6), 1);
  }

#ifdef TEM_VISTONAO
  // ------------------------------------------------------------ titulo
  printf("\ngesto na SERIE inteira (visto_titulo -> vistoep_titulo_gesto):\n");
  { static const VistoPar T1E2[1] = { {1, 2} };
    vistoep_esquecer();
    vistoep_fonte("tt7000002", 1, 1, 1, antes, NULL);
    vistoep_fonte("tt7000002", 1, 2, 1, antes, NULL);
    vistoep_fonte("tt7000002", 1, 3, 0, 0, NULL);
    vistoep_titulo_gesto("tt7000002", 0);           // desmarcar a serie
    confere("cada episodio visto ganha desmarcacao (T1E1)",
            vistonao_barra("tt7000002", 1, 1, antes), 1);
    confere("(T1E2)", vistonao_barra("tt7000002", 1, 2, antes), 1);
    confere("o que nao estava visto nao ganha (T1E3)",
            vistonao_barra("tt7000002", 1, 3, antes), 0);
    vistoep_fonte("tt7000002", 1, 1, 1, antes, NULL);
    confere("e a fonte que nao aplicou o remove nao traz de volta",
            vistoep_estado("tt7000002", 1, 1), 0);
    vistonao_gesto("tt7000002", T1E2, 1, 0);
    vistoep_titulo_gesto("tt7000002", 1);           // marcar a serie
    confere("marcar a serie solta todas (T1E1)", vistonao_barra("tt7000002", 1, 1, 0), 0);
    confere("(T1E2)", vistonao_barra("tt7000002", 1, 2, 0), 0);
  }

  // ------------------------------------------------------------ relogio
  printf("\nTV ligada sem relogio (1970): a desmarcacao nao perde para tudo:\n");
  { static const VistoPar T1E1[1] = { {1, 1} };
    long long certo = agora;
    agora = 86400000LL;                 // 02/01/1970
    vistonao_gesto("tt7000001", T1E1, 1, 0);
    confere("visto 'mais novo' que 1970 nao derruba o gesto",
            vistonao_barra("tt7000001", 1, 1, certo - DIA), 1);
    agora = certo;                      // a rede voltou, o relogio acertou
    confere("com o relogio certo, visto de ontem continua barrado",
            vistonao_barra("tt7000001", 1, 1, certo - DIA), 1);
    confere("e um visto de amanha (depois do gesto) ganha",
            vistonao_barra("tt7000001", 1, 1, certo + DIA), -1);
    confere("ganhou: a desmarcacao caiu", vistonao_barra("tt7000001", 1, 1, 0), 0);
  }

  // ------------------------------------------------------------ teto
  printf("\no arquivo de desmarcacoes tem teto e nao cresce sem limite:\n");
  { VistoPar cem[100];
    int lote, e, lotes = VISTONAO_MAX / 100 + 3;
    for (e = 0; e < 100; e++) { cem[e].temporada = 1; cem[e].episodio = (short)(e + 1); }
    for (lote = 0; lote < lotes; lote++) {   // 3 batches more than the ceiling
      char id[16];
      snprintf(id, sizeof id, "tt%07d", 9000000 + lote);
      agora += 1000;
      vistonao_gesto(id, cem, 100, 0);
    }
    confere("nunca passa do teto", vistonao_n() <= VISTONAO_MAX, 1);
    { char id[16];
      snprintf(id, sizeof id, "tt%07d", 9000000 + lotes - 1);
      confere("a mais NOVA ficou", vistonao_barra(id, 1, 100, 0), 1); }
    confere("a mais VELHA saiu", vistonao_barra("tt9000000", 1, 1, 0), 0);
    reabrir();
    confere("e o arquivo relido tambem respeita o teto", vistonao_n() <= VISTONAO_MAX, 1);
    confere("com o conteudo de antes", vistonao_n() > VISTONAO_MAX - 100, 1);
  }
#endif

  if (falhas) { printf("\n%d FALHA(S)\n", falhas); return 1; }
  printf("\nok  desmarcar ganha do Trakt, da conta e de fechar o app\n");
  return 0;
}
