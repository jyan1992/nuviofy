#include "arteurl.h"
#include "agenda.h"
#include "dados.h"
#include "perfis.h"
#include "catalogo.h"
#include "progresso.h"
#include "descoberta.h"
#include "idioma.h"
#include "rede.h"
#include "metaprov.h"
#include "js.h"
#include "trakt.h"
#include "vistoep.h"
#include "addons.h"
#include "streams.h"
#include "perfisessao.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>

// ---------------------------------------------------------------------------
// STATE
//
// Two files per profile, for the same reason as fileirasui-p<N>.txt: on a living-room TV
// one person's calendar is not the other's, and the reminders even less so. Profile <= 0
// (nobody has chosen yet) uses the name with no suffix.
//
//   agenda-p<N>.txt     CACHE of what TMDB said. Re-obtainable: losing it only costs one
//                       request. That is why it goes through dados_gravar_leve.
//   lembretes-p<N>.txt  THE OWNER'S INTENT. It cannot be re-obtained from anywhere: it goes
//                       through dados_gravar, the atomic one, like the session.
// ---------------------------------------------------------------------------
#define AG_CACHE_MAX 200

typedef struct {
  char imdb[24];
  char titulo[160];
  char poster[NV_ARTE_URL_MAX];
  int  situacao;
  int  temporada, episodio;
  char nomeEp[120];
  char dataProx[12];
  char dataUlt[12];
  long long visto;        // time(NULL) of the record; 0 = never
  // The five from the same /tv/<id> body. See the note in agenda.h: they came in because the
  // Agenda screen needed more than title and day, and they came for free.
  char sinopse[400];
  char tipoEp[24];
  char rede[64];
  int  duracao;
  int  temporadas;
  // First genre of the series (TMDB genres[0].name or Cinemeta genres[0]). It only shows on the
  // screen when the CATALOG does not have the item: the series that came from progress or from a
  // reminder and which, without this, kept an empty support line. Last field of the TSV line, per
  // the gravarCache rule.
  char genero[48];
  // Landscape art (still of the next episode or backdrop). 17th field.
  char fundo[512];
} AgReg;

static AgReg cache[AG_CACHE_MAX];
static int   nCache;
static int   cacheSujo;

// Reminder: the title, the date that was in effect when the owner asked, and whether the notice for
// that date has already been given. The date travels with it on purpose: when TMDB postpones the
// episode, the reminder stays valid and "avisado" is reset because the date changed. Without it, a
// postponement would notify on the old day and never again.
//
// `desde` (4th field, added with the release history of the modal) is the DAY the owner turned the
// reminder on: the start of the "released since the reminder" window. It is not `data`: that one
// follows the postponements and no longer says when the request was made. Old file, without the
// field: the history uses `data` in its place, which is the first episode the reminder could have
// announced.
typedef struct {
  char imdb[24], data[12]; int avisado; char desde[12];
  int filme, disponivel;
  long long ultima;
  char titulo[160], poster[NV_ARTE_URL_MAX];
} AgLembrete;
#define AG_LEMB_MAX 120
static AgLembrete lembretes[AG_LEMB_MAX];
static int nLembretes;
static unsigned filmesRevisao;

static AgItem lista[AG_MAX];
static int    nLista;

static int perfilCarregado = -1;
static char hojeForcado[12];
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static int fioVivo;

// ---------------------------------------------------------------------------
// datas
// ---------------------------------------------------------------------------
static int ehIso(const char *s) {
  int i;
  if (!s || strlen(s) < 10) return 0;
  for (i = 0; i < 10; i++) {
    if (i == 4 || i == 7) { if (s[i] != '-') return 0; }
    else if (s[i] < '0' || s[i] > '9') return 0;
  }
  return 1;
}

// Days since 1970-01-01 by the civil formula (Howard Hinnant). It does NOT use mktime on purpose:
// mktime interprets the date in the DEVICE's time zone, and on a TV the time zone is often wrong:
// "estreia hoje" (premieres today) would turn into "estreia amanha" (premieres tomorrow) because of a
// badly set -03:00. Here the arithmetic is purely calendar-based, which is what an air date is.
static long diasCivis(int a, int m, int d) {
  long y = a;
  long era, yoe, doy, doe;
  y -= m <= 2;
  era = (y >= 0 ? y : y - 399) / 400;
  yoe = y - era * 400;                                    // [0, 399]
  doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;   // [0, 365]
  doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;            // [0, 146096]
  return era * 146097 + doe - 719468;
}

static long diasDeIso(const char *s) {
  int a, m, d;
  if (!ehIso(s)) return 0;
  a = (s[0]-'0')*1000 + (s[1]-'0')*100 + (s[2]-'0')*10 + (s[3]-'0');
  m = (s[5]-'0')*10 + (s[6]-'0');
  d = (s[8]-'0')*10 + (s[9]-'0');
  if (m < 1 || m > 12 || d < 1 || d > 31) return 0;
  return diasCivis(a, m, d);
}

void agenda_definir_hoje(const char *iso) {
  if (iso && ehIso(iso)) snprintf(hojeForcado, sizeof hojeForcado, "%.10s", iso);
  else hojeForcado[0] = 0;
}

const char *agenda_hoje(void) {
  static char hoje[12];
  static time_t ultimo;
  time_t agora;
  struct tm tmv;
  if (hojeForcado[0]) return hojeForcado;
  agora = time(NULL);
  // ONE CONVERSION PER SECOND. The Agenda screen calls agenda_dias/agenda_quando dozens of times per
  // frame and each one went through localtime_r, which on the TV's libc consults the time zone on every
  // call; the day does not change within the same second.
  if (agora == ultimo && hoje[0]) return hoje;
  ultimo = agora;
  // localtime is the right one HERE and only here: "hoje" (today) for whoever is watching the TV is the
  // day on its clock. The comparison between two dates is already calendar-based (diasDeIso).
  if (!localtime_r(&agora, &tmv)) { hoje[0] = 0; return hoje; }
  snprintf(hoje, sizeof hoje, "%04d-%02d-%02d",
           tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
  return hoje;
}

int agenda_dias(const char *iso) {
  long a, b;
  if (!ehIso(iso)) return AG_SEM_DATA;
  a = diasDeIso(iso);
  b = diasDeIso(agenda_hoje());
  if (!a || !b) return AG_SEM_DATA;
  return (int)(a - b);
}

void agenda_quando(const char *iso, char *dst, size_t tam) {
  int d;
  if (!dst || !tam) return;
  dst[0] = 0;
  d = agenda_dias(iso);
  if (d == AG_SEM_DATA) return;
  // Near = a word; far = the date written out. The cut-off at 7 days is the same as the episode panel of
  // the web: within the week the weekday does not help on a TV (nobody checks the calendar), the COUNT does.
  if (d == 0)      snprintf(dst, tam, "%s", i18n("hoje"));
  else if (d == 1) snprintf(dst, tam, "%s", i18n("amanhã"));
  else if (d > 1 && d <= 7) snprintf(dst, tam, i18n("em %d dias"), d);
  else if (d == -1) snprintf(dst, tam, "%s", i18n("ontem"));
  // Date written out: the SAME function as the rest of the app (descoberta.c), which already translates
  // the month and the order of the words. There is no second date formatter here on purpose: two of them
  // drift apart, and they drift apart silently.
  else desc_data_extenso(iso, dst, tam);
}

// ---------------------------------------------------------------------------
// the pieces of the calendar
//
// The timeline draws the day as a large numeral, the month as a section header and the weekday as a
// support line. These are three cuts of the SAME date, and they stay here for the reason agenda_quando
// already records: a second date formatter drifts apart, and it drifts apart silently.
// ---------------------------------------------------------------------------
int agenda_dia(const char *iso) {
  if (!ehIso(iso)) return 0;
  return (iso[8] - '0') * 10 + (iso[9] - '0');
}
int agenda_mes(const char *iso) {
  if (!ehIso(iso)) return 0;
  return (iso[5] - '0') * 10 + (iso[6] - '0');
}
int agenda_ano(const char *iso) {
  if (!ehIso(iso)) return 0;
  return (iso[0]-'0')*1000 + (iso[1]-'0')*100 + (iso[2]-'0')*10 + (iso[3]-'0');
}

int agenda_semana(const char *iso) {
  long d;
  if (!ehIso(iso)) return -1;
  d = diasDeIso(iso);
  if (!d) return -1;
  // 1970-01-01 was a THURSDAY (4, counting Sunday = 0). C's negative remainder requires the "+ 7" before
  // the second modulo: without it a date before 1970 would return a negative index and read outside the
  // table of names.
  return (int)(((d % 7) + 4 + 7) % 7);
}

const char *agenda_mes_nome(int mes) {
  // THE SAME as desc_data_extenso, byte for byte: the translation table already has these keys, and a second
  // list here would be the one that falls behind.
  static const char *MES[12] = {
    "janeiro", "fevereiro", "mar\xc3\xa7o", "abril", "maio", "junho",
    "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"
  };
  if (mes < 1 || mes > 12) return "";
  return MES[mes - 1];
}

const char *agenda_semana_nome(int dia) {
  // ABBREVIATED on purpose: the full name does not fit under the day numeral and, on the timeline, the weekday
  // is a support line: whoever looks for "when" has already read "em 3 dias" (in 3 days) next to it.
  // The "\xc3\xa1" of "s\xc3\xa1b" closes in its OWN string: in C the hexadecimal escape is greedy and
  // "\xc3\xa1b" would be read as ONE character 0xA1B, not as "\xc3\xa1" followed by 'b'.
  static const char *SEM[7] = { "dom", "seg", "ter", "qua", "qui", "sex", ("s\xc3\xa1" "b") };
  if (dia < 0 || dia > 6) return "";
  return SEM[dia];
}

void agenda_falta(const char *iso, char *dst, size_t tam) {
  int d;
  if (!dst || !tam) return;
  dst[0] = 0;
  d = agenda_dias(iso);
  if (d == AG_SEM_DATA || d < 0) return;
  if (d == 0)      { snprintf(dst, tam, "%s", i18n("hoje")); return; }
  if (d == 1)      { snprintf(dst, tam, "%s", i18n("amanh\xc3\xa3")); return; }
  if (d <= 7)      { snprintf(dst, tam, i18n("em %d dias"), d); return; }
  // ROUNDS DOWN, and the exact date is drawn beside the numeral: what this phrase does is give the SCALE of
  // the wait from afar ("semanas" (weeks) against "meses" (months)), not replace the day. Rounding to the
  // nearest would make "em 2 meses" (in 2 months) appear over a numeral of 45 days, which reads as an error.
  if (d < 56)      { snprintf(dst, tam, i18n("em %d semanas"), d / 7); return; }
  { int m = d / 30;
    if (m < 2) m = 2;
    snprintf(dst, tam, i18n("em %d meses"), m); }
}

int agenda_marco(const AgItem *it, char *dst, size_t tam) {
  if (!dst || !tam) return 0;
  dst[0] = 0;
  if (!it || !it->tipoEp[0]) return 0;
  // TMDB's `episode_type` has four values and three of them are milestones. It is NOT inferred from the episode
  // number: a season with 8, 10 or 23 episodes has no predictable "last one", and a series that changes size
  // between seasons would make the inference lie precisely in the season the owner is in.
  if (!strcmp(it->tipoEp, "premiere"))
    snprintf(dst, tam, "%s", i18n("Estreia da temporada"));
  else if (!strcmp(it->tipoEp, "finale"))
    snprintf(dst, tam, "%s", i18n("Final da temporada"));
  else if (!strcmp(it->tipoEp, "mid_season"))
    snprintf(dst, tam, "%s", i18n("Volta da meia temporada"));
  else return 0;
  return 1;
}

void agenda_apoio(const AgItem *it, char *dst, size_t tam) {
  size_t u = 0;
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!it) return;
  // " \xc2\xb7 " is the middle dot that the rest of the app uses as the meta separator. The first piece goes in
  // without it: always joining and then trimming the start already left an orphan separator on the left of
  // another screen in this repository.
  if (it->rede[0])
    u += (size_t)snprintf(dst + u, tam - u, "%s", it->rede);
  if (it->duracao > 0 && u + 1 < tam)
    u += (size_t)snprintf(dst + u, tam - u, "%s", u ? " \xc2\xb7 " : "");
  if (it->duracao > 0 && u < tam)
    u += (size_t)snprintf(dst + u, tam - u, i18n("%d min"), it->duracao);
  // THE SEASON COUNT LEFT (mockup, screen 8): the card's meta is "rede · duracao" (network · runtime). The field
  // stays in the record and on disk.
}

