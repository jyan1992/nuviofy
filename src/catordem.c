#include "catordem.h"
#include "js.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <pthread.h>

// The web's DEACTIVATE key (<base>_<tipo>_<catalogoId>_<nome>) does not fit in 192: the
// Xperience base alone is 367 characters. The hidden list stores both forms mixed together, so
// it uses the size of the larger one.
#define CATORD_DESL 384

// CONCURRENCY (#203): catordem_ler runs on the sync thread, and the `montar` of the discovery
// (and the home hash) reads through catordem_n/catordem_chave on another. Two benches: the reader
// builds in the one that is not published and only swaps the `vivo` pointer under `trava`; the
// queries look at `vivo` under the same lock. The pointer returned by catordem_chave stays valid
// until TWO reads later (the bench is only rewritten on the read after the next one), and reads
// are minutes apart.
typedef struct {
  char ord[CATORD_MAX][CATORD_CHAVE];
  int  no;
  char ocu[CATORD_MAX][CATORD_DESL];
  int  nc;
} Banca;
static Banca bancas[2];
static Banca *vivo = &bancas[0];
static Banca *alvo = &bancas[0];   // where add* writes (only during the read)
#define ordem   (alvo->ord)
#define nOrdem  (alvo->no)
#define ocultos (alvo->ocu)
#define nOcultos (alvo->nc)
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static int  temOrdem;
static int  temNLanc, valNLanc, temSublinhado, valSublinhado;
static unsigned revisao;
unsigned catordem_revisao(void) {
  unsigned r;
  pthread_mutex_lock(&trava); r = revisao; pthread_mutex_unlock(&trava);
  return r;
}
// Items in the response that did not fit (order or hidden), only for the log.
static int nAlem;

// Fingerprint of what was read. Replaces the full copies from before (antesOrdem/antesOcultos:
// 442 KB with 768 items, 1.2 MB with 2048).
static unsigned long long assinaturaLida(void) {
  unsigned long long h = 1469598103934665603ULL;
  int i;
  const unsigned char *b;
  for (i = 0; i < nOrdem; i++) {
    for (b = (const unsigned char *)ordem[i]; *b; b++) h = (h ^ *b) * 1099511628211ULL;
    h = (h ^ 1u) * 1099511628211ULL;
  }
  h = (h ^ (unsigned)nOrdem) * 1099511628211ULL;
  for (i = 0; i < nOcultos; i++) {
    for (b = (const unsigned char *)ocultos[i]; *b; b++) h = (h ^ *b) * 1099511628211ULL;
    h = (h ^ 2u) * 1099511628211ULL;
  }
  return (h ^ (unsigned)nOcultos) * 1099511628211ULL;
}

// ---------------------------------------------------------------- leitura

// End of ONE array element. js_fim only knows how to walk objects and arrays; the legacy form is
// an array of STRINGS, and without this js_prox never advanced - the legacy order would be read
// as a single item, silently.
static const char *fimElemento(const char *p) {
  if (*p == '"') {
    const char *q = p + 1;
    while (*q && *q != '"') { if (*q == '\\' && q[1]) q++; q++; }
    return *q ? q + 1 : q;
  }
  return js_fim(p);
}

static void minusculas(char *s) {
  for (; *s; s++) *s = (char)tolower((unsigned char)*s);
}

static void addOrdem(const char *chave) {
  int i;
  if (!chave || !chave[0]) return;
  for (i = 0; i < nOrdem; i++) if (!strcmp(ordem[i], chave)) return;
  if (nOrdem >= CATORD_MAX) { nAlem++; return; }
  snprintf(ordem[nOrdem++], CATORD_CHAVE, "%s", chave);
}

static void addOculto(const char *chave) {
  int i;
  if (!chave || !chave[0]) return;
  for (i = 0; i < nOcultos; i++) if (!strcmp(ocultos[i], chave)) return;
  if (nOcultos >= CATORD_MAX) { nAlem++; return; }
  snprintf(ocultos[nOcultos++], CATORD_DESL, "%s", chave);
}

