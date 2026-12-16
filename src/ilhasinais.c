// Clock island signals, see ilhasinais.h.
#include "ilhasinais.h"
#include "ilha.h"
#include "ilhasalvar.h"
#include "extplayer.h"
#include "ilhacart.h"
#include "avisodisp.h"
#include "enquete.h"
#include "ilhaacao.h"
#include "addons.h"
#include "avisos.h"
#include "debrid.h"
#include "idioma.h"
#include "perfis.h"
#include "recomenda.h"
#include "redesaude.h"
#include "rede.h"
#include "sync.h"
#include "ajustes.h"
#include "traktauth.h"
#include <stdio.h>
#include <string.h>

#define SONDA_MS 2000u
// "Sincronizando a conta…" only after 3 s running (mockup): the normal cycle takes less than
// that and would make the pill flicker on every open.
#define SYNC_ATIVIDADE_MS 3000u
// Casa (2026-12-15): and never for more than 10 s. A cycle stuck on a slow server kept SYNC_RODANDO, so the pill
// stayed in the corner for good (owner, 14/12); the sync carries on, only the pill goes back to the clock.
#define SYNC_ATIVIDADE_MAX_MS 10000u

static int pediuTrakt;
static int pedOpPend;
static char pedPubPend[16];
static uint64_t pedSessao;
static int pediuAmigos;
static RecContato amizadesBase[REC_CONTATOS_MAX];
static int nAmizadesBase = -1;
static Uint32 amizadesDesde, ultSonda;
static int traktAvisado, debridDitos;
static SyncEstado syncAntes = SYNC_PARADO;
static Uint32 syncRodandoDesde;
static int syncFalhaDita;
static unsigned addonForaVisto;
static void responderPedido(void);

void ilhasinais_iniciar(void) { rede_avisar_saude(rede_saude_nota_desde); rede_avisar_host(rede_hosts_nota); }

int ilhasinais_pediu_trakt(void) { int p = pediuTrakt; pediuTrakt = 0; return p; }

// --- os botoes dos modais --------------------------------------------------------
static void acoes(void) {
  char chave[96];
  int b = ilha_aviso_pediu(chave, sizeof chave);
  if (!b) return;
  if (!strncmp(chave, "av:", 3)) { avisos_ilha_acao(chave, b); return; }
  if (!strcmp(chave, ILHA_ACAO_CHAVE)) { ilhaacao_botao(b); return; }
  if (!strncmp(chave, "salvar:", 7)) { ilhasalvar_acao(chave, b); return; }
#ifdef NV_ANDROID
  if (!strncmp(chave, "extplayer:", 10)) { extplayer_acao(chave, b); return; }
#endif
  if (!strncmp(chave, "enquete:", 8)) { enquete_acao(chave, b); return; }
  if (!strncmp(chave, "pedido:", 7)) {
    // The social thread may be busy (a re-read in flight): the answer is kept and goes out on the
    // next round, instead of being lost silently.
    if (b == 1 || b == 2) {
      pedOpPend = b;
      pedSessao = perfis_sessao_geracao();
      snprintf(pedPubPend, sizeof pedPubPend, "%s", chave + 7);
      responderPedido();
    }
    return;
  }
  if (!strcmp(chave, "pedidos")) { pediuAmigos = 1; return; }
  if (!strncmp(chave, "vendo:", 6)) { ilhacart_vendo_acao(chave); return; }
  if (!strcmp(chave, "trakt") && b == 1) pediuTrakt = 1;
}

// --- social: friend request and new friendship ----------------------------------
// FRIEND REQUEST ON THE ISLAND (06/10, owner's report): the notice is TRANSIENT and is not the
// place to answer. It states the subject once: a new request with the Accept/Decline modal,
// several together in a "3 pedidos de amizade" that leads to the Friends tab, and it disappears
// on its own. Before, it came back on every launch (the list of already seen was session only)
// and, after the 10 s, there was nowhere to accept other than a page inside Find people. Now what
// was already said goes to disk (avisodisp, key "pedido:<pub>") and the requests stay in the
// Friends tab (salvospainel.c) and in the Notices list until answered.
#define PEDIDO_ILHA_MS 6000u
// pedOpPend: 1 accept, 2 decline, not yet delivered (social thread busy).

int ilhasinais_pediu_amigos(void) { int p = pediuAmigos; pediuAmigos = 0; return p; }

