// Casa (2026-12-14): WETRAKR as a watch tracker, asked on Reddit. The app tells WeTrakr what is
// playing (/scrobble/start, /pause, /stop) with the person's own WeTrakr account.
//
// SIGN-IN. WeTrakr gives third-party apps PKCE with an out-of-band redirect, not a short device
// code: the person opens the authorization page on the phone, signs in and receives a code to
// bring back. Settings shows the phone card (celbotao.c): its page has the link to WeTrakr and a
// field for the code, so one QR is enough. The code is then exchanged here for the tokens.
// No client secret exists in this flow. The client id is the app's own, compiled in from the
// build keys (NV_WETRAKR_CLIENT_ID); a build without it has no WeTrakr at all.
//
// API as read from the public clients (no official reference found): cenodude/CrossWatch
// (providers/auth and providers/scrobble/wetrakr) and the WeTrakr Kodi/Jellyfin plugins.
//
// Credentials are per profile (wetrakr-p<N>.txt in the app data dir), never pushed to the Nuvio
// account. Nothing is linked until the person signs in: off by default. Tokens, the code and the
// client id never go to the log.
#ifndef NV_WETRAKR_H
#define NV_WETRAKR_H
#include <stddef.h>

// --- pure helpers (tests/wetrakr.c) --------------------------------------------
// Scrobble body. `id` is "tt123" (film) or "tt123:S:E" (episode: show id plus numbers).
// 1 = written, 0 = the id is not an IMDb one.
int wetrakr_corpo(char *dst, size_t n, const char *id, double pct);
// PKCE S256: base64url, no padding, of SHA-256(verifier). 1 = written (43 characters).
int wetrakr_desafio(const char *verificador, char *dst, size_t n);
// The code as pasted: spaces and line breaks dropped. 0 when empty, too long for `n`, or with a
// character that has no place in an authorization code (anything outside A-Z a-z 0-9 - . _ ~ + / =).
int wetrakr_codigo_limpar(const char *bruto, char *dst, size_t n);
// Authorization address for the phone. 1 = written whole.
int wetrakr_url_montar(char *dst, size_t n, const char *clienteId, const char *desafio, const char *estado);

// --- sign-in -------------------------------------------------------------------
int  wetrakr_disponivel(void);              // this build carries a client id
int  wetrakr_ligado(void);                  // linked on the active profile
void wetrakr_usuario(char *dst, size_t n);  // account name of the active profile, "" if unknown
// Starts a sign-in on the active profile: new verifier, and the address to open on the phone.
int  wetrakr_login_url(char *dst, size_t n);
// The code brought back from the phone. Exchanged in the background; 0 = refused before any
// request (no sign-in pending, or the text is not a code).
int  wetrakr_trocar(const char *codigo);
enum { WTK_NADA = 0, WTK_OK = 1, WTK_RECUSADO = -1, WTK_SEM_REDE = -2 };
int  wetrakr_resultado(void);               // answer of wetrakr_trocar, ONCE; WTK_NADA while pending
int  wetrakr_trocando(void);                // an exchange is on its way
void wetrakr_desligar(void);                // active profile; revokes in the background
void wetrakr_esquecer(void);                // sign-out of the Nuvio account: every profile
int  wetrakr_carregar_perfil(int perfil);
int  wetrakr_trocar_perfil(int perfil);

// --- writes --------------------------------------------------------------------
// Same contract as mdb_scrobble: `evento` is SCR_EV_*, returns the call queued (SCR_*) or SCR_NADA.
int  wetrakr_scrobble(int evento, const char *id, double posSeg, double durSeg, double assistidoSeg);
void wetrakr_scrobble_drenar(unsigned ms);  // on exit: give a pending stop time to leave
#endif
