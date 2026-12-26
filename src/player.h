// Native playback interface, following the official Nuvio.
// The video is supplied by video.c on the LG; on the Mac there is only the interface.
#ifndef NV_PLAYER_H
#define NV_PLAYER_H

// VideoLegendaEstilo comes from here: the caption style is stored in the
// player's preferences, but it is defined by the video module.
#include "video.h"
#include "catalogo.h"
#ifdef NV_ANDROID
#include "streams.h"
#endif
#include "aovivo.h"
#include <SDL2/SDL.h>

// Opens playback of the title `indiceCatalogo` (circular index, same as the
// catalogue's). Title, logo, synopsis and artwork come from there.
//
// With NULL, it waits for the source query; it does not simulate a playback.
void player_abrir(int indiceCatalogo, const char *url);
// A3: the logo and the detail's Play are on this frame; the opening that starts right
// after leaves from them (the logo goes to the centre, the Play becomes the ring).
void player_morph_de(GfxRect logo, GfxRect play);
void player_definir_episodio(int temporada, int episodio);
void player_do_inicio(void);
// Casa (2026-12-14): one playful loading line, translated, never the same twice in a row.
const char *player_frase_carga(void);
// 1 after player_do_inicio in this opening ("From the start"): no saved point.
int  player_sem_retomada(void);
// The file playing is much shorter than the title (the duration warning saw it):
// it may be a part of a film in parts (partes.h).
int  player_parece_parte(void);
// Cancel duration rejection after confirming the playing file's multipart session.
void player_confirmar_partes(void);
// The duration warning with the action "Keep this source (OK)" is still on air.
int  player_aviso_duracao_ativo(void);
// Reliable position to prepare Android: a record with a known duration,
// consistent with the chosen percentage. Zero keeps the normal resume after the
// real duration; metadata/reserves are not used to convert a percentage.
double player_regra_retomada_inicial(double posSalva, double durSalva,
                                     int percentual, int concluido);
#ifdef NV_ANDROID
// Prepares the same resume as Play without opening a session or saving progress.
int player_precarregar_fonte(int indiceCatalogo, int temporada, int episodio,
                            int indiceFonte, unsigned token);
unsigned player_precarregar_novo_token(void);
int player_precarregar_proxima_fonte(int indiceCatalogo, int temporada, int episodio,
                                    const Stream *fonte, unsigned token);
int player_precarregar_guardada(int indiceCatalogo, int t, int e, const Stream *s, unsigned token);   // Casa (2026-12-13)
int player_precarregar_estado(unsigned token);
void player_precarregar_cancelar(unsigned token);
void player_precarregar_adotar(unsigned token);
#endif
void player_episodio_atual(int *temporada, int *episodio);
void player_aprender_creditos(void);
int player_indice(void);
const char *player_linha_episodio(void);
int player_pediu_fontes(void);
void player_pedir_sair(const char *porque);   // Casa (2026-12-18): same exit as Back
// Switch to the existing VOD path: 1 = OK on the warning, 2 = automatic skip.
int player_pediu_proxima_fonte(void);
// The explanation of the wait in the player's island (inicio.h, #202): text already translated
// per frame, "" = nothing. The OK on the opening card with text asks for Settings >
// Sources and addons > Source choice; app.c consumes it with this.
void player_definir_motivo_inicio(const char *texto);
int  player_pediu_ajustes_fonte(void);
// How many ms ago the player opened (Play); 0 closed. For the start log (#202).
Uint32 player_aberto_ha_ms(void);
int player_pediu_proximo(int *temporada, int *episodio);
int player_transporte_pedido_pendente(void);
// Releases only an already consumed switch that the router cancelled; keeps the queue.
void player_episodio_pedido_liberar(void);
const CatEp *player_proximo_episodio(void);
// THE NEXT EPISODE CARD RULE, isolated from the player's state so that it
// can be exercised by a test. `cred` is the second at which the credits
// start (0 when neither of the two sources has a marker). Returns 1 when the
// card should be on air.
int player_regra_proximo(double posSeg, double durSeg, double cred);
// Mesma janela do cartao, antecipada em segundos reais (0 = agora).
int player_janela_proximo(double antecedencia);
// Base (y, 1080 screen) of the main caption: it rises to 690 only with the next-episode
// card ON SCREEN (posplay_sobre_video), and returns on the frame in which
// it disappears: dismissed, accepted or countdown finished (2.0.3).
float player_base_legenda(float baseNormal, int cartaoProximoNoAr);
// The pipeline's duration is less than a third of the catalogue's runtime (>= 15
// min): it does not describe this episode, and the end estimate must not use it.
int player_duracao_suspeita(double durSeg, double catSeg);

