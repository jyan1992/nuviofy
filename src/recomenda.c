#include "arteurl.h"
// Friends recommendations: see the long note in recomenda.h for why the service is our own
// and why "realtime" here means polling.
//
// WHAT THIS FILE KEEPS ON DISK, and why not just the id: `recomendacoes.txt` holds title,
// poster, sender and the phrase. The Social tab must draw on the FIRST frame at startup,
// before the catalog exists and before the network answers. That is exactly why salvos.c
// stores title and poster instead of a bare list of ids (see the note in salvos.h). The
// cursor and the ETag live in `recomendacoes-cursor.txt`: without persisting the ETag, the
// first poll after every startup would download the whole list just to find out nothing
// changed.
//
// WHAT IT DOES NOT KEEP: the token. The identity is built on every cycle from trakt.c or
// sessao.c and only goes in the request header.
#include "recomenda.h"
#include "atividade.h"
#include "dados.h"
#include "rede.h"
#include "js.h"
#include "trakt.h"
#include "simklauth.h"
#include "sessao.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "idioma.h"
#include "ajustes.h"
#include "progresso.h"
#include "salvos.h"
#include "logotitulo.h"
#include "artemetahub.h"
#include "perfis.h"
#include "recresp.h"
#define NV_ESCALA_TELA_ATIVA   // measured from the screen of the active factor (escala.h)
#include "escala.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// EMPTY IS THE DEFAULT, not an oversight: tools/env.sh only emits -DNV_REC_URL when
// NUVIO_REC_URL exists in local.properties, and the owner publishes builds without it.
// See recomenda_ativo().
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif

static int recPerfil = 1;
static uint64_t recSessaoDona;
typedef struct {
  uint64_t sessao, viaSessao;
  int perfil;
  unsigned vezNome;
  char nomes[8][96], perfilCab[40], viaVista[80];
} RecFioContexto;
static pthread_key_t recFioChave;
static pthread_once_t recFioUmaVez = PTHREAD_ONCE_INIT;
static int recFioChaveOk;
static void recFioChaveCriar(void) {
  recFioChaveOk = pthread_key_create(&recFioChave, free) == 0;
}
static RecFioContexto *recFioContexto(void) {
  pthread_once(&recFioUmaVez, recFioChaveCriar);
  if (!recFioChaveOk) return NULL;
  RecFioContexto *c = pthread_getspecific(recFioChave);
  if (!c) {
    c = calloc(1, sizeof *c);
    if (!c || pthread_setspecific(recFioChave, c) != 0) { free(c); return NULL; }
  }
  return c;
}
static uint64_t recSessaoFio(void) {
  RecFioContexto *c = recFioContexto();
  return c ? c->sessao : UINT64_MAX;
}
static int recSessaoDefinir(uint64_t sessao) {
  RecFioContexto *c = recFioContexto();
  if (!c) return 0;
  c->sessao = sessao; c->perfil = perfis_ativo();
  return 1;
}
static const char *recArquivo(const char *base) {
  RecFioContexto *c = recFioContexto();
  if (!c) return "";
  // O fio conserva o perfil capturado; a UI usa o dono do cache carregado.
  int perfil = c->sessao ? c->perfil : recPerfil;
  if (perfil == 1) return base;
  char *nome = c->nomes[c->vezNome++ % 8];
  const char *ext = strrchr(base, '.');
  size_t n = ext ? (size_t)(ext - base) : strlen(base);
  snprintf(nome, 96, "%.*s-p%d%s", (int)n, base, perfil, ext ? ext : "");
  return nome;
}
static char *recLer(const char *nome) {
  return dados_ler(nome);
}
static void recApagar(const char *nome) {
  dados_apagar(nome);
  if (recPerfil == 1) {
    char antigo[96]; const char *fim = strstr(nome, "-p1.");
    if (fim) { snprintf(antigo, sizeof antigo, "%.*s%s", (int)(fim - nome), nome, fim + 3); dados_apagar(antigo); }
  }
}

#define REC_ARQ        recArquivo("recomendacoes.txt")
#define REC_ARQ_CURSOR recArquivo("recomendacoes-cursor.txt")
#define REC_ARQ_CARTAO recArquivo("recomendacoes-cartao.txt")
// Who I am to the service: stable id and pairing code. Kept apart from the other two
// because it has a different lifetime: the list and the cursor change every cycle, this
// changes once in the life of the account.
#define REC_ARQ_EU     recArquivo("recomendacoes-eu.txt")
// THE ANSWER ABOUT APPEARING FOR OTHERS, in its OWN file and not in a column of
// `recomendacoes-eu.txt`. Both have the same lifetime, but not the same owner: `eu` is
// returned by the server and rewritten at every startup, while this is a choice of the
// PERSON and only the person writes it. One extra field in the server file would be one
// line of code less and one more chance that the person's answer gets overwritten by a
// network response.
#define REC_ARQ_APARECER recArquivo("recomendacoes-aparecer.txt")
#define REC_ARQ_DONO "recomendacoes-dono.txt" // account UUID; never the token

#define REC_INTERVALO_MS  60000u   // sondagem com o app aberto
#define REC_ESPERA_MS      2000u   // no identity yet: try again soon
#define REC_CONTATOS_MS  600000u   // a lista de contatos muda devagar
#define REC_TEMPO_REDE       12    // segundos por requisicao
// BACKOFF WHEN THE SERVER DOES NOT ANSWER (#203). 36 people saw the Worker go past 12 s
// between 22h and 1h; each TV insisted every 60 s, adding load to a server that was
// already slow. Each failure in a row (no answer or 5xx) doubles the wait, up to 8x
// (8 min); the first good answer returns to normal. Runs on its own thread: none of this
// touches the interface.
#define REC_RECUO_MAX        3
static int recFalhas;
static void recMarcarRede(int st) {
  if (recSessaoFio() && !perfis_sessao_travar(recSessaoFio())) return;
  if (st >= 200 && st < 500 && st != 401) recFalhas = 0;
  else if (recFalhas < REC_RECUO_MAX) recFalhas++;
  if (recSessaoFio()) perfis_sessao_destravar();
}

// Opening card, with the same look as the one in atualizacao.c.
// WIDE AND WITH A SMALLER POSTER: the measure came from the first capture. With 1120 px of
// width and a 260 px poster, the text column was 704 px and "Um Sonho de Liberdade" was cut
// to "Um Sonho de...". The title is the only piece of data the person needs to read here:
// if it does not fit, the card is useless.
#define RC_W        1280.0f
#define RC_H         470.0f
#define RC_X        ((NV_TELA_W - RC_W) * 0.5f)
#define RC_Y        ((NV_TELA_H - RC_H) * 0.5f)
#define RC_PAD        56.0f
#define RC_POSTER_W  220.0f
#define RC_POSTER_H  330.0f
#define RC_ABRIR_MS  280.0f
#define RC_FECHAR_MS 160.0f
// Avatar of the sender, on the card. 56 is the smallest size at which the INITIAL can
// still be read at 3 m, the same calculation PS_AV_MIN does in perfilsel.c. The difference
// is that there the disc is the whole screen, while here it shares the line with the name.
#define RC_LOGO_W    520.0f
#define RC_LOGO_H     96.0f
#define RC_AVATAR     56.0f
#define RC_AVATAR_GAP 18.0f

// REC_SELO_H and REC_SELO_GAP live in recomenda.h: whoever draws needs them to place the
// row of badges.
// The IMDb yellow mark, in the same proportion as the badge in detail.c (60x30), reduced
// to fit the 568 px column of the panel. The measures live in recomenda.h, see the comment
// there.

// The ready-made models. The FINAL TEXT goes through i18n when drawn, like everything else.
// What travels to the server is the INDEX, not the phrase, so the same recommendation
// reaches a TV in Portuguese and the other in English.
static const char *MODELOS[REC_MODELOS] = {
  "Assiste isso hoje",
  "Melhor do ano",
  "Confia em mim",
  "Você vai chorar",
  "Dá pra ver junto?",
  "Terminei, sua vez"
};

// --- ESTADO, TODO ATRAS DO MUTEX ---------------------------------------------
static SDL_mutex *mtx;
static SDL_Thread *fio;
static int fioLigado, fioParar;

static RecItem    itens[REC_MAX];
static int        nItens;
static RecContato contatos[REC_CONTATOS_MAX];
static int        nContatos;
static long long  cursor;
static char       etagRec[96];
static int        registrado;
static char       meuId[96];
static char       meuCodigo[16];
// UNIFIED IDENTITY (F08). `identRecurso` = this session's /v1/eu said "identidade1";
// without it nothing about joining accounts shows up. `identTrakt` = the slug linked to
// this person (verified). One request at a time, like the code link: it is always one OK
// on a line that stays waiting.
static int  identRecurso;
static char identTrakt[64];
static int  identPedido;          // 0 nada, 1 unir, 2 separar
// One result PER SERVICE (REC_IDENT_*): Trakt is the usual one (identOp). Simkl and
// Letterboxd go through the same single request (identProv), one at a time.
static int  identOpP[REC_IDENT_N];
#define identOp identOpP[REC_IDENT_TRAKT]
static int  identProv;            // de quem e o identPedido
static char identArg[40];         // declared Letterboxd username to send
static int  identSimklLig;        // Simkl verificado neste perfil
static char identLbUsuario[40];   // Letterboxd declarado ("" = nenhum)
static int  identSimklOff;        // o servidor respondeu 501: sem SIMKL_CLIENT_ID

// APPEARING FOR OTHER PEOPLE. `aparecer` is one of the three REC_APARECER_*.
// `aparecerPendente` is -1 when there is nothing to tell the server, or 0/1 to send. There
// are two fields and not one because "the person's answer" and "what is still to notify"
// have different lifetimes: the answer is definitive on disk the same instant the person
// presses OK, while the notice can take three network cycles.
static int aparecer;
static int aparecerPendente = -1;

static RecSugestao sugestoes[REC_SUGESTOES_MAX];
static int         nSugestoes;
// One at a time, like `removerId`, for the same reason: it is always one OK on a screen
// that waits for the answer.
static char        sugAdicionar[96];
// Asks for the suggestion list out of schedule (when opening the Social tab). Otherwise it
// follows the contacts clock, see REC_CONTATOS_MS.
static int         pedirSugestoes;

// CONTACT REQUESTS. There are three and none of them is a queue: linking by code, removing
// someone and rescanning Trakt happen one at a time, each triggered by an OK on a screen
// that waits for the answer. A vector here would be structure with no use, the same
// reasoning the note on the send `fila` already makes.
static char vincCodigo[16];
static char vincNome[64];
static int  vincEstado;
static char removerId[96];
static int  pedirTrakt, traktEstado, traktAchados;

// Send queue: ONE at a time, on purpose. The flow is "I pick a friend, I pick a phrase, I
// confirm". There is no way for the owner to trigger two before seeing the result of the
// first, and a real queue would be structure with no use.
static struct {
  char imdb[24], tipo[8], titulo[160], poster[NV_ARTE_URL_MAX], ano[16];
  char para[96], texto[72];
  int  modelo;
  int  nota;                  // hundredths, like the `nota` of CatItem
  int  cheia;
} fila;
static int envioEstado;
// Ids to confirm as seen on the server. One full poll fits (the server returns at most 50
// at a time).
static long long vistoFila[REC_MAX];
static int       nVistoFila;

static int      pedidoAgora;
static Uint32   proximoMs, contatosMs;
static int contatosForcar;

// GENERATION, incremented by recomenda_esquecer. A cycle already in flight when someone
// left the account would come back with the list of who left and WRITE it back to disk.
// Clearing everything and seeing it reappear seconds later is the worst kind of defect,
// because whoever saw it cannot reproduce it. The thread reads the generation before the
// request and discards the answer if it changed.
static unsigned geracao;

// Cartao de abertura (so o fio principal toca nisto).
static int   cartaoAberto, cartaoMostrado;
static float cartaoEntrada;
static RecItem cartaoItem;
static char  pedido[24];
static int   temPedido;

// =============================================================================
// FRIENDS BEYOND TRAKT: state (public profile, search, requests, feed).
// See the long note in recomenda.h and docs/SOCIAL-PRIVACIDADE.md.
// =============================================================================
//
// WHERE THE PROFILE LIVES: recomendacoes-perfil.txt, and only there. It is deleted by
// recomenda_esquecer (account switch, sign out): a person who leaves does not leave their
// nickname and bio on a TV that someone else is going to use. On the server it keeps
// existing PER IDENTITY until the person unpublishes (Settings) or erases the social data.
// Their next TV adopts it on the first /v1/eu.
#define REC_ARQ_PERFIL recArquivo("recomendacoes-perfil.txt")

static const char *const GENERO_ID[REC_GENEROS_N] = {
  "acao", "aventura", "animacao", "comedia", "crime", "documentario", "drama",
  "familia", "fantasia", "ficcao", "misterio", "romance", "suspense", "terror"
};
// i18n keys (Portuguese), in the same order as the ids.
static const char *const GENERO_ROT[REC_GENEROS_N] = {
  "Ação", "Aventura", "Animação", "Comédia", "Crime", "Documentário", "Drama",
  "Família", "Fantasia", "Ficção científica", "Mistério", "Romance", "Suspense",
  "Terror"
};
const char *rec_genero_id(int i) {
  return (i >= 0 && i < REC_GENEROS_N) ? GENERO_ID[i] : "";
}
const char *rec_genero_rotulo(int i) {
  return (i >= 0 && i < REC_GENEROS_N) ? GENERO_ROT[i] : "";
}

static RecPerfil perfil;
static int       perfilTocado;     // the person changed it: do not adopt the server one
static unsigned  perfilVersao;     // sobe a cada mudanca local (ver enviarPerfil)
static int       perfilPendente;   // 0 nada, 1 publicar, 2 despublicar
static int       ativPendente = -1;
static int       apagarPendente;

// THE SOCIAL OPERATION IN PROGRESS. One at a time, like link/remove: it is always one OK on
// a screen that waits for the answer.
enum { SOC_BUSCAR = 1, SOC_GOSTO, SOC_VER, SOC_PEDIR, SOC_ACEITAR, SOC_RECUSAR,
       SOC_CANCELAR, SOC_BLOQUEAR, SOC_DESBLOQ, SOC_PEDIDOS, SOC_BLOQUEADOS,
       SOC_COMUNIDADE };
static int  socOp;
static char socArg[400];
static int  socEstado;
static unsigned socVersao;

static RecPessoa achados[REC_COMUNIDADE_MAX];   // busca/gosto usam so REC_BUSCA_MAX
static int       nAchados, achadosOrigem;
static int       comMais, comPagina, comFechada;
static RecPessoa cartaoP;
static int       temCartao;
static char      cartaoRec[6][72];
static int       nCartaoRec;
static RecPessoa pedidosRec[REC_PEDIDOS_MAX];
static int       nPedidos;
static unsigned  pedidosVersao;
static struct { char pub[16]; char nome[64]; } bloq[REC_BLOQ_MAX];
static int       nBloq;

// Activity to send. Four are enough: the player generates one event per title, and the
// queue empties every 200 ms cycle.
#define ATIV_FILA 4
static struct { char imdb[24], tipo[8], titulo[160], ano[8]; int nota, agora; }
  ativFila[ATIV_FILA];
static int    nAtivFila;
// What has already been said, so as not to repeat it on every frame or on every resume.
static char   ativUltimo[24];
static int    ativUltimoAgora;
static Uint32 ativUltimoMs;

// The friends' feed as it came from the last read, so the "View profile" screen of the
// Nuvio friend (social.c) answers WITHOUT network.
#define FEED_MAX 30
static struct { char de[96]; char imdb[24], titulo[160], tipo[8]; int agora; long long criado; }
  feed[FEED_MAX];
static int nFeed;

// Defined further below, in the public part of this section. Declared here because start
// and responder_aparecer (which comes first) use them.
static void gravarPerfil(void);
static void carregarPerfil(void);
static void perfilZerarPublico(void);
// Social redesign (end of file). Call with the mutex TAKEN.
static void socNovoLimpar(int apagar);
static void socNovoCarregar(void);
static void socNovoRegistrado(const char *nome, const char *exib, int alcance);
static void avisarAlcance(void);

// "Social features" turned off (per profile, ajustes.h) removes the whole service: no
// network call, no screen. Every function here already starts with this check.
int recomenda_ativo(void) { return NV_REC_URL[0] != 0 && ajustes_social(); }
int recomenda_aberta(void) { return cartaoAberto; }

const char *recomenda_modelo(int i) {
  return (i >= 0 && i < REC_MODELOS) ? MODELOS[i] : NULL;
}

const char *recomenda_pediu_abrir(void) {
  if (!temPedido) return NULL;
  temPedido = 0;
  return pedido;
}

// --- FILE ---------------------------------------------------------------------
//
// One line per recommendation, fields separated by TAB and the TITLE LAST: the same format
// and the same reason as salvos.c. TAB because film titles have ";" and "|" and never tabs,
// and the last field needs no separator after it. A field missing on read becomes empty and
// the line stays valid, so a future version with more columns does not invalidate the file
// of whoever already uses the app.
//
// v1: id criado visto modelo tipo ano de deNome imdb poster texto | titulo
// v2: ... the same, plus NOTA and DEAVATAR                          | titulo
//
// THE NEW COLUMNS GO BEFORE THE TITLE because the title is the only field that can contain
// anything, so it is read as "the rest of the line".
//
// WHO DECIDES THE VERSION IS THE TAB COUNT OF THE LINE ITSELF, not the "# nuvio
// recomendacoes vN" header. There are 11 tabs in v1 and 13 in v2, always: an empty field
// still uses its separator, and semTab guarantees that no VALUE contains a tab. By the
// header, a file truncated on the first line (or copied without it) would be read with the
// wrong offset and the title would become the score. By the count, each line explains
// itself. The header is still written as v2, for anyone opening the file by hand.
#define REC_TABS_V1 11
#define REC_TABS_V2 13

static int contaTabs(const char *s) {
  int n = 0;
  for (; *s; s++) if (*s == '\t') n++;
  return n;
}

// Strips TAB and line breaks from what came from the network. The server already limits
// size and free text to a-z0-9, but the display NAME comes from Trakt and Supabase without
// that cleaning: a name with a tab would split the line in two.
static void semTab(char *s) {
  for (; *s; s++) if (*s == '\t' || *s == '\n' || *s == '\r') *s = ' ';
}

static char *campo(char **p) {
  char *ini = *p, *t;
  if (!ini) return (char *)"";
  t = strchr(ini, '\t');
  if (t) { *t = 0; *p = t + 1; } else { *p = NULL; }
  return ini;
}

// Chamar com o mutex TOMADO.
static void gravar(void) {
  // 1400 AND NOT 1000 since v2: poster (512) + deAvatar (256) + title (160) + de (96) +
  // deNome (64) + the rest already exceed 1100 bytes on a full line, and with the old limit
  // the last line would be cut in the middle of a URL.
  size_t cap = (size_t)REC_MAX * (1400u + NV_ARTE_URL_MAX - 512u) + 64u;
  char *buf = (char *)malloc(cap);
  size_t k = 0;
  int i;
  if (!buf) return;
  k += (size_t)snprintf(buf + k, cap - k, "# nuvio recomendacoes v2\n");
  for (i = 0; i < nItens && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k,
                          "%lld\t%lld\t%d\t%d\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t"
                          "%d\t%s\t%s\n",
                          itens[i].id, itens[i].criado, itens[i].visto,
                          itens[i].modelo, itens[i].tipo, itens[i].ano,
                          itens[i].de, itens[i].deNome, itens[i].imdb,
                          itens[i].poster, itens[i].texto,
                          itens[i].nota, itens[i].deAvatar, itens[i].titulo);
  dados_gravar(REC_ARQ, buf);
  free(buf);
}

// Call with the mutex TAKEN. The ETag goes together with the cursor because the two only
// make sense as a pair: an ETag saved with the wrong cursor asks for a 304 for a different
// question than the one that was asked.
static void gravarCursor(void) {
  char s[160];
  snprintf(s, sizeof s, "%lld\t%s\n", cursor, etagRec);
  dados_gravar(REC_ARQ_CURSOR, s);
}

// Chamar com o mutex TOMADO.
static void gravarEu(void) {
  char t[160];
  snprintf(t, sizeof t, "%s\t%s\n", meuId, meuCodigo);
  dados_gravar(REC_ARQ_EU, t);
}

// Call with the mutex TAKEN. `dados_gravar` and not `dados_gravar_leve`: this is an answer
// from the PERSON and not re-obtainable data. Losing the poster list costs one download.
// Losing a "no" costs asking again someone who had already answered: a consent question
// that reappears teaches people to answer without reading.
static void gravarAparecer(void) {
  char s[32];
  snprintf(s, sizeof s, "%d\n", aparecer);
  dados_gravar(REC_ARQ_APARECER, s);
}

void recomenda_iniciar(void) {
  char *b, *linha, *prox;
  if (!recomenda_ativo()) return;
  uint64_t sessao = perfis_sessao_geracao();
  if (!perfis_sessao_travar(sessao)) return;
  char usuario[80], jwt[3000];
  int identidade = sessao_identidade_local_copiar(usuario, sizeof usuario, jwt, sizeof jwt);
  memset(jwt, 0, sizeof jwt);
  // Without login (or without the account module) the owner is empty: the local cache loads,
  // and only the cache of ANOTHER account is discarded below.
  if (identidade <= 0) usuario[0] = 0;
  b = dados_ler(REC_ARQ_DONO);
  if (b) {
    b[strcspn(b, "\r\n")] = 0;
    if (strcmp(b, usuario)) recomenda_esquecer_conta();
    free(b);
  }
  // Migrates the existing primary cache on first open. From now on, another account refuses
  // the banks BEFORE drawing, even without network.
  if (!dados_gravar(REC_ARQ_DONO, usuario)) { perfis_sessao_destravar(); return; }
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (!recSessaoDona) {
    recPerfil = perfis_ativo();
    recSessaoDona = perfis_sessao_geracao();
  }
  nItens = 0;
  b = recLer(REC_ARQ);
  for (linha = b; linha && *linha && nItens < REC_MAX; linha = prox) {
    char *p, *fim = strchr(linha, '\n');
    RecItem *r;
    int tabs;
    prox = fim ? fim + 1 : NULL;
    if (fim) *fim = 0;
    if (linha[0] == '#' || !linha[0]) continue;
    // BEFORE campo(), which swaps each TAB for a terminator.
    tabs = contaTabs(linha);
    p = linha;
    r = &itens[nItens];
    memset(r, 0, sizeof *r);
    r->id     = atoll(campo(&p));
    r->criado = atoll(campo(&p));
    r->visto  = atoi(campo(&p));
    r->modelo = atoi(campo(&p));
    snprintf(r->tipo,   sizeof r->tipo,   "%s", campo(&p));
    snprintf(r->ano,    sizeof r->ano,    "%s", campo(&p));
    snprintf(r->de,     sizeof r->de,     "%s", campo(&p));
    snprintf(r->deNome, sizeof r->deNome, "%s", campo(&p));
    snprintf(r->imdb,   sizeof r->imdb,   "%s", campo(&p));
    snprintf(r->poster, sizeof r->poster, "%s", campo(&p));
    snprintf(r->texto,  sizeof r->texto,  "%s", campo(&p));
    // v1 DOES NOT HAVE THESE TWO, and this is not a corrupted file: it is the cache written by
    // the version installed today on the owner's TV. Without this branch the owner's title
    // would be read as the score, and the list would open with four lines with no name.
    if (tabs >= REC_TABS_V2) {
      r->nota = atoi(campo(&p));
      snprintf(r->deAvatar, sizeof r->deAvatar, "%s", campo(&p));
    }
    snprintf(r->titulo, sizeof r->titulo, "%s", p ? p : "");
    if (r->id <= 0 || strncmp(r->imdb, "tt", 2)) continue;   // linha inutil
    nItens++;
  }
  free(b);
  b = recLer(REC_ARQ_CURSOR);
  if (b) {
    char *p = b, *fimLinha = strchr(b, '\n');
    if (fimLinha) *fimLinha = 0;
    cursor = atoll(campo(&p));
    snprintf(etagRec, sizeof etagRec, "%s", p ? p : "");
    free(b);
  }
  // THE CODE COMES FROM DISK BEFORE THE NETWORK. `registrado` stays 0 on purpose: the cycle
  // still calls /v1/eu (and that is what updates the person's `visto` on the server). What
  // this block avoids is the friends screen opening with the code field blank for one or two
  // seconds every time the TV turns on.
  b = recLer(REC_ARQ_EU);
  if (b) {
    char *p = b, *fimLinha = strchr(b, '\n');
    if (fimLinha) *fimLinha = 0;
    snprintf(meuId, sizeof meuId, "%s", campo(&p));
    snprintf(meuCodigo, sizeof meuCodigo, "%s", p ? p : "");
    free(b);
  }
  // THE ANSWER ABOUT APPEARING COMES FROM DISK AND NOT FROM THE NETWORK, which is why it is
  // read here and not on the first cycle. The Social tab can open in the first second, and a
  // "not asked" state caused by a missing server answer would show the consent screen again
  // to someone who already answered.
  aparecer = REC_APARECER_NAO_PERGUNTADO;
  b = recLer(REC_ARQ_APARECER);
  if (b) {
    int v = atoi(b);
    if (v == REC_APARECER_NAO || v == REC_APARECER_SIM) aparecer = v;
    free(b);
  }
  carregarPerfil();
  socNovoCarregar();
  printf("[recomenda] %d na lista local, cursor %lld, aparecer %d\n",
         nItens, cursor, aparecer);
  fflush(stdout);
  SDL_UnlockMutex(mtx);
  perfis_sessao_destravar();
  avisarAlcance();
}

int recomenda_n(void) {
  int n;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx); n = nItens; SDL_UnlockMutex(mtx);
  return n;
}

int recomenda_n_novas(void) {
  int i, n = 0;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx);
  for (i = 0; i < nItens; i++) if (!itens[i].visto) n++;
  SDL_UnlockMutex(mtx);
  return n;
}

int recomenda_item(int i, RecItem *saida) {
  int ok = 0;
  if (!recomenda_ativo() || !mtx || !saida) return 0;
  SDL_LockMutex(mtx);
  if (i >= 0 && i < nItens) { *saida = itens[i]; ok = 1; }
  SDL_UnlockMutex(mtx);
  return ok;
}

int recomenda_contatos(RecContato *saida, int max) {
  int i, n;
  if (!recomenda_ativo() || !mtx || !saida || max < 1) return 0;
  SDL_LockMutex(mtx);
  n = nContatos < max ? nContatos : max;
  for (i = 0; i < n; i++) saida[i] = contatos[i];
  SDL_UnlockMutex(mtx);
  return n;
}

