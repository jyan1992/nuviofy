// The SPACE KEY of Search and Spotlight: typed "the office" must give "the office", and
// the key must be called SPACE (the bar) in every language, not "outer space".
//
// THE MEASURED COLLISION: the i18n key "espaço" served two texts: the key's label
// (busca.c, spotlight.c, teclado.c) and the NAME of the "space" theme in the map
// (mapa.c, TMDB keyword). The translations were made per theme: the key came out
// "Weltraum" in German, "космос" in Russian, "宇宙" in Japanese. One table, one
// translation per key: the theme got its own key ("espaço sideral", "outer space").
//
// Typing through two paths: D-pad + OK on the screen grid (the remote) and the physical
// key (SDLK_SPACE).
#include "../src/ajustes.c"
#include "busca.h"
#include "spotlight.h"
#include "teclado.h"
#include "mapa.h"
#include "idioma.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void (*alvo)(const SDL_Event *);

static void tecla(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k; alvo(&e);
  e.type = SDL_KEYUP;   alvo(&e);
}
static void repetir(SDL_Keycode k, int n) { while (n-- > 0) tecla(k); }

// 6 x 6 grid of teclado_alfabeto() and, below it, the command row with the space in
// column 0, on both screens.
static void posicao(char ch, int *f, int *c) {
  const char *p;
  if (ch == ' ') { *f = 6; *c = 0; return; }
  p = strchr(teclado_alfabeto(), ch);
  assert(p);
  *f = (int)(p - teclado_alfabeto()) / 6;
  *c = (int)(p - teclado_alfabeto()) % 6;
}

// Search: LEFT in column 0 leaves the screen, so the focus is tracked here
// (focus_mover_grade keeps the column when changing row).
static void dpadBusca(const char *s) {
  int f = 0, c = 0, tf, tc;
  for (; *s; s++) {
    posicao(*s, &tf, &tc);
    if (tf == 6 && c > 2) { repetir(SDLK_LEFT, c - 2); c = 2; }  // fileira de 3
    repetir(tf > f ? SDLK_DOWN : SDLK_UP, tf > f ? tf - f : f - tf); f = tf;
    repetir(tc > c ? SDLK_RIGHT : SDLK_LEFT, tc > c ? tc - c : c - tc); c = tc;
    tecla(SDLK_RETURN);
  }
}

// Spotlight: changing row picks the nearest key by x, so each letter starts from the
// corner (LEFT in column 0 does nothing here). The app's keyboard only opens with OK on
// the field, and UP on the first row returns to the field: so each letter goes up to
// the field and down one to the first row.
static void dpadSpot(const char *s) {
  int tf, tc;
  tecla(SDLK_RETURN);                        // OK on the field: the app's keyboard
  for (; *s; s++) {
    posicao(*s, &tf, &tc);
    repetir(SDLK_UP, 8); tecla(SDLK_DOWN); repetir(SDLK_LEFT, 8);
    repetir(SDLK_DOWN, tf); repetir(SDLK_LEFT, 8);
    repetir(SDLK_RIGHT, tc);
    tecla(SDLK_RETURN);
  }
}

static void fisico(const char *s) {
  for (; *s; s++) tecla(*s == ' ' ? SDLK_SPACE : (SDL_Keycode)*s);
}

static void confere(const char *onde, const char *veio, const char *quer) {
  if (strcmp(veio, quer)) {
    fprintf(stderr, "FALHA %s: \"%s\" em vez de \"%s\"\n", onde, veio, quer);
    assert(0);
  }
  printf("ok   %-22s \"%s\"\n", onde, veio);
}

int main(int argc, char **argv) {
  static const struct { int lg; const char *tecla; } ROTULO[] = {
    { IDIOMA_EN, "space" }, { IDIOMA_DE, "Leertaste" }, { IDIOMA_RU, "пробел" },
    { IDIOMA_UK, "пробіл" }, { IDIOMA_JA, "スペース" }, { IDIOMA_ZHCN, "空格" },
    { IDIOMA_PL, "spacja" }, { IDIOMA_NL, "spatie" },
  };
  size_t i;

  if (argc > 1 && !strcmp(argv[1], "spacing")) {
    int ops[] = { AJ_ESPACO_FILEIRAS, AJ_ESPACO_TITULOS };
    for (int o = 0; o < 2; o++) {
      for (int v = 50; v <= 300; v += 10) {
        valor[ops[o]] = v;
        assert(passoAdiante(ops[o], -1) == (v <= 50 ? 50 : ((v - 51) / 25) * 25 + 50));
        assert(passoAdiante(ops[o], 1) == (v >= 300 ? 300 : ((v - 50) / 25 + 1) * 25 + 50));
        assert(valor[ops[o]] == v);  // preserva o valor carregado
      }
    }
    puts("spacing legacy: ok"); return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "flow-i18n")) {
    const int langs[] = { IDIOMA_PT, IDIOMA_EN, IDIOMA_JA, IDIOMA_ZHCN, IDIOMA_ZHTW };
    const char *names[] = { "Fluxo de capas", "Cover Flow", "カバーフロー", "封面流", "封面流" };
    for (int l = 0; l < 5; l++) {
      valor[AJ_IDIOMA] = langs[l] + 1;
      confere("flow chip", i18n("Fluxo de capas"), names[l]);
    }
    puts("flow i18n: ok"); return 0;
  }
  valor[AJ_IDIOMA] = IDIOMA_PT + 1;

  alvo = busca_evento;
  busca_iniciar(); dpadBusca("the office");
  confere("busca D-pad", busca_consulta(), "the office");
  busca_iniciar(); fisico("the office");
  confere("busca teclado fisico", busca_consulta(), "the office");

  alvo = spot_evento;
  spot_abrir(0); dpadSpot("the office");
  confere("spotlight D-pad", spot_consulta(), "the office");
  spot_fechar(); spot_abrir(0); fisico("the office");
  confere("spotlight teclado fisico", spot_consulta(), "the office");
  spot_fechar();

  // The map's theme cannot use the key's translation.
  assert(strcmp(mapa_tema_nome("space"), "espaço") != 0);
  confere("tema \"space\" (pt)", mapa_tema_nome("space"), "espaço sideral");

  for (i = 0; i < sizeof ROTULO / sizeof ROTULO[0]; i++) {
    char onde[40];
    valor[AJ_IDIOMA] = ROTULO[i].lg + 1;
    snprintf(onde, sizeof onde, "rotulo tecla (%s)", idioma_iso(ROTULO[i].lg));
    confere(onde, i18n("espaço"), ROTULO[i].tecla);
  }
  valor[AJ_IDIOMA] = IDIOMA_DE + 1;
  confere("tema \"space\" (de)", i18n(mapa_tema_nome("space")), "Weltraum");
  puts("espaco: tudo certo");
  return 0;
}
