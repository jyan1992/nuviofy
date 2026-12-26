#include "teclach.h"
#include "arteurl.h"
// The clock island: see ilha.h.
//
// COST, because the C9 is the ceiling: per frame there is at most one shadow the size of
// the pill (+ margin), the pill, a corner light the size of it, an icon (or a face and a
// mini cover) and the lines of text. No full-screen, no FBO, no new texture besides the text
// ones, which the text.c cache already keeps per string.
//
// NO ANIMATED MINUTE CHANGE (02/10). The old number went up and the new one came in from
// below in 320 ms; the owner approved every state of the mockup EXCEPT that one: the minute
// changes abruptly. The state (horaAnt/horaT) and the two extra lines per change were removed.
#include "horafmt.h"
#include "ilha.h"
#include "ilha_voo.h"
#include "ajustes.h"
#include "anim.h"
#include "movimento.h"
#include "botoes.h"
#include "ponteiro.h"
#include "tex_cache.h"
#include "gfx.h"
#include "layout.h"
#include "menu.h"
#include "recomenda.h"
#include "salvosintro.h"
#include "text.h"
#include "central.h"
#include "sinopse.h"
#include "plrui.h"
#include "desempenho.h"
#include "trailer.h"
#include "idioma.h"
#include "idiomacod.h"
#define NV_ESCALA_TELA   // the whole file is measured on the virtual screen (escala.h)
#include "escala.h"
#include "telefoneui.h"
#include "rolagemtoque.h"
#include "segurar.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { M_RELOGIO = 0, M_AVISO, M_ATIVIDADE, M_CARTAO, M_SAUDA /* Casa (2026-12-14): see ilha_saudar */ };

typedef struct {
  char chave[80], icone[32], texto[240];
  int tipo, tecla, prior, grupo, vivo, cartao;
  int conta;                    // quantos avisos este representa ("N avisos novos")
  unsigned ms, ordem;           // order: arrival, for the FIFO within the priority
  char rosto[256], rostoNome[64], capa[NV_ARTE_URL_MAX], meta[64];
  int temModal, abrir;
  IlhaModal modal;
  char titulo[120], kicker[48], dica[64];   // o aviso v2 (ilha.h, IlhaAvisoEx)
  char dicaSemTecla[128];   // Casa (2026-12-15): ilha.h, IlhaAvisoEx.dicaSemTecla
  int acao;
} Aviso;

#define FILA 6
static Aviso fila[FILA];
static int nFila;
static Aviso cur;               // the one on screen (valid if temCur)
static int temCur;
static Uint32 curAte;           // 0 = has not appeared yet (the deadline counts from the 1st frame)
static Aviso mostraA;           // the warning DRAWN (may delay the one next in turn)
static unsigned ordemSeq;

static char atvTexto[160], atvTitulo[96], atvDetalhes[640];
static int modalAtividade;
static IlhaAtvCarga atvCarga;   // etapa aponta para atvDetalhes
static int atvTemCarga;
static float atvBarraA;         // animated fill of the panel's bar
static float atvProg = -1.0f;
// Casa (2026-12-14): THE HOME LOADING LIVES IN THE CLOCK BUBBLE (owner: "I don't love that thing popping up at the
// bottom right... something better thought out"; then: "instead of the greeting, a playful loading line"). In
// Nuviofy the profile notice and "Loading rows…" no longer open the bottom-right banner: the clock bubble grows,
// shows the profile's face inside a ring that fills as the add-ons answer, with one playful line, and closes back
// on the hour. One line per greeting, so the bubble has one width from start to end.
#define SAUD_MIN_MS 2800u
#define SAUD_MAX_MS 15000u
#define SAUD_ROSTO  40.0f
static Uint32 saudDesde, saudVisto;
static char saudRosto[304], saudNome[64], saudFrase[96];
static float saudProg = -1.0f, saudProgA;
static int saudViva(Uint32 agora) {
  Uint32 d = agora - saudDesde;
  if (!saudDesde || !saudFrase[0]) return 0;
  // Whoever starts it reads the clock AFTER the frame took its `agora`: a few ms "in the future" is alive.
  if ((Sint32)d < 0) return (Sint32)d > -2000;
  if (d >= SAUD_MAX_MS) return 0;
  return d < SAUD_MIN_MS || (saudVisto && (Sint32)(agora - saudVisto) < 400);
}
static int  atvV2;              // ilha_atividade_ex: o desenho de 72
static char atvIcone[32];       // "" = o ponto que respira
static Uint32 atvVisto;         // SDL_GetTicks da ultima renovacao

static int relogioQuer;
// Bolinha de acento no relogio em repouso: "ha enquete aberta" (enquete.c).
static int pontoEnquete;
static int pontoPediu;
#define PONTO_ENQ 10.0f
static int ancDef, ancDir;
static float ancX, ancY;

// Spring of the shape and of the content.
static float W, vW, H, vH, A;
static float conteudoA;
static float banW, banVw, banH, banVh, banA, banConteudoA;
static int   banMostra = -1;
static char  banMostraChave[80];
static int   mostra = -1;               // what is DRAWN (may delay the target)
static char  mostraChave[80];
// PERFORMANCE METER ON THE ISLAND (desempenho.h): the shape on the clock DRAWN (dsMostra,
// changes together with `mostra`) and the one of this frame's target (dsVez). Next to a card
// only the Minimum fits (dsCartao), and only if the pill does not go past DS_CARTAO_MAX.
static int dsMostra, dsVez, dsCartao;
#define DS_CARTAO_MAX 1180.0f
static Uint32 ultQuadro;

// O relogio: troca seco, sem animacao (ver o topo).
static char hora[12];
static time_t horaSeg;

// Persistent cards (ilha.h) and what the pill shows of them.
static IlhaCartao cartoes[ILHA_N_CARTOES];
static int temCartao[ILHA_N_CARTOES];
static int cartaoVez = -1;              // the one in turn in this frame (-1 = none)
static IlhaCartao mostraC;              // the one DRAWN (may delay the one in turn)
static int mostraQual;
static int coberta;
static GfxRect ultRect;
static int ultRectOk;

// The modal: the pill grows into it (modalT 0 -> 1, the same spring as the shape).
// Two owners: a CARD (modalAviso = 0, modalC/modalQual) or a WARNING with its own modal
// (modalAviso = 1, modalM/modalChave).
static int modalAberto, modalQual, modalFoco, modalAviso;
static IlhaCartao modalC;
static IlhaModal modalM;
static char modalChave[80];
static float modalT, modalV, modalFocoA[ILHA_MODAL_BOTOES];
// THE REQUESTED BODY (ilha_corpo): valid for one frame; the last one is kept for the exit.
static int corpoPed, corpoSemSombra;
static float corpoW, corpoH, corpoT, corpoV;
static float corpoWa, corpoHa, corpoVw, corpoVh;   // o tamanho na mola (o pedido muda)
static IlhaCorpo corpoFn;
static void *corpoU;
static Uint32 modalDesde;
static int pedido, pedidoQual;
static IlhaCartao pedidoC;
static int avPedido;
static char avPedidoChave[80];
static float modalAvisoH = 414.0f;   // altura do modal de aviso (layoutModalAviso)
#ifdef NV_TOUCH_UI
static ToqueRolagem toqueModal;
static float toqueModalY;
static void modalToqueReiniciar(void) {
  toqueModalY = 0; memset(&toqueModal, 0, sizeof toqueModal);
}
static int modalToqueRolar(const PonteiroRolagem *e) {
  return modalAberto ? toquerol_evento(&toqueModal, e) : 0;
}
#endif
static int   modalAvisoMedido;       // 0 = medir no proximo quadro

// MINIMIZE TO THE ISLAND (ilha_minimizar): the video frame shrinks down to the mini cover.
static int voo;                  // 1 = em voo
static float vooT;              // 0 -> 1, sem repique
static Uint32 vooDesde;
static GfxRect vooAlvo;
static int vooAlvoOk;
static char vooArte[NV_ARTE_URL_MAX], vooCapa[NV_ARTE_URL_MAX];
// DISSOLVE (Android, session kept): the paused video stays on the back plane, so the first frame
// of the flight IS IT (the whole screen transparent) and the artwork + home come in on top in
// VOO_DISSOLVE_MS, already shrinking. Without this the flight started with the still at full
// screen: a cut from the movie frame to the title background. (Copying the real frame with
// PixelCopy took 603-724 ms on the TCL, 02/10: too slow for the exit.)
#define VOO_DISSOLVE_MS 150u
static int vooDissolve;
// SALVAR (ilha_salvar): a capa voa ate o icone do aviso "salvar-aviso".
#define SALVAR_CHAVE ILHA_ACAO_CHAVE
static int svooQuer, svoo;           // wanted = requested, waiting for the warning to be on screen
static float svooT, svooIconeA = 1.0f;
static Uint32 svooDesde;
static GfxRect svooDe;
static char svooPoster[NV_ARTE_URL_MAX];
static Uint32 pousouEm;          // o pulso da pilula conta daqui
static Uint32 altBase;           // a alternancia dos cartoes conta daqui

// Casa (2026-12-12): THE MINI PiP (see ilha.h). Only in the Nuviofy layout.
#define PIP_W 304.0f
#define PIP_H 171.0f
#define PIP_VAO 14.0f
#define PIP_RAIO 16.0f
static int pipQuer, pipFoco, pipOk;
static Uint32 pipOkDesde;
static float pipA, pipF, pipQuadroA;
// Casa (2026-12-13): 1 = beside the hero buttons, 0 = under the clock (ilha_pip_lugar).
static float pipM = 1.0f, pipBase = 700.0f;
static int pipHero = 1;
static int pipModo(void) { return ajustes_home_nuviofy(); }
static int pipCabe(void) { return pipModo() && pipQuer && temCartao[ILHA_VIVO]; }

static int priorDoTipo(int tipo) {
  return tipo == ILHA_ERRO ? ILHA_P1 : tipo == ILHA_ACENTO ? ILHA_P2 : ILHA_P3;
}

const char *ilha_forte(char *dst, size_t tam, const char *s) {
  snprintf(dst, tam, ILHA_FORTE "%s" ILHA_FORTE, s ? s : "");
  return dst;
}

// How many warnings are waiting (the "+N"): "N new warnings" counts the ones it gathered.
static int esperando(void) {
  int i, k = 0;
  for (i = 0; i < nFila; i++) k += fila[i].conta > 0 ? fila[i].conta : 1;
  return k;
}

// Enters the queue in PRIORITY ORDER (P1 at the front), arrival order within it. Full: the last
// one leaves (the lowest and newest priority); if the incoming one is even lower than it, the
// incoming one is the one left out.
static void enfileirar(const Aviso *a) {
  int i;
  if (nFila == FILA) {
    if (fila[FILA - 1].prior < a->prior) return;
    nFila--;
  }
  for (i = nFila; i > 0 && (fila[i - 1].prior > a->prior ||
                            (fila[i - 1].prior == a->prior && fila[i - 1].ordem > a->ordem)); i--)
    fila[i] = fila[i - 1];
  fila[i] = *a;
  nFila++;
}

// THE CENTRAL WARNINGS THAT ARE WAITING BECOME ONE. Called on each entry: with two or more of
// the group = 1 in the queue, they leave and "N new warnings" comes in (the same key and the same
// deadline as the central's old toast), which opens the list. A single one waiting keeps showing
// its subject.
#define CHAVE_CENTRAL "avisos"
static void juntarCentral(void) {
  int i, j, k = 0, soma = 0;
  unsigned ordem = 0;
  Aviso m;
  for (i = 0; i < nFila; i++) if (fila[i].grupo) { if (!k++) ordem = fila[i].ordem; soma += fila[i].conta; }
  if (k < 2) return;
  for (i = j = 0; i < nFila; i++) if (!fila[i].grupo) fila[j++] = fila[i];
  nFila = j;
  memset(&m, 0, sizeof m);
  snprintf(m.chave, sizeof m.chave, "%s", CHAVE_CENTRAL);
  snprintf(m.icone, sizeof m.icone, "sino");
  snprintf(m.texto, sizeof m.texto, soma == 1 ? i18n("%d aviso novo") : i18n("%d avisos novos"), soma);
  m.tipo = ILHA_ACENTO; m.prior = ILHA_P2; m.grupo = 1; m.conta = soma;
  m.tecla = 1; m.ms = 20000u; m.ordem = ordem;
  enfileirar(&m);
}

void ilha_avisar_ex(const IlhaAvisoEx *e) {
  static unsigned seq;
  Aviso a;
  int i;
  if (!e || !e->texto || !e->texto[0]) return;
  // Casa (2026-12-14): in Nuviofy the profile is greeted inside the clock bubble (ilha_saudar, from app.c), not by
  // the "Now in profile X" notice at the bottom right.
  if (e->chave && !strcmp(e->chave, "perfil") && ajustes_home_nuviofy() && ajustes_relogio_ligado()) return;
  memset(&a, 0, sizeof a);
  // With no key, its own: two separate warnings never merge.
  if (e->chave && e->chave[0]) snprintf(a.chave, sizeof a.chave, "%s", e->chave);
  else snprintf(a.chave, sizeof a.chave, "#%u", ++seq);
  snprintf(a.icone, sizeof a.icone, "%s", e->icone ? e->icone : "");
  snprintf(a.texto, sizeof a.texto, "%s", e->texto);
  snprintf(a.rosto, sizeof a.rosto, "%s", e->rosto ? e->rosto : "");
  snprintf(a.rostoNome, sizeof a.rostoNome, "%s", e->rostoNome ? e->rostoNome : "");
  snprintf(a.capa, sizeof a.capa, "%s", e->capa ? e->capa : "");
  snprintf(a.meta, sizeof a.meta, "%s", e->meta ? e->meta : "");
  a.tipo = e->tipo; a.ms = e->ms ? e->ms : 4000u;
  a.prior = e->prior ? e->prior : priorDoTipo(e->tipo);
  a.grupo = e->grupo; a.vivo = e->vivo; a.cartao = e->cartao; a.conta = 1;
  a.tecla = e->tecla || e->modal || e->cartao;
  if (e->modal) { a.temModal = 1; a.modal = *e->modal; a.abrir = e->abrir; }
  snprintf(a.titulo, sizeof a.titulo, "%s", e->titulo ? e->titulo : "");
  snprintf(a.kicker, sizeof a.kicker, "%s", e->kicker ? e->kicker : "");
  snprintf(a.dica, sizeof a.dica, "%s", e->dica ? e->dica : "");
  snprintf(a.dicaSemTecla, sizeof a.dicaSemTecla, "%s", e->dicaSemTecla ? e->dicaSemTecla : "");   // Casa (2026-12-15)
  a.acao = e->acao;
  if (a.acao) a.tecla = 1;
  a.ordem = ++ordemSeq;
  // Same key on screen: replaced in place and the deadline is renewed.
  if (temCur && !strcmp(cur.chave, a.chave)) {
    a.ordem = cur.ordem;
    cur = a;
    if (curAte) curAte = SDL_GetTicks() + a.ms;
    return;
  }
  for (i = 0; i < nFila; i++)
    if (!strcmp(fila[i].chave, a.chave)) { a.ordem = fila[i].ordem; fila[i] = a; return; }
  if (!temCur) { cur = a; temCur = 1; curAte = 0; return; }
  // JUMPS THE QUEUE: a P1 with something less urgent on screen comes in right away. The one that
  // was there goes back to the front of the queue (its order is the oldest) and reappears with the
  // full deadline, since cut off halfway it was not read. EXCEPT the central one: that one has
  // already appeared, it stays in the list of warnings, and the mockup shows the error with "+2"
  // (only the ones waiting) and then "2 new warnings".
  if (a.prior == ILHA_P1 && cur.prior > ILHA_P1) {
    if (!cur.grupo) enfileirar(&cur);
    cur = a; curAte = 0;
    juntarCentral();
    return;
  }
  enfileirar(&a);
  juntarCentral();
}

void ilha_avisar(const char *chave, int tipo, const char *icone,
                 const char *texto, unsigned ms, int tecla) {
  IlhaAvisoEx e;
  memset(&e, 0, sizeof e);
  e.chave = chave; e.tipo = tipo; e.icone = icone; e.texto = texto; e.ms = ms; e.tecla = tecla;
  ilha_avisar_ex(&e);
}

static void proximo(void) {
  temCur = 0;
  if (nFila > 0) {
    cur = fila[0];
    memmove(fila, fila + 1, sizeof fila[0] * (size_t)(nFila - 1));
    nFila--;
    temCur = 1; curAte = 0;
  }
}

void ilha_retirar(const char *chave) {
  int i, j;
  if (!chave || !chave[0]) return;
  for (i = j = 0; i < nFila; i++)
    if (strcmp(fila[i].chave, chave)) fila[j++] = fila[i];
  nFila = j;
  if (temCur && !strcmp(cur.chave, chave)) proximo();
}

// THE KEYS THAT HAVE APPEARED (ilha_mostrou). A short ring: whoever asks does so every 2 s
// (ilhasinais.c), long before 16 warnings pass.
#define MOSTRADOS 16
static char mostrados[MOSTRADOS][sizeof(((Aviso *)0)->chave)];
static int nMostrados;
static void marcarMostrado(const char *chave) {
  if (nMostrados == MOSTRADOS) {
    memmove(mostrados[0], mostrados[1], sizeof mostrados[0] * (MOSTRADOS - 1));
    nMostrados--;
  }
  snprintf(mostrados[nMostrados++], sizeof mostrados[0], "%s", chave);
}
int ilha_mostrou(const char *chave) {
  int i, achou = 0;
  if (!chave) return 0;
  for (i = 0; i < nMostrados; ) {
    if (!strcmp(mostrados[i], chave)) {
      memmove(mostrados[i], mostrados[i + 1], sizeof mostrados[0] * (size_t)(nMostrados - i - 1));
      nMostrados--; achou = 1;
    } else i++;
  }
  return achou;
}
// THE WARNING IN TURN ENTERS THE SCREEN: the deadline starts counting and the key becomes "said".
// COVERED (the Saved panel born from the pill, the update card) the deadline does NOT start and, if
// it was already running, it stays stopped: before, it expired underneath the panel and the
// friend request vanished without anyone reading it.
static void vezNaTela(Uint32 agora, Uint32 antes) {
  if (!temCur) return;
  if (coberta) {
    if (curAte && antes && agora > antes) curAte += agora - antes;
    return;
  }
  if (!curAte) { curAte = agora + cur.ms; marcarMostrado(cur.chave); }
}

int ilha_tem(const char *chave) {
  int i;
  if (!chave) return 0;
  if (temCur && !strcmp(cur.chave, chave)) return 1;
  for (i = 0; i < nFila; i++) if (!strcmp(fila[i].chave, chave)) return 1;
  return 0;
}

const char *ilha_aviso_vez(void) { return temCur ? cur.chave : ""; }
int ilha_esperando(void) { return esperando(); }

void ilha_retirar_grupo(void) {
  int i, j;
  for (i = j = 0; i < nFila; i++) if (!fila[i].grupo) fila[j++] = fila[i];
  nFila = j;
  if (temCur && cur.grupo) proximo();
}

int ilha_tecla_central(void) {
  // A new episode opens the modal of the DEBUT; without the card on the pill (clock off), the same
  // key falls to the central, where the item is.
  int cartaoNaPilula = cur.cartao > 0 && cur.cartao <= ILHA_N_CARTOES && temCartao[cur.cartao - 1];
  return temCur && curAte && cur.tecla && !cur.temModal && !cur.acao && !cartaoNaPilula && banA > 0.5f && banMostra == M_AVISO;
}

int ilha_aviso_pediu(char *chave, size_t tam) {
  int o = avPedido;
  if (!o) return 0;
  avPedido = 0;
  if (chave && tam) snprintf(chave, tam, "%s", avPedidoChave);
  return o;
}

void ilha_acao(const char *icone, const char *texto, int tipo, const char *poster,
               const GfxRect *de, const IlhaModal *modal) {
  IlhaAvisoEx e;
  if (!texto || !texto[0]) return;
  memset(&e, 0, sizeof e);
  e.chave = SALVAR_CHAVE; e.icone = icone && icone[0] ? icone : "check"; e.texto = texto;
  e.tipo = tipo;
  e.ms = 6000u;
  e.modal = modal;
  ilha_avisar_ex(&e);
  svoo = 0; svooIconeA = 1.0f;
  svooQuer = 0;
  if (poster && poster[0] && !anim_politica_reduzida && !ajustes_animacoes_reduzidas()) {
    snprintf(svooPoster, sizeof svooPoster, "%s", poster);
    svooDe = de ? *de : (GfxRect){ NV_TELA_W * 0.5f - 75.0f, 520.0f, 150.0f, 225.0f };
    svooQuer = 1;
  }
}

void ilha_atividade_ex(const char *texto, float progresso, const char *icone) {
  ilha_atividade(texto, progresso);
  if (!icone) return;
  atvV2 = 1;
  snprintf(atvIcone, sizeof atvIcone, "%s", icone);
}

