#include "homeestado.h"
#include "dados.h"
#include "sessao.h"
#include "perfis.h"
#include "ajustes.h"
#include "fileiras.h"
#include "colecoes.h"
#include "catordem.h"
#include "addons.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define HOMEESTADO_LEGADO "home-estado-v1.txt"
#define HOMEESTADO_MAX CAT_FIL_MAX
#define HOMEESTADO_BUF (CAT_FIL_MAX * 220 + 640)
#define HOMEESTADO_CTX 640

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static unsigned geracao, donoHash;
static int valido;
static char contexto[HOMEESTADO_CTX], caminho[64];
// The parts of the current context, so the log can say WHAT changed.
static HomeContexto partesAtuais;
static char chaves[CAT_FIL_MAX][192];
static int nChaves;

static unsigned hashBytes(unsigned h, const void *data, size_t n) {
  const unsigned char *p = (const unsigned char *)data;
  while (n--) h = (h ^ *p++) * 16777619u;
  return h;
}

static unsigned hashTexto(unsigned h, const char *s) {
  if (s) h = hashBytes(h, s, strlen(s));
  return (h ^ 0xffu) * 16777619u;
}

static unsigned hashDono(const char *usuario) {
  unsigned h = 2166136261u;
  return hashTexto(h, usuario ? usuario : "");
}

static void caminhoIdentidade(char *dst, size_t tam, unsigned dono, int perfil) {
  snprintf(dst, tam, "home-estado-%08x-p%d.txt", dono, perfil);
}

// THE SIGNATURE IS IN PARTS, and each part answers a different question.
//
// Up to 1.4.4 it was a single hash, and any change in it discarded the whole assembly in flight ("montagem descartada:
// conta/perfil/config mudou no meio") and refused the cache at the end. MEASURED in the field log of @rawldon (Tizen 6, 241
// collections): the account's home only appeared at 85 s instead of 49 s, and the second run's cache was also refused - the
// next startup began without a cache. The same line appears 115 times in almost everyone's logs.
//
// The separation that matters to whoever is assembling:
//   IDENTITY (owner, profile, language) and ADDONS (which bases are on)
//     change WHAT is fetched. Data fetched under the old identity must not go to the screen or to the new one's disk. It still discards.
//   STRUCTURE (home settings, fileiras.c, the account's order, collections) changes only
//     HOW what has already arrived is arranged. What was fetched stays valid:
//     it publishes and rebuilds without network (descoberta.c).
static unsigned hashAjustes(void) {
  unsigned h = 2166136261u;
  const char *fonte;
  h = hashBytes(h, &(int){fil_limite()}, sizeof(int));
  h = hashBytes(h, &(int){ajustes_cw_ligado()}, sizeof(int));
  h = hashBytes(h, &(int){ajustes_cw_estilo()}, sizeof(int));
  h = hashBytes(h, &(int){ajustes_posteres_deitados()}, sizeof(int));
  h = hashBytes(h, &(int){ajustes_rotulos_poster()}, sizeof(int));
  h = hashBytes(h, &(int){ajustes_titulos_cartaz()}, sizeof(int));   // Casa (2026-12-18): as posterLabels
  h = hashBytes(h, &(int){ajustes_hero_fonte()}, sizeof(int));
  fonte = fil_hero_fonte(); h = hashTexto(h, fonte);
  fonte = fil_hero_fonte2(); h = hashTexto(h, fonte);
  return h;
}

// The chosen list of addons is explicit configuration: including it allows catalogs to be incorporated when an addon is added, without following
// payload changes in the manifest of an addon already configured.
//
// `addons_ativo`, and NOT `addons_tem_catalogo`, which is what was here. The "has catalog" capability is LEARNED from the manifest, and whoever reads
// the manifest is the assembly itself: the account's list arrives with catalogo=1 (an optimistic guess, addons.c) and the stream-only addon becomes 0
// in the middle of the run. The signature changed because of the read the assembly had just done, and it discarded itself on startup of any account with a
// stream-only or subtitle-only addon (from reading the code; the field log does not separate this cause from the collections). On/off is the person's choice;
// capability is not.
static unsigned hashAddons(void) {
  unsigned h = 2166136261u;
  int i;
  h = hashBytes(h, &(int){addons_n()}, sizeof(int));
  for (i = 0; i < addons_n(); i++) {
    h = hashTexto(h, addons_base(i));
    h = hashBytes(h, &(int){addons_ativo(i)}, sizeof(int));
  }
  return h;
}

