// Casa: YOUTUBE TRAILER INSIDE THE APP, like Nuvio ARC (InAppYouTubeExtractor).
//
// Why (01/12/2026): IMDb started answering 403 to every query and Apple has no trailer for
// many titles; on Android YouTube only existed as a button that opened nothing. Here the app
// asks the YouTube player (youtubei/v1/player) with the visionOS app's identity, the same as
// ARC and yt-dlp, after fetching the visitor_data from a video's page. The reply carries an
// HLS master (avc1 up to 1080p with audio in a separate group): reduced to ONE variant in
// <data>/trailer, like Apple's, and delivered as file://.
//
// The video key (11 characters) comes from the TMDB list (extras.c). YouTube URLs are valid
// for ~6 h ("expire/<epoch>/" in the URL itself).
#ifndef NV_TRAILERYTB_H
#define NV_TRAILERYTB_H

// Pede (em fio proprio) o trailer do video `yt`. Idempotente.
void        trailerytb_pedir(const char *yt);
// file:// of the reduced master, or NULL while there is none (or none was found).
const char *trailerytb_url(const char *yt);
// 1 when the reply has already come in (with or without a trailer).
int         trailerytb_respondeu(const char *yt);
// 1 when YouTube answered that the video no longer exists (not a network error).
int         trailerytb_removido(const char *yt);
// Casa (2026-12-12): zoom that removes exactly the black bars drawn inside the video, for the
// file:// given by trailerytb_url: 1 = no bars, 0 = not measured.
float       trailerytb_zoom(const char *fonte);
// Casa (2026-12-14): height of ONE black bar as a fraction of the frame (0 = none or not measured).
float       trailerytb_tarja(const char *fonte);

#endif