// Casa (2026-12-14): see the note at saudDesde.
int ilha_saudando(void) { return saudViva(SDL_GetTicks()); }
void ilha_saudar(const char *rosto, const char *nome, const char *frase) {
  Uint32 agora = SDL_GetTicks();
  snprintf(saudRosto, sizeof saudRosto, "%s", rosto ? rosto : "");
  snprintf(saudNome, sizeof saudNome, "%s", nome ? nome : "");
  // A greeting already on screen keeps its line (the profile switch and the Home load that follows are one event).
  if (!saudViva(agora)) {
    snprintf(saudFrase, sizeof saudFrase, "%s", frase ? frase : "");
    saudDesde = agora ? agora : 1; saudVisto = 0; saudProg = -1.0f; saudProgA = 0.0f;
  }
}
void ilha_saudar_carga(float progresso) {
  saudVisto = SDL_GetTicks();
  if (!saudVisto) saudVisto = 1;
  saudProg = progresso > 1.0f ? 1.0f : progresso;
}

void ilha_atividade(const char *texto, float progresso) {
  snprintf(atvTexto, sizeof atvTexto, "%s", texto ? texto : "");
  atvProg = progresso;
  atvV2 = 0; atvIcone[0] = 0;
  atvVisto = SDL_GetTicks();
  if (!atvVisto) atvVisto = 1;
}

void ilha_atividade_detalhes(const char *titulo, const char *texto) {
  snprintf(atvTitulo, sizeof atvTitulo, "%s", titulo ? titulo : "");
  snprintf(atvDetalhes, sizeof atvDetalhes, "%s", texto ? texto : "");
  atvTemCarga = 0;
}
void ilha_atividade_carga(const IlhaAtvCarga *c) {
  if (!c) { atvTemCarga = 0; return; }
  atvCarga = *c;
  atvCarga.etapa = atvDetalhes;
  atvTemCarga = 1;
}
int ilha_atividade_expansivel(void) { return atvDetalhes[0] && atvVisto && SDL_GetTicks() - atvVisto < 400u; }

void ilha_relogio_visivel(int visivel) {
  // Casa (2026-12-15): the clock pill hides while a trailer really plays (hero, title page
  // background, full screen) so the trailer plays clean, as the owner asked. Single
  // choke point for every caller; notices and banners do not depend on relogioQuer, so they
  // keep coming out of the island, and the island's own show/hide animation is reused.
  relogioQuer = visivel && !trailer_medidor_esconde();
}
void ilha_ponto_enquete(int aberto) { pontoEnquete = aberto ? 1 : 0; if (!pontoEnquete) pontoPediu = 0; }
int  ilha_ponto_pediu(void) { int p = pontoPediu; pontoPediu = 0; return p; }

void ilha_cartao(int qual, const IlhaCartao *c) {
  if (qual < 0 || qual >= ILHA_N_CARTOES) return;
  if (!c) { temCartao[qual] = 0; return; }
  cartoes[qual] = *c;
  temCartao[qual] = 1;
}

void ilha_cartao_invalidar(int qual) {
  if (qual < 0 || qual >= ILHA_N_CARTOES) return;
  temCartao[qual] = 0;
  memset(&cartoes[qual], 0, sizeof cartoes[qual]);
  if (cartaoVez == qual) cartaoVez = -1;
  // The pill keeps a copy during the content change. It also belongs to whoever left and must not
  // dissolve over the other person's screen.
  if (mostraQual == qual) {
    if (mostra == M_CARTAO) { mostra = -1; conteudoA = 0.0f; mostraChave[0] = 0; }
    memset(&mostraC, 0, sizeof mostraC);
  }
  if (modalQual == qual) {
    ilha_modal_fechar(1);
    memset(&modalC, 0, sizeof modalC);
  }
  if (pedido && pedidoQual == qual) {
    pedido = 0;
    memset(&pedidoC, 0, sizeof pedidoC);
  }
  if (qual == ILHA_VIVO) {
    voo = vooDissolve = vooAlvoOk = 0; pousouEm = 0;
    vooArte[0] = vooCapa[0] = 0;
    pipFoco = pipOk = 0; pipA = pipF = pipQuadroA = 0.0f;
  }
}

// WHICH CARD IS IN TURN. With both, they alternate every ILHA_ALTERNA_MS: the interrupted session
// and the debut are both "what do I do now", and neither should hide the other forever. With only
// one: that one.
static int cartaoDaVez(Uint32 agora) {
  int q[ILHA_N_CARTOES], n = 0, i;
  for (i = 0; i < ILHA_N_CARTOES; i++) 
    // Casa (2026-12-12): in Nuviofy the interrupted session is the mini PiP, not the pill.
    if (temCartao[i] && !(i == ILHA_VIVO && pipModo())) q[n++] = i;
  if (!n) return -1;
  return q[((agora - altBase) / ILHA_ALTERNA_MS) % (unsigned)n];
}

int ilha_cartao_na_tela(void) { return (relogioQuer && cartaoVez >= 0) || ilha_pip_na_tela(); }

void ilha_pip_visivel(int cabe) { pipQuer = cabe; if (!pipCabe()) pipFoco = pipOk = 0; }
void ilha_pip_lugar(float base, int hero) { if (hero) pipBase = base; pipHero = hero; }
int  ilha_pip_na_tela(void) { return pipCabe() && !modalAberto && !voo && pipA > 0.5f; }
void ilha_pip_focar(int foco) { pipFoco = foco && ilha_pip_na_tela(); pipOk = 0; }
int  ilha_pip_focado(void) { return pipFoco; }

void ilha_coberta(int c) { coberta = c; }

int ilha_rect(float *x, float *y, float *w, float *h) {
  if (!ultRectOk) return 0;
  *x = ultRect.x; *y = ultRect.y; *w = ultRect.w; *h = ultRect.h;
  return 1;
}

// --- the modal ---------------------------------------------------------------------
// DEBUT: Assistir · Depois · Dispensar. The pair approved on 02/10 was Assistir / Depois, with
// "Depois" collapsing WITHOUT marking and the card staying on the pill, and it stayed until the
// person opened the series (owner, 06/10: "o lembrete de serie so sai se eu entrar na serie",
// the series reminder only goes away if I open the series). Now "Depois" removes the card until
// the app closes, and "Dispensar" removes that episode for good (see ILHA_PEDIU_* in ilha.h).
// FRIEND: Ver tambem · Detalhes · Fechar, the A5 of oportunidades.md.
int ilha_retomar_focado(IlhaCartao *c) {
  if (pipFoco && ilha_pip_na_tela()) { if (c) *c = cartoes[ILHA_VIVO]; return 1; }
  if (!modalAberto || modalAviso || modalAtividade || modalQual != ILHA_VIVO || modalFoco != 0) return 0;
  if (c) *c = modalC;
  return 1;
}
static int nBotoes(void) {
  if (modalAtividade) return 1;
  if (modalAviso) return modalM.nBotoes < 1 ? 1 : modalM.nBotoes > ILHA_MODAL_BOTOES ? ILHA_MODAL_BOTOES : modalM.nBotoes;
  return 3;
}
static const char *rotuloBotao(int i) {
  if (modalAtividade) return i18n("Fechar");
  if (modalAviso) return modalM.botao[i];
  if (modalQual == ILHA_ESTREIA) return i == 0 ? i18n("Assistir") : i == 1 ? i18n("Depois") : i18n("Dispensar");
  if (i == 0) return modalQual == ILHA_AMIGO ? i18n("Ver também") : i18n("Retomar");
  if (i == 1) return i18n("Detalhes");
  return i18n("Dispensar");   // the same word as the card menu's "Retomar agora"
}
static const char *iconeBotao(int i) {
  if (modalAviso) return modalM.botaoIcone[i][0] ? modalM.botaoIcone[i] : NULL;
  if (i == 0) return "play";
  if (modalQual == ILHA_ESTREIA) return i == 1 ? "aj_clock" : "aj_x";
  if (i == 1) return "aj_info";
  return NULL;
}
static int modalTemSalvos(void) { return !modalAtividade && (modalAviso ? modalM.salvos : 1); }

static void abrirCartao(int qual) {
#ifdef NV_TOUCH_UI
  modalToqueReiniciar();
#endif
  modalAtividade = 0;
  modalAberto = 1;
  modalAviso = 0;
  modalQual = qual;
  modalC = cartoes[qual];
  modalFoco = 0;
  modalDesde = SDL_GetTicks();
  memset(modalFocoA, 0, sizeof modalFocoA);
}

int ilha_modal_abrir(void) {
  if (modalAberto) return 0;
#ifdef NV_TOUCH_UI
  modalToqueReiniciar();
#endif
  modalAtividade = ilha_atividade_expansivel();
  if (!modalAtividade && !ilha_cartao_na_tela()) return 0;
  if (!modalAtividade) abrirCartao(relogioQuer && cartaoVez >= 0 ? cartaoVez : ILHA_VIVO);
  else { atvBarraA = 0.0f; modalAberto = 1; modalAviso = 0; modalFoco = 0; modalDesde = SDL_GetTicks(); memset(modalFocoA, 0, sizeof modalFocoA); }
  return 1;
}

// THE WARNING ON SCREEN OPENS ITS MODAL (BLUE/CH+ or the click): the pill grows out of it, and the
// warning leaves the queue: answered, it does not come back when the modal collapses. With `cartao`,
// the modal is the card's (the new episode opens the debut).
static int abrirDoAviso(void) {
  if (modalAberto || !temCur || !curAte) return 0;
  modalAtividade = 0;
  if (cur.cartao > 0 && cur.cartao <= ILHA_N_CARTOES && temCartao[cur.cartao - 1]) {
    abrirCartao(cur.cartao - 1);
    proximo();
    return 1;
  }
  // WARNING WITH AN ACTION (the update: its card is born from the pill itself): whoever posted it
  // decides, through the contract of the modal's buttons (ilha_aviso_pediu).
  if (cur.acao) {
    avPedido = 1;
    snprintf(avPedidoChave, sizeof avPedidoChave, "%s", cur.chave);
    proximo();
    return 1;
  }
  if (!cur.temModal) return 0;
#ifdef NV_TOUCH_UI
  modalToqueReiniciar();
#endif
  modalAberto = 1;
  modalAviso = 1;
  modalAvisoMedido = 0;
  modalM = cur.modal;
  snprintf(modalChave, sizeof modalChave, "%s", cur.chave);
  modalFoco = 0;
  modalDesde = SDL_GetTicks();
  memset(modalFocoA, 0, sizeof modalFocoA);
  proximo();
  return 1;
}

void ilha_modal_fechar(int seco) {
  modalAberto = 0;
  if (seco) { modalT = 0.0f; modalV = 0.0f; }
}

int ilha_modal_aberto(void) { return modalAberto; }
int ilha_modal_visivel(void) { return modalAberto || modalT > 0.01f; }

static void pedir(int o) {
  pedido = o; pedidoC = modalC; pedidoQual = modalQual;
}

int ilha_pediu(IlhaCartao *c, int *qual) {
  int o = pedido;
  if (!o) return 0;
  pedido = 0;
  if (c) *c = pedidoC;
  if (qual) *qual = pedidoQual;
  return o;
}

static void acionar(int i) {
  if (modalAtividade) { ilha_modal_fechar(0); return; }
  if (modalAviso) {
    // Whoever posted the warning decides what the button does (ilha_aviso_pediu).
    avPedido = i + 1;
    snprintf(avPedidoChave, sizeof avPedidoChave, "%s", modalChave);
    ilha_modal_fechar(0);
    return;
  }
  if (i == 0) { pedir(ILHA_PEDIU_TOCAR); ilha_modal_fechar(0); }
  else if (modalQual == ILHA_ESTREIA && i == 1) {
    // "Depois": the card leaves the pill until the next session (ilhacart_adiar).
    pedir(ILHA_PEDIU_DEPOIS);
    temCartao[modalQual] = 0;
    ilha_modal_fechar(0);
  }
  else if (i == 1) { pedir(ILHA_PEDIU_DETALHES); ilha_modal_fechar(0); }
  else {
    // "Fechar" removes the card: the modal collapses into a pill that no longer has it.
    pedir(ILHA_PEDIU_DISPENSAR);
    temCartao[modalQual] = 0;
    ilha_modal_fechar(0);
  }
}

static int teclaAzul(SDL_Keycode k, int sc) {
  return k == SDLK_s || sc == NV_SCANCODE_BLUE || sc == NV_SCANCODE_CH_UP || k == SDLK_PAGEUP;
}

// Short OK plays on the KEYUP; held OK opens Resume / Details / Dismiss (pipPasso).
int ilha_pip_evento(const SDL_Event *e) {
  SDL_Keycode k;
  int ok;
  if (!pipFoco) return 0;
  if (e->type != SDL_KEYDOWN && e->type != SDL_KEYUP) return 0;
  k = e->key.keysym.sym;
  ok = k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
  if (e->type == SDL_KEYUP) {
    if (!ok || !pipOk) return 1;
    pipOk = pipFoco = 0;
    pedido = ILHA_PEDIU_TOCAR; pedidoC = cartoes[ILHA_VIVO]; pedidoQual = ILHA_VIVO;
    return 2;
  }
  if (ok) {
    if (!pipOk) { pipOk = 1; pipOkDesde = e->key.timestamp ? e->key.timestamp : SDL_GetTicks() | 1u; }
    return 1;
  }
  pipOk = 0;
  if (k == SDLK_LEFT) { pipFoco = 0; return 3; }
  pipFoco = 0;
  if (k == SDLK_RIGHT) return 4;
  return 5;   // Up, Down, Back, Menu, colours: they act as from the hero
}

int ilha_evento(const SDL_Event *e) {
  SDL_Keycode k;
  int sc;
  if (!modalAberto) {
    // BLUE/CH+ WITH A WARNING THAT HAS A MODAL ON SCREEN: the pill grows out of it. The central's key
    // (warning without a modal) still goes to avisos_evento.
    if (e->type == SDL_KEYDOWN && !e->key.repeat &&
        teclaAzul(e->key.keysym.sym, e->key.keysym.scancode) &&
        banA > 0.5f && banMostra == M_AVISO && abrirDoAviso())
      return 1;
    // BLUE/CH+ WITH THE DOT ON THE STOPPED CLOCK: reopens the poll. Whoever has it (enquete.c) reads the
    // request through ilha_ponto_pediu and posts the invitation again.
    if (e->type == SDL_KEYDOWN && !e->key.repeat && pontoEnquete && relogioQuer &&
        teclaAzul(e->key.keysym.sym, e->key.keysym.scancode) &&
        A > 0.5f && mostra == M_RELOGIO) {
      pontoPediu = 1;
      return 1;
    }
    return 0;
  }
  if (e->type != SDL_KEYDOWN) return e->type == SDL_KEYUP;
  k = e->key.keysym.sym; sc = e->key.keysym.scancode;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || sc == NV_SCANCODE_BACK) {
    ilha_modal_fechar(0);
    return 1;
  }
  if (e->key.repeat && k != SDLK_LEFT && k != SDLK_RIGHT) return 1;
  if (k == SDLK_LEFT) { if (modalFoco > 0) modalFoco--; return 1; }
  // TO THE RIGHT OF THE LAST BUTTON (or BLUE again) is the Saved panel, which is born from the modal
  // itself. The arrow to the side is the natural gesture: the panel lives on the right side of the
  // screen. Only in the modals that show "Salvos ›".
  if (k == SDLK_RIGHT) {
    if (modalFoco + 1 < nBotoes()) modalFoco++;
    else if (!modalAtividade && modalTemSalvos()) pedir(ILHA_PEDIU_SALVOS);
    return 1;
  }
  // THE SAME 400 ms WINDOW as the shortcut in app.c: the controller sends a held BLUE as separate
  // KEYDOWNs, and the second one would go straight to the panel.
  if (k == SDLK_s || sc == NV_SCANCODE_BLUE) {
    if (modalAtividade) ilha_modal_fechar(0);
    else if (modalTemSalvos() && SDL_GetTicks() - modalDesde >= 400u) pedir(ILHA_PEDIU_SALVOS);
    return 1;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) { acionar(modalFoco); return 1; }
  return 1;
}

// Magic Remote: passar por cima foca, o clique chega como OK (ponteiro.h).
static void pontFoco(int i, int b) { (void)b; modalFoco = i; }
static void pontFora(int a, int b) { (void)a; (void)b; ilha_modal_fechar(0); }
static void pontSalvos(int a, int b) { (void)a; (void)b; if (modalAberto) pedir(ILHA_PEDIU_SALVOS); }
static void pontPilula(int a, int b) { (void)a; (void)b; ilha_modal_abrir(); }
static void pontBanner(int a, int b) {
  (void)a; (void)b;
  if (banMostra == M_AVISO && temCur && curAte) {
    if (abrirDoAviso()) return;
    if (ilha_tecla_central()) {
      pedido = ILHA_PEDIU_SALVOS; pedidoQual = -1; memset(&pedidoC, 0, sizeof pedidoC);
    }
    return;
  }
  if (banMostra == M_ATIVIDADE && ilha_atividade_expansivel()) ilha_modal_abrir();
}

void ilha_ancorar(float x, float y, int daDireita) {
  ancDef = 1; ancX = x; ancY = y; ancDir = daDireita;
}

// The clock is ALWAYS in the top RIGHT corner, on every screen and state (owner, 03/10: it changed
// sides depending on what was happening, and the side option was removed from Ajustes). `guia` is
// kept only for compatibility with the callers.
void ilha_posicionar(int guia) {
  (void)guia;
  ilha_ancorar(NV_TELA_W - NV_ILHA_MARGEM_D / gfx_escala_txt(), NV_ILHA_Y / gfx_escala_txt(), 1);
}

// WITH A SIGN: whoever renews the activity calls SDL_GetTicks AFTER the frame has taken its `agora`
// (app.c takes it at the start of the frame), so atvVisto can be 1-2 ms AHEAD. Without a sign,
// `agora - atvVisto` gave ~4 billion and the activity "died" in the frame in which the millisecond
// rolled over: the pill alternated between the activity and the clock (seen in the capture of
// "Sincronizando a conta...", 02/10).
static int atividadeViva(Uint32 agora) {
  return atvVisto && atvTexto[0] && (Sint32)(agora - atvVisto) < 400;
}

int ilha_ocupada(void) { return temCur || atividadeViva(SDL_GetTicks()); }

// UNDERDAMPED SPRING (zeta 0.68): it overshoots the target a little and comes back, which is the
// "jump" of the Dynamic Island. The springs of anim.h are critical on purpose (no bounce): here the
// bounce IS the effect, and only on the shape, never on the text. Lower w = slower. Pill ~0.45 s to
// settle; modal ~0.7 s (the owner found 15 rad/s too fast: "ta abrindo muito rapido a ilha").
#define ILHA_MOLA_W   MOV_PILULA_W
#define ILHA_MOLA_Z   MOV_PILULA_Z
#define MODAL_MOLA_W  MOV_MODAL_W
#define MODAL_MOLA_Z  MOV_MODAL_Z
// A mola mora em movimento.h (a Central e o painel Social andam nela tambem).
static float molaIlhaWZ(float *v, float x, float alvo, float dt, float w, float z) {
  return mov_mola(v, x, alvo, dt, w, z);
}
static float molaIlha(float *v, float x, float alvo, float dt) {
  return molaIlhaWZ(v, x, alvo, dt, ILHA_MOLA_W, ILHA_MOLA_Z);
}

// THE TYPE COLOR, which paints the icon and the corner light. INFO and ACENTO used to be the same
// (mapa.md, section 10: "a diferenca existe so no nome", the difference only exists in the name).
// Now, as in the approved mockup: INFO is NEUTRAL (white icon, white light, the same as the clock
// one: it is a state, not news), ACENTO takes the highlight color, OK is green and ERRO is red.
// Accent only for a state that asks for attention.
static void corDoTipo(int tipo, float *r, float *g, float *b) {
  if (tipo == ILHA_ERRO) { *r = 1.0f; *g = 0.45f; *b = 0.42f; return; }
  if (tipo == ILHA_OK)   { *r = 0.40f; *g = 0.86f; *b = 0.56f; return; }
  if (tipo == ILHA_INFO) { *r = 0.95f; *g = 0.95f; *b = 0.94f; return; }
  ajustes_acento(r, g, b);
}

static const char *iconeDo(const Aviso *a) {
  if (a->icone[0]) return a->icone;
  if (a->tipo == ILHA_OK) return "check";
  if (a->tipo == ILHA_ERRO) return "aj_triangle-alert";
  return "sino";
}

// The minute changes ABRUPTLY (see the top): without keeping the previous one, without animation.
static void atualizarHora(void) {
  time_t t = time(NULL);
  struct tm lt;
  if (t == horaSeg) return;
  horaSeg = t;
  if (!localtime_r(&t, &lt)) return;
  hora_tela(hora, sizeof hora, &lt);
}

#define PAD_E   22.0f
#define NV_OPERA_ILHA_VAO 16.0f   // Casa (2026-12-18): Opera, gap between a wide island and the top pill (real px)
// Casa (2026-12-18): Opera, room (island units) between the profile circle and the top pill, where a wide island
// opens; 0 = no limit (other layouts, bar not on screen). Measured once per frame, before the widths.
static float operaEspaco;
static void operaEspacoMedir(void) {
  float bx, av;
  operaEspaco = 0.0f;
  // Casa (2026-12-19): owner, Mi Box: the wide island next to the profile circle looked misplaced. The pill is centred
  // again, so the room is now from the right end of the pill to the island's own corner, where the clock lives.
  (void)bx; (void)av;
  if (ajustes_home_opera() && menu_topo_direita(&bx))
    operaEspaco = fmaxf(240.0f, (NV_TELA_W - NV_ILHA_MARGEM_D / gfx_escala_txt()) -
                                (bx + NV_OPERA_ILHA_VAO * gfx_escala_ui_base()) / gfx_escala());
}
#define PAD_D   22.0f   // A27: island pad 22/22
#define ICONE   28.0f
#define VAO     12.0f
#define TECLA   38.0f
#define ROSTO   36.0f
#define MINI_W  30.0f
#define MINI_H  44.0f
#define DUO_SOBRE 8.0f          // a capa entra 8 px por cima do rosto
#define PONTO_VIVO 10.0f

