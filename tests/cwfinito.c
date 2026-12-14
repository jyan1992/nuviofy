// CONTINUE WATCHING: a series watched to the end leaves the row, and comes back with its new episodes.
// Real progress, account history and row builder; only the episode guide and the linked services are
// fake (no network). The cases are the ones seen on a real profile on 2026-12-13.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#define trakt_enfeitar_lote_sessao guia_sessao
#define trakt_enfeitar_lote        guia
#define floppy_ativo               fp_ativo
#define floppy_continuar           fp_continuar
#define floppy_e_a_seguir          fp_a_seguir
#define floppy_continuar_falhou    fp_falhou
#define sessao_logada              conta_ligada
#include "../src/descoberta.c"
#include "perfis.h"

#define DIA (24LL * 3600 * 1000)
static long long AGORA;
static int comFloppy, logada = 1, pedidos;
static CatItem fpItem[8]; static int fpN;
int conta_ligada(void) { return logada; }
int fp_ativo(void) { return comFloppy; }
int fp_continuar(CatItem *s, int max) { (void)max; memcpy(s, fpItem, sizeof *s * (size_t)fpN); return fpN; }
int fp_a_seguir(const char *id) { int i; for (i = 0; i < fpN; i++) if (!fpItem[i].progresso && !strcmp(fpItem[i].imdb, id)) return 1; return 0; }
static void fp(const char *id, int t, int e, int pct, long long ms) {
  CatItem *f = &fpItem[fpN++];
  snprintf(f->imdb, sizeof f->imdb, "%s:%d:%d", id, t, e); snprintf(f->tipo, sizeof f->tipo, "series");
  f->temporada = t; f->episodio = e; f->progresso = pct; f->retomadoMs = ms;
}
int fp_falhou(void) { return 0; }

// The guide: last existing episode, and the release date of the suggested one (0 = no date).
static struct { const char *id; int t, e; long long ms; } GUIA[16];
static int nGuia;
static void existe(const char *id, int t, int e, long long ms) {
  GUIA[nGuia].id = id; GUIA[nGuia].t = t; GUIA[nGuia].e = e; GUIA[nGuia++].ms = ms;
}
int guia(CatItem *v, int n) {
  int i, j, w = 0;
  for (i = 0; i < n; i++) {
    pedidos++;
    for (j = 0; j < nGuia; j++)
      if (!strncmp(v[i].imdb, GUIA[j].id, strlen(GUIA[j].id)) && v[i].temporada == GUIA[j].t &&
          v[i].episodio == GUIA[j].e) break;
    if (j == nGuia) {
      char s[24]; snprintf(s, sizeof s, "%.*s", (int)strcspn(v[i].imdb, ":"), v[i].imdb);
      if (strcmp(s, "tt9000010")) cwo_conta_fim_marcar(s);   // tt9000010: the network fails
      continue;
    }
    cwo_marcar_estreia(v[i].imdb, GUIA[j].ms ? GUIA[j].ms : CWO_SEM_DATA);
    snprintf(v[i].titulo, sizeof v[i].titulo, "%s", GUIA[j].id);
    if (w != i) v[w] = v[i];
    w++;
  }
  return w;
}
int guia_sessao(CatItem *v, int n, uint64_t s) { (void)s; return guia(v, n); }

static void visto(const char *id, int t, int e, double pct, long long ms) {
  ProgRegistro r; memset(&r, 0, sizeof r);
  snprintf(r.contentId, sizeof r.contentId, "%s", id);
  snprintf(r.tipo, sizeof r.tipo, "series");
  prog_chave(r.chave, sizeof r.chave, id, t, e);
  r.temporada = t; r.episodio = e; r.durSeg = 3000; r.posSeg = 30 * pct; r.lastWatchedMs = ms; r.tocou = -1;
  assert(prog_aplicar_remoto(&r));
}
static char json[8192];
static void conta(const char *id, int t, int e, long long ms) {
  size_t n = strlen(json); time_t s = (time_t)(ms / 1000); char q[40];
  if (n) json[n - 1] = 0; else snprintf(json, sizeof json, "[");
  strftime(q, sizeof q, "%Y-%m-%dT%H:%M:%SZ", gmtime(&s)); n = strlen(json);
  snprintf(json + n, sizeof json - n, "%s{\"content_id\":\"%s\",\"content_type\":\"series\",\"season\":%d,"
           "\"episode\":%d,\"watched_at\":\"%s\"}]", n > 1 ? "," : "", id, t, e, q);
  assert(contalib_ler_vistos(json) > 0);
}
static CatItem fila[CONT_MAX]; static int nFila;
static void montarFila(void) { nFila = montarContinuar(fila, CONT_MAX); }
static const char *naFila(const char *id) {
  int i; size_t L = strlen(id);
  for (i = 0; i < nFila; i++) if (!strncmp(fila[i].imdb, id, L)) return fila[i].imdb;
  return "";
}
static int falhas;
static void quer(const char *caso, const char *id, const char *esperado) {
  const char *v = naFila(id);
  int ok = !strcmp(v, esperado);
  if (!ok) falhas++;
  printf("%s %s: \"%s\"%s%s\n", ok ? "ok    " : "FALHOU", caso, v, ok ? "" : " esperado ", ok ? "" : esperado);
}

