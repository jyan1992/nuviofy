// APOIAR O PROJETO (Sobre e ajuda): o painel com os QRs de verdade (apoio.h).
// Era a previa da linha na 2.0.2; no redesenho a previa virou uma cena sem
// palavras (ajcT_apoiar) e os codigos sumiram, entao o OK da linha abre este
// painel. Mesmos enderecos de sempre (apoio.c). O QR vai num cartao branco de
// cantos arredondados (apoio_qr), grande o bastante para a camera a 3 m.
// OK e Voltar fecham e a pessoa continua na linha "Apoiar o projeto".
// Casa (2026-12-15): the original author's two codes became selectable (owner's request). Focus 0 is
// Nuviofy's large code; Down goes to the small row (1..n), Left/Right move along it, Up returns. OK on a
// small code shows it in the large slot, so a phone can read it from the couch; Back (or OK on the large
// code) brings Nuviofy's back first, and only then closes. No animation: the slot just swaps its code.
static int apoioFoco;                    // 0 = Nuviofy's large code, 1..n = the small codes
static int apoioMostra = APOIO_NUVIOFY;  // the code in the large slot
static void apoioAbrir(void) { apoioAberto = 1; apoioFoco = 0; apoioMostra = APOIO_NUVIOFY; }
static void apoioFechar(void) { apoioAberto = 0; apoioFoco = 0; apoioMostra = APOIO_NUVIOFY; focarOpcao(AJ_APOIAR); }
static void apoioEvento(const SDL_Event *e) {
  SDL_Keycode k;
  int n = apoio_n() < 2 ? apoio_n() : 2, ok;
  if (!e || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  ok = k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
  if (guiaVoltar(k, e) || (ok && apoioFoco == 0)) {
    if (apoioMostra != APOIO_NUVIOFY) { apoioMostra = APOIO_NUVIOFY; apoioFoco = 0; return; }
    apoioFechar();
    return;
  }
  if (ok && apoioFoco > 0) { apoioMostra = apoio_qual(apoioFoco - 1); return; }
  if (k == SDLK_DOWN && apoioFoco == 0 && n > 0) apoioFoco = 1;
  else if (k == SDLK_UP && apoioFoco > 0) apoioFoco = 0;
  else if (k == SDLK_RIGHT && apoioFoco > 0 && apoioFoco < n) apoioFoco++;
  else if (k == SDLK_LEFT && apoioFoco > 1) apoioFoco--;
}
#ifdef NV_TOUCH_UI
static void apoioPontFechar(int a, int b) { (void)a; (void)b; if (apoioAberto) apoioFechar(); }
typedef struct { GfxRect painel; float lado, gap, pad; int cols, linhas; } ApoioTelefone;
static ApoioTelefone apoioTelefoneMedir(int n, float ajudaAltura) {
  ApoioTelefone v = { .gap = 24, .pad = 32 };
  float margem = 48 / ajustes_tamanho_ajustes();
  float w = fminf(908, NV_VTELA_W - 2 * margem), util = w - 2 * v.pad;
  v.cols = (int)((util + v.gap) / (300 + v.gap));
  if (v.cols < 1) v.cols = 1;
  if (n > 0 && v.cols > n) v.cols = n;
  v.linhas = n > 0 ? (n + v.cols - 1) / v.cols : 0;
  v.lado = fminf(300, (util - (v.cols - 1) * v.gap) / v.cols);
  // A descricao tem ate tres linhas; o rodape de cada QR cabe no seu cartao.
  float fixo = 84 + ajudaAltura + 34 + v.pad;
  if (v.linhas > 0) v.lado = fminf(v.lado, (NV_VTELA_H - 48 - fixo) / v.linhas - 22 - 64 - 12 - 30 - v.gap);
  float h = fixo + v.linhas * (v.lado + 22 + 64 + 12 + 30 + v.gap);
  v.painel = (GfxRect){(NV_VTELA_W - w) * .5f, (NV_VTELA_H - h) * .5f, w, h};
  return v;
}
static void apoioDesenharTelefone(void) {
  int n = apoio_n() + 1;   // Casa (2026-12-14): Nuviofy's code first
  ApoioTelefone v = apoioTelefoneMedir(n, 4 * 28.5f);
  float ajudaAltura = txt_bloco_corta(TXT_AJ_SUB, ajudaOpcao(AJ_APOIAR), 243, 242, 239,
                                     0, 0, v.painel.w - 2 * v.pad, 28.5f, 0, 4);
  v = apoioTelefoneMedir(n, ajudaAltura);
  GfxRect m = v.painel, fechar = {m.x + m.w - v.pad - 56, m.y + 24, 56, 56};
  float y = m.y + 84, passo = v.lado + 22 + 64 + 12 + 30 + v.gap;
  float total = v.cols * v.lado + (v.cols - 1) * v.gap, x0 = m.x + (m.w - total) * .5f;
  ajVeuModal(); ajIlha(m, 36, 1, 1);
  ajIcone("aj_heart", m.x + v.pad, m.y + 36, 22, .8f);
  { TxtLinha t = ajTxtC(TXT_AJ_SEG, "Apoiar o projeto", m.w - 2 * v.pad - 110);
    txt_desenhar(t, m.x + v.pad + 34, m.y + 36); }
  ajNeutro(fechar, 28, .08f, AJ_CHIP_SOL, 1);
  ajIcone("aj_x", fechar.x + 17, fechar.y + 17, 22, 1);
  ponteiro_camada(); ajToqueCamada();
  ponteiro_alvo(0, 0, NV_VTELA_W, NV_VTELA_H, NULL, apoioPontFechar, 0, 0);
  ponteiro_alvo(m.x, m.y, m.w, m.h, NULL, NULL, 0, 0);
  ponteiro_alvo(fechar.x, fechar.y, fechar.w, fechar.h, NULL, apoioPontFechar, 0, 0);
  txt_bloco_corta(TXT_AJ_SUB, ajudaOpcao(AJ_APOIAR), 243, 242, 239,
                  m.x + v.pad, y, m.w - 2 * v.pad, 28.5f, .62f, 4);
  y += ajudaAltura + 34;
  for (int i = 0; i < n; i++) {
    int q = i == 0 ? APOIO_NUVIOFY : apoio_qual(i - 1);
    float qx = x0 + (i % v.cols) * (v.lado + v.gap), qy = y + (i / v.cols) * passo;
    TxtLinha nome = txt_linha_corta(TXT_W20_24B, apoio_nome(q), 20, 21, 26, 255, v.lado - 32);
    TxtLinha u = txt_linha_corta(TXT_V2_18, apoio_url_curta(q), 243, 242, 239, 255, v.lado);
    apoio_qr(q, qx, qy, v.lado, 1);
    GfxRect rot = {qx, qy + v.lado + 22, v.lado, 64};
    gfx_cor(rot, .11f, .957f, .961f, .980f, 1);
    txt_desenhar(nome, qx + (v.lado - nome.w) * .5f, rot.y + (64 - nome.h) * .5f);
    txt_desenhar_alpha(u, qx + (v.lado - u.w) * .5f, rot.y + 76, .62f);
  }
}
#endif
// Casa (2026-12-15): the support and report windows are read and scanned with a phone, so nothing behind them
// may show through, in glass mode too: the solid island of ajIlhaMaterial (#15161A, alpha 1, frost not painted
// under the core, shadow with the covered part cut out).
// Casa (2026-12-16): owner, on the TV: "why do you keep making the text so small?". The Support and Report
// windows are read from the couch, so they now use the settings' own sizes: a 40 px title, body text at
// the 34 px of the settings rows, hints at 20/22 px and larger QR codes. The panel is almost as wide as the
// screen, so the inspector text behind it can no longer stick out at the sides. Every measure stays fixed.
static GfxRect ajModalGrande(float h) {
  float w = fminf(1760.0f, NV_VTELA_W - 80.0f);
  // Casa (2026-12-16): below the top bar (seen on the TV: it covered the Support window's edge). Centred in the
  // space under it; when the window is too tall for that it still starts at the top bar's lower edge.
  const float topo = 108.0f, fundo = 24.0f;
  float y;
  if (h > NV_VTELA_H - topo - fundo) h = NV_VTELA_H - topo - fundo;
  y = topo + (NV_VTELA_H - topo - fundo - h) * 0.5f;
  return (GfxRect){ (NV_VTELA_W - w) * 0.5f, y, w, h };
}
// Header of a large window: icon and 40 px title on the left, hints on the right. Returns the body's top.
static float ajModalGrandeTesta(GfxRect m, float pad, const char *icone, const char *titulo, const AjDica *d, int nd) {
  float dw = ajDicasLinhaG(d, nd, 0, 0, 1, 1);
  TxtLinha t = ajTxtC(TXT_ILHA_TITULO, titulo, m.w - 2 * pad - 60 - dw - 40);
  ajIcone(icone, m.x + pad, m.y + 44, 40, 0.85f);
  txt_desenhar(t, m.x + pad + 60, m.y + 44 + (40 - (float)t.h) * 0.5f);
  ajDicasLinhaG(d, nd, m.x + m.w - pad - dw, m.y + 44, 1, 0);
  return m.y + 124;
}
static void apoioDesenhar(void) {
#ifdef NV_TOUCH_UI
  if (ajTelaCheia()) { apoioDesenharTelefone(); return; }
#endif
  // Casa (2026-12-14): owner, after seeing the three codes side by side: "only my Ko-fi code, much more visible;
  // at the bottom 'support the original project too' with the two codes, a bit more hidden, otherwise people
  // donate to them and not to me". Nuviofy's code is large on the left with the text beside it; the original
  // author's two (apoio.h) sit small and dimmed under a rule. Every measure is fixed: nothing moves with the
  // length of a translation.
  // Casa (2026-12-15): the small codes take the focus (apoioEvento) and OK shows the chosen one in the large
  // slot with its own sentence. The panel keeps the same size in every state.
  // Casa (2026-12-16): couch sizes (see ajDicasLinhaG): body 34 px, names 28 px, addresses 24 px.
  const float lado = 400.0f, pad = 64.0f, vao = 64.0f, mini = 132.0f;
  int n = apoio_n(), i, q0 = apoioMostra, nuv = q0 == APOIO_NUVIOFY;
  float topoH = lado + 22.0f + 64.0f + 12.0f + 34.0f;
  float baseH, h, y, yb, textoW, item;
  GfxRect m;
  AjDica d[2];
  int nd = 0;
  if (n > 2) n = 2;
  baseH = n > 0 ? 30.0f + 30.0f + 24.0f + mini + 8.0f : 0.0f;
  h = 124.0f + topoH + baseH + 48.0f;
  m = ajModalGrande(h);
  textoW = m.w - 2 * pad - lado - vao;
  item = (m.w - 2 * pad - 32.0f) * 0.5f;
  if (apoioFoco > 0) d[nd++] = (AjDica){ "OK", "Ver o código grande" };
  d[nd++] = (AjDica){ "Voltar", nuv ? "Fechar" : "Nuviofy" };
  ajVeuModal();
  // Casa (2026-12-15): a SOLID panel (seen on the TV: the glass at 0.97 still let the rows and preview behind show through).
  apoioIlhaOpaca(m, 40);
  y = ajModalGrandeTesta(m, pad, "aj_heart", "Apoiar o projeto", d, nd);
  // The large slot: a quiet ring while the focus is on it and there is somewhere else to go.
  if (apoioFoco == 0 && n > 0)
    gfx_vidro_aro((GfxRect){ m.x + pad - 8, y - 8, lado + 16, lado + 16 }, 30.0f / (lado + 16), 2.0f, 1, 1, 1, 0.35f);
  { TxtLinha u = txt_linha_corta(TXT_V2_24, apoio_url_curta(q0), 243, 242, 239, 255, lado);
    apoio_qr(q0, m.x + pad, y, lado, 1.0f);
    apoio_rotulo(q0, m.x + pad + lado * 0.5f, y + lado + 22, 64.0f, 1, 1.0f);
    txt_desenhar_alpha(u, m.x + pad + (lado - (float)u.w) * 0.5f, y + lado + 22 + 64 + 12, 0.9f); }
  ajBloco(TXT_V2_ROT, nuv ? ajudaOpcao(AJ_APOIAR)
                          : "Este código apoia quem criou o Nuvio Native Legacy, o app de onde o Nuviofy nasceu. Aponte a câmera do celular para o QR. Voltar mostra de novo o código do Nuviofy.",
          m.x + pad + lado + vao, y + 4, textoW, 48.0f, 0.92f, 9);
  if (n <= 0) return;
  yb = y + topoH + 30.0f;
  gfx_cor((GfxRect){ m.x + pad, yb, m.w - 2 * pad, 1 }, 0, 1, 1, 1, 0.12f);
  ajCaps(TXT_V2_KICK, "Apoie também o projeto original", 2.5f, m.x + pad, yb + 30, 0.62f);
  for (i = 0; i < n; i++) {
    int q = apoio_qual(i), f = apoioFoco == i + 1, mostra = q == q0;
    float qx = m.x + pad + (float)i * (item + 32.0f), qy = yb + 30 + 30 + 24;
    TxtLinha nome = txt_linha_corta(TXT_V2_28, apoio_nome(q), 243, 242, 239, 255, item - mini - 48);
    TxtLinha u = txt_linha_corta(TXT_V2_24, apoio_url_curta(q), 243, 242, 239, 255, item - mini - 48);
    if (f) ajFocoLinha((GfxRect){ qx - 10, qy - 10, item, mini + 20 }, 22, 1, 1);
    apoio_qr(q, qx, qy, mini, f || mostra ? 1.0f : 0.9f);
    txt_desenhar_alpha(nome, qx + mini + 24, qy + mini * 0.5f - (float)nome.h - 4, f ? 1.0f : 0.75f);
    txt_desenhar_alpha(u, qx + mini + 24, qy + mini * 0.5f + 6, f ? 0.85f : 0.6f);
  }
}

// Casa (2026-12-15): RELATAR UM PROBLEMA (Sobre e ajuda). OK opens the report server for 15 minutes
// (logrede_segnala_aprire, even with the Log setting off) and this panel shows the QR of
// http://<tv-ip>:<port>/segnala.txt: the phone downloads nuviofy-report.txt and the person attaches it to
// their message. Same build as the Support panel: fixed measures, the QR on a white card on the left, the
// text on the right, the address on one line under both; nothing moves with a translation or the address.
// OK and Back close and the focus stays on the row.
static void segnalaAbrir(void) { logrede_segnala_aprire(); segnalaAberto = 1; }
static void segnalaFechar(void) { segnalaAberto = 0; focarOpcao(AJ_SEGNALA); }
static void segnalaEvento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!e || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE || guiaVoltar(k, e)) segnalaFechar();
}
#ifdef NV_TOUCH_UI
static void segnalaPontFechar(int a, int b) { (void)a; (void)b; if (segnalaAberto) segnalaFechar(); }
#endif
static void segnalaDesenhar(void) {
  // Casa (2026-12-16): couch sizes, like the Support window: 40 px title, 34 px body, 600 px QR, the address
  // in 40 px under both; the panel covers the inspector, so nothing of the page sticks out behind it.
  const float lado = 600.0f, pad = 64.0f, vao = 72.0f, urlH = 56.0f;
  const char *u = logrede_segnala_url();
  GfxRect m = ajModalGrande(124.0f + lado + 32.0f + urlH + 48.0f), tile;
  float y, tx, textoW = m.w - 2 * pad - lado - vao;
  AjDica d[1] = { { "Voltar", "Fechar" } };
  ajVeuModal();
  // Casa (2026-12-15): a SOLID panel (seen on the TV: the glass at 0.97 still let the rows and preview behind show through).
  apoioIlhaOpaca(m, 40);
  y = ajModalGrandeTesta(m, pad, "aj_life-buoy", "Relatar um problema", d, 1);
#ifdef NV_TOUCH_UI
  ponteiro_camada(); ajToqueCamada();
  ponteiro_alvo(0, 0, NV_VTELA_W, NV_VTELA_H, NULL, segnalaPontFechar, 0, 0);
#endif
  tile = (GfxRect){ m.x + pad, y, lado, lado };
  tx = m.x + pad + lado + vao;
  if (u[0]) {
    qrVinTex(u);
    gfx_cor(tile, 32.0f / lado, 1, 1, 1, 1);
    if (texQrVin && !strcmp(qrVinDe, u)) {
      gfx_tex_aspect_atual = 0.0f;
      gfx_rect((GfxRect){ tile.x + 20, tile.y + 20, lado - 40, lado - 40 }, texQrVin, GFX_SNAP, 0, 0, 0, 0, 0, 0, 0, 1);
    }
    ajBloco(TXT_V2_ROT, "Aponte a câmera do celular para baixar o relatório e anexe-o à sua mensagem. Celular e TV na mesma rede.",
            tx, y + 4, textoW, 48.0f, 0.92f, 6);
    ajBloco(TXT_V2_28, "O endereço fica ativo por 15 minutos.", tx, y + lado - 2 * 40.0f, textoW, 40.0f, 0.65f, 2);
    { TxtLinha l = ajTxtC(TXT_ILHA_TITULO, u, m.w - 2 * pad);
      txt_desenhar(l, m.x + (m.w - (float)l.w) * 0.5f, y + lado + 32.0f + (urlH - (float)l.h) * 0.5f); }
  } else {
    // No home-network address (or the server still coming up): an empty card of the same size, no QR.
    gfx_cor(tile, 32.0f / lado, 1, 1, 1, 0.08f);
    ajIcone("aj_life-buoy", tile.x + (lado - 120.0f) * 0.5f, tile.y + (lado - 120.0f) * 0.5f, 120, 0.35f);
    ajBloco(TXT_V2_ROT, "Conecte a TV à rede para gerar o relatório.", tx, y + 4, textoW, 48.0f, 0.92f, 6);
  }
}
