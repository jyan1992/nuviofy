// The curation of the Herói row: the rest of the contract is in curadoria.h.
#include "curadoria.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// --- estado -----------------------------------------------------------------

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
// TWO COPIES, one in use and one spare (curadoria.h: "the drawing loop only reads"): the network thread
// writes into the spare and swaps the two under the mutex; whoever draws holds the pointer to the old one
// for a frame without reading a word half-way. The next thread (30 min later) writes into the other;
// nobody rewrites a buffer that is still in the hands of whoever drew it.
static char estadoImdb[2][64];   // "" sem curadoria
static char estadoTexto[2][240];
static int ativo;                // which copy is in the hands of the getters
static unsigned revisao;
static char url[300];

#ifndef CURADORIA_TESTE
#include "dados.h"
#include "rede.h"
#include <SDL2/SDL_timer.h>
// The owner's channel cycle (avisos.c): read now and then, never on the drawing thread, never more than
// one read at a time.
#define NV_CURADORIA_MIN 30
static pthread_t fio;
static int fioVivo;
static int urlLida;            // carregar() has not run yet in this process
static unsigned geracaoUrl;    // invalidates the response of a thread for an old address
static Uint32 lidaEm;   // 0 = nunca
#endif

unsigned curadoria_revisao(void) {
  unsigned v;
  pthread_mutex_lock(&trava);
  v = revisao;
  pthread_mutex_unlock(&trava);
  return v;
}

const char *curadoria_imdb(void) {
  int i;
  pthread_mutex_lock(&trava);
  i = ativo;
  pthread_mutex_unlock(&trava);
  return estadoImdb[i];   // static: valid until the next call
}

const char *curadoria_texto(void) {
  int i;
  pthread_mutex_lock(&trava);
  i = ativo;
  pthread_mutex_unlock(&trava);
  return estadoTexto[i];
}

int curadoria_ativa(void) { return curadoria_imdb()[0] != 0; }

// THE KEYS THE SERVER ALREADY SENDS (rotaReceber, servidor/recomendacoes): imdb, tipo, titulo, poster,
// ano, modelo, texto. Only imdb and texto matter here: the title, the art and the rest come from the
// catalog, which is the one that has them.
static int receberObjeto(const char *ini, const char *fim) {
  char imdb[64] = "", texto[240] = "";
  js_texto(ini, fim, "imdb", imdb, sizeof imdb);
  js_texto(ini, fim, "texto", texto, sizeof texto);
  if (!imdb[0]) return 0;
  pthread_mutex_lock(&trava);
  snprintf(estadoImdb[!ativo], sizeof estadoImdb[0], "%s", imdb);
  snprintf(estadoTexto[!ativo], sizeof estadoTexto[0], "%s", texto);
  ativo = !ativo;   // the old copy stays valid for whoever held it
  revisao++;
  pthread_mutex_unlock(&trava);
  return 1;
}

int curadoria_receber(const char *corpo) {
  const char *p;
  int ok = 0;
  if (!corpo) return 0;
  if ((p = js_raiz_array(corpo))) {           // array: vale a primeira entrada
    ok = receberObjeto(p, js_fim(p));
  } else if ((p = strchr(corpo, '{')))        // single object
    ok = receberObjeto(p, corpo + strlen(corpo));
  if (!ok) {
    // WITHOUT CURATION IS A STATE, not an error: the body may be a 404 as text, a {"erro":...} or JSON without
    // imdb; in all of them the row falls back to its own source and the badge must not say "Curadoria".
    pthread_mutex_lock(&trava);
    if (estadoImdb[ativo][0] || estadoTexto[ativo][0]) revisao++;
    estadoImdb[!ativo][0] = 0;
    estadoTexto[!ativo][0] = 0;
    ativo = !ativo;
    pthread_mutex_unlock(&trava);
  }
  return ok;
}

// --- the choice of the card ------------------------------------------------------

int curadoria_escolher(const int *itens, int n, int catN, int curadoria,
                       unsigned *semente) {
  unsigned s;
  if (curadoria >= 0 && curadoria < catN) return curadoria;
  if (itens && n > 0) return itens[0];
  if (catN < 1) return -1;
  if (!semente) return 0;
  if (*semente) {
    // THE CATALOG SHRANK: the session's draw may have fallen outside it ("Hide watched movies" eats a title,
    // the feed shortens the list). Outside the limits it is NOT stable: it is a blank card, so draw again.
    if ((int)*semente <= catN) return (int)*semente - 1;
  }
  s = (unsigned)time(NULL);
  *semente = (unsigned)(rand_r(&s) % (unsigned)catN) + 1;
  return (int)*semente - 1;
}

// --- the address and the read thread --------------------------------------------

#ifdef CURADORIA_TESTE
// The test feeds the parser directly (curadoria_receber); address in memory.
int curadoria_definir_url(const char *u) {
  snprintf(url, sizeof url, "%s", u && u[0] ? u : "");
  return 1;
}
const char *curadoria_url(void) { return url; }
void curadoria_passo(void) {}

