// Recent searches: per-profile list on disk. Rules and reasons in buscasrec.h.
//
// FORMAT: text, one term per line, most recent first, with a comment line "#" at the top so
// anyone who opens the file over ssh on the TV knows what it is. Text and not binary for the same reason as
// bibliotecaui-p<N>.txt: ~500 bytes in the worst case (10 x 47), and reading with `cat` is worth more than any saving.
//
// WRITING BY dados_gravar (the atomic one, 700 ms flush on Tizen), and not
// dados_gravar_leve: it is user data, not re-obtainable cache, losing the list
// because the TV turned off 10 s after the search is exactly the defect to avoid. The
// cost is one write per CONFIRMED search (not per letter; see busca.c).
#include "buscasrec.h"
#include "dados.h"
#include "perfis.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// As far as buscasrec_esquecer sweeps. CONTA_PERFIL_MAX is 8 today; 16 covers
// twice that for the same reason as FONTEPREF_PERFIS in fontepref.c, they are
// dados_apagar on a file that almost never exists, zero cost.
#define BR_PERFIS 16

static char termos[BUSCASREC_MAX][BUSCASREC_TERMO];
static int  nTermos = 0;
static int  perfilCarregado = -1;   // -1 = nothing read yet

static const char *arquivo(int p) {
  static char nome[48];
  if (p <= 0) snprintf(nome, sizeof nome, "buscas.txt");
  else        snprintf(nome, sizeof nome, "buscas-p%d.txt", p);
  return nome;
}

// Copies `s` trimmed at the ends (space, tab, line break) into `dst`, and
// turns a control character in the MIDDLE into a space, a line break inside the term
// would split the record in two on the next read.
static void aparar(const char *s, char *dst, size_t tam) {
  const char *ini = s, *fim;
  size_t n, i;
  if (!s) { dst[0] = 0; return; }
  while (*ini == ' ' || *ini == '\t' || *ini == '\n' || *ini == '\r') ini++;
  fim = ini + strlen(ini);
  while (fim > ini && (fim[-1] == ' ' || fim[-1] == '\t' ||
                       fim[-1] == '\n' || fim[-1] == '\r')) fim--;
  n = (size_t)(fim - ini);
  if (n >= tam) n = tam - 1;
  for (i = 0; i < n; i++) {
    unsigned char c = (unsigned char)ini[i];
    dst[i] = c < 0x20 ? ' ' : (char)c;
  }
  dst[n] = 0;
}

// Case-INSENSITIVE equality only for ASCII: the on-screen keyboard only produces a-z0-9 and
// space, and the physical one goes through the same filter in busca_evento. A byte above
// 0x7F compares exactly, which is right for UTF-8 without a case table.
static int iguais(const char *a, const char *b) {
  for (;; a++, b++) {
    unsigned char x = (unsigned char)*a, y = (unsigned char)*b;
    if (x >= 'A' && x <= 'Z') x = (unsigned char)(x + 32);
    if (y >= 'A' && y <= 'Z') y = (unsigned char)(y + 32);
    if (x != y) return 0;
    if (!x) return 1;
  }
}

static void gravar(void) {
  char txt[64 + BUSCASREC_MAX * (BUSCASREC_TERMO + 1)];
  size_t k;
  int i;
  if (nTermos == 0) { dados_apagar(arquivo(perfilCarregado)); return; }
  k = (size_t)snprintf(txt, sizeof txt,
                       "# Buscas recentes deste perfil, mais recente primeiro.\n");
  for (i = 0; i < nTermos && k < sizeof txt; i++)
    k += (size_t)snprintf(txt + k, sizeof txt - k, "%s\n", termos[i]);
  dados_gravar(arquivo(perfilCarregado), txt);
}

// Reads the active profile if it has changed. A file edited by hand with a duplicate, a short term
// or more than 10 lines is SANITIZED on reading by the same rules as
// writing, the list in memory never breaks the contract of buscasrec.h.
static void garantir(void) {
  int p = perfis_ativo();
  char *b, *linha, *prox;
  if (p == perfilCarregado) return;
  perfilCarregado = p;
  nTermos = 0;
  b = dados_ler(arquivo(p));
  if (!b) return;
  for (linha = b; linha && *linha && nTermos < BUSCASREC_MAX; linha = prox) {
    char t[BUSCASREC_TERMO];
    int i, dup = 0;
    prox = strchr(linha, '\n');
    if (prox) *prox++ = 0;
    if (linha[0] == '#') continue;
    aparar(linha, t, sizeof t);
    if (strlen(t) < 2) continue;
    for (i = 0; i < nTermos && !dup; i++) dup = iguais(termos[i], t);
    if (dup) continue;
    memcpy(termos[nTermos++], t, sizeof t);
  }
  free(b);
}

int buscasrec_n(void) { garantir(); return nTermos; }

const char *buscasrec_termo(int i) {
  garantir();
  return (i >= 0 && i < nTermos) ? termos[i] : "";
}

int buscasrec_registrar(const char *termo) {
  char t[BUSCASREC_TERMO];
  int i, achou = -1;
  garantir();
  aparar(termo, t, sizeof t);
  if (strlen(t) < 2) return 0;
  for (i = 0; i < nTermos; i++)
    if (iguais(termos[i], t)) { achou = i; break; }
  // Already at the top with the SAME spelling: nothing changes, and not rewriting saves a
  // flush to IndexedDB on each entry into the results of the same search.
  if (achou == 0 && !strcmp(termos[0], t)) return 1;
  // Shifts down whoever was above the repeated one (or everyone, up to the ceiling,
  // if it is new) and puts the term at the top. The eleventh falls out.
  { int ate = achou >= 0 ? achou : (nTermos < BUSCASREC_MAX ? nTermos : BUSCASREC_MAX - 1);
    memmove(termos[1], termos[0], (size_t)ate * BUSCASREC_TERMO);
    if (achou < 0 && nTermos < BUSCASREC_MAX) nTermos++; }
  memcpy(termos[0], t, sizeof t);
  gravar();
  return 1;
}

void buscasrec_remover(int i) {
  garantir();
  if (i < 0 || i >= nTermos) return;
  memmove(termos[i], termos[i + 1], (size_t)(nTermos - i - 1) * BUSCASREC_TERMO);
  nTermos--;
  gravar();
}

void buscasrec_limpar(void) {
  garantir();
  nTermos = 0;
  gravar();
}

void buscasrec_esquecer(void) {
  int p;
  // ALL profiles, not just the active one: on signing out the profiles go away together
  // (perfis_esquecer), and a buscas-p3.txt that stayed would be read by the next
  // person who landed on profile 3 of their account. Same argument as
  // fontepref_esquecer.
  for (p = 0; p <= BR_PERFIS; p++) dados_apagar(arquivo(p));
  nTermos = 0;
  perfilCarregado = -1;
}
