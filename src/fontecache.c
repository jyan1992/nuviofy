#include "fontecache.h"
#include "addons.h"
#include "player.h"
#include "perfisessao.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#if defined(__GNUC__) || defined(__clang__)
extern int addons_consultar_sessao(const char *, const char *, const char *, int,
    int (*)(void *), void *, Stream **, uint64_t) NV_PERFIL_OPCIONAL;
#endif
// The clock is a macro so the test can advance time without sleeping. In the app
// it is SDL_GetTicks, the same clock as stream_idade_ms.
#ifndef FC_AGORA
#define FC_AGORA() SDL_GetTicks()
#endif

// The type that the prefetch asks for. It is what tocarCanal (app.c) asks for a channel of
// the guide, and the cache key is id+type, so both must match for the hit to happen.
// addons_consultar tries "channel" alone when "tv" does not answer, as the real search does.
#define FC_TIPO "tv"

typedef struct {
  char    id[64];
  char    tipo[16];
  Stream *lista;          // malloc de n * sizeof(Stream); NULL = vaga
  int     n;
  uint64_t sessao;
  Uint32  quando;         // FC_AGORA() de quando a lista chegou
} Entrada;

// EVERYTHING BELOW IS SHARED between the UI thread (engatilhar/pegar/avancar), the
// main search thread (guardar) and the prefetch thread. One lock only, in the pattern of
// addTrava/legTrava in addons.c: the sections are short and none of them makes network calls with the lock taken.
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static Entrada cache[FONTECACHE_MAX];
typedef struct {
  Entrada resposta;
  FontecacheEscopo escopo;
  char origem[600];
} EntradaVod;
static EntradaVod vod[FONTECACHE_VOD_MAX];
static unsigned vodGeracao;

// The guide requests: at most two (one neighbour on each side). Replaced
// whole at every engatilhar: the focus has moved, the earlier neighbours no longer matter.
static char   pend[2][64];
// The base of the addon that published each neighbour, so the prefetch asks ONLY
// that one (same rule as alvoBase in addons.c; without it each prefetch went to all
// the source addons). Empty = all.
static char   pendBase[2][600];
static char   emCursoBase[600];
static Uint32 pedidoEm;

// The prefetch in progress. `emCurso` is the id on the network; `cancelar` is read by the network thread
// between one addon and the next; `criado` says whether there is a pthread_t to join
// (the fioLegCriado pattern), because a finished thread that nobody joins leaks.
static pthread_t fio;
static int    vivo, criado;
static char   emCurso[64];
static int    cancelar;
static int    emCursoVod;
static FontecacheEscopo preEscopo;
static uint64_t preSessao, pendSessao;

static int expirada(const Entrada *e, Uint32 agora) {
  return (Uint32)(agora - e->quando) > FONTECACHE_VALIDADE_MS;
}

// Com a trava tomada.
static void soltar(Entrada *e) {
  free(e->lista);
  memset(e, 0, sizeof *e);
}

// With the lock taken. Index of the valid entry for this id+type, or -1. Expired
// ones it runs into on the way are freed at once: memory that no longer serves
// does not stay occupied waiting for someone to ask for that very channel.
static int achar(const char *id, const char *tipo, Uint32 agora) {
  int i, r = -1;
  for (i = 0; i < FONTECACHE_MAX; i++) {
    if (!cache[i].lista) continue;
    if (!nv_perfil_sessao_atual(cache[i].sessao) || expirada(&cache[i], agora)) { soltar(&cache[i]); continue; }
    if (!strcmp(cache[i].id, id) && !strcmp(cache[i].tipo, tipo)) r = i;
  }
  return r;
}

static int ehCanal(const char *tipo) {
  return tipo && (!strcmp(tipo, "tv") || !strcmp(tipo, "channel"));
}

// With the lock taken. Copies the list into the right entry: the one with the same id (the
// new list replaces the old), otherwise an empty slot, otherwise the OLDEST, which is
// the closest to expiring and the one the next zap is least likely to want.
static void guardarSemTrava(const char *id, const char *tipo, const Stream *lista, int n,
                            Uint32 agora) {
  int i, alvo = -1;
  Stream *copia;
  alvo = achar(id, tipo, agora);
  if (alvo < 0)
    for (i = 0; i < FONTECACHE_MAX; i++) if (!cache[i].lista) { alvo = i; break; }
  if (alvo < 0) {
    alvo = 0;
    for (i = 1; i < FONTECACHE_MAX; i++)
      if ((Sint32)(cache[i].quando - cache[alvo].quando) < 0) alvo = i;
  }
  copia = malloc(sizeof(Stream) * (size_t)n);
  if (!copia) { printf("[fontecache] sem memoria para %d fontes de %s\n", n, id); return; }
  memcpy(copia, lista, sizeof(Stream) * (size_t)n);
  soltar(&cache[alvo]);
  snprintf(cache[alvo].id, sizeof cache[alvo].id, "%s", id);
  snprintf(cache[alvo].tipo, sizeof cache[alvo].tipo, "%s", tipo);
  cache[alvo].lista = copia;
  cache[alvo].n = n;
  cache[alvo].quando = agora;
  cache[alvo].sessao = nv_perfil_sessao_ler();
}

