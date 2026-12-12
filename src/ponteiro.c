// Ponteiro do Magic Remote: estado, hit-test e cursor. Ver ponteiro.h.
#include "ponteiro.h"
#include "gfx.h"
#include "layout.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#if (!defined(__APPLE__) && !defined(NV_LINUX_DESKTOP) && !defined(__EMSCRIPTEN__) && !defined(NV_TPK) && !defined(NV_ANDROID)) || \
    defined(NV_PONT_WEBOS_TESTE)
#include <dlfcn.h>
#define NV_PONT_WEBOS 1
#endif

// Synthetic scancodes from SDL_webOS.h (openlgtv SDK). Transcribed because the SDK header is not included in the Mac build or the Samsung one.
#define PONT_SC_CURSOR_SHOW 484
#define PONT_SC_CURSOR_HIDE 485

#define PONT_MAX_ALVOS   512
// Idle for this long, the cursor disappears: on webOS the system one goes too, requested by SDL_webOSCursorVisibility (see ponteiro_quadro). SDL_webOS.h also has the hint SDL_WEBOS_CURSOR_SLEEP_TIME, but with no documented unit and no measurement on the TV; it is not used.
#define PONT_DORME_MS    4000
// Window in which a key OK and a click are the SAME press. It is not proven whether webOS sends both when the cursor is on screen; if it does, without this the OK would count twice (open and then play at once).
#define PONT_DEDUPE_MS   150
// How long the target under the cursor must stay still before hover may change focus. See `conteudoMexeuEm`.
#define PONT_ASSENTA_MS  150
#define PONT_RODA_MS      70
// AFTER AN ARROW the cursor only comes back with a real gesture. Pressing the arrow shakes the Magic Remote; that tremor arrived as movement, woke the cursor again, and hover refocused the target under it (on the player, the fullscreen one, which reopens the bar). Movement in the first PONT_SETA_JANELA_MS is ignored; after that the cursor must move away PONT_SETA_LIMIAR px (logical, in a straight line) from the point where the hand started moving again. A pause longer than PONT_SETA_PAUSA_MS restarts the count: sparse tremor does not add up.
#define PONT_SETA_JANELA_MS 350
#define PONT_SETA_LIMIAR    32.0f
#define PONT_SETA_PAUSA_MS  300
#define PONT_TOQUE_LIMIAR   32.0f  // deslocamento logico maximo de um tap
#define PONT_DEDOS_MAX      16

static PonteiroAlvo lista[2][PONT_MAX_ALVOS];
static int nLista[2];
static PonteiroRolagemFn listaRolagem[2];
#ifdef NV_TOUCH_UI
typedef struct { float largura; PonteiroBordaFn ativar; } Borda;
static Borda listaBorda[2], toqueBorda;
static int toqueQuadroPronto;
#define PONT_BORDA_PUXAR 72.0f
#endif
static int escreve = 0;          // a que o desenho deste quadro preenche
static int pronto  = 1;          // the one from the previous frame, which the hit-test reads
static int quadroSessaoPendente; // descarta entrada ate a nova tela publicar alvos

static float px = NV_TELA_BASE_W * 0.5f, py = NV_TELA_BASE_H * 0.5f;
static int visivel = 0;
static Uint32 ultimoMov = 0;
// The last TOUCH is activity too: see ponteiro_last_motion.
static Uint32 toqueUltimo = 0;
static int janelaW = 0, janelaH = 0;
static Uint32 (*relogio)(void) = NULL;

// Identity of the target that hover focused last. A target is "the same" between frames by its functions and the two integers: the rectangle changes (scrolling, focus scale) and is not a usable key.
typedef struct { PonteiroFn focar, ativar; int a, b; int ok; float cx, cy; } Ident;
static Ident hover;
// THE CONTENT SCROLLS UNDER THE STILL CURSOR. Focusing a home row scrolls the page to it; the next card rises under the cursor and, on the next micro-movement of the hand, would be focused, which scrolls again. Without a brake the page keeps going down on its own. While the target focused by hover is still moving on screen (scrolling, expanding), hover does not change target.
static Uint32 conteudoMexeuEm = 0;

static int okPendente = 0;          // KEYDOWN RETURN entregue, falta o KEYUP
static int voltarPendente = 0;
static Ident ativarPendente;
static Uint32 cliqueEm = 0, okTeclaEm = 0;
static int engolirCliqueSolto = 0, engolirOkSolto = 0;
static Uint32 rodaEm = 0;

static int logouTipo[8];

// Hidden by an arrow: the movement has to clear the window and the threshold.
static int escondidoSeta = 0;
static Uint32 setaEm = 0, setaMovEm = 0;
static float setaAx, setaAy;
static int setaAncora = 0;
// On those we asked the compositor to hide its arrow (webOS).
static int sistemaEscondido = 0;

#ifdef NV_ANDROID
static int toqueDisponivel = 1;
#else
static int toqueDisponivel;
#endif
typedef struct { SDL_TouchID toque; SDL_FingerID dedo; } Dedo;
static Dedo dedos[PONT_DEDOS_MAX];
static int nDedos, dedosExcedentes, toqueCancelado;
static float toqueX, toqueY;
static Ident toqueAlvo;
static int toqueSemAlvos;
static Uint32 toqueDesde;
static float toqueUltX, toqueUltY;
static int toqueLongo, okLongoToque;
static int toqueParouInercia;
static PonteiroRolagemFn toqueRolagem;

static void pararInercia(void);
static void pararRolagem(void);
static int arrModo;
static void cancelarToque(void) {
  pararRolagem();
  pararInercia();
  arrModo = 0;
  nDedos = dedosExcedentes = 0;
  toqueCancelado = 1;
  toqueAlvo.ok = 0;
  toqueLongo = 0;
#ifdef NV_TOUCH_UI
  toqueBorda = (Borda){0};
#endif
}

#ifdef NV_PONT_WEBOS
static SDL_bool (*cursorSistema)(SDL_bool) = NULL;
#endif

static Uint32 agoraMs(void) { return relogio ? relogio() : SDL_GetTicks(); }

void ponteiro_teste_relogio(Uint32 (*fn)(void)) { relogio = fn; }
void ponteiro_teste_janela(int w, int h) { janelaW = w; janelaH = h; }
void ponteiro_teste_toque(int ligado) { toqueDisponivel = ligado != 0; cancelarToque(); }
#ifdef NV_PONT_WEBOS
void ponteiro_teste_cursor_sistema(SDL_bool (*fn)(SDL_bool)) { cursorSistema = fn; }
#endif

// Test seam, read-only, INTENTIONAL in release: no code in src/ calls it (only tests/menuep.c and ponteiro_telas.c).
int ponteiro_teste_lista(const PonteiroAlvo **v) { if (v) *v = lista[pronto]; return nLista[pronto]; }

