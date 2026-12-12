// LOG ON THE LOCAL NETWORK (owner, 16/10/2026): this TV's log on a page of the home
// network, http://<tv-ip>:8099/log, to watch live, from the phone or the computer, why the
// source choice came out the way it did, without Tizen Studio.
//
// Rules:
//   - off by default (Settings > About and help > Log); on, a minimal HTTP server starts
//     on its own thread, which never touches the drawing thread;
//   - it only answers addresses on the local network (10/8, 172.16/12, 192.168/16) and the
//     device itself; only GET; only /log (the page) and /log.txt (the text);
//   - the text comes from the SAME file the log panel reads (registro_arquivo) and is
//     cleaned line by line before going out: URLs cut at the host, values of
//     apikey/token/password/Authorization replaced by "…", long runs of letters and digits
//     (keys) cut;
//   - it does not exist in the .wgt (the browser does not open ports).
#ifndef NUVIO_LOGREDE_H
#define NUVIO_LOGREDE_H

#include <stddef.h>

#define LOGREDE_PORTA 8099   // ocupada: uma livre (logrede_url diz qual)

// Called every frame: turns the server on or off according to the setting.
void logrede_configurar(int ligado, const char *arquivo);
// "http://192.168.1.20:8099/log" com o servidor de pe; "" desligado.
const char *logrede_url(void);
// Cleans one log line in place (exposed for tests). The line never grows.
void logrede_limpar(char *linha);

#endif
