// AutoSync subtitle session (src/legsync.c): generation, download of the main one,
// real embedded reference (MKV from ffmpeg), offset applied ONCE, undo, another
// reference, seek, source change, owner change and teardown.
//   bash tests/legsync.sh     SANITIZE=1 / SANITIZE=thread
#include "legsync.h"
#include "nvtmp.h"
#include "legenda2.h"
#include "autosync.h"
#include "legref.h"
#include "rede.h"
#include <assert.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *DIR;
// legsyncui.c (provider of the F04 picker) without SDL: stubs for what it calls.
#include "legendasui.h"
static LegendasSyncProvider prov; static int provLigado;
void legendasui_definir_sync(const LegendasSyncProvider *p) { provLigado = p != NULL; if (p) prov = *p; }
const char *i18n(const char *s) { return s; }
void plrui_decimal(char *s) { (void)s; }
static const char *canalId = "";
const char *player_id_canal(void) { return canalId; }
static int capacidades = REDE_CAP_JOB;
unsigned rede_pedido_capacidades(void) { return (unsigned)capacidades; }
static int httpTeste, httpCancelar;
static unsigned char *lerMkv(void *, const char *, long long, long, long *, int *, int (*)(void *), void *);
int rede_pedir(const RedePedido *p, RedeResposta *r) {
  memset(r, 0, sizeof *r);
  if (!httpTeste) { r->erro = REDE_INDISPONIVEL; return 0; }
  if (httpCancelar) { r->status = 206; r->erro = REDE_CANCELADO; r->curl_erro = 42; return 0; }
  long long ini, fim; long n;
  assert(sscanf(p->cabecalhos[0], "Range: bytes=%lld-%lld", &ini, &fim) == 2);
  r->corpo = (char *)lerMkv(NULL, p->url, ini, (long)(fim - ini + 1), &n, &r->status, p->parar, p->parar_usuario);
  r->n_corpo = r->corpo ? (size_t)n : 0;
  r->erro = r->corpo ? REDE_OK : REDE_CANCELADO;
  return r->erro == REDE_OK;
}
void rede_resposta_limpar(RedeResposta *r) { free(r->corpo); free(r->cabecalhos); r->corpo = r->cabecalhos = NULL; }

static char *arquivo(const char *nome, long *n) {
  char c[700]; FILE *f; char *b; long t;
  snprintf(c, sizeof c, "%s/%s", DIR, nome); f = fopen(c, "rb"); if (!f) return NULL;
  fseek(f, 0, SEEK_END); t = ftell(f); fseek(f, 0, SEEK_SET);
  b = malloc((size_t)t + 1); if (fread(b, 1, (size_t)t, f) != (size_t)t) { fclose(f); free(b); return NULL; }
  fclose(f); b[t] = 0; if (n) *n = t; return b;
}
// Download of the SECOND subtitle (legenda2.c), the same "ext://0/arquivo".
static int baixar2(const char *url, long maxBytes, unsigned prazoMs, int (*parar)(void *), void *u,
                   char **corpo, long *n) {
  char nome[200]; int ms; (void)maxBytes; (void)prazoMs; (void)parar; (void)u;
  if (sscanf(url, "ext://%d/%199s", &ms, nome) != 2) return 1;
  *corpo = arquivo(nome, n); return *corpo == NULL;
}
// Download da legenda externa (legenda.c): "ext://atraso_ms/arquivo".
static _Atomic int downloads;
char *rede_baixar_bin(const char *url, int segundos, long *n) {
  downloads++;
  int ms = 0; char nome[200]; (void)segundos;
  if (sscanf(url, "ext://%d/%199s", &ms, nome) != 2) return NULL;
  if (ms) usleep((useconds_t)ms * 1000);
  return arquivo(nome, n);
}

static _Atomic int travar, atrasoLeitorUs;   // written by the test, read by the legref thread
static int pedidosLeitor, paradas;   // paradas: leituras soltas pelo `parar` (cancelamento)
static pthread_mutex_t LM = PTHREAD_MUTEX_INITIALIZER;
static unsigned char *lerMkv(void *u, const char *url, long long ini, long n, long *tam, int *status,
                             int (*parar)(void *), void *pu) {
  const char *nome = strrchr(url, '/'); char c[700]; FILE *f; unsigned char *b; long long total;
  (void)u;
  pthread_mutex_lock(&LM); pedidosLeitor++; pthread_mutex_unlock(&LM);
  while (travar && !parar(pu)) usleep(1000);
  if (atrasoLeitorUs) usleep((useconds_t)atrasoLeitorUs);
  if (parar(pu)) { pthread_mutex_lock(&LM); paradas++; pthread_mutex_unlock(&LM); return NULL; }
  snprintf(c, sizeof c, "%s/%s", DIR, nome ? nome + 1 : url);
  f = fopen(c, "rb"); if (!f) { *status = 404; return NULL; }
  fseek(f, 0, SEEK_END); total = ftell(f);
  if (ini + n > total) n = (long)(total - ini);
  b = malloc((size_t)n + 1); fseek(f, (long)ini, SEEK_SET); *tam = (long)fread(b, 1, (size_t)n, f); fclose(f);
  *status = 206; return b;
}

static unsigned agora = 1000;
#define LS_AUTO_TETO_TESTE 45000u   // src/legsync.c LS_AUTO_TETO_MS
static void passo(const char *url, int sensivel) { agora += 50; legsync_passo(url, 30.0, 60.0, sensivel, agora); }
static LegSyncVisao esperarFase(const char *url, LegSyncFase f) {
  LegSyncVisao v;
  for (int i = 0; i < 4000; i++) { passo(url, 0); v = legsync_visao(0); if (v.fase == f) return v; usleep(1000); }
  fprintf(stderr, "esperava fase %d, ficou %d motivo %d\n", f, v.fase, v.motivo);
  assert(!"timeout");
  return v;
}

static const char *MKV = "https://cdn.example/a/ff.mkv";
static const char *MKV2 = "https://cdn.example/b/mm.mkv";


