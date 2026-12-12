#ifndef NV_ARRANQUE_H
#define NV_ARRANQUE_H
// START-UP TRACE (webOS only). #317 and #211: two LG UK65xx (2018, webOS 4.0)
// "close on opening", without a single byte of log. The normal log only exists after
// main() and the crash handler (queda.c) is only armed after SDL_Init, so a death before
// that, or inside a static constructor of the binary, left nothing. Here:
//   - a priority 101 constructor (before any other) arms the crash handler
//     on a file in /tmp and writes the first stage;
//   - main.c notes each following stage (a write of a few bytes);
//   - the next opening, if the previous one did not get past the first frame, puts
//     "[arranque] previous session stopped at <stage>" in the log and translates the report.
// A LOADER failure (missing lib, illegal instruction before any of our code) still leaves no
// possible trace: only the binary's output over SSH shows it.
void arranque_etapa(const char *nome);
// Call right after the freopen of the log, still at the start of main().
void arranque_relatar(void);
// After rede_preparar and before app_iniciar: if the previous session died at start-up,
// it sends the trace + crash report ONCE to the log server (no account, 4 s cap),
// only with automatic sending on. #317.
void arranque_enviar(void);
// avisos_iniciar rearms the handler for another file; this keeps the fixed /tmp copy
// written too.
void arranque_espelhar_queda(void);
#endif
