#include "addonsui.h"
#include "idioma.h"
#include "descoberta.h"
#include "addons.h"
#include "gfx.h"
#include "text.h"
#include "layout.h"
#include "anim.h"
#include "sync.h"
#include "ajustes.h"
#include "ilha.h"
#include "sessao.h"
#include "fontefalha.h"
#include "streams.h"
#include "teclado.h"
#include "rede.h"
#include "js.h"
#include "addonurl.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <stdatomic.h>

#define LINHA_H   96.0f
#define LINHA_GAP  8.0f
#define LISTA_X   ajustes_conteudo_x()
#define LISTA_W  1120.0f
#define TOPO     (NV_MARGEM_Y + 118.0f)
#define BASE     (NV_TELA_H - NV_MARGEM_Y - 48.0f)
#define RAIO       0.13f

// Casa (2026-12-12): The owner could not add, change or remove an addon from the TV. The list is now
// [Adicionar addon] [addons...] [Sincronizar] [TV ao vivo], and OK on an addon opens its own page:
// [Usar este addon] [Alterar endereço] [Remover addon]. The account is changed row by row (sync.h).
#define PRIMEIRO 1            // visual row of the first addon
static int   foco, sair, aoVivo, teste;   // Casa (2026-12-18): teste = the "Test add-on sources" page
static int   nivel, armado, focoSalvo;
static char  alvoBase[NV_ADDON_URL_MAX];      // the open addon by address: a sync may reorder the list
static char  aviso[160];
// 1 when someone turned an addon on or off during this visit. See the note in
// addonsui_quer_sair.
static int   mexeu;
static float scrollY;
static float animFoco[128];

// --- THE ADDRESS IS READ BEFORE IT GOES TO THE ACCOUNT ---------------------------------------
// A typo would otherwise become a dead addon on every device. The manifest also gives the name.
typedef struct { unsigned geracao; int ok; char nome[64], de[NV_ADDON_URL_MAX]; char url[]; } Conferencia;
static pthread_mutex_t confTrava = PTHREAD_MUTEX_INITIALIZER;
static unsigned confGeracao;                  // the answer of an older question is thrown away
static int confRodando;
static Conferencia *confPronta;

static void *conferirFio(void *arg) {
  Conferencia *c = arg;
  size_t n = strlen(c->url) + 64;
  char *base = malloc(n), *pedido = malloc(n), *corpo = NULL;
  int st = 0;
  if (base && pedido) {
    nv_addon_base(c->url, base, n);
    if (base[0] && nv_addon_url(pedido, n, base, "/manifest.json") > 0 && pedido[0])
      corpo = rede_baixar_st(pedido, 15, NULL, &st);
  }
  if (corpo && st >= 200 && st < 300 && strstr(corpo, "\"resources\""))
    c->ok = js_texto_raiz(corpo, "name", c->nome, sizeof c->nome) && c->nome[0];
  free(corpo); free(base); free(pedido);
  pthread_mutex_lock(&confTrava);
  if (c->geracao == confGeracao) { confPronta = c; c = NULL; }
  pthread_mutex_unlock(&confTrava);
  free(c);
  return NULL;
}
static void verificarCancelar(void) {
  pthread_mutex_lock(&confTrava);
  confGeracao++; confRodando = 0;
  free(confPronta); confPronta = NULL;
  pthread_mutex_unlock(&confTrava);
}
static void verificar(const char *url, const char *de) {
  static const char *const ESQ[] = { "http://", "https://", "stremio://" };
  Conferencia *c;
  pthread_t fio;
  // The field opens with "https://": an address pasted after it brings its own scheme.
  for (int i = 0; i < 3; i++)
    if (!strncmp(url, "https://", 8) && !strncmp(url + 8, ESQ[i], strlen(ESQ[i]))) { url += 8; break; }
  if (strlen(url) < 12) { snprintf(aviso, sizeof aviso, "%s", i18n("O endereço não respondeu como um addon")); return; }
  c = calloc(1, sizeof *c + strlen(url) + 1);
  if (!c) return;
  strcpy(c->url, url);
  snprintf(c->de, sizeof c->de, "%s", de ? de : "");
  verificarCancelar();
  c->geracao = confGeracao;
  confRodando = 1;
  if (pthread_create(&fio, NULL, conferirFio, c)) {
    free(c); confRodando = 0;
    snprintf(aviso, sizeof aviso, "%s", i18n("O endereço não respondeu como um addon"));
    return;
  }
  pthread_detach(fio);
  snprintf(aviso, sizeof aviso, "%s", i18n("Conferindo o endereço…"));
}