// --- R4: trocador de teste (faixas.c de mentira) ---------------------------------
static const char *cand[8]; static int nCand, trocas, voltou; static const char *candIdioma = "pt";
static const char *MKV3 = "https://cdn.example/c/semcues.mkv";
static int trocadorTeste(const char *idioma, const uint64_t *tent, int n, int voltar, char *nome, unsigned tam) {
  char url[300];
  if (voltar) { voltou++; snprintf(nome, tam, "orig"); legsync_primaria_externa("ext://0/ext_ruim.srt", "pt", "Ruim"); return 1; }
  if (strcmp(idioma, candIdioma)) return 0;
  for (int i = 0; i < nCand; i++) {
    snprintf(url, sizeof url, "ext://0/%s", cand[i]);
    int jaFoi = 0; for (int k = 0; k < n; k++) if (tent[k] == legsync_hash_url(url)) jaFoi = 1;
    if (jaFoi) continue;
    trocas++;
    snprintf(nome, tam, "Prov-%s", cand[i]);
    legsync_primaria_externa(url, idioma, "Prov");
    return 1;
  }
  return 0;
}
// Cues with irregular duration and gap: no delay matches the reference.
static void gerarRuim(const char *nome) {
  char c[700]; FILE *f; unsigned x = 12345u; double t = 5.0;
  snprintf(c, sizeof c, "%s/%s", DIR, nome); f = fopen(c, "wb"); assert(f);
  for (int i = 1; i <= 160; i++) {
    double d; int h, m, s, ms, h2, m2, s2, ms2;
    x = x * 1103515245u + 12345u; t += 0.4 + (double)((x >> 16) % 5000) / 1000.0;
    x = x * 1103515245u + 12345u; d = 0.3 + (double)((x >> 16) % 3000) / 1000.0;
    h = (int)(t / 3600); m = (int)(t / 60) % 60; s = (int)t % 60; ms = (int)((t - (int)t) * 1000);
    h2 = (int)((t + d) / 3600); m2 = (int)((t + d) / 60) % 60; s2 = (int)(t + d) % 60; ms2 = (int)(((t + d) - (int)(t + d)) * 1000);
    fprintf(f, "%d\n%02d:%02d:%02d,%03d --> %02d:%02d:%02d,%03d\nTexto qualquer %d\n\n", i, h, m, s, ms, h2, m2, s2, ms2, i);
  }
  fclose(f);
}
static LegSyncVisao esperarAuto(const char *url, int autoFase) {
  LegSyncVisao v;
  for (int i = 0; i < 6000; i++) { passo(url, 0); v = legsync_visao(0); if (v.autoFase == autoFase) return v; usleep(1000); }
  fprintf(stderr, "esperava autoFase %d, ficou %d (fase %d motivo %d)\n", autoFase, v.autoFase, v.fase, v.motivo);
  assert(!"timeout");
  return v;
}

// The reference document in `t` is what the person sees with the total offset.
static void conferirNaTela(int total) {
  long n; char *b = arquivo("emb.srt", &n); LegendaDocumentoInfo i = { .flags = LEGENDA_DOC_COMPLETO };
  LegendaDocumento *emb = legenda_documento_bytes(b, n, &i); int casou = 0;
  free(b);
  for (double t = 30; t < 590; t += 0.37) {
    LegendaCue a, e;
    int na = legenda_cues(t, total, &a, 1), ne = legenda_documento_cues(emb, t, 0, &e, 1);
    if (na && ne) {
      // A externa e a traducao "Fala traduzida numero N"; o embutido "Line number N".
      int x = -1, y = -2; sscanf(a.texto, "Fala traduzida numero %d", &x); sscanf(e.texto, "Line number %d", &y);
      if (x != y) fprintf(stderr, "t=%.2f '%s' x '%s'\n", t, a.texto, e.texto);
      assert(x == y); casou++;
    }
  }
  assert(casou > 50);
  legenda_documento_liberar(emb);
}

// The same for the 2 h FILM (filme_emb.srt x filme_ext_mais2500.srt).
static void conferirFilme(int total) {
  long n; char *b = arquivo("filme_emb.srt", &n); LegendaDocumentoInfo i = { .flags = LEGENDA_DOC_COMPLETO };
  LegendaDocumento *emb = legenda_documento_bytes(b, n, &i); int casou = 0, errou = 0;
  free(b);
  for (double t = 60; t < 7150; t += 1.37) {
    LegendaCue a, e;
    int na = legenda_cues(t, total, &a, 1), ne = legenda_documento_cues(emb, t, 0, &e, 1);
    if (na && ne) {
      int x = -1, y = -2; sscanf(a.texto, "Fala traduzida numero %d", &x); sscanf(e.texto, "Film line %d", &y);
      if (x == y) casou++; else errou++;
    } else if (na != ne) errou++;
  }
  if (errou) fprintf(stderr, "filme: %d instantes com a fala errada na tela (offset %d)\n", errou, total);
  assert(casou > 500 && !errou);
  legenda_documento_liberar(emb);
}

// The narration island (legsync_pil_passo): short "Sincronizando…", closed
// while it runs, ONE final notice (ok or not synced), nothing on cancel.
static LegSyncVisao pv(int fase, int autoFase) { LegSyncVisao x; memset(&x, 0, sizeof x); x.fase = fase; x.autoFase = autoFase; x.offsetAutoMs = 2500; return x; }
static void pilula_sequencia(int fim, int ok, int cancela) {
  LegSyncPil p; char t[200]; unsigned now = 1000; int r, aberturas = 0, ant = 0, visivel;
  LegSyncVisao rodando = pv(LEGSYNC_LENDO, 1), v;
  memset(&p, 0, sizeof p); t[0] = 0;
  p.rastreia = 1; p.estado = LEGSYNC_PIL_PROCURANDO; p.desde = now; p.iniciou = now;
  // Procurando -> Sincronizando
  now += 1000; LegSyncVisao ag = pv(LEGSYNC_AGUARDANDO, 0); legsync_pil_passo(&p, &ag, now, "OS", t, sizeof t); assert(p.estado == LEGSYNC_PIL_PROCURANDO);
  now += 100; legsync_pil_passo(&p, &rodando, now, "OS", t, sizeof t); assert(p.estado == LEGSYNC_PIL_SINCRONIZANDO);
  // 3 s later the island closes (wait) and stays closed for minutes
  now += LEGSYNC_PIL_SINC_MS - 1; legsync_pil_passo(&p, &rodando, now, "OS", t, sizeof t); assert(p.estado == LEGSYNC_PIL_SINCRONIZANDO);
  now += 2; r = legsync_pil_passo(&p, &rodando, now, "OS", t, sizeof t);
  assert((r & LEGSYNC_PIL_ESCONDEU) && p.estado == LEGSYNC_PIL_OFF && p.espera);
  for (int i = 0; i < 400; i++) {
    now += 500; r = legsync_pil_passo(&p, &rodando, now, "OS", t, sizeof t);
    assert(!r && p.estado == LEGSYNC_PIL_OFF);   // nenhuma reabertura intermediaria
  }
  if (cancela) {
    v = pv(LEGSYNC_INDISPONIVEL, 0);
    for (int i = 0; i < 20; i++) { now += 500; r = legsync_pil_passo(&p, &v, now, "OS", t, sizeof t); assert(!r && p.estado == LEGSYNC_PIL_OFF); }
    assert(!p.espera); return;
  }
  v = ok ? pv(LEGSYNC_ACEITA, 2) : pv(LEGSYNC_RECUSADA, fim);
  now += 500; r = legsync_pil_passo(&p, &v, now, "OS", t, sizeof t);
  assert((r & LEGSYNC_PIL_FINAL_TARDE) && p.estado == LEGSYNC_PIL_APLICADA && !p.espera);
  assert(p.final == (ok ? 1 : 0));
  // lookup +2500 (earlier) is shown in the user's delay sign: -2,50 s
  assert(ok ? strstr(t, "sincronizada") && strstr(t, "-2") : strstr(t, "n\xc3\xa3o sincronizada"));
  // the notice stays for the normal time and goes away; no new opening
  unsigned dur = ok ? LEGSYNC_PIL_APLICADA_MS : LEGSYNC_PIL_SEMSYNC_MS;
  now += dur - 10; r = legsync_pil_passo(&p, &v, now, "OS", t, sizeof t); assert(!(r & LEGSYNC_PIL_ZERAR));
  now += 20; r = legsync_pil_passo(&p, &v, now, "OS", t, sizeof t); assert(r & LEGSYNC_PIL_ZERAR);
}

