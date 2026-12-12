// Ver legsync.h. Nucleo sem SDL/GL: o desenho e os textos ficam em legsyncui.c.
#include "legsync.h"
#include "autosync.h"
#include "audsync.h"
#include "legenda.h"
#include "legenda2.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LS_SESSAO_BYTES  (24LL * 1024 * 1024)  // todas as referencias de uma midia
#define LS_LEITURA_BYTES (12LL * 1024 * 1024)  // uma faixa
#define LS_PEDIDOS       6000
#ifndef LS_RITMO
#define LS_RITMO         8                     // Ranges por segundo, como o mkvass
#endif
#define LS_CALMO_MS      2000u
// A video buffer below this pauses the read. The LG's uMS holds ~10 s ahead (bufferRange percent 100 = 10 s,
// C9 12/10): with 20 s the read never got there. 8 s = it only reads with the buffer nearly full.
#define LS_FOLGA_MIN     8.0
#define LS_AUTO_MAX      2                     // a escolhida + 1 troca (troca demais = legenda piscando)
#define LS_AUTO_REFS     2                     // R4: incomplete reference tracks that are still worth skipping

static pthread_mutex_t M = PTHREAD_MUTEX_INITIALIZER;
static struct {
  int criado;
  AutoSync *sync;
  LegRef *ref;
  LegRefLer lerTeste; void *lerTesteU;
  uint64_t sessao, urlHash;
  char url[4096];                 // private: never goes to the log
  // principal
  int primTipo;                   // 0 nenhuma, 1 externa, 2 embutida/nativa
  uint64_t primToken;
  unsigned primGer;
  int falhaDownload;
  int primFase;                   // 0 baixando, 1 pronta e completa, 2 falhou/incompleta
  LegendaDocumento *primDoc;
  char primIdioma[24];
  uint64_t primUrlHash;
  // referencia
  uint64_t refPedido;
  LegendaDocumento *refDoc;
  int refFaixa, ultimaFaixa;
  int excl[16], nExcl;
  long long bytesSessao;
  LegRefMotivo refMotivo;
  char idiomaRef[24];
  // analise
  int querModo;                   // -1 nothing; otherwise AutoSyncModo asks when there is a reference
  int ultimoModo, solicitou, desfeita, reenviar, semOutra;
  unsigned calmoDesde;
  // F06: AUDIO reference (audsync.c). audUltimo = the last analysis requested was by audio (undo/accept/reject
  // refer to it; "Outra referencia" does not).
  int audLigado, audUltimo;
  uint64_t audPedido;
  AudSyncMotivo audFalha;
  LegendaDocumento *audRef, *audRec;
  // R4: automatic plan. autoEtapa: 0 to start, 1 against the embedded track, 2 against the audio, 9 finished.
  // autoFase: 0 no plan, 1 working, 2 synchronized, 3 did not work.
  int autoEtapa, autoFase, autoTrocou, autoRefTent, autoPend;
  int autoTroca, autoVolta;       // o proximo primaria_externa vem do trocador
  int autoTrocasEp;               // trocas automaticas neste episodio (no maximo 1)
  int autoOrigN, primN;           // lines of the original choice / of the current subtitle
  int manualFase, manualLog;      // LegSyncVisao.manualFase; last phase that went to the log
  char autoNome[64];
  uint64_t autoTent[LS_AUTO_MAX + 2]; int nAutoTent;
  unsigned autoDesde;             // last PROGRESS of the plan (cap LS_AUTO_TETO_MS without progress)
  long long autoMarca;            // assinatura do progresso visto em autoDesde
  int autoLog;                    // last phase that went to the log
  AutoSyncMotivo autoFalha;       // ultimo motivo da engine (log/UI)
  // Slot 1 (segunda legenda, legenda2.c): a mesma engine contra a mesma
  // referencia embutida, sozinha. segOrig = o documento publicado por
  // legenda2 (identidade); segDoc = a copia na geracao desta sessao.
  LegendaDocumento *segOrig, *segDoc;
  int segPedido;
} L = { .querModo = -1 };
#define LS_AUTO_TETO_MS 45000u
static LegSyncTrocador trocador;
static int autoLigado = 1;
static unsigned manualSeq;   // legsync_manual_seq: read without a lock by the pill
void legsync_teste_auto(int ligado) { legsync_auto_habilitar(ligado); }

static uint64_t fnv(const char *s) {
  uint64_t h = UINT64_C(14695981039346656037);
  for (; s && *s; s++) { h ^= (unsigned char)*s; h *= UINT64_C(1099511628211); }
  return h;
}
uint64_t legsync_hash_url(const char *url) { return fnv(url); }
void legsync_definir_trocador(LegSyncTrocador t) {
  pthread_mutex_lock(&M); trocador = t; pthread_mutex_unlock(&M);
}

static void soltarRef(void) {
  legenda_documento_liberar(L.refDoc); L.refDoc = NULL; L.refFaixa = 0;
}

static void zerarAnalise(void) {
  L.querModo = -1; L.solicitou = L.desfeita = L.reenviar = L.semOutra = 0;
}

// F06: stops the listening and releases the audio reference. With M. audsync has its own lock and never calls back here.
static void pararAudio(void) {
  if (L.audPedido) audsync_cancelar();
  L.audPedido = 0; L.audUltimo = 0; L.audFalha = AUDSYNC_M_OK;
  legenda_documento_liberar(L.audRef); legenda_documento_liberar(L.audRec);
  L.audRef = L.audRec = NULL;
}

// New generation for the SAME subtitle choice (source switched mid-session) or for a new title (manterPrimaria = 0).
static void soltarSegunda(void) {
  legenda_documento_liberar(L.segOrig); legenda_documento_liberar(L.segDoc);
  L.segOrig = L.segDoc = NULL; L.segPedido = 0;
  legenda2_definir_offset_auto(0);
}

void legsync_auto_habilitar(int ligado) {
  pthread_mutex_lock(&M);
  if (autoLigado && !ligado && L.criado) {
    if (L.autoFase == 1 || (L.segOrig && !L.solicitou && L.querModo < 0)) {
      legref_cancelar(L.ref); L.refPedido = 0;
      autosync_cancelar(L.sync, 0);
      zerarAnalise(); pararAudio();
    }
    autosync_cancelar(L.sync, 1); soltarSegunda();
    L.autoFase = 0; L.autoEtapa = 9; L.autoPend = 0; L.autoFalha = AUTOSYNC_OK;
    L.autoTroca = L.autoVolta = 0; L.autoTrocou = 0; L.autoNome[0] = 0;
  }
  autoLigado = ligado != 0;
  pthread_mutex_unlock(&M);
}

