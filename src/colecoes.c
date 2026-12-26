#include "colecoes.h"
#include "marcastream.h"
#include "anos.h"
#include "fileiras.h"
#include "rede.h"
#include "js.h"
#include "addons.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <pthread.h>
static pthread_mutex_t colTrava = PTHREAD_MUTEX_INITIALIZER;
// FOLDERS IN BLOCKS (#255). A block of 64 is only allocated when the assembly reaches it, and it is
// never returned: col_folder hands out the ADDRESS of the folder, and whoever keeps it (vertudo) keeps
// reading the same place after a sync, as it did with the static vector. The account's 296 folders use
// 5 blocks (1.3 MB); the fixed vector from before cost 13.4 MB for any account.
#define COL_BLOCO 64
static ColFolder *blocos[COL_MAX / COL_BLOCO];
#define PASTA(i) (blocos[(i) / COL_BLOCO][(i) % COL_BLOCO])
static int count;
// Highest index ever written: the folders of [count, altaMarca) were left over from a larger set and
// point to `vazias` (see fecharSobras).
static int altaMarca;
static ColFolder extras[COL_EXTRA_MAX];
static int nExtras;
// SOURCES. `fontesConta` is the block of the set on screen (package or account); `novas` is what the
// assembly in progress fills, and it becomes `fontesConta` in fecharMontagem. Both end with COL_SOURCE_MAX
// zeroed slack positions: whoever keeps the address of a folder and reads sources[k] with a k of a PREVIOUS
// folder that lived there reads zeros, not someone else's memory. Same guarantee as the embedded vector.
static ColSource *fontesConta, *novas, *extrasFontes;
static int nFontes, nNovas, capNovas;
// Destination of the folders left over from a larger set. Only zeros.
static ColSource vazias[COL_SOURCE_MAX];

static int vagaPasta(int i) {
  int b = i / COL_BLOCO;
  if (i < 0 || i >= COL_MAX) return 0;
  if (!blocos[b] && !(blocos[b] = calloc(COL_BLOCO, sizeof(ColFolder)))) {
    printf("[colecoes] sem memoria para mais %d pastas (bloco %d)\n", COL_BLOCO, b);
    return 0;
  }
  if (i >= altaMarca) altaMarca = i + 1;
  return 1;
}
// Folders that are no longer part of the set must not point to a block of sources already freed.
static void fecharSobras(void) {
  for (int i = count; i < altaMarca; i++) {
    PASTA(i).sources = vazias;
    PASTA(i).nSources = 0;
  }
}
// Room for one more whole folder at the end of `novas`, with the end slack already guaranteed zeroed.
// NULL only when out of memory.
static ColSource *vagaFontes(void) {
  if (nNovas + 2 * COL_SOURCE_MAX > capNovas) {
    int cap = capNovas ? capNovas * 2 : 8 * COL_SOURCE_MAX;
    while (cap < nNovas + 2 * COL_SOURCE_MAX) cap *= 2;
    ColSource *n = realloc(novas, sizeof(ColSource) * (size_t)cap);
    if (!n) { printf("[colecoes] sem memoria para %d fontes\n", cap); return NULL; }
    novas = n; capNovas = cap;
  }
  return novas + nNovas;
}
static void comecarMontagem(void) {
  free(novas); novas = NULL; nNovas = capNovas = 0;
}
// The assembly finished with the folders [0,count), in the order their sources entered `novas` (realloc
// may have changed the address on the way: each folder's pointer is redone here, by position). `novas`
// becomes the set's block and the previous one is freed, after no folder points to it any more.
static void fecharMontagem(void) {
  int off = 0;
  if (!vagaFontes()) { count = 0; fecharSobras(); return; }
  memset(novas + nNovas, 0, sizeof(ColSource) * (size_t)(capNovas - nNovas));
  for (int i = 0; i < count; i++) {
    PASTA(i).sources = novas + off;
    off += PASTA(i).nSources;
  }
  fecharSobras();
  free(fontesConta);
  fontesConta = novas;
  nFontes = nNovas;
  novas = NULL; nNovas = capNovas = 0;
}
// A fingerprint of the set, to decide whether the Home is rebuilt. It was a memcmp of the folders with the
// embedded sources; now the sources are outside, and the pointer changes at each assembly even with the
// same content.
static unsigned long long assinatura(void) {
  unsigned long long h = 1469598103934665603ULL;
  for (int i = 0; i < count; i++) {
    ColFolder f = PASTA(i);
    const unsigned char *b;
    size_t k;
    f.sources = NULL;
    b = (const unsigned char *)&f;
    for (k = 0; k < sizeof f; k++) h = (h ^ b[k]) * 1099511628211ULL;
    b = (const unsigned char *)PASTA(i).sources;
    for (k = 0; b && k < sizeof(ColSource) * (size_t)PASTA(i).nSources; k++)
      h = (h ^ b[k]) * 1099511628211ULL;
  }
  return h;
}
// PROFILE SWITCH (col_esquecer_perfil). The package folder is kept so that the curated art comes back when
// the account sends the new profile's collections. semConta says that folders[] was emptied and that, if
// the account sends nothing, it must stay empty: showing the package there would be showing another
// profile's collections.
static char dirPacote[600];
static int semConta;
static int contaAplicada;
static void localiza(char *value,size_t cap,const char *dir) {
  if(!value[0]||strstr(value,"://")||value[0]=='/')return;
  char rel[600];snprintf(rel,sizeof rel,"%s",value);snprintf(value,cap,"%s/%s",dir,rel);
}
int col_n(void) { int n; pthread_mutex_lock(&colTrava); n = count; pthread_mutex_unlock(&colTrava); return n; }

// GOES UP ON EACH SWITCH OF THE FOLDER SET. The home decides whether to rebuild by a signature, and until
// now that signature only looked at the CATALOGUE rows: nothing about collections. As the account's
// collections arrive AFTER the catalogue has settled, the signature did not change and the rebuild did not
// happen: the folders existed in memory and did not enter the screen. This is #30.
//
// Counter, not `count`: swapping fifteen folders for fifteen others leaves the number the same and the home wrong.
static unsigned revisao;
unsigned col_revisao(void) { unsigned n; pthread_mutex_lock(&colTrava); n = revisao; pthread_mutex_unlock(&colTrava); return n; }
int col_tem_conta(void) { int n; pthread_mutex_lock(&colTrava); n = contaAplicada; pthread_mutex_unlock(&colTrava); return n; }
// Removes the extras that are in folders[] and puts back the current ones. Called after EVERY rebuild
// (package or account) and on each switch of the set.
static void aplicarExtras(void) {
  int i, k = 0;
  for (i = 0; i < count; i++) if (!PASTA(i).extra) { if (k != i) PASTA(k) = PASTA(i); k++; }
  count = k;
  for (i = 0; i < nExtras && vagaPasta(count); i++) { PASTA(count) = extras[i]; count++; }
  fecharSobras();
}

static int fontesValidas(const ColFolder *v) {
  return v->nSources < 0 ? 0 : (v->nSources > COL_SOURCE_MAX ? COL_SOURCE_MAX : v->nSources);
}

int col_extra_definir(const ColFolder *v, int n) {
  int i, total = 0;
  ColSource *bloco, *velho;
  if (n < 0) n = 0;
  if (n > COL_EXTRA_MAX) n = COL_EXTRA_MAX;
  for (i = 0; i < n && v; i++) total += fontesValidas(&v[i]);
  // The sources of the extra folder are COPIED: whoever calls it builds the folder on the stack.
  bloco = calloc((size_t)(total + COL_SOURCE_MAX), sizeof(ColSource));
  if (!bloco) { printf("[colecoes] pastas extras: sem memoria, ficam as de antes\n"); return nExtras; }
  pthread_mutex_lock(&colTrava);
  velho = extrasFontes;
  extrasFontes = bloco;
  nExtras = 0;
  for (i = 0, total = 0; i < n && v; i++) {
    int ns = fontesValidas(&v[i]);
    extras[nExtras] = v[i];
    extras[nExtras].sources = bloco + total;
    extras[nExtras].nSources = ns;
    if (ns && v[i].sources) memcpy(bloco + total, v[i].sources, sizeof(ColSource) * (size_t)ns);
    total += ns;
    extras[nExtras].extra = 1;
    extras[nExtras].local = 0;   // not from the package: does not compete with the curated art
    nExtras++;
  }
  aplicarExtras();
  free(velho);
  // The home only rebuilds when THIS number changes. Without the bump, pinning a list on the Home would only
  // appear in the next network cycle.
  revisao++;
  pthread_mutex_unlock(&colTrava);
  return nExtras;
}