static void responderPedido(void) {
  int ok;
  if (!pedOpPend || !perfis_sessao_atual(pedSessao)) return;
  ok = pedOpPend == 1 ? recomenda_aceitar(pedPubPend) : recomenda_recusar(pedPubPend);
  if (!ok) return;               // busy: tries again on the next round
  printf("[amigos] pedido %s pela ilha\n", pedOpPend == 1 ? "aceito" : "recusado");
  if (pedOpPend == 2) ilha_avisar("pedido-resp", ILHA_INFO, "aj_x", i18n("Pedido recusado"), 3000u, 0);
  pedOpPend = 0;
}

// "DITO" IS WHEN IT APPEARED, NOT WHEN IT WAS SENT (06/10, owner's report: "nao ta mostrando na ilha").
// The previous version wrote "pedido:<pub>" to disk at the same instant it called ilha_avisar_ex.
// If the notice did not manage to appear (the queue, full of errors, discarded it, the Saved panel
// was on top and the deadline passed beneath it), the request stayed marked as said forever and
// never went through the island again. Now the announcement stays PENDING (only in RAM) until the
// island says it showed it (ilha_mostrou); if it leaves the queue without having appeared, it is
// announced again on the next poll.
#define PED_PEND_MAX REC_PEDIDOS_MAX
static char pendPub[PED_PEND_MAX][16];
static char pendChave[PED_PEND_MAX][40];
static int nPend;

static int pendIndice(const char *pub) {
  int i;
  for (i = 0; i < nPend; i++) if (!strcmp(pendPub[i], pub)) return i;
  return -1;
}
static void pendTirar(int i) {
  memmove(pendPub[i], pendPub[i + 1], sizeof pendPub[0] * (size_t)(nPend - i - 1));
  memmove(pendChave[i], pendChave[i + 1], sizeof pendChave[0] * (size_t)(nPend - i - 1));
  nPend--;
}
static void pendPor(const char *pub, const char *chave) {
  if (nPend == PED_PEND_MAX) pendTirar(0);
  snprintf(pendPub[nPend], sizeof pendPub[0], "%s", pub);
  snprintf(pendChave[nPend], sizeof pendChave[0], "%s", chave);
  nPend++;
}

// The pending announcements: those that appeared become "dito" on disk; those the queue lost
// become new again; those of a request that is no longer in the inbox (answered in the Friends
// tab, or cancelled by whoever asked) leave the pill.
static void pedidosPendentes(void) {
  int i, j, n = recomenda_n_pedidos();
  char vistas[PED_PEND_MAX][40];
  int nVistas = 0;
  RecPessoa p;
  // ilha_mostrou consome: pergunta UMA vez por chave (o agregado "pedidos"
  // cobre varias pessoas).
  for (i = 0; i < nPend; i++) {
    for (j = 0; j < nVistas; j++) if (!strcmp(vistas[j], pendChave[i])) break;
    if (j < nVistas) continue;
    if (ilha_mostrou(pendChave[i])) snprintf(vistas[nVistas++], sizeof vistas[0], "%s", pendChave[i]);
  }
  for (i = 0; i < nPend; ) {
    char chave[40];
    int naCaixa = 0, mostrou = 0;
    for (j = 0; j < n; j++)
      if (recomenda_pedido(j, &p) && !strcmp(p.pub, pendPub[i])) { naCaixa = 1; break; }
    for (j = 0; j < nVistas; j++) if (!strcmp(vistas[j], pendChave[i])) { mostrou = 1; break; }
    snprintf(chave, sizeof chave, "pedido:%s", pendPub[i]);
    if (mostrou) {
      avisodisp_por(chave);       // shown: does not come back even after a restart
      pendTirar(i);
    } else if (!naCaixa) {
      if (!strcmp(pendChave[i], chave)) ilha_retirar(chave);
      pendTirar(i);
    } else if (!ilha_tem(pendChave[i])) {
      pendTirar(i);               // a fila perdeu: anuncia de novo abaixo
    } else i++;
  }
}

