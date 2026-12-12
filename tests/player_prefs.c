// PROOF OF ISSUE #42 ("Settings are not getting saved (in player caption
// settings mainly)"): the subtitle style (art/player.txt) was written to the ART
// folder (SDL_GetBasePath()+"art"), not to the DATA folder: main.c only resolved that
// for ajustes.c (ajustes_dir). On a real TV, without a clean exit (the process is
// KILLED, not closed), what survives is what was written to the real data directory;
// the art folder is treated as a cache.
//
// This test runs in TWO separate PROCESSES on purpose: "kill the process and reopen"
// only proves something if it is a NEW process, with the `static`s of player.c all
// back to their initial values. See tests/player_prefs.sh.
//
//   argv[1] == "escrever" (write): opens a session, changes leg_cor/leg_borda, closes.
//   argv[1] == "ler" (read): opens a NEW session and checks that the setting came
//                          from the file, and that the file is in the DATA folder
//                          (NUVIO_DADOS), not in the art one.
#include "player.h"
#include "video.h"
#include "catalogo.h"
#include "dados.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
  const char *dados = getenv("NUVIO_DADOS");
  const char *arte  = getenv("NUVIO_ARTE_TESTE");
  char caminhoDados[600], caminhoArte[600];
  assert(dados && *dados && "defina NUVIO_DADOS (regra do repo: nunca ~/.nuvio)");
  assert(arte && *arte && "defina NUVIO_ARTE_TESTE");
  assert(argc >= 2);
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);

  // THE SAME SEQUENCE AS main.c: dados_iniciar resolves the real directory (honors
  // NUVIO_DADOS), player_dir receives dados_dir() with dirArte as fallback: exactly the
  // two lines added to main.c by this fix.
  dados_iniciar(arte);
  player_dir(dados_dir()[0] ? dados_dir() : arte);

  snprintf(caminhoDados, sizeof caminhoDados, "%s/player.txt", dados);
  snprintf(caminhoArte,  sizeof caminhoArte,  "%s/player.txt", arte);

  if (!strcmp(argv[1], "escrever")) {
    player_abrir(0, NULL);   // reads the file (not there yet: it stays at the default)
    VideoLegendaEstilo *e = player_leg_estilo();
    e->cor = 3;          // azul (VIDEO_LEG_CORES: white,yellow,green,blue,...)
    e->borda = 2;         // sombra
    e->tamanho = 150;
    player_leg_estilo_mudou();   // WRITES it: this is what was going to the wrong folder
    printf("[teste] gravado: cor=%d borda=%d tamanho=%d\n", e->cor, e->borda, e->tamanho);
    return 0;
  }

  if (!strcmp(argv[1], "ler")) {
    // NEW PROCESS: legEstilo returns to the factory value (120,0,0,3,1,0,0,..) until
    // prefsLer() runs inside player_abrir.
    player_abrir(0, NULL);
    VideoLegendaEstilo *e = player_leg_estilo();
    FILE *fd;
    printf("[teste] lido: cor=%d borda=%d tamanho=%d\n", e->cor, e->borda, e->tamanho);
    if (e->cor != 3 || e->borda != 2 || e->tamanho != 150) {
      fprintf(stderr, "FALHOU: ajuste nao sobreviveu ao processo novo "
                       "(cor=%d borda=%d tamanho=%d, esperava 3/2/150)\n",
              e->cor, e->borda, e->tamanho);
      return 1;
    }
    fd = fopen(caminhoDados, "r");
    if (!fd) {
      fprintf(stderr, "FALHOU: player.txt nao esta na pasta de DADOS (%s)\n", caminhoDados);
      return 1;
    }
    fclose(fd);
    fd = fopen(caminhoArte, "r");
    if (fd) {
      fclose(fd);
      fprintf(stderr, "FALHOU: player.txt tambem foi escrito na pasta de ARTE (%s) — "
                       "a pasta errada continua recebendo o arquivo\n", caminhoArte);
      return 1;
    }
    printf("PASS: ajuste sobreviveu a um processo novo, gravado na pasta de dados.\n");
    return 0;
  }

  // Sign-fix migration: a leg_atraso saved before the fix (no
  // leg_atraso_sinal marker) is negated exactly once. "migrar" seeds the old
  // file and expects -1500; "migrado" (new process) expects it unchanged.
  if (!strcmp(argv[1], "migrar") || !strcmp(argv[1], "migrado")) {
    if (!strcmp(argv[1], "migrar")) {
      FILE *fw = fopen(caminhoDados, "w");
      assert(fw);
      fprintf(fw, "aspecto 0\nleg_atraso 1500\n");
      fclose(fw);
    }
    player_abrir(0, NULL);
    int a = player_leg_estilo()->atrasoMs;
    printf("[teste] %s: leg_atraso=%d\n", argv[1], a);
    if (a != -1500) { fprintf(stderr, "FALHOU: esperava -1500, veio %d\n", a); return 1; }
    return 0;
  }

  fprintf(stderr, "uso: %s escrever|ler|migrar|migrado\n", argv[0]);
  return 2;
}
