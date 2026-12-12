#include "amigoslista.h"
#include "arteurl.h"
// Panel "Salvos": the layer on the right that the BLUE key opens. See salvospainel.h
// for what it replaced and why.
//
// WHAT IT SHOWS, and the decision is not obvious: the UNION of the three sources of "want to
// watch", not just the local list. All three land on the same mark (`CatItem.naLista`):
// the Trakt watchlist (descoberta.c), the account library (contalib.c) and the local
// list (salvos.c). The "Salvos" tab of the Library screen already shows that union, and
// two screens called "Salvos" showing different sets would be exactly the defect the
// sibling app had with four "+" buttons.
//
// The local list comes in from outside the catalog on purpose. It keeps title, poster
// and meta in its own file (see salvos.h), so the panel is drawn on the first frame at
// startup, before discovery answers. Without that, the fastest shortcut on the remote
// would open empty for ~20 s every time the TV turns on, which is exactly when someone
// presses it.
#include "salvospainel.h"
#include "home.h"
#include "cwretido.h"
#include "salvos.h"
#include "salvosorg.h"
#include "teclado.h"
#include "simkl.h"
#include "recomenda.h"
#include "atividade.h"
#include "avisos.h"
#include "agenda.h"
#include "agendaui.h"
#include "recenviar.h"
#include "pessoas.h"
#include "catalogo.h"
#include "ctxmenu.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "movimento.h"
#include "layout.h"
#include "segurar.h"
#include "ajustes.h"
#include "ponteiro.h"
#include "rolagemtoque.h"
#include "idioma.h"
#include "botoes.h"
#include "socialvis.h"
#include "svdesenho.h"
#include "recresp.h"
#include "reacao.h"
#define NV_ESCALA_TELA   // the whole file is measured by the virtual screen (escala.h)
#include "escala.h"
#include "extras.h"
#include "perfis.h"
#include "dados.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

// Same footprint as the "Sua atividade" panel it replaces (perfil.c drew at x=1120,
// 776x1032): whoever already has the gesture in muscle memory finds the layer in the
// same place, just with different content.
#include "telefoneui.h"
#define SP_X          (NV_TELA_W - SP_W - 24.0f)
#define SP_W          telefoneui_largura(776.0f, NV_TELA_W, 24.0f)
// THE ISLAND FLOATS AT NV_FOLHA_MARGEM from all three edges and with the radius of the
// Fontes sheet (streams.c): the two layers on the right are the same object, and one
// stuck to the top next to the other one loose would read as two materials.
#define SP_Y          NV_FOLHA_MARGEM
#define SP_H          (NV_TELA_H - 2.0f * NV_FOLHA_MARGEM)
#define SP_RAIO        NV_FOLHA_RAIO
// THE GRAMMAR OF THE APPROVED MOCKUP ("Glass UI, ilha", screen 3; the CSS is in
// design/glass-ilha/glass-ilha.html), in 1080p px and RELATIVE TO THE TOP AND THE LEFT
// OF THE PANEL: the mockup puts the island 40 from the edge and the real Fontes sheet at
// 24, so what is copied is the distance from inside, not the absolute one:
//   header     40 of air; the kicker (15 uppercase) and "Social" (40 bold) at 48 from the
//              edge. WITHOUT the mockup's close button: the owner asked to remove the X
//              (03/10); BACK and LEFT on the edge close it.
//   tabs       136 from the top, the selector at 42 from the edge: 5 of slack, segments of
//              45 (19 semibold, 20 indent, count 16 in gray at 9 from the label)
//   list       217 from the top; rows from 26 to 26 from the edges, radius 22, 18/22
//              indent; section 22 bold with a 1 px line at 8 % below it
// It was the "similar" panel: tabs in place of the title, section labels in gray 22,
// face and cover together on the left (owner's photo side by side with the mockup,
// 02/10: "o mockup ta bem mais polido que a build").
#define SP_PAD          48.0f   // from the panel to the text (26 of the row + 22 of it)
#define SP_INTERNO    (SP_W - SP_PAD * 2.0f)
#define SP_LINHA_X      26.0f   // from the panel to the row surface
#define SP_LINHA_W    (SP_W - SP_LINHA_X * 2.0f)
#define SP_LINHA_PADX   22.0f
#define SP_LINHA_RAIO   22.0f
// Reserve a full font line plus breathing room above the title/tab row.
#define SP_KICK_Y      fminf(SP_Y + 40.0f, SP_ABAS_Y - txt_linha(TXT_MINI, "Ag", 255, 255, 255, 255).h - 12.0f)
#define SP_TIT_Y       (SP_Y + 62.0f)
// TABS. They only exist when the recommendations service was compiled (recomenda_ativo);
// without it the panel is exactly what it was, without one extra line of chrome for a
// function that does not exist in that package.
// THE TAB STRIP LIVES ON THE TITLE LINE (owner request, 07/10): the large title says
// which tab is open, and the tabs, compact (icon + count), sit to its right. It was a
// second row of 55 px below the title; the list moved up those 77 px.
#define SP_ABAS_Y      (SP_Y + 60.0f)
#define SP_ABAS_H        52.0f
#define SP_ABAS_X       42.0f
// FOCUS AIR between the list clip and the first row. The focused row's surface starts at
// the row's `y`, and the list started exactly at the top of the clip: the first focused
// row, and any row the scroll aligned to the top, came out with a straight top edge,
// without the corners (owner photo, 01/10, Social tab with glass; measured in
// tests/spainel_foco_shot). The content starts SP_FOCO_AR below the clip, and scrolling
// keeps the same air above and below the focused row. The clip is 12 px below the tabs,
// and the content starts at 217 from the top of the panel, where the mockup puts the list.
#define SP_FOCO_AR      14.0f
#define SP_LISTA_Y     (SP_Y + 140.0f - SP_FOCO_AR)
#define SP_LISTA_BASE  (SP_Y + SP_H - 24.0f)
// THE SAVED ROW: 2:3 poster of 64x96 with 18 px indent above and below, the same rhythm
// height as the feed rows (cover 52x76 and 114). The previous 92x138 poster made the Saved
// tab look like another screen next to Activity.
#define SP_POSTER_W     76.0f   // 64 before: the list with cover +19 % (owner request, 03/10)
#define SP_POSTER_H    114.0f   // 96 antes; 2:3 mantido
#define SP_LINHA_PADY   21.0f   // 18 antes
#define SP_LINHA_SALVO (SP_POSTER_H + SP_LINHA_PADY * 2.0f)
// The rows touch each other, as in the mockup: only one has a surface (the focused one),
// and the 18 indent of each one is already the air between the texts.
#define SP_PASSO       SP_LINHA_SALVO
// SECTION LABEL ("Hoje", "Continuar"): 22 bold in white, 10 px down to a 1 px line at 8 %
// from edge to edge of the ROW, and 6 px to the first row. Above it, 6 px in the first
// section of the list and 22 in the others (.sec of the mockup, margin 6 and
// "margin-top:22px" in the second one). It was CAPTION 22 gray with 24 of air: it read
// like a footnote, not like a division.
#define SP_SECAO_AR1     6.0f
#define SP_SECAO_AR     22.0f
#define SP_SECAO_TXT    27.0f   // a altura da linha de 22 px
#define SP_SECAO_H     (SP_SECAO_AR + SP_SECAO_TXT + 10.0f + 1.0f + 6.0f)
#define SP_SECAO_H1    (SP_SECAO_AR1 + SP_SECAO_TXT + 10.0f + 1.0f + 6.0f)
#define SP_TEXTO_X    (SP_PAD + SP_POSTER_W + 21.0f)
#define SP_TEXTO_W    (SP_INTERNO - SP_POSTER_W - 21.0f)
// Progress bar of the resume card: the thin track of the mockup, with what is LEFT beside
// it ("T3E4 · 43 min restantes"), which is the data that matters.
#define SP_BARRA_W     230.0f
#define SP_BARRA_LABEL_GAP 14.0f
#define SP_BARRA_H       5.0f
// THE ISLAND ROW (see linhaIlhaRet and andaresIlha, further below).
#define SPI_H         114.0f   // 18 + 29 + 4 + 23 + 4 + 18 + 18
#define SPI_H2         92.0f   // dois andares: 18 + 29 + 4 + 23 + 18
#define SPI_AV         52.0f
#define SPI_AV_GAP     18.0f
#define SPI_CAP_W      52.0f
#define SPI_CAP_H      76.0f
#define SPI_CAP_RAIO    9.0f
// A RECOMMENDATION IS A LANDSCAPE CARD (owner, F08): 16:9 art at the height of the cover.
#define SPI_CAPD_W    135.0f
#define SPI_FG_R 243
#define SPI_FG_G 242
#define SPI_FG_B 239
// THE VEIL OF THE FONTES SHEET (streams.c): 30 % over the glass, 42 % on the solid.
// It was 58 %: the art behind the panel was fading out, and the glass had nothing to show.
// In the mockup the background stays alive to the left of the island.
#define SP_VEU   (ajustes_vidro() ? 0.30f : 0.42f)
// THE TRAIL. The focused row here is a full block in the highlight color, not a ring. With
// the same spring in both directions (95 % in 120 ms) and the held key going down at
// ~10 rows/s, two or three rows above the focused one were still lit halfway: a tail of
// pills behind the focus. This is the most likely explanation for the owner's "deixando
// rastro" (24/09/2026), added to the irregular rhythm at 52 fps; it was not checked on the
// TV. The row losing focus fades out in ~50 ms (95 %); the one gaining it keeps the app's
// spring. The spring is exp(-k*dt): the time is the same at 60 or 30 frames per second.
#define SP_MOLA_DESFOCO 60.0f

// Row cap of the panel. It WAS 200, with the local list able to hold 300 and the account
// 200 more: whatever went past 200 vanished from the panel without warning, and since the
// local list comes first in insertion order, the newest one vanished. Now everything that
// can exist fits (local list + whole catalog); the row vector lives on the heap and grows
// only up to what the real list has.
#define SP_MAX (SALVOS_MAX + CAT_MAX)

// Row already resolved: the drawing does not go back to the catalog or to the local list
// per frame.
//
// THE TEXTS ARE COPIED, NOT POINTED TO: this brought the app down on the TV.
//
// The first version kept `const char *titulo` pointing into the CatItem, with a comment
// claiming the memory was stable. It is not: the `itens` vector of catalogo.c is on the
// heap and SWAPS BLOCKS on every republish (cat_definir_tudo/cat_acrescentar_lote malloc
// the new block and free the old one). catalogo.c documents this on the swap line and
// keeps ONE old block in `lixo` precisely because someone already read freed memory there,
// but a one-block grace does not save whoever keeps the pointer for several cycles.
//
// On the TV the result was a 218 MB core dump a few seconds after startup, when the second
// sync cycle republished the catalog (the log stopped right after "[contalib] biblioteca da
// conta aplicada"). On the Mac, with no account, the catalog was never republished and
// nothing happened: the defect only existed with real data.
//
// Copying costs ~1300 bytes per row (the poster is 2048, #433), on the heap and the size of
// the real list. That is the price of not depending on the lifetime of a block that another
// module swaps without warning.
typedef struct {
  char  titulo[160], poster[NV_ARTE_URL_MAX], meta[96];   // poster: o de CatItem (#361)
  char  id[24];
  int   serie;
  int   nota;
  int   progresso, temporada, episodio, restanteMin;
  long long quandoS;      // 0 = came from Trakt/account, we do not know when it was added
  // The two captions of the resume bar, built on rebuild and not every frame: they depend
  // only on progress, which only changes with the catalog (and then the list is rebuilt).
  // Rasterization was already cached in text.c (the C9 log said "texto 0.0ms em 0 linhas"
  // with the panel open); this saves the snprintf calls and the i18n lookups for each
  // visible row.
  char  txtRestante[96], txtVisto[96];
  // ORGANIZATION (salvosorg.h). `fundo` is the 16:9 art of the catalog, for the landscape
  // style; empty falls back to the poster. `tipoG` is the type group (SPT_*), `cat` the
  // person's category (0 = none), `orig` the position in the always-used order: the
  // tiebreaker of every sort, so the list never dances.
  char  fundo[512];
  int   ano, tipoG, cat, orig;
  // WHERE THE CELL LIVES, relative to the top of the content and the left of the column.
  // Computed on rebuild (montarLayout), never per frame: the drawing, the scrolling and the
  // D-pad ask the same place. `fila` is the visual row; in the grid several cells share one.
  float lx, ly, lw, lh;
  int   fila;
} SPLinha;
// Types for "Agrupar por tipo", in the order of the sections.
enum { SPT_FILME = 0, SPT_SERIE, SPT_COLECAO, SPT_CANAL, SPT_N };

static SPLinha *linhas;
static int nLinhas, capLinhas;

// Vector for `n` rows. Grows by doubling up to SP_MAX; 0 when there is no memory, and the
// caller stops adding (the list gets short, but it does not corrupt).
static int garantirLinhas(int n) {
  SPLinha *novo;
  int cap;
  if (n <= capLinhas) return 1;
  if (n > SP_MAX) return 0;
  cap = capLinhas ? capLinhas * 2 : 64;
  while (cap < n) cap *= 2;
  if (cap > SP_MAX) cap = SP_MAX;
  novo = (SPLinha *)realloc(linhas, sizeof *linhas * (size_t)cap);
  if (!novo) return 0;
  linhas = novo;
  capLinhas = cap;
  return 1;
}
static int nCont;            // how many of the first rows are "Continuar"

// THE SOCIAL TAB. `foco == SP_FOCO_ABAS` is the top row, where left and right switch tabs;
// from zero downward the D-pad works as usual. A focus "outside the list" row instead of a
// separate mode, because the rest of the panel (scrolling, focus animation, clip) keeps
// working without any change.
// THE AVISOS TAB is the notification center (avisos.h) inside this panel, to open whenever
// one wants and not only from the toast. It ALWAYS exists; Social only exists with the
// recommendations service.
// ACTIVITY (02/10/2026, screen B of the approved design): the friends' feed grouped by day,
// between Salvos and the old Social, which was renamed AMIGOS, because that is what it lists
// (received recommendations, suggestions and the friends list). The internal name
// SP_ABA_SOCIAL stayed: it is the same content.
// AGENDA (07/10): the next episodes of the series being followed, from the same module
// (agenda.h) as the Agenda screen. The id is the number that goes into the profile's tabs
// file: never renumber, only add.
enum { SP_ABA_SALVOS = 0, SP_ABA_ATIVIDADE = 1, SP_ABA_SOCIAL = 2, SP_ABA_AVISOS = 3,
       SP_ABA_AGENDA = 4, SP_ABA_N = 5 };
#define SP_FOCO_ABAS (-1)
static int aba;
static RecItem recs[REC_MAX];
static int nRecs;
// "ASSISTIDAS" (owner, 03/10): the recommendation marked "Ja assisti" (or completed in the
// player) goes down to its own group at the end of the recommendations. Snapshot from
// recresp.h at rebuild; `recResp` is the answer given (for the 3rd row).
static unsigned char recVista[REC_MAX];
static RecResp recResp[REC_MAX];
static unsigned rrRev;

// THE SOCIAL TAB IS NO LONGER A SINGLE LIST. It now has four kinds of row with DIFFERENT
// HEIGHTS, which is why this vector exists instead of a direct index into the list of
// recommendations: scrolling, focus and drawing must agree on where row `i` starts, and the
// only way to guarantee that is for all three to ask the SAME place.
//
//   SPS_CONSENT_NAO / _SIM  the two answers to the first-entry question
//   SPS_REC                 a received recommendation
//   SPS_SUG                 someone the person may know
//   SPS_ADICIONAR           "Adicionar um amigo"
//   SPS_APARECER            the "apareco para os outros?" switch
//
// WITH THE QUESTION ON SCREEN THE LIST HAS ONLY TWO ROWS, the two answers. It is not a
// separate screen with its own loop: the D-pad, scrolling, focus animation and the panel
// clip already work for rows, and a second state machine for two pills would diverge from
// the first one at the first fix.
//   SPS_ENCONTRAR           "Encontrar pessoas" (search, profile, requests; pessoas.c)
//   SPS_AMIGO               an already added contact (photo + name), under the "Seus amigos"
//                           header (owner, 20/09/2026)
enum { SPS_CONSENT_NAO = 0, SPS_CONSENT_SIM, SPS_REC, SPS_SUG,
       SPS_ADICIONAR, SPS_APARECER, SPS_AMIGO, SPS_ENCONTRAR,
       // WHO SEES WHAT I WATCH (socialsrv, recomenda_alcance): the three answers to the question,
       // the row that reopens the question, and the name.
       SPS_ALC_0, SPS_ALC_1, SPS_ALC_2, SPS_ALCANCE, SPS_NOME,
       // F08: the Trakt linked to this profile (link / unlink). It only exists with the server that
       // knows ("identidade1") and with something to say.
       SPS_IDENT,
       // F08: Simkl (only with a login on this TV or already linked) and Letterboxd (DECLARED
       // username, the server does not check it). Same grammar as the Trakt row.
       SPS_SIMKL, SPS_LETTERBOXD,
       // RECEIVED FRIEND REQUESTS (06/10, owner's report: "o pessoal ta adicionando e nao ta
       // aparecendo para aceitar"). Until now the only place to accept was the modal of the pill,
       // which lives 10 s, and a page inside Encontrar pessoas; this tab only showed "(N)" at the
       // end of the list. Now the requests open the tab, each one with Accept and Refuse.
       SPS_PEDIDO,
       // "Ver mais pessoas": opens the suggestions that were cut off (amigoslista.h).
       SPS_MAIS };
// The reach and name API only exists in socialsrv (branch agente/socialsrv). Until the merge
// the rows stay disabled; NV_SOCIAL_V2_UI enables only the screen (the capture test uses it
// with the fake API).
#if defined(NV_SOCIAL_V2) || defined(NV_SOCIAL_V2_UI)
#define SP_V2 1
#else
#define SP_V2 0
#endif
typedef struct { unsigned char tipo; short idx; } SPSocial;
#define SP_SOCIAL_MAX (REC_MAX + REC_SUGESTOES_MAX + REC_CONTATOS_MAX + REC_PEDIDOS_MAX + 8)
static SPSocial social[SP_SOCIAL_MAX];
static int nSocial;
static RecSugestao sugs[REC_SUGESTOES_MAX];
static int nSugs;
static int sugAberto;   // 1 = a pessoa pediu todas as sugestoes
static RecContato ctts[REC_CONTATOS_MAX];
static int nCtts;
// Received requests (copy, like the other lists). `pedCol` = the focused pill on the request
// row: 0 Accept, 1 Refuse (→ and ← swap). `pedFeito` = the handles already answered in this
// session: the row disappears AT THE MOMENT of OK, without waiting for the server to answer
// (recomenda.c removes it from the box when it arrives).
static RecPessoa peds[REC_PEDIDOS_MAX];
static int nPeds, pedCol;
// THE FOCUSED SEGMENT in the "who sees" control (← →); -1 = the current value.
static int alcCol = -1;
static char pedFeito[REC_PEDIDOS_MAX][16];
static int nPedFeito;
static int pedJaFeito(const char *pub) {
  int i;
  for (i = 0; i < nPedFeito; i++) if (!strcmp(pedFeito[i], pub)) return 1;
  return 0;
}
// Snapshot of the consent state at the last rebuild. The network thread may adopt a "yes"
// answered on ANOTHER TV in the middle of a cycle (see the reconciliation in recomenda.c),
// and without this mark the question would stay on screen after having been answered.
static int consentEstado = -1;
// The level at the last rebuild, and 1 while the person reopened the question.
#if SP_V2
static int alcEstado = -2, escolhendoAlcance;
// The Trakt row when linked: what the rebuild saw (situacao*8 + op) and the second OK that
// separates (the first one only asks).
// identConfirma stores (row type + 1) while it waits for the second OK; 0 = none.
static int identVisto = -1, identConfirma, identSeparando;
static int identChave(void) {
  int k = recomenda_identidade_situacao() * 8 + recomenda_identidade_op();
  k = k * 4 + recomenda_identidade_estado(REC_IDENT_SIMKL);
  k = k * 8 + recomenda_identidade_op_de(REC_IDENT_SIMKL);
  k = k * 4 + recomenda_identidade_estado(REC_IDENT_LETTERBOXD);
  k = k * 8 + recomenda_identidade_op_de(REC_IDENT_LETTERBOXD);
  return k;
}
// Simkl/Letterboxd: the row exists when it can be linked, is already linked, or there is still
// a notice from the last request to read (after the OK it disappears, if that is the case).
static int identServicoVisivel(int prov) {
  int e = recomenda_identidade_estado(prov), op = recomenda_identidade_op_de(prov);
  return e == REC_IDENT_E_PODE || e == REC_IDENT_E_LIGADO ||
         (op != REC_IDENT_OP_NADA && op != REC_IDENT_OP_OK && e != REC_IDENT_E_INDISPONIVEL) ||
         op == REC_IDENT_OP_SEM_SERVICO;
}
#endif
#define SPS_ALC_TOPO 205.0f   // measured in the capture with the island body (19/27)

// THE FRIEND ROW KNOWS WHAT HE IS DOING (screen A, 02/10/2026): his index in the social model
// (socialvis.h; -1 = no activity) and whether there is a recommendation FROM ME for him, which
// gets the chain "Voce mandou X › viu › gostou" and therefore a taller row. Rebuilt with the
// list (reconstruirSocial) and when the model changes.
static short cttSv[REC_CONTATOS_MAX];
static unsigned char cttCadeia[REC_CONTATOS_MAX];
static unsigned svRevSocial = ~0u;

// THE ACTIVITY TAB (screen B): the socialvis feed, one row per event, with the day label
// ("Agora", "Hoje", "Ontem", the date, "Recentes") before the first row of each day. The labels
// are built here, once per model change, and not per frame.
static int nAtv;
// AGENDA: indices into agenda_lista() of the next episodes, plus the final row "Abrir a agenda
// completa". Only series with an air date from today onwards get in; the rest (no date,
// ended) is the business of the Agenda screen.
#define SPAG_MAX 24
#define SPAG_H   120.0f   // 116 of the row + 4: the same as the Agenda screen (agendaui)
#define SPAG_VAZIO_H 150.0f   // the "nada a caminho" text, before the button
static int agIdx[SPAG_MAX];
static int nAg;
static int agVer = -1;
static int temPedidoAgenda;
// DATE header before the first row of each day (as in the Agenda screen): height of the header
// that comes before row `i`, 0 when the day does not change.
static float agAntes(int i);
// EDIT TABS: `editando` swaps the list for a sheet with one row per tab (turn on/off, up, down).
// `editLin` = row, `editCol` = button.
static int editando, editLin, editCol;
// The pencil of the strip has its own focus (foco == SP_FOCO_ABAS and editLapis).
static int editLapis;
static unsigned char atvDia[SV_EVENTOS_MAX];
static char atvRot[SV_EVENTOS_MAX][32];
static unsigned atvRev = ~0u;
// The profile requested by the friend row (spainel_pediu_perfil).
static char pedidoPerfil[96];
static int temPedidoPerfil;

// Heights of the new rows. The recommendation keeps SP_POSTER_H + SPS_GAP, which is exactly the
// SP_PASSO from before: the tab did not change rhythm, it only gained neighbors.
// A FRIEND IS MORE COMPACT: he has no poster, badge or button, only identity and the last
// activity. Giving him the same 112 px as the suggestion made a simple line look like a
// highlight card.
// GLASS UI (mockup "ilha" screen 3): the rows TOUCH each other: only the focused one has a
// surface, and each one's 18 px indent is already the air between the texts. Person and
// recommendation have the three storeys of the mockup (114); suggestion has two (92); the
// actions are 56 px chips with 8 px of air above and below; the adjustment boxes are 92 with
// 6 px of air (the box appears at rest, so it needs room not to touch the neighbor).
#define SPS_GAP          0.0f
#define SPS_H_CONSENT   84.0f
#define SPS_H_SUG      SPI_H2
#define SPS_H_AMIGO    SPI_H
#define SPS_H_ACAO      72.0f
#define SPS_H_APARECER 104.0f
// THE TWO DOORS FOR NEW PEOPLE (owner, 06/10: "vamos melhorar esses 2 botoes"): cards with an
// icon on a disc, the name and what each one does; they used to be identical 56 px chips at the
// end of the list. They open the tab right below the requests.
#define SPS_H_PORTA     88.0f
// "COMO VOCE APARECE" and "QUEM VE O QUE VOCE ASSISTE" (owner, 06/10: "precisa de destaque"):
// the preview of the card the others see, and the three-segment control, each one with the
// sentence of what it does.
#define SPS_H_PREVIA   128.0f
#define SPS_H_ALCANCE  156.0f
// LINKED ACCOUNTS (Trakt, Simkl, Letterboxd): each service is a card with its brand, its color
// when linked, and the link animation (identAnim*).
#define SPS_H_CONTA    112.0f
// LINKED ACCOUNTS IN ONE ROW (06/10, "tudo mais junto"): three tiles side by side and, below,
// the sentence of the focused tile. The height is that of the ROW and sits on the first line of
// the group; the other two are worth 0 (socialAlt).
#define SPS_H_CONTAS   150.0f
#define SPS_CONTA_H     96.0f
// Heights of the two text blocks that are NOT rows and therefore get no focus: the statement of
// the question and the explanation of the empty state. They are constants and not measured,
// because scrolling needs them BEFORE drawing, and both were checked in the capture, which is the
// only useful judge here.
#define SPS_CONSENT_TOPO 345.0f
#define SPS_VAZIO_TOPO   280.0f

// THE "APPEAR" SWITCH. The measures are for THREE METERS, not copied from a phone.
//
// The math: on a 55" TV at 3 m, 80 px still leave the track clearly distinguishable, but they
// take away the weight of an enlarged phone control. Since TV focus turns the whole row into a
// target, the switch can be visually compact without reducing the action area.
//
// The ball is 30 px with 5 px of slack on each side: it stays readable and lets the capsule
// breathe without competing with the title.
#define SPS_SW_W        80.0f
#define SPS_SW_H        40.0f
#define SPS_SW_PAD       5.0f
#define SPS_SW_BOLA    (SPS_SW_H - SPS_SW_PAD * 2.0f)
#define SPS_SW_GAP      24.0f   // from the end of the text to the track
// EXTRA SPACE BEFORE THE SWITCH. The 18 px of SPS_GAP separate rows of the SAME kind; here the
// list of people and actions ends and an adjustment that stays begins. It is 10 px, not a section
// header: a label there would repeat the row's own title, which is exactly the form air to avoid.
#define SPS_SEP_APARECER 10.0f
// The Activity row: face, poster and three lines of text. BIGGER than the island row (owner,
// 03/10: "na aba activity eu to achando muito pequeno o poster; vamos tentar primeiro aumentando o
// texto e o poster"): cover 72x106 instead of 52x76, and the text at the _L scale of the Salvos
// list with cover.
#define SPA_H        142.0f
#define SPA_AV        60.0f
#define SPA_CAP_W     72.0f
#define SPA_CAP_H    106.0f
#define SPA_CAP_RAIO  11.0f
// A cadeia sob a linha do amigo: a pilula (SVD_CHIP_H) e o ar ate ela.
#define SPS_CADEIA_H    0.0f   // a cadeia virou o terceiro andar da linha

static int aberto, foco, marcaCatN = -1;
static float entrada, scrollY;
// THE MOTION is the island's (movimento.h). `entradaP` is the spring of the opening WITHOUT the
// clip (the bounce and the "jump" of the shape); `entrada` is the same thing in 0..1.
static float entradaP, entradaV;
// TAB SWITCH (and to/from the Edit sheet): `trocaT` goes from 0 to 1 on the body's spring; the
// list slides in from the side where the new tab is (`trocaDir`), the old title leaves to the
// opposite side, and the selector pill moves to the new tab on the pill's spring.
static float trocaT = 1.0f, trocaV;
static int trocaDir;
static char tituloAnt[96];
static float pilX, pilXv, pilW, pilWv, pilAlvoX, pilAlvoW;
static int pilIni;     // 0 = the pill has no position yet (it sticks to the target)
#define SP_TROCA_DESLIZE 72.0f   // quanto a lista anda ao entrar
#define SP_TITULO_DESLIZE 28.0f
// Speed of the 2nd-order scrolling (anim_mola2): soft start, as on the home screen.
static float velY;
#ifdef NV_TOUCH_UI
static ToqueRolagem toquePainel, toquePop, toqueEditar;
typedef struct {
  unsigned token;
  int tipo, indice, perfil, estado, operacao, confirma;
  char id[128];
} SpToqueSocial;
static SpToqueSocial toqueSocial[SP_SOCIAL_MAX];
static unsigned toqueSocialToken;
static float toqueEditarOffset;
static float toquePainelMax(void);
static int toquePainelRolar(const PonteiroRolagem *e);
static int toquePopRolar(const PonteiroRolagem *e);
static int toqueEditarRolar(const PonteiroRolagem *e);
#endif
static float animFoco[SP_MAX];
// POSITION OF THE SWITCH BALL, 0 = off, 1 = on. It is its OWN state and not a direct reading of
// recomenda_aparecer(), for the reason that is the whole point of this row: the slide is the only
// thing on screen that answers "the OK CHANGED something" instead of "the OK OPENED something".
// Without it the drawing would jump between two portraits and would become a button again.
// -1 = not read yet; the first update settles without sliding from nothing.
static float animSw = -1.0f;
static char  pedido[24];
static int   temPedido;

// HOLDING OK ON A "SALVOS" ROW opens the poster menu (ctxmenu.c, panel mode): remove, more
// information, watched. The short press keeps opening the title, but now on RELEASE, not on
// KEYDOWN: only on KEYUP is it known how long the finger stayed. It is the same measure as the
// home and the Agenda (NV_HOLD_MS), and the menu opens AT THE THRESHOLD, with the finger still on
// the button, as on the home: waiting for the release would leave the full bar on screen with
// nothing happening.
// 0 = no OK pressed down on a row. Only the Salvos tab arms; the other tabs keep deciding on
// KEYDOWN, because there is nothing to hold on them.
static Uint32 okDesde;
// FOCUS FOLLOWS REMOVAL. When the menu opens, the panel stores the title and what comes right
// after it; when the list is rebuilt without the title, focus goes to the next one. Not to "the
// same index", which after a removal via Trakt (the local row leaves first, the catalog copy only
// on 2xx) would point to something else in the meantime.
static char   menuId[24], menuProximo[24];
#ifdef NV_TOUCH_UI
static int toqueInlineAcao;
static char toqueInlineId[sizeof menuId];
#endif
// FOCUS FOLLOWS THE MOVED TITLE. Moving it to a category (with the list grouped by category)
// changes its position; focus goes along with it, on rebuild.
static char   seguirId[24];

int spainel_aberto(void)  { return aberto; }
static int abaExiste(int a);
static void trocarAba(int nova);
static int nVisiveis(void);
int spainel_aba_atual(void) { return aba; }
int spainel_foco_indice(void) { return foco; }
void spainel_ir_aba(int a) {
  if (!aberto) spainel_abrir();
  if (a < SP_ABA_SALVOS || a >= SP_ABA_N || !abaExiste(a)) return;
  if (a != aba) trocarAba(a);
  foco = nVisiveis() > 0 ? 0 : SP_FOCO_ABAS;
}
void spainel_abrir_titulo(const char *imdb) {
  int i, n;
  spainel_ir_aba(SP_ABA_ATIVIDADE);
  if (aba != SP_ABA_ATIVIDADE || !imdb || !imdb[0]) return;
  socialvis_atualizar();
  n = socialvis_n_eventos();
  for (i = 0; i < n; i++) {
    const SvEvento *ev = socialvis_evento(i);
    if (ev && !strcmp(ev->imdb, imdb)) { foco = i; break; }
  }
}
int spainel_pediu_perfil(char *id, size_t tam) {
  if (!temPedidoPerfil) return 0;
  temPedidoPerfil = 0;
  if (id && tam) snprintf(id, tam, "%s", pedidoPerfil);
  return 1;
}
int spainel_pediu_agenda(void) {
  if (!temPedidoAgenda) return 0;
  temPedidoAgenda = 0;
  return 1;
}
int spainel_visivel(void) { return aberto || entrada > 0.002f; }

const char *spainel_pediu_abrir(void) {
  if (!temPedido) return NULL;
  temPedido = 0;
  return pedido;
}

static int ehSerie(const char *tipo, int nTemporadas) {
  return (tipo && !strcmp(tipo, "series")) || nTemporadas > 0;
}

// WHAT THE BUILT LIST SAW: the revisions of the catalog and of the local list at the moment of the
// rebuild. Rebuild when one of them rises, and only then.
//
// It WAS `cat_n() != marcaCatN || catTrocou()`: the count and the id of item 0. The snapshot had
// two opposite defects: it did not see a change of MARK (a title saved by the account with the
// panel open did not appear) and, when it did fire, the rebuild walked the whole catalog. With
// revisions, the per-frame question is comparing two integers, and the rebuild only happens when
// there is something different to show (tests/salvospainel.sh counts how many times).
static unsigned marcaRevCat, marcaRevSalvos, marcaRevOrg, marcaRevRet;
static int reconstrucoes, fundosPintados, marcaFonte = -1;
int spainel_n_reconstrucoes(void) { return reconstrucoes; }
int spainel_n_fundos(void) { return fundosPintados; }
static int listaVelha(void) {
  sorg_carregar();   // troca de perfil sobe a revisao da organizacao
  return marcaFonte != ajustes_fonte_biblioteca() || marcaCatN < 0 || sorg_revisao() != marcaRevOrg || cat_revisao_itens() != marcaRevCat ||
         salvos_revisao() != marcaRevSalvos || cat_n() != marcaCatN ||
         cw_retido_rev() != marcaRevRet;
}

// Builds the visible list. The union (local list + catalog) comes from salvos_uniao, and the
// reordering is done here:
//   1. the LOCAL list, in insertion order (it exists even without a catalog);
//   2. each TITLE that the catalog marks as naLista and has not yet entered;
//   3. the items WITH progress rise to the top, becoming the "Continuar" section.
// The reordering is a stable insertion: within each section the order of the two passes is
// preserved, otherwise the list would dance on every rebuild.
//
// DEDUPLICATION IS NO LONGER HERE. It was a strcmp of the ids already placed (`jaTem`), and the
// catalog keeps the series with progress as "tt123:1:2" next to the "tt123" of the local list and
// of the account: Widows Bay appeared twice, both at the same episode, because the local row
// pulled the progress of that copy and the copy came in again on its own through the account.
// salvos_uniao compares by title, and that is the same rule that tests/salvos.sh checks.
static void legendasDaBarra(SPLinha *l);
static int tipoGrupo(const char *tipo, const char *id, int serie);
static int anoDe(const char *meta);
static void organizar(void);
// WHAT WAS JUST WATCHED ENTERS "CONTINUAR" (owner, 03/10: "as coisas que acabei de ver nao tao
// aparecendo no social, na parte saved; tem que aparecer ele com a barra e o tempo"). The union
// (salvos_uniao) only takes what is SAVED (the local list and what the account marked naLista),
// so a film started without "+" never became a row, and a saved account item whose progress
// exists only in the copy of the "Continue watching" row (without the mark) stayed without a bar.
// Here the catalog's "continue_watching" row, which is where local progress, account progress and
// Trakt progress already arrive together (descoberta.c), completes the list: a new title becomes a
// row with the bar and the time; a title already listed without progress gets the one from the row.
// Only items with progress: the "next episode" with nothing seen is a matter for the home, not for
// "Continuar".
static void preencherDoCat(SPLinha *l, const CatItem *c) {
  l->progresso = c->progresso;
  l->temporada = c->temporada;
  l->episodio  = c->episodio;
  l->restanteMin = c->restanteMin;
  if (c->nota > 0) l->nota = c->nota;
  if (c->poster[0]) snprintf(l->poster, sizeof l->poster, "%s", c->poster);
  if (c->meta[0])   snprintf(l->meta, sizeof l->meta, "%s", c->meta);
  if (ehSerie(c->tipo, c->nTemporadas)) l->serie = 1;
  if (c->backdrop[0]) snprintf(l->fundo, sizeof l->fundo, "%s", c->backdrop);
}
static void vistosAgora(void) {
  int r, nf = cat_n_fileiras(), base = nLinhas;
  for (r = 0; r < nf; r++) {
    const CatFileira *f = cat_fileira(r);
    int k;
    if (!f || strcmp(f->chave, "continue_watching")) continue;
    for (k = f->ini; k < f->ini + f->n; k++) {
      const CatItem *c = cat_item(k);
      int j, achou = -1;
      SPLinha *l;
      if (!c || !c->imdb[0] || c->progresso <= 0) continue;
      // ONE PLACE ONLY (cwretido.h): what the island card or the "Retomar agora" strip holds only becomes
      // a row here when it leaves there.
      if (cw_retido_exclui(c->imdb)) continue;
      for (j = 0; j < nLinhas && achou < 0; j++)
        if (salvos_mesmo_titulo(linhas[j].id, c->imdb)) achou = j;
      if (achou >= 0) {
        // Already listed: it only completes the bar of those who had none (the ones added here already came
        // with the most recent copy of the row).
        if (achou < base && linhas[achou].progresso <= 0) preencherDoCat(&linhas[achou], c);
        continue;
      }
      if (nLinhas >= SP_MAX || !garantirLinhas(nLinhas + 1)) return;
      l = &linhas[nLinhas++];
      memset(l, 0, sizeof *l);
      snprintf(l->id, sizeof l->id, "%s", c->imdb);
      snprintf(l->titulo, sizeof l->titulo, "%s", c->titulo);
      preencherDoCat(l, c);
      l->tipoG = tipoGrupo(c->tipo, l->id, l->serie);
      l->ano = anoDe(l->meta);
      l->cat = sorg_categoria_de(l->id);
    }
    break;
  }
}

