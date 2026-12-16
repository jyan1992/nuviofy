// Simple HTTP(S) fetch, for memory.
//
// It uses the DEVICE's libcurl through dlopen. Writing TLS by hand was out of the question and the
// SDK does not bring a libcurl to link against - but /usr/lib/libcurl.so.5 exists on the TV, and the
// addons only speak https. On the Mac it uses the system's libcurl.
#ifndef NV_REDE_H
#define NV_REDE_H

#include <stddef.h>
#include <stdint.h>

/* Additive API for workers/plugins. It does not use the per-thread state of the wrappers.
 * The request BLOCKS; run it outside the drawing. Strings, body and callback
 * stay valid until it returns. rede_resposta_limpar frees both allocations.
 * max_bytes/max_cabecalhos zero use safe limits, never "unlimited".
 * TLS is verified; ca_arquivo overrides the trusted bundle registered at
 * startup (rede_discord_ca), or uses the system trust if there is no bundle.
 * Redirects are HTTP(S) only, with no HTTPS downgrade. The owner's headers and body
 * do not cross origins; authenticated 307/308 across origins are refused.
 * The WGT synchronous XHR does not offer this contract: it returns INDISPONIVEL without
 * starting I/O, except a public HTTPS GET with receber_corpo, without redirects,
 * headers, job or interval (streaming fetch). The old wrappers remain
 * available with their limits.
 */
typedef struct RedeGrupo RedeGrupo;
typedef struct RedeJob RedeJob;
typedef enum {
  REDE_OK = 0, REDE_ENTRADA, REDE_INDISPONIVEL, REDE_MEMORIA,
  REDE_TRANSPORTE, REDE_PRAZO, REDE_CANCELADO, REDE_GERACAO,
  REDE_LIMITE_CORPO, REDE_LIMITE_CABECALHOS, REDE_REDIRECT
} RedeErro;
#define REDE_CORPO_PADRAO (8u * 1024u * 1024u)
#define REDE_CORPO_MAXIMO (32u * 1024u * 1024u)
#define REDE_CAB_PADRAO 16384u
#define REDE_CAB_MAXIMO 65536u
#define REDE_CAP_CORPO 1u
#define REDE_CAP_JOB 2u
#define REDE_CAP_REDIRECT 4u
#define REDE_CAP_INTERVALO 8u

typedef struct {
  uint64_t bytes;       /* payload on the wire, before decompression */
  unsigned ms;         /* duracao real; nunca inventa janelas de 1 s */
  unsigned inicio_ms;  /* relative to the first byte of the body */
  int completa;        /* >=1 s; amostra final curta vale 0 */
} RedeIntervalo;
typedef struct {
  const char *metodo;   /* NULL = GET; GET/HEAD/POST/PUT/PATCH/DELETE */
  const char *url;
  const char *const *cabecalhos;
  const void *corpo;
  size_t n_corpo;       /* binario, nao strlen */
  unsigned prazo_ms;    /* total, inclusive redirects; 0 = 15 s, max 300 s */
  size_t max_bytes, max_cabecalhos;
  int seguir;          /* 0 = devolver 3xx; 1 = ate 5 redirects */
  const char *ca_arquivo;
  /* #290: 1 = PERSONAL server configured by the person (Jellyfin/Emby/Plex),
   * which usually has a self-signed or local network certificate. The certificate
   * stops being verified ONLY while the request stays on the SAME origin
   * (scheme+host+port) as `url`; a redirect to another origin verifies again.
   * The rest of the app keeps verifying. */
  int tls_pessoal;
  RedeJob *job;
  void (*intervalo)(const RedeIntervalo *, void *);
  void *intervalo_usuario;
  /* Optional streamed/discarded GET: keeps only a 512-byte prefix. Stops at
   * window or cap, never allocates the media body. A byte cap does not prove
   * a completed time window. Zero keeps the normal buffered contract. */
  unsigned janela_corpo_ms;  /* from first body byte; max 60 s */
  uint64_t max_descartado;    /* required with window; max 2 GiB */
  int (*parar)(void *);       /* additional caller cancellation, no UI work */
  void *parar_usuario;
  /* Decoded body chunks, without allocating corpo; 0 aborts the request.
   * Only final HTTP 2xx chunks reach this callback; max_bytes still applies. */
  int (*receber_corpo)(const void *, size_t, void *);
  void *corpo_usuario;
  /* 1 = media Range read: follow an https->http redirect like the player does
   * (debrid links). Cross-origin hops already drop every caller header. */
  int rebaixar_midia;
} RedePedido;
typedef struct {
  int status, curl_erro;
  RedeErro erro;        /* HTTP 4xx/5xx is a response, not a transport error */
  char *corpo, *cabecalhos;
  size_t n_corpo, n_cabecalhos;
  char final[4096], host[256], mime[128]; /* the final one may be private: never log it */
  int retry_after_s;
  unsigned ms, primeiro_byte_ms, corpo_ms, intervalos_completos;
  uint64_t bytes_fio;   /* separado de n_corpo (descomprimido) */
  unsigned char prefixo[512];
  unsigned n_prefixo;
  int fim_janela, fim_teto; /* intentional discard stops, not transport EOF */
} RedeResposta;
unsigned rede_pedido_capacidades(void);
int rede_pedir(const RedePedido *pedido, RedeResposta *resposta);
void rede_resposta_limpar(RedeResposta *resposta);

