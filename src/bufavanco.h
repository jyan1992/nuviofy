// Buffer watchdog veto (app.c, tentarProximaFonteVOD): switching source on
// "buffering for 30 s" is only held back while the end of the buffer MOVES. The state
// is per source and per buffering episode: the key (fonteVODDesde) changes on every
// opening and `ms` goes back to zero when buffering restarts, so a new source never
// inherits the dead window of the previous one. Without progress of BUFAV_MIN_S within
// BUFAV_JANELA_MS, the source does not deliver: it releases the switch.
// Pure functions with no SDL: the test builds on the Mac (tests/bufavanco.sh).
#ifndef NV_BUFAVANCO_H
#define NV_BUFAVANCO_H

#define BUFAV_JANELA_MS 10000u
#define BUFAV_MIN_S 0.5

typedef struct { unsigned chave, ms, t0; double buf0; int armado; } BufAvanco;

// Edge of the buffer in seconds from what the player reports: position plus seconds
// ahead (VideoStats.bufferSeg, < 0 = unknown -> 0, no progress).
static inline double bufavanco_borda(double pos, double bufferSeg) {
  return bufferSeg >= 0.0 ? pos + bufferSeg : 0.0;
}

// 1 = holds the switch (buffer moved, or still inside the window); 0 = may switch.
static inline int bufavanco_segura(BufAvanco *s, unsigned chave, unsigned ms,
                                   unsigned agora, double fim) {
  if (!s->armado || s->chave != chave || ms < s->ms) {
    s->armado = 1; s->chave = chave; s->t0 = agora; s->buf0 = fim;
  }
  s->ms = ms;
  if (fim > s->buf0 + BUFAV_MIN_S) { s->t0 = agora; s->buf0 = fim; return 1; }
  return (unsigned)(agora - s->t0) < BUFAV_JANELA_MS;
}
#endif
