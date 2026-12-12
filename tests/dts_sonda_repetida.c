/* webOS 3 (65SJ800V / OLED55B7P, 2.0.2 and 2.0.3): the app crashed when opening a video
 * on the 2nd/3rd/4th DTS adapter probe of the session, never on the 1st. Each probe did
 * dlopen + dlclose of libplayerAPIs; the dlclose unloaded along with it the libs that
 * already had threads running. Here: probe several times and stay alive. */
#define _DEFAULT_SOURCE
#include "dts/dts_pipeline.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
int main(int argc, char **argv) {
  if (argc < 2) return 2;
  setenv("NUVIO_DTS_ADAPTER_DIR", argv[1], 1);
  for (int i = 0; i < 4; i++) {
    if (!dts_pipeline_available(3)) { fprintf(stderr, "sonda %d recusada\n", i + 1); return 1; }
    usleep(50 * 1000);  /* the fake lib's thread runs between one probe and the next */
    dts_pipeline_available_esquecer();  /* sem a resposta guardada: carrega de novo */
  }
  usleep(200 * 1000);
  printf("OK: 4 sondas, processo vivo\n");
  return 0;
}