// An account source comes with addonId and no URL; the URL only exists after the probe has read that addon's
// manifest. Resolving on access makes the folder ready as soon as the probe passes, with no one needing to warn.
//
// ColSource.base STAYS AT 600 (#201), and not at NV_ADDON_URL_MAX: there are COL_MAX x COL_SOURCE_MAX = 8192
// sources, and 2048 in each would cost ~12 MB. It is only a shortcut: the whole base lives in the addon table,
// and every read falls back to addons_base_por_id(addonId) when the shortcut is empty. So the rule is to NEVER
// keep a cut base here: what does not fit stays empty.
static int baseCabe(ColSource *a, const char *base) {
  if (!base || strlen(base) >= sizeof a->base) { a->base[0] = 0; return 0; }
  snprintf(a->base, sizeof a->base, "%s", base);
  return 1;
}
// Reads a source's base from the JSON into `a->base`, never leaving it cut. 0 when the key does not exist. A
// base that does not fit is left EMPTY, and the log line says the folder and the size (never the URL: it
// carries the addon's key).
static int lerBase(const char *s, const char *se, const char *chave, ColSource *a, const char *pasta) {
  char lida[NV_ADDON_URL_MAX];
  a->base[0] = 0;
  if (!js_texto(s, se, chave, lida, sizeof lida)) return 0;
  if (!baseCabe(a, lida))
    printf("[col] %s: base de addon com %lu caracteres ou mais nao cabe na fonte (maximo %lu): resolvida pelo id do addon\n",
           pasta && *pasta ? pasta : "pasta", (unsigned long)strlen(lida),
           (unsigned long)sizeof a->base - 1);
  return 1;
}
static void resolverBases(ColFolder *v) {
  for (int s = 0; s < v->nSources; s++)
    if (!v->sources[s].prov[0] && !v->sources[s].base[0] && v->sources[s].addonId[0])
      baseCabe(&v->sources[s], addons_base_por_id(v->sources[s].addonId));
}
const ColFolder *col_folder(int i) {
  pthread_mutex_lock(&colTrava);
  if (i < 0 || i >= count) { pthread_mutex_unlock(&colTrava); return NULL; }
  resolverBases(&PASTA(i));
  pthread_mutex_unlock(&colTrava);
  return &PASTA(i);
}
// 32-bit FNV-1a, the same as in homeestado.c: the value must match the hashColecoes that lived there, or every
// Home snapshot already saved would be discarded once for no reason.
static unsigned colHashBytes(unsigned h, const void *data, size_t n) {
  const unsigned char *p = (const unsigned char *)data;
  while (n--) h = (h ^ *p++) * 16777619u;
  return h;
}
static unsigned colHashTexto(unsigned h, const char *s) {
  if (s) h = colHashBytes(h, s, strlen(s));
  return (h ^ 0xffu) * 16777619u;
}
unsigned col_hash_estrutura(void) {
  unsigned h = 2166136261u;
  pthread_mutex_lock(&colTrava);
  h = colHashBytes(h, &count, sizeof count);
  for (int i = 0; i < count; i++) {
    ColFolder *f = &PASTA(i);
    // The same as col_folder(): a base of an addon source is resolved before it enters the hash.
    resolverBases(f);
    h = colHashTexto(h, f->group);
    h = colHashTexto(h, f->id);
    h = colHashBytes(h, &f->nSources, sizeof f->nSources);
    for (int s = 0; s < f->nSources; s++) {
      const ColSource *src = &f->sources[s];
      h = colHashTexto(h, src->prov); h = colHashTexto(h, src->addonId);
      h = colHashTexto(h, src->base); h = colHashTexto(h, src->type);
      h = colHashTexto(h, src->catId); h = colHashTexto(h, src->tmdbTipo);
      h = colHashBytes(h, &src->tmdbId, sizeof src->tmdbId);
      h = colHashTexto(h, src->midia); h = colHashTexto(h, src->ordenar);
      h = colHashTexto(h, src->ordem); h = colHashBytes(h, &src->traktLista, sizeof src->traktLista);
    }
  }
  pthread_mutex_unlock(&colTrava);
  return h;
}
// THE ADDON OF A GROUP OF COLLECTIONS, when there is only one. A group is a set of folders, each folder with
// sources from several addons (or TMDB/Trakt), so "the addon of the collection" does not exist in general.
// In practice, though, almost every collection points to a single addon, and that is how the rows screen
// manages to group it together with that addon's catalogues instead of in a separate "Colecao" block. It
// returns the dominant addonId when it answers for ALL the group's addon sources, otherwise "" (a mixed group
// stays as "Colecao").
int col_grupo_addon(const char *name, char *dst, unsigned n) {
  int i, k;
  char dono[96] = "";
  if (n) dst[0] = 0;
  for (i = 0; i < count; i++) {
    if (strcasecmp(name, PASTA(i).group)) continue;
    for (k = 0; k < PASTA(i).nSources; k++) {
      const ColSource *sc = &PASTA(i).sources[k];
      if (sc->prov[0] || !sc->addonId[0]) continue;   // TMDB/Trakt nao e addon
      if (!dono[0]) snprintf(dono, sizeof dono, "%s", sc->addonId);
      else if (strcmp(dono, sc->addonId)) return 0;   // misto
    }
  }
  if (!dono[0]) return 0;
  snprintf(dst, n, "%s", dono);
  return 1;
}

int col_forma_texto(const char *s) {
  if (s && !strcasecmp(s, "POSTER")) return COL_FORMA_POSTER;
  if (s && (!strcasecmp(s, "LANDSCAPE") || !strcasecmp(s, "WIDE"))) return COL_FORMA_PAISAGEM;
  return COL_FORMA_QUADRADO;
}

int col_grupo_forma(const char *name) {
  int conta[COL_FORMA_N] = {0}, primeira = -1, melhor, i;
  for (i = 0; i < count; i++) {
    int f = PASTA(i).forma;
    if (strcasecmp(name, PASTA(i).group) || f < 0 || f >= COL_FORMA_N) continue;
    if (primeira < 0) primeira = f;
    conta[f]++;
  }
  if (primeira < 0) return COL_FORMA_PAISAGEM;
  melhor = primeira;
  for (i = 0; i < COL_FORMA_N; i++) if (conta[i] > conta[melhor]) melhor = i;
  return melhor;
}

int col_grupo(const char *name,int *indices,int max) {
  int n=0;for(int i=0;i<count&&n<max;i++) if(!strcasecmp(name,PASTA(i).group)) indices[n++]=i;return n;
}
// RESOLVES THE BASE BEFORE COMPARING, and this is the real fix for #18.
//
// It was the only reader of `folders[]` that did NOT go through col_folder(), and so the only one that saw the
// raw source. A source from the ACCOUNT arrives with `addonId` and WITHOUT a URL (see lerColecaoWeb), and the URL
// only exists after someone reads that addon's manifest. The sequence is measured on the C9 and noted in
// descoberta.c (geracaoPedida): desc_iniciar() at 0.9 s, the sync applies what came from the account in ~2 s, and
// the manifests are only read at ~7 s. Collections and addons arrive in the SAME sync_passo block, so the
// collection is always stored before any manifest has been read. In other words: at the instant col_definir_json
// stores the source, addons_base_por_id still returns "", so the source keeps an EMPTY base, and this function
// never matched the real base that discovery gives it.
//
// Result: the catalogue inside a collection was not recognised as such and became a loose row on the home, exactly
// what the #18 reporter still sees after v1.0.11. The fix in that version (skip the catalogue that already appears
// in a folder) was right, and simply never triggered for those with an ACCOUNT collection, which on Tizen is the
// only possible path, because collections.json does not go in the .wgt (see #10). On the device of whoever fixed
// it the folders came from the package, with `base` written in the file, so it worked.
//
// The only path that resolved the base was col_folder(), called from the DRAWING of the home: a race against the
// discovery thread, which explains "as vezes" ("sometimes").
//
// COST, measured and not assumed (tests/colcusto.c on the Mac M-series, -O1, 32 folders x 8 sources = 256 sources,
// 1,000,000 calls in the WORST case, where nothing matches and both scans run to the end): 2048 and 2053 ms before,
// 2101 and 2116 ms after. That is ~53 ns more per call, 2.6%, for 256 sources: resolverBases becomes a test of
// `base[0]` per source and does not call addons_base_por_id at all once the base has come in. The assembly calls
// this once per declared catalogue: with Xperience's 605 that is ~32 us more over the whole cycle.
// HOW MANY COLLECTION SOURCES STILL HAVE NO BASE. While the base is "", the source matches nothing and its catalogue
// becomes a loose row (#18). The base only appears after the addon's manifest is read: on LG, 14 s after startup. This
// number is what separates "the collection has not arrived" from "the collection arrived but cannot yet be recognised",
// which produce the SAME symptom.
int col_fontes_sem_base(void) {
  int i, s, n = 0;
  pthread_mutex_lock(&colTrava);
  for (i = 0; i < count; i++) {
    for (s = 0; s < PASTA(i).nSources; s++)
      if (!PASTA(i).sources[s].prov[0] && !PASTA(i).sources[s].base[0] &&
          !addons_base_por_id(PASTA(i).sources[s].addonId)[0]) n++;
  }
  pthread_mutex_unlock(&colTrava);
  return n;
}

