// VIDEO RECTANGLE SCALE: LAYOUT units -> surface pixels.
//
// The whole app draws at 1920x1080 (NV_TELA_W/NV_TELA_H) and the player asks for the
// video plane in those units. But with "4K (experimental)" on, or on a TV whose
// compositor already grants 3840x2160 (issue #176, LG G5, webOS 10.3.1; #145,
// "Disabling the experimental 4K interface fixes it"), the drawable is 3840x2160. A
// 1920x1080 rectangle sent raw to the video plane becomes a QUARTER of the screen: "the
// player would make the image 2 times smaller than the screen", half the width and half
// the height, with bars around it.
//
// What is MEASURED: on a 1920x1080 drawable (C9, webOS 4.10) the scale is 1 and the old
// path works, so nothing changes there. What is a HYPOTHESIS: that the destination of
// the video plane (ACB, exported window and uMS) is read in the app/panel surface space;
// and that is what the #176/#145 reports suggest for the exported window, and it was not
// measured on the other two paths. They only receive a scale when the drawable leaves
// 1920x1080, which is where there is no measurement at all.
//
// Pure functions with no SDL, so the test compiles on the Mac.
#ifndef NV_VIDEO_ESCALA_H
#define NV_VIDEO_ESCALA_H

typedef struct { int x, y, w, h; } NvRetInt;

// Scales a layout rectangle (lw x lh) to a surface (sw x sh). The EDGES are rounded
// and the width comes from the difference, so that two neighboring rectangles leave no
// gap and the full screen falls exactly on 0,0,sw,sh.
// Invalid surface (<=0) or equal to the layout returns the rectangle unchanged.
static inline NvRetInt nv_video_escalar(NvRetInt r, int lw, int lh, int sw, int sh) {
  NvRetInt o = r;
  int x1, y1;
  if (lw < 1 || lh < 1 || sw < 1 || sh < 1) return r;
  if (sw == lw && sh == lh) return r;
  o.x = (int)(((long)r.x * sw * 2 + lw) / (2L * lw));
  o.y = (int)(((long)r.y * sh * 2 + lh) / (2L * lh));
  x1  = (int)(((long)(r.x + r.w) * sw * 2 + lw) / (2L * lw));
  y1  = (int)(((long)(r.y + r.h) * sh * 2 + lh) / (2L * lh));
  o.w = x1 - o.x; o.h = y1 - o.y;
  if (o.w < 1) o.w = 1;
  if (o.h < 1) o.h = 1;
  return o;
}

#endif
