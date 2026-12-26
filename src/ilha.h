#include "arteurl.h"
// ISLAND: the clock at the top of the screen, in a pill, that OPENS for notices.
//
// Owner's request (01/10/2026): "dynamic island in the iOS style". At rest the
// pill shows the time; when the app has something to say (a new notice in the inbox,
// an error, a reminder, a new version, an update downloading) the SAME pill grows
// with a spring, swaps its content for an icon + a short sentence and, once the deadline
// passes, shrinks back to the clock. One single place for the app to speak, instead of each
// thing opening its own card in a different corner.
//
// WHAT IT DOES NOT DO: inside the player, the pill is drawn by plrilha.c (the SAME
// pill, in the same corner, with the time and the title's "ends at", and the small
// components of the player born from it, Glass UI, 03/10); app.c draws THIS one only
// with the player closed. It does not take the keyboard outside the modal (the BLUE/CH+
// of the inbox stays in avisos_evento; the modal's, see below) and it is not a full-screen
// layer: it is a small shadow, a pill and the text, even during the spring, and the modal is the same
// pill grown.
//
// FOUR CONTENTS, by priority: notice (short queue, one at a time) >
// activity (something in progress, renewed every frame by whoever has it) >
// card (live activity / premiere, beside the clock, only with it) >
// clock (only where app.c said it fits: ilha_relogio_visivel).
//
// MAIN THREAD for everything.
#ifndef NV_ILHA_MODULO_H
#define NV_ILHA_MODULO_H
#include <SDL2/SDL.h>
#include "gfx.h"

enum { ILHA_INFO = 0, ILHA_OK, ILHA_ERRO, ILHA_ACENTO };

// Short notice. `chave` identifies the notice: repeating the key of the one on
// screen replaces the text IN PLACE (the pill re-morphs) and renews the deadline, instead of
// joining the queue again; NULL/"" = a standalone notice. `icone` is an icon name from
// art/icones (NULL = the one for the type). `ms` counts from the first frame in which
// it appears. `tecla` = 1 draws the inbox key (BLUE disc / CH+) with "abre" at the right tip.
void ilha_avisar(const char *chave, int tipo, const char *icone,
                 const char *texto, unsigned ms, int tecla);
// Closes the previous opening: removes notices, cards, activity and private requests.
// Keeps the device's identified notices (update/fall/network) and the clock's position
// setting. Does not cancel an update in progress.
void ilha_abrir_sessao(void);
// Removes the notice with this key from the screen and from the queue (e.g. the inbox was opened).
void ilha_retirar(const char *chave);
// 1 while the notice with this key is on the screen or in the queue.
int  ilha_tem(const char *chave);
// 1 when a notice with this key APPEARED in the pill (first frame on screen, with nothing covering it)
// since the last question; the answer is consumed.
// This is the real "already said": whoever marks an event as seen on disk
// (avisodisp) asks here, and not at the moment it sent the notice: a
// notice that the queue discarded, or that expired under the panel, was not read.
int  ilha_mostrou(const char *chave);

// --- PRIORITY, COUNTER AND THE INBOX (mockup approved on 02/10) ------------------
//
// THE QUEUE WAS FIFO, and an error waited behind three informational notices: up to
// 4 x 20 s if they were inbox toasts (mapa.md, section 10). Now:
//   - P1 (an error that stops the person) JUMPS THE QUEUE: it comes in right away, and what was on
//     screen goes back to the front of the queue and reappears later, with its full deadline
//     (the inbox one does not: it stays in the notices list);
//   - within the same priority, arrival order;
//   - with two or more waiting, the pill shows "+N" at the tip;
//   - the INBOX notices (group = 1) do not pass one by one: the first one states the subject
//     ("Ana recommended Fallout"); if another arrives while it is still waiting, those waiting
//     become ONE, "N new notices", which opens the inbox.
// Priority 0 = by type: ERROR is P1, ACCENT is P2, OK and INFO are P3.
enum { ILHA_P1 = 1, ILHA_P2, ILHA_P3 };

