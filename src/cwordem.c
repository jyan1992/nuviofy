#include "cwordem.h"
#include "idiomacod.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

int cwo_futuro(const CwoItem *it, long long agoraMs) {
  return it && it->aSeguir && it->estreiaMs != CWO_SEM_DATA && it->estreiaMs > agoraMs;
}

// Casa (2026-12-15): see CWO_NOVIDADE_DIAS in cwordem.h.
int cwo_novidade(long long estreiaMs, long long retomadoMs, long long agoraMs) {
  return estreiaMs != CWO_SEM_DATA && estreiaMs > 0 && estreiaMs == retomadoMs &&
         estreiaMs <= agoraMs && agoraMs - estreiaMs <= CWO_NOVIDADE_DIAS * 86400000LL;
}

int cwo_ordenar(const CwoItem *v, int n, int modo, long long agoraMs, int *perm) {
  int i, w = 0, principal;
  if (!v || !perm || n <= 0) return 0;
  // Default preserves last-watched order across paused and next-up items.
  if (modo == CWO_PADRAO) {
    for (i = 0; i < n; i++) perm[i] = i;
    return n;
  }
  // Casa (2026-12-15): a new episode that just aired opens the row in every mode (cwo_novidade).
  for (i = 0; i < n; i++) if (v[i].novo && !cwo_futuro(&v[i], agoraMs)) perm[w++] = i;
  for (i = 0; i < n; i++) if (!v[i].aSeguir && !v[i].novo) perm[w++] = i;
  for (i = 0; i < n; i++)
    if (v[i].aSeguir && !v[i].novo && (modo == CWO_PADRAO || !cwo_futuro(&v[i], agoraMs))) perm[w++] = i;
  principal = w;
  if (modo != CWO_PADRAO)
    for (i = 0; i < n; i++) if (cwo_futuro(&v[i], agoraMs)) perm[w++] = i;
  return principal;
}

void cwo_corte(int principal, int nFut, int max, int *nPrincipal, int *nFuturos) {
  int reserva, mp, mf;
  if (principal < 0) principal = 0;
  if (nFut < 0) nFut = 0;
  if (max < 0) max = 0;
  reserva = max / 3 > 0 ? max / 3 : 1;
  if (reserva > nFut) reserva = nFut;
  if (reserva > max) reserva = max;
  mp = principal < max - reserva ? principal : max - reserva;
  mf = nFut < max - mp ? nFut : max - mp;
  if (nPrincipal) *nPrincipal = mp;
  if (nFuturos) *nFuturos = mf;
}

// --- Premiere dates ----------------------------------------------------------
// 200: the row holds up to 40 items per source (3 sources = 120) and Trakt keeps up to
// 64 "up next" (TK_ULT_MAX). When full, the oldest is overwritten in a rotation.
#define CWO_EST_MAX 200
static struct { char id[40]; long long ms; } est[CWO_EST_MAX];
static int nEst, proxEst;
static pthread_mutex_t estTrava = PTHREAD_MUTEX_INITIALIZER;

void cwo_marcar_estreia(const char *id, long long ms) {
  int i;
  if (!id || !id[0]) return;
  pthread_mutex_lock(&estTrava);
  for (i = 0; i < nEst; i++)
    if (!strcmp(est[i].id, id)) { est[i].ms = ms; pthread_mutex_unlock(&estTrava); return; }
  i = nEst < CWO_EST_MAX ? nEst++ : proxEst;
  proxEst = (i + 1) % CWO_EST_MAX;
  snprintf(est[i].id, sizeof est[i].id, "%s", id);
  est[i].ms = ms;
  pthread_mutex_unlock(&estTrava);
}

int cwo_estreia_em(int i, char *id, size_t cap, long long *ms) {
  int ok;
  pthread_mutex_lock(&estTrava);
  ok = i >= 0 && i < nEst;
  if (ok) { snprintf(id, cap, "%s", est[i].id); *ms = est[i].ms; }
  pthread_mutex_unlock(&estTrava);
  return ok;
}

