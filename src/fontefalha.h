#ifndef NV_FONTEFALHA_H
#define NV_FONTEFALHA_H

#include "fontefiltro.h"

// Limits count distinct links, including the first one; never repeats of the transport/
// decoder of the same link. The configuration contains no credentials.
#define FONTEFALHA_MAX_LINKS 10
#define FONTEFALHA_MAX_ADDONS 128
#define FONTEFALHA_CHAVE 40
#define FONTEFALHA_DIRETA (-1)

typedef struct {
  char chave[FONTEFALHA_CHAVE];
  int limite;
  int aoVivo;                    // Device/profile override: skip source filters.
} FonteFalhaAddon;
typedef struct {
  int provedores, addons;
  int ordem[4], limites[4];
  int nAddons;
  FonteFalhaAddon addon[FONTEFALHA_MAX_ADDONS];
  FonteFiltroConfig filtro;
} FonteFalhaConfig;

// Call with the data directory at start-up of ajustes. Setters write before publishing
// the change and return 0 if the write fails.
void fontefalha_dir(const char *dir);
// The choice to share belongs to the profile, set in Settings.
// The first private copy starts from fontefalha.txt; existing files are preserved.
// Selecting a file reloads the configuration without rewriting it.
int fontefalha_preparar_privado(const char *arquivo);
int fontefalha_arquivo(const char *arquivo);
void fontefalha_config_ler(void);
void fontefalha_config(FonteFalhaConfig *saida);
int fontefalha_ativa(void);
int fontefalha_provedores(void);
int fontefalha_addons(void);
void fontefalha_filtro(FonteFiltroConfig *saida);
int fontefalha_filtro_definir(const FonteFiltroConfig *filtro);
int fontefalha_filtro_ativo(void);
int fontefalha_definir_provedores(int sim);
int fontefalha_definir_addons(int sim);
int fontefalha_provedor_posicao(int servico);
int fontefalha_provedor_limite(int servico);
int fontefalha_provedor_mover(int servico, int delta);
int fontefalha_provedor_definir_limite(int servico, int limite);
// Identifies the INSTANCE by its full base, without storing its URL/token.
void fontefalha_addon_chave(const char *base, char *dst, unsigned n);
// Syncs the installed add-ons: preserves the existing order/limits, new ones go at the
// end. Does not write or remove preferences of add-ons that are absent.
void fontefalha_addons_registrar(const char *const *chaves, int n);
int fontefalha_addon_posicao(const char *chave);
int fontefalha_addon_limite(const char *chave);
int fontefalha_addon_mover(const char *chave, int delta);
int fontefalha_addon_definir_limite(const char *chave, int limite);
int fontefalha_addon_ao_vivo(const char *chave);
int fontefalha_addon_definir_ao_vivo(const char *chave, int ligado);

typedef struct FonteFalhaSessao FonteFalhaSessao;
typedef struct {
  int indice, nativa, ordemAddon;
  char addon[FONTEFALHA_CHAVE];
  // Hash + file for native; URL + headers for direct URL. The caller keeps the string
  // during the call; tentar() keeps its own copy.
  const char *identidade;
  FonteFiltroDados filtro;
} FonteFalhaCandidata;
typedef struct { int indice, servico, candidata; } FonteFalhaRota;
enum { FONTEFALHA_FIM = 0, FONTEFALHA_PROXIMA = 1, FONTEFALHA_ESPERAR = 2 };

// Immutable snapshot per playback. A session belongs to ONE thread; the worker receives
// a clone and its answer is only accepted by the generation that started it.
FonteFalhaSessao *fontefalha_sessao_nova(const FonteFalhaConfig *cfg,
                                      unsigned servicosDisponiveis, int preferido);
FonteFalhaSessao *fontefalha_sessao_clonar(const FonteFalhaSessao *sessao);
void fontefalha_sessao_liberar(FonteFalhaSessao *sessao);
void fontefalha_sessao_filtro(const FonteFalhaSessao *sessao, FonteFiltroConfig *saida);
int fontefalha_proxima(FonteFalhaSessao *sessao, const FonteFalhaCandidata *c,
                      int n, int listaCompleta, FonteFalhaRota *rota);
// Reserves a distinct candidate before resolving. A real failure consumes the slot; a
// duplicate final URL returns the slot but keeps the pair as tried.
int fontefalha_tentar(FonteFalhaSessao *sessao, const FonteFalhaCandidata *c,
                     int servico);
int fontefalha_url_registrar(FonteFalhaSessao *sessao, const char *url);
// Records the first manual source already resolved; allows continuing without repeating
// its URL and counts that first link in the service that resolved it.
int fontefalha_semear(FonteFalhaSessao *sessao, const FonteFalhaCandidata *c,
                     int servico, const char *url);
void fontefalha_provedor_recusado(FonteFalhaSessao *sessao, int servico);
void fontefalha_marcar_aberta(FonteFalhaSessao *sessao);
int fontefalha_tentativas(const FonteFalhaSessao *sessao);
int fontefalha_teto(const FonteFalhaSessao *sessao);

#endif
