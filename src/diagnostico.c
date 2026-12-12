// On-demand diagnostic of the addons and of the artwork path, and the OPTIMIZER that
// applies a profile only after proving it does not make things worse.
//
// This module measures what is under Nuvio's control and makes it clear when a defect
// is in the external server. No full URL, token or personal title goes into the report sent.
//
// THE FLOW, in the order it happens:
//   1. diagnostic thread: manifests, catalogs, video sources and the assets
//      of the manifests (as it always was);
//   2. diagnostic thread: EACH ARTWORK SOURCE the app knows how to use for background and
//      logo (catalog, Metahub, TMDB via /find, Trakt via /search/imdb, logo),
//      on the same sample of up to 3 titles: resolution, download, bytes, size;
//   3. drawing thread: the artwork sample through the TEXTURE CACHE, three times:
//      cold (fills the disk), BEFORE (current profile, warm disk) and AFTER (the
//      candidate applied, the same sample forgotten and requested again). It is the drawing
//      thread because tex_obter and tex_esquecer touch GL textures;
//   4. comparison (ptv_decidir): worse -> the previous one comes back ON ITS OWN and the screen
//      says why; within the noise (no gain beyond the margin) -> the previous one
//      also comes back, `mantido_ruido`; measured gain -> the profile stays and goes
//      to disk;
//   5. diagnostic thread: report and send.
//
// THE SPEED TEST ("Teste de velocidade", its own button) runs ALONE,
// on another thread and with state outside `d`: the time of each addon's sources endpoint and 8 s of body
// from up to 3 real sources on different hosts, counted and discarded; the figure that becomes "up to X GB per movie"
// lives in vazao.c. When it ran, the NUMBERS go into the report (vazao* keys), never url or host.
// Two extra modes, chosen from the result of the quick one when there are more than 3
// sources: the FULL CYCLE (all of them, up to 40, one at a time, 5 s each) and the
// PER ADD-ON (the best of each add-on). In these the report carries the public host of
// each source (vazao_host_publico), never the link. The rule lives in vazao.c.
//
// THE HIGHLIGHT SOURCE (user setting) NEVER CHANGES BY ITSELF: the per-source measurement
// becomes a PROPOSAL written on screen, and only the "Aplicar sugestao" button
// changes the setting, with the same retest and the same automatic rollback.
#include "diagnostico.h"
#include "addons.h"
#include "artehero.h"
#include "artereserva.h"
#include "catalogo.h"
#include "avisos.h"
#include "dados.h"
#include "gfx.h"
#include "idioma.h"
#include "ajustes.h"
#include "layout.h"
#include "teclavoltar.h"
#include "perfiltv.h"
#include "rede.h"
#include "redemarca.h"
#include "streamfitdiag.h"
#include "player.h"
#include "fonteauto.h"
#include "streams.h"
#include "vazao.h"
#include "tex_cache.h"
#include "text.h"
#include "js.h"
#include "ponteiro.h"
#include "rolagemtoque.h"
#include "telefoneui.h"
#include "telefonecartao.h"
#include "plrui.h"
#include <stdatomic.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif
#ifndef NV_DIAG_AUTO_OPT
/* ON since 22/09/2026. It stayed off while there was no retest: applying
 * a profile without comparing was inventing a gain. Now the candidate only stays if the
 * SAME sample, measured before and after through the texture cache, did not get worse; if it
 * got worse, the previous one comes back on its own (concluirComparacao). -DNV_DIAG_AUTO_OPT=0
 * goes back to the report-only mode for a measurement build. */
#define NV_DIAG_AUTO_OPT 1
#endif

#define DIAG_MAX_ADDONS 32
#define DIAG_MAX_ASSETS 12
#define DIAG_TIMEOUT_S  6
#define DIAG_SESSAO_MS (8u * 60u * 1000u)
#define DIAG_MANIFEST_MAX (512L * 1024L)
#define DIAG_STREAM_MAX   (1024L * 1024L)
#define DIAG_ASSET_MAX    (12L * 1024L * 1024L)
// Sample: 3 titles (the same as the video sources) and up to 10 artworks through the cache.
#define DIAG_MAX_TITULOS 3
#define DIAG_MAX_ARTES   10
// Width of the poster requested in the sample: that of the portrait card on the home (212 dp) with the
// decode margin. The exact number does not matter; what matters is that it is the SAME in all the passes.
#define DIAG_LARG_CARTAZ 240.0f
// Deadline for ONE pass through the cache. 12 s covers 10 artworks with a warm disk
// even on the Samsung (1280 background decoded in ~1.5 s, measured on 17/09); anything beyond that
// counts as a failure of the pass, it does not hang the diagnostic.
#define DIAG_PASSE_PRAZO_MS 12000u
// If the screen leaves the scene in the middle of the passes (the side bar opens over it),
// the diagnostic thread gives up after 90 s and undoes the experiment on its own.
#define DIAG_PASSES_MAX_MS 90000u

typedef enum {
  DR_UNUSED = 0, DR_OK, DR_DESATIVADO, DR_OFFLINE, DR_AUTH,
  DR_NOT_FOUND, DR_RATE_LIMIT, DR_INVALIDO, DR_VAZIO, DR_SERVIDOR,
  DR_INCOMPATIVEL
} DiagResultado;

// What the automatic application did, for the screen and for the report.
typedef enum {
  DA_NENHUM = 0,
  DA_MANTIDO,          // candidato aplicado, reteste passou na margem (ptv_decidir)
  DA_RESTAURADO_AUTO,  // reteste piorou: o anterior voltou sozinho
  DA_IGUAL,            // the candidate is what already applies
  DA_SEM_AMOSTRA,      // nenhuma arte para comparar
  DA_SEM_CHECKPOINT,   // could not write the checkpoint: nothing applied
  DA_DESLIGADO,        // build com NV_DIAG_AUTO_OPT=0
  DA_CANCELADO,        // Back in the middle: the previous one came back
  DA_RESTAURADO_MANUAL, // a pessoa pediu o anterior
  DA_RUIDO,            // did not get worse, but did not gain beyond the margin: the previous one came back
  DA_SEM_PERFIL,       // perfil aprovado nao gravou: o anterior voltou
  DA_LIMITADO,         // o cache recusou todas as mudancas solicitadas
  DA_ALTERADO,         // escolha local mudou durante a amostra: nao aprovar
  DA_RESTAURADO_SESSAO // runtime restaurado, persistencia recusou a volta
} DiagAplicacao;

// The "Aplicar sugestao" button for the highlight artwork.
typedef enum { DS_NENHUMA = 0, DS_PROPOSTA, DS_TESTANDO, DS_MANTIDA, DS_DESFEITA } DiagSugEstado;

typedef struct {
  char nome[64];
  char host[160];
  char resultado[32];
  int ativo;
  int http;
  int bytes;
  int manifest_ms;
  int catalog_http;
  int catalog_ms;
  int catalog_ok;
  int stream_ms;
  int asset_ms;
  int asset_bytes;
  int catalogo;
  int stream;
  int legenda;
} DiagAddon;

typedef struct {
  char url[512];
  int heroi;
  int feito, ok, ms;
} DiagArte;

typedef struct {
  _Atomic int estado; // 0 parado, 1 rodando, 2 pronto, 3 cancelado, 4 falhou
  _Atomic int fase;   // 1 addons, 2 artwork sources, 3 cold, 4 before, 5 after, 6 send
  _Atomic int total;
  _Atomic int feitos;
  _Atomic int cancelado;
  _Atomic int sondasProntas;   // fio -> desenho: fases 1 e 2 acabaram
  _Atomic int passesProntos;   // desenho -> fio: comparacao decidida
  _Atomic int experimento;     // 0 nenhum, 1 teste, 2 dono desenho, -1 timeout
  _Atomic int enviando;
  _Atomic int sugPronta;       // fio da sugestao terminou a medida
  SDL_Thread *fio, *fioEnvio, *fioSug;
  DiagnosticoModo modo;
  char id[40];
  DiagAddon addon[DIAG_MAX_ADDONS];
  int nAddon;
  int nAssets;
  int imagensOk;
  int imagensFalhas;
  int assetsMs;
  int assetsBytes;
  char assetUrl[DIAG_MAX_ASSETS][512];
  int manifestMs;
  int catalogMs;
  int streamMs;
  int manifestOk;
  int manifestFalhas;
  int catalogOk;
  int catalogFalhas;
  int streamOk;
  int streamFalhas;
  // Sample of titles, COPIED on the drawing thread: artehero returns a static buffer
  // and cat_item changes when the catalog reloads.
  CatItem titulo[DIAG_MAX_TITULOS];
  int nTitulo;
  char fonteUrl[DIAG_MAX_TITULOS][PTV_N_FONTES][512];
  PtvFonte fonte[PTV_N_FONTES];
  // The CARD of each title with the settings in force, and the signature of what each download
  // returned (real url + FNV of the bytes): this is what decides
  // `igual_ao_card` per source (medirFontesDeArte).
  char cardUrl[DIAG_MAX_TITULOS][512];
  char realUrl[DIAG_MAX_TITULOS][PTV_N_FONTES][600];
  unsigned long long hashArte[DIAG_MAX_TITULOS][PTV_N_FONTES];
  long bytesArte[DIAG_MAX_TITULOS][PTV_N_FONTES];
  int fontesMs;
  // Passes pelo cache de texturas.
  DiagArte arte[DIAG_MAX_ARTES];
  int nArte;
  int passe;              // 0 none, 1 cold, 2 before, 3 after
  Uint32 passeIni;
  int passePior;
  long passeDesp0;
  // Arte VISIVEL despejada desde o arranque ate o passe frio: o sinal de falta
  // de memoria que justifica subir o orcamento (ptv_decidir).
  long despSessao;
  PtvMedida medFrio, medAntes, medDepois;
  PtvPerfil perfAntes, perfCand, perfTeste;
  int travadoTeste;
  int autoAntes, autoTeste;   // Automatico anterior e temporario, fora do manual
  int travadoMb;
  char *cfgAntes;         // the approved profile that was valid before (or NULL)
  DiagAplicacao aplicacao;
  const char *motivo;
  // Sugestao de arte do destaque.
  PtvSugestao sug;
  DiagSugEstado sugEstado;
  int sugCalculada;
  int sugFonteAntes, sugDifAntes;
  char sugUrlA[DIAG_MAX_TITULOS][512], sugUrlB[DIAG_MAX_TITULOS][512];
  PtvMedida sugA, sugB;
  const char *sugMotivo;
  int enviado;
  int envioFalhou;
  char registroId[96];
  int intro;
  int botao;
  Uint32 inicioMs;
  int coberturaParcial;
  // The speed test finished AFTER the send: the report was rebuilt
  // with it and the "Enviar de novo" appears (botaoVisivel).
  int vazaoPendente;
  char erro[128];
  char relatorio[20000];
} Diagnostico;

static Diagnostico d;
static int focoModo;
// In the goal choice: 0 = the goal cards, 1 = the speed test button below them (up and down switch).
static int focoLinha;

// ---------------------------------------------------------------------------
// SPEED TEST (vazao.h): its OWN state, outside `d`.
//
// Outside `d` because it runs alone, before or after the diagnostic, and the
// "Testar de novo" of the diagnostic resets the whole of `d`: the throughput result has
// to survive that to enter the report. A single thread, the same pattern as the
// others (atomic state, joined in juntarFios, cancelled by Back); the two tests
// never run at the same time, so one does not measure the network the other is occupying.
#define VAZ_POR_ADDON   3    // candidatas guardadas por addon (teste rapido)
#define VAZ_MAX_CAND    160  // candidatas guardadas (ciclo completo) + as do debrid
#define VAZ_TENTATIVAS  6    // urls tocadas no maximo (resolucao + medida)
// Seconds of body per source. #ifndef only so that tests/vazao.sh can shorten it.
#ifndef VAZ_JANELA_S
#define VAZ_JANELA_S    8
#endif
#define VAZ_TITULOS     2    // 2nd title only if the 1st did not bring a measurable source
#define VAZ_ORCAMENTO_MS 45000u  // passou disso, nao comeca outra fonte
// The Range starts 5 MB INSIDE the file: the start of an MKV/MP4 is the header, and the
// CDN usually serves it from a hot cache: it would measure the cache, not the source.
#define VAZ_INICIO_BYTE (5L * 1024L * 1024L)
// Byte ceiling per source, only against a wrong account: the bytes are discarded
// and none of this stays in memory. 8 s at 1 Gbps is 1 GB.
#define VAZ_TETO_BYTES  (1536LL * 1024LL * 1024LL)

typedef enum {
  VR_OK = 0, VR_SEM_ADDONS, VR_SEM_FONTES, VR_AVISO, VR_RECUSADO,
  VR_SEM_RESPOSTA, VR_NAVEGADOR, VR_CURTO, VR_CANCELADO, VR_N
} VazResultado;

typedef struct {
  int medido;       // 0 = off or no sources in the manifest
  int ms, http, ok;
  int fontes;       // streams na resposta
  int candidatas;   // com link direto medivel guardadas
  int mediveis;     // with a measurable direct link in the response (before the ceiling)
  int debrid;       // which would require the debrid (torrent without a link, outside the cache)
} VazAddon;

typedef struct {
  int kbps[VAZAO_SEG_MAX];
  int n;
  VazaoResumo r;
  int http;
  long long bytes;
  unsigned long ms;
} VazFonte;

// Link and headers on the heap (and not char[4096] x 160): the debrid source has a link
// of up to 4096 and the cycle keeps dozens. `medivel` 0 = requires the debrid: it stays only to
// be LISTED ("not tested (debrid)"), without a link.
typedef struct {
  char *url, *cab;
  long pontos;
  unsigned char acima, medivel;
  int addon, altura, dv;
  long tamanhoMB;
  char nome[64];
} VazCand;

typedef struct {
  _Atomic int estado;     // 0 parado, 1 rodando, 2 pronto, 3 cancelado
  _Atomic int fase;       // 1 add-ons, 2 fontes
  _Atomic int total, feitos, cancelado;
  _Atomic int nFonte;     // thread -> drawing: fonte[k] already written for k < nFonte
  SDL_Thread *fio;
  int aberto;             // the screen shows the test in place of the diagnostic
  int modo;               // FONTEAUTO_*, lido no fio de desenho
  uint64_t rede;          // trustworthy network epoch captured on UI thread
  char titulo[VAZ_TITULOS][64];
  int nTitulo;
  VazAddon addon[DIAG_MAX_ADDONS];
  int nAddon;
  VazCand cand[VAZ_MAX_CAND];
  int nCand;
  VazFonte fonte[VAZAO_FONTES_MAX];
  // FULL CYCLE / PER ADD-ON. `cic[k]` is written for k < nCic (the thread writes, then publishes nCic: the drawing reads it without locking). The mode of the test that
  // ran is kept in `ciclo`; VCM_RAPIDO leaves all of this zeroed.
  VazCicloModo ciclo;
  VazCicloRes cic[VAZ_CICLO_LISTA_MAX];
  _Atomic int nCic;
  int mediveisTotal;      // sources with a direct link, summed across the add-ons
  int debridTotal;        // fontes que exigiriam o debrid
  VazSelecao sel;
  VazAgenda agenda;
  int nFila;
  int rolagem;            // first line of the ranking on screen
  int botao;              // botao focado no resultado (0 = testar de novo)
  int tentadas;
  int falhas[VR_N];
  int amostra[VAZAO_AMOSTRAS_MAX];
  int nAmostra;
  VazaoResumo resumo;
  VazResultado resultado;
  Uint32 inicioMs, fonteIniMs;
} Vazao;

static Vazao vz;
static int sairTela;
// THE SETTINGS SHORTCUT (Ajustes › Diagnóstico › Teste de velocidade). `pedido`
// is the message from diagnostico_abrir_velocidade to the diagnostico_iniciar that
// comes right after; `soVelocidade` is the screen opened ONLY for the test: no
// presentation, no goal choice, and Back from the result leaves the screen
// instead of falling into a choice the person never saw.
static int velocidadePedida, soVelocidade;
static int introGlobal;
static int introDecidido;
#ifdef NV_TOUCH_UI
static void dgPhoneReiniciar(void);
#endif

static const char *gargaloPrincipal(void);

static int apresentacaoVista(void) {
  char *marca = dados_ler("diagnostico-otimizacao-intro.cfg");
  int vista = marca != NULL;
  free(marca);
  return vista;
}

static int sessaoExpirada(void) {
  return d.inicioMs && SDL_GetTicks() - d.inicioMs >= DIAG_SESSAO_MS;
}

static RedeControle controleDiagnostico(long maxBytes) {
  RedeControle c;
  c.max_bytes = maxBytes;
  c.cancelado = (volatile int *)&d.cancelado;
  return c;
}

// NO dados_fs_travar AROUND dados_gravar/ler/apagar: each one already locks
// internally, and the Tizen lock is not recursive. Both together on the drawing thread
// froze the Samsung at the OK of the presentation (issue #113, 1.4.2); on the
// LG the lock is empty and nothing showed. tests/diagnostico.sh turns the real lock on.
static void marcarApresentacaoVista(void) {
  dados_gravar("diagnostico-otimizacao-intro.cfg", "versao=1\n");
}

static void campoSeguro(char *dst, size_t cap, const char *src) {
  size_t n = 0;
  if (!dst || !cap) return;
  if (!src) src = "";
  while (*src && n + 1 < cap) {
    unsigned char c = (unsigned char)*src++;
    dst[n++] = (c < 0x20 || c == '|' || c == '=' || c == '\n' || c == '\r') ? '_' : (char)c;
  }
  dst[n] = 0;
}

static const char *resultadoNome(DiagResultado r) {
  switch (r) {
    case DR_OK: return "ok";
    case DR_DESATIVADO: return "desativado";
    case DR_OFFLINE: return "sem_resposta";
    case DR_AUTH: return "autenticacao";
    case DR_NOT_FOUND: return "nao_encontrado";
    case DR_RATE_LIMIT: return "limite";
    case DR_INVALIDO: return "invalido";
    case DR_VAZIO: return "vazio";
    case DR_SERVIDOR: return "erro_servidor";
    case DR_INCOMPATIVEL: return "incompativel";
    default: return "desconhecido";
  }
}

static const char *aplicacaoNome(DiagAplicacao a) {
  switch (a) {
    case DA_MANTIDO: return "aplicada";
    case DA_RESTAURADO_AUTO: return "restaurada_auto";
    case DA_IGUAL: return "ja_no_perfil";
    case DA_SEM_AMOSTRA: return "sem_amostra";
    case DA_SEM_CHECKPOINT: return "sem_checkpoint";
    case DA_DESLIGADO: return "padrao_mantido";
    case DA_CANCELADO: return "cancelada";
    case DA_RESTAURADO_MANUAL: return "restaurada_manual";
    case DA_RUIDO: return "mantido_ruido";
    case DA_SEM_PERFIL: return "sem_perfil";
    case DA_LIMITADO: return "limitada";
    case DA_ALTERADO: return "alterada_durante_teste";
    case DA_RESTAURADO_SESSAO: return "restaurada_sessao";
    default: return "sem_acao";
  }
}

static int jsonValido(const char *corpo) {
  const char *fim;
  if (!corpo || (corpo[0] != '{' && corpo[0] != '[')) return 0;
  fim = js_fim(corpo);
  if (!fim || fim == corpo) return 0;
  while (*fim && (unsigned char)*fim <= ' ') fim++;
  return *fim == 0;
}

static DiagResultado classificar(int status, const char *corpo) {
  if (status == 401 || status == 403) return DR_AUTH;
  if (status == 404) return DR_NOT_FOUND;
  if (status == 429) return DR_RATE_LIMIT;
  if (status >= 500) return DR_SERVIDOR;
  if (!corpo) return DR_OFFLINE;
  if (!corpo[0]) return DR_VAZIO;
  if (!jsonValido(corpo)) return DR_INVALIDO;
  return DR_OK;
}

// Title id of the `ordem` sample. Reads the COPY made on the drawing thread: the
// catalog may reload while the diagnostic thread runs.
static const char *amostraTitulo(int ordem) {
  if (d.nTitulo > 0) return d.titulo[ordem % d.nTitulo].imdb;
  return "tt0111161";
}

// THE SOURCES ENDPOINT of addon `i` for the movie `id`, measured. It is the SAME
// request in both tests: the diagnostic only counts time and status (and throws the
// body away); the speed test still takes from it the candidates to measure.
static char *baixarFontesAddon(int i, const char *id, const RedeControle *controle,
                               RedeMedida *medida) {
  char url[NV_ADDON_PEDIDO_MAX];
  // A cut-off request is not sent (addonurl.h): it would measure another URL as if it were the addon.
  if (!nv_addon_pedido_coube(addons_nome(i), nv_addon_url(url, sizeof url, addons_base(i),
                                                      "/stream/movie/%s.json", id), sizeof url)) {
    if (medida) memset(medida, 0, sizeof *medida);
    return NULL;
  }
  return rede_baixar_medido_controle(url, DIAG_TIMEOUT_S, NULL, controle, medida);
}

static int fontesRespondeu(const char *corpo, const RedeMedida *m) {
  return corpo && m->status >= 200 && m->status < 300 && !m->limitado && jsonValido(corpo);
}

static int extrairUrl(const char *json, const char *campo, char *dst, size_t cap) {
  const char *p, *q;
  size_t n;
  if (!json || !campo || !dst || cap < 2) return 0;
  dst[0] = 0;
  p = strstr(json, campo);
  if (!p) return 0;
  p = strchr(p, ':');
  if (!p) return 0;
  p++;
  while (*p == ' ' || *p == '\t') p++;
  if (*p != '"') return 0;
  p++;
  q = p;
  while (*q && *q != '"') {
    if (*q == '\\' && q[1]) q += 2; else q++;
  }
  n = (size_t)(q - p);
  if (!n || n >= cap) return 0;
  memcpy(dst, p, n);
  dst[n] = 0;
  return !strncmp(dst, "http://", 7) || !strncmp(dst, "https://", 8);
}

static void medirAsset(const char *url) {
  Uint32 inicio;
  long n = 0;
  char *corpo;
  RedeMedida medida;
  RedeControle controle = controleDiagnostico(DIAG_ASSET_MAX);
  if (!url || !*url || d.nAssets >= DIAG_MAX_ASSETS || atomic_load(&d.cancelado)) return;
  if (sessaoExpirada()) { d.coberturaParcial = 1; return; }
  snprintf(d.assetUrl[d.nAssets], sizeof d.assetUrl[d.nAssets], "%s", url);
  inicio = SDL_GetTicks();
  corpo = rede_baixar_bin_medido_controle(url, DIAG_TIMEOUT_S, NULL, &controle, &n, &medida);
  d.assetsMs += (int)(SDL_GetTicks() - inicio);
  if (corpo && n > 0) {
    d.imagensOk++;
    d.assetsBytes += (int)(n > 2147483647L ? 2147483647L : n);
  } else if (!medida.cancelado) d.imagensFalhas++;
  d.nAssets++;
  if (medida.cancelado) atomic_store(&d.cancelado, 1);
  free(corpo);
}

