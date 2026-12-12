// FRIEND REQUEST ON THE ISLAND (06/10, report from the owner: "it is not showing on the clock island"). Real state of ilha.c + ilhasinais.c; the request box (recomenda.c) and the "already said" record on disk (avisodisp.c) are doubled in memory. No window, GL, network or disk.
//
// What is proven:
//   1. a new request goes to the pill and only becomes "said" AFTER it appears;
//   2. under the panel (island covered) the deadline does not run and nothing is "said";
//   3. dropped by the queue full of errors, it comes back on the next poll (before: marked on disk at send time and lost for good);
//   4. said once, it does not come back, not even after a restart;
//   5. answered in the Amigos tab before it appears, it leaves the pill;
//   6. several together: one "N pedidos de amizade" notice, and the N become said.
//
//   bash tests/ilha_pedidos.sh
#include "../src/ilha.c"
#include "../src/ilhasinais.c"
#include <assert.h>

static Uint32 agora = 1000;
Uint32 SDL_GetTicks(void) { return agora; }
const char *i18n(const char *s) { return s; }
const char *rec_genero_rotulo(int g) { (void)g; return "Drama"; }
float gfx_tex_aspect_atual;
float gfx_card_forcar_cover_atual;
int txt_pendentes;
int anim_politica_reduzida;
// Control Center hold fill (central.c), not held here.
float central_segurar_progresso(Uint32 a) { (void)a; return 0.0f; }
void  central_segurar_desenhar(GfxRect r, float ra, float a, Uint32 ag) {
  (void)r; (void)ra; (void)a; (void)ag;
}
// Cited as a pointer in ilhasinais_iniciar (which does not run here).
void rede_saude_nota_desde(int c, const char *u, unsigned ms) { (void)c; (void)u; (void)ms; }
void rede_hosts_nota(const char *u, int c, int h, unsigned ms) { (void)u; (void)c; (void)h; (void)ms; }

static RecPessoa caixa[REC_PEDIDOS_MAX];
static int nCaixa;
int recomenda_n_pedidos(void) { return nCaixa; }
int recomenda_pedido(int i, RecPessoa *s) {
  if (i < 0 || i >= nCaixa) return 0;
  *s = caixa[i]; return 1;
}
int recomenda_aceitar(const char *p) { (void)p; return 1; }
int recomenda_recusar(const char *p) { (void)p; return 1; }
static char ditas[32][80];
static int nDitas;
int avisodisp_tem(const char *c) {
  int i;
  for (i = 0; i < nDitas; i++) if (!strcmp(ditas[i], c)) return 1;
  return 0;
}
void avisodisp_por(const char *c) { if (!avisodisp_tem(c) && nDitas < 32) snprintf(ditas[nDitas++], 80, "%s", c); }

static void chegaPedido(const char *pub, const char *apelido) {
  memset(&caixa[nCaixa], 0, sizeof caixa[0]);
  snprintf(caixa[nCaixa].pub, sizeof caixa[0].pub, "%s", pub);
  snprintf(caixa[nCaixa].apelido, sizeof caixa[0].apelido, "%s", apelido);
  nCaixa++;
}
// One island frame (the start of ilha_desenharCorpo_), `cob` = panel on top.
static Uint32 ultimo;
static void quadro(Uint32 ms, int cob) {
  Uint32 antes = ultimo;
  agora += ms;
  ultimo = agora;
  coberta = cob;
  vezNaTela(agora, antes);
  if (temCur && curAte && !coberta && (Sint32)(agora - curAte) >= 0) { proximo(); vezNaTela(agora, antes); }
  coberta = 0;
}
static void segundos(int s, int cob) { int i; for (i = 0; i < s * 10; i++) quadro(100, cob); }
static void limpaIlha(void) { while (temCur) proximo(); nFila = 0; nMostrados = 0; }

int main(void) {
  // 1. A request arrives: it goes to the pill, but it is not yet "said".
  chegaPedido("pubA", "cine-ana");
  pedidosDeAmizade();
  assert(ilha_tem("pedido:pubA"));
  assert(!avisodisp_tem("pedido:pubA"));
  // The next poll, before it appears, neither duplicates nor marks it.
  pedidosDeAmizade();
  assert(!avisodisp_tem("pedido:pubA"));

  // 2. Painel de Salvos por cima por 20 s: o prazo (6 s) nao corre.
  segundos(20, 1);
  assert(ilha_tem("pedido:pubA"));
  pedidosDeAmizade();
  assert(!avisodisp_tem("pedido:pubA"));
  // O painel fecha: o aviso aparece, e a sondagem seguinte grava "dito".
  quadro(16, 0);
  pedidosDeAmizade();
  assert(avisodisp_tem("pedido:pubA"));
  segundos(7, 0);
  assert(!ilha_tem("pedido:pubA"));
  printf("ok: dito so depois de aparecer, nada vence debaixo do painel\n");

  // 3. Queue full of errors: the request is dropped without appearing, and comes back.
  limpaIlha();
  { int k; char c[16];
    for (k = 0; k < 7; k++) {
      snprintf(c, sizeof c, "erro%d", k);
      ilha_avisar(c, ILHA_ERRO, "x", c, 4000u, 0);
    } }
  chegaPedido("pubB", "rafa");
  pedidosDeAmizade();
  assert(!ilha_tem("pedido:pubB"));          // a fila nao tinha lugar
  assert(!avisodisp_tem("pedido:pubB"));     // and nothing was marked
  limpaIlha();
  pedidosDeAmizade();                        // sondagem seguinte (2 s)
  assert(ilha_tem("pedido:pubB"));
  quadro(16, 0);
  pedidosDeAmizade();
  assert(avisodisp_tem("pedido:pubB"));
  printf("ok: descartado pela fila volta na sondagem seguinte\n");

  // 4. Restarting the app (RAM zeroed, disk stays): nothing comes back.
  limpaIlha();
  nPend = 0;
  pedidosDeAmizade();
  assert(!ilha_tem("pedido:pubA") && !ilha_tem("pedido:pubB") && !temCur);
  printf("ok: dito nao volta depois de reiniciar\n");

  // 5. Answered in the Amigos tab before it appears: it leaves the pill.
  ilha_avisar("erro-x", ILHA_ERRO, "x", "erro na frente", 4000u, 0);
  quadro(16, 0);                              // the error is on the screen
  chegaPedido("pubC", "lu");
  pedidosDeAmizade();
  assert(ilha_tem("pedido:pubC"));
  nCaixa--;                                   // aceito na aba
  pedidosDeAmizade();
  assert(!ilha_tem("pedido:pubC"));
  assert(!avisodisp_tem("pedido:pubC"));
  printf("ok: respondido antes de aparecer sai da pilula\n");

  // 6. Several together: one notice only, and both become said when it appears.
  limpaIlha();
  chegaPedido("pubD", "dani");
  chegaPedido("pubE", "edu");
  pedidosDeAmizade();
  assert(ilha_tem("pedidos") && !ilha_tem("pedido:pubD"));
  assert(!avisodisp_tem("pedido:pubD") && !avisodisp_tem("pedido:pubE"));
  quadro(16, 0);
  pedidosDeAmizade();
  assert(avisodisp_tem("pedido:pubD") && avisodisp_tem("pedido:pubE"));
  printf("ok: varios juntos viram um aviso e todos ficam ditos\n");

  printf("ilha_pedidos: OK\n");
  return 0;
}
