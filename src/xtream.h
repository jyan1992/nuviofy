// XTREAM CODES, as one more channel source for the guide.
//
// WHAT IT IS: the most common IPTV format on the market: a server, a user and a password.
// The API is plain HTTP with JSON:
//   <servidor>/player_api.php?username=U&password=P&action=get_live_categories
//   <servidor>/player_api.php?username=U&password=P&action=get_live_streams
// and a channel plays from a predictable URL, with no "creating a link":
//   <servidor>/live/U/P/<stream_id>.m3u8
// (the same thing an Xtream M3U brings, line by line).
//
// WHY IT EXISTS: people arrived with "I've tried putting my xtream address but nothing
// happens". They had pasted the server into the "Portal IPTV" field in Settings, which is
// Stalker (portal + MAC), and nothing happened. This module is the sibling of stalker.c:
// same per-profile registration shape, same delivery of channels to the guide (guia.c),
// same URL resolution at play time (app.c). What differs is that here there is NO token,
// NO link that expires and NO handshake: the URL is stable and carries the credential inside.
//
// THE CREDENTIAL IS THE URL. User and password travel in the path of every channel URL.
// Therefore: (1) it lives in xtream-p<N>.txt, per profile, never in the package nor in git
// (see the exclusion list in tools/arm.sh and tizen-art.sh); (2) it never goes out through
// printf, because registro.c shows stdout ON SCREEN; (3) the Settings screen shows only the
// server and the user, and the password never comes back in clear; (4) the channel URL
// only exists in the player's source list, which dies with the player: it does not go into
// favorites, the catalog cache or progress (the id "xtream:<n>" is what gets stored).
#ifndef NV_XTREAM_H
#define NV_XTREAM_H

#include <time.h>
#include <stdint.h>

// ---------------------------------------------------------------- cadastro
void xtream_carregar(void);
int  xtream_configurado(void);          // servidor, usuario e senha presentes
int xtream_definir_servidor(const char *servidor);
int xtream_conta_definir(const char *servidor,const char *usuario,const char *senha);
void xtream_definir_usuario(const char *usuario);
void xtream_definir_senha(const char *senha);
void xtream_esquecer(void);
// For the Settings screen. The server without the scheme; the user whole (it is not a secret
// on its own); the password as "••••" at its real length. Module memory, valid until the
// next call.
const char *xtream_servidor_curto(void);
const char *xtream_usuario(void);
const char *xtream_senha_mascarada(void);

// Per-account connection policy: 0 Auto, 1 On, 2 Off. Unknown limits stay Off.
int xtream_conexoes_modo(void);
void xtream_definir_conexoes_modo(int modo);
int xtream_conexoes_limitadas(void);
int xtream_url_limitada(const char *url);

// ----------------------------------------------------------------- canais
typedef struct {
  char id[80];        // "xtream:<stream_id>"
  char nome[140];
  char logo[480];
  char categoria[64];
  char epgId[64];     // the server's epg_channel_id, when there is one
} XtreamCanal;

// The same list IN STREAMING (TV guide): `cat` receives the categories in the panel's order
// with the count of each (before any channel), `cb` each channel (0 = stop). No intermediate
// vector. Returns the panel's total.
typedef struct {
  const char *id, *nome, *logo, *categoria, *epgId;
  int num;           // "num" from the panel (0 = not sent)
  int catOrdem;      // position of the category in the panel's list
  int semCategoria;  // category id absent/unknown; preserve a real provider group named Outros
  int arquivo, arquivoDias;   // tv_archive (catch-up, v2)
} XtreamItem;
typedef int (*XtreamCb)(const XtreamItem *c, void *u);
int xtream_canais_cb(void (*cat)(const char *nome, int ordem, int n, void *u),
                     XtreamCb cb, void *u, int *total);
int xtream_canais_cb_sessao(void (*cat)(const char *, int, int, void *),
                     XtreamCb cb, void *u, int *total, uint64_t sessao);
// Downloads the live categories and channels and fills `saida`. Returns how many; 0 without
// registration or without a response. BLOCKS: it runs on the guide's thread.
int xtream_canais(XtreamCanal *saida, int max);
// Same request, with the guide's opening captured before the worker is created.
int xtream_canais_sessao(XtreamCanal *saida, int max, uint64_t sessao);
// Why the LAST xtream_canais returned 0 (issue #112): XT_OK (it answered, even if empty, or
// there is no registration), XT_SEM_RESPOSTA (no response), XT_RECUSOU (auth 0). The guide
// says this on screen; before, the Xtream "0" vanished among the add-on channels and only
// the log knew.
// XT_PAGINA (#158): it answered, but with an HTML page (Cloudflare, WAF, captive portal)
// instead of the list: not a wrong password, although the first version said it was.
// XT_HTTP: it answered 4xx/5xx that is not a credential problem; the code is in
// xtream_ultimo_http (403 block, 429 burst, 458 screens, 5xx panel).
enum { XT_OK, XT_SEM_RESPOSTA, XT_RECUSOU, XT_PAGINA, XT_HTTP };
int xtream_ultima_falha(void);
int xtream_ultimo_http(void);
// How many channels the server sent in the LAST xtream_canais, even the ones that did not fit
// in `max` (the guide uses it to say "Showing N of M").
int xtream_ultimo_total(void);

