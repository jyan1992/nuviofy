// UPDATE notice: when GitHub has a release newer than the compiled
// version, a card says what changed, once per version.
#ifndef NV_ATUALIZACAO_H
#define NV_ATUALIZACAO_H
#include <SDL2/SDL.h>

// Fires the background query WHEN THE SCHEDULE SAYS SO: the first on the first
// call, then again every ~6 h (by wall clock, which runs while the TV sleeps). Calling
// it on every frame with the home up and no player costs nothing outside the time.
void atualizacao_verificar(void);
// The schedule rule, pure (tests/atualizacao_agenda.c). rel/relUlt: time() of
// now and of the start of the last query; tk/tkUlt: SDL_GetTicks likewise;
// tkNaoAntes: nothing before this (right after returning from the background).
int  atualizacao_agenda_vence(long rel, long relUlt, Uint32 tk, Uint32 tkUlt,
                              Uint32 tkNaoAntes, int jaConsultou, int falhou);
// The app came back from the background (window visible/focused/foreground): the next
// due query waits a few seconds, so it does not compete for the network with the
// rest of the app waking up.
void atualizacao_retomou(void);
// "Procurar atualização" in Ajustes: queries NOW, outside the schedule.
void atualizacao_procurar_agora(void);
// What the last query answered, for the Ajustes line.
enum { ATUALIZACAO_BUSCA_NADA = 0, ATUALIZACAO_BUSCA_PROCURANDO,
       ATUALIZACAO_BUSCA_EM_DIA, ATUALIZACAO_BUSCA_NOVA, ATUALIZACAO_BUSCA_ERRO };
int  atualizacao_busca(void);
// 1 (once) when the query requested by atualizacao_procurar_agora found
// a new version: whoever asked opens the card.
int  atualizacao_busca_achou(void);
// Opens the card if the query found a new version not yet shown. Call it
// when the home is up and no other card is open.
void atualizacao_mostrar_se_houver(void);
int  atualizacao_aberta(void);
// OPENS THE CARD ON REQUEST, ignoring the "already shown" mark. It is the exit for whoever
// pressed "Depois": the card only shows up by itself ONCE per version, and without this
// that "Depois" would hold forever. Does nothing when there is no new version.
void atualizacao_abrir(void);
// Known new version ("" if none): for the version line in the Ajustes.
const char *atualizacao_nova(void);
// 1 while the card is on screen (or collapsing): it IS the enlarged island, and
// the pill below is not drawn (app.c: ilha_coberta).
int  atualizacao_cobre_ilha(void);
void atualizacao_evento(const SDL_Event *e);
void atualizacao_atualizar(float dt, Uint32 agora);
void atualizacao_desenhar(Uint32 agora);
// Pointer test (#99): 0 = "Atualizar agora", 1 = "Depois".
int  atualizacao_teste_foco(void);

#endif
