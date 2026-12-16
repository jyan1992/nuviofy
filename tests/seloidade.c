// Casa (2026-12-15): item 52, the age badge fold (any country -> green / yellow / red), the official Italian
// conversion and the descriptor categories. See src/seloidade.h.
#include "../src/seloidade.h"
#include <stdio.h>
#include <string.h>

static int falhas;
static void nivel(const char *cert, const char *pais, SeloNivel esperado) {
  SeloNivel n = seloidade_nivel(cert, pais);
  if (n != esperado) { printf("FALHA nivel(\"%s\", %s) = %d, esperado %d\n", cert, pais ? pais : "-", n, esperado); falhas++; }
}
static void oficial(const char *it, const char *cert, const char *esperado) {
  const char *t = seloidade_oficial_texto(seloidade_oficial_it(it, cert));
  if (strcmp(t, esperado)) { printf("FALHA oficial(\"%s\", \"%s\") = \"%s\", esperado \"%s\"\n", it, cert, t, esperado); falhas++; }
}
static void cat(const char *s, int esperado) {
  int c = seloidade_desc_categoria(s);
  if (c != esperado) { printf("FALHA categoria(\"%s\") = %d, esperado %d\n", s, c, esperado); falhas++; }
}

int main(void) {
  // Green: everyone (<= 6 or "all").
  const char *verdes[] = { "T", "T (IT)", "G (US)", "TV-Y (US)", "TV-G", "U (GB)", "L (BR)", "AL (NL)", "ALL (KR)",
                           "0 (DE)", "FSK 0", "6 (DE)", "TP (FR)", "Btl (SE)", "0+", "C (CA)", "A (ES)" };
  // Yellow: with parents (7..13, and the Italian 6+).
  const char *amarelos[] = { "6+ (IT)", "6+", "TV-Y7", "PG (US)", "PG-13 (US)", "TV-PG (US)", "12 (DE)", "12A (GB)",
                             "FSK12", "10 (BR)", "7 (KR)", "K-7 (FI)", "PG12 (JP)", "UA (IN)", "13+", "11 (SE)" };
  // Red: adults (>= 14).
  const char *rossi[] = { "14+ (IT)", "VM14", "18+ (IT)", "VM18 (IT)", "R (US)", "NC-17", "TV-14 (US)", "TV-MA (US)",
                          "15 (GB)", "18 (GB)", "FSK 16", "FSK18", "MA15+ (AU)", "R18+ (AU)", "14A (CA)", "16 (BR)",
                          "19 (KR)", "M (AU)", "A (IN)", "X" };
  const char *nada[] = { "", "NR", "Not Rated", "Unrated", "E (CA)", "N/A", "-" };
  size_t i;
  for (i = 0; i < sizeof verdes / sizeof *verdes; i++) nivel(verdes[i], NULL, SELO_VERDE);
  for (i = 0; i < sizeof amarelos / sizeof *amarelos; i++) nivel(amarelos[i], NULL, SELO_AMARELO);
  for (i = 0; i < sizeof rossi / sizeof *rossi; i++) nivel(rossi[i], NULL, SELO_VERMELHO);
  for (i = 0; i < sizeof nada / sizeof *nada; i++) nivel(nada[i], NULL, SELO_NADA);
  nivel(NULL, NULL, SELO_NADA);
  nivel("6+ (RU)", NULL, SELO_VERDE);   // Russia's 6+ is the ordinary "<= 6" green
  nivel("A", "IN", SELO_VERMELHO);      // the explicit country wins
  nivel("A", "ES", SELO_VERDE);
  nivel("C (MX)", NULL, SELO_VERMELHO); nivel("D", "MX", SELO_VERMELHO); nivel("B (MX)", NULL, SELO_AMARELO);   // Casa (2026-12-15): Mexico
  nivel("AA (MX)", NULL, SELO_VERDE); nivel("B-15 (MX)", NULL, SELO_VERMELHO);

  // Official Italian: the Italian code when present, otherwise converted.
  oficial("T", "TV-MA (US)", "T");
  oficial("VM14 (IT)", NULL, "14+");
  oficial("18+", NULL, "18+");
  oficial("6+", NULL, "6+");
  oficial("", "G (US)", "T");
  oficial("", "PG-13 (US)", "6+");
  oficial("", "TV-14 (US)", "14+");
  oficial("", "15 (GB)", "14+");
  oficial("", "16 (DE)", "14+");
  oficial("", "R (US)", "18+");
  oficial("", "TV-MA (US)", "18+");
  oficial("", "18 (GB)", "18+");
  oficial(NULL, "NR", "");
  oficial("XYZ", "PG (US)", "6+");   // unreadable Italian code: converted from the other

  // Descriptors: parents guide keys, the Portuguese labels of parental.c, plain words.
  cat("SEXUAL_CONTENT", SELO_D_SEXO);
  cat("Nudez", SELO_D_SEXO);
  cat("Sex", SELO_D_SEXO);
  cat("VIOLENCE", SELO_D_VIOLENCIA);
  cat("Viol\xc3\xaa" "ncia", SELO_D_VIOLENCIA);
  cat("PROFANITY", SELO_D_LINGUAGEM);
  cat("Linguagem Impr\xc3\xb3" "pria", SELO_D_LINGUAGEM);
  cat("ALCOHOL_DRUGS", SELO_D_DROGAS);
  cat("Drogas/\xc3\x81" "lcool", SELO_D_DROGAS);
  cat("FRIGHTENING_INTENSE_SCENES", SELO_D_MEDO);
  cat("Conte\xc3\xba" "do Assustador", SELO_D_MEDO);
  cat("Horror", SELO_D_MEDO);
  cat("Weapons", SELO_D_ARMAS);
  cat("Discrimination", SELO_D_DISCRIMINACAO);
  cat("Farmaco", SELO_D_DROGAS);
  cat("", -1);
  cat("Genre", -1);
  { const char *d[] = { "Nudez", "SEXUAL_CONTENT", "Viol\xc3\xaa" "ncia", "nada" };
    unsigned m = seloidade_desc_mascara(d, 4);
    if (m != ((1u << SELO_D_SEXO) | (1u << SELO_D_VIOLENCIA))) { printf("FALHA mascara = %#x\n", m); falhas++; } }

  if (falhas) { printf("%d falhas\n", falhas); return 1; }
  printf("ok seloidade\n");
  return 0;
}
