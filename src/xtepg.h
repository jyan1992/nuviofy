// SHORT XTREAM GUIDE, channel by channel (#158).
//
// WHY IT EXISTS: on the record 6311 (LG C4, Romanian Xtream) the provider's own XMLTV guide
// went past the 32 MB cap and was ignored ("provider guide: larger than the cap, ignored"), and
// none of the five epgshare01 sources the app downloaded covered Romania: 900 channels without
// a single programme line. player_api.php has get_short_epg, which returns the next
// programmes of ONE channel in a few KB. Asking only for the channels the screen is
// showing answers "what is on now" on any Xtream, with no large file and no need to match names.
//
// HOW: the guide calls xtepg_querer for each Xtream channel it draws without a guide;
// a thread of its own asks one at a time (in series: the panel answers 429 to a burst) and the
// result enters the screen in xtepg_passo, on the drawing thread.
// Everything the screen reads (titles) only changes in xtepg_passo: an EpgProg obtained
// here is valid until the next xtepg_passo, as the one from epg.h is valid until epg_passo.
//
// VALIDITY: 30 min per channel, or less if the last stored programme has already ended;
// a network failure retries in 10 min.
#ifndef NV_XTEPG_H
#define NV_XTEPG_H

#include <time.h>
#include "epg.h"

void xtepg_querer(const char *id);          // fio de desenho; nao bloqueia
void xtepg_passo(void);                     // fio de desenho, por quadro
int  xtepg_tem(const char *id);             // ha programa guardado
int  xtepg_carregando(const char *id);      // request still without an answer
int  xtepg_agora(const char *id, time_t t, EpgProg *p);
int  xtepg_proximo(const char *id, time_t t, int k, EpgProg *p);
// Like epg_faixa: with `out` it returns at most `cap`; with out NULL, the total.
int  xtepg_faixa(const char *id, time_t de, time_t ate, EpgProg *out, int cap);
int  xtepg_faixa_desde(const char *id, time_t de, time_t ate, int pular, EpgProg *out, int cap);
// Forgets everything (profile switch or Xtream account change).
void xtepg_limpar(void);
// Distinguish a real empty response from a failed request in the guide.
enum { XTEPG_PARADO, XTEPG_CARREGANDO, XTEPG_PRONTO, XTEPG_VAZIO, XTEPG_FALHOU };
int xtepg_estado(const char *id);
void xtepg_priorizar(const char *id);

#endif
