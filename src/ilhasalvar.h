// SAVE IN THE CLOCK ISLAND (owner's request, 03/10/2026).
//
//   1. "put an animation in the clock island when I add something to the list":
//      every save to the list (the "+" on the detail, the "Salvar" of the poster menu, the "Salvar" of the recommendation on the island) ends in ilhasalvar_aviso: the cover
//      flies to the pill and it says "Salvo em <destino>"; removing from the list says
//      "Removido da lista", with no flight (ilha_salvar, ilha.h).
//   2. "the first time you use it, ask on the island where you want to save": the FIRST
//      time anyone puts a title in the list, BEFORE saving, the pill grows
//      into the modal "Onde o + salva?" with the options of Ajustes > "Onde o + salva"
//      (Lista do Nuvio and, only if the account is on, Trakt and Simkl). The answer goes to the SAME Ajustes value, the mark is recorded and the save
//      carries on, already with the animation.
//
// THERE IS NO SECOND QUESTION ("how do you want to save?"): the app has only ONE list and there is no
// category, folder or display mode to choose when saving. The "how" that really exists is the destination, and this is that question.
//
// The mark is salvar-perguntado.txt. Whoever already answered the old explainer
// (salvos-intro.txt) or already has saved titles is not asked again.
#ifndef NV_ILHASALVAR_H
#define NV_ILHASALVAR_H
#include "catalogo.h"
#include <SDL2/SDL.h>

// THE FIRST time: returns 1 = the question is on the island and this save IS
// POSTPONED, whoever called gives up now (records nothing); the answer (or Voltar, which keeps the default) records the title through ilhasalvar_executar. 0 =
// can save now. It only asks when ENTERING the list; removing never asks.
int  ilhasalvar_perguntar(const CatItem *ci, int entrar);

// The notice and the cover's flight come after recording. `entrou` 1 = entered, 0 = left.
void ilhasalvar_aviso(const CatItem *ci, int entrou);

// Botao de um modal de chave "salvar:..." (ilhasinais.c entrega).
void ilhasalvar_acao(const char *chave, int botao);

// Once per frame: detects the Voltar of the question.
void ilhasalvar_passo(Uint32 agora);

// Records as the "+" of the detail does (local list, Trakt/Simkl per Ajustes,
// catalog mark) and animates. It is the path of the postponed save.
void ilhasalvar_executar(const CatItem *ci, int entrar);

// 1 while the question is on screen (tests).
int  ilhasalvar_pergunta_aberta(void);
// Profile switch: abandons the destination choice not yet confirmed.
void ilhasalvar_abrir_sessao(void);
// Label of the destination in effect, already translated ("Lista do Nuvio" ...).
const char *ilhasalvar_destino(void);

#endif
