// WHICH SOURCES THE AUTOMATIC CHOICE MAY PLAY (#202): parity with "Auto-play streams" in
// the official Nuvio (NuvioTV: StreamAutoPlaySelector.kt, StreamAutoPlayPolicy.kt,
// PlayerSettingsDataStore.kt).
//
// The request (in Spanish): "quiero que el automatico vaya directo a mis add-ons en
// espanol; solo si no tienen fuente, usa el resto". Here lives only the RULE, with no
// network, no SDL and no stream list:
//
//   - ALLOWED ADD-ONS and ALLOWED PLUGINS: two independent lists of NAMES (the display
//     name, Stream.provedor), as in the official one. Empty list = all (the official
//     "All installed addons").
//   - SCOPE ("Auto-play Source Scope"): all sources, only installed add-ons, or only
//     enabled plugins. The index is the settings one (AJ_FONTE_ESCOPO).
//   - REGEX: matched, case-INSENSITIVE, against "addon name title description url" (the
//     same text as the official). Require = filter (the official REGEX_MATCH); Prefer =
//     the ones that match come first, the others stay in the queue, and the CLOSEST to
//     the regex comes first: "^(?=A)(?!B)(?=C)" is 3 conditions, and whoever fails 1
//     comes before whoever fails 2 (see fonteregra.c, conditions). An invalid regex is
//     IGNORED (the Settings line says so).
//   - "Use the others if none" (ours, the official has no such thing): without it, a
//     source outside the allowed list never plays (the official opens the source list).
//     With it, it goes to the END of the queue, after every allowed one. It applies only
//     to the allowed lists: a source OUTSIDE THE SCOPE is always -1, with or without
//     "the others" (blocker in 2.0.3: a plugin played with "only add-ons").
//
// The result per source is a GROUP: -1 = never in the automatic choice; otherwise the
// queue order: allowed = 0 + misses, from outside ("the others") = FR_GRUPO_OUTROS +
// misses, where misses = how many regex conditions the source does not meet (0 = matches;
// 1..FR_FALTAS_MAX only in Prefer). With nothing configured everything is group 0 and the
// choice is exactly the old one. fonteauto.h builds the queue group by group.
//
// The lists and the regex are PER PROFILE and go to the account with the official keys
// (stream_auto_play_regex, stream_auto_play_selected_addons,
// stream_auto_play_selected_plugins), read and merged only when the blob already has
// them: the same rule as ajustes_mesclar_blob.
#ifndef NV_FONTEREGRA_H
#define NV_FONTEREGRA_H
#include <stddef.h>

enum { FR_ESCOPO_TODAS = 0, FR_ESCOPO_ADDONS = 1, FR_ESCOPO_PLUGINS = 2 };
enum { FR_REGEX_DESLIGADA = 0, FR_REGEX_EXIGIR = 1, FR_REGEX_PREFERIR = 2 };
#define FR_NOMES_MAX 48
#define FR_NOME_MAX  96
#define FR_REGEX_MAX 500          // o oficial (web) corta em 500
#define FR_FALTAS_MAX 7           // unmet conditions that still separate sources
#define FR_GRUPO_OUTROS 8         // primeiro grupo de "os outros" (FR_FALTAS_MAX + 1)
#define FR_ORDEM_MAX 96           // names in the add-on order (add-ons and plugins together)
#define FR_ORDEM_SEM 98           // position of whoever is not in the order: after everyone
// "Usar a ordem" (AJ_FONTE_ORDEM_USO): o indice e o gravado em ajustes.txt.
enum { FR_ORDEM_NAO = 0, FR_ORDEM_DESEMPATE = 1, FR_ORDEM_ESTRITA = 2 };

typedef struct { int escopo, regexModo, usarOutros; } FonteRegraCfg;

// --- state (with a lock: the verification thread reads, the screen writes) ------------
// Reads fonteregra.txt (the state in use on this TV). Call after dados_iniciar.
void fonteregra_carregar(void);
unsigned fonteregra_versao(void);         // sobe a cada mudanca
void fonteregra_regex(char *dst, size_t tam);
// Stores the pattern (trimmed, up to FR_REGEX_MAX). Returns fonteregra_regex_estado().
int  fonteregra_definir_regex(const char *padrao);
// 1 = configured and valid; 0 = empty (or with no letter/digit); -1 = invalid.
int  fonteregra_regex_estado(void);
// Listas: plugin 0 = add-ons, 1 = plugins.
int  fonteregra_n(int plugin);
int  fonteregra_nome(int plugin, int k, char *dst, size_t tam);
int  fonteregra_contem(int plugin, const char *nome);   // in the list (case-insensitive)
int  fonteregra_alternar(int plugin, const char *nome); // estado novo (1 = na lista)
void fonteregra_limpar(int plugin);

// --- the order of the add-ons -----------------------------------------------------
// A queue of NAMES (add-ons and plugins together), local per profile only: the official
// has no equivalent key (checked against the stream_auto_play_* keys).
int  fonteregra_ordem_n(void);
int  fonteregra_ordem_nome(int k, char *dst, size_t tam);
void fonteregra_ordem_definir(const char *const *nomes, int n);
// Position of the name in the order (0 = first); FR_ORDEM_SEM if it is not in it.
int  fonteregra_ordem_rank(const char *nome);
// "A > B > C" ("" without order), with the typographic ">" sign.
void fonteregra_ordem_texto(char *dst, size_t tam);

// --- the rule ----------------------------------------------------------------
// Group of the source (see the top). `nome` = Stream.provedor; `texto` = what the regex
// reads. Pure as far as cfg goes; it reads the lists and the compiled regex.
int  fonteregra_grupo(const FonteRegraCfg *c, const char *nome, int plugin, const char *texto);
// The BEST group that a source STILL WITHOUT an answer from this add-on/plugin can bring:
// 0 if it is allowed, FR_GRUPO_OUTROS if it only enters as "the others", -1 if never.
int  fonteregra_grupo_pendente(const FonteRegraCfg *c, const char *nome, int plugin);
// 0 = the source (add-on or plugin) is out of scope and NEVER plays on its own, not even
// as the title's remembered source (fontepref).
int  fonteregra_no_escopo(const FonteRegraCfg *c, int plugin);
// Does any rule change the queue? (log and "why" of the choice)
int  fonteregra_ativa(const FonteRegraCfg *c);

// --- regex, stateless (tests) ---------------------------------------------
// -1 = invalid or unconfigured pattern; 0 = no match; 1 = match.
int  fonteregra_regex_testar(const char *padrao, const char *texto);

// Ready-made models for "Regex model". 0 = Custom (no pattern).
int  fonteregra_modelos(void);
const char *fonteregra_modelo(int i);          // the pattern of model i (>= 1)
int  fonteregra_modelo_atual(void);            // the model that matches the pattern in use; 0 = none

// --- perfil e conta ---------------------------------------------------------
void fonteregra_perfil_guardar(int perfil);
// Without a copy, resets the lists, order and regex to empty; 0 marks a first visit, and
// it never allows inheriting the live state of the previous profile.
int  fonteregra_perfil_restaurar(int perfil);
void fonteregra_perfil_esquecer(void);
// Reads from the account blob (only the keys that exist). Returns how many changed.
int  fonteregra_do_blob(const char *json);
// Merges the local values into the official keys THAT ALREADY EXIST in `base`, with the
// same type (text/array). *saida (malloc) only when something changed; returns how many
// keys were merged.
int  fonteregra_mesclar(const char *base, char **saida);

#endif
