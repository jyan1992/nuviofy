// Table of defaults per device and comparison rule of the optimiser. See perfiltv.h for why everything lives here.
//
// THE TABLE (RAM = MemTotal on LG, navigator.deviceMemory on Tizen):
//
//   device              texture  ceiling  net threads  hero
//   LG without MemTotal    96      160        4        1920
//   LG  < 800 MB           48       64        2        1280   webOS 3 from 2016
//   LG  < 1.2 GB           48       64        2        1280   webOS 3/4 with 1 GB
//   LG  < 2 GB            128      160        4        1920   smaller webOS 4/5
//   LG  < 3 GB (C9)       128      300        4        1920   measured on the C9
//   LG >= 3 GB            192      512        4        1920   C1/C2/C3
//   Samsung without devMem 96       96        2        1280
//   Samsung <= 1 GB        64       64        2        1280
//   Samsung 2 GB           96       96        2        1280*
//   Samsung >= 4 GB       128      128        2        1280*
//   (* 1920 only with Picture quality = High, the tetoDoHeroi rule)
//
// WHERE EACH COLUMN CAME FROM:
// - texture/ceiling: the ladder that already existed in tex_cache.c (orcamentoMB and
//   tetoPermitidoMB), moved here WITHOUT changing a number. The C9 report of
//   22/09 (2245 MB, high-cache build of 300 MB) confirms the 128 step: the whole diagnostic
//   session used 35 MB and 44 textures, zero pending and
//   zero hot evicted. 128 covers that with 3.6x of margin, and 300 stays
//   as a CEILING that the Quality mode may ask for, not as the default.
// - LG < 1.2 GB went down from 64/96 to 48/64 (23/09/2026, records 1720-1774,
//   MemTotal=964 MB, 36 sessions). The rss follows the full budget: sessions
//   with textures at ~25 MB stayed at rss ~125 MB, and those that filled the 64 MB
//   (63.9) stayed at rss 188-198 MB. Nine sessions of that person died without
//   saying goodbye with last=alive and rss 112-195 MB. THAT THE TV KILLED THEM FOR MEMORY
//   IS A HYPOTHESIS (there is no system log); what is measured is the rss rising with
//   the textures. The fullest screen in the record used 26 MB (tela=27/26.2MB), so
//   48 still covers the screen with margin, and the price is re-decoding more when going back.
//   The aggregate of 23/09 (tools/diag-agregado.py) proposed 96 for this band,
//   but only because the script's copy of the table still said 64/96; the
//   reports with a peak of 61.7/64 MB come from builds from before the 48. It stays 48/64.
// - LG 1.2-2 GB went up from 96 to 128 (23/09/2026, aggregate of ~38 diagnostic
//   reports, diagnostico=v2): in this band the peak reached 160 of 160 MB and VISIBLE art
//   was evicted in 12 of 27 reports. 128 is the next step on the ladder, below the
//   160 ceiling that already applied; threads and hero do not change.
// - network threads: the build creates 4 on LG and 2 on Tizen (NV_TEX_FIOS_REDE). On the LG
//   with 1 GB, 2 stay active: each thread holds a downloaded body until the decode
//   (up to 12 MB of background), and 4 bodies in flight on a TV with ~300 MB free is
//   the OOM path that on webOS closes the app without warning. On Tizen the 2 stay:
//   each fetch goes through the main thread (note on ADD_FIOS in addons.c), and
//   nobody measured 1 being better than 2 on Samsung.
// - hero: 1920 is the width of the panel (8.3 MB per art). 1280 costs 3.7 MB and
//   is the Tizen factory ceiling (fixed heap of 256 MiB; record 1450: large backgrounds
//   took the heap to 5.7 MiB free and an Aborted(OOM)). On LG below
//   1.2 GB the hero drops to the same 1280 for the same RAM reason.
#include "perfiltv.h"
#include "layout.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// THE NATIVE .tpk TABLE (PTV_TPK, 29/09/2026). Until now the .tpk fell into the LG branch
// (ptv_plataforma only knew __EMSCRIPTEN__), so a 2019 Samsung with 1108 MB got the "LG < 1.2 GB" band:
// 48 MB of texture, 2 threads, hero 1280. That band went down because of the webOS OOM (records 1720-1774), which NOBODY
// measured on the native Samsung. What was measured on it (D1 record 8825, Tizen 5.0,
// Mali-TDVX, 1108 MB): texture at 47.6 of 48 MB with up to ~150 evictions per
// 3 s window: the cache is spinning all the time.
//
//   device (MemTotal)     texture  ceiling  net threads  hero
//   tpk without MemTotal     96      96        4        1280
//   tpk  < 1.2 GB           64      96        2        1280
//   tpk  < 2.5 GB           96     160        4        1280 (1920 with >= 2 GB and a GPU that is not weak)
//   tpk >= 2.5 GB          128     256        4        1920 (1280 with a weak GPU)
//
// - texture < 1.2 GB: 64, one step above the 48 that evicted ~150 per
//   window, and the same number the .wgt already uses on the 1 GB Samsung. It is NOT
//   measured that 64 fits without the system killing the app: it is the conservative guess, and
//   the `rss=` of the FPS report is what confirms it on the TV.
// - threads: the .tpk creates 4 (native NV_TEX_FIOS_REDE, its own curl as on LG);
//   below 1.2 GB 2 stay, for the same memory reason as LG (each thread
//   holds a downloaded body until the decode).
// - hero: a weak GPU stays at 1280 at any RAM. The full-screen art is the
//   largest drawing of the home; 1280 is 3.7 MB against 8.3 MB of 1920, and on a
//   GPU stuck on fill every byte read per frame counts.
static int gpuFraca = 0;
void ptv_definir_gpu_fraca(int f) { gpuFraca = f ? 1 : 0; }
int  ptv_gpu_fraca_atual(void) { return gpuFraca; }