// syncItemKey() from the web: a collection becomes `collection_<id>`, a catalog becomes
// `<addonId>_<tipo>_<catalogoId>`. Without all three parts the item has NO identity and is
// discarded - matching on half would put the wrong row in the place of the one the person chose.
static int chaveDoItem(const char *ini, const char *fim, char *dst, size_t tam) {
  char addon[96], tipo[32], cat[96], col[96], b[32];
  if (js_bruto(ini, fim, "is_collection", b, sizeof b) ||
      js_bruto(ini, fim, "isCollection", b, sizeof b)) {
    if (strstr(b, "true")) {
      col[0] = 0;
      if (!js_texto(ini, fim, "collection_id", col, sizeof col))
        js_texto(ini, fim, "collectionId", col, sizeof col);
      if (!col[0]) return 0;
      snprintf(dst, tam, "collection_%s", col);
      return 1;
    }
  }
  addon[0] = tipo[0] = cat[0] = 0;
  if (!js_texto(ini, fim, "addon_id", addon, sizeof addon))
    js_texto(ini, fim, "addonId", addon, sizeof addon);
  js_texto(ini, fim, "type", tipo, sizeof tipo);
  if (!js_texto(ini, fim, "catalog_id", cat, sizeof cat))
    js_texto(ini, fim, "catalogId", cat, sizeof cat);
  if (!addon[0] || !tipo[0] || !cat[0]) return 0;
  minusculas(tipo);
  snprintf(dst, tam, "%s_%s_%s", addon, tipo, cat);
  return 1;
}

// Modern format: `items: [{addon_id, type, catalog_id, enabled, order}]`. `order` decides, not the
// position in the array - the web sorts by it before saving, but nothing guarantees the server
// returns it already sorted.
static int lerItens(const char *ini, const char *fim) {
  typedef struct { char chave[CATORD_CHAVE]; int pos, ligado; } Ent;
  // Applied on the main thread, like the module state. Keep TV stacks small.
  static Ent v[CATORD_MAX];
  int nv = 0, i, j;
  const char *p = js_array(ini, fim, "items");
  if (!p) {
    char raw[32];
    if (!js_bruto(ini, fim, "items", raw, sizeof raw)) return 0;
    const char *q = raw;
    while (*q && (unsigned char)*q <= ' ') q++;
    if (*q++ != '[') return 0;
    while (*q && (unsigned char)*q <= ' ') q++;
    return *q == ']';
  }
  for (; p; p = js_prox(fimElemento(p))) {
    const char *f = fimElemento(p);
    char b[32];
    if (*p != '{') continue;
    if (nv >= CATORD_MAX) { nAlem++; continue; }
    if (!chaveDoItem(p, f, v[nv].chave, CATORD_CHAVE)) continue;
    v[nv].pos  = (int)js_num(p, f, "order", nv);
    // `enabled !== false`: absent means ON. Treating absence as off would hide every row that the web
    // never needed to mark.
    v[nv].ligado = !(js_bruto(p, f, "enabled", b, sizeof b) && strstr(b, "false"));
    nv++;
  }
  if (!nv) return 0;
  for (i = 1; i < nv; i++) {           // Stable insertion sort over bounded account configuration
    int k = i;
    while (k > 0 && v[k - 1].pos > v[k].pos) {
      Ent t = v[k - 1]; v[k - 1] = v[k]; v[k] = t; k--;
    }
  }
  for (j = 0; j < nv; j++) {
    addOrdem(v[j].chave);
    if (!v[j].ligado) addOculto(v[j].chave);
  }
  return 1;
}

// Legacy format: arrays of loose keys, under the FIRST name that exists. The five names are not
// invented: they are what `firstStringArrayFromRaw` looks for, in that order, because the blob
// changed its name three times in the life of the web app.
static int lerLista(const char *ini, const char *fim, const char *const *nomes,
                    int nNomes, void (*add)(const char *)) {
  int i, achou = 0;
  for (i = 0; i < nNomes && !achou; i++) {
    const char *p = js_array(ini, fim, nomes[i]);
    char bruto[64];
    // Present but EMPTY also counts as a response: js_array returns NULL for `[]`, and without this
    // check the reader would fall through to the next name.
    if (!p && js_bruto(ini, fim, nomes[i], bruto, sizeof bruto) && bruto[0] == '[')
      return 1;
    if (!p) continue;
    achou = 1;
    for (; p; p = js_prox(fimElemento(p))) {
      char chave[CATORD_DESL];
      const char *f = fimElemento(p);
      size_t n;
      if (*p != '"') continue;
      n = (size_t)(f - p) - 2;
      if (n + 1 > sizeof chave) continue;
      memcpy(chave, p + 1, n);
      chave[n] = 0;
      add(chave);
    }
  }
  return achou;
}

