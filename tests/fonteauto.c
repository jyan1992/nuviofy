// ISSUE #130: HOW MANY URLS THE AUTOMATIC CHOICE TOUCHES BEFORE TOUCHING THE VIDEO.
//
// The reporter saw 6 files of the same series in the TorBox panel after ONE playback.
// Each "play" here is what costs one file on the debrid account: the GET with Range on
// the AIOStreams link, or the createtorrent of debrid.c. The test has no network: it
// counts the verificar() calls that streams.c would make.
//
//   bash tests/fonteauto.sh
#include "fonteauto.h"
#include "fonteregra.h"
#include <stdio.h>
#include <string.h>

static int falhas;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; printf("FALHOU %s:%d: ", __FILE__, __LINE__); \
  printf(__VA_ARGS__); printf("\n"); } } while (0)

#define N 12
typedef struct {
  int boa[N];            // 1 = a verificacao aprova
  int tocou[N];          // quantas vezes a URL desta fonte foi tocada
  unsigned char excl[N]; // a exclusao da lista (stream_automatico_excluir)
  int total;             // toques somados
} Cena;

static int verificar(int i, void *u) {
  Cena *c = u;
  c->tocou[i]++;
  c->total++;
  return c->boa[i];
}
static void falhou(int i, void *u) { ((Cena *)u)->excl[i] = 1; }

static void cena(Cena *c, int boas) {
  int i;
  memset(c, 0, sizeof *c);
  for (i = 0; i < N; i++) c->boa[i] = boas;
}

// One choice, like stream_primeira_boa: queue + verification in series.
static int escolher(Cena *c, int modo, int pedidas, int preferida,
                    const long *pontos, const unsigned char *acima, int *tocadas) {
  int fila[16], nf;
  nf = fonteauto_fila(modo, N, preferida, pontos, acima, c->excl,
                      fonteauto_tentativas(modo, pedidas), fila);
  return fonteauto_primeira(fila, nf, verificar, falhou, c, tocadas);
}

// THE WHOLE PLAYBACK, as app.c drives it: it chooses, hands the source to the player,
// and if the player fails (or, in "First in the list", if the check fails) it tries the
// next one while it fits in 1 + repor. `tocaNoPlayer[i]` = 1 if the player opens that
// source. Returns the index that played, or -1.
static int reproduzir(Cena *c, int modo, int repor, const int *tocaNoPlayer,
                      const long *pontos) {
  int tentativas = 0, maximo = 1 + repor;
  for (;;) {
    int e = escolher(c, modo, 8, -1, pontos, NULL, NULL);
    if (e < 0) {
      // app.c: only "First in the list" sends again after an empty check.
      if (modo == FONTEAUTO_PRIMEIRA && ++tentativas < maximo) continue;
      return -1;
    }
    tentativas++;
    if (tocaNoPlayer[e]) return e;
    c->excl[e] = 1;                       // tentarProximaFonteVOD
    if (tentativas >= maximo) return -1;
  }
}