static int gpuUtgardAtual = 0;
void ptv_definir_gpu_utgard(int u) { gpuUtgardAtual = u ? 1 : 0; }
int  ptv_gpu_utgard_atual(void) { return gpuUtgardAtual; }

int ptv_gpu_utgard(const char *r) {
  const char *m = r ? strstr(r, "Mali-") : NULL;
  return m && m[5] == '4' && m[6] >= '0' && m[6] <= '9';
}

int ptv_gpu_fraca(const char *r) {
  const char *m;
  if (!r) return 0;
  m = strstr(r, "Mali-");
  if (!m) return 0;
  m += 5;
  // Utgard (Mali-400/450/470): GLES2 only, the weakest of all.
  if (ptv_gpu_utgard(r)) return 1;
  // Midgard (Mali-T6xx/T7xx/T8xx) e o "Mali-TDVX" que a Samsung rebatiza.
  if (m[0] == 'T') return 1;
  return 0;
}

PtvPlataforma ptv_plataforma(void) {
#if defined(__EMSCRIPTEN__)
  return PTV_TIZEN;
#elif defined(NV_TPK)
  return PTV_TPK;
#elif defined(NV_ANDROID)
  return PTV_ANDROID;
#else
  return PTV_LG;
#endif
}

// Android previously used PTV_LG. Preserve its budgets and mode behavior
// until physical-device measurements justify a separate resource policy.
const char *ptv_plataforma_nome(PtvPlataforma p) {
  switch (p) {
    case PTV_LG: return "lg";
    case PTV_TIZEN: return "tizen_wgt";
    case PTV_TPK: return "tizen_tpk";
    case PTV_ANDROID: return "android";
    default: return "unknown";
  }
}

// Cache contract budgets. Keep docs/cache-capas.md and its SHA256 in sync.
PtvCache ptv_cache(PtvPlataforma p, long mem) {
  PtvCache c = {2, 96, 48, 8, 512, 1024, 5};
  if (!mem || mem < 1200) { c.fileiras = 1; c.decodeMb = 64; }
  if (p == PTV_ANDROID) {
    c.decodeMb = ptv_tex_auto_mb(p, mem) / 2;
    if (c.decodeMb < 64) c.decodeMb = 64;
    if (c.decodeMb > 96) c.decodeMb = 96;
    c.discoMb = 64;
  } else if (p == PTV_TIZEN) c.discoMb = 48;
  return c;
}

