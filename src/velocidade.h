// PLAYBACK SPEED (#202): the list, the step and the arithmetic.
//
// Request: "I miss changing the video speed: 1.25x, 1.50x...". The line lives on the
// AUDIO sheet, right below Volume (faixas.c), with the same anatomy and the same gesture:
// LEFT/RIGHT change it at once, without OK.
//
// Six values and not a continuum: on the remote control each value is one press, and
// 0.75x to 2x in steps of 0.25 covers what the reference players offer (the Nuvio web app
// goes from 0.25x to 2x) without becoming a long list.
//
// The speed is of the PLAYBACK, not of the device: it goes back to 1x for each new title
// (faixas_reiniciar) and when the player is closed (the home trailer never inherits 1.5x).
//
// This module is pure state only (no SDL, no video): the backend applies it
// (video_velocidade, video.h) and the UI reads it. Values in HUNDREDTHS (150 = 1.5x) so as
// not to compare floats. Tests: tests/velocidade.c.
#ifndef NV_VELOCIDADE_H
#define NV_VELOCIDADE_H
#include <stddef.h>

#define VEL_NORMAL 100
#define VEL_N      6
extern const int VEL_LISTA[VEL_N];

// Index in the list of the value closest to `cent` (100 -> 1).
int vel_indice(int cent);
// The neighbour in the list, without wrapping at the ends (dir > 0 goes up, < 0 goes
// down). A value off the list moves from the nearest one.
int vel_passo(int cent, int dir);
// `segMidia` seconds of the file become how many clock seconds at `cent`: the island's
// "termina as" (ends at) and the next episode's countdown use this.
double vel_tempo_real(double segMidia, int cent);
// "0.75x", "1x", "1.25x", "1.5x", "2x": decimal point; whoever shows them goes through
// plrui_decimal (comma in the languages that write with a comma).
void vel_rotulo(char *b, size_t n, int cent);
// A linha unica do registro: "[player] velocidade 1.50x (plataforma ok)".
void vel_log(int cent, const char *estado);


// EFFECTIVE SPEED, MEASURED (#202, TCL TV 06/10). The backend saying "ok" proves nothing:
// with audio in passthrough ExoPlayer accepted 1.5x and the video kept at 1x (pipeline
// 49.8 -> 59.8 s in 10 s), and the subtitles, interpolated at 1.5x, were 525 ms early.
// Whoever decides the rate the rest of the app uses (subtitle clock, "termina as", next
// episode countdown) is this meter: how much the pipeline POSITION moved against the
// monotonic clock, in windows of VELMED_JANELA_S with only the video really playing (no
// pause, seek, buffering). Until confirmed, the effective speed stays the previous one.
#define VELMED_JANELA_S 5.0
enum { VELMED_NADA = 0, VELMED_CONFIRMOU, VELMED_NAO_ANDOU };
typedef struct {
  int pedida, efetiva;   // centesimos
  int medindo, uns;      // janela aberta; janelas seguidas medindo ~1x
  double t0, p0, tUlt, pUlt;
} VelMedidor;
void velmed_zerar(VelMedidor *m);               // pedida = efetiva = 100
void velmed_pedir(VelMedidor *m, int cent);     // a pessoa pediu `cent`
// On every frame. `valido` = 0 while paused, seeking, buffering or with no pipeline ready
// (this closes the window). Returns VELMED_CONFIRMOU when the measure matches the requested
// speed, VELMED_NAO_ANDOU when TWO consecutive windows measured 1x with another speed
// requested (the effective speed goes back to 100; the caller undoes the request). A
// measure that matches neither (stalled in the middle) does not count.
int  velmed_passo(VelMedidor *m, double agora, double pos, int valido);

#endif