// TCL regressions 10/10.
static void regressaoTcl(int caso) {
  LegSyncVisao v; char texto[200]; const char *rot[8];
  LegSyncPil p = { .rastreia = 1, .estado = LEGSYNC_PIL_PROCURANDO, .desde = 1, .iniciou = 1 };
  legsync_ui_ligar(); legsync_definir_trocador(trocadorTeste);
  if (caso == 1) {
    legsync_auto_habilitar(0); legsync_iniciar(MKV);
    legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "Escolhida");
    v = esperarFase(MKV, LEGSYNC_PRONTA);
    for (int k = 0; k < 80; k++) passo(MKV, 0);
    assert(!v.autoFase && pedidosLeitor == 0 && trocas == 0 && legsync_offset_ms(320) == -320);
    assert(prov.acoes(0, rot, 8, prov.u) >= 2); // manual menu still reachable
    assert(legsync_pil_passo(&p, &v, 22000, "P", texto, sizeof texto) & LEGSYNC_PIL_ZERAR);
    assert(legsync_acao(LEGSYNC_ACAO_RAPIDA));
    v = esperarFase(MKV, LEGSYNC_ACEITA); assert(abs(v.offsetAutoMs - 2500) <= 25);
    // The second one also does not start collecting when the adjustment is off.
    legsync_encerrar(); legsync_iniciar(MKV); legsync_primaria_outra(1);
    legenda2_definir_baixador(baixar2); legenda2_reiniciar();
    int antes = pedidosLeitor;
    legenda2_escolher("seg", "ext://0/ext_mais2500.srt", "pt", "Addon");
    for (int k = 0; k < 100; k++) { passo(MKV, 0); usleep(1000); }
    assert(pedidosLeitor == antes && legenda2_offset_total() == 0);
    legenda2_encerrar();
    // Turning it off during a read cancels the plan and does not change the choice.
    legsync_auto_habilitar(1); legsync_iniciar(MKV); travar = 1;
    legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "Escolhida");
    esperarFase(MKV, LEGSYNC_LENDO); legsync_auto_habilitar(0); travar = 0;
    for (int k = 0; k < 80; k++) { passo(MKV, 0); usleep(1000); }
    v = legsync_visao(0); assert(!v.autoFase && v.fase == LEGSYNC_PRONTA && trocas == 0);
  } else if (caso == 2) {
    const char *sparse = "https://cdn.example/sparse.mkv";
    legsync_auto_habilitar(1); legsync_iniciar(sparse);
    cand[0] = "ext_menos1200.srt"; nCand = 1;
    legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "Escolhida");
    v = esperarAuto(sparse, 3);
    assert(trocas == 0 && voltou == 0 && legsync_offset_ms(300) == -300);
    assert(v.fase == LEGSYNC_RECUSADA); conferirNaTela(2500);
    // If only the EXTERNAL one has few lines, switching to a good one is still allowed.
    legsync_iniciar(MKV); trocas = 0;
    legsync_primaria_externa("ext://0/sparse.srt", "pt", "Curta");
    v = esperarAuto(MKV, 2);
    assert(trocas == 1 && v.autoTrocou && abs(v.offsetAutoMs + 1200) <= 25);
  } else {
    // 20 s adding choice + analysis + switches is NOT a failure of the current download.
    legsync_auto_habilitar(1); legsync_iniciar(MKV);
    legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "Escolhida");
    do { usleep(1000); v = legsync_visao(0); } while (v.fase == LEGSYNC_AGUARDANDO);
    assert(v.fase == LEGSYNC_PRONTA);
    legsync_pil_passo(&p, &v, 1100, "P", texto, sizeof texto);
    legsync_primaria_externa("ext://100/ext_menos1200.srt", "pt", "Trocada");
    v = legsync_visao(0); assert(v.fase == LEGSYNC_AGUARDANDO);
    assert(!(legsync_pil_passo(&p, &v, 22000, "P", texto, sizeof texto) & LEGSYNC_PIL_BAIXAR));
    do { usleep(1000); v = legsync_visao(0); } while (v.fase == LEGSYNC_AGUARDANDO);
    assert(v.fase == LEGSYNC_PRONTA);
    assert(!(legsync_pil_passo(&p, &v, 23000, "P", texto, sizeof texto) & LEGSYNC_PIL_BAIXAR));
    // The island already collapsed when the download of the original fails.
    p.estado = LEGSYNC_PIL_SINCRONIZANDO; p.desde = 19000;
    v = pv(LEGSYNC_LENDO, 1);
    assert(legsync_pil_passo(&p, &v, 23001, "P", texto, sizeof texto) & LEGSYNC_PIL_ESCONDEU);
    assert(p.estado == LEGSYNC_PIL_OFF && p.espera);
    // A real failure comes from the callback, not from an interface clock.
    legsync_primaria_externa("ext://0/inexistente.srt", "pt", "Falhou");
    legsync_definir_trocador(NULL);
    v = esperarAuto(MKV, 3);
    assert(legsync_pil_passo(&p, &v, 24000, "P", texto, sizeof texto) & LEGSYNC_PIL_BAIXAR);
    // pilFalhou and pilZerar (after 8 s) clear tracking/state, but do not wait.
    p.rastreia = 0; p.estado = LEGSYNC_PIL_OFF;
    int avisos = 1;
    for (unsigned t = 32001; t < 33000; t += 16)
      if (p.rastreia || p.espera)
        avisos += !!(legsync_pil_passo(&p, &v, t, "P", texto, sizeof texto) & LEGSYNC_PIL_BAIXAR);
    assert(avisos == 1 && !p.espera);
  }
  legsync_destruir(); printf("TCL regressão %d: ok\n", caso);
}

// Switch proof: external correct, but the window margin leaves only 18 lines.
static LegendaDocumento *janelaLocal(const char *url, uint64_t sessao, const int *excl, int nExcl) {
  (void)url; (void)excl; (void)nExcl;
  long n; char *texto = arquivo("emb.srt", &n); assert(texto);
  LegendaDocumentoInfo info = { .sessao = sessao, .flags = LEGENDA_DOC_COMPLETO | LEGENDA_DOC_JANELA,
    .janelaInicio = 0, .janelaFim = 120, .identidade = "mkv-track:5" };
  LegendaDocumento *todo = legenda_documento_bytes(texto, n, &info); free(texto); assert(todo);
  int total, k = 0; const LegendaCue *v = legenda_documento_dados(todo, &total);
  LegendaCue rec[120]; assert(total <= 120);
  for (int i = 0; i < total; i++) if (v[i].fim <= 120) rec[k++] = v[i];
  assert(k == 20);
  LegendaDocumento *d = legenda_documento_de_cues(rec, k, &info);
  legenda_documento_liberar(todo); return d;
}

