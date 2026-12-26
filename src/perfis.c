void servidores_perfil_trocou(void);   // servidores.c: cancel in-flight work, load this profile
#include "perfis.h"
#include "sessao.h"
#include "nuvem.h"
#include "dados.h"
#include "fileiras.h"   /* fil_definir_perfil: a escolha de fileiras e por perfil */
// fontepref_definir_perfil DECLARED BY HAND, not by #include: fontepref.h
// pulls in streams.h, which pulls in SDL, and tests/perfilsel.sh compiles perfis.c ALONE
// (with js.c and jsw.c) precisely to prove that the profile rule does not depend
// on SDL or on the network. An include here would break that test without anything on this
// screen having changed. The remembered font is per profile for the same reason the rows are: see fontepref.h.
void fontepref_definir_perfil(int perfil);
// Mesma razao: a legenda escolhida a mao (legmemoria.h, 2.0.3) e por perfil.
void legmem_definir_perfil(int perfil);
void audiomem_definir_perfil(int perfil);
// Same reason (arteescolha.h does not pull in SDL, but it follows the same pattern).
void arteesc_definir_perfil(int perfil);
// Mesma razao: ajustes.h puxa SDL. O ajuste "Usar os addons do perfil
// principal" (Ajustes > Conta), ver perfis_ativo_addons.
int ajustes_addons_do_principal(void);
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <stdatomic.h>

static _Atomic uint64_t sessaoGeracao = 1;
static pthread_mutex_t sessaoTrava;
static pthread_once_t sessaoUmaVez = PTHREAD_ONCE_INIT;
static void (*sessaoAntes)(void);
static void sessaoTravaIniciar(void) {
  pthread_mutexattr_t attr;
  pthread_mutexattr_init(&attr);
  pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&sessaoTrava, &attr);
  pthread_mutexattr_destroy(&attr);
}
uint64_t perfis_sessao_geracao(void) {
  return atomic_load_explicit(&sessaoGeracao, memory_order_acquire);
}
int perfis_sessao_atual(uint64_t geracao) { return geracao == perfis_sessao_geracao(); }
int perfis_sessao_travar(uint64_t geracao) {
  pthread_once(&sessaoUmaVez, sessaoTravaIniciar);
  pthread_mutex_lock(&sessaoTrava);
  if (perfis_sessao_atual(geracao)) return 1;
  pthread_mutex_unlock(&sessaoTrava);
  return 0;
}
void perfis_sessao_destravar(void) { pthread_mutex_unlock(&sessaoTrava); }
void perfis_ao_abrir_sessao(void (*antes)(void)) { sessaoAntes = antes; }
static void sessaoAvancar(void) {
  uint64_t g = atomic_fetch_add_explicit(&sessaoGeracao, 1, memory_order_acq_rel) + 1;
  if (!g) atomic_fetch_add_explicit(&sessaoGeracao, 1, memory_order_acq_rel);
}
void perfis_invalidar_sessao(void) {
  pthread_once(&sessaoUmaVez, sessaoTravaIniciar);
  pthread_mutex_lock(&sessaoTrava);
  sessaoAvancar();
  pthread_mutex_unlock(&sessaoTrava);
}

#define ARQ_ATIVO "perfil.txt"
#define ARQ_LISTA "perfis.txt"

static ContaPerfil lista[CONTA_PERFIL_MAX];
static int n;
static char dono[64];
static atomic_int ativo = ATOMIC_VAR_INIT(1);
// CHOSEN IS PER SESSION, RECORDED IS PER DISK: the difference between the two is the
// whole behavior change of this screen.
//
// Before, only `escolhido` existed, and perfis_carregar_ativo() set it when reading
// perfil.txt: the screen appeared ONCE PER INSTALLATION and never again. On a living-room
// TV that means whoever turns the device on silently inherits the profile of whoever turned it off, and since
// `p_profile_id` goes in almost every RPC, the app starts WRITING progress to the other person's
// profile without ever asking.
//
// Now `escolhido` resets at every launch (the question is asked once per session) and
// `gravado` records that a response from yesterday exists, which is what lets
// Back dismiss the screen without choosing anything, and what makes the cursor start on the right
// profile.
static int escolhido;      // 1 after the user decided in THIS session
static int gravado;        // 1 when perfil.txt existed at launch
// Casa (2026-12-14): from Nuvio Legacy 2.0.9 (Namer03, GPL-3.0). Opt-in of this TV: start on the saved profile.
static int lembrarUltimo;
void perfis_lembrar_ultimo_configurar(int ligado) { lembrarUltimo = ligado != 0; }