int main(void) {
  assert(SDL_Init(SDL_INIT_TIMER) == 0);
  dados_iniciar(""); perfis_definir_ativo(1);
  AGORA = (long long)time(NULL) * 1000;
  comFloppy = 1;
  printf("proximo %d, highest %d, unaired %d, source %d, done %d\n", ajustes_cw_proximo(), ajustes_cw_do_episodio_mais_alto(), ajustes_cw_mostrar_nao_exibidos(), ajustes_cw_fonte(), ajustes_cw_concluido());

  visto("tt9000001", 1, 1, 40, AGORA - 9 * DIA);          // old pause, series finished afterwards
  visto("tt9000001", 2, 6, 100, AGORA - 5 * DIA);
  conta("tt9000001", 2, 6, AGORA - 5 * DIA);
  visto("tt9000002", 1, 4, 89, AGORA - 9 * DIA);          // finished on the phone, next one exists
  conta("tt9000002", 1, 7, AGORA - 4 * DIA);
  existe("tt9000002", 1, 8, AGORA - 30 * DIA);
  visto("tt9000003", 1, 3, 50, AGORA - 1 * DIA);          // really paused
  visto("tt9000003", 1, 2, 100, AGORA - 2 * DIA);
  existe("tt9000003", 1, 4, AGORA - 30 * DIA);
  conta("tt9000004", 1, 8, AGORA - 300 * DIA);            // caught up a year ago, new episode yesterday
  existe("tt9000004", 1, 9, AGORA - DIA / 2);
  conta("tt9000005", 1, 8, AGORA - 3 * DIA);              // next one announced, not out
  existe("tt9000005", 1, 9, AGORA + 5 * DIA);
  conta("tt9000006", 1, 8, AGORA - 3 * DIA);              // next one without a date
  existe("tt9000006", 1, 9, 0);
  visto("tt9000007", 3, 2, 99, AGORA - DIA / 4);          // just finished here, the account does not know
  existe("tt9000007", 3, 3, AGORA - 30 * DIA);
  visto("tt9000008", 1, 1, 30, AGORA - DIA / 5);          // started again from the first episode
  conta("tt9000008", 2, 5, AGORA - 100 * DIA);
  fp("tt9000009", 1, 5, 60, AGORA - 6 * DIA);             // paused on Floppy, last episode finished here
  visto("tt9000009", 1, 5, 100, AGORA - 2 * DIA);

  fp("tt9000011", 1, 1, 0, AGORA - 3 * DIA);              // Floppy starts over a finished series
  conta("tt9000011", 3, 8, AGORA - 90 * DIA);
  fp("tt9000012", 1, 1, 0, AGORA - 3 * DIA);              // followed on Floppy, never started
  visto("tt9000014", 1, 3, 100, AGORA - 10 * DIA);        // Floppy is one episode behind this TV
  existe("tt9000014", 1, 4, AGORA - 20 * DIA);
  fp("tt9000014", 1, 2, 0, AGORA - 3 * DIA);
  fp("tt9000013", 2, 4, 0, AGORA - 3 * DIA);              // a real next one that only Floppy knows
  visto("canale:X1", 33, 44, 20, AGORA - 8 * DIA);        // no guide, numbering all over the place
  visto("canale:X1", 1, 2, 100, AGORA - 2 * DIA);
  conta("tt9000010", 1, 3, AGORA - 2 * DIA);             // its lookup fails the first time

  montarFila();
  quer("finished series leaves", "tt9000001", "");
  quer("next episode of one finished elsewhere", "tt9000002", "tt9000002:1:8");
  quer("paused episode stays", "tt9000003", "tt9000003:1:3");
  quer("comes back with the new episode", "tt9000004", "tt9000004:1:9");
  quer("announced episode stays out", "tt9000005", "");
  quer("episode without a date stays out", "tt9000006", "");
  quer("next episode right after finishing", "tt9000007", "tt9000007:3:3");
  quer("rewatch stays", "tt9000008", "tt9000008:1:1");
  quer("finished here, paused on Floppy", "tt9000009", "");
  quer("Floppy restarts a finished series", "tt9000011", "");
  quer("Floppy suggests one never started", "tt9000012", "");
  quer("real next one from Floppy", "tt9000013", "tt9000013:2:4");
  quer("Floppy behind this TV", "tt9000014", "tt9000014:1:4");
  quer("last one finished, no guide", "canale:X1", "");
  { int i, p4 = -1, p2 = -1;
    for (i = 0; i < nFila; i++) { if (strstr(fila[i].imdb, "tt9000004")) p4 = i; if (strstr(fila[i].imdb, "tt9000002")) p2 = i; }
    if (p4 < 0 || p4 > p2) { falhas++; printf("FALHOU new episode goes before older ones (%d, %d)\n", p4, p2); } }

  { int antes = pedidos; montarFila();
    printf("lookups: %d, then %d\n", antes, pedidos - antes);
    if (pedidos - antes >= antes) { falhas++; printf("FALHOU the missing next episodes were asked again\n"); } }

  // The network is back: nothing to wait for.
  existe("tt9000010", 1, 4, AGORA - 30 * DIA);
  montarFila();
  quer("a failed lookup is asked again", "tt9000010", "tt9000010:1:4");

  // The finished series gets a new season: once the 6 h are over, it is back.
  existe("tt9000001", 2, 7, AGORA - DIA);
  { int i; for (i = 0; i < nCwNeg; i++) cwNeg[i].quando -= CWNEG_S + 1; }
  montarFila();
  quer("finished series is back with a new episode", "tt9000001", "tt9000001:2:7");

  // Nobody signed in: this TV is the only history.
  logada = 0; contalib_esquecer(); fpN = 0; comFloppy = 0; montarFila();
  quer("no account: next one from this TV", "tt9000007", "tt9000007:3:3");
  quer("no account: finished series", "tt9000009", "");
  printf(falhas ? "cwfinito: %d FALHA(S)\n" : "cwfinito: ok\n", falhas);
  return falhas != 0;
}