// ---------------------------------------------------------------------------
// situacao
// ---------------------------------------------------------------------------
static int prefixoIgual(const char *s, const char *p) {
  size_t i;
  for (i = 0; p[i]; i++) {
    char a = s[i], b = p[i];
    if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
    if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
    if (a != b) return 0;
  }
  return 1;
}

AgSituacao agenda_situacao_de(const char *cru) {
  if (!cru || !cru[0]) return AG_DESCONHECIDA;
  // The two spellings: TMDB writes "Returning Series" and "Canceled"; Trakt writes everything in lowercase and
  // uses "canceled" too. "Cancelled" with two l's appears in old TMDB bodies: both are accepted.
  if (prefixoIgual(cru, "returning")) return AG_VOLTANDO;
  if (prefixoIgual(cru, "continuing")) return AG_VOLTANDO;   // grafia do Trakt
  if (prefixoIgual(cru, "cancel"))    return AG_CANCELADA;
  if (prefixoIgual(cru, "ended"))     return AG_ENCERRADA;
  if (prefixoIgual(cru, "in produc")) return AG_PRODUCAO;
  if (prefixoIgual(cru, "planned"))   return AG_PRODUCAO;
  if (prefixoIgual(cru, "upcoming"))  return AG_PRODUCAO;
  if (prefixoIgual(cru, "pilot"))     return AG_PRODUCAO;
  return AG_DESCONHECIDA;
}

// ---------------------------------------------------------------------------
// arquivos
// ---------------------------------------------------------------------------
static const char *arquivo(const char *base) {
  static char nome[64];
  int p = perfis_ativo();
  if (p <= 0) { snprintf(nome, sizeof nome, "%s.txt", base); return nome; }
  snprintf(nome, sizeof nome, "%s-p%d.txt", base, p);
  return nome;
}

// TSV field: tab and line break become a space. A title with a tab inside would split the line in two and the
// next file would read garbage.
static void limpo(char *dst, size_t tam, const char *s) {
  size_t i = 0;
  if (!tam) return;
  if (!s) { dst[0] = 0; return; }
  for (; s[i] && i + 1 < tam; i++)
    dst[i] = (s[i] == '\t' || s[i] == '\n' || s[i] == '\r') ? ' ' : s[i];
  dst[i] = 0;
}

// Next field of the line, up to the tab. Returns the pointer to after the separator, or NULL at the end of the line.
static const char *campo(const char *p, char *dst, size_t tam) {
  size_t i = 0;
  if (!tam) return NULL;
  if (!p) { dst[0] = 0; return NULL; }
  while (p[i] && p[i] != '\t' && p[i] != '\n') i++;
  { size_t n = i < tam - 1 ? i : tam - 1;
    memcpy(dst, p, n); dst[n] = 0; }
  if (p[i] == '\t') return p + i + 1;
  return NULL;
}

// THE NEW FIELDS GO AT THE END OF THE LINE, and that is not tidiness: `campo()` returns NULL when the line ends and
// the following readers get "" with no error. An agenda-p<N>.txt written by the previous version is still read:
// it loses the synopsis and gets it back on the next pass of the thread. Inserting in the MIDDLE would shift all the
// following fields silently, and the symptom would be a date in place of the episode name.
#define AG_LINHA_BYTES (2200 + NV_ARTE_URL_MAX - 512)

static void gravarCache(void) {
  char *txt;
  size_t cap = (size_t)nCache * AG_LINHA_BYTES + 64, usado = 0;
  int i;
  if (!cacheSujo) return;
  txt = malloc(cap);
  if (!txt) return;
  txt[0] = 0;
  for (i = 0; i < nCache; i++) {
    char t[160], po[NV_ARTE_URL_MAX], ne[120], si[400], re[64], ge[48], fu[512];
    limpo(t, sizeof t, cache[i].titulo);
    limpo(po, sizeof po, cache[i].poster);
    limpo(ne, sizeof ne, cache[i].nomeEp);
    limpo(si, sizeof si, cache[i].sinopse);
    limpo(re, sizeof re, cache[i].rede);
    limpo(ge, sizeof ge, cache[i].genero);
    limpo(fu, sizeof fu, cache[i].fundo);
    usado += (size_t)snprintf(txt + usado, cap - usado,
                              "%s\t%s\t%s\t%d\t%d\t%d\t%s\t%s\t%s\t%lld"
                              "\t%s\t%s\t%s\t%d\t%d\t%s\t%s\n",
                              cache[i].imdb, t, po, cache[i].situacao,
                              cache[i].temporada, cache[i].episodio, ne,
                              cache[i].dataProx, cache[i].dataUlt,
                              cache[i].visto,
                              si, cache[i].tipoEp, re,
                              cache[i].duracao, cache[i].temporadas, ge, fu);
    if (usado + AG_LINHA_BYTES >= cap) break;
  }
  dados_gravar_leve(arquivo("agenda"), txt);
  free(txt);
  cacheSujo = 0;
}

static void lerCache(void) {
  char *s = dados_ler(arquivo("agenda"));
  const char *p;
  nCache = 0;
  if (!s) return;
  p = s;
  while (*p && nCache < AG_CACHE_MAX) {
    AgReg r;
    char n[24];
    const char *q = p;
    memset(&r, 0, sizeof r);
    q = campo(q, r.imdb, sizeof r.imdb);
    q = campo(q, r.titulo, sizeof r.titulo);
    q = campo(q, r.poster, sizeof r.poster);
    q = campo(q, n, sizeof n); r.situacao = atoi(n);
    q = campo(q, n, sizeof n); r.temporada = atoi(n);
    q = campo(q, n, sizeof n); r.episodio = atoi(n);
    q = campo(q, r.nomeEp, sizeof r.nomeEp);
    q = campo(q, r.dataProx, sizeof r.dataProx);
    q = campo(q, r.dataUlt, sizeof r.dataUlt);
    q = campo(q, n, sizeof n); r.visto = atoll(n);
    q = campo(q, r.sinopse, sizeof r.sinopse);
    q = campo(q, r.tipoEp, sizeof r.tipoEp);
    q = campo(q, r.rede, sizeof r.rede);
    q = campo(q, n, sizeof n); r.duracao = atoi(n);
    q = campo(q, n, sizeof n); r.temporadas = atoi(n);
    q = campo(q, r.genero, sizeof r.genero);
    q = campo(q, r.fundo, sizeof r.fundo);
    (void)q;
    if (r.imdb[0]) cache[nCache++] = r;
    while (*p && *p != '\n') p++;
    if (*p == '\n') p++;
  }
  free(s);
}

static void gravarLembretes(void) {
  size_t cap = AG_LEMB_MAX * (NV_ARTE_URL_MAX + 256u), usado = 0;
  char *txt = malloc(cap);
  if (!txt) return;
  int i;
  txt[0] = 0;
  for (i = 0; i < nLembretes; i++)
    usado += (size_t)snprintf(txt + usado, cap - usado, "%s\t%s\t%d\t%s\t%d\t%d\t%lld\t%s\t%s\n",
                              lembretes[i].imdb, lembretes[i].data,
                              lembretes[i].avisado, lembretes[i].desde,
                              lembretes[i].filme, lembretes[i].disponivel, lembretes[i].ultima,
                              lembretes[i].titulo, lembretes[i].poster);
  dados_gravar(arquivo("lembretes"), txt);
  free(txt);
}

static void lerLembretes(void) {
  char *s = dados_ler(arquivo("lembretes"));
  const char *p;
  nLembretes = 0;
  if (!s) return;
  p = s;
  while (*p && nLembretes < AG_LEMB_MAX) {
    AgLembrete l;
    char n[16];
    const char *q = p;
    memset(&l, 0, sizeof l);
    q = campo(q, l.imdb, sizeof l.imdb);
    q = campo(q, l.data, sizeof l.data);
    if (q) { q = campo(q, n, sizeof n); l.avisado = atoi(n); }
    if (q) q = campo(q, l.desde, sizeof l.desde);
    if (q) { q = campo(q, n, sizeof n); l.filme = atoi(n) == 1; }
    if (q) { q = campo(q, n, sizeof n); l.disponivel = atoi(n) == 1; }
    if (q) { q = campo(q, n, sizeof n); l.ultima = atoll(n); }
    if (q) q = campo(q, l.titulo, sizeof l.titulo);
    if (q) campo(q, l.poster, sizeof l.poster);
    if (!ehIso(l.desde)) l.desde[0] = 0;
    if (l.imdb[0]) lembretes[nLembretes++] = l;
    while (*p && *p != '\n') p++;
    if (*p == '\n') p++;
  }
  free(s);
}

void agenda_iniciar(void) {
  int p = perfis_ativo();
  if (p == perfilCarregado) return;
  pthread_mutex_lock(&trava);
  cacheSujo = 0;
  perfilCarregado = p;
  lerCache();
  lerLembretes();
  pthread_mutex_unlock(&trava);
  nLista = 0;
}

