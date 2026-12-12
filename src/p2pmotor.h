// EMBEDDED P2P ENGINE: the device itself downloads the torrent (#171, F10).
//
// It is nuvio-engine (github.com/NuvioMedia/nuvio-engine, GPL-3.0, commit
// 02938d7 = 0.1.3, plus tools/p2p-motor/janela-334.patch = API 4, streaming window):
// libtorrent 2.0.12 underneath, piece scheduling by the position the player asks for,
// and an HTTP server with Range on 127.0.0.1 (free port). The player (Media3 on Android,
// uMS on LG, Tizen.Multimedia on the .tpk) plays the local URL like any direct link.
//
// It only enters the binary with -DNV_P2P_MOTOR and the engine libraries linked
// (tools/p2p-motor/). Without that, p2pmotor_disponivel() is 0 and P2P goes through the
// Stremio server on the network (p2p.c), as before. It does not exist in the .wgt: the
// browser does not open TCP/UDP sockets.
//
// CONCURRENCY (PLAN F10). A short lock guards the state; NO wait (metadata, proof of the
// first bytes, statvfs, create/destroy of the engine, disk sum) happens while holding it.
//   - p2pmotor_cancelar() only bumps a generation: the request in progress checks the
//     generation on every loop (<= 20 ms) and exits with P2P_ERR_CANCELADO.
//   - Engine events are matched by request_id/torrent_id: the ADDED/METADATA/PREPARED of an
//     old request is discarded (counted in the log).
//   - Hard disk cap (min(P2PM_DURO_MAX_MB, half of the free space at startup)) and RAM cap
//     (P2PM_RAM_DURO_MB over the engine's in-memory cache), checked by the WATCHDOG, its own
//     thread every P2PM_VIGIA_MS. If exceeded: the engine stops and p2pmotor_motivo_parada()
//     says why (the screen thread only reads an atomic).
//   - statvfs that fails = refusal (P2P_ERR_DISCO), at startup and in the watchdog.
//   - #334, WINDOW: a file larger than the hard cap no longer stops in the middle. The engine
//     gets window = hard cap - P2PM_JANELA_FOLGA_MB and, for a file larger than it, erases from
//     disk the pieces already played (and the ones far ahead after a backward seek); going back
//     to an erased stretch downloads it again. A file that fits: same as before. Window smaller
//     than P2PM_JANELA_MIN_MB with a file larger than the cap: refused BEFORE playing, with the
//     numbers (P2P_ERR_SEM_ESPACO + p2pmotor_arquivo_atual).
//   - Stop: the destroy runs on a detached thread, only after every user of the engine (request,
//     watchdog) has released the reference; the cache folder is deleted only AFTER the destroy
//     (libtorrent writers stopped).
//   - App exit: cancels and waits for the destroy for up to P2PM_SAIDA_MS. If it did not finish:
//     the folder stays, and the next startup (with no live engine) deletes it.
#ifndef NV_P2PMOTOR_H
#define NV_P2PMOTOR_H

#include <stddef.h>
#include <stdint.h>

#ifndef P2PM_DISCO_MB      // SOFT cap of the engine (disk_cache_capacity); never > 1/4 of the free space
#ifdef NV_ANDROID
#define P2PM_DISCO_MB 28
#else
#define P2PM_DISCO_MB 512
#endif
#endif
#ifndef P2PM_DURO_MAX_MB   // ABSOLUTE HARD cap of the folder; never > 1/2 of the free space at startup
#ifdef NV_ANDROID
#define P2PM_DURO_MAX_MB 192 // 160 MiB streaming window plus 32 MiB headroom
#else
#define P2PM_DURO_MAX_MB 1536
#endif
#endif
#define P2PM_LIVRE_MIN_MB 256   // less free than this at startup: refused
#define P2PM_RESERVA_MB   512   // FIXED limit (Ajustes): leaves at least this free on the TV (#334)
#define P2PM_LIVRE_PISO_MB 128  // vigia: o livre caiu abaixo disto (outro app): para
#ifndef P2PM_JANELA_MIN_MB      // #334: smallest window that plays a 4K (read-ahead + head/tail)
#define P2PM_JANELA_MIN_MB 160
#endif
#define P2PM_JANELA_FOLGA_MB 32 // #334: janela = teto duro menos isto (resume, pecas de borda)
#define P2PM_RAM_MB       16    // cache em memoria do motor
#define P2PM_RAM_DURO_MB  32    // vigia: memory_cache_used acima disto: para
#define P2PM_VIGIA_MS     2000
#define P2PM_SAIDA_MS     1500

