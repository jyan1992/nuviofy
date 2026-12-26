// Casa (17/12/2026): VIDEO RESOLUTION CLASS FROM THE REAL FRAME SIZE.
// A scope film in 1080p is 1920x800 and a scope 4K is 3840x1600: going by the height alone, the
// first one showed "800p"/"720p" and the second "1080p". The class looks at the height OR the
// width, so a cropped frame keeps the class of its master. Used only where the real width and
// height are known (the player after opening, Plex and Jellyfin metadata); sources known only by
// their file name keep the text rule of stream_parse.c.
// Rule learned from Debrid Stream (studied with the author's permission), code our own.
// Header-only and pure, so tests compile it without SDL (tests/resvideo.c).
#ifndef NV_RESVIDEO_H
#define NV_RESVIDEO_H

// Nominal height of the class: 2160, 1080, 720, or the height itself below 720p (0 = unknown).
static inline int resvideo_altura(int w, int h) {
  if (h <= 0 && w <= 0) return 0;
  if (h >= 1800 || w >= 3200) return 2160;
  if (h >= 1000 || w >= 1700) return 1080;
  if (h >= 700 || w >= 1200) return 720;
  return h > 0 ? h : 0;
}

// Label of the class, without translation: "4K", "1080p", "720p", "SD" ("" = unknown).
static inline const char *resvideo_rotulo(int w, int h) {
  int a = resvideo_altura(w, h);
  return a >= 2160 ? "4K" : a >= 1080 ? "1080p" : a >= 720 ? "720p" : a > 0 ? "SD" : "";
}

#endif
