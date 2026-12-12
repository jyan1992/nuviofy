// Discord: "Watching <title>" on the person's profile (#222).
//
// HOW, and why not by the usual route. Classic Rich Presence talks to the Discord
// app running ON THE SAME MACHINE (local RPC), and the TV does not have it. The
// HTTP scope that would write the activity (`activities.write`) is closed to apps.
// What exists for a device without Discord is the Social SDK one: the person links
// the account with the scopes `openid sdk.social_layer_presence`, and the app opens
// the Discord GATEWAY with that OAuth token and sends the presence (op 3).
//
// The Social SDK binary is no use here: it only ships builds for Windows/Mac/Linux
// x64, Android, iOS and consoles, nothing for ARM webOS, nothing for a browser. So
// the protocol is spoken directly: login by code (OAuth2 device flow, the same
// screen as Trakt), our own websocket (discordws.c) and three gateway messages.
// The same thing the MIT library Discord-Social-RPC does in Rust.
//
// PRIVACY: nothing leaves before the person links, and the link is per profile
// (profile = person). With nothing touching it for 60 s the gateway closes, and
// Discord clears the activity by itself when the session drops.
#ifndef NV_DISCORD_H
#define NV_DISCORD_H

typedef enum {
  DIS_PARADO = 0,  // sem vinculo
  DIS_PEDINDO,     // buscando o codigo
  DIS_AGUARDANDO,  // code on screen, waiting for the person to authorize
  DIS_LIGADO,      // token guardado
  DIS_ERRO,        // o pedido de codigo ou a autorizacao falhou
  DIS_INVALIDO     // token recusado e o refresh tambem
} DisEstado;

// 1 if the app was compiled with the Discord client id. Without it the line does
// not even appear in Settings.
int discord_disponivel(void);

DisEstado discord_estado(void);
void discord_recarregar(void); // reload account-restored connection
void discord_comecar(void);       // pede codigo novo e mostra
void discord_cancelar(void);      // fecha o cartao de vinculo
void discord_esquecer(void);      // desvincula o perfil ativo
const char *discord_codigo(void);
const char *discord_url(void);
const char *discord_erro(void);

// Once per frame, from the main thread. Takes care of everything: profile change,
// link poll, token renewal, gateway and what is playing in the player.
void discord_passo(unsigned agoraMs);

// On exiting the app: closes the gateway (the activity disappears at once, without
// waiting for Discord to notice the drop).
void discord_encerrar(void);

#endif
