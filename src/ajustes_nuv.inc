// Casa (07/12/2026): Nuviofy settings screen, as in the approved preview
// (docs/anteprime/impostazioni.jpg, owner 06/12).
//
// Three columns on the same data and state as the v2 screen (TELA, secAtual,
// focoItem, focoIndice, maisAberto): the five groups on the left, the rows of the
// group in the middle (white pill on the focus, red switches, values with a
// chevron, greyed rows with the reason, "Per esperti" closed at the end) and the
// preview on the right. Only the drawing and the moves inside the group column
// are new: OK, the editors, the modals and the list moves are the v2 code.
// Included by ajustes_ux_ilha.inc, before ajDesenharTela.

// Casa (2026-12-18): Liquid Glass layout approved on 18/12 (owner: "guarda che brutte che sono le proporzioni
// delle Impostazioni"). Three glass panels from y 150 to 70 px above the bottom, 40 px apart, 80 px margins:
// groups 80..480, list 520..1200, preview 1240..1840. The X/W below are the INSIDE of each panel (24 px of
// padding, 32 on the preview), so the rows keep their old arithmetic.
#define NUV_PAN_Y     150.0f
#define NUV_PAN_B     (NV_VTELA_H - 70.0f)
#define NUV_PAD       24.0f
#define NUV_X0        (80.0f + NUV_PAD)
#define NUV_IDX_W     (400.0f - 2.0f * NUV_PAD)   // Casa (2026-12-18): 400, so German group names still fit
#define NUV_LST_X     (520.0f + NUV_PAD)
#define NUV_LST_W     (680.0f - 2.0f * NUV_PAD)
#define NUV_PRV_X     (1240.0f + 32.0f)
#define NUV_PRV_W     (600.0f - 64.0f)
#define NUV_CAB_Y     (NUV_PAN_Y + NUV_PAD)          // the list header: group title and the reset pill
#define NUV_CAB_ALT   64.0f
#define NUV_TOPO      (NUV_CAB_Y + NUV_CAB_ALT + 32.0f)   // first row is at NUV_TOPO - 10
#define NUV_IDX_LN    84.0f   // group row and its step
#define NUV_IDX_PASSO 94.0f
#define NUV_LN_H      80.0f   // row 76 tall + 4 of gap
#define NUV_LN_SUB_H  100.0f
#define NUV_TM_H      80.0f   // topic row: nine of them fit without scrolling
#define NUV_CAB_H     74.0f

static float nuvRolar, nuvRolarAlvo;

// Casa (07/12/2026): "Ripristina questo gruppo" (preview approved 06/12, as in
// notflix): one more row after the last row of the group, drawn and driven only
// here, so TELA and the v2 screen do not change. The first OK arms it, the second
// puts back the default of every option of the group, the expert ones too. "Tu"
// holds accounts and profiles and gets no such row; the Home layout and the
// settings layout are skipped, or the reset would leave this very screen.
static int nuvRepor, nuvReporArmado;
// Casa (07/12/2026): "Cerca" on top of the group column; OK opens the same
// settings search as the v2 chip (uxPediuBusca, app.c spot_abrir_ajustes).
static int nuvBusca;

static int nuvReporTem(int s) { return secCat(s) != AJS_CONTAS; }
static int nuvReporPula(int op) { return op == AJ_HOME_LAYOUT || op == AJ_LAYOUT_AJUSTES; }

static int nuvReporContar(int s, int aplicar) {
  int n = 0;
  for (int i = secIni[s] + 1; i < secFim(s); i++) {
    int op = TELA[i].op;
    if (TELA[i].tipo != IT_OPC || nuvReporPula(op) || !ajOpcaoDisponivel(op) || !uxDiferente(op)) continue;
    if (!aplicar) { n++; continue; }
    int antes = uxValorAtual(op);
    if (definirValorDireto(op, uxValorPadrao(op))) { riscoNotar(op, antes); n++; }
  }
  return n;
}

// --- TOPICS -----------------------------------------------------------------------
// Casa (2026-12-13): the owner found "far too many rows at once" (Home alone had sixty). The middle
// column now shows the TOPICS of the group, at most nine, each with one line that says what is
// inside; OK opens one and only its rows are on screen, with its own "Avançadas" at the end, and
// Back returns to the topic. TELA[] does not change: a topic is a list of its ROT blocks, so the
// v2 screen, the search and the saved files are untouched. A block missing from this table would
// vanish from the screen: tests/ajustes_secoes.py checks every one.
typedef struct { signed char sec; const char *icone, *titulo, *sub, *blocos; } NuvTema;
static const NuvTema TEMAS[] = {
  { 0, "aj_user-round",      "Perfil",                 "Quem está assistindo e sincronização", "|Perfil|" },
  { 0, "aj_circle-check",    "Trakt, Simkl e listas",  "Onde fica registrado o que você viu", "|Trakt e Simkl|" },
  { 0, "aj_bell",            "Notificações",           "Avisos dentro do app", "|Notificações|" },
  { 1, "aj_layout-dashboard","Estilo da tela inicial", "Layout, destaque no topo e tamanhos", "|Estilo|Tamanhos|" },
  { 1, "aj_rows-3",          "Fileiras e coleções",    "Quais fileiras aparecem e em que ordem", "|Fileiras|Coleções|" },
  { 1, "aj_images",          "Cartazes das fileiras",  "Forma, borda e foco", "|Cartaz em foco|Forma dos cartazes|" },
  { 1, "aj_circle-play",     "Continuar assistindo",   "A fileira para retomar de onde parou", "|Continuar assistindo|" },
  { 1, "aj_panel-left",      "Barra lateral",          "Onde fica o menu e o que ele mostra", "|Barra lateral|" },
  { 1, "aj_palette",         "Cores e texto",          "Cor de destaque, fundo, vidro e fonte", "|Cores e vidro|Texto e tamanho|Teclado e controle|" },
  { 1, "aj_sparkles",        "Movimento e descanso",   "Animações, relógio e protetor de tela", "|Movimento e relógio|Tela de descanso|" },
  { 1, "aj_clapperboard",    "Página do título",       "Episódios, notas e dados do título", "|Página do título|Notas|Dados do título|" },
  { 1, "aj_play",            "Abertura do app",        "Logo, animação e escolha de perfil", "|Logo e abertura|Escolha de perfil|" },
  { 2, "aj_audio-lines",     "Imagem e som",           "Qualidade, Dolby, atraso do áudio", "|Imagem e som|Som e vídeo desta TV|" },
  { 2, "aj_languages",       "Idiomas",                "Do app, do áudio e das legendas", "|Idiomas|" },
  { 2, "aj_captions",        "Aparência das legendas", "Tamanho, cores e segunda legenda", "|Legenda principal|Segunda legenda|" },
  { 2, "aj_loader",          "Abertura do vídeo",      "O que se vê enquanto o vídeo carrega", "|Abertura do vídeo|" },
  { 2, "aj_pause",           "Durante o vídeo",        "Comandos, pausa e miniaturas", "|Comandos do player|Tela de pausa|Miniatura ao avançar|Estatísticas|" },
  { 2, "aj_list-video",      "Pular e próximo episódio", "Aberturas, resumos, créditos e contagem", "|Pular e próximo episódio|" },
  { 2, "aj_film",            "Trailers",               "Onde tocam sozinhos e com qual som", "|Trailers|" },
  { 3, "aj_puzzle",          "Addons e plugins",       "Instalar, ordenar e desligar", "|Addons|" },
  { 3, "aj_funnel",          "Escolha da fonte",       "Automática ou manual, e o que preferir", "|Escolha da fonte|Falha na reprodução|" },
  { 3, "aj_cloud",           "Debrid",                 "Real-Debrid, TorBox e outros", "|Debrid|" },
  { 3, "aj_server",          "Servidores pessoais",    "Jellyfin, Emby e Plex", "|Servidores pessoais|" },
  { 3, "aj_tv-minimal-play", "TV ao vivo",             "Contas e canais que não abrem", "|Contas de TV ao vivo|Se o canal não abre|TV ao vivo|" },
  { 3, "aj_calendar",        "Guia de TV",             "Programação, categorias e ordem", "|Guia de TV|" },
  { 3, "aj_image",           "De onde vem a arte",     "Cartazes, fundos e logos", "|De onde vem a arte|" },
  { 4, "aj_life-buoy",       "Algum problema?",        "Escolha o que está acontecendo", "|Algum problema?|" },
  { 4, "aj_monitor-cog",     "Esta TV",                "Resolução, desempenho e espaço", "|Esta TV|Memória|" },
  { 4, "aj_link",            "P2P",                    "Vídeos de torrent direto nesta TV", "|P2P|" },
  { 4, "aj_file-text",       "Registro",               "Para quem ajuda a corrigir o app", "|Registro|" },
  { 4, "aj_info",            "Sobre e ajuda",          "Guia, novidades e versão", "|Sobre e ajuda|App|" },
};
#define NUV_NTEMAS ((int)(sizeof TEMAS / sizeof *TEMAS))
// nuvTema (ajustes.c): the open topic, -1 = the topic list. nuvTemaFoco: the row of that list.
static int nuvTemaFoco[AJ_MAX_SECOES];
static signed char nuvTemaItem[AJ_N_TELA];
static int nuvTemaPronto;
static float nuvDt;   // seconds since the previous frame: 24, 50 or 60 Hz move at the same speed
static float nuvPasso(float taxa) { return ajustes_animacoes_reduzidas() ? 1.0f : 1.0f - expf(-taxa * nuvDt); }
static float nuvEntra = 1.0f, nuvEntraDe;   // page change: a short slide, 0 to 1