// ONE ARTWORK FROM ONE SOURCE: resolution (only a virtual url: TMDB /find or Trakt
// /search/imdb, without cache, which is the cost the tex_cache network thread pays once
// per title) and download, with bytes and the size read from the header.
// Outside the drawing thread: only network and arithmetic.
static int medirUrlArte(const char *url, int *resolveMs, int *downloadMs,
                        long *bytes, int *w, int *h,
                        char *final, size_t nFinal, unsigned long long *hash) {
  char real[600];
  const char *alvo = url;
  Uint32 t0;
  long n = 0;
  char *corpo;
  RedeMedida medida;
  RedeControle controle = controleDiagnostico(DIAG_ASSET_MAX);
  *resolveMs = *downloadMs = 0; *bytes = 0; *w = *h = 0;
  if (!url || !*url) return 0;
  t0 = SDL_GetTicks();
  { int r = arte_fonte_resolver(url, real, sizeof real);
    *resolveMs = (int)(SDL_GetTicks() - t0);
    if (r < 0) return 0;
    if (r > 0) alvo = real; }
  corpo = rede_baixar_bin_medido_controle(alvo, DIAG_TIMEOUT_S, NULL, &controle, &n, &medida);
  *downloadMs = (int)medida.ms;
  if (medida.cancelado) atomic_store(&d.cancelado, 1);
  if (!corpo || n <= 0 || medida.status >= 400) { free(corpo); return 0; }
  *bytes = n;
  ptv_dimensoes((const unsigned char *)corpo, n, w, h);
  if (final && nFinal) snprintf(final, nFinal, "%s", alvo);
  if (hash) *hash = arte_bytes_hash(corpo, n);
  free(corpo);
  return 1;
}

// THE SAME ARTWORK AS THE CARD? Same real url (the TMDB size and the Trakt medium/full do not
// count: it is the same photo) or same bytes. The Cinemeta catalog and
// metahub by id fall here through the bytes (1763947 in both, in the report
// 1669). The same photo RE-ENCODED (metahub vs the TMDB backdrop) does not: that only
// comparing pixels does, and the report says the comparison is per file.
static void chaveArte(const char *u, char *k, size_t n) {
  const char *p = strstr(u, "/t/p/");
  if (p && (p = strchr(p + 5, '/')) != NULL) { snprintf(k, n, "tmdb%s", p); return; }
  if (strstr(u, "media.trakt.tv/") && ((p = strstr(u, "/medium/")) || (p = strstr(u, "/full/")))) {
    snprintf(k, n, "trakt%s", strchr(p + 1, '/')); return;
  }
  snprintf(k, n, "%s", u);
}
static int mesmaArte(int t, int a, int b) {
  char ka[640], kb[640];
  if (!d.realUrl[t][a][0] || !d.realUrl[t][b][0]) return 0;
  chaveArte(d.realUrl[t][a], ka, sizeof ka);
  chaveArte(d.realUrl[t][b], kb, sizeof kb);
  if (!strcmp(ka, kb)) return 1;
  return d.bytesArte[t][a] == d.bytesArte[t][b] && d.hashArte[t][a] == d.hashArte[t][b];
}

// ALL the background sources (catalog, Metahub, TMDB, Trakt, Apple TV,
// fanart.tv, anime and the other one from TMDB) and the logo, per title; then the CARD of the
// title, which is almost always one of the urls already measured (the catalog one) and so costs no download, and the comparison of each source with it.
static void medirFontesDeArte(void) {
  int t, f;
  for (t = 0; t < d.nTitulo; t++) {
    int card = -1;
    for (f = 1; f < PTV_N_FONTES; f++) {
      PtvFonte *s = &d.fonte[f];
      int rMs, dMs, w, h;
      long b;
      if (!d.fonteUrl[t][f][0]) continue;
      if (atomic_load(&d.cancelado)) return;
      if (sessaoExpirada()) { d.coberturaParcial = 1; return; }
      if (medirUrlArte(d.fonteUrl[t][f], &rMs, &dMs, &b, &w, &h,
                       d.realUrl[t][f], sizeof d.realUrl[t][f], &d.hashArte[t][f])) {
        s->ok++;
        s->bytes += b;
        s->downloadOkMs += dMs;
        d.bytesArte[t][f] = b;
        if (w > 0) { s->largura = w; s->altura = h; }
      } else s->falhas++;
      s->resolveMs += rMs;
      s->downloadMs += dMs;
      if (dMs > s->downloadPiorMs) s->downloadPiorMs = dMs;
      d.fontesMs += rMs + dMs;
      atomic_fetch_add(&d.feitos, 1);
    }
    for (f = 1; f <= PTV_FONTE_FUNDO_MAX && card < 0; f++)
      if (d.cardUrl[t][0] && !strcmp(d.cardUrl[t], d.fonteUrl[t][f]) && d.realUrl[t][f][0]) card = f;
    if (card < 0 && d.cardUrl[t][0]) {
      // Card outside the sources (still, poster, addon url): downloaded once,
      // outside the per-source times, in cell 0 (no source uses 0).
      int rMs, dMs, w, h;
      long b;
      if (medirUrlArte(d.cardUrl[t], &rMs, &dMs, &b, &w, &h,
                       d.realUrl[t][0], sizeof d.realUrl[t][0], &d.hashArte[t][0])) {
        d.bytesArte[t][0] = b;
        card = 0;
      }
    }
    if (card < 0) continue;
    for (f = 1; f <= PTV_FONTE_FUNDO_MAX; f++)
      if (f != card && d.realUrl[t][f][0] && mesmaArte(t, f, card)) d.fonte[f].iguais++;
    // The source that IS the card counts as equal to it, by definition.
    if (card > 0) d.fonte[card].iguais++;
  }
}

// ---------------------------------------------------------------------------
// PERFIL: aplicar, restaurar, persistir.

static void aplicarPerfilTex(const PtvPerfil *pf, int travado) {
  // The budget only changes when there is no manual choice (Ajustes, NV_TEX_MB_FIXO
  // of the high cache, NUVIO_TEX_MB): the profile changes what "Automatico" means.
  if (!travado) tex_definir_orcamento_auto_mb(pf->texMb);
  tex_definir_fios_rede(pf->fiosRede);
  tex_definir_teto_heroi(pf->heroiLarg);
}

static void perfilAtual(PtvPerfil *pf, int *travado, long *mem) {
  int mb = 0, fixo = 0;
  long m = 0;
  tex_orcamento_info(&mb, &m, &fixo, NULL);
  pf->texMb = mb;
  pf->fiosRede = tex_fios_rede();
  pf->heroiLarg = tex_teto_heroi_perfil();
  if (pf->heroiLarg <= 0) pf->heroiLarg = ptv_heroi_max(ptv_plataforma(), m);
  if (travado) *travado = fixo ? mb : 0;
  if (mem) *mem = m;
}

// Result and profile IN USE, read from the cache. The candidate stays in the report
// and in the test stage, but it cannot appear as applied after a rollback.
static void perfilDoResultado(PtvPerfil *antes, PtvPerfil *atual) {
  perfilAtual(atual, NULL, NULL);
  *antes = d.aplicacao == DA_MANTIDO ? d.perfAntes : *atual;
}

static int perfilIgual(const PtvPerfil *a, const PtvPerfil *b) {
  return a->texMb == b->texMb && a->fiosRede == b->fiosRede && a->heroiLarg == b->heroiLarg;
}

static const char *modoNome(void) {
  return d.modo == DIAG_DESEMPENHO ? "desempenho" : "qualidade";
}

static void restaurarAutomaticoTeste(void) {
  // A new automatic choice may also replace the candidate. Only return the old automatic
  // one if this round's temporary one is still in force.
  if (tex_orcamento_auto_mb() == d.autoTeste)
    tex_definir_orcamento_auto_mb(d.autoAntes);
}

static void restaurarAntes(void) {
  // The manual choice may have arrived AFTER the candidate was applied. The
  // setter keeps that choice active and returns the previous automatic one
  // underneath it, so that Automatico does not promote a profile that was never approved.
  restaurarAutomaticoTeste();
  tex_definir_fios_rede(d.perfAntes.fiosRede);
  tex_definir_teto_heroi(d.perfAntes.heroiLarg);
  { PtvPerfil atual;
    perfilAtual(&atual, NULL, NULL);
    printf("[diagnostico] previous image profile restored: active %d MB, %d workers, hero %d px; automatic %d MB\n",
           atual.texMb, atual.fiosRede, atual.heroiLarg, tex_orcamento_auto_mb()); }
  fflush(stdout);
}

// Whoever takes the experiment undoes it. Drawing thread (Back, worse retest) or
// diagnostic thread (screen out of the scene): the atomic swap guarantees it only once.
static int desfazerExperimento(void) {
  int esperado = 1;
  // State 2 belongs to the drawing until it writes or restores. A timeout of the
  // worker must not erase that state nor restore during the write.
  if (!atomic_compare_exchange_strong(&d.experimento, &esperado, 0)) return 0;
  restaurarAntes();
  dados_apagar("diagnostico-otimizacao.checkpoint");
  return 1;
}

// The timeout has to compete for the SAME reservation as the drawing. Marking it cancelled
// before losing to state 2 would hide the result of a valid commit and
// would say "nothing changed" despite the new approved profile on disk.
static int cancelarPorPrazo(void) {
  int estado = atomic_load(&d.experimento);
  if (atomic_load(&d.passesProntos) || (estado != 0 && estado != 1)) return 0;
  if (!atomic_compare_exchange_strong(&d.experimento, &estado, -1)) return 0;
  // A concluded verdict publishes passesProntos BEFORE releasing state 2.
  // So, if the CAS saw 0 after that release, it does not cancel the result.
  if (atomic_load(&d.passesProntos)) {
    atomic_store(&d.experimento, 0);
    return 0;
  }
  atomic_store(&d.cancelado, 1);
  if (estado == 1) {
    restaurarAntes();
    dados_apagar("diagnostico-otimizacao.checkpoint");
    d.aplicacao = DA_CANCELADO;
  }
  atomic_store(&d.experimento, 0);
  return 1;
}

static void finalizarVeredito(void) {
  atomic_store(&d.passesProntos, 1);
  atomic_store(&d.experimento, 0);
}

// Candidate in the air. 0 = nothing applied (d.aplicacao says why).
static int aplicarCandidato(void) {
  long mem = 0;
  char ck[256];
  int ok, esperado = 0;
  // Preparing the candidate is also a drawing transaction: a timeout in the BEFORE pass
  // must not restore and then let a candidate appear.
  if (!atomic_compare_exchange_strong(&d.experimento, &esperado, 2)) return 0;
  if (atomic_load(&d.cancelado)) {
    d.aplicacao = DA_CANCELADO;
    finalizarVeredito();
    return 0;
  }
  perfilAtual(&d.perfAntes, &d.travadoMb, &mem);
  d.autoAntes = tex_orcamento_auto_mb();
  ptv_candidato(ptv_plataforma(), mem,
                d.modo == DIAG_DESEMPENHO ? PTV_DESEMPENHO : PTV_QUALIDADE,
                d.travadoMb, &d.perfCand);
#if !NV_DIAG_AUTO_OPT
  d.aplicacao = DA_DESLIGADO;
  finalizarVeredito();
  return 0;
#endif
  if (perfilIgual(&d.perfCand, &d.perfAntes)) {
    d.aplicacao = DA_IGUAL;
    finalizarVeredito();
    return 0;
  }
  // CHECKPOINT BEFORE CHANGING ANYTHING: the candidate lives only in memory until the verdict,
  // so a shutdown in the middle does not leave it written. The file exists so that the
  // next startup knows the experiment was interrupted and erases the trace, and so the
  // report can count that. If it cannot be written, nothing changes.
  snprintf(ck, sizeof ck,
           "versao=2\nestado=experiment_pending\ntex_mb=%d\nfios_rede=%d\nheroi=%d\ntravado=%d\n",
           d.perfAntes.texMb, d.perfAntes.fiosRede, d.perfAntes.heroiLarg, d.travadoMb);
  ok = dados_gravar("diagnostico-otimizacao.checkpoint", ck);
  free(d.cfgAntes);
  d.cfgAntes = dados_ler("diagnostico-otimizacao.cfg");
  if (!ok) {
    snprintf(d.erro, sizeof d.erro, "%s", "Não foi possível salvar o checkpoint");
    d.aplicacao = DA_SEM_CHECKPOINT;
    finalizarVeredito();
    return 0;
  }
  aplicarPerfilTex(&d.perfCand, d.travadoMb);
  d.autoTeste = tex_orcamento_auto_mb();
  // The cache API may limit or refuse a request. The retest proves the REAL
  // profile of this round, never the number the candidate asked for.
  perfilAtual(&d.perfTeste, &d.travadoTeste, NULL);
  if (perfilIgual(&d.perfTeste, &d.perfAntes)) {
    restaurarAutomaticoTeste();
    dados_apagar("diagnostico-otimizacao.checkpoint");
    d.aplicacao = DA_LIMITADO;
    printf("[diagnostico] image profile unchanged: requested %d/%d/%d, active %d/%d/%d\n",
           d.perfCand.texMb, d.perfCand.fiosRede, d.perfCand.heroiLarg,
           d.perfTeste.texMb, d.perfTeste.fiosRede, d.perfTeste.heroiLarg);
    finalizarVeredito();
    return 0;
  }
  atomic_store(&d.experimento, 1);
  printf("[diagnostico] testing image profile: %d MB, %d workers, hero %d px (requested %d/%d/%d; previous %d/%d/%d)\n",
         d.perfTeste.texMb, d.perfTeste.fiosRede, d.perfTeste.heroiLarg,
         d.perfCand.texMb, d.perfCand.fiosRede, d.perfCand.heroiLarg,
         d.perfAntes.texMb, d.perfAntes.fiosRede, d.perfAntes.heroiLarg);
  fflush(stdout);
  return 1;
}

// The verdict has a MARGIN (ptv_decidir): worse restores; within the noise it also goes
// back to the previous one, without writing anything, so the TV does not change profile on every
// round; only a measured gain (or the hero that Qualidade asks for, or memory with
// visible art evicted) stays.
static void concluirComparacao(void) {
  const char *m = NULL;
  PtvDecisao dec;
  PtvPerfil atual;
  int travado, esperado = 1;
  if (atomic_load(&d.experimento) != 1) return;
  if (atomic_load(&d.cancelado)) {
    if (desfazerExperimento()) d.aplicacao = DA_CANCELADO;
    return;
  }
  // Claim the whole decision: rollback can win before this CAS, never while
  // the main-thread owner persists its verdict or restores a failed write.
  if (!atomic_compare_exchange_strong(&d.experimento, &esperado, 2)) return;
  perfilAtual(&atual, &travado, NULL);
  if (!perfilIgual(&atual, &d.perfTeste) || travado != d.travadoTeste) {
    // Do not attribute the old sample to a new user choice, nor
    // undo that choice in order to restore the profile from the start of the round.
    restaurarAutomaticoTeste();
    dados_apagar("diagnostico-otimizacao.checkpoint");
    d.aplicacao = DA_ALTERADO;
    printf("[diagnostico] image profile changed during retest: active %d/%d/%d, tested %d/%d/%d; profile not saved\n",
           atual.texMb, atual.fiosRede, atual.heroiLarg,
           d.perfTeste.texMb, d.perfTeste.fiosRede, d.perfTeste.heroiLarg);
    finalizarVeredito();
    return;
  }
  dec = ptv_decidir(&d.perfAntes, &d.perfTeste, &d.medAntes, &d.medDepois, d.despSessao, &m);
  if (dec != PTV_DEC_APLICAR) {
    restaurarAntes();
    dados_apagar("diagnostico-otimizacao.checkpoint");
    d.aplicacao = dec == PTV_DEC_RESTAURAR ? DA_RESTAURADO_AUTO : DA_RUIDO;
    d.motivo = m;
  } else {
    char cfg[256];
    PtvPerfil persistida = d.perfTeste;
    // The test did not change locked memory. Approving fios/heroi does not turn
    // the active manual value into the automatic one; that one stays as the previous.
    if (d.travadoMb) persistida.texMb = d.autoAntes;
    if (!ptv_serializar(&persistida, modoNome(), cfg, sizeof cfg) ||
        !dados_gravar("diagnostico-otimizacao.cfg", cfg)) {
      // A failed atomic write keeps the previous .cfg. Without confirming
      // persistence, the TV must not announce an approved profile that would disappear
      // on the next startup.
      restaurarAntes();
      dados_apagar("diagnostico-otimizacao.checkpoint");
      d.aplicacao = DA_SEM_PERFIL;
      printf("[diagnostico] image profile save failed: previous profile restored\n");
    } else {
      dados_apagar("diagnostico-otimizacao.checkpoint");
      d.aplicacao = DA_MANTIDO;
    }
  }
  printf("[diagnostico] retest: before %d ms/%d failures/worst %d ms, after %d ms/%d failures/worst %d ms -> %s%s%s\n",
         d.medAntes.artesMs, d.medAntes.falhas, d.medAntes.piorQuadroMs,
         d.medDepois.artesMs, d.medDepois.falhas, d.medDepois.piorQuadroMs,
         aplicacaoNome(d.aplicacao), m ? ": " : "", m ? m : "");
  { PtvPerfil ativo;
    perfilAtual(&ativo, NULL, NULL);
    printf("[diagnostico] active image profile: %d MB, %d workers, hero %d px\n",
           ativo.texMb, ativo.fiosRede, ativo.heroiLarg); }
  fflush(stdout);
  finalizarVeredito();
}

// "Restaurar anterior", after a profile was kept.
static void restaurarManual(void) {
  int ok;
  if (d.aplicacao != DA_MANTIDO && d.aplicacao != DA_RESTAURADO_SESSAO) return;
  // The button is a new explicit order: it restores the previous automatic one
  // even if another automatic profile changed after the round was concluded.
  tex_definir_orcamento_auto_mb(d.autoAntes);
  restaurarAntes();
  if (d.cfgAntes) ok = dados_gravar("diagnostico-otimizacao.cfg", d.cfgAntes);
  else ok = dados_apagar("diagnostico-otimizacao.cfg");
  d.aplicacao = ok ? DA_RESTAURADO_MANUAL : DA_RESTAURADO_SESSAO;
  if (!ok) printf("[diagnostico] previous image profile restored for this session only: persistence failed\n");
}

// ---------------------------------------------------------------------------
// PASSES PELO CACHE DE TEXTURAS (fio de desenho).

static void montarAmostraArtes(void) {
  int i, t, fonte = ajustes_hero_fonte(), dif = ajustes_hero_arte_diferente();
  d.nArte = 0;
  // THE HIGHLIGHT BACKGROUND with the settings in force: it is the most expensive artwork the app
  // asks for (1920 on the LG) and the one that depends on the hero ceiling.
  for (t = 0; t < d.nTitulo && d.nArte < DIAG_MAX_ARTES; t++) {
    const char *u = artehero_url_destaque(&d.titulo[t], fonte, dif);
    if (!u || !*u) continue;
    snprintf(d.arte[d.nArte].url, sizeof d.arte[d.nArte].url, "%s", u);
    d.arte[d.nArte++].heroi = 1;
  }
  for (i = 0; i < cat_n() && d.nArte < DIAG_MAX_ARTES; i++) {
    const CatItem *c = cat_item(i);
    int j, repetido = 0;
    if (!c || !c->poster[0]) continue;
    for (j = 0; j < d.nArte; j++) if (!strcmp(d.arte[j].url, c->poster)) repetido = 1;
    if (repetido) continue;
    snprintf(d.arte[d.nArte].url, sizeof d.arte[d.nArte].url, "%s", c->poster);
    d.arte[d.nArte++].heroi = 0;
  }
  // No catalog (first opening, empty account): the manifest assets.
  for (i = 0; i < d.nAssets && d.nArte < DIAG_MAX_ARTES; i++) {
    if (!d.assetUrl[i][0]) continue;
    snprintf(d.arte[d.nArte].url, sizeof d.arte[d.nArte].url, "%s", d.assetUrl[i]);
    d.arte[d.nArte++].heroi = 0;
  }
}

static void esquecerAmostra(void) {
  int i;
  for (i = 0; i < d.nArte; i++) tex_esquecer(d.arte[i].url);
}

static void passeIniciar(int qual) {
  int i;
  d.passe = qual;
  d.passeIni = SDL_GetTicks();
  d.passePior = 0;
  d.passeDesp0 = tex_despejos_quentes_total;
  for (i = 0; i < d.nArte; i++) { d.arte[i].feito = 0; d.arte[i].ok = 0; d.arte[i].ms = 0; }
  atomic_store(&d.fase, 2 + qual);
}

// 1 when the pass finished, with `m` filled in.
static int passePasso(PtvMedida *m) {
  Uint32 agora = SDL_GetTicks(), dt = agora - d.passeIni;
  int i, pend = 0, maior = 0;
  for (i = 0; i < d.nArte; i++) {
    DiagArte *a = &d.arte[i];
    GLuint t;
    if (a->feito) continue;
    t = a->heroi ? tex_obter_hero(a->url) : tex_obter_larg(a->url, DIAG_LARG_CARTAZ);
    if (t) { a->feito = 1; a->ok = 1; a->ms = (int)dt; }
    else if (tex_falhou(a->url)) { a->feito = 1; a->ok = 0; }
    else pend++;
  }
  if (pend && dt < DIAG_PASSE_PRAZO_MS) return 0;
  memset(m, 0, sizeof *m);
  for (i = 0; i < d.nArte; i++) {
    if (d.arte[i].ok) { m->prontas++; if (d.arte[i].ms > maior) maior = d.arte[i].ms; }
    else m->falhas++;
  }
  m->artesMs = pend ? (int)dt : maior;
  m->piorQuadroMs = d.passePior;
  m->despejosQuentes = (int)(tex_despejos_quentes_total - d.passeDesp0);
  return 1;
}

static void passesAvancar(void) {
  PtvMedida m;
  if (!d.passe) {
    montarAmostraArtes();
    if (!d.nArte) {
      d.aplicacao = DA_SEM_AMOSTRA;
      atomic_store(&d.passesProntos, 1);
      return;
    }
    d.despSessao = tex_despejos_quentes_total;
    passeIniciar(1);
    return;
  }
  if (!passePasso(&m)) return;
  if (d.passe == 1) {
    d.medFrio = m;
    esquecerAmostra();
    passeIniciar(2);
  } else if (d.passe == 2) {
    d.medAntes = m;
    if (!aplicarCandidato()) { d.passe = 0; atomic_store(&d.passesProntos, 1); return; }
    esquecerAmostra();
    passeIniciar(3);
  } else {
    d.medDepois = m;
    concluirComparacao();
    d.passe = 0;
    atomic_store(&d.passesProntos, 1);
  }
}

// ---------------------------------------------------------------------------
// SUGGESTION FOR THE HIGHLIGHT ARTWORK.

// Which of the measured sources is this url, for the title `t`. Matches by the exact url
// that was measured; without a match, by the host.
static int fonteDaUrl(int t, const char *u) {
  int f;
  if (!u) return 0;
  for (f = 1; f <= PTV_FONTE_FUNDO_MAX; f++)
    if (d.fonteUrl[t][f][0] && !strcmp(d.fonteUrl[t][f], u)) return f;
  return ptv_fonte_da_url(u);
}

