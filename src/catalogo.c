#define NV_DUBLE_SESSAO
#define NV_DUBLE_CONTAPEND
#include "jfid.h"
#include "catalogo.h"
#include "idbase.h"
#include "tendencia.h"
#include "artereserva.h"
// WEAK: the light tests compile catalogo.c on their own (tests/catcache.sh and five
// siblings) and do not want any ordering history. In the whole app tendencia.c defines
// the real one, and it wins over this one.
__attribute__((weak)) void tend_registrar(const CatFileira *f, const CatItem *itens) { (void)f; (void)itens; }
__attribute__((weak)) int arte_reserva_registrar(const char *url, const char *imdb, int poster) { (void)url; (void)imdb; (void)poster; return 1; }
#include "idioma.h"
#include "descoberta.h"
#include "progresso.h"
// The disk cache depends on these three: dados.h says WHERE it can be written,
// sessao.h and perfis.h say WHO it belongs to and what is stored. See the long note
// about caminhoCache further down.
#include "dados.h"
#include "androidcache.h"
#include "sessao.h"
#include "perfis.h"
#include "perfisessao.h"
#include <pthread.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <fcntl.h>

static int mesmoTitulo(const char *a, const char *b);
static ProgRegistro *lerProgresso(int *k);
static int aplicarProgressoEm(CatItem *v, int m, const ProgRegistro *regs, int k);
static int removidoVence(const CatItem *c, const void *u);

// --- WHO MAY SWAP THE VECTOR -------------------------------------------------------
// Two publishers can meet: the discovery thread (cat_definir_tudo) and the thread that
// rebuilds only the "Continuar assistindo" row (cat_trocar_continuar, see
// desc_refazer_continuar). The lock is only BETWEEN publishers: the drawing never takes
// it and keeps reading through the write-order protocol: `n` is zeroed before the pointer
// is swapped, and the old block is not freed on the spot.
static pthread_mutex_t pubTrava = PTHREAD_MUTEX_INITIALIZER;

// WAIT ON THE PUBLISH LOCK, MEASURED. trylock first: the normal case (free) costs no clock
// at all. Only a real wait is timed, and only one above 8 ms becomes a log line (at most
// one per second): that is what separates "the main thread stood still waiting for the
// catalog" from "it was something else".
// `catFioPrincipal` is filled in by cat_quadro (which runs on the drawing thread).
#include <time.h>
static pthread_t catFioPrincipal;
static int catFioPrincipalOk;
double cat_relogio_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}
static void catTravar(void) {
  double t0, ms;
  static double ultimoLog;
  if (pthread_mutex_trylock(&pubTrava) == 0) return;
  t0 = cat_relogio_ms();
  pthread_mutex_lock(&pubTrava);
  ms = cat_relogio_ms() - t0;
  if (ms > 8.0 && t0 - ultimoLog > 1000.0) {
    ultimoLog = t0;
    printf("[perf] cat: espera de %.0f ms pela trava de publicacao (%s)\n", ms,
           catFioPrincipalOk && pthread_equal(pthread_self(), catFioPrincipal)
             ? "fio principal" : "outro fio");
    fflush(stdout);
  }
}
#include <string.h>
#include <stdlib.h>
#ifdef NV_CAT_TEST_ANTES_TRAVA
// Teste (tests/catcorrida.c): outra troca de bloco entre a entrada e a trava.
extern void NV_CAT_TEST_ANTES_TRAVA(void);
#define CAT_TESTE_ANTES_TRAVA() NV_CAT_TEST_ANTES_TRAVA()
#else
#define CAT_TESTE_ANTES_TRAVA() ((void)0)
#endif
#ifdef NV_CAT_TEST_CACHE_MEIO
// Test (tests/catcachecorrida.c): another thread touches the catalog in the middle of the
// cache encoding.
extern void NV_CAT_TEST_CACHE_MEIO(void);
#define CAT_TESTE_CACHE_MEIO() NV_CAT_TEST_CACHE_MEIO()
#else
#define CAT_TESTE_CACHE_MEIO() ((void)0)
#endif

// --- WHEN THE OLD BLOCK MAY DIE ----------------------------------------------------
// The block swapped out used to die at the NEXT swap. That protected the reader from ONE
// swap, and the drawing needs more: it takes `cat_item(i)->backdrop` at the start of the
// frame and only hands it to tex_obter_* further on, and a C9 frame can take more than
// 100 ms. Two swaps in that window (the per-row publication at startup, the assembly
// publishing together with the "Continuar assistindo" thread, or a cat_acrescentar* from
// another thread) and the block was freed underneath it.
//
// Worse: there were THREE garbage lists (lixoTroca, lixoLote, lixoAcr), each freed by the
// next swap OF ITS OWN KIND, and the "one swap" guard did not always hold.
//
// The symptom in the field (1.3.3, 1.4.1, 1.4.3, always right after the home rebuilds with
// the catalogs from the addons):
//   [tex] decode falhou (Couldn't open ���̑C) tam=-1 magica=00000000: ���̑C
// `backdrop` is the FIRST field of CatItem, so the backdrop of item 0 (the highlight, the
// first card of "Continuar assistindo") is the first byte of the block, where the allocator
// writes its pointers after the free. The texture cache copied those bytes as a path.
// tests/catvida.sh reproduces it with ASan.
//
// Now the block goes onto a single list and is freed only by cat_quadro(), on the drawing
// thread, once the frame in which it was swapped has FINISHED. The most recent one is always
// kept, so that readers outside the drawing keep the slack of one swap they already had.
// The cap exists so that memory does not grow if the drawing stops producing frames;
// hitting it is a sign of something badly wrong.
#define CAT_APOSENTADOS_MAX 16
static CatItem *aposentados[CAT_APOSENTADOS_MAX];
static int nAposentados;

// Sob pubTrava.
static void aposentar(CatItem *bloco) {
  if (!bloco) return;
  if (nAposentados == CAT_APOSENTADOS_MAX) {
    static int avisou;
    if (!avisou) {
      avisou = 1;
      printf("[cat] %d blocos trocados sem virada de quadro; liberando o mais velho\n",
             CAT_APOSENTADOS_MAX);
      fflush(stdout);
    }
    free(aposentados[0]);
    memmove(aposentados, aposentados + 1,
            sizeof aposentados[0] * (size_t)(CAT_APOSENTADOS_MAX - 1));
    nAposentados--;
  }
  aposentados[nAposentados++] = bloco;
}

// Runs at the start of the frame, so everything on the list was swapped during a frame that
// has already ended. Only the most recent one is kept (the slack of one swap).
void cat_quadro(void) {
  int k;
  if (!catFioPrincipalOk) { catFioPrincipal = pthread_self(); catFioPrincipalOk = 1; }
  catTravar();
  if (nAposentados > 1) {
    for (k = 0; k < nAposentados - 1; k++) free(aposentados[k]);
    aposentados[0] = aposentados[nAposentados - 1];
    nAposentados = 1;
  }
  pthread_mutex_unlock(&pubTrava);
}

int cat_blocos_aposentados(void) {
  int q;
  catTravar();
  q = nAposentados;
  pthread_mutex_unlock(&pubTrava);
  return q;
}

// Allocated as it comes, not sized by a guessed number.
static CatItem *itens;
static int n;
static CatFileira fils[CAT_FIL_MAX];
static int nFils;
static int nAlocado;
// 1 while the catalog on screen came from the disk cache, and not from the network of this
// session. See the note in catalogo.h.
static int veioDoCache;
// Casa (2026-12-18): 1 while the start-up cache is being published (main thread): cat_definir_tudo skips the trend files.
// Thread-local: another thread publishing at the same moment (discovery) must not skip its trends.
static _Thread_local int publicandoCache;

// Guarantees room for `quero` items. Returns 0 if it could not (and the caller keeps what it
// already had, which is better than losing everything).
static void garantirFaixas(int quantos);
static void zerarFaixas(int quantos);

static int garantirEspaco(int quero) {
  CatItem *novo;
  int alvo;
  if (quero <= nAlocado) return 1;
  if (quero > CAT_MAX) quero = CAT_MAX;
  alvo = nAlocado ? nAlocado * 2 : 64;
  while (alvo < quero) alvo *= 2;
  novo = realloc(itens, sizeof(CatItem) * (size_t)alvo);
  if (!novo) return 0;
  memset(novo + nAlocado, 0, sizeof(CatItem) * (size_t)(alvo - nAlocado));
  itens = novo;
  nAlocado = alvo;
  return 1;
}
static char dirGravacao[512];

// Episodes of all titles in a single vector, with a range per title. A [title][episode]
// matrix would waste memory in the worst case on 40 titles of which most are films with no
// episodes at all.
// 2400: keeps long lists such as S1E1..S1E2001 (#391). Paired with VIDEOS_MAX (descoberta.c),
// without changing the invalidation of the ranges on return.
#define CAT_EP_MAX 2400
static CatEp eps[CAT_EP_MAX];
// Episode ranges per title, the same size as the item vector, which now grows, so these too.
static int  *epIni, *epQtd, nEps;

// --- THE EPISODE LOCK (#203) -------------------------------------------------------
// epIni/epQtd/nFaixas/nEps and the CONTENT of eps[] are only touched under epTrava.
//
// The race, proven with TSAN across the whole app: garantirFaixas (realloc of epIni/epQtd)
// ran on the "Continuar assistindo" thread (cat_trocar_continuar, AFTER releasing pubTrava)
// while the drawing, with no lock at all, did cat_n_episodios -> epQtd[i]. A realloc that
// moves the block = a read of freed memory on the main thread; and cat_definir_episodios
// (the buscarEps thread, one per series page) was writing epIni[i]/epQtd[i] into the pointer
// that had just been freed = a WRITE into freed heap, which only blows up later, in some
// free() (aquecer_pedir, the SIGSEGVs of #271).
//
// Mutex and not copy-on-write because what is stored is small and hot: the reader takes the
// lock, reads TWO integers and releases (tens of ns without contention); the longest writer
// is the memcpy of up to CAT_EP_MAX episodes.
// No network, disk, printf or drawing inside it.
//
// LOCK ORDER (outside in; never the reverse):
//   contTrava (descoberta.c)  ->  pubTrava  ->  epTrava
// epTrava is a LEAF: while it is held nothing that takes a lock is called. histTrava (below)
// is never taken together with pubTrava/epTrava. cat_n_episodios and cat_episodio may be called
// with pubTrava held (they respect the order).
// The locks outside this file that run nearby (verTrava in streams.c, the `trava` of vistoep.c)
// may be held when epTrava is taken; the reverse never happens, because while epTrava is held
// you do not leave catalogo.c.
//
// What the reader gets from cat_episodio is a pointer into eps[], which is STATIC: it is never
// freed, so holding the pointer across a frame is not use of freed memory. The content of a slot
// is only rewritten when the vector wraps around (nEps + qtd > CAT_EP_MAX), and that is why the
// catalog swap NO LONGER zeroes nEps, only the ranges. See cat_definir_episodios.
// What REMAINS (accepted, not proven on TV): whoever holds the pointer while the slot is rewritten
// on the wrap reads text mixed for one frame. It is not freed heap and it does not grow; copying
// it out would change the 35 call sites.
static pthread_mutex_t epTrava = PTHREAD_MUTEX_INITIALIZER;
// GOES UP ON EVERY SWAP OF THE WHOLE CATALOG. Whoever keeps an index (the detail page does) needs
// to know it is no longer valid, and, for the episodes, that their range was ZEROED too and nobody
// is going to ask again on their own.
static unsigned catRevisao;
// Atomic (#203): incremented from different threads (discovery, "Continuar assistindo", the main
// thread when it removes a card) and read by the drawing on every frame. TSAN caught
// cat_trocar_continuar x cat_revisao; a non-atomic increment from two threads could still lose a
// bump, and a lost bump is a home that does not rebuild.
static void revisaoSobe(void) { __atomic_add_fetch(&catRevisao, 1u, __ATOMIC_RELEASE); }
// GENERATION OF THE EPISODE RANGES (2.0.3): goes up EVERY time a range is erased: swapping the block
// (zerarFaixas) and, mainly, the WRAP of the common vector in cat_definir_episodios, which zeroes the
// ranges of ALL titles without touching catRevisao. Whoever shows episodes (detail, player) only asked
// again when the revision moved: the wrap erased the list of the open series and nobody asked for it
// again (owner's TCL, 08/10: series page opened from the island without the episode cards, and
// "[posplay] sem lista de episodios" in the player).
// Since 1a5d1670 the catalog swap no longer zeroes nEps, so the wrap is no longer rare: it happens every
// CAT_EP_MAX episodes published in the session.
static unsigned epGeracao;
// CONTENT VERSION of the episodes (review #205, finding 4): goes up on EVERY write, including redefining
// the same list with the duration filled in (the metadata arrives after the source opens) and removing an
// item from the middle. For whoever keeps a cache DERIVED from the episodes (expected duration from the
// source, player.c) to recompute in O(1). Not to be confused with epGeracao above: that one only goes up
// when lists are LOST (zerarFaixas, the wrap of the common vector) and makes whoever shows episodes ASK
// AGAIN over the network.
static unsigned epVersao;
static void epVersaoSobe(void) { __atomic_add_fetch(&epVersao, 1u, __ATOMIC_RELEASE); }
unsigned cat_versao_episodios(void) { return __atomic_load_n(&epVersao, __ATOMIC_ACQUIRE); }
static void epGeracaoSobe(void) { epVersaoSobe(); __atomic_add_fetch(&epGeracao, 1u, __ATOMIC_RELEASE); }
unsigned cat_geracao_episodios(void) { return __atomic_load_n(&epGeracao, __ATOMIC_ACQUIRE); }
// GOES UP ON EVERY CHANGE TO AN ITEM, and not only on the swap of the block: list mark (naLista),
// progress, an item added or replaced. It exists so that whoever shows a LIST DERIVED from the catalog
// (the Salvos panel) can ask "did anything change?" in O(1) per frame, instead of comparing the count and
// the first item. The snapshot the panel used did not see a change of mark and, when it did fire, the
// rebuild walked the whole catalog (2000 items of 15 KB each, a cache miss per item on the TV's ARM).
// Atomic: discovery writes from another thread. See cat_revisao_itens in catalogo.h.
static unsigned catMudancas;
static void mudou(void) { __atomic_add_fetch(&catMudancas, 1u, __ATOMIC_RELEASE); }

// Playback progress is a position, not proof that the title was marked as watched. The Trakt history is
// kept separate, by stable identity, so that a catalog swap does not turn an index into an identity, and
// so that a high progress does not mask a known real history.
typedef struct {
  char imdb[32];
  char tipo[8];
  int conhecido;
  int visto;
} CatHistorico;

// ITS OWN CAP, and not CAT_MAX (#212). The table now receives the WHOLE map of films watched on Trakt
// (/sync/watched/movies, trakt.c), and heavy viewers go past 2000 films; the catalog has nothing to do with it.
#define HIST_MAX 8192
// HASH INDEX (#212): the watched badge is read per poster, per frame, and the earlier linear search (up to
// HIST_MAX strcmp per poster) would cost fps on a full row. Open addressing, 2x the capacity; each bucket
// stores position+1 (0 = empty). Reading, insertion and reset share histTrava, so no consumer ever observes a
// half-written key.
#define HIST_BALDES (HIST_MAX * 2)
static CatHistorico historico[HIST_MAX];
static int nHistorico;
static int histBalde[HIST_BALDES];
// The hash stays O(1), but the table is mutable: concurrent writers and an identity change cannot publish a key
// while another thread is clearing it.
static pthread_mutex_t histTrava = PTHREAD_MUTEX_INITIALIZER;
static unsigned long long histGeracao = 1;
static char histUsuario[128];
static int histPerfil;

void cat_historico_contexto(const char *usuario, int perfil) {
  const char *u = usuario ? usuario : "";
  pthread_mutex_lock(&histTrava);
  if (histPerfil != perfil || strcmp(histUsuario, u)) {
    snprintf(histUsuario, sizeof histUsuario, "%s", u);
    histPerfil = perfil;
    if (!++histGeracao) ++histGeracao;
    nHistorico = 0;
    memset(histBalde, 0, sizeof histBalde);
    mudou();
  }
  pthread_mutex_unlock(&histTrava);
}

unsigned long long cat_historico_geracao(void) {
  unsigned long long g;
  pthread_mutex_lock(&histTrava);
  g = histGeracao;
  pthread_mutex_unlock(&histTrava);
  return g;
}

static void id_base(const char *origem, char *destino, size_t tam) {
  size_t n = 0;
  if (!destino || tam == 0) return;
  if (origem) {
    while (origem[n] && origem[n] != ':' && n + 1 < tam) n++;
    memcpy(destino, origem, n);
  }
  destino[n] = 0;
}

static const char *tipo_base(const char *tipo) {
  if (tipo && (!strcmp(tipo, "series") || !strcmp(tipo, "show"))) return "series";
  return "movie";
}

// "movie"/"series"/"show" are certain types; anything else ("anime" from AIOMetadata
// catalogs, empty) is a catalog guess that buscarEps resolves via /meta (10da34b0).
static int tipo_certo(const char *tipo) {
  return tipo && (!strcmp(tipo, "movie") || !strcmp(tipo, "series") || !strcmp(tipo, "show"));
}

static unsigned hist_hash(const char *id, const char *tipo) {
  unsigned h = 2166136261u;
  while (*id) { h ^= (unsigned char)*id++; h *= 16777619u; }
  h ^= (unsigned char)tipo[0];
  h *= 16777619u;
  return h;
}

