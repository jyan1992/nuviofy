// Casa (2026-12-18): the green thumb's average and freeze (src/polegar.h).
#include "polegar.h"
#include <assert.h>
#include <stdio.h>
int ajustes_mdblist_fonte(int f){(void)f;return 1;}
int ajustes_nota_titulo(int f){(void)f;return 0;}
int perfil_infantil(int i){(void)i;return 0;}
int perfis_ativo(void){return 1;}
int main(void){
  int cru[EX_NFONTES]={0};
  cru[EX_IMDB]=62; cru[EX_TRAKT]=860;
  assert(polegar_media(cru)==74);
  cru[EX_METAUSER]=80; assert(polegar_media(cru)==74);
  int d[3]={72,0,80}; assert(polegar_media_decimos(d,3)==76);
  assert(polegar_valor("tt1",62,0,1000)==0);
  assert(polegar_valor("tt1",74,0,2000)==0);
  assert(polegar_valor("tt1",74,0,2900)==0); assert(polegar_valor("tt1",74,0,3600)==74);
  assert(polegar_valor("tt1",90,1,3700)==74);
  assert(polegar_valor("tt2",50,0,10000)==0);
  assert(polegar_valor("tt2",50,0,20000)==0); /* wait restarts after a gap */
  assert(polegar_valor("tt2",55,1,20100)==55);
  /* polegar_espera: open while it may land, closed once frozen, complete, or past POLEGAR_SLOT_MS */
  assert(polegar_espera("tt9",0,0)==1);
  assert(polegar_valor("tt9",0,0,30000)==0);
  assert(polegar_espera("tt9",0,30500)==1);
  assert(polegar_espera("tt9",1,30500)==0);
  for (unsigned t=30500;t<=38100;t+=500) polegar_valor("tt9",0,0,t);
  assert(polegar_espera("tt9",0,38100)==0);
  assert(polegar_espera("tt1",0,40000)==0);
  puts("polegar OK"); return 0; }
