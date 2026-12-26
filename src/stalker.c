#include "stalker.h"
#include "iptvid.h"
#include "rede.h"
#include "js.h"
#include "dados.h"
#include "perfis.h"
#include "perfisessao.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>

#define ST_ARQ_FMT     "stalker-p%d.txt"
#define ST_MAX_CANAL   1200
#define ST_MAX_GENERO  512
#define ST_MAX_PAGINA  3000
#define ST_PRAZO_S     15
// Token renewal floor. The 401 is the real signal and it is the one that decides; this only
// covers the case where the portal accepts the old token for the LIST and refuses it for
// create_link, seen on portals that separate the two validations. Renewing before touching
// costs one request and keeps the zap from dying in the person's hand.
#define ST_TOKEN_VALIDO_S (55 * 60)

typedef struct { char id[80], cmd[192]; } StCmd;

typedef struct FonteContexto {
  unsigned sid; struct FonteContexto *proximo;
  char portal_[256];
  char mac_[32];
  char deviceId_[80];
  char serial_[64];
  char token_[128];
  char caminho_[96];
  char baseEf_[256];
  time_t tokenEm_;
  int perfilLido_;
  int lido_;
  NvPerfilSessao sessaoLida_;
  StCmd tabela_[ST_MAX_CANAL];
  int nTabela_;
  pthread_mutex_t travaSessao_;
  pthread_mutex_t travaTabela_;
  pthread_mutex_t travaHandshake_;
} FonteContexto;
#define IPTV_CTX_INICIALIZAR(c) do { (c)->perfilLido_ = -1; pthread_mutex_init(&(c)->travaSessao_, NULL); pthread_mutex_init(&(c)->travaTabela_, NULL); pthread_mutex_init(&(c)->travaHandshake_, NULL); } while (0)
#define IPTV_CTX_EMERGENCIA { .sid = UINT_MAX, .perfilLido_ = -1, .travaSessao_ = PTHREAD_MUTEX_INITIALIZER, .travaTabela_ = PTHREAD_MUTEX_INITIALIZER, .travaHandshake_ = PTHREAD_MUTEX_INITIALIZER }
// NV_TPK40: rebuild this unit with pthread storage (tools/tpk.sh).
#include "iptvcontexto.inc"
#define portal (contexto()->portal_ )
#define mac (contexto()->mac_ )
#define deviceId (contexto()->deviceId_ )
#define serial (contexto()->serial_ )
#define token (contexto()->token_ )
#define caminho (contexto()->caminho_ )
#define baseEf (contexto()->baseEf_ )
#define tokenEm (contexto()->tokenEm_ )
#define perfilLido (contexto()->perfilLido_ )
#define lido (contexto()->lido_ )
#define sessaoLida (contexto()->sessaoLida_ )
#define tabela (contexto()->tabela_ )
#define nTabela (contexto()->nTabela_ )
#define travaSessao (contexto()->travaSessao_ )
#define travaTabela (contexto()->travaTabela_ )
#define travaHandshake (contexto()->travaHandshake_ )

// ---------------------------------------------------------------- utilidades

// Percent-encode of what goes in the query. The portal's `cmd` has spaces and ":" and
// "/": without this, create_link receives a command cut at the first space and returns the
// link of another channel, or none.
static void urlenc(const char *s, char *dst, unsigned tam) {
  static const char *HEX = "0123456789ABCDEF";
  unsigned k = 0;
  if (!tam) return;
  for (; s && *s && k + 4 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      dst[k++] = (char)c;
    } else {
      dst[k++] = '%'; dst[k++] = HEX[c >> 4]; dst[k++] = HEX[c & 15];
    }
  }
  dst[k] = 0;
}

