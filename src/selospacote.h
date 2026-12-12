#ifndef NV_SELOSPACOTE_H
#define NV_SELOSPACOTE_H
// NUVIO BADGE PACKS (the "Stream badge rules" of the official app): a pack is {sourceUrl, isActive, filters[],
// groups[]}; each filter is a regex (JS) that matches the source's file name/title/description, and an image
// (or just a text pill with colors). They come from two parts, joined and limited to 3:
//   1. the ACCOUNT: features.stream_badge_settings.stream_badge_rules from the profile's settings blob (a JSON
//      inside a string);
//   2. those added ON THIS TV by URL (selos-p<N>-<k>.json, per profile).
// Which one applies (or "Do Nuvio" = the built-in pack) is per profile.
#include <stddef.h>

#define SELOS_MAX_PACOTES 3
#define SELOS_MAX_CASADOS 16

// BUILT-IN PACKS (owner, 05/10/2026: "use o primeiro como o padrao e o segundo como a versao colorida"): the two
// Xperience packs in deploy/app/art/selos (tools/selos-xperience.py). "Do Nuvio" (selospacote_ativo == -1) becomes
// their DEFAULT pack; with selospacote_colorido(1) the COLORED one applies, and where it has no badge (streaming,
// editions, FLAC...) the default covers. Without the folder, selospacote_casar returns 0 and the caller uses the
// old detection (badges.c).
//
// ONE SWITCH for the images: with SELOS_IMAGENS_NA_REDE 0 (the one that applies) they come from the TV's own pack,
// without depending on the Xperience CDN; with 1 they are downloaded from each filter's imageURL (and the selos/
// folder can be left out of the app package).
#ifndef SELOS_IMAGENS_NA_REDE
#define SELOS_IMAGENS_NA_REDE 0
#endif
// `dir` = the art folder (the same as badges_carregar). Cheap; can repeat.
void selospacote_dir_embutidos(const char *dir);
// 1 liga o pacote colorido (Ajustes > Selos coloridos). Sobe a versao se mudou.
void selospacote_colorido(int ligado);
// 1 if the built-in ones loaded (the folder exists and has filters).
int  selospacote_embutidos_ok(void);

// What art the filter has (whoever draws decides the ink):
//   SELO_ARTE_PACOTE  user's pack: the image comes out as it came
//   SELO_ARTE_BRANCA  built-in, default: white, the shape in the alpha, tinted
//   SELO_ARTE_COR     built-in, colored: has its own color, goes on a dark piece
typedef enum { SELO_ARTE_PACOTE = 0, SELO_ARTE_BRANCA, SELO_ARTE_COR } SeloArte;

typedef struct {
  const char *nome;        // pill text when there is no image
  const char *imagem;      // URL (or path) of the image; "" = none
  int   temTag, temTexto, temBorda;   // 0 = o pacote nao define
  float tag[4], texto[4], borda[4];   // RGBA 0..1
  int   arte;              // SeloArte
  int   resolucao;         // 1 = from the resolution group (the font sheet cuts it from the row)
} SeloFiltro;

typedef enum {
  SELOS_OK = 0,
  SELOS_ERR_JSON,      // not JSON, or does not have the shape of a pack
  SELOS_ERR_VAZIO,     // pack JSON, but no valid filter
  SELOS_ERR_LIMITE,    // ja ha 3 pacotes
  SELOS_ERR_DUPLICADO  // the account already has a pack with this URL
} SelosResultado;

// Reloads from disk if the profile changed. Called on its own by the functions below.
void selospacote_iniciar(void);
void selospacote_recarregar(void); // account device snapshot restored on disk

// The ACCOUNT settings blob (the whole JSON). Extracts the account's packs, stores them on disk and signals
// the change. Without the key in the blob, the account has no packs.
void selospacote_conta_do_blob(const char *blob);

int  selospacote_n(void);                       // pacotes ao todo (0..3)
const char *selospacote_nome(int i);            // first group, or the URL's host
const char *selospacote_url(int i);
int  selospacote_da_tv(int i);                  // 1 = adicionado nesta TV (removivel)
int  selospacote_n_filtros(int i);              // filtros validos e ativos
int  selospacote_ativo(void);                   // -1 = "Do Nuvio" (o embutido)
void selospacote_escolher(int i);               // -1 or 0..n-1, stored in the profile
unsigned selospacote_versao(void);              // sobe a cada mudanca de lista/escolha

// Adds the pack(s) from the text downloaded from `origem` (the URL). Accepts the 3 forms ({imports},
// {streamBadgeRules:{imports}}, {filters,groups}). In the first part that comes in, it picks it.
// Returns SelosResultado.
int  selospacote_adicionar(const char *json, const char *origem);
// Removes pack `i` if it is from the TV; 0 if not (the account removes it on the web).
int  selospacote_remover(int i);

// Matches the source with the ACTIVE pack: filter ids matched, in the pack's order, without repeating
// image/name (as the web does). `campos` = file, name, title, description, addon... (NULL or "" skipped).
// Only call when selospacote_ativo() >= 0, and ONCE per source (cache in the caller).
int  selospacote_casar(const char *const *campos, int nc, unsigned short *ids, int max);
// The `id` filter of the active pack; NULL if the id no longer applies.
const SeloFiltro *selospacote_filtro(unsigned short id);
#endif
