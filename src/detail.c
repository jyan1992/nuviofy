#include "imdbnota.h"
// Title detail screen, in the layout of the WEB APP (LOGGED-IN session).
//
// The port started by copying the Apple TV app, and each piece of that inheritance was
// given back as the web was MEASURED. What was left of it until now was everything
// below the fold: season pills of 236x63, episode card with the text BELOW the
// thumbnail, and the "Trailers", "Como assistir" and "Sobre" sections. None of that
// exists on the web. What does exist, measured at 1920x1080 on the series "Silo" with
// the owner's profile:
//
//   1. The screen is ONE scrollable document 2144px tall. The hero occupies the first
//      1080 and SCROLLS along with it: there is no fixed header or centered logo at the
//      top. Going down does not "stretch" anything, it just scrolls.
//   2. There are four sections: season tabs (269x80), episode row (640x422 cards with
//      the text INSIDE the thumbnail), information tabs ("Criador e elenco | Avaliacoes |
//      Mais como este | Trailer") and the cast row (140 round avatar).
//   3. Scrolling brings the top of the focused group to 33% of the usable height (40% on
//      the information tabs). This is in the web source (DETAIL_ROW_FOCUS_TARGET) and was
//      checked by measuring scrollTop on the four groups.
//   4. When scrolling, the background art does NOT blur: it goes to 15% opacity in 0.8s.
//      The gaussian blur came from the Apple TV app.
#define NV_TXT_TELA   // NV_TELA_W/H = virtual screen of the text scale (escala.h)
#include "escala.h"
#include "detail.h"
#include "biblioteca.h"
#include "detail_acoes.h"
#include "focoprof.h"
#include "posterprov.h"
#include "episodios.h"
#include "fontepref.h"
#include "idioma.h"
#include "ctxmenu.h"
#include "ctxlista.h"
#include "ilha.h"
#include "idiomacod.h"
#include "badges.h"
#include "marco.h"
#include "titulotempo.h"
static TituloTempo detalheTempo;
#include "ajustes.h"
#include "parental.h"   // Casa (2026-12-15): issue #4
#include "home.h"
#include "extras.h"
#include "trailer.h"
#include "trailerimdb.h"
#include "trailerytb.h"   // Casa: YouTube dentro do app
#include "trailerapple.h"
#include "trailerfonte.h"
#include "player.h"
#include "agenda.h"
#include "agendaui.h"
#include "vistoep.h"
#include "pessoa.h"
#include "streams.h"
#include "descoberta.h"
#include "diretor.h"
#include "gfx.h"
#include "botoes.h"
#include "vertudo.h"
#include "text.h"
#include "sinopse.h"
#include "tex_cache.h"
#include "focus.h"
#include "anim.h"
#include "trailercinema.h"
#include "revela.h"
#include "textogate.h"
#include "layout.h"
#include "corviva.h"
#include "trocaarte.h"
#include "telefoneui.h"
#include "detmais.h"
#include "catalogo.h"
#include "artehero.h"
#include "recomenda.h"
#include "reacao.h"
#include "recenviar.h"
#include "serieaud.h"
#include "seriefrases.h"
#include "fundo.h"
#include "notasui.h"
#include "polegar.h"   // Casa (2026-12-18): the green thumb is the average of the ratings
#include "musica.h"
#include "seloidade.h"   // Casa (2026-12-15): item 52, graphic age badge and descriptor icons
#include "musicaui.h"
#include "qrtex.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include "ponteiro.h"
#include "rolagemtoque.h"
#include "plrui.h"
#include "avisodisp.h"
#include "svdesenho.h"
#include "amigostitulo.h"
#include "amigostitulo_ui.h"
#include "temporadas_grafico.h"
#include "detrotulo.h"
static void ponteiroDetalhe(int r, int c);   // ponteiro do Magic Remote (#99)
static int moverFileira(int dy);
static void heroReiniciar(void);

static int detalheRetrato(void) {
#ifdef NV_TOUCH_UI
  return telefoneui_ativo() && NV_TELA_W < NV_TELA_H;
#else
  return 0;
#endif
}
static float larguraTextoHero(void) {
  return detalheRetrato() ? fminf(NV_DETW2_TEXTO_W, NV_TELA_W - 192.0f) : NV_DETW2_TEXTO_W;
}
static float larguraLogoHero(void) {
  return detalheRetrato() ? fminf(NV_DETW_LOGO_MAXW, larguraTextoHero()) : NV_DETW_LOGO_MAXW;
}
// Casa (2026-12-18): a title with no logo (Report) had its name in the small meta font at the top of the empty
// logo slot, against the "never small text" rule. Now it stands big on the logo's base, like the home hero: one
// TXT_TITULO1 line when it fits, otherwise up to two TXT_TITULO2 lines as wide as the synopsis. Returns the
// block height; alpha 0 only measures. The format depends only on the name and the widths, never on the space
// left above (it slides when the schedule or resume line appears): the text must not change size mid-motion.
static float nomeGrandeDesenhar(const char *nome, float x, float base, float alpha) {
  const float w1 = larguraLogoHero();
  if ((float)txt_largura(TXT_TITULO1, nome) <= w1) {
    TxtLinha t = txt_linha_corta(TXT_TITULO1, nome, 255, 255, 255, 255, w1);
    if (alpha > 0.0f) txt_desenhar_alpha(t, x, base - (float)t.h, alpha);
    return (float)t.h;
  }
  const float tw = fmaxf(w1, larguraTextoHero()), lead = 54.0f;
  const int linhas = 2;
  float th = txt_bloco_corta(TXT_TITULO2, nome, 255, 255, 255, x, 0, tw, lead, 0.0f, linhas);
  if (alpha > 0.0f) txt_bloco_corta(TXT_TITULO2, nome, 255, 255, 255, x, base - th, tw, lead, alpha, linhas);
  return th;
}
static float larguraDetalhes(void) {
  return detalheRetrato() ? fminf(NV_DETF_DET_W, NV_TELA_W - ANC(NV_DETP_X) * 2) : NV_DETF_DET_W;
}
static GfxRect heroAcaoRect(float *x, float *cy, float w, float h) {
  if (detalheRetrato() && *x + w > NV_TELA_W - 96.0f) {
    *x = 96.0f;
    *cy += NV_DETW2_CIRC + NV_DETW2_BTN_GAP;
  }
  return (GfxRect){*x, *cy - h * .5f, w, h};
}

// Item cap per section. 24, not 8: a season of "Silo" has 10 episodes and the 8-slot
// array hid the last two, so the list looked shorter than the series.
// OLD cap: 24. Since the episode list is SINGLE (all seasons together, see
// irParaTemporada), 24 does not even cover a medium-sized series: from the third season
// on, the episodes disappeared from focus and the season tab had nowhere to go.
#define N_ITENS    240
// SIX sections, but no title uses all six: a series lights up the first four and a film
// lights up the last three. The ones that do not apply to the type return 0 in secaoN,
// and focus_mover SKIPS an empty row, so the order of the enum already gives the right
// visual order in both cases, with no translation table in between:
//   series -> Temporadas, Episodios, Abas, Elenco
//   film -> Elenco, Trailers, Detalhes
// The "Recomendações" and "Comentarios" cards. They used to sit next to the functions that
// draw them, further down; they moved up because larguraItem and xItem, at the top, need
// them to position the NEW sections.
// Glass UI (mockup "Detalhe", "Mais como este"): poster 218x327, gap 24.
#define REL_CARD_W   (212.0f * gfx_poster_k())
#define REL_CARD_H   (318.0f * gfx_poster_k())
#define REL_CARD_GAP  (32.0f + 8.0f * NV_DETP_ESP)

// MINI CARD OF THE COLLECTION (#194, 2nd round). A single card laid flat, not a row of
// posters: the owner saw the list of names and asked for something that "não fique igual
// a fileira de recomendados". Width between the trailer thumbnail (520) and the episode
// card (640x414) on the same page, trailer corner.
#define COL_CARD_W   760.0f
#define COL_CARD_H   300.0f
#define COL_CARD_RAIO 24.0f
#define COL_CARD_PAD  36.0f
// MUSIC: a single glass panel (cover, track, QR code for the phone, Save).
#define MUS_W         1140.0f
#define MUS_H         340.0f
#define MUS_CAPA      228.0f
#define MUS_QR        190.0f
// Posters in a staircase on the right side of the card: the front one is the first of the
// saga, the ones behind are smaller and shifted to the left.
#define COL_CAPA_H   (228.0f * gfx_poster_k())
#define COL_CAPA_W   (152.0f * gfx_poster_k())
#define COL_CAPA_DX   (72.0f * gfx_poster_k())
// List screen: collection column on the left, parts on the right.
#define COLL_TOPO    120.0f
#define COLL_ESQ_W   420.0f
#define COLL_X       620.0f
#define COLL_LIN_H   236.0f
#define COLL_LIN_GAP  18.0f
#define COLL_PO_W    (140.0f * gfx_poster_k())
#define COLL_PO_H    (210.0f * gfx_poster_k())

static float colecaoTopo(void) { return detalheRetrato() ? 480.0f : COLL_TOPO; }
static GfxRect colecaoListaRect(void) {
  float x = detalheRetrato() ? ANC(NV_DETP_X) : COLL_X;
  return (GfxRect){x, colecaoTopo(), NV_TELA_W - ANC(NV_DETP_X) - x, NV_TELA_H - colecaoTopo() - 60.0f};
}

// Production/network card: roughly twice the `.detail-company-card` of the web (180x70 in
// CSS px). On the 1080p TV the cards measure around this.
// Glass UI (mockup "Detalhe", "Producao"): the .estu is a 52 pill with the name at 18/500
// at 80%, padding 22, gap 12, wrapping the line at the column width.
#define EST_CARD_W 240.0f
#define EST_CARD_H   100.0f
#define EST_GAP       (18.0f + 8.0f * NV_DETP_ESP)
#define EST_PAD       22.0f
// MEASURED on the reference (TCL, 1920x1080): card 722x466, gap 25, corner 20.
// 722x466 was the MEASURED value on the TCL; the owner, looking at the C9 on 19/09/2026,
// asked to shrink it ("ta gigante"), the same verdict as the detail buttons in 1.3.2.
// 600x340 keeps the proportion and the six lines of text with leading of 30.
// Glass UI (mockup "Detalhe", "O que estao dizendo"): three .gl blocks of 560x230 with a
// gap of 24, padding 28, radius 26.
#define COM_CARD_W   600.0f
#define COM_CARD_H   340.0f
#define COM_PAD       24.0f
#define COM_CARD_GAP  (22.0f + 8.0f * NV_DETP_ESP)
// Height of the HEADING of the two on-demand sections: the title line (TXT_HEADLINE, 38),
// the source line and the cost line (TXT_DET_META2, 23), with the same gaps that the
// module headers use. A constant, not measured by txt_linha, because it enters
// alturaSecao, which runs in the stacking of every frame.
#define CHAMADA_H    124.0f
// Split of the pair phrases | sheet. 1040 is the width of the hero text block
// (NV_DETW2_TEXTO_W) and of the "Detalhes do Filme", and the 592 left over are exactly the
// width at which the production sheet was drawn and judged (see the note at the end of
// seriefrases.c). 1040 + 96 + 592 = 1728, the whole band.
#define FR_COL_W    1040.0f
#define FR_COL_GAP    96.0f

#define N_SECOES    18
// Track of the segmented season control (.seg): 5 px margin around the items.
#define DET_SEG_PAD   5.0f
#define N_ELENCO    6

static HomeItem item;
static int  aberto = 0, saindo = 0;
static int  idx = 0;                 // current title inside the collection
// The IDENTITY of the open title, which is a copy of it. See revalidarIdx.
// Same size as CatItem.imdb: with [24] the live channel id ("pp-live:...", more than 23
// characters) was cut, revalidarIdx never found it and reinserted the opening copy on
// every frame (D1 of 1.7.0: "saiu de 740 para 741"...).
static char idxImdb[sizeof(((CatItem *)0)->imdb)];
static CatItem idxCopia;
static int  idxTemCopia;
// Last catalog revision this page has already handled. See detail_atualizar.
static unsigned revistaVista;
// cat_geracao_episodios() the last time the list was checked. Reset on opening
// (abrirInterno) so the first frame always checks.
static unsigned epGerVista; static int epGerConferido;
// The type (series or not) with which the extras were requested in this opening. An item
// of uncertain type ("anime" from the AIOMetadata catalog) opens as a film and /meta
// resolves it as a series later (descoberta.c, buscarEps): then the extras are requested
// again through /tv and /shows. See the update loop.
static int extrasSerie;
static float t = 0.0f;               // 0 = card on the home, 1 = full screen
// Two states, not three: the hero (level 0) and the scrolled page (level 1). The
// intermediate level "card becomes full screen" only made sense while there was a card;
// on the web the screen is born full.
static int  nivel = 0;
// Person sheet over the title screen. Not one more `nivel` because it is not a state of
// the SAME page: it is another screen, which appears and leaves entirely.
static int  pessoaAberta;
static unsigned pessoaGeracao;
static struct PessoaBusca {
  SDL_atomic_t pronta, refs;
  unsigned geracao;
  long titulo, id;
  char imdb[96], tipo[16], nome[64], foto[512];
} *pessoaBusca;
static void pessoaBuscaCancelar(void) {
  pessoaGeracao++;
  struct PessoaBusca *b = pessoaBusca;
  pessoaBusca = NULL;
  if (b && SDL_AtomicDecRef(&b->refs)) free(b);
}
// HOLDING OK ON A LIST ON THE PAGE = the poster menu (ctxlista.h): filmography, saga list
// and the "Recomendações" row. The rectangles are those of the last drawing of the
// focused card (before the focus zoom).
static CtxHold holdLista;
static GfxRect relFocoRect, colFocoRect, pesFocoRect;
static char    relFocoArte[NV_TEX_URL_MAX], colFocoArte[NV_TEX_URL_MAX], pesFocoArte[NV_TEX_URL_MAX];
static int  pessoaFoco;
// First VISIBLE ROW of the filmography. The grid has 6 per row and two rows fit on the
// screen; without this the rest of the credits was cut without warning.
static int  pessoaLinha;
static int  pedAbrir = -1;
// WHERE IT CAME FROM, when a title is opened from within another (Recomendações,
// filmography, collection). Without this, Back closed the page and fell to the Home
// instead of returning to the previous title (owner, 05/10/2026). Reset when the page is
// born from outside; app.c notifies each change via detail_volta_notar.
static int  voltaPilha[8], nVolta, voltando;
// Focus INSIDE the "Mais como este" tab, which is its own vertical list and not one of
// the horizontal rows of focus.c.
static int  relFoco;
// COLLECTION LIST SCREEN: OK on the mini card opens, over the page, the whole saga in
// order, one part per line. Same role as the person sheet: another screen, which takes
// the events while it is open and leaves entirely on Back.
static int   colListaAberta, colListaFoco;
static float colListaScroll, colListaVel;
static void abrirListaColecao(void);
static void abrirParteColecao(void);
static void eventoListaColecao(const SDL_Event *e);
static void desenhaListaColecao(float a);
// Temporada escolhida no painel de notas por episodio (indice em extras).
static int  ratTemp;
// 1 after ratTemp has been reconciled with the PAGE's season using the Trakt list already
// loaded. Zero while the list has not arrived, see detail_atualizar.
static int  ratSinc;
#define PES_FOTO_W   (280.0f * gfx_poster_k())
#define PES_FOTO_H   (420.0f * gfx_poster_k())
#define PES_COL_X    (ANC(NV_DETP_X) + PES_FOTO_W + 56.0f)
#define PES_CARD_W   (212.0f * gfx_poster_k())
#define PES_CARD_H   (318.0f * gfx_poster_k())
#define PES_CARD_GAP  32.0f
#define PES_POR_LINHA  6
static int pessoaColunas(void) {
  if (!detalheRetrato()) return PES_POR_LINHA;
  int n = (int)((NV_TELA_W - ANC(NV_DETP_X) - PES_COL_X + PES_CARD_GAP) / (PES_CARD_W + PES_CARD_GAP));
  return n < 1 ? 1 : n > PES_POR_LINHA ? PES_POR_LINHA : n;
}

static int  botao = 0;      // botao em foco no hero
static GfxRect maisAncora;  // where the "..." was drawn (island detmais.h)
static void polZerar(void);   // Casa (2026-12-15): item 50, the thumbs chooser (defined after executarMais)
// THE FRIENDS ISLAND (who watched/liked this title), right below the buttons: a focusable
// target of level 0, between the buttons and the sections. Down from the buttons lands on
// it, down from it enters the sections, up goes back to the buttons. OK asks the router
// (app.c) to open the Social panel on this title's activity.
static int  focoAmigos = 0;
static int  pedAmigos = 0;
static int  pedExplorar = 0;   // circular "Explorar": the router opens the rabbit hole on this title
#define DET_PTR_AMIGOS 99
#define NV_DETW_AMIGOS_H   76.0f
#define NV_DETW_AMIGOS_GAP 18.0f
static int  amigosDoTitulo(AmigosTitulo *t) {
  const CatItem *c = cat_item(idx);
  return c && c->imdb[0] && amigostitulo_obter(c->imdb, t);
}
// THE LAST EPISODE of the series (the last season the extras know about), for "Rafa
// terminou a série". 0/0 = not known yet: the sentence is never asserted.
static void ultimoEpisodio(int *t, int *e);
static int  pedReproduzir = 0, pedMarcar = 0, pedFontes = 0;
// Casa (2026-12-11): pending "play the trailer when it arrives" (detail_pedir_trailer).
static int  pedTrailer = 0;
static Uint32 pedTrailerAte = 0;
// THE EPISODE LOCKED WITH THE SOURCES REQUEST (#513). The sheet steals keyboard focus: an
// arrow on the sheet does not reach detail_evento, but the episode menu and the
// animations can move `foco`, and the choice on the sheet read detail_ep_foco AFTER, on
// the episode in progress instead of the chosen card. It is locked with the request;
// detail_pediu_fontes delivers both and the router (app.c) arms the episode before
// opening the sheet.
static int  pedFontesT = 0, pedFontesE = 0;
// Mark as WATCHED. Separate from pedMarcar, which is "adicionar a lista".
static int  pedAssistido = 0;
static char pedAssistidoId[24];
static int  pedDoInicio = 0;         // botao "Reproduzir desde o inicio"
static Uint32 okDesceEm = 0;
static float pg = 0.0f;              // 0..1: hero -> pagina rolada
static float pgAlvo = 0.0f;          // where pg goes (detail_transicao, glass)
static Foco foco;
static float animFoco[N_SECOES][N_ITENS];
static float scrollSec[N_SECOES];    // HORIZONTAL scroll of each row
static float scrollY = 0.0f;         // rolagem VERTICAL do documento
static float corpoAlpha(float entrada) { return detalheRetrato() ? entrada : pg; }
// On the phone the document already appears at the top; the art grid needs to be the only
// content layer during the entry and the exit too.
static int corpoSobArte(void) {
  return telefoneui_ativo() && trocaarte_visivel() > 0.005f;
}
static int corpoOculto(int serie) {
  return !detalheRetrato() && !serie && pg <= .01f && scrollY < 1.0f;
}
// Speed of the 2nd-order spring of the scrolling (anim_mola2): soft start and exponential
// tail, the SAME curve the home measures. The 1st-order one that was here started at
// maximum speed and the first frame already jumped 12%.
static float velSec[N_SECOES], velY = 0.0f;
#ifdef NV_TOUCH_UI
static ToqueRolagem toqueDetalhe, toqueSec[N_SECOES], toqueColecao, toquePessoa;
static int toqueSecAtiva = -1;
static float toquePessoaOffset;
static void toqueDetalheLimpar(void) {
  toquerol_limpar(&toqueDetalhe); toquerol_limpar(&toqueColecao); toquerol_limpar(&toquePessoa);
  for (int r = 0; r < N_SECOES; r++) toquerol_limpar(&toqueSec[r]);
  toqueSecAtiva = -1;
}
static void toqueDetalheSincronizarModo(void) {
  static int mobileAntes;
  int mobile = telefoneui_ativo();
  if (!mobile) {
    toqueDetalheLimpar();
    toquePessoaOffset = 0;
    if (mobileAntes && pessoaAberta) {
      int linha = pessoaFoco / PES_POR_LINHA;
      if (pessoaLinha > linha) pessoaLinha = linha;
      else if (pessoaLinha + 1 < linha) pessoaLinha = linha - 1;
    }
  }
  mobileAntes = mobile;
}
#endif
// Miniatura de episodio e cartaz relacionado chegando: esvanecem sobre o
// esqueleto em vez de trocar num quadro (revela.h). Um registro por coluna.
#define DET_REV_EP 64
static RevelaArte revEp[DET_REV_EP], revRel[EX_REL_MAX];
// TRAILER IN THE BACKGROUND (trailer.h). `trailerDesde` is the instant the page settled,
// so that autoplay waits for the person to read before the art turns into video;
// `trailerTentado` guarantees one attempt per opening (the video ends, the art comes back
// and stays); `trailerFade` is the mix from art to video.
static Uint32 trailerDesde = 0;
static int    trailerTentado = 0;
// TIMED LADDER of the autoplay on Samsung: the open source (TRF_APPLE, TRF_YOUTUBE from
// trailerfonte.h), 0 = nothing open, -1 = the ladder has run out. Before, the page opened
// Apple and waited forever: the log at 1646 shows the HLS requested and no line after it.
// Now, without `playing` within NV_TRAILER_PREPARA_MS (or with an error), it closes, logs
// and tries the next step once.
static int    trailerEtapa = 0;
static Uint32 trailerPrazo = 0;
#ifdef __EMSCRIPTEN__
// 1 = the chain began with the dubbed YouTube trailer: fallback is Apple -> IMDb.
static int    trailerDublado = 0;
// 1 = the chain is the fullscreen "Watch trailer": same fallback, reopened fullscreen.
static int    trailerEtapaCheia = 0;
#endif
// LEFT at the start of ANY row on the page (and in column 0 of the filmography, and on the
// collection list): the app opens the sidebar OVER the page, which stays alive underneath,
// same focus, scrolling and trailer (owner, 03/10: "pode abrir por cima"). Before, the key
// also turned on `saindo`, and the page closed so the bar could open over the screen
// below. Back/RIGHT on the bar returns the focus here; a chosen destination closes the
// page (app.c).
static int    pediuMenu = 0;   // ESQUERDA na borda: abrir a barra por cima (ver app.c)
// The bar is open over it (detail_sob_menu): the trailer keeps playing, MUTED, and the
// sound returns when it closes. `somAntesMenu` remembers whether there was sound.
static int    sobMenu = 0, somAntesMenu = 0;
static float  trailerFade = 0.0f;

// --- CAROUSEL OF THE "DINÂMICA" LAYOUT (the home's "Dinâmica" layout) ----------
//
// On the Dinâmica layout the open title of a row becomes a big CARD, almost the full
// screen, with the edges of its neighbours in the same row peeking out on both sides;
// left/right at the end of the button line moves through the row's titles, down stretches
// the card to the full page, and Back returns the row to the title in scene. Reference:
// the Apple TV app, in the owner's video.
//
// The MODEL IS OPENING, and it is what the owner's tvOS app proved: the art NEVER scales.
// It is drawn in "cover" on the full-screen frame and the card is a rounded window over
// it (GFX_JANELA); stretching the card only enlarges the window. Changing title is a FILM
// STRIP: each title is the same window shifted by (width + gap), each with its own art and
// its own corners, and the gap goes between them. The grey sheet underneath is a
// full-screen clear (the fast path of gfx_cor), and the cards are opaque quads on top: no
// full-screen layer mixed into the resting state.
//
// Outside the Dinâmica, or when opened from somewhere other than a row of titles, `carro`
// stays 0 and the page is the usual one, byte for byte.
#define CAR_MAX        96
#define CAR_X         130.0f   // side margin of the card (measured on the video: ~6.8%)
#define CAR_Y          26.0f
#define CAR_BAIXO      26.0f
#define CAR_VAO        34.0f   // entre um cartao e o vizinho
#define CAR_RAIO       40.0f   // canto do cartao, em pixels
#define CAR_RAIO_HOME  22.0f   // corner of the row's poster, where it opens from
#define CAR_TEXTO_PAD  72.0f   // edge of the card -> column of the text
#define CAR_TEXTO_SOBE 64.0f   // the text block rises inside the card
#define CAR_VEU         0.86f  // veu do canto de baixo a esquerda, sob o texto
// Tira de filme: ~0,78 s ate assentar (1-(1+wt)e^-wt chega a 99% em wt ~ 6,6).
#define CAR_MOLA        8.5f
#define CAR_MOLA_PAG    9.0f   // cartao -> pagina cheia e a volta
// The sheet: cool dark grey, the Apple TV one behind the card.
#define CAR_FOLHA_R     0.105f
#define CAR_FOLHA_G     0.110f
#define CAR_FOLHA_B     0.125f
static int   carro;                 // 1 = esta abertura e o carrossel
static int   carN, carIdx[CAR_MAX];  // titles of the row (catalog indices)
static int   carPos;                // title requested by the D-pad
static char  carPre[CAR_MAX];       // 1 = neighbour already pre-fetched (or nothing to fetch) in this opening
static int   carAplicado;           // title whose page is assembled (= idx)
static int   carBotaoFim;           // came in from the right: focus on the last button
static int   carFocou;              // the home has already received the title from the return
static int   carEsperaRect;         // quadros de home desenhada para ler o cartaz
static float carOff, carVel;        // posicao da tira, em titulos
static float cartao = 1.0f, cartaoVel;  // 1 = cartao, 0 = pagina cheia
// FULL SCREEN AT THE TOP (owner, 01/10): the FIRST down arrow only stretches the card to
// the full screen, art and text go to the margins, without scrolling; the SECOND goes down
// to the page (level 1). Back undoes it in the reverse order: page -> full screen at the
// top -> card -> row. `carTxt` is the spring of the text: 1 at the card's position, 0 at
// the page's; it only goes to 0 too when the card expands to full screen.
static int   carCheia;
static float carTxt = 1.0f, carTxtVel;
// Casa (2026-12-15): item 51, a SHORTER hero (owner: more of the page visible under the action row without scrolling). The whole
// hero block (bottom anchor NV_DETW2_BASE) and every document coordinate below it (the series groups NV_DETP_G_*, the season,
// episode, tab and cast rows, the film stacking start NV_DETF_HERO_FIM and the end of the document) go up by the SAME amount,
// so the measured gaps between the hero and the rows stay as they were: on a series the season pills now sit on the first
// screen, on a film the first row peeks under the hero. Not in the carousel (its card has its own text placement, and the
// value must not change while the same title is on screen) nor on the phone layout, which stacks differently.
#define DET_HERO_SOBE 160.0f
// Casa (2026-12-18): GitHub #15, owner's choice: in the Dinamica carousel the CARD keeps the low hero, but going down from
// it (full screen at the top, then the page) the hero goes up like every other opening and the season pills show. The rise
// follows carTxt, the same spring that carries the text from the card to the page margin, so nothing jumps: 0 on the card,
// the full DET_HERO_SOBE once the card has become the page. Snapped at the ends so a settled spring gives exactly 0 or 1.
static float carSobeK(void) {
  float k;
  if (!carro) return 1.0f;
  k = 1.0f - carTxt;
  if (k < 0.001f) return 0.0f;
  if (k > 0.999f) return 1.0f;
  return k;
}
static float heroSobe(void) { return detalheRetrato() ? 0.0f : DET_HERO_SOBE * carSobeK(); }
#define DET_DOC(v) ANC((v) - heroSobe())   // a design document coordinate below the hero, shifted with it
// Casa (2026-12-15): the single click in Nuviofy (owner: "a nice animation for the single click, you decide"): the page
// grows out of the card that was pressed (which has just dipped under the OK) instead of out of the hero, so it visibly
// comes from what was chosen, and closing shrinks it back into that card. Zero size = no card: the hero, as before.
static GfxRect detOrigem;
static GfxRect carOrigem;           // row poster (open and close)
static float heroDx;                // horizontal offset of the hero block
// TRAILER CINEMA MODE (owner, 21/09/2026, with the photo from the other app: "quando
// começar a tocar o trailer descer a arte do titulo e deixar assim"). With the trailer
// playing, the hero text block goes down and fades, and only the logo stays, small, in
// the lower left corner. Any key brings the block back (the trailer keeps going); Back
// closes the trailer without leaving the page.
// The calculation (rising edge, spring, logo measures) is in trailercinema.h, which the
// home shares (same cinema mode on the highlight).
static TrailerCinema trailerCinema;
// The SOURCE of trailer `k` of this page, in the format trailer_abrir expects: URL (Apple
// HLS on both targets, IMDb MP4 on the LG) or YouTube id (Samsung, TMDB list). NULL when
// there is none yet, or when there will not be one, and then it logs once per page.
// `*qual` receives the chosen TRF_*.
//
// The ORDER comes from the "Fonte do trailer" setting (trailerfonte.h). Automatic: Apple,
// and only after Apple has RESPONDED to the next one, otherwise IMDb/YouTube would always
// win by arriving first. On Samsung YouTube is a reserve and not first: the embed falls
// into "Video player configuration error" (wgt from file://, without Referer; #82/#86 on
// the AU7000).
//
// NO "COM SOM -> YOUTUBE". Up to 965bea2 the Samsung full screen skipped Apple (video
// only, trailerapple.c varianteMidia) behind the YouTube sound; the owner decided
// (22/09/2026) "trailer fica mudo": the full screen follows the same order as the
// background, and trailer.c forces mute on that target.
//
// `cheia` 1 = the Trailer button (full screen, with sound where available): in the .tpk,
// on Automatic, IMDb comes before Apple, because there Apple is video only
// (trailerfonte_escolher_cheia, #178). The background passes 0 and does not change.
#ifdef NV_TPK
static char trailerCheiaLogada[32];
#endif
static int trailerSemFonteLogado = 0;
static const char *trailerFonte(int k, int *qual, int cheia) {
  const CatItem *ci = cat_item(idx);
  TrailerCandidatos c;
  const char *u = NULL;
  int q = 0, aj = trailerfonte_ajuste(), tz = trailerfonte_tizen();
  TrailerDecisao d;
  memset(&c, 0, sizeof c);
  if (qual) *qual = 0;
  if (ci && ci->imdb[0]) {
    c.apple = trailerapple_url(ci->imdb);
    c.appleRespondeu = trailerapple_respondeu(ci->imdb);
    // IMDb also on Samsung when the build has a way to ask (#136): direct MP4 in the app's
    // <video>, before the YouTube iframe.
    if (!tz || trailerfonte_imdb_tizen()) {
      c.imdb = trailerimdb_url(ci->imdb, NULL);
      c.imdbRespondeu = trailerimdb_respondeu(ci->imdb);
    } else c.imdbRespondeu = 1;
  } else c.appleRespondeu = c.imdbRespondeu = 1;   // without an id there is nothing to wait for
#ifdef __EMSCRIPTEN__
  if (k >= 0 && k < extras_n_trailers() && extras_trailer_yt(k)[0]) c.youtube = extras_trailer_yt(k);
  else if (extras_n_trailers() > 0 && extras_trailer_yt(0)[0]) { k = 0; c.youtube = extras_trailer_yt(0); }
  c.youtubeIdiomaPreferido = extras_trailer_idioma_preferido(k);
  c.youtubeRespondeu = !extras_carregando();
#elif defined(__ANDROID__)
  // Home: the TMDB key (page list) is resolved inside the app; the trailer in the chosen
  // language goes ahead of the English Apple one.
  { int kk = (k >= 0 && k < extras_n_trailers() && extras_trailer_yt(k)[0]) ? k
             : (extras_n_trailers() > 0 && extras_trailer_yt(0)[0]) ? 0 : -1;
    // Video removed from YouTube (TMDB still lists it): moves on to the next one.
    { int tent = 0;
      while (kk >= 0 && tent < 3 && trailerytb_removido(extras_trailer_yt(kk)) &&
             kk + 1 < extras_n_trailers() &&
             extras_trailer_yt(kk + 1)[0]) { kk++; tent++; }
      { static char ultimo[16];
        if (kk >= 0 && strcmp(ultimo, extras_trailer_yt(kk))) {
          snprintf(ultimo, sizeof ultimo, "%s", extras_trailer_yt(kk));
          printf("[trailer] detalhe: youtube %s (%d de %d na lista)\n", ultimo, kk + 1, extras_n_trailers());
          fflush(stdout);
        } } }
    c.youtubeRespondeu = !extras_carregando();
    if (kk >= 0) {
      trailerytb_pedir(extras_trailer_yt(kk));
      c.youtube = trailerytb_url(extras_trailer_yt(kk));
      c.youtubeRespondeu = c.youtubeRespondeu && trailerytb_respondeu(extras_trailer_yt(kk));
      c.youtubeIdiomaPreferido = extras_trailer_idioma_preferido(kk);
      if (c.youtubeIdiomaPreferido > 0 && !c.youtube) c.youtubeIdiomaPreferido = c.youtubeRespondeu ? 0 : -1;
    } else c.youtubeIdiomaPreferido = extras_trailer_idioma_preferido(0);   // -1: lista ainda vindo
  }
#else
  (void)k;
  c.youtubeRespondeu = !extras_carregando();
#endif
  trailerfonte_definir_so_idioma(extras_trailer_so_idioma());   // Casa (05/12/2026)
  d = cheia ? trailerfonte_escolher_cheia(aj, tz, trailerfonte_com_som(tz), &c, &u, &q)
            : trailerfonte_escolher(aj, tz, &c, &u, &q);
  if (d == TRF_ABRE) {
    if (qual) *qual = q;
#ifdef NV_TPK
    // ONE line per title: this runs on every frame, and the Samsung tester's log (200 KB cut)
    // came out with 1693 copies and nothing else (05/10/2026).
    if (cheia && ci && strcmp(trailerCheiaLogada, ci->imdb)) {
      snprintf(trailerCheiaLogada, sizeof trailerCheiaLogada, "%s", ci->imdb);
      printf("[trailer] detalhe: tela cheia pela fonte %s (ajuste %d)\n", trailerfonte_nome(q), aj); fflush(stdout);
    }
#endif
    return u;
  }
  if (d == TRF_NENHUMA && !trailerSemFonteLogado) {
    trailerSemFonteLogado = 1;
    printf("[trailer] detalhe: sem trailer (ajuste %d, apple %s, imdb %s, youtube %s)\n", aj,
           c.apple ? "tem" : c.appleRespondeu ? "sem" : "?",
           tz && !trailerfonte_imdb_tizen() ? "n/a" : c.imdb ? "tem" : c.imdbRespondeu ? "sem" : "?",
           c.youtube ? "tem" : "sem");
    fflush(stdout);
  }
  return NULL;
}
// The URL that source `qual` has for the title now, or NULL. It is the next step of the
// background deadline (detail_atualizar): there the order has already been decided, only
// whether that source has something to play is left to find out.
#ifdef __EMSCRIPTEN__
static const char *trailerUrlDaFonte(int qual) {
  const CatItem *ci = cat_item(idx);
  switch (qual) {
    case TRF_APPLE: return ci && ci->imdb[0] ? trailerapple_url(ci->imdb) : NULL;
    case TRF_IMDB:  return ci && ci->imdb[0] && trailerfonte_imdb_tizen() ? trailerimdb_url(ci->imdb, NULL) : NULL;
    case TRF_YOUTUBE:
      return extras_n_trailers() > 0 && extras_trailer_yt(0)[0] ? extras_trailer_yt(0) : NULL;
    default: return NULL;
  }
}
#endif
static int temporada = 0;            // temporada ESCOLHIDA (nao a focada)
static char tempVistaId[64];         // Casa (2026-12-18): manterTemporadaEscolhida keys on the TITLE, not idx (a catalog swap or a reopen reuses idx); cleared on open
// Resting of the focus on the season row, so the season changes when STOPPING on a pill
// instead of on every pill passed through.
// Episode the season tab POINTS to. The scrolling of the episode row uses this index while
// the focus is on the season row; before, the season change dragged the FOCUS to the
// episode, and with that the D-pad left the tab row: it was not possible to get past the
// second season.
static int    epAncora = 0;
static int    epEscolhido;
static int episodioPadrao(int *temp, int *epis, int *origem);
static void sincronizarEpisodioPadrao(void);
static RevelaVarre epVarre = {.alvo=-1};
static float epSheen;
// Comments: 0 = of the SERIES, 1 = of the EPISODE. It is the selector that the reference
// puts under "Avaliações do Trakt". On film it does not exist and is fixed at 0.
static int comentEp = 0;
// THE COMMENTS EPISODE: the last one the focus stepped on in the episode row
// (season/number), 0 while the focus has not passed through there. The owner (20/09/2026):
// "nao ta seguindo o episodio selecionado". episodioAlvo() only reads the focus WHILE it is
// in the row; by the time it goes down to the cards the focus has already left, and the
// count fell to "retomar"/"proximo", which is another episode.
static int comEpT = 0, comEpE = 0;
// Choosing the comments episode (holding OK on the "Episódio" pill): the focus went to the
// season/episode rows and OK returns to the pill instead of playing.
static int comPicando = 0;
// Dica de primeira vez da pilula, por perfil (avisodisp.h).
#define COM_DICA_CHAVE "dica:comentarios-episodio"
static int comDicaPend;   // queued, not yet seen, on the island
static int abaInfo = 0;              // aba de informacao escolhida

// THE TWO SECTIONS THAT ONLY LOAD WHEN SOMEONE GOES INTO THEM.
//
// serieaud costs 1 request to the series /stats plus 1 per episode (cap 24);
// seriefrases costs 2 (one SPARQL query to Wikidata, one parse of Wikiquote). Neither
// of the two can go out on the opening of the page: most visits to a title never scroll
// down this far, and someone who only wants to press "Reproduzir" would pay 25 trips for
// nothing. The discipline is the one the comments section already has for EPISODE
// comments (extras.h): the content that costs is only requested, and only DRAWN, when the
// person chooses to look.
//
// "Choosing to look" here means the FOCUS ENTERING the section, not the section appearing
// on screen. The difference matters because on this page there is no free scrolling: the
// scroll follows the focused section, so the section below is half visible for the whole
// time the focus is on the one above. Triggering on visibility would make the 25 requests
// just because someone was looking at the tabs.
//
// Until it has been entered, the section shows the HEADING (title + source + the cost)
// and nothing else. This is not decoration: both modules draw "no data" with an empty list
// and no wire up in the air, and that phrase would be a LIE before the first request: the
// app would be saying the title has no phrases without ever having asked.
static int audAberta;         // the open season below has already been requested
static int audTempAberta = -1;// NUMBER of the season that audAberta describes
// Last season NUMBER the page showed. It serves two purposes at once: closing the audience
// when the choice changes, and keeping the grid of pills of the "Avaliações" tab on the
// SAME season as the charts.
static int audTempVista = -1;
static int frasesAberta;
// Height MEASURED on the last drawing of the phrases: the module only says how much it
// occupied AFTER drawing. A one-frame delay, only on the change called -> ready, and the
// section is the last in the document (only touches docFim). The series charts do not need
// this: the "Numeros da temporada" block has a fixed height.
static float frasesAlt = 520.0f;
// 1 when row `r` is one of the three audience bands (only SEC_AUD_ARCO, the "Numeros da
// temporada" block, has columns today).
#define EH_AUD(r) ((r) >= SEC_AUD_ARCO && (r) <= SEC_AUD_DIGITAL)

// The four sections of the web, with the top of the GROUP in document coordinates, and not
// a stack of summed heights, which was the model of the Apple TV app. The positions are
// fixed because on the web they are too: the document has a known size and scrolling only
// changes how much of it is seen.
// THE AUDIENCE IS THREE ROWS AND NOT ONE, and this came from the capture, not from the
// drawing: the three charts stacked measure ~1290 px and the screen has 1080. Scrolling on
// this page follows the TOP of the focused row (33% of the usable height) and nothing else:
// inside a row the D-pad only moves horizontally. With the three in a single row, the radar
// and the fingerprint were BELOW THE FOLD with no way to reach them: a reachable section
// of which most was unreachable. Three rows give the D-pad the step it lacked, and each
// down brings the next one to the same 33%. It is also the grammar of the rest of the
// page: one focusable row per band.
//
// SEC_AUDIENCIA and SEC_FRASES were added LATER, and their position in the enum is not
// arbitrary: the enum order IS the D-pad order and the stacking order of the film
// (recalcularLayout walks 0..N_SECOES). Audience sits right below the tab slot because it
// is the continuation of what the "Avaliações" tab starts: numbers for this season.
//
// FRASES MOVED ABOVE "Detalhes do Filme" on 16/09, at the owner's request while watching
// the screen run: "quotes pode ser pra cima do movie details". It had been put LAST with the
// argument that it was the only section valid for both types and the only one whose source
// is neither Trakt nor TMDB: provenance, which is an architect's criterion and not one for
// someone watching. Read the other way, the argument flips: a famous quote is about the
// FILM, and "Detalhes do Filme" is the technical sheet, the natural footer of any title
// page. A technical sheet does not deserve to come before a memorable line.
//
// The order of the SERIES does not change with this: that path stacks section by section
// with an explicit topoSec in recalcularLayout, and SEC_DETALHES does not exist there.
typedef enum { SEC_TEMPORADAS, SEC_EPISODIOS, SEC_ABAS_INFO, SEC_ELENCO, SEC_RELACIONADOS,
               SEC_AUD_ARCO, SEC_AUD_RADAR, SEC_AUD_DIGITAL,
               // NOTES: heatmap of the sources + summary (and, on a series, the episode grid). It comes
               // right after the audience because it closes what the "Avaliacoes" tab starts; on a film,
               // where there are no tabs, it is the ONLY place where the ratings appear besides the title
               // line.
               SEC_NOTAS, SEC_NOTAS_EP,
               SEC_TRAILERS,
               // COLLECTION of the film (#194): right below the recommendations, the two answer "what to
               // watch after this".
               SEC_COLECAO, SEC_COMENTARIOS,
               SEC_ESTUDIOS, SEC_FRASES, SEC_DETALHES,
               // YOUR PROGRESS (season chart, temporadas_grafico.h): series only, between the episodes and
               // the Notes.
               SEC_PROGTEMP,
               // MUSIC: original soundtrack (musica.h), only when there is data.
               SEC_MUSICAS } TipoSecao;
// THE FILM ORDER in the Glass UI (mockup "Detalhe", 03/10): Trailers and extras, Cast,
// Notes, What people are saying, More like this, Collection, Phrases, Technical sheet and
// Production. It is NOT the enum order, because the enum is also the D-pad order of the
// SERIES (which stacks differently); on the film the stacking (recalcularLayout) and the
// D-pad (moverFileira) follow this table.
//
// NOTES (owner, 03/10): on the FILM it is the FIRST section below the hero; on the SERIES it
// comes right below the episodes, before the tabs/cast and the series charts. The series
// has its own table because the enum (which the series used as D-pad order) keeps the Notes
// after the audience.
static const int ORDEM_FILME[] = {
  SEC_NOTAS, SEC_TEMPORADAS, SEC_EPISODIOS, SEC_ABAS_INFO, SEC_ELENCO, SEC_RELACIONADOS,
  SEC_AUD_ARCO, SEC_AUD_RADAR, SEC_AUD_DIGITAL, SEC_NOTAS_EP,
  SEC_TRAILERS, SEC_COLECAO, SEC_MUSICAS, SEC_COMENTARIOS,
  SEC_ESTUDIOS, SEC_FRASES, SEC_DETALHES, SEC_PROGTEMP };
// SEASON NUMBERS (Glass UI 1.8, mockup "Notas e graficos"): the three series charts became
// ONE block right after the Notes. It uses the SEC_AUD_ARCO row (SEC_NUMEROS); RADAR, DIGITAL
// and NOTAS_EP have no columns.
static const int ORDEM_SERIE[] = {
  SEC_TEMPORADAS, SEC_EPISODIOS, SEC_PROGTEMP, SEC_NOTAS, SEC_AUD_ARCO, SEC_ABAS_INFO, SEC_ELENCO,
  SEC_RELACIONADOS, SEC_AUD_RADAR, SEC_AUD_DIGITAL, SEC_NOTAS_EP,
  SEC_TRAILERS, SEC_COLECAO, SEC_MUSICAS, SEC_COMENTARIOS,
  SEC_ESTUDIOS, SEC_FRASES, SEC_DETALHES };
#define N_ORDEM ((int)(sizeof ORDEM_FILME / sizeof ORDEM_FILME[0]))
#define SEC_NUMEROS SEC_AUD_ARCO
static int ehSerie(void);
static const int *ordemSecoes(void) { return ehSerie() ? ORDEM_SERIE : ORDEM_FILME; }
// Defined further on, together with the rest of the catalog queries; declared here because
// recalcularLayout, cabecalhoDe and nAvaliaveis, all above it, need to tell series from
// film.
static int ehSerie(void);
static int nAbasInfo(void);
static float estAltura(void);
static float yItem(int r, int c);
static int epApple(void);
static float epExtraAltura(void);
static float epAppleExtra(void);
static float notasBloco(void);
static float notasTopoSerie(void);
static float progTopoSerie(void);
static float numerosTopoSerie(void);
static float alturaSecao(int r);
static float epTempY(void);
static float epRowY(void);
static float serieGrupo(int r);
static const NotasSecao *notasDados(void);
static float alturaCabComentarios(void);
static int temporadaEm(int c);
static int colTemp(int pos);   // column of the season row (0 = shuffle)
static int posTemp(int c);
static int epAbsoluto(int c);
static int epVisiveis(void);
static int epNaoExibido(const CatEp *ep);
static float baseDaAbaAtiva(void);
// THE SEASON CHOSEN ON THE PAGE, translated to the extras.h index.
//
// There are two different counts and mixing them is the same defect that
// tests/detail_eps.sh guards against for the episode row: `temporada` is the position of
// the PILL (0,1,2...) and extras stores the seasons in the order Trakt returned them,
// without the "Especiais" (extras.c filters `number > 0`). On a series with specials the two
// indices diverge by one, and the chart would come out looking right but with the episodes
// of another season.
//
// Returns -1 when the chosen season is not in the Trakt list, and then the audience section
// does not exist, because there is no episode at all to plot.
static int audTemp(void) {
  int alvo, t, n = extras_n_temporadas();
  if (!ehSerie() || n <= 0) return -1;
  // THE CHARTS' SEASON IS THE ONE OF THE "AVALIACOES" TAB (owner, 20/09/2026: "ao mexer no
  // rating logo acima do grafico ele tem que mudar junto"). The tab follows the page when the
  // page changes (reconciliation further down) and can move on its own with left/right; the
  // charts follow the tab, which is the one right above them.
  if (ratSinc && ratTemp >= 0 && ratTemp < n) return ratTemp;
  alvo = temporadaEm(temporada);
  for (t = 0; t < n; t++) if (extras_temporada_numero(t) == alvo) return t;
  return -1;
}
// Opens (or changes) the audience for the season of audTemp(). The ratings are already in
// memory; serieaud_abrir on the same season is cheap.
static void abrirAudiencia(void) {
  int t = audTemp();
  const CatItem *ci = cat_item(idx);
  if (ci && ci->imdb[0] && t >= 0) {
    int numeros[EX_EP_MAX], notas[EX_EP_MAX];
    int i, n = extras_n_eps(t);
    if (n > EX_EP_MAX) n = EX_EP_MAX;
    for (i = 0; i < n; i++) {
      numeros[i] = extras_ep_numero(t, i);
      notas[i]   = extras_ep_nota(t, i);
    }
    serieaud_abrir(ci->imdb, extras_temporada_numero(t), numeros, notas, n);
    audAberta = 1;
    audTempAberta = extras_temporada_numero(t);
  }
}
// The comments row is defined next to its drawing, down below, but the column count and the
// item width, which are up here, need to ask how many pills and how many cards it has.
#define COM_PILL_GAP  16.0f
static const char *COM_ROT[2];
static const char *rotuloPilulaCom(int k);
static int   nPilulasCom(void);
static int   nCartoesCom(void);
static int comLeitorIndice;
static void abrirComentario(int i);
static float larguraPilulaCom(const char *rot);
static int  secaoN(int r);
static float alturaSecao(int r);

// DOCUMENT LAYOUT, recalculated on every frame.
//
// Two different laws, on purpose:
//
// SERIES: ABSOLUTE coordinates measured on the device (NV_DETP_G_*). They do not become
// flow. The comment at detail.h:70 records what happened when someone tried to deduce them
// by summing heights: the scroll hit the ceiling too early and the cast row stopped half a
// screen out of place.
//
// FILM: STACKED. The film sections (Cast, Trailers, Details) have a height that depends on
// the content, and there is no device measurement to copy. Here the top of each one is the
// sum of what came before, which is how the web really behaves: a block that does not exist
// takes no height.
//
// `topoSec` is the top of the GROUP (the header line). The content starts at `conteudoSec`,
// and IT is the scroll target: the web aims at the top of the TRACK, not at the group's
// (focusInList, metaDetailsScreen.js:7936).
static float topoSec[N_SECOES], conteudoSec[N_SECOES], alvoSec[N_SECOES];
// Film: horizontal offset and width of each section (the mockup's pairs share a line; the
// rest take the whole 1728 band).
static float dxSec[N_SECOES], wSec[N_SECOES];
static float docFim = NV_DETP_FIM;

// Section header: only the film has one. On the series the "Temporadas" label is drawn by the
// old path, and "Elenco" would repeat the "Criador e elenco" tab right above it (see
// detail.c:1611).
static const char *cabecalhoDe(int r) {
  // TRAILERS IS THE EXCEPTION on the series (#123): the row came in stacked below the audience
  // bands, and there is no tab above it that says what it is.
  // STUDIOS TOO (series): the title used to be a small grey line drawn INSIDE the section, and
  // next to the film's "Trailers" and "Estúdios" it looked like it came from another page. Now
  // it is the same TXT_HEADLINE, with the same gap.
  if (r == SEC_NOTAS) return "Notas";
  if (r == SEC_NOTAS_EP) return "Notas por episódio";
  if (r == SEC_RELACIONADOS) return "Recomendações";
  if (r == SEC_ELENCO && nAbasInfo() <= 1) return "Elenco";
  if (r == SEC_MUSICAS) return "Músicas";
  if (ehSerie()) {
    if (r == SEC_TRAILERS) return "Trailers";
    if (r == SEC_ESTUDIOS) return "Redes e estúdios";
    return NULL;
  }
  switch (r) {
    case SEC_ELENCO:   return "Elenco";
    case SEC_TRAILERS:     return "Trailers";
    case SEC_RELACIONADOS: return "Recomendações";
    case SEC_COLECAO:      return "Coleção";
    // No section header: the section itself already opens with "trakt Comentários" and the
    // subtitle "Avaliações do Trakt". With both, TWO stacked titles would say the same thing.
    case SEC_COMENTARIOS:  return NULL;
    case SEC_ESTUDIOS:     return "Estúdios";
    case SEC_DETALHES:     return "Detalhes do Filme";
    // The two below carry their own title INSIDE the panel (the modules draw "Arco de qualidade"
    // / "Frases" with the source line right below, which is the part that cannot be separated
    // from the title). An external header would be the same name twice, as already happened
    // with the comments.
    case SEC_AUD_ARCO:
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL:
    case SEC_FRASES:       return NULL;
    default:           return NULL;
  }
}

// THE SEASON TAB BECAME A FILTER AGAIN. Issue #35.
//
// The list was SINGLE (all seasons joined and sorted) and the tab only took the focus to the
// first episode of that season. The reason for that was the delay: switching tabs asked the
// network for the season. That reason NO LONGER EXISTS: desc_episodios ignores the season
// number and brings the whole series in a single request ("A lista agora e UNICA e cobre
// todas as temporadas, entao ter qualquer episodio deste titulo ja basta"). With everything
// in memory, filtering the row is VIEW work: there is no network, no rebuild, no delay to
// bring back.
//
// What the reporter describes is the side effect that remained: on a three-season series the
// row showed twelve cards in a row, and going from T1E4 to the right fell into T2E1 without
// the tab saying anything. The tab had become decoration.
//
// COLUMN is RELATIVE, cat_episodio() is ABSOLUTE. Everyone who reads the row goes through
// epAbsoluto(); whoever counts, through epVisiveis().
static int epAbsoluto(int c) {
  int alvo = temporadaEm(temporada), n = cat_n_episodios(idx), i, j = 0;
  if (c < 0) return -1;
  // Without a season list there is no possible filter: the row is the raw list.
  { const CatItem *ci = cat_item(idx);
    if (!ci || ci->nTemporadas < 1) return c < n ? c : -1; }
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episodio(idx, i);
    if (e && e->temporada == alvo && j++ == c) return i;
  }
  return -1;
}

// Without resume, specials do not change the first regular episode offered. A series of
// only specials keeps its first real episode.
static const CatEp *primeiroEpRegular(void) {
  int n = cat_n_episodios(idx);
  const CatEp *primeiro = cat_episodio(idx, 0);
  for (int i = 0; i < n; i++) {
    const CatEp *ep = cat_episodio(idx, i);
    if (ep && ep->temporada > 0) return ep;
  }
  return primeiro;
}

static int epVisiveis(void) {
  int alvo = temporadaEm(temporada), n = cat_n_episodios(idx), i, q = 0;
  if (n < 1) return 0;
  { const CatItem *ci = cat_item(idx);
    if (!ci || ci->nTemporadas < 1) return n; }
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episodio(idx, i);
    if (e && e->temporada == alvo) q++;
  }
  return q;
}

// Switching tabs now RESTARTS the row, because it shows something else. The anchor stops
// being a position in the middle of the joined list and is always the start.
static void irParaTemporada(int c, int moverFoco) {
  (void)c;
  epAncora = 0;
  foco.colunaLembrada[SEC_EPISODIOS] = 0;
  if (moverFoco && epVisiveis() > 0) { foco.fileira = SEC_EPISODIOS; foco.coluna = 0; }
}

// OK ON A COLUMN OF THE "Seu progresso" CHART: the page moves to that season and the focus
// goes up to the episode row, on the first episode you have not yet seen (the very first if
// the whole season has already been seen).
static void progAbrirTemporada(int col) {
  const TgDados *d = tgraf_dados(idx);
  const CatItem *ci = cat_item(idx);
  int k, c, q;
  if (!ci || col < 0 || col >= d->n) return;
  for (k = 0; k < ci->nTemporadas; k++) if (ci->temporadas[k] == d->t[col].numero) break;
  if (k >= ci->nTemporadas) return;
  temporada = k;
  foco.colunaLembrada[SEC_TEMPORADAS] = colTemp(k);
  irParaTemporada(k, 0);
  q = epVisiveis();
  if (q < 1) return;
  for (c = 0; c < q; c++) {
    const CatEp *e = cat_episodio(idx, epAbsoluto(c));
    if (e && vistoep_estado(ci->imdb, e->temporada, e->episodio) != 1) break;
  }
  if (c >= q) c = 0;
  foco.nColunas[SEC_EPISODIOS] = q;
  foco.colunaLembrada[SEC_PROGTEMP] = col;
  foco.fileira = SEC_EPISODIOS; foco.coluna = c;
  epAncora = c; foco.colunaLembrada[SEC_EPISODIOS] = c;
  { const CatEp *ep = cat_episodio(idx, epAbsoluto(c));
    comEpT = ep ? ep->temporada : 0; comEpE = ep ? ep->episodio : 0; }
}

// RANDOM EPISODE: draws among those already aired from any season (specials only if they
// are the only ones), takes the page and the focus to it, and requests playback through the
// SAME path as OK on a card: source, resume and scrobble come out of app.c with nothing new.
// Returns 1 if there was an episode to draw.
static int sortearEpisodio(int *t, int *e) {
  int n = cat_n_episodios(idx), i, q = 0, alvo, soEsp = 1;
  for (i = 0; i < n; i++) {
    const CatEp *ep = cat_episodio(idx, i);
    if (ep && ep->temporada > 0 && !epNaoExibido(ep)) { soEsp = 0; break; }
  }
  for (i = 0; i < n; i++) {
    const CatEp *ep = cat_episodio(idx, i);
    if (ep && ep->episodio > 0 && !epNaoExibido(ep) && (soEsp || ep->temporada > 0)) q++;
  }
  if (q <= 0) return 0;
  alvo = rand() % q;
  for (i = 0; i < n; i++) {
    const CatEp *ep = cat_episodio(idx, i);
    if (ep && ep->episodio > 0 && !epNaoExibido(ep) && (soEsp || ep->temporada > 0) && alvo-- == 0) {
      *t = ep->temporada; *e = ep->episodio; return 1;
    }
  }
  return 0;
}
static void tocarAleatorio(void) {
  const CatItem *ci = cat_item(idx);
  int t, e, k, c, q;
  if (!ci || !sortearEpisodio(&t, &e)) return;
  for (k = 0; k < ci->nTemporadas; k++) if (ci->temporadas[k] == t) break;
  if (k >= ci->nTemporadas) return;
  temporada = k;
  foco.colunaLembrada[SEC_TEMPORADAS] = colTemp(k);
  irParaTemporada(k, 0);
  q = epVisiveis();
  for (c = 0; c < q; c++) {
    const CatEp *ep = cat_episodio(idx, epAbsoluto(c));
    if (ep && ep->temporada == t && ep->episodio == e) break;
  }
  if (c >= q) return;
  foco.nColunas[SEC_EPISODIOS] = q;
  foco.fileira = SEC_EPISODIOS; foco.coluna = c;
  epAncora = c; foco.colunaLembrada[SEC_EPISODIOS] = c;
  comEpT = t; comEpE = e;
  pedReproduzir = 1;
}

// Season change from the END of the episode row (dir=+1 right, -1 left). Returns 1 if it
// changed. Only acts when the focus is already on the last (dir>0) or first (dir<0) column
// and there is a season on the other side.
static int detail_ep_borda(int dir) {
  const CatItem *ci = cat_item(idx);
  int nt = ci && ci->nTemporadas > 0 ? ci->nTemporadas : 1, nova = temporada + dir, q, col;
  if (nova < 0 || nova >= nt) return 0;
  if (dir > 0 ? foco.coluna < foco.nColunas[SEC_EPISODIOS] - 1 : foco.coluna > 0) return 0;
  temporada = nova;
  irParaTemporada(temporada, 0);
  q = epVisiveis();
  col = dir > 0 || q < 1 ? 0 : q - 1;
  foco.nColunas[SEC_EPISODIOS] = q;
  foco.fileira = SEC_EPISODIOS; foco.coluna = col;
  epAncora = col; foco.colunaLembrada[SEC_EPISODIOS] = col;
  foco.colunaLembrada[SEC_TEMPORADAS] = colTemp(temporada);
  { const CatEp *ep = cat_episodio(idx, epAbsoluto(col));
    comEpT = ep ? ep->temporada : 0; comEpE = ep ? ep->episodio : 0; }
  return 1;
}

// Film with no cast yet, with the meta in flight. It is the only case in which an empty
// section takes height (see recalcularLayout) and receives a skeleton.
static int elencoCarregando(void) {
  const CatItem *ci = cat_item(idx);
  return !ehSerie() && ci && ci->nElenco == 0 && desc_episodios_carregando(idx);
}

// Same idea for the film's RECOMMENDATIONS: the section exists and is empty because Trakt has
// not answered yet, not because there is nothing to show. Without this the page reserved
// zero height and the whole block appeared out of nowhere when the answer arrived, pushing
// what was below under the remote.
static void desenhaEsqueletoRelacionados(float y, float a);

static int relacionadosCarregando(void) {
  return !ehSerie() && extras_n_relacionados() == 0 && extras_carregando();
}

// THE LINE PAIR (film, Glass UI): who shares the line with whom.
static int parEsq(int r) { (void)r; return -1; }
static int parDir(int r) { (void)r; return -1; }
static int secaoPresente(int r) {
  return secaoN(r) > 0 || (r == SEC_ELENCO && elencoCarregando()) ||
         (r == SEC_RELACIONADOS && relacionadosCarregando());
}
// THE GAP BEFORE EACH SECTION, measured on the "Detalhe" frame of the mockup (the absolute
// positions of the .dt blocks): 87 before the cast, 60 before the notes, 44 before the
// comments, 83 before "Mais como este", 52 before the Colecao | Frases row and 73 before
// the Ficha | Producao.
// Scroll target of a TALL section (Notes with many sources, Season numbers): the top rises
// enough for the whole block to fit on the screen, never above 10% nor below the usual 33%.
static float alvoQueCabe(float h) {
  float a = (NV_TELA_H - h - 40.0f) / NV_TELA_H;
  if (a > NV_DETP_ALVO_FILEIRA) a = NV_DETP_ALVO_FILEIRA;
  if (a < 0.10f) a = 0.10f;
  return a;
}
static float vaoAntes(int r) {
  switch (r) {
    case SEC_ELENCO:       return 87.0f;
    case SEC_NOTAS:        return 60.0f;
    case SEC_COMENTARIOS:  return 44.0f;
    case SEC_RELACIONADOS: return 83.0f;
    case SEC_COLECAO: case SEC_FRASES: case SEC_MUSICAS: return 52.0f;
    case SEC_DETALHES: case SEC_ESTUDIOS: return 73.0f;
    default:               return NV_DETF_SEC_GAP;
  }
}

static void recalcularLayout(void) {
  int r;
  for (r = 0; r < N_SECOES; r++) { dxSec[r] = 0; wSec[r] = NV_TELA_W - ANC(NV_DETP_X) * 2; }
  if (ehSerie()) {
    // The first four come from ABSOLUTE MEASUREMENT on the reference; they are not a stacking.
    // The lower ones (comments) are: they come after the cast, whose height is known.
    const float G[N_SECOES] = {
      NV_DETP_G_TEMP - heroSobe(), NV_DETP_G_EP - heroSobe(), NV_DETP_G_ABAS - heroSobe(),
      NV_DETP_G_ELENCO - heroSobe(), 0, 0   // Casa (2026-12-15): item 51, see DET_HERO_SOBE
    };
    float y;
    for (r = 0; r < N_SECOES; r++) {
      topoSec[r] = conteudoSec[r] = ANC(G[r]) +
        (r >= SEC_ABAS_INFO && r <= SEC_ELENCO ? epExtraAltura() : 0);
      // NOTES on the series: right below the episodes, where the tabs used to start (G_ABAS); the
      // whole block pushes the tabs and the cast (epExtraAltura).
      if (r == SEC_NOTAS) {
        topoSec[r] = conteudoSec[r] = notasTopoSerie();
        if (secaoN(r) > 0) conteudoSec[r] += NV_DETF_CAB_H + NV_DETF_CAB_GAP;
      }
      // SEASON NUMBERS right after the Notes; the title belongs to the block itself.
      if (r == SEC_NUMEROS) topoSec[r] = conteudoSec[r] = numerosTopoSerie();
      if (r == SEC_PROGTEMP) topoSec[r] = conteudoSec[r] = progTopoSerie();
      alvoSec[r] = (r == SEC_ABAS_INFO) ? NV_DETP_ALVO_ABAS
                                        : NV_DETP_ALVO_FILEIRA;
    }
    alvoSec[SEC_NOTAS] = alvoQueCabe(alturaSecao(SEC_NOTAS));
    alvoSec[SEC_NUMEROS] = alvoQueCabe(alturaSecao(SEC_NUMEROS));
    alvoSec[SEC_PROGTEMP] = alvoQueCabe(alturaSecao(SEC_PROGTEMP));
    docFim = DET_DOC(NV_DETP_FIM);   // Casa (2026-12-15): item 51, see DET_HERO_SOBE
    // TRAKT SECTION ON THE SERIES: stacked below the cast, as in the reference. This was the
    // "falta a secao do trakt na de series": it existed only on the film.
    //
    // The base of the CAST comes from the SERIES measurements, not from NV_DETF_EL_ALT (193),
    // which is the height of the FILM's cast row. That is what I used before, and that is why
    // the Trakt section fell OVER the avatars.
    //
    // The stacking is: top of the row (EL_Y) + avatar + the gap to the name + the gap from the
    // name to the role + the role line. Plus ONE line of slack, because a long name wraps onto
    // two lines ("Geneva Robertson-Dworet" in the owner's own capture) and pushes the role down.
    y = baseDaAbaAtiva() + NV_DETP_EL_GAP_TRAKT;
    // Recommendations keep their own row and focus, directly below cast.
    topoSec[SEC_RELACIONADOS] = conteudoSec[SEC_RELACIONADOS] = y;
    if (secaoN(SEC_RELACIONADOS) > 0) {
      conteudoSec[SEC_RELACIONADOS] += NV_DETF_CAB_H + NV_DETF_CAB_GAP;
      y = conteudoSec[SEC_RELACIONADOS] + alturaSecao(SEC_RELACIONADOS) + NV_DETF_SEC_GAP;
      if (y + NV_DETF_PAD_FIM > docFim) docFim = y + NV_DETF_PAD_FIM;
    }

    // THE THREE AUDIENCE BANDS come before the comments, stacked by the same rule: they start
    // where the active tab ends and push whatever comes after. Height comes from the last drawing
    // (see audAlt), because each chart only says how much it occupied after being drawn.
    for (r = SEC_AUD_RADAR; r <= SEC_AUD_DIGITAL; r++) {
      topoSec[r] = conteudoSec[r] = y;
      if (secaoN(r) <= 0) continue;
      y += alturaSecao(r) + NV_DETF_SEC_GAP;
      { float fim = y + NV_DETF_PAD_FIM - NV_DETF_SEC_GAP;
        if (fim > docFim) docFim = fim; }
    }
    // NOTES: heatmap per source and episode grid, with its own header like the trailers right
    // below (group top = title line).
    for (r = SEC_NOTAS_EP; r <= SEC_NOTAS_EP; r++) {
      topoSec[r] = conteudoSec[r] = y;
      if (secaoN(r) <= 0) continue;
      conteudoSec[r] = y + NV_DETF_CAB_H + NV_DETF_CAB_GAP;
      y = conteudoSec[r] + alturaSecao(r) + NV_DETF_SEC_GAP;
      { float fim = y + NV_DETF_PAD_FIM - NV_DETF_SEC_GAP;
        if (fim > docFim) docFim = fim; }
    }
    // TRAILERS ON THE SERIES (#123), in the position the enum already gave them (after the
    // audience, before the comments: the D-pad order). With a header, as on the film: the group
    // top is the title line, the content below.
    topoSec[SEC_TRAILERS] = conteudoSec[SEC_TRAILERS] = y;
    if (secaoN(SEC_TRAILERS) > 0) {
      conteudoSec[SEC_TRAILERS] = y + NV_DETF_CAB_H + NV_DETF_CAB_GAP;
      y = conteudoSec[SEC_TRAILERS] + alturaSecao(SEC_TRAILERS) + NV_DETF_SEC_GAP;
      { float fim = y + NV_DETF_PAD_FIM - NV_DETF_SEC_GAP;
        if (fim > docFim) docFim = fim; }
    }
    // MUSIC ON THE SERIES: the album of the chosen season, with a header, between the trailers
    // and the comments (the D-pad order).
    topoSec[SEC_MUSICAS] = conteudoSec[SEC_MUSICAS] = y;
    if (secaoN(SEC_MUSICAS) > 0) {
      conteudoSec[SEC_MUSICAS] = y + NV_DETF_CAB_H + NV_DETF_CAB_GAP;
      y = conteudoSec[SEC_MUSICAS] + alturaSecao(SEC_MUSICAS) + NV_DETF_SEC_GAP;
      { float fim = y + NV_DETF_PAD_FIM - NV_DETF_SEC_GAP;
        if (fim > docFim) docFim = fim; }
    }
    topoSec[SEC_COMENTARIOS] = conteudoSec[SEC_COMENTARIOS] = y;
    if (secaoN(SEC_COMENTARIOS) > 0) {
      y += alturaSecao(SEC_COMENTARIOS) + NV_DETF_SEC_GAP;
      float fim = y + NV_DETF_PAD_FIM - NV_DETF_SEC_GAP;
      if (fim > docFim) docFim = fim;
    }
    // Studios/networks stack AFTER the comments, as on the web (renderCompanySections builds the
    // section at the end of the page body).
    topoSec[SEC_ESTUDIOS] = conteudoSec[SEC_ESTUDIOS] = y;
    // With its own header, like the trailers above and the film: the group top is the title line
    // and the content sits NV_DETF_CAB_H + NV_DETF_CAB_GAP below.
    if (secaoN(SEC_ESTUDIOS) > 0)
      conteudoSec[SEC_ESTUDIOS] = y + NV_DETF_CAB_H + NV_DETF_CAB_GAP;
    // STUDIOS STOPPED BEING THE LAST one and so it started to ADVANCE `y`. Before, it only
    // measured its own end for docFim; with the phrases section below it, not advancing here
    // put the two at the same top, the same defect the Trakt section had against the cast avatars.
    if (secaoN(SEC_ESTUDIOS) > 0) {
      y = conteudoSec[SEC_ESTUDIOS] + alturaSecao(SEC_ESTUDIOS) + NV_DETF_SEC_GAP;
      float fim = y + NV_DETF_PAD_FIM - NV_DETF_SEC_GAP;
      if (fim > docFim) docFim = fim;
    }
    topoSec[SEC_FRASES] = conteudoSec[SEC_FRASES] = y;
    if (secaoN(SEC_FRASES) > 0) {
      float fim = y + alturaSecao(SEC_FRASES) + NV_DETF_PAD_FIM;
      if (fim > docFim) docFim = fim;
    }
    return;
  }
  { float y = DET_DOC(NV_DETF_HERO_FIM);   // Casa (2026-12-15): item 51, see DET_HERO_SOBE
    for (int o = 0; o < N_ORDEM; o++) {
      float h;
      r = ORDEM_FILME[o];
      topoSec[r] = conteudoSec[r] = y;
      alvoSec[r] = NV_DETP_ALVO_FILEIRA;
      // An absent section takes no height, except the CAST while the film's meta is loading: the
      // row reserves the place and receives the skeleton, so the page does not jump when the actors
      // arrive.
      if (secaoN(r) <= 0 && !(r == SEC_ELENCO && elencoCarregando()) &&
          !(r == SEC_RELACIONADOS && relacionadosCarregando())) continue;
      if (cabecalhoDe(r)) {
        conteudoSec[r] = y + NV_DETF_CAB_H + NV_DETF_CAB_GAP;
        y = conteudoSec[r];
      }
      h = alturaSecao(r);
      y += h + NV_DETF_SEC_GAP;
    }
    // REAL end of the document, not the series' 2473: a film is much shorter, and copying that
    // number would let the page scroll well past the end.
    docFim = y - NV_DETF_SEC_GAP + NV_DETF_PAD_FIM;
    if (docFim < NV_TELA_H) docFim = NV_TELA_H;
    alvoSec[SEC_NOTAS] = alvoQueCabe(alturaSecao(SEC_NOTAS)); }
}

// The tabs are DYNAMIC, as on the web: renderSeriesInsightSection (metaDetailsScreen.js:3751)
// only adds "Mais como este", "Trailer" and "Colecao" when the matching list has items, and
// hides the whole bar when only one tab is left. The port hard-coded all four, and the last
// three all fell into "Sem informacao para esta aba.", which is exactly what the web avoids
// by not showing the tab.
//
// Here there are two: cast (always) and reviews (when there is a rating). Similar titles and
// trailer have no source in this port; when they do, they enter this table.
typedef enum { ABA_ELENCO, ABA_AVALIACOES, ABA_RELACIONADOS, ABA_COLECAO,
               ABA_COMENTARIOS, ABA_NFIXAS } AbaInfoId;
// THE LABELS ARE THE DEVICE'S, not the web's. Read from the "Furious" series bar on the TCL:
// "Direção e Elenco | Avaliações | Recomendações | Trailer". "Criador e elenco" and
// "Mais como este" came from NuvioWeb and do not exist there.
//
// "Coleção" and "Comentários" stay: they are data this port HAS and that the reference bar
// did not show for that title (it drops the tabs with no content, and the measured series had
// neither a collection nor comments). Removing the two would hide what the app already knows
// how to show.
static const char *ABA_ROTULO[ABA_NFIXAS] = {
  "Direção e Elenco", "Avaliações", "Recomendações", "Coleção", "Comentários"
};

// IMDb rating of the open title, 0 when there is none.
static int notaDe(int i) {
  const CatItem *ci = cat_item(i);
  return ci ? imdbnota_obter(ci->imdb, ci->nota, !strcmp(ci->tipo,"series")) : 0;
}
// What the "Notas" section and the title line know about the open title: the ratings of each
// source (the ones the person hid in Settings already arrive zeroed, and IMDb falls back to the
// catalog reserve when MDBList did not answer) and, on a series, the functions that deliver the
// per-episode ratings. Cheap: it is called several times per frame (stacking, focus, drawing).
static const NotasSecao *notasDados(void) {
  static NotasSecao s;
  int i;
  for (i = 0; i < EX_NFONTES; i++) s.cru[i] = extras_nota(i);
  if (!s.cru[EX_IMDB] && ajustes_mdblist_fonte(EX_IMDB)) s.cru[EX_IMDB] = notaDe(idx);
  // Casa (2026-12-18): cat_item() returns NULL for an instant while the catalog is swapped (the swap publishes
  // n = 0 first). Leaving the player rebuilds Continue Watching in that window, and this unchecked read crashed
  // the Mi Box (SIGSEGV in reacao_nota, fault address = offsetof(CatItem, imdb)). One read, then the check.
  { const CatItem *ciN = cat_item(idx); s.notaPessoal = ciN ? reacao_nota(ciN->imdb) : 0; }
  s.nTemp = ehSerie() ? extras_n_temporadas() : 0;
  s.tempNum = extras_temporada_numero;
  s.nEps = extras_n_eps;
  s.epNum = extras_ep_numero;
  s.epNota = extras_ep_nota;
  return &s;
}
// Casa (2026-12-18): the green thumb of the open title, the average of its ratings frozen once shown (polegar.h): the
// same number the home hero showed for it, and one that does not change as MDBList's ratings land after Trakt's.
static int polegarAberto(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci || !ci->imdb[0]) return 0;
  { int fixo = polegar_fixo(ci->imdb); if (fixo) return fixo; }
  return polegar_valor(ci->imdb, polegar_media(notasDados()->cru), extras_notas_prontas(), SDL_GetTicks());
}

// How many items the Reviews tab has to focus: the seasons, on a series; the rating cards, on a
// film. It only serves navigation: the drawing already knows what to show in each case.
static int nAvaliaveis(void) {
  int i, n = 0;
  if (ehSerie() && extras_n_temporadas() > 0) return extras_n_temporadas();
  for (i = 0; i < EX_NFONTES; i++) {
    int v = extras_nota(i);
    // The catalog fallback also disappears when the source is turned off: "esconder IMDb" means
    // hiding the card, not only the mdbList rating.
    if (i == EX_IMDB && !v && ajustes_mdblist_fonte(EX_IMDB)) v = notaDe(idx);
    if (v) n++;
  }
  return n;
}

static int abaDisponivel(int id) {
  switch (id) {
    case ABA_ELENCO:       return 1;
    // ONE of the ratings is enough for the tab to be worth it; a missing card shows "-", which is
    // what the web does.
    // Removed on 30/09 at the owner's request ("tirar a aba avaliacoes que ja temos o componente
    // novo"): the per-season ratings live in the NOTAS section, stacked right below the audience,
    // and the tab repeated the same number in a second place.
    case ABA_AVALIACOES:   return 0;
    case ABA_RELACIONADOS: return 0; // Dedicated row below cast, for films and series.
    case ABA_COLECAO:      return extras_n_colecao() > 1;
    // No comments tab: on the reference they are a stacked SECTION, and the tabs measured on the TCL
    // are just Direção e Elenco / Avaliações / Recomendações. Keeping both would show the same
    // content in two places.
    case ABA_COMENTARIOS:  return 0;
    default:               return 0;
  }
}
// Translates the visible position `c` to the tab id.
static int abaIdDe(int c) {
  for (int id = 0, v = 0; id < ABA_NFIXAS; id++)
    if (abaDisponivel(id) && v++ == c) return id;
  return ABA_ELENCO;
}
static int nAbasInfo(void) {
  int n = 0;
  for (int id = 0; id < ABA_NFIXAS; id++) if (abaDisponivel(id)) n++;
  return n;
}

// MUSIC: film = the film's soundtrack; series = album of the chosen season (Specials has none).
// Without an IMDb id there is nothing to ask.
static int musTemp(void) { return ehSerie() ? temporadaEm(temporada) : 0; }
static MusEstado musEstadoAtual(MusAlbum *out) {
  const CatItem *ci = cat_item(idx);
  if (!ci || !ci->imdb[0] || (ehSerie() && musTemp() <= 0)) return MUS_NADA;
  return mus_estado(ci->imdb, musTemp(), out);
}
static void musAbrir(void);
static void musPedir(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci || !ci->imdb[0] || (ehSerie() && musTemp() <= 0)) return;
  mus_pedir(ci->imdb, ci->titulo, atoi(ci->meta), musTemp());
}


static int  secaoN(int r);
static int  secaoColunas(int r);
static int  temporadaEm(int c);
static float larguraTemporada(int c);
static float larguraAbaInfo(int i);

// NULL when unknown, not a fallback list. The fixed lists that used to be here existed so the app
// could run with just a loose folder of images, but the price was that a REAL title with no
// loaded name would show up called "Ruptura" or "Silo", indistinguishable from true data. Whoever
// draws it omits whatever comes back NULL.
static const char *tituloDe(int i) {
  const CatItem *c = cat_item(i);
  return (c && c->titulo[0]) ? c->titulo : NULL;
}
static const char *generoDe(int i) {
  const CatItem *c = cat_item(i);
  return (c && c->genero[0]) ? c->genero : NULL;
}
// Empty when unknown. The reserve list that used to be here stamped "2025 · 1 h 54 min" on a
// title whose metadata had not arrived yet: year and duration INVENTED, on the hero's meta line,
// next to real data. partirMeta already handles an empty string and returns both fields empty;
// whoever draws it omits each one of them.
static const char *fichaDe(int i) {
  const CatItem *c = cat_item(i);
  return (c && c->meta[0]) ? c->meta : "";
}
static const char *sinopseDe(int i) {
  const CatItem *c = cat_item(i);
  return (c && c->sinopse[0]) ? c->sinopse : NULL;
}
// THE ART THE DETAIL OPENED WITH IS THE ART UNTIL IT CLOSES.
//
// Owner's request (19/09): "a arte ta boa quando abre o filme, nao tem necessidade nenhuma de
// trocar; alem de ficar feio tudo atualizando o tempo todo". What was swapping: discovery
// enriches the OPEN title in a thread (TMDB id, localized title, logo in the configured
// language, w1280 backdrop) and writes into the CatItem. The detail, reading cat_item() every
// frame, redrew with the new logo a few seconds after opening, and with a new backdrop when the
// catalog had only brought the poster. From the sofa, that is the art "reloading".
//
// Freeze: on opening, the URL of the backdrop and the logo is kept; while open, those are the
// ones shown. Enrichment keeps happening and stays in the catalog: the next opening, and the home,
// already see the localized logo. With no logo at all on opening, whatever arrives gets in (empty
// is not "good art").
// arteFixa at the texture cap (#361): when the title has no backdrop it is the poster itself,
// which goes to 2048. At 512 the ~600-character poster became a 404 just on the title page. The
// logo then follows CatItem.logo (512).
static char arteFixa[NV_TEX_URL_MAX], logoFixo[512], logoCatalogoFixo[512];
static int  arteFixaPoster;

static GfxRect morphLogo;   // the hero's logo on the last frame (player_morph_de)
static const char *logoDe(int i) {
  const CatItem *c = cat_item(i);
  if (i == idx && logoFixo[0] && !tex_falhou(logoFixo)) return logoFixo;
  if (i == idx) logoFixo[0] = 0;
  if (i == idx) {
    const char *u = artehero_logo_sessao(c);
    if (u) {
      snprintf(logoFixo, sizeof logoFixo, "%s", u);
      if (c && c->logo[0])
        snprintf(logoCatalogoFixo, sizeof logoCatalogoFixo, "%s", c->logo);
    }
    return u;
  }
  // THE CATALOG KEEPS THE LOGO IN `original`, which on TMDB is 4127 px wide for a drawing of at most
  // 1000 (NV_DETW_LOGO_MAXW). Same as the backdrop: whoever knows the drawing's size is whoever
  // draws it, so the policy stays in artehero.c and the catalog URL does not change.
  if (c && c->logo[0]) return artehero_url_logo(c->logo);
  return NULL;
}
static const char *arteDeViva(int i);
static const char *arteDe(int i) {
  // "TROCAR ARTE" OPEN (#142): the page shows the already-loaded preview of the thumbnail in focus.
  // That is what makes the vivid Cor and the veil follow the choice before OK, with no path of its own.
  if (i == idx) { const char *pv = trocaarte_previa_fundo(); if (pv) return pv; }
  // Frozen, BUT NOT STUCK ON A 404: the URL of the chosen source may be virtual (TMDB/Trakt by id,
  // artereserva.h), and it is only known whether it exists after the download. If it fails, it is
  // released and chosen again (falls to the next one).
  // FROZEN ON THE POSTER, AND THE BACKDROP ARRIVED: released. A title opened from the Recommendations
  // is born from a SEED (only title and poster) and the record brings the backdrop 1-2 s later; the
  // page was left with the poster stretched until it closed (owner, 05/10/2026). It only applies in
  // this direction: backdrop for backdrop does not swap.
  if (i == idx && arteFixa[0] && arteFixaPoster) {
    const CatItem *c = cat_item(i);
    // A REAL backdrop arrived: the poster that the seed repeated in `backdrop` (recommendation/filmography
    // without its own backdrop) does not count, it is the same URL as the poster (#502/#503).
    if (c && c->backdrop[0] && strcmp(c->backdrop, c->poster)) {
      const char *u = arteDeViva(i);
      if (u && strcmp(u, arteFixa)) { arteFixa[0] = 0; arteFixaPoster = 0; }
    }
  }
  if (i == idx && arteFixa[0] && !tex_falhou(arteFixa)) return arteFixa;
  { const char *u = arteDeViva(i);
    if (i == idx && u) {
      const CatItem *c = cat_item(i);
      snprintf(arteFixa, sizeof arteFixa, "%s", u);
      // Marked HERE, together with the freeze: arteDetalheEhPoster only marked if it was called before this
      // one, and after it returned the factory 0. A poster in place of the backdrop (recommendation seed that
      // repeated the poster in `backdrop`) counts as a poster: that is what makes the swap above fire when
      // the real backdrop arrives (#502/#503).
      arteFixaPoster = c && c->poster[0] && !strcmp(u, c->poster);
    }
    return u; }
}
static const char *arteDeViva(int i) {
  const CatItem *c = cat_item(i);
  // A detail must never inherit the art of another catalog position. When the title's own backdrop is
  // missing, the renderer shows the neutral state and keeps the layout, waiting for any enrichment of the
  // same item.
  // FULL SCREEN NEEDS THE LARGE ART. The backdrop stored in the catalog was sized for the CARD (the TMDB
  // path comes in as w1280); drawing that at 1920 enlarges it 1.5x. artehero_url moves up to the large
  // version of the same art and, when there is no backdrop at all and the title has an IMDb id, builds
  // the metahub URL, which is a real backdrop instead of the stretched poster.
  // THE SOURCE AND THE RULE OF THE HIGHLIGHT (artehero_url_destaque): with "Destaque com outra arte" off,
  // it is the card's photo; on, it is the same one the home highlight showed: opening the title does not
  // swap the photo in either case.
  if (c && (c->backdrop[0] || c->imdb[0])) {
    const char *grande = artehero_url_destaque(c, ajustes_hero_fonte(),
                                               ajustes_hero_arte_diferente());
    if (grande) return grande;
  }
  // The title's own poster is the safe fallback. The drawing treats it as contained art, not as a 16:9
  // cover, to preserve faces, lettering and proportion.
  if (c && c->poster[0]) return c->poster;
  return NULL;
}

static int arteDetalheEhPoster(int i) {
  const CatItem *c = cat_item(i);
  // Frozen together with the art: the answer describes the stored URL, not whatever the enrichment may
  // have put into the catalog since.
  if (i == idx && trocaarte_previa_fundo()) return 0;   // previa: sempre fundo
  if (i == idx && arteFixa[0]) return arteFixaPoster;
  { const char *u = arteDeViva(i);
    int r = c && c->poster[0] && u && !strcmp(u, c->poster);
    if (i == idx) arteFixaPoster = r;
    return r; }
}

int detail_arte_titulo(const CatItem *titulo, char *saida, size_t tam, int *poster) {
  const CatItem *c;
  const char *u;
  if (saida && tam) saida[0] = 0;
  if (poster) *poster = 0;
  if (!titulo || !saida || !tam || !aberto || saindo || !idxTemCopia ||
      !idxImdb[0] || strcmp(titulo->imdb, idxImdb) ||
      strcmp(titulo->tipo, idxCopia.tipo)) return 0;
  c = cat_item(idx);
  if (!c || strcmp(c->imdb, idxImdb) || strcmp(c->tipo, titulo->tipo)) return 0;
  u = arteDe(idx);
  if (!u || !*u || strlen(u) >= tam) return 0;
  snprintf(saida, tam, "%s", u);
  if (poster) *poster = arteDetalheEhPoster(idx);
  return 1;
}

static int epFuros(GfxRect *holes);
static void desenhaArteDetalhe(GfxRect alvo, GLuint tex, const char *arte,
                               int poster, float alpha, float pg) {
  if (!tex) {
    gfx_cor(alvo, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, alpha);
    return;
  }
  gfx_tex_aspect_atual = tex_aspecto(arte);
  if (!poster) {
    // uFoco = strength of the vignette: it falls with the scroll (pg) and through the "Escurecimento do
    // fundo" setting (0 = clean art).
    float veu = (1.0f - pg) * ajustes_detalhe_veu();
    // TRAILER PLAYING BEHIND THE CANVAS: it opens the hole, the art fades over it (trailerFade) and the
    // vignette stays as a veil with alpha, so the text keeps resting on the same darkness. The fallback
    // poster does not enter here: the hole is the whole area, and the contained poster does not cover it.
    if (trailerFade > 0.005f && trailer_aberto() && !trailer_cheia()) {
      gfx_furo(alvo);
      if (trailerFade < 0.995f)
        gfx_rect(alvo, tex, GFX_DETALHE, veu, 0, 0, 0.0f, 0, 0, 0, alpha * (1.0f - trailerFade));
      // In cinema mode the text block leaves: the veil leaves with it (it stays at 15%, so the small logo in
      // the corner does not float over a bright scene).
      gfx_rect(alvo, 0, GFX_DETALHE, veu * (1.0f - 0.85f * trailercinema_t(&trailerCinema)), 1.0f, 0, 0.0f, 0, 0, 0, alpha * trailerFade);
      trailer_base_desenhar(alvo, alpha * trailerFade);
    } else {
      GfxRect holes[N_ITENS * 2];
      int n = epFuros(holes);
      gfx_rect_furos(alvo, tex, GFX_DETALHE, veu, 0, 0, 0, 0, 0, 0, alpha, holes, n);
    }
  } else {
    float ap = gfx_tex_aspect_atual > 0.05f ? gfx_tex_aspect_atual : (2.0f / 3.0f);
    float h = alvo.h * 0.90f, w = h * ap, maxW = alvo.w * 0.42f;
    if (w > maxW) { w = maxW; h = w / ap; }
    GfxRect r = { alvo.x + alvo.w - w - 72.0f,
                  alvo.y + (alvo.h - h) * 0.5f, w, h };
    gfx_rect(r, tex, GFX_HERO, 0, 0, 0, 0, 0, 0, 0, alpha);
  }
  gfx_tex_aspect_atual = 0.0f;
}
static int ehSerie(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci) return 0;
  if (ci->tipo[0]) return strcmp(ci->tipo, "series") == 0;
  return cat_n_episodios(idx) > 0;
}

static float suave(float x) {
  x = anim_clamp(x, 0.0f, 1.0f);
  return 1.0f - (1.0f - x) * (1.0f - x) * (1.0f - x);
}
static float fase2(void) { return suave((t - 0.45f) / 0.55f); }

// Preserve the approved weight using the same cached glyph texture.
static void txt_peso(TxtLinha l, float x, float y, float a, float grossura) {
  txt_desenhar_peso(l, x, y, a, grossura);
}

// AUDIT (tools/auditoria-release.sh): one line when the episode count of the open page changes. It is
// what the Mac smoke test reads to tell whether the series opened with the list; a screenshot does not
// say that on its own.
static int audIdx = -1, audN = -2;
static void auditoriaEpisodios(void) {
  const CatItem *ci;
  int n;
  if (!aberto || saindo || !ehSerie() || !(ci = cat_item(idx))) return;
  n = cat_n_episodios(idx);
  if (idx == audIdx && n == audN) return;
  audIdx = idx; audN = n;
  printf("[detail] episodios na pagina: %s %d\n", ci->imdb, n);
  fflush(stdout);
}

static void abrirInterno(const HomeItem *it) {
  musicaui_fechar();
  sinopse_fechar();
  pediuMenu = 0;
  pessoaBuscaCancelar();
  audIdx = -1;
  marco("detail_abrir");
  // THE PREVIOUS TITLE MAY HAVE LEFT A THREAD OPEN. Switching title from inside (an actor credit, a "More
  // like this") reopens this screen without going through the close, and without this the requests of the
  // old series kept going out to a page nobody was looking at any more. Both modules stop at the next
  // episode boundary and discard the rest; serieaud_abrir/seriefrases_abrir clear the mark on their own.
  serieaud_fechar();
  seriefrases_fechar();
  trocaarte_fechar();
  audAberta = 0; audTempAberta = -1; audTempVista = -1; frasesAberta = 0;
  item = *it;
  aberto = 1; saindo = 0; nivel = 0; botao = 0; focoAmigos = 0;
  amtui_fechar();
  notasui_folha_fechar(1);   // Casa (2026-12-15): item 25, a new title starts with the ratings sheet shut
  detmais_zerar();
  polZerar();   // Casa (2026-12-15): item 50, a new title starts with the thumbs chooser shut
  heroReiniciar();
  t = 0.0f; pg = 0.0f; scrollY = 0.0f; velY = 0.0f; abaInfo = 0; pessoaAberta = 0;
#ifdef NV_TOUCH_UI
  memset(&toqueDetalhe, 0, sizeof toqueDetalhe);
  memset(toqueSec, 0, sizeof toqueSec);
  memset(&toqueColecao, 0, sizeof toqueColecao);
  memset(&toquePessoa, 0, sizeof toquePessoa);
  toqueSecAtiva = -1; toquePessoaOffset = 0;
#endif
  relFoco = 0; colListaAberta = 0; colListaFoco = 0;
  colListaScroll = colListaVel = 0.0f; pedAbrir = -1; ratTemp = 0; ratSinc = 0;
  trailerDesde = 0; trailerTentado = 0; trailerFade = 0.0f;
  trailerEtapa = 0; trailerPrazo = 0;
  trailerSemFonteLogado = 0;
  trailercinema_zerar(&trailerCinema);
  idx = it->indice;
  { const CatItem *ci = cat_item(idx);
    if (ci && !strcmp(ci->tipo, "movie")) agenda_filme_aberto(ci->imdb); }
  titulo_tempo_inicio(&detalheTempo, "detalhe", cat_item(idx));
  // THE POSTER'S TRAILER CONTINUES HERE, WITH SOUND (requested by rawldon, canary tpk-janela; only the .tpk,
  // NV_TRAILER_CONTINUA_DETALHE in trailerfonte.h). If the home highlight is playing the trailer of THIS
  // title, the page adopts it: same player, no reopening, full screen and sound. It respects "Trailer
  // automatico" (off = closes, as before). Any other case closes, as always. The Trailer button (full
  // screen) does not change.
  { int adotou = 0;
#if NV_TRAILER_CONTINUA_DETALHE
    const CatItem *ciA = cat_item(idx);
    if (trailer_aberto() && !trailer_cheia() && trailer_tocando() &&
        trailer_dono() == TRAILER_DONO_HOME && ciA && ciA->imdb[0] &&
        !strcmp(trailer_dono_imdb(), ciA->imdb)) {
      if (!ajustes_trailer_auto()) {
        printf("[trailer] detalhe: trailer do cartaz nao continua (Trailer automatico desligado)\n");
        fflush(stdout);
      } else {
        GfxRect telaA = { 0, 0, NV_TELA_W, NV_TELA_H };
        adotou = trailer_continuar(telaA, ajustes_trailer_som());
        if (adotou) {
          trailer_marcar_dono(TRAILER_DONO_DETALHE, ciA->imdb);
          // Already playing: without waiting for the art to fade, and without the cinema mode straight away (the
          // person opened it to READ the page; the trailer keeps going behind).
          trailerTentado = 1; trailerFade = 1.0f; trailerCinema.tocavaAntes = 1;
          printf("[trailer] detalhe: continua o trailer do cartaz %s (%s)\n",
                 trailer_com_som() ? "com som" : "mudo", ciA->imdb);
          fflush(stdout);
        }
      }
    }
#endif
    if (!adotou) trailer_fechar(); }
  revistaVista = cat_revisao();
  // THE PAGE ASKS FOR ITS OWN LIST. Only app.c was asking, and only when the sources target CHANGES: reopening
  // the series that is playing (from the island, from the mini player) has the same target, and the page
  // opened with an empty track and no request at all, without the episode cards (owner's TCL, 2.0.3).
  epGerConferido = 0;
  // Keeps the identity and the copy BEFORE any republishing. See revalidarIdx.
  arteFixa[0] = logoFixo[0] = logoCatalogoFixo[0] = 0;
  arteFixaPoster = 0;   // arte nova por abertura
  { const CatItem *ci0 = cat_item(idx);
    idxImdb[0] = 0; idxTemCopia = 0;
    if (ci0) {
      snprintf(idxImdb, sizeof idxImdb, "%s", ci0->imdb);
      idxCopia = *ci0; idxTemCopia = 1;
    } }
  { const CatItem *ci0 = cat_item(idx);
    artehero_logo_sessao_iniciar(ci0);
    const char *logo = logoDe(idx);
    GLuint tex = logo ? tex_obter_logo_larg_qualquer(logo, NV_DETW_LOGO_MAXW) : 0;
    titulo_tempo_logo(&detalheTempo, "detalhe", logo, tex, 0);
  }
  // Trakt rating, comments and related titles. Requested on OPENING and not on drawing: the tabs only
  // appear once the data arrives, and requesting on the drawing would make the tab bar appear with the title
  // already on screen.
  //
  // WITHOUT `if (imdb[0])`: a title with no id also goes through extras_pedir, which is what zeroes what the
  // previous title published (issue #60, see extras.c).
  { const CatItem *ci = cat_item(idx);
    extrasSerie = ehSerie();
    extras_pedir(ci ? ci->imdb : "", extrasSerie, ci ? ci->tmdb : 0);
    // Casa (2026-12-15): the parents guide for the Details table (issue #4); idempotent per id.
    // Casa (2026-12-15): item 52, series too: the hero shows the warnings under the meta line on both types (the table stays films only).
    if (ci && ci->imdb[0] && (ajustes_classif_player() || ajustes_selo_icones())) parental_pedir(ci->imdb);   // Casa (2026-12-15): the Details badge icons need the guide too, whatever the player setting
    // Requesting now is what leaves the trailer ready when the page settles. Apple on both targets; IMDb on the
    // LG and, on Samsung, only through the recommendations service (the API requires a Referer, which the browser
    // does not let us set, and its CORS only accepts imdb.com: #136).
    if (trailer_suportado() && ci && ci->imdb[0]) {
      trailerapple_pedir(ci->imdb, ci->titulo, ci->meta, ehSerie());
      if (!trailerfonte_tizen() || trailerfonte_imdb_tizen()) trailerimdb_pedir(ci->imdb);
    }
  }
  // The tab marked has to be the one for the season of "Continuar assistindo", not the first episode's season
  // of the series. Issue #43: opening from the row with S2E2 in progress, the tab always lit up "Temporada 1"
  // (the first episode loaded), and the owner, going down to the episode row, saw the column RESET through
  // irParaTemporada (comment there: "trocar de aba REINICIA a fileira"), which pushed the focus back to the
  // season on display, which, since the tab had been the wrong one, was 1, and he read it as "went back to
  // T1E1". The root is the same in both: nothing here asked about the progress.
  //
  // Same priority as the "Retomar" button (see episodioAlvo, served by episodioPadrao): the local progress in
  // CatItem, which already arrives with the title, without depending on /shows/<id>/progress/watched, which has
  // not answered yet at this instant.
  temporada = 0;
  tempVistaId[0] = 0;   // Casa (2026-12-18): a reopen starts the season tracking afresh
  epAncora = 0;
  epEscolhido = 0;
  comentEp = 0;  // Every title opens on show comments, never a previous episode.
  comEpT = comEpE = 0;
  comPicando = 0;
  { const CatItem *ci0 = cat_item(idx);
    int t = 0, e = 0, achou = 0;
    achou = episodioPadrao(&t, &e, NULL);
    if (achou && ci0) {
      int k, n = cat_n_episodios(idx), i, col = 0, achouCol = -1;
      for (k = 0; k < ci0->nTemporadas; k++)
        if (ci0->temporadas[k] == t) { temporada = k; break; }
      for (i = 0; i < n; i++) {
        const CatEp *ep = cat_episodio(idx, i);
        if (!ep || ep->temporada != t) continue;
        if (ep->episodio == e) { achouCol = col; break; }
        col++;
      }
      if (achouCol >= 0) epAncora = achouCol;
    } }
  int cols[N_SECOES]; for (int i = 0; i < N_SECOES; i++) cols[i] = secaoColunas(i);
  focus_iniciar(&foco, N_SECOES, cols);
  // WITHOUT THIS, going down from the hero (foco.coluna = 0, the lowest row) and switching tab (irParaTemporada)
  // rewrite both values above with zero before the user touches anything: colunaLembrada is the MEMORY that
  // focus_mover consults when entering a row (focus.c:26), and it is born zeroed by focus_iniciar's memset. Seeding
  // it here is the only way for the page to remember where the progress was.
  foco.colunaLembrada[SEC_TEMPORADAS] = colTemp(temporada);
  foco.colunaLembrada[SEC_EPISODIOS]  = epAncora;
  memset(animFoco, 0, sizeof animFoco);
  memset(scrollSec, 0, sizeof scrollSec); memset(velSec, 0, sizeof velSec);
  memset(revEp, 0, sizeof revEp); memset(revRel, 0, sizeof revRel);
}

void detail_fechar(void) {
  pedTrailer = 0;   // Casa (2026-12-11): a pending Discover trailer dies with the page
  musicaui_fechar();
  pessoaBuscaCancelar();
  sinopse_fechar();
  if (!aberto || saindo) return;
  pessoaAberta = 0;
  nivel = 0;
  saindo = 1;
}

// SECO: the next detail_atualizar already ends it (the same end as the exit spring, with the logo restored),
// so the page does not fold up over the home.
void detail_fechar_seco(void) {
  musicaui_fechar();
  pessoaBuscaCancelar();
  sinopse_fechar();
  if (!aberto) return;
  pessoaAberta = 0;
  nivel = 0;
  saindo = 1;
  t = 0.0f;
}

void detail_mostrar_pessoa(long tmdb, const char *nome, const char *foto) {
  if (!aberto || (tmdb <= 0 && !(nome && nome[0]))) return;
  pessoaBuscaCancelar();
  pessoa_pedir(tmdb, nome ? nome : "", foto ? foto : "");
  pessoaAberta = 1;
  pessoaFoco = 0;
  pessoaLinha = 0;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toquePessoa); toquePessoaOffset = 0;
#endif
}

static int pessoaResolver(void *arg) {
  struct PessoaBusca *b = arg;
  b->id = desc_buscar_pessoa(b->nome, b->titulo,
                            !strcmp(b->tipo, "movie") ? "movie" : "tv");
  SDL_AtomicSet(&b->pronta, 1);
  if (SDL_AtomicDecRef(&b->refs)) free(b);
  return 0;
}

static void pessoaBuscaAtualizar(void) {
  struct PessoaBusca *b = pessoaBusca;
  if (!b) return;
  const CatItem *ci = cat_item(idx);
  int atual = aberto && !saindo && b->geracao == pessoaGeracao && ci &&
              !strcmp(ci->imdb, b->imdb) && !strcmp(ci->tipo, b->tipo);
  if (!SDL_AtomicGet(&b->pronta)) {
    if (atual) ilha_atividade(i18n("Carregando…"), -1.0f);
    return;
  }
  pessoaBusca = NULL;
  if (atual) {
    if (b->id > 0) {
      if (cat_elenco_tmdb(idx, b->imdb, b->tipo, b->nome, b->id))
        detail_mostrar_pessoa(b->id, b->nome, b->foto);
    } else if (!b->id) {
      ilha_avisar("det-elenco-sem-pagina", ILHA_INFO, NULL,
                  i18n("Esta pessoa não tem página ainda"), 4000u, 0);
    } else {
      ilha_avisar("det-elenco-falha", ILHA_ERRO, NULL,
                  i18n("Não foi possível agora. Tente novamente."), 4000u, 0);
    }
  }
  if (SDL_AtomicDecRef(&b->refs)) free(b);
}

static void pessoaBuscar(const CatItem *ci, int coluna) {
  if (pessoaBusca) return;
  struct PessoaBusca *b = calloc(1, sizeof *b);
  if (!b) return;
  SDL_AtomicSet(&b->refs, 2); // Main thread and worker each own one reference.
  b->geracao = pessoaGeracao;
  b->titulo = ci->tmdb;
  snprintf(b->imdb, sizeof b->imdb, "%s", ci->imdb);
  snprintf(b->tipo, sizeof b->tipo, "%s", ci->tipo);
  snprintf(b->nome, sizeof b->nome, "%s", ci->elenco[coluna].nome);
  snprintf(b->foto, sizeof b->foto, "%s", ci->elenco[coluna].foto);
  pessoaBusca = b;
  ilha_atividade(i18n("Carregando…"), -1.0f);
  SDL_Thread *fio = SDL_CreateThread(pessoaResolver, "nv-pessoa-busca", b);
  if (fio) SDL_DetachThread(fio);
  else {
    b->id = -1;
    SDL_AtomicSet(&b->pronta, 1);
    SDL_AtomicDecRef(&b->refs);
  }
}

void detail_abrir(const HomeItem *it) {
  int replacing = aberto && !saindo;
  if (!replacing) { nVolta = 0; voltando = 0; }
  int pos = -1, n = 0;
  // CAROUSEL: only when the page is BORN from a row poster of the Dinamica (the opened item is the focused one on
  // the home). Switching title from inside (credit, "Mais como este") and the other opening paths work as always.
  carro = 0;
  // A title switched from inside the page (credits, "More like this") keeps the card the page first came from.
  if (!(aberto && !saindo)) {
    detOrigem = (GfxRect){ 0, 0, 0, 0 };
    if (it && ajustes_home_nuviofy() && it->rect.w >= 8.0f && it->rect.h >= 8.0f && it->rect.w < NV_TELA_W * 0.6f)
      detOrigem = it->rect;
  }
  if (!detalheRetrato() && !(aberto && !saindo) && it && ajustes_home_layout() == HOME_LAYOUT_DINAMICA)
    n = home_fileira_titulos(carIdx, CAR_MAX, &pos);
  if (n > 0 && pos >= 0 && carIdx[pos] == it->indice) {
    carro = 1; carN = n; carPos = carAplicado = pos; carBotaoFim = 0; carFocou = 0; carEsperaRect = 0;
    carOff = (float)pos; carVel = 0.0f; cartao = 1.0f; cartaoVel = 0.0f;
    memset(carPre, 0, sizeof carPre);
    carCheia = 0; carTxt = 1.0f; carTxtVel = 0.0f;
    carOrigem = it->rect;
    if (carOrigem.w < 8.0f || carOrigem.h < 8.0f)
      carOrigem = (GfxRect){ NV_TELA_W * 0.5f - 124.0f, NV_TELA_H * 0.5f - 186.0f, 248.0f, 372.0f };
    printf("[carrossel] abre %d/%d da fileira\n", pos + 1, n); fflush(stdout);
  }
  abrirInterno(it);
  // Whoever opens the detail from outside app.c's router (island, player, post-play) also has no episode list;
  // requesting it here is idempotent.
  if (it) desc_episodios_garantir(it->indice);
  if (replacing) t = pg = 1.0f; // Switch titles directly without exposing Home.
}

// Builds the title page that the strip left on the scene. Postponed until the strip has almost settled (see
// detail_atualizar): holding the arrow goes through the row without requesting extras, trailer and logo for
// each title along the way.
static int nBotoes(void);
static void carAplicar(void) {
  const CatItem *ci;
  HomeItem it;
  float t0 = t;
  if (!carro || carAplicado == carPos) return;
  ci = cat_item(carIdx[carPos]);
  if (!ci) { carPos = carAplicado; return; }
  memset(&it, 0, sizeof it);
  it.indice = carIdx[carPos];
  it.rect = carOrigem;
  it.arte = ci->poster[0] ? ci->poster : ci->backdrop;
  it.titulo = ci->titulo; it.genero = ci->genero; it.meta = ci->meta;
  abrirInterno(&it);
  t = t0;                       // the page is already open: does not reopen
  carAplicado = carPos;
  botao = carBotaoFim ? nBotoes() - 1 : 0;
  if (botao < 0) botao = 0;
  printf("[carrossel] titulo %d/%d: %s\n", carPos + 1, carN, ci->titulo); fflush(stdout);
}
// PREFETCH OF THE NEIGHBOURS (+1, then -1): meta and episode list ready before the focus arrives (C9, 2.0.3:
// "[meta]" and "[desc]" came out on arrival). Only with the title on the scene settled and no request of its own
// in flight; one thread at a time and one attempt per title and per opening (network down does not become a loop).
static void carPreBuscar(void) {
  static const int passo[2] = { 1, -1 };
  static int ligada = -1;
  int j;
  // Only to measure (A/B on the bench): NUVIO_CARROSSEL_PREBUSCA=0 turns it off. It is not a tuning setting.
  if (ligada < 0) { const char *e = getenv("NUVIO_CARROSSEL_PREBUSCA"); ligada = !(e && e[0] == '0'); }
  if (!ligada) return;
  if (desc_episodios_carregando(carIdx[carPos])) return;
  for (j = 0; j < 2; j++) {
    int k = carPos + passo[j], r;
    if (k < 0 || k >= carN || carPre[k]) continue;
    r = desc_episodios_precarregar(carIdx[k]);
    if (r < 0) return;
    carPre[k] = 1;
    if (r > 0) {
      const CatItem *ci = cat_item(carIdx[k]);
      printf("[carrossel] pre-busca %d/%d: %s\n", k + 1, carN, ci ? ci->titulo : "");
      fflush(stdout);
      return;
    }
  }
}
static void carPasso(int d) {
  if (carCheia || nivel > 0) return;
  int novo = carPos + d;
  if (novo < 0 || novo >= carN) return;
  carPos = novo;
  carBotaoFim = d > 0;
  // THE CARD'S TRAILER STOPS ON THE SPOT: no plan stuck behind the film strip. The new title waits its time again
  // (abrirInterno resets the attempt when the strip arrives).
  if (trailer_aberto() && !trailer_cheia()) trailer_fechar();
  trailerDesde = 0; trailerTentado = 0; trailerFade = 0.0f;
}

// The card's window on the scene THIS frame: card <-> full screen (card) and row poster <-> card (open/close, t).
static GfxRect carBuraco(float *raioPx) {
  GfxRect c = { CAR_X, CAR_Y, NV_TELA_W - 2.0f * CAR_X, NV_TELA_H - CAR_Y - CAR_BAIXO };
  float k = cartao, s = suave(t), r;
  GfxRect h = { c.x * k, c.y * k, NV_TELA_W + (c.w - NV_TELA_W) * k, NV_TELA_H + (c.h - NV_TELA_H) * k };
  r = CAR_RAIO * k;
  if (s < 0.9999f) {
    h.x = carOrigem.x + (h.x - carOrigem.x) * s;
    h.y = carOrigem.y + (h.y - carOrigem.y) * s;
    h.w = carOrigem.w + (h.w - carOrigem.w) * s;
    h.h = carOrigem.h + (h.h - carOrigem.h) * s;
    r = CAR_RAIO_HOME + (r - CAR_RAIO_HOME) * s;
  }
  if (raioPx) *raioPx = r;
  return h;
}
// Does the carousel draw the backdrop on this frame (sheet + cards)? On the settled full page the usual drawing comes
// back (desenhaArteDetalhe), which is the same pixel with the window at the size of the screen.
static float carFolha(void) { return anim_clamp(suave(t) * 3.0f, 0.0f, 1.0f); }
static int carDesenhaFundo(void) {
  return carro && (cartao > 0.002f || suave(t) < 0.999f || saindo);
}

int detail_aberto(void) { return aberto; }
// [frame] of the main: the page scrolling to the hero (up) or to the rows.
const char *detail_transicao(void) {
  if (!aberto || (fabsf(pg - pgAlvo) <= 0.02f && fabsf(velY) < 5.0f)) return "-";
  return pgAlvo < pg || velY < 0.0f ? "sobe" : "desce";
}
int detail_relogio_oculto(void) { return musicaui_aberta() || (aberto && carro && !carCheia && nivel == 0); }
// #407: detail_pediu_social is gone (UP at the top no longer opens the panel); the accessor stays for the linkage
// and returns 0, so the app.c path does not grow one more #ifdef because of a shortcut that no longer exists.
int detail_pediu_social(void) { return 0; }

// 0..1 of how much the detail has already taken the screen. The home reads this to MOVE THE ROWS DOWN while it
// enters: it is the movement the owner describes as "so os posters descem". It lives here and not in a shared
// variable because the spring that produces it is the same as the drawing's: two different clocks would drift apart.
// On the carousel the home does NOT move down: the poster opens over it, and it stays still underneath the sheet
// until it is covered.
float detail_progresso(void) { return aberto && !carro ? suave(t) : 0.0f; }

// Season and episode IN FOCUS, for whoever asks for a source.
//
// Without this, addons_buscar received only the series imdb and hard-coded ":1:1", and that is
// why the sources were always those of episode 1, whichever was chosen. It returns 0 when the
// focus is not on the episode row; in that case the caller falls to the first episode of the
// season on display, which is what the screen shows at the top.
// WHERE THE OWNER STOPPED, or where they should start.
//
// Three sources, in this order:
//   1. the episode IN FOCUS, when it is on the episode row: there the choice is explicit and
//      beats any history;
//   2. the episode IN PROGRESS (Trakt progress in the CatItem itself), which is the "Retomar";
//   3. the FIRST UNWATCHED, sweeping the seasons in order with the /shows/<id>/progress/watched
//      that extras.c already reads: the "Proximo".
//
// The comment that used to be here said the native catalog "does not keep which episodes have
// been seen". It does not, but extras_ep_visto() has known since the per-episode ratings panel
// was built: the statement went stale and the button kept pointing to T1E1 on a series already
// under way, which is what the owner reported.
//
// `origem` (optional) returns 1 = focus, 2 = resume, 3 = next, 0 = first.
// Casa (2026-12-15): the resume button started T1E1 on a series watched up to T1E6 (seen on the Mi Box) and the
// log could not say which branch chose it. The wrapper below logs every new choice with the inputs of each branch.
static int episodioPadrao0(int *temp, int *epis, int *origem);
static int episodioPadrao(int *temp, int *epis, int *origem) {
  static char ultId[64]; static int ultT = -9, ultE = -9, ultO = -9;
  int t = 0, e = 0, o = 0, ok = episodioPadrao0(&t, &e, &o);
  const CatItem *ci = cat_item(idx);
  if (ok && ci && (t != ultT || e != ultE || o != ultO || strcmp(ultId, ci->imdb))) {
    int vt = 0, ve = 0, xt = 0, xe = 0;
    int vk = vistoep_primeiro_nao_visto(ci->imdb, &vt, &ve), xk = extras_proximo_episodio(&xt, &xe);
    printf("[episodio] %s: chose S%dE%d (source %d; card S%dE%d progress %d; map first unwatched %s S%dE%d of %d entries;"
           " trakt next %s S%dE%d; progress ready %d)\n", ci->imdb, t, e, o, ci->temporada, ci->episodio,
           ci->progresso, vk ? "yes" : "no", vt, ve, vistoep_total(ci->imdb), xk ? "yes" : "no", xt, xe,
           extras_progresso_pronto());
    fflush(stdout);
    snprintf(ultId, sizeof ultId, "%s", ci->imdb); ultT = t; ultE = e; ultO = o;
  }
  if (origem) *origem = o;
  if (ok) { if (temp) *temp = t; if (epis) *epis = e; }
  return ok;
}

static int episodioPadrao0(int *temp, int *epis, int *origem) {
  const CatItem *ci = cat_item(idx);
  const CatEp *ep;
  if (origem) *origem = 0;
  // Em andamento: o item do "Continuar assistindo" traz temporada e episodio.
  if (ci && ci->progresso > 0 && ci->progresso < ajustes_cw_concluido() && ci->temporada >= 0 && ci->episodio > 0 &&
      !extras_ep_visto(ci->temporada, ci->episodio)) {
    if (temp) *temp = ci->temporada;
    if (epis) *epis = ci->episodio;
    if (origem) *origem = 2;
    return 1;
  }
  // Local history works before the asynchronous progress response arrives.
  { int t, e;
    if ((ci && vistoep_primeiro_nao_visto(ci->imdb, &t, &e)) ||
        extras_proximo_episodio(&t, &e)) {
      if (temp) *temp = t;
      if (epis) *epis = e;
      if (origem) *origem = 3;
      return 1;
    }
  }
  { int t, i, nt = extras_progresso_pronto() ? extras_n_temporadas() : 0;
    for (t = 0; t < nt; t++) {
      int tn = extras_temporada_numero(t), ne = extras_n_eps(t);
      for (i = 0; i < ne; i++) {
        int en = extras_ep_numero(t, i);
        if (en > 0 && !extras_ep_visto(tn, en)) {
          if (temp) *temp = tn;
          if (epis) *epis = en;
          if (origem) *origem = 3;
          return 1;
        }
      }
    } }
  // No history or everything watched: start from the first regular episode.
  ep = primeiroEpRegular();
  if (!ep) return 0;
  if (temp) *temp = ep->temporada;
  if (epis) *epis = ep->episodio;
  return 1;
}

static int episodioAlvo(int *temp, int *epis, int *origem) {
  const CatItem *ci = cat_item(idx);
  const CatEp *ep = foco.fileira == SEC_EPISODIOS && nivel > 0
                    ? cat_episodio(idx, epAbsoluto(foco.coluna)) : NULL;
  if (!ep) return episodioPadrao(temp, epis, origem);
  if (temp) *temp = ep->temporada;
  if (epis) *epis = ep->episodio;
  if (origem) *origem = (ci && ci->progresso > 0 && ci->progresso < ajustes_cw_concluido() &&
                         ci->temporada == ep->temporada && ci->episodio == ep->episodio) ? 2 : 1;
  return 1;
}

// Seed again when history or episodes arrive, until the user browses the rows.
static void sincronizarEpisodioPadrao(void) {
  const CatItem *ci = cat_item(idx);
  int t, e, k, c;
  if (epEscolhido || !ehSerie() || !ci) return;
  if (nivel > 0) { epEscolhido = 1; return; }
  if (!episodioPadrao(&t, &e, NULL)) return;
  for (k = 0; k < ci->nTemporadas; k++) if (ci->temporadas[k] == t) break;
  if (k >= ci->nTemporadas) return;
  temporada = k;
  foco.colunaLembrada[SEC_TEMPORADAS] = colTemp(k);
  for (c = 0; c < epVisiveis(); c++) {
    const CatEp *ep = cat_episodio(idx, epAbsoluto(c));
    if (ep && ep->episodio == e) {
      epAncora = c;
      foco.colunaLembrada[SEC_EPISODIOS] = c;
      break;
    }
  }
}

// The episode the COMMENTS follow: the last one stepped on by the focus; before the focus has
// passed through the episode row, the same target as the play button.
static int episodioDosComentarios(int *temp, int *epis) {
  if (foco.fileira != SEC_EPISODIOS && comEpT >= 0 && comEpE > 0) {
    *temp = comEpT; *epis = comEpE; return 1;
  }
  return episodioAlvo(temp, epis, NULL);
}

// Back to the "Episódio" pill with the episode the focus stepped on (comEpT/comEpE follow the
// focus on the episode row, see detail_atualizar).
static void comentariosVoltar(void) {
  // Captures the focused episode HERE: the SDL loop processes all events before detail_atualizar,
  // so Right + OK in the same batch left comEpT/comEpE one episode behind. The remembered column is
  // also the one the reopening uses.
  if (foco.fileira == SEC_EPISODIOS) {
    const CatEp *ep = cat_episodio(idx, epAbsoluto(foco.coluna));
    if (ep) { comEpT = ep->temporada; comEpE = ep->episodio; }
    epAncora = foco.coluna;
    foco.colunaLembrada[SEC_EPISODIOS] = foco.coluna;
  }
  comPicando = 0;
  comentEp = 1;
  foco.fileira = SEC_COMENTARIOS;
  foco.coluna = 1;
}

static void comentariosEscolher(void) {
  int n = foco.nColunas[SEC_EPISODIOS], k, c;
  const CatItem *ci = cat_item(idx);
  if (n <= 0) return;
  // Back from the seasons leaves the page on a season other than the confirmed one: reopening goes
  // back to the one of comEpT/comEpE.
  if (comEpE > 0 && ci && ci->nTemporadas > 0 && temporadaEm(temporada) != comEpT)
    for (k = 0; k < ci->nTemporadas; k++)
      if (ci->temporadas[k] == comEpT) {
        temporada = k;
        irParaTemporada(k, 0);
        foco.colunaLembrada[SEC_TEMPORADAS] = colTemp(k);
        n = foco.nColunas[SEC_EPISODIOS] = epVisiveis();
        for (c = 0; c < n; c++) {
          const CatEp *e = cat_episodio(idx, epAbsoluto(c));
          if (e && e->episodio == comEpE) { epAncora = c; foco.colunaLembrada[SEC_EPISODIOS] = c; break; }
        }
        break;
      }
  comPicando = 1;
  foco.fileira = SEC_EPISODIOS;
  foco.coluna = foco.colunaLembrada[SEC_EPISODIOS];
  if (foco.coluna < 0 || foco.coluna >= n) foco.coluna = n - 1 < epAncora ? n - 1 : epAncora;
  ilha_avisar("det-com-ep", ILHA_INFO, NULL,
              i18n("Escolha a temporada e o episódio e aperte OK"), 6000u, 0);
}

int detail_ep_foco(int *temp, int *epis) {
  if (!aberto) return 0;
  return episodioAlvo(temp, epis, NULL);
}

int detail_assentado(void) {
  return aberto && !saindo && t > 0.985f && nivel == 0;
}

// The backdrop rectangle on THIS frame and the opacity with which it leaves. A single calculation,
// used by detail_cobre_tela and by detail_desenhar: if the two diverge, the home disappears one frame
// before the art covers the screen and the screen flickers.
static void backdropRect(GfxRect *r, float *opac) {
  float s = suave(t);
  GfxRect de;
  if (detOrigem.w > 0.0f) de = detOrigem;
  else home_hero_rect(&de.x, &de.y, &de.w, &de.h);
  r->x = de.x + (0.0f - de.x) * s;
  r->y = de.y + (0.0f - de.y) * s;
  r->w = de.w + (NV_TELA_W - de.w) * s;
  r->h = de.h + (NV_TELA_H - de.h) * s;
  // Rises FAST (s*3, not s): the art underneath is the same, so the ramp only swaps the hero's vignette
  // for the detail's.
  *opac = anim_clamp(s * 3.0f, 0.0f, 1.0f);
}

int detail_cobre_tela(void) {
  // The backdrop is FULL-BLEED: as soon as it finishes growing, not one pixel of the previous screen is
  // left. Drawing the home underneath cost a whole frame of fill for nothing: measured at 42 ms on the
  // worst frame.
  //
  // THE CONDITION WAS `suave(t) > 0.995`, which is only true for t > 0.83: the home kept being drawn at
  // 83% of the opening, and that is the window where the jank was measured on the device (clr=38.3ms with
  // an idle CPU: GPU drowning in fill, home + flat background + backdrop, three full-screen layers or more).
  //
  // Now the question is the right one: has the backdrop rectangle already reached all four edges AND is it
  // already opaque? With the hero at full screen it is almost the size of the screen from the start, so the
  // answer comes at t ~ 0.13: the home goes away six times sooner. When the origin does NOT cover (hero in a
  // strip, or the detail opened from the search), the calculation answers `nao` and the home keeps being drawn:
  // that is why this is a coverage measure and not a new threshold on `t`.
  if (!aberto) return 0;
  // Carousel: the opaque sheet covers the whole screen (see carFolha). On EXIT the home is drawn under the
  // sheet only for the first frames: its drawing is what tells where the poster of the title on the scene
  // ended up (home_item_focado), and the card shrinks to it. Drawing it for the whole exit cost 40-58 ms per
  // frame on the C9 (measured, 01/10): home + mixed sheet + card.
  if (carro) return !(saindo && carEsperaRect > 0) && carFolha() >= 0.999f;
  { GfxRect r; float opac;
    backdropRect(&r, &opac);
    if (opac < 0.999f) return 0;
    return r.x <= 0.5f && r.y <= 0.5f &&
           r.x + r.w >= NV_TELA_W - 0.5f && r.y + r.h >= NV_TELA_H - 0.5f;
  }
}

// --- "Detalhes do Filme" table ---------------------------------------------
//
// One line per field WITH A VALUE. An empty field does not become a line with a dash: it disappears. This
// is the same rule that desenhaAvaliacoes already uses for a source with no rating, and it is what stops the
// table from turning into a half-filled form when TMDB has no data.
typedef struct { const char *chave; char valor[168]; } LinhaDet;

// "111" -> "1h 51m"; "47" -> "47min". O TMDB manda minutos crus.
static void duracaoTexto(int min, char *dst, size_t tam) {
  desc_duracao_min(min, dst, tam);   // the three forms are keys of the table
}

static int montarDetalhes(LinhaDet *o, int max) {
  int n = 0;
  const CatItem *ci = cat_item(idx);
  const char *v;

  #define DET_POE(K, S) do {                                   \
    if ((n) < (max) && (S) && (S)[0]) {                        \
      o[n].chave = (K);                                        \
      snprintf(o[n].valor, sizeof o[n].valor, "%s", (S));      \
      n++;                                                     \
    } } while (0)

  // Raw status from TMDB/Trakt ("Released", "returning series") -> label in the interface language; a value
  // the table does not know comes out as it arrived.
  // A film already released: the mockup does not carry the line (the "Lançado" says nothing to someone looking
  // at the title in the catalog); the other states stay.
  { const char *st = extras_ficha_status();
    const char *k = desc_status_chave(st, ehSerie());
    if (ehSerie() || !st || strcasecmp(st, "Released") != 0)
      DET_POE("Status", k ? i18n(k) : st); }
  { char dt[48]; desc_data_extenso(extras_ficha_lancamento(), dt, sizeof dt);
    DET_POE("Lançamento", dt); }
  { char d[32]; duracaoTexto(extras_ficha_duracao(), d, sizeof d);
    DET_POE("Duração", d); }
  // Rating: the one from the TMDB sheet is the good one. The catalog one serves as a fallback, and since the
  // hard-coded "14" was removed from descoberta.c, it only has value when it came from the catalog file, which
  // is real data.
  v = extras_ficha_classificacao();
  if (!v || !v[0]) v = (ci && ci->classificacao[0]) ? ci->classificacao : NULL;
  DET_POE("Classificação", v);
  // Country: the full TMDB list when there is one; otherwise the only one Cinemeta provides.
  v = extras_ficha_paises();
  if (!v || !v[0]) v = (ci && ci->pais[0]) ? ci->pais : NULL;
  { char pais[168]; desc_pais_txt(v, pais, sizeof pais);   // nomes em ingles -> idioma da UI
    DET_POE("País de Origem", pais); }
  // The director is already in the hero ("Direção David Frankel"), as in the mockup. The Wikidata fields
  // (budget, box office...) enter the sheet when the phrases query has already returned: in the mockup it is
  // the same table.
  { int i, nf = seriefrases_n_fatos();
    for (i = 0; i < nf; i++) DET_POE(seriefrases_fato_rotulo(i), seriefrases_fato_valor(i)); }
  // Casa (2026-12-15): issue #4, the IMDb parents guide on the Details page, "to pick the right film to watch
  // with kids". The same data the player shows (parental.c), one row per category with its severity, after
  // the rating; only when the rows held belong to this title.
  if (ci && ajustes_classif_player() && parental_e_de(ci->imdb)) {
    int i, np = parental_n();
    for (i = 0; i < np; i++) DET_POE(parental_rotulo(i), i18n(parental_gravidade(i)));
  }

  #undef DET_POE
  return n;
}

static int nLinhasDetalhe(void) {
  LinhaDet l[NV_DETF_DET_MAXL];
  return montarDetalhes(l, NV_DETF_DET_MAXL);
}

// Height of the CONTENT of a section (without the header). It serves the stacking of the film and the
// culling. Before, each of these numbers was hard-coded in the middle of the drawing, and a new section
// silently inherited the cast's height.
static int epApple(void) { return ajustes_home_layout() == HOME_LAYOUT_DINAMICA; }
static int epModerna(void) { return ajustes_home_layout() == HOME_LAYOUT_MODERNA || ajustes_home_layout() == HOME_LAYOUT_DINAMICA; }
// #205 (owner): three sizes of episode card on Moderna: Small, Medium (the usual one) and Large, in Settings.
// ONE scale only (ajustes_ep_tamanho): width, step and thumbnail come out of here multiplied, and whatever is
// anchored to the BOTTOM of the thumbnail (footer, bar) follows because it is measured from there.
// It does not scale: the text (the fonts stay the usual ones) and the "EPISODIO n" badge, whose base has to stay
// at the height of the Assistido badge's base, fixed.
static float epEscala(void) {
  static const float S[3] = { 0.80f, 1.0f, 1.25f };
  return epModerna() ? S[ajustes_ep_tamanho()] : 1.0f;
}
static float epThumbH(void) {
  return (epModerna() ? NV_DETP_EPM_THUMB_H * epEscala() : 236.0f) * gfx_poster_k();
}
static float epCardW(void) { return (epModerna() ? NV_DETP_EP_W * epEscala() : 420.0f) * gfx_poster_k(); }
static float epCardH(void) {
  if (!epModerna()) return ANC(464.0f);
  return epThumbH() + NV_DETP_EPM_SIN_DY +
         (float)NV_DETP_EPM_SIN_LINHAS * NV_DETP_EP_LD_SIN + 15.0f;
}
static float epCardPasso(void) { return epCardW() + ((NV_DETP_EP_PASSO - NV_DETP_EP_W) * epEscala()); }
// Text padding follows each layout; Standard keeps the old 18 px inset.
static float epTextoW(void) { return epCardW() - (epModerna() ? NV_DETP_EPM_TEXTO_X : 18.0f) * 2.0f; }
// Both layouts keep their synopsis below the thumbnail.
static int epSinLinhas(void) { return epModerna() ? NV_DETP_EPM_SIN_LINHAS : 4; }
// Episode title: one step below the usual scale on Moderna (#205): Standard uses the original compact Apple TV
// title style.
static TxtEstilo epTituloEstilo(void) { return epModerna() ? TXT_CALLOUT : TXT_DET_META2; }
static float epAppleExtra(void) { return epCardH() - ANC(414.0f); }
// The Notes block on the series (header + row + gap), which pushes the tabs and the cast; 0 while the notes have
// not arrived.
// Top of the header: the background of the episode cards + the gap before the notes (60, the same as vaoAntes).
// THE SEASON CHART ("Seu progresso") comes before the Notes and pushes them.
static float progTopoSerie(void) { return epRowY() + epCardH() + ANC(60.0f + 16.0f * NV_DETP_ESP); }
static float progBloco(void) {
  return secaoN(SEC_PROGTEMP) > 0 ? alturaSecao(SEC_PROGTEMP) + ANC(60.0f + 16.0f * NV_DETP_ESP) : 0.0f;
}
static float notasTopoSerie(void) { return progTopoSerie() + progBloco(); }
// End of the Notes (= top of the Season numbers, which come right after).
static float numerosTopoSerie(void) {
  float y = notasTopoSerie();
  if (secaoN(SEC_NOTAS) > 0)
    y += NV_DETF_CAB_H + NV_DETF_CAB_GAP + alturaSecao(SEC_NOTAS) + NV_DETF_SEC_GAP;
  return y;
}
// Notas + Numeros da temporada empurram abas e elenco juntos.
static float notasBloco(void) {
  float fim;
  if (!ehSerie() || (secaoN(SEC_NOTAS) <= 0 && secaoN(SEC_NUMEROS) <= 0 &&
                     secaoN(SEC_PROGTEMP) <= 0)) return 0.0f;
  fim = numerosTopoSerie();
  if (secaoN(SEC_NUMEROS) > 0) fim += alturaSecao(SEC_NUMEROS) + NV_DETF_SEC_GAP;
  return fim - DET_DOC(NV_DETP_G_ABAS) - epAppleExtra();   // Casa (2026-12-15): item 51, same shift as `fim`
}
static float epExtraAltura(void) { return epAppleExtra() + notasBloco(); }
// Casa (2026-12-15): item 51, the four series rows go up with the hero (DET_HERO_SOBE).
static float epTempY(void) { return DET_DOC(NV_DETP_TEMP_Y); }
// +24: more air between the season tabs and the episode cards (owner, 19/10).
static float epRowY(void) { return DET_DOC(NV_DETP_EP_Y + 24.0f - (epModerna() ? 40.0f : 0.0f)); }
static float epAbasY(void) { return DET_DOC(NV_DETP_ABA_Y) + epExtraAltura(); }
static float epElencoY(void) { return DET_DOC(NV_DETP_EL_Y) + epExtraAltura(); }
static float serieGrupo(int r) {
  const float groups[] = { NV_DETP_G_TEMP, NV_DETP_G_EP, NV_DETP_G_ABAS, NV_DETP_G_ELENCO };
  return DET_DOC(groups[r]);   // Casa (2026-12-15): item 51
}

static GfxRect elencoCartao(float x, float y) {
  return (GfxRect){ x, y - 14.0f, NV_DETP_EL_W,
    NV_DETP_EL_AVATAR + NV_DETP_EL_NOME_DY + NV_DETP_EL_PAPEL_DY + 49.0f };
}

static float alturaSecao(int r) {
  switch (r) {
    case SEC_TEMPORADAS: return NV_DETP_TEMP_H;
    case SEC_EPISODIOS:  return epCardH();
    case SEC_ABAS_INFO:  return NV_DETP_ABA_H;
    case SEC_ELENCO:     return ajustes_vidro() ? elencoCartao(0, 0).h : NV_DETF_EL_ALT;
    // B2 (glass): trailer title and poster caption live inside the art.
    case SEC_TRAILERS:     return ajustes_vidro() ? NV_DETF_TR_VIDEO_H : NV_DETF_TR_ALT;
    case SEC_RELACIONADOS: return REL_CARD_H + (ajustes_vidro() ? 0.0f : 56.0f);   // cartaz + titulo/ano
    // A single mini card, whatever the size of the saga.
    case SEC_COLECAO:      return COL_CARD_H;
    // + the header: without it, the next section ("Detalhes do Filme") was stacked using only the height of the
    // cards and came OUT OVER them.
    case SEC_COMENTARIOS:  return alturaCabComentarios() + COM_CARD_H;
    case SEC_ESTUDIOS:     return EST_CARD_H;
    case SEC_DETALHES:     return nLinhasDetalhe() * NV_DETF_DET_LINHA;
    // The two on-demand sections: the HEADING while no one has gone in (title + source + cost, three lines) and the
    // height MEASURED on the last drawing after that.
    // SEASON NUMBERS: fixed height, loading or not (the cards show the state inside), so the data arrives without
    // shifting the page.
    case SEC_AUD_ARCO:  return serieaud_bloco_altura();
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL: return 0.0f;
    case SEC_FRASES:    return frasesAberta ? frasesAlt : CHAMADA_H;
    case SEC_NOTAS:     return notasui_fontes_altura(notasDados());
    case SEC_NOTAS_EP:  return 0.0f;
    case SEC_PROGTEMP:  return tgraf_altura_dados(tgraf_dados(idx));
    case SEC_MUSICAS:   return MUS_H;
  }
  return 0.0f;
}

// How many season TABS the series has (without the shuffle button).
static int nTemps(void) {
  const CatItem *ci = cat_item(idx);
  if (!ehSerie() || !ci || ci->nTemporadas <= 0) return 0;
  return ci->nTemporadas < N_ITENS - 1 ? ci->nTemporadas : N_ITENS - 1;
}
// The random episode button is the FIRST column of the row, before Season 1 (owner, #205): at the end of a series
// with many seasons it fell off the screen. From here on, column 0 belongs to it and the tabs start at 1.
static int ehShuffle(int c) { int n = nTemps(); return n > 0 && c == 0; }
// Column of the row that loads the season at position `pos`, and back.
static int colTemp(int pos) { return pos + 1; }
static int posTemp(int c)   { return c - 1; }

// Casa (2026-12-18): the season tabs now come from the FIRST list that answers (Cinemeta, descoberta.c
// publicarEpisodiosPendentes) and a fuller one (a metadata addon such as Tomato, ~3 s later) may replace it. Two
// things must not happen then (owner: "le stagioni arrivano dopo"; UX rule: nothing jumps by a few pixels):
//  - `temporada` is a POSITION: a season added before the chosen one would silently show another season. The
//    season NUMBER the person is on is kept and only the position moves (and the focus with it, on that row).
//  - a tab that was not there fades in (~220 ms) instead of popping; the others keep their place, because the
//    tabs are laid out from the left (xItem) and a new season sorts after the existing ones.
#define TEMP_NASCE_MS 220u
static int tempVistaPos = -1, tempVistaNum = -1;
static int tempVistas[CAT_TEMP_MAX], nTempVistas;
static int nascNum[CAT_TEMP_MAX];
static Uint32 nascEm[CAT_TEMP_MAX];
static int nNasc;
static void manterTemporadaEscolhida(void) {
  const CatItem *ci = cat_item(idx);
  Uint32 agora = SDL_GetTicks();
  int k, j, num, focoNum;
  if (!ehSerie() || !ci || ci->nTemporadas <= 0) {
    if (!ci || strcmp(tempVistaId, ci->imdb)) { nTempVistas = 0; nNasc = 0; tempVistaId[0] = 0; }
    tempVistaPos = tempVistaNum = -1;
    return;
  }
  if (strcmp(tempVistaId, ci->imdb)) {
    nTempVistas = 0; nNasc = 0; tempVistaPos = tempVistaNum = -1;
    snprintf(tempVistaId, sizeof tempVistaId, "%s", ci->imdb);
  }
  // Tabs born in this update (only when the row already had tabs: the first list just appears with the row).
  if (nTempVistas > 0 && (nTempVistas != ci->nTemporadas ||
                          memcmp(tempVistas, ci->temporadas, sizeof(int) * (size_t)nTempVistas))) {
    for (k = 0; k < ci->nTemporadas; k++) {
      for (j = 0; j < nTempVistas && tempVistas[j] != ci->temporadas[k]; j++) {}
      if (j < nTempVistas) continue;
      for (j = 0; j < nNasc && nascNum[j] != ci->temporadas[k]; j++) {}
      if (j == nNasc && nNasc < CAT_TEMP_MAX) nNasc++;
      if (j < CAT_TEMP_MAX) { nascNum[j] = ci->temporadas[k]; nascEm[j] = agora; }
    }
  }
  // The season under the focus on this row, by NUMBER in the old list (it may not be the chosen one).
  { int fc = foco.fileira == SEC_TEMPORADAS && foco.coluna > 0 ? posTemp(foco.coluna) : -1;
    focoNum = fc >= 0 && fc < nTempVistas ? tempVistas[fc] : -1; }
  nTempVistas = ci->nTemporadas < CAT_TEMP_MAX ? ci->nTemporadas : CAT_TEMP_MAX;
  memcpy(tempVistas, ci->temporadas, sizeof(int) * (size_t)nTempVistas);
  num = temporadaEm(temporada);
  // Same position, another number: the list changed under the person, not their choice.
  if (tempVistaPos >= 0 && temporada == tempVistaPos && tempVistaNum >= 0 && num != tempVistaNum) {
    for (k = 0; k < ci->nTemporadas && ci->temporadas[k] != tempVistaNum; k++) {}
    if (k < ci->nTemporadas) {
      temporada = k;
      foco.colunaLembrada[SEC_TEMPORADAS] = colTemp(k);
      num = tempVistaNum;
    }
  }
  // The focused tab follows its own season number too.
  if (focoNum >= 0 && temporadaEm(posTemp(foco.coluna)) != focoNum)
    for (k = 0; k < ci->nTemporadas; k++)
      if (ci->temporadas[k] == focoNum) { foco.coluna = colTemp(k); break; }
  tempVistaPos = temporada; tempVistaNum = num;
}
// Fade-in of a tab that arrived with a later list (1 = settled).
static float temporadaNascendo(int c) {
  int s = temporadaEm(c), j;
  for (j = 0; j < nNasc; j++)
    if (nascNum[j] == s) {
      Uint32 t = SDL_GetTicks() - nascEm[j];
      return t >= TEMP_NASCE_MS ? 1.0f : (float)t / (float)TEMP_NASCE_MS;
    }
  return 1.0f;
}

static int secaoN(int r) {
  const CatItem *ci = cat_item(idx);
  switch (r) {
    case SEC_TEMPORADAS:
      // A film has no seasons: the row DISAPPEARS instead of showing tabs that lead nowhere. This is what the web does:
      // the `.series-season-row` only exists in the series layout.
      return nTemps() > 0 ? nTemps() + 1 : 0;
    case SEC_EPISODIOS: {
      int q = epVisiveis();
      if (q <= 0) return 0;
      return q < N_ITENS ? q : N_ITENS;
    }
    // A single tab = bar hidden, like the web's `tabItems.length > 1`.
    // A FILM HAS NO TABS: the film page stacks the sections with their own header, so the tab bar does not come in.
    // Without this guard the film had both things at once: the bar AND the headers.
    case SEC_ABAS_INFO: {
      int n;
      if (!ehSerie()) return 0;
      n = nAbasInfo();
      return n > 1 ? n : 0;
    }
    // THE BOTTOM ROW IS THE CHOSEN TAB, not "the cast". This slot draws the cast, "Mais como este" posters, rating
    // cards, the collection or the comments: desenhaSecao swaps the content in place. If the count stayed that of the
    // cast only, choosing another tab left the row with the wrong number of columns, and a guard in the event BLOCKED
    // going down into it entirely: you could move among the tabs and nothing else.
    //
    // Without the cast the section does not exist: there is no reserve. The `N_ELENCO` that used to be the default here
    // filled the row with six demo names even for a title the app does not know the stars of.
    case SEC_ELENCO: {
      int n;
      switch (abaIdDe(abaInfo)) {
        case ABA_AVALIACOES:   n = nAvaliaveis();           break;
        case ABA_RELACIONADOS: n = extras_n_relacionados(); break;
        // The same mini card as the film: a single column, OK opens the list.
        case ABA_COLECAO:      n = extras_n_colecao() > 1 ? 1 : 0; break;
        // The comment card is not chosen one by one; what RECEIVES focus is the two pills of the "Série | Episódio" selector.
        // On a film there is no episode: a single column is left, so the focus can land on the row and the page scrolls to
        // the cards.
        case ABA_COMENTARIOS:  n = ehSerie() ? 2 : 1; break;
        default:               n = (ci && ci->nElenco > 0) ? ci->nElenco : 0;
      }
      return n < NV_DETF_EL_MAX ? n : NV_DETF_EL_MAX;
    }
    // Recomendacoes and Detalhes exist ONLY on the FILM; on the series the same content lives behind the TABS. Trailers
    // exist on both (#123).
    //
    // These last two were exactly what got lost when the tabs were removed from the film: the data was always there (the
    // log shows "coment=8 rel=12"), but without a tab and without a section there was no way to reach it.
    case SEC_TRAILERS:
#ifdef __EMSCRIPTEN__
      return extras_n_trailers();
#else
      // #417: on native there is no YouTube player; every card played the SAME trailer of the title (Apple/IMDb). A single
      // card, which is what actually plays.
      return extras_n_trailers() > 0 ? 1 : 0;
#endif
    case SEC_RELACIONADOS: {
      int n;
      n = extras_n_relacionados();
      return n < N_ITENS ? n : N_ITENS;
    }
    // THE FILM'S COLLECTION HAD NOWHERE TO APPEAR (#194). belongs_to_collection exists only on a film, and the
    // ABA_COLECAO tab only lives in the tab bar, which is series-only (SEC_ABAS_INFO returns 0 on a film): the request
    // went out, the log said "colecao ... -> 3" and the page showed nothing. Here it is its own section, like the
    // recommendations. ONE column: it is a single mini card, and OK opens the saga's list (desenhaListaColecao). "> 1"
    // for the same reason as the tab: the collection includes the film itself, and a single part would be the film itself.
    case SEC_COLECAO:
      return (!ehSerie() && extras_n_colecao() > 1) ? 1 : 0;
    // MUSIC: one column (the whole panel), only when the track has arrived.
    case SEC_MUSICAS:
      return musEstadoAtual(NULL) == MUS_PRONTO ? 1 : 0;
    // Comments are not chosen one by one: ONE column, only so that the focus can land and the page scrolls to the cards.
    // COMMENTS EXIST ON BOTH. On the reference the Trakt section is STACKED below the cast row on the series too: it is
    // not a tab. Here it only existed on a film, and on the series it lived behind a tab that the reference does not have;
    // the owner saw this as "falta a secao do trakt na de series".
    //
    // Columns: the two pills of the "Série | Episódio" selector on the series; on a film there is no episode, so a single
    // column is left for the focus to land.
    case SEC_COMENTARIOS: {
      int nc = nCartoesCom();
      if (nc <= 0 && extras_n_comentarios() <= 0) return 0;
      return nPilulasCom() + nc;
    }
    // Production companies (film) and networks+production companies (series) from TMDB. Each logo is a focusable column that
    // opens the entity's browse: the same path as the synthetic TMDB folders of the collections.
    case SEC_ESTUDIOS: {
      int n = extras_n_estudios();
      return n < N_ITENS ? n : N_ITENS;
    }
    // The table is ONE focusable column, not one per line: the D-pad goes down to it, it scrolls into view and that is it.
    // Zero columns would make focus_mover SKIP it (focus.c:25) and the section would become unreachable, and therefore
    // also unscrollable.
    case SEC_DETALHES:
      if (ehSerie()) return 0;
      return nLinhasDetalhe() > 0 ? 1 : 0;
    // SEASON NUMBERS: ONE COLUMN PER EPISODE of the chosen season (up to the module's request cap, SA_EP_MAX).
    // Left/right moves across the episodes and the same episode stays in focus across the three cards (serieaud_selecionar).
    // The count comes from extras.h and not from the audience module: it has to exist BEFORE the first request, otherwise the
    // row would have zero columns, focus_mover would skip over it, and the request (which goes out when the focus ENTERS)
    // could never be triggered.
    //
    // Without the Trakt episode list the block DOES NOT EXIST: the per-episode ratings and the episode numbers all come out of
    // `seasons?extended=episodes,full`.
    case SEC_AUD_ARCO: {
      int t = audTemp(), n;
      if (t < 0) return 0;
      n = extras_n_eps(t);
      return n < SA_EP_MAX ? n : SA_EP_MAX;
    }
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL:
      return 0;
    // ONE COLUMN ONLY, always, for two reasons that pull in the same direction:
    //
    //   the phrases are a VERTICAL list (like the "Coleção" tab), so what moves between them is up/down handled in
    //   detail_evento, not the column; and
    //
    //   the count CANNOT depend on seriefrases_n(). It is 0 before anyone goes in (nothing was requested) and goes back
    //   to 0 on titles with no page on Wikiquote, which are the MAJORITY of series (measured: 2 of 12; for films, 11 of 14
    //   have one). If the count fell to zero after loading, the section would vanish UNDER the focus that has just entered
    //   it, which is the worst possible outcome for the D-pad.
    //
    // So the section stays, and the drawing is responsible for the empty case: the two panels say, each with the module's
    // own phrase, that the source does not have that title. A stated empty is information; a section that disappears is a
    // defect. Even so, it does not exist without an IMDb id: without one there is nothing to ask either Wikidata or
    // Wikiquote, and the empty phrase would be about a query that never happened.
    case SEC_FRASES:
      return (ci && ci->imdb[0]) ? 1 : 0;
    // Without any rating the section does not exist (no empty panel).
    // ONE STOP ONLY: the big number. The per-source blocks do not take focus (owner 11/10/2026: "so focar no numero grande
    // e depois ja desce").
    case SEC_NOTAS:
      return notasui_fontes_n(notasDados()) > 0 ? 1 : 0;
    // A grade de episodios virou o cartao "Notas por episodio" do bloco acima.
    case SEC_NOTAS_EP:
      return 0;
    // YOUR PROGRESS: one column per season of the chart; left/right moves across them and OK takes the episode row to that
    // season.
    case SEC_PROGTEMP: {
      const TgDados *d;
      if (!ehSerie()) return 0;
      d = tgraf_dados(idx);
      return tgraf_existe(d) ? (d->n < N_ITENS ? d->n : N_ITENS) : 0;
    }
  }
  return 0;
}

// The primary button is ONE only, and it CHANGES LABEL according to the state: "Reproduzir" when it has never been
// opened, "Retomar TxEy" when there is progress.
//
// The second button ("Assistir do comeco") came back through issue #46: it appears only when there is progress the
// player would resume: primary "Retomar", secondary "do comeco". Without progress it does not exist and the row stays
// as before.
// HOW MANY CIRCLES, and the answer depends on the type. MEASURED on the two captures from the device: the FILM ("Ma")
// has three (more, the "already watched" eye and trailer), and the SERIES ("Lioness") has TWO, without the eye. This makes
// sense and is not an oversight in the reference: "watched" on a series is per episode, and the episode list just below
// already marks that one by one; an eye on the hero would have to mean "the whole series", which is not something Trakt
// keeps per title.
//
// This file used to draw THREE in both cases.
static int temInicio(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci) return 0;
  // The SAME criterion as the player (player.c: retomarPct): saved progress below the Percentual assistido
  // (ajustes_cw_concluido, factory 90). On a series, only when the target episode is the "Retomar": with an episode in
  // focus on the row (origin 1) the primary plays THAT episode and there is no resume to undo.
  if (!ehSerie()) return ci->progresso > 0 && ci->progresso < ajustes_cw_concluido();
  { int t0 = 0, e0 = 0, de = 0;
    return episodioAlvo(&t0, &e0, &de) && de == 2; }
}
// "RECOMENDAR A UM AMIGO": today a line of the island's "Mais opcoes" (detmais.h).
//
// ONLY EXISTS IF THE PACKAGE HAS THE SERVICE. Without NUVIO_REC_URL compiled in, recomenda_ativo() is 0 and the button
// does not appear: the same rule as the poster menu item and the Social tab, and for the same reason: the owner publishes
// builds without the URL, and a circle that only errors is worse than no circle.
//
// Only on film and series, like the menu item: channel and event have no stable IMDb for the friend to open on the other side.
static int temRecomendar(void) {
  const CatItem *ci = cat_item(idx);
  if (!recomenda_ativo() || !ci || !ci->imdb[0]) return 0;
  return !strcmp(ci->tipo, "movie") || !strcmp(ci->tipo, "series");
}
// ONLY ON A SERIES WITH A FUTURE DATE. A series that has ended, been cancelled or has no announced date gets no button:
// a "Lembrar-me" with no day to remind about is exactly the empty promise this work exists to avoid.
//
// IT IS A CIRCLE, and the label is gone. Owner's request after seeing the capture of the pill: "aqui ser so o relogio e
// quando tiver ativo ele ficar um verdinho bonito" (here it should be just the clock, and when it is active it turns a
// nice green). The old objection to a circle was that it had no glyph of its own; that stopped mattering when the alarm
// clock came into the art package, and it is the only glyph in the row that MOVES, so at 3 m it is the easiest to find,
// not the hardest.
//
// THE STATE is still said in words, not only in colour: with the button in focus, the line right above it (the one that
// says "Proximo episodio T3E9 · em 3 dias") changes to say the name and state of the button. See the note in
// desenhaLembrete: this app has no screen-reader channel, and every circle in it is mute; this is the only surface where a
// name fits without pushing the grid measured on the device.
static int temLembrar(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci || !ci->imdb[0]) return 0;
  if (!strcmp(ci->tipo, "movie"))
    return agenda_lembrete(ci->imdb) || agenda_filme_elegivel(
      extras_ficha_lancamento(), extras_ficha_digital(), stream_filme_fontes(ci->imdb));
  return ehSerie() && agenda_pode_lembrar(ci->imdb);
}
static const char *rotuloLembrar(void) {
  const CatItem *ci = cat_item(idx);
  int ligado = ci && agenda_lembrete(ci->imdb);
  if (ci && !strcmp(ci->tipo, "movie")) return i18n(ligado ? "Aviso ativo" : "Avisar quando sair");
  return i18n(ligado ? "Lembrete ativo" : "Lembrar-me");
}
// The instant the owner turned the reminder on, so the alarm rings in full on the frame after OK. 0 = no change in this session.
static Uint32 lembreteEm;
// "TROCAR ARTE" (#142): line of the "Mais opcoes" island (detmais.h). Only film and series with an id: the id is what stores
// the choice (arteescolha.h), and a channel or an event has no source backdrop to choose from.
static int temArte(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci || (!ci->imdb[0] && ci->tmdb <= 0)) return 0;
  return !strcmp(ci->tipo, "movie") || !strcmp(ci->tipo, "series");
}
// "ASSISTIR TRAILER" (#234): the first line of the "Mais opcoes" island. It only exists when there is a trailer to play (a
// known source in the setting's order, or a YouTube trailer where the browser is the path): without a source the button
// disappears instead of promising something that will not play. It does not depend on "Trailer automatico": with autoplay
// off is exactly when the person goes looking for it.
static int temTrailer(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci || (strcmp(ci->tipo, "movie") && strcmp(ci->tipo, "series"))) return 0;
  if (trailer_suportado() && trailerFonte(0, NULL, 1)) return 1;
  return extras_n_trailers() > 0;
}
// "EXPLORAR" (Explorar 2.0): line of the "Mais opcoes" island. Opens the rabbit hole on this title (explorar.h); only film and
// series, which are what the neighbourhood knows how to cross.
static int temExplorar(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci || !ci->titulo[0]) return 0;
  return !strcmp(ci->tipo, "movie") || !strcmp(ci->tipo, "series");
}
// "MAIS OPCOES" (owner, 06/10/2026: "muitos botoes na pagina de titulos"): the trailer, Explorar, trocar arte and recommend
// left the row and now live in the island of the "..." circle (detmais.h), the LAST of the row. It only exists when at least
// one of them is there, otherwise it would be a button that opens nothing.
static int temReacao(void);   // Casa (2026-12-15): item 50, used by the island below (defined with the row)
static void maisDisponiveis(int d[DMAIS_N]) {
  d[DMAIS_ESTRELAS] = temReacao();   // Casa (2026-12-15): item 50, "Rate with stars" lives here now
  d[DMAIS_TRAILER] = temTrailer();
  d[DMAIS_EXPLORAR] = temExplorar();
  d[DMAIS_ARTE] = temArte();
  d[DMAIS_RECOMENDAR] = temRecomendar();
  { const char *sin = sinopseDe(idx);
    d[DMAIS_SINOPSE] = sin && sin[0]; }
}
static int temMais(void) {
  int d[DMAIS_N], i;
  maisDisponiveis(d);
  for (i = 0; i < DMAIS_N; i++) if (d[i]) return 1;
  return 0;
}
// Casa (2026-12-15): item 50, the Netflix-style rating is a BUTTON of the row (thumbs up, or the mark already
// chosen) instead of the corner pill that slid off the screen. It needs an IMDb id: the reaction card stores by it.
static int temReacao(void) {
  const CatItem *ci = cat_item(idx);
  return ci && !strncmp(ci->imdb, "tt", 2);
}

// Which ACTION is at position `n` of the row. The actions have fixed numbers (0 primary, 1 list, 2 watched, 3 sources, 4 start)
// because detail_evento decides by them; what changes with the type is which positions exist. Without this translation, on a
// series the second circle (the sources one) would fire "mark as watched". When temInicio is set, position 1 is the secondary
// text and the circles slide one place to the right.
// The request for watched also has to BE BORN WITH THE TITLE (#595): the row of actions belongs to the detail that was pressed,
// and the router may change the title before consuming the request.
enum { ACAO_PRIMARIO = 0, ACAO_LISTA = 1, ACAO_ASSISTIDO = 2, ACAO_FONTES = 3,
       ACAO_INICIO = 4, ACAO_RECOMENDAR = 5, ACAO_LEMBRAR = 6, ACAO_ARTE = 7,
       ACAO_TRAILER = 8, ACAO_EXPLORAR = 9, ACAO_MAIS = 10, ACAO_REACAO = 11 };
// Casa (2026-12-15): the row is now built ONCE as an ordered list, and both the count and the position->action translation read
// it. With the rating circle added, the old arithmetic (offsets for temInicio/temLembrar, the series jump over the eye, the "..."
// checked before the jump) had one more special case to get wrong; a list cannot disagree with itself. Order: primary,
// "Assistir do comeco", "Lembrar-me", list (+), rating (thumbs, next to the + as on Netflix), watched (films only), sources, "...".
static int linhaAcoes(int ord[12]) {
  int k = 0;
  ord[k++] = ACAO_PRIMARIO;
  if (temInicio()) ord[k++] = ACAO_INICIO;
  if (temLembrar()) ord[k++] = ACAO_LEMBRAR;
  ord[k++] = ACAO_LISTA;
  if (temReacao()) ord[k++] = ACAO_REACAO;
  if (!ehSerie()) ord[k++] = ACAO_ASSISTIDO;   // serie pula o olho
  ord[k++] = ACAO_FONTES;
  if (temMais()) ord[k++] = ACAO_MAIS;
  return k;
}
static int nBotoes(void) {
  int ord[12];
  return linhaAcoes(ord);
}
static int acaoEm(int n) {
  int ord[12], k = linhaAcoes(ord);
  if (n < 0) n = 0;
  if (n >= k) n = k - 1;
  return ord[n];
}

// Plays trailer `k` in FULL SCREEN (OK on a thumbnail of the row and the "Assistir trailer" button of the action row both come
// through here). Back closes the trailer (trailer_evento) and the page keeps the same focus.
static void tocarTrailerCheio(int k) {
  int qual = 0;
  const char *u = trailer_suportado() ? trailerFonte(k, &qual, 1) : NULL;
  if (u) {
    GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    trailerEtapa = 0; trailerPrazo = 0;   // full screen: only the keyboard closes it
    trailer_abrir(u, tela, ajustes_trailer_som(), 1);
#ifdef __EMSCRIPTEN__
    // Same deadline/fallback ladder as autoplay (trailerEscada), fullscreen.
    trailerEtapa = qual;
    trailerDublado = qual == TRF_YOUTUBE;
    trailerEtapaCheia = 1;
    trailerPrazo = SDL_GetTicks() + NV_TRAILER_PREPARA_MS;
#endif
  }
#ifdef __EMSCRIPTEN__
  // SAMSUNG: NEVER the browser (#136). The wgt's window.open replaced the app's own page with youtube.com/watch: it played, but
  // without a way back to Nuvio. With no source in the setting's order (e.g. a fixed "IMDb" and the title has no IMDb), the
  // focused card is still a YouTube video: it plays HERE, full screen, and Back closes it (trailer_evento).
  else if (trailer_suportado() && k < extras_n_trailers() &&
           extras_trailer_yt(k)[0]) {
    GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    trailerEtapa = 0; trailerPrazo = 0;
    trailer_abrir(extras_trailer_yt(k), tela, ajustes_trailer_som(), 1);
  }
#else
  else extras_trailer_abrir(k);
#endif
}

#ifdef __EMSCRIPTEN__
static void trailerEscada(Uint32 agora, int topo) {
  // THE DEADLINE. It played: the deadline dies (buffering after `playing` is not a failure). It did not play in time, or the
  // element gave an error (trailer_atualizar has already closed it and marked trailer_falhou): it logs and moves to the NEXT
  // source in the setting's order that has a trailer. In Automatic that is Apple -> IMDb -> YouTube (embed error 153 arrives as
  // -3 and moves at once, #136); with a fixed source there is no next one and the art stays. Full screen (trailerEtapaCheia)
  // also enters, outside the top, and reopens full screen.
  // trailerEtapa: 0 nothing, TRF_* the source open, -1 finished.
  if (trailerEtapa > 0) {
    int venceu = trailer_aberto() && (trailerEtapaCheia || !trailer_cheia()) && !trailer_tocando() &&
                 trailerPrazo && (Sint32)(agora - trailerPrazo) >= 0;
    int errou = !trailer_aberto() && trailer_falhou();
    if (trailer_aberto() && trailer_tocando()) trailerPrazo = 0;
    if ((venceu || errou) && (topo || trailerEtapaCheia)) {
      // THE NEXT IN THE ORDER THAT HAS A TRAILER: Apple -> IMDb -> YouTube on Samsung (#136). A source in the order with no trailer
      // for the title is skipped; it does not end the queue.
      int (*depois)(int, int, int) = trailerDublado ? trailerfonte_depois_dublado : trailerfonte_depois;
      int prox = depois(trailerfonte_ajuste(), trailerfonte_tizen(), trailerEtapa);
      const char *seg = NULL;
      while (prox && !(seg = trailerUrlDaFonte(prox)))
        prox = depois(trailerfonte_ajuste(), trailerfonte_tizen(), prox);
      printf("[trailer] detalhe: %s %d ms (%s, estado %d), %s%s\n",
             errou ? "erro em" : "sem playing em", NV_TRAILER_PREPARA_MS,
             trailerfonte_nome(trailerEtapa), trailer_estado(),
             seg ? "tenta " : "fica a arte", seg ? trailerfonte_nome(prox) : "");
      fflush(stdout);
      if (trailer_aberto()) trailer_fechar();
      if (seg) {
        GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
        trailer_abrir(seg, tela, ajustes_trailer_som(), trailerEtapaCheia);
        trailerEtapa = prox;
        trailerPrazo = agora + NV_TRAILER_PREPARA_MS;
      } else { trailerEtapa = -1; trailerPrazo = 0; }
    } else if (!trailer_aberto() && !errou) {
      trailerEtapa = 0; trailerPrazo = 0;   // fechou por fim ou por navegacao
    }
  }
}
#endif

// ---- holding OK on a list of the page (ctxlista.h) -------------------------
// Does the cell in focus accept the menu? Filmography and saga: always, whenever there is a work (a title outside the catalog
// is requested, and the menu opens when it arrives). Recommendations: the row with the focus on it.
static int listaAceitaMenu(void) {
  if (colListaAberta)
    return colListaFoco >= 0 && colListaFoco < extras_n_colecao() &&
           extras_colecao_tmdb(colListaFoco) > 0;
  if (pessoaAberta)
    return pessoaFoco >= 0 && pessoaFoco < pessoa_n_creditos() &&
           (pessoa_credito_imdb(pessoaFoco)[0] || pessoa_credito_tmdb(pessoaFoco) > 0);
  return nivel >= 1 && foco.fileira == SEC_RELACIONADOS && !focoAmigos &&
         foco.coluna >= 0 && foco.coluna < extras_n_relacionados() &&
         extras_relacionado_imdb(foco.coluna)[0];
}

// 1 if the menu opened or was requested (it opens when the title arrives).
static int menuNaLista(void) {
  if (colListaAberta) {
    long t = extras_colecao_tmdb(colListaFoco);
    int idx = ctxlista_indice(NULL, t);
    if (idx >= 0) return ctxlista_abrir(idx, colFocoRect, colFocoArte);
    return ctxlista_pedir(NULL, t, "movie", extras_colecao_titulo(colListaFoco),
                          extras_colecao_ano(colListaFoco),
                          extras_colecao_poster(colListaFoco), colFocoRect, colFocoArte);
  }
  if (pessoaAberta) {
    const char *id = pessoa_credito_imdb(pessoaFoco);
    long t = pessoa_credito_tmdb(pessoaFoco);
    int idx = ctxlista_indice(id, t);
    if (idx >= 0) return ctxlista_abrir(idx, pesFocoRect, pesFocoArte);
    return ctxlista_pedir(id, t, pessoa_credito_tipo(pessoaFoco),
                          pessoa_credito_titulo(pessoaFoco), pessoa_credito_ano(pessoaFoco),
                          pessoa_credito_poster(pessoaFoco), pesFocoRect, pesFocoArte);
  }
  { const char *id = extras_relacionado_imdb(foco.coluna);
    long t = !strncmp(id, "tmdb:", 5) ? atol(id + 5) : 0;
    int idx = ctxlista_indice(id, t);
    if (idx >= 0) return ctxlista_abrir(idx, relFocoRect, relFocoArte);
    return ctxlista_pedir(t > 0 ? "" : id, t, ehSerie() ? (t > 0 ? "tv" : "series") : "movie",
                          extras_relacionado_titulo(foco.coluna),
                          extras_relacionado_ano(foco.coluna),
                          extras_relacionado_poster(foco.coluna), relFocoRect, relFocoArte);
  }
}

// OK on a work of the filmography (short tap): opens the title.
static void abrirCredito(void) {
  // Opens the title, when it is one the catalog already has meta for. The router (app.c) is the one who actually switches; from
  // here only the request goes out.
  //
  // Keep the person page visible until the router opens the title.
  const char *id = pessoa_credito_imdb(pessoaFoco);
  int alvo = id[0] ? cat_indice_por_imdb(id) : -1;
  if (alvo >= 0) { pedAbrir = alvo; }
  // Not in the catalog: fetches the meta and opens when it arrives. The router finishes the job, it already follows the result.
  // A credit almost never carries an imdb_id, so the normal path is through the TMDB id.
  else if (id[0]) {
    desc_pedir_titulo_semente(id, 0, pessoa_credito_tipo(pessoaFoco),
                              pessoa_credito_titulo(pessoaFoco), pessoa_credito_ano(pessoaFoco),
                              pessoa_credito_poster(pessoaFoco));
  }
  else if (pessoa_credito_tmdb(pessoaFoco) > 0) {
    desc_pedir_titulo_semente("", pessoa_credito_tmdb(pessoaFoco),
                              pessoa_credito_tipo(pessoaFoco),
                              pessoa_credito_titulo(pessoaFoco), pessoa_credito_ano(pessoaFoco),
                              pessoa_credito_poster(pessoaFoco));
  }
}

// THE CHOICES OF THE "MAIS OPCOES" ISLAND (detmais.h). These were the branches of the four circles that left the row; the
// behaviour of each one is the same.
static void executarMais(int dm) {
  if (dm == DMAIS_SINOPSE) {
    const CatItem *ci = cat_item(idx);
    sinopse_abrir(ci ? ci->titulo : "", sinopseDe(idx));
  } else if (dm == DMAIS_TRAILER) {
    tocarTrailerCheio(0);
  } else if (dm == DMAIS_EXPLORAR) {
    // The router (app.c) closes the page and opens the rabbit hole on this title.
    trailer_fechar();
    pedExplorar = 1;
  } else if (dm == DMAIS_ARTE) {
    // A tela de escolha come o teclado ate fechar (topo de detail_evento).
    trailer_fechar();
    trocaarte_abrir(cat_item(idx));
  } else if (dm == DMAIS_RECOMENDAR) {
    // THE SAME MODAL AS THE POSTER MENU, and not a second copy of it: see recenviar.h. Once open, it stays above this screen in the
    // app.c router and receives the D-pad until it is closed.
    const CatItem *ci = cat_item(idx);
    if (ci) recenviar_abrir(ci);
  } else if (dm == DMAIS_ESTRELAS) {
    // Casa (2026-12-15): item 50, the big half-star card for the WHOLE title; reacao_evento takes the keys while it is open.
    reacao_detalhe_estrelas(cat_item(idx));
  }
}

// ---- Casa (2026-12-15): item 50, THE NETFLIX-STYLE THUMBS CHOOSER ---------------------------------------------------
// The owner asked for "thumbs and heart, Netflix style", not the big rating card. OK on the thumbs circle of the action row
// (or a LONG OK on an episode card) opens a small horizontal pill anchored to it, with four FIXED slots: thumbs down "Not for
// me" (3/10), thumbs up "I like this" (7/10), two thumbs "Love this!" (10/10) and "...". LEFT/RIGHT move a focus disc that
// slides between the slots, OK chooses, BACK closes. The saved choice keeps a thin ring, and choosing it again takes the
// rating back (the label says so). The title pill rates the WHOLE title (a series as a series, never an episode); the
// episode pill rates that episode only. "..." opens the half-star card for the title, or today's episode menu (watched,
// sources, stars), so nothing the long press used to reach is lost.
// Storage and upload are the card's (reacao_polegar -> reacao_nota_definir: local note, Trakt, Simkl for titles).
// MOTION: the pill is born as the button's own disc and stretches to its final width (critically damped spring, no
// overshoot); the icons slide out from the centre to their slots and the label is uncovered from its centre by a
// widening scissor. Nothing fades, and once open no piece changes size: the label sits on a plate as wide as the
// longest of its texts.
#define POL_SLOTS    4
#define POL_SLOT    84.0f    // slot pitch
#define POL_DISCO   76.0f    // focus disc (leaves room for the ring of the saved choice inside the pitch)
#define POL_PAD     10.0f
#define POL_H       96.0f    // the row's circle (NV_DETW2_CIRC), so the pill can grow out of it
#define POL_ICONE   34.0f
#define POL_VAO     22.0f    // anchor -> pill (the focused circle grows ~7 px each way)
#define POL_ROT_VAO 12.0f    // pill -> label plate
#define POL_ROT_H   44.0f
#define POL_BORDA   40.0f    // screen margin
static struct {
  int aberto, foco, okArmado, ep, t, e, temAnc;
  char id[40], tipo[8], titulo[96], nome[128];
  float vis, visV, fx, fxV;
  GfxRect anc;
  Uint32 tick;
} pol;
static GfxRect polAncBotao, polAncEp;   // stored by the row / the episode row on every frame they are drawn
static int polTemBotao, polTemEp;
static const int POL_NOTA[3] = { 3, 7, 10 };
static const char *const POL_ROTULO[3] = { "Não é pra mim", "Gosto disto", "Adoro!" };

// Slot of the saved rating, -1 for none. Same bands as the circle's icon (desenhaBotao): 1-5 down, 6-8 up, 9-10 love.
static int polAtivo(void) {
  int n = pol.id[0] ? reacao_nota(pol.id) : 0;
  if (n <= 0) return -1;
  return n <= 5 ? 0 : n <= 8 ? 1 : 2;
}
static void polComecar(void) {
  int at = polAtivo();
  pol.aberto = 1; pol.okArmado = 0;
  pol.foco = at >= 0 ? at : 1;   // on the saved choice, otherwise "I like this" (the middle, as on Netflix)
  if (pol.vis < 0.01f) { pol.fx = (float)pol.foco; pol.fxV = 0.0f; pol.temAnc = 0; }   // the disc is born in place
}
static void polAbrirTitulo(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci || strncmp(ci->imdb, "tt", 2)) return;
  pol.ep = 0; pol.t = pol.e = 0; pol.nome[0] = 0;
  snprintf(pol.id, sizeof pol.id, "%s", ci->imdb);
  snprintf(pol.tipo, sizeof pol.tipo, "%s", !strcmp(ci->tipo, "series") ? "series" : "movie");
  snprintf(pol.titulo, sizeof pol.titulo, "%s", ci->titulo);
  polComecar();
}
static int polAbrirEpisodio(const CatEp *ep) {
  const CatItem *ci = cat_item(idx);
  if (!ci || !ep || strncmp(ci->imdb, "tt", 2) || ep->temporada < 0 || ep->episodio <= 0) return 0;
  pol.ep = 1; pol.t = ep->temporada; pol.e = ep->episodio;
  snprintf(pol.id, sizeof pol.id, "%s:%d:%d", ci->imdb, ep->temporada, ep->episodio);   // the key of reacao_episodio_abrir
  snprintf(pol.tipo, sizeof pol.tipo, "series");
  snprintf(pol.titulo, sizeof pol.titulo, "%s", ci->titulo);
  snprintf(pol.nome, sizeof pol.nome, "%s", ep->nome);
  polComecar();
  return 1;
}
static void polEscolher(void) {
  int f = pol.foco, at = polAtivo();
  pol.aberto = 0;
  if (f == 3) {
    if (pol.ep) episodios_menu_visto(idx, pol.t, pol.e, pol.nome);
    else reacao_detalhe_estrelas(cat_item(idx));
    return;
  }
  reacao_polegar(pol.id, pol.tipo, pol.titulo, f == at ? 0 : POL_NOTA[f]);
}
// Modal while open: eats every event. Only an OK pressed down HERE chooses (the KEYUP of the OK that opened it does not).
static int polEvento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!pol.aberto) return 0;
  if (e->type != SDL_KEYDOWN && e->type != SDL_KEYUP) return 1;
  k = e->key.keysym.sym;
  if (e->type == SDL_KEYUP) {
    if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && pol.okArmado) { pol.okArmado = 0; polEscolher(); }
    return 1;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { if (!e->key.repeat) pol.okArmado = 1; return 1; }
  pol.okArmado = 0;
  if (k == SDLK_LEFT && pol.foco > 0) pol.foco--;
  else if (k == SDLK_RIGHT && pol.foco < POL_SLOTS - 1) pol.foco++;
  else if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE || k == SDLK_DELETE ||
           e->key.keysym.scancode == NV_SCANCODE_BACK) pol.aberto = 0;
  return 1;
}
static void polZerar(void) { pol.aberto = 0; pol.okArmado = 0; pol.vis = pol.visV = 0.0f; pol.temAnc = 0; }
static void polPtrFocar(int a, int b) { (void)b; if (pol.aberto && a >= 0 && a < POL_SLOTS) pol.foco = a; }
static void polPtrFora(int a, int b) { (void)a; (void)b; pol.aberto = 0; }

// Final box: centred on the anchor, BELOW it when pill + label fit, otherwise ABOVE; never over the anchor's row, always on screen.
static GfxRect polCaixa(GfxRect anc) {
  GfxRect r;
  float bloco = POL_H + POL_ROT_VAO + POL_ROT_H;
  r.w = POL_PAD * 2.0f + POL_SLOT * POL_SLOTS; r.h = POL_H;
  r.x = anc.x + anc.w * 0.5f - r.w * 0.5f;
  if (r.x < POL_BORDA) r.x = POL_BORDA;
  if (r.x + r.w > NV_TELA_W - POL_BORDA) r.x = NV_TELA_W - POL_BORDA - r.w;
  r.y = anc.y + anc.h + POL_VAO;
  if (r.y + bloco > NV_TELA_H - POL_BORDA) r.y = anc.y - POL_VAO - bloco;
  if (r.y < POL_BORDA) r.y = POL_BORDA;
  return r;
}
static const char *polRotulo(int f, int at) {
  if (f == 3) return pol.ep ? "Mais opções" : "Avaliar com estrelas";
  if (f == at) return "Remover avaliação";
  return POL_ROTULO[f];
}
static void polIcone(int i, float cx, float cy, float ink, float a) {
  float g = POL_ICONE;
  GfxRect ig = { cx - g * 0.5f, cy - g * 0.5f, g, g };
  if (i == 0) gfx_icone(ig, "pl_thumbs-down", ink, ink, ink, a);
  else if (i == 1) gfx_icone(ig, "pl_thumbs-up", ink, ink, ink, a);
  else if (i == 2) {
    // The two overlapping thumbs of the row's circle (desenhaBotao), same offsets.
    float g2 = g * 0.86f;
    gfx_icone((GfxRect){ cx - g2 * 0.80f, cy - g2 * 0.62f, g2, g2 }, "pl_thumbs-up", ink, ink, ink, a * 0.55f);
    gfx_icone((GfxRect){ cx - g2 * 0.22f, cy - g2 * 0.38f, g2, g2 }, "pl_thumbs-up", ink, ink, ink, a);
  } else gfx_icone(ig, "aj_ellipsis", ink, ink, ink, a);
}
static void polDesenhar(float a) {
  Uint32 agora = SDL_GetTicks();
  float dt = pol.tick ? (float)(Uint32)(agora - pol.tick) * 0.001f : 0.0f;
  int temAgora = pol.ep ? polTemEp : polTemBotao;
  pol.tick = agora;
  if (temAgora) { pol.anc = pol.ep ? polAncEp : polAncBotao; pol.temAnc = 1; }
  polTemBotao = polTemEp = 0;
  // Casa (2026-12-15): review of item 50, a pill whose anchor was not drawn this frame would be an invisible modal
  // that eats every key: close it at once instead.
  if (pol.aberto && !pol.temAnc) { pol.aberto = 0; pol.vis = pol.visV = 0.0f; return; }
  // The title pill belongs to the top of the page, the episode pill to the focused card: if the page left them, it closes.
  if (pol.aberto && (pol.ep ? !(nivel >= 1 && foco.fileira == SEC_EPISODIOS) : nivel != 0)) pol.aberto = 0;
  if (ajustes_animacoes_reduzidas()) {
    pol.vis = pol.aberto ? 1.0f : 0.0f; pol.visV = 0.0f;
    pol.fx = (float)pol.foco; pol.fxV = 0.0f;
  } else {
    pol.vis = anim_mola2(&pol.visV, pol.vis, pol.aberto ? 1.0f : 0.0f, dt, 22.0f);
    pol.fx = anim_mola2(&pol.fxV, pol.fx, (float)pol.foco, dt, 26.0f);
  }
  if (!pol.aberto && pol.vis < 0.003f) { pol.vis = pol.visV = 0.0f; return; }
  if (!pol.temAnc || a <= 0.002f) return;
  {
    GfxRect fim = polCaixa(pol.anc), ini, r, d;
    float p = anim_clamp(pol.vis, 0.0f, 1.0f), fcx = fim.x + fim.w * 0.5f, cxr, cyr, tinta, fr = 1, fg = 1, fb = 1;
    int at = polAtivo(), i;
    // Born as the button's disc (title) or as a disc on the card's edge, already at the pill's height (episode).
    if (pol.ep) ini = (GfxRect){ fcx - POL_H * 0.5f, fim.y, POL_H, POL_H };
    else ini = (GfxRect){ pol.anc.x + pol.anc.w * 0.5f - POL_H * 0.5f, pol.anc.y + pol.anc.h * 0.5f - POL_H * 0.5f, POL_H, POL_H };
    r.x = ini.x + (fim.x - ini.x) * p; r.y = ini.y + (fim.y - ini.y) * p;
    r.w = ini.w + (fim.w - ini.w) * p; r.h = POL_H;
    cxr = r.x + r.w * 0.5f; cyr = r.y + r.h * 0.5f;
    ponteiro_camada();
    if (pol.aberto) ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, polPtrFora, 0, 0);
    gfx_cor(r, NV_RAIO_PILL, 0.05f, 0.05f, 0.06f, 0.62f * a);   // dark base: the page behind must not show through
    plrui_cartao(r, POL_H * 0.5f, a);
    gfx_recorte(r.x, r.y, r.w, r.h);
    // Focus disc, sliding between the slots: the row's focus skin (accent fill, or the white glass pill).
    { float sx = fim.x + POL_PAD + POL_SLOT * (pol.fx + 0.5f);
      float x = cxr + (sx - fcx) * p;
      d = (GfxRect){ x - POL_DISCO * 0.5f, cyr - POL_DISCO * 0.5f, POL_DISCO, POL_DISCO };
      if (ajustes_vidro()) {
        gfx_vidro_pilula_cheia(d, NV_RAIO_PILL, 1.0f, a);
        tinta = (float)gfx_vidro_tinta(1.0f) / 255.0f;
      } else {
        tinta = ajustes_acento_tinta(&fr, &fg, &fb);
        gfx_cor(d, NV_RAIO_PILL, fr, fg, fb, a);
      } }
    for (i = 0; i < POL_SLOTS; i++) {
      float sx = fim.x + POL_PAD + POL_SLOT * ((float)i + 0.5f);
      float x = cxr + (sx - fcx) * p;
      float w = 1.0f - fabsf(pol.fx - (float)i);
      float ink;
      if (w < 0.0f) w = 0.0f;
      ink = 1.0f + (tinta - 1.0f) * w;
      if (i == at) {
        // The saved choice: a thin ring around its slot, in the icon's ink so it reads on the focus disc too.
        GfxRect s = { x - POL_DISCO * 0.5f, cyr - POL_DISCO * 0.5f, POL_DISCO, POL_DISCO };
        gfx_anel_fora(s, NV_RAIO_PILL, 2.0f, 3.0f, ink, ink, ink, 0.85f * a);
      }
      polIcone(i, x, cyr, ink, a);
      if (pol.aberto && p > 0.85f)
        ponteiro_alvo(sx - POL_SLOT * 0.5f, fim.y, POL_SLOT, POL_H, polPtrFocar, NULL, i, 0);
    }
    gfx_sem_recorte();
    // The label of the slot in focus, on a plate as wide as the LONGEST label of this pill (no size change while moving).
    { float lw = 0.0f, ly = r.y + POL_H + POL_ROT_VAO;
      int k;
      TxtLinha l;
      GfxRect pl;
      for (k = 0; k < POL_SLOTS; k++) {
        TxtLinha t = txt_linha(TXT_PG_ROTULO, i18n(polRotulo(k, -1)), 243, 242, 239, 255);
        if (t.w > lw) lw = t.w;
      }
      { TxtLinha t = txt_linha(TXT_PG_ROTULO, i18n("Remover avaliação"), 243, 242, 239, 255);
        if (t.w > lw) lw = t.w; }
      lw += 48.0f;
      pl = (GfxRect){ cxr - lw * 0.5f, ly, lw, POL_ROT_H };
      gfx_recorte(cxr - lw * 0.5f * p, ly - 20.0f, lw * p, POL_ROT_H + 40.0f);
      gfx_cor(pl, NV_RAIO_PILL, 0.05f, 0.05f, 0.06f, 0.62f * a);
      plrui_cartao(pl, POL_ROT_H * 0.5f, a);
      l = txt_linha(TXT_PG_ROTULO, i18n(polRotulo(pol.foco, at)), 243, 242, 239, 255);
      txt_desenhar_alpha(l, cxr - l.w * 0.5f, ly + (POL_ROT_H - l.h) * 0.5f, a);
      gfx_sem_recorte(); }
  }
}

static void detail_evento_(const SDL_Event *e) {
  if (musicaui_aberta()) { musicaui_evento(e); return; }
  if (sinopse_aberta()) {
    if (!episodios_menu_aberto() && sinopse_comentario_aberto() && e->type == SDL_KEYDOWN &&
        (e->key.keysym.sym == SDLK_LEFT || e->key.keysym.sym == SDLK_RIGHT))
      abrirComentario(comLeitorIndice + (e->key.keysym.sym == SDLK_RIGHT ? 1 : -1));
    else sinopse_evento(e);
    return;
  }
#ifdef NV_TOUCH_UI
  toqueDetalheSincronizarModo();
#endif
  if (corpoSobArte()) {
    if (trocaarte_aberto()) trocaarte_evento(e);
    return;
  }
#ifdef NV_TOUCH_UI
  if (toquerol_navegacao(e)) {
    toqueDetalheLimpar();
  }
#endif
  if (saindo) return;
  // The "O QUE ACHOU?" card opened from the page is modal: the key is its.
  if (reacao_aberta() && reacao_evento(e, 1)) return;
  // Casa (2026-12-15): item 50, the thumbs chooser is modal too while open.
  if (polEvento(e)) return;
  // CAROUSEL MOVING: the side arrows keep moving along the row (the title page in the middle of the way was not even built); any
  // other key builds the page of the title on the scene before acting on it.
  if (carro && !carCheia && carAplicado != carPos && e->type == SDL_KEYDOWN && nivel == 0) {
    SDL_Keycode kc = e->key.keysym.sym;
    if (kc == SDLK_RIGHT) { carPasso(1); return; }
    if (kc == SDLK_LEFT)  { carPasso(-1); return; }
    if (!(kc == SDLK_ESCAPE || kc == SDLK_AC_BACK || kc == SDLK_BACKSPACE ||
          kc == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK))
      carAplicar();
  }
  // FULL SCREEN TRAILER takes the keyboard: OK pauses, Back closes. The autoplay in the background does not go through here: it has
  // no keyboard, the page keeps its own, and anything that takes the page off the top closes it (detail_atualizar).
  if (trailer_cheia() && trailer_evento(e)) return;
  // "TROCAR ARTE" TAKES EVERYTHING while open (#142): it is the most recent thing on the screen, and its Back closes only itself.
  if (trocaarte_aberto()) { trocaarte_evento(e); return; }
  // THE FRIENDS LIST (OK on the friends island) is modal while open.
  if (amtui_aberta()) { amtui_evento(e); return; }
  // Casa (2026-12-15): item 25, the ratings sheet (OK on the average card) is modal while open: every event is its.
  if (notasui_folha_aberta()) { notasui_folha_evento(e); return; }
  // "MAIS OPCOES" aberta come o teclado; o OK nela devolve a acao.
  if (detmais_aberto()) {
    int dm = detmais_evento(e);
    if (dm >= 0) executarMais(dm);
    return;
  }
  // CINEMA MODE: the first key only brings back the text block (the trailer keeps going); Back closes the trailer and stays on the page.
  if (trailerCinema.oculta && e->type == SDL_KEYDOWN && !e->key.repeat) {
    SDL_Keycode kc = e->key.keysym.sym;
    trailercinema_tecla(&trailerCinema);
    if (kc == SDLK_AC_BACK || kc == SDLK_ESCAPE || kc == SDLK_BACKSPACE || kc == SDLK_DELETE ||
        e->key.keysym.scancode == NV_SCANCODE_BACK) trailer_fechar();
    return;
  }

  // THE WATCHED MENU TAKES THE EVENTS. Same rule as the person sheet just below: it is the most recent thing on the screen, and it is
  // the one the person is looking at.
  if (episodios_menu_aberto()) {
    episodios_menu_evento(e);
    // "Fontes deste episodio" is the door that the long press took from the card: before it, any OK there opened the sources.
    if (episodios_menu_pediu_fontes()) {
      pedFontes = 1;
      // The target of the MENU, not of the focus: opened by a long press on a card, the menu remembers its episode (vmT/vmE), and the
      // choice is its too.
      episodios_menu_fontes(&pedFontesT, &pedFontesE);
    }
    return;
  }

  // THE PERSON SHEET takes the events while open. It is another screen and not a section of this one: letting the title screen keep
  // answering underneath would make the arrow move two things at once.
  //
  // The `return` at the end of this block is what makes it hold. It already existed, but the brace that opened it also covered the
  // two blocks below: the arrows on "Avaliações" and the navigation/OK of "Mais como este" and "Coleção" were inside
  // `if (pessoaAberta)` requiring `!pessoaAberta`, that is, they never ran. That is why you could not move or open anything in the
  // recommendations: the code was written and unreachable.
  // HOLDING OK ON THE FILMOGRAPHY, THE SAGA LIST OR THE RECOMMENDATIONS = the poster menu. The filmography and the saga are their own
  // screens: the gesture is decided on release. In the Recommendations the rest of the page stays as it was (OK on KEYDOWN arms
  // okDesceEm); here only the threshold is measured, which detail_atualizar fires.
  { int r = ctxhold_evento(&holdLista, e, listaAceitaMenu());
    if (r == CTXH_LONGO) {
      if (menuNaLista()) { okDesceEm = 0; return; }
      r = CTXH_TOQUE;
    }
    if (colListaAberta || pessoaAberta) {
      if (r == CTXH_CONSUMIDO) return;
      if (r == CTXH_TOQUE) {
        if (colListaAberta) abrirParteColecao(); else abrirCredito();
        return;
      }
    } }
  if (colListaAberta) { eventoListaColecao(e); return; }
  if (pessoaAberta) {
    if (e->type != SDL_KEYDOWN) return;
    { int n = pessoa_n_creditos();
      switch (e->key.keysym.sym) {
        // Column 0 of the filmography: the sidebar over it (owner, 03/10); before, LEFT went back to the last item of the row above.
        case SDLK_LEFT:
          if (pessoaFoco % pessoaColunas() == 0) pediuMenu = 1;
          else pessoaFoco--;
          return;
        case SDLK_RIGHT: if (pessoaFoco + 1 < n) pessoaFoco++; return;
        case SDLK_UP:
          if (pessoaFoco >= pessoaColunas()) pessoaFoco -= pessoaColunas();
          else { /* Up at the top: the clock is not focusable */ }
          if (pessoaFoco / pessoaColunas() < pessoaLinha) pessoaLinha--;
          return;
        case SDLK_DOWN:
          if (pessoaFoco + pessoaColunas() < n) pessoaFoco += pessoaColunas();
          // The grid SCROLLS when the focus moves past the second visible row. Two rows fit on the screen; the third onward comes in pushing.
          if (pessoaFoco / pessoaColunas() > pessoaLinha + 1) pessoaLinha++;
          return;
        case SDLK_ESCAPE:
        case SDLK_BACKSPACE:
        case SDLK_DELETE:
        case SDLK_AC_BACK: pessoaAberta = 0; return;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: abrirCredito(); return;
        default: break;
      } }
    if (e->key.keysym.scancode == NV_SCANCODE_BACK) pessoaAberta = 0;
    return;
  }
    // The "Mais como este" tab is a VERTICAL LIST inside the cast row. While it is open, up/down move within it instead of changing row:
    // the same as the web, where the list has its own focus. In the per-episode ratings panel, left/right change the SEASON.
  if (e->type == SDL_KEYDOWN && foco.fileira == SEC_ELENCO && !pessoaAberta &&
      abaIdDe(abaInfo) == ABA_AVALIACOES && ehSerie() &&
      extras_n_temporadas() > 0) {
    int nt = extras_n_temporadas();
    // The charts below change along with it, right away, if they were already open.
    if (e->key.keysym.sym == SDLK_RIGHT && ratTemp + 1 < nt) { ratTemp++; if (audAberta) abrirAudiencia(); return; }
    if (e->key.keysym.sym == SDLK_LEFT  && ratTemp > 0)      { ratTemp--; if (audAberta) abrirAudiencia(); return; }
  }

  // "Colecao" on the series: the SAME mini card as the film, and OK opens the list. "Mais como este" remains the horizontal row of posters.
  if (e->type == SDL_KEYDOWN && foco.fileira == SEC_ELENCO && !pessoaAberta &&
      (abaIdDe(abaInfo) == ABA_RELACIONADOS || abaIdDe(abaInfo) == ABA_COLECAO)) {
    int col = (abaIdDe(abaInfo) == ABA_COLECAO);
    int n = col ? 1 : extras_n_relacionados();
    if (n > 7) n = 7;
    switch (e->key.keysym.sym) {
      case SDLK_RIGHT: if (!col && relFoco + 1 < n) { relFoco++; return; } break;
      case SDLK_LEFT:  if (!col && relFoco > 0)     { relFoco--; return; } break;
      case SDLK_RETURN:
      case SDLK_KP_ENTER: {
        if (col) {
          abrirListaColecao();
        } else {
          const char *id = extras_relacionado_imdb(relFoco);
          // "tmdb:<id>" = TMDB recommendation (tmdb_use_more_like_this): it has no imdb until the meta arrives, so it opens through the TMDB id directly.
          if (!strncmp(id, "tmdb:", 5))
            desc_pedir_titulo_semente("", atol(id + 5), ehSerie() ? "tv" : "movie",
                                      extras_relacionado_titulo(relFoco), extras_relacionado_ano(relFoco),
                                      extras_relacionado_poster(relFoco));
          else {
            int alvo = cat_indice_por_imdb(id);
            if (alvo >= 0) pedAbrir = alvo;
            else if (id[0]) desc_pedir_titulo_semente(id, 0, ehSerie() ? "series" : "movie", extras_relacionado_titulo(relFoco),
                                                      extras_relacionado_ano(relFoco),
                                                      extras_relacionado_poster(relFoco));
          }
        }
        return; }
      default: break;
    }
    // UP on the first item and DOWN on the last fall into the normal behaviour and leave the list, otherwise the focus would get stuck in it.
  }



  // THE PHRASES ARE A VERTICAL LIST, like the "Coleção" tab: up and down move WITHIN it. The section has a single column on purpose (see
  // secaoN), so there is nothing to do with left/right here.
  //
  // AT THE ENDS THE EVENT PASSES ON and the focus leaves the section: the same rule as the collection, and what stops the last section of
  // the document from becoming a trap you can only leave with Back.

  if (e->type == SDL_KEYDOWN && nivel >= 1 && foco.fileira == SEC_FRASES &&
      !pessoaAberta && seriefrases_n() > 0) {
    int i = seriefrases_selecionado(), n = seriefrases_n();
    if (e->key.keysym.sym == SDLK_DOWN && i + 1 < n) {
      seriefrases_selecionar(i + 1); return;
    }
    if (e->key.keysym.sym == SDLK_UP && i > 0) {
      seriefrases_selecionar(i - 1); return;
    }
  }

  if (e->type == SDL_KEYDOWN && (e->key.keysym.sym == SDLK_RETURN ||
                                 e->key.keysym.sym == SDLK_KP_ENTER)) {
    if (!okDesceEm) okDesceEm = SDL_GetTicks();
    return;
  }
  if (e->type == SDL_KEYUP && (e->key.keysym.sym == SDLK_RETURN ||
                               e->key.keysym.sym == SDLK_KP_ENTER)) {
    Uint32 dur;
    // RELEASING without having PRESSED is not a click. Without this guard the detail played by itself when it was opened: OK pressed on the
    // home delivers the KEYDOWN to the home (which opens the detail) and the KEYUP ARRIVES HERE already, at level 0 and button 0, which is
    // exactly "Reproduzir". You can see how the owner described it: "clica num titulo e ele ja clica duas vezes e inicia" (clicks a title and
    // it clicks twice by itself and starts).
    //
    // Before, this did not show, because the button lived at level 1 and the orphan KEYUP fell into no case. Moving the buttons to level 0
    // (which is where the web puts them) uncovered the defect that already existed.
    if (!okDesceEm) return;
    dur = ponteiro_ok_longo() ? NV_HOLD_MS : SDL_GetTicks() - okDesceEm;
    okDesceEm = 0;
    if (nivel == 0 && focoAmigos) {
      // The list of what each friend found, HERE (owner, 06/10/2026), and no longer the Activity tab of the panel, which only repeated "viu".
      AmigosTitulo at;
      int ut, ue;
      if (amigosDoTitulo(&at)) {
        ultimoEpisodio(&ut, &ue);
        amtui_abrir(&at, ut, ue, tituloDe(idx));
      }
    } else if (nivel == 0) {
      // FIXED order: primary, add to the list, mark as watched, sources.
      //
      // The eye button fell into the `else` and opened the SOURCES sheet: it never marked anything, despite the icon. Now it has its own request.
      int acao = acaoEm(botao);
      if (acao == ACAO_PRIMARIO) {
        if (dur >= NV_HOLD_MS) pedFontes = 1; else pedReproduzir = 1;

      } else if (acao == ACAO_INICIO) {
        // "Assistir do comeco" (issue #46): same path as the primary, but the router zeroes the resume of THIS session after arming the episode.
        pedDoInicio = 1;
      } else if (acao == ACAO_LEMBRAR) {
        // On/off right away, and it SAVES. No confirmation and no sheet: the state comes back on the button's own label, which is the only place
        // where the owner will look for it.
        const CatItem *ci = cat_item(idx);
        if (ci && ci->imdb[0]) {
          if (!strcmp(ci->tipo, "movie")) agenda_filme_alternar(ci->imdb, ci->titulo, ci->poster);
          else agenda_alternar_lembrete(ci->imdb);
          lembreteEm = SDL_GetTicks();
        }
      } else if (acao == ACAO_LISTA) {
        pedMarcar = 1;
      } else if (acao == ACAO_ASSISTIDO) {
        const CatItem *ci = cat_item(idx);
        pedAssistido = 1;
        snprintf(pedAssistidoId, sizeof pedAssistidoId, "%s", ci ? ci->imdb : "");
      } else if (acao == ACAO_MAIS) {
        int d[DMAIS_N];
        maisDisponiveis(d);
        detmais_abrir(d);
      } else if (acao == ACAO_REACAO) {
        // Casa (2026-12-15): item 50, OK on the thumbs circle opens the Netflix-style chooser anchored to it (polAbrirTitulo),
        // no longer the big rating card: that one moved to the "..." island ("Rate with stars") and to the chooser's "..." slot.
        polAbrirTitulo();
      } else {
        pedFontes = 1;
      }
    } else if (foco.fileira == SEC_NOTAS) {
      // Casa (2026-12-15): item 25, OK on the average card opens the ratings sheet (one row per source).
      notasui_folha_abrir(notasDados());
    } else if (foco.fileira == SEC_RELACIONADOS) {
      // Film and series recommendations: opens from the catalog when we already have the meta, otherwise requests it with the correct type, and the
      // router finishes when it arrives. "tmdb:<id>" = TMDB recommendation.
      const char *id = extras_relacionado_imdb(foco.coluna);
      if (!strncmp(id, "tmdb:", 5))
        desc_pedir_titulo_semente("", atol(id + 5), ehSerie() ? "tv" : "movie",
                                  extras_relacionado_titulo(foco.coluna), extras_relacionado_ano(foco.coluna),
                                  extras_relacionado_poster(foco.coluna));
      else {
        int alvo = id[0] ? cat_indice_por_imdb(id) : -1;
        if (alvo >= 0) pedAbrir = alvo;
        else if (id[0]) desc_pedir_titulo_semente(id, 0, ehSerie() ? "series" : "movie", extras_relacionado_titulo(foco.coluna),
                                                  extras_relacionado_ano(foco.coluna),
                                                  extras_relacionado_poster(foco.coluna));
      }
    } else if (foco.fileira == SEC_MUSICAS) {
      musAbrir();
    } else if (foco.fileira == SEC_COLECAO) {
      // The mini card opens the saga's LIST; that is where the part is chosen.
      abrirListaColecao();
    } else if (foco.fileira == SEC_PROGTEMP) {
      progAbrirTemporada(foco.coluna);
    } else if (foco.fileira == SEC_TEMPORADAS && ehShuffle(foco.coluna)) {
      // Random episode button: short or long tap, the gesture is the same.
      tocarAleatorio();
    } else if (foco.fileira == SEC_TEMPORADAS && dur >= NV_HOLD_MS) {
      // LONG PRESS ON THE TAB: the season menu (issue #108, "Pressing 'Season' brings up option to mark all as watched"). The short tap keeps
      // switching tabs: it is the everyday gesture, and marking the whole season must not come out by mistake from an ordinary OK. The held tab
      // becomes the chosen one, so that the checks that change are on the list that appears behind it.
      temporada = posTemp(foco.coluna);
      irParaTemporada(temporada, 0);
      episodios_menu_temporada(idx, temporadaEm(posTemp(foco.coluna)));
    } else if (foco.fileira == SEC_TEMPORADAS) {
      // Switching tabs FETCHES the season. Before, it only changed the highlight and the list stayed the same, which made the tab look broken.
      temporada = posTemp(foco.coluna);
      irParaTemporada(temporada, 1);
    } else if (foco.fileira == SEC_ELENCO && abaIdDe(abaInfo) == ABA_ELENCO) {
      // OK on a face opens the person's FILMOGRAPHY. It is the `openCastDetail` of the web (metaDetailsScreen.js:6165); here OK on the cast did nothing.
      const CatItem *ci = cat_item(idx);
      if (ci && foco.coluna >= 0 && foco.coluna < ci->nElenco) {
        if (ci->elenco[foco.coluna].tmdb > 0)
          detail_mostrar_pessoa(ci->elenco[foco.coluna].tmdb,
                                ci->elenco[foco.coluna].nome,
                                ci->elenco[foco.coluna].foto);
        else pessoaBuscar(ci, foco.coluna);
      }
    } else if (foco.fileira == SEC_ABAS_INFO) {
      abaInfo = foco.coluna;
    } else if (foco.fileira == SEC_COMENTARIOS && foco.coluna < nPilulasCom()) {
      // "Série | Episódio": the pill chooses the source of the cards (see the note in detail_atualizar on why it is not done when the focus passes).
      comentEp = foco.coluna;
      // Holding OK on "Episódio": choose the season and episode on the page's own rows; the OK from there returns the focus here.
      if (comentEp && dur >= NV_HOLD_MS) comentariosEscolher();
    } else if (foco.fileira == SEC_COMENTARIOS && dur < NV_HOLD_MS) {
      abrirComentario(foco.coluna - nPilulasCom());
    } else if (foco.fileira == SEC_TRAILERS) {
      // OK on a trailer. Where there is a page (Samsung), the trailer plays HERE, full screen and with sound, behind the canvas (trailer.h): this was
      // #82, where the TV's browser opened on top and the person did not know how to get back. On the LG it is still the webOS browser: the native
      // app has nowhere to embed a YouTube player.
      //
      // Sound: only where the source has it (LG). On Samsung the full screen changes: Apple there is video only, and the owner does not want a
      // switch to YouTube for sound. In the .tpk the full screen has sound, and that is why IMDb (MP4 with audio) comes before Apple (video only)
      // on Automatic: trailerFonte(..., 1), #178.
      tocarTrailerCheio(foco.coluna);
    } else if (foco.fileira == SEC_ESTUDIOS) {
      // OK on a logo opens the browse of that production company/network on vertudo: the same synthetic TMDB folder the collections use (issue #44),
      // built on the spot. Without a numeric id there is no endpoint to call: OK does nothing rather than guessing by name.
      //
      // vertudo_colecao keeps the POINTER to the folder, not a copy: that is why the struct is static and not local.
      static ColFolder pasta;
      static ColSource pastaFontes[COL_SOURCE_MAX];   // a pasta so aponta (#255)
      long tmdbId = extras_estudio_tmdb(foco.coluna);
      if (tmdbId > 0) {
        memset(&pasta, 0, sizeof pasta);
        memset(pastaFontes, 0, sizeof pastaFontes);
        pasta.sources = pastaFontes;
        snprintf(pasta.title, sizeof pasta.title, "%s",
                 extras_estudio_nome(foco.coluna));
        snprintf(pasta.sources[0].prov, sizeof pasta.sources[0].prov, "tmdb");
        snprintf(pasta.sources[0].tmdbTipo, sizeof pasta.sources[0].tmdbTipo,
                 "%s", extras_estudio_rede(foco.coluna) ? "NETWORK" : "COMPANY");
        pasta.sources[0].tmdbId = tmdbId;
        snprintf(pasta.sources[0].midia, sizeof pasta.sources[0].midia,
                 "%s", ehSerie() ? "TV" : "MOVIE");
        pasta.nSources = 1;
        vertudo_colecao(&pasta);
        // vertudo lives BELOW the detail in the screen stack: events only reach it when the detail is not open, and so does drawing. Without `saindo`
        // the list opened hidden behind the page, and it only appeared when the person gave up and went back to the home.
        saindo = 1;
      }
    } else if (foco.fileira == SEC_EPISODIOS) {
      // LONG PRESS OPENS THE WATCHED MENU; the short tap respects the source choice in Settings.
      //
      // "marcar este / ate aqui / a temporada inteira" existed since 1.0.25 and was UNREACHABLE from here: the menu only lived inside the episode
      // sheet, and the sheet only opens from inside the player. Whoever was on the detail page, which is where anyone would look, held the card and
      // saw the sources.
      const CatEp *ep = cat_episodio(idx, epAbsoluto(foco.coluna));
      if (comPicando) comentariosVoltar();
      else if (dur >= NV_HOLD_MS && ep) {
        // Casa (2026-12-15): item 50, the long press opens the thumbs chooser for THIS episode; its "..." slot opens the
        // watched menu that used to open here, so watched / sources / stars stay one step away.
        if (!polAbrirEpisodio(ep)) episodios_menu_visto(idx, ep->temporada, ep->episodio, ep->nome);
      }
      else
        // ISSUE #57, SECOND ROUND. The short tap on the episode card ALWAYS opened the sources sheet, and this is the card where a person presses OK
        // to resume a series. "Retomar" ended up at "escolha um link de novo" ("choose a link again"), which is the reporter's description word for word.
        //
        // THE FIRST FIX ONLY WORKED FOR HALF THE PEOPLE, and the reporter came back saying the defect was still there. It only played directly when
        // there was a REMEMBERED source (fontepref_tem), and fontepref_guardar() is called in a single place: when the person picks the source BY HAND,
        // in the sheet (app.c, in stream_folha_escolheu). What the automatic choice picks does not become a preference, on purpose. In other words,
        // whoever never opened the sheet never had a preference, fell into the `else` and saw the sheet again. The fix's condition excluded exactly the
        // people who complained most.
        //
        // Now it always plays, which is what "Retomar" means. If the app knows how to pick a source on its own at the FIRST playback, it knows how to pick
        // on resume: there is nothing to ask here. The remembered one, when it exists, still goes to the front of the verification queue in app.c.
        //
        // THE SHEET WAS NOT MADE UNREACHABLE, which was the reason it was in this tap: the hold on this same card opens the episode menu, which has
        // "Fontes deste episodio" (episodios.c), and the hold on the primary button opens the title's sheet (see the NV_HOLD_MS branch above). Whoever
        // wants to change the source has two paths; whoever wants to keep watching has the short tap, which is the common case.
        //
        // ISSUE #513. The "always plays" rule applied to the setting in automatic mode. With "Escolher a fonte ao reproduzir" on (autoplay off), a tap on
        // a series episode under "Continuar assistindo" went STRAIGHT to playback: the remembered source (fontepref) and the one from the last session
        // (fontevolta) came in before the sheet opened, and the hand-picked episode played without asking. Here the choice is explicit, so the setting
        // takes precedence and opens the sheet; the "Retomar" of Continuar assistindo and the primary button keep playing as before.
        if (ajustes_fonte_manual() && ep) {
          pedFontes = 1;
          // The card is the target, even with the focus already out of the row when the sheet closes: the choice has to play THIS episode (#513).
          // Without CatEp (focus beyond the list) there is no episode to lock.
          pedFontesT = ep->temporada; pedFontesE = ep->episodio;
        } else pedReproduzir = 1;
    }
    return;
  }

  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;

  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) {
    pessoaBuscaCancelar();
    if (comPicando) comentariosVoltar();
    else if (nivel > 0) nivel = 0;
    else if (carro && carCheia) carCheia = 0;   // full screen at the top -> card
    else if (nVolta > 0) { pedAbrir = voltaPilha[--nVolta]; voltando = 1; }   // back to the title it came from
    else { saindo = 1; pediuMenu = 0; }   // Back does not open a menu requested earlier
    return;
  }
  if (nivel == 0) {
    // Casa (2026-12-15): item 50, the rating opens from its thumbs button in the row (OK on ACAO_REACAO), no longer from Up.
    // Casa (2026-12-15): that button now opens the thumbs chooser (polAbrirTitulo); the big card is under "...".
    // UP on the friends island goes back to the button it was on; DOWN enters the sections; LEFT requests the side menu, as the first button does.
    if (focoAmigos) {
      if (k == SDLK_UP) { focoAmigos = 0; return; }
      if (k == SDLK_LEFT) { pediuMenu = 1; return; }
      if (k != SDLK_DOWN) return;
      focoAmigos = 0;
    } else if (k == SDLK_DOWN && !(carro && !carCheia)) {
      AmigosTitulo at;
      if (amigosDoTitulo(&at)) { focoAmigos = 1; return; }
    }
    // Casa (2026-12-15): item 50, UP no longer opens the rating card: the corner hint that explained the gesture is gone and the
    // card now has its own button in the row (ACAO_REACAO). An invisible shortcut would open a panel nobody asked for.
    // #407: Up focuses the clock; only OK opens its panel.
    // Casa (2026-12-18): owner, Mi Box: "on the details page of every home, Up should show only the trailer". Up on the
    // action row now opens the title's trailer full screen (the same path as "Watch trailer" under "..."), and Back comes
    // back to the page with the same focus. Only when an in-app source exists: never the external app from a stray Up.
    if (k == SDLK_UP && !e->key.repeat) {
      int q = 0;
      if (trailer_suportado() && trailerFonte(0, &q, 1)) tocarTrailerCheio(0);
      return;
    }
    // CAROUSEL: the first down arrow only stretches the card (see carCheia).
    if (k == SDLK_DOWN && carro && !carCheia) { carCheia = 1; return; }
    if (k == SDLK_DOWN) {
      sincronizarEpisodioPadrao();
      epEscolhido = 1;
      // Going down from the hero falls onto the first FOCUSABLE row. On a film there are no seasons or episodes, and stopping on an empty row left the
      // D-pad unresponsive. It has to be secaoColunas and not secaoN: the trailers are DRAWN but do not accept focus, and a film with no cast would land on them.
      //
      // THE COLUMN COMES FROM MEMORY, not from zero. Issue #43: hard-coding 0 here threw away the season and episode that detail_abrir seeded in
      // colunaLembrada. The season row always opened on the first tab, and on the next frame it would switch the episode list to the wrong season
      // (see the synchronizer in detail_atualizar).
      for (int o = 0; o < N_ORDEM; o++) {
        int r = ordemSecoes()[o];
        if (secaoColunas(r) > 0) {
          int alvo = foco.colunaLembrada[r];
          if (alvo >= secaoColunas(r)) alvo = secaoColunas(r) - 1;
          if (alvo < 0) alvo = 0;
          foco.fileira = r; foco.coluna = alvo; nivel = 1;
          break;
        } }
    }
    else if (k == SDLK_RIGHT) {
      // Carousel: one more right at the end of the button row goes to the NEXT title in the row (the same gesture as the Apple app).
      if (botao < nBotoes() - 1) botao++;
      else if (carro && !carCheia) carPasso(1);
    }
    else if (k == SDLK_LEFT)  {
      // LEFT on the first button asks for the side bar, which opens OVER the page (app.c). One tap only. In the carousel it is the PREVIOUS title;
      // only on the first of the row does it ask for the bar.
      if (botao > 0) botao--;
      else if (carro && !carCheia && carPos > 0) carPasso(-1);
      else if (!(carro && carCheia)) pediuMenu = 1;
    }
    return;
  }
  // THE GUARD THAT EXISTED HERE blocked going DOWN from the tabs whenever the chosen tab was not "Criador e elenco", and with that it locked access
  // to "Mais como este", "Coleção" and "Comentários", whose navigation code was already written just above and was never reached.
  //
  // It is no longer needed: secaoN returns the count OF THE ACTIVE TAB, so the row either has real columns (and the focus lands on what is drawn)
  // or has zero, and focus_mover skips it on its own.
  // EPISODE ROW OF A SERIES: the row is horizontal, so left/right MOVE across the episodes and, at the END, pass on to the neighbouring season
  // (owner, 03/10: changing season only by pressing sideways over the episode). Right on the last one goes to the first of the next season; left on
  // the first goes to the last of the previous one. On the first or last season nothing changes (left on the first of T1 still asks for the side menu).
  if (ehSerie() && foco.fileira == SEC_EPISODIOS && (k == SDLK_LEFT || k == SDLK_RIGHT) &&
      detail_ep_borda(k == SDLK_RIGHT ? 1 : -1)) return;
  // NOTES: one stop only (the big number); left asks for the menu, right does not move, up/down leave by the common rule.
  if (foco.fileira == SEC_NOTAS) {
    if (k == SDLK_RIGHT) return;
    if (k == SDLK_LEFT) { pediuMenu = 1; return; }
  }
  if (k == SDLK_RIGHT) {
    if (!focus_mover(&foco, 1, 0) && !ehSerie() && parDir(foco.fileira) >= 0 &&
        foco.nColunas[parDir(foco.fileira)] > 0) {
      foco.colunaLembrada[foco.fileira] = foco.coluna;
      foco.fileira = parDir(foco.fileira); foco.coluna = 0;
    }
  }
  else if (k == SDLK_LEFT)  {
    if (!focus_mover(&foco, -1, 0)) {
      int e2 = ehSerie() ? -1 : parEsq(foco.fileira);
      if (e2 >= 0 && foco.nColunas[e2] > 0) {
        foco.fileira = e2;
        foco.coluna = foco.nColunas[e2] - 1;
      } else pediuMenu = 1;
    }
  }
  else if (k == SDLK_DOWN)  moverFileira(1);
  else if (k == SDLK_UP)    { if (!moverFileira(-1)) nivel = 0; }
}

// "Producao" pills: width by the name; they wrap at the width of the section column (on the film, the right half of the Ficha | Producao row).
// Network/studio logo: fixed height in the pill; the width comes from the file's proportion (3:1 until it goes down) and is capped.
// 0 = no logo, the pill carries the name.
#define EST_LOGO_H 30.0f
#define EST_LOGO_WMAX 190.0f
static int estLogoDim(int c, float *w, float *h) {
  const char *logo = extras_estudio_logo(c);
  float ap;
  if (!logo[0]) return 0;
  ap = tex_aspecto(logo);
  if (ap <= 0.0f) ap = 3.0f;
  *h = EST_LOGO_H; *w = *h * ap;
  if (*w > EST_LOGO_WMAX) { *w = EST_LOGO_WMAX; *h = *w / ap; }
  return 1;
}
static float estLargura(int c) {
  float lw, lh;
  int w;
  if (estLogoDim(c, &lw, &lh)) return lw + EST_PAD * 2.0f;
  w = txt_largura(TXT_G18M, extras_estudio_nome(c));
  if (w > 420) w = 420;
  return (float)w + EST_PAD * 2.0f;
}
static float estColuna(void) {
  return ehSerie() ? NV_TELA_W - ANC(NV_DETP_X) * 2 : wSec[SEC_ESTUDIOS];
}
static void estPosicao(int c, float *x, float *y) {
  float px = 0.0f, py = 0.0f, lim = estColuna();
  for (int k = 0; k <= c; k++) {
    float w = estLargura(k);
    if (px > 0.0f && px + w > lim) { px = 0.0f; py += EST_CARD_H + EST_GAP; }
    if (k == c) break;
    px += w + EST_GAP;
  }
  *x = px; *y = py;
}
static float estAltura(void) {
  int n = extras_n_estudios();
  float x, y;
  if (n <= 0) return 0.0f;
  if (n > N_ITENS) n = N_ITENS;
  estPosicao(n - 1, &x, &y);
  return y + EST_CARD_H;
}
// Vertical offset of the item inside the section (only the pills wrap).
static float yItem(int r, int c) { (void)r; (void)c; return 0; }

// Item width and horizontal step of each row. Season and information tabs have a VARIABLE width (it comes from the text), so their step is not a
// constant like the episode's.
static float larguraItem(int r, int c) {
  switch (r) {
    case SEC_TEMPORADAS:  return ehShuffle(c) ? ANC(NV_DETP_TEMP_H) : larguraTemporada(posTemp(c));
    case SEC_EPISODIOS:   return epCardW();
    case SEC_ABAS_INFO:   return larguraAbaInfo(c);
    case SEC_TRAILERS:     return NV_DETF_TR_W;
    case SEC_RELACIONADOS: return REL_CARD_W;
    case SEC_COMENTARIOS:
      return (c < nPilulasCom()) ? larguraPilulaCom(rotuloPilulaCom(c)) : COM_CARD_W;
    // The table is a single block, the width of the divider. Falling into the `default` would give it the width of a cast avatar, and the horizontal
    // culling would cut the table off the screen.
    case SEC_ESTUDIOS:    return EST_CARD_W;
    case SEC_DETALHES:    return larguraDetalhes();
    // A single block the width of the content: the charts and the two phrase panels take the whole band. Falling into the `default` would give them the
    // width of an avatar, and the horizontal cut would clip everything off the screen.
    case SEC_AUD_ARCO:
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL:
    case SEC_NOTAS:
    case SEC_NOTAS_EP:
    case SEC_PROGTEMP:
    case SEC_FRASES:      return NV_TELA_W - ANC(NV_DETP_X) * 2;
    case SEC_COLECAO:     return COL_CARD_W;
    case SEC_MUSICAS:     return MUS_W;
    default:              return NV_DETP_EL_W;
  }
}
// x of item `c` INSIDE the row (before the horizontal scroll).
static float xItem(int r, int c) {
  float x = ANC(NV_DETP_X);
  for (int k = 0; k < c; k++) {
    if (r == SEC_EPISODIOS) { x += epCardPasso(); continue; }
    if (r == SEC_ELENCO)    { x += NV_DETP_EL_PASSO; continue; }
    if (r == SEC_TRAILERS)  { x += NV_DETF_TR_PASSO;  continue; }
    if (r == SEC_RELACIONADOS) { x += REL_CARD_W + REL_CARD_GAP; continue; }
    if (r == SEC_ESTUDIOS)     { x += EST_CARD_W + EST_GAP; continue; }
    if (r == SEC_COMENTARIOS) {
      // The pills add up width + gap; the CARDS restart at NV_DETP_X because they sit on a LOWER line. xItem is no longer monotonic in this row, and that
      // is no problem: the horizontal scroll only consults the FOCUSED column, never the whole sequence.
      int np = nPilulasCom();
      if (c <= np) x += larguraPilulaCom(rotuloPilulaCom(k)) + COM_PILL_GAP;
      else if (k >= np) x = ANC(NV_DETP_X) + (float)(c - np) * (COM_CARD_W + COM_CARD_GAP);
      continue;
    }
    if (r == SEC_DETALHES)  { continue; }   // coluna unica: sempre em ANC(NV_DETP_X)
    // The audience has one column per EPISODE, but they are not side by side: they are positions inside a chart that takes the whole band. All start at
    // NV_DETP_X, and serieaud_selecionar marks the chosen one. Phrases likewise, with the single column.
    if (EH_AUD(r) || r == SEC_FRASES || r == SEC_NOTAS || r == SEC_NOTAS_EP ||
        r == SEC_PROGTEMP) continue;
    if (r == SEC_TEMPORADAS) x += larguraItem(r, k) + ANC(NV_DETP_TEMP_GAP);
    else x += larguraAbaInfo(k) + NV_DETP_ABA_SEP * 2 + 9.0f;  // 9 = largura do "|"
  }
  return x;
}

// Recounts the columns of each section on every frame.
//
// The focus_iniciar of detail_abrir freezes nColunas with what EXISTS AT THE MOMENT of opening, and the episodes, seasons and cast arrive FROM THE
// NETWORK, seconds later. With the count stuck at zero, focus_mover refuses any lateral step (`novo < nColunas[fileira]` never passes), which is the
// defect reported: "a lista de episodios nao mexe para os lados" (the episode list does not move sideways).
//
// It exits early when nothing changed, so it costs N integer comparisons. Same pattern as sincronizarFileiras() on the home, for the same reason:
// whoever fills the catalog is another thread.
// How many columns of the section accept FOCUS. Not always the same as secaoN, which says how many are DRAWN.
//
// Trailers are the case: the cards appear, but do not receive focus. This port has no YouTube player, and the rule already written twice in this code
// (the trailer button removed from the hero, the YouTube glyph swapped on the third circle) is that a control that promises what it does not deliver
// is worse than having none. Skipping the row hides nothing: going down from the Cast to the Details, the scroll passes over the trailers and they
// are visible on the way.
static int secaoColunas(int r) {
  // TRAILERS ARE FOCUSABLE. They were kept out of focus for a while, on the argument that this port does not play YouTube, and a control that promises
  // what it does not deliver is worse than its absence: the same rule that removed the trailer button from the hero.
  //
  // The owner asked for the opposite, and he is right in this case: skipping the whole row even prevents BROWSING the trailers to read their names, and
  // "nao consigo navegar nos trailers" is a bigger defect than an OK with no effect. The card still does nothing on OK while there is no player.
  return secaoN(r);
}

static void sincronizarColunas(void) {
  int r, mudou = 0;
  for (r = 0; r < N_SECOES; r++) {
    int n = secaoColunas(r);
    if (foco.nColunas[r] != n) { foco.nColunas[r] = n; mudou = 1; }
  }
  if (!mudou) return;
  // THE EMPTY LIST IS TRANSIENT, AND CLAMPING TO IT LOST THE EPISODE (#102). cat_definir_tudo zeroes nEps on purpose at each republication of the
  // discovery, so the row stays at zero for a few frames. Clamping the column to 0 then threw the focus to the first episode of the season, and epAncora
  // copied the zero right after, and the carousel "went back to E1 by itself" while the person was reading the menu over it. While there are no episodes,
  // the column stays where it was; when they come back, it is RELOCATED by the episode number stored in comEpT/comEpE, which is stable and survives the
  // replacement of the catalog block.
  if (foco.nColunas[SEC_EPISODIOS] < 1) return;
  if (comEpT >= 0 && comEpE > 0) {
    int c, n = foco.nColunas[SEC_EPISODIOS];
    for (c = 0; c < n; c++) {
      const CatEp *e = cat_episodio(idx, epAbsoluto(c));
      if (e && e->temporada == comEpT && e->episodio == comEpE) {
        if (foco.fileira == SEC_EPISODIOS) foco.coluna = c;
        epAncora = c;
        break;
      }
    }
  }
  if (foco.coluna >= foco.nColunas[foco.fileira])
    foco.coluna = foco.nColunas[foco.fileira] > 0
                ? foco.nColunas[foco.fileira] - 1 : 0;
}

// THE INDEX IS NOT STABLE, AND THIS SCREEN LIVES FOR MINUTES.
//
// `idx` is a position in the catalog vector, and cat_definir_tudo REPLACES THE WHOLE BLOCK (three points in descoberta.c). Every republication with this
// screen open made the index point to whoever had come to occupy that position, and the result was the title page swapping by itself to another film.
//
// MEASURED IN THE REPORT, and its three parts match this cause: "pisca" (flickers) is the block swap; "abre um titulo diferente" (opens a different title)
// is the new occupant; "primeiro abre algo de Continuar assistindo" (first opens something from Continuar assistindo) because those items occupy the FIRST
// positions of the catalog, so a title opened from there has index 0..7, which is exactly the band the republication rewrites first. And "depois de alguns
// minutos parado" (after a few minutes idle) is the periodic sync, which runs every five.
//
// The player did not suffer from this because the sync does not run while it is open: they thought about it for the player and not for this screen. Issue #16.
//
// The stable identity is the imdb. When the title disappears from the catalog (the new catalog may not bring the row it came from), the copy saved on
// opening comes back through cat_acrescentar: better to reinsert it than to leave the screen showing another work.
static void revalidarIdx(void) {
  const CatItem *ci;
  int novo;
  if (!idxImdb[0]) return;
  ci = cat_item(idx);
  if (ci && !strcmp(ci->imdb, idxImdb)) return;      // caso comum: nada mudou
  novo = cat_indice_por_imdb(idxImdb);
  if (novo < 0 && idxTemCopia) novo = cat_acrescentar(&idxCopia);
  if (novo < 0) return;                              // nowhere to go: stays
  // THE SAME TITLE IN THE SAME POSITION, only with the id written another way: the series card carries the episode ("tt0052520:1:32") and the copy kept
  // in this position does not, or vice versa. cat_indice_por_imdb matches the two (mesmoTitulo) and returns the idx itself: there was no rebuild at all.
  // Before, the strcmp above failed on EVERY frame and the line below came out 20 to 40 times a second: on the D1, 3400 lines every 5 min (ids 15821..15897,
  // "tt20285780 saiu de 0 para 0"; 15747, "475 para 475"), which filled the 200 KB of the record and wiped out the rest of the log. The stored id is NOT
  // replaced by the one from the screen: between the cat_item above and the search a republication may have happened, and adopting the id read there
  // would mean adopting another title.
  if (novo == idx) return;
  printf("[detail] catalogo remontou: %s saiu de %d para %d\n",
         idxImdb, idx, novo);
  fflush(stdout);
  idx = novo;
}

#ifdef NV_TOUCH_UI
static void trailerDetalheTela(void) {
  if (trailer_aberto() && (trailer_cheia() || trailer_dono() != TRAILER_DONO_HOME))
    trailer_rect((GfxRect){0, 0, NV_TELA_W, NV_TELA_H});
}
static int toqueDetalheRolar(const PonteiroRolagem *e) {
  int r = 0;
  if (!telefoneui_ativo() || !aberto || saindo || pessoaAberta || colListaAberta || trailer_cheia() || corpoSobArte()) return 0;
  if (e->eixoY) r = toquerol_evento(&toqueDetalhe, e);
  else {
    if (e->fase == PONT_ROL_INICIO) {
      toqueSecAtiva = -1;
      for (int i = 0; i < N_SECOES; i++) if (toquerol_evento(&toqueSec[i], e)) { toqueSecAtiva = i; r = 1; break; }
    } else if (toqueSecAtiva >= 0) r = toquerol_evento(&toqueSec[toqueSecAtiva], e);
  }
  if (r) {
    toqueDetalhe.livre = 1; velY = 0;
    if (toqueSecAtiva >= 0) velSec[toqueSecAtiva] = 0;
    if (e->eixoY) { nivel = 1; carCheia = 1; }
    ctxhold_cancelar(&holdLista); okDesceEm = 0;
  }
  return r;
}
static int toqueColecaoRolar(const PonteiroRolagem *e) {
  int r;
  if (!telefoneui_ativo() || !colListaAberta) return 0;
  r = toquerol_evento(&toqueColecao, e);
  if (r) { colListaVel = 0; ctxhold_cancelar(&holdLista); okDesceEm = 0; }
  return r;
}
static int toquePessoaRolar(const PonteiroRolagem *e) {
  int r;
  if (!telefoneui_ativo() || !pessoaAberta) return 0;
  r = toquerol_evento(&toquePessoa, e);
  if (r) { ctxhold_cancelar(&holdLista); okDesceEm = 0; }
  return r;
}
static void toqueColecaoFocar(int i, int b) { (void)b; colListaFoco = i; }
static void toquePessoaFocar(int i, int b) { (void)b; pessoaFoco = i; }
#endif

static float blocoAnt[3] = { -1.0f, -1.0f, -1.0f };   // Notas / Numeros / Progresso no quadro anterior

static void detail_atualizar_(float dt, Uint32 agora) {
  if (musicaui_aberta()) { musicaui_atualizar(agora); return; }
  if (aberto) revalidarIdx();
  pessoaBuscaAtualizar();
#ifdef NV_TOUCH_UI
  toqueDetalheSincronizarModo();
#endif
  // `agora` went unused when the rest of the season change was removed (see the note further below). It stays in the signature because it is the same in
  // all the screens, and app.c calls them all the same way.
  (void)agora;
  // Casa (2026-12-11): the Discover page's "Trailer" waits here for the first source, then
  // plays it full screen like the "Assistir trailer" button; it gives up after 12 s.
  if (pedTrailer && aberto && !saindo) {
    const char *u = trailer_suportado() ? trailerFonte(0, NULL, 1) : NULL;
    if (!pedTrailerAte) pedTrailerAte = agora + 12000;
    if (u || trailer_cheia()) { pedTrailer = 0; if (u && !trailer_cheia()) tocarTrailerCheio(0); }
    else if ((Sint32)(agora - pedTrailerAte) > 0) {
      pedTrailer = 0;
      printf("[trailer] detalhe: nenhum trailer para o pedido do Descobrir\n"); fflush(stdout);
    }
  } else if (pedTrailer && !aberto) pedTrailer = 0;
  episodios_menu_atualizar(dt);   // the springs of the watched menu / season panel
  int menuT,menuE;
  if (aberto && episodios_menu_trocou(&menuT,&menuE)) {
    const CatItem *ci=cat_item(idx);
    for (int i=0;ci && i<ci->nTemporadas;i++) if (ci->temporadas[i]==menuT) {
      if (temporada!=i) irParaTemporada(i,0);
      temporada=i; break;
    }
    for (int c=0;c<epVisiveis();c++) {
      const CatEp *ep=cat_episodio(idx,epAbsoluto(c));
      if (ep && ep->temporada==menuT && ep->episodio==menuE) {
        foco.fileira=SEC_EPISODIOS; foco.coluna=epAncora=c;
        foco.colunaLembrada[SEC_EPISODIOS]=c;
        foco.nColunas[SEC_EPISODIOS]=epVisiveis();
        comEpT=menuT; comEpE=menuE; break;
      }
    }
  }
  if (!aberto) { blocoAnt[0] = blocoAnt[1] = blocoAnt[2] = -1.0f; return; }
  if (pessoaAberta && pessoa_falhou()) {
    pessoaAberta = 0;
    ilha_avisar("det-elenco-sem-pagina", ILHA_INFO, NULL,
                i18n("Esta pessoa não tem página ainda"), 4000u, 0);
  }
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo()) trailerDetalheTela();
  if (detalheRetrato() && carro) {
    carCheia = 1; cartao = carTxt = cartaoVel = carTxtVel = 0;
  }
#endif
  // LEAVING: interrupts both threads even before the spring ends. Calling it every frame costs nothing (it is a flag under a mutex) and avoids needing an
  // edge: `saindo` is also set by paths that do not go through Back, such as OK on a studio, which opens vertudo and leaves this screen behind.
  if (saindo) { serieaud_fechar(); seriefrases_fechar(); trocaarte_fechar(); }
  if (colListaAberta) {
    // The focused row aims at ~35% of the height, the way the rest of the app scrolls.
    float passo = COLL_LIN_H + COLL_LIN_GAP;
    int n = extras_n_colecao();
    float alvo = (float)colListaFoco * passo - (NV_TELA_H * 0.35f - colecaoTopo());
    float maxY = (float)n * passo - (NV_TELA_H - colecaoTopo() - 60.0f);
    if (maxY < 0.0f) maxY = 0.0f;
    if (alvo > maxY) alvo = maxY;
    if (alvo < 0.0f) alvo = 0.0f;
#ifdef NV_TOUCH_UI
    if (toquerol_livre(&toqueColecao)) { colListaScroll = toquerol_clamp(colListaScroll, 0, maxY); colListaVel = 0; }
    else
#endif
    colListaScroll = anim_mola2(&colListaVel, colListaScroll, alvo, dt, NV_MOLA2_SCROLL);
  }
  trocaarte_atualizar(dt);
  // OK ON THE CHOICE SCREEN: the art frozen at opening (arteFixa/logoFixo) is precisely the one the person has just changed. Releases it and requests
  // again: with the choice recorded, artehero already returns the new one.
  if (trocaarte_consumir_mudanca()) {
    arteFixa[0] = logoFixo[0] = logoCatalogoFixo[0] = 0;
    arteFixaPoster = 0;
    artehero_logo_sessao_iniciar(cat_item(idx));
  }
  // AUTOMATIC TRAILER, muted, in place of the art (owner, 20/09/2026: "trailer autoplay direto na interface"). It starts NV_TRAILER_ESPERA_MS after the page
  // settles, once per opening, and only while the page is at the top with the hero showing: scrolling, opening a person sheet, a menu or leaving closes the
  // video and the art comes back. In full screen (button) the rule is different: only the keyboard closes it.
  if (trailer_suportado()) {
    int topo = !saindo && nivel == 0 && !pessoaAberta && !episodios_menu_aberto() &&
               !trocaarte_aberto() &&
               !pedReproduzir && !pedFontes && !player_aberto() &&
               pg < 0.05f && scrollY < 1.0f &&
               // CAROUSEL (owner, 01/10: "coloque pra tocar dentro do card"): the trailer plays in the card, but only with the strip stopped on the assembled title and the
               // opening settled. The plane is FULL SCREEN, like the art (GFX_JANELA: the art never scales, the card is a window over it); the card is the rounded hole
               // (carFundo). Stretching to full screen only enlarges the hole: the plane does not move.
               !(carro && (carAplicado != carPos || fabsf(carOff - (float)carPos) > 0.02f)) &&
               // Reduced animations: the card keeps the art (no video).
               !(carro && cartao > 0.01f && ajustes_animacoes_reduzidas());
    if (!detail_assentado() || !topo) { if (!trailer_cheia()) trailerDesde = 0; }
    else if (!trailerDesde) trailerDesde = agora;
    if (trailer_aberto() && !trailer_cheia() && !topo) trailer_fechar();
    if (saindo && trailer_aberto()) trailer_fechar();
    if (!trailer_aberto() && !trailerTentado && trailerDesde && topo &&
        agora - trailerDesde >= NV_TRAILER_ESPERA_MS &&
        ajustes_trailer_auto()) {
      int qual = 0;
      const char *u = trailerFonte(0, &qual, 0);
      if (u) {
        GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
        trailerTentado = 1;
        trailer_abrir(u, tela, ajustes_trailer_som(), 0);
#ifdef __EMSCRIPTEN__
        // The stage is the open SOURCE (TRF_*), so the deadline knows which one is next in the setting's order (trailerfonte_depois).
        trailerEtapa = qual;
        trailerDublado = qual == TRF_YOUTUBE;
        trailerEtapaCheia = 0;
        trailerPrazo = agora + NV_TRAILER_PREPARA_MS;
#endif
      }
    }
#ifdef __EMSCRIPTEN__
    trailerEscada(agora, topo);
#endif
    // trailer_mostra_video: on the .tpk the art stays until the zoom crop settles (#178); on the LG and in the .wgt it is always 1.
    { float alvo = (trailer_aberto() && trailer_tocando() && trailer_mostra_video()) ? 1.0f : 0.0f;
      // On the card the text block stays: cinema mode is for full screen.
      // Casa (2026-12-14): owner, "the trailer should stay behind the details, not open full screen;
      // for full screen I press Trailer". In Nuviofy the text block and the buttons stay over the
      // automatic trailer (as on the home since 2026-12-11); the other layouts keep the cinema mode.
      int toca = alvo > 0.5f && !trailer_cheia() && !(carro && cartao > 0.01f) && !ajustes_home_nuviofy();
      trailerFade = anim_mola(trailerFade, alvo, dt, NV_MOLA_SCROLL);
      trailercinema_passo(&trailerCinema, toca, dt, ajustes_animacoes_reduzidas()); }
  }
  // THE CATALOG CHANGED: THE EPISODES WENT ALONG, AND NOBODY REQUESTED THEM AGAIN.
  //
  // cat_definir_tudo zeroes the episode bands on purpose: the indices changed, and an old band would point to another title. But whoever had a series OPEN
  // lost the whole section, and nothing rebuilt it: the request only goes out in app.c when the page opens.
  //
  // MEASURED on the C9: "Os Aspones" publishes its 7 episodes at 13.4 s (`[desc] ... 7 episodios publicados`), the discovery cycle ends with
  // `[desc] catalogo montado com 292 titulos`, and from then on the section vanishes: the D-pad skips from "Temporadas" straight to the tabs, because a
  // section with zero columns is impassable (focus.c). For whoever is looking, the page of a series simply has nowhere to show the episodes.
  //
  // Requesting again is cheap: the meta is already in the disk cache (metaCacheObter), so this does not go back to the network. And desc_episodios goes out
  // on its own if the band already exists.
  { const CatItem *ci = cat_item(idx);
    if (ci && ehSerie() != extrasSerie) {
      extrasSerie = ehSerie();
      extras_pedir(ci->imdb, extrasSerie, ci->tmdb);
    } }
  // ALSO WHEN ONLY THE GENERATION OF THE BANDS MOVED (cat_geracao_episodios): the return of the episode vector clears the list without raising the revision.
  // And on opening (epGerConferido = 0), without waiting for someone to republish.
  { unsigned rev = cat_revisao(), eg = cat_geracao_episodios();
    if (rev != revistaVista || eg != epGerVista || !epGerConferido) {
      revistaVista = rev; epGerVista = eg; epGerConferido = 1;
      if (ehSerie() && cat_n_episodios(idx) < 1 && !desc_episodios_carregando(idx)) {
        const CatItem *ci = cat_item(idx);
        desc_episodios(idx, ci ? ci->temporada : 0);
      }
    } }
  sincronizarEpisodioPadrao();
  manterTemporadaEscolhida();   // Casa (2026-12-18): see its definition
  sincronizarColunas();
  // Releases the episode request that was kept because it arrived with another load in flight.
  desc_episodios_pendente();
  auditoriaEpisodios();

  // SEASON CHANGE BY THE FOCUS MOVEMENT, not by OK.
  //
  // The season row is a SELECTOR in the reference: moving with the d-pad already changes the episode list. Here the change only happened inside OK, and the
  // owner, passing over the pills, saw the list NOT change, which he described as "demora para atualizar quando troca de temporada". It was not a delay: it
  // did not happen.
  //
  // With REST, for the same reason as the hero (NV_HERO_REPOUSO_MS): sweeping four seasons end to end would fire four requests, of which only the last one
  // matters. It waits for the focus to stop, and only then switches.
  // WITHOUT REST: the rest went away together with its reason. It existed so as not to fire four requests when sweeping four tabs end to end; today switching
  // tabs requests nothing, it only changes which episodes the row shows. Waiting half a second to switch a VIEW is the very "delay when changing season" that
  // the rest was trying to avoid.
  if (nivel >= 1 && foco.fileira == SEC_TEMPORADAS) {
    if (!ehShuffle(foco.coluna) && posTemp(foco.coluna) != temporada) {
      temporada = posTemp(foco.coluna);
      irParaTemporada(temporada, 0);
    }
  } else if (foco.fileira == SEC_EPISODIOS) {
    // Moving through the episodes moves the anchor along too: going back to the tabs, the row does not jump back to the episode the tab left it on.
    epAncora = foco.coluna;
    { const CatEp *ep = cat_episodio(idx, epAbsoluto(foco.coluna));
      if (ep) { comEpT = ep->temporada; comEpE = ep->episodio; } }
  }

  // "Seu progresso" enters through the column of the season chosen on the page.
  if (ehSerie() && foco.fileira != SEC_PROGTEMP) {
    int c = tgraf_coluna(tgraf_dados(idx), temporadaEm(temporada));
    if (c >= 0) foco.colunaLembrada[SEC_PROGTEMP] = c;
  }

  // Left the season/episode rows without confirming: undoes the mode.
  if (comPicando && foco.fileira != SEC_EPISODIOS && foco.fileira != SEC_TEMPORADAS)
    comPicando = 0;
  // First time the focus reaches the "Episódio" pill (per profile): the island says that holding OK chooses the season and episode. The "Segure OK" label next
  // to the pill is the permanent version. The dismissal is only recorded after the island SHOWS it (ilha_mostrou): with the queue full, it discards the notice,
  // and the profile would never see the tip.
  if (comDicaPend && ilha_mostrou(COM_DICA_CHAVE)) { avisodisp_por(COM_DICA_CHAVE); comDicaPend = 0; }
  if (nivel >= 1 && foco.fileira == SEC_COMENTARIOS && ehSerie() && foco.coluna == 1 &&
      !avisodisp_tem(COM_DICA_CHAVE)) {
    if (!comDicaPend) {
      ilha_avisar(COM_DICA_CHAVE, ILHA_INFO, NULL,
                  i18n("Segure OK em Episódio para escolher a temporada e o episódio"), 6000u, 0);
      comDicaPend = 1;
    }
  } else comDicaPend = 0;

  // COMMENTS SELECTOR: the source changes on OK, NOT when the focus passes.
  //
  // It used to change when passing (#78, Owlphibia: "the TV Show option not being able to scroll through"): the pills and the cards are ONE row, so reaching the
  // series cards meant crossing the "Episódio" pill, which already changed the source on the way. The series cards were unreachable. Worse: `comentEp = foco.coluna`
  // also ran on the cards (column 2, 3...), and any non-zero value reads as "episode".
  //
  // The episode request keeps going out on every frame where the source is the episode's: it is cheap (the module leaves at once when it already has that T/E),
  // and it follows the episode in focus on the row above without needing a "changed" edge.
  if (nivel >= 1 && foco.fileira == SEC_COMENTARIOS && ehSerie()) {
    if (comentEp) {
      const CatItem *ci = cat_item(idx);
      int t = 0, ep = 0;
      if (ci && episodioDosComentarios(&t, &ep) && t >= 0 && ep > 0)
        extras_pedir_comentarios_ep(ci->imdb, t, ep);
    }
  }

  // THE TWO ON-DEMAND REQUESTS. See the note in audAberta: they go out when the FOCUS ENTERS the section, never when the page opens.
  //
  // Repeating is cheap on purpose: the two modules leave at once when they are already on the same title (and on the same season, in the case of the audience),
  // so calling per frame while the focus is here is the simplest way to avoid needing a "just entered" edge that fails when the catalog is rebuilt.
  if (nivel >= 1 && foco.fileira == SEC_NUMEROS) {
    // THE RATINGS ARE ALREADY IN HAND. They come from the same `seasons?extended=episodes,full` that draws the pills of the "Avaliações" tab; only the retention costs a request.
    abrirAudiencia();
    // O episodio em foco nos tres cartoes e a COLUNA focada.
    serieaud_selecionar(foco.coluna);
  }
  // SWITCHING SEASON UP THERE TOUCHES TWO THINGS DOWN HERE.
  //
  // 1. It CLOSES the audience and returns to the call. The module keeps one season at a time; without this the bands would keep drawing the charts of the PREVIOUS
  //    season under the new title: a chart with the right look and the numbers of something else, which is the defect serieaud.h tells us to avoid above all.
  //
  // 2. It TAKES ALONG the grid of pills of the "Avaliações" tab (`ratTemp`). It has its OWN season selector, which was always born on the first and never listened to
  //    the pills at the top of the page. This went unnoticed while it was the only thing in the tab; with the charts right below it, they became two readings of the same
  //    season side by side, disagreeing: visible in the capture as "T1" lit in the grid and "E1..E13 da T2" in the arc. The pills at the top are the PAGE's choice;
  //    whoever is inside the tab remains free to peek at another season with left/right.
  //
  // AND THE RECONCILIATION CANNOT DEPEND ONLY ON THE CHANGE. The `agoraT != audTempVista` fires once, on the first frame of the page, and at that instant the Trakt list
  // has almost always NOT ARRIVED YET (extras_n_temporadas() = 0), so audTemp() returns -1, ratTemp stays at 0, and since the season number no longer changes, the
  // reconciliation never runs again. With a series whose Trakt list starts at "Especiais" (season 0), or which simply does not have T1, index 0 points to another season,
  // and the grid disagrees with the pills again, exactly as before the fix above. The capture hid this because the extras stub answers on frame zero; the network does not.
  //
  // `ratSinc` marks that the reconciliation has happened with data in hand. Whoever enters the tab and moves with left/right remains free: that writes ratTemp without
  // touching this mark, and the mark is only re-armed when the PAGE changes season.
  if (ehSerie()) {
    int agoraT = temporadaEm(temporada);
    if (agoraT != audTempVista) {
      audTempVista = agoraT;
      if (audTempAberta != agoraT) audAberta = 0;
      ratSinc = 0;
    }
    if (!ratSinc) {
      int t = audTemp();
      if (t >= 0) { ratTemp = t; ratSinc = 1; }
    }
  }
  musPedir();   // idempotent and cheap: a request only goes out the first time
  // On the film, the Colecao | Frases row appears as the page scrolls up to it: the query goes out when the focus reaches "Mais como este" or below.
  if (nivel >= 1 && (foco.fileira == SEC_FRASES ||
      (!ehSerie() && (foco.fileira == SEC_RELACIONADOS || foco.fileira == SEC_COLECAO ||
                      foco.fileira == SEC_DETALHES || foco.fileira == SEC_ESTUDIOS)))) {
    const CatItem *ci = cat_item(idx);
    if (ci && ci->imdb[0]) { seriefrases_abrir(ci->imdb); frasesAberta = 1; }
  }

  // AFTER sincronizarColunas, not before: the stacking asks secaoN who has content, and secaoN looks at data that arrives from the network. Recalculating with the
  // previous frame's count would leave the layout one frame behind, visible as a jolt when the cast or the trailers arrive.
  recalcularLayout();
  // Casa (2026-12-15): the first frames of an opening can be slow (the page builds, the 1920 art is uploaded):
  // one 100 ms frame moved the spring most of the way, and on the Mi Box the page appeared already big instead
  // of growing out of the card. The opening counts at most a 30 fps frame per frame.
  t  = anim_mola(t,  saindo ? 0.0f : 1.0f, (!saindo && t < 0.98f) ? fminf(dt, 1.0f / 30.0f) : dt, NV_MOLA_TELA);
  // Its own stiffness: the web takes 0.8s to fade out the backdrop (cubic-bezier .4,0,.2,1), and the NV_MOLA_TELA spring settles in ~330ms.
  // The series seasons and episodes live on the FIRST screen (Glass UI): with the focus on them the page does not scroll and the art does not fade.
  // The RETURN to the top (from Notas, Elenco...) relights the art at double the speed: while the page and the full art cross over, the TV paints almost five
  // screens per frame and drops to 40 FPS (measured on the TCL, 05/10). The way there keeps the web's timing.
  { float alvoPg = nivel >= 1 ? 1.0f : 0.0f;
#ifdef NV_TOUCH_UI
    if (toquerol_livre(&toqueDetalhe)) alvoPg = scrollY > 1.0f ? 1.0f : 0.0f;
#endif
    pgAlvo = alvoPg;
    pg = anim_mola(pg, alvoPg, dt, alvoPg < pg ? NV_MOLA_PAGINA * 2.0f : NV_MOLA_PAGINA); }
  if (carro) {
    int k;
    carOff = anim_mola2(&carVel, carOff, (float)carPos, dt, CAR_MOLA);
    cartao = anim_mola2(&cartaoVel, cartao, (nivel >= 1 || carCheia) ? 0.0f : 1.0f, dt, CAR_MOLA_PAG);
    carTxt = anim_mola2(&carTxtVel, carTxt, (nivel >= 1 || carCheia) ? 0.0f : 1.0f, dt, CAR_MOLA_PAG);
    if (ajustes_animacoes_reduzidas()) { carTxt = (nivel >= 1 || carCheia) ? 0.0f : 1.0f; carTxtVel = 0.0f; }
    // Builds the new title's page while the strip is arriving: its text comes in while the card settles, not afterwards.
    if (carAplicado != carPos && fabsf(carOff - (float)carPos) < 0.25f && !saindo)
      carAplicar();
    // NEIGHBOUR ART PRELOADED: two on each side, so the next step already finds the photo in the strip. Only the title on the scene is URGENT: the neighbours used to be
    // urgent requests too, and the hero of whoever arrived queued in FIFO behind them (the arrival promotes it, and it jumps the queue).
    for (k = carPos - 2; k <= carPos + 2; k++) {
      const char *a = (k >= 0 && k < carN) ? arteDe(carIdx[k]) : NULL;
      if (a) (void)(k == carPos ? tex_obter_hero(a) : tex_obter_hero_quente(a));
    }
    if (carAplicado == carPos && !saindo && !carCheia) carPreBuscar();
    // BACK: the row receives the title on the scene, and the card shrinks to its poster, which the home draws again (detail_cobre_tela = 0 when leaving).
    if (saindo) {
      HomeItem hi;
      if (!carFocou) { home_focar_titulo(carIdx[carPos]); carFocou = 1; carEsperaRect = 3; }
      else if (carEsperaRect > 0) carEsperaRect--;
      if (home_item_focado(&hi) && hi.rect.w > 8.0f && hi.rect.h > 8.0f) carOrigem = hi.rect;
    }
  }
  if (saindo && t < 0.02f) {
    // The TMDB thread may swap or clear the logo in the catalog while the detail shows logoFixo; on return, the hero read the new catalog (empty or FAILED) and fell back
    // to the written name. Restores the path that worked on opening.
    if (logoCatalogoFixo[0] && idxImdb[0]) {
      int i = cat_indice_por_imdb(idxImdb);
      if (i >= 0) {
        const CatItem *c = cat_item(i);
        int ruim = !c || !c->logo[0];
        if (!ruim) {
          const char *u = artehero_url_logo(c->logo);
          ruim = !u || tex_falhou(u);
        }
        if (ruim && c) {
          CatItem e = *c;
          snprintf(e.logo, sizeof e.logo, "%s", logoCatalogoFixo);
          cat_atualizar_item(i, &e);
        }
      }
    }
    aberto = 0; saindo = 0; t = 0.0f; carro = 0; trailer_fechar(); return;
  }

  // HELD OK ON A LIST UNTIL THE THRESHOLD: the poster menu, with the finger still on the button. okDesceEm is zeroed: the KEYUP goes to the menu, not to the page.
  if (!ctx_aberto() && ctxhold_passo(&holdLista, agora, 1) && menuNaLista()) {
    ctxhold_cancelar(&holdLista);
    okDesceEm = 0;
  }

  epSheen=revela_varre(&epVarre,nivel>=1 && foco.fileira==SEC_EPISODIOS ? foco.coluna : -1,agora);
  for (int r = 0; r < N_SECOES; r++)
    for (int c = 0; c < secaoN(r) && c < N_ITENS; c++) {
      float alvo = (nivel >= 1 && focus_indice(&foco, r, c)) ? 1.0f : 0.0f;
      animFoco[r][c] = anim_mola(animFoco[r][c], alvo, dt,
                                 alvo > animFoco[r][c] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
    }

  // --- HORIZONTAL scrolling of the focused row ---------------------------------
  // Two rules, both from the web source (`getHorizontalTrackScrollLeft`): the episode row PINS the focused card to the left margin; the others scroll only as much as
  // needed, with 24px of slack at the edges.
  { int r = foco.fileira;
    if (r >= 0 && r < N_SECOES && secaoN(r) > 0) {
      float x = xItem(r, foco.coluna) - ANC(NV_DETP_X);
      float w = larguraItem(r, foco.coluna);
      float vista = NV_TELA_W - ANC(NV_DETP_X) * 2;
      float alvo = scrollSec[r];
      if (r == SEC_EPISODIOS) alvo = x;
      else {
        // Focused pill: the row goes back to the start. The pills do not scroll with the cards (they sit on their own fixed line), so leaving a stale card scroll hanging would
        // hide the first card as soon as the focus went up to the selector.
        if (r == SEC_COMENTARIOS && foco.coluna < nPilulasCom()) alvo = 0.0f;
        // The two panel sections NEVER scroll horizontally: the column is a position INSIDE a fixed-width drawing, not an item that can leave the screen. Without this line the
        // general rule below pushed the whole section 24 px to the left as soon as the focus left column 0.
        else if (EH_AUD(r) || r == SEC_FRASES || r == SEC_NOTAS || r == SEC_NOTAS_EP ||
                 r == SEC_PROGTEMP) alvo = 0.0f;
        else if (foco.coluna == 0) alvo = 0.0f;
        else if (x + w > alvo + vista - 24.0f) alvo = x + w - vista + 24.0f;
        else if (x < alvo + 24.0f)             alvo = x - 24.0f;
      }
      if (alvo < 0.0f) alvo = 0.0f;
#ifdef NV_TOUCH_UI
      if (!toquerol_livre(&toqueSec[r]))
#endif
      scrollSec[r] = anim_mola2(&velSec[r], scrollSec[r], alvo, dt, NV_MOLA2_SCROLL);
    }
    // The episode row scrolls BEHIND the season tab even without focus: this gives the selector the visual response it lost when it stopped dragging the focus along.
    if (r != SEC_EPISODIOS && secaoN(SEC_EPISODIOS) > 0 &&
#ifdef NV_TOUCH_UI
        !toquerol_livre(&toqueSec[SEC_EPISODIOS]) &&
#endif
        epAncora < foco.nColunas[SEC_EPISODIOS]) {
      float ax = xItem(SEC_EPISODIOS, epAncora) - ANC(NV_DETP_X);
      if (ax < 0.0f) ax = 0.0f;
      scrollSec[SEC_EPISODIOS] = anim_mola2(&velSec[SEC_EPISODIOS],
                                            scrollSec[SEC_EPISODIOS], ax, dt,
                                            NV_MOLA2_SCROLL);
    } }

  // --- VERTICAL scrolling -----------------------------------------------------
  // The top of the focused group goes to 33% of the usable height (40% on the tabs). It is the web's rule, not a "scroll only as needed": checked on the four groups.
  // LATE NOTES (network) must not push what the focus is looking at: the section is born ABOVE almost everything, so everything below it moves down by the whole block.
  // If the focus is below, the scroll moves along (the focused row stays where it was on screen) instead of the spring dragging the page afterwards.
  // The SAME goes for the SEASON NUMBERS (series), which are born right below the Notes when the Trakt episode list arrives.
  { static const int BLOCOS[3] = { SEC_NOTAS, SEC_NUMEROS, SEC_PROGTEMP };
    int kb;
    for (kb = 0; kb < 3; kb++) {
      int sec = BLOCOS[kb];
      float bloco = secaoN(sec) > 0
          ? conteudoSec[sec] - topoSec[sec] + alturaSecao(sec) + NV_DETF_SEC_GAP
          : 0.0f;
      if (blocoAnt[kb] >= 0.0f && bloco != blocoAnt[kb] && nivel >= 1) {
        const int *ordem = ordemSecoes();
        int o, depois = 0, visto = 0;
        for (o = 0; o < N_ORDEM; o++) {
          if (ordem[o] == sec) visto = 1;
          else if (ordem[o] == foco.fileira) { depois = visto; break; }
        }
        if (depois
#ifdef NV_TOUCH_UI
            && !toquerol_livre(&toqueDetalhe)
#endif
           ) scrollY += bloco - blocoAnt[kb];
      }
      blocoAnt[kb] = bloco;
    } }
  float alvoY = 0.0f;
  if (nivel >= 1 && foco.fileira >= 0 && foco.fileira < N_SECOES) {
    // Aims at the top of the CONTENT (the track), not at the group's: the section header stays above and comes into the screen along with it, for free. This is what
    // focusInList does on the web: `target.closest(".movie-cast-track, ...")`.
    float maxY = docFim - NV_TELA_H;
    alvoY = conteudoSec[foco.fileira] - NV_TELA_H * alvoSec[foco.fileira];
    // THE PHRASES ARE ONE TALL LIST INSIDE A SINGLE ROW, and this page's scrolling only knows how to aim at the TOP of the focused row. With six quotes the panel passes
    // the height of the screen, and the last ones would sit below the fold, chosen by the D-pad and invisible: the same defect that forced the audience into three rows,
    // which cannot be solved the same way here because the quotes are one list, not three named blocks.
    //
    // So the row PANS: the target slides from the top to the end of the panel as the choice goes down. It is proportional, not per quote, because the height of each one
    // depends on how many lines the speech took, and the only number the module returns is the TOTAL.
    if (foco.fileira == SEC_FRASES && seriefrases_n() > 1) {
      float sobra = frasesAlt - NV_TELA_H * 0.62f;
      if (sobra > 0.0f)
        alvoY += sobra * (float)seriefrases_selecionado()
                       / (float)(seriefrases_n() - 1);
    }
    if (alvoY > maxY) alvoY = maxY;
    if (alvoY < 0.0f) alvoY = 0.0f;
  }
#ifdef NV_TOUCH_UI
  if (toquerol_livre(&toqueDetalhe)) { scrollY = toquerol_clamp(scrollY, 0, fmaxf(0, docFim - NV_TELA_H)); velY = 0; }
  else
#endif
  scrollY = anim_mola2(&velY, scrollY, alvoY, dt, NV_MOLA2_SCROLL);
}

// ---------------------------------------------------------------------------
// HERO
// ---------------------------------------------------------------------------
// Nothing here is an overlay on a card: the screen is full-bleed, the column starts at x=72, and the stack is anchored at the BASE (`.detail-hero-section` is a flex column
// with `justify-content: flex-end`). Stacking from the top down makes the whole block rise and fall with the size of the synopsis; on the web it is pinned to the base
// and only the top moves.






// FOCUS COLOUR of the hero buttons: the highlight colour of Settings, and the ink of the text/glyph on top of it: dark on a light highlight, white on a dark
// highlight (Rec.709 luminance, the same step as the comment pills). The owner (20/09/2026): "nenhum botao ta ficando com a cor do accent; o texto tem que ser
// branco ou preto dependendo da cor" (no button is taking the accent colour; the text has to be white or black depending on the colour). The buttons were
// hard-coded to #f5f5f5/#111, and the layout.h rule (focus = fill in the highlight colour) did not reach here.
static float tintaBotao;   // ink of the primary label, decided together with the background
static float focoAcento(float *r, float *g, float *b) {
  return ajustes_acento_tinta(r, g, b);
}

// DIFFUSE GLOW BEHIND THE FOCUSED BUTTON: the light of the side-menu pill (21/09/2026): GFX_SOMBRA in the highlight colour with 0.9x the margin height and alpha
// 0.35. Only the focused button has it, so it is one smear per screen; for Play it is about 0.07 of the screen in fill, far from changing the page's cost.
static void luzFoco(GfxRect r, float a) {
  // The glow of the button table (botoes.h), so that it is the SAME as the poster menu and the cards: Play has no glow of its own.
  botao_luz(r, 1.0f, a);
}

// PROGRESS ON THE RESUME BUTTON, in the style of the Apple TV app (owner, 12/10/2026): a triangle, a short track with how much has been watched and the time left.
// -1 = button without a track. Applies only to the primary, drawn around it.
static int primarioPct = -1;
// Casa (2026-12-18): Opera only, the time left drawn at the right end of the white bar ("16min rimanenti"), so the
// label on the left keeps its verb ("Riprendi S1E6") instead of the bare "S1E6 · 16min". Empty = nothing on the right.
static char primarioDir[48];
// Casa (2026-12-18): outside Opera, the two forms the resume label can take ("Retomar T2E3" before the runtime is
// known, "T2E3 · 2 h 59 min" after): the button keeps the width of the wider one, so it does not change size, and
// push the buttons beside it, when the episode's runtime arrives a moment after the page.
static char primarioRef[2][64];
#define NV_OPERA_DET_PADX   36.0f
#define NV_OPERA_DET_GAPI   20.0f
// Casa (2026-12-18): Opera, the width kept for the time left on Resume (the widest form, "2h 59min"), set by
// larguraPrimario: the group is centred on it, so the label does not move when the runtime arrives late.
static float primarioDirW;
#define NV_DETW2_TRILHO_W 56.0f
#define NV_DETW2_TRILHO_H  5.0f

// "142 min", "2h 22min", "1 h 53 min" -> minutes; 0 when it cannot be read.
static int minutosDe(const char *s) {
  int total = 0, v;
  if (!s) return 0;
  while (*s) {
    if (*s < '0' || *s > '9') { s++; continue; }
    v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    while (*s == ' ') s++;
    total += (*s == 'h' || *s == 'H') ? v * 60 : v;
  }
  return total;
}

static void desenhaBarraHold(GfxRect r, Uint32 agora, float a, int dentro) {
  if (!okDesceEm || ctx_aberto() || a <= 0.01f || agora <= okDesceEm) return;
  Uint32 dur = agora - okDesceEm;
  if (dur < 150u) return;
  float p = (float)(dur - 150u) / (float)(NV_HOLD_MS - 150);
  if (p > 1.0f) p = 1.0f;
  float pad = dentro ? 16.0f : 12.0f;
  float bx = r.x + pad, bw = r.w - pad * 2.0f;
  if (bw < 24.0f) return;
  GfxRect trilho = { bx, dentro ? r.y + r.h - 12.0f : r.y + r.h + 8.0f, bw, 4.0f };
  if (ajustes_vidro()) gfx_vidro_chip(trilho, 0.5f, 0.92f, a);
  else gfx_cor(trilho, 0.5f, 0.18f, 0.19f, 0.22f, 0.92f * a);
  gfx_cor((GfxRect){ bx, trilho.y, bw * p, trilho.h }, 0.5f, 0.92f, 0.93f, 0.96f, a);
  txt_desenhar_alpha(txt_linha(TXT_MINI, i18n(p >= 1.0f ? "Solte para abrir opções" : "Segure para opções"), 225, 228, 235, 255),
                     bx, dentro ? r.y + r.h - 38.0f : trilho.y + 8.0f, 0.92f * a);
}

static void desenhaBotao(GfxRect r, const char *rot, int icone, int focado, float a) {
  if (sobMenu && ajustes_home_nuviofy()) focado = 0;   // Casa (2026-12-13): the bar over the page has the focus, one lit thing at a time (an OK meant for "Resume" went to "Home")
  // FOCUS AND SIZE, NOT A RING.
  //
  // There used to be two stacked focus marks, and both failed on the primary button: first a gfx_cor 8px bigger, which FILLS rather than outlines, and right
  // after it the GFX_ANEL. On a button that is already white, the filled pill merges with it, and the result is a white button 8px bigger, which does not read as
  // "selected" but as "the button changed shape". That was the defect reported.
  //
  // The device resolves it by scale: the focused item grows around a fixed centre (the factors are in NV_DETW2_FOCO_*), and there is no ring in any capture. On the
  // circle, the scale comes along with the colour inversion that already existed.
  int circular = (rot == NULL);
  // Casa (2026-12-18): Opera's bar does not grow on focus (owner, Mi Box: Resume looked "shifted left" and too long; growing
  // around its centre pushed its left edge out of the text column). Its focus is the colour, as "Play from start".
  const int barraOpera = !circular && ajustes_home_opera() && !detalheRetrato();
  if (focado && !barraOpera) {
    float sx = circular ? NV_DETW2_FOCO_SY : NV_DETW2_FOCO_SX;
    float sy = NV_DETW2_FOCO_SY;
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    r.w *= sx; r.h *= sy;
    r.x = cx - r.w * 0.5f; r.y = cy - r.h * 0.5f;
    // Casa (2026-12-18): Opera's bar has 8 px corners; a pill ring around it left the bar's corners poking out
    // of the ring (Mi Box photo of The Diplomat, 02:36).
    // Casa (2026-12-19): with glass the white glass plate is the focus, as in the approved preview: no second ring around it.
    if (!ajustes_vidro())
    foco_anel(r, (!circular && ajustes_home_opera() && !detalheRetrato() && !ajustes_vidro()) ? 8.0f / r.h : NV_RAIO_PILL, 1.0f, a);   // only with "Foco no cartaz" on
  }
  if (circular) {
    float ic;
    // THE SKIN IS THE TABLE'S (botoes.h, 21/09/2026): resting 0.14/0.15/0.17 and not #222, focus = highlight + ink + glow. The size (scale on focus) and the glyph still
    // come from here.
    if (ajustes_vidro()) {
      // Vidro: o mesmo disco de botao_disco (branco cheio em foco, glifo escuro).
      gfx_vidro_sombra(r, NV_RAIO_PILL, a);   // Casa (2026-12-19): Liquid Glass UI drop shadow under the button (gfx_vidro_sombra).
      gfx_vidro_painel(r, NV_RAIO_PILL, 0.55f, a);
      gfx_vidro_botao_foco(r, NV_RAIO_PILL, focado ? 1.0f : 0.0f, a);   // Casa (2026-12-18): the lens with its halo
      ic = focado ? (float)gfx_vidro_tinta(1.0f) / 255.0f : 1.0f;
    } else
    if (focado) { float fr, fg, fb; ic = focoAcento(&fr, &fg, &fb);
                  luzFoco(r, a);
                  gfx_cor(r, NV_RAIO_PILL, fr, fg, fb, a); }
    else { ic = 1.0f; gfx_cor(r, NV_RAIO_PILL, 0.14f, 0.15f, 0.17f, a); }
    // The three glyphs of the web: library (+), watched (eye) and trailer (YouTube badge). They are SVG there and do not exist in the embedded family, so they come from
    // the shader: see GFX_OLHO and GFX_FONTES. Before, they were "+" and two "...", which did not say what the buttons did.
    int cont = gfx_vidro_conteudo_ini(r);   // Casa (2026-12-19): the glyph/label scales with the focused glass (Liquid Glass UI host scale, gfx_vidro_conteudo_ini).
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    // REAL ICONS, from art/icones (SVG of the web app, rasterized). Before, each glyph was drawn by hand in the shader (a "+" of two rectangles, an eye of two discs,
    // three bars) and each one was an approximation of the original. Now it is the file, and the colour comes from here through GFX_MARCA.
    //
    // Glyph/circle proportion MEASURED on the device: the "+" measures 32 inside the 96 circle at rest and 36 inside the 110 focused one, 0.333 in both. It was 0.45,
    // from a loose capture, and the glyph nearly touched the edge. It comes out of `r` (already scaled), so that the icon grows along with the button.
    float g = r.w * NV_DETW2_CIRC_GLIFO;
    GfxRect ig = { cx - g * 0.5f, cy - g * 0.5f, g, g };
    if (icone == 1) {
      // The list button swaps the + for a check mark when the title is already saved; the eye stays reserved for the separate watched control right next to it.
      // Match the effective Library source used by the save action.
      gfx_icone(ig, biblioteca_na_lista(idx) ? "check" : "mais", ic, ic, ic, a);
    } else if (icone == 2) {
      // WATCHED: open eye when it has been seen, crossed-out eye when not. Before, the icon was always the same and said no state at all: it was just decoration that the
      // owner could not read ("avisar o que foi visto").
      // THE STATE IS cat_visto's (#212), the same as the poster badge: before, it was only `progresso >= 90`, and a film watched on another device (or marked from the poster
      // menu, which zeroes the progress) kept the crossed-out eye.
      gfx_icone(ig, cat_visto(cat_item(idx)) ? "visto" : "naovisto", ic, ic, ic, a);
    } else if (icone == ACAO_MAIS) {
      // Lucide ELLIPSIS: the "there is more here" of any interface.
      gfx_icone(ig, "aj_ellipsis", ic, ic, ic, a);
    } else if (icone == ACAO_REACAO) {
      // Casa (2026-12-15): item 50, the rating circle says its STATE with the same marks as the card (reacao.c): an outline thumbs
      // up while unrated, then thumbs down (note 1-5), thumbs up (6-8) or the two overlapping thumbs of "Loved it" (9-10). Same
      // glyph box as the other circles, so the row keeps its measures whatever the state.
      const CatItem *ciR = cat_item(idx);
      int nota = ciR ? reacao_nota(ciR->imdb) : 0;
      if (nota >= 9) {
        float g2 = g * 0.86f;
        gfx_icone((GfxRect){ cx - g2 * 0.80f, cy - g2 * 0.62f, g2, g2 }, "pl_thumbs-up", ic, ic, ic, a * 0.55f);
        gfx_icone((GfxRect){ cx - g2 * 0.22f, cy - g2 * 0.38f, g2, g2 }, "pl_thumbs-up", ic, ic, ic, a);
      } else {
        gfx_icone(ig, nota > 0 && nota < 6 ? "pl_thumbs-down" : "pl_thumbs-up", ic, ic, ic,
                  nota > 0 ? a : a * 0.92f);
      }
    } else {
      gfx_icone(ig, "fontes", ic, ic, ic, a);
    }
    gfx_vidro_conteudo_fim(cont);
    return;
  }
  // Primary: white with black text in BOTH states. Checked on the two device captures: the core measures (255,255,255) focused and at rest, and what changes between them is
  // only the size (321x94 -> 357.6x107.8), already applied to `r` up above.
  // CLEAN WHITE PILL. Here the WHOLE button was the progress bar: the part still to be watched got a 30% black veil, cut at the point of progress. The intention was good and
  // the cut was right, but the result read as a DISABLED BUTTON: a white pill with two thirds dimmed looks like an inactive control, not "16% assistido". That is what the owner
  // saw: "esse retomar ta muito feio, nem parece o mesmo app" (this resume is very ugly, it does not even look like the same app).
  //
  // The reference does not do this: the button is clean white, and the progress lives on the TEXT LINE right above it, which this file already draws ("Retomada disponivel  16%  Episodio T2E1").
  // The veil was redundant as well as ugly: it said with ink what the line already says in words.
  // At rest, white with black ink (the reference); on FOCUS, the highlight colour with the ink that contrasts with it (focoAcento).
  // THE SKIN IS THE TABLE'S (botoes.h, 21/09/2026): the primary at rest is the surface 0.14/0.15/0.17 with text 235, and not the white pill of the web reference. White at rest and
  // white on focus (default theme) were the same button at two sizes, and Play competed with the focused button.
  { float tinta = 235.0f / 255.0f, fr = 0.14f, fg = 0.15f, fb = 0.17f;
    if (ajustes_home_opera() && !detalheRetrato()) {
      // Casa (2026-12-18): Opera: 8 px corners. White with dark ink only when focused; at rest the dark glass bar of
      // "Play from start" (owner: a white slab at rest competed with the focused button and looked out of place).
      if (ajustes_vidro()) {
        // Casa (2026-12-19): with glass on, Opera's bar is the Liquid Glass pill of the approved preview (owner on the
        // Mi Box: "I don't see the new liquid glass"; these two bars were still the flat dark slabs). Same width, same
        // label layout: only the surface changes. Lighter accent glass at rest, the solid white pill on focus.
        gfx_vidro_sombra(r, NV_RAIO_PILL, a);   // Casa (2026-12-19): Liquid Glass UI drop shadow under the button (gfx_vidro_sombra).
        gfx_vidro_painel_acento(r, NV_RAIO_PILL, 0.55f, a);
        gfx_vidro_botao_foco(r, NV_RAIO_PILL, focado ? 1.0f : 0.0f, a);
        tinta = focado ? (float)gfx_vidro_tinta(1.0f) / 255.0f : tinta;
      } else
      if (focado) { gfx_cor(r, 8.0f / r.h, 1.0f, 1.0f, 1.0f, a); tinta = 17.0f / 255.0f; }
      else {
        gfx_cor(r, 8.0f / r.h, 0.10f, 0.11f, 0.13f, 0.72f * a);
        gfx_anel(r, 8.0f / r.h, 1.5f, 1.0f, 1.0f, 1.0f, 0.30f * a);
      }
    } else
    if (ajustes_vidro()) {
      // Play: glass with a wash and a highlight ring at rest; on focus, the full pill in the highlight colour (white in the default theme).
      gfx_vidro_sombra(r, NV_RAIO_PILL, a);   // Casa (2026-12-19): Liquid Glass UI drop shadow under the button (gfx_vidro_sombra).
      gfx_vidro_painel_acento(r, NV_RAIO_PILL, 0.55f, a);
      gfx_vidro_botao_foco(r, NV_RAIO_PILL, focado ? 1.0f : 0.0f, a);   // Casa (2026-12-18): the lens with its halo
      tinta = focado ? (float)gfx_vidro_tinta(1.0f) / 255.0f : tinta;
    } else {
    if (focado) { tinta = focoAcento(&fr, &fg, &fb); luzFoco(r, a); }
    gfx_cor(r, NV_RAIO_PILL, fr, fg, fb, a); }
    tintaBotao = tinta; }

  int cont = gfx_vidro_conteudo_ini(r);   // Casa (2026-12-19): the glyph/label scales with the focused glass (Liquid Glass UI host scale, gfx_vidro_conteudo_ini).
  // Triangle 28x30 and a gap of 21 up to the label's ink, measured on the device (x=150..177, and the label at 200, inside the pill 96..417).
  //
  // The icon+label group is CENTRED in the pill instead of anchored on the left padding: when focused, the pill grows and the label does not. SDL_ttf rasterizes at a fixed body size,
  // and there is no 28pt style in the text table of text.c, which is another agent's file. Anchored on the left, the text would be visibly off-centre in the focused state;
  // centred, the slack is the same on both sides.
  if (ajustes_home_opera() && !detalheRetrato()) {
    // Casa (2026-12-18): Opera. Triangle, label and time left are ONE group, centred in a bar that is only as wide as
    // they need (larguraPrimario), with the progress as a 4 px line inside the bar's bottom, inset like the text. The
    // label sat 40 px from the left of a 620 px bar with the time pushed to the far right, and the owner saw the text
    // "decentrato". The time left keeps a reserved width (primarioDirW), so the label does not shift when it arrives.
    // The focus grows the bar around its centre but the text keeps its raster size: the group is laid out on the
    // resting bar, so nothing slides on a focus change.
    float wRep = r.w;   // the Opera bar no longer grows on focus (top of desenhaBotao)
    float x0 = r.x + (r.w - wRep) * 0.5f;
    float iw = NV_DETW2_BTN_ICONE_W, ih = NV_DETW2_BTN_ICONE_H;
    int c = (int)(tintaBotao * 255.0f + 0.5f);
    TxtLinha d = primarioDir[0] ? txt_linha(TXT_DET_BOTAO, primarioDir, focado ? 96 : 170, focado ? 96 : 172, focado ? 100 : 178, 255) : (TxtLinha){0};
    float dirW = primarioDir[0] || primarioDirW > 0.0f ? fmaxf(d.w, primarioDirW) + NV_OPERA_DET_GAPI : 0.0f;
    TxtLinha l = txt_linha_corta(TXT_DET_BOTAO, rot, c, c, c, 255,
                                 fmaxf(40.0f, wRep - NV_OPERA_DET_PADX * 2 - iw - NV_OPERA_DET_GAPI - dirW + 4.0f));   // +4: rounding must not cut it
    float grupo = iw + NV_OPERA_DET_GAPI + l.w + dirW;
    float x = x0 + (wRep - grupo) * 0.5f;
    GfxRect tri = { x, r.y + (r.h - ih) * 0.5f, iw, ih };
    gfx_rect(tri, 0, GFX_PLAY, 0, 0, 0, 0.0f, tintaBotao, tintaBotao, tintaBotao, a);
    txt_desenhar_alpha(l, x + iw + NV_OPERA_DET_GAPI, r.y + (r.h - l.h) * 0.5f, a);
    if (primarioDir[0]) txt_desenhar_alpha(d, x + iw + NV_OPERA_DET_GAPI + l.w + NV_OPERA_DET_GAPI, r.y + (r.h - d.h) * 0.5f, a);
    if (primarioPct >= 0) {
      float th = 4.0f, in = NV_OPERA_DET_PADX * (r.w / wRep);
      GfxRect t = { r.x + in, r.y + r.h - 9.0f - th, r.w - in * 2, th };
      gfx_cor(t, 0.5f, tintaBotao, tintaBotao, tintaBotao, 0.15f * a);
      t.w *= (float)primarioPct / 100.0f;
      if (t.w < th) t.w = th;
      gfx_cor(t, 0.5f, tintaBotao, tintaBotao, tintaBotao, 0.85f * a);
    }
    gfx_vidro_conteudo_fim(cont);
    return;
  }
  { float s = r.h / NV_DETW2_BTN_H;
    float iw = NV_DETW2_BTN_ICONE_W * s, ih = NV_DETW2_BTN_ICONE_H * s;
    int c = (int)(tintaBotao * 255.0f + 0.5f);
    TxtLinha l = detalheRetrato() ?
      txt_linha_corta(TXT_DET_BOTAO, rot, c, c, c, 255,
                      r.w - NV_DETW2_BTN_PADX * 2 - iw - NV_DETW2_BTN_GAPI * s) :
      txt_linha(TXT_DET_BOTAO, rot, c, c, c, 255);
    float tw = primarioPct >= 0 ? NV_DETW2_TRILHO_W * s + NV_DETW2_BTN_GAPI * s : 0.0f;
    float grupo = iw + NV_DETW2_BTN_GAPI * s + tw + l.w;
    float x = r.x + (r.w - grupo) * 0.5f;
    GfxRect tri = { x, r.y + (r.h - ih) * 0.5f, iw, ih };
    gfx_rect(tri, 0, GFX_PLAY, 0, 0, 0, 0.0f, tintaBotao, tintaBotao, tintaBotao, a);
    if (primarioPct >= 0) {
      float th = NV_DETW2_TRILHO_H * s;
      GfxRect t = { x + iw + NV_DETW2_BTN_GAPI * s, r.y + (r.h - th) * 0.5f,
                    NV_DETW2_TRILHO_W * s, th };
      gfx_cor(t, 0.5f, tintaBotao, tintaBotao, tintaBotao, 0.30f * a);
      t.w *= (float)primarioPct / 100.0f;
      if (t.w < th) t.w = th;
      gfx_cor(t, 0.5f, tintaBotao, tintaBotao, tintaBotao, a);
    }
    txt_desenhar_alpha(l, x + iw + NV_DETW2_BTN_GAPI * s + tw,
                       r.y + (r.h - l.h) * 0.5f, a); }
  gfx_vidro_conteudo_fim(cont);
}

// Secondary button: 345x96, radius 64, background #222 and white text; focused, background #f5f5f5 and text #111, with the same 4px ring. It has no icon: on the web it is only the
// label, and so its width comes from `text + 2 x 34` and not from the primary's calculation.
static void desenhaSecundario(GfxRect r, const char *rot, int focado, float a) {
  if (sobMenu && ajustes_home_nuviofy()) focado = 0;   // Casa (2026-12-13): see desenhaBotao
  // THE SECONDARY SKIN FROM THE TABLE (botoes.h): outline of 1.5 px at 22% at rest, highlight + ink + glow on focus. The width and height remain the measures of this screen.
  if (ajustes_home_opera() && !detalheRetrato()) {
    // Casa (2026-12-18): Opera: the same 8 px corners and height as Resume. At rest a dark glass bar with a thin light
    // outline (bare text had no shape and did not read as a button: owner, Mi Box); focused, Resume's white with dark ink.
    const int c = focado ? 17 : 235;
    TxtLinha l = txt_linha(TXT_DET_BOTAO, rot, c, c, c, 255);
    if (ajustes_vidro()) {
      // Casa (2026-12-19): glass pill, as Resume above (approved Liquid Glass preview).
      const int cv = gfx_vidro_tinta(focado ? 1.0f : 0.0f);
      l = txt_linha(TXT_DET_BOTAO, rot, cv, cv, cv, 255);
      gfx_vidro_sombra(r, NV_RAIO_PILL, a);   // Casa (2026-12-19): Liquid Glass UI drop shadow under the button (gfx_vidro_sombra).
      gfx_vidro_painel(r, NV_RAIO_PILL, 0.55f, a);
      gfx_vidro_botao_foco(r, NV_RAIO_PILL, focado ? 1.0f : 0.0f, a);
    } else
    if (focado) gfx_cor(r, 8.0f / r.h, 1.0f, 1.0f, 1.0f, a);
    else {
      gfx_cor(r, 8.0f / r.h, 0.10f, 0.11f, 0.13f, 0.72f * a);
      gfx_anel(r, 8.0f / r.h, 1.5f, 1.0f, 1.0f, 1.0f, 0.30f * a);
    }
    { int cont = gfx_vidro_conteudo_ini(r);   // Casa (2026-12-19): the glyph/label scales with the focused glass (Liquid Glass UI host scale, gfx_vidro_conteudo_ini).
      txt_desenhar_alpha(l, r.x + (r.w - l.w) * .5f, r.y + (r.h - l.h) * .5f, a);
      gfx_vidro_conteudo_fim(cont); }
    return;
  }
  if (focado && !ajustes_vidro()) foco_anel(r, NV_RAIO_PILL, 1.0f, a);   // Casa (2026-12-19): no extra ring on glass
  if (detalheRetrato()) {
    botao_pilula(r, "", NULL, focado ? 1.0f : 0.0f, 0, 0, a);
    int c = focado ? (int)(ajustes_acento_tinta(NULL, NULL, NULL) * 255.0f) : 235;
    if (ajustes_vidro()) c = gfx_vidro_tinta(focado ? 1.0f : 0.0f);
    TxtLinha l = txt_linha_corta(TXT_DET_BOTAO, rot, c, c, c, 255, r.w - NV_DETW_BTN2_PADX * 2);
    txt_desenhar_alpha(l, r.x + (r.w - l.w) * .5f, r.y + (r.h - l.h) * .5f, a);
  } else botao_pilula(r, rot, NULL, focado ? 1.0f : 0.0f, 0, 0, a);
}

// Width of the primary button: padding 54 + icon 28 + gap 21 + text. The calculation is the device's and closes on the measure: with "Assistir T1:E1" (ink 162) it gives 319
// against the 321 read from the capture. A larger label grows the pill instead of overflowing beneath the text.
static float larguraPrimario(const char *rot) {
  TxtLinha l = txt_linha(TXT_DET_BOTAO, rot, 0, 0, 0, 255);
  float lw = l.w;
  if (primarioPct >= 0)
    for (int k = 0; k < 2; k++)
      if (primarioRef[k][0]) lw = fmaxf(lw, (float)txt_largura(TXT_DET_BOTAO, primarioRef[k]));
  float w = NV_DETW2_BTN_PADX * 2 + NV_DETW2_BTN_ICONE_W + NV_DETW2_BTN_GAPI + lw;
  if (primarioPct >= 0) w += NV_DETW2_TRILHO_W + NV_DETW2_BTN_GAPI;
  primarioDirW = 0.0f;
  if (ajustes_home_opera() && !detalheRetrato()) {
    // Casa (2026-12-18): Opera, as wide as its content (it was at least 620 px, a huge white slab with the text lost in
    // it: owner, Mi Box). The time left comes with the episode's runtime, often a moment after the page opens: with
    // progress the room for the longest form is kept from the start, so the bar never widens under the eye.
    TxtLinha d = primarioDir[0] ? txt_linha(TXT_DET_BOTAO, primarioDir, 0, 0, 0, 255) : (TxtLinha){0};
    float dw = primarioDir[0] ? d.w : 0.0f;
    // (No room reserved for "2h 59min" any more: the owner found the bar too long. It may widen once when the runtime arrives.)
    primarioDirW = dw;
    w = NV_OPERA_DET_PADX * 2 + NV_DETW2_BTN_ICONE_W + NV_OPERA_DET_GAPI + l.w +
        (dw > 0.0f ? NV_OPERA_DET_GAPI + dw : 0.0f);
    w = fminf(w, 900.0f);
  }
  return detalheRetrato() ? fminf(w, (larguraTextoHero() - NV_DETW2_BTN_GAP) * .5f) : w;
}
static float larguraSecundario(const char *rot) {
  TxtLinha l = txt_linha(TXT_DET_BOTAO, rot, 255, 255, 255, 255);
  float w = NV_DETW_BTN2_PADX * 2 + l.w;
  if (ajustes_home_opera() && !detalheRetrato()) w = NV_OPERA_DET_PADX * 2 + l.w;   // Casa (2026-12-18): Resume's padding
  return detalheRetrato() ? fminf(w, (larguraTextoHero() - NV_DETW2_BTN_GAP) * .5f) : w;
}

// THE REMINDER BUTTON: only the clock, and green when armed.
//
// It was a pill with the alarm clock and the label "Lembrar-me" / "Lembrete ativo". The owner looked at the capture and asked for the opposite: "aqui ser so o relogio e quando
// tiver ativo ele ficar um verdinho bonito" (here it should be just the clock, and when it is active it turns a nice green). So it became a CIRCLE of the same diameter as its
// neighbours (96, NV_DETW2_CIRC): the action row has one grammar, and a button with its own shape there reads as a piece from another app.
//
// THREE SURFACE STATES, and none of them depends on colour alone:
//   off, at rest    circle #222 and light clock, still, without waves
//   ON, at rest     circle EMERALD and dark clock, shaking, with the sound waves beside it
//   focused         filled light circle and dark clock, the same rule as the other circles (see desenhaBotao: the device marks focus by SCALE plus colour inversion, not by a ring)
// Whoever does not tell green from grey reads the state from the WAVES and the shake, which only exist with the reminder on. On a TV three metres away this redundancy is not a formality:
// green and grey have almost the same luminance for someone who sees little colour, and then the only difference left is the shape.
//
// THE GREEN IS THE EMERALD #66bb6a OF THE ACCENT PALETTE, not a new green: the same rule the Social badge already follows. See agendaui_cor_lembrete: on the light surface of the focus
// it comes in darkened, because at full strength it would give 2.2:1 and vanish.
//
// THE NAME OF THE BUTTON. This app has no screen-reader channel (there is no TTS, no voice guidance), and ALL of its circles (more, watched, sources, recommend) are mute: that is
// what was found looking for "como os outros icones se nomeiam" (how the other icons are named). Instead of repeating that, the name comes out on the STATE LINE right above the row,
// which, with the button focused, starts to say the name and the state. It is the only place with measured space: the hero grid comes from the device, and a caption under the circle
// would touch the support line at 4px.
// THE GLYPH USES THE ROW'S MEASURE, 0.333, and no longer its own 0.42.
//
// The 0.42 existed because the old alarm clock, outline only, looked smaller than the full "+" beside it. The count showed the compensation was going the wrong way: with the old icon
// (4762 px of ink in the 128 file, against 2923 for the cloud and 3582 for the plane), 0.42 put 472 px2 of ink inside the 96 circle, against 182 for the cloud and 223 for the plane.
// The button was not small, it was shouting. With the new drawing (4054 px, see lembrete.svg), the same 0.333 as the neighbours gives 253 px2, within their range, which runs from
// 118 ("+") to 316 (eye). One number fewer, and what remains is what the row already used.
static void desenhaLembrete(GfxRect r, int ligado, int focado, float a) {
  if (sobMenu && ajustes_home_nuviofy()) focado = 0;   // Casa (2026-12-13): see desenhaBotao
  float cr, cg, cb, g;
  int claro = focado || ligado;
  if (focado) {
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    r.w *= NV_DETW2_FOCO_SY; r.h *= NV_DETW2_FOCO_SY;
    r.x = cx - r.w * 0.5f; r.y = cy - r.h * 0.5f;
  }
  // Casa (2026-12-18): Liquid Glass, like the neighbouring round buttons (botao_disco): the glass disc, the lens at
  // focus, the quiet selected step when armed. The surface stays dark, so the armed glyph takes the full green and
  // the idle one the light ink.
  if (ajustes_vidro()) {
    gfx_vidro_sombra(r, NV_RAIO_PILL, a);   // Casa (2026-12-19): Liquid Glass UI drop shadow under the button (gfx_vidro_sombra).
    gfx_vidro_painel(r, NV_RAIO_PILL, 0.55f, a);
    if (focado) gfx_vidro_botao_foco(r, NV_RAIO_PILL, 1.0f, a);
    else if (ligado) gfx_vidro_botao_sel(r, NV_RAIO_PILL, 1.0f, a);
    // Casa (2026-12-19): the focus is the solid pill again (gfx_vidro_botao_foco): its glyph takes the contrast
    // ink, and an armed reminder the darkened green that reads on a light surface.
    claro = focado && gfx_vidro_tinta(1.0f) < 128;
    if (ligado) agendaui_cor_lembrete(ligado, claro, &cr, &cg, &cb);
    else cr = cg = cb = focado ? (float)gfx_vidro_tinta(1.0f) / 255.0f : 1.0f;
    goto glifo;
  }
  if (focado) {
    // Highlight colour, like the neighbours. `claro` now says whether the SURFACE is light: that is what agendaui_cor_lembrete uses to choose the darkened green or the full one. With no
    // reminder armed, the glyph is the contrast ink.
    float fr, fg, fb, t = focoAcento(&fr, &fg, &fb);
    luzFoco(r, a);
    gfx_cor(r, NV_RAIO_PILL, fr, fg, fb, a);
    claro = t < 0.5f;
    // Glyph in the ink that contrasts with the highlight, armed or not: the state goes by the waves and the shake, not by colour.
    cr = cg = cb = t; goto glifo;
  } else if (ligado) {
    // ARMED WITHOUT FOCUS: a FULL disc in the highlight colour, no outline, glyph in the contrast ink: the same as focus, but at the resting size. The thin white ring that was here once
    // "ficou feio" (looked ugly; owner, 21/09/2026), and the earlier green disc did not go with any colour on the screen. The alarm's waves and shake still say the state.
    float fr, fg, fb, t = focoAcento(&fr, &fg, &fb);
    gfx_cor(r, NV_RAIO_PILL, fr, fg, fb, a);
    cr = cg = cb = t;
    goto glifo;
  } else gfx_cor(r, NV_RAIO_PILL, 0.133f, 0.133f, 0.133f, a);
  agendaui_cor_lembrete(ligado, claro, &cr, &cg, &cb);
glifo:
  { const CatItem *ci = cat_item(idx);
    if (ligado && ci && !strcmp(ci->tipo, "movie")) {
      // Owner-requested active movie state, readable on either surface.
      cr = claro ? .04f : .20f; cg = claro ? .42f : .83f; cb = claro ? .29f : .62f;
    } }
  g = r.w * NV_DETW2_CIRC_GLIFO;
  { GfxRect ic = { r.x + (r.w - g) * 0.5f, r.y + (r.h - g) * 0.5f, g, g };
    agendaui_despertador(ic, ligado, cr, cg, cb, a, SDL_GetTicks(), lembreteEm); }
}

// Ano solto do campo `meta` ("2025 · 1 h 54 min" -> "2025" e "1 h 54 min").
void partirMeta(const char *meta, char *ano, size_t na, char *resto, size_t nr) {
  ano[0] = 0; resto[0] = 0;
  if (!meta || !meta[0]) return;
  const char *sep = strstr(meta, "\xc2\xb7");        // U+00B7
  if (!sep) { snprintf(ano, na, "%s", meta); return; }
  size_t n = (size_t)(sep - meta);
  while (n && (meta[n-1] == ' ')) n--;
  if (n >= na) n = na - 1;
  memcpy(ano, meta, n); ano[n] = 0;
  const char *r = sep + 2;
  while (*r == ' ') r++;
  snprintf(resto, nr, "%s", r);
}

// IMDb badge: 60x30, radius 4, yellow #f6c700 with "IMDb" in black inside; the rating comes 8px later, in rgb(179,179,179), the SAME colour as the rest of the line, not white.
// Measured on the two device captures (badge at x=628..687 on the series and 714..773 on the film, always y=938..967).
//
// NOT the 109x60 that this file had from the web: there the logo is 60 tall, and here the whole badge is 30. With the web value the badge would be twice the size of the line it lives in.
// The mark is still DRAWN (rectangle + text) and not rasterized from the SVG: the app does not package SVG, and the file does not get in without reinstalling the ipk. It is the only point
// of the badge that is not 1:1.
//
// The rating comes out with a DECIMAL COMMA ("7,8"), as in the reference: C's "%.1f" writes a dot, and the whole line is in Portuguese.
// Casa (2026-12-18): `polegar` 1 draws the green thumb in every layout (the owner, Mi Box photo of Grifters: the title page
// still showed the IMDb badge where the home hero already has the thumb).
static float desenhaSeloImdbP(float x, float yCentro, int nota, float a, int polegar) {
  if (nota <= 0) return 0.0f;
  if (polegar || ajustes_home_opera()) {
    // Casa (2026-12-18): Opera, as Debrid Stream's details: a green thumb and the rating as a percentage ("62%").
    char pct[8];
    const float ic = 34.0f;
    snprintf(pct, sizeof pct, "%d%%", nota);
    TxtLinha l = txt_linha(TXT_DET_BOTAO, pct, 46, 208, 122, 255);
    gfx_icone((GfxRect){ x, yCentro - ic * 0.5f, ic, ic }, "pl_thumbs-up", 46 / 255.0f, 208 / 255.0f, 122 / 255.0f, a);
    txt_desenhar_alpha(l, x + ic + 14.0f, yCentro - l.h * 0.5f, a);
    return ic + 14.0f + l.w;
  }
  return badge_imdb(x, yCentro - BADGE_H * 0.5f, nota, 0, a);
}
// Width of the green thumb and percentage, measured without drawing (same text as desenhaSeloImdbP).
static float larguraPolegarNota(int nota) {
  char pct[8];
  if (nota <= 0) return 0.0f;
  snprintf(pct, sizeof pct, "%d%%", nota);
  return 34.0f + 14.0f + (float)txt_largura(TXT_DET_BOTAO, pct);
}

// Separator dot: a disc of 6, not the web's 1x14 bar. There are two uses with the SAME shape and different colours, and the colour difference is what groups the line: between
// genres it is rgb(179,179,179) (the colour of the text itself, because there it is a "•" in the sentence), and between GROUPS it is rgb(128,128,128), more faded.
static void desenhaPonto(float x, float yCentro, float lum, float a) {
  GfxRect pt = { x, yCentro - NV_DETW2_PONTO_D * 0.5f,
                 NV_DETW2_PONTO_D, NV_DETW2_PONTO_D };
  gfx_cor(pt, 0.5f, lum, lum, lum, a);
}
// Casa (2026-12-18): the genre segments of the meta line, "•" between them, dropped whole past `limite`.
static void desenhaGenerosMeta(const char *g, float *px, int *palgo, float yc, float a, float *pPrimo, float limite) {
  const char *p = strstr(g, "\xc2\xb7");
  float x = *px;
  int algo = *palgo;
  while (p) {
    char termo[80]; size_t n;
    p += 2; while (*p == ' ') p++;
    const char *fim = strstr(p, "\xc2\xb7");
    n = fim ? (size_t)(fim - p) : strlen(p);
    while (n && p[n-1] == ' ') n--;
    if (n && n < sizeof termo) {
      memcpy(termo, p, n); termo[n] = 0;
      TxtLinha lt = txt_linha(TXT_DET_META_GEN, termo, 179, 179, 179, 255);
      // Casa (2026-12-18): a long genre list ran past the text column; the genres that do not fit are dropped, whole.
      if (x + (algo ? NV_DETW2_BULLET_SEP * 2 + NV_DETW2_PONTO_D : 0.0f) + lt.w > limite) break;
      if (algo) {
        desenhaPonto(x + NV_DETW2_BULLET_SEP, yc, 0.702f, a * *pPrimo);   // 179
        *pPrimo = 1.0f;
        x += NV_DETW2_BULLET_SEP * 2 + NV_DETW2_PONTO_D;
      }
      txt_desenhar_alpha(lt, x, yc - lt.h * 0.5f, a);
      x += lt.w; algo = 1;
    }
    p = fim;
  }
  *px = x; *palgo = algo;
}

// Casa (2026-12-18): in Opera it stays on the 180 px column of the rest of the page.
// THE LOGO ALONE, in the lower left corner, as the other app does while the trailer plays: half the size of the hero's logo, base at 96 px from the bottom.
static void logoCinema(float a) {
  const char *arqLogo = logoDe(idx);
  GLuint texLogo = arqLogo ? tex_obter_logo_larg_qualquer(arqLogo, larguraLogoHero()) : 0;
  float baseY = trailercinema_base();
  if (a <= 0.005f || ajustes_esconder_logo_trailer()) return;
  if (texLogo) {
    float asp = tex_aspecto(arqLogo);
    float h, w;
    trailercinema_logo(asp, &w, &h);
    gfx_tex_aspect_atual = 0.0f;
    { GfxModo m = tex_marca_escura(arqLogo) ? GFX_MARCA : GFX_TEXTO;
      gfx_rect((GfxRect){ ANC(ajustes_home_opera() && !detalheRetrato() ? 180.0f : NV_DETW2_X), baseY - h, w, h }, texLogo, m, 0, 0, 0, 0.0f, 1, 1, 1, a); }
  } else {
    const CatItem *ci = cat_item(idx);
    const char *nome = ci ? ci->titulo : NULL;
    if (nome && nome[0]) {
      TxtLinha t2 = txt_linha_corta(TXT_TITULO2, nome, 255, 255, 255, 255, larguraLogoHero() * 0.5f);
      txt_desenhar_alpha(t2, ANC(ajustes_home_opera() && !detalheRetrato() ? 180.0f : NV_DETW2_X), baseY - t2.h, a);
    }
  }
}

// --- FULL TEXT ON OPENING (#172) ----------------------------------------
//
// HOW THE PAGE OPENED: detail_abrir resets `t`; the background rises with suave(t), and the text block (heroWeb) with fase2() = suave((t-0.45)/0.55), that is, only from the middle
// of the animation on. But heroWeb asked for the lines HERE, in the frame in which they were drawn: the rasterizer (text.c) has a per-frame budget, and whatever overflowed came back
// empty and entered a frame later. Result: the block rose with lines missing, and the rest kept appearing word by word.
//
// Now (a) the block is DRAWN from the first frame with almost zero opacity, which rasterizes the lines while the animation runs; (b) the gate (textogate.h) only reveals when no line of
// the block is still pending, or after 400 ms, whichever comes first, and reveals EVERYTHING together, in a 180 ms fade.
static TextoGate gateHero;
// Synopsis: whatever was drawn last, so that it fades between the old and the new (English -> localized, shallow item -> complete) instead of swapping all at once.
static char   sinVisto[900], sinAnt[900];
static int    sinVistoInit;
static Uint32 sinTrocaDesde;
static float  hSinVis;            // altura reservada, suavizada
static int    hSinInit;
static Uint32 hSinTick;
static int    metaEsqVisto;       // the meta line skeleton has been shown
static Uint32 metaChegouEm;

static void heroReiniciar(void) {
  textogate_reiniciar(&gateHero);
  notasui_reiniciar();
  serieaud_bloco_reiniciar();
  tgraf_reiniciar();
  sinVisto[0] = sinAnt[0] = 0; sinVistoInit = 0; sinTrocaDesde = 0;
  hSinVis = 0.0f; hSinInit = 0; hSinTick = 0;
  metaEsqVisto = 0; metaChegouEm = 0;
}

// Casa (2026-12-15): item 53, the hero synopsis shows FOUR lines before the "..." (owner: two-three lines said too little); the
// whole text stays in "..." > Sinopse. The skeleton reserves the same four, so the block does not grow when the text arrives.
#define DET_SIN_LINHAS       4
// Casa (2026-12-18): spacing on a 4 px scale, two groups that must read apart (owner, Mi Box photo of Gomorra: the circles
// were stuck to the meta line, Drugs/Alcohol almost touched the thumb). Tight inside a group (circle -> word 8), generous
// between groups (meta line -> circles 32, which also clears the thumb icon that overhangs its line by a few px).
#define DET_CLASSE_GAP      32.0f   // Casa (2026-12-15): item 52, meta line -> age badge line
// Casa (2026-12-15): item 52, the badge line became graphic: a 64 px age circle, a thin divider, then one 64 px circle per
// content descriptor in a fixed 102 px column with its word under it (two lines at most). The line keeps ONE height whatever
// arrives, the circle plus two label lines, so a late descriptor (or none) never moves the hero.
// Casa (2026-12-15): review, 64 -> 52 and tighter labels: the 108 px line squeezed the logo on series with agenda + friends rows.
#define DET_SELO_D          52.0f   // age and descriptor circle diameter
#define DET_SELO_COL       102.0f   // descriptor column, label width included
#define DET_SELO_ROT_GAP     8.0f   // circle -> label (Casa 2026-12-18: 5 -> 8, see DET_CLASSE_GAP)
#define DET_QUAL_SEP        24.0f   // Casa (2026-12-18): content icons -> divider -> quality marks, see the marks below
#define DET_SELO_ROT_LH     18.0f   // label line height (TXT_ILHA_APOIO, 16 px)
#define DET_SELO_SEP        18.0f   // space on each side of the divider
#define DET_CLASSE_H (DET_SELO_D + DET_SELO_ROT_GAP + 2.0f * DET_SELO_ROT_LH)
#define DET_CLASSE_DESCE    28.0f   // Casa (2026-12-18): hero block lower when the badge line is there (see yClasse)
#define DET_SIN_ESQ_LINHAS   DET_SIN_LINHAS      // lines that the synopsis skeleton reserves
#define DET_TROCA_MS      200.0f
// Rounded bars in place of text that has not arrived yet. Subdued tone (the same family as the section skeleton), and the same gfx_esqueleto as the rest of the app, with the light sweeping across.
static void esqueletoTexto(float x, float y, float larg, float h, float a) {
  if (a <= 0.005f) return;
  gfx_esqueleto((GfxRect){ x, y, larg, h }, 0.5f, 0.30f, 0.30f, 0.33f, 0.50f * a);
}

// Casa (2026-12-15): item 52, the word under a descriptor icon, centred on `cx`, one line when it fits in `larg`, otherwise two:
// broken at the space nearest the middle, or after a "/" ("Droghe/" "Alcol"); a line still too wide is cut with "...". Never
// more than two lines, so the reserved height (DET_CLASSE_H) always holds it.
static void seloRotulo(const char *s, float cx, float y, float larg, float a) {
  TxtLinha l = txt_linha(TXT_ILHA_APOIO, s, 215, 215, 215, 255);
  if (l.w <= larg) { txt_desenhar_alpha(l, cx - l.w * 0.5f, y, a); return; }
  size_t n = strlen(s), i, corte = 0, meio = n / 2;
  long melhor = -1;
  for (i = 1; i + 1 < n; i++) {
    size_t c = s[i] == ' ' ? i : s[i] == '/' ? i + 1 : 0;   // a space is dropped, a slash stays at the end of line 1
    long dist = c ? (long)(c > meio ? c - meio : meio - c) : -1;
    if (c && (melhor < 0 || dist < melhor)) { melhor = dist; corte = c; }
  }
  char l1[96], l2[96];
  if (!corte) { TxtLinha lc = txt_linha_corta(TXT_ILHA_APOIO, s, 215, 215, 215, 255, larg); txt_desenhar_alpha(lc, cx - lc.w * 0.5f, y, a); return; }
  snprintf(l1, sizeof l1, "%.*s", (int)corte, s);
  snprintf(l2, sizeof l2, "%s", s + corte + (s[corte] == ' ' ? 1 : 0));
  { size_t k = strlen(l1); while (k && l1[k - 1] == ' ') l1[--k] = 0; }
  TxtLinha a1 = txt_linha_corta(TXT_ILHA_APOIO, l1, 215, 215, 215, 255, larg);
  TxtLinha a2 = txt_linha_corta(TXT_ILHA_APOIO, l2, 215, 215, 215, 255, larg);
  txt_desenhar_alpha(a1, cx - a1.w * 0.5f, y, a);
  txt_desenhar_alpha(a2, cx - a2.w * 0.5f, y + DET_SELO_ROT_LH, a);
}

static void seloCirculo(float x, float y, unsigned rgb, float a) {
  GfxRect r = { x, y, DET_SELO_D, DET_SELO_D };
  gfx_cor(r, 0.5f, ((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, a);
  // A faint dark edge, so the white "T" and the light circles keep their shape over a bright backdrop.
  gfx_anel(r, 0.5f, 1.5f, 0.0f, 0.0f, 0.0f, 0.30f * a);
}

// Casa (2026-12-18): GitHub #9, the best quality the sources found for this title, as coloured marks at the right end of
// the badge line (4K, Dolby Vision, HDR10+, Atmos, DTS:X). The page already asks the addons for sources when it opens
// (app.c), so this only reads that list: no request of its own. Only sources the automatic mode could pick count
// (stream_automatico_disponivel: no CAM, sample, "another title?", warning or blocked source), so a fake "4K" of
// another film does not promise what the title does not have. On a series the list is the focused episode's.
// Recomputed when the list changes, at most twice a second: with 170+ sources the walk is not free.
static uint64_t qualidadeDasFontes(const CatItem *ci) {
  static char doAlvo[64];
  static unsigned ger;
  static int nVisto = -1;
  static Uint32 em;
  static uint64_t mask;
  char alvo[64];
  int t = 0, e = 0, n, i;
  if (!ci || !ci->imdb[0]) return 0;
  if (!strcmp(ci->tipo, "series") && detail_ep_foco(&t, &e) && t >= 0 && e > 0)
    cat_id_stream(idx, t, e, alvo, sizeof alvo);
  else snprintf(alvo, sizeof alvo, "%s", ci->imdb);
  if (!stream_lista_do_alvo(alvo)) { nVisto = -1; return 0; }
  unsigned g = stream_lista_geracao();
  n = stream_n();
  Uint32 agora = SDL_GetTicks();
  // Casa (2026-12-18): review, a source can fail or be excluded without the list changing: look again every 3 s anyway.
  if (g == ger && n == nVisto && !strcmp(alvo, doAlvo) && agora - em < 3000u) return mask;
  if (nVisto >= 0 && !strcmp(alvo, doAlvo) && agora - em < 500u) return mask;
  const uint64_t r4k = badges_bit("r-4k"), r1080 = badges_bit("r-1080"), r720 = badges_bit("r-720"),
    dv = badges_bit("v-dv"), h10p = badges_bit("v-hdr10plus"), h10 = badges_bit("v-hdr10"),
    hdr = badges_bit("v-hdr"), hlg = badges_bit("v-hlg"), atm = badges_bit("a-atmos"),
    atmDv = badges_bit("a-atmos-dv"), thdDv = badges_bit("a-truehd-dv"), ddDv = badges_bit("a-dd-dv"),
    dtsx = badges_bit("a-dtsx");
  uint64_t tudo = 0;
  int alt = 0, temDv = 0, temAtmos = 0;
  for (i = 0; i < n; i++) {
    const Stream *s = stream_item(i);
    if (!s || !stream_fonte_disponivel(s) || !stream_automatico_disponivel(i)) continue;
    int a = s->altura;
    if (s->badges & r4k) a = a > 2160 ? a : 2160;
    else if (s->badges & r1080) a = a > 1080 ? a : 1080;
    else if (s->badges & r720) a = a > 720 ? a : 720;
    if (a > alt) alt = a;
    if (s->dolbyVision || (s->badges & (dv | atmDv | thdDv | ddDv))) temDv = 1;
    if (s->dolbyAtmos || (s->badges & (atm | atmDv))) temAtmos = 1;
    tudo |= s->badges;
  }
  mask = 0;
  if (alt >= 2160) mask |= r4k; else if (alt >= 1080) mask |= r1080; else if (alt >= 720) mask |= r720;
  if (temDv) mask |= dv;
  mask |= (tudo & h10p) ? h10p : (tudo & h10) ? h10 : (tudo & hdr) ? hdr : (tudo & hlg) ? hlg : 0;
  if (temAtmos) mask |= atm;
  if (tudo & dtsx) mask |= dtsx;
  snprintf(doAlvo, sizeof doAlvo, "%s", alvo);
  ger = g; nVisto = n; em = agora;
  return mask;
}

// Casa (2026-12-18): GitHub #9, the compact source summary ("12 fontes · 4K ×3 · 1080p ×7 · em cache ×5") shown at the right
// end of the buttons row. It only READS the list the early search already holds (no request of its own); empty text when
// there is no list for the focused target or it has no usable source. Same list and cache rules as qualidadeDasFontes
// (recomputed when the list changes, at most twice a second). Counts every source the sheet would show (not blocked ones),
// the cache count uses the addon/debrid positive answer (emCache) only.
static const char *resumoDasFontes(const CatItem *ci) {
  static char doAlvo[64], txt[160];
  static unsigned ger;
  static int nVisto = -1;
  static Uint32 em;
  char alvo[64];
  int t = 0, e = 0, n, i;
  if (!ci || !ci->imdb[0]) return "";
  if (!strcmp(ci->tipo, "series") && detail_ep_foco(&t, &e) && t >= 0 && e > 0)
    cat_id_stream(idx, t, e, alvo, sizeof alvo);
  else snprintf(alvo, sizeof alvo, "%s", ci->imdb);
  if (!stream_lista_do_alvo(alvo)) { nVisto = -1; txt[0] = 0; return txt; }
  unsigned g = stream_lista_geracao();
  n = stream_n();
  Uint32 agora = SDL_GetTicks();
  if (g == ger && n == nVisto && !strcmp(alvo, doAlvo)) return txt;
  if (nVisto >= 0 && !strcmp(alvo, doAlvo) && agora - em < 500u) return txt;
  const uint64_t r4k = badges_bit("r-4k"), r1080 = badges_bit("r-1080"), r720 = badges_bit("r-720");
  int tot = 0, n4k = 0, n1080 = 0, n720 = 0, nCache = 0;
  for (i = 0; i < n; i++) {
    const Stream *s = stream_item(i);
    if (!s || !stream_fonte_disponivel(s)) continue;
    tot++;
    int a = s->altura;
    if (s->badges & r4k) a = a > 2160 ? a : 2160;
    else if (s->badges & r1080) a = a > 1080 ? a : 1080;
    else if (s->badges & r720) a = a > 720 ? a : 720;
    if (a >= 2160) n4k++; else if (a >= 1080) n1080++; else if (a >= 720) n720++;
    if (s->emCache && !s->cacheNegado && !s->foraCache) nCache++;
  }
  txt[0] = 0;
  // Casa (2026-12-18): plain words ("26 fonti trovate · 2 pronte subito"): "4K ×4 · 1080p ×11 · in cache ×2" was not
  // understood on the TV (owner). The best quality is already said by the marks on the badge line.
  (void)n4k; (void)n1080; (void)n720;
  if (tot > 0) {
    size_t o;
    if (tot == 1) snprintf(txt, sizeof txt, "%s", i18n("1 fonte encontrada"));
    else snprintf(txt, sizeof txt, i18n("%d fontes encontradas"), tot);
    o = strlen(txt);
    if (nCache && o < sizeof txt - 48) {
      char c[48];
      if (nCache == 1) snprintf(c, sizeof c, "%s", i18n("1 pronta na hora"));
      else snprintf(c, sizeof c, i18n("%d prontas na hora"), nCache);
      snprintf(txt + o, sizeof txt - o, " · %s", c);
    }
  }
  snprintf(doAlvo, sizeof doAlvo, "%s", alvo);
  ger = g; nVisto = n; em = agora;
  return txt;
}

// Casa (2026-12-18): owner, "le farei a bolla": the summary drawn as pills, one per part ("26 fonti trovate", then
// "2 pronte subito" in green), left aligned from `x` so a changing count never moves where the row starts. A pill that
// does not fit before `xFim` is left out whole (never cut). Returns the width drawn.
// Casa (2026-12-18): `hFixa` > 0 gives every pill that height (the badge line, as tall as the age and content circles).
static float pilulasFontes(const char *rs, float x, float yCentro, float xFim, float hFixa, float a) {
  const float pad = 18.0f, gap = 12.0f;
  char parte[2][96];
  int n = 0;
  const char *p = rs, *sep;
  while (p && *p && n < 2) {
    sep = strstr(p, " \xc2\xb7 ");
    size_t len = sep ? (size_t)(sep - p) : strlen(p);
    if (len >= sizeof parte[0]) len = sizeof parte[0] - 1;
    memcpy(parte[n], p, len); parte[n][len] = 0; n++;
    p = sep ? sep + 4 : NULL;
  }
  float cx = x;
  for (int i = 0; i < n; i++) {
    TxtLinha l = txt_linha(TXT_CAPTION, parte[i], 255, 255, 255, 255);
    float w = (float)l.w + 2.0f * pad, h = hFixa > 0 ? hFixa : (float)l.h + 14.0f;   // review: grows with the caption size
    if (cx + w > xFim) break;
    GfxRect r = { cx, yCentro - h * 0.5f, w, h };
    // Casa (2026-12-18): Mi Box, the pills had no fill: gfx_cor takes the corner as a FRACTION of the height (0.5 = pill),
    // the radius in pixels was outside the shader's range and drew nothing.
    if (i == 0) gfx_cor(r, NV_RAIO_PILL, 1.0f, 1.0f, 1.0f, 0.18f * a);
    else gfx_cor(r, NV_RAIO_PILL, 0.16f, 0.58f, 0.33f, 0.90f * a);
    txt_desenhar_alpha(l, cx + pad, yCentro - (float)l.h * 0.5f, a);
    cx += w + gap;
  }
  return cx > x ? cx - gap - x : 0.0f;
}

// Casa (2026-12-15): item 52, the graphic badge line, top at `y`, from `x` to `xFim` at most.
// The age circle has two styles (Settings > Title page > "Age badge style"): the old Italian TV badges (own drawings: green
// with one figure = for everyone, yellow with adult and child = with parents, red with one figure = adults) or the official
// Italian age (T white, 6+ green, 14+ orange, 18+ red), from the Italian rating when TMDB has one, else converted.
// Descriptors (`mascara`, bits of SeloDesc) follow a thin divider in the Italian scheme's colours, white pictogram, word below.
// Casa (2026-12-18): returns the right edge of what it drew (`x` when nothing), so the quality marks can follow it.
static float seloDesenhar(const char *cert, unsigned mascara, float x, float y, float xFim, float a) {
  static const struct { unsigned cor; const char *icone, *rotulo; } DESC[SELO_D_N] = {
    [SELO_D_VIOLENCIA]     = { 0x4A5566, "bl_violencia",     "Viol\xc3\xaa" "ncia" },
    [SELO_D_SEXO]          = { 0xF2766B, "bl_sexo",          "Sexo e nudez" },
    [SELO_D_ARMAS]         = { 0x7CC576, "bl_armas",         "Armas" },
    [SELO_D_LINGUAGEM]     = { 0xF5B53F, "bl_linguagem",     "Linguagem Impr\xc3\xb3" "pria" },
    [SELO_D_DROGAS]        = { 0x3B2F7A, "bl_drogas",        "Drogas/\xc3\x81" "lcool" },
    [SELO_D_DISCRIMINACAO] = { 0xC9917F, "bl_discriminacao", "Discrimina\xc3\xa7\xc3\xa3o" },
    [SELO_D_MEDO]          = { 0x5B2C83, "bl_medo",          "Conte\xc3\xba" "do Assustador" },
  };
  const float ic = DET_SELO_D * 0.62f, folga = (DET_SELO_COL - DET_SELO_D) * 0.5f;
  int temSelo = 0, c;
  if (a <= 0.005f) return x;
  if (cert && cert[0]) {
    if (ajustes_selo_oficial()) {
      SeloOficialIt o = seloidade_oficial_it(extras_ficha_classificacao_it(), cert);
      if (o != SELO_IT_NADA) {
        unsigned cor = o == SELO_IT_T ? 0xFFFFFF : o == SELO_IT_6 ? 0x2BA84A : o == SELO_IT_14 ? 0xF28C1E : 0xE0262B;
        int tinta = o == SELO_IT_T ? 20 : 255;
        seloCirculo(x, y, cor, a);
        TxtLinha lt = txt_linha(TXT_AJ_TIT28, seloidade_oficial_texto(o), tinta, tinta, tinta, 255);
        txt_desenhar_alpha(lt, x + (DET_SELO_D - lt.w) * 0.5f, y + (DET_SELO_D - lt.h) * 0.5f, a);
        temSelo = 1;
      }
    } else {
      SeloNivel nv = seloidade_nivel(cert, NULL);
      if (nv != SELO_NADA) {
        seloCirculo(x, y, nv == SELO_VERDE ? 0x2BA84A : nv == SELO_AMARELO ? 0xF2C200 : 0xE0262B, a);
        gfx_icone((GfxRect){ x + (DET_SELO_D - ic) * 0.5f, y + (DET_SELO_D - ic) * 0.5f, ic, ic },
                  nv == SELO_AMARELO ? "bl_familia" : "bl_pessoa",
                  nv == SELO_AMARELO ? 0.12f : 1.0f, nv == SELO_AMARELO ? 0.12f : 1.0f, nv == SELO_AMARELO ? 0.12f : 1.0f, a);   // Casa (2026-12-15): dark on yellow, as the old TV badge
        temSelo = 1;
      }
    }
  }
  if (!mascara) return temSelo ? x + DET_SELO_D : x;
  float xc;   // left edge of the next descriptor column
  if (temSelo) {
    float xs = x + DET_SELO_D + DET_SELO_SEP;
    gfx_cor((GfxRect){ xs, y + 8.0f, 2.0f, DET_SELO_D - 16.0f }, 0.5f, 1.0f, 1.0f, 1.0f, 0.35f * a);
    xc = xs + 2.0f + DET_SELO_SEP - folga;
  } else xc = x;   // Casa (2026-12-15): review, no badge: the first column starts on the edge, its word never overhangs to the left
  for (c = 0; c < SELO_D_N; c++) {
    if (!(mascara & (1u << c))) continue;
    // Casa (2026-12-15): review, the whole column (its word is wider than the circle), not just the circle.
    if (xc + DET_SELO_COL > xFim) break;   // a whole icon or nothing
    float xcirc = xc + folga;
    seloCirculo(xcirc, y, DESC[c].cor, a);
    // Casa (2026-12-15): review, a dark pictogram on the light circles (language amber, weapons green): white lacked contrast.
    unsigned k = DESC[c].cor;
    float tom = (0.299f * ((k >> 16) & 255) + 0.587f * ((k >> 8) & 255) + 0.114f * (k & 255)) > 150.0f ? 0.12f : 1.0f;
    gfx_icone((GfxRect){ xcirc + (DET_SELO_D - ic) * 0.5f, y + (DET_SELO_D - ic) * 0.5f, ic, ic },
              DESC[c].icone, tom, tom, tom, a);
    seloRotulo(i18n(DESC[c].rotulo), xc + DET_SELO_COL * 0.5f, y + DET_SELO_D + DET_SELO_ROT_GAP, DET_SELO_COL - 4.0f, a);
    xc += DET_SELO_COL;
  }
  return xc > x ? xc - folga : (temSelo ? x + DET_SELO_D : x);
}
static void esqueletoSinopse(float x, float y, float a) {
  static const float frac[DET_SIN_ESQ_LINHAS] = { 1.0f, 0.97f, 0.94f, 0.58f };   // Casa (2026-12-15): four lines, see DET_SIN_LINHAS
  for (int i = 0; i < DET_SIN_ESQ_LINHAS; i++)
    esqueletoTexto(x, y + i * NV_DETW2_LD_SIN + 8.0f,
                   larguraTextoHero() * frac[i], 18.0f, a);
}

// The hero block moves together with the carousel card (heroDx; 0 outside it). Every x of the block is born from NV_DETW2_X, so shifting the column shifts the whole block, without touching
// the measures of the rest of the page.
#pragma push_macro("NV_DETW2_X")
#undef NV_DETW2_X
// Casa (2026-12-18): Opera starts the column at 180, as Debrid Stream's details.
// Casa (2026-12-18): its buttons are no longer 80 tall: Resume, "Play from the beginning" and the circles now share the
// 72 px of the rest of the app, so the row reads as one line (owner, Mi Box: "messo tutto un pochino a caso").
#define NV_DETW2_X (ANC(ajustes_home_opera() && !detalheRetrato() ? 180.0f : 96.0f) + heroDx)
// Unknown language is not evidence of a mismatch. Keep a loaded logo clean;
// only a confirmed foreign image needs a caption. Missing images keep text.
static int mostrarNomeLogo(const CatItem *ci, const char *url, int loaded,
                           const char *language) {
  if (!url || !url[0]) return !loaded;
  if (!ci || !url || !language || !ci->logoIdiomaUrl[0] ||
      !ci->logoIdioma[0] || !strcmp(ci->logoIdioma, "und")) return 0;
  const char *actual = strrchr(url, '/');
  const char *known = strrchr(ci->logoIdiomaUrl, '/');
  // TMDB size variants share the same image path; other hosts do not.
  int same = !strcmp(url, ci->logoIdiomaUrl) ||
    (!strncmp(url, "https://image.tmdb.org/t/p/", 27) &&
     !strncmp(ci->logoIdiomaUrl, "https://image.tmdb.org/t/p/", 27) &&
     actual && known && !strcmp(actual, known));
  return same && strncmp(ci->logoIdioma, language, 2) != 0;
}
static void heroWeb(float a, float desloc) {
  if (a <= 0.005f) return;
  const CatItem *ci = cat_item(idx);

  char ano[32], dur[64];
  int durMin = 0;   // film minutes, read from the raw text (before translation)
  partirMeta(fichaDe(idx), ano, sizeof ano, dur, sizeof dur);
  { char cru[64]; snprintf(cru, sizeof cru, "%s", dur);
    durMin = minutosDe(cru);
    desc_duracao_txt(cru, dur, sizeof dur); }   // "142 min" -> form of the UI language

  const char *sin = sinopseDe(idx);

  // --- COLUMN ORDER, like the owner's reference -----------------------------
  //
  // From top to bottom: logo, meta line (year, seasons, rating), genres, director, synopsis, resume line and finally the BUTTONS.
  //
  // Before, the buttons came right below the logo and the genres/rating fell into the footer, which split the title's information into two blocks with the action in the middle. On the reference
  // everything that DESCRIBES the title comes together and the action closes the block: that is what the owner asked for when comparing the two screens.
  //
  // It stays anchored at the BASE: the synopsis changes height with the text, and anchoring at the top would make the button dance from title to title.
  // THE ACTION COMES RIGHT BELOW THE LOGO, and all the text that DESCRIBES the title comes together, below it.
  //
  // It was the other way round: the actions closed the block, with ~500 px of text above them, so the only interactive target on the screen was the one furthest from the top. MEASURED on the
  // reference (TCL, 1920x1080): logo 311..473, ACTIONS 509..608, support 640..685, synopsis 700..900, meta 938..970, rating/country 1003..1045.
  //
  // This does NOT bring back the defect that motivated the old order. That one was the information SPLIT IN TWO, part above the action and part in the footer. Here the action goes up and the
  // text comes down WHOLE, in a single block. The constants of this file already described this order (NV_DETW_GAP_ACOES is literally "acoes -> Diretor:"); it was the code that had drifted
  // from the token sheet.
  //
  // It still stacks BOTTOM UP and is anchored to the base: the synopsis changes height with the text, and anchoring at the top would make the whole block dance from title to title. This was
  // CONFIRMED on the device: between the series (5 lines of synopsis) and the film (4), the two meta lines fall at exactly the same y (938 and 999), and so does the LAST synopsis line. What grows
  // upwards is the rest of the stack.
  //
  // THE NEW GRID, measured on the TCL: actions 512..606, support 649..675, synopsis in steps of 40 ending with the ink at 890, meta 1 (genres/date/IMDb) 938..968, and meta 2 (outline badge + countries) 999..1048.
  //
  // THE LOOSE GENRE LINE NO LONGER EXISTS: on the device the genres open the first meta line, and year and rating come after them, separated by a dot. Here there were two lines, one with only genres and
  // another with year and runtime, and the IMDb badge stood alone against the right edge of the screen, half a metre from the text block it belongs to.
  // The "Retomada disponivel N% Episodio TxEy" line is gone (owner, 12/10/2026): the progress is now a bar inside the resume button itself.
  float temRetom = 0.0f;
  float hSin = 0.0f;
  if (sin) hSin = sinopse_bloco_corta(TXT_DET_SIN, sin, 255, 255, 255, -1.0f, 0.0f,
                            larguraTextoHero(), NV_DETW2_LD_SIN, 0.0f,
                            DET_SIN_LINHAS);   // Casa (2026-12-15): item 53, four lines
  // DATA ON THE WAY: synopsis and meta arrive from the network after the page opens. While the request is in flight, the text SKELETON is drawn in its place and its HEIGHT IS RESERVED; when the
  // text arrives it fades over it and the height settles smoothly, without this the logo and the buttons would jump by the size of the synopsis. Ceiling of 6 s after the reveal: a request that
  // never comes back does not leave the page pulsing forever.
  Uint32 agoraH = SDL_GetTicks();
  int gateAberto = textogate_aberto(&gateHero);
  // (also counts with the gate closed: the height is born reserved, otherwise it would grow from 0 during the reveal itself)
  int chegando = (!gateAberto || (Uint32)(agoraH - gateHero.pronto) < 6000u) &&
                 (desc_episodios_carregando(idx) || extras_carregando());
  int esqSin = !sin && chegando;
  { // troca de texto -> esvanece
    const char *atual = sin ? sin : "";
    if (sinVistoInit && strcmp(atual, sinVisto) != 0 && gateAberto &&
        !anim_politica_reduzida) {
      snprintf(sinAnt, sizeof sinAnt, "%s", sinVisto);
      sinTrocaDesde = agoraH ? agoraH : 1u;
    }
    if (!sinVistoInit || strcmp(atual, sinVisto) != 0)
      snprintf(sinVisto, sizeof sinVisto, "%s", atual);
    sinVistoInit = 1;
  }
  { float alvo = sin ? hSin : (esqSin ? DET_SIN_ESQ_LINHAS * NV_DETW2_LD_SIN : 0.0f);
    float dt = hSinTick ? (float)(Uint32)(agoraH - hSinTick) : 0.0f;
    hSinTick = agoraH;
    if (dt > 100.0f) dt = 100.0f;
    if (!hSinInit || anim_politica_reduzida || !gateAberto) hSinVis = alvo;
    else {
      hSinVis += (alvo - hSinVis) * (1.0f - expf(-dt / 90.0f));
      if (fabsf(alvo - hSinVis) < 0.5f) hSinVis = alvo;
    }
    hSinInit = 1;
    hSin = hSinVis; }
  const char *arqLogo = logoDe(idx);
  GLuint texLogo = arqLogo ? tex_obter_logo_larg_qualquer(arqLogo, larguraLogoHero()) : 0;
  const char *nome = mostrarNomeLogo(ci, texLogo ? arqLogo : NULL,
                                    texLogo != 0, desc_tmdb_idioma()) ? tituloDe(idx) : NULL;
  int nomeAbaixo = nome && texLogo;
  float hNome = nome ? txt_bloco(TXT_DET_META2, nome, 255, 255, 255,
                                -1, 0, larguraLogoHero(), 34, 0, 0) : 0;
  float hCaption = nomeAbaixo ? hNome + 16.0f : 0;
  // ONE META LINE ONLY (owner, 12/10/2026): the bottom one (rating/status badge, countries, director) has gone, and the film's runtime moved up to the genres line.
  // The whole block drops by the space it used to occupy.
  float yMeta1 = DET_DOC(NV_DETW2_BASE) - NV_DETW2_M1_H;   // Casa (2026-12-15): item 51, the hero base goes up (DET_HERO_SOBE)
  // Casa (2026-12-15): item 52, a line of its own UNDER the meta line for the age badge ("VM14 (IT)", "TV-MA (US)") and the parents
  // guide warnings ("Violence · Profanity"), on films AND series. Its height is reserved by the TYPE, not by the data: the badge
  // and the warnings arrive from two different requests after the page opens, and a line born with them would push the whole
  // hero up mid-reading. The meta line was too full to take them (genres, year, runtime, ratings, "your note", progress).
  // Casa (2026-12-15): not in the carousel, whose hero does not go up (heroSobe 0): there the extra line would squeeze the logo.
  // Casa (2026-12-17): with both the age badge and the content icons turned off, the line is not reserved at all.
  // Casa (2026-12-18): GitHub #15, in the carousel too, but only as the card becomes the page: its room opens with the
  // same spring as the hero's rise (carSobeK, 0 on the card, so the card's logo is never squeezed) and the badges fade in.
  const float kClasse = carSobeK();
  int temClasse = (!carro || kClasse > 0.0f) && !detalheRetrato() && ci &&   // Casa (2026-12-15): review, nor in portrait (heroSobe 0 there too)
                   (ajustes_selo_idade() || ajustes_selo_icones()) &&
                   (!strcmp(ci->tipo, "movie") || !strcmp(ci->tipo, "series"));
  // Casa (2026-12-15): item 52, the line is DET_CLASSE_H tall now (graphic badges) and still ends on the old base.
  float yClasse = yMeta1 + NV_DETW2_M1_H - DET_CLASSE_H;
  // Casa (2026-12-18): the line's two label rows end on the old base, but the season summary starts ~60 px lower and the
  // gap read as empty space (owner, Mi Box photo, twice). The whole hero block goes down by DET_CLASSE_DESCE with the line.
  // Series only: on a film the first row starts right at the old base (NV_DETF_HERO_FIM), there is no gap to close.
  if (temClasse && !strcmp(ci->tipo, "series")) yClasse += DET_CLASSE_DESCE * kClasse;
  if (temClasse) {
    const float yMetaClasse = yClasse - DET_CLASSE_GAP - NV_DETW2_M1_H;
    yMeta1 = kClasse >= 1.0f ? yMetaClasse : yMeta1 - (yMeta1 - yMetaClasse) * kClasse;
  }
  float ySin   = yMeta1 - NV_DETW2_GAP_SIN - hSin;
  // Casa (2026-12-18): Opera moves the meta line (thumb and percentage, genres, year, your rating) ABOVE the buttons, under
  // the logo, as Debrid Stream's details do; the synopsis then sits right on the badge line (owner, Mi Box: down there,
  // between synopsis and badges, it read as misplaced). yMeta1 is set once the buttons' place is known.
  const int metaAcima = ajustes_home_opera() && !detalheRetrato();
  if (metaAcima) ySin = (temClasse ? yClasse : yMeta1 + NV_DETW2_M1_H) - NV_DETW2_GAP_SIN - hSin;
  AmigosTitulo amg;
  int temAmg = amigosDoTitulo(&amg);
  if (!temAmg) focoAmigos = 0;
  float hAmg = temAmg ? NV_DETW_AMIGOS_H + NV_DETW_AMIGOS_GAP : 0.0f;
  float hAcoesExtra = detalheRetrato() ? NV_DETW2_CIRC + NV_DETW2_BTN_GAP : 0;
  // Casa (2026-12-18): the name under the logo (born when the logo texture lands), the friends line and the
  // schedule line below often arrive after the text gate opened; they used to push the buttons and the logo in
  // one frame. Their heights now follow the target the same way hSinVis does (90 ms), and snap while the gate is
  // closed or when the title changes.
  static float acimaVis, agVis; static int acimaIdx = -1; static Uint32 acimaTick;
  float dtA = acimaTick ? (float)(Uint32)(agoraH - acimaTick) : 0.0f;
  int snapA = !gateAberto || anim_politica_reduzida || acimaIdx != idx;
  acimaTick = agoraH; acimaIdx = idx;
  if (dtA > 100.0f) dtA = 100.0f;
  { float alvoA = hCaption + hAmg;
    if (snapA) acimaVis = alvoA;
    else { acimaVis += (alvoA - acimaVis) * (1.0f - expf(-dtA / 90.0f));
           if (fabsf(alvoA - acimaVis) < 0.5f) acimaVis = alvoA; } }
  float yAcoes = ySin - NV_DETW2_GAP_ACOES - NV_DETW2_BTN_H - hAcoesExtra - acimaVis;
  if (metaAcima) yMeta1 = yAcoes - NV_DETW_GAP_RETOM - NV_DETW2_M1_H;
  // Top of the block the state lines and the logo stack on: the buttons, or the meta line above them in Opera.
  const float yTopo0 = metaAcima ? yMeta1 : yAcoes;
  // The line born late fades in as its room opens, so it never sits at full strength over the buttons. Only the
  // one that grew since the last settled frame fades: a friends line already on screen stays put when the caption arrives.
  static float capBase, amgBase;
  const float fAcima = acimaVis >= hCaption + hAmg - 0.5f ? 1.0f
                     : fmaxf(0.0f, 1.0f - (hCaption + hAmg - acimaVis) / fmaxf(hCaption + hAmg, 1.0f));
  if (snapA || fAcima >= 1.0f) { capBase = hCaption; amgBase = hAmg; }
  const float fNomeAb = hCaption > capBase ? fAcima : 1.0f;
  const float fAmg = hAmg > amgBase ? fAcima : 1.0f;
  // BLOCK OF STATE LINES, stacked from the bottom up right above the buttons. There are two, and the order has a reason: the resume explains the BUTTON and sits glued
  // to it; the schedule ("Próximo episódio T2E5 · em 3 dias") explains the TITLE and sits above it.
  //
  // The schedule only takes up height when there is a sentence. A series with no record yet, or a record with no date and no known situation, pushes nothing: the line
  // disappears and the hero stays exactly as it was.
  char agLinha[200] = "";
  { const CatItem *ciAg = cat_item(idx);
    if (ehSerie() && ciAg && ciAg->imdb[0])
      { agenda_frase(ciAg->imdb, agLinha, sizeof agLinha);
        // Casa (2026-12-18): the "no date yet" phrases say nothing the person can use, and took a whole line above the
        // buttons (owner, Mi Box: "se senza data non lo scriverei"). Ended or cancelled series and real dates stay.
        if (!strcmp(agLinha, i18n("Sem data anunciada para o próximo episódio")) ||
            !strcmp(agLinha, i18n("Em produção · sem data anunciada"))) agLinha[0] = 0; }
    else if (ciAg && !strcmp(ciAg->tipo, "movie") && temLembrar())
      snprintf(agLinha, sizeof agLinha, "%s", rotuloLembrar()); }
  float yEstado = yTopo0 - NV_DETW_GAP_RETOM;
  float yRetom = yEstado, yAgenda = yEstado;
  if (temRetom > 0.0f) { yEstado -= NV_DETW_RETOM_H; yRetom = yEstado; }
  { float alvoG = agLinha[0] ? (carro ? 46.0f : NV_DETW_RETOM_H) : 0.0f;
    if (snapA) agVis = alvoG;
    else { agVis += (alvoG - agVis) * (1.0f - expf(-dtA / 90.0f));
           if (fabsf(alvoG - agVis) < 0.5f) agVis = alvoG; } }
  if (agLinha[0] || agVis > 0.0f) { yEstado -= agVis; yAgenda = yEstado; }
  const float fAgenda = agLinha[0] ? fminf(1.0f, agVis / (carro ? 46.0f : NV_DETW_RETOM_H)) : 0.0f;

  // It rises a few pixels as it enters: this continues the motion of the art instead of appearing ready in place. `desloc` is the document's scroll.
  float sobe = (1.0f - a) * 26.0f + desloc;
  yMeta1 += sobe; ySin += sobe; yClasse += sobe;   // Casa (2026-12-15): item 52
  yRetom += sobe; yAgenda += sobe; yAcoes += sobe; yEstado += sobe;
  const float yTopo = yTopo0 + sobe;

  // --- logo -----------------------------------------------------------------
  // The logo is drawn 261 wide, but the source art usually comes in much bigger; a cap of 960 would be enough, but when the same art also serves the hero the item is
  // promoted, which is why it goes through the same path.
  // tex_obter_larg with the width the logo OCCUPIES, and not tex_obter (the generic cap): with the single URL of artehero_url_logo_larg, the open card has already decoded
  // this same file at ~370 px, and the cache only delivers a smaller texture while it reprocesses if that texture is at least half the request. Asking for the cap, the logo
  // vanished for an instant when the title opened; asking for the real width, it appears at once and is swapped for the sharp one right after.
  titulo_tempo_logo(&detalheTempo, "detalhe", arqLogo, texLogo, 0);
  if (a > 0.05f) titulo_tempo_info(&detalheTempo, "detalhe", ci, 0);
  // Casa (2026-12-18): with only the schedule line, the logo's base slides with it, state gap included.
  float kEstado = temRetom > 0.0f ? 1.0f : fminf(1.0f, agVis / (carro ? 46.0f : NV_DETW_RETOM_H));
  float baseLogo = yTopo - kEstado * (yTopo - (yEstado + agVis) + (temRetom > 0.0f ? 0.0f : (carro ? 46.0f : NV_DETW_RETOM_H)))
                   - NV_DETW_LOGO_GAP;
  float espacoLogo = baseLogo - 110.0f - (!nomeAbaixo ? hNome : 0);
  if (espacoLogo < 0) espacoLogo = 0;
  static char  logoVisto[600];
  static Uint32 logoDesde;
  float aLogo = a;
  // Casa (2026-12-18): the written name that stood in for a logo still loading fades out while the logo fades in
  // (260 ms), at the place it had, instead of vanishing one frame before the logo starts from zero.
  static char nomeFbDe[600]; static float yNomeFb; static int idxNomeFb = -1; static Uint32 tNomeFb;
  float fLogoEntra = 1.0f;
  if (texLogo) {
    if (!arqLogo || strcmp(logoVisto, arqLogo)) {
      snprintf(logoVisto, sizeof logoVisto, "%s", arqLogo ? arqLogo : "");
      logoDesde = SDL_GetTicks();
    }
    { float f = (float)(SDL_GetTicks() - logoDesde) / 260.0f;
      if (f < 1.0f) { fLogoEntra = f < 0.0f ? 0.0f : f; aLogo *= fLogoEntra; } }
  } else logoVisto[0] = 0;
  morphLogo.w = 0.0f;
  if (texLogo) {
    float asp = tex_aspecto(arqLogo);
    if (asp <= 0.0f) asp = 2.5f;
    // HEIGHT SETTLES SMOOTHLY: the logo's space depends on what is stacked beneath it (synopsis, friends, resume, schedule). When one of these lines appeared or vanished, the
    // logo changed size in one frame ("cresce do nada", owner, 05/10). Now it chases the target, like the height of the synopsis.
    static float hLogoVis;
    static Uint32 hLogoTick;
    static char hLogoDe[600];
    float hAlvo = fminf(NV_DETW_LOGO_H, espacoLogo);
    { Uint32 agoraL = SDL_GetTicks();
      float dtL = hLogoTick ? (float)(Uint32)(agoraL - hLogoTick) : 0.0f;
      hLogoTick = agoraL;
      if (dtL > 100.0f) dtL = 100.0f;
      if (strcmp(hLogoDe, arqLogo) || hLogoVis <= 0.0f || anim_politica_reduzida) hLogoVis = hAlvo;
      else {
        hLogoVis += (hAlvo - hLogoVis) * (1.0f - expf(-dtL / 90.0f));
        if (fabsf(hAlvo - hLogoVis) < 0.5f) hLogoVis = hAlvo;
      }
      snprintf(hLogoDe, sizeof hLogoDe, "%s", arqLogo); }
    float h = hLogoVis, w = h * asp;
    if (w > larguraLogoHero()) { w = larguraLogoHero(); h = w / asp; }
    GfxRect r = { NV_DETW2_X, baseLogo - h, w, h };
    gfx_tex_aspect_atual = 0.0f;   // the logo already comes in the right proportion
    morphLogo = r;
    // BLACK LOGO BECOMES WHITE. TMDB serves the same mark in a light and a dark version and does NOT say which is which: there is no field for it, and the ranking of the web app
    // itself sorts only by language and rating. When the dark one is picked, it appears black on a dark backdrop and the title disappears from the screen: that is what happened
    // with "The Invite".
    //
    // The decision is by MEASURE, not by a fixed rule: tex_luminancia returns the average of the opaque pixels, calculated once on the decode thread. Only the really dark art is
    // tinted; a light logo or a COLOURED one (the gold, the red) passes through GFX_TEXTO untouched, because flattening it to white would be trading one defect for another.
    //
    // -1 = still loading: treated as light and not tinted. Erring on the side of not touching the art is right while it is not known.
    { GfxModo m = tex_marca_escura(arqLogo) ? GFX_MARCA : GFX_TEXTO;
      if (r.w > 0 && r.h > 0) {
        gfx_rect(r, texLogo, m, 0, 0, 0, 0.0f, 1, 1, 1, aLogo);
        titulo_tempo_logo(&detalheTempo, "detalhe", arqLogo, texLogo, aLogo > 0.05f);
      } }
  } else if (nome && !nomeAbaixo) {
    // Casa (2026-12-18): big name standing on the logo's base (nomeGrandeDesenhar).
    yNomeFb = baseLogo;
    snprintf(nomeFbDe, sizeof nomeFbDe, "%s", arqLogo ? arqLogo : "");
    idxNomeFb = idx; tNomeFb = SDL_GetTicks();
    (void)nomeGrandeDesenhar(nome, NV_DETW2_X, yNomeFb, a);
  }
  // Only when the name stood there a moment before the logo began (not a stale record from an earlier visit).
  if (texLogo && !nome && fLogoEntra < 1.0f && idxNomeFb == idx && arqLogo && !strcmp(nomeFbDe, arqLogo)
      && (Uint32)(logoDesde - tNomeFb) < 150u && !anim_politica_reduzida)
    (void)nomeGrandeDesenhar(tituloDe(idx), NV_DETW2_X, yNomeFb, a * (1.0f - fLogoEntra));
  else if (texLogo && fLogoEntra >= 1.0f) idxNomeFb = -1;

  // --- buttons ---------------------------------------------------------------
  // In FLOW, with 24px between neighbours, not the 63 that came from the web. MEASURED on the device: pill 96..417, circles centred at 488.5 and 608.5 (step 120, diameter 96),
  // which gives a gap of 23.5 and 24. The circles are 96 and not 84, and sit 1px taller than the pill (511..606 against 512..606), which in practice is the same vertical centre,
  // and that is how they are aligned here.
  //
  // Two states of the label, measured: "Retomar T2E3" when there is progress, "Reproduzir" when there is none. (The web has a third, "Proximo T2E4", which comes from the next unwatched
  // episode: the native catalog does not keep which episodes have been seen, so this state had no source.)
  // THREE states, like the web: "Retomar TxEy" (in progress), "Próximo TxEy" (first unwatched) and "Reproduzir" (never opened). The third state was taken as impossible here; it has
  // been possible since extras_ep_visto exists.
  char rot[48];
  int retomando = 0;
  { int t = 0, e = 0, de = 0;
    if (ehSerie() && episodioAlvo(&t, &e, &de) && t >= 0 && e > 0 && de >= 2)
      // i18n IN THE FORMAT AND IN THE WORD. The assembled sentence never matches a key (see idioma.h), so translating only in the drawing left "Retomar T1E1" in Portuguese with the interface
      // in English: issue #12. The T/E changes too: in English the abbreviation is S/E.
      { snprintf(rot, sizeof rot, i18n("%s T%dE%d"),
                 i18n(de == 2 ? "Retomar" : "Próximo"), t, e);
        retomando = de == 2; }
    else { snprintf(rot, sizeof rot, "%s",
                    det_rotulo_primario(ci ? ci->progresso : 0, ajustes_cw_concluido()));
           retomando = !ehSerie(); } }
  // Resuming with progress: the track on the button and, in place of "Retomar", the time left, like the Apple TV app ("1 h 51 min"). A series keeps the TxEy in front. With no known
  // duration, the label stays as it was.
  primarioPct = -1; primarioDir[0] = 0; primarioRef[0][0] = primarioRef[1][0] = 0;
  if (retomando && ci && ci->progresso > 0 && ci->progresso < 100) {
    int total = durMin;   // series: the episode's duration from the sheet ("54 min")
    primarioPct = ci->progresso;
    if (!(ajustes_home_opera() && !detalheRetrato())) {
      char tf[32];
      int t = 0, e = 0, de = 0;
      snprintf(primarioRef[0], sizeof primarioRef[0], "%s", rot);
      desc_duracao_min(179, tf, sizeof tf);
      if (!ehSerie()) snprintf(primarioRef[1], sizeof primarioRef[1], "%s", tf);
      else if (episodioAlvo(&t, &e, &de) && t >= 0 && e > 0) {
        char ep[16];
        snprintf(ep, sizeof ep, i18n("T%dE%d"), t, e);
        snprintf(primarioRef[1], sizeof primarioRef[1], "%s · %s", ep, tf);
      }
    }
    if (total > 0) {
      int falta = (total * (100 - ci->progresso) + 99) / 100;
      char tf[32];
      desc_duracao_min(falta > 0 ? falta : 1, tf, sizeof tf);
      if (ajustes_home_opera() && !detalheRetrato()) {
        // Casa (2026-12-18): Opera keeps "Riprendi S1E6" (or the film's label) on the left and puts the time left on the right.
        if (falta < 1) falta = 1;
        if (falta < 60) snprintf(primarioDir, sizeof primarioDir, i18n("%dmin Restantes"), falta);
        else if (falta % 60) snprintf(primarioDir, sizeof primarioDir, i18n("%dh %dmin Restantes"), falta / 60, falta % 60);
        else snprintf(primarioDir, sizeof primarioDir, i18n("%dh Restantes"), falta / 60);
      } else if (ehSerie()) {
        int t = 0, e = 0, de = 0;
        if (episodioAlvo(&t, &e, &de) && t >= 0 && e > 0) {
          char ep[16];
          snprintf(ep, sizeof ep, i18n("T%dE%d"), t, e);
          snprintf(rot, sizeof rot, "%s · %s", ep, tf);
        }
      } else snprintf(rot, sizeof rot, "%s", tf);
    }
  }

  float bxFimBotoes = NV_DETW2_X;   // Casa (2026-12-18): where the buttons row ends (source summary, GitHub #9)
  { float cyBtn = yAcoes + NV_DETW2_BTN_H * 0.5f;
    int nb = 0, n = nBotoes();
    // Switching title with the focus on the last circle of a FILM would fall into a series and leave `botao` = 3 in a row of 3 buttons: none would appear focused, and OK would find no
    // action. It is fixed here, in the drawing, since every frame passes through it.
    if (botao >= n) botao = n - 1;
    float bx = NV_DETW2_X;
    GfxRect rp = heroAcaoRect(&bx, &cyBtn, larguraPrimario(rot), NV_DETW2_BTN_H);
    desenhaBotao(rp, rot, 0, nivel == 0 && botao == nb, a);
    if (nivel == 0 && !focoAmigos && botao == nb) desenhaBarraHold(rp, SDL_GetTicks(), a, 0);
    player_morph_de(morphLogo, rp);   // A3: o morph da abertura parte daqui
    primarioPct = -1; primarioDir[0] = 0;   // the other buttons have no track
    primarioRef[0][0] = primarioRef[1][0] = 0;
    if (a > 0.3f) ponteiro_alvo(rp.x, rp.y, rp.w, rp.h, ponteiroDetalhe, NULL, -1, nb);
    bx += det_avanco(rp.w, nivel == 0 && botao == nb, (ajustes_home_opera() && !detalheRetrato()) ? 1.0f : NV_DETW2_FOCO_SX, NV_DETW2_BTN_GAP); nb++;   // Casa (2026-12-18): Opera bar does not grow
    if (temInicio()) {
      // "Assistir do comeco" entre o primario e os circulares (issue #46).
      const char *rotIni = i18n("Assistir do começo");
      int selIni = nivel == 0 && botao == nb;
      GfxRect rs = { bx, cyBtn - NV_DETW2_BTN_H * 0.5f,
                     larguraSecundario(rotIni), NV_DETW2_BTN_H };
      if (detalheRetrato()) rs = heroAcaoRect(&bx, &cyBtn, rs.w, rs.h);
      desenhaSecundario(rs, rotIni, selIni, a);
      if (a > 0.3f) ponteiro_alvo(rs.x, rs.y, rs.w, rs.h, ponteiroDetalhe, NULL, -1, nb);
      bx += rs.w + NV_DETW2_BTN_GAP; nb++;
    }
    if (temLembrar()) {
      const CatItem *ciL = cat_item(idx);
      int foc = nivel == 0 && botao == nb;
      float ext = foc ? det_foco_extra(NV_DETW2_CIRC, NV_DETW2_FOCO_SY) : 0.0f;
      bx += ext;
      GfxRect rs = { bx, cyBtn - NV_DETW2_CIRC * 0.5f,
                     NV_DETW2_CIRC, NV_DETW2_CIRC };
      if (detalheRetrato()) rs = heroAcaoRect(&bx, &cyBtn, rs.w, rs.h);
      desenhaLembrete(rs, ciL && agenda_lembrete(ciL->imdb),
                      nivel == 0 && botao == nb, a);
      if (a > 0.3f) ponteiro_alvo(rs.x, rs.y, rs.w, rs.h, ponteiroDetalhe, NULL, -1, nb);
      bx += det_avanco(NV_DETW2_CIRC, nivel == 0 && botao == nb, NV_DETW2_FOCO_SY, NV_DETW2_BTN_GAP); nb++;
    }
    for (; nb < n; nb++) {
      int foc = nivel == 0 && botao == nb;
      float ext = foc ? det_foco_extra(NV_DETW2_CIRC, NV_DETW2_FOCO_SY) : 0.0f;
      bx += ext;   // the focused circle grows both ways: keep the gap on its left too
      GfxRect rc = { bx, cyBtn - NV_DETW2_CIRC * 0.5f,
                     NV_DETW2_CIRC, NV_DETW2_CIRC };
      if (detalheRetrato()) rc = heroAcaoRect(&bx, &cyBtn, rc.w, rc.h);
      desenhaBotao(rc, NULL, acaoEm(nb), foc, a);
      if (acaoEm(nb) == ACAO_MAIS) maisAncora = rc;
      if (acaoEm(nb) == ACAO_REACAO) { polAncBotao = rc; polTemBotao = 1; }   // Casa (2026-12-15): item 50, the chooser's anchor
      if (a > 0.3f) ponteiro_alvo(rc.x, rc.y, rc.w, rc.h, ponteiroDetalhe, NULL, -1, nb);
      bx += NV_DETW2_CIRC + ext + NV_DETW2_BTN_GAP;
    }
    bxFimBotoes = bx;
  }

  // Casa (2026-12-18): GitHub #9, the compact source summary. Landscape only, shown only while the early search has a
  // list with sources for the focused target.
  // Casa (2026-12-18): not in Opera, where it follows the quality marks on the badge line (see temClasse), left aligned
  // with the rest of the column: on top right it read as a stray label (owner, Mi Box).
  // Casa (2026-12-18): owner, off by default (Settings > Title page > Source summary), and drawn as pills when on.
  // Casa (2026-12-18, later): Mi Box, The Diplomat: in that slot the pills sat on the bottom of a low logo. Every layout now
  // draws them in the badge line after the quality marks (see below), so this slot is off.
  if (0 && !detalheRetrato() && !ajustes_home_opera() && ajustes_resumo_fontes()) {
    const char *rs = resumoDasFontes(ci);
    static Uint32 rsEm; static char rsAntes[8];
    // Casa (2026-12-18): fade only between empty and filled, not when a digit changes (review).
    if ((!rs[0]) != (!rsAntes[0])) { rsAntes[0] = rs[0]; rsEm = SDL_GetTicks(); }
    if (rs[0]) {
      // Casa (2026-12-18): Mi Box, The Diplomat: the box at the end of the text column never showed on a series page, the
      // wide resume button already passes it. Now it sits in the state slot right ABOVE the buttons (the resume text lives
      // inside its button, so that slot is empty on the right), in a fixed box that ends where the buttons end. Skipped
      // when the schedule line in the same slot would reach it.
      const float wBox = 520.0f;   // Casa (2026-12-18): two pills fit (was 420 for one line of text)
      float xBox = bxFimBotoes - NV_DETW2_BTN_GAP - wBox;
      float ySlot = yAcoes - NV_DETW_GAP_RETOM - NV_DETW_RETOM_H;
      int livre = xBox >= NV_DETW2_X + 200.0f;
      if (livre && agLinha[0] && fabsf(yAgenda - ySlot) < NV_DETW_RETOM_H) {
        // Casa (2026-12-18): with Lembrar focused that slot shows the long reminder legend instead of agLinha (review).
        if (nivel == 0 && temLembrar() && acaoEm(botao) == ACAO_LEMBRAR) livre = 0;
        else livre = NV_DETW2_X + (float)txt_largura(TXT_CAPTION, agLinha) + 48.0f <= xBox;
      }
      if (livre) {
        float fr = anim_politica_reduzida ? 1.0f : (float)(Uint32)(SDL_GetTicks() - rsEm) / DET_TROCA_MS;
        if (fr > 1.0f) fr = 1.0f;
        (void)pilulasFontes(rs, xBox, ySlot + NV_DETW_RETOM_H * 0.5f, xBox + wBox, 0.0f, a * fr);
      }
    }
  }

  // --- FRIENDS ISLAND, right below the buttons ----------------------------------
  if (temAmg) {
    const float aBloco = a;
    float a = aBloco * fAmg;   // Casa (2026-12-18): fades in as its room opens (see fAcima)
    static const float ANEL[3] = { 0.075f, 0.08f, 0.095f };
    // Casa (2026-12-18): anchored above the synopsis (the same place once settled), so it stays still while the
    // buttons above slide for a late caption, instead of jumping down and riding up with them.
    float y0 = ySin - NV_DETW2_GAP_ACOES - hAmg + NV_DETW_AMIGOS_GAP;
    float d = 52.0f, pad = (NV_DETW_AMIGOS_H - d) * 0.5f;
    int foc = nivel == 0 && focoAmigos && !(sobMenu && ajustes_home_nuviofy());   // Casa (2026-12-13): see desenhaBotao
    char l1[200], l2[220];
    TxtLinha t1, t2;
    float pw, larg, tintaF = ajustes_acento_tinta(NULL, NULL, NULL);
    int c1 = foc ? (int)(tintaF * 255.0f) : 255, c2 = foc ? (int)(tintaF * 255.0f * 0.85f) : 179;
    int nr = amg.n < 3 ? amg.n : 3, ut, ue;
    // USEFUL information and not just "viu" (owner, 06/10/2026): who recommended, what they thought, how far they went. And below, what did not fit in the headline.
    ultimoEpisodio(&ut, &ue);
    amigostitulo_resumo(&amg, ut, ue, (long long)time(NULL), l1, sizeof l1, l2, sizeof l2);
    t1 = txt_linha_corta(TXT_DET_META2, l1, c1, c1, c1, 255, larguraTextoHero() - 200.0f);
    t2 = txt_linha_corta(TXT_HERO_META, l2, c2, c2, c2, 255, larguraTextoHero() - 200.0f);
    pw = d + d * 0.71f * (float)(nr - 1);
    larg = pad + pw + 18.0f + (t1.w > t2.w ? t1.w : t2.w) + 30.0f;
    { GfxRect ilha = { NV_DETW2_X, y0, larg, NV_DETW_AMIGOS_H };
      if (foc) plrui_pilula_foco(ilha, a);
      else plrui_material(ilha, NV_DETW_AMIGOS_H * 0.5f, 0, a);
      svd_amigos_pilha(ilha.x + pad, y0 + pad, d, &amg, nr, 1, ANEL, a);
      { float tx = ilha.x + pad + pw + 18.0f;
        float bloco = t1.h + 2.0f + t2.h, ty = y0 + (NV_DETW_AMIGOS_H - bloco) * 0.5f;
        txt_desenhar_alpha(t1, tx, ty, a);
        txt_desenhar_alpha(t2, tx, ty + t1.h + 2.0f, a * (foc ? 0.9f : 0.8f)); }
      if (a > 0.3f) ponteiro_alvo(ilha.x, ilha.y, ilha.w, ilha.h, ponteiroDetalhe, NULL, -1, DET_PTR_AMIGOS); } }

  // --- AGENDA line ------------------------------------------------------
  // Highlight colour, not white: it is the only line of the hero that talks about a FUTURE date, and at 3 m it needs to separate from the resume right below it without becoming
  // a second title. The text already comes translated and spelled out from agenda.c: there is no second date formatter in this file.
  if (agLinha[0]) {
    const float aBlocoG = a;
    float a = aBlocoG * fAgenda;   // Casa (2026-12-18): fades in while its room opens
    float ar, ag, ab;
    // WITH THE ALARM IN FOCUS, this line stops talking about the TITLE and starts talking about the BUTTON: its name, its state and what it actually does. It is the caption that a mute
    // circle has nowhere to put, and it lands exactly where the eye has already gone: 37px above the button that has just received focus.
    //
    // The mechanism sentence comes along on purpose. On a TV there are no notifications (neither webOS nor Tizen deliver anything to a closed app), and "Lembrar-me" on its own
    // promises a warning that does not exist. The Agenda screen already says this once; here is where the doubt is born.
    char leg[220];
    int emFoco = nivel == 0 && temLembrar() && acaoEm(botao) == ACAO_LEMBRAR;
    int ligado = 0;
    { const CatItem *ciL = cat_item(idx);
      ligado = ciL && ciL->imdb[0] && agenda_lembrete(ciL->imdb); }
    if (emFoco) {
      snprintf(leg, sizeof leg, "%s \xc2\xb7 %s", rotuloLembrar(),
               i18n(ehSerie() ? "o aviso aparece quando você abrir o app no dia" :
                    "o aviso aparece no app quando houver uma fonte"));
    } else {
      snprintf(leg, sizeof leg, "%s", agLinha);
    }
    if (carro && !emFoco) {
      TxtLinha label = txt_linha_corta(TXT_CAPTION2, leg, 232, 235, 240, 255,
                                      larguraTextoHero() - 28.0f);
      float w = label.w + 28.0f, h = 34.0f;
      // The TEXT of the badge sits on the text margin, like the logo and the synopsis (owner, 12/10/2026); the background moves 14px to the left, like the button's focus.
      GfxRect pill = {NV_DETW2_X - 14.0f, yAgenda, w, h};
      ajustes_acento(&ar, &ag, &ab);
      gfx_cor(pill, .5f, ar, ag, ab, .16f*a);
      gfx_cor((GfxRect){pill.x+1, pill.y+1, pill.w-2, pill.h-2}, .5f,
              .075f, .08f, .095f, .76f*a);
      txt_desenhar_alpha(label, pill.x + 14.0f,
                        pill.y + (h-label.h)*.5f, a);
    } else {
    // ALWAYS WHITE (owner, 21/09/2026: "mantenha o texto sempre em branco"). It was the highlight colour: pink on orange gravel does not read.
    ar = ag = ab = 1.0f;
    (void)ligado;
    { TxtLinha l = txt_linha_corta(TXT_CAPTION, leg, (int)(ar * 255.0f + 0.5f),
                                   (int)(ag * 255.0f + 0.5f),
                                   (int)(ab * 255.0f + 0.5f), 255,
                                   larguraTextoHero());
      txt_desenhar_alpha(l, NV_DETW2_X, yAgenda + (NV_DETW_RETOM_H - l.h) * 0.5f, a); }
    }
  }

  // A confirmed foreign image keeps its localized caption after actions.
  // Reserve it even before decode; missing artwork uses the complete name
  // in the artwork slot, without truncating it.
  if (nomeAbaixo)
    txt_bloco(TXT_DET_META2, nome, 255, 255, 255, NV_DETW2_X,
               yAcoes + NV_DETW2_BTN_H + hAcoesExtra + 16.0f, larguraLogoHero(), 34, a * fNomeAb, 0);

  // --- sinopse --------------------------------------------------------------
  { float f = 1.0f;
    if (sinTrocaDesde) {
      f = (float)(Uint32)(agoraH - sinTrocaDesde) / DET_TROCA_MS;
      if (f >= 1.0f) { f = 1.0f; sinTrocaDesde = 0; }
      else f = revela_saida(f);
    }
    if (f < 1.0f) {   // what leaves fades beneath what enters
      if (sinAnt[0]) sinopse_bloco_corta(TXT_DET_SIN, sinAnt, 255, 255, 255, NV_DETW2_X, ySin,
                               larguraTextoHero(), NV_DETW2_LD_SIN, a * (1.0f - f),
                               DET_SIN_LINHAS);   // Casa (2026-12-15): item 53, four lines
      else esqueletoSinopse(NV_DETW2_X, ySin, a * (1.0f - f));
    }
    if (sin) sinopse_bloco_corta(TXT_DET_SIN, sin, 255, 255, 255, NV_DETW2_X, ySin,
                       larguraTextoHero(), NV_DETW2_LD_SIN, a * f,
                       DET_SIN_LINHAS);   // Casa (2026-12-15): item 53, four lines
    else if (esqSin) esqueletoSinopse(NV_DETW2_X, ySin, a * f); }

  // --- meta line 1: genres • genres  ·  year  ·  [IMDb] rating ---------------
  //
  // One line only, in the device's order. The IMDb badge goes HERE, at the end of the groups, and not stuck to the right edge of the screen: it was orphaned, more than 1000 px from
  // the text it belongs to, because the inherited value was NV_DETW_DIR.
  //
  // Two different separator dots, and the colour difference is what groups the line: see desenhaPonto.
  const float aHero = a;
  if (detalheRetrato()) gfx_recorte(96, 0, larguraTextoHero(), NV_TELA_H);
  float fMeta = 1.0f;
  { const char *g0 = generoDe(idx);
    int vazia = !ano[0] && !(ci && ci->nota > 0) &&
                !(g0 && strstr(g0, "\xc2\xb7"));
    if (vazia && chegando && gateAberto) metaEsqVisto = 1;
    if (!vazia && metaEsqVisto) { metaEsqVisto = 0; metaChegouEm = agoraH ? agoraH : 1u; }
    if (metaChegouEm) {
      fMeta = (float)(Uint32)(agoraH - metaChegouEm) / DET_TROCA_MS;
      if (fMeta >= 1.0f || anim_politica_reduzida) { fMeta = 1.0f; metaChegouEm = 0; }
      else fMeta = revela_saida(fMeta);
    }
    if (vazia && chegando) {
      float yb = yMeta1 + (NV_DETW2_M1_H - 22.0f) * 0.5f;
      esqueletoTexto(NV_DETW2_X, yb, 230.0f, 22.0f, aHero);
      esqueletoTexto(NV_DETW2_X + 254.0f, yb, 96.0f, 22.0f, aHero);
    } else if (fMeta < 1.0f) {
      float yb = yMeta1 + (NV_DETW2_M1_H - 22.0f) * 0.5f;
      esqueletoTexto(NV_DETW2_X, yb, 230.0f, 22.0f, aHero * (1.0f - fMeta));
      esqueletoTexto(NV_DETW2_X + 254.0f, yb, 96.0f, 22.0f, aHero * (1.0f - fMeta));
    } }
  // Casa (2026-12-18): THE LINE APPEARS WHOLE OR NOT AT ALL (owner, Mi Box: it sometimes "built itself left to right like a
  // typewriter", the same defect the player once had). Each piece is its own text line, and when the rasteriser's budget
  // for the frame runs out (text.c, a late field, a cache eviction) the pieces landed one frame after the other, left to
  // right. The text gate (textogate.h) only covers the page's opening. Here every frame first draws the line invisibly,
  // which asks for its textures, and draws it for real only when none was refused. In Opera the line also waits up to
  // 0.8 s for the rating, so the thumb never arrives after the genres and pushes them right.
  int pendM0 = txt_pendentes;
  static int metaIdxVisto = -1, metaMostrou; static Uint32 metaIdxEm, metaMostraEm;
  static int genAntes = -1; static Uint32 genTardeEm;   // Casa (2026-12-18): -1 not decided, 1 genres in front, 0 late (at the end)
  static char genVisto[160];   // Casa (2026-12-18): the genres as first shown on this page (see below)
  if (metaIdxVisto != idx) { metaIdxVisto = idx; metaIdxEm = agoraH; metaMostrou = 0; genAntes = -1; genTardeEm = 0; genVisto[0] = 0; }
  // Casa (2026-12-18): it waits for the thumb's average now (polegarAberto), which freezes once the rating trips are over.
  const int esperaNota = metaAcima && polegarAberto() <= 0 && (Uint32)(agoraH - metaIdxEm) < 800u;   // short: an unrated title must not leave the row blank
  // Gate only until the line has shown once for this title: a late field afterwards must not blink the whole line.
  for (int passeM = metaMostrou ? 1 : 0; passeM < 2; passeM++) {
  {
    float fMostra = !metaMostrou ? 0.0f : (anim_politica_reduzida || !metaAcima) ? 1.0f
                  : fminf(1.0f, (float)(Uint32)(agoraH - metaMostraEm) / DET_TROCA_MS);
    float a = passeM == 0 ? NV_TXTGATE_AQUECER : aHero * fMeta * fMostra;   // o texto de meta entra esvanecendo quando chega
    float x = NV_DETW2_X, yc = yMeta1 + NV_DETW2_M1_H * 0.5f;
    const CatItem *badgeItem=cat_item(idx);
    if(badgeItem)x+=badges_desenhar(badges_provedor(badgeItem->provNome),x,yc-14,150,28,a);
    int algo = 0;
    float fPrimoPonto = 1.0f;   // Casa (2026-12-18): the dot after a badge still fading in fades with it
    // Casa (2026-12-18): Opera opens the line with Debrid Stream's green thumb and percentage (desenhaSeloImdb).
    if (ajustes_home_opera() && !detalheRetrato()) {
      const int nOp = polegarAberto();   // Casa (2026-12-18): the average, not IMDb alone
      // Casa (2026-12-18): the rating often lands after the line is already on screen (MDBList); the genres
      // then slide 90 ms to their new place and the badge fades in, instead of jumping ~100 px in one frame.
      static float wImdbVis; static int imdbIdx = -1; static Uint32 imdbTick;
      // Casa (2026-12-18, later): owner's rule "nothing moves": while the average can still land the slot is FIXED at
      // the width of "100%" and the thumb fades in there; the slide is left only for a title whose rating trips end
      // with nothing at all (the empty slot closes).
      const CatItem *ciOp = cat_item(idx);
      const int slotOp = nOp > 0 || (ciOp && polegar_espera(ciOp->imdb, extras_notas_prontas(), SDL_GetTicks()));
      static Uint32 opVisto;
      const float wAlvo = slotOp ? 34.0f + 14.0f + (float)txt_largura(TXT_DET_BOTAO, "100%") : 0.0f;
      const Uint32 agoraI = SDL_GetTicks();
      float dtI = imdbTick ? (float)(Uint32)(agoraI - imdbTick) : 100.0f;
      imdbTick = agoraI;
      if (dtI > 100.0f) dtI = 100.0f;
      if (imdbIdx != idx) opVisto = nOp > 0 ? 1u : 0u;   // already there on opening: shown with the line
      if (nOp > 0 && !opVisto) opVisto = agoraI ? agoraI : 2u;
      if (imdbIdx != idx || fMeta < 0.999f || anim_politica_reduzida || dtI >= 100.0f) wImdbVis = wAlvo;
      else { wImdbVis += (wAlvo - wImdbVis) * (1.0f - expf(-dtI / 90.0f));
             if (fabsf(wAlvo - wImdbVis) < 0.5f) wImdbVis = wAlvo; }
      imdbIdx = idx;
      if (nOp > 0) { fPrimoPonto = fminf(1.0f, wImdbVis / fmaxf(wAlvo, 1.0f));
                     if (opVisto > 1u && !anim_politica_reduzida && fMeta >= 0.999f)
                       fPrimoPonto *= fminf(1.0f, (float)(Uint32)(agoraI - opVisto) / DET_TROCA_MS);
                     desenhaSeloImdbP(x, yc, nOp, a * fPrimoPonto, 1); algo = 1; }
      else if (slotOp) { fPrimoPonto = 0.0f; algo = 1; }   // the dot after the empty slot is placed now and fades in with the thumb
      x += wImdbVis;
    }
    // GENRES without the first field. `genero` comes from the catalog as "Programa de TV · Ação · Aventura", and the first segment is always the TYPE (see catalogo.c:539). The reference
    // does not show it on the meta line, only the genres. Each one becomes its own segment, with the "•" between them.
    // Casa (2026-12-18): the genres keep this place only if they were known when the line first showed. When they arrive
    // later (Report: the TMDB sheet lands ~10 s after the page) they used to push the year and the ratings ~250 px to the
    // right; now they fade in at the END of the line and nothing already on screen moves (see desenhaGenerosMeta).
    const char *g = generoDe(idx);
    const int temGen = g && strstr(g, "\xc2\xb7");
    // Casa (2026-12-18): once on screen the genres keep their first text. The TMDB translation lands seconds later
    // ("Drammatico" became "Dramma" on Gomorrah) and the shorter word slid the year and the ratings ~45 px left.
    if (temGen && metaMostrou && genAntes == 1 && !genVisto[0]) snprintf(genVisto, sizeof genVisto, "%s", g);
    if (temGen && genVisto[0]) g = genVisto;   // late genres sit at the end of the line, so they may still be translated
    if (temGen && genAntes != 0)
      desenhaGenerosMeta(g, &x, &algo, yc, a, &fPrimoPonto, NV_DETW2_X + larguraTextoHero() - 260.0f);
    // YEAR. On a series the reference writes "2023-" and on a film the full date; the catalog only keeps the year in both cases (descoberta.c strips the trailing dash of the series on
    // purpose), so the year comes out. Empty when the metadata has not arrived yet, and then the whole group disappears, with no fallback value.
    if (ano[0]) {
      if (algo) { desenhaPonto(x + NV_DETW2_SEP, yc, 0.502f, a * fPrimoPonto);    // 128; Casa (2026-12-18): first dot fades with the thumb
                  fPrimoPonto = 1.0f;
                  x += NV_DETW2_SEP * 2 + NV_DETW2_PONTO_D; }
      TxtLinha la = txt_linha(TXT_DET_META_FORTE, ano, 255, 255, 255, 255);
      txt_desenhar_alpha(la, x, yc - la.h * 0.5f, a);
      x += la.w; algo = 1;
    }
    // RUNTIME only on FILM: on a series the field is the season count, which the tabs right below already show.
    if (!ehSerie() && dur[0]) {
      if (algo) { desenhaPonto(x + NV_DETW2_SEP, yc, 0.502f, a * fPrimoPonto);
                  fPrimoPonto = 1.0f;
                  x += NV_DETW2_SEP * 2 + NV_DETW2_PONTO_D; }
      TxtLinha ld = txt_linha(TXT_DET_META_FORTE, dur, 255, 255, 255, 255);
      txt_desenhar_alpha(ld, x, yc - ld.h * 0.5f, a);
      x += ld.w; algo = 1;
    }
    // RATINGS ON THE LINE: the sources the person picked in Ajustes > Notas for the title, each one with the mark and the scale of its own site (IMDb 7,8; Rotten Tomatoes 87%; Metacritic
    // in a coloured square). By default they are the usual ones: IMDb, Rotten Tomatoes, Trakt. When the line does not fit, the least important go first (notasfontes.c): it never overflows.
    // Casa (2026-12-18): not in Opera, whose line carries only the thumb and percentage drawn above.
    if (!(ajustes_home_opera() && !detalheRetrato())) { NotasPlano plano;
      float pontoW = NV_DETW2_SEP * 2 + NV_DETW2_PONTO_D;
      // Casa (2026-12-18): the line opens with the green thumb and percentage, as on the home hero ("il pollicione stile
      // Netflix", owner, Grifters on the Mi Box). It is the AVERAGE of the ratings (polegarAberto) and the only one by
      // default; the sources the person turns on in Settings (IMDb, Trakt, Rotten Tomatoes...) keep their marks after it.
      // Drawn whole or not at all, like every item of the line.
      // Casa (2026-12-18): the thumb owns a FIXED slot (the width of "100%") from the first frame, and fades in on
      // the spot when its average freezes: it used to land up to 2.5 s after the line and push "Sua nota" and the
      // other marks ~100 px right (owner's rule: nothing on screen moves or jumps when data arrives).
      const int nPol = polegarAberto();
      const float wSlot = larguraPolegarNota(100);
      static int polIdx = -1; static Uint32 polEm;
      if (polIdx != idx) { polIdx = idx; polEm = 0; }
      if (nPol > 0 && !polEm) polEm = agoraH ? agoraH : 1u;
      const CatItem *ciPol = cat_item(idx);
      // The slot stays only while the average may still land (polegar_espera): a title with no rating at all closes it.
      if (ciPol && (nPol > 0 || polegar_espera(ciPol->imdb, extras_notas_prontas(), SDL_GetTicks())) &&
          x + (algo ? pontoW : 0.0f) + wSlot <= NV_DETW2_X + larguraTextoHero() - 205) {
        const float fP = nPol <= 0 ? 0.0f : (anim_politica_reduzida || !metaMostrou) ? 1.0f
                       : fminf(1.0f, (float)(Uint32)(agoraH - polEm) / DET_TROCA_MS);
        if (algo) { if (fP > 0.0f) desenhaPonto(x + NV_DETW2_SEP, yc, 0.502f, a * fP);
                    x += pontoW; }
        if (fP > 0.0f) desenhaSeloImdbP(x, yc, nPol, a * fP, 1);
        x += wSlot;
        algo = 1;
      }
      notasui_planejar(&plano, notasDados()->cru,
                       NV_DETW2_X + larguraTextoHero() - x - 205,
                       algo ? pontoW : 0.0f, NULL);
      if (plano.n > 0) {
        if (algo) { desenhaPonto(x + NV_DETW2_SEP, yc, 0.502f, a);
                    x += pontoW; }
        x = notasui_desenhar_linha(&plano, x, yc, a);
        algo = 1;
      }
    }
    { char mine[96], value[24];
      // Casa (2026-12-18): same NULL window as notasDados (catalog swap while drawing): read once, then check.
      const CatItem *ciN = cat_item(idx);
      int n = ciN ? reacao_nota(ciN->imdb) : 0;
      if (n) { snprintf(value, sizeof value, "%d.%d", n / 2, n % 2 * 5); plrui_decimal(value); }
      else snprintf(value, sizeof value, "—");
      snprintf(mine, sizeof mine, "%s  %s", i18n("Sua nota"), value);
      float ar, ag, ab;
      ajustes_acento(&ar, &ag, &ab);
      x += 24;
      gfx_icone((GfxRect){x, yc - 10, 20, 20}, "pl_star", ar, ag, ab, a);
      x += 28 + plrui_kicker(mine, x + 28, yc - 9, 208, 195, 181, a);   // Casa (2026-12-18): advance past it, the progress drew on top
      algo = 1;
    }
    // HOW MUCH OF THE SERIES YOU HAVE ALREADY SEEN, at the end of the meta line.
    //
    // It stays HERE and not in the state block right above the buttons, because that talks about the NEXT STEP ("Retomada disponivel 42%", "Proximo episodio T3E9") and this talks about
    // the WORK, like the year and the ratings beside it. They are two subjects, and the hero already stacks too many lines.
    //
    // NO EXTRA REQUEST: both counters come from the top of the same /shows/<id>/progress/watched response that the "watched" mark on the episode card already downloads. See extras_progresso_serie.
    //
    // IT DOES NOT APPEAR when the history has not arrived yet, nor when the series has not premiered: 0% there would be a claim about nothing, and Trakt's denominator ("aired") already
    // discounts what has yet to air. Nor does it appear on a film, where the question is different and the resume bar already answers it.
    if (ehSerie()) {
      int vis = 0, exib = 0;
      if (extras_progresso_serie(&vis, &exib)) {
        char pct[48];
        int p100 = (vis * 200 + exib) / (exib * 2);   // arredonda, sem float
        snprintf(pct, sizeof pct, i18n("%d%% assistido · %d de %d"),
                 p100, vis, exib);
        { TxtLinha lp = txt_linha(TXT_DET_SIN, pct, 179, 179, 179, 255);
          if (x + NV_DETW2_SEP * 2 + NV_DETW2_PONTO_D + lp.w
              <= NV_DETW2_X + larguraTextoHero()) {
            desenhaPonto(x + NV_DETW2_SEP, yc, 0.502f, a);
            x += NV_DETW2_SEP * 2 + NV_DETW2_PONTO_D;
            txt_desenhar_alpha(lp, x, yc - lp.h * 0.5f, a);
            x += lp.w;
          } }
      }
    }
    // Casa (2026-12-18): late genres (see above), fading in after everything that was already there.
    if (temGen && genAntes == 0) {
      int algoG = algo; float primo = 1.0f;
      if (!genTardeEm) genTardeEm = agoraH ? agoraH : 1u;
      float fg = anim_politica_reduzida ? 1.0f : fminf(1.0f, (float)(Uint32)(agoraH - genTardeEm) / DET_TROCA_MS);
      desenhaGenerosMeta(g, &x, &algoG, yc, a * fg, &primo, NV_DETW2_X + larguraTextoHero());
    }
    // Casa (2026-12-18): see the gate above the loop: after the invisible pass, the visible one only when the whole
    // line exists (and, in Opera, its rating has arrived or 0.8 s went by).
    if (passeM == 0) {
      if (txt_pendentes != pendM0 || esperaNota) break;
      if (!metaMostrou) { metaMostrou = 1; metaMostraEm = agoraH; genAntes = temGen; }
    }
  } }

  // Casa (2026-12-15): item 52, the age badge and the parents guide warnings (see temClasse), now GRAPHIC (owner's approved
  // preview): the text pill "TV-MA (US)" and the line of words gave way to a circle badge and one icon per descriptor
  // (seloDesenhar). Same timing rules as the pill: the warnings wait for the badge while the TMDB sheet is still on the way,
  // so a late badge never slides them to the right, and the line appears with the hero, with no fade of its own.
  if (temClasse) {
    float a = aHero * kClasse;   // Casa (2026-12-18): GitHub #15, fades in as the carousel card becomes the page (1 elsewhere)
    const char *cert = extras_ficha_classificacao();
    // Casa (2026-12-15): one source at a time: the catalogue code ("R") only once the TMDB sheet has failed to give one.
    if ((!cert || !cert[0]) && !extras_carregando() && ci->classificacao[0]) cert = ci->classificacao;
    // Casa (2026-12-17): Reddit asked to hide the age badge (Settings > Title page > Age badge). The icons keep their own switch.
    if (!ajustes_selo_idade()) cert = NULL;
    unsigned mascara = 0;
    // Casa (2026-12-15): the icons follow only Settings > Title page > Content icons (not the player's rating switch); with them
    // off the line keeps its height (reserved by type, see temClasse) and the age badge stays.
    if (ajustes_selo_icones() && parental_e_de(ci->imdb) &&
        ((cert && cert[0]) || !extras_carregando())) {
      const char *rot[PG_MAX];
      int i, np = parental_n();
      if (np > PG_MAX) np = PG_MAX;
      for (i = 0; i < np; i++) rot[i] = parental_rotulo(i);
      mascara = seloidade_desc_mascara(rot, np);
    }
    // Casa (2026-12-18): GitHub #9, the quality marks now FOLLOW the age badge and the icons on the left, one gap after
    // them, instead of being pushed to the right end of the line (owner, Mi Box: "spostate tutte a destra"). They are
    // drawn last, so they never move the badge or the icons; they wait for the parents guide (or 3 s) so late icons do
    // not slide in under them, and they are skipped whole when they do not fit in the text column.
    const float xFimClasse = NV_DETW2_X + larguraTextoHero();
    static char imdbVisto[24]; static Uint32 abertoEm;
    static int baixoDecidido, baixo;
    if (strcmp(imdbVisto, ci->imdb)) { snprintf(imdbVisto, sizeof imdbVisto, "%s", ci->imdb); abertoEm = SDL_GetTicks();
                                       baixoDecidido = 0; }
    int linhaPronta = !ajustes_selo_icones() || parental_e_de(ci->imdb) || SDL_GetTicks() - abertoEm > 3000u;
    // Casa (2026-12-18): the line reserves two label rows for the descriptor words; with no descriptors they stayed empty
    // under the circles and left a wide gap above the seasons (owner photo, Report). Without words the circles and marks
    // sit at the BOTTOM of the line instead, so the free room is split between above and below. The hero never moves:
    // only the circles' place changes, decided once per title when the line is ready (parents guide or 3 s), so a
    // late age badge or quality mark lands in its final place; only descriptors arriving after the timeout move it up.
    if (!baixoDecidido && linhaPronta) { baixoDecidido = 1; baixo = !mascara; }
    if (baixo && mascara) baixo = 0;   // descriptors after the 3 s timeout: their words need the room under the circles
    const float yLinha = yClasse + ((baixoDecidido && baixo) ? DET_CLASSE_H - DET_SELO_D : 0.0f);
    float xDepois = linhaPronta || !ajustes_selo_icones() ? seloDesenhar(cert, mascara, NV_DETW2_X, yLinha, xFimClasse, a)
                                                          : NV_DETW2_X;
    { uint64_t q = qualidadeDasFontes(ci);
      static uint64_t qAntes; static Uint32 qEm; static float wq;
      // Casa (2026-12-18): chips as tall as the circles (DET_SELO_D) and on their line, the art 32 px inside (owner, Mi Box:
      // the 36 px chips next to the 52 px circles looked like another family). hq stays the art height for the measure.
      const float hq = 32.0f;
      // Casa (2026-12-18): review, the width is measured once per change (an off-screen pass), not every frame.
      // For 1.5 s after a change it is measured again, while the mark art is still loading (text width until then).
      if (q != qAntes) { qAntes = q; qEm = SDL_GetTicks(); }
      if (SDL_GetTicks() - qEm < 1500u) wq = q ? badges_desenhar_selos_chip(q, -4000.0f, -4000.0f, 640.0f, DET_SELO_D, hq, 0.0f) : 0.0f;
      // Casa (2026-12-18): the quality marks are another family (technical specs, rectangles) than the content icons
      // (warnings, circles): owner, Mi Box photo, "attaccato" and "stile diverso". They now sit past the same thin divider
      // that already parts the age badge from the icons, with a wider gap, so the two groups read as two.
      int sepQ = xDepois > NV_DETW2_X;
      float xq = sepQ ? xDepois + DET_QUAL_SEP + 2.0f + DET_QUAL_SEP + 8.0f : NV_DETW2_X;
      if (q && wq > 0 && linhaPronta && xq + wq <= xFimClasse) {
        float fq = anim_politica_reduzida ? 1.0f : (float)(Uint32)(SDL_GetTicks() - qEm) / DET_TROCA_MS;
        if (fq > 1.0f) fq = 1.0f;
        if (sepQ) gfx_cor((GfxRect){ xDepois + DET_QUAL_SEP, yLinha + 8.0f, 2.0f, DET_SELO_D - 16.0f },
                          0.5f, 1.0f, 1.0f, 1.0f, 0.35f * a * fq);
        badges_desenhar_selos_chip(q, xq, yLinha, wq + 1.0f, DET_SELO_D, hq, a * fq);
        xDepois = xq + wq;
      }
      // Casa (2026-12-18): Opera, the source summary in words ("26 fonti trovate · 2 pronte subito") right after the
      // quality marks it explains, same rules (waits for the line, cut with dots at the column's end, fades in once).
      // Casa (2026-12-18, later): every layout, not only Opera (owner, Mi Box photo: pills over the logo elsewhere).
      if (linhaPronta && ajustes_resumo_fontes()) {   // Casa (2026-12-18): off by default
        const char *rs = resumoDasFontes(ci);
        static Uint32 rsEm; static int rsTinha;
        if (!!rs[0] != rsTinha) { rsTinha = !!rs[0]; rsEm = SDL_GetTicks(); }
        float xr = xDepois > NV_DETW2_X ? xDepois + 28.0f : NV_DETW2_X;
        // Casa (2026-12-18, later): the pills carry their own fill, so they may run past the text column to the
        // screen margin; inside the column only the first one fitted after 4K/Dolby/HDR and the green one was lost.
        const float xFimPil = (float)NV_TELA_W - NV_DETW2_X;
        if (rs[0] && xFimPil - xr > 160.0f) {
          float fr = anim_politica_reduzida ? 1.0f : (float)(Uint32)(SDL_GetTicks() - rsEm) / DET_TROCA_MS;
          if (fr > 1.0f) fr = 1.0f;
          (void)pilulasFontes(rs, xr, yLinha + DET_SELO_D * 0.5f, xFimPil, DET_SELO_D, a * fr);
        }
      } }
  }

  if (detalheRetrato()) gfx_sem_recorte();
}
#pragma pop_macro("NV_DETW2_X")

// ---------------------------------------------------------------------------
// PAGINA: temporadas, episodios, abas de informacao, elenco
// ---------------------------------------------------------------------------

// The REAL season number at position `c`. A series that starts at 2 (what happens when Cinemeta does not have season 1) showed "Temporada 1" pointing at 2, and the list below did not
// match the label.
static int temporadaEm(int c) {
  const CatItem *ci = cat_item(idx);
  if (ci && ci->nTemporadas > 0)
    return (c >= 0 && c < ci->nTemporadas) ? ci->temporadas[c] : ci->temporadas[0];
  return c + 1;
}
static void rotuloTemporada(int c, char *dst, size_t n) {
  int s = temporadaEm(c);
  if (s == 0) snprintf(dst, n, "%s", i18n("Especiais"));
  else snprintf(dst, n, i18n("Temporada %d"), s);
}
// Episodes of the season at position `c` (the count of the segmented control).
static int epsDaTemporada(int c) {
  int alvo = temporadaEm(c), n = cat_n_episodios(idx), i, q = 0;
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episodio(idx, i);
    if (e && e->temporada == alvo) q++;
  }
  return q;
}
// SEGMENTED item (.sg of the mockup): 19/600 with 20 on each side, and the episode count at 16 after 9 px.
static float larguraTemporada(int c) {
  char rot[32]; rotuloTemporada(c, rot, sizeof rot);
  TxtLinha l = txt_linha(TXT_CALLOUT, rot, 255, 255, 255, 255);
  return l.w + NV_DETP_TEMP_PADX * 2;
}
// The series tabs in the SEGMENTED control of the Glass UI (DESIGN.md §5: replaces tabs with a separator), the same as the seasons: 19/600, 20 on each side.
static float larguraAbaInfo(int i) {
  TxtLinha l = txt_linha(TXT_PLR_CORPO, ABA_ROTULO[abaIdDe(i)], 255, 255, 255, 255);
  return l.w;
}

// THIS EPISODE HAS NOT AIRED YET?
//
// Cinemeta's `videos` lists the WHOLE season, including what has yet to premiere, and until now the list drew those episodes exactly like one you have simply not watched. The card invited
// you to open what does not exist: OK led to a source search that never finds anything, and the only sign on screen was the ABSENCE of the Trakt rating badge, which is the same state as an
// obscure series that nobody has rated. Two different states drawn the same way: the defect this file has already fixed three times elsewhere.
//
// THE SOURCE IS TMDB's `next_episode_to_air`, and it costs no request at all: it comes in the same /tv/<id> body the page already downloads for networks, seasons and "Mais como este"
// (see the agenda note in extras.h). What it says is the POSITION of the next episode to air; from there on, in order (season, episode), nothing has aired.
//
// WHY NOT BY THE EPISODE'S OWN DATE, which would be the obvious path: CatEp.data already arrives FORMATTED in words ("24 de setembro de 2026") because that is how the reference shows it, and
// the ISO is discarded at parse time. Going back from it to a date would mean recognising the month name, in Portuguese AND in English, because the formatting goes through i18n. Comparing
// the episode position is exact and does not depend on the language.
//
// WITHOUT A SCHEDULE NOTHING IS ASSERTED. A series that has ended, a TMDB without the field, or a response that has not arrived yet return 0, and then every episode goes back to being an
// ordinary episode. Saying "nao exibido" (not aired) without a source would be inventing metadata, which is what PRODUCT.md forbids, and what already removed the hard-coded "14" rating from here.
static int epNaoExibido(const CatEp *ep) {
  int t = extras_agenda_temporada(), e = extras_agenda_episodio();
  if (!ep || t <= 0 || e <= 0) return 0;
  if (ep->temporada != t) return ep->temporada > t;
  return ep->episodio >= e;
}

// WHAT THE SEASON ROW DID NOT SAY.
//
// The pills were "Temporada 1 | Temporada 2 | Temporada 3" and nothing else. Whoever arrives at a five-season series has no way of knowing, without going down and counting cards, how many episodes
// each one has, how much of each they have seen, or whether the current one is still on the air. All three answers are ALREADY IN MEMORY (the episode catalog, the vistoep map and the TMDB
// schedule), and none of them costs a request.
//
// WHY ONE LINE AND NOT A SECOND FLOOR INSIDE THE PILL: the pill is 269x83 MEASURED on the reference, with a line of 32. Putting a second text in there would force the piece to grow (and the whole
// row with it) to say about five seasons what only matters for the chosen one. And the summary would change width with each season, making the neighbouring pills dance when the focus moved.
//
// WHY ABOVE THE PILLS AND NOT BETWEEN THEM AND THE CARDS: between the two rows there are 43 px (1243 -> 1286), and the focus ring of the card eats 4 of them; a line of 23 px there sits 5 px from
// the ring, squeezed between two large blocks. Above there are ~130 px: the place of the "Temporadas" header that was removed for repeating the pills' label. This text repeats nothing.
//
// AND IT FOLLOWS THE FOCUS, not the OK: `temporada` is rewritten from the focused column on every frame (detail_atualizar), so sweeping the row with the D-pad counts each season as it passes.
// That was exactly the information missing when choosing.
static void contarTemporada(int *total, int *vistos, int *futuros, int *sabe) {
  const CatItem *ci = cat_item(idx);
  int alvo = temporadaEm(temporada), n = cat_n_episodios(idx), i;
  *total = *vistos = *futuros = 0;
  // THREE-STATE, and that is the whole point: vistoep separates "nao assistido" (not watched) from "we do not know" (see vistoep.h). Without the map for this series, the line does NOT write
  // "0 assistidos": it omits the clause, because zero would be a claim about what nobody has told us. The same reason the card does not draw a "nao assistido" badge while Trakt has not answered.
  *sabe = ci && ci->imdb[0] && vistoep_conhecido(ci->imdb);
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episodio(idx, i);
    if (!e || e->temporada != alvo) continue;
    (*total)++;
    // NOT AIRED BEATS WATCHED: an episode that has yet to air cannot be counted in what you have watched, even if the map says it was (Trakt accepts marking anything). Without this order the same
    // episode would be counted twice, and the sum of the clauses would exceed the total.
    if (epNaoExibido(e)) { (*futuros)++; continue; }
    if (*sabe && vistoep_estado(ci->imdb, e->temporada, e->episodio) == 1)
      (*vistos)++;
  }
}

// Width of the whole track of the segmented control (items + gaps + slack).
static float larguraSegTemporadas(void) {
  int c, n = nTemps();
  float w = DET_SEG_PAD * 2.0f;
  for (c = 0; c < n; c++) w += larguraTemporada(c) + (c ? NV_DETP_TEMP_GAP : 0.0f);
  return w;
}

// The summary of the chosen season sits above the pills, as in 1.7.4. The fixed column keeps it readable even when the seasons scroll.
static void resumoTemporada(float x, float yPilulas, float a) {
  char linha[192];
  int total = 0, vistos = 0, futuros = 0, sabe = 0;
  size_t k = 0;
  contarTemporada(&total, &vistos, &futuros, &sabe);
  if (total <= 0) return;
  // With history the line is a FRACTION ("2 de 8 assistidos"), the same form as the hero's progress line; without history only the total remains. Zero watched would be asserting what nobody
  // has told us (vistoep is tri-state).
  if (sabe)
    k += (size_t)snprintf(linha + k, sizeof linha - k,
                          i18n("%d de %d assistidos"), vistos, total);
  else
    k += (size_t)snprintf(linha + k, sizeof linha - k,
                          i18n(total == 1 ? "%d episódio" : "%d episódios"),
                          total);
  if (futuros > 0)
    snprintf(linha + k, sizeof linha - k,
             i18n(futuros == 1 ? " · %d ainda não exibido"
                               : " · %d ainda não exibidos"), futuros);
  { TxtLinha l = txt_linha(TXT_DET_META2, linha, 190, 192, 200, 255);
    txt_desenhar_alpha(l, x, yPilulas - NV_DETP_TEMP_RESUMO_DY - l.h, a); }
}

// The TRACK of the segmented control, drawn once per row before the items: white 6% on the glass, #1D1E23 on the solid (plrui_seg).
static void trilhoTemporadas(float y, float a) {
  GfxRect tr = { ANC(NV_DETP_X) - scrollSec[SEC_TEMPORADAS], y - DET_SEG_PAD,
                 larguraSegTemporadas(), NV_DETP_TEMP_H + DET_SEG_PAD * 2.0f };
  if (ajustes_vidro()) gfx_cor(tr, 0.5f, 1, 1, 1, 0.06f * a);
  else gfx_cor(tr, 0.5f, 0.114f, 0.118f, 0.137f, a);
}

// Random episode button: a circle the size of the row, with the Lucide shuffle icon, in the same skin as the season chips (rest #222, focused in the highlight colour).
static void desenhaShuffle(GfxRect r, float f, float a) {
  float fr, fg, fb, ti = ajustes_acento_tinta(&fr, &fg, &fb);
  float raio = 0.5f, base = 0.133f, ic = 0.70f + (ti - 0.70f) * f;
  GfxRect ig = { r.x + r.w * 0.26f, r.y + r.h * 0.26f, r.w * 0.48f, r.h * 0.48f };
  foco_anel(r, raio, f, a);
  if (ajustes_vidro()) { gfx_vidro_painel(r, raio, 0.4f, a); gfx_vidro_pilula_cheia(r, raio, f, a); }
  else gfx_cor(r, raio, base + (fr - base) * f, base + (fg - base) * f, base + (fb - base) * f, a);
  gfx_icone(ig, "aj_shuffle", ic, ic, ic, a);
  // No text hint on focus: the owner asked (16/10/2026) for the icon only.
}

// Item of the season segmented control (Glass UI, mockup "detalhe-retomar"). Three states, none of them an outline: nothing (only text at 55%), CHOSEN (white 14% / #34363E, white text) and
// FOCUSED (full pill in the highlight colour with the light, contrast ink). The episode count goes beside it, at 16 to 35%.
static void desenhaTemporada(GfxRect r, int c, float f, float a) {
  char rot[32]; rotuloTemporada(c, rot, sizeof rot);
  int sel = (c == temporada);
  float raio = NV_RAIO_PILL;
  // EVERY season is a CHIP, chosen or not. Before, only the chosen one had a container and the others were loose text on the background: they did not read as a group of buttons, and there was
  // no way to guess they were clickable.
  //
  // MEASURED on the reference: chips #2D2D2D at 285x83. The CHOSEN one is told apart by WHITE TEXT (the background stays #2D2D2D), and the FOCUSED one INVERTS: almost white background, dark
  // text, WITHOUT a ring.
  //
  // What was here put a white ring around it and left the core at #2D2D2D with grey text 170: the focused item became the MOST FADED one in the row, read on the TV as "disabled". The inversion is the
  // same focus language as the hero's circular buttons, measured on the same reference. Focus and "chosen" stop colliding, without needing two shades of grey that nobody separates at 3 metres.
  // FIXED on 16/09/2026, the owner looking at the capture: "aqui tem que ser fill quando selecionado e nao o contorno" (here it has to be a fill when selected, not the outline). The chosen-but-unfocused one
  // had a #C2C4C9 ring over a #363636 core almost identical to the others: the ring did all the work, and a ring is what the rule forbids.
  //
  // Now there are THREE FILLS of the same family, like the Library tab bar and the Serie|Episodio selector: #222 for the one that is nothing, 60% of the focus surface (#939393) for the chosen one at rest,
  // and #F5F5F5 for the focused one. Three well-separated steps at 3 metres, and none of them is an outline.
  // The three steps are in the HIGHLIGHT COLOUR (layout.h): full for the focused one, 60% for the chosen one at rest, #222 for the one that is nothing.
  float fr, fg, fb, ti = ajustes_acento_tinta(&fr, &fg, &fb);
  foco_anel(r, raio, f, a);   // only with "Foco no cartaz" on (focoprof.h)
  if (ajustes_vidro()) {
    // Glass: rest = thread; the chosen one takes the wash and the highlight ring; the focused one is the full pill in the highlight colour. The three steps remain.
    if (sel) gfx_vidro_painel_acento(r, raio, 0.5f, a); else gfx_vidro_painel(r, raio, 0.4f, a);
    gfx_vidro_pilula_cheia(r, raio, f, a);
  } else
  { float br = sel ? fr * 0.6f : 0.133f, bg = sel ? fg * 0.6f : 0.133f,
          bb = sel ? fb * 0.6f : 0.133f;
    gfx_cor(r, raio, br + (fr - br) * f, bg + (fg - bg) * f, bb + (fb - bb) * f, a); }
  // Text: light grey on the one that is nothing; over the highlight, the ink that contrasts with it (ti), in a step halfway through the spring.
  { int t = (int)(ti * 255.0f + 0.5f);
    int cor = (sel || f > 0.5f) ? t : 179;
    if (ajustes_vidro()) cor = f > 0.5f ? t : (sel ? 245 : 179);   // escolhida: superficie escura
    TxtLinha l = txt_linha(TXT_CALLOUT, rot, cor, cor, cor, 255);
    // 500 weight in Inter Regular: a second pass half a pixel to the right.
    txt_peso(l, r.x + (r.w - l.w) * 0.5f, r.y + (r.h - l.h) * 0.5f, a, 0.5f); }
}

// EPISODE CARD IN THE GLASS UI (mockup "detalhe-retomar", 03/10): a still of 400x225 (radius 20) with the text BELOW it: kicker "EPISODE n · 56min", the name at
// 24/600 and, only when focused, the synopsis in two lines. The FOCUS IS NOT A RING: the card rises 10 px, the still grows 4% from the base and gains the
// drop shadow (0 22 50 .6). Watched is a DISC of 34 in the corner of the still; the progress is the 4 px track at its base, in the accent.
static void veuEpisodio(GfxRect th, float a) {
  float raio = NV_DETP_EP_RAIO / th.h;
  if (raio > 0.5f) raio = 0.5f;
  if (raio > 0.5f * th.w / th.h) raio = 0.5f * th.w / th.h;
  gfx_rect(th, 0, GFX_VEU_CARD, 0, 0, 0, raio, 0, 0, 0, a);
}

// THE EPISODE'S RATING BADGE: the source's LOGO and the number in BOLD (owner, 08/10). It was "• Trakt 8.1": the word in 15 px grey and the number in Regular,
// so what was read first was the name of the service, and the rating, which is the information, came after and weaker. The logo says the source without
// reading (the red disc, the blue lettering) and leaves weight for the number. `fonte` is EX_TRAKT or EX_TMDB.
static float desenhaNotaEpisodio(float x, float y, int fonte, int nota, float a) {
  char valor[12];
  float ar, ag, ab;
  TxtLinha lv;
  GfxRect selo;
  const float pad = 9.0f, gap = 8.0f, hm = fonte == EX_TMDB ? 19.0f : 20.0f;
  float wm;
  if (nota <= 0) return 0.0f;
  snprintf(valor, sizeof valor, idioma_ponto_decimal(ajustes_idioma()) ? "%d.%d" : "%d,%d",
           nota / 10, nota % 10);
  lv = txt_linha(TXT_G21B, valor, 242, 245, 250, 255);
  wm = notasui_marca_largura(fonte, hm);
  selo = (GfxRect){ x, y, pad + wm + gap + lv.w + pad + 2.0f, 30.0f };
  if (a > 0.0f) {
    ajustes_acento(&ar, &ag, &ab);
    // Almost-black background with a minimal wash of the accent: the mark stays discreet over the photo and stops looking like a generic grey block.
    if (ajustes_vidro()) gfx_vidro_painel(selo, 0.5f, 0.6f, a);
    else
    gfx_cor(selo, 0.5f, .055f + ar * .06f, .062f + ag * .06f,
            .078f + ab * .07f, .94f * a);
    notasui_marca(fonte, x + pad, y + selo.h * .5f, hm, a);
    txt_desenhar_alpha(lv, x + pad + wm + gap, y + (selo.h - lv.h) * .5f, a);
  }
  return selo.w + 12.0f;
}

// Compact brand badge plus score, measured before reserving title space.
static float epNotaPainel(float x, float y, int fonte, int nota, float a) {
  char valor[12];
  const char *marca = fonte == EX_IMDB ? "IMDb" : "TMDB";
  snprintf(valor, sizeof valor, idioma_ponto_decimal(ajustes_idioma()) ? "%d.%d" : "%d,%d",
           nota / 10, nota % 10);
  TxtLinha lm = txt_linha(TXT_G16B, marca, 8, 19, 27, 255);
  TxtLinha lv = txt_linha(TXT_G21B, valor, 232, 233, 236, 255);
  float w = fonte == EX_TRAKT ? notasui_marca_largura(fonte, 26) : lm.w + 12.0f;
  if (a > 0.0f) {
    if (fonte == EX_TRAKT) notasui_marca(fonte, x, y + 18, 26, a);
    else {
      gfx_cor((GfxRect){x, y + 5, w, 26}, 4.0f / 26.0f,
              fonte == EX_IMDB ? .961f : .004f,
              fonte == EX_IMDB ? .773f : .706f,
              fonte == EX_IMDB ? .094f : .894f, a);
      txt_desenhar_alpha(lm, x + 6, y + 5 + (26 - lm.h) * .5f, a);
    }
    txt_desenhar_alpha(lv, x + w + 7, y + (36 - lv.h) * .5f, a);
  }
  return w + 7 + lv.w;
}

// Casa (2026-12-18): the episode's green thumb and percentage, in the same dark chip as the source badges above
// (desenhaNotaEpisodio) and in the thumb's green. 0 = nothing (returns 0). `a` 0 only measures.
static float desenhaPolegarEpisodio(float x, float y, int pct, float a) {
  char valor[8];
  float ar, ag, ab;
  const float pad = 9.0f, gap = 8.0f, ic = 22.0f;
  if (pct <= 0) return 0.0f;
  snprintf(valor, sizeof valor, "%d%%", pct);
  TxtLinha lv = txt_linha(TXT_G21B, valor, 46, 208, 122, 255);
  GfxRect selo = { x, y, pad + ic + gap + lv.w + pad + 2.0f, 30.0f };
  if (a > 0.0f) {
    ajustes_acento(&ar, &ag, &ab);
    if (ajustes_vidro()) gfx_vidro_painel(selo, 0.5f, 0.6f, a);
    else
    gfx_cor(selo, 0.5f, .055f + ar * .06f, .062f + ag * .06f,
            .078f + ab * .07f, .94f * a);
    gfx_icone((GfxRect){ x + pad, y + (selo.h - ic) * .5f, ic, ic }, "pl_thumbs-up",
              46 / 255.0f, 208 / 255.0f, 122 / 255.0f, a);
    txt_desenhar_alpha(lv, x + pad + ic + gap, y + (selo.h - lv.h) * .5f, a);
  }
  return selo.w + 12.0f;
}
// Casa (2026-12-18): the same thumb for the panel layout of the episode cards (epNotaPainel's sizes).
static float epPolegarPainel(float x, float y, int pct, float a) {
  char valor[8];
  const float ic = 26.0f;
  if (pct <= 0) return 0.0f;
  snprintf(valor, sizeof valor, "%d%%", pct);
  TxtLinha lv = txt_linha(TXT_G21B, valor, 46, 208, 122, 255);
  if (a > 0.0f) {
    gfx_icone((GfxRect){ x, y + 5, ic, ic }, "pl_thumbs-up", 46 / 255.0f, 208 / 255.0f, 122 / 255.0f, a);
    txt_desenhar_alpha(lv, x + ic + 7, y + (36 - lv.h) * .5f, a);
  }
  return ic + 7 + lv.w;
}

static void desenhaAssistidoEpisodio(GfxRect th, float a) {
  const float h = NV_DETP_EP_VISTO_H, pad = 12, icone = 28, gap = 10;
  TxtLinha texto = txt_linha_corta(TXT_CAPTION2, "Assistido", 255, 255, 255, 255,
                                  th.w * .5f - pad * 2 - icone - gap);
  float w = pad * 2 + icone + gap + texto.w;
  // Fixed to the top right corner of the thumbnail at the three sizes (#205): the base of the "EPISODE n" badge is what aligns with the base of this, and not the reverse.
  GfxRect selo = {th.x + th.w - w - 18, th.y + NV_DETP_EP_VISTO_Y, w, h};
  if (ajustes_vidro()) gfx_vidro_chip(selo, .5f, .96f, a);
  else { gfx_cor(selo, .5f, .055f, .068f, .09f, .96f * a);
         gfx_anel(selo, .5f, 1, .68f, .75f, .86f, .30f * a); }
  GfxRect disco = {selo.x + pad, selo.y + (h - icone) * .5f, icone, icone};
  gfx_cor(disco, .5f, .451f, .839f, .694f, a);
  gfx_icone((GfxRect){disco.x + 5, disco.y + 5, icone - 10, icone - 10},
             "check", 1, 1, 1, a);
  txt_desenhar_alpha(texto, disco.x + icone + gap,
                     selo.y + (h - texto.h) * .5f, a);
}

// THE USER'S RATING ON THE EPISODE (reacao.h): star + "4,5", below the "Watched" badge, in the same corner of the thumbnail.
static void desenhaMinhaNotaEpisodio(GfxRect th, const char *imdb, int temp, int epi, float a) {
  char id[40], tx[16];
  int n;
  TxtLinha l;
  float w, x, y;
  snprintf(id, sizeof id, "%s:%d:%d", imdb, temp, epi);
  n = reacao_nota(id);
  if (n <= 0) return;
  snprintf(tx, sizeof tx, "%d.%d", n / 2, (n % 2) * 5);
  plrui_decimal(tx);
  l = txt_linha(TXT_G18M, tx, 243, 242, 239, 255);
  w = 14 + 20 + 8 + (float)l.w + 14;
  x = th.x + th.w - w - 18;
  y = th.y + NV_DETP_EP_VISTO_Y + NV_DETP_EP_VISTO_H + 10;
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor((GfxRect){x, y, w, 40}, .5f, .071f, .075f, .086f, .96f * a);
  gfx_icone((GfxRect){x + 14, y + 10, 20, 20}, "pl_star-f", ar, ag, ab, a);
  txt_desenhar_alpha(l, x + 42, y + (40 - (float)l.h) * .5f, a);
}

static void desenhaEpisodioCorpo(GfxRect r, int c, float f, float a, Uint32 agora);
static void desenhaEpisodio(GfxRect r, int c, float f, float a, Uint32 agora) {
  float ft=anim_clamp(f,0,1);
  // Reuse the focus spring and transform the complete card, including its text.
  gfx_transformar(r.x+r.w*.5f,r.y+r.h*.5f,1+.035f*ft,0,-8*ft);
  desenhaEpisodioCorpo(r,c,f,a,agora);
  gfx_sem_transformar();
}
static void desenhaEpisodioCorpo(GfxRect r, int c, float f, float a, Uint32 agora) {
  const CatEp *ep = cat_episodio(idx, epAbsoluto(c));
  GfxRect th = { r.x, r.y, r.w, epThumbH() };
  float raioTh = NV_DETP_EP_RAIO / epThumbH();

  const float ft = anim_clamp(f, 0.0f, 1.0f);
  const CatItem *serie = cat_item(idx);
  const char *arte = (ep && ep->thumb[0]) ? ep->thumb
                     : (serie && serie->backdrop[0] ? serie->backdrop : NULL);
  // Extend behind the image's bottom corners: no gap or separator at the join.
  const GfxRect epTile = { r.x, r.y + th.h - NV_DETP_EP_RAIO, r.w,
                           r.h - th.h + NV_DETP_EP_RAIO };
  // The old Apple TV thumbnail stays fixed; focus lives on the text card.
  const float texW = r.w;
  GLuint t2 = arte ? tex_obter_larg(arte, texW) : 0;
  // STILL THAT EXISTS NEITHER ON METAHUB NOR ON TMDB (One Piece from season 2 onward, 23/09): the card does not go grey, it takes the series' backdrop;
  // the episode number and name are already in the text on top. The still keeps being requested above, so that the tex_cache fallback tries again.
  if (!t2 && ep && ep->thumb[0] && arte == ep->thumb && tex_falhou(arte) && serie) {
    const char *reserva = serie->backdrop[0] ? serie->backdrop
                        : (serie->poster[0] ? serie->poster : NULL);
    GLuint t3 = reserva ? tex_obter_larg(reserva, texW) : 0;
    if (t3) { arte = reserva; t2 = t3; }
  }
  float aArte;   // Casa (2026-12-18): computed after the blur swap below, so the fade waits for the art actually drawn
  // Approved Modern material C: page background at rest, quiet panel on focus.
  if (epModerna() && ft > .005f) {
    gfx_cor(epTile, 18.0f / epTile.h, .071f, .075f, .086f, .65f * ft * a);
    gfx_luz_canto(epTile, 18.0f / epTile.h, epTile.w * .22f, 0, epTile.w * .65f,
                  .72f, .77f, .86f, .04f * ft * a);
  }
  // BLUR UNWATCHED (blurUnwatchedEpisodes, #133). The setting existed on the screen and in the count, and nothing read it: the card came out sharp on every platform.
  // "Unwatched" is everything the map does NOT state as seen: including the "don't know" (-1) of someone without Trakt or whose history has not arrived yet. Here the safe error
  // is the opposite of the check: blurring an episode the person has already seen costs nothing; showing sharp what they asked to hide is the spoiler.
  if (t2 && ajustes_desfocar_nao_assistidos() &&
      !(ep && serie && serie->imdb[0] &&
        vistoep_estado(serie->imdb, ep->temporada, ep->episodio) == 1)) {
    GLuint tb = gfx_desfocado(t2, arte);
    // Copy not generated yet (at most two per frame): the card's background, and never the sharp art for a frame.
    if (tb) t2 = tb;
    else { t2 = 0; arte = NULL; }
  }
  aArte = (c >= 0 && c < DET_REV_EP) ? revela_arte(&revEp[c], t2 != 0, agora) : 1.0f;
  const int watched = ep && serie && serie->imdb[0] &&
      vistoep_estado(serie->imdb, ep->temporada, ep->episodio) == 1;
  const int mergedVeil = t2 && (epModerna() || a * gfx_opacidade_grupo >= .999f);
  if (mergedVeil) {
    gfx_veu_card_atual[0] = epModerna() ? -2.0f : -1.0f;
    gfx_veu_card_atual[1] = aArte;
    gfx_veu_card_atual[2] = watched ? .12f : 0.0f;
  }
  if (t2) {
    if (!mergedVeil && aArte < 0.999f) gfx_cor(th, raioTh, 0.133f, 0.133f, 0.133f, a);
    gfx_tex_aspect_atual = tex_aspecto(arte);
    gfx_varre_atual = foco.fileira==SEC_EPISODIOS && c==foco.coluna ? epSheen : 0;
    gfx_rect(th, t2, GFX_CARD, f, 0, 0, raioTh,
             0, 0, 0, mergedVeil ? a : a * aArte);
    gfx_varre_atual = 0;
    gfx_tex_aspect_atual = 0.0f;
  } else if (arte && !tex_falhou(arte))
    gfx_esqueleto(th, raioTh, 0.133f, 0.133f, 0.133f, a);
  else gfx_cor(th, raioTh, 0.133f, 0.133f, 0.133f, a);
  if (mergedVeil) gfx_veu_card_limpar();
  else veuEpisodio(th, a);
  if (!epModerna() && ajustes_vidro()) gfx_vidro_aro(th, raioTh, 1.5f, 1, 1, 1, 0.14f * a);

  // The same source the menu modifies: unknown (-1) gets no badge.
  // The wash is light to preserve the art; text and state are drawn afterwards.
  if (watched) {
    if (!mergedVeil) gfx_cor(th, raioTh, 0, 0, 0, .12f * a);
    desenhaAssistidoEpisodio(th, a);
  }
  desenhaMinhaNotaEpisodio(th, serie->imdb, ep->temporada, ep->episodio, a);

  // NO INVENTED FALLBACK. Here the four lines used to fall into a demo table (name, duration, date and synopsis of "Shrinking"), so an episode with no data did not
  // show up empty: it showed the TEXT OF ANOTHER SERIES, indistinguishable from real information. A missing field now stays missing, and the drawing below
  // already leaves out each piece that comes empty.
  const char *epNome = (ep && ep->nome[0])    ? ep->nome    : NULL;
  char epDurTxt[32] = "";
  if (ep && ep->duracao[0]) desc_duracao_txt(ep->duracao, epDurTxt, sizeof epDurTxt);
  const char *epDur  = epDurTxt[0] ? epDurTxt : NULL;
  const char *epData = (ep && ep->data[0])    ? ep->data    : NULL;
  const char *epSin  = (ep && ep->sinopse[0]) ? ep->sinopse : NULL;
  int epNum = ep ? ep->episodio : c + 1;
  // Extras provides the Trakt episode score for every layout.
  int nota = 0;
  if (ep) for (int st = 0; st < extras_n_temporadas(); st++) {
    if (extras_temporada_numero(st) != ep->temporada) continue;
    for (int ei = 0; ei < extras_n_eps(st); ei++)
      if (extras_ep_numero(st, ei) == ep->episodio) {
        nota = extras_ep_nota(st, ei); break;
      }
    break;
  }
  // Casa (2026-12-18): the episode's green thumb, the average of its IMDb, Trakt and TMDB ratings (owner: "solo il
  // pollice ... anche sugli episodi"), frozen once shown like the title's (polegar.h). The source badges after it are
  // the opt-in ones of Settings > Ratings (ajustes_nota_episodio).
  int epPol = 0, epSlot = 0;   // epSlot: the fixed slot is kept (thumb shown or still able to land)
  if (ep && serie) {
    char kp[40];
    const int dp[3] = { ep->notaImdb, nota, ep->nota };
    const int completo = (dp[0] > 0 && dp[1] > 0 && dp[2] > 0) || !extras_carregando();
    snprintf(kp, sizeof kp, "%.24s:%d:%d", serie->imdb, ep->temporada, ep->episodio);
    epPol = polegar_valor(kp, polegar_media_decimos(dp, 3), completo, agora);
    epSlot = epPol > 0 || polegar_espera(kp, completo, agora);
  }

  if (!epModerna()) {
    float textX = r.x + 18.0f, textW = epTextoW();
    float textY = r.y + epThumbH() + 18.0f;
    GfxRect info = {r.x,textY-8,r.w,epCardH()-epThumbH()-18};
    // Same Glass/solid surface as the context menu, in the old text-card box.
    float radius = 20.0f / info.h;
    if (ajustes_vidro()) gfx_vidro_folha(info, radius, a);
    else {
      gfx_cor(info, radius, .071f, .075f, .086f, .98f * a);
      gfx_luz_canto(info, radius, info.w * .25f, -info.h * .25f,
                    info.w * .9f, 1, 1, 1, .04f * a);
    }
    if (f > .005f) {
      gfx_cor(info, radius, 1, 1, 1, .12f * ft * a);
      if (ajustes_borda_foco()) gfx_anel(th,20.0f/th.h,1.5f,1,1,1,.18f*f*a);
    }
    float metaY = th.y + th.h - 36.0f;
    int current = serie && ep && serie->temporada == ep->temporada &&
      serie->episodio == ep->episodio;
    int progress = current && !watched ? serie->progresso : 0;
    if (watched)
      gfx_icone((GfxRect){textX,metaY+2,20,20},"aj_rotate-ccw-clock",
                .9f,.92f,.94f,a);
    else
      gfx_rect((GfxRect){textX,metaY+4,14,17},0,GFX_PLAY,0,0,0,0,
               .9f,.92f,.94f,a);
    float durationX = textX+28;
    if (progress > 0 && progress < 100) {
      GfxRect track = {durationX,metaY+10,72,4};
      gfx_cor(track,.5f,1,1,1,.25f*a);
      track.w *= progress/100.0f; gfx_cor(track,.5f,1,1,1,.8f*a);
      durationX += 84;
      if (serie->restanteMin > 0) {
        char remaining[64];
        int h = serie->restanteMin / 60, m = serie->restanteMin % 60;
        if (h && m) snprintf(remaining,sizeof remaining,i18n("%dh %dmin Restantes"),h,m);
        else if (h) snprintf(remaining,sizeof remaining,i18n("%dh Restantes"),h);
        else snprintf(remaining,sizeof remaining,i18n("%dmin Restantes"),m);
        txt_desenhar_alpha(txt_linha_corta(TXT_CAPTION,remaining,235,237,240,255,
                          r.x+r.w-18-durationX),durationX,metaY,a);
      }
    } else if (epDur)
      txt_desenhar_alpha(txt_linha(TXT_CAPTION,epDur,235,237,240,255),durationX,metaY,a);
    char number[32]; snprintf(number,sizeof number,i18n("EPISÓDIO %d"),epNum);
    txt_desenhar_alpha(txt_linha(TXT_CAPTION2,number,164,169,176,255),textX,textY,a);
    char fallback[40]; snprintf(fallback,sizeof fallback,i18n("Episódio %d"),epNum);
    TxtLinha name = txt_linha_corta(epTituloEstilo(),epNome ? epNome : fallback,
                                   246,247,250,255,textW);
    // The title lights up with the focus spring, as in the other layouts (#205).
    txt_desenhar_alpha(name,textX,textY+30,a*(0.86f+0.14f*ft));
    float y = textY+64;
    const int fontes[] = {EX_IMDB, EX_TRAKT, EX_TMDB};
    const int notas[] = {ep ? ep->notaImdb : 0, nota, ep ? ep->nota : 0};
    float larg[3] = {0}, total = 0;
    // Casa (2026-12-18): a fixed slot for the thumb (the width of "100%"), so the badges after it never move when it lands.
    const float wPolE = epSlot ? desenhaPolegarEpisodio(0, 0, 100, 0) : 0.0f;
    total += wPolE;
    for (int i = 0; i < 3; i++) if (notas[i] > 0 && ajustes_nota_episodio(fontes[i])) {
      larg[i] = desenhaNotaEpisodio(0, 0, fontes[i], notas[i], 0);
      total += larg[i];
    }
    float copyBottom = r.y + epCardH() - (epNaoExibido(ep) ? 30.0f : 0.0f);
    // Casa (2026-12-14): the ratings' line is kept free even before they arrive, or the synopsis lost a line on screen.
    // Casa (2026-12-18): every episode may get the thumb now, so the line is kept for every episode.
    if (ep || epData || total > 0 || ajustes_nota_episodio(EX_IMDB) || ajustes_nota_episodio(EX_TRAKT) ||
        ajustes_nota_episodio(EX_TMDB)) copyBottom -= 40.0f;
    int lines = (int)floorf((copyBottom-y)/29.0f);
    if (lines > epSinLinhas()) lines = epSinLinhas();
    if (epSin && lines > 0) y += sinopse_bloco_corta(TXT_CAPTION, epSin,171,177,185,
                                   textX,y,textW,29,a,lines);
    float x = textX, ratingY = y + 10.0f;
    if (epData) {
      const char *date = epData;
      if (!ajustes_data_completa() && strlen(date)>=4) date += strlen(date)-4;
      // Reserve complete chips first; only the date may lose text.
      TxtLinha line = txt_linha_corta(TXT_CAPTION2,date,165,171,180,255,
                                      fmaxf(0, textW-total));
      txt_desenhar_alpha(line,textX,ratingY+(30-line.h)*.5f,a);
      x += line.w + 12.0f;
    }
    if (wPolE > 0) { desenhaPolegarEpisodio(x, ratingY, epPol, a); x += wPolE; }   // Casa (2026-12-18): the thumb first
    for (int i = 0; i < 3; i++) if (larg[i] > 0)
      x += desenhaNotaEpisodio(x, ratingY, fontes[i], notas[i], a);
    if (epNaoExibido(ep)) {
      TxtLinha status = txt_linha_corta(TXT_CAPTION2,i18n("NÃO EXIBIDO"),245,199,77,255,textW);
      txt_desenhar_alpha(status,textX,r.y+epCardH()-30,a);
    }
    return;
  }

  float tx = r.x + NV_DETP_EP_PAD;
  const float textoX = r.x + NV_DETP_EPM_TEXTO_X;
  float tituloW = epTextoW();
  if (ep) {
    const int fontes[] = {EX_IMDB, EX_TRAKT, EX_TMDB};
    const int notas[] = {ep->notaImdb, nota, ep->nota};
    float larg[3] = {0}, total = 0;
    // Casa (2026-12-18): the green thumb opens the group (see epPol above).
    // Fixed slot (the width of "100%"): the group is right-aligned and trims the title, so a late thumb must not move it.
    const float wPolP = epSlot ? epPolegarPainel(0, 0, 100, 0) : 0.0f;
    total += wPolP;
    for (int i = 0; i < 3; i++) if (notas[i] > 0 && ajustes_nota_episodio(fontes[i])) {
      larg[i] = epNotaPainel(0, 0, fontes[i], notas[i], 0);
      total += larg[i] + (total > 0 ? 14.0f : 0.0f);
    }
    float x = r.x + r.w - NV_DETP_EPM_TEXTO_X - total;
    if (wPolP > 0) { if (epPol > 0) epPolegarPainel(x, r.y + th.h + NV_DETP_EPM_TIT_DY, epPol, a);
                     x += wPolP + 14.0f; }
    for (int i = 0; i < 3; i++) if (larg[i] > 0) {
      epNotaPainel(x, r.y + th.h + NV_DETP_EPM_TIT_DY, fontes[i], notas[i], a);
      x += larg[i] + 14.0f;
    }
    if (total > 0) tituloW -= total + 16.0f;
  }
  const float epSeloY = NV_DETP_EPM_SELO_Y;

  // The absence of a check does not state that the history has already arrived. It avoids an invented "unwatched" badge while Trakt is still being queried.

  // "EPISODE n" badge: a box 43 high, radius 12, translucent dark background, text in capitals.
  //
  // It went back to "EPISODE n" and not "T2E4". The short form came in from an old capture by the owner, but the reference on the device writes "EPISODE 1" in full, and the
  // argument that the short form "says which season it is" does not hold: the card only appears inside the tab of the chosen season, which is drawn right above it.
  { char cab[24];
    float xs = tx;
    snprintf(cab, sizeof cab, i18n("EPISÓDIO %d"), epNum);
    { TxtLinha l = txt_linha(TXT_CAPTION2, cab, 255, 255, 255, 255);
      float w = l.w + NV_DETP_EP_SELO_PADX * 2;
      GfxRect s = { xs, r.y + epSeloY, w, NV_DETP_EP_SELO_H };
      if (ajustes_vidro()) gfx_vidro_painel(s, 12.0f / NV_DETP_EP_SELO_H, 0.6f, a);
      else
      gfx_cor(s, 12.0f / NV_DETP_EP_SELO_H, 0.05f, 0.05f, 0.06f, 0.78f * a); // vidro-ok: badge over art
      txt_peso(l, s.x + NV_DETP_EP_SELO_PADX,
               s.y + (NV_DETP_EP_SELO_H - l.h) * 0.5f, a, 1.0f);
      xs += w + NV_DETP_EP_SELO_GAP; }

    // NOT YET AIRED: a second badge, stuck to the first.
    //
    // WHY A FILLED AMBER BADGE and not a faded card: at 3 metres a difference in opacity between neighbouring cards cannot be read, and on this screen it would still compete with
    // the focus ring, which is the other thing that changes the brightness of a card. A surface filled with dark text is the same focus vocabulary of this base (DESIGN.md section 5),
    // and the amber #F5C74D is the position the data palette reserves for "attention without alarm": not red, which would say error, nor green, which would say ready.
    //
    // THE WORD DEPENDS ON WHAT THERE IS TO READ. With a date, the badge says only "PREMIERE" and whoever carries the when is the date already drawn on the right of the footer, in the
    // SAME column of all the other cards: repeating the date in here would be writing the same thing twice on the same card, and the long version ("PREMIERE 24 SEPTEMBER 2026") goes
    // past 350 px and competes with the episode-number badge within the 576 of text. Without a date there is nothing on the right for "PREMIERE" to point to, and then the badge has to stand
    // on its own: "NOT SHOWN".
    if (epNaoExibido(ep)) {
      const char *rot = epData ? i18n("ESTREIA") : i18n("NÃO EXIBIDO");
      const int vid = ajustes_vidro();
      // Vidro: o ambar vira lavagem + aro e texto ambar (a cor ainda diz "atencao").
      TxtLinha l = vid ? txt_linha(TXT_CAPTION2, rot, 245, 199, 77, 255)
                       : txt_linha(TXT_CAPTION2, rot, 20, 20, 20, 255);
      float w = l.w + NV_DETP_EP_SELO_PADX * 2;
      GfxRect s = { xs, r.y + epSeloY, w, NV_DETP_EP_SELO_H };
      if (vid) { gfx_cor(s, 12.0f / NV_DETP_EP_SELO_H, 0.961f, 0.780f, 0.302f, 0.14f * a);
                 gfx_anel(s, 12.0f / NV_DETP_EP_SELO_H, 1.5f, 0.961f, 0.780f, 0.302f, 0.6f * a); }
      else
      gfx_cor(s, 12.0f / NV_DETP_EP_SELO_H, 0.961f, 0.780f, 0.302f, a);
      // The same extra weight as the neighbouring badge: they are the same typographic piece, and dark text on a light surface already looks thicker than it is
      // (the optical rule of text.c), so 1.0 is the ceiling here.
      txt_peso(l, s.x + NV_DETP_EP_SELO_PADX,
               s.y + (NV_DETP_EP_SELO_H - l.h) * 0.5f, a, 1.0f);
    } }

  // Title: ONE STEP BELOW the usual scale (#205, owner: "can reduce the title font of each episode a little"). The extra weight of txt_peso
  // comes from strokes, not from the embedded family.
  // Without an episode name, "Episode N", which is a TRUE label, deduced from the number, and not another series' title.
  { char reserva[32];
    const char *nome = epNome;
    if (!nome) { snprintf(reserva, sizeof reserva, i18n("Episódio %d"), epNum);
                 nome = reserva; }
    TxtLinha l = txt_linha_corta(epTituloEstilo(), nome, 255, 255, 255, 255,
                                 tituloW);
    txt_peso(l, textoX, r.y + epThumbH() + NV_DETP_EPM_TIT_DY, a, 1.4f); }

  // Modern synopsis: five lines below the image.
  // A missing synopsis leaves the reserved space empty.
  // TXT_CAPTION (22/400) and not TXT_DET_SIN (26), owner 08/10: in the body of the card the page's synopsis weighed as much as the title and pushed the name, the logos
  // and the bold ratings into the background. It is the style the synopsis already uses on the Apple layout card (just above), with its line spacing (NV_LD_CAPTION).
  if (epSin)
    sinopse_bloco_corta(TXT_CAPTION, epSin, 255, 255, 255, textoX,
                    r.y + epThumbH() + NV_DETP_EPM_SIN_DY,
                    epTextoW(), NV_DETP_EP_LD_SIN, a * .80f, epSinLinhas());

  // Modern metadata lives only in the second panel row.
  {
    char meta[256], upper[512];
    const char *data = epData ? epData : "";
    if (epData && !ajustes_data_completa() && strlen(epData) >= 4)
      data += strlen(epData) - 4;
    snprintf(meta, sizeof meta, "%s%s%s", epDur ? epDur : "",
             epDur && data[0] ? "   ·   " : "", data);
    idioma_maiusc_em(ajustes_idioma(), upper, sizeof upper, meta);
    float x = textoX, y = r.y + th.h + NV_DETP_EPM_META_DY;
    if (epDur) {
      gfx_icone((GfxRect){x, y + 4, 20, 20}, "aj_clock", .66f, .67f, .70f, a);
      x += 28;
    }
    float maxW = epTextoW() - (x - textoX);
    size_t len = strlen(upper);
    // Byte count safely bounds the added 1 px tracking without rasterizing cuts.
    while (len && txt_largura(TXT_G18M, upper) + strlen(upper) > maxW) {
      do { len--; } while (len && ((unsigned char)upper[len] & 0xc0) == 0x80);
      snprintf(upper + len, sizeof upper - len, "…");
    }
    txt_tracking(TXT_G18M, upper, 169, 171, 178, x, y, a, 1.0f);
  }

  // Progress bar: 576x8 at 16px from the base of the thumbnail, track rgba(0,0,0,0.45) and fill rgb(158,158,158). It only appears between 2% and
  // 98%: it is the same range as the web, and it is what stops an episode just started from getting a bar of zero width.
  { int prog = 0;
    const CatItem *ci = cat_item(idx);
    if (ci && ci->progresso > 0 && ep && ci->temporada == ep->temporada &&
        ci->episodio == ep->episodio) prog = ci->progresso;
    if (prog > 2 && prog < 98) {
      GfxRect tr = { tx, r.y + epThumbH() - NV_DETP_EPM_BARRA_DY, r.w - 2 * NV_DETP_EP_PAD,
                     NV_DETP_EP_BARRA_H };
      // It moves from the value this screen showed to the new one (revela.h): when coming back from the player, the episode's bar grows up to where the person stopped.
      float mostra = revela_progresso(ci->imdb, ep->temporada, ep->episodio,
                                      (float)prog, SDL_GetTicks());
      GfxRect at = { tr.x, tr.y, tr.w * (mostra / 100.0f), tr.h };
      if (ajustes_vidro()) gfx_vidro_chip(tr, 0.5f, 0.55f, a);
      else gfx_cor(tr, 0.5f, 0, 0, 0, 0.45f * a);
      // IMMERSIVE (14/10): the fill gains the LIGHT of the highlight, the same hue as the tinted glass (nv_luz_viva), coming in and out with the ambient light. It is the first of the
      // "accents along the interface" of the proposal (docs/imersivo-acentos.md): the immersive mode no longer colours only the glass islands.
      // Outside Immersive, the grey rgb(158,158,158) of the web.
      { float f = nv_ambiente_forca;
        if (f > 0.003f) {
          float fr = 0.62f + (nv_luz_viva[0] - 0.62f) * f;
          float fg = 0.62f + (nv_luz_viva[1] - 0.62f) * f;
          float fb = 0.62f + (nv_luz_viva[2] - 0.62f) * f;
          gfx_cor(at, 0.5f, fr, fg, fb, a);
        } else
          gfx_cor(at, 0.5f, 0.62f, 0.62f, 0.62f, a); }
    } }
}

// Information tabs: plain text, no pill. The chosen (or focused) one in white, the others in #808080; the "|" divider is 32/700 #808080. The focus on the web is
// `transform: scale(1.03)`, the only place on this screen that scales.
static void desenhaAbaInfo(float x, float y, int i, float f, float a) {
  int sel = (i == abaInfo);
  int base = sel ? 255 : 128;
  int cor = (int)(base + (255 - base) * f);
  TxtLinha l = txt_linha(TXT_PLR_CORPO, ABA_ROTULO[abaIdDe(i)], cor, cor, cor, 255);
  txt_peso(l, x, y + (NV_DETP_ABA_H - l.h) * 0.5f, a, 0.5f + f * 0.6f);
}

static void cartaoVidro(GfxRect r, float f, float a);
// Cast: round avatar of 140 ALIGNED TO THE LEFT of the 220 card (not centred, which was the previous drawing), name 26/500 rgb(179,179,179) and
// role 21/400 rgb(128,128,128) below it.
// --- TRAILER card ---------------------------------------------------------
//
// Thumbnail 520x292 radius 24, play badge in the centre, name below and the type in grey. The thumbnail comes from img.youtube.com by a predictable URL, and tex_obter
// downloads and caches it by itself: there is no network code here.
//
// It is focusable and OK opens the video in the platform's native app: the webOS browser (luna-send), the Tizen tab (window.open) or the desktop browser (open).
//
// FOCUS (23/09/2026, the owner: "today it does not show that it is selected"): the ring in the highlight colour around the THUMBNAIL, the same as the episode card just above
// on the page: it is the same kind of card (video with a caption below), so the focus has to be the same. `f` is the section's focus animation (animFoco).
static void desenhaTrailer(float x, float y, int c, float f, float a) {
  const char *mini = extras_trailer_miniatura(c);
  GfxRect v = { x, y, NV_DETF_TR_W, NV_DETF_TR_VIDEO_H };
  float raio = NV_DETF_TR_RAIO / NV_DETF_TR_VIDEO_H;   // fracao do MENOR lado
  GLuint tex = (mini && mini[0]) ? tex_obter_larg(mini, NV_DETF_TR_W) : 0;

  // Home focus (focoprof.h): ring only with the setting on, otherwise the thumbnail
  // grows; brightness/depth follow the Settings (Trailers).
  foco_anel(v, raio, f, a);
  v = foco_zoom(v, f);

  if (tex) {
    gfx_tex_aspect_atual = tex_aspecto(mini);
    gfx_rect(v, tex, GFX_CARD, f, 0, 0, raio, 1, 1, 1, a);
    gfx_tex_aspect_atual = 0.0f;
  } else {
    gfx_cor(v, raio, 0.13f, 0.13f, 0.13f, a);
  }

  // Play badge: dark disc with the triangle on top, centred on the thumbnail
  // (B2 with glass: a little higher, so the title chip fits below).
  { float d = NV_DETF_TR_PLAY_D;
    GfxRect disco = { v.x + (v.w - d) * 0.5f,
                      v.y + v.h * (ajustes_vidro() ? 0.40f : 0.5f) - d * 0.5f, d, d };
    GfxRect tri   = { disco.x + d * 0.34f, disco.y + d * 0.28f,
                      d * 0.36f, d * 0.44f };
    gfx_cor(disco, 0.5f, 0.0f, 0.0f, 0.0f, a * 0.48f);
    gfx_rect(tri, 0, GFX_PLAY, 0, 0, 0, 0.0f, 1, 1, 1, a); }

  // B2: name and source in a tint chip on the frame, not under it.
  if (ajustes_vidro()) {
    GfxRect ch = { v.x + 16.0f, v.y + v.h - 96.0f, v.w - 32.0f, 80.0f };
    TxtLinha ln = txt_linha_corta(TXT_DET_META2, extras_trailer_nome(c), 245, 248, 255, 255, ch.w - 36.0f);
    TxtLinha lt = txt_linha(TXT_CAPTION2, "YouTube", 200, 200, 200, 255);
    gfx_cor(ch, 18.0f / ch.h, 0.071f, 0.078f, 0.094f, 0.62f * a);   // tint rgb 18,20,24
    gfx_vidro_aro(ch, 18.0f / ch.h, 1.0f, 1, 1, 1, 0.14f * a);
    txt_desenhar_alpha(ln, ch.x + 18.0f, ch.y + 10.0f, a);
    txt_desenhar_alpha(lt, ch.x + 18.0f, ch.y + 12.0f + (float)ln.h, a * 0.9f);
    return;
  }
  { TxtLinha ln = txt_linha_corta(TXT_ROW_TITULO, extras_trailer_nome(c),
                                  245, 248, 255, 255, NV_DETF_TR_W);
    txt_desenhar_alpha(ln, x, y + NV_DETF_TR_NOME_DY, a); }
  { TxtLinha lt = txt_linha(TXT_CAPTION2, "YouTube", 179, 179, 179, 255);
    txt_desenhar_alpha(lt, x, y + NV_DETF_TR_TIPO_DY, a * 0.9f); }
}

// --- "Detalhes do Filme" table ---------------------------------------------
//
// Two columns: key in grey on the left, value in white in a FIXED column.
// The value column does not follow the width of the key; if it did, each row would
// start at a different x and the table would zigzag. 1px divider under each
// row except the last, as in the reference.
//
// Receives `f` only to know whether the section has focus: the table has no item
// by item, so the focus on it is the section itself, and the highlight is subtle on purpose:
// there is nothing to choose here, only to read.
// GLASS UI (mockup "Detalhe", .ficha): key 17 to 45% in a column of 220,
// value 20 to 100%, row of 57 with the 1 px line at 7% under each one.
static void desenhaDetalhes(float x, float y, float f, float a) {
  LinhaDet l[NV_DETF_DET_MAXL];
  int n = montarDetalhes(l, NV_DETF_DET_MAXL), i;
  for (i = 0; i < n; i++) {
    float ly = y + i * NV_DETF_DET_LINHA;
    float yc = ly + NV_DETF_DET_LINHA * 0.5f;
    TxtLinha lk = txt_linha(TXT_DET_META2, l[i].chave, 150, 154, 163, 255);
    TxtLinha lv = txt_linha_corta(TXT_DET_META, l[i].valor, 235, 238, 245, 255,
                                  larguraDetalhes() - NV_DETF_DET_CHAVE_W);
    txt_desenhar_alpha(lk, x, yc - lk.h * 0.5f, a * 0.9f);
    txt_desenhar_alpha(lv, x + NV_DETF_DET_CHAVE_W, yc - lv.h * 0.5f, a);
    if (i < n - 1) {
      GfxRect d = { x, ly + NV_DETF_DET_LINHA - 1.0f, larguraDetalhes(), 1.0f };
      gfx_cor(d, 0.0f, 1, 1, 1, a * (0.10f + 0.06f * f));
    }
  }
}

static void desenhaElenco(float x, float y, int c, float f, float a) {
  if (a > 0.05f) titulo_tempo_info(&detalheTempo, "detalhe", cat_item(idx), 1);
  const CatItem *ci = cat_item(idx);
  const char *nome = NULL, *papel = NULL, *foto = NULL;
  if (ci && c < ci->nElenco) {
    nome = ci->elenco[c].nome;
    papel = ci->elenco[c].papel;
    if (ci->elenco[c].foto[0]) foto = ci->elenco[c].foto;
  }
  if (ci && ci->nElenco > 0 && c >= ci->nElenco) return;
  // NO CAST IS NOT INVENTED. Here there was a hard-coded reserve
  // (`ELENCO[c % N_ELENCO]`) that filled the row with the cast of
  // "Shrinking", and the result was Spider-Man crediting Jason Segel and
  // Harrison Ford, looking like real data. The same defect as the "14" hard-coded
  // in descoberta.c: a demo value shown as information.
  //
  // The row does not even get here without data, because secaoN returns 0 (and focus_mover
  // skips an empty row). This `return` is the second lock.
  if (!nome || !nome[0]) return;

  if (!ajustes_vidro() && epApple() && f > .005f) {
    float top = y + NV_DETP_EL_AVATAR + NV_DETP_EL_NOME_DY - 8;
    GfxRect info = { x - 12, top, NV_DETP_EL_W + 24, 76 };
    if (!gfx_foco_placa(info, 18.0f / info.h, f, a))
      gfx_cor(info, 18.0f / info.h, .19f, .21f, .23f, .6f * f * a);
  }
  // B2: the tile edge sits on the side margin, flush with the row header.
  cartaoVidro(elencoCartao(x, y), f, a);
  GfxRect av = { x + (NV_DETP_EL_W-NV_DETP_EL_AVATAR)*.5f, y, NV_DETP_EL_AVATAR, NV_DETP_EL_AVATAR };
  // Home focus (focoprof.h): ring only with the setting on, otherwise the avatar
  // grows; depth follows the Cast setting.
  if (epApple()) { if (ajustes_borda_foco() && f > 0.01f) gfx_anel(av,.5f,1.5f,1,1,1,.22f*f*a); }
  else if (!ajustes_vidro()) foco_anel(av, 0.5f, f, a);   // B2: the ink tile is the focus
  av = foco_zoom(av, f);
  GLuint t2 = foto ? tex_obter_larg(foto, NV_DETP_EL_AVATAR) : 0;
  if (t2) {
    gfx_tex_aspect_atual = tex_aspecto(foto);
    // GFX_AVATAR does the cover and the radial mask in the same pass. GFX_CARD
    // rounded the rectangle, but kept the poster framing logic: bands were left over and the photo
    // did not fill the whole circle.
    gfx_rect(av, t2, GFX_AVATAR, 0, 0, 0, 0.0f, 0, 0, 0, a);
    gfx_tex_aspect_atual = 0.0f;
  } else {
    // Without a photo, the initial over #222 (#303030 with focus), which is what the web does
    // with `.movie-cast-avatar-fallback`.
    float lum = 0.133f + 0.055f * f;
    gfx_cor(av, 0.5f, lum, lum, lum, a);
    char ini[5] = {0};
    for (int k = 0; k < 4 && nome[k] && (unsigned char)nome[k] >= 0x20; k++) {
      ini[k] = nome[k];
      if ((nome[k] & 0xC0) != 0x80) { if (k) { ini[k] = 0; break; } }
    }
    TxtLinha li = txt_linha(TXT_TITULO3, ini, 210, 212, 220, 255);
    txt_desenhar_alpha(li, av.x + (av.w - li.w) * 0.5f,
                       av.y + (av.h - li.h) * 0.5f, a * 0.9f);
  }
  float yn = y + NV_DETP_EL_AVATAR + NV_DETP_EL_NOME_DY;
  if (ajustes_vidro()) {   // B2: light text, dark on the focused ink tile
    int cn = (int)(240.0f - 222.0f * f), cp = (int)(196.0f - 150.0f * f);
    TxtLinha ln = txt_linha_corta(TXT_CALLOUT, nome, cn, cn, cn, 255, NV_DETP_EL_W - 20.0f);
    txt_desenhar_alpha(ln, x + (NV_DETP_EL_W-ln.w)*.5f, yn, a);
    if (papel && papel[0]) {
      TxtLinha lp = txt_linha_corta(TXT_CAPTION2, papel, cp, cp, cp, 255, NV_DETP_EL_W - 20.0f);
      txt_desenhar_alpha(lp, x + (NV_DETP_EL_W-lp.w)*.5f, yn + NV_DETP_EL_PAPEL_DY, a);
    }
    return;
  }
  TxtLinha ln = txt_linha_corta(TXT_CALLOUT, nome, epApple()?238:179, epApple()?240:179, epApple()?244:179, 255, NV_DETP_EL_W);
  txt_desenhar_alpha(ln, x + (NV_DETP_EL_W-ln.w)*.5f, yn, a);
  if (papel && papel[0]) {
    TxtLinha lp = txt_linha_corta(TXT_CAPTION2, papel, epApple()?166:128, epApple()?172:128, epApple()?180:128, 255,
                                  NV_DETP_EL_W);
    txt_desenhar_alpha(lp, x + (NV_DETP_EL_W-lp.w)*.5f, yn + NV_DETP_EL_PAPEL_DY, a * 0.95f);
  }
}

// "Avaliacoes" tab. On the web (metaDetailsScreen.js:3699) there are two cards side by side,
// IMDb and TMDB: .movie-rating-card of 160x120, radius 14, background
// rgba(18,23,31,.9) with a 1px border at 16%, logo of 56x28 on top and the value in
// 34/800 below; when the data is missing the card shows "-".
//
// NOTED DIVERGENCE: in a SERIES the web swaps this for a panel of ratings
// PER EPISODE (renderSeriesRatingsPanel), with a season selector. This port
// has no per-episode rating from any source (Cinemeta does not return one), so a series
// shows the same two cards as a film. It is not the web screen; it is what the data
// allows, and two correct cards are better than an empty grid.
#define AVAL_CARD_W  160.0f
#define AVAL_CARD_H  120.0f
#define AVAL_CARD_GAP 16.0f
// 1px outline at 16%, in four strips: there is no border helper in gfx, and
// this same drawing serves the rating card and the comment card.
// `raio` in PIXELS; the conversion to the fraction of the smaller side that gfx expects is
// done here. Passing 14 directly (the CSS radius) made the SDF saturate and the card
// came out square-cornered: the gfx value is a fraction, not pixels.
// POSTER RADIUS, as a fraction of the smaller side: the shader's SDF is normalised.
//
// It exists because five points in this file did `NV_RAIO_CARD / largura`, and
// NV_RAIO_CARD IS ALREADY A FRACTION (0.055). Dividing again by the width gave
// ~0.0003, that is, a square corner: that is why the posters of "Recomendacoes"
// and the filmography photos came out square while the home ones were rounded. The value comes from the same
// `posterCardCornerRadiusDp` as the home, so both screens have the same corner.
// THE DIVISOR IS THE HEIGHT, and this was checked in the shader, not deduced: in
// FS_SDF (gfx.c) the fragment does `p = (uv - 0.5) * vec2(asp, 1.0)` and
// `b = vec2(0.5*asp, 0.5) - r`, that is, the vertical half-extent is always 0.5 and
// `r` is measured against it. Dividing by the SMALLER SIDE, as was here, only works
// for a rectangle wider than tall; on a poster (portrait) the smaller side is
// the WIDTH, and asking for 24/width on a taller height asked for a corner much tighter than the
// 24 px the comment promised. The cap is half the WIDTH measured on the same scale, otherwise a
// rectangle wider than tall ends with a square corner horizontally and a round one vertically.
static float raioCartaz(float w, float h) {
  if (h <= 0.0f) return NV_RAIO_CARD;
  { float r = ajustes_raio_poster_px() / h;
    float teto = 0.5f * w / h;
    if (r > 0.5f)  r = 0.5f;
    if (r > teto)  r = teto;
    return r; }
}

// `raio` arrives in PIXELS and leaves as a fraction of the HEIGHT, for the same reason written in
// raioCartaz: the SDF's `r` is measured against the half-height. Here the rectangle is
// lying down, so the smaller side was the height and the old calculation gave the
// same result by accident: the cap by width was what was missing.
static void moldura(GfxRect r, float raio, float a) {
  float teto = r.h > 0.0f ? 0.5f * r.w / r.h : 0.5f;
  raio = r.h > 0.0f ? raio / r.h : 0.0f;
  if (raio > 0.5f) raio = 0.5f;
  if (raio > teto) raio = teto;
  // TINTED DARK SURFACE, one step above the background. The #2D2D2D grey of the
  // first version competed with the charts and made this tab look like a separate
  // modal; the almost-black navy keeps the hierarchy without becoming a plate.
  if (ajustes_vidro()) { gfx_cor(r, raio, 1, 1, 1, 0.07f * a); return; }
  gfx_cor(r, raio, 0.082f, 0.094f, 0.118f, 0.92f * a);
  // NO OUTLINE LINE. There was a white ring at 14% here that existed to "close" the card
  // over the background art: the owner ordered it removed on 16/09 ("tirar esse contorno daqui tb"), and it was against the rule: on this screen
  // an outline only appears where a fill is impossible, and here the #151820 fill
  // already separates the card from the background by itself.
}

// Tile behind a cast item (mockup B2 .tile): tint only, white 7% + 1 px rim +
// the top light, no blur pass of its own (GLES2: zero per-card backdrop reads).
// Glass off draws nothing, so the old bare look stays. Sizes are untouched.
static void cartaoVidro(GfxRect r, float f, float a) {
  float raio = 24.0f / r.h;
  if (!ajustes_vidro()) return;
  gfx_cor(r, raio, 1, 1, 1, 0.07f * a);
  gfx_vidro_aro(r, raio, 1.0f, 1, 1, 1, 0.12f * a);
  gfx_vidro_luz(r, raio, a);
  if (f > 0.005f) {   // B2 focus: ink fill #F3F2EF + the ring
    gfx_cor(r, raio, 0.953f, 0.949f, 0.937f, f * a);
    plrui_linha_foco(r, 24.0f, f * a);
  }
}

// Disc with the initial (the .av of the mockup), in the colour the name draws.
static void avatarInicial(GfxRect d, const char *nome, TxtEstilo e, float a) {
  static const float COR[6][3] = { { 0.239f, 0.545f, 0.761f }, { 0.761f, 0.239f, 0.420f },
    { 0.478f, 0.498f, 0.569f }, { 0.541f, 0.361f, 0.761f }, { 0.761f, 0.439f, 0.239f },
    { 0.239f, 0.639f, 0.420f } };
  unsigned h = 5381u; const unsigned char *p;
  char ini[8] = "?";
  for (p = (const unsigned char *)(nome ? nome : ""); *p; p++) h = h * 33u + *p;
  if (nome && nome[0]) {
    int n = 1;
    if ((unsigned char)nome[0] >= 0xC0) while (n < 4 && ((unsigned char)nome[n] & 0xC0) == 0x80) n++;
    memcpy(ini, nome, (size_t)n); ini[n] = 0;
    if (n == 1 && ini[0] >= 'a' && ini[0] <= 'z') ini[0] = (char)(ini[0] - 32);
  }
  { const float *c = COR[h % 6u];
    gfx_cor(d, 0.5f, c[0], c[1], c[2], a); }
  { TxtLinha l = txt_linha(e, ini, 255, 255, 255, 255);
    txt_desenhar_alpha(l, d.x + (d.w - (float)l.w) * 0.5f, d.y + (d.h - (float)l.h) * 0.5f, a); }
}

// Rating card: the MARK on top and the value below, like the web's .movie-rating-card
// (logo 56x28, value 34/800). The marks are the web app's own files converted to PNG in art/marcas: drawing a coloured rectangle with
// the initials, which is what was here, looks like a sketch beside
// components that use real art.
static void cartaoNota(float x, float y, int fonte, const char *marca,
                       const char *valor, float a) {
  GfxRect card = { x, y, AVAL_CARD_W, AVAL_CARD_H };
  const char *cam = marca;
  GLuint t;
  moldura(card, 14.0f, a);
  // Drawn mark (MyAnimeList, Roger Ebert, MDBList): with no file, `marca`
  // comes as NULL and the mark box is filled by notasui.
  t = cam ? tex_obter(cam) : 0;
  { TxtLinha lv = txt_linha(TXT_TITULO3, valor, 245, 248, 255, 255);
    float hLogo = 28.0f, hBloco = hLogo + 12.0f + lv.h;
    float yb = y + (AVAL_CARD_H - hBloco) * 0.5f;
    if (t) {
      float ap = tex_aspecto(cam);
      float w;
      if (ap <= 0.0f) ap = 2.0f;
      w = hLogo * ap;
      if (w > 96.0f) { w = 96.0f; hLogo = w / ap; }
      { GfxRect rl = { x + (AVAL_CARD_W - w) * 0.5f, yb, w, hLogo };
        // GFX_CARD and not GFX_TEXTO: text mode paints the shape with the GIVEN COLOUR and
        // throws away the RGB of the texture: the IMDb logo would come out as a white
        // silhouette. Here the mark has to keep its colour.
        gfx_tex_aspect_atual = 0.0f;
        gfx_rect(rl, t, GFX_CARD, 0, 0, 0, 0.0f, 0, 0, 0, a); }
    }
    if (!cam)
      notasui_marca_cartao(fonte, 0, x + AVAL_CARD_W * 0.5f, yb + 14.0f, 28.0f, a);
    txt_desenhar_alpha(lv, x + (AVAL_CARD_W - lv.w) * 0.5f, yb + 28.0f + 12.0f, a);
  }
}

// The ROW of ratings, in the web's order: trakt, imdb, tmdb, tomatoes, audience,
// metacritic, letterboxd. Only a source that HAS a rating gets in: the web does the same
// (`.filter(([,,value]) => value != null)`), and a row of "-" says nothing.
// IMDb comes from the catalogue when mdbList did not answer for it.
// EPISODE RATING CHIP. The colours and bands are the web's
// (ratingToneClass, metaDetailsScreen.js:912, and the rules
// .series-episode-rating-chip.*): >=9 excellent, >=8 great, >=7.5 good,
// >=7 mixed, >=6 bad, >0 terrible. The number is the Trakt rating, not IMDb.
static void corDaNota(int notaDec, float *r, float *g, float *b, float *tx) {
  float rr, gg, bb, t;
  if      (notaDec >= 90) { rr=0.078f; gg=0.643f; bb=0.302f; t=0.97f; }  /* #14a44d */
  else if (notaDec >= 80) { rr=0.180f; gg=0.733f; bb=0.404f; t=0.97f; }  /* #2ebb67 */
  else if (notaDec >= 75) { rr=0.243f; gg=0.722f; bb=0.400f; t=0.97f; }  /* #3eb866 */
  else if (notaDec >= 70) { rr=0.906f; gg=0.706f; bb=0.196f; t=0.10f; }  /* #e7b432 */
  else if (notaDec >= 60) { rr=0.906f; gg=0.298f; bb=0.235f; t=0.97f; }  /* #e74c3c */
  else if (notaDec >  0)  { rr=0.388f; gg=0.224f; bb=0.455f; t=0.97f; }  /* #633974 */
  else                    { rr=0.925f; gg=0.816f; bb=0.239f; t=0.09f; }  /* #ecd03d */
  *r = rr; *g = gg; *b = bb; *tx = t;
}

#define RAT_PIL_W    86.0f
#define RAT_PIL_H    62.0f
#define RAT_PIL_GAP  10.0f
#define RAT_TEMP_H   38.0f
#define RAT_TEMP_GAP 10.0f

// SERIES PANEL: the row of seasons and the grid of chips per episode.
// This is the web's renderSeriesRatingsPanel, which until now had no source here: the series tab fell back to the same
// film cards.
static void desenhaNotasEpisodio(float x, float y, float a) {
  int nt = extras_n_temporadas(), t, i, ne, primeira = 0, cabem;
  if (ratTemp >= nt) ratTemp = 0;
  // WINDOW: with more seasons than fit in the strip (South Park has 27,
  // #79) the row shows a stretch with the chosen one inside, instead of drawing chips off the screen.
  cabem = (int)((NV_TELA_W - ANC(NV_DETP_X) * 2 + RAT_TEMP_GAP) / (58.0f + RAT_TEMP_GAP));
  if (cabem < 1) cabem = 1;
  if (nt > cabem) {
    primeira = ratTemp - cabem / 2;
    if (primeira > nt - cabem) primeira = nt - cabem;
    if (primeira < 0) primeira = 0;
  }
  for (t = primeira; t < nt && t < primeira + cabem; t++) {
    char rot[8];
    float bx = x + (t - primeira) * (58.0f + RAT_TEMP_GAP);
    GfxRect r = { bx, y, 58.0f, RAT_TEMP_H };
    int sel = (t == ratTemp);
    snprintf(rot, sizeof rot, "T%d", extras_temporada_numero(t));
    gfx_cor(r, 0.5f, 1, 1, 1, (sel ? 0.28f : 0.14f) * a);
    { TxtLinha l = txt_linha(TXT_DET_META2, rot, 241, 247, 254, 255);
      txt_desenhar_alpha(l, bx + (58.0f - l.w) * 0.5f,
                         y + (RAT_TEMP_H - l.h) * 0.5f, a); }
  }
  ne = extras_n_eps(ratTemp);
  { float gy = y + RAT_TEMP_H + 18.0f;
    for (i = 0; i < ne; i++) {
      float gx = x + i * (RAT_PIL_W + RAT_PIL_GAP);
      int nd = extras_ep_nota(ratTemp, i);
      float cr, cg, cb, tx;
      char ep[8], nv[8];
      if (gx + RAT_PIL_W > NV_TELA_W - ANC(NV_DETP_X)) break;
      corDaNota(nd, &cr, &cg, &cb, &tx);
      gfx_cor((GfxRect){ gx, gy, RAT_PIL_W, RAT_PIL_H }, 14.0f / RAT_PIL_H,
              cr, cg, cb, a);
      snprintf(ep, sizeof ep, "E%d", extras_ep_numero(ratTemp, i));
      if (nd > 0) { snprintf(nv, sizeof nv, "%.1f", nd / 10.0f); idioma_decimal_texto(nv, ajustes_idioma()); }
      else        snprintf(nv, sizeof nv, "-");
      // 14/700 in the label and 28/800 in the value, from the web
      // (.series-episode-rating-ep and .series-episode-rating-val). TXT_TITULO3 is
      // 48 and overflowed the 62 chip: the "E1" was pushed out of it.
      { int c = (int)(tx * 255.0f);
        TxtLinha le = txt_linha(TXT_MINI, ep, c, c, c, 255);
        TxtLinha lv = txt_linha(TXT_ROW_TITULO, nv, c, c, c, 255);
        float h = le.h + 2.0f + lv.h;
        float yb = gy + (RAT_PIL_H - h) * 0.5f;
        txt_desenhar_alpha(le, gx + (RAT_PIL_W - le.w) * 0.5f, yb, a);
        txt_desenhar_alpha(lv, gx + (RAT_PIL_W - lv.w) * 0.5f, yb + le.h + 2.0f, a); }
    } }
}

static void desenhaAvaliacoes(float x, float y, float a) {
  int i, col = 0;
  for (i = 0; i < EX_NFONTES; i++) {
    int v = extras_nota(i);
    char txt[8];
    // Without mdbList, IMDb still comes from the catalogue, which keeps 0..100; in the vector the
    // scale is "raw x 10", and for imdb the raw is 0..10.
    if (i == EX_IMDB && !v && ajustes_mdblist_fonte(EX_IMDB)) v = notaDe(idx);
    if (!v) continue;
    // On the site's scale (notasfontes.c): 87%, 7.8, 72. Metacritic takes no "%" and Letterboxd is 0 to 5.
    nf_texto(i, v, !ajustes_idioma_ingles(), 0, txt, sizeof txt);
    cartaoNota(x + col * (AVAL_CARD_W + AVAL_CARD_GAP), y, i,
               (i == EX_MAL || i == EX_EBERT || i == EX_MDBSCORE) ? NULL
               : i == EX_METAUSER ? extras_caminho_marca_nome("metacritic")
               : extras_caminho_marca(i), txt, a);
    col++;
  }
}

// "Mais como este" tab: Trakt's /related. A column of titles with the year, and
// not the web's posters: Trakt's related returns an identifier and a name, and
// fetching a poster for twelve titles just to paint this tab would cost twelve
// network requests on every opening. What the tab has to answer is "what is most
// like this", and the name answers it.
// "Mais como este" as POSTERS, not a plain text list: that is how the web
// shows it (renderPreviewRail), and it is what the owner asked for when he saw the raw list. The poster comes
// from Trakt itself, with `extended=images` on /related: fetching art from another service
// would be a request per title just to paint this tab.
// Cast and recommendations occupy independent rows for movies and series.
// Only the recommendations row owns its horizontal focus.
static int relNaLista(void) {
  return foco.fileira == SEC_RELACIONADOS;
}
static int relIndice(void) {
  return foco.coluna;
}

static void desenhaRelacionados(float x, float y, float a, int primeiro, int limite) {
  int n = extras_n_relacionados(), i;
  int naLista = relNaLista();
  int foc = relIndice();
  for (i = primeiro; i < n && i < limite && i < EX_REL_MAX; i++) {
    float cx = x + (i - primeiro) * (REL_CARD_W + REL_CARD_GAP);
    GfxRect r = { cx, y, REL_CARD_W, REL_CARD_H };
    int aceso = naLista && i == foc;
    // CUSTOM POSTER (posterprov.h): the related item only has the id (tt or
    // tmdb:N); the type is that of the title open (Trakt and TMDB return the same).
    const char *po = posterprov_card(extras_relacionado_imdb(i), 0,
                                     ehSerie() ? "series" : "movie",
                                     extras_relacionado_poster(i));
    const char *ano = extras_relacionado_ano(i);
    GLuint t = po[0] ? tex_obter_larg(po, REL_CARD_W) : 0;
    float raio = raioCartaz(REL_CARD_W, REL_CARD_H);
    if (aceso) { relFocoRect = r; snprintf(relFocoArte, sizeof relFocoArte, "%s", po); }
    // The focus highlight is the Home's (focoprof.h): only apple (Dynamic) has the
    // caption panel. The glass/accent card that wrapped art and caption
    // was an 8 px outline that ignored "Focus on the poster".
    if (aceso && epApple()) {
      if (!ajustes_vidro()) {
        float h = 12.0f + 22.0f + (ano[0] ? 6.0f + 18.0f : 0.0f) + 16.0f;
        GfxRect legend = { cx - 10, y + REL_CARD_H + 4, REL_CARD_W + 20, h };
        if (!gfx_foco_placa(legend, 16.0f / legend.h, 1, a))
          gfx_cor(legend, 16.0f / legend.h, .19f, .21f, .23f, .64f * a);
      }
      if (ajustes_borda_foco()) gfx_anel(r,raio,1.5f,1,1,1,.18f*a);
    }
    // Home focus on the poster (focoprof.h): ring only with the setting on, otherwise
    // it grows; brightness and depth follow the Settings.
    float fRel = (aceso && i < N_ITENS) ? animFoco[SEC_RELACIONADOS][i] : 0.0f;
    if (!epApple()) foco_anel(r, raio, fRel, a);
    r = foco_zoom(r, fRel);
    { float aArte = revela_arte(&revRel[i], t != 0, SDL_GetTicks());
      if (t) {
        if (aArte < 0.999f) gfx_cor(r, raio, 0.133f, 0.133f, 0.133f, a);
        gfx_tex_aspect_atual = tex_aspecto(po);
        // B2 caption scrim, in the poster's own pass (rounded, no extra quad).
        if (ajustes_vidro()) { gfx_veu_card_limpar(); gfx_veu_card_por(130.0f / r.h, 0.92f); }
        gfx_rect(r, t, GFX_CARD, fRel, 0, 0, raio, 0, 0, 0, a * aArte);
        gfx_veu_card_limpar();
        gfx_tex_aspect_atual = 0.0f;
      } else if (po[0] && !tex_falhou(po)) {
        gfx_esqueleto(r, raio, 0.133f, 0.133f, 0.133f, a);
      } else {
        gfx_cor(r, raio, 0.133f, 0.133f, 0.133f, a);
      } }
    if (ajustes_vidro()) {   // B2: caption inside the poster, on a bottom scrim
      float w = r.w - 30.0f;
      TxtLinha lt = txt_linha_corta(TXT_DET_META2, extras_relacionado_titulo(i), 245, 245, 245, 255, w);
      TxtLinha la = txt_linha(TXT_MINI, ano, 200, 202, 208, 255);
      float yb = r.y + r.h - 14.0f - (ano[0] ? (float)la.h + 1.0f : 0.0f) - (float)lt.h;
      txt_desenhar_alpha(lt, r.x + 16.0f, yb, a);
      if (ano[0]) txt_desenhar_alpha(la, r.x + 16.0f, yb + (float)lt.h + 1.0f, a * 0.95f);
      continue;
    }
    { int c = aceso ? 255 : 225;
      TxtLinha lt = txt_linha_corta(TXT_DET_META2, extras_relacionado_titulo(i),
                                    c, c, c, 255, REL_CARD_W);
      txt_desenhar_alpha(lt, cx, y + REL_CARD_H + 12.0f, a);
      if (ano[0]) {
        int cy = aceso ? 174 : 156;
        TxtLinha la = txt_linha(TXT_MINI, ano, cy, cy + 2, cy + 9, 255);
        txt_desenhar_alpha(la, cx, y + REL_CARD_H + 12.0f + lt.h + 6.0f,
                           a * 0.95f);
      } }
  }
}

// Production company/network card: TMDB logo centred when there is one, name when there is not
// , the web's `.detail-company-card` makes the same choice (img or span). The card
// is FOCUSABLE and OK opens the entity's browse (the same synthetic TMDB folder as the
// collections).
// THE NETWORK/STUDIO CARD. Three defects in a single capture ("tem logo cagada no
// network and studios", the owner), and all three had the same root: the logo was drawn
// with GFX_CARD.
//
// 1. GFX_CARD IGNORES THE TEXTURE'S ALPHA: it reads only the RGB and cuts by the SDF.
//    Brand logos almost always come cut out over transparency, so what showed was the RGB of the
//    transparent background (black, in most PNGs) as if it were drawing. It was the "square" around the letters.
// 2. GFX_CARD OVER-SCANS 3% on each edge, a parallax margin that only makes sense for a poster. On a wordmark
//    that eats the margin the file itself reserves, and the art comes out with its tips cut off.
// 3. GFX_CARD DARKENS the art by 20% when `foco` is 0 (`cor *= 0.80`). A brand logo has its own
//    colour; darkening it invents another one.
//
// GFX_ARTE solves all three: RGB and alpha whole, cut by the same
// rounded mask, no over-scan and no gain. The monochrome cut stays in
// GFX_MARCA; as the focused surface stays dark, the mark stays light
// while the card takes the configurable accent.
static void desenhaEstudio(float x, float y, int i, float f, float a) {
  GfxRect r0 = { x, y, EST_CARD_W, EST_CARD_H };
  GfxRect r = foco_zoom(r0, f);
  const char *logo = extras_estudio_logo(i);
  const float raio = 14.0f / EST_CARD_H;
  GLuint t;
  // SAME FOCUS AS THE OTHER CARDS ON THE PAGE (focoprof.h): ring only with "Focus on the
  // poster" on, otherwise the card grows; depth by the posters setting. Before, the focus here was a fill in the accent (or the highlight glass) that "Mais como este" and the Cast do not have: on Moderna the studio was
  // the only card on the page with another focus language (owner, 03/10/2026).
  // REST = the same neutral surface as the others (frame).
  // Without a ring the focus cannot be just the 6% growth on a logo card:
  // it rises to the neutral light surface of the focused lines (plrui_linha_foco),
  // with no accent, no halo.
  if (!ajustes_vidro()) foco_anel(r0, raio, f, a);
  moldura(r, 14.0f, a);
  if (!ajustes_borda_foco() && f > 0.01f) plrui_linha_foco(r, 14.0f, f * a);
  if (ajustes_vidro()) foco_anel(r0, raio, f, a);
  // Logo requested by the width the card draws at (h=52, w<=204; cap 256
  // with the margin covering the focus growth): the single 640 decoded a whole
  // wordmark for 52 px of height. See tests/artemenor.c.
  t = logo[0] ? tex_obter_larg(logo, EST_CARD_W - 36.0f) : 0;
  if (t) {
    float ap = tex_aspecto(logo), w, h, fr, fg, fb;
    int recorte;
    if (ap <= 0.0f) ap = 3.0f;
    h = 52.0f; w = h * ap;
    if (w > EST_CARD_W - 36.0f) { w = EST_CARD_W - 36.0f; h = w / ap; }
    recorte = tex_cor_fundo(logo, &fr, &fg, &fb) != 1;
    { float k = r.w / EST_CARD_W;
      GfxRect rl = { r.x + (r.w - w * k) * 0.5f,
                     r.y + (r.h - h * k) * 0.5f, w * k, h * k };
      gfx_tex_aspect_atual = 0.0f;
      // Logo cut always white; a logo with its own background stays as it came.
      if (recorte) {
        float tom = 0.93f;
        gfx_rect(rl, t, GFX_MARCA, 0, 0, 0, 0.0f, tom, tom, tom, a);
      } else {
        gfx_rect(rl, t, GFX_ARTE, 0, 0, 0, 8.0f / h, 1, 1, 1, a);
      } }
  } else {
    int c = f > 0.5f ? 245 : 208;
    TxtLinha ln = txt_linha_corta(TXT_DET_META2, extras_estudio_nome(i),
                                  c, c, 220, 255,
                                  EST_CARD_W - 28.0f);
    txt_desenhar_alpha(ln, r.x + (r.w - ln.w) * 0.5f,
                       r.y + (r.h - ln.h) * 0.5f, a * 0.95f);
  }
}

// "1999-2003" (or just "1999") from the years of the parts; "" if there is no year at all.
static void anosColecao(char *buf, size_t tam) {
  int n = extras_n_colecao(), i, lo = 0, hi = 0;
  for (i = 0; i < n; i++) {
    int v = atoi(extras_colecao_ano(i));
    if (v <= 0) continue;
    if (!lo || v < lo) lo = v;
    if (v > hi) hi = v;
  }
  if (!lo) buf[0] = 0;
  else if (lo == hi) snprintf(buf, tam, "%d", lo);
  else snprintf(buf, tam, "%d\xe2\x80\x93%d", lo, hi);
}

// "3 filmes  ·  1999-2003". "filmes" already exists in the language table.
static void metaColecao(char *buf, size_t tam) {
  char anos[16];
  anosColecao(anos, sizeof anos);
  snprintf(buf, tam, "%d %s%s%s", extras_n_colecao(), i18n("filmes"),
           anos[0] ? "  \xc2\xb7  " : "", anos);
}

// The collection part that is the title open, or -1.
static int parteAtualColecao(void) {
  const CatItem *ci = cat_item(idx);
  int n = extras_n_colecao(), i;
  if (!ci || ci->tmdb <= 0) return -1;
  for (i = 0; i < n; i++)
    if (extras_colecao_tmdb(i) == ci->tmdb) return i;
  return -1;
}

// Poster with the app's corner, skeleton while it downloads and neutral plate with no art.
static void cartazColecao(GfxRect r, const char *po, float a) {
  GLuint t = po[0] ? tex_obter_larg(po, r.w) : 0;
  float raio = raioCartaz(r.w, r.h);
  if (t) {
    gfx_tex_aspect_atual = tex_aspecto(po);
    gfx_rect(r, t, GFX_CARD, 1.0f, 0, 0, raio, 0, 0, 0, a);
    gfx_tex_aspect_atual = 0.0f;
  } else if (po[0] && !tex_falhou(po)) {
    gfx_esqueleto(r, raio, 0.133f, 0.133f, 0.133f, a);
  } else {
    gfx_cor(r, raio, 0.133f, 0.133f, 0.133f, a);
  }
}

// COLLECTION MINI CARD (#194, 2nd round). It was a list of loose names; the owner
// asked for "in the form of a mini card with artwork", different from the row of
// recommendations. One card only: the collection's BACKDROP in the background (reading veil on the left baked into GFX_VITRINE), the name and "N filmes · years" on the left and the posters of the first
// parts in a STAIR on the right. With no backdrop, the stair alone on the neutral surface already says "this is a saga". The focus is the trailer thumbnail's (ring in the highlight colour) or the glass outline.
// GLASS UI (mockup "Detalhe", "Coleção"): a block of 300 with the collection art
// underneath a veil that darkens the left (110deg, 92% up to 35%),
// the name at 40/800, the meta at 60%, the "Ver coleção" pill and two posters
// of 130x195 fanned on the right. Focus: the pill becomes the button in the accent (OK
// opens the saga's list) and the block rises a step, with no ring.
// Music section opens the approved full-screen album page.
static void musAbrir(void) {
  static MusAlbum al;
  const CatItem *ci = cat_item(idx);
  if (!ci || musEstadoAtual(&al) != MUS_PRONTO) return;
  musicaui_abrir(&al, ci->imdb, ci->titulo, atoi(ci->meta), musTemp());
}

static void desenhaMusicas(float x, float y, float f, float a) {
  static MusAlbum al;
  if (musEstadoAtual(&al) != MUS_PRONTO) return;
  GfxRect r = {x,y,MUS_W,MUS_H};
  cartaoVidro(r, 0, a);
  cartazColecao((GfxRect){x+32,y+32,MUS_CAPA,MUS_CAPA},al.capa,a);
  float tx = x+MUS_CAPA+68, tw = MUS_W-MUS_CAPA-104;
  TxtLinha l = txt_linha_corta(TXT_G22M,i18n("Trilha sonora original"),205,210,220,255,tw);
  txt_desenhar_alpha(l,tx,y+40,a);
  txt_bloco_corta(TXT_TITULO3,al.titulo,243,242,239,tx,y+85,tw,52,a,2);
  l = txt_linha_corta(TXT_G22M,al.artista,205,210,220,255,tw);
  txt_desenhar_alpha(l,tx,y+205,a);
  l = txt_linha(TXT_G22M,i18n("Abrir álbum"),243,242,239,255);
  GfxRect pil = {tx,y+MUS_H-92,l.w+64,56};
  float ar,ag,ab; ajustes_acento(&ar,&ag,&ab);
  gfx_cor(pil,.5f,ar,ag,ab,(.15f+.85f*f)*a);
  txt_desenhar_alpha(l,tx+32,pil.y+(pil.h-l.h)*.5f,a);
}

static void desenhaColecao(float x, float y, float f, float a) {
  GfxRect r = { x, y, COL_CARD_W, COL_CARD_H };
  float raio = COL_CARD_RAIO / COL_CARD_H;
  const char *fundo = extras_colecao_fundo();
  GLuint t = fundo[0] ? tex_obter_larg(fundo, COL_CARD_W) : 0;
  int n = extras_n_colecao(), k, nCapas;
  float capaX = x + COL_CARD_W - COL_CARD_PAD - COL_CAPA_W, textoW;

  // Ring only with "Focus on the poster" on (focoprof.h); glass uses the glass card
  // as the ring, over the art, just below.
  if (!ajustes_vidro()) foco_anel(r, raio, f, a);
  // Match the other B2 cards: tint, rim and top light over the shared backdrop.
  else cartaoVidro(r, 0, a);
  if (t) {
    gfx_tex_aspect_atual = tex_aspecto(fundo);
    // Glass: art at 0.8 so the shared backdrop shows through it.
    gfx_rect(r, t, GFX_VITRINE, 1.0f, 0.5f, 0.0f, raio, 0.30f, 0, 0,
             ajustes_vidro() ? a * 0.8f : a);
    gfx_tex_aspect_atual = 0.0f;
  } else {
    if (!ajustes_vidro()) moldura(r, COL_CARD_RAIO, a);
    if (fundo[0] && !tex_falhou(fundo)) gfx_esqueleto(r, raio, 0.12f, 0.12f, 0.13f, a * 0.6f);
  }
  if (ajustes_vidro()) foco_anel(r, raio, f, a);

  // Stair: from back to front, so the first part stays on top.
  nCapas = n < 3 ? n : 3;
  for (k = nCapas - 1; k >= 0; k--) {
    float esc = 1.0f - 0.10f * (float)k;
    float w = COL_CAPA_W * esc, h = COL_CAPA_H * esc;
    GfxRect c = { capaX - COL_CAPA_DX * (float)k + (COL_CAPA_W - w),
                  y + (COL_CARD_H - h) * 0.5f, w, h };
    GfxRect sombra = { c.x - 3.0f, c.y - 3.0f, c.w + 6.0f, c.h + 6.0f };
    gfx_cor(sombra, raioCartaz(sombra.w, sombra.h), 0, 0, 0, a * 0.45f);
    cartazColecao(c, extras_colecao_poster(k), a * (1.0f - 0.18f * (float)k));
  }

  // Text on the left, centred on the card's vertical axis.
  textoW = capaX - COL_CAPA_DX * (float)(nCapas > 1 ? nCapas - 1 : 0)
         - 28.0f - (x + COL_CARD_PAD);
  { char meta[64];
    TxtLinha lm;
    float yt = y + COL_CARD_PAD + 6.0f;
    metaColecao(meta, sizeof meta);
    lm = txt_linha_corta(TXT_DET_META2, meta, 205, 210, 220, 255, textoW);
    { float h = txt_bloco_corta(TXT_TITULO3, extras_colecao_nome(),
                                250, 251, 255, x + COL_CARD_PAD, yt, textoW,
                                52.0f, a, 2);
      txt_desenhar_alpha(lm, x + COL_CARD_PAD, yt + h + 14.0f, a * 0.95f); } }

  // "Ver coleção" PILL (Glass UI mockup "Detalhe"): at rest a neutral glass,
  // on focus the button in the ACCENT with the focus ink: the focus signal that
  // exists with the ring on or off, and the one that says OK opens the saga.
  { float ar, ag, ab, pf = f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
    TxtLinha lr = txt_linha(TXT_DET_META2, i18n("Ver coleção"), 235, 238, 245, 255);
    GfxRect pil = { x + COL_CARD_PAD, y + COL_CARD_H - COL_CARD_PAD - 48.0f,
                    lr.w + 52.0f, 48.0f };
    int tin = ajustes_tinta_foco(), cc;
    ajustes_acento(&ar, &ag, &ab);
    gfx_cor(pil, 0.5f, 1.0f, 1.0f, 1.0f, 0.14f * (1.0f - pf) * a);
    if (pf > 0.01f) gfx_cor(pil, 0.5f, ar, ag, ab, pf * a);
    cc = (int)(235.0f + (float)(tin - 235) * pf);
    lr = txt_linha(TXT_DET_META2, i18n("Ver coleção"), cc, cc, cc, 255);
    txt_desenhar_alpha(lr, pil.x + 26.0f, pil.y + (pil.h - lr.h) * 0.5f, a); }
}

// COLLECTION LIST SCREEN. The whole saga, in release order (extras already
// sorts it), one part per line: poster, title, year and rating, and the short synopsis.
// The part that is the title open takes "Você está aqui" ("You are here"). Background = the collection's backdrop
// dissolved into the page background (the same GFX_VITRINE as the home highlight,
// in a single pass), the left column presents the collection.
static void abrirListaColecao(void) {
  int atual = parteAtualColecao();
  if (extras_n_colecao() < 1) return;
  colListaAberta = 1;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueColecao);
#endif
  colListaFoco = atual >= 0 ? atual : 0;
  { float passo = COLL_LIN_H + COLL_LIN_GAP;
    float alvo = (float)colListaFoco * passo - (NV_TELA_H * 0.35f - colecaoTopo());
    colListaScroll = alvo > 0.0f ? alvo : 0.0f;
    colListaVel = 0.0f; }
}

// OK on a part of the saga (short tap). The part carries only the TMDB id: the path
// is the same as an actor's credit. OK on the part that is already open only
// closes the list.
static void abrirParteColecao(void) {
  long t = extras_colecao_tmdb(colListaFoco);
  if (colListaFoco != parteAtualColecao() && t > 0)
    desc_pedir_titulo_tmdb(t, "movie");
  colListaAberta = 0;
}

static void eventoListaColecao(const SDL_Event *e) {
  int n = extras_n_colecao(), k;
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) { colListaAberta = 0; return; }
  // The list is vertical: LEFT had no use and now asks for the sidebar over it, like
  // the edge of any row on the page (owner, 03/10).
  if (k == SDLK_LEFT) { pediuMenu = 1; return; }
  if (k == SDLK_DOWN && colListaFoco + 1 < n) colListaFoco++;
  else if (k == SDLK_UP) { if (colListaFoco > 0) colListaFoco--; }
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) abrirParteColecao();
}

static void desenhaListaColecao(float a) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  const char *fundo = extras_colecao_fundo();
  GLuint tf = fundo[0] ? tex_obter(fundo) : 0;
  int n = extras_n_colecao(), atual = parteAtualColecao(), i;
  GfxRect areaLista = colecaoListaRect();
  float lx = areaLista.x, lw = areaLista.w;
  float passo = COLL_LIN_H + COLL_LIN_GAP;

  // LIST BACKGROUND: ALWAYS Frost or blurred art, never the raw art ("em
  // colecoes deixa o fundo sempre frost ou blur, ta feio assim", 04/10/2026).
  // Settings > Background = Frost stays Frost; any other becomes the collection's
  // blurred art (fundo.c: the defocused art), and without the art it still falls back to Frost.
  { int modo = fundo_modo() == FUNDO_FROST ? FUNDO_FROST : FUNDO_BORRADA;
    if (modo == FUNDO_BORRADA && (!fundo[0] || !tf))
      modo = FUNDO_FROST;
    gfx_cor(tela, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);
    fundo_desenhar_modo(modo, tela, 0.0f, fundo, a);
  }

  // --- coluna da colecao --------------------------------------------------
  { const char *capa = extras_colecao_capa();
    GfxRect rc = { ANC(NV_DETP_X), COLL_TOPO, 240.0f * gfx_poster_k(), 360.0f * gfx_poster_k() };
    float y, tx = ANC(NV_DETP_X), tw = COLL_ESQ_W;
    if (detalheRetrato()) {
      rc.w = COLL_PO_W; rc.h = COLL_PO_H;
      tx += rc.w + 32.0f; tw = NV_TELA_W - ANC(NV_DETP_X) - tx;
    }
    char meta[64];
    if (!capa[0]) capa = extras_colecao_poster(0);
    cartazColecao(rc, capa, a);
    y = rc.y + rc.h + 30.0f;
    if (detalheRetrato()) y = COLL_TOPO;
    y += txt_bloco_corta(TXT_TITULO3, extras_colecao_nome(), 250, 251, 255,
                         tx, y, tw, 56.0f, a, 3) + 10.0f;
    metaColecao(meta, sizeof meta);
    { TxtLinha lm = txt_linha_corta(TXT_DET_META2, meta, 175, 180, 190, 255, tw);
      txt_desenhar_alpha(lm, tx, y, a);
      y += lm.h + 20.0f; }
    if (extras_colecao_sinopse()[0])
      sinopse_bloco_corta(TXT_DET_META2, extras_colecao_sinopse(), 190, 195, 205,
                      tx, y, tw, 32.0f, a * 0.9f, detalheRetrato() ? 3 : 7);
  }

  // --- partes -----------------------------------------------------------
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo()) { float area = areaLista.h;
    toquerol_vincular(&toqueColecao, areaLista, gfx_escala(),
                     0, n * passo - area, 1, &colListaScroll);
    ponteiro_rolagem(toqueColecaoRolar);
    gfx_recorte(lx, areaLista.y, lw, area); }
#endif
  for (i = 0; i < n; i++) {
    float ly = colecaoTopo() + (float)i * passo - colListaScroll;
    GfxRect lin = { lx, ly, lw, COLL_LIN_H };
    int foc = (i == colListaFoco);
    float tx = lx + 13.0f + COLL_PO_W + 32.0f, tw = lx + lw - 32.0f - tx, ty;
    if (ly + COLL_LIN_H < 0.0f || ly > NV_TELA_H) continue;
#ifdef NV_TOUCH_UI
    ponteiro_alvo_faixa(lx, ly, lw, COLL_LIN_H, colecaoTopo(), NV_TELA_H - 60,
                       toqueColecaoFocar, NULL, i, 0);
#endif
    if (foc) {
      plrui_linha_foco(lin, 20.0f, a);   // a mesma linha em foco dos Ajustes/Agenda
    } else {
      moldura(lin, 20.0f, a * 0.55f);
    }
    { GfxRect rp = { lx + 13.0f, ly + (COLL_LIN_H - COLL_PO_H) * 0.5f,
                     COLL_PO_W, COLL_PO_H };
      if (foc) { colFocoRect = rp; snprintf(colFocoArte, sizeof colFocoArte, "%s", extras_colecao_poster(i)); }
      cartazColecao(rp, extras_colecao_poster(i), a); }
    ty = ly + 30.0f;
    { int c = foc ? 255 : 232;
      float wSelo = 0.0f;
      TxtLinha lsel = { 0 };
      if (i == atual) {
        lsel = txt_linha(TXT_CAPTION2, "Você está aqui", 0, 0, 0, 255);
        wSelo = lsel.w + 28.0f + 16.0f;
      }
      { TxtLinha lt = txt_linha_corta(TXT_ROW_TITULO, extras_colecao_titulo(i),
                                      c, c, c, 255, tw - wSelo);
        txt_desenhar_alpha(lt, tx, ty, a);
        if (i == atual) {
          float ar, ag, ab;
          int tin;
          GfxRect pil = { tx + lt.w + 16.0f, ty + (lt.h - 36.0f) * 0.5f,
                          lsel.w + 28.0f, 36.0f };
          ajustes_acento(&ar, &ag, &ab);
          tin = ajustes_tinta_foco();
          gfx_cor(pil, 0.5f, ar, ag, ab, a);
          lsel = txt_linha(TXT_CAPTION2, "Você está aqui", tin, tin, tin, 255);
          txt_desenhar_alpha(lsel, pil.x + 14.0f, pil.y + (pil.h - lsel.h) * 0.5f, a);
        }
        ty += lt.h + 12.0f; } }
    // TMDB year and rating on the same line, the star in the ratings' yellow.
    { const char *ano = extras_colecao_ano(i);
      int nota = extras_colecao_nota(i);
      float mx = tx;
      if (ano[0]) {
        TxtLinha la = txt_linha(TXT_DET_META2, ano, 175, 180, 190, 255);
        txt_desenhar_alpha(la, mx, ty, a);
        mx += la.w + 22.0f;
      }
      if (nota > 0) {
        char nb[8];
        GfxRect ic = { mx, ty + 3.0f, 22.0f, 22.0f };
        TxtLinha ln;
        snprintf(nb, sizeof nb, idioma_ponto_decimal(ajustes_idioma()) ? "%d.%d" : "%d,%d", nota / 10, nota % 10);
        ln = txt_linha(TXT_DET_META2, nb, 175, 180, 190, 255);
        gfx_icone(ic, "aj_star", 0.96f, 0.77f, 0.09f, a);
        txt_desenhar_alpha(ln, mx + 30.0f, ty, a);
      }
      ty += 40.0f; }
    if (extras_colecao_sinopse_parte(i)[0])
      sinopse_bloco_corta(TXT_DET_META2, extras_colecao_sinopse_parte(i),
                      foc ? 205 : 170, foc ? 210 : 175, foc ? 220 : 185,
                      tx, ty, tw, 31.0f, a, 3);
  }
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo()) gfx_sem_recorte();
#endif
}

// "Comentarios" tab: Trakt's /comments/likes, the most liked first. One
// line with the user and the likes, and the text broken below.
// Comments in CARDS side by side, with the same frame as the rating cards,
// so they do not end up as loose text in the middle of a screen made of components.
// COMMENT CARD IN THE REFERENCE'S FORMAT. MEASURED on the TCL: 722x466, gap
// of 25, corner ~20. What was here was 560x240 with the name and the likes on the
// SAME line: the card fit three lines of text and cut off the rest, and the rating
// of whoever commented did not appear.
//
// The reference splits it into three blocks, and the order matters: NAME alone at the top,
// TEXT in the middle taking up what is left, and a footer "10/10  17 curtidas" stuck to the base. Read the name, decide whether it interests you, and only then read: in that order.
// Section header, as in the reference: the trakt WORDMARK, "Comentários" beside it, "Avaliações do Trakt" below, and the selector "Série | Episódio".
//
// None of this existed: the cards appeared loose, without saying where they came from
// or that there were two sets. The selector is not decoration: an EPISODE's comment is
// another query to Trakt, and without it half the content was unreachable.
#define COM_PILL_H    64.0f
#define COM_PILL_PAD  34.0f
// Height of the header, measured the same way that cabecalhoComentarios walks it:
// 46 for the title + 44 for the subtitle + the pills (series only) + 28 of breathing room. It comes from a function and not a constant precisely because the film's is
// smaller: hard-coding one number would leave one of the two wrong.
// ACTIVE TAB BASE in a series: the ABSOLUTE y where the content of the SEC_ELENCO
// slot ends.
//
// It exists because that slot draws things of VERY different heights depending on
// the tab: the cast is ~230, but "Mais como este" has posters of 318 plus the label.
// The Trakt section was stacked from the CAST's height always, so when choosing
// "Recomendações" the posters came down over it. One height cannot be used: using the
// larger one would push Trakt away from the cast for no reason, and using the
// smaller one is the defect the owner saw.
static float baseDaAbaAtiva(void) {
  // The cast is drawn in epElencoY() itself; the other tabs at EL_Y + 40
  // (the `yAba` of desenhaSecao). They are two different starting points.
  switch (abaIdDe(abaInfo)) {
    case ABA_RELACIONADOS:
      return epElencoY() + 40.0f + REL_CARD_H + 12.0f
           + NV_DETP_EL_LINHA * 2.0f;          // titulo + ano sob o cartaz
    case ABA_AVALIACOES:
      if (ehSerie() && extras_n_temporadas() > 0)
        return epElencoY() + 40.0f + RAT_TEMP_H + 18.0f + RAT_PIL_H;
      return epElencoY() + 40.0f + AVAL_CARD_H;
    case ABA_COLECAO:
      return epElencoY() + 40.0f + COL_CARD_H;
    default:
      return epElencoY() + NV_DETP_EL_AVATAR + NV_DETP_EL_NOME_DY
           + NV_DETP_EL_PAPEL_DY + NV_DETP_EL_LINHA * 2.0f;
  }
}

static float alturaCabComentarios(void) {
  return NV_DETF_CAB_H + NV_DETF_CAB_GAP + (ehSerie() ? COM_PILL_H + 28.0f : 0.0f);
}

// Selector labels, at file scope: the column count and the item width
// need them outside the drawing.
static const char *COM_ROT[2] = { "Série", "Episódio" };
// The episode pill SAYS which episode: "Episódio · T1E3". Without it the person
// has no way of knowing that the cards follow the episode in focus in the row above
// (the owner's request, #78). The text already comes translated piece by piece because
// the assembled line is not in the language table.
static const char *rotuloPilulaCom(int k) {
  static char buf[64];
  int t = 0, ep = 0;
  if (k != 1) return COM_ROT[0];
  if (episodioDosComentarios(&t, &ep) && t >= 0 && ep > 0) {
    char te[24];
    snprintf(te, sizeof te, i18n("T%dE%d"), t, ep);
    snprintf(buf, sizeof buf, "%s  \xc2\xb7  %s", i18n(COM_ROT[1]), te);
    return buf;
  }
  return COM_ROT[1];
}

// The comments row has TWO natures in sequence: the selector pills (series only) and, after them,
// the CARDS.
//
// The cards needed to become columns: they were drawn three and that was it, without focus,
// so the other five that Trakt sends (EX_COMENT_MAX = 8) were unreachable: that was the "couldn't navigate the comments".
static int nPilulasCom(void) { return ehSerie() ? 2 : 0; }
static int nCartoesCom(void) {
  int n = (ehSerie() && comentEp) ? extras_n_comentarios_ep()
                                 : extras_n_comentarios();
  return n > EX_COMENT_MAX ? EX_COMENT_MAX : n;
}

static float larguraPilulaCom(const char *rot) {
  TxtLinha l = txt_linha(TXT_PLR_CORPO, rot, 255, 255, 255, 255);
  return l.w + COM_PILL_PAD * 2;
}

// Desenha o cabecalho e devolve o Y onde os CARTOES comecam.
static float cabecalhoComentarios(float x, float y, float a) {
  float yy = y;
  // The .dh header of the mockup: "O que estão dizendo" at 34/700, the complement
  // "avaliações no Trakt" at 45% and the count on the right at 40%. It was the
  // Trakt wordmark with the subtitle underneath: two titles for one thing.
  { int daSerie = !(ehSerie() && comentEp);
    int n = daSerie ? extras_n_comentarios() : extras_n_comentarios_ep();
    TxtLinha lc = txt_linha(TXT_LOG_T34, i18n("O que estão dizendo"), 243, 242, 239, 255);
    TxtLinha ls = txt_linha(TXT_G18R, i18n("avaliações no Trakt"), 243, 242, 239, 115);
    float base = yy + NV_DETF_CAB_H, yl = base - (float)lc.h;
    txt_desenhar_alpha(lc, x, yl, a);
    txt_desenhar_alpha(ls, x + (float)lc.w + 16.0f, yl + (float)lc.h - (float)ls.h - 4.0f, a);
    if (n > 0) {
      char b[12]; snprintf(b, sizeof b, "%d", n);
      { TxtLinha ln = txt_linha(TXT_ILHA_NUM, b, 243, 242, 239, 102);
        txt_desenhar_alpha(ln, NV_TELA_W - ANC(NV_DETP_X) - (float)ln.w,
                           yl + (float)lc.h - (float)ln.h - 4.0f, a); } }
    yy = base + NV_DETF_CAB_GAP; }

  // The two pills. In a FILM only the series one exists: there is no episode , so the
  // whole row disappears instead of showing a dead control.
  if (ehSerie()) {
    float px = x;
    int k;
    int fileira = SEC_COMENTARIOS;
    for (k = 0; k < 2; k++) {
      float w = larguraPilulaCom(rotuloPilulaCom(k));
      GfxRect r = { px, yy, w, COM_PILL_H };
      // MEASURED on the reference: the CHOSEN pill is WHITE with dark text, and the
      // other is #2D2D2D with white text. It is the opposite of the season pills,
      // where the chosen one stays dark and only the text whitens: they are two components with their own
      // rules, and I had applied the wrong rule here.
      //
      // That is why the FOCUS cannot be the inversion: the inversion is already the
      // "chosen" state. The white ring stays, which is the app's other focus language
      // and does not clash with anything.
      float f = (nivel >= 1 && foco.fileira == fileira && foco.coluna == k)
                ? animFoco[fileira][k] : 0.0f;
      int sel = (comentEp == k);
      // FOCUS: white ring on the DARK pill, GROWTH on the white pill.
      //
      // A white ring around a white fill leaves a dark gap
      // between the two, and that gap is the "strange halo": two whites
      // separated by a black line, which reads neither as focus nor as selection.
      // On the already inverted pill the focus is marked by SIZE, which is the same language
      // measured on the hero's circular buttons.
      //
      // REVISED on 16/09/2026 (the NV_COR_FOCO rule, layout.h): the FOCUS is the
      // filled pill in the highlight colour with dark text, no ring. The
      // CHOSEN pill without focus is marked by the #6e6e6e border (3.9:1 over
      // the background): "where you are" and "where the focus is" are
      // two things, and white is only the second. Before, the chosen one was white and
      // the focused one had a ring; with the focus also white there would be two whites.
      // CORRECTED on 16/09/2026, the owner looking at the capture: "aqui tem que ser
      // fill quando selecionado e nao o contorno". The chosen-but-unfocused one
      // was the #6e6e6e outline, and an outline is exactly what the rule forbids.
      //
      // The THREE states became three FILLS of the same family, like the Library's tab bar:
      // full highlight on the focused one, highlight at 60% on the chosen one at rest,
      // #2D2D2D on the one that is neither. They are three well-separated steps of brightness, and none of them is a ring.
      { float cresce = 1.0f + 0.07f * f;
        float dw = r.w * (cresce - 1.0f), dh = r.h * (cresce - 1.0f);
        GfxRect rc = { r.x - dw * 0.5f, r.y - dh * 0.5f, r.w + dw, r.h + dh };
        float lum = 0.176f;                     // #2D2D2D
        foco_anel(rc, NV_RAIO_PILL, f, a);      // only with "Foco no cartaz" on
        if (ajustes_vidro()) {
          gfx_vidro_material(rc, NV_RAIO_PILL, GFX_VIDRO_DENS, a);
          if (sel) { float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
            gfx_cor(rc, NV_RAIO_PILL, ar, ag, ab, 0.20f * a); }
          gfx_vidro_pilula_cheia(rc, NV_RAIO_PILL, f, a);
        } else {
        gfx_cor(rc, NV_RAIO_PILL, lum, lum, lum, a);
        if (f > 0.01f) { float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
                         gfx_cor(rc, NV_RAIO_PILL, ar, ag, ab, f * a); }
        else if (sel) { float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
                        gfx_cor(rc, NV_RAIO_PILL, ar * 0.6f, ag * 0.6f,
                                ab * 0.6f, a); }
        }
        r = rc; }
      // THE TEXT INK IS CALCULATED, not hard-coded: the highlight colour is the person's
      // choice in Settings, and with a dark highlight black on its 60%
      // would be the same contrast defect in reverse. Rec.709 luminance of the surface the text is going to stand on, in a STEP in the middle
      // of the spring (f > 0.5) because the already rasterised line does not change colour.
      { float ar, ag, ab, ls; int cor;
        ajustes_acento(&ar, &ag, &ab);
        if (f > 0.5f)   ls = 0.2126f*ar + 0.7152f*ag + 0.0722f*ab;
        else if (sel)   ls = (0.2126f*ar + 0.7152f*ag + 0.0722f*ab) * 0.6f;
        else            ls = 0.176f;
        cor = (ls > 0.55f) ? 17 : 255;
        if (f > 0.5f) cor = ajustes_tinta_foco();   // a tinta do acento (claros: escura)
        if (ajustes_vidro()) cor = f > 0.5f ? gfx_vidro_tinta(1.0f) : 255;   // so o foco e cheio
        { TxtLinha l = txt_linha(TXT_PLR_CORPO, rotuloPilulaCom(k), cor, cor, cor, 255);
          txt_peso(l, r.x + (r.w - l.w) * 0.5f, r.y + (r.h - l.h) * 0.5f, a, 0.5f); } }
      if (nivel >= 1 && foco.fileira == SEC_COMENTARIOS && ehSerie() && k == 1 && k == foco.coluna) desenhaBarraHold(r, SDL_GetTicks(), a, 0);
      px += w + COM_PILL_GAP;
    }
    // The gesture (holding OK) only appears on the island, the first time (COM_DICA_CHAVE).
    yy += COM_PILL_H + 28.0f;
  }
  return yy;
}

// Match the B2 tint for both focused and resting comment cards.
static void cartaoComentario(GfxRect card, float raio, float a) {
  if (!ajustes_vidro()) {
    gfx_cor(card, raio, 0.082f, 0.094f, 0.118f, 0.92f * a);
    return;
  }
  cartaoVidro(card, 0, a);
}

static void abrirComentario(int i) {
  int ep = ehSerie() && comentEp;
  int n = ep ? extras_n_comentarios_ep() : extras_n_comentarios();
  if (i < 0 || i >= n) return;
  char data[64];
  desc_data_extenso(extras_comentario_data(ep, i), data, sizeof data);
  sinopse_comentario(ep ? extras_comentario_ep_usuario(i) : extras_comentario_usuario(i),
                    ep ? extras_comentario_ep_texto(i) : extras_comentario_texto(i), data,
                    ep ? extras_comentario_ep_nota(i) : extras_comentario_nota(i),
                    ep ? extras_comentario_ep_curtidas(i) : extras_comentario_curtidas(i),
                    extras_comentario_respostas(ep, i), extras_comentario_spoiler(ep, i), i + 1, n);
  comLeitorIndice = i;
}

static void desenhaComentarios(float x, float y, float a) {
  int daSerie = !(ehSerie() && comentEp);
  int n = daSerie ? extras_n_comentarios() : extras_n_comentarios_ep();
  int i;
  y = cabecalhoComentarios(x, y, a);
  // Loading and "none" are the SAME empty list; without separating the two, the episode
  // seemed to never have any comment at all.
  if (n == 0) {
    const char *msg = (!daSerie && extras_comentarios_ep_carregando())
                    ? "Carregando comentários…"
                    : "Nenhum comentário ainda.";
    TxtLinha l = txt_linha(TXT_DET_META2, msg, 150, 154, 163, 255);
    txt_desenhar_alpha(l, x, y, a * 0.9f);
    return;
  }
  // ALL the cards, not three: the others that Trakt sends were unreachable. What limits what appears is the side clipping below, and what brings in those off the screen is the row's horizontal scrolling.
  for (i = 0; i < n; i++) {
    float cx = x + i * (COM_CARD_W + COM_CARD_GAP) - scrollSec[SEC_COMENTARIOS];
    GfxRect card = { cx, y, COM_CARD_W, COM_CARD_H };
    int foc = (nivel >= 1 && foco.fileira == SEC_COMENTARIOS &&
               foco.coluna - nPilulasCom() == i);
    float px, larg;
    // Off the screen on both sides: not even drawn. There are up to 8 cards of 722 px, and
    // painting the ones nobody sees costs fill on a device where fill is the scarce resource.
    if (cx > NV_TELA_W || cx + COM_CARD_W < 0.0f) continue;
    char rodape[64];
    px = cx + COM_PAD; larg = COM_CARD_W - COM_PAD * 2;
    // FILLED FOCUS, NOT OUTLINED. It was a ring in the highlight colour around
    // the card; the owner ordered the outline removed here too. The focused card
    // becomes the light surface #F5F5F5 and the three lines of text invert ,
    // the same language as the rest of the app (font sheet, side panel, Agenda).
    //
    // The change is in a STEP and not interpolated: `txt_linha` keeps the line
    // already rasterised in the requested colour, so a colour that varies per frame would be a
    // new cache entry per frame.
    cartaoComentario(card, 20.0f / COM_CARD_H, a);
    int tintaEsc = 1;   // tinta escura sobre o foco (realce claro); 0 = clara
    // Shared translucent focus surface; glass text stays light.
    const int focCor = foc && !ajustes_vidro();
    if (foc && ajustes_vidro())
      plrui_linha_foco(card, 20.0f, a);
    else if (foc) { float fr, fg, fb; tintaEsc = ajustes_acento_tinta(&fr, &fg, &fb) < 0.5f;
      gfx_cor(card, 20.0f / (COM_CARD_W < COM_CARD_H ? COM_CARD_W
                                                     : COM_CARD_H),
              fr, fg, fb, a); }

    // LANGUAGE LABEL ("EN") when the comment is NOT in the interface's language: the text is a person's
    // and is not translated, but the person learns why it is in another language. Those in her language come first
    // (extras.c) and carry no label.
    const char *lingCom = daSerie ? extras_comentario_lingua(i)
                                  : extras_comentario_ep_lingua(i);
    float larguraTag = 0.0f;
    if (lingCom[0]) {
      char tag[8]; size_t q;
      for (q = 0; q < sizeof tag - 1 && lingCom[q]; q++)
        tag[q] = (char)((lingCom[q] >= 'a' && lingCom[q] <= 'z') ? lingCom[q] - 32 : lingCom[q]);
      tag[q] = 0;
      { TxtLinha lt = txt_linha(TXT_CAPTION2, tag,
                                focCor ? (tintaEsc ? 88 : 215) : 132, focCor ? (tintaEsc ? 90 : 216) : 138,
                                focCor ? (tintaEsc ? 96 : 222) : 150, 255);
        txt_desenhar_alpha(lt, px + larg - lt.w, y + COM_PAD + 6.0f, a * 0.9f);
        larguraTag = lt.w + 14.0f; }
    }
    { TxtLinha lu = txt_linha_corta(TXT_ROW_TITULO,
                                    daSerie ? extras_comentario_usuario(i)
                                            : extras_comentario_ep_usuario(i),
                                    focCor ? (tintaEsc ? 17 : 255) : 238, focCor ? (tintaEsc ? 17 : 255) : 241,
                                    focCor ? (tintaEsc ? 20 : 255) : 248, 255, larg - larguraTag);
      txt_desenhar_alpha(lu, px, y + COM_PAD, a); }

    // The text stops BEFORE the footer: without the line cap it ran over
    // the likes. 6 lines of 30 end at 246; the footer starts at 288.
    // Reuse Agenda's cached wrapping; focus colors do not change line breaks.
    agendaui_sinopse(TXT_DET_META2, extras_comentario_spoiler(!daSerie, i)
                       ? i18n("Spoiler — OK para revelar")
                       : daSerie ? extras_comentario_texto(i) : extras_comentario_ep_texto(i),
                     px, y + COM_PAD + 42.0f, larg, 30.0f, 6,
                     focCor ? (tintaEsc ? 45 : 235) : 190,
                     focCor ? (tintaEsc ? 47 : 236) : 195,
                     focCor ? (tintaEsc ? 52 : 240) : 205, a * 0.95f);

    { int nota = daSerie ? extras_comentario_nota(i)
                         : extras_comentario_ep_nota(i);
      int cur  = daSerie ? extras_comentario_curtidas(i)
                         : extras_comentario_ep_curtidas(i);
      if (nota > 0)
        snprintf(rodape, sizeof rodape, i18n("%d/10   %d curtidas"), nota, cur);
      else
        snprintf(rodape, sizeof rodape, i18n("%d curtidas"), cur);
      { TxtLinha lr = txt_linha(TXT_CAPTION2, rodape,
                                focCor ? (tintaEsc ? 88 : 215) : 132, focCor ? (tintaEsc ? 90 : 216) : 138,
                                focCor ? (tintaEsc ? 96 : 222) : 150, 255);
        txt_desenhar_alpha(lr, px, y + COM_CARD_H - COM_PAD - lr.h, a * 0.9f); } }
  }
}

// --- THE TWO ON-DEMAND SECTIONS ---------------------------------------------
//
// THE CALL TO ACTION: what the section shows before anyone enters it. Three lines in the
// SAME typography and the SAME gaps as the header of the two modules uses
// (TXT_HEADLINE, then TXT_DET_META2), so the title does not jump when the real panel is
// born over it: only the body appears below.
//
// The third line says the COST. It is not a technical excuse leaking onto the screen: it is the
// answer to the question the drawing raises on its own ("why is this empty if everything else has already loaded?"). The same thing that the comments section answers
// with the "Série | Episódio" selector, which also only fetches when chosen.
static float desenhaChamada(float x, float y, const char *titulo,
                            const char *fonte, const char *custo, float a) {
  // On Glass UI the title is the section header's (34/700) and the two support lines
  // at 18 to 55% and 40%.
  TxtLinha lt = txt_linha(TXT_LOG_T34, i18n(titulo), 243, 242, 239, 255);
  TxtLinha lf = txt_linha_corta(TXT_G18R, i18n(fonte), 243, 242, 239, 140,
                                NV_TELA_W - ANC(NV_DETP_X) * 2);
  TxtLinha lc = txt_linha_corta(TXT_G18R, i18n(custo), 243, 242, 239, 102,
                                NV_TELA_W - ANC(NV_DETP_X) * 2);
  txt_desenhar_alpha(lt, x, y, a);
  txt_desenhar_alpha(lf, x, y + lt.h + 6.0f, a * 0.95f);
  txt_desenhar_alpha(lc, x, y + lt.h + 6.0f + lf.h + 10.0f, a * 0.9f);
  return lt.h + 6.0f + lf.h + 10.0f + lc.h;
}

// SEASON NUMBERS (series only): the three cards of serieaud_bloco, with the episode in focus = the focused column (or the last remembered one, with the focus out).
static void desenhaNumeros(float x, float y, float a) {
  SaBloco b;
  int t = audTemp();
  if (t < 0) return;
  memset(&b, 0, sizeof b);
  b.temporada = extras_temporada_numero(t);
  b.tempIdx = t;
  b.sel = (nivel >= 1 && foco.fileira == SEC_NUMEROS) ? foco.coluna
                                                      : foco.colunaLembrada[SEC_NUMEROS];
  if (b.sel < 0 || b.sel >= secaoN(SEC_NUMEROS)) b.sel = 0;
  b.selEp = extras_ep_numero(t, b.sel);
  b.aberto = audAberta && audTempAberta == b.temporada;
  b.notas = notasDados();
  serieaud_bloco(x, y, &b, a);
}

// QUOTES ON THE LEFT, RECORD ON THE RIGHT. They are two different sources (Wikiquote and
// Wikidata) with VERY different coverage: 11 of 14 films have quotes, 2 of
// 12 series; the Wikidata record almost always has some field, and that is why
// they sit side by side and not one under the other: the right column is what
// stops the section from being a whole screen with a line of "none" in the middle.
static GfxRect frasesColuna(float x, float y, float hq, int fatos) {
  if (detalheRetrato())
    return (GfxRect){x, y + (fatos ? hq + 48.0f : 0), NV_TELA_W - ANC(NV_DETP_X) * 2, 0};
  return (GfxRect){x + (fatos ? FR_COL_W + FR_COL_GAP : 0), y,
    fatos ? NV_TELA_W - ANC(NV_DETP_X) * 2 - FR_COL_W - FR_COL_GAP : FR_COL_W, 0};
}
static float desenhaFrases(float x, float y, float a) {
  // 1.7.4: o componente antigo (frases | ficha de producao), em filme e serie.
  GfxRect q = frasesColuna(x, y, 0, 0), f;
  float hq, hf;
  if (!frasesAberta)
    return desenhaChamada(x, y, "Frases e ficha de produção",
                          "Wikiquote e Wikidata — nada escrito por nós",
                          "Duas consultas: carrega quando você desce até aqui",
                          a);
  hq = seriefrases_desenhar(q);
  f = frasesColuna(x, y, hq, 1);
  hf = seriefrases_desenhar_fatos(f);
  if (detalheRetrato()) return hq + 48.0f + hf;
  return hq > hf ? hq : hf;
}

// POINTER (#99). r < 0 = the hero's `c` button (level 0); otherwise section r, column
// c (level 1): the same variables the arrows move in detail_evento.
static void ponteiroDetalhe(int r, int c) {
  if (corpoSobArte()) return;
  if (r < 0 && c == DET_PTR_AMIGOS) { nivel = 0; focoAmigos = 1; return; }
  if (r < 0) {
    focoAmigos = 0;
    if (c < 0 || c >= nBotoes()) return;
    nivel = 0; botao = c;
    return;
  }
  if (r >= N_SECOES || c < 0 || c >= secaoColunas(r)) return;
  nivel = 1;
  foco.fileira = r; foco.coluna = c; foco.colunaLembrada[r] = c;
}
// Height of the clickable area of a section item; 0 = a section the pointer does not
// focus item by item (single drawing, inner list with its own focus).
static float alturaAlvo(int r) {
  switch (r) {
    case SEC_TEMPORADAS: return NV_DETP_TEMP_H;
    case SEC_EPISODIOS:  return epCardH();
    case SEC_ABAS_INFO:  return NV_DETP_ABA_H;
    case SEC_TRAILERS:   return NV_DETF_TR_VIDEO_H;
    case SEC_ESTUDIOS:   return EST_CARD_H;
    case SEC_RELACIONADOS: return REL_CARD_H + 72.0f;
    case SEC_COLECAO:    return COL_CARD_H;
    case SEC_MUSICAS:    return MUS_H;
    case SEC_ELENCO:     return NV_DETP_EL_AVATAR + 90.0f;
    default:             return 0.0f;
  }
}

// SECTION HEADER of the Glass UI (the .dh of the mockup): the name at 34/700, a complement at 17 to 45% right after it ("e equipe") and the count on the right at
// 16 to 40%. `base` is the BASE of the line (the content starts NV_DETF_CAB_GAP below).
static void cabecalhoSecao(int r, const char *cab, float x, float base, float a) {
  TxtLinha lc = txt_linha(TXT_LOG_T34, cab, 243, 242, 239, 255);
  float yl = base - (float)lc.h;
  const char *comp = r == SEC_ELENCO ? "e equipe" : r == SEC_FRASES ? "Wikiquote" : NULL;
  txt_desenhar_alpha(lc, x, yl, a);
  if (comp) {
    TxtLinha ls = txt_linha(TXT_G18R, i18n(comp), 243, 242, 239, 115);
    txt_desenhar_alpha(ls, x + (float)lc.w + 16.0f, yl + (float)lc.h - (float)ls.h - 4.0f, a);
  }
  { int n = r == SEC_TRAILERS ? secaoN(r) : 0;
    if (n > 0) {
      char b[12]; snprintf(b, sizeof b, "%d", n);
      { TxtLinha ln = txt_linha(TXT_ILHA_NUM, b, 243, 242, 239, 102);
        txt_desenhar_alpha(ln, NV_TELA_W - ANC(NV_DETP_X) - (float)ln.w,
                           yl + (float)lc.h - (float)ln.h - 4.0f, a); }
    } }
}

// Vertical D-pad on the page: on a series it is the enum (focus_mover); on a FILM it is the
// ORDEM_FILME, with the same rule of skipping a row with no column and of remembering the
// column of each row. Returns 1 if it moved.
static int moverFileira(int dy) {
  int o, pos = -1;
  const int *ordem = ordemSecoes();
  for (o = 0; o < N_ORDEM; o++) if (ordem[o] == foco.fileira) pos = o;
  if (pos < 0) return focus_mover(&foco, 0, dy);
  for (o = pos + dy; o >= 0 && o < N_ORDEM; o += dy) {
    int r = ordem[o];
    // The pair on the same line (Colecao | Frases, Ficha | Producao) is left/
    // right, not up/down.
    if (parEsq(r) == foco.fileira || parDir(r) == foco.fileira) continue;
    if (foco.nColunas[r] > 0) {
      int alvo = foco.colunaLembrada[r];
      foco.colunaLembrada[foco.fileira] = foco.coluna;
      if (alvo >= foco.nColunas[r]) alvo = foco.nColunas[r] - 1;
      if (alvo < 0) alvo = 0;
      foco.fileira = r; foco.coluna = alvo;
      return 1;
    }
  }
  return 0;
}

// WHERE THE WATCHED MENU COMES FROM (episodios.h): the box, in this frame, of the episode
// card or of the season tab in focus. The menu anchors to it and, once it paints the veil
// (episode) or the panel surface (season), the page redraws the piece on top with the SAME
// function as the row: the card beside the island, the header tab of the panel. Detail uses the active text layer;
// convert its coordinates by source scale / destination menu scale.
static GfxRect menuOrigem;
static int     menuOrigemCol;
static float   menuOrigemF, menuOrigemA;
static void desenhaEpisodio(GfxRect r, int c, float f, float a, Uint32 agora);
static void menuDeVisto(Uint32 agora) {
  if (!episodios_menu_visivel()) { episodios_menu_desenhar(); return; }
  if (menuOrigem.w > 8.0f && (foco.fileira == SEC_EPISODIOS || foco.fileira == SEC_TEMPORADAS)) {
    if (foco.fileira == SEC_EPISODIOS && gfx_escala_txt() > 1.0f)
      menuOrigem.y = fminf(menuOrigem.y, NV_TELA_H - ANC(40.0f) - menuOrigem.h);
    float e = gfx_escala() / gfx_escala_ui();
    episodios_menu_ancora((GfxRect){ menuOrigem.x * e, menuOrigem.y * e, menuOrigem.w * e, menuOrigem.h * e });
  }
  episodios_menu_desenhar();
  if (menuOrigem.w <= 8.0f) return;
  if (episodios_menu_painel()) desenhaTemporada(menuOrigem, menuOrigemCol, menuOrigemF, menuOrigemA);
  else if (foco.fileira == SEC_EPISODIOS) {
    desenhaEpisodio(menuOrigem, menuOrigemCol, menuOrigemF,
                    menuOrigemA * anim_clamp(episodios_menu_anim(),0,1), agora);
  }
  menuOrigem.w = 0.0f;   // only the box of the frame in which the piece was drawn counts
}

static void desenhaSecao(int r, float a, Uint32 agora) {
  if (corpoSobArte()) return;
  int n = secaoN(r);
  // Information tab other than "Criador e elenco": the web SWAPS the content of the section
  // (per-episode ratings, row of similar titles, trailer). None of this data exists in the native
  // catalogue, and the web shows exactly this line when the data is missing (`.series-insight-empty`).
  //
  // Swap, not overlay: on the first capture from the device the message came OUT
  // over the cast avatars, and the two things were unreadable.
  { int aba = abaIdDe(abaInfo);
    float yAba = epElencoY() - scrollY + 40.0f;
    if (r == SEC_ELENCO && aba == ABA_AVALIACOES) {
      // A series with per-episode ratings shows the web's panel; the rest (a film, or a series without that
      // source) falls back to the rating cards.
      if (ehSerie() && extras_n_temporadas() > 0)
        desenhaNotasEpisodio(ANC(NV_DETP_X), yAba, a);
      else
        desenhaAvaliacoes(ANC(NV_DETP_X), yAba, a);
      return;
    }
    if (r == SEC_ELENCO && aba == ABA_RELACIONADOS) {
      desenhaRelacionados(ANC(NV_DETP_X), yAba, a, 0, 7); return;
    }
    if (r == SEC_ELENCO && aba == ABA_COLECAO) {
      desenhaColecao(ANC(NV_DETP_X), yAba,
                     foco.fileira == SEC_ELENCO ? animFoco[SEC_ELENCO][0] : 0.0f, a);
      return;
    }
    if (r == SEC_ELENCO && aba == ABA_COMENTARIOS) {
      desenhaComentarios(ANC(NV_DETP_X), yAba, a); return;
    } }
  if (n <= 0) return;
  // A FILM reads the stacked layout; a SERIES keeps the measured coordinates. Note that in the series the top
  // of the GROUP and the y of the DRAWING are different numbers (the group of seasons starts at 1080 and the pill is
  // drawn at 1160), so the two constants coexist instead of one coming out of the other.
  float y;
  if (!ehSerie()) y = conteudoSec[r];
  else switch (r) {
    case SEC_TEMPORADAS: y = epTempY(); break;
    case SEC_EPISODIOS:  y = epRowY();  break;
    case SEC_ABAS_INFO:  y = epAbasY();  break;
    // THE TRAKT SECTION IS STACKED, not measured: it comes AFTER the cast and the cast's height varies (a long name breaks onto two lines). The `default`
    // below sent it to epElencoY(), which is the y of the cast ITSELF, which is why it was drawn over the avatars.
    //
    // Fixing recalcularLayout was not enough: that governs focus and scrolling, and
    // this switch is what decides where to DRAW. There were two numbers for the same place, and only one of them had been corrected.
    // The studios are stacked like the comments: they come AFTER the tab row,
    // and the `default` would send them to the cast's y: over the avatars.
    case SEC_AUD_ARCO:
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL:
    case SEC_NOTAS:
    case SEC_NOTAS_EP:
    case SEC_PROGTEMP:
    case SEC_TRAILERS:
    case SEC_MUSICAS:
    case SEC_RELACIONADOS:
    case SEC_FRASES:
    case SEC_COMENTARIOS:
    case SEC_ESTUDIOS:    y = conteudoSec[r]; break;
    default:             y = epElencoY();   break;
  }
  y -= scrollY;

#ifdef NV_TOUCH_UI
  if (!(EH_AUD(r) || r == SEC_FRASES || r == SEC_NOTAS || r == SEC_NOTAS_EP || r == SEC_PROGTEMP)) {
    float rowY = r == SEC_ELENCO && ajustes_vidro() ? elencoCartao(0, y).y : y;
    float fim = 0.0f, topo = fmaxf(0.0f, rowY), base = fminf(NV_TELA_H, y + alturaSecao(r));
    for (int i = 0; i < n; i++) fim = fmaxf(fim, xItem(r, i) + larguraItem(r, i));
    toquerol_vincular(&toqueSec[r], (GfxRect){ANC(NV_DETP_X), topo, NV_TELA_W - ANC(NV_DETP_X) * 2, fmaxf(0, base - topo)},
                     gfx_escala(), 0, fim - (NV_TELA_W - ANC(NV_DETP_X)), 0, &scrollSec[r]);
  }
#endif

  // SECTION TITLE ("Temporadas", "Elenco"), like the reference. The port had no header at all and the rows appeared loose, without saying
  // what they were. It sits ABOVE the row and scrolls away with it.
  // Only "Temporadas". The cast row is already labelled by the TAB above it
  // ("Criador e elenco"), and an "Elenco" header just below it said
  // the same thing twice: on the first attempt the two still overlapped.
  // On a SERIES only "Temporadas": the cast row is already labelled by the
  // "Criador e elenco" tab just above, and an "Elenco" header below it said
  // the same thing twice. On a FILM there are no tabs, so each section carries its
  // own name: which is what makes the page readable without the bar.
  //
  // On a SERIES there is NO header at all. There was "Temporadas" above the row of
  // pills; the reference on the device does not have it: the "Temporada 1" pill already says
  // what the row is, and the label above it repeated the word twice in consecutive
  // lines. On a FILM each section still carries its own name,
  // because there is no tab bar there to say what is what.
  { const char *cab = cabecalhoDe(r);   // na serie: Trailers e Estudios
    if (cab) {
      TxtLinha lc = txt_linha(TXT_HEADLINE, cab, 245, 248, 255, 255);
      txt_desenhar_alpha(lc, ANC(NV_DETP_X), y - lc.h - NV_DETF_CAB_GAP, a);
    } }
  { float alt = alturaSecao(r);
    float rowY = r == SEC_ELENCO && ajustes_vidro() ? elencoCartao(0, y).y : y;
    if (rowY > NV_TELA_H || y + alt < -40.0f) return; }

  // The summary of the CHOSEN season, above the pills. After the culling (it draws above `y`, inside the same band)
  // and before the column loop, because it does not belong to any pill: it is one line per ROW. On a film
  // secaoN(SEC_TEMPORADAS) has already returned 0 and this is never reached.
  if (r == SEC_TEMPORADAS) resumoTemporada(ANC(NV_DETP_X), y, a);
  // The chart is ONE drawing; the focusable columns are positions inside it.
  if (r == SEC_PROGTEMP) {
    tgraf_desenhar(tgraf_dados(idx), ANC(NV_DETP_X), y, NV_TELA_W - ANC(NV_DETP_X) * 2,
                   nivel >= 1 && foco.fileira == SEC_PROGTEMP ? foco.coluna : -1,
                   temporadaEm(temporada), a, agora);
    return;
  }

  // The row owns its card culling; column zero may already be offscreen.
  if (r == SEC_COMENTARIOS) desenhaComentarios(ANC(NV_DETP_X), y, a);

  for (int c = 0; c < n && c < N_ITENS; c++) {
    float f = animFoco[r][c];
    float x = xItem(r, c) - scrollSec[r];
    float w = larguraItem(r, c);
    // Episodes have only a focus rim/zoom, no wide shadow. Keep the
    // protruding pixels, but do not request textures or lay out hidden cards.
    float margin = r == SEC_EPISODIOS ? fmaxf(w * FOCO_ZOOM * 0.5f, NV_ANEL_FOCO + 10.0f) : ANC(NV_DETP_X);
    if (x > NV_TELA_W + (r == SEC_EPISODIOS ? margin : 0.0f) || x + w < -margin) continue;
    if (ponteiro_ativo() && a > 0.3f && c < secaoColunas(r) && alturaAlvo(r) > 0.0f)
      ponteiro_alvo(x, y,
                    w, alturaAlvo(r), ponteiroDetalhe, NULL, r, c);
    switch (r) {
      case SEC_TEMPORADAS: {
        GfxRect b = { x, y, w, NV_DETP_TEMP_H };
        if (ehShuffle(c)) { desenhaShuffle(b, f, a); break; }
        if (foco.fileira == r && c == foco.coluna) { menuOrigem = b; menuOrigemCol = posTemp(c); menuOrigemF = f; menuOrigemA = a; }
        desenhaTemporada(b, posTemp(c), f, a * temporadaNascendo(posTemp(c)));   // Casa (2026-12-18)
        if (nivel >= 1 && foco.fileira == r && c == foco.coluna) desenhaBarraHold(b, agora, a, 0);
        break;
      }
      case SEC_EPISODIOS: {
        GfxRect b = { x, y, epCardW(), epCardH() };
        if (foco.fileira == r && c == foco.coluna) { menuOrigem = b; menuOrigemCol = c; menuOrigemF = f; menuOrigemA = a;
                                                     polAncEp = b; polTemEp = 1; }   // Casa (2026-12-15): item 50, chooser anchor
        int clip = gfx_cortar_invisiveis;
        gfx_cortar_invisiveis = 1;
        desenhaEpisodio(b, c, f, a, agora);
        gfx_cortar_invisiveis = clip;
        if (nivel >= 1 && foco.fileira == r && c == foco.coluna) desenhaBarraHold(b, agora, a, 1);
        break;
      }
      case SEC_ABAS_INFO: {
        desenhaAbaInfo(x, y, c, f, a);
        if (c + 1 < n) {
          TxtLinha d = txt_linha(TXT_PLR_CORPO, "|", 128, 128, 128, 255);
          txt_peso(d, x + w + NV_DETP_ABA_SEP,
                   y + (NV_DETP_ABA_H - d.h) * 0.5f, a, 1.4f);
        }
        break;
      }
      case SEC_TRAILERS: desenhaTrailer(x, y, c, f, a); break;
      // They reuse the drawing that already served the series' TABS: it is the same
      // content, only now in a section of its own instead of behind a tab.
      case SEC_RELACIONADOS:
        if (relacionadosCarregando()) {
          if (c == 0) desenhaEsqueletoRelacionados(y, a);
        } else desenhaRelacionados(x, y, a, c, c + 1);
        break;
      case SEC_COLECAO:
        if (c == 0) desenhaColecao(x, y, f, a);
        break;
      case SEC_COMENTARIOS: break; // Already drawn before column culling.
      // ONCE ONLY, and not once per column: the columns of these two are positions
      // inside a single drawing (the featured episode, the featured quote),
      // like the posters of "Mais como este" in the film. The
      // measured height goes back to the stacking of the next frame.
      case SEC_AUD_ARCO:
        if (c == 0) desenhaNumeros(ANC(NV_DETP_X), y, a);
        break;
      case SEC_FRASES:
        if (c == 0) frasesAlt = desenhaFrases(ANC(NV_DETP_X), y, a);
        break;
      case SEC_NOTAS:
        if (c == 0) notasui_fontes_desenhar(notasDados(), ANC(NV_DETP_X), y, a, animFoco[SEC_NOTAS]);
        break;
      case SEC_ESTUDIOS:
        desenhaEstudio(x, y, c, f, a);
        break;
      case SEC_MUSICAS:
        if (c == 0) desenhaMusicas(x, y, f, a);
        break;
      case SEC_DETALHES: desenhaDetalhes(x, y, f, a); break;
      default: desenhaElenco(x, y, c, f, a); break;
    }
  }

}

// The page's structure appears while Cinemeta responds. It does not enter secaoN(): a skeleton receives no focus and invents no items. It occupies exactly
// the final coordinates of the seasons/episodes, so that the response only fills the blocks and does not shift the page under the remote control.
static void desenhaEsqueletoEpisodios(float a) {
  int c;
  float yt, ye;
  if (!ehSerie() || cat_n_episodios(idx) > 0 ||
      !desc_episodios_carregando(idx)) return;
  yt = epTempY() - scrollY;
  ye = epRowY() - scrollY;

  if (yt < NV_TELA_H && yt + NV_DETP_TEMP_H > 0) {
    for (c = 0; c < 3; c++) {
      float w = c == 0 ? 238.0f : 214.0f;
      GfxRect p = { ANC(NV_DETP_X) + c * 276.0f, yt, w, NV_DETP_TEMP_H };
      gfx_cor(p, 0.5f, 0.17f, 0.18f, 0.20f, a * 0.62f);
    }
  }
  if (ye < NV_TELA_H && ye + epCardH() > 0) {
    for (c = 0; c < 3; c++) {
      float x = ANC(NV_DETP_X) + c * epCardPasso();
      const int m = epModerna();
      if (!m) {
        GfxRect thumb = {x, ye, epCardW(), epThumbH()};
        GfxRect info = {x, ye + epThumbH() + 10, epCardW(), epCardH() - epThumbH() - 18};
        gfx_cor(thumb, NV_DETP_EP_RAIO / thumb.h, .105f, .11f, .12f, a * .82f);
        gfx_cor(info, 20.0f / info.h, .071f, .075f, .086f, .98f * a);
        gfx_cor((GfxRect){x + 18, info.y + 38, 292, 25}, .5f, .25f, .26f, .28f, a * .62f);
        for (int line = 0; line < epSinLinhas(); line++)
          gfx_cor((GfxRect){x + 18, info.y + 72 + line * 29, epCardW() - 36, 18},
                  .5f, .20f, .21f, .23f, a * .52f);
        continue;
      }
      GfxRect card = { x, ye, epCardW(), epCardH() };
      GfxRect selo = { x + NV_DETP_EP_PAD, ye + (m ? NV_DETP_EPM_SELO_Y : NV_DETP_EP_SELO_Y),
                       108.0f, NV_DETP_EP_SELO_H };
      GfxRect titulo = { x + (m ? NV_DETP_EPM_TEXTO_X : NV_DETP_EP_PAD),
                         ye + (m ? epThumbH() + NV_DETP_EPM_TIT_DY : NV_DETP_EP_TIT_Y),
                         292.0f, 25.0f };
      GfxRect sin1 = { titulo.x, ye + (m ? epThumbH() + NV_DETP_EPM_SIN_DY : NV_DETP_EP_SIN_Y),
                       epTextoW(), 18.0f };
      GfxRect sin2 = { sin1.x, sin1.y + NV_DETP_EP_LD_SIN, 420.0f, 18.0f };
      GfxRect sin3 = { sin1.x, sin2.y + NV_DETP_EP_LD_SIN, 460.0f, 18.0f };
      GfxRect sin4 = { sin1.x, sin3.y + NV_DETP_EP_LD_SIN, 380.0f, 18.0f };
      GfxRect sin5 = { sin1.x, sin4.y + NV_DETP_EP_LD_SIN, 420.0f, 18.0f };
      GfxRect meta = { titulo.x, ye + epThumbH() + NV_DETP_EPM_META_DY, 320, 16 };
      gfx_cor(card, NV_DETP_EP_RAIO / card.h,
              0.105f, 0.11f, 0.12f, a * 0.82f);
      gfx_cor(selo, 0.48f, 0.19f, 0.20f, 0.22f, a * 0.70f);
      gfx_cor(titulo, 0.5f, 0.25f, 0.26f, 0.28f, a * 0.62f);
      gfx_cor(sin1, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.52f);
      gfx_cor(sin2, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.52f);
      if (!m) continue;
      gfx_cor(meta, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.52f);
      gfx_cor(sin3, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.52f);
      gfx_cor(sin4, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.52f);
      gfx_cor(sin5, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.52f);
    }
  }
}

// RECOMMENDATIONS of the film: five posters and the title line, at the final coordinates. The same rule as the episode skeleton:
// it occupies exactly the place the content will occupy, so that the arrival of the response only fills it.
static void desenhaEsqueletoRelacionados(float y, float a) {
  int c;
  if (y > NV_TELA_H || y + REL_CARD_H < -40.0f) return;
  for (c = 0; c < 5; c++) {
    float x = ANC(NV_DETP_X) + c * (REL_CARD_W + REL_CARD_GAP);
    GfxRect card = { x, y, REL_CARD_W, REL_CARD_H };
    GfxRect tit  = { x, y + REL_CARD_H + 12.0f, REL_CARD_W * 0.82f, 20.0f };
    GfxRect ano  = { x, y + REL_CARD_H + 40.0f, 62.0f, 15.0f };
    if (x + REL_CARD_W > NV_TELA_W - ANC(NV_DETP_X)) break;
    gfx_cor(card, raioCartaz(REL_CARD_W, REL_CARD_H), 0.133f, 0.133f, 0.133f, a * 0.82f);
    gfx_cor(tit, 0.5f, 0.22f, 0.23f, 0.25f, a * 0.55f);
    gfx_cor(ano, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.45f);
  }
}

// The same idea for the film's CAST: six avatars and the two lines of text
// at the final coordinates, with the "Elenco" header in its place.
static void desenhaEsqueletoElenco(float a) {
  if (!elencoCarregando()) return;
  float y = conteudoSec[SEC_ELENCO] - scrollY;
  if (y > NV_TELA_H || y + NV_DETF_EL_ALT < -40.0f) return;
  { TxtLinha lc = txt_linha(TXT_HEADLINE, "Elenco", 245, 248, 255, 255);
    txt_desenhar_alpha(lc, ANC(NV_DETP_X), y - lc.h - NV_DETF_CAB_GAP, a); }
  for (int c = 0; c < 6; c++) {
    float x = ANC(NV_DETP_X) + c * NV_DETP_EL_PASSO;
    GfxRect av = { x + (NV_DETP_EL_W-NV_DETP_EL_AVATAR)*.5f, y, NV_DETP_EL_AVATAR, NV_DETP_EL_AVATAR };
    GfxRect nome = { x, y + NV_DETP_EL_AVATAR + NV_DETP_EL_NOME_DY + 4.0f,
                     c % 2 ? 150.0f : 184.0f, 20.0f };
    GfxRect papel = { x, nome.y + NV_DETP_EL_PAPEL_DY, 110.0f, 16.0f };
    gfx_cor(av, 0.5f, 0.17f, 0.18f, 0.20f, a * 0.62f);
    gfx_cor(nome, 0.5f, 0.22f, 0.23f, 0.25f, a * 0.55f);
    gfx_cor(papel, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.45f);
  }
}

// PERSON SHEET: the screen the web calls castDetailScreen. It takes the whole screen over an opaque background, with the photo and the bio on the left and the filmography
// in poster cards on the right. There is no measured web layout to copy here
// (the web screen is a scrollable page of fluid width), so the measurements follow the ones this screen already uses: gutter of 96, poster of 212x318, card with
// the same radius as the others.

static void desenhaPessoa(float a) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  gfx_cor(tela, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);

  // Photo requested by the width it draws at (PES_FOTO_W=280, cap 352): the single
  // 640 decoded the whole portrait for 280 of card. See tests/artemenor.c.
  { GLuint t = pessoa_foto()[0] ? tex_obter_larg(pessoa_foto(), PES_FOTO_W) : 0;
    GfxRect r = { ANC(NV_DETP_X), 96.0f, PES_FOTO_W, PES_FOTO_H };
    if (t) {
      gfx_tex_aspect_atual = tex_aspecto(pessoa_foto());
      gfx_rect(r, t, GFX_CARD, 0, 0, 0, raioCartaz(PES_FOTO_W, PES_FOTO_H), 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
    } else {
      gfx_cor(r, raioCartaz(PES_FOTO_W, PES_FOTO_H), 0.13f, 0.13f, 0.13f, a);
    } }

  { float y = 96.0f + PES_FOTO_H + 32.0f;
    // Casa (2026-12-12): a long name goes on two lines in a smaller body instead of losing its end.
    TxtLinha ln = txt_linha(TXT_TITULO3, pessoa_nome(), 245, 248, 255, 255);
    if (ln.w <= PES_FOTO_W) { txt_desenhar_alpha(ln, ANC(NV_DETP_X), y, a); y += ln.h + 10.0f; }
    else y += txt_bloco_corta(TXT_G30B, pessoa_nome(), 245, 248, 255, ANC(NV_DETP_X), y, PES_FOTO_W, 38.0f, a, 2) + 10.0f;
    if (pessoa_area()[0]) {
      TxtLinha la = txt_linha(TXT_DET_META2, pessoa_area(), 150, 154, 163, 255);
      txt_desenhar_alpha(la, ANC(NV_DETP_X), y, a * 0.9f);
      y += la.h + 18.0f;
    }
    if (pessoa_bio()[0])
      txt_bloco_corta(TXT_DET_META2, pessoa_bio(), 190, 195, 205, ANC(NV_DETP_X), y,
                      PES_FOTO_W, 32.0f, a * 0.9f, (int)fmaxf(1.0f, (NV_TELA_H - 40.0f - y) / 32.0f));
  }

  { int n = pessoa_n_creditos(), i;
    float x0 = PES_COL_X;
    TxtLinha lt = txt_linha(TXT_HEADLINE, "Filmografia", 245, 248, 255, 255);
    txt_desenhar_alpha(lt, x0, 96.0f, a);
#ifdef NV_TOUCH_UI
    float topo = 96.0f + lt.h + 28.0f, area = NV_TELA_H - 24.0f - topo;
    if (telefoneui_ativo()) {
      if (!toquerol_livre(&toquePessoa)) toquePessoaOffset = pessoaLinha * (PES_CARD_H + 92.0f);
      toquerol_vincular(&toquePessoa, (GfxRect){x0, topo, NV_TELA_W - x0, area}, gfx_escala(),
                       0, ((n + pessoaColunas() - 1) / pessoaColunas()) * (PES_CARD_H + 92.0f) - area, 1, &toquePessoaOffset);
      ponteiro_rolagem(toquePessoaRolar);
      gfx_recorte(x0, topo, NV_TELA_W - x0, area);
    }
#endif
    for (i = 0; i < n; i++) {
      int col = i % pessoaColunas(), lin = i / pessoaColunas();
      float x = x0 + col * (PES_CARD_W + PES_CARD_GAP);
      float y = 96.0f + lt.h + 28.0f + (lin - pessoaLinha) * (PES_CARD_H + 92.0f);
#ifdef NV_TOUCH_UI
      if (telefoneui_ativo()) {
        y = topo + lin * (PES_CARD_H + 92.0f) - toquePessoaOffset;
        if (y + PES_CARD_H + 92.0f < topo || y > topo + area) continue;
      } else
#endif
      if (lin < pessoaLinha) continue;
      GfxRect r = { x, y, PES_CARD_W, PES_CARD_H };
      const char *po = posterprov_card(pessoa_credito_imdb(i), pessoa_credito_tmdb(i),
                                        pessoa_credito_tipo(i), pessoa_credito_poster(i));
      GLuint t = po[0] ? tex_obter_larg(po, PES_CARD_W) : 0;
#ifdef NV_TOUCH_UI
      if (telefoneui_ativo())
        ponteiro_alvo_faixa(r.x, r.y, r.w, PES_CARD_H + 92.0f, topo, topo + area, toquePessoaFocar, NULL, i, 0);
      else {
#endif
        if (y + PES_CARD_H > NV_TELA_H - 24.0f) break;
#ifdef NV_TOUCH_UI
        ponteiro_alvo(r.x, r.y, r.w, PES_CARD_H + 92.0f, toquePessoaFocar, NULL, i, 0);
      }
#endif
      if (i == pessoaFoco) { pesFocoRect = r; snprintf(pesFocoArte, sizeof pesFocoArte, "%s", po); }
      // Home focus (focoprof.h): ring only with the setting on, otherwise it grows.
      { float fp = i == pessoaFoco ? 1.0f : 0.0f;
        foco_anel(r, raioCartaz(PES_CARD_W, PES_CARD_H), fp, a);
        r = foco_zoom(r, fp); }
      if (t) {
        gfx_tex_aspect_atual = tex_aspecto(po);
        gfx_rect(r, t, GFX_CARD, i == pessoaFoco ? 1.0f : 0.0f, 0, 0,
                 raioCartaz(PES_CARD_W, PES_CARD_H), 0, 0, 0, a);
        gfx_tex_aspect_atual = 0.0f;
      } else {
        gfx_cor(r, raioCartaz(PES_CARD_W, PES_CARD_H), 0.13f, 0.13f, 0.13f, a);
      }
      { TxtLinha lc = txt_linha_corta(TXT_DET_META2, pessoa_credito_titulo(i),
                                      230, 234, 242, 255, PES_CARD_W);
        txt_desenhar_alpha(lc, x, y + PES_CARD_H + 12.0f, a);
        { const char *ano = pessoa_credito_ano(i);
          const char *pap = pessoa_credito_papel(i);
          char sub[96];
          snprintf(sub, sizeof sub, "%s%s%s", ano,
                   (ano[0] && pap[0]) ? "  \xc2\xb7  " : "", pap);
          if (sub[0]) {
            TxtLinha ls = txt_linha_corta(TXT_MINI, sub, 140, 144, 153, 255,
                                          PES_CARD_W);
            txt_desenhar_alpha(ls, x, y + PES_CARD_H + 12.0f + lc.h + 6.0f,
                               a * 0.9f);
          } } }
    }
#ifdef NV_TOUCH_UI
    if (telefoneui_ativo()) gfx_sem_recorte();
#endif
  }
}


// THE BLURRED ART ON THE TITLE PAGE (fundo.c: the defocused art) takes a stronger veil than the 28% of the Settings: here the hero's text (title, synopsis,
// genres) sits directly over it, and a blurred light art left grey text on light grey (capture from tests/fluidez_perf.sh, blurred scenario).
// It was 55% and on the C9 the page came out much darker than the Settings with the same
// background (owner, 05/10: "nos Ajustes ta melhor"). 36%: a little above the 28%.
#define DET_VEU_BORRADA 0.36f

// SHEET + STRIP OF CARDS of the carousel. The sheet is an opaque full-screen gfx_cor, which gfx_rect turns into a glClear; each card is ONE opaque quad
// (GFX_JANELA) with the corners in the SDF. On opening the sheet rises over the home and
// the window grows from the row's poster to the card.
static void carFundo(void) {
  float s = suave(t), raio, passo, veuPag, veu, a;
  GfxRect h = carBuraco(&raio), tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  float expandida = 1.0f - cartao, salvaAmb = nv_ambiente_forca;
  const char *arteAtual = arteDe(idx);
  GLuint texAtual = arteAtual ? tex_obter_hero(arteAtual) : 0;
  int k, modo = fundo_modo();
  int comTrailer = trailerFade > 0.005f && trailer_aberto() && !trailer_cheia();
  int especial = !comTrailer && (modo == FUNDO_FROST ||
      (modo == FUNDO_BORRADA && texAtual && !arteDetalheEhPoster(idx)));
  // THE SHEET CLOSES IN A THIRD OF THE OPENING (and opens only in the last third of the
  // turn): it is when it becomes opaque that the home stops being drawn, and home +
  // blended sheet + cards in the same frame went past 40 ms on the C9 (measured,
  // 01/10). Apple's video does the same: the home disappears in two frames.
  gfx_cor(tela, 0.0f,
          CAR_FOLHA_R + (NV_COR_FUNDO_R - CAR_FOLHA_R) * expandida,
          CAR_FOLHA_G + (NV_COR_FUNDO_G - CAR_FOLHA_G) * expandida,
          CAR_FOLHA_B + (NV_COR_FUNDO_B - CAR_FOLHA_B) * expandida, carFolha());
  passo = h.w + CAR_VAO;
  a = anim_clamp(s * 3.0f, 0.0f, 1.0f);
  // The grey sheet becomes the base of the page while the card grows. This way GFX_JANELA finds the same pixels under the art when it reaches the detail;
  // the settled page keeps using a single pass of art.
  if (expandida > 0.0f) {
    if (especial) {
      fundo_borrada_veu(DET_VEU_BORRADA);
      fundo_desenhar_modo(modo, tela, 0.0f, arteAtual, expandida * a);
      fundo_borrada_veu(-1.0f);
      if (pg > 0.005f) gfx_cor(tela, 0.0f, 0.043f, 0.047f, 0.055f, 0.55f * pg * expandida * a); // vidro-ok: full-screen scrim
      nv_ambiente_forca = 1.0f;
    } else gfx_ambiente(expandida * a);
  }
  veuPag = especial ? 1.0f : (1.0f - pg) * ajustes_detalhe_veu();
  veu = veuPag + (CAR_VEU - veuPag) * cartao;
  gfx_janela_atual[0] = h.x / NV_TELA_W; gfx_janela_atual[1] = h.y / NV_TELA_H;
  gfx_janela_atual[2] = h.w / NV_TELA_W; gfx_janela_atual[3] = h.h / NV_TELA_H;
  for (k = 0; k < carN; k++) {
    GfxRect r = { h.x + ((float)k - carOff) * passo, h.y, h.w, h.h };
    const char *arte;
    GLuint tex;
    if (r.x >= NV_TELA_W || r.x + r.w <= 0.0f) continue;
    arte = arteDe(carIdx[k]);
    tex = arte ? (k == carPos || k == carAplicado ? tex_obter_hero(arte) : tex_obter_hero_quente(arte)) : 0;
    // The NEIGHBOURS come in late on the opening and leave early on the return: over the half-faded home, a large card at half strength reads as a blur.
    { float ak = k == carAplicado ? a : anim_clamp((s - 0.55f) * 2.2f, 0.0f, 1.0f);
      if (ak <= 0.004f) continue;
      // TRAILER IN THE CARD: a hole with the corners of the card (outside it the opaque sheet stays), the art fades over it with trailerFade when the first
      // frame arrives, and the veil alone (colour r=0) stays over the video.
      if (k == carAplicado && trailerFade > 0.005f && trailer_aberto() && !trailer_cheia()) {
        float veuTrailer = veu * (1.0f - 0.85f * trailercinema_t(&trailerCinema) * expandida);
        // Full video (the art has already faded): hole + veil in a single layer.
        if (!tex || trailerFade >= 0.995f) {
          gfx_furo_raio_veu(r, raio / r.h, veuTrailer, 0.85f * pg, expandida, ak * trailerFade);
          continue;
        }
        gfx_furo_raio(r, raio / r.h);
        gfx_tex_aspect_atual = tex ? tex_aspecto(arte) : 0.0f;
        if (tex && trailerFade < 0.995f)
          gfx_rect(r, tex, GFX_JANELA, veu, 0.85f * pg, 1.0f - cartao, raio / r.h, 1, 1, 1, ak * (1.0f - trailerFade));
        gfx_rect(r, 0, GFX_JANELA, veuTrailer, 0.85f * pg, expandida, raio / r.h, 0, 0, 0, ak * trailerFade);
        continue;
      }
      if (!tex) {
        // Frost stays without art; in the other modes the placeholder converges
        // to the same ground as the detail, even if the image still decodes.
        if (especial) gfx_cor(r, raio / r.h, 0.16f, 0.17f, 0.19f, ak * cartao);
        else gfx_cor(r, raio / r.h,
                     NV_COR_FUNDO_R + (0.16f - NV_COR_FUNDO_R) * cartao,
                     NV_COR_FUNDO_G + (0.17f - NV_COR_FUNDO_G) * cartao,
                     NV_COR_FUNDO_B + (0.19f - NV_COR_FUNDO_B) * cartao, ak);
        continue;
      }
      gfx_tex_aspect_atual = tex_aspecto(arte);
      if (arteDetalheEhPoster(carIdx[k]) && expandida > 0.0f) {
        // The reserved poster converges to the same contained fit of the page.
        // Two arts only during this transition; settled, it uses the detail.
        gfx_rect(r, tex, GFX_JANELA, veu, (especial ? pg : 0.85f * pg), expandida,
                 raio / r.h, 1, 1, 1, ak * cartao);
        desenhaArteDetalhe(r, tex, arte, 1,
                          ak * expandida * (1.0f - (especial ? pg : 0.85f * pg)), pg);
        continue;
      }
      gfx_rect(r, tex, GFX_JANELA, veu, (especial ? pg : 0.85f * pg), expandida,
               raio / r.h, 1, 1, 1, ak * (especial ? 1.0f - 0.002f * expandida : 1.0f)); }
  }
  nv_ambiente_forca = salvaAmb;
  gfx_tex_aspect_atual = 0.0f;
  gfx_janela_atual[0] = gfx_janela_atual[1] = 0.0f;
  gfx_janela_atual[2] = gfx_janela_atual[3] = 1.0f;
}

// "O QUE ACHOU?" STILL WITHOUT AN ANSWER (reacao.h): a discreet line in the bottom right corner, only at the top of the page and with nothing open over it. UP on the
// button row opens the card (detail_evento); when open, it draws here.
static void reacaoPendente(float s) {
  int livre = nivel == 0 && scrollY < 1.0f && !pessoaAberta && !colListaAberta && !amtui_aberta() &&
              !detmais_aberto() &&
              !episodios_menu_aberto() && trocaarte_visivel() < 0.005f;
  if (!livre && !reacao_aberta()) return;
  // Casa (2026-12-12): not over the full-screen trailer, where Up only brings the page back.
  // Casa (2026-12-15): item 50, alpha 0 = the corner pill is no longer drawn (it slid off the screen and the rating is now a
  // button of the row); the call stays because it is also what draws the rating card once it is open.
  (void)s;
  reacao_detalhe_dica(cat_item(idx), 0.0f);
}

// THE BACKGROUND OF THE TITLE PAGE, whole, in a single function.
//
// Everything that is painted BEHIND the content goes through here: the #0D0D0D ground (when the
// home still shows underneath), the title's art with the vignette, the fade to
// 15% when the page scrolls, the trailer's background hole and the Dynamic carousel. It is the "Arte" case of the Background setting (Arte / Arte borrada / Frost), which is
// being born in another branch (fundo.h, fundo_desenhar): when the two come together, the switch is HERE and nowhere else. The page's content does not
// depend on the sharp art for its contrast: the hero's reading veil
// (veuLeitura) is drawn on top, outside this function.
// Alpha of the first two series rows (seasons and episodes).
static float epLinhaAlfa(void) {
  float a2 = fase2();
  float aTopo = a2 * (1.0f - trailercinema_t(&trailerCinema)) * (1.0f - trocaarte_visivel());
  return aTopo > corpoAlpha(a2) ? aTopo : corpoAlpha(a2);
}

static int epFuros(GfxRect *holes) {
  int n = 0;
  // Only the opaque thumbnail occludes; the panel needs the page beneath it.
  if (epLinhaAlfa() * gfx_opacidade_grupo < .999f) return 0;
  // Glass captures this backdrop before thumbnails repaint, including the
  // 68 px sampling fringe. Keep the complete source intact while frost is on.
  if (ajustes_vidro() && ajustes_vidro_fosco()) return 0;
  if (!epModerna() || corpoSobArte() || corpoOculto(ehSerie()) ||
      fase2() < .999f || trocaarte_visivel() > .001f ||
      trailercinema_t(&trailerCinema) > .001f || ajustes_desfocar_nao_assistidos()) return 0;
  for (int c = 0; c < epVisiveis() && c < N_ITENS && c < DET_REV_EP; c++) {
    const CatEp *ep = cat_episodio(idx, epAbsoluto(c));
    float x = xItem(SEC_EPISODIOS, c) - scrollSec[SEC_EPISODIOS];
    if (x > NV_TELA_W || x + epCardW() < 0 || !ep || !ep->thumb[0]) continue;
    if (!tex_obter_larg(ep->thumb, epCardW())) continue;
    // Translucent/absent panels need the existing page background beneath them.
    GfxRect th = {x, epRowY()-scrollY, epCardW(), epThumbH()};
    // Match the complete card's focus transform without adding backdrop fill.
    float ft=anim_clamp(animFoco[SEC_EPISODIOS][c],0,1), scale=1+.035f*ft;
    th.x-=epCardW()*(scale-1)*.5f;
    th.y-=epCardH()*(scale-1)*.5f+8*ft;
    th.w*=scale; th.h*=scale;
    // Keep corners and their antialias fringe; only the solid interior occludes.
    float inset = (NV_DETP_EP_RAIO + 2)*scale;
    holes[n++] = (GfxRect){th.x+inset, th.y+2, th.w-2*inset, th.h-4};
    holes[n++] = (GfxRect){th.x+2, th.y+inset, th.w-4, th.h-2*inset};
  }
  return n;
}

static void detalheFundo(float s) {
  if (!detail_cobre_tela() && !carDesenhaFundo()) {
    GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, s);   // #0d0d0d, o fundo do web
    // Immersive: the SAME light that main.c paints after the clear, rising together
    // with the background. Without it, in the frame where the detail starts to cover the screen
    // (the home stops being drawn), the light from below appeared all at once.
    gfx_ambiente(s);
  }
  gfx_sem_recorte();

  // --- full-bleed backdrop --------------------------------------------------
  // The art fills the screen from the first frame and only gains opacity (the
  // home's hero already showed the same art: the background CONTINUES, it does not change). What moves
  // are the home's rows, which go down (home_desenhar reads
  // detail_progresso).
  //
  // SETTINGS > BACKGROUND (fundo.h), as in the Glass UI mockup (frame "Detalhe"):
  //   Arte          the sharp art; when scrolling it LEAVES (the mockup scrolls the art
  //                 out and the rest of the page stays on the smooth #0b0c0e);
  //   Arte borrada  the blurred art behind everything, and the sharp art at the top
  //                 right, leaking at the edges (the mask of the .hero); when
  //                 scrolling the colours stay, under a veil (the .dt-cobre of the immersive);
  //   Frost         the frosted surface in the accent, with the same art at the top.
  // All three take the reading veil on top (veuLeitura, outside here).
  GfxRect alvo; float aEntrada;
  backdropRect(&alvo, &aEntrada);
  const char *arte = arteDe(idx);
  if (carDesenhaFundo()) { carFundo(); return; }
  int artePoster = arteDetalheEhPoster(idx);
  int modo = fundo_modo();
  // With the background trailer playing, the video is the hero: the usual path.
  int comTrailer = trailerFade > 0.005f && trailer_aberto() && !trailer_cheia();
  // Backdrop em tela cheia: pede o teto de 1920.
  GLuint tex = arte ? tex_obter_hero(arte) : 0;
  // Casa (2026-12-15): while the full-screen art is still on its way, the smaller copy the card already showed
  // (it is enlarged meanwhile). Without it the card turned black for the first frames of the opening (Mi Box).
  if (!tex && arte && detOrigem.w > 0.0f && t < 0.98f)   // Casa (2026-12-15): only while it grows, so no extra decode later
    tex = tex_obter_larg_qualquer(arte, detOrigem.w);
  if (pg > 0.01f && !detail_cobre_tela()) {
    GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, pg);
  }
  // Frost does not depend on the texture; the art is only the optional layer at the top.
  if (modo == FUNDO_ARTE || comTrailer ||
      (modo != FUNDO_FROST && (artePoster || !tex))) {
    desenhaArteDetalhe(alvo, tex, arte, artePoster,
                       tex ? aEntrada * (1.0f - 0.85f * pg) : 1.0f, pg);
    return;
  }
  { GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    fundo_borrada_veu(DET_VEU_BORRADA);
    fundo_desenhar_modo(modo, tela, 0.0f, arte, aEntrada);
    fundo_borrada_veu(-1.0f);
    // On scrolling: the veil of the immersive's .dt-cobre (50-60%) over the colours.
    if (pg > 0.005f) gfx_cor(tela, 0.0f, 0.043f, 0.047f, 0.055f, 0.55f * pg * aEntrada); } // vidro-ok: full-screen scrim
  // The sharp art at the top, leaking at the edges (the GFX_DETALHE with the "vazar" path:
  // alpha = 1 - vignette, instead of blending into #0d0d0d).
  if (tex && (1.0f - pg) * aEntrada > 0.005f) {
    if (artePoster) {
      desenhaArteDetalhe(alvo, tex, arte, 1, aEntrada * (1.0f - pg), pg);
      return;
    }
    float salva = nv_ambiente_forca;
    nv_ambiente_forca = 1.0f;
    gfx_tex_aspect_atual = tex_aspecto(arte);
    // ALPHA 1 AT THE STILL TOP: with the background (the immersive light, or the deferred Frost,
    // gfx_luz_canal_adiar) still intact underneath, GFX_DETALHE reads the background through
    // uAmb and comes out OPAQUE in a single pass: the background stops being a painted
    // screen and the art stops being a blended screen on top (TCL, 2.0.1: top of the page at
    // ~30 fps, clr 22 ms + swap 21 ms). The 0.998 cap that was here
    // forced the blended path; without an intact background the path stays the
    // blended one (the "vazar"), with alpha 1 instead of 0.998.
    gfx_rect(alvo, tex, GFX_DETALHE, 1.0f, 0, 0, 0.0f, 0, 0, 0, aEntrada * (1.0f - pg));
    gfx_tex_aspect_atual = 0.0f;
    nv_ambiente_forca = salva;
  }
}

// The "MAIS OPCOES" ISLAND over the page, anchored to the "..." where it was drawn in this frame. The page scrolled (level 1) with it closing: it disappears.
static void maisDesenhar(void) {
  if (detmais_aberto() && nivel != 0) detmais_fechar();
  detmais_desenhar(maisAncora, 1.0f - trocaarte_visivel());
}

static void detail_desenhar_(Uint32 agora) {
  if (musicaui_aberta()) { musicaui_desenhar(agora); return; }
#ifdef NV_TOUCH_UI
  toqueDetalheSincronizarModo();
#endif
  if (!aberto) return;
  amigostitulo_atualizar();   // cheap: only rebuilt when the social feed has changed
  // LIVE COLOUR: the title page sets the colour, above the home that may be drawn underneath (the priority resolves the same frame). The key is the
  // SAME art that the background asks for in full screen just below.
  { const char *cv = arteDe(idx), *lg = logoDe(idx);
    if (cv) corviva_definir(cv, CORVIVA_DETALHE);
    if (lg) corviva_definir_logo(lg, CORVIVA_DETALHE); }
  float s = suave(t), a2 = fase2();

  // FULL SCREEN TRAILER: the whole screen is a hole, nothing from the page over it.
  // In the .tpk, until the zoom crop settles (trailer_mostra_video, #178),
  // opaque black in place of the hole: the plane may already have the full frame with bars, and that must not show. On the LG and in the .wgt, the usual hole.
  if (trailer_cheia()) {
    GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_sem_recorte();
    if (trailer_mostra_video()) gfx_furo(tela);
    else gfx_cor(tela, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    { const CatItem *ct = cat_item(idx);
      trailer_osd_desenhar(ct ? ct->titulo : "", 1.0f); }
    return;
  }
#ifdef NV_TOUCH_UI
  for (int r = 0; r < N_SECOES; r++) toqueSec[r].regiao.w = 0;
  toquerol_vincular(&toqueDetalhe, (GfxRect){0, 0, NV_TELA_W, NV_TELA_H}, gfx_escala(),
                   0, docFim - NV_TELA_H, 1, &scrollY);
  if (t > .99f && !saindo) ponteiro_rolagem(toqueDetalheRolar);
#endif
  // TITLE <-> EPISODES ON THE FROST (#205, slow C9/TCL in both directions): the art
  // fades and the veil rises underneath the glass that scrolls, and each frame recaptured and re-blurred the background. A quarter of pg per capture, and only one for
  // the tail of the spring (at 2% of the end); the exact one returns with pg still.
  { float d = fabsf(pg - pgAlvo);
    if (d > 0.002f) gfx_vidro_fundo_passo(d > 0.02f ? (int)(pg * 4.0f) : 4); }
  detalheFundo(s);
  // Casa (2026-12-15): the short click's wave around the page that grows out of the card (see home_clique_onda).
  { const float k = home_clique_onda();
    if (k > 0.0f && detOrigem.w > 0.0f && !saindo && t < 0.97f) {
      GfxRect r; float o;
      const float u = 1.0f - k;
      backdropRect(&r, &o);
      gfx_sem_recorte();
      gfx_anel_fora(r, 0.04f, 4.0f + 22.0f * anim_suave(u), 3.0f + 3.0f * k, 1, 1, 1, 0.85f * k * k * (1.0f - t));
    } }
  // The hero's reading veil: outside the background, to count over any background
  // (sharp, blurred or frost). It leaves with the scrolling, with the trailer's cinema mode and on the carousel's card (which has its own veil).


  // The hero SCROLLS with the document: it does not disappear nor get replaced by a fixed
  // header. That was what made the port's page look like another screen
  // instead of the same screen scrolled.
  // The content RISES into place while it appears, instead of only appearing: it is the counterpart of the home's text, which goes down and fades. Together, it reads as a block
  // changing arrangement, which is what the owner asked for.
  { float c = trailercinema_t(&trailerCinema);
    // Cinema mode: the block goes down 220 px while it fades; the small logo enters
    // the bottom corner. The two springs are the same, so the crossing is clean.
    // With "Trocar arte" open the page's text leaves and the art stays: what is chosen is the background, and it needs the screen (the screen draws the logo).
    float ta = trocaarte_visivel();
    // GATE (#172): see gateHero. Until it is revealed, the block is drawn with opacity
    // ~0 only to rasterise the lines; `pend` says how many the budget refused.
    float gh = textogate_aberto(&gateHero) ? 1.0f : 0.0f;
    { int pend0 = txt_pendentes;
      float k = (1.0f - c) * (1.0f - ta);
      if (gh > 0.0f) {
        float f = textogate_passo(&gateHero, 0, SDL_GetTicks());
        float aCar = 1.0f, dyCar = 0.0f;
        if (carro) {
          // The text is of the ASSEMBLED title and moves with its card in the strip:
          // it fades as it moves away from the centre and enters when the new one settles.
          float raio, passo;
          GfxRect hb = carBuraco(&raio);
          passo = hb.w + CAR_VAO;
          // hb.x - CAR_X*cartao is only the flight of the opening (0 when settled); the place of the
          // text follows carTxt: expanding takes the column to the page margin, together with the art.
          heroDx = (hb.x - CAR_X * cartao) + ((float)carAplicado - carOff) * passo +
                   (CAR_X + CAR_TEXTO_PAD - 96.0f) * carTxt;
          dyCar = -CAR_TEXTO_SOBE * carTxt;
          aCar = anim_clamp(1.0f - fabsf(carOff - (float)carAplicado) * 4.0f, 0.0f, 1.0f);
        }
        heroWeb(a2 * k * f * aCar, -scrollY + (1.0f - a2) * NV_TELA_H * 0.05f + c * NV_CINEMA_DESCE + dyCar);
        heroDx = 0.0f;
      } else {
        heroWeb(NV_TXTGATE_AQUECER, -scrollY + NV_TELA_H * 0.05f);
        textogate_passo(&gateHero, txt_pendentes - pend0,
                        SDL_GetTicks());
      } }
    if (c > 0.005f) logoCinema(c * a2);
    if (ta > 0.005f) trocaarte_desenhar(logoDe(idx)); }


  if (corpoSobArte()) return;
  // Casa (2026-12-15): item 51, with the shorter hero the FIRST row of a film peeks under it on the first screen, like the series'
  // season pills: it comes in with the hero (epLinhaAlfa) instead of waiting for the scroll. Only that row: the rest of the film
  // page stays hidden at the top as before (corpoOculto), so the cost on the Mi Box is one row, not the page.
  int r0Filme = -1;
  // Casa (2026-12-18): GitHub #15, in the carousel only once the hero has really started to rise (not on the card).
  if (!ehSerie() && heroSobe() > 1.0f)
    for (int o = 0; o < N_ORDEM; o++)
      if (secaoN(ORDEM_FILME[o]) > 0) { r0Filme = ORDEM_FILME[o]; break; }
  if (corpoOculto(ehSerie())) {
    if (r0Filme >= 0) desenhaSecao(r0Filme, epLinhaAlfa() * carSobeK(), agora);   // Casa (2026-12-15): item 51; (2026-12-18) #15 fade in the carousel
    if (pessoaAberta) { ponteiro_camada(); desenhaPessoa(s); }
    if (colListaAberta) { ponteiro_camada(); desenhaListaColecao(s); }
    if (episodios_menu_aberto()) ponteiro_camada();
    reacaoPendente(s);
    maisDesenhar();
    polDesenhar(1.0f - trocaarte_visivel());   // Casa (2026-12-15): item 50
    if (amtui_aberta()) { ponteiro_camada(); amtui_desenhar(agora); }
    if (notasui_folha_aberta()) ponteiro_camada();   // Casa (2026-12-15): item 25, the ratings sheet over everything
    notasui_folha_desenhar(agora);
  if (sinopse_aberta()) sinopse_desenhar();
    return;
  }
  desenhaEsqueletoEpisodios(a2 > pg ? a2 : pg);
  desenhaEsqueletoElenco(corpoAlpha(a2));
  // The two rows of the series' first screen come in with the hero, and not with the
  // scrolling (pg stays at 0 with the focus on them).
  for (int r = 0; r < N_SECOES; r++)
    desenhaSecao(r, ((ehSerie() && (r == SEC_TEMPORADAS || r == SEC_EPISODIOS)) || r == r0Filme)
                    ? epLinhaAlfa() : corpoAlpha(a2), agora);   // Casa (2026-12-15): item 51, + the film's first row
  // ABOVE everything: the person sheet is another screen, not a section of this one.
  // The pointer (#99) does not reach the page underneath either of the two.
  if (pessoaAberta) { ponteiro_camada(); desenhaPessoa(s); }
  if (colListaAberta) { ponteiro_camada(); desenhaListaColecao(s); }
  // And the watched menu over the sheet too: it is the last to open.
  if (episodios_menu_aberto()) ponteiro_camada();
  reacaoPendente(s);
  menuDeVisto(agora);
  maisDesenhar();
  polDesenhar(1.0f - trocaarte_visivel());   // Casa (2026-12-15): item 50
  if (amtui_aberta()) { ponteiro_camada(); amtui_desenhar(agora); }
  if (notasui_folha_aberta()) ponteiro_camada();   // Casa (2026-12-15): item 25, the ratings sheet over everything
  notasui_folha_desenhar(agora);
  if (sinopse_aberta()) sinopse_desenhar();
}

static void ultimoEpisodio(int *t, int *e) {
  int nt, ti;
  *t = *e = 0;
  if (!ehSerie()) return;
  nt = extras_n_temporadas();
  for (ti = nt - 1; ti >= 0; ti--) {
    int num = extras_temporada_numero(ti), ne = extras_n_eps(ti);
    if (num <= 0 || ne <= 0) continue;     // especiais (T0) nao fecham a serie
    *t = num; *e = extras_ep_numero(ti, ne - 1);
    return;
  }
}

int detail_indice(void) { return idx; }
int detail_pediu_reproduzir(void) { int v = pedReproduzir; pedReproduzir = 0; return v; }
// A playback request coming from OUTSIDE the screen (OK on the "Continuar
// assistindo" card, issue #93): the next frame falls into the same branch as
// detail_pediu_reproduzir in app.c, with the page already open underneath.
void detail_pedir_reproduzir(void) { pedReproduzir = 1; }
void detail_pedir_trailer(void) { pedTrailer = 1; pedTrailerAte = 0; }
int detail_pediu_abrir(void) { int v = pedAbrir; pedAbrir = -1; return v; }
void detail_volta_notar(int novo) {
  if (voltando) { voltando = 0; return; }       // this swap IS the way back: it does not stack
  if (!aberto || saindo || novo == idx || idx < 0) return;
  if (nVolta == (int)(sizeof voltaPilha / sizeof *voltaPilha)) {
    memmove(voltaPilha, voltaPilha + 1, sizeof voltaPilha - sizeof *voltaPilha);
    nVolta--;
  }
  voltaPilha[nVolta++] = idx;
}
// Consume only on the same title that received the request: a stale
// action would mark the newly opened detail as watched on Trakt.
int detail_pediu_assistido(void) {
  const CatItem *ci;
  int v = pedAssistido;
  char id[sizeof pedAssistidoId];
  pedAssistido = 0;
  snprintf(id, sizeof id, "%s", pedAssistidoId);
  pedAssistidoId[0] = 0;
  ci = cat_item(idx);
  return v && ci && !strcmp(ci->imdb, id);
}
int detail_pediu_marcar(void)     { int v = pedMarcar;     pedMarcar = 0;     return v; }
int detail_pediu_amigos(char *imdb, size_t tam) {
  const CatItem *c = cat_item(idx);
  if (!pedAmigos) return 0;
  pedAmigos = 0;
  if (imdb && tam) snprintf(imdb, tam, "%s", c ? c->imdb : "");
  return 1;
}
int detail_pediu_fontes(void)     { int v = pedFontes;     pedFontes = 0;     return v; }
// The episode locked by the request, if there was a card/menu behind it.
// 0/0 = the sheet belongs to the title (hold on the primary, "..." button): no lock.
int detail_pediu_fontes_ep(int *t, int *e) {
  int tt = pedFontesT, te = pedFontesE;
  pedFontesT = pedFontesE = 0;
  if (t) *t = tt; if (e) *e = te;
  return tt > 0 && te > 0;
}
int detail_pediu_explorar(void)   { int v = pedExplorar;   pedExplorar = 0;   return v; }
// "Reproduzir desde o inicio" still falls into the same path as the primary: the
// router only knows how to open the player at the saved point. Consuming the request here avoids
// it being left hanging.
int detail_pediu_do_inicio(void)  { int v = pedDoInicio;   pedDoInicio = 0;   return v; }

// Once per request: the page left by the LEFT and wants the sidebar in its place. app.c reads it after detail_aberto() becomes 0.
int detail_pediu_menu(void) { int v = pediuMenu; pediuMenu = 0; return v; }
// The sidebar opened/closed over the page. The trailer in the background does NOT close
// (it would close and only come back from the start, with the whole wait): it stays muted while
// the sidebar is open and recovers the sound it had when it closes.
// trailer_continuar only swaps the volume/rectangle of the SAME source, without reopening it.
void detail_sob_menu(int sim) {
  sim = sim && aberto;
  if (sim == sobMenu) return;
  sobMenu = sim;
  if (!trailer_aberto() || trailer_cheia()) { if (sim) somAntesMenu = 0; return; }
  if (sim) {
    somAntesMenu = trailer_com_som();
    if (somAntesMenu) trailer_continuar(trailer_retangulo(), 0);
  } else if (somAntesMenu) {
    trailer_continuar(trailer_retangulo(), 1);
    somAntesMenu = 0;
  }
}
int detail_sob_menu_ativo(void) { return sobMenu; }

// TEXT AND COMPONENT SCALE (escala.h): the public entries link the text layer; the body measures NV_TELA_W/H on its virtual screen.
void detail_evento(const SDL_Event *e) { TXT_INI(); detail_evento_(e); TXT_FIM(); }
void detail_atualizar(float dt, Uint32 agora) { TXT_INI(); detail_atualizar_(dt, agora); TXT_FIM(); }
void detail_desenhar(Uint32 agora) {
  int clip = gfx_cortar_invisiveis;
  if (epModerna() && nivel >= 1 && foco.fileira == SEC_EPISODIOS)
    gfx_cortar_invisiveis = 1;
  TXT_INI(); detail_desenhar_(agora); TXT_FIM();
  gfx_cortar_invisiveis = clip;
}