static void reconstruir(void) {
  static SalvosEntrada *uniao;
  static int capUniao;
  int i, n, escrita = 0;
  // The revisions are read BEFORE the list: if discovery changes the catalog in the middle of this
  // rebuild, the stored revision goes stale and the next frame rebuilds again, instead of storing the
  // new one and losing the change.
  unsigned revCat = cat_revisao_itens(), revSalvos = salvos_revisao();
  int catN = cat_n();
  reconstrucoes++;
  nLinhas = 0;
  n = salvos_n() + cat_n();
  if (n > SP_MAX) n = SP_MAX;
  if (n > capUniao) {
    SalvosEntrada *novo = (SalvosEntrada *)realloc(uniao, sizeof *uniao * (size_t)n);
    if (novo) { uniao = novo; capUniao = n; }
  }
  n = salvos_uniao(uniao, capUniao);
  for (i = 0; i < n && nLinhas < SP_MAX; i++) {
    const SalvoItem *s = uniao[i].local >= 0 ? salvos_item(uniao[i].local) : NULL;
    const CatItem *c = uniao[i].cat >= 0 ? cat_item(uniao[i].cat) : NULL;
    SPLinha *l;
    if (!s && !c) continue;
    if (!garantirLinhas(nLinhas + 1)) break;
    l = &linhas[nLinhas++];
    memset(l, 0, sizeof *l);
    if (s) {
      snprintf(l->id, sizeof l->id, "%s", s->id);
      snprintf(l->titulo, sizeof l->titulo, "%s", s->titulo);
      snprintf(l->poster, sizeof l->poster, "%s", s->poster);
      snprintf(l->meta, sizeof l->meta, "%s", s->meta);
      l->nota   = s->nota;
      l->quandoS = s->quandoS;
      l->serie  = ehSerie(s->tipo, 0);
    } else {
      snprintf(l->id, sizeof l->id, "%s", c->imdb);
      snprintf(l->titulo, sizeof l->titulo, "%s", c->titulo);
      snprintf(l->poster, sizeof l->poster, "%s", c->poster);
      snprintf(l->meta, sizeof l->meta, "%s", c->meta);
      l->nota   = c->nota;
    }
    // PROGRESS EXISTS ONLY IN THE CATALOG. The local list keeps what is its own (title, poster, when it
    // was added); resume position and progress are in progresso.c and change without passing through
    // here. Keeping a copy would go stale within minutes.
    if (c) preencherDoCat(l, c);
    l->tipoG = tipoGrupo(s ? s->tipo : c->tipo, l->id, l->serie);
    l->ano = anoDe(l->meta);
    l->cat = sorg_categoria_de(l->id);
  }
  vistosAgora();
  for (i = 0; i < nLinhas; i++) { legendasDaBarra(&linhas[i]); linhas[i].orig = i; }
  // THE ORDER OF ALWAYS was the union in the order above and, on top of it, whoever has progress
  // rising to "Continuar". Now the order and the grouping belong to the person (salvosorg.h), and the
  // default reproduces exactly that.
  for (i = 0; i < nLinhas; i++) if (linhas[i].progresso > 0) escrita++;
  nCont = escrita;
  organizar();
  marcaRevOrg = sorg_revisao();
  marcaCatN = catN;
  marcaRevCat = revCat;
  marcaRevSalvos = revSalvos;
  marcaFonte = ajustes_fonte_biblioteca();
  marcaRevRet = cw_retido_rev();
  // THE TAB FOCUS (-1) IS NOT A FOCUS OUTSIDE THE STRIP. Without this guard, a rebuild with an empty
  // list would send focus back to row 0, which does not exist, and the tab row would lose the ring
  // under the finger.
  if (menuId[0] && foco >= 0) {
    // With the panel's menu up (or just leaving it), focus goes by IDENTITY: it stays on the title while
    // it exists, and falls on the next one when it leaves. The focus animation is not zeroed: the row
    // that arrives at the place lights up with the spring, without blinking.
    int achou = -1, prox = -1;
    for (i = 0; i < nLinhas; i++) {
      if (achou < 0 && salvos_mesmo_titulo(linhas[i].id, menuId)) achou = i;
      if (prox < 0 && menuProximo[0] && salvos_mesmo_titulo(linhas[i].id, menuProximo)) prox = i;
    }
    if (achou >= 0) foco = achou;
    else if (prox >= 0) foco = prox;
  }
  if (seguirId[0] && foco >= 0) {
    for (i = 0; i < nLinhas; i++)
      if (salvos_mesmo_titulo(linhas[i].id, seguirId)) { foco = i; break; }
    seguirId[0] = 0;
  }
  if (foco >= 0 && foco >= nLinhas) foco = nLinhas > 0 ? nLinhas - 1 : 0;
}

// --- ORGANIZE: groups, order and the place of each cell ------------------------
//
// All of this runs IN THE REBUILD, and only there: the list changes when the catalog, the local
// list or the organization change (the three revisions of listaVelha), and between one change and
// the next the frame only reads the ready `ly`/`lh`. With 300 saved titles the whole account is a
// sort of 300 indices: nothing that shows up in a frame.

// Sections of the built list: the label is where it lives. `vazia` = a category with no title at
// all, which still appears (with a hint in place of the cells): whoever just created "Kids" must
// see "Kids" on the screen.
#define SP_SECOES_MAX (SORG_CAT_MAX + 8)
typedef struct { float y; char rot[SORG_NOME_MAX + 8]; int vazia; } SPSecao;
static SPSecao secoes[SP_SECOES_MAX];
static int nSecoes;
static float alturaConteudo;

// The measures of the three styles. The useful column is SP_INTERNO (696).
//   LISTA     the usual one: 92x138 poster and text beside it, step SP_PASSO.
//   GRADE     4 posters per row, 159x238, title below. 4 and not 5: at 3 m, a 130 px poster
//             no longer lets you read the title below it.
//   PAISAGEM  2 cards 16:9 per row, 338x190, title and support line.
#define SPG_COLS        4
#define SPG_VAO        20.0f
#define SPG_W         ((SP_INTERNO - SPG_VAO * (SPG_COLS - 1)) / SPG_COLS)
#define SPG_POSTER_H  (SPG_W * 1.5f)
#define SPG_H         (SPG_POSTER_H + 48.0f)
#define SPG_PASSO     (SPG_H + 24.0f)
#define SPP_COLS        2
#define SPP_VAO        20.0f
#define SPP_W         ((SP_INTERNO - SPP_VAO * (SPP_COLS - 1)) / SPP_COLS)
#define SPP_IMG_H     (SPP_W * 9.0f / 16.0f)
#define SPP_H         (SPP_IMG_H + 82.0f)
#define SPP_PASSO     (SPP_H + 24.0f)
// Height of the hint for an empty category, below the label.
#define SP_VAZIA_H     64.0f

// What the catalog type says, reduced to the four groups the person sees. Channel: the TV addons
// declare "tv" or "channel", and the app's channel id is "cs:channel:..." (see idbase.h).
// Collection: the type can arrive cut at 8 bytes ("collect"), so the prefix is enough.
static int tipoGrupo(const char *tipo, const char *id, int serie) {
  if (tipo && (!strcmp(tipo, "tv") || !strcmp(tipo, "channel"))) return SPT_CANAL;
  if (id && !strncmp(id, "cs:", 3)) return SPT_CANAL;
  if (tipo && !strncmp(tipo, "coll", 4)) return SPT_COLECAO;
  if (serie) return SPT_SERIE;
  return SPT_FILME;
}

// The year of the meta ("2002", "2022 · 3 temporadas"): the first four-digit number between 1900
// and 2099. 0 when the meta has no year.
static int anoDe(const char *meta) {
  const char *p;
  if (!meta) return 0;
  for (p = meta; *p; p++) {
    if (p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9' &&
        p[2] >= '0' && p[2] <= '9' && p[3] >= '0' && p[3] <= '9' &&
        !(p[4] >= '0' && p[4] <= '9') && (p == meta || !(p[-1] >= '0' && p[-1] <= '9'))) {
      int a = (p[0] - '0') * 1000 + (p[1] - '0') * 100 + (p[2] - '0') * 10 + (p[3] - '0');
      if (a >= 1900 && a <= 2099) return a;
    }
  }
  return 0;
}

// Which section the row falls into, in the current grouping. Smaller number = higher up.
static int grupoDe(const SPLinha *l, int g) {
  if (g == SORG_GRUPO_PROGRESSO) return l->progresso > 0 ? 0 : 1;
  if (g == SORG_GRUPO_TIPO) return l->tipoG;
  if (g == SORG_GRUPO_CATEGORIA) {
    int k = l->cat ? sorg_categoria_indice(l->cat) : -1;
    return k >= 0 ? k : SORG_CAT_MAX;   // "Sem categoria" closes the list
  }
  return 0;
}

// How much is left, for "Menos tempo restante": the minute when there is one, otherwise the
// percentage left (high scale, so that those with minutes come first).
static int restanteDe(const SPLinha *l) {
  if (l->progresso <= 0) return 1 << 30;
  if (l->restanteMin > 0) return l->restanteMin;
  return 100000 + (100 - l->progresso);
}

static int ordemAtual, grupoAtual;
static int compara(const void *pa, const void *pb) {
  const SPLinha *a = &linhas[*(const int *)pa], *b = &linhas[*(const int *)pb];
  int ga = grupoDe(a, grupoAtual), gb = grupoDe(b, grupoAtual), d = 0;
  if (ga != gb) return ga - gb;
  switch (ordemAtual) {
    case SORG_ORDEM_RECENTES:
      // From Trakt or the account we do not know when it was added (quandoS 0): they go last.
      d = (b->quandoS > a->quandoS) - (b->quandoS < a->quandoS);
      break;
    case SORG_ORDEM_NOME: d = strcasecmp(a->titulo, b->titulo); break;
    case SORG_ORDEM_ANO:  d = b->ano - a->ano; break;
    case SORG_ORDEM_NOTA: d = b->nota - a->nota; break;
    case SORG_ORDEM_RESTANTE: {
      int ra = restanteDe(a), rb = restanteDe(b);
      d = (ra > rb) - (ra < rb);
      break; }
    default: break;
  }
  // THE TIEBREAK IS THE ALWAYS ORDER: qsort is not stable, and without this two titles with no year
  // would swap places on every rebuild.
  return d ? d : a->orig - b->orig;
}

// Label of section `g` in the current grouping. It goes through i18n at drawing time (txt_linha),
// except the category name, which belongs to the person.
static void rotuloGrupo(int g, char *dst, size_t tam) {
  static const char *tipos[SPT_N] = { "Filmes", "Séries", "Coleções", "Canais" };
  if (grupoAtual == SORG_GRUPO_PROGRESSO)
    snprintf(dst, tam, "%s", g == 0 ? "Continuar" : (nCont > 0 ? "Não começados" : "Sua lista"));
  else if (grupoAtual == SORG_GRUPO_TIPO)
    snprintf(dst, tam, "%s", g >= 0 && g < SPT_N ? tipos[g] : "Sua lista");
  else if (grupoAtual == SORG_GRUPO_CATEGORIA) {
    const char *n = g < SORG_CAT_MAX ? sorg_categoria_nome_id(sorg_categoria_id(g)) : NULL;
    snprintf(dst, tam, "%s", n ? n : (sorg_n_categorias() > 0 ? "Sem categoria" : "Sua lista"));
  } else snprintf(dst, tam, "%s", "Sua lista");
}

static int novaSecao(float y, int g, int vazia) {
  SPSecao *sc;
  if (nSecoes >= SP_SECOES_MAX) return 0;
  sc = &secoes[nSecoes++];
  sc->y = y;
  sc->vazia = vazia;
  rotuloGrupo(g, sc->rot, sizeof sc->rot);
  return 1;
}

static int expIdx(void);
#define SP_FAIXA_H 150.0f
static float expExtra(void);
static float expExtraBloco(void);
// Places each row: sections, rows, columns.
static void montarLayout(void) {
  int estilo = sorg_estilo(), cols = 1, i, col = 0, fila = -1, gAnt = -999;
  int catVazias = grupoAtual == SORG_GRUPO_CATEGORIA;
  int proximaCat = 0;   // categorias vazias entram na ordem, entre as cheias
  float w = SP_INTERNO, h = SP_LINHA_SALVO, passo = SP_PASSO, vao = 0.0f, y = 0.0f;
  if (estilo == SORG_ESTILO_GRADE) { cols = SPG_COLS; w = SPG_W; h = SPG_H; passo = SPG_PASSO; vao = SPG_VAO; }
  else if (estilo == SORG_ESTILO_PAISAGEM) { cols = SPP_COLS; w = SPP_W; h = SPP_H; passo = SPP_PASSO; vao = SPP_VAO; }
  nSecoes = 0;
  for (i = 0; i < nLinhas; i++) {
    SPLinha *l = &linhas[i];
    int g = grupoDe(l, grupoAtual);
    if (g != gAnt) {
      if (col > 0) { y += passo; col = 0; }
      // The created and still empty categories that come before this section.
      if (catVazias)
        for (; proximaCat < sorg_n_categorias() && proximaCat < g; proximaCat++) {
          novaSecao(y, proximaCat, 1);
          y += (y <= 0.0f ? SP_SECAO_H1 : SP_SECAO_H) + SP_VAZIA_H;
        }
      if (catVazias && g < SORG_CAT_MAX) proximaCat = g + 1;
      novaSecao(y, g, 0);
      y += y <= 0.0f ? SP_SECAO_H1 : SP_SECAO_H;
      gAnt = g;
    }
    if (col == 0) fila++;
    l->lx = (float)col * (w + vao);
    l->ly = y;
    l->lw = w;
    l->lh = h;
    l->fila = fila;
    if (++col >= cols) { col = 0; y += passo; }
  }
  if (col > 0) y += passo;
  if (catVazias)
    for (; proximaCat < sorg_n_categorias(); proximaCat++) {
      novaSecao(y, proximaCat, 1);
      y += (y <= 0.0f ? SP_SECAO_H1 : SP_SECAO_H) + SP_VAZIA_H;
    }
  alturaConteudo = y;
}

static void organizar(void) {
  static int *idx;
  static int capIdx;
  SPLinha *tmp;
  int i;
  ordemAtual = sorg_ordem();
  grupoAtual = sorg_grupo();
  // "Por categoria" with no category created is the same as no group: a "Sem categoria" section
  // alone says nothing.
  if (grupoAtual == SORG_GRUPO_CATEGORIA && sorg_n_categorias() < 1) grupoAtual = SORG_GRUPO_NENHUM;
  if (nLinhas > 1 && (ordemAtual != SORG_ORDEM_SALVOU || grupoAtual != SORG_GRUPO_NENHUM)) {
    if (nLinhas > capIdx) {
      int *n = (int *)realloc(idx, sizeof *idx * (size_t)nLinhas);
      if (n) { idx = n; capIdx = nLinhas; }
    }
    tmp = nLinhas <= capIdx ? (SPLinha *)malloc(sizeof *tmp * (size_t)nLinhas) : NULL;
    if (tmp) {
      for (i = 0; i < nLinhas; i++) idx[i] = i;
      qsort(idx, (size_t)nLinhas, sizeof *idx, compara);
      for (i = 0; i < nLinhas; i++) tmp[i] = linhas[idx[i]];
      memcpy(linhas, tmp, sizeof *tmp * (size_t)nLinhas);
      free(tmp);
    }
  }
  montarLayout();
}

// 1 when the package has the recommendations service. With 0 there is no tab, no badge and no
// network line: the owner publishes builds without NUVIO_REC_URL.
static int temAbas(void) { return 1; }
// "RECURSOS SOCIAIS" (the Settings option that turns off the social side of the app): with it off,
// the Activity and Friends tabs DO NOT EXIST. They disappear from the strip and do not even appear
// in Editar, so nobody turns on what does not work. A single decision point: the "Recursos sociais"
// option of the profile (ajustes_social).
static int recursosSociais(void) { return ajustes_social(); }
// Social only exists with the service; without it the tabs are Salvos and Avisos.
static int temSocial(void) { return recursosSociais() && recomenda_ativo(); }
// Activity exists when there is somewhere for it to come from: the service, or Trakt having already
// brought people in (socialvis.h).
static int temAtividade(void) {
  return recursosSociais() &&
         (temSocial() || socialvis_n_eventos() > 0 || socialvis_n_amigos() > 0);
}
// The tab CAN exist in this package/state (it is not what the person chose to see).
static int abaExiste(int a) {
  if (a == SP_ABA_SOCIAL) return temSocial();
  if (a == SP_ABA_ATIVIDADE) return temAtividade();
  return a >= SP_ABA_SALVOS && a < SP_ABA_N;
}

// THE TABS OF EACH PROFILE (07/10, "Editar"): which ones appear and in what order, saved per profile
// in salvos-abas-p<N>.txt, one line "aba<TAB>id<TAB>0|1" per tab, in the order of the strip. A tab id
// that the file does not know (a future version added one) goes at the end, on; a repeated or invalid
// id is ignored. The file is per TV on purpose: the profile decides, not the account.
static int abaOrdem[SP_ABA_N] = { 0, 1, 2, 3, 4 };
static unsigned char abaLiga[SP_ABA_N] = { 1, 1, 1, 1, 1 };
static int abaPerfil = -1;
static const char *abasArquivo(void) {
  static char nome[40];
  int p = perfis_ativo();
  snprintf(nome, sizeof nome, "salvos-abas-p%d.txt", p > 0 ? p : 1);
  return nome;
}
static void abasPadrao(void) {
  int i;
  for (i = 0; i < SP_ABA_N; i++) { abaOrdem[i] = i; abaLiga[i] = 1; }
}
static void abasCarregar(void) {
  int p = perfis_ativo(), n = 0, i;
  int visto[SP_ABA_N] = { 0 };
  char *b, *linha, *prox;
  if (p == abaPerfil) return;
  abaPerfil = p;
  abasPadrao();
  b = dados_ler(abasArquivo());
  if (!b) return;
  for (linha = b; linha && *linha; linha = prox) {
    char *fim = strchr(linha, '\n');
    int id, on;
    prox = fim ? fim + 1 : NULL;
    if (fim) *fim = 0;
    if (sscanf(linha, "aba\t%d\t%d", &id, &on) != 2) continue;
    if (id < 0 || id >= SP_ABA_N || visto[id]) continue;
    visto[id] = 1;
    abaOrdem[n++] = id;
    abaLiga[id] = on != 0;
  }
  for (i = 0; i < SP_ABA_N; i++)
    if (!visto[i]) { abaOrdem[n++] = i; abaLiga[i] = 1; }
  free(b);
}
static void abasGravar(void) {
  char b[256];
  size_t k = (size_t)snprintf(b, sizeof b, "# nuvio salvos-abas v1\n");
  int i;
  for (i = 0; i < SP_ABA_N; i++)
    k += (size_t)snprintf(b + k, sizeof b - k, "aba\t%d\t%d\n", abaOrdem[i], abaLiga[abaOrdem[i]] ? 1 : 0);
  dados_gravar(abasArquivo(), b);
}
// Ligada: existe e a pessoa quer ver.
static int abaLigada(int a) { return a >= 0 && a < SP_ABA_N && abaExiste(a) && abaLiga[a]; }
static int algumaLigada(void) {
  int i;
  for (i = 0; i < SP_ABA_N; i++) if (abaLigada(i)) return 1;
  return 0;
}
// On the strip: on, the open tab (a notification may open one the person hid, and the strip cannot
// lose the tab the person is on) or, if nothing is on (social dropped and that was all there was),
// Salvos.
static int abaNaFaixa(int a) {
  return abaLigada(a) || (a == aba && abaExiste(a)) || (!algumaLigada() && a == SP_ABA_SALVOS);
}
static int abaPos(int a) {
  int i;
  for (i = 0; i < SP_ABA_N; i++) if (abaOrdem[i] == a) return i;
  return 0;
}
static int proximaAba(int de, int dir) {
  int i = abaPos(de) + dir;
  for (; i >= 0 && i < SP_ABA_N; i += dir)
    if (abaNaFaixa(abaOrdem[i])) return abaOrdem[i];
  return de;
}
static int primeiraAba(void) {
  int i;
  for (i = 0; i < SP_ABA_N; i++) if (abaLigada(abaOrdem[i])) return abaOrdem[i];
  return SP_ABA_SALVOS;
}

// How many rows the current tab draws. One function for both, otherwise scrolling and drawing
// diverge on the first change.
static int nVisiveis(void) {
  // THE SOCIAL TAB ALWAYS HAS ONE MORE ROW: "Adicionar um amigo".
  //
  // Empty, it was a sentence saying there was nothing and nothing more: the D-pad had nowhere to go
  // down, and that is exactly the state the owner got stuck in (1 person registered, 0 contacts on the
  // server). Full, the friends screen would only be reachable through a poster's menu, which means
  // that to add anyone you first had to choose a film.
  if (aba == SP_ABA_SOCIAL) return nSocial;
  if (aba == SP_ABA_AVISOS) return avisos_lista_linhas();   // + "Dispensar todos"
  if (aba == SP_ABA_ATIVIDADE) return nAtv;
  if (aba == SP_ABA_AGENDA) return nAg + 1;   // + "Abrir a agenda completa"
  return nLinhas;
}

// The OPTIONS BAR ("Ordenar", "Agrupar", "Estilo", categories) sits between the tabs and the list,
// and pushes the list SP_OPC_EXTRA down only when it exists.
#define SP_FOCO_BARRA  (-2)
#define SP_OPC_Y     (SP_ABAS_Y + SP_ABAS_H + 14.0f)
#define SP_OPC_H      NV_CTRL_H
#define SP_OPC_EXTRA (SP_OPC_Y + SP_OPC_H + 12.0f - SP_LISTA_Y)
static int temBarra(void);
static float barraAltura(void);
static float listaTopo(void) {
  if (!temBarra()) return SP_LISTA_Y;
  return telefoneui_ativo() ? SP_OPC_Y + barraAltura() + 12 : SP_LISTA_Y + SP_OPC_EXTRA;
}

// 1 while the first-entry question is on screen.
static int consentindo(void) {
  return aba == SP_ABA_SOCIAL && nSocial > 0 && social[0].tipo == SPS_CONSENT_NAO;
}
// 1 while the level question (reach) is on screen.
static int perguntandoAlcance(void) {
  return aba == SP_ABA_SOCIAL && nSocial > 0 && social[0].tipo == SPS_ALC_0;
}

static int spsConta(int t) { return t == SPS_IDENT || t == SPS_SIMKL || t == SPS_LETTERBOXD; }
static float socialAlt(int i) {
  if (i < 0 || i >= nSocial) return 0.0f;
  switch (social[i].tipo) {
    case SPS_REC:       return SPI_H;
    case SPS_SUG:       return SPS_H_SUG;
    case SPS_PEDIDO:    return SPS_H_SUG;
    case SPS_AMIGO:     return SPS_H_AMIGO +
                          ((social[i].idx >= 0 && social[i].idx < REC_CONTATOS_MAX &&
                            cttCadeia[social[i].idx]) ? SPS_CADEIA_H : 0.0f);
    case SPS_ADICIONAR: return SPS_H_PORTA;
    case SPS_MAIS:      return SPS_H_PORTA;
    case SPS_ENCONTRAR: return SPS_H_PORTA;
    case SPS_APARECER:  return SPS_H_APARECER;
    case SPS_ALCANCE:   return SPS_H_ALCANCE;
    case SPS_NOME:      return SPS_H_PREVIA;
    case SPS_IDENT:
    case SPS_SIMKL:
    case SPS_LETTERBOXD:
      return (i > 0 && spsConta(social[i - 1].tipo)) ? 0.0f : SPS_H_CONTAS;
    default:            return SPS_H_CONSENT;
  }
}

// Space BEFORE row `i`, when there is one. There are two cases, and only one of them carries text:
//   SPS_SUG       the header that separates the recommendations from the suggestions. Without it,
//                 an unknown name would appear right below a friend's recommendation and would
//                 read as the sender.
//   SPS_APARECER  silent gap. See SPS_SEP_APARECER.
// Whoever draws must look at the type to know whether it writes the label: a silent gap with the
// suggestions header above it would be worse than no gap at all.
static float socialTopo(void);
#ifdef NV_TOUCH_UI
static float socialPerguntaTelefone(float dx, float y0, float a, int alcance);
#endif
static float socialAntes(int i) {
  // THE FIRST SECTION OF THE LIST has 6 px of air, not 22 (see SP_SECAO_AR1).
  float sh = (i == 0 && socialTopo() <= 0.0f) ? SP_SECAO_H1 : SP_SECAO_H;
  if (i < 0 || i >= nSocial) return 0.0f;
  // BY PERSON: a label with the name of whoever sent it, before the first recommendation of each person.
  if (social[i].tipo == SPS_REC && recVista[social[i].idx]) {
    if (i == 0 || social[i - 1].tipo != SPS_REC || !recVista[social[i - 1].idx]) return sh;
    return 0.0f;
  }
  if (social[i].tipo == SPS_REC && sorg_social() == SORG_SOCIAL_PESSOA) {
    if (i == 0 || social[i - 1].tipo != SPS_REC) return sh;
    return strcmp(recs[social[i].idx].de, recs[social[i - 1].idx].de) ? sh : 0.0f;
  }
  if (social[i].tipo == SPS_APARECER) return SPS_SEP_APARECER;
  // The adjustment sections get a label: "Voce para os outros" before the preview and "Contas ligadas"
  // before the first service.
  if (social[i].tipo == SPS_NOME) return 0.0f;   // the card opens the tab, without a label
  if (spsConta(social[i].tipo)) return (i == 0 || !spsConta(social[i - 1].tipo)) ? sh : 0.0f;
  // The doors open the tab when there is no request; after the requests, a gap.
  if (social[i].tipo == SPS_ENCONTRAR) return i == 0 ? 0.0f : SPS_SEP_APARECER * 1.6f;
  if (social[i].tipo != SPS_SUG && social[i].tipo != SPS_AMIGO && social[i].tipo != SPS_PEDIDO) return 0.0f;
  return (i == 0 || social[i - 1].tipo != social[i].tipo) ? sh : 0.0f;
}

// Height of the text block that opens the list and does not get focus.
static float socialTopo(void) {
  if (aba != SP_ABA_SOCIAL) return 0.0f;
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo() && (consentindo() || perguntandoAlcance()))
    return socialPerguntaTelefone(0, 0, 0, perguntandoAlcance());
#endif
  if (consentindo()) return SPS_CONSENT_TOPO;
  if (perguntandoAlcance()) return SPS_ALC_TOPO;
  // With a request waiting, the "nenhuma recomendacao" text goes away: the requests are the first thing
  // in the tab, and "Adicionar um amigo" stays in the code as before.
  return 0.0f;   // the empty tab has no text of its own: the card and the button say what to do
}

// Copies the list of recommendations into the panel. It COPIES, not a pointer: the list in recomenda.c
// lives behind a mutex that the network thread rewrites, and that is exactly the error that brought
// this file down before (see the long note at SPLinha).
// The request box changed since the last build (the network thread re-read it, or an accept on the
// island removed someone): count and handles, in order.
static int pedidosMudaram(void) {
  int i, n = recomenda_n_pedidos(), k = 0;
  RecPessoa p;
  for (i = 0; i < n; i++) {
    if (!recomenda_pedido(i, &p) || !p.pub[0] || pedJaFeito(p.pub)) continue;
    if (k >= nPeds || strcmp(peds[k].pub, p.pub)) return 1;
    k++;
  }
  return k != nPeds;
}

static void reconstruirSocial(void) {
  int i;
  nRecs = 0;
  nSugs = 0;
  nCtts = 0;
  nPeds = 0;
  nSocial = 0;
  consentEstado = -1;
  if (!temAbas()) return;
  consentEstado = recomenda_aparecer();

  // THE QUESTION COMES BEFORE EVERYTHING, and it is the whole list for as long as it lasts. It is not a
  // poster over a list that can still be read underneath: the request was "when entering for the first
  // time, ask", and a question that can be ignored by scrolling the screen was not asked.
  //
  // THE "NAO" COMES FIRST. It is the default answer, and the first row is the one that gets focus when
  // the D-pad goes down. Whoever presses OK twice without reading ends up on "NAO", the only side where
  // getting it wrong costs nothing to anyone.
  if (consentEstado == REC_APARECER_NAO_PERGUNTADO) {
    social[nSocial].tipo = SPS_CONSENT_NAO; social[nSocial].idx = 0; nSocial++;
    social[nSocial].tipo = SPS_CONSENT_SIM; social[nSocial].idx = 0; nSocial++;
    return;
  }
#if SP_V2
  // THE SECOND QUESTION, the one about the LEVEL: who sees what I watch. Nothing leaves the TV before the
  // answer (recomenda.h, REC_ALCANCE_NAO_PERGUNTADO), so it comes first, before the list, and "Ninguem"
  // is the first row, for the same reason as the "NAO" above.
  alcEstado = recomenda_alcance();
  if (alcEstado == REC_ALCANCE_NAO_PERGUNTADO || escolhendoAlcance) {
    social[nSocial].tipo = SPS_ALC_0; social[nSocial].idx = 0; nSocial++;
    social[nSocial].tipo = SPS_ALC_1; social[nSocial].idx = 0; nSocial++;
    social[nSocial].tipo = SPS_ALC_2; social[nSocial].idx = 0; nSocial++;
    return;
  }
#endif

  for (i = 0; i < REC_MAX && nRecs < REC_MAX; i++)
    if (recomenda_item(i, &recs[nRecs])) nRecs++;
    else break;
  // BY PERSON (salvosorg.h): each person's recommendations together, the people in name order and, within
  // each one, the order of arrival as always. Stable insertion: there are at most REC_MAX (60) rows.
  if (sorg_social() == SORG_SOCIAL_PESSOA) {
    int j;
    for (i = 1; i < nRecs; i++) {
      RecItem t = recs[i];
      for (j = i; j > 0; j--) {
        int d = strcasecmp(recs[j - 1].deNome, t.deNome);
        if (!d) d = strcmp(recs[j - 1].de, t.de);
        if (d <= 0) break;
        recs[j] = recs[j - 1];
      }
      recs[j] = t;
    }
  }
  // THE WATCHED ONES GO TO THE END, in their own group, without changing the order within each half
  // (stable partition).
  rrRev = recresp_revisao();
  { RecItem tmp[REC_MAX];
    int k = 0, pass;
    for (pass = 0; pass < 2; pass++)
      for (i = 0; i < nRecs; i++) {
        int v = recresp_assistida(recs[i].id);
        if (v == pass) tmp[k++] = recs[i];
      }
    memcpy(recs, tmp, sizeof recs[0] * (size_t)nRecs);
    for (i = 0; i < nRecs; i++) {
      memset(&recResp[i], 0, sizeof recResp[i]);
      recResp[i].reacao = RECRESP_SEM_REACAO;
      recresp_ler(recs[i].id, &recResp[i]);
      recVista[i] = (unsigned char)(recResp[i].assistida ? 1 : 0);
    } }
  for (i = 0; i < REC_SUGESTOES_MAX && nSugs < REC_SUGESTOES_MAX; i++)
    if (recomenda_sugestao(i, &sugs[nSugs])) nSugs++;
    else break;

#if SP_V2
  // THE "VOCE PARA OS OUTROS" SECTION: the preview of how friends see you and the level of who sees what
  // you watch, in one card, BEFORE the requests.
  if (nSocial + 1 < SP_SOCIAL_MAX) {
    social[nSocial].tipo = SPS_NOME; social[nSocial].idx = 0; nSocial++;
    social[nSocial].tipo = SPS_ALCANCE; social[nSocial].idx = 0; nSocial++;
  }
#endif
  // THE REQUESTS OPEN THE LIST: they are the only thing in the tab that waits for an answer from whoever
  // is looking.
  { int np = recomenda_n_pedidos();
    for (i = 0; i < np && nPeds < REC_PEDIDOS_MAX; i++)
      if (recomenda_pedido(i, &peds[nPeds]) && peds[nPeds].pub[0] && !pedJaFeito(peds[nPeds].pub)) nPeds++;
    for (i = 0; i < nPeds && nSocial < SP_SOCIAL_MAX; i++) {
      social[nSocial].tipo = SPS_PEDIDO; social[nSocial].idx = (short)i; nSocial++;
    } }
  // ONE BUTTON ONLY for new people: search by name/@nickname and friend code.
  if (nSocial < SP_SOCIAL_MAX) {
    social[nSocial].tipo = SPS_ENCONTRAR; social[nSocial].idx = 0; nSocial++;
  }
  for (i = 0; i < nRecs && nSocial < SP_SOCIAL_MAX; i++) {
    social[nSocial].tipo = SPS_REC; social[nSocial].idx = (short)i; nSocial++;
  }
  // THE FRIENDS ALREADY ADDED, with photo, before "Adicionar um amigo": the tab showed the code and offered
  // to add, but it never showed WHO was already on the list.
  nCtts = recomenda_contatos(ctts, REC_CONTATOS_MAX);
  svRevSocial = socialvis_revisao();
  for (i = 0; i < nCtts; i++) {
    cttSv[i] = (short)socialvis_amigo_indice(ctts[i].id);
    cttCadeia[i] = (unsigned char)socialvis_ultima_enviada(ctts[i].id, NULL);
  }
  // WHO IS WATCHING GOES UP; the friends come BEFORE the suggestions, which are the secondary part and get
  // cut in amigoslista.h.
  { unsigned char vivo[REC_CONTATOS_MAX];
    int ordem[REC_CONTATOS_MAX], nv, k;
    for (i = 0; i < nCtts; i++) {
      const SvAmigo *am = (cttSv[i] >= 0) ? socialvis_amigo(cttSv[i]) : NULL;
      vivo[i] = (unsigned char)(am && am->agora && am->nTit > 0);
    }
    amigoslista_ordem(vivo, nCtts, ordem);
    for (k = 0; k < nCtts && nSocial < SP_SOCIAL_MAX; k++) {
      social[nSocial].tipo = SPS_AMIGO; social[nSocial].idx = (short)ordem[k]; nSocial++;
    }
    nv = amigoslista_sug_visiveis(nSugs, sugAberto);
    for (i = 0; i < nv && nSocial < SP_SOCIAL_MAX; i++) {
      social[nSocial].tipo = SPS_SUG; social[nSocial].idx = (short)i; nSocial++;
    }
    if (nv < nSugs && nSocial < SP_SOCIAL_MAX) {
      social[nSocial].tipo = SPS_MAIS; social[nSocial].idx = 0; nSocial++;
    } }
  // THE SWITCH CLOSES THE TAB, and does not live in Settings. It answers a question that only makes sense
  // looking at this list ("quem me ve?"), and whoever wants to change their mind goes looking for it where
  // the question was asked. The alternative in Settings is described in the report; both can coexist.
  // The switch comes BEFORE the accounts: "Contas ligadas" ends the tab.
  if (nSocial < SP_SOCIAL_MAX) {
    social[nSocial].tipo = SPS_APARECER; social[nSocial].idx = 0; nSocial++;
  }
#if SP_V2
  // TRAKT IN THIS PROFILE (F08). Without the new server, or without both accounts on the device and nothing
  // linked, the row does not exist: there is nothing to offer.
  identVisto = identChave();
  { int sit = recomenda_identidade_situacao(), op = recomenda_identidade_op();
    if ((sit == REC_IDENT_PODE_UNIR || sit == REC_IDENT_UNIDA ||
         op == REC_IDENT_OP_CONFLITO || (op == REC_IDENT_OP_FALHA && sit != REC_IDENT_INDISPONIVEL)) &&
        nSocial < SP_SOCIAL_MAX) {
      social[nSocial].tipo = SPS_IDENT; social[nSocial].idx = 0; nSocial++;
    } }
  if (identServicoVisivel(REC_IDENT_SIMKL) && nSocial < SP_SOCIAL_MAX) {
    social[nSocial].tipo = SPS_SIMKL; social[nSocial].idx = 0; nSocial++;
  }
  if (identServicoVisivel(REC_IDENT_LETTERBOXD) && nSocial < SP_SOCIAL_MAX) {
    social[nSocial].tipo = SPS_LETTERBOXD; social[nSocial].idx = 0; nSocial++;
  }
#endif
}

static void reconstruirAtividade(void) {
  int i;
  atvRev = socialvis_revisao();
  nAtv = socialvis_n_eventos();
  if (nAtv > SV_EVENTOS_MAX) nAtv = SV_EVENTOS_MAX;
  for (i = 0; i < nAtv; i++)
    atvDia[i] = (unsigned char)socialvis_dia(socialvis_evento(i), atvRot[i], sizeof atvRot[i]);
}
// The day label before row `i`, when the day changes.
static float atvAntes(int i) {
  if (i < 0 || i >= nAtv) return 0.0f;
  if (i == 0) return SP_SECAO_H1;
  return (atvDia[i] != atvDia[i - 1] || strcmp(atvRot[i], atvRot[i - 1])) ? SP_SECAO_H : 0.0f;
}

static float agAntes(int i) {
  if (i < 0 || i >= nAg) return 0.0f;
  if (i == 0 || agendaui_painel_grupo_de(agenda_lista(agIdx[i])) !=
                agendaui_painel_grupo_de(agenda_lista(agIdx[i - 1])))
    return 55.0f;   // 51 of the group header + 4, as on the Agenda screen
  return 0.0f;
}

static void reconstruirAgenda(void) {
  int i, n;
  agenda_montar();
  n = agenda_n();
  nAg = 0;
  for (i = 0; i < n && nAg < SPAG_MAX; i++) {
    const AgItem *it = agenda_lista(i);
    int d;
    if (!it || !it->dataProx[0]) continue;
    d = agenda_dias(it->dataProx);
    if (d == AG_SEM_DATA || d < 0) continue;
    agIdx[nAg++] = i;
  }
  agVer = agenda_versao();
}

static const char *rotuloAba(int i);
// The title that the header shows now (the open tab, or the Edit sheet).
static const char *tituloAgora(void) { return editando ? i18n("Editar abas") : i18n(rotuloAba(aba)); }
static int posNaFaixa(int id) {
  int i;
  for (i = 0; i < SP_ABA_N; i++) if (abaOrdem[i] == id) return i;
  return 0;
}
// Arms the transition: stores the current title (it leaves) and restarts the body's spring.
// Only while the panel is standing; once fully open there is nothing to animate.
static void trocaIniciar(int dir) {
  if (!aberto || entrada < 0.9f) { trocaT = 1.0f; trocaV = 0.0f; return; }
  if (trocaT < 0.02f) return;   // ja armada neste quadro (Editar -> outra aba)
  snprintf(tituloAnt, sizeof tituloAnt, "%s", tituloAgora());
  trocaDir = dir < 0 ? -1 : 1; trocaT = 0.0f; trocaV = 0.0f;
}
static void trocarAba(int nova) {
  if (!temAbas() || nova == aba) return;
  trocaIniciar(posNaFaixa(nova) >= posNaFaixa(aba) ? 1 : -1);
  if (aba == SP_ABA_AVISOS) avisos_marcar_lidos();
  aba = nova;
  foco = SP_FOCO_ABAS;
  scrollY = 0.0f; velY = 0.0f;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toquePainel);
  memset(toqueSocial, 0, sizeof toqueSocial);