void fontecache_guardar_sessao(const char *id, const char *tipo, const Stream *lista, int n, uint64_t sessao) {
  if (!id || !*id || !lista || n <= 0 || !ehCanal(tipo)) return;
  if (n > FONTECACHE_FONTES_MAX) {
    // Fora, e nao cortada: ver a conta em fontecache.h.
    printf("[fontecache] %s: %d fontes passam do teto de %d; nao guardo\n",
           id, n, FONTECACHE_FONTES_MAX);
    return;
  }
  if (!nv_perfil_sessao_travar(sessao)) return;
  pthread_mutex_lock(&trava);
  guardarSemTrava(id, tipo, lista, n, FC_AGORA());
  pthread_mutex_unlock(&trava);
  nv_perfil_sessao_destravar();
}

void fontecache_guardar(const char *id, const char *tipo, const Stream *lista, int n) {
  fontecache_guardar_sessao(id, tipo, lista, n, nv_perfil_sessao_ler());
}

int fontecache_pegar(const char *id, const char *tipo, Stream **lista, int *n) {
  int i, r = FC_NADA;
  if (lista) *lista = NULL;
  if (n) *n = 0;
  if (!id || !*id || !tipo) return FC_NADA;
  pthread_mutex_lock(&trava);
  i = achar(id, tipo, FC_AGORA());
  if (i >= 0) {
    // CONSUMES: the entry leaves the cache and ownership of the list passes to the
    // caller, without copying.
    if (lista) { *lista = cache[i].lista; cache[i].lista = NULL; }
    if (n) *n = cache[i].n;
    soltar(&cache[i]);
    r = FC_ACERTO;
  } else if (vivo && !emCursoVod && !cancelar && nv_perfil_sessao_atual(preSessao) && !strcmp(emCurso, id) && !strcmp(FC_TIPO, tipo)) {
    r = FC_EM_CURSO;
  }
  pthread_mutex_unlock(&trava);
  return r;
}

int fontecache_n(void) {
  int i, k = 0;
  Uint32 agora = FC_AGORA();
  pthread_mutex_lock(&trava);
  for (i = 0; i < FONTECACHE_MAX; i++)
    if (cache[i].lista && nv_perfil_sessao_atual(cache[i].sessao) && !expirada(&cache[i], agora)) k++;
  pthread_mutex_unlock(&trava);
  return k;
}

static int ehVod(const char *tipo) {
  return tipo && (!strcmp(tipo, "movie") || !strcmp(tipo, "series"));
}

static int mesmoEscopo(const FontecacheEscopo *a, const FontecacheEscopo *b) {
  return a->sessao == b->sessao && a->perfil == b->perfil && a->addons == b->addons &&
         a->geracao == b->geracao && !strcmp(a->conta, b->conta);
}

// With the lock. An account/profile/configuration change also frees the previous
// data, instead of leaving it occupied until someone asks for the same title.
static void podarVod(const FontecacheEscopo *escopo, Uint32 agora) {
  for (int i = 0; i < FONTECACHE_VOD_MAX; i++) {
    Entrada *e = &vod[i].resposta;
    if (e->lista && ((Uint32)(agora - e->quando) >= FONTECACHE_VOD_VALIDADE_MS ||
                    !mesmoEscopo(&vod[i].escopo, escopo)))
      soltar(e);
  }
}

unsigned fontecache_vod_geracao(void) {
  unsigned g;
  pthread_mutex_lock(&trava);
  g = vodGeracao;
  pthread_mutex_unlock(&trava);
  return g;
}

void fontecache_vod_limpar(void) {
  pthread_mutex_lock(&trava);
  vodGeracao++;
  if (emCursoVod && vivo) cancelar = 1;
  for (int i = 0; i < FONTECACHE_VOD_MAX; i++) soltar(&vod[i].resposta);
  pthread_mutex_unlock(&trava);
}