/* The group lives outside the request: advancing when switching account/profile/title invalidates
 * all previous jobs. Retained jobs prevent UAF; no generation becomes valid again.
 * Cancelling a job does not cancel its siblings. Releasing the owner's group does not
 * cancel it; cancel explicitly at shutdown. The caller
 * must also check rede_job_estado when publishing to a UI queue: changing
 * the generation AFTER the return cannot withdraw a result already delivered.
 * No scheduler/pool: it integrates the current workers. No compiler TLS.
 */
RedeGrupo *rede_grupo_criar(void);
void rede_grupo_soltar(RedeGrupo *grupo);
uint64_t rede_grupo_avancar(RedeGrupo *grupo);
void rede_grupo_cancelar(RedeGrupo *grupo);
RedeJob *rede_job_criar(RedeGrupo *grupo);
void rede_job_reter(RedeJob *job);
void rede_job_soltar(RedeJob *job);
void rede_job_cancelar(RedeJob *job);
RedeErro rede_job_estado(RedeJob *job);

/* Bounded, validated byte ranges for the local DTS demuxer. Unlike the old
 * long-offset API this works past 2 GiB on ARM. Only matching HTTP 206 bodies
 * are accepted; total is -1 when unknown. Caller frees the returned buffer.
 * Raw headers use one Name: value per line. Credentials are stripped when a
 * redirect changes origin. Cancelling also interrupts an idle transfer. */
/* cross: 0 = same origin, 1 = public headers only, 2 = no caller headers
 * after an HTTPS downgrade (including subsequent HTTPS hops). */
char *rede_range_headers(const char *raw, int public_only); /* caller frees */
char *rede_baixar_trecho64_final(const char *url, const char *headers,
                              int64_t start, int64_t end, long *size,
                              int64_t *total, int *status,
                              volatile int *cancelled, char *final, int *cross);
/* Optional guard for an actively awaited range. Atomic urgent flag is owned
 * by the caller for this synchronous call. Last retry can omit this guard. */
char *rede_baixar_trecho64_vigiado(const char *url,const char *headers,
    int64_t start,int64_t end,long *size,int64_t *total,int *status,
    volatile int *cancelled,char *final,int *cross,volatile int *urgent,
    unsigned idle_ms,int *stalled);
/* One streaming read "bytes=start-" for the Samsung converter: the body goes to
 * sink(opaque, data, n) as it arrives (return 0 to stop; it may block). Same
 * redirect and header rules as rede_baixar_trecho64_final. No limit on the
 * whole transfer; it aborts after stall_ms without a byte (time inside the sink
 * does not count). Returns 0 when the body ended, 1 when the sink stopped it,
 * -1 on error (*status = HTTP code or 0, *bytes = body bytes delivered). */
int rede_fluxo64(const char *url, const char *headers, int64_t start,
                 int (*sink)(void *opaque, const char *data, size_t n), void *opaque,
                 int64_t *total, int *status, volatile int *cancelled,
                 char *final, int *cross, long stall_ms, int64_t *bytes);
char *rede_baixar_trecho64_cab(const char *url, const char *headers,
                              int64_t start, int64_t end, long *size,
                              int64_t *total, int *status,
                              volatile int *cancelled);

