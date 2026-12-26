#include "arteurl.h"
// Ver reacao.h.
#include "reacao.h"
#include "atividade.h"
#include "ajustes.h"
#include "anim.h"
#include "botoes.h"
#include "dados.h"
#include "gfx.h"
#include "idioma.h"
#include "ilhaacao.h"
#include "ilha.h"
#include "layout.h"
#include "perfis.h"
#include "player.h"
#include "posplay.h"
#include "text.h"
#include "tex_cache.h"
#include "corviva.h"
#include "trakt.h"
#include "simkl.h"
#include "plrui.h"
#include "recomenda.h"
#include "recresp.h"
#include "teclado.h"
#define NV_ESCALA_TELA   // the whole file measures by the virtual screen (escala.h)
#include "escala.h"
#include "ponteiro.h"
#include "telefonecartao.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// --- card measures ---------------------------------------------------------
// The right margin is the player's (PLR_MARGEM): the card lines up with the end
// of the time bar, which is where the eye already goes at the end of the film.
#define RX_MARGEM NV_ILHA_MARGEM_D   // Casa (2026-12-14): the player margin, it had stayed at 96
#define RX_MAX        400    // reacoes guardadas por perfil

// Casa (11/12/2026): Netflix-style buttons, chosen by the owner: "Not for me", "I liked it", "Loved it!", left to right.
// Trakt gets 3, 7 or 9; "Loved it" weighs more in the Scout (scoutPeso: >=9 is 6, >=7 is 3, <=3 is -3).
static const char *const ROTULO[3] = { "Não é pra mim", "Gostei", "Amei!" };
static const int NOTA_BOTAO[3] = { 3, 7, 9 };
// THE SECOND STEP, only when the title came from a recommendation (owner, 03/10:
// "answer the person whether you liked it or not and send a msg or not"). The
// SAME card, the same pills: no second card stacked on top.
static const char *const ROTULO_MSG[3] = { "Valeu pela dica!", "Escrever mensagem", "Agora não" };
// What travels with "Thanks for the tip!": in the alphabet the server stores
// (a-z0-9 and space, recresp.h), and the translated phrase is only the pill.
#define MSG_RAPIDA "valeu pela dica"
#define MSG_ALFABETO "abcdefghijklmnopqrstuvwxyz0123456789 "

// --- regras puras ----------------------------------------------------------------

int reacao_regra_perguntar(int ehSerie, int temProximo, int proxOutraTemporada,
                           double pos, double dur, double cred) {
  if (dur <= 1.0) return 0;
  if (!ehSerie) return posplay_regra_filme(pos, dur, cred);
  // Meio da temporada: o "A seguir" manda, a pergunta espera o fim dela.
  if (temProximo && !proxOutraTemporada) return 0;
  return player_regra_proximo(pos, dur, cred);
}

int reacao_nota_trakt(int r) {
  return r == REACAO_GOSTEI ? 8 : r == REACAO_MAIS_MENOS ? 5 : r == REACAO_NAO ? 2 : 0;
}

extern const char *cat_tipo_por_imdb(const char *imdb);
static char *campo(char **p);
// --- rating (half star, 1 to 10 = the scale of Trakt and Simkl) ---------------------
//
// notas[-p<N>].txt, per profile: imdb TAB rating TAB epoch. The key is the title's
// bare imdb or "tt:S:E" for the episode. The three buttons of the credits are the
// shortcut: 3, 7 and 9 (Casa 11/12/2026, Netflix-style buttons).
typedef struct { char id[40]; int nota; long long quando; unsigned tags; } Nota;
static Nota notas[RX_MAX];
static int  nNotas, notasPerfil = -999;

static const char *arquivoNotas(void) {
  static char nome[40];
  int p = perfis_ativo();
  if (p <= 0) snprintf(nome, sizeof nome, "notas.txt");
  else snprintf(nome, sizeof nome, "notas-p%d.txt", p);
  return nome;
}

static void carregarNotas(void) {
  char *b, *p;
  if (notasPerfil == perfis_ativo()) return;
  notasPerfil = perfis_ativo();
  nNotas = 0;
  b = dados_ler(arquivoNotas());
  if (!b) return;
  for (p = b; *p && nNotas < RX_MAX;) {
    char *fim = strchr(p, '\n'), *q = p;
    if (fim) *fim = 0;
    if (!strncmp(q, "tt", 2)) {
      Nota n;
      memset(&n, 0, sizeof n);
      snprintf(n.id, sizeof n.id, "%s", campo(&q));
      n.nota = atoi(campo(&q));
      n.quando = atoll(campo(&q));
      n.tags = (unsigned)strtoul(q, NULL, 10) & 32767u;
      if (n.nota >= 1 && n.nota <= 10) notas[nNotas++] = n;
    }
    if (!fim) break;
    p = fim + 1;
  }
  free(b);
}

static Nota *achaNota(const char *id) {
  int i;
  carregarNotas();
  for (i = 0; i < nNotas; i++) if (!strcmp(notas[i].id, id)) return &notas[i];
  return NULL;
}

int reacao_nota(const char *imdb) {
  char id[40];
  Nota *n;
  if (!imdb || !imdb[0]) return 0;
  if (!strchr(imdb, ':')) atividade_id_puro(id, sizeof id, imdb);
  else snprintf(id, sizeof id, "%s", imdb);
  n = achaNota(id);
  return n ? n->nota : 0;
}

static void salvarNota(const char *id, int nota) {
  static char buf[RX_MAX * 64 + 32];
  size_t k = 0;
  int i;
  Nota *n = achaNota(id);
  if (!n) {
    // Casa (2026-12-14): the OLDEST rating by date goes, not whichever sits first in the array: with Simkl imports the
    // array order no longer follows the date, and a plain "drop the first" could discard a recent local rating.
    if (nNotas >= RX_MAX) {
      int velho = 0, j;
      for (j = 1; j < nNotas; j++) if (notas[j].quando < notas[velho].quando) velho = j;
      memmove(notas + velho, notas + velho + 1, sizeof notas[0] * (size_t)(nNotas - velho - 1));
      nNotas--;
    }
    n = &notas[nNotas++];
    memset(n, 0, sizeof *n);
    snprintf(n->id, sizeof n->id, "%s", id);
  }
  n->nota = nota;
  n->quando = (long long)time(NULL);
  for (i = 0; i < nNotas && k < sizeof buf; i++)
    k += (size_t)snprintf(buf + k, sizeof buf - k, "%s\t%d\t%lld\t%u\n", notas[i].id, notas[i].nota, notas[i].quando, notas[i].tags);
  dados_gravar(arquivoNotas(), buf);
}

// Casa (2026-12-14): RATINGS COMING IN FROM SIMKL.
// Merge rule (main thread only, so `notas` needs no lock):
//  - a title with no local rating takes the Simkl one (same 1-10 scale, nothing converted);
//  - a title with a local rating keeps it, unless the Simkl one is more than 2 minutes NEWER (rated again on the
//    Simkl site) and different: then the newer one wins. The margin absorbs the clock skew of our own upload.
//  - cap: the array holds RX_MAX (400). Imports never evict a local rating: they fill the free slots, newest
//    first, and always leave RX_RESERVA free for ratings given on this TV (salvarNota evicts the OLDEST when full).
//    What does not fit is counted in the log line, not lost silently.
//  - NO ECHO: this writes only the local file; it never calls simkl_avaliar, trakt_avaliar, atividade or
//    recresp, so an imported rating is not sent anywhere.
#define RX_RESERVA 20
#define NOTAS_REPETIR_MS (6u * 3600u * 1000u)
static void gravarNotas(void) {
  static char buf[RX_MAX * 64 + 32];
  size_t k = 0;
  int i;
  for (i = 0; i < nNotas && k < sizeof buf; i++)
    k += (size_t)snprintf(buf + k, sizeof buf - k, "%s\t%d\t%lld\t%u\n", notas[i].id, notas[i].nota, notas[i].quando, notas[i].tags);
  dados_gravar(arquivoNotas(), buf);
}

static void mesclarNotasSimkl(const SimklNota *src, int n) {
  int i, novas = 0, atualizadas = 0, semEspaco = 0;
  carregarNotas();
  for (i = 0; i < n; i++) {
    Nota *x = achaNota(src[i].imdb);
    if (x) {
      if (x->nota != src[i].nota && src[i].quandoS > x->quando + 120) {
        x->nota = src[i].nota; x->quando = src[i].quandoS; atualizadas++;
      }
      continue;
    }
    if (nNotas >= RX_MAX - RX_RESERVA) { semEspaco++; continue; }
    memset(&notas[nNotas], 0, sizeof notas[nNotas]);
    snprintf(notas[nNotas].id, sizeof notas[nNotas].id, "%s", src[i].imdb);
    notas[nNotas].nota = src[i].nota;
    notas[nNotas].quando = src[i].quandoS;
    nNotas++; novas++;
  }
  if (novas || atualizadas) gravarNotas();
  printf("[simkl] notas importadas: %d (atualizadas %d, sem espaco %d)\n", novas, atualizadas, semEspaco);
  fflush(stdout);
}

// Per frame from the main loop. Cheap: no network here (the thread is in simkl.c).
// WHEN: right after Simkl is linked or the profile changes, then every 6 h while the app stays open.
static void avisoNotaSoltar(void);   // Casa (2026-12-18): see avisoNota
void reacao_simkl_passo(unsigned agoraMs) {
  static int perfilVisto = -999, ligado, pedindo;
  static unsigned proximoMs, inicioMs;
  static SimklNota lote[SIMKL_NOTAS_MAX];
  avisoNotaSoltar();   // Casa (2026-12-18): every frame, main thread; see avisoNota
  if (!simkl_ativo()) { ligado = 0; pedindo = 0; return; }
  // Casa (2026-12-14): on a profile change wait a few seconds before asking, so the previous profile's batch
  // has been dropped (simkl_esquecer) and can never land in the new profile's file.
  if (perfilVisto != perfis_ativo()) {
    perfilVisto = perfis_ativo(); ligado = 1; pedindo = 0; proximoMs = agoraMs + 3000u;
    return;
  }
  if (!ligado) { ligado = 1; proximoMs = agoraMs; }
  if (!pedindo && (int)(agoraMs - proximoMs) >= 0) {
    pedindo = simkl_notas_pedir();
    inicioMs = agoraMs;
    proximoMs = agoraMs + (pedindo ? NOTAS_REPETIR_MS : 5000u);
  }
  if (pedindo) {
    int n = simkl_notas_pegar(lote, SIMKL_NOTAS_MAX);
    if (n >= 0) { mesclarNotasSimkl(lote, n); pedindo = 0; }
    else if ((unsigned)(agoraMs - inicioMs) > 120000u) { pedindo = 0; proximoMs = agoraMs + 60000u; }   // read failed or was dropped
  }
}

