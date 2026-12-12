// LIVE CHANNEL LOCK WATCHDOG (#302), common to the four platforms.
//
// The measured case (log 45605, .tpk 6.5, Xtream provider with continuous TS): the channel
// plays ~25-30 s, the connection possibly closes, Tizen.Multimedia.Player reports
// PlaybackCompleted (event 4) and stays stopped. None of that is an error nor
// buffering, so the channel watchdog of app.c (failed / buffering > 12 s /
// opening deadline) never fired: the picture froze forever and only
// changing channel unlocked it. In the report, other players keep playback going.
//
// Rule: a channel that HAS played and then (a) ended, (b) its position does not move for
// NV_LS_PARADO_MS, or (c) is buffering for NV_LS_PARADO_MS, is reopened (the SAME
// source), up to NV_LS_MAX times with increasing waits. The person's pause
// never counts. After playing for NV_LS_FIRME_MS following a reopening, the
// counter goes back to zero (a provider that cuts every 30 s reconnects forever, as the other apps do). Exhausted: the caller falls back to the usual path
// (next source, error card).
// On TPK, the first EOF after delivering video reopens without a wait. Another
// EOF before NV_LS_FIRME_MS uses up the limit, so that a short clip does not spin.
//
// SOURCE THAT DRIED UP BEFORE THE PICTURE FREEZES (HLS StallGuard, plx item 8).
// Where the end of the buffer is known (webOS), a buffer that DOES NOT GROW for
// NV_LS_SEMDADO_MS with only NV_LS_RESERVA_S of reserve ahead proves that the
// source stopped sending segments: the position still moves, but it is going to stop. It reopens
// now, with the picture still running, instead of waiting another NV_LS_PARADO_MS of
// frozen frame. The deadline is longer than a segment (6-10 s) so that the channel at the
// "live edge", which only gets a new segment every segment duration, does not trigger.
// Unknown end of buffer (0): the guard does not arm. Android reports the buffer
// for diagnosis, but lets Media3 reach buffering/error before reopening.
//
// Pure functions only and no SDL: the test compiles on the Mac (tests/livestall.sh).
#ifndef NV_LIVESTALL_H
#define NV_LIVESTALL_H

#include <string.h>

#define NV_LS_PARADO_MS 8000u
#define NV_LS_FIRME_MS  20000u
#define NV_LS_MAX       4
#define NV_LS_SEMDADO_MS 15000u   // buffer not growing, short reserve: source dried up
#define NV_LS_RESERVA_S  2.0      // "reserva curta" (s a frente da posicao)

typedef struct {
  double   pos;        // ultima posicao vista
  unsigned movEm;      // when the position last moved (ms)
  unsigned movDesde;   // when it started moving without stopping (0 = stopped)
  double   fim;        // maior fim de buffer visto (s)
  unsigned fimEm;      // when the end of the buffer last grew (ms)
  int      andou;      // a posicao andou nesta abertura (arma o vigia)
  int      tentativa;  // reaberturas usadas nesta queda
  int      eofGratis;  // TPK: the immediate reopening for this drop has already been used
  int      pendente;   // esperando o prazo da reabertura
  int      fonteSeca;  // scheduled only for a dried-up source, cancellable if it comes back
  int      bufferParado; // buffering armou a tentativa; READY pode cancela-la
  unsigned quando;     // instante (ms) da reabertura
} NvLiveStall;

enum { NV_LS_NADA = 0, NV_LS_AGENDOU, NV_LS_ESPERA, NV_LS_REABRIR, NV_LS_DESISTIR };

static inline void nv_ls_zerar(NvLiveStall *s) { memset(s, 0, sizeof *s); }

static inline unsigned nv_ls_espera_ms(int n) {
  return n <= 1 ? 1000u : n == 2 ? 3000u : n == 3 ? 6000u : 10000u;
}

// Depois de reabrir: nova abertura, vigia desarmado ate a posicao andar de novo.
static inline void nv_ls_reaberto(NvLiveStall *s, unsigned agora) {
  s->pos = 0.0; s->movEm = agora; s->movDesde = 0; s->andou = 0; s->pendente = 0; s->fonteSeca = 0; s->bufferParado = 0;
  s->fim = 0.0; s->fimEm = agora;
}

// Call per frame with the channel open. `pronto`: the pipeline has loaded. `pausado`:
// the PERSON's pause. `terminou`: end of stream from the platform. `bufMs`: for how long
// it has been buffering. Returns NV_LS_*; NV_LS_REABRIR asks to reopen the source and
// the caller answers with nv_ls_reaberto. `fimBuf`: how far the buffer covers (s,
// video_buffer_fim; 0 = unknown).
// HLS can take longer than the fixed watchdog to finish one segment. Allow
// three target durations while buffering, bounded even for malformed metadata.
static inline unsigned nv_ls_buffer_prazo(unsigned segmentoMs) {
  if (!segmentoMs) return NV_LS_PARADO_MS;
  if (segmentoMs >= 20000u) return 60000u;
  return segmentoMs > 10000u ? segmentoMs * 3u : 30000u;
}