typedef struct {
  int status;          // 0 = transporte sem resposta
  long bytes;          // body received; -1 when not measured
  unsigned long ms;    // tempo total da requisicao
  int limitado;        // 1 = o teto por requisicao foi atingido
  int cancelado;       // 1 = o cancelamento interrompeu a transferencia
} RedeMedida;

typedef struct {
  long max_bytes;             // 0 = sem teto adicional
  volatile int *cancelado;    // opcional; lido durante o recebimento
} RedeControle;

// Downloads all of `url` into a new buffer (NUL-terminated) and returns it; the
// caller frees it with free(). NULL on any failure. BLOCKS - call it from its own
// thread, never from the drawing loop.
char *rede_baixar(const char *url, int segundos);

// Same, but for BINARY content: returns the size in *n. The version above
// ends in NUL and serves JSON; an image has zeros in the middle and strlen would lie.
char *rede_baixar_bin(const char *url, int segundos, long *n);
// STREAMING GET: the body goes in pieces to `cb` (which returns 0 to cut the
// transfer on purpose, which counts as success) and nothing stays in memory.
// `maxBytes` 0 = no ceiling. 1 = finished (2xx); 0 = failure (*status = HTTP, 0 with no
// response). BLOCKS. Used by the XMLTV and the M3U of the TV guide.
int rede_baixar_fluxo(const char *url, int segundos, const char *const *cab,
                      int (*cb)(const char *dados, size_t n, void *u), void *u,
                      long long maxBytes, int *status, long long *bytes);


#ifdef __EMSCRIPTEN__
// POST with a text/plain body and a BINARY response (size in *n; 4xx/5xx become
// NULL, as in rede_baixar_bin). It only exists on Tizen, for the Xtream proxy
// (#112): the icon's url goes in the BODY, which the worker's platform does not
// register, and an image with zeros in the middle comes back - rede_postar_st does not give
// the size. See tex_cache.c and servidor/recomendacoes/src/xtream.js.
char *rede_postar_bin(const char *url, int segundos, const char *corpo, long *n);
#endif

// With headers. `cabecalhos` is a NULL-terminated vector of ready lines
// ("Authorization: Bearer x"). It exists because of Trakt, which requires a token and
// an app key in headers - there is no way to pass them through the URL.
char *rede_baixar_com(const char *url, int segundos, const char *const *cabecalhos);

// Downloads ONLY A PIECE, by Range header. Returns the size in *tam.
//
// It exists to read the header of an MKV without pulling the whole file: the LG
// pipeline returns "language":"(null)" on EVERY subtitle track (measured
// on a file with 43 subtitles - the audio comes with a language, the subtitle does not),
// and the only way to know the language is to read the container itself, which is what the
// browser does on its own in the web app.
//
// A server that ignores the Range returns the whole file; so whoever calls
// must be ready to receive MORE than it asked for, and stop reading when
// it has found what it wanted.
char *rede_baixar_trecho(const char *url, int segundos, long ini, long fim,
                         long *tam);

// The same, saying WHY it failed (#92). `*status` receives the HTTP code of the
// final response, after the redirects (0 = no response), and
// `*erro` the libcurl code (28 = timeout, 7 = connection refused; 0 on Tizen,
// which has no libcurl). The body only comes back on 2xx; a 403/429/416 is NULL as
// before, but the caller can tell "the CDN refused this connection" from "the network
// dropped" - mkvass treats one as a brake and the other as a passing failure.
// `final` (optional, `tamFinal` bytes) receives the address after the
// redirects - the same that rede_url_final would give, with no extra request.
// Any pointer may be NULL.
//
// CUT BODY (#92): a 206 that closes before the end (curl 18) is no longer a
// failure - what arrived is kept and the rest is requested from the next byte, until
// complete or a piece brings nothing (then NULL, with the code). The host that cuts gets a
// request ceiling remembered for the whole session (rede_corte_host), and the following
// pieces already come out in pieces of that size. `segundos` is the timeout of the WHOLE
// piece, not of each chunk. rede_baixar_trecho goes through the same loop.
// `ini`/`fim` are 64-bit: Range beyond 2 GiB on a 32-bit ARM (#269).
char *rede_baixar_trecho_st(const char *url, int segundos, long long ini, long long fim,
                            long *tam, int *status, int *erro,
                            char *final, unsigned tamFinal);