int reacao_nota_para_reacao(int nota) {
  return nota >= 7 ? REACAO_GOSTEI : nota >= 4 ? REACAO_MAIS_MENOS : nota >= 1 ? REACAO_NAO : REACAO_NENHUMA;
}

unsigned reacao_tags(const char *id) {
  Nota *n = id ? achaNota(id) : NULL;
  return n ? n->tags : 0;
}

// --- file, per profile ------------------------------------------------------------
//
// One line per title: imdb TAB state TAB epoch TAB rec TAB media TAB name
// TAB title. The title LAST, as in salvos.c (it may hold anything except
// TAB). State 9 = pending.
typedef struct {
  char imdb[24];
  int  estado;
  long long quando, rec;
  char midia[8];
  char nome[64];
  char titulo[160];
} Reacao;

static Reacao lista[RX_MAX];
static int    nLista;
static int    perfilLido = -999;

static const char *arquivo(void) {
  static char nome[40];
  int p = perfis_ativo();
  if (p <= 0) snprintf(nome, sizeof nome, "reacoes.txt");
  else snprintf(nome, sizeof nome, "reacoes-p%d.txt", p);
  return nome;
}

static void semTab(char *s) { for (; *s; s++) if (*s == '\t' || *s == '\n' || *s == '\r') *s = ' '; }

static char *campo(char **p) {
  char *ini = *p, *t = strchr(ini, '\t');
  if (t) { *t = 0; *p = t + 1; } else *p = ini + strlen(ini);
  return ini;
}

static void carregar(void) {
  char *b, *p;
  if (perfilLido == perfis_ativo()) return;
  perfilLido = perfis_ativo();
  nLista = 0;
  b = dados_ler(arquivo());
  if (!b) return;
  for (p = b; *p && nLista < RX_MAX;) {
    char *fim = strchr(p, '\n'), *q;
    Reacao r;
    if (fim) *fim = 0;
    memset(&r, 0, sizeof r);
    q = p;
    if (*q && *q != '#') {
      snprintf(r.imdb, sizeof r.imdb, "%s", campo(&q));
      r.estado = atoi(campo(&q));
      r.quando = atoll(campo(&q));
      r.rec = atoll(campo(&q));
      snprintf(r.midia, sizeof r.midia, "%s", campo(&q));
      snprintf(r.nome, sizeof r.nome, "%s", campo(&q));
      snprintf(r.titulo, sizeof r.titulo, "%s", q);
      if (!strncmp(r.imdb, "tt", 2) &&
          (r.estado == REACAO_PENDENTE || (r.estado >= -1 && r.estado <= 1)))
        lista[nLista++] = r;
    }
    if (!fim) break;
    p = fim + 1;
  }
  free(b);
}

static void gravar(void) {
  static char buf[RX_MAX * 300 + 64];
  size_t k = 0;
  int i;
  k += (size_t)snprintf(buf, sizeof buf, "# nuvio reacoes v1\n");
  for (i = 0; i < nLista && k < sizeof buf; i++)
    k += (size_t)snprintf(buf + k, sizeof buf - k, "%s\t%d\t%lld\t%lld\t%s\t%s\t%s\n",
                          lista[i].imdb, lista[i].estado, lista[i].quando, lista[i].rec,
                          lista[i].midia, lista[i].nome, lista[i].titulo);
  dados_gravar(arquivo(), buf);
}

static Reacao *achar(const char *imdb) {
  char id[24];
  int i;
  carregar();
  atividade_id_puro(id, sizeof id, imdb);
  for (i = 0; i < nLista; i++) if (!strcmp(lista[i].imdb, id)) return &lista[i];
  return NULL;
}

// Creates or returns the line. Full: the oldest one goes (pending first).
static Reacao *linhaDe(const char *imdb) {
  Reacao *r = achar(imdb);
  if (r) return r;
  if (nLista >= RX_MAX) {
    int i, sai = 0;
    for (i = 0; i < nLista; i++)
      if (lista[i].estado == REACAO_PENDENTE) { sai = i; break; }
    memmove(lista + sai, lista + sai + 1, sizeof lista[0] * (size_t)(nLista - sai - 1));
    nLista--;
  }
  r = &lista[nLista++];
  memset(r, 0, sizeof *r);
  atividade_id_puro(r->imdb, sizeof r->imdb, imdb);
  r->estado = REACAO_NENHUMA;
  return r;
}

int reacao_estado(const char *imdb) {
  Reacao *r = achar(imdb);
  if (!r) return REACAO_NENHUMA;
  if (r->estado == REACAO_PENDENTE &&
      (long long)time(NULL) - r->quando > (long long)REACAO_PENDENTE_DIAS * 86400LL)
    return REACAO_NENHUMA;
  return r->estado;
}

static void marcarPendente(const char *imdb, const char *midia, const char *titulo,
                           long long rec, const char *nome) {
  Reacao *r = achar(imdb);
  if (r && r->estado != REACAO_PENDENTE) return;   // already answered: does not downgrade
  r = linhaDe(imdb);
  r->estado = REACAO_PENDENTE;
  r->quando = (long long)time(NULL);
  r->rec = rec;
  snprintf(r->midia, sizeof r->midia, "%s", midia);
  snprintf(r->nome, sizeof r->nome, "%s", nome ? nome : "");
  snprintf(r->titulo, sizeof r->titulo, "%s", titulo ? titulo : "");
  semTab(r->nome); semTab(r->titulo);
  gravar();
}

// --- o cartao -------------------------------------------------------------------------
static struct {
  int    aberto;
  int    modoDetalhe;            // opened from the page: no count
  char   imdb[24], alvo[40], midia[8], titulo[160], poster[NV_ARTE_URL_MAX], nome[64];
  uint64_t sessao;
  unsigned tags;
  int tagFoco, desfazerFoco, interagiu;
  long long rec;
  int    envia;                  // "will see your answer" only with a real send
  int    foco;
  int    estrelas;               // focus on the star row (UP); DOWN goes back to the pills
  int    nota;                   // 1 to 10 in half stars; 0 = no choice yet
  // Casa (2026-12-18): the "Rating saved" card (step 2) draws the stars, so the arrows must move them (the owner pressed a
  // thumb at the end of a film and then could not change the stars). Moved there, the new value waits here until OK, Back
  // or the count, so each half-star press does not send a rating to Trakt/Simkl.
  int    notaPend;
  // 0 = liked / did not like; 1 = "send a message?" (only with a source rec).
  int    passo;
  int    escrevendo;             // the on-screen keyboard is open because of this card
  // OPENED FROM THE FRIENDS TAB ("Already watched", salvospainel.c): modal, no
  // count, centered on `cx` (the panel) instead of the player's corner.
  int    modoPainel;
  float  cx;
  float  anim, focoA[3], estrelaA, notaA;
  Uint32 desde, varredura;        // key timeout and bounded star sweep
} c;
static char  oferecido[24];      // title already asked about in this player session
// THE PLAYER CLOCK (the `agora` of reacao_player_atualizar). The 8 s count and the
// key that restarts it use the same clock that checks it.
static Uint32 ultimoAgora;
static double durVista, durEstavel;
static int playerT, playerE;
void reacao_player_episodio(int t, int e) { playerT = t; playerE = e; }
#ifdef NV_TOUCH_UI
static TelefoneCartao reacaoTelefone;
static int reacaoTelefoneGeracao;
#endif

int reacao_aberta(void) { return c.aberto; }

static void abrir(const char *imdb, const char *midia, const char *titulo,
                  const char *poster, int detalhe, Uint32 agora) {
  memset(&c, 0, sizeof c);
#ifdef NV_TOUCH_UI
  telefonecartao_limpar(&reacaoTelefone); reacaoTelefoneGeracao++;
#endif
  c.aberto = 1;
  c.foco = 1;   // Casa 11/12/2026: focus starts on "Gostei", the middle button
  c.modoDetalhe = detalhe;
  atividade_id_puro(c.imdb, sizeof c.imdb, imdb);
  snprintf(c.alvo, sizeof c.alvo, "%s", imdb);
  c.sessao = perfis_sessao_geracao();
  { Nota *n = achaNota(c.alvo); c.tags = n ? n->tags : 0; }
  snprintf(c.midia, sizeof c.midia, "%s", midia && !strcmp(midia, "series") ? "series" : "movie");
  snprintf(c.titulo, sizeof c.titulo, "%s", titulo ? titulo : "");
  snprintf(c.poster, sizeof c.poster, "%s", poster ? poster : "");
  c.rec = atividade_origem(c.imdb, c.nome, sizeof c.nome);
  c.envia = atividade_envia();
  c.desde = agora;
  c.cx = -1.0f;
}

// THE ANSWER TO THE SENDER is direct (POST /v1/rec/resposta, recresp.h): it goes
// out with the service compiled in, even with automatic activity turned off. That
// is what makes the phrase "Ana will see your answer" true.
static int respondeAmigo(void) { return c.rec > 0 && recomenda_ativo(); }

// Closes the on-screen keyboard opened by this card (synthetic Back: it is the only
// close that teclado.h offers, and it returns TECLADO_CANCELOU).
static void fecharTeclado(void) {
  if (c.escrevendo && teclado_aberto()) {
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = SDL_KEYDOWN;
    ev.key.keysym.sym = SDLK_ESCAPE;
    teclado_evento(&ev);
    (void)teclado_resultado();
  }
  c.escrevendo = 0;
}

static void salvarNotaPendente(void);
void reacao_fechar(void) {
  fecharTeclado();
  salvarNotaPendente();   // Casa (2026-12-18): the player closing the card keeps stars moved on it, like Back does
  c.aberto = 0;
  oferecido[0] = 0;
  durVista = durEstavel = 0.0;
  playerT = playerE = 0;
}

