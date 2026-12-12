// THROUGHPUT TEST: the ACCOUNT, with no network, no SDL and no file.
//
// The owner's request: "measure the speed of the streams and add-ons so that we can say the maximum and optimal size of the titles to
// play without stopping". The measurement itself (downloading a stretch from real sources and counting bytes per second) lives in
// rede.c (rede_medir_vazao) and in diagnostico.c; here stays only what turns the samples per second into "up to 12 GB per 2 h film",
// so that tests/vazao.sh can pin the rule down without a device.
//
// THE RULE, and why each number:
//   - OPTIMAL = p20 x 0.75. The p20 is the typical "bad second" of the connection: 80% of the measured seconds were faster than it. A
//     file whose average rate fits in 75% of that plays without stopping even when the network drops to the common worst stretch: the
//     25% margin is what a scene's peak bitrate (a remux reaches 2x the average) eats before the buffer empties.
//   - MAXIMUM = median x 0.9. It fits the typical speed, but on the bad stretches the buffer empties and the player may pause to load.
//   - GB = Mbps x seconds / 8 / 1000 (decimal GB, which is how add-ons and debrid services write the file size). A 2 h film = 7200 s;
//     a 45 min episode = 2700 s.
#ifndef NV_VAZAO_H
#define NV_VAZAO_H
#include <stddef.h>

// Amostras por fonte (1 por segundo) e no total (3 fontes).
#define VAZAO_SEG_MAX     16
#define VAZAO_FONTES_MAX  3
#define VAZAO_AMOSTRAS_MAX (VAZAO_SEG_MAX * VAZAO_FONTES_MAX)

#define VAZAO_FILME_S    7200   // 2 h
#define VAZAO_EPISODIO_S 2700   // 45 min

typedef struct {
  int n;            // amostras usadas
  int medianaKbps;
  int p20Kbps;
  int otimoKbps;    // p20 x 0,75
  int maximoKbps;   // mediana x 0,9
} VazaoResumo;

// Median and p20 (nearest position: the value at position ceil(0.2 n) of the sorted list) of the samples in kbps. Negative samples are
// ignored; zero COUNTS: a second with no byte at all is exactly the bad stretch the optimal figure must see. Returns 0 (and zeroes `r`)
// with no valid sample.
int vazao_resumir(const int *kbps, int n, VazaoResumo *r);

// GB decimais de `kbps` sustentados por `segundos`.
double vazao_gb(int kbps, int segundos);

// "38" / "4.5" / "0.8": one decimal below 10, integer from there up. `sep` is the language's decimal separator (',' or '.').
void vazao_fmt_mbps(char *dst, size_t n, int kbps, char sep);
void vazao_fmt_gb(char *dst, size_t n, double gb, char sep);

// A WARNING address and not content, the same criterion as the source check (streams.c) plus the error clips that the player discards
// by duration: the AIOStreams/ElfHosted slate, Debridio's downloading.mp4 and the clips by error code from static.debridio.com. Measuring
// one of these would measure the warning server, not the source.
int vazao_url_aviso(const char *url);

// "https://a.b:443" from "https://a.b:443/x?y": the key of "different hosts". Only the scheme and the host; the path (where the debrid
// key goes) never leaves here. Returns 0 without "://".
int vazao_host(const char *url, char *dst, size_t n);

// One-line hint for the ideal rate, in Portuguese (the screen goes through i18n).
const char *vazao_dica(int otimoKbps);


// ---------------------------------------------------------------------------
// FULL CYCLE AND "PER ADD-ON": the rule, with no network.
//
// The quick test measures up to 3 sources from different hosts. The owner asked whether it "only tests 3 sources" and asked for a mode that
// tests ALL of them (or one per add-on) to compare. What lives here is what can be pinned down without a device: which sources go in, in
// what order, one at a time, with cancellation and a time budget, and how the result becomes a ranking and a "plays or does not play"
// for the source's bitrate. Whoever really downloads (rede_medir_vazao) comes in through the `medir` callback.
//
// ONE AT A TIME, always: measuring two together splits the bandwidth and measures the split, and many debrid providers limit the
// simultaneous connections per account.
#define VAZ_CICLO_MAX        40      // fontes medidas num ciclo completo
#ifndef VAZ_CICLO_JANELA_S
#define VAZ_CICLO_JANELA_S   5       // corpo por fonte (o rapido usa 8 s)
#endif
#define VAZ_CICLO_ESPERA_MS  6000UL  // deadline for the 1st byte of each source
#define VAZ_CICLO_ORCAMENTO_MS (8UL * 60UL * 1000UL)
#define VAZ_CICLO_DEBRID_MAX 16      // fontes "nao testada (debrid)" listadas
#define VAZ_CICLO_LISTA_MAX  (VAZ_CICLO_MAX + VAZ_CICLO_DEBRID_MAX)

