// Casa (2026-12-15): item 52, see seloidade.h. Pure C, no allocation, tested by tests/seloidade.sh.
#include "seloidade.h"
#include <ctype.h>
#include <string.h>
#include <stdio.h>

// Splits "TV-MA (US)" into the upper-case code "TV-MA" (inner spaces dropped: "FSK 16" -> "FSK16") and the country "US".
static void separar(const char *cert, const char *pais, char *cod, size_t ncod, char *cc, size_t ncc) {
  size_t i = 0, k = 0;
  cod[0] = cc[0] = 0;
  if (!cert) cert = "";
  const char *par = strchr(cert, '(');
  for (; cert[i] && (!par || cert + i < par) && k + 1 < ncod; i++)
    if (!isspace((unsigned char)cert[i])) cod[k++] = (char)toupper((unsigned char)cert[i]);
  cod[k] = 0;
  if (par) {
    k = 0;
    for (par++; *par && *par != ')' && k + 1 < ncc; par++)
      if (isalpha((unsigned char)*par)) cc[k++] = (char)toupper((unsigned char)*par);
    cc[k] = 0;
  }
  if (pais && pais[0]) {
    for (k = 0; pais[k] && k + 1 < ncc; k++) cc[k] = (char)toupper((unsigned char)pais[k]);
    cc[k] = 0;
  }
}

// Codes whose age is not (only) the digits they carry. Ages are the minimum the code asks for; "PG"-like advisory codes
// count as 10 (yellow), "R"/"TV-MA" as 17 (red, and 18+ in the official Italian conversion only from 17 up).
static const struct { const char *cod; int idade; } TAB[] = {
  { "NR", -1 }, { "N/A", -1 }, { "UNRATED", -1 }, { "NOTRATED", -1 }, { "UR", -1 }, { "E", -1 }, { "-", -1 },
  { "T", 0 }, { "G", 0 }, { "U", 0 }, { "L", 0 }, { "AL", 0 }, { "ALL", 0 }, { "TP", 0 }, { "TOUSPUBLICS", 0 },
  { "TV-Y", 0 }, { "TV-G", 0 }, { "BTL", 0 }, { "S", 0 }, { "C", 0 }, { "APTA", 0 }, { "ATP", 0 }, { "K-ALLE", 0 },
  { "TV-Y7", 7 }, { "TV-Y7-FV", 7 },
  { "PG", 10 }, { "TV-PG", 10 }, { "GP", 10 }, { "UA", 12 }, { "U/A", 12 },
  { "TV-14", 14 }, { "M", 15 }, { "MA", 15 },
  { "R", 17 }, { "TV-MA", 17 },
  { "NC-17", 18 }, { "X", 18 }, { "XXX", 18 }, { "R18", 18 }, { "R18+", 18 }, { "VM18", 18 },
};

int seloidade_idade(const char *cert, const char *pais) {
  char cod[32], cc[8];
  size_t i;
  separar(cert, pais, cod, sizeof cod, cc, sizeof cc);
  if (!cod[0]) return -1;
  // "A" means "all" in Spain (and most places using letters) but "adults only" in India.
  if (!strcmp(cod, "A")) return !strcmp(cc, "IN") ? 18 : 0;
  // Casa (2026-12-15): review, Mexico's letters run the other way: AA/A all, B 12, B-15 15, C and D adults.
  if (!strcmp(cc, "MX")) {
    if (!strcmp(cod, "AA")) return 0;
    if (!strcmp(cod, "B")) return 12;
    if (!strcmp(cod, "B-15") || !strcmp(cod, "B15")) return 15;
    if (!strcmp(cod, "C") || !strcmp(cod, "D")) return 18;
  }
  for (i = 0; i < sizeof TAB / sizeof TAB[0]; i++)
    if (!strcmp(cod, TAB[i].cod)) return TAB[i].idade;
  // Everything else carries its age as digits: "VM14", "14+", "12A", "PG-13", "FSK16", "MA15+", "K-7", "C8", "A10".
  for (i = 0; cod[i]; i++)
    if (isdigit((unsigned char)cod[i])) {
      int v = 0;
      for (; isdigit((unsigned char)cod[i]) && v < 100; i++) v = v * 10 + (cod[i] - '0');
      return v > 21 ? -1 : v;   // "2023" or similar noise is not an age
    }
  return -1;
}