int ptv_tex_auto_mb(PtvPlataforma p, long mem) {
  if (p == PTV_ANDROID) {
    if (!mem || mem < 1500) return 32;
    // Keep several poster rows resident; OS memory pressure still trims the cache.
    // Casa (2026-12-15): "2 GB" boxes report 1.8-1.99 GB (Mi Box: 1917 MB). At 96 MB the Home filled the cache
    // (90 of 96 MB) and evicted Continue Watching art that came back a frame later; 128 MB keeps those rows warm.
    // Playback and onTrimMemory still shrink the effective ceiling (pressaoPlay, pressaoPct).
    if (mem < 1800) return 96;
    if (mem < 2000) return 128;
    if (mem < 3000) return 160;
    if (mem < 4000) return 192;
    return 256;
  }
  if (p == PTV_TPK) {
    if (!mem) return NV_TEX_ORCAMENTO_MB;
    if (mem < 1200) return 64;
    if (mem < 2500) return 96;
    return 128;
  }
  if (p == PTV_TIZEN) {
    if (!mem) return NV_TEX_ORCAMENTO_MB;
    if (mem <= 1024) return 64;
    if (mem < 4096) return 96;
    return 128;
  }
  if (!mem) return NV_TEX_ORCAMENTO_MB;
  if (mem < 1200) return 48;
  if (mem < 3000) return 128;   // 1,2-2 GB e a C9: ver a tabela no topo
  return 192;
}

int ptv_tex_teto_mb(PtvPlataforma p, long mem) {
  if (p == PTV_ANDROID) return ptv_tex_auto_mb(p, mem);
  if (p == PTV_TIZEN) return ptv_tex_auto_mb(p, mem);
  if (p == PTV_TPK) {
    if (!mem || mem < 1200) return 96;
    if (mem < 2500) return 160;
    return 256;
  }
  if (!mem) return 160;
  if (mem < 1200) return 64;
  if (mem <= 1300) return 128;
  if (mem < 2000) return 160;
  if (mem < 3000) return p == PTV_ANDROID ? 192 : 300;
  return 512;
}

int ptv_fios_rede_max(PtvPlataforma p) { return p == PTV_TIZEN ? 2 : 4; }

// Threads the RAM accepts: an LG below 1.2 GB stays at the table's 2 in ANY profile (default, Quality candidate or saved profile). Before, only the
// default respected this; the Quality candidate asked for ptv_fios_rede_max (4), and LGs of 658 MB approved 64 MB with 4 threads (field diagnostic,
// people 80cd1a98 and f9f204be): the 4 bodies in flight that the table avoids.
static int fiosTeto(PtvPlataforma p, long mem) {
  if ((p == PTV_LG || p == PTV_ANDROID || p == PTV_TPK) && mem && mem < 1200) return 2;
  return ptv_fios_rede_max(p);
}

// Hero ceiling that the RAM accepts. On Tizen 1920 only passes with 2 GB or more (the same line as tetoDoHeroi); below that, always 1280.
int ptv_heroi_max(PtvPlataforma p, long mem) {
  if (p == PTV_TIZEN) return mem >= 2000 ? 1920 : 1280;
  if (p == PTV_TPK && !mem) return 1280;
  if (mem && mem <= 1300) return 1280;
  return 1920;
}

// Trailer in progressive MP4 (#584): without ABR, the Samsung shows what it has already downloaded, so the 1080p arrives blurred and takes time to settle.
// On Automatic (ceiling 0) a Samsung TV with 2 GB or less starts at 720p. `alt` comes in descending order;
// returns the index of the largest definition that does not pass the ceiling (or the smallest).
int ptv_trailer_indice(PtvPlataforma p, long mem, int teto, const int *alt, int n) {
  int i;
  if (!teto && (p == PTV_TIZEN || p == PTV_TPK) && mem > 0 && mem <= 2048) teto = 720;
  for (i = 0; i < n; i++) if (!teto || alt[i] <= teto) return i;
  return n - 1;
}

// Hard ceiling (weak Android): -1 when not even the smallest definition fits the ceiling.
int ptv_trailer_indice_duro(PtvPlataforma p, long mem, int teto, const int *alt, int n) {
  int i = ptv_trailer_indice(p, mem, teto, alt, n);
  return (teto && alt[i] > teto) ? -1 : i;
}

