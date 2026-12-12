// INTERFACE SIZE: THE VIRTUAL SCREEN OF THE SCALED LAYERS (gfx.h).
//
// A scaled layer (Ajustes, player, sheets, islands, menus, modals) lays out
// on a screen of NV_VTELA_W x NV_VTELA_H, 1920/s x 1080/s, and draws
// between ESCALA_INI and ESCALA_FIM: gfx multiplies everything by s and the virtual screen
// covers the real one edge to edge. Whoever anchors to the right or bottom edge uses the
// VIRTUAL screen, and the layout REFLOWS (fewer rows, narrower sheet) instead of
// leaking out. With s = 1 both sizes are the usual ones, bit for bit.
//
// RULE: the module that measures by the virtual screen is the same one that turns on the scale in
// its own public drawing. This way the layout and the drawing never disagree, whether the
// call comes from the app, from another screen or from a capture test.
//
// A whole file on the virtual screen defines NV_ESCALA_TELA before the include:
// NV_TELA_W/H become the virtual ones inside it. NV_ESCALA_TELA_ATIVA: the
// screen of the ACTIVE factor at the moment (for ESCALA_SE_COUBER).
#ifndef NV_ESCALA_H
#define NV_ESCALA_H
#include "layout.h"
#include "gfx.h"

#ifdef NV_TOUCH_UI
#define NV_LAYOUT_REAL_W nv_layout_w
#define NV_LAYOUT_REAL_H nv_layout_h
#else
#define NV_LAYOUT_REAL_W NV_TELA_BASE_W
#define NV_LAYOUT_REAL_H NV_TELA_BASE_H
#endif
#define NV_VTELA_W (NV_LAYOUT_REAL_W / gfx_escala_ui())
#define NV_VTELA_H (NV_LAYOUT_REAL_H / gfx_escala_ui())

// Liga a escala configurada ate o fim do bloco. Aninhar e seguro.
#define ESCALA_INI() float escalaAnt_ = gfx_escala_entrar()
#define ESCALA_FIM() gfx_escala_sair(escalaAnt_)
// The opposite: draws at 1080p even when called from inside a scaled layer
// (the keyboard, which already takes the full screen width at 100%).
#define ESCALA_REAL_INI() float escalaAnt_ = gfx_escala(); gfx_escala_sair(1.0f)
#define ESCALA_REAL_FIM() gfx_escala_sair(escalaAnt_)
// SCALE WITH A FLOOR: screens born larger than 100% (Agenda 120%, top of the
// Biblioteca 120%, Spotlight 130%). The factor is max(floor, Tamanho da interface):
// it follows the setting above the floor. escala_min(m) returns the factor and
// ESCALA_MIN_INI(m)/FIM() turn it on and off, like ESCALA_INI/FIM.
static inline float escala_min(float m) {
  // The floor also grows with the text scale: m * txt, not plain m.
  float u = gfx_escala_ui_base();
  return gfx_escala_txt() * (u < m ? m : u);
}
#define ESCALA_MIN_INI(m) float escalaMinAnt_ = gfx_escala(); gfx_escala_sair(escala_min(m))
#define ESCALA_MIN_FIM() gfx_escala_sair(escalaMinAnt_)
// It only enlarges if a card of w x h (in 1080p px) still fits on the real screen
// with 16 px of margin on each edge; otherwise it draws at 1080p. For the large cards of almost
// full screen (news, explainers), which were already drawn to fill the screen at 100%.
// Whoever uses it measures by the ACTIVE screen (NV_ESCALA_TELA_ATIVA below),
// because the factor depends on the card.
#define ESCALA_SE_COUBER_INI(w, h) \
  float escalaAnt_ = gfx_escala(); \
  gfx_escala_sair(((w) * gfx_escala_ui() <= NV_LAYOUT_REAL_W - 32.0f && (h) * gfx_escala_ui() <= NV_LAYOUT_REAL_H - 32.0f) \
                  ? gfx_escala_ui() : 1.0f)
#define ESCALA_SE_COUBER_FIM() gfx_escala_sair(escalaAnt_)


// TEXT AND COMPONENT SCALE: home, detail and library turn on only this one (not
// the Tamanho da interface). TXT_INI/FIM in the drawing, in the update and in the module's
// public events; NV_TXT_TELA at the top of the file makes NV_TELA_W/H measure the
// real virtual screen / txt (1920x1080 when the scale is 100%).
#define TXT_INI() float txtAnt_ = gfx_escala_txt_entrar()
#define TXT_FIM() gfx_escala_sair(txtAnt_)

#endif

#ifdef NV_TXT_TELA
#undef NV_TELA_W
#undef NV_TELA_H
#define NV_TELA_W (NV_LAYOUT_REAL_W / gfx_escala_tela_txt())
#define NV_TELA_H (NV_LAYOUT_REAL_H / gfx_escala_tela_txt())
// ANC: an anchor (margin, row top, hero base) in REAL px -> layer px. The text
// scale grows text and components from it, never moves it (#205).
#define ANC(v) ((v) / gfx_escala_tela_txt())
#endif

#ifdef NV_ESCALA_TELA_ATIVA
#undef NV_TELA_W
#undef NV_TELA_H
#define NV_TELA_W (NV_LAYOUT_REAL_W / gfx_escala())
#define NV_TELA_H (NV_LAYOUT_REAL_H / gfx_escala())
#endif

#ifdef NV_ESCALA_TELA
#undef NV_TELA_W
#undef NV_TELA_H
#define NV_TELA_W NV_VTELA_W
#define NV_TELA_H NV_VTELA_H
#endif

