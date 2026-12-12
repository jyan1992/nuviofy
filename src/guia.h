// TV GUIDE: the channel list organized as a guide, not as a grid of posters.
//
// WHAT IT IS: rows by category (the order the addon declares them), each one with the
// channels of that category; on each card, the program ON AIR NOW and the next one,
// taken from the EPG grid (epg.c); a panel on the right with the channel description
// and the next three programs. The first row is "Favoritos", built from the marked
// channels: it is the "personalized" part of the request.
//
// TWO MODES, one module only:
//   - SCREEN: guia_abrir(), opaque background, back leaves to the home.
//   - OVERLAY (the "mini guide", since 25/09/2026): guia_overlay_abrir(), a STRIP at
//     the bottom over the full-screen video: the channel on air and two on each side,
//     now/next. OK on another channel switches; Blue opens the full guide with the
//     channel shrinking to the preview; it disappears by itself after 6 s.
//
// CATEGORY PANEL: holding UP or DOWN (~1.1 s) or the "Categorias" chip in the header
// opens a drawer with the sections; with the 768 channels of FrostView, going down
// line by line to "Canais Sportv" would take minutes of D-pad.
#ifndef NV_GUIA_H
#define NV_GUIA_H
#include <SDL2/SDL.h>
#include "catalogo.h"
#include "epg.h"
#include <stdint.h>
#include "gfx.h"   /* GfxRect de guia_logo_desenhar */

void guia_abrir(void);           // tela cheia
void guia_overlay_abrir(void);   // por cima do player (video continua atras)
int  guia_aberta(void);          // tela cheia em pe
int  guia_overlay_aberta(void);  // overlay em pe
int  guia_visivel(void);         // either one of the two

// Focuses the channel with this id if it exists in the list. Used by the home ("ver
// tudo" of the channel row already opens on the focused channel) and by the player
// (the overlay opens on the channel that is playing).
void guia_focar_id(const char *id);
void guia_reordenar(void); // presentation only; retain cached channels and focus

// Snapshot of all loaded categories, including hidden ones. Identity excludes
// account names/order; stale profile sessions cannot change visibility.
typedef struct { uint64_t chave, sessao; char nome[64], conta[96]; int oculta; } GuiaCategoria;
int guia_categorias(GuiaCategoria *out, int max);
int guia_categoria_definir(const GuiaCategoria *categoria, int ocultar);
// Save a multi-selection atomically; failed or stale editors change nothing.
int guia_categorias_definir(const GuiaCategoria *categorias, int n);

// Starts loading the channels without opening anything: the CH+/- of the remote works
// even when the guide was never opened, and it needs the list to know who comes next.
void guia_carregar(void);
// Invalidate a published/in-flight guide after the suggestions setting changes.
void guia_sugestoes_mudaram(void);
void guia_recarregar(int limparLista);
// New profile opening: closes the screen and invalidates the previous load without
// waiting for the network. The new profile's persisted cache stays available.
void guia_abrir_sessao(void);

// ZAP: the channel `dir` positions later (1) or earlier (-1) than `idAtual` in the
// guide order, already as a CatItem ready to play. 0 = list not loaded yet: call
// guia_carregar and try again on the next key press.
int  guia_zap(const char *idAtual, int dir, CatItem *saida);
// Same, but only PEEKS at the target (zapping banner): does not touch the origin of
// the request.
int  guia_zap_ver(const char *idAtual, int dir, CatItem *saida);
// Typing a number on Live TV (M7): the channel that the number leads to; `aplicar` 0
// only peeks. `fonte` receives the source name when the number exists in more than one.
// M3U list channel by URL (M9): the app plays the stored URL with the channel's
// User-Agent and Referer. guia_m3u_canal 1 = found; none of this goes to the log.
int  guia_e_m3u(const char *id);
int  guia_m3u_canal(const char *id, char *url, size_t nu, char *ua, size_t nua, char *ref, size_t nr);
int  guia_numero_canal(int numero, CatItem *saida, char *fonte, size_t nf, int aplicar);

// For the live channel OSD (aovivo.h): position in the guide order, category, favorite
// and the program on air of ANY channel in the list (zapping banner).
int  guia_info_canal(const char *id, int *numero, int *total, char *cat, size_t n);
int  guia_e_favorito(const char *id);
void guia_alternar_favorito(const char *id);
int  guia_programa_faixa(const char *id, time_t de, time_t ate, EpgProg *out, int cap);
int  guia_programa_proximo(const char *id, time_t t, int k, EpgProg *p);
int  guia_programa_agora(const char *id, time_t t, EpgProg *p);

void guia_evento(const SDL_Event *e);
// 1 while the reload requested by the channel addons panel is still running with the
// panel already closed (the island shows "Atualizando a lista de canais…").
int  guia_atualizando_lista(void);
// Ajustes mudou as listas M3U / guias XMLTV por URL: recarrega a lista.
void guia_fontes_mudaram(void);
// ONE source was removed from the configuration (Xtream/Stalker/M3U removed, addon
// removed): deletes its cache on disk and removes its channels from the screen.
void guia_fonte_esquecer(const char *chave);
// "Limpar lista de canais": apaga as listas em cache deste perfil e recarrega.
void guia_limpar_lista(void);
void guia_atualizar(float dt, Uint32 agora);
void guia_desenhar(Uint32 agora);