void agenda_esquecer(void) {
  int p;
  pthread_mutex_lock(&trava);
  nCache = 0; nLembretes = 0; nLista = 0; cacheSujo = 0;
  dados_apagar("agenda.txt");
  dados_apagar("lembretes.txt");
  for (p = 1; p <= 8; p++) {
    char nome[48];
    snprintf(nome, sizeof nome, "agenda-p%d.txt", p);    dados_apagar(nome);
    snprintf(nome, sizeof nome, "lembretes-p%d.txt", p); dados_apagar(nome);
  }
  perfilCarregado = -1;
  pthread_mutex_unlock(&trava);
}

// ---------------------------------------------------------------------------
// registro
// ---------------------------------------------------------------------------
static AgReg *acharTrancado(const char *imdb) {
  int i;
  if (!imdb || !imdb[0]) return NULL;
  for (i = 0; i < nCache; i++)
    if (!strcmp(cache[i].imdb, imdb)) return &cache[i];
  return NULL;
}

// The id the app uses for an episode is composed ("tt123:4:9"). The Agenda record is for the SERIES: it cuts at the
// first ':'.
static void serieDe(char *dst, size_t tam, const char *imdb) {
  size_t i = 0;
  if (!tam) return;
  if (!imdb) { dst[0] = 0; return; }
  while (imdb[i] && imdb[i] != ':' && i + 1 < tam) { dst[i] = imdb[i]; i++; }
  dst[i] = 0;
}

void agenda_registrar(const char *imdb, const char *titulo, const char *poster,
                      const char *statusCru, int temporada, int episodio,
                      const char *nomeEp, const char *dataProx,
                      const char *dataUlt) {
  char id[24];
  AgReg *r;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&trava);
  r = acharTrancado(id);
  if (!r) {
    if (nCache >= AG_CACHE_MAX) {
      // Cap reached: discards the OLDEST record, which is the one that costs least to re-obtain. Without this rule the
      // cache froze at the first full state and new series never got in.
      int i, pior = 0;
      for (i = 1; i < nCache; i++)
        if (cache[i].visto < cache[pior].visto) pior = i;
      r = &cache[pior];
      memset(r, 0, sizeof *r);
    } else {
      r = &cache[nCache++];
      memset(r, 0, sizeof *r);
    }
    snprintf(r->imdb, sizeof r->imdb, "%s", id);
  }
  // An empty field does NOT erase what was already there: the detail parse can arrive without a poster (the series came
  // from Trakt) and the calendar would lose the art it already had.
  if (titulo && titulo[0]) snprintf(r->titulo, sizeof r->titulo, "%s", titulo);
  if (poster && poster[0]) snprintf(r->poster, sizeof r->poster, "%s", poster);
  if (statusCru && statusCru[0]) r->situacao = (int)agenda_situacao_de(statusCru);
  // The next-episode block comes whole or not at all: when TMDB returns next_episode_to_air = null the series HAS STOPPED
  // having a next one (it aired, or it ended), and keeping the old date is exactly the lie this module exists not to tell.
  if (dataProx && ehIso(dataProx)) {
    snprintf(r->dataProx, sizeof r->dataProx, "%.10s", dataProx);
    r->temporada = temporada; r->episodio = episodio;
    if (nomeEp) snprintf(r->nomeEp, sizeof r->nomeEp, "%s", nomeEp);
  } else if (statusCru && statusCru[0]) {
    r->dataProx[0] = 0; r->nomeEp[0] = 0;
    r->temporada = 0; r->episodio = 0;
  }
  if (dataUlt && ehIso(dataUlt)) snprintf(r->dataUlt, sizeof r->dataUlt, "%.10s", dataUlt);
  r->visto = (long long)time(NULL);
  cacheSujo = 1;
  { // Postponement: if the reminder's date changed, the notice for that day no longer counts
    // and is due again.
    int i;
    for (i = 0; i < nLembretes; i++)
      if (!lembretes[i].filme && !strcmp(lembretes[i].imdb, id) &&
          strcmp(lembretes[i].data, r->dataProx)) {
        snprintf(lembretes[i].data, sizeof lembretes[i].data, "%s", r->dataProx);
        lembretes[i].avisado = 0;
      }
  }
  gravarCache();
  pthread_mutex_unlock(&trava);
}

void agenda_registrar_extra(const char *imdb, const char *sinopse,
                            const char *tipoEp, const char *rede,
                            const char *genero, int duracao, int temporadas) {
  char id[24];
  AgReg *r;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&trava);
  r = acharTrancado(id);
  // WITHOUT CREATING A RECORD. These fields are support: if agenda_registrar has not yet passed through here, there is no
  // date and no status, and an agenda line with network and runtime but no day is nothing the screen knows how to draw.
  if (!r) { pthread_mutex_unlock(&trava); return; }
  if (sinopse && sinopse[0]) snprintf(r->sinopse, sizeof r->sinopse, "%s", sinopse);
  if (tipoEp && tipoEp[0])   snprintf(r->tipoEp, sizeof r->tipoEp, "%s", tipoEp);
  if (rede && rede[0])       snprintf(r->rede, sizeof r->rede, "%s", rede);
  if (genero && genero[0])   snprintf(r->genero, sizeof r->genero, "%s", genero);
  if (duracao > 0)    r->duracao = duracao;
  if (temporadas > 0) r->temporadas = temporadas;
  cacheSujo = 1;
  gravarCache();
  pthread_mutex_unlock(&trava);
}

void agenda_registrar_fundo(const char *imdb, const char *url) {
  char id[24];
  AgReg *r;
  if (!url || !url[0]) return;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&trava);
  r = acharTrancado(id);
  if (r && strcmp(r->fundo, url)) {
    snprintf(r->fundo, sizeof r->fundo, "%s", url);
    cacheSujo = 1;
    gravarCache();
  }
  pthread_mutex_unlock(&trava);
}

const AgItem *agenda_registro(const char *imdb) {
  static AgItem it;
  char id[24];
  AgReg *r;
  serieDe(id, sizeof id, imdb);
  pthread_mutex_lock(&trava);
  r = acharTrancado(id);
  if (!r) { pthread_mutex_unlock(&trava); return NULL; }
  memset(&it, 0, sizeof it);
  snprintf(it.imdb, sizeof it.imdb, "%s", r->imdb);
  snprintf(it.titulo, sizeof it.titulo, "%s", r->titulo);
  snprintf(it.poster, sizeof it.poster, "%s", r->poster);
  it.situacao = r->situacao;
  it.temporada = r->temporada; it.episodio = r->episodio;
  snprintf(it.nomeEp, sizeof it.nomeEp, "%s", r->nomeEp);
  snprintf(it.dataProx, sizeof it.dataProx, "%s", r->dataProx);
  snprintf(it.dataUlt, sizeof it.dataUlt, "%s", r->dataUlt);
  snprintf(it.sinopse, sizeof it.sinopse, "%s", r->sinopse);
  snprintf(it.tipoEp, sizeof it.tipoEp, "%s", r->tipoEp);
  snprintf(it.rede, sizeof it.rede, "%s", r->rede);
  snprintf(it.genero, sizeof it.genero, "%s", r->genero);
  snprintf(it.fundo, sizeof it.fundo, "%s", r->fundo);
  it.duracao = r->duracao; it.temporadas = r->temporadas;
  pthread_mutex_unlock(&trava);
  it.lembrete = agenda_lembrete(id);
  return &it;
}

// ---------------------------------------------------------------------------
// phrase for the title page
// ---------------------------------------------------------------------------
int agenda_frase(const char *imdb, char *dst, size_t tam) {
  const AgItem *r;
  char quando[64];
  if (!dst || !tam) return 0;
  dst[0] = 0;
  r = agenda_registro(imdb);
  if (!r) return 0;

  if (r->dataProx[0]) {
    int d = agenda_dias(r->dataProx);
    agenda_quando(r->dataProx, quando, sizeof quando);
    if (d == AG_SEM_DATA || !quando[0]) return 0;
    if (r->temporada > 0 && r->episodio > 0) {
      // The T/E is translated too: in English the abbreviation is S/E. Same rule as the "Retomar T2E3" label of the primary
      // button (detail.c).
      if (d < 0) snprintf(dst, tam, i18n("T%dE%d foi ao ar em %s"),
                          r->temporada, r->episodio, quando);
      else snprintf(dst, tam, i18n("Próximo episódio T%dE%d · %s"),
                    r->temporada, r->episodio, quando);
    } else {
      snprintf(dst, tam, i18n("Próximo episódio · %s"), quando);
    }
    return 1;
  }

  // No date. There is only something to say when the STATUS is known, and then the phrase is about the series having
  // ended, never an invented date.
  switch (r->situacao) {
    case AG_ENCERRADA:
      if (r->dataUlt[0]) {
        agenda_quando(r->dataUlt, quando, sizeof quando);
        snprintf(dst, tam, i18n("Série encerrada · último episódio em %s"), quando);
      } else snprintf(dst, tam, "%s", i18n("Série encerrada"));
      return 1;
    case AG_CANCELADA:
      if (r->dataUlt[0]) {
        agenda_quando(r->dataUlt, quando, sizeof quando);
        snprintf(dst, tam, i18n("Série cancelada · último episódio em %s"), quando);
      } else snprintf(dst, tam, "%s", i18n("Série cancelada"));
      return 1;
    case AG_VOLTANDO:
      snprintf(dst, tam, "%s", i18n("Sem data anunciada para o próximo episódio"));
      return 1;
    case AG_PRODUCAO:
      snprintf(dst, tam, "%s", i18n("Em produção · sem data anunciada"));
      return 1;
    default:
      return 0;
  }
}

// ---------------------------------------------------------------------------
// lembretes
// ---------------------------------------------------------------------------
int agenda_lembrete(const char *imdb) {
  char id[24];
  int i, tem = 0;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < nLembretes; i++)
    if (!strcmp(lembretes[i].imdb, lembretes[i].filme ? imdb : id)) { tem = 1; break; }
  pthread_mutex_unlock(&trava);
  return tem;
}

int agenda_filme_elegivel(const char *lancamento, const char *digital, int fontes) {
  // Casa (2026-12-13): no date at all is not "not out yet". Without a TMDB key no film has dates, and
  // the bell showed up on every one of them, even with 176 sources found. Without dates only an
  // empty search counts.
  return fontes == 0 ||
    (ehIso(lancamento) && strncmp(lancamento, agenda_hoje(), 10) > 0) ||
    (ehIso(digital) && strncmp(digital, agenda_hoje(), 10) > 0);
}

