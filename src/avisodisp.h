// DISMISSED NOTICES: the "I don't want to see this any more" of each notice.
//
// Request from the owner (06/10/2026): "too many alerts with no way to dismiss; the series
// reminder only goes away if I open the series". Until now the only way to remove
// a notice was to open its target (the title page, Salvos, the update) or
// open the whole Notices tab, which marked EVERYTHING as read, and read is not dismissed:
// the line stayed in the list and the owner's notice came back on every start. This module
// stores what the person DISMISSED.
//
// THREE STATES, and they do not mix:
//   - read (avisos-vistos.txt, avisos.c): the "new" dot goes away; the line stays;
//   - postponed ("Depois", this session only, RAM only): the card leaves the pill
//     until the app closes; on the next opening it returns, if it has not been read yet;
//   - dismissed (this file): the line leaves the list, the card leaves the pill, and
//     the SAME key does not come back even after a restart.
//
// THE KEY IS THE EVENT, not the type: "agenda:<imdb>:<data do episodio>",
// "update:<versao>", the id of the owner's notice, "crash:<quando>",
// "enquete:<id>". Dismissing T2E5's premiere does not silence T2E6 (other date,
// other key), nor does version 1.8.1 silence 1.8.2. The series reminder stays
// on: dismissing is about the notice, not about the intention (for that there is
// "Remover lembrete", agenda_alternar_lembrete).
//
// PER PROFILE, ON DISK: avisos-dispensados.txt in the data folder, one line
// "<perfil> <chave>" (the format of enquete.txt). Limit of AVD_MAX lines; the oldest
// goes out first: an old event key is never emitted again, so losing the oldest brings nothing back in practice.
//
// SESSION: avisodisp_sessao_* is the set in RAM of what was already said/postponed
// in this session (also per profile). It is the noise limit: a notice that has already passed
// through the island in this session does not pass again, unless it is a new event
// (another key).
//
// Thread-safe (the avisos.c notice channel thread queries it). No SDL, testable on its own
// (tests/avisodisp.c).
#ifndef NV_AVISODISP_H
#define NV_AVISODISP_H

#define AVD_ARQ   "avisos-dispensados.txt"
#define AVD_MAX   200
#define AVD_CHAVE 80

// 1 = the key was dismissed in the active profile.
int  avisodisp_tem(const char *chave);
// Dismisses in the active profile and writes it. Repeating does not duplicate.
void avisodisp_por(const char *chave);
// In this session (RAM): already said/postponed in the active profile.
int  avisodisp_sessao_tem(const char *chave);
void avisodisp_sessao_por(const char *chave);
// For the tests: forgets the RAM (the file is reread on the next query).
void avisodisp_esquecer(void);

#endif
