// LOCAL torrent resolution via debrid (Real-Debrid, TorBox, Premiumize and AllDebrid), directDebridResolver.js of the web app.
//
// Addons such as Torrentio/Comet without a debrid key in the URL return streams with ONLY `infoHash`, without `url`. The web takes the debrid key from the ACCOUNT (sync_pull_provider_credentials, provider "debrid:realdebrid") and turns the hash into a direct link at the moment of playing. Without this the native app discarded all those streams and the list came out empty: "addon streams don't work".
//
// THREE SERVICES: Real-Debrid, TorBox and Premiumize. Until 1.3.12 only the first had a resolver, and whoever had another got "servico sem resolvedor aqui" in the log and then lost ALL the torrent's sources ("145 torrents sem debrid descartados"). That hit 13 of the 26 people whose record arrived from that version.
//
// AUTOMATIC rule: it only resolves what is ALREADY CACHED in the service. Telling the service to start downloading and waiting is not "play now", and the TV would sit on a network thread with nothing to show. The MANUAL choice of a torrent outside the cache is the exception: debrid_resolver_escolhido.
#ifndef NV_DEBRID_H
#define NV_DEBRID_H

#include <stdint.h>

// STABLE IDs for each service's local order and budget. Add new services at the end: these numbers may be kept in the device's settings.
enum { DEBRID_RD = 0, DEBRID_TB = 1, DEBRID_PM = 2, DEBRID_AD = 3, DEBRID_N = 4 };
const char *debrid_servico_nome(int servico);   // name for the screen; "" if invalid
const char *debrid_servico_id(int servico);     // credential slug; "" if invalid
int debrid_servico_por_nome(const char *nome); // service name/slug; -1 if unknown
// Has an effective key, and was not refused in this search nor is without a plan.
int debrid_servico_disponivel(int servico);

// Account read by sync: one reply is a complete set, including the providers that are missing. The worker fills the copy; only the session that asked publishes it. Never carry the key into a log, a diagnostic URL or i18n.
typedef struct { char chave[4][200]; } DebridConta;
void debrid_conta_iniciar(DebridConta *conta);
void debrid_conta_definir(DebridConta *conta, const char *servico, const char *chave);
int  debrid_aplicar_chaves_conta(const DebridConta *conta, uint64_t sessao);
void debrid_aplicar_chaves_locais(const DebridConta *conta);
void debrid_abrir_sessao(uint64_t sessao);

// Capture when a job is dispatched, before switching profile. All of its HTTP calls read these keys and this episode, never those of the person who logged in while the worker was on the network. The context lives until sair().
typedef struct {
  char chave[4][200];
  int temporada, episodio;
  uint64_t sessao;
  unsigned busca;
} DebridContexto;
void debrid_contexto_capturar(DebridContexto *contexto);
void debrid_contexto_entrar(const DebridContexto *contexto);
void debrid_contexto_sair(void);

// Key coming from the account. `servico` is the suffix of "debrid:<servico>": realdebrid/real-debrid, torbox and premiumize (with or without a hyphen). One key per service; calling again for another service does NOT erase the previous one.
void debrid_definir_chave(const char *servico, const char *chave);
int  debrid_ativo(void);          // has a key for a service we know how to resolve
// "https://host" of each service's API with a key that can resolve (aquecer.c).
int  debrid_origens(const char **origens, int max);
void debrid_esquecer(void);       // logout (the local key, typed on the TV, stays)

// Key TYPED ON THIS TV (Settings > Integracoes > Debrid). It counts in place of the one from the account, for the same service; empty erases it. Accepts the same names as debrid_definir_chave, plus "alldebrid"/"all-debrid", a service the official web app does not have, so it only arrives here.
void debrid_definir_chave_local(const char *servico, const char *chave);
// De onde vem a chave em uso: 0 nenhuma, 1 conta, 2 digitada nesta TV.
int  debrid_origem(const char *servico);
// "····abcd" (only the last 4) or "" with no key. Returns `dst`.
const char *debrid_chave_mascarada(const char *servico, char *dst, unsigned n);
// "Testar chave" of AllDebrid (GET /v4/user). BLOCKS: use it on a thread. 1 = premium account (`msg` says until when); 0 = not (`msg` says the reason). The sentence never carries the key nor the account's user/e-mail.
// `msg` is always an i18n key; premium with an expiry brings the date dd/mm/aaaa in `data` (whoever shows it uses "premium até %s").
int  debrid_testar_alldebrid(char *msg, unsigned n, char *data, unsigned nd);
// Same contract for RD/TB/PM; cache per key for 5 min, failures included. BLOCKS: use it on a thread. It also feeds the account warnings before resolving.
int  debrid_testar_conta(int servico, char *msg, unsigned n, char *data, unsigned nd);

// Target episode of the next resolution (0,0 = film). Used to choose the right file inside a whole-season torrent.
void debrid_definir_episodio(int temporada, int episodio);
// The same pair, handed back: the P2P (p2p.c) chooses the episode's file with it.
void debrid_episodio(int *temporada, int *episodio);

// BLOCKS. Returns 1 and writes into `url` a direct link that plays; 0 if it failed. ONLY content IN CACHE: this is the path of the AUTOMATIC choice.
int  debrid_resolver(const char *infoHash, int fileIdx, char *url, unsigned n);
// Mesma consulta: *fora recebe a negativa conhecida deste torrent, nunca erro HTTP.
int  debrid_resolver_cache(const char *infoHash, int fileIdx, char *url, unsigned n, int *fora);
// Resolves ONLY this service, without generating links for the following ones. The url comes out empty on every failure; *fora = 1 only if THIS service answered out of cache. Account error, HTTP and a missing key are not a cache refusal.
int  debrid_resolver_servico_cache(int servico, const char *infoHash, int fileIdx,
                                   char *url, unsigned n, int *fora);