// Strips the scheme and the trailing slash, and keeps the path PREFIX the person pasted
// ("http://portal.tv:8080/c/" and "portal.tv:8080" become the same thing;
// "portal.tv/meuportal/c/" becomes "http://portal.tv/meuportal"). The final "/c" is the
// client page, not part of the prefix. Query and fragment are dropped.
static void normalizarPortal(const char *entrada, char *dst, unsigned tam) {
  const char *p = entrada ? entrada : "";
  char lim[256];
  unsigned n;
  while (*p == ' ') p++;
  if (!strncmp(p, "http://", 7)) p += 7;
  else if (!strncmp(p, "https://", 8)) p += 8;
  snprintf(lim, sizeof lim, "%s", p);
  n = (unsigned)strcspn(lim, "?#");
  lim[n] = 0;
  while (n > 0 && (lim[n - 1] == '/' || lim[n - 1] == ' ')) lim[--n] = 0;
  // "/c", "/c/" already fell above or here; "/c/index.html" and "/c/index.php"
  // (a single file name after /c) too.
  {
    char *c = NULL, *q = lim;
    while ((q = strstr(q, "/c")) != NULL) {
      if (q[2] == 0 || (q[2] == '/' && !strchr(q + 3, '/'))) { c = q; break; }
      q += 2;
    }
    if (c) {
      *c = 0; n = (unsigned)(c - lim);
      while (n > 0 && lim[n - 1] == '/') lim[--n] = 0;
    }
  }
  // The scheme goes back as http: a Stalker portal with TLS is rare, and when it exists the host
  // usually comes with an explicit port 443, in which case whoever configured it typed https and
  // the normalization above removed it. Preferring http here is what works on real portals; a
  // broken https would show up as "no answer", which is the same diagnosis as a wrong portal.
  snprintf(dst, tam, "http://%s", lim);
}

// Does the prefix already end in /stalker_portal? Then the "/stalker_portal/..." route of the
// list would be duplicated.
static int prefixoTemStalkerPortal(const char *base) {
  size_t n = strlen(base), k = strlen("/stalker_portal");
  return n >= k && !strcmp(base + n - k, "/stalker_portal");
}

// ----------------------------------------------------------------- cadastro

static const char *arquivo(void) {
  FonteFio *f = fonteFio();
  if (contexto()->sid) snprintf(f->nome, sizeof f->nome, "stalker-p%d-s%u.txt", perfis_ativo(), contexto()->sid);
  else snprintf(f->nome, sizeof f->nome, ST_ARQ_FMT, perfis_ativo());
  return f->nome;
}

static void limparSessao(void) {
  token[0] = 0; caminho[0] = 0; baseEf[0] = 0; tokenEm = 0;
}

// Body of the read, WITHOUT locking: whoever calls it already holds travaSessao. It exists
// separately because the setters need to read-and-write in a critical section of their own.
static void carregarTravado(void) {
  int p = perfis_ativo();
  char *b, *linha, *fim;
  NvPerfilSessao sessao = nv_perfil_sessao_ler();
  if (lido && p == perfilLido && sessao == sessaoLida) return;
  perfilLido = p; sessaoLida = sessao; lido = 1;
  portal[0] = mac[0] = deviceId[0] = serial[0] = 0;
  limparSessao();
  pthread_mutex_lock(&travaTabela); nTabela = 0; pthread_mutex_unlock(&travaTabela);
  b = dados_ler(arquivo());
  if (!b) return;
  for (linha = b; *linha; linha = fim) {
    char *sep;
    fim = strchr(linha, '\n');
    if (fim) *fim++ = 0; else fim = linha + strlen(linha);
    if (linha[0] == '#' || !linha[0]) continue;
    sep = strchr(linha, '\t');
    if (!sep) continue;
    *sep++ = 0;
    if (!strcmp(linha, "portal")) snprintf(portal, sizeof portal, "%s", sep);
    else if (!strcmp(linha, "mac")) snprintf(mac, sizeof mac, "%s", sep);
    else if (!strcmp(linha, "device")) snprintf(deviceId, sizeof deviceId, "%s", sep);
    else if (!strcmp(linha, "serial")) snprintf(serial, sizeof serial, "%s", sep);
  }
  free(b);
}

// THE REGISTRATION IS READ BY TWO THREADS: the guide's (which lists channels) and the drawing
// thread (which shows the masked portal in Ajustes). Without the lock, a profile switch would
// zero `portal` in the middle of a `chamar` that has just copied it.
void stalker_carregar(void) {
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  pthread_mutex_unlock(&travaSessao);
}

static int gravar(void) {
  char txt[720];
  // THE COMMENT GOES IN THE FILE, as in listas.c: whoever finds it first will be debugging someone
  // else's TV, and needs to know right away that it is not configuration, it is a credential.
  snprintf(txt, sizeof txt,
           "# CREDENCIAL. O MAC autentica a assinatura de quem configurou este\n"
           "# portal, como uma senha. Nao versionar, nao empacotar, nao colar\n"
           "# em issue nem em log.\n"
           "portal\t%s\nmac\t%s\ndevice\t%s\nserial\t%s\n",
           portal, mac, deviceId, serial);
  return dados_gravar(arquivo(), txt);
}