static void calcularSugestao(void) {
  int fonte = ajustes_hero_fonte(), dif = ajustes_hero_arte_diferente();
  int hero, card, t;
  d.sugEstado = DS_NENHUMA;
  if (!d.nTitulo) return;
  hero = fonteDaUrl(0, artehero_url_destaque(&d.titulo[0], fonte, dif));
  card = dif ? PTV_FONTE_CATALOGO
             : fonteDaUrl(0, artehero_url_card_fonte(&d.titulo[0], fonte, dif));
  // With another artwork, the card and the catalog; what counts as "equal" was already
  // measured per title (PtvFonte.iguais), and the card source is so by definition.
  if (!ptv_sugerir_destaque(d.fonte, hero, card, fonte, dif, &d.sug)) return;
  // THE SAME PHOTO AS THE CARD DOES NOT COUNT AS ANOTHER ARTWORK (artehero_url_destaque): the
  // proposed source may fall back to the slow one for some title. Check it across the whole sample; if it does, the proposal becomes turning the other artwork off.
  if (d.sug.diferente)
    for (t = 0; t < d.nTitulo; t++)
      if (fonteDaUrl(t, artehero_url_destaque(&d.titulo[t], d.sug.fonte, 1)) == d.sug.lenta) {
        d.sug.diferente = 0;
        d.sug.fonte = fonte;
        break;
      }
  d.sugEstado = DS_PROPOSTA;
}

static int sugestaoWorker(void *arg) {
  int rep, t;
  (void)arg;
  memset(&d.sugA, 0, sizeof d.sugA);
  memset(&d.sugB, 0, sizeof d.sugB);
  // A and B INTERLEAVED, two rounds: the TV's network fluctuates over time, and measuring
  // all the A and then all the B would attribute the fluctuation to the source.
  for (rep = 0; rep < 2; rep++)
    for (t = 0; t < d.nTitulo; t++) {
      int k;
      for (k = 0; k < 2; k++) {
        const char *u = k ? d.sugUrlB[t] : d.sugUrlA[t];
        PtvMedida *m = k ? &d.sugB : &d.sugA;
        int rMs, dMs, w, h;
        long b;
        if (!u[0] || atomic_load(&d.cancelado)) continue;
        if (medirUrlArte(u, &rMs, &dMs, &b, &w, &h, NULL, 0, NULL)) m->prontas++;
        else m->falhas++;
        m->artesMs += rMs + dMs;
      }
    }
  atomic_store(&d.sugPronta, 1);
  return 0;
}

static void aplicarSugestao(void) {
  int t;
  if (d.sugEstado != DS_PROPOSTA || d.fioSug) return;
  d.sugFonteAntes = ajustes_hero_fonte();
  d.sugDifAntes = ajustes_hero_arte_diferente();
  for (t = 0; t < d.nTitulo; t++) {
    const char *a = artehero_url_destaque(&d.titulo[t], d.sugFonteAntes, d.sugDifAntes);
    snprintf(d.sugUrlA[t], sizeof d.sugUrlA[t], "%s", a ? a : "");
  }
  for (t = 0; t < d.nTitulo; t++) {
    const char *b = artehero_url_destaque(&d.titulo[t], d.sug.fonte, d.sug.diferente);
    snprintf(d.sugUrlB[t], sizeof d.sugUrlB[t], "%s", b ? b : "");
  }
  ajustes_definir_destaque(d.sug.fonte, d.sug.diferente);
  atomic_store(&d.cancelado, 0);
  atomic_store(&d.sugPronta, 0);
  d.sugEstado = DS_TESTANDO;
  d.fioSug = SDL_CreateThread(sugestaoWorker, "nuvio-diag-arte", NULL);
  if (!d.fioSug) {
    ajustes_definir_destaque(d.sugFonteAntes, d.sugDifAntes);
    d.sugEstado = DS_DESFEITA;
    d.sugMotivo = "Não foi possível iniciar o teste";
  }
}

static void concluirSugestao(void) {
  const char *m = NULL;
  if (d.fioSug) { SDL_WaitThread(d.fioSug, NULL); d.fioSug = NULL; }
  if (ptv_depois_pior(&d.sugA, &d.sugB, &m) || atomic_load(&d.cancelado)) {
    ajustes_definir_destaque(d.sugFonteAntes, d.sugDifAntes);
    d.sugEstado = DS_DESFEITA;
    d.sugMotivo = m ? m : "O teste foi cancelado.";
  } else d.sugEstado = DS_MANTIDA;
  printf("[diagnostico] sugestao de destaque: antes %d ms/%d falhas, depois %d ms/%d falhas -> %s\n",
         d.sugA.artesMs, d.sugA.falhas, d.sugB.artesMs, d.sugB.falhas,
         d.sugEstado == DS_MANTIDA ? "mantida" : "desfeita");
  fflush(stdout);
}

// ---------------------------------------------------------------------------
// RELATORIO E FIO DO DIAGNOSTICO.

static int candidatasMediveis(void) {
  int i, n = 0;
  for (i = 0; i < vz.nCand; i++) n += vz.cand[i].medivel;
  return n;
}

static const char *vazaoNome(VazResultado r) {
  static const char *const NOMES[VR_N] = {
    "ok", "sem_addons", "sem_fontes", "aviso", "recusado", "sem_resposta",
    "navegador", "curto", "cancelado"
  };
  return r >= 0 && r < VR_N ? NOMES[r] : "desconhecido";
}

static void montarRelatorio(void) {
  int texItens = 0, texPend = 0, texQuentes = 0, texSlots = 0;
  int texMb = 0, texFixo = 0, fios = 0, fiosMax = 0, i;
  long texBytes = 0, texLimite = 0, memTotal = 0;
  char *p = d.relatorio;
  size_t left = sizeof d.relatorio;
  int wrote;
  PtvPerfil ativo;
  tex_estatisticas(&texItens, &texPend, &texBytes, &texQuentes, NULL);
  tex_orcamento_info(&texMb, &memTotal, &texFixo, &texSlots);
  texLimite = tex_orcamento_bytes();
  tex_threads_info(&fios, &fiosMax);
  perfilAtual(&ativo, NULL, NULL);
  d.relatorio[0] = 0;
#define ACRESCENTA(...) do { wrote = snprintf(p, left, __VA_ARGS__); \
    if (wrote > 0 && (size_t)wrote < left) { p += wrote; left -= (size_t)wrote; } } while (0)
  ACRESCENTA("diagnostico=v2\nid=%s\nversao=%s\nmodo=%s\naddons=%d\nmanifest_ok=%d\nmanifest_falhas=%d\nmanifest_ms=%d\ncatalog_ok=%d\ncatalog_falhas=%d\ncatalog_ms=%d\nassets=%d\nassets_ok=%d\nassets_falhas=%d\nassets_ms=%d\nassets_bytes=%d\nstreams_ok=%d\nstreams_falhas=%d\nstreams_ms=%d\ntex_itens=%d\ntex_pendentes=%d\ntex_quentes=%d\ntex_bytes=%ld\ntex_limite=%ld\ntex_orcamento_mb=%d\nmem_total_mb=%ld\nthreads_usadas=%d\nthreads_disponiveis=%d\ngargalo=%s\naplicacao=%s\ncobertura=%s\n",
    d.id, NV_VERSAO, modoNome(), d.nAddon, d.manifestOk, d.manifestFalhas, d.manifestMs,
    d.catalogOk, d.catalogFalhas, d.catalogMs, d.nAssets, d.imagensOk,
    d.imagensFalhas, d.assetsMs, d.assetsBytes, d.streamOk, d.streamFalhas,
    d.streamMs, texItens, texPend, texQuentes, texBytes, texLimite, texMb,
    memTotal, fios, fiosMax, gargaloPrincipal(), aplicacaoNome(d.aplicacao),
    d.coberturaParcial ? "parcial" : "completa");
  ACRESCENTA("platform=%s\n", ptv_plataforma_nome(ptv_plataforma()));
  ACRESCENTA("perfil_antes=%d|%d|%d\nperfil_candidato=%d|%d|%d\ntravado_mb=%d\n",
             d.perfAntes.texMb, d.perfAntes.fiosRede, d.perfAntes.heroiLarg,
             d.perfCand.texMb, d.perfCand.fiosRede, d.perfCand.heroiLarg, d.travadoMb);
  ACRESCENTA("perfil_ativo=%d|%d|%d\n", ativo.texMb, ativo.fiosRede, ativo.heroiLarg);
  ACRESCENTA("perfil_testado=%d|%d|%d\ntex_orcamento_origem=%s\ntex_orcamento_auto_mb=%d\ntex_teto_aparelho_mb=%d\n",
             d.perfTeste.texMb, d.perfTeste.fiosRede, d.perfTeste.heroiLarg,
             texFixo == 1 ? "build" : texFixo == 2 ? "environment" : texFixo == 3 ? "manual" : "automatic",
             tex_orcamento_auto_mb(),
             ptv_tex_teto_mb(ptv_plataforma(), memTotal));
  { char *cfg = dados_ler("diagnostico-otimizacao.cfg");
    PtvPerfil aprovado;
    if (cfg && ptv_ler(cfg, &aprovado))
      ACRESCENTA("perfil_aprovado=%d|%d|%d\n", aprovado.texMb, aprovado.fiosRede, aprovado.heroiLarg);
    else ACRESCENTA("perfil_aprovado=none\n");
    free(cfg); }
  ACRESCENTA("amostra_artes=%d\nartes_frio_ms=%d\nartes_antes_ms=%d\nartes_depois_ms=%d\nartes_falhas_antes=%d\nartes_falhas_depois=%d\npior_quadro_antes_ms=%d\npior_quadro_depois_ms=%d\ndespejos_quentes_depois=%d\nmotivo=%s\n",
             d.nArte, d.medFrio.artesMs, d.medAntes.artesMs, d.medDepois.artesMs,
             d.medAntes.falhas, d.medDepois.falhas, d.medAntes.piorQuadroMs,
             d.medDepois.piorQuadroMs, d.medDepois.despejosQuentes, d.motivo ? d.motivo : "");
  // New keys (23/09): what ptv_decidir used beyond the ones above. Older reports
  // do not have them; the aggregator reads both forms.
  ACRESCENTA("despejos_quentes_antes=%d\ndespejos_quentes_sessao=%ld\nmargem_ganho=%d%%|%dms\n",
             d.medAntes.despejosQuentes, d.despSessao, PTV_GANHO_PCT, PTV_GANHO_MIN_MS);
  ACRESCENTA("destaque_fonte=%d\ndestaque_diferente=%d\n", ajustes_hero_fonte(),
             ajustes_hero_arte_diferente());
  for (i = 1; i < PTV_N_FONTES; i++) {
    const PtvFonte *f = &d.fonte[i];
    // `iguais` = in how many titles the artwork was the same as the card; the logo is not a background
    // and always stays 0. A source not measured (no key, not anime, no
    // year for Apple) comes out with ok=0 and falhas=0.
    // download_ms is still the SUM (the aggregator and the old reports
    // read it that way); download_medio_ms (only the ones that succeeded) and
    // download_pior_ms (one request) come at the end, so that an exceeded deadline
    // does not hide in the sum. -1 = no download succeeded.
    ACRESCENTA("arte_fonte=%s|ok=%d|falhas=%d|resolve_ms=%d|download_ms=%d|bytes=%ld|largura=%d|altura=%d|iguais=%d|igual_ao_card=%d|download_medio_ms=%d|download_pior_ms=%d\n",
               ptv_fonte_nome(i), f->ok, f->falhas, f->resolveMs, f->downloadMs,
               f->bytes, f->largura, f->altura, f->iguais, f->iguais > 0,
               f->ok > 0 ? f->downloadOkMs / f->ok : -1, f->downloadPiorMs);
  }
  if (d.sugEstado == DS_PROPOSTA)
    ACRESCENTA("sugestao_destaque=alvo:%s|diferente:%d|lenta:%s|ms_lenta=%d|base:%s|ms_base=%d|motivo:%s\n",
               ptv_fonte_nome(d.sug.alvo > 0 ? d.sug.alvo : d.sug.fonte), d.sug.diferente,
               ptv_fonte_nome(d.sug.lenta), d.sug.msLenta, ptv_fonte_nome(d.sug.base), d.sug.msBase,
               d.sug.motivo == PTV_MOTIVO_IGUAL ? "igual_ao_card" : "lenta");
  else ACRESCENTA("sugestao_destaque=-\n");
  for (i = 0; i < d.nAddon && left > 40; i++) {
    DiagAddon *a = &d.addon[i];
    ACRESCENTA("addon=%s|host=%s|active=%d|result=%s|http=%d|bytes=%d|manifest_ms=%d|catalog_http=%d|catalog_ms=%d|catalog_ok=%d|stream_ms=%d|asset_ms=%d|catalog=%d|stream=%d|subtitle=%d\n",
               a->nome, a->host, a->ativo, a->resultado, a->http,
               a->bytes, a->manifest_ms, a->catalog_http, a->catalog_ms,
               a->catalog_ok, a->stream_ms, a->asset_ms,
               a->catalogo, a->stream, a->legenda);
  }
  // SPEED TEST, when it ran on this screen. NEVER URL: neither path, nor query, nor user:password@ (the debrid key travels there). The quick test
  // goes only by NUMBERS (the addon and the source by number: addon N is the N-th
  // addon= line above, when the diagnostic also ran). The CYCLE adds the
  // public HOST of each source (vazao_host_publico: only host[:port]), which
  // says whether the slowness is the CDN's, without the name of the source or of the file.
  if (atomic_load(&vz.estado) == 2) {
    int nf = atomic_load(&vz.nFonte);
    if (vz.ciclo == VCM_RAPIDO)
      ACRESCENTA("vazao=v1\nvazao_resultado=%s\nvazao_modo=%s\nvazao_mediana_kbps=%d\nvazao_p20_kbps=%d\nvazao_otimo_kbps=%d\nvazao_maximo_kbps=%d\nvazao_amostras=%d\nvazao_fontes_medidas=%d\nvazao_fontes_tentadas=%d\nvazao_candidatas=%d\n",
                 vazaoNome(vz.resultado), vz.modo == FONTEAUTO_PRIMEIRA ? "primeira" : "melhor",
                 vz.resumo.medianaKbps, vz.resumo.p20Kbps, vz.resumo.otimoKbps,
                 vz.resumo.maximoKbps, vz.nAmostra, nf, vz.tentadas, candidatasMediveis());
    else
      ACRESCENTA("vazao=v1\nvazao_resultado=%s\nvazao_modo=%s\nvazao_ciclo=%s\nvazao_ciclo_janela_s=%d\nvazao_ciclo_fontes=tentadas:%d|medidas:%d|falhas:%d|debrid:%d|repetidas:%d|fora_limite:%d|sem_tempo:%d\n",
                 vazaoNome(vz.resultado), vz.modo == FONTEAUTO_PRIMEIRA ? "primeira" : "melhor",
                 vz.ciclo == VCM_ADDON ? "addon" : "completo", VAZ_CICLO_JANELA_S,
                 vz.agenda.tentadas, vz.agenda.medidas, vz.agenda.falhas, vz.debridTotal,
                 vz.sel.duplicadas, vz.sel.foraDoLimite, vz.agenda.restantes);
    ACRESCENTA("vazao_falhas=aviso:%d|recusado:%d|sem_resposta:%d|navegador:%d|curto:%d\n",
               vz.falhas[VR_AVISO], vz.falhas[VR_RECUSADO], vz.falhas[VR_SEM_RESPOSTA],
               vz.falhas[VR_NAVEGADOR], vz.falhas[VR_CURTO]);
    for (i = 0; vz.ciclo == VCM_RAPIDO && i < nf && left > 40; i++) {
      const VazFonte *f = &vz.fonte[i];
      ACRESCENTA("vazao_fonte=%d|mediana_kbps=%d|p20_kbps=%d|segundos=%d|mb=%lld|http=%d\n",
                 i + 1, f->r.medianaKbps, f->r.p20Kbps, f->n, f->bytes / 1000000LL, f->http);
    }
    for (i = 0; vz.ciclo != VCM_RAPIDO && i < atomic_load(&vz.nCic) && left > 40; i++) {
      const VazCicloRes *x = &vz.cic[i];
      static const char *const SIT[] = { "pendente", "ok", "falhou", "aviso", "repetido", "debrid" };
      static const char *const SUF[] = { "sem_ref", "ok", "justo", "nao" };
      ACRESCENTA("vazao_ciclo_fonte=%d|addon=%d|host=%s|altura=%d|mb=%ld|espera_ms=%d|mediana_kbps=%d|p20_kbps=%d|precisa_kbps=%d|toca=%s|http=%d|situacao=%s\n",
                 i + 1, x->addon + 1, x->host[0] ? x->host : "-", x->altura, x->tamanhoMB,
                 x->esperaMs, x->r.medianaKbps, x->r.p20Kbps, x->necessarioKbps,
                 x->sit == VS_OK ? SUF[x->suf & 3] : "-", x->http,
                 SIT[x->sit >= 0 && x->sit <= VS_DEBRID ? x->sit : 0]);
    }
    for (i = 0; vz.ciclo != VCM_RAPIDO && i < vz.nAddon && left > 40; i++) {
      int usadas = 0, med = vazao_mediana_addon(vz.cic, atomic_load(&vz.nCic), i, &usadas);
      if (usadas) ACRESCENTA("vazao_ciclo_addon=%d|mediana_kbps=%d|fontes_medidas=%d\n", i + 1, med, usadas);
    }
    for (i = 0; i < vz.nAddon && left > 40; i++) {
      const VazAddon *a = &vz.addon[i];
      if (!a->medido) continue;
      ACRESCENTA("vazao_addon=%d|ms=%d|http=%d|ok=%d|streams=%d|diretas=%d|mediveis=%d|debrid=%d\n",
                 i + 1, a->ms, a->http, a->ok, a->fontes, a->candidatas, a->mediveis, a->debrid);
    }
  }
#undef ACRESCENTA
}

static int diagnosticoWorker(void *arg) {
  int i;
  int catalogTestados = 0, streamTestados = 0;
  RedeControle controle;
  (void)arg;
  d.nAddon = addons_n();
  if (d.nAddon > DIAG_MAX_ADDONS) d.nAddon = DIAG_MAX_ADDONS;
  { int urls = 0, t, f;
    for (t = 0; t < d.nTitulo; t++)
      for (f = 1; f < PTV_N_FONTES; f++) if (d.fonteUrl[t][f][0]) urls++;
    atomic_store(&d.total, d.nAddon + urls); }
  atomic_store(&d.fase, 1);
  controle = controleDiagnostico(DIAG_MANIFEST_MAX);
  for (i = 0; i < d.nAddon; i++) {
    DiagAddon *a = &d.addon[i];
    const char *base = addons_base(i);
    char url[NV_ADDON_PEDIDO_MAX], safe[200], *corpo;
    int status = 0;
    RedeMedida medida;
    memset(a, 0, sizeof *a);
    campoSeguro(a->nome, sizeof a->nome, addons_nome(i));
    rede_url_publica(base, safe, sizeof safe);
    campoSeguro(a->host, sizeof a->host, safe);
    a->ativo = addons_ativo(i);
    if (sessaoExpirada()) { d.coberturaParcial = 1; break; }
    if (!a->ativo) {
      snprintf(a->resultado, sizeof a->resultado, "%s", resultadoNome(DR_DESATIVADO));
      atomic_fetch_add(&d.feitos, 1);
      continue;
    }
    nv_addon_url(url, sizeof url, base, "/manifest.json");
    corpo = rede_baixar_medido_controle(url, DIAG_TIMEOUT_S, NULL, &controle, &medida);
    a->manifest_ms = (int)medida.ms;
    d.manifestMs += a->manifest_ms;
    a->http = medida.status;
    status = medida.status;
    if (corpo) a->bytes = (int)medida.bytes;
    { DiagResultado r = classificar(status, corpo);
      if (r == DR_OK) d.manifestOk++;
      else if (r != DR_DESATIVADO) d.manifestFalhas++;
      snprintf(a->resultado, sizeof a->resultado, "%s", resultadoNome(r));
      if (corpo && jsonValido(corpo) && corpo[0] == '{') {
        addons_manifesto_lido(i, corpo);
        a->catalogo = addons_fornece(i, ADD_CATALOGO);
        a->stream = addons_fornece(i, ADD_STREAM);
        a->legenda = addons_fornece(i, ADD_LEGENDA);
        if (r == DR_OK && !a->catalogo && !a->stream && !a->legenda)
          snprintf(a->resultado, sizeof a->resultado, "%s", resultadoNome(DR_INCOMPATIVEL));
      }
    }
    if (medida.cancelado) {
      atomic_store(&d.cancelado, 1);
      free(corpo);
      break;
    }
    if (corpo && jsonValido(corpo) && corpo[0] == '{') {
      if (a->catalogo && catalogTestados < 6 && !sessaoExpirada()) {
        char catalogUrl[NV_ADDON_PEDIDO_MAX];
        char *catalogo;
        int coube = nv_addon_pedido_coube(addons_nome(i),
                      nv_addon_url(catalogUrl, sizeof catalogUrl, base, "/catalog/movie/%s.json",
                                   amostraTitulo(catalogTestados)), sizeof catalogUrl);
        controle = controleDiagnostico(2L * 1024L * 1024L);
        if (!coube) memset(&medida, 0, sizeof medida);
        catalogo = coube ? rede_baixar_medido_controle(catalogUrl, DIAG_TIMEOUT_S, NULL, &controle, &medida)
                         : NULL;
        a->catalog_http = medida.status;
        a->catalog_ms = (int)medida.ms;
        a->catalog_ok = catalogo && !medida.limitado && jsonValido(catalogo);
        d.catalogMs += a->catalog_ms;
        if (a->catalog_ok) d.catalogOk++; else d.catalogFalhas++;
        catalogTestados++;
        if (medida.cancelado) atomic_store(&d.cancelado, 1);
        free(catalogo);
      }
      if (a->stream && streamTestados < 6 && !sessaoExpirada()) {
        char *streams;
        controle = controleDiagnostico(DIAG_STREAM_MAX);
        streams = baixarFontesAddon(i, amostraTitulo(streamTestados), &controle, &medida);
        a->stream_ms = (int)medida.ms;
        d.streamMs += a->stream_ms;
        if (fontesRespondeu(streams, &medida)) d.streamOk++;
        else d.streamFalhas++;
        streamTestados++;
        if (medida.cancelado) atomic_store(&d.cancelado, 1);
        free(streams);
      }
      if (d.nAssets < DIAG_MAX_ASSETS) {
        char asset[800];
        if (extrairUrl(corpo, "logo", asset, sizeof asset)) medirAsset(asset);
        if (extrairUrl(corpo, "poster", asset, sizeof asset)) medirAsset(asset);
        if (extrairUrl(corpo, "background", asset, sizeof asset)) medirAsset(asset);
      }
    }
    free(corpo);
    atomic_fetch_add(&d.feitos, 1);
    if (atomic_load(&d.cancelado)) break;
    if (sessaoExpirada()) { d.coberturaParcial = 1; break; }
  }
  if (!atomic_load(&d.cancelado)) {
    atomic_store(&d.fase, 2);
    medirFontesDeArte();
  }
  // Passes the turn to the drawing thread (cache passes and comparison) and waits.
  atomic_store(&d.sondasProntas, 1);
  { Uint32 ini = SDL_GetTicks();
    while (!atomic_load(&d.passesProntos) && !atomic_load(&d.cancelado)) {
      if (SDL_GetTicks() - ini > DIAG_PASSES_MAX_MS) {
        // The screen left the scene in the middle: without a verdict, the candidate does not stay.
        // If the drawing is already preparing or confirming the profile, it waits for its verdict
        // instead of announcing a cancellation over an approved commit.
        if (cancelarPorPrazo()) break;
      }
      SDL_Delay(30);
    } }
  if (!atomic_load(&d.cancelado)) {
    atomic_store(&d.fase, 6);
    montarRelatorio();
    dados_gravar("diagnostico-otimizacao.txt", d.relatorio);
    printf("[diagnostico] relatorio inicio id=%s addons=%d assets=%d streams_ok=%d streams_falhas=%d aplicacao=%s\n",
           d.id, d.nAddon, d.nAssets, d.streamOk, d.streamFalhas, aplicacaoNome(d.aplicacao));
    printf("[diagnostico] relatorio fim\n");
    fflush(stdout);
    // The report goes out through its own send, with the execution correlated.
    // The general session log does not enter this path. It only counts as sent
    // with the `registro_id` of the response (avisos.c: extrairRegistroId).
    d.enviado = avisos_enviar_diagnostico(d.id, d.relatorio,
                                          d.registroId, sizeof d.registroId);
    d.envioFalhou = !d.enviado;
  }
  if (atomic_load(&d.cancelado)) atomic_store(&d.estado, 3);
  else atomic_store(&d.estado, 2);
  return 0;
}

