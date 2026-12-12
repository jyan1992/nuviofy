// FRIENDS OF A TITLE: who, among the friends, WATCHED and/or LIKED a title. Feeds the faces chip on
// the Home poster, the "Fabi gostou · Rafa e Mari assistiram" line of the highlight, and the island
// on the title page.
//
// THERE IS NO INDEX BY TITLE ON THE SERVER, and no new route was created: the index comes from what
// socialvis.h already has, the friends' RAW events (socialvis_bruto: watching now, finished, reaction
// to "O que achou?", tracker rating, and what was sent to me), turned inside out: imdb -> up to
// AMT_MAX friends. Raw and not the clean feed: the feed joins lines and drops the "comecou" event.
// Only what the friend PUBLISHED exists (the server already filters by reach/activity enabled); this
// module never asks for or invents data.
//
// COST: the index is rebuilt only when socialvis_revisao() changes (at most every 250 ms the query
// sees it). Whoever draws reads a small copy and never allocates. `amigostitulo_revisao()` goes up on
// every rebuild.
#ifndef NV_AMIGOSTITULO_H
#define NV_AMIGOSTITULO_H
#include "socialvis.h"

#define AMT_MAX 8          // friends kept per title (the real total goes in `total`)
#define AMT_TITULOS_MAX SV_EVENTOS_MAX
// "Parou no E3" (stopped at E3) only when it REALLY stopped: no new event for longer than this.
#define AMT_PAROU_S (21LL * 86400)

typedef struct {
  char id[96], nome[64], avatar[256];
  int  gostou;             // most recent positive reaction; without a reaction, tracker rating >= 70
  int  viu;                // finished, watching now, reacted or rated
  int  agora;              // assistindo agora
  int  temporada, episodio;// how far they got; 0 = unknown / film
  // WHAT IS USEFUL ON THE TITLE PAGE (owner, 06/10/2026: "so aparecer que viu nao muda muito, tem que dar informacoes uteis"):
  int  recomendou;         // sent me this title (SV_MANDOU)
  char recTexto[72];       // a frase da recomendacao ("" = nenhuma)
  int  reacao;             // newest SV_REAC_* (SV_REAC_NADA = did not react)
  int  nota;               // nota de tracker 0..100; 0 = nao avaliou
  int  terminou;           // finished film / at least one episode finished
  int  serie;
  long long quando;        // his newest event on this title (other than what sent it to me)
  char resposta[64];       // what answered a rec of MINE on this title ("" = nothing)
  int  gosto;              // % of taste similar to mine; -1 = unknown
} AmigoTit;

typedef struct {
  char imdb[24];
  int  n;                  // quantos em a[] (<= AMT_MAX)
  int  total;              // quantos amigos ao todo
  int  nGostou, nViu;      // totals: who liked it / who only watched
  int  nRecomendou;        // quantos me mandaram o titulo
  int  nOpiniao;           // quantos reagiram ou deram nota
  int  nNaoGostou, nMeio;  // of the opinions: did not like / so-so
  AmigoTit a[AMT_MAX];     // recommended > opined (liked earlier) > progress > only watched; the newest first
} AmigosTitulo;

// Builds the index from events (newest first). Pure: does not read socialvis; this is what the tests
// use. Returns how many titles were added.
int  amigostitulo_montar(const SvEvento *ev, int n);
// Per frame, cheap: re-checks the feed and rebuilds only when it changed.
void amigostitulo_atualizar(void);
unsigned amigostitulo_revisao(void);
// 1 = there are friends on this title (copy in *saida, which may be NULL).
int  amigostitulo_obter(const char *imdb, AmigosTitulo *saida);
// Text of the highlight line: "Fabi gostou · Rafa e Mari assistiram". "" with no friends.
void amigostitulo_linha_destaque(const AmigosTitulo *t, char *dst, size_t tam);
// Island text: "Mari gostou · Fabi viu até o E8" (up to 2 friends, "+N" for the rest).
void amigostitulo_linha_ilha(const AmigosTitulo *t, char *dst, size_t tam);
// THE TITLE PAGE ISLAND, in two lines, in the owner's priority: recommended to you > reactions/ratings
// ("4 amigos: 3 gostaram") > progress in a series ("Rafa: T2E5", "Rafa terminou a série", "Rafa parou
// no T1E3") > only watched. `l2` carries what was left out (and the "gosto parecido"). `ultT/ultE` =
// last episode of the series (0 = unknown: never says "terminou a série"); `agora` = epoch s.
void amigostitulo_resumo(const AmigosTitulo *t, int ultT, int ultE, long long agora,
                         char *l1, size_t t1, char *l2, size_t t2);
// ONE LIST LINE (OK on the island): `st` = opinion and progress ("Gostou · Viu até T2E5"); `extra` =
// recommendation, reply and similar taste. "" = nothing.
void amigostitulo_frase_amigo(const AmigoTit *a, int ultT, int ultE, long long agora,
                              char *st, size_t tst, char *extra, size_t textra);
// Friend's first name (up to the first space), to fit in the sentences.
void amigostitulo_primeiro_nome(const char *nome, char *dst, size_t tam);
#endif
