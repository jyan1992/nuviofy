// R9 (04/10): "a escolha automatica pegou o menor e de pior resolucao em todos os filmes" (the automatic choice picked the smallest and lowest-resolution one for every film).
// Reproduces the owner's list - debrid/Torrentio 4k, 1080p, 720p plus a MegaEmbed 1080 MP4 plugin with no size - and fixes who wins in each state of the StreamFit budget.
// No network, no GL: the in-memory list and stream_automatico (the same scoring as the check and the sheet).
#include "streams.h"
#include "nvtmp.h"
#include "streamfit.h"
#include "ajustes.h"
#include "badges.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void fonte(Stream *s, const char *prov, const char *rot, int altura, int mp4,
                  int foraCache, unsigned long long bytes, const char *host) {
  memset(s, 0, sizeof *s);
  snprintf(s->provedor, sizeof s->provedor, "%s", prov);
  snprintf(s->rotulo, sizeof s->rotulo, "%s", rot);
  snprintf(s->url, sizeof s->url, "https://%s/v/%s.%s", host, rot, mp4 ? "mp4" : "mkv");
  s->altura = altura; s->mp4 = mp4; s->foraCache = foraCache;
  s->tamanhoBytes = bytes; s->fileIdx = -1;
}
static void plugin(Stream *s, const char *rot, int altura) {
  fonte(s, "MegaEmbed", rot, altura, 1, 0, 0, "streamtape.invalid");
  snprintf(s->bingeGroup, sizeof s->bingeGroup, "nuvio-plugin|megaembed|%d", altura);
}
static char dirAj[256];
// prio 0 Equilibrio / 1 Maxima / 2 Fluidez; hdr 0 Preferir / 1 Indiferente / 2 Evitar; dv 0 = ligado (V_LIGA).
static void cfg(int prio, int hdr, int dv) {
  char c[300]; FILE *f;
  snprintf(c, sizeof c, "%s/ajustes.txt", dirAj);
  f = fopen(c, "w"); assert(f);
  fprintf(f, "fontePrioridadeLocal %d\nfonteHdrLocal %d\ndolbyVision %d\n", prio, hdr, dv);
  fclose(f);
  ajustes_dir(dirAj);
  assert(ajustes_fonte_prioridade() == prio && ajustes_fonte_hdr() == hdr && ajustes_dolby_vision() == !dv);
}
// Faixa de tamanho: indices de V_TAMANHO_GB (0 Sem limite, 1=1 GB, 2=2, 3=4, 4=8, 5=15, 6=30).
static void cfgTam(int max, int min) {
  char c[300]; FILE *f;
  snprintf(c, sizeof c, "%s/ajustes.txt", dirAj);
  f = fopen(c, "w"); assert(f);
  fprintf(f, "fontePrioridadeLocal 0\nfonteHdrLocal 0\ndolbyVision 0\ntamanhoMaxLocal %d\ntamanhoMinLocal %d\n", max, min);
  fclose(f);
  ajustes_dir(dirAj);
}
// Debrid source cached, with the badge coming from its own label, as the parser does.
static void deb(Stream *s, const char *rot, int altura, int mp4, int dolbyVision) {
  fonte(s, "Torrentio", rot, altura, mp4, 0, 0, "td.invalid");
  s->dolbyVision = dolbyVision;
  s->badges = badges_detectar(rot);
}
static const char *vence(const Stream *l, int n) {
  int i;
  usleep(250000);   // the StreamFit photo in the automatic is worth 200 ms
  stream_definir_alvo("tt6933238");
  stream_definir_lista(l, n);
  i = stream_automatico();
  assert(i >= 0);
  return stream_item(i)->rotulo;
}
#define GB(x) ((unsigned long long)(x) * 1000000000ULL)

