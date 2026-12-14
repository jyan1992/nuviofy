// See listas.h for what each source really delivers. Here is the HOW.
#include "listas.h"
#include "musica.h"
#include "trakt.h"
#include "simklauth.h"
#include "nuvem.h"
#include "descoberta.h"
#include "colecoes.h"
#include "addons.h"
#include "fileiras.h"
#include "dados.h"
#include "perfis.h"
#include "rede.h"
#include "js.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <pthread.h>

#ifndef LST_SO_ITENS
// THE TABLE IS SHARED WITH A NETWORK THREAD, so everything the screen reads goes
// through this lock. It is the same discipline as vtTrava in descoberta.c: the thread
// writes the whole batch at once and the screen never sees half a list.
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static LstLista  tabela[LST_MAX];
static int       nTabela;
static char      aviso[160];
static int       fioVivo;
static unsigned  geracao;          // invalida o resultado de um pedido trocado

// WHAT THIS THREAD WAS ASKED FOR. Copied under the lock before it leaves, so the
// thread never reads a request the person has already changed.
enum { PED_NADA = 0, PED_TRAKT_MINHAS, PED_TRAKT_BUSCA, PED_SIMKL_ITENS };
static char termoBusca[96];

// --------------------------------------------------------------- fixadas

typedef struct {
  int  fonte;
  char id[96];       // traktId as text, colId, or the state of Simkl
  char midia[8];
  int  naHome;
  char titulo[128];
  char autor[64];
} LstFixa;
static LstFixa fixas[LST_FIX_MAX];
static int     nFixas;
static int     fixasLidas;
static int     perfilLido = -1;

const char *lst_arquivo(void) {
  static char nome[64];
  int p = perfis_ativo();
  if (p <= 0) { snprintf(nome, sizeof nome, "listas.txt"); return nome; }
  snprintf(nome, sizeof nome, "listas-p%d.txt", p);
  return nome;
}

// TSV field: tab and line break become a space. A list title with a tab inside
// would split the line in two and the next read would pick up garbage; the same
// guard agenda.c already has.
static void limpo(char *dst, size_t tam, const char *s) {
  size_t i = 0;
  if (!tam) return;
  if (!s) { dst[0] = 0; return; }
  for (; s[i] && i + 1 < tam; i++)
    dst[i] = (s[i] == '\t' || s[i] == '\n' || s[i] == '\r') ? ' ' : s[i];
  dst[i] = 0;
}

// The KEY of a list, which is what survives in the file. The Trakt id is
// numeric, the collection's is text and Simkl's is the state name. One field
// covers all three because they never mix (the source goes on the same line).
static void chaveDe(const LstLista *l, char *dst, size_t n) {
  if (!l) { if (n) dst[0] = 0; return; }
  if (l->fonte == LST_TRAKT)      snprintf(dst, n, "%ld", l->traktId);
  else if (l->fonte == LST_NUVIO) snprintf(dst, n, "%s", l->colId);
  else                            snprintf(dst, n, "%s", l->estado);
}

static const char *nomeFonte(int f) {
  return f == LST_TRAKT ? "trakt" : f == LST_SIMKL ? "simkl" : "nuvio";
}
static int fonteDeNome(const char *s) {
  if (!strcmp(s, "trakt")) return LST_TRAKT;
  if (!strcmp(s, "simkl")) return LST_SIMKL;
  return LST_NUVIO;
}

static void aplicarHome(void);

static void gravarFixas(void) {
  char txt[LST_FIX_MAX * 320 + 256];
  size_t k = 0;
  int i;
  // The comment goes IN THE FILE, for the same reason as fileiras.c: whoever finds it
  // first will be someone debugging another person's TV.
  k += (size_t)snprintf(txt + k, sizeof txt - k,
      "# Listas fixadas na Biblioteca deste perfil.\n"
      "# fonte\\tid\\tmidia\\tnaHome\\ttitulo\\tautor\n");
  for (i = 0; i < nFixas && k + 320 < sizeof txt; i++)
    k += (size_t)snprintf(txt + k, sizeof txt - k, "%s\t%s\t%s\t%d\t%s\t%s\n",
                          nomeFonte(fixas[i].fonte), fixas[i].id,
                          fixas[i].midia[0] ? fixas[i].midia : "-",
                          fixas[i].naHome, fixas[i].titulo, fixas[i].autor);
  dados_gravar(lst_arquivo(), txt);
}