static void pedidosDeAmizade(void) {
  int i, n, novos = 0;
  RecPessoa p, primeiro;
  char chave[40];
  pedidosPendentes();
  n = recomenda_n_pedidos();
  for (i = 0; i < n; i++) {
    if (!recomenda_pedido(i, &p) || !p.pub[0]) continue;
    snprintf(chave, sizeof chave, "pedido:%s", p.pub);
    if (avisodisp_tem(chave) || pendIndice(p.pub) >= 0) continue;
    if (!novos) primeiro = p;
    novos++;
  }
  if (!novos) return;
  if (novos == 1) {
    static IlhaModal m;
    IlhaAvisoEx e;
    char txt[200], f[120];
    int g, k = 0;
    const char *nome = primeiro.apelido[0] ? primeiro.apelido : "?";
    memset(&m, 0, sizeof m);
    memset(&e, 0, sizeof e);
    snprintf(chave, sizeof chave, "pedido:%s", primeiro.pub);
    snprintf(txt, sizeof txt, i18n("%s quer ser seu amigo"), ilha_forte(f, sizeof f, nome));
    snprintf(m.kicker, sizeof m.kicker, "%s", i18n("Pedido de amizade"));
    snprintf(m.titulo, sizeof m.titulo, "%s", primeiro.apelido);
    snprintf(m.texto, sizeof m.texto, "%s", primeiro.bio);
    for (g = 0; g < REC_GENEROS_N && k < 3; g++)
      if (primeiro.generos & (1u << g)) snprintf(m.chips[k++], sizeof m.chips[0], "%s", i18n(rec_genero_rotulo(g)));
    snprintf(m.rosto, sizeof m.rosto, "%s", primeiro.avatar);
    snprintf(m.rostoNome, sizeof m.rostoNome, "%s", nome);
    snprintf(m.rodape, sizeof m.rodape, "%s", i18n("Recusar não avisa a pessoa. O pedido também fica em Amigos."));
    m.nBotoes = 2;
    snprintf(m.botao[0], sizeof m.botao[0], "%s", i18n("Aceitar"));
    snprintf(m.botaoIcone[0], sizeof m.botaoIcone[0], "check");
    snprintf(m.botao[1], sizeof m.botao[1], "%s", i18n("Recusar"));
    snprintf(m.botaoIcone[1], sizeof m.botaoIcone[1], "aj_x");
    e.chave = chave; e.tipo = ILHA_ACENTO; e.texto = txt; e.ms = PEDIDO_ILHA_MS;
    e.rosto = primeiro.avatar; e.rostoNome = nome;
    e.modal = &m;
    ilha_avisar_ex(&e);
    pendPor(primeiro.pub, chave);
  } else {
    // SEVERAL AT ONCE: a single notice, with the face of the newest; OK leads to the Friends tab,
    // where each one has Accept and Decline.
    IlhaAvisoEx e;
    char txt[120];
    memset(&e, 0, sizeof e);
    snprintf(txt, sizeof txt, i18n("%d pedidos de amizade"), novos);
    e.chave = "pedidos"; e.tipo = ILHA_ACENTO; e.texto = txt; e.ms = PEDIDO_ILHA_MS;
    e.rosto = primeiro.avatar; e.rostoNome = primeiro.apelido[0] ? primeiro.apelido : "?";
    e.acao = 1;
    ilha_avisar_ex(&e);
    for (i = 0; i < n; i++) {
      if (!recomenda_pedido(i, &p) || !p.pub[0]) continue;
      snprintf(chave, sizeof chave, "pedido:%s", p.pub);
      if (avisodisp_tem(chave) || pendIndice(p.pub) >= 0) continue;
      pendPor(p.pub, "pedidos");
    }
  }
  printf("[ilha] pedidos de amizade novos: %d\n", novos);
}

// NEW FRIEND: the contact list gained someone between two reads. The FIRST read is the baseline
// (what was already a friend does not become news); a jump of more than 3 at once, with the whole
// list arriving from the server (first opening, profile switch), also only becomes the baseline.
static void amizadesNovas(Uint32 agora) {
  RecContato atual[REC_CONTATOS_MAX];
  int n, i, j, novos = 0;
  if (!amizadesDesde) amizadesDesde = agora ? agora : 1;
  if (agora - amizadesDesde < 20000u) return;   // o cache e a primeira leitura assentam
  n = recomenda_contatos(atual, REC_CONTATOS_MAX);
  if (nAmizadesBase >= 0) {
    for (i = 0; i < n; i++) {
      for (j = 0; j < nAmizadesBase; j++) if (!strcmp(amizadesBase[j].id, atual[i].id)) break;
      if (j == nAmizadesBase) novos++;
    }
    if (novos > 0 && novos <= 3) {
      for (i = 0; i < n; i++) {
        for (j = 0; j < nAmizadesBase; j++) if (!strcmp(amizadesBase[j].id, atual[i].id)) break;
        if (j == nAmizadesBase) {
          char chave[120], txt[200], f[120];
          IlhaAvisoEx e;
          memset(&e, 0, sizeof e);
          snprintf(chave, sizeof chave, "amigo:%s", atual[i].id);
          snprintf(txt, sizeof txt, i18n("Você e %s agora são amigos"),
                   ilha_forte(f, sizeof f, atual[i].nome[0] ? atual[i].nome : "?"));
          e.chave = chave; e.tipo = ILHA_OK; e.texto = txt; e.ms = 6000u;
          e.rosto = atual[i].avatar; e.rostoNome = atual[i].nome[0] ? atual[i].nome : "?";
          ilha_avisar_ex(&e);
        }
      }
    }
  }
  memcpy(amizadesBase, atual, sizeof atual[0] * (size_t)n);
  nAmizadesBase = n;
}