// Width of the pill at rest, so the top menu can reserve it (TOPO_RELOGIO): the hour + the poll dot +
// the PERFORMANCE METER when on. Without it the top bar would cover the island, which grew ~200 px to
// the left. In Menor/Grande the body underneath may be wider than the line (Grande: GR_W).
float ilha_relogio_largura(void) {
  int ds = desempenho_forma();
  float w, bw, bh;
  atualizarHora();
  w = PAD_E + PAD_D + txt_largura_fixa(TXT_PG_RELOGIO, hora) +
      (pontoEnquete ? 12.0f + PONTO_ENQ : 0.0f) + desempenho_linha_w(ds);
  desempenho_corpo_tam(ds, &bw, &bh);
  if (bw > w) w = bw;
  return w * gfx_escala_ui();
}

// Casa (2026-12-18): the clock's width with the poll dot always counted and without the performance
// meter, so Opera's top pill, anchored just left of the clock, never jumps when the dot or the meter
// comes and goes (the clock digits are fixed-width already).
float ilha_relogio_largura_fixa(void) {
  atualizarHora();
  return (PAD_E + PAD_D + txt_largura_fixa(TXT_PG_RELOGIO, hora) + 12.0f + PONTO_ENQ) * gfx_escala_ui();
}

// --- the phrase with emphasis --------------------------------------------------------
// "Ana recomendou Fallout": the name and the title in bold (TXT_ILHA_FORTE, the same body as
// TXT_BODY in Bold), the rest in Medium. One texture per stretch, side by side; the text.c cache
// keeps each one. The NV_ILHA_TEXTO_MAX limit applies to the whole phrase: the stretch that overflows
// is cut with ellipsis and what comes after does not get in.
//
// THE SPACE AT THE JOIN: a stretch's texture does not carry the space at its edge ("Você e " comes
// out of the rasterizer as "Você e"), so the space that separates one stretch from the next is
// measured separately (the width of "a a" minus that of "aa") and added here.
#define FRASE_TRECHOS 8
typedef struct { TxtLinha l[FRASE_TRECHOS]; float x[FRASE_TRECHOS]; int n; float w, h; } Frase;
static float larguraEspaco(void) {
  static float e = -1.0f;
  if (e < 0.0f) {
    e = (float)(txt_largura(TXT_BODY, "a a") - txt_largura(TXT_BODY, "aa"));
    if (e <= 0.0f) e = 7.0f;
  }
  return e;
}
static void fraseMontar(Frase *f, const char *s, float maxW) {
  const char *p = s;
  int forte = 0;
  float vao = 0.0f;
  f->n = 0; f->w = 0.0f; f->h = 0.0f;
  while (p && *p && f->n < FRASE_TRECHOS) {
    const char *q = strchr(p, ILHA_FORTE[0]);
    size_t len = q ? (size_t)(q - p) : strlen(p);
    const char *ini = p;
    if (len && *ini == ' ') { vao = larguraEspaco(); while (len && *ini == ' ') { ini++; len--; } }
    if (len) {
      char seg[240];
      TxtEstilo es = forte ? TXT_ILHA_FORTE : TXT_BODY;
      int fimEsp = 0;
      float resta;
      TxtLinha l;
      while (len && ini[len - 1] == ' ') { len--; fimEsp = 1; }
      if (len >= sizeof seg) len = sizeof seg - 1;
      memcpy(seg, ini, len); seg[len] = 0;
      if (f->n == 0) vao = 0.0f;
      resta = maxW - f->w - vao;
      if (resta < 8.0f) break;
      l = txt_linha(es, seg, 240, 242, 246, 255);
      if ((float)l.w > resta) l = txt_linha_corta(es, seg, 240, 242, 246, 255, resta);
      f->x[f->n] = f->w + vao;
      f->l[f->n++] = l;
      f->w += vao + (float)l.w;
      if ((float)l.h > f->h) f->h = (float)l.h;
      vao = fimEsp ? larguraEspaco() : 0.0f;
      if (f->w >= maxW - 1.0f) break;
    }
    if (!q) break;
    forte = !forte;
    p = q + 1;
  }
}
static void fraseDesenhar(const Frase *f, float x, float yc, float a) {
  int i;
  for (i = 0; i < f->n; i++)
    txt_desenhar_alpha(f->l[i], x + f->x[i], yc - (float)f->l[i].h * 0.5f, a);
}

