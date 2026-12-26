// Simkl as the source of resume and the destination of the "+". See simkl.h: the routes are there (all checked against the official documentation), along with what was left out and the thread model.
#include "simkl.h"
#include "perfisessao.h"
#include "ajustes.h"
#include "simklauth.h"
#include "nuvem.h"
#include "rede.h"
#include "js.h"
#include "idbase.h"
#include "idioma.h"
#include "trakt.h"
#include "traktscrobble.h"
#include "artemetahub.h"
#include "dados.h"
#include "fichameta.h"
#include "metaprov.h"
#include "metaep.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <math.h>
#include <limits.h>
#include <time.h>
#include <unistd.h>
#include "provedorhttp.h"

// Optional imports belong to consumers: public declarations keep producers strong.
extern int trakt_enfeitar_lote_sessao(CatItem *, int, uint64_t) NV_PERFIL_OPCIONAL;

#define SMK_API "https://api.simkl.com"
// Resume: the same cap as the row (CONT_MAX from descoberta.c), with room for "next up" to compete for places with the paused ones.
#define SMK_PLAY_MAX 64
// Known Plan to Watch, for the "-" guard. 400 ids x 24 B = ~10 KB; a real person's "want to watch" list fits with room to spare.
#define SMK_PTW_MAX 400

int simkl_ativo(void) { return simklauth_token()[0] != 0; }
int simkl_aguardando(void) { return provedorEspera(); }

const char *simkl_aviso_sem_vinculo(int querSimkl) {
  return (querSimkl && !simkl_ativo()) ? SIMKL_VINCULE : NULL;
}

// ------------------------------------------------------------ JSON por nivel

// Value of key `chave` at DEPTH 1 of the first object of [ini,fim). js_texto stops at the first "imdb" in the whole block; in a series playback item the "episode" block can come before the "show", and in an all-items item the "show" is a sibling of fields like "last_watched". Reading by level is what guarantees that the title and the imdb BELONG to the work. *vi/*vf delimit the raw value.
static int valorRaiz(const char *ini, const char *fim, const char *chave,
                     const char **vi, const char **vf) {
  const char *p = ini;
  size_t n = strlen(chave);
  int prof = 0;
  if (!p) return 0;
  if (!fim) fim = p + strlen(p);
  while (p < fim && *p != '{') p++;
  for (; p < fim && *p; p++) {
    if (*p == '"') {
      const char *a = p + 1, *q = a;
      while (q < fim && *q && *q != '"') q += (*q == '\\' && q[1]) ? 2 : 1;
      if (prof == 1 && (size_t)(q - a) == n && !strncmp(a, chave, n)) {
        const char *v = q + 1;
        while (v < fim && (unsigned char)*v <= ' ') v++;
        if (v < fim && *v == ':') {
          for (v++; v < fim && (unsigned char)*v <= ' '; v++) ;
          *vi = v;
          if (*v == '{' || *v == '[') *vf = js_fim(v);
          else if (*v == '"') {
            const char *r = v + 1;
            while (r < fim && *r && *r != '"') r += (*r == '\\' && r[1]) ? 2 : 1;
            *vf = r < fim ? r + 1 : fim;
          } else {
            const char *r = v;
            while (r < fim && *r != ',' && *r != '}' && *r != ']') r++;
            *vf = r;
          }
          return *vf > *vi;
        }
      }
      if (q >= fim || !*q) break;
      p = q;
      continue;
    }
    if (*p == '{' || *p == '[') prof++;
    else if ((*p == '}' || *p == ']') && --prof == 0) break;
  }
  return 0;
}

// The root `chave` object ("show", "movie", "episode"). 0 when missing or null: all-items sends "next_to_watch": null, and playback may have no "episode".
static int objetoRaiz(const char *ini, const char *fim, const char *chave,
                      const char **oi, const char **of) {
  return valorRaiz(ini, fim, chave, oi, of) && **oi == '{';
}

// Title, year and ids.imdb of a work object (show/movie/anime). 0 without imdb.
static int lerObra(const char *oi, const char *of, CatItem *d, char *imdb,
                   size_t nImdb) {
  const char *ii, *ifim;
  imdb[0] = 0;
  js_texto_raiz_em(oi, of, "title", d->titulo, sizeof d->titulo);
  if (objetoRaiz(oi, of, "ids", &ii, &ifim))
    js_texto(ii, ifim, "imdb", imdb, nImdb);
  // An id that is not "tt..." is useless to anyone here: metahub, Cinemeta and the addons index by IMDb. Refusing it at read time avoids a card with no art.
  if (imdb[0] != 't' || imdb[1] != 't') { imdb[0] = 0; return 0; }
  { int ano = (int)js_num(oi, of, "year", 0.0);
    if (ano > 1800) snprintf(d->meta, sizeof d->meta, "%d", ano); }
  return 1;
}

// ------------------------------------------------------------ leitores puros

int simkl_ler_playback(const char *json, CatItem *dst, long long *ids, int max) {
  const char *p;
  int n = 0;
  if (!json || !dst) return 0;
  for (p = js_raiz_array(json); p && *p == '{' && n < max; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *oi, *of, *ei = NULL, *ef = NULL, *vi, *vf;
    CatItem *d = &dst[n];
    char imdb[24], quando[40] = "";
    int serie = 0, anime = 0;
    memset(d, 0, sizeof *d);
    if (objetoRaiz(p, f, "movie", &oi, &of)) serie = 0;
    else if (objetoRaiz(p, f, "show", &oi, &of)) serie = 1;
    else if (objetoRaiz(p, f, "anime", &oi, &of)) serie = anime = 1;
    else continue;
    if (!lerObra(oi, of, d, imdb, sizeof imdb)) continue;
    if (serie) {
      int t = 0, e = 0;
      if (!objetoRaiz(p, f, "episode", &ei, &ef)) continue;
      // ANIME ONLY WITH TVDB NUMBERING. The doc: "Anime episodes return both AniDB episode numbers (season, number) and TVDB numbers (tvdb_season, tvdb_number)". The rest of the app speaks TVDB; AniDB would put the card on the wrong episode, which is worse than not showing it.
      t = (int)js_num(ei, ef, "tvdb_season", -1.0);
      e = (int)js_num(ei, ef, "tvdb_number", 0.0);
      if (!anime && (t < 0 || e <= 0)) {
        t = (int)js_num(ei, ef, "season", -1.0);
        e = (int)js_num(ei, ef, "episode", 0.0);
        if (e <= 0) e = (int)js_num(ei, ef, "number", 0.0);
      }
      if (t < 0 || e <= 0) continue;
      d->temporada = t;
      d->episodio = e;
      js_texto_raiz_em(ei, ef, "title", d->nomeEpisodio, sizeof d->nomeEpisodio);
      snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", imdb, t, e);
      snprintf(d->tipo, sizeof d->tipo, "series");
    } else {
      snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
      snprintf(d->tipo, sizeof d->tipo, "movie");
    }
    // `progress` is a percentage as a float (0-100, "45.5"). The 1% to 90% limits are applied in montarContinuar, the same for all three sources.
    if (valorRaiz(p, f, "progress", &vi, &vf)) d->progresso = (int)atof(vi);
    if (d->progresso < ajustes_cw_minimo() || d->progresso >= ajustes_cw_concluido()) continue;
    if (js_texto_raiz_em(p, f, "paused_at", quando, sizeof quando))
      d->retomadoMs = js_ms_iso(quando);
    if (ids) {
      // The root "id" is that of the playback record: what DELETE /sync/playback/{id} asks for. The doc says "64bit integer": atof keeps an exact integer up to 2^53, and the Simkl id is far below that.
      ids[n] = valorRaiz(p, f, "id", &vi, &vf) ? (long long)atof(vi) : 0;
    }
    n++;
  }
  return n;
}

// Reuse the provider metadata cache; an unknown mapping opens the title only.
static int animeAbsoluto(const char *id, int absoluto, int *t, int *e) {
  char chave[64];
  MetaEpInfo ep;
  int ok;
  snprintf(chave, sizeof chave, "series/%s/%s", id, metaprov_idioma());
  char *corpo = fichameta_ler(chave, 6 * 3600);
  ok = metaep_buscar(corpo, 1, 1, &ep);
  // ponytail: repeated scans reuse provider ordering; index if long shows cost time.
  for (int i = 1; ok && i < absoluto; i++) {
    MetaEpInfo prox;
    ok = metaep_proximo(corpo, ep.temporada, ep.episodio, &prox) &&
         ((prox.temporada == ep.temporada && prox.episodio == ep.episodio + 1) ||
          (prox.temporada == ep.temporada + 1 && prox.episodio == 1));
    if (ok) ep = prox;
  }
  free(corpo);
  *t = ok ? ep.temporada : 0;
  *e = ok ? ep.episodio : 0;
  return ok;
}

int simkl_ler_assistindo(const char *json, CatItem *dst, int max) {
  // Simkl stores anime in a third type: /sync/all-items/anime/<state> returns the root "anime", and the inner object is also called "anime".
  static const char *vetores[] = { "shows", "anime" };
  static const char *chaves[]  = { "show", "anime" };
  const char *p;
  int n = 0, k, animeEntries = 0, animeKept = 0, foraEstado = 0;
  if (!json || !dst) return 0;
  // With nothing in "watching", Simkl replies `null` or `{}`: js_array returns NULL and the loop never starts.
  for (k = 0; k < 2; k++)
  for (p = js_array(json, NULL, vetores[k]); p && *p == '{';
       p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *oi, *of;
    CatItem *d;
    char imdb[24] = "", prox[16] = "", quando[40] = "";
    const char *reason = "missing next_to_watch";
    int t = 0, e = 0, absoluto = 0;
    if (k == 1) animeEntries++;
    // Casa (2026-12-14): a user reported "Plan to Watch" titles in Continue watching. The route asks for
    // "watching" only, but each entry also says its own status: whatever is not being watched stays out.
    { char estado[24] = "";
      if (js_texto_raiz_em(p, f, "status", estado, sizeof estado) && estado[0] && strcmp(estado, "watching")) {
        foraEstado++;
        reason = "status is not watching";
        goto watchingDropped;
      }
    }
    if (n >= max) { reason = "candidate limit"; goto watchingDropped; }
    d = &dst[n];
    memset(d, 0, sizeof *d);
    // Anime may return a bare absolute number, as a JSON number or string.
    if (!js_texto_raiz_em(p, f, "next_to_watch", prox, sizeof prox)) {
      const char *vi, *vf;
      if (k != 1 || !valorRaiz(p, f, "next_to_watch", &vi, &vf) ||
          *vi < '0' || *vi > '9') goto watchingDropped;
      while (vf > vi && (unsigned char)vf[-1] <= ' ') vf--;
      if (vf - vi >= (int)sizeof prox) goto watchingDropped;
      snprintf(prox, sizeof prox, "%.*s", (int)(vf - vi), vi);
    }
    reason = "invalid next_to_watch";
    if (sscanf(prox, "S%dE%d", &t, &e) != 2) {
      char *end;
      long number;
      if (k != 1) goto watchingDropped;
      const char *start = prox + (prox[0] == 'E');
      number = strtol(start, &end, 10);
      if (end == start || *end || number <= 0 || number > INT_MAX) goto watchingDropped;
      absoluto = e = (int)number;
    }
    if (t < 0 || e <= 0) goto watchingDropped;
    reason = "missing title object";
    // Casa (2026-12-15): per the Simkl docs, the anime entries of /sync/all-items hold their title under "show" (not "anime"):
    // keep the legacy "anime" key and fall back to the documented "show" one.
    if (!objetoRaiz(p, f, chaves[k], &oi, &of) &&
        !(k == 1 && objetoRaiz(p, f, "show", &oi, &of))) goto watchingDropped;
    if (!lerObra(oi, of, d, imdb, sizeof imdb)) {
      const char *ii, *ifim;
      long id;
      reason = "missing supported id";
      if (k != 1 || !objetoRaiz(oi, of, "ids", &ii, &ifim)) goto watchingDropped;
      id = (long)js_num(ii, ifim, "tmdb", 0);
      if (id > 0) snprintf(imdb, sizeof imdb, "tmdb:%ld", id);
      else {
        id = (long)js_num(ii, ifim, "simkl", 0);
        if (id <= 0) goto watchingDropped;
        snprintf(imdb, sizeof imdb, "simkl:%ld", id);
      }
    }
    { const char *ii, *ifim;
      if (objetoRaiz(oi, of, "ids", &ii, &ifim))
        d->tmdb = (long)js_num(ii, ifim, "tmdb", 0);
    }
    if (absoluto) animeAbsoluto(imdb, absoluto, &t, &e);
    d->temporada = t;
    d->episodio = e;
    d->progresso = 0;
    if (e > 0) snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", imdb, t, e);
    else snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
    snprintf(d->tipo, sizeof d->tipo, "series");
    // The timestamp for "next up" is that of the LAST WATCHED EPISODE, as in Trakt (ult[].quandoMs): that is what says when the person last touched this series.
    if (js_texto_raiz_em(p, f, "last_watched_at", quando, sizeof quando))
      d->retomadoMs = js_ms_iso(quando);
    n++;
    if (k == 1) {
      animeKept++;
      printf("[simkl] anime watching #%d id=%s next=%s: candidate (%s)\n",
             animeEntries, imdb, prox, e > 0 ? "episode mapped" : "title fallback");
    }
    continue;
watchingDropped:
    if (k == 1)
      printf("[simkl] anime watching #%d: dropped (%s)\n", animeEntries, reason);
  }
  if (foraEstado) printf("[simkl] watching: %d entries dropped (status is not watching)\n", foraEstado);
  printf("[simkl] anime watching: %d entries, %d candidates, %d dropped\n",
         animeEntries, animeKept, animeEntries - animeKept);
  return n;
}

