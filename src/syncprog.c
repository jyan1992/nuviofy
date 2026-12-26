#include "syncprog.h"
#include "vistoep.h"
#include "progresso.h"
#include "catalogo.h"
#include "sessao.h"
#include "perfis.h"
#include "perfisessao.h"
#include <pthread.h>
#include "dados.h"
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SP_MAX 240
#define PREFIXO_EPISODIO "__nuvio_episode__:"
// The web does not sync a title shorter than one minute (MIN_PROGRESS_SYNC_DURATION_MS).
#define DUR_MINIMA_SEG 60.0

static ProgRegistro caixa[SP_MAX];
static int nCaixa;
static NvPerfilSessao caixaSessao;
static pthread_mutex_t caixaTrava = PTHREAD_MUTEX_INITIALIZER;

static int ok2xx(const char *r, int st) { return r && st >= 200 && st < 300; }
static char *contaRpc(const SyncProgRemocao *, const char *, const char *, int *);
static int pedidoContaAtual(const SyncProgRemocao *);


// updated_at wins over last_watched, as in rowFreshness on the web. The number may
// come in seconds or in ms (mapProgressRow handles both); text is ISO.
static long long lerInstanteMs(const char *p, const char *f) {
  static const char *chaves[] = { "updated_at", "last_watched", "last_watched_at" };
  unsigned i;
  for (i = 0; i < sizeof chaves / sizeof *chaves; i++) {
    char txt[64];
    double v;
    // Text first: js_num accepts a value in quotes and would read "2026-09-04T..." as
    // 2026. An ISO date has '-' or 'T'; a number in quotes does not.
    if (js_texto(p, f, chaves[i], txt, sizeof txt) && txt[0]) {
      if (strchr(txt, '-') || strchr(txt, 'T')) { long long ms = js_ms_iso(txt); if (ms > 0) return ms; continue; }
      v = strtod(txt, NULL);
    } else {
      v = js_num(p, f, chaves[i], -1.0);
    }
    if (v > 0) {
      double ms = v > 1000000000000.0 ? v : v * 1000.0;
      if (isfinite(ms) && ms < (double)LLONG_MAX) return (long long)ms;
    }
  }
  return 0;
}

// Absence/null allow the contract's fallback; a present invalid value must not
// become "absent" and overwrite a valid position with zero.
static int lerNumero(const char *p, const char *f, const char *chave,
                     double padrao, double *saida) {
  char cru[8];
  if (!js_tem(p, f, chave) ||
      (js_bruto(p, f, chave, cru, sizeof cru) && !strcmp(cru, "null"))) {
    *saida = padrao;
    return 1;
  }
  *saida = js_num(p, f, chave, NAN);
  return isfinite(*saida);
}

static int lerCoordenada(const char *p, const char *f, const char *chave, int *saida) {
  double v;
  if (!lerNumero(p, f, chave, -1.0, &v)) return 0;
  if (!isfinite(v) || v < INT_MIN || v > INT_MAX) return 0;
  *saida = (int)v;
  return v == *saida;
}

