// VOCE VIU N DE M of the filmography. Pure: whoever calls it says, per credit, what the
// sources (Nuvio, Trakt, Simkl) have already concluded in cat_visto; here it only dedupes
// the same title that arrived through different ids (tt, tmdb, episode id).
#ifndef NV_VISTOCONT_H
#define NV_VISTOCONT_H

typedef struct {
  const char *imdb;   // "tt123", "tt123:1:2" ou vazio
  long        tmdb;   // 0 = desconhecido
  const char *tipo;   // "movie" | "series"
  int         visto;  // 1 = alguma fonte diz visto
} VcEntrada;

// Returns M (distinct titles) and *vistos = N. Same title = same base imdb
// OR same (tmdb, type); an entry without identity counts on its own.
int vistocont_contar(const VcEntrada *e, int n, int *vistos);
// 0..100, arredondado para baixo; total 0 devolve 0.
int vistocont_pct(int vistos, int total);

#endif
