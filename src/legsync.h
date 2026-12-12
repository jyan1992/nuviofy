// AUTOMATIC SUBTITLE SYNC IN THE PLAYER SESSION (F05, 1.8).
//
// Glue between the player, the external subtitle (legenda.c), the temporal engine
// (autosync.c) and the independent reference (legref.c). One language: the MAIN slot.
// Slot 1 (second language) only exposes the state "available later".
//
// WHAT IT DOES, in this order:
//   1. legsync_iniciar in player_abrir: context created once (does not hold the first
//      frame), new session generation per media. legsync_passo detects a URL change in
//      the middle of the session and opens another generation.
//   2. The EXTERNAL subtitle chosen becomes a LegendaDocumento in the very thread that
//      downloaded it (legenda_carregar_com), with language, origin and opaque identity.
//      Embedded, native or none: AutoSync unavailable (the embedded one has already been
//      multiplexed with the video).
//   3. (R4: now IT STARTS ON ITS OWN, see legsync_definir_trocador.) legref reads the
//      MKV's embedded text track by Range, in the background, with a budget. Without a
//      COMPLETE reference: unavailable, automatic offset zero.
//   4. legsync_offset_ms(manual) returns manual + ACCEPTED automatic, to be applied ONCE
//      on the main overlay (positive advances, the same sign as legenda_cues/
//      assrender_desenhar). Without the overlay's owner document, it returns the manual
//      one intact. Scale (fps) and segments (cut) come via legsync_posicao, which swaps
//      the video's instant for the subtitle's.
//   5. Seek/buffer: cancels the analysis and pauses the reading; resumes by itself 2 s
//      after calm. legsync_encerrar at the end of the session (no join); legsync_destruir
//      when the app closes (join).
//
// NOTHING HERE BLOCKS the drawing thread for network or analysis.
#ifndef NV_LEGSYNC_H
#define NV_LEGSYNC_H
#include "legref.h"
#include <stdint.h>

#define LEGSYNC_ACAO_RAPIDA   1
#define LEGSYNC_ACAO_COMPLETA 2
#define LEGSYNC_ACAO_DESFAZER 4
#define LEGSYNC_ACAO_OUTRA    8
#define LEGSYNC_ACAO_PARAR    16
#define LEGSYNC_ACAO_AUDIO    32   // F06: reference = speech heard in the playing audio

typedef enum {
  LEGSYNC_INDISPONIVEL = 0, LEGSYNC_AGUARDANDO, LEGSYNC_PRONTA, LEGSYNC_LENDO,
  LEGSYNC_ANALISANDO, LEGSYNC_ACEITA, LEGSYNC_RECUSADA, LEGSYNC_PAUSADA,
  LEGSYNC_DESFEITA, LEGSYNC_DEPOIS,
  LEGSYNC_OUVINDO              // F06: listening to the playing audio (progresso)
} LegSyncFase;

// Why (for UNAVAILABLE/REFUSED). Mapped to text translated by legsync_texto (legsyncui.c).
typedef enum {
  LEGSYNC_M_NENHUM = 0, LEGSYNC_M_SEM_EXTERNA, LEGSYNC_M_EMBUTIDA, LEGSYNC_M_PLATAFORMA,
  LEGSYNC_M_EXTERNA_INCOMPLETA, LEGSYNC_M_SEM_REFERENCIA, LEGSYNC_M_SEM_RANGE,
  LEGSYNC_M_REDE, LEGSYNC_M_ORCAMENTO, LEGSYNC_M_SEM_OUTRA, LEGSYNC_M_CONFIANCA,
  LEGSYNC_M_REGION_DISAGREEMENT,
  // F06 (Por audio): why the audio reference is not offered / was refused.
  LEGSYNC_M_AUD_PLATAFORMA, LEGSYNC_M_AUD_PASSTHROUGH, LEGSYNC_M_AUD_SEM_AUDIO,
  LEGSYNC_M_AUD_SEM_FALA,
  LEGSYNC_M_SEM_TEXTO
} LegSyncMotivo;

typedef struct {
  LegSyncFase fase;
  LegSyncMotivo motivo;
  int acoes;             // LEGSYNC_ACAO_* possiveis agora
  int offsetAutoMs;      // only the accepted automatic one (0 without acceptance)
  int offsetTotalMs;     // manual + automatico, o que o overlay usa
  int progresso;         // 0..100 lendo a referencia
  char idiomaRef[24];    // idioma da faixa embutida usada/lida
  int audio;             // F06: o estado/resultado atual veio da referencia de AUDIO
  LegSyncMotivo motivoAudio;  // F06: Audio sync on but "Por audio" not
                              // offered now (platform/passthrough/no audio)
                              // R4 (automatic): 0 no plan, 1 working, 2 synced, 3 did not work.
  int autoFase;
  int autoDesligado;          // local setting: no automatic plan or pill
  int falhaDownload;          // callback ended with no body; it is not a UI timeout
  int autoTrocou;             // 1 = the chosen one did not sync and another subtitle took its place
  char autoNome[64];          // name of the subtitle that took its place (autoTrocou)
  // Sync requested by hand (Quick/Full/Audio/Other): same cycle as the automatic pill, with
  // or without the automatic one on. 0 none, 1 working, 2 accepts, 3 did not work
  // (including refused on the spot).
  int manualFase;
} LegSyncVisao;

void legsync_iniciar(const char *urlMidia);
void legsync_encerrar(void);
void legsync_destruir(void);
void legsync_passo(const char *urlMidia, double posSeg, double folgaSeg, int sensivel,
                   unsigned agoraMs);