int simkl_ler_plantowatch(const char *json, int serie, CatItem *dst, int max) {
  static const char *vetores[] = { "movies", "shows", "anime" };
  static const char *chaves[]  = { "movie", "show", "anime" };
  const char *p;
  int n = 0, k;
  if (!json || !dst) return 0;
  for (k = serie ? 1 : 0; k < (serie ? 3 : 1) && n < max; k++)
  for (p = js_array(json, NULL, vetores[k]); p && *p == '{' && n < max;
       p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *oi, *of;
    CatItem *d = &dst[n];
    char imdb[24];
    memset(d, 0, sizeof *d);
    // Casa (2026-12-15): anime entries keep the title object under "show" (Simkl docs), so accept both keys.
    if (!objetoRaiz(p, f, chaves[k], &oi, &of) &&
        !(k == 2 && objetoRaiz(p, f, "show", &oi, &of))) continue;
    if (!lerObra(oi, of, d, imdb, sizeof imdb)) continue;
    snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
    snprintf(d->tipo, sizeof d->tipo, "%s", serie ? "series" : "movie");
    d->naLista = 1;
    d->listaFontes = 1u << AJ_SALVOS_SIMKL;
    // The same finish as trakt_lista: deterministic art by IMDb, with no GET per item, and the usual genre for the poster caption.
    arte_metahub_preencher(d);
    snprintf(d->genero, sizeof d->genero, "%s",
             i18n(serie ? "Programa de TV" : "Filme"));
    n++;
  }
  return n;
}

static int imdbValido(const char *s) {
  int i;
  if (!s || s[0] != 't' || s[1] != 't' || !s[2]) return 0;
  for (i = 2; s[i] && s[i] != ':'; i++) if (s[i] < '0' || s[i] > '9') return 0;
  return i < 20;
}

int simkl_corpo_lista(char *dst, size_t tam, const char *imdb,
                      const char *tipo, int adicionar) {
  char id[24];
  const char *dp;
  size_t k;
  int w;
  if (!dst || !tam || !imdbValido(imdb)) return 0;
  dp = strchr(imdb, ':');
  k = dp ? (size_t)(dp - imdb) : strlen(imdb);
  if (k >= sizeof id) return 0;
  memcpy(id, imdb, k); id[k] = 0;
  // Movies and series in separate arrays, as in Trakt: an IMDb id resolved in the wrong scope matches another title, or none. Anime goes into "shows": the add-to-list and history/remove docs accept both there.
  w = snprintf(dst, tam,
               adicionar ? "{\"%s\":[{\"to\":\"plantowatch\",\"ids\":{\"imdb\":\"%s\"}}]}"
                         : "{\"%s\":[{\"ids\":{\"imdb\":\"%s\"}}]}",
               (tipo && !strcmp(tipo, "series")) ? "shows" : "movies", id);
  return w > 0 && (size_t)w < tam;
}

const char *simkl_rota_lista(int adicionar) {
  return adicionar ? "/sync/add-to-list" : "/sync/history/remove";
}

// ------------------------------------------------------------ history (watched)
//
// Bodies for /sync/history and /sync/history/remove. See simkl.h for the routes and the source; here only the assembly, which is pure, so the test can check text against text.

// Appends with snprintf and reports whether it fit. `*u` advances; if it overflows, the whole body is refused (0) instead of going out cut off: half a JSON the server reads as 400, or worse, as another title.
static int anexar(char *dst, size_t tam, size_t *u, const char *fmt, int a, int b) {
  int w;
  if (*u >= tam) return 0;
  w = snprintf(dst + *u, tam - *u, fmt, a, b);
  if (w < 0 || (size_t)w >= tam - *u) return 0;
  *u += (size_t)w;
  return 1;
}

static int baseImdb(const char *imdb, char *id, size_t tam) {
  size_t k;
  if (!imdbValido(imdb)) return 0;
  k = strcspn(imdb, ":");
  if (k >= tam) return 0;
  memcpy(id, imdb, k); id[k] = 0;
  return 1;
}

int simkl_corpo_historico_eps(char *dst, size_t tam, const char *imdb,
                              const VistoPar *pares, int qtd) {
  char id[24], feita[SMK_LOTE_MAX];
  size_t u = 0;
  int i, j, prim = 1;
  if (!dst || !tam || !pares || qtd < 1 || !baseImdb(imdb, id, sizeof id)) return 0;
  if (qtd > SMK_LOTE_MAX) qtd = SMK_LOTE_MAX;
  memset(feita, 0, sizeof feita);
  { int w = snprintf(dst, tam, "{\"shows\":[{\"ids\":{\"imdb\":\"%s\"},\"seasons\":[", id);
    if (w < 0 || (size_t)w >= tam) return 0;
    u = (size_t)w; }
  // GROUPS BY SEASON without assuming order, like trakt_episodios_marcar: the "up to here" batch crosses seasons and each one must appear ONCE. Without watched_at: the doc says the server uses the time of the request.
  for (i = 0; i < qtd; i++) {
    int primEp = 1;
    if (feita[i]) continue;
    if (!anexar(dst, tam, &u, prim ? "{\"number\":%d,\"episodes\":[" : ",{\"number\":%d,\"episodes\":[",
                pares[i].temporada, 0)) return 0;
    prim = 0;
    for (j = i; j < qtd; j++) {
      if (feita[j] || pares[j].temporada != pares[i].temporada) continue;
      feita[j] = 1;
      if (!anexar(dst, tam, &u, primEp ? "{\"number\":%d}" : ",{\"number\":%d}",
                  pares[j].episodio, 0)) return 0;
      primEp = 0;
    }
    if (!anexar(dst, tam, &u, "]}", 0, 0)) return 0;
  }
  return anexar(dst, tam, &u, "]}]}", 0, 0);
}

int simkl_corpo_historico_titulo(char *dst, size_t tam, const char *imdb,
                                 const char *tipo, const int *temporadas,
                                 int nt, int visto) {
  char id[24];
  size_t u = 0;
  int i, serie = tipo && !strcmp(tipo, "series");
  if (!dst || !tam || !baseImdb(imdb, id, sizeof id)) return 0;
  if (!serie || visto) {
    // Movie (both directions) and a marked series: the object with ids only. For a series, the mark-as-watched guide: "Drop both seasons and episodes" marks every episode.
    int w = snprintf(dst, tam, "{\"%s\":[{\"ids\":{\"imdb\":\"%s\"}}]}",
                     serie ? "shows" : "movies", id);
    return w > 0 && (size_t)w < tam;
  }
  // UNMARKING A SERIES WITHOUT SEASONS DELETES THE SERIES FROM THE SIMKL LIBRARY (warning on the remove-from-history page). With the season list, each entry without `episodes` is expanded by the server and the series stays in the library. With no known season there is no safe body: 0, and nothing is sent.
  if (!temporadas || nt < 1) return 0;
  { int w = snprintf(dst, tam, "{\"shows\":[{\"ids\":{\"imdb\":\"%s\"},\"seasons\":[", id);
    if (w < 0 || (size_t)w >= tam) return 0;
    u = (size_t)w; }
  for (i = 0; i < nt; i++)
    if (!anexar(dst, tam, &u, i ? ",{\"number\":%d}" : "{\"number\":%d}", temporadas[i], 0))
      return 0;
  return anexar(dst, tam, &u, "]}]}", 0, 0);
}

const char *simkl_rota_historico(int visto) {
  return visto ? "/sync/history" : "/sync/history/remove";
}

// ------------------------------------------------------------ transporte

// One request to the api. `consulta` goes AFTER the three mandatory parameters. `metodo`: 'G' GET, 'P' POST, 'D' DELETE. The token goes only in the header, and nothing here prints the URL: the client_id is not a secret, but the app's habit is to log only the path (see rede_url_publica).
static char *pedirComToken(char metodo, const char *caminho, const char *consulta,
                           const char *corpo, int *st, const char *tk) {
  char url[640], cid[200], nome[120], aut[1100];
  const char *cab[4];   // Casa (2026-12-14): +1 for the User-Agent Simkl asks for in api-rules
  char *r;
  *st = 0;
  if (!tk[0] || !nuvem_simkl_cliente()[0]) return NULL;
  nuvem_url_escapar(nuvem_simkl_cliente(), cid, sizeof cid);
  nuvem_url_escapar(nuvem_simkl_app()[0] ? nuvem_simkl_app() : "nuvio", nome, sizeof nome);
  snprintf(url, sizeof url, "%s%s?client_id=%s&app-name=%s&app-version=1.0.1%s%s",
           SMK_API, caminho, cid, nome, consulta ? "&" : "", consulta ? consulta : "");
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", tk);
  cab[0] = aut;
  cab[1] = "Accept: application/json";
  cab[2] = SMK_USER_AGENT;
  cab[3] = NULL;
  if (metodo == 'P')      r = rede_postar_st(url, 20, cab, corpo ? corpo : "", st);
  else if (metodo == 'D') r = rede_apagar(url, 20, cab, st);
  else                    r = provedorBaixarSt(url, 25, cab, st);
  return r;
}

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static uint64_t cacheGeracao = 1;
typedef SimklDestino SmkPedido;
static SmkPedido pedidoCapturar(void) {
  SmkPedido p = {0}; p.sessao = nv_perfil_sessao_ler();
  if (!nv_perfil_sessao_travar(p.sessao)) return p;
  const char *token = simklauth_token();
  if (token && *token && nuvem_simkl_cliente()[0]) {
    snprintf(p.aut, sizeof p.aut, "Authorization: Bearer %s", token);
    nuvem_url_escapar(nuvem_simkl_cliente(), p.cid, sizeof p.cid);
    nuvem_url_escapar(nuvem_simkl_app()[0] ? nuvem_simkl_app() : "nuvio", p.nome, sizeof p.nome);
  }
  pthread_mutex_lock(&trava); p.geracao = cacheGeracao; pthread_mutex_unlock(&trava);
  nv_perfil_sessao_destravar();
  return p;
}
// Profile opening first, private state second; neither lock crosses HTTP.
static int pedidoTravar(SmkPedido p) {
  if (!nv_perfil_sessao_travar(p.sessao)) return 0;
  pthread_mutex_lock(&trava);
  if (p.geracao != cacheGeracao) {
    pthread_mutex_unlock(&trava); nv_perfil_sessao_destravar(); return 0;
  }
  return 1;
}
static void pedidoDestravar(void) { pthread_mutex_unlock(&trava); nv_perfil_sessao_destravar(); }
static int pedidoAtual(SmkPedido p) {
  if (!pedidoTravar(p)) return 0;
  pedidoDestravar(); return 1;
}

// Casa (2026-12-16): read pause after a 429. On the TV Simkl answered 429 to every read from 02:04 on and the app
// kept asking every 2-3 minutes (activities, playback, watching, anime, ratings), which only keeps the limit alive.
// While the pause is open no GET leaves (callers see a failed read, st 429); it starts at 5 min, doubles up to
// 60 min, and any 2xx read closes it. Writes (history, scrobble) are not held here; scrobble has its own window.
#define SMK_PAUSA_MIN_MS (5ULL * 60ULL * 1000ULL)
#define SMK_PAUSA_MAX_MS (60ULL * 60ULL * 1000ULL)
static unsigned long long agoraMs(void);
static unsigned long long smkPausaAte, smkPausaMs;
static pthread_mutex_t smkPausaTrava = PTHREAD_MUTEX_INITIALIZER;
static int smkPausaAberta(void) {
  unsigned long long ag = agoraMs();
  int aberta;
  pthread_mutex_lock(&smkPausaTrava); aberta = ag < smkPausaAte; pthread_mutex_unlock(&smkPausaTrava);
  return aberta;
}
static void smkPausaNotar(int st) {
  pthread_mutex_lock(&smkPausaTrava);
  if (st == 429) {
    smkPausaMs = smkPausaMs ? smkPausaMs * 2 : SMK_PAUSA_MIN_MS;
    if (smkPausaMs > SMK_PAUSA_MAX_MS) smkPausaMs = SMK_PAUSA_MAX_MS;
    smkPausaAte = agoraMs() + smkPausaMs;
    printf("[simkl] HTTP 429: reads paused for %llu min\n", smkPausaMs / 60000ULL);
    fflush(stdout);
  } else if (st >= 200 && st < 300) {
    smkPausaMs = 0; smkPausaAte = 0;
  }
  pthread_mutex_unlock(&smkPausaTrava);
}

