// THE RAIL IN THE SCREENSHOTS (26/09, "when the sidebar is in pinned mode it cuts
// the interface"). The *_shot.c files draw ONLY the screen; in the app the rail is
// drawn over it in app.c, and that overlap was exactly what no screenshot showed.
// With NUVIO_RAIL set, the test turns on the requested mode and paints the menu
// over it, as the app does:
//
//   NUVIO_RAIL=fixa       collapseSidebar Fixa, modern bar off
//   NUVIO_RAIL=moderna    modern bar on (turns collapsing off)
//   NUVIO_RAIL=recolhida  the profile's factory default: no rail
//   NUVIO_RAIL=dinamica   Dinamica layout: only the bar pill at the top
//
// Without the variable nothing changes: the test keeps behaving as before. The
// mode goes in through the real path (an ajustes.txt read by ajustes_dir), in its
// OWN folder, and not in the test's NUVIO_DADOS: that one may hold an ajustes.txt
// the test wrote and that is not ours.
#ifndef NV_TESTS_RAIL_SHOT_H
#define NV_TESTS_RAIL_SHOT_H
#include "ajustes.h"
#include "menu.h"
#include "ilha.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "nvtmp.h"

static int rail_shot_ligado(void) {
  const char *m = getenv("NUVIO_RAIL");
  return m && *m;
}

// Reapplies the mode. Cheap (a two-line file) and idempotent: the test calls it
// before each capture, because some of them reread their own ajustes.txt in the
// middle of the script and that would put the rail back to the default.
static void rail_shot_aplicar(void) {
  static char dir[512];
  const char *m = getenv("NUVIO_RAIL");
  char caminho[600];
  FILE *f;
  if (!m || !*m) return;
  if (!dir[0]) {
    const char *t = getenv("TMPDIR");
    snprintf(dir, sizeof dir, "%s/nuvio-rail-shot-XXXXXX", t && *t ? t : nvt_dir());
    if (!mkdtemp(dir)) { dir[0] = 0; return; }
  }
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);
  f = fopen(caminho, "w");
  if (!f) return;
  // V_RAIL = { Recolhida, Fixa } and V_LIGA = { Ligado, Desligado }: the index
  // written is the list index, so "modernSidebar 0" means ON.
  fprintf(f, "collapseSidebar %d\nmodernSidebar %d\n",
          strcmp(m, "recolhida") ? 1 : 0, strcmp(m, "moderna") ? 1 : 0);
  // NUVIO_RAIL_OCULTOS=1 (#162): Guia and Agenda hidden, to see the bar with
  // fewer items.
  // NUVIO_RAIL=dinamica: Dinamica layout of the home, where the bar is the Apple TV
  // pill at the top left (menu.c) and there is no fixed rail.
  if (!strcmp(m, "dinamica")) fputs("homeLayoutLocal 2\n", f);
  // NUVIO_SHOT_EN=1 (English UI) and NUVIO_SHOT_FONTE=3 (Montserrat): the
  // owner's real Android TV. Without them this file would silently reset the
  // language and font the shot itself had written.
  if (getenv("NUVIO_SHOT_EN")) fputs("idioma 1\n", f);
  if (getenv("NUVIO_SHOT_FONTE")) fprintf(f, "fonteInterface %d\n", atoi(getenv("NUVIO_SHOT_FONTE")));
  { const char *o = getenv("NUVIO_RAIL_OCULTOS");
    if (o && *o == '1') fputs("menuGuiaLocal 1\nmenuAgendaLocal 1\n", f); }
  fclose(f);
  ajustes_dir(dir);
}

// Paints the rail over the frame already drawn, with `destino` lit.
static void rail_shot_relogio(void) {   // NUVIO_SHOT_RELOGIO=1: the clock island, as app.c draws it
  if (getenv("NUVIO_SHOT_RELOGIO")) {
    ilha_relogio_visivel(1);
    ilha_posicionar(1);
    ilha_desenhar(SDL_GetTicks());
  }
}
static void rail_shot_desenhar(int destino) {
  if (!rail_shot_ligado()) { rail_shot_relogio(); return; }
  menu_definir_destino(destino);
  { const char *m = getenv("NUVIO_RAIL");
    if (m && !strcmp(m, "dinamica")) {   // the pill fades in like app.c asks for it
      int k;
      menu_pilula_mostrar(1.0f);
      for (k = 0; k < 30; k++) menu_atualizar(1.0f / 60.0f, SDL_GetTicks());
    } }
  menu_desenhar(SDL_GetTicks());
  rail_shot_relogio();
}
#endif
