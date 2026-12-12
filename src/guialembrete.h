// THE PROGRAMME REMINDER NOTICE, on any screen (home, detail, player, guide). The list
// lives in lembrete.h; here are its clock, its card and its keys.
//
// CARD: "<Programa> comeca agora no <Canal>" (<Programme> starts now on <Channel>) with
// Assistir and Dispensar, in the top corner, above everything. It goes away by itself
// after GLEM_CARTAO_MS. While it is on screen, LEFT/RIGHT/OK/Voltar belong to it; the
// rest passes through.
// ALREADY WATCHING THE CHANNEL (full screen, strip or guide preview): only a short
// notice, with no buttons and taking no key at all.
//
// CLOCK: glem_passo checks the list at most once per second, without allocating anything.
#ifndef NV_GUIALEMBRETE_H
#define NV_GUIALEMBRETE_H
#include <SDL2/SDL.h>

#define GLEM_CARTAO_MS 15000u
#define GLEM_CURTO_MS   4500u

void glem_passo(float dt, Uint32 agora);
void glem_abrir_sessao(void);  // descarta avisos e pedidos do perfil anterior
int  glem_evento(const SDL_Event *e);   // 1 = consumiu
void glem_desenhar(Uint32 agora);
int  glem_cartao_aberto(void);
// Short one-line notice (marking/cancelling a reminder in the guide uses this).
void glem_aviso_curto(const char *texto);
// "Assistir" no cartao: o app consome e toca o canal (id em `id`).
int  glem_pediu_assistir(char *id, size_t tam, char *nome, size_t tamNome,
                         char *base, size_t tamBase);
// For the capture (tests/guia_shot): builds the card as if the reminder had come due.
void glem_teste_cartao(const char *titulo, const char *canal, int curto);
// Teste do ponteiro (#99): 0 = Assistir, 1 = Dispensar.
int  glem_teste_foco(void);

#endif