static const char *const TAGS[] = {
  "Visual", "Trilha", "Atuações", "Roteiro", "Final", "Ritmo lento",
  "Chorei", "Ri muito", "Assustador", "Quero rever", "Superestimado", "Subestimado",
  "Engraçado", "Emocionante", "Previsível"
};
// Display order is independent of the persisted tag bits.
static const int TAG_ORDEM[] = {12, 13, 14, 2, 1, 4, 0, 3, 5, 6, 7, 8, 9, 10, 11};
#define TAG_N 15
// The episode draws the chips 3 per row, 2 rows per page, and the focus moves through
// the SAME grid: the visible page is always the focus's.
#define TAG_PAGINA 6
#define TAG_COLS   3
// Casa (2026-12-15): page currently shown by the tag grid. It follows the focus while it is on a chip and is
// KEPT when the focus moves to "Salvar avaliação" (it used to snap back to page 0). tagPagMs stamps the last change for the fade.
static int tagPagina = 0;
static Uint32 tagPagMs = 0;
int reacao_tag_foco(void) { return c.aberto ? c.tagFoco : -1; }
static struct { char id[40], tipo[8]; int nota, estado; unsigned tags; uint64_t sessao; } anterior;

static void desfazerNota(const void *ctx) {
  (void)ctx;
  if (!perfis_sessao_atual(anterior.sessao)) return;
  salvarNota(anterior.id, anterior.nota);
  Nota *n = achaNota(anterior.id);
  if (n) n->tags = anterior.tags;
  salvarNota(anterior.id, anterior.nota);
  if (!strchr(anterior.id, ':')) {
    Reacao *r = linhaDe(anterior.id); r->estado = anterior.estado; gravar();
    if (simkl_ativo()) simkl_avaliar(anterior.id, anterior.tipo, anterior.nota);
  }
  if (trakt_ativo()) trakt_avaliar(anterior.id, anterior.tipo, anterior.nota);
}

static float notaVisivel(void) {
  if (!c.varredura || ajustes_animacoes_reduzidas_usuario()) return c.nota;
  float t = anim_clamp((float)(ultimoAgora - c.varredura) / 450.f, 0, 1);
  return anim_mistura(c.notaA, c.nota, t);
}

static float notaMola(float atual, float alvo, float dt, float rigidez) {
  if (ajustes_animacoes_reduzidas_usuario()) return alvo;
  return atual + (alvo - atual) * (1.f - expf(-rigidez * dt));
}

// Casa (2026-12-18): the "Rating saved" pill waits for the card to close. Shown with the card open it sat on top of
// the card's key hints (bottom right, where the clock lives), and the card already says "Rating saved" with its own
// Undo. Kept outside `c`, which abrir() clears; a profile switch drops it.
static struct { int tem; uint64_t sessao; char titulo[160]; } avisoNota;
static void avisoNotaSoltar(void) {
  IlhaAcao acao = {0};
  if (!avisoNota.tem || c.aberto) return;
  avisoNota.tem = 0;
  if (!perfis_sessao_atual(avisoNota.sessao)) return;
  acao.icone = "aj_star"; acao.frase = i18n("Avaliação salva"); acao.titulo = avisoNota.titulo;
  acao.tipo = ILHA_INFO; acao.desfazer = desfazerNota;
  ilhaacao_feita(&acao);
}

static void confirmarNota(int nota) {
  snprintf(anterior.id, sizeof anterior.id, "%s", c.alvo);
  snprintf(anterior.tipo, sizeof anterior.tipo, "%s", c.midia);
  anterior.nota = reacao_nota(c.alvo); anterior.tags = reacao_tags(c.alvo);
  anterior.estado = reacao_estado(c.imdb); anterior.sessao = c.sessao;
  reacao_nota_definir(c.alvo, nota);
  // Preserve the direct reply to a recommendation, even for an episode score.
  if (strchr(c.alvo, ':') && c.rec > 0) recresp_responder(c.rec, reacao_nota_para_reacao(nota), NULL);
  c.nota = nota; c.notaA = nota; c.varredura = 0;
  avisoNota.tem = 1; avisoNota.sessao = c.sessao;
  snprintf(avisoNota.titulo, sizeof avisoNota.titulo, "%s", c.titulo);
  avisoNotaSoltar();   // right away when the card is already closed (Back, countdown, player closing)
}

// Casa (2026-12-18): see notaPend.
static void salvarNotaPendente(void) {
  if (!c.notaPend) return;
  c.notaPend = 0;
  if (!c.aberto || !perfis_sessao_atual(c.sessao)) return;   // a profile switch drops it: never rate on the wrong profile
  if (c.nota >= 1 && c.nota <= 10 && c.nota != reacao_nota(c.alvo)) confirmarNota(c.nota);
}

static void responder(const char *imdb, int v, int nota);
void reacao_responder(const char *imdb, int v) { responder(imdb, v, reacao_nota_trakt(v)); }

static Reacao *linhaCom(const char *imdb, const char *tipo, const char *titulo) {
  Reacao *r = linhaDe(imdb);
  if (tipo && tipo[0]) snprintf(r->midia, sizeof r->midia, "%s", tipo);
  if (titulo && titulo[0] && !r->titulo[0]) { snprintf(r->titulo, sizeof r->titulo, "%s", titulo); semTab(r->titulo); }
  return r;
}

void reacao_responder_tipo(const char *imdb, const char *tipo, const char *titulo, int v) {
  if (!imdb || !imdb[0] || v < -1 || v > 1) return;
  linhaCom(imdb, tipo, titulo);
  responder(imdb, v, reacao_nota_trakt(v));
}

void reacao_recusar(const char *imdb, const char *tipo, const char *titulo) {
  Reacao *r;
  if (!imdb || !imdb[0]) return;
  r = linhaCom(imdb, tipo, titulo);
  r->estado = REACAO_NAO;
  r->quando = (long long)time(NULL);
  gravar();
}

void reacao_esquecer(const char *imdb, const char *tipo, int contas) {
  Reacao *r = achar(imdb);
  if (r) { r->estado = REACAO_NENHUMA; gravar(); }
  if (!contas) return;
  if (reacao_nota(imdb) > 0) salvarNota(imdb, 0);
  if (trakt_ativo()) trakt_avaliar(imdb, tipo, 0);
  if (simkl_ativo()) simkl_avaliar(imdb, tipo, 0);
}

// Rating from 1 to 10 (half star); saves it, sends it to Trakt/Simkl and counts as
// the title's reaction. Episode scores also go to Trakt.
void reacao_nota_definir(const char *imdb, int nota) {
  char corpo[300];
  if (nota < 1 || !trakt_nota_corpo(corpo, sizeof corpo, imdb, "movie", nota)) return;
  if (strchr(imdb, ':')) {
    salvarNota(imdb, nota);
    if (trakt_ativo()) trakt_avaliar(imdb, "series", nota);
    // Simkl ratings support titles; never overwrite a show's score with an episode.
    return;
  }
  responder(imdb, reacao_nota_para_reacao(nota), nota);
}

static void responder(const char *imdb, int v, int nota) {
  Reacao *r;
  if (v < -1 || v > 1) return;
  r = linhaDe(imdb);
  r->estado = v;
  r->quando = (long long)time(NULL);
  // Data of the open card, when the answer is its own; otherwise what was already there.
  if (c.imdb[0] && !strcmp(c.imdb, r->imdb)) {
    r->rec = c.rec;
    snprintf(r->midia, sizeof r->midia, "%s", c.midia);
    snprintf(r->nome, sizeof r->nome, "%s", c.nome);
    snprintf(r->titulo, sizeof r->titulo, "%s", c.titulo);
    semTab(r->nome); semTab(r->titulo);
  }
  if (!r->midia[0]) snprintf(r->midia, sizeof r->midia, "%s", cat_tipo_por_imdb(r->imdb));
  gravar();
  // THE ANSWER TO THE SENDER: the rec goes to "Watched" with the reaction.
  if (r->rec > 0) recresp_responder(r->rec, v, NULL);
  atividade_reacao(r->imdb, r->midia, r->titulo,
                   c.imdb[0] && !strcmp(c.imdb, r->imdb) ? c.poster : "", v, r->rec);
  salvarNota(r->imdb, nota);
  // ONLY WITH TRAKT ON. Without it the answer stays on this TV (and on the service,
  // if the person allowed it) and Trakt does not find out, which is correct.
  if (nota && trakt_ativo()) trakt_avaliar(r->imdb, r->midia, nota);
  if (nota && simkl_ativo()) simkl_avaliar(r->imdb, r->midia, nota);
  printf("[reacao] %s -> %d nota %d%s\n", r->imdb, v, nota, trakt_ativo() ? " (Trakt)" : "");
  fflush(stdout);
}

