// LIVE TV PER SOURCE: the guide's data model, without SDL and without drawing.
//
// WHY IT EXISTS (plan docs/plans/guia-tv, M1/M2): the guide was ONE list of 900
// channels and 48 categories adding up every source, with categories merged by name
// and sorted A-Z. In the 2.0.x logs, 18 of 23 people with Xtream saw ~5% of the list,
// with no warning; a channel in a category beyond the 48th vanished silently.
//
// WHAT CHANGES:
//   - SOURCE is the first level: add-on (per base), Stalker, Xtream, M3U by URL.
//     Each one has a stable key (ltv_chave_fonte), its own groups in the provider's
//     order (A-Z optional per source), its own numbers and its own cache.
//   - Strings live in a BLOCK ARENA (stable pointers, no realloc), not in fixed
//     char[600] per channel: ~200 B per channel instead of ~2.4 KB.
//   - PLATFORM CEILING (ltv_teto_canais), and never a silent cut: when a source goes
//     over what fits, WHOLE GROUPS come in, in the provider's order (or the ones the
//     person chose), and the source is marked "cut" with the counts, so the screen can
//     say so and offer the choice.
//   - Numbering from owner decision 7 (ltv_numero_achar).
//   - M3U by URL (#EXTINF) streamed, without the whole list in memory.
//
// All of this is pure and tested in tests/ltv.c. The I/O (dados_ler/gravar) stays in
// the few functions marked "disco" (disk).
#ifndef NV_LTV_H
#define NV_LTV_H
#include <stddef.h>

// --- string arena -------------------------------------------------------------
// Chained blocks of LTV_BLOCO bytes; a string never moves once copied (the channel
// keeps the pointer). "" does not allocate. Freeing releases everything.
#define LTV_BLOCO (64 * 1024)
typedef struct LtvBloco LtvBloco;
typedef struct { LtvBloco *prim, *atual; size_t usado, total; } LtvArena;
const char *ltv_dup(LtvArena *a, const char *s);
const char *ltv_dupn(LtvArena *a, const char *s, size_t n);
void   ltv_arena_soltar(LtvArena *a);
size_t ltv_arena_bytes(const LtvArena *a);   // reservados (para o log de memoria)

// --- fontes -------------------------------------------------------------------
enum { LTV_ADDON = 0, LTV_STALKER, LTV_XTREAM, LTV_M3U };
// Health state: the dot on the chip in the sources bar.
enum { LTV_SAUDE_OK = 0, LTV_SAUDE_DEGRADADA, LTV_SAUDE_FORA, LTV_SAUDE_CARREGANDO };
#define LTV_CHAVE 24
// "a<8 hex>" (add-on, hash of the base), "xt", "st", "m<8 hex>" (M3U, hash of the URL).
// The key never carries the URL or a credential: it is what goes to file and log.
void ltv_chave_fonte(int tipo, const char *ref, char *dst, size_t n);
unsigned long ltv_hash(const char *s);
const char *ltv_tipo_nome(int tipo);          // "addon", "stalker", "xtream", "m3u"

// Ceiling of channels RETAINED across all sources. `plat`: 0 webOS, 1 Tizen .wgt,
// 2 Tizen .tpk, 3 Android (the PtvPlataforma of perfiltv.h). `memMB` 0 = unknown.
// A TV with little RAM (< 1200 MB) drops to 5,000.
int ltv_teto_canais(int plat, long memMB);

// --- groups and the ceiling ------------------------------------------------------
// Decides which groups of ONE source get in. `sel` (names chosen by the person,
// nsel 0 = no choice) takes precedence when it exists; without a choice, WHOLE groups
// in the provider's order up to `cota` (the first group always gets in, even if it is
// bigger than the quota, and is cut at the end: otherwise a source with a single group
// would show zero). entra[i] = 1 for the admitted ones. Returns how many channels get in.
int ltv_grupos_admitir(const int *nPorGrupo, const char *const *nomes, int ng,
                       const char *const *sel, int nsel, int cota,
                       unsigned char *entra);

// --- numbering (decision 7) ------------------------------------------------------
// One channel in view, for search by number. `ordemFonte` = position of the source in
// the bar (lower comes first).
typedef struct { int fonte, numero, fav, ordemFonte; } LtvNum;
// Where the number leads. `filtro` >= 0: only the filtered source. `filtro` < 0
// ("Todas"): first the favorites with that number, then the sources in bar order.
// Returns the index in `c` or -1. `*ambiguo` (optional) = 1 when the same number exists
// in more than one source (the screen shows "source · number").
int ltv_numero_achar(const LtvNum *c, int n, int numero, int filtro, int *ambiguo);

// Typing a number on the control: the state of the badge "1 0 2 ▸ ESPN".
#define LTV_DIG_MAX 5
#define LTV_DIG_MS  1500u
typedef struct { char d[LTV_DIG_MAX + 1]; unsigned desde; } LtvDigitos;
// A new digit (0..9). 1 if it got in. A "0" only gets in while typing is in progress:
// on its own it is the "last channel" (decision 5), and the caller decides.
int  ltv_dig_apertar(LtvDigitos *g, int digito, unsigned agora);
int  ltv_dig_ativo(const LtvDigitos *g);
// 1 quando venceu o prazo: *numero recebe o valor e o estado zera.
int  ltv_dig_pronto(LtvDigitos *g, unsigned agora, int *numero);
// OK confirma na hora.
int  ltv_dig_confirmar(LtvDigitos *g, int *numero);
void ltv_dig_limpar(LtvDigitos *g);