static void nuvTemaMontar(void) {
  int t, i, atual = -1;
  if (nuvTemaPronto) return;
  montarTela();
  for (i = 0; i < AJ_N_TELA; i++) {
    const Item *it = &TELA[i];
    if (it->tipo == IT_SEC) atual = -1;
    else if (it->tipo == IT_ROT) {
      char k[120];
      snprintf(k, sizeof k, "|%s|", it->titulo);
      for (atual = -1, t = 0; t < NUV_NTEMAS; t++) {
        if (TEMAS[t].sec != secDoItem[i]) continue;
        if (strstr(TEMAS[t].blocos, k)) { atual = t; break; }
      }
      if (atual < 0) printf("ajustes: bloco sem tema: %s\n", it->titulo);
    }
    nuvTemaItem[i] = (signed char)(it->tipo == IT_MAIS ? -1 : atual);
  }
  nuvTemaPronto = 1;
}
// Is the item outside the open topic? Asked by visivel() and maisContar() (ajustes.c).
static int ajNuvAtivo(void);
static int nuvFora(int i) {
  // Another Home layout picked from inside a topic: the usual screen has no topics to filter by.
  if (nuvTema < 0 || !ajNuvAtivo()) return 0;
  nuvTemaMontar();
  return TELA[i].tipo != IT_MAIS && nuvTemaItem[i] != nuvTema;
}
static int nuvOpcaoVale(int i) {
  int op = TELA[i].op;
  return TELA[i].tipo == IT_OPC && ajOpcaoDisponivel(op) && ajIptvLinhaVisivel(op);
}
// First option of the topic, an everyday one if it has any. *avancada: the topic is only technical.
static int nuvTemaPrimeira(int t, int *avancada) {
  int i, adv = -1;
  nuvTemaMontar();
  for (i = 0; i < AJ_N_TELA; i++) {
    if (nuvTemaItem[i] != t || !nuvOpcaoVale(i)) continue;
    if (!uxAvancada(TELA[i].op)) { if (avancada) *avancada = 0; return i; }
    if (adv < 0) adv = i;
  }
  if (avancada) *avancada = 1;
  return adv;
}
static int nuvTemaSoAvancado(void) { int so; if (!ajNuvAtivo()) return 0; nuvTemaPrimeira(nuvTema, &so); return so; }
// The n-th topic of the section with something inside, -1 past the end.
static int nuvTemaN(int s, int n) {
  for (int t = 0; t < NUV_NTEMAS; t++)
    if (TEMAS[t].sec == s && nuvTemaPrimeira(t, NULL) >= 0 && n-- == 0) return t;
  return -1;
}
static int nuvTemasQuantos(int s) { int n = 0; while (nuvTemaN(s, n) >= 0) n++; return n; }
static void nuvDeslizar(float de) { nuvEntra = 0.0f; nuvEntraDe = de; }
static void nuvPorTema(int t) {
  int s = TEMAS[t].sec, so;
  nuvTemaPrimeira(t, &so);
  nuvTema = t; maisAberto[s] = so;
  for (int n = 0; nuvTemaN(s, n) >= 0; n++) if (nuvTemaN(s, n) == t) nuvTemaFoco[s] = n;
  nuvRolar = nuvRolarAlvo = 0.0f;
  nuvRepor = nuvReporArmado = nuvBusca = 0;
}
// The focus moved to `i` from outside (search, shortcuts, a requirement): open its topic.
static void nuvSeguir(int i) {
  if (!ajNuvAtivo()) return;
  nuvTemaMontar();
  if (nuvTemaItem[i] >= 0 && nuvTemaItem[i] != nuvTema) nuvPorTema(nuvTemaItem[i]);
}
static void nuvAbrirTema(int t) {
  int i = t < 0 ? -1 : nuvTemaPrimeira(t, NULL);
  if (i < 0) return;
  nuvPorTema(t);
  if (!focavel(i)) for (i = secIni[TEMAS[t].sec] + 1; i < secFim(TEMAS[t].sec) && !focavel(i); ) i++;
  focar(i); focoIndice = 0;
  nuvDeslizar(36.0f);
}
static void nuvFecharTema(void) {
  if (nuvTema < 0) return;
  nuvTema = -1; nuvRolar = nuvRolarAlvo = 0.0f;
  nuvRepor = nuvReporArmado = 0;
  nuvDeslizar(-36.0f);
}

static int ajNuvAtivo(void) {
  return ajustes_home_nuviofy() && !ajRetrato() && !layout_modo_mobile() && !guiaAberto;
}

// Section of the left column for uxIndice (0 and 1 are the v2 search and
// "different from default" pages, not shown here).
static int nuvSecao(void) {
  int s = uxIndice - 2;
  return s < 0 ? (secAtual >= 0 ? secAtual : 0) : s >= nSecoes ? nSecoes - 1 : s;
}

// Has the header at `i` any visible row before the next header/section?
static int nuvCabTemLinhas(int i) {
  int s = secDoItem[i];
  for (int k = i + 1; k < secFim(s); k++) {
    if (TELA[k].tipo == IT_ROT || TELA[k].tipo == IT_MAIS) return 0;
    if (focavel(k)) return 1;
  }
  return 0;
}