int agenda_filme_alternar(const char *imdb, const char *titulo, const char *poster) {
  int novo = 0;
  if (!imdb || !*imdb || strlen(imdb) >= sizeof lembretes[0].imdb) return 0;
  agenda_iniciar();
  pthread_mutex_lock(&trava);
  for (int i = 0; i < nLembretes; i++) if (!strcmp(lembretes[i].imdb, imdb)) {
    lembretes[i] = lembretes[--nLembretes]; filmesRevisao++;
    gravarLembretes(); pthread_mutex_unlock(&trava); return 0;
  }
  filmesRevisao++;
  if (nLembretes < AG_LEMB_MAX) {
    AgLembrete *l = &lembretes[nLembretes++];
    memset(l, 0, sizeof *l); l->filme = 1;
    snprintf(l->imdb, sizeof l->imdb, "%s", imdb);
    limpo(l->titulo, sizeof l->titulo, titulo);
    limpo(l->poster, sizeof l->poster, poster);
    novo = 1; gravarLembretes();
  }
  pthread_mutex_unlock(&trava);
  return novo;
}

int agenda_filme_devido(AgItem *saida) {
  int achou = 0;
  pthread_mutex_lock(&trava);
  for (int i = 0; i < nLembretes; i++) {
    AgLembrete *l = &lembretes[i];
    if (!l->filme || !l->disponivel) continue;
    memset(saida, 0, sizeof *saida);
    snprintf(saida->imdb, sizeof saida->imdb, "%s", l->imdb);
    snprintf(saida->titulo, sizeof saida->titulo, "%s", l->titulo);
    snprintf(saida->poster, sizeof saida->poster, "%s", l->poster);
    achou = 1; break;
  }
  pthread_mutex_unlock(&trava);
  return achou;
}

void agenda_filme_aberto(const char *imdb) {
  pthread_mutex_lock(&trava);
  for (int i = 0; i < nLembretes; i++)
    if (lembretes[i].filme && lembretes[i].disponivel && !strcmp(lembretes[i].imdb, imdb)) {
      lembretes[i] = lembretes[--nLembretes]; gravarLembretes(); break;
    }
  pthread_mutex_unlock(&trava);
}

static int filmeVenceu(const AgLembrete *l, long long agora) {
  return l->filme && !l->disponivel && (!l->ultima || agora - l->ultima >= 6 * 60 * 60);
}
static int filmeResultado(AgLembrete *l, int fontes) {
  if (!l->filme || l->disponivel || fontes <= 0) return 0;
  l->disponivel = 1; return 1;
}

typedef struct {
  AddonsConsulta *consulta;
  uint64_t sessao;
  unsigned revisao;
  long long agora;
  Uint32 inicio;
  char ids[AG_LEMB_MAX][24];
  int n, resultado[AG_LEMB_MAX];
  atomic_int pronto;
} AgFilmesBusca;
static AgFilmesBusca filmesBusca;
static pthread_t filmesFio;
static int filmesVivo;

static int filmesCancelados(void *u) {
  AgFilmesBusca *b = u;
  return !nv_perfil_sessao_atual(b->sessao) || SDL_GetTicks() - b->inicio >= 60000u;
}
static void *filmesBuscar(void *u) {
  AgFilmesBusca *b = u;
  // Every request has its own deadline; remaining alerts continue serially.
  for (int i = 0; i < b->n && !filmesCancelados(b); i++)
    b->resultado[i] = stream_filme_consultar(b->consulta, b->ids[i], filmesCancelados, b);
  atomic_store(&b->pronto, 1);
  return NULL;
}
void agenda_filmes_atualizar(void) {
  AgFilmesBusca *b = &filmesBusca;
  if (filmesVivo) {
    if (!atomic_load(&b->pronto)) return;
    pthread_join(filmesFio, NULL); filmesVivo = 0;
    if (nv_perfil_sessao_atual(b->sessao) && b->revisao == filmesRevisao && addons_consulta_atual(b->consulta)) {
      pthread_mutex_lock(&trava);
      for (int i = 0; i < b->n; i++) for (int k = 0; k < nLembretes; k++)
        if (b->resultado[i] != -2 && !strcmp(b->ids[i], lembretes[k].imdb)) {
          lembretes[k].ultima = b->agora;
          filmeResultado(&lembretes[k], b->resultado[i]);
        }
      gravarLembretes(); pthread_mutex_unlock(&trava);
    }
    addons_consulta_liberar(b->consulta); b->consulta = NULL;
  }
  agenda_iniciar();
  if (!addons_n() || addons_ocupado()) return;
  long long agora = (long long)time(NULL);
  b->n = 0;
  pthread_mutex_lock(&trava);
  for (int i = 0; i < nLembretes; i++) if (filmeVenceu(&lembretes[i], agora))
    snprintf(b->ids[b->n++], sizeof b->ids[0], "%s", lembretes[i].imdb);
  pthread_mutex_unlock(&trava);
  if (!b->n || !(b->consulta = addons_consulta_capturar())) return;
  b->sessao = nv_perfil_sessao_ler(); b->inicio = SDL_GetTicks();
  b->revisao = filmesRevisao; b->agora = agora;
  for (int i = 0; i < b->n; i++) b->resultado[i] = -2;
  atomic_store(&b->pronto, 0);
  if (pthread_create(&filmesFio, NULL, filmesBuscar, b)) {
    addons_consulta_liberar(b->consulta); b->consulta = NULL; return;
  }
  filmesVivo = 1;
}

int agenda_pode_lembrar(const char *imdb) {
  const AgItem *r = agenda_registro(imdb);
  int d;
  if (!r || !r->dataProx[0]) return 0;
  d = agenda_dias(r->dataProx);
  return d != AG_SEM_DATA && d >= 0;
}

int agenda_alternar_lembrete(const char *imdb) {
  char id[24];
  int i, achou = -1, novo = 0;
  const AgItem *r;
  char hoje[12];
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return 0;
  r = agenda_registro(imdb);
  // Outside the lock: agenda_hoje() rewrites a buffer of its own on the main thread.
  snprintf(hoje, sizeof hoje, "%s", agenda_hoje());
  pthread_mutex_lock(&trava);
  for (i = 0; i < nLembretes; i++)
    if (!strcmp(lembretes[i].imdb, id)) { achou = i; break; }
  if (achou >= 0) {
    lembretes[achou] = lembretes[--nLembretes];
    novo = 0;
  } else if (r && r->dataProx[0] && nLembretes < AG_LEMB_MAX) {
    AgLembrete *l = &lembretes[nLembretes++];
    memset(l, 0, sizeof *l);
    snprintf(l->imdb, sizeof l->imdb, "%s", id);
    snprintf(l->data, sizeof l->data, "%s", r->dataProx);
    snprintf(l->desde, sizeof l->desde, "%s", hoje);
    novo = 1;
  }
  gravarLembretes();
  pthread_mutex_unlock(&trava);
  return novo;
}

void agenda_marcar_avisado(const char *imdb) {
  char id[24];
  int i;
  serieDe(id, sizeof id, imdb);
  pthread_mutex_lock(&trava);
  for (i = 0; i < nLembretes; i++)
    if (!strcmp(lembretes[i].imdb, lembretes[i].filme ? imdb : id)) {
      if (lembretes[i].filme) lembretes[i] = lembretes[--nLembretes];
      else lembretes[i].avisado = 1;
      break;
    }
  gravarLembretes();
  pthread_mutex_unlock(&trava);
}

int agenda_lembretes_pendentes(void) {
  int i, q = 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < nLembretes; i++) if (!lembretes[i].filme && !lembretes[i].avisado) q++;
  pthread_mutex_unlock(&trava);
  return q;
}

int agenda_devidos(const AgItem **saida, int max) {
  int i, n = 0;
  for (i = 0; i < nLista && n < max; i++) {
    int d;
    if (!lista[i].lembrete || !lista[i].dataProx[0]) continue;
    { int j, avisado = 0;
      pthread_mutex_lock(&trava);
      for (j = 0; j < nLembretes; j++)
        if (!strcmp(lembretes[j].imdb, lista[i].imdb)) { avisado = lembretes[j].avisado; break; }
      pthread_mutex_unlock(&trava);
      if (avisado) continue; }
    d = agenda_dias(lista[i].dataProx);
    if (d == AG_SEM_DATA || d > 0) continue;
    saida[n++] = &lista[i];
  }
  return n;
}

// ---------------------------------------------------------------------------
// montagem do calendario
// ---------------------------------------------------------------------------
static int ehSerieCat(const CatItem *ci) {
  return ci && (!strcmp(ci->tipo, "series") || ci->nTemporadas > 0);
}

static int jaNaLista(const char *imdb) {
  int i;
  for (i = 0; i < nLista; i++) if (!strcmp(lista[i].imdb, imdb)) return 1;
  return 0;
}

// Calendar order, and it is the whole screen:
//   1. what has a date, from nearest to farthest: including those that already passed TODAY (d == 0), which are the
//      reason the reminder exists;
//   2. what has no date, grouped by status (returning, in production, unknown, ended, cancelled) and then by title.
// A date that has already passed does not get in: a calendar that shows yesterday is a history.
static int chaveOrdem(const AgItem *a) {
  if (a->dataProx[0]) {
    int d = agenda_dias(a->dataProx);
    if (d != AG_SEM_DATA && d >= 0) return d;
  }
  switch (a->situacao) {
    case AG_VOLTANDO:     return 100000;
    case AG_PRODUCAO:     return 100001;
    case AG_DESCONHECIDA: return 100002;
    case AG_ENCERRADA:    return 100003;
    case AG_CANCELADA:    return 100004;
  }
  return 100005;
}

static void poe(const char *imdb, const char *titulo, const char *poster) {
  AgItem *it;
  const AgItem *r;
  char id[24];
  serieDe(id, sizeof id, imdb);
  if (!id[0] || nLista >= AG_MAX || jaNaLista(id)) return;
  it = &lista[nLista++];
  memset(it, 0, sizeof *it);
  snprintf(it->imdb, sizeof it->imdb, "%s", id);
  if (titulo) snprintf(it->titulo, sizeof it->titulo, "%s", titulo);
  if (poster) snprintf(it->poster, sizeof it->poster, "%s", poster);
  r = agenda_registro(id);
  if (r) {
    it->situacao = r->situacao;
    it->temporada = r->temporada; it->episodio = r->episodio;
    snprintf(it->nomeEp, sizeof it->nomeEp, "%s", r->nomeEp);
    snprintf(it->dataProx, sizeof it->dataProx, "%s", r->dataProx);
    snprintf(it->dataUlt, sizeof it->dataUlt, "%s", r->dataUlt);
    snprintf(it->sinopse, sizeof it->sinopse, "%s", r->sinopse);
    snprintf(it->tipoEp, sizeof it->tipoEp, "%s", r->tipoEp);
    snprintf(it->rede, sizeof it->rede, "%s", r->rede);
    snprintf(it->genero, sizeof it->genero, "%s", r->genero);
    snprintf(it->fundo, sizeof it->fundo, "%s", r->fundo);
    it->duracao = r->duracao; it->temporadas = r->temporadas;
    // The cache is the one with the good title when the catalog has not published yet: this is the case at first startup,
    // when the screen opens before discovery.
    if (!it->titulo[0] && r->titulo[0])
      snprintf(it->titulo, sizeof it->titulo, "%s", r->titulo);
    if (!it->poster[0] && r->poster[0])
      snprintf(it->poster, sizeof it->poster, "%s", r->poster);
  }
  // With no landscape art in the record, the backdrop that the CATALOG already has (and which the home screen has probably
  // already put in the texture cache).
  if (!it->fundo[0]) {
    int idc = cat_indice_por_imdb(id);
    const CatItem *ci = idc >= 0 ? cat_item(idc) : NULL;
    if (ci && ci->backdrop[0]) snprintf(it->fundo, sizeof it->fundo, "%s", ci->backdrop);
  }
  it->lembrete = agenda_lembrete(id);
}