// End of a JSON string that starts at the quote `p` (right after the closing quote).
static const char *fimCadeia(const char *p) {
  if (!p || *p != '"') return p;
  for (p++; *p && *p != '"'; p++) if (*p == '\\' && p[1]) p++;
  return *p ? p + 1 : p;
}

int rec_contato_ids(const char *p, const char *f, RecContato *c) {
  const char *e;
  if (!c) return 0;
  c->nIds = 0;
  e = p ? js_array(p, f, "ids") : NULL;
  while (e && (!f || e < f) && *e == '"' && c->nIds < REC_CONTATO_IDS) {
    char v[80] = "";
    // Only "provider:subject". The rest is ignored without dropping the contact.
    if (js_cadeia(e, v, sizeof v) && strchr(v, ':') && strchr(v, ':')[1])
      snprintf(c->ids[c->nIds++], sizeof c->ids[0], "%s", v);
    e = js_prox(fimCadeia(e));
  }
  return c->nIds;
}

int rec_contatos_canonica(const RecContato *c, int n, const char *id, char *dst, size_t tam) {
  int i, k;
  if (!c || !id || !id[0]) return 0;
  for (i = 0; i < n; i++)
    for (k = 0; k < c[i].nIds && k < REC_CONTATO_IDS; k++)
      if (!strcmp(c[i].ids[k], id) && strcmp(c[i].id, id)) {
        if (dst && tam) snprintf(dst, tam, "%s", c[i].id);
        return 1;
      }
  return 0;
}

// The contact (copy) that proved to be `id`. 1 when found.
static int contatoCanonico(const char *id, RecContato *saida) {
  int i, ok = 0;
  char c[96];
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx);
  if (rec_contatos_canonica(contatos, nContatos, id, c, sizeof c))
    for (i = 0; i < nContatos; i++)
      if (!strcmp(contatos[i].id, c)) { *saida = contatos[i]; ok = 1; break; }
  SDL_UnlockMutex(mtx);
  return ok;
}

int recomenda_pessoa_canonica(const char *id, char *dst, size_t tam) {
  RecContato c;
  if (!contatoCanonico(id, &c)) return 0;
  if (dst && tam) snprintf(dst, tam, "%s", c.id);
  return 1;
}

int recomenda_identidade_situacao(void) {
  int r;
  if (!recomenda_ativo() || !mtx) return REC_IDENT_INDISPONIVEL;
  SDL_LockMutex(mtx);
  r = !identRecurso ? REC_IDENT_INDISPONIVEL
    : identTrakt[0] ? REC_IDENT_UNIDA
    : (trakt_ativo() && sessao_logada()) ? REC_IDENT_PODE_UNIR : REC_IDENT_SEM_TRAKT;
  SDL_UnlockMutex(mtx);
  return r;
}
int recomenda_identidade_op(void) {
  int v;
  if (!mtx) return REC_IDENT_OP_NADA;
  SDL_LockMutex(mtx); v = identOp; SDL_UnlockMutex(mtx);
  return v;
}
void recomenda_identidade_op_limpar(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (identOp != REC_IDENT_OP_INDO) identOp = REC_IDENT_OP_NADA;
  SDL_UnlockMutex(mtx);
}
const char *recomenda_identidade_trakt(void) {
  // Static copy: the screen reads it per frame, the thread only swaps it on /v1/eu.
  static char c[64];
  if (!mtx) return "";
  SDL_LockMutex(mtx); snprintf(c, sizeof c, "%s", identTrakt); SDL_UnlockMutex(mtx);
  return c;
}
static int identOcupado(void) {
  int i;
  for (i = 0; i < REC_IDENT_N; i++) if (identOpP[i] == REC_IDENT_OP_INDO) return 1;
  return 0;
}
static int identEnfileirar(int prov, int op, const char *arg) {
  int ok = 0;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx);
  if (identRecurso && !identOcupado()) {
    identPedido = op; identProv = prov; identOpP[prov] = REC_IDENT_OP_INDO;
    snprintf(identArg, sizeof identArg, "%s", arg ? arg : "");
    pedidoAgora = 1; ok = 1;
  }
  SDL_UnlockMutex(mtx);
  return ok;
}
int recomenda_identidade_unir(void)    { return identEnfileirar(REC_IDENT_TRAKT, 1, NULL); }
int recomenda_identidade_separar(void) { return identEnfileirar(REC_IDENT_TRAKT, 2, NULL); }

// SIMKL AND LETTERBOXD (F08, rows of the Social tab). Simkl: only if this TV already has
// Simkl login (the token is the one from Settings, never asked again) or if one is already
// linked (so it can be unlinked). Letterboxd: whenever the server knows; the username is
// DECLARED, the server checks nothing, and only the person sees it.
int recomenda_identidade_estado(int prov) {
  int r = REC_IDENT_E_INDISPONIVEL;
  if ((prov != REC_IDENT_SIMKL && prov != REC_IDENT_LETTERBOXD) || !recomenda_ativo() || !mtx)
    return r;
  SDL_LockMutex(mtx);
  if (identRecurso) {
    if (prov == REC_IDENT_SIMKL)
      r = identSimklLig ? REC_IDENT_E_LIGADO : identSimklOff ? REC_IDENT_E_SEM_SERVICO
        : simklauth_token()[0] ? REC_IDENT_E_PODE : REC_IDENT_E_INDISPONIVEL;
    else
      r = identLbUsuario[0] ? REC_IDENT_E_LIGADO : REC_IDENT_E_PODE;
  }
  SDL_UnlockMutex(mtx);
  return r;
}
int recomenda_identidade_op_de(int prov) {
  int v;
  if (prov < 0 || prov >= REC_IDENT_N || !mtx) return REC_IDENT_OP_NADA;
  SDL_LockMutex(mtx); v = identOpP[prov]; SDL_UnlockMutex(mtx);
  return v;
}
void recomenda_identidade_op_limpar_de(int prov) {
  if (prov < 0 || prov >= REC_IDENT_N || !mtx) return;
  SDL_LockMutex(mtx);
  if (identOpP[prov] != REC_IDENT_OP_INDO) identOpP[prov] = REC_IDENT_OP_NADA;
  SDL_UnlockMutex(mtx);
}
const char *recomenda_identidade_usuario_letterboxd(void) {
  static char c[40];
  if (!mtx) return "";
  SDL_LockMutex(mtx); snprintf(c, sizeof c, "%s", identLbUsuario); SDL_UnlockMutex(mtx);
  return c;
}
int recomenda_identidade_simkl_unir(void)       { return identEnfileirar(REC_IDENT_SIMKL, 1, NULL); }
int recomenda_identidade_simkl_separar(void)    { return identEnfileirar(REC_IDENT_SIMKL, 2, NULL); }
int recomenda_identidade_letterboxd_declarar(const char *usuario) {
  char u[40]; size_t i, n = 0;
  // minusculas, a-z 0-9 _ (o que o servidor aceita); o resto some.
  for (i = 0; usuario && usuario[i] && n + 1 < sizeof u; i++) {
    char c = usuario[i];
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') u[n++] = c;
  }
  u[n] = 0;
  if (n < 2 || n > 30) return 0;
  return identEnfileirar(REC_IDENT_LETTERBOXD, 1, u);
}
int recomenda_identidade_letterboxd_separar(void) { return identEnfileirar(REC_IDENT_LETTERBOXD, 2, NULL); }

int recomenda_aparecer(void) {
  int v;
  // NO SERVICE, NO QUESTION. A package without NUVIO_REC_URL has no Social tab, and answering
  // "not asked" here would make the consent screen exist in an app where it cannot lead
  // anywhere.
  if (!recomenda_ativo() || !mtx) return REC_APARECER_NAO;
  SDL_LockMutex(mtx); v = aparecer; SDL_UnlockMutex(mtx);
  return v;
}

void recomenda_responder_aparecer(int sim) {
  if (!recomenda_ativo()) return;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  aparecer = sim ? REC_APARECER_SIM : REC_APARECER_NAO;
  aparecerPendente = sim ? 1 : 0;
  gravarAparecer();
  // "NO" ALSO HIDES THE PROFILE: the route /v1/descobrivel=0 really unpublishes on the
  // server, and the device has to agree (otherwise Settings would say "discoverable" for a
  // profile that no longer exists there).
  if (!sim && perfil.publicado) {
    perfilZerarPublico(); perfilTocado = 1; perfilVersao++; perfilPendente = 0;
    gravarPerfil();
  }
  SDL_UnlockMutex(mtx);
  // REQUESTS A CYCLE NOW because a "yes" only counts once the server knows, and its visible
  // effect (the suggestions) comes in the same cycle.
  recomenda_pedir_agora();
}

int recomenda_n_sugestoes(void) {
  int n;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx); n = nSugestoes; SDL_UnlockMutex(mtx);
  return n;
}

int recomenda_sugestao(int i, RecSugestao *saida) {
  int ok = 0;
  if (!recomenda_ativo() || !mtx || !saida) return 0;
  SDL_LockMutex(mtx);
  if (i >= 0 && i < nSugestoes) { *saida = sugestoes[i]; ok = 1; }
  SDL_UnlockMutex(mtx);
  return ok;
}

int recomenda_adicionar_sugerido(const char *id) {
  if (!recomenda_ativo() || !id || !id[0]) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (sugAdicionar[0]) { SDL_UnlockMutex(mtx); return 0; }
  snprintf(sugAdicionar, sizeof sugAdicionar, "%s", id);
  // REMOVES FROM THE LOCAL LIST RIGHT AWAY, as recomenda_remover_contato does with the removed
  // contact, and for the same reason: otherwise the name stays suggested for up to 200 ms,
  // which is plenty of time for a second OK to send the same request.
  { int i, k = 0;
    for (i = 0; i < nSugestoes; i++)
      if (strcmp(sugestoes[i].id, id)) sugestoes[k++] = sugestoes[i];
    nSugestoes = k; }
  SDL_UnlockMutex(mtx);
  recomenda_pedir_agora();
  return 1;
}

const char *recomenda_meu_codigo(void) {
  // STATIC AND COPIED, not a pointer to `meuCodigo`: the network thread rewrites that vector
  // when /v1/eu answers, and whoever draws would be holding a pointer into memory that
  // changes under it. It is 16 bytes.
  static char copia[16];
  if (!recomenda_ativo() || !mtx) return "";
  SDL_LockMutex(mtx);
  snprintf(copia, sizeof copia, "%s", meuCodigo);
  SDL_UnlockMutex(mtx);
  return copia;
}

int recomenda_vincular(const char *codigo) {
  char limpo[16];
  size_t k = 0;
  if (!recomenda_ativo() || !codigo) return 0;
  // THE CLEANUP IS HERE, not on the server: the TV keypad only delivers a-z0-9, but a code
  // dictated over the phone arrives with spaces in the middle and with the capital letters of
  // someone reading from a photo. Six exact characters or nothing, so the 400 "invalid code"
  // never has to leave the device.
  for (; *codigo && k + 1 < sizeof limpo; codigo++) {
    char c = *codigo;
    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) limpo[k++] = c;
  }
  limpo[k] = 0;
  if (k != 6) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (vincCodigo[0] || vincEstado == REC_VINC_INDO) { SDL_UnlockMutex(mtx); return 0; }
  snprintf(vincCodigo, sizeof vincCodigo, "%s", limpo);
  vincNome[0] = 0;
  vincEstado = REC_VINC_INDO;
  SDL_UnlockMutex(mtx);
  recomenda_pedir_agora();
  return 1;
}

int recomenda_vinculo_estado(void) {
  int e;
  if (!mtx) return REC_VINC_NADA;
  SDL_LockMutex(mtx); e = vincEstado; SDL_UnlockMutex(mtx);
  return e;
}

const char *recomenda_vinculo_nome(void) {
  static char copia[64];
  if (!mtx) return "";
  SDL_LockMutex(mtx);
  snprintf(copia, sizeof copia, "%s", vincNome);
  SDL_UnlockMutex(mtx);
  return copia;
}

void recomenda_vinculo_limpar(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (vincEstado != REC_VINC_INDO) { vincEstado = REC_VINC_NADA; vincNome[0] = 0; }
  SDL_UnlockMutex(mtx);
}

int recomenda_procurar_trakt(void) {
  if (!recomenda_ativo()) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (traktEstado == REC_TRAKT_INDO) { SDL_UnlockMutex(mtx); return 0; }
  pedirTrakt = 1;
  traktEstado = REC_TRAKT_INDO;
  traktAchados = 0;
  SDL_UnlockMutex(mtx);
  recomenda_pedir_agora();
  return 1;
}

int recomenda_trakt_estado(void) {
  int e;
  if (!mtx) return REC_TRAKT_NADA;
  SDL_LockMutex(mtx); e = traktEstado; SDL_UnlockMutex(mtx);
  return e;
}

int recomenda_trakt_achados(void) {
  int n;
  if (!mtx) return 0;
  SDL_LockMutex(mtx); n = traktAchados; SDL_UnlockMutex(mtx);
  return n;
}

void recomenda_trakt_limpar(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (traktEstado != REC_TRAKT_INDO) traktEstado = REC_TRAKT_NADA;
  SDL_UnlockMutex(mtx);
}

int recomenda_remover_contato(const char *id) {
  if (!recomenda_ativo() || !id || !id[0]) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (removerId[0]) { SDL_UnlockMutex(mtx); return 0; }
  snprintf(removerId, sizeof removerId, "%s", id);
  // REMOVES FROM THE LOCAL LIST RIGHT AWAY. The server confirmation arrives in the next cycle
  // and the list is re-read after it. Without this, the removed name stays on screen for up to
  // 200 ms, which is enough for the person to press OK again and send the same removal twice.
  { int i, k = 0;
    for (i = 0; i < nContatos; i++)
      if (strcmp(contatos[i].id, id)) contatos[k++] = contatos[i];
    nContatos = k; }
  SDL_UnlockMutex(mtx);
  recomenda_pedir_agora();
  return 1;
}

void recomenda_marcar_vistas(void) {
  int i, mudou = 0;
  if (!recomenda_ativo() || !mtx) return;
  SDL_LockMutex(mtx);
  for (i = 0; i < nItens; i++) {
    if (itens[i].visto) continue;
    itens[i].visto = 1;
    mudou = 1;
    if (nVistoFila < REC_MAX) vistoFila[nVistoFila++] = itens[i].id;
  }
  if (mudou) { gravar(); pedidoAgora = 1; }
  SDL_UnlockMutex(mtx);
}

int recomenda_envio_estado(void) {
  int e;
  if (!mtx) return REC_ENVIO_NADA;
  SDL_LockMutex(mtx); e = envioEstado; SDL_UnlockMutex(mtx);
  return e;
}

void recomenda_envio_limpar(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (envioEstado != REC_ENVIO_INDO) envioEstado = REC_ENVIO_NADA;
  SDL_UnlockMutex(mtx);
}

// =============================================================================
// FRIENDS BEYOND TRAKT: public API (what the screen and the player call).
// =============================================================================

// The same cleaning as the server (limparTexto): a-z0-9 and space, lowercase. Doing here what
// the server would do avoids the person seeing "Ana Luiza!" and sending "ana luiza".
static void limpaCurto(char *dst, size_t tam, const char *src, size_t max) {
  size_t k = 0;
  int espaco = 0;
  if (!src) src = "";
  for (; *src && k < max && k + 1 < tam; src++) {
    char c = *src;
    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      if (espaco && k) dst[k++] = ' ';
      espaco = 0;
      if (k + 1 < tam && k < max) dst[k++] = c;
    } else espaco = 1;
  }
  dst[k] = 0;
}

// Chamar com o mutex TOMADO.
static void gravarPerfil(void) {
  char t[400];
  snprintf(t, sizeof t, "%d\t%d\t%d\t%d\t%u\t%d\t%s\t%s\n",
           perfil.publicado, perfil.foto, perfil.recentes, perfil.ativ,
           perfil.generos, perfilTocado, perfil.apelido, perfil.bio);
  dados_gravar(REC_ARQ_PERFIL, t);
}

static void carregarPerfil(void) {
  char *b = recLer(REC_ARQ_PERFIL);
  memset(&perfil, 0, sizeof perfil);
  perfilTocado = 0;
  if (!b) return;
  { char *p = b, *fim = strchr(b, '\n');
    if (fim) *fim = 0;
    perfil.publicado = atoi(campo(&p));
    perfil.foto      = atoi(campo(&p));
    perfil.recentes  = atoi(campo(&p));
    perfil.ativ      = atoi(campo(&p));
    perfil.generos   = (unsigned)strtoul(campo(&p), NULL, 10);
    perfilTocado     = atoi(campo(&p));
    limpaCurto(perfil.apelido, sizeof perfil.apelido, campo(&p), REC_APELIDO_MAX);
    limpaCurto(perfil.bio, sizeof perfil.bio, p ? p : "", REC_BIO_MAX);
    if (perfil.ativ < 0 || perfil.ativ > 2) perfil.ativ = 0;
    perfil.generos &= (1u << REC_GENEROS_N) - 1u;
    // A profile published without a nickname does not exist: the server would refuse it, and the
    // screen would have nothing to show as "my profile".
    if (perfil.publicado && strlen(perfil.apelido) < 2) perfil.publicado = 0; }
  free(b);
}

int recomenda_perfil(RecPerfil *saida) {
  if (!saida) return 0;
  memset(saida, 0, sizeof *saida);
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx); *saida = perfil; SDL_UnlockMutex(mtx);
  return 1;
}

int recomenda_pesquisavel(void) {
  int v;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx); v = perfil.publicado; SDL_UnlockMutex(mtx);
  return v;
}

int recomenda_perfil_publicar(const RecPerfil *p) {
  RecPerfil novo;
  if (!recomenda_ativo() || !p) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  novo = *p;
  limpaCurto(novo.apelido, sizeof novo.apelido, p->apelido, REC_APELIDO_MAX);
  limpaCurto(novo.bio, sizeof novo.bio, p->bio, REC_BIO_MAX);
  if (strlen(novo.apelido) < 2) return 0;
  novo.generos &= (1u << REC_GENEROS_N) - 1u;
  novo.foto = novo.foto ? 1 : 0;
  novo.recentes = novo.recentes ? 1 : 0;
  novo.publicado = 1;
  SDL_LockMutex(mtx);
  // The activity level is a separate decision (Settings): publishing the profile does not turn
  // it on or off. It only changes when the caller sent a different value.
  if (novo.ativ < 0 || novo.ativ > 2) novo.ativ = perfil.ativ;
  if (novo.ativ != perfil.ativ) ativPendente = novo.ativ;
  perfil = novo;
  perfilTocado = 1;
  perfilVersao++;
  perfilPendente = 1;
  // Publishing AND appearing are the same choice: whoever publishes a profile accepts being
  // suggested to others (the server sets `descobrivel` in the same call).
  aparecer = REC_APARECER_SIM;
  aparecerPendente = -1;
  gravarAparecer();
  gravarPerfil();
  SDL_UnlockMutex(mtx);
  recomenda_verificar();
  SDL_LockMutex(mtx); pedidoAgora = 1; SDL_UnlockMutex(mtx);
  return 1;
}

// Chamar com o mutex TOMADO.
static void perfilZerarPublico(void) {
  perfil.publicado = 0;
  perfil.apelido[0] = 0;
  perfil.bio[0] = 0;
  perfil.generos = 0;
  perfil.foto = 0;
  perfil.recentes = 0;
}

void recomenda_perfil_despublicar(void) {
  if (!recomenda_ativo()) return;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  perfilZerarPublico();
  perfilTocado = 1;
  perfilVersao++;
  perfilPendente = 2;
  // "Not appearing" is the answer the person gave, not "not asked": nobody is asked again
  // after turning it off.
  aparecer = REC_APARECER_NAO;
  aparecerPendente = -1;
  gravarAparecer();
  gravarPerfil();
  SDL_UnlockMutex(mtx);
  recomenda_verificar();
  SDL_LockMutex(mtx); pedidoAgora = 1; SDL_UnlockMutex(mtx);
}

void recomenda_atividade_nivel(int nivel) {
  if (!recomenda_ativo()) return;
  if (nivel < 0) nivel = 0;
  if (nivel > 2) nivel = 2;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  perfil.ativ = nivel;
  perfilTocado = 1;
  perfilVersao++;
  ativPendente = nivel;
  // Turning it off clears what has not gone out yet: nothing the person has just denied can
  // be sent after the gesture.
  if (nivel == 0 && !perfil.recentes) nAtivFila = 0;
  gravarPerfil();
  SDL_UnlockMutex(mtx);
  recomenda_verificar();
  SDL_LockMutex(mtx); pedidoAgora = 1; SDL_UnlockMutex(mtx);
}

void recomenda_apagar_dados_sociais(void) {
  if (!recomenda_ativo()) return;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  memset(&perfil, 0, sizeof perfil);
  perfilTocado = 1;
  perfilVersao++;
  perfilPendente = 0;
  ativPendente = -1;
  apagarPendente = 1;
  nAtivFila = 0;
  aparecer = REC_APARECER_NAO;
  aparecerPendente = -1;
  gravarAparecer();
  gravarPerfil();
  SDL_UnlockMutex(mtx);
  recomenda_verificar();
  SDL_LockMutex(mtx); pedidoAgora = 1; SDL_UnlockMutex(mtx);
}

// --- operacoes sociais ---------------------------------------------------------

static int socIniciar(int op, const char *arg) {
  if (!recomenda_ativo()) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (socEstado == REC_SOC_INDO) { SDL_UnlockMutex(mtx); return 0; }
  socOp = op;
  socVersao++;
  snprintf(socArg, sizeof socArg, "%s", arg ? arg : "");
  socEstado = REC_SOC_INDO;
  SDL_UnlockMutex(mtx);
  recomenda_verificar();
  SDL_LockMutex(mtx); pedidoAgora = 1; SDL_UnlockMutex(mtx);
  return 1;
}

// Public handle: 10 letters/numbers. Refusing it here saves a 404 from the server and, above
// all, prevents anything bigger than the buffer from reaching the JSON.
static int pubValido(const char *s) {
  int n = 0;
  if (!s) return 0;
  for (; *s; s++, n++)
    if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9'))) return 0;
  return n == 10;
}

int recomenda_buscar(const char *texto) {
  char q[48];
  limpaCurto(q, sizeof q, texto, 40);
  // Spaces are removed: the server compares nicknames without them, and a dictated code
  // ("ab cd 12") has to become the code.
  { char *w = q, *r = q; for (; *r; r++) if (*r != ' ') *w++ = *r; *w = 0; }
  if (strlen(q) < 3) {
    if (mtx) { SDL_LockMutex(mtx); socEstado = REC_SOC_CURTA; SDL_UnlockMutex(mtx); }
    return 0;
  }
  return socIniciar(SOC_BUSCAR, q);
}
// The saved items (local list) enter as an interest signal, alongside what was completed.
// salvos.c is not thread-safe and the request leaves from the network thread, so the ids are
// copied HERE, on the interface thread, before being queued.
#define GOSTO_SALVOS_MAX 20
static char gostoSalvos[GOSTO_SALVOS_MAX][24];
static int  nGostoSalvos;
int recomenda_sugeridos_gosto(void) {
  int i, n = 0, total = salvos_n();
  for (i = 0; i < total && n < GOSTO_SALVOS_MAX; i++) {
    const SalvoItem *it = salvos_item(i);
    if (!it || strncmp(it->id, "tt", 2)) continue;
    SDL_LockMutex(mtx);
    snprintf(gostoSalvos[n], sizeof gostoSalvos[n], "%s", it->id);
    SDL_UnlockMutex(mtx);
    n++;
  }
  SDL_LockMutex(mtx); nGostoSalvos = n; SDL_UnlockMutex(mtx);
  return socIniciar(SOC_GOSTO, "");
}
int recomenda_comunidade(int pagina) {
  char arg[16];
  if (pagina < 0) pagina = 0;
  snprintf(arg, sizeof arg, "%d", pagina);
  return socIniciar(SOC_COMUNIDADE, arg);
}
int recomenda_comunidade_mais(void)    { return comMais; }
int recomenda_comunidade_pagina(void)  { return comPagina; }
int recomenda_comunidade_fechada(void) { return comFechada; }
int recomenda_ver_perfil(const char *pub)     { return pubValido(pub) && socIniciar(SOC_VER, pub); }
int recomenda_pedir_amizade(const char *pub)  { return pubValido(pub) && socIniciar(SOC_PEDIR, pub); }
int recomenda_aceitar(const char *pub)        { return recomenda_responder_pedido(pub, 1); }
int recomenda_recusar(const char *pub)        { return recomenda_responder_pedido(pub, 0); }
int recomenda_cancelar_pedido(const char *pub){ return pubValido(pub) && socIniciar(SOC_CANCELAR, pub); }
int recomenda_desbloquear(const char *pub)    { return pubValido(pub) && socIniciar(SOC_DESBLOQ, pub); }
int recomenda_listar_pedidos(void)    { return socIniciar(SOC_PEDIDOS, ""); }
int recomenda_listar_bloqueados(void) { return socIniciar(SOC_BLOQUEADOS, ""); }
// Blocking accepts the handle (from a card) OR the id (from the friends list, where it is
// already known). The prefix says which one it is.
int recomenda_bloquear(const char *pubOuId) {
  char arg[112];
  if (!pubOuId || !pubOuId[0]) return 0;
  if (pubValido(pubOuId)) snprintf(arg, sizeof arg, "p:%s", pubOuId);
  else if (strchr(pubOuId, ':') && strlen(pubOuId) < 100) snprintf(arg, sizeof arg, "i:%s", pubOuId);
  else return 0;
  return socIniciar(SOC_BLOQUEAR, arg);
}

int recomenda_soc_estado(void) {
  int e;
  if (!mtx) return REC_SOC_NADA;
  SDL_LockMutex(mtx); e = socEstado; SDL_UnlockMutex(mtx);
  return e;
}
void recomenda_soc_limpar(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (socEstado != REC_SOC_INDO) socEstado = REC_SOC_NADA;
  SDL_UnlockMutex(mtx);
}