int syncprog_puxar_sessao(int perfil, uint64_t sessao) {
  Jsw w;
  char *r;
  int st = 0, k = 0;
  ProgRegistro *novo;
  SyncProgRemocao dono;
  if (!syncprog_remocao_capturar(&dono) || dono.perfil != perfil || dono.sessao != sessao) return -1;
  const char *p;

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", perfil);
  jsw_obj_fim(&w);
  r = contaRpc(&dono, "sync_pull_watch_progress", jsw_texto_final(&w), &st);
  memset(dono.jwt, 0, sizeof dono.jwt);
  jsw_livre(&w);
  if (!ok2xx(r, st)) { free(r); return -1; }

  novo = calloc(SP_MAX, sizeof *novo);
  if (!novo) { free(r); return -1; }
  for (p = js_raiz_array(r); p && k < SP_MAX; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    ProgRegistro *d = &novo[k];
    double pos, dur;
    char id[40];
    if (!js_texto(p, f, "content_id", id, sizeof id) || !id[0]) continue;
    // The web accepts position_ms/duration_ms and position/duration; the first ones win
    // when they exist, because in this RPC the seconds already come in milliseconds, and
    // mixing the two units produces 100% progress on everything.
    if (!lerNumero(p, f, "position_ms", -1.0, &pos) ||
        !lerNumero(p, f, "duration_ms", -1.0, &dur)) continue;
    if (pos < 0 && !lerNumero(p, f, "position", 0, &pos)) continue;
    if (dur < 0 && !lerNumero(p, f, "duration", 0, &dur)) continue;
    pos /= 1000.0;
    dur /= 1000.0;
    if (!isfinite(pos) || !isfinite(dur) || dur <= 1.0 ||
        pos >= (double)LLONG_MAX / 1000.0 || dur >= (double)LLONG_MAX / 1000.0) continue;
    memset(d, 0, sizeof *d);
    d->perfil = perfil;
    // content_id may come composed from an old client ("tt123:4:9"): it is cut, and the
    // season/episode from there is used if the columns do not come.
    { int tI = 0, eI = 0;
      prog_content_id(d->contentId, sizeof d->contentId, id, &tI, &eI);
      if (!lerCoordenada(p, f, "season", &d->temporada) ||
          !lerCoordenada(p, f, "episode", &d->episodio)) continue;
      if (d->episodio <= 0) { d->temporada = tI; d->episodio = eI; } }
    if (d->episodio <= 0) { d->temporada = 0; d->episodio = 0; }
    if (d->temporada < 0) d->temporada = 0;
    snprintf(d->tipo, sizeof d->tipo, "%s", d->episodio > 0 ? "series" : "movie");
    // The key is ALWAYS recalculated, never copied from the server: an old row written by
    // this same app carried "tt123:4:9" in progress_key, and adopting that would
    // perpetuate the duplicate we are fixing.
    prog_chave(d->chave, sizeof d->chave, d->contentId, d->temporada, d->episodio);
    d->posSeg = pos < 0 ? 0 : pos;
    d->durSeg = dur;
    d->lastWatchedMs = lerInstanteMs(p, f);
    d->pendente = 0;
    k++;
  }
  free(r);
  // Empty deletes nothing: whoever consumes it only applies what came.
  if (!nv_perfil_sessao_travar(sessao)) { free(novo); return -1; }
  if (!pedidoContaAtual(&dono)) { nv_perfil_sessao_destravar(); free(novo); return -1; }
  pthread_mutex_lock(&caixaTrava);
  memcpy(caixa, novo, sizeof *novo * (size_t)k);
  nCaixa = k;
  caixaSessao = sessao;
  pthread_mutex_unlock(&caixaTrava);
  nv_perfil_sessao_destravar();
  free(novo);
  return k;
}

int syncprog_empurrar_sessao(int perfil, uint64_t sessao) {
  ProgRegistro *pend = malloc(sizeof *pend * PROG_MAX);
  if (!pend) return -1;
  SyncProgRemocao dono;
  Jsw w;
  char *r;
  int n, i, k = 0, st = 0;

  if (!nv_perfil_sessao_travar(sessao)) { free(pend); return -1; }
  if (!syncprog_remocao_capturar(&dono) || dono.perfil != perfil || dono.sessao != sessao) {
    nv_perfil_sessao_destravar(); free(pend); return -1;
  }
  n = perfil == perfis_ativo() ? prog_pendentes(pend, PROG_MAX) : 0;
  nv_perfil_sessao_destravar();
  if (n <= 0) { memset(&dono, 0, sizeof dono); free(pend); return 0; }   // empty never becomes a push; deletion has its own RPC

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", dono.perfil);
  jsw_cs(&w, "p_origin_client_id", dados_cliente_id());
  jsw_chave(&w, "p_entries");
  jsw_arr_ini(&w);
  for (i = 0; i < n; i++) {
    const ProgRegistro *p = &pend[i];
    char video[96];
    if (p->perfil != dono.perfil) continue;
    if (p->durSeg < DUR_MINIMA_SEG) continue;   // noise: the web does not send it either
    // Casa (#843): same format as the official Nuvio TV, <id>:S:E, so that the series
    // started here can be resumed in the official app.
    if (p->episodio > 0 && p->contentId[0])
      snprintf(video, sizeof video, "%s:%d:%d", p->contentId, p->temporada, p->episodio);
    else if (p->episodio > 0) snprintf(video, sizeof video, PREFIXO_EPISODIO "%d:%d", p->temporada, p->episodio);
    else                 snprintf(video, sizeof video, "%s", p->contentId);
    jsw_obj_ini(&w);
    jsw_cs(&w, "content_id", p->contentId);
    jsw_cs(&w, "content_type", p->tipo);
    jsw_cs(&w, "video_id", video);
    if (p->episodio > 0) { jsw_ci(&w, "season", p->temporada); jsw_ci(&w, "episode", p->episodio); }
    else                 { jsw_chave(&w, "season"); jsw_nulo(&w);
                           jsw_chave(&w, "episode"); jsw_nulo(&w); }
    jsw_ci(&w, "position", (long long)(p->posSeg * 1000.0));
    jsw_ci(&w, "duration", (long long)(p->durSeg * 1000.0));
    jsw_ci(&w, "last_watched", p->lastWatchedMs > 0 ? p->lastWatchedMs : prog_agora_ms());
    jsw_cs(&w, "progress_key", p->chave);
    jsw_obj_fim(&w);
    // Compacting only what was sent preserves the copy used to confirm the push. k <= i,
    // so it does not step on an entry not yet processed.
    if (k != i) pend[k] = *p;
    k++;
  }
  jsw_arr_fim(&w);
  jsw_obj_fim(&w);
  if (k == 0) { jsw_livre(&w); memset(&dono, 0, sizeof dono); free(pend); return 0; }
  r = contaRpc(&dono, "sync_push_watch_progress", jsw_texto_final(&w), &st);
  memset(dono.jwt, 0, sizeof dono.jwt);
  jsw_livre(&w);
  if (!ok2xx(r, st)) {
    printf("[sync] push de progresso falhou (HTTP %d)\n", st);
    free(r); free(pend);
    return -1;
  }
  free(r);
  // Confirming an old copy does not clear a newer write made by the player on the same
  // key during the trip.
  NvPerfilSessao agora = nv_perfil_sessao_ler();
  if (nv_perfil_sessao_travar(agora)) {
    if (pedidoContaAtual(&dono)) prog_confirmar_empurrados(pend, k);
    nv_perfil_sessao_destravar();
  }
  free(pend); return k;
}