// #221: add-ons 0 and 2 are missing; the partial list has sources from add-ons 1 and 3.
static int faltaAntes(int addon, void *u) { (void)u; return addon > 0; }
static void parcial(void) {
  long pt[3] = { 1080, 2160, 720 };
  unsigned char ac[3] = { 0, 0, 0 }, ex[3] = { 0, 0, 0 }, bo[3] = { 0, 1, 0 };
  int ad[3] = { 1, 1, 3 };
  FonteautoParcial p;
  memset(&p, 0, sizeof p);
  p.modo = FONTEAUTO_MELHOR; p.total = 3; p.preferida = -1; p.algumPendente = 1;
  p.pontos = pt; p.acimaTeto = ac; p.excluida = ex; p.boa = bo; p.addon = ad;
  p.pendenteAntes = faltaAntes;
  CONFERE(fonteauto_pode_decidir(&p), "melhor: a 4K boa ja presente nao decide");
  // "All add-ons" (PR #567): the good one already present does not decide while an
  // allowed add-on is missing; it decides when all of them have answered.
  p.esperaTodos = 1;
  CONFERE(!fonteauto_pode_decidir(&p), "todos os add-ons: decidiu com add-on pendente");
  p.algumPendente = 0;
  CONFERE(fonteauto_pode_decidir(&p), "todos os add-ons: todos responderam e nao decidiu");
  p.preferida = 2; p.algumPendente = 1;
  CONFERE(!fonteauto_pode_decidir(&p), "wait-all: preferred source bypassed pending add-on");
  p.prazoPassou = 1;
  CONFERE(!fonteauto_pode_decidir(&p), "wait-all: deadline bypassed pending add-on with preferred source");
  p.algumPendente = 0;
  CONFERE(fonteauto_pode_decidir(&p), "wait-all: preferred source blocked after all add-ons completed");
  p.algumPendente = 1; p.prazoPassou = 0;
  p.preferida = -1; p.esperaTodos = 0;
  bo[1] = 0;
  CONFERE(!fonteauto_pode_decidir(&p), "melhor: sem boa decidiu antes do prazo");
  p.prazoPassou = 1;
  CONFERE(fonteauto_pode_decidir(&p), "melhor: prazo passou e nao decidiu");
  p.prefPendente = 1;
  CONFERE(!fonteauto_pode_decidir(&p), "lembrada pendente: o prazo nao vale");
  p.preferida = 2;
  CONFERE(fonteauto_pode_decidir(&p), "lembrada presente nao decidiu");
  p.preferida = -1; p.prefPendente = 0; p.prazoPassou = 0;
  p.modo = FONTEAUTO_PRIMEIRA;
  CONFERE(!fonteauto_pode_decidir(&p), "primeira: o addon 0 falta e decidiu");
  ad[0] = ad[1] = 0;
  p.pendenteAntes = NULL;
  CONFERE(fonteauto_pode_decidir(&p), "primeira: nada antes falta e nao decidiu");
  ac[0] = 1;   // the first (in order) is now above the ceiling
  CONFERE(fonteauto_pode_decidir(&p), "primeira: a de dentro do teto (1) e a da fila");
  ac[1] = ac[2] = 1;
  CONFERE(!fonteauto_pode_decidir(&p), "primeira: so acima do teto e alguem falta");
  ex[0] = ex[1] = ex[2] = 1;
  p.prazoPassou = 1;
  CONFERE(!fonteauto_pode_decidir(&p), "sem candidata nao excluida decidiu");
  p.algumPendente = 0; ex[0] = 0;
  CONFERE(fonteauto_pode_decidir(&p), "ninguem falta e nao decidiu");
}

