// LATENCY PER ADD-ON, PER TV (#202, "stream start time").
//
// Measured on the D1 (07/10, 367 starts): PenguPlay is the last to arrive in almost every
// search (median 6.3 s, p90 15.8 s), WebStreamr does not answer in 41 of 43 cases, and there
// are hundreds of "second attempt (30 s)" from a silent add-on. Whoever waits for them pays
// at the moment of Play. Here is kept the memory of what each one did on THIS TV (the
// network, the provider and the region change from house to house): a short window per
// configuration and profile identity, in a small file.
//
// WHAT IS DONE WITH THIS, and only this:
//   - a SILENT add-on (no answer in the last ADDONSTATS_MUDO_IGNORA consecutive searches) or
//     CONSISTENTLY SLOWER than the person's wait stops holding the automatic decision. It
//     keeps being queried and, when it answers, it goes into the manual list as always;
//   - the second attempt of whoever was already silent drops from 30 s to 10 s, and
//     disappears when it was silent the last ADDONSTATS_MUDO_PULA times.
// Nothing here changes the order or the quality: it only changes HOW LONG one waits.
//
// Pure (no SDL/network). The file comes in through addonstats_carregar /
// addonstats_serializar; addonstats_ler/salvar connect that to dados.h and are left out when
// NV_ADDONSTATS_PURO is defined (the Mac test).
#ifndef NV_ADDONSTATS_H
#define NV_ADDONSTATS_H

#define ADDONSTATS_JANELA 8          // amostras guardadas por identidade
#define ADDONSTATS_MAX 288           // nomes (128 addons + 160 scrapers de plugin)
#define ADDONSTATS_MUDO_IGNORA 2     // consecutive without an answer: stops waiting
#define ADDONSTATS_MUDO_PULA 3       // seguidas: sem segunda tentativa
#define ADDONSTATS_SEGUNDA_MUDO_S 10 // second attempt of whoever was already silent

// A real search finished for this add-on. `ms` = time from the trigger to the answer (or
// until giving up); `respondeu` 0 = silent (timeout or transport error; an empty list COUNTS
// as an answer).
void addonstats_registrar(const char *nome, unsigned ms, int respondeu);
// How many consecutive searches, from the most recent backwards, got no answer.
int  addonstats_mudo_seguidas(const char *nome);
// 1 when, in at least 3 samples, 2 out of 3 went past `limiteMs` (silent counts as having
// gone past).
int  addonstats_lento(const char *nome, unsigned limiteMs);
// 1 when it stops holding the automatic decision: silent in a row, or slow. `limiteMs` = the
// wait in Settings; 0 = ignores nobody (no wait, or "Todos os add-ons").
int  addonstats_ignoravel(const char *nome, unsigned limiteMs);
// Deadline of this add-on's second attempt, in seconds: `padraoS` for whoever never failed,
// ADDONSTATS_SEGUNDA_MUDO_S for whoever was silent in the last search, 0 = do not try again
// (silent the last ADDONSTATS_MUDO_PULA times).
int  addonstats_segunda_s(const char *nome, int padraoS);
// Median (ms) of the samples that answered; 0 with no sample.
unsigned addonstats_mediana(const char *nome);

// Arquivo de texto: uma linha por chave opaca, "chave\tms:ok ms:ok ...".
int  addonstats_serializar(char *dst, unsigned tam);
void addonstats_carregar(const char *texto);
void addonstats_zerar(void);

#ifndef NV_ADDONSTATS_PURO
// Reads and writes dados_dir()/fonte-latencia.txt. Read once at startup; saving is cheap and
// only writes when something changed since the last save.
void addonstats_ler(void);
void addonstats_salvar(void);
#endif
#endif