int recomenda_n_achados(void) {
  int n;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx); n = nAchados; SDL_UnlockMutex(mtx);
  return n;
}
int recomenda_achado(int i, RecPessoa *saida) {
  int ok = 0;
  if (!recomenda_ativo() || !mtx || !saida) return 0;
  SDL_LockMutex(mtx);
  if (i >= 0 && i < nAchados) { *saida = achados[i]; ok = 1; }
  SDL_UnlockMutex(mtx);
  return ok;
}
int recomenda_achados_origem(void) { return achadosOrigem; }
int recomenda_cartao(RecPessoa *saida) {
  int ok = 0;
  if (!recomenda_ativo() || !mtx || !saida) return 0;
  SDL_LockMutex(mtx);
  if (temCartao) { *saida = cartaoP; ok = 1; }
  SDL_UnlockMutex(mtx);
  return ok;
}
int recomenda_cartao_n_recentes(void) { return nCartaoRec; }
int recomenda_cartao_recente(int i, char *titulo, size_t tam) {
  int ok = 0;
  if (!mtx || !titulo || !tam) return 0;
  SDL_LockMutex(mtx);
  if (i >= 0 && i < nCartaoRec) { snprintf(titulo, tam, "%s", cartaoRec[i]); ok = 1; }
  SDL_UnlockMutex(mtx);
  return ok;
}
int recomenda_n_pedidos(void) {
  int n;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx); n = nPedidos; SDL_UnlockMutex(mtx);
  return n;
}
int recomenda_pedido(int i, RecPessoa *saida) {
  int ok = 0;
  if (!recomenda_ativo() || !mtx || !saida) return 0;
  SDL_LockMutex(mtx);
  if (i >= 0 && i < nPedidos) { *saida = pedidosRec[i]; ok = 1; }
  SDL_UnlockMutex(mtx);
  return ok;
}
int recomenda_n_bloqueados(void) {
  int n;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx); n = nBloq; SDL_UnlockMutex(mtx);
  return n;
}
int recomenda_bloqueado(int i, char *pub, size_t tp, char *nome, size_t tn) {
  int ok = 0;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx);
  if (i >= 0 && i < nBloq) {
    if (pub && tp) snprintf(pub, tp, "%s", bloq[i].pub);
    if (nome && tn) snprintf(nome, tn, "%s", bloq[i].nome);
    ok = 1;
  }
  SDL_UnlockMutex(mtx);
  return ok;
}

// --- activity (the player reports; THIS module decides whether anything goes out) ---------

// THE ONLY POINT that prepares an imdb for the service. The "Continue watching" card of a
// series carries "tt123:S:E", and the server only accepts /^tt\d{1,10}$/ (HTTP 400, issues
// #363 and the activity). Everything that goes out with an imdb passes through here: the id
// of the series.
static void imdbServidor(char *dst, size_t tam, const char *src) {
  atividade_id_puro(dst, tam, src);
}

// Chamar com o mutex TOMADO.
static void ativEnfileirar(const CatItem *ci, int agora) {
  int i, k = 0;
  char idPuro[24];
  if (nAtivFila >= ATIV_FILA) return;
  imdbServidor(idPuro, sizeof idPuro, ci->imdb);
  // One title at a time in the queue: its last state is the one that counts.
  for (i = 0; i < nAtivFila; i++)
    if (strcmp(ativFila[i].imdb, idPuro)) ativFila[k++] = ativFila[i];
  nAtivFila = k;
  memset(&ativFila[nAtivFila], 0, sizeof ativFila[0]);
  snprintf(ativFila[nAtivFila].imdb,   sizeof ativFila[0].imdb,   "%s", idPuro);
  snprintf(ativFila[nAtivFila].tipo,   sizeof ativFila[0].tipo,   "%s",
           !strcmp(ci->tipo, "series") ? "series" : "movie");
  snprintf(ativFila[nAtivFila].titulo, sizeof ativFila[0].titulo, "%s", ci->titulo);
  { int j, n = 0;      // year = the first four digits of the meta, as recomenda_enviar does
    for (j = 0; ci->meta[j] && n < 4; j++)
      if (ci->meta[j] >= '0' && ci->meta[j] <= '9') ativFila[nAtivFila].ano[n++] = ci->meta[j];
      else if (n) break;
    ativFila[nAtivFila].ano[n == 4 ? 4 : 0] = 0; }
  ativFila[nAtivFila].nota = (ci->nota >= 0 && ci->nota <= 100) ? ci->nota : 0;
  ativFila[nAtivFila].agora = agora;
  nAtivFila++;
  semTab(ativFila[nAtivFila - 1].titulo);
}

void recomenda_atividade_passo(const CatItem *ci, int tocando) {
  Uint32 t;
  if (!recomenda_ativo() || !mtx || !ci || !ci->imdb[0] || !tocando) return;
  // "WATCHING NOW" ONLY AT LEVEL 2, and only once per title (and again after 20 min, so the
  // ten-minute notice does not expire while the film is still playing).
  SDL_LockMutex(mtx);
  t = SDL_GetTicks();
  if (perfil.ativ >= 2 &&
      (strcmp(ativUltimo, ci->imdb) || !ativUltimoAgora ||
       (Sint32)(t - ativUltimoMs) > 20 * 60 * 1000)) {
    snprintf(ativUltimo, sizeof ativUltimo, "%s", ci->imdb);
    ativUltimoAgora = 1;
    ativUltimoMs = t;
    ativEnfileirar(ci, 1);
  }
  SDL_UnlockMutex(mtx);
}

void recomenda_atividade_fim(const CatItem *ci, int concluiu) {
  if (!recomenda_ativo() || !mtx || !ci || !ci->imdb[0]) return;
  SDL_LockMutex(mtx);
  // Left the title: the next time it plays, "now" counts again.
  ativUltimo[0] = 0; ativUltimoAgora = 0;
  // "WATCHED" ONLY WHEN COMPLETED, and only with the switch (friends) OR the public "recently
  // seen" setting turned on. Someone who dropped it at 8% did not watch it.
  if (concluiu && (perfil.ativ >= 1 || perfil.recentes)) ativEnfileirar(ci, 0);
  SDL_UnlockMutex(mtx);
}

unsigned recomenda_geracao(void) {
  unsigned g;
  if (!mtx) return geracao;
  SDL_LockMutex(mtx); g = geracao; SDL_UnlockMutex(mtx);
  return g;
}

static void limparEstado(int apagar) {
  if (apagar) {
    char nome[48];
    snprintf(nome, sizeof nome, "amigos-vistos-p%d.txt", recPerfil);
    recApagar(nome);
  }
  if (apagar) recresp_esquecer();   // "Already watched" and the answers belong to this person, like the list
  if (!mtx) { geracao++; }
  if (!mtx) {
    if (apagar) {
      recApagar(REC_ARQ); recApagar(REC_ARQ_CURSOR);
      recApagar(REC_ARQ_CARTAO); recApagar(REC_ARQ_EU);
      recApagar(REC_ARQ_APARECER); recApagar(REC_ARQ_PERFIL);
    }
    socNovoLimpar(apagar);
    return;
  }
  SDL_LockMutex(mtx);
  geracao++;
  nItens = 0;
  nContatos = 0;
  nSugestoes = 0;
  sugAdicionar[0] = 0;
  pedirSugestoes = 0;
  // THE ANSWER GOES BACK TO "NOT ASKED", not to "no". Someone who signs into the account later
  // did not answer anything, and inheriting the "no" of whoever left would hide the question
  // from someone who never saw it. Inheriting the "yes" would be worse still. The server keeps
  // the answer PER IDENTITY, so the answer of whoever left still applies to them, and the
  // answer of whoever comes in is read on the first record.
  aparecer = REC_APARECER_NAO_PERGUNTADO;
  aparecerPendente = -1;
  nVistoFila = 0;
  cursor = 0;
  etagRec[0] = 0;
  meuId[0] = 0;
  meuCodigo[0] = 0;
  registrado = 0;
  fila.cheia = 0;
  envioEstado = REC_ENVIO_NADA;
  // THE CONTACT REQUESTS DIE HERE TOO. A link by code in flight when someone leaves the account
  // would link the WRONG person: the identity in the header is already the next account's.
  vincCodigo[0] = 0; vincNome[0] = 0; vincEstado = REC_VINC_NADA;
  identRecurso = 0; identTrakt[0] = 0; identPedido = 0;
  memset(identOpP, 0, sizeof identOpP);
  identSimklLig = 0; identLbUsuario[0] = 0; identSimklOff = 0; identArg[0] = 0;
  removerId[0] = 0;
  pedirTrakt = 0; traktEstado = REC_TRAKT_NADA; traktAchados = 0;
  // THE PROFILE, THE FINDINGS, THE REQUESTS AND THE ACTIVITY TOO. Nothing social from whoever
  // left may appear on screen (or stay in the queue) for whoever comes in: the nickname, the
  // bio, who the person searched for, who asked them for friendship, what was about to be
  // said about what they watched. The server keeps it per identity, and the next TV of theirs
  // adopts it again on the first /v1/eu.
  memset(&perfil, 0, sizeof perfil);
  perfilTocado = 0; perfilVersao++;
  perfilPendente = 0; ativPendente = -1; apagarPendente = 0;
  socOp = 0; socArg[0] = 0; socEstado = REC_SOC_NADA; socVersao++;
  nAchados = 0; achadosOrigem = 0; temCartao = 0; nCartaoRec = 0;
  comMais = comPagina = comFechada = 0;
  nPedidos = 0; nBloq = 0; pedidosVersao++; contatosForcar = 0;
  nAtivFila = 0; ativUltimo[0] = 0; ativUltimoAgora = 0;
  nFeed = 0;
  nGostoSalvos = 0;
  socNovoLimpar(apagar);
  SDL_UnlockMutex(mtx);
  avisarAlcance();
  if (apagar) {
    recApagar(REC_ARQ_PERFIL); recApagar(REC_ARQ);
    recApagar(REC_ARQ_CURSOR); recApagar(REC_ARQ_CARTAO);
    recApagar(REC_ARQ_EU); recApagar(REC_ARQ_APARECER);
  }
  cartaoAberto = 0;
  cartaoMostrado = 0;
}

// --- NETWORK ------------------------------------------------------------------
//
// Everything from here down runs ON THE THREAD, with one exception noted. The mutex is taken
// only to read the identity and to publish the result, never during the request, or drawing
// would freeze for the duration of the network call.

// Thread buffers. STATIC and not on the stack because the Supabase token can be up to 3000
// characters and a thread's stack on webOS is no place for that. Only the network thread
// touches them, and there is only one.
static char fioAut[3200];
static char fioVia[32];
static char fioPerfil[40];
static char fioUrl[600];

static int recTravarFio(void) {
  if (recSessaoFio() && !perfis_sessao_travar(recSessaoFio())) return 0;
  SDL_LockMutex(mtx);
  return 1;
}
static void recDestravarFio(void) {
  SDL_UnlockMutex(mtx);
  if (recSessaoFio()) perfis_sessao_destravar();
}

void recomenda_esquecer(void) {
  if (recSessaoFio() && !perfis_sessao_travar(recSessaoFio())) return;
  limparEstado(1);
  if (recSessaoFio()) perfis_sessao_destravar();
}

void recomenda_esquecer_conta(void) {
  // Banks stay on disk when the PROFILE is switched, but not when the whole account signs out.
  // We do not use recArquivo: the thread may be stuck on profile A.
  static const char *bases[] = {
    "recomendacoes.txt", "recomendacoes-cursor.txt", "recomendacoes-cartao.txt",
    "recomendacoes-eu.txt", "recomendacoes-aparecer.txt", "recomendacoes-perfil.txt",
    "recomendacoes-alcance.txt", "recomendacoes-feed.json", "recomendacoes-amigo.json",
    "recomendacoes-respostas.txt", "amigos-vistos.txt"
  };
  limparEstado(0);
  recresp_abrir_sessao();
  for (size_t i = 0; i < sizeof bases / sizeof bases[0]; i++) {
    dados_apagar(bases[i]);
    const char *ext = strrchr(bases[i], '.');
    size_t n = ext ? (size_t)(ext - bases[i]) : strlen(bases[i]);
    for (int p = 1; p <= CONTA_PERFIL_MAX; p++) {
      char nome[96];
      snprintf(nome, sizeof nome, "%.*s-p%d%s", (int)n, bases[i], p, ext ? ext : "");
      dados_apagar(nome);
    }
  }
  dados_apagar(REC_ARQ_DONO);
}

// EACH NUVIO PROFILE IS A PERSON IN SOCIAL. The header is only sent when the active profile
// is NOT the main one: the main one stays `nuvio:<sub>` on the server, which is why nothing
// saved before changes owner. Trakt does not carry it: the slug already belongs to a person.
// 1 when it wrote the header into `dst`.
static int perfilCab(char *dst, size_t tam, int viaNuvio) {
  const ContaPerfil *p;
  dst[0] = 0;
  if (!viaNuvio) return 0;
  p = perfis_item_ativo();
  if (!p || p->primario || p->indice < 1) return 0;
  snprintf(dst, tam, "X-Nuvio-Perfil: %d", p->indice);
  return 1;
}

// Builds the two headers that EVERY route of the service requires. Trakt is preferred when
// both exist: it is the only identity that already has a friends list ready
// (users/me/following), so it becomes contacts without the owner typing any code. 0 when
// there is no identity. "No identity" is a normal state, not an error: the app may be in its
// first second after startup.
// "Authorization: Bearer <account token>" in dst; 0 without a user session.
// Via a COPY of the token (#203): the renewal rewrites the session buffer on another thread,
// and reading it directly could send a half-written JWT.
static int bearerSessao(char *dst, size_t n) {
  char t[3000];
  int ok = sessao_token_copiar(t, sizeof t);
  if (ok) ok = snprintf(dst, n, "Authorization: Bearer %s", t) < (int)n;
  memset(t, 0, sizeof t);
  return ok;
}

// Renewing may do HTTP: it comes BEFORE the opening lock. After it, identidade/identidadeEm
// only copy the local proof and check the generation.
static void recAtualizarToken(void) {
  if (trakt_ativo()) return;
  char t[3000];
  sessao_token_copiar(t, sizeof t);
  memset(t, 0, sizeof t);
}
static int bearerSessaoLocal(char *dst, size_t n) {
  char usuario[80], t[3000];
  int ok = sessao_identidade_local_copiar(usuario, sizeof usuario, t, sizeof t);
  if (ok) ok = snprintf(dst, n, "Authorization: Bearer %s", t) < (int)n;
  memset(t, 0, sizeof t);
  return ok;
}

static char *recPostar(const char *url, int tempo, const char **cab, const char *corpo, int *status) {
  if (recSessaoFio() && !perfis_sessao_atual(recSessaoFio())) { if (status) *status = 0; return NULL; }
  return rede_postar_st(url, tempo, cab, corpo, status);
}
static char *recBaixar(const char *url, int tempo, const char **cab, int *status) {
  if (recSessaoFio() && !perfis_sessao_atual(recSessaoFio())) { if (status) *status = 0; return NULL; }
  return rede_baixar_st(url, tempo, cab, status);
}
static char *recBaixarCom(const char *url, int tempo, const char **cab) {
  if (recSessaoFio() && !perfis_sessao_atual(recSessaoFio())) return NULL;
  return rede_baixar_com(url, tempo, cab);
}
static char *recBaixarEtag(const char *url, int tempo, const char **cab, int *status, char *etag, size_t n) {
  if (recSessaoFio() && !perfis_sessao_atual(recSessaoFio())) { if (status) *status = 0; return NULL; }
  return rede_baixar_etag(url, tempo, cab, status, etag, n);
}

static int identidade(const char **cab) {
  if (perfis_precisa_escolher()) return 0;
  const char *tcab[4];
  char chave[160];
  if (trakt_ativo() && trakt_cabecalhos(tcab, fioAut, sizeof fioAut,
                                        chave, sizeof chave)) {
    snprintf(fioVia, sizeof fioVia, "X-Nuvio-Auth: trakt");
  } else if (bearerSessaoLocal(fioAut, sizeof fioAut)) {
    snprintf(fioVia, sizeof fioVia, "X-Nuvio-Auth: nuvio");
  } else {
    return 0;
  }
  cab[0] = fioAut;
  cab[1] = fioVia;
  cab[2] = perfilCab(fioPerfil, sizeof fioPerfil, !strcmp(fioVia, "X-Nuvio-Auth: nuvio"))
           ? fioPerfil : NULL;
  cab[3] = NULL;
  return 1;
}

static void url(const char *caminho) {
  snprintf(fioUrl, sizeof fioUrl, "%s%s", NV_REC_URL, caminho);
}

// Escapes for inside a JSON string. Only what is needed: quotes, slash and control characters.
// A full generator would be more code than the whole app uses.
static void jsonEsc(char *dst, size_t tam, const char *s) {
  size_t k = 0;
  if (!s) s = "";
  for (; *s && k + 7 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { dst[k++] = '\\'; dst[k++] = (char)c; }
    else if (c < 0x20)         { k += (size_t)snprintf(dst + k, tam - k, "\\u%04x", c); }
    else                        dst[k++] = (char)c;
  }
  dst[k] = 0;
}

// POST /v1/eu. Creates the person on the first call from each TV and returns the stable id.
// Without it no other route has anyone to answer to.
static int registrar(const char **cab) {
  char *r = NULL;
  char id[96] = "", codigo[16] = "";
  int st = 0, desc = 0, alc = -1;
  char nome[64] = "", exib[40] = "", corpoEu[800];
  char slugLigado[64] = "", lbLigado[40] = "";
  int recurso = 0, simklLigado = 0;
  // THE NAME AND PHOTO OF THE ACTIVE PROFILE travel along: the token of the Nuvio account says
  // no name at all (user_metadata is empty), which is why a friend added by code appeared as a
  // UUID. Without a profile in the list, empty body (the server keeps the current one).
  { if (!recTravarFio()) return 0;
    const ContaPerfil *pf = perfis_item_ativo();
    corpoEu[0] = 0;
    if (pf && pf->nome[0]) {
      char n[160], a[700];
      jsonEsc(n, sizeof n, pf->nome);
      jsonEsc(a, sizeof a, pf->avatarUrl);
      snprintf(corpoEu, sizeof corpoEu, "{\"nome\":\"%s\",\"avatar\":\"%s\"}", n, a);
    } recDestravarFio(); }
  url("/v1/eu");
  r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpoEu, &st);
  recMarcarRede(st);
  if (r && st >= 200 && st < 300) {
    alc = (int)js_num(r, r + strlen(r), "alcance", -1.0);
    js_texto_raiz(r, "nome", nome, sizeof nome);
    js_texto_raiz(r, "exibicao", exib, sizeof exib);
    // WHAT THE SERVER STORED ABOUT APPEARING. It is the authority PER IDENTITY, and this device
    // may be the person's second device.
    desc = (int)js_num(r, r + strlen(r), "descobrivel", 0.0) ? 1 : 0;
    js_texto_raiz(r, "id", id, sizeof id);
    // THE CODE ALWAYS COMES IN THIS ANSWER and the client was ignoring it. It is the only point
    // where it exists: there is no route to ask "what is my code?" later, because /v1/eu is
    // already that route.
    js_texto_raiz(r, "codigo", codigo, sizeof codigo);
    // FEATURE DETECTION (F08): a server with migration 008 says "identidade1" and lists the linked
    // identities. Old server: neither field, and the client keeps working exactly as before.
    { const char *e = js_array(r, NULL, "recursos");
      while (e && *e == '"') {
        char v[32] = "";
        if (js_cadeia(e, v, sizeof v) && !strcmp(v, "identidade1")) recurso = 1;
        e = js_prox(fimCadeia(e));
      } }
    { const char *e = js_array(r, NULL, "identidades");
      while (e && *e == '{') {
        const char *f = js_fim(e);
        char prov[16] = "", suj[64] = "";
        js_texto(e, f, "provedor", prov, sizeof prov);
        js_texto(e, f, "sujeito", suj, sizeof suj);
        if (!strcmp(prov, "trakt") && js_num(e, f, "verificado", 0.0) > 0 && suj[0])
          snprintf(slugLigado, sizeof slugLigado, "%s", suj);
        if (!strcmp(prov, "simkl") && js_num(e, f, "verificado", 0.0) > 0) simklLigado = 1;
        if (!strcmp(prov, "letterboxd") && suj[0]) snprintf(lbLigado, sizeof lbLigado, "%s", suj);
        e = js_prox(f);
      } }
  }
  free(r); r = NULL;
  if (!id[0]) {
    printf("[recomenda] /v1/eu nao respondeu (HTTP %d)\n", st);
    fflush(stdout);
    return 0;
  }
  // A DIFFERENT PERSON SINCE THE LAST STARTUP (#202). The cycle only notices an identity change
  // IN THE MIDDLE of a session. Turning the TV on already in another profile of the house, or
  // with Trakt in place of the Nuvio account, arrived here with the previous person's "My
  // profile" still on disk, and conciliarPerfil republished it under the new identity: the same
  // nickname twice in the others' search. The id saved in REC_ARQ_EU belongs to whoever it was.
  // If the server says another one, everything here is theirs. Same rule as a switch in the
  // middle of a session: forget, and the next cycle registers cleanly.
  { int outra;
    if (!recTravarFio()) { free(r); return 0; }
    outra = meuId[0] && strcmp(meuId, id);
    recDestravarFio();
    if (outra) {
      printf("[recomenda] identidade mudou desde o ultimo arranque: dados sociais locais esquecidos\n");
      fflush(stdout);
      recomenda_esquecer();
      return 0;
    } }
  if (!recTravarFio()) { free(r); return 0; }
  snprintf(meuId, sizeof meuId, "%s", id);
  if (codigo[0]) snprintf(meuCodigo, sizeof meuCodigo, "%s", codigo);
  identRecurso = recurso;
  snprintf(identTrakt, sizeof identTrakt, "%s", slugLigado);
  identSimklLig = simklLigado;
  snprintf(identLbUsuario, sizeof identLbUsuario, "%s", lbLigado);
  registrado = 1;
  gravarEu();
  socNovoRegistrado(nome, exib, alc);
  recDestravarFio();
  avisarAlcance();
  if (!recTravarFio()) { free(r); return 0; }
  // RECONCILIATION IN ONE DIRECTION ONLY, and the direction matters.
  //
  // If this device never asked and the server already says 1, the person answered YES on another
  // TV: adopting that is the right answer, and it is the only path by which `aparecer` becomes
  // YES without anyone pressing OK here. The reverse does NOT hold: a server at 0 with this device
  // at "not asked" stays "not asked", because 0 is also the state of someone who never answered
  // anything, and adopting it as "no" would erase the question without it ever having been asked.
  //
  // When this device HAS an answer and the server disagrees, the one here wins: it is newer by
  // construction, either given on this TV or coming from an earlier /v1/eu.
  if (aparecer == REC_APARECER_NAO_PERGUNTADO) {
    if (desc) { aparecer = REC_APARECER_SIM; gravarAparecer(); }
  } else if (desc != (aparecer == REC_APARECER_SIM)) {
    aparecerPendente = (aparecer == REC_APARECER_SIM) ? 1 : 0;
  }
  recDestravarFio();
  printf("[recomenda] registrado como %s, codigo %s, descobrivel %d\n",
         id, codigo[0] ? codigo : "?", desc);
  fflush(stdout);
  return 1;
}

// Builds `{"slugs":[...]}` with whoever the owner follows on Trakt, and returns how many were
// included. 0 when there is no Trakt linked or the list came back empty. In that case `corpo`
// gets a valid `{}`, because the two routes that use it accept a body without slugs (the
// suggestions route still has the friend-of-friend branch).
//
// THE LIST IS CACHED BY REC_CONTATOS_MS. It is requested by TWO routes now (suggestions and the
// manual Trakt link), and the Social tab asks for a cycle every time it opens. Without the
// cache, opening and closing the panel three times would cost three downloads of
// `users/me/following` from Trakt, which has a request limit per application, not per device.
static char     fioSlugs[6000];
static int      fioSlugsN;
static Uint32   fioSlugsMs;
static int      fioSlugsTem;

static int corpoSlugsTrakt(char *corpo, size_t tam) {
  const char *tcab[4];
  char aut[3200], chave[160], *lista;
  const char *p;
  size_t k;
  int n = 0;
  if (!recTravarFio()) return 0;
  if (fioSlugsTem && (Sint32)(SDL_GetTicks() - fioSlugsMs) < 0) {
    snprintf(corpo, tam, "%s", fioSlugs);
    n = fioSlugsN;
    recDestravarFio();
    return n;
  }
  snprintf(corpo, tam, "{}");
  int ligado = trakt_ativo() && trakt_cabecalhos(tcab, aut, sizeof aut, chave, sizeof chave);
  recDestravarFio();
  if (!ligado) return 0;
  lista = recBaixarCom("https://api.trakt.tv/users/me/following", 10, tcab);
  if (!lista) return 0;
  k = (size_t)snprintf(corpo, tam, "{\"slugs\":[");
  p = strchr(lista, '[');
  p = p ? p + 1 : NULL;
  while (p && *p && n < 200 && k + 80 < tam) {
    const char *f, *u;
    char slug[96] = "";
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_fim(p);
    u = strstr(p, "\"user\"");
    if (u && u < f) {
      const char *ui = strchr(u, '{');
      if (ui) js_texto(ui, js_fim(ui), "slug", slug, sizeof slug);
    }
    if (slug[0]) {
      char esc[128];
      jsonEsc(esc, sizeof esc, slug);
      k += (size_t)snprintf(corpo + k, tam - k, "%s\"%s\"", n ? "," : "", esc);
      n++;
    }
    p = js_prox(f);
  }
  free(lista);
  snprintf(corpo + k, tam - k, "]}");
  if (!n) { snprintf(corpo, tam, "{}"); return 0; }
  if (!recTravarFio()) return 0;
  snprintf(fioSlugs, sizeof fioSlugs, "%s", corpo);
  fioSlugsN = n;
  fioSlugsTem = 1;
  fioSlugsMs = SDL_GetTicks() + REC_CONTATOS_MS;
  recDestravarFio();
  return n;
}

// POST /v1/contatos/trakt with the slugs of whoever the owner follows.
//
// ONLY VIA THE "FIND TRAKT FRIENDS" BUTTON, and no longer on the first cycle. See the long note
// in ciclo().
static int vincularTrakt(const char **cab) {
  char corpo[6000];
  int n = corpoSlugsTrakt(corpo, sizeof corpo);
  if (!n) return 0;
  url("/v1/contatos/trakt");
  { int st = 0, vinculados = 0;
    char *r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
    // HOW MANY OF THEM ALREADY USE THE SERVICE, which is the only answer the screen cares about:
    // "2 followed suggested" is client work, "0 linked" is what the person needs to read to
    // understand why the list is still empty.
    if (r && st >= 200 && st < 300)
      vinculados = (int)js_num(r, r + strlen(r), "vinculados", 0.0);
    printf("[recomenda] %d seguidos do Trakt oferecidos, %d vinculados (HTTP %d)\n",
           n, vinculados, st);
    fflush(stdout);
    free(r);
    return vinculados; }
}