int agenda_montar(void) {
  int i, n;
  nLista = 0;

  // 1. The UNIQUE mark of "want to watch" (local saved list + Trakt watchlist + the account's library). See salvos.h: there
  //    is ONE reading destination.
  n = cat_n();
  for (i = 0; i < n && nLista < AG_MAX; i++) {
    const CatItem *ci = cat_item(i);
    if (!ci || !ci->naLista || !ehSerieCat(ci) || !ci->imdb[0]) continue;
    poe(ci->imdb, ci->titulo, ci->poster);
  }

  // 2. What the owner is WATCHING: progress saved in the active profile. Whoever is in the middle of the 3rd season follows
  //    the series without ever having pressed "+".
  // Casa (18/12/2026): on the heap, PROG_MAX rows (now 1200) are too many for the stack.
  { ProgRegistro *regs = malloc(sizeof *regs * PROG_MAX);
    int q = regs ? prog_ler(regs, PROG_MAX) : 0, k;
    for (k = 0; k < q && nLista < AG_MAX; k++) {
      int idc;
      const CatItem *ci;
      if (strcmp(regs[k].tipo, "series") && regs[k].temporada <= 0) continue;
      if (!regs[k].contentId[0]) continue;
      idc = cat_indice_por_imdb(regs[k].contentId);
      ci = idc >= 0 ? cat_item(idc) : NULL;
      poe(regs[k].contentId, ci ? ci->titulo : NULL, ci ? ci->poster : NULL);
    }
    free(regs); }

  // 3. Series that only the CACHE knows (the catalog has not published yet, or the title left the list but the reminder
  //    remains). A reminder that disappears from the screen without the owner having turned it off is worse than one line too many.
  { char ids[AG_LEMB_MAX][24];
    int k, q;
    pthread_mutex_lock(&trava);
    q = 0;
    for (k = 0; k < nLembretes; k++)
      if (!lembretes[k].filme) snprintf(ids[q++], sizeof ids[0], "%s", lembretes[k].imdb);
    pthread_mutex_unlock(&trava);
    for (k = 0; k < q && nLista < AG_MAX; k++) poe(ids[k], NULL, NULL); }

  // Sorts by straight insertion: the list has dozens of items and it happens once per opening of the screen.
  for (i = 1; i < nLista; i++) {
    AgItem chave = lista[i];
    int ck = chaveOrdem(&chave), j = i - 1;
    while (j >= 0) {
      int cj = chaveOrdem(&lista[j]);
      if (cj < ck || (cj == ck && strcmp(lista[j].titulo, chave.titulo) <= 0)) break;
      lista[j + 1] = lista[j];
      j--;
    }
    lista[j + 1] = chave;
  }
  return nLista;
}

int agenda_n(void) { return nLista; }
const AgItem *agenda_lista(int i) {
  return (i >= 0 && i < nLista) ? &lista[i] : NULL;
}

// ---------------------------------------------------------------------------
// BACKGROUND UPDATE: the only network request of this module
//
// A search for a FOLLOWED series whose record is missing or is more than 12 h old. This IS a new request: without it the
// calendar would only know the series the owner opened on the title screen. The cost is proportional to the list of who
// is followed, not to the catalog, and it happens when the Agenda screen opens, not at startup.
//
// ONE sequential thread on purpose: there are dozens of short requests and the TV has a modest network stack; firing them
// all together is what already brought down discovery on an old device.
//
// THE THREE SOURCES (22/09/2026, report from the owner's Samsung: "muito titulo sem imagem e sem TV show, e nao esta
// mapeando as datas", lots of titles with no image and no TV show, and it is not mapping the dates). Until now the thread
// only talked to TMDB and came back at once without the key, and the TMDB setting is OFF for people who arrive from the web
// app (descoberta.c). Result: every series that was not in the catalog kept the placeholder name ("TV Show" in English, the
// i18n of "Serie" in agendaui.c), a gray rectangle and no date. Now:
//
//   1. TMDB /tv/<id>, with the key. It is the richest (network, status, episode_type with the milestone, seasons) and it
//      still wins when it exists.
//   2. Trakt /shows/<imdb>/next_episode and /last_episode ?extended=full, with Trakt linked. Gives
//      season/number/title/overview/runtime/episode_type and `first_aired`. 204 = there is no episode, and that IS an answer
//      (the series has no next one), different from a network failure. MEASURED on 22/09/2026 with the app's key:
//      tt10986410 next -> 200 (T4E8, first_aired 2026-09-23T01:00Z), tt0944947 next -> 204.
//   3. Cinemeta /meta/series/<imdb>.json, with no key and no account: the same host that descoberta.c already uses, open
//      CORS on Tizen. Gives name, poster, status ("Continuing"/"Ended"), genres, runtime ("57 min") and videos[] with
//      season/episode/released. MEASURED on 22/09/2026: tt10986410 has T4E8 on 2026-09-23T08:00Z; tt7631058 has T3E1..E4 all on
//      2026-11-11.
//
// The following source ONLY FILLS what the previous one left empty. With TMDB answering, nothing else is requested (it brings
// everything); without it, Trakt decides the dates and Cinemeta completes name, poster, status and genre, which the episode-level
// Trakt does not bring. Without Trakt, Cinemeta alone decides everything: ONE request per series.
// ---------------------------------------------------------------------------
#define AG_VALIDADE_S (12 * 3600)
#define AG_REDE_S 15

static int precisaBuscar(const char *imdb) {
  AgReg *r;
  int precisa;
  pthread_mutex_lock(&trava);
  r = acharTrancado(imdb);
  precisa = !r || (long long)time(NULL) - r->visto > AG_VALIDADE_S;
  pthread_mutex_unlock(&trava);
  return precisa;
}

static AgBaixar baixarTeste;
void agenda_rede_teste(AgBaixar f) { baixarTeste = f; }

// GET with the code. Returns the body only for 2xx: 4xx/5xx become NULL as in rede_baixar, but the caller still sees the code,
// and Trakt's 204 ("no next one") is the only answer in this module that is information with no body.
static char *baixar(const char *url, const char *const *cab, int *st) {
  int s = 0;
  char *c = baixarTeste ? baixarTeste(url, AG_REDE_S, cab, &s)
                        : rede_baixar_st(url, AG_REDE_S, cab, &s);
  if (st) *st = s;
  if (c && (s < 200 || s >= 300)) { free(c); c = NULL; }
  return c;
}

// GET of the metaprov (Nuvio, then Cinemeta) through the same test hook.
static char *metaGetAg(const char *url, int seg, int *st, void *ctx) {
  int s = 0;
  char *c = baixarTeste ? baixarTeste(url, seg, NULL, &s)
                        : rede_baixar_st(url, seg, NULL, &s);
  (void)ctx;
  if (st) *st = s;
  if (c && (s < 200 || s >= 300)) { free(c); c = NULL; }
  return c;
}

// What the sources put together for ONE series, before it goes to the cache. Same fields as AgReg; `prox`/`ult` = some source
// has already ASSERTED the next/last episode (including "none"), and the following one does not touch it any more.
typedef struct {
  char titulo[160], poster[NV_ARTE_URL_MAX], status[32];
  int  temp, ep;
  char nomeEp[120], dataProx[16], dataUlt[16];
  char sinopse[400], tipoEp[24], rede[64], genero[48];
  char fundo[512];         // still do proximo episodio, senao backdrop
  int  duracao, temporadas;
  int  prox, ult;
  const char *fonte;       // quem decidiu o proximo; NULL = ninguem
} AgBusca;

static void copiaSeVazio(char *dst, size_t tam, const char *src) {
  if (!dst[0] && src && src[0]) snprintf(dst, tam, "%s", src);
}