void reacao_player_atualizar(float dt, Uint32 agora, const CatItem *ci, int ehSerie,
                             double pos, double dur, double cred, int temProximo,
                             int proxOutraTemporada) {
  char id[24];
  float alvo = c.aberto ? 1.0f : 0.0f;
  int i;
  ultimoAgora = agora;
  c.anim = notaMola(c.anim, alvo, dt, NV_MOLA_TELA);
  for (i = 0; i < 3; i++)
    c.focoA[i] = notaMola(c.focoA[i], (c.aberto && c.foco == i) ? 1.0f : 0.0f, dt,
                           c.foco == i ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  // THE COUNT: 8 s since opening or the last key. Only in the player.
  if (c.escrevendo) { teclado_atualizar(dt, agora); c.desde = agora; }
  if (c.aberto && !perfis_sessao_atual(c.sessao)) c.aberto = 0;
  if (c.aberto && !c.modoDetalhe && agora - c.desde >= REACAO_TIMEOUT_MS) { salvarNotaPendente(); c.aberto = 0; }   // Casa (2026-12-18)
  // STABLE DURATION, the same guard as posplay: the provisional duration of the first
  // instant must not let "half the film" reach 15 s.
  if (dur - durVista > 2.0 || durVista - dur > 2.0) { durVista = dur; durEstavel = 0.0; }
  else durEstavel += dt;
  if (!ci || !ci->imdb[0] || c.aberto || !ajustes_reacao_creditos()) return;
  // Post-credits scene: this question would also cover the image before the end.
  if (ci->posCreditos && pos < dur) return;
  atividade_id_puro(id, sizeof id, ci->imdb);
  if (strncmp(id, "tt", 2) || !strcmp(oferecido, id)) return;
  if (durEstavel < 8.0) return;
  // CAME FROM A FRIEND AND HAS NOT BEEN ANSWERED YET (owner, 03/10: "if I watch a
  // series or an episode the person sent, at the end ... the msg appears saying
  // whether I liked it or not"): asks even when the title is already rated and, in a
  // series, at the end of ANY episode, not only at the end of the season.
  { long long rec = recomenda_ativo() ? atividade_origem(id, NULL, 0) : 0;
    int peloAmigo = rec > 0 && !recresp_respondida(rec);
    int st = reacao_estado(id);
    if (ehSerie && playerE > 0) {
      char alvo[40]; snprintf(alvo, sizeof alvo, "%s:%d:%d", id, playerT, playerE);
      if (reacao_nota(alvo) && !peloAmigo) return;
      temProximo = proxOutraTemporada = 0;
    } else if (st >= -1 && st <= 1 && !peloAmigo) return;
    if (peloAmigo) temProximo = proxOutraTemporada = 0; }
  if (!reacao_regra_perguntar(ehSerie, temProximo, proxOutraTemporada, pos, dur, cred)) return;
  snprintf(oferecido, sizeof oferecido, "%s", id);
  abrir(id, ehSerie ? "series" : "movie", ci->titulo, ci->poster, 0, agora);
  if (ehSerie && playerE > 0) {
    snprintf(c.alvo, sizeof c.alvo, "%s:%d:%d", id, playerT, playerE);
    Nota *n = achaNota(c.alvo); c.tags = n ? n->tags : 0;
  }
  // PENDING FROM NOW ON: if the person leaves the player with the card on screen, the
  // question stays up on the title's page.
  marcarPendente(id, c.midia, c.titulo, c.rec, c.nome);
  printf("[reacao] pergunta de %s em %.0fs de %.0fs%s\n", id, pos, dur,
         c.rec ? " (veio de recomendacao)" : "");
  fflush(stdout);
}

// The step 2 keyboard answered. Called by whoever animates the card.
static void tecladoResultado(void) {
  int r;
  if (!c.escrevendo) return;
  r = teclado_resultado();
  if (r == TECLADO_PRONTO) {
    const char *t = teclado_texto();
    c.escrevendo = 0;
    if (t && t[0]) recresp_responder(c.rec, RECRESP_SEM_REACAO, t);
    else recresp_pular(c.rec);
    c.aberto = 0;
  } else if (r == TECLADO_CANCELOU) {
    c.escrevendo = 0;           // back to the three pills, with the focus on "Write"
    c.desde = ultimoAgora;
  }
}

static void escolherMensagem(void) {
  if (c.foco == 0) { recresp_responder(c.rec, RECRESP_SEM_REACAO, MSG_RAPIDA); c.aberto = 0; }
  else if (c.foco == 1) {
    char tit[160];
    snprintf(tit, sizeof tit, i18n("Mensagem para %s"), c.nome);
    teclado_abrir_com(tit, "Curta, sem acentos. Vazio não manda nada.",
                      RECRESP_TEXTO_MAX, MSG_ALFABETO, NULL);
    c.escrevendo = 1;
  } else { recresp_pular(c.rec); c.aberto = 0; }
}

int reacao_evento(const SDL_Event *e, int controlesVisiveis) {
  SDL_Keycode k;
  // THE STEP 2 KEYBOARD OWNS EVERY KEY, with or without the player's bar.
  if (c.aberto && c.escrevendo) {
    if (teclado_aberto()) teclado_evento(e);
    tecladoResultado();
    return 1;
  }
  if (c.aberto && !perfis_sessao_atual(c.sessao)) { c.aberto = 0; return 0; }
  if (!c.aberto || e->type != SDL_KEYDOWN) return 0;
  if (controlesVisiveis && !c.modoDetalhe) return 0;
  k = e->key.keysym.sym;
  c.interagiu = 1;
  if (e->key.repeat && (k == SDLK_RETURN || k == SDLK_KP_ENTER)) return 1;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) {
    salvarNotaPendente();       // Casa (2026-12-18): stars moved on the saved card are kept, as the hint "Close" implies
    c.aberto = 0;               // pula; a pendencia fica
    return 1;
  }
  if (c.passo == 2) {
    c.desde = ultimoAgora;
    if (!strchr(c.alvo, ':')) {
      // Casa (2026-12-18): LEFT/RIGHT move the stars this card shows (half a star a press); they used to only move the
      // focus off and on "Undo", the card's one button. The button turns into "Save" while a change is waiting.
      if (k == SDLK_LEFT || k == SDLK_RIGHT) {
        if (!c.nota) c.nota = reacao_nota(c.alvo);
        c.notaA = notaVisivel();
        if (k == SDLK_LEFT && c.nota > 1) c.nota--;
        if (k == SDLK_RIGHT && c.nota < 10) c.nota++;
        c.varredura = ultimoAgora;
        c.notaPend = c.nota != reacao_nota(c.alvo);
        c.desfazerFoco = 1;
        return 1;
      }
      if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && c.notaPend) { salvarNotaPendente(); return 1; }
      if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        if (c.desfazerFoco) ilhaacao_botao(1);
        c.aberto = 0;
      }
      return 1;
    }
    if (k == SDLK_LEFT && c.tagFoco > 0) c.tagFoco--;
    if (k == SDLK_RIGHT && c.tagFoco < TAG_N) c.tagFoco++;
    if (k == SDLK_UP) {
      // THE SAME GRID as the drawing (3 chips per row, 6 per page): the visible page is
      // always the focus's, so OK never lands on a hidden chip.
      if (c.tagFoco >= TAG_N) c.tagFoco = TAG_N - 1;
      else {
        int linha = (c.tagFoco % TAG_PAGINA) / TAG_COLS;
        if (linha > 0) c.tagFoco -= TAG_COLS;
        else if (c.tagFoco >= TAG_PAGINA) c.tagFoco = (c.tagFoco / TAG_PAGINA - 1) * TAG_PAGINA + c.tagFoco % TAG_COLS;
      }
    }
    if (k == SDLK_DOWN) {
      if (c.tagFoco < TAG_N) {
        int linha = (c.tagFoco % TAG_PAGINA) / TAG_COLS;
        if (linha == 0 && c.tagFoco + TAG_COLS < (c.tagFoco / TAG_PAGINA + 1) * TAG_PAGINA && c.tagFoco + TAG_COLS < TAG_N) c.tagFoco += TAG_COLS;
        else if ((c.tagFoco / TAG_PAGINA + 1) * TAG_PAGINA < TAG_N) c.tagFoco = (c.tagFoco / TAG_PAGINA + 1) * TAG_PAGINA + c.tagFoco % TAG_COLS;
        else c.tagFoco = TAG_N;
      }
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (c.tagFoco == TAG_N) c.aberto = 0;
      else {
        unsigned bit = 1u << TAG_ORDEM[c.tagFoco], count = 0;
        for (unsigned b = c.tags; b; b >>= 1) count += b & 1u;
        if ((c.tags & bit) || count < 3) c.tags ^= bit;
        Nota *n = achaNota(c.alvo);
        if (n) { n->tags = c.tags; salvarNota(c.alvo, n->nota); }
      }
    }
    return 1;
  }
  // THE ROW OF STARS (only in step 1 of the question): UP enters, DOWN goes back.
  if (c.passo == 0 && (k == SDLK_UP || (k == SDLK_DOWN && c.modoDetalhe)) && !c.estrelas) {
    c.estrelas = 1; c.desde = ultimoAgora;
    if (!c.nota) {
      c.notaA = 0; c.varredura = ultimoAgora;
      c.nota = reacao_nota(c.alvo) ? reacao_nota(c.alvo) : NOTA_BOTAO[c.foco];
    }
    return 1;
  }
  if (c.estrelas) {
    c.desde = ultimoAgora;
    if (k == SDLK_DOWN) { c.estrelas = 0; return 1; }
    if (k == SDLK_LEFT || k == SDLK_RIGHT) {
      c.notaA = notaVisivel();
      if (k == SDLK_LEFT && c.nota > 1) c.nota--;
      if (k == SDLK_RIGHT && c.nota < 10) c.nota++;
      c.varredura = ultimoAgora;
      return 1;
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      confirmarNota(c.nota);
      if (respondeAmigo() && c.nome[0]) { c.passo = 1; c.foco = 0; c.estrelas = 0; return 1; }
      c.passo = 2; c.estrelas = 0; c.tagFoco = TAG_N; c.desfazerFoco = 1;
      return 1;
    }
    return c.modoDetalhe;
  }
  if (k == SDLK_LEFT)  { if (c.foco > 0) c.foco--; c.desde = ultimoAgora; return 1; }
  if (k == SDLK_RIGHT) { if (c.foco < 2) c.foco++; c.desde = ultimoAgora; return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (c.passo == 1) { escolherMensagem(); c.desde = ultimoAgora; return 1; }
    confirmarNota(NOTA_BOTAO[c.foco]);
    // WITH A FRIEND AS THE SOURCE the card continues: "send a message?". The reaction
    // has already gone (recresp_responder inside reacao_responder).
    if (respondeAmigo() && c.nome[0]) {
      c.passo = 1; c.foco = 0; c.desde = ultimoAgora;
      return 1;
    }
    c.nota = NOTA_BOTAO[c.foco];
    c.passo = 2; c.tagFoco = TAG_N; c.desfazerFoco = 1;
    return 1;
  }
  // On the page the card is modal: the other keys do not leak below it.
  return c.modoDetalhe;
}

// Text lines of the card, built once per frame.
static void linhaOrigem(char *dst, size_t n) {
  dst[0] = 0;
  if (!c.rec || !c.nome[0]) return;
  snprintf(dst, n, i18n(!strcmp(c.midia, "series") ? "%s mandou esta série"
                                                     : "%s mandou este filme"), c.nome);
}

// GLASS UI (mockup of 03/10, "reacao"): the island from 760 to 96 from the right edge,
// in the island's material (the old glass was a gfx_vidro_superficie at 5%, and the
// harness showed the background in bands): face + "Ana sent this film", the question
// 36/700, the three answers as pills (the focused one full in the accent), and the
// 8 s count as a track INSIDE the island, next to "Ana will see your
// answer" - no longer a wire stuck to the edge.
// POINTER (#99): focus through the SAME variables as the arrows (c.foco, and the count
// restarts as with ← →); the click's OK still goes through reacao_evento. Idempotent;
// with the step 2 keyboard open it does not touch it (it is its own layer).
static void ponteiroResposta(int i, int b) {
  (void)b;
  if (!c.aberto || c.escrevendo || i < 0 || i > 2 || c.foco == i) return;
  c.foco = i; c.desde = ultimoAgora;
}
int reacao_teste_foco(void) { return c.foco; }