// The settings object inside the response. The RPC returns `[{...}]`, the field may be called
// `settings_json` or `settingsJson`, and - as on the web - the row itself serves as the blob when
// neither exists.
static const char *blobDe(const char *resposta, const char **fimOut) {
  const char *p = js_raiz_array(resposta);
  const char *obj = p ? p : resposta;
  const char *fim;
  if (!obj) return NULL;
  while (*obj && (unsigned char)*obj <= ' ') obj++;
  if (*obj != '{') return NULL;
  fim = js_fim(obj);
  { const char *nomes[2] = { "\"settings_json\"", "\"settingsJson\"" };
    int i;
    for (i = 0; i < 2; i++) {
      const char *k = strstr(obj, nomes[i] );
      if (!k || k >= fim) continue;
      k = strchr(k, ':');
      if (!k) continue;
      k++;
      while (*k && (unsigned char)*k <= ' ') k++;
      if (*k != '{') continue;   // a serialized string is not applied halfway
      *fimOut = js_fim(k);
      return k;
    }
  }
  *fimOut = fim;
  return obj;
}

int catordem_ler(const char *resposta) {
  unsigned long long antes;
  int nAntesOrdem, nAntesOcultos, mudou = 0;
  int nlAntes = temNLanc, vnlAntes = valNLanc;
  int suAntes = temSublinhado, vsuAntes = valSublinhado;
  int nlNovo = temNLanc, vnlNovo = valNLanc, suNovo = temSublinhado, vsuNovo = valSublinhado;
  const char *fim = NULL, *blob;
  static const char *NOMES_ORDEM[4] = {
    "catalog_order_keys", "home_catalog_order", "catalog_order", "order"
  };
  static const char *NOMES_OFF[5] = {
    "disabled_catalog_keys", "hidden_catalog_keys", "catalog_disabled_keys",
    "home_catalog_disabled", "disabled"
  };
  alvo = vivo;                    // only this thread swaps `vivo`: read without the lock
  antes = assinaturaLida();
  nAntesOrdem = nOrdem; nAntesOcultos = nOcultos;
  if (!resposta || !*resposta) { printf("[catordem] resposta vazia\n"); return 0; }
  blob = blobDe(resposta, &fim);
  // SAYS WHICH CASE IT IS. This spot already returned 0 silently once, and from outside "the home did
  // not obey" was indistinguishable from "the server does not have the feature".
  //
  // It also separates `[]` from the rest: MEASURED on the real account, the RPC answers 200 with an
  // EMPTY array when nobody saved an order for that profile. That is the server working and the account
  // without configuration - calling it "unrecognizable blob" would send someone to look for a defect
  // where there is none. The first 80 bytes are enough to recognize the shape of the other responses
  // without dumping the whole blob into the log on every sync cycle.
  if (!blob) {
    const char *q = resposta;
    while (*q && (unsigned char)*q <= ' ') q++;
    if (q[0] == '[' && q[1] == ']')
      printf("[catordem] a conta nao gravou ordem de catalogos neste perfil\n");
    else
      printf("[catordem] sem settings_json reconhecivel em: %.80s\n", resposta);
    return 0;
  }

  // Builds in the bench that is NOT published; if no format answers, `vivo` stays intact and nothing
  // needs undoing.
  nAlem = 0;
  alvo = (vivo == &bancas[0]) ? &bancas[1] : &bancas[0];
  nOrdem = nOcultos = 0;

  if (!lerItens(blob, fim)) {
    int a = lerLista(blob, fim, NOMES_ORDEM, 4, addOrdem);
    int d = lerLista(blob, fim, NOMES_OFF, 5, addOculto);
    // Neither of the two formats answered: the account has no order saved. It is not an EMPTY order -
    // returning the local list to the start here would wipe the home.
    if (!a && !d) {
      printf("[catordem] a conta nao gravou ordem nem catalogos ocultos\n");
      alvo = vivo;
      return 0;
    }
  }

  { char b[16];
    if (js_bruto(blob, fim, "hide_unreleased_content", b, sizeof b)) {
      nlNovo = 1; vnlNovo = strstr(b, "true") != NULL;
    }
    if (js_bruto(blob, fim, "hide_catalog_underline", b, sizeof b)) {
      suNovo = 1; vsuNovo = strstr(b, "true") != NULL;
    } }

  if (nOrdem != nAntesOrdem || nOcultos != nAntesOcultos || assinaturaLida() != antes) mudou = 1;
  if (nlAntes != nlNovo || vnlAntes != vnlNovo ||
      suAntes != suNovo || vsuAntes != vsuNovo) mudou = 1;
  pthread_mutex_lock(&trava);
  vivo = alvo;
  temOrdem = nOrdem > 0 || nOcultos > 0;
  temNLanc = nlNovo; valNLanc = vnlNovo; temSublinhado = suNovo; valSublinhado = vsuNovo;
  if (mudou) revisao++;
  pthread_mutex_unlock(&trava);
  // Prints ALSO when nothing changed, and says which of the two cases it is. An account with no
  // configured order and a read that failed gave the same line (none), and "the home did not obey"
  // cannot be answered that way.
  if (mudou)
    printf("[catordem] %d na ordem da conta, %d desligadas\n", nOrdem, nOcultos);
  // THE CEILING IS NO LONGER SILENT (#255): what goes past it loses its position and its "off" state -
  // a catalog turned off on the web can come back as a row.
  if (nAlem)
    printf("[catordem] %d item(ns) da conta alem do teto de %d: ficam sem posicao e sem desligar\n",
           nAlem, CATORD_MAX);
  else if (!temOrdem)
    printf("[catordem] a conta nao tem ordem de catalogos gravada\n");
  return mudou;
}