void ptv_padrao(PtvPlataforma p, long mem, PtvPerfil *out) {
  if (!out) return;
  out->texMb = ptv_tex_auto_mb(p, mem);
  out->fiosRede = fiosTeto(p, mem);
  // Tizen's default is 1280 even with 2 GB: 1920 there is a choice of whoever set the quality to High, never the default (see the table at the top).
  out->heroiLarg = p == PTV_TIZEN ? 1280 : ptv_heroi_max(p, mem);
  // .tpk: 1920 only with 2 GB or more AND a GPU that is not one of the weak ones (table above).
  if (p == PTV_TPK && (gpuFraca || mem < 2000)) out->heroiLarg = 1280;
  // Utgard (#286, record 1V5YJY): the hero decoded at 1280 arrived after the 600 ms deadline in 26 of 55 switches, and the TV has only 2 decode threads. 960
  // has 56% of the pixels of 1280 (smaller decode and upload), and the 1920 screen already enlarged the art; GPUs that are not Utgard stay at 1280/1920.
  if (p == PTV_TPK && gpuUtgardAtual) out->heroiLarg = 960;
}

// QUALITY = the ceiling the RAM allows on everything. PERFORMANCE = less pressure:
// the automatic budget, half the threads (never less than 2 on LG; Tizen
// is already at its measured minimum) and hero at 1280.
void ptv_candidato(PtvPlataforma p, long mem, PtvModo modo, int travado,
                   PtvPerfil *out) {
  if (!out) return;
  if (modo == PTV_DESEMPENHO) {
    ptv_padrao(p, mem, out);
    if ((p == PTV_LG || p == PTV_ANDROID) && out->fiosRede > 2) out->fiosRede = 2;
    out->heroiLarg = 1280;
  } else {
    out->texMb = ptv_tex_teto_mb(p, mem);
    out->fiosRede = ptv_fios_rede_max(p);
    out->heroiLarg = ptv_heroi_max(p, mem);
    // Tizen: the Quality candidate does not raise the hero on its own. The
    // 1920 still depends on the High choice (tetoDoHeroi), and the ceiling here only
    // stops being the bottleneck when that choice exists.
  }
  if (travado > 0) out->texMb = travado;
  ptv_limitar(p, mem, out);
}

int ptv_limitar(PtvPlataforma p, long mem, PtvPerfil *pf) {
  int mudou = 0, teto;
  if (!pf) return 0;
  teto = ptv_tex_teto_mb(p, mem);
  if (pf->texMb < 16) { pf->texMb = ptv_tex_auto_mb(p, mem); mudou = 1; }
  if (pf->texMb > teto) { pf->texMb = teto; mudou = 1; }
  if (pf->fiosRede < 1) { pf->fiosRede = 1; mudou = 1; }
  if (pf->fiosRede > fiosTeto(p, mem)) { pf->fiosRede = fiosTeto(p, mem); mudou = 1; }
  if (pf->heroiLarg < 1280) { pf->heroiLarg = 1280; mudou = 1; }
  if (pf->heroiLarg > ptv_heroi_max(p, mem)) { pf->heroiLarg = ptv_heroi_max(p, mem); mudou = 1; }
  return mudou;
}

// THE RESTORE RULE. Both sides are the SAME sample with the disk cache warm (the cold pass comes first and does not enter the count), so the difference that
// remains is what the profile changed: decode queue, threads and hero ceiling.
//
// The margins exist because a TV's network fluctuates and a retest is not a laboratory: 25% + 150 ms on art time (the C9 sample took ~1.9 s;
// 150 ms is less than one poster), 50% + 20 ms on the worst frame and only from
// 50 ms on (three frames at 60 Hz: below that there is no stutter anyone sees). One failure too many and an evicted screen art has no margin: any one of them rejects it.
int ptv_depois_pior(const PtvMedida *a, const PtvMedida *b, const char **motivo) {
  const char *m = NULL;
  if (!a || !b) return 0;
  if (b->falhas > a->falhas) m = "Mais artes falharam depois da mudança";
  else if (b->despejosQuentes > a->despejosQuentes) m = "Arte visível foi descartada depois da mudança";
  else if (b->artesMs > a->artesMs + a->artesMs / 4 + 150) m = "Artes ficaram mais lentas depois da mudança";
  else if (b->piorQuadroMs >= 50 && b->piorQuadroMs > a->piorQuadroMs + a->piorQuadroMs / 2 + 20)
    m = "O pior quadro piorou depois da mudança";
  if (motivo) *motivo = m;
  return m != NULL;
}