// --- 1. TMDB ----------------------------------------------------------------
//
// Reads status / next_episode_to_air / last_episode_to_air from a /tv/<id> body. Same shape as the parse in extras.c: whoever
// changes one has to look at the other. THE WHOLE BODY, not just the date.
//
// Until this revision the parse read four fields and discarded the rest, and the rest is exactly what the Agenda screen was
// missing: the episode synopsis, whether it is a premiere or a season finale, how long it runs, on which network it airs and how
// many seasons the series has. All of it was already inside the SAME body, which this thread had already paid for. Reading more
// costs no request; the alternative was asking a news or citation API this app does not have.
// Returns 1 when the body brought `status` or a date: that is what authorizes the record; a TMDB error body has neither.
static int tmdbLer(AgBusca *b, const char *corpo) {
  const char *fim = corpo + strlen(corpo);
  const char *bl;
  js_texto(corpo, fim, "status", b->status, sizeof b->status);
  bl = strstr(corpo, "\"next_episode_to_air\"");
  if (bl) {
    const char *o = strchr(bl, '{');
    // `null` comes before any following '{' when there is no next one: the guard is the comma/break between the key and the object.
    const char *nulo = strstr(bl, "null");
    if (o && (!nulo || nulo > o)) {
      const char *of = js_fim(o);
      b->temp = (int)js_num(o, of, "season_number", 0.0);
      b->ep   = (int)js_num(o, of, "episode_number", 0.0);
      js_texto(o, of, "air_date", b->dataProx, sizeof b->dataProx);
      js_texto(o, of, "name", b->nomeEp, sizeof b->nomeEp);
      js_texto(o, of, "overview", b->sinopse, sizeof b->sinopse);
      js_texto(o, of, "episode_type", b->tipoEp, sizeof b->tipoEp);
      b->duracao = (int)js_num(o, of, "runtime", 0.0);
      // The episode's STILL, when TMDB already has it (rare before it airs).
      { char sp[200] = "";
        js_texto(o, of, "still_path", sp, sizeof sp);
        if (sp[0] == '/')
          snprintf(b->fundo, sizeof b->fundo, "https://image.tmdb.org/t/p/w780%s", sp); }
    }
  }
  bl = strstr(corpo, "\"last_episode_to_air\"");
  if (bl) {
    const char *o = strchr(bl, '{');
    const char *nulo = strstr(bl, "null");
    if (o && (!nulo || nulo > o)) {
      const char *of = js_fim(o);
      js_texto(o, of, "air_date", b->dataUlt, sizeof b->dataUlt);
      // SYNOPSIS OF THE LAST ONE only when there is no next one: an ended series and a series awaiting an announcement are the two lines of the
      // screen that would be left with only the name, and what can be said about them truthfully is the episode that HAS already aired.
      if (!b->sinopse[0]) js_texto(o, of, "overview", b->sinopse, sizeof b->sinopse);
      if (!b->tipoEp[0])  js_texto(o, of, "episode_type", b->tipoEp, sizeof b->tipoEp);
      if (b->duracao <= 0) b->duracao = (int)js_num(o, of, "runtime", 0.0);
    }
  }
  b->temporadas = (int)js_num(corpo, fim, "number_of_seasons", 0.0);
  // THE NETWORK is the first of networks[]. A series can have several (co-production), and the first is the one TMDB treats as the main
  // one, and the same one the logo row of the title screen draws first. js_texto_raiz_em and not js_texto: inside the network object there
  // is "logo_path" and "origin_country" before "name" in some bodies, and a raw read would pick the wrong field if a nested "name" ever showed up.
  { const char *o = js_array(corpo, fim, "networks");
    if (o) js_texto_raiz_em(o, js_fim(o), "name", b->rede, sizeof b->rede); }
  // The GENRE by the same path: genres[0].name, already in the language requested in the URL.
  { const char *o = js_array(corpo, fim, "genres");
    if (o && *o == '{') js_texto_raiz_em(o, js_fim(o), "name", b->genero, sizeof b->genero); }
  // `episode_run_time` is an ARRAY of integers ("[52]") and serves as a fallback when the episode object does not bring its own runtime: TMDB
  // only fills the episode's runtime after it airs, and the Agenda talks about an episode that has NOT aired yet.
  if (b->duracao <= 0) {
    const char *k = strstr(corpo, "\"episode_run_time\"");
    if (k) { const char *c = strchr(k, '['); if (c) b->duracao = atoi(c + 1); }
  }
  // NAME AND POSTER FROM THE BODY ITSELF (a followed series that is not in the catalog): without this the Agenda drew "Serie" and a gray
  // rectangle for a series with the right season, episode and network (photo from the C9, 21/09/2026). `name` and `poster_path` are at the
  // root of /tv.
  { char pp[200] = "";
    js_texto_raiz_em(corpo, fim, "name", b->titulo, sizeof b->titulo);
    js_texto_raiz_em(corpo, fim, "poster_path", pp, sizeof pp);
    if (pp[0] == '/') snprintf(b->poster, sizeof b->poster, "https://image.tmdb.org/t/p/w342%s", pp); }
  // The BACKDROP from the root, when the episode did not bring a still: the large art of the Agenda's left column.
  if (!b->fundo[0]) {
    char bp[200] = "";
    js_texto_raiz_em(corpo, fim, "backdrop_path", bp, sizeof bp);
    if (bp[0] == '/') snprintf(b->fundo, sizeof b->fundo, "https://image.tmdb.org/t/p/w780%s", bp);
  }
  // `status` always comes in the TMDB body; it is what authorizes erasing an old date in agenda_registrar. Without it nothing is concluded.
  if (!b->status[0] && !b->dataProx[0]) return 0;
  b->prox = b->ult = 1;
  b->fonte = "tmdb";
  return 1;
}

static int tmdbBuscar(AgBusca *b, const char *imdb, long idT, const char *chave) {
  char url[400];
  char *corpo;
  int ok;
  if (idT <= 0) {
    // Same path as extras.c: the TMDB id only exists in the catalog after enrichment, and /find resolves by IMDb with no translation in between.
    snprintf(url, sizeof url,
             "https://api.themoviedb.org/3/find/%s?api_key=%s"
             "&external_source=imdb_id", imdb, chave);
    corpo = baixar(url, NULL, NULL);
    if (corpo) {
      const char *v = js_array(corpo, NULL, "tv_results");
      if (v) idT = (long)js_num(v, js_fim(v), "id", 0.0);
      free(corpo);
    }
    if (idT <= 0) return 0;
  }
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/tv/%ld?api_key=%s&language=%s",
           idT, chave, desc_tmdb_idioma());
  corpo = baixar(url, NULL, NULL);
  if (!corpo) return 0;
  ok = tmdbLer(b, corpo);
  free(corpo);
  return ok;
}