float ponteiro_x(void) { return px; }
float ponteiro_y(void) { return py; }
int ponteiro_ativo(void) { return visivel || toqueDisponivel; }

// See ponteiro.h. A touch counts as activity too: a finger on the screen is also a
// hand on the remote, and without this the bar vanished under a resting finger.
Uint32 ponteiro_last_motion(void) {
  return toqueUltimo > ultimoMov ? toqueUltimo : ultimoMov;
}

// INPUT DIAGNOSTICS (#99, second round). On the C9, notices 484/485 and the scroll wheel arrived, and NO movement or click. To find out what LG's SDL actually delivers, every non-key event goes to the log for 30 s after startup and for 30 s after each 484, with a cap so as not to flood it.
static Uint32 diagAte = 30000;
static int diagN;
static const char *nomeTipo(Uint32 t) {
  switch (t) {
    case SDL_MOUSEMOTION: return "MOUSEMOTION";
    case SDL_MOUSEBUTTONDOWN: return "MOUSEBUTTONDOWN";
    case SDL_MOUSEBUTTONUP: return "MOUSEBUTTONUP";
    case SDL_MOUSEWHEEL: return "MOUSEWHEEL";
    case SDL_FINGERDOWN: return "FINGERDOWN";
    case SDL_FINGERUP: return "FINGERUP";
    case SDL_FINGERMOTION: return "FINGERMOTION";
    case SDL_WINDOWEVENT: return "WINDOWEVENT";
    case SDL_SYSWMEVENT: return "SYSWMEVENT";
    case SDL_TEXTINPUT: return "TEXTINPUT";
    case SDL_TEXTEDITING: return "TEXTEDITING";
    case SDL_KEYDOWN: return "KEYDOWN";
    case SDL_KEYUP: return "KEYUP";
    default: return "?";
  }
}
void ponteiro_diag(const SDL_Event *e) {
  Uint32 agora = SDL_GetTicks();
  if (e->type == SDL_KEYDOWN &&
      (int)e->key.keysym.scancode == PONT_SC_CURSOR_SHOW) diagAte = agora + 30000;
  if (agora > diagAte || diagN >= 400) return;
  if (e->type == SDL_KEYDOWN || e->type == SDL_KEYUP) {
    int sc = (int)e->key.keysym.scancode;
    if (sc != PONT_SC_CURSOR_SHOW && sc != PONT_SC_CURSOR_HIDE &&
        e->key.keysym.sym != SDLK_RETURN) return;
  }
  if (e->type == SDL_MOUSEMOTION) {
    static int nMov;
    if (++nMov > 30) return;
  }
  diagN++;
  switch (e->type) {
    case SDL_MOUSEMOTION:
      printf("[ponteiro-diag] t=%u MOUSEMOTION win=%u which=%u x=%d y=%d rel=%d,%d estado=%u\n",
             agora, e->motion.windowID, e->motion.which, e->motion.x, e->motion.y,
             e->motion.xrel, e->motion.yrel, e->motion.state); break;
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
      printf("[ponteiro-diag] t=%u %s win=%u which=%u botao=%d x=%d y=%d\n",
             agora, nomeTipo(e->type), e->button.windowID, e->button.which,
             e->button.button, e->button.x, e->button.y); break;
    case SDL_MOUSEWHEEL: {
      int mx = -1, my = -1; Uint32 b = SDL_GetMouseState(&mx, &my);
      SDL_Window *f = SDL_GetMouseFocus();
      printf("[ponteiro-diag] t=%u MOUSEWHEEL win=%u which=%u x=%d y=%d estado_mouse=%d,%d botoes=%u foco=%p\n",
             agora, e->wheel.windowID, e->wheel.which, e->wheel.x, e->wheel.y,
             mx, my, b, (void *)f); break; }
    case SDL_FINGERDOWN: case SDL_FINGERUP: case SDL_FINGERMOTION:
      printf("[ponteiro-diag] t=%u %s x=%.3f y=%.3f\n", agora, nomeTipo(e->type),
             e->tfinger.x, e->tfinger.y); break;
    case SDL_WINDOWEVENT:
      printf("[ponteiro-diag] t=%u WINDOWEVENT sub=%d d1=%d d2=%d\n", agora,
             e->window.event, e->window.data1, e->window.data2); break;
    case SDL_KEYDOWN: case SDL_KEYUP: {
      int mx = -1, my = -1; SDL_GetMouseState(&mx, &my);
      printf("[ponteiro-diag] t=%u %s sc=%d sym=%d estado_mouse=%d,%d\n", agora,
             nomeTipo(e->type), (int)e->key.keysym.scancode, (int)e->key.keysym.sym, mx, my);
      break; }
    default:
      printf("[ponteiro-diag] t=%u tipo=0x%x (%s)\n", agora, e->type, nomeTipo(e->type));
  }
  fflush(stdout);
}

void ponteiro_iniciar(void) {
  cancelarToque();
  quadroSessaoPendente = 0;
  nLista[0] = nLista[1] = 0;
  listaRolagem[0] = listaRolagem[1] = NULL;
#ifdef NV_TOUCH_UI
  listaBorda[0] = listaBorda[1] = (Borda){0};
  toqueQuadroPronto = 0;
#endif
  visivel = 0;
  escondidoSeta = 0; sistemaEscondido = 0;
  memset(&hover, 0, sizeof hover);
#ifndef NV_ANDROID
  toqueDisponivel = SDL_GetNumTouchDevices() > 0;
#endif
  { SDL_Window *w = SDL_GL_GetCurrentWindow();
    int ww = 0, wh = 0, dw = 0, dh = 0;
    if (w) { SDL_GetWindowSize(w, &ww, &wh); SDL_GL_GetDrawableSize(w, &dw, &dh); }
    printf("[ponteiro] janela=%dx%d drawable=%dx%d toque=%d\n", ww, wh, dw, dh,
           SDL_GetNumTouchDevices()); }
#ifdef NV_PONT_WEBOS
  // dlopen(NULL) = the process itself: SDL is already loaded, and what we want to know is whether the FIRMWARE exports it. (RTLD_DEFAULT would require _GNU_SOURCE.)
  { void *eu = dlopen(NULL, RTLD_NOW);
    if (eu) *(void **)(&cursorSistema) = dlsym(eu, "SDL_webOSCursorVisibility"); }
  printf("[ponteiro] ShowCursor=%d\n", SDL_ShowCursor(SDL_QUERY));
  printf("[ponteiro] SDL_webOSCursorVisibility: %s\n",
         cursorSistema ? "presente" : "ausente");
  { SDL_bool (*painel)(int *, int *) = NULL;
    void *eu = dlopen(NULL, RTLD_NOW);
    int pw = 0, ph = 0;
    if (eu) *(void **)(&painel) = dlsym(eu, "SDL_webOSGetPanelResolution");
    if (painel) painel(&pw, &ph);
    printf("[ponteiro] painel=%dx%d\n", pw, ph); }
  fflush(stdout);
#endif
}

