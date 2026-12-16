#include "m3u.h"
#include "iptvid.h"
#include "guiacorte.h"
#include "dados.h"
#include "perfis.h"
#include "perfisessao.h"
#include "rede.h"
#include "redesaude.h"   // Casa (2026-12-15): rede_saude_offline for the M3U warning
#include <pthread.h>
#include <stdio.h>
#include <string.h>
static void erroMarcarUrl(const char *url,uint64_t rev,int codigo,int status);   // Casa (2026-12-15): see m3u_erro_pegar
#include <stdlib.h>
#include <ctype.h>
#include <inttypes.h>
#include <time.h>
#include <sys/stat.h>

typedef struct { char id[80]; char *url, *cabecalhos; } M3uLigacao;
static void liberarLigacoes(M3uLigacao *v,int n) {
  for(int i=0;i<n;i++){free(v[i].url);free(v[i].cabecalhos);}free(v);
}
typedef struct FonteContexto {
  unsigned sid; struct FonteContexto *proximo;
  pthread_mutex_t trava_;
  pthread_mutex_t cargaTrava_;
  char lista_[1100];
  char epg_[1100];
  char epgDetectada_[1100];
  M3uLigacao *canais_;
  int nCanais_;
  int total_;
  int perfil_;
  int lido_;
  int renovarCache_;
  uint64_t sessaoLida_;
  uint64_t revisao_;
  time_t carregada_;
  volatile int cancelada_;
  // Casa (2026-12-14): a list over the in-memory ceiling, and the last channel found by reading it as a stream.
  int grande_;
  M3uLigacao achado_;
  // Casa (2026-12-15): revisao_+1 when this source's list only answers a VLC User-Agent (see atualizar).
  uint64_t vlcRevisao_;
} FonteContexto;
#define IPTV_CTX_INICIALIZAR(c) do { (c)->perfil_ = -1; pthread_mutex_init(&(c)->trava_, NULL); pthread_mutex_init(&(c)->cargaTrava_, NULL); } while (0)
#define IPTV_CTX_EMERGENCIA { .sid = UINT_MAX, .perfil_ = -1, .trava_ = PTHREAD_MUTEX_INITIALIZER, .cargaTrava_ = PTHREAD_MUTEX_INITIALIZER }
// NV_TPK40: rebuild this unit with pthread storage (tools/tpk.sh).
#include "iptvcontexto.inc"
#define trava (contexto()->trava_ )
#define cargaTrava (contexto()->cargaTrava_ )
#define lista (contexto()->lista_ )
#define epg (contexto()->epg_ )
#define epgDetectada (contexto()->epgDetectada_ )
#define canais (contexto()->canais_ )
#define nCanais (contexto()->nCanais_ )
#define total (contexto()->total_ )
#define perfil (contexto()->perfil_ )
#define lido (contexto()->lido_ )
#define renovarCache (contexto()->renovarCache_ )
#define sessaoLida (contexto()->sessaoLida_ )
#define revisao (contexto()->revisao_ )
#define carregada (contexto()->carregada_ )
#define cancelada (contexto()->cancelada_ )
#define grande (contexto()->grande_ )
#define achado (contexto()->achado_ )
#define vlcRevisao (contexto()->vlcRevisao_ )

