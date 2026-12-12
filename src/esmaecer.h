// OLED PROTECTION: dimming the still interface, and the brightness of the player's interface.
//
// TWO SUBJECTS, ONE FILE, because both exist for the same reason: a lit pixel that stays still burns the OLED (the owner's C9),
// and the Nuvio interface is made of still things (bar, logo, clock, posters).
//
// 1. DIMMING WHEN STILL. Outside playback (Home, title, Ajustes, menus, AND the player with the video PAUSED), after N minutes
//    without a key the screen goes to a 60% black veil (stage 1) and, NO_FIM_MS later, to 92% with a small clock that moves
//    slowly (stage 2): nothing still stays lit. Any key wakes it RIGHT AWAY and is CONSUMED (it does not act). With a video
//    really playing it never dims. It is a single full-screen pass at the end of the frame.
//
// 2. INTERFACE BRIGHTNESS IN THE PLAYER. Multiplies the COLOR (not the alpha: shape and legibility stay) of what the player
//    draws over the video; plus an automatic step when the bar stays still with the film playing.
//
// The state machine and the calculations are pure (no SDL or GL) for the test.
#ifndef ESMAECER_H
#define ESMAECER_H

// Setting choices (indices of V_ESMAECER): 0 off, 1 = 30 s, 2 = 1 min, 3 = 2 min (default), 4 = 5 min, 5 = 10 min.
#define ESM_ESCOLHAS 6
#define ESM_PADRAO   0   // Casa (05/12/2026): spento di default
// SCREENSAVER (2.0): what appears after the screen dims. Indices of V_DESCANSO_ESTILO. VITRINE and RELOGIO go fully dark in a few
// seconds and draw on top (descanso.c); ESCURECER is the behavior from before (60% veil and, 3 min later, 92% with the small clock moving).
#define ESM_ESTILO_VITRINE   0
#define ESM_ESTILO_RELOGIO   1
#define ESM_ESTILO_ESCURECER 2
#define ESM_ESTILOS          3
// With VITRINE/RELOGIO: how long the 60% veil lasts before going to black.
#define ESM_DESCANSO_MS 5000u
#define ESM_ALFA_DESCANSO 1.0f
// Estagios.
#define ESM_ACESO   0
#define ESM_VEU     1   // ~60% preto
#define ESM_ESCURO  2   // ~92% preto + relogio andando
#define ESM_ALFA_VEU    0.60f
#define ESM_ALFA_ESCURO 0.92f
// Tempo entre o estagio 1 e o 2.
#define ESM_NO_FIM_MS   (3u * 60u * 1000u)
// Velocidade do esmaecer (alfa por segundo): 0 -> 60% em 1,5 s.
#define ESM_VELOCIDADE  0.40f

// Milliseconds until stage 1 for the choice (0 = never).
unsigned esmaecer_ms(int escolha);
// PURE: stage for `ocioMs` without a key, and the veil's alpha at that stage.
int  esmaecer_estagio_para(unsigned ocioMs, int escolha, int estilo);
float esmaecer_alfa_do_estagio(int estagio, int estilo);

// Estado. `agora` em ms (SDL_GetTicks).
void  esmaecer_reiniciar(void);
void  esmaecer_escolha(int escolha);
void  esmaecer_estilo(int estilo);
int   esmaecer_estilo_atual(void);
// 1 = the screensaver (showcase or clock) is on the air: stage 2 with one of these styles and the veil already at black. descanso.c draws on top.
int   esmaecer_descanso(void);
// 1 = the Nuvio screensaver is on (time and showcase/clock style): the TV's own screensaver must be held (video.c, webOS).
int   esmaecer_segura_protetor_tv(void);
// webOS registers the ACK publisher; setters notify even without drawing.
void  esmaecer_protetor_publicador(void (*publicar)(void));
// Call for EACH person event (key, pointer). `consumivel` = the event acts if it passes (KEYDOWN, click). Returns 1 if the event must be
// swallowed (the first key that wakes the screen, and its repeat right after).
int   esmaecer_entrada(unsigned agora, int consumivel);
// Uma vez por quadro. `reproduzindo` = video tocando de verdade agora.
void  esmaecer_quadro(unsigned agora, float dt, int reproduzindo);
int   esmaecer_estagio(void);     // estagio ALVO atual
float esmaecer_veu(void);         // alfa corrente do veu (0..0,92)
int   esmaecer_apagado(void);     // 1 = in stage 2 and the veil has already got there
// 1 once when stage 2 starts and 1 once when leaving it, so the platform releases/holds the "keep screen on". Consumes the notice.
int   esmaecer_mudou_escuro(int *escuro);

// BRILHO DO PLAYER. `escolha` indexa V_BRILHO_PLAYER (100/80/65/50%).
float esmaecer_brilho_base(int escolha);
// Final factor: base is 1 and, with the film playing and the interface still for more than BRILHO_AUTO_MS, one more step, with a smooth transition. Never below 0.40.
#define BRILHO_AUTO_MS     2000u
#define BRILHO_AUTO_RAMPA  1500u
#define BRILHO_AUTO_PASSO  0.85f
float esmaecer_brilho_osd(int escolha, unsigned parado_ms, int tocando);

// 3. UI IN HDR (#205). With HDR/DV video the TV composes the UI layer (SDR) over the HDR video: the white of the UI goes to peak white and
//    the translucent black of the veils turns a milky gray - the "whitewashed" look the owner saw on the TCL. While the video is in HDR,
//    app.c sets in gfx_hdr_ui the factor below: the color of EVERYTHING in the player (text and subtitles included) drops to 80% and the
//    dark surfaces get denser. No extra pass: it is the color of each rectangle (gfx_rect) and a multiplier in the text shader.
//    0.80: the SDR white reference (~203 nits) on a panel that maps the graph near the peak; below that the small text loses contrast.
#define HDR_UI_BRILHO 0.80f
// Extra density of the dark surfaces: a' = a + D*a*(1-a). Island material .80 -> .88, OSD disc .52 -> .64; opaque and hole (0) do not change.
#define HDR_UI_DENSO  0.50f
// HDR_UI_BRILHO when `hdr` (video_hdr()) says HDR10/HLG/DolbyVision or `dv`; 1 in SDR and when the platform does not know ("none", "desconhecido", empty).
float esmaecer_brilho_hdr(const char *hdr, int dv);
// The color of a rectangle with the factor `k` (1 = nothing changes). Inline: gfx.c uses it without depending on esmaecer.c.
static inline void esmaecer_cor_hdr(float k, float *r, float *g, float *b, float *a) {
  float m = *r > *g ? *r : *g;
  if (k >= 0.999f) return;
  if (*b > m) m = *b;
  if (m < 0.25f) *a += HDR_UI_DENSO * *a * (1.0f - *a);
  *r *= k; *g *= k; *b *= k;
}

#ifndef ESMAECER_SEM_GFX
// The veil (and the clock moving in stage 2), at the END of the frame.
void esmaecer_desenhar(unsigned agora);
#endif

#endif
