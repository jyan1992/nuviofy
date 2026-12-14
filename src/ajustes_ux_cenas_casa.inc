// Casa (13/12/2026): option previews of Nuviofy. These rows used to show a play
// button or their own icon, which explains nothing. Two rules for every scene:
// it shows what the CHOSEN value does, and no drawn piece changes size by
// itself (only light, position and progress move).
static float cnK(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static void cnTextoC(const char *t, float px, int forte, float cx, float y, float a) {
  ajcTexto(t, px, forte, cx - ajcLargura(t, px, forte) * 0.5f, y, a);
}
// The chosen value in words, always in the same corner.
static void cnValor(int op) { ajcSelo(textoValor(op), 28, 24, 15, 1, 1); }

// Picture and sound on the same time line: the distance between the two lit
// pieces is the offset, and the line passes over them one after the other.
static void cnAudioOffset(void) {
  int ms = ajustes_audio_offset_ms(), i;
  float d = cnK(fabsf((float)ms) / 1000.0f) * 170.0f * (ms < 0 ? -1.0f : 1.0f), f = ajc_fase(3.6f), px = 100 + 500 * f;
  char b[24];
  ajc_icone("aj_film", 56, 122, 34, 0.9f);
  ajc_icone("aj_volume-2", 56, 222, 34, 0.9f);
  ajc_neutro(96, 92, 508, 60, 12, 0.8f);
  ajc_neutro(96, 192, 508, 60, 12, 0.8f);
  for (i = 0; i < 9; i++) ajc_cartaz(102 + i * 56, 98, 50, 48, i, i == 4 ? 1.0f : 0.35f);
  for (i = 0; i < 49; i++) {
    float h = 8 + 10 * fabsf(sinf(i * 1.7f));
    ajc_ret(104 + i * 10.1f, 222 - h * 0.5f, 4, h, 2, 1, 1, 1, 0.28f);
  }
  ajc_foco(326, 98, 50, 48, 8, 1);
  ajc_acento_ret(351 + d - 5, 198, 10, 48, 5, 1);
  ajc_ret(350, 152, 2, 106, 1, 1, 1, 1, 0.30f);
  if (ms) ajc_acento_ret(d > 0 ? 351 : 351 + d, 262, fabsf(d), 3, 1.5f, 0.8f);
  ajc_ret(px, 84, 2, 176, 1, 1, 1, 1, 0.75f);
  snprintf(b, sizeof b, "%+d ms", ms);
  cnTextoC(ms ? b : "0 ms", 26, 1, 351, 282, 1);
}
static void cnFonte(void) {   // the interface itself already uses the chosen typeface
  ajcTexto("Aa", 120, 1, 44, 70, 1);
  ajcTexto(textoValor(AJ_FONTE_UI), 18, 1, 48, 238, 0.95f);
  ajc_painel(290, 60, 310, 220, 18, 1);
  ajcTexto("ABCDEFGHIJKLM", 20, 1, 312, 84, 0.95f);
  ajcTexto("nopqrstuvwxyz", 20, 0, 312, 124, 0.8f);
  ajcTexto("0123456789", 20, 0, 312, 164, 0.8f);
  ajcTexto("à è ì ò ù é ç ñ", 20, 0, 312, 204, 0.8f);
}
static void cnIdioma(void) {   // the menu with its real words
  static const char *const T[5] = { "Início", "Buscar", "Descobrir", "Biblioteca", "Ajustes" };
  static const char *const I[5] = { "aj_house", "aj_search", "aj_compass", "aj_library", "aj_settings-2" };
  int i, f = ajc_passo(1.6f, 5);
  ajc_tv(60, 40, 520, 290, 1);
  ajc_ret(66, 46, 508, 278, 10, 0.08f, 0.085f, 0.1f, 1);
  ajc_painel(80, 60, 214, 250, 14, 1);
  for (i = 0; i < 5; i++) {
    float y = 72 + i * 46;
    if (i == f) ajc_ret(88, y, 198, 40, 12, 1, 1, 1, 0.14f * ajc_passo_t(1.6f));
    ajc_icone(I[i], 110, y + 20, 18, i == f ? 1 : 0.6f);
    ajcTexto(i18n(T[i]), 15, i == f, 130, y + 10, i == f ? 1 : 0.65f);
  }
  ajc_icone("aj_languages", 434, 112, 46, 0.9f);
  cnTextoC(textoValor(AJ_IDIOMA), 18, 1, 434, 152, 1);
  ajc_cartaz(324, 200, 106, 100, 2, 1);
  ajc_barras(446, 212, 110, 5, 1);
}
// The loading screen: the five rows that shape it share one drawing, and each
// one also outlines the piece it decides.
static void cnAbertura(int op) {
  int det = ajustes_abertura_detalhada(), canto = ajustes_abertura_estilo(), fundo = ajustes_abertura_fundo(), anim = ajustes_abertura_anim();
  float f = ajc_fase(3.2f), o = ajc_onda(2.4f), cx = canto && !det ? 130 : det ? 190 : 320, cy = canto && !det ? 262 : 150;
  int i;
  ajc_ret(0, 0, 640, 360, 0, 0.02f, 0.02f, 0.03f, 1);
  if (fundo) {
    ajc_cartaz(0, 0, 640, 360, 1, fundo == 2 ? 0.45f : 0.9f);
    if (fundo == 2) { ajc_luz(0, 0, 640, 360, 0, 180, 120, 300, 0.9f, 0.55f, 0.35f, 0.20f); ajc_luz(0, 0, 640, 360, 0, 500, 260, 300, 0.3f, 0.5f, 0.9f, 0.20f); }
    else ajc_ret(0, 0, 640, 360, 0, 0, 0, 0, 0.35f);
  }
  ajc_ret(cx - 80, cy - 20, 160, 34, 8, 1, 1, 1, 0.92f);                       // the title's logo
  if (anim != 2) { ajc_anel(cx, cy + 60, 20, f, 1); ajc_anel(cx, cy + 60, 12, 1 - f, 0.6f); }   // Plasma rings
  if (anim != 1) {                                                             // light running along the edge
    float p = f * 2000.0f, x, y;
    if (p < 640) { x = p; y = 0; } else if (p < 1000) { x = 640; y = p - 640; } else if (p < 1640) { x = 1640 - p; y = 360; } else { x = 0; y = 2000 - p; }
    { float r, g, b; ajc_acento(&r, &g, &b); ajc_luz(0, 0, 640, 360, 0, x, y, 100, r, g, b, 0.6f); }
  }
  if (det) {                                                                   // Detailed: the steps on the right
    ajc_vidro(350, 70, 250, 190, 16, 1);
    for (i = 0; i < 4; i++) {
      int ok = f * 5 > i + 1;
      ajc_icone(ok ? "aj_check" : "aj_circle-dot", 378, 100 + i * 42, 18, ok ? 1 : 0.45f);
      ajc_barra(400, 96 + i * 42, 170 - i * 18, ok ? 0.8f : 0.35f);
    }
  }
  if (ajustes_abertura_addon()) ajcSelo("Add-on 1", canto && !det ? 230 : cx - 46, canto && !det ? cy + 46 : cy + 96, 13, op == AJ_ABERTURA_ADDON ? 1 : 0, 1);
  if (op == AJ_ABERTURA_ESTILO) ajc_marca(cx - 92, cy - 32, 184, 124, 16, 0.4f + 0.6f * o);
  if (op == AJ_ABERTURA_ADDON) ajcChaveCanto(ajcLig(op)); else cnValor(op);
}
static void cnBotoes(void) {   // player buttons: big icons with every name, or small discs
  static const char *const I[5] = { "aj_list-video", "aj_layers", "aj_captions", "aj_volume-2", "aj_gauge" };
  static const char *const T[5] = { "Episódios", "Fontes", "Legendas", "Áudio", "Velocidade" };
  int i, f = ajc_passo(1.6f, 5), cl = ajustes_plr_estilo() != PLR_ESTILO_NETFLIX;
  ajc_video(0, 0, 640, 360, 0, 1);
  ajc_veu(0, 160, 640, 200, 0, 0.9f);
  ajc_barra(40, 208, 150, 0.8f);
  ajc_progresso(40, 232, 560, 0.4f, 1);
  for (i = 0; i < 5; i++) {
    float cx = cl ? 62 + i * 54 : 86 + i * 117, t = i == f ? ajc_passo_t(1.6f) : 0;
    if (cl) {
      ajc_bolinha(cx, 286, 42, 1, 1, 1, i == f ? 0.95f : 0.14f);
      if (i == f) ajc_icone_tinta(I[i], cx, 286, 20, 1); else ajc_icone(I[i], cx, 286, 20, 0.85f);
      if (i == f) cnTextoC(i18n(T[i]), 13, 1, cx < 80 ? 80 : cx, 316, t);
    } else {
      ajc_icone(I[i], cx, 280, 36, i == f ? 1 : 0.6f);
      cnTextoC(i18n(T[i]), 13, i == f, cx, 310, i == f ? 1 : 0.6f);
    }
  }
  cnValor(AJ_PLR_ESTILO);
}
static void cnEpisodios(void) {   // the episode cards in the chosen size (moves only when it changes)
  float w = 116 + 42 * ajcValor(AJ_EP_TAMANHO), h = w * 0.5625f, y = 96;
  int i;
  ajc_barra(36, 70, 120, 0.8f);
  for (i = 0; i < 6; i++) {
    float x = 36 + i * (w + 16);
    ajc_cartaz(x, y, w, h, i, 1);
    ajc_barra(x, y + h + 12, w * 0.7f, 0.75f);
    ajc_barras(x, y + h + 28, w, 3, 0.8f);
    if (i == 0) ajc_foco(x, y, w, h, 10, 1);
  }
  cnValor(AJ_EP_TAMANHO);
}
static void cnEspacoTitulo(void) {   // title page: the gap between the rows
  float g = 16 + 17 * ajcValor(AJ_DET_ESPACO), y = 66;
  int i, j;
  for (i = 0; i < 4; i++) {
    ajc_barra(36, y, 90 + i * 14, 0.7f);
    for (j = 0; j < 6; j++) ajc_cartaz(36 + j * 100, y + 14, 88, 46, i * 2 + j, i == 1 ? 1 : 0.75f);
    if (i < 3) ajc_acento_ret(36, y + 62, 588, g - 4, 3, 0.10f);
    y += 60 + g;
  }
  cnValor(AJ_DET_ESPACO);
}
static void cnCwMinimo(void) {   // the title enters the row only past the mark
  float lim = ajustes_cw_minimo() / 100.0f, p = ajc_fase(6.0f) * 0.30f, k = cnK((p - lim) * 40.0f);
  char b[16];
  ajc_video(40, 70, 250, 141, 12, 1);
  ajc_play(165, 140, 40, 0.8f);
  ajc_progresso(40, 236, 250, p, 1);
  ajc_acento_ret(40 + 250 * lim - 1, 226, 3, 26, 1.5f, 1);
  snprintf(b, sizeof b, "%d%%", ajustes_cw_minimo());
  ajcTexto(b, 16, 1, 40 + 250 * lim + 6, 254, 1);
  ajc_icone("aj_chevron-right", 322, 140, 28, 0.3f + 0.7f * k);
  ajcTexto(i18n("Continuar assistindo"), 14, 1, 352, 74, 0.9f);
  ajc_neutro(352, 100, 124, 111, 12, 0.6f);
  ajc_cartaz(352, 100, 124, 111, 1, k);
  ajc_cartaz(488, 100, 124, 111, 3, 0.55f);
  if (k > 0.01f) { ajc_progresso(362, 196, 104, p, k); ajc_foco(352, 100, 124, 111, 12, k); }
}
static void cnManterPrazo(void) {   // the small video waits in the corner while the ring runs out
  float f = ajc_fase(5.0f);
  int sem = valor[AJ_MANTER_PRAZO] == 4;
  float vivo = sem ? 1 : 1 - cnK((f - 0.86f) * 10);
  AjcHome o = ajcHomePadrao();
  o.focoAnda = -1;
  ajcHome(&o);
  ajc_video(420, 220, 192, 108, 12, vivo);
  ajc_foco(420, 220, 192, 108, 12, vivo * 0.8f);
  ajc_ret(30, 222, 250, 104, 18, 0.07f, 0.075f, 0.09f, 0.94f);
  if (!sem) ajc_anel(80, 274, 30, 1 - cnK(f / 0.86f), 1); else ajc_anel(80, 274, 30, 1, 1);
  ajc_icone("aj_clock", 80, 274, 22, 0.9f);
  ajcTexto(textoValor(AJ_MANTER_PRAZO), 20, 1, 126, 262, 1);
}
static void cnFalha(int op) {   // one that does not answer: the next one is asked
  float f = ajc_fase(4.2f), k = ajcLig(op), cai = cnK((f - 0.25f) * 6), pula = k * cnK((f - 0.45f) * 5), ok = k * cnK((f - 0.72f) * 6);
  const char *ic = op == AJ_FALHA_ADDONS ? "aj_puzzle" : "aj_server";
  int i;
  for (i = 0; i < 3; i++) {
    float x = 46 + i * 196;
    ajc_neutro(x, 100, 156, 120, 18, 1);
    if (i == 0) ajc_ret(x, 100, 156, 120, 18, 0.85f, 0.25f, 0.22f, 0.45f * cai);
    ajc_icone(ic, x + 78, 160, 48, i == 0 ? 1 - 0.6f * cai : 0.9f);
    if (i < 2) ajc_icone("aj_chevron-right", x + 176, 160, 26, i == 0 ? 0.25f + 0.75f * pula : 0.25f);
  }
  ajc_icone("aj_x", 46 + 136, 120, 20, cai);
  ajc_foco(46 + 196 * anim_suave(pula), 100, 156, 120, 18, 1);
  ajc_ladrilho("aj_check", 242 + 136, 120, 26, 1, ok);
  ajc_icone("aj_play", 320, 264, 30, ok);
  if (k < 0.5f) ajc_icone("aj_triangle-alert", 124, 264, 30, cai);
  ajcChaveCanto(k);
}
static void cnMural(int op) {   // mosaic tiles, with or without their names
  static const float R[7][4] = { { 24, 24, 240, 150 }, { 276, 24, 160, 150 }, { 448, 24, 168, 150 }, { 24, 186, 150, 150 }, { 186, 186, 180, 150 }, { 378, 186, 112, 150 }, { 502, 186, 114, 150 } };
  float k = ajcLig(op);
  int i, f = ajc_passo(1.6f, 5);
  for (i = 0; i < 7; i++) {
    ajc_cartaz(R[i][0], R[i][1], R[i][2], R[i][3], i, 1);
    ajc_veu(R[i][0], R[i][1] + 70, R[i][2], R[i][3] - 70, 0, 0.8f * k);
    ajc_ret(R[i][0] + 12, R[i][1] + 122, R[i][2] * 0.6f, 12, 4, 1, 1, 1, 0.9f * k);
    if (i == f) ajc_foco(R[i][0], R[i][1], R[i][2], R[i][3], 10, ajc_passo_t(1.6f));
  }
  ajcChaveCanto(k);
}
static void cnMenuCartaz(int op) {   // hold OK: the menu with the rich card, or the list alone
  float k = ajcLig(op);
  int i, f = ajc_passo(1.5f, 4);
  AjcHome o = ajcHomePadrao();
  o.focoAnda = -1;
  ajcHome(&o);
  ajc_ret(0, 0, 640, 360, 0, 0, 0, 0, 0.60f);
  ajc_cartaz(60, 40, 180, 270, 1, k);
  ajc_ret(258, 58, 120, 24, 6, 1, 1, 1, 0.9f * k);
  ajcSelo("IMDb 8.4", 258, 94, 12, 0, k);
  ajc_barras(258, 130, 130, 5, k);
  ajc_vidro(410, 60, 200, 230, 18, 1);
  for (i = 0; i < 4; i++) {
    if (i == f) ajc_ret(420, 74 + i * 52, 180, 44, 12, 1, 1, 1, 0.16f * ajc_passo_t(1.5f));
    ajc_icone(i == 0 ? "aj_play" : i == 1 ? "aj_plus" : i == 2 ? "aj_check" : "aj_info", 444, 96 + i * 52, 18, 0.9f);
    ajc_barra(466, 93 + i * 52, 100 - i * 10, i == f ? 0.95f : 0.55f);
  }
  ajcChaveCanto(k);
}
static void cnEscala(void) {   // text and components at the chosen scale, inside a still TV
  static const float E[6] = { 0.85f, 0.90f, 1.0f, 1.1f, 1.2f, 1.3f };
  int v = valor[AJ_ESCALA_TEXTO], i;
  float e = E[v >= 0 && v < 6 ? v : 0];
  ajcHTela(60, 34, 520, 290, 1);
  ajcTexto("The Diplomat", 34 * e, 1, 92, 64, 1);
  ajcTexto(i18n("Continuar assistindo"), 17 * e, 1, 92, 134, 0.85f);
  for (i = 0; i < 4; i++) ajc_cartaz(92 + i * 112, 170, 100, 60, i, 1);
  ajc_acento_ret(92, 256, ajcLargura(i18n("Reproduzir"), 13 * e, 1) + 36 * e, 40 * e, 20 * e, 1);
  ajcTextoTinta(i18n("Reproduzir"), 13 * e, 1, 92 + 18 * e, 256 + 11 * e, 1);
  ajcSelo(textoValor(AJ_ESCALA_TEXTO), 500, 52, 15, 1, 1);
}
static void cnInfantil(int op) {
  float k = ajcLig(op);
  int i;
  for (i = 0; i < 3; i++) {
    float cx = 130 + i * 190, a = i == 1 ? 1 : 0.4f;
    ajc_bolinha(cx, 150, 110, 0.30f + 0.18f * i, 0.45f, 0.70f - 0.15f * i, a);
    ajc_icone("aj_user-round", cx, 150, 56, a);
    ajc_barra(cx - 40, 224, 80, 0.7f * a);
  }
  ajc_foco(320 - 62, 150 - 62, 124, 124, 62, 1);
  ajc_ladrilho("aj_shield-check", 364, 106, 40, 1, k);
  ajc_icone("aj_users", 250, 290, 26, 0.9f);
  ajc_icone("aj_message-square", 390, 290, 26, 0.9f);
  ajc_icone("aj_shield-check", 278, 290, 18, k);          // rooms: known people only
  ajc_ret(374, 288.5f, 32, 3, 1.5f, 0.95f, 0.35f, 0.3f, k);   // chat: off
  ajcChaveCanto(k);
}
static void cnPlayerExterno(int op) {   // where the video opens
  int v = valor[op] - (op == AJ_PLAYER_ANIME ? 1 : 0), perg = v == 2, fora = v == 1 || v > 2;
  int lado = perg ? ajc_passo(1.8f, 2) : fora;
  float f = ajc_fase(2.4f);
  ajc_cartaz(40, 105, 100, 150, op == AJ_PLAYER_ANIME ? 5 : 1, 1);
  ajc_play(90, 180, 40, 1);
  ajc_icone("aj_chevron-right", 196, 180, 26, 0.5f);
  ajc_bolinha(156 + 80 * f, 180, 8, 1, 1, 1, 1 - f);
  ajc_neutro(260, 60, 150, 110, 18, 1);
  ajc_ladrilho("aj_play", 335, 104, 48, 1, lado ? 0.4f : 1);
  cnTextoC("Nuviofy", 14, 1, 335, 140, lado ? 0.45f : 1);
  ajc_neutro(260, 190, 150, 110, 18, 1);
  ajc_ladrilho("aj_monitor-play", 335, 234, 48, 0, lado ? 1 : 0.4f);
  cnTextoC("VLC, MX", 14, 1, 335, 270, lado ? 1 : 0.45f);
  ajc_foco(260, lado ? 190 : 60, 150, 110, 18, 1);
  ajc_tv(450, 110, 160, 90, 1);
  ajc_video(454, 114, 152, 82, 6, 1);
  if (perg) cnTextoC("?", 44, 1, 530, 130, 1);
  else ajc_icone(lado ? "aj_unlink" : "aj_cloud", 530, 238, 26, 0.85f);   // outside, the progress is not synced
  cnTextoC(textoValor(op), 13, 1, 530, 264, 0.9f);
}
// Casa (2026-12-14): a ball crossing the TV. Off, it advances in the uneven 3:2 steps of a 24 fps film on a
// 60 Hz screen; on, it glides.
static void cnTaxaFilme(int op) {
  float k = ajcLig(op), f = ajc_fase(3.2f), t = f * 6, fr = t - (int)t;
  float q = ((int)t + (fr < 0.6f ? 0 : 0.6f)) / 6;
  float x = 90 + 460 * (q + (f - q) * k);
  ajc_neutro(50, 110, 540, 120, 18, 1);
  ajc_icone("aj_tv-minimal-play", 96, 170, 40, 0.5f);
  ajc_bolinha(x, 170, 13, 1, 1, 1, 0.95f);
}
static void cnTunel(int op) {   // audio and video straight to the hardware, without stopping in the app
  float k = ajcLig(op), f = ajc_fase(2.6f);
  static const char *const I[3] = { "aj_download", "aj_play", "aj_tv-minimal-play" };
  int i;
  for (i = 0; i < 3; i++) {
    float a = i == 1 ? 1 - 0.7f * k : 1;
    ajc_neutro(50 + i * 205, 120, 130, 100, 18, a);
    ajc_icone(I[i], 115 + i * 205, 170, 44, a);
  }
  for (i = 0; i < 2; i++) {   // picture and sound together
    float x = 180 + 280 * f, y0 = 160 + i * 20, y = y0 - k * (70 + i * 16) * sinf(3.1416f * f);
    ajc_bolinha(x, y, 11, 1, i ? 0.75f : 1, i ? 0.3f : 1, 0.95f * (k < 0.5f && x > 250 && x < 390 ? 0.35f : 1));
  }
  ajc_icone("aj_film", 290, 268, 24, 0.9f);
  ajc_icone("aj_link", 320, 268, 20, 0.3f + 0.7f * k);
  ajc_icone("aj_volume-2", 350, 268, 24, 0.9f);
  ajcChaveCanto(k);
}
static void cnAmpliar(int op) {   // the same edge before and after the upscaler
  static const int G[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
  int i, j, n = ajustes_ampliacao_nitidez();
  float borda = op == AJ_AMPLIACAO_NITIDEZ ? 0.25f + 0.1875f * n : 0.7f;
  ajc_neutro(40, 76, 250, 210, 16, 1);
  ajc_neutro(350, 76, 250, 210, 16, 1);
  for (i = 0; i < 8; i++) for (j = 0; j < G[i]; j++)          // big pixels: the stair
    ajc_ret(57 + j * 27, 92 + i * 22, 27, 22.6f, 0, 0.55f, 0.62f, 0.75f, 1);
  for (i = 0; i < 88; i++) {                                   // after: a clean diagonal
    float w = 27 + i * 2.15f;
    ajc_ret(367, 92 + i * 2, w, 2.2f, 0, 0.55f, 0.62f, 0.75f, 1);
    ajc_ret(367 + w - 3, 92 + i * 2, 3, 2.2f, 0, 1, 1, 1, borda);
  }
  ajc_icone("aj_chevron-right", 320, 180, 28, 0.5f + 0.4f * ajc_onda(2.0f));
  cnTextoC(op == AJ_AMPLIAR_UI ? "1080p" : "720p", 14, 1, 165, 298, 0.8f);
  cnTextoC("4K", 14, 1, 475, 298, 1);
  ajcSelo(textoValor(op), 350, 28, 15, 1, 1);
}
static void cnBandas(int op) {   // the same gradient with steps, or smooth
  float k = valor[op] == 2 ? 0 : valor[op] == 1 ? 1 : 0.8f;
  int i;
  ajc_neutro(40, 80, 560, 190, 18, 1);
  for (i = 0; i < 112; i++) {
    float liso = (float)i / 111.0f, deg = floorf(liso * 8) / 7.0f, v = deg + (liso - deg) * k;
    if (v > 1) v = 1;
    ajc_ret(40 + i * 5, 80, 5.2f, 190, 0, 0.05f + 0.22f * v, 0.07f + 0.28f * v, 0.14f + 0.46f * v, 1);
  }
  cnValor(op);
}
static void cnTom(int op) {   // vivid or pastel taken from the same art
  int claro = valor[op] == 1, i;
  static const float C1[4][3] = { { 0.86f, 0.28f, 0.22f }, { 0.94f, 0.62f, 0.18f }, { 0.18f, 0.55f, 0.62f }, { 0.30f, 0.30f, 0.72f } };
  ajc_cartaz(40, 70, 160, 240, 1, 1);
  ajc_icone("aj_chevron-right", 236, 190, 28, 0.5f + 0.4f * ajc_onda(2.0f));
  for (i = 0; i < 4; i++) {
    float m = claro ? 0.62f : 0.0f;
    ajc_ret(280 + (i % 2) * 165, 84 + (i / 2) * 110, 150, 96, 18, C1[i][0] + (1 - C1[i][0]) * m, C1[i][1] + (1 - C1[i][1]) * m, C1[i][2] + (1 - C1[i][2]) * m, 1);
    if (claro) ajcTextoEscuro("Aa", 30, 336 + (i % 2) * 165, 112 + (i / 2) * 110, 1);
    else ajcTexto("Aa", 30, 1, 336 + (i % 2) * 165, 112 + (i / 2) * 110, 1);
  }
  cnValor(op);
}
static void cnHdrUi(int op) {   // white text over a bright HDR scene: full white, or a fifth less
  int sem = valor[op] == 1;
  float b = sem ? 1.0f : 0.80f;
  ajc_video(0, 0, 640, 360, 0, 1);
  ajc_luz(0, 0, 640, 360, 0, 480, 90, 260, 1, 0.95f, 0.8f, 0.9f);
  ajcSelo("HDR", 560, 24, 14, 1, 1);
  ajc_ret(40, 150, 420, 150, 18, 0.05f, 0.05f, 0.07f, sem ? 0.45f : 0.75f);
  ajc_ret(64, 176, 220, 28, 7, b, b, b, 1);
  ajc_ret(64, 222, 360, 9, 4, b, b, b, 0.7f);
  ajc_ret(64, 242, 300, 9, 4, b, b, b, 0.7f);
  if (sem) ajc_luz(40, 150, 420, 150, 18, 170, 190, 180, 1, 1, 1, 0.45f);   // the washed-out glow
  cnValor(op);
}
static void cnDv7(int op) {
  float k = ajcLig(op), f = ajc_fase(3.0f), passa = cnK((f - 0.5f) * 4);
  ajc_neutro(40, 110, 190, 120, 18, 1);
  ajcTexto("Dolby Vision", 15, 1, 66, 132, 0.9f);
  ajcTexto("P7", 40, 1, 66, 158, 1);
  ajc_icone("aj_chevron-right", 268, 170, 28, 0.4f + 0.5f * ajc_onda(2.0f));
  ajc_neutro(306, 110, 190, 120, 18, 1);
  ajc_acento_ret(306, 110, 190, 120, 18, 0.35f * k);
  ajcTexto("Dolby Vision", 15, 1, 332, 132, 0.9f);
  ajcTexto(k > 0.5f ? "P8.1" : "P7", 40, 1, 332, 158, 1);
  ajc_tv(520, 136, 96, 60, 1);
  ajc_video(523, 139, 90, 54, 5, k > 0.5f ? passa : 0);
  if (k < 0.5f) ajc_icone("aj_x", 568, 166, 24, passa);
  ajcChaveCanto(k);
}
static void cnIdiomaAudio(int op) {   // at the same quality, the source in your language goes first
  static const char *const L[4] = { "EN", "IT", "EN", "IT + EN" };
  static const char *const Q[4] = { "4K", "4K", "1080p", "4K" };
  static const int P[4] = { 2, 0, 3, 1 };   // place of each source once sorted
  float k = ajcLig(op);
  int i;
  for (i = 0; i < 4; i++) {
    float y = 62 + 60 * (i + (P[i] - i) * k), boa = (i == 1 || i == 3) ? 1.0f : 0.0f;
    ajc_neutro(60, y, 520, 50, 12, 1);
    ajcSelo(Q[i], 78, y + 12, 13, 0, 1);
    ajc_barra(160, y + 22, 180, 0.6f);
    ajc_icone("aj_volume-2", 440, y + 25, 18, 0.8f);
    ajcSelo(L[i], 460, y + 12, 13, boa * k, 1);
  }
  ajc_foco(60, 62, 520, 50, 12, 1);
  ajcChaveCanto(k);
}
static void cnGuiaOrdem(int op) {   // rows grouped by category, or by account
  int conta = valor[op] == 1, i, j;
  for (i = 0; i < 2; i++) {
    float y = 70 + i * 134;
    ajc_icone(conta ? "aj_user-round" : "aj_tag", 48, y + 10, 18, 1);
    ajcTexto(conta ? (i ? "IPTV 2" : "IPTV 1") : i18n(i ? "Filmes" : "Esportes"), 15, 1, 66, y, 1);
    for (j = 0; j < 2; j++) {
      float ry = y + 28 + j * 44;
      int dona = conta ? i : j, cat = conta ? j : i;
      ajc_neutro(36, ry, 150, 38, 10, 1);
      ajc_icone(cat ? "aj_film" : "aj_activity", 58, ry + 19, 18, 0.9f);
      ajc_bolinha(166, ry + 19, 12, dona ? 0.95f : 0.35f, dona ? 0.6f : 0.7f, dona ? 0.25f : 0.95f, 1);
      ajc_neutro(194, ry, 230 - 60 * j, 38, 10, 0.7f); ajc_barra(206, ry + 15, 120, 0.5f);
      ajc_neutro(432 - 60 * j, ry, 172 + 60 * j, 38, 10, 0.7f); ajc_barra(444 - 60 * j, ry + 15, 90, 0.5f);
    }
  }
  cnValor(op);
}
static void cnEpgMemoria(int op) {   // how many hours of guide are kept ready
  int v = valor[op], n = v == 1 ? 2 : 6, i, j;
  for (j = 0; j < 6; j++) { char b[8]; snprintf(b, sizeof b, "+%dh", j * 12); ajcTexto(j ? b : i18n("Agora"), 12, 1, 120 + j * 82, 74, j < n ? 0.9f : 0.3f); }
  for (i = 0; i < 4; i++) {
    float y = 96 + i * 48;
    ajc_neutro(36, y, 74, 40, 10, 1);
    ajc_icone("aj_tv-minimal-play", 73, y + 20, 18, 0.9f);
    for (j = 0; j < 6; j++) {
      ajc_neutro(118 + j * 82, y, 76, 40, 9, j < n ? 0.9f : 0.25f);
      if (j < n) { if (j == 0) ajc_acento_ret(118, y, 76, 40, 9, 0.45f); ajc_barra(128 + j * 82, y + 16, 48, 0.6f); }
    }
  }
  ajc_icone("aj_memory-stick", 48, 312, 24, 0.9f);
  ajc_progresso(74, 310, 250, v == 1 ? 0.25f : v == 2 ? 0.9f : 0.6f, 1);
  cnValor(op);
}
static void cnNotaEp(int op) {   // which rating the episode cards carry
  int v = valor[op], i;
  for (i = 0; i < 3; i++) {
    float x = 36 + i * 200;
    ajc_cartaz(x, 90, 180, 101, i, 1);
    ajc_barra(x, 204, 110, 0.8f);
    ajc_barras(x, 222, 170, 2, 0.7f);
    if (v == 0 || v == 1 || v == 3) { ajc_ret(x + 8, 98, 46, 22, 6, 0.96f, 0.77f, 0.18f, 1); ajcTextoEscuro("8.4", 12, x + 20, 101, 1); }
    if (v == 2 || v == 3) { float q = x + (v == 3 ? 60 : 8); ajc_ret(q, 98, 46, 22, 6, 0.10f, 0.70f, 0.75f, 1); ajcTextoEscuro("82", 12, q + 15, 101, 1); }
  }
  cnValor(op);
}

static int ajcNovaCasa(int op) {
  switch (op) {
    case AJ_AUDIO_OFFSET: cnAudioOffset(); return 1;
    case AJ_FONTE_UI: cnFonte(); return 1;
    case AJ_IDIOMA: cnIdioma(); return 1;
    case AJ_TELA_ABERTURA: case AJ_ABERTURA_ESTILO: case AJ_ABERTURA_FUNDO: case AJ_ABERTURA_ADDON: case AJ_ABERTURA_ANIM:
      cnAbertura(op); return 1;
    case AJ_PLR_ESTILO: cnBotoes(); return 1;
    case AJ_EP_TAMANHO: cnEpisodios(); return 1;
    case AJ_DET_ESPACO: cnEspacoTitulo(); return 1;
    case AJ_CW_MINIMO: cnCwMinimo(); return 1;
    case AJ_MANTER_PRAZO: cnManterPrazo(); return 1;
    case AJ_FALHA_ADDONS: case AJ_FALHA_PROVEDORES: cnFalha(op); return 1;
    case AJ_MURAL_TITULOS: cnMural(op); return 1;
    case AJ_MENU_CARTAZ: cnMenuCartaz(op); return 1;
    case AJ_ESCALA_TEXTO: cnEscala(); return 1;
    case AJ_PERFIL_INFANTIL: cnInfantil(op); return 1;
    case AJ_PLAYER_EXTERNO: case AJ_PLAYER_ANIME: cnPlayerExterno(op); return 1;
    case AJ_TUNNELING: cnTunel(op); return 1;
    case AJ_TAXA_FILME: cnTaxaFilme(op); return 1;
    case AJ_AMPLIACAO_ALGO: case AJ_AMPLIACAO_NITIDEZ: case AJ_AMPLIAR_UI: cnAmpliar(op); return 1;
    case AJ_SUAVIZAR_DEGRADES: cnBandas(op); return 1;
    case AJ_ARTE_TOM: cnTom(op); return 1;
    case AJ_HDR_UI: cnHdrUi(op); return 1;
    case AJ_DV7: cnDv7(op); return 1;
    case AJ_FONTE_IDIOMA_AUDIO: cnIdiomaAudio(op); return 1;
    case AJ_GUIA_ORDEM: cnGuiaOrdem(op); return 1;
    case AJ_EPG_MEMORIA: cnEpgMemoria(op); return 1;
    case AJ_NT_EP: cnNotaEp(op); return 1;
    default: return 0;
  }
}
