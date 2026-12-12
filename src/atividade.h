#include "arteurl.h"
// PLAYBACK ACTIVITY FOR THE SOCIAL SERVICE - the app's side of POST /v1/atividade (servidor/recomendacoes/, owner: another module).
//
// WHAT GOES OUT: one event per moment of playback, never per frame.
//   inicio    the picture really started moving (video ready and playing)
//   progresso every 5 min PLAYING (paused does not count), and on the stop between
//             20% and the end
//   fim       past 90% or into the credits (player_regra_concluiu)
//   (parada)  LEAVING THE PLAYER before the end is NO LONGER A FEED EVENT (owner,
//             06/10/2026: "muito sujo" - too messy). A "progresso" goes out with parou=1, which
//             the server uses only to close the "assistindo agora" and add up the
//             time - it does not become an activity line. The old "abandono" (stop
//             below 20%) no longer goes out from this client.
//   salvo     the "+" saved to any destination (Nuvio, Trakt, Simkl)
//   reacao    Gostei / Mais ou menos / Nao gostei (reacao.c)
// `seg` is what was WATCHED (playing) since the previous event of the same
// title - adding up the `seg` gives the screen time, without counting pauses or skips.
//
// WITHOUT A COMPILED URL NOTHING HAPPENS (recomenda_ativo, the same rule as the rest of
// the social). AND WITH A URL, NOTHING GOES OUT WHILE atividade_permitido() IS 0 - the default.
// What turns it on is the person's privacy level (Ajustes/Social), via
// atividade_definir_permitido. Turning it off ERASES the queue: nothing the person has just
// denied can go out after the gesture (the rule of recomenda_atividade_nivel).
//
// WHAT STAYS LOCAL EVEN WHEN OFF: only what the reaction needs to work - which recommendation the
// title came from (atividade_origem). The reactions themselves live in reacao.c, per profile.
//
// QUEUE: in memory (ATIV_FILA_MAX) and mirrored in atividade-fila-p<N>.txt, one JSON line per event,
// so that a send that failed with the TV off goes out at the next startup. One thread per batch, born
// when there is something to send and dies when the queue empties (or on the first network failure -
// it tries again on the next event or the next startup).
#ifndef NV_ATIVIDADE_H
#define NV_ATIVIDADE_H
#include "catalogo.h"
#include <stddef.h>

#define ATIV_FILA_MAX     32
#define ATIV_PROGRESSO_S  300.0    // 5 min tocando entre dois "progresso"
#define ATIV_FIM_PCT      90       // from this on it is "fim", with or without credits

typedef struct {
  char ev[12];          // "inicio" | "progresso" | "fim" | "abandono" | "reacao" | "salvo"
  char imdb[24];        // always plain "tt...", without ":T:E"
  char midia[8];        // "movie" | "series"
  char titulo[160];
  char poster[NV_ARTE_URL_MAX];
  int  temporada, episodio;   // 0 em filme
  int  pct;             // 0..100
  int  seg;             // segundos assistidos neste trecho
  int  reacao;          // 1 | 0 | -1, so em ev=reacao
  long long rec;        // id da recomendacao de origem, 0 = nenhuma
  int  parou;           // only "progresso": 1 = the person left the player (closes the "agora")
} AtivEvento;

// --- initialization and privacy --------------------------------------------
// Reads the queue from disk (active profile). Call once at startup, after dados_iniciar; calling again on a profile switch is safe.
void atividade_iniciar(void);
// 0 = nothing goes out (default). >0 = the events are queued and sent.
void atividade_definir_permitido(int nivel);
int  atividade_permitido(void);
// 1 when the package has the service AND the person allowed it. Whoever draws "Fulano vai ver sua resposta" asks this: without sending, the phrase would be a lie.
int  atividade_envia(void);

// --- player hooks ------------------------------------------------------
// Per frame, ONLY with a real title (video ready, duration >= 120 s, not a channel). `concluiu` is player_regra_concluiu at the current position. A title/episode
// change in the middle closes the previous stretch as a stop.
void atividade_player_passo(const CatItem *ci, int temporada, int episodio,
                            double posSeg, double durSeg, int tocando,
                            int concluiu, float dt);
// On leaving the player (fecharSessao). Closes the stretch: fim (by the pct or by the credits) or the stop (progresso with parou=1). Without a prior `inicio`, nothing.
void atividade_player_saiu(double posSeg, double durSeg, int concluiu);

// --- outros ganchos ---------------------------------------------------------
// O "+" salvou (salvar=1). Remover nao vira evento.
void atividade_salvo(const CatItem *ci, int salvar);
// Reacao respondida (reacao.c). `rec` = recomendacao de origem ou 0.
void atividade_reacao(const char *imdb, const char *midia, const char *titulo,
                      const char *poster, int reacao, long long rec);

// --- where the title came from --------------------------------------------
// The Social panel opened the title from the recommendation `rec` of `nome`. Valid for the next player of this imdb; an explicit id beats the search.
void atividade_marcar_origem(long long rec, const char *imdb, const char *nome);
// The source recommendation of `imdb`: the one marked by the panel, or the newest received for this title (recomenda_item). 0 = it came from nobody. `nome`
// (optional) receives who sent it.
long long atividade_origem(const char *imdb, char *nome, size_t tamNome);

// --- pure, for the test -----------------------------------------------------
// Builds the JSON body of `e`. Returns the size written, or 0 if it did not fit.
size_t atividade_json(const AtivEvento *e, char *dst, size_t tam);
// How many events await sending, and line `i` of the queue (JSON). For the test.
int  atividade_fila_n(void);
int  atividade_fila_linha(int i, char *dst, size_t tam);
// "tt123:2:5" -> "tt123". `dst` may be the same as `src`.
void atividade_id_puro(char *dst, size_t tam, const char *src);
#endif
