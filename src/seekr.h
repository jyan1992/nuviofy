// THUMBNAILS FOR THE SEEK BAR via Seekr (seekr.tv).
//
// WHAT IT IS: a "seek preview" API: given the IMDb (or TMDB) id and the video DURATION, it returns
// a WebVTT that points, every ~10 s, to a 320x180 crop in a JPEG sheet. It is the frame that
// appears above the bar while the person looks for a point in the film. It is not a video source,
// catalog or Stremio addon: only the thumbnail.
//
// A personal key entered in Settings stays on this TV, masked, and takes precedence over the
// package's default key. Removing it restores the default. Keys are sent only to /sprites or
// /v1/keys/validate; signed VTT/JPEG hops never receive them. Neither key values nor signed URLs
// belong in logs.
//
// This app additionally limits /sprites to 50 dispatches/day per installation, across all accounts,
// profiles and keys. The provider's limits are separate.
#ifndef NV_SEEKR_H
#define NV_SEEKR_H
#include "gl_compat.h"
#include "seekrquota.h"
#include <stddef.h>

enum {
  SEEKR_DESLIGADO = 0,  // no key, adjustment off or nothing requested
  SEEKR_BUSCANDO,
  SEEKR_PRONTO,         // ha cues
  SEEKR_SEM_PREVIA,     // title without preview; network failure has its own state
  SEEKR_CHAVE_RECUSADA, // 401/403: chave invalida ou revogada
  SEEKR_LIMITE_LOCAL,
  SEEKR_LIMITE_PROVEDOR,
  SEEKR_REDE_INDISPONIVEL,
  SEEKR_ARMAZENAMENTO_INDISPONIVEL,
  SEEKR_RELOGIO_INDISPONIVEL
};

typedef struct {
  int usadas, restantes, limite;
  int relogioAtrasado, persistente;
  long long reinicioUtc, retryUtc;
  int http;
  unsigned latenciaMs;
  int chavePropria; // personal key: no local cap, the Seekr plan applies
} SeekrUso;
// A personal key does not use the local budget of 50 queries (which belongs to the app's shared
// default key). Call together with seekr_definir_chave.
void seekr_chave_propria(int propria);
void seekr_uso(SeekrUso *uso);
// Stable UI labels (Portuguese i18n keys); no key, URL or response body.
const char *seekr_estado_rotulo(int estado);
// Format an absolute reset/retry instant using this TV's local timezone.
// Returns 0 when the instant cannot be represented; never changes the UTC ledger.
int seekr_horario_local(long long utc, char *saida, size_t tamanho);
// Explicit retry/refresh still reserves another call. No automatic request
// occurs while the provider's Retry-After is active.
void seekr_tentar_novamente(void);

// Chave lida/gravada pelos Ajustes. "" apaga.
void seekr_definir_chave(const char *chave);
int  seekr_tem_chave(void);
// Requests the title's thumbnails. `t`/`e` zero = film. `durMs` is the REAL duration of the video
// (the service picks the sheet version by it). Async; the same combination requested again does
// not redo the query.
void seekr_pedir(const char *imdb, int t, int e, long durMs);
void seekr_desligar(void);
int  seekr_estado(void);
// DRAW THREAD: 320x180 texture of the thumbnail at `posSeg` (0 while there is none) and, in *cueSeg,
// the instant that frame was taken: this is what the label should show, not the raw position. It
// requests the sheet by itself; while the new one does not arrive it returns the previous one
// (better than flickering).
// At home: with the video playing, it downloads the sheets in advance (one per call in flight), the
// one for the current position first. Cheap: call it on every tick.
void seekr_aquecer(double posSeg);
GLuint seekr_quadro(double posSeg, double *cueSeg);
// THE STRIP (previous, current, next), the documentation's suggestion to make the ~10 s grid explicit.
// n = 1 is the same as seekr_quadro; n = 3 fills texs[0..2] and cueSeg[0..2] in that order (0 / -1
// where there is none). 1 when the current one (or the one before it, while the new one does not
// arrive) is there.
int seekr_quadros(double posSeg, int n, GLuint *texs, double *cueSeg);
// 1 when the current one of the last seekr_quadros is the LAST USED, in place of the one still
// arriving (the screen shows it is loading).
int seekr_quadro_velho(void);
#ifdef NV_SHOT_HOOKS
// Capturas: `est` (SEEKR_*), os quadros anterior/atual/seguinte fixos e se a
// atual e a "ultima usada".
void seekr_shot(int est, const GLuint *t, const double *cue, int velho);
#endif
// End of the advance: releases the DECODED sheet (3200x1800, ~22 MB measured) and only the JPEG
// stays, so the next seek on the same sheet does not go to the network.
void seekr_ocioso(void);
// At home: all the title's thumbnails, cropped once with the video playing (seekr.c). seekr_tick on
// every player frame; seekr_soltar_todas on exit. Draw thread.
void seekr_tick(double posSeg);
void seekr_soltar_todas(void);
// THUMBNAIL SYNC, in ms, added to the position before choosing. It exists because the sheet was taken
// from ONE version of the title: in another version (regional cut, longer intro) the thumbnail is
// shifted by the same amount across the whole film. The documentation asks for a manual adjustment
// and advises against deducing the number from the duration difference, which is why nothing is
// automatic here.
void seekr_definir_ajuste_ms(long ms);
// BLOCKS: checks the key at /v1/keys/validate. 1 valid, 0 refused, -1 no response. Call it outside
// the draw thread.
int  seekr_validar(const char *chave);
#endif
