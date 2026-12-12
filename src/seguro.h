// SAFE MODE: the app automatically undoes a settings change that brought it down.
//
// THE PROBLEM. Settings such as "Fileiras da home" at 40, "Itens por fileira" at 24,
// the 4K interface or the glass interface use memory and GPU that a 1 GB TV may not
// have. When the app crashes for that reason, the person reopens it and it crashes
// AGAIN, because the value that brought it down is saved in the settings file: a loop
// that only undoes itself by erasing data or reinstalling. The owner asked that the
// memory warnings be worth something: "if the app closes, it comes back on its own at
// the previous value".
//
// HOW IT WORKS. Three parts; this module only has the second and third, and whoever
// knows which settings are risky and how to restore them is ajustes.c.
//
//   1. JOURNAL. When a RISKY setting changes (ajustes.c, RISCOS), ajustes.c calls
//      seguro_mudou(chave, anterior, novo). The change enters the journal (seguro.txt,
//      dados_gravar: atomic, this device only) as PROVISIONAL.
//   2. CONFIRMATION. A provisional change becomes CONFIRMED when the app stayed open
//      for SEG_CONFIRMA_S (3 min) after it, or when it exited cleanly (seguro_encerrar).
//      Once confirmed, this module never undoes it again.
//   3. STARTUP. seguro_iniciar receives avisos.c's verdict on the previous session (did
//      not say goodbye = crashed; on Tizen this already takes the localStorage goodbye
//      mark into account, so "the TV hid the app" does not count as a crash). If it
//      crashed and there is a PROVISIONAL change, it returns each one to its previous
//      value through the `aplicar` hook and marks it REVERTIDA. The decision is made here;
//      the message to the user comes from ajustes.c, which knows the labels.
//
// CRASH LOOP. Without a provisional change the fault cannot be blamed on a setting that
// can be pointed to (it may be the catalog, the network, the TV). Two quick crashes in a
// row before the session completes SEG_ESTAVEL_S (1 min) => the next session runs in the
// SAFE PROFILE: ajustes.c turns off in memory what weighs (glass, 4K, immersive theme,
// trailers, more rows/items) WITHOUT touching the file. If the session in the safe
// profile still crashes quickly, the safe values become the saved ones
// (SEG_PERSISTIR_SEGURO) and the person is warned; what they had stays in the warning.
//
// "STABLE" IS A DURABLE WRITE, not a heartbeat. The lifetime of the previous session
// cannot come from a file that Tizen may not have flushed to IndexedDB
// (dados_gravar_leve), otherwise every crash would look fast. So the journal writes with
// dados_gravar when the session passes 60 s (stable=1, rapid=0) and at each confirmation;
// the light heartbeat only feeds the "t=Ns" in the log.
#ifndef NV_SEGURO_H
#define NV_SEGURO_H

#define SEG_CONFIRMA_S   180   // provisoria -> confirmada
#define SEG_ESTAVEL_S     60   // a session that lasts longer than this does not count as a fast crash
#define SEG_LACO_N         2   // quedas rapidas seguidas que ligam o perfil seguro
#define SEG_MAX_MUD       12
#define SEG_CHAVE         32

enum { SEG_PROVISORIA = 0, SEG_CONFIRMADA = 1, SEG_REVERTIDA = 2 };

typedef struct {
  char  chave[SEG_CHAVE];   // stable id of the setting, no spaces (see RISCOS)
  int   ant, novo;          // values in the setting's own format
  int   estado;             // SEG_*
  int   sessao;             // number of the session in which it changed
  long  quando;             // time(NULL): only for the person and the log
  unsigned desde;           // segundos de sessao em que mudou
} SegMud;

// Restore hook (ajustes.c). Returns 1 if it undid the change, 0 if it could not: the
// setting already had a value other than `novo` (the person already corrected it, or
// an earlier reversal touched it) - in that case the change is only marked as resolved.
typedef int (*SegAplicar)(const char *chave, int novo, int ant);

enum { SEG_NORMAL = 0, SEG_PERFIL_SEGURO, SEG_PERSISTIR_SEGURO };

typedef struct {
  int      modo;                       // SEG_NORMAL / SEG_PERFIL_SEGURO / SEG_PERSISTIR_SEGURO
  int      caiu;                       // the previous session did not say goodbye
  int      nRevertidas;
  SegMud   revertidas[SEG_MAX_MUD];    // what was undone in THIS startup
  unsigned ultimoT;                    // seconds of life of the previous session at the last signal
  int      rapidas;                    // consecutive fast crashes, counting this one
  int      sessao;                     // numero desta sessao
} SegDecisao;

// At startup, AFTER the settings are read and avisos_iniciar has given its verdict.
// `agora` = time(NULL). Never returns NULL.
const SegDecisao *seguro_iniciar(int anteriorCaiu, long agora, SegAplicar aplicar);

// A risky setting changed. If `novo` goes back to the original `ant` of a provisional
// entry for the same key, the entry is removed (the person undid it on their own).
void seguro_mudou(const char *chave, int ant, int novo, long agora, unsigned uptimeS);

// The setting changed WITHOUT becoming riskier (the person lowered 30 to 20, or went back
// to the earlier value). If there is a change on trial for the key: `arriscado` = 0 (the
// new value is already safe) or `novo` equal to the original previous value ends it;
// otherwise it now becomes `novo` (reverting 20 to the original, not 30).
void seguro_ajustou(const char *chave, int novo, int arriscado);

// Call per frame (cheap): about every 30 s of session it writes the light heartbeat; at
// 60 s it marks the session stable; it confirms whatever has passed 3 min.
void seguro_batida(unsigned uptimeS);

// Clean exit: confirms everything, closes the session in the journal.
void seguro_encerrar(void);

// 1 if this session runs in the safe profile (ajustes.c checks on each read).
int  seguro_perfil_ativo(void);

// First-time warnings ("Mais fileiras usam mais memoria..."): a bit mask in the journal,
// per device. Seen = the sheet has already been shown and accepted.
enum { SEG_AVISO_FILEIRAS = 1, SEG_AVISO_ITENS = 2 };
int  seguro_aviso_visto(int bit);
void seguro_aviso_marcar(int bit);

// Leitura (tela de Ajustes, testes).
int  seguro_n_mud(void);
const SegMud *seguro_mud(int i);
int  seguro_n_provisorias(void);

#define SEG_ARQ "seguro.txt"

#endif