// TWO FIELDS, TWO SETTERS, and not one `definir` with everything. The Ajustes screen edits one at
// a time, and a single setter would force it to read the current MAC to rewrite it when only the
// address changes, that is, to hand the credential in clear to the drawing layer just so it can
// write it back.
int stalker_definir_portal(const char *p) {
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  char anterior[sizeof portal];memcpy(anterior,portal,sizeof anterior);
  normalizarPortal(p, portal, sizeof portal);
  int ok=gravar();
  if(ok)limparSessao();else memcpy(portal,anterior,sizeof anterior);
  pthread_mutex_unlock(&travaSessao);
  if(ok) { pthread_mutex_lock(&travaTabela); nTabela = 0; pthread_mutex_unlock(&travaTabela); }
  return ok;
}
int stalker_conta_definir(const char *p,const char *m) {
  if(!p || strlen(p)>=sizeof portal || strpbrk(p,"\r\n\t") || !m || strlen(m)!=17)return 0;
  for(int i=0;i<17;i++)if(i%3==2?m[i]!=':':!((m[i]>='0' && m[i]<='9') || (m[i]>='a' && m[i]<='f') || (m[i]>='A' && m[i]<='F')))return 0;
  char normal[sizeof portal];normalizarPortal(p,normal,sizeof normal);if(!strcmp(normal,"http://"))return 0;
  pthread_mutex_lock(&travaSessao);carregarTravado();
  char antigoP[sizeof portal],antigoM[sizeof mac];memcpy(antigoP,portal,sizeof antigoP);memcpy(antigoM,mac,sizeof antigoM);
  snprintf(portal,sizeof portal,"%s",normal);snprintf(mac,sizeof mac,"%s",m);
  int atual=nv_perfil_sessao_travar(sessaoLida),ok=atual && gravar();
  if(atual)nv_perfil_sessao_destravar();
  if(!ok) { memcpy(portal,antigoP,sizeof antigoP);memcpy(mac,antigoM,sizeof antigoM); }
  else limparSessao();
  memset(antigoM,0,sizeof antigoM);pthread_mutex_unlock(&travaSessao);
  if(ok) { pthread_mutex_lock(&travaTabela);nTabela=0;pthread_mutex_unlock(&travaTabela); }
  return ok;
}

void stalker_definir_mac(const char *m) {
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  snprintf(mac, sizeof mac, "%s", m ? m : "");
  limparSessao();
  gravar();
  pthread_mutex_unlock(&travaSessao);
  pthread_mutex_lock(&travaTabela); nTabela = 0; pthread_mutex_unlock(&travaTabela);
}

void stalker_definir_aparelho(const char *d, const char *ser) {
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  snprintf(deviceId, sizeof deviceId, "%s", d ? d : "");
  snprintf(serial, sizeof serial, "%s", ser ? ser : "");
  limparSessao();
  gravar();
  pthread_mutex_unlock(&travaSessao);
}

void stalker_esquecer(void) {
  pthread_mutex_lock(&travaSessao);
  dados_apagar(arquivo());
  portal[0] = mac[0] = deviceId[0] = serial[0] = 0;
  limparSessao();
  lido = 1; perfilLido = perfis_ativo();
  pthread_mutex_unlock(&travaSessao);
  pthread_mutex_lock(&travaTabela); nTabela = 0; pthread_mutex_unlock(&travaTabela);
}

int stalker_configurado(void) {
  int ok;
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  ok = portal[0] && mac[0];
  pthread_mutex_unlock(&travaSessao);
  return ok;
}

const char *stalker_portal_curto(void) {
  static char curto[256];
  const char *p;
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  p = portal;
  if (!strncmp(p, "http://", 7)) p += 7;
  snprintf(curto, sizeof curto, "%s", p[0] ? p : "-");
  pthread_mutex_unlock(&travaSessao);
  return curto;
}

const char *stalker_mac_mascarado(void) {
  static char m[24];
  size_t n;
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  n = strlen(mac);
  // The last two octets are enough for the person to recognize WHICH registration is there, without
  // the screen (or a photo of it in an issue) giving out the full value.
  if (n < 5) snprintf(m, sizeof m, "%s", mac[0] ? "··" : "-");
  else       snprintf(m, sizeof m, "··:··:··:··:%s", mac + n - 5);
  pthread_mutex_unlock(&travaSessao);
  return m;
}

// ------------------------------------------------------------------ sessao

