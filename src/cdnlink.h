// CDN LINK FOR THE TV PLAYER (.tpk, PR #567, 16/10/2026).
//
// The Samsung player (Tizen.Multimedia) gives up opening after ~3 s when the
// FIRST request is slow: ConnectionFailed (0xfe6c0026) with buffering -1%.
// MediaFusion takes 2-4 s to answer the first request (it resolves the link on
// TorBox and redirects to the CDN). Measured on the S95C: the SAME file (Kaguya
// BD T5, 31 222 190 877 bytes, same nexus-040.neur.tb-cdn.st) opens in 2 s
// through AIOStreams and always fails at 3.1 s through MediaFusion. BD T3 only
// has MediaFusion links, which is why it never played.
//
// The fix: the app follows the redirect ITSELF (the same 64-byte Range GET as
// the verification) and hands the player the final address on the CDN. The
// player talks directly to the CDN; no byte changes, nothing is converted.
//
// THE ORIGINAL LINK REMAINS THE IDENTITY in everything else: DTS converter,
// "Reusar o ultimo link", dead-link memory, subtitles, header reading. Only the
// player gets the CDN one.
//
// VALIDITY: the TorBox CDN link lasts ~3 h. An already open connection keeps
// going, but every NEW player connection (seek, rebuffer, network drop) would use
// the old link. So video_tpk.c asks for a new link (opening the addon link again,
// which asks TorBox for a new one with the person's key):
//   - on every open (and on reconnection);
//   - on a seek or when resuming from pause with a link older than
//     cdnlink_validade_ms() (2 h 30);
//   - on an error after the source has played (reconnection with a new link).
//
// Logs: hosts only, never the link (the CDN one carries a token).
#ifndef NUVIO_CDNLINK_H
#define NUVIO_CDNLINK_H
#include <stdint.h>

// Resolution deadline at open. The app already shows "Abrindo fonte"; the open
// deadline in app.c is 15 s without signal. 10 s and not 6: MediaFusion already
// took more than 6 s on the S95C (16/10), and falling back to the addon link in
// that case does not help, since the player gives up on it in ~3 s for the same
// reason.
#define CDNLINK_PRAZO_S 10
// What the verification resolved this long ago is served without a new request.
#define CDNLINK_REUSO_MS 60000u
// Validity used in the decisions (TorBox lasts ~3 h).
#define CDNLINK_VALIDADE_MS (150u * 60u * 1000u)

// 1 if `orig` can go through the CDN: http(s), not 127.0.0.1/localhost (local
// proxy and converter), and not a playlist (.m3u8/.mpd: channels and HLS stay
// as they are).
int cdnlink_origem_ok(const char *orig);

// 1 if `final` is a useful destination for the player in place of `orig`: http(s),
// different from the original and with a different host (with no redirect there
// is nothing to gain).
int cdnlink_aceita(const char *orig, const char *final);

// Stores orig -> final (the verification in streams.c calls it through the
// stream_cdn_lembrar pointer, wired up in tpk.c). Headers and captured profile session
// own each entry; stale workers cannot publish. Invalid redirects are ignored.
void cdnlink_lembrar(const char *orig, const char *final, const char *cabecalhos, uint64_t sessao);

// 1 and `dst` = final stored for `orig` at most `maxMs` ago; `*idadeMs`
// (optional) receives the age.
int cdnlink_recente(const char *orig, const char *cabecalhos, unsigned maxMs, char *dst, unsigned tam, unsigned *idadeMs);

// Resolves now (blocks up to `segundos`): follows the redirects of `orig` with the
// addon's headers ("Name: value" lines separated by \n). 1 and `dst` = final address
// accepted; stores it in the cache and logs the line [fonte-cdn] with the hosts and
// the time. `*ms` (optional) = how long it took.
int cdnlink_resolver(const char *orig, const char *cabecalhos, int segundos,
                     char *dst, unsigned tam, unsigned *ms);

// Validade em ms.
unsigned cdnlink_validade_ms(void);

// Host of `url` (no scheme, port or path) in `b`. For logs.
const char *cdnlink_host(const char *url, char *b, unsigned n);

// The .tpk player uses cdnlink through these hooks, wired up in tpk.c
// (video_tpk_cdn_ganchos): without them (video_tpk.c tests, other targets) the
// player opens the addon link, as always.
typedef struct {
  int (*origem_ok)(const char *orig);
  int (*recente)(const char *orig, const char *cabecalhos, unsigned maxMs, char *dst, unsigned tam, unsigned *idadeMs);
  int (*resolver)(const char *orig, const char *cabecalhos, int segundos,
                  char *dst, unsigned tam, unsigned *ms);
  unsigned (*validade_ms)(void);
} CdnlinkGanchos;
void video_tpk_cdn_ganchos(const CdnlinkGanchos *g);   // em video_tpk.c

// Para teste: esquece o cache e define o relogio (0 = o de verdade).
void cdnlink_zerar(void);
void cdnlink_relogio_teste(unsigned (*fn)(void));

#endif
