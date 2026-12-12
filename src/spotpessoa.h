// TMDB PEOPLE FOR THE SPOTLIGHT (spotlight.c).
//
// The Spotlight only found a person in the CAST of the titles already loaded: whoever
// had never opened a film with the actor did not find them. This asks TMDB
// (/search/person, with the key and the language the app already uses, see
// desc_chave_tmdb and desc_tmdb_idioma) and returns name, profile photo and the
// titles the person is known for.
//
// DEBOUNCE: the request only goes out when the text stays still for SPP_ESPERA_MS.
// Typing "christian" on the on-screen keyboard is nine keys in a few seconds, and one
// trip per letter would be nine requests nobody reads. One request at a time; if the
// text changed while one was on the network, the newest goes out when it returns.
// The last answers stay in a short cache: deleting a letter and typing it again
// does not go back to the network.
//
// It does not block. pedir/atualizar/ler run on the drawing thread; the network is
// on a thread of its own.
#ifndef NV_SPOTPESSOA_H
#define NV_SPOTPESSOA_H

#define SPP_MAX       5
#define SPP_ESPERA_MS 350u
#define SPP_MIN_CP    3       // codepoints antes de perguntar

typedef struct {
  long tmdb;
  char nome[96];
  char foto[200];          // w185 from TMDB, or ""
  char conhecido[200];     // "Duna · Wolverine · O Grande Truque"
  long tituloTmdb;         // the first known title: it is through this one that the
  char tituloTipo[8];      // filmografia abre ("movie" / "tv")
} SpotPessoa;

// Reads the answer from /search/person. Pure (tests). Only those who have an id and
// a known title with an id get in (without it there is no page to open the filmography in).
int  spotpessoa_extrair(const char *json, SpotPessoa *out, int max);

// The field text changed (or not): `agora` in ms. Cheap, call it on every rebuild.
void spotpessoa_pedir(const char *termo, unsigned agora);
// Fires the request when the text has settled. Call it on every frame.
void spotpessoa_atualizar(unsigned agora);
// How many people there are for `termo`; -1 while there is no answer yet.
int  spotpessoa_n(const char *termo);
int  spotpessoa_item(const char *termo, int i, SpotPessoa *out);
// Muda quando chega resposta nova: o Spotlight remonta.
unsigned spotpessoa_geracao(void);

// Tests: replaces the download (receives the ready URL) and counts the requests
// that went out. With `baixar` set, an empty key becomes "TESTE".
void spotpessoa_teste(char *(*baixar)(const char *url));
int  spotpessoa_disparos(void);
#endif
