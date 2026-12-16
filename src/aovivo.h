// LIVE TV PLAYER: the channels' own OSD, in place of the movie controls. Owner's request: "the live TV
// player has to be customized, with buttons and useful information and the channel logo, different from
// the traditional player".
//
// WHAT THIS MODULE IS: the part that does not depend on player.c: the zapping count with debounce, the
// choice of the program "now / next" and the drawing of the OSD, the zapping banner and the error card.
// Whether the channel is playing, which button has focus and what OK does stay in player.c; everything
// ready goes into AoVivoOsd here. This way the drawing can be photographed without a video pipeline
// (tests/aovivo_shot) and the count is tested without a window (tests/aovivo.c).
#ifndef NV_AOVIVO_H
#define NV_AOVIVO_H
#include <SDL2/SDL.h>
#include <time.h>
#include "epg.h"
#include "gfx.h"

// --- ZAPPING WITH DEBOUNCE ----------------------------------------------------
// Pressing CH+ three times in a row must not open three channels (each one costs a source search and a
// video session). Each press adds to the offset and pushes the clock back; the channel only changes after
// AV_ZAP_MS without a new press, and it points straight at the summed target. Meanwhile the banner shows
// who is about to play. CH+ and CH- that cancel out change nothing.
// Casa (2026-12-15): 600 ms felt slow on the Mi Box; 300 ms still gathers quick repeated presses.
#define AV_ZAP_MS 300u
#define AV_ZAP_MAX 200   // cap on the offset: more than that is a stuck key
typedef struct { int pend; Uint32 ultimo; } AoVivoZap;
void aovivo_zap_apertar(AoVivoZap *z, int dir, Uint32 agora);
// 1 when the deadline expired WITH an offset: `*offset` receives the total and the state resets. Expired at
// zero, it resets and returns 0 (nothing to switch).
int  aovivo_zap_pronto(AoVivoZap *z, Uint32 agora, int *offset);
// The position `offset` channels after (negative: before) `atual` in a list of `n`, wrapping around the ends.
// -1 with an empty list; `atual` out of range counts as 0 (a channel that left the list).
int  aovivo_ordem(int n, int atual, int offset);

// --- AGORA / A SEGUIR ---------------------------------------------------------
typedef struct {
  int temAgora, temProx;
  char agoraTit[160], proxTit[160];
  time_t agoraIni, agoraFim, proxIni;
  float progresso;   // 0..1 of the program on air
} AoVivoEpg;
// Pure choice over a list ORDERED by start: the program covering `t` (the one that started most recently, if
// the grid overlaps) and the first one that starts when it ends. With no program covering `t`, the next one is
// the first that has not started yet. Returns the indices in *iAg/*iPx (-1 = none).
void aovivo_selecionar(time_t t, const EpgProg *l, int n, int *iAg, int *iPx);
// Builds from the grid: `epgIdx` >= 0 uses the XMLTV (epg.c); otherwise, `xtId` (Xtream channel) uses the short
// grid of the panel (xtepg.c). 1 if it found something.
int  aovivo_epg_de_faixa(const EpgProg *l, int n, time_t t, AoVivoEpg *o);
int  aovivo_epg_montar(int epgIdx, const char *xtId, time_t t, AoVivoEpg *o);

// --- OSD ----------------------------------------------------------------------
// The buttons, in the order they appear. Whoever builds the row decides which exist (Favorite disappears
// without a guide list; Pause only when the stream pauses).
enum { AV_B_PAUSA, AV_B_GUIA, AV_B_ANT, AV_B_PROX, AV_B_FAV, AV_B_AUDIO,
       AV_B_LEGENDA, AV_B_INFO, AV_B_RECARREGAR, AV_B_FONTE,
       AV_B_AOVIVO,   // "Voltar ao vivo": only behind the broadcast (after Pause)
       AV_B_ASPECTO,  // proporcao/zoom, os modos do player de filme
       AV_B_ULTIMO,   // last channel (recall): the same as "0" in Live TV
       AV_B_N };

#define AV_INFO_LINHAS 7
typedef struct {
  const char *nome, *categoria, *logo, *desc;
  int numero, total;                 // position in the guide order; 0 = unknown
  AoVivoEpg epg;
  int nBotoes, botoes[AV_B_N];       // ids AV_B_*, na ordem de desenho
  int foco;                          // indice em botoes[]; -1 = nenhum
  int favorito, pausado, bufferando;
  // Channel with a time window (DVR): how far behind live (s), how long paused (s) and the size of the window to
  // go back (s). 0 = not applicable.
  int atrasoS, pausaS, janelaS;
  // Casa (2026-12-12): a catch-up recording, and the instant on screen (0 = the clock).
  int gravado; long long agora;
  int barra;                         // the focus is on the program bar
  char res[16];                      // "4K", "1080p", "720p" (viram marca), "SD" ou ""
  const char *aspecto;               // rotulo do modo de proporcao em vigor
  int infoAberta, nInfo;
  char info[AV_INFO_LINHAS][72];     // "Rotulo: valor"
  // The SAME badges as the movie OSD (FormatoMarca) at the top of the Information panel, in place of the text
  // "Imagem: HDR10".
  int nMarcas, marcas[4];
} AoVivoOsd;
// Focus, bar and buttons read the accent of ajustes_acento() (via botoes.c), like the guide: the OSD does not
// receive a colour from the caller.
const char *aovivo_rotulo(int botao);
// The OSD does NOT draw the time nor the Information: both are the player's clock island (plrilha.h). player.c
// calls plrilha_relogio and, with infoAberta, asks for the island with the body below (u = the AoVivoOsd, alive
// until the next frame).
void aovivo_osd_desenhar(const AoVivoOsd *o, float a);
float aovivo_info_altura(const AoVivoOsd *o);
void aovivo_info_corpo(GfxRect c, float a, void *u);

// Zapping banner: who will play when the debounce expires.
typedef struct {
  const char *nome, *logo, *agoraTit;
  int numero, salto;                 // salto: quantos canais desde o atual (+/-)
} AoVivoBanner;
void aovivo_banner_desenhar(const AoVivoBanner *b, float a);
// Casa (2026-12-12): THE CLEAN VIEW after changing channel (Nuviofy), in place of the banner above and of the
// full OSD: only the mark in the top-left corner and, at the bottom, a glass card with the program on air and
// the next one. `estado` = what is happening ("Tuning…"), NULL once the picture is there.
typedef struct {
  const char *nome, *logo, *estado;
  int numero;
  AoVivoEpg epg;
} AoVivoLimpo;
void aovivo_limpo_desenhar(const AoVivoLimpo *b, float a);
// Badge of the typed number ("1 0 2" is the channel it leads to), in the top corner. `nome` NULL = no channel
// with that number. `fonte` "" = number without ambiguity.
void aovivo_numero_desenhar(const char *digitos, const char *nome, const char *fonte, float a);

// Error card in the style of live mode (provider / account causes). The buttons of the channel error modal
// (Reload, Source, Guide): `foco` in 0..2. The key is handled by player.c.
void aovivo_erro_foco(int foco);
void aovivo_erro_desenhar(const char *nome, const char *logo, const char *titulo,
                          const char *dica, float a);
#ifdef NV_TOUCH_UI
typedef void (*AoVivoToqueFn)(int acao, int erro, int quadro);
// The player owns channel/state validation and the existing action dispatch.
void aovivo_toque_definir(AoVivoToqueFn fn, int quadro);
void aovivo_toque_reiniciar(void);
#endif

#endif

