// System keyboard/dictation per platform. API and usage rule: entrada_texto.h.
//
// LG webOS (research and measurement of 01/10/2026)
//   The app uses the DEVICE's libSDL2. On the owner's C9 (webOS 4.5, Rockhopper
//   4.10.2) the file is /usr/lib/libSDL2-2.0.so.0.4.1, and its strings say
//   "lib32-libsdl2-webos/2.0.5-83.gld4tv": it is LG's SDL 2.0.5, not upstream.
//   MEASURED (strings of the binary on the TV): it has WebOSShowScreenKeyboard,
//   WebOSHideScreenKeyboard, WebOSIsScreenKeyboardShown, text_model_factory and
//   handlers TextModelEnter/Leave/KeySym/DeleteSurroundingText/
//   InputPanelState, plus "called text_model_activate". In other words, the stock
//   SDL hooks SDL_StartTextInput to the compositor's text_model (the same
//   protocol that the TV's MaliitServer serves). MEASURED on D1 (records 15988 and
//   16001, webos, Mali-G71): "[spotlight] lg sdl 2.0.5 osk=1 textinput=0":
//   SDL_HasScreenKeyboardSupport returns 1 on the TV.
//   MEASURED ON THE C9 (OLED65C9PSA, 01/10/2026, "ime:abrir" port + compositor capture
//   through com.webos.service.tv.capture/executeOneShot):
//     - SDL_StartTextInput opens LG's keyboard (QWERTY "POR", with the MICROPHONE
//       key, Enter, Limpar todos) in the lower half of the screen; SDL_IsScreenKeyboardShown
//       becomes 1 about 5 frames later.
//     - Confirmed text arrives as ONE SDL_TEXTINPUT with the whole word
//       (insertText "matrix" -> TEXTINPUT of 6 bytes; "x ção" -> 7 bytes,
//       correct UTF-8), WITHOUT a KEYDOWN for the letters. Deleting on the keyboard
//       arrives as KEYDOWN SDLK_BACKSPACE (scancode 42).
//     - The keyboard's Enter CLOSES the keyboard and does not send Return to the app;
//       the only sign is IsScreenKeyboardShown dropping. That is why on LG TS_EV_FIM
//       never says "confirmou".
//     - SDL_StopTextInput hides the keyboard.
//     - The text was injected through com.webos.service.ime/insertText (internal API,
//       root only): MaliitServer delivers it to the app through the same commit_string
//       as typing on the remote. I did NOT exercise typing with the real remote or the
//       microphone key myself.
//   MEASURED TRAP: today's Spotlight discards ASCII TEXTINPUT (it waits for the KEYDOWN,
//   which does not come on LG) and closes on Backspace in the empty field, so the consumer
//   MUST use texto_sistema_engole and this module's value.
//   Dictation: the TV's com.webos.service.voiceinput service is PRIVATE
//   (api-permissions.d: getDevices/startStreaming... under "private"); third-party apps
//   do not call it. TS_VOZ stays 0 on LG.
//
// Android: the same SDL_StartTextInput (Spotlight already used it). Dictation stays in
// Spotlight's android_ditado_*; here TS_VOZ stays 0.
//
// Samsung .wgt: tizen-shell.html has a hidden <input> and the function window.nvTexto.
// focus() from JS opens the IME because the use.keypad.without.useraction metadata is true
// by default (Samsung, "Keyboard/IME" guide). Done = keyCode 65376, Cancel = 65385. The JS
// keeps the value and a counter; texto_sistema_quadro reads both through EM_ASM (without
// calling the WASM from inside a JS event, which with ASYNCIFY can land in the middle of a
// sleep). The <input> serves typing and the microphone button of the searches;
// nvTexto.microfone says what the TV answered about the microphone.
//
// Samsung .tpk: the .NET host registers open/close through nv_tpk_texto_registrar
// (canary, Texto.cs) or only the microphone button through nv_tpk_voz_registrar
// (release, Voz.cs), and returns through nv_tpk_texto_valor/nv_tpk_texto_fim. An old host
// does not register: texto_sistema_disponivel() returns 0 and the app keyboard stays.
#include "entrada_texto.h"
#include "arteurl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#if defined(NV_WEBOS) || defined(NV_TEXTO_SDL_TESTE)
#include <signal.h>
#include <setjmp.h>
#endif
#ifdef NV_WEBOS
#include "webosver.h"
#endif

