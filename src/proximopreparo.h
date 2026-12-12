#ifndef NV_PROXIMOPREPARO_H
#define NV_PROXIMOPREPARO_H

#include "fontecache.h"

// The next playback has its own list and its own budget. Nothing here
// installs streams, opens the player, changes subtitles or writes progress.
// All the public calls run on the UI thread, except the internal atomic cancellation
// of the workers. encerrar() waits for the network only when the app closes.
typedef struct {
  Stream *fontes;
  int n, indiceFonte;
  int catalogo, temporada, episodio;
  FonteFalhaSessao *politica;
  unsigned token;
  uint64_t sessaoPerfil;
  Uint32 idadeMs;
} ProximoPreparoResultado;

// The posplay decides the next ID and the window before the credits.
// Captures addons/configuration/account/profile before any worker. A second
// call for the same target only observes the work in progress.
int proximopreparo_agendar(int catalogo, int temporada, int episodio,
                          const char *atual, const char *alvo,
                          const FontecacheEscopo *escopo);
// Per frame, including while Next waits. Validates the context, receives the
// metadata, captures the resolver on the UI thread and prepares only the native video
// of the next one. The current episode remains the owner of the player/subtitles.
void proximopreparo_passo(const char *atual);
int proximopreparo_em_curso(const char *alvo);
// Near the end: keeps a ready/loading buffer that is still valid. 1 = accepted
// the single native renewal/attempt; 0 = kept, postponed or refused. The same
// policy/limits remain; a real failure moves on to the next candidate.
int proximopreparo_renovar(const char *atual, const char *alvo);
// BEFORE player_encerrar/player_abrir. Consumed once only, by exact ID and context.
// indiceFonte=-1 is exhausted; -2 requires continuing the SAME policy in the
// router (e.g. an aged link). Even without a valid source, it hands over the already
// spent policy so that its limit does not start again. The caller becomes the owner.
// sessaoPerfil follows the list/token: validate the same actor before adopting it.
int proximopreparo_consumir(const char *alvo, ProximoPreparoResultado *saida);
void proximopreparo_liberar_resultado(ProximoPreparoResultado *resultado);
// Going back, Stop/Back, another target or new account/profile/configuration discards
// both the ready buffer and late workers, without waiting for HTTP on the UI.
void proximopreparo_cancelar(void);
// The router captures when Next is armed: back/Back/Stop also invalidate the
// intent that was waiting for this worker, instead of opening a cold Next later.
unsigned proximopreparo_geracao(void);
void proximopreparo_encerrar(void);

#endif