// DOES THE EPISODE COUNT AS WATCHED ON EXIT? — issue #100.
//
// There were TWO numbers for the same event, and they disagreed:
//   - the "next episode" card (player_regra_proximo) declares the episode finished at the credits marker or 120 s before the end;
//   - the progress sent to Trakt only became /scrobble/stop ("watched") at >= 90% of the time, because player_encerrar only rounded the position to the
//     end within the LAST 60 s.
// In every episode under 20 min the 120 s fall BELOW 90% (in one of 18 min the card
// rises at 88.9%), so accepting the next episode the app itself offered sent
// /scrobble/pause and marked nothing. It was necessary to mark it by hand, which is the report of #100.
//
// One number only: the same one that opens the card. Plus the usual 60 s of slack,
// for whoever exits past the end without going through the card.
int player_regra_concluiu(double posSeg, double durSeg, double cred);
// WATCHED (#205): does `tocado`, the seconds of media played since `base` (the
// resumed point, 0 when it was not reached by playing), cover the stretch up to `pos`?
// `*chegou` is the `tocou` recorded with the position. Watched = `fim` (finished) with
// coverage and at least 2 min in total: a seek to the end does not mark it, and 70 s
// against the false 129 s duration of a trailer does not either.
int player_regra_visto(double base, double tocado, double pos, int fim, int *chegou);
void player_erro_fonte(void);
// The same card, with the cause in place of the generic sentences (issue #112):
// `titulo` replaces "Could not open the source" and `dica` the line below.
// Both already translated; "" or NULL keeps the generic sentence.
void player_erro_fonte_motivo(const char *titulo, const char *dica);
// Short notice at the top of the player's screen (the same pill as the aspect mode),
// for `ms`. It disappears by itself; the new player session clears whatever is standing.
void player_toast(const char *texto, unsigned ms);
// The same notice with the icon (art/icones) and, `ambar` = 1, the warning colour: the
// island's pill opens with it (plrilha.h). player_toast is the informational one.
void player_toast_ex(const char *texto, unsigned ms, const char *icone, int ambar);
void player_limpar_erro_fonte(void);   // fonte "morta" que voltou a entregar
// The automatic source attempt ("Source 2 of 3" on the island when opening):
// `n` = which (1 = the first), `max` = the ceiling. 0, 0 = none.
void player_definir_tentativa(int n, int max);
// 1 when the current source failed. The app uses it in the channel watchdog: a live TV stream
// that does not open switches by itself to the next one on the list.
int  player_fonte_falhou(void);
int  player_fonte_fora_cache(void); // Current source is a short warning clip.
int  player_tem_video(void);   // this session opened a video (not the trailer)

// 1 when there is real video behind this session. The drawing uses this so as
// not to paint the key artwork over the video plane.
int  player_com_video(void);
// Paints what is outside the video hole (see player.c). Only the one set back takes artwork.
void player_fundo_fora_do_furo(GfxRect furo, int recuado, const CatItem *c);
int  player_pediu_faixas(void);   // UP on the player opens audio/captions

// 1 while the source opens. The screen shows the key artwork and an indicator; without it
// the user presses Play and faces a frozen screen without knowing whether it worked.
int  player_carregando(void);
// Exposed for D-pad regression: DOWN on the row must close the bar.
int  player_controles_visiveis(void);
// Likewise, for #121: focus on the time bar and the position it shows.
int   player_foco_na_barra(void);
// 1 when the UP is the player's (on-screen controls, "Skip intro", opening card,
// pause panel): the pinned statistics give way to the key.
int   player_cima_dele(void);
// #128: 1 in the seek that started with the controls hidden, when only the bar
// and the time are on screen.
int   player_so_barra(void);
// The spring of the button row: closes (0) with the focus on the bar, comes back (1) with
// it below. For testing.
float player_fileira(void);
// #122: embedded caption text delivered by the native player, already cleaned.
void  player_limpar_legenda_nativa(char *s);
int   player_texto_legenda_nativa(char *dst, int tam);
float player_posicao_seg(void);
int   player_pausado(void);
int   player_pausa_pessoa(void);   // only the pause requested by the person (#302)
// Colour factor of the player's OSD (Settings > Interface brightness on the player, plus automatic step
// with the bar still). 1 = no effect. See esmaecer.h.
float player_osd_brilho(void);
float player_ui_hdr(void);   // HDR_UI_BRILHO com o video em HDR/DV, senao 1 (esmaecer.h)
float player_duracao_seg(void);
int   player_eh_canal(void);
// StreamFit (F03): 1 + real backend duration of the player's own source.
int   player_duracao_midia(double *seg);