// GENERIC MODAL: the same pill grown (the "the pill grows" of the cards),
// with 1 to 3 buttons and, in place of the 16:9 artwork, someone's FACE (friend request)
// or an ICON on a tile (new version, Trakt, owner's notice). All fields are optional except `titulo`
// and one button; empty = the line disappears.
#define ILHA_MODAL_BOTOES 3
typedef struct {
  char kicker[80];          // small uppercase line above the title
  char titulo[160];         // grande (a "logo" do modal)
  char linha[160];          // just below the title ("Série · 2022 · IMDb 8,7")
  char nota[120];           // faded, just below ("Você está na 1.7.1")
  char texto[420];          // corrido, ate 3 linhas (bio, explicacao)
  char fala[240];           // quote with a line on the left (the friend's message)
  char lista[3][96];        // bulleted items (release notes)
  char chips[3][32];        // generos, em pilulas
  char estado[80];          // at the bottom of the column ("há 12 min")
  char rodape[120];         // to the right of the buttons ("Recusar não avisa a pessoa.")
  char arte[NV_ARTE_URL_MAX];          // 480x270; with `rosto`, it goes in the corner of the artwork
  char rosto[256];          // avatar URL (empty = only the initial from rostoNome)
  char rostoNome[64];
  char icone[32];           // no artwork and no face: 150 tile with this icon
  int  tipo;                // the corner light (ILHA_ERRO on Trakt), as in the pill
  int  salvos;              // 1 = "Salvos ›" at the tip, as in the cards
  int  nBotoes;
  char botao[ILHA_MODAL_BOTOES][40];       // rotulo JA traduzido
  char botaoIcone[ILHA_MODAL_BOTOES][32];  // "" = sem icone
  // THE CLOCK ISLAND GROWN (mockup of the record, frame 14): 880 wide,
  // a 64 header with the icon, the `kicker` and the time, and below it the title, text
  // and buttons, with no tile. The previous session's fall uses it.
  int  cabecalho;
  // RESULT (poll, N3): with `resultado` = 1, `lista[i]` becomes a result row: text, `pct[i]` (0..100) at the tip and a 6 px track; `escolha`
  // (1..3, 0 = none) highlights the person's option.
  int  resultado;
  int  pct[3];
  int  escolha;
} IlhaModal;

// The full notice. `texto` accepts EMPHASIS: the stretch between two ILHA_FORTE is set in bold
// (the person's name, the title). Use ilha_forte to wrap the argument, never the translated format.
#define ILHA_FORTE "\x02"
typedef struct {
  const char *chave;
  int tipo;
  const char *icone;        // NULL = the one for the type; ignored with face/cover
  const char *texto;
  unsigned ms;
  int tecla;                // 1 = the BLUE key with "abre" (becomes 1 on its own with a modal)
  int prior;                // ILHA_P1..P3; 0 = pelo tipo
  int grupo;                // 1 = item da central (ver acima)
  const char *rosto;        // avatar 36 (url; "" = a inicial de rostoNome)
  const char *rostoNome;
  const char *capa;         // mini capa 30x44; com rosto vira o "duo"
  const char *meta;         // suffix shown after the sentence ("T2E4")
  int vivo;                 // ponto vermelho de "agora"
  int cartao;               // BLUE opens this card's modal (ILHA_VIVO + 1 ...); 0 = no
  const IlhaModal *modal;   // BLUE opens this modal; NULL = no
  // TWO-LINE NOTICE (Glass UI v2, 03/10: the update one, mockup
  // ajustes-v2 "v2-upd-aviso"/"v2-upd-em-dia"). With `titulo` the pill is
  // 84 high: the icon on a 56 disc in the type's colour at 22%, `titulo` in
  // 26/700 and `texto` below in 20, faded. With `kicker` (no title) the disc
  // is 40 and the mark in capitals, in the type's colour, goes above the `texto`
  // in 26/600 ("EM DIA"). NULL in both = the usual one-line notice.
  const char *titulo;
  const char *kicker;
  const char *dica;         // label beside the key in place of "abre"
  // Casa (2026-12-15): what to say INSTEAD of key + dica when the remote has no CH+/BLUE (teclach.h), e.g. the
  // Settings path of the update. NULL = nothing, as before (the key alone is hidden on such remotes).
  const char *dicaSemTecla;
  // 1 = the key (BLUE/CH+, or the click) DELIVERS the notice to whoever placed it, with no
  // modal: ilha_aviso_pediu returns 1 with the key, and the notice leaves the queue.
  int acao;
  // 1 = the pill grows to the modal on its own, without waiting for the BLUE (the first-time question of the "+",
  // ilhasalvar.c). It needs `modal`.
  int abrir;
} IlhaAvisoEx;
void ilha_avisar_ex(const IlhaAvisoEx *a);
// Wraps `s` in ILHA_FORTE in `dst` (returns dst), to pass as %s.
const char *ilha_forte(char *dst, size_t tam, const char *s);
// The inbox opened: its notices (group = 1) leave the screen and the queue.
void ilha_retirar_grupo(void);
// 1 = the notice on screen carries the key and the key belongs to the INBOX (no modal or card):
// this is when BLUE/CH+ opens the notices list (avisos_evento).
int  ilha_tecla_central(void);
// Button chosen in a NOTICE modal, delivered once: returns 1..3 (the
// index + 1) and copies the notice's key into `chave`; 0 = nothing. Back does not count.
int  ilha_aviso_pediu(char *chave, size_t tam);
// For the queue test (tests/ilhafila.c) and for the log: the key of the current notice
// ("" with no notice) and how many wait behind it (the "+N" number).
const char *ilha_aviso_vez(void);
int  ilha_esperando(void);

