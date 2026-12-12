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
  puts("logrede: ok");
  return 0;
}
