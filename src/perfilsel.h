// Profile choice: the first screen for whoever has an account.
//
// WHEN IT APPEARS is written in perfis_precisa_escolher() (perfis.h), which is where the
// rule can be tested. In one line: once per session, only when there is
// more than one profile (or only one, locked by PIN), and never for whoever has no
// account. It did not appear at every startup; it appeared once per INSTALLATION, and on a
// living-room TV that makes the app silently inherit the profile of whoever switched the
// set off yesterday.
//
// IT DOES NOT DELAY STARTUP. The home was already built from the cache inside
// app_iniciar (the "cache catalog on screen" mark, 844 ms measured on the TV) before
// this screen exists, and app.c keeps calling home_atualizar behind it:
// when the person chooses, the home is already ready. The profile list also
// comes from a disk cache, so the screen draws on the first frame instead of
// waiting for the network.
//
// The PIN is checked ON THE SERVER (verify_profile_pin). Keeping the PIN here to compare
// locally would be keeping the secret on the device, and a locked profile exists precisely so
// the device cannot open it on its own. The PIN typed does not go to any log, and must not start going.
#ifndef NV_PERFILSEL_H
#define NV_PERFILSEL_H
#include <SDL2/SDL.h>

void perfilsel_iniciar(void);
void perfilsel_evento(const SDL_Event *e);
void perfilsel_atualizar(float dt, Uint32 agora);
void perfilsel_desenhar(Uint32 agora);
int  perfilsel_concluido(void);
// Back keeping the profile already saved ends the question for this session. The
// rule for being able to dismiss stays in perfis_pode_dispensar(); this helper
// only publishes the same conclusion that an explicit choice publishes.
void perfilsel_continuar_ativo(void);
int  perfilsel_quer_sair(void);
int  perfilsel_pediu_repetir(void);
// PROFILE SWITCH: with `ligado`, the screen stays up after the choice, with a
// spinning indicator on the chosen card and the keys ignored, while
// app.c prepares the new profile's home. perfilsel_iniciar turns it off.
void perfilsel_preparar(int ligado, Uint32 agora);
int  perfilsel_preparando(void);

#ifdef NV_PERFILSEL_TEST
typedef struct {
  float foco[8];
  float pin;
  float luz[6];
  float luz_alvo[6];
  float fade[9];
  float mural_tempo;
  float burst_tempo;
  int mural_n;
  int particulas;
  int burst;
  int burst_desenhado;
  float amb_t;        /* profile environment cross-fade, 0..1 */
  int amb_atual, amb_ant;
  int amb_fonte;      /* focused profile's layer: 0 none (light), 1 art, 2 avatar (#295) */
  int cont_tem[8];    /* cartao "continuar" montado por perfil */
} PerfilSelTesteEstado;
void perfilsel_teste_estado(PerfilSelTesteEstado *estado);
#endif

#endif