// Existing isolated fixtures omit sessao.c. A complete app always captures
// both fields locally, without refreshing or doing HTTP on the UI thread.
#if defined(__APPLE__) && (defined(__GNUC__) || defined(__clang__))
// This producer must keep its epoch definitions strong. Import only the two
// optional session helpers; Mach-O needs weak_import for an absent provider.
extern int sessao_identidade_local_copiar(char *, size_t, char *, size_t) __attribute__((weak_import));
extern void sessao_token_recusado(const char *) __attribute__((weak_import));
#elif defined(__GNUC__) || defined(__clang__)
#pragma weak sessao_identidade_local_copiar
#pragma weak sessao_token_recusado
#endif
typedef struct {
  uint64_t sessao;
  char usuario[80], jwt[3000];
  int legado;
} PedidoPerfis;
static int pedidoPerfisAtual(const PedidoPerfis *p) {
  return perfis_sessao_atual(p->sessao) && !strcmp(p->usuario, sessao_usuario());
}
static char *rpcPerfis(PedidoPerfis *p, const char *funcao, int *st) {
  char *r;
  int status = 0;
  if (st) *st = 0;
  if (!pedidoPerfisAtual(p) || (!p->legado && !p->jwt[0])) return NULL;
  r = p->legado ? sessao_rpc(funcao, "{}", &status)
                : nuvem_rpc_com(funcao, "{}", p->jwt, &status);
  if (!p->legado && status == 401 && pedidoPerfisAtual(p) &&
      sessao_identidade_local_copiar && sessao_token_recusado) {
    char usuario[80], jwt[3000];
    sessao_token_recusado(p->jwt);
    if (sessao_identidade_local_copiar(usuario, sizeof usuario, jwt, sizeof jwt) &&
        !strcmp(usuario, p->usuario) && pedidoPerfisAtual(p)) {
      snprintf(p->jwt, sizeof p->jwt, "%s", jwt);
      free(r); r = nuvem_rpc_com(funcao, "{}", p->jwt, &status);
    }
    memset(jwt, 0, sizeof jwt);
  }
  if (!pedidoPerfisAtual(p)) { free(r); return NULL; }
  if (st) *st = status;
  return r;
}
static void lerDono(PedidoPerfis *pedido, char destino[64]) {
  char *r;
  int st = 0;
  if (destino[0]) return;
  r = rpcPerfis(pedido, "get_sync_owner", &st);
  if (r && st >= 200 && st < 300) {
    // get_sync_owner returns a JSON string, rather than an object.
    const char *a = strchr(r, '"');
    const char *b = a ? strchr(a + 1, '"') : NULL;
    if (a && b && b > a + 1 && (size_t)(b - a - 1) < 64) {
      memcpy(destino, a + 1, (size_t)(b - a - 1));
      destino[b - a - 1] = 0;
    }
  }
  free(r);
  if (!destino[0]) {
    // The fallback belongs to the request that failed, never the current login.
    snprintf(destino, 64, "%.63s", pedido->usuario);
    printf("[perfis] get_sync_owner nao respondeu; usando o sub do token\n");
  }
}

// --- DISK CACHE OF THE LIST -------------------------------------------------
//
// One line per profile, fields separated by TAB:
//
//   indice \t temPin \t primario \t usaAddons \t corHex \t nome \t avatar \t fundo
//
// The line format is not JSON on purpose: it is the same style as perfil.txt and
// progresso.txt, it does not need the JSON reader on the launch path, and a file truncated
// halfway costs ONE line, not the whole file.
//
// TAB is the separator because none of the fields can contain it: the write replaces
// tab and line break with a space before writing. Without that, a profile name with a tab
// inside would shift all the following fields.
static void limpo(char *dst, size_t tam, const char *src) {
  size_t i = 0;
  if (!tam) return;
  for (; src && src[i] && i + 1 < tam; i++)
    dst[i] = (src[i] == '\t' || src[i] == '\n' || src[i] == '\r') ? ' ' : src[i];
  dst[i] = 0;
}

