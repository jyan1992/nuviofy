// Execution of ONE Nuvio plugin scraper in QuickJS, the engine; who decides
// which scrapers run and what to do with the sources is plugins.c.
//
// A NEW runtime per execution (as in the official Android): nothing from one scraper
// leaks into the next, and releasing the runtime gives back all the memory at once.
// The event loop (promises, setTimeout, fetch) runs ON THE THREAD OF THE CALLER;
// each fetch goes to a thread of the network pool (plugrede_pedir = N01 rede_pedir
// in native) and comes back to the loop through a box with a lock. The JS is only touched by the
// loop thread; no lock is held during network or disk.
//
// LIMITS (F09), all checked BEFORE allocating:
//   * JS heap per runtime (JS_SetMemoryLimit) and a GLOBAL BUDGET summed over
//     all live runtimes + HTML documents (pj_orcamento_definir): the
//     allocator refuses when the sum would pass the ceiling;
//   * HTML document: a per-runtime ceiling and a global reserve before assembling;
//   * network: a body ceiling per response and a global budget of response bytes in
//     flight, reserved before the request goes out; per-runtime queue
//     limited (in flight, waiting and total per execution);
//   * live timers limited.
// The deadline of the whole execution, cancellation by flag/callback and GENERATION (RedeJob
// of the owner's group) interrupt the JS (interrupt handler) and the fetches in flight.
#ifndef NV_PLUGINJS_H
#define NV_PLUGINJS_H
#include <stddef.h>
#include "rede.h"

typedef struct {
  const char *codigo;          // fonte do scraper (JS)
  size_t nCodigo;
  const char *arquivo;         // nome para mensagens de erro ("providers/x.js")
  const char *idScraper, *nomeScraper;
  const char *tmdbId;          // "27205"
  const char *tipo;            // "movie" | "tv"
  int temporada, episodio;     // <= 0 = null
  const char *tmdbChave;       // TMDB_API_KEY do scraper ("" = nenhuma)
  const char *ajustesJson;     // SCRAPER_SETTINGS ("{}")
  int prazoMs;                 // o scraper inteiro (0 = 20 s)
  int redeSegundos;            // cada fetch (0 = 15 s)
  long redeMaxBytes;           // corpo de cada resposta (0 = 5 MB)
  long memoriaMax;             // teto do runtime (0 = 48 MB)
  long domMax;                 // teto dos documentos HTML (0 = 16 MB)
  int maxResultados;           // 0 = 150
  int verLog;                  // 1 = the scraper's console.log goes to stdout
  int *cancelado;              // opcional, lido atomico: 1 para e descarta; 2 corta
  int (*parar)(void *);        // optional: != 0 for (no UI work)
  void *pararU;
  RedeJob *job;                // optional: generation of the execution (kept here)
  RedeGrupo *grupo;            // optional: each fetch gets a job from this group
} PjPedido;

typedef struct {
  char *json;                  // {"streams":[...]} no formato Stremio (malloc)
  int n;                       // fontes no json
  unsigned long ms;            // tempo total
  unsigned long msCompilar;    // ambiente + codigo do scraper
  size_t memPico;              // pico do runtime QuickJS + DOM
  size_t domPico;              // pico dos documentos HTML (htmlq)
  int fetches, fetchesFalhos, fetchesRecusados;
  long bytesRede;
  int estourou;                // 1 = prazo, memoria ou cancelamento
  int cancelado;               // 1 = cancelamento/geracao (resultado descartado)
  int semMemoria;              // 1 = the runtime's ceiling or the global budget
  int criptoUsado;             // 1 = o scraper carregou o CryptoJS
  char erro[240];              // "" quando terminou normalmente
} PjResultado;

// BLOCKS until the scraper finishes, exceeds the deadline or is cancelled. Call from a thread with a stack of pj_pilha() bytes. Returns the number of sources (0 when
// cancelled: the json is discarded).
int  pj_executar(const PjPedido *p, PjResultado *r);
void pj_resultado_soltar(PjResultado *r);
size_t pj_pilha(void);

// GLOBAL budget (all runtimes together). heap = JS + DOM; network = response
// bodies in flight. Zero keeps the current one. Per-platform default in the code.
void   pj_orcamento_definir(size_t heap, size_t rede);
size_t pj_orcamento_heap_uso(void);
size_t pj_orcamento_rede_uso(void);
// For the tests: highest global use ever seen (heap) since the last reset.
size_t pj_orcamento_heap_pico(void);
void   pj_orcamento_zerar_pico(void);

#endif