// --- 2. TRAKT ---------------------------------------------------------------
//
// `first_aired` is a UTC INSTANT ("2026-09-23T01:00:00.000Z" is the night of the 22nd in New York and 22:00 on the 22nd in Brasilia). The date the
// Agenda draws is the DAY ON THE TV'S CLOCK, the same localtime as agenda_hoje(), otherwise today's evening episode would appear as "amanha"
// (tomorrow). Cutting the first 10 characters would give the day in Greenwich, wrong for all of Brazil after 21:00.
static void diaLocalDeUtc(const char *iso, char *dst, size_t tam) {
  long long ms = js_ms_iso(iso);
  time_t t;
  struct tm tmv;
  dst[0] = 0;
  if (ms <= 0) return;
  t = (time_t)(ms / 1000);
  if (!localtime_r(&t, &tmv)) return;
  snprintf(dst, tam, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
}

// Trakt's `episode_type` has seven values; agenda_marco knows the three from TMDB. "mid_season_*" becomes "mid_season" (the return from the mid-season
// break), any "*_premiere" becomes "premiere" and any "*_finale" becomes "finale".
static void tipoDoTrakt(const char *cru, char *dst, size_t tam) {
  dst[0] = 0;
  if (!cru[0]) return;
  if (!strncmp(cru, "mid_season", 10))   snprintf(dst, tam, "mid_season");
  else if (strstr(cru, "premiere"))      snprintf(dst, tam, "premiere");
  else if (strstr(cru, "finale"))        snprintf(dst, tam, "finale");
  else                                   snprintf(dst, tam, "%s", cru);
}

// One Trakt episode. -1 = failed (network, 4xx: nothing is concluded); 0 = 204, the series does NOT HAVE this episode; 1 = read. `data` comes out on the local day.
static int traktEpisodio(const char *imdb, const char *qual, const char *const *cab,
                         int *temp, int *ep, char *nome, size_t tNome,
                         char *sinopse, size_t tSin, char *tipo, size_t tTipo,
                         int *duracao, char *data, size_t tData) {
  char url[200], cru[40] = "", tipoCru[32] = "";
  char *c;
  int st = 0;
  const char *fim;
  snprintf(url, sizeof url, "https://api.trakt.tv/shows/%s/%s?extended=full", imdb, qual);
  c = baixar(url, cab, &st);
  if (st == 204) { free(c); return 0; }
  if (!c) return -1;
  fim = c + strlen(c);
  if (*c != '{') { free(c); return st >= 200 && st < 300 ? 0 : -1; }
  // Keys at the ROOT: "title" and "overview" do not appear nested in this body (only `ids` is an object), but js_texto_raiz_em costs the same and does not depend
  // on that staying true.
  *temp = (int)js_num(c, fim, "season", 0.0);
  *ep   = (int)js_num(c, fim, "number", 0.0);
  if (nome)    js_texto_raiz_em(c, fim, "title", nome, tNome);
  if (sinopse) js_texto_raiz_em(c, fim, "overview", sinopse, tSin);
  js_texto_raiz_em(c, fim, "episode_type", tipoCru, sizeof tipoCru);
  if (tipo) tipoDoTrakt(tipoCru, tipo, tTipo);
  if (duracao) *duracao = (int)js_num(c, fim, "runtime", 0.0);
  js_texto_raiz_em(c, fim, "first_aired", cru, sizeof cru);
  diaLocalDeUtc(cru, data, tData);
  free(c);
  return 1;
}

static void traktBuscar(AgBusca *b, const char *imdb) {
  const char *cab[3];
  char chave[160];
  int r;
  // Only with Trakt LINKED (owner request), but with the PUBLIC headers: /shows/<id>/next_episode answers with just the app's key, and the person's token
  // on a 401 would trigger the traktauth renewal for a request that did not need it.
  if (!trakt_ativo() || !trakt_cabecalhos_publicos(cab, chave, sizeof chave)) return;
  if (!b->prox) {
    int t = 0, e = 0, dur = 0;
    char nome[120] = "", sin[400] = "", tipo[24] = "", data[16] = "";
    r = traktEpisodio(imdb, "next_episode", cab, &t, &e, nome, sizeof nome,
                      sin, sizeof sin, tipo, sizeof tipo, &dur, data, sizeof data);
    if (r >= 0) { b->prox = 1; b->fonte = "trakt"; }
    // An episode WITHOUT first_aired (announced, no day) is not a date: it stays "sem data anunciada" (no announced date) by status, as TMDB does with a null air_date.
    if (r == 1 && ehIso(data)) {
      b->temp = t; b->ep = e;
      snprintf(b->dataProx, sizeof b->dataProx, "%s", data);
      snprintf(b->nomeEp, sizeof b->nomeEp, "%s", nome);
      copiaSeVazio(b->sinopse, sizeof b->sinopse, sin);
      copiaSeVazio(b->tipoEp, sizeof b->tipoEp, tipo);
      if (b->duracao <= 0) b->duracao = dur;
    }
  }
  if (!b->ult) {
    int t = 0, e = 0, dur = 0;
    char sin[400] = "", tipo[24] = "", data[16] = "";
    r = traktEpisodio(imdb, "last_episode", cab, &t, &e, NULL, 0,
                      sin, sizeof sin, tipo, sizeof tipo, &dur, data, sizeof data);
    if (r >= 0) b->ult = 1;
    if (r == 1 && ehIso(data)) {
      snprintf(b->dataUlt, sizeof b->dataUlt, "%s", data);
      // Same rule as TMDB: the synopsis of the LAST one only when there is no next one.
      if (!b->dataProx[0]) copiaSeVazio(b->sinopse, sizeof b->sinopse, sin);
      if (!b->dataProx[0]) copiaSeVazio(b->tipoEp, sizeof b->tipoEp, tipo);
      if (b->duracao <= 0) b->duracao = dur;
    }
  }
}

// --- 3. CINEMETA ------------------------------------------------------------
//
// `released` is a UTC instant like Trakt's, but it IS NOT the time of the broadcast: Cinemeta puts the TVDB date at a fixed time per series (05:00Z, 08:00Z,
// 11:00Z in the measurements of 22/09). Converting it to the TV's time zone would fake a precision the field does not have; the DAY is what it says for real, so
// it is the first 10 characters. In the Americas time zones the result is the same.
//
// Season 0 (specials) is left out of both dates: Severance has T0E15 in 2025, and a behind-the-scenes special is nobody's "next episode".
// On a tie of dates (a whole season released on the same day, Rings of Power T3): the next one is the lowest season/episode.
//
// `hoje` (today) comes from the caller, not from agenda_dias(): this parse runs on the THREAD, and agenda_hoje() rewrites a static buffer once per second on the
// main thread. ISO compares with strcmp, so there is no arithmetic to do.
static int cinemetaLer(AgBusca *b, const char *corpo, const char *hoje) {
  const char *m = strstr(corpo, "\"meta\"");
  const char *fim, *v;
  char s[160];
  int achouAlgo = 0;
  int pT = 0, pE = 0, maxT = 0;
  char pData[12] = "", pNome[120] = "", pSin[400] = "", uData[12] = "";
  if (!m || !(m = strchr(m, '{'))) return 0;
  fim = js_fim(m);
  s[0] = 0;
  if (js_texto_raiz_em(m, fim, "name", s, sizeof s) && s[0]) {
    copiaSeVazio(b->titulo, sizeof b->titulo, s); achouAlgo = 1; }
  s[0] = 0;
  if (!b->poster[0] && js_texto_raiz_em(m, fim, "poster", b->poster, sizeof b->poster)) {
    // The metahub "small" becomes "medium": it is the SAME URL that the Library, the social tab and Continuar already request (contalib.c, social.c, trakt.c), so the
    // poster comes out of the texture cache instead of being a second copy.
    char *k = strstr(b->poster, "/poster/small/");
    if (k) {
      char resto[NV_ARTE_URL_MAX];
      snprintf(resto, sizeof resto, "%s", k + strlen("/poster/small/"));
      snprintf(k, sizeof b->poster - (size_t)(k - b->poster), "/poster/medium/%s", resto);
    }
  }
  if (!b->status[0]) js_texto_raiz_em(m, fim, "status", b->status, sizeof b->status);
  if (!b->fundo[0]) js_texto_raiz_em(m, fim, "background", b->fundo, sizeof b->fundo);
  if (!b->genero[0]) {
    const char *g = js_array(m, fim, "genres");
    // Casa (2026-12-19): decoded with the JSON escapes, not copied raw ("Variet\u00e0" on screen).
    if (g && *g == '"') js_cadeia_curta(g, b->genero, sizeof b->genero);
  }
  if (b->duracao <= 0) {
    if (js_texto_raiz_em(m, fim, "runtime", s, sizeof s)) b->duracao = atoi(s);
  }
  if (js_videos_temporadas_falsas(m)) return achouAlgo || b->status[0];
  for (v = js_array(m, fim, "videos"); v && v < fim; ) {
    const char *vf = js_fim(v);
    char rel[40] = "", dia[12];
    int t = (int)js_num(v, vf, "season", 0.0);
    int e = (int)js_num(v, vf, "episode", 0.0);
    if (t > maxT) maxT = t;
    js_texto_raiz_em(v, vf, "released", rel, sizeof rel);
    if (t > 0 && ehIso(rel) && ehIso(hoje)) {
      snprintf(dia, sizeof dia, "%.10s", rel);
      if (strcmp(dia, hoje) >= 0) {
        int c = pData[0] ? strcmp(dia, pData) : -1;
        if (c < 0 || (c == 0 && (t < pT || (t == pT && e < pE)))) {
          snprintf(pData, sizeof pData, "%s", dia);
          pT = t; pE = e;
          pNome[0] = 0; pSin[0] = 0;
          js_texto_raiz_em(v, vf, "name", pNome, sizeof pNome);
          // The Nuvio catalog calls the episode name "title".
          if (!pNome[0]) js_texto_raiz_em(v, vf, "title", pNome, sizeof pNome);
          js_texto_raiz_em(v, vf, "overview", pSin, sizeof pSin);
        }
      } else if (strcmp(dia, uData) > 0) {
        snprintf(uData, sizeof uData, "%s", dia);
      }
    }
    v = js_prox(vf);
  }
  if (b->temporadas <= 0) b->temporadas = maxT;
  // The videos list is the whole grid that Cinemeta knows: no future entry in it IS the claim that there is no next one, provided a `videos` came back (a body without it claims nothing).
  if (js_array(m, fim, "videos")) {
    if (!b->prox) {
      b->prox = 1; b->fonte = "cinemeta";
      if (pData[0]) {
        snprintf(b->dataProx, sizeof b->dataProx, "%s", pData);
        b->temp = pT; b->ep = pE;
        snprintf(b->nomeEp, sizeof b->nomeEp, "%s", pNome);
        copiaSeVazio(b->sinopse, sizeof b->sinopse, pSin);
      }
    }
    if (!b->ult) {
      b->ult = 1;
      if (uData[0]) snprintf(b->dataUlt, sizeof b->dataUlt, "%s", uData);
    }
    achouAlgo = 1;
  }
  return achouAlgo || b->status[0];
}

static void cinemetaBuscar(AgBusca *b, const char *imdb, const char *hoje) {
  char *corpo = metaprov_meta_com("series", imdb, AG_REDE_S, metaGetAg, NULL, NULL);
  if (!corpo) return;
  cinemetaLer(b, corpo, hoje);
  free(corpo);
}

// From AgBusca to the cache. The `titulo` of the caller (the catalog) wins over what the source brought. Nothing useful = nothing recorded: with no record, precisaBuscar
// tries again on the next opening instead of freezing an empty series for 12 h.
static int gravarBusca(const char *imdb, const char *titulo, const AgBusca *b) {
  if (!b->status[0] && !b->dataProx[0] && !b->dataUlt[0] &&
      !b->titulo[0] && !b->poster[0]) return 0;
  agenda_registrar(imdb, (titulo && titulo[0]) ? titulo : b->titulo,
                   b->poster[0] ? b->poster : NULL, b->status, b->temp, b->ep,
                   b->nomeEp, b->dataProx, b->dataUlt);
  agenda_registrar_extra(imdb, b->sinopse, b->tipoEp, b->rede, b->genero,
                         b->duracao, b->temporadas);
  agenda_registrar_fundo(imdb, b->fundo);
  return 1;
}

// The earlier /tv parse, with the same signature: tests/agenda.c calls it with the TMDB fixtures.
static void lerCorpoTv(const char *imdb, const char *titulo, const char *corpo) {
  AgBusca b;
  memset(&b, 0, sizeof b);
  if (tmdbLer(&b, corpo)) gravarBusca(imdb, titulo, &b);
}

// One series, through the three sources, and the record in the cache.
static void buscarSerie(const char *imdb, const char *titulo, const char *poster,
                        long idT, const char *chave, const char *hoje) {
  AgBusca b;
  memset(&b, 0, sizeof b);
  if (chave && chave[0]) tmdbBuscar(&b, imdb, idT, chave);
  if (!b.prox || !b.ult) traktBuscar(&b, imdb);
  // Cinemeta comes in when a DATE is missing, or when what the screen draws is missing and neither the catalog nor the previous source gave it (name, poster) or the `status`
  // that authorizes erasing an old date. With TMDB answering, none of that is missing.
  if (!b.prox || !b.ult || !b.status[0] ||
      (!(titulo && titulo[0]) && !b.titulo[0]) ||
      (!(poster && poster[0]) && !b.poster[0]))
    cinemetaBuscar(&b, imdb, hoje);
  // ONE LINE PER SERIES, and it is what the next Samsung record has to show: where the date came from and which one it was. `fonte=nenhuma` = the three failed (no network,
  // or a series none of them knows).
  printf("[agenda] %s: fonte=%s prox=%s ult=%s\n", imdb,
         b.fonte ? b.fonte : "nenhuma",
         b.dataProx[0] ? b.dataProx : "nenhum",
         b.dataUlt[0] ? b.dataUlt : "nenhum");
  gravarBusca(imdb, titulo, &b);
}

// THE QUEUE IS COPIED ON THE MAIN THREAD, before the thread is born. Until now the thread read `lista` directly, and agenda_montar (main thread, on each alternating
// reminder) rewrites the same list: the copy at the start of the thread ran against it. fioVivo guarantees one queue at a time, so the vectors can be static.
static char filaImdb[AG_MAX][24];
static char filaTit[AG_MAX][160];
static char filaPoster[AG_MAX][NV_ARTE_URL_MAX];
static long filaTmdb[AG_MAX];
static int  nFila;
static char filaHoje[12];
static int  versaoFio;

static void *fioAgenda(void *arg) {
  int i;
  // THE AGENDA USES THE TMDB KEY EVEN WITH THE "TMDB" SETTING OFF (owner decision, 22/09). The setting exists so that the CATALOG does not turn into TMDB for people
  // coming from the web app; here TMDB only enriches the list of followed series (network, season milestone, next episode date), and without it half the rows
  // were left empty on the Samsung. A build with no key at all falls back to Trakt and Cinemeta as before.
  const char *chave = desc_chave_tmdb_reserva();
  (void)arg;
  for (i = 0; i < nFila; i++)
    buscarSerie(filaImdb[i], filaTit[i], filaPoster[i], filaTmdb[i], chave, filaHoje);
  pthread_mutex_lock(&trava);
  fioVivo = 0;
  versaoFio++;
  pthread_mutex_unlock(&trava);
  return NULL;
}

void agenda_atualizar_seguidas(void) {
  pthread_t f;
  int i;
  // WITHOUT THE KEY GUARD: Cinemeta asks for no key at all, and it was this line that left the Agenda empty with the TMDB setting off. The tests do not touch the network
  // because they swap the GET for agenda_rede_teste.
  pthread_mutex_lock(&trava);
  if (fioVivo) { pthread_mutex_unlock(&trava); return; }
  pthread_mutex_unlock(&trava);
  nFila = 0;
  snprintf(filaHoje, sizeof filaHoje, "%s", agenda_hoje());
  for (i = 0; i < nLista && nFila < AG_MAX; i++) {
    int idc;
    const CatItem *ci;
    if (!precisaBuscar(lista[i].imdb)) continue;
    snprintf(filaImdb[nFila], sizeof filaImdb[nFila], "%s", lista[i].imdb);
    snprintf(filaTit[nFila], sizeof filaTit[nFila], "%s", lista[i].titulo);
    snprintf(filaPoster[nFila], sizeof filaPoster[nFila], "%s", lista[i].poster);
    idc = cat_indice_por_imdb(lista[i].imdb);
    ci = idc >= 0 ? cat_item(idc) : NULL;
    filaTmdb[nFila] = ci ? ci->tmdb : 0;
    nFila++;
  }
  // Nothing to fetch = no thread. It is also what keeps the captures (cache all "fresh") away from the network.
  if (!nFila) return;
  pthread_mutex_lock(&trava);
  fioVivo = 1;
  pthread_mutex_unlock(&trava);
  if (pthread_create(&f, NULL, fioAgenda, NULL) != 0) {
    pthread_mutex_lock(&trava); fioVivo = 0; pthread_mutex_unlock(&trava);
    return;
  }
  pthread_detach(f);
}

int agenda_versao(void) {
  int v;
  pthread_mutex_lock(&trava);
  v = versaoFio;
  pthread_mutex_unlock(&trava);
  return v;
}

int agenda_atualizando(void) {
  int v;
  pthread_mutex_lock(&trava);
  v = fioVivo;
  pthread_mutex_unlock(&trava);
  return v;
}

// ---------------------------------------------------------------------------
// RELEASE HISTORY (Agenda modal)
//
// What the modal answers: "since I turned the reminder on, what has aired, and of that, what have I already seen?". None of the three sources of the thread above
// keeps the grid: the record only has the next and the last episode. The whole grid comes from ONE request to Cinemeta (/meta/series/<id>.json, the same host and the same
// body as cinemetaBuscar, open CORS on the Samsung, no key), made when the modal OPENS, never per list row. The answer stays in memory for 30 min for the same series:
// opening and closing the modal does not repeat the request.
//
// The "seen" is NOT stored here: it comes from vistoep_estado on every read, which is the map that Trakt (/sync/watched/shows) and the account fill in. That way marking
// as watched in the modal itself shows up in the same frame, and -1 ("not known") stays -1 when no source has spoken about this series: the screen writes "desconhecido"
// (unknown) instead of assuming it was not watched.
// ---------------------------------------------------------------------------

#define AG_EPS_MAX 400
#define AG_HIST_VALIDADE_S (30 * 60)
#define AG_HIST_ULTIMOS 6

static AgEp   histTodos[AG_EPS_MAX];
static int    histN, histEstado;
static char   histImdb[24];
static long   histQuando;
static int    histVoo;

// All episodes with a date (season > 0, as in cinemetaLer: a behind-the-scenes special is nobody's episode), in date order, then season and episode. `visto` starts at -1;
// whoever reads it fills it in.
static int lerVideos(const char *corpo, AgEp *saida, int max) {
  const char *m = corpo ? strstr(corpo, "\"meta\"") : NULL;
  const char *fim, *v;
  int n = 0, i, j;
  if (!m || !(m = strchr(m, '{')) || js_videos_temporadas_falsas(m)) return 0;
  fim = js_fim(m);
  for (v = js_array(m, fim, "videos"); v && v < fim && n < max; ) {
    const char *vf = js_fim(v);
    char rel[40] = "";
    AgEp e;
    memset(&e, 0, sizeof e);
    e.temporada = (int)js_num(v, vf, "season", 0.0);
    e.episodio  = (int)js_num(v, vf, "episode", 0.0);
    js_texto_raiz_em(v, vf, "released", rel, sizeof rel);
    // The DAY of `released`, not the converted instant: see the note in cinemetaLer. The Cinemeta time is fixed per series and is not the broadcast.
    if (e.temporada > 0 && e.episodio > 0 && ehIso(rel)) {
      snprintf(e.data, sizeof e.data, "%.10s", rel);
      if (!js_texto_raiz_em(v, vf, "name", e.nome, sizeof e.nome) || !e.nome[0])
        js_texto_raiz_em(v, vf, "title", e.nome, sizeof e.nome);
      e.visto = -1;
      saida[n++] = e;
    }
    v = js_prox(vf);
  }
  // Insertion: there are hundreds at most, and the Cinemeta grid already comes almost in order (by season), so insertion stays close to linear.
  for (i = 1; i < n; i++) {
    AgEp t = saida[i];
    for (j = i; j > 0; j--) {
      const AgEp *a = &saida[j - 1];
      int c = strcmp(a->data, t.data);
      if (c < 0 || (c == 0 && (a->temporada < t.temporada ||
                               (a->temporada == t.temporada && a->episodio <= t.episodio))))
        break;
      saida[j] = saida[j - 1];
    }
    saida[j] = t;
  }
  return n;
}

// THE WINDOW. With `desde`: everything that aired from `desde` to `hoje`, both days included. Without `desde` (series with no reminder, or ended): the last
// AG_HIST_ULTIMOS that have already aired. The modal keeps saying something useful about a series the owner only follows. When it exceeds `max`, the NEWEST are kept:
// whoever turned the reminder on a year ago wants to see what came out now, not the first episode of the window.
static int janela(const AgEp *todos, int n, const char *desde, const char *hoje,
                  AgEp *saida, int max) {
  int i, ini = -1, fimJ = -1, k = 0;
  if (max <= 0 || !ehIso(hoje)) return 0;
  for (i = 0; i < n; i++) {
    if (strcmp(todos[i].data, hoje) > 0) break;
    if (ehIso(desde) && strcmp(todos[i].data, desde) < 0) continue;
    if (ini < 0) ini = i;
    fimJ = i;
  }
  if (ini < 0) return 0;
  if (!ehIso(desde) && fimJ - ini + 1 > AG_HIST_ULTIMOS) ini = fimJ - AG_HIST_ULTIMOS + 1;
  if (fimJ - ini + 1 > max) ini = fimJ - max + 1;
  for (i = ini; i <= fimJ; i++) saida[k++] = todos[i];
  return k;
}

int agenda_historico_ler(const char *corpo, const char *desde, const char *hoje,
                         AgEp *saida, int max) {
  static AgEp todos[AG_EPS_MAX];   // static: 400 x ~150 B does not go on the stack
  int n = lerVideos(corpo, todos, AG_EPS_MAX);
  return janela(todos, n, desde, hoje, saida, max);
}

const char *agenda_lembrete_desde(const char *imdb) {
  static char d[12];
  char id[24];
  int i;
  d[0] = 0;
  serieDe(id, sizeof id, imdb);
  pthread_mutex_lock(&trava);
  for (i = 0; i < nLembretes; i++)
    if (!strcmp(lembretes[i].imdb, id)) {
      snprintf(d, sizeof d, "%s", lembretes[i].desde[0] ? lembretes[i].desde : lembretes[i].data);
      break;
    }
  pthread_mutex_unlock(&trava);
  return d;
}

typedef struct { char imdb[24]; } HistPedido;

static void *fioHistorico(void *arg) {
  HistPedido *p = arg;
  static AgEp tmp[AG_EPS_MAX];
  for (;;) {
    char *corpo;
    char feito[24];
    int n = 0, outra;
    snprintf(feito, sizeof feito, "%s", p->imdb);
    corpo = metaprov_meta_com("series", p->imdb, AG_REDE_S, metaGetAg, NULL, NULL);
    if (corpo) n = lerVideos(corpo, tmp, AG_EPS_MAX);
    pthread_mutex_lock(&trava);
    outra = strcmp(histImdb, p->imdb) != 0;
    if (!outra) {
      memcpy(histTodos, tmp, sizeof(AgEp) * (size_t)n);
      histN = n;
      histEstado = corpo ? AG_HIST_PRONTO : AG_HIST_FALHOU;
      histQuando = (long)time(NULL);
      histVoo = 0;
    } else {
      // THE TARGET CHANGED while this thread was in flight (the modal closed and opened on another row): agenda_historico_pedir only swapped histImdb and trusted this thread
      // to fetch the new one. Without the loop, the second series stayed in BUSCANDO (searching) forever, since nobody else fired the request.
      snprintf(p->imdb, sizeof p->imdb, "%s", histImdb);
    }
    pthread_mutex_unlock(&trava);
    printf("[agenda] historico %s: %d episodio(s)%s%s\n", feito, n, corpo ? "" : " (rede falhou)",
           outra ? " (descartado: outra serie pedida)" : "");
    fflush(stdout);
    free(corpo);
    if (!outra) break;
  }
  free(p);
  return NULL;
}

void agenda_historico_pedir(const char *imdb) {
  char id[24];
  HistPedido *p;
  pthread_t f;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&trava);
  if (!strcmp(histImdb, id) &&
      (histVoo || (histEstado == AG_HIST_PRONTO &&
                   (long)time(NULL) - histQuando < AG_HIST_VALIDADE_S))) {
    pthread_mutex_unlock(&trava);
    return;
  }
  // One thread at a time: a second request with the first in flight only swaps the target, and the old thread discards its result when it sees that histImdb changed.
  snprintf(histImdb, sizeof histImdb, "%s", id);
  histN = 0; histEstado = AG_HIST_BUSCANDO;
  if (histVoo) { pthread_mutex_unlock(&trava); return; }
  histVoo = 1;
  pthread_mutex_unlock(&trava);
  p = calloc(1, sizeof *p);
  if (!p) { pthread_mutex_lock(&trava); histVoo = 0; histEstado = AG_HIST_FALHOU; pthread_mutex_unlock(&trava); return; }
  snprintf(p->imdb, sizeof p->imdb, "%s", id);
  if (pthread_create(&f, NULL, fioHistorico, p) != 0) {
    free(p);
    pthread_mutex_lock(&trava); histVoo = 0; histEstado = AG_HIST_FALHOU; pthread_mutex_unlock(&trava);
    return;
  }
  pthread_detach(f);
}