static uint64_t hashMais(uint64_t h,const char *s) {
  for(;*s;s++){h^=(unsigned char)*s;h*=UINT64_C(1099511628211);}return h;
}
static uint64_t hash(const char *s) { return hashMais(UINT64_C(14695981039346656037),s); }
static void esquecerAchado(M3uLigacao *a) { free(a->url);free(a->cabecalhos);memset(a,0,sizeof *a); }
static void nomeConfig(char *s,unsigned n,int p) { if(contexto()->sid)snprintf(s,n,"m3u-p%d-s%u.txt",p,contexto()->sid);else snprintf(s,n,"m3u-p%d.txt",p); }
static void nomeCache(char *s,unsigned n,int p,const char *url) {
  if(contexto()->sid)snprintf(s,n,"m3u-cache-p%d-s%u-%016" PRIx64 ".txt",p,contexto()->sid,hash(url));
  else snprintf(s,n,"m3u-cache-p%d-%016" PRIx64 ".txt",p,hash(url));
}
static void limparEpg(int p) {
  static const char *ext[]={"bin","ts","id"};char nome[96];
  for(int i=0;i<3;i++) {
    snprintf(nome,sizeof nome,"epg-conta-2-%08x-p%d.%s",contexto()->sid,p,ext[i]);dados_apagar(nome);
    if(!contexto()->sid){snprintf(nome,sizeof nome,"epg-extra-m3u-p%d.%s",p,ext[i]);dados_apagar(nome);}
  }
}
static void invalidar(void) {
  cancelada=1;
  esquecerAchado(&achado);grande=0;
  liberarLigacoes(canais,nCanais); canais=NULL; nCanais=total=0; carregada=0; epgDetectada[0]=0; renovarCache=0; revisao++;
}
static void carregar(void) {
  int p=perfis_ativo(); uint64_t sessao=nv_perfil_sessao_ler();
  if(lido&&perfil==p&&sessaoLida==sessao)return;
  lido=1;perfil=p;sessaoLida=sessao;invalidar();lista[0]=epg[0]=0;
  char nome[64];nomeConfig(nome,sizeof nome,p);
  char *body=dados_ler(nome);if(!body)return;
  for(char *line=body;*line;){char *next=strchr(line,'\n');if(next)*next++=0;else next=line+strlen(line);
    if(!strncmp(line,"lista\t",6)&&strlen(line+6)<sizeof lista)snprintf(lista,sizeof lista,"%s",line+6);
    if(!strncmp(line,"epg\t",4)&&strlen(line+4)<sizeof epg)snprintf(epg,sizeof epg,"%s",line+4);
    line=next;
  }free(body);
}
int m3u_url_valida(const char *s) {
  if(!s)return 0;
  if(!*s)return 1;
  if(strlen(s)>=sizeof lista||strpbrk(s,"\r\n\t "))return 0;
  return !strncmp(s,"http://",7)||!strncmp(s,"https://",8);
}
static int definir(const char *url,const char *grade) {
  if((url && !m3u_url_valida(url)) || (grade && !m3u_url_valida(grade)))return 0;
  pthread_mutex_lock(&trava);carregar();
  char body[2300],nome[64];nomeConfig(nome,sizeof nome,perfil);
  snprintf(body,sizeof body,"lista\t%s\nepg\t%s\n",url?url:lista,grade?grade:epg);
  int atual=nv_perfil_sessao_travar(sessaoLida);
  int ok=atual && dados_gravar(nome,body);
  if(ok){
    limparEpg(perfil);
    if (url && lista[0] && strcmp(lista,url)) {
      char cache[96];nomeCache(cache,sizeof cache,perfil,lista);
      dados_apagar(cache);
    }
    if(url)snprintf(lista,sizeof lista,"%s",url);
    if(grade)snprintf(epg,sizeof epg,"%s",grade);
    invalidar();
  }
  if(atual)nv_perfil_sessao_destravar();
  pthread_mutex_unlock(&trava);return ok;
}
int m3u_definir_lista(const char *s){return s?definir(s,NULL):0;}
int m3u_definir_epg(const char *s){return s?definir(NULL,s):0;}
int m3u_conta_definir(const char *s,const char *e){return s && *s && e?definir(s,e):0;}
void m3u_esquecer(void) {
  pthread_mutex_lock(&trava);carregar();
  if (nv_perfil_sessao_travar(sessaoLida)) {
    char nome[96];limparEpg(perfil);
    nomeCache(nome,sizeof nome,perfil,lista);
    dados_apagar(nome);nomeConfig(nome,sizeof nome,perfil);dados_apagar(nome);
    lista[0]=epg[0]=0;invalidar();
    nv_perfil_sessao_destravar();
  }
  pthread_mutex_unlock(&trava);
}
void m3u_esquecer_todos(void) {
  pthread_mutex_lock(&trava);
  invalidar();lista[0]=epg[0]=0;lido=0;
  // Matches the account cleanup's supported local profile slots.
  for (int p=0;p<=32;p++) {
    limparEpg(p);
    char nome[96];nomeConfig(nome,sizeof nome,p);
    char *body=dados_ler(nome);
    if(body) {
      char *u=!strncmp(body,"lista\t",6)?body+6:NULL;
      if(u) { char *fim=strchr(u,'\n');if(fim)*fim=0;
        nomeCache(nome,sizeof nome,p,u);dados_apagar(nome);
      }
      free(body);
    }
    nomeConfig(nome,sizeof nome,p);dados_apagar(nome);
  }
  pthread_mutex_unlock(&trava);
}
int m3u_configurado(void){pthread_mutex_lock(&trava);carregar();int r=lista[0]!=0;pthread_mutex_unlock(&trava);return r;}
const char *m3u_lista(void){static char s[1100];pthread_mutex_lock(&trava);carregar();snprintf(s,sizeof s,"%s",lista);pthread_mutex_unlock(&trava);return s;}
const char *m3u_epg(void){static char s[1100];pthread_mutex_lock(&trava);carregar();snprintf(s,sizeof s,"%s",epg);pthread_mutex_unlock(&trava);return s;}
int m3u_url_epg(char *s,unsigned n){pthread_mutex_lock(&trava);carregar();const char *u=epg[0]?epg:epgDetectada;int k=snprintf(s,n,"%s",u);pthread_mutex_unlock(&trava);return k>0&&(unsigned)k<n;}
int m3u_e_id(const char *id){unsigned f;char original[80];if(!iptvid_ler("nvm3u:",id,&f,original,sizeof original)||strlen(original)!=22)return 0;for(const char *p=original+6;*p;p++)if(!isxdigit((unsigned char)*p))return 0;return 1;}

