#ifndef NV_ARTEFALTA_H
#define NV_ARTEFALTA_H
// ART THAT THE .tpk UPDATE DID NOT BRING (#290).
//
// On native Samsung the self-update replaces ONLY libnuvio.so (atualizacao.c); the package's
// res/ stays that of the installation. Every icon, logo or mark that entered the repository
// after the version installed by the .tpk is missing from disk, and the new code asks for it.
// Measured on the D1 (06/10, tizen-tpk 2.0.x): 14 people with "[tex] decode falhou (Couldn't
// open .../res/art/icones/pl_pause-f.png: No such file)". The player buttons and the title-page
// ones (Explore, Watch trailer) appeared as empty circles.
//
// Output: the file missing from res/art comes from the SAME tag on GitHub
// (raw.githubusercontent.com/.../v<version>/deploy/app/art/<rest>), through the usual art cache:
// downloaded once, kept on disk. A version "dev" or with anything beyond digits and dots has no
// tag: it returns 0 and the icon is missing as before.
//
// Pure function (no I/O), tested in tests/artefalta.c.
#include <stdio.h>
#include <string.h>

#define ARTE_RAIZ_PACOTE "/res/art/"
#include "nuviofyrepo.h"
#define ARTE_RAIZ_REMOTA NV_REPO_RAW_TAG

static inline int arte_url_remota(const char *caminho, const char *versao, char *dst, size_t tam) {
  const char *p, *v;
  int n;
  if (!caminho || !versao || !dst || tam == 0) return 0;
  if (!versao[0] || versao[0] < '0' || versao[0] > '9') return 0;
  for (v = versao; *v; v++) if (!((*v >= '0' && *v <= '9') || *v == '.')) return 0;
  if (!strncmp(caminho, "http://", 7) || !strncmp(caminho, "https://", 8)) return 0;
  p = strstr(caminho, ARTE_RAIZ_PACOTE);
  if (!p) return 0;
  p += strlen(ARTE_RAIZ_PACOTE);
  if (!*p || strstr(p, "..") || strchr(p, '?') || strchr(p, '#') || strchr(p, ' ')) return 0;
  n = snprintf(dst, tam, "%s%s/deploy/app/art/%s", ARTE_RAIZ_REMOTA, versao, p);
  if (n < 0 || (size_t)n >= tam) { dst[0] = 0; return 0; }
  return 1;
}

#endif