static void gravarCache(void) {
  // 8 perfis x (2 URLs de 300 + nome + cor + quatro numeros) cabe com folga.
  char buf[8192];
  size_t p = 0;
  int i;
  if (n <= 0) return;
  for (i = 0; i < n && p < sizeof buf; i++) {
    char nome[64], av[300], fu[300], cor[10];
    limpo(nome, sizeof nome, lista[i].nome);
    limpo(av, sizeof av, lista[i].avatarUrl);
    limpo(fu, sizeof fu, lista[i].fundoUrl);
    limpo(cor, sizeof cor, lista[i].corHex);
    p += (size_t)snprintf(buf + p, sizeof buf - p, "%d\t%d\t%d\t%d\t%s\t%s\t%s\t%s\n",
                          lista[i].indice, lista[i].temPin, lista[i].primario,
                          lista[i].usaAddonsDoPrimario, cor, nome, av, fu);
  }
  if (p >= sizeof buf) return;   // do not write a truncated file
  dados_gravar(ARQ_LISTA, buf);
}

// Reads a field up to the next TAB or end of line and advances `*p`.
static void campo(const char **p, char *dst, size_t tam) {
  const char *s = *p;
  size_t i = 0;
  while (*s && *s != '\t' && *s != '\n') {
    if (i + 1 < tam) dst[i++] = *s;
    s++;
  }
  if (tam) dst[i] = 0;
  if (*s == '\t') s++;
  *p = s;
}

static void lerCache(void) {
  char *b = dados_ler(ARQ_LISTA);
  const char *p;
  int novos = 0;
  if (!b) return;
  memset(lista, 0, sizeof lista);
  for (p = b; *p && novos < CONTA_PERFIL_MAX; ) {
    char num[16];
    ContaPerfil *d = &lista[novos];
    campo(&p, num, sizeof num); d->indice = atoi(num);
    campo(&p, num, sizeof num); d->temPin = atoi(num);
    campo(&p, num, sizeof num); d->primario = atoi(num);
    campo(&p, num, sizeof num); d->usaAddonsDoPrimario = atoi(num);
    campo(&p, d->corHex, sizeof d->corHex);
    campo(&p, d->nome, sizeof d->nome);
    campo(&p, d->avatarUrl, sizeof d->avatarUrl);
    campo(&p, d->fundoUrl, sizeof d->fundoUrl);
    while (*p == '\n' || *p == '\r') p++;
    // A line without an index is garbage (file from another version, interrupted write):
    // skipping one line is better than giving up on the whole file.
    if (d->indice > 0) novos++;
    else memset(d, 0, sizeof *d);
  }
  free(b);
  if (novos > 0) {
    n = novos;
    printf("[perfis] %d perfil(is) do cache: a tela de escolha ja pode abrir\n", n);
  }
}

// --- CATALOG OF OFFICIAL AVATARS -------------------------------------------
//
// get_avatar_catalog returns 42 rows with `id` and `storage_path`
// ("avatar_lalo" -> "animals/bram-v1.png"), and the public image lives at
// <url>/storage/v1/object/public/avatars/<storage_path>. MEASURED: the RPC answers
// with the ANONYMOUS key, without a user token, so the catalog is the same for everyone and there is
// nothing to authorize.
//
// Fetched ONCE per session and kept whole: it is about 4 KB of JSON, and asking per profile would make
// the same call up to eight times at launch.
#define AV_MAX 64
typedef struct { char id[64], caminho[128]; } AvatarCat;
static AvatarCat avCat[AV_MAX];
static int nAvCat, avCatTentado;

static void avatarCatalogoCarregar(void) {
  char *r;
  int st = 0;
  const char *p;
  if (avCatTentado) return;
  avCatTentado = 1;
  r = nuvem_rpc_com("get_avatar_catalog", "{}", NULL, &st);
  if (!r || st < 200 || st >= 300) {
    if (st) printf("[perfis] catalogo de avatares: HTTP %d\n", st);
    free(r);
    return;
  }
  for (p = js_raiz_array(r); p && nAvCat < AV_MAX; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    AvatarCat *a = &avCat[nAvCat];
    a->id[0] = a->caminho[0] = 0;
    js_texto(p, f, "id", a->id, sizeof a->id);
    js_texto(p, f, "storage_path", a->caminho, sizeof a->caminho);
    if (a->id[0] && a->caminho[0]) nAvCat++;
  }
  free(r);
  printf("[perfis] %d avatares oficiais no catalogo\n", nAvCat);
  fflush(stdout);
}