static int envioWorker(void *arg) {
  (void)arg;
  d.enviado = avisos_enviar_diagnostico(d.id, d.relatorio,
                                        d.registroId, sizeof d.registroId);
  d.envioFalhou = !d.enviado;
  if (d.enviado) d.vazaoPendente = 0;
  atomic_store(&d.enviando, 0);
  return 0;
}

// ---------------------------------------------------------------------------
// SPEED TEST: its own thread (vazaoWorker), state in `v`.
//
// 1. addons: the sources endpoint of each active addon (baixarFontesAddon, the
//    same as the diagnostic), with the response time of each one; of the
//    sources that come back, up to 3 per addon are kept, in the order of the automatic source;
// 2. sources: the candidates from all the addons, again in the order of the automatic source
//    (stream_pontos + fonteauto_fila, the Ajustes mode), and up to 3
//    of them from DIFFERENT HOSTS: the link resolved as the source verification
//    resolves it, and 8 s of body counted and discarded (rede_medir_vazao);
// 3. the count (vazao_resumir): median and p20 of all the per-second samples.
//
// MODES. The quick one (default) measures up to VAZAO_FONTES_MAX sources from different hosts
// (VAZ_JANELA_S s each). The "Ciclo completo" (vz.ciclo == VCM_COMPLETO) measures ALL
// the direct-link sources, up to VAZ_CICLO_MAX, and the "Por add-on" (VCM_ADDON) the
// best of each addon; both with VAZ_CICLO_JANELA_S s per source, ONE at a
// time, and the result becomes a ranking in vz.cic (vazao.c has the rule).
//
// DIRECT LINK ONLY: a torrent without a url (only infoHash) would require asking the debrid
// to resolve it, and a source marked as outside the cache would make the service DOWNLOAD (#130).
// A warning link (slate, downloading.mp4, error clip) would measure the warning server.
// The three are left out before any request.

// Cuts the proxyHeaders ("Nome: valor" per line) into a vector for rede.h,
// as playlistVazia does in streams.c. `copia` keeps the lines.
static const char *const *vetorCabecalhos(const char *cab, char *copia, size_t n,
                                          const char **vet, int max) {
  char *l, *ctx = NULL;
  int k = 0;
  if (!cab || !*cab) return NULL;
  snprintf(copia, n, "%s", cab);
  for (l = strtok_r(copia, "\n", &ctx); l && k < max - 1; l = strtok_r(NULL, "\n", &ctx))
    vet[k++] = l;
  vet[k] = NULL;
  return k ? vet : NULL;
}

static int candidataMedivel(const Stream *s) {
  return s->url[0] && !strncmp(s->url, "http", 4) && !s->foraCache &&
         !vazao_url_aviso(s->url);
}

// WOULD REQUIRE THE DEBRID: a torrent without a link (only infoHash: the debrid would have to add
// the torrent) or a source that the addon itself marks as outside the cache (opening the
// link makes the service DOWNLOAD, #130). Neither is touched by any test mode; the full cycle only LISTS them as "not tested (debrid)".
static int exigeDebrid(const Stream *s) {
  return s->foraCache || (!s->url[0] && s->infoHash[0]);
}

static void liberarCandidatas(void) {
  int i;
  for (i = 0; i < vz.nCand; i++) { free(vz.cand[i].url); free(vz.cand[i].cab); }
  vz.nCand = 0;
}

static void guardarCandidata(const Stream *s, int addon, long pontos, unsigned char acima,
                             int medivel) {
  VazCand *c;
  if (vz.nCand >= VAZ_MAX_CAND) return;
  c = &vz.cand[vz.nCand];
  memset(c, 0, sizeof *c);
  if (medivel) {
    c->url = strdup(s->url);
    c->cab = strdup(s->cabecalhos);
    if (!c->url || !c->cab) { free(c->url); free(c->cab); c->url = c->cab = NULL; return; }
  }
  c->pontos = pontos;
  c->acima = acima;
  c->medivel = (unsigned char)medivel;
  c->addon = addon;
  c->altura = s->altura;
  c->dv = s->dolbyVision;
  c->tamanhoMB = s->tamanhoMB;
  snprintf(c->nome, sizeof c->nome, "%s", s->rotulo);
  vz.nCand++;
}

// Up to `limite` MEASURABLE sources from this addon, in the order the automatic one
// would try them (the quick one keeps VAZ_POR_ADDON; the cycle, up to VAZAO_CICLO_MAX), plus
// the debrid ones (kept only to list, up to VAZ_CICLO_DEBRID_MAX in total).
// Returns how many measurable ones went into vz.cand.
static int coletarCandidatas(const Stream *lista, int n, int addon, int limite) {
  long *pts;
  unsigned char *acima, *fora;
  int *fila, nf, q, entrou = 0, medida = 0;
  if (n < 1) return 0;
  pts = malloc(sizeof *pts * (size_t)n);
  acima = calloc((size_t)n, 1);
  fora = calloc((size_t)n, 1);
  fila = malloc(sizeof *fila * (size_t)n);
  if (!pts || !acima || !fora || !fila) { free(pts); free(acima); free(fora); free(fila); return 0; }
  for (q = 0; q < n; q++) {
    pts[q] = stream_pontos(&lista[q]);
    acima[q] = (unsigned char)!stream_cabe_no_teto(&lista[q]);
    fora[q] = (unsigned char)!candidataMedivel(&lista[q]);
    if (!fora[q]) medida++;
  }
  vz.addon[addon].mediveis += medida;
  nf = fonteauto_fila(vz.modo, n, -1, pts, acima, fora, limite < n ? limite : n, fila);
  for (q = 0; q < nf; q++) {
    int antes = vz.nCand;
    guardarCandidata(&lista[fila[q]], addon, pts[fila[q]], acima[fila[q]], 1);
    entrou += vz.nCand - antes;
  }
  for (q = 0; q < n; q++) {
    if (!exigeDebrid(&lista[q])) continue;
    vz.addon[addon].debrid++;
    vz.debridTotal++;
    if (vz.debridTotal <= VAZ_CICLO_DEBRID_MAX)
      guardarCandidata(&lista[q], addon, pts[q], acima[q], 0);
  }
  free(pts); free(acima); free(fora); free(fila);
  return entrou;
}

static void vazaoAddons(void) {
  RedeControle ctl;
  int t, i;
  int limite = vz.ciclo == VCM_RAPIDO ? VAZ_POR_ADDON : VAZ_CICLO_MAX;
  ctl.max_bytes = DIAG_STREAM_MAX;
  ctl.cancelado = (volatile int *)&vz.cancelado;
  for (t = 0; t < vz.nTitulo && !vz.mediveisTotal; t++) {
    for (i = 0; i < vz.nAddon; i++) {
      VazAddon *a = &vz.addon[i];
      RedeMedida m;
      Stream *lista = NULL;
      char *corpo;
      int n = 0, antes;
      if (atomic_load(&vz.cancelado)) return;
      if (!addons_ativo(i) || (addons_sondado(i) && !addons_fornece(i, ADD_STREAM))) {
        if (t == 0) atomic_fetch_add(&vz.feitos, 1);
        continue;
      }
      corpo = baixarFontesAddon(i, vz.titulo[t], &ctl, &m);
      if (m.cancelado) { free(corpo); atomic_store(&vz.cancelado, 1); return; }
      if (fontesRespondeu(corpo, &m)) n = stream_extrair(corpo, addons_nome(i), &lista);
      if (n < 0) n = 0;
      // The time per addon is that of the 1st title: the 2nd only exists when no
      // addon brought a measurable source, and adding the two would measure something else.
      if (t == 0) {
        a->medido = 1;
        a->ms = (int)m.ms;
        a->http = m.status;
        a->ok = fontesRespondeu(corpo, &m);
      }
      if (n > a->fontes) a->fontes = n;
      antes = a->mediveis;
      a->candidatas += coletarCandidatas(lista, n, i, limite);
      vz.mediveisTotal += a->mediveis - antes;
      if (t == 0) {
        printf("[vazao] addon %d: %d ms, HTTP %d, %d fontes, %d com link direto\n",
               i + 1, a->ms, a->http, n, a->mediveis);
        fflush(stdout);
        atomic_fetch_add(&vz.feitos, 1);
      }
      free(lista);
      free(corpo);
    }
  }
}

// Category of a measurement failure, for the screen and the report.
static VazResultado falhaDaMedida(const RedeVazao *r, int amostras) {
  if (r->cancelado) return VR_CANCELADO;
  if (r->status >= 400) return VR_RECUSADO;
  if (r->erro == -1) return VR_NAVEGADOR;
  if (!r->status) return VR_SEM_RESPOSTA;
  return amostras > 0 ? VR_OK : VR_CURTO;
}

typedef enum { MN_OK, MN_FALHA, MN_AVISO, MN_REPETIDO, MN_CANCELADO } MnRes;

static int fitVazCancelado(void *u) { (void)u; return atomic_load(&vz.cancelado); }

// Why a source was left without a measurement, for the LOG (it never goes to the screen).
enum { MOT_HTTP, MOT_RESOLVEU, MOT_AVISO, MOT_REDIR };
static void logMotivo(int ciclo, int n, int addon, int m) {
  const char *quem = ciclo ? "ciclo" : "src";
  switch (m) {
    case MOT_RESOLVEU: printf("[vazao] %s %d (addon %d): o link nao resolveu\n", quem, n, addon); break;
    case MOT_AVISO: printf("[vazao] %s %d (addon %d): link de aviso, nao medida\n", quem, n, addon); break;
    case MOT_REDIR: printf("[vazao] %s %d (addon %d): redirecionou para aviso, descartada\n", quem, n, addon); break;
    default: printf("[vazao] %s %d (addon %d): sem medida\n", quem, n, addon); break;
  }
}

// ONE SOURCE, from link to number: resolves as the source verification resolves, discards a
// warning, (with `hosts`) skips a host already measured and downloads `janelaS`
// seconds. Only this function touches the network; the quick one and the cycle call it.
//   hostChave  "esquema://host" of the final link (the key of "different hosts")
//   hostPub    public host of the FINAL link (vazao_host_publico), for the screen
//   *motivo  MOT_*: why it failed, for the log (MOT_HTTP = see r->status and r->erro)
static MnRes medirNucleo(const VazCand *c, int janelaS, char hosts[][96], int nHosts,
                         VazFonte *f, RedeVazao *r, char *hostChave, char *hostPub,
                         size_t nhp, VazResultado *cat, int *motivo) {
  char fim[4096], fim2[4096], copia[512], *host = hostChave;
  const char *vet[8];
  const char *const *cab = vetorCabecalhos(c->cab, copia, sizeof copia, vet, 8);
  const char *alvo = c->url;
  int n, k;
  *motivo = MOT_HTTP;
  *cat = VR_OK;
  if (hostPub && nhp) hostPub[0] = 0;
  host[0] = 0;
  memset(r, 0, sizeof *r);
  // RESOLVED AS THE SOURCE VERIFICATION RESOLVES (verificarUma in streams.c):
  // the addon's link redirects to the debrid's CDN, and it is that final one that says
  // whether it is a warning and from which host. A source with proxyHeaders goes direct
  // (the resolution sends no header, and the CDN that checks Referer would refuse it).
  if (!cab && !vz.rede) {
    if (rede_url_final(c->url, DIAG_TIMEOUT_S, fim, sizeof fim)) alvo = fim;
    else {
#ifdef __EMSCRIPTEN__
      *cat = VR_NAVEGADOR;
#else
      *cat = VR_SEM_RESPOSTA;
#endif
      *motivo = MOT_RESOLVEU;
      return MN_FALHA;
    }
  }
  if (vazao_url_aviso(alvo)) {
    *cat = VR_AVISO;
    *motivo = MOT_AVISO;
    return MN_AVISO;
  }
  vazao_host(alvo, host, 96);
  for (k = 0; k < nHosts; k++)
    if (!strcmp(hosts[k], host)) return MN_REPETIDO;   // host ja medido: a proxima
  if (hostPub && nhp) vazao_host_publico(alvo, hostPub, nhp);
  memset(f, 0, sizeof *f);
  vz.fonteIniMs = SDL_GetTicks();
  if (vz.rede) {
    StreamfitDiagControle ctl = { .rede = vz.rede, .cancelado = fitVazCancelado };
    n = streamfitdiag_medir(alvo, cab, janelaS, VAZ_INICIO_BYTE, VAZ_TETO_BYTES,
                            &ctl, f->kbps, VAZAO_SEG_MAX, r, fim2, sizeof fim2);
    if (r->status == 416 && !r->cancelado)
      n = streamfitdiag_medir(alvo, cab, janelaS, 0, VAZ_TETO_BYTES,
                              &ctl, f->kbps, VAZAO_SEG_MAX, r, fim2, sizeof fim2);
  } else n = rede_medir_vazao(alvo, cab, janelaS, VAZ_INICIO_BYTE, VAZ_TETO_BYTES,
                              (volatile int *)&vz.cancelado, f->kbps, VAZAO_SEG_MAX, r,
                              fim2, sizeof fim2);
  // 416: the file is smaller than the offset. From the start, then.
  if (!vz.rede && r->status == 416 && !r->cancelado)
    n = rede_medir_vazao(alvo, cab, janelaS, 0, VAZ_TETO_BYTES,
                         (volatile int *)&vz.cancelado, f->kbps, VAZAO_SEG_MAX, r,
                         fim2, sizeof fim2);
  if (r->cancelado) return MN_CANCELADO;
  if (n > 0 && fim2[0] && vazao_url_aviso(fim2)) {
    *cat = VR_AVISO;
    *motivo = MOT_REDIR;
    return MN_AVISO;
  }
  *cat = falhaDaMedida(r, n);
  if (*cat != VR_OK) return MN_FALHA;
  f->n = n;
  f->http = r->status;
  f->bytes = r->bytes;
  f->ms = r->ms;
  vazao_resumir(f->kbps, n, &f->r);
  if (fim2[0]) vazao_host(fim2, host, 96);
  // The host shown is that of the link that answered, after the redirects.
  if (hostPub && nhp && fim2[0]) vazao_host_publico(fim2, hostPub, nhp);
  return MN_OK;
}

// O TESTE RAPIDO: uma fonte, ate VAZAO_FONTES_MAX de hosts diferentes.
static int medirUmaFonte(const VazCand *c, char hosts[][96], int nHosts) {
  VazFonte *f = &vz.fonte[atomic_load(&vz.nFonte)];
  VazFonte tmp;
  RedeVazao r;
  VazResultado cat;
  int motivo;
  char chave[96];
  MnRes res;
  int k;
  vz.tentadas++;
  res = medirNucleo(c, VAZ_JANELA_S, hosts, nHosts, &tmp, &r, chave, NULL, 0, &cat, &motivo);
  if (res == MN_REPETIDO) return VS_HOST_REPETIDO;
  if (res == MN_CANCELADO) { atomic_store(&vz.cancelado, 1); return VS_FALHOU; }
  if (res != MN_OK) {
    vz.falhas[cat]++;
    logMotivo(0, vz.tentadas, c->addon + 1, motivo);
    if (motivo == MOT_HTTP) printf("[vazao]   HTTP %d, erro %d\n", r.status, r.erro);
    fflush(stdout);
    return res == MN_AVISO ? VS_AVISO : VS_FALHOU;
  }
  *f = tmp;
  for (k = 0; k < f->n && vz.nAmostra < VAZAO_AMOSTRAS_MAX; k++) vz.amostra[vz.nAmostra++] = f->kbps[k];
  snprintf(hosts[nHosts], 96, "%s", chave);
  printf("[vazao] fonte %d/%d: %.1f Mbps mediana, p20 %.1f, %lu s, %lld MB\n",
         atomic_load(&vz.nFonte) + 1, VAZAO_FONTES_MAX, f->r.medianaKbps / 1000.0,
         f->r.p20Kbps / 1000.0, (f->ms + 500UL) / 1000UL, f->bytes / 1000000LL);
  fflush(stdout);
  atomic_fetch_add(&vz.nFonte, 1);
  atomic_fetch_add(&vz.feitos, 1);
  return VS_OK;
}

// The order in which the candidates enter: that of the automatic source (the user's setting), over ALL of them, so that the cycle's selection sees each addon in its own order.
// Fills `it` (with the index of vz.cand in `ind`) and returns how many.
static int itensDoCiclo(VazItem *it, int *ind) {
  long pts[VAZ_MAX_CAND];
  unsigned char acima[VAZ_MAX_CAND];
  int ord[VAZ_MAX_CAND], nf, q;
  for (q = 0; q < vz.nCand; q++) { pts[q] = vz.cand[q].pontos; acima[q] = vz.cand[q].acima; }
  nf = fonteauto_fila(vz.modo, vz.nCand, -1, pts, acima, NULL, VAZ_MAX_CAND, ord);
  for (q = 0; q < nf; q++) {
    const VazCand *c = &vz.cand[ord[q]];
    ind[q] = ord[q];
    it[q].addon = c->addon;
    it[q].chave = c->url ? vazao_chave(c->url) : 0;
    it[q].medivel = c->medivel;
  }
  return nf;
}

static char hostsRapido[VAZAO_FONTES_MAX][96];
static int rapidoMedir(int i, void *u) {
  (void)u;
  return medirUmaFonte(&vz.cand[i], hostsRapido, atomic_load(&vz.nFonte));
}
static int vazCancelado(void *u) { (void)u; return atomic_load(&vz.cancelado); }
static unsigned long vazAgora(void *u) { (void)u; return SDL_GetTicks(); }
static void vazPasso(void *u, int feitos, int total) {
  (void)u; (void)feitos; (void)total;
  atomic_fetch_add(&vz.feitos, 1);
}

static void vazaoFontes(void) {
  VazItem it[VAZ_MAX_CAND];
  int ind[VAZ_MAX_CAND], fila[VAZ_MAX_CAND], nIt, q, nf;
  VazOps ops = { rapidoMedir, vazCancelado, vazAgora, NULL, NULL };
  // With one source measured, another that would go past 45 s does not start. `feitos`
  // moves in medirUmaFonte (only the measurements count for the quick bar).
  VazPlano pl = { VAZAO_FONTES_MAX, VAZ_TENTATIVAS, VAZ_ORCAMENTO_MS, 1 };
  nIt = itensDoCiclo(it, ind);
  nf = vazao_selecionar(VCM_RAPIDO, it, nIt, VAZ_MAX_CAND, fila, &vz.sel);
  // A fila carrega o indice de vz.cand, nao o de `it`.
  for (q = 0; q < nf; q++) fila[q] = ind[fila[q]];
  vazao_agendar(&pl, fila, nf, &ops, &vz.agenda);
}

// ---- FULL CYCLE AND PER ADD-ON ------------------------------------------
//
// One source at a time (vazao_agendar), each with VAZ_CICLO_JANELA_S of body and
// VAZ_CICLO_ESPERA_MS for the 1st byte. No distinct host: the cycle wants each
// source, and two from the same CDN can have very different speeds.
static int cicloMedir(int i, void *u) {
  const VazCand *c = &vz.cand[i];
  VazCicloRes *x;
  VazFonte f;
  RedeVazao r;
  VazResultado cat;
  int motivo;
  char chave[96], pub[96];
  MnRes res;
  int k = atomic_load(&vz.nCic);
  (void)u;
  if (k >= VAZ_CICLO_LISTA_MAX) return VS_FALHOU;
  x = &vz.cic[k];
  memset(x, 0, sizeof *x);
  x->addon = c->addon;
  x->altura = c->altura;
  x->dv = c->dv;
  x->tamanhoMB = c->tamanhoMB;
  snprintf(x->nome, sizeof x->nome, "%s", c->nome);
  x->necessarioKbps = vazao_necessario_kbps(c->altura, c->tamanhoMB, VAZAO_FILME_S);
  vz.tentadas++;
  res = medirNucleo(c, VAZ_CICLO_JANELA_S, NULL, 0, &f, &r, chave, pub, sizeof pub, &cat, &motivo);
  if (res == MN_CANCELADO) { atomic_store(&vz.cancelado, 1); return VS_FALHOU; }
  snprintf(x->host, sizeof x->host, "%s", pub);
  x->http = r.status;
  x->esperaMs = (int)r.esperaMs;
  if (res == MN_OK) {
    x->sit = VS_OK;
    x->r = f.r;
    x->suf = vazao_suficiencia(&f.r, x->necessarioKbps);
    printf("[vazao] ciclo %d: addon %d, %.1f Mbps (p20 %.1f), resposta %d ms\n", k + 1,
           c->addon + 1, f.r.medianaKbps / 1000.0, f.r.p20Kbps / 1000.0, x->esperaMs);
  } else {
    vz.falhas[cat]++;
    x->sit = res == MN_AVISO ? VS_AVISO : VS_FALHOU;
    logMotivo(1, k + 1, c->addon + 1, motivo);
    if (motivo == MOT_HTTP) printf("[vazao]   HTTP %d, erro %d\n", r.status, r.erro);
  }
  fflush(stdout);
  atomic_fetch_add(&vz.nCic, 1);
  return x->sit;
}