// #202: groups from fonteregra.h. Sources 0,1 = outside add-on (group 2); 2 = allowed
// but not matching the regex (1); 3 = allowed and matching (0); 4 = never (-1).
static void grupos(void) {
  long pt[5] = { 9000, 8000, 100, 50, 99999 };
  signed char g[5] = { 2, 2, 1, 0, -1 };
  unsigned char ex[5] = { 0 }, ac[5] = { 0 }, bo[5] = { 1, 1, 0, 0, 1 };
  int fila[8], nf;
  FonteautoParcial p;
  // A fila: grupo por grupo; dentro dele, a regra do modo.
  nf = fonteauto_fila_g(FONTEAUTO_MELHOR, 5, -1, pt, NULL, ex, g, 8, fila);
  CONFERE(nf == 4 && fila[0] == 3 && fila[1] == 2 && fila[2] == 0 && fila[3] == 1,
          "melhor em grupos: %d [%d %d %d %d]", nf, fila[0], fila[1], fila[2], fila[3]);
  nf = fonteauto_fila_g(FONTEAUTO_PRIMEIRA, 5, -1, pt, NULL, ex, g, 1, fila);
  CONFERE(nf == 1 && fila[0] == 3, "primeira em grupos escolheu %d", fila[0]);
  // The remembered one stays in front, even from another group.
  nf = fonteauto_fila_g(FONTEAUTO_MELHOR, 5, 0, pt, NULL, ex, g, 8, fila);
  CONFERE(fila[0] == 0 && fila[1] == 3, "lembrada em grupos: %d %d", fila[0], fila[1]);
  // ...and even when the regex in "Require" refuses it (group -1): the last source used
  // for this title is the priority (the owner's), the regex only orders the others.
  nf = fonteauto_fila_g(FONTEAUTO_MELHOR, 5, 4, pt, NULL, ex, g, 8, fila);
  CONFERE(nf == 5 && fila[0] == 4 && fila[1] == 3, "lembrada recusada pela regex: %d [%d %d]", nf, fila[0], fila[1]);
  nf = fonteauto_fila_g(FONTEAUTO_PRIMEIRA, 5, 4, pt, NULL, ex, g, 1, fila);
  CONFERE(nf == 1 && fila[0] == 4, "lembrada recusada pela regex (primeira): %d", fila[0]);
  { FonteautoParcial q;
    memset(&q, 0, sizeof q);
    q.modo = FONTEAUTO_MELHOR; q.total = 5; q.preferida = 4; q.algumPendente = 1; q.prefPendente = 1;
    q.pontos = pt; q.acimaTeto = ac; q.excluida = ex; q.boa = bo; q.grupo = g;
    CONFERE(fonteauto_pode_decidir(&q), "lembrada recusada pela regex nao decidiu"); }
  // Prefer by distance (fonteregra.h): groups beyond 3. The one that fails fewest
  // conditions comes first, even with fewer points; "the others" at the end.
  { signed char gd[5] = { 3, 1, FR_GRUPO_OUTROS, 2, FR_GRUPO_OUTROS + FR_FALTAS_MAX };
    nf = fonteauto_fila_g(FONTEAUTO_MELHOR, 5, -1, pt, NULL, ex, gd, 8, fila);
    CONFERE(nf == 5 && fila[0] == 1 && fila[1] == 3 && fila[2] == 0 && fila[3] == 2 && fila[4] == 4,
            "distancia: %d [%d %d %d %d %d]", nf, fila[0], fila[1], fila[2], fila[3], fila[4]);
    nf = fonteauto_fila_g(FONTEAUTO_PRIMEIRA, 5, -1, pt, NULL, ex, gd, 1, fila);
    CONFERE(nf == 1 && fila[0] == 1, "distancia (primeira): %d", fila[0]); }
  // Without groups it is the same as the usual queue.
  nf = fonteauto_fila_g(FONTEAUTO_MELHOR, 5, -1, pt, NULL, ex, NULL, 1, fila);
  CONFERE(fila[0] == 4, "sem grupos mudou a fila: %d", fila[0]);
  // So sobram os de fora (2 e 3 falharam): eles tocam, em ordem.
  ex[2] = ex[3] = 1;
  nf = fonteauto_fila_g(FONTEAUTO_MELHOR, 5, -1, pt, NULL, ex, g, 8, fila);
  CONFERE(nf == 2 && fila[0] == 0, "fallback: %d, %d", nf, fila[0]);
  ex[2] = ex[3] = 0;

  // Partial: the outside ones arrived (4K good one), the allowed one has not answered yet.
  memset(&p, 0, sizeof p);
  {
    signed char g2[2] = { 2, 2 };
    long p2[2] = { 9000, 8000 };
    unsigned char e2[2] = { 0, 0 }, a2[2] = { 0, 0 }, b2[2] = { 1, 1 };
    p.modo = FONTEAUTO_MELHOR; p.total = 2; p.preferida = -1; p.algumPendente = 1;
    p.pontos = p2; p.acimaTeto = a2; p.excluida = e2; p.boa = b2; p.grupo = g2;
    p.pendenteGrupoMin = 0;
    CONFERE(!fonteauto_pode_decidir(&p), "permitido pendente: os de fora sairam antes do prazo");
    p.prazoPassou = 1;
    CONFERE(fonteauto_pode_decidir(&p), "prazo passou: os de fora nao sairam");
    p.prazoPassou = 0; p.pendenteGrupoMin = 2;   // so falta gente de fora
    CONFERE(fonteauto_pode_decidir(&p), "permitidos responderam sem fonte: nao usou os outros");
    p.pendenteGrupoMin = 99; g2[0] = g2[1] = -1; p.prazoPassou = 1;
    CONFERE(!fonteauto_pode_decidir(&p), "tudo fora da regra decidiu");
  }
  // Instant: the first one of the best group goes out without being "good".
  memset(&p, 0, sizeof p);
  p.modo = FONTEAUTO_MELHOR; p.total = 5; p.preferida = -1; p.algumPendente = 1;
  p.pontos = pt; p.acimaTeto = ac; p.excluida = ex; p.boa = bo; p.grupo = g;
  p.pendenteGrupoMin = 0;
  CONFERE(fonteauto_pode_decidir(&p) == 0, "esperar: a 3 nao e boa e decidiu");
  p.instantaneo = 1;
  CONFERE(fonteauto_pode_decidir(&p) == 1, "instantaneo nao decidiu com a permitida presente");
  g[2] = g[3] = 2;            // sem permitida presente
  CONFERE(fonteauto_pode_decidir(&p) == 0, "instantaneo: usou os outros com permitido pendente");
  p.pendenteGrupoMin = 99;
  CONFERE(fonteauto_pode_decidir(&p) == 1, "instantaneo: ninguem permitido falta e nao decidiu");
}

