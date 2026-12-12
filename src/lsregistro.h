// Registry rules for the LS2 hub (LSRegister), with nothing webOS-specific inside: the
// video.c calls the lib through dlopen, and what can be tested on the Mac lives here.
//
// WHY IT EXISTS (registrations 1720-1774, webOS 4, 964 MB, 1.4.1): 1327
// LSRegister refusals in 36 sessions, one every 15 s while the app stayed
// open, and the log line with `msg=` full of garbage. Two things of ours:
//   1. the LSError was read wrongly. The `message` field is a POINTER (luna-service2,
//      include/public/luna-service2/lunaservice.h: `int error_code; char
//      *message; ...`), and the log printed the bytes of the pointer as text: that is why the
//      garbage changed on every attempt: it was the address of the new message;
//   2. the trailer tried again forever (a 15 s back-off with no ceiling), and each
//      refusal left the message allocated, because nobody called LSErrorFree.
// The code 4294966269 is -1027 = LS_ERROR_CODE_PERMISSION (-3 - 1024,
// lunaservice-errors.h): the hub said "Invalid permissions", not "name in use".
#ifndef NV_LSREGISTRO_H
#define NV_LSREGISTRO_H

// Codigos publicos do luna-service2 (_LS_ERROR_CODE_OFFSET = 1024).
#define LSR_UNKNOWN_ERROR   (-1 - 1024)
#define LSR_OOM             (-2 - 1024)
#define LSR_PERMISSION      (-3 - 1024)
#define LSR_DUPLICATE_NAME  (-4 - 1024)
#define LSR_CONNECT_FAILURE (-5 - 1024)
#define LSR_DEPRECATED      (-6 - 1024)
#define LSR_NOT_PRIVILEGED  (-7 - 1024)
#define LSR_NOT_PROXY_PRIV  (-8 - 1024)
#define LSR_PROTOCOL        (-9 - 1024)
#define LSR_EAGAIN          (-10 - 1024)

// Short name of the code ("PERMISSION"), or NULL if it is not one of the public ones.
const char *lsreg_nome_codigo(int codigo);

// 1 when the refusal does not change by itself within the session (permission, privilege,
// protocol): the hub decided by the process's role, and repeating only wastes.
int lsreg_recusa_da_sessao(int codigo);

// RETRY POLICY. `automatico` = nobody asked (the trailer offered on the detail); the opposite
// is the person pressing play.
//   - automatico: back-off 3 s, 8 s, 15 s, 30 s, 60 s and GIVES UP after 5
//     failures (2 if the refusal is from the session);
//   - the person's request: always tries: it is one call, and they want to see the error.
typedef struct {
  int falhas;          // seguidas, desde o ultimo sucesso
  int ultimoCodigo;    // da ultima recusa (0 = nenhuma)
  unsigned proximaMs;  // before this, automatico does not try
} LsRegEstado;

int  lsreg_pode_tentar(const LsRegEstado *e, unsigned agoraMs, int automatico);
void lsreg_falhou(LsRegEstado *e, int codigo, unsigned agoraMs);
void lsreg_deu_certo(LsRegEstado *e);
// 1 when automatico has already given up in this session (so the log says it once).
int  lsreg_desistiu(const LsRegEstado *e);

#endif
