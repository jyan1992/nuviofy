// EPG: channel programme grid for the live channels, from an external XMLTV.
//
// FrostView (and channel addons in general) do not publish programming: the catalogue brings name, logo and category, and /stream returns only the HLS URL. Without a separate source, the TV guide would show channels without saying what is on, which was exactly the request.
//
// The source is epgshare01, which republishes free XMLTV grids by region. We load BR1+BR2 (Brazil, ~700 KB gzip each) plus PT1/MX1/AR1 (Portugal, Mexico, Argentina) to cover channels from non-Brazilian addons that the owner installs. US/UK stay out: ~6 MB of gzip becomes ~60 MB of XML, too expensive for a rare gain. The download happens ONCE per session in its own thread, and the XML is kept in the data folder: at the next opening the guide already has a grid without touching the network.
//
// The matching between "the channel the addon announces" and "the channel the grid knows" is by NORMALIZED NAME (accents out, capitals out, quality suffixes out) with a table of nicknames for the cases that differ. Beyond the exact match, there are rules for regional affiliates ("SBT RJ" matches the "sbt" network by its first token; "TV Cidade - RecordTV" by a unique substring). Measured on the real catalogue: ~40% of the 768 channels have a grid; the rest is a "24h" loop with no programming in any source and stays as "AO VIVO".
// Channels with no real grid (the "24h" of a single film, reality cams, event feeds) stay without a match: the guide shows them as "live", without a programme line. See GUIA-EPG.md or the comment on epg_match.
#ifndef NV_EPG_H
#define NV_EPG_H

#include <time.h>

// A programme of the grid. `titulo` points to the module's memory: it is valid until the next reload (epg_passo with a new grid), and it never needs free.
typedef struct {
  time_t ini, fim;
  const char *titulo;
} EpgProg;

// Load state. PARADO never tried; BAIXANDO has a thread in flight; PRONTO has the grid in memory; FALHOU is terminal until the next guia_iniciar.
enum { EPG_PARADO, EPG_BAIXANDO, EPG_PRONTO, EPG_FALHOU };
int epg_estado(void);

// Device-local memory policy, set on the drawing thread. Workers capture it;
// low mode retains current programmes and the next 24 hours. Full mode may
// refresh a shortened binary cache to recover later programmes.
enum { EPG_MEMORIA_AUTO, EPG_MEMORIA_BAIXA, EPG_MEMORIA_COMPLETA };
void epg_memoria_definir(int modo, long ramMB);

// Native account schedules never match another account's IDs or names.
// Configure on the drawing thread; the worker captures each URL and profile.
typedef struct { int tipo; unsigned id; char url[1100]; } EpgContaFonte;
void epg_contas_configurar(const EpgContaFonte *fontes, int n);
void epg_conta_ids(int tipo, unsigned id, const char *const *ids, int n);
int epg_canal_estado(const char *canal);
// State of one source while other account schedules may still be loading.
int epg_fonte_estado(const char *chave);
int epg_match_canal(const char *canal, const char *epgId, const char *nome);
unsigned epg_revisao(void);

// Starts the load thread if it has not run yet. Idempotent.
void epg_iniciar(void);
void epg_fonte_m3u(const char *url);
void epg_so_provedores(int so);
void epg_recarregar(void);
// Invalidates the private grid and the previous worker. The public epgshare01 files stay on disk, ready to reuse without the network.
void epg_abrir_sessao(int perfil);

// Publishes the thread's result to the main thread and asks for a reload when the grid has got old. Call per frame while the guide or the channels overlay is alive. Each publication SWAPS the whole grid: the epg_match indices and the `titulo` of EpgProg obtained before die. Whoever keeps an EpgProg between frames has to redo the query when epg_passo publishes (the guide already does this, because the state goes back to PRONTO).
//
// HOW FAR THE GRID COVERS (measured on 2026-09-18 on the real epgshare01 XML files): from 3.3 to 3.8 days AHEAD of the download and up to 1.8 days BACK, per source. A week does NOT come in the file: it is not a question of retention, the publisher stops there. The module keeps everything that is future and up to 48 h of past. To know how far it goes, use epg_janela/epg_janela_total, and the guide should treat what is BEYOND the window as "no data", not as "nothing on air".
void epg_passo(void);

// Index of the grid channel that matches `nome` (the name the addon gives), or -1. Only answers with epg_estado()==EPG_PRONTO; before that it returns -1 and the caller has to try again later.
int  epg_match(const char *nome);
// By the <channel> id of the grid (the Xtream epg_channel_id), exact. Only returns a channel WITH a programme; -1 means "try by name" (#158).
int  epg_match_id(const char *id);
// Sixth source, optional: the IPTV provider's own XMLTV grid (gzip or XML). "" removes it. It may be called from any thread; the (re)load happens in epg_passo. The URL may carry a credential: epg.c never prints it.
void epg_fonte_extra(const char *url);
// The ids (Xtream epg_channel_id) that matter in the provider's grid: only they go into it (the file brings the whole panel). NULL/0 removes the filter. Copy; it applies from the next load.
void epg_fonte_extra_ids(const char *const *ids, int n);

// GRID COUNTRIES (#158): which epgshare01 files go in. `codigos` is a list of ISO country codes ("RO", "RO,BR"; "GB" = "UK"); empty or only unknown ones = the usual five (BR1, BR2, PT1, MX1, AR1). Changing it reloads the grid at the next epg_passo. Returns how many files were kept. epg_paises_ativos: the countries in use, for the log and the screen. epg_pais_existe: whether there is a file for the country.
int epg_paises_definir(const char *codigos);
const char *epg_paises_ativos(void);
int epg_pais_existe(const char *pais);