// Builds the public URL of the avatar `id`. Returns 1 when found.
static int avatarOficial(const char *id, char *dst, size_t tam) {
  int i;
  if (!id || !id[0] || !dst || !tam) return 0;
  avatarCatalogoCarregar();
  for (i = 0; i < nAvCat; i++) {
    if (strcmp(avCat[i].id, id)) continue;
    snprintf(dst, tam, "%s/storage/v1/object/public/avatars/%s",
             nuvem_url(), avCat[i].caminho);
    return 1;
  }
  return 0;
}

static int puxarPerfis(PedidoPerfis *pedido) {
  char *r;
  int st = 0;
  const char *p;
  ContaPerfil tmp[CONTA_PERFIL_MAX];
  char novoDono[64];
  int novos, publicarCache = 0;
  if (!perfis_sessao_travar(pedido->sessao)) return 0;
  if (!pedidoPerfisAtual(pedido)) { perfis_sessao_destravar(); return 0; }
  memcpy(tmp, lista, sizeof tmp); novos = n;
  snprintf(novoDono, sizeof novoDono, "%s", dono);
  perfis_sessao_destravar();

  lerDono(pedido, novoDono);
  r = rpcPerfis(pedido, "sync_pull_profiles", &st);
  if (!r || st < 200 || st >= 300) { free(r); goto publicar; }

  // An empty list does NOT erase what is already in memory: it is the same rule the
  // web app applies on every surface. An empty response can mean a wrong profile, a badly handled 401
  // or a server that is down, and none of those means "the user deleted the profiles".
  { int recebidos = 0;
    ContaPerfil recebida[CONTA_PERFIL_MAX];
    memset(recebida, 0, sizeof recebida);
    for (p = js_raiz_array(r); p && recebidos < CONTA_PERFIL_MAX; p = js_prox(js_fim(p))) {
      const char *f = js_fim(p);
      double idx = js_num(p, f, "profile_index", 0);
      if (idx <= 0) idx = js_num(p, f, "id", 0);
      if (idx <= 0) continue;
      recebida[recebidos].indice = (int)idx;
      // "ContaPerfil %d" stayed here when the Perfil struct became ContaPerfil
      // to avoid a collision with the legacy trakt.h. The type changed its name; what the
      // user reads did not.
      if (!js_texto(p, f, "name", recebida[recebidos].nome, sizeof recebida[recebidos].nome))
        snprintf(recebida[recebidos].nome, sizeof recebida[recebidos].nome, "Perfil %d", (int)idx);
      js_texto(p, f, "avatar_url", recebida[recebidos].avatarUrl, sizeof recebida[recebidos].avatarUrl);
      // THE OFFICIAL AVATAR COMES BY ID, not by URL. `avatar_url` is only
      // filled for a photo the person uploaded; whoever picks one of the Nuvio avatars stores
      // `avatar_id` ("avatar_lalo") and the image comes from the catalog. See avatarOficial: it is an RPC,
      // get_avatar_catalog, and not the `avatars` table. It was by looking at the table that an old measurement
      // concluded there was no way to resolve the id, and the profiles all ended up with the initial in a
      // colored circle.
      if (!recebida[recebidos].avatarUrl[0]) {
        char aid[64] = "";
        if (js_texto(p, f, "avatar_id", aid, sizeof aid) && aid[0] &&
            !avatarOficial(aid, recebida[recebidos].avatarUrl, sizeof recebida[recebidos].avatarUrl))
          // The profile ASKS for an avatar that the catalog does not have. Without this line the
          // circle falls back to the initial and nothing says why, indistinguishable from a
          // profile that never chose any avatar.
          printf("[perfis] avatar \"%s\" nao esta no catalogo\n", aid);
      }
      js_texto(p, f, "profile_background_url", recebida[recebidos].fundoUrl,
               sizeof recebida[recebidos].fundoUrl);
      if (!js_texto(p, f, "avatar_color_hex", recebida[recebidos].corHex, sizeof recebida[recebidos].corHex))
        snprintf(recebida[recebidos].corHex, sizeof recebida[recebidos].corHex, "#1E88E5");
      { char b[16];
        // Without the field, profile 1 is the primary one: the same rule as the web app.
        recebida[recebidos].primario = js_bruto(p, f, "is_primary", b, sizeof b)
                              ? (strcmp(b, "true") == 0) : ((int)idx == 1); }
      { char b[16];
        // `uses_primary_addons`, NOT `uses_primary_plugins`. They are TWO different columns on the
        // server, and this field decides which profile the ADDONS list comes from; the plugins one does not exist here. Report from Mane155 who caught
        // this: his profile 2 showed "0 addons" on native and 3 on the web app.
        // With uses_primary_addons=true and uses_primary_plugins=false, the web resolved to
        // profile 1 (and found the 3) while native asked for profile 2, which has no row at all in the `addons` table:
        // empty response, no error, and the settings screen saying zero.
        // The old name stays as a fallback: a row written by a version that only knew that column
        // keeps being read.
        recebida[recebidos].usaAddonsDoPrimario =
          js_bruto(p, f, "uses_primary_addons", b, sizeof b)
          ? (strcmp(b, "true") == 0)
          : (js_bruto(p, f, "uses_primary_plugins", b, sizeof b)
             ? (strcmp(b, "true") == 0) : 0); }
      recebidos++;
    }
    if (recebidos > 0) {
      // Casa (2026-12-18): the new list arrives without PINs (they come from the locks call below). If that call
      // failed, a PIN-protected profile (the parents' one) was published and cached as open until the next good
      // cycle. Each profile keeps its previous lock until the locks call answers.
      for (int i = 0; i < recebidos; i++)
        for (int k = 0; k < novos; k++)
          if (tmp[k].indice == recebida[i].indice) { recebida[i].temPin = tmp[k].temPin; break; }
      memcpy(tmp, recebida, sizeof tmp); novos = recebidos;
    }
  }
  free(r);

  // Locks: a profile with a PIN cannot be opened just by being in the list.
  r = rpcPerfis(pedido, "sync_pull_profile_locks", &st);
  if (r && st >= 200 && st < 300) {
    for (p = js_raiz_array(r); p; p = js_prox(js_fim(p))) {
      const char *f = js_fim(p);
      int idx = (int)js_num(p, f, "profile_id", 0);
      char b[16];
      int i, travado;
      if (!idx) idx = (int)js_num(p, f, "profile_index", 0);
      // MEASURED: this RPC returns ONE ROW PER PROFILE, with `pin_enabled` false
      // when there is no PIN; it is not a list of only the locked ones. Marking every profile that shows up here as locked
      // locked ALL of them, and since none had a PIN no typing would be accepted: nobody
      // could get into their own account.
      travado = js_bruto(p, f, "pin_enabled", b, sizeof b)
                ? (strcmp(b, "true") == 0) : 0;
      for (i = 0; i < novos; i++)
        if (tmp[i].indice == idx) tmp[i].temPin = travado;
    }
  }
  free(r);

  publicarCache = 1;
publicar:
  if (!perfis_sessao_travar(pedido->sessao)) return 0;
  if (!pedidoPerfisAtual(pedido)) { perfis_sessao_destravar(); return 0; }
  // Casa (2026-12-18): the UI thread reads lista/n without the lock. Every sync cycle pulled
  // the same list and rewrote it, so a frame could draw a half-copied name; copy only on change.
  if (n != novos || memcmp(lista, tmp, sizeof lista)) { memcpy(lista, tmp, sizeof lista); n = novos; }
  snprintf(dono, sizeof dono, "%s", novoDono);
  if (publicarCache) gravarCache();
  printf("[perfis] %d perfil(is), dono=%s, ativo=%d\n", n, dono, ativo);
  int quantidade = n;
  perfis_sessao_destravar();
  return quantidade;
}

