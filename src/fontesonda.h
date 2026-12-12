#ifndef NUVIO_FONTESONDA_H
#define NUVIO_FONTESONDA_H
// PROBE AFTER THE PLAYER REFUSES (#364, 2.0.4). When the native player refuses a URL
// on opening (Samsung: "[host] erro ConnectionFailed" / 0xfe6c0026, 3.2 s after
// "abrir: url ao pipeline"), nothing in the log says whether the LINK was alive. The
// probe repeats the request through our client and writes ONE line.
//
// NEVER the whole URL: only the host (debrid links carry the key in the path and in
// the query).

// 1 when the player's error text is about connection/network opening (and it is worth
// probing). No error, or a decoding/format error: 0.
int fontesonda_erro_conexao(const char *erroTexto);

// WHY THE SOURCE DID NOT OPEN, only from the player's error text (never the URL).
// It says whose problem it is: FS_CAUSA_HTTP = the source's server refused the link
// (add-on/debrid; *http receives the status, 0 = unknown which), FS_CAUSA_REDE =
// connection/timeout up to the source, FS_CAUSA_FORMATO = format/decoder (may be the
// app or the TV), FS_CAUSA_NENHUMA = cannot be said.
// Codes read: uMS "<40000+status> server error" (40404 = HTTP 404) and Media3
// 2001/2002 network, 2004-2006 HTTP, 3xxx/4xxx format/decoder.
enum { FS_CAUSA_NENHUMA, FS_CAUSA_HTTP, FS_CAUSA_REDE, FS_CAUSA_FORMATO };
int fontesonda_causa(const char *erroTexto, int *http);
// One safe failure line: classified reason, HTTP status and host only.
void fontesonda_recusa(const char *url, const char *erroTexto, int sincrona);

// Builds "[fonte] sonda apos recusa: status=<n> redirecionamentos=<n>
// host_final=<host> tipo=<mime> tempo=<ms> <veredito>" (log text kept as is). `url`
// is the final URL (or the origin's when the probe got no answer); only the host goes in.
// redir < 0 = unknown (the request does not say how many hops it made). status 0 =
// no answer. Returns dst.
const char *fontesonda_linha(char *dst, unsigned tam, const char *url, int status,
                             int redir, const char *mime, unsigned ms);
#endif
