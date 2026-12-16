// logrede_limpar (PR #640): the /log page of the home network never exposes
// credentials, addon/debrid URLs or titles. Each case below failed before
// the fix of the sanitizer.
#include "logrede.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void caso(const char *in, const char *esperado) {
  char b[512];
  snprintf(b, sizeof b, "%s", in);
  logrede_limpar(b);
  assert(!strcmp(b, esperado));
}

int main(void) {
  // userinfo (user:password@) disappears from the authority, the host stays.
  caso("falhou https://user:senha123@provedor.com/stream/abc.m3u8",
       "falhou https://provedor.com/…");
  // userinfo + query: host fica, resto vira "…".
  caso("get http://u:p@host.test:8080/get.php?user=u&pass=p&type=m3u",
       "get http://host.test:8080/…");
  // magnet: xt (hash), dn (titulo) e tr (rastreador) somem juntos.
  caso("magnet:?xt=urn:btih:abc123DEF456&dn=Meu.Filme.2024.1080p&tr=udp://tracker.test:1337/ann",
       "magnet:…");
  // a long token made only of letters (no digit at all): masked the same way.
  caso("key AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA fim", "key AAAA… fim");
  // hex longo (hash de rastreador): mascara.
  caso("info_hash=abcdef0123456789abcdef0123456789", "info…");
  // base64 longo com +/= : mascara.
  caso("tok dGVzdGV0ZXN0ZXRlc3RldGVzdGV0ZXN0ZXRlc3RlPQ== ok", "tok dGVz… ok");
  // a host with no path does not change; a URL with a path is still cut.
  caso("host http://exemplo.test respondeu", "host http://exemplo.test respondeu");
  caso("url https://exemplo.test/caminho/longo/com/segredo", "url https://exemplo.test/…");
  // texto normal passa intacto.
  caso("[fonte] tocando agora, 12.5 MB/s", "[fonte] tocando agora, 12.5 MB/s");
  // Casa (2026-12-15): the "Report a problem" filter keeps errors and useful prefixes, drops frame noise.
  assert(logrede_segnala_linha("[rede] GET falhou: timeout"));
  assert(logrede_segnala_linha("[xtream] login HTTP 401"));
  assert(logrede_segnala_linha("[trakt] sincronizado 12 itens"));
  assert(logrede_segnala_linha("algo qualquer status=503 no servidor"));
  assert(logrede_segnala_linha("Exception in thread main"));
  assert(!logrede_segnala_linha("FPS=59.9 pior=18.2ms janks=0 | pior-quadro: texto 1.0ms em 3 linhas"));
  assert(!logrede_segnala_linha("[tex] erro ao enviar textura 512x512"));
  assert(!logrede_segnala_linha("[mem] livre 512 MB"));
  assert(!logrede_segnala_linha("[home] fileira pronta"));
  assert(!logrede_segnala_linha("baixado 1404 bytes"));
  assert(!logrede_segnala_linha(""));
  puts("logrede: ok");
  return 0;
}