static char *pedir(SmkPedido pedido, char metodo, const char *caminho, const char *consulta,
                   const char *corpo, int *st) {
  char url[640];
  const char *cab[4];   // Casa (2026-12-14): +1 for the User-Agent
  char *r;
  *st = 0;
  if (!pedido.aut[0] || (metodo == 'G' && !pedidoAtual(pedido))) return NULL;
  if (metodo == 'G' && smkPausaAberta()) { *st = 429; return NULL; }   // Casa (2026-12-16): see smkPausaNotar
  snprintf(url, sizeof url, "%s%s?client_id=%s&app-name=%s&app-version=1.0.1%s%s",
           SMK_API, caminho, pedido.cid, pedido.nome, consulta ? "&" : "", consulta ? consulta : "");
  cab[0] = pedido.aut;
  cab[1] = "Accept: application/json";
  cab[2] = SMK_USER_AGENT;   // Casa (2026-12-14): api-rules asks every request to name the app
  cab[3] = NULL;
  if (metodo == 'P')      r = rede_postar_st(url, 20, cab, corpo ? corpo : "", st);
  else if (metodo == 'D') r = rede_apagar(url, 20, cab, st);
  else {
    int next = -1;
    r = provedorGet(url, 25, cab, st, &next, 1);
    smkPausaNotar(*st);   // Casa (2026-12-16)
    // Simkl normally returns all items. Follow explicit pagination if present.
    if (r && strstr(caminho, "/plantowatch")) {
      char *all = r;
      int page = 1;
      while (next > page && page < 64 && pedidoAtual(pedido)) {
        char paged[720]; page = next;
        snprintf(paged, sizeof paged, "%s&page=%d&limit=500", url, page);
        char *part = provedorGet(paged, 25, cab, st, &next, page);
        char *a = strchr(all, '['), *b = part ? strchr(part, '[') : NULL;
        if (!a || !b || *st < 200 || *st >= 300) { free(all); free(part); return NULL; }
        const char *ae = js_fim(a), *be = js_fim(b);
        if (ae <= a + 1 || ae[-1] != ']' || be <= b + 1 || be[-1] != ']') {
          free(all); free(part); return NULL;
        }
        size_t prefix = (size_t)(ae - all - 1), items = (size_t)(be - b - 2);
        size_t suffix = strlen(ae - 1);
        int comma = prefix > (size_t)(a - all + 1) && items > 0;
        if (prefix + items + suffix + 2 > REDE_CORPO_MAXIMO) { free(all); free(part); return NULL; }
        char *joined = malloc(prefix + items + suffix + 2);
        if (!joined) { free(all); free(part); return NULL; }
        memcpy(joined, all, prefix);
        if (comma) joined[prefix++] = ',';
        memcpy(joined + prefix, b + 1, items);
        strcpy(joined + prefix + items, ae - 1);
        free(all); free(part); all = joined;
      }
      if (next > page) { free(all); return NULL; }
      r = all;
    }
  }
  return r;
}

static char *pegar(SmkPedido pedido, const char *caminho, const char *consulta, int *st) {
  char *r = pedir(pedido, 'G', caminho, consulta, NULL, st);
  if (r && (*st < 200 || *st >= 300 || !pedidoAtual(pedido))) {
    printf("[simkl] %s -> HTTP %d\n", caminho, *st);
    fflush(stdout);
    // Casa (2026-12-14): a 401 on a V2 token usually means it expired; ask simklauth_passo to renew it (no network
    // here, no unlinking: the next sync goes out with the new token). A V1 token has nothing to renew with.
    if (*st == 401) simklauth_renovar_apos_401(simklauth_credencial_copiar(NULL, 0));
    free(r);
    return NULL;
  }
  return r;
}

// ------------------------------------------------------------ perfil e stats

static int perfilNoMes(const char *iso, const struct tm *mes, int *dia) {
  long long ms;
  time_t s;
  struct tm local;
  if (!iso || !(ms = js_ms_iso(iso))) return 0;
  s = (time_t)(ms / 1000);
  localtime_r(&s, &local);
  if (local.tm_year != mes->tm_year || local.tm_mon != mes->tm_mon) return 0;
  if (dia) *dia = local.tm_mday;
  return 1;
}

// Each work is aggregated before competing for the four slots, as in Trakt.
static void perfilDestaque(PerfilDados *d, const PerfilDestaque *r) {
  int i = 0, n;
  if (!r->plays || !imdbValido(r->id)) return;
  while (i < d->nDestaques && d->destaques[i].plays >= r->plays) i++;
  if (i >= PERFIL_MAX_DESTAQUES) return;
  n = d->nDestaques;
  if (n < PERFIL_MAX_DESTAQUES) d->nDestaques++;
  else n--;
  for (; n > i; n--) d->destaques[n] = d->destaques[n - 1];
  d->destaques[i] = *r;
}

static void perfilSomar(PerfilDados *d, const struct tm *mes, const char *quando,
                        PerfilDestaque *r, int runtime,
                        int filme, int temporada, int episodio) {
  int dia = 0;
  if (!perfilNoMes(quando, mes, &dia)) return;
  d->plays++;
  if (filme) d->filmes++; else d->episodios++;
  if (runtime > 0) d->minutos += runtime;
  if (dia >= 1 && dia <= PERFIL_MAX_DIAS) d->atividade[dia - 1]++;
  r->plays++;
  if (runtime > 0) r->minutos += runtime;
  if (filme) snprintf(r->detalhe, sizeof r->detalhe, "Filme");
  else if (temporada > 0 && episodio > 0)
    snprintf(r->detalhe, sizeof r->detalhe, i18n("T%dE%d"), temporada, episodio);
}

static void perfilLerTipo(const char *json, const char *lista, int filme,
                          PerfilDados *d, const struct tm *mes) {
  const char *p;
  for (p = js_array(json, NULL, lista); p && *p == '{'; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *obra, *obraFim, *ids, *idsFim;
    char titulo[128] = "", imdb[24] = "", quando[48] = "";
    int runtime;
    PerfilDestaque r = {0};
    if (!objetoRaiz(p, f, filme ? "movie" : !strcmp(lista, "anime") ? "anime" : "show", &obra, &obraFim)) continue;
    js_texto_raiz_em(obra, obraFim, "title", titulo, sizeof titulo);
    runtime = (int)js_num(obra, obraFim, "runtime", 0);
    if (objetoRaiz(obra, obraFim, "ids", &ids, &idsFim))
      js_texto(ids, idsFim, "imdb", imdb, sizeof imdb);
    if (imdbValido(imdb)) {
      snprintf(r.id, sizeof r.id, "%s", imdb);
      snprintf(r.titulo, sizeof r.titulo, "%s", titulo[0] ? titulo : imdb);
      snprintf(r.poster, sizeof r.poster, "https://images.metahub.space/poster/medium/%s/img", imdb);
      snprintf(r.backdrop, sizeof r.backdrop, "https://images.metahub.space/background/medium/%s/img", imdb);
    }
    if (filme) {
      js_texto_raiz_em(p, f, "last_watched_at", quando, sizeof quando);
      perfilSomar(d, mes, quando, &r, runtime, 1, 0, 0);
    } else {
      const char *s;
      for (s = js_array(p, f, "seasons"); s && *s == '{'; s = js_prox(js_fim(s))) {
        const char *sf = js_fim(s), *e;
        int temporada = (int)js_num(s, sf, "number", 0);
        for (e = js_array(s, sf, "episodes"); e && *e == '{'; e = js_prox(js_fim(e))) {
          const char *ef = js_fim(e);
          int episodio = (int)js_num(e, ef, "number", 0);
          int duracao = (int)js_num(e, ef, "runtime", runtime);
          quando[0] = 0;
          js_texto_raiz_em(e, ef, "watched_at", quando, sizeof quando);
          perfilSomar(d, mes, quando, &r, duracao, 0, temporada, episodio);
        }
      }
    }
    perfilDestaque(d, &r);
  }
}

// {} e a resposta vazia. Erro HTTP/HTML/JSON cortado nao e ausencia de plays.
static int perfilHistoricoValido(const char *json) {
  const char *fim, *p, *v, *vf;
  int listas = 0;
  static const char *tipos[] = { "movies", "shows", "anime" };
  if (!json) return 0;
  while (*json && (unsigned char)*json <= ' ') json++;
  if (*json != '{') return 0;
  fim = js_fim(json);
  if (fim <= json + 1 || fim[-1] != '}') return 0;
  for (p = fim; *p && (unsigned char)*p <= ' '; p++) ;
  if (*p || valorRaiz(json, fim, "error", &v, &vf)) return 0;
  p = json + 1;
  while (p < fim && (unsigned char)*p <= ' ') p++;
  if (*p == '}') return 1;
  for (int i = 0; i < 3; i++) if (valorRaiz(json, fim, tipos[i], &v, &vf)) {
    if (*v != '[' || vf > fim || vf <= v + 1 || vf[-1] != ']') return 0;
    listas++;
  }
  return listas != 0;
}

int simkl_perfil_ler(const char *settings, const char *itens,
                     PerfilDados *d, time_t agora) {
  const char *u, *uf;
  struct tm mes, primeiro;
  int dias;
  static const char *meses[] = { "Janeiro", "Fevereiro", "Março", "Abril", "Maio", "Junho",
                                 "Julho", "Agosto", "Setembro", "Outubro", "Novembro", "Dezembro" };
  if (!d || !perfilHistoricoValido(itens)) return 0;
  memset(d, 0, sizeof *d);
  localtime_r(&agora, &mes);
  snprintf(d->periodo, sizeof d->periodo, "%s %d", i18n(meses[mes.tm_mon]), mes.tm_year + 1900);
  if (settings && objetoRaiz(settings, NULL, "user", &u, &uf)) {
    js_texto_raiz_em(u, uf, "name", d->nome, sizeof d->nome);
    js_texto_raiz_em(u, uf, "avatar", d->avatar, sizeof d->avatar);
  }
  if (itens) {
    perfilLerTipo(itens, "movies", 1, d, &mes);
    perfilLerTipo(itens, "shows", 0, d, &mes);
    perfilLerTipo(itens, "anime", 0, d, &mes);
  }
  dias = 31;
  if (mes.tm_mon == 1) dias = ((mes.tm_year + 1900) % 4 == 0) ? 29 : 28;
  else if (mes.tm_mon == 3 || mes.tm_mon == 5 || mes.tm_mon == 8 || mes.tm_mon == 10) dias = 30;
  d->nDias = dias;
  primeiro = mes; primeiro.tm_mday = 1; primeiro.tm_hour = primeiro.tm_min = primeiro.tm_sec = 0;
  primeiro.tm_isdst = -1; mktime(&primeiro); d->primeiroDiaSemana = primeiro.tm_wday;
  for (int i = 0; i < d->nDias; i++) if (d->atividade[i]) d->diasAtivosMes++;
  for (int i = mes.tm_mday - 1; i >= 0 && i < d->nDias; i--) {
    if (!d->atividade[i]) break;
    d->streakAtual++;
  }
  d->parcial = 1;
  snprintf(d->aviso, sizeof d->aviso,
           "Resumo mensal do histórico disponível no Simkl.");
  return 1;
}

int simkl_perfil(PerfilDados *d) {
  char inicio[48], consulta[256], tk[1024];
  unsigned long long credencial;
  char *settings = NULL, *itens = NULL;
  time_t agora = time(NULL), limite;
  struct tm primeiro, utc;
  int st = 0, ok;
  if (!d) return 0;
  credencial = simklauth_credencial_copiar(tk, sizeof tk);
  if (!tk[0]) return 0;
  settings = pedirComToken('G', "/users/settings", NULL, NULL, &st, tk);
  if (st < 200 || st >= 300) { free(settings); settings = NULL; }
  localtime_r(&agora, &primeiro);
  primeiro.tm_mday = 1; primeiro.tm_hour = primeiro.tm_min = primeiro.tm_sec = 0; primeiro.tm_isdst = -1;
  limite = mktime(&primeiro); gmtime_r(&limite, &utc);
  strftime(inicio, sizeof inicio, "%Y-%m-%dT%H:%M:%SZ", &utc);
  snprintf(consulta, sizeof consulta,
           "date_from=%s&extended=full&include_all_episodes=original&episode_watched_at=yes", inicio);
  itens = pedirComToken('G', "/sync/all-items/all/all", consulta, NULL, &st, tk);
  memset(tk, 0, sizeof tk);
  ok = st >= 200 && st < 300 && credencial == simklauth_credencial_copiar(NULL, 0) &&
       simkl_perfil_ler(settings, itens, d, agora);
  free(settings); free(itens);
  return ok;
}

// Cheap signature of a body (FNV-1a). 0 = no body.
static unsigned long assinar(const char *s) {
  unsigned long h = 1469598103UL;
  if (!s || !*s) return 0;
  for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619UL;
  return h ? h : 1;
}