// Pointer on the rating island: hover only focuses; the click's OK still goes through
// reacao_evento (the NULL activate does not consume it), as on the reaction pills.
static void ponteiroNota(int nota, int b) {
  (void)b;
  if (!c.aberto || c.escrevendo || nota < 1 || nota > 10) return;
  c.estrelas = 1; c.nota = nota; c.notaA = nota; c.varredura = 0; c.desde = ultimoAgora;
}
static void ponteiroTag(int i, int b) {
  (void)b;
  if (!c.aberto || c.escrevendo || i < 0 || i > TAG_N) return;
  c.tagFoco = i; c.desde = ultimoAgora;
}
static void ponteiroDesfazer(int i, int b) {
  (void)b;
  if (!c.aberto || c.escrevendo) return;
  c.desfazerFoco = i; c.desde = ultimoAgora;
}

#ifdef NV_TOUCH_UI
static int reacaoTelefoneRolar(const PonteiroRolagem *e) {
  if (!c.aberto || c.escrevendo || !telefoneui_ativo()) return 0;
  return toquerol_evento(&reacaoTelefone.rolagem, e);
}
static void reacaoTelefoneEscolher(int i, int chave) {
  SDL_Event e;
  if (!telefoneui_ativo() || !c.aberto || c.escrevendo || chave != reacaoTelefoneGeracao * 2 + c.passo || i < 0 || i > 2) return;
  c.foco = i; c.desde = ultimoAgora;
  memset(&e, 0, sizeof e); e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN;
  reacao_evento(&e, 0);
}
static float reacaoTelefoneConteudo(const char *perg, const char *orig, const char *ver,
                                   float x, float y, float w, float a, Uint32 agora) {
  float inicio = y;
  if (orig[0]) y += telefonecartao_texto(TXT_G18M, orig, x, y, w, 28, .68f * a) + 16;
  y += telefonecartao_texto(TXT_ILHA_PERGUNTA, perg, x, y, w, 48, a) + 24;
  if (ver[0]) y += telefonecartao_texto(TXT_ILHA_GENERO, ver, x, y, w, 28, .55f * a) + 16;
  if (!c.modoDetalhe && c.aberto && !c.escrevendo) {
    float resta = fmaxf(0, 1 - (float)(agora - c.desde) / REACAO_TIMEOUT_MS);
    if (a > 0) plrui_trilho((GfxRect){x, y, w, 4}, resta, .953f, .949f, .937f, .55f * a);
    y += 20;
  }
  return y - inicio;
}
static void reacaoTelefoneDesenhar(const char *perg, const char *orig, const char *ver,
                                  const char *const *rot, Uint32 agora, float baseY, float a) {
  float total, h, y, w = NV_TELA_W - 48;
  int reg = c.aberto && !c.escrevendo && a > .99f && a < 1.01f;
  total = reacaoTelefoneConteudo(perg, orig, ver, 0, 0, w - 56, 0, agora);
  h = fminf(NV_TELA_H - 48, total + 48 + 3 * 76 + 2 * 12 + 24);
  y = c.modoPainel || c.modoDetalhe ? (NV_TELA_H - h) * .5f : baseY - h;
  y = fmaxf(24, fminf(y, NV_TELA_H - 24 - h));
  reacaoTelefone.painel = (GfxRect){24, y, w, h};
  reacaoTelefone.corpo = (GfxRect){52, y + 24, w - 56, h - 48 - 3 * 76 - 2 * 12 - 24};
  reacaoTelefone.botoes = 3; reacaoTelefone.interativo = reg;
  if (reacaoTelefone.chave != c.passo || a < .99f) {
    telefonecartao_limpar(&reacaoTelefone); reacaoTelefone.chave = c.passo;
  }
  reacaoTelefone.offset = fminf(reacaoTelefone.offset, fmaxf(0, total - reacaoTelefone.corpo.h));
  if (c.aberto && (c.modoDetalhe || c.modoPainel)) ponteiro_camada();
  if (reg) {
    ponteiro_alvo(24, y, w, h, NULL, NULL, 0, 0);
    toquerol_vincular(&reacaoTelefone.rolagem, reacaoTelefone.corpo, gfx_escala(), 0,
                     total - reacaoTelefone.corpo.h, 1, &reacaoTelefone.offset);
    ponteiro_rolagem(reacaoTelefoneRolar);
  }
  plrui_material(reacaoTelefone.painel, 36, 0, a);
  gfx_recorte(reacaoTelefone.corpo.x, reacaoTelefone.corpo.y, reacaoTelefone.corpo.w, reacaoTelefone.corpo.h);
  reacaoTelefoneConteudo(perg, orig, ver, reacaoTelefone.corpo.x,
                        reacaoTelefone.corpo.y - reacaoTelefone.offset, reacaoTelefone.corpo.w, a, agora);
  gfx_sem_recorte();
  for (int i = 0; i < 3; i++) telefonecartao_botao(&reacaoTelefone, i, rot[i], c.foco == i,
                                                 ponteiroResposta, reacaoTelefoneEscolher, reacaoTelefoneGeracao * 2 + c.passo, a);
}
#endif

// THE ROW OF STARS (half star, 1 to 10): five stars of 44 px; the full and the half
// are the same clipped shape. Focus = the theme's accent; without focus, the value
// that already exists (c.nota) in soft white.
#define ESTRELA_LINHA 76.0f
static void corNota(float *r, float *g, float *b) {
  CorvivaPaleta p;
  ajustes_acento(r, g, b);
  tex_publicar_paleta(c.poster);
  if (corviva_paleta(c.poster, &p) || corviva_cena_paleta(&p)) {
    // Lift the cached artwork hue into the warm, readable island focus.
    *r = .72f + .25f * p.acento[0];
    *g = .62f + .25f * p.acento[1];
    *b = .53f + .25f * p.acento[2];
  }
}

static void estrelasDesenhar(float x, float y, float a) {
  const float t = 47.0f, g = 7.0f;
  int reg = c.aberto && a > .99f && a < 1.01f;
  const int saved = c.passo == 2 && !strchr(c.alvo, ':');
  float v = c.nota ? notaVisivel() : reacao_nota(c.alvo);
  int i;
  c.estrelaA = notaMola(c.estrelaA, c.estrelas ? 1 : 0, 1.f / 60, NV_MOLA_FOCO);
  float al = a;
  float ar, ag, ab;
  corNota(&ar, &ag, &ab);
  if (!saved) gfx_cor((GfxRect){x - 15, y - 12, 642, 71}, 22.f / 71, .953f, .949f, .937f,
          (.055f + .075f * c.estrelaA) * a);
  char dica[96];
  TxtLinha l;
  for (i = 0; i < 5; i++) {
    float sx = x + (float)i * (t + g);
    float ms = (float)(ultimoAgora - c.varredura) - i * 35.f;
    float pulse = c.varredura && !ajustes_animacoes_reduzidas_usuario() && ms >= 0 && ms < 110 ? sinf(ms / 110.f * 3.141593f) : 0;
    float size = t * (1 + .06f * pulse);
    GfxRect r = { sx - (size - t) * .5f, y - (size - t) * .5f, size, size };
    float fill = anim_clamp((v - 2 * i) * .5f, 0, 1);
    gfx_icone(r, "pl_star", .953f, .949f, .937f, al * .27f);
    if (reg) {
      ponteiro_alvo(sx - 8, y - 8, t * .5f + 8, t + 16, NULL, ponteiroNota, i * 2 + 1, 0);
      ponteiro_alvo(sx + t * .5f, y - 8, t * .5f + 8, t + 16, NULL, ponteiroNota, i * 2 + 2, 0);
    }
    if (fill > .001f) {
      gfx_recorte(r.x, r.y, size * fill, size);
      gfx_icone(r, "pl_star-f", ar, ag, ab, al * (.85f + .15f * pulse));
      gfx_sem_recorte();
    }
  }
  if (v) {
    int shown = (int)floorf(v + .001f);
    snprintf(dica, sizeof dica, "%d.%d", shown / 2, shown % 2 ? 5 : 0); plrui_decimal(dica);
    l = txt_linha(TXT_LOG_N44, dica, 243, 242, 239, 255);
    txt_desenhar_alpha(l, saved ? x + 287 : x + 575 - l.w, y + (t - l.h) * .5f, a);
    l = txt_linha(TXT_ILHA_SUB, "/ 5", 160, 157, 153, 255);
    txt_desenhar_alpha(l, x + (saved ? 352 : 582), y + 25, a);
  } else {
    l = txt_linha(TXT_G18R, i18n("Dar uma nota"), 185, 180, 175, 255);
    txt_desenhar_alpha(l, x + 607 - l.w, y + 15, a);   // Casa (2026-12-13): 20 px inside the pill, it touched the edge
  }
}

static float notaBotao(float x, float y, const char *rotulo, const char *icone, float foco, float a, float largura) {
  float w = largura > 0 ? largura : (float)txt_largura(TXT_ILHA_ITEM, i18n(rotulo)) + 56 + (icone ? 34 : 0);
  float f = anim_clamp(foco, 0, 1), ar, ag, ab;
  GfxRect r = {x, y - 2 * f, w, 56};
  corNota(&ar, &ag, &ab);
  gfx_cor(r, .5f, .141f, .149f, .173f, a);
  // Selection remains visible after focus moves away; glass belongs to the island.
  if (icone && !strcmp(icone, "aj_check")) gfx_cor(r, .5f, ar, ag, ab, .22f * a);
  if (f > .005f) gfx_cor(r, .5f, ar, ag, ab, f * a);
  int cor = f > .5f ? plrui_tinta() : 239;
  if (icone) gfx_icone((GfxRect){x + 20, r.y + 16, 24, 24}, icone, cor / 255.f, cor / 255.f, cor / 255.f, a);
  float dx = icone ? 54 : 24;
  TxtLinha l = txt_linha_corta(TXT_ILHA_ITEM, rotulo, cor, cor, cor, 255, w - dx - 18);
  txt_desenhar_alpha(l, x + dx, r.y + (56 - l.h) * .5f, a);
  return w;
}

static void painelNota(GfxRect r, float a) {
  float ar, ag, ab;
  corNota(&ar, &ag, &ab);
  plrui_material(r, 32, 0, a);
  gfx_cor(r, 32 / r.h, .055f, .059f, .071f, (ajustes_vidro() ? .78f : .98f) * a);
  gfx_luz_canto(r, 32 / r.h, 48, -80, r.w * 1.1f, ar, ag, ab, .16f * a);
}

