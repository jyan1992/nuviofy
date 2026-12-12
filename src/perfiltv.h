// AUTOMATIC PROFILE PER DEVICE: the ONLY table that says how much texture, how many art network
// threads and which hero cap each TV gets.
//
// It exists because the same rule lived in three places (orcamentoMB and tetoPermitidoMB in tex_cache.c,
// and the diagnostic optimizer in diagnostico.c) and they had already drifted apart once: the "< 1.2 GB"
// step of the cap in Ajustes was not the same as NV_TEX_MB_FIXO. There is no SDL, GL or file here: it is
// pure arithmetic, tested by tests/diagnostico.sh on both targets (LG and Tizen) without a device.
//
// The table, and where each number came from, is in perfiltv.c.
#ifndef NV_PERFILTV_H
#define NV_PERFILTV_H
#include <stddef.h>

// PTV_TPK = Samsung's NATIVE .tpk (NV_TPK). It is not PTV_TIZEN: there the app lives in the fixed 256 MiB
// heap of WASM and the textures in the browser's GPU process; here it is a native process like LG's, with
// its own network threads (curl) and the textures in the TV's driver. Its own table in perfiltv.c.
typedef enum { PTV_LG = 0, PTV_TIZEN = 1, PTV_TPK = 2, PTV_ANDROID = 3 } PtvPlataforma;
typedef enum { PTV_QUALIDADE = 0, PTV_DESEMPENHO = 1 } PtvModo;

typedef struct {
  int texMb;      // orcamento de texturas, MB
  int fiosRede;   // network threads of the art cache that are active (the ones created are the cap)
  int heroiLarg;  // decoding cap of the full-screen art, px
} PtvPerfil;

// Build identity. Android retains the previous conservative native policy.
PtvPlataforma ptv_plataforma(void);
// Stable English identifiers for diagnostics; not a hardware recommendation.
const char *ptv_plataforma_nome(PtvPlataforma p);

// WEAK GPU, from GL_RENDERER (only valid for PTV_TPK). 1 = an old-generation Mali (Utgard "Mali-4xx",
// Midgard "Mali-T...", including the "Mali-TDVX" of the Samsung 2019 models: record 8825, 22-29 fps on the
// home with the CPU idle). Text arithmetic, no GL: gpunivel.c reads the string and passes it to ptv_definir_gpu_fraca.
int  ptv_gpu_fraca(const char *renderer);
// Utgard (Mali-400/450/470): o subconjunto mais fraco de ptv_gpu_fraca.
int  ptv_gpu_utgard(const char *renderer);
void ptv_definir_gpu_fraca(int fraca);
int  ptv_gpu_fraca_atual(void);
// 2.0.3 (#286, UA40N5300): the GPU is Utgard (Mali-400/450/470). Only the .tpk sets it (gpunivel.c); whoever
// does not set it gets 0 and nothing changes. It turns on the CPU mipmap pyramid (tex_cache.c) and the 960 px
// hero (ptv_padrao, tex_cache.c).
void ptv_definir_gpu_utgard(int utgard);
int  ptv_gpu_utgard_atual(void);

// Automatic budget from RAM (MemTotal on LG, deviceMemory on Tizen). 0 = RAM unknown.
int ptv_tex_auto_mb(PtvPlataforma p, long memMB);
// Artwork pipeline budgets, MiB unless named otherwise. See docs/cache-capas.md.
typedef struct {
  int fileiras, decodeMb, reservaDecodeMb, corpoMb, discoMb;
  int uploadKiB, uploadMs;
} PtvCache;
PtvCache ptv_cache(PtvPlataforma p, long memMB);
// The MAXIMUM that RAM allows (Ajustes, NV_TEX_MB_FIXO and the optimizer). On Tizen it is the automatic one
// itself: measured, a higher cap decodes more slowly.
int ptv_tex_teto_mb(PtvPlataforma p, long memMB);
// Fios de rede de arte que o build CRIA (o teto de ptv_perfil*.fiosRede).
int ptv_fios_rede_max(PtvPlataforma p);
int ptv_heroi_max(PtvPlataforma p, long memMB);