#endif
  memset(animFoco, 0, sizeof animFoco);
  editLapis = 0;
  if (aba == SP_ABA_AGENDA) { agenda_atualizar_seguidas(); reconstruirAgenda(); }
  if (aba == SP_ABA_ATIVIDADE) { socialvis_atualizar(); reconstruirAtividade(); }
  if (aba == SP_ABA_SOCIAL) {
    // IMMEDIATE QUERY on entering, so an old list is not shown; and the badge goes away because the
    // person is looking right at it.
    //
    // THE ORDER MATTERS: the copy happens BEFORE marking as seen, so the tab's BADGE goes to zero and the
    // row DOTS stay. They are different things: the badge answers "is there anything new?" and the dot
    // answers "which one is new?", and erasing both at the same instant would leave the person looking at
    // a list without knowing why they were alerted. At the next opening of the panel the copy already reads
    // visto=1 and the dots disappear by themselves.
    recomenda_pedir_agora();
    reconstruirSocial();
    // WITH THE QUESTION ON SCREEN NOTHING IS MARKED AS READ. The list is behind it: erasing the badge now
    // would say "you already saw it" about a list nobody saw, and the alert would not come back.
    if (!consentindo()) recomenda_marcar_vistas();
  }
}

// --- OPTIONS BAR, CHOICES AND CATEGORIES -------------------------------
//
// THE REMOTE DECIDES THE DRAWING. Four pills in a single row, each one saying what it is worth now
// ("Ordenar / Recentes"): the D-pad reaches them going up from the list, and OK opens a short choice
// above the panel, the list of options with the current one marked. No menu inside a menu to sort:
// two keys and the effect is already in the list, below.
//
// THE CHOICE ("pop") IS ONE ONLY, for everything: sorting, grouping, style, the list of categories,
// what to do with one, the delete confirmation and the "Mover para" that comes from the poster menu.
// A single state machine for seven uses, for the same reason as teclado.h: two that do the same thing
// diverge at the first fix.
enum { SPB_ORDEM = 0, SPB_GRUPO, SPB_ESTILO, SPB_CATEG, SPB_N };
static int   barraFoco;
static float animBarra[SPB_N];

static const char *ORDEM_CURTO[SORG_ORDEM_N] = {
  "Mais antigos", "Recentes", "Nome", "Ano", "Nota", "Restante" };
static const char *ORDEM_LONGO[SORG_ORDEM_N] = {
  "Salvos mais antigos primeiro", "Salvos mais recentes primeiro", "Nome (A–Z)",
  "Ano (mais novo primeiro)", "Nota do IMDb", "Menos tempo restante" };
static const char *GRUPO_CURTO[SORG_GRUPO_N] = {
  "Progresso", "Tipo", "Categoria", "Nenhum" };
static const char *GRUPO_LONGO[SORG_GRUPO_N] = {
  "Continuar e não começados", "Tipo: filmes, séries, coleções, canais",
  "Minhas categorias", "Sem agrupar" };
static const char *ESTILO_CURTO[SORG_ESTILO_N] = { "Lista", "Grade", "Paisagem" };
static const char *ESTILO_LONGO[SORG_ESTILO_N] = {
  "Lista com capa", "Grade de pôsteres", "Cartões paisagem" };
static const char *ESTILO_ICONE[SORG_ESTILO_N] = {
  "aj_rows-3", "aj_layout-dashboard", "aj_images" };
static const char *SOCIAL_CURTO[SORG_SOCIAL_N] = { "Recentes", "Por pessoa" };
static const char *SOCIAL_LONGO[SORG_SOCIAL_N] = {
  "Mais recentes primeiro", "Agrupar por pessoa" };

static int temBarra(void) {
  if (aba == SP_ABA_SALVOS) return nLinhas > 0;
  if (aba == SP_ABA_SOCIAL) return !consentindo() && !perguntandoAlcance() && nRecs >= 2;
  return 0;
}
static int nChips(void) { return aba == SP_ABA_SALVOS ? SPB_N : 1; }

enum { POP_NADA = 0, POP_ORDEM, POP_GRUPO, POP_ESTILO, POP_SOCIAL, POP_CATS,
       POP_CAT_ACOES, POP_EXCLUIR, POP_MOVER };
#define POP_MAX (SORG_CAT_MAX + 4)
#define POP_LINHA_H   64.0f
#define POP_LINHA_VAO  8.0f
#define POP_VISIVEIS   8
typedef struct {
  char rot[SORG_NOME_MAX + 40];
  const char *icone;
  int  valor, marcado;
} PopLinha;
static PopLinha popL[POP_MAX];
static int   pop, popN, popFoco, popCat;
static float popEntrada, popRol, popAnim[POP_MAX];
static char  popTitulo[200], popSub[200], popItem[24];

// THE APP KEYBOARD (teclado.h) for a category name: letters, numbers, space and hyphen. The first
// letter comes out uppercase (sorg_nome_limpo).
enum { TK_NADA = 0, TK_CRIAR, TK_MOVER, TK_RENOMEAR, TK_NOME_SOCIAL, TK_LETTERBOXD };
static int tecladoPara;
static const char *ALFA_NOME = "abcdefghijklmnopqrstuvwxyz0123456789 -";
#define SP_NOME_LETRAS 24

static void popLinha(const char *rot, const char *icone, int valor, int marcado) {
  PopLinha *l;
  if (popN >= POP_MAX) return;
  l = &popL[popN++];
  snprintf(l->rot, sizeof l->rot, "%s", rot);
  l->icone = icone;
  l->valor = valor;
  l->marcado = marcado;
}

// How many titles of the built list are in category `id`.
static int contaNaCategoria(int id) {
  int i, n = 0;
  for (i = 0; i < nLinhas; i++) if (linhas[i].cat == id) n++;
  return n;
}

static void popAbrir(int tipo) {
  int i, k;
  char b[SORG_NOME_MAX + 40];
  pop = tipo;
  popN = 0;
  popTitulo[0] = popSub[0] = 0;
  switch (tipo) {
    case POP_ORDEM:
      snprintf(popTitulo, sizeof popTitulo, "%s", "Ordenar por");
      for (i = 0; i < SORG_ORDEM_N; i++) popLinha(ORDEM_LONGO[i], NULL, i, i == sorg_ordem());
      break;
    case POP_GRUPO:
      snprintf(popTitulo, sizeof popTitulo, "%s", "Agrupar por");
      for (i = 0; i < SORG_GRUPO_N; i++) popLinha(GRUPO_LONGO[i], NULL, i, i == sorg_grupo());
      break;
    case POP_ESTILO:
      snprintf(popTitulo, sizeof popTitulo, "%s", "Estilo de exibição");
      for (i = 0; i < SORG_ESTILO_N; i++)
        popLinha(ESTILO_LONGO[i], ESTILO_ICONE[i], i, i == sorg_estilo());
      break;
    case POP_SOCIAL:
      snprintf(popTitulo, sizeof popTitulo, "%s", "Organizar recomendações");
      for (i = 0; i < SORG_SOCIAL_N; i++) popLinha(SOCIAL_LONGO[i], NULL, i, i == sorg_social());
      break;
    case POP_CATS:
      snprintf(popTitulo, sizeof popTitulo, "%s", "Categorias");
      snprintf(popSub, sizeof popSub, "%s", "Segure OK num título para mover para uma categoria.");
      popLinha("Nova categoria", "mais", -1, 0);
      for (i = 0; i < sorg_n_categorias(); i++) {
        int id = sorg_categoria_id(i), n = contaNaCategoria(id);
        const char *nome = sorg_categoria_nome_id(id);
        snprintf(b, sizeof b, "%s  ·  %d", nome ? nome : "", n);
        popLinha(b, "aj_folders", id, 0);
      }
      break;
    case POP_CAT_ACOES:
      { const char *nome = sorg_categoria_nome_id(popCat);
        snprintf(popTitulo, sizeof popTitulo, "%s", nome ? nome : ""); }
      popLinha("Renomear", "aj_keyboard", 1, 0);
      popLinha("Excluir categoria", NULL, 2, 0);
      break;
    case POP_EXCLUIR:
      { const char *nome = sorg_categoria_nome_id(popCat);
        snprintf(popTitulo, sizeof popTitulo, i18n("Excluir \xe2\x80\x9c%s\xe2\x80\x9d?"), nome ? nome : ""); }
      snprintf(popSub, sizeof popSub, "%s", "Os títulos continuam nos Salvos, só saem da categoria.");
      popLinha("Cancelar", NULL, 0, 0);
      popLinha("Excluir", NULL, 1, 0);
      break;
    case POP_MOVER: {
      int atual = sorg_categoria_de(popItem);
      const char *tit = "";
      for (i = 0; i < nLinhas; i++)
        if (salvos_mesmo_titulo(linhas[i].id, popItem)) { tit = linhas[i].titulo; break; }
      snprintf(popTitulo, sizeof popTitulo, "%s", "Mover para categoria");
      snprintf(popSub, sizeof popSub, "%s", tit);
      for (i = 0; i < sorg_n_categorias(); i++) {
        int id = sorg_categoria_id(i);
        const char *nome = sorg_categoria_nome_id(id);
        popLinha(nome ? nome : "", "aj_folders", id, id == atual);
      }
      popLinha("Sem categoria", NULL, 0, atual == 0);
      popLinha("Nova categoria", "mais", -1, 0);
      break; }
    default: pop = POP_NADA; return;
  }
  // Focus is born on the option that is worth now; with none marked, on the first one.
  popFoco = 0;
  for (k = 0; k < popN; k++) if (popL[k].marcado) { popFoco = k; break; }
  // "Excluir" never gets the focus: OK twice without reading cancels.
  if (tipo == POP_EXCLUIR) popFoco = 0;
  popRol = 0.0f;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toquePop);
#endif
  popEntrada = 0.0f;
  memset(popAnim, 0, sizeof popAnim);
}

static void tecladoNome(int para, const char *inicial) {
  tecladoPara = para;
  pop = POP_NADA;
  teclado_abrir_com(para == TK_RENOMEAR ? "Renomear categoria" : "Nova categoria",
                    "Ex.: Fim de semana, Kids. Até 24 letras.",
                    SP_NOME_LETRAS, ALFA_NOME, inicial);
}

// OK numa opcao da escolha aberta.
static void popOk(void) {
  int v;
  if (popFoco < 0 || popFoco >= popN) return;
  v = popL[popFoco].valor;
  switch (pop) {
    case POP_ORDEM:  sorg_definir_ordem(v);  pop = POP_NADA; break;
    case POP_GRUPO:  sorg_definir_grupo(v);  pop = POP_NADA; break;
    case POP_ESTILO:
      sorg_definir_estilo(v);
      pop = POP_NADA;
      // The list changed shape: scrolling restarts from where the focus is.
      memset(animFoco, 0, sizeof animFoco);
      break;
    case POP_SOCIAL:
      sorg_definir_social(v);
      pop = POP_NADA;
      reconstruirSocial();
      break;
    case POP_CATS:
      if (v < 0) tecladoNome(TK_CRIAR, NULL);
      else { popCat = v; popAbrir(POP_CAT_ACOES); }
      break;
    case POP_CAT_ACOES:
      if (v == 1) tecladoNome(TK_RENOMEAR, sorg_categoria_nome_id(popCat));
      else popAbrir(POP_EXCLUIR);
      break;
    case POP_EXCLUIR:
      if (v == 1) { sorg_excluir_categoria(popCat); pop = POP_NADA; }
      else popAbrir(POP_CATS);
      break;
    case POP_MOVER:
      if (v < 0) { tecladoNome(TK_MOVER, NULL); break; }
      sorg_mover(popItem, v);
      snprintf(seguirId, sizeof seguirId, "%s", popItem);
      pop = POP_NADA;
      break;
    default: pop = POP_NADA; break;
  }
}

static void popVoltar(void) {
  if (pop == POP_CAT_ACOES || pop == POP_EXCLUIR) popAbrir(POP_CATS);
  else pop = POP_NADA;
}

static void popEvento(const SDL_Event *e) {
  SDL_Keycode k;
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || k == SDLK_LEFT || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    popVoltar(); return;
  }
  if (k == SDLK_DOWN) { if (popFoco + 1 < popN) popFoco++; return; }
  if (k == SDLK_UP)   { if (popFoco > 0) popFoco--; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (!e->key.repeat) popOk();
    return;
  }
}

// OK numa pilula da barra.
static void chipOk(void) {
  if (aba == SP_ABA_SOCIAL) { popAbrir(POP_SOCIAL); return; }
  switch (barraFoco) {
    case SPB_ORDEM:  popAbrir(POP_ORDEM);  break;
    case SPB_GRUPO:  popAbrir(POP_GRUPO);  break;
    case SPB_ESTILO: popAbrir(POP_ESTILO); break;
    default:
      // With no category at all, the category list would only have "Nova": it goes straight to the keyboard.
      if (sorg_n_categorias() < 1) tecladoNome(TK_CRIAR, NULL);
      else popAbrir(POP_CATS);
      break;
  }
}

// What the keyboard returned. Called per frame while a request is pending.
static void tecladoResultado(void) {
  int r, id;
  const char *t;
  if (!tecladoPara || teclado_aberto()) return;
  r = teclado_resultado();
  if (r == TECLADO_NADA) return;
  t = teclado_texto();
#if SP_V2
  // THE NAME FOR FRIENDS: empty goes back to the profile name (recomenda.h).
  if (tecladoPara == TK_NOME_SOCIAL) {
    if (r == TECLADO_PRONTO && t) recomenda_definir_nome(t);
    tecladoPara = TK_NADA;
    return;
  }
  // THE LETTERBOXD USERNAME: declared. Empty or too short does nothing.
  if (tecladoPara == TK_LETTERBOXD) {
    if (r == TECLADO_PRONTO && t && t[0]) { recomenda_identidade_letterboxd_declarar(t); reconstruirSocial(); }
    tecladoPara = TK_NADA;
    return;
  }
#endif
  if (r == TECLADO_PRONTO && t && t[0]) {
    if (tecladoPara == TK_RENOMEAR) sorg_renomear_categoria(popCat, t);
    else if ((id = sorg_criar_categoria(t)) != 0) {
      if (tecladoPara == TK_MOVER) {
        sorg_mover(popItem, id);
        snprintf(seguirId, sizeof seguirId, "%s", popItem);
      }
      // WHOEVER CREATES THE CATEGORY FROM THE BAR WANTS TO SEE IT: the list starts being grouped by category,
      // and "Kids" appears empty, with the hint on how to put something in it. Moving from the poster menu does
      // not change the grouping: the row gets the category badge, which is enough as an answer.
      else sorg_definir_grupo(SORG_GRUPO_CATEGORIA);
    }
  }
  tecladoPara = TK_NADA;
}

// The cell in the row above or below that is nearest, horizontally, to the focused one. In the list it is
// the neighbor; in the grid it is the one in the same column (or the last of the row, when the row below
// is shorter).
static int celulaVizinha(int de, int dir) {
  int i, melhor = -1, alvo;
  float cx, md = 1e9f;
  if (de < 0 || de >= nLinhas) return -1;
  alvo = linhas[de].fila + dir;
  cx = linhas[de].lx + linhas[de].lw * 0.5f;
  for (i = de + dir; i >= 0 && i < nLinhas; i += dir) {
    float d;
    if (dir > 0 ? linhas[i].fila > alvo : linhas[i].fila < alvo) break;
    if (linhas[i].fila != alvo) continue;
    d = linhas[i].lx + linhas[i].lw * 0.5f - cx;
    if (d < 0) d = -d;
    if (d < md) { md = d; melhor = i; }
  }
  return melhor;
}

// Request for "Mover para categoria" coming from the poster menu.
static void popAbrirMover(const char *imdb) {
  snprintf(popItem, sizeof popItem, "%s", imdb);
  popAbrir(POP_MOVER);
}

// Birth from the island (salvospainel.h). `origem` is fixed during the opening; the return destination is
// renewed per frame, because the pill may have changed width (the card alternated) while the panel was open.
static int deIlha, destinoOk;
static GfxRect origem, destino;

void spainel_abrir_de(float x, float y, float w, float h) {
  if (aberto) return;
  spainel_abrir();
  deIlha = 1;
  origem = (GfxRect){ x, y, w, h };
}

void spainel_recolher_para(int ok, float x, float y, float w, float h) {
  destinoOk = ok;
  if (ok) destino = (GfxRect){ x, y, w, h };
}

int spainel_da_ilha(void) { return deIlha && spainel_visivel(); }

void spainel_abrir(void) {
  if (aberto) return;
  deIlha = 0;
  aberto = 1;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toquePainel); toquerol_limpar(&toquePop);
  memset(toqueSocial, 0, sizeof toqueSocial);
#endif
  foco = 0; sugAberto = 0;
  okDesde = 0;
  menuId[0] = menuProximo[0] = 0;
  seguirId[0] = 0;
  pop = POP_NADA;
  barraFoco = 0;
  memset(animBarra, 0, sizeof animBarra);
  abasCarregar();
  editando = 0; editLapis = 0;
  aba = SP_ABA_SALVOS;
  scrollY = 0.0f; velY = 0.0f;
  memset(animFoco, 0, sizeof animFoco);
  // THE SWITCH OPENS IN ITS STATE, and does not slide up to it. The answer may have been reconciled with the
  // server (answered on ANOTHER TV) with the panel closed; without this the person would open the panel and
  // see the ball move on its own, which reads as "someone just touched this here".
  animSw = -1.0f;
  reconstruir();
  // AUDIT (tools/auditoria-release.sh): the Mac smoke test reads this line.
  printf("[spainel] aberto: %d salvos (lista local %d)\n", nLinhas, salvos_n());
  fflush(stdout);
  reconstruirSocial();
  reconstruirAgenda();
  // THE FIRST TAB OF THE PROFILE'S STRIP, not always Salvos.
  { int primeira = primeiraAba();
    if (primeira != SP_ABA_SALVOS) {
      trocarAba(primeira);
      foco = nVisiveis() > 0 ? 0 : SP_FOCO_ABAS;
    } }
}

void spainel_fechar(void) {
  if (aberto && aba == SP_ABA_AVISOS) avisos_marcar_lidos();
  pop = POP_NADA;
  aberto = 0;
}

// Height up to the TOP of row `i`, counting the header of each section. It is not `i * SP_PASSO`: the
// "Não começados" label pushes everything after it down, and without counting that push the scroll to the
// focused row is off by 54 px, enough for the focused card to end up half hidden behind the header.
static float topoDe(int i) {
  float y;
  // THE SOCIAL TAB ADDS UP LINE BY LINE, and does not multiply by a fixed step: its rows have four different
  // heights. It was `i * SP_PASSO` while all of them were recommendations; with a 112 px suggestion in the
  // middle, the multiplication would be wrong from there on and scrolling would stop the focus half outside
  // the window.
  if (aba == SP_ABA_SOCIAL) {
    int k;
    while (i > 0 && i < nSocial && spsConta(social[i].tipo) && spsConta(social[i - 1].tipo)) i--;
    y = socialTopo();
    for (k = 0; k < i && k < nSocial; k++)
      y += socialAntes(k) + socialAlt(k) + SPS_GAP;
    return y + socialAntes(i);
  }
  if (aba == SP_ABA_AVISOS) return avisos_lista_y(i, foco);
  if (aba == SP_ABA_ATIVIDADE) {
    int k;
    y = 0.0f;
    for (k = 0; k < i && k < nAtv; k++) y += atvAntes(k) + SPA_H + SPS_GAP;
    return y + atvAntes(i);
  }
  if (aba == SP_ABA_AGENDA) {
    int k;
    y = 0.0f;
    for (k = 0; k < i && k < nAg; k++) y += agAntes(k) + SPAG_H;
    if (i < nAg) return y + agAntes(i);
    return nAg > 0 ? y + 10.0f : SPAG_VAZIO_H;
  }
  // Label of the first section, always; plus the one for "Não começados" for those that come after it. With
  // nCont == 0 there is no second section: the only one shown is "Sua lista", and the second term must be zero
  // for everyone. Salvos: the place montarLayout has already computed (sections, grid rows).
  return (i >= 0 && i < nLinhas) ? linhas[i].ly : 0.0f;
}

// A Salvos row in focus, that is, something the long OK can hold.
static int linhaSeguravel(void) {
  return aba == SP_ABA_SALVOS && foco >= 0 && foco < nLinhas;
}

// A ROW OF THE ACTIVITY/FRIENDS TABS that the long OK holds: feed title, received recommendation or friend
// (owner, 03/10: "falta o menu contextual na aba activity e friends").
static int linhaSocialSeguravel(void) {
  if (aba == SP_ABA_ATIVIDADE) {
    const SvEvento *ev = foco >= 0 ? socialvis_evento(foco) : NULL;
    return ev && ev->imdb[0];
  }
  if (aba == SP_ABA_SOCIAL && foco >= 0 && foco < nSocial)
    return (social[foco].tipo == SPS_REC && social[foco].idx >= 0 && social[foco].idx < nRecs) ||
           (social[foco].tipo == SPS_AMIGO && social[foco].idx >= 0 && social[foco].idx < nCtts);
  return 0;
}

// WHAT THE EXTRAS OF THE SOCIAL MENU DO. The menu (ctxmenu.c) only returns the index; the action and the row
// are kept here until it answers.
enum { SPX_ASSISTI = 1, SPX_RESPONDER, SPX_PERFIL, SPX_REMOVER,
       SPX_AV_DISPENSAR, SPX_AV_LEMBRETE, SPX_AV_TODOS };
static int      menuSxAcao[CTX_EXTRAS_MAX];
static RecItem  menuSxRec;
static char     menuSxPessoa[96], menuSxNome[64];
static char     menuAvId[72], menuAvImdb[24];

// HOLDING OK ON A ROW OF THE AVISOS TAB (06/10, "muito alerta sem dispensar"): the same menu as the other
// tabs, only with the notice actions: Dispensar, Remover lembrete (shown when the reminder is on) and
// Dispensar todos. The short press keeps opening the target, now decided on release. Dismissing removes the
// row and records the key per profile (avisodisp.h); the series reminder only goes away with "Remover
// lembrete", which also dismisses the notice for that episode.
// After dismissing: focus stays on the row that took its place, on the last one, or goes up to the tabs when
// the list emptied.
static void focoAvisosValido(void) {
  int k = avisos_lista_linhas();
  if (foco < 0) return;
  if (k <= 0) foco = temAbas() ? SP_FOCO_ABAS : 0;
  else if (foco >= k) foco = k - 1;
}
static int linhaAvisoSeguravel(void) {
  return aba == SP_ABA_AVISOS && foco >= 0 && foco < avisos_lista_n();
}
static void abrirMenuAvisos(void) {
  CatItem c;
  CtxExtra ex[CTX_EXTRAS_MAX];
  int n = 0;
  static const CtxExtra DISP = { "Dispensar", "aj_x", 0, NULL, NULL, NULL };
  static const CtxExtra LEMB = { "Remover lembrete", "aj_bell", 0, NULL, NULL, NULL };
  static const CtxExtra TODOS = { "Dispensar todos", "aj_x", 0, NULL, NULL, NULL };
  if (!linhaAvisoSeguravel()) return;
  memset(&c, 0, sizeof c);
  if (!avisos_lista_item(foco, menuAvId, sizeof menuAvId, c.titulo, sizeof c.titulo,
                         menuAvImdb, sizeof menuAvImdb)) return;
  menuSxAcao[n] = SPX_AV_DISPENSAR; ex[n++] = DISP;
  if (menuAvImdb[0]) { menuSxAcao[n] = SPX_AV_LEMBRETE; ex[n++] = LEMB; }
  menuSxAcao[n] = SPX_AV_TODOS; ex[n++] = TODOS;
  ctx_abrir_social(&c, ex, n);
}

static void abrirMenuSocial(void) {
  CatItem c;
  CtxExtra ex[CTX_EXTRAS_MAX];
  int n = 0;
  static const CtxExtra PERFIL = { "Ver perfil", "aj_users", 0, NULL, NULL, NULL };
  // "Já assisti" TAKES THE PLACE of "Marcar como assistido": it writes the account's history first, and only
  // then marks the rec and opens the card (juntaAssistido, ctxmenu.h).
  static const CtxExtra ASSISTI = { "Já assisti", "check", 0, NULL, NULL, NULL, 1 };
  static const CtxExtra RESPONDER = { "Responder", "aj_users", 0, NULL, NULL, NULL };
  static const CtxExtra REMOVER = { "Remover amigo", "aj_x", 1, "Amigos",
    "Remover %s dos amigos?",
    "O vínculo é desfeito nos dois lados e as recomendações não lidas dessa pessoa somem." };
  if (!linhaSocialSeguravel()) return;
  memset(&c, 0, sizeof c);
  memset(&menuSxRec, 0, sizeof menuSxRec);
  menuSxPessoa[0] = menuSxNome[0] = 0;
  if (aba == SP_ABA_ATIVIDADE) {
    const SvEvento *ev = socialvis_evento(foco);
    snprintf(c.imdb, sizeof c.imdb, "%s", ev->imdb);
    snprintf(c.tipo, sizeof c.tipo, "%s", ev->tipo[0] ? ev->tipo : "movie");
    snprintf(c.titulo, sizeof c.titulo, "%s", ev->titulo);
    snprintf(c.poster, sizeof c.poster, "%s", ev->poster[0] ? ev->poster : ev->arte);
    if (ev->pessoaId[0]) {
      snprintf(menuSxPessoa, sizeof menuSxPessoa, "%s", ev->pessoaId);
      menuSxAcao[n] = SPX_PERFIL; ex[n++] = PERFIL;
    }
  } else if (social[foco].tipo == SPS_REC) {
    const RecItem *r = &recs[social[foco].idx];
    menuSxRec = *r;
    snprintf(c.imdb, sizeof c.imdb, "%s", r->imdb);
    snprintf(c.tipo, sizeof c.tipo, "%s", r->tipo[0] ? r->tipo : "movie");
    snprintf(c.titulo, sizeof c.titulo, "%s", r->titulo);
    snprintf(c.poster, sizeof c.poster, "%s", r->poster);
    c.nota = r->nota;
    if (!recVista[social[foco].idx]) { menuSxAcao[n] = SPX_ASSISTI; ex[n++] = ASSISTI; }
    else if (!recResp[social[foco].idx].respondida) { menuSxAcao[n] = SPX_RESPONDER; ex[n++] = RESPONDER; }
    if (r->de[0]) {
      snprintf(menuSxPessoa, sizeof menuSxPessoa, "%s", r->de);
      menuSxAcao[n] = SPX_PERFIL; ex[n++] = PERFIL;
    }
    // O titulo aberto a partir daqui (toque) leva a origem.
    atividade_marcar_origem(r->id, r->imdb, r->deNome);
  } else {
    const RecContato *ct = &ctts[social[foco].idx];
    rec_nome_exibicao(c.titulo, sizeof c.titulo, ct->nome, ct->id);
    snprintf(c.poster, sizeof c.poster, "%s", ct->avatar);
    snprintf(menuSxPessoa, sizeof menuSxPessoa, "%s", ct->id);
    snprintf(menuSxNome, sizeof menuSxNome, "%s", c.titulo);
    menuSxAcao[n] = SPX_PERFIL; ex[n++] = PERFIL;
    menuSxAcao[n] = SPX_REMOVER; ex[n++] = REMOVER;
  }
  ctx_abrir_social(&c, ex, n);
}

// A extra escolhida no menu social (por quadro, em spainel_atualizar).
static void extraSocial(int k) {
  if (k < 0 || k >= CTX_EXTRAS_MAX) return;
  switch (menuSxAcao[k]) {
    case SPX_ASSISTI:
      recresp_marcar_assistida(menuSxRec.id);
      recomenda_pedir_agora();
      reconstruirSocial();
      /* fall through: "se quiser, responder" (the same card as the credits) */
    case SPX_RESPONDER:
      reacao_rec_abrir(menuSxRec.id, menuSxRec.imdb, menuSxRec.titulo, menuSxRec.tipo,
                       menuSxRec.poster, menuSxRec.deNome, SP_X + SP_W * 0.5f);
      break;
    case SPX_PERFIL:
      if (menuSxPessoa[0]) {
        snprintf(pedidoPerfil, sizeof pedidoPerfil, "%s", menuSxPessoa);
        temPedidoPerfil = 1;
        aberto = 0;
      }
      break;
    case SPX_REMOVER:
      if (menuSxPessoa[0]) { recomenda_remover_contato(menuSxPessoa); reconstruirSocial(); }
      if (foco >= nSocial) foco = nSocial > 0 ? nSocial - 1 : 0;
      break;
    case SPX_AV_LEMBRETE:
      // Turns the reminder off (only if still on: toggling would turn it back on) and falls through to dismiss:
      // the notice for that episode goes too.
      if (menuAvImdb[0] && agenda_lembrete(menuAvImdb) == 1) agenda_alternar_lembrete(menuAvImdb);
      /* fall through */
    case SPX_AV_DISPENSAR:
      if (menuAvId[0]) avisos_dispensar(menuAvId);
      focoAvisosValido();
      break;
    case SPX_AV_TODOS:
      avisos_dispensar_todos();
      focoAvisosValido();
      break;
    default: break;
  }
}

// Opens the poster menu over the focused row. The row becomes a CatItem with what the panel knows about it;
// the menu switches to the catalog copy when it exists (see the panel mode in ctxmenu.c).
static void abrirMenu(void) {
  CatItem c;
  const SPLinha *l;
  if (aba == SP_ABA_ATIVIDADE || aba == SP_ABA_SOCIAL) { abrirMenuSocial(); return; }
  if (aba == SP_ABA_AVISOS) { abrirMenuAvisos(); return; }
  if (!linhaSeguravel()) return;
  l = &linhas[foco];
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "%s", l->id);
  snprintf(c.tipo, sizeof c.tipo, "%s", l->serie ? "series" : "movie");
  snprintf(c.titulo, sizeof c.titulo, "%s", l->titulo);
  snprintf(c.poster, sizeof c.poster, "%s", l->poster);
  snprintf(c.meta, sizeof c.meta, "%s", l->meta);
  c.nota = l->nota;
  c.progresso = l->progresso;
  c.temporada = l->temporada;
  c.episodio = l->episodio;
  c.restanteMin = l->restanteMin;
  snprintf(menuId, sizeof menuId, "%s", l->id);
  // The next one, or the previous one when the row is the last: it is where focus goes if the title leaves the list.
  menuProximo[0] = 0;
  if (foco + 1 < nLinhas) snprintf(menuProximo, sizeof menuProximo, "%s", linhas[foco + 1].id);
  else if (foco > 0) snprintf(menuProximo, sizeof menuProximo, "%s", linhas[foco - 1].id);
  ctx_inline_pedir(1);
  ctx_abrir_salvo(&c);
}

// The usual short press: hands over the IMDb and closes, and app.c opens the title.
static void okSocial(void);
static void abrirLinha(void) {
  if (aba == SP_ABA_ATIVIDADE || aba == SP_ABA_SOCIAL) { okSocial(); return; }
  if (aba == SP_ABA_AVISOS) { if (avisos_lista_ok(foco) == 1) spainel_fechar(); return; }
  if (foco >= 0 && foco < nLinhas) {
    snprintf(pedido, sizeof pedido, "%s", linhas[foco].id);
    temPedido = 1;
    aberto = 0;
  }
}

// THE SHORT PRESS on the Activity and Friends tabs: what KEYDOWN did before those rows got the long OK menu
// (now decided on release).
static void okSocial(void) {
  if (aba == SP_ABA_ATIVIDADE) {
    const SvEvento *ev = socialvis_evento(foco);
    if (ev && ev->imdb[0]) {
      snprintf(pedido, sizeof pedido, "%s", ev->imdb);
      temPedido = 1;
      aberto = 0;
    }
    return;
  }
  if (aba == SP_ABA_SOCIAL) {
    if (foco < 0 || foco >= nSocial) return;
    switch (social[foco].tipo) {
      case SPS_CONSENT_NAO:
      case SPS_CONSENT_SIM:
        recomenda_responder_aparecer(social[foco].tipo == SPS_CONSENT_SIM);
        reconstruirSocial();
        // THE LIST STARTS FROM THE TOP after the answer. Keeping focus on row 1 would leave the finger on a suggestion
        // the person did not even see appear, and the next OK would add it as a contact.
        foco = 0;
        scrollY = 0.0f; velY = 0.0f;
        memset(animFoco, 0, sizeof animFoco);
        recomenda_marcar_vistas();
        return;
      case SPS_SUG:
        // ONE ACTION, as the request asked: OK links. The server recalculates the suggestions before accepting, so an
        // id that is no longer on the list (the person revoked it between the screen and the OK) comes back refused.
        if (social[foco].idx >= 0 && social[foco].idx < nSugs)
          recomenda_adicionar_sugerido(sugs[social[foco].idx].id);
        reconstruirSocial();
        if (foco >= nSocial) foco = nSocial > 0 ? nSocial - 1 : 0;
        return;
      case SPS_MAIS:
        sugAberto = 1;
        reconstruirSocial();
        if (foco >= nSocial) foco = nSocial > 0 ? nSocial - 1 : 0;
        return;
      case SPS_PEDIDO:
        // ONE OK ANSWERS. The request leaves the list right away; if the social thread is busy (another operation in
        // flight), nothing is marked and the OK can be repeated.
        if (social[foco].idx >= 0 && social[foco].idx < nPeds) {
          const RecPessoa *p = &peds[social[foco].idx];
          int ok = pedCol ? recomenda_recusar(p->pub) : recomenda_aceitar(p->pub);
          if (ok) {
            if (nPedFeito == REC_PEDIDOS_MAX) {
              memmove(pedFeito[0], pedFeito[1], sizeof pedFeito[0] * (REC_PEDIDOS_MAX - 1));
              nPedFeito--;
            }
            snprintf(pedFeito[nPedFeito++], sizeof pedFeito[0], "%s", p->pub);
            printf("[amigos] pedido %s na aba Amigos\n", pedCol ? "recusado" : "aceito");
            pedCol = 0;
            reconstruirSocial();
            if (foco >= nSocial) foco = nSocial > 0 ? nSocial - 1 : 0;
          }
        }
        return;
      case SPS_ADICIONAR:
        // THE FRIENDS SCREEN. The panel STAYS OPEN behind: the modal is a layer above it, and Back returns focus here,
        // instead of throwing the person back to the home screen.
        recenviar_abrir_amigos();
        return;
      case SPS_ENCONTRAR:
        // Like the friends screen: the panel STAYS open behind the modal.
        pessoas_abrir();
        return;
      case SPS_AMIGO:
        // THE FRIEND'S PROFILE (amigoperfil.h). app.c opens it and the panel closes.
        if (social[foco].idx >= 0 && social[foco].idx < nCtts) {
          snprintf(pedidoPerfil, sizeof pedidoPerfil, "%s", ctts[social[foco].idx].id);
          temPedidoPerfil = 1;
          aberto = 0;
        }
        return;
#if SP_V2
      case SPS_ALC_0:
      case SPS_ALC_1:
      case SPS_ALC_2:
        recomenda_responder_alcance(social[foco].tipo - SPS_ALC_0);
        escolhendoAlcance = 0;
        reconstruirSocial();
        foco = 0;
        scrollY = 0.0f; velY = 0.0f;
        memset(animFoco, 0, sizeof animFoco);
        return;
      case SPS_ALCANCE: {
        // THE THREE SEGMENTS (06/10): OK confirms what the cursor marks. Without a cursor (direct OK), it only lights
        // up on the current value: changing the level is still choosing by reading the sentence, not an OK that cycles.
        int n = recomenda_alcance();
        if (alcCol < 0) { alcCol = (n >= 0 && n <= 2) ? n : 0; return; }
        if (alcCol != n) {
          recomenda_responder_alcance(alcCol);
          printf("[amigos] quem ve: %d\n", alcCol);
        }
        return; }
      case SPS_IDENT: {
        // LINKING IS ONE OK; UNLINKING IS TWO. Unlinking does not undo what was already merged (the contract says so),
        // and it is the direction that is hard to get back from.
        int sit = recomenda_identidade_situacao();
        if (recomenda_identidade_op() == REC_IDENT_OP_INDO) return;
        if (sit == REC_IDENT_UNIDA) {
          if (identConfirma != SPS_IDENT + 1) { identConfirma = SPS_IDENT + 1; return; }
          identConfirma = 0; identSeparando = 1;
          recomenda_identidade_separar();
        } else if (sit == REC_IDENT_PODE_UNIR) {
          identSeparando = 0;
          recomenda_identidade_unir();
        } else recomenda_identidade_op_limpar();
        reconstruirSocial();
        return; }
      case SPS_SIMKL: {
        // The token is the Simkl one from Settings: it is never asked for again here.
        int op = recomenda_identidade_op_de(REC_IDENT_SIMKL), e;
        if (op == REC_IDENT_OP_INDO) return;
        if (op == REC_IDENT_OP_CONFLITO || op == REC_IDENT_OP_RECUSADO || op == REC_IDENT_OP_SEM_SERVICO) {
          recomenda_identidade_op_limpar_de(REC_IDENT_SIMKL);
          reconstruirSocial();
          return;
        }
        recomenda_identidade_op_limpar_de(REC_IDENT_SIMKL);
        e = recomenda_identidade_estado(REC_IDENT_SIMKL);
        if (e == REC_IDENT_E_LIGADO) {
          if (identConfirma != SPS_SIMKL + 1) { identConfirma = SPS_SIMKL + 1; return; }
          identConfirma = 0; identSeparando = 1;
          recomenda_identidade_simkl_separar();
        } else if (e == REC_IDENT_E_PODE) {
          identSeparando = 0;
          recomenda_identidade_simkl_unir();
        }
        reconstruirSocial();
        return; }
      case SPS_LETTERBOXD: {
        int op = recomenda_identidade_op_de(REC_IDENT_LETTERBOXD), e;
        if (op == REC_IDENT_OP_INDO) return;
        if (op == REC_IDENT_OP_CONFLITO || op == REC_IDENT_OP_RECUSADO) {
          recomenda_identidade_op_limpar_de(REC_IDENT_LETTERBOXD);
          reconstruirSocial();
          return;
        }
        recomenda_identidade_op_limpar_de(REC_IDENT_LETTERBOXD);
        e = recomenda_identidade_estado(REC_IDENT_LETTERBOXD);
        if (e == REC_IDENT_E_LIGADO) {
          if (identConfirma != SPS_LETTERBOXD + 1) { identConfirma = SPS_LETTERBOXD + 1; return; }
          identConfirma = 0; identSeparando = 1;
          recomenda_identidade_letterboxd_separar();
          reconstruirSocial();
        } else if (e == REC_IDENT_E_PODE) {
          identSeparando = 0;
          tecladoPara = TK_LETTERBOXD;
          teclado_abrir_com("Seu usuário no Letterboxd",
                            "Só você vê. O servidor não confere se é seu.",
                            30, "abcdefghijklmnopqrstuvwxyz0123456789_", "");
        }
        return; }
      case SPS_NOME:
        tecladoPara = TK_NOME_SOCIAL;
        teclado_abrir_com("Como você aparece",
                          "Seu nome para os amigos. Vazio usa o nome do perfil.",
                          32, "abcdefghijklmnopqrstuvwxyz0123456789 -'", recomenda_minha_exibicao());
        return;
#else
      case SPS_ALC_0: case SPS_ALC_1: case SPS_ALC_2: case SPS_ALCANCE: case SPS_NOME: case SPS_IDENT:
      case SPS_SIMKL: case SPS_LETTERBOXD:
        return;
#endif
      case SPS_APARECER:
        // CHANGING YOUR MIND COSTS ONE OK, in both directions. No confirmation on purpose: turning off is the safe
        // direction, and asking "tem certeza?" to leave a list is the default that makes people give up leaving.
        recomenda_responder_aparecer(recomenda_aparecer() != REC_APARECER_SIM);
        reconstruirSocial();
        return;
      default:
        // THE ACTION THAT MATTERS IS OPENING THE TITLE, and the contract for it already exists: the panel hands over
        // the IMDb and app.c resolves it. It does not know detail.c or the discovery, exactly as before.
        if (social[foco].idx >= 0 && social[foco].idx < nRecs) {
          snprintf(pedido, sizeof pedido, "%s", recs[social[foco].idx].imdb);
          atividade_marcar_origem(recs[social[foco].idx].id, recs[social[foco].idx].imdb,
                                  recs[social[foco].idx].deNome);
          temPedido = 1;
          aberto = 0;
        }
        return;
    }
  }
}