// Approved 01 Ilha geometry, shared by detail and episode rating.
static void textoNota(TxtEstilo estilo, const char *s, float x, float y, float a, int cor) {
  TxtLinha l = txt_linha(estilo, i18n(s), cor, cor, cor, 255);
  txt_desenhar_alpha(l, x, y, a);
}

static void ilhaNotaDesenhar(float baseY, float a) {
  const int ep = strchr(c.alvo, ':') != NULL, salvo = c.passo == 2;
  float w = 710, h = ep ? 574 : salvo ? 474 : c.estrelas ? 545 : 509;
  float x = NV_TELA_W - 48 - w, y = baseY - h + (1 - a) * 24;
  float tx = x + 34, ty = y + 30, ar, ag, ab;
  static const char *const icons[] = {"pl_thumbs-down", "pl_thumbs-up", NULL};   // NULL: two thumbs, "Loved it"
  corNota(&ar, &ag, &ab);
  if (c.modoPainel) {
    x = (c.cx >= 0 ? c.cx : NV_TELA_W * .5f) - w * .5f;
    y = (NV_TELA_H - h) * .5f; tx = x + 34; ty = y + 30;
  }
  if (c.aberto && (c.modoDetalhe || c.modoPainel)) ponteiro_camada();
  painelNota((GfxRect){x, y, w, h}, a);
  GfxRect thumb = {tx, ty + 10, 65, 76};
  GLuint tex = c.poster[0] ? tex_obter_larg(c.poster, 76) : 0;
  gfx_cor(thumb, 12.f / 76, ar, ag, ab, .12f * a);
  if (tex) {
    gfx_tex_aspect_atual = tex_aspecto(c.poster);
    gfx_rect(thumb, tex, GFX_CARD, 0, 0, 0, 12.f / 76, 1, 1, 1, a);
  }
  plrui_kicker(ep ? i18n("Avaliar episódio") : i18n("Sua opinião"), tx + 83, ty, 184, 170, 160, a);
  textoNota(TXT_ILHA_PERGUNTA, ep ? "Como foi este episódio?" : "Valeu a sessão?", tx + 83, ty + 25, a, 243);
  char title[220];
  int t, e;
  if (ep && sscanf(strchr(c.alvo, ':'), ":%d:%d", &t, &e) == 2)
    { // Casa (2026-12-13): the app-wide "S1E6" form, translated.
    char te[32];
    snprintf(te, sizeof te, i18n("T%dE%d"), t, e);
    snprintf(title, sizeof title, "%s · %s", c.titulo, te); }
  else snprintf(title, sizeof title, "%s", c.titulo);
  TxtLinha name = txt_linha_corta(TXT_ILHA_SUB, title, 182, 178, 174, 255, 545);
  txt_desenhar_alpha(name, tx + 83, ty + 76, a);
  ty += ep ? 152 : 124;
  if (salvo && !ep) {
    gfx_cor((GfxRect){tx, ty, 64, 64}, .5f, ar, ag, ab, .14f * a);
    gfx_icone((GfxRect){tx + 15, ty + 15, 34, 34}, "aj_check", ar, ag, ab, a);
    textoNota(TXT_ILHA_PERGUNTA, "Avaliação salva", tx + 82, ty, a, 243);
    textoNota(TXT_ILHA_SUB, "Sua opinião agora faz parte do título.", tx + 82, ty + 46, a, 185);
    ty += 100;
  } else if (!ep) {
    for (int i = 0; i < 3; i++) {
      float cx = tx + 99 + i * 222;
      float f = c.estrelas || (c.modoDetalhe && !c.interagiu) ? 0 : anim_clamp(c.focoA[i], 0, 1);
      float d = 84 + 4 * f;
      GfxRect r = {cx - d * .5f, ty - 2 * f, d, d};
      if (f > .01f) gfx_luz_canto((GfxRect){cx - 64, ty - 20, 128, 128}, .5f, 64, 64, 85, ar, ag, ab, .18f * f * a);
      gfx_cor(r, .5f, 1, 1, 1, .08f * a);
      if (f > .01f) gfx_cor(r, .5f, ar, ag, ab, f * a);
      float ink = f > .5f ? .13f : .82f;
      if (icons[i]) gfx_icone((GfxRect){cx - 17, ty + 25, 34, 34}, icons[i], ink, ink, ink, a);
      else {   // two overlapping thumbs, the back one a little higher and fainter
        gfx_icone((GfxRect){cx - 22, ty + 20, 30, 30}, "pl_thumbs-up", ink, ink, ink, a * 0.55f);
        gfx_icone((GfxRect){cx - 10, ty + 30, 32, 32}, "pl_thumbs-up", ink, ink, ink, a);
      }
      // Casa (2026-12-13): one style for both states; swapping it on focus made the label jump in size.
      int ct = f > .5f ? 255 : 200;
      TxtLinha l = txt_linha(TXT_ILHA_SUB, ROTULO[i], ct, ct, ct - 4, 255);
      txt_desenhar_alpha(l, cx - l.w * .5f, ty + 96, a);
      if (c.aberto && a > .99f && !c.estrelas) ponteiro_alvo(cx - 90, ty, 180, 124, ponteiroResposta, NULL, i, 0);
    }
    ty += 132;
  }
  estrelasDesenhar(tx + (salvo && !ep ? 0 : 15), ty + 12, a);
  ty += 71;
  if (ep) {
    textoNota(TXT_ILHA_ITEM, "O que ficou com você?", tx, ty + 22, a, 232);
    textoNota(TXT_ILHA_NUM, "Opcional", tx + 263, ty + 25, a, 157);
    // Six chips per page; every legacy bit remains reachable and unchanged.
    // Casa (2026-12-15): keep the page when the focus is on Save; fade the chips in briefly on a page change.
    if (c.anim < 0.01f) tagPagina = 0;
    if (c.tagFoco < TAG_N && c.tagFoco / TAG_PAGINA != tagPagina) { tagPagina = c.tagFoco / TAG_PAGINA; tagPagMs = ultimoAgora; }
    int first = tagPagina * TAG_PAGINA;
    float pagFade = anim_clamp((float)(ultimoAgora - tagPagMs) / 160.0f, 0.0f, 1.0f);
    float chipA = a * (0.35f + 0.65f * pagFade);
    // Fixed column width: always 2 rows of 3, long labels are truncated (they used to wrap to a third row).
    float colW = (642.0f - (TAG_COLS - 1) * 10.0f) / (float)TAG_COLS;
    { int np = (TAG_N + TAG_PAGINA - 1) / TAG_PAGINA;
      float dx = tx + 642.0f - np * 22.0f + 6.0f, dy = ty + 22.0f + 8.0f;
      for (int pg = 0; pg < np; pg++) {
        float on = pg == tagPagina ? 1.0f : 0.0f;
        gfx_cor((GfxRect){dx + pg * 22.0f, dy, 10.0f, 10.0f}, .5f, on ? ar : 1.0f, on ? ag : 1.0f, on ? ab : 1.0f, (on ? 1.0f : 0.28f) * a);
      } }
    float bx = tx, by = ty + 62;
    for (int i = first; i < TAG_N && i < first + TAG_PAGINA; i++) {
      int bit = TAG_ORDEM[i], selected = (c.tags & (1u << bit)) != 0;
      float f = salvo && c.tagFoco == i ? 1 : 0;
      int ink = f ? 33 : selected ? 230 : 207;
      float cw = colW, lim = cw - 34 - (selected ? 23 : 0);
      TxtLinha l = txt_linha_corta(TXT_G18R, TAGS[bit], ink, ink, ink, 255, lim);
      bx = tx + ((i - first) % TAG_COLS) * (colW + 10.0f);
      by = ty + 62 + ((i - first) / TAG_COLS) * 54.0f;
      gfx_cor((GfxRect){bx, by, cw, 44}, .5f, selected || f ? ar : .953f,
              selected || f ? ag : .949f, selected || f ? ab : .937f,
              (f ? 1 : selected ? .16f : .08f) * chipA);
      if (selected) gfx_icone((GfxRect){bx + 17, by + 13, 17, 17}, "aj_check", ar, ag, ab, chipA);
      txt_desenhar_alpha(l, bx + 17 + (selected ? 23 : 0), by + (44 - l.h) * .5f, chipA);
      if (c.aberto && a > .99f && a < 1.01f) ponteiro_alvo(bx, by, cw, 44, ponteiroTag, NULL, i, 0);
    }
    ty += 160;
  } else if (c.estrelas) {
    gfx_icone((GfxRect){tx, ty + 12, 16, 16}, "pl_chevron-left", ar, ag, ab, a);
    gfx_icone((GfxRect){tx + 23, ty + 12, 16, 16}, "pl_chevron-right", ar, ag, ab, a);
    textoNota(TXT_ILHA_NUM, "Ajuste de meia em meia estrela", tx + 46, ty + 10, a, 212);
    ty += 41;
  }
  if (!salvo || ep) textoNota(TXT_ILHA_NUM, "Sua opinião ajuda a escolher a próxima sessão.", tx, ty + 20, a, 178);
  else textoNota(TXT_ILHA_NUM, "Sua nota, junto das outras opiniões.", tx, ty + 15, a, 178);
  // Casa (2026-12-15): an EPISODE rating only goes to Trakt (simkl_avaliar drops ids with ':'), so name Simkl only for titles.
  if (ep ? trakt_ativo() : (trakt_ativo() || simkl_ativo())) {
    const char *service = trakt_ativo() ? (simkl_ativo() && !ep) ? "Trakt · Simkl" : "Trakt" : "Simkl";
    TxtLinha sv = txt_linha(TXT_ILHA_HORA, service, 178, 174, 170, 255);
    txt_desenhar_alpha(sv, tx + 642 - sv.w, ty + 20, a);
  }
  float fy = y + h - (salvo || ep ? 106 : 76);
  gfx_cor((GfxRect){tx, fy, 642, 1}, 0, 1, 1, 1, .08f * a);
  if (salvo && !ep) {
    // Casa (2026-12-18): with stars moved and not yet saved, the one button saves them (see notaPend).
    const char *acao = c.notaPend ? "Salvar" : "Desfazer";
    float dw = notaBotao(tx, fy + 21, acao, c.notaPend ? "aj_check" : "pl_rotate-ccw", c.desfazerFoco, a, 0);
    if (c.aberto && a > .99f && a < 1.01f) ponteiro_alvo(tx, fy + 21, dw, 56, ponteiroDesfazer, NULL, 1, 0);
    const char *keys[] = {"OK", "Voltar"}, *labels[] = {acao, "Fechar"};
    plrui_dicas(keys, labels, 2, tx + 642, fy + 49, 1, a);
  } else if (ep && salvo) {
    float sw = notaBotao(tx, fy + 21, "Salvar avaliação", NULL, c.tagFoco == TAG_N, a, 0);
    if (c.aberto && a > .99f && a < 1.01f) ponteiro_alvo(tx, fy + 21, sw, 56, ponteiroTag, NULL, TAG_N, 0);
    const char *keys[] = {"OK", "Voltar"}, *labels[] = {"Selecionar", "Sair"};
    plrui_dicas(keys, labels, 2, tx + 642, fy + 49, 1, a);
  } else {
    textoNota(TXT_ILHA_SUB, "Agora não", tx, fy + 24, a, 185);
    const char *keys[] = {"OK"}, *labels[] = {c.estrelas ? "Salvar" : "Avaliar"};
    float kw = plrui_dicas(keys, labels, 1, -1, 0, 0, 0);
    float hx = tx + 642 - kw;
    if (c.estrelas) {
      plrui_dicas(keys, labels, 1, tx + 642, fy + 35, 1, a);
      TxtLinha step = txt_linha(TXT_ILHA_NUM, "0,5", 185, 180, 174, 255);
      hx -= step.w + 17 + 46 + 7;
      gfx_cor((GfxRect){hx, fy + 22, 46, 26}, 6.f / 26, 1, 1, 1, .10f * a);
      gfx_icone((GfxRect){hx + 5, fy + 26, 17, 17}, "pl_chevron-left", .91f, .90f, .87f, a);
      gfx_icone((GfxRect){hx + 24, fy + 26, 17, 17}, "pl_chevron-right", .91f, .90f, .87f, a);
      txt_desenhar_alpha(step, hx + 53, fy + 25, a);
    } else {
      float ew = txt_largura(TXT_ILHA_NUM, i18n("Estrelas"));
      plrui_dicas(keys, labels, 1, tx + 642 - ew - 52, fy + 35, 1, a);
      hx = tx + 642 - ew - 35;
      gfx_cor((GfxRect){hx, fy + 22, 28, 26}, 6.f / 26, 1, 1, 1, .10f * a);
      gfx_icone((GfxRect){hx + 5, fy + 26, 18, 18}, "aj_arrow-up", .91f, .90f, .87f, a);
      textoNota(TXT_ILHA_NUM, "Estrelas", hx + 35, fy + 25, a, 185);
    }
  }
  if (!c.modoDetalhe && c.aberto)
    plrui_trilho((GfxRect){tx, y + h - 5, 642, 3}, fmaxf(0, 1.f - (float)(ultimoAgora - c.desde) / REACAO_TIMEOUT_MS), ar, ag, ab, .4f * a);
}