static int guardarVodSemTrava(const char *id, const char *tipo, const char *origem,
                            const FontecacheEscopo *escopo,
                            const Stream *lista, int n, Uint32 quando) {
  int alvo = -1;
  Uint32 agora = FC_AGORA();
  Stream *copia;
  size_t bytes;
  origem = origem ? origem : "";
  if (!id || !*id || !ehVod(tipo) || !escopo || !lista || n <= 0 ||
      strlen(id) >= sizeof vod[0].resposta.id ||
      strlen(origem) >= sizeof vod[0].origem ||
      (size_t)n > FONTECACHE_VOD_BYTES / sizeof(Stream) ||
      (Uint32)(agora - quando) >= FONTECACHE_VOD_VALIDADE_MS) return 0;
  bytes = sizeof(Stream) * (size_t)n;
  if (!nv_perfil_sessao_atual(escopo->sessao) || escopo->geracao != vodGeracao) return 0;
  podarVod(escopo, agora);
  for (int i = 0; i < FONTECACHE_VOD_MAX; i++)
    if (vod[i].resposta.lista && !strcmp(vod[i].resposta.id, id) &&
        !strcmp(vod[i].resposta.tipo, tipo) && !strcmp(vod[i].origem, origem)) {
      alvo = i; break;
    }
  if (alvo < 0)
    for (int i = 0; i < FONTECACHE_VOD_MAX; i++)
      if (!vod[i].resposta.lista) { alvo = i; break; }
  if (alvo < 0) {
    alvo = 0;
    for (int i = 1; i < FONTECACHE_VOD_MAX; i++)
      if ((Uint32)(agora - vod[i].resposta.quando) >
          (Uint32)(agora - vod[alvo].resposta.quando)) alvo = i;
  }
  // Freed before allocating: even the replacement respects the cache ceiling.
  soltar(&vod[alvo].resposta);
  copia = malloc(bytes);
  if (copia) {
    Entrada *e = &vod[alvo].resposta;
    memcpy(copia, lista, bytes);
    snprintf(e->id, sizeof e->id, "%s", id);
    snprintf(e->tipo, sizeof e->tipo, "%s", tipo);
    e->lista = copia; e->n = n; e->quando = quando;
    vod[alvo].escopo = *escopo;
    snprintf(vod[alvo].origem, sizeof vod[alvo].origem, "%s", origem);
  }
  return copia != NULL;
}

void fontecache_vod_guardar(const char *id, const char *tipo, const char *origem,
                            const FontecacheEscopo *escopo,
                            const Stream *lista, int n, Uint32 quando) {
  pthread_mutex_lock(&trava);
  guardarVodSemTrava(id, tipo, origem, escopo, lista, n, quando);
  pthread_mutex_unlock(&trava);
}

int fontecache_vod_pegar(const char *id, const char *tipo, const char *origem,
                        const FontecacheEscopo *escopo,
                        Stream **lista, int *n, Uint32 *idade) {
  int r = FC_NADA;
  Uint32 agora = FC_AGORA();
  if (lista) *lista = NULL;
  if (n) *n = 0;
  if (idade) *idade = 0;
  if (!id || !*id || !ehVod(tipo) || !escopo || !lista || !n) return FC_NADA;
  origem = origem ? origem : "";
  pthread_mutex_lock(&trava);
  if (!nv_perfil_sessao_atual(escopo->sessao) || escopo->geracao != vodGeracao) { pthread_mutex_unlock(&trava); return FC_NADA; }
  podarVod(escopo, agora);
  for (int i = 0; i < FONTECACHE_VOD_MAX; i++) {
    Entrada *e = &vod[i].resposta;
    if (!e->lista || strcmp(e->id, id) || strcmp(e->tipo, tipo) ||
        strcmp(vod[i].origem, origem)) continue;
    *lista = malloc(sizeof(Stream) * (size_t)e->n);
    if (*lista) {
      memcpy(*lista, e->lista, sizeof(Stream) * (size_t)e->n);
      *n = e->n;
      if (idade) *idade = agora - e->quando;
      r = FC_ACERTO;
    }
    break;
  }
  pthread_mutex_unlock(&trava);
  return r;
}

void fontecache_vod_apagar(const char *id, const char *tipo, const char *origem,
                          const FontecacheEscopo *escopo) {
  if (!id || !tipo || !escopo) return;
  origem = origem ? origem : "";
  pthread_mutex_lock(&trava);
  for (int i = 0; i < FONTECACHE_VOD_MAX; i++) {
    Entrada *e = &vod[i].resposta;
    if (e->lista && mesmoEscopo(&vod[i].escopo, escopo) &&
        !strcmp(e->id, id) && !strcmp(e->tipo, tipo) &&
        !strcmp(vod[i].origem, origem)) soltar(e);
  }
  pthread_mutex_unlock(&trava);
}