// THE OTHER SIDE OF THE COMPARISON. The base is REDACTED: the Xperience source carries a JWT in its path, and this
// log goes into a defect report.
void col_despejar_fontes(int max) {
  char seg[120];
  int i, s2, n = 0;
  pthread_mutex_lock(&colTrava);
  for (i = 0; i < count && n < max; i++) {
    resolverBases(&PASTA(i));
    for (s2 = 0; s2 < PASTA(i).nSources && n < max; s2++, n++) {
      const ColSource *v = &PASTA(i).sources[s2];
      // The addonId GOES into the dump, and it is the field that decides.
      //
      // A source without a base is not "half ready": it wants an addon that the app did not know how to point to. Without
      // the id you cannot tell whether the addon is not installed, whether its manifest failed, or whether the id changed on
      // both sides: three causes with the same "fontes-sem-base>0". A #18 reporter sent colecoes=137 and fontes-sem-base=360:
      // without this line there was no way to know WHICH 360.
      if (v->prov[0])
        printf("[col]   fonte[%s/%s]: prov=%s tmdbTipo=%s tmdbId=%ld lista=%ld midia=%s\n",
               PASTA(i).group, PASTA(i).title, v->prov, v->tmdbTipo,
               v->tmdbId, v->traktLista, v->midia);
      else
        printf("[col]   fonte[%s/%s]: addon=%s base=%s tipo=%s id=%s\n",
               PASTA(i).group, PASTA(i).title,
               v->addonId[0] ? v->addonId : "(sem id)",
               v->base[0] ? rede_url_publica(v->base, seg, sizeof seg)
                          : "(NAO RESOLVIDA)",
               v->type, v->catId);
    }
  }
  pthread_mutex_unlock(&colTrava);
}

// WHY THIS ROW WAS NOT SWALLOWED. The source dump did not answer that: with 137 folders it shows the first 6, all from the
// SAME folder, and a #18 reporter sent exactly that: six sources of "Streaming/Netflix" that have nothing to do with his
// loose rows. A blind sample is no good for comparing two sides.
//
// Here the question is asked the other way round: given the row, HOW FAR did it get before failing to match. The levels are
// cumulative and the order is that of the comparison in col_por_catalogo:
//
//   0  no source has this base          - the addon is not in any collection
//   1  base matches, `type` does not    - the collection asks for movie and the row is series
//   2  base and `type` match, `catId` not - different catalogue id on the two sides
//   3  all three match                  - and then the reason is NOT the matching: the group is hidden (see
//                                          dentroDeColecaoVisivelBase)
//
// Nothing of the URL leaves here, on purpose. What the reporter needs to send is the LEVEL, and Xperience's base carries
// a JWT in the path: printing it redacted would hide exactly the part that tells two bases apart, and printing it whole
// would publish his credential in a defect report.
int col_diagnostico(const char *base, const char *type, const char *id,
                    char *grupo, unsigned n) {
  int i, s, melhor = 0;
  if (grupo && n) grupo[0] = 0;
  if (!base || !base[0] || !type || !id) return 0;
  pthread_mutex_lock(&colTrava);
  for (i = 0; i < count; i++) {
    for (s = 0; s < PASTA(i).nSources; s++) {
      const ColSource *v = &PASTA(i).sources[s];
      int nivel;
      if (v->prov[0]) continue;   // tmdb/trakt source does not match addon catalogue
      const char *b = v->base[0] ? v->base : addons_base_por_id(v->addonId);
      if (strcmp(b, base)) continue;
      nivel = 1;
      if (!strcmp(v->type, type)) {
        nivel = 2;
        if (!strcmp(v->catId, id)) nivel = 3;
      }
      if (nivel > melhor) {
        melhor = nivel;
        if (grupo && n) snprintf(grupo, n, "%s", PASTA(i).group);
        if (melhor == 3) goto pronto;
      }
    }
  }
pronto:
  pthread_mutex_unlock(&colTrava);
  return melhor;
}

// The copy handed to discovery carries the sources ALONG: the folder only points to the set's block, and the next sync frees it.
typedef struct { ColFolder f; ColSource s[COL_SOURCE_MAX]; } ColCopia;
// Per-thread snapshot on the heap (pthread key, freed on thread exit). A
// `static __thread ColCopia` (~52 KB) inflated PT_TLS for every thread, and
// Tizen 4/5's manual ELF loader cannot initialize compiler TLS at all (#317).
static pthread_key_t colCopiaKey;
static pthread_once_t colCopiaOnce = PTHREAD_ONCE_INIT;
static int colCopiaKeyOk;
static void colCopiaCriar(void) { colCopiaKeyOk = pthread_key_create(&colCopiaKey, free) == 0; }
static ColCopia *colCopiaDoFio(void) {
  pthread_once(&colCopiaOnce, colCopiaCriar);
  if (!colCopiaKeyOk) return NULL;
  ColCopia *p = pthread_getspecific(colCopiaKey);
  if (!p) {
    p = calloc(1, sizeof *p);
    if (p && pthread_setspecific(colCopiaKey, p)) { free(p); p = NULL; }
  }
  return p;
}
const ColFolder *col_por_catalogo(const char *base,const char *type,const char *id) {
  // An empty base asks nothing: without this guard a query with no URL matched ANY source whose base was still empty, a false
  // positive that would hide the wrong row.
  if(!base||!base[0]||!type||!id) return NULL;
  // Discovery runs concurrently with main-thread account sync. Never let it
  // observe the cleared/partially parsed builder or keep a pointer that sync
  // can replace after the lock is released.
  ColCopia *copiaP = colCopiaDoFio();
  if (!copiaP) return NULL;
#define copia (*copiaP)
  const ColFolder *resultado = NULL;
  pthread_mutex_lock(&colTrava);
  for(int i=0;i<count;i++) {
    for(int s=0;s<PASTA(i).nSources;s++) {
      const ColSource *v=&PASTA(i).sources[s];
      const char *b = v->base[0] ? v->base : addons_base_por_id(v->addonId);
      if(!strcmp(b,base)&&!strcmp(v->type,type)&&!strcmp(v->catId,id)) {
        int ns = fontesValidas(&PASTA(i));
        copia.f = PASTA(i);
        memcpy(copia.s, PASTA(i).sources, sizeof(ColSource) * (size_t)ns);
        copia.f.sources = copia.s; copia.f.nSources = ns;
        resolverBases(&copia.f); resultado = &copia.f; goto pronto;
      }
    } }
pronto:
  pthread_mutex_unlock(&colTrava);
  return resultado;
#undef copia
}
/* Editorial art: JPEG first, PNG after.
 *
 * The generator wrote 4K PNG and the heroes added up to 142 MB, 45% of the whole package,
 * for images WITHOUT an alpha channel (colortype 2, checked in the files), that is,
 * paying the price of PNG without using anything it offers. In JPEG the same art
 * fits in a fraction of that and the TV sees no difference.
 *
 * The order matters, and the PNG STAYS as a fallback: whoever already has the old package
 * installed, or whoever regenerates the art with the old tool, keeps the illustrated
 * page instead of falling back to the flat background. */
static int arteEditorial(char *saida,size_t n,const char *dir,const char *sub,
                         const char *id,const char *sufixo) {
  snprintf(saida,n,"%s/%s/%s-%s.jpg",dir,sub,id,sufixo);
  if(!access(saida,R_OK)) return 1;
  snprintf(saida,n,"%s/%s/%s-%s.png",dir,sub,id,sufixo);
  return !access(saida,R_OK);
}

