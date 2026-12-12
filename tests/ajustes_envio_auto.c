// #149: "ENVIAR REGISTROS SOZINHO" DOES NOT STAY ON.
//
// The report: "after turning it on, it goes back to off every time I close the app".
// The setting sits OUTSIDE the positional vector `valor[]` (the last entries of the
// enum stay at zero in the partial initialization, and 0 means ON in V_LIGA), and the
// factory default, off, was written in ajustes_iniciar(). That function runs EVERY
// TIME the Settings screen opens, after ajustes_dir() has already read the file: the
// person's choice was erased on the next opening of the screen, and the next save
// took "off" to disk. It is the same defect as #82/#86 (trailer autoplay), in the same place.
//
// The patch existed because the vector was seven slots short (the Stalker and Xtream
// rows) and the default written into it fell on another option. The default now lives
// in the vector: ON from the factory (owner decision, 26/09/2026).
//
// This test reads the disk the way startup does (ajustes_dir without the screen open)
// and opens the screen twice, checking the value and what stays saved.
#include "../src/ajustes.c"
#include "nvtmp.h"
#include <assert.h>
#include <unistd.h>

static void escrever(const char *caminho, const char *conteudo) {
  FILE *f = fopen(caminho, "w");
  assert(f);
  fputs(conteudo, f);
  fclose(f);
}

// Value of "envioAuto" in the file; -1 if the line does not exist.
static int noDisco(const char *caminho) {
  char linha[96];
  int v = -1, x;
  FILE *f = fopen(caminho, "r");
  if (!f) return -1;
  while (fgets(linha, sizeof linha, f))
    if (sscanf(linha, "envioAuto %d", &x) == 1) v = x;
  fclose(f);
  return v;
}

int main(void) {
  char dir[NVT_MAX]; nvt_set(dir, sizeof dir, "/nuvio-aj-envio-XXXXXX");
  char caminho[700];
  assert(mkdtemp(dir));
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);

  // 0. ONE-TIME MIGRATION (1.5.1): whoever comes from 1.5.0 with "off" on disk (almost
  //    always saved by the defect) goes back to ON ONCE; the envio-151.txt marker
  //    prevents a second time. Own directory, no marker.
  { char d0[NVT_MAX], c0[700], m0[700]; nvt_set(d0, sizeof d0, "/nuvio-aj-envio0-XXXXXX");
    FILE *mf;
    assert(mkdtemp(d0));
    snprintf(c0, sizeof c0, "%s/ajustes.txt", d0);
    snprintf(m0, sizeof m0, "%s/envio-151.txt", d0);
    escrever(c0, "envioAuto 1\n");
    ajustes_dir(d0);
    assert(ajustes_envio_auto());
    assert(noDisco(c0) == 0);
    mf = fopen(m0, "r"); assert(mf); fclose(mf);
    // After the migration, turning it off works again and survives startup.
    escrever(c0, "envioAuto 1\n");
    ajustes_dir(d0);
    assert(!ajustes_envio_auto());
    unlink(c0); unlink(m0);
    { char t0[700]; snprintf(t0, sizeof t0, "%s/ajustes.tmp", d0); unlink(t0); }
    rmdir(d0); }

  // 1. Startup with no line in the file: ON from the factory, and opening the screen
  //    does not change that.
  escrever(caminho, "idioma 0\n");
  ajustes_dir(dir);
  assert(ajustes_envio_auto());
  ajustes_iniciar();
  assert(ajustes_envio_auto());

  // 1b. Whoever turned it off (envioAuto 1) stays off after opening the screen.
  escrever(caminho, "envioAuto 1\n");
  ajustes_dir(dir);
  assert(!ajustes_envio_auto());
  ajustes_iniciar();
  assert(!ajustes_envio_auto());

  // 2. Startup with the choice saved (envioAuto 0 = on): stays on at startup and after
  //    opening the screen, once and twice.
  escrever(caminho, "envioAuto 0\n");
  ajustes_dir(dir);
  assert(ajustes_envio_auto());
  ajustes_iniciar();
  assert(ajustes_envio_auto());
  ajustes_iniciar();
  assert(ajustes_envio_auto());

  // 3. Turning it on from the screen (or from the Tizen card) saves it; opening the screen
  //    again does not undo it, and the disk keeps "on" for the next startup.
  ajustes_definir_envio_auto(0);
  assert(!ajustes_envio_auto());
  ajustes_definir_envio_auto(1);
  ajustes_iniciar();
  assert(ajustes_envio_auto());
  assert(noDisco(caminho) == 0);

  // 4. Turning it off also sticks.
  ajustes_definir_envio_auto(0);
  ajustes_iniciar();
  assert(!ajustes_envio_auto());
  assert(noDisco(caminho) == 1);

  unlink(caminho);
  { char tmp[700]; snprintf(tmp, sizeof tmp, "%s/ajustes.tmp", dir); unlink(tmp);
    snprintf(tmp, sizeof tmp, "%s/envio-151.txt", dir); unlink(tmp); }
  rmdir(dir);
  puts("ajustes_envio_auto: ok");
  return 0;
}