int perfis_puxar_sessao(uint64_t sessao, const char *usuario, const char *jwt) {
  PedidoPerfis pedido = { .sessao = sessao };
  if (!usuario || !*usuario || !jwt || !*jwt ||
      strlen(usuario) >= sizeof pedido.usuario || strlen(jwt) >= sizeof pedido.jwt) return 0;
  snprintf(pedido.usuario, sizeof pedido.usuario, "%s", usuario);
  snprintf(pedido.jwt, sizeof pedido.jwt, "%s", jwt);
  int quantidade = puxarPerfis(&pedido);
  memset(pedido.jwt, 0, sizeof pedido.jwt);
  return quantidade;
}
int perfis_puxar(void) {
  PedidoPerfis pedido = { .sessao = perfis_sessao_geracao() };
  if (sessao_identidade_local_copiar) {
    if (!sessao_identidade_local_copiar(pedido.usuario, sizeof pedido.usuario,
                                      pedido.jwt, sizeof pedido.jwt)) return 0;
  } else {
    // Fixtures that omit sessao.c provide their original synchronous RPC fake.
    pedido.legado = 1;
    snprintf(pedido.usuario, sizeof pedido.usuario, "%s", sessao_usuario());
  }
  int quantidade = puxarPerfis(&pedido);
  memset(pedido.jwt, 0, sizeof pedido.jwt);
  return quantidade;
}