static void novaSessao(const char *url, int manterPrimaria) {
  L.sessao++;
  L.manualFase = L.manualLog = 0;
  soltarSegunda();
  autosync_iniciar(L.sync, L.sessao);
  legref_cancelar(L.ref);
  L.refPedido = 0; soltarRef();
  L.nExcl = 0; L.bytesSessao = 0; L.refMotivo = LEGREF_OK; L.ultimaFaixa = 0;
  L.idiomaRef[0] = 0;
  zerarAnalise();
  pararAudio();
  // R4: outra midia recomeca o plano; a mesma escolha de legenda tenta de novo.
  L.autoEtapa = 0; L.autoRefTent = 0; L.autoPend = 0; L.autoTroca = L.autoVolta = 0;
  L.autoFase = autoLigado && manterPrimaria && L.primTipo == 1 ? 1 : 0;
  if (!manterPrimaria) { L.autoTrocou = 0; L.autoNome[0] = 0; L.nAutoTent = 0; L.autoTrocasEp = 0; L.autoOrigN = 0; }
  snprintf(L.url, sizeof L.url, "%s", url ? url : "");
  L.urlHash = fnv(L.url);
  if (!manterPrimaria) {
    L.primToken++; L.primTipo = 0; L.primFase = 0; L.falhaDownload = 0; L.primGer = 0;
    legenda_documento_liberar(L.primDoc); L.primDoc = NULL; L.primIdioma[0] = 0;
  }
}

void legsync_teste_leitor(LegRefLer ler, void *u) {
  pthread_mutex_lock(&M); L.lerTeste = ler; L.lerTesteU = u; pthread_mutex_unlock(&M);
}

static double posicaoSegunda(double pos);
void legsync_iniciar(const char *url) {
  legenda2_definir_tempo(posicaoSegunda);
  pthread_mutex_lock(&M);
  if (!L.criado) {
    // One engine thread and one collector thread, idle until there is a request. Creating them does no network and waits
    // for nothing: it can run in player_abrir.
    L.sync = autosync_criar();
    L.ref = (L.lerTeste || legref_disponivel()) ? legref_criar(L.lerTeste, L.lerTesteU) : NULL;
    L.criado = L.sync != NULL;
    if (!L.criado) { legref_destruir(L.ref); L.ref = NULL; pthread_mutex_unlock(&M); return; }
  }
  novaSessao(url, 0);
  pthread_mutex_unlock(&M);
}

void legsync_encerrar(void) {
  pthread_mutex_lock(&M);
  if (L.criado) novaSessao("", 0);
  pthread_mutex_unlock(&M);
}

void legsync_destruir(void) {
  AutoSync *s; LegRef *r; LegendaDocumento *a, *b;
  pthread_mutex_lock(&M);
  s = L.sync; r = L.ref; a = L.primDoc; b = L.refDoc;
  soltarSegunda();
  L.sync = NULL; L.ref = NULL; L.primDoc = L.refDoc = NULL; L.criado = 0;
  L.primToken++; L.refPedido = 0; L.primTipo = 0;
  pthread_mutex_unlock(&M);
  // Join outside the lock: the download thread may be waiting for M in aoBaixar.
  autosync_destruir(s);
  legref_destruir(r);
  legenda_documento_liberar(a); legenda_documento_liberar(b);
  pthread_mutex_lock(&M); pararAudio(); pthread_mutex_unlock(&M);
  audsync_destruir();
}

// --- PRINCIPAL ------------------------------------------------------------------
typedef struct {
  uint64_t token, sessao;
  LegendaDocumentoInfo info;
} Meta;

// Download thread (legenda.c). Builds the document OUTSIDE the lock and publishes only if this choice is still the current one.
static void aoBaixar(const char *corpo, unsigned g, int vigente, void *u) {
  Meta *m = u; LegendaDocumento *doc = NULL, *velho = NULL;
  if (corpo && vigente) doc = legenda_documento_criar(corpo, &m->info);
  pthread_mutex_lock(&M);
  if (L.criado && m->token == L.primToken) {
    velho = L.primDoc; L.primDoc = NULL;
    L.falhaDownload = !corpo; // rejection by the analysis parser is not a network failure
    if (doc && (legenda_documento_info(doc)->flags & LEGENDA_DOC_COMPLETO)) {
      L.primDoc = legenda_documento_reter(doc); L.primGer = g; L.primFase = 1;
      legenda_documento_dados(doc, &L.primN);
      if (!L.autoTrocou) L.autoOrigN = L.primN;
      if (m->sessao == L.sessao) autosync_selecionar(L.sync, 0, doc);
    } else L.primFase = 2;
  }
  pthread_mutex_unlock(&M);
  legenda_documento_liberar(velho);
  legenda_documento_liberar(doc);
  free(m);
}

void legsync_primaria_externa(const char *url, const char *idioma, const char *origem) {
  Meta *m = calloc(1, sizeof *m);
  LegendaDocumento *velho = NULL;
  if (!url || !*url) { free(m); return; }
  pthread_mutex_lock(&M);
  if (m && L.criado) {
    uint64_t h = fnv(url);
    if (!L.autoTroca && L.primTipo == 1 && L.primUrlHash == h &&
        (L.primFase == 0 || (L.primFase == 1 && legenda_geracao() == L.primGer))) {
      pthread_mutex_unlock(&M); free(m); return;
    }
    L.primUrlHash = h;
    m->token = ++L.primToken; m->sessao = L.sessao;
    m->info.sessao = L.sessao; m->info.flags = LEGENDA_DOC_COMPLETO;
    snprintf(m->info.idioma, sizeof m->info.idioma, "%s", idioma ? idioma : "");
    snprintf(m->info.origem, sizeof m->info.origem, "%s", origem && *origem ? origem : "Addon");
    // Opaque identity: hash of the URL, never the URL (it may be signed).
    snprintf(m->info.identidade, sizeof m->info.identidade, "addon:%016llx", (unsigned long long)h);
    L.primTipo = 1; L.primFase = 0; L.falhaDownload = 0; L.primGer = 0;
    velho = L.primDoc; L.primDoc = NULL;
    snprintf(L.primIdioma, sizeof L.primIdioma, "%s", m->info.idioma);
    autosync_selecionar(L.sync, 0, NULL);
    // The embedded reference stays valid for another external one of the same media; the exclusions belonged to the previous pair.
    L.nExcl = 0; zerarAnalise(); pararAudio();
    // R4: the person (or the automatic language choice) picked: new plan. Coming from the switcher, the plan continues and only
    // notes the subtitle that was tried.
    L.autoEtapa = 0; L.autoRefTent = 0; L.autoPend = 0; L.manualFase = L.manualLog = 0;
    L.autoFalha = AUTOSYNC_OK;
    if (L.autoTroca && L.autoVolta) { L.autoFase = 3; L.autoEtapa = 9; L.autoTrocou = 0; L.autoNome[0] = 0; }
    else if (L.autoTroca) {
      L.autoFase = 1; L.autoTrocou = 1; L.autoNome[0] = 0; L.autoTrocasEp++;
      if (L.nAutoTent < LS_AUTO_MAX + 2) L.autoTent[L.nAutoTent++] = h;
    } else {
      L.autoFase = autoLigado ? 1 : 0; L.autoTrocou = 0; L.autoNome[0] = 0;
      L.nAutoTent = 1; L.autoTent[0] = h;
    }
    L.autoTroca = L.autoVolta = 0;
    if (L.refPedido) { legref_cancelar(L.ref); L.refPedido = 0; }   // request with exclusions of the old pair
    if (!L.refDoc) L.refMotivo = LEGREF_OK;
  } else { free(m); m = NULL; }
  pthread_mutex_unlock(&M);
  legenda_documento_liberar(velho);
  if (m) legenda_carregar_idioma(url, idioma, aoBaixar, m);
  else legenda_carregar_idioma(url, idioma, NULL, NULL);
}

