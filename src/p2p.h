// P2P EXPERIMENTAL: play a torrent (infoHash + fileIdx) WITHOUT a debrid account, through
// a Stremio streaming server (server.js, port 11470) that the person runs on the local
// network (PC, NAS, Docker: `stremio/server`).
//
// See docs/P2P-EXPERIMENTAL.md for the comparison with the other routes (embedded engine,
// direct debrid) and why this one was chosen.
//
// THE TV DOES NOT DOWNLOAD ANY TORRENT. It talks HTTP with the server, which speaks
// BitTorrent, and then plays its Range proxy:
//
//   1. GET  <base>/settings                 -> is it really a Stremio server?
//   2. POST <base>/<hash>/create            -> registers the torrent (with the addon's
//                                              trackers) and returns the file list when
//                                              the metadata arrives
//   3. GET  <base>/<hash>/<fileIdx>         -> the video, with Range
//
// ALL MEASURED against stremio/server 4.21.2 in Docker, with Big Buck Bunny
// (dd8255ecdc7c...): create returns 200 with "files" in seconds, the GET with Range
// answers 206, fileIdx -1 picks the largest file. A hash WITHOUT peers never answers
// (130 s without a single line of response): the deadline has to be the client's, and
// that is why P2P_ERR_SEM_PEERS exists.
//
// OFF by default. When on, only one thing changes: a torrent without a url is no longer
// discarded and can be CHOSEN BY HAND in the sources sheet. The automatic path never
// touches P2P: a torrent without peers keeps the TV stuck.
#ifndef NV_P2P_H
#define NV_P2P_H

typedef enum {
  P2P_OK = 0,
  P2P_ERR_DESLIGADO,     // setting off or no address
  P2P_ERR_HASH,          // infoHash that is not a 40-character hexadecimal
  P2P_ERR_SERVIDOR,      // the server did not answer (offline, wrong IP)
  P2P_ERR_NAO_STREMIO,   // it answered, but it is not a Stremio server
  P2P_ERR_SEM_PEERS,     // metadata or first bytes did not arrive in time
  P2P_ERR_SEM_VIDEO,     // the torrent has no video file
  P2P_ERR_RECUSOU,       // o servidor respondeu erro (5xx / 4xx)
  P2P_ERR_MOTOR,         // motor embutido (p2pmotor.h) nao subiu (libtorrent recusou)
  P2P_ERR_SEM_ESPACO,    // motor embutido: pouco livre (< 256 MB), ENOSPC ou teto duro
  P2P_ERR_DISCO,         // motor embutido: statvfs falhou -> recusa (conservador)
  P2P_ERR_RAM,           // motor embutido: cache em RAM passou do teto duro
  P2P_ERR_CANCELADO,     // pedido cancelado (outra escolha, player fechado, perfil)
  P2P_ERR_OCUPADO        // another request to the engine still in progress

} P2pErro;

// Deadlines in seconds. Metadata of a torrent with peers arrives in 1 to 5 s; 30
// covers a small swarm without leaving the TV stuck. The first bytes include connecting
// to peers and downloading the first piece (a few MB on a poorly seeded torrent).
#define P2P_PRAZO_TESTE     6
#define P2P_PRAZO_METADADOS 30
#define P2P_PRAZO_BYTES     25

// Normalizes what the person typed: "192.168.1.5", "192.168.1.5:11470",
// "http://nas.local:11470/". Without a scheme it becomes http://; without a port it
// becomes 11470; no slash at the end. Only http/https and only [A-Za-z0-9.-:[]] in the
// host (IPv6 in brackets). 1 if valid (in `out`), 0 if not. Empty text is NOT valid.
int p2p_normalizar_url(const char *entrada, char *out, unsigned n);

// On AND (with a valid address OR with the embedded engine in this build): the only
// question the rest of the app asks. A filled address wins over the engine: whoever
// configured a server on the network wants the TV to download nothing.
int p2p_ativo(void);
// 1 when P2P is on and goes through the embedded engine (no address, with engine).
int p2p_usa_motor(void);

// 40 caracteres hexadecimais.
int p2p_hash_valido(const char *hash);

// Body of POST /<hash>/create. `fontes` are the entries of the stream's "sources" field,
// one per line ("tracker:udp://..." / "dht:<hash>"); NULL/empty is fine.
// The torrent's own "dht:<hash>" is always appended. Returns the size, 0 if it did not fit.
int p2p_corpo_criar(const char *hash, const char *fontes, char *out, unsigned n);

// Picks the video file inside the JSON of create/stats.json ("files":
// [{"path","name","length","offset"}]). Order: the addon's fileIdx if it is a video >
// SxxEyy (season/episode from debrid_episodio) > largest video.
// Returns the index in the torrent (0..) or -1 if there is no video.
int p2p_escolher_arquivo(const char *json, int fileIdx, int temporada, int episodio);

// A mesma escolha sobre listas soltas (motor embutido): `nomes[i]` com pasta,
// `tam[i]` em bytes; nome NULL/vazio e pulado.
int p2p_escolher_lista(const char *const *nomes, const double *tam, int n,
                       int fileIdx, int temporada, int episodio);

// magnet:?xt=urn:btih:<hash>&tr=... with the "tracker:" entries of `fontes` (one per
// line, as in p2p_corpo_criar) percent-encoded, plus public fallback trackers when the
// addon sent none. 1 if it fit.
int p2p_magnet(const char *hash, const char *fontes, char *out, unsigned n);

// <base>/<hash>/<idx>, hash em minusculas. 1 se coube.
int p2p_url_reproducao(const char *base, const char *hash, int idx, char *out, unsigned n);

// BLOCKS (its own thread). Runs steps 1 to 3 and returns P2P_OK with `url` ready, or
// the reason. The reason is also kept in p2p_ultimo_erro().
int p2p_resolver(const char *hash, int fileIdx, const char *fontes,
                 char *url, unsigned n);
int p2p_ultimo_erro(void);

// "Test connection" in the Settings: step 1 alone. `detalhe` receives the server version
// when P2P_OK ("4.21.2").
int p2p_testar(char *detalhe, unsigned n);
#endif