static void lerFixas(void) {
  char *b, *linha, *fim;
  int p = perfis_ativo();
  if (fixasLidas && p == perfilLido) return;
  nFixas = 0; fixasLidas = 1; perfilLido = p;
  b = dados_ler(lst_arquivo());
  if (!b) { aplicarHome(); return; }
  for (linha = b; *linha; linha = fim) {
    char *campo[6]; int c = 0; char *s;
    fim = strchr(linha, '\n');
    if (fim) *fim++ = 0; else fim = linha + strlen(linha);
    if (linha[0] == '#' || !linha[0]) continue;
    campo[c++] = linha;
    for (s = linha; *s && c < 6; s++) if (*s == '\t') { *s = 0; campo[c++] = s + 1; }
    if (c < 5 || nFixas >= LST_FIX_MAX) continue;
    { LstFixa *f = &fixas[nFixas];
      memset(f, 0, sizeof *f);
      f->fonte = fonteDeNome(campo[0]);
      snprintf(f->id, sizeof f->id, "%s", campo[1]);
      if (strcmp(campo[2], "-")) snprintf(f->midia, sizeof f->midia, "%s", campo[2]);
      f->naHome = atoi(campo[3]) ? 1 : 0;
      snprintf(f->titulo, sizeof f->titulo, "%s", campo[4]);
      if (c > 5) snprintf(f->autor, sizeof f->autor, "%s", campo[5]);
      if (f->id[0] && f->titulo[0]) nFixas++; }
  }
  free(b);
  // PROFILE SWITCH: the folders the Home receives are those of the ACTIVE profile.
  // Without reapplying here, whoever switched profiles would keep the rows of the
  // previous profile until reopening the Library.
  aplicarHome();
}

static int acharFixa(const LstLista *l) {
  char ch[96];
  int i;
  if (!l) return -1;
  chaveDe(l, ch, sizeof ch);
  for (i = 0; i < nFixas; i++)
    if (fixas[i].fonte == l->fonte && !strcmp(fixas[i].id, ch)) return i;
  return -1;
}

int lst_fixada(const LstLista *l) { lerFixas(); return acharFixa(l) >= 0; }
int lst_na_home(const LstLista *l) {
  int i;
  lerFixas();
  i = acharFixa(l);
  return i >= 0 && fixas[i].naHome;
}

int lst_alternar_fixada(const LstLista *l) {
  int i;
  lerFixas();
  i = acharFixa(l);
  if (i >= 0) {
    // Unpinning also removes it from the Home: the row existed because the list was
    // pinned here. Leaving the row orphaned would put a line on the Home that no
    // screen knows how to switch off any more.
    memmove(&fixas[i], &fixas[i + 1], sizeof fixas[0] * (size_t)(nFixas - i - 1));
    nFixas--;
    gravarFixas();
    aplicarHome();
    return 0;
  }
  if (nFixas >= LST_FIX_MAX) return 0;
  { LstFixa *f = &fixas[nFixas];
    memset(f, 0, sizeof *f);
    f->fonte = l->fonte;
    chaveDe(l, f->id, sizeof f->id);
    snprintf(f->midia, sizeof f->midia, "%s", l->midia);
    limpo(f->titulo, sizeof f->titulo, l->titulo);
    limpo(f->autor, sizeof f->autor, l->autor);
    nFixas++; }
  gravarFixas();
  return 1;
}

int lst_aceita_home(const LstLista *l, const char **porque) {
  if (porque) *porque = "";
  if (!l) return 0;
  if (l->fonte == LST_SIMKL) {
    // See listas.h: the collection row knows how to ask for addon catalog, TMDB and
    // Trakt. There is no Simkl provider in descoberta.c, and inventing one here would
    // be a second row mechanism to maintain.
    if (porque) *porque = "A Home ainda não busca listas do Simkl";
    return 0;
  }
  if (l->fonte == LST_TRAKT && l->traktId <= 0) {
    if (porque) *porque = "Esta lista não tem id no Trakt";
    return 0;
  }
  if (l->fonte == LST_TRAKT && !nuvem_trakt_cliente()[0]) {
    if (porque) *porque = "Este pacote não tem a chave do Trakt";
    return 0;
  }
  return 1;
}

// THE LIST BECOMES A COLLECTION FOLDER. There is no new format: it is the same ColSource
// that colecoes.c builds when the site editor saves provider "trakt", which is why
// desc_vertudo_fonte fetches the items without a single new line of code.
#define LST_GRUPO_HOME "Minhas listas"

static void aplicarHome(void) {
  // static: there were LST_FIX_MAX folders of 52 KB ON THE STACK (1.2 MB). With the sources
  // moved out of the folder (#255) each one is ~4 KB, and col_extra_definir copies the source.
  static ColFolder pastas[LST_FIX_MAX];
  static ColSource fontes[LST_FIX_MAX];
  int n = 0, i;
  for (i = 0; i < nFixas && n < LST_FIX_MAX; i++) {
    ColFolder *v;
    if (!fixas[i].naHome || fixas[i].fonte != LST_TRAKT) continue;
    v = &pastas[n];
    memset(v, 0, sizeof *v);
    memset(&fontes[n], 0, sizeof fontes[n]);
    v->sources = &fontes[n];
    snprintf(v->group, sizeof v->group, "%s", LST_GRUPO_HOME);
    snprintf(v->groupId, sizeof v->groupId, "%s", "listas_fixadas");
    snprintf(v->id, sizeof v->id, "lista_trakt_%s", fixas[i].id);
    snprintf(v->title, sizeof v->title, "%s", fixas[i].titulo);
    { ColSource *s = &v->sources[0];
      snprintf(s->prov, sizeof s->prov, "trakt");
      s->traktLista = atol(fixas[i].id);
      snprintf(s->title, sizeof s->title, "%s", fixas[i].titulo);
      snprintf(s->midia, sizeof s->midia, "%s",
               fixas[i].midia[0] ? fixas[i].midia : "MOVIE");
      snprintf(s->ordenar, sizeof s->ordenar, "rank");
      snprintf(s->ordem, sizeof s->ordem, "asc");
      v->nSources = 1; }
    n++;
  }
  col_extra_definir(pastas, n);
}

