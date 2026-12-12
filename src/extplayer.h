// Player externo (#501): Interno / Externo / Perguntar sempre. Ver extplayer.c.
#ifndef NV_EXTPLAYER_H
#define NV_EXTPLAYER_H

enum { EXTPLAYER_INTERNO = 0, EXTPLAYER_EXTERNO = 1, EXTPLAYER_PERGUNTAR = 2, EXTPLAYER_APP = 3 };
#define EXTPLAYER_APPS_MAX 12

// Which mode applies to this title. Anime uses `modoAnime`; < 0 = same as the Player.
// EXTPLAYER_APP (an installed app, `pkg*`) without the app installed becomes Ask
// (`*recuou` = 1, the caller logs it). With the app, returns EXTPLAYER_EXTERNO and
// `*pkg` = package; in the other modes `*pkg` = NULL.
int extplayer_escolher(int anime, int modoFilme, const char *pkgFilme,
                       int modoAnime, const char *pkgAnime,
                       int (*instalado)(const char *pkg), const char **pkg, int *recuou);

// `modo` is the setting value (0 internal, 1 external, 2 ask); `cabs` the stream
// headers ("" = none). A header does not fit in an Intent: with one, the external case
// falls back to internal and `*avisar` = 1 (the caller warns the user).
int extplayer_decidir(int modo, const char *cabs, int *avisar);

#ifdef NV_ANDROID
// Players de video instalados (nome ordenado). `atualizar` refaz a consulta.
void        extplayer_atualizar_apps(void);
int         extplayer_n_apps(void);
const char *extplayer_app_pkg(int i);
const char *extplayer_app_nome(int i);
int         extplayer_app_instalado(const char *pkg);
// `anime` = the title is anime (rule in artehero.h: artehero_eh_anime).
// 1 = handled (opened the external one or opened the question; `sair` closes the player);
// 0 = play internally now. `interno` runs when the choice is internal.
// Never logs the URL.
int  extplayer_tentar(const char *url, const char *titulo, int anime,
                      void (*interno)(const char *url), void (*sair)(void));
void extplayer_acao(const char *chave, int botao);
void extplayer_passo(unsigned agora);
#endif
#endif
