// GUIDE PROGRAMME REMINDERS: "warn me about a programme that has yet to start"
// (owner request, 25/09/2026).
//
// WHAT IT IS: the list of FUTURE programmes that the person marked in the guide. Each one is
// identified by what the XMLTV gives and that survives a republish of the grid:
// channel id + start + title. The on-screen notice (guialembrete.c) reads from here.
//
// PER PROFILE, ON DISK: guia-lembretes-p<N>.txt in the data folder, one line
// per reminder. It is NOT the lembretes-p<N>.txt of the Agenda (series premieres, another
// module, another format): the own name stops one from erasing the other.
//
// VALIDITY: the reminder dies when the programme ends (lembrete_podar). A notice that has
// been given is marked in the file, and the app restarted in the middle of the programme does not
// warn again.
//
// CHANGING GRID: the XMLTV is downgraded every 12 h and a programme can change time. lembrete_achar matches the
// same channel and title within LEMBRETE_TOLERANCIA_S of the stored start, and lembrete_ajustar moves
// the reminder to the new time: whoever calls it is the guide, which sees the grid.
//
// This part is only the LIST: no drawing, no SDL, testable on its own
// (tests/lembrete.c).
#ifndef NV_LEMBRETE_H
#define NV_LEMBRETE_H
#include <time.h>
#include <stddef.h>

#define LEMBRETE_MAX          64
#define LEMBRETE_TOLERANCIA_S (30 * 60)
// Warns one minute before the start: the time for the person to reach the sofa.
#define LEMBRETE_ANTECEDE_S   60

typedef struct {
  char   canal[80];     // channel id in the guide (the same as GCanal.id)
  char   nome[120];     // channel name, for the notice
  char   titulo[120];   // programme title
  char   base[600];     // source addon of the channel ("" for the portal)
  time_t ini, fim;
  int    avisado;
} Lembrete;

// Reads the list of profile `perfil` (empties the previous one). No file = empty list.
void lembrete_carregar(int perfil);
int  lembrete_perfil(void);       // o perfil carregado, -1 = nenhum
int  lembrete_n(void);
const Lembrete *lembrete_item(int i);
// Index of the reminder for this programme, or -1.
int  lembrete_achar(const char *canal, time_t ini, const char *titulo);
// Marca ou desmarca. Devolve 1 = marcado, 0 = desmarcado, -1 = lista cheia.
int  lembrete_alternar(const char *canal, const char *nome, const char *titulo,
                       const char *base, time_t ini, time_t fim);
// A grade mudou o horario do programa: leva o lembrete junto (e grava).
void lembrete_ajustar(int i, time_t ini, time_t fim);
// Removes the ones that have already ended. Returns how many were removed.
int  lembrete_podar(time_t agora);
// The first one that should already warn (ini - LEMBRETE_ANTECEDE_S <= now < end) and
// has not warned yet, or -1.
int  lembrete_vencido(time_t agora);
void lembrete_marcar_avisado(int i);
// Serialisation of the file (exposed for the test).
size_t lembrete_texto(char *dst, size_t tam);
int  lembrete_de_texto(const char *t);
// Logout: apaga as listas de todos os perfis.
void lembrete_esquecer_todos(void);

#endif