static void reacao_desenharCorpo_(Uint32 agora, float baseY);
// Enlarged layer (escala.h): the body draws on the virtual screen.
void reacao_desenhar(Uint32 agora, float baseY) {
  { ESCALA_INI();
    reacao_desenharCorpo_(agora, baseY);
    ESCALA_FIM(); }
  // The step 2 keyboard above the card (it takes care of its own scale).
  if (c.aberto && c.escrevendo && teclado_aberto()) teclado_desenhar(agora);
}
static void reacao_desenharCorpo_(Uint32 agora, float baseY) {
  float a = c.anim, w = 800.0f, h, x, y, lead, hp, pw = 0.0f;
  char perg[256], orig[160], ver[160];
  static const char *const ICONE[3] = { "pl_thumbs-down", "pl_thumbs-up", "pl_thumbs-up" };
  int i;
  if (a < 0.01f || !c.imdb[0] || !perfis_sessao_atual(c.sessao)) return;
  if (c.passo != 1) { ilhaNotaDesenhar(baseY, a); return; }
  const char *const *rot = c.passo == 1 ? ROTULO_MSG : ROTULO;
  static const char *const ICONE_MSG[3] = { NULL, NULL, NULL };
  const char *const *ico = c.passo == 1 ? ICONE_MSG : ICONE;
  if (c.passo == 1) snprintf(perg, sizeof perg, i18n("Mandar uma mensagem para %s?"), c.nome);
  else snprintf(perg, sizeof perg, i18n("O que achou de %s?"), c.titulo);
  linhaOrigem(orig, sizeof orig);
  ver[0] = 0;
  if (orig[0] && (c.envia || respondeAmigo()))
    snprintf(ver, sizeof ver, i18n("%s vai ver sua resposta"), c.nome);
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo()) { reacaoTelefoneDesenhar(perg, orig, ver, rot, agora, baseY, a); return; }
#endif
  for (i = 0; i < 3; i++) pw += (float)txt_largura(TXT_ILHA_ITEM, i18n(rot[i])) + 56 + (ico[i] ? 34 : 0) + (i ? 12 : 0);
  if (pw + 72.0f > w) w = pw + 72.0f;
  lead = (float)txt_linha(TXT_ILHA_PERGUNTA, "Ág", 245, 246, 248, 255).h + 6.0f;
  hp = txt_bloco_corta(TXT_ILHA_PERGUNTA, perg, 0, 0, 0, -4000.0f, -4000.0f, w - 72.0f, lead, 0.0f, 2);
  h = 66.0f + (orig[0] ? 30.0f + 12.0f : 0.0f) + hp + 28.0f + 56.0f + 28.0f + 22.0f + 30.0f + (c.passo == 0 ? ESTRELA_LINHA : 0.0f);
  x = NV_TELA_W - RX_MARGEM - w;
  y = baseY - h + (1.0f - a) * 24.0f;
  if (c.modoPainel) {
    // Over the panel: centered on it and at the screen's height, like the poster menu
    // opened from the panel (ctx_centro_dica).
    x = (c.cx >= 0.0f ? c.cx : NV_TELA_W * 0.5f) - w * 0.5f;
    if (x + w > NV_TELA_W - 24.0f) x = NV_TELA_W - 24.0f - w;
    if (x < 24.0f) x = 24.0f;
    y = (NV_TELA_H - h) * 0.5f + (1.0f - a) * 24.0f;
  }
  // On the title's page and the Saved panel the card is modal (the keys do not leak):
  // layer, the targets behind it stop counting. On the player it is not a layer: with
  // the controls on screen the keys belong to the player.
  if (c.aberto && (c.modoDetalhe || c.modoPainel)) ponteiro_camada();
  painelNota((GfxRect){ x, y, w, h }, a);
  plrui_kicker("Sua nota", x + 36, y + 28, 174, 179, 186, a);
  { float ty = y + 66.0f, tx = x + 36.0f;
    if (orig[0]) {
      TxtLinha lo = txt_linha_corta(TXT_CAPTION, orig, 243, 242, 239, 158, w - 72.0f - 42.0f);
      rec_avatar_estilo((GfxRect){ tx, ty, 30.0f, 30.0f }, "", c.nome, c.nome, a, TXT_MINI);
      txt_desenhar_alpha(lo, tx + 30.0f + 12.0f, ty + (30.0f - (float)lo.h) * 0.5f, a);
      ty += 30.0f + 12.0f;
    }
    txt_bloco_corta(TXT_ILHA_PERGUNTA, perg, 243, 242, 239, tx, ty, w - 72.0f, lead, a, 2);
    ty += hp + 28.0f;
    { float bx = tx;
      // Only when settled (the entry spring at rest) and without the keyboard above it.
      int reg = c.aberto && !c.escrevendo && a > 0.99f && a < 1.01f;
      for (i = 0; i < 3; i++) {
        float bw = notaBotao(bx, ty, rot[i], ico[i], c.estrelas ? 0 : c.focoA[i], a, 0);
        if (reg) ponteiro_alvo(bx, ty, bw, 60.0f, ponteiroResposta, NULL, i, 0);
        bx += bw + 12.0f;
      } }
    ty += 56.0f + 28.0f;
    if (c.passo == 0) { estrelasDesenhar(tx, ty, a); ty += ESTRELA_LINHA; }
    { float yc = ty + 11.0f, tw = 0.0f;
      if (ver[0]) {
        TxtLinha lv = txt_linha_corta(TXT_CAPTION, ver, 243, 242, 239, 128, w * 0.5f);
        txt_desenhar_alpha(lv, tx, yc - (float)lv.h * 0.5f, a);
        tw = (float)lv.w + 18.0f;
      }
      // THE VISIBLE COUNT: without it the card would vanish "out of nowhere".
      if (!c.modoDetalhe && c.aberto && !c.escrevendo) {
        float resta = 1.0f - (float)(agora - c.desde) / (float)REACAO_TIMEOUT_MS;
        if (resta < 0.0f) resta = 0.0f;
        plrui_trilho((GfxRect){ tx + tw, yc - 2.0f, w - 72.0f - tw, 4.0f }, resta, 0.953f, 0.949f, 0.937f, a * 0.55f);
      } } }
}

// --- title page --------------------------------------------------------------

int reacao_detalhe_pendente(const CatItem *ci) {
  if (!ci || !ci->imdb[0] || !ajustes_reacao_creditos()) return 0;
  return reacao_estado(ci->imdb) == REACAO_PENDENTE;
}

int reacao_detalhe_abrir(const CatItem *ci) {
  if (!ci || strncmp(ci->imdb, "tt", 2)) return 0;
  abrir(ci->imdb, ci->tipo, ci->titulo, ci->poster, 1, SDL_GetTicks());
  { Reacao *r = achar(ci->imdb);
    // THE SOURCE STORED in the pending item counts for more than the search now: the
    // recommendation may have left the server's list after the question was asked.
    if (r && r->rec && !c.rec) { c.rec = r->rec; snprintf(c.nome, sizeof c.nome, "%s", r->nome); } }
  c.nota = reacao_nota(ci->imdb);
  c.estrelas = c.nota > 0;
  c.anim = 0.0f; ultimoAgora = SDL_GetTicks();
  return 1;
}

// Casa (2026-12-15): item 50, the card for the whole title, already on the stars (the thumbs chooser covers the three
// quick answers; whoever asks for "Rate with stars" wants the half-star row). With no rating yet it starts at 7 ("I like
// this"), the same middle the chooser uses, and nothing is saved until OK.
int reacao_detalhe_estrelas(const CatItem *ci) {
  if (!reacao_detalhe_abrir(ci)) return 0;
  c.estrelas = 1;
  if (!c.nota) c.nota = 7;
  c.notaA = c.nota; c.varredura = 0;
  return 1;
}

