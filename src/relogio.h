#ifndef NV_RELOGIO_H
#define NV_RELOGIO_H

/* INTERPOLATED video clock (#92). The LG pipeline only reports the position in the
 * currentTime event, every ~200 ms (measured on the C9 on 23/09: 1732 intervals,
 * mean 200.9 ms, 197..247). Whoever draws at 60 frames per second and uses the last
 * number received moves in steps and, on average, is 100 ms behind.
 *
 * Each sample (position, monotonic instant when it arrived) gives an estimate of the
 * offset between the monotonic clock and the video's: off = pos - now.
 * The delivery delay only ADDS to the arrival instant, so the least delayed sample is
 * the one with the LARGEST off: the clock uses the maximum of the last samples. */

#define RELOGIO_AMOSTRAS 12

typedef struct {
  double off[RELOGIO_AMOSTRAS];
  int    n, prox;
  double ultPos, ultAgora;   // ultima amostra
  double saida;              // last value returned (so it does not go backwards)
  int    tocando, temAmostra;
  double taxa;               // #202: velocidade (1,5 = 1,5x); 0 = 1x
} Relogio;

void   relogio_zerar(Relogio *r);
/* Call every frame: posSeg is the pipeline's number (it may repeat), now
 * in monotonic seconds. A new sample is detected by the change in posSeg. */
void   relogio_amostra(Relogio *r, double posSeg, double agora, int tocando);
double relogio_ler(Relogio *r, double agora);
/* SPEED (#202). At 1.5x the video moves 1.5 s per second of the clock: with the
 * offset counted at 1x, between two samples the prediction moved too
 * slowly (at 2x, up to 200 ms behind), and at 0.75x the maximum of the old samples
 * pushed it up to the ceiling, ahead. With the rate, off = pos - now*rate. Changing the
 * rate zeroes the history (the old samples were taken at another rate). */
void   relogio_taxa(Relogio *r, double taxa);

#endif
