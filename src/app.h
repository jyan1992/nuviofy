// Screen router.
//
// Until now main.c decided on its own between home and detail, with an if. With
// menu, search, library, settings and player, that if would become a tangle where
// each screen needs to know about the others. Here the rule lives in one place: there is
// a CURRENT screen, a RETURN stack, and each screen only says "I want to leave"
// or "open this title".
#ifndef NV_APP_H
#define NV_APP_H
#include <SDL2/SDL.h>

// TELA_LOGIN and TELA_ESCOLHA_PERFIL are the exception to the priority order: when
// one of them is active NOTHING else draws or receives a key. Without an account there is no
// user catalog, no addons and no progress: letting the home show behind it would be showing the
// package's sample content as if it were theirs.
//
// TELA_ESCOLHA_PERFIL is the choice of ACCOUNT profile; TELA_PERFIL, which already
// existed, is the Trakt statistics screen. Similar names, different things.
typedef enum {
  TELA_LOGIN, TELA_ESCOLHA_PERFIL,
  TELA_HOME, TELA_EXPLORAR, TELA_GUIA, TELA_BUSCA, TELA_BIBLIOTECA, TELA_PERFIL, TELA_AJUSTES, TELA_DIAGNOSTICO,
  TELA_PLAYER, TELA_SOCIAL, TELA_ADDONS, TELA_AGENDA,
  TELA_AUDIO_CALIB,  // Casa (2026-12-12): audio sync check (audcalib.c)
  TELA_LIVETV_DIAG,  // diagnostico da Live TV (livetvdiag.c)
  TELA_PLUGINS       // plugins Nuvio (pluginsui.c, F09)
} Tela;

int  app_iniciar(const char *dirArte);
void app_evento(const SDL_Event *e);
void app_voltou_primeiro_plano(void);   // Casa (2026-12-18): restarts opening deadlines, see app.c
void app_atualizar(float dt, Uint32 agora);
void app_desenhar(Uint32 agora);
int  app_quer_sair(void);
// Short name of the screen on stage ("home", "player", "episodios"...), for the log.
const char *app_tela_nome(void);
// 1 when CH+/CH- change channel: guide open, or a channel playing (full screen
// or in the corner). Otherwise, on Android, CH+ and CH- do the job of the
// BLUE and RED keys, which the remote does not have (main.c).
int  app_zap_ativo(void);
// Can the Central de controle (central.h) open now? Not at login, at the
// profile choice, with the registration, the Spotlight or a keyboard in front.
int  app_central_pode(void);
void app_encerrar(void);

// 1 = the home is what is in front (no detail, player, login or profile
// choice on top). It is the sample of the GPU level (gpunivel.h).
int  app_na_home(void);
// Home owns the D-pad without keyboard-capturing layers (FPS scene guard).
int  app_home_recebe_teclas(void);
// A tela atual e o login (a abertura dissolve o logo sobre o fundo dele).
int  app_no_login(void);

// Test door: opens the title (imdb) as if it came from a recommendation.
void app_abrir_titulo(const char *imdb);
// Test door: the function that app_atualizar calls before handing the saved URL
// to the player (tocarFonteGuardada). 1 = the player received the URL.
int app_teste_tocar_guardada(void);
// Test hooks for the sheet latch (#513). cwTocar is Continue Watching only.
void app_teste_cw_tocar(int temporada, int episodio);
void app_teste_gravar_folha(int temporada, int episodio, int tem);
int app_teste_consumir_folha(int *temporada, int *episodio);
#endif