static void esconder(const char *porque) {
  if (!visivel) return;
  visivel = 0;
  hover.ok = 0;
  (void)porque;
#ifdef NV_PONT_WEBOS
  // Same gesture as RetroArch: arrow pressed, system cursor out too. Also applies to the "still" case: without this the system arrow would stay on screen with hover already off.
  if (cursorSistema) { cursorSistema(SDL_FALSE); sistemaEscondido = 1; }
#endif
}

// The cursor comes back (movement that cleared the threshold, a click, a legitimate 484).
static void reaparecer(void) {
  escondidoSeta = 0;
  if (!visivel) { visivel = 1; hover.ok = 0; }
#ifdef NV_PONT_WEBOS
  // We were the ones who hid the system arrow, so we give it back. (If the compositor already showed it on its own, asking again changes nothing.)
  if (sistemaEscondido && cursorSistema) cursorSistema(SDL_TRUE);
#endif
  sistemaEscondido = 0;
}

// Movement while hidden by the arrow: is it still tremor?
static int tremorDaSeta(Uint32 agora) {
  if (!escondidoSeta) return 0;
  if (agora - setaEm < PONT_SETA_JANELA_MS) return 1;
  if (!setaAncora || agora - setaMovEm > PONT_SETA_PAUSA_MS) {
    setaAncora = 1; setaAx = px; setaAy = py;
  }
  setaMovEm = agora;
  { float dx = px - setaAx, dy = py - setaAy;
    return dx * dx + dy * dy < PONT_SETA_LIMIAR * PONT_SETA_LIMIAR; }
}

static void primeiro(int tipo, const char *nome, int x, int y) {
  if (tipo < 0 || tipo >= 8 || logouTipo[tipo]) return;
  logouTipo[tipo] = 1;
  printf("[ponteiro] primeiro evento tipo=%s x=%d y=%d -> logico %.0f,%.0f\n",
         nome, x, y, px, py);
  fflush(stdout);
}

// Window to logical. The layout is ALWAYS 1920x1080; the window on the Mac may be smaller than that (small screen), and on the TV it is 1920x1080 anyway.
static void converter(Uint32 janelaId, int x, int y) {
  int w = janelaW, h = janelaH;
  if (w <= 0 || h <= 0) {
    SDL_Window *win = SDL_GetWindowFromID(janelaId);
    if (!win) win = SDL_GetMouseFocus();
    if (win) SDL_GetWindowSize(win, &w, &h);
    if (w <= 0 || h <= 0) { w = (int)NV_TELA_W; h = (int)NV_TELA_H; }
  }
  px = (float)x * NV_TELA_W / (float)w;
  py = (float)y * NV_TELA_H / (float)h;
  if (px < 0) px = 0;
  if (px > NV_TELA_W - 1) px = NV_TELA_W - 1;
  if (py < 0) py = 0;
  if (py > NV_TELA_H - 1) py = NV_TELA_H - 1;
}

int ponteiro_achar(const PonteiroAlvo *v, int n, float x, float y) {
  for (int i = n - 1; i >= 0; i--)
    if (x >= v[i].x && x < v[i].x + v[i].w && y >= v[i].y && y < v[i].y + v[i].h)
      return i;
  return -1;
}

static int mesmo(const Ident *id, const PonteiroAlvo *al) {
  return id->ok && id->focar == al->focar && id->ativar == al->ativar &&
         id->a == al->a && id->b == al->b;
}
static void guardar(Ident *id, const PonteiroAlvo *al) {
  id->ok = 1; id->focar = al->focar; id->ativar = al->ativar;
  id->a = al->a; id->b = al->b;
  id->cx = al->x + al->w * 0.5f; id->cy = al->y + al->h * 0.5f;
}

static void tecla(void (*entregar)(const SDL_Event *), Uint32 tipo, SDL_Keycode k) {
  if (!entregar) return; // a callback may have ended the opening on KEYDOWN
  SDL_Event t; SDL_zero(t);
  t.type = tipo; t.key.keysym.sym = k;
  t.key.state = tipo == SDL_KEYDOWN ? SDL_PRESSED : SDL_RELEASED;
  entregar(&t);
}

// Trail to check on the TV (/tmp/nuvio.log) without flooding the log: the first focus changes and clicks of the session, with the target and how many there were in the list.
static int nRastro;
static void rastro(const char *o_que, const PonteiroAlvo *al, int n) {
  if (nRastro >= 40) return;
  nRastro++;
  if (al) printf("[ponteiro] %s a=%d b=%d em %.0f,%.0f (alvo %.0f,%.0f %.0fx%.0f; %d alvos)\n",
                 o_que, al->a, al->b, px, py, al->x, al->y, al->w, al->h, n);
  else    printf("[ponteiro] %s sem alvo em %.0f,%.0f (%d alvos)\n", o_que, px, py, n);
  fflush(stdout);
}

static void mover(void) {
  const PonteiroAlvo *v = lista[pronto];
  int i = ponteiro_achar(v, nLista[pronto], px, py);
  if (i < 0 || mesmo(&hover, &v[i])) return;
  if (conteudoMexeuEm && agoraMs() - conteudoMexeuEm < PONT_ASSENTA_MS) return;
  guardar(&hover, &v[i]);
  if (v[i].focar) { rastro("foco", &v[i], nLista[pronto]); v[i].focar(v[i].a, v[i].b); }
}

static int dedoIndice(const SDL_TouchFingerEvent *e) {
  for (int i = 0; i < nDedos; i++)
    if (dedos[i].toque == e->touchId && dedos[i].dedo == e->fingerId) return i;
  return -1;
}

static int converterToque(const SDL_TouchFingerEvent *e) {
  if (!isfinite(e->x) || !isfinite(e->y)) return 0;
  // SDL already normalised by the window. The viewport fills the whole surface; DPI and a smaller window do not change the coordinate in the 1920x1080 layout.
  px = fminf(fmaxf(e->x, 0.0f) * NV_TELA_W, NV_TELA_W - 1.0f);
  py = fminf(fmaxf(e->y, 0.0f) * NV_TELA_H, NV_TELA_H - 1.0f);
  return 1;
}

