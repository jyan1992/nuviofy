// THE TEXT OF A NEWS ITEM, for the Agenda's news modal.
//
// noticias.h gives the LIST (headline, outlet, date, Google News link); this
// module goes from the link to the outlet's page and takes the text and the cover from it
// (leitura.h). One thread, one news item at a time, and the queue only keeps what was asked for
// and has not yet gone out: the open modal is the focused line in the headlines panel.
//
// THE PATH, outside Samsung:
//   1. Google News link -> outlet URL (leitura.h: old base64 format, or the article
//      page + POST batchexecute);
//   2. the outlet's page, cut at 512 KB, 10 s deadline;
//   3. the extractor, with the final URL as the base for the image.
// ON SAMSUNG (WASM) the browser blocks the three requests by CORS, the same reason as
// /v1/noticias. There ONE request goes to the worker, /v1/noticia?u=<link>, which does the
// same path on the server side with the same rules and returns JSON; the image comes back
// already pointing to /v1/noticia/img, which passes through only image/*.
//
// FAILURE IS NOT A SCREEN ERROR: without a resolved URL, a blocked page (403/202 from
// anti-bot, measured on IMDb and MacMagazine on 29/09/2026) or HTML with no text,
// the state becomes NTC_FALHOU and the modal shows the headline, the outlet and the QR
// "Abrir no celular": what can be done honestly without the text.
#ifndef NV_NOTICIA_H
#define NV_NOTICIA_H
#include "leitura.h"

enum { NTC_NADA = 0, NTC_BUSCANDO, NTC_PRONTA, NTC_FALHOU };

typedef struct {
  int  estado;          // NTC_*
  char url[700];        // outlet URL; "" when it could not be resolved
  Leitura l;            // valid in NTC_PRONTA (in NTC_FALHOU it may have only metas)
} NoticiaTexto;

// Requests the text of `link` (the <link> of the RSS item). Repeating is free: what is
// in the queue or ready is not requested again. MAIN THREAD.
void noticia_pedir(const char *link);

// O estado atual de `link`. Em NTC_PRONTA/NTC_FALHOU devolve o registro (o
// ponteiro vale ate o proximo noticia_pedir); nos outros, NULL e *estado diz
// qual. FIO PRINCIPAL.
const NoticiaTexto *noticia_texto(const char *link, int *estado);

// TEST ONLY: swaps the network. `corpo` NULL = GET; otherwise, POST with that body.
typedef char *(*NtcBaixar)(const char *url, const char *corpo, int *status);
void noticia_rede_teste(NtcBaixar f);

#endif
