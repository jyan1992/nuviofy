// Tolerant HTML + CSS selector, in C, the native side of the "cheerio" bridge for the
// Nuvio plugins (plugins.h).
//
// WHY NOT RUN THE REAL CHEERIO INSIDE QUICKJS. Measured on the Mac (tests/htmlq.sh prints the numbers): the packaged cheerio/slim is 155 KB of
// JS that every scraper run would have to compile, and its tree lives as
// JS objects, several times the size of the HTML. Here the HTML becomes a vector of nodes
// in a single block, and the scraper only sees numbers (node indices). It is the same design
// as the web app (the DOM stays on the host, the JS receives ids) and the official
// Android (Jsoup on the Kotlin side).
//
// IT IS NOT THE HTML5 ALGORITHM. It is the subset a real page needs: empty tags,
// raw text in script/style/textarea/title, implicit closing of
// p/li/dt/dd/tr/td/th/option and entities. What a scraper queries (measured on the
// 29 providers in the public repository tapframe/nuvio-providers) is tag, #id,
// .class, [attribute op value], combinators, :nth-child and :contains.
#ifndef NV_HTMLQ_H
#define NV_HTMLQ_H
#include <stddef.h>

typedef struct HqDoc HqDoc;

// Copies `html` (n bytes) and builds the tree. NULL only when out of memory.
HqDoc *hq_carregar(const char *html, size_t n);
// The same with a byte ceiling for the document (source + nodes + texts), checked
// BEFORE each allocation: NULL when it does not fit (or out of memory). 0 = 64 MiB.
HqDoc *hq_carregar_max(const char *html, size_t n, size_t max);
void   hq_soltar(HqDoc *d);
// Bytes taken up by the document (source + nodes + texts), for measuring.
size_t hq_memoria(const HqDoc *d);
int    hq_nos(const HqDoc *d);

// Elements that match `seletor`, in document order, inside `ctx`
// (descendants; -1 = whole document). malloc'd vector in *saida (NULL
// when 0). Returns the count, or -1 with an invalid selector, which the bridge
// treats as an empty list, the same as Android (Jsoup) and the web.
int hq_selecionar(const HqDoc *d, int ctx, const char *seletor, int **saida);
// 1 when the element `no` matches `seletor`; 0 no; -1 invalid selector.
int hq_casa(const HqDoc *d, int no, const char *seletor);

// Text of several elements as Jsoup does: each one's with the whitespace
// collapsed and trimmed, joined by a space. malloc.
char *hq_texto(const HqDoc *d, const int *nos, int n);
// Inner HTML (externo=0) or outer (1) of `no`, as it is in the source;
// no = -1 is the whole document. malloc.
char *hq_html(const HqDoc *d, int no, int externo);
// Attribute value (entities already decoded) or NULL when absent.
const char *hq_attr(const HqDoc *d, int no, const char *nome);
const char *hq_tag(const HqDoc *d, int no);
// ELEMENT relatives (text and comments are skipped); -1 when there are none.
int hq_pai(const HqDoc *d, int no);
int hq_prox(const HqDoc *d, int no);
int hq_ant(const HqDoc *d, int no);
// Filhos elemento, em ordem. malloc em *saida; devolve a quantidade.
int hq_filhos(const HqDoc *d, int no, int **saida);

#endif
