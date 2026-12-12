// READING THE HERO ART SOURCE RESPONSES (23/09/2026).
//
// No network, no SDL and no state: it receives the body the API returned and chooses the url. It lives here,
// and not in artereserva.c, so the tests can read fixtures (tests/artefontes.sh) without faking any network.
// Whoever asks the network is artereserva.c (arte_fonte_resolver).
//
// WHAT EACH SOURCE DELIVERS (measured with curl on 23/09):
//   TMDB /images   dozens of backdrops per title (The Shawshank Redemption: 68), with iso_639_1 null = no
//                  text. The default `backdrop_path` is only one of them.
//   Apple TV       the UTS search (the same as the trailer, trailerapple.c) brings
//                  images.shelfImageBackground: key art 3840x2160 WITHOUT a written title, served by mzstatic
//                  at any size ({w}x{h}.{f}). 1920x1080.jpg = ~300 KB.
//   fanart.tv      moviebackground/showbackground 1920x1080, only with a key.
//   Kitsu          coverImage is a WIDE STRIP (large = 3360x800), not 16:9.
//   AniList        bannerImage is also a strip (1900x400).
#ifndef NV_ARTEFONTES_H
#define NV_ARTEFONTES_H
#include <stddef.h>

// Text for a virtual url segment: [A-Za-z0-9-_.~] pass, the rest becomes %XX (the slash included). `dst`
// always ends in 0; cuts at the limit.
void af_codificar(const char *s, char *dst, size_t n);
// The inverse, reading `s` up to the next '/' or the end. Returns the pointer to where it stopped (the '/' or the 0).
const char *af_decodificar(const char *s, char *dst, size_t n);

// TMDB. `corpo` is the answer of /{movie|tv}/{id}?append_to_response=images (it has `backdrop_path` at the root
// and images.backdrops) or of /{movie|tv}/{id}/images (the backdrops only). `padrao` receives the root
// backdrop_path (empty if none came). `outro` receives the BEST backdrop that is neither the default nor
// `evitar` (path "/x.jpg", can be NULL): without text first, then highest rating, then most votes. Returns 1
// if `outro` came out, 0 if only the default (or nothing).
int af_tmdb_fundos(const char *corpo, const char *evitar,
                   char *padrao, size_t np, char *outro, size_t no);

// The AUTOMATIC TMDB background in one language: `raiz` (the backdrop_path, or the one from /find) stays if it
// is in images.backdrops with iso_639_1 = `base` ("ar", the first two letters) or with no language; otherwise
// the `base` one with the highest rating, otherwise the no-language one. No language beyond those (a sign in
// Korean is never the automatic one). With no backdrop list in the body, `raiz` stays. 1 if `out` came out.
int af_tmdb_fundo_padrao(const char *corpo, const char *base, const char *raiz,
                         char *out, size_t n);
// The automatic logo: the first of `base`, otherwise English, otherwise no-language (SVG excluded). `iso`
// receives base/"en"/"und". 1 if found.
int af_tmdb_logo(const char *corpo, const char *base, char *fp, size_t n,
                 char *iso, size_t ni);

// fanart.tv v3 (/movies/{id} or /tv/{tvdb}). No-language background ("" or "00") before the one with a language;
// among equals, more likes. 1 if found.
int af_fanart_fundo(const char *corpo, int serie, char *url, size_t n);

// Kitsu (/anime?filter[text]=... in a list, or /anime/{id} as an object): the `large` coverImage of the first
// anime of the right type (film = subtype movie; series = any other), with year +-1 of `ano` (0 = do not check).
// 1 if found.
int af_kitsu_capa(const char *corpo, int ano, int serie, char *url, size_t n);

// AniList GraphQL: data.Media.bannerImage, checking startDate.year +-1 when `ano` > 0. 1 if found.
int af_anilist_banner(const char *corpo, int ano, char *url, size_t n);

// Apple (mzstatic): replaces the model's "{w}x{h}.{f}" with "<larg>x<alt>.jpg", 16:9. 1 if the model had the marker.
int af_apple_tamanho(const char *modelo, int larg, char *url, size_t n);

#endif