// DELETES A PROGRESS ENTRY ON THE ACCOUNT. The other half of issue #22: without this,
// removing an item from "Continuar assistindo" deleted the local record, and the
// account's entry brought it back on the next cycle, exactly as Trakt's did.
//
// `p_keys` is the progress key (prog_chave), the same one the push sends in
// `progress_key`, and not the content_id. Sending the id would delete all the
// episodes of the series.
// The public backend contract and the official Android TV client both pass
// p_profile_id here. Omitting it invokes the SQL default (profile 1).
extern int sessao_identidade_local_copiar(char *, size_t, char *, size_t) NV_PERFIL_OPCIONAL;
extern const char *sessao_usuario(void) NV_PERFIL_OPCIONAL;
extern int sessao_token_copiar(char *, size_t) NV_PERFIL_OPCIONAL;
extern void sessao_token_recusado(const char *) NV_PERFIL_OPCIONAL;
extern char *nuvem_rpc_com(const char *, const char *, const char *, int *) NV_PERFIL_OPCIONAL;
int syncprog_remocao_capturar(SyncProgRemocao *p) {
  if (!p) return 0;
  memset(p, 0, sizeof *p); p->sessao = nv_perfil_sessao_ler();
  if (!nv_perfil_sessao_travar(p->sessao)) return 0;
  p->perfil = perfis_ativo();
  if (sessao_identidade_local_copiar)
    p->autenticada = sessao_identidade_local_copiar(p->usuario, sizeof p->usuario, p->jwt, sizeof p->jwt);
  else snprintf(p->usuario, sizeof p->usuario, "%s", sessao_usuario ? sessao_usuario() : ""); // account-free fixture
  nv_perfil_sessao_destravar();
  return 1;
}
static int pedidoContaAtual(const SyncProgRemocao *p) {
  if (!sessao_identidade_local_copiar) return 1; // isolated fixtures
  char usuario[80], jwt[3000];
  int atual = sessao_identidade_local_copiar(usuario, sizeof usuario, jwt, sizeof jwt) && !strcmp(usuario, p->usuario);
  memset(jwt, 0, sizeof jwt); return atual;
}
static char *contaRpc(const SyncProgRemocao *p, const char *funcao, const char *corpo, int *status) {
  char *r = NULL; *status = 0;
  if (p->autenticada && p->jwt[0] && nuvem_rpc_com) {
    const char *jwt = p->jwt;
    char atualUsuario[80], novo[3000], confirmado[3000];
    // Refresh is worker-only and only useful while the original account is
    // still current. A profile switch alone keeps the immutable destination;
    // a different login never supplies authentication for this old gesture.
    if (sessao_identidade_local_copiar && sessao_token_copiar &&
        sessao_identidade_local_copiar(atualUsuario, sizeof atualUsuario, novo, sizeof novo) &&
        !strcmp(atualUsuario, p->usuario) && sessao_token_copiar(novo, sizeof novo) &&
        sessao_identidade_local_copiar(atualUsuario, sizeof atualUsuario, confirmado, sizeof confirmado) &&
        !strcmp(atualUsuario, p->usuario) && !strcmp(novo, confirmado)) jwt = confirmado;
    r = nuvem_rpc_com(funcao, corpo, jwt, status);
    if (*status == 401 && sessao_token_recusado && sessao_identidade_local_copiar &&
        sessao_identidade_local_copiar(atualUsuario, sizeof atualUsuario, novo, sizeof novo) &&
        !strcmp(atualUsuario, p->usuario) && !strcmp(novo, jwt)) {
      sessao_token_recusado(jwt);
      if (sessao_identidade_local_copiar(atualUsuario, sizeof atualUsuario, novo, sizeof novo) &&
          !strcmp(atualUsuario, p->usuario) && strcmp(novo, jwt)) {
        free(r); r = nuvem_rpc_com(funcao, corpo, novo, status);
      }
    }
    memset(novo, 0, sizeof novo); memset(confirmado, 0, sizeof confirmado);
  }
  // Existing isolated fixtures provide only sessao_rpc. A complete app always
  // has local identity copy and never resolves a destination account here.
  else if (!sessao_identidade_local_copiar && nv_perfil_sessao_atual(p->sessao) && p->perfil == perfis_ativo())
    r = sessao_rpc(funcao, corpo, status);
  return r;
}
int syncprog_remover_pedido(const SyncProgRemocao *p, const char *chave) {
  if (!p || p->perfil < 1 || !chave || !*chave) return 0;
  Jsw w; int st = 0; char *r = NULL;
  jsw_iniciar(&w); jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", p->perfil);
  jsw_chave(&w, "p_keys"); jsw_arr_ini(&w); jsw_str(&w, chave); jsw_arr_fim(&w); jsw_obj_fim(&w);
  r = contaRpc(p, "sync_delete_watch_progress", jsw_texto_final(&w), &st);
  jsw_livre(&w); int ok = ok2xx(r, st); free(r);
  printf("[sync] progresso removido da conta no perfil %d: %s -> %s (HTTP %d)\n", p->perfil, chave, ok ? "ok" : "falhou", st);
  fflush(stdout); return ok;
}
int syncprog_remover_sessao(const char *chave, int perfil, uint64_t sessao, const char *usuario) {
  SyncProgRemocao p;
  if (!syncprog_remocao_capturar(&p)) return 0;
  int correto = p.perfil == perfil && p.sessao == sessao && !strcmp(p.usuario, usuario ? usuario : "");
  int ok = correto ? syncprog_remover_pedido(&p, chave) : 0;
  memset(&p, 0, sizeof p); return ok;
}
int syncprog_remover(const char *chave) {
  SyncProgRemocao p;
  if (!syncprog_remocao_capturar(&p)) return 0;
  int ok = syncprog_remover_pedido(&p, chave); memset(&p, 0, sizeof p); return ok;
}

