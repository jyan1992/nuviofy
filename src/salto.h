// Rule for the HELD SEEK (left/right arrows of the player), with no SDL or global state so it can be tested with a simulated key stream.
//
// WHAT WAS WRONG: the step grew with key REPEAT. The C9 remote repeats about every ~100 ms, so at 0.6 s each repeat already worth 30 s and at
// 2.6 s it worth 120 s: ~20 minutes per second. "As vezes voce quer pular so um pedacinho e ele ja voa pro final" (sometimes you want to skip
// just a little bit and it already flies to the end). And the repeat rate changes between TVs and remotes (Samsung, Android), so the same gesture
// gave different distances.
//
// NOW THE CLOCK DECIDES, not the key count:
//  - the step comes from the TIME since the first key of the burst;
//  - at most one step every SALTO_INTERVALO_MS; extra repeats between two steps are IGNORED (they do not accumulate). 100 ms or 40 ms of repeat
//    give the same distance.
// A single tap is still exactly 10 s.
#ifndef NUVIO_SALTO_H
#define NUVIO_SALTO_H

#define SALTO_SEG           10.0f
#define SALTO_INTERVALO_MS  300u     // ~3 passos por segundo, qualquer repeticao
#define SALTO_T1_MS        1500u     // up to here: 10 s per step (the tap and the first lap)
// RAMP PROPORTIONAL TO THE DURATION (#340). After T1 the speed (seconds of media per second held) rises linearly from V0 (the pace of 10 s every
// 300 ms) up to DURACAO/SALTO_VMAX_DIV, over SALTO_RAMPA_MS. Crossing the whole file takes ~9-11 s for 20 min, 2 h or 3 h; before, it was 120 s
// per step at the ceiling, that is, ~7 min of pressing on a 2 h film.
#define SALTO_RAMPA_MS     3000u
#define SALTO_VMAX_DIV     7.0f
#define SALTO_V0           (SALTO_SEG * 1000.0f / SALTO_INTERVALO_MS)

// Step (seconds) for whoever has the key held for `heldMs` on media of `duracaoSeg`. Pure function: the player only adds, and the clamp [0,dur] comes from it.
static inline float salto_passo(unsigned heldMs, float duracaoSeg) {
  float vmax = duracaoSeg > 0.0f ? duracaoSeg / SALTO_VMAX_DIV : 0.0f;
  if (heldMs < SALTO_T1_MS || vmax <= SALTO_V0) return SALTO_SEG;
  float f = (float)(heldMs - SALTO_T1_MS) / (float)SALTO_RAMPA_MS;
  if (f > 1.0f) f = 1.0f;
  float v = SALTO_V0 + (vmax - SALTO_V0) * f;
  float p = v * SALTO_INTERVALO_MS / 1000.0f;
  return p < SALTO_SEG ? SALTO_SEG : p;
}

// BURST STATE and the rule for who is a tap and who is a held key.
//
// A LOOSE TAP is never lost: each new KEYDOWN applies 10 s right away and does NOT start the ramp - five quick taps are +50 s. Only the REPEAT of a held
// key goes through the SALTO_INTERVALO_MS limit and the time ramp.
//
// How to know it is a repeat, if each platform delivers it differently: the SDL keyboard marks key.repeat; the TV firmware sends the held key as
// SEPARATE KEYDOWNs with repeat=0 (the same observation as app.c, issue #11), and the Tizen shell still dispatches a keydown+keyup pair per key, so
// "keydown without keyup" is no criterion. What is left is the CLOCK: control repeat comes at ~100 ms (SDL keyboard, ~30 ms); the fastest tap of a hand,
// ~150 ms. So a keydown less than SALTO_REP_MS after the previous one is a repeat. Below SALTO_REP_MIN_MS (two events in the same frame) there is no hand
// nor remote: they are two taps delivered together, and both count.
#define SALTO_REP_MS      130u
#define SALTO_REP_MIN_MS   20u

typedef struct { unsigned inicio, ultimaTecla, ultimoPasso; int rep; } SaltoEst;

// `novo`: new burst (first key, or the direction changed). `flagRepeat`: the SDL key.repeat. Returns the step in seconds (0 = ignore the repeat).
static inline float salto_tecla(SaltoEst *st, int novo, int flagRepeat,
                                unsigned agoraMs, float duracaoSeg) {
  unsigned gap = agoraMs - st->ultimaTecla;
  int rep = !novo && (flagRepeat || (gap >= SALTO_REP_MIN_MS && gap <= SALTO_REP_MS));
  st->ultimaTecla = agoraMs;
  st->rep = rep;
  if (!rep) {                       // toque: 10 s agora, rampa recomeca
    st->inicio = agoraMs; st->ultimoPasso = agoraMs;
    return SALTO_SEG;
  }
  if (agoraMs - st->ultimoPasso < SALTO_INTERVALO_MS) return 0.0f;
  st->ultimoPasso = agoraMs;
  return salto_passo(agoraMs - st->inicio, duracaoSeg);
}


// WHEN THE SEEK ENDS (#235). The seek is already "choose and then confirm": video paused, only the bar moves, ONE search at the end, OK confirms
// right away. What was missing was the waiting time: 420 ms did not give room to look at the Seekr thumbnail and hit the point ("1 s of delay before
// applying"). With Seekr on the waiting time is 2.5 s (Casa); without a thumbnail there is nothing to look at and the 420 ms stay, so the film
// plays again soon after a single tap.
#define SALTO_FIM_MS        420u
#define SALTO_FIM_SEEKR_MS 2500u   // Casa 01/12: 1 s vanished before there was time to go back
static inline unsigned salto_fim_ms(int seekrLigado) {
  return seekrLigado ? SALTO_FIM_SEEKR_MS : SALTO_FIM_MS;
}


// CONTINUOUS SEEK (2.0.3). The discrete step (10 s ... 5 min every 300 ms) made the position move in jumps: the bar (spring) stopped between two steps,
// and the written time and the Seekr thumbnail, which read the raw position, jumped the whole step at once. The average speed does not change (V0 = 10 s
// / 300 ms, and the ramp of salto_passo), but the key REPEAT now only keeps the seek alive and the position moves a little per frame: salto_quadro().
// The tap (rep == 0) still adds 10 s right away: salto_tecla returns the step and the player only applies it when `st->rep == 0`.
#define SALTO_VIVO_MS 260u   // if there is no key for longer than that, the seek stops

// Speed (media seconds per real second) of whoever has the key held for `heldMs`.
static inline float salto_vel(unsigned heldMs, float duracaoSeg) {
  return salto_passo(heldMs, duracaoSeg) * 1000.0f / SALTO_INTERVALO_MS;
}

// How far the position moves in this frame (seconds, already with the sign of `dir`).
static inline float salto_quadro(const SaltoEst *st, int dir, unsigned agoraMs,
                                 float dt, float duracaoSeg) {
  if (!st->rep || agoraMs - st->ultimaTecla > SALTO_VIVO_MS || dt <= 0.0f) return 0.0f;
  if (dt > 0.05f) dt = 0.05f;
  return dir * salto_vel(agoraMs - st->inicio, duracaoSeg) * dt;
}

#endif
