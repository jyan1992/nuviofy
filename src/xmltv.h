// STREAMED XMLTV (TV guide, M4).
//
// The old parser (epg.c) opened the WHOLE XML in memory: a provider grid above 32 MB of
// network / 128 MB of XML was "larger than the ceiling, ignored", 42% of the attempts in the
// 2.0.x logs. Here the file comes in pieces of any size (gzip detected by the first two
// bytes and opened with zlib, also in pieces) and only ONE <channel> or <programme> element
// at a time sits in a buffer of XMLTV_ELEM bytes. An element larger than that (an enormous
// description) is skipped whole and counted. Peak memory: the buffer + the zlib window.
//
// Whoever calls decides what to keep (the channels in the list, the time window): the
// callbacks receive the fields already unescaped.
#ifndef NV_XMLTV_H
#define NV_XMLTV_H
#include <stddef.h>
#include <zlib.h>

#define XMLTV_ELEM (32 * 1024)
#define XMLTV_NOMES 4

typedef struct {
  // <channel id="..."><display-name>...</display-name>...</channel>
  void (*canal)(const char *id, const char *const *nomes, int nNomes, void *u);
  // <icon src="..."/> of the same <channel>, right after `canal`. Optional.
  void (*icone)(const char *id, const char *src, void *u);
  // <programme channel start stop><title>...</title></programme>
  void (*programa)(const char *canal, const char *ini, const char *fim,
                   const char *titulo, void *u);
  void *u;
  // estado
  int  gz, inicio, zOk, erroZ;
  z_stream z;
  char nome[16]; int nNome, lendoNome;   // tag name after '<'
  int  dentro;                           // 0 fora, 1 channel, 2 programme
  int  pulando;                          // elemento grande demais: descarta
  char *buf; size_t n;
  char cauda[16];                        // ultimos bytes do elemento
  long long bytesXml, bytesBrutos;
  int  nCanais, nProgramas, nPulados;
} Xmltv;

int  xmltv_iniciar(Xmltv *x);            // 0 = sem memoria
// Bytes crus (XML ou gzip). 0 = o gzip quebrou (o resto e ignorado).
int  xmltv_alimentar(Xmltv *x, const char *dados, size_t n);
void xmltv_fim(Xmltv *x);                // solta o buffer e o zlib

// "20250914223000 -0300" -> UTC epoch; 0 when it is not an XMLTV date.
long long xmltv_tempo(const char *s);
// &amp; &lt; &#233; ... replaced in place (the text only shrinks).
void xmltv_desentidade(char *s);

#endif