// Builds the STB headers. Kept together because they only make sense together: a portal that checks
// one of them usually checks all four.
static void cabecalhos(const char *portalLocal, const char *macLocal,
                       const char *cab[7], const char *tok,
                       char *linhaCookie, unsigned tamCookie,
                       char *linhaAuth, unsigned tamAuth, char *linhaRef,
                       unsigned tamRef) {
  int k = 0;
  snprintf(linhaCookie, tamCookie,
           "Cookie: mac=%s; stb_lang=en; timezone=Europe/Kiev", macLocal);
  snprintf(linhaRef, tamRef, "Referer: %s/c/", portalLocal);
  cab[k++] = linhaCookie;
  cab[k++] = linhaRef;
  cab[k++] = "User-Agent: Mozilla/5.0 (QtEmbedded; U; Linux; C) "
             "AppleWebKit/533.3 (KHTML, like Gecko) MAG200 stbapp ver: 2 "
             "rev: 250 Safari/533.3";
  cab[k++] = "X-User-Agent: Model: MAG250; Link: WiFi";
  cab[k++] = "Accept: */*";
  if (tok && tok[0]) {
    snprintf(linhaAuth, tamAuth, "Authorization: Bearer %s", tok);
    cab[k++] = linhaAuth;
  }
  cab[k] = NULL;
}

// A raw request, with no re-handshake. It receives the route and the token BY COPY on purpose: the
// HTTP takes seconds and runs OUTSIDE the lock, so reading the global `token` or `caminho` here would
// be reading them while another thread rewrites them.
static char *pedir(const char *portalLocal, const char *macLocal,
                   const char *rota, const char *tok, const char *consulta,
                   NvPerfilSessao sessao) {
  const char *cab[7];
  char url[2048], c1[128], c2[192], c3[320];
  cabecalhos(portalLocal, macLocal, cab, tok, c1, sizeof c1, c2, sizeof c2, c3, sizeof c3);
  snprintf(url, sizeof url, "%s%s?%s&JsHttpRequest=1-xml", portalLocal, rota, consulta);
  if (!nv_perfil_sessao_atual(sessao)) return NULL;
  char *corpo = rede_baixar_com(url, ST_PRAZO_S, cab);
  if (!nv_perfil_sessao_atual(sessao)) { free(corpo); return NULL; }
  return corpo;
}

// The useful answer is the one that carries the `js` object. A portal that refused the token returns an
// empty body, a login HTML, or a fake `js`, and none of them has the requested field. Treating "no js"
// as "token died" is what triggers the renewal in the real case, where the 401 does not always come
// with a code.
// Ministra usually wraps token/cmd in {"js": {...}}; some portals return the keys at the root. Read the
// root of the chosen envelope, not a homonymous field of another object in the answer.
static int textoResposta(const char *corpo,const char *chave,char *out,unsigned n) {
  const char *p=corpo?strstr(corpo,"\"js\""):NULL;
  if(p && (p=strchr(p,':'))) {
    p++;while(*p==' '||*p=='\n'||*p=='\r'||*p=='\t')p++;
    if(*p=='{')return js_texto_raiz_em(p,js_fim(p),chave,out,n);
  }
  return js_texto_raiz(corpo,chave,out,n);
}
static int temJs(const char *corpo) {
  return corpo && strstr(corpo, "\"js\"") != NULL;
}

// Known portal paths. The order is the frequency with which they appear.
static const char *ROTAS[] = {
  "/server/load.php", "/portal.php", "/stalker_portal/server/load.php", NULL
};

// End of "http://host[:porta]" inside `base`: where the prefix begins.
static size_t tamHost(const char *base) {
  const char *p = base + 7;               // normalizarPortal sempre poe http://
  const char *barra = strchr(p, '/');
  return barra ? (size_t)(barra - base) : strlen(base);
}

// Candidates for the scan, in order. With a prefix (the portal already carries the pasted path), it goes
// first: "prefixo/server/load.php" and "prefixo/portal.php" ("/stalker_portal/..." only if the prefix does
// not carry it). If NONE answers, the root routes against the bare host: whoever pasted "host/qualquer/c/"
// with the portal at the root keeps working. Returns 0 when done; `rota` NULL = skip.
static int candidato(int k, const char *portalBase, char *base, unsigned tam, const char **rota) {
  size_t h = tamHost(portalBase);
  int prefixo = portalBase[h] != 0;
  if (k < 3) {
    snprintf(base, tam, "%s", portalBase);
    *rota = (k == 2 && prefixoTemStalkerPortal(portalBase)) ? NULL : ROTAS[k];
    return 1;
  }
  if (k < 6 && prefixo) {
    snprintf(base, tam, "%.*s", (int)h, portalBase);
    *rota = ROTAS[k - 3];
    return 1;
  }
  return 0;
}

