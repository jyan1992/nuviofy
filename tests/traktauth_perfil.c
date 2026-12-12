// THE TRAKT LINK IS PER PROFILE.
//
// Report from the owner (LG C9, account with 2 profiles): "profile 2 shows the same rows,
// Trakt, everything from profile 1". The switch log said "[trakt] vinculo
// desta TV mantido": the token lived in a trakt.txt per DEVICE, and profile 2,
// which has no Trakt credential on the account, kept using the one from 1.
//
// Here: profile 1 linked and 2 not; switching to 2 leaves no token and no state;
// going back to 1 restores it; authorizing on 2 writes only the file of 2; the old
// trakt.txt becomes profile 1's and nobody else's; a renewal that returns after the
// switch goes to the file of the profile that asked for it; sign out erases everything.
//
// No SDL, no network and no disk: the "disk" is an in-memory table and the network
// returns fixed answers. The tokens are fake.
#include "traktauth.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

// ---- disco em memoria ---------------------------------------------------------

#include "sync.h"
#define ARQ_MAX 32
static struct { char nome[48]; char *conteudo; } arqs[ARQ_MAX];
static pthread_mutex_t travaArq = PTHREAD_MUTEX_INITIALIZER;

static int achar(const char *nome) {
  int i;
  for (i = 0; i < ARQ_MAX; i++) if (arqs[i].conteudo && !strcmp(arqs[i].nome, nome)) return i;
  return -1;
}
char *dados_ler(const char *nome) {
  char *r = NULL;
  int i;
  pthread_mutex_lock(&travaArq);
  i = achar(nome);
  if (i >= 0) r = strdup(arqs[i].conteudo);
  pthread_mutex_unlock(&travaArq);
  return r;
}
int dados_gravar(const char *nome, const char *c) {
  int i;
  pthread_mutex_lock(&travaArq);
  i = achar(nome);
  if (i < 0) for (i = 0; i < ARQ_MAX && arqs[i].conteudo; i++) { }
  assert(i < ARQ_MAX);
  free(arqs[i].conteudo);
  snprintf(arqs[i].nome, sizeof arqs[i].nome, "%s", nome);
  arqs[i].conteudo = strdup(c);
  pthread_mutex_unlock(&travaArq);
  return 1;
}
int dados_apagar(const char *nome) {
  int i;
  pthread_mutex_lock(&travaArq);
  i = achar(nome);
  if (i >= 0) { free(arqs[i].conteudo); arqs[i].conteudo = NULL; }
  pthread_mutex_unlock(&travaArq);
  return i >= 0;
}
static int existe(const char *nome) {
  char *b = dados_ler(nome);
  free(b);
  return b != NULL;
}
static int contem(const char *nome, const char *trecho) {
  char *b = dados_ler(nome);
  int sim = b && strstr(b, trecho);
  free(b);
  return sim;
}

// ---- trakt.c e o resto --------------------------------------------------------

static char definido[300];
static int  ativo, nEsquecer, nDefinir;
int trakt_definir(const char *tk, const char *cli) {
  (void)cli;
  snprintf(definido, sizeof definido, "%s", tk ? tk : "");
  ativo = 1;
  nDefinir++;
  return 1;
}
void trakt_esquecer(void) { definido[0] = 0; ativo = 0; nEsquecer++; }
int  trakt_ativo(void)    { return ativo; }
int  trakt_recusada(void) { return 0; }
void trakt_sessao_morta(void) {}

const char *nuvem_trakt_cliente(void) { return "cliente-teste"; }
const char *nuvem_trakt_segredo(void) { return "segredo-teste"; }
int  sessao_logada(void)  { return 0; }
SyncEstado sync_estado(void) { return SYNC_PRONTO; }
int  sync_empurrar_credencial(const char *p, const char *j) { (void)p; (void)j; return 0; }
static int nRepetir;
void desc_repetir(void)   { nRepetir++; }
const char *i18n(const char *s) { return s; }
const char *idioma_mes_data(int mes, const char *nomePt) { (void)mes; return nomePt; }

