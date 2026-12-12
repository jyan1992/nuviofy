// THE "FRIENDS WATCHING" ROW OF THE HOME, in the design approved by the owner on
// 02/10/2026 ("E2 with E1 inside"):
//
//   - a row of FACES (circles of about 8 % of the screen width), with an ORANGE ring
//     when there is news the person has not seen yet, and RED with a pulsing dot
//     when the friend is watching right now;
//   - the face IN FOCUS opens beside it, on the island spring (ilha.c), with his last three
//     titles as LANDSCAPE 16:9 CARDS (art, title, "Agora · T3E4 ·
//     faltam 12 min" with the bar, "gostou", "salvou");
//   - RIGHT on a face enters the cards (OK opens the title), LEFT goes back to the
//     face; RIGHT on the last card moves to the next face;
//   - OK on a face opens the friend's profile (amigoperfil.c);
//   - the last face is "+ Adicionar" (the friends screen of recenviar.c);
//   - ZERO FRIENDS: an invitation "Adicione amigos" with the phone button
//     (celbotao.h, the QR) in place of "Siga pessoas no Trakt".
//
// THE SOURCE (Trakt, Simkl...) DOES NOT APPEAR HERE: only on the profile.
//
// home.c still owns the VERTICAL focus and which column (face) is in focus;
// this row owns the focus INSIDE the face (the cards), its own horizontal scrolling and
// the drawing. The data comes only from socialvis.h.
#ifndef NV_AMIGOSFIL_H
#define NV_AMIGOSFIL_H
#include <SDL2/SDL.h>
#include <stddef.h>
#include "gfx.h"
#ifdef NV_TOUCH_UI
#include "ponteiro.h"
int amigosfil_rolagem(const PonteiroRolagem *e);
void amigosfil_retomar_foco(int *coluna);
void amigosfil_ponteiro(PonteiroFn focar);
void amigosfil_focar(int coluna, int cartao);
#endif

// Columns the home navigates: faces + "Adicionar"; 1 (the invitation) with no friends.
int  amigosfil_n_colunas(void);
// 1 = no friends: the row is the invitation.
int  amigosfil_convite(void);
// The catalog item that represents the column in focus (the focused card, or the
// newest title of the face): this is what the home highlight shows. -1 = none.
int  amigosfil_indice_cat(int coluna);
// A key with the focus on this row. 1 = consumed. It may change *coluna (right
// on the last card goes to the next face).
int  amigosfil_tecla(SDL_Keycode k, int *coluna);
// OK (toque curto) na coluna.
void amigosfil_ok(int coluna);
// Per frame. `focada` = the home's focus is on this row. *coluna may
// change: when the model changes, the focus follows the PERSON and not the index.
void amigosfil_atualizar(float dt, int focada, int *coluna);
// Draws from (x0, y): x0 is the content margin, y the top of the
// cards, `alt` the height of the row. `corte` is the top of the home's clipping
// (the rows scroll beneath it); the drawing goes back to it when it finishes.
void amigosfil_desenhar(float x0, float y, float alt, float corte, int focada,
                        int coluna, Uint32 agora);

// Requests for app.c (each one is delivered once).
int  amigosfil_pediu_titulo(char *imdb, size_t tam);
int  amigosfil_pediu_perfil(char *id, size_t tam);
// Without the recommendations service in the package: "+ Adicionar" leads to Settings.
int  amigosfil_pediu_ajustes(void);

// For the tests: which card has the focus (-1 = on the face).
int  amigosfil_dentro(void);
#ifdef NV_AMIGOSFIL_TESTE
void amigosfil_teste_conferir(int w, int h);
// Rect of card `i` in the last frame; 1 = title card, 0 = people card, -1 = none.
int  amigosfil_teste_cartao(int i, GfxRect *r);
#endif
#endif