void legsync_primaria_outra(int embutida) {
  LegendaDocumento *velho;
  pthread_mutex_lock(&M);
  L.primToken++; L.primTipo = embutida ? 2 : 0; L.primFase = 0; L.falhaDownload = 0; L.primGer = 0;
  velho = L.primDoc; L.primDoc = NULL;
  if (L.criado) {
    autosync_selecionar(L.sync, 0, NULL);
    legref_cancelar(L.ref); L.refPedido = 0;
  }
  zerarAnalise(); pararAudio();
  L.autoFase = 0; L.autoEtapa = 9; L.autoTrocou = 0; L.autoNome[0] = 0; L.nAutoTent = 0;
  L.autoPend = 0; L.autoTroca = L.autoVolta = 0; L.manualFase = L.manualLog = 0;
  pthread_mutex_unlock(&M);
  legenda_documento_liberar(velho);
}

// Document of the main one in the CURRENT generation (the source may have changed after the download). With M.
static int primariaAtual(void) {
  const LegendaDocumentoInfo *i = legenda_documento_info(L.primDoc);
  if (!L.primDoc || L.primFase != 1) return 0;
  if (i->sessao != L.sessao) {
    int n = 0; const LegendaCue *v = legenda_documento_dados(L.primDoc, &n);
    LegendaDocumentoInfo ni = *i; LegendaDocumento *d;
    ni.sessao = L.sessao;
    d = legenda_documento_de_cues(v, n, &ni);
    if (!d) return 0;
    legenda_documento_liberar(L.primDoc); L.primDoc = d;
  }
  return 1;
}

static int garantirPrimaria(void) {
  return primariaAtual() && autosync_selecionar(L.sync, 0, L.primDoc);
}

static int dona(void) {
  // The overlay changed owner by another route (mkvass, turning it off): the old document does not describe what is on screen.
  return L.primTipo == 1 && L.primFase == 1 && L.primDoc && legenda_geracao() == L.primGer;
}

int legsync_offset_ms(int manual) {
  // `manual` is the user's delay (positive = subtitle shown LATER). The lookup
  // convention (legenda_cues, assrender, autosync) is the opposite: positive
  // shifts the cue search earlier. Translate once, here: lookup = autoCorr -
  // manual.
  int total = -manual;
  unsigned g = legenda_geracao();      // fora de M: legenda.c tem lock proprio
  pthread_mutex_lock(&M);
  if (L.criado && L.primTipo == 1 && L.primFase == 1 && L.primDoc && g == L.primGer &&
      legenda_documento_info(L.primDoc)->sessao == L.sessao)
    total += autosync_offset_ms(L.sync, 0);
  pthread_mutex_unlock(&M);
  return total;
}

// Scale (frames per second) and segments (cut) do not fit in an offset: the overlay asks the SUBTITLE for the position at the
// video's instant, under the same conditions as the offset (only the document owned by the overlay). With no map, `pos`.
double legsync_posicao(double pos) {
  double t = pos;
  unsigned g = legenda_geracao();
  pthread_mutex_lock(&M);
  if (L.criado && L.primTipo == 1 && L.primFase == 1 && L.primDoc && g == L.primGer &&
      legenda_documento_info(L.primDoc)->sessao == L.sessao)
    t = autosync_posicao(L.sync, 0, pos);
  pthread_mutex_unlock(&M);
  return t;
}

// Slot 1: the map is only valid for the document the engine judged; another second subtitle choice not yet seen by
// segundaPasso has no map.
static double posicaoSegunda(double pos) {
  double t = pos;
  LegendaDocumento *d = legenda2_documento();
  pthread_mutex_lock(&M);
  if (L.criado && L.segDoc && d && d == L.segOrig) t = autosync_posicao(L.sync, 1, pos);
  pthread_mutex_unlock(&M);
  legenda_documento_liberar(d);
  return t;
}

// --- REFERENCIA ------------------------------------------------------------------
static void iniciarColeta(void) {
  LegRefOrcamento o;
  long long resta = LS_SESSAO_BYTES - L.bytesSessao;
  if (!L.ref) { L.refMotivo = LEGREF_PLATAFORMA; L.querModo = -1; return; }
  if (resta < 512 * 1024) { L.refMotivo = LEGREF_ORCAMENTO; L.querModo = -1; return; }
  o.maxBytes = resta < LS_LEITURA_BYTES ? resta : LS_LEITURA_BYTES;
  o.maxPedidos = LS_PEDIDOS; o.pedidosPorSeg = LS_RITMO;
  L.refMotivo = LEGREF_OK;
  L.refPedido = legref_pedir(L.ref, L.url, L.sessao, L.primIdioma, L.excl, L.nExcl, &o);
  if (!L.refPedido) { L.refMotivo = LEGREF_SEM_FAIXA; L.querModo = -1; }
}