// Casa (2026-12-15): VLC User-Agent for panels that only serve players (see atualizar). vlcRevisao (per source) is revisao+1 when
// the current list needed it, so the stream search below asks the same way; a new list address makes it stale by itself.
static const char *const UA_VLC[]={"User-Agent: VLC/3.0.20 LibVLC/3.0.20",NULL};
static int pareceHtml(const char *b,long n){
  long i=0;
  if(n>=3&&(unsigned char)b[0]==0xEF&&(unsigned char)b[1]==0xBB&&(unsigned char)b[2]==0xBF)i=3;
  while(i<n&&isspace((unsigned char)b[i]))i++;
  return i<n&&b[i]=='<';
}
// Fetch/parse on the guide/resolver worker, never in a frame or Settings getter.
static int atualizar(uint64_t sessao,int renovar,M3uCanal *saida,int max) {
  char url[1100],nome[96],descoberta[1100];uint64_t rev;int p;
  pthread_mutex_lock(&cargaTrava);
  pthread_mutex_lock(&trava);carregar();
  if(!nv_perfil_sessao_atual(sessao)||!lista[0]){pthread_mutex_unlock(&trava);pthread_mutex_unlock(&cargaTrava);return 0;}
  renovar = renovar || renovarCache;
  if(!saida&&!renovar&&canais&&time(NULL)-carregada<3600){int n=nCanais;pthread_mutex_unlock(&trava);pthread_mutex_unlock(&cargaTrava);return n;}
  snprintf(url,sizeof url,"%s",lista);p=perfil;rev=revisao;cancelada=0;
  nomeCache(nome,sizeof nome,p,url);
  pthread_mutex_unlock(&trava);
  char *body=NULL;
  if(!renovar){
    char caminho[1024];struct stat st;
    if(dados_caminho(caminho,sizeof caminho,nome)&&!stat(caminho,&st)&&time(NULL)-st.st_mtime<3600)body=dados_ler(nome);
  }
  int daRede=0,semResposta=0;   // Casa (2026-12-15): semResposta, see below
  if(!body){
    RedeControle ctl={0};RedeMedida med={0};long bytes=0;
    ctl.max_bytes=16*1024*1024;ctl.cancelado=&cancelada;
    body=rede_baixar_bin_medido_controle(url,45,NULL,&ctl,&bytes,&med);
    // Casa (2026-12-15): some IPTV panels refuse a list (401/403/406) or answer with an HTML page to any client that does
    // not look like a player; NuvioPlusIPTV retries those with a VLC User-Agent. One retry, then the cache as before.
    // Casa (2026-12-16): 404 too: a Reddit user's list answered 404 here while the same link works in other forks.
    if(!cancelada&&!med.limitado&&(med.status==401||med.status==403||med.status==404||med.status==406||
       (body&&med.status>=200&&med.status<300&&pareceHtml(body,bytes)))){
      printf("[m3u] list refused or answered with a web page (HTTP %d): trying again as VLC\n",med.status);fflush(stdout);
      free(body);bytes=0;RedeMedida m2={0};
      body=rede_baixar_bin_medido_controle(url,45,UA_VLC,&ctl,&bytes,&m2);med=m2;
      if(med.status>=200&&med.status<300&&!(body&&pareceHtml(body,bytes))){pthread_mutex_lock(&trava);if(rev==revisao)vlcRevisao=rev+1;pthread_mutex_unlock(&trava);}
    }
    if(body&&med.status>=200&&med.status<300&&pareceHtml(body,bytes)){
      printf("[m3u] the list address answered with a web page, not a playlist: check the link\n");fflush(stdout);
      free(body);body=NULL;erroMarcarUrl(url,rev,M3U_ERRO_PAGINA,med.status);   // Casa (2026-12-15)
    }
    if(!body||med.status<200||med.status>=300||med.limitado||bytes<=0){
      // Never the address: it has the user and the password in it.
      printf("[m3u] list not kept in memory: HTTP %d, %ld KB%s\n",med.status,bytes/1024,med.limitado?", over 16 MB":"");fflush(stdout);
      if(med.limitado){pthread_mutex_lock(&trava);if(rev==revisao)grande=1;pthread_mutex_unlock(&trava);}
      // Casa (2026-12-15): over 16 MB is not an error (the guide reads it as a stream); a refusal or no answer is.
      // Casa (2026-12-15): no answer at all (status 0) is told only if the copy on disk gives no channel either and the
      // TV is not offline: at boot the network may not be up yet, and the cached list still works.
      else if(!cancelada&&med.status==0&&!body)semResposta=1;
      else if(!cancelada&&(body||med.status<200||med.status>=300))erroMarcarUrl(url,rev,M3U_ERRO_HTTP,med.status);
      free(body);body=NULL;
    }
    else if(memchr(body,0,(size_t)bytes)){free(body);body=NULL;}
    else {char *b=realloc(body,(size_t)bytes+1);if(b){body=b;body[bytes]=0;daRede=1;}else{free(body);body=NULL;}}
  }
  if(!body)body=dados_ler(nome);
  M3uCanal *meta=body?calloc(GUIACORTE_MAX_CANAL,sizeof *meta):NULL;
  char *cache=body&&daRede?strdup(body):NULL;
  int totalNovo=0,n=meta?m3u_processar(body,url,meta,GUIACORTE_MAX_CANAL,descoberta,sizeof descoberta,&totalNovo):0;
  free(body);
  if(semResposta&&!n&&!rede_saude_offline())erroMarcarUrl(url,rev,M3U_ERRO_HTTP,0);
  // A malformed HTTP 200 must preserve the previous playlist, too.
  if(!n&&daRede&&meta){
    erroMarcarUrl(url,rev,M3U_ERRO_VAZIA,200);   // Casa (2026-12-15): HTTP 200 but no channel in it
    free(cache);cache=NULL;daRede=0;body=dados_ler(nome);
    if(body)n=m3u_processar(body,url,meta,GUIACORTE_MAX_CANAL,descoberta,sizeof descoberta,&totalNovo);
    free(body);
  }
  M3uLigacao *novo=n?calloc((size_t)n,sizeof *novo):NULL;
  int alocadas=0;
  if(novo)for(int i=0;i<n;i++){
    snprintf(novo[i].id,sizeof novo[i].id,"%s",meta[i].id);
    novo[i].url=strdup(meta[i].url);novo[i].cabecalhos=strdup(meta[i].cabecalhos);alocadas=i+1;
    if(!novo[i].url||!novo[i].cabecalhos){n=0;break;}
  }
  if(!novo)n=0;
  int gravar=0;
  pthread_mutex_lock(&trava);
  if(n>0&&rev==revisao&&p==perfil&&nv_perfil_sessao_travar(sessao)){
    liberarLigacoes(canais,nCanais);canais=novo;novo=NULL;nCanais=n;total=totalNovo;
    carregada=daRede?time(NULL):(renovar?0:time(NULL));renovarCache=0;
    snprintf(epgDetectada,sizeof epgDetectada,"%s",descoberta);
    if(saida){if(n>max)n=max;memcpy(saida,meta,sizeof *saida*(size_t)n);}
    gravar=cache!=NULL;
    nv_perfil_sessao_destravar();
    printf("[m3u] %d channel(s) loaded, %d declared\n",nCanais,totalNovo);fflush(stdout);
  } else n=0;
  pthread_mutex_unlock(&trava);
  // Casa (2026-12-15): the cache copy (up to 16 MB) is written outside `trava`, which the Settings
  // getter (m3u_configurado, called while the row is drawn) also takes; cargaTrava still serializes writers of this file,
  // and the session is checked again so a profile switch in between never gets the other profile's list.
  if(gravar&&nv_perfil_sessao_travar(sessao)){
    dados_gravar_leve(nome,cache);nv_perfil_sessao_destravar();
    // A "forget list" or a new URL that ran during the write already deleted this file: do not resurrect it.
    pthread_mutex_lock(&trava);if(rev!=revisao)dados_apagar(nome);pthread_mutex_unlock(&trava);
  }
  liberarLigacoes(novo,novo?alocadas:0);free(meta);free(cache);pthread_mutex_unlock(&cargaTrava);return n;
}
// Casa (2026-12-15): the reason a list failed, for a warning on screen (Reddit: "errors explained on screen"). Set by the
// loading worker, taken once by the main loop (m3u_erro_pegar), never with the address in it. One warning per list URL.
// The key mixes the list URL in, because each list source (m3u_fonte_*) counts its own revisions from zero.
static int erroCodigo,erroStatus; static uint64_t erroChaveMostrada=~(uint64_t)0;
static void erroMarcarUrl(const char *url,uint64_t rev,int codigo,int status){
  uint64_t h=1469598103934665603ull^rev;for(const char *c=url;*c;c++)h=(h^(unsigned char)*c)*1099511628211ull;
  if(__atomic_exchange_n(&erroChaveMostrada,h,__ATOMIC_ACQ_REL)==h)return;
  __atomic_store_n(&erroStatus,status,__ATOMIC_RELAXED);__atomic_store_n(&erroCodigo,codigo,__ATOMIC_RELEASE);
}
int m3u_erro_pegar(int *status){
  int c=__atomic_exchange_n(&erroCodigo,0,__ATOMIC_ACQ_REL);
  if(status)*status=__atomic_load_n(&erroStatus,__ATOMIC_RELAXED);
  return c;
}
int m3u_canais_sessao(M3uCanal *out,int max,uint64_t sessao) {
  return !out||max<1?0:atualizar(sessao,0,out,max);
}
int m3u_ultimo_total(void){pthread_mutex_lock(&trava);int n=total;pthread_mutex_unlock(&trava);return n;}
// Casa (2026-12-14): THE CHANNEL OF A BIG LIST. The map above keeps the first GUIACORTE_MAX_CANAL channels of a
// list of at most 16 MB, while the guide reads up to 200 MB as a stream: a channel of a big list was on
// screen and, when its link had to be resolved again, was not in the map. Here the list is read as a stream
// too, one entry at a time, until the channel asked for; only that one is kept.
typedef struct {
  const char *id,*origem; char entrada[16*1024]; size_t n,linha; int estourou,achou,lidas; uint64_t sessao;
  M3uCanal c;
} M3uProcura;
static int entradaProcura(M3uProcura *x) {
  char epgFora[8],outro[32];int t=0;
  x->lidas++;
  if(m3u_processar(x->entrada,x->origem,&x->c,1,epgFora,sizeof epgFora,&t)!=1)return 0;
  if(!strcmp(x->c.id,x->id))return 1;
  // Same name and group with another link: the parser adds the link to the id (see m3u_parse.c).
  snprintf(outro,sizeof outro,"nvm3u:%016" PRIx64,hashMais(strtoull(x->c.id+6,NULL,16),x->c.url));
  return !strcmp(outro,x->id);
}
static void recomecarProcura(M3uProcura *x) {
  strcpy(x->entrada,"#EXTM3U\n");x->n=x->linha=strlen(x->entrada);x->estourou=0;
}
static int alimentarProcura(const char *d,size_t n,void *u) {
  M3uProcura *x=u;
  if(cancelada||!nv_perfil_sessao_atual(x->sessao))return 0;
  for(size_t i=0;i<n;i++) {
    char ch=d[i]=='\r'?'\n':d[i];
    if(!ch)ch=' ';
    if(x->n+2>=sizeof x->entrada){x->estourou=1;x->n=x->linha;}
    x->entrada[x->n++]=ch;
    if(ch!='\n')continue;
    const char *l=x->entrada+x->linha,*fim=x->entrada+x->n;
    while(l<fim&&isspace((unsigned char)*l))l++;
    if(l==fim||*l=='#'){if(l==fim)x->n=x->linha;else x->linha=x->n;continue;}
    x->entrada[x->n]=0;
    if(!x->estourou&&entradaProcura(x)){x->achou=1;return 0;}
    recomecarProcura(x);
  }
  return 1;
}
// A channel that a complete reading did not find is not looked for again for a while: each search is the whole list.
#define PROCURA_NAO_S 300
static pthread_mutex_t naoTrava=PTHREAD_MUTEX_INITIALIZER;
static struct{char id[80];uint64_t chave;time_t ate;}naoAchado;
static int naoEsta(const char *id,uint64_t h) {
  pthread_mutex_lock(&naoTrava);
  int r=naoAchado.chave==h&&!strcmp(naoAchado.id,id)&&naoAchado.ate>time(NULL);
  pthread_mutex_unlock(&naoTrava);return r;
}
static void marcarNaoEsta(const char *id,uint64_t h) {
  pthread_mutex_lock(&naoTrava);
  snprintf(naoAchado.id,sizeof naoAchado.id,"%s",id);naoAchado.chave=h;naoAchado.ate=time(NULL)+PROCURA_NAO_S;
  pthread_mutex_unlock(&naoTrava);
}
static int procurarFluxo(const char *id,uint64_t sessao) {
  char url[1100];uint64_t rev,h=0;int st=0,ok=0,leu=0;long long bytes=0;
  M3uProcura *x=calloc(1,sizeof *x);if(!x)return 0;
  pthread_mutex_lock(&cargaTrava);
  pthread_mutex_lock(&trava);carregar();
  snprintf(url,sizeof url,"%s",lista);rev=revisao;cancelada=0;int vlc=vlcRevisao==rev+1;
  pthread_mutex_unlock(&trava);
  if(url[0])h=hash(url);
  if(url[0]&&!naoEsta(id,h)) {
    x->id=id;x->origem=url;x->sessao=sessao;recomecarProcura(x);
    leu=rede_baixar_fluxo(url,120,vlc?UA_VLC:NULL,alimentarProcura,x,200LL<<20,&st,&bytes);
    if(!x->achou&&!x->estourou&&!cancelada&&x->n>x->linha) { // last line without a line break
      x->entrada[x->n]=0;if(x->entrada[x->linha]!='#')x->achou=entradaProcura(x);
    }
    if(leu&&!x->achou&&!cancelada)marcarNaoEsta(id,h);
    printf("[m3u] channel looked for in the list: %s, HTTP %d, %lld KB, %d entries\n",x->achou?"found":"not found",st,bytes/1024,x->lidas);fflush(stdout);
  }
  if(x->achou) {
    M3uLigacao a={0};
    snprintf(a.id,sizeof a.id,"%s",id);a.url=strdup(x->c.url);a.cabecalhos=strdup(x->c.cabecalhos);
    pthread_mutex_lock(&trava);
    if(a.url&&a.cabecalhos&&rev==revisao&&nv_perfil_sessao_atual(sessao)){esquecerAchado(&achado);achado=a;ok=1;}
    else esquecerAchado(&a);
    pthread_mutex_unlock(&trava);
  }
  pthread_mutex_unlock(&cargaTrava);free(x);return ok;
}
static const M3uLigacao *ligacaoDe(const char *id) {   // with `trava` held
  if(achado.url&&!strcmp(id,achado.id))return &achado;
  for(int i=0;i<nCanais;i++)if(!strcmp(id,canais[i].id))return &canais[i];
  return NULL;
}
static int urlDe(const char *id,char *out,unsigned n,uint64_t sessao) {
  int ok=0;pthread_mutex_lock(&trava);carregar();
  const M3uLigacao *l=nv_perfil_sessao_atual(sessao)?ligacaoDe(id):NULL;
  if(l){int k=snprintf(out,n,"%s",l->url);ok=k>0&&(unsigned)k<n;}
  pthread_mutex_unlock(&trava);return ok;
}
static int resolverSessao(const char *id,char *out,unsigned n,uint64_t sessao,int renovar) {
  if(n)out[0]=0;
  if(!m3u_e_id(id)||!nv_perfil_sessao_atual(sessao))return 0;
  if(!renovar&&urlDe(id,out,n,sessao))return 1;
  pthread_mutex_lock(&trava);carregar();int emFluxo=grande;
  if(renovar)esquecerAchado(&achado);
  pthread_mutex_unlock(&trava);
  if(!emFluxo) {
    if(atualizar(sessao,renovar,NULL,0)&&urlDe(id,out,n,sessao))return 1;
    // Not in the map: worth a second reading only if the list was too big or longer than the map.
    pthread_mutex_lock(&trava);emFluxo=grande||total>nCanais;pthread_mutex_unlock(&trava);
  }
  return emFluxo&&procurarFluxo(id,sessao)&&urlDe(id,out,n,sessao);
}
static int cabecalhos(const char *id,char *out,unsigned n) {
  if(n)out[0]=0;
  pthread_mutex_lock(&trava);carregar();int ok=0;
  const M3uLigacao *l=ligacaoDe(id);
  if(l){int k=snprintf(out,n,"%s",l->cabecalhos);ok=k>=0&&(unsigned)k<n;}
  pthread_mutex_unlock(&trava);return ok;
}
void m3u_recarregar(void){pthread_mutex_lock(&trava);carregar();carregada=0;renovarCache=1;pthread_mutex_unlock(&trava);}