static int carregarPacote(const char *dir) {
  revisao++;
  semConta = 0;
  if (dir && dir != dirPacote) snprintf(dirPacote, sizeof dirPacote, "%s", dir);
  char path[700];snprintf(path,sizeof path,"%s/collections.json",dir);
  FILE *f=fopen(path,"rb");if(!f)return 0;
  fseek(f,0,SEEK_END);long size=ftell(f);rewind(f);
  if(size<2||size>4000000){fclose(f);return 0;}
  char *body=malloc((size_t)size+1);if(!body){fclose(f);return 0;}
  size_t got=fread(body,1,(size_t)size,f);body[got]=0;fclose(f);count=0;comecarMontagem();
  for(const char *g=js_array(body,NULL,"groups");g;g=js_prox(js_fim(g))) {
    const char *end=js_fim(g);char group[64],groupId[64]="";js_texto(g,end,"title",group,sizeof group);js_texto(g,end,"id",groupId,sizeof groupId);
    for(const char *p=js_array(g,end,"folders");p&&vagaPasta(count);p=js_prox(js_fim(p))) {
      const char *pe=js_fim(p);ColFolder *v=&PASTA(count);memset(v,0,sizeof *v);
      if(!(v->sources=vagaFontes()))break;
      memset(v->sources,0,sizeof(ColSource)*COL_SOURCE_MAX);
      snprintf(v->group,sizeof v->group,"%s",group);snprintf(v->groupId,sizeof v->groupId,"%s",groupId);
      js_texto(p,pe,"id",v->id,sizeof v->id);js_texto(p,pe,"title",v->title,sizeof v->title);
      js_texto(p,pe,"cover",v->cover,sizeof v->cover);js_texto(p,pe,"hero",v->hero,sizeof v->hero);js_texto(p,pe,"logo",v->logo,sizeof v->logo);
      localiza(v->cover,sizeof v->cover,dir);localiza(v->hero,sizeof v->hero,dir);localiza(v->logo,sizeof v->logo,dir);
      v->hideTitle=js_num(p,pe,"hideTitle",0);v->frames=js_num(p,pe,"frames",0);
      if(v->frames<0||v->frames>90)v->frames=0;
      /* The package does not carry tileShape: without it the card is LANDSCAPE (zero), which is the
         layout its curated art was made for. */
      { char forma[16]=""; if(js_texto(p,pe,"tileShape",forma,sizeof forma)) v->forma=col_forma_texto(forma); }
      snprintf(v->frameDir,sizeof v->frameDir,"%s/collections/%s",dir,v->id);
      /* Local paired artwork survives catalog imports. Activate only a complete pair. */
      char editorial[512];
      if(arteEditorial(editorial,sizeof editorial,dir,"editorial",v->id,"home")&&
         arteEditorial(v->detailHero,sizeof v->detailHero,dir,"editorial",v->id,"detail")) {
        snprintf(v->hero,sizeof v->hero,"%s",editorial);v->editorial=1;
      } else v->detailHero[0]=0;
      char cinematic[512],cinematicDetail[512];
      if(arteEditorial(cinematic,sizeof cinematic,dir,"cinematic",v->id,"home")&&
         arteEditorial(cinematicDetail,sizeof cinematicDetail,dir,"cinematic",v->id,"detail")) {
        snprintf(v->hero,sizeof v->hero,"%s",cinematic);
        snprintf(v->detailHero,sizeof v->detailHero,"%s",cinematicDetail);
        v->editorial=2;
      }
      for(const char *s=js_array(p,pe,"sources");s&&v->nSources<COL_SOURCE_MAX;s=js_prox(js_fim(s))) {
        const char *se=js_fim(s);ColSource *a=&v->sources[v->nSources];
        js_texto(s,se,"title",a->title,sizeof a->title);lerBase(s,se,"base",a,v->title);
        js_texto(s,se,"type",a->type,sizeof a->type);js_texto(s,se,"catId",a->catId,sizeof a->catId);js_texto(s,se,"genre",a->genre,sizeof a->genre);
        if(a->base[0]&&a->type[0]&&a->catId[0])v->nSources++;
      }
      v->local=1;
      if(v->nSources&&v->title[0]){nNovas+=v->nSources;count++;}
    }
  }free(body);fecharMontagem();aplicarExtras();return count;
}
int col_carregar(const char *dir) {
  pthread_mutex_lock(&colTrava);
  int n = carregarPacote(dir);
  pthread_mutex_unlock(&colTrava);
  return n;
}
const char *col_banner(const ColFolder *f) {
  if (!f) return "";
  if (f->hero[0]) return f->hero;
  if (f->cover[0]) return f->cover;
  return f->groupBackdrop;
}
const char *col_capa(const ColFolder *f) {
  if (!f) return "";
  return f->cover[0] ? f->cover : f->groupBackdrop;
}
void col_cor(const ColFolder *f,float *r,float *g,float *b) {
  *r=.16f;*g=.23f;*b=.30f;if(!f)return;
  const MarcaStream *m=marca_stream(f->title);
  if(m){*r=m->r;*g=m->g;*b=m->b;}
  else if(strstr(f->title,"Letterboxd")){*r=.07f;*g=.32f;*b=.21f;}
  else if(!strcmp(f->group,"Awards")){*r=.40f;*g=.31f;*b=.095f;}
  else if(!strcmp(f->group,"Directors")){*r=.29f;*g=.24f;*b=.19f;}
}

// ---------------------------------------------------------------- conta

// The source's base in the SAME form as addons_base (nv_addon_base, addonurl.h):
// without /manifest.json and without the final slash, with the query. This is what makes the
// comparison with the addon list and the catalogue request (nv_addon_url) match.
static void tirarManifest(char *base) {
  char t[NV_ADDON_URL_MAX];
  nv_addon_base(base, t, sizeof t);
  memcpy(base, t, strlen(t) + 1);   // never grows: it only shrinks
}

// One web collection -> N folders in `folders`. Same translation as
// tools/import-collections.mjs, without downloading art: cover/hero/logo stay as URL
// and tex_cache downloads them when drawing.
// WHY A FOLDER DISAPPEARS WHOLE, counted instead of silent.
//
// A folder only enters with at least ONE usable source and a title. The discarded ones left
// no trace: whoever installed a collection on the account and did not see it on the TV had no
// way of knowing whether it did not arrive, arrived empty, or was refused here, and the three
// have different fixes. This is issue #13.
static int fPulProvedor, fPulSemFonte, fPulSemTitulo, fPulCheio, fGifCortado;
static char fPrimeiraPulada[128];

