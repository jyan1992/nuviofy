// MKV CHAPTERS ON ANDROID AND .tpk (203-chapters).
//
// On LG (video.c) and .wgt (video_tizen.c) the chapter already came out of the
// header scan that looks for the tracks. On Android and .tpk video_creditos()
// returned 0: nobody read the Chapters, so "Proximo episodio"/"Pular creditos" fell
// back to the fixed time even when the file said exactly where the credits start.
//
// ONE side thread per playback, after a delay (the video opens first), that
// uses the header already downloaded by the mkvass prefetch when it exists
// (no network) and, otherwise, ONE Range of 320 KB; if the Chapters is not in
// that window, ONE Range through the SeekHead (mkv_capitulos_alem). Cache per
// URL (including "no chapters"), back-off on CDN refusal (429/403/503) and gives
// up after 3 attempts. None of this touches playback: only the side thread waits.
//
// ORDER of credits sources (credfonte.c): chapter of THIS file > TheIntroDB
// /AniSkip (validated by the real duration) > neighbour > learned > fixed time.
#ifndef NV_CAPMKV_H
#define NV_CAPMKV_H
#include "mkv.h"
#include "intro.h"

// Nova reproducao em `url`: zera o estado anterior e dispara a leitura lateral.
// NAO bloqueia.
void capmkv_iniciar(const char *url);
// Fim da reproducao / fonte trocada: zera e invalida o fio em voo.
void capmkv_zerar(void);
// Second at which the credits start according to the chapters, or 0. `dur` (s,
// 0 = still unknown): a NAMED chapter always counts; the last chapter only
// counts if it starts in the last quarter (same rule as LG).
double capmkv_creditos(double dur);
// Delivers chapters already read (LG/.wgt): keeps them for capmkv_creditos and
// feeds the intro module (opening/credits/preview).
void capmkv_aplicar(const MkvCap *caps, int n);
// Only the rule, no state: chapters -> intro.h ranges. Opening ("Opening"/
// "OP"), named credits (up to the preview, if there is one) and final preview
// ("Preview"/"Next Episode"). Returns how many it filled in `out`.
int capmkv_trechos(const MkvCap *caps, int n, IntroTrecho *out, int max);
// Delay before the side read (ms): the video opens first. Adjustable only by test.
extern int capmkv_espera_inicial_ms;
// Test only (NULL in production): called by the side thread after reading the
// chapters and before publishing them, so the test can switch video in that window.
extern void (*capmkv_teste_antes_de_publicar)(void);
// For testing: runs the read of `url` on the current thread (blocks). Returns chapters.
int capmkv_ler_agora(const char *url, MkvCap *caps, int max, int esperaMs);
#endif