// Casa (2026-12-12): a row has ONE height, focused, being edited or switched off. It used to grow
// while a value was picked, pushing everything below it (the owner does not want sizes that change).
static float nuvAltura(int i) {
  const Item *it = &TELA[i];
  // A topic made of one block already has its name on top.
  if (it->tipo == IT_ROT && nuvTema >= 0 && !strchr(strchr(TEMAS[nuvTema].blocos + 1, '|') + 1, '|')) return 0.0f;
  // Nor does a first block that only repeats the topic name ("Immagine e suono" twice in a row).
  if (it->tipo == IT_ROT && nuvTema >= 0 && it->titulo && !strcmp(it->titulo, TEMAS[nuvTema].titulo)) return 0.0f;
  if (it->tipo == IT_ROT) return nuvCabTemLinhas(i) && it->titulo && it->titulo[0] ? NUV_CAB_H : 0.0f;
  if (!focavel(i)) return 0.0f;
  if (it->tipo == IT_MAIS) return NUV_LN_H + 12.0f;
  return NUV_LN_H;
}

static void nuvInterruptor(float xDir, float yc, int ligado, float a) {
  GfxRect t = { xDir - 64.0f, yc - 18.0f, 64.0f, 36.0f };
  if (ligado) gfx_cor(t, 0.5f, 0.898f, 0.035f, 0.078f, a);      // Netflix red #E50914
  else gfx_cor(t, 0.5f, 0.30f, 0.31f, 0.33f, a);
  gfx_cor((GfxRect){ ligado ? t.x + 31.0f : t.x + 3.0f, yc - 15.0f, 30.0f, 30.0f }, 0.5f,
          ligado ? 1.0f : 0.62f, ligado ? 1.0f : 0.62f, ligado ? 1.0f : 0.64f, a);
}

static void nuvIcone(const char *nome, float x, float y, float lado, int escuro, float a) {
  float c = escuro ? 0.08f : 0.953f;
  if (nome && nome[0]) gfx_icone((GfxRect){ x, y, lado, lado }, nome, c, c, c, a);
}

// Casa (2026-12-18): the focus of a row/pill on this screen. Glass on: the Liquid Glass lens, white ink
// (`halo` 0 inside a clipped list, where the halo would end on a hard edge). Glass off: the old white plate.
static int nuvVidro(void) { return ajustes_vidro(); }
// Casa (2026-12-19): the approved preview (Settings, three columns) marks focus with the white plate and dark ink
// with glass too, so the lens is gone here: one focus for both.
static void nuvFoco(GfxRect r, float raio, int halo, float a) {
  (void)halo;
  gfx_cor(r, raio, 0.96f, 0.96f, 0.97f, a);
  gfx_vidro_foco_visto(r, raio, a);   // Casa (2026-12-19): the OK press pulse starts here
}
// Ink over the focus: dark over the white plate.
static int nuvEscuro(int foco) { return foco; }
// One of the three panels: the glass material, or the dark translucent plate with glass off.
static void nuvPainel(float x, float w) {
  GfxRect r = { x, NUV_PAN_Y, w, NUV_PAN_B - NUV_PAN_Y };
  // Casa (2026-12-19): with glass the navigation card hugs its rows, as the approved preview's GlassCard does,
  // instead of running empty to the bottom of the screen.
  if (nuvVidro() && x < 100.0f) {
    float fim = NUV_PAN_Y + NUV_PAD + 6.0f + 50.0f + 26.0f + nSecoes * NUV_IDX_PASSO + NUV_IDX_LN + NUV_PAD;
    if (fim < r.y + r.h) r.h = fim - r.y;
  }
  float raio = 40.0f / r.h;
  if (nuvVidro()) gfx_vidro_material(r, raio, GFX_VIDRO_DENS, 1.0f);
  else gfx_cor(r, raio, 0.06f, 0.06f, 0.07f, 0.55f);
}

static void nuvRotulo(const char *t, int c, float x, float yc, float max, float a);

static void nuvDesenharIndice(int s) {
  TxtLinha t = txt_linha(TXT_TITULO2, i18n("Ajustes"), 246, 246, 248, 255);
  // Casa (2026-12-18): the title sits inside the glass panel now; a long one ("Einstellungen") takes the smaller title size.
  if (t.w > NUV_IDX_W - 24.0f) t = txt_linha(TXT_TITULO3, i18n("Ajustes"), 246, 246, 248, 255);
  float y = NUV_PAN_Y + NUV_PAD + 6.0f + 50.0f + 26.0f, ih = NUV_IDX_LN, io = (ih - 28.0f) * 0.5f;
  txt_desenhar(t, NUV_X0 + 12.0f, NUV_PAN_Y + NUV_PAD + 6.0f);
  { GfxRect r = { NUV_X0, y, NUV_IDX_W, ih };
    // Casa (2026-12-19): while the top bar is open it holds the focus: one lit thing on screen at a time.
    int foco = focoIndice && nuvBusca && !menu_aberto(), esc = nuvEscuro(foco), c = esc ? 20 : (foco ? 255 : 243);
    if (foco) nuvFoco(r, 0.5f, 1, 1);
    nuvIcone("aj_search", r.x + 26.0f, r.y + io, 28.0f, esc, foco ? 1.0f : 0.7f);
    TxtLinha l = txt_linha_corta(TXT_V3_LN, i18n("Buscar"), c, c, c + (c < 250 ? 4 : 0), 255, r.w - 100.0f);
    txt_desenhar_alpha(l, r.x + 74.0f, r.y + (r.h - l.h) * 0.5f, foco ? 1.0f : 0.7f);
    y += NUV_IDX_PASSO; }
  for (int j = 0; j < nSecoes; j++) {
    int sel = j == s, foco = sel && focoIndice && !nuvBusca && !menu_aberto(), esc = nuvEscuro(foco);
    GfxRect r = { NUV_X0, y, NUV_IDX_W, ih };
    int c = esc ? 20 : (foco || (sel && nuvVidro()) ? 255 : 243);
    if (foco) nuvFoco(r, 0.5f, 1, 1);
    else if (sel) { if (nuvVidro()) gfx_vidro_botao_sel(r, 0.5f, 1.0f, 1); else gfx_cor(r, 0.5f, 1, 1, 1, 0.12f); }
    nuvIcone(TELA[secIni[j]].icone, r.x + 26.0f, r.y + io, 28.0f, esc, sel ? 1.0f : 0.7f);
    // Casa (2026-12-18): a long group name goes on two lines instead of ending in "..." (nuvRotulo).
    nuvRotulo(i18n(TELA[secIni[j]].titulo), c, r.x + 74.0f, r.y + r.h * 0.5f, r.w - 92.0f, sel ? 1.0f : 0.7f);
    y += NUV_IDX_PASSO;
  }
}

// Casa (2026-12-12): the width the value column of a row needs, from ALL its options and not from the
// current one: the label, the value and the arrows stay where they are while the value changes.
static float nuvValorLargura(int op, const char *agora) {
  int n = ajTipo(op) == AJL_ACAO ? 0 : nValores(op), i;
  float w = agora && agora[0] ? (float)txt_largura(TXT_V3_VAL, agora) : 0.0f;
  for (i = 0; i < n; i++) {
    char b[160];
    if (n > 12 && i > 2 && i < n - 1) continue;   // a long scale: the ends are enough
    uxValorTexto(op, ajOrdemValor(op, i), b, sizeof b);   // Casa (2026-12-18): positions, see ajOrdemValor
    w = fmaxf(w, (float)txt_largura(TXT_V3_VAL, b));
  }
  return w;
}

