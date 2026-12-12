// INDEPENDENT REFERENCE FOR AUTOSYNC (F05, 1.8).
//
// Reads, by HTTP Range and on its own thread, ONE TEXT subtitle track embedded in a Matroska (S_TEXT/UTF8,
// S_TEXT/ASS, S_TEXT/SSA) or an MP4/MOV (tx3g, wvtt, QuickTime text), and returns an immutable
// LegendaDocumento. It exists so that automatic sync has something to compare the external subtitle
// against: the embedded track was multiplexed with the video and, by construction, already follows the
// picture.
//
// NOT MKVASS. It does not call mkvass_iniciar, legenda_carregar or assrender_carregar; it does not switch
// the person's track; it does not deliver anything to the overlay. State, thread, budget and connections
// belong to this module. An optional local source may provide a complete indexed window without opening a
// connection.
//
// INDEX ONLY. MKV: Cues via the SeekHead. SRT with CueDuration at every point (ffmpeg and mkvmerge write it)
// comes from its OWN index, only times (2-4 Ranges); ASS (or without CueDuration) fetches each block via
// CueClusterPosition + CueRelativePosition, because the text separates signs from dialogue. Without the
// track's Cues, without CueRelativePosition, without BlockDuration, with lacing, or with any block that did
// not come: the document is NOT marked complete and is not delivered. It does not scan Clusters (that would
// cost the whole file).
// MP4: only the `moov` (the top-level boxes are skipped by size); times from stts/ctts/elst, and an empty
// sample via stsz. Fragmented MP4: SEM_INDICE.
// Times-only document: each line's text is a label ("fala 0001").
//
// COMPLETENESS, without exaggeration: "complete" means "all the blocks the index points to came and were
// read". ffmpeg and mkvmerge write one CuePoint per subtitle block (checked in both in tests/legref.sh); a
// muxer that indexes only some of the blocks would pass as complete. The AutoSync gates (coverage, segments)
// refuse that pair instead of inventing a fix.
#ifndef NV_LEGREF_H
#define NV_LEGREF_H
#include "legenda.h"
#include <stdint.h>

typedef enum {
  LEGREF_OCIOSO = 0, LEGREF_LENDO, LEGREF_PRONTO, LEGREF_INDISPONIVEL, LEGREF_CANCELADO
} LegRefFase;
typedef enum {
  LEGREF_OK = 0, LEGREF_PLATAFORMA, LEGREF_SEM_RANGE, LEGREF_NAO_MKV,
  LEGREF_SEM_FAIXA, LEGREF_SEM_INDICE, LEGREF_SEM_DURACAO, LEGREF_REDE,
  LEGREF_ORCAMENTO, LEGREF_INCOMPLETO, LEGREF_MEMORIA, LEGREF_PARADO
} LegRefMotivo;

typedef struct {
  long long maxBytes;  // bytes de corpo somados nesta leitura
  int maxPedidos;      // Ranges nesta leitura
  int pedidosPorSeg;   // pace ceiling (do not compete with the video connection)
} LegRefOrcamento;

typedef struct {
  LegRefFase fase;
  LegRefMotivo motivo;
  uint64_t pedido;
  int feitos, total, pedidos, faixa;
  long long bytes;
  char idioma[24], codec[24];
} LegRefStatus;

// Reader of [ini, ini+n). Returns a malloc buffer (*tam may be smaller only at the end of the file) and the
// HTTP status (206 = Range honored). `parar` must be checked during the transfer. NULL = failure.
typedef unsigned char *(*LegRefLer)(void *u, const char *url, long long ini, long n,
                                    long *tam, int *status,
                                    int (*parar)(void *), void *pu);

typedef struct LegRef LegRef;
// 1 when the platform has a cancellable HTTP request (rede_pedir). WGT/AVPlay and the .tpk are left out until
// proven on a device.
int legref_disponivel(void);
// ler NULL = HTTP Range via rede_pedir. Creates the thread; does no network itself.
LegRef *legref_criar(LegRefLer ler, void *u);
void legref_destruir(LegRef *r);          // cancela e faz join
// Starts reading the best text track that is not in `excluidas` (TrackNumber), preferring `idioma`. Replaces
// the previous request. 0 = refused.
uint64_t legref_pedir(LegRef *r, const char *url, uint64_t sessao, const char *idioma,
                      const int *excluidas, int nExcluidas, const LegRefOrcamento *orc);
void legref_cancelar(LegRef *r);
// Source headers ("Name: value" per line), read on each legref_pedir on the requester's thread. Without them,
// the CDN that requires Referer/Authorization answers the Range with an error and the reference stays "rede".
// NULL = none.
void legref_fonte_cabecalhos(const char *(*f)(void));
// Optional local source (mkvass): consulted on the worker BEFORE any Range. Returns a snapshot kept by the
// caller, or NULL; never touches the overlay.
void legref_fonte_local(LegendaDocumento *(*f)(const char *, uint64_t, const int *, int));
// Pausa entre Ranges (seek, buffer curto). Nao cancela.
void legref_pausar(LegRef *r, int pausar);
LegRefStatus legref_status(LegRef *r);
// Delivers the document of request `pedido` (to the caller, who frees it). Only once.
LegendaDocumento *legref_tomar(LegRef *r, uint64_t pedido);
const char *legref_motivo(LegRefMotivo m);   // ingles estavel, para log

// Parsers puros, expostos para o teste.
typedef struct { long long pos; int rel; double inicio, dur; } LegRefPonto;
int legref_cues(const unsigned char *p, long n, int faixa, double escalaSeg,
                LegRefPonto **saida, int *semRel);

#endif