// --- favorites ------------------------------------------------------------------------
// One line of the favorites file. New format: "key\tid"; the old one was just the id
// (guia-fav.txt). `key` is "" in the old one: it is valid for any source, and the first
// publication of the list rewrites it with the right source (migration).
int ltv_fav_linha(const char *linha, char *chave, size_t nc, char *id, size_t ni);

// --- per-source preferences (disk) ----------------------------------------------
// A-Z, time zone (minutes), player format/mode recorded by the diagnostics, and the
// groups chosen when the source goes over the ceiling.
typedef struct {
  char chave[LTV_CHAVE];
  int  az;          // 1 = grupos em ordem alfabetica
  int  fusoMin;     // deslocamento da grade, -720..+840
  int  formato;     // 0 automatico, 1 HLS, 2 TS (diagnostico)
  int  modo;        // -1 = o de Ajustes; 0..2 = modo A/B/C do player
  int  proxy;       // -1 = o de Ajustes; 0/1
  char grupos[2048];// grupos escolhidos, separados por '\n'; "" = sem escolha
} LtvPref;
#define LTV_PREF_MAX 16
int    ltv_pref_de_texto(const char *t, LtvPref *out, int max);
size_t ltv_pref_texto(const LtvPref *p, int n, char *dst, size_t tam);
// The profile's prefs (in-memory cache, saved on every change). Stable pointer until
// the next ltv_pref_carregar.
void     ltv_pref_carregar(int perfil);
LtvPref *ltv_pref(const char *chave, int criar);
void     ltv_pref_gravar(void);
// Chosen groups as a vector (points into p->grupos, until that changes).
int  ltv_pref_grupos(const LtvPref *p, const char **v, int max);
void ltv_pref_definir_grupos(LtvPref *p, const char *const *v, int n);

// --- M3U ------------------------------------------------------------------------------
typedef struct {
  const char *nome, *url, *tvgId, *tvgNome, *logo, *grupo;
  const char *ua, *referer;              // |user-agent=, |referer= ou #EXTVLCOPT
  const char *catchup, *catchupSrc;      // guardados para a v2 (catch-up)
  int chno;                              // tvg-chno (0 = nao veio)
  int catchupDias;
} LtvM3uCanal;
typedef int (*LtvM3uCb)(const LtvM3uCanal *c, void *u);   // 0 = parar
// Streaming parser: feeds chunks of any size. A line longer than LTV_M3U_LINHA is
// discarded whole (never cut in the middle of a URL), except an #EXTINF line, which is
// truncated (its URL line follows and must not be lost).
// Casa (2026-12-16): 16384 (was 4096): providers put long catchup-source attributes in #EXTINF.
#define LTV_M3U_LINHA 16384
#define LTV_M3U_URL   4096   /* longest URL line accepted */
typedef struct {
  LtvM3uCb cb; void *u;
  char linha[LTV_M3U_LINHA]; size_t nl; int linhaGrande;   // linhaGrande: 1 = drop, 2 = truncated #EXTINF
  char ext[LTV_M3U_LINHA]; int temExt;
  char opUa[256], opRef[256];
  char urlTvg[1024];
  int  nCanais, cabecalho, parou, nLinhas;
} LtvM3u;
void ltv_m3u_iniciar(LtvM3u *p, LtvM3uCb cb, void *u);
int  ltv_m3u_alimentar(LtvM3u *p, const char *buf, size_t n);   // 0 = o cb pediu parar
void ltv_m3u_fim(LtvM3u *p);
// Value of the attribute `nome="..."` on an #EXTINF line (attribute name matched
// regardless of case).
int  ltv_m3u_atributo(const char *linha, const char *nome, char *dst, size_t n);

// --- sources by URL (M9): M3U and XMLTV from Settings ---------------------------------
// Per profile, in ltv-urls-p<N>.txt ("m3u|xmltv TAB name TAB url"). The URL may carry a
// user and password: it stays only on the device's disk, never in the log nor in the
// account (the Settings screen shows only the host). Copied under lock: the guide thread
// reads it.
enum { LTV_URL_M3U = 0, LTV_URL_XMLTV = 1 };
#define LTV_URLS_MAX 8
typedef struct { int tipo; char nome[64]; char url[1024]; } LtvUrl;
void ltv_urls_carregar(int perfil);
int  ltv_urls_copiar(LtvUrl *out, int max);
int  ltv_urls_adicionar(int tipo, const char *nome, const char *url);   // indice ou -1
void ltv_urls_remover(int i);
int  ltv_urls_de_texto(const char *t, LtvUrl *out, int max);
size_t ltv_urls_texto(const LtvUrl *v, int n, char *dst, size_t tam);
// "host" of the URL for the screen (no user, password, path or query).
void ltv_url_host(const char *url, char *dst, size_t n);

#endif
