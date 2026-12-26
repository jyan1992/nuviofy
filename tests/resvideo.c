// Casa (17/12/2026): video resolution class from the real frame size (src/resvideo.h).
//   bash tests/resvideo.sh
#include "resvideo.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  assert(!strcmp(resvideo_rotulo(1920, 1080), "1080p"));
  assert(!strcmp(resvideo_rotulo(1920, 800), "1080p"));    // scope 1080p
  assert(!strcmp(resvideo_rotulo(3840, 1600), "4K"));      // scope 4K
  assert(!strcmp(resvideo_rotulo(3840, 2160), "4K"));
  assert(!strcmp(resvideo_rotulo(1280, 534), "720p"));     // scope 720p
  assert(!strcmp(resvideo_rotulo(1280, 720), "720p"));
  assert(!strcmp(resvideo_rotulo(720, 576), "SD"));
  assert(!strcmp(resvideo_rotulo(0, 0), ""));
  assert(!strcmp(resvideo_rotulo(0, 1080), "1080p"));      // width unknown: the height alone
  assert(resvideo_altura(1920, 800) == 1080 && resvideo_altura(720, 480) == 480);
  assert(resvideo_altura(0, 0) == 0 && resvideo_altura(4096, 1716) == 2160);
  printf("resvideo: ok\n");
  return 0;
}