static int teclaOk(SDL_Keycode k) {
  return k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
}

// --- EDIT TABS -----------------------------------------------------------
//
// One row per tab that exists now (the social one, when it is off the air, does not even appear), in the order
// of the strip. Three buttons per row: turn on/off (the eye), up and down; ← → move between them and OK acts.
// One tab must always stay on: the eye of the last one does not turn it off. Each change is saved right away
// (per profile).
static int editIds(int *ids) {
  int i, n = 0;
  for (i = 0; i < SP_ABA_N; i++) if (abaExiste(abaOrdem[i])) ids[n++] = abaOrdem[i];
  return n;
}
static int nLigadas(void) {
  int i, n = 0;
  for (i = 0; i < SP_ABA_N; i++) if (abaLigada(i)) n++;
  return n;
}
static void abrirEditar(void) {
  trocaIniciar(1);
  editando = 1; editLin = 0; editCol = 0; editLapis = 0;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueEditar); toqueEditarOffset = 0;
#endif
}
static void fecharEditar(void) {
  trocaIniciar(-1);
  editando = 0;
  foco = SP_FOCO_ABAS; editLapis = 1;
  // If the open tab was turned off, the strip goes to one that is left.
  if (!abaLigada(aba) && algumaLigada()) trocarAba(primeiraAba());
  editLapis = 1;
  scrollY = 0.0f; velY = 0.0f;
}
static void editarAtivar(void) {
  int ids[SP_ABA_N], n = editIds(ids);
    int id;
    if (editLin >= n) { fecharEditar(); return; }
    id = ids[editLin];
    if (editCol == 0) {
      if (abaLiga[id] && nLigadas() <= 1) return;   // a ultima fica
      abaLiga[id] = !abaLiga[id];
      abasGravar();
    } else {
      int viz = editLin + (editCol == 1 ? -1 : 1);
      if (viz >= 0 && viz < n) {
        int pa = abaPos(id), pb = abaPos(ids[viz]), t = abaOrdem[pa];
        abaOrdem[pa] = abaOrdem[pb]; abaOrdem[pb] = t;
        editLin = viz;
        abasGravar();
      }
    }
}
static void editarTecla(SDL_Keycode k) {
  int ids[SP_ABA_N], n = editIds(ids);
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || k == SDLK_DELETE) {
    fecharEditar(); return;
  }
  if (k == SDLK_UP) { if (editLin > 0) editLin--; if (editLin >= n) editCol = 0; return; }
  if (k == SDLK_DOWN) { if (editLin < n) editLin++; if (editLin >= n) editCol = 0; return; }
  if (k == SDLK_LEFT) { if (editCol > 0) editCol--; return; }
  if (k == SDLK_RIGHT) { if (editLin < n && editCol < 2) editCol++; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) editarAtivar();
}

// Tab change with the arrows with focus ON THE LIST: focus lands on the same index of the new tab if it exists,
// otherwise on the first item (trocarAba puts it on the tabs).
static void trocarAbaDaLista(int d) {
  int antes = foco, nova = proximaAba(aba, d);
  trocarAba(nova);
  if (aba == nova && nVisiveis() > 0) foco = antes < nVisiveis() ? antes : 0;
}
void spainel_evento(const SDL_Event *e) {
#ifdef NV_TOUCH_UI
  if (toquerol_navegacao(e)) { toquerol_limpar(&toquePainel); toquerol_limpar(&toquePop); toquerol_limpar(&toqueEditar); }
#endif
  SDL_Keycode k;
  if (!aberto) return;
  // THE "O QUE ACHOU?" CARD of a rec ("Ja assisti") is a modal over the panel, with its keyboard above it.
  if (reacao_painel_aberta()) { reacao_evento(e, 0); return; }
  // O teclado e a escolha aberta ficam POR CIMA da lista: a tecla e deles.
  if (teclado_aberto()) { teclado_evento(e); return; }
  if (pop) { popEvento(e); return; }
  // THE RELEASE OF OK on a Salvos row: short opens the title, long opens the menu (if spainel_atualizar has
  // not opened it yet at the threshold: a slow frame, or a test without a frame). A release without a
  // KEYDOWN from here is not a click: it is the OK that closed the poster menu, or the one that opened the
  // panel through another door.
  if (e->type == SDL_KEYUP) {
    if (okDesde && teclaOk(e->key.keysym.sym)) {
      Uint32 dur = ponteiro_ok_longo() ? NV_HOLD_MS : SDL_GetTicks() - okDesde;
      okDesde = 0;
      if (dur >= NV_HOLD_MS) abrirMenu();
      else abrirLinha();
    }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (editando) { editarTecla(k); return; }
  // Any other key in the middle undoes the gesture, as on the home screen (observarHold).
  if (!teclaOk(k)) okDesde = 0;
  // The same set of "back" that the side menu accepts, plus LEFT: the panel touches the right edge of the
  // screen, so leaving through it means going left. It is the gesture that perfil.c already had in this
  // same position.
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    spainel_fechar(); return;
  }
  // LEFT ON THE TABS ROW DOES NOT CLOSE IF THERE IS SOMEWHERE TO GO. Beyond that, and beyond the first tab,
  // it keeps being "leave by the edge", the gesture perfil.c already had in this position.
  // On the request row, ← and → choose between Aceitar and Recusar.
  if ((k == SDLK_LEFT || k == SDLK_RIGHT) && aba == SP_ABA_SOCIAL && foco >= 0 &&
      foco < nSocial && social[foco].tipo == SPS_PEDIDO) {
    if (k == SDLK_RIGHT) { pedCol = 1; return; }
    if (pedCol) { pedCol = 0; return; }
  }
#if SP_V2
  // On the "who sees" control, ← and → go through the three segments; from the first one, ← leaves by the
  // edge as on any row.
  if ((k == SDLK_LEFT || k == SDLK_RIGHT) && aba == SP_ABA_SOCIAL && foco >= 0 &&
      foco < nSocial && social[foco].tipo == SPS_ALCANCE) {
    int cur = recomenda_alcance();
    if (alcCol < 0) alcCol = (cur >= 0 && cur <= 2) ? cur : 0;
    if (k == SDLK_RIGHT) { if (alcCol < 2) alcCol++; return; }
    if (alcCol > 0) { alcCol--; return; }
  }
#endif
  // The linked accounts are one row: ← → move between the tiles.
  if ((k == SDLK_LEFT || k == SDLK_RIGHT) && aba == SP_ABA_SOCIAL && foco >= 0 && foco < nSocial &&
      spsConta(social[foco].tipo)) {
    int d = k == SDLK_RIGHT ? 1 : -1;
    if (foco + d >= 0 && foco + d < nSocial && spsConta(social[foco + d].tipo)) { foco += d; return; }
  }
  if (k == SDLK_LEFT) {
    if (temAbas() && foco == SP_FOCO_ABAS && editLapis) { editLapis = 0; return; }
    if (temAbas() && foco == SP_FOCO_ABAS && proximaAba(aba, -1) != aba) {
      trocarAba(proximaAba(aba, -1)); return;
    }
    // On the bar and on the grid, left moves; only in the first column does it leave.
    if (foco == SP_FOCO_BARRA && barraFoco > 0) { barraFoco--; return; }
    if (aba == SP_ABA_SALVOS && foco > 0 && foco < nLinhas &&
        linhas[foco - 1].fila == linhas[foco].fila) { foco--; return; }
    // WITH FOCUS ON THE LIST, left (in the first column) goes back one tab.
    if (foco >= 0 && temAbas() && !ctx_aberto() && proximaAba(aba, -1) != aba) { trocarAbaDaLista(-1); return; }
    spainel_fechar(); return;
  }
  if (k == SDLK_RIGHT) {
    if (temAbas() && foco == SP_FOCO_ABAS && editLapis) return;
    if (temAbas() && foco == SP_FOCO_ABAS) {
      int p = proximaAba(aba, 1);
      if (p != aba) trocarAba(p);
      else editLapis = 1;           // from the last tab, the D-pad goes to the pencil (Editar)
    }
    else if (foco == SP_FOCO_BARRA) { if (barraFoco + 1 < nChips()) barraFoco++; }
    else if (aba == SP_ABA_SALVOS && foco >= 0 && foco + 1 < nLinhas &&
             linhas[foco + 1].fila == linhas[foco].fila) foco++;
    // WITH FOCUS ON THE LIST, right (in the last column) goes forward one tab.
    else if (foco >= 0 && temAbas() && !ctx_aberto() && proximaAba(aba, 1) != aba) trocarAbaDaLista(1);
    return;
  }
  if (k == SDLK_DOWN || k == SDLK_UP) { pedCol = 0; alcCol = -1; }
  // Inside the accounts row, up and down LEAVE it (the D-pad order is the drawing's order: the three tiles
  // are one row).
  if ((k == SDLK_DOWN || k == SDLK_UP) && aba == SP_ABA_SOCIAL && foco > 0 && foco < nSocial &&
      spsConta(social[foco].tipo)) {
    if (k == SDLK_UP) { while (foco > 0 && spsConta(social[foco - 1].tipo)) foco--; }
    else { while (foco + 1 < nSocial && spsConta(social[foco + 1].tipo)) foco++; }
  }
  if (k == SDLK_DOWN) {
    if (foco == SP_FOCO_ABAS) {
      editLapis = 0;
      if (temBarra()) { foco = SP_FOCO_BARRA; if (barraFoco >= nChips()) barraFoco = 0; }
      else if (nVisiveis() > 0) foco = 0;
      return;
    }
    if (foco == SP_FOCO_BARRA) { if (nVisiveis() > 0) foco = 0; return; }
    if (aba == SP_ABA_SALVOS) {
      int v = celulaVizinha(foco, 1);
      if (v >= 0) foco = v;
      return;
    }
    if (foco + 1 < nVisiveis()) foco++;
    return;
  }
  if (k == SDLK_UP) {
    // FROM THE TOP OF THE LIST, UP GOES TO THE BAR (if there is one) AND FROM THERE TO THE TABS, and not to
    // nowhere. Without this the only way to change tab would be to close and reopen the panel.
    // Without tabs the bar is the top: UP goes to it.
    if (foco == SP_FOCO_BARRA) { if (temAbas()) foco = SP_FOCO_ABAS; return; }
    if (foco == SP_FOCO_ABAS) return;
    if (aba == SP_ABA_SALVOS && foco < nLinhas) {
      int v = celulaVizinha(foco, -1);
      if (v >= 0) { foco = v; return; }
      if (temBarra()) foco = SP_FOCO_BARRA;
      else if (temAbas()) foco = SP_FOCO_ABAS;
      return;
    }
    if (foco == 0 && temAbas()) { foco = temBarra() ? SP_FOCO_BARRA : SP_FOCO_ABAS; return; }
    if (foco > 0) foco--;
    return;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (foco == SP_FOCO_BARRA) { if (!e->key.repeat) chipOk(); return; }
    if (foco == SP_FOCO_ABAS) {
      // OK on the tab row toggles, for those who did not discover the arrow.
      if (editLapis) { abrirEditar(); return; }
      { int p = proximaAba(aba, 1); trocarAba(p == aba ? primeiraAba() : p); }
      return;
    }
    if (aba == SP_ABA_AVISOS) {
      // Notice row: short opens, long opens the menu (release/threshold). The last one, "Dispensar todos", acts
      // right away: there is nothing to hold.
      if (linhaAvisoSeguravel()) {
        if (!e->key.repeat && !okDesde) { okDesde = SDL_GetTicks(); if (!okDesde) okDesde = 1; }
        return;
      }
      if (!e->key.repeat && avisos_lista_ok(foco) == 1) spainel_fechar();
      focoAvisosValido();
      return;
    }
    if (aba == SP_ABA_AGENDA) {
      if (e->key.repeat) return;
      if (foco >= 0 && foco < nAg) {
        const AgItem *it = agenda_lista(agIdx[foco]);
        if (it && it->imdb[0]) {
          snprintf(pedido, sizeof pedido, "%s", it->imdb);
          temPedido = 1;
          aberto = 0;
        }
      } else if (foco == nAg) { temPedidoAgenda = 1; aberto = 0; }
      return;
    }
    // ACTIVITY AND FRIENDS: the title and the friend have a menu (long OK); the rest decides on KEYDOWN, as always.
    if (aba == SP_ABA_ATIVIDADE || aba == SP_ABA_SOCIAL) {
      if (linhaSocialSeguravel()) {
        if (!e->key.repeat && !okDesde) { okDesde = SDL_GetTicks(); if (!okDesde) okDesde = 1; }
        return;
      }
      okSocial();
      return;
    }
    // The decision is left for the release (or for the threshold, in spainel_atualizar). The automatic repeat of
    // the remote does not re-arm: the clock belongs to the first KEYDOWN.
    if (linhaSeguravel() && !e->key.repeat && !okDesde) {
      okDesde = SDL_GetTicks();
      if (!okDesde) okDesde = 1;
    }
    return;
  }
}

void spainel_atualizar(float dt, Uint32 agora) {
  int i;
  float alvo, topo, base;
  // The "Segure OK" bar of the poster menu, centered on the panel while it owns the D-pad; outside it, in the
  // center of the screen as always.
  ctx_centro_dica(aberto && (aba == SP_ABA_SALVOS || aba == SP_ABA_ATIVIDADE || aba == SP_ABA_SOCIAL ||
                             aba == SP_ABA_AVISOS ||
                             aba == SP_ABA_AGENDA)
                  ? SP_X + SP_W * 0.5f : -1.0f);
  reacao_painel_atualizar(dt, agora);
  if (!aberto && reacao_painel_aberta()) reacao_fechar();
  if (!aberto) okDesde = 0;
  if (!aberto && entrada < 0.002f) {
    if (entrada != 0.0f) entrada = 0.0f;
    entradaP = entradaV = 0.0f; pilIni = 0; trocaT = 1.0f; trocaV = 0.0f;
    deIlha = 0;
    return;
  }
  // The catalog may have been republished with the panel open (discovery does this several times per cycle),
  // and the account may have marked a title. Without rebuilding, the list would stay as it was at the moment
  // of opening. See listaVelha: the per-frame question is two revisions, not a snapshot of the catalog.
  if (aberto && listaVelha()) reconstruir();
  // O teclado de nome de categoria e o que ele devolveu.
  if (tecladoPara) { teclado_atualizar(dt, agora); tecladoResultado(); }
  // "Mover para categoria" in the poster menu: the choice opens here, above the panel, with the person's categories.
  { const char *id = ctx_pediu_categoria();
    if (id && aberto) popAbrirMover(id); }
  // The bar disappears when it stops making sense (the list emptied, Social has only one recommendation left):
  // focus cannot stay on a place that is no longer drawn.
  if (foco == SP_FOCO_BARRA && !temBarra()) foco = SP_FOCO_ABAS;
  if (barraFoco >= nChips()) barraFoco = nChips() - 1;
  // THE LONG OK THRESHOLD, with the finger still on the button (see okDesde).
  if (aberto && segurar_venceu(SDL_GetTicks(), okDesde, "salvos")) {
    okDesde = 0;
    abrirMenu();
  }
  // The social-row action chosen in the menu ("Ja assisti", "Ver perfil"...).
  { int k = ctx_pediu_extra();
    if (k >= 0 && aberto) extraSocial(k); }
  // "Ja assisti" or the answer changed (here, in the player, or through the thread): the list rebuilds and the
  // rec goes down to "Assistidas".
  if (aberto && aba == SP_ABA_SOCIAL && rrRev != recresp_revisao() && !reacao_painel_aberta()) {
    int f = foco;
    reconstruirSocial();
    foco = f < nSocial ? f : (nSocial > 0 ? nSocial - 1 : 0);
  }
  // The menu closed and the list has already rebuilt what it had to rebuild: focus goes back to being by index,
  // as always.
  if (menuId[0] && !ctx_aberto() && !listaVelha()) menuId[0] = menuProximo[0] = 0;
  // THE SOCIAL LIST ALSO CHANGES WITH THE PANEL OPEN: the recomenda.c thread polls every 60 s, and a
  // recommendation that arrives while the tab is on screen must appear. The copy is cheap (memcpy of up to 60
  // records) and only happens with the Social tab visible.
  // THE SOCIAL LIST ALSO CHANGES WITH THE PANEL OPEN, and now for three reasons, not one: a recommendation
  // arrived, a suggestion arrived (or left), or the answer about appearing was reconciled with the server. This
  // last one happens when the person answered SIM on another TV and this device's record adopted the answer.
  // Without it the question would stay on screen already answered.
  if (aberto && (aba == SP_ABA_SOCIAL || aba == SP_ABA_ATIVIDADE)) socialvis_atualizar();
  if (aberto && agVer != agenda_versao()) {
    reconstruirAgenda();
    if (aba == SP_ABA_AGENDA && foco >= nVisiveis()) foco = nVisiveis() > 0 ? nVisiveis() - 1 : SP_FOCO_ABAS;
  }
  if (aberto && aba == SP_ABA_ATIVIDADE && atvRev != socialvis_revisao()) {
    reconstruirAtividade();
    if (foco >= nAtv) foco = nAtv > 0 ? nAtv - 1 : SP_FOCO_ABAS;
  }
#if SP_V2
  // The "OK de novo para separar" (OK again to unlink) only applies while the focus is on the row.
  if (identConfirma && !(aberto && aba == SP_ABA_SOCIAL && foco >= 0 && foco < nSocial &&
                         social[foco].tipo + 1 == identConfirma)) identConfirma = 0;
#endif
  if (aberto && aba == SP_ABA_SOCIAL &&
      (nRecs != recomenda_n() || nSugs != recomenda_n_sugestoes() || pedidosMudaram() ||
       consentEstado != recomenda_aparecer() || svRevSocial != socialvis_revisao()
#if SP_V2
       || (consentEstado != REC_APARECER_NAO_PERGUNTADO && alcEstado != recomenda_alcance())
       || (consentEstado != REC_APARECER_NAO_PERGUNTADO && identVisto != identChave())
#endif
       )) {
    reconstruirSocial();
    if (foco >= nVisiveis()) foco = nVisiveis() > 0 ? nVisiveis() - 1 : 0;
  }

  // The opening and closing on the spring of the island modal (~0.7 s, short bounce).
  entradaP = mov_mola_assenta(&entradaV, entradaP, aberto ? 1.0f : 0.0f, dt, MOV_MODAL_W, MOV_MODAL_Z);
  entrada = anim_clamp(entradaP, 0.0f, 1.0f);
  trocaT = mov_mola_assenta(&trocaV, trocaT, 1.0f, dt, MOV_CORPO_W, MOV_CORPO_Z);
  if (pilIni) {
    pilX = mov_mola_assenta(&pilXv, pilX, pilAlvoX, dt, MOV_PILULA_W, MOV_PILULA_Z);
    pilW = mov_mola_assenta(&pilWv, pilW, pilAlvoW, dt, MOV_PILULA_W, MOV_PILULA_Z);
  }
  for (i = 0; i < nVisiveis() && i < SP_MAX; i++) {
    float a = (aberto && i == foco) ? 1.0f : 0.0f;
    animFoco[i] = ajustes_animacoes_reduzidas()
      ? a
      : anim_mola(animFoco[i], a, dt,
                  a > animFoco[i] ? NV_MOLA_FOCO : SP_MOLA_DESFOCO);
  }
  // THE SWITCH BALL, on the same spring as the focus (NV_MOLA_FOCO, 95% in 120 ms): both things happen on the
  // same OK, and at different times they would read as a bug.
  //
  // WITH REDUCED ANIMATIONS IT JUMPS, and stays readable: the state is in the POSITION and in the fill, never in
  // the movement. The slide only adds the reading of "this CHANGED", which is a gain for those who can see it
  // and not a condition for understanding the control.
  { float alvoSw = (temAbas() && recomenda_aparecer() == REC_APARECER_SIM)
                   ? 1.0f : 0.0f;
    if (animSw < 0.0f) animSw = alvoSw;   // primeira leitura: assenta sem deslizar
    animSw = ajustes_animacoes_reduzidas()
           ? alvoSw : anim_mola(animSw, alvoSw, dt, NV_MOLA_FOCO); }
  for (i = 0; i < SPB_N; i++) {
    float a = (aberto && foco == SP_FOCO_BARRA && i == barraFoco && !pop) ? 1.0f : 0.0f;
    animBarra[i] = ajustes_animacoes_reduzidas() ? a
      : anim_mola(animBarra[i], a, dt, a > animBarra[i] ? NV_MOLA_FOCO : SP_MOLA_DESFOCO);
  }
  // THE CHOICE: it enters in 140 ms, with the focus on the usual spring, and its list scrolls the minimum for the
  // focused option to fit (seven categories already go past the window).
  if (pop) {
    float alvoR = popRol, topoR = (float)popFoco * (POP_LINHA_H + POP_LINHA_VAO);
    float janela = (float)POP_VISIVEIS * (POP_LINHA_H + POP_LINHA_VAO);
    popEntrada = anim_rampa(popEntrada, 1.0f, dt, 140.0f);
    for (i = 0; i < popN && i < POP_MAX; i++) {
      float a = i == popFoco ? 1.0f : 0.0f;
      popAnim[i] = ajustes_animacoes_reduzidas() ? a
        : anim_mola(popAnim[i], a, dt, a > popAnim[i] ? NV_MOLA_FOCO : SP_MOLA_DESFOCO);
    }
    if (topoR + POP_LINHA_H - alvoR > janela) alvoR = topoR + POP_LINHA_H - janela;
    if (topoR < alvoR) alvoR = topoR;
#ifdef NV_TOUCH_UI
    if (!toquerol_livre(&toquePop))
#endif
    popRol = ajustes_animacoes_reduzidas() ? alvoR : anim_mola(popRol, alvoR, dt, NV_MOLA_FOCO);
  }
  // Scrolls the MINIMUM for the focused row to fit whole, like the Biblioteca grid. Aligning the focused one to
  // the top throws the header out on the first descent, and the person loses track of which panel they are in.
#ifdef NV_TOUCH_UI
  float escalaScroll = gfx_escala();
  if (telefoneui_ativo()) gfx_escala_sair(gfx_escala_ui());
#endif
  alvo = scrollY;
  if (foco == SP_FOCO_ABAS || foco == SP_FOCO_BARRA) alvo = 0.0f;
  else if (nVisiveis() > 0 && foco >= 0 && foco < nVisiveis()) {
    float janela = SP_LISTA_BASE - listaTopo();
    topo = topoDe(foco);
    // THE HEIGHT OF THE FOCUSED ROW, not always SP_POSTER_H: on the Social tab the row can be 84, 112 or 138 px,
    // and using the largest would push the scroll 54 px beyond what is needed on a 104 switch.
    base = topo + (aba == SP_ABA_SOCIAL ? (spsConta(social[foco].tipo) ? SPS_H_CONTAS : socialAlt(foco))
                 : aba == SP_ABA_ATIVIDADE ? SPA_H
                 : aba == SP_ABA_AGENDA ? (foco < nAg ? SPAG_H : SPS_H_ACAO)
                 : aba == SP_ABA_AVISOS ? avisos_lista_altura_linha(foco, foco)
                 : linhas[foco].lh);
    // The open row (accordion) grows downward: the whole of it has to fit.
    if (aba == SP_ABA_SALVOS && expIdx() == foco) {
      if (sorg_estilo() == SORG_ESTILO_LISTA) base += expExtra();
      else base = topo + (sorg_estilo() == SORG_ESTILO_GRADE ? SPG_PASSO : SPP_PASSO) - 12.0f + expExtraBloco();
#ifdef NV_TOUCH_UI
      if (telefoneui_ativo()) {
        GfxRect acao;
        int atual = ctx_inline_foco_rect(SP_LINHA_W, SP_FAIXA_H, &acao);
        if (atual && (atual != toqueInlineAcao || strcmp(toqueInlineId, menuId))) {
          toquerol_limpar(&toquePainel); toqueInlineAcao = atual;
          snprintf(toqueInlineId, sizeof toqueInlineId, "%s", menuId);
        }
        if (atual && base - topo + 2 * SP_FOCO_AR > janela) {
          float inicio = topo;
          if (sorg_estilo() != SORG_ESTILO_LISTA)
            inicio += (sorg_estilo() == SORG_ESTILO_GRADE ? SPG_PASSO : SPP_PASSO) - 12;
          topo = inicio + acao.y; base = topo + acao.h;
        }
      }
#endif
    }
    // The focus air at both ends: the content already starts SP_FOCO_AR below the clip (see SP_FOCO_AR), so above
    // it `topo` is enough, and below there are two.
    if (base + 2.0f * SP_FOCO_AR - alvo > janela) alvo = base + 2.0f * SP_FOCO_AR - janela;
    if (topo - alvo < 0.0f) alvo = topo;
  }
  if (alvo < 0.0f) alvo = 0.0f;
#ifdef NV_TOUCH_UI
  if (toquerol_livre(&toquePainel)) { scrollY = toquerol_clamp(scrollY, 0, toquePainelMax()); velY = 0; }
  else
#endif
  scrollY = anim_mola2_reduzida(&velY, scrollY, alvo, dt, NV_MOLA2_SCROLL,
                                ajustes_animacoes_reduzidas());
#ifdef NV_TOUCH_UI
  if (!ctx_inline_painel_ativo()) { toqueInlineAcao = 0; toqueInlineId[0] = 0; }
  gfx_escala_sair(escalaScroll);
#endif
}

// "Salvo há 2 horas". THE WHOLE SENTENCE goes through i18n as a FORMAT, not assembled from pieces: "há" and
// "atrás" swap places in translation, and a patched sentence here would come out as "2 horas ago" in English.
static void quandoTexto(char *dst, size_t tam, long long quandoS) {
  long long agora = (long long)time(NULL);
  long long d = agora - quandoS;
  if (quandoS <= 0) { dst[0] = 0; return; }
  if (d < 0) d = 0;
  if (d < 90)            snprintf(dst, tam, "%s", i18n("Salvo agora"));
  else if (d < 5400)     snprintf(dst, tam, i18n("Salvo há %d min"), (int)(d / 60));
  else if (d < 172800)   snprintf(dst, tam, i18n("Salvo há %d h"),   (int)(d / 3600));
  else                   snprintf(dst, tam, i18n("Salvo há %d dias"),(int)(d / 86400));
}

// The catalog stores the position as a percentage and the rest in minutes. With both values present, this is an
// honest approximation of the part already seen: restante * p / (100 - p). We do not use p=100 (division by
// zero), nor invent minutes when the source only brought the percentage.
static int minutosAssistidosAprox(const SPLinha *l) {
  int p = l ? l->progresso : 0;
  if (p <= 0 || p >= 100 || l->restanteMin <= 0) return 0;
  return (int)(((float)l->restanteMin * (float)p /
                (100.0f - (float)p)) + 0.5f);
}

static void restanteTexto(char *dst, size_t tam, const SPLinha *l) {
  if (l->temporada > 0 && l->episodio > 0 && l->restanteMin > 0)
    snprintf(dst, tam, i18n("T%dE%d · %d min restantes"),
             l->temporada, l->episodio, l->restanteMin);
  else if (l->temporada > 0 && l->episodio > 0)
    snprintf(dst, tam, i18n("T%dE%d · retomar"), l->temporada, l->episodio);
  else if (l->restanteMin > 0)
    snprintf(dst, tam, i18n("%d min restantes"), l->restanteMin);
  else
    snprintf(dst, tam, "%s", i18n("Retomar"));
}

static void legendasDaBarra(SPLinha *l) {
  int vistoMin;
  l->txtRestante[0] = l->txtVisto[0] = 0;
  if (l->progresso <= 0) return;
  restanteTexto(l->txtRestante, sizeof l->txtRestante, l);
  vistoMin = minutosAssistidosAprox(l);
  if (vistoMin > 0) {
    char mins[80];
    snprintf(mins, sizeof mins, i18n("%d min assistidos"), vistoMin);
    snprintf(l->txtVisto, sizeof l->txtVisto, "≈%s", mins);
  } else {
    snprintf(l->txtVisto, sizeof l->txtVisto, i18n("%d%% assistido"), l->progresso);
  }
}


// The focus arrives like a spring, but the surface does not have to follow a straight line. The smoothstep lets
// the first pixels settle on the dark background and holds the accent's last glow: a more "material" entrance,
// without creating overshoot or a longer animation.
static float focoVisual(float f) {
  f = anim_clamp(f, 0.0f, 1.0f);
  return f * f * (3.0f - 2.0f * f);
}

// GLASS UI (owner, 02/10, mockup "ilha" screen 3): ROW FOCUS = SURFACE ONE STEP LIGHTER, in both materials:
// white at 12 % over the glass, opaque gray over the solid. No ring, no full block on the accent, and therefore
// NOT inverting the text: the focused row keeps the resting colors, and the accent is kept for the state (the
// "nao lida" bar, the live dot, the tab badge). At rest the row has no surface at all: it lives directly on the
// island, like the rows of the Fontes sheet. focoTexto still exists for the chips and buttons (botaoSup), which
// are BUTTON FOCUS, and those do invert.
static float focoTexto(float f) { (void)f; return 0.0f; }

static void superficieItem(GfxRect r, float raio, float f, float a) {
  float v = focoVisual(f);
  if (v <= .001f || a <= .001f) return;
  if (gfx_foco_placa(r, raio, v, a)) return;
  if (ajustes_vidro()) {
    gfx_cor(r, raio, 1, 1, 1, .12f * v * a);
    return;
  }
  // ON THE SOLID THE FOCUSED ROW RISES: #2b2d34 with the mockup's short shadow (".row.foco" solid: 0 10px 30px at
  // 40 %) and the 1 px light line at the top ("inset 0 1px 0" at 6 %). Without the shadow the gray step over the
  // panel's gray is the only signal, and from afar it disappears.
  gfx_rect((GfxRect){ r.x - 14.0f, r.y - 2.0f, r.w + 28.0f, r.h + 30.0f }, 0, GFX_SOMBRA,
           1.0f, 0, 0, 0.5f, 0, 0, 0, .30f * v * a);
  gfx_cor(r, raio, .169f, .176f, .204f, v * a);
  { float rp = raio * (r.h < r.w ? r.h : r.w);
    gfx_cor((GfxRect){ r.x + rp, r.y, r.w - 2.0f * rp, 1.0f }, 0.0f, 1, 1, 1, .06f * v * a); }
}

// ADJUSTMENT BOX (the appear switch, level and name): it needs a resting background, otherwise the switch floats
// without showing where the row starts. One step below focus: white at 5 % on the glass, opaque gray on the solid.
static void superficieCaixa(GfxRect r, float raio, float f, float a) {
  if (ajustes_vidro()) gfx_cor(r, raio, 1, 1, 1, .05f * a);
  else gfx_cor(r, raio, .098f, .102f, .118f, a);
  superficieItem(r, raio, f, a);
}

// BUTTON FOCUS (bar chips, "Adicionar um amigo", the consent answers): the same chipFolha as the Fontes sheet. Rest
// is white at 8 % (glass) or opaque gray (solid); focus = FULL pill in the accent (on the glass gfx_vidro_pilula_cheia,
// on the solid with the button light behind), and the text goes to ajustes_tinta_foco (the caller uses focoVisual,
// not focoTexto).
static void botaoSup(GfxRect r, float raio, float f, float a) {
  float v = focoVisual(f), ar, ag, ab;
  if (ajustes_vidro()) gfx_cor(r, raio, 1, 1, 1, .08f * (1.0f - v) * a);
  else gfx_cor(r, raio, .14f, .148f, .17f, (1.0f - v) * a);
  if (v <= .001f) return;
  if (ajustes_vidro()) { gfx_vidro_pilula_cheia(r, raio, v, a); return; }
  ajustes_acento(&ar, &ag, &ab);
  botao_luz(r, v * .55f, a);
  gfx_cor(r, raio, ar, ag, ab, v * a);
}

// SPACED UPPERCASE (".kick" of the mockup: 15 bold, 0.14 em): the header kicker and the chip labels. The same
// calculation as caixaAlta in streams.c: i18n before the uppercase, because the language table keeps the normal
// sentence. x = -1 only measures.
static float caixaAltaIlha(const char *s, int r, int g, int b, float x, float y, float a) {
  char up[200];
  size_t k;
  snprintf(up, sizeof up, "%s", i18n(s));
  for (k = 0; up[k]; k++)
    if (up[k] >= 'a' && up[k] <= 'z') up[k] = (char)(up[k] - 32);
    else if ((unsigned char)up[k] == 0xC3 && up[k + 1] && (unsigned char)up[k + 1] >= 0xA0 &&
             (unsigned char)up[k + 1] <= 0xBE) { up[k + 1] = (char)((unsigned char)up[k + 1] - 0x20); k++; }
  return txt_tracking(TXT_MINI, up, r, g, b, x, y, a, 2.1f);
}
static float secaoAlt(int primeira) { return primeira ? SP_SECAO_H1 : SP_SECAO_H; }
static void desenhaSecao(float x, float y, const char *rotulo, float a, int primeira) {
  TxtLinha t = txt_linha_corta(TXT_ILHA_SECAO, rotulo, 243, 242, 239, 255, SP_INTERNO);
  float ty = y + (primeira ? SP_SECAO_AR1 : SP_SECAO_AR);
  txt_desenhar_alpha(t, x + SP_PAD, ty, a);
  gfx_cor((GfxRect){ x + SP_LINHA_X, ty + SP_SECAO_TXT + 10.0f, SP_LINHA_W, 1.0f }, 0.0f,
          1.0f, 1.0f, 1.0f, 0.08f * a);
}

// Section with the count beside it (in digits, with no new i18n key), in weak ink.
static void desenhaSecaoN(float x, float y, int n, const char *rotulo, float a, int primeira) {
  desenhaSecao(x, y, rotulo, a, primeira);
  if (n > 0) {
    char num[16];
    TxtLinha t = txt_linha_corta(TXT_ILHA_SECAO, rotulo, 243, 242, 239, 255, SP_INTERNO);
    TxtLinha c;
    snprintf(num, sizeof num, "%d", n);
    c = txt_linha(TXT_ILHA_SECAO, num, 243, 242, 239, 255);
    txt_desenhar_alpha(c, x + SP_PAD + (float)t.w + 14.0f,
                       y + (primeira ? SP_SECAO_AR1 : SP_SECAO_AR), a * 0.45f);
  }
}