// Casa (2026-12-12): the owner wants no cut names. A label that is too wide for its row goes
// on two smaller lines instead of ending in "...".
static void nuvRotulo(const char *t, int c, float x, float yc, float max, float a) {
  TxtLinha l = txt_linha(TXT_V3_LN, t, c, c, c, 255);
  if (l.w <= max) { txt_desenhar_alpha(l, x, yc - l.h * 0.5f, a); return; }
  { float h = txt_bloco_corta(TXT_V2_26, t, c, c, c, 0, 0, max, 31.0f, 0.0f, 2);
    txt_bloco_corta(TXT_V2_26, t, c, c, c, x, yc - h * 0.5f, max, 31.0f, a, 2); }
}

// `A` fades the rows cut by the top and bottom edges of the list.
static void nuvDesenharLinha(int i, float y, float h, int foco, float A) {
  const Item *it = &TELA[i];
  GfxRect r = { NUV_LST_X, y, NUV_LST_W, h - 4.0f };   // Casa (2026-12-18): 76 px rows, 4 px apart
  float xDir = r.x + r.w - 26.0f, tx = r.x + 26.0f, al = A;
  int escuro = nuvEscuro(foco);
  int c = escuro ? 20 : (foco ? 255 : 243), c2 = escuro ? 78 : (foco ? 225 : 170);
  float yc = r.y + r.h * 0.5f, cauda = 0.0f;
  int emDuas = 0;   // the value was drawn under the label
  if (it->tipo == IT_MAIS) {
    char b[96];
    snprintf(b, sizeof b, "%s (%d)", i18n("Avançadas"), maisContar(secDoItem[i], NULL, 0));
    if (foco) nuvFoco(r, 24.0f / r.h, 0, A);
    nuvIcone("aj_chevron-right", tx - 4.0f, yc - 14.0f, 28.0f, escuro, 0.8f * A);
    TxtLinha l = txt_linha(TXT_V3_LN, b, c, c, c, 255);
    txt_desenhar_alpha(l, tx + 32.0f, yc - l.h * 0.5f, (foco ? 1.0f : 0.8f) * A);
    return;
  }
  if (it->tipo == IT_GRP) {
    if (foco) nuvFoco(r, 24.0f / r.h, 0, A);
    TxtLinha l = txt_linha_corta(TXT_V3_LN, i18n(it->titulo), c, c, c, 255, r.w - 100.0f);
    txt_desenhar_alpha(l, tx, yc - l.h * 0.5f, A);
    nuvIcone("aj_chevron-right", xDir - 24.0f, yc - 12.0f, 24.0f, escuro, 0.7f * A);
    return;
  }
  { int op = it->op, tipo = ajTipo(op), apagada = inativa(op);
    if (apagada) al *= 0.42f;
    if (foco) nuvFoco(r, 24.0f / r.h, 0, A);
    int dep = apagada && uxRequisito(op) >= 0;
    if (dep) {
      char b[256];
      snprintf(b, sizeof b, i18n("Depende de: %s"), i18n(rotuloOpcao(uxRequisito(op))));
      emDuas = 1;
      cauda = tipo == AJL_TOG ? 64.0f : 0.0f;
      if (tipo == AJL_TOG) nuvInterruptor(xDir, yc, 0, al);
      TxtLinha s = txt_linha_corta(TXT_V3_SUB, b, c2, c2, c2 + 6, 255, r.w - 52.0f - cauda - 16.0f);
      txt_desenhar_alpha(s, tx, yc + 17.0f - s.h * 0.5f, al);
    } else if (tipo == AJL_TOG) {
      int v = ajEditandoLinha(op) ? uxPendente != 0 : lig(op);
      nuvInterruptor(xDir, yc, v && !apagada, al);
      cauda = 64.0f;
    } else {
      const char *v = tipo == AJL_ACAO ? ajEstadoAcao(op) : textoValor(op);
      char vb[96];
      int ed = ajEditandoLinha(op);
      float vw;
      if (ed) { uxValorTexto(op, uxPendente, vb, sizeof vb); v = vb; }
      vw = nuvValorLargura(op, v);
      nuvIcone("aj_chevron-right", xDir - 22.0f, yc - 11.0f, 22.0f, escuro, (foco ? 0.8f : 0.5f) * al);
      cauda = 30.0f;
      // Casa (2026-12-12): label and value that do not fit side by side used to lose both
      // ends; the value moves to a line of its own under the label. The left arrow of the
      // editing counts from the start, so OK does not reflow the row.
      if (v && v[0]) {
        float extra = tipo == AJL_ACAO ? 8.0f : 46.0f;
        TxtLinha ri = txt_linha(TXT_V3_LN, rotuloOpcao(op), c, c, c, 255);
        emDuas = vw > 240.0f || ri.w > r.w - 52.0f - 30.0f - vw - extra - 16.0f;
      }
      if (emDuas) {
        if (tipo != AJL_ACAO) cauda += 34.0f;
        if (ed) nuvIcone("pl_chevron-left", xDir - 56.0f, yc - 11.0f, 22.0f, escuro, 0.8f * al);
        // Casa (2026-12-12): a status made of " · " pieces (Sync) drops whole pieces from the
        // end until it fits, instead of stopping in the middle of a number.
        char pt[256]; char *q; float vmax = r.w - 52.0f - cauda - 16.0f;
        snprintf(pt, sizeof pt, "%s", v);
        while (txt_linha(TXT_V3_SUB, pt, c2, c2, c2 + 6, 255).w > vmax) {
          char *ult = NULL;
          for (q = strstr(pt, " \xC2\xB7 "); q; q = strstr(q + 1, " \xC2\xB7 ")) ult = q;
          if (!ult) break;
          *ult = 0;
        }
        TxtLinha vl = ed ? txt_linha_corta(TXT_V3_SUB, pt, 200, 8, 18, 255, vmax)
                         : txt_linha_corta(TXT_V3_SUB, pt, c2, c2, c2 + 6, 255, vmax);
        txt_desenhar_alpha(vl, tx, yc + 17.0f - vl.h * 0.5f, al);
      } else if (v && v[0]) {
        // Editing: the value turns red (Netflix accent) between two arrows that do not move.
        TxtLinha vl = ed ? txt_linha_corta(TXT_V3_VAL, v, 200, 8, 18, 255, 240.0f)
                         : txt_linha_corta(TXT_V3_VAL, v, c, c, c, 255, 240.0f);
        txt_desenhar_alpha(vl, xDir - 30.0f - vl.w, yc - vl.h * 0.5f, (foco ? 1.0f : 0.75f) * al);
        cauda += vw + (tipo == AJL_ACAO ? 8.0f : 46.0f);
        if (ed) nuvIcone("pl_chevron-left", xDir - 30.0f - vw - 32.0f, yc - 11.0f, 22.0f, escuro, 0.8f * al);
      }
    }
    { float max = r.w - 52.0f - cauda - 16.0f;
      if (emDuas) {   // one line only: the other one is taken
        TxtLinha l = txt_linha_corta(TXT_V3_LN, rotuloOpcao(op), c, c, c, 255, max);
        TxtLinha t = txt_linha(TXT_V3_LN, rotuloOpcao(op), c, c, c, 255);
        if (t.w > max) l = txt_linha_corta(TXT_V2_26, rotuloOpcao(op), c, c, c, 255, max);
        txt_desenhar_alpha(l, tx, yc - 14.0f - l.h * 0.5f, al);
      } else nuvRotulo(rotuloOpcao(op), c, tx, yc, max, al); } }
}

