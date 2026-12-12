#ifndef NV_FICHAMETA_H
#define NV_FICHAMETA_H
// Meta cards (title, synopsis, duration, rating, videos[]) kept between
// runs, so the first lap of discovery already has the text with no network.
// 64 file slots, keyed by hash: the size on disk is limited by construction
// (64 x up to 256 KB). A network failure never gets in here.
// Returns a new body (free) or NULL if there is none, and another key, or it won.
char *fichameta_ler(const char *chave, long ttlSeg);
void  fichameta_gravar(const char *chave, const char *corpo);
#endif