// --- o fio de prefetch ------------------------------------------------------------

static int cancelado(void *u) {
  int c;
  (void)u;
  pthread_mutex_lock(&trava); c = cancelar || !nv_perfil_sessao_atual(preSessao); pthread_mutex_unlock(&trava);
  return c;
}

static void *prefetch(void *u) {
  Stream *lista = NULL;
  char id[64], base[600];
  int n, vodPedido;
  uint64_t sessao;
  FontecacheEscopo escopo;
  Uint32 inicio = FC_AGORA();
  (void)u;
  pthread_mutex_lock(&trava);
  snprintf(id, sizeof id, "%s", emCurso);
  snprintf(base, sizeof base, "%s", emCursoBase);
  sessao = preSessao; vodPedido = emCursoVod; escopo = preEscopo;
  pthread_mutex_unlock(&trava);

  n = -1;
  if (nv_perfil_sessao_atual(sessao)) {
#if defined(__GNUC__) || defined(__clang__)
    if (!addons_consultar_sessao)
      n = addons_consultar(id, vodPedido ? "series" : FC_TIPO, base, FONTECACHE_FIOS, cancelado, NULL, &lista);
    else
#endif
      n = addons_consultar_sessao(id, vodPedido ? "series" : FC_TIPO, base,
                                 FONTECACHE_FIOS, cancelado, NULL, &lista, sessao);
  }

  int atual = nv_perfil_sessao_travar(sessao);
  pthread_mutex_lock(&trava);
  if (cancelar || !atual) {
    // It yielded to a real request, or the app is closing. What came may be
    // half done: out.
    printf("[fontecache] %s: prefetch cedeu (%d fontes descartadas)\n", id, n > 0 ? n : 0);
  } else if (vodPedido) {
    if (guardarVodSemTrava(id, "series", "", &escopo, lista, n, FC_AGORA()))
      printf("[proximo] fontes do proximo pre-carregadas: %s %d fontes (%u ms)\n",
             id, n, (unsigned)(FC_AGORA() - inicio));
  } else if (n > 0) {
    guardarSemTrava(id, FC_TIPO, lista, n, FC_AGORA());
    printf("[fontecache] %s: %d fontes engatilhadas\n", id, n);
  } else {
    // Nothing or an error: does not store. The real request goes to the network and sees for itself.
    printf("[fontecache] %s: prefetch sem fontes\n", id);
  }
  emCurso[0] = 0;
  vivo = 0;
  pthread_mutex_unlock(&trava);
  if (atual) nv_perfil_sessao_destravar();
  free(lista);
  fflush(stdout);
  return NULL;
}

// WITHOUT the lock. Starts the next pending request that is not yet in the cache,
// if no thread is in the air and the focus has already settled. Whoever calls it has already ensured that
// the main search is idle and that the player is not loading.
static void tentar(void) {
  char id[64] = "", base[600] = "";
  int k, juntar;
  Uint32 agora = FC_AGORA();
  pthread_mutex_lock(&trava);
  if (!nv_perfil_sessao_atual(pendSessao) || vivo || (Uint32)(agora - pedidoEm) < FONTECACHE_ESPERA_MS) {
    pthread_mutex_unlock(&trava);
    return;
  }
  for (k = 0; k < 2 && !id[0]; k++) {
    if (!pend[k][0]) continue;
    if (achar(pend[k], FC_TIPO, agora) >= 0) { pend[k][0] = 0; continue; }   // already has it
    snprintf(id, sizeof id, "%s", pend[k]);
    snprintf(base, sizeof base, "%s", pendBase[k]);
    pend[k][0] = 0;
  }
  if (!id[0]) { pthread_mutex_unlock(&trava); return; }
  juntar = criado;
  pthread_mutex_unlock(&trava);

  // The previous thread has already finished (alive == 0), but still needs to be joined.
  if (juntar) pthread_join(fio, NULL);

  pthread_mutex_lock(&trava);
  criado = 0;
  emCursoVod = 0; preSessao = pendSessao;
  cancelar = 0;
  vivo = 1;
  snprintf(emCurso, sizeof emCurso, "%s", id);
  snprintf(emCursoBase, sizeof emCursoBase, "%s", base);
  if (pthread_create(&fio, NULL, prefetch, NULL) != 0) { vivo = 0; emCurso[0] = 0; }
  else criado = 1;
  pthread_mutex_unlock(&trava);
}