// Marcar/desmarcar visto na conta mora em contapend.c (jornal persistido).

int syncprog_puxar(void) {
  return syncprog_puxar_sessao(perfis_ativo(), nv_perfil_sessao_ler());
}
int syncprog_empurrar(void) {
  return syncprog_empurrar_sessao(perfis_ativo(), nv_perfil_sessao_ler());
}

int syncprog_aplicar(int *casaram) {
  int i, aceitos = 0, noCatalogo = 0, perfil = perfis_ativo();
  NvPerfilSessao sessao = nv_perfil_sessao_ler();
  if (casaram) *casaram = 0;
  if (!nv_perfil_sessao_travar(sessao)) return 0;
  pthread_mutex_lock(&caixaTrava);
  if (caixaSessao != sessao) nCaixa = 0;
  // Casa (18/12/2026): one file write for the whole answer (see prog_lote_comecar) and the cost in the log,
  // because this runs on the main thread right after the Home opens.
  struct timespec t0, t1;
  clock_gettime(CLOCK_MONOTONIC, &t0);
  if (nCaixa) prog_lote_comecar();
  for (i = 0; i < nCaixa; i++) {
    // The answer belongs to the profile that made the request. The choice on the TV can
    // change while the RPC is in flight, or before this consumption on the main thread.
    if (caixa[i].perfil != perfil) continue;
    if (!prog_aplicar_remoto(&caixa[i])) continue;
    aceitos++;
    { int idx = cat_indice_por_imdb(caixa[i].contentId);
      if (idx >= 0) {
        cat_aplicar_progresso(idx, caixa[i].posSeg, caixa[i].durSeg,
                              caixa[i].temporada, caixa[i].episodio);
        noCatalogo++;
      } }
  }
  if (nCaixa) {
    prog_lote_terminar();
    clock_gettime(CLOCK_MONOTONIC, &t1);
    printf("[sync] progresso: %d linhas, %d aceitas, %d no catalogo, %.1f ms no fio principal\n", nCaixa, aceitos, noCatalogo,
           (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6);
  }
  nCaixa = 0;
  if (casaram) *casaram = noCatalogo;
  pthread_mutex_unlock(&caixaTrava);
  nv_perfil_sessao_destravar();
  return aceitos;
}

int syncprog_puxadas(void) {
  pthread_mutex_lock(&caixaTrava);
  int n = nv_perfil_sessao_atual(caixaSessao) ? nCaixa : 0;
  pthread_mutex_unlock(&caixaTrava);
  return n;
}
void syncprog_esquecer(void) {
  pthread_mutex_lock(&caixaTrava); nCaixa = 0; pthread_mutex_unlock(&caixaTrava);
}