int lst_alternar_home(const LstLista *l) {
  int i;
  const char *porque;
  if (!lst_aceita_home(l, &porque)) return 0;
  lerFixas();
  // Taking it to the Home IMPLIES pinning: the folder the Home draws is built from the
  // file's line, and without the line there is nothing to build.
  i = acharFixa(l);
  if (i < 0) { if (!lst_alternar_fixada(l)) return 0; i = acharFixa(l); }
  if (i < 0) return 0;
  fixas[i].naHome = !fixas[i].naHome;
  gravarFixas();
  if (l->fonte == LST_NUVIO) {
    // The Nuvio folder IS already a collection and already has its own row on the Home,
    // the one for its GROUP. What changes is the on/off of that row in fileiras.c, which
    // is where that choice lives for every other row on the home. Creating a second row
    // for the same folder would show it twice.
    char chave[192] = "";
    int j, k;
    for (j = 0; j < col_n(); j++) {
      const ColFolder *f = col_folder(j);
      if (f && !strcmp(f->id, l->colId)) {
        col_chave_grupo(f->group, chave, sizeof chave); break; }
    }
    for (k = 0; chave[0] && k < fil_n(); k++) {
      if (strcmp(fil_chave(k), chave)) continue;
      if (fixas[i].naHome) { int e = 0; fil_adicionar(k, &e); }
      else                   fil_remover(k);
      break;
    }
  } else aplicarHome();
  return fixas[i].naHome;
}

void lst_iniciar(void) {
  fixasLidas = 0;
  lerFixas();
  aplicarHome();
}

void lst_esquecer(void) {
  pthread_mutex_lock(&trava);
  nTabela = 0; aviso[0] = 0; geracao++;
  pthread_mutex_unlock(&trava);
  nFixas = 0; fixasLidas = 0; perfilLido = -1;
  col_extra_definir(NULL, 0);
}

void lst_esquecer_conta(void) {
  // Erase BEFORE freeing the memory: lst_arquivo() depends on perfis_ativo(),
  // which still holds here, and not on what was left in `perfilLido`.
  dados_apagar(lst_arquivo());
  lst_esquecer();
}

// ------------------------------------------------------------ leitura JSON

// RAW VALUE OF A DEPTH-1 KEY, not js_bruto.
//
// js_bruto matches the FIRST occurrence of the name in the text, which is right for the
// shallow documents it was made for and wrong here: the Trakt list object has "ids" at the
// root and ANOTHER "ids" inside "user", and the order of fields in the response is not an
// API contract. If the order changed, the list id would become the owner's slug, silently,
// because the symptom would be a list that opens empty. This is the same reason
// js_texto_raiz_em exists.
//
// It requires ':' after the name: without it `{"type":"list","list":{...}}` would match
// the VALUE "list" before reaching the key.
static int brutoRaiz(const char *ini, const char *fim, const char *chave,
                     char *dst, size_t tam) {
  const char *p;
  size_t nChave;
  int prof = 0;
  if (!ini || !chave || !dst || !tam) return 0;
  dst[0] = 0;
  nChave = strlen(chave);
  p = strchr(ini, '{');
  if (!p || (fim && p >= fim)) return 0;
  for (; *p && (!fim || p < fim); p++) {
    if (*p == '"') {
      const char *i2 = p + 1, *q = i2, *v, *f;
      size_t n;
      while (*q && *q != '"') q += (*q == '\\' && q[1]) ? 2 : 1;
      if (prof != 1 || (size_t)(q - i2) != nChave || strncmp(i2, chave, nChave)) {
        p = *q ? q : q - 1;
        continue;
      }
      v = q + 1;
      while (*v == ' ' || *v == '\n' || *v == '\t' || *v == '\r') v++;
      if (*v != ':') { p = *q ? q : q - 1; continue; }
      for (v++; *v == ' ' || *v == '\n' || *v == '\t' || *v == '\r'; v++) ;
      if (*v == '{' || *v == '[') f = js_fim(v);
      else if (*v == '"') {
        const char *r = v + 1;
        while (*r && *r != '"') r += (*r == '\\' && r[1]) ? 2 : 1;
        f = *r ? r + 1 : r;
      } else { const char *r = v;
        while (*r && *r != ',' && *r != '}' && *r != ']') r++; f = r; }
      n = (size_t)(f - v);
      if (n + 1 > tam) return 0;
      memcpy(dst, v, n);
      dst[n] = 0;
      return 1;
    }
    if (*p == '{' || *p == '[') prof++;
    else if (*p == '}' || *p == ']') { if (--prof <= 0) break; }
  }
  return 0;
}