#ifdef AJUSTES_TESTE
// Settings screenshots: a list of fake profiles, without account or network.
void perfis_teste_definir(const char *const *nomes, const int *pin, int quantos, int ativo_) {
  int i;
  n = quantos > CONTA_PERFIL_MAX ? CONTA_PERFIL_MAX : quantos;
  memset(lista, 0, sizeof lista);
  for (i = 0; i < n; i++) {
    lista[i].indice = i + 1;
    snprintf(lista[i].nome, sizeof lista[i].nome, "%s", nomes[i]);
    lista[i].primario = i == 0;
    lista[i].temPin = pin ? pin[i] : 0;
  }
  ativo = ativo_;
}
#endif
int           perfis_n(void)         { return n; }
const ContaPerfil *perfis_item(int i)     { return (i >= 0 && i < n) ? &lista[i] : NULL; }

const ContaPerfil *perfis_item_ativo(void) {
  int i;
  for (i = 0; i < n; i++) if (lista[i].indice == ativo) return &lista[i];
  return NULL;
}
const char   *perfis_dono(void)      { return dono; }
int           perfis_ativo(void)     { int p = atomic_load_explicit(&ativo, memory_order_acquire); return p > 0 ? p : 1; }
int           perfis_principal(void) {
  int i;
  for (i = 0; i < n; i++) if (lista[i].primario) return lista[i].indice;
  return 1;
}

// Add-ons are NOT per profile when the profile says it inherits the primary's.
//
// MEASURED in the web app (js/data/local/pluginStore.js:26):
//   return profile?.usesPrimaryPlugins && normalized !== "1" ? "1" : normalized;
// The native app ignored that and always asked for profile_id=<index>, so a profile with the flag
// came back with ZERO add-ons: the report "profiles do not sync the add-ons". Profile 1 is never
// redirected: it IS the origin.
//
// The LOCAL SETTING "Use the primary profile's add-ons" (default ON) adds to the account
// flag, it does not replace it. Without the field on the server the flag stayed 0 and profile 2 opened with no
// add-on at all; with the setting on it reads the primary's anyway. When off, only what the account says
// applies: `uses_primary_addons=true` is still respected, because the person set it in the web app,
// and a setting on this TV must not undo the account's choice.
int perfis_ativo_addons(void) {
  const ContaPerfil *p = perfis_item_ativo();
  int a = perfis_ativo();
  if (a == 1) return 1;
  return ((p && p->usaAddonsDoPrimario) || ajustes_addons_do_principal()) ? 1 : a;
}

void perfis_carregar_ativo(void) {
  char *b = dados_ler(ARQ_ATIVO);
  if (b) {
    int v = atoi(b);
    // `gravado`, NOT `escolhido`: reading the file proves that someone chose yesterday, not that
    // whoever is in front of the TV now is the same person.
    if (v > 0) { ativo = v; gravado = 1; }
    free(b);
  }
  // The row choice follows the profile from launch, otherwise the home of profile 1 is built
  // with profile 2's file until the first switch.
  fil_definir_perfil(ativo);
  // THE REMEMBERED FONT FOLLOWS THE PROFILE from launch, for the same reason as the rows:
  // without this, profile 2 would resume on the dubbed font that profile 1
  // chose, until the first switch.
  fontepref_definir_perfil(ativo);
  legmem_definir_perfil(ativo);
  audiomem_definir_perfil(ativo);
  arteesc_definir_perfil(ativo);
  lerCache();
}

// plugins.h pulls in streams.h (SDL); perfis.c compiles without SDL in the tests.
void plugins_perfil_mudou(void);