// Casa (2026-12-16): TEST HOOK for the "new episode" card (item 16). A real case needs an episode that aired
// in the last 7 days after the one last watched, which the test profile rarely has. With a series id set
// here (from the optional file cw-novidade-teste.txt, see descoberta.c) every episode of that series reads
// as released at `testeMs`. Without the file nothing changes.
static char testePrefixo[32];
static long long testeMs;
void cwo_teste_novidade(const char *serie, long long ms) {
  pthread_mutex_lock(&estTrava);
  snprintf(testePrefixo, sizeof testePrefixo, "%s", serie ? serie : "");
  testeMs = ms;
  pthread_mutex_unlock(&estTrava);
}

long long cwo_estreia(const char *id) {
  long long ms = CWO_SEM_DATA;
  int i;
  size_t lp;
  if (!id || !id[0]) return ms;
  pthread_mutex_lock(&estTrava);
  lp = strlen(testePrefixo);
  if (lp && !strncmp(id, testePrefixo, lp) && (id[lp] == 0 || id[lp] == ':')) {
    ms = testeMs;
    pthread_mutex_unlock(&estTrava);
    return ms;
  }
  for (i = 0; i < nEst; i++)
    if (!strcmp(est[i].id, id)) { ms = est[i].ms; break; }
  pthread_mutex_unlock(&estTrava);
  return ms;
}

// --- Upcoming row ------------------------------------------------------------
// Cap of the row (CONT_MAX / CW_TETO). cwo_corte with 0 paused returns up to max
// upcoming items; the table must fit them all, otherwise the last ones stay in
// "Continue watching" and never become "Upcoming episodes".
#define CWO_FUT_MAX CWO_FILEIRA_MAX
_Static_assert(CWO_FUT_MAX >= 40 && CWO_FUT_MAX == CWO_FILEIRA_MAX,
               "futuros publicados cabem na fileira");
static char fut[CWO_FUT_MAX][64];
static int nFut;
static pthread_mutex_t futTrava = PTHREAD_MUTEX_INITIALIZER;

static unsigned futRev;

void cwo_publicar_futuros(const char *const *ids, int n) {
  static char novo[CWO_FUT_MAX][64];
  int i, nNovo = 0;
  for (i = 0; ids && i < n && nNovo < CWO_FUT_MAX; i++)
    if (ids[i] && ids[i][0]) snprintf(novo[nNovo++], sizeof novo[0], "%s", ids[i]);
  pthread_mutex_lock(&futTrava);
  if (nNovo != nFut || memcmp(novo, fut, sizeof fut[0] * (size_t)nNovo)) {
    memcpy(fut, novo, sizeof fut[0] * (size_t)nNovo);
    nFut = nNovo;
    futRev++;
  }
  pthread_mutex_unlock(&futTrava);
}

unsigned cwo_revisao(void) {
  unsigned r;
  pthread_mutex_lock(&futTrava);
  r = futRev;
  pthread_mutex_unlock(&futTrava);
  return r;
}

int cwo_e_futuro(const char *id) {
  int i, sim = 0;
  if (!id || !id[0]) return 0;
  pthread_mutex_lock(&futTrava);
  for (i = 0; i < nFut && !sim; i++) sim = !strcmp(fut[i], id);
  pthread_mutex_unlock(&futTrava);
  return sim;
}

// --- Rotulo da estreia -------------------------------------------------------
int cwo_data_curta(long long estreiaMs, long long agoraMs, int idioma, int maiusc,
                   char *dst, size_t cap) {
  struct tm e, a;
  time_t te, ta;
  // 16: o mes em cirilico ocupa 2 bytes por letra, e a caixa alta mantem o tamanho.
  char mes[16];
  if (!dst || cap < 1) return 0;
  dst[0] = 0;
  if (estreiaMs == CWO_SEM_DATA) return 0;
  // By the UTC calendar, like the `released` of Cinemeta (see agenda.h, point 3): a
  // TV's time zone is not always right, and with it the premiere would shift a day from
  // device to device.
  te = (time_t)(estreiaMs / 1000LL);
  ta = (time_t)(agoraMs / 1000LL);
  if (!gmtime_r(&te, &e) || !gmtime_r(&ta, &a)) return 0;
  if (e.tm_mon < 0 || e.tm_mon > 11) return 0;
  snprintf(mes, sizeof mes, "%s", idioma_mes_curto(idioma, e.tm_mon));
  if (maiusc) { char cx[16]; idioma_maiusc_em(idioma, cx, sizeof cx, mes); snprintf(mes, sizeof mes, "%s", cx); }
  // The year only when it is not the current one, like the short dates of noticias.c.
  // The ORDER (day month, month day, year first) is the language's: see idioma_data_curta.
  idioma_data_curta(idioma, e.tm_mday, mes,
                    e.tm_year != a.tm_year ? e.tm_year + 1900 : 0, dst, cap);
  return 1;
}

