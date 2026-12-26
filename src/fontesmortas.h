// Fontes VOD que nao abriram: identidade estavel, memoria por seis horas.
#ifndef NV_FONTESMORTAS_H
#define NV_FONTESMORTAS_H
#include "streams.h"
// Pode ser chamada de novo para reler o arquivo (ex.: inicio do app).
void fontesmortas_iniciar(void);
// O arquivo pertence a conta e ao perfil; abrir outro nunca apaga o anterior.
void fontesmortas_definir_escopo(const char *conta, int perfil);
// -1 se viva; caso contrario, segundos desde a falha.
long fontesmortas_idade(const Stream *s);
void fontesmortas_marcar(const Stream *s);
// Casa (2026-12-18): Debrid Stream also remembers, for the same six hours, a torrent the debrid
// service answered "not in cache" for (or is still downloading): the automatic pick skips it like
// a dead link. The kind only changes the words on the sheet.
enum { FM_FALHOU = 0, FM_FORA_CACHE = 1 };
void fontesmortas_marcar_tipo(const Stream *s, int tipo);
// FM_* of the remembered entry, -1 if there is none.
int fontesmortas_tipo(const Stream *s);
void fontesmortas_limpar(const Stream *s);
// Changes on mutations, profile changes, and expiry; independent of source count.
unsigned fontesmortas_versao(void);
#endif
