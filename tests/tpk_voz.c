// MICROPHONE BUTTON in the .tpk (tizen-tpk/Voz.cs <-> src/entrada_texto.c): the
// button opens the Samsung keyboard only to use its microphone; the app's keyboard
// remains the one for searches. The fake host here does what Voz.cs does,
// and the test checks what Busca and Spotlight see through sistexto.h:
//   - no host registered (TV without microphone): no button;
//   - registered: button YES, system keyboard for typing NO;
//   - OK on the button opens the Samsung keyboard; the field says "Aperte o microfone
//     do controle e fale." (not "Ouvindo…": the keyboard is not listening yet);
//   - the keyboard covers the screen: the middle text of the way does NOT reach the field
//     (nothing is searched underneath it); only the final one, whole, with Concluido
//     (ST_FIM); Back cancels without touching the field; in both cases the notice goes away.
//   bash tests/tpk_voz.sh
#include "sistexto.h"
#include "entrada_texto.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef void (*Fn)(void);
void nv_tpk_voz_registrar(Fn iniciar, Fn parar, int microfone);
void nv_tpk_texto_valor(const char *v);
void nv_tpk_texto_fim(int confirmou);

const char *desc_tmdb_idioma(void) { return "pt-BR"; }
int ajustes_teclado_android(void) { return 0; }

static int iniciou, parou, valorRecebido;
static void hIniciar(void) { iniciou++; }
static void hParar(void) { parou++; }

// The app loop: frame + events for whoever has the field.
static int ler(int dono, char *t, size_t n) {
  SDL_Event e;
  texto_sistema_quadro();
  while (SDL_PollEvent(&e)) st_evento(&e);
  return st_ler_valor(dono, t, n, &valorRecebido);
}

static const char *HINT = "Aperte o microfone do controle e fale.";

int main(void) {
  char t[256];
  int r;
  assert(SDL_Init(SDL_INIT_EVENTS) == 0);
  st_teste_ligar(0);

  // TV without microphone: the host does not register, the button does not exist.
  assert(!st_voz_disponivel() && !st_ime_disponivel());
  assert(!st_voz_iniciar(ST_BUSCA));

  // AJUSTE "Botao de microfone na busca" contra o que a TV respondeu.
  // #585: TV microphone capability does not describe the remote's mic.
  // Automatic must keep the registered Samsung keyboard reachable.
  nv_tpk_voz_registrar(hIniciar, hParar, 0);
  texto_sistema_mic_modo(TS_MIC_AUTO);
  assert(st_voz_disponivel() && texto_sistema_voz_pelo_teclado());
  texto_sistema_mic_modo(TS_MIC_LIGADO);   assert(st_voz_disponivel());
  texto_sistema_mic_modo(TS_MIC_DESLIGADO); assert(!st_voz_disponivel());
  // TV without a response: Automatico shows (the keyboard remains useful).
  nv_tpk_voz_registrar(hIniciar, hParar, -1);
  texto_sistema_mic_modo(TS_MIC_AUTO);     assert(st_voz_disponivel());
  // TV with microphone: Automatico shows, Desligado hides.
  nv_tpk_voz_registrar(hIniciar, hParar, 1);
  texto_sistema_mic_modo(TS_MIC_DESLIGADO); assert(!st_voz_disponivel() && !st_voz_iniciar(ST_BUSCA));
  texto_sistema_mic_modo(TS_MIC_AUTO);

  // Registered: the button exists; typing stays on the app's keyboard, and the
  // modal keyboard (keys, names) is left without "Falar".
  assert(st_voz_disponivel() && texto_sistema_voz_pelo_teclado());
  assert(!st_ime_disponivel());
  assert(!st_ime_abrir(ST_BUSCA, "", 64));

  // OK on the button: Samsung keyboard open, waiting for the microphone of the remote.
  assert(st_voz_iniciar(ST_BUSCA) && iniciou == 1);
  assert(texto_sistema_voz_pelo_teclado());
  assert(st_estado() == ST_DIGITANDO && st_dono() == ST_BUSCA);
  assert(!strcmp(st_aviso(), HINT));
  // Speech arrives through the keyboard, but stays with it while it covers the screen.
  nv_tpk_texto_valor("o poderoso");
  r = ler(ST_BUSCA, t, sizeof t);
  assert(r == ST_NADA && !t[0] && !valorRecebido);
  assert(!strcmp(st_aviso(), HINT));
  nv_tpk_texto_valor("o poderoso chefão");
  r = ler(ST_BUSCA, t, sizeof t);
  assert(r == ST_NADA);
  // Concluido: so agora o texto inteiro entra (e a busca roda).
  nv_tpk_texto_fim(1);
  r = ler(ST_BUSCA, t, sizeof t);
  assert(r == ST_FIM && !strcmp(t, "o poderoso chefão") && valorRecebido);
  assert(st_estado() == ST_PARADO && !texto_sistema_aberto());
  assert(!st_aviso()[0]);                 // o aviso some com o teclado

  // Back on the Samsung keyboard after speaking: cancelled, nothing reaches the
  // field, notice goes away.
  assert(st_voz_iniciar(ST_SPOT) && iniciou == 2 && !strcmp(st_aviso(), HINT));
  nv_tpk_texto_valor("matrix");
  nv_tpk_texto_fim(0);
  r = ler(ST_SPOT, t, sizeof t);
  assert(r == ST_CANCELOU && !t[0] && !valorRecebido && st_estado() == ST_PARADO && !st_aviso()[0]);

  // The app's keyboard after the button: the text arrives normally again
  // (the lock of "only the final" was only for the microphone session).
  st_teste_ligar(1);
  assert(st_ime_abrir(ST_BUSCA, "", 64));
  st_teste_evento("Tabc");
  r = ler(ST_BUSCA, t, sizeof t);
  assert(r == ST_TEXTO && !strcmp(t, "abc") && valorRecebido);
  // Integration: an empty edit followed by Back still counts as received text.
  st_teste_evento("T");
  st_teste_evento("X");
  r = ler(ST_BUSCA, t, sizeof t);
  assert(r == ST_CANCELOU && !t[0] && valorRecebido);
  st_fechar(ST_BUSCA);
  st_teste_ligar(0);

  // Back on the screen while the keyboard is open: the app closes, the host hides.
  assert(st_voz_iniciar(ST_BUSCA) && iniciou == 3);
  st_fechar(ST_BUSCA);
  assert(parou == 1 && !texto_sistema_aberto() && st_estado() == ST_PARADO && !st_aviso()[0]);
  r = ler(ST_SPOT, t, sizeof t);          // the end of the closing does not leak
  assert(r == ST_NADA);

  // Host startup failure must survive the bridge as visible feedback.
  assert(st_voz_iniciar(ST_BUSCA));
  nv_tpk_texto_fim(-1);
  r = ler(ST_BUSCA, t, sizeof t);
  assert(r == ST_CANCELOU && st_estado() == ST_PARADO);
  assert(st_aviso()[0] && !valorRecebido && !texto_sistema_aberto());

  SDL_Quit();
  puts("PASS: tpk_voz (botao abre o teclado da Samsung; teclado do app intacto)");
  return 0;
}
