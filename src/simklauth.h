// Link Simkl on the TV itself, through the Simkl PIN flow.
//
// FLOW (the same as the web app, in js/data/repository/simklAuthService.js),
// and it is NOT the same as Trakt's: they are GETs, and there is no
// client_secret:
//   GET https://api.simkl.com/oauth/pin?client_id=..&app-name=..&app-version=..
//     -> {"result":"OK","user_code":"ABC123","verification_url":"...",
//         "expires_in":900}
//   GET /oauth/pin/<user_code>?client_id=..   (same query)
//     -> {"result":"KO"}                        not authorized yet
//     -> {"result":"OK","access_token":"..."}   ready
//
// WHAT CONSUMES THIS TODAY: the "Listas" tab of the Library (src/listas.c),
// which reads the FIVE Simkl watch states (/sync/all-items/<type>/<state>) with
// the token from here. Simkl has no named lists in its API (there is no
// equivalent of Trakt's /users/me/lists), so "Simkl lists" means those five
// states, and the screen says so instead of pretending otherwise. Since issue
// #110 the token also feeds src/simkl.c: the "Continuar assistindo" row (source
// "Simkl", or "Ambas" (Both) with the link) and the "+" with "Onde o + salva"
// set to "Plan to Watch do Simkl".
// Linking here still serves to get the CREDENTIAL to the account, and from
// there to the web app and the phone.
// KNOWN LIMIT, which differs from Trakt: here the pending request does NOT
// survive an app restart. The PIN lives only in memory. Trakt got that fixed
// because it actually bit (the owner authorized and the app had restarted in
// the middle); here it is noted instead of implemented. When it was written,
// nothing in this app consumed Simkl; today there are consumers (see above),
// but a pending PIN is still rare. If it becomes a problem, it is the same fix
// as in traktauth.c.
#ifndef NV_SIMKLAUTH_H
#define NV_SIMKLAUTH_H
#include <stddef.h>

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

#endif