static void vazaoCiclo(void) {
  VazItem it[VAZ_MAX_CAND];
  int ind[VAZ_MAX_CAND], fila[VAZ_MAX_CAND], nIt, q, nf;
  VazOps ops = { cicloMedir, vazCancelado, vazAgora, vazPasso, NULL };
  VazPlano pl = { 0, 0, VAZ_CICLO_ORCAMENTO_MS, 0 };
  nIt = itensDoCiclo(it, ind);
  nf = vazao_selecionar(vz.ciclo, it, nIt, VAZ_CICLO_MAX, fila, &vz.sel);
  for (q = 0; q < nf; q++) fila[q] = ind[fila[q]];
  vz.nFila = nf;
  atomic_store(&vz.total, vz.nAddon + nf);
  printf("[vazao] ciclo (%s): %d medidas, %d do debrid, %d repetidas, %d fora do limite\n",
         vz.ciclo == VCM_ADDON ? "por addon" : "completo", nf, vz.sel.debrid,
         vz.sel.duplicadas, vz.sel.foraDoLimite);
  fflush(stdout);
  rede_vazao_espera(VAZ_CICLO_ESPERA_MS);
  vazao_agendar(&pl, fila, nf, &ops, &vz.agenda);
  rede_vazao_espera(0);
  // The debrid ones go at the end of the list, with the name only: "not tested (debrid)".
  if (!atomic_load(&vz.cancelado))
    for (q = 0; q < vz.nCand; q++) {
      const VazCand *c = &vz.cand[q];
      VazCicloRes *x;
      int k = atomic_load(&vz.nCic);
      if (c->medivel || k >= VAZ_CICLO_LISTA_MAX) continue;
      x = &vz.cic[k];
      memset(x, 0, sizeof *x);
      x->addon = c->addon;
      x->altura = c->altura;
      x->dv = c->dv;
      x->tamanhoMB = c->tamanhoMB;
      x->sit = VS_DEBRID;
      snprintf(x->nome, sizeof x->nome, "%s", c->nome);
      atomic_store(&vz.nCic, k + 1);
    }
}

static int vazaoWorker(void *arg) {
  int k, maior = 0, medidas = 0;
  (void)arg;
  atomic_store(&vz.fase, 1);
  vazaoAddons();
  if (!atomic_load(&vz.cancelado)) {
    atomic_store(&vz.fase, 2);
    if (vz.ciclo == VCM_RAPIDO) vazaoFontes();
    else vazaoCiclo();
  }
  for (k = 0; k < atomic_load(&vz.nCic); k++) if (vz.cic[k].sit == VS_OK) medidas++;
  if (atomic_load(&vz.cancelado)) vz.resultado = VR_CANCELADO;
  else if (vz.ciclo != VCM_RAPIDO ? medidas > 0
                                  : vazao_resumir(vz.amostra, vz.nAmostra, &vz.resumo)) vz.resultado = VR_OK;
  else {
    int algum = 0;
    for (k = 0; k < vz.nAddon; k++) if (vz.addon[k].medido) algum = 1;
    vz.resultado = !algum ? VR_SEM_ADDONS : !vz.mediveisTotal ? VR_SEM_FONTES : VR_SEM_RESPOSTA;
    // The failure that happened MOST says why; a tie keeps the first.
    for (k = VR_AVISO; k < VR_N; k++)
      if (vz.falhas[k] > maior) { maior = vz.falhas[k]; vz.resultado = (VazResultado)k; }
  }
  if (vz.resultado == VR_OK && vz.ciclo != VCM_RAPIDO)
    printf("[vazao] resultado do ciclo: %d fonte(s) medidas, %d do debrid nao testadas\n",
           medidas, vz.debridTotal);
  else if (vz.resultado == VR_OK)
    printf("[vazao] resultado: otimo %.1f Mbps, maximo %.1f Mbps (mediana %.1f, p20 %.1f, %d amostras, %d fonte(s))\n",
           vz.resumo.otimoKbps / 1000.0, vz.resumo.maximoKbps / 1000.0,
           vz.resumo.medianaKbps / 1000.0, vz.resumo.p20Kbps / 1000.0, vz.nAmostra,
           atomic_load(&vz.nFonte));
  else
    printf("[vazao] resultado: sem medida (%d)\n", (int)vz.resultado);
  fflush(stdout);
  atomic_store(&vz.estado, atomic_load(&vz.cancelado) ? 3 : 2);
  return 0;
}

// Drawing thread: copies what the thread will need (the catalog reloads, the setting
// may change) and triggers it. `modo`: the quick one (default) or one of the two of the
// cycle.
static void iniciarVazaoModo(VazCicloModo modo) {
  int i;
  if (player_aberto() || player_mini_ativo()) return;
  if (atomic_load(&vz.estado) == 1 || atomic_load(&d.estado) == 1 || d.fioSug) return;
  if (vz.fio) { SDL_WaitThread(vz.fio, NULL); vz.fio = NULL; }
  liberarCandidatas();
  memset(&vz, 0, sizeof vz);
  vz.aberto = 1;
  vz.ciclo = modo;
  vz.rede = redemarca_atual();
  vz.modo = ajustes_fonte_primeira() ? FONTEAUTO_PRIMEIRA : FONTEAUTO_MELHOR;
  // MOVIE from the catalog, which is what /stream/movie/ answers; without any, a
  // classic that every sources addon has.
  for (i = 0; i < cat_n() && vz.nTitulo < VAZ_TITULOS - 1; i++) {
    const CatItem *c = cat_item(i);
    if (!c || strncmp(c->imdb, "tt", 2) || strcmp(c->tipo, "movie")) continue;
    snprintf(vz.titulo[vz.nTitulo++], sizeof vz.titulo[0], "%s", c->imdb);
  }
  snprintf(vz.titulo[vz.nTitulo++], sizeof vz.titulo[0], "%s", "tt0111161");
  vz.nAddon = addons_n();
  if (vz.nAddon > DIAG_MAX_ADDONS) vz.nAddon = DIAG_MAX_ADDONS;
  // In the cycle the total of sources is only known after the addon phase.
  atomic_store(&vz.total, vz.nAddon + (modo == VCM_RAPIDO ? VAZAO_FONTES_MAX : 0));
  vz.inicioMs = SDL_GetTicks();
  atomic_store(&vz.estado, 1);
  vz.fio = SDL_CreateThread(vazaoWorker, "nuvio-diag-vazao", NULL);
  if (!vz.fio) {
    vz.resultado = VR_SEM_RESPOSTA;
    atomic_store(&vz.estado, 3);
  }
}

static void iniciarVazao(void) { iniciarVazaoModo(VCM_RAPIDO); }

void diagnostico_cancelar_vazao(void) {
  if (atomic_load(&vz.estado) == 1) atomic_store(&vz.cancelado, 1);
}

// BUTTONS OF THE SPEED TEST RESULT. The full cycle and the "per add-on" only appear with MORE THAN 3 direct-link sources (with 3 or fewer the quick one has already measured all there are, just skipping repeated hosts); the "per add-on" still asks for at least 2 add-ons with a source, otherwise it would be the same test.
enum { VB_RAPIDO, VB_CICLO, VB_ADDON, VB_N };
static const char *const VB_ROTULO[VB_N] = { "Testar de novo", "Ciclo completo", "Por add-on" };

static int addonsComFonte(void) {
  int i, n = 0;
  for (i = 0; i < vz.nAddon; i++) n += vz.addon[i].mediveis > 0;
  return n;
}

static int vazBotoes(int *lista) {
  int n = 0;
  lista[n++] = VB_RAPIDO;
  if (vz.mediveisTotal > VAZAO_FONTES_MAX) {
    lista[n++] = VB_CICLO;
    if (addonsComFonte() > 1) lista[n++] = VB_ADDON;
  }
  return n;
}

static void acionarVazBotao(int b) {
  iniciarVazaoModo(b == VB_CICLO ? VCM_COMPLETO : b == VB_ADDON ? VCM_ADDON : VCM_RAPIDO);
}

#define VAZ_LINHAS_RANKING 8
#ifdef NV_TOUCH_UI
static ToqueRolagem toqueRanking;
static float toqueRankingOffset;
static int toqueRankingRolar(const PonteiroRolagem *e) { return toquerol_evento(&toqueRanking, e); }
#endif

// The test ended (drawing thread). With a diagnostic report already
// built, it is rebuilt with the throughput and the "Enviar de novo" appears: the
// report that already went out did not have it.
static void concluirVazao(void) {
  if (vz.fio) { SDL_WaitThread(vz.fio, NULL); vz.fio = NULL; }
  if (atomic_load(&vz.estado) != 2 || atomic_load(&d.estado) != 2 || !d.relatorio[0] ||
      atomic_load(&d.enviando))
    return;
  montarRelatorio();
  dados_gravar("diagnostico-otimizacao.txt", d.relatorio);
  if (d.enviado) d.vazaoPendente = 1;
}

static void juntarFios(int esperarTodos) {
  if (d.fio && (esperarTodos || atomic_load(&d.estado) != 1)) {
    SDL_WaitThread(d.fio, NULL); d.fio = NULL;
  }
  if (d.fioEnvio && (esperarTodos || !atomic_load(&d.enviando))) {
    SDL_WaitThread(d.fioEnvio, NULL); d.fioEnvio = NULL;
  }
}

void diagnostico_iniciar(void) {
  // LEAVING THE SCREEN IN THE MIDDLE OF A TEST must not reset the state: the thread still
  // writes to `d`. The side bar lets you leave during the test.
  if (atomic_load(&d.estado) == 1 || atomic_load(&d.experimento) != 0 || d.fioSug || atomic_load(&d.enviando) ||
      atomic_load(&vz.estado) == 1) {
    sairTela = 0;
    // The shortcut with a speed test ALREADY running (the side bar lets you leave in the middle):
    // shows what is running, instead of starting another.
    if (velocidadePedida && atomic_load(&vz.estado) == 1) {
      vz.aberto = 1;
      soVelocidade = 1;
    }
    velocidadePedida = 0;
    return;
  }
  juntarFios(1);
#ifdef NV_TOUCH_UI
  dgPhoneReiniciar();
#endif
  free(d.cfgAntes);
  memset(&d, 0, sizeof d);
  if (vz.fio) { SDL_WaitThread(vz.fio, NULL); vz.fio = NULL; }
  memset(&vz, 0, sizeof vz);
  focoModo = 0;
  focoLinha = 0;
  sairTela = 0;
  d.intro = !apresentacaoVista();
  dados_uuid(d.id, sizeof d.id);
  soVelocidade = 0;
  if (velocidadePedida) {
    velocidadePedida = 0;
    // The presentation is NOT marked as seen: it explains the diagnostic, and
    // whoever only measured the network has not read it yet.
    d.intro = 0;
    soVelocidade = 1;
    iniciarVazao();
  }
}

void diagnostico_abrir_velocidade(void) { velocidadePedida = 1; }

// STARTUP: the approved profile is valid again, and an interrupted experiment
// (pending checkpoint) is only erased: the candidate was never written as approved, so what is valid is the .cfg from before it.
void diagnostico_recuperar_checkpoint(void) {
  char *ck = dados_ler("diagnostico-otimizacao.checkpoint");
  char *cfg;
  if (ck) {
    printf("[diagnostico] previous image profile test interrupted: candidate discarded\n");
    dados_apagar("diagnostico-otimizacao.checkpoint");
    free(ck);
  }
  cfg = dados_ler("diagnostico-otimizacao.cfg");
  if (cfg) {
    PtvPerfil pf;
    long mem = 0;
    int fixo = 0;
    tex_orcamento_info(NULL, &mem, &fixo, NULL);
    if (ptv_ler(cfg, &pf)) {
      ptv_limitar(ptv_plataforma(), mem, &pf);
      // Manual keeps its active value, but Automatico must keep
      // meaning the approved profile when the person goes back to it.
      if (fixo == 3) tex_definir_orcamento_auto_mb(pf.texMb);
      aplicarPerfilTex(&pf, fixo);
      { PtvPerfil atual;
        perfilAtual(&atual, NULL, NULL);
        printf("[diagnostico] approved image profile loaded: requested %d/%d/%d, active %d/%d/%d, budget lock %d\n",
               pf.texMb, pf.fiosRede, pf.heroiLarg,
               atual.texMb, atual.fiosRede, atual.heroiLarg, fixo); }
    }
    free(cfg);
  }
}

static void iniciarTeste(void) {
  int intro = d.intro, i, t, f;
  if (atomic_load(&d.estado) == 1 || atomic_load(&d.experimento) != 0 || d.fioSug || atomic_load(&d.enviando)) return;
  // One test at a time: the diagnostic would measure the network occupied by the throughput test.
  if (atomic_load(&vz.estado) == 1) return;
  juntarFios(1);
  free(d.cfgAntes);
  memset(&d, 0, sizeof d);
  d.intro = intro;
  d.inicioMs = SDL_GetTicks();
  dados_uuid(d.id, sizeof d.id);
  d.modo = focoModo ? DIAG_DESEMPENHO : DIAG_QUALIDADE;
  // SAMPLE COPIED HERE, on the drawing thread: the first three titles with an
  // IMDb id, and for each one the url of each artwork source (artehero returns a
  // static buffer, and the home drawing reuses it on every frame).
  for (i = 0; i < cat_n() && d.nTitulo < DIAG_MAX_TITULOS; i++) {
    const CatItem *c = cat_item(i);
    if (!c || strncmp(c->imdb, "tt", 2)) continue;
    d.titulo[d.nTitulo++] = *c;
  }
  for (t = 0; t < d.nTitulo; t++) {
    const char *c = artehero_url_card_fonte(&d.titulo[t], ajustes_hero_fonte(),
                                            ajustes_hero_arte_diferente());
    snprintf(d.cardUrl[t], sizeof d.cardUrl[t], "%s", c ? c : "");
    for (f = 1; f <= PTV_FONTE_FUNDO_MAX; f++) {
      const char *u = artehero_url_fonte(&d.titulo[t], f);
      snprintf(d.fonteUrl[t][f], sizeof d.fonteUrl[t][f], "%s", u ? u : "");
    }
    if (d.titulo[t].logo[0]) {
      const char *u = artehero_url_logo(d.titulo[t].logo);
      snprintf(d.fonteUrl[t][PTV_FONTE_LOGO], sizeof d.fonteUrl[t][PTV_FONTE_LOGO], "%s", u ? u : "");
    }
  }
  atomic_store(&d.estado, 1);
  d.fio = SDL_CreateThread(diagnosticoWorker, "nuvio-diagnostico", NULL);
  if (!d.fio) {
    snprintf(d.erro, sizeof d.erro, "%s", "Não foi possível iniciar o teste");
    atomic_store(&d.estado, 4);
  }
}

// ---------------------------------------------------------------------------
// BUTTONS OF THE RESULT SCREEN. The TV remote has no letters, and the colored ones already have
// owners (red = registration panel, green = DOM panel on Tizen, blue = Salvos): the action becomes a button navigable by left/right.

enum { B_RETESTAR, B_RESTAURAR, B_SUGESTAO, B_REENVIAR, B_VELOCIDADE, B_OBJETIVO, B_N };
static const char *const BOTAO_ROTULO[B_N] = {
  "Testar de novo", "Restaurar anterior", "Aplicar sugestão", "Enviar de novo",
  "Teste de velocidade", "Trocar objetivo"
};

static int botaoVisivel(int b) {
  switch (b) {
    case B_RESTAURAR: return d.aplicacao == DA_MANTIDO || d.aplicacao == DA_RESTAURADO_SESSAO;
    case B_SUGESTAO: return d.sugEstado == DS_PROPOSTA;
    case B_REENVIAR: return (d.envioFalhou || d.vazaoPendente) && d.relatorio[0] &&
                            !atomic_load(&d.enviando);
    default: return 1;
  }
}

static int botoesVisiveis(int *lista) {
  int b, n = 0;
  for (b = 0; b < B_N; b++) if (botaoVisivel(b)) lista[n++] = b;
  return n;
}

static void acionarBotao(int b) {
  switch (b) {
    case B_RETESTAR: iniciarTeste(); break;
    case B_RESTAURAR: restaurarManual(); break;
    case B_SUGESTAO: aplicarSugestao(); break;
    case B_REENVIAR:
      atomic_store(&d.enviando, 1);
      d.fioEnvio = SDL_CreateThread(envioWorker, "nuvio-diag-envio", NULL);
      if (!d.fioEnvio) atomic_store(&d.enviando, 0);
      break;
    case B_VELOCIDADE: iniciarVazao(); break;
    case B_OBJETIVO: atomic_store(&d.estado, 0); focoLinha = 0; break;
  }
  d.botao = 0;
}


void diagnostico_evento(const SDL_Event *e) {
#ifdef NV_TOUCH_UI
  if (toquerol_navegacao(e)) {
    if (toquerol_livre(&toqueRanking)) vz.rolagem = (int)(toqueRankingOffset / 62.0f);
    toquerol_limpar(&toqueRanking);
  }
#endif
  SDL_Keycode k;
  int estado;
  if (!e || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  estado = atomic_load(&d.estado);
  if (d.intro) {
    if (nv_tecla_voltar(e)) {
      sairTela = 1;
    } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      marcarApresentacaoVista();
      d.intro = 0;
    }
    return;
  }
  // SPEED TEST ON SCREEN: Back cancels what is running, or closes the
  // result and returns to what was there (goal or diagnostic result).
  if (vz.aberto) {
    int ve = atomic_load(&vz.estado);
    if (nv_tecla_voltar(e)) {
      if (ve == 1) atomic_store(&vz.cancelado, 1);
      else {
        vz.aberto = 0;
        // Opened by the shortcut: there is no goal or result behind it, Back returns to
        // Ajustes (app.c).
        if (soVelocidade) { soVelocidade = 0; sairTela = 1; }
      }
    } else if (ve != 1) {
      int lista[VB_N], n = vazBotoes(lista), tot = atomic_load(&vz.nCic);
      if (vz.botao >= n) vz.botao = n - 1;
      if (k == SDLK_LEFT && vz.botao > 0) vz.botao--;
      else if (k == SDLK_RIGHT && vz.botao < n - 1) vz.botao++;
      else if (k == SDLK_DOWN && vz.rolagem + VAZ_LINHAS_RANKING < tot) vz.rolagem++;
      else if (k == SDLK_UP && vz.rolagem > 0) vz.rolagem--;
      else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) acionarVazBotao(lista[vz.botao]);
    }
    return;
  }
  if (nv_tecla_voltar(e)) {
    if (estado == 1 || d.sugEstado == DS_TESTANDO) atomic_store(&d.cancelado, 1);
    else sairTela = 1;
    return;
  }
  if (estado == 1 || d.sugEstado == DS_TESTANDO) return;
  if (estado == 2) {
    int lista[B_N], n = botoesVisiveis(lista);
    if (d.botao >= n) d.botao = n - 1;
    if (k == SDLK_LEFT && d.botao > 0) { d.botao--; return; }
    if (k == SDLK_RIGHT && d.botao < n - 1) { d.botao++; return; }
    if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && n > 0) acionarBotao(lista[d.botao]);
    return;
  }
  if (estado == 0) {
    if (k == SDLK_DOWN) { focoLinha = 1; return; }
    if (k == SDLK_UP) { focoLinha = 0; return; }
    if (focoLinha == 1) {
      if (k == SDLK_RETURN || k == SDLK_KP_ENTER) iniciarVazao();
      return;
    }
  }
  if (k == SDLK_LEFT || k == SDLK_RIGHT) { focoModo = !focoModo; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) iniciarTeste();
}

void diagnostico_atualizar(float dt, Uint32 agora) {
  (void)agora;
  juntarFios(0);
  if (vz.fio && atomic_load(&vz.estado) != 1) concluirVazao();
  if (d.passe) {
    int ms = (int)(dt * 1000.0f + 0.5f);
    if (ms > d.passePior) d.passePior = ms;
  }
  if (atomic_load(&d.estado) == 1) {
    if (atomic_load(&d.cancelado)) {
      // Back in the middle: the candidate leaves before anything else.
      if (desfazerExperimento()) d.aplicacao = DA_CANCELADO;
      d.passe = 0;
      atomic_store(&d.passesProntos, 1);
    } else if (atomic_load(&d.sondasProntas) && !atomic_load(&d.passesProntos)) {
      if (!d.sugCalculada) { d.sugCalculada = 1; calcularSugestao(); }
      passesAvancar();
    }
  }
  if (d.sugEstado == DS_TESTANDO && atomic_load(&d.sugPronta)) concluirSugestao();
}

// ---------------------------------------------------------------------------
// DESENHO.

static void miniCartao(GfxRect r, int tipo, const char *rotulo) {
  TxtLinha t;
  gfx_cor(r, 18.0f / r.h, 0.11f, 0.12f, 0.15f, 1.0f);
  if (tipo == 0) {
    gfx_cor((GfxRect){ r.x + 18, r.y + 18, r.w * 0.34f, r.h - 36 }, 8.0f / r.h, 0.34f, 0.46f, 0.70f, 1.0f);
    gfx_cor((GfxRect){ r.x + r.w * 0.42f, r.y + 28, r.w * 0.48f, 10 }, 0.5f, 0.86f, 0.88f, 0.92f, 0.8f);
    gfx_cor((GfxRect){ r.x + r.w * 0.42f, r.y + 54, r.w * 0.34f, 8 }, 0.5f, 0.45f, 0.55f, 0.68f, 0.8f);
  } else if (tipo == 1) {
    int i;
    for (i = 0; i < 5; i++) {
      float bh = 24.0f + (float)((i * 17) % 54);
      gfx_cor((GfxRect){ r.x + 24.0f + i * 34.0f, r.y + r.h - 34.0f - bh, 20.0f, bh },
              0.25f, 0.30f + i * 0.06f, 0.68f, 0.70f + i * 0.04f, 1.0f);
    }
    gfx_cor((GfxRect){ r.x + 20, r.y + r.h - 30, r.w - 40, 2 }, 0.5f, 0.54f, 0.58f, 0.66f, 0.9f);
  } else {
    int i;
    for (i = 0; i < 7; i++)
      gfx_cor((GfxRect){ r.x + 18.0f + i * (r.w - 36.0f) / 7.0f, r.y + 28,
                         (r.w - 54.0f) / 7.0f, r.h - 56 },
              5.0f / r.h, i == 3 ? 0.75f : 0.28f, i == 3 ? 0.58f : 0.34f,
              i == 3 ? 0.38f : 0.42f, 1.0f);
  }
  t = txt_linha_corta(TXT_CAPTION, i18n(rotulo), 206, 210, 220, 255, r.w);
  txt_desenhar(t, r.x, r.y + r.h + 14.0f);
}

/* The screen uses the same vector primitives as the rest of the app. They are
 * equivalent to the SVGs of the web version, but do not depend on an image or external font
 * to appear on the TV's first frame. */
static void painel(GfxRect r, float ar, float ag, float ab) {
  (void)ar; (void)ag; (void)ab;
  ajustes_ui_ilha(r, 32, 0);
}

static void painelTitulo(GfxRect r, const char *titulo, const char *subtitulo) {
  ajustes_ui_kicker(titulo, r.x + 28.0f, r.y + 26.0f, 1);
  if (subtitulo)
    txt_desenhar_alpha(txt_linha_corta(TXT_AJ_SUB, i18n(subtitulo), 243, 242, 239, 255, r.w - 56.0f),
                       r.x + 28.0f, r.y + 52.0f, 0.62f);
}

static float limitePct(float n) {
  if (n < 0.0f) return 0.0f;
  if (n > 100.0f) return 100.0f;
  return n;
}