int agenda_historico(const char *imdb, AgEp *saida, int max, int *estado) {
  char id[24], desde[12], hoje[12];
  int n = 0, i, est;
  serieDe(id, sizeof id, imdb);
  snprintf(desde, sizeof desde, "%s", agenda_lembrete_desde(id));
  snprintf(hoje, sizeof hoje, "%s", agenda_hoje());
  pthread_mutex_lock(&trava);
  est = strcmp(histImdb, id) ? AG_HIST_NADA : histEstado;
  // With the thread in flight for ANOTHER series (a quick row switch), the old one no longer counts; the wait is for the requested series.
  if (est == AG_HIST_PRONTO) n = janela(histTodos, histN, desde, hoje, saida, max);
  pthread_mutex_unlock(&trava);
  for (i = 0; i < n; i++)
    saida[i].visto = vistoep_estado(id, saida[i].temporada, saida[i].episodio);
  if (estado) *estado = est;
  return n;
}

int agenda_historico_proximo(const AgEp *eps, int n) {
  int i, desconhecido = -1;
  for (i = 0; i < n; i++) {
    if (eps[i].visto == 0) return i;
    if (eps[i].visto < 0 && desconhecido < 0) desconhecido = i;
  }
  // No CONFIRMED "not seen": with no map at all for the series, the first one in the window is the honest best guess (the modal says "desconhecido" next to it).
  // With all seen, there is nothing left to watch and the modal does not offer the action.
  return desconhecido;
}
