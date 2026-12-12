// Disk cache of the catalog: WHERE it is written and WHOSE it is.
//
// The two defects this file covers were invisible on the Mac and fatal on Tizen
// and after a logout, respectively:
//
//   (a) the cache went to the PACKAGE folder (`dirArte`). On Tizen /app/art comes
//       from --preload-file, that is MEMFS: RAM wiped at every reload. The write
//       does not fail, the file simply does not exist at the next opening, and the
//       app paid again the 14.5 s of network measured on the TV.
//
//   (b) the header validated only the STRUCTURE (magic, version, sizeof, counts).
//       After switching account or profile, the home was born with the PREVIOUS
//       catalog, and each CatFileira carries `base[600]`, a field of that size
//       because Xperience embeds a JWT in the PATH. The file is a credential.
//
// Only src/catalogo.c is linked, with doubles for everything else: the cache does
// not depend on SDL, on the network or on discovery, and linking the whole app here
// would make the test slow and fragile (same reason as tests/catordem.sh).
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include "../src/catalogo.h"
#include "../src/progresso.h"

// The cache writes the language in the header (text already built cannot be read
// back in the wrong language). 0 = Portuguese, which is the default.
int ajustes_idioma_ingles(void) { return 0; }
int ajustes_idioma(void) { return 0; }
// cat_carregar translates the catalog type label of the package through here.
// Returning the entry is what i18n does in Portuguese, which is this test's language.
const char *i18n(const char *s) { return s; }
const char *idioma_mes_data(int mes, const char *nomePt) { (void)mes; return nomePt; }

// --- DOUBLES ------------------------------------------------------------------
// The writable folder and the identity are inputs of the test, not of the
// environment: it is by changing them that the rule is exercised.
static char  dirDados[512];
static char  usuarioAtual[64];
static int   perfilAtual = 1;

const char *dados_dir(void)     { return dirDados; }
const char *sessao_usuario(void){ return usuarioAtual; }
int         perfis_ativo(void)  { return perfilAtual; }

const char *desc_genero_pt(const char *g) { return g; }
int prog_ler(ProgRegistro *saida, int max) { (void)saida; (void)max; return 0; }
int prog_gravar_local(const char *imdb, int t, int e, double p, double d, int tocou) {
  (void)imdb; (void)t; (void)e; (void)p; (void)d; (void)tocou; return 0;
}


#include <time.h>
#include "nvtmp.h"
static double agora(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1e3+t.tv_nsec/1e6;}
int main(int argc,char**argv){
  int nit = argc>1?atoi(argv[1]):1600, nf=16, i;
  CatItem *l=calloc(nit,sizeof *l); CatFileira *f=calloc(nf,sizeof *f);
  double t0,t1,t2;
  snprintf(dirDados,sizeof dirDados,"%s",nvt("/catbench-dir")); mkdir(dirDados,0755);
  snprintf(usuarioAtual,sizeof usuarioAtual,"u1");
  for(i=0;i<nit;i++){snprintf(l[i].imdb,sizeof l[i].imdb,"tt%07d",i);snprintf(l[i].titulo,sizeof l[i].titulo,"Titulo %d",i);
    snprintf(l[i].poster,sizeof l[i].poster,"https://images.metahub.space/poster/medium/tt%07d/img",i);
    snprintf(l[i].backdrop,sizeof l[i].backdrop,"https://images.metahub.space/background/medium/tt%07d/img",i);
    snprintf(l[i].logo,sizeof l[i].logo,"https://images.metahub.space/logo/medium/tt%07d/img",i);
    snprintf(l[i].genero,sizeof l[i].genero,"Filme · Drama · Misterio");
    memset(l[i].sinopse,'s',350);
    for(int e=0;e<6;e++){snprintf(l[i].elenco[e].nome,64,"Ator Numero %d",e);snprintf(l[i].elenco[e].papel,64,"Personagem %d",e);snprintf(l[i].elenco[e].foto,512,"https://image.tmdb.org/t/p/w185/abcdefghijklmnop%d.jpg",e);}}
  for(i=0;i<nf;i++){snprintf(f[i].chave,sizeof f[i].chave,"row%d",i);f[i].ini=i*(nit/nf);f[i].n=nit/nf;}
  for(int r=0;r<3;r++){
    t0=agora(); cat_definir_tudo(l,nit,f,nf); t1=agora();
    printf("ret=%d\n",cat_gravar_cache(dirDados)); t2=agora();
    { double t3=agora(); int ok=cat_ler_cache(dirDados); double t4=agora();
      int same = ok && cat_n()==nit && !memcmp(cat_item(7),&l[7],sizeof(CatItem)) && !memcmp(cat_item(nit-1),&l[nit-1],sizeof(CatItem));
      printf("ler_cache=%.1f ms roundtrip=%s\n",t4-t3,same?"IGUAL":"DIFERENTE"); }
    printf("itens=%d sizeof(CatItem)=%zu definir_tudo=%.1f ms gravar_cache=%.1f ms (%.1f MB)\n",nit,sizeof(CatItem),t1-t0,t2-t1,nit*(double)sizeof(CatItem)/1048576);
  }
  return 0;}