static int solicitar(int modo) {
  AutoSyncConfig c = autosync_config(modo == AUTOSYNC_THOROUGH ? AUTOSYNC_THOROUGH : AUTOSYNC_QUICK);
  // Tolerance: there is no setting in Ajustes; the engine's default applies (250 ms).
  if (!L.refDoc || !garantirPrimaria()) return 0;
  if (!autosync_referencia_permitida(L.sync, 0, L.refDoc)) { L.semOutra = 1; return 0; }
  if (!autosync_solicitar(L.sync, 0, L.refDoc, &c)) return 0;
  L.solicitou = 1; L.querModo = -1; L.reenviar = 0; L.desfeita = 0;
  return 1;
}

// F06: the pair from the SAME listened window (detected speech x cut external) goes to the engine without relaxing any
// threshold. Only an ACCEPTED result changes the offset.
static int solicitarAudio(void) {
  AutoSyncConfig c = autosync_config(AUTOSYNC_QUICK);
  c.raioBuscaMs = AUDSYNC_RAIO_MS;
  if (!L.audRef || !L.audRec) return 0;
  if (!autosync_selecionar(L.sync, 0, L.audRec)) return 0;
  if (!autosync_solicitar(L.sync, 0, L.audRef, &c)) return 0;
  L.solicitou = 1; L.querModo = -1; L.reenviar = 0; L.desfeita = 0;
  return 1;
}

static LegSyncMotivo motivoAudio(void) {
  switch (audsync_capacidade()) {
    case AUDSYNC_CAP_OK: return LEGSYNC_M_NENHUM;
    case AUDSYNC_CAP_PASSTHROUGH: return LEGSYNC_M_AUD_PASSTHROUGH;
    case AUDSYNC_CAP_SEM_AUDIO: return LEGSYNC_M_AUD_SEM_AUDIO;
    default: return LEGSYNC_M_AUD_PLATAFORMA;
  }
}

void legsync_audio_habilitar(int ligado) {
  pthread_mutex_lock(&M);
  if (L.audLigado && !ligado && (L.audPedido || L.audUltimo)) {
    // Turned off in the middle: stops the listening; an offset already accepted stays (undo is explicit), but nothing new is requested.
    if (L.audPedido) { audsync_cancelar(); L.audPedido = 0; }
    L.audFalha = AUDSYNC_M_OK;
  }
  L.audLigado = ligado != 0;
  pthread_mutex_unlock(&M);
}

void legsync_audio_trocou(void) {
  pthread_mutex_lock(&M);
  if (L.audPedido) { audsync_cancelar(); L.audPedido = 0; L.audUltimo = 0; }
  if (L.audUltimo && autosync_estado(L.sync, 0).estado == AUTOSYNC_ANALYSING) {
    autosync_cancelar(L.sync, 0); L.audUltimo = 0; L.reenviar = 0;
  }
  pthread_mutex_unlock(&M);
}

// With M. The embedded one in progress stops: one reference at a time.
static int iniciarAudio(void) {
  uint64_t pedido; int ok = 0;
  if (L.refPedido) { legref_cancelar(L.ref); L.refPedido = 0; }
  pararAudio();
  zerarAnalise();
  L.audUltimo = 1;
  pedido = audsync_pedir(L.sessao, L.primDoc, AUDSYNC_ALVO_SEG, AUDSYNC_RAIO_MS);
  {
    AudSyncStatus st = audsync_status();
    if (st.pedido == pedido && st.fase == AUDSYNC_FALHOU) L.audFalha = st.motivo;
    else { L.audPedido = pedido; ok = 1; }
  }
  return ok;
}

static int audioPossivel(void) {
  return L.audLigado && motivoAudio() == LEGSYNC_M_NENHUM && primariaAtual();
}

// R4: the current subtitle does not sync. Asks the switcher for another one in the same language (run outside the lock, at the end
// of legsync_passo); once the switches are exhausted, the original choice comes back. With M.
// Rule (12/10, subtitle flickering on the C9): the automatic one never takes off the screen the subtitle the person sees just
// because it failed to sync. It only switches after TRYING and the reference REFUSING, once per episode; the candidate with less
// than half the lines of the original returns the original (autoPasso).
static void autoEncerrar(const char *motivo) {
  L.autoFase = 3; L.autoEtapa = 9;
  if (L.autoFalha == AUTOSYNC_OK) L.autoFalha = AUTOSYNC_LOW_CONFIDENCE;
  printf("[legsync] automatico: encerra sem trocar (%s)\n", motivo); fflush(stdout);
}

static void autoFalhou(int semReferencia) {
  if (semReferencia) { autoEncerrar("sem referencia para julgar outra"); return; }
  if (L.autoTrocasEp == 0 && L.nAutoTent < LS_AUTO_MAX && L.primIdioma[0]) {
    L.autoPend = 1;
    printf("[legsync] automatico: referencia recusou; troca uma vez\n"); fflush(stdout);
  } else autoEncerrar(L.autoTrocasEp ? "ja trocou neste episodio" : "sem outra do idioma");
}

