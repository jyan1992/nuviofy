#include "proximo.h"
#include <stdio.h>
#include <string.h>

// The catalogue's episode list is ONE list covering all seasons, in order,
// which is why "next" is simply the following index, and the end of one season
// falls at the start of the next without any special case.
//
// The web guarantees that order in normalizeEpisodeEntries (homeScreen.js:1571),
// which also THROWS OUT anything in season 0: specials are not counted and are
// never offered as next. Here the list cannot be reordered (it comes const from
// the catalogue), so the order is taken as given and only the discard of
// specials is repeated on every scan.
static int valido(const CatEp *e) {
  return e && e->temporada > 0 && e->episodio > 0;
}

int prox_ancora_absoluta(const CatEp *eps, int n, int temporada, int episodio) {
  int i, pos = 0;
  // Absolute numbering always arrives as season 1: it is the single season of
  // the tracker that has no mapping. Any other season is normal reading.
  if (!eps || n <= 0 || temporada != 1 || episodio <= 0) return -1;
  for (i = 0; i < n; i++) {
    if (!valido(&eps[i])) continue;
    if (++pos == episodio) return i;
  }
  return -1;
}

int prox_ancora(const CatEp *eps, int n, int temporada, int episodio,
                int absolutaSimkl) {
  int i;
  if (!eps || n <= 0) return -1;
  if (temporada >= 0 && episodio > 0)
    for (i = 0; i < n; i++)
      if (eps[i].temporada >= 0 && eps[i].episodio > 0 && eps[i].temporada == temporada &&
          eps[i].episodio == episodio) return i;
  // Only after the pair fails, and only when the caller STATES that the numbering
  // is absolute. Reinterpreting on its own would turn S2E3 of a normal series into
  // the third episode of the whole series.
  if (absolutaSimkl) return prox_ancora_absoluta(eps, n, temporada, episodio);
  return -1;
}