static void lerContatos(const char **cab) {
  char *r = NULL;
  const char *p;
  RecContato novos[REC_CONTATOS_MAX];
  int n = 0, st = 0;
  url("/v1/contatos");
  r = recBaixar(fioUrl, REC_TEMPO_REDE, cab, &st);
  if (!r || st < 200 || st >= 300) { free(r); r = NULL; return; }
  p = js_array(r, NULL, "contatos");
  while (p && *p == '{' && n < REC_CONTATOS_MAX) {
    const char *f = js_fim(p);
    memset(&novos[n], 0, sizeof novos[n]);
    js_texto(p, f, "id",     novos[n].id,     sizeof novos[n].id);
    js_texto(p, f, "nome",   novos[n].nome,   sizeof novos[n].nome);
    js_texto(p, f, "avatar", novos[n].avatar, sizeof novos[n].avatar);
    js_texto(p, f, "origem", novos[n].origem, sizeof novos[n].origem);
    js_texto(p, f, "apelido", novos[n].apelido, sizeof novos[n].apelido);
    js_texto(p, f, "selo",   novos[n].selo,   sizeof novos[n].selo);
    rec_contato_ids(p, f, &novos[n]);
    semTab(novos[n].nome); semTab(novos[n].apelido);
    // A contact without a name is not a broken contact. On Trakt it becomes the slug, and the slug is
    // what the owner recognizes. On a Nuvio account it becomes "Amigo #n": the rest of the id is a
    // UUID, and that is how a friend added by code used to appear on screen.
    // "Amigo #n" from the server is not a name either: when a nickname has been chosen, that is
    // what the row shows (the friend chose to be called that).
    if ((!novos[n].nome[0] || rec_nome_reserva(novos[n].nome)) && novos[n].apelido[0])
      snprintf(novos[n].nome, sizeof novos[n].nome, "%s", novos[n].apelido);
    if (!novos[n].nome[0] && novos[n].id[0])
      rec_nome_exibicao(novos[n].nome, sizeof novos[n].nome, "", novos[n].id);
    if (novos[n].id[0]) n++;
    p = js_prox(f);
  }
  free(r); r = NULL;
  if (!recTravarFio()) { free(r); return; }
  memcpy(contatos, novos, sizeof(RecContato) * (size_t)n);
  nContatos = n;
  recDestravarFio();
}

// POST /v1/descobrivel. Only sent when there is an answer to give: `aparecerPendente` is -1 in
// the usual case, so the whole cycle costs one integer test.
//
// A FAILURE DOES NOT UNDO THE ANSWER ON DISK, so the pending flag is ONLY cleared once the server
// confirms. With the network down, the choice stays recorded here and the notice goes out in the
// next cycle: the person is not asked again, and the screen does not show "yes" while the server
// thinks "no".
static void enviarAparecer(const char **cab) {
  char corpo[48];
  char *r = NULL;
  int quer, st = 0;
  if (!recTravarFio()) { free(r); return; }
  quer = aparecerPendente;
  recDestravarFio();
  if (quer < 0) return;
  snprintf(corpo, sizeof corpo, "{\"descobrivel\":%d}", quer ? 1 : 0);
  url("/v1/descobrivel");
  r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
  printf("[recomenda] aparecer=%d HTTP %d\n", quer, st);
  fflush(stdout);
  free(r); r = NULL;
  if (st >= 200 && st < 300) {
    if (!recTravarFio()) { free(r); return; }
    // ONLY CLEARS IF NOBODY CHANGED THEIR MIND IN THE MIDDLE. The person may have pressed the switch
    // again while this request was in flight. Clearing blindly would lose the second answer, which is
    // the one that counts.
    if (aparecerPendente == quer) aparecerPendente = -1;
    recDestravarFio();
  }
}

// POST /v1/sugestoes. The body carries the Trakt slugs (cached) and nothing else. The friend-of-friend
// branch is a JOIN on the server over the contacts table, which this device does not have and never
// will.
static void lerSugestoes(const char **cab) {
  char corpo[6000];
  char *r = NULL;
  const char *p;
  RecSugestao novos[REC_SUGESTOES_MAX];
  unsigned ger;
  int n = 0, st = 0;
  if (!recTravarFio()) { free(r); return; }
  ger = geracao;
  recDestravarFio();
  corpoSlugsTrakt(corpo, sizeof corpo);
  url("/v1/sugestoes");
  r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
  if (!r || st < 200 || st >= 300) { free(r); r = NULL; return; }
  p = js_array(r, NULL, "sugestoes");
  while (p && *p == '{' && n < REC_SUGESTOES_MAX) {
    const char *f = js_fim(p);
    memset(&novos[n], 0, sizeof novos[n]);
    js_texto(p, f, "id",      novos[n].id,      sizeof novos[n].id);
    js_texto(p, f, "nome",    novos[n].nome,    sizeof novos[n].nome);
    js_texto(p, f, "avatar",  novos[n].avatar,  sizeof novos[n].avatar);
    js_texto(p, f, "origem",  novos[n].origem,  sizeof novos[n].origem);
    js_texto(p, f, "viaNome", novos[n].viaNome, sizeof novos[n].viaNome);
    js_texto(p, f, "selo",    novos[n].selo,    sizeof novos[n].selo);
    semTab(novos[n].nome);
    semTab(novos[n].viaNome);
    // Without a name, the slug. Same rule as lerContatos: whoever never filled in their Trakt profile
    // appears only with the slug, and the slug is what gets recognized.
    if (!novos[n].nome[0] && novos[n].id[0])
      rec_nome_exibicao(novos[n].nome, sizeof novos[n].nome, "", novos[n].id);
    if (novos[n].id[0]) n++;
    p = js_prox(f);
  }
  free(r); r = NULL;
  if (!recTravarFio()) { free(r); return; }
  // Left the account while this was in flight: a suggestion for someone else on the screen of whoever
  // just signed in would be the worst kind of leak for this feature.
  if (ger == geracao) {
    memcpy(sugestoes, novos, sizeof(RecSugestao) * (size_t)n);
    nSugestoes = n;
  }
  recDestravarFio();
}

// POST /v1/contatos/sugerido. Returns 1 when it linked. Whoever called re-reads the contacts list
// afterwards.
static int adicionarSugerido(const char **cab, const char *id) {
  char corpo[6200], slugs[6000], esc[120];
  char *r;
  int st = 0, ok;
  jsonEsc(esc, sizeof esc, id);
  // THE SLUGS GO ALONG because the server RECALCULATES the suggestions before linking, and without
  // them the Trakt branch does not exist in that recalculation: a followed Trakt user would be refused
  // with 403 when adding, after having appeared on screen. The friend-of-friend branch needs nothing.
  corpoSlugsTrakt(slugs, sizeof slugs);
  { const char *interno = strchr(slugs, '[');
    if (interno) {
      const char *fim = strrchr(slugs, ']');
      size_t tam = fim && fim > interno ? (size_t)(fim - interno + 1) : 0;
      snprintf(corpo, sizeof corpo, "{\"id\":\"%s\",\"slugs\":%.*s}",
               esc, (int)tam, interno);
    } else {
      snprintf(corpo, sizeof corpo, "{\"id\":\"%s\"}", esc);
    } }
  url("/v1/contatos/sugerido");
  r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
  ok = r && st >= 200 && st < 300 && strstr(r, "\"ok\"") != NULL;
  printf("[recomenda] adicionar sugerido HTTP %d%s\n", st, ok ? "" : " -- falhou");
  fflush(stdout);
  free(r);
  return ok;
}

// Inserts `r` in the right position by DESCENDING id. Call with the mutex TAKEN.
//
// NOT "ALWAYS AT THE TOP", and the difference shows on the first read: the server returns the page in
// DESCENDING order (ORDER BY r.id DESC), so stacking each item on top would deliver the page
// inverted: the oldest recommendation at the top, which is exactly the row nobody wants to see first.
//
// A duplicate (same id) does not go in twice: the cursor avoids the common case, but an old disk cache
// with the cursor reset does not.
static int inserir(const RecItem *r) {
  int i, k;
  for (i = 0; i < nItens; i++) if (itens[i].id == r->id) return 0;
  for (k = 0; k < nItens && itens[k].id > r->id; k++) { }
  // When the list is full and the newcomer is older than all of them, it does not go in. The one pushed
  // out from the bottom when it enters is always the oldest, not the last one read.
  if (k >= REC_MAX) return 0;
  if (nItens < REC_MAX) nItens++;
  if (k < nItens - 1)
    memmove(&itens[k + 1], &itens[k],
            sizeof(RecItem) * (size_t)(nItens - 1 - k));
  itens[k] = *r;
  return 1;
}

// Reads ONE item from the JSON. Separate from lerRecs because it is the only part the test can exercise
// without network: see tests/recomenda.c.
static void lerItem(const char *p, const char *f, RecItem *r) {
  memset(r, 0, sizeof *r);
  r->id     = (long long)js_num(p, f, "id", 0.0);
  r->criado = (long long)js_num(p, f, "criado", 0.0);
  r->modelo = (int)js_num(p, f, "modelo", 0.0);
  r->nota   = (int)js_num(p, f, "nota", 0.0);
  r->visto  = (int)js_num(p, f, "visto", 0.0);
  // OUT OF RANGE BECOMES 0, not a badge reading "25,5": the server already refuses it, but the disk cache
  // may have come from a future version, and drawing garbage is worse than not drawing.
  if (r->nota < 0 || r->nota > 100) r->nota = 0;
  js_texto(p, f, "de",     r->de,     sizeof r->de);
  js_texto(p, f, "deNome", r->deNome, sizeof r->deNome);
  js_texto(p, f, "deAvatar", r->deAvatar, sizeof r->deAvatar);
  js_texto(p, f, "imdb",   r->imdb,   sizeof r->imdb);
  js_texto(p, f, "tipo",   r->tipo,   sizeof r->tipo);
  js_texto(p, f, "titulo", r->titulo, sizeof r->titulo);
  js_texto(p, f, "poster", r->poster, sizeof r->poster);
  js_texto(p, f, "ano",    r->ano,    sizeof r->ano);
  js_texto(p, f, "texto",  r->texto,  sizeof r->texto);
  semTab(r->deNome);
  semTab(r->deAvatar);
  semTab(r->titulo);
  semTab(r->texto);
  if (!r->tipo[0]) snprintf(r->tipo, sizeof r->tipo, "movie");
  if (!r->deNome[0] && r->de[0]) rec_nome_exibicao(r->deNome, sizeof r->deNome, "", r->de);
}

// THE "WATCHED"/ANSWER STATE THE SERVER HAS (GET /v1/rec: fields terminou/reacao/resposta/respondido on
// each item and the `respostas` vector with the state of ALL the recs, old ids included). Merged in
// recresp.c: what the person did here and has not been sent yet wins; otherwise the server adds.
// An old server sends none of this and nothing happens.
static void fundirRespostaDoServidor(const char *p, const char *f, unsigned ger) {
  long long id = (long long)js_num(p, f, "id", 0.0);
  int terminou = (int)js_num(p, f, "terminou", 0.0) > 0;
  int reacao = (int)js_num(p, f, "reacao", (double)RECRESP_SEM_REACAO);
  long long resp = (long long)js_num(p, f, "respondido", 0.0);
  char texto[RECRESP_TEXTO_MAX + 4] = "";
  if (id <= 0) return;
  js_texto(p, f, "resposta", texto, sizeof texto);
  SDL_LockMutex(mtx);
  if (ger == geracao) recresp_do_servidor(id, terminou, reacao, texto, resp);
  SDL_UnlockMutex(mtx);
}
static void fundirRespostasJson(const char *r, unsigned ger) {
  const char *p = js_array(r, NULL, "respostas");
  while (p && *p == '{') {
    const char *f = js_fim(p);
    fundirRespostaDoServidor(p, f, ger);
    p = js_prox(f);
  }
  p = js_array(r, NULL, "itens");
  while (p && *p == '{') {
    const char *f = js_fim(p);
    fundirRespostaDoServidor(p, f, ger);
    p = js_prox(f);
  }
}
// For the test (tests/recresp.c): the same path as the network, without network.
void recomenda_fundir_respostas(const char *corpo) {
  unsigned ger;
  SDL_LockMutex(mtx); ger = geracao; SDL_UnlockMutex(mtx);
  fundirRespostasJson(corpo, ger);
}

// GET /v1/rec?desde=<cursor>, with If-None-Match. Returns 1 when it spoke to the server (including the
// 304, which is the NORMAL answer and not a failure).
static int lerRecs(const char **cab) {
  const char *cabs[5];
  char cabEtag[160];
  char etagNovo[96] = "";
  char *r = NULL;
  const char *p;
  long long desde;
  unsigned ger;
  int st = 0, novos = 0;

  if (!recTravarFio()) { free(r); return 1; }
  ger = geracao;
  desde = cursor;
  { int k = 0;
    while (k < 3 && cab[k]) { cabs[k] = cab[k]; k++; }
    cabs[k] = NULL; cabs[k + 1] = NULL;
    if (etagRec[0]) {
      snprintf(cabEtag, sizeof cabEtag, "If-None-Match: %s", etagRec);
      cabs[k] = cabEtag;
    } }
  recDestravarFio();

  // ASSEMBLED IN TWO STEPS, not in one snprintf. "desde" is the parameter name the server expects, and also
  // a word in Portuguese: in a single format the i18n sweep (tools/varredura-i18n.py) flags this URL as an
  // untranslated phrase. Separating the fixed text from the number removes the false positive without
  // inventing a parameter name the server does not know.
  url("/v1/rec?desde=");
  { size_t k = strlen(fioUrl);
    snprintf(fioUrl + k, sizeof fioUrl - k, "%lld", desde); }
  r = recBaixarEtag(fioUrl, REC_TEMPO_REDE, cabs, &st,
                       etagNovo, sizeof etagNovo);
  recMarcarRede(st);
  // 304: nothing changed since the last time, which is the common case. No body, no work, and the stored
  // ETag stays valid.
  if (st == 304) { free(r); r = NULL; return 1; }
  if (!r || st < 200 || st >= 300) {
    free(r); r = NULL;
    return st != 0;
  }
  p = js_array(r, NULL, "itens");
  while (p && *p == '{') {
    const char *f = js_fim(p);
    RecItem it;
    lerItem(p, f, &it);
    if (it.id > 0 && it.imdb[0]) {
      if (!recTravarFio()) { free(r); return 1; }
      if (ger == geracao) {
        if (inserir(&it)) novos++;
        if (it.id > cursor) cursor = it.id;
      }
      recDestravarFio();
    }
    p = js_prox(f);
  }
  if (recSessaoFio() && !perfis_sessao_travar(recSessaoFio())) { free(r); return 1; }
  fundirRespostasJson(r, ger);
  if (recSessaoFio()) perfis_sessao_destravar();
  if (!recTravarFio()) { free(r); return 1; }
  // Left the account while this was in flight: nothing that came back belongs to this person, and saving
  // it would undo the logout.
  if (ger != geracao) { recDestravarFio(); free(r); r = NULL; return 1; }
  snprintf(etagRec, sizeof etagRec, "%s", etagNovo);
  if (novos) gravar();
  gravarCursor();
  recDestravarFio();
  free(r); r = NULL;
  if (novos) {
    printf("[recomenda] %d nova(s); cursor %lld\n", novos, cursor);
    fflush(stdout);
  }
  return 1;
}

static void enviarFila(const char **cab) {
  char corpo[NV_ARTE_URL_MAX * 2 + 1600];
  char t[400], po[NV_ARTE_URL_MAX * 2], ti[64], an[48], pa[260], tx[200];
  char *r = NULL;
  int st = 0, ok;
  if (!recTravarFio()) { free(r); return; }
  if (!fila.cheia) { recDestravarFio(); return; }
  jsonEsc(t,  sizeof t,  fila.titulo);
  jsonEsc(po, sizeof po, fila.poster);
  jsonEsc(ti, sizeof ti, fila.tipo);
  jsonEsc(an, sizeof an, fila.ano);
  jsonEsc(pa, sizeof pa, fila.para);
  jsonEsc(tx, sizeof tx, fila.texto);
  snprintf(corpo, sizeof corpo,
           "{\"para\":\"%s\",\"imdb\":\"%s\",\"tipo\":\"%s\",\"titulo\":\"%s\","
           "\"poster\":\"%s\",\"ano\":\"%s\",\"modelo\":%d,\"nota\":%d,"
           "\"texto\":\"%s\"}",
           pa, fila.imdb, ti, t, po, an, fila.modelo, fila.nota, tx);
  fila.cheia = 0;
  envioEstado = REC_ENVIO_INDO;
  recDestravarFio();

  url("/v1/rec");
  r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
  ok = r && st >= 200 && st < 300 && strstr(r, "\"ok\"");
  printf("[recomenda] envio HTTP %d%s\n", st, ok ? "" : " -- falhou");
  fflush(stdout);
  free(r); r = NULL;
  if (!recTravarFio()) { free(r); return; }
  envioEstado = ok ? REC_ENVIO_OK : REC_ENVIO_FALHA;
  recDestravarFio();
}

// THE THREE CONTACT REQUESTS, in one cycle: linking by code, removing someone, and rescanning the Trakt
// followed users.
//
// THE LIST IS RE-READ AFTER EACH ONE, not patched here: the server is the one that knows the name of
// whoever came in and their origin, and a copy built from memory would diverge from the real list at the
// first name difference. It costs one GET, which only happens when someone pressed OK on a friends screen.
static void tratarContatos(const char **cab) {
  char codigo[16], remover[96], sugerido[96];
  int querTrakt, mudou = 0;

  if (!recTravarFio()) { return; }
  snprintf(codigo,   sizeof codigo,   "%s", vincCodigo);   vincCodigo[0] = 0;
  snprintf(remover,  sizeof remover,  "%s", removerId);    removerId[0] = 0;
  snprintf(sugerido, sizeof sugerido, "%s", sugAdicionar); sugAdicionar[0] = 0;
  querTrakt = pedirTrakt; pedirTrakt = 0;
  recDestravarFio();

  // ADDING A SUGGESTION USES THE SAME STATE AS "LINK BY CODE" (REC_VINC_*), not a similar pair of enums:
  // both actions end the same way for whoever is looking, "so-and-so became a contact" or "it failed", and
  // two state machines for one sentence would diverge at the first fix, as the sentence drawing of the model
  // diverged before rec_frase.
  if (sugerido[0]) {
    int ok = adicionarSugerido(cab, sugerido);
    if (!recTravarFio()) { return; }
    vincEstado = ok ? REC_VINC_OK : REC_VINC_FALHA;
    vincNome[0] = 0;
    // RE-READS THE SUGGESTIONS IN THE SAME CYCLE, not ten minutes later. Whoever became a contact has to leave
    // the suggested list, and whoever the server refused (the person revoked between the screen and the OK)
    // has to leave too.
    pedirSugestoes = 1;
    recDestravarFio();
    mudou = 1;
  }

  if (codigo[0]) {
    char corpo[64], nome[64] = "", *r;
    int st = 0, estado;
    snprintf(corpo, sizeof corpo, "{\"codigo\":\"%s\"}", codigo);
    url("/v1/contatos");
    r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
    if (st >= 200 && st < 300 && r) {
      // "nome" only exists inside "contato" in this answer, so the first occurrence is the right one.
      js_texto(r, r + strlen(r), "nome", nome, sizeof nome);
      estado = REC_VINC_OK;
      mudou = 1;
    } else if (st == 404) {
      estado = REC_VINC_NAO_ACHOU;
    } else if (st == 400) {
      // THE SERVER RETURNS 400 FOR TWO CASES, and the body is the only way to tell them apart: "invalid code"
      // (which recomenda_vincular already prevents from leaving here) and "this code is yours". Saying "code not
      // found" to someone who typed their own code sends them to check something that is correct.
      estado = (r && strstr(r, "seu")) ? REC_VINC_EU_MESMO : REC_VINC_FALHA;
    } else {
      estado = REC_VINC_FALHA;
    }
    printf("[recomenda] vincular por codigo HTTP %d\n", st);
    fflush(stdout);
    free(r);
    if (!recTravarFio()) { return; }
    vincEstado = estado;
    snprintf(vincNome, sizeof vincNome, "%s", nome);
    recDestravarFio();
  }

  if (remover[0]) {
    char corpo[160], esc[120];
    int st = 0;
    jsonEsc(esc, sizeof esc, remover);
    snprintf(corpo, sizeof corpo, "{\"id\":\"%s\"}", esc);
    url("/v1/contatos/remover");
    free(recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st));
    printf("[recomenda] remover contato HTTP %d\n", st);
    fflush(stdout);
    mudou = 1;
  }

  if (querTrakt) {
    int achados = 0, estado;
    if (!trakt_ativo()) {
      // WITHOUT TRAKT THERE IS NOTHING TO SEARCH, and this is not a failure: someone who signed in with only a
      // Nuvio account has no followed list anywhere. The screen says so instead of spinning forever.
      estado = REC_TRAKT_SEM_CONTA;
    } else {
      achados = vincularTrakt(cab);
      estado = REC_TRAKT_PRONTO;
      mudou = 1;
    }
    if (!recTravarFio()) { return; }
    traktEstado = estado;
    traktAchados = achados;
    recDestravarFio();
  }

  if (mudou) lerContatos(cab);
}

// POST /v1/rec/visto. The badge has already disappeared locally when the tab opened; this is only so the
// person's OTHER devices agree. Failing here undoes nothing: the local mark is the one that rules the screen.
static void confirmarVistas(const char **cab) {
  char corpo[900];
  size_t k;
  int i, n;
  long long copia[REC_MAX];
  if (!recTravarFio()) { return; }
  n = nVistoFila;
  for (i = 0; i < n; i++) copia[i] = vistoFila[i];
  nVistoFila = 0;
  recDestravarFio();
  if (n < 1) return;
  k = (size_t)snprintf(corpo, sizeof corpo, "{\"ids\":[");
  for (i = 0; i < n && k + 24 < sizeof corpo; i++)
    k += (size_t)snprintf(corpo + k, sizeof corpo - k, "%s%lld",
                          i ? "," : "", copia[i]);
  snprintf(corpo + k, sizeof corpo - k, "]}");
  url("/v1/rec/visto");
  free(recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, NULL));
}

// POST /v1/rec/resposta (recresp.h): "Already watched", liked/disliked, and the short message. One per 200 ms
// cycle is enough: these are one person's gestures. A 2xx confirms the version sent; a 404 (a rec the server
// already deleted through retention) also confirms it, so the row does not retry forever. The rest stays
// pending and goes out in the next cycle.
static void enviarRespostas(const char **cab) {
  char corpo[256];
  long long rec;
  unsigned versao;
  int i, st;
  for (i = 0; i < 4; i++) {
    if (!recTravarFio()) return;
    int pendente = recresp_pendente(corpo, sizeof corpo, &rec, &versao);
    recDestravarFio();
    if (!pendente) return;
    st = 0;
    url("/v1/rec/resposta");
    free(recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st));
    printf("[recomenda] resposta rec %lld HTTP %d\n", rec, st);
    fflush(stdout);
    if (!recTravarFio()) return;
    if ((st >= 200 && st < 300) || st == 404) recresp_confirmar(rec, versao);
    recDestravarFio();
    if (!(st >= 200 && st < 300) && st != 404) break;
  }
}

// =============================================================================
// FRIENDS BEYOND TRAKT: network (on the thread, except recomenda_social_mesclar).
// =============================================================================

static unsigned mascaraGeneros(const char *p, const char *f) {
  const char *g = strstr(p, "\"generos\"");
  unsigned m = 0;
  if (!g || g >= f || !(g = strchr(g, '['))) return 0;
  for (g++; g < f && *g != ']'; g++) {
    if (*g == '"') {
      char id[24]; size_t k = 0; int i;
      for (g++; g < f && *g != '"' && k + 1 < sizeof id; g++) id[k++] = *g;
      id[k] = 0;
      for (i = 0; i < REC_GENEROS_N; i++) if (!strcmp(id, GENERO_ID[i])) m |= 1u << i;
      while (g < f && *g != '"') g++;
    }
  }
  return m;
}

static int lerPessoa(const char *p, const char *f, RecPessoa *x) {
  memset(x, 0, sizeof *x);
  js_texto(p, f, "pub",     x->pub,     sizeof x->pub);
  js_texto(p, f, "apelido", x->apelido, sizeof x->apelido);
  js_texto(p, f, "avatar",  x->avatar,  sizeof x->avatar);
  js_texto(p, f, "bio",     x->bio,     sizeof x->bio);
  js_texto(p, f, "relacao", x->relacao, sizeof x->relacao);
  js_texto(p, f, "vendo",   x->vendo,   sizeof x->vendo);
  js_texto(p, f, "nome",    x->nome,    sizeof x->nome);
  js_texto(p, f, "selo",    x->selo,    sizeof x->selo);
  semTab(x->vendo); semTab(x->nome);
  x->emComum = (int)js_num(p, f, "emComum", 0.0);
  x->generos = mascaraGeneros(p, f);
  {
    const char *m = strstr(p, "\"motivo\"");
    if (m && m < f) {
      char tp[16];
      js_texto(m, f, "tipo", tp, sizeof tp);
      x->motivo = !strcmp(tp, "titulos") ? REC_MOTIVO_TITULOS
                : !strcmp(tp, "generos") ? REC_MOTIVO_GENEROS
                : !strcmp(tp, "ativos")  ? REC_MOTIVO_ATIVOS : REC_MOTIVO_NENHUM;
      x->motivoGeneros = mascaraGeneros(m, f);
    }
  }
  semTab(x->apelido); semTab(x->bio); semTab(x->avatar);
  // Malformed handle or no name: there is nothing to show and no way to act.
  return x->pub[0] && (x->apelido[0] || x->nome[0]);
}

