// TYPE ON THE PHONE: a minimal HTTP server on the LAN, while the phone button card
// (celbotao.c) is open, in any text field.
//
// WHY IT EXISTS (owner's request, 02/10/2026): the Seekr key has 64 characters, and
// typing 64 symbols of a-zA-Z0-9_- on the D-pad is the worst part of setting up the
// app. The modal shows a QR with http://<TV-ip>:<port>/<token>; the phone opens a
// page with a large field, the person pastes and sends, and the text enters the
// modal's field by the same path as the system keyboard (whole value, filtered by
// the field's alphabet).
//
// SECURITY (the text is an API key in most fields):
//   - random token from /dev/urandom, single use: the first valid POST consumes the
//     token and the server closes;
//   - expires after CEL_VALIDADE_S or when the card closes (celular_fechar);
//   - only the page (GET) and the send (POST) on the exact token path; the rest is
//     404, and CEL_ERROS_MAX wrong paths bring the server down (guessing the token
//     would cost 2^39 attempts, not 30);
//   - body of at most CEL_CORPO_MAX bytes, Content-Length required;
//   - Host must be the address the QR shows (or 127.0.0.1), and an Origin, if it
//     comes, must be the same: no CORS, and no DNS rebinding;
//   - nothing leaves the TV: the server only answers, it never calls anyone;
//   - the received text NEVER goes to the log, only "recebido N bytes".
//
// PLATFORMS: POSIX sockets (LG webOS, Samsung .tpk, Android, Mac). On .wgt
// (Emscripten) the browser does not listen on sockets: celular_disponivel() = 0 and
// the modal stays as it was (without the panel).
//   MEASURED (02/10/2026): Mac (curl + Chrome) and Android on the TCL (release APK,
//   curl from the Mac to the TV: page 200, send delivered to the field, server closes
//   with Voltar).
//   NOT MEASURED: LG (the webOS jail or firewall may block an outside connection on a
//   high port; the TS proxy only listens on 127.0.0.1) and Samsung .tpk (it has the
//   internet privilege; listening not tested). The log says "[celular] servidor no ar"
//   = bind/listen worked (server up); "[celular] pagina aberta" = the phone arrived.
//   If the TV does not let it in, the panel appears but the phone does not open the page.
#ifndef NV_CELULAR_H
#define NV_CELULAR_H
#include <stddef.h>

#ifndef CEL_VALIDADE_S
#define CEL_VALIDADE_S 300
#endif
#define CEL_CORPO_MAX  4096
#define CEL_ERROS_MAX  30

enum { CEL_PARADO = 0, CEL_ESPERANDO, CEL_RECEBIDO, CEL_EXPIROU, CEL_FALHOU };

int  celular_disponivel(void);
// Starts the server with a new token. `titulo` (translated already or not: it goes
// through i18n here) goes into the page header. 1 = up; 0 = no network / no IP.
// App thread (uses i18n).
int  celular_abrir(const char *titulo);
void celular_fechar(void);
int  celular_estado(void);
// http://<ip>:<port>/<token>, or "" when down.
const char *celular_url(void);
// 1 TIME, when the text arrived (already without spaces at the ends). `dst` receives up to n-1 bytes.
int  celular_pegar(char *dst, size_t n);

// Casa (2026-12-14): SEVERAL FIELDS IN ONE PAGE (Reddit: an Xtream account asked for the QR
// once per field, four scans to type one account). With n > 0 the page of the NEXT
// celular_abrir calls shows n one-line inputs with these labels (they go through i18n; the
// pointers must outlive the server, use literals) and a single send. The text delivered by
// celular_pegar is then the n fields joined by '\n' (always n-1 breaks, each field trimmed,
// an empty field stays empty); it counts as received when at least one field has text.
// n = 0 goes back to the single text area. App thread, with the server down or before
// reopening it. Security rules unchanged: one token, one use, nothing in the log.
#define CEL_CAMPOS_MAX 4
void celular_campos(const char *const *rotulos, int n);

// Casa (2026-12-14): A LINK ABOVE THE FIELDS, for a sign-in that happens on another site and
// ends with a code to bring back (WeTrakr: wetrakr.h). The page of the NEXT celular_abrir calls
// shows a button-link to `url` (opens in a new tab, no referrer) labelled `rotulo` (goes through
// i18n; a literal), and the page explains the three steps. With a link the address lives
// CEL_VALIDADE_LIGACAO_S instead of CEL_VALIDADE_S: signing in elsewhere takes longer than
// pasting a key. Only with fields (celular_campos); NULL or "" removes it. The url is copied.
#define CEL_VALIDADE_LIGACAO_S 600
void celular_ligacao(const char *url, const char *rotulo);

// --- testes ---
int  celular_porta(void);
#endif