typedef struct {
  char portalCopia[256], macCopia[32], tokenCopia[128], rota[96], efetiva[256];
  time_t tokenEmCopia;
} StConexao;

static int conexaoLer(StConexao *c, NvPerfilSessao sessao) {
  pthread_mutex_lock(&travaSessao);
  if (!nv_perfil_sessao_travar(sessao)) { pthread_mutex_unlock(&travaSessao); return 0; }
  carregarTravado();
  snprintf(c->portalCopia, sizeof c->portalCopia, "%s", portal);
  snprintf(c->macCopia, sizeof c->macCopia, "%s", mac);
  snprintf(c->tokenCopia, sizeof c->tokenCopia, "%s", token);
  snprintf(c->rota, sizeof c->rota, "%s", caminho);
  snprintf(c->efetiva, sizeof c->efetiva, "%s", baseEf);
  c->tokenEmCopia = tokenEm;
  nv_perfil_sessao_destravar();
  pthread_mutex_unlock(&travaSessao);
  return c->portalCopia[0] && c->macCopia[0];
}

// Serializes only the renewals, never the drawing getters. The HTTP uses a copy of the registration;
// switching profile or editing the registration does not wait for the portal.
static int renovarToken(NvPerfilSessao sessao, const char *usado, int renovarAntes) {
  StConexao c;
  int k, lembrada, ok = 0;
  pthread_mutex_lock(&travaHandshake);
  if (!conexaoLer(&c, sessao)) goto fim;
  if (c.tokenCopia[0] &&
      (usado ? strcmp(usado, c.tokenCopia) != 0
             : !(renovarAntes && c.tokenEmCopia && time(NULL) - c.tokenEmCopia > ST_TOKEN_VALIDO_S))) {
    ok = 1; goto fim;
  }
  lembrada = c.rota[0] != 0;
  for (k = 0; nv_perfil_sessao_atual(sessao); k++) {
    char *corpo, base[256];
    const char *rota;
    // A route that already proved to work goes first the next times; on the first one, `caminho` is empty
    // and the scan follows the order above.
    if (lembrada) {
      snprintf(base, sizeof base, "%s", c.efetiva[0] ? c.efetiva : c.portalCopia);
      rota = c.rota;
    } else if (!candidato(k, c.portalCopia, base, sizeof base, &rota)) {
      break;
    }
    if (!rota) continue;
    corpo = pedir(base, c.macCopia, rota, "", "type=stb&action=handshake&token=&prehash=0", sessao);
    if (temJs(corpo)) {
      char t[128];
      // Casa (2026-12-18): the token goes into an Authorization header line; one with a control character
      // (CR/LF) would split it into headers the portal wrote. Such a token is treated as no token.
      int tokOk = textoResposta(corpo, "token", t, sizeof t) && t[0];
      for (const unsigned char *q = (const unsigned char *)t; tokOk && *q; q++) if (*q < 0x20 || *q == 0x7f) tokOk = 0;
      if (tokOk) {
        free(corpo);
        // get_profile confirms the MAC. A portal that refuses the subscription answers here, and not at the
        // handshake: without this call the app would only find out at create_link, with the person already
        // looking at the loading screen.
        corpo = pedir(base, c.macCopia, rota, t, "type=stb&action=get_profile&hd=1&num_banks=2"
                                           "&stb_type=MAG250&image_version=218&auth_second_step=0", sessao);
        if (corpo) free(corpo);
        pthread_mutex_lock(&travaSessao);
        if (nv_perfil_sessao_travar(sessao)) {
          if (!strcmp(portal, c.portalCopia) && !strcmp(mac, c.macCopia)) {
            snprintf(token, sizeof token, "%s", t);
            snprintf(caminho, sizeof caminho, "%s", rota);
            snprintf(baseEf, sizeof baseEf, "%s", base);
            tokenEm = time(NULL); ok = 1;
          }
          nv_perfil_sessao_destravar();
        }
        pthread_mutex_unlock(&travaSessao);
        goto fim;
      }
    }
    if (corpo) free(corpo);
    // A rota lembrada falhou: esquecer e varrer de novo a partir do inicio.
    if (lembrada) { lembrada = 0; c.rota[0] = c.efetiva[0] = 0; k = -1; }
  }
fim:
  pthread_mutex_unlock(&travaHandshake);
  return ok;
}

