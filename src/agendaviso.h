// THE REMINDER CARD: what "Remind me" does on a TV that has no push.
//
// Neither webOS nor Tizen delivers a notification to a closed app, and this app has no
// background service: there is no way to alert anyone who does not have Nuvio open.
// What DOES exist is the mechanism the app already uses to say something once about a
// thing: the update card (atualizacao.c) and the Social explainer (recintro.c), both
// marked by content on disk.
//
// This card follows the same discipline: it opens on the home screen, only once per
// EPISODE (the mark and the date of the reminder, saved in lembretes-p<N>.txt), and lists
// what aired. Once closed it does not come back, unless TMDB announces a new date, and
// then it is another episode.
#ifndef NV_AGENDAVISO_H
#define NV_AGENDAVISO_H
#include <SDL2/SDL.h>
#include "agenda.h"
// Consume an explicit OK on a movie notice; Back only dismisses.
int agendaviso_tomar_filme(AgItem *saida);

// Opens if there is an overdue reminder not yet announced. Call it with the home screen
// standing and no other card open, like atualizacao_mostrar_se_houver.
void agendaviso_mostrar_se_houver(void);
// Discards only the card from the previous session, without marking its reminders.
void agendaviso_abrir_sessao(void);
int  agendaviso_aberto(void);
void agendaviso_evento(const SDL_Event *e);
void agendaviso_atualizar(float dt, Uint32 agora);
void agendaviso_desenhar(Uint32 agora);

#endif