// THE 36 FACE (or the one in the modal): the photo, or the initial on a disc with the person's color
// - rec_avatar, the SAME drawing as the Social tab, so the same person has the same color on both
// surfaces.
static void rostoEm(GfxRect r, const char *url, const char *nome, float a) {
  // The letter follows the disc: 15 Bold for 28-36, 28 for 64, 48 Bold for 150 (the mockup: 13-16/700,
  // 26/700, 60/700).
  int es = r.w >= 100.0f ? TXT_TITULO3 : r.w >= 48.0f ? TXT_CALLOUT : TXT_MINI;
  rec_avatar_estilo(r, url, nome && nome[0] ? nome : "?", nome, a, es);
}
static void capaEm(GfxRect r, const char *url, float a) {
  // "-" = cover slot with no url (the friend card's duo): only the skeleton.
  GLuint tex = url && url[0] && strcmp(url, "-") ? tex_obter_larg(url, r.w) : 0;
  if (tex) {
    gfx_tex_aspect_atual = tex_aspecto(url);
    gfx_rect(r, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 6.0f / r.h, 0, 0, 0, a);
    gfx_tex_aspect_atual = 0.0f;
  } else gfx_cor(r, 6.0f / r.h, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
}
static int temRosto(const Aviso *v) { return v->rosto[0] || v->rostoNome[0]; }
static float larguraLead(const Aviso *v) {
  if (temRosto(v) && v->capa[0]) return ROSTO + MINI_W - DUO_SOBRE;
  if (temRosto(v)) return ROSTO;
  if (v->capa[0]) return MINI_W;
  return ICONE;
}
// O "duo" (rosto + capa) e o rosto sozinho; a capa sozinha; ou o icone.
static void desenharLead(const Aviso *v, float x, float yc, float a) {
  float cr, cg, cb;
  if (temRosto(v)) {
    GfxRect ro = { x, yc - ROSTO * 0.5f, ROSTO, ROSTO };
    if (v->capa[0]) {
      // The dark ring around the face separates the two where the covers touch.
      gfx_rect((GfxRect){ ro.x - 3.0f, ro.y - 3.0f, ROSTO + 6.0f, ROSTO + 6.0f }, 0, GFX_DISCO,
               0, 0, 0, 0, 0.055f, 0.058f, 0.068f, 0.9f * a);
    }
    rostoEm(ro, v->rosto, v->rostoNome, a);
    if (v->capa[0]) capaEm((GfxRect){ x + ROSTO - DUO_SOBRE, yc - MINI_H * 0.5f, MINI_W, MINI_H }, v->capa, a);
    return;
  }
  if (v->capa[0]) { capaEm((GfxRect){ x, yc - MINI_H * 0.5f, MINI_W, MINI_H }, v->capa, a); return; }
  corDoTipo(v->tipo, &cr, &cg, &cb);
  // The cover that flies (ilha_salvar) LANDS HERE: the icon is born underneath it.
  if (!strcmp(v->chave, SALVAR_CHAVE)) a *= svooIconeA;
  gfx_icone((GfxRect){ x, yc - ICONE * 0.5f, ICONE, ICONE }, iconeDo(v), cr, cg, cb,
            v->tipo == ILHA_INFO ? a * 0.86f : a);
}

// --- warning v2 (two lines / with a mark) and activity v2 ------------------------
// Mockup ajustes-v2 (03/10), frames v2-upd-aviso, v2-upd-em-dia, v2-upd-ilha and
// v2-upd-procurando. The indents are the mockup's, not PAD_E/PAD_D: the width returned already
// subtracts the difference, so that alvoW = PAD_E + PAD_D + width gives the right pill and the
// drawing centers the whole block (indents included).
#define V2_AV_H   84.0f
#define V2_ATV_H  72.0f
#define V2_BARRA 180.0f
static int avisoV2(const Aviso *v) { return v->titulo[0] || v->kicker[0]; }
static float v2PadE(const Aviso *v) { return v->titulo[0] ? 16.0f : 22.0f; }
#define V2_PAD_D 30.0f
// Green and red of mockup v2 (#4cc38a, #e5534b) for the disc and the mark.
static void corV2(int tipo, float *r, float *g, float *b) {
  if (tipo == ILHA_OK)   { *r = 0.298f; *g = 0.765f; *b = 0.541f; return; }
  if (tipo == ILHA_ERRO) { *r = 0.898f; *g = 0.325f; *b = 0.294f; return; }
  corDoTipo(tipo, r, g, b);
}
static float kickerV2(const char *s, float x, float y, float cr, float cg, float cb, float a) {
  char up[96];
  idioma_maiusc(up, sizeof up, s);
  return txt_tracking(TXT_AJ_CAPS13, up, (int)(cr * 255.0f), (int)(cg * 255.0f), (int)(cb * 255.0f),
                      x < 0.0f ? -10000.0f : x, y, x < 0.0f ? 0.0f : a, 2.0f);
}
// Casa (2026-12-15): a notice that leans on CH+/BLUE, on a remote without them, with a way that works instead.
static int semTeclaDica(const Aviso *v) { return v->tecla && !teclach_existe() && v->dicaSemTecla[0]; }
typedef struct { TxtLinha t1, t2, dica; float kw; } LinhasV2;
static float larguraAvisoV2(const Aviso *v, LinhasV2 *L) {
  float disco = v->titulo[0] ? 56.0f : 40.0f, vao = v->titulo[0] ? 18.0f : 16.0f, col, w;
  memset(L, 0, sizeof *L);
  if (v->titulo[0]) {
    L->t1 = txt_linha_corta(TXT_G28B, v->titulo, 243, 242, 239, 255, NV_ILHA_TEXTO_MAX);
    L->t2 = txt_linha_corta(TXT_AJ_TEXTO, v->texto, 243, 242, 239, 255, NV_ILHA_TEXTO_MAX);
    col = (float)(L->t1.w > L->t2.w ? L->t1.w : L->t2.w);
  } else {
    float cr, cg, cb;
    corV2(v->tipo, &cr, &cg, &cb);
    L->kw = kickerV2(v->kicker, -1.0f, 0.0f, cr, cg, cb, 0.0f);
    L->t2 = txt_linha_corta(TXT_G28B, v->texto, 243, 242, 239, 255, NV_ILHA_TEXTO_MAX);
    col = (float)L->t2.w > L->kw ? (float)L->t2.w : L->kw;
  }
  w = disco + vao + col;
  if (v->tecla && teclach_existe()) {
    L->dica = txt_linha(TXT_AJ_TEXTO, v->dica[0] ? v->dica : i18n("abre"), 243, 242, 239, 255);
    w += 22.0f + TECLA + 10.0f + (float)L->dica.w;
  } else if (semTeclaDica(v)) {   // Casa (2026-12-15): no CH+ on this remote: the way that works, no key drawn
    L->dica = txt_linha_corta(TXT_AJ_TEXTO, v->dicaSemTecla, 243, 242, 239, 255, NV_ILHA_TEXTO_MAX);
    w += 22.0f + (float)L->dica.w;
  }
  return w + (v2PadE(v) - PAD_E) + (V2_PAD_D - PAD_D);
}
static void desenharAvisoV2(const Aviso *v, GfxRect r, float a) {
  LinhasV2 L;
  float pe = v2PadE(v), tot = larguraAvisoV2(v, &L) + PAD_E + PAD_D;
  float x = r.x + (r.w - tot) * 0.5f + pe, yc = r.y + r.h * 0.5f, cr, cg, cb;
  float disco = v->titulo[0] ? 56.0f : 40.0f, ic = v->titulo[0] ? 26.0f : 22.0f;
  corV2(v->tipo, &cr, &cg, &cb);
  gfx_cor((GfxRect){ x, yc - disco * 0.5f, disco, disco }, 0.5f, cr, cg, cb,
          (v->tipo == ILHA_OK || v->tipo == ILHA_ERRO ? 0.18f : 0.22f) * a);
  gfx_icone((GfxRect){ x + (disco - ic) * 0.5f, yc - ic * 0.5f, ic, ic }, iconeDo(v), cr, cg, cb, a);
  x += disco + (v->titulo[0] ? 18.0f : 16.0f);
  if (v->titulo[0]) {
    txt_desenhar_alpha(L.t1, x, yc - 13.0f - (float)L.t1.h * 0.5f, a);
    txt_desenhar_alpha(L.t2, x, yc + 17.0f - (float)L.t2.h * 0.5f, a * 0.62f);
    x += (float)(L.t1.w > L.t2.w ? L.t1.w : L.t2.w);
  } else {
    TxtLinha k = txt_linha(TXT_AJ_CAPS13, "M", 255, 255, 255, 255);
    kickerV2(v->kicker, x, yc - 16.0f - (float)k.h * 0.5f, cr, cg, cb, a);
    txt_desenhar_alpha(L.t2, x, yc + 8.5f - (float)L.t2.h * 0.5f, a);
    x += (float)L.t2.w > L.kw ? (float)L.t2.w : L.kw;
  }
  if (v->tecla && teclach_existe()) {
    x += 22.0f;
    sintro_tecla_atalho(x, yc - TECLA * 0.5f, TECLA, a);
    txt_desenhar_alpha(L.dica, x + TECLA + 10.0f, yc - (float)L.dica.h * 0.5f, a * 0.60f);
  } else if (semTeclaDica(v)) {   // Casa (2026-12-15)
    txt_desenhar_alpha(L.dica, x + 22.0f, yc - (float)L.dica.h * 0.5f, a * 0.60f);
  }
}

typedef struct { Frase f; TxtLinha meta, mais, abre; int nMais; } LinhasAviso;
// Width of the warning (without the indent) and its lines. `nMais` = how many are waiting.
static float larguraAviso(const Aviso *v, int nMais, LinhasAviso *L) {
  float w = larguraLead(v) + VAO;
  if (avisoV2(v)) { LinhasV2 L2; memset(L, 0, sizeof *L); return larguraAvisoV2(v, &L2); }
  memset(&L->meta, 0, sizeof L->meta); memset(&L->mais, 0, sizeof L->mais);
  memset(&L->abre, 0, sizeof L->abre);
  fraseMontar(&L->f, v->texto, NV_ILHA_TEXTO_MAX);
  w += L->f.w;
  if (v->meta[0]) {
    L->meta = txt_linha(TXT_CAPTION2, v->meta, 176, 180, 190, 255);
    w += VAO + (float)L->meta.w;
  }
  if (v->vivo) w += VAO + PONTO_VIVO;
  // "+N": ONLY WITH TWO OR MORE waiting (mockup: "com mais de um esperando, aparece +N", with more
  // than one waiting, +N appears). A single one waiting comes in right after and needs no announcement.
  L->nMais = nMais >= 2 ? nMais : 0;
  if (L->nMais) {
    char b[12];
    snprintf(b, sizeof b, "+%d", L->nMais);
    L->mais = txt_linha(TXT_MINI, b, 206, 206, 203, 255);
    w += 16.0f + ((float)L->mais.w + 16.0f < 30.0f ? 30.0f : (float)L->mais.w + 16.0f);
  }
  if (v->tecla && teclach_existe()) {
    L->abre = txt_linha(TXT_CAPTION2, i18n("abre"), 176, 180, 190, 255);
    w += 18.0f + TECLA + 8.0f + (float)L->abre.w;
  } else if (semTeclaDica(v)) {   // Casa (2026-12-15): as in larguraAvisoV2
    L->abre = txt_linha_corta(TXT_CAPTION2, v->dicaSemTecla, 176, 180, 190, 255, NV_ILHA_TEXTO_MAX);
    w += 18.0f + (float)L->abre.w;
  }
  return w;
}

static void desenharAviso(const Aviso *v, GfxRect r, float a) {
  LinhasAviso L;
  float cw;
  if (avisoV2(v)) { desenharAvisoV2(v, r, a); return; }
  cw = larguraAviso(v, esperando(), &L);
  float x = r.x + (r.w - cw) * 0.5f, yc = r.y + r.h * 0.5f;
  desenharLead(v, x, yc, a);
  x += larguraLead(v) + VAO;
  fraseDesenhar(&L.f, x, yc, a);
  x += L.f.w;
  if (v->meta[0]) {
    x += VAO;
    txt_desenhar_alpha(L.meta, x, yc - (float)L.meta.h * 0.5f, a);
    x += (float)L.meta.w;
  }
  if (v->vivo) {
    x += VAO;
    gfx_cor((GfxRect){ x, yc - PONTO_VIVO * 0.5f, PONTO_VIVO, PONTO_VIVO }, 0.5f, 1.0f, 0.353f, 0.322f, a);
    x += PONTO_VIVO;
  }
  if (L.nMais) {
    float cwM = (float)L.mais.w + 16.0f < 30.0f ? 30.0f : (float)L.mais.w + 16.0f;
    x += 16.0f;
    gfx_cor((GfxRect){ x, yc - 13.0f, cwM, 26.0f }, 0.5f, 1.0f, 1.0f, 1.0f, 0.12f * a);
    txt_desenhar_alpha(L.mais, x + (cwM - (float)L.mais.w) * 0.5f, yc - (float)L.mais.h * 0.5f, a);
    x += cwM;
  }
  if (v->tecla && teclach_existe()) {
    x += 18.0f;
    sintro_tecla_atalho(x, yc - TECLA * 0.5f, TECLA, a);
    txt_desenhar_alpha(L.abre, x + TECLA + 8.0f, yc - (float)L.abre.h * 0.5f, a);
  } else if (semTeclaDica(v)) {   // Casa (2026-12-15)
    txt_desenhar_alpha(L.abre, x + 18.0f, yc - (float)L.abre.h * 0.5f, a);
  }
}

// Width of the clock and the activity (without the indent), and their lines.
static float larguraConteudo(int m, TxtLinha *t1, TxtLinha *t2) {
  float w;
  t1->w = t1->h = 0; t2->w = t2->h = 0;
  if (m == M_RELOGIO) {
    *t1 = txt_linha(TXT_PG_RELOGIO, hora, 244, 245, 248, 255);
    return txt_largura_fixa(TXT_PG_RELOGIO, hora) + (pontoEnquete ? 12.0f + PONTO_ENQ : 0.0f);
  }
  if (m == M_SAUDA) {   // Casa (2026-12-14)
    // Casa (2026-12-18): in Opera, cut to the room left of the top pill (operaEspaco).
    *t1 = txt_linha_corta(TXT_BODY, saudFrase, 236, 238, 244, 255, operaEspaco > 0.0f
            ? fmaxf(80.0f, fminf(NV_ILHA_TEXTO_MAX, operaEspaco - PAD_E - PAD_D - SAUD_ROSTO - 14.0f)) : NV_ILHA_TEXTO_MAX);
    return SAUD_ROSTO + 14.0f + (float)t1->w;
  }
  if (atvV2) {
    // v2: indent of 30 on both sides (the difference from PAD_E/PAD_D goes in here).
    float extra = (30.0f - PAD_E) + (30.0f - PAD_D);
    if (!atvIcone[0]) {
      *t1 = txt_linha_corta(TXT_G28B, atvTexto, 243, 242, 239, 255, NV_ILHA_TEXTO_MAX);
      return 12.0f + 16.0f + (float)t1->w + extra;
    }
    *t1 = txt_linha_corta(TXT_G26B, atvTexto, 243, 242, 239, 255, NV_ILHA_TEXTO_MAX);
    w = 24.0f + 18.0f + (float)t1->w;
    if (atvProg >= 0.0f) {
      char n[8];
      snprintf(n, sizeof n, "%d%%", (int)(atvProg * 100.0f + 0.5f));
      *t2 = txt_linha(TXT_ILHA_CORPO, n, 243, 242, 239, 255);
      w += 18.0f + V2_BARRA + 18.0f + txt_largura_fixa(TXT_ILHA_CORPO, "100%");
    }
    return w + extra;
  }
  *t1 = txt_linha_corta(TXT_BODY, atvTexto, 236, 238, 244, 255, NV_ILHA_TEXTO_MAX);
  w = 12.0f + VAO + (float)t1->w;
  if (atvProg >= 0.0f) {
    char n[8];
    snprintf(n, sizeof n, "%d%%", (int)(atvProg * 100.0f + 0.5f));
    *t2 = txt_linha(TXT_CAPTION2, n, 176, 180, 190, 255);
    w += 14.0f + txt_largura_fixa(TXT_CAPTION2, "100%");
  }
  return w;
}

// Casa (2026-12-14): the Nuviofy clock at rest sits in a small glass bubble (the owner: "a discreet
// bubble, iPhone glass style"). It is the island's own pill drawn a little smaller, so a notice still
// grows out of the same shape: the inset follows a spring and nothing jumps.
#define BOLHA_REC_Y 8.0f
#define BOLHA_REC_X 6.0f
static float bolhaRecuo(int quer, float dt) {
  static float v;
  v = anim_mola(v, quer ? 1.0f : 0.0f, dt, 9.0f);
  if (v < 0.004f) v = 0.0f;
  return v;
}

static void desenharConteudo(int m, GfxRect r, float a, Uint32 agora) {
  TxtLinha t1, t2;
  float cw, x, yc = r.y + r.h * 0.5f;
  if (a < 0.01f) return;
  if (m == M_AVISO) { desenharAviso(&mostraA, r, a); return; }
  cw = larguraConteudo(m, &t1, &t2);
  // Centered on the pill: during the spring the content is not stuck to one side.
  x = r.x + (r.w - cw) * 0.5f;
  if (m == M_RELOGIO) {
    // With the meter: the hour and its stretch share the same line; in Menor/Grande the line moves up to
    // the top of the grown island and the body goes underneath.
    float dw = desempenho_linha_w(dsMostra), bw, bh;
    desempenho_corpo_tam(dsMostra, &bw, &bh);
    if (bh > 0.0f) yc = r.y + NV_ILHA_H * 0.5f;
    x = dsMostra == DS_GRANDE ? r.x + 28.0f : r.x + (r.w - cw - dw) * 0.5f;
    float hw = txt_largura_fixa(TXT_PG_RELOGIO, hora);   // the hour is centred in a slot that never changes
    txt_desenhar_alpha(t1, x + floorf((hw - (float)t1.w) * 0.5f), yc - (float)t1.h * 0.5f, a);
    if (pontoEnquete) {
      float cr, cg, cb;
      ajustes_acento(&cr, &cg, &cb);
      gfx_cor((GfxRect){ x + hw + 12.0f, yc - PONTO_ENQ * 0.5f, PONTO_ENQ, PONTO_ENQ }, 0.5f, cr, cg, cb, a);
    }
    desempenho_linha(dsMostra, x + hw + (pontoEnquete ? 12.0f + PONTO_ENQ : 0.0f), yc, a);
    if (bh > 0.0f) desempenho_corpo(dsMostra, (GfxRect){ r.x, r.y + NV_ILHA_H, r.w, r.h - NV_ILHA_H }, a);
    return;
  }
  if (m == M_SAUDA) {
    // Casa (2026-12-14): the face inside its ring, then the line. The ring is 4 px outside the face: a faint full
    // track and the accent arc over it. With a known share (add-ons answered) the arc fills; without one it turns.
    GfxRect ro = { x, yc - SAUD_ROSTO * 0.5f, SAUD_ROSTO, SAUD_ROSTO };
    GfxRect an = { ro.x - 5.0f, ro.y - 5.0f, ro.w + 10.0f, ro.h + 10.0f };
    float cr, cg, cb;
    int parado = ajustes_animacoes_reduzidas() || anim_politica_reduzida;
    int acabou = saudVisto && (Sint32)(agora - saudVisto) >= 400;   // the load was seen and is over
    ajustes_acento(&cr, &cg, &cb);
    rostoEm(ro, saudRosto, saudNome, a);
    gfx_arco(an, 2.5f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.16f * a);
    if (saudProg >= 0.0f || acabou || parado) {
      float alvoP = acabou || parado ? 1.0f : saudProg;
      saudProgA += (alvoP - saudProgA) * 0.12f;
      if (parado) saudProgA = alvoP;
      gfx_arco(an, 2.5f, 0.0f, saudProgA < 0.02f ? 0.02f : saudProgA, cr, cg, cb, a);
    } else
      gfx_arco(an, 2.5f, (float)(agora % 1100u) / 1100.0f, 0.28f, cr, cg, cb, a);
    txt_desenhar_alpha(t1, x + SAUD_ROSTO + 14.0f, yc - (float)t1.h * 0.5f, a);
    return;
  }
  if (atvV2) {
    float cr, cg, cb;
    x += ((30.0f - PAD_E) + (30.0f - PAD_D)) * 0.5f;   // o bloco medido inclui os recuos v2
    ajustes_acento(&cr, &cg, &cb);
    if (!atvIcone[0]) {
      plrui_respira(x + 6.0f, yc, 12.0f, agora, a);
      txt_desenhar_alpha(t1, x + 28.0f, yc - (float)t1.h * 0.5f, a);
      return;
    }
    gfx_icone((GfxRect){ x, yc - 12.0f, 24.0f, 24.0f }, atvIcone, cr, cg, cb, a);
    x += 24.0f + 18.0f;
    txt_desenhar_alpha(t1, x, yc - (float)t1.h * 0.5f, a);
    x += (float)t1.w;
    if (atvProg >= 0.0f) {
      x += 18.0f;
      plrui_trilho((GfxRect){ x, yc - 3.0f, V2_BARRA, 6.0f }, atvProg, -1.0f, 0, 0, a);
      x += V2_BARRA + 18.0f;
      txt_desenhar_alpha(t2, x, yc - (float)t2.h * 0.5f, a * 0.70f);
    }
    return;
  }
  { float cr, cg, cb, p;
    ajustes_acento(&cr, &cg, &cb);
    // A breathing dot: "esta acontecendo" (something is happening), without spinning anything. The faint
    // halo around it is the mockup's (the same accent at 22%), in a single disc.
    p = ajustes_animacoes_reduzidas() ? 1.0f
        : 0.55f + 0.45f * sinf((float)agora * (2.0f * 3.14159265f / 1200.0f));
    gfx_rect((GfxRect){ x - 5.0f, yc - 11.0f, 22.0f, 22.0f }, 0, GFX_DISCO, 0, 0, 0, 0, cr, cg, cb, 0.22f * a * p);
    gfx_cor((GfxRect){ x, yc - 6.0f, 12.0f, 12.0f }, 0.5f, cr, cg, cb, a * p);
    x += 12.0f + VAO;
    txt_desenhar_alpha(t1, x, yc - (float)t1.h * 0.5f, a);
    if (atvProg >= 0.0f) {
      float pr = atvProg > 1.0f ? 1.0f : atvProg;
      GfxRect trilho = { r.x + PAD_E, r.y + r.h - 11.0f, r.w - PAD_E - PAD_D, 3.0f };
      txt_desenhar_alpha(t2, x + (float)t1.w + 14.0f, yc - (float)t2.h * 0.5f, a);
      if (ajustes_vidro()) gfx_vidro_chip(trilho, 0.5f, 0.55f, a);
      else gfx_cor(trilho, 0.5f, 1.0f, 1.0f, 1.0f, 0.12f * a);
      if (trilho.w * pr > 3.0f)
        gfx_cor((GfxRect){ trilho.x, trilho.y, trilho.w * pr, 3.0f }, 0.5f, cr, cg, cb, a);
    } }
}

// --- o cartao na pilula --------------------------------------------------------
#define CT_TIT_MAX 300.0f
#define CT_CAPA_W   30.0f
#define CT_CAPA_H   44.0f
#define CT_VAO      14.0f
typedef struct { TxtLinha hora, tit, meta; float ds, horaW, metaW; } LinhasCartao;   // horaW/metaW: fixed slots

// "T1E3 · 32 min restantes" / "T2E5 · hoje". The FORMAT goes through i18n in full when it exists; on the
// debut, they are two already-translated parts joined by " · ", which is not a word.
static void metaCartao(const IlhaCartao *c, int qual, char *b, size_t n) {
  if (qual == ILHA_AMIGO) { snprintf(b, n, i18n("%s · agora"), c->titulo); return; }
  if (qual == ILHA_ESTREIA) {
    char te[32] = "";
    if (c->serie && c->t > 0 && c->e > 0) snprintf(te, sizeof te, i18n("T%dE%d"), c->t, c->e);
    if (te[0] && c->quando[0]) snprintf(b, n, "%s · %s", te, c->quando);
    else snprintf(b, n, "%s", te[0] ? te : c->quando);
    return;
  }
  { int m = c->restanteMin < 1 ? 1 : c->restanteMin;
    if (c->serie && c->t > 0 && c->e > 0) snprintf(b, n, i18n("T%dE%d · %d min restantes"), c->t, c->e, m);
    else snprintf(b, n, i18n("%d min restantes"), m); }
}

static float larguraCartao(const IlhaCartao *c, int qual, LinhasCartao *L) {
  char meta[96];
  float w;
  float titMax = CT_TIT_MAX;
  L->hora = txt_linha(TXT_PG_RELOGIO, hora, 244, 245, 248, 255);
  L->horaW = txt_largura_fixa(TXT_PG_RELOGIO, hora);
  // Casa (2026-12-18): in Opera the card opens left of the top pill: title and meta share the room that is left
  // there (operaEspaco) after the fixed parts.
  if (operaEspaco > 0.0f) {
    float fixo = PAD_E + PAD_D + L->horaW + CT_VAO * 2.0f + 1.5f +
                 (qual == ILHA_VIVO ? CT_CAPA_W : qual == ILHA_AMIGO ? ROSTO + MINI_W - DUO_SOBRE : ICONE) + VAO + 10.0f +
                 (qual != ILHA_VIVO ? 22.0f : 0.0f);
    titMax = fmaxf(60.0f, fminf(CT_TIT_MAX, (operaEspaco - fixo) * 0.5f));
  }
  // On the friend card the name is highlighted and the title becomes the meta line.
  L->tit = qual == ILHA_AMIGO
         ? txt_linha_corta(TXT_ILHA_FORTE, c->pessoa, 240, 242, 246, 255, titMax)
         : txt_linha_corta(TXT_BODY, c->titulo, 240, 242, 246, 255, titMax);
  metaCartao(c, qual, meta, sizeof meta);
  L->meta = txt_linha_corta(TXT_CAPTION2, meta, 176, 180, 190, 255, titMax);
  L->metaW = fminf(titMax, fmaxf((float)L->meta.w, txt_largura_fixa(TXT_CAPTION2, meta)));
  w = L->horaW + CT_VAO * 2.0f + 1.5f +
      (qual == ILHA_VIVO ? CT_CAPA_W : qual == ILHA_AMIGO ? ROSTO + MINI_W - DUO_SOBRE : ICONE) + VAO +
      (float)L->tit.w + 10.0f + L->metaW;
  if (qual != ILHA_VIVO) w += 12.0f + 10.0f;   // o ponto de nao lido / de "agora"
  // The meter at Minimum after the card, only if the pill still fits.
  L->ds = dsCartao ? desempenho_linha_w(DS_MINIMO) : 0.0f;
  if (L->ds > 0.0f && PAD_E + PAD_D + w + L->ds > (operaEspaco > 0.0f ? operaEspaco : DS_CARTAO_MAX)) L->ds = 0.0f;   // Casa (2026-12-18): Opera's room
  return w + L->ds;
}

// Where the mini cover sits in a pill with rectangle r: the same step by step as drawCard, and the
// flight target (ilha_minimizar).
static GfxRect capaNaPilula(const IlhaCartao *c, GfxRect r) {
  LinhasCartao L;
  float cw = larguraCartao(c, ILHA_VIVO, &L);
  float x = r.x + (r.w - cw) * 0.5f + L.horaW + CT_VAO + 1.5f + CT_VAO;
  return (GfxRect){ x, r.y + r.h * 0.5f - CT_CAPA_H * 0.5f, CT_CAPA_W, CT_CAPA_H };
}

static void desenharCartao(const IlhaCartao *c, int qual, GfxRect r, float a) {
  LinhasCartao L;
  float cw = larguraCartao(c, qual, &L);
  float x = r.x + (r.w - cw) * 0.5f, yc = r.y + r.h * 0.5f, cr, cg, cb, xTexto;
  int barra = qual == ILHA_VIVO && c->progresso >= 0.0f;
  float yt = barra ? yc - 3.0f : yc;
  if (a < 0.01f) return;
  ajustes_acento(&cr, &cg, &cb);
  txt_desenhar_alpha(L.hora, x, yc - (float)L.hora.h * 0.5f, a);
  x += L.horaW + CT_VAO;
  // Fio entre o relogio e o cartao: e a mesma pilula, com duas coisas dentro.
  gfx_cor((GfxRect){ x, yc - 13.0f, 1.5f, 26.0f }, 0.0f, 1.0f, 1.0f, 1.0f, 0.22f * a);
  x += 1.5f + CT_VAO;
  if (qual == ILHA_VIVO) {
    GfxRect capa = { x, yc - CT_CAPA_H * 0.5f, CT_CAPA_W, CT_CAPA_H };
    GLuint tex = c->poster[0] ? tex_obter_larg(c->poster, CT_CAPA_W) : 0;
    if (voo) {
      // In flight the cover is the frame that is landing: drawing both would double it.
    } else if (tex) {
      // FORCED COVER: a square or landscape addon poster also fills the mini cover (it crops), never with
      // bands inside it.
      gfx_tex_aspect_atual = tex_aspecto(c->poster);
      gfx_card_forcar_cover_atual = 1.0f;
      gfx_rect(capa, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 6.0f / CT_CAPA_H, 0, 0, 0, a);
      gfx_card_forcar_cover_atual = 0.0f;
      gfx_tex_aspect_atual = 0.0f;
    } else gfx_cor(capa, 6.0f / CT_CAPA_H, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
    x += CT_CAPA_W + VAO;
  } else if (qual == ILHA_AMIGO) {
    Aviso duo;
    memset(&duo, 0, sizeof duo);
    snprintf(duo.rosto, sizeof duo.rosto, "%s", c->rosto);
    snprintf(duo.rostoNome, sizeof duo.rostoNome, "%s", c->pessoa[0] ? c->pessoa : "?");
    snprintf(duo.capa, sizeof duo.capa, "%s", c->poster[0] ? c->poster : "-");
    desenharLead(&duo, x, yc, a);
    x += ROSTO + MINI_W - DUO_SOBRE + VAO;
  } else {
    gfx_icone((GfxRect){ x, yc - ICONE * 0.5f, ICONE, ICONE }, "aj_calendar", cr, cg, cb, a);
    x += ICONE + VAO;
  }
  xTexto = x;
  txt_desenhar_alpha(L.tit, x, yt - (float)L.tit.h * 0.5f, a);
  x += (float)L.tit.w + 10.0f;
  txt_desenhar_alpha(L.meta, x, yt - (float)L.meta.h * 0.5f, a);
  x += L.metaW;
  if (qual == ILHA_ESTREIA)
    gfx_cor((GfxRect){ x + 12.0f, yc - 5.0f, 10.0f, 10.0f }, 0.5f, cr, cg, cb, a);
  else if (qual == ILHA_AMIGO)   // the red of "ao vivo" (live), as in the warning
    gfx_cor((GfxRect){ x + 12.0f, yc - 5.0f, 10.0f, 10.0f }, 0.5f, 1.0f, 0.353f, 0.322f, a);
  if (L.ds > 0.0f) desempenho_linha(DS_MINIMO, x + (qual != ILHA_VIVO ? 22.0f : 0.0f), yc, a);
  if (barra) {
    // THE THIN BAR goes under the text (not under the cover): it measures the title.
    float pr = c->progresso > 1.0f ? 1.0f : c->progresso;
    GfxRect trilho = { xTexto, r.y + r.h - 12.0f, x - xTexto, 3.0f };
    if (ajustes_vidro()) gfx_vidro_chip(trilho, 0.5f, 0.55f, a);
    else gfx_cor(trilho, 0.5f, 1.0f, 1.0f, 1.0f, 0.14f * a);
    if (trilho.w * pr > 3.0f)
      gfx_cor((GfxRect){ trilho.x, trilho.y, trilho.w * pr, 3.0f }, 0.5f, cr, cg, cb, a);
  }
}

// --- the modal -----------------------------------------------------------------------
// A card of 1120 x 414: the episode art (16:9) on the left, logo or title, T/E and name, short synopsis
// and the time on the right, the buttons underneath.
// Same corner as the pill: anchored on the left it grows to the right and down, anchored on the right it
// grows to the left.
#define MD_W      1120.0f
#define MD_H       414.0f
#define MD_PAD      32.0f
#define MC_W       880.0f   // modal com cabecalho (layoutModalCabecalho)
#define MD_ARTE_W  480.0f
#define MD_ARTE_H  270.0f
#define MD_RAIO     30.0f
#define MD_LOGO_W  380.0f
#define MD_LOGO_H   80.0f
#define AT_W       640.0f   // painel da atividade (Home loading)
#define AT_H       292.0f

static float modalSinopseExtra(void) {
  return !modalAviso && !modalAtividade && modalC.sinopse[0]
       ? fmaxf(0, sinopse_entrelinha(TXT_CAPTION, 30) - 30) : 0;
}

static GfxRect modalAlvo(GfxRect p, int dir) {
  int compacto = modalAtividade && atvTemCarga;
  float mw = compacto ? AT_W : modalAviso && modalM.cabecalho ? MC_W : MD_W;
  GfxRect m = { dir ? p.x + p.w - mw : p.x, p.y, mw, compacto ? AT_H : modalAviso ? modalAvisoH : MD_H };
  if (!telefoneui_ativo()) m.h += modalSinopseExtra();
  if (telefoneui_ativo()) {
    m.w = telefoneui_largura(mw, NV_TELA_W, 40);
    m.h = fminf(m.h, NV_TELA_H - 80);
    m.x = (NV_TELA_W - m.w) * .5f;
    m.y = fmaxf(40, fminf(m.y, NV_TELA_H - 40 - m.h));
    return m;
  }
  if (m.x + m.w > NV_TELA_W - 40.0f) m.x = NV_TELA_W - 40.0f - m.w;
  if (m.x < 40.0f) m.x = 40.0f;
  if (m.y + m.h > NV_TELA_H - 40.0f) m.y = NV_TELA_H - 40.0f - m.h;
  if (m.y < 40.0f) m.y = 40.0f;
  return m;
}

// --- the WARNING modal (generic) -------------------------------------------------
// The SAME surface as the card modal (1120 wide, radius 30, indent 32, 56 buttons underneath), with the
// left side changed according to the subject: the 480x270 art (recommendation: the title's cover, with
// the face of whoever sent it in the corner), the 150 FACE (friend request) or a 150 TILE with the icon
// (new version, Trakt, owner warning). THE HEIGHT COMES FROM THE CONTENT: the friend request modal has
// no reason to have the 414 of the card with art. It is measured once per opening (draws = 0) before the
// spring, so the pill grows straight to the right size.
#define MG_LADO   150.0f
static float arteLadoW(const char *url);
#ifdef NV_TOUCH_UI
/* Media and text share a scrollable body; the real action buttons stay
 * inside its bounded footer. The original TV renderer remains below. */
static float modalTelefone(GfxRect m, const IlhaModal *c, float a, int desenha, int ehSinopse) {
  float w = m.w - 64, x = m.x + 32, footer = 92, bx = 0, by = 0;
  GfxRect buttons[ILHA_MODAL_BOTOES];
  int n = nBotoes(), salvos = modalTemSalvos();
  for (int i = 0; i < n; i++) {
    float bw = fminf(w, plrui_botao_largura(rotuloBotao(i), iconeBotao(i)));
    if (bx > 0 && bx + bw > w) { bx = 0; by += 72; }
    buttons[i] = (GfxRect){x + bx, 0, bw, 60};
    buttons[i].y = by; bx += bw + 12;
  }
  footer += by + (salvos || c->rodape[0] ? 48 : 0);
  float area = fmaxf(60, m.h - footer - 32), y = m.y + 32;
  if (desenha) {
    float natural = modalTelefone(m, c, a, 0, ehSinopse);
    toqueModalY = toquerol_clamp(toqueModalY, 0, fmaxf(0, natural - footer - 32 - area));
  }
  float scroll = desenha ? toqueModalY : 0;
  if (desenha) {
    if (a > .3f) {
      ponteiro_camada();
      ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, pontFora, 0, 0);
      ponteiro_alvo(m.x, m.y, m.w, m.h, NULL, NULL, 0, 0);
    }
    gfx_recorte(x, m.y + 32, w, area);
  }
  y -= scroll;
  float ad = desenha ? a : 0;
  if (c->arte[0]) {
    float aw = fminf(w, arteLadoW(c->arte)), ah = aw / (arteLadoW(c->arte) / MD_ARTE_H);
    GfxRect r = {x, y, aw, ah}; GLuint tex = desenha ? tex_obter_larg(c->arte, aw) : 0;
    if (desenha) {
      gfx_tex_aspect_atual = tex_aspecto(c->arte);
      gfx_rect(r, tex, GFX_CARD, 0, 0, 0, 18 / ah, 0.1f, .1f, .12f, a);
      gfx_tex_aspect_atual = 0;
    }
    y += ah + 24;
  } else if (c->rosto[0] || c->rostoNome[0]) {
    if (desenha) rostoEm((GfxRect){x, y, MG_LADO, MG_LADO}, c->rosto, c->rostoNome, a);
    y += MG_LADO + 24;
  } else if (c->icone[0]) {
    if (desenha) gfx_icone((GfxRect){x, y, 40, 40}, c->icone, 1, 1, 1, a);
    y += 56;
  }
  const char *lines[] = {c->kicker, c->titulo, c->linha, c->nota, c->texto, c->fala};
  for (int i = 0; i < 6; i++) if (lines[i][0]) {
    TxtEstilo e = i == 1 ? TXT_TITULO3 : i == 0 ? TXT_MINI : TXT_CAPTION;
    float lead = i == 1 ? 52 : 30;
    if (ehSinopse && i == 4) { e = sinopse_estilo(e); lead = sinopse_entrelinha(TXT_CAPTION, lead); }
    y += txt_bloco_corta(e, lines[i], 243, 242, 239, x, y, w, lead, ad, 20) + 12;
  }
  for (int i = 0; i < 3 && c->lista[i][0]; i++) {
    y += txt_bloco_corta(TXT_CAPTION, c->lista[i], 243, 242, 239, x, y, w, 30, ad, 8) + 8;
    if (c->resultado) {
      float pct = anim_clamp(c->pct[i] / 100.0f, 0, 1);
      if (desenha) plrui_trilho((GfxRect){x, y, w, 6}, pct, -1, 0, 0, a);
      y += 20;
    }
  }
  for (int i = 0; i < 3 && c->chips[i][0]; i++)
    y += txt_bloco_corta(TXT_CAPTION, c->chips[i], 200, 202, 206, x, y, w, 30, ad, 3) + 8;
  if (!modalAviso && !modalAtividade && modalQual == ILHA_VIVO) {
    if (desenha) plrui_trilho((GfxRect){x, y, w, 6}, anim_clamp(modalC.progresso, 0, 1), -1, 0, 0, a);
    y += 22;
  }
  if (c->estado[0]) y += txt_bloco_corta(TXT_CAPTION, c->estado, 168, 170, 176, x, y, w, 30, ad, 3) + 8;
  float bodyH = y + scroll - (m.y + 32), natural = 32 + bodyH + footer;
  if (!desenha) return natural;
  gfx_sem_recorte();
  toquerol_vincular(&toqueModal, (GfxRect){x, m.y + 32, w, area}, gfx_escala(), 0, bodyH - area, 1, &toqueModalY);
  if (a > .3f) ponteiro_rolagem(modalToqueRolar);
  float footY = m.y + m.h - footer + 16;
  for (int i = 0; i < n; i++) {
    GfxRect r = buttons[i]; r.y += footY;
    if (modalFocoA[i] > .5f) plrui_pilula_foco(r, a); else plrui_botao_repouso(r, a);
    int cr = 243, cg = 242, cb = 239;
    if (modalFocoA[i] > .5f) cr = cg = cb = ajustes_tinta_foco();
    TxtLinha l = txt_linha_corta(TXT_G21B, rotuloBotao(i), cr, cg, cb, 255, r.w - 32);
    txt_desenhar_alpha(l, r.x + 16, r.y + (r.h - l.h) * .5f, a);
    if (a > .3f) ponteiro_alvo(r.x, r.y, r.w, r.h, pontFoco, NULL, i, 0);
  }
  if (salvos || c->rodape[0]) {
    GfxRect r = {x, footY + by + 72, w, 40};
    TxtLinha l = txt_linha_corta(TXT_CAPTION2, salvos ? i18n("Salvos") : c->rodape, 176, 180, 190, 255, w);
    txt_desenhar_alpha(l, r.x, r.y + (40 - l.h) * .5f, a);
    if (salvos && a > .3f) ponteiro_alvo(r.x, r.y, r.w, r.h, NULL, pontSalvos, 0, 0);
  }
  return natural;
}
#endif
// The variant with a header (IlhaModal.cabecalho): the clock island grown.
static float layoutModalCabecalho(GfxRect m, float a, int desenha) {
  const IlhaModal *c = &modalM;
  float x = m.x + 36.0f, cw = m.w - 80.0f, y = m.y, th, by;
  float ad = desenha ? a : 0.0f;
  int i;
  th = txt_bloco_corta(TXT_AJ_TEXTO, c->texto, 0, 0, 0, x, -4000, cw, 30.0f, 0.0f, 3);
  if (desenha) {
    float cr, cg, cb, hx = m.x + 28.0f;
    char hora[16];
    time_t tt = time(NULL);
    struct tm tmv;
    localtime_r(&tt, &tmv);
    hora_tela(hora, sizeof hora, &tmv);
    corDoTipo(c->tipo == ILHA_ERRO ? ILHA_ERRO : ILHA_ACENTO, &cr, &cg, &cb);
    if (c->icone[0]) {
      gfx_icone((GfxRect){ hx, y + 20.0f, 24.0f, 24.0f }, c->icone, cr, cg, cb, ad);
      hx += 24.0f + 12.0f;
    }
    if (c->kicker[0]) {
      TxtLinha k = txt_linha(TXT_ILHA_NOME, c->kicker, 243, 242, 239, 255);
      txt_desenhar_alpha(k, hx, y + 32.0f - (float)k.h * 0.5f, ad);
      hx += (float)k.w + 12.0f;
      gfx_cor((GfxRect){ hx, y + 21.0f, 1.0f, 22.0f }, 0, 1, 1, 1, 0.18f * ad);
      hx += 1.0f + 12.0f;
    }
    { TxtLinha h = txt_linha(TXT_ILHA_NOME, hora, 243, 242, 239, 255);
      txt_desenhar_alpha(h, hx, y + 32.0f - (float)h.h * 0.5f, ad); }
    gfx_cor((GfxRect){ m.x, y + 63.0f, m.w, 1.0f }, 0, 1, 1, 1, 0.07f * ad);
  }
  y += 64.0f + 26.0f;
  { TxtLinha t = txt_linha_corta(TXT_LOG_T34, c->titulo, 243, 242, 239, 255, cw);
    if (desenha) txt_desenhar_alpha(t, x, y, ad);
    y += 41.0f + 14.0f; }
  if (desenha) txt_bloco_corta(TXT_AJ_TEXTO, c->texto, 243, 242, 239, x, y, cw, 30.0f, 0.62f * ad, 3);
  y += th + 28.0f;
  by = y;
  if (!desenha) return by + 60.0f + 32.0f - m.y;
  if (a > 0.3f) {
    ponteiro_camada();
    ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, pontFora, 0, 0);
    ponteiro_alvo(m.x, m.y, m.w, m.h, NULL, NULL, 0, 0);
  }
  { float bx = x;
    for (i = 0; i < nBotoes(); i++) {
      const char *rot = rotuloBotao(i), *ic = iconeBotao(i);
      float w = plrui_botao_largura(rot, ic);
      plrui_botao(bx, by, rot, ic, modalFocoA[i], a);
      if (a > 0.3f) ponteiro_alvo(bx, by, w, 60.0f, pontFoco, NULL, i, 0);
      bx += w + BOTAO_GAP;
    } }
  return by + 60.0f + 32.0f - m.y;
}
// The frame of the modal's art follows the IMAGE'S PROPORTION: landscape (still, background) in the usual
// 480x270; a standing poster (< 1) in a 2:3 frame of the same height (180x270). Never a poster squeezed
// or cropped inside the 16:9.
static float arteLadoW(const char *url) {
  float asp = url && url[0] ? tex_aspecto(url) : 0.0f;
  return asp > 0.05f && asp < 1.0f ? MD_ARTE_H * (2.0f / 3.0f) : MD_ARTE_W;
}
static float layoutModalAviso(GfxRect m, float a, int desenha) {
  const IlhaModal *c = &modalM;
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo()) return modalTelefone(m, c, a, desenha, 0);
#endif
  if (c->cabecalho) return layoutModalCabecalho(m, a, desenha);
  float ax = m.x + MD_PAD, ay = m.y + MD_PAD;
  int arte = c->arte[0] != 0, rosto = !arte && (c->rosto[0] || c->rostoNome[0]);
  int tile = !arte && !rosto && c->icone[0];
  float ladoW = arte ? arteLadoW(c->arte) : (rosto || tile) ? MG_LADO : 0.0f;
  float ladoH = arte ? MD_ARTE_H : (rosto || tile) ? MG_LADO : 0.0f;
  float cx = ax + (ladoW > 0.0f ? ladoW + 32.0f : 0.0f), cw = m.x + m.w - MD_PAD - cx;
  float y, colH, corpoH, y0, by;
  float ad = desenha ? a : 0.0f;
  int i, passo;
  // With the FACE the column is centered on it, and for that it is measured first (step 0, alpha 0); with
  // art or a tile it goes to the top and the drawing is a single step.
  y0 = ay; colH = 0.0f;
  for (passo = desenha && rosto ? 0 : 1; passo < 2; passo++) {
    float aa = passo == 0 ? 0.0f : ad;
    int vale = passo == 1 && desenha;
    y = y0;
    if (c->kicker[0]) {
      char up[160];
      float kx = cx;
      idioma_maiusc(up, sizeof up, c->kicker);
      if (arte && (c->rosto[0] || c->rostoNome[0])) {
        if (vale) rostoEm((GfxRect){ cx, y - 5.0f, 28.0f, 28.0f }, c->rosto, c->rostoNome, aa);
        kx += 38.0f;
      }
      if (vale) txt_tracking(TXT_MINI, up, 124, 124, 124, kx, y, aa, 1.8f);
      y += 18.0f + 8.0f;
    }
    { TxtLinha t = txt_linha(TXT_TITULO3, c->titulo, 246, 247, 252, 255);
      if ((float)t.w <= cw) {
        if (vale) txt_desenhar_alpha(t, cx, y, aa);
        y += (float)t.h;
      } else {
        // A title that does not fit on one line (the poll question, "Voce nao vai mais receber enquetes") breaks
        // into up to two, instead of turning into ellipsis.
        y += txt_bloco_corta(TXT_TITULO3, c->titulo, 246, 247, 252, cx, y, cw, (float)t.h * 1.02f, vale ? aa : 0.0f, 2);
      } }
    if (c->linha[0]) {
      TxtLinha t = txt_linha_corta(TXT_DET_META2, c->linha, 190, 192, 198, 255, cw);
      y += 10.0f;
      if (vale) txt_desenhar_alpha(t, cx, y, aa);
      y += (float)t.h;
    }
    if (c->nota[0]) {
      TxtLinha t = txt_linha_corta(TXT_CAPTION2, c->nota, 128, 130, 136, 255, cw);
      y += 4.0f;
      if (vale) txt_desenhar_alpha(t, cx, y, aa);
      y += (float)t.h;
    }
    if (c->texto[0]) {
      y += 10.0f;
      y += txt_bloco_corta(TXT_CAPTION, c->texto, 176, 180, 190, cx, y, cw, 30.0f, vale ? aa : 0.0f, 3);
    }
    if (c->fala[0]) {
      float h;
      y += 14.0f;
      h = txt_bloco_corta(TXT_HERO_SIN, c->fala, 220, 221, 224, cx + 21.0f, y, cw - 21.0f, 30.0f, vale ? aa : 0.0f, 3);
      if (vale) gfx_cor((GfxRect){ cx, y + 2.0f, 3.0f, h - 4.0f }, 0.0f, 1.0f, 1.0f, 1.0f, 0.16f * aa);
      y += h;
    }
    if (c->lista[0][0] && c->resultado) {
      // POLL RESULT: text, percentage at the tip and the 6 px track.
      y += 14.0f;
      for (i = 0; i < 3 && c->lista[i][0]; i++) {
        char pc[8];
        int p = c->pct[i] < 0 ? 0 : c->pct[i] > 100 ? 100 : c->pct[i];
        float pw, cr, cg, cb;
        snprintf(pc, sizeof pc, "%d%%", p);
        { TxtLinha n = txt_linha(TXT_CAPTION, pc, c->escolha == i + 1 ? 246 : 190, c->escolha == i + 1 ? 247 : 192, c->escolha == i + 1 ? 252 : 198, 255);
          TxtLinha t = txt_linha_corta(TXT_CAPTION, c->lista[i], c->escolha == i + 1 ? 246 : 190, c->escolha == i + 1 ? 247 : 192, c->escolha == i + 1 ? 252 : 198, 255, cw - (float)n.w - 24.0f);
          pw = (float)n.w;
          if (vale) {
            txt_desenhar_alpha(t, cx, y, aa);
            txt_desenhar_alpha(n, cx + cw - pw, y, aa);
            ajustes_acento(&cr, &cg, &cb);
            gfx_cor((GfxRect){ cx, y + (float)t.h + 8.0f, cw, 6.0f }, 0.5f, 1.0f, 1.0f, 1.0f, 0.12f * aa);
            if (p > 0) gfx_cor((GfxRect){ cx, y + (float)t.h + 8.0f, cw * (float)p / 100.0f < 6.0f ? 6.0f : cw * (float)p / 100.0f, 6.0f }, 0.5f, cr, cg, cb, (c->escolha == i + 1 ? 1.0f : 0.55f) * aa);
          }
          y += (float)t.h + 8.0f + 6.0f + 16.0f;
        }
      }
    } else if (c->lista[0][0]) {
      y += 12.0f;
      for (i = 0; i < 3 && c->lista[i][0]; i++) {
        TxtLinha t = txt_linha_corta(TXT_CAPTION, c->lista[i], 190, 192, 198, 255, cw - 22.0f);
        if (vale) {
          gfx_cor((GfxRect){ cx + 4.0f, y + 14.0f - 3.5f, 7.0f, 7.0f }, 0.5f, 0.95f, 0.95f, 0.94f, 0.40f * aa);
          txt_desenhar_alpha(t, cx + 22.0f, y + 14.0f - (float)t.h * 0.5f, aa);
        }
        y += 28.5f;
      }
    }
    if (c->chips[0][0]) {
      float x = cx;
      y += 14.0f;
      for (i = 0; i < 3 && c->chips[i][0]; i++) {
        TxtLinha t = txt_linha(TXT_HERO_META, c->chips[i], 200, 202, 206, 255);
        float w = (float)t.w + 32.0f;
        if (x + w > cx + cw) break;
        if (vale) {
          gfx_cor((GfxRect){ x, y, w, 38.0f }, 0.5f, 1.0f, 1.0f, 1.0f, 0.08f * aa);
          txt_desenhar_alpha(t, x + 16.0f, y + 19.0f - (float)t.h * 0.5f, aa);
        }
        x += w + 10.0f;
      }
      y += 38.0f;
    }
    if (c->estado[0]) {
      TxtLinha t = txt_linha_corta(TXT_CAPTION2, c->estado, 168, 170, 176, 255, cw);
      // At the base of the column (the mockup's margin-top:auto): aligned to the foot of the art.
      float ye = ladoH > 0.0f && y0 + ladoH - (float)t.h > y + 12.0f ? y0 + ladoH - (float)t.h : y + 12.0f;
      if (vale) txt_desenhar_alpha(t, cx, ye, aa);
      y = ye + (float)t.h;
    }
    colH = y - y0;
    // Face: the column is centered on it (align-items:center in the mockup).
    if (passo == 0 && rosto && colH < ladoH) y0 = ay + (ladoH - colH) * 0.5f;
  }
  corpoH = colH > ladoH ? colH : ladoH;
  by = ay + corpoH + 24.0f;
  if (!desenha) return MD_PAD + corpoH + 24.0f + BOTAO_H_SECUNDARIO + MD_PAD;
  // O lado esquerdo.
  if (arte) {
    GfxRect ra = { ax, ay, ladoW, MD_ARTE_H };
    GLuint tex = tex_obter_larg(c->arte, MD_ARTE_W);
    if (tex) {
      gfx_tex_aspect_atual = tex_aspecto(c->arte);
      gfx_rect(ra, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 18.0f / MD_ARTE_H, 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
    } else gfx_cor(ra, 18.0f / MD_ARTE_H, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
    if (c->rosto[0] || c->rostoNome[0]) {
      GfxRect ro = { ax + 18.0f, ay + MD_ARTE_H - 18.0f - 64.0f, 64.0f, 64.0f };
      gfx_rect((GfxRect){ ro.x - 4.0f, ro.y - 4.0f, 72.0f, 72.0f }, 0, GFX_DISCO, 0, 0, 0, 0,
               0.055f, 0.058f, 0.068f, 0.85f * a);
      rostoEm(ro, c->rosto, c->rostoNome, a);
    }
  } else if (rosto) {
    rostoEm((GfxRect){ ax, ay, MG_LADO, MG_LADO }, c->rosto, c->rostoNome, a);
  } else if (tile) {
    // The tile's icon in the accent (new version, owner warning) and in red on error (Trakt, a drop), as in
    // the mockup.
    float cr, cg, cb;
    corDoTipo(c->tipo == ILHA_ERRO ? ILHA_ERRO : ILHA_ACENTO, &cr, &cg, &cb);
    gfx_cor((GfxRect){ ax, ay, MG_LADO, MG_LADO }, 36.0f / MG_LADO, 1.0f, 1.0f, 1.0f, 0.08f * a);
    gfx_icone((GfxRect){ ax + (MG_LADO - 64.0f) * 0.5f, ay + (MG_LADO - 64.0f) * 0.5f, 64.0f, 64.0f },
              c->icone, cr, cg, cb, a);
  }
  // Buttons. The pointer: the whole background closes, the modal absorbs, each button takes focus.
  if (a > 0.3f) {
    ponteiro_camada();
    ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, pontFora, 0, 0);
    ponteiro_alvo(m.x, m.y, m.w, m.h, NULL, NULL, 0, 0);
  }
  { float x = ax;
    for (i = 0; i < nBotoes(); i++) {
      const char *rot = rotuloBotao(i), *ic = iconeBotao(i);
      float w = plrui_botao_largura(rot, ic);
      GfxRect r = { x, by, w, BOTAO_H_SECUNDARIO };
      // THE ISLAND BUTTON of Glass UI (plrui_botao): white 8% at rest (solid #24262C), full focus in the accent
      // with the light, no ring.
      plrui_botao(x, by + (BOTAO_H_SECUNDARIO - 60.0f) * 0.5f, rot, ic, modalFocoA[i], a);
      if (a > 0.3f) ponteiro_alvo(r.x, r.y, r.w, r.h, pontFoco, NULL, i, 0);
      x += w + BOTAO_GAP;
    } }
  // At the tip: "Salvos ›" (the side the arrow leads to) or the footer note.
  if (c->salvos || c->rodape[0]) {
    TxtLinha t = txt_linha(TXT_CAPTION2, c->salvos ? i18n("Salvos") : c->rodape, 150, 152, 158, 255);
    TxtLinha v = txt_linha(TXT_CALLOUT, "›", 176, 180, 190, 255);
    float xr = m.x + m.w - MD_PAD, yc = by + BOTAO_H_SECUNDARIO * 0.5f;
    float x0 = c->salvos ? xr - (float)v.w - 8.0f - (float)t.w : xr - (float)t.w;
    txt_desenhar_alpha(t, x0, yc - (float)t.h * 0.5f, a * 0.9f);
    if (c->salvos) {
      txt_desenhar_alpha(v, xr - (float)v.w, yc - (float)v.h * 0.5f - 2.0f, a * 0.9f);
      if (a > 0.3f) ponteiro_alvo(x0 - 10.0f, by, xr - x0 + 20.0f, BOTAO_H_SECUNDARIO, NULL, pontSalvos, 0, 0);
    }
  }
  return MD_PAD + corpoH + 24.0f + BOTAO_H_SECUNDARIO + MD_PAD;
}

