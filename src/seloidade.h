// Casa (2026-12-15): item 52, the graphic age badge and the content descriptor icons of the Details page.
// Pure functions only (no GL, no SDL): tests/seloidade.sh links this file alone.
//
// Any certification of any country ("TV-MA", "VM14", "12A", "FSK 16", "L", "T (IT)") folds into three levels by its minimum
// age, the scheme of the old Italian TV badges: green = for everyone (<= 6), yellow = with parents (7..13, and the Italian
// "6+"), red = adults (>= 14).
#ifndef NV_SELOIDADE_H
#define NV_SELOIDADE_H

typedef enum {
  SELO_NADA = 0,       // unknown or "not rated": draw nothing
  SELO_VERDE = 1,      // for everyone
  SELO_AMARELO = 2,    // with parents
  SELO_VERMELHO = 3,   // adults
} SeloNivel;

// Minimum age of `cert`, or -1 when it cannot be read ("NR", "", "Unrated"). `cert` is the code as extras.c keeps it,
// optionally followed by " (CC)", the country; `pais` overrides that country when not NULL/empty. Some letters change
// meaning with the country ("A" is "all" in Spain and "adults" in India), hence the country.
int seloidade_idade(const char *cert, const char *pais);
// The three-level fold of seloidade_idade (with the Italian "6+" as yellow).
SeloNivel seloidade_nivel(const char *cert, const char *pais);

// The Italian official labels, for the "Official age" style.
typedef enum { SELO_IT_NADA = 0, SELO_IT_T, SELO_IT_6, SELO_IT_14, SELO_IT_18 } SeloOficialIt;
// From the Italian certification `certIt` when present and readable; otherwise converted from `cert` (any country):
// green -> T, yellow -> 6+, red -> 14+, or 18+ when the source age is 17 or more.
SeloOficialIt seloidade_oficial_it(const char *certIt, const char *cert);
const char *seloidade_oficial_texto(SeloOficialIt o);   // "T", "6+", "14+", "18+", "" (never translated)

// Content descriptor categories, in the order they are drawn.
typedef enum {
  SELO_D_VIOLENCIA = 0,
  SELO_D_SEXO,           // sex and nudity, one icon
  SELO_D_ARMAS,
  SELO_D_LINGUAGEM,
  SELO_D_DROGAS,         // alcohol or drugs
  SELO_D_DISCRIMINACAO,
  SELO_D_MEDO,           // fear / horror / frightening scenes
  SELO_D_N
} SeloDesc;

// Category of a descriptor as the app holds it: the parents guide key ("SEXUAL_CONTENT"), its Portuguese label from
// parental.c ("Nudez", "Drogas/\xc3\x81lcool") or a plain word in English/Portuguese/Italian. -1 when unknown.
int seloidade_desc_categoria(const char *s);
// Adds the categories of `n` descriptors into a bit mask (1 << SeloDesc), merging duplicates (Nudity + Sex -> one).
unsigned seloidade_desc_mascara(const char *const *descs, int n);

#endif