// R4: the plan engine. One step per frame, with M. Never blocks.
static void autoPasso(void) {
  AutoSyncResultado e;
  if (L.autoFase != 1 || L.autoPend) return;
  if (L.primTipo != 1) { L.autoFase = 0; return; }
  if (L.primFase == 2) { autoEncerrar("legenda incompleta; fica a da tela"); return; }
  if (L.primFase == 0) return;                              // ainda baixando
  if (L.autoTrocou && L.autoOrigN > 0 && L.primN * 2 < L.autoOrigN) {
    printf("[legsync] automatico: candidata com %d de %d falas; volta a original\n", L.primN, L.autoOrigN);
    fflush(stdout);
    L.autoPend = 2; return;
  }
  if (!dona()) { L.autoFase = 0; return; }                  // o overlay mudou de dono
  if (L.autoEtapa == 0) {
    L.desfeita = 0;
    if (L.ref) {
      L.autoEtapa = 1; L.ultimoModo = AUTOSYNC_QUICK;
      if (L.refDoc) { if (!solicitar(AUTOSYNC_QUICK)) autoEncerrar("pedido nao aceito"); }
      else {
        L.querModo = AUTOSYNC_QUICK; iniciarColeta();
        if (!L.refPedido) { L.querModo = -1; if (audioPossivel()) { L.autoEtapa = 2; iniciarAudio(); } else autoFalhou(1); }
      }
    } else if (audioPossivel()) { L.autoEtapa = 2; iniciarAudio(); }
    else autoEncerrar("sem referencia nesta plataforma");
    return;
  }
  e = autosync_estado(L.sync, 0);
  if (L.autoEtapa == 1) {
    if (L.solicitou && e.estado == AUTOSYNC_ACCEPTED) { L.autoFase = 2; L.autoEtapa = 9; L.autoFalha = AUTOSYNC_OK; return; }
    if (L.solicitou && e.estado == AUTOSYNC_REJECTED) { L.autoFalha = e.motivo; autoFalhou(e.referenciaInvalida); return; }
    if (!L.refDoc && !L.refPedido && L.refMotivo != LEGREF_OK && L.refMotivo != LEGREF_PARADO) {
      // Bad reference track (no duration/incomplete): another track in the file may serve.
      if ((L.refMotivo == LEGREF_SEM_DURACAO || L.refMotivo == LEGREF_INCOMPLETO) &&
          !L.semOutra && L.autoRefTent < LS_AUTO_REFS) {
        int f = L.ultimaFaixa, k, ja = 0;
        L.autoRefTent++;
        for (k = 0; k < L.nExcl; k++) if (L.excl[k] == f) ja = 1;
        if (f > 0 && !ja && L.nExcl < 16) L.excl[L.nExcl++] = f;
        L.querModo = AUTOSYNC_QUICK; iniciarColeta();
        return;
      }
      // File with no text track, no Range, or down: no reference. Audio remains.
      if (audioPossivel()) { L.autoEtapa = 2; iniciarAudio(); }
      else autoFalhou(1);
    }
  } else if (L.autoEtapa == 2) {
    if (L.audPedido) return;
    if (L.solicitou && e.estado == AUTOSYNC_ACCEPTED) { L.autoFase = 2; L.autoEtapa = 9; L.autoFalha = AUTOSYNC_OK; return; }
    if ((L.solicitou && e.estado == AUTOSYNC_REJECTED) || L.audFalha != AUDSYNC_M_OK) {
      if (L.solicitou && e.estado == AUTOSYNC_REJECTED) L.autoFalha = e.motivo;
      else if (L.audFalha != AUDSYNC_M_OK) L.autoFalha = AUTOSYNC_LOW_CONFIDENCE;
      L.autoFase = 3; L.autoEtapa = 9;
    }
  }
}

int legsync_acao(int acao) {
  int ok = 0;
  pthread_mutex_lock(&M);
  if (!L.criado) { pthread_mutex_unlock(&M); return 0; }
  switch (acao) {
    case LEGSYNC_ACAO_RAPIDA: case LEGSYNC_ACAO_COMPLETA: {
      int modo = acao == LEGSYNC_ACAO_COMPLETA ? AUTOSYNC_THOROUGH : AUTOSYNC_QUICK;
      if (!dona() || !L.ref) break;
      pararAudio();
      L.ultimoModo = modo; L.desfeita = 0;
      if (L.refDoc) ok = solicitar(modo);
      else {
        L.querModo = modo; ok = 1;
        if (!L.refPedido) iniciarColeta();
        if (!L.refPedido) ok = 0;
      }
      break; }
    case LEGSYNC_ACAO_AUDIO:
      if (!dona() || !L.audLigado || motivoAudio() != LEGSYNC_M_NENHUM || !primariaAtual()) break;
      ok = iniciarAudio();
      break;
    case LEGSYNC_ACAO_DESFAZER:
      autosync_desfazer(L.sync, 0);       // mantem o manual
      L.desfeita = 1; L.querModo = -1; L.reenviar = 0; ok = 1;
      break;
    case LEGSYNC_ACAO_OUTRA: {
      int f = L.refFaixa ? L.refFaixa : L.ultimaFaixa, k, ja = 0;
      if (!dona() || !L.ref || L.semOutra || L.audUltimo) break;
      if (L.refDoc && L.solicitou) autosync_tentar_outra(L.sync, 0);
      for (k = 0; k < L.nExcl; k++) if (L.excl[k] == f) ja = 1;
      if (f > 0 && !ja && L.nExcl < 16) L.excl[L.nExcl++] = f;
      soltarRef();
      L.solicitou = 0; L.desfeita = 0;
      L.querModo = L.ultimoModo; iniciarColeta();
      ok = L.refPedido != 0;
      break; }
    case LEGSYNC_ACAO_PARAR:
      if (L.audPedido) { audsync_cancelar(); L.audPedido = 0; }
      legref_cancelar(L.ref); L.refPedido = 0;
      autosync_cancelar(L.sync, 0);
      L.querModo = -1; L.reenviar = 0; ok = 1;
      break;
  }
  if (acao & (LEGSYNC_ACAO_RAPIDA | LEGSYNC_ACAO_COMPLETA | LEGSYNC_ACAO_AUDIO | LEGSYNC_ACAO_OUTRA)) {
    // Requested by hand: the pill shows "Sincronizando…" right away and the result at the end; a refusal also shows up (before it was silence).
    const char *nome = acao == LEGSYNC_ACAO_RAPIDA ? "rapida" : acao == LEGSYNC_ACAO_COMPLETA ? "completa" :
                       acao == LEGSYNC_ACAO_AUDIO ? "audio" : "outra";
    L.manualFase = ok ? 1 : 3; L.manualLog = L.manualFase;
    if (L.autoFase == 1 && ok) { L.autoFase = 0; L.autoEtapa = 9; L.autoPend = 0; }   // a mao assume
    printf("[legsync] manual: %s -> %s (%s)\n", nome, ok ? "aceita" : "recusada",
           ok ? "trabalhando" : !dona() ? "legenda nao e externa" : !L.ref ? "sem referencia nesta plataforma" :
           L.semOutra ? "sem outra faixa" : "estado atual nao permite");
    fflush(stdout);
    __atomic_add_fetch(&manualSeq, 1u, __ATOMIC_RELEASE);
  }
  pthread_mutex_unlock(&M);
  return ok;
}

unsigned legsync_manual_seq(void) { return __atomic_load_n(&manualSeq, __ATOMIC_ACQUIRE); }