// DRAGGING (#216, second round). A finger that passes the threshold stops being a tap and becomes one of these two gestures:
//   - SCROLL: the axis is decided at the threshold (the larger displacement), and each PONT_PASSO_* logical px walked becomes ONE arrow, like the wheel: the screen scrolls along the same path as the arrows, without knowing there was a finger. Phone "natural" direction: finger up = content up = arrow DOWN. Releasing at speed keeps moving (inertia), braking on its own. A layer with ponteiro_rolagem can capture: it receives the segments of the finger and the inertia directly, without converting distance into keys.
//   - TARGET DRAG: a target marked by ponteiro_alvo_arrastavel (the player's time bar) receives `ativar` on each movement, with ponteiro_x() updated and ponteiro_toque() = 1. It scrolls nothing.
#define PONT_PASSO_V      150.0f   // px logicos por seta, vertical
#define PONT_PASSO_H      210.0f   // px logicos por seta, horizontal
#define PONT_INERCIA_MIN  0.45f    // px/ms para a soltura ganhar inercia
#define PONT_INERCIA_PARA 0.06f    // px/ms abaixo disto a inercia acaba
#define PONT_INERCIA_TAU  260.0f   // ms: constante do freio exponencial
#define PONT_INERCIA_MAXP 2        // setas por quadro, no maximo
enum { ARR_NADA = 0, ARR_ROLA, ARR_ALVO, ARR_CONTINUO, ARR_CONSUMIDO, ARR_BORDA };
static int arrEixoY;
static float arrAcum, arrUltX, arrUltY, arrVel;
static Uint32 arrUltMs;
static PonteiroAlvo arrAlvo;
static int inercia;
static float inVel, inAcum;
static int inEixoY;
static Uint32 inUltMs;
static PonteiroRolagemFn arrRolagem, inRolagem;
static float inX, inY;
static void (*entregarToque)(const SDL_Event *);
static int porToque;   // 1 durante focar/ativar disparados por dedo

int ponteiro_toque(void) { return porToque; }
int ponteiro_tem_toque(void) { return toqueDisponivel; }
int ponteiro_ok_longo(void) { return okLongoToque; }

static void alvoPorToque(const PonteiroAlvo *al, int focar, int ativar) {
  porToque = 1;
  if (focar && al->focar) al->focar(al->a, al->b);
  if (ativar && al->ativar) al->ativar(al->a, al->b);
  porToque = 0;
}

// Anda o acumulado em setas. Positivo = o dedo andou para a direita/baixo.
static float rolarPassos(float acum, int eixoY, int teto) {
  float passo = eixoY ? PONT_PASSO_V : PONT_PASSO_H;
  int n = 0;
  while ((acum >= passo || acum <= -passo) && (!teto || n < teto)) {
    SDL_Keycode k = eixoY ? (acum > 0 ? SDLK_UP : SDLK_DOWN)
                          : (acum > 0 ? SDLK_LEFT : SDLK_RIGHT);
    acum += acum > 0 ? -passo : passo;
    if (entregarToque) {
      tecla(entregarToque, SDL_KEYDOWN, k);
      tecla(entregarToque, SDL_KEYUP, k);
    }
    n++;
  }
  return acum;
}

static int rolagemEntregar(PonteiroRolagemFn fn, int fase, int eixoY,
                           float delta, float velocidade, float x, float y) {
  PonteiroRolagem e = { fase, eixoY, delta, velocidade, x, y };
  int salvo = porToque, r;
  if (!fn) return 0;
  porToque = 1; r = fn(&e); porToque = salvo;
  return r;
}

static void encerrarInercia(int fase) {
  PonteiroRolagemFn fn = inRolagem;
  inRolagem = NULL;
  inercia = 0; inVel = inAcum = 0.0f;
  rolagemEntregar(fn, fase, inEixoY, 0.0f, 0.0f, inX, inY);
}
static void pararInercia(void) { encerrarInercia(PONT_ROL_CANCELAR); }
static void pararRolagem(void) {
  PonteiroRolagemFn fn = arrRolagem;
  arrRolagem = NULL;
  rolagemEntregar(fn, PONT_ROL_CANCELAR, arrEixoY, 0.0f, 0.0f, toqueX, toqueY);
}

static void invalidarToque(void) {
  if (inRolagem) pararInercia();
  if (!nDedos || toqueLongo) return;
  toqueCancelado = 1; pararRolagem(); arrModo = ARR_NADA; pararInercia();
}

void ponteiro_cancelar_toque(void) { cancelarToque(); }

void ponteiro_abrir_sessao(void) {
  // CANCEL still goes to the screen that is leaving. It remains the owner of the gesture here; only afterwards does the app clear its offsets and change the profile identity.
  cancelarToque();
  memset(dedos, 0, sizeof dedos);
  toqueAlvo = hover = ativarPendente = (Ident){0};
  toqueRolagem = NULL; toqueSemAlvos = 0;
  toqueX = toqueY = toqueUltX = toqueUltY = 0.0f; toqueDesde = 0;
  toqueParouInercia = okLongoToque = 0;
  arrEixoY = 0; arrAcum = arrUltX = arrUltY = arrVel = 0.0f; arrUltMs = 0;
  memset(&arrAlvo, 0, sizeof arrAlvo);
  inVel = inAcum = inX = inY = 0.0f; inUltMs = 0; inEixoY = 0;
  entregarToque = NULL;
  okPendente = voltarPendente = engolirCliqueSolto = engolirOkSolto = 0;
  cliqueEm = okTeclaEm = rodaEm = conteudoMexeuEm = 0;
  escondidoSeta = setaAncora = 0; setaEm = setaMovEm = 0;
  nLista[0] = nLista[1] = 0;
  memset(lista, 0, sizeof lista);
  listaRolagem[0] = listaRolagem[1] = NULL;
  quadroSessaoPendente = 1;
#ifdef NV_TOUCH_UI
  listaBorda[0] = listaBorda[1] = toqueBorda = (Borda){0};
  toqueQuadroPronto = 0;
#endif
  // Does not touch toqueDisponivel, janelaW/H, the clock or the compositor's cursor API: this is an input boundary, not a new device.
}

int ponteiro_cancelar_alvo(PonteiroFn focar) {
  if (!focar || nDedos != 1 || toqueCancelado || toqueLongo ||
      arrModo != ARR_NADA || !toqueAlvo.ok || toqueAlvo.focar != focar) return 0;
  cancelarToque();
  return 1;
}

