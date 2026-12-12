// #383 (Samsung S95C, .tpk 2.0.4): "remember the subtitle track I picked so it
// picks the same for next episode". The memory has existed since 2.0.3
// (legmemoria.c) and still the next episode opened WITHOUT subtitles.
//
// THE CAUSE: the exact track only comes back when the next episode has the same track
// (embedded: same number; add-on: same id = provider + URL, and the URL belongs to ONE
// episode, so it never matches the next one). Without the exact one, the LANGUAGE of
// the choice remains, and then the #287 rule (audio already in the subtitle's language
// = only the forced one) erased the choice made by hand: series in English, subtitle
// in English, next episode -> "audio in 'en' = subtitle 'en', no forced: none".
// On the .tpk this is the common case: the Samsung player does not list image
// subtitles (PGS), so whoever watches a remux chooses the subtitle from the add-on.
//
// It runs the REAL decision of faixas.c with the fake world of tests/legmemoria.c.
#define main legmemoria_roteiro
#include "legmemoria.c"
int xtream_url_limitada(const char *url) { (void)url; return 0; }
#undef main

static void addonsDoEpisodio(const char *ep) {
  int i;
  nAdds = 2;
  for (i = 0; i < 2; i++) {
    memset(&adds[i], 0, sizeof adds[i]);
    snprintf(adds[i].idioma, sizeof adds[i].idioma, "en");
    snprintf(adds[i].provedor, sizeof adds[i].provedor, i ? "Subdl" : "OpenSubtitles");
    snprintf(adds[i].url, sizeof adds[i].url, "http://s/%s-%d.srt", ep, i);
  }
}

int main(void) {
  int r;
  forcadaAuto = 1;   // #287, o padrao de Ajustes
  snprintf(aud[0].idioma, sizeof aud[0].idioma, "en");

  // Record from old builds: forced/signs also had an empty id.
  // Track 2 of the previous episode disappeared; #287 must choose forced 8.
  dados_gravar("legmemoria-p3.txt",
               "# nuvio legendas v1\n*\ten\n"
               "tt2861424\t1\ten\te\t2\t\tEnglish forced\n");
  legmem_definir_perfil(3);
  titulo("tt2861424:1:2");
  nAdds = 0; nLeg = 2;
  faixa(0, "en", 7, LING_LEG_COMUM); faixa(1, "en", 8, LING_LEG_FORCADA);
  r = abrir(-1);
  printf("registro antigo com id vazio, episodio seguinte: %d\n", r);
  assert(r == 1);
  faixa(1, "en", 8, LING_LEG_LETREIROS);
  assert(abrir(-1) == 1);
  nLeg = 1;
  assert(abrir(-1) == -1);

  legmem_definir_perfil(1);

  // .tpk before the probe: the chosen forced track still has its type/label zeroed.
  titulo("tt0386676:1:1");
  nAdds = 0; nLeg = 2;
  faixa(0, "en", 1, LING_LEG_COMUM); faixa(1, "en", 2, LING_LEG_COMUM);
  aberta = 1; faixas_escolher_embutida(1); aberta = 0;
  // The classification arrives after the choice, with no new manual choice.
  leg[1].tipoLeg = LING_LEG_FORCADA; leg[1].letreiro = 1;
  legmem_definir_perfil(2);
  legmem_definir_perfil(1);
  titulo("tt0386676:1:2");
  faixa(0, "en", 7, LING_LEG_COMPLETA); faixa(1, "en", 8, LING_LEG_FORCADA);
  r = abrir(-1);
  printf("forcada escolhida antes da sonda, episodio seguinte: %d\n", r);
  assert(r == 1);
  assert(!legmem_do_titulo("tt0386676")->id[0]);

  // 1. ADD-ON. Remux with PGS only: the player lists no embedded track at all.
  titulo("tt0903747:1:1");
  nLeg = 0; addonsDoEpisodio("s01e01");
  assert(abrir(-1) == -1);                 // nunca escolheu: nenhuma (#287)
  aberta = 1; faixas_escolher_externa(&adds[1]); aberta = 0;
  titulo("tt0903747:1:2");
  addonsDoEpisodio("s01e02");              // outras URLs: a exata nao existe
  r = abrir(-1);
  printf("episodio seguinte, legenda de addon em ingles com audio em ingles: %d (%s)\n", r, urlExterna);
  assert(r >= 0 && !strncmp(urlExterna, "http://s/s01e02-", 16));

  // 2. EMBUTIDA em outro numero no episodio seguinte (outra fonte/release).
  titulo("tt0944947:1:1");
  nAdds = 0; nLeg = 2;
  faixa(0, "es", 1, LING_LEG_COMUM); faixa(1, "en", 2, LING_LEG_COMPLETA);
  aberta = 1; faixas_escolher_embutida(1); aberta = 0;
  legmem_definir_perfil(2);
  legmem_definir_perfil(1);               // the whole-track marker survives on disk
  titulo("tt0944947:1:2");
  faixa(0, "en", 5, LING_LEG_COMUM); faixa(1, "es", 6, LING_LEG_COMUM);
  r = abrir(-1);
  printf("episodio seguinte, embutida em ingles noutro numero: %d\n", r);
  assert(r == 0);

  // 3. CONTROLE: a FORCADA escolhida a mao continua forcada (nunca a inteira).
  titulo("tt2861424:1:1");
  nLeg = 2;
  faixa(0, "en", 1, LING_LEG_COMUM); faixa(1, "en", 2, LING_LEG_FORCADA);
  aberta = 1; faixas_escolher_embutida(1); aberta = 0;
  titulo("tt2861424:1:2");
  faixa(0, "en", 7, LING_LEG_COMUM); faixa(1, "en", 8, LING_LEG_FORCADA);
  assert(abrir(-1) == 1);
  nLeg = 1;                                // no forced: none, as before
  assert(abrir(-1) == -1);

  // 4. CONTROL: ANOTHER title follows #287 (only the last choice, not this one's).
  titulo("tt0068646");
  nLeg = 1; faixa(0, "en", 1, LING_LEG_COMUM);
  assert(abrir(-1) == -1);

  puts("#383: a escolha a mao deste titulo vence o #287 no episodio seguinte ok");
  return 0;
}
