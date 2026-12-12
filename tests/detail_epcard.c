// THE MODERN EPISODE CARDS (#205), no window and no network.
//
// Variant C: unchanged 16:9 image, 624 px medium card, title/ratings row,
// metadata row, five synopsis lines, and navigation at all three card sizes.
//
// The size choice is saved the way the owner's is: a real ajustes.txt in a temporary
// folder, read by ajustes_dir, the TV's path.
#include "nvtmp.h"
#include "dados.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/detail.c"

static char dir[NVT_MAX], caminho[700];
static void gravar(const char *txt) {
  FILE *f = fopen(caminho, "w");
  assert(f);
  fputs(txt, f);
  fclose(f);
  ajustes_dir(dir);
}

int main(void) {
  CatItem c;
  CatEp eps[6];
  SDL_Event e = {0};
  float h[3], th[3], w[3], p[3];
  int v, i;

  nvt_set(dir, sizeof dir, "/nuvio-detail-epcard-XXXXXX");
  assert(mkdtemp(dir));
  assert(setenv("NUVIO_DADOS", dir, 1) == 0);
  dados_iniciar(dir);
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);

  // A rehearsal series with 6 episodes in S1: the row really exists.
  memset(&c, 0, sizeof c);
  snprintf(c.tipo, sizeof c.tipo, "series");
  snprintf(c.titulo, sizeof c.titulo, "Série de Ensaio");
  snprintf(c.imdb, sizeof c.imdb, "tt0000205");
  c.temporadas[0] = 1; c.nTemporadas = 1;
  cat_definir_tudo(&c, 1, NULL, 0); idx = 0;
  memset(eps, 0, sizeof eps);
  for (i = 0; i < 6; i++) {
    eps[i].temporada = 1;
    eps[i].episodio = i + 1;
    snprintf(eps[i].nome, sizeof eps[i].nome, "Episódio %d", i + 1);
  }
  cat_definir_episodios(0, eps, 6);

  gravar("");
  assert(ajustes_home_layout() == HOME_LAYOUT_MODERNA && ajustes_ep_tamanho() == 1);

  // 1. EPISODE BASE AT THE SAME HEIGHT AS WATCHED. The Watched badge is fixed
  //    (NV_DETP_EP_VISTO_*); the number's one is what goes down so that the bases fall
  //    together, and not the other way around, which is what the owner asked for.
  assert(NV_DETP_EPM_SELO_Y + NV_DETP_EP_SELO_H ==
         NV_DETP_EP_VISTO_Y + NV_DETP_EP_VISTO_H);

  // All sizes retain their image geometry and reserve the same seven panel rows.
  for (v = 0; v < 3; v++) {
    char linha[48];
    snprintf(linha, sizeof linha, "epTamanhoLocal %d\n", v);
    gravar(linha);
    assert(ajustes_ep_tamanho() == v);
    assert(ajustes_home_layout() == HOME_LAYOUT_MODERNA);
    h[v] = epCardH(); th[v] = epThumbH(); w[v] = epCardW(); p[v] = epCardPasso();
    // The bases keep matching at any size: neither badge scales with the card.
    assert(NV_DETP_EPM_SELO_Y + NV_DETP_EP_SELO_H ==
           NV_DETP_EP_VISTO_Y + NV_DETP_EP_VISTO_H);
    assert(epSinLinhas() == 5);
    assert(w[v] == 640.0f * epEscala() && th[v] == 360.0f * epEscala());
    assert(h[v] - th[v] == 264.0f);
    assert(NV_DETP_EPM_TIT_DY + 36 <= NV_DETP_EPM_META_DY);
    assert(NV_DETP_EPM_META_DY + 28 <= NV_DETP_EPM_SIN_DY);
    assert(h[v] - th[v] >= NV_DETP_EPM_SIN_DY + 5.0f * NV_DETP_EP_LD_SIN);
    assert(epRowY() == ANC(NV_DETP_EP_Y + 24.0f - 40.0f));
    // A secao mede o card que sera desenhado: o empilhamento acompanha.
    assert(alturaSecao(SEC_EPISODIOS) == h[v]);
    // Columns side by side at the right step (card + the #205 margin).
    assert(p[v] > w[v]);
    assert(fabsf(p[v] - w[v] - NV_DETP_EP_GAP * epEscala()) < 0.01f);
    // Medium is the usual card plus the new margin; the steps grow with the size because the
    // margin follows the scale.
    assert(fabsf(xItem(SEC_EPISODIOS, 3) - xItem(SEC_EPISODIOS, 2) - p[v]) < 0.01f);
    // Focus walks the whole row at this size. A handful of update frames first: that is
    // where the page recounts the columns of each row (foco.nColunas), which focus_mover reads.
    aberto = 1; saindo = 0; nivel = 1;
    foco.fileira = SEC_EPISODIOS;
    foco.coluna = 0;
    for (i = 0; i < 30; i++) detail_atualizar(1.0f / 60.0f, 1000 + i * 16);
    assert(secaoN(SEC_EPISODIOS) == 6 && foco.nColunas[SEC_EPISODIOS] == 6);
    e.type = SDL_KEYDOWN;
    for (i = 0; i < 5; i++) {
      e.key.keysym.sym = SDLK_RIGHT;
      detail_evento(&e);
      assert(foco.fileira == SEC_EPISODIOS && foco.coluna == i + 1);
    }
    e.key.keysym.sym = SDLK_RIGHT;   // at the tip: stop
    detail_evento(&e);
    assert(foco.coluna == 5);
    e.key.keysym.sym = SDLK_LEFT;
    detail_evento(&e);
    assert(foco.coluna == 4);
  }
  assert(h[0] < h[1] && h[1] < h[2]);
  assert(th[0] < th[1] && th[1] < th[2]);
  assert(w[0] < w[1] && w[1] < w[2]);
  assert(p[0] < p[1] && p[1] < p[2]);
  assert(w[1] == 640.0f && th[1] == 360.0f && h[1] == 624.0f);
  assert(p[1] == 640.0f + NV_DETP_EP_GAP);

  // 4. THE TITLE ONE STEP LOWER in Modern: TXT_CALLOUT (28), and not the TXT_PLR_CORPO (32) of the Standard.
  assert(epTituloEstilo() == TXT_CALLOUT);

  // Refined shares Modern episode metrics in every card size.
  for (v = 0; v < 3; v++) {
    char settings[80];
    snprintf(settings, sizeof settings, "homeLayoutLocal 2\nepTamanhoLocal %d\n", v);
    gravar(settings);
    assert(epCardW() == w[v] && epCardH() == h[v]);
    assert(epThumbH() == th[v] && epCardPasso() == p[v]);
    assert(epTituloEstilo() == TXT_CALLOUT && epSinLinhas() == 5);
  }

  // Standard restores the old Apple TV metrics regardless of Modern card size.
  for (v = 0; v < 3; v++) {
    char settings[80];
    snprintf(settings, sizeof settings, "homeLayoutLocal 1\nepTamanhoLocal %d\n", v);
    gravar(settings);
    assert(ajustes_home_layout() == HOME_LAYOUT_PADRAO);
    assert(epCardW() == 420 && epThumbH() == 236 && epCardH() == 464);
    assert(epCardPasso() == 420 + NV_DETP_EP_GAP);
    assert(epRowY() == ANC(NV_DETP_EP_Y + 24.0f));
    assert(epSinLinhas() == 4 && epTituloEstilo() == TXT_DET_META2);
    assert(alturaSecao(SEC_EPISODIOS) == epCardH());
    assert(epCardH() - epThumbH() == 228);
    aberto = 1; saindo = 0; nivel = 1;
    foco.fileira = SEC_EPISODIOS; foco.coluna = 0;
    for (i = 0; i < 30; i++) detail_atualizar(1.0f / 60.0f, 2000 + i * 16);
    for (i = 1; i < 6; i++) {
      e.key.keysym.sym = SDLK_RIGHT; detail_evento(&e);
      assert(foco.fileira == SEC_EPISODIOS && foco.coluna == i);
      assert(fabsf(xItem(SEC_EPISODIOS, i) - xItem(SEC_EPISODIOS, i - 1)
                   - epCardPasso()) < .01f);
    }
    e.key.keysym.sym = SDLK_DOWN; detail_evento(&e);
    assert(foco.fileira != SEC_EPISODIOS);
    e.key.keysym.sym = SDLK_UP; detail_evento(&e);
    assert(foco.fileira == SEC_EPISODIOS);
  }
  puts("detail_epcard: Modern/Refined metrics and navigation preserved; Standard Apple TV cards restored");
  return 0;
}
