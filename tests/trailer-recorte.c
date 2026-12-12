// Crop of the trailer source on the video plane (trailer_recorte, trailer.h). The plane
// stretches the source to the destination; without "cover" the 1920x528 banner of the
// Padrao layout squashed the trailer by half (C9 log, 01/10/2026: "fonte 244,138 1432x804
// -> destino 0,0 1920x528").
#include "trailer.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static float asp(int w, int h) { return (float)w / (float)h; }

int main(void) {
  int sx, sy, sw, sh;
  // 16:9 destination (full screen, Dinamica, full Moderna): the usual one.
  trailer_recorte(1920, 1080, 1.0f, 1920, 1080, &sx, &sy, &sw, &sh);
  assert(sx == 0 && sy == 0 && sw == 1920 && sh == 1080);
  trailer_recorte(1920, 1080, 1.34f, 1920, 1080, &sx, &sy, &sw, &sh);
  assert(sw == 1432 && sh == 804 && sx == 244 && sy == 138);   // o numero do log
  // Apple matted em destino 16:9: so as laterais.
  trailer_recorte(1920, 804, 1.34f, 1920, 1080, &sx, &sy, &sw, &sh);
  assert(sh == 804 && sw == 1428 && sy == 0);

  // THE PADRAO BANNER, 1920x528: the source takes its proportion.
  trailer_recorte(1920, 1080, 1.34f, 1920, 528, &sx, &sy, &sw, &sh);
  // The width goes back to the whole frame: 528 of height already fits inside the image (the
  // IMDb bar takes ~138 px at the top and at the bottom).
  assert(sw == 1920 && sx == 0 && sh == 528 && sy == 276);
  assert(fabsf(asp(sw, sh) - 1920.0f / 528.0f) < 0.02f);
  printf("padrao zoom: fonte %d,%d %dx%d -> 1920x528\n", sx, sy, sw, sh);
  // "Original" on the banner: no zoom, but also no squashing.
  trailer_recorte(1920, 1080, 1.0f, 1920, 528, &sx, &sy, &sw, &sh);
  assert(sw == 1920 && fabsf(asp(sw, sh) - 1920.0f / 528.0f) < 0.02f);
  // Moderna in a strip, 1421x670: widens to 1920 and crops the height, which still fits within
  // the 804 without a bar.
  trailer_recorte(1920, 1080, 1.34f, 1421, 670, &sx, &sy, &sw, &sh);
  assert(fabsf(asp(sw, sh) - 1421.0f / 670.0f) < 0.02f && sh <= 804);
  // Apple matted on the banner: the whole frame at full width.
  trailer_recorte(1920, 804, 1.34f, 1920, 528, &sx, &sy, &sw, &sh);
  assert(sw == 1920 && sh == 528 && sy == 138);
  // All even and inside the frame.
  assert(!(sx & 1) && !(sy & 1) && !(sw & 1) && !(sh & 1));
  assert(sx >= 0 && sy >= 0 && sx + sw <= 1920 && sy + sh <= 1080);
  // Destination narrower than the source (portrait): cuts the sides.
  trailer_recorte(1920, 1080, 1.0f, 600, 900, &sx, &sy, &sw, &sh);
  assert(sh == 1080 && fabsf(asp(sw, sh) - 600.0f / 900.0f) < 0.02f && sx > 0);
  // Destino vazio nao divide por zero e devolve o zoom puro.
  trailer_recorte(1920, 1080, 1.0f, 0, 0, &sx, &sy, &sw, &sh);
  assert(sw == 1920 && sh == 1080);
  printf("trailer-recorte: ok\n");
  return 0;
}