SeloNivel seloidade_nivel(const char *cert, const char *pais) {
  char cod[32], cc[8];
  int idade = seloidade_idade(cert, pais);
  if (idade < 0) return SELO_NADA;
  separar(cert, pais, cod, sizeof cod, cc, sizeof cc);
  // The Italian "6+" ("not suitable under 6") is the old yellow "with parents" badge, not the green one. A bare "6+"
  // with no country is taken as Italian too (the catalogue code has no country); Russia's "6+" comes as "6+ (RU)".
  if (!strcmp(cod, "6+") && (!cc[0] || !strcmp(cc, "IT"))) return SELO_AMARELO;
  if (idade <= 6) return SELO_VERDE;
  if (idade <= 13) return SELO_AMARELO;
  return SELO_VERMELHO;
}

SeloOficialIt seloidade_oficial_it(const char *certIt, const char *cert) {
  char cod[32], cc[8];
  separar(certIt, NULL, cod, sizeof cod, cc, sizeof cc);
  if (!strcmp(cod, "T")) return SELO_IT_T;
  if (!strcmp(cod, "6+") || !strcmp(cod, "VM6")) return SELO_IT_6;
  if (!strcmp(cod, "14+") || !strcmp(cod, "VM14")) return SELO_IT_14;
  if (!strcmp(cod, "18+") || !strcmp(cod, "VM18")) return SELO_IT_18;
  switch (seloidade_nivel(cert, NULL)) {
    case SELO_VERDE: return SELO_IT_T;
    case SELO_AMARELO: return SELO_IT_6;
    case SELO_VERMELHO: return seloidade_idade(cert, NULL) >= 17 ? SELO_IT_18 : SELO_IT_14;
    default: return SELO_IT_NADA;
  }
}

const char *seloidade_oficial_texto(SeloOficialIt o) {
  switch (o) {
    case SELO_IT_T: return "T";
    case SELO_IT_6: return "6+";
    case SELO_IT_14: return "14+";
    case SELO_IT_18: return "18+";
    default: return "";
  }
}

// Lower-case ASCII substring search; accented letters stay as their UTF-8 bytes, so the keys avoid them ("lcool").
static int tem(const char *s, const char *chave) {
  size_t n = strlen(chave), i, j;
  for (i = 0; s[i]; i++) {
    for (j = 0; j < n && s[i + j]; j++)
      if (tolower((unsigned char)s[i + j]) != chave[j]) break;
    if (j == n) return 1;
  }
  return 0;
}

int seloidade_desc_categoria(const char *s) {
  if (!s || !s[0]) return -1;
  // Order matters: "sexual" before anything else, drugs before weapons ("farmaco" holds "arma").
  if (tem(s, "sex") || tem(s, "nud") || tem(s, "erotic")) return SELO_D_SEXO;
  if (tem(s, "drog") || tem(s, "drug") || tem(s, "alcoh") || tem(s, "alcol") || tem(s, "lcool") ||
      tem(s, "farmac") || tem(s, "smok") || tem(s, "tobac")) return SELO_D_DROGAS;
  if (tem(s, "viol") || tem(s, "gore")) return SELO_D_VIOLENCIA;
  if (tem(s, "weapon") || tem(s, "arma") || tem(s, "arms") || tem(s, "gun")) return SELO_D_ARMAS;
  if (tem(s, "profan") || tem(s, "language") || tem(s, "linguag") || tem(s, "turpil") || tem(s, "palavr") ||
      tem(s, "swear")) return SELO_D_LINGUAGEM;
  if (tem(s, "discrimin") || tem(s, "hate") || tem(s, "racis") || tem(s, "razzis") ||
      tem(s, "odio")) return SELO_D_DISCRIMINACAO;
  if (tem(s, "fright") || tem(s, "assust") || tem(s, "horror") || tem(s, "fear") || tem(s, "medo") ||
      tem(s, "paura") || tem(s, "spavent") || tem(s, "scary")) return SELO_D_MEDO;
  return -1;
}

unsigned seloidade_desc_mascara(const char *const *descs, int n) {
  unsigned m = 0;
  int i;
  for (i = 0; descs && i < n; i++) {
    int c = seloidade_desc_categoria(descs[i]);
    if (c >= 0) m |= 1u << c;
  }
  return m;
}