static void barraProgresso(GfxRect r, float pct, float ar, float ag, float ab,
                           int animado, Uint32 agora) {
  float w = r.w * limitePct(pct) / 100.0f;
  gfx_cor(r, 9.0f / r.h, 0.10f, 0.12f, 0.15f, 1.0f);
  if (w > 1.0f)
    gfx_cor((GfxRect){ r.x, r.y, w, r.h }, 9.0f / r.h, ar, ag, ab, 0.96f);
  // THE RUNNING SHINE stays INSIDE the fill (owner, 26/09/2026: "the moving train starts outside the bar and ends after, it is out of sync"). It
  // ran from 80 px before the bar to 80 px after the end of the fill, without clipping, and was lower and with a different radius than the bar. Now the stretch is
  // clipped at both ends of the fill and has the bar's height and radius: it reads
  // as light passing through the material, not as a loose piece on top.
  if (animado && w > 24.0f) {
    float larg = w < 240.0f ? w * 0.35f : 84.0f;
    float x0 = r.x - larg + fmodf((float)agora * 0.24f, w + larg);
    float x1 = x0 + larg;
    if (x0 < r.x) x0 = r.x;
    if (x1 > r.x + w) x1 = r.x + w;
    if (x1 - x0 > 1.0f)
      gfx_cor((GfxRect){ x0, r.y, x1 - x0, r.h }, 9.0f / r.h, 1.0f, 1.0f, 1.0f, 0.16f);
  }
}

// Bars with the LABEL OF EACH ONE below it, centered. The single label with
// spaces ("Manifestos   Catalogos...") did not match the bars in English.
static void graficoBarras(GfxRect r, const int *valores, const char *const *rotulos,
                          int n, float ar, float ag, float ab) {
  int i, maior = 1;
  float largura;
  if (n < 1) return;
  for (i = 0; i < n; i++) if (valores[i] > maior) maior = valores[i];
  largura = (r.w - (float)(n - 1) * 24.0f) / (float)n;
  gfx_cor((GfxRect){ r.x, r.y + r.h - 2.0f, r.w, 2.0f }, 1.0f, 0.25f, 0.29f, 0.36f, 0.85f);
  for (i = 0; i < n; i++) {
    float h = (r.h - 12.0f) * (float)valores[i] / (float)maior;
    float x = r.x + i * (largura + 24.0f);
    TxtLinha l = txt_linha_corta(TXT_CAPTION, i18n(rotulos[i]), 150, 160, 174, 255, largura);
    if (h < 3.0f && valores[i] > 0) h = 3.0f;
    gfx_cor((GfxRect){ x, r.y + r.h - h, largura, h }, 7.0f / (h > 7.0f ? h : 7.0f), ar, ag, ab,
            valores[i] == maior ? 0.98f : 0.58f);
    txt_desenhar(l, x + (largura - l.w) * 0.5f, r.y + r.h + 10.0f);
  }
}

// LABEL ON THE LEFT, VALUE ALIGNED TO THE RIGHT OF THE PANEL, each with its own
// maximum width. The value used to start at a fixed x (r.w - 290) and grew
// to the right: "300 MB · 0 pendentes · 0 quentes · 450 slots" crossed the
// edge and overlapped the neighboring panel (C9 capture, 22/09).
static void metrica(GfxRect r, float y, const char *rotulo, const char *valor,
                    int cr, int cg, int cb) {
  float colValor = r.w * 0.52f - 28.0f;
  TxtLinha v = txt_linha_corta(TXT_BODY, valor, cr, cg, cb, 255, colValor);
  txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(rotulo), 154, 164, 178, 255,
                               r.w - 56.0f - v.w - 24.0f),
               r.x + 28.0f, y + 3.0f);
  txt_desenhar(v, r.x + r.w - 28.0f - v.w, y);
}

static const char *gargaloPrincipal(void) {
  int artes = d.assetsMs + d.fontesMs;
  int maior = artes;
  const char *nome = "Artes, logos e fundos";
  if (d.streamMs > maior) { maior = d.streamMs; nome = "Fontes de vídeo"; }
  if (d.catalogMs > maior) { maior = d.catalogMs; nome = "Catálogos"; }
  if (d.manifestMs > maior) { maior = d.manifestMs; nome = "Manifestos"; }
  return maior > 0 ? nome : "Sem gargalo identificado";
}

static int coberturaPercentual(void) {
  int total = atomic_load(&d.total);
  int feito = atomic_load(&d.feitos);
  if (d.coberturaParcial && total > 0) return (feito * 100) / total;
  return total > 0 ? 100 : 0;
}

// The sheet centers in the area TO THE RIGHT OF THE RAIL when it is opened from inside the screen
// (the fixed rail is drawn over it afterwards). The one from the first opening comes
// from diagnostico_intro_desenhar, which covers everything including the rail: that one centers on the
// whole screen.
static void desenharApresentacao(int primeiraAbertura) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  float rail = primeiraAbertura ? 0.0f : ajustes_rail_largura_fixa();
  GfxRect cartao = { rail + (NV_TELA_W - rail - 1620.0f) * 0.5f, 136.0f, 1620.0f, 808.0f };
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor(tela, 0.0f, 0, 0, 0, 0.78f);
  gfx_vidro_ou_solido(cartao, 30.0f / cartao.h, GFX_VIDRO_DENS_MODAL, 1.0f, 0.055f, 0.058f, 0.068f, 0.98f);
  gfx_luz_canto(cartao, 30.0f / cartao.h, 160.0f, -80.0f, 620.0f, ar, ag, ab, 0.20f);
  txt_desenhar(txt_linha(TXT_TITULO2, i18n("Antes de começar"), 255, 255, 255, 255),
               cartao.x + 64.0f, cartao.y + 42.0f);
  txt_desenhar(txt_linha(TXT_BODY, i18n("O que será medido"), 178, 182, 190, 255),
               cartao.x + 64.0f, cartao.y + 124.0f);
  miniCartao((GfxRect){ cartao.x + 64.0f, cartao.y + 180.0f, 320.0f, 142.0f }, 0, "Artes, logos e fundos");
  miniCartao((GfxRect){ cartao.x + 412.0f, cartao.y + 180.0f, 320.0f, 142.0f }, 1, "Tempos, bytes e falhas");
  miniCartao((GfxRect){ cartao.x + 760.0f, cartao.y + 180.0f, 320.0f, 142.0f }, 2, "Fontes de vídeo");
  txt_bloco(TXT_BODY, i18n("O app lê manifestos e catálogos, testa artes e fontes de vídeo e compara o caminho de carregamento desta TV."),
            192, 196, 206, cartao.x + 64.0f, cartao.y + 388.0f, cartao.w - 128.0f, 34.0f, 1, 3);
  txt_bloco(TXT_BODY, i18n("Haverá testes de rede e consumo de dados. O relatório técnico será enviado automaticamente ao suporte."),
            214, 190, 170, cartao.x + 64.0f, cartao.y + 500.0f, cartao.w - 128.0f, 34.0f, 1, 3);
  txt_desenhar(txt_linha(TXT_CAPTION, i18n("Não altera assistidos, histórico, progresso ou scrobbling."), 164, 168, 178, 255),
               cartao.x + 64.0f, cartao.y + 650.0f);
  txt_desenhar(txt_linha(TXT_CAPTION,
                         i18n(primeiraAbertura ? "OK continua · Voltar fecha" : "OK começa · Voltar cancela"),
                         172, 176, 184, 255),
               cartao.x + 64.0f, cartao.y + cartao.h - 48.0f);
}

void diagnostico_intro_primeira_vez(void) {
  if (introDecidido) return;
  introDecidido = 1;
  introGlobal = !apresentacaoVista();
}

int diagnostico_intro_aberto(void) { return introGlobal; }
#ifdef NV_TOUCH_UI
int diagnostico_apresentacao_aberta(void) { return introGlobal || d.intro; }
#endif

void diagnostico_intro_dispensar(int marcarVista) {
  introDecidido = 1;
  introGlobal = 0;
  if (marcarVista) marcarApresentacaoVista();
}

void diagnostico_intro_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!introGlobal || !e || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    marcarApresentacaoVista();
    introGlobal = 0;
  } else if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
             k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    introGlobal = 0;
  }
}

void diagnostico_intro_atualizar(float dt, Uint32 agora) {
  (void)dt;
  (void)agora;
}

static void dgApresentacao(int primeiraAbertura);
void diagnostico_intro_desenhar(Uint32 agora) {
  (void)agora;
  if (introGlobal) dgApresentacao(1);
}

// "128 → 300 MB": the before and after of a parameter, with the unit translated.
static void antesDepois(char *v, size_t cap, int a, int b, const char *unidade) {
  if (a == b) snprintf(v, cap, "%d %s", b, i18n(unidade));
  else snprintf(v, cap, "%d → %d %s", a, b, i18n(unidade));
}

static void linhasDoPerfil(GfxRect r, float y, float passo, const PtvPerfil *a,
                           const PtvPerfil *b) {
  char v[96];
  antesDepois(v, sizeof v, a->texMb, b->texMb, "MB");
  metrica(r, y, "Memória para imagens", v, 220, 226, 236);
  antesDepois(v, sizeof v, a->fiosRede, b->fiosRede, "fios");
  metrica(r, y + passo, "Fios de rede das artes", v, 220, 226, 236);
  antesDepois(v, sizeof v, a->heroiLarg, b->heroiLarg, "px");
  metrica(r, y + 2.0f * passo, "Largura do fundo em tela cheia", v, 220, 226, 236);
}

// USABLE AREA OF THE SCREEN (26/09, "the diagnostic has several"). All the panels
// were measured across the whole screen, between the 80 px margins of tvOS; with the rail
// FIXED the 144 on the left belong to it, and the left panel, the title and the
// buttons were born below. x0/W come from ajustes_area_conteudo: collapsed is the
// usual 80..1840, fixed is 224..1840, and the columns split from W
// instead of hard-coded numbers.
static float areaX(void) { float x; ajustes_area_conteudo(NV_MARGEM_X, NV_MARGEM_X, &x, NULL); return x; }
static float areaW(void) { float w; ajustes_area_conteudo(NV_MARGEM_X, NV_MARGEM_X, NULL, &w); return w; }
// Two columns with the usual gap of 80: 840 + 80 + 840 across the whole screen.
static float colunaW(void) { return (areaW() - 80.0f) * 0.5f; }

static void desenharBotoes(float y, float ar, float ag, float ab) {
  int lista[B_N], n = botoesVisiveis(lista), i;
  float x = areaX(), soma = 0.0f, folga = 64.0f, vao = 20.0f;
  if (d.botao >= n) d.botao = n > 0 ? n - 1 : 0;
  // WITH SIX BUTTONS (suggestion, restore and resend together, rare) the row
  // went past the right margin: it measures before and shrinks the breathing room to fit.
  for (i = 0; i < n; i++)
    soma += (float)txt_linha(TXT_BODY, i18n(BOTAO_ROTULO[lista[i]]), 232, 236, 244, 255).w;
  if (soma + (float)n * folga + (float)(n - 1) * vao > areaW()) {
    folga = 36.0f;
    vao = 12.0f;
  }
  for (i = 0; i < n; i++) {
    int foco = i == d.botao;
    TxtLinha t = txt_linha(TXT_BODY, i18n(BOTAO_ROTULO[lista[i]]),
                           foco ? 16 : 232, foco ? 18 : 236, foco ? 22 : 244, 255);
    float w = (float)t.w + folga;
    if (foco) gfx_cor((GfxRect){ x, y, w, 60.0f }, 0.5f, ar, ag, ab, 1.0f);
    else gfx_cor((GfxRect){ x, y, w, 60.0f }, 0.5f, 0.13f, 0.15f, 0.19f, 1.0f);
    txt_desenhar(t, x + folga * 0.5f, y + (60.0f - (float)t.h) * 0.5f);
    x += w + vao;
  }
}

static const char *textoAplicacao(int *cor) {
  *cor = 0;
  switch (d.aplicacao) {
    case DA_MANTIDO: *cor = 1; return "Perfil aplicado: o reteste não piorou";
    case DA_RESTAURADO_AUTO: *cor = 2; return "Restaurado sozinho: o reteste piorou";
    case DA_IGUAL: *cor = 1; return "Esta TV já está no perfil escolhido";
    case DA_SEM_AMOSTRA: *cor = 2; return "Sem artes para comparar: nada foi aplicado";
    case DA_SEM_CHECKPOINT: *cor = 2; return "Não foi possível salvar o checkpoint";
    case DA_DESLIGADO: return "Aplicação automática desligada neste build";
    case DA_CANCELADO: *cor = 2; return "Cancelado: configuração anterior restaurada";
    case DA_RESTAURADO_MANUAL: *cor = 1; return "Configuração anterior restaurada";
    case DA_RUIDO: *cor = 1; return "Diferença dentro do ruído: o perfil atual foi mantido";
    case DA_SEM_PERFIL: *cor = 2; return "Não foi possível salvar o perfil: configuração anterior restaurada";
    case DA_LIMITADO: *cor = 2; return "Perfil limitado pela configuração: nada foi alterado";
    case DA_ALTERADO: *cor = 2; return "Configuração mudou durante o teste: perfil não salvo";
    case DA_RESTAURADO_SESSAO: *cor = 2; return "Configuração anterior restaurada só nesta sessão: falha ao salvar";
    default: return "Nada foi aplicado";
  }
}

static const char *nomeFonteAjuste(int f) {
  return f <= 0 ? "Automático" : ptv_fonte_rotulo(f);
}

static void desenharFontes(GfxRect r, float ar, float ag, float ab) {
  int f, maior = 1, lenta = 0, msLenta = -1;
  char v[96];
  int linhas = 0, linha = 0;
  float passo;
  painelTitulo(r, "Artes por fonte", "Tempo médio por arte: consulta e download");
  for (f = 1; f < PTV_N_FONTES; f++) {
    int ms = ptv_fonte_ms(&d.fonte[f]);
    if (ms > maior) maior = ms;
    if (ms > msLenta) { msLenta = ms; lenta = f; }
    if (d.fonte[f].ok || d.fonte[f].falhas) linhas++;
  }
  // NINE SOURCES DO NOT FIT at 36 px in the 180 px above the proposal: only the ones
  // that were measured (no fanart.tv key, no anime, no year for Apple,
  // the line does not even exist), with the step shrinking down to 20 px.
  passo = linhas > 5 ? 180.0f / (float)linhas : 36.0f;
  if (passo < 20.0f) passo = 20.0f;
  for (f = 1; f < PTV_N_FONTES; f++) {
    const PtvFonte *s = &d.fonte[f];
    int ms = ptv_fonte_ms(s);
    float y;
    if (!s->ok && !s->falhas && linhas > 0) continue;
    y = r.y + 90.0f + (float)(linha++) * passo;
    float bx = r.x + 190.0f, bw = r.w * 0.34f;
    int destaque = f == lenta && ms > 0;
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(ptv_fonte_rotulo(f)), destaque ? 244 : 190,
                                 destaque ? 206 : 198, destaque ? 150 : 210, 255, 150.0f),
                 r.x + 28.0f, y + 2.0f);
    gfx_cor((GfxRect){ bx, y + 8.0f, bw, 12.0f }, 0.5f, 0.10f, 0.12f, 0.15f, 1.0f);
    if (ms > 0)
      gfx_cor((GfxRect){ bx, y + 8.0f, bw * (float)ms / (float)maior, 12.0f }, 0.5f,
              destaque ? 0.95f : ar, destaque ? 0.62f : ag, destaque ? 0.36f : ab, 0.95f);
    if (!s->ok && !s->falhas) snprintf(v, sizeof v, "%s", i18n("não medida"));
    else if (ms < 0) snprintf(v, sizeof v, "%s", i18n("falhou"));
    else if (s->iguais > 0 && f <= PTV_FONTE_FUNDO_MAX)
      snprintf(v, sizeof v, i18n("%d ms · igual ao card"), ms);
    else if (s->largura > 0)
      snprintf(v, sizeof v, i18n("%d ms · %d×%d · %d falhas"), ms, s->largura, s->altura, s->falhas);
    else snprintf(v, sizeof v, i18n("%d ms · %d falhas"), ms, s->falhas);
    { TxtLinha t = txt_linha_corta(TXT_CAPTION, v, 210, 216, 226, 255, r.w - (bx - r.x) - bw - 48.0f);
      txt_desenhar(t, r.x + r.w - 28.0f - t.w, y + 2.0f); }
  }
  // THE PROPOSAL WRITTEN BEFORE ANY CHANGE: what is slow, by how much, and
  // what the button will change. The setting only changes on the button's OK.
  { float y = r.y + 276.0f, lw = r.w - 56.0f;
    char a[200], b[200];
    if (d.sugEstado == DS_PROPOSTA || d.sugEstado == DS_TESTANDO) {
      if (d.sug.motivo == PTV_MOTIVO_IGUAL && d.sug.alvo > 0)
        snprintf(a, sizeof a, i18n("Destaque em %s repete a imagem do card; %s é outra arte, %d ms."),
                 i18n(ptv_fonte_rotulo(d.sug.lenta)), i18n(ptv_fonte_rotulo(d.sug.alvo)),
                 ptv_fonte_ms(&d.fonte[d.sug.alvo]));
      else
        snprintf(a, sizeof a, i18n("Destaque em %s: %d ms por arte; %s: %d ms."),
                 i18n(ptv_fonte_rotulo(d.sug.lenta)), d.sug.msLenta,
                 i18n(ptv_fonte_rotulo(d.sug.base)), d.sug.msBase);
      if (!d.sug.diferente)
        snprintf(b, sizeof b, "%s", i18n("Vai mudar: Destaque com outra arte, de Ligado para Desligado."));
      else
        snprintf(b, sizeof b, i18n("Vai mudar: Background do hero, de %s para %s."),
                 i18n(nomeFonteAjuste(ajustes_hero_fonte())), i18n(nomeFonteAjuste(d.sug.fonte)));
      if (d.sugEstado == DS_TESTANDO) snprintf(b, sizeof b, "%s", i18n("Retestando a arte do destaque…"));
      txt_desenhar(txt_linha_corta(TXT_CAPTION, a, 244, 206, 150, 255, lw), r.x + 28.0f, y);
      txt_desenhar(txt_linha_corta(TXT_CAPTION, b, 214, 220, 230, 255, lw), r.x + 28.0f, y + 28.0f);
    } else if (d.sugEstado == DS_MANTIDA) {
      txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("Sugestão aplicada: o destaque ficou mais rápido no reteste."),
                                   170, 220, 190, 255, lw), r.x + 28.0f, y + 14.0f);
    } else if (d.sugEstado == DS_DESFEITA) {
      snprintf(a, sizeof a, i18n("Sugestão desfeita sozinha: %s"), i18n(d.sugMotivo ? d.sugMotivo : ""));
      txt_desenhar(txt_linha_corta(TXT_CAPTION, a, 240, 170, 150, 255, lw), r.x + 28.0f, y + 14.0f);
    } else {
      txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("A fonte do destaque não está mais lenta que a do card."),
                                   170, 178, 190, 255, lw), r.x + 28.0f, y + 14.0f);
    }
  }
}

// ---------------------------------------------------------------------------
// SPEED TEST SCREEN. Two panels: on the left what interests the owner
// (speed, optimal, maximum, tip), on the right where it came from (time of
// each addon and throughput of each source).

static char sepDecimal(void) { return idioma_ponto_decimal(ajustes_idioma()) ? '.' : ','; }

static const char *textoFalhaVazao(VazResultado r, const char **detalhe) {
  *detalhe = NULL;
  switch (r) {
    case VR_SEM_ADDONS: return "Nenhum add-on de fontes ativo para testar.";
    case VR_SEM_FONTES:
      *detalhe = "Torrents sem link e fontes fora de cache no debrid não são baixados.";
      return "Nenhuma fonte com link direto para medir.";
    case VR_AVISO:
      *detalhe = "O link levou a um vídeo de aviso: expirado ou fora de cache.";
      return "As fontes responderam com vídeo de aviso.";
    case VR_RECUSADO: return "O servidor da fonte recusou o download.";
    case VR_NAVEGADOR:
      *detalhe = "O servidor da fonte não libera acesso pelo app da Samsung (CORS). Nenhum número foi estimado.";
      return "Não foi possível medir o stream pelo navegador da TV.";
    case VR_CURTO: return "A fonte respondeu, mas não entregou dados suficientes.";
    case VR_CANCELADO: return "O teste foi cancelado.";
    default: return "A fonte não respondeu a tempo.";
  }
}

// "até 12 GB por filme de 2 h · 4,5 GB por episódio", for `kbps`.
static void linhaTamanho(char *dst, size_t n, const char *formatoTraduzido, int kbps) {
  char filme[16], ep[16];
  char sep = sepDecimal();
  vazao_fmt_gb(filme, sizeof filme, vazao_gb(kbps, VAZAO_FILME_S), sep);
  vazao_fmt_gb(ep, sizeof ep, vazao_gb(kbps, VAZAO_EPISODIO_S), sep);
  snprintf(dst, n, formatoTraduzido, filme, ep);
}

// ---- CICLO COMPLETO / POR ADD-ON: painel de resumo e ranking ---------------

// "4K · DV · 57,8 GB": what is known of the source by its name. Universal, no i18n.
static void selosDaFonte(char *dst, size_t n, const VazCicloRes *x) {
  char gb[16];
  size_t k = 0;
  dst[0] = 0;
  if (x->altura >= 2160) k += (size_t)snprintf(dst + k, n - k, "4K");
  else if (x->altura > 0) k += (size_t)snprintf(dst + k, n - k, "%dp", x->altura);
  if (x->dv && k < n) k += (size_t)snprintf(dst + k, n - k, "%sDV", k ? " · " : "");
  if (x->tamanhoMB > 0 && k < n) {
    vazao_fmt_gb(gb, sizeof gb, (double)x->tamanhoMB / 1024.0, sepDecimal());
    snprintf(dst + k, n - k, "%s%s GB", k ? " · " : "", gb);
  }
}

// Text and color of the verdict of a source: 0 green, 1 yellow, 2 red, 3 gray.
static const char *veredito(const VazCicloRes *x, int *cor) {
  *cor = 3;
  switch (x->sit) {
    case VS_OK:
      if (x->suf == VSU_OK) { *cor = 0; return "Toca sem parar"; }
      if (x->suf == VSU_JUSTO) { *cor = 1; return "Pode pausar"; }
      if (x->suf == VSU_NAO) { *cor = 2; return "Insuficiente"; }
      return "Sem referência";
    case VS_DEBRID: return "Não testada (debrid)";
    case VS_AVISO: *cor = 2; return "Link de aviso";
    default: *cor = 2; return "Falhou";
  }
}

static void corDoVeredito(int cor, int *r, int *g, int *b) {
  static const int C[4][3] = { { 150, 224, 174 }, { 244, 214, 150 }, { 240, 150, 140 }, { 160, 168, 180 } };
  *r = C[cor & 3][0]; *g = C[cor & 3][1]; *b = C[cor & 3][2];
}

