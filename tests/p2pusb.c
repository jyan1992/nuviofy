// #205: P2P engine cache on a USB pendrive. Builds a fake "pendrive" (directory with a writable volume and a read-only one), injects it as an extra base of the scan and proves:
//   1. the writable volume is chosen; the read-only one gets no junk;
//   2. the chosen root is remembered and used by the summary (statvfs on the parent);
//   3. pendrive removed -> falls back to the internal one (the setting's promise);
//   4. turning the setting off erases the p2p/ folder left on the pendrive;
//   5. with no volume at all -> usb_presente = 0;
//   6. limpar_sobra with the setting not yet read (boot) erases the leftover on the
//      pendrive AND the internal one in the same pass (P1: only one was scheduled);
//   7. definir_usb(0) on every frame does not drop the ~2 s cache of usb_presente
//      (P2: the UI was rescanning /tmp/usb on each frame);
//   8. the person's own p2p/ (Movies/p2p, p2p/ at the volume root, with no .nuvio) survives
//      boot even with the setting on Interno (usbPreferido stays 0);
//   9. USB allocation never adopts an unmarked user directory, even after
//      the presence probe cached its path.
//
//   bash tests/p2pusb.sh
#include "p2pmotor.h"
#include "p2p.h"
#include "rede.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

static char dados[700];

static int p2pEnabled = 1;
int ajustes_p2p_ligado(void) { return p2pEnabled; }
const char *ajustes_p2p_url(void) { return ""; }
void debrid_episodio(int *t, int *e) { *t = 0; *e = 0; }
const char *dados_dir(void) { return dados; }
char *rede_baixar_st(const char *u, int s, const char *const *c, int *st) { (void)u; (void)s; (void)c; if (st) *st = 0; return NULL; }
char *rede_postar_st(const char *u, int s, const char *const *c, const char *b, int *st) { (void)u; (void)s; (void)c; (void)b; if (st) *st = 0; return NULL; }
char *rede_baixar_trecho_st(const char *u, int s, long long a, long long b, long *t, int *st, int *e, char *f, unsigned n) {
  (void)u; (void)s; (void)a; (void)b; (void)t; (void)e; (void)f; (void)n; if (st) *st = 0; return NULL; }
int rede_pedir(const RedePedido *p, RedeResposta *r) { (void)p; r->erro = REDE_INDISPONIVEL; return 0; }
void rede_resposta_limpar(RedeResposta *r) { (void)r; }

// Minimal fake engine: p2pmotor_resumo only needs versao().
static const char *vFake(void) { return "teste"; }
static int internalAttempt;
static int createInternal(const P2pmConfig *c, void **m) {
  char expected[800];
  (void)m;
  snprintf(expected, sizeof expected, "%s/p2p/cache", dados);
  assert(!strcmp(c->cache, expected));
  internalAttempt = 1;
  return -1;   // Stop after verifying allocation; no running engine needed.
}
static int usbLowSpace(const char *path, uint64_t *freeBytes) {
  *freeBytes = !strcmp(path, dados) ? 8ull << 30 : 1;
  return 0;
}
static const P2pmOps OPS = { .versao = vFake, .criar = createInternal };

static int existe(const char *p) { struct stat st; return lstat(p, &st) == 0; }

// Espera ate `ms` pelo fio de limpeza apagar `p`. 1 sumiu.
static int someAte(const char *p, unsigned ms) {
  unsigned esperou = 0;
  while (esperou < ms) {
    if (!existe(p)) return 1;
    usleep(20000);
    esperou += 20;
  }
  return 0;
}