// One topic row: icon, name and what is inside, always the same height.
static void nuvDesenharTema(int t, float y, int foco, float a) {
  GfxRect r = { NUV_LST_X, y, NUV_LST_W, NUV_TM_H - 4.0f };
  int esc = nuvEscuro(foco), c = esc ? 20 : (foco ? 255 : 243), c2 = esc ? 78 : (foco ? 225 : 170);
  float tx = r.x + 78.0f, max = r.w - 78.0f - 64.0f, yc = r.y + r.h * 0.5f;
  if (foco) nuvFoco(r, 24.0f / r.h, 0, a);
  nuvIcone(TEMAS[t].icone, r.x + 26.0f, yc - 15.0f, 30.0f, esc, (foco ? 1.0f : 0.75f) * a);
  TxtLinha l = txt_linha_corta(TXT_V3_LN, i18n(TEMAS[t].titulo), c, c, c, 255, max);
  TxtLinha d = txt_linha_corta(TXT_V3_SUB, i18n(TEMAS[t].sub), c2, c2, c2 + 6, 255, max);
  txt_desenhar_alpha(l, tx, yc - 15.0f - l.h * 0.5f, a);
  txt_desenhar_alpha(d, tx, yc + 16.0f - d.h * 0.5f, a);
  nuvIcone("aj_chevron-right", r.x + r.w - 48.0f, yc - 11.0f, 22.0f, esc, (foco ? 0.8f : 0.5f) * a);
}

static void nuvDesenharRepor(int s, float y, float a);
// The topics of the group; the reset row closes the list.
static void nuvDesenharTemas(int s) {
  float topo = NUV_TOPO - 20.0f, base = NUV_PAN_B - NUV_PAD, y;
  int n = nuvTemasQuantos(s), k;
  if (n && nuvTemaFoco[s] >= n) nuvTemaFoco[s] = n - 1;   // a topic can empty itself (last IPTV account removed)
  // Casa (2026-12-18): the reset is now the pill in the list header (nuvDesenharRepor), not a row after the last topic.
  float total = n * NUV_TM_H;
  float yf = nuvRepor ? 0.0f : nuvTemaFoco[s] * NUV_TM_H, hf = NUV_TM_H;
  if (!focoIndice) {
    if (yf < nuvRolarAlvo) nuvRolarAlvo = yf;
    if (yf + hf - nuvRolarAlvo > base - topo - 10.0f) nuvRolarAlvo = yf + hf - (base - topo) + 10.0f;
  }
  nuvRolarAlvo = anim_clamp(nuvRolarAlvo, 0.0f, fmaxf(0.0f, total - (base - topo) + 10.0f));
  nuvRolar += (nuvRolarAlvo - nuvRolar) * nuvPasso(17.0f);
  gfx_recorte(NUV_LST_X - 10.0f, topo, NUV_LST_W + 20.0f, base - topo);
  y = topo + 10.0f - nuvRolar;
  for (k = 0; k < n; k++, y += NUV_TM_H) {
    float a = fminf(anim_clamp((base - y - NUV_TM_H * 0.35f) / (NUV_TM_H * 0.65f), 0.0f, 1.0f),
                    anim_clamp((y + NUV_TM_H - topo - NUV_TM_H * 0.35f) / (NUV_TM_H * 0.65f), 0.0f, 1.0f));
    if (a > 0.0f) nuvDesenharTema(nuvTemaN(s, k), y, !focoIndice && !nuvRepor && nuvTemaFoco[s] == k, a);
  }
  gfx_sem_recorte();
  if (nuvReporTem(s)) nuvDesenharRepor(s, 0.0f, 1.0f);
}

static void nuvDesenharLista(int s) {
  float topo = NUV_TOPO - 20.0f, base = NUV_PAN_B - NUV_PAD, y, yFoco = -1.0f, hFoco = 0.0f, total = 0.0f;
  // Measure: where the focused row sits, for the scroll.
  for (int i = secIni[s] + 1; i < secFim(s); i++) {
    int foco = !focoIndice && !nuvRepor && i == focoItem;
    float h = nuvAltura(i);
    if (foco) { yFoco = total; hFoco = h; }
    total += h;
  }
  if (yFoco >= 0.0f) {
    float vis = base - topo;
    if (yFoco - nuvRolarAlvo < 90.0f) nuvRolarAlvo = yFoco - 90.0f;
    if (yFoco + hFoco - nuvRolarAlvo > vis - 120.0f) nuvRolarAlvo = yFoco + hFoco - vis + 120.0f;
  }
  nuvRolarAlvo = anim_clamp(nuvRolarAlvo, 0.0f, fmaxf(0.0f, total - (base - topo) + 40.0f));
  nuvRolar += (nuvRolarAlvo - nuvRolar) * nuvPasso(17.0f);
  gfx_recorte(NUV_LST_X - 10.0f, topo, NUV_LST_W + 20.0f, base - topo);
  y = topo + 10.0f - nuvRolar;
  for (int i = secIni[s] + 1; i < secFim(s); i++) {
    int foco = !focoIndice && !nuvRepor && i == focoItem && !menu_aberto();   // Casa (2026-12-19): the open top bar has the focus
    float h = nuvAltura(i);
    if (h <= 0.0f) continue;
    if (y + h > topo - 10.0f && y < base + 10.0f) {
      // Full alpha while the row is whole; a row cut by an edge fades with it.
      float a = fminf(anim_clamp((base - y - h * 0.35f) / (h * 0.65f), 0.0f, 1.0f),
                      anim_clamp((y + h - topo - h * 0.35f) / (h * 0.65f), 0.0f, 1.0f));
      if (TELA[i].tipo == IT_ROT) ajCapsRGB(TXT_AJ_SECAO, TELA[i].titulo, 2.4f, NUV_LST_X, y + 34.0f, 0.62f * a, 220, 220, 226);
      else nuvDesenharLinha(i, y, h, foco, a);
    }
    y += h;
  }
  gfx_sem_recorte();
}