static void desenharModal(GfxRect m, float a) {
  const IlhaCartao *c = &modalC;
  if (modalAviso) { if (a >= 0.01f) layoutModalAviso(m, a, 1); return; }
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo() && !modalAtividade) {
    IlhaModal mobile = {0};
    snprintf(mobile.titulo, sizeof mobile.titulo, "%s", c->titulo);
    snprintf(mobile.arte, sizeof mobile.arte, "%s", c->arte[0] ? c->arte : c->poster);
    snprintf(mobile.texto, sizeof mobile.texto, "%s", c->sinopse);
    if (c->serie && c->t > 0 && c->e > 0)
      snprintf(mobile.linha, sizeof mobile.linha, i18n("T%dE%d · %s"), c->t, c->e, c->epNome);
    if (modalQual == ILHA_VIVO)
      snprintf(mobile.estado, sizeof mobile.estado, i18n("%d min restantes"), c->restanteMin < 1 ? 1 : c->restanteMin);
    else if (modalQual == ILHA_AMIGO)
      snprintf(mobile.estado, sizeof mobile.estado, i18n("%s · agora"), c->pessoa);
    else snprintf(mobile.estado, sizeof mobile.estado, "%s", c->quando);
    modalTelefone(m, &mobile, a, 1, 1);
    return;
  }