// 1 only once, when the user asked to leave full screen.
int  guia_quer_sair(void);
int  guia_foco_topo(void);   // pointer tests: chip in focus or -1

// 1 only once, when OK picked a channel: `saida` receives the CatItem ready for
// cat_acrescentar/player_abrir (full id, type "channel").
int  guia_pediu_canal(CatItem *saida);
// Casa (2026-12-11): catch-up program asked with the channel `id` (see guia.c, acaoOk).
int  guia_arquivo_pedido(const char *id, time_t *ini, int *minutos);
// Base of the addon that published the just-requested channel ("" for a Stalker portal).
// app.c now calls addons_definir_origem before fetching the source.
const char *guia_canal_origem(void);
// The declared catalog type of the channel of the last request ("tv", "channel",
// "live"...), for /stream/<tipo>/ ; see guia_canal_tipo in guia.c.
const char *guia_canal_tipo(void);

// The id of the focused channel, or "": the player uses it to know whether the overlay
// is pointing at the channel that is on air.
const char *guia_id_focado(void);

// --- the preview and the channel on air (25/09/2026) --------------------------------
// The guide preview is a "mini in the guide" session of the player (player.h). The
// guide only ASKS; the app executes, because opening a session and fetching a source
// belong to the app:
//   guia_pediu_preview        play this channel in the preview (player_mini_no_guia
//                             + player_manter_mini + the usual tocarCanal);
//   guia_pediu_parar_preview  close the preview session (left the guide, turned the
//                             preview off);
//   guia_pediu_restaurar      OK on the channel already playing: full screen, same flow;
//   guia_pediu_guia_cheio     Blue on the strip: full guide with the channel on air.
// guia_adotar_canal: the channel on air came to the preview (shrunk by the app); the
// guide focuses its row and stops following the focus until the next OK.
int  guia_pediu_preview(CatItem *it);
int  guia_pediu_parar_preview(void);
int  guia_pediu_restaurar(void);
int  guia_pediu_guia_cheio(void);
void guia_adotar_canal(const char *id);
void guia_preview_rect(float *x, float *y, float *w, float *h);
// The CatItem of a reminder's channel (and the origin for the source search): the
// guide's one when the list is loaded, otherwise just the id + name stored. 0 with no id.
typedef struct { char id[80]; char nome[140]; int altura; } GuiaVariante;
// The channel and its other resolutions in the Xtream list (see guia.c); 0 = not Xtream.
int  guia_variantes(const char *id, GuiaVariante *out, int max);
// Channels of the focused row for the Live TV diagnostic; `bases` (optional) receives
// each one's addon, `grupo` the row name.
int  guia_canais_para_teste(GuiaVariante *out, char bases[][600], int max, char *grupo, size_t ng);
int  guia_pediu_livetv_diag(void);
int  guia_pediu_config(void);      // Casa (2026-12-12): OK on the screen without any channel source
// The channel's source (ltv.h key); 0 = outside the list.
int  guia_fonte_do_canal(const char *id, char *chave, size_t n);
// The diagnostic writes format/mode/proxy into the source of the tested channel (M8),
// and the player reads the source's mode when it opens the channel (default = the one
// in Ajustes).
void guia_fonte_gravar_diag(const char *id, int formato, int modo, int proxy);
int  guia_proxy_do_canal(const char *id, int padrao);
int  guia_modo_do_canal(const char *id, int padrao);   // VERDE no guia completo
int  guia_item_do_canal(const char *id, const char *nome, const char *base, CatItem *it);

// --- THE CHANNEL'S LOOK OUTSIDE THE GUIDE (29/09/2026) -------------------------------
// The live player (aovivoui.c) draws the brand, the AO VIVO badge and the category label
// with the SAME functions as the guide's hero: the owner's rule for the logo (no tile;
// cut out of a single tone becomes white, `tom` 0.965; with its own background, rounded
// corners; no file, initials on a dark tile) lives in one place only. `cx` is the box
// where the logo is centered, fitting within maxW x maxH.
void  guia_logo_desenhar(const char *logo, const char *nome, GfxRect cx,
                         float maxW, float maxH, float tom, float a);
// Pilula vermelha "AO VIVO" de 32 px; devolve a largura.
float guia_selo_ao_vivo(float x, float y, float a);
// Etiqueta translucida de 34 px (categoria); devolve a largura (0 sem texto).
float guia_etiqueta(const char *s, float x, float y, float maxW, float a);
// Channel description WITHOUT the addon template ("Categoria: X Qualidades: FHD, HD
// N fonte(s)"): returns the text left outside it, or the whole description when it is
// not the template. It can return "" (the template was all there was).
const char *guia_desc_livre(const char *desc, char *buf, size_t n);

// CHANNEL SEARCH FOR THE SPOTLIGHT (spotlight.c): the published channels whose
// normalized name (buscanorm.h) contains `alvoNorm`, in guide order, up to `max`. 0
// while the list is not loaded yet. The pointers of guia_canal_campos are valid until
// the next republication of the list (only the drawing thread calls it).
int  guia_buscar_canais(const char *alvoNorm, int *indices, int max);
// Reads the list from the guide cache (the last one published) if the session does not
// have a list yet. It does not go to the network. The Spotlight calls it when it opens.
void guia_preparar_busca(void);
int  guia_canal_campos(int i, const char **id, const char **nome, const char **logo,
                       const char **cat, const char **base);

#endif
