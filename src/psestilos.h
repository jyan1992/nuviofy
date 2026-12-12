// NEW BACKGROUNDS OF THE PROFILE CHOICE (2.0), drawn behind the avatars:
//
//   FILMS     a tilted wall of posters; the columns run in opposite directions and the
//             posters are those of the profile IN FOCUS (psparede.h).
//             Changing the focus changes the wall with a cross-fade.
//   LIGHT     black, a diffuse light in the profile's colour that follows the focus,
//             another from the neighbour up top, a horizon line and film grain.
//   PROJECTOR a cinema hall before the show: a beam coming down from above with dust in
//             it, film running along the edges, a light that flickers gently and a film
//             scratch now and then.
//
// Rules inherited from the mural: nothing darkens the centre (the owner removed the
// overlay around the profiles, 21/09/2026); the texture request is in the update and the
// drawing only reads a GLuint; reduced animations = the first frame, still.
#ifndef NV_PSESTILOS_H
#define NV_PSESTILOS_H

// Indices de V_PS_FUNDO (ajustes.c).
#define PS_FUNDO_FILMES    0
#define PS_FUNDO_LISTRAS   1
#define PS_FUNDO_ARTE      2
#define PS_FUNDO_LUZ       3
#define PS_FUNDO_PROJETOR  4

#define PSEST_PAREDE_MAX 12

typedef struct {
  float luz[6];        // colour of the profile in focus (rgb) and of the neighbour (rgb)
  float xFoco;         // centre of the avatar in focus, in screen x
  int   perfil;        // profile_index of the focus (0 = none)
  int   semParede;     // profile with PIN: its own wall does not show
  // Fallback when the profile has no wall: the catalogue's mural.
  const char *const *mural;
  int   muralN;
  int   reduzida;
  int   parado;        // PIN por cima: o fundo para de andar
} PSCena;

void psestilos_iniciar(void);
void psestilos_atualizar(float dt, const PSCena *c, int modo);
void psestilos_desenhar(const PSCena *c, int modo, float alfa);

#endif