// #642 (webOS 26): the stock SDL IME call can bring down the whole app (system keyboard
// opens = crash). The protection below catches the signal inside the call and turns off
// the system keyboard for this session: the app's grid takes over (texto_sistema_disponivel -> 0)
// and the IME is not called again.
// The same applies to a keyboard that never appears (180 frames without OSK).
#if defined(NV_WEBOS) || defined(NV_TEXTO_SDL_TESTE)
static sigjmp_buf saltaIme;
// Armed PER THREAD: a signal on another thread must never jump onto this thread's stack
// (the saltaIme lives here); someone else's fault falls to the previous handler (queda.c).
static __thread volatile sig_atomic_t imeArmado;
static volatile sig_atomic_t imeQuebrou;
static const int imeSinais[5] = { SIGSEGV, SIGBUS, SIGABRT, SIGILL, SIGFPE };
static struct sigaction imeVelho[5];
static void sinalIme(int s, siginfo_t *si, void *ctx) {
  if (imeArmado) { imeArmado = 0; imeQuebrou = 1; siglongjmp(saltaIme, 1); }
  // A fault outside the call (another thread, installation or restoration of the handlers):
  // passes it on to the handler that was there. Returning here would make the fault repeat
  // forever, since SA_NODEFER does not block the signal.
  {
    int k;
    for (k = 0; k < 5; k++) if (imeSinais[k] == s) {
      struct sigaction *v = &imeVelho[k];
      if ((v->sa_flags & SA_SIGINFO) && v->sa_sigaction) { v->sa_sigaction(s, si, ctx); return; }
      if (!(v->sa_flags & SA_SIGINFO) && v->sa_handler &&
          v->sa_handler != SIG_DFL && v->sa_handler != SIG_IGN) { v->sa_handler(s); return; }
    }
    signal(s, SIG_DFL);
    raise(s);
  }
}
static void notaQueda(void) {
  printf("[texto] chamada de IME do sistema falhou (#642): o teclado do app assume\n");
  fflush(stdout);
}
// The 180-frame timeout only condemns the IME on webOS 26 (where it really dies). On older
// versions the keyboard may just be slow: the session falls back to the app keyboard this
// time, but TS_TECLADO is offered again later.
static int imeSemOskMata(void) {
#ifdef NV_TEXTO_SDL_TESTE
  extern int texto_teste_webos_major(void);
  return texto_teste_webos_major() >= 26;
#else
  return nv_webos_major() >= 26;
#endif
}
static int sdlImeVazio(void (*fn)(void)) {
  struct sigaction novo;
  int k;
  if (imeQuebrou) return -1;
  // The jump is valid BEFORE the handlers are installed and is disarmed before they are
  // restored: there is never a siglongjmp to an expired buffer.
  if (sigsetjmp(saltaIme, 1) == 0) {
    memset(&novo, 0, sizeof novo);
    novo.sa_sigaction = sinalIme;
    sigemptyset(&novo.sa_mask);
    novo.sa_flags = SA_SIGINFO | SA_NODEFER;
    for (k = 0; k < 5; k++) sigaction(imeSinais[k], &novo, &imeVelho[k]);
    imeArmado = 1;
    fn();
    imeArmado = 0;
  } else { notaQueda(); }
  for (k = 0; k < 5; k++) sigaction(imeSinais[k], &imeVelho[k], NULL);
  return imeQuebrou ? -1 : 0;
}
static SDL_Window *imeWin;
static int imeMostra;
static void medeMostra(void) { imeMostra = imeWin ? (int)SDL_IsScreenKeyboardShown(imeWin) : 0; }
static int sdlImeMostra(SDL_Window *w) {
  imeWin = w; imeMostra = 0;
  return sdlImeVazio(medeMostra) < 0 ? -1 : imeMostra;
}
static int imeQuebrado(void) { return imeQuebrou; }
#ifdef NV_TEXTO_SDL_TESTE
void texto_sistema_teste_reset(void) { imeQuebrou = 0; }
// NUVIO_TEXTO_CRASH=1: fault on the calling thread. =2: the test injects the fault on
// ANOTHER thread (the webOS SDL may touch the compositor outside the main thread,
// #642): someone else's fault must go on to the previous handler, not jump.
extern void texto_teste_crash_outro(void);
static void crashTeste(void) {
  const char *e = getenv("NUVIO_TEXTO_CRASH");
  if (e && *e == '2') { texto_teste_crash_outro(); return; }
  raise(SIGSEGV);
}
static int querCrash(void) { const char *e = getenv("NUVIO_TEXTO_CRASH"); return e && (*e == '1' || *e == '2'); }
#endif
#else
static int sdlImeVazio(void (*fn)(void)) { fn(); return 0; }
static int sdlImeMostra(SDL_Window *w) { return w ? (int)SDL_IsScreenKeyboardShown(w) : 0; }
#define imeQuebrado() 0
#endif

