// CHOICE OF THE AUTOMATIC SUBTITLE (pure, no SDL or network).
//
// legenda_automatica (faixas.c) used to pick the FIRST addon subtitle that matched the
// language, in the order the addons answered. Now:
//   1. language: the requested language first; in Portuguese, pt-BR before pt (ling_afinidade);
//   2. release: the subtitle whose name shares the most words with the file being played
//      (WEB-DL, 1080p, group...) comes first;
//   3. the one that already worked for this title+language (legauto_lembrar) beats everything;
//   4. those already tried and refused by AutoSync (`excl`) stay out.
// The caller applies the chosen one right away and AutoSync refines or swaps it afterwards.
#ifndef NV_LEGAUTO_H
#define NV_LEGAUTO_H
#include "addons.h"
#include <stdint.h>

// Index into v[0..n) or -1 (none serves the language). `midia` = URL or name of the file
// being played (only the last segment counts); `lembrada` = hash of the one that already
// worked (0 = none).
int legauto_escolher(const Legenda *v, int n, const char *pref, const char *midia,
                     const uint64_t *excl, int nExcl, uint64_t lembrada);
// Words in common between the subtitle name and the media name (for test/log only).
int legauto_afinidade_release(const char *arquivo, const char *midia);

// What to compare against the subtitle names: the file name of the source being played
// (Stream.arquivo, given by legauto_fonte) when there is one, otherwise `url`.
void legauto_fonte(const char *arquivo);
const char *legauto_midia(const char *url);

// Memory per title+language, only for the run (4 entries, the oldest one goes out).
void     legauto_lembrar(const char *titulo, const char *idioma, uint64_t hash);
uint64_t legauto_lembrada(const char *titulo, const char *idioma);
#endif
