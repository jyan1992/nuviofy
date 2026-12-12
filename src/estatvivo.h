// LIVE PLAYER STATISTICS (Control centre > "Estatisticas", mockup stats-velocidade approved
// on 07/10): what the playback is doing NOW (speed, buffer, source, server, errors and
// frames), each number with its ORIGIN written beside it. This half is the ACCOUNTING, with
// no SDL, no network and no drawing: tests/estatvivo.sh holds the rule. The card lives in
// estatvivoui.c.
//
// THE ORIGIN NEVER LIES. Each target only delivers what its pipeline actually reports
// (video_estatisticas, video.h), and what is missing or ESTIMATED here gets the "Estimada"
// badge, or stays "Sem dado":
//   Android  speed MEASURED (socket bytes), buffer in seconds, connections, final server,
//            1st byte and lost frames: all "Medido".
//   webOS    buffer in seconds "Medido"; speed ESTIMATED from the rate at which the buffer
//            fills (seconds of video downloaded per second x the file's rate); server "Do
//            link"; frames "Sem dado".
//   Samsung  buffer "So em %"; speed ESTIMATED from the playback rate (the TV gives neither
//            bytes nor seconds of buffer); server "Do link"; frames "Sem dado".
// Errors and reconnections come from the app itself (video_reconectando/video_falhou):
// "Medido" on all of them.
//
// COST: one sample per second (ev_amostra), reads and a sum only; the history is a ring of
// EV_HIST integers.
#ifndef NV_ESTATVIVO_H
#define NV_ESTATVIVO_H
#include "video.h"
#include <stddef.h>

#define EV_HIST 40   // pontos da linha de velocidade: os ultimos 40 s

typedef enum {
  EVO_SEM = 0,     // "Sem dado"
  EVO_MEDIDO,      // "Medido"
  EVO_ESTIMADA,    // "Estimada"
  EVO_SO_PCT,      // "So em %"
  EVO_ADDON,       // "Do add-on"
  EVO_LINK         // "Do link"
} EvOrigem;

// The label of each origin's badge, in Portuguese (the screen goes through i18n).
const char *ev_origem_rotulo(EvOrigem o);

// What the app knows THIS second. `taxaKbps` is the file's average rate from what the add-on
// declares (size / duration), 0 without it: it is what converts "seconds of video" into bits
// in the estimate.
typedef struct {
  VideoStats vs;
  double pos;          // posicao, s
  int tocando;         // tocando de fato (nem pausado nem parado no buffer)
  int bufferando;      // parado esperando dados
  int reconectando;    // video_reconectando() != 0
  int falhou;          // video_falhou()
  int taxaKbps;
} EvEntrada;

typedef struct {
  // SPEED. kbps -1 = no number (nothing measured or estimable).
  int kbps, velOrigem;
  int picoKbps, mediaKbps;
  int hist[EV_HIST], nHist;          // hist[nHist-1] e o mais novo
  // BUFFER. bufSeg < 0 = there are no seconds; bufPct < 0 = there is no percentage; bufMb < 0
  // = no file rate to convert with.
  double bufSeg, bufMb, bufAlvo;
  int bufPct, bufOrigem;
  // CONEXOES E SERVIDOR.
  int conexoes, primeiroByteMs, servOrigem;
  char host[96];
  // ERRORS AND RECONNECTIONS (from the app). reconHora/reconMin: the time of the last one.
  int erros, reconexoes, reconHora, reconMin;
  // QUADROS.
  long long perdidos, quadros;
  int quadrosOrigem;
  // Interno: a amostra anterior.
  unsigned tUlt;
  long long bytesUlt;
  double avancoUlt, posUlt;
  int temUlt, estavaRecon, estavaFalhou;
  long long somaKbps;
  int nMedia;
} EvEstado;

void ev_zerar(EvEstado *e);
// One sample; call it ~1x/s with the monotonic clock in ms. `hora`/`minuto` are the wall
// clock's, for "1 reconexao as 21:12" (1 reconnection at 21:12).
void ev_amostra(EvEstado *e, unsigned agoraMs, const EvEntrada *in, int hora, int minuto);

// The file's average rate in kbps, from its declared size and duration; 0 if either is missing.
int ev_taxa_arquivo(unsigned long long bytes, long tamanhoMB, double duracaoS);

// "42,8" (one decimal place below 100), "412" from 100 up. `sep` is ',' or '.'.
void ev_fmt_mbps(char *dst, size_t n, int kbps, char sep);
// "0,01" — porcentagem de quadros perdidos com duas casas.
void ev_fmt_pct2(char *dst, size_t n, long long parte, long long todo, char sep);
// "41 280": thousands with a plain space (every embedded font has the glyph).
void ev_fmt_milhar(char *dst, size_t n, long long v);

#endif