// 1 when this build has the engine (does not say whether it has already started).
int p2pmotor_disponivel(void);
// "0.1.3 / libtorrent 2.0.12.0", or "" with no engine.
const char *p2pmotor_versao(void);
// Why there is no engine in this build ("" when there is one). Only for the log.
const char *p2pmotor_motivo_indisponivel(void);

// "Testar" in Ajustes, OUTSIDE the screen thread (it does statvfs): version and the disk cap the
// engine would have now. P2P_OK, P2P_ERR_DISCO or P2P_ERR_SEM_ESPACO.
int p2pmotor_resumo(char *detalhe, unsigned n);
// Hard cap (MB) measured at the last summary/startup; 0 with no measurement.
unsigned p2pmotor_teto_mb(void);

// SPACE LIMIT (#334, "Limite de espaço do P2P" in Ajustes). escolhaMb 0 = Automatic (the usual one:
// min(P2PM_DURO_MAX_MB, half of the free space)); > 0 = the person asked for up to that much, limited
// to the free space minus P2PM_RESERVA_MB and never below Automatic. Applies at the next engine
// startup. Any thread.
void p2pmotor_definir_limite_mb(unsigned mb);
// #205: 1 = try cache on a USB pendrive (falls back to internal if there is none or it fails).
void p2pmotor_definir_usb(int usar);
// 1 if a writable pendrive is available now: Ajustes greys out the "Pendrive USB" option with this.
// The answer is cached for about 2 s; the probe does not create or delete anything on the volume.
int p2pmotor_usb_presente(void);
// Most actionable rejection from the last scan; NONE after success. No I/O.
typedef enum {
  P2PM_USB_NONE, P2PM_USB_NO_BASE, P2PM_USB_NOT_MOUNT, P2PM_USB_ALREADY_SEEN,
  P2PM_USB_TIMEOUT, P2PM_USB_DATA_DIR, P2PM_USB_IO, P2PM_USB_READONLY,
  P2PM_USB_DISABLED
} P2pmUsbMotivo;
P2pmUsbMotivo p2pmotor_usb_motivo(void);
// Everything the USB cache modal draws. estado: 0 no drive, 1 found (emUso = the
// cache goes there), 2 found but rejected (motivo says why). Sizes in bytes;
// cache/limite/gravavel/emUso only for estado 1. Cached ~2 s, never writes.
typedef struct {
  int estado, emUso, gravavel, fat;
  P2pmUsbMotivo motivo;
  char nome[64], caminho[256], fs[32];
  uint64_t total, livre, cache, limite;
} P2pmUsbInfo;
void p2pmotor_usb_info(P2pmUsbInfo *o);
// A conta acima, pura (testes).
uint64_t p2pmotor_teto_duro(uint64_t livre, unsigned escolhaMb);
// #334: streaming window the engine gets for a hard cap (0 = no window), and whether a file of `tam`
// bytes plays with that cap (1) or is refused before playing (0: larger than the cap and the window
// below P2PM_JANELA_MIN_MB).
uint64_t p2pmotor_janela(uint64_t duro);
int p2pmotor_cabe(uint64_t tam, uint64_t duro);
// Size of the last request's file, the hard cap and the free space when the engine started (0 = unknown).
// So the screen can explain the stop for lack of space.
void p2pmotor_arquivo_atual(uint64_t *tam, uint64_t *teto, uint64_t *livre);
// App startup: deletes the engine folder left over from a session that fell (TV switched off with a
// film playing), on a detached thread, without opening the engine. Call after settings load: USB discovery
// runs on that worker only when P2P is enabled.
// A request that arrives during the cleanup waits for it.
void p2pmotor_limpar_sobra(void);

// BLOCKS (own thread). Starts the engine if needed, registers the magnet (with the addon's trackers),
// waits for the metadata (P2P_PRAZO_METADADOS), picks the file (p2p_escolher_lista), prepares the stream,
// proves the first bytes and writes the local URL into `url`. Returns a P2pErro. One request at a time:
// another one in progress returns P2P_ERR_OCUPADO.
int p2pmotor_resolver(const char *hash, int fileIdx, const char *fontes,
                      int temporada, int episodio, char *url, unsigned n);

// Any thread, never blocks: the request in progress exits with P2P_ERR_CANCELADO.
void p2pmotor_cancelar(void);

// 1 when `url` is from the engine's local server (the source list does not keep that url: it dies with the stream).
int p2pmotor_e_url(const char *url);

// 1 with the engine up (or starting/stopping).
int p2pmotor_ativo(void);
// Cancels and stops on a detached thread (the libtorrent destroy takes seconds). The screen thread can call
// it every frame: it only takes the short lock.
void p2pmotor_parar_fundo(void);
// Same, but waits for the end (tests, test port). Do not use it on the screen thread.
void p2pmotor_parar(void);
// Saida do app (ver acima).
void p2pmotor_saida(void);

