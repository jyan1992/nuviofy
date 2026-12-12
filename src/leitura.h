// READING A NEWS PAGE: the main text and the cover image, taken from the outlet's HTML, for the
// news modal of the Agenda.
//
// Owner's request (29/09/2026): "when I click, open the modal with the full news item; if possible,
// put in the page's images". The Google News RSS only brings headline, link, outlet and date: its
// <description> is the headline itself again, wrapped in an <a>. The text only exists on the outlet's
// page.
//
// A SMALL EXTRACTOR, in the spirit of Readability, and not an HTML parser:
//   1. Open Graph / Twitter <meta> first (og:title, og:description, og:image, og:site_name): this is
//      what EVERY outlet publishes for social network sharing, and it is the most stable data on the page;
//   2. the <p> of the LARGEST <article> (the one with the most text in <p>), or of the whole <body>
//      when there is no <article>;
//   3. the "articleBody" of the JSON-LD when the HTML does not give two paragraphs: portals that build
//      the text with JavaScript (G1, for example) leave the whole body there, for Google.
// What is left out: <script>, <style>, <nav>, <header>, <footer>, <aside>, <form>, <figure>, and every
// block whose class/id says "related", "share", "newsletter", "comment", "advert"... (the list is in
// leitura.c). A short paragraph (< 60 bytes: credit, "Advertisement", a loose caption) does not get in.
//
// CAPS, because the input comes from outside: the page arrives cut at 512 KB by whoever downloads it
// (noticia.c), at most LEI_PAR_MAX paragraphs of up to ~900 bytes, and the total text stops at ~4 KB.
// That is what fits in a TV modal without a long scroll.
//
// PURE FUNCTIONS (no network, no GL): tests/leitura.c runs with real pages saved in
// tests/fixtures/noticia-*.html. The SAME rule runs in the Samsung worker
// (servidor/recomendacoes/src/noticia.js): whoever changes one changes the other.
#ifndef NV_LEITURA_H
#define NV_LEITURA_H
#include <stddef.h>

#define LEI_PAR_MAX 6
#define LEI_PAR_TAM 900

typedef struct {
  char titulo[320];
  char resumo[640];       // og:description / description
  char imagem[700];       // og:image, ja absoluta
  char site[120];         // og:site_name
  int  n;                 // paragrafos
  char par[LEI_PAR_MAX][LEI_PAR_TAM];
} Leitura;

// Extracts from `html` (NUL-terminated). `base` is the page's URL, to make og:image absolute; ""
// leaves the url as it came. Returns 1 when SOMETHING useful came out (title, summary or paragraph),
// 0 when the page had nothing.
int leitura_extrair(const char *html, const char *base, Leitura *saida);

// A JSON string starting at the opening quote `p` (escapes \n \" \uXXXX, including surrogate pairs),
// in UTF-8. Returns the pointer after the closing quote, NULL if it did not close. Serves the JSON-LD
// here and the worker's response in noticia.c.
const char *leitura_json_string(const char *p, const char *fim, char *dst, size_t tam);

// Decodifica entidades HTML (&amp; &#8217; &aacute; ...) NO LUGAR, em UTF-8.
void leitura_entidades(char *s);

// --- Google News -----------------------------------------------------------
//
// The RSS <link> is news.google.com/rss/articles/<id>. Until 2024 the <id> was the outlet's URL in
// base64 (protobuf: 08 13 22 <len> <url>); today it is an opaque token ("AU_yqL...") and the only way
// to reach the URL is through the site itself: the article page carries a signature (data-n-a-sg) and
// a timestamp (data-n-a-ts), and the POST to /_/DotsSplashUi/data/batchexecute with both returns
// "garturlres" with the URL. MEASURED on 29/09/2026 with curl: the page is ~570 KB (the signature is
// near the END), the POST answers in ~200 ms.
int  leitura_gn_link(const char *url);                     // 1 = link do Google News
int  leitura_gn_id(const char *url, char *dst, size_t tam);
// Old format (base64 with the URL inside). 1 when it found a URL.
int  leitura_gn_antigo(const char *id, char *dst, size_t tam);
int  leitura_gn_assinatura(const char *html, char *sg, size_t tamSg,
                           char *ts, size_t tamTs);
// Body of the POST as x-www-form-urlencoded (f.req=...). 0 if it did not fit.
int  leitura_gn_corpo(const char *id, const char *ts, const char *sg,
                      char *dst, size_t tam);
// URL from inside the batchexecute response. 1 when found.
int  leitura_gn_resposta(const char *resp, char *dst, size_t tam);

// Aggregator link that CARRIES the outlet's URL in a parameter: the Bing News apiclick.aspx (the
// worker's fallback RSS, see servidor/recomendacoes/src/index.js) brings `&url=https%3a%2f%2f...`.
// 1 when it extracted an http(s) URL.
int  leitura_link_direto(const char *url, char *dst, size_t tam);

// The URL that goes in the "Open on phone" QR: no query and no fragment (the tracking that outlets
// attach, utm_*, oc=5, is what pushes the URL past the 134 bytes that qr.h accepts). 0 when it does
// not fit even like that.
int  leitura_url_qr(const char *url, char *dst, size_t tam);
// Only the host, without "www.", for the line "Read on g1.globo.com".
void leitura_host(const char *url, char *dst, size_t tam);

#endif