#endif
  float ax = m.x + MD_PAD, ay = m.y + MD_PAD;
  // Standing poster (the friend watching brings only the poster) in a 2:3 frame, as in the warning modal;
  // before, it was centered in the 16:9 with black space on the sides.
  float ladoW = arteLadoW(c->arte[0] ? c->arte : c->poster);
  float cx = ax + ladoW + 32.0f, cw = m.x + m.w - MD_PAD - cx;
  float extraSin = modalSinopseExtra();
  float y = ay, by = ay + MD_ARTE_H + extraSin + 24.0f, sy, cr, cg, cb;
  int i;
  if (a < 0.01f) return;
  ajustes_acento(&cr, &cg, &cb);
  if (modalAtividade && atvTemCarga) {
    // COMPACT PANEL for the Home load: title + step on the left, the time as a live counter (m:ss) on the
    // right, the thin add-on bar and two chips (Fileiras, Falhas). No button: Voltar, OK or touching outside
    // close it.
    const IlhaAtvCarga *k = &atvCarga;
    float iw = m.w - MD_PAD * 2, x0 = m.x + MD_PAD, y0 = m.y + MD_PAD;
    unsigned seg = k->ms / 1000u;
    char tm[24], num[32];
    TxtLinha title = txt_linha_corta(TXT_CALLOUT, atvTitulo, 246, 247, 252, 255, iw - 150.0f);
    TxtLinha stage = txt_linha_corta(TXT_CAPTION, k->etapa, 190, 194, 204, 255, iw - 150.0f);
    snprintf(tm, sizeof tm, "%u:%02u", seg / 60u, seg % 60u);
    TxtLinha tl = txt_linha(TXT_TITULO3, tm, 246, 247, 252, 255);
    txt_desenhar_alpha(title, x0, y0, a);
    txt_desenhar_alpha(stage, x0, y0 + (float)title.h + 6.0f, a);
    txt_desenhar_alpha(tl, x0 + iw - (float)tl.w, y0 + ((float)(title.h + stage.h) + 6.0f - (float)tl.h) * 0.5f, a);
    float by0 = y0 + (float)title.h + (float)stage.h + 34.0f;
    GfxRect tr = { x0, by0, iw, 8.0f };
    float alvoB = k->total > 0 ? (float)k->prontos / (float)k->total : 0.0f;
    int quieto = anim_politica_reduzida || ajustes_animacoes_reduzidas();
    if (!k->ativo) alvoB = 1.0f;
    if (alvoB > 1.0f) alvoB = 1.0f;
    { static unsigned ult;
      float dtB = anim_dt(&ult, SDL_GetTicks());
      atvBarraA = quieto ? alvoB : anim_mola(atvBarraA, alvoB, dtB, 9.0f); }
    if (ajustes_vidro()) gfx_vidro_chip(tr, 0.5f, 0.55f, a);
    else gfx_cor(tr, 0.5f, 1.0f, 1.0f, 1.0f, 0.14f * a);
    { float fw = tr.w * atvBarraA;
      if (k->ativo && k->total <= 0) fw = tr.w * 0.18f;
      if (fw > 8.0f) gfx_cor((GfxRect){ tr.x, tr.y, fw, tr.h }, 0.5f, cr, cg, cb, a);
      // The light that sweeps the filled stretch: only while loading.
      if (k->ativo && !quieto && fw > 40.0f) {
        float ph = (float)(SDL_GetTicks() % 1400u) / 1400.0f, lw = 70.0f;
        float lx = tr.x - lw + (fw + lw) * ph, lx1 = lx + lw;
        if (lx < tr.x) lx = tr.x;
        if (lx1 > tr.x + fw) lx1 = tr.x + fw;
        if (lx1 - lx > 4.0f) gfx_cor((GfxRect){ lx, tr.y, lx1 - lx, tr.h }, 0.5f, 1.0f, 1.0f, 1.0f, 0.38f * a);
      } }
    { TxtLinha ad = txt_linha(TXT_CAPTION2, i18n("Add-ons"), 176, 180, 190, 255);
      snprintf(num, sizeof num, "%d / %d", k->prontos, k->total);
      TxtLinha nl = txt_linha(TXT_CAPTION2, num, 226, 228, 234, 255);
      float ly = by0 + 8.0f + 14.0f;
      txt_desenhar_alpha(ad, x0, ly, a);
      txt_desenhar_alpha(nl, x0 + iw - (float)nl.w, ly, a);
      by0 = ly + (float)ad.h + 26.0f; }
    { const char *rot[2] = { i18n("Fileiras"), i18n("Falhas") };
      int val[2] = { k->fileiras, k->falhas }, c2;
      float cw2 = (iw - 16.0f) * 0.5f, ch2 = 60.0f;
      for (c2 = 0; c2 < 2; c2++) {
        GfxRect chip = { x0 + c2 * (cw2 + 16.0f), by0, cw2, ch2 };
        int ruim = c2 == 1 && val[c2] > 0;
        TxtLinha lb = txt_linha(TXT_CAPTION2, rot[c2], 176, 180, 190, 255);
        snprintf(num, sizeof num, "%d", val[c2]);
        TxtLinha vl = txt_linha(TXT_CALLOUT, num, ruim ? 255 : 246, ruim ? 90 : 247, ruim ? 82 : 252, 255);
        gfx_cor(chip, 0.5f, 1.0f, 1.0f, 1.0f, 0.08f * a);
        txt_desenhar_alpha(lb, chip.x + 24.0f, chip.y + (ch2 - (float)lb.h) * 0.5f, a);
        txt_desenhar_alpha(vl, chip.x + chip.w - 24.0f - (float)vl.w, chip.y + (ch2 - (float)vl.h) * 0.5f, a);
      } }
    if (a > 0.3f) {
      ponteiro_camada();
      ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, pontFora, 0, 0);
      ponteiro_alvo(m.x, m.y, m.w, m.h, NULL, pontFora, 0, 0);
    }
    return;
  }
  if (modalAtividade) {
    GfxRect box = {ax, ay, 120, 120};
    gfx_cor(box, 0.22f, 0.14f, 0.15f, 0.17f, a);
    TxtLinha mark = txt_linha(TXT_TITULO3, "…", 190, 200, 220, 255);
    txt_desenhar_alpha(mark, ax + (120 - mark.w) * 0.5f, ay + 30, a);
    float tx = ax + 152, width = m.w - MD_PAD * 2 - 152;
    TxtLinha title = txt_linha_corta(TXT_TITULO3, atvTitulo, 246, 247, 252, 255, width);
    txt_desenhar_alpha(title, tx, ay, a);
    txt_bloco_corta(TXT_CAPTION, atvDetalhes, 190, 194, 204,
                    tx, ay + title.h + 18, width, 32, a, 6);
    GfxRect button = { ax, by, botao_largura("Fechar", NULL, 1), BOTAO_H_SECUNDARIO };
    plrui_botao(button.x, button.y, "Fechar", NULL, modalFocoA[0], a);
    if (a > 0.3f) {
      ponteiro_camada();
      ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, pontFora, 0, 0);
      ponteiro_alvo(m.x, m.y, m.w, m.h, NULL, NULL, 0, 0);
      ponteiro_alvo(button.x, button.y, button.w, button.h, NULL, pontFora, 0, 0);
    }
    return;
  }
  // The art: the episode's still when there is one, otherwise the title's background, otherwise the poster.
  { const char *arte = c->arte[0] ? c->arte : c->poster;
    GfxRect ra = { ax, ay, ladoW, MD_ARTE_H };
    GLuint tex = arte[0] ? tex_obter_larg(arte, MD_ARTE_W) : 0;
    if (tex) {
      gfx_tex_aspect_atual = tex_aspecto(arte);
      gfx_rect(ra, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 18.0f / MD_ARTE_H, 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
    } else gfx_cor(ra, 18.0f / MD_ARTE_H, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a); }
  // The title logo (as on the title page), or the name.
  { GLuint lt = c->logo[0] ? tex_obter_larg_qualquer(c->logo, MD_LOGO_W) : 0;
    float asp = lt ? tex_aspecto(c->logo) : 0.0f;
    if (lt && asp > 0.0f) {
      float h = MD_LOGO_H, w = h * asp;
      GfxModo md = tex_marca_escura(c->logo) ? GFX_MARCA : GFX_TEXTO;
      if (w > MD_LOGO_W) { w = MD_LOGO_W; h = w / asp; }
      gfx_tex_aspect_atual = 0.0f;
      gfx_rect((GfxRect){ cx, y + MD_LOGO_H - h, w, h }, lt, md, 0, 0, 0, 0.0f, 1, 1, 1, a);
      y += MD_LOGO_H;
    } else {
      TxtLinha t = txt_linha_corta(TXT_TITULO3, c->titulo, 246, 247, 252, 255, cw);
      txt_desenhar_alpha(t, cx, y, a);
      y += (float)t.h;
    } }
  y += 14.0f;
  if (c->serie && c->t > 0 && c->e > 0) {
    char b[200];
    TxtLinha t;
    if (c->epNome[0]) snprintf(b, sizeof b, i18n("T%dE%d · %s"), c->t, c->e, c->epNome);
    else snprintf(b, sizeof b, i18n("T%dE%d"), c->t, c->e);
    t = txt_linha_corta(TXT_CALLOUT, b, 226, 228, 234, 255, cw);
    txt_desenhar_alpha(t, cx, y, a);
    y += (float)t.h + 10.0f;
  }
  // The state line sits at the base of the art; the synopsis uses what is left in between.
  { char b[120];
    TxtLinha t;
    if (modalQual == ILHA_VIVO) {
      int mi = c->restanteMin < 1 ? 1 : c->restanteMin;
      snprintf(b, sizeof b, i18n("%d min restantes"), mi);
    } else if (modalQual == ILHA_AMIGO) snprintf(b, sizeof b, i18n("%s · agora"), c->pessoa);
    else if (c->quando[0]) snprintf(b, sizeof b, "%s · %s", i18n("Episódio novo"), c->quando);
    else snprintf(b, sizeof b, "%s", i18n("Episódio novo"));
    t = txt_linha(TXT_CAPTION, b, 200, 204, 212, 255);
    sy = ay + MD_ARTE_H + extraSin - (float)t.h;
    if (modalQual == ILHA_ESTREIA || modalQual == ILHA_AMIGO) {
      // The dot: accent for the new episode, the "now" red for the friend.
      if (modalQual == ILHA_AMIGO) gfx_cor((GfxRect){ cx, sy + (float)t.h * 0.5f - 5.0f, 10.0f, 10.0f }, 0.5f, 1.0f, 0.353f, 0.322f, a);
      else gfx_cor((GfxRect){ cx, sy + (float)t.h * 0.5f - 5.0f, 10.0f, 10.0f }, 0.5f, cr, cg, cb, a);
      txt_desenhar_alpha(t, cx + 20.0f, sy, a);
    } else {
      // The 220 track first and the time after (player mockup, 03/10).
      float pr = c->progresso < 0.0f ? 0.0f : c->progresso > 1.0f ? 1.0f : c->progresso;
      GfxRect tr = { cx, sy + (float)t.h * 0.5f - 2.0f, 220.0f, 4.0f };
      if (ajustes_vidro()) gfx_vidro_chip(tr, 0.5f, 0.55f, a);
      else gfx_cor(tr, 0.5f, 1.0f, 1.0f, 1.0f, 0.16f * a);
      // Casa (2026-12-12): watched time is the same red everywhere in this layout (mini PiP, cards).
      if (ajustes_home_nuviofy()) { cr = 0xE5 / 255.0f; cg = 0x09 / 255.0f; cb = 0x14 / 255.0f; }
      if (tr.w * pr > 4.0f) gfx_cor((GfxRect){ tr.x, tr.y, tr.w * pr, 4.0f }, 0.5f, cr, cg, cb, a);
      txt_desenhar_alpha(t, cx + 220.0f + 14.0f, sy, a);
    } }
  if (c->sinopse[0]) {
    int linhas = (int)((sy - 12.0f - y) / 30.0f);
    if (linhas > 3) linhas = 3;
    if (linhas >= 1)
      sinopse_bloco_corta(TXT_CAPTION, c->sinopse, 176, 180, 190, cx, y, cw, 30.0f, a, linhas);
  }
  // Buttons. The pointer: the whole background closes, the modal absorbs, each button takes focus.
  if (a > 0.3f) {
    ponteiro_camada();
    ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, pontFora, 0, 0);
    ponteiro_alvo(m.x, m.y, m.w, m.h, NULL, NULL, 0, 0);
  }
  { float x = ax;
    for (i = 0; i < nBotoes(); i++) {
      const char *rot = rotuloBotao(i), *ic = iconeBotao(i);
      float w = plrui_botao_largura(rot, ic);
      GfxRect r = { x, by, w, BOTAO_H_SECUNDARIO };
      // THE ISLAND BUTTON of Glass UI (plrui_botao): white 8% at rest (solid #24262C), full focus in the accent
      // with the light, no ring.
      plrui_botao(x, by + (BOTAO_H_SECUNDARIO - 60.0f) * 0.5f, rot, ic, modalFocoA[i], a);
      if (a > 0.3f) ponteiro_alvo(r.x, r.y, r.w, r.h, pontFoco, NULL, i, 0);
      x += w + BOTAO_GAP;
    } }
  // "Salvos ›" at the tip: the side the arrow leads to.
  { TxtLinha t = txt_linha(TXT_CAPTION2, "Salvos", 176, 180, 190, 255);
    TxtLinha v = txt_linha(TXT_CALLOUT, "›", 176, 180, 190, 255);
    float xr = m.x + m.w - MD_PAD, yc = by + BOTAO_H_SECUNDARIO * 0.5f;
    float x0 = xr - (float)v.w - 8.0f - (float)t.w;
    txt_desenhar_alpha(t, x0, yc - (float)t.h * 0.5f, a * 0.9f);
    txt_desenhar_alpha(v, xr - (float)v.w, yc - (float)v.h * 0.5f - 2.0f, a * 0.9f);
    if (a > 0.3f) ponteiro_alvo(x0 - 10.0f, by, xr - x0 + 20.0f, BOTAO_H_SECUNDARIO, NULL, pontSalvos, 0, 0); }
}

// --- minimize to the island ----------------------------------------------------------
// Owner request (02/10): "quando sair do filme, minimizasse para a ilha do relogio e voltasse para a home"
// (when leaving the movie, minimize it to the clock island and go back to the home screen). The video plane
// is hardware and cannot be read back (LG), so the transition uses the modal's art (the episode still or the
// title background): it starts at full screen and shrinks on a 560 ms spring (ilha_voo.h) to the exact
// rectangle of the pill's mini cover, where it swaps to the poster the cover shows. The home screen appears
// behind it with the black veil fading out.
//
// COST: the art (1 quad), the poster at the end (1 quad, only at the crossover), a shadow the size of it and
// the veil in up to 4 bands AROUND the art, never underneath it, so in pixels there is no extra full screen
// on top of the home screen.
int ilha_minimizar(const char *fundoReserva) {
  const IlhaCartao *c = &cartoes[ILHA_VIVO];
  // relogioQuer is still the one from the last drawn frame (the page's, before the player): what counts is the
  // next one, checked in ilha_desenhar.
  if (!temCartao[ILHA_VIVO] || (!pipModo() && !ajustes_relogio_ligado())) return 0;
  altBase = SDL_GetTicks();
  if (anim_politica_reduzida || ajustes_animacoes_reduzidas()) { voo = 0; return 1; }
  snprintf(vooArte, sizeof vooArte, "%s", c->arte[0] ? c->arte : fundoReserva ? fundoReserva : "");
  // The episode art may never have been decoded in this session (series opened from Continuar): the title's
  // background, which the page has just shown.
  if (vooArte[0] && !tex_obter_larg_qualquer(vooArte, 960.0f) && fundoReserva && fundoReserva[0])
    snprintf(vooArte, sizeof vooArte, "%s", fundoReserva);
  // Casa (2026-12-12): the PiP is 16:9 like the frame, so it does not turn into the poster.
  snprintf(vooCapa, sizeof vooCapa, "%s", pipModo() ? "" : c->poster);
  pipA = pipF = pipQuadroA = 0.0f;
  vooDissolve = 0;
  // vooDesde = 0: the flight clock starts at the first DRAWN frame. The last island frame was before the
  // player, and a dt of minutes would take the whole first step at once.
  voo = 1; vooT = 0.0f; vooDesde = 0; vooAlvoOk = 0; pousouEm = 0;
  printf("[ilha] minimizar: %s -> mini capa\n", c->imdb);
  return 1;
}

int ilha_minimizando(void) { return voo; }

void ilha_minimizar_dissolver(int sim) {
  if (voo) vooDissolve = sim ? 1 : 0;
  if (voo && sim) printf("[ilha] minimizar: dissolve a partir do video parado\n");
}

static void vooFim(const char *por, Uint32 agora) {
  if (!voo) return;
  voo = 0;
  altBase = agora;
  pousouEm = strcmp(por, "pousou") || pipModo() ? 0 : agora ? agora : 1;
  if (pipModo() && !strcmp(por, "pousou")) pipA = 1.0f;   // the window is already there: no fade
  printf("[ilha] minimizar: fim (%s, %u ms)\n", por, vooDesde ? (unsigned)(agora - vooDesde) : 0u);
}

static float suave01(float a, float b, float x) {
  float t = (x - a) / (b - a);
  t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
  return t * t * (3.0f - 2.0f * t);
}

// The frame rectangle at time t: size and center on the SAME fraction, in a straight line. The curve
// accelerates and decelerates without crossing the destination: size and center arrive together, with no
// large poster over the pill's text.
static GfxRect vooRect(GfxRect alvo, float t, float *f) {
  return ilha_voo_rect(alvo, t, NV_TELA_W, NV_TELA_H, f);
}

// Veil: the player's black fading out, only around the art.
static void vooVeu(GfxRect q, float a) {
  float W0 = (float)NV_TELA_W, H0 = (float)NV_TELA_H;
  float x0 = q.x < 0.0f ? 0.0f : q.x, x1 = q.x + q.w > W0 ? W0 : q.x + q.w;
  float y0 = q.y < 0.0f ? 0.0f : q.y, y1 = q.y + q.h > H0 ? H0 : q.y + q.h;
  if (a < 0.01f) return;
  if (y0 > 0.0f) gfx_cor((GfxRect){ 0, 0, W0, y0 }, 0.0f, 0, 0, 0, a);
  if (y1 < H0)   gfx_cor((GfxRect){ 0, y1, W0, H0 - y1 }, 0.0f, 0, 0, 0, a);
  if (x0 > 0.0f) gfx_cor((GfxRect){ 0, y0, x0, y1 - y0 }, 0.0f, 0, 0, 0, a);
  if (x1 < W0)   gfx_cor((GfxRect){ x1, y0, W0 - x1, y1 - y0 }, 0.0f, 0, 0, 0, a);
}

