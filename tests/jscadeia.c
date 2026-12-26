// js_cadeia: JSON array element with \uXXXX. The measured case: a channel addon
// in Python (json.dumps, default ensure_ascii) sends "genre":["Not\u00edcias"],
// and the guide read "Notu00edcias": the slash was eaten, the raw escape.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/js.h"

static const char *meta =
  "{\"id\":\"c1\",\"name\":\"Canal \\u00c1gua\",\"description\":\"Jornalismo 24h \\ud83d\\udcfa\","
  "\"genre\":[\"Not\\u00edcias\",\"Outro\"],\"genres\":[\"\\u65b0\\u95fb\"]}";

int main(void) {
  char b[64];
  const char *g;

  g = js_array(meta, NULL, "genre");
  assert(g && js_cadeia(g, b, sizeof b));
  assert(!strcmp(b, "Not\xc3\xad" "cias"));

  g = js_array(meta, NULL, "genres");          // 3 bytes por letra
  assert(g && js_cadeia(g, b, sizeof b));
  assert(!strcmp(b, "\xe6\x96\xb0\xe9\x97\xbb"));

  // name and description already came through js_texto; the same decoder now
  assert(js_texto(meta, NULL, "name", b, sizeof b));
  assert(!strcmp(b, "Canal \xc3\x81gua"));
  assert(js_texto(meta, NULL, "description", b, sizeof b));
  assert(!strcmp(b, "Jornalismo 24h \xf0\x9f\x93\xba"));   // par de substitutos

  // escapes comuns e invalidos
  assert(js_cadeia("\"a\\\"b\\\\c\\/d\"", b, sizeof b) && !strcmp(b, "a\"b\\c/d"));
  assert(js_cadeia("\"x\\uZZ\"", b, sizeof b) && !strcmp(b, "x ZZ"));

  // a cut in the middle of a 2-byte character moves the boundary back
  assert(js_cadeia("\"abc\xc3\xad\"", b, 5) && !strcmp(b, "abc"));

  // nao e string
  b[0] = 'q';
  assert(!js_cadeia("123", b, sizeof b));
  assert(!js_cadeia(NULL, b, sizeof b));
  // Casa (2026-12-19): js_cadeia_curta, the bounded variant used for genres ("Variet\u00e0" from an Italian addon)
  g = js_array("{\"genres\":[\"Variet\\u00e0\",\"Talk\"]}", NULL, "genres");
  assert(g && js_cadeia_curta(g, b, sizeof b) && !strcmp(b, "Variet\xc3\xa0"));
  assert(js_cadeia_curta("\"Variet\\\\u00e0\"", b, sizeof b) && !strcmp(b, "Variet\xc3\xa0"));
  assert(!js_cadeia_curta("123", b, sizeof b) && b[0] == 0);
  puts("jscadeia: ok");
  return 0;
}
