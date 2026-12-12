// Blu-ray image subtitle (PGS, S_HDMV/PGS in Matroska) decoded in software: no backend of
// this app (the Samsung .tpk included) knows how to draw it, and ffmpeg is not in the .tpk.
// Pure C, no SDL, no network.
//
// Input: the payload of ONE Matroska block, which is the sequence of segments WITHOUT the
// "PG"+PTS/DTS header of the .sup (type 1 byte, size 2 bytes BE, data). One block = one
// display set (PCS, WDS, PDS, ODS..., END). The decoder keeps the palettes and objects of
// the epoch, so "normal" display sets that only swap the palette or reuse an object work in
// order. Out of order (mkvass's collection goes by Cues), whatever references a missing
// object is discarded, never confused with "clear the screen".
#ifndef NV_PGS_H
#define NV_PGS_H
#include <stddef.h>
#include <stdint.h>

#define PGS_MAX_OBJ 2

typedef struct {
  int x, y, w, h;      // position and size on screen (tela_w x tela_h)
  int forcado;         // "forced" flag of the object in the composition
  uint8_t *rgba;       // w*h*4, RGBA nao premultiplicado; dono: o quadro
} PgsObjeto;

typedef struct {
  int tela_w, tela_h;
  int n;               // 0 = composicao vazia: limpa a tela
  PgsObjeto obj[PGS_MAX_OBJ];
} PgsQuadro;

typedef struct Pgs Pgs;
Pgs *pgs_novo(void);
void pgs_liberar(Pgs *);
// 1 = valid `q` (n cannot be 0), free it with pgs_quadro_liberar. 0 = block with no usable
// composition (truncated, garbage, object that did not arrive).
int pgs_decodificar(Pgs *, const uint8_t *buf, size_t n, PgsQuadro *q);
void pgs_quadro_liberar(PgsQuadro *);
#endif