// Until the threshold no OK has been delivered: dragging, another finger or a new layer may cancel without turning the release into a click. At the threshold the gesture is consumed and delivers a complete pair through the same route as the keyboard.
static void longoToque(Uint32 agora) {
  int i;
  PonteiroAlvo al;
  if (nDedos != 1 || dedosExcedentes || toqueCancelado || toqueLongo || toqueParouInercia ||
      arrModo != ARR_NADA || !entregarToque) return;
  i = ponteiro_achar(lista[pronto], nLista[pronto], toqueUltX, toqueUltY);
  if (i >= 0 && mesmo(&toqueAlvo, &lista[pronto][i])) {
    al = lista[pronto][i];
    if (!al.segurar && (!al.focar || al.ativar || al.arrasta)) return;
  } else if (toqueSemAlvos && nLista[pronto] == 0) {
    memset(&al, 0, sizeof al);
  } else {
    // Leaving the rectangle a bit can still become a drag. Only an identity that has vanished from the layer cancels the gesture; starting on empty space can also scroll.
    if (toqueAlvo.ok) {
      for (i = 0; i < nLista[pronto]; i++)
        if (mesmo(&toqueAlvo, &lista[pronto][i])) return;
      toqueCancelado = 1;
    } else if (toqueSemAlvos) toqueCancelado = 1;
    return;
  }
  if (agora - toqueDesde < NV_HOLD_MS) return;
  toqueLongo = 1;
  px = toqueUltX; py = toqueUltY;
  if (al.segurar) { porToque = 1; al.segurar(al.a, al.b); porToque = 0; }
  else alvoPorToque(&al, 1, 0);
  okLongoToque = 1;
  tecla(entregarToque, SDL_KEYDOWN, SDLK_RETURN);
  tecla(entregarToque, SDL_KEYUP, SDLK_RETURN);
  okLongoToque = 0;
}

static int eventoToque(const SDL_Event *e, void (*entregar)(const SDL_Event *)) {
  const SDL_TouchFingerEvent *t = &e->tfinger;
  int dedo = dedoIndice(t);
  Uint32 agora = agoraMs();
  toqueDisponivel = 1;
  toqueUltimo = agora ? agora : 1;
  entregarToque = entregar;
  if (e->type == SDL_FINGERDOWN) {
    if (dedo >= 0) return 1;
    // A new finger stops the list that is still moving: that is the gesture to stop scrolling.
    { int parou = inercia && inRolagem;
      pararInercia();
      if (!nDedos) toqueParouInercia = parou; }
    if (nDedos == PONT_DEDOS_MAX) { dedosExcedentes++; invalidarToque(); return 1; }
    dedos[nDedos++] = (Dedo){t->touchId, t->fingerId};
    if (nDedos > 1 || dedosExcedentes) { invalidarToque(); return 1; }
    toqueCancelado = !converterToque(t);
    toqueX = px; toqueY = py;
    toqueUltX = px; toqueUltY = py; toqueDesde = agora; toqueLongo = 0;
    arrUltX = px; arrUltY = py; arrUltMs = agora; arrVel = 0.0f; arrAcum = 0.0f;
    arrModo = ARR_NADA;
    toqueAlvo.ok = 0;
    toqueRolagem = listaRolagem[pronto];
#ifdef NV_TOUCH_UI
    toqueBorda = listaBorda[pronto];
    if (toqueX >= toqueBorda.largura) toqueBorda.ativar = NULL;
#endif
    toqueSemAlvos = nLista[pronto] == 0;
    if (!toqueCancelado) {
      int i = ponteiro_achar(lista[pronto], nLista[pronto], px, py);
      if (i >= 0) { guardar(&toqueAlvo, &lista[pronto][i]); arrAlvo = lista[pronto][i]; }
    }
    // Does not focus or deliver OK on DOWN: dragging must not open a title.
    return 1;
  }
  if (dedo < 0) {
    if (e->type == SDL_FINGERUP && dedosExcedentes) dedosExcedentes--;
    return 1;
  }
  if (!converterToque(t)) invalidarToque();
  else if (!toqueCancelado && !toqueLongo && nDedos == 1 && !dedosExcedentes) {
    toqueUltX = px; toqueUltY = py;
    float dx = px - toqueX, dy = py - toqueY;
    if (arrModo == ARR_NADA &&
        dx * dx + dy * dy > PONT_TOQUE_LIMIAR * PONT_TOQUE_LIMIAR) {
      if (toqueAlvo.ok && arrAlvo.arrasta) {
        arrModo = ARR_ALVO;
        alvoPorToque(&arrAlvo, 1, 0);
#ifdef NV_TOUCH_UI
      } else if (toqueBorda.ativar && toqueBorda.ativar == listaBorda[pronto].ativar &&
                 dx > fabsf(dy) * 1.5f) {
        arrModo = ARR_BORDA;
#endif
      } else {
#ifdef NV_TOUCH_UI
        // Mobile: with nothing scrollable here the drag stays consumed and
        // never becomes remote navigation or a release click. TV mode keeps
        // the drag-as-arrows behaviour.
        arrModo = layout_modo_mobile() ? ARR_CONSUMIDO : ARR_ROLA;
#else
        arrModo = ARR_ROLA;
#endif
        arrEixoY = fabsf(dy) >= fabsf(dx);
        arrAcum = 0.0f;
        arrUltX = toqueX; arrUltY = toqueY;
        if (toqueRolagem && toqueRolagem == listaRolagem[pronto]) {
          arrRolagem = toqueRolagem;
          if (rolagemEntregar(arrRolagem, PONT_ROL_INICIO, arrEixoY, 0.0f, 0.0f, toqueX, toqueY) &&
              !toqueCancelado && nDedos == 1) arrModo = ARR_CONTINUO;
          else arrRolagem = NULL;
        }
      }
    }
    if (arrModo == ARR_ROLA) {
      float d = arrEixoY ? py - arrUltY : px - arrUltX;
      Uint32 dt = agora - arrUltMs;
      arrAcum = rolarPassos(arrAcum + d, arrEixoY, 0);
      // Smoothed speed: the last segment weighs more, but a single isolated event (two in the same ms) does not become an infinite peak.
      if (dt > 0) arrVel = 0.6f * (d / (float)dt) + 0.4f * arrVel;
      arrUltX = px; arrUltY = py; arrUltMs = agora;
    } else if (arrModo == ARR_CONTINUO) {
      float d = arrEixoY ? py - arrUltY : px - arrUltX;
      Uint32 dt = agora - arrUltMs;
      if (d != 0.0f) {
        if (dt > 0) arrVel = 0.6f * (d / (float)dt) + 0.4f * arrVel;
        arrUltX = px; arrUltY = py; arrUltMs = agora;
        rolagemEntregar(arrRolagem, PONT_ROL_MOVER, arrEixoY, d, arrVel, toqueX, toqueY);
      }
    } else if (arrModo == ARR_ALVO) {
      alvoPorToque(&arrAlvo, 0, 1);
#ifdef NV_TOUCH_UI
    } else if (arrModo == ARR_BORDA && dx >= PONT_BORDA_PUXAR && dx > fabsf(dy) * 1.5f) {
      PonteiroBordaFn fn = toqueBorda.ativar;
      arrModo = ARR_CONSUMIDO;
      if (fn && fn == listaBorda[pronto].ativar) {
        porToque = 1; fn(); porToque = 0;
      }
#endif
    }
    longoToque(agora);
  }
  if (e->type != SDL_FINGERUP) return 1;
  // A second finger cancels the whole gesture, even if it leaves first.
  if (nDedos == 1 && !dedosExcedentes && !toqueCancelado && !toqueLongo && arrModo == ARR_ROLA) {
    // Still before release (more than 90 ms without moving) has no inertia.
    if (fabsf(arrVel) >= PONT_INERCIA_MIN && agora - arrUltMs < 90) {
      inercia = 1; inVel = arrVel; inAcum = arrAcum; inEixoY = arrEixoY; inUltMs = agora;
    }
  } else if (nDedos == 1 && !dedosExcedentes && !toqueCancelado && !toqueLongo && arrModo == ARR_CONTINUO) {
    PonteiroRolagemFn fn = arrRolagem;
    float vel = agora - arrUltMs < 90 ? arrVel : 0.0f;
    int continuar = fabsf(vel) >= PONT_INERCIA_MIN;
    arrRolagem = NULL;
    if (continuar) {
      inercia = 1; inRolagem = fn; inVel = vel; inEixoY = arrEixoY;
      inUltMs = agora; inX = toqueX; inY = toqueY;
    }
    rolagemEntregar(fn, PONT_ROL_SOLTAR, arrEixoY, 0.0f, vel, toqueX, toqueY);
    if (!continuar) rolagemEntregar(fn, PONT_ROL_FIM, arrEixoY, 0.0f, 0.0f, toqueX, toqueY);
  } else if (nDedos == 1 && !dedosExcedentes && !toqueCancelado && !toqueLongo &&
             !toqueParouInercia && arrModo == ARR_NADA) {
    int i = ponteiro_achar(lista[pronto], nLista[pronto], px, py);
    PonteiroAlvo al;
    if (i >= 0 && mesmo(&toqueAlvo, &lista[pronto][i])) {
      al = lista[pronto][i];
      rastro("toque", &al, nLista[pronto]);
      alvoPorToque(&al, 1, 1);
      if (!al.ativar && al.focar) {
        tecla(entregar, SDL_KEYDOWN, SDLK_RETURN);
        tecla(entregar, SDL_KEYUP, SDLK_RETURN);
      }
    } else if (toqueSemAlvos && nLista[pronto] == 0) {
      tecla(entregar, SDL_KEYDOWN, SDLK_RETURN);
      tecla(entregar, SDL_KEYUP, SDLK_RETURN);
    }
  }
  dedo = dedoIndice(t);  // the callback may have restarted the screen or input
  if (dedo < 0) return 1;
  memmove(dedos + dedo, dedos + dedo + 1, (size_t)(--nDedos - dedo) * sizeof *dedos);
  if (!nDedos && !dedosExcedentes) { toqueAlvo.ok = 0; arrModo = ARR_NADA; }
  return 1;
}