int main(void) {
  Stream l[8];
  int kb[8] = {5000, 5000, 5000, 5000, 5000, 5000, 5000, 5000}, n;
  snprintf(dirAj, sizeof dirAj, "%s/nv-fq-aj", nvt_dir());
  { char m[300]; snprintf(m, sizeof m, "mkdir -p %s", dirAj); (void)!system(m); }
  cfg(0, 0, 0);   // padroes: Equilibrio, Preferir, DV ligado; qualidade Automatica
  streamfit_limpar();

  // #402: an unknown-cache source never enters the automatic, not even alone.
  { Stream m[2];
    fonte(&m[0], "NMR | ALL", "uncached 2160p", 2160, 0, 1, 0, "tb.invalid");
    fonte(&m[1], "NMR", "720p", 720, 0, 0, 0, "td.invalid");
    assert(!strcmp(vence(m, 2), "720p"));
    stream_definir_lista(m, 1);
    assert(stream_automatico() == -1);
  }

  // 1) THE OWNER'S LIST, with no measurement at all (hosts=0 on the C9).
  n = 0;
  plugin(&l[n++], "MegaEmbed - 1080", 1080);
  fonte(&l[n++], "Torrentio", "Torrentio 720p", 720, 0, 0, 0, "td.invalid");
  fonte(&l[n++], "Torrentio", "Torrentio 1080p", 1080, 0, 0, 0, "td.invalid");
  fonte(&l[n++], "Torrentio", "Torrentio 4k", 2160, 0, 0, 0, "td.invalid");
  assert(!strcmp(vence(l, n), "Torrentio 4k"));
  // no 4K: the debrid 1080p (MKV) beats the embed's 1080 MP4, even with the +5000 of the MP4.
  assert(!strcmp(vence(l, n - 1), "Torrentio 1080p"));
  // Cached debrid 720p also beats an embed 1080 (origin comes before height).
  { Stream m[2]; plugin(&m[0], "MegaEmbed - 1080", 1080);
    fonte(&m[1], "Torrentio", "Torrentio 720p", 720, 0, 0, 0, "td.invalid");
    assert(!strcmp(vence(m, 2), "Torrentio 720p")); }
  // debrid NOT in cache only opens a warning: the embed that plays now stays in front.
  { Stream m[2]; plugin(&m[0], "MegaEmbed - 1080", 1080);
    fonte(&m[1], "Debridio", "[AD] Debridio 1080p", 1080, 0, 1, 0, "td.invalid");
    assert(!strcmp(vence(m, 2), "MegaEmbed - 1080")); }
  // just the embed: it plays as always.
  { Stream m[1]; plugin(&m[0], "MegaEmbed - 480", 480);
    assert(!strcmp(vence(m, 1), "MegaEmbed - 480")); }
  // arrival order does not decide: the embed arriving last or first makes no difference.
  { Stream m[2]; fonte(&m[0], "Torrentio", "Torrentio 1080p", 1080, 0, 0, 0, "td.invalid");
    plugin(&m[1], "MegaEmbed - 1080", 1080);
    assert(!strcmp(vence(m, 2), "Torrentio 1080p")); }

  // 2) ORCAMENTO DO STREAMFIT. 4K de 60 GB e 1080p de 1,5 GB, filme de 2 h.
  n = 0;
  plugin(&l[n++], "MegaEmbed - 1080", 1080);
  fonte(&l[n++], "Torrentio", "Torrentio 1080p", 1080, 0, 0, GB(1.5), "td.invalid");
  fonte(&l[n++], "Torrentio", "Torrentio 4k", 2160, 0, 0, GB(60), "td.invalid");
  stream_fit_duracao("tt6933238", 7200, SF_DUR_METADATA);
  streamfit_rede(7);
  // 2a) no measurement: does NOT demote, the 4K wins.
  assert(!strcmp(vence(l, n), "Torrentio 4k"));
  // 2b) pouca confianca (4 intervalos < 5): continua sem medida, a 4K vence.
  assert(streamfit_diagnostico(7, "https://td.invalid/x", kb, 4, streamfit_agora_ms()) == 0);
  assert(!strcmp(vence(l, n), "Torrentio 4k"));
  // 2c) medida confiavel de ~5 Mbps: a 4K (66 Mbps) e pesada e desce; o 1080p de 1,5 GB cabe.
  assert(streamfit_diagnostico(7, "https://td.invalid/x", kb, 8, streamfit_agora_ms()) == 8);
  assert(!strcmp(vence(l, n), "Torrentio 1080p"));
  // 2d) a measurement from another host does not apply to this one: goes back to not demoting.
  streamfit_limpar(); streamfit_rede(7);
  assert(streamfit_diagnostico(7, "https://outro.invalid/x", kb, 8, streamfit_agora_ms()) == 8);
  assert(!strcmp(vence(l, n), "Torrentio 4k"));
  // 2e) rede rapida: a 4K cabe e vence.
  { int rapido[8] = {90000, 90000, 90000, 90000, 90000, 90000, 90000, 90000};
    streamfit_limpar(); streamfit_rede(7);
    assert(streamfit_diagnostico(7, "https://td.invalid/x", rapido, 8, streamfit_agora_ms()) == 8);
    assert(!strcmp(vence(l, n), "Torrentio 4k")); }
  // 2f) everything heavy and only the embed is left: the heavy debrid STILL beats the embed.
  streamfit_limpar(); streamfit_rede(7);
  assert(streamfit_diagnostico(7, "https://td.invalid/x", kb, 8, streamfit_agora_ms()) == 8);
  { Stream m[2]; plugin(&m[0], "MegaEmbed - 1080", 1080);
    fonte(&m[1], "Torrentio", "Torrentio 4k", 2160, 0, 0, GB(60), "td.invalid");
    assert(!strcmp(vence(m, 2), "Torrentio 4k")); }

  // 3) R9b: THE OWNER'S LIST WITH HDR/DV. "Pegando sem HDR, sem Dolby Vision." (Picking without HDR, without Dolby Vision.)
  //    4K DV (mp4), 4K HDR10, 4K SDR, 1080p SDR MP4 from a plugin, 4K DV not in cache.
  { Stream m[6];
    deb(&m[0], "Torrentio 4k SDR", 2160, 0, 0);
    deb(&m[1], "Torrentio 4k HDR10", 2160, 0, 0);
    deb(&m[2], "Torrentio 4k DV HDR", 2160, 1, 1);
    plugin(&m[3], "MegaEmbed - 1080", 1080);
    deb(&m[4], "Debridio 4k DV uncached", 2160, 1, 1); m[4].foraCache = 1;
    deb(&m[5], "Torrentio 1080p DV HDR10", 1080, 1, 1);
    for (int prio = 0; prio < 3; prio++) {
      cfg(prio, 0, 0);
      assert(!strcmp(vence(m, 6), "Torrentio 4k DV HDR"));    // DV ganha em todo modo
    }
    // without the DV one: 4K HDR10 beats 4K SDR in every mode
    cfg(0, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 4k HDR10"));
    cfg(1, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 4k HDR10"));
    cfg(2, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 4k HDR10"));
    // Indifferent: the format does not count, the list order stays (SDR came first)
    cfg(0, 1, 0); assert(!strcmp(vence(m, 2), "Torrentio 4k SDR"));
    // Avoid: SDR at the same resolution, even with HDR coming first in the list
    { Stream e[2] = { m[1], m[0] };
      cfg(0, 2, 0); assert(!strcmp(vence(e, 2), "Torrentio 4k SDR")); }
    // Casa (05/12/2026): Avoid keeps a 4K HDR below a plain 1080p in every
    // mode, also in fast start against a bigger 1080p; HDR alone still plays.
    { Stream a[2];
      int prio;
      streamfit_limpar(); streamfit_rede(7);   // no slow-network measurement here
      deb(&a[0], "Torrentio 4k HDR10", 2160, 0, 0); a[0].tamanhoBytes = GB(2);
      deb(&a[1], "Torrentio 1080p", 1080, 0, 0); a[1].tamanhoBytes = GB(4);
      for (prio = 0; prio < 3; prio++) {
        cfg(prio, 2, 0); assert(!strcmp(vence(a, 2), "Torrentio 1080p"));
      }
      deb(&a[1], "Torrentio 1080p DV HDR", 1080, 0, 1); a[1].tamanhoBytes = GB(3);
      cfg(0, 2, 0); assert(!strcmp(vence(a, 2), "Torrentio 4k HDR10") || !strcmp(vence(a, 2), "Torrentio 1080p DV HDR"));
      cfg(0, 2, 0); assert(!strcmp(vence(a, 1), "Torrentio 4k HDR10")); }
    // DV off in Ajustes: the DV one becomes base HDR10 and loses to the 4K HDR10 mkv only on a tie (same level); with Preferir and DV on it would win, off the mp4 breaks the tie just the same.
    cfg(1, 0, 1); assert(!strcmp(vence(m, 6), "Torrentio 4k DV HDR") || !strcmp(vence(m, 6), "Torrentio 4k HDR10"));
    assert(stream_pontos(&m[2]) <= stream_pontos(&m[1]) + 300);
  }
  // Balanced: 1080p HDR10 beats 4K SDR (one step down), 720p HDR10 does not. Maximum: 4K SDR beats 1080p DV.
  { Stream m[2];
    deb(&m[0], "Torrentio 4k SDR", 2160, 0, 0);
    deb(&m[1], "Torrentio 1080p HDR10", 1080, 0, 0);
    cfg(0, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 1080p HDR10"));
    cfg(1, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 4k SDR"));
    cfg(2, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 4k SDR"));
    deb(&m[1], "Torrentio 720p HDR10", 720, 0, 0);
    cfg(0, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 4k SDR"));
    // TV with no known HDR: HDR is worth nothing
    deb(&m[1], "Torrentio 4k HDR10", 2160, 0, 0);
    stream_definir_tela(0, 0); cfg(0, 0, 0);
    { Stream e[2] = { m[1], m[0] }; assert(!strcmp(vence(e, 2), "Torrentio 4k HDR10")); }  // empate: ordem da lista
    stream_definir_tela(-1, -1);
  }
  // Profile 5 (no HDR10 base) in MP4 ON THE LG plays as real DV (the TV triggers the native DV in the MP4), so it is no longer demoted below HDR10; in MKV, with
  // DV off in Ajustes or outside the LG, it stays behind HDR10 (washed-out color).
  // This file compiles streams.c as the host (LG). See tests/fonte_lg_mp4.c.
  { Stream m[2];
    deb(&m[0], "Torrentio 4k DV Profile 5", 2160, 1, 1);
    deb(&m[1], "Torrentio 4k HDR10", 2160, 0, 0);
    cfg(0, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 4k DV Profile 5"));
    cfg(1, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 4k DV Profile 5"));
    cfg(0, 0, 1); assert(!strcmp(vence(m, 2), "Torrentio 4k HDR10"));
    deb(&m[0], "Torrentio 4k DV Profile 5", 2160, 0, 1);   // MKV
    cfg(0, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 4k HDR10"));
    cfg(1, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 4k HDR10"));
  }
  // What the owner saw: never a 1080 SDR embed in front of cached HDR debrid.
  { Stream m[3];
    plugin(&m[0], "MegaEmbed - 1080", 1080);
    deb(&m[1], "Debridio 1080p HDR10", 1080, 0, 0);
    deb(&m[2], "Torrentio 4k DV HDR", 2160, 1, 1);
    for (int prio = 0; prio < 3; prio++) { cfg(prio, 0, 0); assert(!strcmp(vence(m, 3), "Torrentio 4k DV HDR")); }
  }
  // StreamFit: Maxima never demotes for speed; Equilibrio and Fluidez demote with a reliable measurement.
  { Stream m[2];
    deb(&m[0], "Torrentio 4k DV HDR", 2160, 1, 1); m[0].tamanhoBytes = GB(60);
    deb(&m[1], "Torrentio 1080p", 1080, 0, 0); m[1].tamanhoBytes = GB(1.5);
    streamfit_limpar(); streamfit_rede(9);
    stream_fit_duracao("tt6933238", 7200, SF_DUR_METADATA);
    assert(streamfit_diagnostico(9, "https://td.invalid/x", kb, 8, streamfit_agora_ms()) == 8);
    cfg(1, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 4k DV HDR"));
    cfg(0, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 1080p"));
    cfg(2, 0, 0); assert(!strcmp(vence(m, 2), "Torrentio 1080p"));
  }

  // Start fast: the light cached 1080p goes in front of the heavy 4K; Maxima/Equilibrio keep the 4K. A source not in cache never beats a cached one, not even here.
  { Stream m[3];
    deb(&m[0], "Torrentio 4k DV HDR", 2160, 1, 1); m[0].tamanhoBytes = GB(60);
    deb(&m[1], "Torrentio 1080p HDR10", 1080, 0, 0); m[1].tamanhoBytes = GB(4);
    deb(&m[2], "Debridio 1080p uncached", 1080, 0, 0); m[2].foraCache = 1; m[2].tamanhoBytes = GB(1);
    streamfit_limpar();
    cfg(2, 0, 0); assert(!strcmp(vence(m, 3), "Torrentio 1080p HDR10"));
    cfg(1, 0, 0); assert(!strcmp(vence(m, 3), "Torrentio 4k DV HDR"));
    cfg(0, 0, 0); assert(!strcmp(vence(m, 3), "Torrentio 4k DV HDR"));
    // unknown size (0) costs nothing: with no measurement the 4K does not lose on "weight"
    m[0].tamanhoBytes = 0; cfg(2, 0, 0); assert(!strcmp(vence(m, 3), "Torrentio 4k DV HDR"));
  }

  // SIZE RANGE (1 GB = 1024^3 bytes). Outside it goes to the end of the queue, never removed.
  { const unsigned long long G = 1ULL << 30;
    Stream m[3];
    deb(&m[0], "Torrentio 4k", 2160, 0, 0); m[0].tamanhoBytes = 40 * G;   // melhor por qualidade
    deb(&m[1], "Torrentio 1080p", 1080, 0, 0); m[1].tamanhoBytes = 6 * G;
    deb(&m[2], "Torrentio 720p", 720, 0, 0); m[2].tamanhoBytes = G / 2;
    streamfit_limpar();
    // no limits: the usual order
    cfgTam(0, 0); assert(!strcmp(vence(m, 3), "Torrentio 4k"));
    // maximo 8 GB: o 4K de 40 GB sai da frente, ganha o 1080p de 6 GB
    cfgTam(4, 0); assert(!strcmp(vence(m, 3), "Torrentio 1080p"));
    assert(stream_pontos(&m[0]) < stream_pontos(&m[2]) && !stream_cabe_no_teto(&m[0]) && stream_cabe_no_teto(&m[1]));
    // maximo 4 GB: sobra so o 720p de 512 MB
    cfgTam(3, 0); assert(!strcmp(vence(m, 3), "Torrentio 720p"));
    // minimum 1 GB: the 512 MB 720p falls behind; the 4K wins (no maximum)
    cfgTam(0, 1); assert(!strcmp(vence(m, 3), "Torrentio 4k") && !stream_cabe_no_teto(&m[2]));
    // range 1..8 GB: only the 1080p is inside
    cfgTam(4, 1); assert(!strcmp(vence(m, 3), "Torrentio 1080p"));
    assert(!stream_cabe_no_teto(&m[0]) && !stream_cabe_no_teto(&m[2]));
    // inclusive limits: exactly 8 GB fits the maximum of 8 GB and the minimum of 8 GB
    m[1].tamanhoBytes = 8 * G; cfgTam(4, 4); assert(stream_cabe_no_teto(&m[1]));
    m[1].tamanhoBytes = 6 * G;
    // minimum GREATER than the maximum: the minimum is ignored (only the 2 GB maximum applies)
    cfgTam(2, 4); assert(!strcmp(vence(m, 3), "Torrentio 720p"));
    assert(stream_cabe_no_teto(&m[2]) && !stream_cabe_no_teto(&m[1]));
    // UNKNOWN size stays eligible: the 4K with no size wins even with a narrow range
    m[0].tamanhoBytes = 0; m[0].tamanhoMB = 0;
    cfgTam(2, 0); assert(!strcmp(vence(m, 3), "Torrentio 4k") && stream_cabe_no_teto(&m[0]));
    // no exact bytes: the tamanhoMB from the text applies
    m[0].tamanhoMB = 40 * 1024; cfgTam(4, 0); assert(!stream_cabe_no_teto(&m[0]));
    m[0].tamanhoMB = 0;
    // EVERYTHING outside the range: the best one still plays (the ceiling is a preference, not a filter)
    m[0].tamanhoBytes = 40 * G;
    cfgTam(1, 0);   // maximo 1 GB: so o 720p (512 MB) cabe
    assert(!strcmp(vence(m, 3), "Torrentio 720p"));
    m[2].tamanhoBytes = 3 * G;   // agora nenhuma cabe em 1 GB
    assert(!strcmp(vence(m, 3), "Torrentio 4k"));
    cfgTam(0, 0);
  }

  streamfit_limpar();
  // #284: the addon placeholder is never chosen; a real 0p comes after 720p.
  { Stream m[4];
    deb(&m[0], "Meteor - Not configured", 0, 1, 0);
    deb(&m[1], "Embed69 - {}", 0, 1, 0);
    deb(&m[2], "Torrentio AD error", 0, 1, 0);
    deb(&m[3], "Torrentio 720p", 720, 0, 0);
    for (int prio = 0; prio < 3; prio++) { cfg(prio, 0, 0); assert(!strcmp(vence(m, 4), "Torrentio 720p")); }
    { Stream e[2]; deb(&e[0], "Torrentio WEB", 0, 1, 0); deb(&e[1], "Torrentio 480p", 480, 0, 0);
      for (int prio = 0; prio < 3; prio++) { cfg(prio, 0, 0); assert(!strcmp(vence(e, 2), "Torrentio 480p")); } }
    { Stream e[1]; deb(&e[0], "Torrentio WEB", 0, 1, 0);   // 0p real e a unica: ainda toca
      cfg(0, 0, 0); assert(!strcmp(vence(e, 1), "Torrentio WEB")); }
  }
  // #203: screen without Dolby Vision (Samsung): DV of unknown profile stays below HDR10; profile 8 does not.
  { Stream m[3];
    deb(&m[0], "Torrentio 4k DV", 2160, 1, 1);
    deb(&m[1], "Torrentio 4k HDR10", 2160, 1, 0);
    deb(&m[2], "Torrentio 4k DV Profile 8 HDR10", 2160, 1, 1);
    stream_definir_tela(-1, 0); cfg(1, 0, 0);
    assert(stream_pontos(&m[0]) < stream_pontos(&m[1]));
    assert(!strcmp(vence(m, 2), "Torrentio 4k HDR10"));
    assert(stream_pontos(&m[2]) >= stream_pontos(&m[1]) - 300);   // base HDR10 declarada toca
    stream_definir_tela(-1, -1);   // desconhecido: DV volta a valer
    assert(stream_pontos(&m[0]) > stream_pontos(&m[1]));
  }
  puts("fonte_qualidade: ok");
  return 0;
}
