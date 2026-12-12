#include "arteurl.h"
// SPOTLIGHT: the search box that the remote's MICROPHONE button opens over any screen (the owner's
// request, 01/10/2026), instead of taking the person to the full Search screen.
//
// WHAT IT IS: a centered glass panel, with the field at the top, the on-screen keyboard on the left
// (the D-pad still needs it) and the list of results on the right, which changes WITH EVERY LETTER. The
// results come grouped (best result highlighted, Titulos, Pessoas, Colecoes, Canais, Catalogos and
// Addons), and with the field empty the list shows the profile's RECENT SEARCHES (the same ones from
// buscasrec.h that the Search screen uses) and "Em alta" (trending).
//
// WHO OPENS IT (research of 01/10/2026):
//   - Android TV: KEYCODE_SEARCH (84), which is what the microphone button of most remotes sends and
//     which Android DELIVERS to the app. NuvioActivity swaps it for F6. KEYCODE_ASSIST (219) and
//     KEYCODE_VOICE_ASSIST (231) the system does NOT deliver (documented in KeyEvent): a remote whose
//     button sends those opens Google Assistant and the app never finds out. Yellow (PROG_YELLOW) becomes F5.
//   - Samsung .tpk: "XF86BTVoice" DOES reach the app (MEASURED on D1: lines
//     "[tecla] tpk sem mapa: XF86BTVoice" from a 6+ on 1.6.0). tpk.c swaps it for F6; "XF86Yellow" becomes F5.
//   - Samsung .wgt: the microphone key is not in the registrable list of tizen.tvinputdevice. The shell
//     registers "Search" (10225, older remotes) -> F6 and passes yellow (405) through -> F5.
//   - LG webOS: the Magic Remote's microphone belongs to the system (LG: "no APIs are provided for
//     system-level voice control"). No key unknown to D1 looks like a microphone. What remains is YELLOW
//     (scancode 488, outside the Guia, which already uses it) and HOLDING OK on the Buscar item of the side bar.
//   - Mac/test: F6, F5 and "spotlight"/"voz" in /tmp/nuvio-key.
// F6 is "open by voice": where there is dictation (Android), dictation already starts. F5 is "open": only the box.
//
// DICTATION AND THE SYSTEM KEYBOARD: on Android, through sistexto.h (SpeechRecognizer inside the app with
// RECORD_AUDIO requested on first use; fallback to the system voice screen and the system keyboard, which
// has its own microphone). The text goes into the field while the person speaks or types.
// On Samsung (.tpk and .wgt) the ONLY voice route is the microphone button next to "Digitar pelo celular"
// (type from the phone): it opens Samsung's keyboard for the remote's microphone (entrada_texto.h,
// docs/plans/microfone-busca.md). The note below about webapis.voiceinteraction stayed as research: it was not used.
//
// LG AND THE SYSTEM KEYBOARD (research of 01/10/2026, NOT enabled):
//   The app uses the DEVICE's libSDL2 (no .so ships in the .ipk). On the C9 (webOS 4.5, firmware W19) it is
//   2.0.4: the list of symbols that webosbrew extracted (dev-toolbox-cli, common/data/05.40.20.01-HE_DTV_W19P_AFADATAA/
//   libSDL2-2.0.so.0.4.1.json) has SDL_StartTextInput and SDL_HasScreenKeyboardSupport, but Wayland is loaded
//   by dlopen, so the list does not say whether LG's backend turns the keyboard on. The compositor offers the
//   text protocol: text_model_factory/text_model (show_input_panel, commit_string) in webosbrew/wayland-protocols
//   protocols/merged/tv-4.x/text.xml, and text_model_interface in libwayland-webos-client across several firmwares.
//   The webosbrew port (webosbrew/SDL-webOS, branch webOS-2.30.x, src/video/wayland/SDL_waylandwebos_osk.c)
//   implements exactly that: SDL_StartTextInput -> text_model_activate, commit_string -> SDL_TEXTINPUT.
//   SUSPECTED (not measured) that the stock SDL does not do the same; the path that certainly works is to ship
//   SDL-webOS in the .ipk, a big change (exported video, keys and cursor go through it).
//   spot_abrir logs one line "[spotlight] lg sdl X.Y.Z osk=N textinput=N" per session: osk=1 would say the
//   TV's SDL claims to have an on-screen keyboard.
//   Nothing has been tested on the TV.
//
// SAMSUNG .wgt AND VOICE (research of 01/10/2026, NOT added):
//   webapis.voiceinteraction requires the privilege
//   http://developer.samsung.com/privilege/voicecontrol, level Public, since Tizen 6.0 (developer.samsung.com/smarttv/develop/api-references/
//   samsung-product-api-references/voiceinteraction-api.html). The normal .wgt declares required_version 5.5 (tools/tizen-config.xml).
//   INSTALLATION ON 4/5, from the open source of the verifier (git.tizen.org, platform/core/security/privilege-checker,
//   capi/src/privilege_manager.c, branches tizen_4.0, tizen_5.0, tizen_5.5 and tizen_6.0): a privilege that is not in the
//   version's database (or issued after the required_version) comes back as PRVMGR_ERR_NO_EXIST_PRIVILEGE and the
//   privilege_manager_verify_privilege loop CONTINUES; only the installation refuses a name with "/internal/", a privilege on
//   the blacklist and a level above the certificate (MISMATCHED_PRIVILEGE_LEVEL, which is not the case: voicecontrol is Public).
//   In other words: per the open Tizen, it does NOT break. NOT MEASURED on a Samsung from 2018-2020: the product firmware is
//   closed and may differ. Even installing it, on 4/5 webapis.voiceinteraction does not exist, and whoever uses it must test
//   its presence first. Nothing was added.
#ifndef NV_SPOTLIGHT_H
#define NV_SPOTLIGHT_H
#include <SDL2/SDL.h>