// Learned request ceiling for the host of `url` (scheme, host and port), in
// bytes; 0 = the host has never cut a Range in this session. A host that cuts is
// also the candidate for dropping one more connection: mkvass goes down to one.
long rede_corte_host(const char *url);

// 1 when the LAST rede_baixar_trecho_st OF THIS THREAD failed because a following
// piece (the rest, after a cut or a piece of the ceiling) came back with
// zero bytes and without exceeding the timeout: the server refused to continue (#92, v1.4.7:
// Real-Debrid, with the video playing). Read it right after the call, on the same thread.
int rede_resto_recusado(void);
// Casa (2026-12-15): 1 once any TMDB API request of this run was answered 401 (key missing or refused).
// Drives the one "TMDB key" notice (app.c), which no longer guesses from a timer.
int rede_tmdb_recusou(void);

// SIDE READ TO THE VIDEO (#385). The thread that calls rede_lateral(1) is a read
// ALONGSIDE the player on the same file (mkvass prefetch and harvest, the MKV probe,
// chapters): never the video itself or its proxy. On those threads a Range whose
// CONNECTION fails (curl 6, 7 or 35: the CDN node refused, disappeared or dropped the
// handshake) does not retry "on a new connection", and the host goes into a PAUSE (10 s,
// doubling up to 60 s, like #308): until it expires,
// every side Range to it comes back right away with the same code, without opening a
// connection. The first side Range that succeeds releases the pause. It applies to the
// whole thread: call it at the start of a thread of its own.
void rede_lateral(int sim);

// Byte ceiling of the current transfer (0 = no ceiling). It is internal to the module;
// it is exposed only because rede_baixar_trecho uses it. Do not touch it from outside.
//
// NV_TPK40 (libnuvio of the Tizen 4/5 package, tools/tpk.sh): WITHOUT _Thread_local.
// On those TVs the .so may be loaded by the host's own ELF loader (Program40.cs), which does not set up
// compiler TLS - the first access to a _Thread_local variable would be the end of the process. The per-thread state lives
// in a struct per pthread_key (rede.c); the name stays an lvalue through a macro.
#if defined(NV_TPK40) || defined(NV_UM_FIO)
long *rede_teto_ptr(void);
#define rede_teto (*rede_teto_ptr())
#elif defined(__GNUC__)
extern _Thread_local long rede_teto;
#else
extern long rede_teto;
#endif

// Follows the redirects with a GET Range of 64 bytes and returns the FINAL
// address only on HTTP2xx, without truncating the destination. Native discards the body and
// aborts once it passes 64 bytes; WGT fetch aborts after response headers,
// without reading or copying the media body.
// It serves to know whether a debrid link leads to the file or to a warning video
// ("downloading.mp4", "slate.mp4") - which PLAYS NORMALLY and therefore gives no
// error at all. 1 if it managed to resolve.
int rede_url_final(const char *url, int segundos, char *dst, unsigned tam);
// Same, with the headers required by the addon and the final HTTP status (0 when
// there was no response). A transport failure, a non-2xx HTTP or a small destination
// leave dst empty. Whoever calls on WGT must tell apart a refusal by a header controlled
// by the browser from a dead source: AVPlay may send that header.
int rede_url_final_cab(const char *url, int segundos, const char *const *cabecalhos,
                       char *dst, unsigned tam, int *status);
// THE SAME REQUEST, also returning what the final response says it is: `mime`
// (Content-Type without parameters, lowercase; empty when the response did not say)
// and `corpo` (body bytes when the response was a complete 200 of up to 64 B,
// or -1 when it cannot be known: 206, body cut). Any output pointer
// may be NULL. No extra request: it is data from the same probe. It serves
// naovideo.h (warning link that answers HTML/JSON instead of video).
int rede_url_final_tipo(const char *url, int segundos, const char *const *cabecalhos,
                        char *dst, unsigned tam, int *status,
                        char *mime, unsigned mimeTam, long *corpo);

