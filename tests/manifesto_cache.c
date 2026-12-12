// The ONE manifest cache (desc_manifesto_cache_obter/guardar, descoberta.h).
//
// Born from the unification of the capability probe in addons.c (addons_sondar_manifestos) and the
// discovery's manifest download (descoberta.c: maniLargar/fioManifesto). Both now use the SAME table
// (maniCache, protected by maniTrava inside descoberta.c). This test proves the contract both sides
// depend on, without having to assemble the add-ons tree or talk to the real network.
//
// It ONLY LINKS descoberta.c: neither of the two public functions calls the network, addons.c, SDL,
// ajustes, rows, collections, trakt or the cloud, only the file's own static lock and table. Linking
// with -dead_strip (see manifesto_cache.sh, same recipe as tests/homepos.sh) discards the rest of
// descoberta.c that is not reachable from here, so none of these external symbols needs a stub.
#include "../src/descoberta.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// SIMULATES A CALLER (the probe OR the discovery): it queries the cache; on a miss, it "downloads"
// (really it only increments `downloads` and makes up a body) and stores the result for the next
// caller. It is exactly the pair of calls that sondar() (addons.c) and maniLargar()/fioManifesto()
// (descoberta.c) make today, only without the real network. Hence the test proves "same url and
// version = one download" without needing a network stub tied to the rest of the app.
static int downloads;

static char *pedir(const char *url, unsigned versao) {
  char *corpo = desc_manifesto_cache_obter(url, versao);
  if (corpo) return corpo;
  downloads++;
  { char buf[64];
    snprintf(buf, sizeof buf, "{\"id\":\"addon-%u\"}", versao);
    corpo = strdup(buf); }
  desc_manifesto_cache_guardar(url, versao, corpo);
  return corpo;
}

int main(void) {
  char *a, *b, *c;

  // Two "calls" with the SAME url and version: only one download is made. This is the case that
  // motivated the unification: addonsui.c/guia.c calling addons_sondar_manifestos() after the discovery
  // had already downloaded the same add-on in this same version of the list.
  downloads = 0;
  a = pedir("https://addon/manifest.json", 7);
  assert(downloads == 1);
  b = pedir("https://addon/manifest.json", 7);
  assert(downloads == 1);
  assert(a && b && !strcmp(a, b));
  free(a); free(b);

  // Different URL: finds nothing for the first, and makes its OWN download.
  downloads = 0;
  a = pedir("https://um/manifest.json", 1);
  b = pedir("https://outro/manifest.json", 1);
  assert(downloads == 2);
  free(a); free(b);

  // SAME url, DIFFERENT version: the add-on list changed (enable/disable, install, remove) and the old
  // entry is stale. It must download again, never hand over the body of the old version.
  downloads = 0;
  a = pedir("https://addon/manifest.json", 1);
  b = pedir("https://addon/manifest.json", 2);
  assert(downloads == 2);
  assert(strcmp(a, b) != 0);
  free(a); free(b);

  // desc_manifesto_cache_guardar DOES NOT TAKE OWNERSHIP: the caller remains the owner of the original
  // body and may free it at once, without the cache keeping a dangling pointer (a use-after-free if
  // the copy were not a real one).
  { char *original = strdup("{\"id\":\"x\"}");
    desc_manifesto_cache_guardar("https://posse/manifest.json", 9, original);
    free(original);   // se guardar() tivesse tomado posse, isto seria duplo free adiante
    c = desc_manifesto_cache_obter("https://posse/manifest.json", 9);
    assert(c && !strcmp(c, "{\"id\":\"x\"}"));
    free(c); }

  // NULL or empty body: guardar() records nothing (and does not bring the process down).
  desc_manifesto_cache_guardar("https://vazio/manifest.json", 1, NULL);
  desc_manifesto_cache_guardar("https://vazio/manifest.json", 1, "");
  assert(desc_manifesto_cache_obter("https://vazio/manifest.json", 1) == NULL);

  // URL never stored: a clean miss, no memory garbage.
  assert(desc_manifesto_cache_obter("https://nunca/manifest.json", 1) == NULL);

  printf("PASS: cache unica de manifesto (obter/guardar) — %d asserts\n", 1);
  return 0;
}