#define TS_MAX NV_ARTE_URL_MAX

static int aberto, viuTeclado, quadrosAberto;
static Uint32 tipoEv;
static char valor[TS_MAX];          // fio do app
static char lido[TS_MAX];           // o que texto_sistema_valor devolve

// Bridge pending items (any thread): protected by the spinlock and consumed in
// texto_sistema_quadro, on the app thread.
static SDL_SpinLock trava;
static char pendValor[TS_MAX];
static int pendTemValor, pendFim = -1;

#ifdef NV_TPK
typedef void (*FnTsAbrir)(const char *atual, int voz);
typedef void (*FnTsFechar)(void);
static FnTsAbrir hAbrir;
static FnTsFechar hFechar;
static int hFlags;
__attribute__((visibility("default")))
void nv_tpk_texto_registrar(FnTsAbrir abrir, FnTsFechar fechar, int flags) {
  hAbrir = abrir; hFechar = fechar; hFlags = flags;
  printf("[texto] host registrou o teclado do sistema (flags=%d)\n", flags);
  fflush(stdout);
}
__attribute__((visibility("default")))
void nv_tpk_texto_valor(const char *v) { texto_sistema_ponte_valor(v); }
__attribute__((visibility("default")))
void nv_tpk_texto_fim(int confirmou) { texto_sistema_ponte_fim(confirmou); }

// SEARCH MICROPHONE BUTTON (tizen-tpk/Voz.cs, release build). The host registers when it
// mounts the IME field and reports what the TV answered about the microphone (1 has one,
// 0 does not, -1 no answer). The text comes back through the same nv_tpk_texto_valor/_fim.
typedef void (*FnVoz)(void);
static FnVoz vIniciar, vParar;
static int vMic = -1;
static int abertoPeloMic;   // what is open came from the microphone button
__attribute__((visibility("default")))
void nv_tpk_voz_registrar(FnVoz iniciar, FnVoz parar, int microfone) {
  vIniciar = iniciar; vParar = parar; vMic = microfone;
  printf("[texto] host registrou o botao de microfone (microfone=%d)\n", microfone);
  fflush(stdout);
}
#endif

