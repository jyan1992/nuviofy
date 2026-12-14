// Image subtitles (PGS) already decoded, indexed by time. The writer is the mkvass thread,
// which collects ahead of the playhead and out of order; the reader is the drawing thread.
// Each frame is immutable and counted by reference: the drawing holds the frame on screen
// without blocking the collection.
#ifndef NV_IMGSUB_H
#define NV_IMGSUB_H
#include "pgs.h"

typedef struct ImgsubQuadro {
  double ini, fim;           // fim < 0: duracao desconhecida
  int tela_w, tela_h, n;     // n == 0: marca "limpar a tela"
  PgsObjeto obj[PGS_MAX_OBJ];
  int refs;
  unsigned id;               // unique per frame: key of the drawing's texture cache
} ImgsubQuadro;

// Stores the decoded frame (it takes the bitmaps: q->obj[i].rgba becomes NULL).
void imgsub_por(unsigned dono, double ini, double fim, PgsQuadro *q);
void imgsub_limpar(void);
// Generation of the subtitle (legenda_geracao) the frames belong to: the drawing only
// shows if the subtitle is still of that generation. imgsub_limpar resets it.
unsigned imgsub_dono_atual(void);
// The frame that should be on screen at `t`, or NULL. Whoever receives it returns it with soltar.
ImgsubQuadro *imgsub_pegar(double t);
void imgsub_soltar(ImgsubQuadro *);
// Casa (14/12/2026): the LIVE picture, for players that demux the subtitle themselves and
// hand over the picture due right now (Media3 on Android: PGS, VobSub, DVB). It has no
// time: it stays until the next one or until cleared. Takes the bitmaps like imgsub_por.
void imgsub_vivo_por(PgsQuadro *q);
void imgsub_vivo_limpar(void);
ImgsubQuadro *imgsub_vivo_pegar(void);
// Where the subtitle plane goes over the video rectangle (in place). Discs author the
// plane at 16:9 while the film is usually cropped, so the plane keeps its own shape.
void imgsub_vivo_area(int planoW, int planoH, float telaW, float telaH,
                      float *x, float *y, float *w, float *h);
// How long a frame of unknown duration stays on screen without another to replace it.
#define IMGSUB_DUR_PADRAO 5.0
// Draws the frame for `t` in the video rectangle (x,y,w,h); 1 if it drew. Only shows
// while the subtitle still belongs to the imgsub's owner. Outside imgsub.c: needs GL.
int imgsub_desenhar(double t, float x, float y, float w, float h, float alpha);
// Releases the texture cache on the drawing thread, with the current GL context.
void imgsub_gl_limpar(void);
#endif