// 2.0.2: add-on order. Sources 0..5 from three add-ons: A (rank 0) has 0 and 1, B (rank 1)
// has 2 and 3, C (outside the order, rank 98) has 4 and 5. Points: C's 4K (4) is the best,
// A's 1080p (0) ties in the band with B's (2).
static void ordemAddons(void) {
  long pt[6] = { 20500, 20400, 20300, 10000, 41000, 40000 };
  int rk[6] = { 0, 0, 1, 1, FR_ORDEM_SEM, FR_ORDEM_SEM };
  unsigned char ex[6] = { 0 }, ac[6] = { 0 }, bo[6] = { 0 };
  int fila[8], nf;
  FonteautoParcial p;
  // No: the usual queue, highest score first.
  nf = fonteauto_fila_o(FONTEAUTO_MELHOR, 6, -1, pt, NULL, ex, NULL, rk, FR_ORDEM_NAO, 8, fila);
  CONFERE(nf == 6 && fila[0] == 4 && fila[1] == 5 && fila[2] == 0, "ordem nao: %d %d %d", fila[0], fila[1], fila[2]);
  // Tie-break: in the same band (points / 10000) the add-on that comes earlier wins; a
  // higher band still rules (C's 4K stays ahead of the 1080p ones).
  nf = fonteauto_fila_o(FONTEAUTO_MELHOR, 6, -1, pt, NULL, ex, NULL, rk, FR_ORDEM_DESEMPATE, 8, fila);
  CONFERE(fila[0] == 4 && fila[1] == 5 && fila[2] == 0 && fila[3] == 1 && fila[4] == 2 && fila[5] == 3,
          "desempate: %d %d %d %d %d %d", fila[0], fila[1], fila[2], fila[3], fila[4], fila[5]);
  // Equal bands, different order from the score: B (more points) loses to A.
  pt[2] = 29000;
  nf = fonteauto_fila_o(FONTEAUTO_MELHOR, 4, -1, pt, NULL, ex, NULL, rk, FR_ORDEM_DESEMPATE, 8, fila);
  CONFERE(fila[0] == 0 && fila[1] == 1 && fila[2] == 2, "desempate A antes de B: %d %d %d", fila[0], fila[1], fila[2]);
  nf = fonteauto_fila_o(FONTEAUTO_MELHOR, 4, -1, pt, NULL, ex, NULL, rk, FR_ORDEM_NAO, 8, fila);
  CONFERE(fila[0] == 2, "sem ordem B (mais pontos) vence: %d", fila[0]);
  pt[2] = 20300;
  // Strict: all of A's sources, then B's, then the outside ones, each add-on under its mode
  // rule; C's 4K only after A and B.
  nf = fonteauto_fila_o(FONTEAUTO_MELHOR, 6, -1, pt, NULL, ex, NULL, rk, FR_ORDEM_ESTRITA, 8, fila);
  CONFERE(nf == 6 && fila[0] == 0 && fila[1] == 1 && fila[2] == 2 && fila[3] == 3 && fila[4] == 4 && fila[5] == 5,
          "estrita: %d %d %d %d %d %d", fila[0], fila[1], fila[2], fila[3], fila[4], fila[5]);
  // Strict does not drop below the ceiling: A's source above A's ceiling goes after the
  // ones inside the others' ceiling.
  ac[0] = ac[1] = 1;
  nf = fonteauto_fila_o(FONTEAUTO_MELHOR, 6, -1, pt, ac, ex, NULL, rk, FR_ORDEM_ESTRITA, 8, fila);
  CONFERE(fila[0] == 2 && fila[1] == 3 && fila[2] == 4 && fila[4] == 0, "estrita com teto: %d %d %d [%d]", fila[0], fila[1], fila[2], fila[4]);
  ac[0] = ac[1] = 0;
  // Excluida (falhou) sai e a estrita segue para a proxima.
  ex[0] = ex[1] = 1;
  nf = fonteauto_fila_o(FONTEAUTO_MELHOR, 6, -1, pt, NULL, ex, NULL, rk, FR_ORDEM_ESTRITA, 8, fila);
  CONFERE(nf == 4 && fila[0] == 2, "estrita sem o A: %d, %d", nf, fila[0]);
  ex[0] = ex[1] = 0;
  // First in the list: with the order, the earliest add-on; without it, the add-on's order.
  nf = fonteauto_fila_o(FONTEAUTO_PRIMEIRA, 6, -1, pt, NULL, ex, NULL, rk, FR_ORDEM_ESTRITA, 1, fila);
  CONFERE(nf == 1 && fila[0] == 0, "primeira estrita: %d", fila[0]);
  { int rk2[6] = { 1, 1, 0, 0, FR_ORDEM_SEM, FR_ORDEM_SEM };
    nf = fonteauto_fila_o(FONTEAUTO_PRIMEIRA, 6, -1, pt, NULL, ex, NULL, rk2, FR_ORDEM_ESTRITA, 8, fila);
    CONFERE(fila[0] == 2 && fila[1] == 3 && fila[2] == 0, "primeira com B antes: %d %d %d", fila[0], fila[1], fila[2]);
    nf = fonteauto_fila_o(FONTEAUTO_PRIMEIRA, 6, -1, pt, NULL, ex, NULL, rk2, FR_ORDEM_NAO, 8, fila);
    CONFERE(fila[0] == 0 && fila[1] == 1, "primeira sem ordem: %d %d", fila[0], fila[1]); }
  // The group still rules more than the order.
  { signed char g[6] = { 1, 1, 0, 0, 0, 0 };
    nf = fonteauto_fila_o(FONTEAUTO_MELHOR, 6, -1, pt, NULL, ex, g, rk, FR_ORDEM_ESTRITA, 8, fila);
    CONFERE(fila[0] == 2 && fila[4] == 0, "grupo antes da ordem: %d [%d]", fila[0], fila[4]); }
  // Decide early: only A and C have answered (B, the second in the order, is missing).
  memset(&p, 0, sizeof p);
  p.modo = FONTEAUTO_MELHOR; p.total = 3; p.preferida = -1; p.algumPendente = 1;
  { long p3[3] = { 20500, 41000, 40000 };
    int r3[3] = { 0, FR_ORDEM_SEM, FR_ORDEM_SEM };
    unsigned char e3[3] = { 0 }, a3[3] = { 0 }, b3[3] = { 0, 1, 1 };
    p.pontos = p3; p.excluida = e3; p.acimaTeto = a3; p.boa = b3; p.rank = r3;
    p.ordemUso = FR_ORDEM_ESTRITA; p.pendenteRankMin = 1;
    // A (rank 0) is first in the order: nothing before it is missing, so it decides now,
    // without waiting for B.
    CONFERE(fonteauto_pode_decidir(&p) == 1, "estrita: A respondeu, B pendente deve decidir");
    // Without strict order, A (not good) would wait for the deadline, since C's 4K is the
    // candidate and B is pending.
    p.ordemUso = FR_ORDEM_NAO; p.pendenteRankMin = 99;
    CONFERE(fonteauto_pode_decidir(&p) == 1, "sem ordem: a candidata e o 4K (boa)");
    // The first in the order is still missing: wait.
    p.ordemUso = FR_ORDEM_ESTRITA; p.pendenteRankMin = 0;
    CONFERE(fonteauto_pode_decidir(&p) == 0, "estrita: add-on antes ainda falta");
    // A candidate outside the order and a pending add-on from the order: wait too.
    { int r4[3] = { FR_ORDEM_SEM, FR_ORDEM_SEM, FR_ORDEM_SEM };
      p.rank = r4; p.pendenteRankMin = 1;
      CONFERE(fonteauto_pode_decidir(&p) == 0, "estrita: a ordem tem pendente e a candidata esta fora"); } }
  (void)bo;
}