// SECOND SUBTITLE (slot 1). One step per frame, with M. The second one is external by construction (legenda2.c); it is corrected against
// the same embedded track of the main one, read once per media. Only an ACCEPTED result touches it: a pure offset goes to
// legenda2_definir_offset_auto, scale/segments through the map (posicaoSegunda).
static void segundaPasso(int sensivel) {
  LegendaDocumento *d = legenda2_sessao() && legenda2_estado() == LEG2_ATIVA ? legenda2_documento() : NULL;
  if (d != L.segOrig) {
    soltarSegunda();
    L.segOrig = d; d = NULL;
    if (L.segOrig) {
      int n = 0; const LegendaCue *v = legenda_documento_dados(L.segOrig, &n);
      LegendaDocumentoInfo ni = *legenda_documento_info(L.segOrig);
      ni.sessao = L.sessao;
      L.segDoc = n > 0 ? legenda_documento_de_cues(v, n, &ni) : NULL;
      if (!L.segDoc || !autosync_selecionar(L.sync, 1, L.segDoc)) {
        legenda_documento_liberar(L.segDoc); L.segDoc = NULL;
      }
    } else autosync_selecionar(L.sync, 1, NULL);
  }
  legenda_documento_liberar(d);
  if (!L.segDoc) return;
  if (!L.segPedido) {
    if (sensivel) return;
    if (L.refDoc) {
      if (autosync_referencia_permitida(L.sync, 1, L.refDoc) &&
          autosync_solicitar(L.sync, 1, L.refDoc, NULL)) L.segPedido = 1;
      else L.segPedido = 2;   // no way: stays as it is
    } else if (!L.refPedido && L.ref && L.refMotivo == LEGREF_OK) iniciarColeta();
    return;
  }
  {
    AutoSyncResultado e = autosync_estado(L.sync, 1);
    if (sensivel && e.estado == AUTOSYNC_ANALYSING) { autosync_cancelar(L.sync, 1); L.segPedido = 0; return; }
    legenda2_definir_offset_auto(e.estado == AUTOSYNC_ACCEPTED && e.tipo == AUTOSYNC_T_OFFSET ? autosync_offset_ms(L.sync, 1) : 0);
  }
}

void legsync_passo(const char *url, double pos, double folga, int sensivel, unsigned agora) {
  (void)pos;
  pthread_mutex_lock(&M);
  if (!L.criado) { pthread_mutex_unlock(&M); return; }
  // Source switch mid-session: another media, another generation. The person's subtitle choice stays; the reference and the automatic offset do not.
  if (url && *url && fnv(url) != L.urlHash) novaSessao(url, 1);
  if (L.refPedido) {
    LegRefStatus st = legref_status(L.ref);
    if (st.pedido == L.refPedido) {
      if (st.faixa) { L.ultimaFaixa = st.faixa; snprintf(L.idiomaRef, sizeof L.idiomaRef, "%s", st.idioma); }
      if (st.fase == LEGREF_PRONTO) {
        L.refDoc = legref_tomar(L.ref, L.refPedido);
        L.refFaixa = st.faixa; L.bytesSessao += st.bytes; L.refPedido = 0;
        if (!L.refDoc) { L.refMotivo = LEGREF_INCOMPLETO; L.querModo = -1; }
      } else if (st.fase == LEGREF_INDISPONIVEL || st.fase == LEGREF_CANCELADO) {
        L.refMotivo = st.motivo; L.bytesSessao += st.bytes; L.refPedido = 0; L.querModo = -1;
        if (st.motivo == LEGREF_SEM_FAIXA && L.nExcl > 0) L.semOutra = 1;
      }
    }
  }
  // F06: listening to the audio. Seek/buffer pauses (the window starts again later); the ready window becomes the pair of documents that goes to the engine.
  audsync_passo();
  if (L.audPedido) {
    AudSyncStatus st = audsync_status();
    if (st.pedido != L.audPedido) L.audPedido = 0;
    else if (st.fase == AUDSYNC_PRONTO) {
      LegendaDocumento *r = NULL, *c = NULL;
      if (audsync_tomar(L.audPedido, &r, &c)) {
        legenda_documento_liberar(L.audRef); legenda_documento_liberar(L.audRec);
        L.audRef = r; L.audRec = c;
        L.audPedido = 0;
        if (!sensivel && dona()) solicitarAudio(); else L.reenviar = 1;
      }
    } else if (st.fase == AUDSYNC_FALHOU) {
      L.audFalha = st.motivo; L.audPedido = 0;
      fprintf(stderr, "[legsync] audio_sync rejected reason=%s restarts=%d dropped=%ld\n",
              audsync_motivo(st.motivo), st.reinicios, st.descartados);
    } else audsync_pausar(sensivel);
  }
  // CAP OF THE AUTOMATIC PLAN, WITHOUT PROGRESS. On the owner's TV the line "Sincronizacao automatica" stayed at "Sincronizando…" forever
  // when the reference never arrived (partial read hung, audio with no speech): the plan gives up with the subtitle applied as it is
  // ("Nao deu para sincronizar"). The cap counted 45 s FROM THE START, and a feature film's reference costs one Range per line (~1300) at
  // most LS_RITMO per second: more than 2 minutes in the best case. The cap always won in the middle of the read, cancelled what had
  // already arrived, and no film synced (owner, 04/10: "in every film it says it is ok and it is out of sync";
  // tests/legsync.c 12g). Now the clock restarts at each real step (Range read, new track, listening, analysis, download): only a step
  // that is STOPPED for LS_AUTO_TETO_MS gives up.
  if (L.autoFase == 1) {
    long long marca = (long long)L.autoEtapa * 1000003LL + L.primFase * 7919LL + (L.refDoc != NULL) * 104729LL +
                      (long long)L.refPedido * 15485863LL + L.solicitou * 31LL + L.nAutoTent * 524287LL;
    if (L.refPedido) { LegRefStatus st = legref_status(L.ref); marca += st.pedidos * 3LL + st.feitos * 131071LL; }
    if (L.audPedido) { AudSyncStatus st = audsync_status(); marca += (long long)st.progresso * 8191LL + st.fase; }
    // A PAUSED read on purpose (short seek/buffer, slow network: C9 12/10 with 2-12 s of buffer) is not a stopped step: the cap only runs
    // while it actually reads.
    int pausada = L.refPedido && (sensivel || (folga >= 0.0 && folga < LS_FOLGA_MIN));
    if (!L.autoDesde || marca != L.autoMarca || pausada) { L.autoDesde = agora | 1u; L.autoMarca = marca; }
    else if (agora - L.autoDesde > LS_AUTO_TETO_MS) {
      printf("[legsync] automatico: %u s sem progresso (etapa %d, fase %d, ref=%d, pedido=%d); a legenda fica como esta\n",
             LS_AUTO_TETO_MS / 1000u, L.autoEtapa, L.primFase, L.refDoc != NULL, (int)L.refPedido);
      fflush(stdout);
      autoEncerrar("sem progresso");
      L.autoPend = 0; L.autoDesde = 0;
      if (L.refPedido) { legref_cancelar(L.ref); L.refPedido = 0; }
      if (L.audPedido) pararAudio();
      autosync_cancelar(L.sync, 0);
    }
  } else L.autoDesde = 0;
  // Competicao: seek/buffer pausa a leitura; buffer de video curto tambem.
  autoPasso();
  if (autoLigado) segundaPasso(sensivel);
  if (L.autoFase * 3 + L.primFase != L.autoLog) {
    L.autoLog = L.autoFase * 3 + L.primFase;
    printf("[legsync] automatico: %s (etapa %d, legenda %s, referencia %s%s%s)\n",
           L.autoFase == 1 ? "sincronizando" : L.autoFase == 2 ? "sincronizada" : L.autoFase == 3 ? "nao deu" : "sem plano",
           L.autoEtapa, L.primFase == 0 ? "baixando" : L.primFase == 2 ? "incompleta" : "baixada",
           L.refDoc ? "lida" : L.refPedido ? "lendo" : L.ref ? "nenhuma" : "indisponivel nesta plataforma",
           L.autoFase == 3 ? ", motivo " : "",
           L.autoFase == 3 ? (L.refMotivo != LEGREF_OK ? legref_motivo(L.refMotivo) : autosync_motivo(L.autoFalha)) : "");
    fflush(stdout);
  }
  legref_pausar(L.ref, sensivel || (folga >= 0.0 && folga < LS_FOLGA_MIN));
  if (sensivel) {
    AutoSyncResultado e = autosync_estado(L.sync, 0);
    L.calmoDesde = 0;
    if (e.estado == AUTOSYNC_ANALYSING) { autosync_cancelar(L.sync, 0); L.reenviar = 1; }
  } else {
    if (!L.calmoDesde) L.calmoDesde = agora | 1u;
    if (L.audUltimo) {
      if (L.reenviar && L.audRef && agora - L.calmoDesde >= LS_CALMO_MS && dona()) solicitarAudio();
    } else if ((L.reenviar || L.querModo >= 0) && L.refDoc && agora - L.calmoDesde >= LS_CALMO_MS && dona())
      solicitar(L.querModo >= 0 ? L.querModo : L.ultimoModo);
  }
  {
    int pend = L.autoPend, n = L.nAutoTent;
    LegSyncTrocador t = trocador;
    uint64_t tent[LS_AUTO_MAX + 2];
    char idioma[24];
    memcpy(tent, L.autoTent, sizeof tent);
    snprintf(idioma, sizeof idioma, "%s", L.primIdioma);
    L.autoPend = 0;
    if (pend && !t) { L.autoFase = 3; L.autoEtapa = 9; pend = 0; }
    if (pend) L.autoTroca = 1, L.autoVolta = pend == 2;
    pthread_mutex_unlock(&M);
    if (pend) {
      // Fora do lock: o trocador liga a legenda por legsync_primaria_externa.
      char nome[64] = "";
      int ok = t(idioma, tent, n, pend == 2, nome, sizeof nome);
      pthread_mutex_lock(&M);
      if (!ok && L.autoTroca) {
        L.autoTroca = L.autoVolta = 0;
        if (pend == 1 && n > 1) L.autoPend = 2;           // no other candidate: back to the original on the next step
        else { L.autoFase = 3; L.autoEtapa = 9; }
      } else if (ok && pend == 1 && L.autoTrocou) snprintf(L.autoNome, sizeof L.autoNome, "%s", nome);
      pthread_mutex_unlock(&M);
    }
  }
}