// Casa (2026-12-18): "Restore this group" as the glass pill on the right of the list header (approved layout).
// Up from the first topic reaches it, Down goes back. The count and the "press OK again" line moved to the
// preview panel (nuvReporTexto), so the pill keeps one size. Armed, it turns red (Netflix accent) as before.
static void nuvReporTexto(int s, char *b, size_t nb) {
  int n = nuvReporContar(s, 0);
  if (nuvReporArmado) snprintf(b, nb, "%s", i18n("Pressione OK de novo para confirmar."));
  // Casa (2026-12-16): singular for one, the TV read "1 impostazioni diverse"
  else if (n == 1) snprintf(b, nb, "%s", i18n("1 ajuste diferente do padrão"));
  else if (n) snprintf(b, nb, i18n("%d ajustes diferentes do padrão"), n);
  else snprintf(b, nb, "%s", i18n("Tudo já está no padrão."));
}
static void nuvDesenharRepor(int s, float y, float a) {
  const float h = 52.0f, ic = 24.0f;
  int foco = nuvRepor && !nuvReporArmado && !menu_aberto(), esc = nuvEscuro(foco), c = esc ? 20 : 255;
  TxtLinha l = txt_linha_corta(TXT_V2_26, i18n("Restaurar este grupo"), c, c, c, 255, NUV_LST_W * 0.5f);
  float w = l.w + ic + 12.0f + 44.0f;
  GfxRect r = { NUV_LST_X + NUV_LST_W - w, NUV_CAB_Y + (NUV_CAB_ALT - h) * 0.5f, w, h };
  (void)y; (void)s;
  if (nuvRepor && nuvReporArmado) gfx_cor(r, 0.5f, 0.898f, 0.035f, 0.078f, a);   // armed: Netflix red
  else {
    if (nuvVidro()) gfx_vidro_painel(r, 0.5f, 0.55f, a);
    else gfx_cor(r, 0.5f, 1, 1, 1, 0.10f * a);
    if (foco) nuvFoco(r, 0.5f, 0, a);   // no halo: it would cross the panel edge
  }
  nuvIcone("aj_rotate-ccw-clock", r.x + 22.0f, r.y + (h - ic) * 0.5f, ic, esc, (nuvRepor ? 1.0f : 0.8f) * a);
  txt_desenhar_alpha(l, r.x + 22.0f + ic + 12.0f, r.y + (h - l.h) * 0.5f, (nuvRepor ? 1.0f : 0.85f) * a);
}

// A topic in focus: its name, the scene of its first option and the names of what is inside.
static void nuvPreviaTema(int t, float x, float y, float w) {
  char nomes[600]; size_t u = 0;
  int i, k = 0, p = nuvTemaPrimeira(t, NULL);
  if (t < 0 || p < 0) return;
  // Casa (2026-12-13): the topic of the colours shows the colours, not its first option (TV or phone).
  for (i = secIni[TEMAS[t].sec]; i < secFim(TEMAS[t].sec); i++)
    if (nuvTemaItem[i] == t && TELA[i].op == AJ_TEMA) { p = i; break; }
  // Casa (2026-12-18): approved glass layout: the "Preview" label and the scene first, then the name and the text.
  ajCapsRGB(TXT_AJ_SECAO, "Prévia", 2.4f, x, y, 0.62f, 220, 220, 226);
  y += 40.0f;
  gfx_recorte(x, y, w, NUV_PAN_B - 32.0f - y);
  y += fmaxf(ajCenaTroca(AJ_TROCA_INSPETOR, secDoItem[p], TELA[p].op, x, y, w, 0), w * 9.0f / 16.0f);
  gfx_sem_recorte();
  y += 32.0f;
  txt_bloco(TXT_LOG_T34, i18n(TEMAS[t].titulo), 245, 245, 248, x, y, w, 44.0f, 1.0f, 2);
  y += 2.0f * 44.0f + 12.0f;
  nomes[0] = 0;
  for (i = secIni[TEMAS[t].sec]; i < secFim(TEMAS[t].sec) && k < 7; i++) {
    const char *r;
    if (nuvTemaItem[i] != t || !nuvOpcaoVale(i)) continue;
    r = i18n(rotuloOpcao(TELA[i].op));
    if (u + strlen(r) + 8 >= sizeof nomes) break;
    u += (size_t)snprintf(nomes + u, sizeof nomes - u, "%s%s", k++ ? " \xC2\xB7 " : "", r);
  }
  txt_bloco_corta(TXT_V2_26, nomes, 210, 212, 220, x, y, w, 36.0f, 1.0f, (int)((NUV_PAN_B - 32.0f - y) / 36.0f));
}

static void nuvDesenharPrevia(int s) {
  float x = NUV_PRV_X, w = NUV_PRV_W, y = NUV_PAN_Y + 32.0f;
  int op = focoIndice || nuvRepor || focoOp < 0 ? -1 : focoOp;
  if (nuvTema < 0) {
    op = -1;
    if (!focoIndice && !nuvRepor) { nuvPreviaTema(nuvTemaN(s, nuvTemaFoco[s]), x, y, w); return; }
  } else if (!focoIndice && !nuvRepor && op < 0) { nuvPreviaTema(nuvTema, x, y, w); return; }   // on "Avançadas"
  if (focoIndice && nuvBusca) {
    ajCapsRGB(TXT_AJ_SECAO, "Buscar", 2.4f, x, y, 0.62f, 220, 220, 226);
    txt_bloco(TXT_V2_28, i18n("Pelo nome ou pelo que quer mudar"), 210, 212, 220, x, y + 44.0f, w, 40.0f, 1.0f, 3);
    return;
  }
  // Casa (2026-12-18): approved glass layout: the "Preview" label and the scene on top, the name under it.
  ajCapsRGB(TXT_AJ_SECAO, "Prévia", 2.4f, x, y, 0.62f, 220, 220, 226);
  y += 40.0f;
  { int salvo = op >= 0 ? valor[op] : 0, ed = op >= 0 && ajEditandoLinha(op);
    if (ed && op != AJ_FUNDO) valor[op] = uxPendente;
    gfx_recorte(x, y, w, NUV_PAN_B - 32.0f - y);
    // At least a 16:9 step, so the text below stays still from one scene to the next.
    y += fmaxf(ajCenaTroca(AJ_TROCA_INSPETOR, s, op, x, y, w, 0), w * 9.0f / 16.0f);
    gfx_sem_recorte();
    if (op >= 0) valor[op] = salvo; }
  y += 32.0f;
  // Casa (2026-12-11): the full name of the focused option heads the text (owner: "Configurazione
  // del..." was cut in the list and nowhere written whole).
  if (op >= 0) {
    // Casa (2026-12-12): always the room of two lines, so the text below stays still while the focus
    // moves; a longer name steps down to a smaller size instead of pushing it.
    const char *rt = i18n(rotuloOpcao(op));
    if (txt_bloco(TXT_LOG_T34, rt, 0, 0, 0, 0, 0, w, 44.0f, 0.0f, 6) <= 2.0f * 44.0f + 1.0f)
      txt_bloco(TXT_LOG_T34, rt, 245, 245, 248, x, y, w, 44.0f, 1.0f, 2);
    else txt_bloco_corta(TXT_V2_26, rt, 245, 245, 248, x, y, w, 31.0f, 1.0f, 3);
  } else   // Casa (2026-12-13): a group has its name there too, so nothing changes place
    txt_bloco(TXT_LOG_T34, i18n(nuvRepor ? "Restaurar este grupo" : TELA[secIni[s]].titulo), 245, 245, 248, x, y, w, 44.0f, 1.0f, 2);
  y += 2.0f * 44.0f + 12.0f;
  // Casa (2026-12-18): the reset's state (how many differ, "press OK again") lives here now, above its help.
  if (nuvRepor) {
    char b[200];
    nuvReporTexto(s, b, sizeof b);
    { int ar = nuvReporArmado;
      TxtLinha l = txt_linha_corta(TXT_V3_LN, b, 255, ar ? 120 : 255, ar ? 120 : 255, 255, w);
      txt_desenhar(l, x, y);
      y += l.h + 16.0f; }
  }
  { const char *d = op >= 0 ? ajudaOpcao(op) : nuvRepor ?
      "Volta ao padrão todas as opções deste grupo, inclusive as avançadas. Pede um segundo OK." : SECAO_AJUDA[s];
    // Casa (07/12/2026): 4 lines cut the longer help texts; the space below the preview is free.
    // Casa (2026-12-11): 17 px under the preview was too small for a TV (owner); 28 px, 6 lines.
    // Casa (2026-12-12): 6 lines still stopped "What Nuvio favours" mid-sentence. All the room
    // down to the screen edge is used, and a longer text steps down to the smaller size.
    if (d && d[0]) {
      float livre = NUV_PAN_B - 32.0f - y;
      const char *t = i18n(d);
      if (txt_bloco(TXT_V2_28, t, 0, 0, 0, 0, 0, w, 40.0f, 0.0f, 30) <= livre)
        txt_bloco(TXT_V2_28, t, 210, 212, 220, x, y, w, 40.0f, 1.0f, 30);
      else txt_bloco_corta(TXT_V2_24, t, 210, 212, 220, x, y, w, 33.0f, 1.0f, livre >= 66.0f ? (int)(livre / 33.0f) : 1);
    } }
}

