// Casa (2026-12-14): "CONTINUE WATCHING" ON THE NUVIOFY HOME, in the owner's three shapes
// (ajustes_cw_visual): Pills, Episode and Panel. Included by home.c after the card drawing.
//
// What the three share: the focused card zooms into a large 16:9 one with the episode's picture sharp and the
// title, the episode and the time left written over its foot, the progress is a red bar along the whole
// bottom edge, 1/15 of the card tall (owner's request, 2026-12-15), and the text boxes have fixed widths, so
// nothing is measured again while the card moves. Pills and Episode open
// in place (the springs of two neighbours add up to one, so the cards after them never bounce); in the
// Panel the open card stays still and the titles travel through it.
//
// Casa (2026-12-15): a fourth shape, ZOOM, the new default (owner's items 22-23): none of the three convinced
// him. The 16:9 card keeps its picture SHARP (no blurred foot, only a dark gradient low down to read the text),
// grows 1.7x under the focus like Netflix/Apple TV, and the cards after it make room on the same spring.

#define CWN_PLAY      64.0f
#define CWN_MARGEM    28.0f
#define CWN_BARRA    (1.0f / 15.0f)   // of the card's height
#define CWN_ARTE_W   560.0f   // one size of art for closed and open: never decoded twice
#define CWN_LOGO_H    66.0f   // the title's logo box on the open card
#define CWN_LOGO_W   340.0f
#define CWN_LOGO_FH   46.0f   // Casa (2026-12-15): the logo box on the CLOSED zoom card (320x180)
#define CWN_LOGO_FW  190.0f
#define CWN_LOGO_EH   74.0f   // Casa (2026-12-16): the logo box ON the closed Episode card (288x162): owner wants it
#define CWN_LOGO_EW  256.0f   //   readable from the couch; the height was the real cap (46 px left wide logos tiny)
#define CWN_LOGO_ZH   82.0f   // Casa (2026-12-16): the same on the closed Zoom card (320x180)
#define CWN_LOGO_ZW  288.0f
#define CWN_LOGO_LW  260.0f   // Casa (2026-12-15): the logo box in Pills and Episode (two name lines tall)

// Casa (2026-12-15): 1 when the title's logo is already a texture (the smaller one decoded counts).
static int cwnTemLogo(const CatItem *ci, float maxW) {
  const char *u = logotitulo_url(ci, maxW);
  return u && tex_obter_logo_larg_qualquer(u, maxW) && tex_aspecto(u) > 0.01f;
}
// Casa (2026-12-15): the texts of Continue watching were too small to read from the sofa (owner). The capsule
// ("New episode") and the "S1 E2" badge go from 15 px in a 26 px pill to 20 px bold in a 32 px one; the
// pills' title takes up to two lines of 26 px bold (was one of 24) over a 24 px episode line (was 18).
#define CWN_CHIP_H        32.0f
#define CWN_PIL_NOME_LEAD 30.0f

typedef struct {
  const CatItem *ci;    // what the card announces (the next episode, when the last one is over)
  CatItem copia;
  int idx;
  const char *arte;
  GLuint tex, texClara; // texClara: the sharp one, or the blurred one when the next episode hides its picture
  float aArte, prog;    // prog 0..1
  int novo;             // 1 = new episode, 2 = new season
} CwCarta;

