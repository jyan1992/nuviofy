// PLAY WHILE CHECKING (2.0.2): the player opens with the first automatic candidate at the
// same instant its check starts, instead of waiting for the verdict. Only the SHARED STATE
// between the thread that checks (streams.c) and the main thread that starts the player
// (app.c) lives here, with no network, no SDL and no stream list: tests/fonteantecipa.c
// exercises the fallbacks without a TV.
//
// The check stays the same, one candidate at a time, and whoever decides the order is still
// the queue in fonteauto.c. This is only the FIRST of the queue, and only when it already has
// a playable link (without resolving a torrent first). If it does not serve (not video, a
// warning address, empty playlist, dead), or the player failed before the verdict, the app
// goes back to waiting and the queue moves on to the next one exactly as before. It never
// lowers the quality because of this.
#ifndef NV_FONTEANTECIPA_H
#define NV_FONTEANTECIPA_H

enum { FA_NADA = 0, FA_CONFERINDO, FA_OK, FA_RUIM };

// Main thread, BEFORE asking for a choice: opens a new round and deletes what the previous one
// published. An old thread still checking loses the right to publish (its token is no longer
// the current one).
unsigned fa_nova_rodada(void);
// Checking thread, at the start of the choice: the token of the round in progress.
unsigned fa_rodada_atual(void);

// Checking thread: `indice` is the candidate the player can already open, and `geracao` the list's
// (streams.c discards it if the list changed). No effect if the round is no longer the current one.
void fa_publicar(unsigned rodada, int indice, unsigned geracao);
// The verdict of the check for that candidate. No effect outside the round.
void fa_concluir(unsigned rodada, int indice, int servi);

// Main thread: the state of the current round. Returns the published index (or -1) and the state
// in *estado; *geracao receives the list's at publication.
int fa_ver(int *estado, unsigned *geracao);

// Main thread: the player failed on the candidate opened before the verdict. When the check
// finishes, it treats the candidate as bad even if it says it serves. fa_player_falhou_foi() is
// the question from the other side.
void fa_player_falhou(int indice);
int  fa_player_falhou_foi(unsigned rodada, int indice);

// THE MAIN THREAD'S DECISION, per frame, while the choice is in progress.
//   abertaIdx  the candidate the player opened before the verdict (-1 = none)
//   pubIdx/estado  what the checking thread published (fa_ver, already checked against the list's
//              generation)
//   playerFalhou  the player marked an error
enum { FA_ACAO_NADA = 0, FA_ACAO_ABRIR, FA_ACAO_DESFAZER_VEREDITO, FA_ACAO_DESFAZER_PLAYER };
int fa_acao(int abertaIdx, int pubIdx, int estado, int playerFalhou);
// The final choice came out: 1 = the player already plays this same source (does not reopen nor
// restart the count); 0 = the one opened before (if any) must be undone.
int fa_ja_tocando(int abertaIdx, int escolhida);

// SOURCE PREPARED WHEN OPENING THE TITLE (optional): when the choice made on the title's page
// still serves a Play. No state and no network: the main thread passes what it knows. 1 = serves
// (opens without checking again); 0 = discards and Play chooses as always. It only works for the
// SAME target (title and episode), the SAME list, the SAME remembered source, while the link is
// valid and the source is still on automatic.
#define FA_PREPARADA_VALE_MS 45000u
#define FA_LINK_VALE_MS 60000u
#define FA_BUFFER_VALE_MS 120000u
#define FA_RENOVAR_INTERVALO_MS 30000u
typedef struct { const char *alvo; unsigned lista; int lembrada, idx; unsigned idadeMs; } FaPreparada;
typedef struct { const char *alvo; unsigned lista; int lembrada, n, idxDisponivel; unsigned idadeListaMs; } FaAgora;
int fa_preparada_vale(const FaPreparada *p, const FaAgora *a);
// The ready Android buffer keeps the bytes for a limited window. A renewed native hash has its
// own age: it does not inherit the age of the addon's URL.
int fa_preparada_vale_buffer(const FaPreparada *p, const FaAgora *a,
                            int bufferPronto, int linkRenovado);

#endif