// --- contas e servicos -----------------------------------------------------------
static void trakt(void) {
  TraEstado st = traktauth_estado();
  if (st == TRA_INVALIDO && !traktAvisado) {
    static IlhaModal m;
    IlhaAvisoEx e;
    traktAvisado = 1;
    memset(&m, 0, sizeof m);
    memset(&e, 0, sizeof e);
    snprintf(m.kicker, sizeof m.kicker, "Trakt");
    snprintf(m.titulo, sizeof m.titulo, "%s", i18n("A sessão do Trakt expirou"));
    snprintf(m.texto, sizeof m.texto, "%s",
             i18n("Enquanto isso, o que você assistir não vai para o Trakt. Leva um minuto: um código na TV, o celular confirma."));
    snprintf(m.icone, sizeof m.icone, "aj_link-2-off");
    m.tipo = ILHA_ERRO; m.nBotoes = 2;
    snprintf(m.botao[0], sizeof m.botao[0], "%s", i18n("Reconectar"));
    snprintf(m.botaoIcone[0], sizeof m.botaoIcone[0], "aj_rotate-cw");
    snprintf(m.botao[1], sizeof m.botao[1], "%s", i18n("Depois"));
    e.chave = "trakt"; e.tipo = ILHA_ERRO; e.icone = "aj_link-2-off";
    e.texto = i18n("O Trakt desconectou"); e.ms = 9000u; e.modal = &m;
    ilha_avisar_ex(&e);
  } else if (st == TRA_LIGADO) traktAvisado = 0;
}

static void debridSemPlano(void) {
  int mask = debrid_sem_plano(), novos = mask & ~debridDitos;
  if (!novos) return;
  debridDitos |= mask;
  { const char *nome = debrid_sem_plano_nome(novos), *frase = debrid_sem_plano_frase(novos);
    char txt[240], f[64];
    if (nome) snprintf(txt, sizeof txt, i18n("Seu %s está sem plano. As fontes dele ficam de fora."),
                       ilha_forte(f, sizeof f, nome));
    else snprintf(txt, sizeof txt, "%s", frase ? i18n(frase) : "");
    if (txt[0]) ilha_avisar("debrid-plano", ILHA_ERRO, "aj_triangle-alert", txt, 8000u, 0); }
}

void ilhasinais_debrid_baixando(const char *servico, const char *titulo) {
  char txt[240], f1[64], f2[200];
  if (!titulo || !titulo[0]) return;
  snprintf(txt, sizeof txt, i18n("O %s está baixando %s. Volte em alguns minutos."),
           servico && servico[0] ? servico : "debrid", ilha_forte(f2, sizeof f2, titulo));
  (void)f1;
  ilha_avisar("debrid-baixa", ILHA_INFO, "aj_download", txt, 9000u, 0);
}

// The "Sincronizar addons" BUTTON (#360) on the Add-ons screen: the result arrives here, and not on
// the screen, because the person may leave it before the round ends.
static void addonsAMao(void) {
  char txt[200];
  int add = 0, rem = 0, mud = 0, r = sync_manual_addons_estado(&add, &rem, &mud);
  if (r < 2) return;
  if (r == 3) {
    ilha_avisar("sync-addons", ILHA_ERRO, "aj_rotate-cw", i18n("Não foi possível sincronizar os addons."), 5000u, 0);
    return;
  }
  if (add || rem) snprintf(txt, sizeof txt, i18n("Addons sincronizados: %d adicionados, %d removidos"), add, rem);
  else snprintf(txt, sizeof txt, "%s", i18n(mud ? "Addons atualizados com a conta" : "Addons já estão em dia"));
  ilha_avisar("sync-addons", ILHA_OK, "aj_rotate-cw", txt, 4000u, 0);
}