int main(int argc, char **argv) {
  char mnt[700], vol[760], ro[760], det[64];
  assert(argc > 2);
  snprintf(dados, sizeof dados, "%s/dados", argv[1]);
  mkdir(dados, 0755);
  snprintf(mnt, sizeof mnt, "%s", argv[2]);
  snprintf(vol, sizeof vol, "%s/vol", mnt);
  snprintf(ro, sizeof ro, "%s/ro", mnt);
  mkdir(vol, 0755);
  mkdir(ro, 0555);
  chmod(mnt, 0555);   // the "mount root" is no use: the scan goes down to the volumes
  p2pmotor_teste_injetar(&OPS, NULL, NULL, NULL, 0);
  p2pmotor_teste_usb_base(mnt);
  p2pmotor_definir_usb(1);

  // 1. volume gravavel escolhido; o somente-leitura nao ganha p2p/ de lixo.
  assert(p2pmotor_usb_presente());
  assert(!existe(strcat(strcpy((char[760]){0}, ro), "/p2p")));

  // 2. the chosen root was remembered and the summary measures statvfs on its parent.
  assert(p2pmotor_resumo(det, sizeof det) == P2P_OK);

  // 4. turning it off erases the folder the scan created on the pendrive.
  {
    char p2pdir[780];
    snprintf(p2pdir, sizeof p2pdir, "%s/p2p", vol);
    assert(existe(p2pdir));   // scan criar=1 (pastas do resumo) a deixou
    assert(existe(strcat(strcpy((char[800]){0}, p2pdir), "/.nuvio")));
    p2pmotor_definir_usb(0);
    assert(someAte(p2pdir, 5000));
    p2pmotor_definir_usb(1);
  }

  // Repeated summaries must not rewrite the ownership marker.
  {
    char marker[800], contents[32];
    FILE *fp;
    assert(p2pmotor_resumo(det, sizeof det) == P2P_OK);
    snprintf(marker, sizeof marker, "%s/p2p/.nuvio", vol);
    fp = fopen(marker, "w"); assert(fp); fputs("unchanged\n", fp); fclose(fp);
    assert(p2pmotor_resumo(det, sizeof det) == P2P_OK);
    fp = fopen(marker, "r"); assert(fp);
    assert(fgets(contents, sizeof contents, fp)); fclose(fp);
    assert(!strcmp(contents, "unchanged\n"));
    p2pmotor_definir_usb(0);
    snprintf(marker, sizeof marker, "%s/p2p", vol);
    assert(someAte(marker, 5000));
    p2pmotor_definir_usb(1);
  }

  // 3. pendrive removed in the middle: summary falls back to the internal one, no error.
  chmod(vol, 0555);
  p2pmotor_teste_usb_base(mnt);   // re-scan da mesma base (agora toda 0555)
  assert(p2pmotor_resumo(det, sizeof det) == P2P_OK);
  assert(!p2pmotor_usb_presente());   // vol 0555: no longer serves

  // 5. base inexistente: nada de pendrive.
  p2pmotor_teste_usb_base("/nao/existe/usb");
  chmod(vol, 0755);
  assert(!p2pmotor_usb_presente());
  p2pmotor_definir_usb(0);

  // 6. boot: limpar_sobra runs BEFORE ajustes_dir (usbPreferido=0). Leftover
  // on the pendrive and on the internal one in the same pass: both disappear.
  {
    char usbp[780], intp[780], f[800];
    FILE *fp;
    snprintf(usbp, sizeof usbp, "%s/p2p", vol);
    snprintf(intp, sizeof intp, "%s/p2p", dados);
    mkdir(usbp, 0755);
    mkdir(intp, 0755);
    snprintf(f, sizeof f, "%s/.nuvio", usbp); fp = fopen(f, "w"); assert(fp); fputs("nuvio\n", fp); fclose(fp);
    snprintf(f, sizeof f, "%s/peca.bin", usbp); fp = fopen(f, "w"); assert(fp); fputs("x", fp); fclose(fp);
    snprintf(f, sizeof f, "%s/peca.bin", intp); fp = fopen(f, "w"); assert(fp); fputs("x", fp); fclose(fp);
    p2pmotor_teste_usb_base(mnt);
    p2pmotor_limpar_sobra();
    assert(someAte(usbp, 5000));
    assert(someAte(intp, 5000));
  }

  // 7. UI idle on Interno calls definir_usb(0) every frame: the ~2 s cache of
  // usb_presente has to hold (without this, every frame rescanned).
  {
    char vaz[700], v2[760];
    int i;
    snprintf(vaz, sizeof vaz, "%s/vazio", mnt);
    p2pmotor_teste_usb_base(vaz);
    assert(!p2pmotor_usb_presente());           // mede e lembra "nao"
    mkdir(vaz, 0755);
    snprintf(v2, sizeof v2, "%s/vol2", vaz);
    mkdir(v2, 0755);                           // agora ha volume gravavel
    for (i = 0; i < 200; i++) p2pmotor_definir_usb(0);
    assert(!p2pmotor_usb_presente());          // cache de 2 s segurou
  }

  // 8. boot, setting still on Interno: the person's p2p/ (zero bytes, no .nuvio)
  // is not leftover. Movies/p2p and a p2p/ at the volume root must carry on existing.
  // The marked leftover goes in the same pass: it is the queue drain, with no blind sleep.
  {
    char movies[780], rootp[780], nossa[780], filme[800], f[800];
    FILE *fp;
    struct stat st;
    memset(f, 0, sizeof f);
    snprintf(movies, sizeof movies, "%s/Movies/p2p", vol);
    snprintf(rootp, sizeof rootp, "%s/p2p", vol);
    snprintf(nossa, sizeof nossa, "%s/owned/p2p", mnt);
    assert(mkdir(strcat(strcpy(f, vol), "/Movies"), 0755) == 0);
    assert(mkdir(movies, 0755) == 0);
    assert(mkdir(rootp, 0755) == 0);
    memset(f, 0, sizeof f);
    assert(chmod(mnt, 0755) == 0);
    assert(mkdir(strcat(strcpy(f, mnt), "/owned"), 0755) == 0);
    assert(chmod(mnt, 0555) == 0);
    assert(mkdir(nossa, 0755) == 0);
    snprintf(filme, sizeof filme, "%s/filme.mkv", movies);
    fp = fopen(filme, "w"); assert(fp); fclose(fp);
    snprintf(filme, sizeof filme, "%s/meu.bin", rootp);
    fp = fopen(filme, "w"); assert(fp); fclose(fp);
    snprintf(filme, sizeof filme, "%s/.nuvio", nossa);
    fp = fopen(filme, "w"); assert(fp); fputs("nuvio\n", fp); fclose(fp);
    p2pmotor_teste_usb_base(mnt);
    p2pmotor_limpar_sobra();
    assert(someAte(nossa, 5000));              // fila drenou
    snprintf(filme, sizeof filme, "%s/filme.mkv", movies);
    assert(lstat(filme, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 0);
    snprintf(filme, sizeof filme, "%s/meu.bin", rootp);
    assert(lstat(filme, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 0);
    assert(lstat(movies, &st) == 0 && S_ISDIR(st.st_mode));
    assert(lstat(rootp, &st) == 0 && S_ISDIR(st.st_mode));
  }

  // 9. A cached presence probe must not authorize ownership of user data.
  {
    char base[780], oldp[800], marca[820];
    FILE *fp;
    snprintf(base, sizeof base, "%s-solo", argv[2]);   // fora de dados_dir e do mnt 0555
    snprintf(oldp, sizeof oldp, "%s/p2p", base);
    assert(mkdir(base, 0755) == 0);
    assert(mkdir(oldp, 0755) == 0);
    snprintf(marca, sizeof marca, "%s/velha.bin", oldp);
    fp = fopen(marca, "w"); assert(fp); fclose(fp);
    p2pmotor_teste_usb_base(base);
    p2pmotor_definir_usb(1);
    assert(p2pmotor_usb_presente());
    assert(p2pmotor_resumo(marca, sizeof marca) == P2P_OK);
    snprintf(marca, sizeof marca, "%s/.nuvio", oldp);
    assert(!existe(marca));
    snprintf(marca, sizeof marca, "%s/p2p", oldp);
    assert(!existe(marca));
    p2pmotor_teste_usb_base(base);   // Also cover allocation without a presence probe.
    assert(p2pmotor_resumo(marca, sizeof marca) == P2P_OK);
    snprintf(marca, sizeof marca, "%s/.nuvio", oldp);
    assert(!existe(marca));
    p2pmotor_definir_usb(0);
    snprintf(marca, sizeof marca, "%s/velha.bin", oldp);
    assert(existe(marca));
    assert(unlink(marca) == 0);
    assert(rmdir(oldp) == 0);
    assert(rmdir(base) == 0);
  }
  // Cleanup with USB preferred must not create and delete a fresh cache.
  {
    char base[780];
    struct stat st;
    struct utimbuf times = { .actime = 1000000000, .modtime = 1000000000 };
    snprintf(base, sizeof base, "%s-clean", argv[2]);
    assert(mkdir(base, 0755) == 0);
    p2pmotor_teste_usb_base(base);
    p2pmotor_definir_usb(1);
    assert(utime(base, &times) == 0);
    p2pmotor_limpar_sobra();
    assert(stat(base, &st) == 0 && st.st_mtime == times.modtime);
    p2pmotor_definir_usb(0);
    assert(rmdir(base) == 0);
  }
  // Disabling USB after presence alone must preserve an unmarked directory.
  {
    char base[780], user[800];
    snprintf(base, sizeof base, "%s-disable", argv[2]);
    snprintf(user, sizeof user, "%s/p2p", base);
    assert(mkdir(base, 0755) == 0);
    assert(mkdir(user, 0755) == 0);
    p2pmotor_teste_usb_base(base);
    p2pmotor_definir_usb(1);
    assert(p2pmotor_usb_presente());
    p2pmotor_definir_usb(0);
    assert(!someAte(user, 500));
    assert(rmdir(user) == 0);
    assert(rmdir(base) == 0);
  }
  // Presence probes preserve both existing files and symlink targets.
  {
    char base[780], probe[800], target[800], contents[32];
    FILE *fp;
    struct stat st;
    snprintf(base, sizeof base, "%s-probe", argv[2]);
    snprintf(probe, sizeof probe, "%s/.escrita", base);
    snprintf(target, sizeof target, "%s/user", base);
    assert(mkdir(base, 0755) == 0);
    for (int link = 0; link < 2; link++) {
      fp = fopen(link ? target : probe, "w"); assert(fp);
      fputs("preserve\n", fp); fclose(fp);
      if (link) assert(symlink(target, probe) == 0);
      p2pmotor_teste_usb_base(base);
      assert(p2pmotor_usb_presente());
      fp = fopen(probe, "r"); assert(fp);
      assert(fgets(contents, sizeof contents, fp)); fclose(fp);
      assert(!strcmp(contents, "preserve\n"));
      assert(lstat(probe, &st) == 0);
      assert(link ? S_ISLNK(st.st_mode) : S_ISREG(st.st_mode));
      assert(unlink(probe) == 0);
    }
    assert(unlink(target) == 0);
    assert(rmdir(base) == 0);
  }
  // A full USB must retry internal storage instead of selecting itself again.
  {
    char base[780], url[800];
    snprintf(base, sizeof base, "%s-full", argv[2]);
    assert(mkdir(base, 0755) == 0);
    p2pmotor_teste_injetar(&OPS, usbLowSpace, NULL, NULL, 0);
    p2pmotor_teste_usb_base(base);
    p2pmotor_definir_usb(1);
    assert(p2pmotor_resolver("0123456789012345678901234567890123456789",
                            -1, NULL, 0, 0, url, sizeof url) == P2P_ERR_MOTOR);
    assert(internalAttempt);
    p2pmotor_definir_usb(0);
    assert(rmdir(base) == 0);
  }
  puts("ok");
  return 0;
}
