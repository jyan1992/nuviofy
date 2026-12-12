// Probe of the MKV header that failed (0 tracks read / Range refused).
// Measured on the C9 (DV remux at 108 Mbps): the single probe fired 2 s into the
// buffering, the TV spent ~10 s unable to open any connection (curl 28 even for the
// subtitles), the probe read 0 tracks and DV was never tried again on that source:
// it played HDR10. A minute later the network was normal. A probe failure is not
// "not an MKV": it retries with increasing waits and only gives up after
// NV_DVSONDA_MAX failures. The decision is pure; whoever schedules reads the clock and video.c.
#ifndef NV_VIDEO_DVRETRY_H
#define NV_VIDEO_DVRETRY_H

#define NV_DVSONDA_MAX 3

typedef struct { int falhas; int desistiu; } NvDvSonda;

// Wait (ms) before the new attempt n (1-based): 3 s, 8 s, 20 s.
static inline unsigned nv_dvsonda_espera_ms(int n) {
  return n <= 1 ? 3000u : n == 2 ? 8000u : 20000u;
}

// Records a failure. Returns the wait until the next attempt, or 0 if exhausted
// (gave up = 1: the source stays on the native player, as before). `*tentativa`
// receives the number of the new attempt (1..NV_DVSONDA_MAX) for the log.
static inline unsigned nv_dvsonda_falhou(NvDvSonda *s, int *tentativa) {
  if (s->falhas >= NV_DVSONDA_MAX) { s->desistiu = 1; return 0; }
  s->falhas++;
  if (tentativa) *tentativa = s->falhas;
  return nv_dvsonda_espera_ms(s->falhas);
}

// Can it fire now? Only with the deadline expired AND out of buffering: firing during
// buffering is exactly what dropped the TV's connections.
static inline int nv_dvsonda_pronta(int prazoVencido, int bufferando) {
  return prazoVencido && !bufferando;
}

static inline void nv_dvsonda_zerar(NvDvSonda *s) { s->falhas = 0; s->desistiu = 0; }

// .mp4 file URL (the path, without query or fragment): MP4 has no Matroska Tracks. Covers the
// IMDb trailer, played without video_definir_mp4 being called (C9: the probe and the retry
// fired on it in the background).
static inline int nv_url_e_mp4(const char *u) {
  size_t n = 0;
  if (!u) return 0;
  while (u[n] && u[n] != '?' && u[n] != '#') n++;
  return n >= 4 && (u[n-4] == '.') && (u[n-3] | 32) == 'm' && (u[n-2] | 32) == 'p' && u[n-1] == '4';
}

#endif