static inline int nv_ls_passo_buf_prazo(NvLiveStall *s, unsigned agora, double pos, int pronto,
                                  int pausado, int terminou, unsigned bufMs, double fimBuf,
                                  unsigned prazoBuffer) {
  unsigned prazo = bufMs && prazoBuffer > NV_LS_PARADO_MS ? prazoBuffer : NV_LS_PARADO_MS;
  if (prazo > 60000u) prazo = 60000u;
  int parado, seco = 0;
  if (pausado) {                       // the person's pause: nothing counts, the clock restarts
    s->movEm = agora; s->movDesde = 0; s->pos = pos; s->fimEm = agora;
    return s->pendente ? NV_LS_ESPERA : NV_LS_NADA;
  }
  if (fimBuf > 0.5 && (fimBuf > s->fim + 0.05 || fimBuf < s->fim - 1.0 || !s->fim)) {
    s->fim = fimBuf; s->fimEm = agora;   // cresceu (ou o buffer recomecou)
  }
  if (s->pendente) {
    // The window may move during the backoff. Rebase does not prove progress.
    if (pronto && pos < s->pos - 0.05) s->pos = pos;
    int recuperou = pronto && !terminou && !bufMs && !s->fonteSeca &&
      (s->bufferParado || pos > s->pos + 0.05);
    // READY after buffering or real progress cancels BEFORE the deadline. Data
    // arriving is only enough for a dried-up source, never for a stopped decoder or EOF.
    int dadosVoltaram = s->fonteSeca && s->fim > 0.5 &&
      (unsigned)(agora - s->fimEm) < NV_LS_SEMDADO_MS;
    if (recuperou || dadosVoltaram) {
      s->pendente = 0; s->tentativa--; s->fonteSeca = 0; s->bufferParado = 0;
      if (recuperou) { s->pos = pos; s->movEm = agora; s->movDesde = 0; }
    } else return (int)(agora - s->quando) < 0 ? NV_LS_ESPERA : NV_LS_REABRIR;
  }
#ifdef NV_TPK
  // #302: the first EOF with video is continuity of a live stream, not end of file.
  // If the new opening dies before it becomes stable, it starts using up the limit.
  if (pronto && terminou && (s->andou || pos > 0.05)) {
    if (!s->eofGratis) { s->eofGratis = 1; return NV_LS_REABRIR; }
    if (s->tentativa >= NV_LS_MAX) return NV_LS_DESISTIR;
    s->tentativa++;
    return NV_LS_REABRIR;
  }
#endif
#ifndef NV_ANDROID
  // Media3 can still be playing or loading the next HLS segment with a low
  // reserve. Reporting its buffer must not enable this proactive reopen rule.
  // Android retains the actual freeze, buffering, EOF and error recovery paths.
  if (pronto && s->andou && s->fim > 0.5 && pos <= s->fim &&
      s->fim - pos <= NV_LS_RESERVA_S && (unsigned)(agora - s->fimEm) >= NV_LS_SEMDADO_MS)
    seco = 1;
#endif
  // A sliding live window (or a seek) changes the position's origin. Rebase
  // the comparison, but only subsequent FORWARD motion can refresh movEm.
  // A backward clock alone must not hide a genuinely frozen stream.
  if (pronto && pos < s->pos - 0.05) s->pos = pos;
  if (pronto && pos > s->pos + 0.05) {
    if (!s->movDesde) s->movDesde = agora;
    s->pos = pos; s->movEm = agora; s->andou = 1;
    if ((s->tentativa || s->eofGratis) && (unsigned)(agora - s->movDesde) >= NV_LS_FIRME_MS) {
      s->tentativa = 0; s->eofGratis = 0;
    }
    if (!seco) return NV_LS_NADA;
  }
  if (!pronto) return NV_LS_NADA;      // abrindo: quem vigia e o prazo de abertura
  // A deliberate HLS buffering wait is timed by bufMs, not by the last
  // position sample. READY then gets a fresh frozen-decoder window even if
  // its first position sample has not advanced yet.
  if (bufMs && prazo > NV_LS_PARADO_MS && !terminou) {
    s->movEm = agora; s->movDesde = 0;
  }
  parado = terminou ||
           (s->andou && (unsigned)(agora - s->movEm) >= prazo) ||
           (s->andou && bufMs >= prazo);
  if (!parado && !seco) return NV_LS_NADA;
  s->movDesde = 0;
  if (s->tentativa >= NV_LS_MAX) return NV_LS_DESISTIR;
  s->tentativa++;
  s->pendente = 1;
  s->fonteSeca = seco && !parado;
  s->bufferParado = !terminou && bufMs >= prazo;
  s->quando = agora + nv_ls_espera_ms(s->tentativa);
  return NV_LS_AGENDOU;
}

static inline int nv_ls_passo_buf(NvLiveStall *s, unsigned agora, double pos, int pronto,
                                  int pausado, int terminou, unsigned bufMs, double fimBuf) {
  return nv_ls_passo_buf_prazo(s, agora, pos, pronto, pausado, terminou, bufMs, fimBuf, NV_LS_PARADO_MS);
}

static inline int nv_ls_passo(NvLiveStall *s, unsigned agora, double pos, int pronto,
                              int pausado, int terminou, unsigned bufMs) {
  return nv_ls_passo_buf(s, agora, pos, pronto, pausado, terminou, bufMs, 0.0);
}

#endif
