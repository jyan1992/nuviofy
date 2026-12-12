// ART AT THE SIZE OF THE DRAWING (23/09/2026).
//
// WHY IT EXISTS: field log (LG 1.7 GB, 1.4.3) with
//   [tex] decode lento: 374 ms (...) para 3840x2160 (saiu 480x270)
//         https://image.tmdb.org/t/p/original/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg
// The account's COLLECTION cover (colecoes.c: coverImageUrl) pointed at TMDB's `original`:
// 695 KB and 8.3 MP for a 480 card. TMDB serves the SAME file in w780 at 71 KB (measured
// with curl on 23/09: w300 300x169, w780 780x439, w1280 1280x720, original 3840x2160; and
// for now playing, w300, w500, w780 and w1280 also respond). The scaled decode (jpegrapido.c)
// reduces in the DCT, but still reads the whole file: that is the "ler 374".
//
// WHAT IT DOES: given the URL and the decode ceiling of the request (Item.limite in
// tex_cache.c, the width in pixels the texture will have), it returns the smallest variant
// of the SAME file that still covers the ceiling. Only for hosts whose size ladder has been
// measured:
//   image.tmdb.org/t/p/<w300|w780|w1280|original|wNNN>/...
//   episodes.metahub.space/<tt>/<t>/<e>/<w780|w1280|original>.jpg
//   images.metahub.space/background/medium/... -> small (480x270) with a ceiling
//     <= 480; medium, big, large and original are the same 1920x1080 (artehero.c).
// An unknown host (the 3840 PNG covers on r2.dev, for example) stays intact: there is no
// smaller size to ask for.
//
// It never goes BELOW the ceiling (the card does not enlarge), and it only switches when the
// variant is at least 1.5x smaller than the current one: w342 -> w300 is a new cache with
// no gain.
//
// WHO CALLS IT: tex_cache.c, on the network thread, with the request's ceiling. The item's
// KEY is still the original URL; only the download (and the file in the disk cache) is of
// the variant. Promotion to hero asks again with a larger ceiling and falls on the larger
// variant, or on the original URL.
#ifndef NV_ARTETAMANHO_H
#define NV_ARTETAMANHO_H
#include <stddef.h>

// 1 and `saida` filled when there is a smaller variant that covers `limite`; 0 when the URL
// must be downloaded as it came (unknown host, size already exact, ceiling larger than the
// largest variant, `limite` <= 0, `saida` small).
int arte_tamanho_url(const char *url, int limite, char *saida, size_t tam);

// Tizen: does the card ask for the metahub small backdrop (480x270)? In the Padrao quality
// up to the 640 ceiling (#72); in the Alta quality only up to 480, which is what small really
// covers.
int arte_tamanho_fundo_pequeno(int limite, int qualidadeAlta);

// Image quality (0 Baixa, 1 Padrao, 2 Alta). In Alta, TMDB w342 goes up to w500/w780, and
// w780 to w1280 when the request's ceiling is larger than the stored one.
void arte_tamanho_qualidade(int nivel);

// TMDB poster width when there is no request ceiling (fallback): 342, or 780 in Alta.
int arte_tamanho_poster_w(void);

#endif