#ifdef NV_VIDAA
// VARIANT FOR VIDAA. rede_url_final only returns 0/1, and on VIDAA a 0 can
// mean two very different things: "resolved, and the destination answered
// with an error" (really dead source) or "the request never went out" (mixed-content or
// CORS block on the https page - see the comment on vidaaNuncaProxiar/vidaaPareceVideo in rede.c:
// video URLs never go through
// /v1/proxy, so that block is ROUTINE there, not proof of anything).
// Returns 1 = resolved, 0 = resolved and the destination failed, -1 = unknown -
// whoever calls decides what to do with "unknown" (streams.c treats it as
// "presume alive", the same policy that playlistVazia already uses for "did not
// download").
int rede_url_final_vidaa(const char *url, int segundos, char *dst, unsigned tam);
#endif

// JSON POST. It exists for Trakt, which only accepts writes by POST.
char *rede_postar(const char *url, int segundos, const char *const *cabecalhos,
                  const char *corpo);

// Same, but returns the HTTP CODE in *status (0 when the request never went out).
// It exists because of Supabase: there a 401 is not a failure, and the instruction to
// renew the token is to retry. Without the code in hand, "session expired" and
// "server down" arrive identical - as NULL - and the app either loses the
// session for nothing or loops retrying against an error that does not go away.
// The error body also comes back: PostgREST explains in the body which function or
// table does not exist, and that string is what tells "old server" from
// "wrong parameter".
// DELETE with a response body (usually empty: 204). Returns NULL only on a TRANSPORT
// failure; a 4xx comes back with the body and the status in `*status`, as in
// rede_postar_st. It exists because Trakt removes an item from the resume bar by
// DELETE /sync/playback/:id and answers 404 to the same path in POST.
char *rede_apagar(const char *url, int segundos, const char *const *cabecalhos,
                  int *status);
char *rede_postar_st(const char *url, int segundos, const char *const *cabecalhos,
                     const char *corpo, int *status);
// POST with the response Retry-After (same parsing as rede_baixar_st_retry).
char *rede_postar_st_retry(const char *url, int segundos, const char *const *cabecalhos,
                           const char *corpo, int *status, int *retryAfter);
// PUT of JSON, same contract as rede_postar_st (NULL only on transport failure;
// 4xx comes back with the body). It exists for TorBox, which edits an item only by PUT.
char *rede_colocar_st(const char *url, int segundos, const char *const *cabecalhos,
                      const char *corpo, int *status);
#ifdef __EMSCRIPTEN__
// Authenticated JSON PATCH through the legacy WGT HTTP bridge.
char *rede_patch_st(const char *url, int segundos, const char *const *cabecalhos,
                    const char *corpo, int *status);
#endif
// POST that retries (waits 1 s, 2 s, ...) only when there was no response (status 0).
char *rede_postar_repetindo(const char *url, int segundos, const char *const *cabecalhos,
                            const char *corpo, int *status, int tentativas);

// GET with headers AND the HTTP code. For the same reason as the POST above:
// the Supabase table read must tell "table does not exist" (404 with
// PGRST205 in the body) from "no network", because the first means falling back to the
// next table and the second means not touching anything.
//
// ATTENTION: unlike rede_baixar_com, this does NOT turn 4xx into NULL.
// The error body is exactly what the caller wants to read.
char *rede_baixar_st(const char *url, int segundos, const char *const *cabecalhos,
                     int *status);
// The same, plus the Retry-After in seconds (delta or HTTP-date; 0 = absent,
// invalid, expired or hidden by CORS on WGT). For the 429s of the providers.
char *rede_baixar_st_retry(const char *url, int segundos, const char *const *cabecalhos,
                           int *status, int *retryAfter);

// GET with measurement per request. It does not share the ceiling, state or accumulators
// with other requests; the diagnostic probe may call this in series or on
// different threads without mixing the numbers.
char *rede_baixar_medido(const char *url, int segundos,
                         const char *const *cabecalhos, RedeMedida *medida);
char *rede_baixar_medido_controle(const char *url, int segundos,
                                  const char *const *cabecalhos,
                                  const RedeControle *controle,
                                  RedeMedida *medida);
char *rede_baixar_bin_medido_controle(const char *url, int segundos,
                                      const char *const *cabecalhos,
                                      const RedeControle *controle,
                                      long *tam, RedeMedida *medida);

