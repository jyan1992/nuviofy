// CH+ HELD x CH+ TAPPED (central.h). Pure arithmetic, no SDL: the test
// (tests/chsegura.sh) feeds times by hand.
//
// THE PROBLEM. A short tap on CH+ already has an owner (Salvos/island on the LG, Samsung and
// Android; zap with the channel on screen) and holding it starts opening the Central de
// controle. You can only know which of the two AFTER: the short tap waits for the
// key to come up (or for silence, with no KEYUP) and is redelivered late.
//
// WHAT EACH CONTROL SENDS (what is known, not what is assumed):
//  - a held key arrives as SEPARATE KEYDOWNs, repeat=0 (app.c, #11);
//  - Android: KEYUP on release (dispatchKeyEvent passes ACTION_UP on);
//  - .tpk: the .NET host passes Down and Up on (Program.cs, Tecla);
//  - .wgt: tizen-shell.html passes keydown and keyup from the 427 on as F7;
//  - LG: BACK arrives with KEYDOWN and KEYUP "almost together" even when held (main.c).
//    If CH+ does the same, the immediate KEYUP must not count as a release.
//
// THE RULE:
//  - held = CHS_SEGURAR_MS from the first KEYDOWN without release, counted
//    by the repeated KEYDOWNs OR, where a real KEYUP has already been seen in this
//    session, by the clock;
//  - a KEYUP within CHS_FANTASMA_MS of the KEYDOWN, before any real KEYUP, is the LG's
//    "almost together" pair: ignored. Without a valid KEYUP the short tap
//    comes out through silence (CHS_SILENCIO_MS with no new KEYDOWN);
//  - a KEYDOWN that arrives up to CHS_EMENDA_MS after a KEYUP is the same key
//    (repeat in Up/Down pairs from X11/EFL), not a new tap.
#ifndef NV_CHSEGURA_H
#define NV_CHSEGURA_H

#define CHS_SEGURAR_MS  600u
#define CHS_ATRASO_MS   300u   // dead zone: no progress drawn, a click shows nothing
#define CHS_EMENDA_MS    90u
#define CHS_FANTASMA_MS  35u
#define CHS_SILENCIO_MS 450u
#define CHS_ESQUECER_MS 5000u   // segurado sem KEYUP nem KEYDOWN: solta

enum { CHS_NADA = 0, CHS_CURTO = 1, CHS_LONGO = 2 };
enum { CHS_LIVRE = 0, CHS_APERTADO = 1, CHS_SEGURADO = 2 };

typedef struct {
  int estado;        // CHS_LIVRE / _APERTADO / _SEGURADO
  unsigned t0;       // primeiro KEYDOWN do gesto
  unsigned tUlt;     // ultimo KEYDOWN
  unsigned tSolta;   // KEYUP valido
  int solto;         // a valid KEYUP came after the last KEYDOWN
  int viuSolta;      // session has already seen a real KEYUP of this key
} ChSegura;

// Each one returns CHS_NADA, CHS_CURTO (redeliver the tap) or CHS_LONGO (open).
int chs_desce(ChSegura *s, unsigned t);
int chs_sobe(ChSegura *s, unsigned t);
int chs_quadro(ChSegura *s, unsigned t);
// 1 while the gesture is in progress: the CH+ is swallowed.
int chs_ocupado(const ChSegura *s);

#endif