#if defined(NV_TPK) || defined(__EMSCRIPTEN__)
// SEARCH MICROPHONE BUTTON (.tpk and .wgt). The button opens Samsung's keyboard to use its
// microphone. In .wgt the field also opens the IME for typing. The setting "Botao de microfone
// na busca" (texto_sistema_mic_modo) decides with what the TV answered: Automatic only hides
// it on a TV that says it has NO microphone.
#define SAMSUNG_MIC 1
static int vModo = TS_MIC_AUTO;
static int micPermitido(void) {
  int tem, mic;
#ifdef NV_TPK
  tem = vIniciar != NULL; mic = -1; // #585: TV microphone capability does not detect the remote's mic.
#else
  // The shell answers once (the <input> and getCapability do not change).
  static int wTem = -1, wMic = -1;
  if (wTem < 0) {
    wTem = EM_ASM_INT({ return (typeof window !== "undefined" && window.nvTexto) ? 1 : 0; });
    if (wTem) wMic = EM_ASM_INT({ var m = window.nvTexto.microfone; return m === 0 || m === 1 ? m : -1; });
    printf("[texto] wgt: botao de microfone %s (microfone=%d)\n", wTem ? "possivel" : "sem campo", wMic);
    fflush(stdout);
  }
  tem = wTem; mic = wMic;
#endif
  if (!tem || vModo == TS_MIC_DESLIGADO) return 0;
  return vModo == TS_MIC_LIGADO || mic != 0;
}
#endif

static void copiar(char *dst, const char *src) {
  size_t n = 0;
  if (!src) src = "";
  while (src[n] && n + 1 < TS_MAX) n++;
  // does not leave half a UTF-8 sequence at the end of the cut
  if (src[n]) while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
  memcpy(dst, src, n);
  dst[n] = 0;
}

Uint32 texto_sistema_evento(void) {
  if (!tipoEv) {
    Uint32 t = SDL_RegisterEvents(1);
    tipoEv = t == (Uint32)-1 ? SDL_USEREVENT : t;
  }
  return tipoEv;
}

static void avisar(int codigo, int confirmou) {
  SDL_Event ev;
  SDL_zero(ev);
  ev.type = texto_sistema_evento();
  ev.user.code = codigo;
  ev.user.data1 = confirmou ? (void *)1 : NULL;
  SDL_PushEvent(&ev);
}

static void terminar(int confirmou, const char *porque) {
  if (!aberto) return;
  aberto = 0;
  printf("[texto] teclado do sistema fechou (%s%s)\n", porque, confirmou ? ", confirmou" : "");
  fflush(stdout);
  avisar(confirmou < 0 ? TS_EV_ERRO : TS_EV_FIM, confirmou > 0);
}

int texto_sistema_disponivel(void) {
#if defined(NV_TPK)
  return (hAbrir ? (TS_TECLADO | (hFlags & TS_VOZ)) : 0) | (micPermitido() ? TS_VOZ : 0);
#elif defined(__EMSCRIPTEN__)
  return (EM_ASM_INT({ return (typeof window !== "undefined" && window.nvTexto) ? 1 : 0; }) ? TS_TECLADO : 0)
       | (micPermitido() ? TS_VOZ : 0);
#elif defined(NV_ANDROID) || defined(NV_TEXTO_SDL_TESTE)
  return imeQuebrado() ? 0 : TS_TECLADO;
#elif defined(__linux__)
  return !imeQuebrado() && SDL_HasScreenKeyboardSupport() ? TS_TECLADO : 0;
#else
  return 0;
#endif
}

int texto_sistema_aberto(void) { return aberto; }

void texto_sistema_mic_modo(int modo) {
#ifdef SAMSUNG_MIC
  if (modo == vModo) return;
  vModo = modo;
  printf("[texto] botao de microfone: ajuste %d\n", modo);
  fflush(stdout);
#else
  (void)modo;
#endif
}

int texto_sistema_voz_pelo_teclado(void) {
#if defined(NV_TPK)
  return !hAbrir && micPermitido();
#elif defined(__EMSCRIPTEN__)
  return micPermitido();
#else
  return 0;
#endif
}

const char *texto_sistema_valor(void) {
  memcpy(lido, valor, sizeof lido);
  return lido;
}

