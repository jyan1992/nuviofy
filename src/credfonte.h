// WHERE THE START OF THE CREDITS COMES FROM when TheIntroDB does not have the episode.
//
// Measured in the owner's TV logs: 34 requests to api.theintrodb.org came back
// 404 {"error":"media not found for provided season/episode"}: a DATA gap
// (the API is up: Breaking Bad T1E1 returns intro and credits), not an outage. Without
// a marker, the next episode card fell back to the estimate of the last 2
// minutes. Order of preference, the first one that exists:
//
//   1. chapter of the Matroska named creditos/end credits (describes THIS copy);
//   2. TheIntroDB marker for this episode;
//   3. marker of a NEIGHBOUR episode of the same season, converted into
//      "how much is left to the end" and applied to this one's real duration;
//   4. what the owner taught for this series (pressed Start now: dur - pos);
//   5. nothing: the player uses the usual estimate.
#ifndef NV_CREDFONTE_H
#define NV_CREDFONTE_H

enum { CRED_FONTE_NENHUMA = 0, CRED_FONTE_CAPITULO, CRED_FONTE_INTRODB,
       CRED_FONTE_VIZINHO, CRED_FONTE_APRENDIDO, CRED_FONTE_ANISKIP };

typedef struct {
  double dur;                   // duracao REAL deste episodio, em s
  double capitulo;              // start of the credits chapter (0 = none)
  double introdb;               // start of the TheIntroDB marker for this episode (0 = none)
  double aniskip;               // same, coming from AniSkip (same priority as introdb)
  double vizInicio, vizDur;     // the neighbour's marker and its duration (0 = none / unknown)
  double aprendidoResto;        // how much was left when the owner pressed Next (0 = nothing)
} CredEntrada;

// The rule alone, without state and without network. Returns the start in s (0 = none) and
// the source. Derived markers (3 and 4) only count if they fall in the final half and
// at least 15 s before the end; the two direct ones (1 and 2) pass through as they came,
// because whoever decides whether to accept them is the player's window.
double cred_escolher(const CredEntrada *e, int *fonte);
const char *cred_fonte_nome(int fonte);

// Cache of the neighbour markers, per series and SEASON: keeps the pair
// (start, neighbour's duration). One neighbour episode serves the rest of the
// season without another request.
void cred_viz_guardar(const char *imdb, int temporada, double inicio, double durViz);
int  cred_viz_ler(const char *imdb, int temporada, double *inicio, double *durViz);

// Cache of "the server does not know this episode", valid for the session (30 min,
// so a passing network drop does not silence the episode forever).
int  cred_404_visto(const char *imdb, int temporada, int episodio, long agoraS);
void cred_404_marcar(const char *imdb, int temporada, int episodio, long agoraS);
#endif