// POST /v1/perfil, /despublicar, /apagar and /atividade: what the device decided and the server does not know
// yet. The pending flag is ONLY cleared once the server confirms AND nobody changed their mind in the middle
// (perfilVersao).
static void enviarPerfil(const char **cab) {
  int op, ativ, apagar, st = 0;
  unsigned ver;
  RecPerfil p;
  char corpo[512], *r = NULL;
  if (!recTravarFio()) { free(r); return; }
  op = perfilPendente; ativ = ativPendente; apagar = apagarPendente;
  ver = perfilVersao; p = perfil;
  recDestravarFio();
  if (apagar) {
    url("/v1/perfil/apagar");
    r = recPostar(fioUrl, REC_TEMPO_REDE, cab, "", &st);
    free(r); r = NULL;
    printf("[recomenda] apagar dados sociais HTTP %d\n", st); fflush(stdout);
    if (st >= 200 && st < 300) {
      if (!recTravarFio()) { free(r); return; } if (perfilVersao == ver) apagarPendente = 0; recDestravarFio();
    }
    return;
  }
  if (op == 1) {
    char ap[64], bi[220], gens[400] = "";
    size_t k = 0;
    int i;
    jsonEsc(ap, sizeof ap, p.apelido);
    jsonEsc(bi, sizeof bi, p.bio);
    for (i = 0; i < REC_GENEROS_N; i++)
      if (p.generos & (1u << i))
        k += (size_t)snprintf(gens + k, sizeof gens - k, "%s\"%s\"", k ? "," : "", GENERO_ID[i]);
    snprintf(corpo, sizeof corpo,
             "{\"apelido\":\"%s\",\"bio\":\"%s\",\"generos\":[%s],\"avatar\":%d,\"recentes\":%d}",
             ap, bi, gens, p.foto ? 1 : 0, p.recentes ? 1 : 0);
    url("/v1/perfil");
    r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
    free(r); r = NULL;
    printf("[recomenda] publicar perfil HTTP %d\n", st); fflush(stdout);
    if (st >= 200 && st < 300) {
      if (!recTravarFio()) { free(r); return; } if (perfilVersao == ver) perfilPendente = 0; recDestravarFio();
    }
  } else if (op == 2) {
    url("/v1/perfil/despublicar");
    r = recPostar(fioUrl, REC_TEMPO_REDE, cab, "", &st);
    free(r); r = NULL;
    printf("[recomenda] despublicar perfil HTTP %d\n", st); fflush(stdout);
    if (st >= 200 && st < 300) {
      if (!recTravarFio()) { free(r); return; } if (perfilVersao == ver) perfilPendente = 0; recDestravarFio();
    }
  }
  if (ativ >= 0) {
    snprintf(corpo, sizeof corpo, "{\"nivel\":%d}", ativ);
    url("/v1/perfil/atividade");
    r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
    free(r); r = NULL;
    printf("[recomenda] atividade nivel=%d HTTP %d\n", ativ, st); fflush(stdout);
    if (st >= 200 && st < 300) {
      if (!recTravarFio()) { free(r); return; } if (ativPendente == ativ) ativPendente = -1; recDestravarFio();
    }
  }
}

// GET /v1/perfil once per startup. The server keeps it PER IDENTITY, and this TV may be the person's second
// device (or the same person after signing out and back in): whoever never changed it here ADOPTS what the
// server has; whoever already changed it sends their own.
static void conciliarPerfil(const char **cab) {
  char *r = NULL;
  int st = 0;
  url("/v1/perfil");
  r = recBaixar(fioUrl, REC_TEMPO_REDE, cab, &st);
  if (r && st >= 200 && st < 300) {
    int pub = (int)js_num(r, r + strlen(r), "publicado", 0.0) ? 1 : 0;
    RecPerfil s;
    memset(&s, 0, sizeof s);
    s.publicado = pub;
    js_texto(r, r + strlen(r), "apelido", s.apelido, sizeof s.apelido);
    js_texto(r, r + strlen(r), "bio", s.bio, sizeof s.bio);
    s.generos = mascaraGeneros(r, r + strlen(r));
    s.foto = (int)js_num(r, r + strlen(r), "avatar", 0.0) ? 1 : 0;
    s.recentes = (int)js_num(r, r + strlen(r), "recentes", 0.0) ? 1 : 0;
    s.ativ = (int)js_num(r, r + strlen(r), "ativ", 0.0);
    if (s.ativ < 0 || s.ativ > 2) s.ativ = 0;
    if (!recTravarFio()) { free(r); return; }
    if (!perfilTocado) {
      limpaCurto(s.apelido, sizeof s.apelido, s.apelido, REC_APELIDO_MAX);
      limpaCurto(s.bio, sizeof s.bio, s.bio, REC_BIO_MAX);
      if (s.publicado && strlen(s.apelido) < 2) s.publicado = 0;
      perfil = s;
      if (s.publicado) { aparecer = REC_APARECER_SIM; gravarAparecer(); }
      gravarPerfil();
    } else if (!perfilPendente && !apagarPendente) {
      // Already changed here and the server disagrees: the one here wins (newer by construction), and it is sent
      // again in the next cycle.
      if (perfil.publicado != s.publicado) perfilPendente = perfil.publicado ? 1 : 2;
      if (perfil.ativ != s.ativ && ativPendente < 0) ativPendente = perfil.ativ;
    }
    recDestravarFio();
    printf("[recomenda] perfil no servidor: publicado %d, atividade %d\n", pub, s.ativ);
    fflush(stdout);
  }
  free(r); r = NULL;
}

static void enviarAtividade(const char **cab) {
  int n = 0;
  for (;;) {
    char corpo[560], t[340], ti[24], an[24], *r = NULL;
    int st = 0, nota, agora;
    char imdb[24], tipo[8], titulo[160], ano[8];
    if (!recTravarFio()) { free(r); return; }
    if (nAtivFila < 1 || (perfil.ativ < 1 && !perfil.recentes)) {
      nAtivFila = 0; recDestravarFio(); return;
    }
    snprintf(imdb, sizeof imdb, "%s", ativFila[0].imdb);
    snprintf(tipo, sizeof tipo, "%s", ativFila[0].tipo);
    snprintf(titulo, sizeof titulo, "%s", ativFila[0].titulo);
    snprintf(ano, sizeof ano, "%s", ativFila[0].ano);
    nota = ativFila[0].nota; agora = ativFila[0].agora;
    memmove(ativFila, ativFila + 1, sizeof ativFila[0] * (size_t)(--nAtivFila));
    recDestravarFio();
    jsonEsc(t, sizeof t, titulo);
    jsonEsc(ti, sizeof ti, tipo);
    jsonEsc(an, sizeof an, ano);
    snprintf(corpo, sizeof corpo,
             "{\"imdb\":\"%s\",\"tipo\":\"%s\",\"titulo\":\"%s\",\"ano\":\"%s\","
             "\"nota\":%d,\"agora\":%d}",
             imdb, ti, t, an, nota, agora ? 1 : 0);
    url("/v1/atividade");
    r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
    free(r); r = NULL;
    printf("[recomenda] atividade %s HTTP %d\n", agora ? "agora" : "assistiu", st);
    fflush(stdout);
    if (++n >= ATIV_FILA) return;
  }
}

// The titles that THIS person completed, from LOCAL progress (prog_ler), only to ask "who has similar taste?".
// They go in the body of the request and the server does NOT store them. The request only goes out when the
// person opens the suggestions screen.
static int corpoGosto(char *corpo, size_t tam) {
  ProgRegistro *reg = (ProgRegistro *)malloc(sizeof *reg * 120);
  size_t k;
  int i, n = 0, achou;
  char vistos[40][24], idv[24];
  if (!reg) { snprintf(corpo, tam, "{\"imdbs\":[]}"); return 0; }
  achou = prog_ler(reg, 120);
  k = (size_t)snprintf(corpo, tam, "{\"imdbs\":[");
  for (i = 0; i < achou && n < 40 && k + 32 < tam; i++) {
    int j, dup = 0;
    if (reg[i].durSeg < 120.0 || reg[i].posSeg < reg[i].durSeg * 0.8) continue;
    if (strncmp(reg[i].contentId, "tt", 2)) continue;
    imdbServidor(idv, sizeof idv, reg[i].contentId);   // serie: "tt:S:E" -> "tt"
    for (j = 0; j < n; j++) if (!strcmp(vistos[j], idv)) dup = 1;
    if (dup) continue;
    snprintf(vistos[n], sizeof vistos[n], "%s", idv);
    k += (size_t)snprintf(corpo + k, tam - k, "%s\"%s\"", n ? "," : "", vistos[n]);
    n++;
  }
  // Saved items: only those that have not yet entered as completed (copied under the mutex).
  int nFim = n;
  if (!recTravarFio()) { free(reg); return 0; }
  for (i = 0; i < nGostoSalvos && n < 60 && k + 32 < tam; i++) {
    int j, dup = 0;
    for (j = 0; j < nFim; j++) if (!strcmp(vistos[j], gostoSalvos[i])) dup = 1;
    if (dup) continue;
    k += (size_t)snprintf(corpo + k, tam - k, "%s\"%s\"", n ? "," : "", gostoSalvos[i]);
    n++;
  }
  recDestravarFio();
  snprintf(corpo + k, tam - k, "]}");
  free(reg);
  return n;
}

static int socEstadoDeStatus(int st) {
  if (st >= 200 && st < 300) return REC_SOC_OK;
  if (st == 404) return REC_SOC_NAO_ACHOU;
  if (st == 409) return REC_SOC_SEM_APELIDO;
  if (st == 429) return REC_SOC_LIMITE;
  return REC_SOC_FALHA;
}

// Accepting/refusing is a choice already confirmed, not a screen reading. The queue keeps the proof of the
// person at the moment of the OK: clearing screen A must not cancel their choice or resend it as B. A single
// thread drains a bounded queue, with no tokens on disk and no lock during the network call.
typedef struct RecPedidoAcao {
  struct RecPedidoAcao *proxima;
  uint64_t sessao;
  unsigned geracao, versao;
  int aceitar;
  char pub[16], aut[3200], via[32], perfil[40];
} RecPedidoAcao;
#define REC_PEDIDO_FILA_MAX 40
static pthread_mutex_t pedidoAcaoMtx = PTHREAD_MUTEX_INITIALIZER;
static RecPedidoAcao *pedidoAcaoInicio, *pedidoAcaoFim;
static int pedidoAcaoN, pedidoAcaoFio;

static int pedidoAcaoLaco(void *arg) {
  (void)arg;
  for (;;) {
    pthread_mutex_lock(&pedidoAcaoMtx);
    RecPedidoAcao *a = pedidoAcaoInicio;
    if (!a) {
      pedidoAcaoFio = 0;
      pthread_mutex_unlock(&pedidoAcaoMtx);
      return 0;
    }
    pedidoAcaoInicio = a->proxima;
    if (!pedidoAcaoInicio) pedidoAcaoFim = NULL;
    pthread_mutex_unlock(&pedidoAcaoMtx);
    const char *cab[4] = { a->aut, a->via, a->perfil[0] ? a->perfil : NULL, NULL };
    char caminho[600], corpo[64];
    int st = 0;
    snprintf(caminho, sizeof caminho, "%s/v1/pedidos/%s", NV_REC_URL,
             a->aceitar ? "aceitar" : "recusar");
    snprintf(corpo, sizeof corpo, "{\"pub\":\"%s\"}", a->pub);
    // Deliberately does not use recPostar: this action belongs to the identity copied at the start, even if the
    // opening has already finished.
    free(rede_postar_st(caminho, REC_TEMPO_REDE, cab, corpo, &st));
    if (perfis_sessao_travar(a->sessao)) {
      SDL_LockMutex(mtx);
      if (a->geracao == geracao) {
        int estado = socEstadoDeStatus(st);
        if (estado == REC_SOC_OK) {
          pedidosVersao++;
          int k = 0;
          for (int i = 0; i < nPedidos; i++)
            if (strcmp(pedidosRec[i].pub, a->pub)) pedidosRec[k++] = pedidosRec[i];
          nPedidos = k;
          if (a->aceitar) {
            for (int i = 0; i < nAchados; i++)
              if (!strcmp(achados[i].pub, a->pub))
                snprintf(achados[i].relacao, sizeof achados[i].relacao, "amigo");
            if (temCartao && !strcmp(cartaoP.pub, a->pub))
              snprintf(cartaoP.relacao, sizeof cartaoP.relacao, "amigo");
            contatosMs = SDL_GetTicks() - 1;
            contatosForcar = 1;
            pedidoAgora = 1;
          }
        }
        if (a->versao == socVersao) socEstado = estado;
      }
      SDL_UnlockMutex(mtx);
      perfis_sessao_destravar();
    }
    memset(a, 0, sizeof *a); free(a);
    pthread_mutex_lock(&pedidoAcaoMtx);
    pedidoAcaoN--;
    pthread_mutex_unlock(&pedidoAcaoMtx);
  }
}

int recomenda_responder_pedido(const char *pub, int aceitar) {
  if (!pubValido(pub)) return 0;
  RecPedidoAcao *a = calloc(1, sizeof *a);
  if (!a) return 0;
  a->sessao = perfis_sessao_geracao();
  if (!perfis_sessao_travar(a->sessao)) { free(a); return 0; }
  int ok = 0;
  if (recomenda_ativo()) {
    const char *tcab[4];
    char chave[160], usuario[80], jwt[3000];
    if (trakt_ativo() && trakt_cabecalhos(tcab, a->aut, sizeof a->aut,
                                        chave, sizeof chave)) {
      snprintf(a->via, sizeof a->via, "X-Nuvio-Auth: trakt");
      ok = 1;
    } else if (sessao_identidade_local_copiar(usuario, sizeof usuario, jwt, sizeof jwt)) {
      snprintf(a->aut, sizeof a->aut, "Authorization: Bearer %s", jwt);
      snprintf(a->via, sizeof a->via, "X-Nuvio-Auth: nuvio");
      perfilCab(a->perfil, sizeof a->perfil, 1);
      ok = 1;
    }
    memset(chave, 0, sizeof chave); memset(jwt, 0, sizeof jwt);
    if (ok) {
      if (!mtx) mtx = SDL_CreateMutex();
      if (!mtx) ok = 0;
      else {
        SDL_LockMutex(mtx);
        pthread_mutex_lock(&pedidoAcaoMtx);
        ok = pedidoAcaoN < REC_PEDIDO_FILA_MAX;
        if (ok) {
          a->geracao = geracao; a->versao = socVersao + 1;
          a->aceitar = !!aceitar; snprintf(a->pub, sizeof a->pub, "%s", pub);
          if (pedidoAcaoFim) pedidoAcaoFim->proxima = a;
          else pedidoAcaoInicio = a;
          pedidoAcaoFim = a; pedidoAcaoN++;
          if (!pedidoAcaoFio) {
            SDL_Thread *novo = SDL_CreateThread(pedidoAcaoLaco, "nv-pedido", NULL);
            if (novo) { pedidoAcaoFio = 1; SDL_DetachThread(novo); }
            else {
              pedidoAcaoInicio = pedidoAcaoFim = NULL; pedidoAcaoN--; ok = 0;
            }
          }
          if (ok) { socVersao = a->versao; socEstado = REC_SOC_INDO; socOp = 0; }
        }
        pthread_mutex_unlock(&pedidoAcaoMtx);
        SDL_UnlockMutex(mtx);
      }
    }
  }
  perfis_sessao_destravar();
  if (!ok) { memset(a, 0, sizeof *a); free(a); }
  return ok;
}

// GET /v1/pedidos: os pedidos de amizade que CHEGARAM. Devolve o HTTP.
static int lerPedidos(const char **cab) {
  char *r = NULL;
  int st = 0;
  unsigned ger, versao;
  if (!recTravarFio()) { free(r); return 0; }
  ger = geracao; versao = pedidosVersao; recDestravarFio();
  url("/v1/pedidos");
  r = recBaixar(fioUrl, REC_TEMPO_REDE, cab, &st);
  if (r && st >= 200 && st < 300) {
    const char *p = js_array(r, NULL, "recebidos");
    RecPessoa novos[REC_PEDIDOS_MAX];
    int n = 0;
    while (p && *p == '{' && n < REC_PEDIDOS_MAX) {
      const char *f = js_fim(p);
      if (lerPessoa(p, f, &novos[n])) n++;
      p = js_prox(f);
    }
    if (!recTravarFio()) { free(r); return 0; }
    if (ger == geracao && versao == pedidosVersao) {
      memcpy(pedidosRec, novos, sizeof(RecPessoa) * (size_t)n); nPedidos = n;
    }
    recDestravarFio();
  }
  free(r); r = NULL;
  return st;
}

// POST /v1/identidades/vincular | desvincular (F08). Joining needs BOTH proofs in the same request: the
// request goes out authenticated by the usual identity (Trakt, when linked), and the body carries the token
// of the OTHER account, which the server checks at once against the issuer and does not store. After any
// good answer /v1/eu is redone: it is what states the canonical id and what ended up linked.
static void tratarIdentidade(const char **cab) {
  static char corpo[3600], tok[3300];
  int op, prov, st = 0, res = REC_IDENT_OP_FALHA;
  char arg[40], *r = NULL;
  unsigned g;
  if (!recTravarFio()) { free(r); return; }
  op = identPedido; identPedido = 0; prov = identProv; g = geracao;
  snprintf(arg, sizeof arg, "%s", identArg);
  recDestravarFio();
  if (!op) return;
  corpo[0] = 0;
  if (prov == REC_IDENT_SIMKL || prov == REC_IDENT_LETTERBOXD) {
    // SIMKL: the proof is the token the app already stores (Settings); the server checks it at api.simkl.com and
    // does not store it. It NEVER goes to the log.
    // LETTERBOXD: only the username, declared.
    const char *nome = prov == REC_IDENT_SIMKL ? "simkl" : "letterboxd";
    if (op == 2) {
      snprintf(corpo, sizeof corpo, "{\"provedor\":\"%s\"}", nome);
      url("/v1/identidades/desvincular");
    } else if (prov == REC_IDENT_SIMKL) {
      if (simklauth_token()[0]) {
        jsonEsc(tok, sizeof tok, simklauth_token());
        snprintf(corpo, sizeof corpo, "{\"provedor\":\"simkl\",\"token\":\"%s\"}", tok);
      }
      url("/v1/identidades/vincular");
    } else {
      jsonEsc(tok, sizeof tok, arg);
      snprintf(corpo, sizeof corpo, "{\"provedor\":\"letterboxd\",\"usuario\":\"%s\"}", tok);
      url("/v1/identidades/vincular");
    }
    if (corpo[0]) {
      r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
      free(r); r = NULL;
      res = (st >= 200 && st < 300) ? REC_IDENT_OP_OK
          : st == 409 ? REC_IDENT_OP_CONFLITO
          : st == 501 ? REC_IDENT_OP_SEM_SERVICO
          : (st == 401 || st == 403) ? REC_IDENT_OP_RECUSADO : REC_IDENT_OP_FALHA;
    }
    memset(tok, 0, sizeof tok); memset(corpo, 0, sizeof corpo);
    printf("[recomenda] identidade %s %s HTTP %d\n", nome, op == 1 ? "ligar" : "desligar", st);
    fflush(stdout);
    if (!recTravarFio()) { free(r); return; }
    if (g == geracao) {
      identOpP[prov] = res;
      if (res == REC_IDENT_OP_SEM_SERVICO) identSimklOff = 1;
      if (res == REC_IDENT_OP_OK) {
        // Reflete na hora; o /v1/eu refeito logo abaixo confirma.
        if (prov == REC_IDENT_SIMKL) identSimklLig = op == 1;
        else snprintf(identLbUsuario, sizeof identLbUsuario, "%s", op == 1 ? arg : "");
        registrado = 0;
        pedidoAgora = 1;
      }
    }
    recDestravarFio();
    return;
  }
  if (op == 1) {
    if (!strcmp(fioVia, "X-Nuvio-Auth: trakt")) {
      // Via Trakt: the proof is the Nuvio account, with the ACTIVE PROFILE (the server checks in Supabase that the
      // index belongs to this account).
      const ContaPerfil *pf = perfis_item_ativo();
      int indice = (pf && !pf->primario && pf->indice >= 1) ? pf->indice : 0;
      char st0[3000];
      if (sessao_token_copiar(st0, sizeof st0)) {
        jsonEsc(tok, sizeof tok, st0);
        if (indice) snprintf(corpo, sizeof corpo, "{\"provedor\":\"nuvio\",\"token\":\"%s\",\"perfil\":%d}", tok, indice);
        else snprintf(corpo, sizeof corpo, "{\"provedor\":\"nuvio\",\"token\":\"%s\"}", tok);
      }
      memset(st0, 0, sizeof st0);
    } else {
      // Via the Nuvio account: the proof is the Trakt token.
      const char *tcab[4];
      char aut[3200], chave[160];
      if (trakt_ativo() && trakt_cabecalhos(tcab, aut, sizeof aut, chave, sizeof chave) &&
          !strncmp(aut, "Authorization: Bearer ", 22)) {
        jsonEsc(tok, sizeof tok, aut + 22);
        snprintf(corpo, sizeof corpo, "{\"provedor\":\"trakt\",\"token\":\"%s\"}", tok);
      }
    }
    if (corpo[0]) {
      url("/v1/identidades/vincular");
      r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
      free(r); r = NULL;
      res = (st >= 200 && st < 300) ? REC_IDENT_OP_OK : st == 409 ? REC_IDENT_OP_CONFLITO : REC_IDENT_OP_FALHA;
    }
  } else {
    url("/v1/identidades/desvincular");
    r = recPostar(fioUrl, REC_TEMPO_REDE, cab, "{\"provedor\":\"trakt\"}", &st);
    free(r); r = NULL;
    res = (st >= 200 && st < 300) ? REC_IDENT_OP_OK : REC_IDENT_OP_FALHA;
  }
  memset(tok, 0, sizeof tok); memset(corpo, 0, sizeof corpo);
  printf("[recomenda] identidade %s HTTP %d\n", op == 1 ? "unir" : "separar", st);
  fflush(stdout);
  if (!recTravarFio()) { free(r); return; }
  if (g == geracao) {
    identOp = res;
    if (res == REC_IDENT_OP_OK) {
      if (op == 2) identTrakt[0] = 0;
      registrado = 0;            // o proximo ciclo refaz /v1/eu: id canonico e ligacoes
      contatosMs = SDL_GetTicks(); // and re-reads the merged contacts/feed
      pedidoAgora = 1;
    }
  }
  recDestravarFio();
}

static void tratarSocial(const char **cab) {
  int op, st = 0, estado;
  char arg[400], corpo[1200], esc[420], *r = NULL;
  unsigned ger, versao;
  if (!recTravarFio()) { free(r); return; }
  op = socOp; snprintf(arg, sizeof arg, "%s", socArg); socOp = 0; ger = geracao; versao = socVersao;
  recDestravarFio();
  if (!op) return;
  jsonEsc(esc, sizeof esc, arg);
  switch (op) {
    case SOC_BUSCAR:
      snprintf(corpo, sizeof corpo, "{\"q\":\"%s\"}", esc);
      url("/v1/perfis/buscar"); r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st); break;
    case SOC_GOSTO:
      corpoGosto(corpo, sizeof corpo);
      url("/v1/perfis/sugeridos"); r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st); break;
    case SOC_COMUNIDADE:
      snprintf(corpo, sizeof corpo, "{\"pagina\":%d}", atoi(arg));
      url("/v1/perfis/comunidade"); r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st); break;
    case SOC_VER:
      snprintf(corpo, sizeof corpo, "{\"pub\":\"%s\"}", esc);
      url("/v1/perfis/ver"); r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st); break;
    case SOC_PEDIR: case SOC_ACEITAR: case SOC_RECUSAR: case SOC_CANCELAR: case SOC_DESBLOQ:
      snprintf(corpo, sizeof corpo, "{\"pub\":\"%s\"}", esc);
      url(op == SOC_PEDIR ? "/v1/pedidos/enviar" : op == SOC_ACEITAR ? "/v1/pedidos/aceitar"
          : op == SOC_RECUSAR ? "/v1/pedidos/recusar" : op == SOC_CANCELAR ? "/v1/pedidos/cancelar"
          : "/v1/desbloquear");
      r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st); break;
    case SOC_BLOQUEAR: {
      char e2[420];
      jsonEsc(e2, sizeof e2, arg + 2);
      snprintf(corpo, sizeof corpo, "{\"%s\":\"%s\"}", arg[0] == 'p' ? "pub" : "id", e2);
      url("/v1/bloquear"); r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st); break; }
    case SOC_PEDIDOS:
      st = lerPedidos(cab); break;
    case SOC_BLOQUEADOS:
      url("/v1/bloqueados"); r = recBaixar(fioUrl, REC_TEMPO_REDE, cab, &st); break;
    default: break;
  }
  estado = socEstadoDeStatus(st);
  printf("[recomenda] social op=%d HTTP %d\n", op, st); fflush(stdout);
  if (!recTravarFio()) { free(r); return; }
  if (ger != geracao || versao != socVersao) { recDestravarFio(); free(r); r = NULL; return; }
  if (estado == REC_SOC_OK && r) {
    const char *fim = r + strlen(r);
    if (op == SOC_BUSCAR || op == SOC_GOSTO) {
      const char *p = js_array(r, NULL, op == SOC_BUSCAR ? "resultados" : "sugeridos");
      int n = 0;
      while (p && *p == '{' && n < REC_BUSCA_MAX) {
        const char *f = js_fim(p);
        if (lerPessoa(p, f, &achados[n])) n++;
        p = js_prox(f);
      }
      nAchados = n;
      achadosOrigem = op == SOC_BUSCAR ? 1 : 2;
    } else if (op == SOC_COMUNIDADE) {
      // Page 0 starts over; the others APPEND, without repeating whoever is already there (the order is by activity
      // and may have changed between one page and the next).
      const char *p = js_array(r, NULL, "pessoas");
      int pag = atoi(arg), n = (pag == 0 || achadosOrigem != 3) ? 0 : nAchados;
      while (p && *p == '{' && n < REC_COMUNIDADE_MAX) {
        const char *f = js_fim(p);
        if (lerPessoa(p, f, &achados[n])) {
          int j, dup = 0;
          for (j = 0; j < n; j++) if (!strcmp(achados[j].pub, achados[n].pub)) dup = 1;
          if (!dup) n++;
        }
        p = js_prox(f);
      }
      nAchados = n;
      achadosOrigem = 3;
      comPagina = pag;
      comFechada = (int)js_num(r, fim, "fechado", 0.0) ? 1 : 0;
      comMais = (int)js_num(r, fim, "mais", 0.0) && n < REC_COMUNIDADE_MAX ? 1 : 0;
    } else if (op == SOC_VER) {
      if (lerPessoa(r, fim, &cartaoP)) {
        const char *p = js_array(r, NULL, "recentes");
        temCartao = 1; nCartaoRec = 0;
        while (p && *p == '{' && nCartaoRec < 6) {
          const char *f = js_fim(p);
          js_texto(p, f, "titulo", cartaoRec[nCartaoRec], sizeof cartaoRec[0]);
          semTab(cartaoRec[nCartaoRec]);
          if (cartaoRec[nCartaoRec][0]) nCartaoRec++;
          p = js_prox(f);
        }
      } else estado = REC_SOC_FALHA;
    } else if (op == SOC_BLOQUEADOS) {
      const char *p = js_array(r, NULL, "bloqueados");
      int n = 0;
      while (p && *p == '{' && n < REC_BLOQ_MAX) {
        const char *f = js_fim(p);
        js_texto(p, f, "pub", bloq[n].pub, sizeof bloq[n].pub);
        js_texto(p, f, "nome", bloq[n].nome, sizeof bloq[n].nome);
        semTab(bloq[n].nome);
        if (bloq[n].pub[0]) n++;
        p = js_prox(f);
      }
      nBloq = n;
    } else if (op == SOC_RECUSAR) {
      int i, k = 0;   // the handled request leaves the box right away
      for (i = 0; i < nPedidos; i++)
        if (strcmp(pedidosRec[i].pub, arg)) pedidosRec[k++] = pedidosRec[i];
      nPedidos = k;
    } else if (op == SOC_PEDIR || op == SOC_CANCELAR || op == SOC_ACEITAR) {
      // THE LIST THE CARD CAME FROM ALSO LEARNS: going back from the card to the community and seeing "Request"
      // again next to someone who already received the request would read as if the OK had done nothing.
      char est[12] = "";
      int i;
      if (op == SOC_PEDIR) js_texto(r, fim, "estado", est, sizeof est);
      else if (op == SOC_ACEITAR) snprintf(est, sizeof est, "%s", "amigo");
      for (i = 0; i < nAchados; i++)
        if (!strcmp(achados[i].pub, arg)) snprintf(achados[i].relacao, sizeof achados[i].relacao, "%s", est);
      // ACCEPTING ALSO REMOVES FROM THE BOX. This branch and the one above were an if/else, and accepting fell only
      // into the upper one: the person left the requests, but the list they were accepted from (search, community)
      // kept offering "Accept".
      if (op == SOC_ACEITAR) {
        int k = 0;
        for (i = 0; i < nPedidos; i++)
          if (strcmp(pedidosRec[i].pub, arg)) pedidosRec[k++] = pedidosRec[i];
        nPedidos = k;
      }
      if (temCartao && !strcmp(cartaoP.pub, arg) && est[0])
        snprintf(cartaoP.relacao, sizeof cartaoP.relacao, "%s", est);
    } else if (op == SOC_BLOQUEAR) {
      // The friendship (if there was one) went to the server: the contacts list is re-read.
      contatosMs = SDL_GetTicks() - 1;
    }
  }
  socEstado = estado;
  recDestravarFio();
  free(r); r = NULL;
  // Aceitar/bloquear muda quem e contato.
  if (estado == REC_SOC_OK && (op == SOC_ACEITAR || op == SOC_BLOQUEAR || op == SOC_PEDIR))
    lerContatos(cab);
}