// fileiras.c is TWO things in the same table: the person's choice (hidden, shape, size, local order) and the REGISTRY of every key already seen, which the
// discovery (fil_registrar over all candidates) and the home (collection rows, fil_espelhar_ordem) rewrite on their own at every assembly. Hashing the raw table
// made the registry count as "config changed". In the same log the second assembly's cache was refused 0.9 s after "[home] 24 fileiras na tela" - which is when
// the home registers the collection rows. The link is from reading the code; it was not measured on the device.
//
// Without a local order, the position in the table is only a mirror of the home, so only the rows with a choice go in, and without order (a sum, which does not depend
// on position). With a local order the position IS the choice, and the whole table goes in sequence.
static unsigned hashFileiras(void) {
  unsigned h = 2166136261u, soma = 0;
  int i, n = fil_n(), ordem = fil_tem_ordem();
  h = hashBytes(h, &ordem, sizeof ordem);
  for (i = 0; i < n; i++) {
    const char *c = fil_chave(i);
    int oculta = fil_linha_oculta(i), tipo = fil_linha_tipo(i);
    int tam = fil_linha_tam(i), contaOculta = catordem_oculta(c, "");
    unsigned l;
    if (!ordem && !oculta && tipo == FIL_TIPO_AUTO && tam == FIL_TAM_PADRAO &&
        !contaOculta)
      continue;
    l = hashTexto(2166136261u, c);
    l = hashBytes(l, &oculta, sizeof oculta);
    l = hashBytes(l, &tipo, sizeof tipo);
    l = hashBytes(l, &tam, sizeof tam);
    l = hashBytes(l, &contaOculta, sizeof contaOculta);
    if (ordem) h = hashBytes(h, &l, sizeof l);
    else soma += l;
  }
  return hashBytes(h, &soma, sizeof soma);
}

static unsigned hashOrdemConta(void) {
  unsigned h = 2166136261u;
  int i;
  h = hashBytes(h, &(int){catordem_tem_ordem()}, sizeof(int));
  h = hashBytes(h, &(int){catordem_n()}, sizeof(int));
  for (i = 0; i < catordem_n(); i++) h = hashTexto(h, catordem_chave(i));
  h = hashBytes(h, &(int){catordem_tem_ocultar_nao_lancados()}, sizeof(int));
  h = hashBytes(h, &(int){catordem_ocultar_nao_lancados()}, sizeof(int));
  h = hashBytes(h, &(int){catordem_tem_ocultar_sublinhado()}, sizeof(int));
  h = hashBytes(h, &(int){catordem_ocultar_sublinhado()}, sizeof(int));
  return h;
}

// Collections define structural rows. Names and ids are part of the configuration; art URLs may update without creating another row. The hash
// is computed INSIDE colecoes.c, under the lock (#203): this code runs on the assembly thread, and reading col_folder(i)->sources here meant reading
// a block that the main loop's sync could free in the middle.
static unsigned hashColecoes(void) { return col_hash_estrutura(); }

void homeestado_contexto(HomeContexto *c) {
  const char *u = sessao_usuario();
  if (!c) return;
  // The hash only chooses the file name; the full identity in the content prevents accepting a snapshot from another account even on a hash collision.
  snprintf(c->identidade, sizeof c->identidade, "owner=%zu:%s|p=%d|l=%d",
           u ? strlen(u) : 0, u ? u : "", c->perfil = perfis_ativo(),
           ajustes_idioma());
  c->addons = hashAddons();
  c->ajustes = hashAjustes();
  c->fileiras = hashFileiras();
  c->ordemConta = hashOrdemConta();
  c->colecoes = hashColecoes();
}

int homeestado_mudancas(const HomeContexto *a, const HomeContexto *b) {
  int m = 0;
  if (!a || !b) return HOMEESTADO_MUDOU_IDENTIDADE;
  if (strcmp(a->identidade, b->identidade)) m |= HOMEESTADO_MUDOU_IDENTIDADE;
  if (a->addons != b->addons) m |= HOMEESTADO_MUDOU_ADDONS;
  if (a->ajustes != b->ajustes) m |= HOMEESTADO_MUDOU_AJUSTES;
  if (a->fileiras != b->fileiras) m |= HOMEESTADO_MUDOU_FILEIRAS;
  if (a->ordemConta != b->ordemConta) m |= HOMEESTADO_MUDOU_ORDEM_CONTA;
  if (a->colecoes != b->colecoes) m |= HOMEESTADO_MUDOU_COLECOES;
  return m;
}

