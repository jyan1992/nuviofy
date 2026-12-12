// Minimal websocket client, only what the Discord gateway needs: text, ping/pong and
// close. No compression, no extensions.
//
// WHY BY HAND: the TVs' libcurl (7.53.1) predates libcurl's websocket support (7.86),
// and the device SDK does not ship a websocket library. What the TV HAS is TLS via
// libcurl (rede_tls_*), and the protocol on top of it is small (RFC 6455).
// In the browser (Tizen .wgt) it uses the browser's own WebSocket.
//
// Everything is called from the main thread and NEVER blocks: the connection and the
// handshake run on a thread of their own, and dws_receber only reads what has already arrived.
#ifndef NV_DISCORDWS_H
#define NV_DISCORDWS_H

typedef struct DiscordWs DiscordWs;

enum { DWS_CAIU = -1, DWS_CONECTANDO = 0, DWS_ABERTO = 1 };

// "wss://host/path?query". NULL only if memory runs out.
DiscordWs *dws_abrir(const char *url);
int dws_estado(DiscordWs *w);
// 0 = queued/sent, -1 = closed or bounded queue full. Partial writes drain
// through dws_receber; sends never wait for socket writability.
int dws_enviar(DiscordWs *w, const char *texto);
// Proxima mensagem de texto completa (malloc, o chamador libera) ou NULL.
char *dws_receber(DiscordWs *w);
// Close frame code received (4004 etc), 0 if none came.
int dws_codigo_fechamento(DiscordWs *w);
// Closes and frees. Can be called in any state, including while connecting.
void dws_fechar(DiscordWs *w);

#endif
