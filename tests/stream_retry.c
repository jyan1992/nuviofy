// Regression of the automatic fallback: a source that stalled cannot be chosen again while
// there are still better candidates in the same list.
#include "streams.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void fonte(Stream *s, const char *url, int altura, int mp4) {
  memset(s, 0, sizeof *s);
  snprintf(s->url, sizeof s->url, "%s", url);
  snprintf(s->rotulo, sizeof s->rotulo, "Fonte %d", altura);
  s->altura = altura;
  s->mp4 = mp4;
}

int main(void) {
  Stream lista[3];
  fonte(&lista[0], "https://fonte.invalid/4k.mp4", 2160, 1);
  fonte(&lista[1], "https://fonte.invalid/1080.mp4", 1080, 1);
  fonte(&lista[2], "https://fonte.invalid/720.mp4", 720, 1);
  stream_definir_lista(lista, 3);
  assert(stream_automatico() == 0);
  assert(stream_automatico_excluir(0) == 1);
  assert(stream_automatico() == 1);
  assert(stream_automatico_excluir(1) == 1);
  assert(stream_automatico() == 2);
  assert(stream_automatico_excluir(2) == 1);
  assert(stream_automatico() == -1);
  stream_definir_lista(lista, 3);
  assert(stream_automatico() == 0);
  puts("stream_retry: fonte falha e a proxima candidata assume");

  // OUT OF CACHE ON DEBRID (the "⏳" of AIOStreams, record 1163): the automatic prefers the
  // cached one, even of lower resolution, and the out-of-cache one stays in the queue as the
  // last option.
  fonte(&lista[0], "https://aio.invalid/p/4k", 2160, 1);
  lista[0].foraCache = 1;
  fonte(&lista[1], "https://aio.invalid/p/1080", 1080, 1);
  fonte(&lista[2], "https://aio.invalid/p/720", 720, 1);
  lista[2].foraCache = 1;
  stream_definir_lista(lista, 3);
  assert(stream_automatico() == 1);
  assert(stream_automatico_excluir(1) == 1);
  // #402: out of cache is never an automatic choice (opening it only sends a download to the
  // debrid and does nothing). It stays on the sheet for manual choice.
  assert(stream_automatico() < 0);
  puts("stream_retry: automatico prefere a cacheada; fora de cache nunca e automatica");

  // MANUAL CHOICE (stream_resolver_escolhida) without network: a row with a url returns the
  // url at once; a list swapped in the middle returns -1 and records nothing.
  { char url[4096], serv[32]; int pct = 0;
    unsigned g = stream_lista_geracao();
    assert(stream_resolver_escolhida(1, g, url, sizeof url, serv, sizeof serv, &pct) == 1);
    assert(!strcmp(url, "https://aio.invalid/p/1080"));
    stream_definir_lista(lista, 3);
    assert(stream_resolver_escolhida(1, g, url, sizeof url, serv, sizeof serv, &pct) == -1);
    assert(!url[0]);
    assert(stream_resolver_escolhida(7, stream_lista_geracao(), url, sizeof url,
                                     serv, sizeof serv, &pct) == -1);
  }
  puts("stream_retry: escolha manual com url pronta nao vai ao debrid; lista trocada nao grava");

  // SIBLINGS (logs 10384/10414 of the .tpk 1.6.0): three "4KHDHub 4K" links from the same
  // addon and one from another. The first one failed: the siblings go together, and the next
  // attempt goes to the other addon, not to a link that fails the same way.
  { Stream l[4];
    fonte(&l[0], "https://a.invalid/1", 2160, 1);
    fonte(&l[1], "https://b.invalid/2", 2160, 1);
    fonte(&l[2], "https://c.invalid/3", 2160, 1);
    fonte(&l[3], "https://d.invalid/4", 1080, 1);
    for (int i = 0; i < 3; i++) {
      snprintf(l[i].rotulo, sizeof l[i].rotulo, "4KHDHub 4K");
      snprintf(l[i].provedor, sizeof l[i].provedor, "Nuvio Streams");
    }
    snprintf(l[3].provedor, sizeof l[3].provedor, "Outro");
    stream_definir_lista(l, 4);
    assert(stream_automatico_excluir(0) == 1);
    assert(stream_automatico_excluir_irmas(0) == 2);
    assert(stream_automatico() == 3);
    // Addon only, all with the same name: the siblings STAY, one at a time.
    snprintf(l[3].provedor, sizeof l[3].provedor, "Nuvio Streams");
    snprintf(l[3].rotulo, sizeof l[3].rotulo, "4KHDHub 4K");
    stream_definir_lista(l, 4);
    assert(stream_automatico_excluir(0) == 1);
    assert(stream_automatico_excluir_irmas(0) == 0);
    assert(stream_automatico() >= 1);
  }
  puts("stream_retry: player nao conectou num link, as irmas do mesmo addon saem junto");
  return 0;
}