// Turns the source on in an already open session. It exists because the link can only be requested
// at the last moment (see stream_idade_ms), so the screen opens before there is a
// URL and the video comes in when it arrives.
void player_definir_fonte(const char *url);
// Automatic switch of the same film/episode: preserves seconds, including
// when the session was started with "Watch from the start". Call before stopping.
// Zero is a valid point (the person went back to the beginning), not a missing resume.
void player_definir_retomada_fonte(double segundos);
// Undoes the source in progress WITHOUT closing the screen: the video stops and the session goes back to
// "opening source", as right after player_abrir. It is the fallback from the saved source
// (fontevolta.h) to the normal search, without the person seeing the player
// close and open.
void player_voltar_a_esperar(void);
// Casa (2026-12-15): right after player_voltar_a_esperar(), when the URL of a film that dropped mid-way is
// being renewed: until the new picture, the screen shows the drop mark and not the opening screen.
void player_queda_renovar(void);

int  player_aberto(void);   // 1 while the screen exists, including during the exit fade
// Requests that exist only with a CHANNEL on air (type "channel"/"tv"):
// Live OK without controls, DOWN or BLUE requested the mini guide.
int  player_pediu_retomar(long long *em);      // Casa (2026-12-12): resume a channel from this instant (long pause)
int  player_pediu_ao_vivo(void);              // "Back to live" on a channel with no time window
long long player_gravado_instante(void);      // the instant on screen of a recording
void player_canal_gravado(long long ini);   // Casa (2026-12-12): after player_abrir of a catch-up program
// `player_pediu_zap` — CH+/CH- (NV_SCANCODE_CH_UP/DOWN), PgUp/PgDn and the buttons
//   of the OSD, summed by a 600 ms debounce (aovivo.h): the total offset.
int  player_pediu_guia(void);
// Guide/Menu or the live OSD Guide button: full guide with channel preview.
int  player_pediu_guia_cheio(void);
int  player_pediu_zap(void);        // deslocamento em canais (+3, -1...), 0 = nenhum
int  player_pediu_recarregar(void);  // live OSD or current VOD source reload
// Capture on Sources open. A changed source/session rejects the request.
unsigned player_recarregar_contexto(void);
int player_recarregar_fonte(unsigned contexto);
// "0" or the "Last channel" button on Live TV (decision 5): go back to the previous channel.
int  player_pediu_ultimo(void);
// Number typed on Live TV (M7) already confirmed (1.5 s or OK); 0 = nothing.
int  player_pediu_numero(void);
const char *player_titulo_canal(void);   // name of the channel on air ("" no channel)
// Channel identity frozen at opening: the catalogue index can be
// remapped by a republication of the discovery in the middle of playback, and the zap/focus
// of the guide must not depend on it. "" when the session is not a channel one.
const char *player_id_canal(void);
// Original resource type, including live-event add-ons using sport/sports.
const char *player_tipo_canal(void);
// Marks the session as a CHANNEL with the whole item of whoever opened it: used by the
// guide, which is the one that knows what it asked to play.
void player_marcar_canal(const CatItem *item);
void player_evento(const SDL_Event *e);
void player_atualizar(float dt, Uint32 agora);
void player_desenhar(Uint32 agora);
int  player_quer_sair(void);  // 1 as soon as Back was pressed
void player_encerrar(void);
// Manual source replacement saves resume position without marking watched.
void player_encerrar_fonte(void);
// VOD in the island: early pause during the exit, kept only with an ack,
// then resumes the same IMDb/episode without reopening the source or seeking the position.
void player_preparar_retencao(void);
int  player_suspender(void);
int  player_retido(void);
// 1 = held only until the exit flight lands (Android, without "Keep the video
// ready on exit"); player_validar_retido releases it at PLR_RETIDO_VOO_MS.
int  player_retido_so_voo(void);
int  player_retomar_retido(const char *imdb, int temporada, int episodio);
void player_validar_retido(Uint32 agora);
void player_descartar_retido(void);
void player_ciclo_evento(Uint32 tipo);