static void desenharCicloResumo(GfxRect r, float ar, float ag, float ab, Uint32 agora) {
  int ve = atomic_load(&vz.estado), tot = atomic_load(&vz.nCic), i, ok = 0, melhor = -1;
  int fase = atomic_load(&vz.fase), feito = atomic_load(&vz.feitos), total = atomic_load(&vz.total);
  char a[200], b[40];
  float lw = r.w - 56.0f;
  const char *titulo = vz.ciclo == VCM_ADDON ? "Por add-on" : "Ciclo completo";
  for (i = 0; i < tot; i++) {
    if (vz.cic[i].sit != VS_OK) continue;
    ok++;
    if (melhor < 0 || vz.cic[i].r.medianaKbps > vz.cic[melhor].r.medianaKbps) melhor = i;
  }
  if (ve == 1) {
    float pct = total > 0 ? 100.0f * (float)feito / (float)total : 0.0f;
    if (fase == 2 && vz.fonteIniMs && total > 0) {
      float dentro = (float)(SDL_GetTicks() - vz.fonteIniMs) / (VAZ_CICLO_JANELA_S * 1000.0f);
      if (dentro > 1.0f) dentro = 1.0f;
      pct += 100.0f * dentro / (float)total;
    }
    if (pct > 99.0f) pct = 99.0f;
    painelTitulo(r, titulo, fase <= 1 ? "Perguntando as fontes a cada add-on"
                                      : "Baixando um trecho de cada fonte, uma por vez");
    snprintf(a, sizeof a, "%d%%", (int)pct);
    txt_desenhar(txt_linha(TXT_TITULO2, a, 246, 249, 255, 255), r.x + 28.0f, r.y + 100.0f);
    barraProgresso((GfxRect){ r.x + 28.0f, r.y + 190.0f, r.w - 56.0f, 20.0f }, pct, ar, ag, ab, 1, agora);
    snprintf(a, sizeof a, i18n("%d de %d"), feito < vz.nAddon ? feito : vz.nAddon, vz.nAddon);
    metrica(r, r.y + 246.0f, "Add-ons", a, 214, 220, 230);
    // "12 de 37": the source in progress counts (tot does not include it yet).
    snprintf(a, sizeof a, i18n("%d de %d"), fase == 2 && tot < vz.nFila ? tot + 1 : tot, vz.nFila);
    metrica(r, r.y + 290.0f, "Fontes medidas", a, 214, 220, 230);
    snprintf(a, sizeof a, i18n("Cada fonte é baixada por %d s, uma de cada vez, para não misturar as velocidades; os dados são descartados."),
             VAZ_CICLO_JANELA_S);
    txt_bloco(TXT_CAPTION, a, 170, 178, 190, r.x + 28.0f, r.y + r.h - 130.0f, lw, 30.0f, 1, 3);
    return;
  }
  if (vz.resultado != VR_OK && !tot) {
    const char *det, *txt = textoFalhaVazao(vz.resultado, &det);
    painelTitulo(r, titulo, "Sem medida");
    txt_bloco(TXT_BODY, i18n(txt), 244, 196, 150, r.x + 28.0f, r.y + 110.0f, lw, 36.0f, 1, 2);
    if (det) txt_bloco(TXT_CAPTION, i18n(det), 190, 196, 206, r.x + 28.0f, r.y + 176.0f, lw, 30.0f, 1, 3);
    return;
  }
  painelTitulo(r, titulo, vz.resultado == VR_CANCELADO ? "O teste foi cancelado."
                                                        : "Mediana de cada add-on e ranking das fontes");
  { float y = r.y + 96.0f;
    if (melhor >= 0) {
      vazao_fmt_mbps(b, sizeof b, vz.cic[melhor].r.medianaKbps, sepDecimal());
      snprintf(a, sizeof a, i18n("%s Mbps"), b);
      metrica(r, y, "Mais rápida", a, 170, 222, 190);
      y += 40.0f;
    }
    snprintf(a, sizeof a, i18n("%d de %d"), ok, vz.nFila);
    metrica(r, y, "Fontes medidas", a, 214, 220, 230);
    y += 40.0f;
    if (vz.debridTotal > 0) {
      snprintf(a, sizeof a, "%d", vz.debridTotal);
      metrica(r, y, "Não testadas (debrid)", a, 244, 214, 150);
      y += 40.0f;
    }
    if (vz.sel.foraDoLimite > 0) {
      snprintf(a, sizeof a, "%d", vz.sel.foraDoLimite);
      metrica(r, y, "Fora do limite", a, 244, 214, 150);
      y += 40.0f;
    }
    if (vz.agenda.restantes > 0 && vz.resultado != VR_CANCELADO) {
      snprintf(a, sizeof a, "%d", vz.agenda.restantes);
      metrica(r, y, "Não testadas (tempo)", a, 244, 214, 150);
      y += 40.0f;
    }
    // Median of each addon (the median of the medians of its sources).
    txt_desenhar(txt_linha(TXT_BODY, i18n("Mediana por add-on"), 238, 242, 248, 255), r.x + 28.0f, y + 12.0f);
    y += 58.0f;
    { int meds[DIAG_MAX_ADDONS], usa[DIAG_MAX_ADDONS], maior = 1, linhas = 0;
      float fim = r.y + r.h - 130.0f;
      for (i = 0; i < vz.nAddon; i++) {
        meds[i] = vazao_mediana_addon(vz.cic, tot, i, &usa[i]);
        if (meds[i] > maior) maior = meds[i];
      }
      for (i = 0; i < vz.nAddon && y + 32.0f <= fim; i++) {
        float bx = r.x + 200.0f, bw = r.w * 0.22f;
        TxtLinha t;
        if (!usa[i]) continue;
        linhas++;
        txt_desenhar(txt_linha_corta(TXT_CAPTION, addons_nome(i), 190, 198, 210, 255, 160.0f), r.x + 28.0f, y + 2.0f);
        gfx_cor((GfxRect){ bx, y + 8.0f, bw, 12.0f }, 0.5f, 0.10f, 0.12f, 0.15f, 1.0f);
        gfx_cor((GfxRect){ bx, y + 8.0f, bw * (float)meds[i] / (float)maior, 12.0f }, 0.5f, ar, ag, ab, 0.95f);
        vazao_fmt_mbps(b, sizeof b, meds[i], sepDecimal());
        snprintf(a, sizeof a, i18n("%s Mbps · %d fonte(s)"), b, usa[i]);
        t = txt_linha_corta(TXT_CAPTION, a, 210, 216, 226, 255, r.w - (bx - r.x) - bw - 48.0f);
        txt_desenhar(t, r.x + r.w - 28.0f - t.w, y + 2.0f);
        y += 34.0f;
      }
      if (!linhas)
        txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("Nenhuma fonte medida."), 170, 178, 190, 255, lw),
                     r.x + 28.0f, y);
    } }
  txt_bloco(TXT_CAPTION,
            i18n(vz.debridTotal > 0
                     ? "Fontes que exigem o debrid baixar o arquivo (fora de cache ou só torrent) não são testadas: isso criaria transferências e gastaria a cota."
                     : "4K pede cerca de 25 Mbps, 1080p 8 e 720p 4; o tamanho do arquivo no nome refina a conta."),
            160, 170, 182, r.x + 28.0f, r.y + r.h - 100.0f, lw, 30.0f, 1, 3);
}

static void desenharCicloRanking(GfxRect r, float ar, float ag, float ab) {
  int ordem[VAZ_CICLO_LISTA_MAX], tot = atomic_load(&vz.nCic), i, pos = 0, max;
  int ve = atomic_load(&vz.estado);
  char a[200], b[40], selos[96];
  painelTitulo(r, "Ranking das fontes", vz.ciclo == VCM_ADDON ? "Melhor fonte de cada add-on"
                                                              : "Da mais rápida para a mais lenta");
  if (tot < 1) {
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(ve == 1 ? "Medindo…" : "Nenhuma fonte medida."),
                                 170, 178, 190, 255, r.w - 56.0f), r.x + 28.0f, r.y + 98.0f);
    return;
  }
  vazao_ordenar(vz.cic, tot, ordem);
  for (i = 0; i < tot; i++) if (vz.cic[ordem[i]].sit == VS_OK) pos = i + 1;
  max = tot - VAZ_LINHAS_RANKING;
  if (max < 0) max = 0;
  if (vz.rolagem > max) vz.rolagem = max;
  int primeira = vz.rolagem, quantidade = VAZ_LINHAS_RANKING;
  float resto = 0.0f;
#ifdef NV_TOUCH_UI
  if (!toquerol_livre(&toqueRanking)) toqueRankingOffset = vz.rolagem * 62.0f;
  toquerol_vincular(&toqueRanking, (GfxRect){r.x + 28.0f, r.y + 96.0f, r.w - 56.0f, VAZ_LINHAS_RANKING * 62.0f},
                   gfx_escala(), 0.0f, max * 62.0f, 1, &toqueRankingOffset);
  ponteiro_rolagem(toqueRankingRolar);
  primeira = (int)(toqueRankingOffset / 62.0f);
  vz.rolagem = primeira;
  resto = toqueRankingOffset - primeira * 62.0f;
  quantidade++;
  gfx_recorte(r.x + 28.0f, r.y + 96.0f, r.w - 56.0f, VAZ_LINHAS_RANKING * 62.0f);
#endif
  for (i = primeira; i < tot && i < primeira + quantidade; i++) {
    const VazCicloRes *x = &vz.cic[ordem[i]];
    float y = r.y + 96.0f + (float)(i - primeira) * 62.0f - resto;
    float esq1, esq2;
    int cor, cr, cg, cb;
    const char *vt = veredito(x, &cor);
    TxtLinha t, mb = { 0 }, vd;
    corDoVeredito(cor, &cr, &cg, &cb);
    if (i > vz.rolagem)
      gfx_cor((GfxRect){ r.x + 28.0f, y - 3.0f, r.w - 56.0f, 1.0f }, 1.0f, 0.20f, 0.23f, 0.29f, 0.7f);
    // Right: the throughput (or the reason for none) and the verdict. Each line on the left gets
    // what is left OVER it: the one below has the verdict, which is wider.
    if (x->sit == VS_OK) {
      vazao_fmt_mbps(b, sizeof b, x->r.medianaKbps, sepDecimal());
      snprintf(a, sizeof a, i18n("%s Mbps"), b);
      mb = txt_linha_corta(TXT_BODY, a, 238, 242, 248, 255, r.w * 0.3f);
      txt_desenhar(mb, r.x + r.w - 28.0f - mb.w, y);
    }
    vd = txt_linha_corta(TXT_CAPTION, i18n(vt), cr, cg, cb, 255, r.w * 0.3f);
    txt_desenhar(vd, r.x + r.w - 28.0f - vd.w, y + 32.0f);
    esq1 = r.w - 56.0f - (float)mb.w - 20.0f;
    esq2 = r.w - 56.0f - (float)vd.w - 20.0f;
    // Esquerda: "#1  Addon · nome da fonte" e, embaixo, selos, host e resposta.
    if (x->sit == VS_OK) snprintf(a, sizeof a, "#%d  %s · %s", i + 1, addons_nome(x->addon), x->nome);
    else snprintf(a, sizeof a, "%s · %s", addons_nome(x->addon), x->nome);
    txt_desenhar(txt_linha_corta(TXT_CAPTION, a, 232, 236, 244, 255, x->sit == VS_OK ? esq1 : esq2),
                 r.x + 28.0f, y + 2.0f);
    selosDaFonte(selos, sizeof selos, x);
    snprintf(a, sizeof a, "%s", selos);
    if (x->host[0]) {
      size_t k = strlen(a);
      snprintf(a + k, sizeof a - k, "%s%s", k ? " · " : "", x->host);
    }
    if (x->sit == VS_OK) {
      size_t k = strlen(a);
      char ms[48];
      snprintf(ms, sizeof ms, i18n("resposta %d ms"), x->esperaMs);
      snprintf(a + k, sizeof a - k, "%s%s", k ? " · " : "", ms);
    }
    t = txt_linha_corta(TXT_CAPTION, a, 150, 160, 174, 255, esq2);
    txt_desenhar(t, r.x + 28.0f, y + 32.0f);
  }
#ifdef NV_TOUCH_UI
  gfx_sem_recorte();
#endif
  if (tot > VAZ_LINHAS_RANKING) {
    snprintf(a, sizeof a, i18n("linhas %d-%d de %d"), vz.rolagem + 1,
             vz.rolagem + VAZ_LINHAS_RANKING < tot ? vz.rolagem + VAZ_LINHAS_RANKING : tot, tot);
    txt_desenhar(txt_linha_corta(TXT_CAPTION, a, 150, 160, 174, 255, r.w - 56.0f), r.x + 28.0f, r.y + r.h - 34.0f);
  }
  (void)ar; (void)ag; (void)ab; (void)pos;
}

static void desenharVazBotoes(float y, float ar, float ag, float ab) {
  int lista[VB_N], n = vazBotoes(lista), i;
  float x = areaX();
  if (vz.botao >= n) vz.botao = n - 1;
  for (i = 0; i < n; i++) {
    int foco = i == vz.botao;
    TxtLinha t = txt_linha(TXT_BODY, i18n(VB_ROTULO[lista[i]]),
                           foco ? 16 : 232, foco ? 18 : 236, foco ? 22 : 244, 255);
    float w = (float)t.w + 64.0f;
    if (foco) gfx_cor((GfxRect){ x, y, w, 60.0f }, 0.5f, ar, ag, ab, 1.0f);
    else gfx_cor((GfxRect){ x, y, w, 60.0f }, 0.5f, 0.13f, 0.15f, 0.19f, 1.0f);
    txt_desenhar(t, x + 32.0f, y + (60.0f - (float)t.h) * 0.5f);
    x += w + 20.0f;
  }
}

static void desenharVazaoResumo(GfxRect r, float ar, float ag, float ab, Uint32 agora) {
  int ve = atomic_load(&vz.estado);
  char a[200], b[32], c[32];
  float lw = r.w - 56.0f;
  if (vz.ciclo != VCM_RAPIDO) { desenharCicloResumo(r, ar, ag, ab, agora); return; }
  if (ve == 1) {
    int feito = atomic_load(&vz.feitos), total = atomic_load(&vz.total);
    int fase = atomic_load(&vz.fase), nf = atomic_load(&vz.nFonte);
    float pct = total > 0 ? 100.0f * (float)feito / (float)total : 0.0f;
    // Inside the source being measured, the window's time moves the bar.
    if (fase == 2 && nf < VAZAO_FONTES_MAX && vz.fonteIniMs && total > 0) {
      float dentro = (float)(SDL_GetTicks() - vz.fonteIniMs) / (VAZ_JANELA_S * 1000.0f);
      if (dentro > 1.0f) dentro = 1.0f;
      pct += 100.0f * dentro / (float)total;
    }
    if (pct > 99.0f) pct = 99.0f;
    painelTitulo(r, "Teste de velocidade", fase <= 1 ? "Perguntando as fontes a cada add-on"
                                                      : "Baixando um trecho de cada fonte");
    snprintf(a, sizeof a, "%d%%", (int)pct);
    txt_desenhar(txt_linha(TXT_TITULO2, a, 246, 249, 255, 255), r.x + 28.0f, r.y + 100.0f);
    barraProgresso((GfxRect){ r.x + 28.0f, r.y + 190.0f, r.w - 56.0f, 20.0f }, pct, ar, ag, ab, 1, agora);
    snprintf(a, sizeof a, i18n("%d de %d"), feito < vz.nAddon ? feito : vz.nAddon, vz.nAddon);
    metrica(r, r.y + 246.0f, "Add-ons", a, 214, 220, 230);
    snprintf(a, sizeof a, i18n("%d de %d"), nf, VAZAO_FONTES_MAX);
    metrica(r, r.y + 290.0f, "Fontes medidas", a, 214, 220, 230);
    txt_bloco(TXT_CAPTION, i18n("Baixa por 8 s até 3 fontes de servidores diferentes, começando no meio do arquivo; os dados são descartados."),
              170, 178, 190, r.x + 28.0f, r.y + r.h - 110.0f, lw, 30.0f, 1, 2);
    return;
  }
  if (vz.resultado != VR_OK) {
    const char *det, *txt = textoFalhaVazao(vz.resultado, &det);
    painelTitulo(r, "Teste de velocidade", "Sem medida");
    txt_bloco(TXT_BODY, i18n(txt), 244, 196, 150, r.x + 28.0f, r.y + 110.0f, lw, 36.0f, 1, 2);
    if (det) txt_bloco(TXT_CAPTION, i18n(det), 190, 196, 206, r.x + 28.0f, r.y + 176.0f, lw, 30.0f, 1, 3);
    snprintf(a, sizeof a, i18n("%d de %d"), vz.tentadas, VAZ_TENTATIVAS);
    metrica(r, r.y + 290.0f, "Fontes tentadas", a, 214, 220, 230);
    return;
  }
  painelTitulo(r, "Teste de velocidade", "Tamanho de arquivo que toca sem parar nesta TV");
  vazao_fmt_mbps(b, sizeof b, vz.resumo.medianaKbps, sepDecimal());
  vazao_fmt_mbps(c, sizeof c, vz.resumo.p20Kbps, sepDecimal());
  snprintf(a, sizeof a, i18n("Velocidade: %s Mbps (pior trecho %s Mbps)"), b, c);
  txt_desenhar(txt_linha_corta(TXT_BODY, a, 238, 242, 248, 255, lw), r.x + 28.0f, r.y + 104.0f);

  linhaTamanho(a, sizeof a, i18n("Ótimo: até %s GB por filme de 2 h · %s GB por episódio"), vz.resumo.otimoKbps);
  txt_desenhar(txt_linha_corta(TXT_BODY, a, 170, 222, 190, 255, lw), r.x + 28.0f, r.y + 170.0f);
  vazao_fmt_mbps(b, sizeof b, vz.resumo.otimoKbps, sepDecimal());
  snprintf(a, sizeof a, i18n("Arquivos de até %s Mbps tocam sem parar, mesmo nos piores trechos."), b);
  txt_desenhar(txt_linha_corta(TXT_CAPTION, a, 170, 178, 190, 255, lw), r.x + 28.0f, r.y + 210.0f);

  linhaTamanho(a, sizeof a, i18n("Máximo: até %s GB por filme de 2 h · %s GB por episódio"), vz.resumo.maximoKbps);
  txt_desenhar(txt_linha_corta(TXT_BODY, a, 244, 214, 150, 255, lw), r.x + 28.0f, r.y + 270.0f);
  vazao_fmt_mbps(b, sizeof b, vz.resumo.maximoKbps, sepDecimal());
  snprintf(a, sizeof a, i18n("Até %s Mbps toca, mas pode pausar quando a rede cai."), b);
  txt_desenhar(txt_linha_corta(TXT_CAPTION, a, 170, 178, 190, 255, lw), r.x + 28.0f, r.y + 310.0f);

  txt_desenhar(txt_linha_corta(TXT_BODY, i18n(vazao_dica(vz.resumo.otimoKbps)),
                               (int)(ar * 255.0f), (int)(ag * 255.0f), (int)(ab * 255.0f), 255, lw),
               r.x + 28.0f, r.y + 380.0f);
  snprintf(a, sizeof a, i18n("%d de %d tentadas · %d segundos"), atomic_load(&vz.nFonte),
           vz.tentadas, vz.nAmostra);
  metrica(r, r.y + 450.0f, "Fontes medidas", a, 214, 220, 230);
  txt_bloco(TXT_CAPTION, i18n("Filme de 2 h e episódio de 45 min; o tamanho do arquivo aparece no nome da fonte."),
            160, 170, 182, r.x + 28.0f, r.y + r.h - 80.0f, lw, 30.0f, 1, 2);
}

static void desenharVazaoOrigem(GfxRect r, float ar, float ag, float ab) {
  int i, linha = 0, medidos = 0, nf = atomic_load(&vz.nFonte), maiorMs = 1;
  int ve = atomic_load(&vz.estado);
  char val[96];
  painelTitulo(r, "Add-ons e fontes", "Resposta de cada add-on e vazão de cada fonte");
  for (i = 0; i < vz.nAddon; i++) {
    if (vz.addon[i].medido) medidos++;
    if (vz.addon[i].ms > maiorMs) maiorMs = vz.addon[i].ms;
  }
  // During the addon phase the numbers are still being written by the thread; they only appear after it.
  if (ve == 1 && atomic_load(&vz.fase) < 2) medidos = 0;
  for (i = 0; i < vz.nAddon && linha < 7 && medidos; i++) {
    const VazAddon *a = &vz.addon[i];
    float y = r.y + 96.0f + (float)linha * 36.0f, bx = r.x + 210.0f, bw = r.w * 0.18f;
    TxtLinha t;
    if (!a->medido) continue;
    linha++;
    txt_desenhar(txt_linha_corta(TXT_CAPTION, addons_nome(i), 190, 198, 210, 255, 170.0f),
                 r.x + 28.0f, y + 2.0f);
    gfx_cor((GfxRect){ bx, y + 8.0f, bw, 12.0f }, 0.5f, 0.10f, 0.12f, 0.15f, 1.0f);
    if (a->ok)
      gfx_cor((GfxRect){ bx, y + 8.0f, bw * (float)a->ms / (float)maiorMs, 12.0f }, 0.5f,
              ar, ag, ab, 0.95f);
    if (a->ok) snprintf(val, sizeof val, i18n("%d ms · %d fontes"), a->ms, a->fontes);
    else if (a->http) snprintf(val, sizeof val, i18n("HTTP %d"), a->http);
    else snprintf(val, sizeof val, "%s", i18n("falhou"));
    t = txt_linha_corta(TXT_CAPTION, val, 210, 216, 226, 255, r.w - (bx - r.x) - bw - 48.0f);
    txt_desenhar(t, r.x + r.w - 28.0f - t.w, y + 2.0f);
  }
  if (!linha)
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(ve == 1 ? "Medindo…" : "Nenhum add-on de fontes respondeu."),
                                 170, 178, 190, 255, r.w - 56.0f), r.x + 28.0f, r.y + 98.0f);
  // Throughput of each measured source: median in bars, with the number below.
  { float y = r.y + 372.0f;
    txt_desenhar(txt_linha(TXT_BODY, i18n("Vazão por fonte"), 238, 242, 248, 255), r.x + 28.0f, y);
    if (nf > 0) {
      int valores[VAZAO_FONTES_MAX];
      char rot[VAZAO_FONTES_MAX][32], b[16];
      const char *rotulos[VAZAO_FONTES_MAX];
      for (i = 0; i < nf; i++) {
        vazao_fmt_mbps(b, sizeof b, vz.fonte[i].r.medianaKbps, sepDecimal());
        snprintf(rot[i], sizeof rot[i], "%s Mbps", b);
        rotulos[i] = rot[i];
        valores[i] = vz.fonte[i].r.medianaKbps;
      }
      // Width by the number of sources: a single bar filling the whole panel
      // looked like a block, not a measurement.
      { float gw = (float)nf * 170.0f + (float)(nf - 1) * 24.0f;
        if (gw > r.w - 64.0f) gw = r.w - 64.0f;
        graficoBarras((GfxRect){ r.x + 32.0f, y + 48.0f, gw, 110.0f }, valores, rotulos, nf, ar, ag, ab); }
    } else {
      txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(ve == 1 ? "Medindo…" : "Nenhuma fonte medida."),
                                   170, 178, 190, 255, r.w - 56.0f), r.x + 28.0f, y + 48.0f);
    }
  }
}

