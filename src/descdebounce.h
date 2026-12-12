// Debounce of the Home rebuilds (discovery). Measured (2.0.2, 3 people with ~579 collections): up
// to 29 rounds in 2 min, each one condemned by the next ("montagem interrompida ... recomecando ja"),
// the home never settled and fell to 35-40 fps. Rule: at most ONE new round every NV_DESC_MIN_MS;
// requests within the interval become ONE scheduling (coalesced) and do not condemn the round in flight.
#ifndef NV_DESCDEBOUNCE_H
#define NV_DESCDEBOUNCE_H

// Assembly tests from before the debounce compile with -DNV_DESC_MIN_MS=0ull (old behaviour, no
// wait); the rule itself is checked in descdebounce.c.
#ifndef NV_DESC_MIN_MS
#define NV_DESC_MIN_MS 10000ull
#endif

typedef struct {
  unsigned long long inicio;   // when the last round started
  int iniciou;                 // there was already some round
  int adiado;                  // ha um inicio agendado
} NvDescDeb;

// Can a round in flight be condemned by a new request? Only if the minimum has already passed.
static inline int nv_desc_pode_condenar(const NvDescDeb *d, unsigned long long agora) {
  return !d->iniciou || agora - d->inicio >= NV_DESC_MIN_MS;
}

// Request to start. 0 = start now; >0 = schedule for this many ms from now (marks postponed);
// -1 = there is already a scheduling, this request was coalesced.
static inline long nv_desc_pedido(NvDescDeb *d, unsigned long long agora) {
  unsigned long long dec;
  if (!d->iniciou || agora - d->inicio >= NV_DESC_MIN_MS) return 0;
  if (d->adiado) return -1;
  d->adiado = 1;
  dec = agora - d->inicio;
  return (long)(NV_DESC_MIN_MS - dec);
}

static inline void nv_desc_iniciou(NvDescDeb *d, unsigned long long agora) {
  d->inicio = agora; d->iniciou = 1; d->adiado = 0;
}

#endif
