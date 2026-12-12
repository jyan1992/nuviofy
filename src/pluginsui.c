// See pluginsui.h. Two levels:
//   0 = the list: [Plugins on/off] [Adicionar repositorio] [repositories...]
//       OK (or ->) opens the focused repository.
//   1 = one repository: [Usar] [Alterar endereco] [Remover repositorio] [scrapers...]
//       OK toggles the scraper; removing asks for OK twice.
//   Casa (2026-12-12): OK used to toggle the repository, and nothing on the screen said that
//   changing and removing lived behind ->.
// With no engine on this target (plugins_disponivel() == 0) only the line saying so is shown.
#include "pluginsui.h"
#include "registro.h"
#include "plugins.h"
#include "ajustes.h"
#include "teclado.h"
#include "idioma.h"
#include <stdio.h>
#include <string.h>

static int nivel, foco, repo, armado, sair, focoSalvo;
static char aviso[160];

static const char *ALFA_URL =
  "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:/.-_?=&%#+~@";

static int linhas(void) {
  if (!plugins_disponivel()) return 1;
  if (nivel == 0) return 2 + plugins_n_repos();
  return 3 + plugins_repo_scrapers(repo, NULL);
}

void pluginsui_abrir(void) {
  nivel = 0; foco = 0; repo = 0; armado = 0; sair = 0; aviso[0] = 0;
  // The manifests are checked on opening (6 h cache; its own thread).
  if (plugins_disponivel()) plugins_atualizar();
}

int pluginsui_quer_sair(void) { int v = sair; sair = 0; return v; }

static void voltar(void) {
  armado = 0; aviso[0] = 0;
  if (nivel == 1) { nivel = 0; foco = focoSalvo; }
  else sair = 1;
}

static void abrirRepo(void);
static void pedirEndereco(void) {
  teclado_contexto("Plugins");
  teclado_abrir_com("Endereço do repositório", "A URL do manifest.json. Ex.: raw.githubusercontent.com/usuario/repo/main",
                    TECLADO_LONGO, ALFA_URL, "https://");
}
static void ok(void) {
  if (!plugins_disponivel()) return;
  aviso[0] = 0;
  if (nivel == 0) {
    if (foco == 0) { plugins_definir_ligado(!plugins_ligado()); return; }
    if (foco == 1) { pedirEndereco(); return; }
    abrirRepo();
    return;
  }
  if (foco == 0) { plugins_alternar_repo(repo); return; }
  if (foco == 1) { pedirEndereco(); return; }
  if (foco == 2) {
    if (!armado) { armado = 1; snprintf(aviso, sizeof aviso, "%s", i18n("OK de novo remove o repositório")); return; }
    armado = 0;
    if (plugins_remover_repo(repo)) { nivel = 0; foco = repo + 2 < linhas() ? repo + 2 : linhas() - 1; }
    return;
  }
  plugins_alternar_scraper(repo, foco - 3);
}

static void abrirRepo(void) {
  if (plugins_disponivel() && nivel == 0 && foco >= 2 && foco < linhas()) {
    repo = foco - 2; focoSalvo = foco; nivel = 1; foco = 0; armado = 0; aviso[0] = 0;
  }
}

#ifdef NV_TOUCH_UI
void pluginsui_detalhes(int i, int b) {
  (void)b;
  if (sair || teclado_aberto() || nivel != 0 || i < 2 || i >= linhas()) return;
  foco = i;
  abrirRepo();
}
#endif

void pluginsui_evento(const SDL_Event *e) {
  int n;
  if (teclado_aberto()) { teclado_evento(e); return; }
  if (e->type != SDL_KEYDOWN) return;
  n = linhas();
  switch (e->key.keysym.sym) {
    case SDLK_UP:   if (foco > 0) { foco--; armado = 0; } else { /* Up at the top: the clock is not focusable */ } break;
    case SDLK_DOWN: if (foco < n - 1) { foco++; armado = 0; } break;
    case SDLK_RETURN: case SDLK_KP_ENTER: ok(); break;
    case SDLK_RIGHT:
      abrirRepo();
      break;
    case SDLK_AC_BACK: case SDLK_ESCAPE: case SDLK_BACKSPACE: case SDLK_LEFT: voltar(); break;
    default: break;
  }
}

// POINTER (#99): the line under the cursor takes the focus (the same variable as the arrows,
// disarming "OK de novo remove" as the arrow does). With the URL keyboard open it has the screen.
void pluginsui_ponteiro(int i, int b) {
  (void)b;
  if (sair || teclado_aberto() || i < 0 || i >= linhas() || i == foco) return;
  foco = i; armado = 0;
}
int pluginsui_foco(void) { return foco; }

void pluginsui_atualizar(float dt, Uint32 agora) {
  int n;
  if (teclado_aberto()) teclado_atualizar(dt, agora);
  if (teclado_resultado() == TECLADO_PRONTO) {
    int r = plugins_adicionar_repo(teclado_texto());
    snprintf(aviso, sizeof aviso, "%s", i18n(r == 1 ? "Repositório adicionado" :
                                            r == -1 ? "já está na conta" :
                                            r == -2 ? "Lista cheia (24 repositórios)" :
                                            "o endereço precisa começar com http"));
    // Casa (2026-12-12): on a repository's page the new address takes its place: the old one only
    // leaves after the new one got in.
    if (r == 1 && nivel == 1) {
      plugins_remover_repo(repo); nivel = 0;
      snprintf(aviso, sizeof aviso, "%s", i18n("Endereço alterado"));
    }
    if (r == 1) { foco = 1 + plugins_n_repos(); registro_aviso_legal(); }
  }
  // The list may shrink from outside (account sync, another profile): valid focus.
  n = linhas();
  if (nivel == 1 && repo >= plugins_n_repos()) { nivel = 0; foco = 0; }
  if (foco >= n) foco = n > 0 ? n - 1 : 0;
}

void pluginsui_desenhar(Uint32 agora) {
  AjPluginsVista v;
  v.nivel = nivel; v.foco = foco; v.repo = repo; v.armado = armado; v.aviso = aviso;
  ajustes_desenhar_plugins(&v);
  if (teclado_aberto()) teclado_desenhar(agora);
}

#ifdef AJUSTES_TESTE
void pluginsui_teste(int n, int f, int r) { nivel = n; foco = f; repo = r; }
#endif