// A TRAKT LIST OBJECT -> LstLista. It serves all three formats because they carry the
// SAME object; what changes is the envelope around it.
static int lerListaTrakt(const char *p, const char *f, LstLista *d) {
  memset(d, 0, sizeof *d);
  d->fonte = LST_TRAKT;
  d->curtidas = -1;
  d->itens = -1;
  js_texto_raiz_em(p, f, "name", d->titulo, sizeof d->titulo);
  if (!d->titulo[0]) return 0;
  js_texto_raiz_em(p, f, "description", d->descricao, sizeof d->descricao);
  // `ids` AND `user` are sibling objects and both have "slug". The numeric id lives in
  // ids.trakt; the owner's nickname lives in user.username. Reading them with raw js_num/
  // js_texto would match whichever came first in the text, so each one is read INSIDE its
  // own object.
  { char ids[256] = "";
    if (brutoRaiz(p, f, "ids", ids, sizeof ids))
      d->traktId = (long)js_num(ids, ids + strlen(ids), "trakt", 0.0); }
  { char usr[400] = "";
    if (brutoRaiz(p, f, "user", usr, sizeof usr)) {
      const char *uf = usr + strlen(usr);
      if (!js_texto_raiz_em(usr, uf, "username", d->autor, sizeof d->autor))
        js_texto(usr, uf, "slug", d->autor, sizeof d->autor); } }
  d->itens    = (int)js_num(p, f, "item_count", -1.0);
  d->curtidas = (int)js_num(p, f, "likes", -1.0);
  if (d->curtidas < 0) d->curtidas = (int)js_num(p, f, "like_count", -1.0);
  // MEDIA TYPE: the Trakt list mixes movies and series, and /lists/<id>/items takes ONE
  // type at a time (and that is how descoberta.c already builds the URL). The default is
  // movie and the screen offers the switch; inventing "both" here would promise what the
  // search path does not do.
  snprintf(d->midia, sizeof d->midia, "MOVIE");
  return 1;
}

int lst_ler_trakt(const char *json, int envelope) {
  const char *p;
  int n = 0;
  if (!json) return 0;
  p = *json == '[' ? js_raiz_array(json) : NULL;
  for (; p && *p == '{' && n < LST_MAX; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    if (envelope) {
      char dentro[1600];
      if (!brutoRaiz(p, f, "list", dentro, sizeof dentro)) continue;
      if (lerListaTrakt(dentro, dentro + strlen(dentro), &tabela[n])) n++;
    } else if (lerListaTrakt(p, f, &tabela[n])) n++;
  }
  nTabela = n;
  return n;
}

// SIMKL ITEMS. The envelope is {"movies":[{"movie":{...}}]} or
// {"shows":[{"show":{...}}]}; what matters in the item is the title, the year and the
// ids.imdb. With the imdb, trakt_enfeitar_lote resolves art and synopsis through
// Cinemeta with no credential at all, which is the same path as the "Continuar
// assistindo" row.
int lst_ler_simkl_itens(const char *json, int serie, CatItem *dst, int max) {
  // Anime is a separate Simkl endpoint; anime_type selects Movies or TV.
  static const char *vetores[] = { "movies", "shows", "anime" };
  static const char *chaves[]  = { "movie", "show", "anime" };
  const char *p;
  int n = 0, k;
  if (!json || !dst) return 0;
  for (k = 0; k < 3 && n < max; k++)
  for (p = js_array(json, NULL, vetores[k]); p && *p == '{' && n < max;
       p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    if (k != 2 && k != (serie ? 1 : 0)) continue;
    char obj[900] = "";
    const char *oi = p, *of = f;
    CatItem *d = &dst[n];
    char imdb[32] = "";
    if (brutoRaiz(p, f, chaves[k], obj, sizeof obj) ||
        (k == 2 && brutoRaiz(p, f, "show", obj, sizeof obj))) {
      oi = obj; of = obj + strlen(obj);
    }
    if (k == 2) {
      char animeTipo[24] = "";
      js_texto_raiz_em(oi, of, "anime_type", animeTipo, sizeof animeTipo);
      if ((!strcmp(animeTipo, "movie")) == !!serie) continue;
    }
    memset(d, 0, sizeof *d);
    js_texto_raiz_em(oi, of, "title", d->titulo, sizeof d->titulo);
    { char ids[300] = "";
      if (brutoRaiz(oi, of, "ids", ids, sizeof ids)) {
        js_texto(ids, ids + strlen(ids), "imdb", imdb, sizeof imdb);
        d->tmdb = (long)js_num(ids, NULL, "tmdb", 0);
        if (!imdb[0] && d->tmdb > 0)
          snprintf(imdb, sizeof imdb, "tmdb:%ld", d->tmdb);
        if (!imdb[0]) {
          long id = (long)js_num(ids, NULL, "simkl", 0);
          if (id > 0) snprintf(imdb, sizeof imdb, "simkl:%ld", id);
        }
      } }
    if (!d->titulo[0]) continue;
    snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
    snprintf(d->tipo, sizeof d->tipo, "%s", serie ? "series" : "movie");
    { int ano = (int)js_num(oi, of, "year", 0.0);
      if (ano > 1800) snprintf(d->meta, sizeof d->meta, "%d", ano); }
    n++;
  }
  return n;
}

// ------------------------------------------------------------ fontes locais