static LegSyncMotivo motivoRef(LegRefMotivo m) {
  switch (m) {
    case LEGREF_PLATAFORMA: return LEGSYNC_M_PLATAFORMA;
    case LEGREF_SEM_RANGE: return LEGSYNC_M_SEM_RANGE;
    case LEGREF_REDE: return LEGSYNC_M_REDE;
    case LEGREF_ORCAMENTO: return LEGSYNC_M_ORCAMENTO;
    case LEGREF_SEM_FAIXA: return LEGSYNC_M_SEM_TEXTO;
    default: return LEGSYNC_M_SEM_REFERENCIA;
  }
}

static LegSyncMotivo motivoFalhaAuto(AutoSyncMotivo m) {
  switch (m) {
    case AUTOSYNC_REGION_DISAGREEMENT: return LEGSYNC_M_REGION_DISAGREEMENT;
    case AUTOSYNC_LOW_CONFIDENCE: case AUTOSYNC_AMBIGUOUS: return LEGSYNC_M_CONFIANCA;
    default: return LEGSYNC_M_CONFIANCA;
  }
}

static LegSyncMotivo motivoFalhaAudio(AudSyncMotivo m) {
  switch (m) {
    case AUDSYNC_M_PLATAFORMA: return LEGSYNC_M_AUD_PLATAFORMA;
    case AUDSYNC_M_PASSTHROUGH: return LEGSYNC_M_AUD_PASSTHROUGH;
    case AUDSYNC_M_SEM_FALA: case AUDSYNC_M_CONTINUA: return LEGSYNC_M_AUD_SEM_FALA;
    default: return LEGSYNC_M_CONFIANCA;
  }
}

