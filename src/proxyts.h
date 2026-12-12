// LIVE TV TS PROXY (#158). On LG the uMS HLS engine does not decode certain live
// channels (C4 from pasha, C9 of the owner with "TNT Sports 1 HD": the data
// arrives, VDEC is granted, the decoder is silent; a direct single segment gives
// "203 AV Type Not Founded"), while a CONTINUOUS .ts from the same provider plays in 3.4 s.
//
// The proxy is an HTTP server on 127.0.0.1 (a free port) inside the app. uMS asks
// for http://127.0.0.1:P/live.ts?s=N; the proxy looks at the source of truth:
//   - if it is already a continuous TS (starts with 0x47), it answers 302 to it:
//     the path that already played stays the same, without the app in the middle;
//   - if it is an HLS playlist (the .m3u8, or the .ts that the panel answers with
//     #EXTM3U), it reads the live playlist, downloads the segments in order
//     (refresh by the target duration, without repeats, near the tip), and delivers
//     to uMS ONE continuous MPEG-TS stream (video/mp2t, without Content-Length), with
//     PAT/PMT before the first packet of each segment.
// One session at a time: asking for a new URL ends the previous one and cancels its
// download (the Xtream account usually has 1 screen). Logs [proxy-ts] without the URL.
// Simultaneous GETs from uMS share one ingest, with a buffer of up to 16MiB; closing
// a probe does not interrupt another reader. With no readers, it ends after a 3 s
// margin for uMS to reopen (or when the current download finishes).
#ifndef NV_PROXYTS_H
#define NV_PROXYTS_H
#include <stddef.h>

// 1 on this platform (webOS, .tpk and Mac; not in the browser nor on Android).
int  proxyts_disponivel(void);
// Opens a session for `fonte` and writes into `saida` the local URL the player must
// play. 0 = the proxy did not start (use the source directly).
int  proxyts_url(const char *fonte, char *saida, size_t n);
// Encerra a sessao em curso (troca de canal, saida do player).
void proxyts_parar(void);
// THE SOURCE MARKED "nvproxy:<url>" (as resolverCanalXtream builds the list) becomes
// the local URL of a new session; any other source ends the current session and
// comes back as it came. Call it right before each video_tocar.
#define PROXYTS_PREFIXO "nvproxy:"
const char *proxyts_resolver(const char *url, char *buf, size_t n);
// 1 when `url` is a URL of this proxy.
int  proxyts_e_url(const char *url);
// HEADERS OF THE NEXT SESSION (#283): the "Name: value" lines the addon required
// (behaviorHints.proxyHeaders.request). The proxy sends them on every request to the
// source (probe, playlist and segments), which the uMS HLS engine does not do for
// the segment requests. Empty/NULL = none. Applies to the next proxyts_url; call it
// before each source, like video_definir_cabecalhos.
void proxyts_definir_cabecalhos(const char *cabs);
// 1 when the current session only redirected the player to the source (it was not
// an HLS playlist): playing the same source directly would repeat the attempt.
int  proxyts_redirecionou(void);
// 1 if `url` (without the prefix) is a candidate for the proxy on an addon channel:
// http(s) and not a progressive file (.mp4/.mkv). Pure, testable on any target.
int  proxyts_candidata(const char *url, int mp4);

#endif