static void desenharVazao(float y0, float ar, float ag, float ab, Uint32 agora) {
  // 1080 + 20 + 660 across the whole screen; with the rail fixed both shrink in the
  // same proportion (991 and 605), and the origin panel stays on the right.
  float x0 = areaX(), we = (areaW() - 20.0f) * (1080.0f / 1740.0f);
  GfxRect esq = { x0, y0, we, 640.0f };
  GfxRect dir = { x0 + we + 20.0f, y0, areaW() - 20.0f - we, 640.0f };
  int ve = atomic_load(&vz.estado);
  painel(esq, ar, ag, ab);
  painel(dir, ar, ag, ab);
  desenharVazaoResumo(esq, ar, ag, ab, agora);
  if (vz.ciclo != VCM_RAPIDO) desenharCicloRanking(dir, ar, ag, ab);
  else desenharVazaoOrigem(dir, ar, ag, ab);
  if (ve != 1) desenharVazBotoes(y0 + 660.0f, ar, ag, ab);
  txt_desenhar(txt_linha(TXT_CAPTION,
                         i18n(ve == 1 ? "Voltar cancela o teste"
                              : vz.ciclo != VCM_RAPIDO || vz.mediveisTotal > VAZAO_FONTES_MAX
                                  ? "Esquerda/direita escolhe · OK inicia · cima/baixo rola · Voltar fecha"
                                  : "OK testa de novo · Voltar fecha"),
                         172, 176, 184, 255),
               x0, y0 + (ve != 1 ? 736.0f : 668.0f));
}

// POINTER (#99). The targets of the islands put the focus on the SAME variables as the arrows
// (focoModo/focoLinha in the goal, d.botao in the result, vz.botao in the
// speed test); the OK of the click follows the usual path. Focus only:
// nothing opens, nothing runs, and what is already in focus is not touched.
static int dgPonteiroLivre(void) {
  return !d.intro && !introGlobal && !sairTela;
}
// Goal card: hover and click only CHOOSE the mode (activating it itself); the keyboard's OK on
// that row starts the test, but a click on the card must not trigger eight minutes of network.
static void ponteiroModo(int i, int b) {
  (void)b;
  if (!dgPonteiroLivre() || vz.aberto || atomic_load(&d.estado) != 0 || i < 0 || i > 1) return;
  if (focoModo == i && !focoLinha) return;
  focoModo = i; focoLinha = 0;
}
// Os dois botoes do objetivo: linha 0 = "Iniciar diagnostico", 1 = "Teste
// de velocidade".
static void ponteiroLinhaObj(int l, int b) {
  (void)b;
  if (!dgPonteiroLivre() || vz.aberto || atomic_load(&d.estado) != 0 || l < 0 || l > 1) return;
  focoLinha = l;
}
static void ponteiroBotaoRes(int i, int b) {
  int lista[B_N];
  (void)b;
  if (!dgPonteiroLivre() || vz.aberto || atomic_load(&d.estado) != 2 || d.sugEstado == DS_TESTANDO) return;
  if (i < 0 || i >= botoesVisiveis(lista)) return;
  d.botao = i;
}
static void ponteiroBotaoVaz(int i, int b) {
  int lista[VB_N];
  (void)b;
  if (!vz.aberto || atomic_load(&vz.estado) == 1 || i < 0 || i >= vazBotoes(lista)) return;
  vz.botao = i;
}
int diagnostico_teste_foco(int *modo, int *linha, int *botao, int *vzBotao) {
  if (modo) *modo = focoModo;
  if (linha) *linha = focoLinha;
  if (botao) *botao = d.botao;
  if (vzBotao) *vzBotao = vz.botao;
  return atomic_load(&d.estado);
}

static void diagnosticoAntigo(Uint32 agora);
#include "diagnostico_ilha.inc"

void diagnostico_desenhar(Uint32 agora) {
#ifdef NV_TOUCH_UI
  toqueRanking.offset = NULL;
  if (telefoneui_ativo()) {
    float anterior = gfx_escala();
    gfx_escala_sair(gfx_escala_ui());
    dgTelefone(agora);
    gfx_escala_sair(anterior);
    if (d.intro) { ponteiro_camada(); dgApresentacao(0); }
    return;
  }
#endif
  // GLASS UI: as ilhas de diagnostico_ilha.inc sobre a arte, como Ajustes.
  { int est = atomic_load(&d.estado);
    ajustes_ui_fundo();
    if (vz.aberto) {
      if (vz.ciclo == VCM_RAPIDO && atomic_load(&vz.estado) != 1 && vz.resultado == VR_OK) dgVazaoResultado(agora);
      else dgVazaoGenerico(agora);
      return;
    }
    if (est == 0) {
      if (d.intro) gfx_opacidade_grupo = 0.16f;   // the screen STEPS BACK behind the modal
      dgObjetivo();
      gfx_opacidade_grupo = 1.0f;
      if (d.intro) { ponteiro_camada(); dgApresentacao(0); }
      return;
    }
    if (est == 1) { dgAndamento(agora); return; }
    if (est == 2) {
      if (d.intro) gfx_opacidade_grupo = 0.16f;
      dgResultado();
      gfx_opacidade_grupo = 1.0f;
      if (d.intro) { ponteiro_camada(); dgApresentacao(0); }
      return;
    }
  }
  diagnosticoAntigo(agora);
}

static void diagnosticoAntigo(Uint32 agora) {
  int estado = atomic_load(&d.estado);
  int feito = atomic_load(&d.feitos), total = atomic_load(&d.total);
  int itens = 0, pend = 0, quentes = 0, fios = 0, fiosMax = 0;
  long bytes = 0, bytesQuentes = 0, memTotal = 0, limite = 0;
  float ar, ag, ab, yConteudo, x0 = areaX(), W = areaW(), cw = colunaW();
  char v[160];
  ajustes_acento(&ar, &ag, &ab);
  tex_estatisticas(&itens, &pend, &bytes, &quentes, &bytesQuentes);
  tex_orcamento_info(NULL, &memTotal, NULL, NULL);
  limite = tex_orcamento_bytes();
  tex_threads_info(&fios, &fiosMax);
  // THE SUBTITLE BELOW THE TITLE BY THE MEASURED HEIGHT, not by a hard-coded +52: TITULO1 is taller than 52 and the phrase was drawn over it (C9).
  { TxtLinha tit = txt_linha(TXT_TITULO1, i18n("Diagnóstico e otimização"), 255, 255, 255, 255);
    TxtLinha sub = txt_linha_corta(TXT_BODY, i18n("Teste os addons, artes e fontes desta TV; o relatório é enviado ao suporte."),
                                   178, 182, 190, 255, W);
    txt_desenhar(tit, x0, NV_MARGEM_Y);
    txt_desenhar(sub, x0, NV_MARGEM_Y + (float)tit.h + 4.0f);
    yConteudo = NV_MARGEM_Y + (float)tit.h + 4.0f + (float)sub.h + 28.0f;
    if (yConteudo < 196.0f) yConteudo = 196.0f; }

  if (vz.aberto) {
    desenharVazao(yConteudo, ar, ag, ab, agora);
  } else if (estado == 0) {
    GfxRect esq = { x0, yConteudo, cw, 880.0f - yConteudo };
    GfxRect dir = { x0 + cw + 80.0f, yConteudo, cw, 880.0f - yConteudo };
    // Os dois cartoes de objetivo repartem o painel: 380 + 24 + 380 nos 840.
    float oc = (esq.w - 56.0f - 24.0f) * 0.5f;
    static const char *const PASSOS[5] = {
      "Manifestos, catálogos e fontes de vídeo dos add-ons",
      "Cada fonte de arte: catálogo, Metahub, TMDB, Trakt, Apple TV, fanart.tv, anime e logo",
      "As mesmas artes pelo cache, com o perfil atual",
      "Aplica o candidato e mede as mesmas artes de novo",
      "Aplica só se ajudar; senão restaura o perfil anterior",
    };
    PtvPerfil atual, cand;
    int travado, i;
    long mem;
    perfilAtual(&atual, &travado, &mem);
    ptv_candidato(ptv_plataforma(), mem, focoModo ? PTV_DESEMPENHO : PTV_QUALIDADE,
                  travado, &cand);
    painel(esq, ar, ag, ab);
    painel(dir, ar, ag, ab);
    painelTitulo(esq, "Objetivo", "Esquerda e direita escolhem o objetivo");
    for (i = 0; i < 2; i++) {
      GfxRect c = { esq.x + 28.0f + i * (oc + 24.0f), esq.y + 100.0f, oc, 196.0f };
      int foco = focoModo == i && !focoLinha;
      gfx_cor(c, 18.0f / c.h, foco ? ar : 0.10f, foco ? ag : 0.12f, foco ? ab : 0.15f, 0.98f);
      txt_desenhar(txt_linha(TXT_BODY, i18n(i ? "Desempenho" : "Qualidade"),
                             foco ? 16 : 244, foco ? 18 : 246, foco ? 22 : 250, 255),
                   c.x + 24.0f, c.y + 22.0f);
      txt_bloco(TXT_CAPTION, i18n(i ? "Fontes mais leves, menos antecipação e menor pressão de memória"
                                    : "Nitidez na resolução exibida e preferências atuais preservadas"),
                foco ? 24 : 178, foco ? 26 : 184, foco ? 30 : 194,
                c.x + 24.0f, c.y + 72.0f, c.w - 48.0f, 30.0f, 1, 3);
    }
    txt_desenhar(txt_linha(TXT_BODY, i18n("Candidato desta rodada"), 238, 242, 248, 255),
                 esq.x + 28.0f, esq.y + 326.0f);
    linhasDoPerfil(esq, esq.y + 372.0f, 40.0f, &atual, &cand);
    txt_bloco(TXT_CAPTION, i18n("Se o reteste da mesma amostra piorar, o perfil anterior volta sozinho e a tela diz o motivo."),
              170, 178, 190, esq.x + 28.0f, esq.y + 508.0f, esq.w - 56.0f, 30.0f, 1, 2);
    if (travado)
      txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("A memória para imagens foi escolhida em Ajustes e não muda."),
                                   244, 218, 152, 255, esq.w - 56.0f), esq.x + 28.0f, esq.y + 580.0f);
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("Até 3 títulos, 6 fontes e 12 imagens; limite de 8 minutos"),
                                 160, 170, 182, 255, esq.w - 56.0f), esq.x + 28.0f, esq.h + esq.y - 50.0f);
    painelTitulo(dir, "Como funciona", "Cinco etapas, nesta ordem");
    for (i = 0; i < 5; i++) {
      float y = dir.y + 100.0f + i * 58.0f;
      char n[4];
      snprintf(n, sizeof n, "%d", i + 1);
      gfx_cor((GfxRect){ dir.x + 28.0f, y, 38.0f, 38.0f }, 0.5f, ar, ag, ab, 0.9f);
      { TxtLinha t = txt_linha(TXT_CAPTION, n, 16, 18, 22, 255);
        txt_desenhar(t, dir.x + 28.0f + (38.0f - t.w) * 0.5f, y + (38.0f - t.h) * 0.5f); }
      txt_desenhar(txt_linha_corta(TXT_BODY, i18n(PASSOS[i]), 220, 226, 236, 255, dir.w - 120.0f),
                   dir.x + 84.0f, y + 2.0f);
    }
    txt_bloco(TXT_CAPTION, i18n("O relatório compacto é guardado localmente e só fica como enviado após confirmação do servidor."),
              170, 178, 190, dir.x + 28.0f, dir.y + 410.0f, dir.w - 56.0f, 30.0f, 1, 2);
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("Não altera assistidos, histórico, progresso ou scrobbling."),
                                 160, 170, 182, 255, dir.w - 56.0f), dir.x + 28.0f, dir.h + dir.y - 50.0f);
    { TxtLinha ok = txt_linha(TXT_BODY, i18n(focoLinha ? "OK inicia o teste de velocidade"
                                                       : "OK inicia o diagnóstico"),
                              ar * 255.0f, ag * 255.0f, ab * 255.0f, 255);
      int foco = focoLinha == 1;
      TxtLinha t = txt_linha(TXT_BODY, i18n("Teste de velocidade"), foco ? 16 : 232,
                             foco ? 18 : 236, foco ? 22 : 244, 255);
      float w = (float)t.w + 64.0f, x = x0 + W - w;
      txt_desenhar(ok, x0, 930.0f);
      // Cut BEFORE the button: with the rail fixed the line lost 144 and the tip touched it.
      txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(focoLinha ? "Para cima volta ao objetivo · Voltar sai"
                                                               : "Para baixo: teste de velocidade · Voltar sai"),
                                   172, 176, 184, 255, x - 32.0f - (x0 + ok.w + 32.0f)),
                   x0 + ok.w + 32.0f, 934.0f);
      // The same button as on the result screen (desenharBotoes), on the right.
      if (foco) gfx_cor((GfxRect){ x, 910.0f, w, 60.0f }, 0.5f, ar, ag, ab, 1.0f);
      else gfx_cor((GfxRect){ x, 910.0f, w, 60.0f }, 0.5f, 0.13f, 0.15f, 0.19f, 1.0f);
      txt_desenhar(t, x + 32.0f, 910.0f + (60.0f - (float)t.h) * 0.5f); }
  } else if (estado == 1) {
    // 100 of margin on each side of the usable area: 180..1740 across the whole screen.
    GfxRect pn = { x0 + 100.0f, yConteudo + 20.0f, W - 200.0f, 640.0f };
    // Metrics column anchored to the RIGHT of the panel: with the rail fixed it narrows a little (640 -> 604) and the steps on the left cut off before
    // it instead of going underneath it.
    GfxRect col = { 0.0f, pn.y + 230.0f, 640.0f - (1560.0f - pn.w) * 0.25f, 300.0f };
    float etapasW;
    col.x = pn.x + pn.w - 60.0f - col.w;
    etapasW = col.x - (pn.x + 108.0f) - 24.0f;
    if (etapasW > 700.0f) etapasW = 700.0f;
    static const char *const ETAPAS[6] = {
      "Sondando manifestos, catálogos e fontes",
      "Medindo cada fonte de arte",
      "Artes com o cache frio",
      "Artes com o perfil atual",
      "Artes com o perfil candidato",
      "Gravando e enviando o relatório",
    };
    int fase = atomic_load(&d.fase), i;
    float pct;
    if (fase < 1) fase = 1;
    if (fase > 6) fase = 6;
    // 60% for the network probes (most of the time), the rest per step.
    pct = fase <= 2 ? (total > 0 ? 60.0f * (float)feito / (float)total : 4.0f)
                    : 60.0f + (float)(fase - 2) * 9.0f;
    painel(pn, ar, ag, ab);
    painelTitulo(pn, "Diagnóstico em andamento", ETAPAS[fase - 1]);
    snprintf(v, sizeof v, "%d%%", (int)pct);
    txt_desenhar(txt_linha(TXT_TITULO2, v, 246, 249, 255, 255), pn.x + 64.0f, pn.y + 104.0f);
    barraProgresso((GfxRect){ pn.x + 64.0f, pn.y + 196.0f, pn.w - 128.0f, 20.0f }, pct, ar, ag, ab, 1, agora);
    for (i = 0; i < 6; i++) {
      float y = pn.y + 250.0f + i * 50.0f;
      int feita = i + 1 < fase, atual = i + 1 == fase;
      float a = atual ? 0.55f + 0.45f * sinf((float)agora * 0.006f) : 1.0f;
      gfx_cor((GfxRect){ pn.x + 64.0f, y + 6.0f, 22.0f, 22.0f }, 0.5f,
              feita || atual ? ar : 0.22f, feita || atual ? ag : 0.24f, feita || atual ? ab : 0.28f,
              feita ? 1.0f : atual ? a : 0.9f);
      txt_desenhar(txt_linha_corta(TXT_BODY, i18n(ETAPAS[i]), feita || atual ? 232 : 140,
                                   feita || atual ? 236 : 146, feita || atual ? 244 : 156, 255, etapasW),
                   pn.x + 108.0f, y);
    }
    { snprintf(v, sizeof v, i18n("%d de %d"), feito, total);
      metrica(col, col.y + 20.0f, "Etapas de rede", v, 214, 220, 230);
      if (limite > 0) snprintf(v, sizeof v, "%ld / %ld MB", bytes / (1024L * 1024L), limite / (1024L * 1024L));
      else snprintf(v, sizeof v, "%s", i18n("indisponível"));
      metrica(col, col.y + 64.0f, "Memória usada por imagens", v, 214, 220, 230);
      snprintf(v, sizeof v, i18n("%d de %d"), fios, fiosMax);
      metrica(col, col.y + 108.0f, "Fios em uso", v, 214, 220, 230);
      snprintf(v, sizeof v, "%d px", tex_teto_heroi());
      metrica(col, col.y + 152.0f, "Largura do fundo em tela cheia", v, 214, 220, 230); }
    txt_desenhar(txt_linha(TXT_CAPTION, i18n("Voltar cancela e interrompe as requisições da sessão."), 176, 184, 194, 255),
                 pn.x + 64.0f, pn.y + pn.h - 50.0f);
  } else if (estado == 2) {
    GfxRect tl = { x0, yConteudo, cw, 356.0f };
    GfxRect tr = { x0 + cw + 80.0f, yConteudo, cw, 356.0f };
    GfxRect bl = { x0, yConteudo + 376.0f, cw, 312.0f };
    GfxRect br = { x0 + cw + 80.0f, yConteudo + 376.0f, cw, 312.0f };
    static const char *const ETAPA_ROT[4] = { "Manifestos", "Catálogos", "Artes", "Fontes" };
    int tempos[4];
    int cobertura = coberturaPercentual(), cor;
    const char *txtAp;
    tempos[0] = d.manifestMs; tempos[1] = d.catalogMs;
    tempos[2] = d.assetsMs + d.fontesMs; tempos[3] = d.streamMs;
    painel(tl, ar, ag, ab);
    painel(tr, ar, ag, ab);
    painel(bl, ar, ag, ab);
    painel(br, ar, ag, ab);
    painelTitulo(tl, "Resultado geral", d.coberturaParcial ? "Cobertura parcial da amostra" : "Amostra concluída");
    snprintf(v, sizeof v, "%d%%", cobertura);
    txt_desenhar(txt_linha(TXT_TITULO2, v, ar * 255.0f, ag * 255.0f, ab * 255.0f, 255), tl.x + 28.0f, tl.y + 92.0f);
    barraProgresso((GfxRect){ tl.x + 28.0f, tl.y + 170.0f, tl.w - 56.0f, 14.0f }, (float)cobertura, ar, ag, ab, 0, agora);
    metrica(tl, tl.y + 206.0f, "Gargalo principal", i18n(gargaloPrincipal()), 244, 224, 172);
    { int ok = d.imagensOk, fal = d.imagensFalhas, k;
      for (k = 1; k < PTV_N_FONTES; k++) { ok += d.fonte[k].ok; fal += d.fonte[k].falhas; }
      snprintf(v, sizeof v, i18n("%d ok · %d falhas"), ok, fal); }
    metrica(tl, tl.y + 250.0f, "Artes", v, 210, 218, 230);
    snprintf(v, sizeof v, "%s", i18n(atomic_load(&d.enviando) ? "enviando…"
                                    : d.envioFalhou ? "guardado; envio falhou"
                                    : d.enviado ? "enviado ao suporte" : "guardado localmente"));
    metrica(tl, tl.y + 294.0f, "Relatório", v, d.envioFalhou ? 240 : 170, d.envioFalhou ? 170 : 220, d.envioFalhou ? 150 : 190);

    desenharFontes(tr, ar, ag, ab);

    painelTitulo(bl, "Tempo por etapa", "Maior tempo agregado da amostra; falha isolada não derruba o addon.");
    graficoBarras((GfxRect){ bl.x + 32.0f, bl.y + 94.0f, bl.w - 64.0f, 80.0f }, tempos, ETAPA_ROT, 4, ar, ag, ab);
    snprintf(v, sizeof v, "%ld / %ld MB", bytes / (1024L * 1024L), limite > 0 ? limite / (1024L * 1024L) : 0L);
    metrica(bl, bl.y + 218.0f, "Memória usada por imagens", v, 220, 226, 236);
    snprintf(v, sizeof v, i18n("%d pendentes · %d quentes"), pend, quentes);
    metrica(bl, bl.y + 254.0f, "Fila de imagens", v, 176, 188, 202);

    txtAp = textoAplicacao(&cor);
    painelTitulo(br, "Agora nesta TV", d.modo == DIAG_DESEMPENHO ? "Desempenho" : "Qualidade");
    txt_desenhar(txt_linha_corta(TXT_BODY, i18n(txtAp), cor == 1 ? 170 : cor == 2 ? 244 : 214,
                                 cor == 1 ? 222 : cor == 2 ? 196 : 220, cor == 1 ? 190 : cor == 2 ? 150 : 230,
                                 255, br.w - 56.0f),
                 br.x + 28.0f, br.y + 92.0f);
    if (d.motivo)
      txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(d.motivo), 240, 176, 150, 255, br.w - 56.0f),
                   br.x + 28.0f, br.y + 128.0f);
    { PtvPerfil antes_, atual_;
      perfilDoResultado(&antes_, &atual_);
      linhasDoPerfil(br, br.y + 158.0f, 32.0f, &antes_, &atual_); }
    if (d.medAntes.artesMs || d.medDepois.artesMs) {
      snprintf(v, sizeof v, "%d → %d ms", d.medAntes.artesMs, d.medDepois.artesMs);
      metrica(br, br.y + 254.0f, "Artes, mesma amostra", v, 214, 220, 230);
    }
    desenharBotoes(yConteudo + 708.0f, ar, ag, ab);
    txt_desenhar(txt_linha(TXT_CAPTION, i18n("Esquerda e direita escolhem · OK confirma · Voltar sai"), 172, 176, 184, 255),
                 x0, yConteudo + 790.0f);
  } else {
    int cor;
    float px = x0 + (W - 1400.0f) * 0.5f;   // 260 across the whole screen
    painel((GfxRect){ px, 260.0f, 1400.0f, 360.0f }, ar, ag, ab);
    txt_desenhar(txt_linha(TXT_TITULO2, i18n(d.erro[0] ? d.erro : "O teste foi cancelado."), 240, 190, 180, 255), px + 60.0f, 340.0f);
    txt_desenhar(txt_linha(TXT_BODY, i18n(d.aplicacao == DA_CANCELADO ? textoAplicacao(&cor)
                                          : "Nenhuma configuração foi alterada."), 182, 190, 202, 255), px + 60.0f, 420.0f);
    txt_desenhar(txt_linha(TXT_CAPTION, i18n("OK tenta de novo · Voltar sai"), 172, 176, 184, 255), px + 60.0f, 540.0f);
  }
  if (d.intro) desenharApresentacao(0);
}

int diagnostico_quer_sair(void) { return sairTela; }

void diagnostico_encerrar(void) {
  atomic_store(&d.cancelado, 1);
  if (d.fio) { SDL_WaitThread(d.fio, NULL); d.fio = NULL; }
  if (d.fioSug) {
    SDL_WaitThread(d.fioSug, NULL); d.fioSug = NULL;
    if (d.sugEstado == DS_TESTANDO) ajustes_definir_destaque(d.sugFonteAntes, d.sugDifAntes);
  }
  if (d.fioEnvio) { SDL_WaitThread(d.fioEnvio, NULL); d.fioEnvio = NULL; }
  atomic_store(&vz.cancelado, 1);
  if (vz.fio) { SDL_WaitThread(vz.fio, NULL); vz.fio = NULL; }
  liberarCandidatas();
  desfazerExperimento();
}