// Inercia da rolagem: chamada por quadro (ponteiro_quadro).
static void inerciaQuadro(Uint32 agora) {
  Uint32 dt;
  if (!inercia) return;
  dt = agora - inUltMs;
  if (dt > 100) dt = 100;   // a frozen frame does not become a jump of ten arrows
  inUltMs = agora;
  if (inRolagem) {
    PonteiroRolagemFn fn = inRolagem;
    float d = inVel * (float)dt;
    inVel *= expf(-(float)dt / PONT_INERCIA_TAU);
    if (!rolagemEntregar(fn, PONT_ROL_INERCIA, inEixoY, d, inVel, inX, inY) && inRolagem == fn)
      encerrarInercia(PONT_ROL_FIM);
    else if (inRolagem == fn && fabsf(inVel) < PONT_INERCIA_PARA) encerrarInercia(PONT_ROL_FIM);
    return;
  }
  inAcum += inVel * (float)dt;
  inVel *= expf(-(float)dt / PONT_INERCIA_TAU);
  inAcum = rolarPassos(inAcum, inEixoY, PONT_INERCIA_MAXP);
  if (fabsf(inVel) < PONT_INERCIA_PARA) pararInercia();
}

int ponteiro_evento(const SDL_Event *e, void (*entregar)(const SDL_Event *)) {
  Uint32 agora = agoraMs();
  if (quadroSessaoPendente &&
      (e->type == SDL_MOUSEMOTION || e->type == SDL_MOUSEBUTTONDOWN ||
       e->type == SDL_MOUSEBUTTONUP || e->type == SDL_MOUSEWHEEL ||
       e->type == SDL_FINGERDOWN || e->type == SDL_FINGERMOTION || e->type == SDL_FINGERUP))
    return 1;
  switch (e->type) {
    case SDL_FINGERDOWN: case SDL_FINGERMOTION: case SDL_FINGERUP:
#ifdef NV_TOUCH_UI
      if (e->tfinger.touchId == SDL_MOUSE_TOUCHID) return 1;
      // A finger replaces the mouse cursor, without disabling the touch targets.
      esconder("toque");
      if (!toqueQuadroPronto) return 1;
#endif
      return eventoToque(e, entregar);
    case SDL_APP_WILLENTERBACKGROUND:
      cancelarToque();
      return 0;
    case SDL_WINDOWEVENT:
#ifdef NV_TOUCH_UI
      if (e->window.event == SDL_WINDOWEVENT_RESIZED ||
          e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED) toqueQuadroPronto = 0;
#endif
      if (e->window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
          e->window.event == SDL_WINDOWEVENT_RESIZED ||
          e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED) cancelarToque();
      return 0;
    case SDL_MOUSEMOTION:
      if (e->motion.which == SDL_TOUCH_MOUSEID) return 1;
      // Casa (04/12/2026): on Android TV (Mi Box) a false movement arrives at 0,0 half a second after opening, with no mouse at all; the cursor appeared in the top-left corner until it slept. Before the first real movement, an event exactly at 0,0 does not wake the cursor.
      { static int movReal;
        if (!movReal) {
          if (e->motion.x == 0 && e->motion.y == 0) {
            printf("[ponteiro] movimento falso em 0,0 ignorado\n"); fflush(stdout);
            return 1;
          }
          movReal = 1;
        } }
      converter(e->motion.windowID, e->motion.x, e->motion.y);
      primeiro(0, "movimento", e->motion.x, e->motion.y);
      if (tremorDaSeta(agora)) return 1;
      ultimoMov = agora;
      reaparecer();
      mover();
      return 1;

    case SDL_MOUSEBUTTONDOWN: {
      if (e->button.which == SDL_TOUCH_MOUSEID) return 1;
      invalidarToque();
      converter(e->button.windowID, e->button.x, e->button.y);
      primeiro(1, "clique", e->button.x, e->button.y);
      ultimoMov = agora;
      reaparecer();
      if (e->button.button == SDL_BUTTON_RIGHT) {
        // There is no right button on the Magic Remote; on the Mac it is Back, which is what is missing for testing without a keyboard.
        tecla(entregar, SDL_KEYDOWN, SDLK_AC_BACK); voltarPendente = 1;
        return 1;
      }
      if (e->button.button != SDL_BUTTON_LEFT) return 1;
      if (okTeclaEm && agora - okTeclaEm < PONT_DEDUPE_MS) { engolirCliqueSolto = 1; return 1; }
      cliqueEm = agora;
      { const PonteiroAlvo *v = lista[pronto];
        int n = nLista[pronto];
        int i = ponteiro_achar(v, n, px, py);
        rastro("clique", i >= 0 ? &v[i] : NULL, n);
        ativarPendente.ok = 0;
        if (i >= 0 && v[i].ativar) { guardar(&ativarPendente, &v[i]); return 1; }
        // A target with neither function is a SHIELD: the body of a sheet absorbs the click on empty space instead of letting it fall through to the background that closes it.
        if (i >= 0 && !v[i].focar) return 1;
        if (i >= 0) {
          if (!mesmo(&hover, &v[i])) guardar(&hover, &v[i]);
          if (v[i].focar) v[i].focar(v[i].a, v[i].b);
        }
        // No target: it only counts as OK on a layer that registers nothing. On one that registers, clicking empty space must not trigger the focused item.
        if (i >= 0 || n == 0) {
          tecla(entregar, SDL_KEYDOWN, SDLK_RETURN);
          okPendente = 1;
        } }
      return 1;
    }

    case SDL_MOUSEBUTTONUP:
      if (e->button.which == SDL_TOUCH_MOUSEID) return 1;
      converter(e->button.windowID, e->button.x, e->button.y);
      if (voltarPendente && e->button.button == SDL_BUTTON_RIGHT) {
        voltarPendente = 0; tecla(entregar, SDL_KEYUP, SDLK_AC_BACK); return 1;
      }
      if (e->button.button != SDL_BUTTON_LEFT) return 1;
      if (engolirCliqueSolto) { engolirCliqueSolto = 0; return 1; }
      if (okPendente) { okPendente = 0; tecla(entregar, SDL_KEYUP, SDLK_RETURN); }
      if (ativarPendente.ok) {
        const PonteiroAlvo *v = lista[pronto];
        int i = ponteiro_achar(v, nLista[pronto], px, py);
        Ident id = ativarPendente;
        ativarPendente.ok = 0;
        if (i >= 0 && mesmo(&id, &v[i])) v[i].ativar(v[i].a, v[i].b);
      }
      return 1;

    case SDL_MOUSEWHEEL: {
      if (e->wheel.which == SDL_TOUCH_MOUSEID) return 1;
      invalidarToque();
      int dy = e->wheel.y, dx = e->wheel.x;
      primeiro(2, "rodinha", dx, dy);
      if (e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) { dy = -dy; dx = -dx; }
      // One step per tooth, with a brake: the Mac trackpad sends dozens of events per gesture and each would become an arrow.
      if (agora - rodaEm < PONT_RODA_MS) return 1;
      if (!dy && !dx) return 1;
      rodaEm = agora;
      { SDL_Keycode k = dy > 0 ? SDLK_UP : dy < 0 ? SDLK_DOWN
                      : dx > 0 ? SDLK_RIGHT : SDLK_LEFT;
        tecla(entregar, SDL_KEYDOWN, k);
        tecla(entregar, SDL_KEYUP, k); }
      return 1;
    }

    case SDL_KEYDOWN:
    case SDL_KEYUP: {
      int sc = (int)e->key.keysym.scancode;
      SDL_Keycode k = e->key.keysym.sym;
      if (sc == PONT_SC_CURSOR_SHOW || sc == PONT_SC_CURSOR_HIDE) {
        // System notice, not a key: no screen should see it.
        if (e->type == SDL_KEYDOWN) {
          primeiro(sc == PONT_SC_CURSOR_SHOW ? 3 : 4,
                   sc == PONT_SC_CURSOR_SHOW ? "cursor-mostrou" : "cursor-escondeu",
                   sc, 0);
          if (sc == PONT_SC_CURSOR_HIDE) {
            visivel = 1; esconder("sistema");
            // The system has already hidden its arrow: nothing to give back afterwards.
            sistemaEscondido = 0;
          } else if (escondidoSeta && agora - setaEm < PONT_SETA_JANELA_MS) {
            // The compositor relit its arrow with the tremor from whoever pressed the arrow: it stays hidden on our side and asks to erase its arrow again. The movement that clears the threshold gives it back.
#ifdef NV_PONT_WEBOS
            if (cursorSistema) { cursorSistema(SDL_FALSE); sistemaEscondido = 1; }
#endif
          } else if (escondidoSeta) {
            // 484 FAR FROM THE ARROW (#204): the hand took the controller. Erasing the system arrow here locked the pointer on the TV in the report (PowerVR BXE-4-32, 1.2 GB; log from 1.6.3 to 1.6.5): each 484 was answered with another erase (485 about 40 ms later), no movement arrived with the arrow erased, and the threshold never cleared: 12 attempts in one session, 0 clicks. In 1.6.1 (without this branch) the 485 came 0.5 to 17 s later. The system arrow stays; our hover keeps waiting for the threshold.
#ifdef NV_PONT_WEBOS
            if (sistemaEscondido && cursorSistema) cursorSistema(SDL_TRUE);
#endif
            sistemaEscondido = 0;
          } else { reaparecer(); ultimoMov = agora; hover.ok = 0; }
        }
        return 1;
      }
      if (e->type == SDL_KEYDOWN) invalidarToque();
      if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        if (e->type == SDL_KEYDOWN) {
          if (e->key.repeat) return engolirOkSolto;
          if (okPendente || (cliqueEm && agora - cliqueEm < PONT_DEDUPE_MS)) {
            engolirOkSolto = 1; return 1;
          }
          okTeclaEm = agora;
          return 0;
        }
        if (engolirOkSolto) { engolirOkSolto = 0; return 1; }
        return 0;
      }
      if (e->type == SDL_KEYDOWN &&
          (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT)) {
        // Every arrow rearms the window, even when the cursor is already hidden: whoever navigates arrow by arrow must not see the cursor come back between them.
        esconder("seta");
        escondidoSeta = 1; setaEm = agora; setaAncora = 0;
      }
      return 0;
    }
    default:
      return 0;
  }
}