// Casa (2026-12-11): every multiple choice opens the same see-through glass window (owner: one
// style, "a semi-transparent glass window to pick the entries"). Numbers, pickers with thumbnails,
// the guide categories and the IPTV managers keep the full v2 editor, which they need.
static int nuvVidroServe(int op) {
  if (op < 0 || OPCOES[op].tipo == OP_NUMERO || ajTipo(op) != AJL_ESC) return 0;
  if (op == AJ_GUIA_CATEGORIAS || op == AJ_ICONE_APP || op == AJ_LOGO_APP || op == AJ_P2P_DESTINO ||
      op == AJ_IPTV_CONTA || ajIptvMenu(op) || ajIptvGerenciador(op)) return 0;
  return nValores(op) >= 2;
}

#define NUV_VD_W     780.0f
#define NUV_VD_LN     74.0f
#define NUV_VD_VIS    7

static void nuvDesenharVidro(float a) {
  int op = uxOp, n = nValores(op), i, vis = n < NUV_VD_VIS ? n : NUV_VD_VIS, primeiro;
  float w = NUV_VD_W, x = (NV_VTELA_W - w) * 0.5f, hT, hTit, h, y;
  const char *tit = i18n(rotuloOpcao(op));
  hTit = txt_bloco(TXT_LOG_T34, tit, 0, 0, 0, 0, 0, w - 96.0f, 44.0f, 0.0f, 2);
  hT = 40.0f + hTit + 26.0f;
  h = hT + vis * NUV_VD_LN + 28.0f + 56.0f;
  y = (NV_VTELA_H - h) * 0.5f;
  GfxRect r = { x, y, w, h };
  // Glass, a hairline rim and nothing else: the page behind stays readable through it.
  // Casa (2026-12-12): a dark base first: the white focused row of the page behind sat right under the title.
  gfx_cor(r, 32.0f / h, 0.05f, 0.05f, 0.06f, 0.66f * a);
  gfx_vidro_camada = 1;
  gfx_vidro_material(r, 32.0f / h, 0.58f, a);
  gfx_vidro_camada = 0;
  gfx_anel(r, 32.0f / h, 1.0f, 1.0f, 1.0f, 1.0f, 0.16f * a);
  txt_bloco(TXT_LOG_T34, tit, 248, 248, 250, x + 48.0f, y + 40.0f, w - 96.0f, 44.0f, a, 2);
  // Casa (2026-12-18): rows in screen order (ajOrdemPos/ajOrdemValor: Home layout lists Nuviofy and Opera first),
  // the same walk as the up/down keys.
  primeiro = ajOrdemPos(op, uxPendente) - vis / 2;
  if (primeiro + vis > n) primeiro = n - vis;
  if (primeiro < 0) primeiro = 0;
  float ly = y + hT;
  for (int pos = primeiro; pos < n && pos < primeiro + vis; pos++, ly += NUV_VD_LN) {
    char t[160];
    i = ajOrdemValor(op, pos);
    int foco = !uxRodape && i == uxPendente, salvo = i == uxOriginal, fv;
    GfxRect ln = { x + 24.0f, ly, w - 48.0f, NUV_VD_LN - 6.0f };
    int c = nuvEscuro(foco) ? 20 : (foco ? 255 : 240);
    if (foco) nuvFoco(ln, 0.5f, 0, a);   // Casa (2026-12-18): the glass lens with glass on
    uxValorTexto(op, i, t, sizeof t);
    fv = marcaDoValor(op, OPCOES[op].valores && i < OPCOES[op].n ? OPCOES[op].valores[i] : NULL);
    if (fv >= 0 && !foco) marca_formato((FormatoMarca)fv, ln.x + 28.0f, ln.y + (ln.h - 40.0f) * 0.5f, 40, 1, 1, 1, 0.85f * a);
    else {
      TxtLinha l = txt_linha_corta(TXT_V2_28, t, c, c, c, 255, ln.w - 120.0f);
      txt_desenhar_alpha(l, ln.x + 28.0f, ln.y + (ln.h - l.h) * 0.5f, (foco ? 1.0f : 0.86f) * a);
    }
    // The saved value: a red check, the Netflix accent, as on the switches.
    if (salvo) gfx_icone((GfxRect){ ln.x + ln.w - 56.0f, ln.y + (ln.h - 28.0f) * 0.5f, 28.0f, 28.0f },
                         "aj_check", 0.898f, 0.035f, 0.078f, a);
  }
  // Scroll hint when the list goes on below (the only chevron icon of that direction in the set).
  if (primeiro + vis < n) nuvIcone("aj_chevrons-down", x + w * 0.5f - 12.0f, ly, 24.0f, 0, 0.6f * a);
  { char b[160];
    snprintf(b, sizeof b, "\xE2\x86\x91 \xE2\x86\x93 %s  \xC2\xB7  OK %s  \xC2\xB7  %s", i18n("Escolher"), i18n("Confirmar"), i18n("Voltar"));
    TxtLinha k = txt_linha(TXT_V3_SUB, b, 180, 182, 190, 255);
    txt_desenhar_alpha(k, x + (w - k.w) * 0.5f, y + h - 30.0f - k.h * 0.5f, a); }
}

static int nuvUltSec = -1;
// Called by ajustes_iniciar: a new visit starts at the top of the list.
static void ajNuvReiniciar(void) {
  nuvRolar = nuvRolarAlvo = 0.0f; nuvUltSec = -1; nuvRepor = nuvReporArmado = 0; nuvBusca = 0;
  nuvTema = -1; nuvEntra = 1.0f; memset(nuvTemaFoco, 0, sizeof nuvTemaFoco);
  // Casa (07/12/2026): without this the first Right jumps back to the row of the last visit.
  memset(uxUltimoItem, 0, sizeof uxUltimoItem);
}