// FORCED COVER: the rectangle goes from 16:9 to the cover's proportion at the end, and GFX_CARD used to swap
// cover for contain (with gray bands) as soon as the frame strayed 25% from the art (issue #89): in the middle
// of the flight the image jumped to a band. Here it always crops; it never stretches or gets a band.
static void vooTexEm(GLuint tex, float asp, GfxRect q, float raio, float a) {
  float antes = gfx_card_forcar_cover_atual;
  gfx_tex_aspect_atual = asp;
  gfx_card_forcar_cover_atual = 1.0f;
  gfx_rect(q, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, raio, 0, 0, 0, a);
  gfx_card_forcar_cover_atual = antes;
  gfx_tex_aspect_atual = 0.0f;
}
static void vooArteEm(const char *url, GfxRect q, float raio, float a) {
  GLuint tex = url[0] ? tex_obter_larg_qualquer(url, 960.0f) : 0;
  if (a < 0.01f) return;
  if (tex) vooTexEm(tex, tex_aspecto(url), q, raio, a);
  else gfx_cor(q, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
}

// Casa (2026-12-13): beside the hero buttons, above the first row; with the focus on the rows it glides
// under the clock, away from the cards. Only its height changes: one size, one column, no resizing.
static GfxRect pipRect(void) {
  float y0 = NV_ILHA_Y / gfx_escala_txt() + NV_ILHA_H + PIP_VAO, y1 = pipBase / gfx_escala_ui() - PIP_H;
  if (y1 < y0) y1 = y0;
  return (GfxRect){ NV_TELA_W - NV_ILHA_MARGEM_D / gfx_escala_txt() - PIP_W, y0 + (y1 - y0) * pipM, PIP_W, PIP_H };
}

// phase 0 = the veil (it goes underneath the pill), 1 = the frame (on top of it).
static void desenharVoo(GfxRect pilulaFinal, int fase) {
  GfxRect q;
  float f, t = vooT, raioPx, cruza;
  if (!vooAlvoOk) {
    if (pipModo()) { pipM = pipHero ? 1.0f : 0.0f; vooAlvo = pipRect(); }
    else vooAlvo = capaNaPilula(&cartoes[ILHA_VIVO], pilulaFinal);
    vooAlvoOk = 1;
  }
  q = vooRect(vooAlvo, t, &f);
  // Veil: on the first frame it is the exact black around the video (the player's letterbox); it darkens the
  // home screen slightly and fades before the landing.
  if (fase == 0) { float v = 1.0f - suave01(0.0f, 0.7f, t); vooVeu(q, v * v); return; }
  // Corner: square on the first frame (same as the player), rounds early and settles on the cover's (6 px), in
  // pixels and never above half the height.
  raioPx = (pipModo() ? PIP_RAIO : 6.0f) * f + 30.0f * suave01(0.0f, 0.25f, f) * (1.0f - f);
  if (raioPx > q.h * 0.5f) raioPx = q.h * 0.5f;
  if (f > 0.02f)
    gfx_rect((GfxRect){ q.x - 18.0f, q.y - 8.0f, q.w + 36.0f, q.h + 40.0f }, 0, GFX_SOMBRA,
             1.0f, 0, 0, 0.5f, 0, 0, 0, 0.40f * suave01(0.0f, 0.3f, f));
  // The poster comes in while the frame takes the cover's shape: on landing it already is the poster.
  cruza = vooCapa[0] ? suave01(0.72f, 0.98f, t) : 0.0f;
  if (cruza < 0.99f) vooArteEm(vooArte, q, raioPx / q.h, 1.0f);
  if (cruza > 0.0f) vooArteEm(vooCapa, q, raioPx / q.h, cruza);
  // Last: everything already in the frame (home, veil, art) comes in at fraction `d`, and the rest is the paused
  // video on the back plane.
  if (vooDissolve && vooDesde) {
    float d = (float)(SDL_GetTicks() - vooDesde) / (float)VOO_DISSOLVE_MS;
    if (d >= 1.0f) vooDissolve = 0;
    else gfx_dissolver_tela(d * d * (3.0f - 2.0f * d));
  }
}

// --- the mini PiP ------------------------------------------------------------------
static void pipPasso(Uint32 agora, float dt, int coberto) {
  int alvo = pipCabe() && !voo && !modalAberto && !coberto;
  int seco = anim_politica_reduzida || ajustes_animacoes_reduzidas();
  if (!pipCabe()) pipFoco = pipOk = 0;
  if (pipFoco && pipOk && segurar_venceu(agora, pipOkDesde, "pip")) {
    pipOk = pipFoco = 0;
    abrirCartao(ILHA_VIVO);
    alvo = 0;
  }
  if (!alvo) pipFoco = pipOk = 0;   // covered (modal, flight): it does not come back already focused
  if (seco || pipA < 0.01f) pipM = pipHero ? 1.0f : 0.0f;   // hidden: no travel to be seen
  if (seco) { pipA = (float)alvo; pipF = (float)pipFoco; }
  else {
    pipA = anim_mola(pipA, alvo ? 1.0f : 0.0f, dt, alvo ? 9.0f : 14.0f);
    pipF = anim_mola(pipF, pipFoco ? 1.0f : 0.0f, dt, NV_MOLA_FOCO);
    pipM = anim_mola(pipM, pipHero ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  }
}

static void pipDesenhar(float dt) {
  const IlhaCartao *c = &cartoes[ILHA_VIVO];
  float a = pipA, raio, pr;
  const char *base = c->arte[0] && !tex_falhou(c->arte) ? c->arte : c->poster;
  GLuint tq;
  GfxRect r;
  if (a < 0.01f || !c->imdb[0]) return;
  r = pipRect();
  // Casa (2026-12-12): the focus is the ring and the darker veil; the window keeps its size.
  raio = PIP_RAIO / r.h;
  gfx_rect((GfxRect){ r.x - 18.0f, r.y - 8.0f, r.w + 36.0f, r.h + 40.0f }, 0, GFX_SOMBRA,
           1.0f, 0, 0, 0.5f, 0, 0, 0, 0.40f * a);
  tq = c->quadro[0] ? tex_obter_larg(c->quadro, PIP_W) : 0;
  pipQuadroA = anim_mola(pipQuadroA, tq ? 1.0f : 0.0f, dt, 10.0f);
  if (!tq || pipQuadroA < 0.99f) vooArteEm(base, r, raio, a);
  if (tq) vooTexEm(tq, tex_aspecto(c->quadro), r, raio, a * pipQuadroA);
  gfx_veu_base(r, raio, 0.40f + 0.35f * pipF, (0.55f + 0.30f * pipF) * a);
  if (pipF > 0.01f) {
    char meta[96];
    TxtLinha t, m;
    float ty = r.y + r.h - 24.0f, ta = a * pipF, d = 52.0f;
    metaCartao(c, ILHA_VIVO, meta, sizeof meta);
    t = txt_linha_corta(TXT_ILHA_FORTE, c->titulo, 240, 242, 246, 255, r.w - 32.0f);
    m = txt_linha_corta(TXT_CAPTION2, meta, 205, 208, 216, 255, r.w - 32.0f);
    txt_desenhar_alpha(m, r.x + 16.0f, ty - (float)m.h, ta);
    txt_desenhar_alpha(t, r.x + 16.0f, ty - (float)m.h - (float)t.h - 2.0f, ta);
    gfx_cor((GfxRect){ r.x + (r.w - d) * 0.5f, r.y + 24.0f, d, d }, 0.5f, 0, 0, 0, 0.55f * ta);
    gfx_icone((GfxRect){ r.x + (r.w - 24.0f) * 0.5f + 1.0f, r.y + 24.0f + (d - 24.0f) * 0.5f, 24.0f, 24.0f }, "play", 1, 1, 1, ta);
  }
  // Same bar as the Continue watching cards (continuar.c).
  pr = c->progresso < 0.0f ? 0.0f : c->progresso > 1.0f ? 1.0f : c->progresso;
  { GfxRect b = { r.x + 16.0f, r.y + r.h - 16.0f, r.w - 32.0f, 4.0f };
    gfx_cor(b, 0.5f, 1, 1, 1, 0.30f * a);
    b.w *= pr;
    if (b.w > 4.0f) gfx_cor(b, 0.5f, 0xE5 / 255.0f, 0x09 / 255.0f, 0x14 / 255.0f, a); }
  if (pipF > 0.01f) gfx_anel_fora(r, raio, 3.0f, 3.0f, 1, 1, 1, pipF * a);
}

static void vooPasso(Uint32 agora) {
  if (!voo) return;
  if (!vooDesde) { vooDesde = agora ? agora : 1; return; }
  vooT = ilha_voo_fracao(agora - vooDesde);
  if (vooT >= 1.0f) vooFim("pousou", agora);
}

#define BAN_BAR_PAD 14.0f
#define BAN_BAR_W    4.0f
#define BAN_BAR_X   12.0f
// The cover of ilha_salvar flying to the warning icon. The flight clock starts at the first DRAWN frame with
// the warning on the pill (as with minimize), and the cover dissolves into the icon over the last 30% while it
// appears underneath.
static void salvarVoo(Uint32 agora, GfxRect br) {
  LinhasAviso L;
  float cw, pw, f, raioPx;
  GfxRect pf, alvo, q;
  if (svooQuer && banMostra == M_AVISO && !strcmp(mostraA.chave, SALVAR_CHAVE)) {
    svooQuer = 0; svoo = 1; svooT = 0.0f; svooDesde = 0; svooIconeA = 0.0f;
  }
  if (!svoo) { svooIconeA = 1.0f; return; }
  if (banMostra != M_AVISO || strcmp(mostraA.chave, SALVAR_CHAVE)) { svoo = 0; svooIconeA = 1.0f; return; }
  if (!svooDesde) svooDesde = agora ? agora : 1;
  svooT = ilha_voo_fracao(agora - svooDesde);
  cw = larguraAviso(&mostraA, 0, &L);
  pw = br.w > BAN_BAR_PAD ? br.w - BAN_BAR_PAD : PAD_E + PAD_D + cw;
  pf = (GfxRect){ br.x + BAN_BAR_PAD, br.y, pw, br.h > 1.0f ? br.h : NV_ILHA_H_ABERTA };
  alvo = (GfxRect){ pf.x + (pf.w - cw) * 0.5f, pf.y + pf.h * 0.5f - ICONE * 0.5f, ICONE, ICONE };
  q = ilha_voo_rect_de(svooDe, svooDe.w / svooDe.h, alvo, svooT, &f);
  svooIconeA = suave01(0.70f, 1.0f, svooT);
  raioPx = 12.0f + (ICONE * 0.25f - 12.0f) * f;
  if (svooT < 1.0f) {
    // Short drop shadow, so the cover separates from the screen underneath.
    gfx_rect((GfxRect){ q.x - 10.0f, q.y - 2.0f, q.w + 20.0f, q.h + 22.0f }, 0, GFX_SOMBRA,
             1.0f, 0, 0, 0.5f, 0, 0, 0, 0.30f * (1.0f - svooIconeA));
    vooArteEm(svooPoster, q, raioPx / (q.h > 1.0f ? q.h : 1.0f), 1.0f - svooIconeA);
  }
  if (svooT >= 1.0f) { svoo = 0; svooIconeA = 1.0f; pousouEm = agora ? agora : 1; }
}

static void ilha_desenharCorpo_(Uint32 agora);
// Enlarged layer (escala.h): the body draws on the virtual screen.
void ilha_corpo(float w, float h, IlhaCorpo corpo, void *u) {
  corpoPed = 1; corpoW = w; corpoH = h; corpoFn = corpo; corpoU = u; corpoSemSombra = 0;
  if (modalAberto) ilha_modal_fechar(1);
}
float ilha_corpo_t(void) { return corpoT; }
void ilha_corpo_sem_sombra(void) { corpoSemSombra = 1; }

// The hour of the pill at rest, at its exact place: with the body open and the pill showing something else
// (warning, card), it is the one that stays in the header.
static void horaNoLugar(float x, int dir, float y, float a) {
  TxtLinha t1, t2;
  float w = PAD_E + PAD_D + larguraConteudo(M_RELOGIO, &t1, &t2);
  GfxRect r = { dir ? x - w : x, y, w, NV_ILHA_H };
  if (a < 0.01f) return;
  txt_desenhar_alpha(t1, r.x + (r.w - (w - PAD_E - PAD_D)) * 0.5f, r.y + (r.h - (float)t1.h) * 0.5f, a);
}

static void desenharBanner(Uint32 agora, float dt, int modalBanner, int coberto) {
  int banAlvo = temCur ? M_AVISO : atividadeViva(agora) ? M_ATIVIDADE : M_RELOGIO;
  int vis = banAlvo != M_RELOGIO || (modalBanner && (modalAberto || modalT > 0.01f));
  int trocando = 0;
  float alvoW = 0.0f, alvoH = NV_ILHA_H_ABERTA, bx, maxW;
  TxtLinha t1, t2;

  if (banMostra < 0) { banMostra = banAlvo; banConteudoA = 0.0f; }
  { const char *ch = banAlvo == M_AVISO ? cur.chave : banAlvo == M_ATIVIDADE ? "atv" : "";
    trocando = banMostra != banAlvo || strcmp(banMostraChave, ch);
    if (trocando) {
      banConteudoA = ajustes_animacoes_reduzidas() ? 0.0f : anim_mola(banConteudoA, 0.0f, dt, 26.0f);
      if (banConteudoA < 0.06f) {
        banMostra = banAlvo; banConteudoA = 0.0f;
        snprintf(banMostraChave, sizeof banMostraChave, "%s", ch);
        if (banAlvo == M_AVISO) mostraA = cur;
      }
    } else if (banAlvo == M_AVISO) mostraA = cur;
  }

  if (banAlvo == M_AVISO && avisoV2(&cur)) alvoH = V2_AV_H;
  else if (banAlvo == M_ATIVIDADE && atvV2) alvoH = V2_ATV_H;
  if (banAlvo == M_AVISO) { LinhasAviso L; alvoW = BAN_BAR_PAD + PAD_E + PAD_D + larguraAviso(&cur, esperando(), &L); }
  else if (banAlvo == M_ATIVIDADE) alvoW = BAN_BAR_PAD + PAD_E + PAD_D + larguraConteudo(M_ATIVIDADE, &t1, &t2);
  else alvoW = NV_ILHA_H_ABERTA;
  bx = NV_ILHA_MARGEM_D / gfx_escala_txt();
  maxW = NV_TELA_W - bx * 2.0f;
  if (alvoW > maxW) alvoW = maxW;
  if (!vis) alvoW = alvoH = NV_ILHA_H * 0.6f;
  if (banW <= 0.0f) { banW = NV_ILHA_H * 0.6f; banH = banW; }
  banW = molaIlha(&banVw, banW, alvoW, dt);
  banH = molaIlha(&banVh, banH, alvoH, dt);
  banA = anim_mola(banA, vis ? 1.0f : 0.0f, dt, vis ? 9.0f : 12.0f);
  if (banMostra == banAlvo && vis && !trocando) {
    float perto = fabsf(banW - alvoW) < 0.18f * alvoW ? 1.0f : 0.0f;
    banConteudoA = anim_mola(banConteudoA, perto, dt, 10.0f);
  }
  if (banA < 0.01f) {
    if (!vis) { banMostra = banAlvo; banConteudoA = 0.0f; banW = banH = NV_ILHA_H * 0.6f; banVw = banVh = 0.0f; }
    return;
  }
  { float w = banW < banH ? banH : banW, h = banH < 8.0f ? 8.0f : banH;
    float by = NV_TELA_H - 40.0f / gfx_escala_txt() - h;
    // Casa (2026-12-12): bottom RIGHT, growing to the left (owner's request).
    GfxRect r = { NV_TELA_W - bx - w, by, w, h }, R = r;
    float raio = 18.0f / h, cr, cg, cb, fundo = 0.84f, solido = 0.90f, aPil = 1.0f, aMod = 0.0f;
    if (modalBanner && modalT > 0.0f) {
      GfxRect M = modalAlvo(r, 1);
      float t = modalT > 1.06f ? 1.06f : modalT, tr = t > 1.0f ? 1.0f : t, rpx;
      R.x = r.x + (M.x - r.x) * t; R.y = r.y + (M.y - r.y) * t;
      R.w = r.w + (M.w - r.w) * t; R.h = r.h + (M.h - r.h) * t;
      rpx = 18.0f + (MD_RAIO - 18.0f) * tr;
      raio = rpx / (R.h > 1.0f ? R.h : 1.0f);
      fundo = 0.84f + 0.04f * tr;
      solido = 0.90f + 0.04f * tr;
      aPil = 1.0f - modalT * 3.0f; if (aPil < 0.0f) aPil = 0.0f;
      aMod = (modalT - 0.55f) / 0.40f; aMod = aMod < 0.0f ? 0.0f : aMod > 1.0f ? 1.0f : aMod;
      if (anim_politica_reduzida || ajustes_animacoes_reduzidas()) { aPil = modalAberto ? 0.0f : 1.0f; aMod = modalAberto ? 1.0f : 0.0f; }
    }
    if (coberto) return;
    if (modalBanner && modalT > 0.0f) {
      float k = modalT > 1.0f ? 1.0f : modalT;
      gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, (ajustes_vidro() ? 0.40f : 0.42f) * k * banA);
    }
    { float k = modalBanner && modalT > 0.0f ? (modalT > 1.0f ? 1.0f : modalT) : 0.0f;
      gfx_rect((GfxRect){ R.x - 16.0f - 24.0f * k, R.y - 6.0f - 10.0f * k,
                          R.w + 32.0f + 48.0f * k, R.h + 34.0f + 50.0f * k }, 0, GFX_SOMBRA,
               1.0f, 0, 0, 0.5f, 0, 0, 0, (0.34f + 0.16f * k) * banA); }
    // Casa (2026-12-12): the card grown over the Home let the bar and the synopsis behind it be
    // read through the glass; a dark base under it keeps only the colours.
    if (ajustes_vidro() && modalBanner && modalT > 0.0f)
      gfx_cor(R, raio, 0.055f, 0.057f, 0.068f, 0.55f * (modalT > 1.0f ? 1.0f : modalT) * banA);
    if (ajustes_vidro()) gfx_vidro_material(R, raio, fundo, banA);
    else {
      gfx_cor(R, raio, 0.075f, 0.078f, 0.092f, solido * banA);
      gfx_anel(R, raio, 1.5f, 1.0f, 1.0f, 1.0f, 0.09f * banA);
    }
    if (banMostra == M_AVISO && mostraA.tipo != ILHA_INFO) corDoTipo(mostraA.tipo, &cr, &cg, &cb);
    else ajustes_acento(&cr, &cg, &cb);
    gfx_luz_canto(R, raio, R.w * 0.2f, R.h * 0.5f, R.w * 0.7f, cr, cg, cb, 0.12f * banA);
    gfx_recorte(R.x + 4.0f, R.y, R.w - 8.0f, R.h);
    if (aPil > 0.0f && (banMostra == M_AVISO || banMostra == M_ATIVIDADE)) {
      GfxRect rc = { r.x + BAN_BAR_PAD, r.y, r.w - BAN_BAR_PAD, r.h };
      gfx_cor((GfxRect){ r.x + BAN_BAR_X, r.y + 12.0f, BAN_BAR_W, r.h - 24.0f }, 0.5f, cr, cg, cb, banA * aPil);
      desenharConteudo(banMostra, rc, banA * banConteudoA * aPil, agora);
    }
    if (modalBanner && aMod > 0.0f && modalT > 0.0f) desenharModal(modalAlvo(r, 1), banA * aMod);
    gfx_sem_recorte();
    if ((!modalBanner || modalT <= 0.0f) && corpoT <= 0.0f && banA > 0.5f &&
        ((banMostra == M_AVISO && temCur && (cur.temModal || cur.cartao || cur.acao || cur.tecla)) ||
         (banMostra == M_ATIVIDADE && ilha_atividade_expansivel())))
      ponteiro_alvo(r.x, r.y, r.w, r.h, NULL, pontBanner, 0, 0);
    salvarVoo(agora, (GfxRect){ NV_TELA_W - bx - alvoW, by, alvoW, alvoH }); }
}

void ilha_desenhar(Uint32 agora) {
  ESCALA_INI();
  ilha_desenharCorpo_(agora);
  ESCALA_FIM();
}
static void ilha_desenharCorpo_(Uint32 agora) {
  float dt = ultQuadro ? (float)(agora - ultQuadro) / 1000.0f : 1.0f / 60.0f;
  int alvo, vis, dir, trocando = 0, modalBanner, estCoberta;
  float alvoW, alvoH, x, y;
  TxtLinha t1, t2;
  GfxRect vooPf;
  Uint32 antes = ultQuadro;
  ultQuadro = agora;
  if (dt > 0.1f) dt = 0.1f;
  estCoberta = coberta; coberta = 0;
  operaEspacoMedir();   // Casa (2026-12-18)

  // An expired warning leaves; its deadline only starts counting when it appears.
  if (estCoberta) coberta = 1;
  vezNaTela(agora, antes);
  coberta = 0;
  if (temCur && curAte && !estCoberta && (Sint32)(agora - curAte) >= 0) {
    proximo();
    if (estCoberta) coberta = 1;
    vezNaTela(agora, antes);
    coberta = 0;
  }
  // A warning that requested `abrir`: the pill grows into the modal on the first frame.
  if (temCur && cur.abrir && curAte) { cur.abrir = 0; abrirDoAviso(); }
  atualizarHora();

  cartaoVez = cartaoDaVez(agora);
  // IN FLIGHT the card is the one from the session that just left; if it is gone, the pill left the screen or the
  // modal opened on top, and the flight ends abruptly.
  if (voo) {
    if (!temCartao[ILHA_VIVO]) vooFim("cartao", agora);
    else if (!(pipModo() ? pipQuer : relogioQuer) && vooDesde && agora - vooDesde > 200u) vooFim("relogio", agora);
    else if (modalAberto) vooFim("modal", agora);
    else if (!pipModo()) cartaoVez = ILHA_VIVO;
  }
  // THE CARD MODAL ONLY EXISTS WITH THE CLOCK ON SCREEN. If it left (the detail opened through "Retomar", another
  // layer came in): it disappears abruptly, without collapsing over it. The WARNING one does not depend on the
  // clock: the warning that opened it appears on any screen outside the player, and its modal too.
  if (!relogioQuer && !(pipQuer && pipModo()) && !modalAviso && !modalAtividade && (modalAberto || modalT > 0.0f)) ilha_modal_fechar(1);
  if (modalAviso && modalAberto && !modalAvisoMedido) {
    // A line that the frame's text budget refused measures 0: it is measured again on the next frame, otherwise the
    // modal would be born short forever.
    int antes = txt_pendentes;
    modalAvisoH = layoutModalAviso((GfxRect){ 0, 0, telefoneui_largura(modalM.cabecalho ? MC_W : MD_W, NV_TELA_W, 40), MD_H }, 0.0f, 0);
    modalAvisoMedido = txt_pendentes == antes;
  }
  modalBanner = modalAviso || modalAtividade;
  alvo = (relogioQuer && cartaoVez >= 0) ? M_CARTAO : M_RELOGIO;
  // Casa (2026-12-14): the Home loading greeting takes the idle clock (never a card, the modal or the flight).
  if (alvo == M_RELOGIO && ajustes_home_nuviofy() && saudViva(agora) && !modalAberto && modalT <= 0.0f && !voo &&
      !corpoPed && corpoT <= 0.0f)
    alvo = M_SAUDA;
  // THE BODY (ilha_corpo): the modal's spring; light effects without bounce and shorter, minimums go straight to
  // the target.
  { int quer = corpoPed;
    float alvoC = quer ? 1.0f : 0.0f;
    corpoPed = 0;
    if (gfx_efeitos_minimos()) { corpoT = alvoC; corpoV = 0.0f; }
    else if (gfx_efeitos_leves()) corpoT = molaIlhaWZ(&corpoV, corpoT, alvoC, dt, MODAL_MOLA_W * 1.5f, 1.0f);
    else corpoT = molaIlhaWZ(&corpoV, corpoT, alvoC, dt, MODAL_MOLA_W, MODAL_MOLA_Z);
    if (!quer && corpoT < 0.01f) { corpoT = 0.0f; corpoV = 0.0f; }
    // THE REQUESTED SIZE CHANGES with the panel open (button added or removed, the editing): it moves on the pill's
    // spring instead of jumping. When born, it is already the target.
    if (corpoT <= 0.0f || corpoWa <= 0.0f || gfx_efeitos_minimos()) {
      corpoWa = corpoW; corpoHa = corpoH; corpoVw = corpoVh = 0.0f;
    } else {
      corpoWa = molaIlha(&corpoVw, corpoWa, corpoW, dt);
      corpoHa = molaIlha(&corpoVh, corpoHa, corpoH, dt);
    } }
  vis = relogioQuer || central_segurar_progresso(agora) > 0.0f ||
        (!modalBanner && (modalAberto || modalT > 0.01f)) || corpoT > 0.0f;
  // THE METER ONLY TAKES THE FREE island: with a warning, activity, modal, flight or the TRAILER playing (home
  // feature, title page; owner on S18, 2.0.6) it leaves (the landing and the warnings never wait for it) and comes
  // back later.
  { int ds = desempenho_forma(), livre = !modalAberto && modalT <= 0.0f && !voo && !trailer_tocando();
    dsVez = alvo == M_RELOGIO && livre ? ds : DS_DESLIGADO;
    dsCartao = alvo == M_CARTAO && livre && ds != DS_DESLIGADO; }
  // What is drawn only changes when the old content has already faded: the pill changes shape with the old text
  // leaving, and the new one comes in with it, near its final size. The swap never happens with the full text on
  // screen.
  if (mostra < 0) { mostra = alvo; conteudoA = 0.0f; dsMostra = dsVez; }
  { static const char *const CH_DS[4] = { "", "ds1", "ds2", "ds3" };
    const char *ch = alvo == M_CARTAO ? cartoes[cartaoVez].chave : alvo == M_SAUDA ? "sauda" : CH_DS[dsVez & 3];
    trocando = mostra != alvo || strcmp(mostraChave, ch);
    // IN FLIGHT the pill is already open with the card waiting for the frame (player mockup, "saida-voo"): the
    // content change does not wait for the fade.
    if (trocando && voo && alvo == M_CARTAO) {
      mostra = alvo; conteudoA = 1.0f; trocando = 0;
      snprintf(mostraChave, sizeof mostraChave, "%s", ch);
      mostraC = cartoes[cartaoVez]; mostraQual = cartaoVez;
    }
    if (trocando) {
      conteudoA = ajustes_animacoes_reduzidas() ? 0.0f : anim_mola(conteudoA, 0.0f, dt, 26.0f);
      if (conteudoA < 0.06f) {
        mostra = alvo; conteudoA = 0.0f; dsMostra = dsVez;
        snprintf(mostraChave, sizeof mostraChave, "%s", ch);
        if (alvo == M_CARTAO) { mostraC = cartoes[cartaoVez]; mostraQual = cartaoVez; }
      }
    } else if (alvo == M_CARTAO) mostraC = cartoes[cartaoVez];   // tempo e barra ao vivo
  }

  alvoH = alvo == M_RELOGIO || alvo == M_SAUDA ? NV_ILHA_H : NV_ILHA_H_ABERTA;
  if (alvo == M_CARTAO) { LinhasCartao L; alvoW = PAD_E + PAD_D + larguraCartao(&cartoes[cartaoVez], cartaoVez, &L); }
  else alvoW = PAD_E + PAD_D + larguraConteudo(alvo, &t1, &t2);
  if (alvo == M_RELOGIO && dsVez != DS_DESLIGADO) {
    float bw, bh;
    desempenho_corpo_tam(dsVez, &bw, &bh);
    alvoW += desempenho_linha_w(dsVez);
    if (dsVez == DS_GRANDE) alvoW = 28.0f * 2.0f + (float)t1.w + desempenho_linha_w(dsVez);
    if (bw > alvoW) alvoW = bw;
    if (bh > 0.0f) alvoH = NV_ILHA_H + bh;
  }
  // When disappearing, it shrinks to a drop before fading out (and is born from one).
  if (!vis) alvoW = alvoH = NV_ILHA_H * 0.6f;
  if (W <= 0.0f) { W = NV_ILHA_H * 0.6f; H = W; }
  W = molaIlha(&vW, W, alvoW, dt);
  H = molaIlha(&vH, H, alvoH, dt);
  A = anim_mola(A, vis ? 1.0f : 0.0f, dt, vis ? 9.0f : 12.0f);
  // SWITCHING FROM WARNING TO WARNING (same mode, another key) the old text has to fade out completely before the
  // new one comes in. Without `trocando`, the two springs pulled conteudoA to opposite sides as soon as the shape
  // got close to the new width, and it stopped at ~0.4 with the OLD warning half faded on the new one's pill (seen
  // in the error that jumps the queue, 02/10).
  if (mostra == alvo && vis && !trocando) {
    float perto = fabsf(W - alvoW) < 0.18f * alvoW ? 1.0f : 0.0f;
    conteudoA = anim_mola(conteudoA, perto, dt, 10.0f);
  }
  modalT = molaIlhaWZ(&modalV, modalT, modalAberto ? 1.0f : 0.0f, dt, MODAL_MOLA_W, MODAL_MOLA_Z);
  if (!modalAberto && modalT < 0.01f) { modalT = 0.0f; modalV = 0.0f; }
  for (int i = 0; i < ILHA_MODAL_BOTOES; i++)
    modalFocoA[i] = anim_mola(modalFocoA[i], modalAberto && i == modalFoco ? 1.0f : 0.0f, dt, NV_MOLA_FOCO);
  // POSITION, at one point only (ilha_ancorar or the default, which is the right side).
  if (ancDef) { x = ancX; y = ancY; dir = ancDir; }
  else { x = NV_TELA_W - NV_ILHA_MARGEM_D / gfx_escala_txt(); y = NV_ILHA_Y / gfx_escala_txt(); dir = 1; }
  // Whoever anchors at another x (tests) slides instead of jumping; a side change or an island turned off settles
  // abruptly.
  { static float xSuave; static int xDir = -1;
    if (dir != xDir || A < 0.01f || fabsf(xSuave - x) < 0.5f) { xSuave = x; xDir = dir; }
    else { xSuave = anim_mola(xSuave, x, dt, NV_MOLA_TELA); x = xSuave; } }
  // Casa (2026-12-18): OPERA. The clock sits right next to the top pill (Debrid Stream's layout), so a wide state
  // (the loading greeting, a premiere or friend card) grown leftwards from the corner covered the end of the pill
  // ("Looking for the remote…" on the TV). While one is the target or still on screen, the island opens to the left
  // of the pill, from a fixed gap, and the pill never moves (operaEspaco cuts its text to the room up to the
  // profile circle). It jumps there instead of sliding (it would cross the pill); the content swap already fades.
  // It goes back to the corner only once the clock is the content again AND the shape has shrunk to the clock's
  // width, so the wide pill never sits over the menu. The modal and the body grow from the corner as before: on
  // opening, the island goes back there and they cover the bar anyway. If the bar hides meanwhile, the last
  // anchor is kept.
  { static int opLado; static float opX;
    int largo = alvo != M_RELOGIO || mostra != M_RELOGIO;
    float bx;
    // Casa (2026-12-19): off. The island stays in its corner and operaEspaco keeps a wide state clear of the
    // centred pill (owner: "why did the clock bubble end up on the left?"). Kept for a pill that goes back left.
    if (0 && ajustes_home_opera() && dir && !modalAberto && modalT <= 0.01f && corpoT <= 0.0f) {
      if (menu_topo_esquerda(&bx, NULL) && (largo || opLado)) { opX = bx; opLado = 1; }
      if (opLado && !largo && W <= alvoW + 4.0f) opLado = 0;
      if (opLado) x = (opX - NV_OPERA_ILHA_VAO * gfx_escala_ui_base()) / gfx_escala();
    } else opLado = 0; }

  // The flight target is the SETTLED pill (the shape's spring is faster than the flight's: when the frame lands,
  // the pill is already there).
  { LinhasCartao Lv;
    float pw = voo && !pipModo() ? PAD_E + PAD_D + larguraCartao(&cartoes[ILHA_VIVO], ILHA_VIVO, &Lv) : alvoW;
    GfxRect pf = { dir ? x - pw : x, y, pw, NV_ILHA_H_ABERTA };
    vooPasso(agora);
    pipPasso(agora, dt, estCoberta);
    if (A < 0.01f) {
      if (!vis) { mostra = alvo; dsMostra = dsVez; conteudoA = 0.0f; W = H = NV_ILHA_H * 0.6f; vW = vH = 0.0f; }
      ancDef = 0; ultRectOk = 0;
      if (voo) { desenharVoo(pf, 0); desenharVoo(pf, 1); }
      pipDesenhar(dt);
      desenharBanner(agora, dt, modalBanner, estCoberta);
      return;
    }
    if (voo) desenharVoo(pf, 0);
    pipDesenhar(dt);   // under the pill, its modal and the notices
    vooPf = pf; }
  ancDef = 0;
  { float w = W < H ? H : W, h = H < 8.0f ? 8.0f : H;
    GfxRect r = { dir ? x - w : x, y, w, h }, R = r;
    float raio = 0.5f, fundo = 0.80f, solido = 0.86f, aPil = 1.0f, aMod = 0.0f, aHora = 0.0f;
    int repouso;
    // Grown by the meter (Menor/Grande), the radius stops at 32 px: the pill becomes a card with rounded corners,
    // not a capsule.
    if (h > NV_ILHA_H_ABERTA) raio = 32.0f / h;
    // THE MODAL IS THE SAME PILL GROWN: a single rectangle going from the shape of the pill to that of the modal on
    // the underdamped spring (the bounce is the "jump" of the Dynamic Island), with the radius in pixels going from
    // half the height to MD_RAIO. The pill's text fades out at the start, the modal's comes in at the end. They are
    // the same quads as the pill with another size: no full-screen layer.
    if (!modalBanner && modalT > 0.0f) {
      GfxRect M = modalAlvo(r, dir);
      float t = modalT > 1.06f ? 1.06f : modalT, tr = t > 1.0f ? 1.0f : t, rpx;
      R.x = r.x + (M.x - r.x) * t; R.y = r.y + (M.y - r.y) * t;
      R.w = r.w + (M.w - r.w) * t; R.h = r.h + (M.h - r.h) * t;
      rpx = r.h * 0.5f + (MD_RAIO - r.h * 0.5f) * tr;
      // The radius is a fraction of the rectangle's HEIGHT (the SDF in gfx.c measures by it).
      raio = rpx / (R.h > 1.0f ? R.h : 1.0f);
      fundo = 0.80f + 0.08f * tr;
      solido = 0.86f + 0.08f * tr;
      aPil = 1.0f - modalT * 3.0f; if (aPil < 0.0f) aPil = 0.0f;
      aMod = (modalT - 0.55f) / 0.40f; aMod = aMod < 0.0f ? 0.0f : aMod > 1.0f ? 1.0f : aMod;
      if (anim_politica_reduzida || ajustes_animacoes_reduzidas()) { aPil = modalAberto ? 0.0f : 1.0f; aMod = modalAberto ? 1.0f : 0.0f; }
    }
    // THE BODY IS THE SAME PILL STRETCHED, like the modal: a single rectangle, from the pill to the panel anchored to
    // its corner. The hour (clock alone) does not fade: it stays where it is and becomes the header; the rest of the
    // pill leaves at the start and the body comes in when the shape is already close to the end.
    else if (corpoT > 0.0f && corpoFn) {
      int soHora = mostra == M_RELOGIO && dsMostra == DS_DESLIGADO;
      float k3 = (corpoT - 0.08f) * 5.0f;
      GfxRect C = { dir ? x - corpoWa : x, y, corpoWa, corpoHa };
      float t = corpoT > 1.06f ? 1.06f : corpoT, tr = t > 1.0f ? 1.0f : t, rpx;
      R.x = r.x + (C.x - r.x) * t; R.y = r.y + (C.y - r.y) * t;
      R.w = r.w + (C.w - r.w) * t; R.h = r.h + (C.h - r.h) * t;
      rpx = r.h * 0.5f + (MD_RAIO - r.h * 0.5f) * tr;
      raio = rpx / (R.h > 1.0f ? R.h : 1.0f);
      fundo = 0.80f + 0.08f * tr;
      solido = 0.86f + 0.08f * tr;
      // The hour is now drawn by horaNoLugar (at the same point): the pill's one leaves, the other keeps the alpha it
      // had, without flickering.
      k3 = k3 < 0.0f ? 0.0f : k3 > 1.0f ? 1.0f : k3;
      aPil = soHora ? 0.0f : 1.0f - corpoT * 10.0f;
      if (aPil < 0.0f) aPil = 0.0f;
      aHora = soHora && conteudoA > k3 ? conteudoA : k3;
      // The panel is much bigger than the modal: the content only comes in with the shape almost settled, otherwise it
      // would appear cut off by the edge that is still growing.
      aMod = (corpoT - 0.78f) / 0.20f; aMod = aMod < 0.0f ? 0.0f : aMod > 1.0f ? 1.0f : aMod;
      if (anim_politica_reduzida || ajustes_animacoes_reduzidas() || gfx_efeitos_minimos())
        aMod = corpoT >= 0.5f ? 1.0f : 0.0f;
    }
    // THE PILL RECEIVES THE FRAME: after landing it grows ~6% and settles (ilha_voo_pulso), around its own center. Only
    // the glass; the content stays where it was, so the text does not shake.
    if (pousouEm && (modalBanner || modalT <= 0.0f) && !anim_politica_reduzida && !ajustes_animacoes_reduzidas()) {
      unsigned d = agora - pousouEm;
      float k = ilha_voo_pulso(d);
      if (d >= NV_ILHA_PULSO_MS) pousouEm = 0;
      else { float cx = R.x + R.w * 0.5f, cy = R.y + R.h * 0.5f;
             R.w *= k; R.h *= k; R.x = cx - R.w * 0.5f; R.y = cy - R.h * 0.5f; }
    }
    ultRect = R; ultRectOk = 1;
    repouso = (modalBanner || modalT <= 0.0f) && corpoT <= 0.0f;
    if (!estCoberta) {
    // THE MODAL DARKENS THE SCREEN BEHIND IT (mockup veil, 40% / solid 42%): the grown island is the thing in front,
    // the home screen stays behind.
    if ((!modalBanner && modalT > 0.0f) || corpoT > 0.0f) {
      float k = (!modalBanner ? modalT : 0.0f) > corpoT ? modalT : corpoT;
      if (k > 1.0f) k = 1.0f;
      gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, (ajustes_vidro() ? 0.40f : 0.42f) * k * A);
    }
    // Casa (2026-12-14): the bubble is only for the bare hour; with the performance meter on, the island
    // is a taller card laid out for the full rectangle.
    int soHoraNv = repouso && ajustes_home_nuviofy() && mostra == M_RELOGIO && !voo && dsMostra == DS_DESLIGADO;
    // Casa (2026-12-14): RM is the rectangle of the material; the content keeps using R.
    GfxRect RM = R;
    float bk = bolhaRecuo(soHoraNv, dt);
    {
      RM.x += BOLHA_REC_X * bk; RM.w -= 2.0f * BOLHA_REC_X * bk;
      RM.y += BOLHA_REC_Y * bk; RM.h -= 2.0f * BOLHA_REC_Y * bk;
      if (RM.h > 1.0f && bk > 0.0f) raio = (raio * R.h > RM.h * 0.5f ? RM.h * 0.5f : raio * R.h) / RM.h; }
    // Short drop shadow: it separates the pill from light art without turning into a halo. In the modal it grows
    // together (and is the modal's size + margin, never the screen).
    { float k = (!modalBanner ? modalT : 0.0f) > corpoT ? modalT : corpoT;
      k = k > 1.0f ? 1.0f : k < 0.0f ? 0.0f : k;
      // Casa (2026-12-14): the bubble gets a lighter shadow than the full pill.
      if (!(corpoSemSombra && corpoT > 0.0f)) gfx_rect((GfxRect){ RM.x - 16.0f - 24.0f * k, RM.y - 6.0f - 10.0f * k,
                          RM.w + 32.0f + 48.0f * k, RM.h + 34.0f + 50.0f * k }, 0, GFX_SOMBRA,
               1.0f, 0, 0, 0.5f, 0, 0, 0, (0.34f + 0.16f * k - 0.12f * bk) * A); }
    // At rest (no modal, no body) the island is the A27 top chrome: the same
    // material and tint as the bar and the avatar chip (gfx_chrome). In Nuviofy it is the same glass,
    // on the smaller rectangle.
    if (repouso) gfx_chrome(RM, raio, A);
    else if (ajustes_vidro()) {
      float k = (!modalBanner ? modalT : 0.0f) > corpoT ? modalT : corpoT;
      gfx_cor(RM, raio, 0.055f, 0.057f, 0.068f, 0.55f * (k > 1.0f ? 1.0f : k) * A);   // Casa (2026-12-12): see above
      gfx_vidro_material(RM, raio, fundo, A);
    }
    else {
      // SOLID MATERIAL: the pill at rest has to READ as a pill on dark pages; it returns to the modal's
      // dark when it grows.
      float mk = modalT > corpoT ? modalT : corpoT;
      float em = mk > 0.0f ? 1.0f - (mk > 1.0f ? 1.0f : mk) : 1.0f;
      float c0 = 0.055f + 0.065f * em, c1 = 0.058f + 0.066f * em, c2 = 0.068f + 0.075f * em;
      gfx_cor(RM, raio, c0, c1, c2, (solido + 0.06f * em) * A);
      if (em > 0.01f) gfx_anel(RM, raio, 1.5f, 1.0f, 1.0f, 1.0f, 0.085f * em * A);
    }
    if (!repouso && !ajustes_vidro())
      gfx_luz_canto(R, raio, R.w * 0.25f, -R.h * 0.9f, R.w * 0.85f, 1.0f, 1.0f, 1.0f, 0.07f * A);
    central_segurar_desenhar(RM, raio, A, agora);
    gfx_recorte(R.x + 6.0f, R.y, R.w - 12.0f, R.h);
    if (aPil > 0.0f) {
      if (mostra == M_CARTAO) desenharCartao(&mostraC, mostraQual, r, A * conteudoA * aPil);
      else desenharConteudo(mostra, r, A * conteudoA * aPil, agora);
    }
    if (!modalBanner && aMod > 0.0f && modalT > 0.0f) desenharModal(modalAlvo(r, dir), A * aMod);
    if (corpoT > 0.0f && corpoFn && modalT <= 0.0f) {
      horaNoLugar(x, dir, y, A * aHora);
      if (aMod > 0.0f) corpoFn((GfxRect){ dir ? x - corpoWa : x, y, corpoWa, corpoHa }, A * aMod, corpoU);
    }
    gfx_sem_recorte();
    // Magic Remote: clicking the pill with a card open opens the modal.
    if (modalT <= 0.0f && corpoT <= 0.0f && mostra == M_CARTAO && A > 0.5f) ponteiro_alvo(r.x, r.y, r.w, r.h, NULL, pontPilula, 0, 0);
    if (voo) desenharVoo(vooPf, 1);
    }
    desenharBanner(agora, dt, modalBanner, estCoberta); }
}

