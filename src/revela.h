// Three card micro-animations, with no global state and no allocation: each screen keeps its own records
// (one per place in the grid) and asks on each frame. All of them obey anim_politica_reduzida (anim.h): with
// reduced animations they return the final state on the same frame.
//
//   revela_arte   the ART ARRIVING. The card that waited with the skeleton on screen gets the texture and
//                 appears with a fade of ~220 ms, instead of swapping the gray for the photo in a single
//                 frame (the "pop-in"). A card whose art was already in the cache NEVER fades: only whoever
//                 was seen waiting gets the entrance, so scrolling an already loaded row stays instant.
//
//   revela_varre  the FOCUS LIGHT. The GFX_CARD specular (the light diagonal band of the poster in focus)
//                 slides in from the bottom left corner to its resting place, once per focus. With the key
//                 held down (steps less than NV_VARRE_REPETE_MS apart) the light is born already settled:
//                 one sweep per card crossed would be noise. Cost: one more uniform in the drawing that
//                 already exists.
//
//   revela_entra  the ROW ARRIVING. Each card rises a few pixels and gains opacity with a delay proportional
//                 to the VISIBLE column (the "stagger"). There is no extra pass: it is the same drawing with
//                 the group opacity and y offset. In the GRIDS (See all, Library, Search) the delay adds the
//                 visible column and row (revela_onda_atraso): the "wave" the first time.
//
//   revela_progresso  the BAR MOVING. The progress bar (Continuar assistindo, episode in the detail) grows from
//                 the value it already showed to the new one, instead of jumping. A value seen for the first
//                 time in the session is born still.
#ifndef NV_REVELA_H
#define NV_REVELA_H
#include "anim.h"
#include <SDL2/SDL.h>

#define NV_REVELA_MS        220.0f
#define NV_VARRE_MS         520.0f
#define NV_VARRE_REPETE_MS  180u
// Start distance of the band, in the shader's unit (projection on the card's diagonal; the whole card covers
// ~+-0.68). 1.0 is born outside the corner.
#define NV_VARRE_INICIO     1.0f
#define NV_ENTRA_MS         300.0f
#define NV_ENTRA_PASSO_MS    38.0f   // atraso entre colunas visiveis
#define NV_ENTRA_FIL_MS      70.0f   // atraso entre fileiras visiveis
#define NV_ENTRA_MAX_COL        7    // after that the delay stops growing
#define NV_ENTRA_DY          22.0f   // quanto o card sobe ate assentar

// Fast exit and long tail, without overshooting the point: the exponential "ease-out" that tvOS and Google TV
// use for what ENTERS. Cubic, and not expf, because it ends exactly at t = 1.
static inline float revela_saida(float t) {
  t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
  float u = 1.0f - t;
  return 1.0f - u * u * u;
}

typedef struct {
  Uint32 chegou;           // when the texture appeared after the wait
  unsigned char esperou;   // 1 = this place has already shown the skeleton
} RevelaArte;

// Call with `temArte` = the texture exists in this frame. Returns the art's opacity (1 = settled). While it is
// < 1, draw the skeleton underneath.
static inline float revela_arte(RevelaArte *r, int temArte, Uint32 agora) {
  if (!temArte) { r->esperou = 1; r->chegou = 0; return 0.0f; }
  if (!r->esperou) return 1.0f;
  if (anim_politica_reduzida) { r->esperou = 0; return 1.0f; }
  if (!r->chegou) r->chegou = agora ? agora : 1u;
  float t = (float)(agora - r->chegou) / NV_REVELA_MS;
  if (t >= 1.0f) { r->esperou = 0; r->chegou = 0; return 1.0f; }
  return revela_saida(t);
}

typedef struct {
  int alvo;                // identity of the current focus (-1 = none)
  Uint32 desde;            // quando a varredura comecou (0 = assentada)
  Uint32 ultimoPasso;
} RevelaVarre;

// `alvo` identifies the place in focus (e.g. row*64+column). Returns the band's offset for gfx_varre_atual:
// NV_VARRE_INICIO on the first frame, 0 when settled.
static inline float revela_varre(RevelaVarre *v, int alvo, Uint32 agora) {
  if (alvo != v->alvo) {
    int repete = v->ultimoPasso && agora - v->ultimoPasso < NV_VARRE_REPETE_MS;
    v->alvo = alvo;
    v->ultimoPasso = agora;
    v->desde = (repete || alvo < 0 || anim_politica_reduzida) ? 0u : (agora ? agora : 1u);
  }
  if (!v->desde) return 0.0f;
  if (anim_politica_reduzida) { v->desde = 0; return 0.0f; }
  float t = (float)(agora - v->desde) / NV_VARRE_MS;
  if (t >= 1.0f) { v->desde = 0; return 0.0f; }
  return NV_VARRE_INICIO * (1.0f - revela_saida(t));
}