static void testeCancelar(void);
void addonsui_abrir(void) {
  if (teste) testeCancelar();
  aoVivo = 0; teste = 0; foco = addons_n() > 0 ? PRIMEIRO : 0; sair = 0; mexeu = 0; scrollY = 0.0f;
  nivel = 0; armado = 0; aviso[0] = 0; alvoBase[0] = 0; verificarCancelar();
  // Probes here and not at startup: they are N network trips, and they only matter to
  // whoever opened this screen. Whoever has already answered is not asked again.
  addons_sondar_manifestos();
}

// TURNING AN ADDON ON ONLY COUNTED ON THE NEXT OPENING OF THE APP, and the report was this:
// "if I have the addons turned off and turn them on, they do not activate; I have to
// close the app and open it again".
//
// addons_alternar changes the list in memory; the change is ONLY for THIS TV (#360 one-way):
// the next pull brings the account's list over it. Neither of the two redoes
// discovery. Without a new cycle, the manifests are not read again and the
// home keeps the catalogs of the old set. desc_repetir() is what redoes the whole cycle, which is what this change really requires: reading the manifest of an addon that has just come in is not reordering a row.
//
// ON LEAVING THE SCREEN, not on each key: whoever turns five addons on at once pays one cycle and not five. The cycle takes ~20 s on this TV, so the difference is not theoretical.
int addonsui_quer_sair(void) {
  if (sair && mexeu) { mexeu = 0; desc_tirar_fileiras_de_addons_ausentes(); desc_repetir(); }
  return sair;
}

// SYNC ADDONS (#360): the line after the addons (focus == n). Asks for the account's return right away, through the same usual cycle (sync.c, outside the frame thread); the result becomes an island notice (ilhasinais.c). With no account there is nothing to pull: the line explains instead of disappearing.
static void sincronizar(void) {
  if (!sessao_logada()) {
    ilha_avisar("sync-addons", ILHA_INFO, "aj_rotate-cw",
                i18n("Entre na conta Nuvio para sincronizar os addons."), 4000u, 0);
    return;
  }
  if (sync_manual_addons_rodando()) return;   // already on air: the button does not stack
  sync_manual_addons();
}

int addonsui_ao_vivo(void) { return aoVivo; }
int addonsui_addon_ao_vivo(int i) {
  char chave[FONTEFALHA_CHAVE];
  fontefalha_addon_chave(addons_base(i), chave, sizeof chave);
  return fontefalha_addon_ao_vivo(chave);
}
static void alternarAoVivo(int i) {
  char chave[FONTEFALHA_CHAVE];
  fontefalha_addon_chave(addons_base(i), chave, sizeof chave);
  if (!fontefalha_addon_definir_ao_vivo(chave, !fontefalha_addon_ao_vivo(chave))) {
    ilha_avisar("addon-live", ILHA_INFO, "aj_puzzle",
                i18n("Não foi possível agora. Tente novamente."), 4000u, 0);
    return;
  }
  stream_filtro_atualizar();
}
// --- TEST ADD-ON SOURCES (Casa, 2026-12-18) --------------------------------------------------------
// A Reddit user asked for a scraper test "so that I can check and switch off dead links easily rather than listing them
// manually from the sources section". Every add-on that is ON and serves streams is asked for the sources of a well-known
// title (addons_consulta_teste: the same request as the real search) in worker threads, so the frame thread never waits.
// The page then lists, per add-on, the number of sources and the time, or why there are none; OK on a row turns that add-on
// off (or back on) with the same addons_alternar of the add-on list. Results are keyed by the add-on's address: a sync may
// reorder the list while the test runs.
#define TESTE_PRAZO_S 20
#define TESTE_FIOS     4
enum { T_FILA = 0, T_VAI, T_OK, T_ZERO, T_ERRO, T_TEMPO, T_NAO, T_FILTRADAS };
typedef struct { int estado, n; unsigned ms; char base[NV_ADDON_URL_MAX]; } TesteRes;
typedef struct { AddonsConsulta *snap; unsigned ger; int n, prox, idx[ADDONS_MAX]; } TesteCtx;
static pthread_mutex_t tTrava = PTHREAD_MUTEX_INITIALIZER;
static TesteRes tRes[ADDONS_MAX];
static int tN, tRodando;
static _Atomic unsigned tGer;                 // a newer test (or leaving the page) makes the older one stop writing