// ---------------------------------------------------------------------------
// THE "FRIENDS" ROW: activity of Nuvio friends.
// ---------------------------------------------------------------------------

// Identity in the CALLER's buffers. identidade() uses the static buffers of the network thread; this one is
// called by discovery, on another thread, and must not step on them.
static int identidadeEm(const char **cab, char *aut, size_t na, char *via, size_t nv) {
  if (perfis_precisa_escolher()) return 0;
  const char *tcab[4];
  char chave[160];
  if (trakt_ativo() && trakt_cabecalhos(tcab, aut, na, chave, sizeof chave)) {
    snprintf(via, nv, "X-Nuvio-Auth: trakt");
  } else if (bearerSessaoLocal(aut, na)) {
    snprintf(via, nv, "X-Nuvio-Auth: nuvio");
  } else return 0;
  cab[0] = aut; cab[1] = via; cab[2] = NULL; cab[3] = NULL;
  { RecFioContexto *ctx = recFioContexto();
    if (!ctx) return 0;
    char *pf = ctx->perfilCab;
    if (perfilCab(pf, sizeof ctx->perfilCab, !strcmp(via, "X-Nuvio-Auth: nuvio"))) cab[2] = pf; }
  return 1;
}

// THE FEED PARSE, separated from the network so the test can exercise it with the JSON the Worker really
// emits. `r` is the body of GET /v1/amigos/atividade.
static int lerFeedCorpo(const char *r, CatItem *saida, int max) {
  const char *p;
  int n = 0;
  SDL_LockMutex(mtx);
  nFeed = 0;
  SDL_UnlockMutex(mtx);
  p = js_array(r, NULL, "itens");
  while (p && *p == '{' && n < max) {
    const char *f = js_fim(p);
    CatItem *d = &saida[n];
    char nome[96] = "", tipo[8] = "", id[96] = "";
    int agora;
    long long criado;
    memset(d, 0, sizeof *d);
    js_texto(p, f, "imdb",   d->imdb,   sizeof d->imdb);
    js_texto(p, f, "titulo", d->titulo, sizeof d->titulo);
    js_texto(p, f, "tipo",   tipo,      sizeof tipo);
    js_texto(p, f, "de",     id,        sizeof id);
    js_texto(p, f, "deNome", nome,      sizeof nome);
    js_texto(p, f, "deAvatar", d->socialAvatar, sizeof d->socialAvatar);
    d->nota = (int)js_num(p, f, "nota", 0.0);
    if (d->nota < 0 || d->nota > 100) d->nota = 0;
    agora = (int)js_num(p, f, "agora", 0.0);
    criado = (long long)js_num(p, f, "criado", 0.0);
    semTab(d->titulo); semTab(nome);
    if (!d->imdb[0] || strncmp(d->imdb, "tt", 2) || !id[0]) { p = js_prox(f); continue; }
    snprintf(d->tipo, sizeof d->tipo, "%s", !strcmp(tipo, "series") ? "series" : "movie");
    // The name is the NICKNAME the friend chose (the server sends the nickname, with the account name only as a
    // fallback). With no name at all, "Amigo".
    rec_nome_exibicao(d->socialNome, sizeof d->socialNome, nome, id);
    snprintf(d->pais, sizeof d->pais, "%s", d->socialNome);
    // The friend's id goes into socialSlug with the service prefix ("nuvio:..."), which is what separates the
    // Nuvio friend from the Trakt slug (slugValido does not accept ':'). social.c uses this to open their activity
    // WITHOUT Trakt.
    snprintf(d->socialSlug, sizeof d->socialSlug, "%s", id);
    snprintf(d->socialAcao, sizeof d->socialAcao, "%s",
             agora ? "assistindo agora" : "assistiu");
    snprintf(d->provNome, sizeof d->provNome, "%s", d->socialAcao);
    snprintf(d->direcao, sizeof d->direcao, "%s",
             !strcmp(d->tipo, "series") ? "Série" : "Filme");
    d->retomadoMs = criado * 1000LL;
    SDL_LockMutex(mtx);
    if (nFeed < FEED_MAX) {
      snprintf(feed[nFeed].de, sizeof feed[0].de, "%s", id);
      snprintf(feed[nFeed].imdb, sizeof feed[0].imdb, "%s", d->imdb);
      snprintf(feed[nFeed].titulo, sizeof feed[0].titulo, "%s", d->titulo);
      snprintf(feed[nFeed].tipo, sizeof feed[0].tipo, "%s", d->tipo);
      feed[nFeed].agora = agora; feed[nFeed].criado = criado;
      nFeed++;
    }
    SDL_UnlockMutex(mtx);
    n++;
    p = js_prox(f);
  }
  return n;
}

static int lerFeedAmigos(CatItem *saida, int max) {
  const char *cab[4];
  char aut[3200], via[32], url_[300], *r;
  int st = 0, n;
  if (!perfis_sessao_atual(recSessaoFio())) return 0;
  recAtualizarToken();
  if (!perfis_sessao_travar(recSessaoFio())) return 0;
  int ident = identidadeEm(cab, aut, sizeof aut, via, sizeof via);
  perfis_sessao_destravar();
  if (!ident) return 0;
  snprintf(url_, sizeof url_, "%s%s", NV_REC_URL, "/v1/amigos/atividade");
  r = recBaixar(url_, REC_TEMPO_REDE, cab, &st);
  if (!r || st < 200 || st >= 300) { free(r); return 0; }
  if (!perfis_sessao_travar(recSessaoFio())) { free(r); return 0; }
  n = lerFeedCorpo(r, saida, max);
  perfis_sessao_destravar();
  free(r);
  return n;
}

// THE MERGE RULE, separated from the network for the test. Order: whoever is watching NOW comes first; then
// the two sources alternate (Trakt, Nuvio, Trakt...). Each title (imdb) goes in ONCE, the first one that
// appears, which is the most recent from each source. Nothing passes `max`.
static int jaTem(const CatItem *v, int n, const char *imdb) {
  int k;
  for (k = 0; k < n; k++) if (!strcmp(v[k].imdb, imdb)) return 1;
  return 0;
}

int rec_social_unir(CatItem *itens, int nTrakt, const CatItem *nuvio, int nNuvio, int max) {
  CatItem *tmp;
  int i = 0, j = 0, n = 0;
  if (nNuvio <= 0) return nTrakt;
  if (max < 1) return 0;
  tmp = (CatItem *)malloc(sizeof *tmp * (size_t)max);
  if (!tmp) return nTrakt;
  for (j = 0; j < nNuvio && n < max; j++)
    if (!strcmp(nuvio[j].socialAcao, "assistindo agora") && !jaTem(tmp, n, nuvio[j].imdb))
      tmp[n++] = nuvio[j];
  i = 0; j = 0;
  while (n < max && (i < nTrakt || j < nNuvio)) {
    if (i < nTrakt) { if (!jaTem(tmp, n, itens[i].imdb)) tmp[n++] = itens[i]; i++; }
    if (n < max && j < nNuvio) { if (!jaTem(tmp, n, nuvio[j].imdb)) tmp[n++] = nuvio[j]; j++; }
  }
  memcpy(itens, tmp, sizeof *tmp * (size_t)n);
  free(tmp);
  return n;
}

int recomenda_social_mesclar_sessao(CatItem *itens, int nTrakt, int max, uint64_t sessao) {
  CatItem *nu;
  int n;
  uint64_t anterior = recSessaoFio();
  if (!perfis_sessao_atual(sessao)) return 0;
  if (!recomenda_ativo() || max < 1) return nTrakt;
  if (!mtx) mtx = SDL_CreateMutex();
  nu = (CatItem *)calloc((size_t)max, sizeof *nu);
  if (!nu) return nTrakt;
  if (!recSessaoDefinir(sessao)) { free(nu); return 0; }
  n = lerFeedAmigos(nu, max);
  if (n > 0 && perfis_sessao_atual(sessao)) n = trakt_enfeitar_lote_sessao(nu, n, sessao);
  if (perfis_sessao_travar(sessao)) {
    n = rec_social_unir(itens, nTrakt, nu, n, max);
    perfis_sessao_destravar();
  } else n = 0;
  printf("[recomenda] entre amigos: %d do Trakt + Nuvio = %d\n", nTrakt, n);
  fflush(stdout);
  free(nu);
  recSessaoDefinir(anterior);
  return n;
}

int recomenda_social_mesclar(CatItem *itens, int nTrakt, int max) {
  return recomenda_social_mesclar_sessao(itens, nTrakt, max, perfis_sessao_geracao());
}

int recomenda_amigo_atividades(const char *id, RecAtivAmigo *saida, int max) {
  int i, n = 0;
  if (!recomenda_ativo() || !mtx || !id || !id[0] || !saida) return 0;
  SDL_LockMutex(mtx);
  for (i = 0; i < nFeed && n < max; i++)
    if (!strcmp(feed[i].de, id)) {
      snprintf(saida[n].imdb, sizeof saida[n].imdb, "%s", feed[i].imdb);
      snprintf(saida[n].titulo, sizeof saida[n].titulo, "%s", feed[i].titulo);
      snprintf(saida[n].tipo, sizeof saida[n].tipo, "%s", feed[i].tipo);
      saida[n].agora = feed[i].agora;
      saida[n].criado = feed[i].criado;
      n++;
    }
  SDL_UnlockMutex(mtx);
  return n;
}

// =============================================================================
// SOCIAL REDESIGN (02/10/2026): display name, activity level (reach), player events, feed from our server +
// merge with Trakt and the friend's profile. Contract: docs/social-contrato.md. API: recomenda.h.
// =============================================================================

// THE ANSWER ABOUT REACH lives in its own file, for the same reason as REC_ARQ_APARECER: it is a choice of the
// person, not server data.
#define REC_ARQ_ALCANCE recArquivo("recomendacoes-alcance.txt")
// "etag\n" + o corpo cru de GET /v1/feed. O mesmo parse serve disco e rede.
#define REC_ARQ_FEED    recArquivo("recomendacoes-feed.json")
// "id\n" + o corpo cru do ultimo GET /v1/amigo.
#define REC_ARQ_AMIGO   recArquivo("recomendacoes-amigo.json")
#define ATIVN_FILA 16

static char meuNome[64], minhaExib[40];
static int  alcance = REC_ALCANCE_NAO_PERGUNTADO;
static int  alcancePendente = -2;            // -2 = nothing to tell the server
static char nomePendente[40];
static int  temNomePendente;
static RecAtiv ativN[ATIVN_FILA];
static int  nAtivN;
static RecEvento feedN[REC_FEED_MAX];
static int  nFeedN;
static char etagFeed[96];
static int  pedirFeed;
static RecAmigo amigo;
static int  temAmigo, amigoEstado, amigoBuscar;
static char amigoPedido[96];

void rec_nome_exibicao(char *dst, size_t tam, const char *nome, const char *id) {
  unsigned h = 2166136261u;
  const char *c;
  if (!dst || !tam) return;
  if (nome && nome[0]) { snprintf(dst, tam, "%s", nome); return; }
  if (id && !strncmp(id, "trakt:", 6) && id[6]) { snprintf(dst, tam, "%s", id + 6); return; }
  // "Amigo #n" with n from 100 to 999 derived from the id: stable between startups and short. The new server
  // already sends "Amigo #<rowid>" in the name; this only covers the answer of an old server or an old cache.
  for (c = id ? id : ""; *c; c++) { h ^= (unsigned char)*c; h *= 16777619u; }
  snprintf(dst, tam, i18n("Amigo #%d"), (int)(h % 900u) + 100);
}

static int acaoDeEv(const char *ev) {
  if (!strcmp(ev, "inicio"))   return REC_ACAO_INICIO;
  if (!strcmp(ev, "fim"))      return REC_ACAO_FIM;
  if (!strcmp(ev, "abandono")) return REC_ACAO_ABANDONO;
  if (!strcmp(ev, "reacao"))   return REC_ACAO_REACAO;
  if (!strcmp(ev, "salvo"))    return REC_ACAO_SALVO;
  return 0;
}

// Reads the fields of ONE event from the server in [p,f). 0 if the row is not usable.
static int lerEvento(const char *p, const char *f, RecEvento *e) {
  char ev[16] = "", nome[96] = "";
  memset(e, 0, sizeof *e);
  e->fonte = REC_FONTE_NUVIO;
  e->id = (long long)js_num(p, f, "id", 0.0);
  js_texto(p, f, "ev", ev, sizeof ev);
  js_texto(p, f, "de", e->pessoa, sizeof e->pessoa);
  js_texto(p, f, "deNome", nome, sizeof nome);
  js_texto(p, f, "deAvatar", e->pessoaAvatar, sizeof e->pessoaAvatar);
  js_texto(p, f, "via", e->via, sizeof e->via);
  js_texto(p, f, "imdb", e->imdb, sizeof e->imdb);
  js_texto(p, f, "midia", e->midia, sizeof e->midia);
  js_texto(p, f, "titulo", e->titulo, sizeof e->titulo);
  js_texto(p, f, "poster", e->poster, sizeof e->poster);
  e->grau = (int)js_num(p, f, "grau", 1.0);
  e->temporada = (int)js_num(p, f, "temporada", 0.0);
  e->episodio = (int)js_num(p, f, "episodio", 0.0);
  e->pct = (int)js_num(p, f, "pct", 0.0);
  e->reacao = (int)js_num(p, f, "reacao", 0.0);
  e->quando = (long long)js_num(p, f, "criado", 0.0);
  // The grouped server (06/10/2026): episodes counted and the reaction together with "finished". An old server
  // does not send it: 0 means "none".
  e->eps = (int)js_num(p, f, "eps", 0.0);
  if (e->eps < 0 || e->eps > 9999) e->eps = 0;
  e->reacFim = (int)js_num(p, f, "reac", -2.0);
  e->temReacFim = e->reacFim >= -1 && e->reacFim <= 1;
  if (!e->temReacFim) e->reacFim = 0;
  semTab(nome); semTab(e->titulo); semTab(e->via);
  e->acao = acaoDeEv(ev);
  if (!e->acao || strncmp(e->imdb, "tt", 2) || !e->pessoa[0]) return 0;
  if (strcmp(e->midia, "series")) snprintf(e->midia, sizeof e->midia, "movie");
  if (e->reacao < -1 || e->reacao > 1) e->reacao = 0;
  if (e->grau != 2) e->grau = 1;
  rec_nome_exibicao(e->pessoaNome, sizeof e->pessoaNome, nome, e->pessoa);
  return 1;
}

static int feedParse(const char *r, RecEvento *saida, int max) {
  const char *p = r ? js_array(r, NULL, "itens") : NULL;
  int n = 0;
  while (p && *p == '{' && n < max) {
    const char *f = js_fim(p);
    if (lerEvento(p, f, &saida[n])) n++;
    p = js_prox(f);
  }
  return n;
}

// Name object `chave` (the first one), or NULL (absent or null).
static const char *objeto(const char *r, const char *chave, const char **fim) {
  char k[40];
  const char *p;
  snprintf(k, sizeof k, "\"%s\":", chave);
  p = strstr(r, k);
  if (!p) return NULL;
  p += strlen(k);
  while (*p == ' ') p++;
  if (*p != '{') return NULL;
  *fim = js_fim(p);
  return *fim ? p : NULL;
}

// The same, searching only within [ini, fim).
static const char *objetoEm(const char *ini, const char *fim, const char *chave, const char **f) {
  char k[40];
  const char *p = ini;
  size_t lk;
  snprintf(k, sizeof k, "\"%s\":", chave);
  lk = strlen(k);
  while ((p = strstr(p, k)) && p < fim) {
    const char *v = p + lk;
    while (*v == ' ') v++;
    if (*v == '{') { *f = js_fim(v); return (*f && *f <= fim) ? v : NULL; }
    p = v;
  }
  return NULL;
}

static int estadoRecDe(const char *s) {
  if (!strcmp(s, "reacao"))   return REC_REC_REAGIU;
  if (!strcmp(s, "terminou")) return REC_REC_TERMINOU;
  if (!strcmp(s, "comecou"))  return REC_REC_COMECOU;
  if (!strcmp(s, "aberta"))   return REC_REC_ABERTA;
  return REC_REC_ENTREGUE;
}

// The parse of GET /v1/amigo. Separated from the network for the test.
static int amigoParse(const char *r, RecAmigo *a) {
  const char *o, *of, *p;
  char nome[96] = "";
  memset(a, 0, sizeof *a);
  if (!r || !js_texto_raiz(r, "id", a->id, sizeof a->id) || !a->id[0]) return 0;
  js_texto_raiz(r, "nome", nome, sizeof nome);
  js_texto_raiz(r, "avatar", a->avatar, sizeof a->avatar);
  js_texto_raiz(r, "via", a->via, sizeof a->via);
  js_texto_raiz(r, "origem", a->origem, sizeof a->origem);
  semTab(nome); semTab(a->via);
  rec_nome_exibicao(a->nome, sizeof a->nome, nome, a->id);
  a->grau = (int)js_num(r, NULL, "grau", 1.0) == 2 ? 2 : 1;
  a->desde = (long long)js_num(r, NULL, "desde", 0.0);
  a->compartilha = (int)js_num(r, NULL, "compartilha", 0.0) ? 1 : 0;
  if ((o = objeto(r, "mes", &of))) {
    a->temMes = 1;
    js_texto(o, of, "mes", a->mes, sizeof a->mes);
    a->seg = (long long)js_num(o, of, "seg", 0.0);
    a->filmes = (int)js_num(o, of, "filmes", 0.0);
    a->series = (int)js_num(o, of, "series", 0.0);
  }
  if ((o = objeto(r, "agora", &of))) {
    RecEvento *e = &a->agora;
    a->temAgora = 1;
    e->fonte = REC_FONTE_NUVIO; e->acao = REC_ACAO_INICIO; e->grau = a->grau;
    snprintf(e->pessoa, sizeof e->pessoa, "%s", a->id);
    snprintf(e->pessoaNome, sizeof e->pessoaNome, "%s", a->nome);
    js_texto(o, of, "imdb", e->imdb, sizeof e->imdb);
    js_texto(o, of, "midia", e->midia, sizeof e->midia);
    js_texto(o, of, "titulo", e->titulo, sizeof e->titulo);
    js_texto(o, of, "poster", e->poster, sizeof e->poster);
    e->temporada = (int)js_num(o, of, "temporada", 0.0);
    e->episodio = (int)js_num(o, of, "episodio", 0.0);
    e->pct = (int)js_num(o, of, "pct", 0.0);
    e->quando = (long long)js_num(o, of, "atualizado", 0.0);
    semTab(e->titulo);
  }
  p = js_array(r, NULL, "gostou");
  while (p && *p == '{' && a->nGostou < REC_AMIGO_GOSTOU) {
    const char *f = js_fim(p);
    RecEvento *e = &a->gostou[a->nGostou];
    e->fonte = REC_FONTE_NUVIO; e->acao = REC_ACAO_REACAO; e->reacao = 1; e->grau = a->grau;
    snprintf(e->pessoa, sizeof e->pessoa, "%s", a->id);
    snprintf(e->pessoaNome, sizeof e->pessoaNome, "%s", a->nome);
    js_texto(p, f, "imdb", e->imdb, sizeof e->imdb);
    js_texto(p, f, "midia", e->midia, sizeof e->midia);
    js_texto(p, f, "titulo", e->titulo, sizeof e->titulo);
    js_texto(p, f, "poster", e->poster, sizeof e->poster);
    e->temporada = (int)js_num(p, f, "temporada", 0.0);
    e->episodio = (int)js_num(p, f, "episodio", 0.0);
    e->quando = (long long)js_num(p, f, "criado", 0.0);
    semTab(e->titulo);
    if (!strncmp(e->imdb, "tt", 2)) a->nGostou++;
    p = js_prox(f);
  }
  p = js_array(r, NULL, "recs");
  while (p && *p == '{' && a->nRecs < REC_AMIGO_RECS) {
    const char *f = js_fim(p);
    char est[16] = "";
    a->recs[a->nRecs].id = (long long)js_num(p, f, "id", 0.0);
    a->recs[a->nRecs].criado = (long long)js_num(p, f, "criado", 0.0);
    js_texto(p, f, "imdb", a->recs[a->nRecs].imdb, sizeof a->recs[0].imdb);
    js_texto(p, f, "tipo", a->recs[a->nRecs].tipo, sizeof a->recs[0].tipo);
    js_texto(p, f, "titulo", a->recs[a->nRecs].titulo, sizeof a->recs[0].titulo);
    js_texto(p, f, "poster", a->recs[a->nRecs].poster, sizeof a->recs[0].poster);
    js_texto(p, f, "estado", est, sizeof est);
    semTab(a->recs[a->nRecs].titulo);
    a->recs[a->nRecs].estado = estadoRecDe(est);
    a->recs[a->nRecs].terminou = (int)js_num(p, f, "terminou", 0.0) > 0 ||
                                a->recs[a->nRecs].estado == REC_REC_TERMINOU;
    // The direct answer from whoever received it (migration 007): only clean text and the instant. A server without
    // it: missing fields = no answer.
    js_texto(p, f, "resposta", a->recs[a->nRecs].resposta, sizeof a->recs[0].resposta);
    semTab(a->recs[a->nRecs].resposta);
    a->recs[a->nRecs].respondido = (long long)js_num(p, f, "respondido", 0.0);
    if (a->recs[a->nRecs].estado == REC_REC_REAGIU) {
      a->recs[a->nRecs].temReacao = 1;
      a->recs[a->nRecs].reacao = (int)js_num(p, f, "reacao", 0.0);
    }
    if (a->recs[a->nRecs].id > 0) a->nRecs++;
    p = js_prox(f);
  }
  if ((o = objeto(r, "gosto", &of))) {
    a->gostoTotal = (int)js_num(o, of, "total", 0.0);
    a->gostoIguais = (int)js_num(o, of, "iguais", 0.0);
    a->gostoPct = (int)js_num(o, of, "pct", 0.0);
    a->temGosto = a->compartilha && a->gostoTotal > 0 && a->gostoPct >= 0 && a->gostoPct <= 100;
    // F08: the per-media detail, the in-common and the coverage, ONLY INSIDE "gosto" (the "mes" also has "filmes",
    // and a number there is not this object).
    { const char *so, *sf;
      if ((so = objetoEm(o, of, "filmes", &sf))) {
        a->temCmp = 1;
        a->filmesTotal = (int)js_num(so, sf, "total", 0.0);
        a->filmesIguais = (int)js_num(so, sf, "iguais", 0.0);
      }
      if ((so = objetoEm(o, of, "series", &sf))) {
        a->seriesTotal = (int)js_num(so, sf, "total", 0.0);
        a->seriesIguais = (int)js_num(so, sf, "iguais", 0.0);
      }
      if ((so = objetoEm(o, of, "comum", &sf))) {
        a->comumFilmes = (int)js_num(so, sf, "filmes", 0.0);
        a->comumSeries = (int)js_num(so, sf, "series", 0.0);
      }
      if ((so = objetoEm(o, of, "cobertura", &sf))) {
        a->cobEu = (int)js_num(so, sf, "eu", 0.0);
        a->cobEle = (int)js_num(so, sf, "ele", 0.0);
      } }
  }
  // A cached or malformed response must never resurrect withdrawn sharing.
  if (!a->compartilha) { a->temMes = a->temAgora = a->temGosto = a->nGostou = a->temCmp = 0; }
  return 1;
}

// --- estado no disco (mutex TOMADO) -------------------------------------------

static void gravarAlcance(void) {
  char s[16];
  snprintf(s, sizeof s, "%d\n", alcance);
  dados_gravar(REC_ARQ_ALCANCE, s);
}

static void socNovoCarregar(void) {
  char *b = recLer(REC_ARQ_ALCANCE);
  alcance = REC_ALCANCE_NAO_PERGUNTADO;
  if (b) {
    int v = atoi(b);
    if (b[0] && v >= 0 && v <= 2) alcance = v;
    free(b);
  }
  nFeedN = 0; etagFeed[0] = 0;
  b = recLer(REC_ARQ_FEED);
  if (b) {
    char *nl = strchr(b, '\n');
    if (nl) {
      *nl = 0;
      snprintf(etagFeed, sizeof etagFeed, "%s", b);
      nFeedN = feedParse(nl + 1, feedN, REC_FEED_MAX);
    }
    free(b);
  }
}

