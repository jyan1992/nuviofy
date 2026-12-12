#ifndef NV_QUEDA_H
#define NV_QUEDA_H
#include <stdio.h>
// WHERE THE APP DIED. "The previous session did not say goodbye" (avisos.c) says there was
// a crash, not where: on 2.0.0 two webOS 5+ TVs added up to 12 crashes and the log had no
// line about the reason. Here the fatal signal writes, into a file of its own, the signal,
// the address of the fault, pc/lr, a piece of the stack and the module map; the next
// startup translates everything into "module+offset" and puts it in the log, which is what
// the automatic sending carries. The offset is that of the loaded module (the tombstone's
// rel_pc): it works straight in llvm-addr2line.
//
// queda_armar is only for where the process is ours (webOS): SA_RESETHAND and return,
// without calling anyone. On Android the process belongs to ART, which uses SIGSEGV on its
// own; for it there is queda_armar_encadeado (below).

// Installs the handlers. `arquivo` is the full path of the report; the string is copied.
// Call it once, early, on the main thread.
void queda_armar(const char *arquivo);

// ANDROID < 12 (#318): no tombstone in ApplicationExitInfo, and the "crash-nativo
// status=11" arrives without saying where. Same report, but the handler CHAINS:
//  * ART installs its own through libsigchain, which intercepts the sigaction() of every
//    library in the process. Whoever calls sigaction(SIGSEGV) becomes the "user" handler
//    of the chain; ART runs FIRST (implicit null check, stack overflow, suspension in
//    managed code) and only passes on what is not its own. There is no order to set up
//    here: the normal sigaction already comes after ART.
//  * the previous handler that sigaction returns is the one from debuggerd (installed at
//    process start). After recording, this calls that one with the same siginfo/context:
//    tombstone, ApplicationExitInfo and the process death proceed as they would without
//    us. Nothing is swallowed.
//  * a pc inside managed code (.oat/.odex/jit) does not record: without libsigchain it
//    would only reach here, and then the previous handler is ART's.
//  * only open/read/write/poll in the handler. No dladdr nor _Unwind_Backtrace: both take
//    the linker mutex (dl_iterate_phdr), and a crash in the middle of a dlopen (a codec or
//    FFmpeg loading) would become a hang instead of a crash. The module comes from
//    /proc/self/maps, filtered right there to the lines that contain some address from the
//    report (an app's maps has thousands of lines).
// `antes` (may be NULL) runs in the handler with the report already written and must also
// be async-signal-safe (android.c drains the end of the log into the file).
void queda_armar_encadeado(const char *arquivo, void (*antes)(void));

// Reads the report from the previous session, prints the "[queda] ..." lines and deletes
// the file. Returns 1 if there was a report.
int  queda_relatar(const char *arquivo);
// Second destination of the SAME report: the handler writes to both (only open/write). The
// startup trace (arranque.c) re-arms the handler afterwards, for another file; a crash in
// the middle of app_iniciar must still be findable in the one in /tmp.
void queda_espelho(const char *arquivo);
// The same as queda_relatar, writing to `saida` (e.g. open_memstream).
int  queda_relatar_em(const char *arquivo, FILE *saida);
#endif