// Progress 0..1 of a card's entrance: `inicio` is when the row started entering (0 = already entered), `ordem`
// the visible position (column + rows).
static inline float revela_entra(Uint32 inicio, float atrasoMs, Uint32 agora) {
  if (!inicio || anim_politica_reduzida) return 1.0f;
  // With sign: `inicio` may be in the future (the row's delay).
  float t = ((float)(Sint32)(agora - inicio) - atrasoMs) / NV_ENTRA_MS;
  if (t <= 0.0f) return 0.0f;
  return revela_saida(t);
}

// GRID WAVE: a card's delay by the VISIBLE column and row. Both stop growing (NV_ENTRA_MAX_COL, NV_ONDA_MAX_FIL)
// so the wave never takes more than ~0.8 s, even on a 5x4 grid.
#define NV_ONDA_MAX_FIL 4
static inline float revela_onda_atraso(int coluna, int fileira) {
  if (coluna < 0) coluna = 0;
  if (coluna > NV_ENTRA_MAX_COL) coluna = NV_ENTRA_MAX_COL;
  if (fileira < 0) fileira = 0;
  if (fileira > NV_ONDA_MAX_FIL) fileira = NV_ONDA_MAX_FIL;
  return coluna * NV_ENTRA_PASSO_MS + fileira * NV_ENTRA_FIL_MS;
}
// Has the wave that started at `inicio` settled (every card, up to the last delayed one)? Whoever calls it resets
// `inicio` and the cards stop asking for free.
static inline int revela_onda_fim(Uint32 inicio, Uint32 agora) {
  return !inicio || anim_politica_reduzida ||
         (Sint32)(agora - inicio) >
           (Sint32)(NV_ENTRA_MS + revela_onda_atraso(NV_ENTRA_MAX_COL, NV_ONDA_MAX_FIL) + 40.0f);
}

// --- ANIMATED PROGRESS BAR ----------------------------------------------
//
// A small table per file (the function is static inline, so each screen keeps what IT showed): key
// imdb+season+episode, the value the bar started from, the target and when it started. A key that is not in
// the table enters already settled - the first drawing of the session does not animate; it is the value that
// CHANGES (the return from the player) that moves. When full, the table drops the least used.
#define NV_PROGRESSO_MS  520.0f
#define NV_PROGRESSO_N       48

typedef struct {
  char chave[48];
  float de, para;          // em 0..100, como CatItem.progresso
  Uint32 desde;            // 0 = assentada em `para`
  Uint32 uso;
} RevelaProgresso;

// Displayed value of an entry at the instant `agora` (pure; tested alone).
static inline float revela_progresso_valor(const RevelaProgresso *p, Uint32 agora) {
  if (!p->desde || anim_politica_reduzida) return p->para;
  float t = (float)(Sint32)(agora - p->desde) / NV_PROGRESSO_MS;
  if (t >= 1.0f) return p->para;
  if (t <= 0.0f) return p->de;
  return p->de + (p->para - p->de) * revela_saida(t);
}

// Step over a given table: returns the value to draw for `alvo`.
static inline float revela_progresso_em(RevelaProgresso *tab, int n,
                                        const char *imdb, int temporada,
                                        int episodio, float alvo, Uint32 agora) {
  char chave[48];
  int i, livre = 0;
  if (!imdb || !imdb[0]) return alvo;
  SDL_snprintf(chave, sizeof chave, "%s:%d:%d", imdb, temporada, episodio);
  for (i = 0; i < n; i++) {
    RevelaProgresso *p = &tab[i];
    if (p->chave[0] && !SDL_strcmp(p->chave, chave)) {
      p->uso = agora ? agora : 1u;
      if (alvo != p->para) {
        // Starts from where the bar IS, not from the old target: a new value in the middle of the animation continues
        // without a jump.
        p->de = revela_progresso_valor(p, agora);
        p->para = alvo;
        p->desde = anim_politica_reduzida ? 0u : (agora ? agora : 1u);
      }
      if (p->desde && (anim_politica_reduzida ||
                       (float)(Sint32)(agora - p->desde) >= NV_PROGRESSO_MS))
        p->desde = 0;
      return revela_progresso_valor(p, agora);
    }
    if (!p->chave[0]) livre = i;
    else if (tab[livre].chave[0] && p->uso < tab[livre].uso) livre = i;
  }
  // Primeira vez: entra assentada, sem animar.
  SDL_snprintf(tab[livre].chave, sizeof tab[livre].chave, "%s", chave);
  tab[livre].de = tab[livre].para = alvo;
  tab[livre].desde = 0;
  tab[livre].uso = agora ? agora : 1u;
  return alvo;
}

// This screen's table (one per file that includes the header).
static inline float revela_progresso(const char *imdb, int temporada, int episodio,
                                     float alvo, Uint32 agora) {
  static RevelaProgresso tab[NV_PROGRESSO_N];
  return revela_progresso_em(tab, NV_PROGRESSO_N, imdb, temporada, episodio,
                             alvo, agora);
}

#endif