// --- Account "up next" -------------------------------------------------------------
// CONTA_SEMENTES (64, descoberta.c) is the cap of seeds per round; 72 leaves room.
#define CWO_CONTA_MAX 72
static char conta[CWO_CONTA_MAX][40];
static unsigned char contaFim[CWO_CONTA_MAX];
static int nConta;
static pthread_mutex_t contaTrava = PTHREAD_MUTEX_INITIALIZER;

void cwo_conta_definir(const char *const *ids, int n) {
  int i;
  pthread_mutex_lock(&contaTrava);
  nConta = 0;
  memset(contaFim, 0, sizeof contaFim);
  for (i = 0; ids && i < n && nConta < CWO_CONTA_MAX; i++)
    if (ids[i] && ids[i][0]) snprintf(conta[nConta++], sizeof conta[0], "%s", ids[i]);
  pthread_mutex_unlock(&contaTrava);
}

// The "up next" items that the UNMARKING moved (descoberta.c, ajustarASeguir): the new
// id ("tt:2:7") is not in the Trakt/Simkl/account list, which speak of the remote's
// episode. They come in here and count as "up next" for everyone who asks.
static char ajust[CWO_CONTA_MAX][40];
static int nAjust;

void cwo_ajustados_definir(const char *const *ids, int n) {
  int i;
  pthread_mutex_lock(&contaTrava);
  nAjust = 0;
  for (i = 0; ids && i < n && nAjust < CWO_CONTA_MAX; i++)
    if (ids[i] && ids[i][0]) snprintf(ajust[nAjust++], sizeof ajust[0], "%s", ids[i]);
  pthread_mutex_unlock(&contaTrava);
}

int cwo_conta_a_seguir(const char *id) {
  int i, sim = 0;
  if (!id || !id[0]) return 0;
  pthread_mutex_lock(&contaTrava);
  for (i = 0; i < nConta && !sim; i++) sim = !strcmp(conta[i], id);
  for (i = 0; i < nAjust && !sim; i++) sim = !strcmp(ajust[i], id);
  pthread_mutex_unlock(&contaTrava);
  return sim;
}

void cwo_conta_trocar(const char *velho, const char *novo) {
  int i;
  if (!velho || !novo || !novo[0]) return;
  pthread_mutex_lock(&contaTrava);
  for (i = 0; i < nConta; i++)
    if (!strcmp(conta[i], velho)) { snprintf(conta[i], sizeof conta[0], "%s", novo); break; }
  pthread_mutex_unlock(&contaTrava);
}

static int contaDaSerie(const char *serie) {   // with contaTrava
  size_t L = serie ? strlen(serie) : 0;
  int i;
  for (i = 0; L && i < nConta; i++)
    if (!strncmp(conta[i], serie, L) && (conta[i][L] == ':' || !conta[i][L])) return i;
  return -1;
}
void cwo_conta_fim_marcar(const char *serie) {
  int i;
  pthread_mutex_lock(&contaTrava);
  if ((i = contaDaSerie(serie)) >= 0) contaFim[i] = 1;
  pthread_mutex_unlock(&contaTrava);
}
int cwo_conta_fim(const char *serie) {
  int i, fim;
  pthread_mutex_lock(&contaTrava);
  i = contaDaSerie(serie);
  fim = i >= 0 && contaFim[i];
  pthread_mutex_unlock(&contaTrava);
  return fim;
}

int cwo_virada_aceita(long long estreiaMs, long long agoraMs) {
  const long long DIA = 24LL * 60LL * 60LL * 1000LL;
  long long hoje;
  if (estreiaMs == CWO_SEM_DATA) return 0;
  if (estreiaMs <= agoraMs) return 1;
  // Premiere day minus today's day, both on the UTC calendar.
  hoje = agoraMs - (agoraMs % DIA);
  return (estreiaMs - hoje) / DIA <= 7;
}