int main(int argc, char **argv) {
  LegSyncVisao v; int casos = 0;
  DIR = argc > 1 ? argv[1] : nvt("/nv-legref-fx");
  if (getenv("LEGREF_SESSION")) {
    httpTeste = 1;
    legenda_pre_reiniciar();
    legenda_carregar("ext://20/ext_mais2500.srt");
    usleep(100000);
    legenda_carregar("ext://20/ext_mais2500.srt");
    usleep(100000);
    assert(downloads == 1); /* Session URL cache. */
    legsync_iniciar(MKV);
    legsync_primaria_externa("ext://20/ext_mais2500.srt", "pt", "Subtitle Sync");
    v = esperarAuto(MKV, 2);
    unsigned ger = legenda_geracao();
    legsync_primaria_externa("ext://20/ext_mais2500.srt", "pt", "Subtitle Sync");
    assert(legenda_geracao() == ger && legsync_visao(0).autoFase == 2);
    assert(downloads == 1);
    legsync_destruir();
    httpCancelar = 1;
    LegRef *r = legref_criar(NULL, NULL);
    LegRefOrcamento o = { .maxBytes = 1024 * 1024, .maxPedidos = 10 };
    assert(legref_pedir(r, MKV, 1, "pt", NULL, 0, &o));
    LegRefStatus st;
    for (int i = 0; i < 1000; i++) {
      st = legref_status(r);
      if (st.fase != LEGREF_LENDO) break;
      usleep(1000);
    }
    assert(st.fase == LEGREF_CANCELADO && st.motivo == LEGREF_PARADO);
    legref_destruir(r);
    legenda_pre_reiniciar();
    legenda_carregar("ext://20/ext_mais2500.srt");
    legenda_carregar("ext://20/ext_mais2500.srt");
    usleep(100000);
    assert(downloads == 2); /* New session refetches; concurrent consumers share it. */
    legenda_pre_reiniciar();
    puts("PASS: session URL cache, duplicate pick, HTTP 206 and cancellation reason");
    return 0;
  }
  legsync_teste_leitor(lerMkv, NULL);
  if (getenv("AUTOSYNC_PGS")) {
    const char *pgs = "local:/pgs.mkv";
    legsync_ui_ligar(); legsync_auto_habilitar(1); legsync_audio_habilitar(0);
    legsync_iniciar(pgs); legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "Teste");
    v = esperarAuto(pgs, 3);
    const char *texto = prov.estado(0, prov.u);
    assert(texto && !strcmp(texto, "Sem legenda de texto neste arquivo para usar como refer\xc3\xaancia"));
    char manual[200]; legsync_texto(&v, manual, sizeof manual); assert(!strcmp(manual, texto));
    assert(legsync_offset_ms(320) == -320 && trocas == 0);
    puts("PASS: so PGS, sem audio, motivo curto na linha de sync e no modo manual");
    legsync_destruir(); return 0;
  }
  if (getenv("TCL_CASO")) { regressaoTcl(atoi(getenv("TCL_CASO"))); return 0; }
  legsync_teste_auto(0);   // as secoes 1..11 testam as ACOES manuais; o automatico e a secao 12

  // Before creating and in slot 1: honest.
  assert(legsync_visao(0).fase == LEGSYNC_INDISPONIVEL);
  assert(legsync_offset_ms(250) == -250);
  legsync_iniciar(MKV);
  // Slot 1 without a second subtitle: unavailable, without faking it.
  assert(legsync_visao(1).fase == LEGSYNC_INDISPONIVEL && legsync_visao(1).motivo == LEGSYNC_M_SEM_EXTERNA);
  assert(legsync_visao(0).motivo == LEGSYNC_M_SEM_EXTERNA);
  legsync_primaria_outra(1); assert(legsync_visao(0).motivo == LEGSYNC_M_EMBUTIDA);
  assert(!legsync_acao(LEGSYNC_ACAO_RAPIDA)); casos++;

  // 1. Externa +2,5 s; Rapida le a faixa embutida e aceita +2500.
  legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "Provedor");
  v = esperarFase(MKV, LEGSYNC_PRONTA);
  assert(legsync_offset_ms(250) == -250);          // nothing accepted yet: only the manual one
  assert(legsync_acao(LEGSYNC_ACAO_RAPIDA));
  v = esperarFase(MKV, LEGSYNC_ACEITA);
  assert(abs(v.offsetAutoMs - 2500) <= 25);
  assert(!strcmp(v.idiomaRef, "eng"));
  // Search offset = automatic - person's manual (positive delays, negative
  // advances), ONCE; the manual changes, the automatic stays.
  assert(legsync_offset_ms(250) == -250 + v.offsetAutoMs);
  assert(legsync_offset_ms(-500) == 500 + v.offsetAutoMs);
  assert(legsync_offset_ms(0) == v.offsetAutoMs);
  conferirNaTela(legsync_offset_ms(0));            // a fala certa no instante certo
  casos++;

  // 2. Undo: only the manual one applies again.
  assert(legsync_acao(LEGSYNC_ACAO_DESFAZER));
  v = legsync_visao(0); assert(v.fase == LEGSYNC_DESFEITA && v.offsetAutoMs == 0);
  assert(legsync_offset_ms(250) == -250); casos++;

  // 3. Completed with the same reference (without rereading the file): accepted again.
  { int p0 = pedidosLeitor; assert(legsync_acao(LEGSYNC_ACAO_COMPLETA));
    v = esperarFase(MKV, LEGSYNC_ACEITA); assert(abs(v.offsetAutoMs - 2500) <= 25 && pedidosLeitor == p0); casos++; }

  // 4. Seek durante a analise: cancela, mostra pausada e retoma sozinha.
  { int pegou = 0;
    for (int k = 0; k < 200 && !pegou; k++) {
      legsync_acao(LEGSYNC_ACAO_DESFAZER);
      assert(legsync_acao(LEGSYNC_ACAO_COMPLETA));
      passo(MKV, 1);
      v = legsync_visao(0);
      if (v.fase == LEGSYNC_PAUSADA) pegou = 1;
      else esperarFase(MKV, LEGSYNC_ACEITA);
    }
    assert(pegou);
    assert(legsync_offset_ms(0) == 0);           // nothing applied while paused
    for (int k = 0; k < 10; k++) { passo(MKV, 1); assert(legsync_visao(0).fase == LEGSYNC_PAUSADA); }
    v = esperarFase(MKV, LEGSYNC_ACEITA); assert(abs(v.offsetAutoMs - 2500) <= 25); casos++; }

  // 5. Another reference: ff.mkv has only one text track -> without another, offset zeroed.
  assert(legsync_acao(LEGSYNC_ACAO_OUTRA));
  v = esperarFase(MKV, LEGSYNC_INDISPONIVEL);
  assert(v.motivo == LEGSYNC_M_SEM_OUTRA && v.acoes == 0 && legsync_offset_ms(100) == -100); casos++;

  // 6. Source change in the middle of the session (mm.mkv): new generation, the choice
  //    stays, the automatic one is zeroed; the other track (ASS) serves as reference.
  passo(MKV2, 0);
  v = legsync_visao(0); assert(v.fase == LEGSYNC_PRONTA && legsync_offset_ms(0) == 0);
  // The main one is "pt": track 4 (pt) comes first. It is the external one itself
  // remuxed (+2.5 s), so against it the pair is already together: accepted ~0.
  assert(legsync_acao(LEGSYNC_ACAO_RAPIDA));
  v = esperarFase(MKV2, LEGSYNC_ACEITA); assert(abs(v.offsetAutoMs) <= 25);
  // Another reference: track 3 (English ASS, the one from the video) -> +2500; the caption never.
  assert(legsync_acao(LEGSYNC_ACAO_OUTRA));
  v = esperarFase(MKV2, LEGSYNC_ACEITA); assert(abs(v.offsetAutoMs - 2500) <= 25); casos++;

  // 7. Overlay owner changed from outside (turned off): the automatic one no longer applies.
  legsync_acao(LEGSYNC_ACAO_OUTRA);   // track 4 excluded -> back to nothing
  legsync_primaria_externa("ext://0/ext_menos1200.srt", "en", "Outro");
  esperarFase(MKV2, LEGSYNC_PRONTA);
  assert(legsync_acao(LEGSYNC_ACAO_RAPIDA));
  v = esperarFase(MKV2, LEGSYNC_ACEITA); assert(abs(v.offsetAutoMs + 1200) <= 25);
  legenda_desligar();
  assert(legsync_offset_ms(300) == -300 && legsync_visao(0).motivo == LEGSYNC_M_SEM_EXTERNA); casos++;

  // 8. Late download of an old choice does not become the main one.
  legsync_primaria_externa("ext://300/ext_mais2500.srt", "pt", "Lenta");
  legsync_primaria_externa("ext://0/ext_menos1200.srt", "en", "Rapida");
  esperarFase(MKV2, LEGSYNC_PRONTA);
  usleep(400000);   // a lenta chega agora e e descartada
  assert(legsync_acao(LEGSYNC_ACAO_RAPIDA));
  v = esperarFase(MKV2, LEGSYNC_ACEITA); assert(abs(v.offsetAutoMs + 1200) <= 25); casos++;

  // 9. Reading the reference pauses on seek and with a short buffer.
  legsync_iniciar(MKV);
  legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "P");
  esperarFase(MKV, LEGSYNC_PRONTA);
  atrasoLeitorUs = 3000;
  assert(legsync_acao(LEGSYNC_ACAO_RAPIDA));
  usleep(30000); passo(MKV, 1); usleep(20000);
  { int p0, p1; pthread_mutex_lock(&LM); p0 = pedidosLeitor; pthread_mutex_unlock(&LM);
    for (int k = 0; k < 6; k++) { passo(MKV, 1); usleep(20000); }
    pthread_mutex_lock(&LM); p1 = pedidosLeitor; pthread_mutex_unlock(&LM);
    assert(p1 <= p0 + 1);
    agora += 50; legsync_passo(MKV, 30, 5.0, 0, agora);    // buffer de 5 s: ainda pausa
    usleep(60000);
    pthread_mutex_lock(&LM); assert(pedidosLeitor <= p1 + 1); pthread_mutex_unlock(&LM); }
  atrasoLeitorUs = 0;
  v = esperarFase(MKV, LEGSYNC_ACEITA); casos++;

  // 9b. CANCELLATION with the reference reading STUCK in the middle: close the
  //     player, change the source, change the track (embedded, another external,
  //     turn off). Each one must release the ongoing Range through `parar`, apply
  //     nothing afterwards, and the automatic one must never leak into the new choice.
  for (int caso = 0; caso < 5; caso++) {
    int p0, pa0, ok = 0;
    legsync_iniciar(MKV);
    legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "P");
    esperarFase(MKV, LEGSYNC_PRONTA);
    travar = 1;
    pthread_mutex_lock(&LM); p0 = pedidosLeitor; pa0 = paradas; pthread_mutex_unlock(&LM);
    assert(legsync_acao(LEGSYNC_ACAO_RAPIDA));
    for (int k = 0; k < 2000; k++) {   // o leitor entrou e esta preso
      pthread_mutex_lock(&LM); ok = pedidosLeitor > p0; pthread_mutex_unlock(&LM);
      if (ok) break; usleep(1000);
    }
    assert(ok); passo(MKV, 0); assert(legsync_visao(0).fase == LEGSYNC_LENDO);
    switch (caso) {
      case 0: legsync_encerrar(); break;                         // player fechou
      case 1: passo(MKV2, 0); break;                             // fonte trocou
      case 2: legsync_primaria_outra(1); break;                  // went to the embedded one
      case 3: legsync_primaria_externa("ext://0/ext_menos1200.srt", "en", "Q"); break;  // outra externa
      case 4: legsync_primaria_outra(0); break;                  // desligou
    }
    ok = 0;
    for (int k = 0; k < 2000; k++) {
      pthread_mutex_lock(&LM); ok = paradas > pa0; pthread_mutex_unlock(&LM);
      if (ok) break; usleep(1000);
    }
    assert(ok);                                                  // Range solto pelo cancelamento
    travar = 0;
    for (int k = 0; k < 300; k++) {                              // nothing late gets applied
      passo(caso == 1 ? MKV2 : MKV, 0);
      v = legsync_visao(0);
      assert(v.fase != LEGSYNC_ACEITA && v.fase != LEGSYNC_LENDO && v.fase != LEGSYNC_ANALISANDO);
      assert(legsync_offset_ms(40) == -40);
      usleep(1000);
    }
    if (caso == 0) assert(v.fase == LEGSYNC_INDISPONIVEL && v.motivo == LEGSYNC_M_SEM_EXTERNA);
    if (caso == 1) assert(v.fase == LEGSYNC_PRONTA);             // the person's choice stays
    if (caso == 2) assert(v.motivo == LEGSYNC_M_EMBUTIDA);
    if (caso == 3) assert(v.fase == LEGSYNC_PRONTA);             // a nova escolha, sem automatico herdado
    if (caso == 4) assert(v.motivo == LEGSYNC_M_SEM_EXTERNA);
  }
  // 9c. "Sincronizando..." forever (TV photo, 04/10): reference reading stuck, nothing
  //     closes the plan. Past the ceiling the plan gives up, the subtitle stays as it is
  //     and the state is "failed" (autoFase 3), not "working".
  legsync_teste_auto(1);
  travar = 1;
  legsync_iniciar(MKV);
  legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "P");
  for (int k = 0; k < 40; k++) { passo(MKV, 0); usleep(2000); }
  assert(legsync_visao(0).autoFase == 1);
  agora += 50000;
  passo(MKV, 0);
  assert(legsync_visao(0).autoFase == 3);
  { char t[200]; v = legsync_visao(0);                     // the pill must not say "ok"
    assert(!legsync_pilula_final(&v, "P", t, sizeof t) && strstr(t, "n\xc3\xa3o sincronizada") && legsync_offset_ms(0) == 0); }
  travar = 0; legsync_encerrar(); legsync_teste_auto(0); casos++;
  // Closing the player RIGHT after asking for the analysis (reference already read): the
  // result of the old session never appears in the new session of the same file.
  for (int k = 0; k < 20; k++) {
    legsync_iniciar(MKV);
    legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "P");
    esperarFase(MKV, LEGSYNC_PRONTA);
    assert(legsync_acao(LEGSYNC_ACAO_RAPIDA));
    if (k & 1) esperarFase(MKV, LEGSYNC_ACEITA);
    legsync_encerrar();
    legsync_iniciar(MKV);
    legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "P");
    for (int j = 0; j < 100; j++) {
      passo(MKV, 0); v = legsync_visao(0);
      assert(v.fase != LEGSYNC_ACEITA && legsync_offset_ms(0) == 0);
      usleep(500);
    }
  }
  casos++;

  // 9c. PROVIDER of the subtitle picker (legsyncui.c -> legendasui): a line only in
  // the main slot, only with an external one active, never on live channels; the
  // line's actions are the current ones and executing it runs the chosen one.
  { const char *rot[8]; int n;
    legsync_ui_ligar(); assert(provLigado);
    legsync_iniciar(MKV);
    assert(!prov.estado(0, prov.u) && !prov.estado(1, prov.u));        // no external one: no line
    legsync_primaria_outra(1); assert(!prov.estado(0, prov.u));       // embutida: sem linha
    legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "P");
    esperarFase(MKV, LEGSYNC_PRONTA);
    assert(prov.estado(0, prov.u) && !prov.estado(1, prov.u));         // segundo idioma: depois
    canalId = "xtream:1:2"; assert(!prov.estado(0, prov.u)); canalId = "";
    assert(strstr(prov.estado(0, prov.u), "Pronta"));            // R4: a single line, no menu
    assert(prov.acoes(0, rot, 8, prov.u) == 2);                         // quick and complete stay manual
    assert(prov.acoes(1, rot, 8, prov.u) == 0);
    assert(legsync_acao(LEGSYNC_ACAO_COMPLETA));
    v = esperarFase(MKV, LEGSYNC_ACEITA); assert(abs(v.offsetAutoMs - 2500) <= 25);
    assert(strstr(prov.estado(0, prov.u), "Sincronizada:"));
    n = prov.acoes(0, rot, 8, prov.u);
    assert(n == 2 && !strcmp(rot[0], "Desfazer"));
    prov.executar(0, 0, prov.u);                                        // Desfazer
    assert(legsync_visao(0).fase == LEGSYNC_DESFEITA && legsync_offset_ms(0) == 0);
    prov.executar(0, 99, prov.u);                                       // indice velho: nada
    casos++; }

  // 12. R4: AUTOMATIC SYNC, with the person not operating anything.
  legsync_teste_auto(1);
  gerarRuim("ext_ruim.srt"); gerarRuim("ext_ruim2.srt");
  legsync_definir_trocador(trocadorTeste);
  { const char *rot[8];
    // 12a. The good one on the first try: syncs by itself, without switching anything.
    legsync_iniciar(MKV); trocas = 0;
    legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "Boa");
    v = esperarAuto(MKV, 2);
    assert(v.fase == LEGSYNC_ACEITA && abs(v.offsetAutoMs - 2500) <= 25 && !v.autoTrocou && trocas == 0);
    // What the renderer uses (player.c: legenda_cues(pos, legsync_offset_ms(manual)))
    // is the accepted one, and the pill shows the number that is in effect.
    conferirNaTela(legsync_offset_ms(0));
    { char t[200];
      assert(legsync_pilula_final(&v, "Boa", t, sizeof t) && !strncmp(t, "Legenda sincronizada \xc2\xb7 Boa \xc2\xb7 +2.", 30)); }
    assert(!strcmp(prov.estado(0, prov.u), "Sincronizada"));
    assert(prov.acoes(0, rot, 8, prov.u) == 1 && !strcmp(rot[0], "Desfazer"));
    prov.executar(0, 0, prov.u);
    for (int k = 0; k < 50; k++) passo(MKV, 0);                         // desfeita: nao reinicia sozinha
    v = legsync_visao(0); assert(v.fase == LEGSYNC_DESFEITA && legsync_offset_ms(0) == 0 && trocas == 0);

    // 12b. The chosen one (bad) does not close: switches to another of the same language that syncs.
    legsync_iniciar(MKV); trocas = 0; cand[0] = "ext_mais2500.srt"; nCand = 1;
    legsync_primaria_externa("ext://0/ext_ruim.srt", "pt", "Ruim");
    v = esperarAuto(MKV, 2);
    assert(v.autoTrocou && !strcmp(v.autoNome, "Prov-ext_mais2500.srt") && abs(v.offsetAutoMs - 2500) <= 25);
    assert(trocas == 1 && strstr(prov.estado(0, prov.u), "Prov-ext_mais2500.srt"));

    // 12c. Flickering subtitle rule (C9, 12/10): ONE switch per episode and the one that came in stays,
    //      even without syncing (no going back and flickering).
    legsync_iniciar(MKV); trocas = 0; voltou = 0; cand[0] = "ext_ruim2.srt"; cand[1] = "ext_mais2500.srt"; nCand = 2;
    legsync_primaria_externa("ext://0/ext_ruim.srt", "pt", "Ruim");
    v = esperarAuto(MKV, 3);
    for (int k = 0; k < 200; k++) passo(MKV, 0);
    v = legsync_visao(0);
    assert(trocas == 1 && voltou == 0 && v.autoFase == 3 && v.autoTrocou && legsync_offset_ms(0) == 0);
    assert(v.motivo == LEGSYNC_M_REGION_DISAGREEMENT);
    assert(strstr(prov.estado(0, prov.u), "N\xc3\xa3o deu para sincronizar"));
    assert(prov.acoes(0, rot, 8, prov.u) == 0);

    // 12c2. Candidate with less than half the lines of the original: the original comes back.
    { char c[700]; FILE *f; snprintf(c, sizeof c, "%s/ext_curta.srt", DIR); f = fopen(c, "wb"); assert(f);
      for (int i = 1; i <= 20; i++) fprintf(f, "%d\n00:00:%02d,000 --> 00:00:%02d,500\nCurta %d\n\n", i, i * 2, i * 2, i);
      fclose(f); }
    legsync_iniciar(MKV); trocas = 0; voltou = 0; cand[0] = "ext_curta.srt"; nCand = 1;
    legsync_primaria_externa("ext://0/ext_ruim.srt", "pt", "Ruim");
    v = esperarAuto(MKV, 3);
    assert(trocas == 1 && voltou == 1 && !v.autoTrocou && legsync_offset_ms(0) == 0);

    // 12c3. Subtitle that does not open (incomplete/unreadable): the one on screen stays, no switch.
    { char c[700]; FILE *f; snprintf(c, sizeof c, "%s/ext_lixo.srt", DIR); f = fopen(c, "wb"); assert(f);
      fputs("isto nao e legenda\n", f); fclose(f); }
    legsync_iniciar(MKV); trocas = 0; voltou = 0; cand[0] = "ext_mais2500.srt"; nCand = 1;
    legsync_primaria_externa("ext://0/ext_lixo.srt", "pt", "Lixo");
    v = esperarAuto(MKV, 3);
    assert(trocas == 0 && voltou == 0);

    // 12c4. Short buffer (slow network, C9 12/10: 2-12 s ahead) pauses the reading for longer
    //       than the ceiling: a pause is not "no progress", so the plan does not give up.
    legsync_iniciar(MKV); trocas = 0; nCand = 0;
    legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "Boa");
    for (int k = 0; k < (int)(LS_AUTO_TETO_TESTE / 50u) + 400; k++) {
      agora += 50; legsync_passo(MKV, 30.0, 5.0, 0, agora); usleep(100);
      assert(legsync_visao(0).autoFase != 3);
    }
    v = esperarAuto(MKV, 2);

    // 12d. File without reference (no text track): no way to judge, switches nothing.
    legsync_iniciar(MKV3); trocas = 0; cand[0] = "ext_mais2500.srt"; nCand = 1;
    legsync_primaria_externa("ext://0/ext_ruim.srt", "pt", "Ruim");
    v = esperarAuto(MKV3, 3); assert(trocas == 0 && legsync_offset_ms(0) == 0);
    { char t[200];
      assert(v.motivo == LEGSYNC_M_SEM_REFERENCIA);
      assert(!legsync_pilula_final(&v, "Ruim", t, sizeof t));
      assert(!strcmp(t, "Legenda aplicada · Ruim · não sincronizada (sem legenda embutida para comparar)")); }

    // No text track and non-Matroska sources explain the missing reference (#462).
    { const char *urls[] = { "https://cdn.example/c/video.mkv", "https://cdn.example/c/emb.srt" };
      for (int k = 0; k < 2; k++) { char t[200];
        legsync_iniciar(urls[k]); trocas = 0;
        legsync_primaria_externa("ext://0/ext_ruim.srt", "pt", "Ruim");
        v = esperarAuto(urls[k], 3);
        assert(v.motivo == (k == 0 ? LEGSYNC_M_SEM_TEXTO : LEGSYNC_M_SEM_REFERENCIA));
        assert(trocas == 0 && legsync_offset_ms(0) == 0);
        assert(!legsync_pilula_final(&v, "Ruim", t, sizeof t));
        assert(!strcmp(t, "Legenda aplicada · Ruim · não sincronizada (sem legenda embutida para comparar)")); } }

    // 12e. Another language does not come in: without a candidate in the same language, it goes back by itself at the end.
    legsync_iniciar(MKV); trocas = 0; cand[0] = "ext_mais2500.srt"; nCand = 1; candIdioma = "en";
    legsync_primaria_externa("ext://0/ext_ruim.srt", "pt", "Ruim");
    v = esperarAuto(MKV, 3); assert(trocas == 0); candIdioma = "pt";

    // 12f. REGRESSION "says it is ok and is out of sync" (owner, 04/10).
    //      Real translation: other cut of the lines (joined and split), edges with frame
    //      margin, +2.0 s of video. Up to 2.0 the engine refused (it required every edge to
    //      match) and the subtitle stayed +2 s late. Since 2.1 (1:2/2:1 groups in the dynamic
    //      programming) it SYNCS: the accepted offset is +2.0 s, the renderer draws at video
    //      time t the line that the file has at t + 2.0 s, and the pill says synced.
    { int p0; char t[200];
      pthread_mutex_lock(&LM); p0 = pedidosLeitor; pthread_mutex_unlock(&LM);
      legsync_iniciar(MKV); trocas = 0; nCand = 0;
      legsync_primaria_externa("ext://0/ext_traduzida_mais2000.srt", "pt", "OpenSubtitles");
      v = esperarAuto(MKV, 2);
      pthread_mutex_lock(&LM); assert(pedidosLeitor > p0); pthread_mutex_unlock(&LM);   // leu a referencia
      assert(v.fase == LEGSYNC_ACEITA && abs(v.offsetAutoMs - 2000) <= 150);
      assert(legsync_offset_ms(0) == v.offsetAutoMs && legsync_offset_ms(300) == v.offsetAutoMs - 300);
      assert(legsync_posicao(123.0) == 123.0);                                       // offset puro: sem mapa
      assert(legsync_pilula_final(&v, "OpenSubtitles", t, sizeof t));
      { long n; char *b = arquivo("ext_traduzida_mais2000.srt", &n);
        LegendaDocumentoInfo i = { .flags = LEGENDA_DOC_COMPLETO };
        LegendaDocumento *ext = legenda_documento_bytes(b, n, &i); int vistos = 0;
        free(b);
        for (double x = 30; x < 590; x += 0.41) {
          LegendaCue a, e;
          int na = legenda_cues(x, legsync_offset_ms(0), &a, 1), ne = legenda_documento_cues(ext, x, v.offsetAutoMs, &e, 1);
          assert(na == ne); if (na) { assert(!strcmp(a.texto, e.texto)); vistos++; }
        }
        assert(vistos > 50); legenda_documento_liberar(ext); }
      for (int k = 0; k < 50; k++) passo(MKV, 0);
      v = legsync_visao(0); assert(legsync_pilula_final(&v, "OpenSubtitles", t, sizeof t)); }

    // 12g. REGRESSION "in every film it says it is ok and it is out of sync" (owner, 04/10). A 2 h
    //      feature (1332 lines) with the external one +2.5 s and the embedded one in the MKV. In 2.0
    //      the reference cost ONE Range per line (each line lives in a Cluster) and the TV reads at most LS_RITMO = 8
    //      Ranges/s: the player clock here moves 125 ms per Range, the best case for the TV (no network latency). Before, the
    //      45 s ceiling of the plan hit at about 360 Ranges, cancelled the reading, left the subtitle +2.5 s and the pill
    //      said "Subtitle applied" with the check mark. Now the ceiling only trips WITHOUT PROGRESS: the reading finishes, the engine accepts, the
    //      renderer draws the right line and the pill says "synced".
    { const char *FILME = "https://cdn.example/d/filme.mkv";
      int p0, ranges = 0; unsigned t0; char t[200];
      atrasoLeitorUs = 1500;
      legsync_iniciar(FILME); trocas = 0; nCand = 0;
      pthread_mutex_lock(&LM); p0 = pedidosLeitor; pthread_mutex_unlock(&LM);
      legsync_primaria_externa("ext://0/filme_ext_mais2500.srt", "pt", "OpenSubtitles");
      t0 = agora;
      for (int k = 0; k < 400000; k++) {
        unsigned alvo;
        pthread_mutex_lock(&LM); ranges = pedidosLeitor - p0; pthread_mutex_unlock(&LM);
        alvo = t0 + (unsigned)ranges * 125u + (unsigned)k / 8u;   // 1/LS_RITMO s por Range
        agora = alvo > agora ? alvo : agora + 1;
        legsync_passo(FILME, 30.0, 60.0, 0, agora);
        v = legsync_visao(0);
        if (v.autoFase != 1) break;
        usleep(200);
      }
      atrasoLeitorUs = 0;
      printf("[12g] filme: %d Ranges, relogio do player %u s, autoFase %d, fase %d, offset em vigor %d ms\n",
             ranges, (agora - t0) / 1000u, v.autoFase, v.fase, legsync_offset_ms(0));
      // 2.1: SRT with CueDuration comes from the index itself (head + Cues), without one
      // Range per line: seconds instead of more than 2 min at 8/s.
      assert(ranges <= 6 && agora - t0 < LS_AUTO_TETO_TESTE);
      assert(v.autoFase == 2 && v.fase == LEGSYNC_ACEITA && abs(v.offsetAutoMs - 2500) <= 25);
      assert(legsync_offset_ms(0) == v.offsetAutoMs);
      conferirFilme(legsync_offset_ms(0));                      // a fala certa no instante certo
      assert(legsync_pilula_final(&v, "OpenSubtitles", t, sizeof t) && strstr(t, "sincronizada \xc2\xb7 OpenSubtitles \xc2\xb7 -2."));   // user sign
      legsync_encerrar(); }
    casos++; }
  legsync_teste_auto(0); legsync_definir_trocador(NULL);

  // Janela insuficiente nao julga a externa correta nem autoriza troca.
  legref_fonte_local(janelaLocal); legsync_teste_auto(1);
  legsync_audio_habilitar(0); legsync_iniciar(MKV); trocas = 0; voltou = 0;
  legsync_definir_trocador(trocadorTeste); cand[0] = "ext_menos1200.srt"; nCand = 1;
  legsync_primaria_externa("ext://0/emb.srt", "pt", "Correta");
  v = esperarAuto(MKV, 3);
  printf("janela insuficiente: trocas=%d fase=%d manual=%d\n", trocas, v.autoFase, legsync_offset_ms(320));
  assert(trocas == 0 && voltou == 0 && !v.autoTrocou && v.fase == LEGSYNC_RECUSADA);
  assert(v.offsetAutoMs == 0 && legsync_offset_ms(320) == -320);
  legsync_encerrar(); legref_fonte_local(NULL); legsync_definir_trocador(NULL); legsync_teste_auto(0); casos++;

  // 12h. NEXT EPISODE (Discord 13/10): player_encerrar + player_abrir without URL
  //      (legsync_iniciar("")), the subtitle of ep2 chosen either BEFORE or AFTER the real URL
  //      arrives. The sync of ep2 starts from zero and counts as one from an opening
  //      through the title page.
  legsync_teste_auto(1); legsync_auto_habilitar(1); legsync_audio_habilitar(0);
  legsync_iniciar(MKV2);                               // controle: abrir o ep2 direto
  legsync_primaria_externa("ext://0/ext_menos1200.srt", "pt", "P");
  v = esperarAuto(MKV2, 2); esperarFase(MKV2, LEGSYNC_ACEITA);
  { int ref = legsync_visao(0).offsetAutoMs; legsync_encerrar();
    for (int antes = 0; antes < 2; antes++) {
      legsync_iniciar(MKV);                            // ep1 sincronizado
      legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "P");
      esperarAuto(MKV, 2);
      legsync_encerrar(); legsync_iniciar("");         // app.c: proximo episodio
      if (antes) legsync_primaria_externa("ext://200/ext_menos1200.srt", "pt", "P");   // downloads after the URL arrives
      for (int k = 0; k < 5; k++) passo(MKV2, 0);      // URL do ep2 chega
      if (!antes) legsync_primaria_externa("ext://0/ext_menos1200.srt", "pt", "P");
      v = esperarAuto(MKV2, 2); v = esperarFase(MKV2, LEGSYNC_ACEITA);
      printf("[12h] proximo episodio (legenda %s da URL): offset %d (controle %d)\n", antes ? "antes" : "depois", v.offsetAutoMs, ref);
      assert(abs(v.offsetAutoMs - ref) <= 25 && legsync_offset_ms(0) == v.offsetAutoMs);
      legsync_encerrar();
    } }
  legsync_teste_auto(0); casos++;

  // 13. SECOND SUBTITLE (slot 1, 2.1): the same engine against the same embedded track, alone,
  //     even with the main one embedded. Pure offset goes to the automatic offset of legenda2;
  //     turning the second one off zeroes it.
  { int k;
    legsync_auto_habilitar(1);
    legenda2_definir_baixador(baixar2);
    legsync_iniciar(MKV); legsync_primaria_outra(1);
    legenda2_reiniciar(); legenda2_escolher("seg", "ext://0/ext_mais2500.srt", "pt", "Addon");
    for (k = 0; k < 4000 && legsync_visao(1).fase != LEGSYNC_ACEITA; k++) { passo(MKV, 0); usleep(1000); }
    passo(MKV, 0);   // o aceito chega a legenda2 no passo seguinte
    v = legsync_visao(1);
    assert(v.fase == LEGSYNC_ACEITA && abs(v.offsetAutoMs - 2500) <= 25 && v.autoFase == 2);
    assert(abs(legenda2_offset_total() - 2500) <= 25);
    { char t[200]; legsync_texto_simples(&v, t, sizeof t); assert(!strcmp(t, "Sincronizada")); }
    assert(legsync_visao(0).motivo == LEGSYNC_M_EMBUTIDA);   // a principal nao mudou
    legenda2_desligar(); passo(MKV, 0);
    assert(legenda2_offset_total() == 0 && legsync_visao(1).fase == LEGSYNC_INDISPONIVEL);
    legenda2_encerrar(); legenda2_definir_baixador(NULL);
    casos++; }

  legsync_teste_auto(0);

  // 10. End of session and teardown races: stuck reading, pending download, analysis in
  //     progress, 40 sessions in a row; then destroy with everything running.
  for (int k = 0; k < 40; k++) {
    legsync_iniciar(k & 1 ? MKV : MKV2);
    legsync_primaria_externa(k % 3 ? "ext://0/ext_mais2500.srt" : "ext://20/ext_menos1200.srt", "pt", "P");
    for (int j = 0; j < 30 && legsync_visao(0).fase != LEGSYNC_PRONTA; j++) { passo(k & 1 ? MKV : MKV2, 0); usleep(1000); }
    legsync_acao(k & 2 ? LEGSYNC_ACAO_COMPLETA : LEGSYNC_ACAO_RAPIDA);
    passo(k & 1 ? MKV : MKV2, k % 5 == 0);
    if (k % 4 == 0) legsync_encerrar();
  }
  travar = 1;
  legsync_iniciar(MKV);
  legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "P");
  esperarFase(MKV, LEGSYNC_PRONTA);
  legsync_acao(LEGSYNC_ACAO_RAPIDA); usleep(20000);
  legsync_primaria_externa("ext://200/ext_menos1200.srt", "en", "P");   // download no ar
  legsync_destruir();
  travar = 0;
  assert(legsync_offset_ms(77) == -77 && legsync_visao(0).fase == LEGSYNC_INDISPONIVEL);
  usleep(400000);    // the pending download finishes after the destroy: no effect
  casos++;

  // 11. Platform without a cancellable request: unavailable, without faking it.
  legsync_teste_leitor(NULL, NULL); capacidades = 0;
  legsync_iniciar(MKV);
  legsync_primaria_externa("ext://0/ext_mais2500.srt", "pt", "P");
  for (int j = 0; j < 200 && legsync_visao(0).motivo != LEGSYNC_M_PLATAFORMA; j++) usleep(1000);
  v = legsync_visao(0);
  assert(v.fase == LEGSYNC_INDISPONIVEL && v.motivo == LEGSYNC_M_PLATAFORMA && !legsync_acao(LEGSYNC_ACAO_RAPIDA));
  legsync_destruir(); casos++;
  pilula_sequencia(3, 1, 0); pilula_sequencia(3, 0, 0); pilula_sequencia(1, 0, 1); casos += 3;
  printf("legsync: %d casos ok\n", casos);
  return 0;
}
