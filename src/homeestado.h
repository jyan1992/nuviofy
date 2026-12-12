#ifndef NV_HOMEESTADO_H
#define NV_HOMEESTADO_H

#include "catalogo.h"

// Structural state of the Home, separate from the body of items. The file is private to
// the user/profile/language/local configuration and acts as a guard against a partial
// response wiping out the persisted structure.
void homeestado_iniciar(void);

// THE PARTS OF THE CONTEXT, separated by what each one invalidates (see the comment on
// hashAjustes in homeestado.c). `identidade` goes in whole (owner, profile, language) so
// the comparison does not depend on a hash; the rest is hashed.
typedef struct {
  char identidade[448];
  int perfil;
  unsigned addons;       // bases and on/off: WHAT is fetched
  unsigned ajustes;      // limit, CW style, hero source...
  unsigned fileiras;     // escolhas de fileiras.c (oculta/forma/tamanho/ordem)
  unsigned ordemConta;   // catordem da conta
  unsigned colecoes;     // pastas e fontes das colecoes
} HomeContexto;

#define HOMEESTADO_MUDOU_IDENTIDADE   0x01
#define HOMEESTADO_MUDOU_ADDONS       0x02
#define HOMEESTADO_MUDOU_AJUSTES      0x04
#define HOMEESTADO_MUDOU_FILEIRAS     0x08
#define HOMEESTADO_MUDOU_ORDEM_CONTA  0x10
#define HOMEESTADO_MUDOU_COLECOES     0x20
// WHAT fetched changed: data from the assembly in flight is no longer valid.
#define HOMEESTADO_MUDOU_FONTE (HOMEESTADO_MUDOU_IDENTIDADE | HOMEESTADO_MUDOU_ADDONS)
// Only HOW what was fetched is arranged changed: publishes and rebuilds without a network call.
#define HOMEESTADO_MUDOU_ESTRUTURA (HOMEESTADO_MUDOU_AJUSTES | HOMEESTADO_MUDOU_FILEIRAS | \
                                    HOMEESTADO_MUDOU_ORDEM_CONTA | HOMEESTADO_MUDOU_COLECOES)

void homeestado_contexto(HomeContexto *c);
// HOMEESTADO_MUDOU_* bits for what differs between `antes` and `agora`.
int homeestado_mudancas(const HomeContexto *antes, const HomeContexto *agora);
// "colecoes+fileiras", para log. Devolve `buf`.
const char *homeestado_mudancas_texto(int mudancas, char *buf, unsigned tam);

unsigned homeestado_geracao(void);
int homeestado_contexto_valido(void);
int homeestado_tem_fileira(const char *chave);
int homeestado_ordem_fileira(const char *chave);
int homeestado_quantidade_fileiras(void);
void homeestado_salvar(const CatFileira *fils, int n);
/* Generation-scoped variants for asynchronous discovery publishers. */
int homeestado_salvar_se_geracao(const CatFileira *fils, int n, unsigned geracao);
int homeestado_identidade_geracao(unsigned geracao, char *dono, unsigned tamDono,
                                  int *perfil);
void homeestado_esquecer(void);

#endif