static void sincronia(Uint32 agora) {
  SyncEstado st = sync_estado();
  if (st == SYNC_RODANDO) {
    if (syncAntes != SYNC_RODANDO) syncRodandoDesde = agora ? agora : 1;
    // Casa (2026-12-14): not in the Nuviofy home: the account syncs by itself every 5 minutes and takes 3-4 s,
    // so this came out of the clock bubble over and over for nothing the person has to do. A failure still speaks.
    // Casa (2026-12-15): nor for the silent 5-minute cycle anywhere (sync_ciclo_silencioso), nor past SYNC_ATIVIDADE_MAX_MS.
    if (!ajustes_home_nuviofy() && !sync_ciclo_silencioso() && syncRodandoDesde &&
        agora - syncRodandoDesde >= SYNC_ATIVIDADE_MS && agora - syncRodandoDesde < SYNC_ATIVIDADE_MAX_MS)
      ilha_atividade(i18n("Sincronizando a conta…"), -1.0f);
  } else if (st == SYNC_FALHOU && syncAntes != SYNC_FALHOU && !syncFalhaDita) {
    // THE ACCOUNT OFFLINE (#215) already has its own notice (app.c) and also WITHOUT INTERNET: the sync
    // failure in those cases is a consequence, not a new subject.
    if (!sync_addons_fora() && !sync_servidor_fora() && !rede_saude_offline()) {
      ilha_avisar("sync", ILHA_ERRO, "aj_rotate-cw",
                  i18n("Não deu para sincronizar a conta. Tento de novo sozinho."), 6000u, 0);
      syncFalhaDita = 1;
    }
  } else if (st == SYNC_PRONTO) syncFalhaDita = 0;
  syncAntes = st;
  addonsAMao();
}

void ilhasinais_perfil_trocado(void) {
  pediuTrakt = pediuAmigos = 0;
  // Accept/decline already queued carry an immutable identity in the recomenda worker. Only the UI
  // request not yet queued leaves from here.
  pedOpPend = 0; pedPubPend[0] = 0; pedSessao = 0;
  memset(pendPub, 0, sizeof pendPub); memset(pendChave, 0, sizeof pendChave); nPend = 0;
  memset(amizadesBase, 0, sizeof amizadesBase); nAmizadesBase = -1;
  amizadesDesde = ultSonda = syncRodandoDesde = 0;
  syncAntes = SYNC_PARADO; syncFalhaDita = traktAvisado = debridDitos = 0;
  addonForaVisto = 0;
  const ContaPerfil *p = perfis_item_ativo();
  char txt[160], f[96];
  IlhaAvisoEx e;
  if (!p || !p->nome[0]) return;
  memset(&e, 0, sizeof e);
  snprintf(txt, sizeof txt, i18n("Agora no perfil %s"), ilha_forte(f, sizeof f, p->nome));
  e.chave = "perfil"; e.tipo = ILHA_INFO; e.texto = txt; e.ms = 3000u;
  e.rosto = p->avatarUrl; e.rostoNome = p->nome;
  ilha_avisar_ex(&e);
}

// --- rede e addons -----------------------------------------------------------------
static void rede(void) {
  static unsigned visto;
  unsigned s = rede_saude_seq();
  if (s == visto) return;
  visto = s;
  // THE SAME KEY in both: "de volta" replaces "sem internet" in its place if it is still in the pill,
  // instead of joining the queue behind it.
  if (rede_saude_offline())
    ilha_avisar("rede", ILHA_ERRO, "aj_wifi-off",
                i18n("Sem internet. Mostrando o que já estava salvo."), 60u * 60u * 1000u, 0);
  else
    ilha_avisar("rede", ILHA_OK, "aj_wifi", i18n("Internet de volta"), 3000u, 0);
}

static void addonFora(void) {
  char nome[64], chave[96], txt[200], f[96];
  unsigned s = addons_fora_do_ar(nome, sizeof nome);
  if (s == addonForaVisto) return;
  addonForaVisto = s;
  // No addon responds without internet: the notice is the network's, not the addon's.
  if (!nome[0] || rede_saude_offline()) return;
  snprintf(chave, sizeof chave, "addon:%s", nome);
  snprintf(txt, sizeof txt, i18n("O addon %s não respondeu"), ilha_forte(f, sizeof f, nome));
  ilha_avisar(chave, ILHA_ERRO, "aj_puzzle", txt, 6000u, 0);
}

void ilhasinais_passo(Uint32 agora) {
  acoes();
  responderPedido();
  ilhasalvar_passo(agora);
#ifdef NV_ANDROID
  extplayer_passo(agora);
#endif
  enquete_passo(agora);
  rede();
  addonFora();
  sincronia(agora);   // a atividade e renovada por quadro
  if (ultSonda && agora - ultSonda < SONDA_MS) return;
  ultSonda = agora ? agora : 1;
  if (recomenda_ativo()) { pedidosDeAmizade(); amizadesNovas(agora); }
  trakt();
  debridSemPlano();
}