static int testeCancelado(void *u) { return ((TesteCtx *)u)->ger != atomic_load(&tGer); }
static void *testeOper(void *u) {
  TesteCtx *c = u;
  for (;;) {
    unsigned ms = 0;
    int j, r, estado, uteis = 0;
    pthread_mutex_lock(&tTrava);
    j = c->prox++;
    if (j < c->n && c->ger == atomic_load(&tGer)) tRes[j].estado = T_VAI;
    pthread_mutex_unlock(&tTrava);
    if (j >= c->n || testeCancelado(c)) break;
    r = addons_consulta_teste(c->snap, c->idx[j], TESTE_PRAZO_S, testeCancelado, c, &ms, &uteis);
    if (r == -2) break;                       // cancelled or stale: nothing to say
    estado = r > 0 ? (uteis > 0 ? T_OK : T_FILTRADAS) : r == 0 ? T_ZERO : r == -3 ? T_NAO : ms >= (TESTE_PRAZO_S - 1) * 1000u ? T_TEMPO : T_ERRO;
    pthread_mutex_lock(&tTrava);
    if (c->ger == atomic_load(&tGer)) { tRes[j].estado = estado; tRes[j].n = r > 0 ? r : 0; tRes[j].ms = ms; }
    pthread_mutex_unlock(&tTrava);
  }
  return NULL;
}
static void *testeCoord(void *u) {
  TesteCtx *c = u;
  pthread_t f[TESTE_FIOS];
  int i, v = 0;
  for (i = 0; i < TESTE_FIOS && i < c->n; i++)
    if (pthread_create(&f[v], NULL, testeOper, c) == 0) v++;
  if (!v) testeOper(c);
  for (i = 0; i < v; i++) pthread_join(f[i], NULL);
  addons_consulta_liberar(c->snap);
  pthread_mutex_lock(&tTrava);
  if (c->ger == atomic_load(&tGer)) {
    // A cancelled run leaves queued rows as they were: clear "testing" marks so nothing stays stuck.
    for (i = 0; i < c->n; i++) if (tRes[i].estado == T_VAI || tRes[i].estado == T_FILA) tRes[i].estado = T_ERRO;
    tRodando = 0;
  }
  pthread_mutex_unlock(&tTrava);
  free(c);
  return NULL;
}
static void testeCancelar(void) {
  pthread_mutex_lock(&tTrava);
  atomic_fetch_add(&tGer, 1u); tRodando = 0;
  for (int i = 0; i < tN; i++) if (tRes[i].estado == T_VAI || tRes[i].estado == T_FILA) tRes[i].estado = T_FILA;
  pthread_mutex_unlock(&tTrava);
}
static void testeIniciar(void) {
  AddonsConsulta *snap;
  TesteCtx *c;
  pthread_t fio;
  int i, n = addons_n(), k = 0, rodando;
  pthread_mutex_lock(&tTrava); rodando = tRodando; pthread_mutex_unlock(&tTrava);
  if (rodando) return;                        // the button does not stack
  snap = addons_consulta_capturar();
  c = snap ? calloc(1, sizeof *c) : NULL;
  if (!c) {
    if (snap) addons_consulta_liberar(snap);
    snprintf(aviso, sizeof aviso, "%s", i18n("Não foi possível agora. Tente novamente."));
    return;
  }
  c->snap = snap;
  pthread_mutex_lock(&tTrava);
  c->ger = atomic_fetch_add(&tGer, 1u) + 1u;
  memset(tRes, 0, sizeof tRes);
  // Built from the SNAPSHOT, so index and address always belong together even if the live list is reordered.
  n = addons_consulta_n(snap);
  for (i = 0; i < n && i < ADDONS_MAX; i++)
    if (addons_consulta_stream(snap, i, tRes[k].base, sizeof tRes[k].base)) c->idx[k++] = i;
  c->n = tN = k;
  tRodando = k > 0;
  pthread_mutex_unlock(&tTrava);
  if (!k) {
    addons_consulta_liberar(snap); free(c);
    snprintf(aviso, sizeof aviso, "%s", i18n("Nenhum addon de fontes ligado para testar"));
    return;
  }
  if (pthread_create(&fio, NULL, testeCoord, c) != 0) {
    pthread_mutex_lock(&tTrava); tRodando = 0; atomic_fetch_add(&tGer, 1u); pthread_mutex_unlock(&tTrava);
    addons_consulta_liberar(snap); free(c);
    snprintf(aviso, sizeof aviso, "%s", i18n("Não foi possível agora. Tente novamente."));
    return;
  }
  pthread_detach(fio);
}
// Row 0 of the page is the action; rows 1.. are the add-ons that serve streams (on or off), in list order.
int addonsui_teste(void) { return teste; }
int addonsui_teste_addon(int row) {
  int i, n = addons_n(), k = 0;
  for (i = 0; i < n; i++)
    if (addons_fornece(i, ADD_STREAM) && ++k == row) return i;
  return -1;
}
int addonsui_teste_linhas(void) {
  int i, n = addons_n(), k = 1;
  for (i = 0; i < n; i++) if (addons_fornece(i, ADD_STREAM)) k++;
  return k;
}
static int testeEstado(int i, TesteRes *out) {
  const char *b = addons_base(i);
  int k, achou = 0;
  pthread_mutex_lock(&tTrava);
  for (k = 0; k < tN && !achou; k++)
    if (!strcmp(tRes[k].base, b)) { *out = tRes[k]; achou = 1; }
  pthread_mutex_unlock(&tTrava);
  return achou;
}
// "3 fontes · 1.2 s", or the reason there are none. The add-on's own name is never in these texts.
const char *addonsui_teste_texto(int i) {
  static char buf[96];
  TesteRes r;
  if (!testeEstado(i, &r) || (!addons_ativo(i) && (r.estado == T_FILA || r.estado == T_VAI)))
    return i18n(addons_ativo(i) ? "aguardando…" : "Desligado");
  switch (r.estado) {
    case T_VAI:   return i18n("testando…");
    case T_OK:    snprintf(buf, sizeof buf, i18n(r.n == 1 ? "%d fonte · %u.%u s" : "%d fontes · %u.%u s"), r.n, r.ms / 1000u, r.ms % 1000u / 100u); return buf;
    case T_FILTRADAS: snprintf(buf, sizeof buf, i18n("%d fontes, nenhuma disponível · %u.%u s"), r.n, r.ms / 1000u, r.ms % 1000u / 100u); return buf;
    case T_ZERO:  snprintf(buf, sizeof buf, i18n("nenhuma fonte · %u.%u s"), r.ms / 1000u, r.ms % 1000u / 100u); return buf;
    case T_TEMPO: snprintf(buf, sizeof buf, i18n("tempo esgotado (%d s)"), TESTE_PRAZO_S); return buf;
    case T_ERRO:  return i18n("sem resposta ou erro");
    case T_NAO:   return i18n("não serve os títulos de teste");
    default:      return i18n("aguardando…");
  }
}
// Header and action row: how many add-ons gave sources, out of how many were asked.
void addonsui_teste_resumo(int *ok, int *total, int *rodando) {
  int k;
  pthread_mutex_lock(&tTrava);
  *ok = 0; *total = tN; *rodando = tRodando;
  // Sources that came back but were all filtered count as an add-on that works: it is not dead.
  for (k = 0; k < tN; k++) if (tRes[k].estado == T_OK || tRes[k].estado == T_FILTRADAS) (*ok)++;
  pthread_mutex_unlock(&tTrava);
}
static int addonAberto(void) {
  for (int i = 0; i < addons_n(); i++) if (!strcmp(addons_base(i), alvoBase)) return i;
  return -1;
}
static int ultimaLinha(void) {
  int n = addons_n();
  if (nivel) return 2;
  if (teste) return addonsui_teste_linhas() - 1;
  return aoVivo ? (n > 0 ? n - 1 : 0) : n + PRIMEIRO + 2;   // + the "Test sources" row after "TV ao vivo"
}
static void pedirEndereco(void) {
  teclado_contexto("Addons");
  teclado_abrir_com("Endereço do addon", "O link de instalação do addon. Ex.: exemplo.com/manifest.json",
                    TECLADO_LONGO,
                    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:/.-_?=&%#+~@", "https://");
}
static void dizer(int r, const char *feito) {
  const char *t = r == SYNC_ADD_OK ? feito :
                  r == SYNC_ADD_REPETIDO ? "Este addon já está na lista" :
                  r == SYNC_ADD_CHEIO ? "A lista está cheia" :
                  r == SYNC_ADD_ULTIMO ? "O último addon não pode ser removido" :
                  r == SYNC_ADD_SEM_CONTA ? "Entre na conta Nuvio para mudar os addons." :
                  "O endereço não respondeu como um addon";
  snprintf(aviso, sizeof aviso, "%s", i18n(t));
}
static void fecharAddon(void) { nivel = 0; armado = 0; foco = focoSalvo; }
static void abrirAddon(void) {
  int i = foco - PRIMEIRO;
  if (nivel || aoVivo || teste || i < 0 || i >= addons_n()) return;
  snprintf(alvoBase, sizeof alvoBase, "%s", addons_base(i));
  focoSalvo = foco; nivel = 1; foco = 0; armado = 0; aviso[0] = 0;
}
static void ok(void) {
  int n = addons_n();
  if (aoVivo) { if (foco < n) alternarAoVivo(foco); return; }
  aviso[0] = 0;
  if (teste) {
    if (foco == 0) testeIniciar();
    else {
      TesteRes r;
      int i = addonsui_teste_addon(foco);
      // A row still being tested is left alone: its answer has not come yet.
      if (i >= 0 && !(testeEstado(i, &r) && r.estado == T_VAI)) { addons_alternar(i); mexeu = 1; }
    }
    return;
  }
  if (nivel) {
    int i = addonAberto();
    if (i < 0) { fecharAddon(); return; }
    if (foco == 0) { addons_alternar(i); mexeu = 1; }
    else if (confRodando) snprintf(aviso, sizeof aviso, "%s", i18n("Conferindo o endereço…"));
    else if (foco == 1) pedirEndereco();
    else if (!armado) { armado = 1; snprintf(aviso, sizeof aviso, "%s", i18n("OK de novo remove o addon")); }
    else {
      int r = sync_editar_addon(alvoBase, NULL, addons_nome(i));
      dizer(r, "Addon removido");
      armado = 0;
      if (r == SYNC_ADD_OK) { mexeu = 1; fecharAddon(); }
    }
    return;
  }
  if (foco == 0) {
    if (confRodando) snprintf(aviso, sizeof aviso, "%s", i18n("Conferindo o endereço…"));
    else if (!sessao_logada()) dizer(SYNC_ADD_SEM_CONTA, NULL);
    else pedirEndereco();
  }
  else if (foco == n + PRIMEIRO) sincronizar();
  else if (foco == n + PRIMEIRO + 1) { aoVivo = 1; foco = 0; scrollY = 0; }
  else if (foco == n + PRIMEIRO + 2) { teste = 1; foco = 0; scrollY = 0; testeIniciar(); }
  else abrirAddon();
}
void addonsui_evento(const SDL_Event *e) {
  int ultimo = ultimaLinha();
  if (teclado_aberto()) { teclado_evento(e); return; }
  if (foco > ultimo) foco = ultimo;
  if (e->type != SDL_KEYDOWN) return;
  switch (e->key.keysym.sym) {
    case SDLK_UP:     if (foco > 0) { foco--; armado = 0; } break;
    case SDLK_DOWN:   if (foco < ultimo) { foco++; armado = 0; } break;
    case SDLK_RETURN: case SDLK_KP_ENTER: ok(); break;
    case SDLK_RIGHT: abrirAddon(); break;
    case SDLK_AC_BACK: case SDLK_ESCAPE: case SDLK_BACKSPACE: case SDLK_LEFT:
      // The first Back gives up the check in the air: leaving would lose it without a word.
      if (confRodando) { verificarCancelar(); snprintf(aviso, sizeof aviso, "%s", i18n("Verificação cancelada")); break; }
      aviso[0] = 0;
      if (nivel) fecharAddon();
      else if (teste) { testeCancelar(); teste = 0; foco = addons_n() + PRIMEIRO + 2; scrollY = 0; }
      else if (aoVivo) { aoVivo = 0; foco = addons_n() + PRIMEIRO + 1; scrollY = 0; }
      else sair = 1;
      break;
    default: break;
  }
}

// PONTEIRO (#99): a linha sob o cursor ganha o foco (a mesma variavel das
// setas). O desenho mora em ajustes_ux_ilha.inc (ajSubLista).
void addonsui_ponteiro(int i, int b) {
  (void)b;
  if (sair || teclado_aberto() || i < 0 || i > ultimaLinha() || i == foco) return;
  foco = i; armado = 0;
}
int addonsui_foco(void) { return foco; }

void addonsui_atualizar(float dt, Uint32 agora) {
  int i, n = addons_n();
  float alvo;
  Conferencia *c;
  if (teclado_aberto()) teclado_atualizar(dt, agora);
  if (teclado_resultado() == TECLADO_PRONTO) verificar(teclado_texto(), nivel ? alvoBase : NULL);
  pthread_mutex_lock(&confTrava);
  c = confPronta; confPronta = NULL;
  if (c) confRodando = 0;
  pthread_mutex_unlock(&confTrava);
  if (c) {
    int r = c->ok ? sync_editar_addon(c->de[0] ? c->de : NULL, c->url, c->nome) : SYNC_ADD_INVALIDO;
    dizer(r, c->de[0] ? "Endereço alterado" : "Addon adicionado");
    free(c);
    if (r == SYNC_ADD_OK) {
      mexeu = 1;
      addons_sondar_manifestos();
      if (nivel) fecharAddon();
      else foco = addons_n();                 // the new one, last of the addons
    }
  }
  if (nivel && addonAberto() < 0) fecharAddon();
  if (foco > ultimaLinha()) foco = ultimaLinha();
  n = addons_n();
  for (i = 0; i < n && i < 128; i++)
    animFoco[i] = anim_mola(animFoco[i], i == foco ? 1.0f : 0.0f, dt, NV_MOLA_FOCO);
  // Scrolling that keeps the focused line inside the useful area, as in Ajustes.
  alvo = (float)foco * (LINHA_H + LINHA_GAP);
  if (alvo - scrollY > BASE - TOPO - LINHA_H) scrollY = alvo - (BASE - TOPO - LINHA_H);
  if (alvo - scrollY < 0.0f) scrollY = alvo;
}

// "catalogo · fontes · legendas" with what the manifest answered. While the
// probe has not come back, saying "nao fornece" would be asserting what is not known.
static const char *capacidades(int i) {
  static char buf[96];
  // EACH PIECE GOES THROUGH i18n(): the assembled line ("Catálogo  ·  Fontes")
  // never matches any key, and that is how the addons screen ended up in Portuguese in the middle of the English interface (capture of 16/09).
  // Casa (2026-12-12): an add-on that is off is never probed, so "checking" stayed there forever.
  if (!addons_sondado(i)) return i18n(addons_ativo(i) ? "conferindo o manifesto…" : "Desligado");
  buf[0] = 0;
  if (addons_fornece(i, ADD_CATALOGO)) strcat(buf, i18n("Catálogo"));
  if (addons_fornece(i, ADD_STREAM)) {
    if (buf[0]) strcat(buf, "  ·  ");
    strcat(buf, i18n("Fontes"));
  }
  if (addons_fornece(i, ADD_LEGENDA)) {
    if (buf[0]) strcat(buf, "  ·  ");
    strcat(buf, i18n("Legendas"));
  }
  if (!buf[0]) snprintf(buf, sizeof buf, "%s", i18n("não fornece nada que este app use"));
  return buf;
}

// THE ADDONS SCREEN IN THE GLASS UI (Ajustes mockup, "addons" frame): the same arrangement of Ajustes islands, drawn by ajustes.c (which has the pieces).
void addonsui_desenhar(Uint32 agora) {
  AjAddonsVista v = { nivel, foco, nivel ? addonAberto() : foco - PRIMEIRO, armado, aviso };
  ajustes_desenhar_addons(&v);
  if (teclado_aberto()) teclado_desenhar(agora);
}

#ifdef AJUSTES_TESTE
void addonsui_teste_foco(int f) { foco = f; }
#endif