int main(void) {
  Cena c;
  int e, tocadas, i;
  long pts[N];
  unsigned char acima[N];
  int player[N];

  for (i = 0; i < N; i++) pts[i] = 1000 + i;   // a MELHOR e a ultima

  // 1) The reported case: everything cached, everything serves. "First in the list" touches
  //    ONE URL: the one at index 0, in add-on order.
  cena(&c, 1);
  e = escolher(&c, FONTEAUTO_PRIMEIRA, 8, -1, pts, NULL, &tocadas);
  CONFERE(e == 0, "primeira da lista escolheu %d", e);
  CONFERE(tocadas == 1 && c.total == 1, "primeira da lista tocou %d URLs", c.total);

  // 2) "Best source" with everything serving: also ONE URL, the highest score. The earlier
  //    parallel batch touched at least 4 here (4 threads going out together).
  cena(&c, 1);
  e = escolher(&c, FONTEAUTO_MELHOR, 8, -1, pts, NULL, &tocadas);
  CONFERE(e == N - 1, "melhor fonte escolheu %d", e);
  CONFERE(c.total == 1, "melhor fonte tocou %d URLs com a primeira servindo", c.total);

  // 3) The preferred one (fontepref) goes in front in both modes, and stays
  //    ONE candidate in "First in the list" mode.
  cena(&c, 1);
  e = escolher(&c, FONTEAUTO_PRIMEIRA, 8, 5, pts, NULL, &tocadas);
  CONFERE(e == 5 && c.total == 1, "preferida: escolheu %d, tocou %d", e, c.total);

  // 4) "First in the list" never checks a second one, even when the first does not serve:
  //    whether to try another is decided by app.c's budget.
  cena(&c, 1); c.boa[0] = 0;
  e = escolher(&c, FONTEAUTO_PRIMEIRA, 8, -1, pts, NULL, &tocadas);
  CONFERE(e == -1 && c.total == 1, "primeira que falha: escolheu %d, tocou %d", e, c.total);
  CONFERE(c.excl[0] == 1, "a que falhou nao saiu da fila");
  //    ...and the next call goes to the 1st, without touching the 0 again.
  e = escolher(&c, FONTEAUTO_PRIMEIRA, 8, -1, pts, NULL, &tocadas);
  CONFERE(e == 1 && c.tocou[0] == 1 && c.total == 2, "reenvio: %d, 0 tocada %dx", e, c.tocou[0]);

  // 5) Quality ceiling: the one outside the ceiling goes to the end, without leaving.
  cena(&c, 1);
  memset(acima, 0, sizeof acima); acima[0] = acima[1] = 1;
  e = escolher(&c, FONTEAUTO_PRIMEIRA, 8, -1, pts, acima, &tocadas);
  CONFERE(e == 2 && c.total == 1, "teto: escolheu %d", e);
  memset(acima, 1, sizeof acima);
  cena(&c, 1);
  e = escolher(&c, FONTEAUTO_PRIMEIRA, 8, -1, pts, acima, &tocadas);
  CONFERE(e == 0, "tudo acima do teto: escolheu %d (tem de tocar mesmo assim)", e);

  // 6) "Best source" with the two best failing: in series, it stops at the third: 3 URLs,
  //    never a fourth.
  cena(&c, 1); c.boa[N - 1] = c.boa[N - 2] = 0;
  e = escolher(&c, FONTEAUTO_MELHOR, 8, -1, pts, NULL, &tocadas);
  CONFERE(e == N - 3 && c.total == 3, "melhor com 2 falhas: %d, tocou %d", e, c.total);
  CONFERE(c.tocou[N - 4] == 0, "tocou uma candidata depois da que serviu");

  // 7) O limite de `tentativas` vale: nada serve, 8 pedidas, 8 tocadas.
  cena(&c, 0);
  e = escolher(&c, FONTEAUTO_MELHOR, 8, -1, pts, NULL, &tocadas);
  CONFERE(e == -1 && c.total == 8, "nada serve: tocou %d", c.total);

  // 8) THE WHOLE PLAYBACK in "First in the list" with the default (repor = 2): 0 does not
  //    pass the check, 1 hangs in the player, 2 plays. 3 URLs, each one ONCE.
  cena(&c, 1); c.boa[0] = 0;
  for (i = 0; i < N; i++) player[i] = 1;
  player[1] = 0;
  e = reproduzir(&c, FONTEAUTO_PRIMEIRA, 2, player, pts);
  CONFERE(e == 2 && c.total == 3, "fluxo repor=2: tocou %d, total %d", e, c.total);
  for (i = 0; i < N; i++) CONFERE(c.tocou[i] <= 1, "URL %d tocada %dx", i, c.tocou[i]);

  // 9) "Another source if it fails" off: one URL and it's over.
  cena(&c, 1);
  for (i = 0; i < N; i++) player[i] = 0;
  e = reproduzir(&c, FONTEAUTO_PRIMEIRA, 0, player, pts);
  CONFERE(e == -1 && c.total == 1, "repor=0: tocou %d URLs", c.total);

  // 10) Limited worst case: nothing plays in the player, repor = 3 -> 4 URLs.
  cena(&c, 1);
  e = reproduzir(&c, FONTEAUTO_PRIMEIRA, 3, player, pts);
  CONFERE(e == -1 && c.total == 4, "repor=3, nada toca: %d URLs", c.total);

  // 11) "Best source" over the whole flow with everything serving: ONE URL.
  cena(&c, 1);
  for (i = 0; i < N; i++) player[i] = 1;
  e = reproduzir(&c, FONTEAUTO_MELHOR, 2, player, pts);
  CONFERE(e == N - 1 && c.total == 1, "melhor, fluxo: %d URLs", c.total);

  CONFERE(fonteauto_tentativas(FONTEAUTO_PRIMEIRA, 8) == 1, "primeira pede mais de 1");
  CONFERE(fonteauto_tentativas(FONTEAUTO_MELHOR, 8) == 8, "melhor mudou de 8");

  parcial();
  grupos();
  ordemAddons();

  if (falhas) { printf("fonteauto: %d falha(s)\n", falhas); return 1; }
  printf("fonteauto: tudo ok\n");
  return 0;
}
