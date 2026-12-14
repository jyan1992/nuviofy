// Casa (2026-12-14): pure part of the WeTrakr link (wetrakr.c): scrobble body, PKCE challenge,
// the pasted code and the authorization address.
#include "../src/wetrakr.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// admin.c keeps the parental PIN on disk; only its SHA-256 is wanted here.
int dados_gravar(const char *n, const char *c) { (void)n; (void)c; return 0; }
char *dados_ler(const char *n) { (void)n; return NULL; }
int dados_apagar(const char *n) { (void)n; return 0; }

int main(void) {
  char b[300], u[700];
  assert(wetrakr_corpo(b, sizeof b, "tt0111161", 42.5));
  assert(!strcmp(b, "{\"progress\":42.50,\"movie\":{\"ids\":{\"imdb\":\"tt0111161\"}}}"));
  assert(wetrakr_corpo(b, sizeof b, "tt17491088:1:6", 81));
  assert(!strcmp(b, "{\"progress\":81.00,\"show\":{\"ids\":{\"imdb\":\"tt17491088\"}},\"episode\":{\"season\":1,\"number\":6}}"));
  assert(wetrakr_corpo(b, sizeof b, "tt1:0:3", 150));   // specials are season 0; progress is clamped
  assert(strstr(b, "\"season\":0,\"number\":3") && strstr(b, "\"progress\":100.00"));
  assert(wetrakr_corpo(b, sizeof b, "tt1", 0) && strstr(b, "\"progress\":0.01"));   // zero is ignored by WeTrakr
  assert(wetrakr_corpo(b, sizeof b, "tt1", -5) && strstr(b, "\"progress\":0.01"));
  assert(!wetrakr_corpo(b, sizeof b, "tmdb:123", 10));
  assert(!wetrakr_corpo(b, sizeof b, "tt123:1", 10));
  assert(!wetrakr_corpo(b, sizeof b, "tt123:1:0", 10));
  assert(!wetrakr_corpo(b, sizeof b, "tt\"x", 10));
  assert(!wetrakr_corpo(b, sizeof b, NULL, 10));

  // RFC 7636, appendix B.
  assert(wetrakr_desafio("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk", b, sizeof b));
  assert(!strcmp(b, "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));
  assert(!wetrakr_desafio("", b, sizeof b));
  assert(!wetrakr_desafio("abc", b, 43));   // 43 characters and the NUL do not fit

  assert(wetrakr_codigo_limpar("  ab-C_1.2~ \r\n", b, sizeof b) && !strcmp(b, "ab-C_1.2~"));
  assert(wetrakr_codigo_limpar("a b\tc", b, sizeof b) && !strcmp(b, "abc"));
  assert(wetrakr_codigo_limpar("a+b/c=", b, sizeof b) && !strcmp(b, "a+b/c="));
  assert(!wetrakr_codigo_limpar("   ", b, sizeof b));
  assert(!wetrakr_codigo_limpar("ab\"cd", b, sizeof b) && !b[0]);   // would break out of the JSON body
  assert(!wetrakr_codigo_limpar("ab\\cd", b, sizeof b));
  assert(!wetrakr_codigo_limpar("ab{cd", b, sizeof b));
  assert(!wetrakr_codigo_limpar("c\xc3\xb3" "digo", b, sizeof b));
  assert(!wetrakr_codigo_limpar("abcdef", b, 6) && !b[0]);          // no silent cut
  assert(wetrakr_codigo_limpar("abcde", b, 6));
  assert(!wetrakr_codigo_limpar(NULL, b, sizeof b));

  assert(wetrakr_url_montar(u, sizeof u, "0123abcd", "CHAL", "STATE"));
  assert(!strcmp(u, "https://api.wetrakr.com/oauth/authorize?client_id=0123abcd"
                    "&redirect_uri=urn%3Aietf%3Awg%3Aoauth%3A2.0%3Aoob"
                    "&code_challenge=CHAL&code_challenge_method=S256&state=STATE"));
  assert(!wetrakr_url_montar(u, 40, "0123abcd", "CHAL", "STATE") && !u[0]);
  assert(!wetrakr_url_montar(u, sizeof u, "", "CHAL", "STATE"));
  puts("wetrakr: ok");
  return 0;
}
