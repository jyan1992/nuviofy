// FIND PEOPLE: the discovery modal of "Among friends" (search, suggestions by taste,
// profile card, friend requests, blocking and "My profile").
//
// WHY IT IS A MODAL AND NOT A SCREEN: it opens from two places that are not the same
// screen (the Social tab of the blue key's panel and the "Searchable profile" row in
// Settings), and it has to return the focus to whoever opened it. It is the same reason
// that made recenviar.c a module (see recenviar.h): one layer above, Back closes, and
// nothing below loses its place.
//
// EVERYTHING IT SHOWS COMES FROM recomenda.h; it does not talk to the network. The privacy
// rules (what goes out, to whom, what stays off) are there and in
// docs/SOCIAL-PRIVACIDADE.md; here there is only the screen.
//
// WITHOUT NUVIO_REC_URL IT DOES NOT OPEN (pessoas_abrir returns 0), like recenviar.
#ifndef NV_PESSOAS_H
#define NV_PESSOAS_H

#include <SDL2/SDL.h>

// Opens on the "Find people" menu. 1 when it opened.
int  pessoas_abrir(void);
// Abre direto em "Meu perfil".
int  pessoas_abrir_perfil(void);

// The "Searchable profile" switch in Settings. Turning it on WITHOUT a nickname does not
// turn it on: it opens "My profile" asking for the nickname first (returns 0). Turning it
// off erases the public profile on the server at once. Returns 1 when the requested state holds.
int  pessoas_definir_pesquisavel(int ligado);

int  pessoas_aberto(void);
void pessoas_evento(const SDL_Event *e);
void pessoas_atualizar(float dt, Uint32 agora);
void pessoas_desenhar(Uint32 agora);
// Teste do ponteiro (#99): a linha em foco; em `col` a coluna (1 = pilula).
int  pessoas_teste_foco(int *col);

#endif
