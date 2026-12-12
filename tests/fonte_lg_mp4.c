// LG, AUTO-PLAY: MP4 FIRST IN THE SAME RESOLUTION BAND (owner request,
// 2.0.3, C9). With auto-play on, HDR set to "Preferir" and Dolby Vision on, the
// automatic choice (and the "Melhor para esta TV") puts the MP4 ahead of MKV and
// others IN THE SAME band, even DV in MKV: MP4 DV > MP4 HDR > MP4 SDR > the
// rest by the usual rule. It never drops resolution for an MP4 (4K MKV
// beats 1080p MP4); the auto-play rules (fonteregra) and the cache/origin/cap
// penalties remain above. Outside the LG, or with any of the three
// options off, nothing changes.
// Built twice by the .sh: LG (host default) and -DNV_STREAMS_LG=0.
#include <assert.h>
#include "nvtmp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../src/streams.c"

static char dirAj[256];
// manual 1 = "Escolher a fonte ao reproduzir" (auto-play desligado);
// hdr 0 Preferir / 1 Indiferente / 2 Evitar; dv 1 = ligado.
static void cfg(int manual, int hdr, int dv) {
  char c[300]; FILE *f;
  snprintf(c, sizeof c, "%s/ajustes.txt", dirAj);
  f = fopen(c, "w"); assert(f);
  // "Dolby Vision em MKV" on, as on the owner's C9: it is what makes the MKV DV
  // win today (level 4).
  fprintf(f, "escolherFonteManual %d\nfontePrioridadeLocal 0\nfonteHdrLocal %d\ndolbyVision %d\ndvMkvLocal 0\n",
          manual ? 0 : 1, hdr, dv ? 0 : 1);
  fclose(f);
  ajustes_dir(dirAj);
  assert(ajustes_fonte_manual() == manual && ajustes_fonte_hdr() == hdr && ajustes_dolby_vision() == dv);
  assert(ajustes_dv_mkv());
}
static void fonte(Stream *s, const char *rot, int altura, int mp4, int dv, const char *selos) {
  memset(s, 0, sizeof *s);
  snprintf(s->provedor, sizeof s->provedor, "AIOStreams");
  snprintf(s->rotulo, sizeof s->rotulo, "%s", rot);
  snprintf(s->url, sizeof s->url, "https://h.invalid/v/%s.%s", rot, mp4 ? "mp4" : "mkv");
  s->altura = altura; s->mp4 = mp4; s->dolbyVision = dv; s->fileIdx = -1;
  s->badges = badges_detectar(selos);
}
static const char *vence(const Stream *l, int k) {
  int i;
  usleep(250000);   // the StreamFit photo in automatic is worth 200 ms
  stream_definir_alvo("tt6263850");
  stream_definir_lista(l, k);
  i = stream_automatico();
  assert(i >= 0);
  return stream_item(i)->rotulo;
}
static void espera(const char *quem, const char *obtido, const char *caso) {
  if (strcmp(quem, obtido)) {
    fprintf(stderr, "FALHOU (%s): venceu \"%s\", esperado \"%s\"\n", caso, obtido, quem);
    exit(1);
  }
  printf("fonte_lg_mp4: %s -> %s\n", caso, obtido);
}