// ------------------------------------------------------------ estado

static volatile int listaEstado;
static int listaFioVivo;
static uint64_t listaSessao;

// Playback records from the last read (composite key -> id), for the DELETE, and the "tt:S:E" ids that are "next up". Side tables for the same reason as trakt.c: sizeof(CatItem) is the header of the on-disk cache.
static struct { char chave[28]; long long id; } play[SMK_PLAY_MAX];
static int nPlay;
static char proxIds[SMK_PLAY_MAX][28];
static int nProx;
// Known Plan to Watch: what the last read brought, plus what the "+" put here after it. It is only the guard for the "-" (see simkl.h).
static char ptw[SMK_PTW_MAX][24];
static int nPtw;

// CACHE VIA /sync/activities. The doc is explicit: "For continuous sync, do NOT call /sync/all-items on a timer", and it threatens to suspend the client_id. The simplest rule here that complies: the activities body is stored by signature; the same as the last read means nothing changed in any list, and the stored bodies stay valid. The activities cost one small GET per cycle, which is what the doc calls "the cheapest call in the API". It does not use date_from: the lists read here (watching, plantowatch) are small, and the incremental approach would mean storing and merging state between startups.
static unsigned long assCw, assPtw;
// Casa (2026-12-15): watched history state (fioVistos, below).
static unsigned long assVistos;      // activities signature of the last history applied (0 = never, or to redo)
static char vistosDesde[32];         // date_from of the next delta; empty = the next read is the full baseline
static int vistosFioVivo;
static char *corpoPlay, *corpoAssist, *corpoAssistAnime,
            *corpoPtwFilmes, *corpoPtwSeries, *corpoPtwAnime;

// Casa (2026-12-14): ratings read from the account, waiting for the main thread (see simkl_notas_pegar).
static SimklNota *notasPronto;
static int nNotasPronto, notasFioVivo;

static void trocar(char **dst, char *novo) { free(*dst); *dst = novo; }

static void scrobbleZerar(void);

void simkl_esquecer(void) {
  scrobbleZerar();
  // Casa (2026-12-16): a new link or profile gets one fresh try; a 429 reopens the pause at once
  pthread_mutex_lock(&smkPausaTrava); smkPausaMs = 0; smkPausaAte = 0; pthread_mutex_unlock(&smkPausaTrava);
  pthread_mutex_lock(&trava);
  if (!++cacheGeracao) ++cacheGeracao;
  listaFioVivo = 0;
  __atomic_store_n(&listaEstado, SMK_OP_NENHUMA, __ATOMIC_RELEASE);
  nPlay = nProx = nPtw = 0;
  assCw = assPtw = 0;
  assVistos = 0; vistosDesde[0] = 0; vistosFioVivo = 0;   // Casa (2026-12-15): new link or profile = new baseline
  trocar(&corpoPlay, NULL); trocar(&corpoAssist, NULL);
  trocar(&corpoAssistAnime, NULL);
  trocar(&corpoPtwFilmes, NULL); trocar(&corpoPtwSeries, NULL);
  trocar(&corpoPtwAnime, NULL);
  free(notasPronto); notasPronto = NULL; nNotasPronto = 0;   // Casa (2026-12-14): a batch of the old account is dropped
  pthread_mutex_unlock(&trava);
}

void simkl_abrir_sessao(void) { simkl_esquecer(); }

static unsigned long atividades(SmkPedido pedido) {
  int st = 0;
  char *r = pegar(pedido, "/sync/activities", NULL, &st);
  unsigned long h = assinar(r);
  free(r);
  return h;
}

int simkl_e_a_seguir(const char *id) {
  int i, sim = 0;
  if (!id) return 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < nProx && !sim; i++) sim = !strcmp(proxIds[i], id);
  pthread_mutex_unlock(&trava);
  return sim;
}

static int mesmaSerie(const char *a, const char *b) {
  size_t la = idbase_len(a), lb = idbase_len(b);
  return la == lb && !strncmp(a, b, la);
}

// ------------------------------------------------------------ watched history coming IN
//
// Casa (2026-12-15): issue #8 (Tsarinkov): "I logged into my simkl account, but none of the movies, TV shows or
// episodes I've watched are marked as watched". Simkl only fed the resume row, the Plan to Watch and the ratings:
// nothing ever read WHAT WAS WATCHED, so the poster seal, the detail's eye and the episode ticks only knew Trakt and
// the Nuvio account. (Legacy has the same gap.) Now the history comes in like Trakt's:
//   - films: GET /sync/all-items/movies/completed -> the title history (cat_historico), as /sync/watched/movies;
//   - episodes: GET /sync/all-items/shows?extended=full&include_all_episodes=yes&episode_watched_at=yes -> the episode
//     map through vistoep_fonte, so the person's unmarks still win (vistonao.h).
// api.simkl.org/guides/sync: the full pull is the one-time "Phase 1" baseline (once per link and session here); every
// later read is a delta with date_from, and only when /sync/activities changed (the same signature the resume row
// already pays for). include_all_episodes=yes and not =original: a show marked complete in one action has no real
// episode rows, and =original would leave it unticked. Anime stays out: Simkl numbers it by absolute episode or
// AniDB season, and a wrong tick is worse than none.
extern int vistoep_fonte(const char *, int, int, int, long long, VistoFonte *) NV_PERFIL_OPCIONAL;
extern void cat_historico_definir_id(const char *, const char *, int) NV_PERFIL_OPCIONAL;

int simkl_ler_vistos(const char *json, int filmes, SimklVistoFn fn, void *u) {
  const char *raiz, *fim, *p, *v, *vf;
  int obras = 0;
  if (!json) return -1;
  for (raiz = json; *raiz && (unsigned char)*raiz <= ' '; raiz++) {}
  // An empty library comes back as {} (or [] / null on some routes); an HTML page or a cut body is a failure.
  if (!strncmp(raiz, "null", 4)) return 0;
  if (*raiz == '[') {
    const char *q = raiz + 1;
    while (*q && (unsigned char)*q <= ' ') q++;
    return *q == ']' ? 0 : -1;
  }
  if (*raiz != '{') return -1;
  fim = js_fim(raiz);
  if (fim <= raiz + 1 || fim[-1] != '}' || valorRaiz(raiz, fim, "error", &v, &vf)) return -1;
  if (!valorRaiz(raiz, fim, filmes ? "movies" : "shows", &v, &vf)) return 0;
  if (*v != '[' || vf <= v + 1 || vf[-1] != ']') return -1;
  for (p = js_array(raiz, fim, filmes ? "movies" : "shows"); p && *p == '{' && p < vf; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *oi, *of, *ii, *ifim, *t;
    char imdb[24] = "", quando[48] = "";
    obras++;
    if (!objetoRaiz(p, f, filmes ? "movie" : "show", &oi, &of)) continue;
    if (objetoRaiz(oi, of, "ids", &ii, &ifim)) js_texto(ii, ifim, "imdb", imdb, sizeof imdb);
    if (!imdbValido(imdb)) continue;
    if (filmes) {
      // The route already filters "completed"; the check keeps a status-less reply from marking a plan-to-watch.
      char estado[24] = "";
      js_texto_raiz_em(p, f, "status", estado, sizeof estado);
      if (estado[0] && strcmp(estado, "completed")) continue;
      js_texto_raiz_em(p, f, "last_watched_at", quando, sizeof quando);
      fn(u, imdb, 0, 0, quando[0] ? js_ms_iso(quando) : 0);
      continue;
    }
    for (t = js_array(p, f, "seasons"); t && *t == '{'; t = js_prox(js_fim(t))) {
      const char *tf = js_fim(t), *e;
      int temporada = (int)js_num(t, tf, "number", -1);
      if (temporada < 0) continue;
      for (e = js_array(t, tf, "episodes"); e && *e == '{'; e = js_prox(js_fim(e))) {
        const char *ef = js_fim(e);
        int episodio = (int)js_num(e, ef, "number", 0);
        if (episodio <= 0) continue;
        quando[0] = 0;
        js_texto_raiz_em(e, ef, "watched_at", quando, sizeof quando);
        fn(u, imdb, temporada, episodio, quando[0] ? js_ms_iso(quando) : 0);
      }
    }
  }
  return obras;
}

typedef struct { SmkPedido pedido; unsigned long h; char desde[32]; int perfil; } SmkVistos;
typedef struct { int filmes, episodios; VistoFonte f; } SmkVistosConta;
// The read is collected first and applied in slices: vistoep_fonte scans its map and asks the unmark judge for each
// episode, and a big library under the profile lock and this module's lock (which the Home takes in simkl_e_a_seguir)
// would freeze the screen for seconds on the Mi Box.
typedef struct { char imdb[24]; short t, e; long long ms; } SmkVisto;
typedef struct { SmkVisto *v; int n, cap, cheio; } SmkVistosLista;
#define SMK_VISTOS_MAX 60000
#define SMK_VISTOS_FATIA 300

static void vistoGuardar(void *u, const char *imdb, int temporada, int episodio, long long ms) {
  SmkVistosLista *l = u;
  if (l->n == l->cap) {
    // Casa (2026-12-18): the doubling stopped at 32768 (65536 > max); the last step now lands on the max itself.
    int cap = l->cap ? l->cap * 2 : 1024;
    void *novo;
    if (cap > SMK_VISTOS_MAX) cap = SMK_VISTOS_MAX;
    if (cap <= l->cap || !(novo = realloc(l->v, sizeof *l->v * (size_t)cap))) { l->cheio = 1; return; }
    l->v = novo; l->cap = cap;
  }
  snprintf(l->v[l->n].imdb, sizeof l->v[0].imdb, "%s", imdb);
  l->v[l->n].t = (short)temporada; l->v[l->n].e = (short)episodio; l->v[l->n].ms = ms;
  l->n++;
}

// An answer that says "nothing": 2xx with no body, or {} / [] / null / {"movies":null}. Not a failure.
static int corpoVazio(const char *r, int st, int filmes) {
  const char *p, *v, *vf;
  if (st < 200 || st >= 300) return 0;
  if (!r) return 1;
  for (p = r; *p && (unsigned char)*p <= ' '; p++) {}
  if (!*p) return 1;
  if (*p == '{') {
    const char *fim = js_fim(p);
    if (valorRaiz(p, fim, filmes ? "movies" : "shows", &v, &vf) && !strncmp(v, "null", 4)) return 1;
  }
  return 0;
}

// One list: GET, read into `l`. Returns works read (>= 0) or -1.
static int vistosLer(SmkPedido pedido, const char *rota, const char *consulta, int filmes, SmkVistosLista *l) {
  int st = 0, n;
  char *r = pedir(pedido, 'G', rota, consulta, NULL, &st);
  if (corpoVazio(r, st, filmes)) { free(r); return 0; }
  n = r && st >= 200 && st < 300 ? simkl_ler_vistos(r, filmes, vistoGuardar, l) : -1;
  if (n < 0) printf("[simkl] %s -> HTTP %d, %s\n", rota, st, r ? "corpo invalido" : "sem resposta");
  if (st == 401) simklauth_renovar_apos_401(simklauth_credencial_copiar(NULL, 0));
  free(r);
  return n;
}

// Casa (2026-12-16): watched-history cache between app starts. Simkl's api rules ask for date_from after the first
// read; without it every app start downloaded the whole library (on the TV: 93 movies and 4035 episodes), and a
// night of restarts got the app a 429 that lasted hours (the docs warn that a client_id doing this can be suspended).
// The marks themselves only live in memory (vistoep.c), so a delta alone would lose them: the file keeps what the
// last good read applied, a start re-applies it and asks only for what changed since. Keyed by profile and by a
// signature of the link's Authorization header (a new account or a renewed token = one full read again), and redone
// whole every 7 days because date_from does not report removals. One line of header, then "id season episode ms".
#define SMK_CACHE_DIAS 7
static void cacheNome(char *dst, size_t tam, int perfil) { snprintf(dst, tam, "simkl-vistos-p%d.txt", perfil > 0 ? perfil : 1); }
// 1 = cache valid for this link: entries go into `l`, its date_from into `desde`, its baseline time into `base`.
static int isoValido(const char *d) {   // YYYY-MM-DDTHH:MM:SSZ
  static const char m[] = "dddd-dd-ddTdd:dd:ddZ";
  int i;
  for (i = 0; m[i]; i++)
    if (m[i] == 'd' ? !(d[i] >= '0' && d[i] <= '9') : d[i] != m[i]) return 0;
  return d[i] == 0;
}

