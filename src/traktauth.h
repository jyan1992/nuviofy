// Link Trakt on the TV itself, through the Trakt DEVICE CODE flow.
//
// WHY THIS EXISTS. MEASURED on the owner's account: the Nuvio credentials RPC
// (`sync_pull_provider_credentials`) returns tmdb, mdblist, animeskip, introdb and
// the debrid services, and NO `trakt`. As `art/trakt.txt` stopped going into the
// package (it was the credential of whoever built it), whoever installed it would be
// left without Trakt, and "Continuar assistindo" comes from it. Waiting for the web
// app to write the line into the account would only solve it for people who already
// use the web app.
//
// The flow is Trakt's own, the same one the web app uses:
//   POST https://auth.trakt.tv/oauth/device/code  {client_id}
//     -> {device_code, user_code, verification_url, expires_in, interval}
//   POST /oauth/device/token  {code, client_id, client_secret (optional)}
//     -> 200 with the token; 400 not authorized yet; 409 already used;
//        410 expired; 418 denied; 429 slow down.
//
// IMPORTANT DIFFERENCE FOR THE ACCOUNT LOGIN SCREEN: Trakt's `user_code` is SHORT
// (8 characters) and the address is fixed. That can be read on the TV and typed on
// the phone: no QR is needed, unlike the 32 hexadecimal digits of the account login.
#ifndef NV_TRAKTAUTH_H
#define NV_TRAKTAUTH_H

typedef enum {
  TRA_PARADO = 0,
  TRA_PEDINDO,     // buscando o codigo
  TRA_AGUARDANDO,  // code on screen, waiting for the person to authorize
  TRA_LIGADO,      // token obtido
  TRA_ERRO,
  TRA_INVALIDO     // token recusado (401) e refresh impossivel ou negado
} TraEstado;

// Starts the flow on its own thread. Idempotent while one is in progress.
void traktauth_comecar(void);

// One step. Call once per frame; it does not block. This is where the poll is
// rescheduled: the interval comes from Trakt itself, and it goes up when Trakt sends 429.
void traktauth_passo(unsigned agoraMs);

TraEstado   traktauth_estado(void);
const char *traktauth_codigo(void);    // user_code, para exibir
const char *traktauth_url(void);       // verification_url
const char *traktauth_erro(void);
int traktauth_aguardando(void);

void traktauth_cancelar(void);

// THE LINK IS PER PROFILE (trakt-p<N>.txt). The old trakt.txt, from before profiles,
// belongs to profile 1 and only to it: it becomes trakt-p1.txt on the first read and
// is never copied to another profile. See the note at the top of traktauth.c.
//
// Loads the token saved for the profile in force (1 until someone says another) and
// applies it in trakt.c. 1 when there was a token.
int  traktauth_carregar(void);
// The same, choosing the profile first. Call it at start-up, after dados_iniciar and
// perfis_carregar_ativo, with perfis_ativo().
int  traktauth_carregar_perfil(int perfil);
// PROFILE SWITCH: forgets the credential in use (trakt_esquecer, including the one that
// came from the account through sync) and loads the new profile's, or none. 0 when the
// profile is the same. Returns 1 when Trakt was or became on, that is, when the Trakt
// rows on screen belong to the wrong profile and the home has to be rebuilt. A poll or
// renewal thread still running ends up writing to the file of the profile that asked
// for it, never to the new one.
int  traktauth_trocar_perfil(int perfil);
int  traktauth_perfil(void);

// Forgets the link of ALL profiles (called on signing out of the account).
void traktauth_esquecer(void);
// Disconnect only this profile; keep the local opt-out across account sync.
void traktauth_desconectar(void);
int traktauth_desconectado(void);

#endif