int main(void) {
  Stream l[4];
  snprintf(dirAj, sizeof dirAj, "%s/nv-lgmp4-aj-%d", nvt_dir(), (int)getpid());
  { char m[300]; snprintf(m, sizeof m, "mkdir -p %s", dirAj); (void)!system(m); }
  stream_definir_tela(1, 1);   // HDR screen with Dolby Vision (C9)
  streamfit_limpar();
  cfg(0, 0, 1);

  // The case list: DV in MKV 2160p (wins today) and an MP4 HDR 2160p.
  fonte(&l[0], "MKV DV 2160p", 2160, 0, 1, "2160p DV HDR10 BluRay REMUX");
  fonte(&l[1], "MP4 HDR 2160p", 2160, 1, 0, "2160p HDR10 WEB-DL");
#if NV_STREAMS_LG
  espera("MP4 HDR 2160p", vence(l, 2), "LG, auto-play+HDR+DV: MKV DV 2160p x MP4 HDR 2160p");
  // Within the MP4s of the band: DV > HDR > SDR.
  fonte(&l[2], "MP4 SDR 2160p", 2160, 1, 0, "2160p WEB-DL");
  fonte(&l[3], "MP4 DV 2160p", 2160, 1, 1, "2160p DV WEB-DL");
  espera("MP4 DV 2160p", vence(l, 4), "LG: MP4 DV > MP4 HDR > MP4 SDR > MKV DV");
  espera("MP4 HDR 2160p", vence(l, 3), "LG: MP4 HDR > MP4 SDR");
  // Nunca desce de resolucao: 4K MKV ganha de 1080p MP4.
  fonte(&l[0], "MKV 2160p", 2160, 0, 0, "2160p HDR10 BluRay");
  fonte(&l[1], "MP4 1080p", 1080, 1, 0, "1080p HDR10 WEB-DL");
  espera("MKV 2160p", vence(l, 2), "LG: MKV 2160p x MP4 1080p");
  // The penalty comes first: an MP4 outside the cache does not go ahead of the MKV in cache.
  fonte(&l[0], "MKV DV 2160p", 2160, 0, 1, "2160p DV HDR10 BluRay REMUX");
  fonte(&l[1], "MP4 HDR 2160p", 2160, 1, 0, "2160p HDR10 WEB-DL");
  l[1].foraCache = 1;
  espera("MKV DV 2160p", vence(l, 2), "LG: MP4 fora do cache x MKV em cache");
  l[1].foraCache = 0;
  // Any of the three options off: the usual rule (MKV DV wins).
  cfg(1, 0, 1);
  espera("MKV DV 2160p", vence(l, 2), "LG, auto-play desligado");
  // Dolby Vision off: the MKV DV falls back to HDR10 and the MP4 HDR would already win
  // by the +300; the case that shows the rule off is MKV HDR x MP4 SDR (with the
  // rule on the MP4 SDR would go ahead).
  fonte(&l[0], "MKV HDR 2160p", 2160, 0, 0, "2160p HDR10 BluRay");
  fonte(&l[1], "MP4 SDR 2160p", 2160, 1, 0, "2160p WEB-DL");
  cfg(0, 0, 0);
  espera("MKV HDR 2160p", vence(l, 2), "LG, Dolby Vision desligado");
  cfg(1, 0, 1);
  espera("MKV HDR 2160p", vence(l, 2), "LG, auto-play desligado (MKV HDR x MP4 SDR)");
  cfg(0, 0, 1);
  espera("MP4 SDR 2160p", vence(l, 2), "LG, as tres ligadas (MKV HDR x MP4 SDR)");
  // HDR outside "Preferir". On "Indiferente" the MP4 of the band already wins by the
  // usual rule (+300 without the HDR counting), so the case that shows the rule OFF
  // is "Evitar": there the MKV SDR beats the MP4 HDR, with the rule on it would lose.
  fonte(&l[0], "MKV SDR 2160p", 2160, 0, 0, "2160p WEB-DL");
  fonte(&l[1], "MP4 HDR 2160p", 2160, 1, 0, "2160p HDR10 WEB-DL");
  cfg(0, 2, 1);
  espera("MKV SDR 2160p", vence(l, 2), "LG, HDR Evitar");
  // Profile 5 has no HDR10 base; prefer HDR10 in the same band on LG,
  // including when automatic MP4 promotion is disabled.
  cfg(1, 0, 1);
  fonte(&l[0], "MKV HDR10 2160p", 2160, 0, 0, "2160p HDR10 BluRay");
  fonte(&l[1], "MP4 DV Profile 5 2160p", 2160, 1, 1, "2160p DV WEB-DL");
  espera("MKV HDR10 2160p", vence(l, 2), "LG, sem MP4 primeiro: MP4 DV perfil 5 x MKV HDR10");
  fonte(&l[1], "MKV DV Profile 5 2160p", 2160, 0, 1, "2160p DV WEB-DL");
  espera("MKV HDR10 2160p", vence(l, 2), "LG: MKV DV perfil 5 x MKV HDR10");
  fonte(&l[1], "MP4 DV Profile 5 2160p", 2160, 1, 1, "2160p DV WEB-DL");
  cfg(1, 0, 0);
  espera("MKV HDR10 2160p", vence(l, 2), "LG, Dolby Vision desligado: MP4 DV perfil 5 x MKV HDR10");
  cfg(0, 0, 1);
  espera("MKV HDR10 2160p", vence(l, 2), "LG, com MP4 primeiro: MP4 DV perfil 5 x MKV HDR10");
  fonte(&l[0], "MKV SDR 2160p", 2160, 0, 0, "2160p BluRay");
  espera("MP4 DV Profile 5 2160p", vence(l, 2), "LG: MP4 DV perfil 5 x MKV SDR");
#else
  // Outside the LG (Samsung/Android): nothing changes, with the three options on.
  espera("MKV DV 2160p", vence(l, 2), "fora da LG: MKV DV 2160p x MP4 HDR 2160p");
  fonte(&l[0], "MKV 2160p", 2160, 0, 0, "2160p HDR10 BluRay");
  fonte(&l[1], "MP4 1080p", 1080, 1, 0, "1080p HDR10 WEB-DL");
  espera("MKV 2160p", vence(l, 2), "fora da LG: MKV 2160p x MP4 1080p");
#endif
  return 0;
}
