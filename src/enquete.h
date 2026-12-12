// POLL ON THE CLOCK ISLAND (N3, 2.0): the client side.
//
// Approved mockup: mockups-20/04-enquete-ilha.html. Built only with what the island
// already does: a short notice with the blue key that opens by itself (like the
// "Where does the + save?" question, ilhasalvar.c), the modal that grows from the
// pill, ilha_acao with Undo, and the accent dot on the clock (ilha_ponto_enquete).
//
// FLOW. The service (servidor/recomendacoes/src/enquete.js) delivers ONE active
// poll per account/profile. The invitation appears ONCE per poll and profile
// (enquete.txt records that it was already shown); "Not now" (or Back) leaves an
// accent dot on the clock until the person answers, and the BLUE one on it reopens
// the invitation, now with "Dismiss" (06/10): dismissed, the dot goes out and that
// poll does not come back for the profile (avisodisp.h).
// Voted: the modal now shows the result (text, percentage and track).
// "Stop receiving polls" goes to the account and to Settings (local mirror), with
// Undo through the island.
//
// IT NEVER BLOCKS THE OPENING: everything that talks to the server runs in its own
// thread, the first request waits for the app to settle, and switching profile
// invalidates what is in flight (generation). Without NUVIO_REC_URL in the package,
// nothing happens. MAIN THREAD for the functions below.
#ifndef NV_ENQUETE_H
#define NV_ENQUETE_H
#include <SDL2/SDL.h>

// Uma vez por quadro (ilhasinais_passo).
void enquete_passo(Uint32 agora);
// Botao de um modal de chave "enquete:..." (ilhasinais.c entrega).
void enquete_acao(const char *chave, int botao);
// app.c: the profile changed. Cancels what is in flight and fetches again.
void enquete_perfil_trocado(void);
// Settings > Receive polls changed (ajustes.c): carries the choice to the account.
// `sair` 1 = stop receiving.
void enquete_definir_optout(int sair);
// 1 while there is an open poll waiting for an answer (the dot on the clock).
int  enquete_aberta(void);

#endif