void texto_sistema_abrir(const char *atual, int voz) {
  int tem = texto_sistema_disponivel(), peloMic = 0;
#if defined(NV_TPK)
  // Microphone button (Voz.cs): the voice is Samsung's keyboard, with no system keyboard
  // registered for typing.
  peloMic = voz && (tem & TS_VOZ) && !hAbrir;
#elif defined(__EMSCRIPTEN__)
  peloMic = voz && (tem & TS_VOZ);
#endif
  if (!peloMic && !(tem & TS_TECLADO)) return;
  if (!(tem & TS_VOZ)) voz = 0;
  copiar(valor, atual);
  SDL_AtomicLock(&trava); pendTemValor = 0; pendFim = -1; SDL_AtomicUnlock(&trava);
  aberto = 1; viuTeclado = 0; quadrosAberto = 0;
  printf("[texto] abrindo o teclado do sistema%s (%d bytes)\n",
         peloMic ? " pelo botao de microfone" : voz ? " com ditado" : "", (int)strlen(valor));
  fflush(stdout);
#if defined(NV_TPK)
  abertoPeloMic = peloMic;
  if (peloMic) vIniciar(); else hAbrir(valor, voz);
#elif defined(__EMSCRIPTEN__)
  EM_ASM({ try { window.nvTexto.abrir(UTF8ToString($0), $1); } catch (e) { console.warn("[texto] " + e); } }, valor, voz);
#else
  // #642: on webOS 26 this call can bring down the process; the fault becomes TS_EV_ERRO and
  // from then on the app keyboard is the only one here.
  if (sdlImeVazio(
#ifdef NV_TEXTO_SDL_TESTE
        querCrash() ? crashTeste : SDL_StartTextInput
#else
        SDL_StartTextInput
#endif
      ) < 0) terminar(-1, "ime-caiu");
#endif
}

void texto_sistema_fechar(void) {
  if (!aberto) return;
#if defined(NV_TPK)
  if (abertoPeloMic) vParar();
  else if (hFechar) hFechar();
#elif defined(__EMSCRIPTEN__)
  EM_ASM({ try { window.nvTexto.fechar(); } catch (e) {} });
#else
  sdlImeVazio(SDL_StopTextInput);
#endif
  terminar(0, "app");
}

#if !defined(NV_TPK) && !defined(__EMSCRIPTEN__)
// Apaga o ultimo caractere UTF-8.
static void apagarUltimo(void) {
  size_t n = strlen(valor);
  while (n > 0) {
    n--;
    if (((unsigned char)valor[n] & 0xC0) != 0x80) break;
  }
  valor[n] = 0;
}
#endif

static int teclaDeTexto(SDL_Keycode k) {
  return k == SDLK_BACKSPACE || (k >= 32 && k < 127);
}

int texto_sistema_engole(const SDL_Event *e) {
  if (!aberto) return 0;
  if (e->type == SDL_TEXTINPUT || e->type == SDL_TEXTEDITING) return 1;
  if (e->type == SDL_KEYDOWN || e->type == SDL_KEYUP) return teclaDeTexto(e->key.keysym.sym);
  return 0;
}

void texto_sistema_observar(const SDL_Event *e) {
  if (!aberto) return;
#if !defined(NV_TPK) && !defined(__EMSCRIPTEN__)
  // LG and Android: the text comes through the SDL events.
  if (e->type == SDL_TEXTINPUT) {
    size_t n = strlen(valor), m = strlen(e->text.text);
    printf("[texto] TEXTINPUT %d bytes\n", (int)m);
    if (n + m < TS_MAX) { memcpy(valor + n, e->text.text, m + 1); avisar(TS_EV_TEXTO, 0); }
    return;
  }
  if (e->type == SDL_TEXTEDITING) {
    printf("[texto] TEXTEDITING %d bytes start=%d len=%d\n", (int)strlen(e->edit.text), e->edit.start, e->edit.length);
    return;
  }
  if (e->type == SDL_KEYDOWN) {
    SDL_Keycode k = e->key.keysym.sym;
    printf("[texto] KEYDOWN sym=%d scancode=%d\n", (int)k, (int)e->key.keysym.scancode);
    if (k == SDLK_BACKSPACE) { apagarUltimo(); avisar(TS_EV_TEXTO, 0); }
    // ASCII letter/digit as KEYDOWN WITHOUT the paired TEXTINPUT: only Android does both, and
    // there TEXTINPUT arrives too, so there is nothing to add here.
    return;
  }
#else
  (void)e;
#endif
}

