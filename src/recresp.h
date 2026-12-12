// ANSWER TO A RECEIVED RECOMMENDATION (owner, 03/10/2026): "Ja assisti" on the Friends tab, and afterwards, if the
// person wants, liked / didn't like and a short message for whoever sent it. The rec goes to the "Assistidas" group.
//
// IT IS AUTOMATIC TOO: when the player finishes a title (or an episode of a series) that came from a recommendation,
// atividade.c calls recresp_marcar_assistida with its id: the SAME "end" rule the rest of the app uses (player_regra_concluiu
// or ATIV_FIM_PCT). The "O que achou?" card of the credits (reacao.c) is the one that asks for the answer, with no second card.
//
// THE STATE IS ON THIS DEVICE FIRST. It lives in recomendacoes-respostas.txt (one line per rec) and only then goes to the
// server (POST /v1/rec/resposta, sent by the recomenda.c thread). A network failure undoes nothing: the line stays
// "nao enviada" and goes out in the next cycle. The rec list (recomenda.c) does not keep this on purpose: it is rewritten
// by the server; this one is not.
//
// WITHOUT NUVIO_REC_URL nothing here is called (whoever draws hides the whole tab), but the functions stay safe: they store
// and never send.
#ifndef NV_RECRESP_H
#define NV_RECRESP_H
#include <stddef.h>

#define RECRESP_SEM_REACAO  (-9)   // the person did not say whether they liked it
#define RECRESP_TEXTO_MAX   60     // the same TEXTO_MAX as the server
#define RECRESP_MAX         120    // linhas guardadas (o dobro de REC_MAX)

typedef struct {
  long long rec;             // RecItem.id
  int  assistida;            // 1 = it went to "Assistidas"
  int  respondida;           // 1 = answered OR said "agora nao": does not ask again
  int  reacao;               // 1 | 0 | -1 | RECRESP_SEM_REACAO
  char texto[RECRESP_TEXTO_MAX + 4];
  long long quando;          // epoch da ultima mudanca
  unsigned versao, enviada;  // version > sent = the server does not know yet
} RecResp;

// The three gestures. All of them write NOW and mark the line for sending.
//   event WATCHED    "Ja assisti" (tab) or end in the player. Does not touch the answer.
//   event ANSWERED   reaction and/or text. Also counts as watched.
//   event SKIPPED    "Agora nao": watched and answered, without a reaction.
enum { RECRESP_EV_ASSISTIU = 1, RECRESP_EV_RESPONDEU, RECRESP_EV_PULOU };

// --- pure, for the test ----------------------------------------------------------
// Applies `ev` to `r` (which may be zeroed, with r->rec filled). Returns 1 when something changed, and only then does the
// version go up. ANSWERED with reaction RECRESP_SEM_REACAO does not erase a reaction already given; a NULL/"" text does not
// erase a text already given (the same contract as the server).
int  recresp_aplicar(RecResp *r, int ev, int reacao, const char *texto, long long agora);
// JSON body of POST /v1/rec/resposta for `r`. Returns the size, 0 if it did not fit.
size_t recresp_json(const RecResp *r, char *dst, size_t tam);

// Merges the state that the SERVER has of a received rec (GET /v1/rec) into `r`, so that "Assistidas" counts on the other
// devices of the same person:
//   terminou    rec.terminou (1 = watched on some device)
//   reacao      1 | 0 | -1, or RECRESP_SEM_REACAO (null)
//   texto       the message (may come empty)
//   respondido  epoch of the answer, 0 = never answered
// RULES: a line with a local change NOT sent (version > sent) is not touched: what the person did here wins until the server
// confirms. Otherwise the server only ADDS (watched and answered never go back), and its reaction/message wins when
// `respondido` is newer than the last local change, or when there is no value here. The merged line is left "enviada"
// (nothing to resend). Returns 1 if something changed.
int  recresp_mesclar(RecResp *r, int terminou, int reacao, const char *texto,
                     long long respondido, long long agora);

// --- estado ----------------------------------------------------------------------
int  recresp_ler(long long rec, RecResp *saida);   // 1 = ha linha
int  recresp_assistida(long long rec);
int  recresp_respondida(long long rec);
void recresp_marcar_assistida(long long rec);
void recresp_responder(long long rec, int reacao, const char *texto);
void recresp_pular(long long rec);
// Goes up on each local change; whoever draws rebuilds the list when it changes.
unsigned recresp_revisao(void);
// recresp_mesclar on the line of `rec` (created if needed). Does nothing for an empty state (neither watched, nor an answer,
// nor a reaction).
void recresp_do_servidor(long long rec, int terminou, int reacao, const char *texto,
                         long long respondido);

// --- network thread (recomenda.c) ---------------------------------------------------
// The next line to send: copies the body and returns 1, with `rec`/`versao` to confirm. 0 = nothing pending.
int  recresp_pendente(char *corpo, size_t tam, long long *rec, unsigned *versao);
// The server answered 2xx for `rec` at `versao`.
void recresp_confirmar(long long rec, unsigned versao);
// Sair da conta / trocar de perfil (recomenda_esquecer).
void recresp_esquecer(void);
void recresp_abrir_sessao(void); // invalida memoria sem apagar respostas salvas
#endif
