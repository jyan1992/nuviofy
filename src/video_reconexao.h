// RECONNECTION WHEN THE NETWORK DROPS IN THE MIDDLE OF PLAYBACK.
//
// Before this, any pipeline error with the video already playing became
// `falhou` on the spot: the TV's Wi-Fi blinked in the middle of the episode and the player fell
// to the error screen (or the automatic source switch changed the link), even with the
// source perfectly fine. The only drop that recovered was the "dead pipeline"
// of webOS (video.c, `recuperando`).
//
// The rule: a network/stream error AFTER playback has started reloads the
// SAME URL, at the SAME position, with the same tracks, up to NV_RECON_MAX times,
// with the waits of nv_recon_espera_ms. Only after that `falhou`. The
// first prepare is left out: there, the automatic source switch decides.
//
// The three targets (video.c, video_tpk.c, video_tizen.c) use this same machine;
// each one only translates ITS network error and does the reload in ITS way. Everything
// runs on the main thread (video_bombear): the pipeline events arrive from
// other threads and only take note.
//
// Pure functions and no SDL, so that the test compiles on the Mac (tests/reconexao.sh).
#ifndef NV_VIDEO_RECONEXAO_H
#define NV_VIDEO_RECONEXAO_H

#include <string.h>

// Casa (17/12/2026): 7 attempts instead of 3 (see nv_recon_espera_ms).
#define NV_RECON_MAX 7
#define NV_RECON_MAX_TXT "7"   // the same number, for the fixed log strings of video.c/video_tizen.c
#define NV_RECON_PRAZO_MS 30000u
// How far playback has to move, beyond the point where it dropped, for the drop
// to count as overcome. Without this margin a reload that opens and drops again
// right after would reset the counter each time, and a dead network would become an
// endless loop of "reconnecting".
#define NV_RECON_FIRME_SEG 10.0

typedef struct {
  int      tentativa;  // tentativas usadas nesta queda (0 = nenhuma queda)
  int      pendente;   // 1 = esperando o prazo para recarregar
  int      esgotou;    // 1 = as NV_RECON_MAX foram e nao voltou: desistir
  unsigned quando;     // instante (ms) do proximo recarregar
  unsigned abriu;      // last reopen; bounded even without a backend error
  double   alvo;       // position (s) where it dropped: where the reload resumes
} NvReconexao;

static inline void nv_recon_zerar(NvReconexao *r) { memset(r, 0, sizeof *r); }

// Wait before attempt n (1..NV_RECON_MAX).
// Casa (17/12/2026): 0, 0, 500, 1500, 4000, 8000, 15000 ms (29 s of waiting in all) instead of
// 3 s, 10 s, 25 s. Most drops on the Mi Box are a Wi-Fi blink or a CDN connection that closed, and
// they come back on the very next request: 3 s of frozen picture for the first one was the visible
// part. The later waits stay long so that a Wi-Fi gap of 10-20 s still recovers instead of ending
// in `falhou` (the first version, 0..4000 ms, gave up after about 8 s).
// The 404/410 of an expired debrid link (B13, video_android.c) skips this count entirely.
// Behaviour learned from Debrid Stream (studied with the author's permission), code our own.
static inline unsigned nv_recon_espera_ms(int n) {
  static const unsigned espera[NV_RECON_MAX] = {0u, 0u, 500u, 1500u, 4000u, 8000u, 15000u};
  if (n < 1) n = 1;
  if (n > NV_RECON_MAX) n = NV_RECON_MAX;
  return espera[n - 1];
}

// There was an error. `ehRede` says whether the error is of the network/stream class. Returns 1 =
// reconnection scheduled (or already scheduled), 0 = give up (falhou).
//
// An error that arrives DURING a drop (the reload did not open) counts as the
// next attempt whatever its class: with the network down, the open fails with
// whatever error the firmware wants.
static inline int nv_recon_erro(NvReconexao *r, int ehRede, unsigned agora, double pos) {
  if (r->esgotou) return 0;
  if (r->pendente) return 1;
  if (!r->tentativa) {
    if (!ehRede) return 0;
    r->alvo = pos;
  }
  if (r->tentativa >= NV_RECON_MAX) { r->esgotou = 1; return 0; }
  r->tentativa++;
  r->pendente = 1;
  r->quando = agora + nv_recon_espera_ms(r->tentativa);
  return 1;
}