// ----------------------------------------------------------------- account
// user_info from player_api.php (#158). Everything optional: -1/0/"" = not sent.
typedef struct {
  int  valido;             // houve user_info na resposta
  int  http;               // request status (0 = no response)
  int  curl;               // Casa (2026-12-15): libcurl code when http == 0 (0 = unknown)
  int  auth;
  char status[24];         // "Active", "Expired", "Banned", "Disabled"
  long long expira;        // epoch; 0 = sem vencimento
  int  conexoes, maxConexoes;
  int  teste;              // is_trial
  int  formatosDeclarados; // allowed_output_formats veio
  int  temM3u8, temTs;
  int  fusoConhecido;      // server_info had time_now + timestamp_now
  long fusoSeg;            // server local time minus UTC, in seconds (catch-up URLs)
} XtreamConta;
// Goes to the network (BLOCKS: the guide's thread) and keeps the copy. 1 if user_info came back.
int xtream_conta_ler(XtreamConta *c);
// The last copy, no network. 1 if valid.
int xtream_conta(XtreamConta *c);
// Parsing only, for the tests.
int xtream_conta_parse(const char *json, XtreamConta *c);
// What the screen should warn about the account at `agora` (epoch).
enum { XA_NADA, XA_RECUSOU, XA_EXPIRADA, XA_DESATIVADA, XA_TELAS_CHEIAS, XA_VENCE_LOGO };
int xtream_conta_aviso(const XtreamConta *c, long long agora);

// ------------------------------------------------------------ reproducao
int xtream_e_id(const char *id);
// Builds the channel URL in `url`. It does not go to the network: it is only the registration
// plus the id. 0 when the id is not from this module or there is no registration.
int xtream_url(const char *id, char *url, unsigned n);
// The formats to try, in order ("m3u8"/"ts"), by what the account declares and what has
// already played in this session. Returns how many (1 or 2).
int xtream_formatos(const char *ext[2]);
// A URL com a extensao pedida.
int xtream_url_formato(const char *id, const char *ext, char *url, unsigned n);
// Notes that this URL played (loadCompleted): its format goes first in the next channels of
// the session.
void xtream_formato_funcionou(const char *url);

// --------------------------------------------------------- short guide
// get_short_epg of ONE channel (#158): without the whole XMLTV. `titulo` is already decoded
// from base64. xtream_epg_curto BLOCKS (network); returns how many, or -1 on failure (HTTP
// status in *status, 0 = no response).
typedef struct { time_t ini, fim; char titulo[112]; } XtreamProg;
int xtream_epg_curto(const char *id, XtreamProg *out, int cap, int *status);
// Retry-After (s) from the panel's last response; 0 = not sent.
int xtream_ultimo_retry_after(void);
int xtream_epg_parse(const char *json, XtreamProg *out, int cap);
// The provider's own XMLTV guide (<servidor>/xmltv.php), where each channel's epg_channel_id
// exists (#158). It carries the credential: never in the log. 0 without registration, or on
// Samsung with an http panel (blocked, see xtream.c).
int xtream_url_xmltv(char *url, unsigned n);

void xtream_fonte_selecionar(unsigned id);
int xtream_fonte_configurado(unsigned id);
int xtream_fonte_canais(unsigned id, XtreamCanal *out, int max, uint64_t sessao);
int xtream_fonte_canais_cb(unsigned id, void (*cat)(const char *, int, int, void *),
                         XtreamCb cb, void *u, int *total, uint64_t sessao);
int xtream_fonte_xmltv(unsigned id, char *out, unsigned n);
int xtream_fonte_total(unsigned id);
int xtream_fonte_estado(unsigned id, int *http);
void xtream_fonte_esquecer(unsigned id);
int xtream_formatos_canal(const char *id, const char *ext[2]);
// CATCH-UP (tv_archive). Days of archive the panel declares for the channel (0 = none),
// from the last full channel list of its source (kept in a small file per source, so a
// guide loaded from cache still knows). xtream_url_arquivo builds the panel's timeshift
// URL for a program that started at `ini` and lasts `minutos`.
int xtream_arquivo_dias(const char *id);
int xtream_url_arquivo(const char *id, time_t ini, int minutos, char *url, unsigned n);
int xtream_conta_canal(const char *id, XtreamConta *out);
void xtream_formato_canal_funcionou(const char *id, const char *url);
void xtream_fontes_invalidar(void);
#endif