// --- THE ISLAND ROW ---------------------------------------------------------
// One grammar for everything that has a face or a cover (feed, recommendation, friend, suggestion, notice): the
// surface from 26 to 26 from the edges, radius 22, 18/22 indent; the face 52 from the left, 18 px; the text in up
// to three storeys and, when there is one, the 52x76 COVER ON THE RIGHT. The storeys, from the mockup's CSS:
//   name    24 semibold, white at 88 % (100 % on focus) + the verb 24 regular at 55 %
//   title   19 regular at 62 %, 4 px below
//   when    15 regular at 38 %, 4 px below
// The ink is the mockup's color (#f3f2ef) with ALPHA, not an opaque gray: over the glass the secondary text lets
// the art through in the same way as in the CSS, and the text cache key stays one per color.
static TxtLinha txtIlha(TxtEstilo e, const char *s, float maxW) {
  return txt_linha_corta(e, s, SPI_FG_R, SPI_FG_G, SPI_FG_B, 255, maxW);
}
// The row's surface: only on focus (the rows live directly on the island).
static GfxRect linhaIlhaRet(float dx, float y, float h) {
  return (GfxRect){ SP_X + dx + SP_LINHA_X, y, SP_LINHA_W, h };
}
// Name + verb on the same baseline. The name goes from 88 % to full white with focus, like ".row.foco" in the
// mockup; the verb stays at 55 %.
static float nomeVerboEst(TxtEstilo es, const char *nome, const char *verbo, float x, float y,
                          float larg, float v, float a) {
  TxtLinha n = txtIlha(es, nome, larg * 0.6f);
  TxtLinha nb = txt_linha_corta(es, nome, 255, 255, 255, 255, larg * 0.6f);
  txt_desenhar_alpha(n, x, y, a * 0.88f * (1.0f - v));
  txt_desenhar_alpha(nb, x, y, a * v);
  if (verbo && verbo[0] && larg - (float)n.w - 7.0f > 40.0f) {
    TxtLinha vb = txtIlha(TXT_ILHA_CORPO, verbo, larg - (float)n.w - 7.0f);
    txt_desenhar_alpha(vb, x + (float)n.w + 7.0f, y, a * 0.55f);
  }
  return (float)n.w;
}
static float nomeVerbo(const char *nome, const char *verbo, float x, float y, float larg,
                       float v, float a) {
  return nomeVerboEst(TXT_ILHA_NOME, nome, verbo, x, y, larg, v, a);
}
// The three storeys from `tx`, centered on the row's height `h` when storeys are missing (the mockup centers the
// block beside the face, align-items).
static void andaresIlha(float tx, float y, float h, float larg, float v, float a,
                        const char *nome, const char *verbo, const char *l2, const char *l3) {
  float bloco = 29.0f + (l2 && l2[0] ? 27.0f : 0.0f) + (l3 && l3[0] ? 22.0f : 0.0f);
  float ty = y + (h - bloco) * 0.5f;
  nomeVerbo(nome, verbo, tx, ty, larg, v, a);
  ty += 29.0f + 4.0f;
  if (l2 && l2[0]) {
    txt_desenhar_alpha(txtIlha(TXT_ILHA_SUB, l2, larg), tx, ty, a * 0.62f);
    ty += 23.0f + 4.0f;
  }
  if (l3 && l3[0]) txt_desenhar_alpha(txtIlha(TXT_ILHA_HORA, l3, larg), tx, ty, a * 0.38f);
}
// THE FACE: the photo, or the disc in the person's color with the initial at 20 bold (".av" of the mockup).
// rec_avatar draws the initial in the CALLOUT of 28, too big for the 52 disc, so its letter goes in white (" ")
// and the initial is written here. LIVE, the red ring and the dot stay: they are state, and state is what carries
// color on the island.
static void rostoIlha(GfxRect r, const char *url, const char *nome, const char *id,
                      int vivo, float a, Uint32 agora) {
  GLuint foto = (url && url[0]) ? tex_obter_larg(url, (int)r.w) : 0;
  if (vivo) gfx_anel_fora(r, 0.5f, 3.0f, 3.0f, SVD_VIVO_R, SVD_VIVO_G, SVD_VIVO_B, a);
  rec_avatar(r, url, foto ? nome : " ", id && id[0] ? id : nome, a);
  if (!foto) {
    char ini[8];
    size_t z = 1;
    TxtLinha l;
    if (!nome || !nome[0]) nome = "?";
    while (z < 4 && (nome[z] & 0xc0) == 0x80) z++;
    memcpy(ini, nome, z);
    ini[z] = 0;
    if (ini[0] >= 'a' && ini[0] <= 'z') ini[0] = (char)(ini[0] - 32);
    l = txt_linha(TXT_ILHA_INICIAL, ini, 255, 255, 255, 255);
    txt_desenhar_alpha(l, r.x + (r.w - l.w) * 0.5f, r.y + (r.h - l.h) * 0.5f, a);
  }
  if (vivo) {
    float pd = r.w * 0.26f;
    svd_ponto_vivo(r.x + r.w * 0.5f + r.w * 0.5f * 0.7071f,
                   r.y + r.h * 0.5f + r.w * 0.5f * 0.7071f, pd, pd * 0.18f, a, agora);
  }
}
// THE COVER ON THE RIGHT (".cap"): 52x76, radius 9, with the 22 indent of the row.
// The art FILLS the box (cover), cut by the radius: a poster that arrives in another proportion (16:9 art in
// place of 2:3) would come out with black bands inside the cover, which is what the first capture showed.
static void capaArte(GfxRect r, const char *url, float raioPx, float a) {
  GLuint tex = url && url[0] ? tex_obter_larg(url, (int)r.w) : 0;
  float raio = raioPx / (r.w < r.h ? r.w : r.h);
  if (tex) {
    gfx_tex_aspect_atual = tex_aspecto(url);
    gfx_card_forcar_cover_atual = 1.0f;
    gfx_rect(r, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, raio, 0, 0, 0, a);
    gfx_card_forcar_cover_atual = 0.0f;
    gfx_tex_aspect_atual = 0.0f;
  } else {
    gfx_cor(r, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
  }
}
// THE LANDSCAPE art of a recommendation: the title's background in the catalog, or the one from the metahub by
// IMDb id (the same rule as artemetahub.h). If it fails, the poster is cut in the same frame: the card stays
// landscape, on purpose.
static void capaDeitadaIlha(float dx, float y, float h, const char *imdb, const char *poster, float a) {
  GfxRect c = { SP_X + dx + SP_LINHA_X + SP_LINHA_W - SP_LINHA_PADX - SPI_CAPD_W,
                y + (h - SPI_CAP_H) * 0.5f, SPI_CAPD_W, SPI_CAP_H };
  char arte[512] = "";
  int k = imdb && imdb[0] ? cat_indice_por_imdb(imdb) : -1;
  const CatItem *it = k >= 0 ? cat_item(k) : NULL;
  if (it && it->backdrop[0]) snprintf(arte, sizeof arte, "%s", it->backdrop);
  else if (imdb && !strncmp(imdb, "tt", 2))
    snprintf(arte, sizeof arte, "https://images.metahub.space/background/medium/%s/img", imdb);
  capaArte(c, arte[0] && !tex_falhou(arte) ? arte : poster, SPI_CAP_RAIO, a);
}
static void capaIlha(float dx, float y, float h, const char *url, float a) {
  GfxRect c = { SP_X + dx + SP_LINHA_X + SP_LINHA_W - SP_LINHA_PADX - SPI_CAP_W,
                y + (h - SPI_CAP_H) * 0.5f, SPI_CAP_W, SPI_CAP_H };
  capaArte(c, url, SPI_CAP_RAIO, a);
}
// The IMDb rating as text ("IMDb 8,1"), with the language's separator.
static void notaTexto(char *dst, size_t tam, int nota) {
  if (nota <= 0) { dst[0] = 0; return; }
  snprintf(dst, tam, idioma_ponto_decimal(ajustes_idioma()) ? "IMDb %d.%d" : "IMDb %d,%d",
           nota / 10, nota % 10);
}
// Joins `parte` to the end of `dst` with " · ".
static void juntar(char *dst, size_t tam, const char *parte) {
  size_t k = strlen(dst);
  if (!parte || !parte[0] || k + 1 >= tam) return;
  snprintf(dst + k, tam - k, "%s%s", k ? " \xc2\xb7 " : "", parte);
}

// `dx` is the offset of the entrance animation. It NEEDS to get this far: the rows are drawn in absolute
// coordinates, and without adding the same `dx` as the panel they would stay still in the final place while the
// frame still slides, and the content would appear before the box that holds it.
static const char *tipoRotulo(const SPLinha *l) {
  switch (l->tipoG) {
    case SPT_CANAL:   return "Canal";
    case SPT_COLECAO: return "Coleção";
    case SPT_SERIE:   return "Série";
    default:          return "Filme";
  }
}

// The thin progress bar ON TOP of the art (grid and landscape): the same reading as the home, a dark track and a
// fill in the highlight color.
static void barraSobreArte(GfxRect arte, int progresso, float a) {
  float p = anim_clamp(progresso / 100.0f, 0.0f, 1.0f), pr, pg, pb;
  GfxRect t = { arte.x + 10.0f, arte.y + arte.h - 14.0f, arte.w - 20.0f, 5.0f };
  GfxRect c = t;
  if (progresso <= 0) return;
  ajustes_acento(&pr, &pg, &pb);
  c.w = t.w * p;
  if (ajustes_vidro()) gfx_vidro_chip(t, 0.5f, 0.55f, a);
  else gfx_cor(t, 0.5f, 0.0f, 0.0f, 0.0f, 0.55f * a);
  if (c.w > t.h) gfx_cor(c, 0.5f, pr, pg, pb, a);
}

// The art of a cell: texture by the drawing width (tex_obter_larg, the long note in desenhaLinha), cut to `cover`,
// or the skeleton.
static void arteCelula(GfxRect r, const char *url, float raio, float a) {
  GLuint tex = url && url[0] ? tex_obter_larg(url, (int)r.w) : 0;
  if (tex) {
    gfx_tex_aspect_atual = tex_aspecto(url);
    gfx_card_forcar_cover_atual = 1.0f;
    gfx_rect(r, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, raio, 0, 0, 0, a);
    gfx_card_forcar_cover_atual = 0.0f;
    gfx_tex_aspect_atual = 0.0f;
  } else {
    gfx_cor(r, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
  }
}

// A LINHA EXPANDIDA (acordeao): o indice da linha aberta e o quanto ela cresce.
static int expIdx(void) {
  int i;
  if (ctx_inline_t() < 0.003f || !menuId[0]) return -1;
  for (i = 0; i < nLinhas; i++) if (!strcmp(linhas[i].id, menuId)) return i;
  return -1;
}
static float expExtra(void) {
  float h = ctx_inline_altura(SP_LINHA_W, SP_FAIXA_H);
  return (h > SP_LINHA_SALVO ? h - SP_LINHA_SALVO : 0.0f) * ctx_inline_t();
}
static float expExtraBloco(void) {
  return (ctx_inline_altura(SP_LINHA_W, SP_FAIXA_H) + 8.0f) * ctx_inline_t();
}
// Grid and landscape: the block opens right below the row of the focused card (which stays there, lit), with the
// art strip, the information and the pills.
static void desenhaBlocoAberto(int i, float dx, float y, float a) {
  const SPLinha *l = &linhas[i];
  float e = ctx_inline_t(), hc = ctx_inline_altura(SP_LINHA_W, SP_FAIXA_H);
  float lx = SP_X + dx + SP_LINHA_X, ca = e < 0.6f ? 0.0f : (e - 0.6f) / 0.4f;
  GfxRect row = { lx, y, SP_LINHA_W, hc * e }, faixa = { lx + 18.0f, y + 18.0f, SP_LINHA_W - 36.0f, SP_FAIXA_H };
  superficieItem(row, SP_LINHA_RAIO / row.h, 1.0f, a * (e < 0.3f ? e / 0.3f : 1.0f));
  if (ca > 0.0f) {
    capaArte(faixa, l->fundo[0] ? l->fundo : l->poster, 22.0f, a * ca);
    gfx_veu_base(faixa, 22.0f / faixa.h, 0.62f, 0.7f * a * ca);
#ifdef NV_TOUCH_UI
    if (telefoneui_ativo()) ctx_inline_recorte((GfxRect){SP_X + dx, listaTopo(), SP_W, SP_LISTA_BASE - listaTopo()});
#endif
    ctx_inline_desenhar(lx, y, SP_LINHA_W, SP_FAIXA_H, a * ca);
  }
}

// The focused row opened INSIDE the panel: the cover grows into an art strip (with the logo) at the top and, below
// it, meta, ratings, synopsis and the action pills.
static void desenhaLinhaAberta(int i, float dx, float y, float a) {
  const SPLinha *l = &linhas[i];
  float e = ctx_inline_t(), h = SP_LINHA_SALVO + expExtra();
  float px = SP_X + dx + SP_PAD, lx = SP_X + dx + SP_LINHA_X;
  GfxRect poster = { px, y + SP_LINHA_PADY, SP_POSTER_W, SP_POSTER_H };
  GfxRect faixa = { lx + 18.0f, y + 18.0f, SP_LINHA_W - 36.0f, SP_FAIXA_H }, r, row;
  float ca = e < 0.6f ? 0.0f : (e - 0.6f) / 0.4f;
  r.x = poster.x + (faixa.x - poster.x) * e; r.y = poster.y + (faixa.y - poster.y) * e;
  r.w = poster.w + (faixa.w - poster.w) * e; r.h = poster.h + (faixa.h - poster.h) * e;
  row = linhaIlhaRet(dx, y, h);
  superficieItem(row, SP_LINHA_RAIO / row.h, 1.0f, a);
  // The title and the support line of the common row disappear right away; the cover turns into the strip.
  if (e < 0.5f) {
    char meta[256];
    TxtLinha t = txtIlha(TXT_ILHA_SUB, l->titulo, SP_INTERNO - SP_POSTER_W - 40.0f);
    meta[0] = 0;
    txt_desenhar_alpha(t, SP_X + dx + SP_TEXTO_X, y + SP_LINHA_PADY + 8.0f, a * (1.0f - e * 2.0f));
    (void)meta;
  }
  capaArte(r, l->fundo[0] && e > 0.4f ? l->fundo : l->poster, 10.0f + 12.0f * e, a);
  if (e > 0.3f) gfx_veu_base(r, (10.0f + 12.0f * e) / r.h, 0.62f, 0.7f * a * e);
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo()) ctx_inline_recorte((GfxRect){SP_X + dx, listaTopo(), SP_W, SP_LISTA_BASE - listaTopo()});
#endif
  ctx_inline_desenhar(lx, y, SP_LINHA_W, SP_FAIXA_H, a * ca);
}

// POSTER GRID: the poster and the title below. The surface only exists on focus: at rest the grid is only art,
// which is the point of the style.
static void desenhaCelulaGrade(int i, float dx, float y, float a) {
  const SPLinha *l = &linhas[i];
  float f = animFoco[i], v = focoTexto(f);
  float x = SP_X + dx + SP_PAD + l->lx;
  int tf = ajustes_tinta_foco(), tf2 = ajustes_tinta_foco2();
  GfxRect poster = { x, y, l->lw, SPG_POSTER_H };
  if (f > 0.01f) {
    GfxRect r = { x - 10.0f, y - 10.0f, l->lw + 20.0f, l->lh + 14.0f };
    superficieItem(r, SP_LINHA_RAIO / r.h, f, a);
  }
  arteCelula(poster, l->poster, 0.06f, a);
  barraSobreArte(poster, l->progresso, a);
  // The title in the island's ink: 19 at 88 %, full white on focus.
  { TxtLinha r = txtIlha(TXT_ILHA_SUB, l->titulo, l->lw);
    TxtLinha fo = txt_linha_corta(TXT_ILHA_SUB, l->titulo, 255, 255, 255, 255, l->lw);
    float fv = focoVisual(f);
    txt_desenhar_alpha(r, x, y + SPG_POSTER_H + 12.0f, a * 0.88f * (1.0f - fv));
    txt_desenhar_alpha(fo, x, y + SPG_POSTER_H + 12.0f, a * fv); }
  (void)tf2; (void)tf; (void)v;
}

// LANDSCAPE CARDS: the 16:9 art of the catalog (the poster, cut, when it did not come), the title and one support
// line: what is missing, when there is progress; otherwise type and year.
static void desenhaCelulaPaisagem(int i, float dx, float y, float a) {
  const SPLinha *l = &linhas[i];
  float f = animFoco[i], v = focoTexto(f);
  float x = SP_X + dx + SP_PAD + l->lx;
  int tf = ajustes_tinta_foco(), tf2 = ajustes_tinta_foco2();
  char apoio[192];
  GfxRect img = { x, y, l->lw, SPP_IMG_H };
  if (f > 0.01f) {
    GfxRect r = { x - 10.0f, y - 10.0f, l->lw + 20.0f, l->lh + 14.0f };
    superficieItem(r, SP_LINHA_RAIO / r.h, f, a);
  }
  arteCelula(img, l->fundo[0] ? l->fundo : l->poster, 0.07f, a);
  barraSobreArte(img, l->progresso, a);
  if (l->progresso > 0 && l->txtRestante[0]) snprintf(apoio, sizeof apoio, "%s", l->txtRestante);
  else if (l->ano > 0) snprintf(apoio, sizeof apoio, "%s · %d", i18n(tipoRotulo(l)), l->ano);
  else snprintf(apoio, sizeof apoio, "%s", i18n(tipoRotulo(l)));
  // The two top storeys of the island row: the title (24 semibold) and the support line (19 at 62 %).
  nomeVerbo(l->titulo, NULL, x, y + SPP_IMG_H + 12.0f, l->lw / 0.6f, focoVisual(f), a);
  txt_desenhar_alpha(txtIlha(TXT_ILHA_SUB, apoio, l->lw), x, y + SPP_IMG_H + 45.0f, a * 0.62f);
  (void)tf; (void)tf2; (void)v;
}

// THE SAVED ROW, in the island grammar: the poster and the thing (on the left, where the feed puts the face), the
// title at 24 semibold, what it is at 19 at 62 % ("Série · 2016 · IMDb 8,7 · Kids"), and the bottom storey at 15,
// when it was saved, or the thin track with what is left. The PILL BADGES (type, year, yellow IMDb) were removed: the
// mockup writes quality as text, and three pills per row was the "less polished" the owner pointed out.
static void desenhaLinhaAberta(int i, float dx, float y, float a);
static void desenhaBlocoAberto(int i, float dx, float y, float a);
static void desenhaLinha(int i, float dx, float y, float a) {
  const SPLinha *l = &linhas[i];
  float f = animFoco[i], v = focoVisual(f);
  float px = SP_X + dx + SP_PAD, tx = SP_X + dx + SP_TEXTO_X;
  char buf[192], meta[256];
  GfxRect poster = { px, y + SP_LINHA_PADY, SP_POSTER_W, SP_POSTER_H };
  if (i == expIdx()) {
    desenhaLinhaAberta(i, dx, y, a);
    return;
  }
  { GfxRect r = linhaIlhaRet(dx, y, SP_LINHA_SALVO);
    superficieItem(r, SP_LINHA_RAIO / r.h, f, a); }

  // BY DRAWING WIDTH, and not tex_obter: that one decoded each poster at 640 width (~2.4 MB) to draw it small: 121 saved
  // titles scrolled need ~290 MB from a 300 cache (the C9 log of 24/09, with the panel open, showed gpu-cache=221 269MB).
  // tex_cache.h: "Prefira esta a tex_obter em qualquer arte de lista".
  // VISIBLE skeleton (#2C2C2C) while it does not arrive, the same as on the home: a rectangle the color of the background
  // reads as a broken card, not as loading.
  capaArte(poster, l->poster, 10.0f, a);

  meta[0] = 0;
  juntar(meta, sizeof meta, i18n(tipoRotulo(l)));
  juntar(meta, sizeof meta, l->meta);
  notaTexto(buf, sizeof buf, l->nota);
  juntar(meta, sizeof meta, buf);
  // THE PERSON'S CATEGORY, when the list is not grouped by it: it is the visible answer of "Mover para categoria". Without
  // it, moving with the list grouped by progress would change nothing on screen.
  if (l->cat && grupoAtual != SORG_GRUPO_CATEGORIA)
    juntar(meta, sizeof meta, sorg_categoria_nome_id(l->cat));

  { float ty = y + SP_LINHA_PADY + (SP_POSTER_H - 92.0f) * 0.5f;
    nomeVerboEst(TXT_ILHA_NOME_L, l->titulo, NULL, tx, ty, SP_TEXTO_W / 0.6f, v, a);
    txt_desenhar_alpha(txtIlha(TXT_ILHA_SUB_L, meta, SP_TEXTO_W), tx, ty + 39.0f, a * 0.62f);
    ty += 71.0f;
    if (l->progresso > 0) {
      // THE HOME TRACK in miniature: white at 18 % and the fill in the accent (it is state: how much is left). Beside it, what
      // is LEFT ("T3E4 · 43 min restantes") at 62 %, and what was already seen, as context, at 38 %.
      float p = anim_clamp(l->progresso / 100.0f, 0.0f, 1.0f), pr, pg, pb;
      float lx = tx + SP_BARRA_W + SP_BARRA_LABEL_GAP;
      GfxRect trilho = { tx, ty + (21.0f - SP_BARRA_H) * 0.5f, SP_BARRA_W, SP_BARRA_H };
      GfxRect cheio = trilho;
      TxtLinha r = txtIlha(TXT_ILHA_HORA_L, l->txtRestante, SP_TEXTO_W - SP_BARRA_W - SP_BARRA_LABEL_GAP);
      ajustes_acento(&pr, &pg, &pb);
      cheio.w = trilho.w * p;
      gfx_cor(trilho, 0.5f, 1.0f, 1.0f, 1.0f, 0.18f * a);
      if (cheio.w > SP_BARRA_H) gfx_cor(cheio, 0.5f, pr, pg, pb, a);
      txt_desenhar_alpha(r, lx, ty, a * 0.62f);
      if (l->txtVisto[0] && lx + (float)r.w + 20.0f < tx + SP_TEXTO_W) {
        snprintf(buf, sizeof buf, "\xc2\xb7 %s", l->txtVisto);
        txt_desenhar_alpha(txtIlha(TXT_ILHA_HORA_L, buf, tx + SP_TEXTO_W - lx - (float)r.w - 7.0f),
                           lx + (float)r.w + 7.0f, ty, a * 0.38f);
      }
    } else {
      quandoTexto(buf, sizeof buf, l->quandoS);
      if (buf[0]) txt_desenhar_alpha(txtIlha(TXT_ILHA_HORA_L, buf, SP_TEXTO_W), tx, ty, a * 0.38f);
    } }
}

// A row of the Social tab: poster, title, the FACE and the name of whoever sent it, film-or-series, the IMDb rating, the
// sentence, and, while it has not been read, the accent bar on the left edge.
//
// The poster is the SAME tex_cache as the rest of the app; the recommendation stores the poster URL, the avatar and the
// rating in its own file (recomenda.h), so the row is drawn without depending on the catalog. THIS IS THE POINT: the
// recommended title is often NOT in the catalog of whoever receives it. If the rating were looked up there, it would
// appear precisely on the rows where it matters least.
//
// THE FOUR BANDS, within the 138 px of the poster:
//   +0    title                             (TXT_CALLOUT, 28)
//   +38   disc of 30 + "Nome · há 2 h"
//   +76   badges: [Filme] [IMDb 8,3]        (REC_SELO_H = 30)
//   +108  the sentence in quotes            (TXT_CAPTION, 22)

// `linha` is the position in the tab's list (where the focus animation starts) and `idx` the position in the
// recommendations list. The two coincide today, since the recommendations come first, and they are separate parameters
// so that they keep coinciding by construction and not by luck, on the day something enters before them.
static void desenhaRecLinha(int linha, int idx, float dx, float y, float a, Uint32 agora) {
  const RecItem *r = &recs[idx];
  float f = (linha >= 0 && linha < SP_MAX) ? animFoco[linha] : 0.0f, v = focoVisual(f);
  float px = SP_X + dx + SP_PAD, tx = px + SPI_AV + SPI_AV_GAP;
  float larg = SP_X + dx + SP_LINHA_X + SP_LINHA_W - SP_LINHA_PADX - SPI_CAPD_W - 18.0f - tx;
  char l2[256], l3[320], q[64], nota[24];
  int pct, te, ee, est;
  { GfxRect c = linhaIlhaRet(dx, y, SPI_H);
    superficieItem(c, SP_LINHA_RAIO / c.h, f, a); }
  // "NAO LIDA" IS AN ACCENT DOT on the left indent of the row, and no longer the 6x138 bar from outside: with the row in
  // the mockup's grammar (face on the left, no tall poster), the bar became a loose stroke. The 8 px dot lives in the 22 px
  // indent, before the face, and it is state, which is why it is in the accent.
  if (!r->visto) {
    float ar, ag, ab;
    ajustes_acento(&ar, &ag, &ab);
    gfx_cor((GfxRect){ SP_X + dx + SP_LINHA_X + 7.0f, y + SPI_H * 0.5f - 4.0f, 8.0f, 8.0f },
            0.5f, ar, ag, ab, a);
  }
  // THE SAME FACE AS ACTIVITY: who sent it is what tells one row from another before any reading (the owner's original
  // request), and the row states the feed sentence, "Gustavo te mandou", as the first line of the mockup.
  rostoIlha((GfxRect){ px, y + (SPI_H - SPI_AV) * 0.5f, SPI_AV, SPI_AV },
            r->deAvatar, r->deNome, r->de, 0, a, agora);
  capaDeitadaIlha(dx, y, SPI_H, r->imdb, r->poster, a);
  // TITLE · FILM OR SERIES · RATING: the type and the rating remain (the row did not say whether it was a two-hour film or
  // eight seasons), now in text. The rating comes from the RecItem itself: the recommended title is often NOT in the
  // catalog of whoever receives it.
  snprintf(l2, sizeof l2, "%s", r->titulo);
  juntar(l2, sizeof l2, i18n(r->tipo[0] && !strncmp(r->tipo, "series", 6) ? "Série" : "Filme"));
  notaTexto(nota, sizeof nota, r->nota);
  juntar(l2, sizeof l2, nota);
  // WHEN, MY STATE IN WHAT THEY SENT ME (screen A: "Você começou · T1E3"), and its sentence in quotes: the bottom storey of
  // the mockup, at 38 %.
  rec_quando_texto(q, sizeof q, r->criado);
  snprintf(l3, sizeof l3, "%s", q);
  est = socialvis_meu_estado(r->imdb, &pct, &te, &ee);
  if (recVista[idx]) {
    const RecResp *rr = &recResp[idx];
    juntar(l3, sizeof l3, i18n("Você assistiu"));
    juntar(l3, sizeof l3, rr->reacao == 1 ? i18n("Gostou") : rr->reacao == 0 ? i18n("Mais ou menos")
                         : rr->reacao == -1 ? i18n("Não gostou") : "");
    if (rr->texto[0]) {
      char fr[96];
      snprintf(fr, sizeof fr, "\xe2\x80\x9c%s\xe2\x80\x9d", rr->texto);
      juntar(l3, sizeof l3, fr);
    }
    est = 0;
  } else
  if (est == 2) juntar(l3, sizeof l3, i18n("Você viu"));
  else if (est == 1) {
    char d[64];
    if (te > 0 && ee > 0) {
      char ep[24];
      snprintf(ep, sizeof ep, i18n("T%dE%d"), te, ee);
      snprintf(d, sizeof d, "%s %s", i18n("Você começou"), ep);
    } else snprintf(d, sizeof d, "%s %d%%", i18n("Você começou"), pct);
    juntar(l3, sizeof l3, d);
  }
  { const char *frase = rec_frase(r);
    if (frase[0]) {
      char fr[200];
      snprintf(fr, sizeof fr, "\xe2\x80\x9c%s\xe2\x80\x9d", frase);
      juntar(l3, sizeof l3, fr);
    } }
  andaresIlha(tx, y, SPI_H, larg, v, a, r->deNome, i18n("te mandou"), l2, l3);
}

// THE TABS ROW. No color animation, on purpose: the color is part of the key of the row cache in text.c, and a new color per
// frame creates one TTF rasterization and one GL texture per frame. The budget is exceeded, and the row is simply NOT
// DRAWN (see the long note in ctxmenu.c). The focus appears on the ring, which is geometry and does not cost text.
// Width of the tab strip, so that the header count stops before it.
// THE TABS ARE A SEGMENTED SELECTOR (Glass UI, mockup "ilha" screen 3; the same add-on selector as the Fontes sheet): a pill
// container in white at 5 % (solid: opaque gray), the open tab in a segment one step lighter and, with the D-pad on the strip,
// that segment becomes the full pill in the accent (button focus). It was a loose label with an accent stroke under the open
// tab: it read as text, not as a control, and the stroke spent the accent on a state the surface already shows.
#define SP_SEG_PAD   5.0f
#define SP_SEG_VAO   4.0f
#define SP_SEG_ICO  26.0f   // o icone Lucide da aba
#define SP_SEG_PX   16.0f   // recuo lateral de cada segmento
#define SP_SEG_NUM   8.0f
static const char *rotuloAba(int i) {
  return i == SP_ABA_SALVOS ? "Salvos" : i == SP_ABA_ATIVIDADE ? "Atividade"
       : i == SP_ABA_SOCIAL ? "Amigos" : i == SP_ABA_AGENDA ? "Agenda" : "Avisos";
}
static const char *iconeAba(int i) {
  return i == SP_ABA_SALVOS ? "aj_bookmark" : i == SP_ABA_ATIVIDADE ? "aj_activity"
       : i == SP_ABA_SOCIAL ? "aj_users" : i == SP_ABA_AGENDA ? "aj_calendar" : "aj_bell";
}
// THE COUNT BESIDE THE ICON (".sg .n" of the mockup), 16 px at 35 %. What is NEW (received recommendation, unread notice) is
// state: the number becomes that of the novelties and goes in the accent. `*novo` says which of the two. 0 = no number.
static int contaDaAba(int i, int *novo) {
  int n;
  *novo = 0;
  if (i == SP_ABA_SALVOS) return nLinhas;
  if (i == SP_ABA_SOCIAL) {
    // A FRIEND REQUEST COUNTS AS A NOVELTY of the tab (06/10): the number lit in the accent is the first sign, before opening
    // it, that someone added you.
    if ((n = recomenda_n_novas() + recomenda_n_pedidos()) > 0) { *novo = 1; return n; }
    return socialvis_n_amigos();
  }
  if (i == SP_ABA_AVISOS) {
    if ((n = avisos_n_novos()) > 0) { *novo = 1; return n; }
    return avisos_lista_n();
  }
  if (i == SP_ABA_AGENDA) return nAg;
  return 0;
}
static float segLargura(int i, TxtLinha *num, int cor, int comNum) {
  int novo, n = comNum ? contaDaAba(i, &novo) : 0;
  char b[16];
  num->w = 0; num->h = 0; num->tex = 0;
  if (n > 0) {
    float ar, ag, ab;
    snprintf(b, sizeof b, "%d", n > 99 ? 99 : n);
    ajustes_acento(&ar, &ag, &ab);
    *num = novo ? txt_linha(TXT_ILHA_NUM, b, (int)(ar * 255), (int)(ag * 255), (int)(ab * 255), 255)
                : txt_linha(TXT_ILHA_NUM, b, cor, cor, cor, 255);
  }
  return SP_SEG_ICO + SP_SEG_PX * 2.0f + (num->w > 0 ? SP_SEG_NUM + (float)num->w : 0.0f);
}
#define SP_SEG_LAPIS (SP_SEG_ICO + SP_SEG_PX * 2.0f)
// Width of the strip. With the large title beside it, what is left is the panel minus the title: if not everything fits
// with all the counts, only the open tab shows its own.
static float abasLargura(int todasContagens) {
  float w = SP_SEG_PAD * 2.0f - SP_SEG_VAO + SP_SEG_LAPIS + SP_SEG_VAO;
  int i;
  for (i = 0; i < SP_ABA_N; i++) {
    TxtLinha n;
    int id = abaOrdem[i];
    if (!abaNaFaixa(id)) continue;
    w += segLargura(id, &n, 255, todasContagens || id == aba) + SP_SEG_VAO;
  }
  return w;
}

// POINTER (#99) ON THE TAB STRIP, ON THE CHIP BAR AND ON THE ROWS OF THE OTHER TABS. Everything goes through the arrow
// variables: hovering over the strip puts focus on it (SP_FOCO_ABAS; the pencil with editLapis), a chip puts SP_FOCO_BARRA
// and barraFoco, a row of Activity/Agenda/Avisos/Amigos puts `foco`. The click on a tab SWITCHES to it (the arrow also
// switches right away, without OK); on the pencil, on a chip or on a row, the click is the usual OK. Only with the panel
// settled (spPont, in desenharPainel) and with no choice, keyboard or edit on top.
static int spPont;
static int spPontVale(void) { return aberto && !pop && !tecladoPara && !editando && !ctx_aberto(); }
#ifdef NV_TOUCH_UI
/* The identity is stable across redraws, but a changed request, profile or
 * account state cannot inherit an older target's action. */
static int toqueSocialAtual(int i, SpToqueSocial *s) {
  if (i < 0 || i >= nSocial) return 0;
  memset(s, 0, sizeof *s);
  s->tipo = social[i].tipo; s->indice = social[i].idx; s->perfil = perfis_ativo();
  if (s->tipo == SPS_PEDIDO) {
    if (s->indice < 0 || s->indice >= nPeds || !peds[s->indice].pub[0] || pedJaFeito(peds[s->indice].pub)) return 0;
    snprintf(s->id, sizeof s->id, "%s", peds[s->indice].pub);
    return 1;
  }
#if SP_V2
  if (s->tipo == SPS_ALCANCE) { s->estado = recomenda_alcance(); return 1; }
  if (spsConta(s->tipo)) {
    s->confirma = identConfirma;
    if (s->tipo == SPS_IDENT) {
      s->estado = recomenda_identidade_situacao(); s->operacao = recomenda_identidade_op();
      snprintf(s->id, sizeof s->id, "%s", recomenda_identidade_trakt());
    } else {
      int prov = s->tipo == SPS_SIMKL ? REC_IDENT_SIMKL : REC_IDENT_LETTERBOXD;
      s->estado = recomenda_identidade_estado(prov); s->operacao = recomenda_identidade_op_de(prov);
      if (prov == REC_IDENT_LETTERBOXD)
        snprintf(s->id, sizeof s->id, "%s", recomenda_identidade_usuario_letterboxd());
    }
    return 1;
  }
#endif
  return 0;
}
static int toqueSocialPode(void) {
  return telefoneui_ativo() && spPontVale() && aba == SP_ABA_SOCIAL &&
         entrada > .999f && trocaT >= .999f && !reacao_painel_aberta() && !teclado_aberto();
}
static int toqueSocialVale(int i, int b) {
  SpToqueSocial atual, anterior;
  if (!toqueSocialPode() || b < 3 || i < 0 || i >= nSocial ||
      toqueSocial[i].token != (unsigned)b / 3 || !toqueSocialAtual(i, &atual)) return 0;
  anterior = toqueSocial[i]; anterior.token = 0;
  if ((atual.tipo == SPS_PEDIDO && b % 3 > 1) || (spsConta(atual.tipo) && b % 3)) return 0;
  return !memcmp(&atual, &anterior, sizeof atual);
}
static void toqueSocialFocar(int i, int b) {
  if (!toqueSocialVale(i, b)) return;
  foco = i; editLapis = 0; okDesde = 0;
  if (social[i].tipo == SPS_PEDIDO) pedCol = b % 3;
  else if (social[i].tipo == SPS_ALCANCE) alcCol = b % 3;
}
static void toqueSocialAtivar(int i, int b) {
  if (!toqueSocialVale(i, b)) return;
  toqueSocialFocar(i, b);
  okSocial();
}
static void toqueSocialAlvo(int i, int coluna, GfxRect r) {
  SpToqueSocial atual, anterior;
  if (!spPont || !toqueSocialPode() || !toqueSocialAtual(i, &atual)) return;
  anterior = toqueSocial[i]; anterior.token = 0;
  if (!toqueSocial[i].token || memcmp(&atual, &anterior, sizeof atual)) {
    if (++toqueSocialToken > 100000000u) toqueSocialToken = 1;
    atual.token = toqueSocialToken; toqueSocial[i] = atual;
  }
  ponteiro_alvo_faixa(r.x, r.y, r.w, r.h, listaTopo(), SP_LISTA_BASE,
                     toqueSocialFocar, toqueSocialAtivar, i, (int)toqueSocial[i].token * 3 + coluna);
}
static float toquePainelMax(void) {
  int n = nVisiveis(), i = n - 1;
  float fim = 0;
  if (aba == SP_ABA_SALVOS) {
    fim = alturaConteudo;
    if (expIdx() >= 0) fim += sorg_estilo() == SORG_ESTILO_LISTA ? expExtra() : expExtraBloco();
  } else if (n > 0) {
    fim = topoDe(i);
    if (aba == SP_ABA_SOCIAL) fim += socialAlt(i);
    else if (aba == SP_ABA_ATIVIDADE) fim += SPA_H;
    else if (aba == SP_ABA_AGENDA) fim += SPS_H_ACAO;
    else if (aba == SP_ABA_AVISOS) fim += avisos_lista_altura_linha(i, foco);
  }
  return fmaxf(0, fim + 2 * SP_FOCO_AR - (SP_LISTA_BASE - listaTopo()));
}
static int toquePainelRolar(const PonteiroRolagem *e) {
  int r;
  if (!spPontVale() && !(telefoneui_ativo() && aberto && !pop && !tecladoPara &&
      !editando && !reacao_painel_aberta() && ctx_inline_painel_ativo())) return 0;
  r = toquerol_evento(&toquePainel, e);
  if (r) { velY = 0; okDesde = 0; }
  return r;
}
static int toquePopRolar(const PonteiroRolagem *e) {
  if (!aberto || !pop) return 0;
  return toquerol_evento(&toquePop, e);
}
static int toqueEditarRolar(const PonteiroRolagem *e) {
  if (!aberto || !editando) return 0;
  return toquerol_evento(&toqueEditar, e);
}
static void toquePopFocar(int i, int b) { (void)b; if (i >= 0 && i < popN) popFoco = i; }
static void toquePopOk(int i, int b) { toquePopFocar(i, b); popOk(); }
#endif
static void ponteiroAbasFoco(int i, int lapis) {
  (void)i;
  if (!spPontVale() || !temAbas() || (foco == SP_FOCO_ABAS && editLapis == lapis)) return;
  foco = SP_FOCO_ABAS; editLapis = lapis;
}
static void ponteiroAbaAbrir(int i, int b) {
  (void)b;
  if (!spPontVale() || !temAbas() || i < 0 || i >= SP_ABA_N || !abaNaFaixa(i)) return;
  if (i != aba) trocarAba(i);
  foco = SP_FOCO_ABAS; editLapis = 0;
}
static void ponteiroChip(int k, int b) {
  (void)b;
  if (!spPontVale() || !temBarra() || k < 0 || k >= nChips() || (foco == SP_FOCO_BARRA && barraFoco == k)) return;
  foco = SP_FOCO_BARRA; barraFoco = k; editLapis = 0;
}
static void ponteiroLinhaAba(int i, int b) {
  (void)b;
  if (!spPontVale() || aba == SP_ABA_SALVOS || i < 0 || i >= nVisiveis() || i == foco) return;
  foco = i; editLapis = 0;
}

// THE TABS STRIP on the title line, to its right: a compact segmented selector (icon + count), the open tab in a segment one
// step lighter and, with the D-pad on the strip, that segment becomes the full pill in the accent (button focus). The NAME of
// the open tab is the large title; the others are read by icon and position. At the end, the pencil (Editar). No color
// animation, on purpose: the color is part of the text.c row cache key.
static void desenhaAbas(float dx, float a, float larguraDisp) {
  float ar, ag, ab, w0;
  int pos, todas = 1;
  float x;
  if (abasLargura(1) > larguraDisp) todas = 0;
  w0 = abasLargura(todas);
  x = SP_X + dx + SP_W - SP_ABAS_X - w0;
  ajustes_acento(&ar, &ag, &ab);
  { GfxRect caixa = { x, SP_ABAS_Y, w0, SP_ABAS_H };
    if (ajustes_vidro()) gfx_cor(caixa, 0.5f, 1, 1, 1, .06f * a);
    else gfx_cor(caixa, 0.5f, .113f, .118f, .137f, a); }
  x += SP_SEG_PAD;
  // THE PILL OF THE OPEN TAB MOVES to the new one on the island's spring (movimento.h); the icon and the count stay in the
  // segment. First the target (the position of the open tab's segment), then the pill, BELOW the icons. Whoever moves it is
  // spainel_atualizar; the first time it sticks to the target.
  { float xs = x;
    for (pos = 0; pos < SP_ABA_N; pos++) {
      int i = abaOrdem[pos];
      TxtLinha num;
      float w;
      if (!abaNaFaixa(i)) continue;
      w = segLargura(i, &num, 255, todas || i == aba);
      if (i == aba) {
        GfxRect p;
        pilAlvoX = xs; pilAlvoW = w;
        if (!pilIni) { pilX = pilAlvoX; pilW = pilAlvoW; pilXv = pilWv = 0.0f; pilIni = 1; }
        p = (GfxRect){ pilX, SP_ABAS_Y + SP_SEG_PAD, pilW, SP_ABAS_H - SP_SEG_PAD * 2.0f };
        if (foco == SP_FOCO_ABAS && !editLapis) {
          if (ajustes_vidro()) gfx_vidro_pilula_cheia(p, 0.5f, 1.0f, a);
          else { botao_luz(p, .55f, a); gfx_cor(p, 0.5f, ar, ag, ab, a); }
        } else if (!gfx_foco_placa(p, 0.5f, 1.0f, a)) {
          if (ajustes_vidro()) gfx_cor(p, 0.5f, 1, 1, 1, .14f * a);
          else gfx_cor(p, 0.5f, .204f, .212f, .243f, a);
        }
      }
      xs += w + SP_SEG_VAO;
    } }
  for (pos = 0; pos <= SP_ABA_N; pos++) {
    int lapis = (pos == SP_ABA_N);
    int i = lapis ? -1 : abaOrdem[pos];
    int ativa = !lapis && i == aba;
    int focada = foco == SP_FOCO_ABAS && (lapis ? editLapis : (ativa && !editLapis));
    int cor = focada ? ajustes_tinta_foco() : 255;
    float alfaTxt = focada || ativa ? 1.0f : 0.55f;
    TxtLinha num;
    float w, ic;
    GfxRect p;
    if (!lapis && !abaNaFaixa(i)) continue;
    w = lapis ? SP_SEG_LAPIS : segLargura(i, &num, cor, todas || ativa);
    if (lapis) num.w = 0;
    p = (GfxRect){ x, SP_ABAS_Y + SP_SEG_PAD, w, SP_ABAS_H - SP_SEG_PAD * 2.0f };
    if (spPont) ponteiro_alvo(p.x, SP_ABAS_Y, p.w, SP_ABAS_H, ponteiroAbasFoco,
                              lapis ? NULL : ponteiroAbaAbrir, i, lapis);
    if (focada && lapis) {
      if (ajustes_vidro()) gfx_vidro_pilula_cheia(p, 0.5f, 1.0f, a);
      else { botao_luz(p, .55f, a); gfx_cor(p, 0.5f, ar, ag, ab, a); }
    }
    ic = (float)cor / 255.0f;
    gfx_icone((GfxRect){ x + SP_SEG_PX, p.y + (p.h - SP_SEG_ICO) * 0.5f, SP_SEG_ICO, SP_SEG_ICO },
              lapis ? "aj_pencil" : iconeAba(i), ic, ic, ic, a * alfaTxt);
    if (num.w > 0) {
      int novo;
      contaDaAba(i, &novo);
      // On the accent pill the count goes in the focus ink: in the accent it would disappear precisely on the tab where the
      // finger is.
      if (focada || (ativa && ajustes_foco_acento())) {
        char b[16];
        int n = contaDaAba(i, &novo);
        snprintf(b, sizeof b, "%d", n > 99 ? 99 : n);
        num = txt_linha(TXT_ILHA_NUM, b, cor, cor, cor, 255);
        novo = 0;
      }
      txt_desenhar_alpha(num, x + SP_SEG_PX + SP_SEG_ICO + SP_SEG_NUM,
                         p.y + (p.h - num.h) * 0.5f,
                         a * (novo ? 1.0f : focada || (ativa && ajustes_foco_acento()) ? 0.7f : 0.45f));
    }
    x += w + SP_SEG_VAO;
  }
}

// THE OPTIONS BAR. Each pill says WHAT it changes (small label on top) and WHAT IT IS WORTH NOW (below, in the main ink):
// "Ordenar / Recentes". The last one is the door to the categories. Same surface and same focus as the rows, and therefore
// the same glass when the glass is on.
static void chipTextos(int k, const char **cap, const char **val, const char **icone,
                       char *buf, size_t tam) {
  *cap = NULL; *val = NULL; *icone = NULL;
  if (aba == SP_ABA_SOCIAL) { *cap = "Organizar"; *val = SOCIAL_CURTO[sorg_social()]; return; }
  switch (k) {
    case SPB_ORDEM:  *cap = "Ordenar"; *val = ORDEM_CURTO[sorg_ordem()]; break;
    case SPB_GRUPO:  *cap = "Agrupar"; *val = GRUPO_CURTO[sorg_grupo()]; break;
    case SPB_ESTILO: *cap = "Estilo";  *val = ESTILO_CURTO[sorg_estilo()];
                     *icone = ESTILO_ICONE[sorg_estilo()]; break;
    default:
      if (sorg_n_categorias() < 1) { *val = "Nova categoria"; *icone = "mais"; }
      else {
        *cap = "Categorias";
        snprintf(buf, tam, "%d", sorg_n_categorias());
        *val = buf; *icone = "aj_folders";
      }
      break;
  }
}

#ifdef NV_TOUCH_UI
static float barraTelefone(GfxRect *rects) {
  float x = 0, y = 0, altura = 0;
  for (int k = 0; k < nChips(); k++) {
    const char *cap, *val, *icone; char buf[24];
    chipTextos(k, &cap, &val, &icone, buf, sizeof buf);
    TxtLinha t = txt_linha(TXT_ILHA_SEG, i18n(val), 0, 0, 0, 255);
    float w = t.w, cw = cap ? caixaAltaIlha(cap, 0, 0, 0, -1, 0, 0) : 0;
    if (cw > w) w = cw;
    w = fminf(SP_INTERNO, w + 44 + (icone ? 30 : 0));
    float livre = w - 44 - (icone ? 30 : 0), lead = t.h + 2;
    float th = t.w > livre ? txt_bloco(TXT_ILHA_SEG, i18n(val), 0, 0, 0, -1, 0, livre, lead, 0, 0) : t.h;
    float h = fmaxf(SP_OPC_H, th + (cap ? 19 : 0) + 16);
    if (x > 0 && x + w > SP_INTERNO) { x = 0; y += altura + NV_CTRL_VAO; altura = 0; }
    if (rects) rects[k] = (GfxRect){SP_X + SP_PAD + x, SP_OPC_Y + y, w, h};
    x += w + NV_CTRL_VAO; if (h > altura) altura = h;
  }
  return y + altura;
}
#endif
static float barraAltura(void) {
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo()) return barraTelefone(NULL);
#endif
  return SP_OPC_H;
}