// Casa (2026-12-15): item 50, see reacao.h. An episode keeps the episode path of reacao_nota_definir (local + Trakt only:
// Simkl has no episode ratings); a title goes through responder, so the reaction state, the activity event and the
// Trakt/Simkl upload are the card's. 0 removes: the local note is cleared and both services get the "remove" request.
void reacao_polegar(const char *id, const char *tipo, const char *titulo, int nota) {
  if (!id || strncmp(id, "tt", 2)) return;
  if (strchr(id, ':')) {
    if (nota > 0) { reacao_nota_definir(id, nota); return; }
    if (reacao_nota(id) > 0) salvarNota(id, 0);
    if (trakt_ativo()) trakt_avaliar(id, "series", 0);
    printf("[reacao] %s -> nota removida\n", id);
    fflush(stdout);
    return;
  }
  linhaCom(id, tipo, titulo);   // type and name for Trakt/Simkl and the activity line, even with no card open
  if (nota > 0) { reacao_nota_definir(id, nota); return; }
  reacao_esquecer(id, tipo && !strcmp(tipo, "series") ? "series" : "movie", 1);
  printf("[reacao] %s -> nota removida\n", id);
  fflush(stdout);
}

int reacao_episodio_abrir(const CatItem *ci, int t, int e) {
  if (!ci || strncmp(ci->imdb, "tt", 2) || t < 0 || e <= 0) return 0;
  char id[40]; snprintf(id, sizeof id, "%s:%d:%d", ci->imdb, t, e);
  abrir(id, "series", ci->titulo, ci->poster, 1, SDL_GetTicks());
  c.estrelas = 1; c.nota = reacao_nota(id);
  if (!c.nota) c.nota = 8;
  ultimoAgora = SDL_GetTicks();
  return 1;
}

void reacao_detalhe_dica(const CatItem *ci, float a) {
  char perg[256];
  TxtLinha l;
  float x, y, w;
  // The open card (from the page) draws above everything, with its own spring.
  if (c.aberto && !perfis_sessao_atual(c.sessao)) c.aberto = 0;
  if (c.aberto && c.modoDetalhe && !c.modoPainel) {
    ultimoAgora = SDL_GetTicks();
    if (c.escrevendo) { teclado_atualizar(1.0f / 60.0f, SDL_GetTicks()); tecladoResultado(); }
    c.anim = notaMola(c.anim, 1.0f, 1.0f / 60.0f, NV_MOLA_TELA);
    { int i;
      for (i = 0; i < 3; i++)
        c.focoA[i] = notaMola(c.focoA[i], c.foco == i ? 1.0f : 0.0f, 1.0f / 60.0f,
                               c.foco == i ? NV_MOLA_FOCO : NV_MOLA_DESFOCO); }
    reacao_desenhar(SDL_GetTicks(), NV_TELA_H - 48.0f);
    return;
  }
  if (c.modoDetalhe && !c.aberto && !c.modoPainel) c.anim = 0.0f;
  if (a < 0.01f) return;
  // Casa (2026-12-15): item 37, the rating "in the Netflix style" (owner, 15/12): the corner reminder is a pill
  // with the three reactions, thumbs down, thumbs up and heart, that bounce one after the other every few
  // seconds, so the page says "UP rates this" with the familiar marks instead of a grey line. Once rated, the
  // pill carries the mark of the saved note (3 = not for me, 7 = liked, 9 = loved, the card's buttons; any
  // star note falls in the nearest one) with a short pop when it changes. Fixed size: only the icons scale
  // inside their own cells, nothing moves the text.
  {
    static const char *const MARCA[3] = { "pl_thumbs-down", "pl_thumbs-up", "aj_heart" };
    static int notaAnt = -1;
    static Uint32 popEm;
    static char imdbAnt[24];
    const Uint32 agora = SDL_GetTicks();
    const float cel = 34.0f, ic = 24.0f;
    float ar, ag, ab;
    int n = ci && ci->imdb[0] ? reacao_nota(ci->imdb) : 0;
    if (!ci || strncmp(ci->imdb, "tt", 2)) return;
    ajustes_acento(&ar, &ag, &ab);
    // Casa (2026-12-15): the pop belongs to one title; moving to another title only re-arms it.
    if (strcmp(imdbAnt, ci->imdb)) { snprintf(imdbAnt, sizeof imdbAnt, "%s", ci->imdb); notaAnt = -1; popEm = 0; }
    if (n != notaAnt) { if (notaAnt >= 0 && n > 0) popEm = agora; notaAnt = n; }
    if (ajustes_animacoes_reduzidas_usuario()) popEm = 0;
    if (n > 0) {
      char tx[160];
      const int m = n >= 9 ? 2 : n >= 6 ? 1 : 0;
      float k = popEm && agora - popEm < 420u ? (float)(agora - popEm) / 420.0f : 1.0f;
      float esc = 1.0f + 0.35f * sinf(k * 3.14159f);
      snprintf(tx, sizeof tx, "%s · %d.%d", i18n("Sua nota"), n / 2, (n % 2) * 5);
      plrui_decimal(tx);
      l = txt_linha(TXT_G18M, tx, 243, 242, 239, 255);
      w = cel + 10.0f + (float)l.w;
      x = NV_TELA_W - RX_MARGEM - w;
      y = NV_TELA_H - 48.0f - (float)l.h;
      gfx_cor((GfxRect){ x - 18.0f, y - 10.0f, w + 36.0f, (float)l.h + 20.0f }, 0.5f, .094f, .098f, .11f, .96f * a);
      { float d = ic * esc, cx = x + cel * 0.5f, cy = y + (float)l.h * 0.5f;
        gfx_icone((GfxRect){ cx - d * 0.5f, cy - d * 0.5f, d, d }, MARCA[m], ar, ag, ab, a * .95f); }
      txt_desenhar_alpha(l, x + cel + 10.0f, y, a * 0.9f);
      return;
    }
    {
      // Casa (07/12/2026): the icon already draws the arrow; drop the one in the text.
      const char *t = i18n("↑ nota em estrelas");
      if (!strncmp(t, "↑", strlen("↑"))) t += strlen("↑");
      while (*t == ' ') t++;
      snprintf(perg, sizeof perg, "%s", t);
    }
    l = txt_linha_corta(TXT_G18M, perg, 176, 180, 190, 255, 520.0f);
    w = 24.0f + 12.0f + 3.0f * cel + 14.0f + (float)l.w;
    x = NV_TELA_W - RX_MARGEM - w;
    y = NV_TELA_H - 48.0f - (float)l.h;
    gfx_cor((GfxRect){ x - 18.0f, y - 10.0f, w + 36.0f, (float)l.h + 20.0f }, 0.5f, .094f, .098f, .11f, .96f * a);
    gfx_icone((GfxRect){x, y + (l.h - 24) * .5f, 24, 24}, "aj_arrow-up", .78f, .80f, .83f, a);
    // The wave: every 3.2 s each mark rises in turn (160 ms apart), a soft bump of 30 %.
    { const float fase = ajustes_animacoes_reduzidas_usuario() ? 3199.0f : (float)(agora % 3200u);
      for (int i = 0; i < 3; i++) {
        float u = (fase - 160.0f * i) / 360.0f, esc = 1.0f, cy = y + (float)l.h * 0.5f;
        float cx = x + 36.0f + cel * (i + 0.5f), d;
        if (u > 0.0f && u < 1.0f) esc = 1.0f + 0.30f * sinf(u * 3.14159f);
        d = ic * esc;
        gfx_icone((GfxRect){ cx - d * 0.5f, cy - d * 0.5f - 3.0f * (esc - 1.0f) / 0.30f, d, d }, MARCA[i],
                  i == 2 ? ar : .86f, i == 2 ? ag : .87f, i == 2 ? ab : .89f, a * (0.80f + 0.2f * (esc - 1.0f) / 0.30f));
      }
    }
    txt_desenhar_alpha(l, x + 36.0f + 3.0f * cel + 14.0f, y, a * .85f);
  }
}

void reacao_teste_abrir(const char *imdb, const char *titulo, const char *midia,
                        long long rec, const char *nomeRec, int envia) {
  abrir(imdb, midia, titulo, "", 0, ultimoAgora);
  c.rec = rec;
  snprintf(c.nome, sizeof c.nome, "%s", nomeRec ? nomeRec : "");
  c.envia = envia;
}

// The card is (or is still leaving) on the player's screen.
int reacao_visivel(void) { return c.anim > 0.01f && c.imdb[0] && !c.modoDetalhe; }

// --- aba Amigos ("Ja assisti") ------------------------------------------------------

int reacao_rec_abrir(long long rec, const char *imdb, const char *titulo, const char *midia,
                     const char *poster, const char *nome, float cx) {
  char id[24];
  if (rec <= 0 || !imdb) return 0;
  atividade_id_puro(id, sizeof id, imdb);
  if (strncmp(id, "tt", 2)) return 0;
  fecharTeclado();
  abrir(id, midia, titulo, poster, 1, SDL_GetTicks());
  // THE SOURCE IS THE ROW WHERE THE PERSON PRESSED OK, not the search by title.
  c.rec = rec;
  snprintf(c.nome, sizeof c.nome, "%s", nome ? nome : "");
  c.modoPainel = 1;
  c.cx = cx;
  c.anim = 0.0f;
  ultimoAgora = SDL_GetTicks();
  return 1;
}

int reacao_painel_aberta(void) { return c.aberto && c.modoPainel; }

void reacao_painel_atualizar(float dt, Uint32 agora) {
  int i;
  ultimoAgora = agora;
  if (!c.modoPainel) return;
  if (c.escrevendo) { teclado_atualizar(dt, agora); tecladoResultado(); }
  c.anim = anim_mola(c.anim, c.aberto ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  for (i = 0; i < 3; i++)
    c.focoA[i] = anim_mola(c.focoA[i], (c.aberto && c.foco == i) ? 1.0f : 0.0f, dt,
                           c.foco == i ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  if (!c.aberto && c.anim < 0.01f) { c.modoPainel = 0; c.imdb[0] = 0; }
}

void reacao_painel_desenhar(Uint32 agora) {
  if (!c.modoPainel || c.anim < 0.01f) return;
  { GfxRect tela = { 0, 0, 1920.0f, 1080.0f };
    gfx_cor(tela, 0.0f, 0, 0, 0, 0.55f * c.anim); }
  reacao_desenhar(agora, NV_TELA_H);
}

int reacao_passo(void) { return c.aberto ? c.passo : -1; }
