// Link Simkl on the TV itself, through the Simkl device flow (AUTH V2, RFC 8628).
//
// Casa (2026-12-14): the app key is now an "AUTH V2" key. The old PIN flow (GET /oauth/pin, AUTH V1) is
// refused for it with HTTP 400 "use POST /oauth2/device instead of /oauth/pin". FLOW:
//   POST https://api.simkl.com/oauth2/device   (form: client_id, scope="media:read media:write")
//     -> {"device_code":"..","user_code":"ABCD-EFGH","verification_uri":"https://simkl.com/pin",
//         "verification_uri_complete":"https://simkl.com/pin?user_code=ABCD-EFGH","expires_in":900,"interval":5}
//   POST /oauth2/token (form: grant_type=urn:ietf:params:oauth:grant-type:device_code, client_id, device_code)
//     -> 200 {"access_token","refresh_token","expires_in":604800,"scope":".."}  ready
//     -> 400 {"error":"authorization_pending"}  keep polling; "slow_down" = +5 s; "expired_token" = stop
//     -> 401 {"error":"invalid_client"}         stop (the key is not a V2 key)
//   The access token lives 7 days, the refresh token 180 days (sliding, non-rotating). Renewal:
//   POST /oauth2/token (form: grant_type=refresh_token, client_id, refresh_token); see fioRenovar.
// device_code, access_token and refresh_token are secrets: they are never printed or logged.
// There is no "denied" answer in this flow (the user saying no looks like "pending"), so the deadline
// (expires_in) is the only way out.
//
// FILE OF A PROFILE (simkl-p<N>.txt): line 1 is the access token alone (so a file written by the old V1 flow, a
// single line, still loads: no expiry, used as it is); then optional lines "renova <refresh token>" and
// "expira <epoch seconds>". "!" alone means "disconnected on purpose".
//
// WHAT CONSUMES THIS TODAY: the "Listas" tab of the Library (src/listas.c), which reads the FIVE Simkl watch
// states (/sync/all-items/<type>/<state>) with the token from here. Simkl has no named lists in its API (there is
// no equivalent of Trakt's /users/me/lists), so "Simkl lists" means those five states, and the screen says so
// instead of pretending otherwise. Since issue #110 the token also feeds src/simkl.c: the "Continuar assistindo"
// row (source "Simkl", or "Ambas" (Both) with the link) and the "+" with "Onde o + salva" set to "Plan to Watch
// do Simkl".
// KNOWN LIMIT, which differs from Trakt: here the pending request does NOT survive an app restart. The device
// code lives only in memory. If it becomes a problem, it is the same fix as in traktauth.c.
#ifndef NV_SIMKLAUTH_H
#define NV_SIMKLAUTH_H
#include <stddef.h>

// Casa (2026-12-14): Simkl asks every request for a User-Agent that names the app (api-rules).
#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif
#define SMK_USER_AGENT "User-Agent: nuviofy/" NV_VERSAO

typedef enum {
  SMK_PARADO = 0,
  SMK_PEDINDO,
  SMK_AGUARDANDO,
  SMK_LIGADO,
  SMK_ERRO
} SmkEstado;

// Verdict of a poll answer (see simklauth_classificar in simklauth.c).
typedef enum { SMK_POLL_ESPERA = 0, SMK_POLL_OK, SMK_POLL_LENTO, SMK_POLL_NEGADO, SMK_POLL_FALHA } SmkPoll;
SmkPoll simklauth_classificar(int st, const char *corpo, char *tk, unsigned tam);
int simklauth_restante_s(void);   // segundos ate expirar; -1 sem codigo

void simklauth_comecar(void);
void simklauth_passo(unsigned agoraMs);

SmkEstado   simklauth_estado(void);
const char *simklauth_codigo(void);
const char *simklauth_url(void);
const char *simklauth_erro(void);

void simklauth_cancelar(void);
int  simklauth_carregar(void);    // le o token guardado; 1 quando havia
// Access token, or "" when there is no link. It exists since the Library
// started reading the Simkl lists (src/listas.c): until then nothing in this app
// consumed Simkl, and the token only served to get to the account.
const char *simklauth_token(void);
// Copy under lock + generation: queries with several requests do not mix
// accounts. dst NULL only reads the generation; zero is not used. Never store
// or log the copy.
unsigned long long simklauth_credencial_copiar(char *dst, size_t tam);
// Casa (2026-12-14): the access token of AUTH V2 lasts 7 days. simklauth_passo renews it by itself (a thread,
// never the UI) when less than 24 h are left. A caller that got a 401 with the credential of generation `cred`
// calls this: it returns 1 when the link has a refresh token and a renewal was asked for (keep the link, try
// again later), 0 when there is nothing to renew with (V1 token, or another credential): then the caller does
// what it did before (simklauth_invalidar_se). Never blocks, never touches the network.
int simklauth_renovar_apos_401(unsigned long long cred);
// Esquece o vinculo de TODOS os perfis (logout).
void simklauth_esquecer(void);
// Disconnect only the active profile.
void simklauth_desconectar(void);
// Simkl refused (401) a request that went out with the credential of generation
// `cred` (simklauth_credencial_copiar): it undoes the link of the CURRENT
// profile only if that is still the same credential. Returns 1 when it undid
// it; 0 = the 401 came from another one.
int simklauth_invalidar_se(unsigned long long cred);
// PER PROFILE, as with Trakt (simkl-p<N>.txt; the old simkl.txt becomes
// profile 1's). carregar_perfil chooses the profile and reads it; trocar_perfil
// does the same only when the profile changed, and returns 1 when Simkl was or
// became on: the caller forgets the caches of simkl.c and rebuilds the home.
int  simklauth_carregar_perfil(int perfil);
int  simklauth_trocar_perfil(int perfil);
int  simklauth_perfil_atual(void);   // Casa (2026-12-16): profile whose link is loaded

#endif
