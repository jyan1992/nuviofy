#include "arranque.h"
#ifdef NV_WEBOS
#include "queda.h"
#include "avisos.h"
#include "ajustes.h"
#include <stdlib.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#define ARQ_ETAPA   "/tmp/nuvio-arranque.txt"
#define ARQ_ANTES   "/tmp/nuvio-arranque-anterior.txt"
#define ARQ_QUEDA   "/tmp/nuvio-queda-arranque.txt"
#define ARQ_PEND    "/tmp/nuvio-arranque-pendente.txt"  // report not sent yet
#define ARQ_FIM     "quadro-1"   // passou daqui = nao e falha de arranque
// Cap on the previous report that goes along (the pending one builds up at every opening without network).
#define ARRANQUE_ANTIGO_MAX 6144

void arranque_etapa(const char *nome) {
  char b[96];
  int n = snprintf(b, sizeof b, "%s t=%ld\n", nome, (long)time(NULL));
  int fd = open(ARQ_ETAPA, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0 || n <= 0) { if (fd >= 0) close(fd); return; }
  if (write(fd, b, (size_t)n) < 0) { /* no trace, that is all */ }
  close(fd);
}

// Before any other constructor (the default is 65535; libtorrent and FFmpeg are in the
// binary, and their static C++ runs in that range).
__attribute__((constructor(101)))
static void arranqueConstrutor(void) {
  rename(ARQ_ETAPA, ARQ_ANTES);
  arranque_etapa("construtores");
  queda_armar(ARQ_QUEDA);
}

// Called by avisos_iniciar after re-arming the handler for <dados>/queda.txt: the report
// still goes to the fixed file in /tmp as well.
void arranque_espelhar_queda(void) { queda_espelho(ARQ_QUEDA); }

static char *relatoPendente;
static char relatoTv[64];

void arranque_relatar(void) {
  char b[160] = "", linhaTv[256] = "";
  struct utsname u;
  char mem[64] = "", kern[160] = "";
  char *rq = NULL; size_t nrq = 0;
  FILE *f = fopen(ARQ_ANTES, "r"), *m;
  int morreuNoArranque, temQueda;
  if (f) { if (!fgets(b, sizeof b, f)) b[0] = 0; fclose(f); unlink(ARQ_ANTES); }
  f = fopen("/proc/meminfo", "r");
  if (f) { char l[96]; unsigned long kb;
    while (fgets(l, sizeof l, f))
      if (sscanf(l, "MemTotal: %lu", &kb) == 1) { snprintf(mem, sizeof mem, "MemTotal=%luMB", kb / 1024); break; }
    fclose(f); }
  if (uname(&u) == 0) snprintf(kern, sizeof kern, "[arranque] kernel=%s %s %s\n", u.release, u.machine, mem);
  fputs(kern, stdout);
  b[strcspn(b, "\n")] = 0;
  morreuNoArranque = b[0] && strncmp(b, ARQ_FIM, sizeof ARQ_FIM - 1) != 0;
  if (morreuNoArranque) printf("[arranque] sessao anterior parou na etapa: %s\n", b);
  // The crash report goes to the log AND to its own text (open_memstream), which is what
  // the start-up send carries.
  m = open_memstream(&rq, &nrq);
  temQueda = queda_relatar_em(ARQ_QUEDA, m ? m : stdout);
  if (m) { fclose(m); if (rq) fputs(rq, stdout); }
  fflush(stdout);
  if (morreuNoArranque || temQueda) {
    FILE *p;
    char *novo, *antigo = NULL;
    size_t nAntigo = 0, cap;
    long tamPend = 0;
    // A report that did not go out (no network) stays in ARQ_PEND and goes along with the
    // next one. The NEW report (rq) is never cut: the previous one is what fits under a cap,
    // and of it the TAIL is kept (the most recent crash, with the [tv] and the stack), from
    // the start of a line. If it was cut, it says so in the log.
    p = fopen(ARQ_PEND, "r");
    if (p) {
      if (fseek(p, 0, SEEK_END) == 0) tamPend = ftell(p);
      if (tamPend > 0) {
        long ini = tamPend > ARRANQUE_ANTIGO_MAX ? tamPend - ARRANQUE_ANTIGO_MAX : 0;
        antigo = malloc((size_t)(tamPend - ini) + 1);
        if (antigo && fseek(p, ini, SEEK_SET) == 0) {
          nAntigo = fread(antigo, 1, (size_t)(tamPend - ini), p);
          antigo[nAntigo] = 0;
          if (ini > 0) {
            char *nl = memchr(antigo, '\n', nAntigo);
            if (nl) { nAntigo -= (size_t)(nl + 1 - antigo); memmove(antigo, nl + 1, nAntigo + 1); }
            printf("[arranque] relato anterior cortado: %ld -> %zu bytes (fica o fim)\n", tamPend, nAntigo);
          }
        } else if (antigo) { free(antigo); antigo = NULL; nAntigo = 0; }
      }
      fclose(p);
    }
    avisos_tv_linha(linhaTv, sizeof linhaTv, relatoTv, sizeof relatoTv);
    // Everything that comes in, measured: no snprintf silently cutting the new report.
    cap = nAntigo + (rq ? nrq : 0) + sizeof linhaTv + sizeof kern + sizeof b + 160;
    novo = malloc(cap);
    if (novo) {
      int l = snprintf(novo, cap, "%s%s%s\n%s%s%s%s%s\n",
               nAntigo ? "--- relato anterior sem envio ---\n" : "",
               tamPend > (long)nAntigo && nAntigo ? "[arranque] (relato anterior aparado, fica o fim)\n" : "",
               antigo ? antigo : "", linhaTv[0] ? linhaTv : "[tv] ?",
               kern[0] ? "\n" : "", kern,
               b[0] ? "[arranque] ultima etapa: " : "[arranque] sem rastro de etapa", b);
      if (l > 0 && (size_t)l < cap && rq) memcpy(novo + l, rq, nrq + 1);
      relatoPendente = novo;
      p = fopen(ARQ_PEND, "w");
      if (p) { fputs(novo, p); fclose(p); }
    }
    free(antigo);
    fflush(stdout);
  }
  free(rq);
}

// AFTER rede_preparar, BEFORE app_iniciar (main.c). It only sends when the previous
// session died at start-up (report above) and ONLY with "Send records by itself" on: that
// is the device's consent, and the report may contain the model's name. Once per report:
// erases ARQ_PEND on confirmation; if it fails, the text stays for the next opening (no
// loop, no retry now).
void arranque_enviar(void) {
  char *r = relatoPendente;
  relatoPendente = NULL;
  if (!r) return;
  if (!ajustes_envio_auto()) {
    printf("[arranque] relato de falha guardado, envio automatico desligado\n"); fflush(stdout);
    free(r); return;
  }
  arranque_etapa("enviar-relato");
  if (avisos_enviar_arranque(r, relatoTv[0] ? relatoTv : "webos", 4)) unlink(ARQ_PEND);
  free(r);
}
#else
void arranque_etapa(const char *nome) { (void)nome; }
void arranque_relatar(void) {}
void arranque_enviar(void) {}
void arranque_espelhar_queda(void) {}
#endif