LegSyncVisao legsync_visao(int slot) {
  LegSyncVisao v; AutoSyncResultado e;
  int audOk, base;
  memset(&v, 0, sizeof v);
  if (slot == 1) {   // second subtitle: only the engine state, no actions
    pthread_mutex_lock(&M);
    if (L.criado && L.segDoc) {
      e = autosync_estado(L.sync, 1);
      if (L.segPedido == 1 && e.estado == AUTOSYNC_ACCEPTED) {
        v.fase = LEGSYNC_ACEITA; v.autoFase = 2; v.offsetAutoMs = e.offsetMs;
      } else if (L.segPedido == 1 && e.estado == AUTOSYNC_REJECTED) {
        v.fase = LEGSYNC_RECUSADA; v.motivo = motivoFalhaAuto(L.autoFalha); v.autoFase = 3;
      } else if (L.segPedido == 2 || (!L.refDoc && !L.refPedido && (!L.ref || L.refMotivo != LEGREF_OK))) {
        v.fase = LEGSYNC_INDISPONIVEL; v.motivo = L.ref ? motivoRef(L.refMotivo) : LEGSYNC_M_PLATAFORMA;
      } else { v.fase = L.refPedido ? LEGSYNC_LENDO : LEGSYNC_ANALISANDO; v.autoFase = 1; }
      v.offsetTotalMs = legenda2_offset_total();
    } else { v.fase = LEGSYNC_INDISPONIVEL; v.motivo = LEGSYNC_M_SEM_EXTERNA; }
    pthread_mutex_unlock(&M);
    return v;
  }
  if (slot != 0) { v.fase = LEGSYNC_DEPOIS; return v; }
  pthread_mutex_lock(&M);
  if (!L.criado) { v.motivo = LEGSYNC_M_SEM_EXTERNA; goto fim; }
  snprintf(v.idiomaRef, sizeof v.idiomaRef, "%s", L.idiomaRef);
  v.autoFase = L.autoFase; v.autoTrocou = L.autoTrocou;
  v.autoDesligado = !autoLigado; v.falhaDownload = L.falhaDownload;
  snprintf(v.autoNome, sizeof v.autoNome, "%s", L.autoNome);
  // F06: only with the setting on does the audio show up (offered or with the reason).
  v.motivoAudio = L.audLigado ? motivoAudio() : LEGSYNC_M_NENHUM;
  audOk = L.audLigado && v.motivoAudio == LEGSYNC_M_NENHUM;
  base = (L.ref ? LEGSYNC_ACAO_RAPIDA | LEGSYNC_ACAO_COMPLETA : 0) | (audOk ? LEGSYNC_ACAO_AUDIO : 0);
  v.audio = L.audUltimo;
  if (L.primTipo == 2) { v.motivo = LEGSYNC_M_EMBUTIDA; goto fim; }
  if (L.primTipo != 1) { v.motivo = LEGSYNC_M_SEM_EXTERNA; goto fim; }
  if (!L.ref && !audOk && !L.audUltimo) { v.motivo = LEGSYNC_M_PLATAFORMA; goto fim; }
  if (L.primFase == 0) { v.fase = LEGSYNC_AGUARDANDO; goto fim; }
  if (L.primFase == 2) { v.motivo = LEGSYNC_M_EXTERNA_INCOMPLETA; goto fim; }
  if (!dona()) { v.motivo = LEGSYNC_M_SEM_EXTERNA; goto fim; }
  e = autosync_estado(L.sync, 0);
  v.offsetTotalMs = autosync_offset_ms(L.sync, 0);
  if (L.audPedido) {
    AudSyncStatus st = audsync_status();
    v.acoes = LEGSYNC_ACAO_PARAR;
    if (st.fase == AUDSYNC_OUVINDO) {
      v.fase = st.pausado ? LEGSYNC_PAUSADA : LEGSYNC_OUVINDO; v.progresso = st.progresso;
    } else v.fase = LEGSYNC_ANALISANDO;   // alinhando / entregando a engine
    goto fim;
  }
  if (L.reenviar) { v.fase = LEGSYNC_PAUSADA; v.acoes = LEGSYNC_ACAO_PARAR; goto fim; }
  if (L.refPedido) {
    LegRefStatus st = legref_status(L.ref);
    v.fase = LEGSYNC_LENDO; v.acoes = LEGSYNC_ACAO_PARAR;
    v.progresso = st.total > 0 ? st.feitos * 100 / st.total : 0;
    goto fim;
  }
  if (e.estado == AUTOSYNC_ANALYSING || (L.querModo >= 0 && L.refDoc)) {
    v.fase = LEGSYNC_ANALISANDO; v.acoes = LEGSYNC_ACAO_PARAR; goto fim;
  }
  if (e.estado == AUTOSYNC_ACCEPTED && !L.desfeita) {
    v.fase = LEGSYNC_ACEITA; v.offsetAutoMs = e.offsetMs;
    v.acoes = LEGSYNC_ACAO_DESFAZER | (L.semOutra || L.audUltimo || !L.ref ? 0 : LEGSYNC_ACAO_OUTRA);
    goto fim;
  }
  v.acoes = base;
  if (L.desfeita) {
    v.fase = LEGSYNC_DESFEITA; v.acoes |= L.semOutra || L.audUltimo || !L.ref ? 0 : LEGSYNC_ACAO_OUTRA; goto fim;
  }
  if (L.audUltimo && L.audFalha != AUDSYNC_M_OK) {
    v.motivo = motivoFalhaAudio(L.audFalha);
    v.fase = v.motivo == LEGSYNC_M_AUD_PASSTHROUGH || v.motivo == LEGSYNC_M_AUD_PLATAFORMA
           ? LEGSYNC_INDISPONIVEL : LEGSYNC_RECUSADA;
    goto fim;
  }
  if (L.semOutra) { v.fase = LEGSYNC_INDISPONIVEL; v.motivo = LEGSYNC_M_SEM_OUTRA; v.acoes = audOk ? LEGSYNC_ACAO_AUDIO : 0; goto fim; }
  if (L.solicitou && e.estado == AUTOSYNC_REJECTED) {
    v.fase = LEGSYNC_RECUSADA; v.motivo = motivoFalhaAuto(e.motivo);
    if (!L.audUltimo && L.ref) v.acoes |= LEGSYNC_ACAO_OUTRA;
    goto fim;
  }
  if (!L.refDoc && L.refMotivo != LEGREF_OK && L.refMotivo != LEGREF_PARADO) {
    v.fase = LEGSYNC_INDISPONIVEL; v.motivo = motivoRef(L.refMotivo);
    // TRACK failure (no duration, incomplete): another track may serve. FILE/server failure: just try again (network) or nothing.
    v.acoes = (L.refMotivo == LEGREF_SEM_DURACAO || L.refMotivo == LEGREF_INCOMPLETO) ? LEGSYNC_ACAO_OUTRA
            : L.refMotivo == LEGREF_REDE ? LEGSYNC_ACAO_RAPIDA : 0;
    if (audOk) v.acoes |= LEGSYNC_ACAO_AUDIO;
    goto fim;
  }
  v.fase = LEGSYNC_PRONTA;
fim:
  if (v.autoFase == 3 && v.motivo == LEGSYNC_M_NENHUM && L.autoFalha != AUTOSYNC_OK)
    v.motivo = motivoFalhaAuto(L.autoFalha);
  if (L.manualFase == 1) {
    if (v.fase == LEGSYNC_ACEITA) L.manualFase = 2;
    else if (v.fase == LEGSYNC_RECUSADA || v.fase == LEGSYNC_INDISPONIVEL || v.fase == LEGSYNC_DESFEITA) L.manualFase = 3;
  }
  if (L.manualFase != L.manualLog) {
    L.manualLog = L.manualFase;
    printf("[legsync] manual: %s\n", L.manualFase == 2 ? "sincronizada" : "nao deu"); fflush(stdout);
  }
  v.manualFase = L.manualFase;
  pthread_mutex_unlock(&M);
  return v;
}
