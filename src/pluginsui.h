// Nuvio plugins (F09): on/off, the repositories (from the account or typed in)
// with each one's scrapers, and add/remove repository. See plugins.h.
// The drawing lives in ajustes_ux_ilha.inc (ajustes_desenhar_plugins), with the
// same glass pieces as the addon list.
#ifndef NV_PLUGINSUI_H
#define NV_PLUGINSUI_H
#include <SDL2/SDL.h>

void pluginsui_abrir(void);
void pluginsui_evento(const SDL_Event *e);
void pluginsui_atualizar(float dt, Uint32 agora);
void pluginsui_desenhar(Uint32 agora);
int  pluginsui_quer_sair(void);
// Ponteiro (#99): foca a linha i (PonteiroFn). pluginsui_foco para os testes.
void pluginsui_ponteiro(int i, int b);
int  pluginsui_foco(void);
#ifdef NV_TOUCH_UI
// The arrow of the row opens the scrapers; the rest of the row keeps toggling.
void pluginsui_detalhes(int i, int b);
#endif
#ifdef AJUSTES_TESTE
void pluginsui_teste(int nivel, int foco, int repo);
#endif

#endif
