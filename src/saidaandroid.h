#ifndef NV_SAIDAANDROID_H
#define NV_SAIDAANDROID_H
// WHY THE PREVIOUS PROCESS DIED, read from the line that NuvioActivity builds with
// ApplicationExitInfo (NUVIO_SAIDA_ANTERIOR, "motivo=<nome>(<codigo>) ...").
//
// The live-session mark (avisos.c) only says that the session did not say goodbye.
// On Android that includes things that are not a crash: the app's own update ("stop
// ... due to installPackageLI", 86 sessions of 2.0.1 on D1), force stop, swiping the
// app out of recents ("SwipeUpClean") and a permission change. Counted as crashes,
// they lit the "the app closed by itself" warning and, under 60 s, went into the
// fast-crash count of safe mode (seguro.h).
//
// Returns 1 when the code is one of these reasons; 0 for crash, ANR, lack of memory,
// signal (the system's SIGKILL is ambiguous), unknown reason, or a missing or
// unreadable line. When in doubt, it still counts as a crash.
int saida_android_nao_foi_queda(const char *saida);
#endif
