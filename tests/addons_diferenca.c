// WHAT THE "Sync addons" BUTTON (#360) SAYS after the account comes back.
// addons_diferenca compares the list from before with the one from after by URL: how
// many came in, how many went out and how many of those that stayed changed (on/off or
// order). A mistake here becomes a lying notice on the TV ("already up to date" with a
// new addon), which is exactly the complaint in the issue. It does NOT need a network.
//
//   bash tests/addons_diferenca.sh
#include <stdio.h>
// The real delivery has the watchstate_poda.sh harness; there is no journal here.
void wsenvio_podar(void) {}
void wsenvio_podar_addon(const char *base) { (void)base; }
#include <string.h>
#include "addons.h"
#include "fontecache.h"

// addons_definir_lista forgets the source cache when the list changes: there is no
// cache here, only the count.
void fontecache_vod_limpar(void) {}

static int falhas;
static void conferir(const char *caso, int e, int s, int m, int ee, int se, int me) {
  if (e != ee || s != se || m != me) {
    printf("FALHOU %s: +%d -%d ~%d (esperado +%d -%d ~%d)\n", caso, e, s, m, ee, se, me);
    falhas++;
  }
}
static AddonRemoto A(const char *url, int ativo) {
  AddonRemoto a;
  memset(&a, 0, sizeof a);
  snprintf(a.nome, sizeof a.nome, "%s", url);
  snprintf(a.url, sizeof a.url, "%s", url);
  a.ativo = ativo;
  return a;
}

int main(void) {
  int e, s, m;
  AddonRemoto antes[4], depois[4];
  antes[0] = A("https://a/manifest.json", 1);
  antes[1] = A("https://b/manifest.json", 1);
  antes[2] = A("https://c/manifest.json", 0);

  // igual: nada mudou
  memcpy(depois, antes, sizeof antes);
  addons_diferenca(antes, 3, depois, 3, &e, &s, &m);
  conferir("igual", e, s, m, 0, 0, 0);

  // one came in on the phone, one went out
  depois[0] = antes[0]; depois[1] = antes[2]; depois[2] = A("https://d/manifest.json", 1);
  addons_diferenca(antes, 3, depois, 3, &e, &s, &m);
  conferir("entrou-saiu", e, s, m, 1, 1, 0);

  // on/off on the phone: neither came in nor went out, but it changed
  memcpy(depois, antes, sizeof antes);
  depois[2].ativo = 1;
  addons_diferenca(antes, 3, depois, 3, &e, &s, &m);
  conferir("ligou", e, s, m, 0, 0, 1);

  // reordenado: troca de a e b
  depois[0] = antes[1]; depois[1] = antes[0]; depois[2] = antes[2];
  addons_diferenca(antes, 3, depois, 3, &e, &s, &m);
  conferir("ordem", e, s, m, 0, 0, 1);

  // the first sync of a TV with no list: everything came in
  addons_diferenca(antes, 0, depois, 3, &e, &s, &m);
  conferir("vazia-antes", e, s, m, 3, 0, 0);

  // the account removed everything (the app keeps the local one, but the account would say this)
  addons_diferenca(antes, 3, depois, 0, &e, &s, &m);
  conferir("vazia-depois", e, s, m, 0, 3, 0);

  // saidas NULL nao quebram
  addons_diferenca(antes, 3, depois, 3, NULL, NULL, NULL);

  // ROUND TRIP THROUGH THE MODULE: what addons_exportar returns after addons_definir_lista
  // is what sync.c compares. The same list again (the common case of the button) counts
  // nothing; the URL is compared as a base (without /manifest.json), the same on both ends.
  { AddonRemoto um[2], ex1[4], ex2[4];
    int n1, n2;
    um[0] = A("https://a/manifest.json", 1);
    um[1] = A("https://b/manifest.json", 1);
    addons_definir_lista(um, 2);
    n1 = addons_exportar(ex1, 4);
    addons_definir_lista(um, 2);
    n2 = addons_exportar(ex2, 4);
    addons_diferenca(ex1, n1, ex2, n2, &e, &s, &m);
    conferir("mesma-lista", e, s, m, 0, 0, 0);
    um[1] = A("https://e/manifest.json", 1);
    addons_definir_lista(um, 2);
    n2 = addons_exportar(ex2, 4);
    addons_diferenca(ex1, n1, ex2, n2, &e, &s, &m);
    conferir("troca-real", e, s, m, 1, 1, 0); }

  if (falhas) return 1;
  printf("addons_diferenca: ok\n");
  return 0;
}
