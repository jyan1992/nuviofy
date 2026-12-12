// LATEST NEWS OF A TITLE, for the Agenda context menu.
//
// Owner's request (21/09/2026): "let's get the latest news of each title".
// Source: the Google News search RSS, which asks for no key, accepts any origin and
// returns headline, outlet and date. HEADLINES ONLY: the TV does not open links, so
// the list is what is read, not an index to click.
//
//   https://news.google.com/rss/search?q="<titulo>"&hl=pt-BR&gl=BR&ceid=BR:pt-419
//
// The language follows the interface (ajustes_idioma_ingles). One network pass per
// title, on its own thread, with a cache in memory and on disk for 6 h
// (noticias-<imdb>.txt, dados_gravar_leve). The drawing loop only reads.
#ifndef NV_NOTICIAS_H
#define NV_NOTICIAS_H

#define NOT_MAX 12

typedef struct {
  char titulo[240];   // headline, already without " - Outlet" at the end
  char fonte[80];     // veiculo
  char data[16];      // "20 set" / "20 Sep", pronta para desenhar
  long chave;         // AAAAMMDD, to sort from newest to oldest
  // The item's <link> (news.google.com/rss/articles/...) and the instant of the
  // pubDate. They came with the news modal (29/09/2026): the link is what noticia.c
  // resolves to the outlet's page, and the instant gives the relative date ("3 h ago")
  // of the focused line. Empty/0 in the disk cache of the previous version.
  char link[400];
  long long quando;   // UTC epoch of the pubDate; 0 = not received
} Noticia;

// "3 h ago", "yesterday", "5 days ago"; after a week, the usual short date
// (Noticia.data). `agora` is the epoch of whoever draws (time(NULL)).
void noticias_quando(const Noticia *nt, long long agora, char *dst, int tam);

// Fires the search (once per imdb; repeating it is free). `serie` only changes the
// support word in the query ("serie"/"filme") to tell titles apart.
void noticias_pedir(const char *imdb, const char *titulo, const char *rede, int serie);
// 1 when the network has already answered (with or without headlines).
int  noticias_respondeu(const char *imdb);
int  noticias_n(const char *imdb);
const Noticia *noticias_item(const char *imdb, int i);

#endif