// NUVIO: the account's collection folders. Zero requests: they are already in memory
// (sync_pull_collections -> col_definir_json). One folder per list, with the GROUP
// as author: that is how the person recognizes where it came from in the account.
static int montarNuvio(void) {
  int i, n = 0;
  for (i = 0; i < col_n() && n < LST_MAX; i++) {
    const ColFolder *f = col_folder(i);
    LstLista *d;
    if (!f || !f->title[0] || !f->nSources) continue;
    // The folder THIS SCREEN created for the Home does not come back as a "Nuvio list":
    // it is a Trakt list pinned here, and it would appear twice.
    if (!strcmp(f->group, LST_GRUPO_HOME)) continue;
    d = &tabela[n];
    memset(d, 0, sizeof *d);
    d->fonte = LST_NUVIO;
    d->itens = -1;
    d->curtidas = -1;
    snprintf(d->titulo, sizeof d->titulo, "%s", f->title);
    snprintf(d->autor, sizeof d->autor, "%s", f->group);
    snprintf(d->colId, sizeof d->colId, "%s", f->id);
    n++;
  }
  if (n < LST_MAX) {
    LstLista *d = &tabela[n++];
    memset(d, 0, sizeof *d);
    d->fonte = LST_NUVIO;
    snprintf(d->titulo, sizeof d->titulo, "Músicas");
    snprintf(d->colId, sizeof d->colId, "musicas");
    d->curtidas = -1;
    MusSalva saved[MUS_GUARDADAS_MAX];
    d->itens = mus_listar(saved, MUS_GUARDADAS_MAX);
  }
  nTabela = n;
  if (!n) snprintf(aviso, sizeof aviso,
                   "Nenhuma coleção na sua conta Nuvio ainda");
  return n;
}

// SIMKL: the five watching states. There is no request to LIST them: the states are fixed
// in the API; only the one the person opens is downloaded.
static const struct { const char *estado; const char *rotulo; } SMK[] = {
  { "watching",    "Assistindo" },
  { "plantowatch", "Quero assistir" },
  { "completed",   "Concluídos" },
  { "hold",        "Em pausa" },
  { "dropped",     "Abandonados" },
};
static int montarSimkl(void) {
  int i, n = 0;
  if (!simklauth_token()[0]) {
    nTabela = 0;
    snprintf(aviso, sizeof aviso,
             "Conecte sua conta do Simkl em Ajustes para ver estas listas");
    return 0;
  }
  for (i = 0; i < (int)(sizeof SMK / sizeof SMK[0]); i++) {
    LstLista *d = &tabela[n++];
    memset(d, 0, sizeof *d);
    d->fonte = LST_SIMKL;
    d->itens = -1;
    d->curtidas = -1;
    snprintf(d->titulo, sizeof d->titulo, "%s", SMK[i].rotulo);
    snprintf(d->estado, sizeof d->estado, "%s", SMK[i].estado);
    snprintf(d->midia, sizeof d->midia, "MOVIE");
  }
  nTabela = n;
  return n;
}

static int montarFixadas(void) {
  int i, n = 0;
  lerFixas();
  for (i = 0; i < nFixas && n < LST_MAX; i++) {
    LstLista *d = &tabela[n++];
    memset(d, 0, sizeof *d);
    d->fonte = fixas[i].fonte;
    d->itens = -1;
    d->curtidas = -1;
    snprintf(d->titulo, sizeof d->titulo, "%s", fixas[i].titulo);
    snprintf(d->autor, sizeof d->autor, "%s", fixas[i].autor);
    snprintf(d->midia, sizeof d->midia, "%s", fixas[i].midia);
    if (fixas[i].fonte == LST_TRAKT)      d->traktId = atol(fixas[i].id);
    else if (fixas[i].fonte == LST_NUVIO) snprintf(d->colId, sizeof d->colId, "%s", fixas[i].id);
    else                                  snprintf(d->estado, sizeof d->estado, "%s", fixas[i].id);
  }
  nTabela = n;
  if (!n) snprintf(aviso, sizeof aviso,
                   "Nada fixado ainda. Abra uma lista e escolha Fixar na Biblioteca.");
  return n;
}

// ------------------------------------------------------------ fio de rede

static void escapar(const char *s, char *dst, size_t n) {
  size_t k = 0;
  for (; *s && k + 4 < n; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') dst[k++] = (char)c;
    else { snprintf(dst + k, n - k, "%%%02X", c); k += 3; }
  }
  dst[k] = 0;
}

typedef struct {
  unsigned geracao;
  uint64_t sessao;
  int qual;
  char termo[96], aut[200], chave[200];
} ListaTarefa;

