// LIVE TV FILTER: quality, categories and hidden channels.
//
// Quality: All versions (default), Only 4K, or Prefer 4K (one per channel: the 4K one if
// there is one, otherwise the highest resolution). "The same channel" is the base name of
// livetv_regras.h within the same source, including across groups. Hidden category and
// channel are kept per profile, like the hidden add-ons (guiaaddons.h).
//
// Channel visibility uses source keys plus exact IDs in every quality mode; names and categories
// stored with hidden IDs are panel metadata, never sibling visibility rules.
//
// Module with no network and no screen: the guide calls guiafiltro_avaliar BEFORE the
// channel cap, so what comes out here does not spend a slot.
#ifndef NV_GUIAFILTRO_H
#define NV_GUIAFILTRO_H
#include <stddef.h>
#include <stdint.h>

enum { GF_TODAS = 0, GF_SO_4K, GF_PREFERIR_4K, GF_MODOS };

#define GF_NOME 256
#define GF_ID 256
#define GF_FONTE 24
#define GF_CATS_MAX 256
#define GF_CANAIS_MAX 512

typedef struct {
  int modo;
  int nCat;  char cat[GF_CATS_MAX][GF_NOME];
  int nCan;  struct { char id[GF_ID], nome[GF_NOME], cat[GF_NOME], fonte[GF_FONTE]; int visivel; } can[GF_CANAIS_MAX];
} GuiaFiltro;

// Lines: Q<mode>, C<category>, S<source>\t<id>\t<hidden>\t<name>\t<category>.
// Legacy H<id>\t<name>\t<category> migrates to wildcard source "*" on save.
// Linha vazia, repetida, desconhecida ou alem do teto e ignorada.
void   guiafiltro_ler(GuiaFiltro *f, const char *texto);
// Casa (2026-12-18): the form a name or id takes once stored in the filter (for raw comparisons outside it).
void   guiafiltro_chave(char *dst, size_t n, const char *s);
size_t guiafiltro_texto(const GuiaFiltro *f, char *dst, size_t n);
void   guiafiltro_modo_definir(GuiaFiltro *f, int modo);
int    guiafiltro_cat_oculta(const GuiaFiltro *f, const char *cat);
// They flip the state; return 1 if it is now HIDDEN. Full list: does not hide.
int    guiafiltro_cat_alternar(GuiaFiltro *f, const char *cat);
int    guiafiltro_canal_oculto(const GuiaFiltro *f, const char *id);
int    guiafiltro_canal_alternar(GuiaFiltro *f, const char *id, const char *nome, const char *cat);
// Source-qualified rules override legacy bare IDs; explicit show survives migration.
int    guiafiltro_canal_oculto_fonte(const GuiaFiltro *f, const char *fonte, const char *id);
int    guiafiltro_canal_alternar_fonte(GuiaFiltro *f, const char *fonte, const char *id, const char *nome, const char *cat);
// "guia-filtro-p<perfil>.txt", per profile, like the guide's cache.
const char *guiafiltro_arquivo(int perfil, char *dst, size_t n);

// --- admission -----------------------------------------------------------------
// State of a load: where the chosen channel of each "same channel" ended up.
typedef struct { uint64_t chave; int idx, res; } GuiaFiltroSlot;
typedef struct { GuiaFiltroSlot *t; int cap, n; } GuiaFiltroDup;   // comeca zerado

enum {
  GF_ENTRA,      // enters as a new channel (then call guiafiltro_dup_registrar)
  GF_FORA,       // hidden, or not 4K in the Only 4K mode
  GF_FORA_DUP,   // another version of the same channel has already come out better (*idxVelho = whoever stayed)
  GF_TROCA       // better than the one that stayed: takes the slot *idxVelho (without spending another)
};
int  guiafiltro_avaliar(const GuiaFiltro *f, GuiaFiltroDup *d, int fonte, const char *grupo,
                        const char *id, const char *nome, const char *origem, int *idxVelho);
void guiafiltro_dup_registrar(const GuiaFiltro *f, GuiaFiltroDup *d, int fonte, const char *grupo,
                              const char *nome, const char *origem, int idx);
void guiafiltro_dup_zerar(GuiaFiltroDup *d);   // libera e zera

#endif