static float cwnPasso01(float t) { t = anim_clamp(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

static void cwnCarregar(CwCarta *k, int r, int c, Uint32 agora) {
  const CatItem *ori;
  k->idx = fileiraItemIndice(&fileiras[r], c);
  ori = cat_item_exato(k->idx);
  k->ci = ori ? continuar_efetivo(ori, &k->copia) : NULL;
  k->arte = arte_por_identidade(k->idx, 3);
  k->tex = k->arte ? tex_obter_larg(k->arte, CWN_ARTE_W * gfx_poster_k()) : 0;
  k->texClara = k->tex;
  if (k->tex && home_proximo_desfocar(ori, k->arte)) k->texClara = gfx_desfocado(k->tex, k->arte);
  // Casa (2026-12-15): the reveal waits for the picture that is DRAWN. With "blur next episode" on, texClara is
  // 0 while the blurred copy is not made yet (two per frame), and revealing on k->tex made it pop in, no fade.
  k->aArte = revela_arte(&revArte[r][c], k->texClara != 0, agora);
  k->prog = 0.0f;
  k->novo = 0;
  if (!k->ci) return;
  k->prog = anim_clamp(revela_progresso(k->ci->imdb, k->ci->temporada, k->ci->episodio,
                                        (float)k->ci->progresso, SDL_GetTicks()) / 100.0f, 0.0f, 1.0f);
  if (k->ci->progresso <= 0) k->prog = 0.0f;
  k->novo = continuar_novidade(ori);
  (void)heroSinopseEpisodio(k->ci);   // asked for ahead, so the hero has it when the focus gets here
}

static void cwnArte(const CwCarta *k, GLuint t, GfxRect q, float raioPx, float a) {
  if (t && a > 0.002f) {
    gfx_card_forcar_cover_atual = 1.0f;
    gfx_tex_aspect_atual = tex_aspecto(k->arte);
    gfx_rect(q, t, GFX_CARD, 0, 0, 0, raioPx / q.h, 0, 0, 0, a);
    gfx_tex_aspect_atual = 0.0f;
    gfx_card_forcar_cover_atual = 0.0f;
  }
}
// The clip inside the row's: never above `corte`, which is where the rows begin.
static void cwnRecorte(float x, float y, float w, float h, float corte) {
  if (y < corte) { h -= corte - y; y = corte; }
  if (x < 0.0f) { w += x; x = 0.0f; }
  gfx_recorte(x, y, fmaxf(w, 0.0f), fmaxf(h, 0.0f));
}
// The progress: a red bar along the bottom edge, from side to side. It is the bottom strip of the card's own
// rounded shape, so it follows the corners; on the pills the filling runs along the part that is not curve.
static void cwnProgresso(GfxRect q, float raio, float p, float a, float corte) {
  const float h = q.h * CWN_BARRA, y = q.y + q.h - h, v = raio - h * 0.5f;
  const float beira = v > 0.0f ? raio - sqrtf(fmaxf(raio * raio - v * v, 0.0f)) : 0.0f;
  if (p <= 0.0f || a <= 0.004f) return;
  // Casa (2026-12-15): the owner's exact red, #E50914, over a see-through dark track for the part not seen.
  cwnRecorte(q.x, y, q.w, h, corte);
  gfx_cor(q, raio / q.h, 0.0f, 0.0f, 0.0f, 0.55f * a);
  cwnRecorte(q.x, y, beira + (q.w - 2.0f * beira) * p + (p >= 0.995f ? beira : 0.0f), h, corte);
  gfx_cor(q, raio / q.h, 229.0f / 255.0f, 9.0f / 255.0f, 20.0f / 255.0f, a);
  gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte);
}
// Casa (2026-12-15): `maxW` = the widest the capsule may be (padding included). A longer translation is cut
// with an ellipsis instead of spilling out of the card; the height is unchanged. Callers pass widths taken
// from the CLOSED card, so the cut does not move while the card grows.
static float cwnChip(const char *chave, float x, float y, float a, float maxW) {
  TxtLinha t = txt_linha_corta(TXT_G20B, chave, 12, 13, 17, 255, fmaxf(maxW - 24.0f, 1.0f));
  float w = t.w + 24.0f, h = CWN_CHIP_H;
  gfx_cor((GfxRect){ x, y, w, h }, 0.5f, 1, 1, 1, 0.94f * a);
  txt_desenhar_alpha(t, x + 12.0f, y + (h - t.h) * 0.5f, a);
  return w;
}
static const char *cwnNovoTexto(int novo) { return novo == 2 ? "Nova temporada" : "Novo episódio"; }

static int cwnSerie(const CatItem *ci) {
  return !strcmp(ci->tipo, "series") && ci->temporada > 0 && ci->episodio > 0;
}
static void cwnEpisodio(const CatItem *ci, int comNome, char *dst, size_t cap) {
  if (!cwnSerie(ci)) snprintf(dst, cap, "%s", i18n("Filme"));
  else if (comNome && ci->nomeEpisodio[0])
    snprintf(dst, cap, "S%d E%d  ·  %s", ci->temporada, ci->episodio, ci->nomeEpisodio);
  else snprintf(dst, cap, "S%d E%d", ci->temporada, ci->episodio);
}
// "51 min left · ends at 23:27", "Up next", "Airs Oct 21".
static void cwnTempo(const CatItem *ci, char *dst, size_t cap) {
  dst[0] = 0;
  if (ci->progresso <= 0) {
    char quando[32];
    if (cwo_e_futuro(ci->imdb) &&
        cwo_data_curta(cwo_estreia(ci->imdb), (long long)time(NULL) * 1000LL, ajustes_idioma(), 0,
                       quando, sizeof quando))
      snprintf(dst, cap, i18n("Estreia %s"), quando);
    else snprintf(dst, cap, "%s", i18n("A seguir"));
    return;
  }
  if (ci->restanteMin > 0) {
    int h = ci->restanteMin / 60, m = ci->restanteMin % 60;
    char resta[64], fim[64], hh[8];
    time_t t = time(NULL) + (time_t)ci->restanteMin * 60;
    struct tm lt;
    if (h && m) snprintf(resta, sizeof resta, i18n("%dh %dmin Restantes"), h, m);
    else if (h) snprintf(resta, sizeof resta, i18n("%dh Restantes"), h);
    else snprintf(resta, sizeof resta, i18n("%dmin Restantes"), m);
    localtime_r(&t, &lt);
    snprintf(hh, sizeof hh, "%02d:%02d", lt.tm_hour, lt.tm_min);
    snprintf(fim, sizeof fim, i18n("Termina às %s"), hh);
    snprintf(dst, cap, "%s  ·  %s", resta, fim);
    return;
  }
  snprintf(dst, cap, "%d%%", ci->progresso);
}

// The inside of the open card: three lines standing on the bar and the play button on the right.
static void cwnAberta(const CwCarta *k, GfxRect q, float textoW, float a) {
  char linha[288];
  const float d = CWN_PLAY, tx = q.x + CWN_MARGEM;
  const float base = q.y + q.h * (1.0f - CWN_BARRA) - 18.0f;
  float ty, t3h, cx, cy;
  TxtLinha t1, t2, t3;
  if (!k->ci || a <= 0.004f) return;
  t1 = txt_linha_corta(TXT_LOG_T34, k->ci->titulo, 255, 255, 255, 255, textoW);
  cwnEpisodio(k->ci, 1, linha, sizeof linha);
  // Casa (2026-12-15): episode line 24 px bold (was 21) and time line 24 px (was 19): read from the sofa.
  t2 = txt_linha_corta(TXT_W20_24B, linha, 255, 255, 255, 255, textoW);
  cwnTempo(k->ci, linha, sizeof linha);
  t3 = txt_linha_corta(TXT_HERO_META_G, linha, 255, 255, 255, 255, textoW);
  t3h = k->novo ? CWN_CHIP_H : t3.h;
  // Casa (2026-12-15): the title's logo in place of its written name (owner's request). The box is fixed
  // (CWN_LOGO_H whenever the title has a logo url), so nothing moves when the file arrives; until then, or
  // without a logo, the name fills the same box.
  const float logoW = fminf(textoW, CWN_LOGO_W);
  const float h1 = logotitulo_url(k->ci, logoW) ? CWN_LOGO_H : t1.h;
  ty = base - (h1 + t2.h + t3h + 12.0f);
  cx = q.x + q.w - CWN_MARGEM - CWN_PLAY * 0.5f; cy = base - CWN_PLAY * 0.5f;
  gfx_rect((GfxRect){ cx - d * 0.5f, cy - d * 0.5f, d, d }, 0, GFX_DISCO, 0, 0, 0, 0, 1, 1, 1, 0.95f * a);
  { float l = 26.0f * d / CWN_PLAY;
    gfx_rect((GfxRect){ cx - l * 0.5f + 2.0f, cy - l * 0.5f, l, l }, 0, GFX_PLAY, 0, 0, 0, 0,
             11 / 255.0f, 12 / 255.0f, 16 / 255.0f, a); }
  if (h1 == t1.h) txt_desenhar_alpha(t1, tx, ty, a);
  else logotitulo_desenhar(k->ci, k->ci->titulo, TXT_LOG_T34, tx, ty, logoW, h1, textoW, a);
  txt_desenhar_alpha(t2, tx, ty + h1 + 6.0f, 0.92f * a);
  ty += h1 + t2.h + 12.0f;
  if (k->novo) cwnChip(cwnNovoTexto(k->novo), tx, ty, a, textoW);
  else txt_desenhar_alpha(t3, tx, ty, 0.80f * a);
}
// What lies between the sharp picture and the text: only the foot of the picture melts into its blurred copy
// (in steps, too close to each other to be seen) and gets darker.
#define CWN_FUSAO 8
static void cwnPe(const CwCarta *k, GfxRect q, float raio, float a, float corte) {
  GLuint b;
  // A closed card asks for no blur; the shared cache has 16 places and the hero uses them too.
  if (a <= 0.004f) return;
  b = k->tex ? gfx_desfocado(k->tex, k->arte) : 0;
  if (b) {
    const float y0 = q.h * 0.44f, dy = q.h * 0.22f / CWN_FUSAO;
    for (int i = 1; i <= CWN_FUSAO; i++) {
      const float y = y0 + dy * (float)(i - 1), h = i == CWN_FUSAO ? q.h - y : dy;
      cwnRecorte(q.x, q.y + y, q.w, h, corte);
      cwnArte(k, b, q, raio, a * k->aArte * cwnPasso01((float)i / CWN_FUSAO) * 0.92f);
    }
    gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte);
  }
  gfx_veu_base(q, raio / q.h, 0.80f, 0.66f * a);
}