// The island chips (".chip" of the mockup): 56 high, white at 8 % (solid #24262c), the value in 19 semibold at 85 %, and the
// label of what it changes in small uppercase at 45 % above it: "ORDENAR / Recentes". Focus = full pill in the accent
// (botaoSup), like the chips of the Fontes sheet.
static void desenhaBarra(float dx, float a) {
  float x = SP_X + dx + SP_ABAS_X;
  int k, n = nChips(), tf = ajustes_tinta_foco();
  float tinta = ajustes_acento_tinta(NULL, NULL, NULL);
#ifdef NV_TOUCH_UI
  GfxRect phoneChips[SPB_N];
  if (telefoneui_ativo()) barraTelefone(phoneChips);
#endif
  for (k = 0; k < n; k++) {
    const char *cap, *val, *icone;
    char buf[24];
    float f = animBarra[k], v = focoVisual(f), w, ix, cw = 0.0f;
    TxtLinha vr, vf;
    GfxRect r;
    chipTextos(k, &cap, &val, &icone, buf, sizeof buf);
    vr = txt_linha(TXT_ILHA_SEG, i18n(val), SPI_FG_R, SPI_FG_G, SPI_FG_B, 255);
    vf = txt_linha(TXT_ILHA_SEG, i18n(val), tf, tf, tf, 255);
    w = (float)vr.w;
    if (cap) { cw = caixaAltaIlha(cap, 255, 255, 255, -1.0f, 0.0f, 1.0f); if (cw > w) w = cw; }
    w += 44.0f + (icone ? 30.0f : 0.0f);
    r = (GfxRect){ x, SP_OPC_Y, w, SP_OPC_H };
#ifdef NV_TOUCH_UI
    if (telefoneui_ativo()) { r = phoneChips[k]; r.x += dx; x = r.x; w = r.w; }
#endif
    if (spPont) ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroChip, NULL, k, 0);
    botaoSup(r, 0.5f, f, a);
    ix = x + 22.0f;
    if (icone) {
      float ic = anim_mistura(.85f * 243.0f / 255.0f, tinta, v);
      gfx_icone((GfxRect){ ix, r.y + (r.h - 22.0f) * 0.5f, 22.0f, 22.0f },
                icone, ic, ic, ic, a);
      ix += 30.0f;
    }
#ifdef NV_TOUCH_UI
    if (telefoneui_ativo()) {
      float larg = w - 44 - (icone ? 30 : 0), lead = vr.h + 2;
      int blocoLongo = vr.w > larg;
      float vh = blocoLongo ? txt_bloco(TXT_ILHA_SEG, i18n(val), 0, 0, 0, -1, 0, larg, lead, 0, 0) : vr.h;
      float ty = r.y + (r.h - vh - (cap ? 19 : 0)) * .5f;
      if (cap) {
        caixaAltaIlha(cap, 255, 255, 255, ix, ty, a * .45f * (1 - v));
        caixaAltaIlha(cap, tf, tf, tf, ix, ty, a * .8f * v); ty += 19;
      }
      if (blocoLongo) {
        txt_bloco(TXT_ILHA_SEG, i18n(val), SPI_FG_R, SPI_FG_G, SPI_FG_B, ix, ty, larg, lead, a * .85f * (1 - v), 0);
        txt_bloco(TXT_ILHA_SEG, i18n(val), tf, tf, tf, ix, ty, larg, lead, a * v, 0);
      } else {
        txt_desenhar_alpha(vr, ix, ty, a * .85f * (1 - v));
        txt_desenhar_alpha(vf, ix, ty, a * v);
      }
      continue;
    }
#endif
    if (cap) {
      float bloco = 18.0f + 1.0f + (float)vr.h;
      float ty = r.y + (r.h - bloco) * 0.5f;
      // The uppercase label does not cross into the focus ink by alpha: it is drawn twice (rest at 45 %, focus in the ink), like the value.
      caixaAltaIlha(cap, 255, 255, 255, ix, ty, a * 0.45f * (1.0f - v));
      caixaAltaIlha(cap, tf, tf, tf, ix, ty, a * 0.8f * v);
      txt_desenhar_alpha(vr, ix, ty + 19.0f, a * 0.85f * (1.0f - v));
      txt_desenhar_alpha(vf, ix, ty + 19.0f, a * v);
    } else {
      float ty = r.y + (r.h - (float)vr.h) * 0.5f;
      txt_desenhar_alpha(vr, ix, ty, a * 0.85f * (1.0f - v));
      txt_desenhar_alpha(vf, ix, ty, a * v);
    }
    x += w + NV_CTRL_VAO;
  }
}

// THE CHOICE above the panel: a veil over the list, the sheet in the center of the panel with the title, the support sentence
// and the options. The current one gets the "check".
static void desenhaPop(float a) {
  float e, h, w, x, y, topoL, janela;
  int i, vis, algumIcone;
  if (!pop) return;
  ponteiro_camada();   // the open choice has the keyboard: the list behind it does not count
  e = anim_suave(popEntrada) * a;
  vis = popN < POP_VISIVEIS ? popN : POP_VISIVEIS;
  janela = (float)vis * (POP_LINHA_H + POP_LINHA_VAO) - POP_LINHA_VAO;
  topoL = popSub[0] ? 118.0f : 84.0f;
  w = SP_W - 80.0f;
  h = topoL + janela + 28.0f;
  x = SP_X + 40.0f;
  y = SP_Y + (SP_H - h) * 0.42f + (1.0f - e) * 18.0f;
  gfx_cor((GfxRect){ SP_X, SP_Y, SP_W, SP_H }, SP_RAIO / SP_W, 0.0f, 0.0f, 0.0f, 0.50f * e);
  // THE CHOICE IS AN ISLAND above the panel's island: the same material, one step lighter on the solid to
  // separate from it without a ring.
  { GfxRect r = { x, y, w, h };
    const int vid = ajustes_vidro();
    gfx_rect((GfxRect){ x - 18.0f, y - 8.0f, w + 36.0f, h + 40.0f }, 0, GFX_SOMBRA,
             1.0f, 0, 0, 0.5f, 0, 0, 0, .42f * e);
    if (vid) gfx_vidro_folha(r, 28.0f / h, e);
    else gfx_cor(r, 28.0f / h, .098f, .102f, .118f, .99f * e);
    if (!vid) gfx_luz_canto(r, 28.0f / h, w * .25f, -h * .25f, w * .9f, 1, 1, 1, .04f * e); }
  // THE TEXT AT THE ISLAND'S SCALE: title 24 semibold, support line 19 at 62 %, options 24 regular at 88 %
  // (full white on the focused one).
  { TxtLinha t = txtIlha(TXT_ILHA_NOME, popTitulo, w - 64.0f);
    txt_desenhar_alpha(t, x + 32.0f, y + 26.0f, e); }
  if (popSub[0]) {
    TxtLinha t = txtIlha(TXT_ILHA_SUB, popSub, w - 64.0f);
    txt_desenhar_alpha(t, x + 32.0f, y + 66.0f, e * 0.62f);
  }
  // With an icon on any option, all of them reserve its column: the text aligns in a single column, as in a
  // menu, and not in steps.
  { int k; algumIcone = 0; for (k = 0; k < popN; k++) if (popL[k].icone) algumIcone = 1; }
  gfx_recorte(x, y + topoL - 8.0f, w, janela + 16.0f);
#ifdef NV_TOUCH_UI
  toquerol_vincular(&toquePop, (GfxRect){x, y + topoL, w, janela}, gfx_escala(),
                   0, popN * (POP_LINHA_H + POP_LINHA_VAO) - POP_LINHA_VAO - janela, 1, &popRol);
  if (e > .99f) ponteiro_rolagem(toquePopRolar);
#endif
  for (i = 0; i < popN; i++) {
    float ry = y + topoL + (float)i * (POP_LINHA_H + POP_LINHA_VAO) - popRol;
    float f = popAnim[i], v = focoTexto(f), tx = x + 44.0f;
    int tf = ajustes_tinta_foco();
    float tinta = ajustes_acento_tinta(NULL, NULL, NULL);
    GfxRect r = { x + 20.0f, ry, w - 40.0f, POP_LINHA_H };
    if (ry + POP_LINHA_H < y + topoL - 8.0f || ry > y + topoL + janela + 8.0f) continue;
#ifdef NV_TOUCH_UI
    if (e > .99f) ponteiro_alvo_faixa(r.x, r.y, r.w, r.h, y + topoL, y + topoL + janela, toquePopFocar, toquePopOk, i, 0);
#endif
    if (f > 0.01f) superficieItem(r, SP_LINHA_RAIO / POP_LINHA_H, f, e);
    if (popL[i].icone) {
      float ic = anim_mistura(200.0f / 255.0f, tinta, v);
      gfx_icone((GfxRect){ tx, ry + (POP_LINHA_H - 24.0f) * 0.5f, 24.0f, 24.0f },
                popL[i].icone, ic, ic, ic, e);
    }
    if (algumIcone) tx += 38.0f;
    { TxtLinha rp = txtIlha(TXT_ILHA_CORPO, popL[i].rot, w - 160.0f);
      TxtLinha fo = txt_linha_corta(TXT_ILHA_CORPO, popL[i].rot, 255, 255, 255, 255, w - 160.0f);
      float fv = focoVisual(f);
      (void)tf;
      txt_desenhar_alpha(rp, tx, ry + (POP_LINHA_H - (float)rp.h) * 0.5f, e * 0.88f * (1.0f - fv));
      txt_desenhar_alpha(fo, tx, ry + (POP_LINHA_H - (float)fo.h) * 0.5f, e * fv); }
    if (popL[i].marcado) {
      float ar, ag, ab;
      ajustes_acento(&ar, &ag, &ab);
      if (v > 0.5f) ar = ag = ab = tinta;
      gfx_icone((GfxRect){ r.x + r.w - 52.0f, ry + (POP_LINHA_H - 26.0f) * 0.5f, 26.0f, 26.0f },
                "check", ar, ag, ab, e);
    }
  }
  gfx_sem_recorte();
}

// THE EMPTY STATE SAYS WHY IT IS EMPTY, and not just that it is.
//
// The previous version said "quando um amigo mandar um filme, ele aparece aqui", which is true and helps
// nothing: the owner had ZERO contacts and the screen gave no clue that a step was missing. The Trakt link
// only reaches those who ALREADY use the service, and on 15/09/2026 that was zero people. Here the screen
// states the reason, shows the code he needs to dictate, and offers the door.
// It returns the y right below the text, so the button row is born attached to it instead of floating at
// the bottom of the panel.
// THE LEVEL QUESTION (reach), in full. Same form as the appear question: what each answer does, without
// preaching, and where to change it later.
static void desenhaAlcancePergunta(float dx, float y0, float a) {
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo()) { socialPerguntaTelefone(dx, y0, a, 1); return; }
#endif
  float x = SP_X + dx + SP_PAD, y = y0 + 8.0f;
  { TxtLinha t = txt_linha(TXT_ILHA_NOME, "Quem vê o que você assiste?", 243, 242, 239, 255);
    txt_desenhar_alpha(t, x, y, a); y += t.h + 18.0f; }
  y += txt_bloco(TXT_ILHA_SUB,
      "Seus amigos podem ver o que você está assistindo, o que terminou e do que gostou. Nada sai desta TV antes de você escolher.",
      243, 242, 239, x, y, SP_INTERNO, 27.0f, a * 0.62f, 4) + 14.0f;
  y += txt_bloco(TXT_ILHA_SUB,
      "Amigos dos seus amigos veem só o título e a ação, sem a sua foto.",
      243, 242, 239, x, y, SP_INTERNO, 27.0f, a * 0.5f, 2) + 14.0f;
  txt_bloco(TXT_ILHA_SUB, "Dá para mudar quando quiser, no fim desta aba.",
            243, 242, 239, x, y, SP_INTERNO, 27.0f, a * 0.42f, 2);
}

__attribute__((unused)) static void desenhaSocialVazio(float dx, float y0, float a) {
  float x = SP_X + dx + SP_PAD;
  float y = y0 + 8.0f;
  const char *cod = recomenda_meu_codigo();
  { TxtLinha t = txt_linha(TXT_ILHA_NOME, "Nenhuma recomendação ainda",
                           243, 242, 239, 255);
    txt_desenhar_alpha(t, x, y, a); y += t.h + 14.0f; }
  // IN A BLOCK: the panel column is 688 px and the sentence has two clauses; on a single line the capture came
  // out cut in the middle.
  y += txt_bloco(TXT_ILHA_SUB,
      "Quando alguém da sua lista te recomendar um filme ou série, ele aparece aqui.",
      243, 242, 239, x, y, SP_INTERNO, 27.0f, a * 0.5f, 3) + 22.0f;
  if (cod[0]) {
    // THE CODE HERE TOO, and not only on the friends screen: this is the panel the owner opens with a key, and
    // dictating six characters to the phone is the action that solves an empty list without depending on anyone
    // having accepted to appear.
    TxtLinha r = txt_linha(TXT_ILHA_SUB, "Seu código", 243, 242, 239, 255);
    TxtLinha c = txt_linha(TXT_TITULO2, cod, 243, 242, 239, 255);
    txt_desenhar_alpha(r, x, y, a * 0.45f);
    y += r.h + 6.0f;
    txt_desenhar_alpha(c, x, y, a);
    y += c.h + 20.0f;
  }
  { TxtLinha t = txt_linha_corta(TXT_ILHA_SUB,
        "Peça o código do seu amigo e adicione-o abaixo.",
        243, 242, 239, 255, SP_INTERNO);
    txt_desenhar_alpha(t, x, y, a * 0.42f); }
}

// THE FIRST-ENTRY QUESTION, in full.
//
// THE FOUR SENTENCES ARE THE WHOLE FUNCTION, and their order was chosen: what the OTHERS start to see comes
// first, what they do NOT see comes right after, the price of refusing (none) comes third, and reversibility
// closes it. Whoever reads only the first already knows the essentials; whoever reads to the end finds no
// caveat that contradicts the beginning. There is no sentence here that the code does not fulfill: the server
// only keeps name, photo and contacts, and the suggestion query filters by `descobrivel = 1` in BOTH branches,
// precisely so that this list is true.
static void desenhaConsentimento(float dx, float y0, float a) {
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo()) { socialPerguntaTelefone(dx, y0, a, 0); return; }
#endif
  float x = SP_X + dx + SP_PAD;
  float y = y0 + 8.0f;
  // TXT_ILHA_NOME AND NOT TXT_TITULO2. With the large title the question came out of the capture as "Aparecer para
  // outras pessoa": 688 px of column do not fit a 29-character sentence in that body, and a statement cut in the
  // middle is worse than a smaller statement.
  { TxtLinha t = txt_linha(TXT_ILHA_NOME, "Aparecer para outras pessoas?",
                           243, 242, 239, 255);
    txt_desenhar_alpha(t, x, y, a); y += t.h + 18.0f; }
  y += txt_bloco(TXT_ILHA_SUB,
      "Se você aceitar, quem já te segue no Trakt e os amigos dos seus amigos passam a ver seu nome e sua foto numa lista de sugestões, e podem te adicionar como contato.",
      243, 242, 239, x, y, SP_INTERNO, 27.0f, a * 0.62f, 4) + 18.0f;
  y += txt_bloco(TXT_ILHA_SUB,
      "Eles não veem o que você assiste, o que você salvou nem o que você recomendou. Nada disso sai desta TV.",
      243, 242, 239, x, y, SP_INTERNO, 27.0f, a * 0.62f, 3) + 18.0f;
  y += txt_bloco(TXT_ILHA_SUB,
      "Se você recusar, continua recebendo e enviando recomendações do mesmo jeito. Você só não aparece na lista de ninguém.",
      243, 242, 239, x, y, SP_INTERNO, 27.0f, a * 0.5f, 3) + 18.0f;
  txt_bloco(TXT_ILHA_SUB,
      "Dá para mudar essa resposta quando quiser, no fim desta aba.",
      243, 242, 239, x, y, SP_INTERNO, 27.0f, a * 0.42f, 2);
}
#ifdef NV_TOUCH_UI
static float socialPerguntaTelefone(float dx, float y0, float a, int alcance) {
  const char *cons[] = {
    "Se você aceitar, quem já te segue no Trakt e os amigos dos seus amigos passam a ver seu nome e sua foto numa lista de sugestões, e podem te adicionar como contato.",
    "Eles não veem o que você assiste, o que você salvou nem o que você recomendou. Nada disso sai desta TV.",
    "Se você recusar, continua recebendo e enviando recomendações do mesmo jeito. Você só não aparece na lista de ninguém.",
    "Dá para mudar essa resposta quando quiser, no fim desta aba."};
  const char *alc[] = {
    "Seus amigos podem ver o que você está assistindo, o que terminou e do que gostou. Nada sai desta TV antes de você escolher.",
    "Amigos dos seus amigos veem só o título e a ação, sem a sua foto.",
    "Dá para mudar quando quiser, no fim desta aba."};
  float x = a > 0 ? SP_X + dx + SP_PAD : -1, y = y0 + 8;
  float lead = txt_linha(TXT_ILHA_NOME, "Ag", 0, 0, 0, 255).h + 2;
  y += txt_bloco(TXT_ILHA_NOME, alcance ? "Quem vê o que você assiste?" : "Aparecer para outras pessoas?",
                 243, 242, 239, x, y, SP_INTERNO, lead, a, 0) + 18;
  int n = alcance ? 3 : 4;
  for (int i = 0; i < n; i++) {
    float alfa = i < n - 2 ? .62f : i == n - 2 ? .5f : .42f;
    y += txt_bloco(TXT_ILHA_SUB, alcance ? alc[i] : cons[i], 243, 242, 239,
                   x, y, SP_INTERNO, 27, a * alfa, 0);
    if (i + 1 < n) y += alcance ? 14 : 18;
  }
  return y - y0 + 20;
}
#endif

// A compact row-button: a pill that inverts on focus, with an optional subtitle. The height is smaller than that
// of a card, because this is an action of the list, not content to consume the screen.
// Compact list action. The neutral box stays visible at rest and gets the same tonal focus as the cards: no thin
// outline and no glow, which at 1080p turned into a luminous ring around a small action. `sub` is kept because the
// signature serves both old callers.
static void desenhaBotaoLinha(int i, float dx, float y, float alt, float a,
                              const char *titulo, const char *sub,
                              const char *icone, int primario) {
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f;
  float v = focoVisual(f), tinta = ajustes_acento_tinta(NULL, NULL, NULL);
  int tintaFoco = ajustes_tinta_foco();
  float h = NV_CTRL_H;
  TxtLinha repouso, foco;
  float grupo, x0, w;
  GfxRect r;
  (void)sub; (void)primario;
  // THE ISLAND CHIP (".chip": 56 high, 19 semibold at 85 %, 22 indent), and no longer the 25 px pill of the detail
  // screen: the list actions are the same size as the chips of the Fontes sheet and of the Salvos bar. The primary
  // does not get a bigger body: it is the focus that says where the OK lands.
  repouso = txt_linha(TXT_ILHA_SEG, titulo, SPI_FG_R, SPI_FG_G, SPI_FG_B, 255);
  foco = txt_linha(TXT_ILHA_SEG, titulo, tintaFoco, tintaFoco, tintaFoco, 255);
  grupo = (float)repouso.w + ((icone && icone[0]) ? 20.0f + 10.0f : 0.0f);
  w = grupo + 44.0f;
  if (w > SP_INTERNO) w = SP_INTERNO;
  r = (GfxRect){ SP_X + dx + SP_PAD, y + (alt - h) * 0.5f, w, h };
  botaoSup(r, 0.5f, f, a);
  x0 = r.x + 22.0f;
  if (icone && icone[0]) {
    float ic = anim_mistura(.85f * 243.0f / 255.0f, tinta, v);
    gfx_icone((GfxRect){ x0, r.y + (r.h - 20.0f) * 0.5f, 20.0f, 20.0f }, icone, ic, ic, ic, a);
    x0 += 30.0f;
  }
  txt_desenhar_alpha(repouso, x0, r.y + (r.h - (float)repouso.h) * 0.5f, a * 0.85f * (1.0f - v));
  txt_desenhar_alpha(foco, x0, r.y + (r.h - (float)foco.h) * 0.5f, a * v);
}

// THE "APPEAR FOR OTHER PEOPLE" SWITCH, and why it stopped being one more desenhaBotaoLinha.
//
// THE DEFECT: it was the SAME pill, of the SAME size, with the SAME inverted focus as "Adicionar um amigo" and the
// two consent answers. But "Adicionar um amigo" is an ACTION (OK opens a keyboard and something happens), and this
// one is a STATE that stays: the privacy switch of the whole tab. Two kinds of thing with the same silhouette
// means that, from the sofa, you cannot tell whether OK will DO something or will CHANGE something. On a privacy
// control, that is the worst possible place to be ambiguous.
//
// WHAT WAS REJECTED, AND WHY:
// 1. THE SETTINGS CONVENTION: label on the left and the value as text on the right ("Ligado"/"Desligado",
//    V_LIGA in ajustes.c:135). Rejected for three reasons, and the first one decides: there, the value on the
//    right is a COLUMN. EVERY line of that screen has one, and it is the column that makes a word read as a value.
//    Here it would be a loose word on the right margin of a list of posters and faces, with no other word on the
//    same alignment; it would read as a piece of the subtitle. Second: in Settings, OK ENTERS EDITING and LEFT/RIGHT
//    change the value (the `emEdicao` block in ajustes.c:2051). Here OK flips at once. Dressing up in the Settings
//    clothes with another gesture is a worse defect than the one being fixed. Third: "Ligado" does not say what is on.
// 2. TRACK ALWAYS IN STATE COLOR, as on a phone. The off track stays neutral gray and the on track uses the accent;
//    the white ball and its position keep the reading even when focus changes the luminance of the row.
// 3. LEFT = turn off, RIGHT = turn on. Rejected: LEFT already means "leave the panel" in this layer (see
//    spainel_evento), a gesture inherited from perfil.c. A switch where one side flips and the other closes the
//    whole screen is worse than a switch without sides.
// 4. A WORD BESIDE THE BALL ("Sim"/"Nao"). Rejected: if the control shows the state, the word is the second thing
//    saying the same thing, and two things saying the same is what gives a row the look of a form.
//
// HOW THE STATE IS READ: the POSITION of the ball (48 px of travel, ~35' of arc at 3 m) and the difference between
// the neutral track and the accent track. The ball stays white so that focus does not change the meaning of the color.
//
// WHICH SIDE IS THE SAFE ONE, without preaching. The default, and the answer the product defends, is NOT appearing,
// and that is the side of the EMPTY track. Turning on lights something up; when off, nothing is lit. The asymmetry
// is in the physics of the switch, not in a warning, an alert or a danger color: the owner has already refused
// moralistic copy in this app, and a switch that scolds is the same thing drawn.
static void desenhaAparecer(int i, float dx, float y, float alt, float a) {
  GfxRect r = { SP_X + dx + SP_PAD, y, SP_INTERNO, alt };
  GfxRect trilho, bola;
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f;
  float ar, ag, ab, ti = ajustes_acento_tinta(&ar, &ag, &ab);
  int esc = focoTexto(f) >= 0.5f;
  int c1 = esc ? ajustes_tinta_foco() : 240;
  int c2 = esc ? ajustes_tinta_foco2() : 168;
  // Safety clamp: animSw starts at -1 and only settles on the first update. A frame drawn before it (the panel opens
  // and draws in the same frame) would shift the ball out of the capsule.
  float lig = animSw < 0.0f ? 0.0f : anim_clamp(animSw, 0.0f, 1.0f);
  float largTexto = SP_LINHA_W - 2.0f * SP_LINHA_PADX - SPS_SW_W - SPS_SW_GAP;
  const char *sub = recomenda_aparecer() == REC_APARECER_SIM
      // THE SUBTITLE STOPPED REPEATING THE STATE. It said "Sim, voce aparece nas sugestoes de quem te conhece" / "Nao, voce
      // nao aparece na lista de ninguem", which was the only thing on the row saying on or off. Now the switch is the one
      // saying that. What is left for the subtitle is what the switch CANNOT say: when on, WHO starts to find you; when off,
      // what you do NOT lose by refusing (nothing). That is the same promise the first-entry question already makes, in the
      // same words, and it is the real doubt of whoever has a finger on the button.
      //
      // BOTH ARE 36 CHARACTERS, measured and not estimated: the text column is 520 px (688 - 32 - 32 - 80 of track - 24 of
      // gap), and the TXT_CAPTION at 22 px spends ~10.8 px per character here. "Voce continua recebendo e enviando
      // recomendacoes" asked for ~511 px and came out of the FIRST capture as "Voce continua recebendo e enviando…", with
      // the word that matters cut off. "Trocando" says both directions in one word and keeps the noun.
      ? "Quem te conhece te acha nas sugestões"
      : "Você continua trocando recomendações";

  // THE ISLAND BOX: the same border and radius as the rows (26/22), 6 px of air above and below inside the row height,
  // the title at 24 semibold and the subtitle at 19 at 62 %: the two top storeys of the mockup.
  r.x = SP_X + dx + SP_LINHA_X; r.w = SP_LINHA_W; r.y = y + 6.0f; r.h = alt - 12.0f;
  superficieCaixa(r, SP_LINHA_RAIO / r.h, f, a);
  (void)c1; (void)c2;
  { TxtLinha t = txtIlha(TXT_ILHA_NOME, "Aparecer para outras pessoas", largTexto);
    TxtLinha s = txtIlha(TXT_ILHA_SUB, sub, largTexto);
    float ty = r.y + (r.h - 56.0f) * 0.5f;
    txt_desenhar_alpha(t, r.x + SP_LINHA_PADX, ty, a * (0.88f + 0.12f * focoVisual(f)));
    txt_desenhar_alpha(s, r.x + SP_LINHA_PADX, ty + 33.0f, a * 0.62f); }

  // THE TRACK. Radius 0.5 on an 80x40 box: the ceiling 0.5*w/h is 1.0, so the 0.5 passes whole and the ends come out as a
  // 20 px semicircle. A real capsule, not "almost".
  //
  // THE 32 px INDENT IS THE SAME AS THE TEXT. Without them the capsule touched the edge of the pill: it showed in the first
  // capture and looked like a cut-off line.
  trilho.x = r.x + r.w - SP_LINHA_PADX - SPS_SW_W;
  trilho.y = r.y + (r.h - SPS_SW_H) * 0.5f;
  trilho.w = SPS_SW_W;
  trilho.h = SPS_SW_H;
  //
  // WHEN OFF, THE TRACK IS A RING, not a flat capsule of low alpha. The first version painted ink at 16 % and I MEASURED
  // the result in the capture: the capsule came out at 76 over a line of 45, that is 1.56:1, and in focus 209 over 245,
  // that is 1.41:1. In both cases the capsule practically did not exist, and without it the light ball on the left floats
  // without saying there is a path.
  //
  // THE RING IS EXACT, and not GFX_ANEL: that mode comes out diamond-shaped (squircle) at small diameter. Two CONCENTRIC
  // filled shapes give an exact ring, 4 px thick, with the center preserved even after compression. The settled rule is
  // simple: gray track when off, accent when on. During the animation the mix avoids a luminance jump.
  // THE SWITCH (owner, 21/09/2026): track in the HIGHLIGHT COLOR when on, gray when off, light ball. The rule that makes
  // this hold in every combination is "a bola contrasta com o trilho e o trilho com a linha" (the ball contrasts with the
  // track, and the track with the line):
  //   resting row  off: track white at 30 %, ball white
  //                on:  track highlight, ball in the highlight's INK (white on pink, dark on white)
  //   focused row  off: track ink at 25 %, ball ink
  //   (surface = highlight) on: track full ink, ball in the highlight color
  // Without this, highlight on highlight vanished on the focused row, and a white ball vanished on a white track in the
  // default theme.
  { float tr, tg, tb, ta;
    if (esc) { tr = tg = tb = ti; ta = anim_mistura(0.25f, 1.0f, lig); }
    else { tr = anim_mistura(0.30f, ar, lig); tg = anim_mistura(0.30f, ag, lig);
           tb = anim_mistura(0.30f, ab, lig); ta = 1.0f; }
    gfx_cor(trilho, 0.5f, tr, tg, tb, ta * a); }

  // THE BALL. Square with radius 0.5 = EXACT circle by the SDF (with asp = 1 the function becomes length(p) - 0.5). It is
  // not GFX_ANEL: that one comes out diamond-shaped at small diameter, and here there is not even a ring. They are two
  // filled discs, which is the way gfx.h already recommends.
  bola.w = SPS_SW_BOLA;
  bola.h = SPS_SW_BOLA;
  bola.x = trilho.x + SPS_SW_PAD +
           (SPS_SW_W - SPS_SW_PAD * 2.0f - SPS_SW_BOLA) * lig;
  bola.y = trilho.y + SPS_SW_PAD;
  // The ball is always white; the short shadow keeps the reading against the light line when focus is active.
  { GfxRect sombra = { bola.x - 2.0f, bola.y - 2.0f,
                       bola.w + 4.0f, bola.h + 4.0f };
    float br, bg, bb;
    // In a STEP at the middle of the travel (a real switch flips, it does not fade): interpolated, the ball would pass
    // through the track's color and disappear.
    if (esc) { if (lig > 0.5f) { br = ar; bg = ag; bb = ab; } else br = bg = bb = ti; }
    else     { if (lig > 0.5f) br = bg = bb = ti; else br = bg = bb = 0.96f; }
    gfx_cor(sombra, 0.5f, 0.0f, 0.0f, 0.0f, 0.18f * a);
    gfx_cor(bola, 0.5f, br, bg, bb, a); }
}


// =============================================================================
// AMIGOS, 06/10 (dono): "vamos melhorar esses 2 botoes", "nao da pra ver direito quando alguem te adicionou",
// "o 'como voce aparece' precisa de destaque, e o 'quem ve o que voce assiste' tambem", and the Trakt/Simkl/Letterboxd
// link buttons "cada um fazendo quase a mesma coisa": a card per service, in its own color, and an animation that
// joins the Nuvio color with the service's color when it links.
// =============================================================================

// The section label in the ACCENT: only the one for friend requests, which wait for an answer from whoever is looking.
static void desenhaSecaoAcento(float x, float y, const char *rotulo, float a, int primeira) {
  float ar, ag, ab;
  TxtLinha t;
  float ty = y + (primeira ? SP_SECAO_AR1 : SP_SECAO_AR);
  ajustes_acento(&ar, &ag, &ab);
  t = txt_linha_corta(TXT_ILHA_SECAO, rotulo, (int)(ar * 255), (int)(ag * 255), (int)(ab * 255), 255, SP_INTERNO);
  txt_desenhar_alpha(t, x + SP_PAD, ty, a);
  gfx_cor((GfxRect){ x + SP_LINHA_X, ty + SP_SECAO_TXT + 10.0f, SP_LINHA_W, 1.0f }, 0.0f, ar, ag, ab, 0.45f * a);
}