static int historico_pos(const char *imdb, const char *tipo, int criar) {
  char id[32];
  const char *tb = tipo_base(tipo);
  unsigned b;
  int k;
  id_base(imdb, id, sizeof id);
  if (!id[0]) return -1;
  b = hist_hash(id, tb) % HIST_BALDES;
  for (k = 0; k < HIST_BALDES; k++, b = (b + 1) % HIST_BALDES) {
    int v = histBalde[b];
    if (!v) break;
    if (!strcmp(historico[v - 1].imdb, id) && !strcmp(historico[v - 1].tipo, tb))
      return v - 1;
  }
  if (!criar || nHistorico >= HIST_MAX || k >= HIST_BALDES) return -1;
  snprintf(historico[nHistorico].imdb, sizeof historico[nHistorico].imdb, "%s", id);
  snprintf(historico[nHistorico].tipo, sizeof historico[nHistorico].tipo, "%s", tb);
  historico[nHistorico].conhecido = 0;
  historico[nHistorico].visto = 0;
  histBalde[b] = nHistorico + 1;
  return nHistorico++;
}

// Internal reading for the modal: -1 = history not yet consulted, 0 = not-seen confirmed, 1 = seen confirmed.
int cat_historico_estado_item(int indice) {
  char id[64], tipo[16];
  catTravar();
  if (!itens || indice < 0 || indice >= n || !itens[indice].imdb[0]) {
    pthread_mutex_unlock(&pubTrava);
    return -1;
  }
  snprintf(id, sizeof id, "%s", itens[indice].imdb);
  snprintf(tipo, sizeof tipo, "%s", itens[indice].tipo);
  pthread_mutex_unlock(&pubTrava);
  return cat_historico_estado_id(id, tipo);
}

// The hash is consulted under a short lock: no pointer into the table escapes, and a profile reset or an insertion
// from another thread never leaves a key half-written.
int cat_historico_estado_id(const char *imdb, const char *tipo) {
  int p, estado;
  if (!imdb || !imdb[0]) return -1;
  pthread_mutex_lock(&histTrava);
  p = historico_pos(imdb, tipo ? tipo : "movie", 0);
  estado = p >= 0 && historico[p].conhecido ? historico[p].visto : -1;
  pthread_mutex_unlock(&histTrava);
  return contapend_estado ? contapend_estado(imdb, tipo, 0, 0, 0, estado) : estado;
}

// Under histTrava. The absence from a Trakt snapshot does not erase a mark that came from the account or from a
// local action: each source keeps adding its own evidence.
static void historico_definir(const char *imdb, const char *tipo, int visto) {
  int p = historico_pos(imdb, tipo, 1);
  if (p < 0) return;
  if (historico[p].conhecido && historico[p].visto == (visto ? 1 : 0)) return;
  historico[p].visto = visto ? 1 : 0;
  historico[p].conhecido = 1;
  mudou();
}

void cat_historico_definir_id(const char *imdb, const char *tipo, int visto) {
  pthread_mutex_lock(&histTrava);
  historico_definir(imdb, tipo, visto);
  pthread_mutex_unlock(&histTrava);
}

int cat_historico_definir_se_geracao(const char *imdb, const char *tipo,
                                     int visto, unsigned long long geracao) {
  int atual;
  pthread_mutex_lock(&histTrava);
  atual = geracao == histGeracao;
  if (atual) historico_definir(imdb, tipo, visto);
  pthread_mutex_unlock(&histTrava);
  return atual;
}

// THE "WATCHED" STATE OF A WHOLE TITLE, for the poster badge and the detail's eye (#212). Before, both only read
// `progresso >= 90`: the resume position, which Trakt only sends for what is PAUSED. A film finished on another
// device, or marked from the menu, never had progress here: the badge did not appear and the eye was crossed out
// on every title (measured in the log of #212: "historico add ... HTTP 201" and nothing on screen).
//
// Order: the known history (Trakt /sync/watched/movies, /sync/history, the Nuvio account, the person's own action)
// decides, including the "not watched" of whoever unmarked it; without it, the usual progress (films only).
// O(1) reading: the hash above.
int cat_visto(const CatItem *c) {
  int h;
  if (!c) return 0;
  h = c->imdb[0] ? cat_historico_estado_id(c->imdb, c->tipo) : -1;
  if (h >= 0) return h;
  // SERIES without history: not watched. The progress of a series item is ONE episode, not the series; what decides
  // the whole series is the history, which extras.c writes with the counters of /shows/<id>/progress/watched.
  if (!strcmp(tipo_base(c->tipo), "series")) return 0;
  // Posicao alcancada por seek (#205) nao e visto: o registro local diz.
  return c->progresso >= 90 && prog_tocou(c->imdb) != 0;
}

// Compatibility for old callers that only know the IMDb. The series is inferred from the catalog itself when
// possible; the episode suffix is the fallback for items that have not yet entered the vector.
const char *cat_tipo_por_imdb(const char *imdb) {
  int i = cat_indice_por_imdb(imdb);
  // Casa (2026-12-18): one read only; a swap between the check and a second cat_item() call gave NULL.
  { const CatItem *ci = i >= 0 ? cat_item(i) : NULL; if (ci) return ci->tipo; }
  return (imdb && strchr(imdb, ':')) ? "series" : "movie";
}

// How many ranges already exist. Without this number it is not possible to zero ONLY the new tail, and it was
// because it did not exist that the function below zeroed everything.
static int nFaixas;

// GROWING THE VECTOR MUST NOT ERASE THE EPISODES OF THOSE ALREADY IN IT.
//
// This function did a memset over the WHOLE vector, and it is called by cat_acrescentar and by the batch append:
// two paths that only ADD to the end and do NOT touch anyone's index. The effect, measured on the C9: the detail
// page of "Os Aspones" published its 7 episodes at 13.8 s (`[desc] ... 7 episodios publicados`,
// `[t] episodios na tela`), the next title that discovery added zeroed epQtd for everyone, and the episodes
// section vanished from the page, with the D-pad jumping from "Temporadas" straight to the tabs, because a
// section with zero columns is impassable (focus.c). The owner saw a series page with nowhere to see the episodes.
//
// Whoever NEEDS to invalidate everything is cat_definir_tudo, where the indices really change, and there the
// call is explicit, next to the block swap.
//
// UNDER epTrava (both): the realloc swaps the block, and no reader may be inside it. See "THE EPISODE LOCK" at the top.
static void garantirFaixas(int quantos) {
  int *a, *b;
  if (quantos < 1) return;
  a = realloc(epIni, sizeof(int) * (size_t)quantos);
  if (a) epIni = a;
  b = realloc(epQtd, sizeof(int) * (size_t)quantos);
  if (b) epQtd = b;
  // Out of memory: the ranges are valid only up to the SMALLER of the two blocks. Before, nFaixas became `quantos`
  // regardless, and the reader indexed past the end.
  if (!a || !b) { if (nFaixas > quantos) nFaixas = quantos; return; }
  // realloc does NOT initialize what grew: the new tail comes out with garbage, and a garbage epQtd makes cat_episodio
  // read outside the episode vector.
  if (quantos > nFaixas) {
    size_t novos = (size_t)(quantos - nFaixas);
    if (epIni) memset(epIni + nFaixas, 0, sizeof(int) * novos);
    if (epQtd) memset(epQtd + nFaixas, 0, sizeof(int) * novos);
  }
  nFaixas = quantos;
}

// Troca de catalogo: os indices mudaram e nenhuma faixa antiga vale.
static void zerarFaixas(int quantos) {
  nFaixas = 0;
  epGeracaoSobe();
  garantirFaixas(quantos);
}

// Copies the field up to the next '|' (or end of line), without overrunning the destination.
static const char *campo(const char *p, char *destino, size_t tam) {
  size_t k = 0;
  while (*p && *p != '|' && *p != '\n') {
    if (k + 1 < tam) destino[k++] = *p;
    p++;
  }
  destino[k] = 0;
  return (*p == '|') ? p + 1 : p;
}