// The network: device code, code token and renewal. `segurar` holds the response until the test
// releases it, and that is how the profile switch happens while the request is in flight.
static volatile int segurar, noAr;
static char tokenDoCodigo[64] = "FALSO-P2";
char *rede_postar_st(const char *url, int segundos, const char *const *cab,
                     const char *corpo, int *status) {
  char *r = malloc(512);
  (void)segundos; (void)cab; (void)corpo;
  noAr = 1;
  while (segurar) usleep(1000);
  if (strstr(url, "/oauth/device/code")) {
    snprintf(r, 512, "{\"device_code\":\"DC-FALSO\",\"user_code\":\"ABCD1234\","
                     "\"verification_url\":\"https://trakt.tv/activate\","
                     "\"expires_in\":600,\"interval\":1}");
    *status = 200;
  } else if (strstr(url, "/oauth/device/token")) {
    snprintf(r, 512, "{\"access_token\":\"%s\",\"refresh_token\":\"R-%s\","
                     "\"created_at\":%ld,\"expires_in\":7776000}",
             tokenDoCodigo, tokenDoCodigo, (long)time(NULL));
    *status = 200;
  } else if (strstr(url, "/oauth/token")) {
    snprintf(r, 512, "{\"access_token\":\"RENOVADO-P1\",\"refresh_token\":\"R-NOVO\","
                     "\"created_at\":%ld,\"expires_in\":7776000}", (long)time(NULL));
    *status = 200;
  } else {
    snprintf(r, 512, "{}");
    *status = 404;
  }
  noAr = 0;
  return r;
}

char *rede_postar_st_retry(const char *url, int segundos, const char *const *cab,
                           const char *corpo, int *status, int *retry) {
  if (retry) *retry = 0;
  return rede_postar_st(url, segundos, cab, corpo, status);
}

// ---- utilidades ---------------------------------------------------------------

static unsigned relogio = 1000;
static int rodaAte(int (*cond)(void), int ms) {
  int t;
  for (t = 0; t < ms; t += 5) {
    relogio += 5;
    traktauth_passo(relogio);
    if (cond()) return 1;
    usleep(5000);
  }
  return cond();
}
static int aguardando(void) { return traktauth_estado() == TRA_AGUARDANDO; }
static int ligadoP2(void)   { return !strcmp(definido, "FALSO-P2"); }
static int p1Renovado(void) { return contem("trakt-p1.txt", "RENOVADO-P1"); }

static void linhaToken(char *dst, size_t n, const char *tk, long criado, long expira) {
  snprintf(dst, n, "%s\tcliente-teste\tR-%s\t%ld\t%ld\t0\n", tk, tk, criado, expira);
}