// The device defaults: what applies at startup with Ajustes on Automatic.
void ptv_padrao(PtvPlataforma p, long memMB, PtvPerfil *out);
// Index of the IMDb trailer definition to play; cap 0 = Automatic (720p on Samsung <= 2 GB).
int ptv_trailer_indice(PtvPlataforma p, long memMB, int teto, const int *alt, int n);
int ptv_trailer_indice_duro(PtvPlataforma p, long memMB, int teto, const int *alt, int n);

// The diagnostic CANDIDATE for the requested mode, ALWAYS within the caps above. `texTravadoMb` > 0 = the
// budget was chosen by the person (Ajustes) or fixed in the build/environment: the candidate keeps it and
// only changes the rest.
void ptv_candidato(PtvPlataforma p, long memMB, PtvModo modo,
                   int texTravadoMb, PtvPerfil *out);

// Holds any profile (read from disk, for example) within the device's caps.
// Returns 1 if it had to change any field.
int ptv_limitar(PtvPlataforma p, long memMB, PtvPerfil *pf);

// One measurement of the SAME art sample, with the disk cache warm.
typedef struct {
  int artesMs;          // from the request to the last texture ready (or the deadline)
  int prontas;
  int falhas;           // failed or was not ready by the deadline
  int piorQuadroMs;     // worst frame of the screen itself during the window
  int despejosQuentes;  // art on screen thrown away during the window
} PtvMedida;

// 1 = the AFTER is worse than the BEFORE and the previous one must come back. `motivo` receives the KEY
// (Portuguese, i18n) of the first criterion that failed.
int ptv_depois_pior(const PtvMedida *antes, const PtvMedida *depois,
                    const char **motivo);

// THE VERDICT OF THE RETEST, with a MARGIN (hysteresis). "Did not get worse" is not enough to change profile:
// with the network oscillating, each round switched the TV's profile (96|4|1920 -> 160|4|1920 -> 96|2|1280 with
// 316/297/360 ms). The rule is in perfiltv.c, on top of ptv_decidir.
//   PTV_DEC_APLICAR   the candidate stays and goes to disk;
//   PTV_DEC_RESTAURAR the retest got worse (ptv_depois_pior): the previous one comes back;
//   PTV_DEC_RUIDO     it did not get worse, but did not win enough either: the previous one comes back
//                     and the report says `aplicacao=mantido_ruido`.
// `despejosSessao` = VISIBLE arts evicted in this session before the test (the out-of-memory signal the
// aggregator uses; the peak is not a signal, the cache always fills up to the budget).
#define PTV_GANHO_PCT      15   // minimum gain in art time, % of the BEFORE
#define PTV_GANHO_MIN_MS   80   // ... and never less than this
#define PTV_QUADRO_RUIDO_MS 17  // one frame at 60 Hz of headroom in the worst frame
typedef enum { PTV_DEC_APLICAR = 0, PTV_DEC_RESTAURAR, PTV_DEC_RUIDO } PtvDecisao;
PtvDecisao ptv_decidir(const PtvPerfil *perfAntes, const PtvPerfil *perfCand,
                       const PtvMedida *antes, const PtvMedida *depois,
                       long despejosSessao, const char **motivo);

// Perfil aprovado em disco: "versao=2\ntex_mb=..\nfios_rede=..\nheroi=..\n".
int ptv_serializar(const PtvPerfil *pf, const char *modo, char *dst, size_t cap);
// 1 if it read the three fields. It does not limit: whoever reads it calls ptv_limitar.
int ptv_ler(const char *txt, PtvPerfil *pf);