// Casa (2026-12-15): the ZOOM foot. The picture stays sharp: only one dark gradient from the bottom edge, a
// little taller and darker as the card opens (ab) so the three lines of the open card read on any picture.
// No blurred copy is asked for, so this shape also spares the shared blur cache and the frame.
static void cwnPeZoom(GfxRect q, float raio, float ab, float aA) {
  // Casa (2026-12-16): taller and a bit darker when closed, for the bigger logo (was 0.42 / 0.50).
  gfx_veu_base(q, raio / q.h, 0.60f + 0.06f * ab, 0.58f + 0.26f * aA);
}

static void cwnFechada(const CwCarta *k, int vis, GfxRect q, float raio, float a, float corte) {
  char linha[288];
  if (!k->ci || a <= 0.004f) return;
  if (vis == AJ_CW_VISUAL_PILULAS) {
    const float mini = 180.0f * q.h / 150.0f, tx = q.x + mini + 24.0f;
    // Casa (2026-12-15): the text width comes from the CLOSED height, not from q.h, which grows while the
    // card opens: measured on q.h, the cut ("...") moved at every frame and each cut was a new text texture.
    const float miniFechada = 180.0f * cwvMedida(CWV_H) / 150.0f;
    float tw = larguraDe(FILEIRA_CONTINUE) - miniFechada - 24.0f - 30.0f, ty;
    TxtLinha t2;
    char l1[256], l2[256];
    float h2, ye;
    cwnRecorte(q.x, q.y, fminf(mini, q.w), q.h, corte);
    cwnArte(k, k->texClara, (GfxRect){ q.x, q.y, mini + raio, q.h }, raio, a * k->aArte);
    cwnRecorte(q.x, q.y, q.w, q.h, corte);
    cwnEpisodio(k->ci, 1, linha, sizeof linha);
    t2 = txt_linha_corta(TXT_HERO_META_G, linha, 255, 255, 255, 255, tw);
    h2 = k->novo ? CWN_CHIP_H : t2.h;
    // Casa (2026-12-15): the block always reserves TWO title lines and is centred on that, so the episode line
    // stands at the same height on every card; a one-line title sits right on top of it (bottom-anchored).
    ty = q.y + (q.h - 2.0f * CWN_PIL_NOME_LEAD - 6.0f - h2) * 0.5f;
    ye = ty + 2.0f * CWN_PIL_NOME_LEAD + 6.0f;
    // Casa (2026-12-15): the title's LOGO in place of the written name on every shape, not only Zoom (owner:
    // "why are there no title logos on Continue watching?"). It fills the two-line box the name reserves, so
    // nothing below it moves; until the logo is decoded, or without one, the name stays as it was.
    if (cwnTemLogo(k->ci, fminf(tw, CWN_LOGO_LW)))
      logotitulo_desenhar(k->ci, "", TXT_V2_LN_B, tx, ty, fminf(tw, CWN_LOGO_LW), 2.0f * CWN_PIL_NOME_LEAD, 0.0f, a);
    else {
      nomeQuebra(TXT_V2_LN_B, k->ci->titulo, tw, l1, sizeof l1, l2, sizeof l2);
      nomeAbaixo(TXT_V2_LN_B, CWN_PIL_NOME_LEAD, k->ci->titulo, 255, 255, 255,
                 tx, ye - 6.0f - (l2[0] ? 2.0f : 1.0f) * CWN_PIL_NOME_LEAD, tw, 0, a);
    }
    if (k->novo) cwnChip(cwnNovoTexto(k->novo), tx, ye, a, tw);
    else txt_desenhar_alpha(t2, tx, ye, 0.78f * a);
    gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte);
  } else if (vis == AJ_CW_VISUAL_EPISODIO) {
    TxtLinha e;
    float ew;
    cwnRecorte(q.x, q.y, q.w, q.h, corte);
    cwnEpisodio(k->ci, 0, linha, sizeof linha);
    // Casa (2026-12-15): the "S1 E2" badge in 20 px bold (was 15) in a 32 px pill.
    e = txt_linha(TXT_G20B, linha, 255, 255, 255, 255);
    ew = e.w + 22.0f;
    gfx_cor((GfxRect){ q.x + 12.0f, q.y + 10.0f, ew, CWN_CHIP_H }, 10.0f / CWN_CHIP_H, 0, 0, 0, 0.60f * a);
    txt_desenhar_alpha(e, q.x + 23.0f, q.y + 10.0f + (CWN_CHIP_H - e.h) * 0.5f, a);
    if (k->novo) cwnChip(cwnNovoTexto(k->novo), q.x + 12.0f + ew + 8.0f, q.y + 10.0f, a,
                        larguraDe(FILEIRA_CONTINUE) - 12.0f - ew - 8.0f - 12.0f);
    gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte);
    // Casa (2026-12-15): the title's LOGO now sits ON the picture, bottom-left, standing on the progress bar over a
    // soft dark gradient, as on the Zoom card (owner: no names or logos UNDER the card). Fixed box
    // (CWN_LOGO_FW x CWN_LOGO_FH); the written name fills the same box until the logo arrives or when there is none.
    { const float tw = larguraDe(FILEIRA_CONTINUE) - 2.0f * 16.0f;
      // Casa (2026-12-16): bigger box (owner: logo still too small) and the logo STANDS on the bar: the box
      // height follows the logo's own aspect, so a thin wide logo does not float in the middle of the picture.
      const float lw = fminf(tw, CWN_LOGO_EW), base = q.y + q.h * (1.0f - CWN_BARRA) - 8.0f;
      const char *lu = logotitulo_url(k->ci, lw);
      const float asp = lu && tex_obter_logo_larg_qualquer(lu, lw) ? tex_aspecto(lu) : 0.0f;
      const float bh = asp > 0.01f ? fminf(CWN_LOGO_EH, lw / asp) : 40.0f;
      gfx_veu_base(q, raio / q.h, 0.62f, 0.70f * a);
      cwnRecorte(q.x, q.y, q.w, q.h, corte);
      logotitulo_desenhar(k->ci, k->ci->titulo, TXT_W20_24B, q.x + 16.0f, base - bh, lw, bh, tw, a);
      gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte); }
  } else if (vis == AJ_CW_VISUAL_ZOOM) {
    // Casa (2026-12-15): the closed zoom card only says WHICH title it is (an episode still alone is often not
    // recognisable), on the gradient, standing on the bar. The width comes from the CLOSED card, never q.w, so
    // the cut does not change (and no new text texture is made) while the card grows and this fades out.
    const float tw = larguraDe(FILEIRA_CONTINUE) - 2.0f * 16.0f;
    // Casa (2026-12-15): the title's LOGO instead of the written name (owner's request, seen on the TV), in a
    // FIXED box (CWN_LOGO_FW x CWN_LOGO_FH, aspect kept) standing on the bar. Until the logo arrives, or when
    // the title has none, the name is drawn left-aligned in the SAME box (logotitulo_desenhar), so the swap moves
    // nothing and has no fade. The box never reaches the "New episode" chip, which sits at the top-left.
    // Casa (2026-12-16): bigger box (owner: logos still small on Zoom too), standing on the bar like Episode.
    const float lw = fminf(tw, CWN_LOGO_ZW), base = q.y + q.h * (1.0f - CWN_BARRA) - 8.0f;
    const char *lu = logotitulo_url(k->ci, lw);
    const float asp = lu && tex_obter_logo_larg_qualquer(lu, lw) ? tex_aspecto(lu) : 0.0f;
    const float bh = asp > 0.01f ? fminf(CWN_LOGO_ZH, lw / asp) : 40.0f;
    cwnRecorte(q.x, q.y, q.w, q.h, corte);
    // Casa (2026-12-15): the written fallback in 24 px bold (was 20), same box.
    logotitulo_desenhar(k->ci, k->ci->titulo, TXT_W20_24B, q.x + 16.0f, base - bh, lw, bh, tw, a);
    if (k->novo) cwnChip(cwnNovoTexto(k->novo), q.x + 12.0f, q.y + 10.0f, a, larguraDe(FILEIRA_CONTINUE) - 24.0f);
    gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte);
  } else if (k->novo) cwnChip(cwnNovoTexto(k->novo), q.x + 10.0f, q.y + q.h - CWN_CHIP_H - 10.0f, a,
                           larguraDe(FILEIRA_CONTINUE) - 20.0f);
}

