// TIME MARKS: a named stamp, with the millisecond at which it happened.
//
// It exists because "it's very slow" cannot be answered by looking at the screen.
// The FPS report gives the cost of one FRAME; what was missing was the cost of a
// JOURNEY: from startup until the home has content, from the key press until the
// text settles, from "Reproduzir" until the video starts. These are tens of seconds
// spread across different threads, and none of them shows up in a frame number.
//
// The output goes to /tmp/nuvio-marcos.txt because on the device the standard
// output of the app launched by applicationManager doesn't reach anywhere readable,
// the same reason /tmp/nuvio-fps.txt already exists.
//
// Cheap on purpose: one fprintf per event, and there are a few dozen per session.
// Do not instrument per frame with this.
#ifndef NV_MARCO_H
#define NV_MARCO_H

// Carimba `nome` com os ms decorridos desde marco_iniciar(). Seguro de chamar
// de qualquer fio.
void marco(const char *nome);

// Resets the clock and starts the file over. Called once, at the start of main.
void marco_iniciar(void);

#endif