// Returns 0 when the collection DID NOT FIT (limit on folders, on sources, or lack of
// memory). Whoever calls it undoes the whole collection: cutting in the middle left the
// collection with part of its folders and the rest of the sources loose on the Home (#255).
static int lerColecaoWeb(const char *c, const char *ce) {
  char group[64] = "", groupId[64] = "", fundo[512] = "";   // js_texto does not zero what it does not find
  js_texto_raiz_em(c, ce, "title", group, sizeof group);
  js_texto_raiz_em(c, ce, "id", groupId, sizeof groupId);
  js_texto_raiz_em(c, ce, "backdropImageUrl", fundo, sizeof fundo);
  if (!group[0]) return 1;
  for (const char *p = js_array(c, ce, "folders"), *pe = NULL; p; p = js_prox(pe)) {
    if (!vagaPasta(count)) return 0;
    pe = js_fim(p); ColFolder *v = &PASTA(count); memset(v, 0, sizeof *v);
    if (!(v->sources = vagaFontes())) return 0;
    snprintf(v->group, sizeof v->group, "%s", group);
    snprintf(v->groupId, sizeof v->groupId, "%s", groupId);
    js_texto_raiz_em(p, pe, "id", v->id, sizeof v->id); js_texto_raiz_em(p, pe, "title", v->title, sizeof v->title);
    js_texto(p, pe, "coverImageUrl", v->cover, sizeof v->cover);
    js_texto(p, pe, "heroBackdropUrl", v->hero, sizeof v->hero);
    snprintf(v->groupBackdrop, sizeof v->groupBackdrop, "%s", fundo);
    js_texto(p, pe, "titleLogoUrl", v->logo, sizeof v->logo);
    // FOCUS GIF (#29). It stays as a URL, like cover/hero/logo: whoever animates it asks the
    // disk cache for the file (tex_arquivo) at the moment the poster gets focus. The field may
    // simply be absent: a folder without animation is the common case, and then `focusGif` stays empty.
    //
    // focusGifEnabled:false TURNS OFF the animation even with the URL present, which is the
    // same rule as tools/import-collections.mjs. Absent counts as on.
    js_texto(p, pe, "focusGifUrl", v->focusGif, sizeof v->focusGif);
    // URL THAT DID NOT FIT (#141): js_texto cuts silently at the field's size, and a cut
    // URL is not a URL: it would download a 404 or something else, and the poster would stay
    // stuck without saying anything. Full to the last byte = cut: it discards and counts it
    // (the line at the end says how many).
    if (strlen(v->focusGif) >= sizeof v->focusGif - 1) { v->focusGif[0] = 0; fGifCortado++; }
    if (strlen(v->cover) >= sizeof v->cover - 1) { v->cover[0] = 0; fGifCortado++; }
    { char b[8]; v->hideTitle = js_bruto(p, pe, "hideTitle", b, sizeof b) && strstr(b, "true") ? 1 : 0; }
    // CARD SHAPE: tileShape, and posterShape as the web accepts it
    // (homeScreen.js reads `item.tileShape || item.posterShape`). Absent becomes square, which
    // is what the web draws for the same folder.
    { char forma[16] = "";
      if (!js_texto(p, pe, "tileShape", forma, sizeof forma))
        js_texto(p, pe, "posterShape", forma, sizeof forma);
      v->forma = col_forma_texto(forma); }
    { char b[8];
      if (js_bruto(p, pe, "focusGifEnabled", b, sizeof b) && strstr(b, "false")) v->focusGif[0] = 0; }
    const char *src = js_array(p, pe, "sources");
    if (!src) src = js_array(p, pe, "catalogSources");
    for (const char *s = src, *se = NULL; s && v->nSources < COL_SOURCE_MAX; s = js_prox(se)) {
      se = js_fim(s); ColSource *a = &v->sources[v->nSources]; char prov[16] = "";
      memset(a, 0, sizeof *a);
      js_texto(s, se, "provider", prov, sizeof prov);
      // Non-addon sources (issue #44): the site's editor writes provider "tmdb"
      // (lists, collections, people/directors, companies, networks or a discover
      // with filters) and "trakt" (public lists). They are not addon catalogues: they carry
      // their own fields and whoever fetches the items is vertudo, through desc_vertudo_fonte.
      // Before this, the folder stayed with nSources==0 and was discarded whole: it was the
      // collection "installed on the site" that never appeared on the TV.
      if (!strcasecmp(prov, "tmdb")) {
        js_texto(s, se, "title", a->title, sizeof a->title);
        js_texto(s, se, "tmdbSourceType", a->tmdbTipo, sizeof a->tmdbTipo);
        a->tmdbId = (long)js_num(s, se, "tmdbId", 0.0);
        js_texto(s, se, "mediaType", a->midia, sizeof a->midia);
        js_texto(s, se, "sortBy", a->ordenar, sizeof a->ordenar);
        js_bruto(s, se, "filters", a->filtros, sizeof a->filtros);
        if (!a->title[0])
          snprintf(a->title, sizeof a->title, "%s", a->tmdbTipo[0] ? a->tmdbTipo : "TMDB");
        snprintf(a->prov, sizeof a->prov, "tmdb"); v->nSources++; continue;
      }
      if (!strcasecmp(prov, "trakt")) {
        js_texto(s, se, "title", a->title, sizeof a->title);
        a->traktLista = (long)js_num(s, se, "traktListId", 0.0);
        js_texto(s, se, "mediaType", a->midia, sizeof a->midia);
        js_texto(s, se, "sortBy", a->ordenar, sizeof a->ordenar);
        js_texto(s, se, "sortHow", a->ordem, sizeof a->ordem);
        if (!a->title[0]) snprintf(a->title, sizeof a->title, "Lista Trakt");
        if (a->traktLista <= 0) { fPulProvedor++; continue; }
        snprintf(a->prov, sizeof a->prov, "trakt"); v->nSources++; continue;
      }
      if (prov[0] && strcasecmp(prov, "addon")) { fPulProvedor++; continue; }
      if (!lerBase(s, se, "addonBaseUrl", a, v->title)) lerBase(s, se, "addon_base_url", a, v->title);
      tirarManifest(a->base);
      js_texto(s, se, "addonId", a->addonId, sizeof a->addonId);
      if (!a->base[0]) baseCabe(a, addons_base_por_id(a->addonId));
      js_texto(s, se, "type", a->type, sizeof a->type);
      if (!js_texto(s, se, "catalogId", a->catId, sizeof a->catId)) js_texto(s, se, "catalog_id", a->catId, sizeof a->catId);
      if (!js_texto(s, se, "title", a->title, sizeof a->title) && !js_texto(s, se, "catalogName", a->title, sizeof a->title))
        snprintf(a->title, sizeof a->title, "%s", a->catId);
      js_texto(s, se, "genre", a->genre, sizeof a->genre);
      if (!strcmp(a->genre, "None")) a->genre[0] = 0;
      // No base BUT with addonId: it enters. The base arrives when the probe reads the manifest.
      if ((a->base[0] || a->addonId[0]) && a->type[0] && a->catId[0]) v->nSources++;
    }
    if (v->nSources && v->title[0]) {
      if (nNovas + v->nSources > COL_FONTES_MAX) return 0;
      nNovas += v->nSources; count++;
    } else {
      if (!v->nSources) fPulSemFonte++; else fPulSemTitulo++;
      if (!fPrimeiraPulada[0] && v->title[0])
        snprintf(fPrimeiraPulada, sizeof fPrimeiraPulada, "%s", v->title);
    }
  }
  return 1;
}

// Xperience background URL with a chosen style: covers/<style>/ which is not
// the default. Only the host and the suffix matter; the style name belongs to the CDN.
static int xperienceEstilo(const char *url) {
  const char *c;
  if (!url || !strstr(url, "cdn.xperience-app.com/")) return 0;
  c = strstr(url, "/covers/");
  if (!c || !strstr(c, ".backdrop.")) return 0;
  return strncmp(c, "/covers/default/", 16) != 0;
}

// "ART OF THE ACCOUNT'S FOLDERS" (Settings, off by default). Off, the account folder that
// matches a package folder keeps the package's curated art (the usual rule, just below). On,
// the cover, background and logo that the account sends win; what the account does not have
// keeps the package's.
//
// Changing the setting redoes the matching at once (col_arte_conta): folders[] already has the
// art from the previous rule, so the package is read again and the last answer from the account,
// kept here, is applied again.
static int arteConta;
static char *ultimoJson;
static int ultimoComConta;

// Only a complete array in a recognized response can replace the account
// snapshot. A missing RPC row, null, or a truncated response is not a deletion.
static const char *jsonEspacos(const char *p) {
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
  return p;
}

static const char *jsonCadeia(const char *p) {
  if (*p++ != '"') return NULL;
  while (*p && *p != '"') {
    if ((unsigned char)*p < 0x20) return NULL;
    if (*p++ != '\\') continue;
    if (!*p) return NULL;
    if (*p == 'u') {
      p++;
      for (int i = 0; i < 4; i++, p++)
        if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') ||
              (*p >= 'A' && *p <= 'F'))) return NULL;
    } else {
      if (!strchr("\"\\/bfnrt", *p)) return NULL;
      p++;
    }
  }
  return *p == '"' ? p + 1 : NULL;
}

// js_fim locates a closing delimiter, but does not validate JSON grammar.
// Validate every value, including fields after collections, before accepting
// an authoritative snapshot or admitting it to the last-good sync cache.
static const char *jsonValor(const char *p, unsigned profundidade) {
  p = jsonEspacos(p);
  if (profundidade > 64) return NULL;
  if (*p == '"') return jsonCadeia(p);
  if (*p == '{' || *p == '[') {
    int objeto = *p++ == '{';
    char fecha = objeto ? '}' : ']';
    p = jsonEspacos(p);
    if (*p == fecha) return p + 1;
    for (;;) {
      if (objeto) {
        if (!(p = jsonCadeia(p))) return NULL;
        p = jsonEspacos(p);
        if (*p++ != ':') return NULL;
      }
      if (!(p = jsonValor(p, profundidade + 1))) return NULL;
      p = jsonEspacos(p);
      if (*p == fecha) return p + 1;
      if (*p++ != ',') return NULL;
      p = jsonEspacos(p);
    }
  }
  if (!strncmp(p, "true", 4)) return p + 4;
  if (!strncmp(p, "false", 5)) return p + 5;
  if (!strncmp(p, "null", 4)) return p + 4;
  if (*p == '-') p++;
  if (*p == '0') p++;
  else {
    if (*p < '1' || *p > '9') return NULL;
    do { p++; } while (*p >= '0' && *p <= '9');
  }
  if (*p == '.') {
    p++;
    if (*p < '0' || *p > '9') return NULL;
    do { p++; } while (*p >= '0' && *p <= '9');
  }
  if (*p == 'e' || *p == 'E') {
    p++;
    if (*p == '+' || *p == '-') p++;
    if (*p < '0' || *p > '9') return NULL;
    do { p++; } while (*p >= '0' && *p <= '9');
  }
  return p;
}