// Call per frame: 1 ONCE when the wait has expired (whoever calls reloads).
static inline int nv_recon_vencida(NvReconexao *r, unsigned agora) {
  if (!r->pendente || (int)(agora - r->quando) < 0) return 0;
  r->pendente = 0;
  r->abriu = agora;
  return 1;
}

// A backend that never reports READY/error must still consume its retry.
static inline int nv_recon_expirou(const NvReconexao *r, unsigned agora) {
  return r->tentativa && !r->pendente && !r->esgotou &&
         agora - r->abriu >= NV_RECON_PRAZO_MS;
}

// Current position of playback. When it has moved NV_RECON_FIRME_SEG past the point of the
// drop, the drop is overcome: the next one starts again from the first attempt.
static inline void nv_recon_progresso(NvReconexao *r, double pos) {
  if (!r->tentativa || r->pendente || r->esgotou) return;
  if (pos >= r->alvo + NV_RECON_FIRME_SEG) r->tentativa = 0;
}

// 1 while a drop is in progress (waiting or reloading).
static inline int nv_recon_ativa(const NvReconexao *r) {
  return r->tentativa > 0 && !r->esgotou;
}

// --- classe do erro, por alvo -------------------------------------------------

static inline int nv_recon_tem(const char *t, const char *agulha) {
  size_t n = strlen(agulha);
  for (; t && *t; t++) {
    size_t i;
    for (i = 0; i < n; i++) {
      char a = t[i], b = agulha[i];
      if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
      if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
      if (a != b) break;
    }
    if (i == n) return 1;
  }
  return 0;
}

// webOS (uMS). The repository has NO MEASURED network code: the errors seen
// with the video already running are the generic 100 "Playing error" and the "server
// error:40403" from the server. So the rule works by EXCLUSION: the 2xx family
// is what the FILE itself decides (200 audio, 201/203 codec and format, 210
// subtitle), and reloading only repeats the refusal; the rest, with playback already
// running, is treated as a source that stopped delivering.
// ONLY THE MEASURED CODES (LG logs, 30/09, ~22 thousand error events): 300
// "Network Error" and the 4xxxx family "server error:40400/40403" from the media
// server. Everything else (100 "Playing error", 203 "AV Type Not Founded",
// 204 "Fail To Demultiplex", 700 "seek Failure", 600...) is a defect of the SOURCE or
// the pipeline: reloading the same URL three times would only delay the automatic
// source switch by ~38 s. The first version counted every code outside 2xx.
static inline int nv_recon_rede_ums(double codigo) {
  return codigo == 300 || (codigo >= 40000 && codigo < 50000);
}

// .tpk (Tizen.Multimedia.Player of the .NET host). The host logs "erro " + e.Error
// before event 5 (tizen-tpk/Video.cs), and the event carries (int)e.Error.
// PLAYER_ERROR_CONNECTION_FAILED = (TIZEN_ERROR_PLAYER | 0x20) | 0x06, with
// TIZEN_ERROR_PLAYER = -0x01940000: 0xFE6C0026 as an int.
#define NV_RECON_TPK_CONNECTION_FAILED ((int)0xFE6C0026u)
static inline int nv_recon_rede_tpk(int codigo, const char *linhaHost) {
  if (codigo == NV_RECON_TPK_CONNECTION_FAILED) return 1;
  return linhaHost && nv_recon_tem(linhaHost, "ConnectionFailed");
}

// .wgt (AVPlay): o onerror entrega o nome do erro, ex.
// "PLAYER_ERROR_CONNECTION_FAILED".
static inline int nv_recon_rede_avplay(const char *texto) {
  return texto && (nv_recon_tem(texto, "CONNECTION_FAILED") ||
                   nv_recon_tem(texto, "NETWORK") ||
                   nv_recon_tem(texto, "TIMEOUT") ||
                   nv_recon_tem(texto, "TIMED_OUT"));
}

#endif
