// HOW MANY TIMES TIZEN DOWNLOADS A GIF (tests/texgif-tizen.sh).
//
// WHY THIS TEST EXISTS. On Tizen, GIF only goes to a file (gif.c reads by path). The
// network thread downloaded the body into memory, found it was a GIF, threw the bytes away
// and called garantirLocal, which downloaded everything again when the file did not exist,
// and when it did, the in-memory download had already been lost. In the D1 records of
// rawldon's TV, a 1 MB GIF avatar left the network 2 to 4 times per session
// (`image_requests=2 net_ms=3169` on the first request of the 2565). Here the
// XMLHttpRequest is fake and counts the requests (tests/texgif-shim.js); what gets measured
// is baixarParaItem, the same one the network thread calls.
//
// EXPECTED RESULT after the fix:
//   gif_primeiro=1 gif_de_novo=0 gif_depois_de_reabrir=0 jpg=1 jpg_em_arquivo=0
// Before (v1.4.5): gif_primeiro=2 gif_de_novo=1 gif_depois_de_reabrir=1.
#include "../src/tex_cache.c"
#include <assert.h>

EM_JS(int, xhr_n, (), { return globalThis.nvXhrN | 0; });

#define URL_GIF "https://media4.giphy.com/media/teste/giphy.gif"
#define URL_JPG "https://image.tmdb.org/t/p/w342/teste.jpg"

static int pedir(const char *url) {
  char dst[600];
  int foiRede = 0, antes = xhr_n(), r;
  TexFetchTrace tr = {0, 0, 0, 0, 0};
  memset(&itens[0], 0, sizeof itens[0]);
  snprintf(itens[0].caminho, sizeof itens[0].caminho, "%s", url);
  itens[0].estado = PENDENTE;
  itens[0].limite = 352;
  r = baixarParaItem(0, url, dst, sizeof dst, &foiRede, &tr);
  assert(r == 1);
  soltarBruto(&itens[0]);
  return xhr_n() - antes;
}

int main(void) {
  int g1, g2, g3, j1, jArq = 0;
  mtx = SDL_CreateMutex();
  tex_cache_dir("/cache");
  g1 = pedir(URL_GIF);
  g2 = pedir(URL_GIF);
#ifdef NV_TESTE_REABRIR
  // "Reopen the app": the in-memory record disappears and the folder scan, the same one as at
  // startup, rebuilds it. The file stays in /cache (IDBFS on the TV).
  nArqDisco = 0;
  tex_cache_dir("/cache");
#endif
  g3 = pedir(URL_GIF);
  j1 = pedir(URL_JPG);
  { char arq[600]; struct stat st;
    nomeDeCache(URL_JPG, arq, sizeof arq);
    jArq = stat(arq, &st) == 0; }
  printf("RESULTADO gif_primeiro=%d gif_de_novo=%d gif_depois_de_reabrir=%d jpg=%d jpg_em_arquivo=%d\n",
         g1, g2, g3, j1, jArq);
  fflush(stdout);
  return 0;
}