// The same, and ALSO COPIES THE RESPONSE'S ETag into `etag` (empty when the
// server sent none).
//
// WHY IT IS ONE FUNCTION MORE. No other path in this app needed to read a RESPONSE
// header - status was enough. The recommendations service polls once a minute with the
// app open, and without an ETag each poll would bring the whole
// list back to find out that nothing changed. With it the common case is a
// 304 with no body: the `etag` returned here is what goes back in the `If-None-Match` of the
// next request, and the content of the value is OPAQUE to the client - it only
// returns what it received.
//
// On a 304 the body is NULL and `*status` is 304; telling that apart from a transport
// failure (`*status` == 0) is up to whoever calls.
char *rede_baixar_etag(const char *url, int segundos,
                       const char *const *cabecalhos, int *status,
                       char *etag, unsigned tamEtag);

// STREAM THROUGHPUT: downloads `url` from byte `inicio` for up to
// `segundos` (counted from the FIRST BYTE of the body, not from the connection) or
// `maxBytes`, and THROWS THE BYTES AWAY - nothing is accumulated in memory, which is what
// the TV does not have. It exists for the diagnostic speed test (vazao.h).
//
// `kbpsPorSegundo` receives one sample per WHOLE SECOND of body (up to
// `nMax`); a second in which nothing arrived is worth 0, and that is exactly the bad stretch
// the "best" calculation needs to see. A measure shorter than 1 s (the file ended) becomes a single
// sample. Returns how many samples it wrote.
//
// `cabecalhos` as in rede_baixar_com (the addon's proxyHeaders); `final`
// (optional) receives the address after the redirects. `cancelado` is
// read during reception.
//
// Tizen uses growing Range chunks, discarded in JavaScript and timed.
// Each chunk contributes samples for its elapsed seconds. Fetch stops at
// the chunk limit/deadline even if Range is ignored; bytes/kbps count only
// consumed bytes, not the complete file. A CDN without CORS for the
// app's origin (debrid) appears as status 0 and error -1: the caller says
// "could not measure from the browser", without making up a number.
typedef struct {
  int status;               // HTTP da resposta final; 0 = nenhuma resposta
  int erro;                 // libcurl (0 = ok); -1 no Tizen: o navegador recusou
  long long bytes;          // recebidos (e descartados)
  unsigned long ms;         // from the first byte to the end of the measure
  unsigned long esperaMs;   // from the request to the first byte
  int cancelado;
} RedeVazao;
int rede_medir_vazao(const char *url, const char *const *cabecalhos, int segundos,
                     long inicio, long long maxBytes, volatile int *cancelado,
                     int *kbpsPorSegundo, int nMax, RedeVazao *res,
                     char *final, unsigned tamFinal);
// Timeout, in ms, for the FIRST byte of the body (DNS, TLS, redirects and the
// wait for the server) in the next measures; past it the measure gives up. 0
// goes back to the default (8 s). The full cycle downloads several sources in a queue and one
// stalled source must not hold up the whole queue. Only libcurl honours it (Tizen's
// synchronous XHR has no timeout).
void rede_vazao_espera(unsigned long ms);

// Registers who LISTENS to the 401s. Without this an expired session token was just
// a line in the log - Trakt kept "connected" on screen while every response
// came back 401. The callback receives the URL and decides whether the refusal is its own.
void rede_avisar_401(void (*f)(const char *url));

// Registers who LISTENS to the end of each request, for network health (redesaude.h:
// "no internet" / "internet back" in the island, 02/10). The callback receives the
// CURLcode (0 = ok; on Tizen-wasm 0 = answered, 6 = no response) and the URL, and
// runs on the request's thread. primeiraMs keeps the first failure before the retry
// (0 = only the final result). It is a pointer and not a direct call so that the tests that compile rede.c
// alone do not need the module.
void rede_avisar_saude(void (*f)(int codigo, const char *url, unsigned primeiraMs));
// Each request that finished, with the host, the CURLcode (0 = transport ok), the
// HTTP and how many ms it took (0 = not measured, on wasm). It is where the Network tab of the
// log panel gets requests, failures and typical time per host
// (redesaude.h: rede_hosts_*). A single listener; called from any thread.
void rede_avisar_host(void (*f)(const char *url, int codigo, int http, unsigned ms));

// Loads libcurl NOW, on the thread that calls. It exists so that startup does this
// on the main thread, before any network thread is born: `curl_global_init`
// is not thread-safe, and the internal lock is the second line of defence, not the
// first. Calling it more than once costs nothing.
void rede_preparar(void);