typedef enum { VCM_RAPIDO = 0, VCM_COMPLETO, VCM_ADDON } VazCicloModo;

// What happened to a source. VS_DEBRID = it would require the debrid to resolve or to download the file (torrent with no link, "out of
// cache"): it is not played.
typedef enum {
  VS_PENDENTE = 0, VS_OK, VS_FALHOU, VS_AVISO, VS_HOST_REPETIDO, VS_DEBRID
} VazSit;

typedef enum { VSU_SEM_REF = 0, VSU_OK, VSU_JUSTO, VSU_NAO } VazSuf;

// A candidate, without the link: only what the selection needs.
typedef struct {
  int addon;              // index of the add-on it came from
  unsigned long chave;    // vazao_chave of the link; 0 = no deduplication
  unsigned char medivel;  // 0 = exige o debrid (nao entra)
} VazItem;

typedef struct {
  int candidatas;   // itens recebidos
  int debrid;       // fora por exigir o debrid
  int duplicadas;   // fora por repetirem o link de outra
  int foraDoLimite; // measurable ones that passed the ceiling
  int fila;         // quantas entraram
} VazSelecao;

// Chooses and ORDERS who will be measured. `it` comes in the automatic source's order.
//   VCM_RAPIDO   all the measurable ones in order (the caller stops after the 3 from different hosts: the host is only known after resolving
//                the link);
//   VCM_COMPLETO alternating between the add-ons (1st of each, 2nd of each...), so the `cap` ceiling does not leave the last add-on
//                with none;
//   VCM_ADDON    the best of each add-on, in the add-ons' order.
// `fila` receives indices of `it` (capacity `cap`); returns how many.
int vazao_selecionar(VazCicloModo modo, const VazItem *it, int n, int cap,
                     int *fila, VazSelecao *s);

// Hash (FNV-1a) of the link, to recognise the same link twice without storing or printing the link.
unsigned long vazao_chave(const char *url);

// Public host of a link for the SCREEN and the REPORT: only "host[:port]", no scheme, no user:password@, no path, query or fragment: the
// debrid key goes in the path. Returns 0 (dst empty) without "://".
int vazao_host_publico(const char *url, char *dst, size_t n);

// THE SCHEDULER. Walks `fila` ONE source at a time, calling ops->medir, which returns the VazSit and stores the result wherever it wants.
typedef struct {
  int (*medir)(int indice, void *u);          // -> VazSit
  int (*cancelado)(void *u);                  // != 0: para agora
  unsigned long (*agora)(void *u);            // ms
  void (*passo)(void *u, int feitos, int total);  // after each source
  void *u;
} VazOps;

typedef struct {
  int maxMedidas;            // 0 = all; the quick one stops after 3
  int maxTentativas;         // 0 = sem teto; o rapido tenta ate 6
  unsigned long orcamentoMs; // 0 = sem orcamento
  int orcamentoAposMedida;   // 1 = only valid after the 1st measurement (the quick one)
} VazPlano;

typedef struct {
  int tentadas, medidas, falhas, hostRepetido, restantes;
  int cancelado, semTempo;
} VazAgenda;

void vazao_agendar(const VazPlano *pl, const int *fila, int n, const VazOps *ops,
                   VazAgenda *out);

// Bitrate that the source asks for, in kbps: the file's (size / duration) when the name carries the size; otherwise a typical value for the
// height (4K ~25 Mbps, 1440p 16, 1080p 8, 720p 4, below that 2.5). 0 = no hint at all.
int vazao_necessario_kbps(int altura, long tamanhoMB, int duracaoS);

// Compares with what the source DELIVERED (the same rule as the quick test): the optimal (p20 x 0.75) covers the bitrate -> plays without
// stopping; only the maximum (median x 0.9) covers it -> may pause; none -> insufficient. No bitrate: VSU_SEM_REF.
VazSuf vazao_suficiencia(const VazaoResumo *r, int necessarioKbps);

// One source measurement for the ranking.
typedef struct {
  int addon;
  int sit;                 // VazSit
  int altura, dv;
  long tamanhoMB;
  char nome[64];           // rotulo da fonte
  char host[96];           // vazao_host_publico do link FINAL
  int esperaMs;            // from the request to the 1st byte
  int http;
  VazaoResumo r;
  int necessarioKbps;
  int suf;                 // VazSuf
} VazCicloRes;

// Display order: by throughput (median) descending, ties broken by the shorter wait; then the ones that failed; finally the debrid ones.
// Stable.
void vazao_ordenar(const VazCicloRes *r, int n, int *ordem);

// Median of the medians of the add-on's VS_OK sources; *usadas = how many. 0 if there are none.
int vazao_mediana_addon(const VazCicloRes *r, int n, int addon, int *usadas);

#endif