// THE MARGIN (23/09/2026). With only "did not get worse", the same device changed profile every round because of network noise: one LG went from 96|4|1920 to
// 160|4|1920 with art 316 -> 297 ms (6%, 19 ms), and the next round from
// 160|4|1920 to 96|2|1280 with 320 -> 360 ms (worse, but within the restore margin). Two other LGs did the same back-and-forth in consecutive rounds.
// Now, after passing ptv_depois_pior, the candidate needs ONE measured reason to stay:
//   GAIN: art at least max(15%, 80 ms) faster WITHOUT making the worst frame worse beyond one frame (17 ms, counts only from 50 ms) and without more art failing or evicted;
//     or fewer failures; or less visible art evicted. A count that falls is not time noise.
//   MEMORY: raising the texture budget is worth it when VISIBLE art has already been evicted (in the pass BEFORE or in the session). Without that, more MB buys
//     nothing: the cache fills up to any budget, and the sample's time with a warm disk does not depend on it.
//   HERO: raising the hero ceiling is the very quality the Quality mode asks for (full-screen art stays sharp); it does not need to be faster,
//     it only must not get worse : and ptv_depois_pior has already rejected whatever got worse.
// LOWERING any field (less texture, fewer threads, smaller hero) only with a GAIN: never because of a difference that fits within the noise.
// The rest is noise: the previous one comes back and the report says mantido_ruido (kept, noise).
static int ganhoMedido(const PtvMedida *a, const PtvMedida *b) {
  int margem = a->artesMs * PTV_GANHO_PCT / 100;
  if (margem < PTV_GANHO_MIN_MS) margem = PTV_GANHO_MIN_MS;
  if (b->falhas < a->falhas && b->despejosQuentes <= a->despejosQuentes) return 1;
  if (b->despejosQuentes < a->despejosQuentes && b->falhas <= a->falhas) return 1;
  if (b->falhas > a->falhas || b->despejosQuentes > a->despejosQuentes) return 0;
  if (b->piorQuadroMs >= 50 && b->piorQuadroMs > a->piorQuadroMs + PTV_QUADRO_RUIDO_MS) return 0;
  return a->artesMs - b->artesMs >= margem;
}

PtvDecisao ptv_decidir(const PtvPerfil *pa, const PtvPerfil *pc,
                       const PtvMedida *a, const PtvMedida *b,
                       long despejosSessao, const char **motivo) {
  const char *m = NULL;
  int desce, ganho, pressao;
  if (motivo) *motivo = NULL;
  if (!pa || !pc || !a || !b) return PTV_DEC_RUIDO;
  if (ptv_depois_pior(a, b, motivo)) return PTV_DEC_RESTAURAR;
  ganho = ganhoMedido(a, b);
  desce = pc->texMb < pa->texMb || pc->fiosRede < pa->fiosRede || pc->heroiLarg < pa->heroiLarg;
  pressao = a->despejosQuentes > 0 || despejosSessao > 0;
  if (ganho) return PTV_DEC_APLICAR;
  if (desce) m = "Menos recursos sem ganho claro no reteste";
  else if (pc->heroiLarg > pa->heroiLarg) return PTV_DEC_APLICAR;
  else if (pc->texMb > pa->texMb && pressao) return PTV_DEC_APLICAR;
  else if (pc->texMb > pa->texMb) m = "Nenhuma arte visível foi descartada: mais memória não ajuda";
  else m = "O candidato não foi claramente mais rápido";
  if (motivo) *motivo = m;
  return PTV_DEC_RUIDO;
}

int ptv_serializar(const PtvPerfil *pf, const char *modo, char *dst, size_t cap) {
  int n;
  if (!pf || !dst || !cap) return 0;
  n = snprintf(dst, cap, "versao=2\nmodo=%s\ntex_mb=%d\nfios_rede=%d\nheroi=%d\n",
               modo ? modo : "", pf->texMb, pf->fiosRede, pf->heroiLarg);
  return n > 0 && (size_t)n < cap;
}

static int campo(const char *txt, const char *chave, int *v) {
  const char *p = txt;
  size_t n = strlen(chave);
  while (p && *p) {
    if (!strncmp(p, chave, n) && p[n] == '=') { *v = atoi(p + n + 1); return 1; }
    p = strchr(p, '\n');
    if (p) p++;
  }
  return 0;
}