// THE PERSON CHOSE THIS TORRENT ON THE SHEET, and so the rule "only what is in cache" no longer applies. This is TorBox's "P2P": the torrent outside the cache that the service downloads via P2P. In the official Stremio/Nuvio, choosing one of these makes the service download (the addon opens a link that does createtorrent) and plays when it finishes. Here, until this fix, TorBox answered "out of cache" and the source simply did not play, and the manual choice did not even reach the debrid (see stream_resolver_escolhida in streams.h).
//
// It first tries as debrid_resolver (cached in ANY service with a key: cached on Premiumize does not make TorBox download). If there is none, it asks TorBox to DOWNLOAD (createtorrent WITHOUT add_only_if_cached) and watches the progress for a few seconds. Real-Debrid already starts downloading in addMagnet.
//   1               -> `url` ready, plays; `servico` receives who resolved it
//   DEBRID_BAIXANDO -> the service is downloading: `servico` receives the name ("TorBox") and `*pct` the progress 0-100 (-1 if unknown). The torrent stays in the account; choosing again later plays it.
//   0               -> it failed (no key, account refused, no video)
#define DEBRID_BAIXANDO 2
int  debrid_resolver_escolhido(const char *infoHash, int fileIdx, char *url,
                               unsigned n, char *servico, unsigned ns, int *pct);

// How many torrents the current search found OUT OF CACHE (the automatic does not touch them). Reset by debrid_nova_busca. Used so the "no source works" card can say there is a torrent to download, and that the sheet sends it to download.
int  debrid_fora_de_cache(void);

// A SEARCH FOR SOURCES STARTED (addons_buscar). Forgets the ACCOUNT refusals of the previous search: the next search tries every service with a key again.
//
// Why it exists (record 1541, webOS 1.4.0): TorBox returned HTTP 403 on createtorrent for 8 torrents in a row of the SAME search. An account error (plan, limit, key) does not change from one torrent to the next: each extra attempt was a trip of up to 15 s and the same line in the log. See debrid.c.
void debrid_nova_busca(void);

// The service that refused by the ACCOUNT in this search, as a short text ("TorBox 403"). Returns 1 and writes into `dst` when there was one; 0 if not. Used so whoever shows "no source works" states the cause instead of the generic phrase.
int  debrid_recusa(char *dst, unsigned n);

// ACCOUNT WITHOUT A PLAN (TorBox PLAN_RESTRICTED_FEATURE, Premiumize "Account not premium."): the service goes out for the SESSION, not just for the search. See debrid.c.
//   debrid_eh_sem_plano    - does the reply (status + body) say that?
//   debrid_sem_plano       - mask of the services with a key in that state
//   debrid_sem_plano_novo  - the same mask, but only of those not yet warned; marks them as warned (one warning per session)
//   debrid_sem_plano_frase - the short phrase in Portuguese (i18n key) for the mask, or NULL if it is 0
int  debrid_eh_sem_plano(int st, const char *corpo);
int  debrid_sem_plano(void);
int  debrid_sem_plano_novo(void);
const char *debrid_sem_plano_frase(int mascara);
// The NAME of the service when the mask has only one and it is a PLAN case (not the refused AllDebrid key): "TorBox", "Premiumize", "Real-Debrid", "AllDebrid". NULL in the other cases: the caller uses the long phrase above. For the island's short phrase ("Seu TorBox está sem plano...").
const char *debrid_sem_plano_nome(int mascara);

// FILES OF A SOURCE IN TORBOX (partes.h). They do not depend on the search in progress; the key is TorBox's effective key at the moment of the call. No URL goes to the log.
//   debrid_tb_disponivel: 1 there is a key that can use the API, 0 no key, -1 account without a plan for the API.
//   debrid_tb_mylist:     BLOCKS. GET torrents/mylist or usenet/mylist (id <= 0 = all items; fresh = bypass_cache, without it the TorBox cached copy comes, which is faster). Body (free) or NULL; *st receives the HTTP.
//   debrid_tb_link:       BLOCKS. requestdl of a file; 1 = `url` is the CDN link.
//   debrid_tb_adicionar:  BLOCKS. Puts the torrent in the account ONLY if it is already cached; returns the id or -1.
//   debrid_tb_airlock:    BLOCKS. PUT editing the item (torrent or usenet) only with `airlocked`: 1 turns on the Airlock (out of the 30-day purge), 0 turns it off. 1 = done; 0 = refused or no reply, and `detalhe` (may be NULL) receives TorBox's phrase (plan quota, for example).
// Changes only with account session or effective TorBox key, never a search.
unsigned debrid_tb_geracao(void);
int   debrid_tb_disponivel(void);
// One page of DEBRID_TB_PAGINA items (TorBox's cap): an account with more items than that needs more pages (`pagina` 0, 1, ...).
#define DEBRID_TB_PAGINA 1000
char *debrid_tb_mylist(int usenet, int id, int pagina, int fresco, int *st);
int   debrid_tb_link(int usenet, int id, int arquivo, char *url, unsigned n);
int   debrid_tb_adicionar(const char *hash);
int   debrid_tb_airlock(int usenet, int item, int ligar, char *detalhe, unsigned n);

#endif