static void cwnPublicar(const CwCarta *k, GfxRect q) {
  const CatItem *ci = cat_item_exato(k->idx);
  itemFoco.indice = k->idx;
  itemFoco.rect   = q;
  itemFoco.arte   = k->arte;
  itemFoco.titulo = ci ? ci->titulo : NULL;
  itemFoco.genero = ci ? ci->genero : NULL;
  itemFoco.meta   = ci ? ci->meta : NULL;
  publicarItemFoco();
}
static float cwnEntra(int r, float ordem, Uint32 agora) {
  if (!filEntraEm[r]) return 1.0f;
  if (ordem < 0.0f) ordem = 0.0f;
  if (ordem > NV_ENTRA_MAX_COL) ordem = NV_ENTRA_MAX_COL;
  return revela_entra(filEntraEm[r], ordem * NV_ENTRA_PASSO_MS, agora);
}
static int cwnPedido(float x, float w, float vel) {
  if (x + w >= 0.0f && x <= NV_TELA_W) return 0;
  return (vel > 0.0f && x > NV_TELA_W) || (vel < 0.0f && x < 0.0f) ? 3 : 2;
}

static GfxRect cwnEncolhe(GfxRect q, float k) {
  return (GfxRect){ q.x + q.w * (1.0f - k) * 0.5f, q.y + q.h * (1.0f - k) * 0.5f, q.w * k, q.h * k };
}
static void desenhaContinuaNuv(int r, float cardY, float corte, float grupoFil, Uint32 agora) {
  static CwCarta k;   // one at a time: each card is loaded, drawn and forgotten
  const int vis = ajustes_cw_visual(), n = fileiras[r].n;
  const float passo = passoFil(r), lw = larguraFil(r), H = alturaAbertaCw(r);
  const float esc = lw / larguraDe(FILEIRA_CONTINUE);   // the row's own size (Compact/Large)
  const float W = cwvMedida(CWV_AW) * esc, hc = cwvMedida(CWV_H) * esc;
  const float raioF = cwvMedida(CWV_RAIO) * esc, raioA = cwvMedida(CWV_ARAIO) * esc;
  const int naFila = !focoHero && foco.fileira == r;
  // The card gives way under the finger as a block, by two thirds of what the posters do: it is a big one.
  const float dip = naFila ? 1.0f - (1.0f - okEscala()) * 0.66f : 1.0f;
  const float textoW = W - CWN_MARGEM * 2.0f - CWN_PLAY - 20.0f;
  if (n < 1 || passo <= 0.0f) return;
  tex_grade_movendo(fabsf(velX[r]) > 120.0f);
  tex_grade_velocidade(velX[r] / passo);

  if (vis != AJ_CW_VISUAL_PAINEL) {
    float soma = 0.0f;
    for (int c = 0; c < n; c++) {
      const float ab = anim_clamp(cwZoom[r][c], 0.0f, 1.0f);
      float x = homeFileiraX(r, c) + soma, w = lw + (W - lw) * ab, h = hc + (H - hc) * ab;
      const float raio = raioF + (raioA - raioF) * ab;
      const int emFoco = naFila && foco.coluna == c;
      float entra, aF, aA;
      GfxRect q;
      soma += (W - lw) * ab;
      if (x > NV_TELA_W + lw * 1.5f) break;
      if (x + w < -lw * 1.5f && !emFoco) continue;
      tex_pedido_fora(emFoco ? 0 : cwnPedido(x, w, velX[r]));
      entra = cwnEntra(r, (float)c - scrollX[r] / passo, agora);
      gfx_opacidade_grupo = grupoFil * entra;
      q = (GfxRect){ x, cardY + (1.0f - entra) * NV_ENTRA_DY, w, h };
      cwnCarregar(&k, r, c, agora);
      alvoCard(q.x, q.y, q.w, q.h, r, c);
      if (emFoco) cwnPublicar(&k, q);
      // The blurred copies of the cards one key away are made while nothing moves.
      // Casa (2026-12-15): not for Zoom, which never draws them.
      if (vis != AJ_CW_VISUAL_ZOOM && naFila && k.tex && abs(c - foco.coluna) <= 1) (void)gfx_desfocado(k.tex, k.arte);
      if (x + w < 0.0f || x > NV_TELA_W) continue;
      if (emFoco && dip < 0.9995f) gfx_transformar(q.x + q.w * 0.5f, q.y + q.h * 0.5f, dip, 0.0f, 0.0f);
      aF = 1.0f - cwnPasso01(ab / 0.55f);
      aA = cwnPasso01((ab - 0.20f) / 0.60f);
      if (vis == AJ_CW_VISUAL_PILULAS) {
        if (aA < 0.999f) {
          gfx_cor(q, raio / q.h, 1, 1, 1, 0.06f * (1.0f - aA));
          gfx_anel(q, raio / q.h, 1.5f, 1, 1, 1, 0.16f * (1.0f - aA));
        }
        if (aA > 0.004f) {
          gfx_cor(q, raio / q.h, 0.11f, 0.115f, 0.13f, aA);
          cwnArte(&k, k.texClara, q, raio, aA * k.aArte);
        }
      } else {
        if (k.aArte < 0.999f)
          gfx_cor(q, raio / q.h, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, 1.0f);
        cwnArte(&k, k.texClara, q, raio, k.aArte);
      }
      if (vis == AJ_CW_VISUAL_ZOOM) cwnPeZoom(q, raio, ab, aA);   // Casa (2026-12-15): sharp picture, gradient only
      else cwnPe(&k, q, raio, aA, corte);
      cwnFechada(&k, vis, q, raio, aF, corte);
      cwnProgresso(q, raio, k.prog, 1.0f, corte);
      veuFileira(r, q, raio / q.h);   // Casa (2026-12-17): row without the focus at 70% (home.c)
      if (aA > 0.004f) {
        cwnRecorte(q.x, q.y, q.w, q.h, corte);
        cwnAberta(&k, q, textoW, aA);
        gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte);
      }
      { const int pil = vis == AJ_CW_VISUAL_PILULAS;
        const float an = animFoco[r][c];
        if (an > 0.01f)
          gfx_anel_fora(q, raio / q.h, pil ? 4.0f : 5.0f, pil ? 3.0f : 4.0f, 1, 1, 1, (pil ? 0.90f : 1.0f) * an); }
      if (emFoco && gfx_transformado()) { gfx_sem_transformar(); gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte); }
      if (emFoco && cliqueNoCard(r, c)) desenhaClique(cwnEncolhe(q, dip), raio * dip, corte);
      if (emFoco && pressaoNoCard(r, c)) desenhaAnelPressao(cwnEncolhe(q, dip), raio * dip, corte);
    }
  } else {
    // PANEL. `p` is the title in the panel, with a fraction while it travels.
    const float p = anim_clamp(scrollX[r] / passo, 0.0f, (float)(n - 1));
    const float ab = anim_clamp(animFocoFil[r], 0.0f, 1.0f), x0 = homeConteudoX() + bordaX(r);
    const float pw = lw + (W - lw) * ab, ph = hc + (H - hc) * ab, raio = raioF + (raioA - raioF) * ab;
    const float entra0 = cwnEntra(r, 0.0f, agora);
    const GfxRect painel = { x0, cardY + (H - ph) * 0.5f + (1.0f - entra0) * NV_ENTRA_DY, pw, ph };
    const float aA = cwnPasso01((ab - 0.25f) / 0.65f), folga = passo - lw + 2.0f * ab;
    int c0 = (int)p;
    // The titles still to come, first: the next one slides in under the panel.
    for (int c = c0 + 1; c < n; c++) {
      const float d = (float)c - p, x = x0 + pw + folga + (d - 1.0f) * passo;
      float entra;
      GfxRect q;
      if (x > NV_TELA_W + passo * 2.0f) break;
      tex_pedido_fora(cwnPedido(x, lw, velX[r]));
      entra = cwnEntra(r, d, agora);
      gfx_opacidade_grupo = grupoFil * entra;
      q = (GfxRect){ x, cardY + (H - hc) * 0.5f + (1.0f - entra) * NV_ENTRA_DY, lw, hc };
      cwnCarregar(&k, r, c, agora);
      alvoCard(q.x, q.y, q.w, q.h, r, c);
      if (naFila && k.tex && c - foco.coluna == 1) (void)gfx_desfocado(k.tex, k.arte);
      if (x > NV_TELA_W) continue;
      if (k.aArte < 0.999f)
        gfx_cor(q, raioF / q.h, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, 1.0f);
      cwnArte(&k, k.texClara, q, raioF, k.aArte);
      cwnProgresso(q, raioF, k.prog, 1.0f, corte);
      cwnFechada(&k, vis, q, raioF, 1.0f, corte);
    }
    gfx_opacidade_grupo = grupoFil * entra0;
    tex_pedido_fora(0);
    if (dip < 0.9995f) gfx_transformar(painel.x + pw * 0.5f, painel.y + ph * 0.5f, dip, 0.0f, 0.0f);
    gfx_cor(painel, raio / ph, 0.075f, 0.078f, 0.09f, 1.0f);
    for (int c = c0; c <= c0 + 1 && c < n; c++) {
      const float d = (float)c - p, aq = cwnPasso01(1.0f - fabsf(d));
      const GfxRect cont = { x0 + d * pw, painel.y, pw, ph };
      if (aq <= 0.0f) continue;
      cwnCarregar(&k, r, c, agora);
      // The ground melts from one picture to the other in place; what is written travels.
      cwnArte(&k, k.texClara, painel, raio, (c > c0 ? aq : 1.0f) * k.aArte);
      cwnPe(&k, painel, raio, aA * (c > c0 ? aq : 1.0f), corte);
      cwnProgresso(painel, raio, k.prog, aq, corte);
      if (aA < 0.999f) cwnFechada(&k, vis, painel, raio, (1.0f - aA) * aq, corte);
      if (aA > 0.004f) {
        cwnRecorte(painel.x, painel.y, painel.w, painel.h, corte);
        cwnAberta(&k, cont, textoW, aA);
        gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte);
      }
    }
    if (naFila && foco.coluna < n) {
      cwnCarregar(&k, r, foco.coluna, agora);
      alvoCard(painel.x, painel.y, painel.w, painel.h, r, foco.coluna);
      cwnPublicar(&k, painel);
      if (foco.coluna > 0) {   // and the one on the way back
        const char *u = arte_por_identidade(fileiraItemIndice(&fileiras[r], foco.coluna - 1), 3);
        GLuint t = u ? tex_obter_larg(u, CWN_ARTE_W * gfx_poster_k()) : 0;
        if (t) (void)gfx_desfocado(t, u);
      }
    }
    if (animFocoFil[r] > 0.01f) gfx_anel_fora(painel, raio / ph, 5.0f, 4.0f, 1, 1, 1, ab);
    if (gfx_transformado()) { gfx_sem_transformar(); gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte); }
    if (naFila && cliqueNoCard(r, foco.coluna)) desenhaClique(cwnEncolhe(painel, dip), raio * dip, corte);
    if (naFila && pressaoNoCard(r, foco.coluna)) desenhaAnelPressao(cwnEncolhe(painel, dip), raio * dip, corte);
  }
  gfx_opacidade_grupo = grupoFil;
  tex_pedido_fora(0);
  if (tPrimeiraFileiraPintada < 0 && !focoHero) {
    tPrimeiraFileiraPintada = (int)agora;
    marco("primeira fileira pintada");
  }
}
