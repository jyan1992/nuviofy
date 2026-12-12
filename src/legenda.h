#ifndef NV_LEGENDA_H
#define NV_LEGENDA_H

// Manual delay accepted by the player controls and stored preferences (#425).
#define LEG_ATRASO_MANUAL_MAX 60000
#include <stddef.h>
#include <stdint.h>

// How many blocks can be on screen AT THE SAME TIME.
//
// SRT never needed this: one block at a time, and the old parser returned only one. Fansub ASS needs
// it: the speech at the bottom and the translated sign at the top are two SIMULTANEOUS events, and
// showing only one is exactly the "half of the lines disappears" from the report in issue #92.
//
// THREE and no more: each block costs up to four line rasterizations, and text.c only rasterizes
// TXT_POR_QUADRO (4) per frame. With three blocks the worst case already takes three frames to settle;
// with eight, the subtitle would visibly appear in pieces.
#define LEGENDA_SIMULTANEAS 3

typedef struct {
  double inicio, fim;
  char texto[768];

  // --- O QUE O ARQUIVO ASS DIZ SOBRE ESTE BLOCO -----------------------------
  //
  // SRT/VTT also supplies bold/italic emphasis; other style fields stay
  // unset. Zero means the file did not specify a value: use user settings.

  // ASS anchor 1..9 (1 = bottom-left, 5 = middle-center, 9 = top-right).
  // 0 = the file did not declare one; uses the position chosen on the track sheet.
  short an;
  short negrito, italico;
  // 0xRRGGBB, or -1 when the file has no color of its own.
  int   cor;
  // \pos(x,y) em unidades de `resX`/`resY`. Negativo = sem \pos.
  float posX, posY;
  // PlayResX/PlayResY from the header (0 when absent). It is the rule of three that turns the file's \pos
  // into a screen pixel: a fansub made at 1280x720 positions at 1280x720, and drawing that at 1920 without
  // converting throws the text to the left of the screen.
  float resX, resY;
  // Reading order in the file. It survives time sorting and serves as the tie-breaker: two events at the same
  // instant stack in the order the fansub wrote them, which is the order in which it pictured the screen.
  int   ordem;
} LegendaCue;

/* OpenSubtitles is drawn by the UI, above the video plane. */
void legenda_carregar(const char *url);
/* The same, reporting `pronto` on the download thread (UTF-8 body or NULL, the request's
 * generation and whether it still owns the overlay). `pronto` is called exactly once, even on
 * failure, and must not touch the UI. */
typedef void (*LegendaBaixada)(const char *corpo, unsigned geracao, int vigente, void *u);
unsigned legenda_carregar_com(const char *url, LegendaBaixada pronto, void *u);
unsigned legenda_carregar_idioma(const char *url, const char *idioma, LegendaBaixada pronto, void *u);
// One candidate per play; carregar_com adopts it by the link, on the same thread/callback.
void legenda_pre_baixar(const char *url);
void legenda_pre_descartar(const char *motivo);
void legenda_pre_reiniciar(void);
void legenda_desligar(void);
// Connects with a body already in memory (synchronous parser). See the note in legenda.c.
void legenda_definir_corpo(const char *corpo);
/* The same, for the next batch of the same track: without erasing the frame. */
void legenda_atualizar_corpo(const char *corpo);
/* GENERATION OF THE ACTIVE TRACK. Every change of the subtitle's owner (turn off, load, set)
 * increments it. Whoever delivers in the background (the mkvass) keeps the generation it received
 * and delivers WITH it: if the subtitle changed owner in the middle (another track, external,
 * turned off), the batch is discarded instead of reconnecting the old track. definir_se returns
 * the new generation (0 = discarded); atualizar_se returns 1 when it published (same generation,
 * subtitle on). */
unsigned legenda_geracao(void);
int      legenda_ligada_em(unsigned geracao);
unsigned legenda_definir_corpo_se(const char *corpo, unsigned geracao);
int      legenda_atualizar_corpo_se(const char *corpo, unsigned geracao);
int  legenda_texto(double posSeg, int atrasoMs, char *dst, size_t tam);