// ACTION DONE NOTICE (owner's request, 03/10: "every confirmation has to
// appear on the island; if I click, it shows what was done and whether I want to undo it").
// A notice with `icone` and an already translated `texto` ("Saved to Lista do Nuvio",
// "Marked as watched"). With `poster`, the title's cover FLIES to the pill
// (the same spring as ilha_minimizar, ilha_voo.h) and lands turning into the icon; `de` =
// where it departs from (NULL = the middle of the screen, 150x225). `modal` (or NULL) is what
// BLUE/OK/click opens: what was done and the buttons (ilha_aviso_pediu with the
// key ILHA_ACAO_CHAVE). Reduced animations: only the notice, no flight. Whoever posts
// it is ilhaacao.c; the screens call ilhaacao_feita.
#define ILHA_ACAO_CHAVE "acao-aviso"
void ilha_acao(const char *icone, const char *texto, int tipo, const char *poster,
               const GfxRect *de, const IlhaModal *modal);

// ACTIVITY in progress: call it EVERY FRAME for as long as it lasts; without renewal
// for ~0.4 s it goes away by itself. `progresso` from 0 to 1, or < 0 when there is no number.
void ilha_atividade(const char *texto, float progresso);
// THE SAME ACTIVITY IN THE v2 DRAWING (mockup ajustes-v2, 03/10: "Searching for update…", "Downloading the update..."): pill of 72. `icone` "" = the dot that breathes and the text in 26/600; with an icon name, the icon in the accent,
// the text in 24/600 and the 180 x 6 track with the percentage BESIDE the text
// (not below). NULL = ilha_atividade.
void ilha_atividade_ex(const char *texto, float progresso, const char *icone);
// Optional live details: NULL removes the activity's expandable panel.
void ilha_atividade_detalhes(const char *titulo, const char *texto);
// Compact stats for the expandable panel (Home loading): the panel then draws
// a thin progress bar, a live m:ss counter and stat chips instead of text lines.
// Set it right AFTER ilha_atividade_detalhes() (which clears it); NULL = none.
typedef struct { const char *etapa; unsigned ms; int prontos, total, fileiras, falhas, ativo; } IlhaAtvCarga;
void ilha_atividade_carga(const IlhaAtvCarga *c);
int ilha_atividade_expansivel(void);
// Casa (2026-12-14): the Home loading greeting inside the clock bubble (Nuviofy): the profile's face in a ring
// and one playful line. ilha_saudar starts it (at least ~3 s); ilha_saudar_carga, called every frame while the
// Home loads, keeps it open (15 s at most) and feeds the ring (0..1, or < 0 = unknown).
void ilha_saudar(const char *rosto, const char *nome, const char *frase);
void ilha_saudar_carga(float progresso);
int  ilha_saudando(void);

// Accent dot on the clock at rest: "there is an open poll" (enquete.c).
// With it, BLUE/CH+ on the idle clock does not open the inbox: ilha_ponto_pediu()
// returns 1 once for whoever turns it on to reopen the poll.
void ilha_ponto_enquete(int aberto);
int  ilha_ponto_pediu(void);