// ---------------------------------------------------------------- consulta

static int lerInt(const int *p) {
  int v;
  pthread_mutex_lock(&trava); v = *p; pthread_mutex_unlock(&trava);
  return v;
}
int         catordem_tem_ordem(void) { return lerInt(&temOrdem); }
int         catordem_n(void) {
  int v;
  pthread_mutex_lock(&trava); v = vivo->no; pthread_mutex_unlock(&trava);
  return v;
}
const char *catordem_chave(int i) {
  const char *r = "";
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < vivo->no) r = vivo->ord[i];
  pthread_mutex_unlock(&trava);
  return r;
}

int catordem_unir(const char *const *locais, int nLocais, int *saida, int max) {
  int n = 0, i, j;
  Banca *b;
  // Locals come from the rows registry (FIL_MAX) or from the declared catalogs; not from the size of
  // the account's order. Fixed stack, as before (6 KB).
  char usado[6144];
  if (!locais || !saida || nLocais < 1) return 0;
  if (nLocais > (int)sizeof usado) nLocais = (int)sizeof usado;
  memset(usado, 0, (size_t)nLocais);
  pthread_mutex_lock(&trava);
  b = vivo;
  for (i = 0; i < b->no; i++)
    for (j = 0; j < nLocais && n < max; j++)
      if (!usado[j] && locais[j] && !strcmp(locais[j], b->ord[i])) {
        saida[n++] = j; usado[j] = 1; break;
      }
  pthread_mutex_unlock(&trava);
  // WHAT THE REMOTE DOES NOT KNOW IS NOT LOST: it goes to the end, in the order it already had. Without
  // this loop, every catalog installed after the order was saved would disappear from the home on
  // every sync.
  for (j = 0; j < nLocais && n < max; j++) if (!usado[j]) saida[n++] = j;
  return n;
}

int catordem_oculta(const char *chave, const char *chaveDesativar) {
  int i, r = 0;
  pthread_mutex_lock(&trava);
  for (i = 0; !r && i < vivo->nc; i++) {
    if (chave && chave[0] && !strcmp(vivo->ocu[i], chave)) r = 1;
    else if (chaveDesativar && chaveDesativar[0] && !strcmp(vivo->ocu[i], chaveDesativar)) r = 1;
  }
  pthread_mutex_unlock(&trava);
  return r;
}

int catordem_tem_ocultar_nao_lancados(void) { return lerInt(&temNLanc); }
int catordem_ocultar_nao_lancados(void)     { return lerInt(&valNLanc); }
int catordem_tem_ocultar_sublinhado(void)   { return lerInt(&temSublinhado); }
int catordem_ocultar_sublinhado(void)       { return lerInt(&valSublinhado); }

void catordem_esquecer(void) {
  pthread_mutex_lock(&trava);
  revisao++;
  temOrdem = 0;
  temNLanc = valNLanc = temSublinhado = valSublinhado = 0;
  memset(bancas, 0, sizeof bancas);   // resets both: n=0 and no key of whoever left
  pthread_mutex_unlock(&trava);
}
