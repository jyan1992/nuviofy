// NETWORK HEALTH: "sem internet" and "internet de volta" for the clock island.
//
// Mockup approved by the owner on 02/10 (states "Sem internet" and "Conexao
// voltou", badge "sinal novo"). Until now there was no GLOBAL connectivity signal:
// rede.c answers request by request and each module swallowed its own
// failure: the home stayed empty and the person did not know whether it was the app, the addon or the
// house without internet. This module ONLY COUNTS: rede.c reports each request
// that finished (transport ok, or transport failure), and the state comes out of here.
//
// WHAT COUNTS AS A FAILURE: only TRANSPORT: DNS, connection refused, timeout, TLS that
// did not close, connection dropped in the middle (CURLcode 6, 7, 28, 35, 52, 55, 56; on
// Tizen-wasm, XHR with status 0). HTTP 4xx/5xx is NOT a network failure: the server
// answered. A CANCELLED request (the thread gave up, the cap cut it) counts for nothing.
// A local address (127.x, localhost, 10.x, 192.168.x: the app's own proxy,
// the house's P2P server) counts for neither side: it answers with the
// internet down and would be "coming back" all the time.
//
// HYSTERESIS, so that it does not flicker in a corner of the TV:
//   - NO INTERNET needs 3 failures IN A ROW (no success in between), from at
//     least 2 different hosts, over at least 3 s. A slow addon only
//     times out on one host; a site that is down does not bring down the others.
//   - BACK is the first success after that.
//   - After coming back, a 10 s grace period before it can declare "no" again.
//
// Thread-safe (rede.c calls it from any thread). The core (rede_saude_passo) is
// pure and has no clock of its own, for the test (tests/redesaude.c).
#ifndef NV_REDESAUDE_H
#define NV_REDESAUDE_H

#define REDE_SAUDE_FALHAS   3
#define REDE_SAUDE_HOSTS    2
#define REDE_SAUDE_JANELA   3000u
#define REDE_SAUDE_CARENCIA 10000u
// #382: after boot the TV's resolver takes minutes to answer (19 curl 28
// "Resolving timed out" on different hosts, with the house not down). While
// no request has succeeded yet, in the first 60 s, a DNS timeout does not count.
// CURLcode 28 without resolving arrives here as REDE_CURL_DNS_LENTO.
#define REDE_CURL_DNS_LENTO 1028
#define REDE_SAUDE_ARRANQUE 60000u
// Casa (2026-12-18): GitHub #13, "the internet connection lost like 10 times in 30 mins" on a Fire TV with a weak
// Wi-Fi where other apps played fine. A slow link does not fail, it times out: images and addons that go past their
// timeout on two hosts within 3 s were enough to show "No internet" over the movie and "Internet back" a moment later.
// A sequence made ONLY of timeouts (CURLcode 28, and the DNS timeout after start-up) now needs 6 failures over 15 s;
// a hard failure in it (DNS error, refused, TLS, dropped connection) keeps the old 3 failures over 3 s, so a house
// that really went offline is still announced in seconds.
#define REDE_SAUDE_FALHAS_LENTO 6
#define REDE_SAUDE_JANELA_LENTO 15000u

typedef struct {
  int falhas;               // falhas de transporte seguidas
  unsigned primeira;        // ms of the first failure of the sequence, including retry
  unsigned ultimoOk;        // the window never starts before the last success
  int temOk;
  unsigned hosts[4];        // hosts distintos da sequencia (hash)
  int nHosts;
  int offline;              // 1 = "sem internet" declarado
  unsigned voltou;          // ms em que voltou (carencia)
  int voltouOk;
  unsigned seq;             // sobe a cada troca de estado
  unsigned inicio;          // ms of the first note (0 = none yet)
  int temInicio;
  int duras;                // Casa (2026-12-18): failures of the sequence that were not a timeout
} RedeSaude;

// The core: a request finished. `ok` 1 = transport ok, 0 = transport
// failure. `host` = hash of the host (0 = ignore). Returns 1 if the state changed.
int  rede_saude_passo(RedeSaude *s, int ok, unsigned host, unsigned agoraMs);
// Same, for a failure that is only a DNS timeout (ignored at start-up).
int  rede_saude_passo_dns(RedeSaude *s, unsigned host, unsigned agoraMs);
// Casa (2026-12-18): same, for a failure that is only a timeout (CURLcode 28): a slow link, see REDE_SAUDE_FALHAS_LENTO.
int  rede_saude_passo_lento(RedeSaude *s, unsigned host, unsigned agoraMs);

// For rede.c: the result of a request. `codigo` is the CURLcode (0 = ok) or,
// on wasm, 0 for a response and 6 for "no response". Codes that are not transport
// (cancellation, cap) are ignored right here.
void rede_saude_nota(int codigo, const char *url);
// Final result with the instant of the first failure of the retry (0 = now).
void rede_saude_nota_desde(int codigo, const char *url, unsigned primeiraMs);
// Current state and the counter of changes (whoever announces compares it with what it saw).
int      rede_saude_offline(void);
unsigned rede_saude_seq(void);

// REQUESTS PER HOST (the Network tab of the log panel, 03/10). Each request that
// finished counts for its host: requests, failures (transport or HTTP >= 400)
// and the time of the last 16 (the "typical" is the median). Only the HOST is stored:
// the path may carry the debrid key. Local addresses are left out.
#define REDE_HOSTS_MAX 24
typedef struct {
  char host[64];
  int pedidos, falhas;
  unsigned tipicoMs;       // median of the last measured; 0 = no measure
} RedeHost;
void rede_hosts_nota(const char *url, int codigo, int http, unsigned ms);
// Copia ate `max` hosts, os de mais pedidos primeiro. Devolve quantos.
int  rede_hosts_ler(RedeHost *dst, int max);
// For the "no internet" screen of the log send: consecutive transport failures
// and on how many hosts (up to 4), the last host that answered and how long
// ago. Returns 0 if no request has answered yet in this session.
#include <stddef.h>
int  rede_saude_resumo(int *falhas, int *hosts, char *ultHost, size_t tam, unsigned *haMs);

#endif