// THE TWO DOORS. Whole card (not a chip): the icon on a disc in the accent, the name and one line on what the door does,
// and the arrow of "abre outra tela". The number of requests waiting goes on the Encontrar pessoas door, which also shows
// them at the top.
static void desenhaPorta(int i, float dx, float y, float alt, float a) {
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f, v = focoVisual(f);
  float ar, ag, ab, tinta = ajustes_acento_tinta(NULL, NULL, NULL);
  int np = recomenda_n_pedidos();
  GfxRect r = { SP_X + dx + SP_LINHA_X, y + 6.0f, SP_LINHA_W, alt - 12.0f };
  GfxRect d = { r.x + SP_LINHA_PADX, r.y + (r.h - 52.0f) * 0.5f, 52.0f, 52.0f };
  float tx = d.x + d.w + 18.0f, fim = r.x + r.w - SP_LINHA_PADX - 28.0f;
  ajustes_acento(&ar, &ag, &ab);
  superficieCaixa(r, SP_LINHA_RAIO / r.h, f, a);
  gfx_cor(d, 0.5f, ar, ag, ab, (0.28f + 0.72f * v) * a);
  { float ic = anim_mistura(1.0f, tinta, v);
    gfx_icone((GfxRect){ d.x + 12.0f, d.y + 12.0f, 28.0f, 28.0f }, "aj_user-plus", ic, ic, ic, a); }
  if (np > 0) {
    char b[16];
    TxtLinha n;
    GfxRect p;
    snprintf(b, sizeof b, "%d", np > 99 ? 99 : np);
    n = txt_linha(TXT_ILHA_NUM, b, (int)(tinta * 255), (int)(tinta * 255), (int)(tinta * 255), 255);
    p = (GfxRect){ fim - (float)n.w - 24.0f, r.y + (r.h - 32.0f) * 0.5f, (float)n.w + 24.0f, 32.0f };
    gfx_cor(p, 0.5f, ar, ag, ab, a);
    txt_desenhar_alpha(n, p.x + 12.0f, p.y + (p.h - n.h) * 0.5f, a);
    fim = p.x - 12.0f;
  }
  { float lw = fim - tx;
    TxtLinha t = txtIlha(TXT_ILHA_NOME, "Adicionar pessoas", lw);
    TxtLinha sb = txtIlha(TXT_ILHA_SUB, "Busque por nome ou @apelido, ou use o código", lw);
    float ty = r.y + (r.h - 56.0f) * 0.5f;
    txt_desenhar_alpha(t, tx, ty, a * (0.9f + 0.1f * v));
    txt_desenhar_alpha(sb, tx, ty + 33.0f, a * 0.62f); }
  gfx_icone((GfxRect){ r.x + r.w - SP_LINHA_PADX - 22.0f, r.y + (r.h - 22.0f) * 0.5f, 22.0f, 22.0f },
            "aj_chevron-right", 1, 1, 1, a * (0.35f + 0.5f * v));
}

// The level's name in three segments, and the sentence of what each one does.
static const char *ALC_SEG[3] = { "Ninguém", "Amigos", "Amigos de amigos" };
static const char *ALC_FRASE[3] = {
  "Nada do que você assiste sai desta TV.",
  "Seus amigos veem o que você assiste, termina e gosta.",
  "Amigos dos seus amigos veem só o título e a ação, sem a sua foto." };

// "COMO VOCE APARECE": the PREVIEW of the card that friends see (face, name, @nickname) inside its own box, with the
// current level in a badge. OK edits the name, as before.
static void desenhaPrevia(int i, float dx, float y, float alt, float a, Uint32 agora) {
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f, v = focoVisual(f);
  float ar, ag, ab;
  // ONE CARD ONLY, with the level control right below it (the next row, which does not draw its own box): the background is
  // painted here, with the height of both.
  GfxRect r = { SP_X + dx + SP_LINHA_X, y + 6.0f, SP_LINHA_W, alt + SPS_H_ALCANCE - 12.0f };
  const ContaPerfil *pf = perfis_item_ativo();
  RecPerfil eu;
  char nome[96], l2[160];
  ajustes_acento(&ar, &ag, &ab);
  superficieCaixa(r, SP_LINHA_RAIO / r.h, 0.0f, a);
  caixaAltaIlha("Como você aparece", (int)(ar * 255), (int)(ag * 255), (int)(ab * 255),
                r.x + SP_LINHA_PADX, r.y + 18.0f, a);
  if (v > 0.5f) {
    TxtLinha h = txtIlha(TXT_ILHA_HORA, "OK para mudar o nome", 300.0f);
    txt_desenhar_alpha(h, r.x + r.w - SP_LINHA_PADX - (float)h.w, r.y + 16.0f, a * 0.5f);
  }
  snprintf(nome, sizeof nome, "%s", recomenda_meu_nome()[0] ? recomenda_meu_nome()
                                   : (pf && pf->nome[0] ? pf->nome : i18n("Nome do perfil")));
  memset(&eu, 0, sizeof eu);
  recomenda_perfil(&eu);
  if (eu.apelido[0]) snprintf(l2, sizeof l2, "@%s", eu.apelido);
  else snprintf(l2, sizeof l2, "%s", i18n("Ainda sem @apelido"));
  { GfxRect m = { r.x + 8.0f, r.y + 46.0f, r.w - 16.0f, 64.0f };
    GfxRect av = { m.x + 14.0f, m.y + 4.0f, 56.0f, 56.0f };
    float tx = av.x + av.w + 18.0f;
    // So o foco desenha caixa: em repouso a linha e texto sobre o cartao.
    if (f > 0.01f) superficieItem(m, 18.0f / m.h, f, a);
    rostoIlha(av, pf ? pf->avatarUrl : "", nome, "eu", 0, a, agora);
    { float lw = m.x + m.w - 14.0f - tx;
      txt_desenhar_alpha(txtIlha(TXT_ILHA_NOME, nome, lw), tx, m.y + 2.0f, a);
      txt_desenhar_alpha(txtIlha(TXT_ILHA_SUB, l2, lw), tx, m.y + 33.0f, a * 0.62f); } }
}

// "QUEM VE O QUE VOCE ASSISTE": three segments. ← → move, OK picks. The current segment stays lit; with focus, the cursor
// goes to the accent. Below, the sentence of the segment under the cursor: the person reads what will change BEFORE the OK.
static void desenhaAlcanceSeg(int i, float dx, float y, float alt, float a) {
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f, v = focoVisual(f);
  float ar, ag, ab;
  int tf = ajustes_tinta_foco(), cur = recomenda_alcance(), sel, k;
  // No box of its own: the card above (desenhaPrevia) already covers this row. Only if the row above left the window is the
  // background painted here.
  GfxRect r = { SP_X + dx + SP_LINHA_X, y + 6.0f, SP_LINHA_W, alt - 12.0f };
  GfxRect t = { r.x + SP_LINHA_PADX, y + 40.0f, r.w - 2.0f * SP_LINHA_PADX, 54.0f };
  float sw = (t.w - 8.0f) / 3.0f;
  if (cur < 0 || cur > 2) cur = 0;
  sel = (v > 0.5f && alcCol >= 0 && alcCol <= 2) ? alcCol : cur;
  ajustes_acento(&ar, &ag, &ab);
  if (y < listaTopo()) {
    GfxRect c = { r.x, y - SPS_H_PREVIA + 6.0f, r.w, SPS_H_PREVIA + alt - 12.0f };
    superficieCaixa(c, SP_LINHA_RAIO / c.h, 0.0f, a);
  }
  txt_desenhar_alpha(txtIlha(TXT_ILHA_NOME, "Quem vê o que você assiste?", r.w * 0.62f),
                     r.x + SP_LINHA_PADX, y - 2.0f, a);
  if (v > 0.5f) {
    TxtLinha h = txtIlha(TXT_ILHA_HORA, "← → escolhe · OK confirma", 260.0f);
    txt_desenhar_alpha(h, r.x + r.w - SP_LINHA_PADX - (float)h.w, y + 4.0f, a * 0.5f);
  }
  if (ajustes_vidro()) gfx_cor(t, 0.5f, 1, 1, 1, 0.06f * a);
  else gfx_cor(t, 0.5f, .135f, .142f, .165f, a);
  for (k = 0; k < 3; k++) {
    GfxRect s = { t.x + 4.0f + sw * (float)k, t.y + 4.0f, sw, t.h - 8.0f };
    int cursor = v > 0.5f && k == sel;
    int aceso = k == cur;
    TxtLinha l;
    if (cursor) { botaoSup(s, 0.5f, 1.0f, a); l = txt_linha_corta(TXT_ILHA_SEG, ALC_SEG[k], tf, tf, tf, 255, s.w - 20.0f); }
    else {
      if (aceso) gfx_cor(s, 0.5f, 1, 1, 1, 0.16f * a);
      l = txtIlha(TXT_ILHA_SEG, ALC_SEG[k], s.w - 20.0f);
    }
    txt_desenhar_alpha(l, s.x + (s.w - (float)l.w) * 0.5f, s.y + (s.h - (float)l.h) * 0.5f,
                       a * (cursor || aceso ? 1.0f : 0.55f));
#ifdef NV_TOUCH_UI
    toqueSocialAlvo(i, k, s);
#endif
    // The current value gets a dot in the accent, even with the cursor on another one.
    if (aceso && !cursor)
      gfx_cor((GfxRect){ s.x + (s.w - 6.0f) * 0.5f, s.y + s.h - 9.0f, 6.0f, 6.0f }, 0.5f, ar, ag, ab, a);
  }
  txt_desenhar_alpha(txtIlha(TXT_ILHA_SUB, ALC_FRASE[sel], r.w - 2.0f * SP_LINHA_PADX),
                     r.x + SP_LINHA_PADX, t.y + t.h + 10.0f, a * 0.62f);
}

// --- CONTAS LIGADAS ----------------------------------------------------------
// The color of each service (the logo's) and the brand file in art/marcas. Simkl has no art in the repository: its name is
// written, in uppercase, on a tile in the color chosen for it.
typedef struct { const char *nome, *marca; float r, g, b; } SpServico;
static const SpServico SERVICO[3] = {
  { "Trakt",      "trakt",      0.929f, 0.110f, 0.141f },   // #ED1C24
  { "Simkl",      NULL,         0.118f, 0.427f, 0.878f },   // blue, no official art in the repo
  { "Letterboxd", "letterboxd", 0.000f, 0.600f, 0.290f },   // o verde do logo, escurecido
};
static const char *SERVICO_FRASE[3] = {
  "Junta amigos e atividade do Trakt a este perfil",
  "Confirma que a conta Simkl é sua, neste perfil",
  "Seu usuário do Letterboxd no perfil. Só você vê" };
#define CONTA_ANIM_MS 800u
static int contaAntes[3] = { -1, -1, -1 };
static Uint32 contaLigouEm[3];

static int contaServico(int tipo) { return tipo == SPS_IDENT ? 0 : tipo == SPS_SIMKL ? 1 : 2; }
static float suave(float x) { x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3.0f - 2.0f * x); }

// O ladrilho da marca, 64x64.
static void contaMarca(int sv, GfxRect d, float a) {
  if (SERVICO[sv].marca) {
    const char *cam = extras_caminho_marca_nome(SERVICO[sv].marca);
    GLuint tex = cam ? tex_obter(cam) : 0;
    if (tex) gfx_rect(d, tex, GFX_TEXTO, 0, 0, 0, 0, 1, 1, 1, a);
    return;
  }
  // The Simkl wordmark is white on black: the dark tile separates the brand from the card, which is in the service's color
  // when linked.
  gfx_cor(d, 0.28f, .043f, .051f, .063f, a);
  { TxtLinha l = txt_linha(TXT_ILHA_HORA, "SIMKL", 255, 255, 255, 255);
    if ((float)l.w > d.w - 6.0f) l = txt_linha(TXT_ILHA_NOME, "S", 255, 255, 255, 255);   // ladrilho pequeno: so a inicial
    txt_desenhar_alpha(l, d.x + (d.w - (float)l.w) * 0.5f, d.y + (d.h - (float)l.h) * 0.5f, a); }
}

// One card per service. States: to link (neutral surface, "Ligar"), linking (two dots, the Nuvio one and the service one,
// spinning in the pill), linked (the whole card in the service's color, "Ligado" with the check), and the error and
// confirmation notices from before, on the bottom line.
//
// THE LINK ANIMATION (<= 0.8 s, only rounded rectangles): a disc in the Nuvio accent leaves the brand, and one in the
// service's color leaves the pill; the two meet in the middle (0-45 %), become one that changes color and grows (40-60 %),
// and from it the card fills with the service's color (50-100 %). With reduced animations, only the fill appears.
static void desenhaConta(int i, float dx, float y, float alt, float a, Uint32 agora) {
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f, v = focoVisual(f);
  int sv = contaServico(social[i].tipo), ligado = 0, indo = 0, tf = ajustes_tinta_foco();
  const char *sub = SERVICO_FRASE[sv], *pilula = "Ligar";
  char buf[160];
  float ar, ag, ab, cr = SERVICO[sv].r, cg = SERVICO[sv].g, cb = SERVICO[sv].b;
  float encher = 0.0f, t = 1.0f;
  // A TILE of a row of up to three (06/10): col/n say where it falls.
  int col = 0, n = 1, j;
  GfxRect fila, r, d;
  GfxRect p;
  TxtLinha pr, pf;
  (void)alt;
  for (j = i; j > 0 && spsConta(social[j - 1].tipo); j--) col++;
  for (j = i - col; j < nSocial && spsConta(social[j].tipo); j++) n = j - (i - col) + 1;
  // Rows 2 and 3 of the group arrive with the row's y ALREADY added to its height.
  if (col > 0) y -= SPS_H_CONTAS;
  fila = (GfxRect){ SP_X + dx + SP_LINHA_X, y + 6.0f, SP_LINHA_W, SPS_CONTA_H };
  { float gap = 12.0f, tw = (fila.w - gap * (float)(n - 1)) / (float)n;
    r = (GfxRect){ fila.x + (tw + gap) * (float)col, fila.y, tw, fila.h }; }
#ifdef NV_TOUCH_UI
  toqueSocialAlvo(i, 0, r);
#endif
  d = (GfxRect){ r.x + 16.0f, r.y + (r.h - 48.0f) * 0.5f, 48.0f, 48.0f };
  int reduz = ajustes_animacoes_reduzidas() || anim_politica_reduzida || gfx_efeitos_minimos();
#if SP_V2
  int op;
  if (sv == 0) {
    int sit = recomenda_identidade_situacao();
    op = recomenda_identidade_op();
    ligado = sit == REC_IDENT_UNIDA;
    if (ligado) { snprintf(buf, sizeof buf, i18n("Ligado como @%s"), recomenda_identidade_trakt()); sub = buf; }
    if (ligado && identConfirma == SPS_IDENT + 1) sub = i18n("OK de novo para separar. O que já foi unido continua aqui");
    if (op == REC_IDENT_OP_CONFLITO) sub = i18n("Essa conta Trakt já está em outro perfil");
    else if (op == REC_IDENT_OP_FALHA) sub = i18n("Não foi possível. OK para tentar de novo");
  } else {
    int prov = sv == 1 ? REC_IDENT_SIMKL : REC_IDENT_LETTERBOXD;
    int tipo = sv == 1 ? SPS_SIMKL : SPS_LETTERBOXD;
    op = recomenda_identidade_op_de(prov);
    ligado = recomenda_identidade_estado(prov) == REC_IDENT_E_LIGADO;
    if (ligado && sv == 1) sub = i18n("Ligado a este perfil");
    if (ligado && sv == 2) {
      snprintf(buf, sizeof buf, i18n("@%s · informado por você, só você vê"), recomenda_identidade_usuario_letterboxd());
      sub = buf;
    }
    if (ligado && identConfirma == tipo + 1) {
      if (sv == 2) { snprintf(buf, sizeof buf, i18n("OK de novo para remover @%s"), recomenda_identidade_usuario_letterboxd()); sub = buf; }
      else sub = i18n("OK de novo para separar. O que já foi unido continua aqui");
    }
    if (op == REC_IDENT_OP_SEM_SERVICO) sub = i18n("O servidor ainda não oferece o Simkl");
    else if (op == REC_IDENT_OP_CONFLITO)
      sub = sv == 1 ? i18n("Essa conta Simkl já está em outro perfil") : i18n("Não foi possível. OK para tentar de novo");
    else if (op == REC_IDENT_OP_RECUSADO)
      sub = sv == 1 ? i18n("O Simkl não aceitou o login desta TV. Entre de novo em Ajustes")
                    : i18n("Não foi possível. OK para tentar de novo");
    else if (op == REC_IDENT_OP_FALHA) sub = i18n("Não foi possível. OK para tentar de novo");
  }
  indo = op == REC_IDENT_OP_INDO;
  if (indo) sub = i18n(identSeparando ? "Separando…" : "Ligando…");
  if (ligado) pilula = (identConfirma == social[i].tipo + 1) ? "Separar" : "Unida";
  if (op == REC_IDENT_OP_FALHA || op == REC_IDENT_OP_CONFLITO || op == REC_IDENT_OP_RECUSADO) pilula = "Tentar de novo";
#else
  (void)buf; (void)indo;
#endif
  // The switch to linked starts the animation (seen by the drawing: the panel only animates what is on screen).
  if (contaAntes[sv] == 0 && ligado) contaLigouEm[sv] = agora ? agora : 1;
  contaAntes[sv] = ligado;
  if (ligado) {
    encher = 1.0f;
    if (contaLigouEm[sv]) {
      t = (float)(agora - contaLigouEm[sv]) / (float)CONTA_ANIM_MS;
      if (t >= 1.0f) { contaLigouEm[sv] = 0; t = 1.0f; }
      encher = reduz ? suave(t / 0.4f) : suave((t - 0.5f) / 0.5f);
    }
  }
  ajustes_acento(&ar, &ag, &ab);
  superficieCaixa(r, SP_LINHA_RAIO / r.h, f, a);
  // THE CARD IN THE SERVICE'S COLOR, growing from the middle while it animates.
  if (encher > 0.0f) {
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    float w = reduz ? r.w : 40.0f + (r.w - 40.0f) * encher, h = reduz ? r.h : 40.0f + (r.h - 40.0f) * encher;
    GfxRect c = { cx - w * 0.5f, cy - h * 0.5f, w, h };
    float raio = (SP_LINHA_RAIO + (28.0f - SP_LINHA_RAIO) * (1.0f - encher)) / h;
    gfx_cor(c, raio > 0.5f ? 0.5f : raio, cr, cg, cb, (reduz ? encher : 1.0f) * 0.62f * a);
    // The focus on the color: a light thread inside the border.
    if (v > 0.01f && encher >= 1.0f) gfx_anel_fora(r, SP_LINHA_RAIO / r.h, 0.0f, 3.0f, 1, 1, 1, 0.9f * v * a);
  }
  contaMarca(sv, d, a);
  // THE STATE ON THE TILE: a line under the name ("Ligar", "Unida"...). The long sentence (error, "OK de novo para separar")
  // goes in the caption under the row, for the focused tile.
  { char rotP[64];
    snprintf(rotP, sizeof rotP, "%s", i18n(pilula));
    pr = txt_linha(TXT_ILHA_SUB, rotP, SPI_FG_R, SPI_FG_G, SPI_FG_B, 255);
    pf = txt_linha(TXT_ILHA_SUB, rotP, 255, 255, 255, 255); }
  { float tx = d.x + d.w + 12.0f, lw = r.x + r.w - 12.0f - tx, ty = r.y + (r.h - 56.0f) * 0.5f, ix = tx;
    int unida = ligado && !indo && !strcmp(pilula, "Unida");
    txt_desenhar_alpha(txtIlha(TXT_ILHA_NOME, SERVICO[sv].nome, lw), tx, ty, a);
    if (unida) { gfx_icone((GfxRect){ tx, ty + 36.0f, 20.0f, 20.0f }, "aj_check", 1, 1, 1, a); ix = tx + 26.0f; }
    if (indo) {
      // LINKING: the Nuvio dot and the service's dot turning around each other.
      float ang = (float)(agora % 900u) / 900.0f * 6.2832f, ox = tx + 10.0f, oy = ty + 46.0f;
      if (reduz) ang = 0.0f;
      gfx_cor((GfxRect){ ox + cosf(ang) * 6.0f - 4.0f, oy + sinf(ang) * 6.0f - 4.0f, 8, 8 }, 0.5f, ar, ag, ab, a);
      gfx_cor((GfxRect){ ox - cosf(ang) * 6.0f - 4.0f, oy - sinf(ang) * 6.0f - 4.0f, 8, 8 }, 0.5f, cr, cg, cb, a);
      ix = tx + 28.0f;
    }
    txt_desenhar_alpha(pr, ix, ty + 36.0f, a * (ligado ? 0.9f : 0.6f) * (1.0f - v));
    txt_desenhar_alpha(pf, ix, ty + 36.0f, a * v); }
  p = (GfxRect){ r.x + r.w * 0.5f - 20.0f, r.y + r.h * 0.5f - 20.0f, 40.0f, 40.0f };   // para a animacao
  // THE CAPTION of the row: the sentence of the focused tile, once per row.
  if (v > 0.5f) {
    TxtLinha lg = txtIlha(TXT_ILHA_SUB, sub, fila.w - 8.0f);
    txt_desenhar_alpha(lg, fila.x + 4.0f, fila.y + fila.h + 12.0f, a * 0.7f);
  }
  // THE TWO DISCS JOINING, on top of everything (it lasts less than half a second).
  if (ligado && !reduz && t < 0.62f) {
    float mx = r.x + r.w * 0.5f, my = r.y + r.h * 0.5f;
    float sa = d.x + d.w * 0.5f, sb = r.x + r.w - 26.0f;
    float e = 1.0f - powf(1.0f - (t / 0.45f > 1.0f ? 1.0f : t / 0.45f), 3.0f);
    float junta = suave((t - 0.40f) / 0.20f);
    float some = 1.0f - suave((t - 0.50f) / 0.12f);
    if (junta < 1.0f) {
      float rad = 10.0f + 4.0f * e, xa = sa + (mx - sa) * e, xb = sb + (mx - sb) * e;
      gfx_cor((GfxRect){ xa - rad * 2, my - rad * 2, rad * 4, rad * 4 }, 0.5f, ar, ag, ab, 0.22f * (1 - junta) * a);
      gfx_cor((GfxRect){ xb - rad * 2, my - rad * 2, rad * 4, rad * 4 }, 0.5f, cr, cg, cb, 0.22f * (1 - junta) * a);
      gfx_cor((GfxRect){ xa - rad, my - rad, rad * 2, rad * 2 }, 0.5f, ar, ag, ab, (1 - junta) * a);
      gfx_cor((GfxRect){ xb - rad, my - rad, rad * 2, rad * 2 }, 0.5f, cr, cg, cb, (1 - junta) * a);
    }
    if (junta > 0.0f) {
      float rad = 14.0f + 12.0f * junta;
      float mr = ar + (cr - ar) * junta, mg = ag + (cg - ag) * junta, mb = ab + (cb - ab) * junta;
      gfx_cor((GfxRect){ mx - rad * 1.8f, my - rad * 1.8f, rad * 3.6f, rad * 3.6f }, 0.5f, mr, mg, mb, 0.25f * some * a);
      gfx_cor((GfxRect){ mx - rad, my - rad, rad * 2, rad * 2 }, 0.5f, mr, mg, mb, some * a);
    }
  }
}

// A suggestion: the face, the name, WHERE it came from, and the pill that says what OK does.
//
// THE ORIGIN LINE IS NOT DECORATION: it is what separates "alguem que voce talvez conheca" (someone you may know) from "um
// estranho que o app resolveu mostrar" (a stranger the app decided to show). Without "Segue no Trakt" or "Amigo de Gustavo",
// the honest answer to "who is this person?" would be "nao sei" (I don't know), and the answer of whoever is looking would
// be to refuse.
static void desenhaSugLinha(int i, int idx, float dx, float y, float a, Uint32 agora) {
  const RecSugestao *s = &sugs[idx];
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f, v = focoVisual(f);
  float px = SP_X + dx + SP_PAD, tx = px + SPI_AV + SPI_AV_GAP;
  float fimLinha = SP_X + dx + SP_LINHA_X + SP_LINHA_W - SP_LINHA_PADX;
  char origem[128];
  int tf = ajustes_tinta_foco();
  { GfxRect r = linhaIlhaRet(dx, y, SPS_H_SUG);
    superficieItem(r, SP_LINHA_RAIO / r.h, f, a); }
  rostoIlha((GfxRect){ px, y + (SPS_H_SUG - SPI_AV) * 0.5f, SPI_AV, SPI_AV },
            s->avatar, s->nome, s->id, 0, a, agora);
  rec_sugestao_origem(origem, sizeof origem, s);
  // THE ACTION PILL IS MEASURED BEFORE THE NAME, and the name is cut to fit beside it: without that, "Carolina Menezes" ran
  // underneath "Adicionar" and both became unreadable in the capture. It is an island chip at row size (44 px high): at rest
  // 8 %, and with the row in focus it becomes the full pill in the accent. This row's OK is "Adicionar".
  { TxtLinha acR = txtIlha(TXT_ILHA_SEG, "Adicionar", 300.0f);
    TxtLinha acF = txt_linha(TXT_ILHA_SEG, "Adicionar", tf, tf, tf, 255);
    float pw = (float)acR.w + 40.0f;
    GfxRect p = { fimLinha - pw, y + (SPS_H_SUG - 44.0f) * 0.5f, pw, 44.0f };
    andaresIlha(tx, y, SPS_H_SUG, p.x - 18.0f - tx, v, a, s->nome, NULL, origem, NULL);
    botaoSup(p, 0.5f, f, a);
    txt_desenhar_alpha(acR, p.x + 20.0f, p.y + (p.h - acR.h) * 0.5f, a * 0.85f * (1.0f - v));
    txt_desenhar_alpha(acF, p.x + 20.0f, p.y + (p.h - acF.h) * 0.5f, a * v); }
}

// The row of a FRIEND REQUEST: the face, the nickname, the bio (or the notice that refusing does not notify), and the two
// pills. The focused pill is `pedCol`; off focus, both stay at rest.
static void desenhaPedidoLinha(int i, int idx, float dx, float y, float a, Uint32 agora) {
  const RecPessoa *p = &peds[idx];
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f, v = focoVisual(f);
  float px = SP_X + dx + SP_PAD, tx = px + SPI_AV + SPI_AV_GAP;
  float fimLinha = SP_X + dx + SP_LINHA_X + SP_LINHA_W - SP_LINHA_PADX;
  const char *nome = p->apelido[0] ? p->apelido : (p->nome[0] ? p->nome : "?");
  const char *rot[2] = { i18n("Aceitar"), i18n("Recusar") };
  int tf = ajustes_tinta_foco(), k;
  float xp = fimLinha;
  GfxRect pr[2];
  TxtLinha rr[2], rf[2];
  // THE REQUEST IS UNMISTAKABLE (06/10): the row has the accent underneath even at rest, and a bar on the accent at the edge.
  // It is the only thing in the tab that waits for an answer.
  { GfxRect r = linhaIlhaRet(dx, y, SPS_H_SUG);
    float ar, ag, ab;
    ajustes_acento(&ar, &ag, &ab);
    gfx_cor(r, SP_LINHA_RAIO / r.h, ar, ag, ab, 0.13f * a);
    superficieItem(r, SP_LINHA_RAIO / r.h, f, a);
    gfx_cor((GfxRect){ r.x + 7.0f, r.y + 22.0f, 4.0f, r.h - 44.0f }, 0.5f, ar, ag, ab, a); }
  rostoIlha((GfxRect){ px, y + (SPS_H_SUG - SPI_AV) * 0.5f, SPI_AV, SPI_AV },
            p->avatar, nome, p->pub, 0, a, agora);
  for (k = 1; k >= 0; k--) {
    rr[k] = txtIlha(TXT_ILHA_SEG, rot[k], 300.0f);
    rf[k] = txt_linha(TXT_ILHA_SEG, rot[k], tf, tf, tf, 255);
    pr[k] = (GfxRect){ xp - ((float)rr[k].w + 40.0f), y + (SPS_H_SUG - 44.0f) * 0.5f, (float)rr[k].w + 40.0f, 44.0f };
    xp = pr[k].x - 10.0f;
  }
  andaresIlha(tx, y, SPS_H_SUG, pr[0].x - 18.0f - tx, v, a, nome, NULL,
              p->bio[0] ? p->bio : i18n("Quer ser seu amigo"), NULL);
  for (k = 0; k < 2; k++) {
    float fk = (k == pedCol) ? f : 0.0f, vk = focoVisual(fk);
    botaoSup(pr[k], 0.5f, fk, a);
    txt_desenhar_alpha(rr[k], pr[k].x + 20.0f, pr[k].y + (pr[k].h - rr[k].h) * 0.5f, a * 0.85f * (1.0f - vk));
    txt_desenhar_alpha(rf[k], pr[k].x + 20.0f, pr[k].y + (pr[k].h - rf[k].h) * 0.5f, a * vk);
#ifdef NV_TOUCH_UI
    toqueSocialAlvo(i, k, pr[k]);
#endif
  }
}

// The row of an ALREADY ADDED FRIEND, in the feed's grammar: the face (red ring and dot if he is being watched right now), the
// name, what he is doing and, on the right, the cover of his title. No action beyond opening the profile.
static void desenhaAmigoLinha(int i, int idx, float dx, float y, float a, Uint32 agora) {
  const RecContato *c = &ctts[idx];
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f, v = focoVisual(f);
  float px = SP_X + dx + SP_PAD, tx = px + SPI_AV + SPI_AV_GAP, alt = socialAlt(i);
  float larg = SP_X + dx + SP_LINHA_X + SP_LINHA_W - SP_LINHA_PADX - tx;
  const SvAmigo *am = (cttSv[idx] >= 0) ? socialvis_amigo(cttSv[idx]) : NULL;
  int vivo = am && am->agora && am->nTit > 0;
  char linha2[260], linha3[300];
  { GfxRect r = linhaIlhaRet(dx, y, alt);
    superficieItem(r, SP_LINHA_RAIO / r.h, f, a); }
  rostoIlha((GfxRect){ px, y + (alt - SPI_AV) * 0.5f, SPI_AV, SPI_AV },
            am ? am->avatar : c->avatar, c->nome, c->id, vivo, a, agora);
  if (am && am->nTit > 0) {
    larg -= SPI_CAP_W + 18.0f;
    capaIlha(dx, y, alt, am->tit[0].poster[0] ? am->tit[0].poster : am->tit[0].arte, a);
  }
  // WHAT HE IS DOING (screen A, 02/10/2026), from the social model: "Agora · The Bear · T3E4 · faltam 12 min", or
  // "Project Hail Mary · Terminou e gostou · ontem". Without activity, "Ainda sem atividade". The SOURCE (Trakt) is not written
  // here; it stays in the profile.
  if (am && am->nTit > 0) {
    char st[160];
    const SvEvento *e = &am->tit[0];
    socialvis_status(e, st, sizeof st);
    if (vivo) {
      const char *resto = strstr(st, " \xc2\xb7 ");
      snprintf(linha2, sizeof linha2, "%s \xc2\xb7 %s%s", i18n("Agora"), e->titulo,
               resto ? resto : "");
    } else snprintf(linha2, sizeof linha2, "%s \xc2\xb7 %s", e->titulo, st);
  } else snprintf(linha2, sizeof linha2, "%s", i18n("Ainda sem atividade"));
  // THE CHAIN OF WHAT I SENT ("Voce mandou X › viu › gostou") and the bottom storey, in text like the rest of the island: they
  // were colored pills, which the mockup does not have.
  linha3[0] = 0;
  if (cttCadeia[idx]) {
    SvEnviada m;
    if (socialvis_ultima_enviada(c->id, &m)) {
      snprintf(linha3, sizeof linha3, i18n("Você mandou %s"), m.titulo);
      { size_t k = strlen(linha3);
        snprintf(linha3 + k, sizeof linha3 - k, " \xe2\x80\xba %s",
                 socialvis_enviada_rotulo(&m, NULL));
      }
    }
  }
  andaresIlha(tx, y, alt, larg, v, a, c->nome, NULL, linha2, linha3);
  // THE CREATOR BADGE after the name, with the same calculation as andaresIlha (the name takes up to 60 % of the width; the block
  // is centered on the row's height).
  if (rec_selo_pessoa_largura(c->selo) > 0.0f) {
    float bloco = 29.0f + (linha2[0] ? 27.0f : 0.0f) + (linha3[0] ? 22.0f : 0.0f);
    float nw = (float)txtIlha(TXT_ILHA_NOME, c->nome, larg * 0.6f).w;
    if (tx + nw + 12.0f + rec_selo_pessoa_largura(c->selo) <= tx + larg)
      rec_selo_pessoa(tx + nw + 12.0f, y + (alt - bloco) * 0.5f + (29.0f - BADGE_H) * 0.5f + 1.0f, c->selo, a);
  }
}

// EMPTY ACTIVITY: it says what will appear and from where, without promising data that does not exist yet.
static void desenhaAtividadeVazia(float dx, float y0, float a) {
  float x = SP_X + dx + SP_PAD, y = y0 + 8.0f;
  TxtLinha t = txt_linha(TXT_ILHA_NOME, "Nada por aqui ainda", 243, 242, 239, 255);
  txt_desenhar_alpha(t, x, y, a);
  y += (float)t.h + 14.0f;
  txt_bloco(TXT_ILHA_SUB,
      "Quando seus amigos começarem, terminarem ou gostarem de um título, aparece aqui.",
      243, 242, 239, x, y, SP_INTERNO, 27.0f, a * 0.5f, 3);
}

// A FEED ROW (screen B): the face, the poster and three lines: "Marina esta vendo", "The Bear · T3E4" and when. The name and the
// verb are TWO lines of text side by side (the verb is a whole i18n key; a sentence with the name inside it would never be).
// Same surface and same focus as the other rows.
static void desenhaAtvLinha(int i, float dx, float y, float a, Uint32 agora) {
  const SvEvento *e = socialvis_evento(i);
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f, v = focoVisual(f);
  float px = SP_X + dx + SP_PAD, tx = px + SPA_AV + SPI_AV_GAP;
  float larg = SP_X + dx + SP_LINHA_X + SP_LINHA_W - SP_LINHA_PADX - SPA_CAP_W - 18.0f - tx;
  char linha[220], ep[24], q[48], tit[220];
  if (!e) return;
  { GfxRect r = linhaIlhaRet(dx, y, SPA_H);
    superficieItem(r, SP_LINHA_RAIO / r.h, f, a); }
  rostoIlha((GfxRect){ px, y + (SPA_H - SPA_AV) * 0.5f, SPA_AV, SPA_AV },
            e->pessoaAvatar, e->pessoaNome, e->pessoaId, e->acao == SV_AGORA, a, agora);
  { GfxRect c = { SP_X + dx + SP_LINHA_X + SP_LINHA_W - SP_LINHA_PADX - SPA_CAP_W,
                  y + (SPA_H - SPA_CAP_H) * 0.5f, SPA_CAP_W, SPA_CAP_H };
    capaArte(c, e->poster[0] ? e->poster : e->arte, SPA_CAP_RAIO, a); }
  socialvis_ep(e, ep, sizeof ep);
  if (ep[0]) snprintf(tit, sizeof tit, "%s \xc2\xb7 %s", e->titulo, ep);
  else snprintf(tit, sizeof tit, "%s", e->titulo);
  // WHEN, and what the home card would also say: "faltam 12 min", "aos 18 %".
  socialvis_quando(e->quando, q, sizeof q);
  linha[0] = 0;
  if (e->acao == SV_AGORA && e->restanteMin > 0)
    snprintf(linha, sizeof linha, i18n("faltam %d min"), e->restanteMin);
  // THE TRACKER NOTE, when there was one: the row says what the person thought, not only that they watched. (The player's exit,
  // "parou aos 18%", no longer reaches the feed.)
  else if (e->nota > 0)
    snprintf(linha, sizeof linha, i18n("Nota %d/10"), (e->nota + 5) / 10);
  juntar(linha, sizeof linha, q);
  // THE THREE STOREYS ON THE _L SCALE (28 / 22 / 17), centered on the 142 row.
  { float ty = y + (SPA_H - (34.0f + 5.0f + 27.0f + 5.0f + 21.0f)) * 0.5f;
    nomeVerboEst(TXT_ILHA_NOME_L, e->pessoaNome, socialvis_verbo(e), tx, ty, larg, v, a);
    ty += 34.0f + 5.0f;
    txt_desenhar_alpha(txtIlha(TXT_ILHA_SUB_L, tit, larg), tx, ty, a * 0.62f);
    ty += 27.0f + 5.0f;
    if (linha[0]) txt_desenhar_alpha(txtIlha(TXT_ILHA_HORA_L, linha, larg), tx, ty, a * 0.38f); }
}

static void desenhaAgendaVazia(float dx, float y, float a) {
  float cx = SP_X + dx + SP_W * 0.5f;
  TxtLinha t1 = txt_linha(TXT_ILHA_NOME, i18n("Nada a caminho"), 243, 242, 239, 255);
  TxtLinha t2 = txt_linha_corta(TXT_ILHA_SUB, i18n("Siga uma série e os próximos episódios aparecem aqui."),
                                243, 242, 239, 255, SP_INTERNO);
  txt_desenhar_alpha(t1, cx - t1.w * 0.5f, y + 28.0f, a);
  txt_desenhar_alpha(t2, cx - t2.w * 0.5f, y + 74.0f, a * 0.42f);
}