// Teclas sinteticas (ver o topo): quem traduz o controle manda estas.
#define SPOT_TECLA_VOZ   SDLK_F6
#define SPOT_TECLA_ABRIR SDLK_F5

// `voz` = 1 when the one who opened it was the microphone button: with dictation available it starts right away.
void spot_abrir(int voz);
// Opens without asking for the system keyboard (demo of the remote's Tips).
void spot_abrir_demo(void);
// Busca somente preferencias locais, sem consultas de catalogo/pessoas nem historico.
void spot_abrir_ajustes(int voz);
// "Buscar no guia" (Guia de uso): the guide's features and the settings that match.
void spot_abrir_guia(void);
// Reopens the local search after opening a result, restoring the query and the focus.
void spot_reabrir_ajustes(void);
void spot_fechar(void);
int  spot_aberto(void);
// Still on screen (open or leaving through the animation).
int  spot_visivel(void);
// Input settled: the background behind can be frozen (see app.c).
int  spot_cheio(void);
void spot_evento(const SDL_Event *e);
void spot_atualizar(float dt, Uint32 agora);
// `veuPronto` = 1 when the veil has already been painted on the frozen copy of the background.
void spot_desenhar(Uint32 agora, int veuPronto);
// The full-screen veil, so that whoever freezes the background paints it inside the copy.
void spot_veu(void);

// What the person chose. Consumed on read, like busca_pediu_abrir.
enum {
  SPOT_NADA = 0,
  SPOT_TITULO,      // indice = indice no catalogo
  SPOT_PESSOA,      // index = title the person came from (-1 = came from the
                    // TMDB: abre por tituloTmdb/tituloTipo); tmdb/nome/arte
  SPOT_COLECAO,     // indice = col_folder(indice)
  SPOT_CANAL,       // id/nome/base do canal (guia_item_do_canal)
  SPOT_CATALOGO,    // indice = cat_fileira(indice)
  SPOT_ADDONS,      // opens the Addons screen
  SPOT_AJUSTE,      // indice = OpcaoId estavel da preferencia
  SPOT_GUIA         // indice = recurso do Guia de uso (ajustes_guia_ir)
};
typedef struct {
  int  tipo;
  int  indice;
  long tmdb;
  long tituloTmdb;
  char tituloTipo[8];
  char id[80];
  char nome[140];
  char arte[NV_ARTE_URL_MAX];
  char base[600];
} SpotPedido;
int  spot_pediu(SpotPedido *p);

// Texto que veio de fora (ditado, testes): substitui o campo.
void spot_texto_externo(const char *t);
const char *spot_consulta(void);
// For tests: how many rows the list has, the type and the text of row i, and the focused
// row (-1 with the focus on the keyboard).
int  spot_n_linhas(void);
int  spot_linha_tipo(int i);
const char *spot_linha_texto(int i);
int  spot_linha_focada(void);
// For tests: is the app keyboard open? Focus on the bar (1 field, 2 microphone, 0 outside it)?
// Current height of the body (0 = only the bar).
int  spot_teclado_app_aberto(void);
int  spot_foco_campo(void);
float spot_altura_corpo(void);
#endif