// Where the clock may sit, decided per frame by app.c (the home has the top left free; Settings and Explore have a title there).
void ilha_relogio_visivel(int visivel);

// SINGLE POINT FOR THE POSITION. Without a call, the island stays at the top left, in the content column,
// or at the top right in the Dynamic layout, where the closed pill of the side bar takes the left corner. Whoever exposes an area (e.g. the menu pill)
// calls this every frame before ilha_desenhar: (x, y) is the top corner of the island;
// `daDireita` = 1 makes x the RIGHT edge and the island grows to the left. It is valid for one frame.
void ilha_ancorar(float x, float y, int daDireita);

// Applies the Settings choice (Clock position) to the frame: call it before
// ilha_desenhar. `guia` = 1 on the Guide screen (title on the left: goes to the right).
void ilha_posicionar(int guia);

void ilha_desenhar(Uint32 agora);
// 1 when a notice or activity is open (the clock alone does not count).
int  ilha_ocupada(void);

// --- PERSISTENT CARDS: live activity and premiere (owner's request, 01/10) ---
//
// ONLY WITH THE CLOCK ON SCREEN (Settings > Clock on screen, and where app.c says it fits). A card sits BESIDE the clock, in the same pill, until whoever placed it
// removes it (ilhacart.c): the player's interrupted session (ILHA_VIVO) and the new
// episode of a series with a reminder not yet read (ILHA_ESTREIA). The
// notices and activity keep passing in front; two cards alternate every
// ILHA_ALTERNA_MS. BLUE/CH+ with a card in the pill opens the MODAL: the pill grows to a larger card with the
// artwork and the buttons (ilha_evento).
// ILHA_AMIGO (02/10, approved mockup): the third card, "Ana · Severance ·
// now", with her face and the cover: the newest start event in the feed
// as long as it is less than 15 min old (the RecAmigo.temAgora rule).
enum { ILHA_VIVO = 0, ILHA_ESTREIA, ILHA_AMIGO, ILHA_N_CARTOES };
#define ILHA_ALTERNA_MS 6000u
typedef struct {
  char chave[80];        // muda = outro conteudo (a pilula remorfa)
  char imdb[64];
  int  serie, t, e;      // t/e = 0 em filme
  char titulo[160], epNome[120], sinopse[420];
  char poster[NV_ARTE_URL_MAX], logo[512], arte[512];   // artwork: episode still or background
  float progresso;       // 0..1 in ILHA_VIVO; < 0 no bar
  int  restanteMin;      // ILHA_VIVO
  char quando[24];       // ILHA_ESTREIA: "hoje" (already translated) or ""
  char avisoId[72];      // ILHA_ESTREIA: id do aviso em avisos.c
  char pessoa[64], rosto[256];   // ILHA_AMIGO: name and avatar of who is watching
  char quadro[512];      // Casa (2026-12-12): ILHA_VIVO, file with the last video frame ("" = use the artwork)
} IlhaCartao;
int ilha_retomar_focado(IlhaCartao *c);
// NULL removes the card. The copy belongs to the island; the caller may discard its own.
void ilha_cartao(int qual, const IlhaCartao *c);
// Identity change: deletes this card and its copies in the modal, in the request and in the animation. The other cards, notices and activity are not changed.
void ilha_cartao_invalidar(int qual);
// 1 when there is a card and the clock is on screen: this is when BLUE/CH+ opens the modal.
int  ilha_cartao_na_tela(void);

// Casa (2026-12-12): THE MINI PiP (Nuviofy layout). The ILHA_VIVO card leaves the clock pill
// and becomes a small video window at the right of the hero, with the last frame and the progress
// bar. app.c says per frame whether it fits; home.c takes the focus to it, RIGHT past the hero
// buttons or past the last card of a row.
void ilha_pip_visivel(int cabe);
// Where it sits: `base` = its bottom edge in real screen px (above the first row) with the focus on the
// hero; otherwise it glides under the clock, at the same size.
void ilha_pip_lugar(float base, int hero);
int  ilha_pip_na_tela(void);
void ilha_pip_focar(int foco);
int  ilha_pip_focado(void);
// Keys while it has the focus: 0 = not focused, 1 = swallowed, 2 = done (Back, or OK that plays),
// 3 = LEFT, back to where the focus was, 4 = RIGHT past it, 5 = Up/Down (the caller handles the key).
int  ilha_pip_evento(const SDL_Event *e);

