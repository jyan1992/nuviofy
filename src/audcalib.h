// Casa (2026-12-12): AUDIO SYNC CHECK, a screen of its own (TELA_AUDIO_CALIB) opened from Settings > Picture and sound.
// It plays a clip shipped with the app (art/prova/audio.mkv, built by tools/prova-audio.mjs): a ball that bounces
// and a knock on the exact frame of the contact. The person moves the delay until the two coincide; OK saves it
// as the general audio offset of this TV, Back puts the previous one back.
#ifndef NV_AUDCALIB_H
#define NV_AUDCALIB_H
#include <SDL2/SDL.h>

void audcalib_iniciar(void);
void audcalib_evento(const SDL_Event *e);
void audcalib_atualizar(Uint32 agora);
void audcalib_desenhar(Uint32 agora);
int  audcalib_quer_sair(void);
void audcalib_encerrar(void);

#endif