// --- CHANNEL MINI-PLAYER (PiP) -----------------------------------------------
// Leaving a channel for the home does not kill the transmission: the video plane's
// destination shrinks to a corner and the app punches the surface there. The decode
// does not change: only where the frame goes changes.
//
// `player_minimizavel`: 1 when the session is a channel with a pipeline on air: the
//   app calls player_minimizar() in place of player_encerrar() on exit.
// `player_restaurar`:  returns to full screen instantly (the stream never
//   stopped). `player_fechar_mini`: closes for good. `player_manter_mini`: marks
//   the next opening as a zap inside the PiP (CH+/- calls it before
//   tocarCanal): without it, opening a channel returns to full screen.
int  player_minimizavel(void);
void player_minimizar(void);
int  player_mini_ativo(void);
int  player_video_tela_cheia(void);
void player_manter_mini(void);
void player_restaurar(void);
void player_fechar_mini(void);
void player_mini_desenhar(Uint32 agora);
#ifdef NV_TOUCH_UI
// The app supplies its current modal eligibility; saved touch callbacks check
// it again before restoring or closing the PiP. Drawing keeps page targets.
void player_mini_toque_guarda(int (*pode)(void));
void player_toque_modal_guarda(int (*pode)(void));
#endif
// MINI IN THE GUIDE: the "mini" whose destination is the guide's preview (no frame: the guide punches and draws around it). `player_mini_no_guia` defines the box and turns on
// the mode: before player_manter_mini()+opening, the new session is born in
// the preview; with a corner PiP on air, it slides to the box.
// `player_minimizar_para_guia`: from full screen to the preview, shrinking, with the
// same flow. `player_restaurar` with the mini in the guide does the reverse,
// growing. `player_janela_animando` returns 1 and the step's rectangle
// while the window moves: the guide punches there during the shrink.
void player_mini_no_guia(float x, float y, float w, float h);
int  player_mini_no_guia_ativo(void);
void player_minimizar_para_guia(float x, float y, float w, float h);
int  player_janela_animando(float *x, float *y, float *w, float *h);

// --- ASPECT MODES -----------------------------------------------------------
// The EIGHT modes of the web app, in the same order and with the same factors
// (js/core/player/playerAspect.js). The order matters: it is what the cycle goes through,
// and changing the order here changes what the owner finds when pressing the key.
//
// WHY ZOOM, and not object-fit: the black bar of a widescreen film is
// EMBEDDED in the frame. A 2.39:1 delivered as 3840x2160 has a frame proportion of
// 1.778, the same as the screen, so "fit" and "fill" give exactly the
// same image and neither cuts anything. Cutting requires ENLARGING and letting the excess go off screen.
//
// The factors are 16/9 divided by the film's proportion, not numbers chosen at will:
// 2.35:1 -> 1.32, 2.39:1 -> 1.34, 2.76:1 -> 1.55. The ULTRA exists
// because the CINEMA (1.34) still leaves a visible bar on a 2.76:1: observed on
// the owner's TV, not deduced.
//
// On native the video is NOT an HTML element: it is a hardware plane behind the GL
// surface, positioned by video_janela(). So each mode becomes a
// RECTANGLE, and the web's "excess that goes out of the viewport" becomes a rectangle with
// negative coordinates and a size larger than the screen.
typedef enum {
  PLR_ASP_ORIGINAL = 0,   // "Fit (Original)"  contain, no zoom, DEFAULT
  PLR_ASP_CROP,           // "Crop"            cover
  PLR_ASP_ESTICAR,        // "Stretch"         fill
  PLR_ASP_ZOOM_LEVE,      // "Slight Zoom"     cover x 1.15
  PLR_ASP_ZOOM_CINEMA,    // "Cinema Zoom"     cover x 1.34
  PLR_ASP_ZOOM_ULTRA,     // "Ultra Zoom"      contain x 1.55
  PLR_ASP_FIT_ALTURA,     // "Fit Height"      cover
  PLR_ASP_FIT_LARGURA,    // "Fit Width"       contain
  PLR_ASP_N
} PlrAspecto;