void ponteiro_quadro(Uint32 agora) {
  nLista[escreve] = 0;
  listaRolagem[escreve] = NULL;
#ifdef NV_TOUCH_UI
  listaBorda[escreve] = (Borda){0};
#endif
  if (!inRolagem) inerciaQuadro(agora);
  // On webOS our own clock only counts with SDL_webOSCursorVisibility: it is that call which also hides the system arrow. Without it, turning hover off here would leave the arrow on screen without working; so the system's own sleep stays, and it notifies with the 485.
#ifdef NV_PONT_WEBOS
  if (!cursorSistema) return;
#endif
  if (visivel && agora - ultimoMov > PONT_DORME_MS && !okPendente) esconder("parado");
}

// Closes the frame: the list the drawing has just built becomes the one the events of the NEXT loop consult, which is what is on screen when the hand moves.
static void fecharQuadro(void) {
  Uint32 agora = agoraMs();
  pronto = escreve;
  escreve ^= 1;
  quadroSessaoPendente = 0;
  nLista[escreve] = 0;
  listaRolagem[escreve] = NULL;
#ifdef NV_TOUCH_UI
  listaBorda[escreve] = (Borda){0};
  toqueQuadroPronto = 1;
  if (nDedos && toqueBorda.ativar && toqueBorda.ativar != listaBorda[pronto].ativar) invalidarToque();
#endif
  if (nDedos && toqueRolagem && toqueRolagem != listaRolagem[pronto]) invalidarToque();
  if (inRolagem) {
    if (inRolagem != listaRolagem[pronto]) pararInercia();
    else inerciaQuadro(agora);
  }
  // Is the target hover focused still where it was?
  if (visivel && hover.ok) {
    const PonteiroAlvo *v = lista[pronto];
    int achou = 0;
    for (int i = nLista[pronto] - 1; i >= 0; i--)
      if (mesmo(&hover, &v[i])) {
        float cx = v[i].x + v[i].w * 0.5f, cy = v[i].y + v[i].h * 0.5f;
        if (fabsf(cx - hover.cx) > 3.0f || fabsf(cy - hover.cy) > 3.0f)
          conteudoMexeuEm = agora;
        hover.cx = cx; hover.cy = cy;
        achou = 1;
        break;
      }
    // Gone (scrolled out, or a sheet opened on top): a brake only, and the identity is dropped; kept, it would lock hover forever.
    if (!achou) { conteudoMexeuEm = agora; hover.ok = 0; }
  }
  longoToque(agora);
}

