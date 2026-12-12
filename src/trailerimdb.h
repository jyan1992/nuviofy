// TRAILER FROM IMDb, as a direct MP4 file.
//
// Why it exists (20/09/2026): on the LG the app is native and has nowhere to embed
// the YouTube player, and resolving YouTube from outside is not feasible for free: yt-dlp
// on a datacenter IP (Oracle) answers "Sign in to confirm you're
// not a bot", ALL the public Piped and Invidious instances tested were dead or behind the same block,
// and the public cobalt requires a key. IMDb, by contrast, serves each title's main trailer as MP4
// (720p/1080p) and HLS on a signed CloudFront URL, valid for ~7 days and
// that plays from any IP: verified from the Mac and from a VPS. The question goes to their
// public GraphQL API (api.graphql.imdb.com), which answers a GET with
// the query in the URL as long as it is sent with Accept: application/json and a Referer
// of imdb.com; without the Referer it is 403. It works from a datacenter too.
//
// SAMSUNG (#136): the browser does not let us set the Referer and the API does not send CORS
// to a wgt, so there the query goes to the recommendations service
// (NV_REC_URL/v1/trailer/imdb, servidor/recomendacoes/src/trailer.js), which asks
// with the Referer and returns the raw response. The MP4 does not need a Referer
// (206 without it, measured on 24/09/2026) and plays in the app's <video>.
//
// The URL is kept in memory per title and on disk (dados_dir()/trailer/<imdb>),
// with the signature's own Expires as its validity.
#ifndef NV_TRAILERIMDB_H
#define NV_TRAILERIMDB_H

// Requests (on its own thread) the trailer of `imdb`. Idempotent: does not repeat the request
// for a title that already has a valid response or that is in flight.
void        trailerimdb_pedir(const char *imdb);
// URL of the MP4 (the best up to 1080p) or NULL while there is none. `nome` receives the
// video title ("Trailer", "Official Trailer 2") when it is not NULL.
const char *trailerimdb_url(const char *imdb, const char **nome);
// 1 when the response has already come (with or without a trailer): whoever waits stops waiting.
int         trailerimdb_respondeu(const char *imdb);

#endif
