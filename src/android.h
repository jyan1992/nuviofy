// Bridge of the core to Android (exists only with -DNV_ANDROID). Called early in
// main(), AFTER the session log has already been redirected to the file.
#ifndef NV_ANDROID_H
#define NV_ANDROID_H
#ifdef NV_ANDROID
#include <stddef.h>
// Writes the line "[tv] ..." to the log (same format as the .tpk host, LogaTv),
// mirrors stdout/stderr to logcat (tag "nuvio") without removing anything from the file, and
// asks SDL to let Back reach the app instead of closing the Activity.
void android_iniciar(void);
void android_limpar_cache(void);
// Saved device mode: changes the existing Activity, without recreating native state.
void android_interface_modo(int mobile);
// Saves a local copy of the record through the Android file picker.
// The messages are already translated; it does not send or alter the original record.
void android_baixar_registro(const char *arquivo, const char *sucesso, const char *falha);
// Android device classification captured before SDL starts; never a screen heuristic.
int android_interface_mobile_auto(void);
#ifdef NV_TOUCH_UI
#include <SDL2/SDL.h>
// Host signal queued before the finger UP synthesized by SDL.
int android_toque_cancelado(const SDL_Event *e);
// Player orientation in full screen; mini/trailer keep the navigation.
void android_player_tela_cheia(int ativa);
#endif
// Asks Android for a surface of w x h pixels (SurfaceHolder.setFixedSize)
// and waits for it to arrive, BEFORE SDL_CreateWindow: on Android the SDL window
// takes the size of the surface, not the request. Used by the 4K setting. Returns 1
// if the surface came at that size.
int android_pedir_superficie(int w, int h);
int android_hdr_interface(int ativa);
// Hands the APK at `caminho` to the system installer (NuvioActivity.instalarApk,
// FileProvider). 1 = installer opened, 2 = missing the permission to install apps
// from this source (its screen was opened), 0 = failed. Call from the SDL thread.
int android_instalar_apk(const char *caminho);
// Prune superseded APKs before download; refuse while the installer is active.
int android_preparar_apk(const char *caminho);
// System text (sistexto.h). System keyboard with `inicial` in the field;
// voice in the given language ("pt-BR"); close both; and the next event in the queue
// of NuvioActivity (1 = one came in dst). The event format is in sistexto.c.
int  android_st_teclado(const char *inicial, int max);
int  android_st_ditar(const char *idioma);
void android_st_fechar(void);
int android_importar_fonte(int slot);
int android_fonte_evento(char *dst, size_t n);
int  android_st_evento(char *dst, size_t n);
// #205: NuvioActivity.volumesExternos (getExternalFilesDirs), one path per line,
// index 0 = primary/emulated. 1 = veio texto em dst.
int  android_volumes_externos(char *dst, size_t n);
// WHERE TO WATCH (ondever.c). List: "pacote\tnome" per line, malloc (freed
// by the caller), NULL if it failed. Open/store: 1 = opened.
char *android_listar_apps(void);
int android_abrir_app(const char *pacote);
int android_abrir_loja(const char *pacote, const char *nome);
// #501: entrega a URL a outro player (ACTION_VIEW, video/*). `pacote` vazio =
// o sistema escolhe. 1 = abriu.
int android_abrir_externo(const char *url, const char *titulo, const char *pacote);
// #501: players de video instalados, "pacote\tnome" por linha (malloc; NULL = falhou).
char *android_listar_players(void);
// Startup watchdog (#266, ArranqueVigia.kt): the stage of main() where the SDL thread
// is (static text) and a counter of presented frames. Only the SDL thread
// calls it.
void android_etapa(const char *nome);
// Casa (18/12/2026): the EGL context was lost (SDL_RENDER_DEVICE_RESET): reopen the app in a
// new process instead of drawing with dead textures (GitHub #13).
void android_reabrir_processo(void);
// HTTP THROUGH THE ANDROID STACK (#266/#332, NuvioActivity.httpPedir). Fallback to
// libcurl for simple requests: GET/POST with headers "Nome: valor" separated
// by '\n'. Returns the body (malloc, with 0 at the end; *n = bytes) and *status = HTTP;
// NULL = transport failure, with the reason in `erro`. Any thread.
char *android_http(const char *verbo, const char *url, const char *cabs,
                   const char *corpo, int prazoMs, int *status, int *retryAfter, long *n,
                   char *erro, size_t nErro);
void android_quadro(void);
#endif
#endif