static int cacheLer(int perfil, unsigned long dono, SmkVistosLista *l, char *desde, size_t tamDesde, long long *base) {
  char nome[48], *b, *lin, *prox, d[32];
  unsigned long h = 0; long long t0 = 0; int ok = 0;
  cacheNome(nome, sizeof nome, perfil);
  if (!(b = dados_ler(nome))) return 0;
  // Casa (2026-12-16): the date goes into date_from as is, so only the exact ISO form is accepted (a bad one would
  // make every delta fail until the cache expires).
  if (sscanf(b, "v1 %lu %31s %lld", &h, d, &t0) == 3 && h == dono && t0 > 0 && isoValido(d) &&
      (long long)time(NULL) - t0 < SMK_CACHE_DIAS * 86400LL && (long long)time(NULL) >= t0) {
    ok = 1;
    for (lin = strchr(b, '\n'); lin && *lin; lin = prox) {
      char id[24]; int te, ep; long long ms;
      lin++;
      prox = strchr(lin, '\n');
      if (prox) *prox = 0;   // one entry per line: a truncated line never borrows the next one's fields
      if (sscanf(lin, "%23s %d %d %lld", id, &te, &ep, &ms) == 4) vistoGuardar(l, id, te, ep, ms);
      if (prox) *prox = '\n';
    }
    if (l->cheio) ok = 0;
    else { snprintf(desde, tamDesde, "%s", d); *base = t0; }
  }
  free(b);
  return ok;
}
static int cmpVisto(const void *a, const void *b) {
  const SmkVisto *x = a, *y = b;
  int c = strcmp(x->imdb, y->imdb);
  if (c) return c;
  if (x->t != y->t) return x->t - y->t;
  if (x->e != y->e) return x->e - y->e;
  return x->ms < y->ms ? 1 : x->ms > y->ms ? -1 : 0;   // newest first, so the unique pass keeps it
}
static void cacheGravar(int perfil, unsigned long dono, const char *desde, long long base, SmkVistosLista *l) {
  char nome[48], *buf; size_t tam, u = 0; int i;
  if (l->cheio) return;
  if (l->n > 1) qsort(l->v, (size_t)l->n, sizeof *l->v, cmpVisto);
  tam = 96 + (size_t)l->n * 48;
  if (!(buf = malloc(tam))) return;
  u += (size_t)snprintf(buf + u, tam - u, "v1 %lu %s %lld\n", dono, desde, base);
  for (i = 0; i < l->n; i++) {
    const SmkVisto *v = &l->v[i];
    if (i && !strcmp(v->imdb, l->v[i - 1].imdb) && v->t == l->v[i - 1].t && v->e == l->v[i - 1].e) continue;
    if (strchr(v->imdb, ' ') || !v->imdb[0]) continue;
    u += (size_t)snprintf(buf + u, tam - u, "%s %d %d %lld\n", v->imdb, v->t, v->e, v->ms);
    if (u >= tam) { free(buf); return; }
  }
  cacheNome(nome, sizeof nome, perfil);
  dados_gravar_leve(nome, buf);
  free(buf);
}

static void *fioVistos(void *arg) {
  SmkVistos *a = arg;
  char consulta[160], agoraIso[32];
  SmkVistosLista l = {0}, lc = {0};
  SmkVistosConta c;
  int nf, ns, i = 0, atual = 1, doCache = 0, cacheOk = 0, gravar = 0, completo;
  long long base = 0;
  unsigned long dono = assinar(a->pedido.aut);   // Casa (2026-12-16): cache owner, see cacheLer
  memset(&c, 0, sizeof c);
  // Casa (2026-12-16): a baseline first tries the cache of the last good read (applied now, then only a delta);
  // a delta inside the session reads it only to merge what comes back.
  completo = !a->desde[0];
  if (completo) {
    if ((doCache = cacheLer(a->perfil, dono, &lc, a->desde, sizeof a->desde, &base))) {
      int k;
      for (k = 0; k < lc.n; k++) vistoGuardar(&l, lc.v[k].imdb, lc.v[k].t, lc.v[k].e, lc.v[k].ms);
      completo = 0; cacheOk = 1;
    } else { free(lc.v); memset(&lc, 0, sizeof lc); }
  } else {
    char d[32];
    cacheOk = cacheLer(a->perfil, dono, &lc, d, sizeof d, &base);
  }
  // The next delta starts a little before THIS read, so nothing marked while it runs is lost.
  { time_t t = time(NULL) - 600; struct tm g; gmtime_r(&t, &g);
    strftime(agoraIso, sizeof agoraIso, "%Y-%m-%dT%H:%M:%SZ", &g); }
  if (a->desde[0]) snprintf(consulta, sizeof consulta, "date_from=%s", a->desde);
  nf = vistosLer(a->pedido, "/sync/all-items/movies/completed", a->desde[0] ? consulta : NULL, 1, &l);
  snprintf(consulta, sizeof consulta, "extended=full&include_all_episodes=yes&episode_watched_at=yes%s%s",
           a->desde[0] ? "&date_from=" : "", a->desde);
  ns = vistosLer(a->pedido, "/sync/all-items/shows", consulta, 0, &l);
  // Applied in slices under the profile and link lock: a reply of the old account never reaches the new maps.
  while (atual && i < l.n) {
    int fim = i + SMK_VISTOS_FATIA < l.n ? i + SMK_VISTOS_FATIA : l.n;
    if (!(atual = pedidoTravar(a->pedido))) break;
    for (; i < fim; i++) {
      const SmkVisto *v = &l.v[i];
      if (!v->t && !v->e) { if (cat_historico_definir_id) { cat_historico_definir_id(v->imdb, "movie", 1); c.filmes++; } }
      else if (vistoep_fonte && vistoep_fonte(v->imdb, v->t, v->e, 1, v->ms, &c.f)) c.episodios++;
    }
    pedidoDestravar();
  }
  if (pedidoTravar(a->pedido)) {
    // Both lists must have been read whole for the activities to count as applied; otherwise the next cycle redoes it.
    if (atual && nf >= 0 && ns >= 0 && !l.cheio) {
      assVistos = a->h; snprintf(vistosDesde, sizeof vistosDesde, "%s", agoraIso);
      gravar = completo || cacheOk;   // Casa (2026-12-16): a delta without a cache to merge into is not written
    }
    vistosFioVivo = 0;
    pedidoDestravar();
  }
  if (gravar) {   // Casa (2026-12-16): outside the locks; the merge is the old cache plus what this read brought
    int k;
    if (!doCache) for (k = 0; k < lc.n && !l.cheio; k++) vistoGuardar(&l, lc.v[k].imdb, lc.v[k].t, lc.v[k].e, lc.v[k].ms);
    cacheGravar(a->perfil, dono, agoraIso, completo ? (long long)time(NULL) : base, &l);
  }
  free(lc.v);
  if (c.filmes) printf("[visto] marcado por simkl-importacao pos=0 dur=0 assistido=0s n=%d filmes (sem reproducao local)\n", c.filmes);
  printf("[simkl] historico visto (%s): filmes %s, series %s; %d filme(s) e %d episodio(s) aplicados; bloqueados %d, remoto mais novo %d%s%s\n",
         completo ? "completo" : doCache ? "cache + delta" : "delta", nf >= 0 ? "ok" : "falhou", ns >= 0 ? "ok" : "falhou",
         c.filmes, c.episodios, c.f.bloqueados, c.f.venceu, l.cheio ? "; lista cortada no teto" : "",
         atual ? "" : "; perfil ou conta trocou no meio");
  fflush(stdout);
  free(l.v);
  memset(a, 0, sizeof *a); free(a);
  return NULL;
}

// Starts the history read on its own thread when the activities changed since the last one applied. Never blocks the row.
static void vistosTalvez(SmkPedido pedido, unsigned long h) {
  pthread_t t;
  SmkVistos *a;
  if (!h || !pedidoTravar(pedido)) return;
  if (vistosFioVivo || h == assVistos || !(a = calloc(1, sizeof *a))) { pedidoDestravar(); return; }
  a->pedido = pedido; a->h = h;
  a->perfil = simklauth_perfil_atual();   // Casa (2026-12-16): the cache file is per profile
  snprintf(a->desde, sizeof a->desde, "%s", vistosDesde);
  vistosFioVivo = 1;
  if (pthread_create(&t, NULL, fioVistos, a) == 0) pthread_detach(t);
  else { vistosFioVivo = 0; free(a); }
  pedidoDestravar();
}

// Casa (2026-12-15): the history must not depend on the resume-row source: with "Trakt only" or "Nuvio account only"
// simkl_continuar never runs, and the watched marks from Simkl would never arrive. The row calls this instead.
void simkl_vistos_sincronizar(void) {
  SmkPedido pedido = pedidoCapturar();
  if (!pedido.aut[0]) return;
  vistosTalvez(pedido, atividades(pedido));
}

// Casa (2026-12-14): the last read of the row got no complete answer (network, or the link changed midway).
static int cwFalhou;
int simkl_continuar_falhou(void) { return __atomic_load_n(&cwFalhou, __ATOMIC_ACQUIRE) && simkl_ativo(); }
int simkl_continuar(CatItem *saida, int max) {
  CatItem *prox;
  long long ids[SMK_PLAY_MAX];
  unsigned long h;
  char *cPlay = NULL, *cAssist = NULL, *cAnime = NULL;
  char proxLocal[SMK_PLAY_MAX][28]; int nProxLocal = 0;
  int n, nP, nA, i, k;
  SmkPedido pedido = pedidoCapturar();
  if (!saida || max <= 0 || !pedido.aut[0]) return 0;
  if (max > SMK_PLAY_MAX) max = SMK_PLAY_MAX;
  __atomic_store_n(&cwFalhou, 1, __ATOMIC_RELEASE);   // until the end is reached
  h = atividades(pedido);
  vistosTalvez(pedido, h);   // Casa (2026-12-15): Simkl watched history (see above)
  if (!pedidoTravar(pedido)) return 0;
  if (h && h == assCw && corpoPlay && corpoAssist && corpoAssistAnime) {
    cPlay = strdup(corpoPlay); cAssist = strdup(corpoAssist);
    cAnime = strdup(corpoAssistAnime);
    printf("[simkl] resume: activities unchanged, cached playback/shows/anime bodies\n");
  }
  pedidoDestravar();
  if (!cPlay || !cAssist || !cAnime) {
    int st = 0; free(cPlay); free(cAssist); free(cAnime);
    cPlay = pegar(pedido, "/sync/playback", NULL, &st);
    cAssist = pegar(pedido, "/sync/all-items/shows/watching", NULL, &st);
    // Anime is a THIRD type on Simkl: /sync/all-items/anime/<state>. Without this request, no anime appears in "Continuar assistindo".
    cAnime = pegar(pedido, "/sync/all-items/anime/watching", NULL, &st);
    printf("[simkl] anime watching fetch: status=%d body=%s\n", st, cAnime ? "received" : "missing");
    if (pedidoTravar(pedido)) {
      if (h && cPlay && cAssist && cAnime) {
        trocar(&corpoPlay, strdup(cPlay)); trocar(&corpoAssist, strdup(cAssist));
        trocar(&corpoAssistAnime, strdup(cAnime)); assCw = h;
      } else assCw = 0;
      pedidoDestravar();
    }
  }
  if (!pedidoAtual(pedido)) { free(cPlay); free(cAssist); free(cAnime); return 0; }
  n = simkl_ler_playback(cPlay, saida, ids, max);
  int nPausados = n;
  prox = malloc(sizeof(CatItem) * SMK_PLAY_MAX);
  nP = prox && ajustes_cw_proximo() ? simkl_ler_assistindo(cAssist, prox, SMK_PLAY_MAX) : 0;
  // The same reader accepts the root "anime"; merge here, deduplicating by series, so as not to repeat a title that the shows endpoint has already returned.
  if (!prox || !ajustes_cw_proximo())
    printf("[simkl] anime watching: skipped (%s)\n", prox ? "next-up disabled" : "allocation failed");
  if (prox && ajustes_cw_proximo()) {
    nA = simkl_ler_assistindo(cAnime, prox + nP, SMK_PLAY_MAX - nP);
    for (k = nP; k < nP + nA; k++) {
      int j, ja = 0;
      for (j = 0; j < nP && !ja; j++) ja = mesmaSerie(prox[j].imdb, prox[k].imdb);
      if (ja) {
        printf("[simkl] anime watching id=%s: dropped (duplicate show)\n", prox[k].imdb);
        memmove(prox + k, prox + k + 1, sizeof prox[0] * (size_t)(nP + nA - k - 1));
        nA--; k--;
      }
    }
    nP += nA;
  }
  for (k = 0; k < nP; k++) {
    int ja = 0, alvo;
    for (i = 0; i < n && !ja; i++) ja = mesmaSerie(saida[i].imdb, prox[k].imdb);
    if (ja) {
      printf("[simkl] watching id=%s: dropped (already in resume row)\n", prox[k].imdb);
      continue;
    }
    if (n < max) alvo = n++;
    else {
      int vel = -1;
      for (i = 0; i < n; i++)
        if (saida[i].progresso == 0 &&
            (vel < 0 || saida[i].retomadoMs < saida[vel].retomadoMs)) vel = i;
      if (vel < 0 || saida[vel].retomadoMs >= prox[k].retomadoMs) {
        printf("[simkl] watching id=%s: dropped (resume row limit)\n", prox[k].imdb);
        continue;
      }
      alvo = vel;
    }
    saida[alvo] = prox[k];
    if (nProxLocal < SMK_PLAY_MAX)
      snprintf(proxLocal[nProxLocal++], sizeof proxLocal[0], "%s", prox[k].imdb);
  }
  int completo = cPlay && cAssist && cAnime;
  free(prox); free(cPlay); free(cAssist); free(cAnime);
  if (!pedidoTravar(pedido)) return 0;
  nPlay = 0;
  for (i = 0; i < nPausados; i++)
    if (ids[i] > 0 && nPlay < SMK_PLAY_MAX) {
      snprintf(play[nPlay].chave, sizeof play[nPlay].chave, "%s", saida[i].imdb);
      play[nPlay++].id = ids[i];
    }
  nProx = nProxLocal;
  memcpy(proxIds, proxLocal, sizeof proxIds[0] * (size_t)nProx);
  pedidoDestravar();
  { int a, b;
    for (a = 1; a < n; a++) {
      CatItem t = saida[a];
      for (b = a - 1; b >= 0 && saida[b].retomadoMs < t.retomadoMs; b--)
        saida[b + 1] = saida[b];
      saida[b + 1] = t;
    }
  }
  printf("[simkl] retomada: %d pausado(s) + %d a seguir candidato(s) -> %d\n", nPausados, nP, n);
  fflush(stdout);
  if (n) n = trakt_enfeitar_lote_sessao ? trakt_enfeitar_lote_sessao(saida, n, pedido.sessao)
                                       : trakt_enfeitar_lote(saida, n);
  if (!pedidoAtual(pedido)) return 0;
  if (completo) __atomic_store_n(&cwFalhou, 0, __ATOMIC_RELEASE);
  return n;
}

