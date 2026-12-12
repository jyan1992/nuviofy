// The "next episode" rules are pure logic: they touch no network, catalogue
// or screen. So they run here against hand-built vectors, without SDL.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/proximo.c"

#define AGORA 1770000000000LL   // 2026-02-02, aproximadamente

static CatEp ep(int t, int e, const char *nome, const char *data) {
  CatEp x;
  memset(&x, 0, sizeof x);
  x.temporada = t; x.episodio = e;
  snprintf(x.nome, sizeof x.nome, "%s", nome);
  snprintf(x.data, sizeof x.data, "%s", data);
  return x;
}

static CatItem serie(int t, int e, int progresso) {
  CatItem c;
  memset(&c, 0, sizeof c);
  snprintf(c.tipo, sizeof c.tipo, "series");
  snprintf(c.titulo, sizeof c.titulo, "Serie");
  c.temporada = t; c.episodio = e; c.progresso = progresso;
  return c;
}

int main(void) {
  ProxSugestao s;

  // --- data ------------------------------------------------------------
  assert(prox_data_ms("27 de janeiro de 2023") == prox_data_ms("2023-01-27"));
  assert(prox_data_ms("2026") == PROX_SEM_DATA);   // only the year is not a date
  assert(prox_data_ms("") == PROX_SEM_DATA);
  assert(prox_data_ms(NULL) == PROX_SEM_DATA);
  // A date before the epoch is a legitimate negative, not an absence of a date.
  assert(prox_data_ms("31 de dezembro de 1969") == -86400000LL);

  // --- policy for a series not being followed (nextUpWatchingPolicy.js) ------
  assert(!prox_mostrar_nao_acompanhada(0, PROX_SEM_DATA, AGORA));      // sem data
  assert(prox_mostrar_nao_acompanhada(0, AGORA, AGORA));                // hoje
  assert(prox_mostrar_nao_acompanhada(0, AGORA + PROX_JANELA_NOVIDADE_MS, AGORA));
  assert(!prox_mostrar_nao_acompanhada(0, AGORA + PROX_JANELA_NOVIDADE_MS + 1, AGORA));
  assert(!prox_mostrar_nao_acompanhada(0, AGORA - PROX_JANELA_NOVIDADE_MS - 1, AGORA));
  // Released BEFORE the person stopped: it is not news, it is back catalogue.
  assert(!prox_mostrar_nao_acompanhada(AGORA, AGORA - 1000, AGORA));

  // --- ancora absoluta (nextUpEpisodeAnchor.js) -------------------------
  {
    CatEp v[4] = { ep(1,1,"a","1 de janeiro de 2026"), ep(1,2,"b",""),
                   ep(2,1,"c",""), ep(2,2,"d","") };
    assert(prox_ancora_absoluta(v, 4, 1, 3) == 2);   // o 3o da lista inteira
    assert(prox_ancora_absoluta(v, 4, 1, 5) == -1);  // passou do fim
    assert(prox_ancora_absoluta(v, 4, 1, 0) == -1);
    assert(prox_ancora_absoluta(v, 4, 2, 1) == -1);  // absoluta e sempre T1
    // Without the explicit marker, S1E3 is S1E3 and does not exist.
    assert(prox_ancora(v, 4, 1, 3, 0) == -1);
    assert(prox_ancora(v, 4, 1, 3, 1) == 2);
    assert(prox_ancora(v, 4, 2, 2, 0) == 3);
  }

  // --- list with specials: T0 never counts and is never offered --------------
  {
    CatEp v[4] = { ep(0,1,"especial",""), ep(1,1,"a",""),
                   ep(1,2,"b","1 de fevereiro de 2026"), ep(0,2,"outro","") };
    CatItem c = serie(1, 1, 100);
    assert(prox_ancora_absoluta(v, 4, 1, 1) == 1);
    assert(prox_para_item(&c, v, 4, AGORA, &s));
    assert(s.temporada == 1 && s.episodio == 2);
  }

  // #556: an explicit choice of a special stays in season 0.
  {
    CatEp v[4] = { ep(0,1,"especial 1",""), ep(0,2,"especial 2",""),
                   ep(1,1,"normal",""), ep(5,1,"outra temporada","") };
    CatItem c = serie(0, 1, 100);
    assert(prox_ancora(v, 4, 0, 1, 0) == 0);
    assert(prox_indice_seguinte(v, 4, 0, 1) == 1);
    assert(prox_indice_anterior(v, 4, 0, 2) == 0);
    assert(prox_seguinte(&c, v, 4, 90, AGORA, &s));
    assert(s.temporada == 0 && s.episodio == 2);
    assert(prox_ancora_absoluta(v, 4, 1, 1) == 2);
    assert(prox_indice_anterior(v, 4, 1, 1) == -1);
  }

  // --- meio de uma temporada -------------------------------------------
  {
    CatEp v[3] = { ep(1,1,"a",""), ep(1,2,"b","5 de fevereiro de 2026"),
                   ep(1,3,"c","") };
    CatItem c = serie(1, 1, 100);
    assert(prox_para_item(&c, v, 3, AGORA, &s));
    assert(s.temporada == 1 && s.episodio == 2 && !strcmp(s.nome, "b"));
  }

  // --- last episode of a season goes to the next one ---------------------------
  {
    CatEp v[3] = { ep(1,1,"a",""), ep(1,2,"fim da T1",""),
                   ep(2,1,"estreia da T2","20 de janeiro de 2026") };
    CatItem c = serie(1, 2, 100);
    assert(prox_para_item(&c, v, 3, AGORA, &s));
    assert(s.temporada == 2 && s.episodio == 1);
  }

  // --- ultima temporada terminada: nada -------------------------------
  {
    CatEp v[2] = { ep(2,1,"a",""), ep(2,2,"ultimo","1 de janeiro de 2020") };
    CatItem c = serie(2, 2, 100);
    memset(&s, 0, sizeof s);
    assert(!prox_para_item(&c, v, 2, AGORA, &s));
    assert(s.episodio == 0);
  }

  // --- series with no progress at all: the card stays as it is ---------------
  {
    CatEp v[2] = { ep(1,1,"a",""), ep(1,2,"b","1 de fevereiro de 2026") };
    CatItem c = serie(1, 1, 0);
    assert(!prox_para_item(&c, v, 2, AGORA, &s));
    c.progresso = PROX_CONCLUIDO - 1;             // ainda em andamento
    assert(!prox_para_item(&c, v, 2, AGORA, &s));
    c.progresso = PROX_CONCLUIDO;                 // agora sim
    assert(prox_para_item(&c, v, 2, AGORA, &s));
  }

  // --- acervo: proximo existe, mas estreou ha anos ---------------------
  {
    CatEp v[2] = { ep(1,1,"a",""), ep(1,2,"b","1 de janeiro de 2015") };
    CatItem c = serie(1, 1, 100);
    assert(!prox_para_item(&c, v, 2, AGORA, &s));
  }

  // --- sem data legivel: caminho conservador ---------------------------
  {
    CatEp v[2] = { ep(1,1,"a",""), ep(1,2,"b","") };
    CatItem c = serie(1, 1, 100);
    assert(!prox_para_item(&c, v, 2, AGORA, &s));
  }

  // --- film and empty list never enter the rule -----------------------------
  {
    CatEp v[2] = { ep(1,1,"a",""), ep(1,2,"b","1 de fevereiro de 2026") };
    CatItem c = serie(1, 1, 100);
    snprintf(c.tipo, sizeof c.tipo, "movie");
    assert(!prox_para_item(&c, v, 2, AGORA, &s));
    snprintf(c.tipo, sizeof c.tipo, "series");
    assert(!prox_para_item(&c, NULL, 0, AGORA, &s));
  }

  // --- prox_seguinte: o card do Continuar cujo episodio TERMINOU ----------
  {
    CatEp v[3] = { ep(1,1,"a","1 de janeiro de 2010"), ep(1,2,"b","8 de janeiro de 2010"),
                   ep(1,3,"c","2099-01-01") };
    CatEp w[2] = { ep(1,1,"a",""), ep(1,2,"b","") };
    CatItem c = serie(1, 1, 92);
    memset(&s, 0, sizeof s);
    // Acervo (lancado ha anos): prox_para_item nao passa, prox_seguinte passa.
    assert(!prox_para_item(&c, v, 3, AGORA, &s));
    assert(prox_seguinte(&c, v, 3, 90, AGORA, &s));
    assert(s.temporada == 1 && s.episodio == 2 && !strcmp(s.nome, "b"));
    // The threshold is the setting's: 92% is not finished yet with 95.
    assert(!prox_seguinte(&c, v, 3, 95, AGORA, &s));
    // The following one has not aired yet: nothing changes.
    c = serie(1, 2, 100);
    assert(!prox_seguinte(&c, v, 3, 90, AGORA, &s));
    // No readable date: the addon list says it exists, so it is offered.
    c = serie(1, 1, 100);
    assert(prox_seguinte(&c, w, 2, 90, AGORA, &s) && s.episodio == 2);
    // Fim da serie e lista vazia.
    c = serie(1, 2, 100);
    assert(!prox_seguinte(&c, w, 2, 90, AGORA, &s));
    assert(!prox_seguinte(&c, NULL, 0, 90, AGORA, &s));
  }


  // 2.0.3: THE NEXT EPISODE, the single rule for the card and the window.
  { CatEp l[8];
    l[0] = ep(1, 1, "a", ""); l[1] = ep(1, 2, "b", ""); l[2] = ep(1, 2, "b2", "");   // repetido
    l[3] = ep(1, 4, "d", "");                                                    // E3 falta
    l[4] = ep(2, 1, "e", ""); l[5] = ep(0, 1, "especial", ""); l[6] = ep(2, 2, "f", "");
    assert(prox_indice_seguinte(l, 7, 1, 1) == 1);           // E1 -> E2
    assert(prox_indice_seguinte(l, 7, 1, 2) == 3);           // E2 repetido nao e o proximo; E3 falta -> E4
    assert(prox_indice_seguinte(l, 7, 1, 4) == 4);           // fim da temporada -> T2E1
    assert(prox_indice_seguinte(l, 7, 2, 1) == 6);           // especial (T0) nunca e o proximo
    assert(prox_indice_seguinte(l, 7, 2, 2) == -1);          // fim da serie
    assert(prox_indice_seguinte(l, 7, 1, 3) == 3);           // playing one that the list does not have
    assert(prox_indice_seguinte(l, 7, 0, 1) == 0);           // tocando especial: segue a T1
    assert(prox_indice_seguinte(NULL, 0, 1, 1) == -1);
    puts("ok  proximo episodio: repetido, faltando, virada, especial, fim");
  }
  puts("proximo: PASS (ancora absoluta, janela de novidade, virada de temporada,"
       " fim da serie, sem progresso)");
  return 0;
}