// The ONLY way out to the portal. Everything goes through here, and that is why token renewal exists in
// one place only.
//
// The mutex is not caution: the guide thread (the list) and the playback thread (create_link) call it
// concurrently. Two handshakes in parallel generate two tokens and the second invalidates the first: the
// symptom would be a list that loads and a channel that does not open, alternating, with no error at all in the log.
static char *chamar(const char *consulta, int renovarAntes, NvPerfilSessao sessao) {
  StConexao c;
  char *corpo;
  if (!renovarToken(sessao, NULL, renovarAntes) || !conexaoLer(&c, sessao) || !c.tokenCopia[0]) return NULL;
  corpo = pedir(c.efetiva[0] ? c.efetiva : c.portalCopia, c.macCopia, c.rota, c.tokenCopia, consulta, sessao);
  if (temJs(corpo)) return corpo;
  if (corpo) free(corpo);

  // ONE renewal and ONE repetition. More than that becomes a loop against a portal that is simply down, and
  // each round costs two HTTP requests.
  //
  // Two threads that arrive here together renew in a queue, not in parallel: the second finds a token ALREADY
  // new and does not redo the handshake, which is why there is the comparison with `tok`, the token this request
  // used. Without it, two handshakes in a row would generate two tokens and the second would invalidate the first.
  if (!renovarToken(sessao, c.tokenCopia, 0) || !conexaoLer(&c, sessao) || !c.tokenCopia[0]) return NULL;
  corpo = pedir(c.efetiva[0] ? c.efetiva : c.portalCopia, c.macCopia, c.rota, c.tokenCopia, consulta, sessao);
  if (temJs(corpo)) return corpo;
  if (corpo) free(corpo);
  return NULL;
}

// ------------------------------------------------------------------ canais

static void tabelaPor(const char *id, const char *cmd, NvPerfilSessao sessao) {
  int i;
  if (!nv_perfil_sessao_travar(sessao)) return;
  pthread_mutex_lock(&travaTabela);
  for (i = 0; i < nTabela; i++)
    if (!strcmp(tabela[i].id, id)) break;
  if (i == nTabela) {
    if (nTabela < ST_MAX_CANAL) nTabela++;
    else i = 0; // Keep storage bounded; missing commands are reloaded on playback.
  }
  if (i < ST_MAX_CANAL) {
    snprintf(tabela[i].id, sizeof tabela[i].id, "%s", id);
    snprintf(tabela[i].cmd, sizeof tabela[i].cmd, "%s", cmd);
  }
  pthread_mutex_unlock(&travaTabela);
  nv_perfil_sessao_destravar();
}

typedef struct { char id[24], titulo[64]; } StGen;

static int lerGeneros(StGen **saida, NvPerfilSessao sessao) {
  char *corpo = chamar("type=itv&action=get_genres", 0, sessao);
  const char *p;
  int n = 0;
  if (!corpo) return 0;
  p = strstr(corpo, "\"js\"");
  p = p ? strchr(p, '[') : NULL;
  p = p ? p + 1 : NULL;
  while (p && *p) {
    const char *fim = js_fim(p);
    StGen gen;
    if (!fim) break;
    // Casa (2026-12-18): a real portal has dozens of genres; a broken one could send a huge list and grow this
    // without limit on a 32-bit box. Past ST_MAX_GENERO the rest is ignored (their channels fall in "Outros").
    if (n >= ST_MAX_GENERO) break;
    if (js_texto(p, fim, "id", gen.id, sizeof gen.id) &&
        js_texto(p, fim, "title", gen.titulo, sizeof gen.titulo)) {
      if (!(n % 64)) {
        StGen *v = realloc(*saida, sizeof *v * (size_t)(n + 64));
        if (!v) break;
        *saida = v;
      }
      (*saida)[n++] = gen;
    }
    p = js_prox(fim);
  }
  free(corpo);
  return n;
}

// Category name from tv_genre_id. Genres are a short list (dozens) and a linear search costs less than
// keeping an index.
static const char *tituloDoGenero(const StGen *gen, int nGen, const char *id) {
  int i;
  for (i = 0; i < nGen; i++) if (!strcmp(gen[i].id, id)) return gen[i].titulo;
  return "Outros";
}