static void *fioListas(void *u) {
  ListaTarefa *t = u;
  char url[300], termo[300], *corpo = NULL;
  int qual = t->qual;
  escapar(t->termo, termo, sizeof termo);
  if (perfis_sessao_atual(t->sessao)) {
    if (qual == PED_TRAKT_MINHAS && t->aut[0]) {
      const char *cab[] = { t->aut, "trakt-api-version: 2", t->chave, NULL };
      corpo = rede_baixar_com("https://api.trakt.tv/users/me/lists", 15, cab);
    } else if (qual != PED_TRAKT_MINHAS && t->chave[0]) {
      const char *cab[] = { "trakt-api-version: 2", t->chave, NULL };
      if (termo[0])
        snprintf(url, sizeof url, "https://api.trakt.tv/search/list?query=%s&limit=%d", termo, LST_MAX);
      else snprintf(url, sizeof url, "https://api.trakt.tv/lists/trending?limit=%d", LST_MAX);
      corpo = rede_baixar_com(url, 15, cab);
    }
  }
  // Publishing and session switching exclude each other; the network never holds this lock.
  if (perfis_sessao_travar(t->sessao)) {
    pthread_mutex_lock(&trava);
    if (t->geracao == geracao) {
      nTabela = 0;
      if (corpo) lst_ler_trakt(corpo, qual != PED_TRAKT_MINHAS);
      if (!nTabela) {
        if (qual == PED_TRAKT_MINHAS)
          snprintf(aviso, sizeof aviso, "%s", t->aut[0]
            ? "Você ainda não criou listas no Trakt"
            : "Conecte sua conta do Trakt em Ajustes para ver suas listas");
        else snprintf(aviso, sizeof aviso, "%s", t->chave[0]
            ? "Nenhuma lista pública para este termo" : "Este pacote não tem a chave do Trakt");
      }
      fioVivo = 0;
    }
    pthread_mutex_unlock(&trava);
    perfis_sessao_destravar();
  }
  free(corpo); memset(t, 0, sizeof *t); free(t);
  return NULL;
}

static void disparar(int qual) {
  pthread_t fio;
  ListaTarefa *t = calloc(1, sizeof *t);
  uint64_t sessao = perfis_sessao_geracao();
  if (!t || !perfis_sessao_travar(sessao)) { free(t); return; }
  t->qual = qual; t->sessao = sessao;
  // Capture the identity and the request BEFORE creating the thread. A late thread
  // must not read the credentials or the generation of the next request.
  if (qual == PED_TRAKT_MINHAS) {
    const char *cab[4];
    trakt_cabecalhos(cab, t->aut, sizeof t->aut, t->chave, sizeof t->chave);
  } else if (nuvem_trakt_cliente()[0]) {
    snprintf(t->chave, sizeof t->chave, "trakt-api-key: %s", nuvem_trakt_cliente());
  }
  pthread_mutex_lock(&trava);
  t->geracao = ++geracao;
  snprintf(t->termo, sizeof t->termo, "%s", termoBusca);
  nTabela = 0; aviso[0] = 0; fioVivo = 1;
  if (pthread_create(&fio, NULL, fioListas, t) != 0) {
    fioVivo = 0; memset(t, 0, sizeof *t); free(t);
  } else pthread_detach(fio);
  pthread_mutex_unlock(&trava);
  perfis_sessao_destravar();
}

void lst_pedir(int fonte) {
  pthread_mutex_lock(&trava);
  aviso[0] = 0; nTabela = 0; geracao++;
  pthread_mutex_unlock(&trava);
  if (fonte == LST_NUVIO)      { montarNuvio(); return; }
  if (fonte == LST_SIMKL)      { montarSimkl(); return; }
  disparar(PED_TRAKT_MINHAS);
}

void lst_buscar(const char *termo) {
  pthread_mutex_lock(&trava);
  snprintf(termoBusca, sizeof termoBusca, "%s", termo ? termo : "");
  pthread_mutex_unlock(&trava);
  disparar(PED_TRAKT_BUSCA);
}

void lst_pedir_fixadas(void) {
  pthread_mutex_lock(&trava);
  aviso[0] = 0; geracao++;
  pthread_mutex_unlock(&trava);
  montarFixadas();
}

int lst_carregando(void) {
  int v;
  pthread_mutex_lock(&trava); v = fioVivo; pthread_mutex_unlock(&trava);
  return v;
}
int lst_n(void) {
  int v;
  pthread_mutex_lock(&trava); v = nTabela; pthread_mutex_unlock(&trava);
  return v;
}
// A COPY, not a pointer to the table: the network thread replaces `tabela` as a whole under
// the lock, and a raw pointer would live until the next batch arrived in the middle of a
// frame. The ring of four exists because `lst_lista(0)` and `lst_lista(1)` in the SAME
// expression are normal for whoever draws and compares two lists; with a single slot, both
// pointers would point to the second. This is not theory: it is what the test caught.
// The value is valid until the FIFTH following call.
const LstLista *lst_lista(int i) {
  static LstLista anel[4];
  static int vez;
  const LstLista *r = NULL;
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nTabela) {
    anel[vez] = tabela[i];
    r = &anel[vez];
    vez = (vez + 1) & 3;
  }
  pthread_mutex_unlock(&trava);
  return r;
}
const char *lst_aviso(void) {
  static char copia[160];
  pthread_mutex_lock(&trava);
  snprintf(copia, sizeof copia, "%s", aviso);
  pthread_mutex_unlock(&trava);
  return copia;
}

#endif
// ------------------------------------------------------------ itens da lista

