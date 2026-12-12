// GOODBYE FROM THE .tpk (native Samsung): what the .NET host reports in the log becomes
// the despedida.txt that dados_despedida_ler reads at the next startup, as
// NuvioActivity does on Android.
//
// Without this EVERY exit from the TV (Exit key, power off, Home with the app killed
// in the background) counted as "previous session crashed": the host calls OnTerminate,
// releases the player, hides the windows and arms _exit without the app's main() ever
// reaching avisos_encerrar. Measured in D1 (1.7.0, 6 h): of the 23 crashes of
// tizen-tpk with a session log, 19 end with "exit: main window hidden",
// XF86Exit or XF86PowerOff; 3 are real crashes (free() invalid pointer).
//
// "oculto" (hidden) is written when the window goes away, the app pauses or ends, or
// Exit/PowerOff arrives; it is erased when the window comes back, the app resumes or
// another key arrives (proof that it was still in use). "fim" (clean exit) is never overwritten.
#ifndef NV_TPKDESP_H
#define NV_TPKDESP_H

// File path (dados/despedida.txt). Without calling it, nothing is written.
void tpkdesp_iniciar(const char *dirDados);
// Line the host sent to nv_tpk_log (without the "[host] " prefix).
void tpkdesp_linha(const char *linha);
// Name of the NUI key (Key.KeyPressedName), only when pressed.
void tpkdesp_tecla(const char *nome);
// 1 = line/key that hides, -1 = that shows back, 0 = neutral.
int tpkdesp_classificar_linha(const char *linha);
int tpkdesp_classificar_tecla(const char *nome);

#endif