int cat_carregar(const char *dirArte) {
  char caminho[600];
  snprintf(caminho, sizeof caminho, "%s/catalogo.txt", dirArte);
  FILE *f = fopen(caminho, "r");
  if (!f) { printf("catalogo: %s ausente, seguindo sem ele\n", caminho); return 0; }

  char linha[2048];
  n = 0;
  while (n < CAT_MAX && garantirEspaco(n + 1) && fgets(linha, sizeof linha, f)) {
    if (linha[0] == '\n' || linha[0] == '#') continue;
    CatItem *it = &itens[n];
    char rel[512];
    const char *p = linha;
    p = campo(p, rel, sizeof rel);
    // the paths in the file are relative to the art folder
    if (rel[0]) snprintf(it->backdrop, sizeof it->backdrop, "%s/%s", dirArte, rel);
    else it->backdrop[0] = 0;
    snprintf(it->backdropCatalogo, sizeof it->backdropCatalogo, "%s", it->backdrop);
    p = campo(p, rel, sizeof rel);
    if (rel[0]) snprintf(it->poster, sizeof it->poster, "%s/%s", dirArte, rel);
    else it->poster[0] = 0;
    p = campo(p, rel, sizeof rel);
    if (rel[0]) snprintf(it->logo, sizeof it->logo, "%s/%s", dirArte, rel);
    else it->logo[0] = 0;
    p = campo(p, it->titulo, sizeof it->titulo);
    p = campo(p, it->genero, sizeof it->genero);
    // The package catalog stores the genre ALREADY COMPOSED and in English
    // ("Filme  ·  Science Fiction  ·  Action"). It translates each piece between the
    // separators; the first one ("Filme"/"Programa de TV") already comes in Portuguese and
    // goes through the table unchanged. Done here, at read time, because `genero` is read
    // by several screens, and translating in the drawing would leave each one to solve it
    // on its own.
    { char saida[sizeof it->genero]; size_t o = 0;
      const char *q = it->genero;
      const char *SEP = "  \xc2\xb7  ";
      while (*q && o + 1 < sizeof saida) {
        const char *sp = strstr(q, SEP);
        char parte[64]; size_t n = sp ? (size_t)(sp - q) : strlen(q);
        const char *pt;
        if (n >= sizeof parte) n = sizeof parte - 1;
        memcpy(parte, q, n); parte[n] = 0;
        // THE FIRST PIECE IS NOT A GENRE, so it cannot go through desc_genero_pt. It is the type
        // label, and the package already stores it in PORTUGUESE ("Filme  ·  Science Fiction"):
        // desc_genero_pt only knows English->Portuguese and, with English on, returns everything
        // untouched. The result was "Programa de TV  ·  Action  ·  Adventure" on an interface
        // that was entirely in English: correct genres, only the type in Portuguese. Reported on an
        // OLED48A2PUA and reproduced here.
        // i18n() is the one that has the keys Filme->Movie and Programa de TV->TV Show.
        pt = o ? desc_genero_pt(parte) : i18n(parte);
        o += (size_t)snprintf(saida + o, sizeof saida - o, "%s%s",
                              o ? SEP : "", pt);
        if (!sp) break;
        q = sp + strlen(SEP);
      }
      if (o) snprintf(it->genero, sizeof it->genero, "%s", saida); }
    p = campo(p, it->meta, sizeof it->meta);
    p = campo(p, it->classificacao, sizeof it->classificacao);
    campo(p, it->sinopse, sizeof it->sinopse);
    it->imdb[0] = 0;
    snprintf(it->tipo, sizeof it->tipo, "movie");
    n++;
  }
  fclose(f);

  // ids.txt is a SEPARATE file, one line "tt1234567<TAB>movie|series" per title, in the same
  // order. It was kept out of catalogo.txt so as not to touch the column order of a file that
  // already has a parser and data. Without it the app runs just the same, it simply cannot ask
  // the addons for sources.
  snprintf(caminho, sizeof caminho, "%s/ids.txt", dirArte);
  f = fopen(caminho, "r");
  if (f) {
    int i = 0;
    while (i < n && fgets(linha, sizeof linha, f)) {
      char *tab = strchr(linha, '\t');
      char *fim;
      if (tab) {
        *tab = 0;
        snprintf(itens[i].tipo, sizeof itens[i].tipo, "%s", tab + 1);
        fim = itens[i].tipo + strlen(itens[i].tipo);
        while (fim > itens[i].tipo && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
      }
      snprintf(itens[i].imdb, sizeof itens[i].imdb, "%s", linha);
      { char *e = itens[i].imdb + strlen(itens[i].imdb);
        while (e > itens[i].imdb && (e[-1] == '\n' || e[-1] == '\r')) *--e = 0; }
      i++;
    }
    fclose(f);
    printf("catalogo: %d ids\n", i);
  }

  // The cast comes in a separate file, one line per title, in the same order:
  // "nome~papel~foto;nome~papel~foto|direcao". Separate because its size is very different from
  // the rest and it would change the catalog line for every extra actor.
  snprintf(caminho, sizeof caminho, "%s/elenco.txt", dirArte);
  FILE *fe = fopen(caminho, "r");
  if (fe) {
    for (int i = 0; i < n && fgets(linha, sizeof linha, fe); i++) {
      char *barra = strchr(linha, '|');
      if (barra) {
        *barra = 0;
        char *d = barra + 1, *fim = d + strlen(d);
        while (fim > d && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
        snprintf(itens[i].direcao, sizeof itens[i].direcao, "%s", d);
      }
      char *p2 = linha;
      while (*p2 && itens[i].nElenco < CAT_ELENCO_MAX) {
        char *pv = strchr(p2, ';');
        if (pv) *pv = 0;
        char *t1 = strchr(p2, '~');
        if (t1) {
          *t1 = 0;
          char *t2 = strchr(t1 + 1, '~');
          if (t2) *t2 = 0;
          int k = itens[i].nElenco;
          snprintf(itens[i].elenco[k].nome, 64, "%s", p2);
          snprintf(itens[i].elenco[k].papel, 64, "%s", t1 + 1);
          if (t2 && t2[1] && t2[1] != '\n')
            snprintf(itens[i].elenco[k].foto, 512, "%s/%s", dirArte, t2 + 1);
          itens[i].nElenco++;
        }
        if (!pv) break;
        p2 = pv + 1;
      }
    }
    fclose(fe);
  }

  // extra.txt: "nota|logoProv|nomeProv|progresso|temporada|episodio|restanteMin", in the same order.
  // Progress was added as the FOURTH column so as not to invalidate old files: when it is missing,
  // the field stays 0 and the bar disappears, which is the right behavior for whoever never started
  // the title.
  snprintf(caminho, sizeof caminho, "%s/extra.txt", dirArte);
  FILE *fx = fopen(caminho, "r");
  if (fx) {
    for (int i = 0; i < n && fgets(linha, sizeof linha, fx); i++) {
      char c1[32] = "", c2[512] = "", c3[64] = "", c4[16] = "";
      char c5[16] = "", c6[16] = "", c7[16] = "";
      const char *q = linha;
      q = campo(q, c1, sizeof c1);
      q = campo(q, c2, sizeof c2);
      q = campo(q, c3, sizeof c3);
      q = campo(q, c4, sizeof c4);
      q = campo(q, c5, sizeof c5);
      q = campo(q, c6, sizeof c6);
      campo(q, c7, sizeof c7);
      itens[i].nota = atoi(c1);
      // PROGRESS AND MINUTES REMAINING ARE NOT LOADED, and the columns are kept so as not to invalidate
      // the file of whoever still generates it.
      //
      // extra.txt is a snapshot of the library of WHOEVER PACKED IT, and the fourth column is how much
      // THEY watched of each title. In a distributed package that turns into a progress bar on a film the
      // person never opened, and, together with the home's reserve row, a "Continuar assistindo" full of
      // strangers' titles on the first start. That is issue #19, and it is the same class as the
      // art/collections.json that left the .ipk: packager data shown as if it were the user's.
      //
      // The real progress comes just below, from progresso.c, and after the account and Trakt through the
      // sync. Season and episode stay: they are metadata of the title (which episode the package describes),
      // not anyone's consumption.
      (void)c4; (void)c7;
      itens[i].temporada = atoi(c5);
      itens[i].episodio  = atoi(c6);
      if (c2[0]) snprintf(itens[i].provLogo, sizeof itens[i].provLogo, "%s/%s", dirArte, c2);
      snprintf(itens[i].provNome, sizeof itens[i].provNome, "%s", c3);
    }
    fclose(fx);
  }

  // Progress recorded in THIS app (progresso.c). It comes after extra.txt on purpose: what was watched
  // here is more recent than the snapshot brought from the web app.
  { int k, aplicados;
    ProgRegistro *regs = lerProgresso(&k);
    aplicados = aplicarProgressoEm(itens, n, regs, k);
    free(regs);
    if (aplicados) { mudou(); printf("catalogo: %d progressos deste app\n", aplicados); } }

  // episodios.txt: "indice|temporada|episodio|nome|duracao|data|sinopse".
  // Index first because only some of the titles have episodes: one line per title, as in the other
  // files, would waste most of the lines.
  snprintf(caminho, sizeof caminho, "%s/episodios.txt", dirArte);
  { FILE *fe2 = fopen(caminho, "r");
    pthread_mutex_lock(&epTrava);
    nEps = 0;
    zerarFaixas(nAlocado);   // carga do zero: nenhuma faixa antiga vale
    // Reading a file with epTrava held: this is the startup, before any discovery thread exists, so nobody
    // waits for it.
    if (fe2) {
      while (nEps < CAT_EP_MAX && fgets(linha, sizeof linha, fe2)) {
        char c1[8], c2[8], c3[8];
        const char *q = linha;
        int alvo;
        CatEp *ep = &eps[nEps];
        memset(ep, 0, sizeof *ep);
        q = campo(q, c1, sizeof c1);
        alvo = atoi(c1);
        if (alvo < 0 || alvo >= n) continue;
        q = campo(q, c2, sizeof c2);
        q = campo(q, c3, sizeof c3);
        ep->temporada = atoi(c2);
        ep->episodio  = atoi(c3);
        q = campo(q, ep->nome, sizeof ep->nome);
        q = campo(q, ep->duracao, sizeof ep->duracao);
        q = campo(q, ep->data, sizeof ep->data);
        q = campo(q, ep->sinopse, sizeof ep->sinopse);
        { char rel[512] = "";
          campo(q, rel, sizeof rel);
          if (rel[0]) snprintf(ep->thumb, sizeof ep->thumb, "%s/%s", dirArte, rel); }
        if (!epQtd[alvo]) epIni[alvo] = nEps;
        epQtd[alvo]++;
        nEps++;
      }
      fclose(fe2);
    }
    { int lidos = nEps;
      pthread_mutex_unlock(&epTrava);
      if (fe2) printf("catalogo: %d episodios\n", lidos); }
  }

  int comElenco = 0;
  for (int i = 0; i < n; i++) if (itens[i].nElenco) comElenco++;
  printf("catalogo: %d titulos, %d com elenco (item0: %d atores, dir='%s')\n",
         n, comElenco, n ? itens[0].nElenco : 0, n ? itens[0].direcao : "");
  return n;
}

// --- DISK CACHE --------------------------------------------------------------------
//
// See the note in catalogo.h. The header carries the version AND the sizeof(CatItem): the sizeof is
// what really protects, because adding a field to the struct changes the layout without anyone
// remembering to bump the version by hand.
// ONLY THE PROTOTYPE, and not #include "ajustes.h": that header pulls in <SDL2/SDL.h>, and catalogo.c
// is compiled without SDL by tests/catcache.sh, which is precisely the test of this cache. Including
// the header would turn a light test into one that needs the whole graphics library just to check an
// fwrite.
int ajustes_idioma(void);
extern const char *desc_tmdb_idioma(void) __attribute__((weak));
static const char *cacheMetadataLanguage(void) {
  return desc_tmdb_idioma ? desc_tmdb_idioma() : "";
}

#define CACHE_MAGIA  0x4E56434Bu   /* "NVCK" */
// VERSION 2: the header started carrying the owner's identity. Bumping the version is not a formality:
// a version 1 file read with this struct would give a garbage user and a garbage profile, and the
// comparison below would reject it by chance instead of by rule.
// VERSION 3: the header started carrying the LANGUAGE. `CatItem.genero` stores the type label ALREADY
// TRANSLATED ("Programa de TV · Drama"), built at parse time, and the cache writes the whole CatItem.
// Without this field, a home written in Portuguese kept saying "Programa de TV" and "Filme" after the
// person switched to English, forever, while the rest of the screen (which goes through i18n on every
// drawing) was already translated. Reported on an OLED48A2PUA.
// VERSION 4: CatItem.elenco grew from 6 to CAT_ELENCO_MAX (12) in issue #94.
// The header already writes sizeof(CatItem) and would reject the file by size: the version is bumped anyway
// so that the reason for the rejection is the new field, and not a "different size" that nobody remembers
// where it came from.
// VERSION 6: the Trakt link became PER PROFILE (traktauth.c). Up to 5, profile 2 without its own Trakt used
// the one of profile 1, and the cache written with profile 2 stored the watchlist, the "continue" row and the
// Trakt lists of profile 1 with the header saying "profile 2": the identity check passed, and profile 2's home
// would open with profile 1's Trakt until the network replaced it. The FORMAT did NOT change: a version 5 file
// with profile 1 is still correct (it was the owner of that Trakt) and is accepted, so that profile 1 does not
// pay a startup without cache for nothing; the one of any other profile is rejected and deleted.
// VERSION 7: new field CatItem.posCreditos (post-credits scene, TMDB 179430/179431). The sizeof would reject
// the file on its own; the version is bumped anyway so that the reason for the rejection is the new field.
// Version 8 adds per-source Saved membership, including builds where padding
// keeps sizeof(CatItem) unchanged. Old shared marks cannot identify a source.
// Version 9 records metadata language: cached poster URLs are localized too.
// Version 10 adds exact remote episode identity, even if padding keeps sizeof stable.
// Casa (2026-12-19): version 11, genres are now JSON-decoded when parsed (js_cadeia_curta). A version 10 file
// keeps the raw copies ("Variet\u00e0" on the Dinamica carousel) until the network rewrites it: rejected once.
#define CACHE_VERSAO 11
// Same header, ENCODED items (zeros are run-length compressed). A CatItem is ~16 KB and almost all of it is
// zero (URL buffers sized for the worst case): 1600 titles were 25.6 MB written to the MEMFS inside the
// filesystem lock and taken to IndexedDB by syncfs, SYNCHRONOUSLY, on the main thread, and re-read in full on
// every opening. The different magic (and not the version) keeps the version 5 test and the header format as
// they were; an old build that finds this file discards it as "another build".
#define CACHE_MAGIA_RLE 0x4E56434Cu
#define RLE_ZMIN 16u   /* corrida de zeros que vale separar */

/* Formato: pares {u32 zeros, u32 literal, bytes[literal]} ate cobrir `n`.
   dst == NULL so mede. */
static size_t rleCodificar(const unsigned char *src, size_t n, unsigned char *dst) {
  size_t i = 0, saida = 0;
  while (i < n) {
    size_t z = 0, l = 0, j;
    unsigned zz, ll;
    while (i + z < n && src[i + z] == 0) z++;
    j = i + z;
    while (j + l < n) {
      size_t k = 0;
      if (src[j + l] == 0) {
        while (j + l + k < n && src[j + l + k] == 0 && k < RLE_ZMIN) k++;
        if (k >= RLE_ZMIN || j + l + k >= n) break;
        l += k;       /* zeros curtos ficam no literal */
        continue;
      }
      l++;
    }
    zz = (unsigned)z; ll = (unsigned)l;
    if (dst) { memcpy(dst + saida, &zz, 4); memcpy(dst + saida + 4, &ll, 4); memcpy(dst + saida + 8, src + j, l); }
    saida += 8 + l;
    i = j + l;
  }
  return saida;
}
static int rleDecodificar(const unsigned char *enc, size_t encN, unsigned char *dst, size_t n) {
  size_t i = 0, o = 0;
  memset(dst, 0, n);
  while (i < encN) {
    unsigned zz, ll;
    if (i + 8 > encN) return 0;
    memcpy(&zz, enc + i, 4); memcpy(&ll, enc + i + 4, 4);
    i += 8;
    if (zz > n - o || ll > n - o - zz || ll > encN - i) return 0;
    o += zz;
    memcpy(dst + o, enc + i, ll);
    o += ll; i += ll;
  }
  return o <= n;
}

typedef struct {
  unsigned magia, versao, tamItem, tamFileira;
  int nItens, nFileiras;
  // WHOSE THIS CACHE IS. See the note on cat_apagar_cache in catalogo.h: without these two fields, the first
  // opening after switching account or profile showed the PREVIOUS home (watchlist, continue watching and the
  // friends feed with names and avatars) until the network replaced it. And it is not just cosmetic: each
  // CatFileira carries `base` (addonurl.h), a field of that size because Xperience embeds a JWT in the PATH
  // (see catalogo.h). The file carries the add-on credential of the previous user.
  char usuario[64];   // `sub` of the JWT; "" when logged out
  int  perfil;        // perfis_ativo()
  int  ingles;        // ajustes_idioma() (IDIOMA_*; 0 pt, 1 en as before) when the file was written
  char metadataLanguage[16];
} CacheCab;

// Who is logged in NOW. Called at both ends, writing and reading, and that is why the file is only accepted
// by whoever wrote it.
//
// `sub` and not the token: the access_token ROTATES on renewal, and keying on it would make the same person
// lose the cache every time the session renewed.
static void identidadeAtual(char *usr, size_t tam, int *perfil) {
  const char *u = sessao_usuario();
  snprintf(usr, tam, "%s", u ? u : "");
  *perfil = perfis_ativo();
}

// Last folder where the cache was looked for or written. It exists only for cat_apagar_cache, which is called
// from logout and has no `dirArte` at hand.
//
// No lock, on purpose: dados_dir() does not change after dados_iniciar, so the discovery thread rewrites here
// always the SAME bytes that the main thread already wrote at startup. A lock would protect a write that
// changes nothing, and the only case where the value differs, an empty dados_dir(), is a device where nothing
// is writable and so there is no cache in dispute at all.
static char dirCache[512];
static int cachePorPerfil;
static char cacheUltimoUsuario[64];
void cat_cache_perfis(int ligado) { cachePorPerfil = !!ligado; }
static unsigned long long cacheDonoHash(const char *u) {
  unsigned long long h = 14695981039346656037ULL;
  for (; u && *u; u++) { h ^= (unsigned char)*u; h *= 1099511628211ULL; }
  return h;
}
static void caminhoCachePerfil(char *dst, size_t tam, const char *usuario, int perfil) {
  snprintf(dst, tam, "%s/catalogo-%016llx-p%d.bin", dirCache,
           cacheDonoHash(usuario), perfil);
}

// THE WRITABLE FOLDER WINS OVER `dirArte`, AND THE CHOICE LIVES HERE AND NOT IN THE CALLERS.
//
// `dirArte` is the PACKAGE. On the Tizen target it is /app/art, which comes from --preload-file (tools/tizen.sh)
// and is therefore MEMFS: RAM, wiped at every reload. Writing there does NOT FAIL: fopen returns a FILE*, fwrite
// writes, rename works, and none of it survives closing the app. The measured effect is that on Tizen this cache
// never existed in practice: every opening redid the ~30 requests and waited the 14.5 s that the catalogo.h note
// records.
//
// The app already solved this once for the ART cache: src/main.c points tex_cache_dir to dados_dir()/cache for the
// same reason and with the same note.
//
// Here the rule lives INSIDE the module, and not in the callers, because the reader (home.c) and the writer
// (descoberta.c) are different files: fixing it in only one would make the two disagree about where the file is,
// which is worse than the defect. This way both ends change together by construction.
//
// STARTUP ORDER, which is what makes this work: dados_iniciar runs in main.c BEFORE app_iniciar, and it is
// app_iniciar that calls home_iniciar and therefore cat_ler_cache. dados_dir() is already valid at reading time.
//
// `dados_dir()` can be "" when no candidate accepted writing (see src/dados.h): in that case it falls back to the
// usual behavior.
static void caminhoCache(const char *dirArte, char *dst, size_t tam) {
  const char *d = dados_dir();
#ifdef NV_ANDROID
  d = nv_android_cache_dir();
#endif
  if (!d || !*d) d = (dirArte && *dirArte) ? dirArte
                                           : (dirCache[0] ? dirCache : ".");
  if (d != dirCache) snprintf(dirCache, sizeof dirCache, "%s", d);
  if (cachePorPerfil && sessao_usuario()[0]) {
    snprintf(cacheUltimoUsuario, sizeof cacheUltimoUsuario, "%s", sessao_usuario());
    caminhoCachePerfil(dst, tam, cacheUltimoUsuario, perfis_ativo());
  } else snprintf(dst, tam, "%s/catalogo-rede.bin", d);
}

// WRITING BINARY OUTSIDE dados_gravar, ON PURPOSE AND WITH THE ACCOUNTS DONE.
//
// dados_gravar measures the content with strlen (see src/dados.h) and therefore stops at the first zero: useless for
// a struct dump. But it is not just an fwrite: it also takes the filesystem lock and marks the flush. Whoever writes
// outside owes both, and both matter precisely on the target to which this file is moving:
//
//   LOCK: cat_gravar_cache runs on the DISCOVERY THREAD. On WASM the filesystem is a JavaScript structure shared
//   between the workers and is NOT safe between threads; the measured symptom in dados.c of ignoring this was the
//   whole app FREEZING, with no error at all, while the sync thread wrote and the main loop flushed. Dumping 1.7 MB
//   of catalog is that scenario.
//
//   FLUSH: on Emscripten fclose only touches the IDBFS in RAM. What takes the file to IndexedDB is dados_sincronizar(),
//   on the main loop, and it only does anything when someone has marked it dirty. Without dados_marcar_sujo here,
//   switching folder would fix nothing: the cache would keep dying on close, just in a different folder.
//
// These three public functions of dados.h had NO caller until now (tex_cache.c writes without them); the equivalent
// internal locks already run inside dados_gravar and dados_sincronizar, so the mechanism is alive: what was missing
// was someone from outside using it.
//
// HEAVY DIRTY (0) and not light (1), unlike the image cache: this file is written ONCE per session, when the complete
// catalog arrives (~14.5 s after opening), and not on every frame. The light delay is 15 s: enough for the owner to
// close the app right after the home settles and lose exactly what this cache exists to keep. One extra flush per
// session is the price, and it still rides along with the next write of the sync.
//
// Outside Emscripten the three are no-ops inside dados.c; keeping them out of the native build avoids dragging
// dados.c into the tests that only want the catalog.
#ifdef __EMSCRIPTEN__
#define CACHE_FS_TRAVAR()   dados_fs_travar()
#define CACHE_FS_LIBERAR()  dados_fs_liberar()
#define CACHE_MARCAR_SUJO() dados_marcar_sujo(0)
#else
#define CACHE_FS_TRAVAR()   ((void)0)
#define CACHE_FS_LIBERAR()  ((void)0)
#define CACHE_MARCAR_SUJO() ((void)0)
#endif

static int cacheApagarTemporarios(const char *prefixo) {
  DIR *dir = opendir(dirCache);
  struct dirent *e;
  size_t nPrefixo = strlen(prefixo);
  int removeu = 0;
  if (!dir) return 0;
  while ((e = readdir(dir))) {
    char caminho[700];
    if (strncmp(e->d_name, prefixo, nPrefixo)) continue;
    snprintf(caminho, sizeof caminho, "%s/%s", dirCache, e->d_name);
    if (remove(caminho) == 0) removeu = 1;
  }
  closedir(dir);
  return removeu;
}

int cat_apagar_cache(void) {
  char caminho[600];
  int foi;
  caminhoCache(NULL, caminho, sizeof caminho);
  CACHE_FS_TRAVAR();
  foi = (remove(caminho) == 0);
  if (cachePorPerfil && cacheUltimoUsuario[0]) {
    for (int p = 1; p <= CONTA_PERFIL_MAX; p++) {
      caminhoCachePerfil(caminho, sizeof caminho, cacheUltimoUsuario, p);
      if (remove(caminho) == 0) foi = 1;
      snprintf(caminho, sizeof caminho, "%s/catalogo-%016llx-p%d.bin.tmp", dirCache,
               cacheDonoHash(cacheUltimoUsuario), p);
      remove(caminho);
      { char prefixo[100];
        snprintf(prefixo, sizeof prefixo, "catalogo-%016llx-p%d.bin.tmp-",
                 cacheDonoHash(cacheUltimoUsuario), p);
        foi |= cacheApagarTemporarios(prefixo);
      }
    }
    snprintf(caminho, sizeof caminho, "%s/catalogo-rede.bin", dirCache);
    if (remove(caminho) == 0) foi = 1;
  }
  foi |= cacheApagarTemporarios("catalogo-rede.bin.tmp-");
  CACHE_FS_LIBERAR();
  // THE REMOVAL ALSO HAS TO BE FLUSHED. On Tizen, erasing only from the IDBFS in RAM leaves the file intact in
  // IndexedDB, and it comes back whole on the next opening: a logout that erased nothing, while looking as if it had.
  if (foi) {
    CACHE_MARCAR_SUJO();
    printf("[cat] cache do catalogo apagado\n");
    fflush(stdout);
  }
  return foi;
}

// Called by discovery when the COMPLETE catalog from the network replaces the one from the cache. From here on the
// screen is already this session's.
void cat_cache_substituido(void) { veioDoCache = 0; }

int cat_gravar_cache_se_sessao(const char *dirArte, const char *donoEsperado,
                                int perfilEsperado, uint64_t sessaoEsperada) {
  char caminho[600], tmp[640];
  CacheCab c;
  FILE *f;
  CatItem *copia;
  CatFileira *copiaFils;
  int qtd, qf;
  if (!nv_perfil_sessao_travar(sessaoEsperada)) return 0;
  if (n < 1 && nFils < 1) { nv_perfil_sessao_destravar(); return 0; }
  caminhoCache(dirArte, caminho, sizeof caminho);
  // Writes to a temporary file and renames it: whoever reads on the next opening never picks up a half-written file if
  // the app is closed in the middle of the write.
  snprintf(tmp, sizeof tmp, "%s.tmp-XXXXXX", caminho);
  // Zeroes the WHOLE header before filling it in: `usuario` has 64 bytes and `sub` uses 36. Without this the rest would be
  // stack garbage, and the file would stop being identical for the same state, which makes any byte-by-byte check
  // impossible and leaks a piece of the stack to disk.
  memset(&c, 0, sizeof c);
  c.magia = CACHE_MAGIA; c.versao = CACHE_VERSAO;
  c.ingles = ajustes_idioma();
  snprintf(c.metadataLanguage, sizeof c.metadataLanguage, "%s", cacheMetadataLanguage());
  c.tamItem = (unsigned)sizeof(CatItem);
  c.tamFileira = (unsigned)sizeof(CatFileira);
  identidadeAtual(c.usuario, sizeof c.usuario, &c.perfil);
  if (!donoEsperado || strcmp(c.usuario, donoEsperado) || c.perfil != perfilEsperado) {
    nv_perfil_sessao_destravar(); return 0;
  }
  // SNAPSHOT OF THE BLOCK UNDER pubTrava, and it is only from it that it is encoded (the "double free or corruption (!prev)" /
  // "malloc(): invalid next size" crash of 2.0.0, LG webOS). Both passes of the RLE read `itens` and `n` from the screen without
  // a lock, on the discovery thread, right after "fileiras remontadas sem rede" (rows rebuilt without network): the moment the
  // main thread applies the account library (cat_definir_na_lista on the block, cat_acrescentar_lote swapping the block). A
  // naLista that turns into 1 between the pass that MEASURES and the one that WRITES breaks a race of zeros: the second comes
  // out bigger than the malloc of the first and writes past the end. Reading the block outside the lock also does not guarantee
  // that it lives: cat_quadro frees the swapped ones. The copy costs one memcpy of the catalog (the same as each block swap) and
  // takes the encoding out of the lock. tests/catcachecorrida.sh.
  catTravar();
  qtd = n; qf = nFils;
  copia = malloc(sizeof(CatItem) * (size_t)(qtd > 0 ? qtd : 1));
  copiaFils = malloc(sizeof(CatFileira) * (size_t)(qf > 0 ? qf : 1));
  if (!copia || !copiaFils) {
    pthread_mutex_unlock(&pubTrava); nv_perfil_sessao_destravar();
    free(copia); free(copiaFils); return 0;
  }
  if (qtd > 0) memcpy(copia, itens, sizeof(CatItem) * (size_t)qtd);
  if (qf > 0) memcpy(copiaFils, fils, sizeof(CatFileira) * (size_t)qf);
  pthread_mutex_unlock(&pubTrava);
  nv_perfil_sessao_destravar();
  c.nItens = qtd; c.nFileiras = qf;
  { /* ENCODE OUTSIDE THE FILESYSTEM LOCK: only the fwrite stays inside. */
    double t0 = cat_relogio_ms(), t1, t2;
    size_t rawN = sizeof(CatItem) * (size_t)qtd, encN;
    unsigned char *enc;
    unsigned long long encN64;
    encN = rleCodificar((const unsigned char *)copia, rawN, NULL);
    enc = malloc(encN ? encN : 1);
    if (!enc) { free(copia); free(copiaFils); return 0; }
    CAT_TESTE_CACHE_MEIO();
    rleCodificar((const unsigned char *)copia, rawN, enc);
    free(copia);
    c.magia = CACHE_MAGIA_RLE;
    encN64 = encN;
    t1 = cat_relogio_ms();
    if (!nv_perfil_sessao_atual(sessaoEsperada)) { free(enc); free(copiaFils); return 0; }
    CACHE_FS_TRAVAR();
    { int fd = mkstemp(tmp);
      f = NULL;
      if (fd >= 0) {
        if (fchmod(fd, 0600) == 0) f = fdopen(fd, "wb");
        if (!f) { close(fd); remove(tmp); }
      }
    }
    if (!f) { CACHE_FS_LIBERAR(); free(enc); free(copiaFils); return 0; }
    if (fwrite(&c, sizeof c, 1, f) != 1 ||
        fwrite(&encN64, sizeof encN64, 1, f) != 1 ||
        fwrite(enc, 1, encN, f) != encN ||
        (qf > 0 &&
         fwrite(copiaFils, sizeof(CatFileira), (size_t)qf, f) != (size_t)qf)) {
      fclose(f); remove(tmp); CACHE_FS_LIBERAR(); free(enc); free(copiaFils); return 0;
    }
    free(enc);
    free(copiaFils);
    t2 = cat_relogio_ms();
    printf("[perf] cat cache: %zu KB -> %zu KB, codifica %.1f ms (fora da trava), escreve %.1f ms (dentro da trava do FS)\n",
           rawN / 1024, encN / 1024, t1 - t0, t2 - t1);
    fflush(stdout);
  }
  fclose(f);
  CACHE_FS_LIBERAR();
#ifdef NV_ANDROID
  // Casa (2026-12-15): THE DISK IS WAITED FOR HERE, WITHOUT THE SESSION LOCK. Replacing a file by rename makes the
  // filesystem write the new data first, and the rename below runs inside the lock the main thread also takes: on the
  // Mi Box the home stood still for 2.8 s (and 1.4 s on the next write) right after choosing the profile.
  { int fd = open(tmp, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) { fsync(fd); close(fd); } }
#endif
  // Serialization and file writes do not block opening another profile.
  // Only the final rename publishes, under the original visit's epoch.
#ifdef NV_ANDROID
  // Casa (2026-12-15): THE RENAME RUNS OUTSIDE THE SESSION LOCK, and the check comes after it. On the Mi Box's flash a
  // rename that replaces a file waits for the filesystem to commit (0.6-1.0 s measured, while fsync took 8 ms), and the
  // main thread waits on the same lock: the home froze for exactly that long (upd 628/976 ms against rename 628/978 ms).
  // Publishing first and checking afterwards keeps the guarantee: if the owner or profile changed meanwhile (logout,
  // other profile), the file just published is removed. The path belongs to the original identity, so a new session
  // never loses its own cache to this remove.
  if (!nv_perfil_sessao_atual(sessaoEsperada)) { remove(tmp); return 0; }
  if (rename(tmp, caminho) != 0) { remove(tmp); return 0; }
  { char donoAgora[sizeof c.usuario]; int perfilAgora, ok = 0;
    if (nv_perfil_sessao_travar(sessaoEsperada)) {
      identidadeAtual(donoAgora, sizeof donoAgora, &perfilAgora);
      ok = !strcmp(donoAgora, donoEsperado) && perfilAgora == perfilEsperado;
      nv_perfil_sessao_destravar();
    }
    if (!ok) { remove(caminho); return 0; }
  }
#else
  if (!nv_perfil_sessao_travar(sessaoEsperada)) { remove(tmp); return 0; }
  { char donoAgora[sizeof c.usuario]; int perfilAgora;
    identidadeAtual(donoAgora, sizeof donoAgora, &perfilAgora);
    if (strcmp(donoAgora, donoEsperado) || perfilAgora != perfilEsperado) {
      remove(tmp); nv_perfil_sessao_destravar(); return 0;
    }
  }
  CACHE_FS_TRAVAR();
  if (rename(tmp, caminho) != 0) {
    remove(tmp); CACHE_FS_LIBERAR(); nv_perfil_sessao_destravar(); return 0;
  }
  CACHE_FS_LIBERAR();
  nv_perfil_sessao_destravar();
#endif
  CACHE_MARCAR_SUJO();
  printf("[cat] cache gravado em %s: %d titulos, %d fileiras\n",
         caminho, qtd, qf);
  fflush(stdout);
  return 1;
}

int cat_gravar_cache_se_identidade(const char *dirArte, const char *donoEsperado,
                                   int perfilEsperado) {
  return cat_gravar_cache_se_sessao(dirArte, donoEsperado, perfilEsperado,
                                   nv_perfil_sessao_ler());
}

int cat_gravar_cache(const char *dirArte) {
  char dono[64]; int perfil;
  identidadeAtual(dono, sizeof dono, &perfil);
  return cat_gravar_cache_se_identidade(dirArte, dono, perfil);
}

int cat_ler_cache(const char *dirArte) {
  char caminho[600];
  char usuario[64];
  int perfil = 0;
  CacheCab c;
  FILE *f;
  CatItem *novo;
  // static: 40 x 1 KB does not belong on the stack. Runs once, at startup.
  static CatFileira lidas[CAT_FIL_MAX];
  int nLidas = 0, legado = 0;
  caminhoCache(dirArte, caminho, sizeof caminho);
  f = fopen(caminho, "rb");
  if (!f && cachePorPerfil) {
    snprintf(caminho, sizeof caminho, "%s/catalogo-rede.bin", dirCache);
    f = fopen(caminho, "rb");
    legado = f != NULL;
  }
  if (!f) return 0;
  if (fread(&c, sizeof c, 1, f) != 1) { fclose(f); return 0; }
  // RECUSA em vez de ler torto. Struct diferente = arquivo de outra build.
  if ((c.magia != CACHE_MAGIA && c.magia != CACHE_MAGIA_RLE) ||
      c.versao != CACHE_VERSAO ||
      c.tamItem != sizeof(CatItem) || c.tamFileira != sizeof(CatFileira) ||
      c.nItens < 0 || c.nItens > CAT_MAX ||
      c.nFileiras < 0 || c.nFileiras > CAT_FIL_MAX) {
    fclose(f);
    printf("[cat] cache descartado (formato de outra build)\n");
    remove(caminho);
    return 0;
  }
  // ANOTHER PERSON'S CACHE IS REJECTED AND DELETED, not just ignored.
  //
  // Ignoring it would leave the file on disk, and it carries the catalogs of the previous account with the `base` of
  // each row, which in Xperience carries a JWT inside the path itself. A cache that is left behind is a credential that
  // is left behind.
  //
  // Deleting here is the safety net, not the front door: logout must call cat_apagar_cache (see catalogo.h). This check
  // also covers the case that logout does not see: switching PROFILE within the same account, which does not go through
  // sync_esquecer_usuario.
  c.usuario[sizeof c.usuario - 1] = 0;
  identidadeAtual(usuario, sizeof usuario, &perfil);
  // THE LANGUAGE GOES INTO THE SAME COMPARISON, for the same reason as the other two: the file carries text already built
  // for a language. Bumping the version invalidates the old files ONCE; without this line, switching language after that
  // would invalidate nothing and the home would go back to saying "Programa de TV" in English.
  if (strcmp(c.usuario, usuario) != 0 || c.perfil != perfil ||
      c.ingles != ajustes_idioma() ||
      strncmp(c.metadataLanguage, cacheMetadataLanguage(), sizeof c.metadataLanguage)) {
    fclose(f);
    printf("[cat] cache descartado (era de outro usuario/perfil/idioma)\n");
    fflush(stdout);
    CACHE_FS_TRAVAR();
    if (!legado) remove(caminho);
    CACHE_FS_LIBERAR();
    CACHE_MARCAR_SUJO();
    return 0;
  }
  novo = malloc(sizeof(CatItem) * (size_t)(c.nItens > 0 ? c.nItens : 1));
  if (!novo) { fclose(f); return 0; }
  if (c.magia == CACHE_MAGIA_RLE) {
    unsigned long long encN64 = 0;
    size_t rawN = sizeof(CatItem) * (size_t)c.nItens;
    unsigned char *enc;
    if (fread(&encN64, sizeof encN64, 1, f) != 1 || encN64 > (unsigned long long)rawN * 2 + 64) {
      free(novo); fclose(f); remove(caminho); return 0;
    }
    enc = malloc(encN64 ? (size_t)encN64 : 1);
    if (!enc || fread(enc, 1, (size_t)encN64, f) != (size_t)encN64 ||
        !rleDecodificar(enc, (size_t)encN64, (unsigned char *)novo, rawN)) {
      free(enc); free(novo); fclose(f); remove(caminho); return 0;
    }
    free(enc);
  } else if (fread(novo, sizeof(CatItem), (size_t)c.nItens, f) != (size_t)c.nItens) {
    free(novo); fclose(f); remove(caminho); return 0;
  }
  if (c.nFileiras > 0) {
    if (fread(lidas, sizeof(CatFileira), (size_t)c.nFileiras, f)
        != (size_t)c.nFileiras) {
      free(novo); fclose(f); remove(caminho); return 0;
    }
    nLidas = c.nFileiras;
  }
  fclose(f);
  // Reuses the block swap path, which is already the safe one for the drawing thread, and it is what cuts the row windows
  // by their real size.
  publicandoCache = 1;   // Casa (2026-12-18): see cat_definir_tudo, no trend files on the main thread at start-up
  cat_definir_tudo(novo, c.nItens, lidas, nLidas);
  publicandoCache = 0;
  veioDoCache = 1;
  free(novo);
  printf("[cat] cache lido: %d titulos, %d fileiras\n", c.nItens, nLidas);
  fflush(stdout);
  if (legado) cat_gravar_cache(dirArte);
  return 1;
}

int cat_do_cache(void) { return veioDoCache; }

// CATALOG SIGNATURE: what the home DRAWS from it: rows (key, title, window) and the identity of each item (imdb, type).
// FNV-1a over that. Art, synopsis and counts do NOT go in: they change without the home changing its shape.
// It lets discovery know whether what it has just assembled is the SAME already on screen, and in that case not publish:
// publishing the same thing rebuilds the home for nothing, which is the owner's "ela fica recarregando" ("it keeps reloading").
unsigned long cat_assinatura_de(const CatItem *lista, int qtd,
                                const CatFileira *fl, int nf) {
  unsigned long h = 2166136261UL;
  int i;
  const char *p;
#define MIX(str) for (p = (str); p && *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; }
  for (i = 0; i < nf; i++) {
    MIX(fl[i].chave); MIX(fl[i].titulo); MIX(fl[i].tipo);
    // The effective URL is part of the visual contract: changing the origin while keeping the same id must make the new row
    // arrive at the Home.
    MIX(fl[i].base); MIX(fl[i].catId);
    h ^= (unsigned long)fl[i].ini * 31UL + (unsigned long)fl[i].n; h *= 16777619UL;
    h ^= (unsigned long)fl[i].estado; h *= 16777619UL;
    h ^= (unsigned long)fl[i].socialGeracao; h *= 16777619UL;
  }
  for (i = 0; i < qtd; i++) {
    MIX(lista[i].imdb); MIX(lista[i].tipo); MIX(lista[i].titulo);
    MIX(lista[i].poster); MIX(lista[i].backdrop); MIX(lista[i].logo);
    MIX(lista[i].backdropCatalogo); MIX(lista[i].backdropTmdb);
    MIX(lista[i].backdropTrakt); MIX(lista[i].genero); MIX(lista[i].meta);
    MIX(lista[i].classificacao); MIX(lista[i].sinopse);
    h ^= lista[i].listaFontes; h *= 16777619UL;
  }
#undef MIX
  return h;
}

unsigned long cat_assinatura(void) {
  unsigned long h;
  catTravar();
  h = cat_assinatura_de(itens, n, fils, nFils);
  pthread_mutex_unlock(&pubTrava);
  return h;
}

int cat_n(void) { return __atomic_load_n(&n, __ATOMIC_ACQUIRE); }

// POINTER AND COUNT OF THE SAME SWAP. The swap publishes `n = 0`, the new pointer and the new `n`, in that order, but the
// TV's ARM does not guarantee that another thread sees the writes in the order they were made without a barrier, and reading
// the new `n` (larger) with the old pointer indexes past the end of the old block. With release/acquire, rereading the pointer
// after the count and finding the same one proves the two belong to the same block; if it changed in the middle, read again.
const CatItem *cat_item(int i) {
  for (;;) {
    CatItem *p = __atomic_load_n(&itens, __ATOMIC_ACQUIRE);
    int k = __atomic_load_n(&n, __ATOMIC_ACQUIRE);
    if (!p || k <= 0) return NULL;
    if (__atomic_load_n(&itens, __ATOMIC_ACQUIRE) == p)
      return &p[((i % k) + k) % k];
  }
}

// ":<digits>:<digits>" and that is all: the season/episode suffix.
static int ehSufixoEp(const char *r) {
  int n = 0;
  if (*r != ':') return 0;
  r++;
  while (*r >= '0' && *r <= '9') { r++; n++; }
  if (!n || *r != ':') return 0;
  r++; n = 0;
  while (*r >= '0' && *r <= '9') { r++; n++; }
  return n && !*r;
}

// IT WAS "compare only up to the first ':'", because a series with progress is stored as "tt123:2:1" and whoever searches
// has only "tt123". The blind cut was costly on ids that are NOT IMDb ones: a channel is "cs:channel:<hash>", and the first ':'
// falls right after the two-letter prefix, so every channel became "cs", any one of them "matched" the first in the list, and
// clicking one opened another (#37, report after 1.0.42: "jumps to a different channel"). The same held for "kitsu:12345".
//
// The rule now does not guess by prefix: either the two ids are equal, or what is left over on one side is EXACTLY
// ":<season>:<episode>". That is the only suffix this code itself creates.
static int mesmoTitulo(const char *a, const char *b) {
  size_t na, nb;
  if (!strcmp(a, b)) return 1;
  // What can be left over on one side is ONLY ":<season>:<episode>", which is how series progress is keyed. Whoever searches has
  // the title id; whoever is stored may have the episode attached. Any other difference is another title.
  na = strlen(a); nb = strlen(b);
  { const char *lon = na > nb ? a : b, *cur = na > nb ? b : a;
    size_t nc = na > nb ? nb : na;
    const char *r = lon + nc;
    if (strncmp(lon, cur, nc)) return 0;
    return ehSufixoEp(r); }
}

void cat_dir_gravacao(const char *dir) {
  if (dir && *dir) snprintf(dirGravacao, sizeof dirGravacao, "%s", dir);
}

int cat_indice_por_imdb(const char *imdb) {
  int i;
  if (!imdb || !imdb[0]) return -1;
  for (i = 0; i < cat_n(); i++) {
    const CatItem *c = cat_item(i);
    if (c && c->imdb[0] && mesmoTitulo(c->imdb, imdb)) return i;
  }
  return -1;
}

int cat_indice_por_imdb_tipo(const char *imdb, const char *tipo) {
  int i, achou = -1;
  if (!imdb || !imdb[0] || !tipo_certo(tipo)) return -1;
  catTravar();
  for (i = 0; itens && i < n; i++) {
    if (tipo_certo(itens[i].tipo) &&
        !strcmp(tipo_base(itens[i].tipo), tipo_base(tipo)) &&
        mesmoTitulo(itens[i].imdb, imdb)) { achou = i; break; }
  }
  pthread_mutex_unlock(&pubTrava);
  return achou;
}

int cat_tipo_confirmado_por_id(const char *id, char *tipo, unsigned tam) {
  const char *certo = NULL;
  int ok = 0;
  if (!tipo || !tam) return 0;
  tipo[0] = 0;
  if (!id || !id[0]) return 0;
  catTravar();
  for (int i = 0; itens && i < n; i++) {
    const char *t;
    if (!mesmoTitulo(itens[i].imdb, id) || !tipo_certo(itens[i].tipo)) continue;
    t = tipo_base(itens[i].tipo);
    if (certo && strcmp(certo, t)) goto fim;
    certo = t;
  }
  if (certo && strlen(certo) < tam) { snprintf(tipo, tam, "%s", certo); ok = 1; }
fim:
  pthread_mutex_unlock(&pubTrava);
  return ok;
}

// THE SAME TITLE IN TWO ROWS (#151). The series the person is watching is usually in "Continuar assistindo" AND in the row the
// detail was opened from, and the episodes are only published on the copy of the detail. The player re-resolved by IMDb with
// cat_indice_por_imdb, which returns the FIRST copy (the CW one, at the top): when switching source inside the player, it reopened
// on that copy, with no list, and the "Proximo episodio" disappeared. In the #151 log (id 4439): detail with 132 episodes and, on
// the source switch, "lista com 0 episodios" ("list with 0 episodes").
//
// Order: the copy the caller already had, if it is still the same title and has episodes; otherwise any copy with episodes; otherwise
// the caller's (a film has no list); otherwise the first one.
int cat_indice_titulo(const char *imdb, int preferido) {
  int i, m = cat_n(), primeiro = -1, comEps = -1, prefOk = 0;
  const CatItem *c;
  if (!imdb || !imdb[0] || m < 1) return -1;
  if (preferido >= 0 && preferido < m && (c = cat_item(preferido)) &&
      c->imdb[0] && mesmoTitulo(c->imdb, imdb)) {
    if (cat_n_episodios(preferido) > 0) return preferido;
    prefOk = 1;
  }
  for (i = 0; i < m && comEps < 0; i++) {
    c = cat_item(i);
    if (!c || !c->imdb[0] || !mesmoTitulo(c->imdb, imdb)) continue;
    if (primeiro < 0) primeiro = i;
    if (cat_n_episodios(i) > 0) comEps = i;
  }
  if (comEps >= 0) return comEps;
  return prefOk ? preferido : primeiro;
}

int cat_indice_vivo(int indice, const char *imdb) {
  const CatItem *c;
  if (!imdb || !imdb[0]) return indice;
  if (indice >= 0 && indice < cat_n() && (c = cat_item(indice)) && !strcmp(c->imdb, imdb))
    return indice;
  return cat_indice_titulo(imdb, indice);
}

static int normalizarIndice(int indice) {
  int i = cat_n();
  if (i < 1) return -1;
  return ((indice % i) + i) % i;
}

// Sob pubTrava; aplicarUm ja a segura. Ordem: pubTrava -> epTrava.
static void apontarEpisodio(int indice, int temporada, int episodio) {
  int e;
  if (!(temporada >= 0 && episodio > 0)) return;
  if (itens[indice].temporada != temporada || itens[indice].episodio != episodio) {
    itens[indice].nomeEpisodio[0] = 0;
    itens[indice].tvdbEp = 0;
  }
  itens[indice].temporada = temporada;
  itens[indice].episodio  = episodio;
  mudou();
  for (e = 0; e < cat_n_episodios(indice); e++) {
    const CatEp *ep = cat_episodio(indice, e);
    if (ep && ep->temporada == temporada && ep->episodio == episodio) {
      snprintf(itens[indice].nomeEpisodio, sizeof itens[indice].nomeEpisodio, "%s", ep->nome);
      break;
    }
  }
}

// Mutation per event, without adding a lock to the drawing's reads.
void cat_apontar_episodio(int indice, int temporada, int episodio) {
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  indice = normalizarIndice(indice);
  if (indice >= 0) apontarEpisodio(indice, temporada, episodio);
  pthread_mutex_unlock(&pubTrava);
}

static void aplicarUm(int indice, double posSeg, double durSeg, int temporada, int episodio) {
  itens[indice].progresso = (int)(100.0 * posSeg / durSeg);
  itens[indice].restanteMin = (int)((durSeg - posSeg) / 60.0 + 0.5);
  apontarEpisodio(indice, temporada, episodio);
}

// THE COPIES OF THE SAME WORK (issue #208). The same film is usually in "Continuar assistindo" AND in a catalog row, and each copy
// is a CatItem with its own `progresso`, and it is the OPEN copy's that the detail button ("Retomar"/"Reproduzir") and the player
// (retomarPct) read. Whoever wrote to only one copy (the player to the one it played, the sync via cat_indice_por_imdb = the first,
// the disk to the first that matched) left the tile in the other row on "Reproduzir", starting from zero. Measured in
// tests/retomar_copias.sh: CW at 40%, the catalog row's tile at 0.
static int mesmaCopiaEm(const CatItem *v, int a, int b) {
  if (a == b || !v[a].imdb[0] || !v[b].imdb[0]) return 0;
  if (v[a].tipo[0] && v[b].tipo[0] && strcmp(v[a].tipo, v[b].tipo)) return 0;
  return mesmoTitulo(v[a].imdb, v[b].imdb);
}
static int mesmaCopia(int a, int b) { return mesmaCopiaEm(itens, a, b); }

void cat_aplicar_progresso(int indice, double posSeg, double durSeg, int temporada, int episodio) {
  int j;
  if (durSeg <= 1.0) return;
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  indice = normalizarIndice(indice);
  if (indice < 0) { pthread_mutex_unlock(&pubTrava); return; }
  aplicarUm(indice, posSeg, durSeg, temporada, episodio);
  for (j = 0; j < n; j++)
    if (mesmaCopia(indice, j)) {
      aplicarUm(j, posSeg, durSeg, temporada, episodio);
      itens[j].retomadoMs = itens[indice].retomadoMs;
    }
  mudou();
  pthread_mutex_unlock(&pubTrava);
}

// THE DISK PROGRESS IS APPLIED TO THE NEW BLOCK, BEFORE IT IS PUBLISHED (#203). It used to be applied after the swap, without a lock,
// straight into itens[]: and TSAN caught it, aplicarUm writing into the block the drawing was reading (continuar_desenhar). Worse than
// the read race was what could come along with it: `m = cat_n()` read at the start and itens[j] indexed up to m after another thread
// swapped the block for a SMALLER one (cat_trocar_continuar shrinking the row, cat_tirar_continuar), and a write into an already retired
// block that cat_quadro frees on the next frame. And the `static ProgRegistro regs[]` was the same for two publishers (the montar() thread
// and the "Continuar assistindo" thread, the second sometimes without contTrava: desc_continuar_otimista only tries).
//
// Now: the disk is read OUTSIDE any lock, into a vector of the caller's (lerProgresso), and applied to the `v` vector that only the
// caller can see.
//
// Without looking up the episode name (cat_apontar_episodio would do that): the new block has its episode ranges zeroed at publication,
// so the search never found anything here: it only cleared the name when the episode changes, and that still holds.
static void apontarEm(CatItem *v, int i, int temporada, int episodio) {
  if (!(temporada >= 0 && episodio > 0)) return;
  if (v[i].temporada != temporada || v[i].episodio != episodio) {
    v[i].nomeEpisodio[0] = 0;
    v[i].tvdbEp = 0;
  }
  v[i].temporada = temporada;
  v[i].episodio  = episodio;
}
static void aplicarUmEm(CatItem *v, int i, double posSeg, double durSeg, int temporada, int episodio) {
  v[i].progresso = (int)(100.0 * posSeg / durSeg);
  v[i].restanteMin = (int)((durSeg - posSeg) / 60.0 + 0.5);
  apontarEm(v, i, temporada, episodio);
}

// After the disk: the copy without progress OR with older progress inherits from the newer copy (including a remote CW with no local
// record). Skipping every copy that was not zeroed left old episode and percentage on the copy with meta: choosing a source reopened
// on it and player_definir_episodio zeroed the resume.
// The sources are few (only those that have a bar), so the inner loop is over them and not over the whole catalog: thousands of items
// squared on the TV, no.
//
// THE COPY THE PERSON REMOVED IS NOT A SOURCE. This used to run AFTER podarContinuar(removidoVence) and the removed card was no longer in
// the vector; now it runs before publication (and before the prune), so the same rule applies here.
// A Next Up seed shares the watched episode's timestamp, but points ahead.
// Replaying that episode's progress must not turn the seed back into it.
static int aSeguirAdiante(const CatItem *item, int t, int e, long long ms) {
  return !strcmp(item->tipo, "series") && item->progresso == 0 &&
         item->retomadoMs > 0 && item->retomadoMs >= ms && e > 0 &&
         (item->temporada > t || (item->temporada == t && item->episodio > e));
}
static void espalharEm(CatItem *v, int m) {
  int i, j, k, nf = 0, *fontes;
  for (i = 0; i < m; i++) if (v[i].progresso > 0 && v[i].imdb[0]) nf++;
  if (!nf || !(fontes = malloc(sizeof(int) * (size_t)nf))) return;
  for (i = 0, k = 0; i < m && k < nf; i++)
    if (v[i].progresso > 0 && v[i].imdb[0] && !removidoVence(&v[i], NULL)) fontes[k++] = i;
  nf = k;
  for (j = 0; j < m && nf; j++) {
    int melhor = -1;
    if (!v[j].imdb[0]) continue;
    for (k = 0; k < nf; k++) {
      i = fontes[k];
      if (!mesmaCopiaEm(v, i, j)) continue;
      if (aSeguirAdiante(&v[j], v[i].temporada, v[i].episodio, v[i].retomadoMs)) continue;
      if (v[j].progresso > 0 && v[i].retomadoMs <= v[j].retomadoMs) continue;
      if (melhor < 0 || v[i].retomadoMs > v[melhor].retomadoMs) melhor = i;
    }
    if (melhor < 0) continue;
    v[j].progresso   = v[melhor].progresso;
    v[j].restanteMin = v[melhor].restanteMin;
    v[j].retomadoMs  = v[melhor].retomadoMs;
    apontarEm(v, j, v[melhor].temporada, v[melhor].episodio);
    v[j].tvdbEp = v[melhor].tvdbEp;
  }
  free(fontes);
}

// Outside the lock: prog_ler has its own. NULL with *k = 0 if there is nothing (or no memory): aplicarProgressoEm accepts it and simply
// spreads it.
static ProgRegistro *lerProgresso(int *k) {
  ProgRegistro *regs = malloc(sizeof(ProgRegistro) * PROG_MAX);
  *k = regs ? prog_ler(regs, PROG_MAX) : 0;
  if (*k < 1) { free(regs); regs = NULL; *k = 0; }
  return regs;
}

// Reapplies what is in progresso.c over `v` (m items). The records come from the newest to the oldest, and each title gets only the first
// one that matches: in a series with several recorded episodes, it is the most recent episode that the row and the "Retomar" want to show.
static int aplicarProgressoEm(CatItem *v, int m, const ProgRegistro *regs, int k) {
  char *tocado;
  int i, aplicados = 0;
  if (!v || m < 1) return 0;
  if (k < 1 || !regs) { espalharEm(v, m); return 0; }
  tocado = calloc((size_t)m, 1);
  if (!tocado) return 0;
  for (i = 0; i < k; i++) {
    int j, maisNova = 0;
    // The instant decides by the WORK, not by copy: if some copy (the Trakt card) is newer than this record, no copy gets the record;
    // espalharEm, at the end, gives everyone the state of the newest.
    for (j = 0; j < m; j++)
      if (v[j].imdb[0] && mesmoTitulo(v[j].imdb, regs[i].contentId) &&
          v[j].retomadoMs > 0 && v[j].retomadoMs > regs[i].lastWatchedMs) maisNova = 1;
    for (j = 0; j < m; j++) {
      if (tocado[j] || !v[j].imdb[0] || !mesmoTitulo(v[j].imdb, regs[i].contentId)) continue;
      if (maisNova || aSeguirAdiante(&v[j], regs[i].temporada, regs[i].episodio,
                                   regs[i].lastWatchedMs)) { tocado[j] = 1; continue; }
      // THE ITEM THAT IS ALREADY NEWER THAN THE DISK DOES NOT GO BACK IN TIME. The Trakt item (paused or "up next", issue #66) carries the instant
      // in retomadoMs; an older local record (S1E1 at 3% from 8/9, when Trakt says "watched S1E1 in full on 19/9, up next S1E2") put the already
      // watched episode back on the card, with the other one's badge. Same rule as montarContinuar: the instant decides.
      // ALL the copies, and not only the first (#208): the `break` here gave the record only to the CW card, which comes before the catalog row.
      if (regs[i].durSeg > 1.0) {
        aplicarUmEm(v, j, regs[i].posSeg, regs[i].durSeg, regs[i].temporada, regs[i].episodio);
        aplicados++;
      }
      tocado[j] = 1;
    }
  }
  free(tocado);
  espalharEm(v, m);
  return aplicados;
}

// REMOVES THE ITEM FROM THE WINDOW OF THE ROW THAT CONTAINS IT. Issue #22.
//
// cat_zerar_progresso, just below, erases what the caption draws, but the card STAYS in the row, now without a bar, until the next rebuild
// of the catalog. That is what the reporter described after the fix of the three sources: "e removido mesmo, mas so some quando eu fecho o
// app e abro de novo" ("it is really removed, but it only disappears when I close the app and open it again").
//
// HOW, without breaking the other rows: the windows are disjoint and contiguous (see CatFileira in catalogo.h), so an item belongs to ONE
// row only. Shrinking `n` and shifting the rest WITHIN the window does not move any index of another row: what is left is an orphan slot at
// the end, which no row references. Compacting the item vector, which would be the obvious reflex, would do the opposite: it would change the
// `ini` of all the following rows.
//
// ORDER OF THE TWO WRITES, and it matters because the drawing thread reads without a lock: `n` goes DOWN FIRST. A reader in the middle of this
// sees the row one unit smaller with its content still old (a frame with the card repeated in the worst case), never an index outside the
// window. In the reverse order it would read the orphan slot.
//
// THE REVISION GOES UP HERE TOO (measured on 22/09, tests/cwremover.sh). The home (sincronizarFileiras) gained in 1.4 a short guard by counters:
// with the same cat_revisao, fil_revisao, col_revisao and number of rows, it leaves without looking at the windows. This function shrank `n`
// without bumping anything, so the home kept the OLD count: the removed card was covered by its neighbor and the last one appeared twice (the
// orphan slot), and only the next republication got the row right. Only when the row emptied, nFils changed, did the home see it at once. It is
// the same contract as cat_trocar_continuar, which does the same operation per block swap and always bumped.
//
// THE EPISODE RANGES MOVE ALONG with the items: epIni/epQtd are per index, and shifting only the items would leave each title after the removed
// one with the episodes of its neighbor on the detail page.
//
// Call with pubTrava held. `r` is the row that contains `indice`.
static void tirarDaJanela(int r, int indice) {
  CatFileira *f = &fils[r];
  int quantos, orfao;
  f->n--;
  quantos = f->ini + f->n - indice;
  orfao = f->ini + f->n;
  if (quantos > 0) {
    memmove(&itens[indice], &itens[indice + 1], sizeof(CatItem) * (size_t)quantos);
  }
  pthread_mutex_lock(&epTrava);
  if (quantos > 0 && epIni && epQtd && orfao < nFaixas) {
    memmove(&epIni[indice], &epIni[indice + 1], sizeof(int) * (size_t)quantos);
    memmove(&epQtd[indice], &epQtd[indice + 1], sizeof(int) * (size_t)quantos);
  }
  if (epQtd && orfao < nFaixas) epQtd[orfao] = 0;
  epVersaoSobe();   // os indices andaram: caches derivados recalculam
  pthread_mutex_unlock(&epTrava);
  // A row that emptied leaves the list, otherwise the home draws a title with nothing below it. Same protocol: zeroes the count before touching the vector.
  if (f->n < 1) {
    int k, total = nFils;
    nFils = 0;
    for (k = r; k + 1 < total; k++) fils[k] = fils[k + 1];
    nFils = total - 1;
  }
  revisaoSobe(); mudou();
}

// Devolve 1 se achou e tirou.
int cat_tirar_item_da_fileira(int indice) {
  int r;
  if (indice < 0 || indice >= n) return 0;
  catTravar();
  for (r = 0; r < nFils; r++) {
    CatFileira *f = &fils[r];
    char nome[sizeof f->chave];
    if (indice < f->ini || indice >= f->ini + f->n) continue;
    // COPIES THE NAME FIRST, because the compaction in tirarDaJanela overwrites fils[r] with the next row: reading f->chave after it prints the WRONG
    // name. The test caught it: removing the three items of the "retomada", the third line said "populares".
    snprintf(nome, sizeof nome, "%s", f->chave);
    tirarDaJanela(r, indice);
    printf("[cat] item %d tirado da fileira \"%s\"\n", indice, nome);
    fflush(stdout);
    pthread_mutex_unlock(&pubTrava);
    return 1;
  }
  pthread_mutex_unlock(&pubTrava);
  return 0;
}

// WEAK for the same reason as tend_registrar at the top: the light tests compile catalogo.c without progresso.c. In the app progresso.c defines
// the real one.
__attribute__((weak)) int prog_removido_vence(const char *imdb, long long instanteMs) {
  (void)imdb; (void)instanteMs; return 0;
}
__attribute__((weak)) int prog_tocou(const char *imdb) { (void)imdb; return -1; }

static int fileiraContinuar(void) {
  int r;
  for (r = 0; r < nFils; r++) if (!strcmp(fils[r].chave, "continue_watching")) return r;
  return -1;
}

// Removes from the "Continuar assistindo" window the items for which `quer` answers 1. From the end to the start, so the next index does not
// shift under the loop. pubTrava held. Returns how many were removed.
static int podarContinuar(int (*quer)(const CatItem *, const void *), const void *u) {
  int r = fileiraContinuar(), i, tirados = 0;
  if (r < 0) return 0;
  for (i = fils[r].ini + fils[r].n - 1; r >= 0 && i >= fils[r].ini; i--) {
    if (!quer(&itens[i], u)) continue;
    { int era = nFils;
      tirarDaJanela(r, i);
      tirados++;
      if (nFils != era) break; }   // emptied: the row no longer exists
  }
  return tirados;
}

static int mesmaObraQue(const CatItem *c, const void *u) {
  char a[32], b[32];
  id_base(c->imdb, a, sizeof a);
  id_base((const char *)u, b, sizeof b);
  return a[0] && !strcmp(a, b);
}

// The removal beats the item: see prog_removido_vence. retomadoMs is the paused_at of Trakt/Simkl or the lastWatched of the account; 0 loses, and
// the function itself consults the local record for the case "watched again here".
static int removidoVence(const CatItem *c, const void *u) {
  (void)u;
  return c->imdb[0] && prog_removido_vence(c->imdb, c->retomadoMs);
}
// Casa (2026-12-14): "Hide from this row" keeps the progress, so the hidden card stays a SOURCE of progress
// (removidoVence above) but must not come back through a row rebuild that started before the hide.
static int foraDaFileira(const CatItem *c, const void *u) {
  return removidoVence(c, u) || (c->imdb[0] && prog_oculto_vence(c->imdb, c->retomadoMs));
}

// "REMOVE FROM CONTINUAR ASSISTINDO", RIGHT NOW AND BY IDENTITY.
//
// By imdb, and not by the index that the modal stored: the desc_refazer_continuar thread swaps the block (cat_trocar_continuar) at any moment, and an
// index from before the swap would remove ANOTHER title. Under pubTrava the search and the removal see the same block. It removes ALL the cards of the
// same work in the window: different episodes of the same series are one card for whoever is looking.
int cat_tirar_continuar(const char *imdb) {
  int k;
  if (!imdb || !imdb[0]) return 0;
  catTravar();
  k = podarContinuar(mesmaObraQue, imdb);
  pthread_mutex_unlock(&pubTrava);
  printf("[cat] %s tirado de Continuar assistindo: %d card(s)\n", imdb, k);
  fflush(stdout);
  return k;
}

static void zerarUm(int indice);
void cat_zerar_progresso(int indice) {
  int j;
  if (indice < 0 || indice >= n) return;
  // All the copies of the work (#208): "Assistir do comeco"/"Tirar" ("Watch from the start"/"Remove") on one copy left the other card resuming a record
  // that had already been erased.
  for (j = 0; j < n; j++) if (mesmaCopia(indice, j)) zerarUm(j);
  zerarUm(indice);
  mudou();
}
static void zerarUm(int indice) {
  // The four fields the home reads to decide whether the card enters "Continuar assistindo" are what to write into its caption. Zeroing only `progresso`
  // would leave the line "T1, E8 · 16 min" drawn over a card without a bar.
  itens[indice].progresso   = 0;
  itens[indice].restanteMin = 0;
  itens[indice].temporada   = 0;
  itens[indice].episodio    = 0;
  mudou();
}

void cat_salvar_progresso(int indice, double posSeg, double durSeg) {
  cat_salvar_progresso_ep(indice,posSeg,durSeg,0,0,-1);
}

int cat_salvar_progresso_ep(int indice, double posSeg, double durSeg, int temporada, int episodio,
                             int tocou) {
  indice = normalizarIndice(indice);
  if (indice < 0 || !itens[indice].imdb[0]) return 0;
  // O arquivo e de progresso.c: chave igual a do web, pendente, com hora. O
  // imdb do item pode vir composto ("tt123:4:9", itens do Trakt) — a funcao
  // corta e usa o episodio explicito quando ha.
  // PERSONAL SERVER ITEMS never enter the Nuvio account progress: the
  // server's own check-ins (jellyfin.c) are their authority, and an opaque
  // server id would sync to every device of the account. The card still
  // shows the new position in this session.
  if (jfid_e(itens[indice].imdb)) { cat_aplicar_progresso(indice, posSeg, durSeg, temporada, episodio); return 1; }
  if (!prog_gravar_local(itens[indice].imdb, temporada, episodio, posSeg, durSeg, tocou)) return 0;
  cat_aplicar_progresso(indice, posSeg, durSeg, temporada, episodio);
  return 1;
}

unsigned cat_revisao(void) { return __atomic_load_n(&catRevisao, __ATOMIC_ACQUIRE); }
unsigned cat_revisao_itens(void) { return __atomic_load_n(&catMudancas, __ATOMIC_ACQUIRE); }

// Readers: epTrava only for the time to read two integers. `indiceItem` beyond nFaixas is "no episodes", and not a read outside the vector:
// cat_acrescentar* published a larger `n` BEFORE garantirFaixas grew the ranges.
int cat_n_episodios(int indiceItem) {
  int m = cat_n(), q = 0;
  // epQtd is only born in garantirFaixas, which in cat_carregar comes AFTER applying the disk progress, and applying a series' progress asks for its
  // episodes. Without this guard, startup fell with progress recorded.
  if (m < 1) return 0;
  indiceItem = ((indiceItem % m) + m) % m;
  pthread_mutex_lock(&epTrava);
  if (epQtd && indiceItem < nFaixas) q = epQtd[indiceItem];
  pthread_mutex_unlock(&epTrava);
  return q;
}

const CatEp *cat_episodio(int indiceItem, int i) {
  int m = cat_n();
  const CatEp *e = NULL;
  if (m < 1 || i < 0) return NULL;
  indiceItem = ((indiceItem % m) + m) % m;
  pthread_mutex_lock(&epTrava);
  if (epQtd && epIni && indiceItem < nFaixas && i < epQtd[indiceItem] &&
      epIni[indiceItem] + i < CAT_EP_MAX)
    e = &eps[epIni[indiceItem] + i];
  pthread_mutex_unlock(&epTrava);
  return e;
}

int cat_id_stream(int indiceItem, int t, int e, char *dst, unsigned tam) {
  const CatItem *c = cat_item(indiceItem);
  char base[96];
  int i, n;
  if (!dst || !tam) return 0;
  dst[0] = 0;
  if (!c || !c->imdb[0]) return 0;
  idbase_copiar(c->imdb, base, sizeof base);
  if (t < 0 || e <= 0) { snprintf(dst, tam, "%s", c->imdb); return 1; }
  { // CW copies may have no episodes; reuse the loaded copy's published IDs.
    indiceItem = cat_indice_titulo(c->imdb, indiceItem);
    n = cat_n_episodios(indiceItem);
    for (i = 0; i < n; i++) {
      const CatEp *ep = cat_episodio(indiceItem, i);
      if (ep && ep->temporada == t && ep->episodio == e && ep->vid[0]) {
        snprintf(dst, tam, "%s", ep->vid);
        return 1;
      }
    }
    // Without a published id, the address of an addon's special is not invented.
    if (t == 0 && !idbase_e_imdb(c->imdb)) return 0;
    // Without the video: the convention of anime addons is "<id>:<episode>".
    if (!idbase_e_imdb(c->imdb)) {
      snprintf(dst, tam, "%s:%d", base, e);
      return 1;
    }
  }
  snprintf(dst, tam, "%s:%d:%d", base, t, e);
  return 1;
}

static int episodioFaixaValidaEx(int indice, const char *id, int exigirFinal) {
  size_t a, b;
  if (!id || indice < 0 || indice >= n || !itens || !epIni || !epQtd ||
      indice >= nFaixas || (exigirFinal && itens[indice].epsParciais) ||
      strcmp(itens[indice].tipo, "series") || epIni[indice] < 0 ||
      epQtd[indice] <= 0 || epIni[indice] > CAT_EP_MAX - epQtd[indice]) return 0;
  a = idbase_len(itens[indice].imdb);
  b = idbase_len(id);
  return a == b && !strncmp(itens[indice].imdb, id, a);
}

static int episodioFaixaValida(int indice, const char *id) {
  return episodioFaixaValidaEx(indice, id, 1);
}

int cat_episodios_finais(int indice, const char *id) {
  int ok;
  catTravar();
  pthread_mutex_lock(&epTrava);
  ok = episodioFaixaValida(indice, id);
  pthread_mutex_unlock(&epTrava);
  pthread_mutex_unlock(&pubTrava);
  return ok;
}

int cat_episodio_tvdb(int indice, const char *id, int t, int e) {
  int tvdb = 0;
  catTravar();
  pthread_mutex_lock(&epTrava);
  if (episodioFaixaValida(indice, id)) {
    const CatEp *v = eps + epIni[indice];
    int q = epQtd[indice];
    for (int i = 0; i < q; i++) if (v[i].temporada == t && v[i].episodio == e) {
      if (v[i].tvdbEp <= 0 || (tvdb && tvdb != v[i].tvdbEp)) { tvdb = 0; break; }
      tvdb = v[i].tvdbEp;
    }
    if (tvdb) {
      int mt = 0, me = 0, achou = 0;
      for (int i = 0; i < q; i++) if (v[i].tvdbEp == tvdb) {
        if (!achou) { mt = v[i].temporada; me = v[i].episodio; achou = 1; }
        else if (mt != v[i].temporada || me != v[i].episodio) { tvdb = 0; break; }
      }
    }
  }
  pthread_mutex_unlock(&epTrava);
  pthread_mutex_unlock(&pubTrava);
  return tvdb;
}

// Playback can open while the fast provisional list is still visible. A
// proven TVDB id from that snapshot remains the same episode after an addon
// replaces its season/episode numbering, so capture it before replacement.
int cat_episodio_tvdb_qualquer(int indice, const char *id, int t, int e) {
  int tvdb = 0;
  catTravar();
  pthread_mutex_lock(&epTrava);
  if (episodioFaixaValidaEx(indice, id, 0)) {
    const CatEp *v = eps + epIni[indice];
    int q = epQtd[indice];
    for (int i = 0; i < q; i++) if (v[i].temporada == t && v[i].episodio == e) {
      if (v[i].tvdbEp <= 0 || (tvdb && tvdb != v[i].tvdbEp)) { tvdb = 0; break; }
      tvdb = v[i].tvdbEp;
    }
    if (tvdb) {
      int mt = 0, me = 0, achou = 0;
      for (int i = 0; i < q; i++) if (v[i].tvdbEp == tvdb) {
        if (!achou) { mt = v[i].temporada; me = v[i].episodio; achou = 1; }
        else if (mt != v[i].temporada || me != v[i].episodio) { tvdb = 0; break; }
      }
    }
  }
  pthread_mutex_unlock(&epTrava);
  pthread_mutex_unlock(&pubTrava);
  return tvdb;
}

int cat_episodio_existe_final(int indice, const char *id, int t, int e) {
  int ok = 0;
  catTravar();
  pthread_mutex_lock(&epTrava);
  if (episodioFaixaValida(indice, id)) {
    const CatEp *v = eps + epIni[indice];
    int q = epQtd[indice];
    for (int i = 0; i < q; i++)
      if (v[i].temporada == t && v[i].episodio == e) { ok = 1; break; }
  }
  pthread_mutex_unlock(&epTrava);
  pthread_mutex_unlock(&pubTrava);
  return ok;
}

int cat_episodio_por_tvdb(int indice, const char *id, int tvdb, int *t, int *e) {
  int ok = 0, mt = 0, me = 0;
  catTravar();
  pthread_mutex_lock(&epTrava);
  if (tvdb > 0 && episodioFaixaValida(indice, id)) {
    const CatEp *v = eps + epIni[indice];
    int q = epQtd[indice];
    for (int i = 0; i < q; i++) if (v[i].tvdbEp == tvdb) {
      if (!ok) { mt = v[i].temporada; me = v[i].episodio; ok = mt >= 0 && me > 0; }
      else if (mt != v[i].temporada || me != v[i].episodio) { ok = 0; break; }
    }
  }
  pthread_mutex_unlock(&epTrava);
  pthread_mutex_unlock(&pubTrava);
  if (ok) { if (t) *t = mt; if (e) *e = me; }
  return ok;
}

int cat_copiar_por_id(const char *id, const char *tipo, CatItem *saida) {
  size_t tam;
  int i, melhor = -1;
  if (!id || !*id || !saida) return 0;
  tam = idbase_len(id);
  catTravar();
  for (i = 0; itens && i < n; i++) {
    if (idbase_len(itens[i].imdb) != tam || strncmp(itens[i].imdb, id, tam) ||
        (tipo && *tipo && strcmp(tipo_base(itens[i].tipo), tipo_base(tipo)))) continue;
    if (melhor < 0 || (!itens[melhor].poster[0] && itens[i].poster[0])) melhor = i;
  }
  if (melhor >= 0) *saida = itens[melhor];
  pthread_mutex_unlock(&pubTrava);
  return melhor >= 0;
}

int cat_n_fileiras(void) { return nFils; }
const CatFileira *cat_fileira(int r) {
  return (r >= 0 && r < nFils) ? &fils[r] : NULL;
}

int cat_home_apenas_fixas(void) {
  int r, i, inicial = 1;
  catTravar();
  for (r = 0; r < nFils; r++)
    if (strcmp(fils[r].chave, "continue_watching") &&
        strcmp(fils[r].chave, "social_activity") &&
        strcmp(fils[r].chave, "scout")) { inicial = 0; break; }
  /* Lists may have been merged before any catalogue row. Replacing those
   * items with an early CW/social batch would erase ready watchlist data.
   * Treat unassigned metadata and collection/list flags conservatively too. */
  for (i = 0; inicial && i < n; i++) {
    int dentro = 0;
    if (!itens || itens[i].naLista || itens[i].naColecao) { inicial = 0; break; }
    for (r = 0; r < nFils; r++)
      if (i >= fils[r].ini && i - fils[r].ini < fils[r].n) { dentro = 1; break; }
    if (!dentro) inicial = 0;
  }
  pthread_mutex_unlock(&pubTrava);
  return inicial;
}

int cat_copiar_fileira(const char *chave, CatItem *saida, int max,
                       CatFileira *meta) {
  int r, qtd;
  if (!chave || !*chave || !saida || max < 1) return 0;
  catTravar();
  for (r = 0; r < nFils; r++) {
    CatFileira *f = &fils[r];
    if (strcmp(f->chave, chave) || f->n < 1) continue;
    qtd = f->n < max ? f->n : max;
    if (f->ini < 0 || f->ini + qtd > n || !itens) break;
    memcpy(saida, itens + f->ini, sizeof(CatItem) * (size_t)qtd);
    if (meta) *meta = *f;
    pthread_mutex_unlock(&pubTrava);
    return qtd;
  }
  pthread_mutex_unlock(&pubTrava);
  return 0;
}

// APPENDS a title to the end of the catalog and returns its index.
//
// It exists for the title that came from OUTSIDE: a credit in an actor's filmography or a "Mais como este" item that the owner's catalog does not have.
// Without this the item stayed erased and did not open, which made the filmography decorative.
//
// It uses the SAME block swap as cat_definir_tudo, for the same reason (a reader on the drawing thread inside the old block), with two differences:
//   - it appends at the END, so the row windows (ini,n) keep being valid and do not need to be knocked down;
//   - `n` is NOT zeroed: raising the count after the new block is already published is safe, and zeroing would make the home flicker on every opened title.
// Under pubTrava; the public APIs do not call each other with the lock held.
int ajustes_fonte_biblioteca(void);
static void definir_na_lista(int i, int naLista) {
  if (!itens || n <= 0 || i < 0 || i >= n) return;
  unsigned bit = 1u << ajustes_fonte_biblioteca();
  // Removal also deletes the local save; retain only unrelated remote sources.
  unsigned fontes = naLista ? itens[i].listaFontes | bit : itens[i].listaFontes & ~(bit | 1u);
  int marcada = fontes != 0;
  if (itens[i].naLista == marcada && itens[i].listaFontes == fontes) return;
  itens[i].listaFontes = fontes;
  itens[i].naLista = marcada;
  mudou();
}

void cat_definir_na_lista(int i, int naLista) {
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  if (itens && i >= 0 && i < n) {
    // Index callers also change title membership, across every Home row.
    const char *id = itens[i].imdb;
    for (int j = 0; j < n; j++)
      if (j == i || (id[0] && !strcmp(itens[j].imdb, id)))
        definir_na_lista(j, naLista);
  }
  pthread_mutex_unlock(&pubTrava);
}

// One title lives in several rows. The count, the pointer and each mark belong to the same block published for the whole scan.
int cat_definir_na_lista_imdb(const char *imdb, int naLista) {
  int i, k = 0;
  char id[64];
  if (!imdb || !imdb[0]) return 0;
  snprintf(id, sizeof id, "%s", imdb);
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  for (i = 0; itens && i < n; i++)
    if (!strcmp(itens[i].imdb, id)) { definir_na_lista(i, naLista); k++; }
  pthread_mutex_unlock(&pubTrava);
  return k;
}
int cat_imdb_na_lista(const char *imdb) {
  int i, achou = 0;
  char id[64];
  if (!imdb || !imdb[0]) return 0;
  snprintf(id, sizeof id, "%s", imdb);
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  for (i = 0; itens && i < n; i++)
    if (itens[i].naLista && !strcmp(itens[i].imdb, id)) { achou = 1; break; }
  pthread_mutex_unlock(&pubTrava);
  return achou;
}

int cat_imdb_na_lista_fonte(const char *imdb) {
  return cat_imdb_na_lista_na_fonte(imdb, ajustes_fonte_biblioteca());
}

int cat_imdb_na_lista_na_fonte(const char *imdb, int fonte) {
  int i, achou = 0;
  char id[64];
  if (!imdb || !imdb[0]) return 0;
  snprintf(id, sizeof id, "%s", imdb);
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  for (i = 0; itens && i < n; i++)
    if (itens[i].naLista && !strcmp(itens[i].imdb, id) &&
        (itens[i].listaFontes & (1u << fonte))) { achou = 1; break; }
  pthread_mutex_unlock(&pubTrava);
  return achou;
}

// Resolve only the selected person; preserve concurrent metadata updates.
int cat_elenco_tmdb(int i, const char *imdb, const char *tipo,
                    const char *nome, long tmdb) {
  int ok = 0;
  catTravar();
  if (tmdb > 0 && itens && i >= 0 && i < n &&
      !strcmp(itens[i].imdb, imdb) && !strcmp(itens[i].tipo, tipo)) {
    for (int k = 0; k < itens[i].nElenco; k++) {
      if (strcmp(itens[i].elenco[k].nome, nome)) continue;
      if (!itens[i].elenco[k].tmdb) { itens[i].elenco[k].tmdb = tmdb; mudou(); }
      ok = itens[i].elenco[k].tmdb == tmdb;
      break;
    }
  }
  pthread_mutex_unlock(&pubTrava);
  return ok;
}

// The index is only valid if it still points to the title of the answer. Copying the answer before the lock also accepts an item that belongs to the current block.
void cat_atualizar_item(int i, const CatItem *item) {
  CatItem copia;
  if (!item) return;
  copia = *item;
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  if (itens && i >= 0 && i < n &&
      !strcmp(itens[i].imdb, copia.imdb) &&
      (!tipo_certo(itens[i].tipo) || !strcmp(tipo_base(itens[i].tipo), tipo_base(copia.tipo)))) {
    if (itens[i].posCreditos) copia.posCreditos = 1;   // marca de outro fio sobrevive
    itens[i] = copia;   // an uncertain stored type may be resolved to movie/series
    mudou();
  }
  pthread_mutex_unlock(&pubTrava);
}

void cat_atualizar_item_sem_abas(int i, const CatItem *item) {
  CatItem copia;
  if (!item) return;
  copia = *item;
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  if (itens && i >= 0 && i < n &&
      !strcmp(itens[i].imdb, copia.imdb) &&
      (!tipo_certo(itens[i].tipo) || !strcmp(tipo_base(itens[i].tipo), tipo_base(copia.tipo)))) {
    copia.epsParciais = itens[i].epsParciais;
    copia.nTemporadas = itens[i].nTemporadas;
    memcpy(copia.temporadas, itens[i].temporadas, sizeof copia.temporadas);
    // The post-credits mark arrives from cat_marcar_pos_creditos on another thread; a copy taken before it must not erase it.
    if (itens[i].posCreditos) copia.posCreditos = 1;
    itens[i] = copia;
    mudou();
  }
  pthread_mutex_unlock(&pubTrava);
}

// Copy of item `i` under pubTrava: the block cannot be swapped or freed in the middle. For threads outside the drawing, which do not have the guarantee of cat_item() (the pointer is only valid until the end of the frame).
int cat_copiar_item(int i, CatItem *saida) {
  int ok = 0;
  if (!saida) return 0;
  catTravar();
  if (itens && i >= 0 && i < n) { *saida = itens[i]; ok = 1; }
  pthread_mutex_unlock(&pubTrava);
  return ok;
}

// PARTIAL write: only the synopsis (and the title, if the item has none). It revalidates the identity and the "still without synopsis" under the lock; any other field that another thread has changed since the read stays as it is (revision 2.0.3).
int cat_completar_sinopse(int i, const char *imdb, const char *sinopse,
                          const char *titulo) {
  char id[sizeof itens->imdb];
  int ok = 0;
  if (!imdb || !imdb[0] || !sinopse || !sinopse[0]) return 0;
  snprintf(id, sizeof id, "%s", imdb);
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  if (itens && i >= 0 && i < n && !strcmp(itens[i].imdb, id) && !itens[i].sinopse[0]) {
    snprintf(itens[i].sinopse, sizeof itens[i].sinopse, "%s", sinopse);
    if (!itens[i].titulo[0] && titulo && titulo[0])
      snprintf(itens[i].titulo, sizeof itens[i].titulo, "%s", titulo);
    mudou();
    ok = 1;
  }
  pthread_mutex_unlock(&pubTrava);
  return ok;
}

// Basic fields of the pre-fetch: only gaps, with the identity checked under the same lock.
int cat_completar_basico(int i, const CatItem *c) {
  if (!c || !c->imdb[0]) return 0;
  int ok = 0;
  catTravar();
  if (itens && i >= 0 && i < n && !strcmp(itens[i].imdb, c->imdb) &&
      !strcmp(itens[i].tipo, c->tipo)) {
    if (!itens[i].logo[0] && c->logo[0]) {
      snprintf(itens[i].logo, sizeof itens[i].logo, "%s", c->logo); ok = 1;
    }
    // Casa (2026-12-15): the backdrop too. completarRaso finds it for shallow items, but it was dropped here, so
    // those titles never got a wide picture and the hero (which needs one) was left with a single title.
    if (c->backdrop[0] && strcmp(c->backdrop, c->poster) &&
        (!itens[i].backdrop[0] || !strcmp(itens[i].backdrop, itens[i].poster))) {
      snprintf(itens[i].backdrop, sizeof itens[i].backdrop, "%s", c->backdrop); ok = 1;
    }
    if (!itens[i].meta[0] && c->meta[0]) {
      snprintf(itens[i].meta, sizeof itens[i].meta, "%s", c->meta); ok = 1;
    }
    // Casa (2026-12-19): poster and genres for an item that arrived bare (an add-on-only id on Continue Watching):
    // only where the item has no poster, or a genre line that is just the type ("Serie TV").
    if (!itens[i].poster[0] && c->poster[0]) {
      snprintf(itens[i].poster, sizeof itens[i].poster, "%s", c->poster); ok = 1;
    }
    if (!strstr(itens[i].genero, "\xc2\xb7") && strstr(c->genero, "\xc2\xb7")) {
      snprintf(itens[i].genero, sizeof itens[i].genero, "%s", c->genero); ok = 1;
    }
    // Casa (2026-12-19): a name that is only the type label (the account sent "Serie TV" for an Italian show) is
    // replaced; the item's genre line starts with that same label, so it is compared with that.
    if (c->titulo[0] && strcmp(itens[i].titulo, c->titulo) && itens[i].genero[0]) {
      size_t lt = strlen(itens[i].titulo);
      if (lt && !strncmp(itens[i].genero, itens[i].titulo, lt) &&
          (itens[i].genero[lt] == 0 || !strncmp(itens[i].genero + lt, "  \xc2\xb7", 4))) {
        snprintf(itens[i].titulo, sizeof itens[i].titulo, "%s", c->titulo); ok = 1;
      }
    }
    if (!itens[i].nota && c->nota > 0) { itens[i].nota = c->nota; ok = 1; }
    if (!itens[i].nElenco && c->nElenco > 0 && c->nElenco <= CAT_ELENCO_MAX) {
      itens[i].nElenco = c->nElenco;
      memcpy(itens[i].elenco, c->elenco, sizeof itens[i].elenco); ok = 1;
    }
    if (ok) mudou();
  }
  pthread_mutex_unlock(&pubTrava);
  return ok;
}

// Casa (2026-12-15): the catalog sheet carried the plot in the original language (Korean, Japanese) and the
// gap filler never replaced it, because it only writes where there is no plot. This swaps it, but only while the
// item still holds that same foreign text: a plot written meanwhile by another thread is kept.
int cat_trocar_sinopse(int i, const char *imdb, const char *antiga, const char *sinopse) {
  char id[sizeof itens->imdb];
  int ok = 0;
  if (!imdb || !imdb[0] || !antiga || !antiga[0] || !sinopse || !sinopse[0]) return 0;
  snprintf(id, sizeof id, "%s", imdb);
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  if (itens && i >= 0 && i < n && !strcmp(itens[i].imdb, id) && !strcmp(itens[i].sinopse, antiga)) {
    snprintf(itens[i].sinopse, sizeof itens[i].sinopse, "%s", sinopse);
    mudou();
    ok = 1;
  }
  pthread_mutex_unlock(&pubTrava);
  return ok;
}

// PARTIAL write of the localized text (fioLocalizar): title, synopsis, logo and background (backdrop and backdropCatalogo), each one only if it came and is different: an empty field does not erase, as in aplicarLocItem. It revalidates the identity under the lock; no other field of the item is touched (revision 2.0.3, as in cat_completar_sinopse).
int cat_aplicar_localizado(int i, const char *imdb, const char *titulo,
                           const char *sinopse, const char *logo, const char *fundo) {
  char id[sizeof itens->imdb];
  int ok = 0;
  if (!imdb || !imdb[0]) return 0;
  snprintf(id, sizeof id, "%s", imdb);
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  if (itens && i >= 0 && i < n && !strcmp(itens[i].imdb, id)) {
    CatItem *c = &itens[i];
    if (titulo && titulo[0] && strcmp(titulo, c->titulo)) {
      snprintf(c->titulo, sizeof c->titulo, "%s", titulo); ok = 1; }
    if (sinopse && sinopse[0] && strcmp(sinopse, c->sinopse)) {
      snprintf(c->sinopse, sizeof c->sinopse, "%s", sinopse); ok = 1; }
    if (logo && logo[0] && strcmp(logo, c->logo)) {
      snprintf(c->logo, sizeof c->logo, "%s", logo); ok = 1; }
    if (fundo && fundo[0] && strcmp(fundo, c->backdrop)) {
      snprintf(c->backdrop, sizeof c->backdrop, "%s", fundo);
      snprintf(c->backdropCatalogo, sizeof c->backdropCatalogo, "%s", fundo);
      ok = 1;
    }
    if (ok) mudou();
  }
  pthread_mutex_unlock(&pubTrava);
  return ok;
}

// Appends N in ONE GO. cat_acrescentar copies the whole catalog on every call, and the search called it PER RESULT: with 300 titles in the collection that is ~2.3 MB per copy, times 40 results, on the DRAWING thread, on every keystroke. It was the stall that showed up as "a busca engasga quando digito" ("the search chokes when I type").
//
// A single block swap, following the same order as cat_definir: zeroes `n` before swapping the pointer (the drawing sees an empty catalog for one frame instead of reading freed memory) and does not free the old block here: a reader may be inside it; it dies in cat_quadro, after the frame in progress.
int cat_acrescentar_lote(const CatItem *v, int qtd, int *saidaIdx) {
  CatItem *novo;
  int novoN, k;
  if (!v || qtd < 1) return 0;
  // `n` IS ONLY READ UNDER THE LOCK (crash "free(): invalid pointer", 1.7.0 .tpk). The size was computed before it: if discovery or the "Continuar assistindo" thread published a larger catalog in the middle, the memcpy below copied the new `n` into the block of the old `n` and went past the end: corrupted heap, abort on the next free. tests/catcorrida.sh.
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  if (n < 1) { pthread_mutex_unlock(&pubTrava); return 0; }
  if (n + qtd > CAT_MAX) qtd = CAT_MAX - n;
  if (qtd < 1) { pthread_mutex_unlock(&pubTrava); return 0; }
  novoN = n + qtd;
  novo = malloc(sizeof(CatItem) * (size_t)novoN);
  if (!novo) { pthread_mutex_unlock(&pubTrava); return 0; }
  memcpy(novo, itens, sizeof(CatItem) * (size_t)n);
  memcpy(&novo[n], v, sizeof(CatItem) * (size_t)qtd);
  { int k; for (k = 0; k < qtd; k++) {
      if (v[k].poster[0])   arte_reserva_registrar(v[k].poster,   v[k].imdb, 1);
      if (v[k].backdrop[0]) arte_reserva_registrar(v[k].backdrop, v[k].imdb, 0); } }
  if (saidaIdx) for (k = 0; k < qtd; k++) saidaIdx[k] = n + k;
  aposentar(itens);
  __atomic_store_n(&itens, novo, __ATOMIC_RELEASE);
  nAlocado = novoN;
  // Ranges BEFORE `n` goes up: a reader that sees the new `n` finds its range.
  pthread_mutex_lock(&epTrava);
  garantirFaixas(nAlocado);
  pthread_mutex_unlock(&epTrava);
  __atomic_store_n(&n, novoN, __ATOMIC_RELEASE);
  mudou();
  pthread_mutex_unlock(&pubTrava);
  return qtd;
}

// See catalogo.h. The same block swap as cat_acrescentar_lote (appends at the END, windows stay valid, `n` is not zeroed), done entirely under pubTrava: the caller is the discovery thread, and the "Continuar assistindo" thread may be swapping the block at the same time.
int cat_mesclar_listas(const CatItem *v, int qtd) {
  CatItem *novo;
  int m, k, i, marcados = 0, novos = 0;
  if (!v || qtd < 1) return 0;
  catTravar();
  // NOTHING CHANGES, NOTHING IS COPIED. This is the common case of the silent return (the same list as five minutes ago): each block swap copies the whole catalog, and the CatItem goes past 15 KB.
  { int falta = 0;
    for (k = 0; k < qtd && !falta; k++) {
      int achou = 0;
      if (!v[k].imdb[0]) continue;
      for (i = 0; i < n && !achou; i++)
        if (!strcmp(itens[i].imdb, v[k].imdb) &&
            (!v[k].naLista || itens[i].naLista) &&
            (itens[i].listaFontes & v[k].listaFontes) == v[k].listaFontes &&
            (!v[k].naColecao || itens[i].naColecao)) achou = 1;
      if (!achou) falta = 1;
    }
    if (!falta) { pthread_mutex_unlock(&pubTrava); return 0; } }
  novo = malloc(sizeof(CatItem) * (size_t)(n + qtd > 0 ? n + qtd : 1));
  if (!novo) { pthread_mutex_unlock(&pubTrava); return 0; }
  if (n > 0) memcpy(novo, itens, sizeof(CatItem) * (size_t)n);
  m = n;
  for (k = 0; k < qtd; k++) {
    int achou = 0;
    if (!v[k].imdb[0]) continue;
    for (i = 0; i < m; i++) {
      if (strcmp(novo[i].imdb, v[k].imdb)) continue;
      if (v[k].naLista)   novo[i].naLista = 1;
      novo[i].listaFontes |= v[k].listaFontes;
      if (v[k].naColecao) novo[i].naColecao = 1;
      achou = 1;
    }
    if (achou) { marcados++; continue; }
    if (m >= CAT_MAX) continue;
    novo[m] = v[k];
    if (v[k].poster[0])   arte_reserva_registrar(v[k].poster,   v[k].imdb, 1);
    if (v[k].backdrop[0]) arte_reserva_registrar(v[k].backdrop, v[k].imdb, 0);
    m++; novos++;
  }
  aposentar(itens);
  __atomic_store_n(&itens, novo, __ATOMIC_RELEASE);
  nAlocado = m;
  pthread_mutex_lock(&epTrava);
  garantirFaixas(nAlocado);
  pthread_mutex_unlock(&epTrava);
  __atomic_store_n(&n, m, __ATOMIC_RELEASE);
  mudou();
  pthread_mutex_unlock(&pubTrava);
  printf("[cat] listas do Trakt na tela: %d marcado(s), %d novo(s)\n", marcados, novos);
  fflush(stdout);
  return novos;
}

int cat_acrescentar(const CatItem *item) {
  CatItem *novo;
  int novoN;
  if (!item) return -1;
  // Same rule as cat_acrescentar_lote: `n` only under the lock.
  CAT_TESTE_ANTES_TRAVA();
  catTravar();
  if (n < 1 || n >= CAT_MAX) { pthread_mutex_unlock(&pubTrava); return -1; }
  novoN = n + 1;
  novo = malloc(sizeof(CatItem) * (size_t)novoN);
  if (!novo) { pthread_mutex_unlock(&pubTrava); return -1; }
  memcpy(novo, itens, sizeof(CatItem) * (size_t)n);
  memcpy(&novo[n], item, sizeof(CatItem));
  aposentar(itens);
  __atomic_store_n(&itens, novo, __ATOMIC_RELEASE);
  nAlocado = novoN;
  pthread_mutex_lock(&epTrava);
  garantirFaixas(nAlocado);
  pthread_mutex_unlock(&epTrava);
  __atomic_store_n(&n, novoN, __ATOMIC_RELEASE);
  mudou();
  if (novo[novoN - 1].poster[0]) arte_reserva_registrar(novo[novoN - 1].poster, novo[novoN - 1].imdb, 1);
  if (novo[novoN - 1].backdrop[0]) arte_reserva_registrar(novo[novoN - 1].backdrop, novo[novoN - 1].imdb, 0);
  pthread_mutex_unlock(&pubTrava);
  return novoN - 1;
}

void cat_definir(const CatItem *lista, int qtd) {
  cat_definir_tudo(lista, qtd, NULL, 0);
}

void cat_republicar_fileiras(const CatFileira *novasFils, int nNovas) {
  int k, q, v = 0;
  // nNovas == 0 is valid (#319): removing the last row must empty the screen; with the old guard (< 1) the row of a removed addon stayed published.
  if (!novasFils || nNovas < 0 || n < 1) return;
  q = nNovas > CAT_FIL_MAX ? CAT_FIL_MAX : nNovas;
  catTravar();
  // THE PUBLISHED WINDOW WINS OVER THE ONE FROM THE ASSEMBLY, for the same key. The caller (desc_remontar_fileiras) republishes the snapshot of the last complete assembly, and it does not know what changed afterwards WITHOUT NETWORK: a card removed from "Continuar assistindo" (cat_tirar_continuar) or a rebuild of the row (cat_trocar_continuar, which slides the `ini` of the following ones). Without this, the next sync that rebuilds the rows returned n=3 to a window that was already n=2: the card "came back" as the first item of the row below.
  { static CatFileira ajust[CAT_FIL_MAX];
    int r;
    for (k = 0; k < q; k++) {
      ajust[k] = novasFils[k];
      for (r = 0; r < nFils; r++)
        if (!strcmp(fils[r].chave, ajust[k].chave)) {
          ajust[k].ini = fils[r].ini; ajust[k].n = fils[r].n; break;
        }
      // A key that left the published list because it EMPTIED (the last card of "Continuar assistindo" removed) does not come back with the old window.
      if (r == nFils && !strcmp(ajust[k].chave, "continue_watching")) ajust[k].n = 0;
    }
    // And one that was BORN after the assembly (cat_trocar_continuar creates the row when the first title enters progress) does not vanish: it goes in front, where montar() and cat_trocar_continuar put it.
    { int cw = fileiraContinuar(), tem = 0;
      for (k = 0; k < q; k++) if (!strcmp(ajust[k].chave, "continue_watching")) tem = 1;
      if (cw >= 0 && !tem && q < CAT_FIL_MAX) {
        memmove(ajust + 1, ajust, sizeof *ajust * (size_t)q);
        ajust[0] = fils[cw];
        q++;
      } }
    novasFils = ajust; }
  // THE SAME AS WHAT IS THERE: does not touch. The rebuild without network runs on every sync and every row adjustment; when the result is the same set in the same order, zeroing and rewriting the rows makes the home rebuild for nothing.
  if (q == nFils) {
    int igual = 1;
    for (k = 0; k < q && igual; k++)
      if (strcmp(novasFils[k].chave, fils[k].chave) ||
          strcmp(novasFils[k].base, fils[k].base) ||
          strcmp(novasFils[k].catId, fils[k].catId) ||
          novasFils[k].ini != fils[k].ini || novasFils[k].n != fils[k].n ||
          novasFils[k].estado != fils[k].estado ||
          novasFils[k].socialGeracao != fils[k].socialGeracao) igual = 0;
    if (igual) { pthread_mutex_unlock(&pubTrava); return; }
  }
  nFils = 0;                 // ver a nota em catalogo.h: zera antes de mexer
  for (k = 0; k < q; k++) {
    CatFileira f = novasFils[k];
    if (f.ini < 0 || f.ini > n || (f.n < 1 && !f.estado)) continue;
    if (f.ini + f.n > n) f.n = n - f.ini;
    fils[v++] = f;
  }
  nFils = v;
  // BUMPS THE REVISION whenever the rows changed. cat_definir_tudo and cat_trocar_continuar already do this; without it here, cat_republicar_fileiras (used by desc_remontar_fileiras on a change of order/collection/limit without network) swapped fils[] without telling anyone, and the home only noticed on the next publication from discovery. Now cat_revisao() is a correct guard of the state of the rows, used by sincronizarFileiras in home.c.
  revisaoSobe(); mudou();
  pthread_mutex_unlock(&pubTrava);
}

void cat_definir_tudo(const CatItem *lista, int qtd,
                      const CatFileira *novasFils, int nNovas) {
  double tIni = cat_relogio_ms(), tFora = 0, tTrava = 0, tProg = 0, tTend = 0;
  if (qtd < 0 || qtd > CAT_MAX || (qtd > 0 && !lista)) return;
  // BLOCK SWAP, with no realloc in place.
  //
  // cat_definir runs on the discovery thread while the drawing reads itens[] on the main thread. With realloc, the old block is FREED and the drawing starts reading dead memory: that is how the app began to die in home_desenhar as soon as the catalog grew from 40 to 303. While it was a static vector the address never changed and the problem did not exist.
  //
  // The order of the three lines below is what makes this safe without a lock: zeroing `n` first makes the drawing treat the catalog as empty for one frame (it draws nothing), and only then do the pointer and the count go up. The old block is NOT freed here: a reader may be inside it at this instant. It dies in cat_quadro, when the frame in progress ends (see aposentar, at the top).
  {
    int novoN = qtd > CAT_MAX ? CAT_MAX : qtd;
    CatItem *novo = malloc(sizeof(CatItem) * (size_t)(novoN > 0 ? novoN : 1));
    if (!novo) return;
    if (novoN > 0) memcpy(novo, lista, sizeof(CatItem) * (size_t)novoN);
    // ORDER history per row (tendencia.h), BEFORE the swap and over the parameters: it reads and writes the file, and after the swap `novo` may be freed by a following publication.
    // Art from addon host -> imdb, for the art reserve (#67).
    { int k; for (k = 0; k < novoN; k++) {
        if (novo[k].poster[0])   arte_reserva_registrar(novo[k].poster,   novo[k].imdb, 1);
        if (novo[k].backdrop[0]) arte_reserva_registrar(novo[k].backdrop, novo[k].imdb, 0); } }
    // Casa (2026-12-18): not for the start-up cache. tend_registrar reads two files per row and, on the first start of a
    // new day, writes two more: 31 rows = up to 124 file operations ON THE MAIN THREAD before the first frame. Measured on
    // the Mi Box after a low-memory kill: this publication took 28 s, the start-up watchdog showed "Nuviofy didn't finish
    // opening" over a profile picker that was ready. The cached rows are the last network ones, already registered; the
    // network publication registers them again (with the day rotation) a few seconds later.
    tTend = cat_relogio_ms();
    if (novasFils && !publicandoCache) {
      int k;
      for (k = 0; k < nNovas && k < CAT_FIL_MAX; k++) {
        CatFileira f = novasFils[k];
        if (f.ini < 0 || f.ini > novoN || (f.n < 1 && !f.estado)) continue;
        if (f.ini + f.n > novoN) f.n = novoN - f.ini;
        if (f.n > 0) tend_registrar(&f, novo);
      }
    }
    tTend = cat_relogio_ms() - tTend;
    // Progress is per imdb and lives in progresso.c, so it survives the swap, but it has to be reapplied, because the new items were born zeroed. This is where an account line that before matched nothing starts to match, when its title enters the catalog. On the NEW block, before publishing and outside the lock: see aplicarProgressoEm.
    tProg = cat_relogio_ms();
    { int k; ProgRegistro *regs = lerProgresso(&k);
      aplicarProgressoEm(novo, novoN, regs, k);
      free(regs); }
    tProg = cat_relogio_ms() - tProg;
    // The rows fall TOGETHER with `n`. They are windows (ini,n) over the item vector; leaving the old ones standing for one frame while the vector swaps makes the drawing read outside the range.
    tFora = cat_relogio_ms() - tIni;
    catTravar();
    tTrava = cat_relogio_ms();
    __atomic_store_n(&n, 0, __ATOMIC_RELEASE);
    nFils = 0;
    aposentar(itens);
    __atomic_store_n(&itens, novo, __ATOMIC_RELEASE);
    nAlocado = novoN;
    // Episodes of the previous catalog are not valid for the new one: the indices changed. They are zeroed with `n` at 0, BEFORE the new `n` goes up, so no reader sees a new item with an old range. It used to be done after releasing pubTrava (#203).
    pthread_mutex_lock(&epTrava);
    zerarFaixas(nAlocado);
    pthread_mutex_unlock(&epTrava);
    __atomic_store_n(&n, novoN, __ATOMIC_RELEASE);
    if (novasFils && nNovas > 0) {
      int k, q = nNovas > CAT_FIL_MAX ? CAT_FIL_MAX : nNovas;
      int v = 0;
      for (k = 0; k < q; k++) {
        CatFileira f = novasFils[k];
        // Cuts the window to what really remains. A catalog that answered fewer items than expected would leave the row pointing to its neighbor.
        if (f.ini < 0 || f.ini > n || (f.n < 1 && !f.estado)) continue;
        if (f.ini + f.n > n) f.n = n - f.ini;
        fils[v++] = f;
      }
      nFils = v;
    }
    // THE FULL CYCLE DOES NOT BRING BACK ANYTHING EITHER. montar() calls montarContinuar at the start and publishes here dozens of seconds later (the manifests): a removal made in the middle would be lost. See the same prune in cat_trocar_continuar. The episode ranges it shifts have already been zeroed above.
    podarContinuar(foraDaFileira, NULL);
    revisaoSobe(); mudou();
    pthread_mutex_unlock(&pubTrava);
    tTrava = cat_relogio_ms() - tTrava;
  }
  // Casa (2026-12-18): the trend files on their own, to tell disk from memory the next time start-up is slow.
  printf("[perf] cat_definir_tudo: %d itens, fora da trava %.1f ms, DENTRO da trava %.1f ms, progresso do disco %.1f ms (fora da trava), tendencia %.1f ms%s, total %.1f ms\n",
         qtd, tFora, tTrava, tProg, tTend, publicandoCache ? " (cache: pulada)" : "", cat_relogio_ms() - tIni);
  fflush(stdout);
}

// SWAPS ONLY THE WINDOW OF "CONTINUAR ASSISTINDO" (issue #38).
//
// The row was only rebuilt inside montar(), in the full cycle of discovery. Outside it, nothing rebuilt it: leaving the player updated the progress of the item in place (cat_salvar_progresso_ep), but a title that ENTERED progress did not appear in the row, and one that FINISHED did not leave it until the next cycle: the "nao atualiza ou demora" ("it does not update or it takes a while") of the report. The account's progress, which arrives through the sync outside any cycle, fell into the same void.
//
// The operation is a block swap just like cat_definir_tudo: the row's window is always at ini=0 (the two publication points put it there), so the new vector is [new items][rest of the collection from the end of the old window]. The following rows move `delta` positions in `ini`, the windows are disjoint, so no other changes content. An emptied row leaves the list; a row that did not exist enters at position 0, where montar() would put it.
//
// Runs under pubTrava: discovery may be swapping the catalog at this same instant, and two simultaneous swaps would free the same block twice.
void cat_trocar_continuar(const CatItem *lista, int qtd) {
  // static (40 KB): only used after pubTrava, which serializes the calls.
  static CatFileira novas[CAT_FIL_MAX];
  CatItem *novo;
  int r, cw = -1, cwIni = 0, cwN = 0, delta, novoN, nv = 0, nRegs;
  double tTrava, tProg;
  // The disk is read BEFORE the lock (#203); the application is on the new block, before it is published. See aplicarProgressoEm.
  ProgRegistro *regs;
  if (qtd < 0) qtd = 0;
  regs = lerProgresso(&nRegs);
  catTravar();
  tTrava = cat_relogio_ms();
  for (r = 0; r < nFils; r++)
    if (!strcmp(fils[r].chave, "continue_watching")) {
      cw = r; cwIni = fils[r].ini; cwN = fils[r].n; break;
    }
  delta = qtd - cwN;
  novoN = n + delta;
  if (novoN > CAT_MAX) { qtd -= novoN - CAT_MAX; delta = qtd - cwN; novoN = CAT_MAX; }
  if (novoN < 0) { pthread_mutex_unlock(&pubTrava); free(regs); return; }
  novo = malloc(sizeof(CatItem) * (size_t)(novoN > 0 ? novoN : 1));
  if (!novo) { pthread_mutex_unlock(&pubTrava); free(regs); return; }
  if (cwIni) memcpy(novo, itens, sizeof(CatItem) * (size_t)cwIni);
  if (qtd) memcpy(novo + cwIni, lista, sizeof(CatItem) * (size_t)qtd);
  if (n - cwIni - cwN > 0)
    memcpy(novo + cwIni + qtd, itens + cwIni + cwN,
           sizeof(CatItem) * (size_t)(n - cwIni - cwN));
  for (r = 0; r < nFils; r++) {
    CatFileira f = fils[r];
    if (r == cw) { f.n = qtd; }
    else if (f.ini >= cwIni + cwN) f.ini += delta;
    if (f.n < 1 && !f.estado) continue;
    novas[nv++] = f;
  }
  if (cw < 0 && qtd > 0 && nv < CAT_FIL_MAX) {
    memmove(novas + 1, novas, sizeof *novas * (size_t)nv);
    memset(&novas[0], 0, sizeof novas[0]);
    snprintf(novas[0].chave,  sizeof novas[0].chave,  "continue_watching");
    snprintf(novas[0].titulo, sizeof novas[0].titulo, "Continuar assistindo");
    snprintf(novas[0].tipo,   sizeof novas[0].tipo,   "movie");
    novas[0].ini = 0; novas[0].n = qtd;
    nv++;
  }
  // Still private: nobody else sees `novo` yet. The cost stays inside the lock (the block can only be assembled with it), and it is measured below.
  tProg = cat_relogio_ms();
  aplicarProgressoEm(novo, novoN, regs, nRegs);
  tProg = cat_relogio_ms() - tProg;
  __atomic_store_n(&n, 0, __ATOMIC_RELEASE);
  nFils = 0;
  aposentar(itens);
  __atomic_store_n(&itens, novo, __ATOMIC_RELEASE);
  nAlocado = novoN;
  // The indices moved: no episode range is valid for the new item. With `n` at 0 and under pubTrava (#203). Before, it was after releasing it, and the realloc of garantirFaixas ran while the drawing was reading epQtd.
  pthread_mutex_lock(&epTrava);
  zerarFaixas(nAlocado);
  pthread_mutex_unlock(&epTrava);
  __atomic_store_n(&n, novoN, __ATOMIC_RELEASE);
  memcpy(fils, novas, sizeof *novas * (size_t)nv);
  nFils = nv;
  // THE REFRESH DOES NOT BRING BACK WHAT WAS REMOVED. montarContinuar already filters, but a thread that assembled BEFORE the removal and publishes AFTER it would pass the old item; under the same lock as cat_tirar_continuar, either the removal already marked it (and the prune catches it here) or it comes later (and removes it by imdb).
  { int podados = podarContinuar(foraDaFileira, NULL);
    qtd -= podados; }
  revisaoSobe(); mudou();
  pthread_mutex_unlock(&pubTrava);
  tTrava = cat_relogio_ms() - tTrava;
  free(regs);
  printf("[cat] continuar assistindo refeita: %d item(ns), trava %.1f ms (progresso %.1f ms)\n",
         qtd, tTrava, tProg);
  fflush(stdout);
}

// Runs on the buscarEps thread (one per series page) and on the one in montar(), with the drawing reading. All under epTrava (#203): before, epIni/epQtd were written into the pointer that garantirFaixas, on another thread, might have just freed.
// POST-CREDITS SCENE (TMDB 179430/179431): the detail thread discovers the signal after the item is already published; it writes only this bit, without republishing the whole CatItem (which would swap the episode ranges in the middle of a read). Runs on a thread outside the drawing, like cat_definir_episodios.
void cat_marcar_pos_creditos(const char *imdb, int pos) {
  int i;
  if (!imdb || !imdb[0]) return;
  pthread_mutex_lock(&pubTrava);
  if (itens)
    for (i = 0; i < n; i++)
      if (!strcmp(itens[i].imdb, imdb) && itens[i].posCreditos != (pos ? 1 : 0)) {
        itens[i].posCreditos = pos ? 1 : 0;   // every row with the work, not only the first
        mudou();
      }
  pthread_mutex_unlock(&pubTrava);
}

void cat_definir_episodios(int indiceItem, const CatEp *lista, int qtd) {
  int m = cat_n();
  if (!lista || qtd < 1 || m < 1) return;
  indiceItem = ((indiceItem % m) + m) % m;
  if (qtd > CAT_EP_MAX) qtd = CAT_EP_MAX;
  pthread_mutex_lock(&epTrava);
  // A range not yet created for this index (the `n` went up before): there is nowhere to write. Whoever asked will ask again when the revision moves.
  if (!epIni || !epQtd || indiceItem >= nFaixas) {
    pthread_mutex_unlock(&epTrava);
    return;
  }
  // Appends to the end of the common vector. Switching seasons several times accumulates, but the CAT_EP_MAX cap holds and the cost of compacting does not pay off.
  if (nEps + qtd > CAT_EP_MAX) {
    nEps = 0;
    // Invalidate the indices before reusing the storage: otherwise another series would start showing the episodes of the work that was just loaded.
    memset(epQtd,0,(size_t)nFaixas*sizeof *epQtd);
    memset(epIni,0,(size_t)nFaixas*sizeof *epIni);
    epGeracaoSobe();   // the other series lost their list: whoever shows it asks again
  }
  memcpy(&eps[nEps], lista, sizeof(CatEp) * (size_t)qtd);
  epIni[indiceItem] = nEps;
  epQtd[indiceItem] = qtd;
  nEps += qtd;
  epVersaoSobe();   // conteudo novo (mesma contagem conta): caches derivados
  pthread_mutex_unlock(&epTrava);
}

// An item's genres, as a list of pieces separated by " · ". The first field is always "Filme"/"Programa de TV" and does not count as a genre.
static int compartilhaGenero(const CatItem *a, const CatItem *b) {
  const char *p = a->genero;
  int primeiro = 1;
  while (p && *p) {
    const char *sep = strstr(p, "\xc2\xb7");
    char termo[64];
    size_t n;
    if (!sep) break;
    p = sep + 2;
    while (*p == ' ') p++;
    sep = strstr(p, "\xc2\xb7");
    n = sep ? (size_t)(sep - p) : strlen(p);
    while (n && (p[n - 1] == ' ')) n--;
    if (n && n < sizeof termo) {
      memcpy(termo, p, n);
      termo[n] = 0;
      if (strstr(b->genero, termo)) return 1;
    }
    primeiro = 0;
    if (!sep) break;
  }
  (void)primeiro;
  return 0;
}

int cat_similares(int indice, int *saida, int max) {
  int m = cat_n(), i, k = 0;
  const CatItem *base;
  if (m < 1 || !saida || max < 1) return 0;
  indice = ((indice % m) + m) % m;
  base = &itens[indice];
  for (i = 0; i < m && k < max; i++) {
    if (i == indice) continue;
    if (base->tipo[0] && itens[i].tipo[0] && strcmp(base->tipo, itens[i].tipo)) continue;
    if (!compartilhaGenero(base, &itens[i])) continue;
    saida[k++] = i;
  }
  // With no genre in common the row would be empty; in that case it is better to show the neighbors of the same type than to make the section disappear.
  for (i = 0; i < m && k < max; i++) {
    int j, ja = 0;
    if (i == indice) continue;
    for (j = 0; j < k; j++) if (saida[j] == i) { ja = 1; break; }
    if (ja) continue;
    if (base->tipo[0] && itens[i].tipo[0] && strcmp(base->tipo, itens[i].tipo)) continue;
    saida[k++] = i;
  }
  // Nota alta primeiro.
  { int a, b, t;
    for (a = 0; a < k; a++)
      for (b = a + 1; b < k; b++)
        if (itens[saida[b]].nota > itens[saida[a]].nota) {
          t = saida[a]; saida[a] = saida[b]; saida[b] = t;
        } }
  return k;
}