static int jsonCompleto(const char *p) {
  const char *fim = p ? jsonValor(p, 0) : NULL;
  return fim && !*jsonEspacos(fim);
}

// The display-text decoder normalizes escaped whitespace. A JSON snapshot
// needs the exact decoded controls, so invalid controls inside strings cannot
// become valid spaces and an embedded NUL cannot hide a malformed suffix.
static int jsonDecodificar(const char *p, char *saida) {
  p++;
  while (*p != '"') {
    if (*p != '\\') { *saida++ = *p++; continue; }
    p++;
    if (*p == 'u') {
      char hex[5], trecho[15], utf8[8];
      memcpy(hex, p + 1, 4); hex[4] = 0;
      unsigned cp = (unsigned)strtoul(hex, NULL, 16);
      int n = 6;
      if (!cp) return 0;
      if (cp >= 0xD800 && cp <= 0xDBFF && !strncmp(p + 5, "\\u", 2)) {
        memcpy(hex, p + 7, 4);
        unsigned lo = (unsigned)strtoul(hex, NULL, 16);
        if (lo >= 0xDC00 && lo <= 0xDFFF) n = 12;
      }
      trecho[0] = '"'; memcpy(trecho + 1, p - 1, (size_t)n);
      trecho[n + 1] = '"'; trecho[n + 2] = 0;
      if (!js_cadeia(trecho, utf8, sizeof utf8)) return 0;
      size_t k = strlen(utf8); memcpy(saida, utf8, k); saida += k;
      p += n - 1;
    } else {
      char c = *p++;
      switch (c) {
        case 'b': c = '\b'; break;
        case 'f': c = '\f'; break;
        case 'n': c = '\n'; break;
        case 'r': c = '\r'; break;
        case 't': c = '\t'; break;
      }
      *saida++ = c;
    }
  }
  *saida = 0;
  return 1;
}

static const char *valorColecoes(const char *p, const char *nome) {
  if (!p || *p++ != '{') return NULL;
  for (;;) {
    const char *k;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '"') return NULL;
    k = p++;
    while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
    if (!*p) return NULL;
    p++;
    int mesma = (size_t)(p - k) == strlen(nome) && !strncmp(k, nome, (size_t)(p - k));
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p++ != ':') return NULL;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (mesma) return p;
    if (*p == '{' || *p == '[') p = js_fim(p);
    else if (*p == '"') {
      p++;
      while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
      if (*p) p++;
    } else while (*p && *p != ',' && *p != '}') p++;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p++ != ',') return NULL;
  }
}

static int arrayCompleto(const char *p) {
  const char *f, *v;
  if (!p || *p != '[') return 0;
  f = js_fim(p);
  if (!f || f <= p || f[-1] != ']') return 0;
  v = p + 1;
  while (*v && (unsigned char)*v <= ' ') v++;
  if (*v == ']') return 1;
  for (;;) {
    if (*v != '{') return 0;
    v = js_fim(v);
    if (!v || v >= f || v[-1] != '}') return 0;
    while (*v && (unsigned char)*v <= ' ') v++;
    if (*v == ']') return v == f - 1;
    if (*v++ != ',') return 0;
    while (*v && (unsigned char)*v <= ' ') v++;
  }
}

static int prepararResposta(const char *json, char **solto, const char **arrOut) {
  if (!jsonCompleto(json)) return 0;
  while (*json && (unsigned char)*json <= ' ') json++;
  const char *f = js_fim(json);
  if ((*json != '{' && *json != '[') || !f || f <= json ||
      f[-1] != (*json == '{' ? '}' : ']')) return 0;
  const char *resto = f;
  while (*resto && (unsigned char)*resto <= ' ') resto++;
  if (*resto) return 0;
  const char *linha = *json == '[' ? js_raiz_array(json) : json;
  const char *v = linha ? valorColecoes(linha, "\"collections_json\"") : NULL;
  int embrulhado = v != NULL;
  if (v) {
    if (*v == '"') {
      size_t n = strlen(v);
      *solto = malloc(n + 1);
      if (!*solto || !jsonDecodificar(v, *solto)) return 0;
      json = *solto;
      if (!jsonCompleto(json)) return 0;
    } else json = v;
  }
  while (*json && (unsigned char)*json <= ' ') json++;
  f = js_fim(json);
  if ((*json != '{' && *json != '[') || !f || f <= json ||
      f[-1] != (*json == '{' ? '}' : ']')) return 0;
  if (*solto) {
    resto = f;
    while (*resto && (unsigned char)*resto <= ' ') resto++;
    if (*resto) return 0;
  }
  const char *array = *json == '[' ? json : valorColecoes(json, "\"collections\"");
  // An empty outer RPC result contains no saved snapshot. An explicit
  // collections/collections_json empty array is authoritative.
  int explicito = *json != '[' || embrulhado;
  if (!arrayCompleto(array)) return 0;
  const char *primeiro = array + 1;
  while (*primeiro && (unsigned char)*primeiro <= ' ') primeiro++;
  if (*primeiro == ']' && !explicito) return 0;
  // Validate identities and the folder arrays before mutating anything. A
  // response cut between collections must not publish a partial snapshot.
  //
  // THE END OF EACH OBJECT IS FOUND ONCE. js_fim scans the whole object, and this validation called
  // js_fim(p) three times per collection and per folder (plus valorColecoes repeated): profile of
  // tests/sync_aplicar_perf.sh, 60% of the sync cycle's cost was js_fim. On the owner's TV (Mali-G52,
  // A55) the whole cycle weighed 59-95 ms in a single frame, every five minutes.
  for (const char *p = *primeiro == ']' ? NULL : primeiro, *pFim; p; p = js_prox(pFim)) {
    char id[96] = "", titulo[128] = "";
    pFim = js_fim(p);
    js_texto_raiz_em(p, pFim, "id", id, sizeof id);
    js_texto_raiz_em(p, pFim, "title", titulo, sizeof titulo);
    const char *pastas = valorColecoes(p, "\"folders\"");
    if (!id[0] || !titulo[0] || !arrayCompleto(pastas)) {
      return 0;
    }
    for (const char *pf = js_raiz_array(pastas), *pfFim; pf; pf = js_prox(pfFim)) {
      id[0] = titulo[0] = 0;
      pfFim = js_fim(pf);
      js_texto_raiz_em(pf, pfFim, "id", id, sizeof id);
      js_texto_raiz_em(pf, pfFim, "title", titulo, sizeof titulo);
      const char *fontes = valorColecoes(pf, "\"sources\"");
      if (!fontes) fontes = valorColecoes(pf, "\"catalogSources\"");
      if (!id[0] || !titulo[0] || !arrayCompleto(fontes)) return 0;
    }
  }
  // MEASURED on the real account: collections_json is the array itself, not {collections}.
  // js_raiz_array skips the '[' and stops at the first element, as js_array does.
  *arrOut = *primeiro == ']' ? NULL : primeiro;
  return 1;
}

int col_resposta_valida(const char *json) {
  char *solto = NULL;
  const char *arr = NULL;
  int ok = prepararResposta(json, &solto, &arr);
  free(solto);
  return ok;
}