int ptv_ler(const char *txt, PtvPerfil *pf) {
  int versao = 0;
  if (!txt || !pf) return 0;
  // Version 1 only stored the mode and the budget from BEFORE: it does not say what was approved, so it does not count as a profile.
  if (!campo(txt, "versao", &versao) || versao != 2) return 0;
  return campo(txt, "tex_mb", &pf->texMb) && campo(txt, "fios_rede", &pf->fiosRede) &&
         campo(txt, "heroi", &pf->heroiLarg);
}

const char *ptv_fonte_nome(int f) {
  switch (f) {
    case PTV_FONTE_CATALOGO: return "catalog";
    case PTV_FONTE_METAHUB: return "metahub";
    case PTV_FONTE_TMDB: return "tmdb";
    case PTV_FONTE_TRAKT: return "trakt";
    case PTV_FONTE_APPLE: return "apple";
    case PTV_FONTE_FANART: return "fanart";
    case PTV_FONTE_ANIME: return "anime";
    case PTV_FONTE_TMDB_OUTRO: return "tmdb_outro";
    case PTV_FONTE_LOGO: return "logo";
    default: return "?";
  }
}

const char *ptv_fonte_rotulo(int f) {
  switch (f) {
    case PTV_FONTE_CATALOGO: return "Catálogo";
    case PTV_FONTE_METAHUB: return "Metahub";
    case PTV_FONTE_TMDB: return "TMDB";
    case PTV_FONTE_TRAKT: return "Trakt";
    case PTV_FONTE_APPLE: return "Apple TV";
    case PTV_FONTE_FANART: return "fanart.tv";
    case PTV_FONTE_ANIME: return "Anime";
    case PTV_FONTE_TMDB_OUTRO: return "TMDB outro fundo";
    case PTV_FONTE_LOGO: return "Logo";
    default: return "?";
  }
}

int ptv_fonte_ms(const PtvFonte *f) {
  if (!f || f->ok <= 0) return -1;
  return (f->resolveMs + f->downloadMs) / f->ok;
}

int ptv_fonte_da_url(const char *u) {
  if (!u) return 0;
  if (strstr(u, "images.metahub.space")) return PTV_FONTE_METAHUB;
  if (strstr(u, "nuvio.invalid/arte/tmdbalt/")) return PTV_FONTE_TMDB_OUTRO;
  if (strstr(u, "image.tmdb.org") || strstr(u, "nuvio.invalid/arte/tmdb/")) return PTV_FONTE_TMDB;
  if (strstr(u, "trakt.tv") || strstr(u, "nuvio.invalid/arte/trakt/")) return PTV_FONTE_TRAKT;
  if (strstr(u, "mzstatic.com") || strstr(u, "nuvio.invalid/arte/apple/")) return PTV_FONTE_APPLE;
  if (strstr(u, "fanart.tv") || strstr(u, "nuvio.invalid/arte/fanart/")) return PTV_FONTE_FANART;
  if (strstr(u, "kitsu.") || strstr(u, "anilist.co") || strstr(u, "nuvio.invalid/arte/anime/"))
    return PTV_FONTE_ANIME;
  return PTV_FONTE_CATALOGO;
}

int ptv_ajuste_da_fonte(int f, int diferente) {
  if (f < 1 || f > PTV_FONTE_FUNDO_MAX) return -1;
  // With other art, "TMDB" is already the other backdrop; the TMDB default has no adjustment value that the range covers. Without other art it is the opposite.
  if (f == PTV_FONTE_TMDB_OUTRO) return diferente ? PTV_FONTE_TMDB : -1;
  if (f == PTV_FONTE_TMDB && diferente) return -1;
  return f;
}

static int lenta(const PtvFonte *f, int h, int b) {
  int mh = ptv_fonte_ms(&f[h]), mb = ptv_fonte_ms(&f[b]);
  if (mb < 0) return 0;                  // base without a measurement: nothing to compare
  if (mh < 0) return f[h].falhas > 0;    // the highlight's one only failed
  return mh > 2 * mb && mh > 800;
}

