// Casa (2026-12-12): audio sync check (audcalib.h).
#include "audcalib.h"
#include "ajustes.h"
#include "audsync.h"
#include "gfx.h"
#include "idioma.h"
#include "layout.h"
#include "player.h"
#include "plrui.h"
#include "teclavoltar.h"
#include "text.h"
#include "trailer.h"
#include "video.h"
#include <stdio.h>
#include <stdlib.h>

#ifdef NV_ANDROID
void video_android_audio_atraso(int ms);   // Positive delays audio; applied live.
#else
static void video_android_audio_atraso(int ms) { (void)ms; }
#endif

#define COMECO_MS 8000u   // a clip that has not started by now will not start

static struct { int aberta, sair, valor, tocou, falhou; Uint32 desde, voltando; } C;

static void abrirClipe(void) {
  const char *arte = getenv("NUVIO_ARTE");
  char url[700];
  snprintf(url, sizeof url, "file://%s/prova/audio.mkv", arte && arte[0] ? arte : "/tmp/art");
  video_definir_reconexao(0);
  video_definir_cabecalhos("");
  C.tocou = 0; C.falhou = !video_tocar(url); C.desde = SDL_GetTicks();
  if (!C.falhou) { video_janela(0, 0, NV_TELA_W, NV_TELA_H); video_volume(100); }
}

void audcalib_iniciar(void) {
  // One video plane: whatever was playing or kept ready leaves first (same order as livetvdiag.c).
  trailer_fechar();
  if (player_mini_ativo()) player_fechar_mini();
  player_encerrar();
  video_parar();
  C.aberta = 1; C.sair = 0;
  C.valor = ajustes_audio_offset_ms();
  video_android_audio_atraso(C.valor);
  abrirClipe();
  printf("[audcalib] open, offset %d ms, clip %s\n", C.valor, C.falhou ? "failed" : "requested");
  fflush(stdout);
}

int audcalib_quer_sair(void) { return C.sair; }

void audcalib_encerrar(void) {
  if (!C.aberta) return;
  C.aberta = 0;
  video_parar();
  // Saved or not, what stays applied is what Settings holds.
  video_android_audio_atraso(ajustes_audio_offset_ms());
}

void audcalib_atualizar(Uint32 agora) {
  if (!C.aberta || C.falhou) return;
  // Signed: `agora` is the time of the frame, taken before the clip was opened, and is the smaller one.
  if (video_falhou() || (!C.tocou && (Sint32)(agora - C.desde) > (Sint32)COMECO_MS)) {
    C.falhou = 1; video_parar();
    printf("[audcalib] the clip did not play: %s\n", video_erro_texto()); fflush(stdout);
    return;
  }
  if (video_pos() > 0.05) C.tocou = 1;
  // The clip lasts a minute: back to the start while the picture is between two bounces.
  // One seek per lap: the position only moves back when the seek has landed, a few frames later.
  if (video_terminou() || (video_duracao() > 10.0 && video_pos() > video_duracao() - 1.0)) {
    if (!C.voltando) { C.voltando = agora | 1u; video_buscar(0.0); }
    else if (agora - C.voltando > 2000u) C.voltando = 0;
  } else C.voltando = 0;
}

void audcalib_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!C.aberta || C.sair || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (nv_tecla_voltar(e)) { C.sair = 1; return; }
  if (C.falhou) {
    if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !e->key.repeat) abrirClipe();
    return;
  }
  if (k == SDLK_LEFT || k == SDLK_RIGHT) {
    int v = audsync_offset_passo(C.valor, k == SDLK_RIGHT ? 1 : -1, e->key.repeat);
    if (v != C.valor) { C.valor = v; video_android_audio_atraso(v); }
    return;
  }
  if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !e->key.repeat) {
    ajustes_definir_audio_offset(C.valor);
    printf("[audcalib] saved %d ms\n", C.valor); fflush(stdout);
    C.sair = 1;
  }
}

static void seta(float x, float yc, const char *icone) {
  gfx_cor((GfxRect){ x, yc - 28.0f, 56.0f, 56.0f }, 0.5f, 1, 1, 1, 0.10f);
  gfx_icone((GfxRect){ x + 14.0f, yc - 14.0f, 28.0f, 28.0f }, icone, 1, 1, 1, 1);
}