void m3u_fonte_selecionar(unsigned id){atomic_store(&contaEditada,id);}
int m3u_fonte_configurado(unsigned id){unsigned a=usarFonte(id);int r=m3u_configurado();usarFonte(a);return r;}
int m3u_fonte_canais(unsigned id,M3uCanal *out,int max,uint64_t sessao){
  unsigned a=usarFonte(id);int n=m3u_canais_sessao(out,max,sessao);
  for(int i=0;i<n;i++){char original[80];snprintf(original,sizeof original,"%s",out[i].id);
    if(!iptvid_montar("nvm3u:",id,original,out[i].id,sizeof out[i].id)){n=i;break;}}
  usarFonte(a);return n;
}
int m3u_fonte_urls(unsigned id,char *url,unsigned nUrl,char *grade,unsigned nGrade) {
  if (!url || !nUrl || !grade || !nGrade) return 0;
  unsigned a=usarFonte(id);
  pthread_mutex_lock(&trava);carregar();
  int l=snprintf(url,nUrl,"%s",lista),e=snprintf(grade,nGrade,"%s",epg);
  int ok=l>0&&(unsigned)l<nUrl&&e>=0&&(unsigned)e<nGrade;
  if(!ok)url[0]=grade[0]=0;
  pthread_mutex_unlock(&trava);usarFonte(a);return ok;
}
int m3u_fonte_epg(unsigned id,char *out,unsigned n){unsigned a=usarFonte(id);int r=m3u_url_epg(out,n);usarFonte(a);return r;}
int m3u_fonte_total(unsigned id){unsigned a=usarFonte(id);int r=m3u_ultimo_total();usarFonte(a);return r;}
void m3u_fonte_recarregar(unsigned id){unsigned a=usarFonte(id);m3u_recarregar();usarFonte(a);}
void m3u_fonte_esquecer(unsigned id){unsigned a=usarFonte(id);m3u_esquecer();usarFonte(a);}
int m3u_resolver_sessao(const char *id,char *out,unsigned n,uint64_t sessao,int renovar){
  unsigned f;char original[80];if(!m3u_e_id(id)||!iptvid_ler("nvm3u:",id,&f,original,sizeof original))return 0;
  unsigned a=usarFonte(f);int r=resolverSessao(original,out,n,sessao,renovar);usarFonte(a);return r;
}
int m3u_cabecalhos(const char *id,char *out,unsigned n){
  unsigned f;char original[80];if(n)out[0]=0;
  if(!m3u_e_id(id)||!iptvid_ler("nvm3u:",id,&f,original,sizeof original))return 0;
  unsigned a=usarFonte(f);int r=cabecalhos(original,out,n);usarFonte(a);return r;
}

void m3u_fontes_invalidar(void) {
  pthread_mutex_lock(&fontesTrava);
  for(FonteContexto *c=fontesContextos;c;c=c->proximo){ pthread_mutex_lock(&c->trava_);c->cancelada_=1;c->revisao_++;c->lido_=0;
    esquecerAchado(&c->achado_);c->grande_=0;
    liberarLigacoes(c->canais_,c->nCanais_);c->canais_=NULL;c->nCanais_=c->total_=0;c->carregada_=0;
    c->lista_[0]=c->epg_[0]=c->epgDetectada_[0]=0;
    pthread_mutex_unlock(&c->trava_); }
  pthread_mutex_unlock(&fontesTrava);
}