// THE EDIT TABS SHEET: one row per tab that exists, with the eye (turns it on and off) and the up and down arrows. The focus is the
// button kind (full pill in the accent); a turned-off tab stays at 40 %. No spring: the sheet has five rows.
#define SPE_LIN_H 82.0f
#define SPE_BTN   56.0f
#ifdef NV_TOUCH_UI
static void toqueEditarFocar(int i, int b) { editLin = i; editCol = b; }
static void toqueEditarOk(int i, int b) { toqueEditarFocar(i, b); editarAtivar(); }
#endif
static void desenhaEditar(float dx, float a) {
  int ids[SP_ABA_N], n = editIds(ids), i, c;
  float y = SP_LISTA_Y + SP_FOCO_AR + 6.0f, tinta = ajustes_acento_tinta(NULL, NULL, NULL);
#ifdef NV_TOUCH_UI
  float topo = SP_LISTA_Y + SP_FOCO_AR + 6.0f, base = SP_LISTA_BASE;
  float maximo = fmaxf(0, n * SPE_LIN_H + 18 + NV_CTRL_H - (base - topo));
  if (!toquerol_livre(&toqueEditar)) {
    float fim = editLin >= n ? n * SPE_LIN_H + 18 + NV_CTRL_H : (editLin + 1) * SPE_LIN_H;
    toqueEditarOffset = toquerol_clamp(fim - (base - topo), 0, maximo);
  }
  toquerol_vincular(&toqueEditar, (GfxRect){SP_X + dx, topo, SP_W, base - topo}, gfx_escala(),
                   0, maximo, 1, &toqueEditarOffset);
  if (aberto && entrada > .999f && trocaT > .999f) ponteiro_rolagem(toqueEditarRolar);
  gfx_recorte(SP_X + dx, topo, SP_W, base - topo);
  y -= toqueEditarOffset;
#endif
  int tf = ajustes_tinta_foco();
  for (i = 0; i < n; i++) {
    int id = ids[i], lig = abaLiga[id];
    float x0 = SP_X + dx + SP_PAD, xb = SP_X + dx + SP_W - SP_PAD - SPE_BTN * 3.0f - 16.0f;
    float al = lig ? 1.0f : 0.4f;
    TxtLinha t = txt_linha_corta(TXT_ILHA_NOME, i18n(rotuloAba(id)), SPI_FG_R, SPI_FG_G, SPI_FG_B, 255,
                                 xb - x0 - 60.0f);
    gfx_icone((GfxRect){ x0, y + (SPE_LIN_H - 28.0f) * 0.5f, 28.0f, 28.0f }, iconeAba(id), .9f, .9f, .9f, a * al);
    txt_desenhar_alpha(t, x0 + 48.0f, y + (SPE_LIN_H - t.h) * 0.5f, a * al);
    for (c = 0; c < 3; c++) {
      GfxRect r = { xb + (float)c * (SPE_BTN + 8.0f), y + (SPE_LIN_H - SPE_BTN) * 0.5f, SPE_BTN, SPE_BTN };
#ifdef NV_TOUCH_UI
      if (aberto && entrada > .999f && trocaT > .999f) ponteiro_alvo_faixa(r.x, r.y, r.w, r.h, topo, base, toqueEditarFocar, toqueEditarOk, i, c);
#endif
      int foc = (i == editLin && c == editCol);
      float ic = foc ? (float)tf / 255.0f : tinta;
      int sem = (c == 1 && i == 0) || (c == 2 && i == n - 1) || (c == 0 && lig && nLigadas() <= 1);
      botaoSup(r, 0.5f, foc ? 1.0f : 0.0f, a);
      gfx_icone((GfxRect){ r.x + 14.0f, r.y + 14.0f, 28.0f, 28.0f },
                c == 0 ? (lig ? "aj_eye" : "aj_eye-off") : c == 1 ? "aj_arrow-up" : "aj_arrow-down",
                ic, ic, ic, a * (sem ? 0.3f : 1.0f));
    }
    y += SPE_LIN_H;
  }
  { TxtLinha t = txt_linha(TXT_ILHA_SEG, i18n("Concluir"), SPI_FG_R, SPI_FG_G, SPI_FG_B, 255);
    TxtLinha tb = txt_linha(TXT_ILHA_SEG, i18n("Concluir"), tf, tf, tf, 255);
    int foc = editLin >= n;
    float w = (float)t.w + 44.0f;
    GfxRect r = { SP_X + dx + SP_PAD, y + 18.0f, w, NV_CTRL_H };
#ifdef NV_TOUCH_UI
    if (aberto && entrada > .999f && trocaT > .999f) ponteiro_alvo_faixa(r.x, r.y, r.w, r.h, topo, base, toqueEditarFocar, toqueEditarOk, n, 0);
#endif
    botaoSup(r, 0.5f, foc ? 1.0f : 0.0f, a);
    txt_desenhar_alpha(foc ? tb : t, r.x + 22.0f, r.y + (r.h - (float)t.h) * 0.5f, a * (foc ? 1.0f : 0.85f)); }
}

static void desenhaVazio(float dx, float a) {
  float cx = SP_X + dx + SP_W * 0.5f;
  // SIMKL DESTINATION WITHOUT A LINK (issue #110): an empty list changing would be read as "o Plan to Watch esta vazio" (the Plan to
  // Watch list is empty). What is missing is the link, and that is what comes out.
  const char *semSimkl = simkl_aviso_sem_vinculo(ajustes_salvos_no_simkl());
  TxtLinha t1 = txt_linha(TXT_ILHA_NOME, semSimkl ? semSimkl : "Nada salvo por enquanto",
                          243, 242, 239, 255);
  TxtLinha t2 = txt_linha_corta(TXT_ILHA_SUB,
      semSimkl ? "O + salva no Plan to Watch do Simkl, e ele ainda não está vinculado nesta TV."
               : "Aperte + em um filme ou série e ele aparece aqui.",
      243, 242, 239, 255, SP_INTERNO);
  gfx_icone((GfxRect){ cx - 30.0f, listaTopo() + 140.0f, 60.0f, 60.0f },
            "mais", 0.55f, 0.57f, 0.62f, a);
  txt_desenhar_alpha(t1, cx - t1.w * 0.5f, listaTopo() + 232.0f, a);
  txt_desenhar_alpha(t2, cx - t2.w * 0.5f, listaTopo() + 278.0f, a * 0.42f);
}

// 1 = the veil is already on the background (the still copy was painted with it).
static int veuNoFundo;

// The veil uses the RAW ramp and the panel the smoothed one, for the same reason as the side menu: the reference measure for the
// darkening is a straight line, and a block of this size that stops abruptly at the end of the path reads as a cut.
// Whole REAL screen: the veil also goes to the still copy (spainel_fundo), which is painted outside the enlarged layer.
static void veuInteiro(void) {
  ESCALA_REAL_INI();
  gfx_cor((GfxRect){ 0, 0, NV_LAYOUT_REAL_W, 1080.0f }, 0.0f, 0, 0, 0, SP_VEU * entrada);
  ESCALA_REAL_FIM();
}

// THE STILL BACKGROUND. With the whole panel on screen (the entrance has finished), what is behind it, the home darkened
// by the veil, does not change from one frame to the next: there is no focus there, the highlight's trailer is closed while
// the panel is open, and the highlight's art change only happens in the home's drawing. So it is painted ONCE into the
// snapshot FBO (gfx_snap), with the veil on top, and from then on the frame is the copy (a full-screen texture, without SDF)
// plus the panel.
//
// THE WHY, MEASURED in the owner's C9 (24/09/2026): home alone at 60 fps; with the panel open, 52-54 fps, `clr` of 21-30 ms
// on the worst frames (glClear waiting for the GPU to finish the previous one), and fill=4.80x. The whole home, plus a
// full-screen veil, plus the panel, were redrawn every frame to show a still image at 42 % brightness, and gfx.c already
// recorded that two full-screen layers drop the Mali-G71 to ~40 fps.
//
// `podeParar` belongs to the caller (app.c: only on the home, with no menu, detail or another layer in between). `rev` is
// what invalidates the copy: app.c passes cat_revisao, which rises when the bottom rows change. Without FBO, or with the
// panel entering or leaving, `fundo` is drawn directly, as it always was.
//
// THE COPY IS REDONE THREE TIMES IN THE FIRST SECONDS (0.4 s, 1.5 s and 4 s after the first) and then it stays. Home art that
// was still rising when the panel opened (a poster, the highlight's background shortly after startup) would be frozen as a
// skeleton; three extra paintings cost three frames at the previous rhythm, and only on opening.
//
// THE COPY IS ALSO REDONE WHILE ART IS MISSING (owner's report, 03/10: "quando a sidebar social ta aberta, depois de um tempo
// a home some e so volta quando eu fecho"). Still, the home is not drawn, so its art cools in the cache and is the first to
// be evicted when the panel's covers and faces come in. Until then the copy holds the image. But the first republish of the
// catalog (Continuar assistindo redone, sync) raises cat_revisao, the copy is repainted with the cache without the home's
// art, and it stayed that way: the requests of that single frame expired (stale request, tex_cache.c) and nothing else
// repainted. REPRODUCED in tests/spainel_fundo_tempo.sh: new art in the cache + republish = 60 % -> 3 % of content in the
// home strip. Now, if the painting had a request without texture (tex_n_falta), it is redone every SP_FUNDO_FALTA_MS, below
// the 200 ms that make a request expire, until it comes out whole, with a cap for art that never arrives.
static const Uint32 SP_FUNDO_REFAZ_MS[] = { 400, 1500, 4000 };
#define SP_FUNDO_FALTA_MS   150
#define SP_FUNDO_FALTA_MAX  80     /* ~12 s de tentativas por invalidacao */
void spainel_fundo(int podeParar, unsigned rev, void (*fundo)(void *), void *ctx) {
  static int pronto, refeitas, faltou, tentativas, copiaPreta;
#ifdef NV_TOUCH_UI
  static float fundoW, fundoH;
  static unsigned fundoGeracao;
  if (fundoW != NV_LAYOUT_REAL_W || fundoH != NV_LAYOUT_REAL_H || fundoGeracao != gfx_snap_geracao()) {
    pronto = refeitas = faltou = tentativas = copiaPreta = 0;
    fundoW = NV_LAYOUT_REAL_W; fundoH = NV_LAYOUT_REAL_H;
  }
#endif
  static unsigned revPronto;
  static Uint32 desde, pintadoEm;
  int parado = podeParar && aberto && entrada >= 0.999f && gfx_snap_ok();
  const char *motivo = "";
  if (!parado) { pronto = 0; refeitas = 0; faltou = 0; tentativas = 0; }
  // The copy came out black (see gfx_snap_vazio): while the panel stays open, the home is drawn directly, as before the still
  // background.
  if (!aberto) copiaPreta = 0;
  if (copiaPreta) parado = 0;
  else if (rev != revPronto && pronto) {
    // THE REPAINT TIMES RESTART ON EACH REPUBLISH (owner's report, 05/10, on the TCL: the home kept disappearing with the panel
    // open). The home has ENTRANCE animations tied to the clock: art that arrives fades in for 220 ms (revela_arte), and a new row
    // rises with a delay per column (revela_entra, up to ~1 s). The republish of a catalog that was already open (Continuar
    // assistindo redone every 10 min, sync) paints the copy IN THE FRAME WHERE THIS STARTS: poster at opacity 0, and `faltou`
    // stays 0 because the texture exists. The three repaints at 0.4/1.5/4 s were only worth it for the FIRST copy of the panel;
    // after them the copy kept the row faded out until the panel closed. Reproduced in tests/spainel_fundo_tempo.sh (blank posters
    // in the home's bottom row after republishing, with faltou=0 on the [spainel] line below).
    pronto = 0; tentativas = 0; refeitas = 0; motivo = "revisao";
  }
  else if (rev != revPronto) { pronto = 0; tentativas = 0; }
  else if (pronto && faltou && tentativas < SP_FUNDO_FALTA_MAX &&
           SDL_GetTicks() - pintadoEm >= SP_FUNDO_FALTA_MS) {
    pronto = 0;
    tentativas++;
    motivo = "arte faltando";
  }
  else if (pronto && refeitas < (int)(sizeof SP_FUNDO_REFAZ_MS / sizeof *SP_FUNDO_REFAZ_MS) &&
           SDL_GetTicks() - desde >= SP_FUNDO_REFAZ_MS[refeitas]) {
    pronto = 0;
    refeitas++;
    motivo = "tempo";
  }
  if (parado && !pronto && !motivo[0]) motivo = "abertura";
  veuNoFundo = parado;
  if (parado && pronto) { home_fileiras_vistas(SDL_GetTicks()); gfx_snap_desenhar(); return; }
  if (parado) {
    gfx_snap_comecar();
    gfx_sem_recorte();
    glClearColor(NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
  }
  { unsigned faltas0 = tex_n_falta;
    if (fundo) fundo(ctx);
    faltou = tex_n_falta != faltas0; }
  // ONE LINE PER REPAINT (the "art missing" ones can be 80 per republish: the first and the last are printed). It is what says
  // when and why the copy of the home behind was redone, and whether it came out whole (faltou=0).
  if (parado && motivo[0] && (motivo[0] != 'a' || motivo[1] != 'r' || tentativas == 1 ||
                              tentativas == SP_FUNDO_FALTA_MAX)) {
    printf("[spainel] fundo repintado: motivo=%s rev=%u faltou=%d por-tempo=%d tentativas=%d%s\n",
           motivo, rev, faltou, refeitas, tentativas,
           tentativas == SP_FUNDO_FALTA_MAX && faltou ? " (DESISTIU: arte ainda faltando)" : "");
    fflush(stdout);
  }
  if (parado) {
    int mx = 0;
    veuInteiro();
    gfx_sem_recorte();
    if (gfx_snap_vazio(&mx)) {
      copiaPreta = 1;
      printf("[spainel] copia parada saiu PRETA (max=%d): desenhando a home direto\n", mx);
      fflush(stdout);
    }
    gfx_snap_terminar();
#ifdef NV_TOUCH_UI
    fundoGeracao = gfx_snap_geracao();
#endif
    if (copiaPreta) { veuNoFundo = 0; pronto = 0; if (fundo) fundo(ctx); return; }
    gfx_snap_desenhar();
    if (!refeitas) desde = SDL_GetTicks();
    pintadoEm = SDL_GetTicks();
    pronto = 1;
    revPronto = rev;
    fundosPintados++;
  }
}

// THE MORPH CLIP. Born from the island, the panel is a rectangle that grows from the pill to SP_X/SP_W; the content sits in its
// FINAL place and appears inside the rectangle, without being scaled (no new texture, no FBO: the same drawing as always, with
// a clip). Every clip inside the panel goes through here, so nothing leaks out of the rectangle while it grows.
static int morfOn;
static GfxRect morfR;
static void spRecorte(float x, float y, float w, float h) {
  if (morfOn) {
    float x1 = x + w, y1 = y + h, mx1 = morfR.x + morfR.w, my1 = morfR.y + morfR.h;
    if (x < morfR.x) x = morfR.x;
    if (y < morfR.y) y = morfR.y;
    if (x1 > mx1) x1 = mx1;
    if (y1 > my1) y1 = my1;
    w = x1 - x; h = y1 - y;
  }
  gfx_recorte(x, y, w, h);
}
#define gfx_recorte spRecorte

static void desenharPainel(Uint32 agora);
static void spainel_desenharCorpo_(Uint32 agora);
// Enlarged layer (escala.h): the body draws in the virtual screen.
void spainel_desenhar(Uint32 agora) {
  { ESCALA_INI();
    spainel_desenharCorpo_(agora);
    ESCALA_FIM(); }
  reacao_painel_desenhar(agora);   // 'Ja assisti' -> 'O que achou?' (reacao.h)
}
static void spainel_desenharCorpo_(Uint32 agora) {
  desenharPainel(agora);
  if (entrada < 0.002f) return;
  // ON TOP OF EVERYTHING IN THE PANEL: the open choice and the name keyboard.
  desenhaPop(entrada);
  if (tecladoPara) teclado_desenhar(agora);
}

// POINTER (#99) ON THE TITLE LIST. The title under the cursor gets focus through the same variable as the arrows; the click's OK
// follows the usual path (open; held, the poster menu).
static void ponteiroTitulo(int i, int b) {
  (void)b;
  if (!aberto || pop || tecladoPara || aba == SP_ABA_SOCIAL || editando || i < 0 || i >= nLinhas) return;
  foco = i;
}

static void desenharPainel(Uint32 agora) {
  float a = entrada, x, y, xp, xl, al;
  int i;
  char buf[160];
  GfxRect forma = { SP_X, SP_Y, SP_W, SP_H };
  float raioForma = SP_RAIO / SP_W;
  morfOn = 0;
  spPont = 0;
  if (entrada < 0.002f) return;
  spPont = entrada > 0.999f && trocaT >= 0.999f && spPontVale();

  // It enters sliding from the RIGHT EDGE. `x` is the offset: at a=0 the panel is entirely off screen.
  x = (1.0f - a) * (NV_TELA_W - SP_X);
  // ...or IS BORN FROM THE ISLAND: the rectangle goes from the pill (origin) to the panel, the radius in pixels from half the pill's
  // height to that of the panel, and the content enters in the second half. Reduced animations: the entrance is already 0 or 1 (anim.h).
  if (deIlha) {
    GfxRect o = (aberto || !destinoOk) ? origem : destino;
    float e = entradaP < 0.0f ? 0.0f : entradaP;   // the spring already has the bounce (movimento.h)
    float rFim = raioForma * SP_H, rIni = o.h * 0.5f, ec = e > 1.0f ? 1.0f : e;
    forma.x = o.x + (SP_X - o.x) * e;  forma.y = o.y + (SP_Y - o.y) * e;
    forma.w = o.w + (SP_W - o.w) * e;  forma.h = o.h + (SP_H - o.h) * e;
    raioForma = (rIni + (rFim - rIni) * ec) / (forma.h > 1.0f ? forma.h : 1.0f);
    x = 0.0f;
    a = (entrada - 0.45f) / 0.55f;
    a = a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
    morfOn = entrada < 0.999f;
    morfR = forma;
  }
  // With the still background, the veil is already in the copy (spainel_fundo).
  //
  // THE VEIL STAYS WHOLE, and not only around the panel. I tried bands around it (the panel is 94 % opaque, the veil under it is
  // almost all waste): the edge of every gfx_cor is smoothed by ~0.6 % of the rectangle's HEIGHT, and on a full-screen band that
  // is ~6 px of half-veil glued to the outline of the panel, a light thread in the pixel-by-pixel comparison. With the still
  // background the veil costs nothing per frame anymore; what remains is the entrance, the exit and the panel over other screens.
  if (!veuNoFundo) veuInteiro();
  gfx_vidro_cobrir();   // the veil covers the home glass drawn before: the island frosts
  // Dark, neutral floating panel: the veil separates the layer from the content without a colored decorative light competing
  // with posters and badges.
  { GfxRect p = { SP_X + x, SP_Y, SP_W, SP_H };
    float as = a;
    const int vid = ajustes_vidro();
    if (deIlha) { p = forma; as = entrada > 0.08f ? 1.0f : entrada / 0.08f; }
    // THE PANEL IS AN ISLAND (Glass UI, mockup screen 3), in the material of the Fontes sheet: short shadow, glass core
    // (gfx_vidro_folha) or solid, and a wide, faint light in the top corner. No ring. Born from the clock pill, the shape is the
    // same, only the rectangle changes.
    gfx_sombra_sob((GfxRect){ p.x - 18.0f, p.y - 8.0f, p.w + 36.0f, p.h + 40.0f }, 1.0f, 0, 0.5f,
                   0, 0, 0, .38f * as, p, raioForma * p.h, vid ? 0.0f : .98f * as);
    if (vid) gfx_vidro_folha(p, raioForma, as);
    else gfx_cor(p, raioForma, .071f, .075f, .086f, .98f * as);
    if (!vid) gfx_luz_canto(p, raioForma, p.w * .25f, -p.h * .25f, p.w * .9f, 1, 1, 1, .04f * as);
  }

  // Everything from here down is held by the panel: without the clip, the scrolled list would draw over the header and below the
  // bottom edge.
  gfx_recorte(SP_X + x, SP_Y, SP_W, SP_H);

  // THE MOCKUP HEADER (".kick" + ".ttl" + ".dsc"): the tab's summary in small spaced uppercase at 45 %, "Social" in 40 bold below
  // it (the mockup's close button was removed at the owner's request, 03/10). It was the loose count on the right of the tabs and no
  // title: the panel did not say its own name (owner, 02/10, comparing with the mockup). The PARTS go through i18n; the join does not
  // (see metaTexto).
  // recomenda_n() AND NOT nRecs: with the consent question on screen the local list is empty on purpose, and writing "0 recomendações"
  // beside a tab with the badge at 2 would be the panel contradicting itself within two centimeters.
  if (aba == SP_ABA_SOCIAL) {
    int n = recomenda_n(), np = recomenda_n_pedidos();
    if (np == 1) snprintf(buf, sizeof buf, "%s", i18n("1 pedido de amizade"));
    else if (np > 1) snprintf(buf, sizeof buf, i18n("%d pedidos de amizade"), np);
    else snprintf(buf, sizeof buf, "%d %s", n,
                  i18n(n == 1 ? "recomendação" : "recomendações"));
  }
  else if (aba == SP_ABA_ATIVIDADE) {
    int nv = socialvis_n_ao_vivo();
    if (nv > 0) snprintf(buf, sizeof buf, "%d %s", nv, i18n("assistindo agora"));
    else {
      // Without anyone live, how many friends there are; without friends in the model (the feed may come only from recommendations), the
      // tab's name. "0 amigos" above a full list would be the panel contradicting itself.
      int na = socialvis_n_amigos();
      if (na > 0) snprintf(buf, sizeof buf, "%d %s", na, i18n(na == 1 ? "amigo" : "amigos"));
      else snprintf(buf, sizeof buf, "%s", i18n("Atividade"));
    }
  }
  else if (aba == SP_ABA_AVISOS) {
    int n = avisos_lista_n(), nv = avisos_n_novos();
    if (nv > 0) snprintf(buf, sizeof buf, i18n("%d avisos · %d novos"), n, nv);
    else snprintf(buf, sizeof buf, "%d %s", n, i18n(n == 1 ? "aviso" : "avisos"));
  }
  else if (aba == SP_ABA_AGENDA) {
    if (nAg == 0) snprintf(buf, sizeof buf, "%s", i18n("Agenda"));
    else if (nAg == 1) snprintf(buf, sizeof buf, "%s", i18n("1 próximo episódio"));
    else snprintf(buf, sizeof buf, i18n("%d próximos episódios"), nAg);
  }
  else if (nCont > 0) {
    snprintf(buf, sizeof buf, "%d %s \xc2\xb7 %d %s", nLinhas,
             i18n(nLinhas == 1 ? "título" : "títulos"),
             nCont, i18n("para retomar"));
  }
  else snprintf(buf, sizeof buf, "%d %s", nLinhas, i18n(nLinhas == 1 ? "título" : "títulos"));
  if (editando) snprintf(buf, sizeof buf, "%s", i18n("Ligue ou desligue as abas e mude a ordem."));
  xp = x;
  // THE TAB SWITCH (and to/from the Edit sheet). `tt` is the body's spring, `ft` the short fade (it disappears in the first half of the
  // slide). The new summary and title enter from the side of the new tab, the old title leaves to the other side; only alpha and
  // position, the text rows stay in the text.c cache.
  { float tt = trocaT, ft = anim_clamp(tt / 0.55f, 0.0f, 1.0f);
    caixaAltaIlha(buf, SPI_FG_R, SPI_FG_G, SPI_FG_B,
                  SP_X + x + SP_PAD + (float)trocaDir * SP_TITULO_DESLIZE * 0.5f * (1.0f - tt),
                  SP_KICK_Y, a * 0.45f * ft);
    // O que vem abaixo (barra de opcoes e lista) entra deslizando.
    xl = (float)trocaDir * SP_TROCA_DESLIZE * (1.0f - tt);
    al = ft; }
  // THE LARGE TITLE IS THE OPEN TAB (owner's request, 07/10); the tabs, compact, stay on the same line, to the right. The title gives
  // way if the language makes it long.
  { float maxT = SP_W - SP_ABAS_X - SP_PAD - abasLargura(0) - 28.0f;
    TxtLinha t = txt_linha_corta(TXT_ILHA_TITULO,
                                 editando ? i18n("Editar abas") : i18n(rotuloAba(aba)),
                                 SPI_FG_R, SPI_FG_G, SPI_FG_B, 255, editando ? SP_INTERNO : maxT);
    { float tt = trocaT;
      if (tt < 0.999f && tituloAnt[0]) {
        TxtLinha o = txt_linha_corta(TXT_ILHA_TITULO, tituloAnt, SPI_FG_R, SPI_FG_G, SPI_FG_B, 255, maxT);
        float fo = 1.0f - anim_clamp(tt / 0.35f, 0.0f, 1.0f);
        if (fo > 0.0f) txt_desenhar_alpha(o, SP_X + x + SP_PAD - (float)trocaDir * SP_TITULO_DESLIZE * tt,
                                          SP_TIT_Y, a * fo);
      }
      txt_desenhar_alpha(t, SP_X + x + SP_PAD + (float)trocaDir * SP_TITULO_DESLIZE * (1.0f - tt),
                         SP_TIT_Y, a * anim_clamp((tt - 0.2f) / 0.5f, 0.0f, 1.0f)); }
    if (temAbas() && !editando) desenhaAbas(x, a, SP_W - SP_ABAS_X - SP_PAD - (float)t.w - 28.0f); }
  x = xp + xl; a *= al;   // from there down is the body, which slides on the switch
  if (editando) { desenhaEditar(x, a); gfx_sem_recorte(); return; }
#ifdef NV_TOUCH_UI
  toquerol_vincular(&toquePainel, (GfxRect){SP_X + x, listaTopo(), SP_W, SP_LISTA_BASE - listaTopo()},
                   gfx_escala(), 0, toquePainelMax(), 1, &scrollY);
  if (spPont || (telefoneui_ativo() && aberto && !pop && !tecladoPara && !editando && ctx_inline_painel_ativo()))
    ponteiro_rolagem(toquePainelRolar);
#endif
  if (temBarra()) desenhaBarra(x, a);

  if (aba == SP_ABA_ATIVIDADE) {
    gfx_recorte(SP_X + xp, listaTopo(), SP_W, SP_LISTA_BASE - listaTopo());
    y = listaTopo() + SP_FOCO_AR - scrollY;
    if (nAtv == 0) desenhaAtividadeVazia(x, y, a);
    for (i = 0; i < nAtv; i++) {
      float cab = atvAntes(i);
      if (cab > 0.0f) {
        if (y + cab >= listaTopo() && y <= SP_LISTA_BASE)
          desenhaSecao(SP_X + x, y, atvRot[i], a, i == 0);
        y += cab;
      }
      if (y + SPA_H >= listaTopo() && y <= SP_LISTA_BASE) {
        if (spPont) ponteiro_alvo_faixa(SP_X + x + SP_LINHA_X, y, SP_LINHA_W, SPA_H, listaTopo(), SP_LISTA_BASE,
                                        ponteiroLinhaAba, NULL, i, 0);
        desenhaAtvLinha(i, x, y, a, agora);
      }
      y += SPA_H + SPS_GAP;
    }
    gfx_sem_recorte();
    return;
  }
  if (aba == SP_ABA_AGENDA) {
    gfx_recorte(SP_X + xp, listaTopo(), SP_W, SP_LISTA_BASE - listaTopo());
    y = listaTopo() + SP_FOCO_AR - scrollY;
    if (nAg == 0) desenhaAgendaVazia(x, y, a);
    // THE PARTS OF THE AGENDA SCREEN (agendaui.c): timeline with a dot per episode, group header (Hoje / Esta semana / Mais tarde), row
    // with art, name, "Qui 17 · T2 E4 · rede" and the bell. Same code, one list.
    if (nAg > 0) {
      float lsX = SP_X + x + SP_LINHA_X;
      agendaui_painel_fio(lsX, listaTopo(), SP_LISTA_BASE - listaTopo(), y + 10.0f,
                          y + topoDe(nAg) - 10.0f - 10.0f);
      for (i = 0; i < nAg; i++) {
        float cab = agAntes(i);
        if (cab > 0.0f) {
          if (y + cab >= listaTopo() && y <= SP_LISTA_BASE)
            agendaui_painel_grupo(lsX, SP_LINHA_W, agendaui_painel_grupo_de(agenda_lista(agIdx[i])), y);
          y += cab;
        }
        if (spPont && y + SPAG_H >= listaTopo() && y <= SP_LISTA_BASE)
          ponteiro_alvo_faixa(lsX, y, SP_LINHA_W, SPAG_H, listaTopo(), SP_LISTA_BASE, ponteiroLinhaAba, NULL, i, 0);
        if (y + SPAG_H >= listaTopo() && y <= SP_LISTA_BASE)
          agendaui_painel_linha(lsX, SP_LINHA_W, agenda_lista(agIdx[i]), y,
                                (i < SP_MAX) ? focoVisual(animFoco[i]) : 0.0f);
        y += SPAG_H;
      }
    }
    y = listaTopo() + SP_FOCO_AR - scrollY + topoDe(nAg);
    if (y + SPS_H_ACAO >= listaTopo() && y <= SP_LISTA_BASE) {
      if (spPont) ponteiro_alvo_faixa(SP_X + x + SP_LINHA_X, y, SP_LINHA_W, SPS_H_ACAO, listaTopo(), SP_LISTA_BASE,
                                      ponteiroLinhaAba, NULL, nAg, 0);
      desenhaBotaoLinha(nAg, x, y, SPS_H_ACAO, a, i18n("Abrir a agenda completa"), NULL, "aj_calendar", 1);
    }
    gfx_sem_recorte();
    return;
  }
  if (aba == SP_ABA_AVISOS) {
    gfx_recorte(SP_X + xp, listaTopo(), SP_W, SP_LISTA_BASE - listaTopo());
    avisos_lista_desenhar_ptr(SP_X + x + SP_LINHA_X, listaTopo() + SP_FOCO_AR - scrollY, SP_LINHA_W, a, foco,
                              spPont ? ponteiroLinhaAba : NULL, listaTopo(), SP_LISTA_BASE);
    gfx_sem_recorte();
    return;
  }

  if (aba == SP_ABA_SOCIAL) {
    gfx_recorte(SP_X + xp, listaTopo(), SP_W, SP_LISTA_BASE - listaTopo());
    y = listaTopo() + SP_FOCO_AR - scrollY;
    // THE TEXT BLOCK SCROLLS WITH THE LIST, and does not stay stuck at the top: it explains the list right below it, and a fixed text with
    // rows passing under it would read as two stacked screens.
    if (consentindo())    desenhaConsentimento(x, y, a);
    else if (perguntandoAlcance()) desenhaAlcancePergunta(x, y, a);
    y += socialTopo();
    for (i = 0; i < nSocial; i++) {
      float alt = socialAlt(i);
      float cab = socialAntes(i);
      if (cab > 0.0f) {
        // Only the suggestions section has a label; the switch's gap is silent.
        if (social[i].tipo == SPS_PEDIDO && y + cab >= listaTopo() && y <= SP_LISTA_BASE) {
          char rotPed[96];
          snprintf(rotPed, sizeof rotPed, i18n("Pedidos de amizade (%d)"), nPeds);
          desenhaSecaoAcento(SP_X + x, y, rotPed, a, cab < SP_SECAO_H - 0.5f);
        }
        if ((social[i].tipo == SPS_SUG || social[i].tipo == SPS_AMIGO || social[i].tipo == SPS_NOME ||
             spsConta(social[i].tipo)) &&
            y + cab >= listaTopo() && y <= SP_LISTA_BASE)
          desenhaSecaoN(SP_X + x, y,
                       social[i].tipo == SPS_SUG ? nSugs : social[i].tipo == SPS_AMIGO ? nCtts : 0,
                       social[i].tipo == SPS_NOME ? "Você para os outros"
                       : spsConta(social[i].tipo) ? "Contas ligadas"
                       : social[i].tipo == SPS_SUG ? "Pessoas que você talvez conheça"
                                                 : "Seus amigos", a, cab < SP_SECAO_H - 0.5f);
        // By person: the name of whoever sent it opens their group.
        if (social[i].tipo == SPS_REC && y + cab >= listaTopo() && y <= SP_LISTA_BASE)
          desenhaSecao(SP_X + x, y, recVista[social[i].idx] ? "Assistidas"
                                                             : recs[social[i].idx].deNome,
                       a, cab < SP_SECAO_H - 0.5f);
        y += cab;
      }
      // Outside the window it costs no text or texture: same reason as the Salvos list just below.
      { float yv = y, av = alt;
        if (spsConta(social[i].tipo)) { av = SPS_H_CONTAS; if (i > 0 && spsConta(social[i - 1].tipo)) yv -= SPS_H_CONTAS; }
      if (yv + av >= listaTopo() && yv <= SP_LISTA_BASE) {
        // Phone multi-action rows register their exact controls in the draw
        // helper; the whole-row Return would select the previous column.
        if (spPont && !spsConta(social[i].tipo) &&
            !(telefoneui_ativo() && (social[i].tipo == SPS_PEDIDO || social[i].tipo == SPS_ALCANCE)))
          ponteiro_alvo_faixa(SP_X + x + SP_LINHA_X, y, SP_LINHA_W, alt, listaTopo(), SP_LISTA_BASE,
                              ponteiroLinhaAba, NULL, i, 0);
        switch (social[i].tipo) {
          case SPS_REC: desenhaRecLinha(i, social[i].idx, x, y, a, agora); break;
          case SPS_SUG: desenhaSugLinha(i, social[i].idx, x, y, a, agora); break;
          case SPS_PEDIDO: desenhaPedidoLinha(i, social[i].idx, x, y, a, agora); break;
          case SPS_AMIGO: desenhaAmigoLinha(i, social[i].idx, x, y, a, agora); break;
          case SPS_ENCONTRAR:
          case SPS_ADICIONAR:
            desenhaPorta(i, x, y, alt, a);
            break;
          case SPS_MAIS:
            desenhaBotaoLinha(i, x, y, alt, a, "Ver mais pessoas", NULL, NULL, 0);
            break;
          case SPS_APARECER:
            // NAO e desenhaBotaoLinha, e a diferenca e o ponto todo desta
            // linha. Ver a nota longa em desenhaAparecer.
            desenhaAparecer(i, x, y, alt, a);
            break;
          case SPS_CONSENT_SIM:
            desenhaBotaoLinha(i, x, y, alt, a, "Sim, pode me mostrar", NULL, NULL, 1);
            break;
          case SPS_ALC_0:
            desenhaBotaoLinha(i, x, y, alt, a, "Ninguém", NULL, NULL, 0);
            break;
          case SPS_ALC_1:
            desenhaBotaoLinha(i, x, y, alt, a, "Só meus amigos", NULL, NULL, 1);
            break;
          case SPS_ALC_2:
            desenhaBotaoLinha(i, x, y, alt, a, "Amigos e amigos deles", NULL, NULL, 0);
            break;
#if SP_V2
          case SPS_ALCANCE: desenhaAlcanceSeg(i, x, y, alt, a); break;
          case SPS_NOME: desenhaPrevia(i, x, y, alt, a, agora); break;
          case SPS_IDENT:
          case SPS_SIMKL:
          case SPS_LETTERBOXD:
            desenhaConta(i, x, y, alt, a, agora);
            break;
#endif   // sem SP_V2 essas linhas nem existem (reconstruirSocial)
          default:
            desenhaBotaoLinha(i, x, y, alt, a, "Não, não quero aparecer", NULL, NULL, 0);
            break;
        }
      }
      }
      y += alt + SPS_GAP;
    }
    gfx_sem_recorte();
    return;
  }

  if (nLinhas == 0) { desenhaVazio(x, a); gfx_sem_recorte(); return; }

  // The list scrolls inside its own window, with a second clip: the header stays outside it and so is never covered by a card rising.
  gfx_recorte(SP_X + xp, listaTopo(), SP_W, SP_LISTA_BASE - listaTopo());
  y = listaTopo() + SP_FOCO_AR - scrollY;

  // THE SECTION LABELS, where montarLayout put the pos. The empty category carries the hint on how to put something in it, in place of
  // the cells it does not have yet. With an open title, the sections BELOW it move down together with the rows (the same `extra` of the
  // row loop); without this the label ("Nao comecados") stayed in the closed position, over the open card.
  { int exs = expIdx();
    float extras = exs >= 0 ? (sorg_estilo() == SORG_ESTILO_LISTA ? expExtra() : expExtraBloco()) : 0.0f;
  for (i = 0; i < nSecoes; i++) {
    float sy = y + secoes[i].y + (exs >= 0 && secoes[i].y > linhas[exs].ly ? extras : 0.0f);
    float sa = secaoAlt(secoes[i].y <= 0.0f);
    float sh = sa + (secoes[i].vazia ? SP_VAZIA_H : 0.0f);
    if (sy + sh < listaTopo() || sy > SP_LISTA_BASE) continue;
    desenhaSecao(SP_X + x, sy, secoes[i].rot, a, secoes[i].y <= 0.0f);
    if (secoes[i].vazia) {
      TxtLinha t = txtIlha(TXT_ILHA_SUB,
          "Vazia. Segure OK num título e escolha \xe2\x80\x9cMover para categoria\xe2\x80\x9d.",
          SP_INTERNO);
      txt_desenhar_alpha(t, SP_X + x + SP_PAD, sy + sa + 6.0f, a * 0.5f);
    }
  } }
  { int estilo = sorg_estilo();
    int ex = expIdx();
    int lista = estilo == SORG_ESTILO_LISTA;
    float extra = ex >= 0 ? (lista ? expExtra() : expExtraBloco()) : 0.0f;
    for (i = 0; i < nLinhas; i++) {
      float cy = y + linhas[i].ly +
                 (ex >= 0 && (lista ? i > ex : linhas[i].fila > linhas[ex].fila) ? extra : 0.0f);
      // Outside the window it costs no text or texture: in a list of 200 titles, rasterizing the 195 invisible ones would exceed text.c's
      // per-frame row budget, and the visible ones would come out BLANK (see ctxmenu.c).
      if (cy + linhas[i].lh < listaTopo() || cy > SP_LISTA_BASE) continue;
      { GfxRect ra = lista ? linhaIlhaRet(x, cy, linhas[i].lh)
                           : (GfxRect){ SP_X + x + SP_PAD + linhas[i].lx, cy, linhas[i].lw, linhas[i].lh };
#ifdef NV_TOUCH_UI
        if (!telefoneui_ativo() || !ctx_inline_painel_ativo())
#endif
        ponteiro_alvo_faixa(ra.x, ra.y, ra.w, ra.h, listaTopo(), SP_LISTA_BASE, ponteiroTitulo, NULL, i, 0); }
      if (estilo == SORG_ESTILO_GRADE) desenhaCelulaGrade(i, x, cy, a);
      else if (estilo == SORG_ESTILO_PAISAGEM) desenhaCelulaPaisagem(i, x, cy, a);
      else desenhaLinha(i, x, cy, a);
    }
    if (ex >= 0 && !lista) {
      float passo = estilo == SORG_ESTILO_GRADE ? SPG_PASSO : SPP_PASSO;
      desenhaBlocoAberto(ex, x, y + linhas[ex].ly + passo - 12.0f, a);
    } }

  gfx_sem_recorte();
}

const char *spainel_foco_social(void) {
  if (aba != SP_ABA_SOCIAL || foco < 0 || foco >= nSocial) return "";
  switch (social[foco].tipo) {
    case SPS_PEDIDO: return "pedido";
    case SPS_ENCONTRAR: return "encontrar";
    case SPS_ADICIONAR: return "adicionar";
    case SPS_NOME: return "previa";
    case SPS_ALCANCE: return "alcance";
    case SPS_IDENT: return "trakt";
    case SPS_SIMKL: return "simkl";
    case SPS_LETTERBOXD: return "letterboxd";
    case SPS_APARECER: return "aparecer";
    case SPS_AMIGO: return "amigo";
    case SPS_REC: return "rec";
    case SPS_SUG: return "sug";
    case SPS_MAIS: return "mais";
    default: return "outra";
  }
}

int spainel_n_continuar(void) { if (listaVelha()) reconstruir(); return nCont; }