static pthread_mutex_t itTrava = PTHREAD_MUTEX_INITIALIZER;
static CatItem *itens;
static int      nItens, itFioVivo, itSimkl;
static unsigned itGeracao;
static int      itInjetado;   // so os testes (lst_teste_itens)
static char     itEstado[16], itMidia[8];

#ifndef LST_SO_ITENS
typedef struct {
  unsigned geracao;
  uint64_t sessao;
  char estado[16], midia[8], cid[200], nome[120], token[1024];
} SimklTarefa;

static char *fioSimklBaixar(const char *caminho, const SimklTarefa *t,
                            const char *const *cab) {
  char url[500];
  snprintf(url, sizeof url,
           "https://api.simkl.com%s?client_id=%s&app-name=%s"
           "&app-version=1.0.1&extended=full",
           caminho, t->cid, t->nome);
  return rede_baixar_com(url, 20, cab);
}

static void *fioSimkl(void *u) {
  SimklTarefa *t = u;
  char url[40], aut[1100];
  const char *cab[3];
  CatItem *lote = NULL;
  int n = 0, serie = !strcasecmp(t->midia, "TV");
  snprintf(url, sizeof url, "/sync/all-items/%s/%s", serie ? "shows" : "movies",
           t->estado);
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", t->token);
  cab[0] = aut; cab[1] = "Accept: application/json"; cab[2] = NULL;
  // All-items returns a complete snapshot. Size storage from the response,
  // including anime's usual "show" envelope, rather than truncating at 120.
  for (int part = 0; part < 2; part++) {
    if (part) snprintf(url, sizeof url, "/sync/all-items/anime/%s", t->estado);
    char *corpo = perfis_sessao_atual(t->sessao) ? fioSimklBaixar(url, t, cab) : NULL;
    if (!corpo) { free(lote); lote = NULL; n = 0; break; }
    int count = 0;
    static const char *keys[] = {"movies", "shows", "anime"};
    for (int k = 0; k < 3; k++)
      for (const char *p = js_array(corpo, NULL, keys[k]); p && *p == '{'; p = js_prox(js_fim(p))) count++;
    CatItem *grown = count ? realloc(lote, sizeof *lote * (size_t)(n + count)) : lote;
    if (count && !grown) { free(corpo); free(lote); lote = NULL; n = 0; break; }
    lote = grown;
    if (count) n += lst_ler_simkl_itens(corpo, serie, lote + n, count);
    free(corpo);
  }
  // Enrichment may compact unsupported IDs. Enrich copies so metadata failure
  // cannot remove account entries or merge distinct Simkl titles by IMDb.
  CatItem *enriched = malloc(sizeof *enriched * 32);
  for (int i = 0; enriched && i < n && perfis_sessao_atual(t->sessao); i += 32) {
    int end = n - i < 32 ? n - i : 32, count = 0;
    for (int j = 0; j < end; j++)
      if (!strncmp(lote[i + j].imdb, "tt", 2)) enriched[count++] = lote[i + j];
    if (count) count = trakt_enfeitar_lote_sessao(enriched, count, t->sessao);
    for (int j = 0; j < end; j++)
      for (int k = 0; k < count; k++)
        if (!strcmp(lote[i + j].imdb, enriched[k].imdb)) { lote[i + j] = enriched[k]; break; }
  }
  free(enriched);
  if (perfis_sessao_travar(t->sessao)) {
    pthread_mutex_lock(&itTrava);
    if (t->geracao == itGeracao) {
      free(itens); itens = lote; lote = NULL;
      nItens = n; itFioVivo = 0;
    }
    pthread_mutex_unlock(&itTrava);
    perfis_sessao_destravar();
  }
  free(lote); memset(t, 0, sizeof *t); free(t);
  return NULL;
}
#endif