int simkl_plantowatch(CatItem *saida, int max) {
  unsigned long h; char *cF = NULL, *cS = NULL, *cA = NULL; int n = 0, nA, i, j;
  SmkPedido pedido = pedidoCapturar();
  if (!saida || max <= 0 || !pedido.aut[0]) return 0;
  h = atividades(pedido);
  if (!pedidoTravar(pedido)) return 0;
  if (h && h == assPtw && corpoPtwFilmes && corpoPtwSeries && corpoPtwAnime) {
    cF = strdup(corpoPtwFilmes); cS = strdup(corpoPtwSeries);
    cA = strdup(corpoPtwAnime);
  }
  pedidoDestravar();
  if (!cF || !cS || !cA) {
    int st = 0; free(cF); free(cS); free(cA);
    cF = pegar(pedido, "/sync/all-items/movies/plantowatch", NULL, &st);
    cS = pegar(pedido, "/sync/all-items/shows/plantowatch", NULL, &st);
    // Anime is Simkl's third type: it goes to the series side.
    cA = pegar(pedido, "/sync/all-items/anime/plantowatch", NULL, &st);
    if (pedidoTravar(pedido)) {
      if (h && cF && cS && cA) {
        trocar(&corpoPtwFilmes, strdup(cF)); trocar(&corpoPtwSeries, strdup(cS));
        trocar(&corpoPtwAnime, strdup(cA)); assPtw = h;
      } else assPtw = 0;
      pedidoDestravar();
    }
  }
  if (!cF || !cS || !cA) {
    free(cF); free(cS); free(cA);
    return -1;
  }
  n = simkl_ler_plantowatch(cF, 0, saida, max);
  n += simkl_ler_plantowatch(cS, 1, saida + n, max - n);
  nA = simkl_ler_plantowatch(cA, 1, saida + n, max - n);
  // Dedup by imdb: a title in both shows and anime is not added twice.
  for (i = n; i < n + nA; i++) {
    for (j = 0; j < n; j++) if (!strcmp(saida[j].imdb, saida[i].imdb)) break;
    if (j < n) memmove(saida + i, saida + i + 1, sizeof saida[0] * (size_t)(n + nA - i - 1)), nA--, i--;
  }
  n += nA;
  if (cF && cS && cA && pedidoTravar(pedido)) {
    nPtw = 0;
    for (i = 0; i < n && nPtw < SMK_PTW_MAX; i++)
      snprintf(ptw[nPtw++], sizeof ptw[0], "%s", saida[i].imdb);
    pedidoDestravar();
  }
  free(cF); free(cS); free(cA);
  printf("[simkl] plantowatch: %d\n", n); fflush(stdout);
  return pedidoAtual(pedido) ? n : 0;
}

int simkl_na_plantowatch(const char *imdb) {
  int i, sim = 0;
  size_t L;
  if (!imdb || !imdb[0]) return 0;
  L = strcspn(imdb, ":");
  pthread_mutex_lock(&trava);
  for (i = 0; i < nPtw && !sim; i++)
    sim = strlen(ptw[i]) == L && !strncmp(ptw[i], imdb, L);
  pthread_mutex_unlock(&trava);
  return sim;
}

// ------------------------------------------------------------ escritas

typedef struct { char id[24], tipo[8]; int adicionar; SmkPedido pedido; } SmkLista;
static void ptwMarcar(const char *id, int dentro) { // caller owns pedidoTravar
  int i;
  for (i = 0; i < nPtw; i++) if (!strcmp(ptw[i], id)) break;
  if (dentro && i == nPtw && nPtw < SMK_PTW_MAX) snprintf(ptw[nPtw++], sizeof ptw[0], "%s", id);
  if (!dentro && i < nPtw) { memmove(ptw[i], ptw[i + 1], sizeof ptw[0] * (size_t)(nPtw - i - 1)); nPtw--; }
  assPtw = 0;
}
static void *fioLista(void *u) {
  SmkLista *a = u; char corpo[200], *r; int st = 0, ok;
  ok = simkl_corpo_lista(corpo, sizeof corpo, a->id, a->tipo, a->adicionar);
  r = ok ? pedir(a->pedido, 'P', simkl_rota_lista(a->adicionar), NULL, corpo, &st) : NULL;
  ok = st >= 200 && st < 300;
  if (pedidoTravar(a->pedido)) {
    if (ok) ptwMarcar(a->id, a->adicionar);
    __atomic_store_n(&listaEstado, ok ? SMK_OP_CONFIRMADA : SMK_OP_FALHA, __ATOMIC_RELEASE);
    listaFioVivo = 0;
    pedidoDestravar();
  }
  printf("[simkl] plantowatch %s %s (%s) -> HTTP %d\n", a->adicionar ? "add" : "del", a->id, a->tipo, st);
  fflush(stdout); free(r); memset(a, 0, sizeof *a); free(a);
  return NULL;
}
int simkl_lista_tipo(const char *imdb, const char *tipo, int adicionar) {
  pthread_t t;
  if (!imdbValido(imdb)) { __atomic_store_n(&listaEstado, SMK_OP_FALHA, __ATOMIC_RELEASE); return 0; }
  SmkLista *a = calloc(1, sizeof *a); if (!a) return 0;
  a->pedido = pedidoCapturar();
  if (!a->pedido.aut[0]) {
    if (pedidoTravar(a->pedido)) { __atomic_store_n(&listaEstado, SMK_OP_FALHA, __ATOMIC_RELEASE); pedidoDestravar(); }
    free(a); return 0;
  }
  if (!pedidoTravar(a->pedido)) { free(a); return 0; }
  int dentro = 0; size_t k = strcspn(imdb, ":");
  for (int i = 0; i < nPtw && !dentro; i++) dentro = strlen(ptw[i]) == k && !strncmp(ptw[i], imdb, k);
  if ((!adicionar && !dentro) || (listaFioVivo && listaSessao == a->pedido.sessao)) {
    if (!adicionar && !dentro) __atomic_store_n(&listaEstado, SMK_OP_FALHA, __ATOMIC_RELEASE);
    pedidoDestravar(); free(a); return 0;
  }
  if (k >= sizeof a->id) k = sizeof a->id - 1;
  memcpy(a->id, imdb, k); a->id[k] = 0;
  snprintf(a->tipo, sizeof a->tipo, "%s",
           (tipo && !strcmp(tipo, "series")) || strchr(imdb, ':') ? "series" : "movie");
  a->adicionar = adicionar;
  listaFioVivo = 1; listaSessao = a->pedido.sessao;
  __atomic_store_n(&listaEstado, SMK_OP_PENDENTE, __ATOMIC_RELEASE);
  int ok = pthread_create(&t, NULL, fioLista, a) == 0;
  if (ok) pthread_detach(t);
  else { listaFioVivo = 0; __atomic_store_n(&listaEstado, SMK_OP_FALHA, __ATOMIC_RELEASE); free(a); }
  pedidoDestravar(); return ok;
}
// NOTE (/sync/ratings): same body as Trakt, one loose thread per response.
typedef struct { char id[24], tipo[8]; int nota; SmkPedido pedido; } SmkNota;
static void *fioNota(void *u) {
  SmkNota *a = u; char corpo[200], *r; int st = 0;
  snprintf(corpo, sizeof corpo, "{\"%s\":[{\"rating\":%d,\"ids\":{\"imdb\":\"%s\"}}]}",
           !strcmp(a->tipo, "series") ? "shows" : "movies", a->nota, a->id);
  r = pedir(a->pedido, 'P', a->nota ? "/sync/ratings" : "/sync/ratings/remove", NULL, corpo, &st);
  printf("[simkl] nota %d %s (%s) -> HTTP %d\n", a->nota, a->id, a->tipo, st);
  fflush(stdout); free(r); memset(a, 0, sizeof *a); free(a);
  return NULL;
}
int simkl_avaliar(const char *imdb, const char *tipo, int nota) {
  pthread_t t;
  if (!imdbValido(imdb) || strchr(imdb, ':') || nota < 0 || nota > 10) return 0;
  SmkNota *a = calloc(1, sizeof *a); if (!a) return 0;
  a->pedido = pedidoCapturar();
  if (!a->pedido.aut[0]) { free(a); return 0; }
  { size_t k = strcspn(imdb, ":"); if (k >= sizeof a->id) k = sizeof a->id - 1;
    memcpy(a->id, imdb, k); a->id[k] = 0; }
  snprintf(a->tipo, sizeof a->tipo, "%s", tipo && !strcmp(tipo, "series") ? "series" : "movie");
  a->nota = nota;
  if (pthread_create(&t, NULL, fioNota, a) != 0) { free(a); return 0; }
  pthread_detach(t); return 1;
}

// Casa (2026-12-14): ratings from the account into the app. Reading is pure (simkl_ler_notas); the thread only fetches and
// stages; the MERGE happens on the main thread (reacao.c), so the local ratings array needs no lock.
int simkl_ler_notas(const char *json, SimklNota *dst, int max) {
  static const char *vetores[] = { "movies", "shows", "anime" };
  static const char *chaves[]  = { "movie", "show", "anime" };
  const char *p;
  int n = 0, k;
  if (!json || !dst) return 0;
  for (k = 0; k < 3; k++)
  for (p = js_array(json, NULL, vetores[k]); p && *p == '{' && n < max; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *oi, *of, *ii, *ife, *vi, *vf;
    char quando[40] = "";
    SimklNota *d = &dst[n];
    int nota;
    memset(d, 0, sizeof *d);
    if (!valorRaiz(p, f, "user_rating", &vi, &vf) || *vi < '0' || *vi > '9') continue;   // null = rating removed
    nota = atoi(vi);
    if (nota < 1 || nota > 10) continue;
    if (!objetoRaiz(p, f, chaves[k], &oi, &of) || !objetoRaiz(oi, of, "ids", &ii, &ife)) continue;
    js_texto(ii, ife, "imdb", d->imdb, sizeof d->imdb);
    if (!imdbValido(d->imdb) || strchr(d->imdb, ':')) continue;
    d->nota = nota;
    if (js_texto_raiz_em(p, f, "user_rated_at", quando, sizeof quando)) {
      long long ms = js_ms_iso(quando);
      if (ms > 0) d->quandoS = ms / 1000;
    }
    n++;
  }
  return n;
}

static int cmpNotaRecente(const void *a, const void *b) {
  long long x = ((const SimklNota *)a)->quandoS, y = ((const SimklNota *)b)->quandoS;
  return x < y ? 1 : x > y ? -1 : 0;
}

static void *fioNotasLer(void *u) {
  SmkPedido pedido = *(SmkPedido *)u;
  SimklNota *buf = calloc(SIMKL_NOTAS_MAX, sizeof *buf);
  static const char *tipos[] = { "movies", "shows", "anime" };
  int n = 0, falhou = 0, k, st = 0;
  free(u);
  for (k = 0; buf && k < 3 && !falhou; k++) {
    char caminho[96], *r;
    snprintf(caminho, sizeof caminho, "/sync/ratings/%s/1,2,3,4,5,6,7,8,9,10", tipos[k]);
    r = pegar(pedido, caminho, NULL, &st);
    if (!r) { falhou = 1; break; }
    n += simkl_ler_notas(r, buf + n, SIMKL_NOTAS_MAX - n);
    free(r);
  }
  if (buf && !falhou) qsort(buf, (size_t)n, sizeof *buf, cmpNotaRecente);   // newest first
  pthread_mutex_lock(&trava);
  notasFioVivo = 0;
  if (buf && !falhou && pedido.geracao == cacheGeracao) {
    free(notasPronto); notasPronto = buf; nNotasPronto = n; buf = NULL;
  }
  pthread_mutex_unlock(&trava);
  free(buf);
  printf("[simkl] notas lidas: %d%s\n", falhou ? 0 : n, falhou ? " (falhou)" : "");
  fflush(stdout);
  return NULL;
}