// ART SOURCES (the owner's request, 22/09: "Destaque com outra arte" on and "esta demorando muito para baixar
// as artes", "it is taking too long to download the arts"). Indices 1..7 are the same ARTEHERO_* of artehero.h
// (the one saved in "Background do hero"); 8 is the OTHER TMDB backdrop (ARTEHERO_TMDB_OUTRO, what "TMDB" becomes
// with another art on); the logo comes in as 9 only to be measured, it is not a background source.
#define PTV_FONTE_CATALOGO   1
#define PTV_FONTE_METAHUB    2
#define PTV_FONTE_TMDB       3
#define PTV_FONTE_TRAKT      4
#define PTV_FONTE_APPLE      5
#define PTV_FONTE_FANART     6
#define PTV_FONTE_ANIME      7
#define PTV_FONTE_TMDB_OUTRO 8
#define PTV_FONTE_LOGO       9
#define PTV_N_FONTES        10
#define PTV_FONTE_FUNDO_MAX  8   // 1..8 are backgrounds; the rest is not a suggestion

typedef struct {
  int ok, falhas;
  int resolveMs;    // consulta da url virtual (TMDB, Trakt, Apple, fanart, anime)
  int downloadMs;   // only the image download
  long bytes;
  int largura, altura;  // of the last image that answered
  // In how many titles of the sample the art was the SAME as the card's (same real url or same bytes). Any
  // value > 0 is `igual_ao_card=1` in the report: with "outra arte" on, it is not another art and is never suggested.
  int iguais;
  // PER REQUEST, not the sum (24/09/2026): downloadMs sums ALL the attempts, and a single blown deadline (6 s)
  // added to two 300 ms arts looked like "the source got 20x slower" (8718 ms in the C9 report). downloadOkMs
  // sums only the downloads that succeeded (average = /ok) and downloadPiorMs is the worst request on its own,
  // with or without success.
  int downloadOkMs;
  int downloadPiorMs;
} PtvFonte;

// Nome curto para o relatorio ("catalog", "metahub", "tmdb", "trakt",
// "apple", "fanart", "anime", "tmdb_outro", "logo").
const char *ptv_fonte_nome(int fonte);
// i18n key (Portuguese) for the screen.
const char *ptv_fonte_rotulo(int fonte);
// Average cost per art that answered (resolution + download), ms; -1 with none.
int ptv_fonte_ms(const PtvFonte *f);
// Background source by the url's HOST (metahub, TMDB, Trakt, Apple, fanart, anime, virtual); the rest is catalog.
// It only applies when the url matches none of the measured ones.
int ptv_fonte_da_url(const char *url);
// The value of "Background do hero" that makes the highlight use the measured source `f` (the other TMDB one is
// "TMDB" with another art on). -1 = none.
int ptv_ajuste_da_fonte(int f, int diferente);

// PROPOSAL FOR THE HIGHLIGHT. "Clearly slower" = more than TWICE the base AND above 800 ms per art (or it only
// failed where the base answered).
//   different on: base = the card's source. Triggers when the highlight's is SLOW compared to the card or is the
//     SAME image as the card (same > 0). Proposes the fastest background source that is really different
//     (same == 0), not slow compared to the card, and not the one in the current setting; with none, and the
//     highlight's one slow, it proposes turning off "Destaque com outra arte".
//   different off with a chosen source: base = the fastest measured source, other than the current one; proposes
//     switching to it.
// It NEVER proposes the value the setting already has (report 1669 proposed "alvo:metahub" with the highlight
// already on Metahub).
#define PTV_MOTIVO_LENTA 0
#define PTV_MOTIVO_IGUAL 1
typedef struct {
  int ativa;
  int fonte, diferente;      // what will stay in Ajustes
  int lenta, base;           // fontes comparadas
  int msLenta, msBase;
  int alvo;                  // a fonte MEDIDA que o destaque passa a usar (0 = nenhuma)
  int motivo;                // PTV_MOTIVO_*
} PtvSugestao;
int ptv_sugerir_destaque(const PtvFonte f[PTV_N_FONTES], int fonteHero,
                         int fonteCard, int fonteAjuste, int diferente,
                         PtvSugestao *out);

// Width and height from the header (JPEG, PNG, WebP, GIF). 1 if it recognized it.
int ptv_dimensoes(const unsigned char *b, long n, int *w, int *h);

#endif
