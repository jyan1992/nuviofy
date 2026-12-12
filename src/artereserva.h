// ART RESERVE WHEN METAHUB DOES NOT ANSWER.
//
// WHY IT EXISTS: the art of Cinemeta, of Trakt's watchlist and of the account's library all comes from
// images.metahub.space, deterministic by the IMDb id. When that service goes down or answers 404 (measured on 17-19/09/2026: 20 s
// timeouts and "Artwork unavailable" across whole rows, reports #67 and #55), the row stays grey with TMDB standing next to it,
// and TMDB has the SAME image, under the SAME id, at /find?external_source=imdb_id.
//
// WHAT IT DOES: given the URL of the metahub that failed, it returns the equivalent URL on TMDB (poster w342, background w1280).
// It has no reserve for logos: /find does not bring a logo, and the /images endpoint is one more trip per item, which is not worth
// it here.
//
// WHO CALLS IT: tex_cache, on the decode thread, ONLY AFTER the original download fails. The reserve never replaces metahub when it
// answers, so the disk cache keeps storing the art under the original URL, and nothing else in the app needs to know the image came
// from somewhere else.
#ifndef NV_ARTERESERVA_H
#define NV_ARTERESERVA_H
#include <stddef.h>

// 1 and `saida` filled when `url` is from metahub, there is a TMDB key and /find found the title with the requested image. 0 in any
// other case (URL from another host, TMDB off, unknown title, logo).
int arte_reserva_url(const char *url, char *saida, size_t tam);

// CINEMETA EPISODES FOR THE FALLBACK STILL (One Piece, 23/09/2026): the body of /meta/series/<tt>.json. Stores (season, episode,
// `released`) of each video with season > 0, so the reserve can match the episode with TMDB's by air date and by absolute number when
// the season split is not the same: see reservaStill in artereserva.c. Returns how many it stored. A copy; `corpo` may be freed afterwards.
int arte_reserva_episodios(const char *imdb, const char *corpo);

// ART FROM ANOTHER HOST (#67, 20/09/2026): Owlphibia's library came with posters from bingecat.com, which answers 404, and that URL does
// not carry the IMDb id, so the reserve above had no way to search. The catalog records here, when publishing, (poster/background URL ->
// imdb) for every host that is neither metahub nor TMDB; the reserve consults this table when the URL is not from metahub. `poster` 1 =
// poster, 0 = background. Returns 1 when it recorded or updated the entry; returns 0 for an invalid entry or when the table/arena's
// bounded limit is exhausted. The limit holds for the process session: there is no table reset, so distinct accumulated URLs can exhaust it.
int arte_reserva_registrar(const char *url, const char *imdb, int poster);

// BACKGROUND FROM A SOURCE THE ITEM DID NOT BRING ("Background do hero" setting).
//
// WHY IT EXISTS: Cinemeta's catalog sends `background` = images.metahub.space/background/medium/<tt>/img (checked with curl on 22/09 on
// the top movies) and nothing from TMDB or Trakt. Without the URL from those two sources on the item, choosing "TMDB" or "Trakt" in
// Ajustes fell back to the automatic art (the SAME image), and the setting looked broken.
//
// HOW: artehero.c returns a deterministic VIRTUAL url by the IMDb id,
//   https://nuvio.invalid/arte/<tmdb|trakt>/<tamanho>/<ttNNN>
// and tex_cache, on the network thread, asks here for the real URL (TMDB /find or Trakt /search/imdb) before downloading. The file stays
// in the disk cache under the virtual URL: the lookup happens once per title and source, not per frame. `.invalid` (RFC 2606) guarantees
// that a path which does not come through here dies in DNS instead of asking a real host for something.
//
// `tamanho` (size): TMDB w780|w1280|original, Trakt medium|full. On Tizen the resolver downgrades `original` to w1280 and `full` to medium
// whatever the request: see fundoOriginal() in artehero.c (OOM of log 1450).
//
// THE SOURCES AND WHAT COMES AFTER THE ID (23/09/2026):
//   tmdb/<tam>/<tt>[/m278|/t1399]    default backdrop; with the TMDB id (Cinemeta's `moviedb_id`) it skips /find
//   tmdbalt/<tam>/<tt>[/m278]        ANOTHER backdrop, with no text, which is not the default (af_tmdb_fundos): "destaque com
//                                    outra arte" with TMDB
//   trakt/<medium|full>/<tt>
//   apple/<1920|1280>/v2/<tt>/<m|s>/<ano>/<titulo>  key art from Apple TV
//   fanart/full/<tt>/<m|s>/<id tmdb>                only with the personal key
//   anime/large/<tt|kitsu:N|mal:N|anilist:N>/<m|s>/<ano>/<titulo>
// The title is encoded by af_codificar (artefontes.h).
#define ARTE_VIRTUAL_PREFIXO "https://nuvio.invalid/arte/"

// 0 = `url` is not virtual (download it as it is); 1 = `saida` has the real url; -1 = virtual with no answer (no key, unknown title, no
// background): treat it as a failed download, so that whoever draws falls to the next source.
//
// With MEMORY in RAM (fixed table, LRU, thread-safe): the same source and title do not go back to the network in the session; "the API
// answered with no background" is valid for 5 min.
int arte_fonte_resolver(const char *url, char *saida, size_t tam);

// The real url of a virtual ALREADY RESOLVED in this session, without network. 1 = `saida` filled; 0 = not virtual, or not yet known.
int arte_fonte_resolvida(const char *url, char *saida, size_t tam);

// Apple TV searches by title+year (trailerapple.c) and returns the TEMPLATE of the mzstatic url ("...{w}x{h}.{f}"). 1 found, 0 Apple does
// not have it, -1 no answer. Registered by main; without a registration, the Apple source does not exist.
void arte_fonte_definir_apple(int (*buscar)(const char *imdb, const char *titulo,
                                            int ano, int serie, char *modelo, size_t n));

// The PERSONAL key of fanart.tv (Settings). "" = no key: the source does not exist. Copied; never goes to the log.
void arte_fonte_chave_fanart(const char *chave);

// SAME IMAGE? `tex_cache` records the signature (FNV-1a 64 + size) of every image body it downloads; arte_mesma_imagem answers 1 when the
// two URLs (virtuals resolved to the real one) are the same URL or have the same bytes. 0 = different OR not known yet. It does not see
// the same photo re-encoded.
#include <stdint.h>
uint64_t arte_bytes_hash(const void *b, long n);
void arte_bytes_registrar(const char *url, const void *b, long n);
int  arte_mesma_imagem(const char *a, const char *b);

// Test only: empties the resolver's memory, or swaps the clock (monotonic ms; NULL goes back to the system's).
void arte_fonte_cache_limpar(void);
void arte_fonte_cache_relogio(unsigned long long (*ms)(void));

#endif