int simkl_notas_pedir(void) {
  pthread_t t;
  SmkPedido *a;
  int ok;
  SmkPedido pedido = pedidoCapturar();
  if (!pedido.aut[0]) return 0;
  if (!pedidoTravar(pedido)) return 0;
  if (notasFioVivo) { pedidoDestravar(); return 0; }
  a = malloc(sizeof *a);
  if (!a) { pedidoDestravar(); return 0; }
  *a = pedido;
  notasFioVivo = 1;
  ok = pthread_create(&t, NULL, fioNotasLer, a) == 0;
  if (ok) pthread_detach(t);
  else { notasFioVivo = 0; free(a); }
  pedidoDestravar();
  return ok;
}

int simkl_notas_pegar(SimklNota *dst, int max) {
  int n = -1;
  if (!dst || max <= 0) return -1;
  pthread_mutex_lock(&trava);
  if (notasPronto) {
    n = nNotasPronto < max ? nNotasPronto : max;
    memcpy(dst, notasPronto, sizeof *dst * (size_t)n);
    free(notasPronto); notasPronto = NULL; nNotasPronto = 0;
  }
  pthread_mutex_unlock(&trava);
  return n;
}

int simkl_lista_estado(void) { return __atomic_load_n(&listaEstado, __ATOMIC_ACQUIRE); }

// History POST, SYNCHRONOUS (the caller is already on a thread: visto.c). A 2xx alone proves nothing: the doc says to check `not_found`, which comes back with the objects the server did not resolve. An `"ids"` inside it is a title that Simkl did not find by imdb: it counts as a failure, and the log says so. `qtd` > 0: batch of episodes; 0: whole title (`serie` says which).
static int historicoOk(char *r, int st, int visto, const char *id, int qtd, int serie) {
  int ok = st >= 200 && st < 300;
  const char *nf = r ? strstr(r, "\"not_found\"") : NULL;
  // Casa (2026-12-15): a title Simkl does not know by IMDb is NOT retried. Counting it as a failure kept it in the
  // resend journal forever: the log of issue #8 sends "1 eps de tt0314979" eight times in one session, every cycle,
  // and the answer can never change. The log still says it was not found; the episode stays marked on the TV.
  int naoAchou = ok && nf && strstr(nf, "\"ids\"");
  if (qtd > 0) printf("[simkl] historico %s %d eps de %s", visto ? "add" : "del", qtd, id);
  else printf("[simkl] historico %s %s %s", visto ? "add" : "del", serie ? "serie" : "filme", id);
  printf(" -> %s (HTTP %d)%s\n", naoAchou ? "ignorado" : ok ? "ok" : "falhou", st,
         naoAchou ? " [nao encontrado no Simkl, nao sera reenviado]" : "");
  fflush(stdout);
  free(r);
  return ok;
}
static int postarHistoricoComToken(const char *corpo, int visto, const char *id, int qtd,
                                   int serie, const char *tk) {
  int st = 0;
  char *r = pedirComToken('P', simkl_rota_historico(visto), NULL, corpo, &st, tk);
  return historicoOk(r, st, visto, id, qtd, serie);
}
static int postarHistorico(SmkPedido pedido, const char *corpo, int visto, const char *id, int qtd, int serie) {
  int st = 0;
  char *r = pedir(pedido, 'P', simkl_rota_historico(visto), NULL, corpo, &st);
  return historicoOk(r, st, visto, id, qtd, serie);
}

// One history POST at a time. Watched-state workers and a scrobble fallback
// share this; the frozen SimklDestino still names the account.
static pthread_mutex_t travaCorpo = PTHREAD_MUTEX_INITIALIZER;
int simkl_episodios_marcar_destino(const SimklDestino *destino, const char *imdb, const VistoPar *pares, int qtd, int visto) {
  char corpo[SMK_LOTE_MAX * 20 + 200];
  int ok;
  if (!destino || !destino->aut[0] || !imdb) return 0;
  SmkPedido pedido = *destino;
  pthread_mutex_lock(&travaCorpo);
  if (!simkl_corpo_historico_eps(corpo, sizeof corpo, imdb, pares, qtd)) {
    pthread_mutex_unlock(&travaCorpo);
    return 0;
  }
  ok = postarHistorico(pedido, corpo, visto, imdb, qtd > SMK_LOTE_MAX ? SMK_LOTE_MAX : qtd, 1);
  pthread_mutex_unlock(&travaCorpo);
  return ok;
}

int simkl_titulo_marcar_destino(const SimklDestino *destino, const char *imdb, const char *tipo, const int *temporadas,
                        int nt, int visto) {
  char corpo[1200];
  if (!destino || !destino->aut[0] || !imdb) return 0;
  SmkPedido pedido = *destino;
  if (!simkl_corpo_historico_titulo(corpo, sizeof corpo, imdb, tipo, temporadas, nt, visto)) {
    printf("[simkl] historico %s %s: sem corpo seguro (serie sem temporadas?); nada mandado\n",
           visto ? "add" : "del", imdb);
    fflush(stdout);
    return 0;
  }
  return postarHistorico(pedido, corpo, visto, imdb, 0, tipo && !strcmp(tipo, "series"));
}

int simkl_destino_capturar(SimklDestino *d) {
  if (!d) return 0;
  *d = pedidoCapturar();
  return d->aut[0] != 0;
}
int simkl_episodios_marcar(const char *imdb, const VistoPar *pares, int qtd, int visto) {
  SimklDestino d;
  return simkl_destino_capturar(&d) && simkl_episodios_marcar_destino(&d, imdb, pares, qtd, visto);
}
int simkl_titulo_marcar(const char *imdb, const char *tipo, const int *temporadas, int nt, int visto) {
  SimklDestino d;
  return simkl_destino_capturar(&d) && simkl_titulo_marcar_destino(&d, imdb, tipo, temporadas, nt, visto);
}

typedef struct { long long id; SmkPedido pedido; } SmkApagar;
static void *fioApagar(void *u) {
  SmkApagar *a = u; char caminho[64], *r; int st = 0, ok;
  snprintf(caminho, sizeof caminho, "/sync/playback/%lld", a->id);
  r = pedir(a->pedido, 'D', caminho, NULL, NULL, &st);
  ok = st >= 200 && st < 300; free(r);
  if (ok && pedidoTravar(a->pedido)) {
    for (int i = 0; i < nPlay; i++) if (play[i].id == a->id) { play[i].chave[0] = 0; break; }
    assCw = 0; pedidoDestravar();
  }
  printf("[simkl] playback remover id %lld -> HTTP %d\n", a->id, st); fflush(stdout);
  memset(a, 0, sizeof *a); free(a); return NULL;
}
int simkl_playback_remover(const char *imdb) {
  pthread_t t;
  if (!imdb || !imdb[0]) return 0;
  SmkApagar *a = calloc(1, sizeof *a); if (!a) return 0;
  a->pedido = pedidoCapturar();
  if (!a->pedido.aut[0] || !pedidoTravar(a->pedido)) { free(a); return 0; }
  for (int i = 0; i < nPlay; i++) if (!strcmp(play[i].chave, imdb)) { a->id = play[i].id; break; }
  pedidoDestravar();
  if (!a->id || pthread_create(&t, NULL, fioApagar, a) != 0) { free(a); return 0; }
  pthread_detach(t); return 1;
}

// ------------------------------------------------------------ scrobble (#459)
//
// The body is shared with Trakt; the decision is our own: Simkl allows pause between 80 and 90% without marking as watched. A single thread with one PENDING slot sends the call, so repeated pausing does not pile up requests. Routes and limits: api.simkl.org/api-reference/simkl/scrobble-*. Points that change the design:
//   - 1 POST/s per user: the thread waits SMK_SCR_ESPACO_MS between two;
//   - the 20 s per-user lock comes back as 400 RATE_LIMIT, not 429;
//   - 409 on a stop = already recorded (only valid within 1 h);
//   - stop >= 80%: Simkl marks it as watched; < 80%: it keeps it as paused.
#ifndef SMK_SCR_ESPACO_MS
#define SMK_SCR_ESPACO_MS 1100   // a little above the doc's 1/s
#endif
#ifndef SMK_SCR_ESPERA_MS
#define SMK_SCR_ESPERA_MS 30000  // primeira janela apos 429/5xx/RATE_LIMIT; dobra
#endif
#define SMK_SCR_ESPERA_MAX_MS 300000

static pthread_mutex_t travaScr = PTHREAD_MUTEX_INITIALIZER;
static ScrobbleEstado scrEstado;
typedef struct {
  int acao, tem;
  char id[64], jornal[64], token[1024];
  double pct;
  unsigned long long cred, ger;
} ScrPedido;
static ScrPedido scrPend;
static int scrFioVivo;
// Janela de espera e espaco entre POSTs, sob travaScr. scrGer muda a cada zerar.
static unsigned long long scrLivreMs, scrUltimoMs, scrGer, scrRetentarMs;
static int scrFalhas;
// Casa (2026-12-18): journal retries back off (30 s, doubling up to 30 min) and stop after SMK_RET_MAX tries per id
// for this run. Before, a stop left in the journal was re-sent every 30 s forever, and each round posted the history
// even inside the 429 window, so Simkl kept answering "too many requests". The id stays in the journal for the next start.
#define SMK_RET_MAX 6
#define SMK_RET_MAX_MS 1800000ULL
static int scrRetTent;   // one count for the whole journal: a failed stop goes back to its tail, so the head id changes

static unsigned long long agoraMs(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned long long)t.tv_sec * 1000ULL + (unsigned long long)t.tv_nsec / 1000000ULL;
}

// "tt123:T:E" -> season and episode; movie "tt123" -> 0, 0. 0 when the id has ':' but is not season >= 0 / episode > 0 (it would go as a MOVIE of the show).
static int idScrobble(const char *id, int *t, int *e) {
  const char *dp;
  *t = *e = 0;
  if (!imdbValido(id)) return 0;
  dp = strchr(id, ':');
  if (!dp) return 1;
  return sscanf(dp + 1, "%d:%d", t, e) == 2 && *t >= 0 && *e > 0;
}

// Only ids on disk, separated by link (stable signature of the token). It does not persist credentials, and another account/profile does not resume this journal.
static void scrobbleJornalNome(char *dst, size_t tam, const char *tk) {
  unsigned long long h = 14695981039346656037ULL;
  for (; *tk; tk++) h = (h ^ (unsigned char)*tk) * 1099511628211ULL;
  snprintf(dst, tam, "simkl-vistos-%016llx.txt", h);
}

// Sob travaScr. Preserva todos os stops sem resposta, inclusive de outros ids.
static int scrobbleJornal(const char *nome, const char *id, int adicionar) {
  char *b = dados_ler(nome), *p, *fim, *novo;
  size_t n = b ? strlen(b) : 0, u = 0;
  int ok;
  // Casa (2026-12-18): +3, not +2: a last line without '\n' gains one, then the id's '\n' and the final NUL.
  novo = malloc(n + strlen(id) + 3);
  if (!novo) { free(b); return 0; }
  for (p = b; p && *p; p = fim ? fim + 1 : NULL) {
    size_t k;
    fim = strchr(p, '\n');
    k = fim ? (size_t)(fim - p) : strlen(p);
    if (k == strlen(id) && !strncmp(p, id, k)) continue;
    memcpy(novo + u, p, k); u += k; novo[u++] = '\n';
  }
  if (adicionar) { strcpy(novo + u, id); u += strlen(id); novo[u++] = '\n'; }
  novo[u] = 0;
  ok = u ? dados_gravar(nome, novo) : dados_apagar(nome);
  free(novo); free(b);
  return ok;
}

// A stop that did not reach Simkl falls back to the history, with the credential captured on exit. After waiting for the shared body, a switched profile leaves the id in the original profile's journal.
static int scrobbleCairNoHistorico(const char *id, const char *tk,
                                   unsigned long long cred) {
  char corpo[SMK_LOTE_MAX * 20 + 200];
  int t, e, ok = 0;
  if (!idScrobble(id, &t, &e) || !tk[0]) return 0;
  pthread_mutex_lock(&travaCorpo);
  if (cred != simklauth_credencial_copiar(NULL, 0)) {
    pthread_mutex_unlock(&travaCorpo);
    return 0;
  }
  if (e > 0) {
    VistoPar par;
    char base[24];
    par.temporada = (short)t; par.episodio = (short)e;
    if (baseImdb(id, base, sizeof base) &&
        simkl_corpo_historico_eps(corpo, sizeof corpo, base, &par, 1))
      ok = postarHistoricoComToken(corpo, 1, base, 1, 1, tk);
  } else if (simkl_corpo_historico_titulo(corpo, sizeof corpo, id, "movie", NULL, 0, 1)) {
    ok = postarHistoricoComToken(corpo, 1, id, 0, 0, tk);
  }
  if (cred != simklauth_credencial_copiar(NULL, 0)) ok = 0;
  pthread_mutex_unlock(&travaCorpo);
  return ok;
}