int main(void) {
  char linha[256];
  long agora = (long)time(NULL);

  // 1. MIGRATION: the old trakt.txt belongs to profile 1, and only to it. The app opens
  //    on profile 2 (saved yesterday): the old file becomes trakt-p1.txt, 2
  //    stays WITHOUT a link, and no trakt-p2.txt appears.
  traktauth_esquecer();
  linhaToken(linha, sizeof linha, "FALSO-P1", agora, 7776000);
  dados_gravar("trakt.txt", linha);
  assert(traktauth_carregar_perfil(2) == 0);
  assert(!existe("trakt.txt"));
  assert(contem("trakt-p1.txt", "FALSO-P1"));
  assert(!existe("trakt-p2.txt"));
  assert(!ativo && !definido[0] && nDefinir == 0);
  assert(traktauth_estado() == TRA_PARADO);
  assert(traktauth_perfil() == 2);
  printf("ok  trakt.txt antigo migra para o perfil 1 e o 2 nao herda\n");

  // 2. GOING BACK TO PROFILE 1 restores its link.
  assert(traktauth_trocar_perfil(1) == 1);
  assert(ativo && !strcmp(definido, "FALSO-P1"));
  assert(traktauth_estado() == TRA_LIGADO);
  // Switching to the SAME profile changes nothing.
  nEsquecer = 0;
  assert(traktauth_trocar_perfil(1) == 0);
  assert(nEsquecer == 0 && ativo);
  printf("ok  perfil 1 volta com o vinculo dele; mesmo perfil e no-op\n");

  // 3. PROFILE 1 LINKED -> PROFILE 2: nothing from 1 stays. Neither the token in trakt.c
  //    (trakt_esquecer), nor the state, nor a pending code.
  nEsquecer = 0;
  assert(traktauth_trocar_perfil(2) == 1);   // estava ligado: home remonta
  assert(nEsquecer == 1);
  assert(!ativo && !definido[0]);
  assert(traktauth_estado() == TRA_PARADO);
  assert(!traktauth_codigo()[0] && !traktauth_erro()[0]);
  // The account credential applied on top (sync.c calls trakt_definir) goes out on the
  // next switch the same way: trocar_perfil forgets whatever is in use.
  trakt_definir("DA-CONTA-P2", "cliente-teste");
  assert(traktauth_trocar_perfil(1) == 1);
  assert(!strcmp(definido, "FALSO-P1"));
  assert(traktauth_trocar_perfil(2) == 1);
  assert(!ativo);
  printf("ok  troca para o perfil 2 nao deixa token nem estado do 1\n");

  // 4. AUTHORIZING ON PROFILE 2 writes only the file of 2.
  traktauth_comecar();
  assert(rodaAte(aguardando, 3000));
  assert(!strcmp(traktauth_codigo(), "ABCD1234"));
  assert(existe("trakt-fluxo-p2.txt") && !existe("trakt-fluxo-p1.txt"));
  assert(rodaAte(ligadoP2, 5000));
  assert(traktauth_estado() == TRA_LIGADO);
  assert(contem("trakt-p2.txt", "FALSO-P2"));
  assert(contem("trakt-p1.txt", "FALSO-P1") && !contem("trakt-p1.txt", "FALSO-P2"));
  assert(!existe("trakt-fluxo-p2.txt"));
  assert(!existe("trakt.txt"));
  printf("ok  autorizar no perfil 2 grava trakt-p2.txt e nao toca no 1\n");

  // And each one gets back its own.
  assert(traktauth_trocar_perfil(1) == 1 && !strcmp(definido, "FALSO-P1"));
  assert(traktauth_trocar_perfil(2) == 1 && !strcmp(definido, "FALSO-P2"));
  printf("ok  cada perfil carrega o proprio vinculo\n");

  // 5. RENEWAL IN FLIGHT DURING THE SWITCH. Profile 1 with a token expired on paper:
  //    the renewal goes out on the first step, gets stuck on the network, and the person
  //    switches to profile 3. The answer is for 1: it goes to trakt-p1.txt (the old refresh
  //    died in it) and 3 sees nothing.
  linhaToken(linha, sizeof linha, "VENCIDO-P1", agora - 9000, 60);
  dados_gravar("trakt-p1.txt", linha);
  assert(traktauth_trocar_perfil(1) == 1);
  assert(!ativo);                          // expired: not defined, renews first
  segurar = 1;
  relogio += 5; traktauth_passo(relogio);  // solta o fio da renovacao
  { int t; for (t = 0; t < 2000 && !noAr; t++) usleep(1000); }
  assert(noAr);
  nDefinir = 0;
  assert(traktauth_trocar_perfil(3) == 1);   // o 1 tinha vinculo: remonta
  assert(!ativo && traktauth_estado() == TRA_PARADO);
  segurar = 0;
  assert(rodaAte(p1Renovado, 3000));
  { int t; for (t = 0; t < 50; t++) { relogio += 5; traktauth_passo(relogio); usleep(2000); } }
  assert(nDefinir == 0 && !ativo);         // nothing applied on profile 3
  assert(!existe("trakt-p3.txt"));
  assert(traktauth_estado() == TRA_PARADO);
  assert(nRepetir == 1);                   // only the remounting of the link of 2
  assert(traktauth_trocar_perfil(1) == 1 && !strcmp(definido, "RENOVADO-P1"));
  printf("ok  renovacao que volta depois da troca vai para o perfil que pediu\n");

  // 6. OLD FILE WITH PROFILE 1 ALREADY SEPARATED: the old one is stale and goes away,
  //    without overwriting the one of 1.
  dados_gravar("trakt.txt", "VELHO\tcliente-teste\n");
  assert(traktauth_carregar_perfil(1) == 1);
  assert(!existe("trakt.txt"));
  assert(contem("trakt-p1.txt", "RENOVADO-P1"));
  printf("ok  trakt.txt antigo nao passa por cima do trakt-p1.txt\n");

  // 7. SAIR DA CONTA apaga o vinculo de TODOS os perfis.
  traktauth_esquecer();
  assert(!existe("trakt-p1.txt") && !existe("trakt-p2.txt") && !existe("trakt.txt"));
  assert(traktauth_estado() == TRA_PARADO && traktauth_perfil() == 1);
  printf("ok  sair apaga o vinculo de todos os perfis\n");

  printf("traktauth_perfil: tudo ok\n");
  return 0;
}