// Days since 1970-01-01 by the civil calendar, without going through mktime:
// mktime interprets in the TV's time zone, and Cinemeta's premiere date is UTC.
// A one-day error near the edge of the 60-day window changes nothing, but the
// LG time zone already came out wrong on a test device, and then the error would
// be hours or a whole day depending on the device: a different result per TV.
static long long diasCivis(int a, int m, int d) {
  long long y = a - (m <= 2), era, aoe, doy, doe;
  era = (y >= 0 ? y : y - 399) / 400;
  aoe = y - era * 400;
  doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  doe = aoe * 365 + aoe / 4 - aoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

long long prox_data_ms(const char *data) {
  static const char *MES[12] = {
    "janeiro", "fevereiro", "mar\xc3\xa7o", "abril", "maio", "junho",
    "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"
  };
  int a = 0, m = 0, d = 0, i;
  char nome[24];
  if (!data || !data[0]) return PROX_SEM_DATA;
  // ISO, for the case where the date passed straight through unformatted.
  if (sscanf(data, "%4d-%2d-%2d", &a, &m, &d) == 3 && data[4] == '-') {
    if (m < 1 || m > 12 || d < 1 || d > 31) return PROX_SEM_DATA;
    return diasCivis(a, m, d) * 86400000LL;
  }
  // Por extenso, como desc_data_extenso escreve: "27 de janeiro de 2023".
  if (sscanf(data, "%d de %23s de %d", &d, nome, &a) != 3) return PROX_SEM_DATA;
  for (i = 0; i < 12; i++) if (!strcmp(nome, MES[i])) m = i + 1;
  // Only the year ("2026", what is left of a short ISO) lands here and comes out
  // as no date: an unknown month does not become a guessed 1 January.
  if (!m || d < 1 || d > 31) return PROX_SEM_DATA;
  return diasCivis(a, m, d) * 86400000LL;
}

long long prox_episodio_data_ms(const CatEp *ep) {
  static const int DIAS[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  const char *iso;
  int a, m, d, limite, i;
  if (!ep) return PROX_SEM_DATA;
  if (!ep->dataIso[0]) return prox_data_ms(ep->data);  // pacote legado
  iso = ep->dataIso;
  // Only the metadata calendar decides the premiere. It does not invent month and
  // day for a bare year, nor normalize an impossible date such as 31 February.
  if (strlen(iso) < 10 || iso[4] != '-' || iso[7] != '-' ||
      (iso[10] && iso[10] != 'T')) return PROX_SEM_DATA;
  for (i = 0; i < 10; i++)
    if (i != 4 && i != 7 && (iso[i] < '0' || iso[i] > '9')) return PROX_SEM_DATA;
  a = (iso[0] - '0') * 1000 + (iso[1] - '0') * 100 +
      (iso[2] - '0') * 10 + iso[3] - '0';
  m = (iso[5] - '0') * 10 + iso[6] - '0';
  d = (iso[8] - '0') * 10 + iso[9] - '0';
  if (a < 1 || m < 1 || m > 12) return PROX_SEM_DATA;
  limite = DIAS[m - 1] + (m == 2 && a % 4 == 0 && (a % 100 != 0 || a % 400 == 0));
  if (d < 1 || d > limite) return PROX_SEM_DATA;
  // As in the legacy rule, the premiere date is the UTC civil day; the optional
  // time of the ISO does not change the existing policy of episodes per day.
  return diasCivis(a, m, d) * 86400000LL;
}

int prox_mostrar_nao_acompanhada(long long semeadoEmMs, long long lancamentoMs,
                                 long long agoraMs) {
  long long dist;
  if (lancamentoMs == PROX_SEM_DATA) return 0;    // parseReleaseEpochMs == null
  if (lancamentoMs <= semeadoEmMs) return 0;      // already existed when it stopped
  dist = lancamentoMs - agoraMs;
  if (dist < 0) dist = -dist;
  return dist <= PROX_JANELA_NOVIDADE_MS;
}

int prox_para_item(const CatItem *ci, const CatEp *eps, int n,
                   long long agoraMs, ProxSugestao *saida) {
  int ancora, i;
  if (!ci || !saida) return 0;
  if (strcmp(ci->tipo, "series")) return 0;
  if (ci->temporada < 0 || ci->episodio <= 0) return 0;
  // Seeded episode still in progress: the card itself already offers the right
  // thing. "Next" only exists after the previous one has finished.
  if (ci->progresso < PROX_CONCLUIDO) return 0;
  // Without an episode list there is nothing to scan. This really happens: the
  // catalogue only receives the episodes when the title is OPENED (app.c:510), and
  // the home does not go fetch them just to decorate a card. That would be a
  // network trip per item of the row, exactly the cost this port spent months
  // bringing down.
  if (!eps || n <= 0) return 0;

  // No "Simkl absolute numbering" signal on native: the item comes from Trakt's
  // /sync/playback, which already delivers season and episode in the addons'
  // numbering. So 0, never reinterpret.
  ancora = prox_ancora(eps, n, ci->temporada, ci->episodio, 0);
  if (ancora < 0) return 0;

  for (i = ancora + 1; i < n; i++) {
    if (!valido(&eps[i]) && !(ci->temporada == 0 && eps[i].temporada == 0 && eps[i].episodio > 0)) continue;
    // A series not being followed is the only case native knows about (see the
    // header): without a readable date, or outside the news window, it does not show.
    if (!prox_mostrar_nao_acompanhada(0, prox_episodio_data_ms(&eps[i]), agoraMs))
      return 0;
    saida->temporada = eps[i].temporada;
    saida->episodio  = eps[i].episodio;
    snprintf(saida->nome, sizeof saida->nome, "%s", eps[i].nome);
    snprintf(saida->data, sizeof saida->data, "%s", eps[i].data);
    return 1;
  }
  // Acabou a lista: a ultima temporada terminou e nao ha proximo.
  return 0;
}

int prox_seguinte(const CatItem *ci, const CatEp *eps, int n, int limiarPct,
                  long long agoraMs, ProxSugestao *saida) {
  int ancora, i;
  if (!ci || !saida) return 0;
  if (strcmp(ci->tipo, "series")) return 0;
  if (ci->temporada < 0 || ci->episodio <= 0) return 0;
  if (ci->progresso < limiarPct) return 0;
  if (!eps || n <= 0) return 0;
  ancora = prox_ancora(eps, n, ci->temporada, ci->episodio, 0);
  if (ancora < 0) return 0;
  for (i = ancora + 1; i < n; i++) {
    long long quando;
    if (!valido(&eps[i]) && !(ci->temporada == 0 && eps[i].temporada == 0 && eps[i].episodio > 0)) continue;
    quando = prox_episodio_data_ms(&eps[i]);
    if (quando != PROX_SEM_DATA && quando > agoraMs) return 0;   // did not air
    saida->temporada = eps[i].temporada;
    saida->episodio  = eps[i].episodio;
    snprintf(saida->nome, sizeof saida->nome, "%s", eps[i].nome);
    snprintf(saida->data, sizeof saida->data, "%s", eps[i].data);
    return 1;
  }
  return 0;
}

int prox_indice_seguinte(const CatEp *eps, int n, int t, int e) {
  int i, melhor = -1;
  if (!eps || n < 1) return -1;
  for (i = 0; i < n; i++) {
    const CatEp *p = &eps[i];
    if (p->episodio < 1 || p->temporada < 0) continue;
    if (p->temporada == 0 && t > 0) continue;          // especial nao e o proximo
    if (p->temporada < t || (p->temporada == t && p->episodio <= e)) continue;
    if (melhor < 0 || p->temporada < eps[melhor].temporada ||
        (p->temporada == eps[melhor].temporada && p->episodio < eps[melhor].episodio))
      melhor = i;
  }
  return melhor;
}

int prox_indice_anterior(const CatEp *eps, int n, int t, int e) {
  int i, melhor = -1;
  if (!eps || n < 1) return -1;
  for (i = 0; i < n; i++) {
    const CatEp *p = &eps[i];
    if (p->episodio < 1 || p->temporada < 0) continue;
    if (p->temporada == 0 && t > 0) continue;
    if (p->temporada > t || (p->temporada == t && p->episodio >= e)) continue;
    if (melhor < 0 || p->temporada > eps[melhor].temporada ||
        (p->temporada == eps[melhor].temporada && p->episodio > eps[melhor].episodio))
      melhor = i;
  }
  return melhor;
}