static void socNovoLimpar(int apagar) {
  meuNome[0] = 0; minhaExib[0] = 0;
  alcance = REC_ALCANCE_NAO_PERGUNTADO; alcancePendente = -2;
  nomePendente[0] = 0; temNomePendente = 0;
  nAtivN = 0;
  nFeedN = 0; etagFeed[0] = 0; pedirFeed = 0;
  temAmigo = 0; amigoEstado = REC_SOC_NADA; amigoBuscar = 0; amigoPedido[0] = 0;
  if (apagar) {
    recApagar(REC_ARQ_ALCANCE); recApagar(REC_ARQ_FEED); recApagar(REC_ARQ_AMIGO);
  }
}


// /v1/eu answer. Same ONE-DIRECTION reconciliation of `aparecer`: a device that never asked adopts the answer
// given on another TV; a device that has an answer and the server disagrees sends its own (it is newer by
// construction).
static void socNovoRegistrado(const char *nome, const char *exib, int alc) {
  if (nome && nome[0]) { snprintf(meuNome, sizeof meuNome, "%s", nome); semTab(meuNome); }
  if (!temNomePendente) snprintf(minhaExib, sizeof minhaExib, "%s", exib ? exib : "");
  if (alcance == REC_ALCANCE_NAO_PERGUNTADO) {
    if (alc >= 0 && alc <= 2) { alcance = alc; gravarAlcance(); }
  } else if (alc != alcance && alcancePendente == -2) {
    alcancePendente = alcance;
  }
}

// --- API publica ---------------------------------------------------------------

static void (*alcanceCb)(int);
static int alcanceAvisado = -9;

// Outside the mutex: the other module may call recomenda_* from inside the notice.
static void avisarAlcance(void) {
  int v;
  void (*fn)(int);
  if (!mtx) return;
  SDL_LockMutex(mtx);
  v = alcance > 0 ? alcance : 0;
  fn = alcanceCb;
  if (v == alcanceAvisado) fn = NULL;
  else alcanceAvisado = v;
  SDL_UnlockMutex(mtx);
  if (fn) fn(v);
}

void recomenda_ao_mudar_alcance(void (*fn)(int nivel)) {
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx); alcanceCb = fn; alcanceAvisado = -9; SDL_UnlockMutex(mtx);
  avisarAlcance();
}

int recomenda_cabecalhos(const char **cab, char *aut, size_t na, char *via, size_t nv,
                         char *perfil, size_t np) {
  const char *tcab[4];
  char chave[160];
  if (!recomenda_ativo() || perfis_precisa_escolher() || !cab || !aut || !via || !perfil) return 0;
  if (trakt_ativo() && trakt_cabecalhos(tcab, aut, na, chave, sizeof chave)) {
    snprintf(via, nv, "X-Nuvio-Auth: trakt");
  } else if (bearerSessao(aut, na)) {
    snprintf(via, nv, "X-Nuvio-Auth: nuvio");
  } else return 0;
  cab[0] = aut; cab[1] = via; cab[2] = NULL; cab[3] = NULL;
  if (perfilCab(perfil, np, !strcmp(via, "X-Nuvio-Auth: nuvio"))) cab[2] = perfil;
  return 1;
}

const char *recomenda_meu_nome(void) { return meuNome; }
const char *recomenda_minha_exibicao(void) { return minhaExib; }

static void acordar(void) {
  recomenda_verificar();
  SDL_LockMutex(mtx); pedidoAgora = 1; SDL_UnlockMutex(mtx);
}

int recomenda_definir_nome(const char *nome) {
  if (!recomenda_ativo()) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  snprintf(nomePendente, sizeof nomePendente, "%s", nome ? nome : "");
  semTab(nomePendente);
  snprintf(minhaExib, sizeof minhaExib, "%s", nomePendente);
  temNomePendente = 1;
  SDL_UnlockMutex(mtx);
  acordar();
  return 1;
}

int recomenda_alcance(void) {
  int v;
  if (!recomenda_ativo() || !mtx) return REC_ALCANCE_NAO_PERGUNTADO;
  SDL_LockMutex(mtx); v = alcance; SDL_UnlockMutex(mtx);
  return v;
}

void recomenda_responder_alcance(int nivel) {
  if (!recomenda_ativo()) return;
  if (nivel < 0) nivel = 0;
  if (nivel > 2) nivel = 2;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  alcance = nivel;
  alcancePendente = nivel;
  // Nothing the person has just denied may go out after the gesture.
  if (nivel == 0) nAtivN = 0;
  gravarAlcance();
  SDL_UnlockMutex(mtx);
  avisarAlcance();
  acordar();
}

int recomenda_atividade(const RecAtiv *a) {
  int i, progresso;
  RecAtiv pura;
  if (!recomenda_ativo() || !a || strncmp(a->imdb, "tt", 2)) return 0;
  pura = *a;                    // the id that travels is the series', not the episode's
  imdbServidor(pura.imdb, sizeof pura.imdb, a->imdb);
  a = &pura;
  if (!(!strcmp(a->ev, "inicio") || !strcmp(a->ev, "progresso") || !strcmp(a->ev, "fim") ||
        !strcmp(a->ev, "abandono") || !strcmp(a->ev, "reacao") || !strcmp(a->ev, "salvo")))
    return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  progresso = !strcmp(a->ev, "progresso");
  SDL_LockMutex(mtx);
  // WITHOUT ANSWER OR WITH "NOBODY", NO QUEUE: the server would refuse it too, but what cannot go out should not
  // even wait in memory.
  if (alcance < 1) { SDL_UnlockMutex(mtx); return 0; }
  // Progress followed for the SAME title merges into what is already in the queue: the last pct counts and the
  // seconds add up.
  if (progresso)
    for (i = nAtivN - 1; i >= 0; i--)
      if (!strcmp(ativN[i].ev, "progresso") && !strcmp(ativN[i].imdb, a->imdb) &&
          ativN[i].temporada == a->temporada && ativN[i].episodio == a->episodio) {
        int seg = ativN[i].seg + (a->seg > 0 ? a->seg : 0);
        ativN[i] = *a;
        ativN[i].seg = seg;
        SDL_UnlockMutex(mtx);
        return 1;
      }
  if (nAtivN >= ATIVN_FILA) {          // cheia: sai o mais velho
    memmove(ativN, ativN + 1, sizeof ativN[0] * (ATIVN_FILA - 1));
    nAtivN--;
  }
  ativN[nAtivN] = *a;
  semTab(ativN[nAtivN].titulo);
  nAtivN++;
  SDL_UnlockMutex(mtx);
  // Progresso espera o ciclo de 60 s; o resto (comecou, terminou, reagiu) sai ja.
  if (!progresso) acordar();
  return 1;
}

void recomenda_feed_pedir(void) {
  if (!recomenda_ativo()) return;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx); pedirFeed = 1; SDL_UnlockMutex(mtx);
  acordar();
}

int recomenda_feed_n(void) {
  int n;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx); n = nFeedN; SDL_UnlockMutex(mtx);
  return n;
}

int recomenda_feed_item(int i, RecEvento *saida) {
  int ok = 0;
  if (!recomenda_ativo() || !mtx || !saida) return 0;
  SDL_LockMutex(mtx);
  if (i >= 0 && i < nFeedN) { *saida = feedN[i]; ok = 1; }
  SDL_UnlockMutex(mtx);
  return ok;
}

int rec_evento_de_trakt(const CatItem *ci, long long quando, RecEvento *e) {
  const char *a;
  if (!ci || !e || strncmp(ci->imdb, "tt", 2) || !ci->socialSlug[0]) return 0;
  memset(e, 0, sizeof *e);
  e->fonte = REC_FONTE_TRAKT;
  a = ci->socialAcao;
  // The labels that trakt_social writes (trakt.c). "watching now" and the "start" on our side are the same fact,
  // seen by two sources.
  if (!strcmp(a, "assistindo agora") || !strcmp(a, "registrou um check-in"))
    e->acao = REC_ACAO_INICIO;
  else if (!strcmp(a, "avaliou")) e->acao = REC_ACAO_NOTA;
  else if (!strcmp(a, "assistiu")) e->acao = REC_ACAO_FIM;
  else return 0; // Unknown tracker actions are not proof that someone finished.
  e->agora = !strcmp(a, "assistindo agora");
  // The Nuvio friend already in the item (recomenda_social_mesclar) carries the service id ("nuvio:..."); the
  // Trakt one is the bare slug.
  if (strchr(ci->socialSlug, ':')) {
    e->fonte = REC_FONTE_NUVIO;
    snprintf(e->pessoa, sizeof e->pessoa, "%s", ci->socialSlug);
  } else {
    snprintf(e->pessoa, sizeof e->pessoa, "trakt:%s", ci->socialSlug);
  }
  rec_nome_exibicao(e->pessoaNome, sizeof e->pessoaNome, ci->socialNome, e->pessoa);
  snprintf(e->pessoaAvatar, sizeof e->pessoaAvatar, "%s", ci->socialAvatar);
  e->grau = 1;
  snprintf(e->imdb, sizeof e->imdb, "%s", ci->imdb);
  snprintf(e->midia, sizeof e->midia, "%s", !strcmp(ci->tipo, "series") ? "series" : "movie");
  snprintf(e->titulo, sizeof e->titulo, "%s", ci->titulo);
  snprintf(e->poster, sizeof e->poster, "%s", ci->poster);
  e->temporada = ci->temporada;
  e->episodio = ci->episodio;
  e->quando = quando > 0 ? quando : 0;
  return 1;
}

// Same person, same title, same fact, close in time (or with no time).
static int mesmoFato(const RecEvento *a, const RecEvento *b) {
  long long dt;
  if (a->acao != b->acao || strcmp(a->imdb, b->imdb) || strcmp(a->pessoa, b->pessoa) ||
      strcmp(a->midia, b->midia) || a->temporada != b->temporada || a->episodio != b->episodio) return 0;
  if (a->acao == REC_ACAO_REACAO && a->reacao != b->reacao) return 0;
  if (!a->quando || !b->quando) return 1;
  dt = a->quando - b->quando;
  return dt >= -3600 && dt <= 3600;
}

int rec_eventos_unir(RecEvento *dst, int n, const RecEvento *src, int nsrc, int max) {
  int i, j;
  if (!dst || max < 1) return 0;
  if (n > max) n = max;
  for (j = 0; src && j < nsrc; j++) {
    const RecEvento *s = &src[j];
    for (i = 0; i < n; i++) if (mesmoFato(&dst[i], s)) break;
    if (i < n) {
      // MERGE: ours from OUR server stays (reaction, grade, filtered cover); the other only fills in what is missing.
      int srcGanha = s->fonte == REC_FONTE_NUVIO && dst[i].fonte != REC_FONTE_NUVIO;
      RecEvento base = srcGanha ? *s : dst[i];
      const RecEvento *o = srcGanha ? &dst[i] : s;
      if (!base.quando || (o->quando && o->quando > base.quando)) base.quando = o->quando;
      if (!base.poster[0]) snprintf(base.poster, sizeof base.poster, "%s", o->poster);
      if (!base.pessoaAvatar[0]) snprintf(base.pessoaAvatar, sizeof base.pessoaAvatar, "%s", o->pessoaAvatar);
      if (!base.titulo[0]) snprintf(base.titulo, sizeof base.titulo, "%s", o->titulo);
      dst[i] = base;
      continue;
    }
    if (n < max) dst[n++] = *s;
    else {
      // Full: it only goes in if it is newer than the oldest (which leaves).
      int velho = 0;
      for (i = 1; i < n; i++)
        if (dst[i].quando < dst[velho].quando) velho = i;
      if (s->quando > dst[velho].quando) dst[velho] = *s;
    }
  }
  // Stable insertion by descending `quando`; 0 (no time) goes to the end.
  for (i = 1; i < n; i++) {
    RecEvento t = dst[i];
    long long q = t.quando ? t.quando : -1;
    for (j = i - 1; j >= 0 && (dst[j].quando ? dst[j].quando : -1) < q; j--) dst[j + 1] = dst[j];
    dst[j + 1] = t;
  }
  return n;
}

int recomenda_feed_unido(RecEvento *saida, int max, const CatItem *trakt,
                         const long long *quandoTrakt, int nTrakt) {
  RecEvento *tr;
  int n = 0, i, k = 0;
  if (!saida || max < 1) return 0;
  if (recomenda_ativo() && mtx) {
    SDL_LockMutex(mtx);
    n = nFeedN < max ? nFeedN : max;
    memcpy(saida, feedN, sizeof *saida * (size_t)n);
    SDL_UnlockMutex(mtx);
  }
  if (!trakt || nTrakt < 1) return n;
  tr = (RecEvento *)malloc(sizeof *tr * (size_t)nTrakt);
  if (!tr) return n;
  for (i = 0; i < nTrakt; i++)
    if (rec_evento_de_trakt(&trakt[i], quandoTrakt ? quandoTrakt[i] : 0, &tr[k])) k++;
  // THE SAME PERSON ACROSS BOTH SOURCES (F08): the friend who linked Trakt to a Nuvio profile comes from Trakt as
  // "trakt:<slug>" and from our server as the contact id. With the id swapped, rec_eventos_unir would not join the
  // two facts and the row would show two faces for one person. Old server (no ids): nothing changes.
  for (i = 0; i < k; i++) {
    RecContato c;
    if (!contatoCanonico(tr[i].pessoa, &c)) continue;
    snprintf(tr[i].pessoa, sizeof tr[i].pessoa, "%s", c.id);
    if (c.nome[0]) snprintf(tr[i].pessoaNome, sizeof tr[i].pessoaNome, "%s", c.nome);
    if (c.avatar[0]) snprintf(tr[i].pessoaAvatar, sizeof tr[i].pessoaAvatar, "%s", c.avatar);
  }
  n = rec_eventos_unir(saida, n, tr, k, max);
  free(tr);
  return n;
}

// Only letters, numbers and ":._-": the id goes into the URL without escaping.
static int idSeguro(const char *s) {
  size_t n = 0;
  if (!s) return 0;
  for (; *s; s++, n++)
    if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') ||
          *s == ':' || *s == '.' || *s == '_' || *s == '-')) return 0;
  return n > 0 && n < 96;
}

int recomenda_amigo_pedir(const char *id) {
  char *b;
  if (!recomenda_ativo() || !idSeguro(id)) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (strcmp(amigoPedido, id)) {
    temAmigo = 0;
    // DISK CACHE: the screen opens with this person's last profile opened.
    b = recLer(REC_ARQ_AMIGO);
    if (b) {
      char *nl = strchr(b, '\n');
      if (nl) { *nl = 0; if (!strcmp(b, id) && amigoParse(nl + 1, &amigo)) temAmigo = 1; }
      free(b);
    }
  }
  snprintf(amigoPedido, sizeof amigoPedido, "%s", id);
  amigoBuscar = 1;
  amigoEstado = REC_SOC_INDO;
  SDL_UnlockMutex(mtx);
  acordar();
  return 1;
}

int recomenda_amigo(RecAmigo *saida) {
  int ok = 0;
  if (!recomenda_ativo() || !mtx || !saida) return 0;
  SDL_LockMutex(mtx);
  if (temAmigo) { *saida = amigo; ok = 1; }
  SDL_UnlockMutex(mtx);
  return ok;
}

int recomenda_amigo_estado(void) {
  int e;
  if (!mtx) return REC_SOC_NADA;
  SDL_LockMutex(mtx); e = amigoEstado; SDL_UnlockMutex(mtx);
  return e;
}

// --- REDE (no fio) ---------------------------------------------------------------

static void enviarNomeNovo(const char **cab) {
  char corpo[160], esc[120], nome[64] = "", *r = NULL;
  int st = 0;
  if (!recTravarFio()) { free(r); return; }
  if (!temNomePendente) { recDestravarFio(); return; }
  jsonEsc(esc, sizeof esc, nomePendente);
  recDestravarFio();
  snprintf(corpo, sizeof corpo, "{\"nome\":\"%s\"}", esc);
  url("/v1/eu/nome");
  r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
  if (r && st >= 200 && st < 300) {
    js_texto_raiz(r, "nome", nome, sizeof nome);
    if (!recTravarFio()) { free(r); return; }
    temNomePendente = 0;
    if (nome[0]) { snprintf(meuNome, sizeof meuNome, "%s", nome); semTab(meuNome); }
    recDestravarFio();
  }
  printf("[recomenda] nome de exibicao HTTP %d\n", st); fflush(stdout);
  free(r); r = NULL;
}

static void enviarAlcance(const char **cab) {
  char corpo[32], *r = NULL;
  int quer, st = 0;
  if (!recTravarFio()) { free(r); return; } quer = alcancePendente; recDestravarFio();
  if (quer < 0) return;
  snprintf(corpo, sizeof corpo, "{\"nivel\":%d}", quer);
  url("/v1/alcance");
  r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
  free(r); r = NULL;
  printf("[recomenda] alcance=%d HTTP %d\n", quer, st); fflush(stdout);
  if (st >= 200 && st < 300) {
    if (!recTravarFio()) { free(r); return; } if (alcancePendente == quer) alcancePendente = -2; recDestravarFio();
  }
}

static void enviarAtivNova(const char **cab) {
  int n = 0;
  while (n < 8) {
    RecAtiv a;
    char corpo[NV_ARTE_URL_MAX * 2 + 800], t[400], po[NV_ARTE_URL_MAX * 2], *r = NULL;
    int st = 0;
    if (!recTravarFio()) { free(r); return; }
    // The queue only counts with the level turned on AND the server knowing it: with the "yes" still pending, the
    // event would arrive before the consent and be discarded there.
    if (alcance < 1) nAtivN = 0;
    if (nAtivN < 1 || alcancePendente >= 0) { recDestravarFio(); return; }
    a = ativN[0];
    memmove(ativN, ativN + 1, sizeof ativN[0] * (size_t)(--nAtivN));
    recDestravarFio();
    jsonEsc(t, sizeof t, a.titulo);
    jsonEsc(po, sizeof po, a.poster);
    snprintf(corpo, sizeof corpo,
             "{\"ev\":\"%s\",\"imdb\":\"%s\",\"midia\":\"%s\",\"titulo\":\"%s\",\"poster\":\"%s\","
             "\"temporada\":%d,\"episodio\":%d,\"pct\":%d,\"seg\":%d,\"reacao\":%d,\"rec\":%lld}",
             a.ev, a.imdb, !strcmp(a.midia, "series") ? "series" : "movie", t, po,
             a.temporada, a.episodio, a.pct, a.seg, a.reacao, a.rec);
    url("/v1/atividade");
    r = recPostar(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
    free(r); r = NULL;
    printf("[recomenda] evento %s HTTP %d\n", a.ev, st); fflush(stdout);
    n++;
  }
}

static void lerFeedNovo(const char **cab, int forcar) {
  const char *cabs[5];
  char cabEtag[160], etagNovo[96] = "", *r = NULL;
  unsigned ger;
  int st = 0, k = 0, n;
  RecEvento *tmp = NULL;
  if (!recTravarFio()) { free(r); free(tmp); return; }
  if (!forcar && !pedirFeed) { recDestravarFio(); return; }
  pedirFeed = 0;
  ger = geracao;
  while (k < 3 && cab[k]) { cabs[k] = cab[k]; k++; }
  cabs[k] = NULL; cabs[k + 1] = NULL;
  if (etagFeed[0] && nFeedN) {
    snprintf(cabEtag, sizeof cabEtag, "If-None-Match: %s", etagFeed);
    cabs[k] = cabEtag;
  }
  recDestravarFio();
  // Always from 0 (the 50 newest): whoever lowers the level has to DISAPPEAR from the list, and an incremental cursor
  // would never erase what already arrived.
  url("/v1/feed");
  r = recBaixarEtag(fioUrl, REC_TEMPO_REDE, cabs, &st, etagNovo, sizeof etagNovo);
  if (st == 304 || !r || st < 200 || st >= 300) { free(r); r = NULL; return; }
  tmp = (RecEvento *)malloc(sizeof *tmp * REC_FEED_MAX);
  if (!tmp) { free(r); r = NULL; return; }
  n = feedParse(r, tmp, REC_FEED_MAX);
  if (!recTravarFio()) { free(r); free(tmp); return; }
  if (ger == geracao) {
    size_t tam = strlen(r) + strlen(etagNovo) + 2;
    char *arq = (char *)malloc(tam);
    memcpy(feedN, tmp, sizeof *tmp * (size_t)n);
    nFeedN = n;
    snprintf(etagFeed, sizeof etagFeed, "%s", etagNovo);
    if (arq) { snprintf(arq, tam, "%s\n%s", etagNovo, r); dados_gravar_leve(REC_ARQ_FEED, arq); free(arq); }
  }
  recDestravarFio();
  printf("[recomenda] feed: %d eventos\n", n); fflush(stdout);
  free(tmp); tmp = NULL;
  free(r); r = NULL;
}

static void lerAmigo(const char **cab) {
  static RecAmigo tmp;      // ~30 KB: off the thread stack (one thread only)
  char id[96], *r = NULL;
  unsigned ger;
  int st = 0, ok;
  if (!recTravarFio()) { free(r); return; }
  if (!amigoBuscar) { recDestravarFio(); return; }
  amigoBuscar = 0;
  snprintf(id, sizeof id, "%s", amigoPedido);
  ger = geracao;
  recDestravarFio();
  url("/v1/amigo?id=");
  { size_t k = strlen(fioUrl); snprintf(fioUrl + k, sizeof fioUrl - k, "%s", id); }
  r = recBaixar(fioUrl, REC_TEMPO_REDE, cab, &st);
  ok = r && st >= 200 && st < 300 && amigoParse(r, &tmp);
  if (!recTravarFio()) { free(r); return; }
  if (ger == geracao && !strcmp(id, amigoPedido)) {
    if (ok) {
      size_t tam = strlen(r) + strlen(id) + 2;
      char *arq = (char *)malloc(tam);
      // The id OF THE REQUEST, not of the answer: that is how the screen asks.
      snprintf(tmp.id, sizeof tmp.id, "%s", id);
      amigo = tmp; temAmigo = 1;
      if (arq) { snprintf(arq, tam, "%s\n%s", id, r); dados_gravar_leve(REC_ARQ_AMIGO, arq); free(arq); }
    }
    if (!ok && (st == 403 || st == 404)) {
      temAmigo = 0; memset(&amigo, 0, sizeof amigo); dados_apagar(REC_ARQ_AMIGO);
    }
    amigoEstado = ok ? REC_SOC_OK : st == 403 ? REC_SOC_NEGADO
                : st == 404 ? REC_SOC_NAO_ACHOU : REC_SOC_FALHA;
  }
  recDestravarFio();
  printf("[recomenda] perfil do amigo HTTP %d\n", st); fflush(stdout);
  free(r); r = NULL;
}

// A full cycle. 1 when it spoke to the server (or tried); 0 when there was not even an identity to try with, which
// is the case in the first second after startup.
static int ciclo(void) {
  const char *cab[4];
  int reg, querSug, forcarContatos;
  if (!recomenda_ativo()) return 0;
  if (!recSessaoDefinir(perfis_sessao_geracao())) return 0;
  if (!recTravarFio()) return 0;
  int pronta = recSessaoDona == recSessaoFio();
  recDestravarFio();
  if (!pronta) return 0;
  recAtualizarToken();
  if (!perfis_sessao_travar(recSessaoFio())) return 0;
  int ident = identidade(cab);
  perfis_sessao_destravar();
  if (!ident) return 0;
  // IDENTITY CHANGED IN THE MIDDLE OF THE SESSION (Trakt turned on or off): everything this device holds belongs to
  // ANOTHER person as far as the server is concerned: the published profile, the requests, the findings, the activity
  // queue. Keeping it would show or send the wrong account; the rule is the sign-out rule.
  // SWITCHING PROFILE IS THE SAME CASE: another profile is another person on the server.
  { RecFioContexto *ctx = recFioContexto();
    if (!ctx) return 0;
    char *viaVista = ctx->viaVista;
    char agoraVia[80];
    if (ctx->viaSessao != recSessaoFio()) { viaVista[0] = 0; ctx->viaSessao = recSessaoFio(); }
    snprintf(agoraVia, sizeof agoraVia, "%s|%s", fioVia, cab[2] ? cab[2] : "");
    if (viaVista[0] && strcmp(viaVista, agoraVia)) {
      snprintf(viaVista, sizeof ctx->viaVista, "%s", agoraVia);
      recomenda_esquecer();
      return 1;
    }
    snprintf(viaVista, sizeof ctx->viaVista, "%s", agoraVia); }
  if (!recTravarFio()) return 0;
  reg = registrado;
  forcarContatos = contatosForcar; contatosForcar = 0;
  recDestravarFio();
  if (!reg) {
    if (!registrar(cab)) return 1;   // servidor fora; tentar de novo no proximo
    // THE AUTOMATIC LINKING OF TRAKT FOLLOWED USERS WAS REMOVED FROM HERE, and the change is deliberate. It turned into
    // contacts, without anyone pressing anything, every person the owner follows on Trakt who also uses the service,
    // in both directions, at every app startup. The request behind this change says "show those who installed the app
    // ... and add as friend": showing and adding are two steps, and the second one belongs to whoever is looking.
    //
    // WHAT DID NOT CHANGE: the route /v1/contatos/trakt still exists and still links immediately. It is the "find Trakt
    // friends" button on the friends screen, an action someone takes. What no longer exists is the silent sweep at
    // startup. To revert, put a line back here.
    lerContatos(cab);
    lerSugestoes(cab);
    conciliarPerfil(cab);
    lerPedidos(cab);
    lerFeedNovo(cab, 1);
    if (!recTravarFio()) return 0;
    contatosMs = SDL_GetTicks() + REC_CONTATOS_MS;
    recDestravarFio();
  } else {
    if (forcarContatos || (Sint32)(SDL_GetTicks() - contatosMs) >= 0) {
      lerContatos(cab);
      lerSugestoes(cab);
      lerFeedNovo(cab, 1);
      if (!recTravarFio()) return 0;
      contatosMs = SDL_GetTicks() + REC_CONTATOS_MS;
      recDestravarFio();
    }
    // REQUESTS DO NOT WAIT FOR THE TEN MINUTES OF CONTACTS (06/10, owner's report: "you can't see when someone added
    // you, and it doesn't show on the island"). They lived in this block: a request made while the TV was on only came
    // through on the next lap of the 600 s clock, so neither the island nor the Friends tab (which only calls
    // recomenda_pedir_agora, which does not touch that clock) knew about it. They are now read every cycle (60 s, or
    // the moment the tab opens): a small GET, the size of the feed that already goes out every cycle.
    lerPedidos(cab);
  }
  lerFeedNovo(cab, 0);
  enviarAparecer(cab);
  enviarAlcance(cab);
  enviarNomeNovo(cab);
  enviarAtivNova(cab);
  lerAmigo(cab);
  enviarPerfil(cab);
  enviarAtividade(cab);
  tratarSocial(cab);
  tratarIdentidade(cab);
  enviarFila(cab);
  tratarContatos(cab);
  confirmarVistas(cab);
  enviarRespostas(cab);
  if (!recTravarFio()) return 0;
  querSug = pedirSugestoes; pedirSugestoes = 0;
  recDestravarFio();
  // OUTSIDE THE TEN-MINUTE CLOCK ONLY when someone asked: opening the Social tab or accepting a suggestion. The 60 s
  // poll does NOT request suggestions: the list of people the person might know does not change minute by minute, and
  // each request costs a JOIN on the server and, on the Trakt branch, a read of the cache.
  if (querSug) lerSugestoes(cab);
  lerRecs(cab);
  return 1;
}

static int fioLaco(void *arg) {
  (void)arg;
  while (!fioParar) {
    Uint32 agora = SDL_GetTicks();
    int agir;
    SDL_LockMutex(mtx);
    agir = pedidoAgora || (Sint32)(agora - proximoMs) >= 0;
    pedidoAgora = 0;
    SDL_UnlockMutex(mtx);
    if (agir) {
      int falou = ciclo();
      // Jitter of up to about 12%, so the TVs do not all hit the server together.
      Uint32 passo = falou ? (REC_INTERVALO_MS << recFalhas) : REC_ESPERA_MS;
      if (falou) passo += (SDL_GetTicks() * 2654435761u >> 16) % (passo / 8);
      if (recTravarFio()) {
        proximoMs = SDL_GetTicks() + passo;
        recDestravarFio();
      }
    }
    // 200 ms is the granularity of reaction to a send or to opening the tab. With the 60 s poll, the loop wakes 300 times
    // to make one request, and each wake is an integer read behind the mutex.
    SDL_Delay(200);
  }
  return 0;
}

void recomenda_verificar(void) {
  if (!recomenda_ativo()) return;
  if (!mtx) mtx = SDL_CreateMutex();
  // EXITING EARLY IS THE POINT OF THIS FUNCTION, not a micro-optimization. app.c calls it in the `homePronta` block,
  // which runs once PER FRAME; marking `pedidoAgora` here would make the thread run a cycle every 200 ms, 300 times the
  // combined poll, against the same server, from every TV.
  if (fioLigado) return;
  fioLigado = 1;
  SDL_LockMutex(mtx);
  pedidoAgora = 1;
  SDL_UnlockMutex(mtx);
  fio = SDL_CreateThread(fioLaco, "nv-recomenda", NULL);
  if (fio) SDL_DetachThread(fio);
  else {
    fioLigado = 0;
    printf("[recomenda] sem fio para falar com o servico\n");
    fflush(stdout);
  }
}

void recomenda_pedir_agora(void) {
  if (!recomenda_ativo()) return;
  recomenda_verificar();            // garante o fio de pe
  if (!mtx) return;
  SDL_LockMutex(mtx);
  pedidoAgora = 1;
  // THE SUGGESTIONS FOLLOW THE MANUAL REQUEST, not the 60 s poll. Whoever calls this function is always an action by
  // someone in the room (opening the Social tab, linking someone, answering the consent question), and after any of
  // them the suggested list may have changed. The periodic poll still requests none of that.
  pedirSugestoes = 1;
  SDL_UnlockMutex(mtx);
}

int recomenda_enviar(const CatItem *ci, const char *paraId, int modelo,
                     const char *texto) {
  if (!recomenda_ativo() || !ci || !ci->imdb[0] || !paraId || !paraId[0])
    return 0;
  if (modelo != -1 && (modelo < 0 || modelo >= REC_MODELOS)) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (fila.cheia || envioEstado == REC_ENVIO_INDO) { SDL_UnlockMutex(mtx); return 0; }
  memset(&fila, 0, sizeof fila);
  // THE "CONTINUE WATCHING" CARD OF A SERIES CARRIES "tt123:S:E" (descoberta.c), and the server only accepts /^tt\d+$/
  // (HTTP 400, issue #363). The recommendation is for the title, not the episode: cut at the first ':'.
  imdbServidor(fila.imdb, sizeof fila.imdb, ci->imdb);
  snprintf(fila.tipo,   sizeof fila.tipo,   "%s", ci->tipo[0] ? ci->tipo : "movie");
  snprintf(fila.titulo, sizeof fila.titulo, "%s", ci->titulo);
  snprintf(fila.poster, sizeof fila.poster, "%s", ci->poster);
  // THE YEAR IS THE FIRST FOUR DIGITS OF THE META. CatItem has no year field: it keeps "2022 · 3 temporadas" in `meta`,
  // and sending the whole line would fill the server's `ano` column with text nobody reads.
  { int i, k = 0;
    for (i = 0; ci->meta[i] && k < 4; i++)
      if (ci->meta[i] >= '0' && ci->meta[i] <= '9') fila.ano[k++] = ci->meta[i];
      else if (k) break;
    fila.ano[k] = 0;
    if (k != 4) fila.ano[0] = 0; }
  // THE SCORE COMES FROM HERE, from the CatItem of whoever SENDS, not from the catalog of whoever RECEIVES: the
  // recommended title may not exist in the friend's catalog, and that is exactly the case where a recommendation is
  // useful. The unit is that of the CatItem (hundredths, 83 = 8.3); out of range becomes 0 and the badge disappears.
  fila.nota = (ci->nota >= 0 && ci->nota <= 100) ? ci->nota : 0;
  snprintf(fila.para,  sizeof fila.para,  "%s", paraId);
  snprintf(fila.texto, sizeof fila.texto, "%s", texto ? texto : "");
  fila.modelo = modelo;
  fila.cheia = 1;
  envioEstado = REC_ENVIO_INDO;
  SDL_UnlockMutex(mtx);
  recomenda_pedir_agora();
  return 1;
}

// --- CARTAO DE ABERTURA ------------------------------------------------------

// HOOK ON EVERY FRAME WITH THE HOME SCREEN STANDING, AND IT NO LONGER OPENS ANYTHING. It used to open the modal card
// as soon as the poll brought "N new" (once per recommendation), on top of the home screen: every key pressed by someone
// scrolling a row was discarded until the person pressed OK or Back (only those two closed it). What announces an
// incoming recommendation is the ISLAND ("Ana recommended Fallout", avisos.c anunciarItem), which takes no keys: navigation
// stays free, and its modal (View / Save / Dismiss) only opens when the person triggers it. The card still exists for
// deliberate opening (recomenda_abrir_cartao). The function stays because app.c and the tests call it.
void recomenda_mostrar_se_houver(void) {
}

// Opens the card NOW, deliberately (not the arrival of a recommendation): the newest one, unread, without the "once per
// recommendation" mark.
void recomenda_abrir_cartao(void) {
  int i, achou = -1;
  if (!recomenda_ativo() || !mtx || cartaoAberto) return;
  SDL_LockMutex(mtx);
  for (i = 0; i < nItens; i++)
    if (!itens[i].visto) { achou = i; break; }
  if (achou >= 0) cartaoItem = itens[achou];
  SDL_UnlockMutex(mtx);
  if (achou >= 0) { cartaoMostrado = 1; cartaoAberto = 1; }
}

int recomenda_tecla(const SDL_Event *e) {
  if (!cartaoAberto) return 0;
  recomenda_evento(e);
  return 1;
}

void recomenda_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!cartaoAberto || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    cartaoAberto = 0;
    snprintf(pedido, sizeof pedido, "%s", cartaoItem.imdb);
    temPedido = 1;
    recomenda_marcar_vistas();
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    // CLOSING IS NOT READING. The badge stays on the tab; whoever dismissed the card did not say they had seen the
    // recommendation, they said they do not want to decide right now.
    cartaoAberto = 0;
  }
}