int stalker_canais_cb_sessao(StalkerCb cb, void *u, uint64_t sessao) {
  StGen *gen = NULL;
  int nGen, pagina, n = 0, parar = 0;
  unsigned long anterior = 0, antesDele = 0;
  if (!nv_perfil_sessao_atual(sessao) || !stalker_configurado() || !cb) return 0;
  nGen = lerGeneros(&gen, sessao);

  // genre=* brings ALL the channels in one paginated scan, with each one's genre in its own item. Asking genre
  // by genre would be one request per category: on a portal with 40 genres, 40 trips just to build the same list.
  // Casa (2026-12-18): a portal that ignores p but changes a byte on every answer (a timestamp, a request id)
  // passed the same-page check forever, and the guide load or a zap that rescans the list never ended. Pages
  // are capped at ST_MAX_PAGINA (more than any real portal at 14 per page) and the page before the last is
  // remembered too, for portals that alternate two answers.
  for (pagina = 1; pagina <= ST_MAX_PAGINA && nv_perfil_sessao_atual(sessao) && !parar; pagina++) {
    char consulta[128];
    char *corpo;
    const char *p;
    int noCiclo = 0;
    snprintf(consulta, sizeof consulta,
             "type=itv&action=get_ordered_list&genre=*&force_ch_link_check="
             "&fav=0&sortby=number&hd=0&p=%d", pagina);
    corpo = chamar(consulta, 0, sessao);
    if (!corpo) break;
    // Stop portals ignoring p without truncating valid later pages.
    unsigned long hash = 5381;
    for (const unsigned char *s = (const unsigned char *)corpo; *s; s++) hash = hash * 33 + *s;
    if (pagina > 1 && (hash == anterior || (pagina > 2 && hash == antesDele))) { free(corpo); break; }
    antesDele = anterior;
    anterior = hash;
    p = strstr(corpo, "\"data\"");
    p = p ? strchr(p, '[') : NULL;
    p = p ? p + 1 : NULL;
    while (p && *p && !parar) {
      const char *fim = js_fim(p);
      char id[48], cmd[192], genId[24];
      StalkerCanal c;
      if (!fim) break;
      memset(&c, 0, sizeof c);
      if (js_texto(p, fim, "id", id, sizeof id) &&
          js_texto(p, fim, "name", c.nome, sizeof c.nome)) {
        snprintf(c.id, sizeof c.id, "stalker:%s", id);
        js_texto(p, fim, "logo", c.logo, sizeof c.logo);
        if (!js_texto(p, fim, "tv_genre_id", genId, sizeof genId)) genId[0] = 0;
        snprintf(c.categoria, sizeof c.categoria, "%s",
                 tituloDoGenero(gen, nGen, genId));
        if (js_texto(p, fim, "cmd", cmd, sizeof cmd) && cmd[0])
          tabelaPor(c.id, cmd, sessao);
        n++;
        noCiclo++;
        parar = !cb(&c, u);
      }
      p = js_prox(fim);
    }
    free(corpo);
    if (!noCiclo) break;   // pagina vazia: acabou
  }
  // COUNT, and only count. The portal, MAC and token do not go into the log: registro.c reads the app's stdout
  // and draws it ON SCREEN (see the note at the top of the header).
  printf("[stalker] portal ok, %d canal(is) em %d categoria(s)\n", n, nGen);
  free(gen);
  return nv_perfil_sessao_atual(sessao) ? n : 0;
}

typedef struct { StalkerCanal *saida; int n, max; } StVetor;
static int canalNoVetor(const StalkerCanal *c, void *u) {
  StVetor *v = u;
  v->saida[v->n++] = *c;
  return v->n < v->max;
}
int stalker_canais_sessao(StalkerCanal *saida, int max, uint64_t sessao) {
  if (!saida || max < 1) return 0;
  StVetor v = {saida, 0, max < ST_MAX_CANAL ? max : ST_MAX_CANAL};
  stalker_canais_cb_sessao(canalNoVetor, &v, sessao);
  return nv_perfil_sessao_atual(sessao) ? v.n : 0;
}

int stalker_canais(StalkerCanal *saida, int max) {
  return stalker_canais_sessao(saida, max, nv_perfil_sessao_ler());
}

// ------------------------------------------------------------- reproducao

int stalker_e_id(const char *id) {
  return iptvid_ler("stalker:", id, NULL, NULL, 0);
}

static int cmdDe(const char *id, char *dst, unsigned tam) {
  int i, achou = 0;
  pthread_mutex_lock(&travaTabela);
  for (i = 0; i < nTabela; i++)
    if (!strcmp(tabela[i].id, id)) {
      snprintf(dst, tam, "%s", tabela[i].cmd);
      achou = 1;
      break;
    }
  pthread_mutex_unlock(&travaTabela);
  return achou;
}

static int procurarCmd(const StalkerCanal *c, void *u) {
  return strcmp(c->id, (const char *)u) != 0;
}