// THE MODAL. Opening takes the card the pill shows; Back folds it back into the pill.
int  ilha_modal_abrir(void);
void ilha_modal_fechar(int seco);   // seco = 1: some sem recolher (virou o painel)
int  ilha_modal_aberto(void);
int  ilha_modal_visivel(void);
// Modal keyboard (swallows everything while open). Outside it returns 0.
int  ilha_evento(const SDL_Event *e);
// Action requested in the modal, delivered once (the contract of avisos_pediu). `c`
// receives the card where it was requested.
//
// THE THREE EXIT GESTURES (06/10, "very alert without dismissing"), the same in
// every card and notice modal:
//   - BACK folds the modal back into the pill and changes NOTHING: the card stays, the
//     notice stays in the list as it was;
//   - "Depois" / "Agora nao" (Later / Not now) POSTPONES: the premiere card leaves the pill until the app
//     closes (ILHA_PEDIU_DEPOIS; avisodisp_sessao_*), the item stays in the list;
//   - "Dispensar" (or "Fechar" on the live card and on the friend's, which store nothing)
//     DISMISSES: it disappears from the pill and the list and the same key does not come back,
//     not even after a restart (ILHA_PEDIU_DISPENSAR; avisodisp.h).
// Premiere: Assistir · Depois · Dispensar.
enum { ILHA_PEDIU_NADA = 0, ILHA_PEDIU_TOCAR, ILHA_PEDIU_DETALHES,
       ILHA_PEDIU_DISPENSAR, ILHA_PEDIU_SALVOS, ILHA_PEDIU_DEPOIS };
int  ilha_pediu(IlhaCartao *c, int *qual);

// MINIMISE INTO THE ISLAND: the player left in the middle and the session became the ILHA_VIVO
// card. The card's artwork (episode still; `fundoReserva` = the title's background, when the still is not decoded) is born full-screen and shrinks
// in 400 ms to the mini cover of the pill, with the lower screen appearing behind it.
// Call it with the clock on screen (whoever calls it has already switched to the home) and the
// card placed. Reduced animations: nothing flies, the pill appears already with the card.
// 0 = no card or no clock: nothing to do.
int  ilha_minimizar(const char *fundoReserva);
// Right after ilha_minimizar: 1 = the paused video stays on the lower plane (session kept, Android) and the flight is born dissolving from it.
void ilha_minimizar_dissolver(int sim);
int  ilha_minimizando(void);

// The pill's rectangle (or the modal's, while it is on screen) on the last frame: it is where the Saved panel is born and where it folds back to. 0 when
// the island is not on screen.
int  ilha_rect(float *x, float *y, float *w, float *h);
// Largura do relogio em pixels reais, incluindo recuos e ponto de enquete.
float ilha_relogio_largura(void);
float ilha_relogio_largura_fixa(void);   // Casa (2026-12-18): see ilha.c
// 1 = another surface was born from the pill and is in its place (the Saved panel): the island keeps measuring, but does not draw itself. It is valid for one frame.
void ilha_coberta(int coberta);

// THE PILL BECOMES A PANEL (the Control Center, central.h). Request PER FRAME, before ilha_desenhar: the island itself stretches from the pill to a
// rectangle w x h anchored at its corner, on the same spring and the same material as the
// modal, with the time staying in its usual place (it becomes the header). `corpo`
// draws the content in the whole rectangle (the top band, NV_ILHA_H, is the time's) with the alpha the island has: it comes in when the shape settles and leaves before
// it shrinks. Without a request the island goes back to the pill, calling the last body
// with the alpha falling. Light effects: spring without overshoot; minimum: no animation.
typedef void (*IlhaCorpo)(GfxRect r, float a, void *u);
void  ilha_corpo(float w, float h, IlhaCorpo corpo, void *u);
// 0 = pill, 1 = panel settled (slightly above 1 on the overshoot).
float ilha_corpo_t(void);
// Call right after ilha_corpo: this body (and its exit) without the falling shadow.
void  ilha_corpo_sem_sombra(void);

#endif