static void ajNuvDesenhar(void) {
  int s = nuvSecao();
  if (s != nuvUltSec) { nuvRolar = nuvRolarAlvo = 0.0f; nuvUltSec = s; nuvRepor = nuvReporArmado = 0; }
  // Casa (2026-12-18): the three panels of the approved glass layout, under everything and outside the slide.
  nuvPainel(80.0f, 400.0f);
  // Casa (2026-12-19): in the approved Liquid Glass preview only the navigation column is a glass card; the list and
  // the preview sit straight on the backdrop. Three big glass slabs on the TV read as grey frames, not as glass.
  if (!nuvVidro()) {
    nuvPainel(520.0f, 680.0f);
    nuvPainel(1240.0f, 600.0f);
  }
  nuvDesenharIndice(s);
  // Casa (2026-12-13): the column is headed by where one is: the group, or the open topic.
  { static Uint32 antes;
    Uint32 ag = SDL_GetTicks();
    nuvDt = fminf((ag - antes) * 0.001f, 0.05f); antes = ag; }
  nuvEntra += (1.0f - nuvEntra) * nuvPasso(13.0f);
  if (nuvEntra > 0.995f) nuvEntra = 1.0f;
  if (nuvTema >= 0 && TEMAS[nuvTema].sec != s) nuvTema = -1;
  if (nuvEntra < 1.0f) {
    gfx_opacidade_grupo = nuvEntra;
    gfx_transformar(0, 0, 1.0f, nuvEntraDe * (1.0f - nuvEntra), 0);
  }
  { const char *tit = nuvTema >= 0 ? TEMAS[nuvTema].titulo : TELA[secIni[s]].titulo;
    const float cy = NUV_CAB_Y + NUV_CAB_ALT * 0.5f;
    float tx = NUV_LST_X + 16.0f, max = NUV_LST_W - 30.0f;
    // Casa (2026-12-18): in the topic list the reset pill shares the header row: the title leaves it room.
    if (nuvTema < 0 && nuvReporTem(s))
      max -= fminf((float)txt_largura(TXT_V2_26, i18n("Restaurar este grupo")), NUV_LST_W * 0.5f) + 24.0f + 12.0f + 44.0f + 20.0f;
    if (nuvTema >= 0) { nuvIcone("pl_chevron-left", NUV_LST_X + 8.0f, cy - 14.0f, 28.0f, 0, 0.7f); tx += 40.0f; max -= 40.0f; }
    // Casa (2026-12-19): a group name that does not fit beside the reset pill ("Home e..." on the Mi Box) steps down
    // to the 26 px face instead of being cut; only a name too long even there keeps the ellipsis.
    TxtEstilo fT = txt_largura(TXT_LOG_T34, i18n(tit)) > (int)max ? TXT_V2_26 : TXT_LOG_T34;
    TxtLinha l = txt_linha_corta(fT, i18n(tit), 245, 245, 248, 255, max);
    txt_desenhar_alpha(l, tx, cy - l.h * 0.5f, 1.0f); }
  if (nuvTema >= 0) nuvDesenharLista(s); else nuvDesenharTemas(s);
  if (nuvEntra < 1.0f) { gfx_sem_transformar(); gfx_opacidade_grupo = 1.0f; }
  nuvDesenharPrevia(s);
}

// Keys of the group column (the v2 screen shows a grid there, with other moves).
// Returns 1 when the key was handled here.
static int ajNuvEvento(SDL_Keycode k, int rep) {
  int s;
  if (!ajNuvAtivo() || ajModalAberto() || uxEditor || emEdicao || teclado_aberto() || filAberta) return 0;
  s = nuvSecao();
  if (nuvRepor) {
    if (k == SDLK_LEFT || uxVoltar(k)) { nuvRepor = nuvReporArmado = 0; focoIndice = 1; return 1; }
    // Casa (2026-12-18): the pill sits above the list now: Down returns to the topics.
    if (k == SDLK_DOWN) { nuvRepor = nuvReporArmado = 0; return 1; }
    // Casa (2026-12-19): the reset pill is the top of the topic column: Up goes on to the top bar when it is in use.
    if (k == SDLK_UP) { if (ajustes_menu_topo() && !player_mini_ativo()) { nuvRepor = nuvReporArmado = 0; sair = 1; } return 1; }
    if (uxOk(k)) {
      // Casa (07/12/2026): a held OK must not arm and confirm in one press.
      if (rep) return 1;
      if (!nuvReporArmado) { nuvReporArmado = 1; return 1; }
      nuvReporArmado = 0;
      uxNotificar(i18n(nuvReporContar(s, 1) ? "Grupo restaurado ao padrão." : "Tudo já está no padrão."));
    }
    return 1;
  }
  if (!focoIndice && nuvTema < 0) {   // the topic list
    int n = nuvTemasQuantos(s);
    // Casa (2026-12-18): Up from the first topic reaches the reset pill of the header.
    if (k == SDLK_UP) {
      if (nuvTemaFoco[s] > 0) nuvTemaFoco[s]--;
      else if (nuvReporTem(s)) { nuvRepor = 1; nuvReporArmado = 0; }
      return 1;
    }
    if (k == SDLK_DOWN) { if (nuvTemaFoco[s] < n - 1) nuvTemaFoco[s]++; return 1; }
    if (k == SDLK_RIGHT || uxOk(k)) { if (!rep) nuvAbrirTema(nuvTemaN(s, nuvTemaFoco[s])); return 1; }
    if (k == SDLK_LEFT || uxVoltar(k)) { focoIndice = 1; return 1; }
    if (k != SDLK_PAGEUP && k != SDLK_PAGEDOWN) return 0;
  }
  if (!focoIndice) {
    // Channel up/down: the next group, from its topics.
    if (k == SDLK_PAGEUP || k == SDLK_PAGEDOWN) {
      int d = s + (k == SDLK_PAGEDOWN ? 1 : -1);
      if (d >= 0 && d < nSecoes && !iptvForm.tipo) { nuvTema = -1; focarSecao(d); focoIndice = 0; }
      return 1;
    }
    // Back (and Left) close the topic; a search, a requirement or the account form go first.
    if (k != SDLK_LEFT && !uxVoltar(k)) return 0;
    if (iptvForm.tipo) { ajIptvVoltar(); return 1; }
    if (uxVoltar(k) && (uxVeioBusca || uxRetornarOp >= 0)) return 0;
    uxRetornarOp = -1; uxVeioBusca = 0;
    nuvFecharTema();
    return 1;
  }
  if (nuvBusca) {
    if (k == SDLK_DOWN) { nuvBusca = 0; return 1; }
    if (k == SDLK_RIGHT || uxOk(k)) { uxVeioBusca = 0; uxPediuBusca = 1; return 1; }
    if (k == SDLK_LEFT) { sair = 1; return 1; }
    // Casa (2026-12-19): with the top bar, Up from the search field (the top of the list) reaches the bar, like every other screen.
    if (k == SDLK_UP) { if (ajustes_menu_topo() && !player_mini_ativo()) sair = 1; return 1; }   // a minimised channel keeps the bar shut (app.c sidebar_permitida): Up must not close Settings then
    return 0;
  }
  if (k == SDLK_UP) { if (s > 0) { focarSecao(s - 1); focoIndice = 1; } else nuvBusca = 1; return 1; }
  if (k == SDLK_DOWN) { if (s < nSecoes - 1) { focarSecao(s + 1); focoIndice = 1; } return 1; }
  if (k == SDLK_RIGHT || k == SDLK_RETURN || k == SDLK_KP_ENTER) { focarSecao(s); focoIndice = 0; return 1; }
  if (k == SDLK_LEFT || uxVoltar(k)) { sair = 1; return 1; }
  return 0;
}

// After a v2 key in the list: the header targets of v2 (search, layout switch,
// profile chip) do not exist on this screen, so the focus never parks there.
static void ajNuvDepois(void) {
  if (!ajNuvAtivo()) return;
  uxTopo = -1; uxCabLayout = 0;
  if (focoIndice) nuvTema = -1;
  if (uxIndice < 2) { uxIndice = secAtual + 2; focoIndice = 1; }
}