void texto_sistema_quadro(void) {
  int temValor, fim;
  char v[TS_MAX];
  if (!aberto) return;
  quadrosAberto++;
#ifdef __EMSCRIPTEN__
  {
    // window.nvTexto.seq goes up on every change; .fim is -1 (open), 0 or 1.
    static int seqVisto = -1;
    int seq = EM_ASM_INT({ var t = window.nvTexto; return t ? t.seq : -1; });
    if (seq >= 0 && seq != seqVisto) {
      seqVisto = seq;
      EM_ASM({ var t = window.nvTexto; stringToUTF8(t ? String(t.valor) : "", $0, $1); }, v, (int)sizeof v);
      texto_sistema_ponte_valor(v);
    }
    fim = EM_ASM_INT({ var t = window.nvTexto; return t ? t.fim : -1; });
    if (fim >= 0) { EM_ASM({ window.nvTexto.fim = -1; }); texto_sistema_ponte_fim(fim == 2 ? -1 : fim); }
  }
#endif
  SDL_AtomicLock(&trava);
  temValor = pendTemValor; pendTemValor = 0;
  if (temValor) memcpy(v, pendValor, sizeof v);
  fim = pendFim; pendFim = -1;
  SDL_AtomicUnlock(&trava);
  if (temValor && strcmp(v, valor)) {
    memcpy(valor, v, sizeof valor);
    printf("[texto] valor do sistema: %d bytes\n", (int)strlen(valor));
    avisar(TS_EV_TEXTO, 0);
  }
  if (fim >= 0) { terminar(fim == 2 ? -1 : fim, "system"); return; }
#if !defined(NV_TPK) && !defined(__EMSCRIPTEN__) && (defined(__linux__) || defined(NV_TEXTO_SDL_TESTE))
  // LG/Android: closed from outside (Back on the TV keyboard)? Only after the keyboard was seen
  // open, and with some slack for it to come up.
  {
    SDL_Window *w = SDL_GetKeyboardFocus();
    int mostra = sdlImeMostra(w);
    if (mostra < 0) { terminar(-1, "ime-caiu"); return; }
    if (mostra && !viuTeclado) {
      viuTeclado = 1;
      printf("[texto] teclado do sistema na tela (quadro %d)\n", quadrosAberto);
      fflush(stdout);
    }
    if (viuTeclado && !mostra) { sdlImeVazio(SDL_StopTextInput); terminar(0, "osk-oculto"); }
    else if (!viuTeclado && quadrosAberto == 180) {
      printf("[texto] 180 quadros e SDL_IsScreenKeyboardShown ainda 0 (janela=%p)\n", (void *)w);
      fflush(stdout);
#if defined(NV_WEBOS) || defined(NV_TEXTO_SDL_TESTE)
      // #642: 3 s without the keyboard = IME dead for this session (webOS 26). Declared failure:
      // the owner drops the system and the app's grid takes over. Only webOS 26 condemns the IME
      // for good; on older ones it may just be slow.
      if (imeSemOskMata()) { imeQuebrou = 1; notaQueda(); }
      terminar(-1, "ime-sem-osk");
#endif
    }
  }
#endif
}

void texto_sistema_ponte_valor(const char *v) {
  SDL_AtomicLock(&trava);
  copiar(pendValor, v);
  pendTemValor = 1;
  SDL_AtomicUnlock(&trava);
}

void texto_sistema_ponte_fim(int confirmou) {
  SDL_AtomicLock(&trava);
  pendFim = confirmou < 0 ? 2 : confirmou ? 1 : 0;
  SDL_AtomicUnlock(&trava);
}