static int definirJson(const char *json) {
  char *solto = NULL;
  int fundosXp = 0, arteDaConta = 0;
  const char *arr = NULL;
  int antes, nConta;
  const char *original = json;
  if (!prepararResposta(json, &solto, &arr)) {
    printf("[collections] missing or incomplete account snapshot retained\n");
    free(solto); return 0;
  }
  int antesTela = count;
  int recarregou = 0;
  // WHAT IS ON SCREEN, before touching anything: it decides at the end whether the Home is rebuilt.
  for (int i = 0; i < count; i++) resolverBases(&PASTA(i));
  unsigned long long assinaturaAntes = assinatura();
  // After a profile switch folders[] is empty: it reloads the package so that the art matching
  // below has something to match with. The review goes back to what it was: what decides whether
  // the home is rebuilt is the result, not this reload.
  if (semConta && arr && dirPacote[0]) {
    unsigned rev = revisao;
    carregarPacote(dirPacote);
    revisao = rev;
    recarregou = 1;
  }
  antes = count;
  // The account sends the SET and the ORDER. But the package carries the same folders
  // (same id: collections.json is generated from the owner's profile) with editorial art, animation
  // frames and curated settings that the account does not have: the local version of the folder is
  // the one that stays, with the account's group and title. Without this, every pull swapped the
  // curated art for the raw CDN cover.
  //
  // ONLY THE HEADERS (~4 KB each): their sources are not read in the matching, the matched folder
  // takes the account's sources. Before, they were 52 KB per folder, 13 MB allocated and copied on
  // every pull with 256 folders.
  ColFolder *antigas = malloc(sizeof(ColFolder) * (size_t)(antes > 0 ? antes : 1));
  if (!antigas) {
    // semConta: the screen only had the extras. It goes back to that.
    if (recarregou) { count = 0; aplicarExtras(); semConta = 1; }
    free(solto); return 0;
  }
  for (int i = 0; i < antes; i++) antigas[i] = PASTA(i);
  count = 0;
  comecarMontagem();
  fPulProvedor = fPulSemFonte = fPulSemTitulo = fPulCheio = fGifCortado = 0;
  fPrimeiraPulada[0] = 0;
  { const char *c = arr, *cFim;
    for (; c && *c == '{'; c = js_prox(cFim)) {
      int c0 = count, f0 = nNovas;
      cFim = js_fim(c);
      if (lerColecaoWeb(c, cFim)) continue;
      // DID NOT FIT: the whole collection goes out, and the log says which. The following ones still
      // try: a smaller collection may fit in what is left.
      { char titulo[128] = "";
        int nPastas = 0;
        const char *p;
        count = c0; nNovas = f0;
        js_texto_raiz_em(c, cFim, "title", titulo, sizeof titulo);
        for (p = js_array(c, cFim, "folders"); p; p = js_prox(js_fim(p))) nPastas++;
        fPulCheio++;
        printf("[colecoes] colecao \"%s\" fora: %d pasta(s) nao cabem (teto de %d pastas e "
               "%d fontes; %d pastas e %d fontes ja dentro)\n",
               titulo, nPastas, COL_MAX, COL_FONTES_MAX, count, nNovas); }
    } }
  fecharMontagem();
  nConta = count;
  // ONE LINE THAT ANSWERS "where is the collection I installed". Each count is a different fix:
  // a provider with no equivalent and lack of resources, a folder without sources and incomplete
  // data on the account side, and a full limit and our own limit.
  if (fPulProvedor || fPulSemFonte || fPulSemTitulo || fPulCheio)
    printf("[colecoes] descartadas: %d fonte(s) de provedor nao-addon, "
           "%d pasta(s) sem fonte utilizavel, %d sem titulo, %d colecao(oes) inteira(s) alem do teto "
           "(%d pastas / %d fontes)%s%s\n",
           fPulProvedor, fPulSemFonte, fPulSemTitulo, fPulCheio, COL_MAX, COL_FONTES_MAX,
           fPrimeiraPulada[0] ? " | primeira: " : "", fPrimeiraPulada);
  if (nConta && antigas) {
    int casadas = 0;
    for (int i = 0; i < count; i++) for (int j = 0; j < antes; j++) {
      if (!antigas[j].local || strcmp(antigas[j].id, PASTA(i).id)) continue;
      ColFolder v = antigas[j];
      snprintf(v.group, sizeof v.group, "%s", PASTA(i).group);
      snprintf(v.groupId, sizeof v.groupId, "%s", PASTA(i).groupId);
      snprintf(v.title, sizeof v.title, "%s", PASTA(i).title);
      // THE SHAPE IS THE ACCOUNT'S: it is a choice made in the web editor, and the package does not
      // have the field.
      v.forma = PASTA(i).forma;
      // Preserve artwork, never stale account membership or source ordering.
      v.nSources = PASTA(i).nSources;
      v.sources = PASTA(i).sources;
      // THE ACCOUNT'S GIF ONLY ENTERS WHERE THERE IS NO LOCAL SEQUENCE, and that does not open an
      // exception to the rule above: the local version has no GIF at all to lose.
      // col_carregar never fills focusGif: in the package the GIF was already turned into
      // 001.jpg..090.jpg at import, and what remains of it is frames+frameDir.
      //
      // So there are two cases, and only one of them changes hands:
      //   frames > 0  - the folder already animates from the curated sequence. It stays as it is.
      //   frames == 0 - there is no animation at all to preserve (117 of the 169
      //                 folders in the package's collections.json are like this, for lack of
      //                 focusGifUrl in the profile at import time).
      //                 Discarding the account's URL here would throw away the only animation
      //                 there is, with nothing in its place.
      if (!v.frames) snprintf(v.focusGif, sizeof v.focusGif, "%s", PASTA(i).focusGif);
      // BACKGROUND CHOSEN IN XPERIENCE (19/09/2026). The CDN now has 17 background
      // styles per brand, in covers/<style>/<folder>.backdrop.webp
      // (3840x2160), and the owner chooses them in Xperience, per folder or for a whole
      // collection. The choice arrives here as heroBackdropUrl. Until then the package's
      // version always won, and the imported hero.jpg IS the "default" background, the flat gradient.
      // A chosen style is an expressed intent: it beats the package, including the cinematic pair, and
      // turns off the editorial mode so the hero draws full-bleed with the brand's logo over it, which is
      // how these backgrounds were made to appear. "default" is not a choice: the package stays, which
      // does not need to download anything.
      if (xperienceEstilo(PASTA(i).hero)) {
        snprintf(v.hero, sizeof v.hero, "%s", PASTA(i).hero);
        v.editorial = 0;
        v.detailHero[0] = 0;
        fundosXp++;
      }
      // ACCOUNT ART ON: field by field, only what the account sent. The account's cover brings its
      // GIF along (the sequence of the package's and the package cover's); the account's background
      // turns off the editorial mode, as Xperience does.
      if (arteConta) {
        int trocou = 0;
        if (PASTA(i).cover[0]) {
          snprintf(v.cover, sizeof v.cover, "%s", PASTA(i).cover);
          snprintf(v.focusGif, sizeof v.focusGif, "%s", PASTA(i).focusGif);
          v.frames = 0;
          trocou = 1;
        }
        if (PASTA(i).hero[0]) {
          snprintf(v.hero, sizeof v.hero, "%s", PASTA(i).hero);
          v.editorial = 0;
          v.detailHero[0] = 0;
          trocou = 1;
        }
        if (PASTA(i).logo[0]) {
          snprintf(v.logo, sizeof v.logo, "%s", PASTA(i).logo);
          trocou = 1;
        }
        arteDaConta += trocou;
      }
      PASTA(i) = v; casadas++; break;
    }
    printf("[colecoes] %d pastas da conta casaram com a arte do pacote, %d com fundo escolhido no Xperience, %d com a arte da conta\n",
           casadas, fundosXp, arteDaConta);
  }
  if (nConta) {
    // ONLY HERE, and not at the function's entry. Bumping on exit would make the home's signature
    // change on EVERY sync cycle, including when the account came back empty and the local folders
    // were kept: a rebuild per cycle, for free, which restarts animations and redoes the focus.
    // HOW MANY HAVE A GIF (#141): "Netflix animates and Apple TV does not" starts here. If the
    // account only sent focusGifUrl for one folder, the rest is not an animation defect. A .gif cover
    // in the URL is only a hint (the decision is by the bytes, see gifcolecao.h); it is counted here so
    // the log answers the common case.
    { int comGif = 0, capaGif = 0;
      for (int i = 0; i < count; i++) {
        if (PASTA(i).focusGif[0]) comGif++;
        else if (strstr(PASTA(i).cover, ".gif") || strstr(PASTA(i).cover, "giphy.com/") ||
                 strstr(PASTA(i).cover, "tenor.com/")) capaGif++;
      }
      printf("[colecoes] %d pastas vindas da conta: %d com focusGifUrl, %d sem ele com capa que parece GIF\n",
             nConta, comGif, capaGif);
      if (fGifCortado)
        printf("[colecoes] %d URL(s) de capa/GIF passavam de 511 bytes e foram descartadas\n", fGifCortado); }
  }
  aplicarExtras();
  for (int i = 0; i < count; i++) resolverBases(&PASTA(i));
  int mudou = count != antesTela || assinatura() != assinaturaAntes;
  if (mudou) revisao++;
  free(antigas);
  semConta = nConta == 0;
  contaAplicada = 1;
  { char *copia = strdup(original);
    if (copia) { free(ultimoJson); ultimoJson = copia; } }
  ultimoComConta = nConta > 0;
  printf("[collections] account snapshot: %d folders, revision=%u, changed=%d\n",
         nConta, revisao, mudou);
  // MEMORIA DO CONJUNTO (#255): blocos de pastas alocados + bloco de fontes.
  { int nb = 0;
    for (int b = 0; b < COL_MAX / COL_BLOCO; b++) nb += blocos[b] != NULL;
    printf("[colecoes] memoria: %d pasta(s) em %d bloco(s) = %lu KB, %d fonte(s) = %lu KB\n",
           count, nb, (unsigned long)(sizeof(ColFolder) * COL_BLOCO * (size_t)nb / 1024),
           nFontes, (unsigned long)(sizeof(ColSource) * (size_t)(nFontes + COL_SOURCE_MAX) / 1024)); }
  free(solto);
  return nConta;
}
int col_definir_json(const char *json) {
  pthread_mutex_lock(&colTrava);
  int n = definirJson(json);
  pthread_mutex_unlock(&colTrava);
  return n;
}