void ponteiro_alvo(float x, float y, float w, float h,
                   PonteiroFn focar, PonteiroFn ativar, int a, int b) {
  PonteiroAlvo *al;
  if (!ponteiro_ativo()) return;
  if (w <= 0 || h <= 0 || nLista[escreve] >= PONT_MAX_ALVOS) return;
  al = &lista[escreve][nLista[escreve]++];
  // Target registered from inside a magnified layer (gfx_escala): the list stores the REAL screen, the same one the cursor moves on.
  { float e = gfx_escala(); x *= e; y *= e; w *= e; h *= e; }
  al->x = x; al->y = y; al->w = w; al->h = h;
  al->focar = focar; al->ativar = ativar; al->a = a; al->b = b;
  al->arrasta = 0;
  al->segurar = NULL;
}

void ponteiro_alvo_faixa(float x, float y, float w, float h, float y0, float y1,
                         PonteiroFn focar, PonteiroFn ativar, int a, int b) {
  if (!ponteiro_ativo()) return;
  if (y < y0) { h -= y0 - y; y = y0; }
  if (y + h > y1) h = y1 - y;
  ponteiro_alvo(x, y, w, h, focar, ativar, a, b);
}

void ponteiro_alvo_arrastavel(void) {
  if (nLista[escreve] > 0) lista[escreve][nLista[escreve] - 1].arrasta = 1;
}

void ponteiro_alvo_segurar(PonteiroFn focar) {
  if (nLista[escreve] > 0) lista[escreve][nLista[escreve] - 1].segurar = focar;
}

void ponteiro_camada(void) {
  if (!ponteiro_ativo()) return;
  nLista[escreve] = 0;
  listaRolagem[escreve] = NULL;
#ifdef NV_TOUCH_UI
  listaBorda[escreve] = (Borda){0};
#endif
}

void ponteiro_rolagem(PonteiroRolagemFn fn) {
  if (!ponteiro_ativo()) return;
#ifdef NV_TOUCH_UI
  // TV keeps drag-as-arrows: no scroll capture outside Mobile mode.
  if (!layout_modo_mobile()) return;
#endif
  listaRolagem[escreve] = fn;
}
#ifdef NV_TOUCH_UI
void ponteiro_borda_esquerda(float largura, PonteiroBordaFn ativar) {
  if (ponteiro_ativo() && layout_modo_mobile()) listaBorda[escreve] = (Borda){fmaxf(0.0f, largura) * gfx_escala(), ativar};
}
int ponteiro_borda_registrada(void) { return layout_modo_mobile() && listaBorda[escreve].ativar != NULL; }
void ponteiro_borda_ativar(void) {
  if (!layout_modo_mobile() || !toqueQuadroPronto) return;
  PonteiroBordaFn fn = listaBorda[pronto].ativar;
  if (fn) fn();
}
#endif

void ponteiro_desenhar(void) {
  float g, d, sobre;
  if (!visivel) { fecharQuadro(); return; }
#ifdef NV_PONT_WEBOS
  // The arrow on webOS is the system one (main.c leaves SDL_ShowCursor on: without it the LG SDL delivers no movement). Drawing another would be a double cursor.
  fecharQuadro();
  return;
#endif
  // The cursor must not inherit the clip or the group fade of whoever drew last (the home rows leave both on).
  g = gfx_opacidade_grupo;
  gfx_opacidade_grupo = 1.0f;
  gfx_sem_recorte();
  sobre = ponteiro_achar(lista[escreve], nLista[escreve], px, py) >= 0 ? 1.0f : 0.0f;
  d = 26.0f + 6.0f * sobre;
  gfx_cor((GfxRect){ px - d * 0.5f - 3.0f, py - d * 0.5f - 1.0f, d + 6.0f, d + 6.0f },
          0.5f, 0, 0, 0, 0.45f);
  gfx_cor((GfxRect){ px - d * 0.5f, py - d * 0.5f, d, d }, 0.5f, 1, 1, 1, 0.96f);
  d -= 10.0f;
  gfx_cor((GfxRect){ px - d * 0.5f, py - d * 0.5f, d, d }, 0.5f,
          0.10f, 0.11f, 0.13f, 0.30f + 0.5f * sobre);
  gfx_opacidade_grupo = g;
  fecharQuadro();
}