// Reason for the last stop by the watchdog (P2P_ERR_SEM_ESPACO/DISCO/RAM), then cleared; 0 when there is none.
// Screen thread, every frame: an atomic.
int p2pmotor_motivo_parada(void);

// Budget and usage, so the screen tells the truth. Copy under the short lock; the numbers are those of the
// watchdog's last loop (does no I/O).
typedef struct {
  int ativo;
  uint64_t disco_teto, disco_duro, disco_usado, livre;
  uint64_t ram_teto, ram_duro, ram_usada;
  uint64_t baixando_bps;
  unsigned pares;
} P2pmEstado;
void p2pmotor_estado(P2pmEstado *e);

// Test port (main.c, "p2p:<hash>"): holds the engine up with no player open, so app.c does not stop it. 0 releases it.
void p2pmotor_segurar(int s);
int p2pmotor_segurado(void);

// ------------------------------------------------------------ boundary
// The real engine (p2pmotor_motor.c, only with -DNV_P2P_MOTOR) and the tests (fake engine) enter through
// this table. No C++ crosses it: only C types.
enum {
  P2PM_EV_OUTRO = 0, P2PM_EV_ADDED, P2PM_EV_META, P2PM_EV_ERRO,
  P2PM_EV_PREPARADO, P2PM_EV_REMOVIDO, P2PM_EV_PARADO
};
typedef struct {
  int tipo;
  uint64_t rid;
  char tid[65], sid[65], url[512], msg[256];
} P2pmEvento;
typedef struct {
  const char *dados, *cache;
  uint64_t ram, disco, upload_bps;
  uint64_t janela;           // #334: streaming_window_bytes (0 = arquivo inteiro)
} P2pmConfig;
typedef struct {
  uint64_t ram_usada, disco_motor, baixando_bps;
  uint64_t baixado;          // torrent bytes received since the engine started
  unsigned pares;
  uint64_t janela_apagado;   // #334: bytes already erased by the window
  uint64_t janela_rebaixadas;// pecas apagadas e baixadas de novo (seek para tras)
  int janela_sem_suporte;    // the file system does not punch holes: only the cap counts
} P2pmStats;
typedef struct {
  const char *(*versao)(void);
  int  (*criar)(const P2pmConfig *c, void **motor);          // 0 ok
  void (*destruir)(void *motor);                              // pode levar segundos
  int  (*add_magnet)(void *motor, const char *magnet, uint64_t *rid);
  int  (*poll)(void *motor, P2pmEvento *ev);                  // 1 evento, 0 nenhum
  int  (*qtd_arquivos)(void *motor, const char *tid, size_t *n);
  int  (*arquivo)(void *motor, const char *tid, size_t i, char *path, unsigned np,
                  uint64_t *tam);
  int  (*preparar)(void *motor, const char *tid, uint32_t idx, uint64_t *rid);
  void (*parar_stream)(void *motor, const char *sid);
  void (*remover)(void *motor, const char *tid);
  int  (*stats)(void *motor, P2pmStats *s);
} P2pmOps;
// NULL without -DNV_P2P_MOTOR (or, in the .tpk, without libnuvio_engine.so in the package).
const P2pmOps *p2pmotor_ops_reais(void);
// Why the dynamic engine (.tpk) did not load; "" if it loaded or is static.
const char *p2pmotor_motor_erro(void);

// Testes: troca motor, statvfs, prova de bytes e pasta raiz. NULL mantem o
// atual. vigia_ms 0 mantem. Chamar sem motor de pe.
typedef int (*P2pmLivreFn)(const char *pasta, uint64_t *livre);      // 0 ok
typedef int (*P2pmSondaFn)(const char *url, int (*parar)(void *), void *u); // 1 ok, 0 sem bytes, -1 HTTP erro
void p2pmotor_teste_injetar(const P2pmOps *ops, P2pmLivreFn livre, P2pmSondaFn sonda,
                            const char *raiz, unsigned vigia_ms);
void p2pmotor_teste_usb_base(const char *base);
// Tizen: troca /opt/media por `dir` e devolve as raizes candidatas (uma por linha).
unsigned p2pmotor_teste_usb_tizen(const char *dir, char *out, unsigned nout);
// #205: list (one per line, line 0 = primary volume, ignored) in place of getExternalFilesDirs, and a file
// in the /proc/mounts format for the file system type.
void p2pmotor_teste_usb_android(const char *lista, const char *mounts);
// Quantos eventos velhos (de outro pedido) foram descartados desde o inicio.
unsigned p2pmotor_teste_descartados(void);
#endif