// URL SAFE FOR THE LOG: only the scheme and the host, with the path cut.
//
// WHY THIS EXISTS, and it is not paranoia. The debrid key travels in the PATH of the
// addon URLs ("https://host/manifest/<id>/<jwt>", "https://host/d/<key>/
// file.mkv"), and the app PRINTS these URLs at several points - here itself, and in
// debrid.c. The destination of this text is no longer just a development file:
//   - on webOS it goes to /tmp/nuvio.log, which any process can read;
//   - on Tizen it goes to the browser console and, with NUVIO_LOG_URL on, leaves
//     the device over the network;
//   - and now it appears ON THE TV SCREEN through the red button panel.
// The panel cuts the URL in the display, but cutting only in the display protects the room
// and not the file. Cutting at the SOURCE protects both, and the host - which is what matters
// for diagnosing which addon answered - stays in the log.
//
// Writes into `dst` and returns `dst`, so it can go straight into a printf. Text without
// "://" is copied as it is (it is not a URL, there is no path to hide).
// The transport failure code of the LAST request on this thread ("curl 35"), or
// "" when it passed. No URL, body or secret; it serves the screen and the log (#223).
const char *rede_ultimo_erro(void);
void rede_limpar_erro(void);

// WARMING CONNECTIONS (2.0.2). Opens DNS + TCP + TLS of each origin ("https://host")
// with a HEAD on "/" (without following redirects, no body, never a stream path)
// and keeps the handle for the next thread that asks for one of these hosts. ms[i] receives the time of each origin (0 = failed). Returns how many
// opened. Call it from a throwaway thread; in the .wgt it does nothing (returns 0).
int rede_aquecer_lote(const char *const *origens, int n, unsigned *ms);
int rede_aquecer_job(const char *const *origens, int n, unsigned *ms, RedeJob *job);
const char *rede_url_publica(const char *url, char *dst, unsigned tam);

// IMAGE/META URL FOR THE LOG, more useful than rede_url_publica but equally
// safe: it keeps the scheme, the host and the path segments that cannot be a credential
// (e.g. /t/p/w500/abc.jpg from TMDB), and replaces with <redigido> every
// suspicious segment (>= 24 chars, uuid, JWT, serialized config) and the query.
// Hosts that carry the person's config/key IN THE PATH (btttr.cc of
// BetterPosters/PostersPlus, AioMetadata, *.elfhosted, RPDB, top-posters)
// keep only the host and, at the end, the title's id. Rule in redeurl.c; test in
// tests/redeurl_log.sh.
const char *rede_url_log(const char *url, char *dst, unsigned tam);
// O criterio de "segmento suspeito" acima, exposto para o teste.
int rede_segmento_suspeito(const char *s, unsigned n);

// RAW TLS CONNECTION, without HTTP. It exists for the Discord websocket (discordws.c):
// the TVs' libcurl (7.53.1) does not speak websocket, but it opens the TLS and hands over the
// channel with CONNECT_ONLY. `url` is "https://host:port/" - only host and port
// count. Blocks until it connects or exceeds `segundos`. NULL = no connection.
// In the browser (Emscripten) it is always NULL.
// Startup only: optional trusted CA bundle for Discord OAuth and Gateway.
// Empty uses libcurl system trust; never disables certificate verification.
void rede_discord_ca(const char *pemPath);
// OAuth POST: verified TLS, dedicated handle, no native redirects.
char *rede_postar_seguro_st(const char *url, int segundos, const char *const *cab,
                            const char *corpo, int *status);
typedef struct RedeTls RedeTls;
RedeTls *rede_tls_abrir(const char *url, int segundos);
// Sends everything or fails: 0 ok, -1 error.
int rede_tls_enviar(RedeTls *t, const void *buf, size_t n);
// One nonblocking send. 0 = success/would-block; *foi is the consumed prefix.
int rede_tls_tentar_enviar(RedeTls *t, const void *buf, size_t n, size_t *foi);
// Up to `n` bytes, waiting at most `esperaMs` (0 = does not wait).
// >0 bytes read, 0 nothing arrived, -1 connection dropped or closed.
int rede_tls_receber(RedeTls *t, void *buf, size_t n, int esperaMs);
void rede_tls_fechar(RedeTls *t);

#endif
