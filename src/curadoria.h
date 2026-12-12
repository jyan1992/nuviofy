#ifndef NV_CURADORIA_H
#define NV_CURADORIA_H

// THE HERO ROW CURATION (#205). The "Herói" row of the Home is a single card the size
// of the row; this module is its third source: a film recommendation that Nuvio
// Legacy sends, read from a static JSON.
//
// WHY A FILE AND NOT THE RECOMMENDATIONS SERVER: /v1/rec of the servidor/recomendacoes
// is the recommendation BETWEEN FRIENDS: it comes from a person in the contact circle,
// with a session. The curation is the OWNER sending a film to everyone, and that has
// no route yet. While it does not exist, the TV reads a JSON from a URL chosen in
// Ajustes ("Endereço da curadoria", curadoria.txt): the TV never pushes anything
// there, it only reads. Without a URL or without an answer, the row falls back to its
// first title and, if empty, to the catalogue draw (the whole rule is in curadoria_escolher).
//
// THE FORMAT is that of the /v1/rec item, with the keys the server already sends:
//   {"imdb":"tt1375663","tipo":"movie","titulo":"Interstellar",
//    "poster":"…","ano":"2014","texto":"Por que assistir…"}
// An array with several entries also works: the first one counts. The "texto" field is
// what the card draws on its two lines.
//
// DISCIPLINE the same as the owner's channel (avisos.c): network on its own thread,
// state behind a mutex, the drawing loop only reads.

// The index in the catalogue of the card's title, in the order the Herói row uses:
// `curadoria` (>= 0) when the downloaded curation is in the catalogue; otherwise the
// FIRST item of the row (`itens`/`n`); otherwise a stable draw from the whole
// catalogue; -1 when there is nothing. `semente` keeps the session's draw: 0 draws and
// stores it (index + 1), and the stored value is returned on the following calls:
// rebuilding the home must not change the card by itself.
int curadoria_escolher(const int *itens, int n, int catN, int curadoria,
                       unsigned *semente);

// One read answer (the network thread's and the test's). 1 if it counted.
// Single object or array; without imdb it clears the state (the row falls back to its
// own source, and the badge does not claim "Curadoria" for a title that did not come from there).
int  curadoria_receber(const char *corpo);
int  curadoria_ativa(void);          // 1 with a valid imdb in hand
const char *curadoria_imdb(void);   // "" sem curadoria
const char *curadoria_texto(void);  // the two lines of the card ("" without)

// Counter that goes up at each change of state: the home compares it to rebuild the
// row when the recommendation arrives after the catalogue.
unsigned curadoria_revisao(void);

// The address chosen in Ajustes (curadoria.txt in the data folder, per device). "" = off.
const char *curadoria_url(void);
int  curadoria_definir_url(const char *url);

// One step per frame of the home: starts the read if there is an address, and redoes
// it every NV_CURADORIA_MIN minutes. Without an address, nothing happens.
void curadoria_passo(void);
#endif
