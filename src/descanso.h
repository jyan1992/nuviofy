// REST SCREEN (2.0): what appears when the screen stays still, on top of the black of the
// fade (esmaecer.h decides WHEN; this module decides WHAT).
//
//   SHOWCASE  one catalog title full screen, with a slow zoom, and the information coming
//             in one at a time: title (logo when there is one), year/duration/genre and
//             one line of the synopsis. Every DESC_ITEM_S the screen breathes in the dark
//             and changes. OK opens the title (only on the Home).
//   CLOCK     large hour in a thin numeral, date, the next premiere from the Agenda and a
//             line that fills up over the minute. The block moves slowly across the screen
//             (OLED: nothing stays on the same pixel).
//
// The update asks for the textures and chooses the titles; the drawing only reads GLuint.
// Empty catalog (or only artwork without background) falls back to the clock.
#ifndef NV_DESCANSO_H
#define NV_DESCANSO_H

#define DESC_ITEM_S      20.0f   // how long each title stays in the showcase
#define DESC_ENTRA_S      2.2f   // a arte sai do preto
#define DESC_SAI_S        1.6f   // and returns to black at the end
#define DESC_FILA_MAX      48    // titulos sorteados por sessao de descanso

// Fontes da vitrine (indices de V_DESCANSO_FONTE).
#define DESC_FONTE_CATALOGO 0
#define DESC_FONTE_LISTA    1    // na lista + em andamento ("Continuar")

// Once per frame, after esmaecer_quadro. `ativo` = esmaecer_descanso().
void descanso_quadro(unsigned agora, float dt, int ativo, int estilo, int fonte);
// Por cima do veu preto. Chamado por esmaecer_desenhar.
void descanso_desenhar(unsigned agora);
// Catalog index of the title in the showcase now, or -1 (clock, between two titles, or
// a title still coming out of the black).
int  descanso_indice_em_tela(void);
// OK in the showcase: stores the request; app.c consumes it and opens the title.
void descanso_pedir_abrir(void);
int  descanso_pedido_abrir(void);   // indice ou -1; CONSOME

// PURE (test): does the item pass the source's filter?
int  descanso_item_serve(int temFundo, int temTitulo, int naLista, int progresso,
                         int fonte);
// Position on the clock's route (0..1 on both axes) for the instant `s`.
void descanso_rota(float s, float *px, float *py);

#endif
