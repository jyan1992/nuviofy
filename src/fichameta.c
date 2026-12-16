#include "fichameta.h"
#include "dados.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Casa (2026-12-15): the file used to be one of 64 slots picked by an FNV hash of the key. On the Mi Box 56 of
// 64 were taken and pairs like tt9288030 / tt9327706 landed in the same slot (FNV modulo a power of two keeps
// colliding on keys that differ in a few digits), so each launch they evicted each other: read finds the
// other key, network, rewrite, twice per launch, with the flash taking 1-2 s per write. The file is now named
// after the key itself (one file per title); the regenerable cache directory is pruned by size.
#define FM_VAGAS 512   // only for the in-memory "already written this run" table below
#define FM_MAX_BYTES (256 * 1024)

static unsigned fnv(unsigned h, const char *s) {
  for (; *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; }
  return h;
}

static void nomeVaga(char *dst, size_t n, const char *chave) {
#ifndef NV_ANDROID
  // Casa (2026-12-15): only Android prunes ficha-*.json by size (androidcache.c). Elsewhere (web, IndexedDB)
  // keep the old 64 hashed slots so the directory stays bounded; the key stored inside the file still makes a
  // collision a plain cache miss.
  snprintf(dst, n, "ficha-%02u.json", fnv(2166136261u, chave) % 64u);
#else
  size_t k = (size_t)snprintf(dst, n, "ficha-"), lim = n > 6 ? n - 6 : 0;   // room for ".json"
  for (; *chave && k + 1 < lim; chave++) {
    unsigned char c = (unsigned char)*chave;
    dst[k++] = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ? (char)c : '_';
  }
  snprintf(dst + k, n - k, ".json");
#endif
}

// Casa (2026-12-15): the home enriches the same titles in several rounds at startup and each round could write
// the file again. Remember what each title last wrote in this run and skip a write that would put the same
// bytes back, or any write of the same title within a minute (this run already holds the newer body in
// memory; the disk copy only serves the next launch). The table is indexed by hash: a collision there only
// costs one extra write, never a lost one.
static unsigned ultimaGravada[FM_VAGAS], ultimaChave[FM_VAGAS];
static long ultimaQuando[FM_VAGAS];

// Formato: "<epoch>\n<chave>\n<corpo>".
char *fichameta_ler(const char *chave, long ttlSeg) {
  char nome[96], *raw, *nl1, *nl2, *r;
  long quando;
  nomeVaga(nome, sizeof nome, chave);
  raw = dados_ler(nome);
  if (!raw) return NULL;
  nl1 = strchr(raw, '\n');
  nl2 = nl1 ? strchr(nl1 + 1, '\n') : NULL;
  if (!nl2) { free(raw); return NULL; }
  *nl1 = 0; *nl2 = 0;
  quando = atol(raw);
  if (strcmp(nl1 + 1, chave) || time(NULL) - quando > ttlSeg || quando > time(NULL) + 60) {
    free(raw); return NULL;
  }
  r = strdup(nl2 + 1);
  free(raw);
  return r;
}

void fichameta_gravar(const char *chave, const char *corpo) {
  char nome[96], *buf;
  size_t n;
  if (!corpo || !*corpo || !chave) return;
  n = strlen(corpo);
  if (n > FM_MAX_BYTES) return;
  buf = malloc(n + strlen(chave) + 32);
  if (!buf) return;
  {
    unsigned hc = fnv(2166136261u, chave) | 1u;              // | 1: 0 means "nothing written yet"
    unsigned h = fnv(hc, corpo) | 1u;
    unsigned v = fnv(2166136261u, chave) % FM_VAGAS;
    long agora = (long)time(NULL);
    if (__atomic_load_n(&ultimaGravada[v], __ATOMIC_RELAXED) == h ||
        (__atomic_load_n(&ultimaChave[v], __ATOMIC_RELAXED) == hc &&
         agora - __atomic_load_n(&ultimaQuando[v], __ATOMIC_RELAXED) < 60)) { free(buf); return; }
    sprintf(buf, "%ld\n%s\n%s", agora, chave, corpo);
    nomeVaga(nome, sizeof nome, chave);
    if (dados_gravar_leve(nome, buf)) {
      __atomic_store_n(&ultimaGravada[v], h, __ATOMIC_RELAXED);
      __atomic_store_n(&ultimaChave[v], hc, __ATOMIC_RELAXED);
      __atomic_store_n(&ultimaQuando[v], agora, __ATOMIC_RELAXED);
    }
  }
  free(buf);
}