// Zoom factors, the same as resolveAspectScale on the web.
#define PLR_ZOOM_LEVE    1.15f
#define PLR_ZOOM_CINEMA  1.34f
#define PLR_ZOOM_ULTRA   1.55f
// How long the mode-switch notice stays on screen. 1400 ms is the setTimeout of the
// web's showAspectToast.
#define PLR_TOAST_MS     1400u

int         player_aspecto(void);              // modo atual (PlrAspecto)
const char *player_aspecto_rotulo(int modo);   // "Cinema Zoom", "Encaixar"...
void        player_aspecto_definir(int modo);  // aplica e grava
void        player_aspecto_ciclar(void);       // next mode + notice on screen

// CAPTION STYLE, stored in art/player.txt together with the aspect: it is a
// DEVICE preference and not a title's. The track sheet edits the struct and
// calls player_leg_estilo_mudou(), which applies it to the pipeline and saves it.
VideoLegendaEstilo *player_leg_estilo(void);
// The same persisted style, before the first playback as well.
void player_leg_estilo_carregar(void);
void player_leg_estilo_mudou(void);
// Settings commits a complete draft only after confirmation. A failed write
// leaves both the playing style and its authored-ASS override flags intact.
int player_leg_fonte_definir(int familia);
int player_leg_fonte_local_definir(int indice);
int player_leg_estilo_restaurar(void);
int player_leg_estilo_definir(const VideoLegendaEstilo *estilo, int tocou);
const VideoLegendaEstilo *player_leg_estilo_padrao(void);

// WHICH FIELDS THE PERSON ACTUALLY CHANGED.
//
// It exists because of the ASS caption: the file brings its own colour (the yellow
// sign, the narrator in blue) and the track sheet also offers colour. When
// both speak, THE PERSON WINS — an adjustment she changed is an explicit
// intention, and overlaying it with what the file thinks would be the app arguing with
// whoever uses it. While she has not changed it, the file speaks.
//
// "Restore default" CLEARS the mark (PLR_LEG_NADA): going back to the default is saying
// "I want the app's normal behaviour", and the app's normal is to respect the
// file. Authored ASS overrides only the marked fields; size remains a
// proportional libass scale. These bits match PLAIN_ASS_* in plainass.h.
#define PLR_LEG_NADA  0
#define PLR_LEG_COR   1
#define PLR_LEG_FONTE 2
#define PLR_LEG_COR_BORDA 4
#define PLR_LEG_BORDA 8
#define PLR_LEG_FUNDO 16
#define PLR_LEG_POSICAO 32
#define PLR_LEG_NEGRITO 64
void player_leg_estilo_tocou(int campos);  // PLR_LEG_NADA zera
int  player_leg_estilo_tocado(int campo);
// DATA directory (not artwork) where art/player.txt is written. Called by
// main.c with the same value as ajustes_dir: without this the file would end up in the
// artwork folder, which the TV does not treat as persistent. See the note in
// prefsArquivo (player.c).
void player_dir(const char *dir);

#ifdef NV_SHOT_HOOKS
// Screenshots (tests/player_glass_shot.c): screen state without a pipeline.
void player_shot_estado(Uint32 agora, float pos, float dur, int tocando, int botao,
                        int barraFoco, int soBarra);
void player_shot_foco(int botao, int barra);
// Casa (2026-12-18): the person's pause, so a shot can show the paused frame behind the glass (pausavidro.h).
void player_shot_pausa_pessoa(int sim);
void player_shot_toast(Uint32 agora, const char *texto, const char *icone, int ambar, int modo);
void player_shot_esconder(void);
const char *player_shot_toast_texto(Uint32 agora);
void player_shot_carregando(int sim);
void player_shot_buscando(int sim);
void player_shot_video(int sim);
void player_shot_furo_real(void);
// Channel: the grid, the number, how far behind live, the focused button and the
// Information panel.
void player_shot_favorito(int f);   // 1 = Favourite button on the row, 2 = and the channel is in the favourites
void player_shot_canal(const AoVivoEpg *e, int numero, int atrasS, int botaoFoco, int info);   // comVideo without a hole: the artwork stands in for the video
#endif

// #202: the speed (hundredths) that the pipeline is MEASURED playing at; 100
// until the requested one is confirmed by the position against the clock (velocidade.h).
int player_velocidade_efetiva(void);

#endif
