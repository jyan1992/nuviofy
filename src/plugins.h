// Nuvio plugins (#134, F09): JS scraper repositories (the format of the official app) as ONE MORE SOURCE
// of streams, next to the Stremio addons.
//
// A repository is a manifest.json with scrapers[] ({id, name, filename, supportedTypes, enabled}); each
// scraper is a JS with getStreams(tmdbId, mediaType, temporada, episodio). Whoever runs the JS is
// pluginjs.c (QuickJS); this module takes care of the rest: the list of repositories (from the account,
// `plugins` table, as on web and Android), manifest and code in cache (6 h), who runs for which title, the
// conversion of the result into a Stream with the scraper's name, and the GENERATION of account/profile:
// switching profile or account advances the network group (rede_grupo_avancar), interrupts the scrapers and
// fetches in flight, and discards whatever arrives late.
//
// OFF BY DEFAULT: the on/off is for this device, per profile. On a target with no engine/transport
// (plugins_disponivel() == 0) nothing runs and the screen says "indisponivel neste aparelho".
#ifndef NV_PLUGINS_H
#define NV_PLUGINS_H
#include "streams.h"

#define PLUG_REPOS_MAX     24
#define PLUG_SCRAPERS_MAX  160   // = ADD_EXTRA_MAX em addons.c (vagas na folha)

void plugins_iniciar(void);              // le o estado do perfil ativo
void plugins_perfil_mudou(void);         // re-reads for the new profile (advances the generation)
int  plugins_disponivel(void);           // motor + transporte neste alvo
int  plugins_ligado(void);
void plugins_definir_ligado(int ligado);
unsigned plugins_geracao(void);          // muda a cada troca de conta/perfil
// Current target's last foreground round. Cut counts include unstarted scrapers.
typedef struct { int enfileirados, terminados, cortados; } PlugResumo;
void plugins_resumo(const char *id, const char *tipo, PlugResumo *saida);

// Repositories (for the screen and the sync).
typedef struct { char url[600]; char nome[96]; int ativo; char tipo[24]; } PlugRepo;
int  plugins_n_repos(void);
int  plugins_repo(int i, PlugRepo *saida);
int  plugins_repo_scrapers(int i, int *ligados);   // total; *ligados os que rodam
int  plugins_repo_estado(int i);    // 0 = manifest not read, 1 = ok, -1 = failed, 2 = does not run here
int  plugins_alternar_repo(int i);  // devolve o estado novo
typedef struct { char id[64]; char nome[96]; int filme, serie, ativo; } PlugScraper;
int  plugins_scraper(int i, int j, PlugScraper *saida);
int  plugins_alternar_scraper(int i, int j);   // estado novo; -1 nao existe
int  plugins_remover_repo(int i);
// Adds by the typed URL (with or without /manifest.json). 1 = added; 0 = invalid; -1 = already exists;
// -2 = list full.
int  plugins_adicionar_repo(const char *url);
// Reads the manifests again (own thread). Returns at once.
void plugins_atualizar(void);
int  plugins_atualizando(void);

// SYNC WITH ACK. The local list has a revision (`rev`) that each edit (add/remove/turn on a repository)
// advances and marks PENDING, stored on disk: removing the LAST repository is also an edit and goes up as an
// empty list. The sync takes a snapshot (plugins_retrato: list, n >= 0, rev, generation), pushes it, and only
// on 2xx calls plugins_confirmar with the same rev and generation: an edit made during the push (new rev) or a
// profile switch (new generation) keeps the pending state. Reading from the account only replaces the local
// list when there is no pending state and it is the same generation; a 200 with an EMPTY array is a valid empty
// list (the account removed everything), and a response that is not an array is not a list.
typedef struct {
  PlugRepo lista[PLUG_REPOS_MAX];
  int n;
  unsigned rev, geracao;
  int pendente;
} PlugRetrato;
void plugins_retrato(PlugRetrato *s);
int  plugins_confirmar(unsigned rev, unsigned geracao);       // 1 = pendencia limpa
int  plugins_definir_da_conta(const PlugRepo *lista, int n, unsigned geracao);  // 1 = mudou
int  plugins_pendente(void);
// Reads the answer of the `plugins` table (PostgREST JSON array). -1 when it is NOT an array (error/HTML/garbage
// is not an "empty list"); otherwise the number read.
int  plugins_ler_conta(const char *json, PlugRepo *saida, int max);
void plugins_esquecer(void);         // saiu da conta (avanca a geracao)

// The plugin sources for `id` ("tt1234567", "tt1234567:1:2" or "tmdb:603[:t:e]") and `tipo` ("movie" / "series").
// BLOCKS: call it from its own thread; runs the scrapers in parallel, each with its own deadline. Returns the
// count and the vector in *saida (freed by the caller); 0 with plugins off or no scraper for the type. -1 when
// cancelled or the generation changed. `cancelado` returning 2 is a CUT: it stops waiting and keeps what finished.
// `aviso` (can be NULL; see OrigemAviso in addons.h) hears each scraper.
int  plugins_consultar(const char *id, const char *tipo,
                       int (*cancelado)(void *), void *ctx,
                       void (*aviso)(void *u, int k, const char *nome, const char *id,
                                     int estado, const void *fontes, int n),
                       void *avisoU, Stream **saida);
// Capture in the UI: scrapers, order, TMDB key and credentials belong to the snapshot. The independent query never
// re-reads the new profile's configuration nor publishes sources or progress. 0 = valid empty; -1 = incomplete/cancelled.
typedef struct PluginsConsulta PluginsConsulta;
PluginsConsulta *plugins_consulta_capturar(void);
int plugins_consulta_atual(const PluginsConsulta *consulta);
int plugins_consulta_consultar(const PluginsConsulta *consulta, const char *id, const char *tipo,
                              int (*cancelado)(void *), void *ctx,
                              void (*aviso)(void *u, int k, const char *nome, const char *id,
                                            int estado, const void *fontes, int n),
                              void *avisoU, Stream **saida);
void plugins_consulta_liberar(PluginsConsulta *consulta);
// Plugs plugins_consultar into the addon source search. Once, at startup.
void plugins_ligar_aos_addons(void);

#endif
