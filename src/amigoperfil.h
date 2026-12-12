// FRIEND PROFILE, full screen (screen C of the design approved on 02/10/2026).
//
// On the left: the large face, the name, "Amigos ha 2 meses · pelo codigo" (with the
// SOURCE in small font, the only place in the social area where it appears), the
// "gosto parecido" (similar taste) and the four numbers of the month. On the right:
// three rows of posters, "Assistindo" (Watching), "Gostou recentemente" (Recently
// liked) and "Voce mandou" (You sent), each with its state.
//
// Opens from the friends row on the home (OK on the face) and from the friend's line
// in the Friends tab of the panel. OK on a poster opens the title; Voltar closes it.
// The data comes only from socialvis.h (socialvis_perfil); what the server does not
// yet provide shows as "-" or as an empty row, never as an invented number.
#ifndef NV_AMIGOPERFIL_H
#define NV_AMIGOPERFIL_H
#include <SDL2/SDL.h>
#include <stddef.h>

void amigoperfil_abrir(const char *pessoaId);
void amigoperfil_evento(const SDL_Event *e);
void amigoperfil_atualizar(float dt, Uint32 agora);
void amigoperfil_desenhar(Uint32 agora);
// Returns 1 once, when the person asked to leave (Voltar).
int  amigoperfil_quer_sair(void);
// Returns 1 once, with the IMDb of the poster the person pressed OK on.
int  amigoperfil_pediu_titulo(char *imdb, size_t tam);
// TESTE (#99): a fileira em foco (-1 = nenhuma) e, em *coluna, o cartaz.
int  amigoperfil_teste_foco(int *coluna);
#endif