const char *homeestado_mudancas_texto(int m, char *buf, unsigned tam) {
  static const struct { int bit; const char *nome; } partes[] = {
    { HOMEESTADO_MUDOU_IDENTIDADE,   "identidade" },
    { HOMEESTADO_MUDOU_ADDONS,       "addons" },
    { HOMEESTADO_MUDOU_AJUSTES,      "ajustes" },
    { HOMEESTADO_MUDOU_FILEIRAS,     "fileiras" },
    { HOMEESTADO_MUDOU_ORDEM_CONTA,  "ordem-da-conta" },
    { HOMEESTADO_MUDOU_COLECOES,     "colecoes" },
  };
  size_t k, usado = 0;
  if (!buf || !tam) return "";
  buf[0] = 0;
  for (k = 0; k < sizeof partes / sizeof partes[0]; k++) {
    int e;
    if (!(m & partes[k].bit)) continue;
    e = snprintf(buf + usado, tam - usado, "%s%s", usado ? "+" : "", partes[k].nome);
    if (e < 0 || (size_t)e >= tam - usado) break;
    usado += (size_t)e;
  }
  if (!buf[0]) snprintf(buf, tam, "nada");
  return buf;
}

// `snap=2` (#195): a snapshot written up to 1.6.2 could have lost a catalog's key when that catalog failed or came back empty on that run, and the assembly
// then only asked for the snapshot's key. Changing the text refuses those files ONCE; the first startup assembles without a snapshot and writes one in the new format.
static void contextoTexto(const HomeContexto *c, char *out, size_t tam) {
  snprintf(out, tam, "%s|snap=2|ad=%08x|cfg=%08x.%08x.%08x.%08x", c->identidade,
           c->addons, c->ajustes, c->fileiras, c->ordemConta, c->colecoes);
}

static void contextoAtual(char *out, size_t tam, unsigned *dono, int *perfil,
                          HomeContexto *partes) {
  HomeContexto c;
  homeestado_contexto(&c);
  contextoTexto(&c, out, tam);
  if (dono) *dono = hashDono(sessao_usuario());
  if (perfil) *perfil = c.perfil;
  if (partes) *partes = c;
}

static void carregarSnapshot(const char *atual, const char *arquivo) {
  char *blob = dados_ler(arquivo), *linha, *prox;
  valido = 0;
  nChaves = 0;
  if (!blob) return;
  linha = blob;
  prox = strchr(linha, '\n');
  if (prox) *prox++ = 0;
  if (!strncmp(linha, "ctx\t", 4) && !strcmp(linha + 4, atual)) {
    valido = 1;
    while (prox && *prox && nChaves < HOMEESTADO_MAX) {
      char *fim = strchr(prox, '\n');
      char chave[192];
      int n;
      if (fim) *fim = 0;
      if (!strncmp(prox, "row\t", 4)) {
        n = (int)strcspn(prox + 4, "\t\r\n");
        if (n > 0 && n < (int)sizeof chave) {
          memcpy(chave, prox + 4, (size_t)n); chave[n] = 0;
          snprintf(chaves[nChaves++], sizeof chaves[0], "%s", chave);
        }
      }
      if (!fim) break;
      prox = fim + 1;
    }
  }
  free(blob);
}

void homeestado_iniciar(void) {
  char atual[HOMEESTADO_CTX], arquivo[64];
  unsigned dono;
  int perfil;
  HomeContexto partes;
  contextoAtual(atual, sizeof atual, &dono, &perfil, &partes);
  caminhoIdentidade(arquivo, sizeof arquivo, dono, perfil);
  pthread_mutex_lock(&trava);
  partesAtuais = partes;
  snprintf(contexto, sizeof contexto, "%s", atual);
  snprintf(caminho, sizeof caminho, "%s", arquivo);
  donoHash = dono;
  carregarSnapshot(atual, arquivo);
  geracao++;
  pthread_mutex_unlock(&trava);
}

unsigned homeestado_geracao(void) {
  char atual[HOMEESTADO_CTX], arquivo[64];
  unsigned dono;
  int perfil, trocou, mudou = 0;
  unsigned g;
  HomeContexto partes;
  contextoAtual(atual, sizeof atual, &dono, &perfil, &partes);
  caminhoIdentidade(arquivo, sizeof arquivo, dono, perfil);
  pthread_mutex_lock(&trava);
  trocou = strcmp(atual, contexto) != 0;
  if (trocou) {
    mudou = homeestado_mudancas(&partesAtuais, &partes);
    partesAtuais = partes;
    snprintf(contexto, sizeof contexto, "%s", atual);
    snprintf(caminho, sizeof caminho, "%s", arquivo);
    donoHash = dono;
    // This process may still hold CatItems from the previous owner/profile.
    // A persisted snapshot for the destination is useful after a fresh app
    // start (homeestado_iniciar), but cannot attest that the live catalogue
    // has already switched to that identity. Keep runtime state invalid until
    // the new generation publishes and saves its own rows.
    valido = 0; nChaves = 0;
    geracao++;
  }
  g = geracao;
  pthread_mutex_unlock(&trava);
  // WHAT CHANGED, by name. Without this the field log only had the effect ("montagem descartada") and never the cause - and it took reading code to guess that it was the
  // collections arriving and the row registry.
  if (trocou) {
    char txt[96];
    printf("[homeestado] contexto mudou (%s): geracao %u\n",
           homeestado_mudancas_texto(mudou, txt, sizeof txt), g);
    fflush(stdout);
  }
  return g;
}

