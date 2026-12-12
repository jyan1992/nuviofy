#include "streams.h"
#include "nvtmp.h"
#include "catalogo.h"
#include "episodios.h"
#include "player.h"
#include "ajustes.h"
#include "faixas.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "extras.h"
#include "trakt.h"
#include "traktscrobble.h"
#include "addons.h"
#include "rede.h"
#include "detail.h"
#include "home.h"
#include "menu.h"
#include "continuar.h"
#include "legenda.h"
#include "intro.h"
#include "perfil.h"
#include "salvospainel.h"
#include "salvos.h"
#include "social.h"
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern int cat_historico_estado_item(int indice);
extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);

// THE KEYDOWN+KEYUP PAIR, not just the KEYDOWN. The episode sheet started deciding the OK on the key's UP, because it is the one that knows the DURATION, and the duration is what separates "open the episode" from "hold to mark as watched". Sending only the press left the tap half done, and the test caught it in the first round. A real controller always sends both.
static void tecla(SDL_Keycode k) {
  SDL_Event e={0};
  e.type=SDL_KEYDOWN;e.key.keysym.sym=k;episodios_evento(&e);
  e.type=SDL_KEYUP;episodios_evento(&e);
}
static void teclaPlayer(SDL_Keycode k) {
  SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=k;player_evento(&e);
}
static void teclaMenu(SDL_Keycode k) {
  SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=k;menu_evento(&e);
  e.type=SDL_KEYUP;menu_evento(&e);
}
// The "watched" decision of fecharSessao: the end by the card rule AND the proof of real playback. The full sessions (fake pipeline, counted destinations) are in tests/player_visto_trailer.c; this binary links the real video.c.
static int saidaVisto(double pos, double dur, double cred, double assistido, double de) {
  int chegou;
  return player_regra_visto(de, assistido, pos, player_regra_concluiu(pos, dur, cred), &chegou);
}
// Simulated source ready: with the source still opening, DOWN expands the card (8bf0ae88) instead of hiding the controls, which is what these cases test.
static void comFonte(void) {
  static const VideoSimulacao sim={.aceita=1,.pronto=1};
  video_simular(&sim);player_definir_fonte("https://example.invalid/e.mp4");
}
// Serie com fonte pronta (cca9acf95): Play, Proximo, Recarregar, Legendas.
static void paraLegendas(void) {
  teclaPlayer(SDLK_RIGHT);teclaPlayer(SDLK_RIGHT);teclaPlayer(SDLK_RIGHT);
}
static void testar(void) {
  // #205 MUST NOT REGRESS #100. Here at the top because they do not depend on state.
  assert(saidaVisto(2400, 2700, 2400, 2400, 0));    // aceitou o proximo nos creditos (88,9%)
  assert(saidaVisto(1260, 1320, 0, 1170, 0));       // pulou 90 s de abertura, saiu a 60 s do fim
  assert(saidaVisto(2526, 2580, 0, 2526, 0));       // 1,5x: conta a midia tocada, nao o relogio
  assert(saidaVisto(5950, 6000, 0, 2350, 3600));    // retomou em 60% e foi ate o fim
  assert(!saidaVisto(2824, 2843, 0, 133, 0));       // tocou 2 min e buscou o fim: nao viu
  assert(!saidaVisto(69, 129, 0, 69, 0));           // duracao falsa de trailer, sem catalogo
  perfil_iniciar();perfil_abrir();
  assert(perfil_aberto());
  { PerfilDados pd={0};
    snprintf(pd.nome,sizeof pd.nome,"Perfil de teste");
    snprintf(pd.usuario,sizeof pd.usuario,"teste");
    pd.periodo[0]='J'; pd.periodo[1]=0;
    perfil_definir_dados(&pd);
    perfil_definir_carregando(1);
    perfil_definir_erro("rede indisponível");
    perfil_definir_dados(NULL);
  }
  // Without a snapshot, OK on the full screen asks for a new attempt. (This stretch covered the side panel "Sua atividade", which was removed: its three buttons, Fechar, Atualizar and Ver perfil completo, no longer exist, because the two shortcuts that opened the panel now go straight to the destination. What remains testable is the update request and Back.)
  SDL_Event pe={0};pe.type=SDL_KEYDOWN;pe.key.keysym.sym=SDLK_RETURN;
  perfil_evento(&pe);
  assert(perfil_pediu_atualizar());
  pe.key.keysym.sym=SDLK_ESCAPE;perfil_evento(&pe);
  assert(!perfil_aberto() && perfil_quer_sair());

  // SAVED PANEL, what the BLUE key opens now. With the list empty it has no row at all, so OK cannot invent a request to open: it was the easiest path to an index out of range.
  spainel_abrir();
  assert(spainel_aberto() && spainel_visivel());
  { SDL_Event se={0};se.type=SDL_KEYDOWN;
    se.key.keysym.sym=SDLK_DOWN;spainel_evento(&se);
    se.key.keysym.sym=SDLK_RETURN;spainel_evento(&se);
    assert(salvos_n()>0 || spainel_pediu_abrir()==NULL);
    se.key.keysym.sym=SDLK_LEFT;spainel_evento(&se);
    assert(!spainel_aberto()); }
  char json[24000];size_t p=0;
  LegendaCue *lc=NULL;
  int nc=legenda_extrair("WEBVTT\n\n00:00:01.000 --> 00:00:03.250\n<i>Olá &amp; bem-vindo</i>\n\n2\n00:00:04,000 --> 00:00:06,000\nSegunda linha\n",&lc);
  assert(nc==2&&lc[0].inicio==1.0&&lc[0].fim==3.25&&!strcmp(lc[0].texto,"Olá & bem-vindo"));free(lc);
  // FORMAT OF TheIntroDB, which replaced api.introdb.app: key with an ARRAY, times in MILLISECONDS and "credits" in place of "outro". The old payload ("intro":{"start_sec":12,...}) no longer exists in any reply. The fine coverage of the reader is in tests/intro.sh; here only the thread that proves the player still sees both types remains.
  IntroTrecho it[3];int ni=intro_extrair("{\"intro\":[{\"start_ms\":12000,\"end_ms\":44000}],"
                                         "\"credits\":[{\"start_ms\":3000000,\"end_ms\":3060000}]}",it,3);
  assert(ni==2&&it[0].tipo==INTRO_ABERTURA&&it[0].fim==44&&it[1].tipo==INTRO_CREDITOS);
  char legurl[256];
  video_normalizar_url_legenda("https://subs.example/file/123",legurl,sizeof legurl);
  assert(!strcmp(legurl,"https://subs.example/file/123.srt"));
  video_normalizar_url_legenda("https://subs.example/file/123?x=1",legurl,sizeof legurl);
  assert(!strcmp(legurl,"https://subs.example/file/123.srt?x=1"));
  video_normalizar_url_legenda("https://subs.example/file/123.VTT?x=1",legurl,sizeof legurl);
  assert(!strcmp(legurl,"https://subs.example/file/123.VTT?x=1"));
  p+=snprintf(json+p,sizeof json-p,"{\"streams\":[");
  for(int i=0;i<40;i++) p+=snprintf(json+p,sizeof json-p,
    "%s{\"name\":\"Fonte %d\",\"url\":\"https://example.invalid/%d\",\"behaviorHints\":{\"filename\":\"Silo.S02E04.%s\"}}",
    i?",":"",i,i,i==37?"2160p.DV.Atmos.mp4":"1080p.DVDRip.mkv");
  snprintf(json+p,sizeof json-p,"]}");
  Stream *v=NULL;int n=stream_extrair(json,"Fixture",&v);
  assert(n==40 && v[37].dolbyVision && v[37].mp4 && v[37].dolbyAtmos && v[37].altura==2160);
  assert(!v[0].dolbyVision);
  stream_definir_lista(v,n);free(v);
  assert(stream_n()==40 && stream_automatico()==37 && stream_item(40)==NULL);
  stream_definir_lista(NULL,0);assert(stream_n()==0 && stream_automatico()==-1);
  n=stream_extrair("{\"streams\":[{\"infoHash\":\"abc\"},{\"externalUrl\":\"https://example.invalid\"},{\"url\":\"https://example.invalid/a.mp4\",\"title\":\"4K [DV] Atmos\"}]}","Fixture",&v);
  // infoHash is resolvable media; externalUrl alone opens outside and stays hidden. The flags still come out of the title without name/description.
  assert(n==2);
  assert(!v[0].url[0] && !strcmp(v[0].infoHash,"abc"));      // torrent puro
  assert(v[1].mp4 && v[1].dolbyVision && v[1].altura==2160); // flags do "title"
  free(v);
  char longa[4500];memset(longa,'a',sizeof longa);memcpy(longa,"https://example.invalid/",24);longa[4090]=0;
  snprintf(json,sizeof json,"{\"streams\":[{\"url\":\"%s\",\"name\":\"DV/HDR 4K MP4\"}]}",longa);
  n=stream_extrair(json,"Fixture",&v);assert(n==1 && strlen(v[0].url)==4090 && v[0].dolbyVision);free(v);
  longa[4090]='a';longa[4400]=0;
  snprintf(json,sizeof json,"{\"streams\":[{\"url\":\"%s\"}]}",longa);
  n=stream_extrair(json,"Fixture",&v);assert(n==0);free(v);
  CatItem c={0};snprintf(c.tipo,sizeof c.tipo,"series");snprintf(c.titulo,sizeof c.titulo,"Silo");
  c.nTemporadas=2;c.temporadas[0]=1;c.temporadas[1]=2;cat_definir(&c,1);
  CatEp eps[40]={0};
  for(int i=0;i<40;i++){eps[i].temporada=i/20+1;eps[i].episodio=i%20+1;snprintf(eps[i].nome,sizeof eps[i].nome,"Episódio %d",i+1);}
  cat_definir_episodios(0,eps,40);assert(cat_n_episodios(0)==40);
  episodios_abrir(0,2,4);episodios_atualizar(.016f);tecla(SDLK_RETURN);
  int t=0,e=0;assert(!episodios_aberto() && !episodios_escolheu(&t,&e));
  episodios_abrir(0,2,4);episodios_atualizar(.016f);tecla(SDLK_DOWN);tecla(SDLK_RETURN);
  assert(episodios_escolheu(&t,&e) && t==2 && e==5);
  assert(!episodios_escolheu(&t,&e));
  player_abrir(0,NULL);player_definir_episodio(2,4);
  assert(player_carregando());comFonte();assert(!player_carregando());
  // THE ABBREVIATION FOLLOWS THE LANGUAGE: T for Temporada in Portuguese, S for Season in English. It was the fix for issue #12: the sentence is built with snprintf, and i18n started to wrap the FORMAT, so "T%dE%d" has a pair in the table.
  //
  // This line required a fixed "T2E4", so it depended on the MACHINE LANGUAGE: ajustes.c reads the real ajustes.txt, and on this bench it is in English (ingles=1), so the label came out "S2E4" and the test died here. Asking ajustes itself takes the machine out of the picture.
  assert(strstr(player_linha_episodio(), ajustes_idioma_ingles() ? "S2E4" : "T2E4"));
  assert(strstr(player_linha_episodio(),"Episódio 24"));
  assert(player_proximo_episodio()&&player_proximo_episodio()->temporada==2&&player_proximo_episodio()->episodio==5);
  paraLegendas();teclaPlayer(SDLK_RETURN);
  assert(player_pediu_faixas()==2); /* Play, legendas (Glass UI order): no jumps. */
  assert(player_controles_visiveis());
  teclaPlayer(SDLK_DOWN);assert(!player_controles_visiveis());
  teclaPlayer(SDLK_DOWN);assert(player_controles_visiveis());
  // #305: UP on the bar (top, no skippable stretch) hides it; the next key reveals it.
  teclaPlayer(SDLK_UP);assert(player_controles_visiveis());   // botoes -> barra
  teclaPlayer(SDLK_UP);assert(!player_controles_visiveis());  // barra -> esconde
  teclaPlayer(SDLK_UP);assert(player_controles_visiveis());
  teclaPlayer(SDLK_RIGHT);teclaPlayer(SDLK_RIGHT);teclaPlayer(SDLK_RIGHT);teclaPlayer(SDLK_RETURN);
  assert(player_pediu_fontes());   /* legendas -> audio -> proporcao -> fontes */
  player_encerrar();
  // #109: the key that reveals the controls decides the focus. With the focus on Legendas and the controls hidden, OK pauses and the controls rise ON PLAY: the next OK toggles again instead of opening the subtitle sheet. A session without a URL does not have its own video either (record 1518).
  player_abrir(0,NULL);assert(!player_tem_video());player_definir_episodio(2,4);comFonte();
  paraLegendas();      // foco em Legendas
  teclaPlayer(SDLK_DOWN);assert(!player_controles_visiveis());
  teclaPlayer(SDLK_RETURN);assert(player_controles_visiveis());
  teclaPlayer(SDLK_RETURN);assert(player_pediu_faixas()==0);
  // The physical Play/Pause key (SDLK_PAUSE, translated by the Samsung shell) with the controls UP and the focus on Legendas: toggles, does not open the sheet.
  paraLegendas();
  teclaPlayer(SDLK_PAUSE);teclaPlayer(SDLK_RETURN);assert(player_pediu_faixas()==0);
  player_encerrar();
  // #122: the text that AVPlay delivers on onsubtitlechange becomes plain text for the overlay (SRT with HTML tags, ASS with {\tags} and \N).
  { char t[256];
    snprintf(t,sizeof t,"<i>Olá</i><br/><font color=\"#ff0\">mundo</font>\n");
    player_limpar_legenda_nativa(t);assert(!strcmp(t,"Olá\nmundo"));
    snprintf(t,sizeof t,"{\\an8}{\\i1}Letreiro\\Nsegunda\\hlinha{\\i0}");
    player_limpar_legenda_nativa(t);assert(!strcmp(t,"Letreiro\nsegunda linha"));
    // As AVPlay on Tizen 10 really delivered it (emulator, MKV with SRT): "Primeira fala\r\u0000". The NUL cuts the string, and the \r is left over.
    snprintf(t,sizeof t,"Primeira fala\r");
    player_limpar_legenda_nativa(t);assert(!strcmp(t,"Primeira fala"));
    snprintf(t,sizeof t,"Tom &amp; Jerry &lt;3");
    player_limpar_legenda_nativa(t);assert(!strcmp(t,"Tom & Jerry <3"));
    // Outside Samsung there is no embedded subtitle for the app to draw.
    assert(!player_texto_legenda_nativa(t,sizeof t)&&!t[0]); }
  // #121: with the controls HIDDEN, left/right and seek, as on YouTube and Netflix: the controls come up with the focus ON THE BAR and the first tap already moves 10 s. Before, they came up with the focus on the buttons, and the next tap changed button instead of moving forward.
  player_abrir(0,NULL);player_definir_episodio(2,4);comFonte();
  teclaPlayer(SDLK_DOWN);assert(!player_controles_visiveis());
  { float p0=player_posicao_seg();
    teclaPlayer(SDLK_RIGHT);
    assert(player_controles_visiveis() && player_foco_na_barra());
    assert(player_posicao_seg()>p0+5.0f);
    // #128: a seek that starts hidden brings up ONLY the bar and the time, and stays that way while the person is only seeking.
    assert(player_so_barra());
    teclaPlayer(SDLK_RIGHT);assert(player_foco_na_barra()&&player_posicao_seg()>p0+15.0f);
    teclaPlayer(SDLK_LEFT);assert(player_foco_na_barra()&&player_posicao_seg()<p0+25.0f);
    assert(player_so_barra()); }
  // BAIXO leva o foco a fileira; la esquerda/direita voltam a trocar de botao.
  // E os controles voltam INTEIROS (#128).
  teclaPlayer(SDLK_DOWN);assert(!player_foco_na_barra()&&player_controles_visiveis());
  assert(!player_so_barra());
  teclaPlayer(SDLK_RETURN);assert(player_controles_visiveis());   // OK no Play: alterna
  { float p1=player_posicao_seg();
    paraLegendas();
    assert(!player_foco_na_barra()&&player_posicao_seg()==p1);
    teclaPlayer(SDLK_RETURN);assert(player_pediu_faixas()==2); }   // Legendas
  // Hidden again by DOWN and revealed by DOWN: row, not bar.
  teclaPlayer(SDLK_DOWN);assert(!player_controles_visiveis());
  teclaPlayer(SDLK_DOWN);assert(player_controles_visiveis()&&!player_foco_na_barra());
  assert(!player_so_barra());
  // #128: seek hidden and then OK: the OK confirms the seek and brings everything up.
  teclaPlayer(SDLK_DOWN);assert(!player_controles_visiveis());
  teclaPlayer(SDLK_LEFT);assert(player_so_barra());
  teclaPlayer(SDLK_RETURN);assert(player_controles_visiveis()&&!player_so_barra());
  player_encerrar();
  // FOCUS ON THE BAR (owner's request, 03/10): the row of buttons CLOSES and comes back when the focus goes down; and UP on the bar does NOTHING. It used to open the Audio.
  player_abrir(0,NULL);player_definir_episodio(2,4);comFonte();
  assert(player_controles_visiveis()&&!player_foco_na_barra());
  { Uint32 t0=SDL_GetTicks();int i;
    for(i=0;i<60;i++)player_atualizar(1.f/60,t0);
    assert(player_fileira()>0.95f);
    teclaPlayer(SDLK_UP);assert(player_foco_na_barra());
    for(i=0;i<60;i++)player_atualizar(1.f/60,t0);
    assert(player_fileira()<0.05f);
    teclaPlayer(SDLK_UP);   // #305: UP on the bar hides it, does not open the Audio
    assert(player_pediu_faixas()==0&&!player_controles_visiveis());
    teclaPlayer(SDLK_UP);teclaPlayer(SDLK_UP);
    assert(player_pediu_faixas()==0&&player_foco_na_barra());
    teclaPlayer(SDLK_DOWN);assert(!player_foco_na_barra()&&player_controles_visiveis());
    for(i=0;i<60;i++)player_atualizar(1.f/60,t0);
    assert(player_fileira()>0.95f); }
  player_encerrar();video_simular(NULL);
  strcpy(c.tipo,"movie");cat_definir(&c,1);player_abrir(0,NULL);
  player_definir_episodio(2,4);assert(!player_linha_episodio()[0]);
  for(int i=0;i<10;i++)teclaPlayer(SDLK_RIGHT);
  teclaPlayer(SDLK_RETURN);assert(player_pediu_fontes() && !episodios_aberto());
  player_encerrar();strcpy(c.tipo,"series");

  // --- ISSUE #101: THE EPISODE SOURCE LIST BELONGS TO ONE EPISODE --------------------------
  //
  // The report: finish T2E4, go down the carousel to T2E5, and the player opens the T2E4 source, and the "Fontes" sheet inside the player lists the T2E4 ones. The streams.c list is ONE, global, and until now it was ANONYMOUS: nobody could ask which episode it belonged to, so a path that did not redo the search for the next episode was enough to play the previous episode's source with no error in the log.
  //
  // The three assertions below fail in 1.3.12: the list survived the episode change intact.
  strcpy(c.imdb,"tt0000101");cat_definir(&c,1);cat_definir_episodios(0,eps,40);
  { Stream fs;memset(&fs,0,sizeof fs);
    snprintf(fs.rotulo,sizeof fs.rotulo,"Fonte do T2E4");
    snprintf(fs.url,sizeof fs.url,"https://example.invalid/s02e04.mp4");
    fs.mp4=1;fs.altura=1080;
    player_abrir(0,NULL);player_definir_episodio(2,4);
    stream_definir_alvo("tt0000101:2:4");stream_definir_lista(&fs,1);
    assert(stream_n()==1 && stream_lista_do_alvo("tt0000101:2:4"));
    // LATE RE-CALL with the SAME episode must not discard anything: player_atualizar calls this function per frame while the episode name has not arrived, and discarding there would cost one search per frame.
    player_definir_episodio(2,4);
    assert(stream_n()==1);
    // The person went down to E5: the E4 list no longer serves.
    player_definir_episodio(2,5);
    assert(stream_n()==0 && !stream_lista_do_alvo("tt0000101:2:4"));
    player_encerrar(); }
  c.imdb[0]=0;cat_definir(&c,1);cat_definir_episodios(0,eps,40);

  // --- ISSUE #102: THE SHEET OPENS ON THE CURRENT EPISODE, AND STAYS ON IT ---------------
  //
  // Two halves of the same report. The first: the sheet was born with scroll=0 and the spring carried it to the episode: "press E1 and then it jumps". The second: the republished catalogue (cat_definir_tudo zeroes nEps on purpose) empties the list for a few frames, and the focus clamp put the sheet on the first episode of the season when it came back. That is the "goes back to E1 by itself if the person takes a while": what keeps the person still is the menu on top.
  //
  // T2E12 is the 12th row of season 2 (eps[20..39] = T2E1..T2E20), outside the visible area: scrolling is needed, and that is why the scrolling serves as proof.
  episodios_abrir(0,2,12);episodios_atualizar(.016f);
  assert(episodios_foco_linha()==11);
  { float r=episodios_rolagem();
    assert(r>1200.f);                 // already scrolled on the FIRST frame, with no spring
    episodios_atualizar(.016f);
    assert(episodios_rolagem()==r); } // and still: there is no jump to see
  cat_definir(&c,1);                  // a descoberta republicou o catalogo
  episodios_atualizar(.016f);         // the sheet is left with no list for a few frames
  assert(cat_n_episodios(0)==0);
  cat_definir_episodios(0,eps,40);    // e ela volta
  episodios_atualizar(.016f);
  assert(episodios_foco_linha()==11);
  assert(episodios_rolagem()>1200.f);
  episodios_fechar();

  // --- ISSUE #100: ONE SINGLE THRESHOLD OF "WATCHED" ---------------------------------
  //
  // The app had two numbers for the same event. These cases are the distance between them:
  //
  //   18 min (1080 s), no credits marker. The "next episode" card comes up at 960 s (the 2-minute rule) = 88.9% of the episode. The OLD rule of player_encerrar only rounded up to the end within the last 60 s, and without that rounding trakt.c sends /scrobble/pause, which marks nothing. Accepting the next episode that the app itself offered left the episode unmarked: the #100 report.
  //   2.0.3: without a marker the card comes up 40 s before the end (fixed time), at 1040 s.
  assert(!player_regra_proximo(960,1080,0));
  assert(player_regra_proximo(1040,1080,0));  // o app diz: acabou, toma o proximo
  assert(player_regra_concluiu(1040,1080,0)); // e as duas dizem o mesmo
  //   An accepted credits marker sends it on its own, here as on the card: 50 min with credits at 45 (300 s remain, the window of a 50 min episode).
  assert(player_regra_concluiu(2700,3000,2700));
  assert(!player_regra_concluiu(2600,3000,2700));
  //   And what did NOT finish still does not finish: half the episode marks nothing, with or without a marker.
  assert(!player_regra_concluiu(540,1080,0) && !player_regra_proximo(540,1080,0));
  /* R8: the old 10% window refused credits at 1346s of 1500s (154s left). */
  assert(player_regra_proximo(1346,1500,1346) && !player_regra_proximo(1300,1500,1346));
  assert(!player_regra_proximo(1200,1500,1100));   /* 400s left: still refused */
  assert(!player_regra_concluiu(0,0,0));      // without a duration there is nothing to conclude

  // Rail order: Inicio, Explorar, Guia TV, Busca. One DOWN stops at Explorar, the Guia is two and Buscar is three. The order is the assertion for the new items.
  menu_iniciar();menu_abrir();teclaMenu(SDLK_DOWN);teclaMenu(SDLK_RETURN);
  assert(menu_destino()==MENU_EXPLORAR && menu_mudou_destino() && !menu_mudou_destino());
  menu_abrir();teclaMenu(SDLK_DOWN);teclaMenu(SDLK_RETURN);
  assert(menu_destino()==MENU_GUIA && menu_mudou_destino());
  menu_abrir();teclaMenu(SDLK_DOWN);teclaMenu(SDLK_RETURN);
  assert(menu_destino()==MENU_BUSCAR && menu_mudou_destino());
  menu_abrir();teclaMenu(SDLK_DOWN);teclaMenu(SDLK_ESCAPE);
  assert(!menu_aberto() && menu_destino()==MENU_BUSCAR);
  char pasta[NVT_MAX],arquivo[256]; nvt_set(pasta, sizeof pasta, "/nuvio-progress-test-XXXXXX");assert(mkdtemp(pasta));
  snprintf(arquivo,sizeof arquivo,"%s/catalogo.txt",pasta);
  FILE *fp=fopen(arquivo,"w");assert(fp);fclose(fp);
  cat_carregar(pasta);strcpy(c.imdb,"tt0000001");cat_definir(&c,1);
  c.progresso=95;assert(cat_historico_estado_item(0)<0);
  cat_historico_definir_id("tt0000001","series",1);
  assert(cat_historico_estado_item(0)==1);
  cat_historico_definir_id("tt0000001:2:4","series",0);
  assert(cat_historico_estado_item(0)==0);
  cat_salvar_progresso_ep(0,500,1000,2,4, -1);
  c.temporada=1;c.episodio=1;strcpy(c.nomeEpisodio,"Nome antigo");
  cat_definir(&c,1);
  assert(cat_item(0)->temporada==2 && cat_item(0)->episodio==4 && cat_item(0)->progresso==50);
  assert(!cat_item(0)->nomeEpisodio[0]);
  unlink(arquivo);snprintf(arquivo,sizeof arquivo,"%s/progresso.txt",pasta);unlink(arquivo);rmdir(pasta);

  // LIVE CHANNEL: the LG remote's scancodes (SDL_webOS.h) become requests: CH+/- = zap in guide order, DOWN and BLUE = overlay. On a FILM the same keys cannot trigger any of that.
  { CatItem tv={0};
    snprintf(tv.tipo,sizeof tv.tipo,"channel");
    snprintf(tv.titulo,sizeof tv.titulo,"Canal Teste");
    snprintf(tv.imdb,sizeof tv.imdb,"cs:channel:teste");
    cat_definir(&tv,1);
    player_abrir(0,NULL);
    assert(player_aberto());
    // ZAPPING WITH DEBOUNCE (aovivo.h): the tap does NOT switch straight away. It adds up, and the request goes out 600 ms after the last tap with the total displacement.
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=480; /* CH_UP */
      player_evento(&e);assert(player_pediu_zap()==0);
      player_atualizar(0.016f,SDL_GetTicks()+100);assert(player_pediu_zap()==0);
      player_atualizar(0.016f,SDL_GetTicks()+900);
      assert(player_pediu_zap()==1 && !player_pediu_zap()); }
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=481; /* CH_DOWN */
      player_evento(&e);player_evento(&e);
      player_atualizar(0.016f,SDL_GetTicks()+900);assert(player_pediu_zap()==-2); }
    // CH+ and CH- that cancel each other switch nothing.
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=480;
      player_evento(&e);e.key.keysym.scancode=481;player_evento(&e);
      player_atualizar(0.016f,SDL_GetTicks()+900);assert(player_pediu_zap()==0); }
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_DOWN;
      player_evento(&e);assert(player_pediu_guia()==1 && !player_pediu_guia()); }
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=489; /* BLUE */
      player_evento(&e);assert(player_pediu_guia()==1); }
    // REPUBLICATION MID-SESSION: discovery swaps the item vector per row (cat_definir), and the player's index starts pointing to another title. The channel session MUST NOT die with it: DOWN keeps opening the overlay and player_id_canal returns the frozen id.
    { CatItem filme={0};
      snprintf(filme.tipo,sizeof filme.tipo,"movie");
      snprintf(filme.titulo,sizeof filme.titulo,"Filme Que Entrou No Lugar");
      snprintf(filme.imdb,sizeof filme.imdb,"tt9999999");
      cat_definir(&filme,1); }
    assert(!strcmp(player_id_canal(),"cs:channel:teste"));
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_DOWN;
      player_evento(&e);assert(player_pediu_guia()==1); }
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=480;
      player_evento(&e);player_atualizar(0.016f,SDL_GetTicks()+900);assert(player_pediu_zap()==1); }
    // player_marcar_canal: whoever opened it from the guide marks the session, even if the index has already come wrong from an earlier republication.
    player_encerrar();
    { CatItem filme={0}, marcado={0};
      snprintf(filme.tipo,sizeof filme.tipo,"movie");
      snprintf(filme.imdb,sizeof filme.imdb,"tt8888888");
      cat_definir(&filme,1);
      player_abrir(0,NULL);
      assert(!player_id_canal()[0]);
      snprintf(marcado.imdb,sizeof marcado.imdb,"cs:channel:marcado");
      snprintf(marcado.titulo,sizeof marcado.titulo,"Canal Marcado");
      snprintf(marcado.tipo,sizeof marcado.tipo,"channel");
      player_marcar_canal(&marcado);
      assert(!strcmp(player_id_canal(),"cs:channel:marcado"));
      { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_DOWN;
        player_evento(&e);assert(player_pediu_guia()==1); }
    }
    // And outside a channel, CH+/- is not zap: it follows the normal player path.
    player_encerrar();
    strcpy(tv.tipo,"movie");cat_definir(&tv,1);player_abrir(0,NULL);
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=480;
      player_evento(&e);assert(!player_pediu_zap()); }
    player_encerrar();
    strcpy(tv.tipo,"series");cat_definir(&tv,1);
  }
  puts("PASS: 40 fontes, DV em filename, DVD negativo, sem fontes fictícias, 40 episódios, foco/seleção e título do episódio.");
}