#else
static void carregar(void);

static void *fioFn(void *u) {
  char *corpo, endereco[sizeof url];
  unsigned geracao;
  int vivo = 1;
  (void)u;
  // The address can change in Settings while the thread runs: copy it under the mutex, never read `url`
  // loose while definir_url writes. The generation together guarantees that the response is still FROM the
  // address it asked for: an old thread cannot republish a recommendation after turning off or changing the
  // curation.
  pthread_mutex_lock(&trava);
  snprintf(endereco, sizeof endereco, "%s", url);
  geracao = geracaoUrl;
  pthread_mutex_unlock(&trava);
  corpo = rede_baixar_com(endereco, 15, NULL);
  pthread_mutex_lock(&trava);
  vivo = geracao == geracaoUrl && endereco[0] && !strcmp(endereco, url);
  pthread_mutex_unlock(&trava);
  if (corpo) {
    if (vivo && !curadoria_receber(corpo))
      printf("[curadoria] corpo sem recomendacao\n");
    free(corpo);
  }
  fflush(stdout);
  // fioVivo and lidaEm are read in the step without any mutex: under `trava`, like the rest of the state.
  // And the deadline of an EXPIRED response is zero: the address has already changed, so there is no point
  // postponing the read of the new one by the old one's 30-min cycle.
  pthread_mutex_lock(&trava);
  lidaEm = vivo ? SDL_GetTicks() : 0;
  fioVivo = 0;
  pthread_mutex_unlock(&trava);
  return NULL;
}

void curadoria_passo(void) {
  Uint32 agora;
  // Without depending on Settings: Home calls the step before anyone has read curadoria_url(), and this is
  // where the stored address enters the cycle.
  if (!urlLida) { carregar(); urlLida = 1; }
  pthread_mutex_lock(&trava);
  if (!url[0]) { pthread_mutex_unlock(&trava); return; }
  pthread_mutex_unlock(&trava);
  agora = SDL_GetTicks();
  pthread_mutex_lock(&trava);
  if (fioVivo || (lidaEm && agora - lidaEm < (Uint32)NV_CURADORIA_MIN * 60000u)) {
    pthread_mutex_unlock(&trava);
    return;
  }
  // BEFORE THE CREATE, like the owner's channel (avisos.c): the network may refuse in ~50µs and the thread
  // may finish before the create returns; in the old order the 1 of the step covered the 0 of the thread, and
  // the curation froze until the app restarted.
  fioVivo = 1;
  pthread_mutex_unlock(&trava);
  // Detach like the rest of the house (avisos.c): the TV lives for days, each cycle is a thread every 30 min;
  // without detach one leaks per cycle. And if the create fails (EAGAIN), also mark the deadline: without this
  // it would try on every frame.
  if (pthread_create(&fio, NULL, fioFn, NULL) == 0) pthread_detach(fio);
  else {
    pthread_mutex_lock(&trava);
    fioVivo = 0;
    lidaEm = agora;
    pthread_mutex_unlock(&trava);
  }
}

// The address lives in curadoria.txt in the data folder, per device: the same place as the P2P server
// address (p2p.txt). It belongs to the TV's owner, not to the account.
static void carregar(void) {
  char *t = dados_ler("curadoria.txt");
  url[0] = 0;
  if (t) {
    size_t i = 0;
    while (t[i] == ' ' || t[i] == '\t' || t[i] == '\n' || t[i] == '\r') i++;
    snprintf(url, sizeof url, "%s", t + i);
    url[strcspn(url, " \t\n\r")] = 0;
    free(t);
  }
}

const char *curadoria_url(void) {
  if (!urlLida) { carregar(); urlLida = 1; }
  return url;
}

int curadoria_definir_url(const char *u) {
  char nova[sizeof url] = "";
  size_t i = 0;
  while (u && (u[i] == ' ' || u[i] == '\t')) i++;
  if (u && u[i] && strncmp(u + i, "http://", 7) && strncmp(u + i, "https://", 8))
    return 0;
  if (u && u[i]) snprintf(nova, sizeof nova, "%s", u + i);
  pthread_mutex_lock(&trava);
  if (strncmp(url, nova, sizeof url)) {
    geracaoUrl++;
    // CHANGING THE ADDRESS RESTARTS THE CYCLE: without the zero the step waited the 30 min of the read of the
    // OLD address, and A's movie stayed on screen with B's configuration (the badge saying "Curadoria" from
    // another JSON).
    lidaEm = 0;
    // And it cuts the recommendation too, as when turning off: A's movie is not B's curation (and a thread in
    // flight cannot republish it; the generation vetoes the response).
    estadoImdb[!ativo][0] = 0;
    estadoTexto[!ativo][0] = 0;
    ativo = !ativo;
    revisao++;
  }
  snprintf(url, sizeof url, "%s", nova);
  pthread_mutex_unlock(&trava);
  if (nova[0]) dados_gravar("curadoria.txt", nova);
  else dados_apagar("curadoria.txt");
  return 1;
}
#endif