static int resolverSessao(const char *id, char *url, unsigned n, uint64_t sessao) {
  char cmd[192], enc[640], consulta[768];
  char *corpo;
  char bruto[1024];
  const char *p;
  if (!nv_perfil_sessao_atual(sessao) || !stalker_e_id(id) || !url || n < 2) return 0;
  if (!stalker_configurado()) return 0;
  if (!cmdDe(id, cmd, sizeof cmd)) {
    stalker_canais_cb_sessao(procurarCmd, (void *)id, sessao);
    if (!cmdDe(id, cmd, sizeof cmd)) return 0;
  }
  urlenc(cmd, enc, sizeof enc);
  snprintf(consulta, sizeof consulta,
           "type=itv&action=create_link&cmd=%s&series=0&forced_storage=0"
           "&disable_ad=0&download=0", enc);
  // 1 in the second argument: THIS is the path that must not fail because of an old token. The list can be
  // rebuilt without anyone noticing; a zap that dies is the person looking at the screen.
  corpo = chamar(consulta, 1, sessao);
  if (!corpo) return 0;
  if (!textoResposta(corpo, "cmd", bruto, sizeof bruto)) {
    free(corpo);
    return 0;
  }
  free(corpo);
  // In most cases the portal returns "ffmpeg http://..." (or "auto http://..."): the first token is the player
  // the STB should use, not part of the URL. Passing that to the pipeline would give an invalid URL with no
  // readable error.
  p = strstr(bruto, "http://");
  if (!p) p = strstr(bruto, "https://");
  if (!p) return 0;
  snprintf(url, n, "%s", p);
  // A space after the URL (some portals append STB parameters) ends the address: the pipeline does not understand
  // them and they are not needed.
  { char *esp = strchr(url, ' '); if (esp) *esp = 0; }
  if (!nv_perfil_sessao_atual(sessao)) { url[0] = 0; return 0; }
  return url[0] != 0;
}

int stalker_resolver(const char *id, char *url, unsigned n) {
  return stalker_resolver_sessao(id, url, n, nv_perfil_sessao_ler());
}

void stalker_fonte_selecionar(unsigned id){atomic_store(&contaEditada,id);}
int stalker_fonte_configurado(unsigned id){unsigned a=usarFonte(id);int r=stalker_configurado();usarFonte(a);return r;}
int stalker_fonte_canais(unsigned id,StalkerCanal *out,int max,uint64_t sessao){
  unsigned a=usarFonte(id);int n=stalker_canais_sessao(out,max,sessao);
  for(int i=0;i<n;i++){char original[80];snprintf(original,sizeof original,"%s",out[i].id);
    if(!iptvid_montar("stalker:",id,original,out[i].id,sizeof out[i].id)){n=i;break;}}
  usarFonte(a);return n;
}
typedef struct { unsigned id; StalkerCb cb; void *u; } StFonteCb;
static int canalDaFonte(const StalkerCanal *c, void *u) {
  StFonteCb *x = u;
  StalkerCanal out = *c;
  if (!iptvid_montar("stalker:", x->id, c->id, out.id, sizeof out.id)) return 0;
  return x->cb(&out, x->u);
}
int stalker_fonte_canais_cb(unsigned id, StalkerCb cb, void *u, uint64_t sessao) {
  unsigned anterior = usarFonte(id);
  StFonteCb x = {id, cb, u};
  int n = cb ? stalker_canais_cb_sessao(canalDaFonte, &x, sessao) : 0;
  usarFonte(anterior);
  return n;
}
void stalker_fonte_esquecer(unsigned id){unsigned a=usarFonte(id);stalker_esquecer();usarFonte(a);}
int stalker_resolver_sessao(const char *id,char *out,unsigned n,uint64_t sessao){
  unsigned f;char original[80];if(!iptvid_ler("stalker:",id,&f,original,sizeof original))return 0;
  unsigned a=usarFonte(f);int r=resolverSessao(original,out,n,sessao);usarFonte(a);return r;
}

void stalker_fontes_invalidar(void) {
  pthread_mutex_lock(&fontesTrava);
  for(FonteContexto *c=fontesContextos;c;c=c->proximo){ pthread_mutex_lock(&c->travaSessao_);c->lido_=0;c->token_[0]=0;c->tokenEm_=0;
    c->portal_[0]=c->mac_[0]=c->deviceId_[0]=c->serial_[0]=0;
    pthread_mutex_lock(&c->travaTabela_);memset(c->tabela_,0,sizeof c->tabela_);c->nTabela_=0;pthread_mutex_unlock(&c->travaTabela_);
    pthread_mutex_unlock(&c->travaSessao_); }
  pthread_mutex_unlock(&fontesTrava);
}
