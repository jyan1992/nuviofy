// THE NEWS CARD OF THE CURRENT VERSION, one engine, one content per version.
//
// UP TO 2.0.2 each version had its own novidadesXXX.c (500 to 700 lines,
// copy of the previous one) and about eight hooks in app.c. From here on the drawing, the pages, the buttons, the focus, the Magic Remote pointer, the animation and the "already seen" mark live here (novidades_cartao.c), and what changes with each release lives in a CONTENT file: src/novidades/<versao>.inc (title, subtitle, groups of changes and the preview scenes). app.c ALWAYS calls these functions; the next version swaps the .inc included in novidades_cartao.c and nothing else.
//
// THE LOOK is that of 2.0.2 (approved): the live preview on the left, the changes in groups on the right, the buttons in the bottom corner and, at the end, "Apoie o projeto" with the QRs (apoio.h). When the list does not fit on one page, the engine breaks by GROUP into more pages (heights measured and stored when opening/changing language).
// With no scenes, it uses a centred column, with no preview, with height from the list.
//
// WHEN IT OPENS: once per version, on the Home when ready, with no player or title page on top (novcartao_decidir), for whoever ALREADY saw the 2.0 guide. Whoever is still going to see the guide (new install or coming from 1.x) gets the guide and this mark recorded. When deciding, it also records the marks of the old cards (2.0.1, 2.0.2): they never open after this one.
#ifndef NV_NOVIDADES_CARTAO_H
#define NV_NOVIDADES_CARTAO_H
#include <SDL2/SDL.h>

// The platforms of a group, item or scene (0 = all).
#define NOV_LG       0x1u
#define NOV_TPK      0x2u   // Samsung .tpk (nativo)
#define NOV_WGT      0x10u  // Samsung .wgt (WebAssembly)
#define NOV_SAMSUNG  (NOV_TPK | NOV_WGT)
#define NOV_ANDROID  0x4u
#define NOV_OUTRAS   0x8u   // Mac/Linux de desenvolvimento

// Folder of the package art (the same as app_iniciar): preview backgrounds, no network.
void novcartao_dir(const char *dirArte);
// Call on every frame, BEFORE novidades202/201/20_primeira_vez. It only decides with the Home ready and nothing on top (`homePronta` already says tela == Home); with the player or the title page open it waits, without spending the decision.
void novcartao_decidir(int homePronta, int playerAberto, int detalheAberto);
int  novcartao_aberto(void);
void novcartao_abrir(void);
void novcartao_evento(const SDL_Event *e);
void novcartao_atualizar(float dt, Uint32 agora);
void novcartao_desenhar(Uint32 agora);

const char *novcartao_versao(void);    // "2.0.7"
const char *novcartao_arquivo(void);   // a marca de "ja visto" desta versao

// ---- Para a captura e os testes.
int  novcartao_pagina(void);        // 0.. paginas de novidades, depois "Apoie o projeto"
int  novcartao_paginas(void);       // total, contando a de apoio
int  novcartao_foco(void);
int  novcartao_previa_pronta(void); // as artes da previa carregaram
int  novcartao_cenas(void);         // cenas visiveis nesta plataforma
int  novcartao_itens_visiveis(void);
// Skips the preview clock to `seg` seconds (scene and moment within it).
void novcartao_teste_relogio(float seg);
// Scene `i` (of the visible ones) starts at which second of the cycle.
float novcartao_teste_inicio_cena(int i);
void novcartao_teste_esquecer(void);       // a decisao volta a valer
void novcartao_teste_plataforma(unsigned p); // 0 = a do binario
float novcartao_teste_folga(void);   // rodape - fim da lista, pior pagina desenhada
int  novcartao_teste_cortadas(void); // frases com reticencias, ultimo quadro
int  novcartao_teste_desenhados(void); // itens realmente desenhados, ultimo quadro
float novcartao_teste_altura_item(int i); // altura reservada do i-esimo visivel
float novcartao_teste_vao_min(void); // actual gaps between items of the same group
float novcartao_teste_vao_max(void);
int novcartao_teste_discord(void); // QR desenhado no ultimo quadro
// Turns on the measurement of multi-line phrases (costs an invisible block per phrase).
void novcartao_teste_medir(int sim);
#endif
