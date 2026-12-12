// Profile screen and Trakt or Simkl statistics.
//
// The module is deliberately "dumb" about the network: it receives a ready data
// snapshot, keeps a copy and draws. This lets the app fetch the
// history on a worker without ever blocking the SDL/GLES frame of the TV.
#ifndef NV_PERFIL_H
#define NV_PERFIL_H

#include <SDL2/SDL.h>
#include "perfildados.h"
#include <stddef.h>

typedef enum {
  PERFIL_ESTADO_CARREGANDO = 0,
  PERFIL_ESTADO_ATUALIZANDO,
  PERFIL_ESTADO_PRONTO,
  PERFIL_ESTADO_STALE,
  PERFIL_ESTADO_ERRO,
  PERFIL_ESTADO_SEM_ATIVIDADE,
  PERFIL_ESTADO_PRIVADO,
  PERFIL_ESTADO_DESCONECTADO,
  PERFIL_ESTADO_INDISPONIVEL
} PerfilEstado;

// Opaque identifier of a selected work. The router resolves the item in the
// current catalog before opening the detail, without inventing metadata.
typedef struct {
  char id[64];
  char titulo[128];
} PerfilItemSelecionado;

int  perfil_iniciar(void);
void perfil_encerrar(void);

void perfil_abrir(void);
// perfil_abrir_lateral / perfil_lateral / perfil_pediu_completo WERE REMOVED.
//
// They were the "Sua atividade" panel: a 776px card on the right, with "Fechar",
// "Atualizar" and "Ver perfil completo", opened by the BLUE key and by the
// "Perfil e Stats" item of the menu. Both paths now go straight to what they
// promised: BLUE opens the Salvos panel (salvospainel.h) and the menu item
// opens this whole screen. With no caller, the side mode was dead code
// drawing a third state that nobody else reached.
void perfil_fechar(void);
int  perfil_aberto(void);
int  perfil_quer_sair(void);       // consome o pedido de voltar

// While loading, the screen keeps the structure with skeletons. A NULL snapshot or one
// without activity produces the empty state, never invented numbers.
void perfil_definir_carregando(int carregando);
void perfil_definir_dados(const PerfilDados *dados);
// Keeps the last snapshot when an update fails. With no snapshot, OK
// asks for a new attempt. The caller does the network and consumes the flag below.
void perfil_definir_erro(const char *mensagem);
void perfil_definir_estado(PerfilEstado estado, const char *mensagem);
PerfilEstado perfil_estado(void);
int  perfil_pediu_atualizar(void);

void perfil_evento(const SDL_Event *e);
void perfil_atualizar(float dt, Uint32 agora);
void perfil_desenhar(Uint32 agora);

// Returns 1 once after OK on a highlight. `saida`, if not NULL, receives a stable copy
// of the item so the app opens details without depending on the internal storage.
int perfil_item_selecionado(PerfilDestaque *saida);

// Returns 1 once after OK in the duel selector ("Voce e Fulano"): `id`
// receives the pessoaId of socialvis so the app can open the friend's profile.
int perfil_pediu_amigo(char *id, size_t tam);
// After perfil_abrir, on the way back from the friend's profile: reopens the duel.
void perfil_voltar_ao_duelo(void);

#endif