int homeestado_contexto_valido(void) {
  int r;
  pthread_mutex_lock(&trava); r = valido; pthread_mutex_unlock(&trava);
  return r;
}

int homeestado_tem_fileira(const char *chave) {
  int i, r = 0;
  if (!chave || !chave[0]) return 0;
  pthread_mutex_lock(&trava);
  if (valido)
    for (i = 0; i < nChaves; i++) if (!strcmp(chaves[i], chave)) { r = 1; break; }
  pthread_mutex_unlock(&trava);
  return r;
}

int homeestado_ordem_fileira(const char *chave) {
  int i, r = -1;
  if (!chave || !chave[0]) return -1;
  pthread_mutex_lock(&trava);
  if (valido)
    for (i = 0; i < nChaves; i++) if (!strcmp(chaves[i], chave)) { r = i; break; }
  pthread_mutex_unlock(&trava);
  return r;
}

int homeestado_quantidade_fileiras(void) {
  int n;
  pthread_mutex_lock(&trava); n = valido ? nChaves : 0; pthread_mutex_unlock(&trava);
  return n;
}

int homeestado_salvar_se_geracao(const CatFileira *fils, int n, unsigned esperada) {
  char atual[HOMEESTADO_CTX], arquivo[64], buf[HOMEESTADO_BUF];
  char novas[HOMEESTADO_MAX][192];
  unsigned dono;
  int perfil, i, j, novoN = 0;
  size_t used = 0;
  contextoAtual(atual, sizeof atual, &dono, &perfil, NULL);
  caminhoIdentidade(arquivo, sizeof arquivo, dono, perfil);
  if (!fils || n < 0 || n > HOMEESTADO_MAX) return 0;
  // Reconcile account/profile/config first. A publisher started under an old
  // context must not make that context current again while saving its snapshot.
  (void)homeestado_geracao();
  pthread_mutex_lock(&trava);
  if (geracao != esperada || strcmp(atual, contexto) || strcmp(arquivo, caminho)) {
    pthread_mutex_unlock(&trava); return 0;
  }
  for (i = 0; i < n; i++) {
    if (!fils[i].chave[0]) continue;
    for (j = 0; j < novoN; j++) if (!strcmp(novas[j], fils[i].chave)) break;
    if (j == novoN) snprintf(novas[novoN++], sizeof novas[0], "%s", fils[i].chave);
  }
  used = (size_t)snprintf(buf, sizeof buf, "ctx\t%s\n", atual);
  for (i = 0; i < novoN && used < sizeof buf; i++) {
    int escrito = snprintf(buf + used, sizeof buf - used, "row\t%s\n", novas[i]);
    if (escrito < 0 || (size_t)escrito >= sizeof buf - used) break;
    used += (size_t)escrito;
  }
  // The structure accepted in memory/disk only advances when the whole snapshot has been written. A storage failure keeps the last good configuration.
  if (used < sizeof buf && dados_gravar(arquivo, buf)) {
    nChaves = novoN;
    memcpy(chaves, novas, sizeof novas);
    valido = 1;
    pthread_mutex_unlock(&trava);
    return 1;
  }
  pthread_mutex_unlock(&trava);
  return 0;
}

void homeestado_salvar(const CatFileira *fils, int n) {
  (void)homeestado_salvar_se_geracao(fils, n, homeestado_geracao());
}

int homeestado_identidade_geracao(unsigned esperada, char *dono, unsigned tamDono,
                                  int *perfil) {
  char atual[HOMEESTADO_CTX], arquivo[64]; unsigned hash; int p, ok;
  contextoAtual(atual, sizeof atual, &hash, &p, NULL);
  caminhoIdentidade(arquivo, sizeof arquivo, hash, p);
  (void)homeestado_geracao();
  pthread_mutex_lock(&trava);
  ok = geracao == esperada && !strcmp(atual, contexto) && !strcmp(arquivo, caminho);
  if (ok && dono && tamDono) snprintf(dono, tamDono, "%s", sessao_usuario() ? sessao_usuario() : "");
  if (ok && perfil) *perfil = p;
  pthread_mutex_unlock(&trava);
  return ok;
}

void homeestado_esquecer(void) {
  unsigned dono;
  int p;
  pthread_mutex_lock(&trava);
  dono = donoHash;
  for (p = 1; p <= CONTA_PERFIL_MAX; p++) {
    char arquivo[64];
    caminhoIdentidade(arquivo, sizeof arquivo, dono, p);
    dados_apagar(arquivo);
  }
  dados_apagar(HOMEESTADO_LEGADO);
  valido = 0; nChaves = 0; geracao++;
  pthread_mutex_unlock(&trava);
}