static int avisoDoAparelho(const Aviso *a) {
  return !strcmp(a->chave, "atualizacao") || !strcmp(a->chave, "rede") ||
         !strncmp(a->chave, "av:update:", 10) ||
         !strncmp(a->chave, "av:crash:", 9) ||
         !strncmp(a->chave, "av:canal:", 9);
}

void ilha_abrir_sessao(void) {
  Aviso aparelho[FILA + 1];
  int n = 0;
  if (temCur && avisoDoAparelho(&cur)) aparelho[n++] = cur;
  for (int i = 0; i < nFila; i++)
    if (avisoDoAparelho(&fila[i])) aparelho[n++] = fila[i];
  memset(fila, 0, sizeof fila); nFila = 0;
  memset(&cur, 0, sizeof cur); temCur = 0; curAte = 0;
  memset(&mostraA, 0, sizeof mostraA); mostra = -1; mostraChave[0] = 0;
  memset(mostrados, 0, sizeof mostrados); nMostrados = 0;
  for (int i = 0; i < n; i++) {
    if (!temCur) { cur = aparelho[i]; temCur = 1; }
    else enfileirar(&aparelho[i]);
  }
  // Os tres cartoes e suas copias levam titulos/rostos do perfil anterior.
  memset(cartoes, 0, sizeof cartoes); memset(temCartao, 0, sizeof temCartao);
  memset(&mostraC, 0, sizeof mostraC); cartaoVez = mostraQual = -1;
  memset(&modalC, 0, sizeof modalC); memset(&modalM, 0, sizeof modalM);
  modalAberto = modalAviso = modalAtividade = modalFoco = modalAvisoMedido = 0;
  modalQual = -1; modalChave[0] = 0; modalDesde = 0; modalT = modalV = 0.0f;
  memset(modalFocoA, 0, sizeof modalFocoA);
  pedido = avPedido = 0; pedidoQual = -1; avPedidoChave[0] = 0;
  memset(&pedidoC, 0, sizeof pedidoC);
  atvTexto[0] = atvTitulo[0] = atvDetalhes[0] = atvIcone[0] = 0;
  atvVisto = 0; atvV2 = atvTemCarga = 0; atvProg = -1.0f; atvBarraA = 0.0f;
  memset(&atvCarga, 0, sizeof atvCarga);
  corpoPed = 0; corpoFn = NULL; corpoU = NULL;
  corpoW = corpoH = corpoT = corpoV = corpoWa = corpoHa = corpoVw = corpoVh = 0.0f;
  voo = vooDissolve = vooAlvoOk = svooQuer = svoo = 0;
  vooDesde = svooDesde = pousouEm = altBase = 0; vooT = svooT = 0.0f;
  vooArte[0] = vooCapa[0] = svooPoster[0] = 0; svooIconeA = 1.0f;
  pontoEnquete = pontoPediu = coberta = ultRectOk = 0;
  W = vW = H = vH = A = conteudoA = 0.0f; ultQuadro = 0;
  banW = banVw = banH = banVh = banA = banConteudoA = 0.0f;
  banMostra = -1; banMostraChave[0] = 0;
  dsMostra = dsVez = dsCartao = 0;
#ifdef NV_TOUCH_UI
  modalToqueReiniciar();
#endif
}
