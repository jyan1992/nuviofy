// THE SEASONS CHART on a series page (owner, 06/10/2026: "um grafico bonitinho de
// barra para saber quanto de cada temporada voce ja viu, e que amigos estao na sua
// frente": a nice little bar chart to see how much of each season you have already
// watched, and which friends are ahead of you).
//
// One column per season, filled in proportion to what you watched of the episodes
// that HAVE ALREADY AIRED; what is still to premiere shows dashed at the top of the
// column. A complete season stays in the highlight colour. Friends do NOT go into
// the bars (owner: "menos poluido", less cluttered): a separate card beside it says
// "Ana e mais 2 estão na sua frente" and lists up to three (face, name,
// ahead/behind, T3E2).
//
// NOTHING IS REQUESTED FROM HERE. Everything is already in memory when the page opens:
//   - the episodes and the seasons: the meta's list (catalogo.h);
//   - what you watched: the vistoep map (Trakt/Nuvio account), tri-state;
//   - what has not aired yet: the TMDB schedule (extras_agenda_*), the same rule as
//     epNaoExibido in detail.c;
//   - the friends: amigostitulo.h, which only has what each one published within
//     its reach.
// The sum is redone only when one of these sources changes revision.
//
// NO SPOILERS: no episode name appears here, only the position (T3E2).
//
// detail.c owns the when and the where (its own row between the episodes and the
// "Notas"); this module only builds the numbers and draws the block.
#ifndef NV_TEMPORADAS_GRAFICO_H
#define NV_TEMPORADAS_GRAFICO_H
#include "amigostitulo.h"
#include <SDL2/SDL.h>

#define TG_TEMP_MAX 64

// One episode of the meta's list. `visto`: -1 not known, 0 no, 1 yes.
typedef struct { short temporada, episodio; signed char visto; } TgEp;

typedef struct {
  int numero;      // numero da temporada (0 = especiais)
  int total;       // episodios na lista
  int exibidos;    // of these, the ones that have already aired
  int vistos;      // vistos ENTRE os exibidos
  int completa;    // vistos == exibidos > 0
  int ultVisto;    // o maior episodio visto nesta temporada (0 = nenhum)
} TgTemp;

typedef struct {
  char id[96], nome[64], avatar[256];
  int temporada, episodio;
  int reacao, nota, agora;
  int frente;      // 1 = adiante de voce
  int col;         // indice em TgDados.t (-1 = temporada fora do grafico)
} TgAmigo;

typedef struct {
  char imdb[24];
  int n;                     // temporadas no grafico
  TgTemp t[TG_TEMP_MAX];
  int sabe;                  // ha mapa do vistoep desta serie
  int vistos, exibidos, total, completas;
  int meuT, meuE;            // the episode watched furthest ahead (0 = none)
  int nAmg, nFrente, nAtras; // amigos com posicao conhecida
  int totalAmg;              // friends on the title (can go past AMT_MAX)
  TgAmigo amg[AMT_MAX];      // those ahead first, each group from the most advanced to the least
} TgDados;

// PURE (no GL, no catalogue): what the tests use. (agT, agE) is the next episode to
// air (0 = not known: everything counts as shown). Specials (season 0) only come in
// with `especiais`. `amg` may be NULL. Returns d->n.
int  tgraf_montar(TgDados *d, const TgEp *eps, int n, int sabe, int agT, int agE,
                  int especiais, const AmigosTitulo *amg);

// Does the block exist? It needs a season and something to say: you have watched at
// least one episode, or there is a friend with a known position.
int  tgraf_existe(const TgDados *d);

// The series data `idxCatalogo` open on the page, redone only when the catalogue,
// the vistoep, the friends or the schedule change. Never NULL.
const TgDados *tgraf_dados(int idxCatalogo);

// Index of the column of season `numero` (-1 = not in the chart).
int  tgraf_coluna(const TgDados *d, int numero);

// Phrase of the friends card: "Ana e mais 2 estão na sua frente". "" with no friends.
void tgraf_frase_amigos(const TgDados *d, char *dst, size_t tam);

float tgraf_altura(void);
float tgraf_altura_dados(const TgDados *d);
// Draws the block at (x, y), width `w`. `foco` = focused column (-1 = the row does not
// have the focus); `selNumero` = season chosen on the page.
void tgraf_desenhar(const TgDados *d, float x, float y, float w, int foco,
                    int selNumero, float a, Uint32 agora);
// New page: the growing animation plays again next time.
void tgraf_reiniciar(void);
#endif