int  legsync_offset_ms(int manualMs);
// Position in the SUBTITLE for the video's instant `posSeg` when the accepted one is
// scale/segments (pure offset: posSeg). The overlay draws at
// legsync_posicao(pos) + legsync_offset_ms(manual). AUTOSYNC_SEM_LEGENDA (very negative)
// = nothing from this subtitle in this stretch of the video.
double legsync_posicao(double posSeg);

// Choice of the MAIN subtitle (faixas.c). external: in place of legenda_carregar.
// other: embedded (1) or none (0).
void legsync_primaria_externa(const char *url, const char *idioma, const char *origem);
void legsync_primaria_outra(int embutida);

// Local setting, on by default. Turning it off cancels the plan, keeps the manual one.
void legsync_auto_habilitar(int ligado);
// F06: Settings > Audio sync (local, default off). Cheap; the player calls it on each
// frame. Turning it off mid-way cancels the listening.
void legsync_audio_habilitar(int ligado);
// F06: the person switched the AUDIO track: the listening in progress no longer applies.
void legsync_audio_trocou(void);

// R4: AUTOMATIC SYNC. Every external subtitle that comes in as main (the person's choice
// or the automatic language one) is synced by itself against the best reference
// (embedded track; audio when that setting is on). If the chosen one does not close with
// confidence, legsync asks the `trocador` (faixas.c) for ANOTHER subtitle of the same
// language; it is compared the same way, up to 3 swaps. When they run out, the original
// choice comes back (nothing changed) and the state says it did not work. The trocador
// runs on the UI thread, OUTSIDE any lock, and turns the subtitle on by the same path as
// the person's choice (legsync_primaria_externa). `voltar` = 1 asks for the first one in
// the `tentadas` list. Returns 1 if it turned any on, and its name.
typedef int (*LegSyncTrocador)(const char *idioma, const uint64_t *tentadas, int n, int voltar,
                               char *nome, unsigned tamNome);
void legsync_definir_trocador(LegSyncTrocador t);
uint64_t legsync_hash_url(const char *url);   // identidade opaca usada em `tentadas`

int  legsync_acao(int acao);            // 1 = aceita no estado atual
unsigned legsync_manual_seq(void);      // muda a cada sync pedido a mao (barato: por quadro)
LegSyncVisao legsync_visao(int slot);   // slot 1: LEGSYNC_DEPOIS

// --- API DE APRESENTACAO (legsyncui.c) -------------------------------------
void legsync_texto(const LegSyncVisao *v, char *dst, unsigned tam);  // i18n
const char *legsync_acao_rotulo(int acao);
// R4: the simple single line of the picker (no menu). Empty = hide the line.
void legsync_texto_simples(const LegSyncVisao *v, char *dst, unsigned tam);                            // i18n
// Final line of the automatic-subtitle pill once the plan stopped working.
// "Legenda sincronizada · <provedor> · +x,xx s" ONLY when an accepted result
// is the offset in force (fase ACEITA); anything else (refused, no reference,
// 45 s cap, no plan, undone) is "Legenda aplicada · <provedor> · não
// sincronizada". Returns 1 when synced. i18n.
int legsync_pilula_final(const LegSyncVisao *v, const char *provedor, char *dst, unsigned tam);
// The island's narration without GL (faixas.c uses it; testable on its own). States:
// "Procurando" -> "Sincronizando…" (LEGSYNC_PIL_SINC_MS, then the island closes) -> closed
// while the plan works (wait) -> ONE final warning (synced or "nao sincronizada") for the
// normal time -> disappears. Cancelling says nothing.
enum { LEGSYNC_PIL_OFF = 0, LEGSYNC_PIL_PROCURANDO, LEGSYNC_PIL_SINCRONIZANDO, LEGSYNC_PIL_APLICADA, LEGSYNC_PIL_FALHOU };
#define LEGSYNC_PIL_MIN_MS      900u
#define LEGSYNC_PIL_SINC_MS     3000u   // "Sincronizando…" on the island before it goes back to the clock
#define LEGSYNC_PIL_APLICADA_MS 3600u
#define LEGSYNC_PIL_SEMSYNC_MS  6000u   // "nao sincronizada" stays longer: it is a warning, not a success
enum { LEGSYNC_PIL_ESCONDEU = 1, LEGSYNC_PIL_FINAL_TARDE = 2, LEGSYNC_PIL_LEMBRAR = 4,
       LEGSYNC_PIL_BAIXAR = 8, LEGSYNC_PIL_ZERAR = 16 };
typedef struct {
  int estado, rastreia, espera, final, troca;   // final: 0 nao sincronizada, 1 sincronizada, 2 embutida
  unsigned desde, iniciou;
} LegSyncPil;
// One step (only with tracking or waiting). Returns LEGSYNC_PIL_* bits.
int legsync_pil_passo(LegSyncPil *p, const LegSyncVisao *v, unsigned agora, const char *provedor, char *texto, unsigned tam);
// Turns AutoSync on as the provider of the sync line of F04's subtitle picker
// (legendasui_definir_sync). Idempotent; UI thread.
void legsync_ui_ligar(void);
void legsync_audio_offset_texto(int ms, char *dst, unsigned tam);

// Tests only: legref reader before the first legsync_iniciar.
void legsync_teste_leitor(LegRefLer ler, void *u);
void legsync_teste_auto(int ligado);   // so testes: 0 = so as acoes manuais

#endif
