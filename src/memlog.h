#ifndef NV_MEMLOG_H
#define NV_MEMLOG_H
#include <stddef.h>

// Only at the log points, never per frame. Without a valid /proc, empty suffix.
void memlog_amostra(char *sufixo, size_t tamanho);
void memlog_evento(const char *evento);
int memlog_pouca_memoria(void);
int memlog_android_fraco(void);   // Android com RAM total <= 3 GiB (box Onn); 0 fora
long memlog_livre_mb(void);   // MemAvailable em MiB; -1 = desconhecido
// Below this the webOS closes the app ("liberar memoria"); it is the warning threshold.
#define MEMLOG_PISO_MB 150
void memlog_devolver(void);    // malloc_trim: free heap given back to the system
// #415: reopening the pipeline after an error with the TV below the floor, and the OOM
// that closes the app. Below the floor it calls `aliviar` and reads again. 1 = may open
// (unknown memory counts as may open).
int memlog_pode_reabrir(long (*livre)(void), void (*aliviar)(void));

// #415: o aviso de MemAvailable baixo roda `cb` em vez de so malloc_trim —
// app.c registra aliviarMemoria (texturas + mkvass + texto + libass + heap).
void memlog_quando_aviso(void (*cb)(void));
#endif