// All live blocks in `posSeg`, up to `max`. Returns how many it filled.
// Order: the file's (see `ordem`), which is the stacking order on screen.
int  legenda_cues(double posSeg, int atrasoMs, LegendaCue *dst, int max);

/* Pure parser, also used by the regression test. The caller frees *saida.
 * RECOGNIZES THE FORMAT BY ITSELF: SRT/VTT by "-->" and ASS/SSA by the header.
 * This is where every .ass file used to die silently: the scan looked for "-->" and a `Dialogue:`
 * line has none, so a perfectly valid ASS returned ZERO blocks and the screen had no subtitle
 * without saying why. */
int legenda_extrair(const char *corpo, LegendaCue **saida);
// Subtitle bytes -> NUL-terminated UTF-8 (malloc; caller frees).
// UTF-16 with BOM, UTF-8 with/without BOM, otherwise the legacy Windows
// 1252/1251/1256 detector. Optional `origem` reports the detected encoding.
// Returns NULL for invalid arguments or allocation failure.
char *legenda_utf8(const char *bytes, long n, const char **origem);
// Declared Greek/Turkish selects 1253/1254 only after BOM/UTF-8 handling.
char *legenda_utf8_idioma(const char *bytes, long n, const char *idioma,
                         const char *arquivo, const char **origem);
// Explicit metadata first; otherwise bounded .el./.gre./.ell./.tr./.tur. tags.
const char *legenda_idioma(const char *idioma, const char *arquivo);

/* The two parsers, exposed so the test can cover each one without depending on the detection heuristic. */
int legenda_extrair_srt(const char *corpo, LegendaCue **saida);
int legenda_extrair_ass(const char *corpo, LegendaCue **saida);
/* 1 when the body looks like ASS/SSA. */
int legenda_eh_ass(const char *corpo);

/* Immutable subtitle documents, independent of the currently drawn overlay.
 * Build once on a worker, retain while analysing/drawing, release when done.
 * `identidade` must identify the subtitle track/file, never contain a signed
 * URL or credentials. A partial mkvass batch MUST NOT set COMPLETO for the
 * whole track. JANELA + COMPLETO proves only its explicit indexed interval. */
typedef struct LegendaDocumento LegendaDocumento;
enum {
  LEGENDA_DOC_COMPLETO = 1u << 0,
  LEGENDA_DOC_FORCED = 1u << 1,
  LEGENDA_DOC_SINAIS = 1u << 2,
  LEGENDA_DOC_JANELA = 1u << 3 /* COMPLETO somente entre janelaInicio/Fim */
};
typedef struct {
  char idioma[24], origem[96], identidade[128];
  uint64_t sessao;
  unsigned flags;
  double duracaoSeg; /* media duration when known; zero = unknown */
  double janelaInicio, janelaFim; /* intervalo indexado integralmente colhido */
} LegendaDocumentoInfo;
LegendaDocumento *legenda_documento_criar(const char *corpo,
                                        const LegendaDocumentoInfo *info);
/* Uses the existing UTF-8/UTF-16/Windows charset conversion before parsing. */
LegendaDocumento *legenda_documento_bytes(const char *bytes, long n,
                                         const LegendaDocumentoInfo *info);
LegendaDocumento *legenda_documento_de_cues(const LegendaCue *v, int n,
                                           const LegendaDocumentoInfo *info);
/* Copy the current overlay only if `geracao` still owns it. Does not change
 * selection/libass. Caller supplies accurate source/language/completeness. */
LegendaDocumento *legenda_documento_ativo(unsigned geracao,
                                         const LegendaDocumentoInfo *info);
LegendaDocumento *legenda_documento_reter(LegendaDocumento *doc);
void legenda_documento_liberar(LegendaDocumento *doc);
const LegendaDocumentoInfo *legenda_documento_info(const LegendaDocumento *doc);
const LegendaCue *legenda_documento_dados(const LegendaDocumento *doc, int *n);
uint64_t legenda_documento_hash(const LegendaDocumento *doc);
int legenda_documento_cues(const LegendaDocumento *doc, double posSeg,
                          int atrasoMs, LegendaCue *dst, int max);

#endif