// The name without the panel's country/package prefix ("RO: Pro TV" -> "Pro TV"). `pais` (optional, 4 bytes) receives the 2-letter code when the prefix is one, in capitals; "" otherwise. Does not allocate: returns a pointer inside `s`.
const char *epg_sem_prefixo(const char *s, char pais[4]);

// Programme ON AIR at the instant `agora` (any instant, not only the present: to draw tomorrow's column, pass tomorrow) on channel `epg` (index returned by epg_match). Returns 1 and fills *p. 0 = no grid, outside the window, or a gap between programmes: the three are indistinguishable here; use epg_janela to tell "no data" from "gap".
int  epg_agora(int epg, time_t agora, EpgProg *p);

// The k-th programme AFTER the one on air at `agora` (k=0 is the next one). Same return.
int  epg_proximo(int epg, time_t agora, int k, EpgProg *p);

// --- MULTI-DAY GRID ----------------------------------------------------------
// Window covered by the channel's grid: the start of the first retained programme and the end of the last. Returns 0 (and does not touch *ini/*fim) if the channel has no grid. It is the only way to say truthfully "the programming ends here".
int  epg_janela(int epg, time_t *ini, time_t *fim);

// Uniao das janelas de todos os canais. 0 = grade vazia.
int  epg_janela_total(time_t *ini, time_t *fim);

// How many programmes the grid retains for the channel (to size buffers).
int  epg_total(int epg);

// Channel programmes that TOUCH the interval [de, ate) (end > de and start < ate), in start order. With `out`, it writes and returns at most `cap` (never more than fits the buffer: #344); if it returned `cap`, there may be more, and whoever wants everything pages with epg_faixa_desde. With out NULL, it only counts and returns how many EXIST. A programme that crosses `de` comes in whole, with its real start (earlier than `de`); the guide decides how to draw the part outside. No allocation; O(log n + result).
int  epg_faixa(int epg, time_t de, time_t ate, EpgProg *out, int cap);
// The same, skipping the first `pular` of the sequence. To page: each call passes the total already delivered, and each programme is seen only once, even with overlap in the grid (the time cannot serve as a cursor).
int  epg_faixa_desde(int epg, time_t de, time_t ate, int pular, EpgProg *out, int cap);

// --- GRIDS BY SOURCE (TV guide, M4/M5/M9) -----------------------------------
// Besides epgshare01 (source 0, by country), up to EPG_MAX_EXTRAS grids from those who KNOW them: the Xtream xmltv.php, the url-tvg of an M3U, one XMLTV per URL in Settings. Each one has the KEY of the channel source it belongs to ("xt", "m1a2b3c4"; "" = applies to all), the URL (may carry a credential: it never goes to the log, and on disk only a hash stays) and a FILTER: the epg ids and the names from the list. The grid is read IN STREAM (xmltv.h) and only the filter's channels are kept. The result goes to a binary cache per source (epg-x-<chave>.bin), which the next opening reads without touching the network while it is less than 12 h old. No file size limit: the limit now is retained memory (programmes and titles), with one log line.
#define EPG_MAX_EXTRAS 40
typedef struct {
  const char *chave;           // chave da fonte de canais (ltv.h)
  const char *url;
  const char *const *ids;      // epg ids da lista (tvg-id, epg_channel_id)
  int nIds;
  const char *const *nomes;    // nomes da lista (crus: o epg normaliza)
  int nNomes;
} EpgExtra;
// Copies everything. If the URL or the source changed: reloads at the next epg_passo. If only the filter changed: it applies from the next load.
void epg_extras_definir(const EpgExtra *v, int n);

// The result of each grid at the last load, for the source's health and the log.
typedef struct {
  char chave[24];
  int  ok;                 // 1 = came in (from the network or the cache)
  int  deCache;            // 1 = veio do cache binario
  int  canais, programas;
  long long bytes;         // bytes read from the network (0 from the cache)
  long idadeS;             // age of what came in
  int  descartados;        // programas fora por teto de memoria
} EpgFonteInfo;
int epg_fontes_info(EpgFonteInfo *out, int max);

// CASCADE MATCHING (M5), explainable: 1) exact epg id (case-insensitive), first in the grid of the source itself (`fonte` = key, NULL = any); 2) tvg-name and 3) exact normalized names; 4) nicknames and the affiliate/prefix rules of epg_match. The fuzzy match does NOT match by itself: it only suggests (epg_sugerir). The manual one belongs to the guide, which stores the choice. Returns the index or -1; *metodo = EPG_M_*.
enum { EPG_M_NENHUM = 0, EPG_M_ID, EPG_M_NOME, EPG_M_ALIAS, EPG_M_MANUAL };
int epg_casar(const char *fonte, const char *epgId, const char *tvgNome,
              const char *nome, int *metodo);
// Grid channel per source + exact id (the stored manual choice). -1 = none.
int epg_achar(const char *fonte, const char *id);
// For the panel "Escolher grade deste canal" (choose the grid for this channel): the grid channels WITH programmes most similar to `nome` (words in common), from best to worst.
int epg_sugerir(const char *nome, int *out, int max);
int epg_n_canais(void);
const char *epg_canal_id(int epg);
const char *epg_canal_nome(int epg);
const char *epg_canal_icone(int epg);      // XMLTV <icon src>; "" = absent
const char *epg_icone_id(const char *fonte, const char *id); // also channels without programmes
const char *epg_canal_fonte(int epg);      // "" = epgshare01

// --- TEST SURFACE -----------------------------------------------------------
// epg_xml_processar feeds the parser without network or disk: the tests call this with a model XMLTV and check match/agora. Outside tests, only the load thread uses it.
void epg_teste_limpar(void);
int  epg_xml_processar(char *xml);   // consome/estraga o buffer

#endif