int ptv_sugerir_destaque(const PtvFonte f[PTV_N_FONTES], int hero, int card,
                         int ajuste, int diferente, PtvSugestao *o) {
  int k, melhor = -1;
  if (!o) return 0;
  memset(o, 0, sizeof *o);
  if (!f || hero < 1 || hero > PTV_FONTE_FUNDO_MAX || card < 1 || card > PTV_FONTE_FUNDO_MAX) return 0;
  if (diferente) {
    int igual = hero == card || f[hero].iguais > 0;
    int devagar = !igual && lenta(f, hero, card);
    if (!igual && !devagar) return 0;
    for (k = 1; k <= PTV_FONTE_FUNDO_MAX; k++) {
      int aj = ptv_ajuste_da_fonte(k, 1);
      if (k == card || k == hero || aj < 0 || aj == ajuste) continue;
      if (ptv_fonte_ms(&f[k]) < 0 || f[k].iguais > 0 || lenta(f, k, card)) continue;
      if (melhor < 0 || ptv_fonte_ms(&f[k]) < ptv_fonte_ms(&f[melhor])) melhor = k;
    }
    o->base = card;
    o->motivo = igual ? PTV_MOTIVO_IGUAL : PTV_MOTIVO_LENTA;
    if (melhor > 0) { o->fonte = ptv_ajuste_da_fonte(melhor, 1); o->diferente = 1; o->alvo = melhor; }
    else if (devagar) { o->fonte = ajuste; o->diferente = 0; o->alvo = card; }
    else return 0;       // equal to the card and no real other: nothing to propose
  } else {
    if (ajuste <= 0) return 0;
    for (k = 1; k <= PTV_FONTE_FUNDO_MAX; k++) {
      int aj = ptv_ajuste_da_fonte(k, 0);
      if (aj < 0 || aj == ajuste || ptv_fonte_ms(&f[k]) < 0) continue;
      if (melhor < 0 || ptv_fonte_ms(&f[k]) < ptv_fonte_ms(&f[melhor])) melhor = k;
    }
    if (melhor < 0 || melhor == hero || !lenta(f, hero, melhor)) return 0;
    o->base = melhor; o->fonte = melhor; o->diferente = 0; o->alvo = melhor;
    o->motivo = PTV_MOTIVO_LENTA;
  }
  o->ativa = 1;
  o->lenta = hero;
  o->msLenta = ptv_fonte_ms(&f[hero]);
  o->msBase = ptv_fonte_ms(&f[o->base]);
  return 1;
}

static unsigned be16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned le16(const unsigned char *p) { return (unsigned)p[1] << 8 | p[0]; }
static unsigned le24(const unsigned char *p) { return (unsigned)p[2] << 16 | (unsigned)p[1] << 8 | p[0]; }

int ptv_dimensoes(const unsigned char *b, long n, int *w, int *h) {
  if (!b || !w || !h) return 0;
  *w = *h = 0;
  if (n >= 24 && !memcmp(b, "\x89PNG\r\n\x1a\n", 8)) {
    *w = (int)(be16(b + 16) << 16 | be16(b + 18));
    *h = (int)(be16(b + 20) << 16 | be16(b + 22));
    return 1;
  }
  if (n >= 10 && (!memcmp(b, "GIF87a", 6) || !memcmp(b, "GIF89a", 6))) {
    *w = (int)le16(b + 6); *h = (int)le16(b + 8);
    return 1;
  }
  if (n >= 30 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBP", 4)) {
    if (!memcmp(b + 12, "VP8 ", 4)) {
      *w = (int)(le16(b + 26) & 0x3fff); *h = (int)(le16(b + 28) & 0x3fff); return 1;
    }
    if (!memcmp(b + 12, "VP8L", 4) && n >= 25) {
      unsigned long v = (unsigned long)b[21] | (unsigned long)b[22] << 8 |
                        (unsigned long)b[23] << 16 | (unsigned long)b[24] << 24;
      *w = (int)(v & 0x3fff) + 1; *h = (int)((v >> 14) & 0x3fff) + 1; return 1;
    }
    if (!memcmp(b + 12, "VP8X", 4)) {
      *w = (int)le24(b + 24) + 1; *h = (int)le24(b + 27) + 1; return 1;
    }
    return 0;
  }
  if (n >= 4 && b[0] == 0xFF && b[1] == 0xD8) {
    long i = 2;
    while (i + 9 < n) {
      unsigned m, len;
      if (b[i] != 0xFF) { i++; continue; }
      m = b[i + 1];
      if (m == 0xFF) { i++; continue; }
      if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { i += 2; continue; }
      len = be16(b + i + 2);
      if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
        *h = (int)be16(b + i + 5); *w = (int)be16(b + i + 7);
        return 1;
      }
      if (len < 2) return 0;
      i += 2 + len;
    }
  }
  return 0;
}