void recomenda_atualizar(float dt, Uint32 agora) {
  (void)agora;
  if (!cartaoAberto && cartaoEntrada < 0.002f) { cartaoEntrada = 0.0f; return; }
  cartaoEntrada = anim_rampa(cartaoEntrada, cartaoAberto ? 1.0f : 0.0f, dt,
                             cartaoAberto ? RC_ABRIR_MS : RC_FECHAR_MS);
}

// "2 h ago". THE WHOLE PHRASE goes through i18n as a FORMAT, not assembled from pieces: "ago" and the number swap
// places in translation (same rule as salvospainel.c).
void rec_quando_texto(char *dst, size_t tam, long long quandoS) {
  long long d = (long long)time(NULL) - quandoS;
  if (quandoS <= 0) { dst[0] = 0; return; }
  if (d < 0) d = 0;
  // "just now" and not "now": a ONE-WORD common key is a real risk in this system, because the table key is the Portuguese
  // itself and any dynamic text identical to it would also be translated (see the note in idioma.h). Two words make the
  // collision unlikely.
  if (d < 90)          snprintf(dst, tam, "%s", i18n("agora mesmo"));
  else if (d < 5400)   snprintf(dst, tam, i18n("há %d min"), (int)(d / 60));
  else if (d < 172800) snprintf(dst, tam, i18n("há %d h"),   (int)(d / 3600));
  else                 snprintf(dst, tam, i18n("há %d dias"), (int)(d / 86400));
}

// "Follows on Trakt" / "Friend of Gustavo". THE WHOLE PHRASE goes through i18n as a FORMAT, not assembled from "Friend of"
// plus the name: in English the preposition and the order change, and the table key is always a whole string.
void rec_sugestao_origem(char *dst, size_t tam, const RecSugestao *s) {
  if (!dst || tam < 2) return;
  dst[0] = 0;
  if (!s) return;
  if (!strcmp(s->origem, "trakt")) {
    // "YOU FOLLOW", with the subject. `users/me/following` is whom the owner follows, not who follows them: "Follows on Trakt"
    // alone reads as the opposite, and the phrase exists precisely so the person can decide whether they know the suggested
    // person.
    snprintf(dst, tam, "%s", i18n("Você segue no Trakt"));
    return;
  }
  // WITHOUT THE NAME OF THE INTERMEDIARY there is still something to say, and saying it matters: the phrase is the only thing
  // on the row that explains why a stranger is being suggested. It is empty when whoever bridges them never filled in their profile.
  if (s->viaNome[0]) snprintf(dst, tam, i18n("Amigo de %s"), s->viaNome);
  else               snprintf(dst, tam, "%s", i18n("Amigo de um contato seu"));
}

// Recommendation phrase: the translated model, or the free text as it came.
const char *rec_frase(const RecItem *r) {
  if (!r) return "";
  if (r->modelo >= 0 && r->modelo < REC_MODELOS) return i18n(MODELOS[r->modelo]);
  return r->texto;
}

// --- AS TRES MARCAS DA LINHA -------------------------------------------------

// First CHARACTER, not first byte: "Álvaro" has two bytes in its first letter, and cutting at the byte produces an invalid
// glyph. Copied from perfilsel.c on purpose: there it is static, and exporting a function from a profile screen to a network
// module would be the wrong dependency.
static void recInicial(const char *nome, char *dst, size_t tam) {
  size_t z = 1;
  if (tam < 5) { if (tam) dst[0] = 0; return; }
  if (!nome || !nome[0]) { dst[0] = '?'; dst[1] = 0; return; }
  while (z < 4 && (nome[z] & 0xc0) == 0x80) z++;
  memcpy(dst, nome, z);
  dst[z] = 0;
}

// THE DISC COLOR COMES FROM THE ID, not from chance or from the device accent.
//
// perfilsel.c uses the color that the ACCOUNT stores for each profile. A contact of this service has no color at all on the
// server, and inventing a new one on every frame would make the same friend change color between two rows. A hash of the stable
// id solves both: the color is always the same for the same person, and two different people almost always fall on different discs.
//
// The six colors are those of the accent palette that ajustes.c already offers, not a new rainbow: they were already chosen to
// have contrast against the #0D0D0D background and for the white letter to read over them.
static void recCorDoId(const char *id, float *r, float *g, float *b) {
  static const float PALETA[6][3] = {
    { 0.180f, 0.490f, 0.910f },   // azul
    { 0.400f, 0.733f, 0.416f },   // verde
    { 0.855f, 0.420f, 0.290f },   // coral
    { 0.560f, 0.420f, 0.850f },   // violeta
    { 0.910f, 0.650f, 0.200f },   // ambar
    { 0.180f, 0.680f, 0.700f },   // turquesa
  };
  unsigned h = 2166136261u;       // FNV-1a: eight lines fewer than an md5, and
  const char *p = id ? id : "";   // with the only property that matters here
  for (; *p; p++) { h ^= (unsigned char)*p; h *= 16777619u; }
  h %= 6u;
  *r = PALETA[h][0]; *g = PALETA[h][1]; *b = PALETA[h][2];
}

int rec_nome_reserva(const char *s) {
  const char *h;
  if (!s || !s[0]) return 0;
  h = strrchr(s, '#');
  if (!h || !h[1] || h == s || h[-1] != ' ') return 0;
  for (h++; *h; h++) if (*h < '0' || *h > '9') return 0;
  return 1;
}

void rec_identidade(const char *nome, const char *apelido, char *l1, size_t n1,
                    char *l2, size_t n2) {
  const char *n = (nome && nome[0] && !rec_nome_reserva(nome)) ? nome : "";
  const char *ap = (apelido && apelido[0] && !rec_nome_reserva(apelido)) ? apelido : "";
  // THE NICKNAME IS THE SAME TEXT AS THE NAME for whoever chose their own name as nickname ("fabi" and "@fabi"): the second
  // line would only repeat the first.
  if (n[0] && ap[0] && !SDL_strcasecmp(n, ap)) ap = "";
  if (l2 && n2) l2[0] = 0;
  if (n[0]) {
    snprintf(l1, n1, "%s", n);
    if (ap[0] && l2 && n2) snprintf(l2, n2, "@%s", ap);
  } else if (ap[0]) snprintf(l1, n1, "%s", ap);
  else snprintf(l1, n1, "%s", i18n("Sem nome"));
}

// THE CREATOR BADGE. It is a badge from the single table (badges.h: BADGE_H, pill radius, TXT_CAPTION2, BADGE_PADX), in the
// BADGE_REALCE style, the accent at 18% underneath, with two differences that make it read as a BRAND and not as a state: the
// verified icon in front, and the text in the accent's tone (the accent lightened, so it reads on dark even for the dark accents).
#define REC_SELO_ICONE 18.0f
static void tomDoSelo(float *r, float *g, float *b) {
  ajustes_acento(r, g, b);
  *r = *r + (1.0f - *r) * 0.35f; *g = *g + (1.0f - *g) * 0.35f; *b = *b + (1.0f - *b) * 0.35f;
}
float rec_selo_pessoa_largura(const char *selo) {
  if (!selo || strcmp(selo, "criador")) return 0.0f;
  return BADGE_PADX - 2.0f + REC_SELO_ICONE + 6.0f + (float)txt_largura(TXT_CAPTION2, "Criador") + BADGE_PADX;
}
float rec_selo_pessoa(float x, float y, const char *selo, float alfa) {
  float w = rec_selo_pessoa_largura(selo), ar, ag, ab, tr, tg, tb;
  if (w <= 0.0f) return 0.0f;
  ajustes_acento(&ar, &ag, &ab);
  tomDoSelo(&tr, &tg, &tb);
  gfx_cor((GfxRect){ x, y, w, BADGE_H }, 0.5f, ar, ag, ab, 0.20f * alfa);
  gfx_icone((GfxRect){ x + BADGE_PADX - 2.0f, y + (BADGE_H - REC_SELO_ICONE) * 0.5f,
                       REC_SELO_ICONE, REC_SELO_ICONE }, "aj_badge-check", tr, tg, tb, alfa);
  { TxtLinha l = txt_linha(TXT_CAPTION2, "Criador", (int)(tr * 255.0f), (int)(tg * 255.0f),
                           (int)(tb * 255.0f), 255);
    txt_desenhar_alpha(l, x + BADGE_PADX - 2.0f + REC_SELO_ICONE + 6.0f,
                       y + (BADGE_H - (float)l.h) * 0.5f, alfa); }
  return w;
}

void rec_avatar(GfxRect a, const char *url, const char *nome, const char *id,
                float alfa) {
  rec_avatar_estilo(a, url, nome, id, alfa, -1);
}

void rec_avatar_estilo(GfxRect a, const char *url, const char *nome, const char *id,
                       float alfa, int estilo) {
  GLuint foto = (url && url[0]) ? tex_obter_larg(url, a.w) : 0;
  // DARK SOCKET UNDERNEATH ALWAYS, as in perfilsel.c: while the photo has not arrived from the network, its place is a disc and
  // not a hole with the panel background showing through. A round hole reads as a defect.
  gfx_rect(a, 0, GFX_DISCO, 0, 0, 0, 0, 0.09f, 0.09f, 0.10f, alfa);
  if (foto) {
    gfx_tex_aspect_atual = tex_aspecto(url);
    gfx_rect(a, foto, GFX_AVATAR, 0, 0, 0, 0, 1, 1, 1, alfa);
    gfx_tex_aspect_atual = 0.0f;
    return;
  }
  { float cr, cg, cb;
    char ini[8];
    TxtLinha l;
    recCorDoId(id && id[0] ? id : nome, &cr, &cg, &cb);
    gfx_rect(a, 0, GFX_DISCO, 0, 0, 0, 0, cr, cg, cb, alfa);
    recInicial(nome, ini, sizeof ini);
    l = txt_linha(estilo >= 0 ? (TxtEstilo)estilo : a.w >= 48.0f ? TXT_CALLOUT : TXT_CAPTION2,
                  ini, 255, 255, 255, 255);
    txt_desenhar_alpha(l, a.x + (a.w - l.w) * 0.5f, a.y + (a.h - l.h) * 0.5f, alfa); }
}

float rec_selo_tipo(float x, float y, const char *tipo, int escuro, float alfa) {
  // "Série" and "Filme" ARE ALREADY TABLE KEYS, the same ones metaTexto uses on the Saved tab. Reusing them is what makes the Social
  // tab and the Saved tab say "Série" with the same word in any language.
  //
  // THE DRAWING IS THE SINGLE TABLE'S (badges.h, 21/09/2026): neutral over the panel, and the SOBRE_REALCE variant when the row is
  // focused: the light focus pill swallowed a white fill at 0.10, so `escuro` switches the style and not only the color.
  int serie = tipo && !strncmp(tipo, "series", 6);
  return badge_desenhar(x, y, serie ? "Série" : "Filme",
                        escuro ? BADGE_SOBRE_REALCE : BADGE_NEUTRO, alfa);
}

float rec_selo_imdb(float x, float y, int nota, int escuro, float alfa) {
  // THE MARK from the single table: yellow #F5C518 and black "IMDb" everywhere (home, Continue watching card, detail, here).
  // The decimal separator by language stays inside badge_imdb.
  return badge_imdb(x, y, nota, escuro, alfa);
}

// The card's title as CatItem, for the logo: the catalog item when the title is in it (addon/TMDB logo, hand-picked);
// otherwise a copy with only the metahub logo via IMDb, rebuilt when the card changes recommendation.
static const CatItem *cartaoLogoItem(void) {
  static CatItem ci;
  static long long deId = -1;
  static char deImdb[24];
  int i = cartaoItem.imdb[0] ? cat_indice_por_imdb(cartaoItem.imdb) : -1;
  const CatItem *c = i >= 0 ? cat_item(i) : NULL;
  if (c) return c;
  if (deId != cartaoItem.id || strcmp(deImdb, cartaoItem.imdb)) {
    deId = cartaoItem.id;
    snprintf(deImdb, sizeof deImdb, "%s", cartaoItem.imdb);
    memset(&ci, 0, sizeof ci);
    snprintf(ci.imdb, sizeof ci.imdb, "%s", cartaoItem.imdb);
    snprintf(ci.tipo, sizeof ci.tipo, "%s", cartaoItem.tipo);
    snprintf(ci.titulo, sizeof ci.titulo, "%s", cartaoItem.titulo);
    arte_metahub_preencher(&ci);
  }
  return &ci;
}

static void recomenda_desenharCorpo_(Uint32 agora);
// Almost-full-screen card: enlarged only if it still fits (escala.h).
void recomenda_desenhar(Uint32 agora) {
  ESCALA_SE_COUBER_INI(RC_W, RC_H);
  recomenda_desenharCorpo_(agora);
  ESCALA_SE_COUBER_FIM();
}
static void recomenda_desenharCorpo_(Uint32 agora) {
  float a, dy, x, y;
  char buf[320];
  (void)agora;
  if (cartaoEntrada < 0.002f) return;
  a = anim_suave(cartaoEntrada);
  dy = (1.0f - a) * 36.0f;

  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0,
          0.72f * cartaoEntrada);
  { GfxRect c = { RC_X, RC_Y + dy, RC_W, RC_H };
    gfx_vidro_ou_solido(c, 0.030f, GFX_VIDRO_DENS_MODAL, a, 0.075f, 0.078f, 0.088f, 0.98f); }
  gfx_recorte(RC_X, RC_Y + dy, RC_W, RC_H);

  { GfxRect p = { RC_X + RC_PAD, RC_Y + dy + (RC_H - RC_POSTER_H) * 0.5f,
                  RC_POSTER_W, RC_POSTER_H };
    // Poster requested by the width it is drawn at (RC_POSTER_W=220, cap 288): the single 640 decoded 2.4 MB per card poster.
    // See tests/artemenor.c.
    GLuint tex = cartaoItem.poster[0] ? tex_obter_larg(cartaoItem.poster, RC_POSTER_W) : 0;
    if (tex) {
      gfx_tex_aspect_atual = tex_aspecto(cartaoItem.poster);
      gfx_rect(p, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 0.06f, 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
    } else {
      gfx_cor(p, 0.06f, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
              NV_COR_ESQUELETO_B, a);
    } }

  x = RC_X + RC_PAD + RC_POSTER_W + 44.0f;
  y = RC_Y + dy + 66.0f;
  { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("RECOMENDAÇÃO DE UM AMIGO"),
                           150, 154, 165, 255);
    txt_desenhar_alpha(t, x, y, a * 0.92f); y += t.h + 14.0f; }
  // THE FACE OF THE SENDER NEXT TO THE NAME. It used to be just the name, and a name alone on a card that appears at startup
  // does not say who it is from until the person READS it: the photo says it before. Without a photo (Nuvio account) the disc
  // carries the initial, exactly as perfilsel.c does for a profile without a photo.
  { GfxRect av = { x, y + 2.0f, RC_AVATAR, RC_AVATAR };
    float tx2 = x + RC_AVATAR + RC_AVATAR_GAP;
    rec_avatar(av, cartaoItem.deAvatar, cartaoItem.deNome, cartaoItem.de, a);
    // The whole sentence in i18n: in English the name comes before the verb and after the object, and a sentence patched together
    // here would come out in the wrong order.
    snprintf(buf, sizeof buf, i18n("%s te recomendou"), cartaoItem.deNome);
    { TxtLinha t = txt_linha_corta(TXT_CALLOUT, buf, 200, 204, 214, 255,
                                   RC_W - (tx2 - RC_X) - RC_PAD);
      txt_desenhar_alpha(t, tx2, y + (RC_AVATAR - t.h) * 0.5f, a * 0.95f); }
    y += RC_AVATAR + 14.0f; }
  // THE TITLE LOGO in place of the name (logotitulo.h), in a reserved box: without a logo, the written name takes the same height
  // and the card does not jump.
  logotitulo_desenhar(cartaoLogoItem(), cartaoItem.titulo, TXT_TITULO2, x, y,
                      RC_LOGO_W, RC_LOGO_H, RC_W - (x - RC_X) - RC_PAD, a);
  y += RC_LOGO_H + 12.0f;
  { const char *frase = rec_frase(&cartaoItem);
    if (frase[0]) {
      snprintf(buf, sizeof buf, "\xe2\x80\x9c%s\xe2\x80\x9d", frase);
      y += txt_bloco(TXT_BODY, buf, 214, 218, 228, x, y,
                     RC_W - (x - RC_X) - RC_PAD, 38.0f, a * 0.96f, 2) + 16.0f;
    } }
  // FILM OR SERIES, THE SCORE AND WHEN, ON THE SAME LINE. These are the three things that get glanced at, and none of them deserves
  // a line of its own: together they cost the same 30 px that "2 h ago" alone used to cost.
  { float sx = x;
    sx += rec_selo_tipo(sx, y, cartaoItem.tipo, 0, a * 0.95f) + REC_SELO_GAP;
    { float w = rec_selo_imdb(sx, y, cartaoItem.nota, 0, a * 0.95f);
      if (w > 0.0f) sx += w + REC_SELO_GAP + 6.0f; }
    rec_quando_texto(buf, sizeof buf, cartaoItem.criado);
    if (buf[0]) {
      TxtLinha t = txt_linha(TXT_CAPTION, buf, 150, 154, 165, 255);
      txt_desenhar_alpha(t, sx, y + (REC_SELO_H - t.h) * 0.5f, a * 0.85f);
    } }

  y = RC_Y + dy + RC_H - 70.0f;
  { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("OK para abrir"), 200, 204, 214, 255);
    txt_desenhar_alpha(t, x, y, a * 0.9f); }
  { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("Voltar para depois"),
                           150, 154, 165, 255);
    txt_desenhar_alpha(t, RC_X + RC_W - RC_PAD - t.w, y, a * 0.85f); }
  gfx_sem_recorte();
}

void recomenda_abrir_sessao(void) {
  uint64_t sessao = perfis_sessao_geracao();
  if (!mtx) mtx = SDL_CreateMutex();
  limparEstado(0);
  recresp_abrir_sessao();
  SDL_LockMutex(mtx);
  recPerfil = perfis_ativo();
  recSessaoDona = 0;
  temPedido = 0; pedido[0] = 0; cartaoEntrada = 0.0f;
  fioSlugsTem = fioSlugsN = 0; fioSlugsMs = 0;
  pedidoAgora = 1; proximoMs = contatosMs = 0; recFalhas = 0;
  SDL_UnlockMutex(mtx);
  recomenda_iniciar();
  SDL_LockMutex(mtx);
  recSessaoDona = sessao;
  SDL_UnlockMutex(mtx);
}