void perfis_definir_ativo(int indice) {
  char linha[32];
  if (indice <= 0) return;
  if (sessaoAntes) sessaoAntes();
  pthread_once(&sessaoUmaVez, sessaoTravaIniciar);
  pthread_mutex_lock(&sessaoTrava);
  sessaoAvancar();
  atomic_store_explicit(&ativo, indice, memory_order_release);
  pthread_mutex_unlock(&sessaoTrava);
  fil_definir_perfil(indice);
  fontepref_definir_perfil(indice);
  legmem_definir_perfil(indice);
  audiomem_definir_perfil(indice);
  arteesc_definir_perfil(indice);
  // The plugin state belongs to the account+profile: switching advances the generation, cuts the
  // scrapers in flight, and rereads the on/off setting and the repositories of the new profile.
  plugins_perfil_mudou();
  // Personal servers are per profile: drop the previous profile's in-flight
  // requests and load this profile's connection (jellyfin.h).
  servidores_perfil_trocou();
  escolhido = 1;
  gravado = 1;
  snprintf(linha, sizeof linha, "%d\n", indice);
  dados_gravar(ARQ_ATIVO, linha);
  printf("[perfis] perfil ativo: %d\n", indice);
}

void perfis_manter_ativo(void) { escolhido = 1; }

int perfis_sem_escolha(void) {
  if (n <= 0) return 1;
  if (n == 1) return !lista[0].temPin &&
      !(lembrarUltimo && gravado && !perfis_item_ativo());
  return 0;
}

int perfis_precisa_escolher(void) {
  // Casa (2026-12-14): the session stays unconfirmed, so a later list from the server that removes or locks the
  // saved profile still opens the chooser. "Switch profile" uses perfis_sem_escolha() and is not affected.
  if (!escolhido && lembrarUltimo && gravado && perfis_pode_dispensar()) return 0;
  return !escolhido && !perfis_sem_escolha();
}

int perfis_pode_dispensar(void) {
  const ContaPerfil *p;
  if (escolhido) return 1;
  if (!gravado) return 0;
  p = perfis_item_ativo();
  // Without the profile in the list it is not possible to know whether it is locked; refusing is the
  // safe answer. With it, Back only works when there is no PIN, otherwise the back key would be the
  // key to the lock.
  return p && !p->temPin;
}

int perfis_indice_sugerido(void) {
  int i;
  for (i = 0; i < n; i++) if (lista[i].indice == ativo) return i;
  return 0;
}

PerfilAcao perfis_acao(int i) {
  if (i < 0 || i >= n) return PERFIL_ACAO_NADA;
  return lista[i].temPin ? PERFIL_ACAO_PIN : PERFIL_ACAO_ENTRAR;
}

int perfis_verificar_pin(int indice, const char *pin) {
  Jsw w;
  char *r;
  int st = 0, ok = 0;
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", indice);
  jsw_cs(&w, "p_pin", pin ? pin : "");
  jsw_obj_fim(&w);
  r = sessao_rpc("verify_profile_pin", jsw_texto_final(&w), &st);
  jsw_livre(&w);
  // THREE answers and not two. "Could not ask" is not "you got it wrong": with two values, a TV with no
  // network accused the person of getting the PIN wrong when they had typed it right, and the screen even had the
  // connection warning, only unreachable.
  if (!r || st < 200 || st >= 300) { free(r); return -1; }
  // The RPC returns a boolean; accepting only HTTP 200 would let a wrong PIN through, which answers 200 with `false`.
  ok = (strstr(r, "true") != NULL);
  free(r);
  return ok;
}

void perfis_esquecer(void) {
  pthread_once(&sessaoUmaVez, sessaoTravaIniciar);
  pthread_mutex_lock(&sessaoTrava);
  sessaoAvancar();
  memset(lista, 0, sizeof lista);
  n = 0;
  dono[0] = 0;
  ativo = 1;
  pthread_mutex_unlock(&sessaoTrava);
  escolhido = 0;
  gravado = 0;
  dados_apagar(ARQ_ATIVO);
  // The LIST cache goes too. It keeps the names of the previous account's people and their avatar
  // URLs; leaving it on the device would make the choice screen of the next account open showing the
  // previous account's family.
  dados_apagar(ARQ_LISTA);
  printf("[perfis] perfis esquecidos (saiu da conta)\n");
}