void lst_abrir(const LstLista *l, const char *midia) {
  ColSource s;
  if (!l || itInjetado) return;
  pthread_mutex_lock(&itTrava);
  nItens = 0; itGeracao++;
  itSimkl = (l->fonte == LST_SIMKL);
  snprintf(itEstado, sizeof itEstado, "%s", l->estado);
  snprintf(itMidia, sizeof itMidia, "%s", midia && midia[0] ? midia : l->midia);
  pthread_mutex_unlock(&itTrava);

  if (l->fonte == LST_NUVIO && !strcmp(l->colId, "musicas")) {
    MusSalva saved[MUS_GUARDADAS_MAX];
    int n = mus_listar(saved, MUS_GUARDADAS_MAX);
    CatItem *copy = n ? calloc((size_t)n, sizeof *copy) : NULL;
    if (n && !copy) return;
    for (int i = 0; i < n; i++) {
      snprintf(copy[i].imdb, sizeof copy[i].imdb, "%s", saved[i].imdb);
      snprintf(copy[i].titulo, sizeof copy[i].titulo, "%s", saved[i].titulo);
      snprintf(copy[i].tipo, sizeof copy[i].tipo, "%s", saved[i].temp ? "series" : "movie");
    }
    pthread_mutex_lock(&itTrava);
    free(itens); itens = copy; nItens = n; itSimkl = 1;
    pthread_mutex_unlock(&itTrava);
    return;
  }
  if (l->fonte == LST_SIMKL) {
#ifndef LST_SO_ITENS
    pthread_t fio;
    SimklTarefa *t = calloc(1, sizeof *t);
    uint64_t sessao = perfis_sessao_geracao();
    if (!t || !perfis_sessao_travar(sessao)) { free(t); return; }
    t->sessao = sessao;
    nuvem_url_escapar(nuvem_simkl_cliente(), t->cid, sizeof t->cid);
    nuvem_url_escapar(nuvem_simkl_app()[0] ? nuvem_simkl_app() : "nuvio",
                      t->nome, sizeof t->nome);
    snprintf(t->token, sizeof t->token, "%s", simklauth_token());
    pthread_mutex_lock(&itTrava);
    t->geracao = itGeracao;
    snprintf(t->estado, sizeof t->estado, "%s", itEstado);
    snprintf(t->midia, sizeof t->midia, "%s", itMidia);
    itFioVivo = 1;
    if (pthread_create(&fio, NULL, fioSimkl, t) != 0) {
      itFioVivo = 0; memset(t, 0, sizeof *t); free(t);
    } else pthread_detach(fio);
    pthread_mutex_unlock(&itTrava);
    perfis_sessao_destravar();
#endif
    return;
  }

  memset(&s, 0, sizeof s);
  if (l->fonte == LST_TRAKT) {
    snprintf(s.prov, sizeof s.prov, "trakt");
    s.traktLista = l->traktId;
    snprintf(s.title, sizeof s.title, "%s", l->titulo);
    snprintf(s.midia, sizeof s.midia, "%s", midia && midia[0] ? midia : l->midia);
    snprintf(s.ordenar, sizeof s.ordenar, "rank");
    snprintf(s.ordem, sizeof s.ordem, "asc");
    desc_vertudo_fonte(&s);
    return;
  }
  // NUVIO: the folder already has its sources. The first is the one the collection screen
  // (vertudo.c) would also open: same rule, same result.
  { int i;
    for (i = 0; i < col_n(); i++) {
      const ColFolder *f = col_folder(i);
      if (!f || strcmp(f->id, l->colId) || !f->nSources) continue;
      if (f->sources[0].prov[0]) desc_vertudo_fonte(&f->sources[0]);
      // Empty base = did not fit in the source shortcut (colecoes.c): the whole one is in the
      // addons table.
      else desc_vertudo_filtro(f->sources[0].base[0] ? f->sources[0].base
                               : addons_base_por_id(f->sources[0].addonId), f->sources[0].type,
                               f->sources[0].catId, f->sources[0].genre);
      return;
    } }
}

// TEST/CAPTURE HOOK: puts `n` items as if the open list had downloaded them, and makes
// lst_abrir leave them alone. Without any network a list has no items, and the summary
// of the context menu (ctxmenu.c) can only be judged with them on screen.
void lst_teste_itens(const CatItem *v, int n) {
  CatItem *copy = n > 0 ? malloc(sizeof *copy * (size_t)n) : NULL;
  if (n > 0 && !copy) return;
  if (n > 0) memcpy(copy, v, sizeof *copy * (size_t)n);
  pthread_mutex_lock(&itTrava);
  free(itens); itens = copy;
  nItens = n; itSimkl = 1; itInjetado = n > 0; itGeracao++;
  pthread_mutex_unlock(&itTrava);
}

int lst_itens_n(void) {
  int v;
  pthread_mutex_lock(&itTrava);
  v = itSimkl ? nItens : -1;
  pthread_mutex_unlock(&itTrava);
  // #366: the Library shows the list received, not the projection of discovery.
  return v >= 0 ? v : desc_vertudo_n_bruto();
}

int lst_item(int i, CatItem *dst) {
  int simkl, ok = 0;
  pthread_mutex_lock(&itTrava);
  simkl = itSimkl;
  if (simkl && dst && i >= 0 && i < nItens) { *dst = itens[i]; ok = 1; }
  pthread_mutex_unlock(&itTrava);
  if (simkl) return ok;
  return desc_vertudo_item_bruto(i, dst);
}

int lst_itens_carregando(void) {
  int v;
  pthread_mutex_lock(&itTrava);
  v = itSimkl ? itFioVivo : -1;
  pthread_mutex_unlock(&itTrava);
  return v >= 0 ? v : desc_vertudo_carregando();
}

void lst_itens_mais(void) {
  int simkl;
  pthread_mutex_lock(&itTrava);
  simkl = itSimkl;
  pthread_mutex_unlock(&itTrava);
  if (!simkl) desc_vertudo_mais();
}

#ifndef LST_SO_ITENS
void lst_abrir_sessao(void) {
  lst_esquecer();
  pthread_mutex_lock(&trava);
  termoBusca[0] = 0; fioVivo = 0;
  pthread_mutex_unlock(&trava);
  pthread_mutex_lock(&itTrava);
  free(itens); itens = NULL;
  itGeracao++; nItens = itFioVivo = itSimkl = itInjetado = 0;
  itEstado[0] = itMidia[0] = 0;
  pthread_mutex_unlock(&itTrava);
  lst_iniciar();
}
#endif