// Same thread, concurrency limit and cancellation of the guide. Called by the UI;
// never occupies the state/result of the real search in addons.c.
int fontecache_precarregar_proximo(const char *id, const FontecacheEscopo *escopo) {
  int juntar, ok;
  if (!id || !*id || strlen(id) >= sizeof emCurso || !escopo || addons_ocupado()) return 0;
  pthread_mutex_lock(&trava);
  if (vivo) { pthread_mutex_unlock(&trava); return 0; }
  juntar = criado;
  pthread_mutex_unlock(&trava);
  if (juntar) pthread_join(fio, NULL);
  pthread_mutex_lock(&trava);
  criado = 0; cancelar = 0; vivo = 1; emCursoVod = 1;
  preEscopo = *escopo; preSessao = escopo->sessao;
  snprintf(emCurso, sizeof emCurso, "%s", id);
  emCursoBase[0] = 0;
  // Neighbours of a previous guide must not start during the episode.
  pend[0][0] = pend[1][0] = 0;
  ok = pthread_create(&fio, NULL, prefetch, NULL) == 0;
  if (ok) criado = 1;
  else { vivo = 0; emCurso[0] = 0; }
  pthread_mutex_unlock(&trava);
  return ok;
}

void fontecache_cancelar_proximo(void) {
  pthread_mutex_lock(&trava);
  if (emCursoVod && vivo) cancelar = 1;
  pthread_mutex_unlock(&trava);
}

void fontecache_engatilhar(const char *idAntes, const char *baseAntes,
                           const char *idDepois, const char *baseDepois) {
  int mantem = 0;
  if (!addons_n()) return;
  pthread_mutex_lock(&trava);
  // The one BELOW first: it is where the same arrow that brought the focus here
  // keeps going, and it is the CH+ of the remote.
  snprintf(pend[0], sizeof pend[0], "%s", idDepois ? idDepois : "");
  snprintf(pend[1], sizeof pend[1], "%s", idAntes  ? idAntes  : "");
  snprintf(pendBase[0], sizeof pendBase[0], "%s", baseDepois ? baseDepois : "");
  snprintf(pendBase[1], sizeof pendBase[1], "%s", baseAntes  ? baseAntes  : "");
  pedidoEm = FC_AGORA(); pendSessao = nv_perfil_sessao_ler();
  // The prefetch that is on the network keeps going if it is still a neighbour of the new focus;
  // otherwise it stops asking the addons that are missing: it was a neighbour of a focus that
  // no longer exists, and every extra request is a cost for nothing.
  if (vivo && !cancelar) {
    mantem = (pend[0][0] && !strcmp(emCurso, pend[0])) ||
             (pend[1][0] && !strcmp(emCurso, pend[1]));
    if (!mantem) cancelar = 1;
  }
  pthread_mutex_unlock(&trava);
  // A pending request with the main search busy waits for
  // fontecache_avancar, which addons_estado calls when it is released.
  if (addons_ocupado() || player_carregando()) return;
  tentar();
}

void fontecache_avancar(void) {
  if (player_carregando()) return;
  tentar();
}

void fontecache_ceder(void) {
  pthread_mutex_lock(&trava);
  if (vivo) cancelar = 1;
  pthread_mutex_unlock(&trava);
}

void fontecache_abrir_sessao(void) {
  int i;
  pthread_mutex_lock(&trava);
  cancelar = 1;
  pend[0][0] = pend[1][0] = 0; pendSessao = 0;
  for (i = 0; i < FONTECACHE_MAX; i++) soltar(&cache[i]);
  vodGeracao++;
  for (i = 0; i < FONTECACHE_VOD_MAX; i++) soltar(&vod[i].resposta);
  pthread_mutex_unlock(&trava);
}

void fontecache_encerrar(void) {
  int juntar, i;
  pthread_mutex_lock(&trava);
  cancelar = 1;
  juntar = criado;
  pend[0][0] = pend[1][0] = 0;
  pthread_mutex_unlock(&trava);
  if (juntar) pthread_join(fio, NULL);
  pthread_mutex_lock(&trava);
  criado = vivo = 0;
  emCurso[0] = 0;
  for (i = 0; i < FONTECACHE_MAX; i++) soltar(&cache[i]);
  vodGeracao++;
  for (i = 0; i < FONTECACHE_VOD_MAX; i++) soltar(&vod[i].resposta);
  pthread_mutex_unlock(&trava);
}