static void captura(const char *nome,SDL_Window *win,int painel) {
  for(int i=0;i<90;i++) {
    SDL_PumpEvents();txt_novo_quadro();tex_novo_quadro();tex_bombear(6);
    player_atualizar(1.f/60,SDL_GetTicks());episodios_atualizar(1.f/60);
    stream_folha_atualizar(1.f/60,SDL_GetTicks());faixas_atualizar(1.f/60,SDL_GetTicks());
    glClearColor(.025,.025,.03,1);glClear(GL_COLOR_BUFFER_BIT);
    if(painel<4) player_desenhar(SDL_GetTicks());
    if(painel==5) {
      perfil_atualizar(1.f/60,SDL_GetTicks());perfil_desenhar(SDL_GetTicks());
    }
    if(painel==4) {
      CatItem c=*cat_item(0);c.temporada=2;c.episodio=4;c.restanteMin=85;c.progresso=34;
      strcpy(c.nomeEpisodio,"The Harmonium");
      for(int k=0;k<3;k++) {
        GfxRect r={180+k*470.f,360,440,248};
        gfx_cor(r,.045f,.18f+.05f*k,.24f,.30f,1);
        continuar_desenhar(&c,r,.045f);
      }
      menu_atualizar(1.f/60,SDL_GetTicks());menu_desenhar(SDL_GetTicks());
    }
    if(painel==1) episodios_desenhar();
    if(painel==2) stream_folha_desenhar(SDL_GetTicks());
    if(painel==3) faixas_desenhar(SDL_GetTicks());
    if(i==89) {
      unsigned char *pix=malloc(1920*1080*4);assert(pix);
      glReadPixels(0,0,1920,1080,GL_RGBA,GL_UNSIGNED_BYTE,pix);
      SDL_Surface *s=SDL_CreateRGBSurfaceWithFormat(0,1920,1080,32,SDL_PIXELFORMAT_RGBA32);assert(s);
      for(int y=0;y<1080;y++)memcpy((char*)s->pixels+y*s->pitch,pix+(1079-y)*1920*4,1920*4);
      assert(SDL_SaveBMP(s,nome)==0);SDL_FreeSurface(s);free(pix);
    }
    SDL_GL_SwapWindow(win);SDL_Delay(8);
  }
}
int main(int argc,char **argv) {
  assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_TIMER)==0);
  testar();
  if(argc<2)return 0;
  if(!strcmp(argv[1],"--social")) {
    rede_preparar();assert(trakt_carregar("deploy/app/art"));
    CatItem *social=calloc(8,sizeof *social);assert(social);
    int n=trakt_social(social,8);assert(n>0);
    for(int i=0;i<n;i++)assert(social[i].imdb[0]&&social[i].pais[0]&&social[i].titulo[0]);
    printf("PASS: %d atividades reais, com autoria e titulo.\n",n);free(social);return 0;
  }
  if(!strcmp(argv[1],"--live")) {
    rede_preparar();
    addons_carregar("deploy/app/art");addons_buscar("tt14688458:2:4","series");
    for(int i=0;i<900 && addons_estado()==ADD_BUSCANDO;i++)SDL_Delay(100);
    assert(addons_estado()!=ADD_BUSCANDO);
    int dv=0,mp4dv=0;
    for(int i=0;i<stream_n();i++) {
      const Stream *s=stream_item(i);dv+=!!s->dolbyVision;
      if(s->mp4 && s->dolbyVision) {mp4dv++;printf("MP4/DV na posição %d de %d\n",i+1,stream_n());}
    }
    printf("LIVE Silo T2E4: %d fontes diretas, %d DV, %d MP4/DV (nenhuma URL exposta).\n",stream_n(),dv,mp4dv);
    addons_buscar_legendas("tt14688458:2:4","series");
    for(int i=0;i<300 && addons_n_legendas()==0;i++)SDL_Delay(100);
    assert(addons_n_legendas()>0);
    for(int i=0;i<addons_n_legendas();i++) {
      const Legenda *l=addons_legenda(i);
      assert(l && strstr(l->rotulo,"T2E4"));
    }
    { const Legenda *l=addons_legenda(0);char *s=l?rede_baixar(l->url,20):NULL;
      LegendaCue *v=NULL;int n=s?legenda_extrair(s,&v):0;
      assert(n>10);free(v);free(s);
      printf("LIVE OpenSubtitles: arquivo baixado e interpretado pelo overlay (%d blocos).\n",n); }
    printf("LIVE OpenSubtitles: %d legendas, todas confirmadas para T2E4 (nenhuma URL exposta).\n",
           addons_n_legendas());
    addons_encerrar();
    if(trakt_carregar("deploy/app/art")) {
      extras_pedir("tt14688458",1,0);
      for(int i=0;i<300 && !extras_progresso_pronto();i++)SDL_Delay(100);
      int t=0,e=0;
      printf("LIVE Trakt: histórico=%s, próximo=%s",extras_progresso_pronto()?"recebido":"indisponível",extras_proximo_episodio(&t,&e)?"sim":"não informado");
      if(t&&e)printf(" T%dE%d",t,e);
      puts(" (consulta somente leitura)");
      if(t&&e) {
        CatItem c={0};strcpy(c.imdb,"tt14688458");strcpy(c.tipo,"series");strcpy(c.titulo,"Silo");
        cat_definir(&c,1);
        HomeItem it={0};it.indice=0;it.rect=(GfxRect){0,0,320,180};it.titulo=c.titulo;
        detail_abrir(&it);int dt=0,de=0;
        assert(detail_ep_foco(&dt,&de) && dt==t && de==e);
        puts("PASS: alvo do botão Reproduzir coincide com o próximo episódio real do Trakt.");
      }
    }
    return 0;
  }
  IMG_Init(IMG_INIT_PNG|IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,1);
  SDL_Window *w=SDL_CreateWindow("Nuvio: revisão do player",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,1920,1080,SDL_WINDOW_OPENGL|SDL_WINDOW_SHOWN);assert(w);
  SDL_GLContext gl=SDL_GL_CreateContext(w);assert(gl);SDL_GL_SetSwapInterval(0);
  glViewport(0,0,1920,1080);gfx_tamanho_alvo(1920,1080);assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app",1));tex_iniciar(64);
  gfx_icones_dir("deploy/app/art");
  if(!strcmp(argv[1],"--profile")) {
    PerfilDados d={0};rede_preparar();
    tex_cache_dir("deploy/app/art/cache");
    assert(trakt_carregar("deploy/app/art"));assert(trakt_perfil(&d));
    perfil_iniciar();perfil_abrir();perfil_definir_dados(&d);
    captura(nvt("/nuvio-profile.bmp"),w,5);
    SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_DOWN;
    perfil_evento(&e);captura(nvt("/nuvio-profile-calendar.bmp"),w,5);
    for(int i=0;i<6;i++)perfil_evento(&e);
    captura(nvt("/nuvio-profile-ranks.bmp"),w,5);
    // The profile side panel no longer exists; the equivalent capture today is the Saved panel's, which occupies the same frame.
    spainel_abrir();spainel_atualizar(1.0f,SDL_GetTicks());
    captura(nvt("/nuvio-salvos-painel.bmp"),w,5);
    return 0;
  }
  cat_carregar("deploy/app/art");
  CatItem c={0};if(cat_n())c=*cat_item(0);
  for(int i=0;i<cat_n();i++) if(!strcmp(cat_item(i)->titulo,"Silo")){c=*cat_item(i);break;}
  /* The package may not contain Silo: do not match another work's logo. */
  if(strcmp(c.titulo,"Silo"))c.logo[0]=c.backdrop[0]=c.poster[0]=0;
  c.imdb[0]=0;snprintf(c.tipo,sizeof c.tipo,"series");snprintf(c.titulo,sizeof c.titulo,"Silo");
  c.nTemporadas=3;c.temporadas[0]=1;c.temporadas[1]=2;c.temporadas[2]=3;cat_definir(&c,1);
  const char *nomes[]={"The Engineer","Order","Solo","The Harmonium","Descent"};
  CatEp ep[5]={0};
  for(int i=0;i<5;i++) {
    ep[i].temporada=2;ep[i].episodio=i+1;snprintf(ep[i].nome,sizeof ep[i].nome,"%s",nomes[i]);
    snprintf(ep[i].data,sizeof ep[i].data,"5 de dezembro de 2024");snprintf(ep[i].duracao,sizeof ep[i].duracao,"53 min");
    snprintf(ep[i].sinopse,sizeof ep[i].sinopse,"Juliette sets out on a dangerous quest to retrieve a suit so she can return home.");
  }
  cat_definir_episodios(0,ep,5);player_abrir(0,NULL);player_definir_episodio(2,4);
  captura(nvt("/nuvio-player-loading.bmp"),w,0);
  // #128: seek started with the controls hidden, only the bar and the time. The pair of captures shows the before (only the bar) and the after of DOWN (everything).
  { SDL_Event e={0};e.type=SDL_KEYDOWN;
    e.key.keysym.sym=SDLK_DOWN;player_evento(&e);captura(nvt("/nuvio-player-escondido.bmp"),w,0);
    e.key.keysym.sym=SDLK_RIGHT;player_evento(&e);assert(player_so_barra());
    captura(nvt("/nuvio-player-busca.bmp"),w,0);
    e.key.keysym.sym=SDLK_DOWN;player_evento(&e);assert(!player_so_barra());
    captura(nvt("/nuvio-player-busca-cheio.bmp"),w,0); }
  episodios_abrir(0,2,4);captura(nvt("/nuvio-player-episodes.bmp"),w,1);episodios_fechar();
  Stream s[5]={0};
  for(int i=0;i<5;i++) {
    snprintf(s[i].rotulo,sizeof s[i].rotulo,"Silo S02 E04");snprintf(s[i].provedor,sizeof s[i].provedor,"Addon de teste");
    snprintf(s[i].descricao,sizeof s[i].descricao,"English | Portuguese\nSilo.S02E04.2160p.WEB.DV.Atmos.mp4");
    s[i].mp4=s[i].dolbyVision=s[i].dolbyAtmos=1;s[i].altura=2160;s[i].tamanhoMB=11264;
  }
  stream_definir_lista(s,5);stream_folha_contexto(player_linha_episodio());stream_folha_abrir();
  captura(nvt("/nuvio-player-sources.bmp"),w,2);
  faixas_abrir_em(1);captura(nvt("/nuvio-player-subtitles.bmp"),w,3);
  menu_iniciar();captura(nvt("/nuvio-player-cards.bmp"),w,4);
  menu_abrir();captura(nvt("/nuvio-player-menu.bmp"),w,4);
  tex_encerrar();txt_encerrar();gfx_encerrar();SDL_GL_DeleteContext(gl);SDL_DestroyWindow(w);SDL_Quit();
  printf("PASS: seis capturas de revisão em %s/nuvio-player-*.bmp (dados de teste, sem reprodução real).\n", nvt_dir());return 0;
}
