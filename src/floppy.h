// Casa (06/12/2026): FLOPPY, a self-hosted watch diary (an alternative to Trakt
// and Simkl). The app tells Floppy when a title starts, pauses and stops, and
// sends manual watched / unwatched marks (writes below). Casa (2026-12-12): it is
// also a read SOURCE now, for "Continue watching" and the library ("to watch");
// see "reads" at the end. Watched ticks are NOT read back.
//
// Sign-in, as in ARC:
//   - device code: POST /oauth/register (client_name) -> client_id,
//     POST /oauth/device/authorization -> user_code + verification URL,
//     then POST /oauth/token (device_code grant) until approved on the phone;
//   - static token: "address token" typed in the same field, checked with
//     GET /api/v1/sync/connections/.
// The access token is renewed with the refresh token 60 s before it expires.
// Credentials are per profile (floppy-p<N>.txt in the app data dir), never
// built into the APK and never pushed to the Nuvio account.
#ifndef NV_FLOPPY_H
#define NV_FLOPPY_H
#include <stddef.h>
#include "vistoep.h"
#include "catalogo.h"

typedef enum {
  FLP_PARADO = 0,
  FLP_PEDINDO,
  FLP_AGUARDANDO,
  FLP_LIGADO,
  FLP_ERRO
} FlpEstado;

// --- pure helpers (tests/floppy.c) -------------------------------------------
// Server address as typed -> "http(s)://host[:port][/prefix]" without the
// trailing "/", "/api" or "/api/v1". No scheme: http for home-network hosts
// (192.168/16, 10/8, 172.16/12, 127/8, names without a dot, .local, .lan,
// .home), https otherwise. Returns 0 when nothing usable is left.
int floppy_base_normalizar(const char *entrada, char *dst, size_t tam);
// Scrobble body. acao: "start", "pause", "stop" or "unwatch". id is "tt123"
// (movie) or "tt123:S:E" (episode, show ids plus numbers). tmdb <= 0 = unknown.
// manual: a gesture from a menu, not playback ("stop" then means watched now).
// Returns 0 when the id cannot identify the title.
int floppy_corpo(char *dst, size_t tam, const char *acao, const char *id, long tmdb,
                 const char *titulo, double pct, double durSeg, int manual,
                 const char *eventoId, const char *quando);
// Playback state machine. Returns SCR_NADA/START/PAUSE/STOP (traktscrobble.h).
typedef struct { char id[64]; int ativo, parado; } FlpScrEstado;
int floppy_decidir(FlpScrEstado *s, int evento, const char *id, double pct);
#define FLP_CONCLUIDO_PCT 80.0
#define FLP_MIN_PCT 1.0

// --- sign-in ----------------------------------------------------------------
void floppy_comecar(const char *entrada);   // "address" or "address token"
void floppy_passo(unsigned agoraMs);        // main loop, every frame
void floppy_cancelar(void);
FlpEstado   floppy_estado(void);
const char *floppy_codigo(void);
const char *floppy_url(void);       // verification URL with the code, for the QR
const char *floppy_erro(void);
const char *floppy_endereco(void);  // base of the active profile (kept after sign-out)
int  floppy_restante_s(void);       // seconds until the code expires; -1 none
int  floppy_ativo(void);            // linked on the active profile
int  floppy_carregar_perfil(int perfil);
int  floppy_trocar_perfil(int perfil);
void floppy_desconectar(void);      // active profile; revokes in the background
void floppy_esquecer(void);         // sign-out of the Nuvio account: every profile

// --- writes -----------------------------------------------------------------
// Same contract as simkl_scrobble (player.c hooks).
int  floppy_scrobble(int evento, const char *id, long tmdb, const char *titulo,
                     double posSeg, double durSeg, double assistidoSeg, int assistiu);
void floppy_visto_episodios(const char *imdb, const char *titulo, const VistoPar *pares,
                            int n, int visto);
void floppy_visto_titulo(const char *imdb, const char *tipo, const char *titulo, int visto);
void floppy_drenar(unsigned ms);    // on exit: wait for the queue

// --- reads (Casa 2026-12-12) --------------------------------------------------
// GET <base><caminho> with the active profile's token, renewed with the refresh
// token like the write queue does (401/403 -> renew -> retry once). Returns the
// body (free it) only for HTTP 2xx, at most FLP_LER_MAX bytes, and only if the
// profile / sign-in did not change meanwhile (a switch mid-read discards the
// result). NULL otherwise; *st has the HTTP code (0 = no network / not linked).
// Never writes to the server. Blocks: call from a worker thread.
#define FLP_LER_MAX (1536 * 1024)
char *floppy_pegar(const char *caminho, int *st);
// Pure readers (tests/floppy.c). Fill CatItem like simkl_ler_*; an item with no
// imdb keeps imdb "" and its tmdb id so the caller can convert it (floppylido.c).
// Interrupted playback: GET /api/v1/playback/progress/?completed=false
int floppy_ler_progresso(const char *json, CatItem *dst, int max);
// Tracked list (GET /api/v1/media/{tv,movie}/?status=N). serie: 0 movie, 1 tv.
// proximo: 1 = "next up" (needs next_episode; progress 0); 0 = library entry.
int floppy_ler_midia(const char *json, int serie, int proximo, CatItem *dst, int max);
// Read side of the app (floppylido.c). All of them return 0 / do nothing, with
// zero requests, when Floppy is not linked on the active profile.
int floppy_continuar(CatItem *saida, int max);   // paused + next up, art resolved
int floppy_e_a_seguir(const char *id);           // 1 = this id came as "next up"
int floppy_lista(CatItem *saida, int max);       // library: "to watch", -1 on failure
int floppy_lista_parcial(void);                  // 1 = that read left titles out (id still to convert)
int floppy_continuar_falhou(void);               // 1 = the last read of the progress got no answer
int floppy_na_lista(const char *imdb);           // in the last library read
#endif