// Resets the decision state machine and the wait window: logout and profile switch do not inherit the "start already sent" flag, the pending item, or the wait from the previous link. scrGer tells an in-flight send that its result no longer belongs to this state.
static void scrobbleZerar(void) {
  pthread_mutex_lock(&travaScr);
  memset(&scrEstado, 0, sizeof scrEstado);
  memset(&scrPend, 0, sizeof scrPend);
  scrLivreMs = 0;
  scrFalhas = 0;
  scrRetentarMs = 0;
  scrRetTent = 0;   // Casa (2026-12-18): a new link starts the retry count again
  scrGer++;
  pthread_mutex_unlock(&travaScr);
}

static void scrobbleEnviar(const ScrPedido *p) {
  int acao = p->acao;
  const char *id = p->id;
  double pct = p->pct;
  char caminho[32], corpo[400], tk[1024], *r;
  int st = 0, ok, espera = 0;
  unsigned long long agora = agoraMs(), cred, ger, livre, ultimo;
  // The credential is copied out NOW: the 401 and the wait window apply to it, not to the profile that is connected when the response arrives.
  cred = simklauth_credencial_copiar(tk, sizeof tk);
  pthread_mutex_lock(&travaScr);
  ger = scrGer; livre = scrLivreMs; ultimo = scrUltimoMs;
  pthread_mutex_unlock(&travaScr);
  if (ger != p->ger || cred != p->cred) { memset(tk, 0, sizeof tk); return; }
  if (!tk[0]) return;   // unlinked in mid-flight: no call and no window
  if (agora < livre) {
    // Window open after 429/5xx: nothing goes out, not even a retry.
    // Casa (2026-12-18): not the history either. That POST inside the window was the endless 429 loop; the stop
    // stays in the journal and simkl_scrobble_retentar sends it once the backoff allows.
    printf("[simkl] scrobble %s %s: em espera, descartado\n", scrobble_nome(acao), id);
    fflush(stdout);
    memset(tk, 0, sizeof tk);
    return;
  }
  if (ultimo && agora - ultimo < SMK_SCR_ESPACO_MS)
    usleep((useconds_t)(SMK_SCR_ESPACO_MS - (agora - ultimo)) * 1000u);
  // Logout/troca de perfil durante o intervalo cancela antes de qualquer POST.
  pthread_mutex_lock(&travaScr);
  ok = ger == scrGer;
  pthread_mutex_unlock(&travaScr);
  if (!ok || cred != simklauth_credencial_copiar(NULL, 0)) {
    memset(tk, 0, sizeof tk);
    return;
  }
  scrobble_corpo(corpo, sizeof corpo, id, pct);
  snprintf(caminho, sizeof caminho, "/scrobble/%s", scrobble_nome(acao));
  r = pedirComToken('P', caminho, NULL, corpo, &st, tk);
  memset(tk, 0, sizeof tk);
  ok = (st >= 200 && st < 300) || st == 409;   // 409: ja registrado
  // The log NEVER includes the token: only the route, the title and the status.
  printf("[simkl] scrobble %s %s %.1f%% -> %s (HTTP %d)\n", scrobble_nome(acao), id, pct,
         ok ? "ok" : "falhou", st);
  fflush(stdout);
  pthread_mutex_lock(&travaScr);
  scrUltimoMs = agoraMs();
  pthread_mutex_unlock(&travaScr);
  if (cred != simklauth_credencial_copiar(NULL, 0)) {
    // Profile switched or link redone during the POST: the result belongs to the previous link. No window, no unlinking, no history in the new profile.
    free(r);
    return;
  }
  // Casa (2026-12-14): with a V2 refresh token a 401 is most likely an expired access token: keep the link, ask for a
  // renewal, and let the wait window below hold the next scrobbles. Without one (V1 token) it is as before.
  if (st == 401 && !simklauth_renovar_apos_401(cred)) {
    // Token refused: the link is dead. Nothing else goes out until linking again.
    if (simklauth_invalidar_se(cred)) simkl_esquecer();
    free(r);
    return;
  }
  // Window: 429, 5xx, st 0 (network/timeout) and the 400 RATE_LIMIT from the 20 s lock. Doubles with each consecutive failure up to 5 min; any good response resets it.
  if (st == 429 || st >= 500 || st == 0 || st == 401 || (st == 400 && r && strstr(r, "RATE_LIMIT")))
    espera = 1;   // Casa (2026-12-14): st 401 gets here only while a renewal is pending
  pthread_mutex_lock(&travaScr);
  if (ger == scrGer) {   // a forget in mid-flight reset the window: it does not reopen
    if (espera) {
      unsigned long long w = SMK_SCR_ESPERA_MS;
      int k;
      for (k = 0; k < scrFalhas && w < SMK_SCR_ESPERA_MAX_MS; k++) w *= 2;
      if (w > SMK_SCR_ESPERA_MAX_MS) w = SMK_SCR_ESPERA_MAX_MS;
      scrFalhas++;
      scrLivreMs = agoraMs() + w;
    } else {
      scrFalhas = 0;
      scrLivreMs = 0;
    }
  }
  pthread_mutex_unlock(&travaScr);
  free(r);
  // Casa (2026-12-18): after a 429/5xx/network failure no history fallback right away (Simkl would refuse it too);
  // the journal keeps the stop for the backed-off retry.
  if (acao == SCR_STOP && (ok || (!espera && scrobbleCairNoHistorico(id, p->token, p->cred)))) {
    pthread_mutex_lock(&travaScr);
    scrobbleJornal(p->jornal, id, 0);
    pthread_mutex_unlock(&travaScr);
  }
}

static void *fioScrobble(void *u) {
  (void)u;
  for (;;) {
    ScrPedido pedido;
    pthread_mutex_lock(&travaScr);
    if (!scrPend.tem) { scrFioVivo = 0; pthread_mutex_unlock(&travaScr); return NULL; }
    pedido = scrPend;
    memset(&scrPend, 0, sizeof scrPend);
    pthread_mutex_unlock(&travaScr);
    scrobbleEnviar(&pedido);
    memset(&pedido, 0, sizeof pedido);
  }
}

// On EXIT the session ended even without a call: with the "start already sent" flag set, the next opening of the same title would not send /scrobble/start.
static int scrobbleRecusar(int evento) {
  if (evento == SCR_EV_SAIU) {
    pthread_mutex_lock(&travaScr); scrEstado.ativo = 0; pthread_mutex_unlock(&travaScr);
  }
  return SCR_NADA;
}

static int scrobbleDecidir(int evento, const char *id, double pct) {
  int mesmo = !strcmp(scrEstado.id, id);
  if (evento == SCR_EV_TOCANDO) {
    if (scrEstado.ativo && mesmo) return SCR_NADA;
    snprintf(scrEstado.id, sizeof scrEstado.id, "%s", id);
    scrEstado.ativo = 1;
    return SCR_START;
  }
  if (evento == SCR_EV_PONTO)
    return scrEstado.ativo && mesmo && pct >= 1.0 && pct < 80.0 ? SCR_START : SCR_NADA;
  if (evento == SCR_EV_PAUSOU) {
    if (!scrEstado.ativo || !mesmo) return SCR_NADA;
    scrEstado.ativo = 0;
    return pct >= 1.0 ? SCR_PAUSE : SCR_NADA;
  }
  if (evento == SCR_EV_SAIU) {
    snprintf(scrEstado.id, sizeof scrEstado.id, "%s", id);
    scrEstado.ativo = 0;
    if (pct >= 90.0) return SCR_STOP;
    return pct >= 1.0 ? SCR_PAUSE : SCR_NADA;
  }
  return SCR_NADA;
}

int simkl_scrobble(int evento, const char *id, double posSeg, double durSeg, double assistidoSeg,
                   int assistiu) {
  int acao, t, e;
  char tk[1024];
  ScrPedido pedido = {0};
  double pct;
  pthread_t th;
  if (!simkl_ativo() || !nuvem_simkl_cliente()[0] || !id || !idScrobble(id, &t, &e) ||
      !isfinite(posSeg) || !isfinite(durSeg) || !isfinite(assistidoSeg) ||
      durSeg < 120.0 || assistidoSeg < 5.0)
    return scrobbleRecusar(evento);
  pct = 100.0 * posSeg / durSeg;
  // Validates BEFORE the slot: not even a stop without playback enters the queue.
  if (evento == SCR_EV_SAIU && pct >= 90.0 && !assistiu) return scrobbleRecusar(evento);
  pthread_mutex_lock(&travaScr);
  // A pending stop is never replaced: losing the stop means losing the watched mark. The caller gets NOTHING and goes on through the history.
  if (scrPend.tem && scrPend.acao == SCR_STOP) {
    pthread_mutex_unlock(&travaScr);
    return SCR_NADA;
  }
  acao = scrobbleDecidir(evento, id, pct);
  if (acao != SCR_NADA) {
    pedido.cred = simklauth_credencial_copiar(tk, sizeof tk);
    pedido.ger = scrGer;
    scrobbleJornalNome(pedido.jornal, sizeof pedido.jornal, tk);
    if (acao == SCR_STOP) snprintf(pedido.token, sizeof pedido.token, "%s", tk);
    memset(tk, 0, sizeof tk);
    // Before the thread: the exit may kill the 20 s POST after the 3 s drain.
    if (acao == SCR_STOP && !scrobbleJornal(pedido.jornal, id, 1)) {
      pthread_mutex_unlock(&travaScr);
      return SCR_NADA;
    }
    pedido.acao = acao; pedido.pct = pct; pedido.tem = 1;
    snprintf(pedido.id, sizeof pedido.id, "%s", id);
    scrPend = pedido;
    if (!scrFioVivo) {
      scrFioVivo = 1;
      if (pthread_create(&th, NULL, fioScrobble, NULL) != 0) {
        scrFioVivo = 0;
        memset(&scrPend, 0, sizeof scrPend);
        acao = SCR_NADA;
      } else pthread_detach(th);
    }
  }
  pthread_mutex_unlock(&travaScr);
  return acao;
}

void simkl_scrobble_retentar(void) {
  char tk[1024], nome[64], id[64], *b;
  unsigned long long cred = simklauth_credencial_copiar(tk, sizeof tk);
  unsigned long long agora = agoraMs();
  if (!tk[0]) return;
  scrobbleJornalNome(nome, sizeof nome, tk);
  memset(tk, 0, sizeof tk);
  pthread_mutex_lock(&travaScr);
  if (scrFioVivo || agora < scrRetentarMs) { pthread_mutex_unlock(&travaScr); return; }
  scrRetentarMs = agora + 30000;
  // Casa (2026-12-18): inside the 429 window (scrobble or reads) a try would be dropped unsent: wait, do not count it.
  if (agora < scrLivreMs) { scrRetentarMs = scrLivreMs; pthread_mutex_unlock(&travaScr); return; }
  if (smkPausaAberta()) { pthread_mutex_unlock(&travaScr); return; }
  b = dados_ler(nome);
  id[0] = 0;
  if (b) sscanf(b, "%63s", id);
  free(b);
  // Casa (2026-12-18): backoff and cap per id (see SMK_RET_MAX).
  if (!id[0]) scrRetTent = 0;
  else {
    unsigned long long w = 30000ULL;
    int k;
    if (scrRetTent >= SMK_RET_MAX) {
      if (scrRetTent == SMK_RET_MAX) {
        printf("[simkl] scrobble %s: %d tentativas, fica para o proximo arranque\n", id, SMK_RET_MAX);
        fflush(stdout);
        scrRetTent++;
      }
      scrRetentarMs = agora + SMK_RET_MAX_MS;
      pthread_mutex_unlock(&travaScr);
      return;
    }
    for (k = 0; k < scrRetTent && w < SMK_RET_MAX_MS; k++) w *= 2;
    if (w > SMK_RET_MAX_MS) w = SMK_RET_MAX_MS;
    scrRetentarMs = agora + w;
    scrRetTent++;
  }
  pthread_mutex_unlock(&travaScr);
  if (id[0] && cred == simklauth_credencial_copiar(NULL, 0))
    simkl_scrobble(SCR_EV_SAIU, id, 1000, 1000, 1000, 1);
}

void simkl_scrobble_drenar(unsigned ms) {
  unsigned i;
  for (i = 0; i < ms / 20 && !simkl_scrobble_ocioso(); i++) usleep(20 * 1000);
}

int simkl_scrobble_ocioso(void) {
  int o;
  pthread_mutex_lock(&travaScr);
  o = !scrFioVivo && !scrPend.tem;
  pthread_mutex_unlock(&travaScr);
  return o;
}