// Every box has a fixed place: nothing moves when the number changes.
void audcalib_desenhar(Uint32 agora) {
  const GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H }, p = { 360.0f, 744.0f, 1200.0f, 288.0f };
  float tx = p.x + 48.0f, tw = 640.0f, cx = p.x + p.w - 48.0f - 190.0f, yc = p.y + 104.0f, ar, ag, ab;
  (void)agora;
  ajustes_acento(&ar, &ag, &ab);
  if (C.tocou && !C.falhou) gfx_furo(tela);
  else gfx_cor(tela, 0.0f, 0.043f, 0.035f, 0.047f, 1.0f);
  { TxtLinha t = txt_linha(TXT_AJ_TIT28, i18n("Prova do áudio"), 243, 242, 239, 255);
    txt_desenhar(t, 96.0f, 72.0f); }
  gfx_cor(p, 28.0f / p.h, 0.082f, 0.075f, 0.086f, 0.97f);
  if (C.falhou) {
    txt_bloco(TXT_G28B, i18n("A prova não começou"), 243, 242, 239, tx, p.y + 44.0f, p.w - 96.0f, 36, 1.0f, 1);
    txt_bloco(TXT_G22M, i18n("OK tenta de novo. O valor de antes continua valendo."), 190, 188, 184,
              tx, p.y + 92.0f, p.w - 96.0f, 32, 1.0f, 2);
  } else {
    char val[24];
    txt_bloco(TXT_G28B, i18n("A batida deve soar quando a bola toca o chão"), 243, 242, 239,
              tx, p.y + 36.0f, tw, 36, 1.0f, 2);
    txt_bloco(TXT_G22M, i18n("Ouve a batida depois do toque? Aperte ← para adiantar o áudio. Ouve antes? Aperte → para atrasar."),
              190, 188, 184, tx, p.y + 116.0f, tw, 31, 1.0f, 3);
    // Casa (2026-12-17): no sign on the number, the words under it say which way (owner did not get the minus).
    snprintf(val, sizeof val, "%d ms", C.valor < 0 ? -C.valor : C.valor);
    { TxtLinha v = txt_linha(TXT_G52B, val, (int)(ar * 255.0f), (int)(ag * 255.0f), (int)(ab * 255.0f), 255);
      TxtLinha s = txt_linha(TXT_G20M, i18n(C.valor > 0 ? "Áudio atrasado" : C.valor < 0 ? "Áudio adiantado" : "Sem correção"),
                             190, 188, 184, 255);
      txt_desenhar(v, cx - v.w * 0.5f, yc - v.h * 0.5f);
      txt_desenhar(s, cx - s.w * 0.5f, yc + 46.0f); }
    seta(cx - 190.0f, yc, "pl_chevron-left");
    seta(cx + 190.0f - 56.0f, yc, "pl_chevron-right");
    // Casa (2026-12-17): what each arrow does, under it.
    { TxtLinha l = txt_linha(TXT_G18R, i18n("Adiantar"), 190, 188, 184, 255),
               r = txt_linha(TXT_G18R, i18n("Atrasar"), 190, 188, 184, 255);
      txt_desenhar(l, cx - 190.0f + 28.0f - l.w * 0.5f, yc + 36.0f);
      txt_desenhar(r, cx + 190.0f - 28.0f - r.w * 0.5f, yc + 36.0f); }
  }
  gfx_cor((GfxRect){ p.x + 48.0f, p.y + p.h - 72.0f, p.w - 96.0f, 1.0f }, 0.0f, 1, 1, 1, 0.08f);
  { const char *k[3] = { "\xe2\x86\x90 \xe2\x86\x92", "OK", "Voltar" }, *r[3] = { "Ajustar", "Salvar", "Cancelar" };
    const char *kf[2] = { "OK", "Voltar" }, *rf[2] = { "Tentar de novo", "Fechar" };
    if (C.falhou) plrui_dicas(kf, rf, 2, p.x + p.w - 48.0f, p.y + p.h - 36.0f, 1, 1.0f);
    else plrui_dicas(k, r, 3, p.x + p.w - 48.0f, p.y + p.h - 36.0f, 1, 1.0f); }
  if (!C.falhou) {
    TxtLinha n = txt_linha(TXT_G18R, i18n("10 ms por toque, 50 segurando"), 150, 148, 145, 255);
    txt_desenhar(n, tx, p.y + p.h - 36.0f - n.h * 0.5f);
  }
}