int col_podar_fontes_addon(int (*ausente)(const char *id, const char *base)) {
  int removidas = 0, w = 0;
  if (!ausente) return 0;
  pthread_mutex_lock(&colTrava);
  for (int i = 0; i < count; i++) {
    ColFolder *f = &PASTA(i);
    if (f->extra) { if (w != i) PASTA(w) = *f; w++; continue; }
    int n = 0, antes = f->nSources;
    for (int j = 0; j < antes; j++) {
      ColSource *s = &f->sources[j];
      if (!s->prov[0] && ausente(s->addonId, s->base)) { removidas++; continue; }
      if (n != j) f->sources[n] = *s;
      n++;
    }
    if (n < antes) memset(f->sources + n, 0, sizeof *f->sources * (size_t)(antes - n));
    f->nSources = n;
    if (antes > 0 && !n) continue;
    if (w != i) PASTA(w) = *f;
    w++;
  }
  if (removidas) { count = w; fecharSobras(); revisao++; }
  pthread_mutex_unlock(&colTrava);
  return removidas;
}

void col_arte_conta(int sim) {
  char *j;
  sim = sim ? 1 : 0;
  if (sim == arteConta) return;
  arteConta = sim;
  // No answer from the account (or no package) means no matching to redo: the next
  // col_definir_json already reads the new value.
  if (!ultimoJson || !ultimoComConta || !dirPacote[0]) return;
  j = strdup(ultimoJson);
  if (!j) return;
  pthread_mutex_lock(&colTrava);
  carregarPacote(dirPacote);
  definirJson(j);
  pthread_mutex_unlock(&colTrava);
  free(j);
}

void col_esquecer_perfil(void) {
  pthread_mutex_lock(&colTrava);
  free(ultimoJson);
  ultimoJson = NULL;
  ultimoComConta = 0;
  contaAplicada = 0;
  count = 0;
  semConta = 1;
  aplicarExtras();
  // No folder points to the account's block any more (only the extras remain).
  free(fontesConta); fontesConta = NULL; nFontes = 0;
  revisao++;
  pthread_mutex_unlock(&colTrava);
  printf("[colecoes] troca de perfil: colecoes do perfil anterior fora da tela\n");
}

void col_chave_grupo(const char *group, char *dst, unsigned n) {
  for (int i = 0; i < count; i++)
    if (!strcasecmp(PASTA(i).group, group) && PASTA(i).groupId[0]) {
      snprintf(dst, n, "collection_%s", PASTA(i).groupId); return; }
  snprintf(dst, n, "collection_%s", group);
}

void col_chave_pasta(const ColFolder *f, char *dst, unsigned n) {
  if (!dst || !n) return;
  snprintf(dst, n, "collection_%s", f ? (f->groupId[0] ? f->groupId : f->group) : "");
}

int col_pasta_tipos(int i) {
  int m = 0;
  if (i < 0 || i >= count) return 3;
  for (int s = 0; s < PASTA(i).nSources && s < COL_SOURCE_MAX; s++) {
    const ColSource *o = &PASTA(i).sources[s];
    const char *t = o->prov[0] && o->midia[0] ? o->midia : o->type;
    if (!strcasecmp(t, "movie")) m |= 1;
    else if (!strcasecmp(t, "series") || !strcasecmp(t, "tv")) m |= 2;
    else m |= 3;
  }
  return m ? m : 3;
}

int col_grupo_chave(const char *chave, int *indices, int max) {
  int n = 0;
  for (int i = 0; i < count && n < max; i++) {
    char k[192]; col_chave_pasta(&PASTA(i), k, sizeof k);
    if (!strcmp(k, chave)) indices[n++] = i;
  }
  return n;
}

int col_grupo_forma_chave(const char *chave) {
  int conta[COL_FORMA_N] = {0}, primeiro = -1, melhor;
  for (int i = 0; i < count; i++) {
    char k[192]; col_chave_pasta(&PASTA(i), k, sizeof k);
    int f = PASTA(i).forma;
    if (strcmp(k, chave) || f < 0 || f >= COL_FORMA_N) continue;
    if (primeiro < 0) primeiro = f;
    conta[f]++;
  }
  if (primeiro < 0) return COL_FORMA_PAISAGEM;
  melhor = primeiro;
  for (int i = 0; i < COL_FORMA_N; i++) if (conta[i] > conta[melhor]) melhor = i;
  return melhor;
}

// See colecoes.h. "Looks like an id": it has '_' and no space: the raw catalogue id that the tab
// showed ("streaming_netflix_movies · Movies", Netflix folder, 01/10). A real name with an underscore
// and no space has not been seen.
static int caraDeId(const char *s, const char *catId) {
  if (!s || !s[0]) return 1;
  if (catId && !strcmp(s, catId)) return 1;
  return strchr(s, '_') && !strchr(s, ' ');
}
void col_nome_fonte(const ColSource *s, const char *manifesto, char *dst, unsigned n) {
  const char *nome = "";
  if (!dst || !n) return;
  if (s && !caraDeId(s->title, s->catId)) nome = s->title;
  else if (s && !caraDeId(manifesto, s->catId)) nome = manifesto;
  snprintf(dst, n, "%s", nome);
}

// THE ORDER OF THE FOLDERS IN THE COLLECTION ROW (2.0.5: "besides the row's style, sort them by
// year, alphabetical order, list order or random").
//
// It receives the indices as col_grupo_chave returns them and sorts them IN PLACE. It is
// pure on purpose: the home assembly (home.c) is the only real caller and the test calls it
// directly. The seed comes in as a parameter so that the shuffle is STABLE on screen (once per
// assembly, never per frame) and deterministic in the test. It does not take the collections lock
// for the same reason as col_grupo_chave: it runs on the drawing thread, in the assembly step that
// already read the set.
//
// The folder's YEAR is what its TITLE carries (nv_ano_meta): the folder has no date field, and
// collections of years and awards name their folders with it ("Anos 2000", "Oscar 1998"). Without a
// year at the end, it keeps the order it already had.
static int colAnoPasta(int idx) {
  int a;
  if (idx < 0 || idx >= count) return 0;
  a = nv_ano_meta(PASTA(idx).title);
  // 0 = no year: the lowest of all, which the DESCENDING sort leaves at the end (the chronological
  // order of the collection page uses 9999 because it goes up).
  return a ? a : 0;
}

void col_ordenar_pastas(int *indices, int n, int ordem, unsigned semente) {
  if (!indices || n < 2) return;
  if (ordem == FIL_ORD_ANO) {
    // STABLE DESCENDING insertion (newest first; 9999, no year, at the end): the same criterion as the
    // Timeline (home.c) and the chronological order of the collection page (vertudo.c): two of the same
    // year stay in the order the collection gave them.
    for (int i = 1; i < n; i++) {
      int v = indices[i], j = i;
      while (j > 0 && colAnoPasta(indices[j - 1]) < colAnoPasta(v)) {
        indices[j] = indices[j - 1];
        j--;
      }
      indices[j] = v;
    }
    return;
  }
  if (ordem == FIL_ORD_AZ) {
    // strcasecmp is how titles are compared throughout the app (the alphabetical list in Settings,
    // filCmpFora); stable insertion on it.
    for (int i = 1; i < n; i++) {
      int v = indices[i], j = i;
      while (j > 0 && strcasecmp(PASTA(indices[j - 1]).title, PASTA(v).title) > 0) {
        indices[j] = indices[j - 1];
        j--;
      }
      indices[j] = v;
    }
    return;
  }
  if (ordem == FIL_ORD_ALEATORIA) {
    // Fisher-Yates with a fixed-seed LCG: the assembly's shuffle does not change from one frame to the
    // next, and the test reproduces the same deck. ponytail: a 32-bit LCG is enough for <2048 folders;
    // replace it with something better only if one day the account complains of a "biased" shuffle.
    unsigned r = semente ? semente : 1;
    for (int i = n - 1; i > 0; i--) {
      r = r * 1664525u + 1013904223u;
      int j = (int)((r >> 16) % (unsigned)(i + 1));
      int t = indices[i]; indices[i] = indices[j]; indices[j] = t;
    }
  }
}
