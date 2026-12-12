// #144: stylized letters from font formatters turn into the plain letter.
// Cases from the photo of I0-oX ("RᴇLᴇAꜱᴇ", "S₀₁ᴇ₀₈") and of the other common styles.
#include "../src/dobra.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Applies the fold to a UTF-8 text, as text.c does when the font lacks the
// glyph (here: always), and returns the result.
static const char *dobrar(const char *s) {
  static char out[256];
  const unsigned char *p = (const unsigned char *)s;
  int k = 0;
  while (*p) {
    unsigned long cp; int n;
    if (*p < 0x80) { cp = *p; n = 1; }
    else if ((*p & 0xE0) == 0xC0) { cp = (unsigned long)(*p & 0x1F) << 6 | (p[1] & 0x3F); n = 2; }
    else if ((*p & 0xF0) == 0xE0) { cp = (unsigned long)(*p & 0x0F) << 12 | (unsigned long)(p[1] & 0x3F) << 6 | (p[2] & 0x3F); n = 3; }
    else { cp = (unsigned long)(*p & 0x07) << 18 | (unsigned long)(p[1] & 0x3F) << 12 | (unsigned long)(p[2] & 0x3F) << 6 | (p[3] & 0x3F); n = 4; }
    { char c = nv_dobra_estilizada(cp);
      if (c) out[k++] = c;
      else { int i; for (i = 0; i < n; i++) out[k++] = (char)p[i]; } }
    p += n;
  }
  out[k] = 0;
  return out;
}

int main(void) {
  assert(nv_dobra_estilizada('A') == 0);        // plain ASCII is not handled by it
  assert(nv_dobra_estilizada(0x00E9) == 0);     // é is a real letter
  assert(nv_dobra_estilizada(0x2022) == 0);     // • nao e letra
  assert(!strcmp(dobrar("R\u1D07L\u1D07A\uA731\u1D07"), "RELEASE"));
  assert(!strcmp(dobrar("S\u2080\u2081\u1D07\u2080\u2088"), "S01E08"));
  assert(!strcmp(dobrar("\U0001D5D5\U0001D5F9\U0001D602\U0001D5E5\U0001D5EE\U0001D606"), "BluRay"));   // sans bold
  assert(!strcmp(dobrar("\u24B9\u24E4\u24D1"), "Dub"));
  assert(!strcmp(dobrar("\uFF28\uFF24\uFF32 \uFF14\uFF2B"), "HDR 4K"));
  assert(!strcmp(dobrar("\U0001D7EE\U0001D7ED\U0001D7F2\U0001D7ECp"), "2160p"));  // digitos sans bold
  assert(!strcmp(dobrar("\u029C\u1D07\u1D20\u1D04"), "HEVC"));
  assert(!strcmp(dobrar("\u1D34\u1D30 \u02B0\u1D48"), "HD hd"));          // sobrescrito
  assert(!strcmp(dobrar("\U0001F170\U0001F171"), "AB"));                  // quadradas
  assert(!strcmp(dobrar("Fundação 1080p"), "Fundação 1080p"));   // texto comum intacto
  puts("dobra: ok");
  return 0;
}
