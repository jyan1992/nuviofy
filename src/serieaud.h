// SERIES AUDIENCE: three chart panels for the title page, all drawn with gfx_* (geometry), none with an image.
//
// WHAT EACH PANEL SAYS, AND WHERE THE NUMBER COMES FROM. This list is the part that cannot be "improved" later without
// checking the source: PRODUCT.md forbids invented metadata, and a chart is the easiest place to invent it: a generous
// label over an honest number is enough.
//
//   1. QUALITY ARC: Trakt's rating per episode of the season.
//      It is NOT IMDb. The mockup said "Nota do IMDb"; the app has no IMDb rating per episode anywhere (mdbList returns the
//      rating of the WORK, not of the episode), and what is in memory is the `rating` that Trakt sends in
//      /shows/<id>/seasons?extended=episodes,full: the same call extras.c already makes for the badges. COST: ZERO requests.
//      Whoever calls it passes the ratings that extras.h already exposes (extras_ep_nota, in tenths).
//
//   2. DROP-OFF RADAR: watchers(E_n) / watchers(E_1).
//      One /stats request PER EPISODE. It is the expensive panel; the budget is in serieaud.c's note. The label has to say that
//      it counts WHO MARKS ON TRAKT, not "the audience": they are tens of thousands of people, not the millions who watched.
//
//   3. EPISODE FINGERPRINT: four axes stacked per episode.
//      It REPLACES the mockup's "DNA da serie", which measured TONE and GENRE per episode. That does not exist in any source this
//      app queries: genre belongs to the WORK (TMDB and Trakt), never to the episode. The four axes here vary truly per episode and
//      are already at hand:
//        nota      = Trakt rating
//        retencao  = watchers / watchers(E1)          } from the same /stats
//        rever     = plays / watchers                 } from panel 2
//        conversa  = comments + votes                 } ZERO extra cost
//
// THE SERIES REVISIT INDEX (plays/watchers of /shows/<id>/stats) enters as ONE number in the footer of panel 3, said for what it
// is: plays per viewer ADDING UP ALL THE EPISODES. The mockup broke this down by year ("1o ano 68%, 2o 54%"): Trakt does not publish
// anything per year, and no calculation with what we have gets there. That part of the mockup is NOT DRAWN.
#ifndef NV_SERIEAUD_H
#define NV_SERIEAUD_H
#include "gfx.h"
#include "notasui.h"

// Max episodes PER SEASON, which is also the ceiling on /stats requests. See the budget calculation in serieaud.c.
#define SA_EP_MAX 24

// --- CICLO DE VIDA -----------------------------------------------------------

// Opens the section. CALL ONLY WHEN THE PERSON ENTERS IT, never when the page opens: the cost is one request per episode, and
// most visits to a series never scroll down this far.
//
// `imdb` accepts "tt1234567" and also the "tt1234567:2:4" from the episode list (whatever comes after the first ':' is ignored).
// `epNum` and `notaDecimos` are the vectors extras.h already has for the season (rating in tenths, 0 = no rating); they may be
// NULL, and then panel 1 stays empty while the other two carry on.
//
// Repeating with the SAME series and season does nothing again.
void serieaud_abrir(const char *imdb, int temporada, const int *epNum,
                    const int *notaDecimos, int n);

// The person left. The thread stops at the next episode boundary and discards whatever comes after. Does not block.
void serieaud_fechar(void);

// 1 while a request is in flight. The drawing uses it to show "carregando" instead of "sem informacao": the two states are the
// empty list.
int  serieaud_carregando(void);

// 1 when E1 has arrived, which is the minimum for retention to exist (it is the denominator). Before that, panel 2 has nothing to say.
int  serieaud_pronto(void);

// --- RAW DATA --------------------------------------------------------------
// They exist for the test and for whoever wants the number without the drawing. All indices are 0..serieaud_n()-1, in episode order.

int  serieaud_n(void);
int  serieaud_temporada(void);
int  serieaud_ep(int i);            // numero do episodio
int  serieaud_nota(int i);          // decimos (83 = 8.3); 0 = sem nota
int  serieaud_tem_stats(int i);     // 0 when the /stats did not come or failed
long serieaud_watchers(int i);
long serieaud_plays(int i);
int  serieaud_comentarios(int i);
int  serieaud_votos(int i);

// RETENTION in THOUSANDTHS of E1 (1000 = 100%). -1 when the data is missing.
//
// IT CAN GO OVER 1000, and that is NOT an error to be trimmed: when the pilot is an episode that many people skip (a double episode
// counted as one, a recap, a premiere that came out of order), E2 has more watchers than E1. MEASURED on Trakt on 16/09/2026:
// star-trek-deep-space-nine T1 has E1=25164 and E2=25245 watchers, which is 100.3%. Clamping at 100% would hide exactly the
// interesting case, and would also make the curve lie about the start of the season.
int  serieaud_retencao(int i);

// REVISIT = plays/watchers in HUNDREDTHS (119 = 1.19 plays per person). -1 when the data is missing. Always >= 100 when it exists.
int  serieaud_rever(int i);

// The same index for the WHOLE SERIES (/shows/<id>/stats), in hundredths. WATCH what this number is: it adds the plays of ALL the
// episodes over the viewers of the SERIES, so it grows with the size of the series (Breaking Bad gives 5962, or 59.6x, across 62
// episodes). It is not comparable with an episode's and must not be drawn as if it were. -1 = has not arrived.
int  serieaud_rever_serie(void);

int  serieaud_nota_media(void);     // tenths; 0 = cannot be calculated
int  serieaud_melhor(void);         // indice do melhor episodio; -1
int  serieaud_pior(void);

// --- SELECTION -----------------------------------------------------------------
// Panel 3 highlights ONE episode. The vocabulary is this base's: selected = FILLED LIGHT SURFACE with DARK text, no outline
// (layout.h, NV_COR_FOCO).
void serieaud_selecionar(int i);
int  serieaud_selecionado(void);

// --- DRAWING -----------------------------------------------------------------
// Glass UI 1.8: the three charts became ONE block, "Numeros da temporada N", with three cards (retention, ratings per episode,
// fingerprint) and the same episode in focus across the three. Only gfx_* primitives and text: no texture, no byte of the image budget.
typedef struct {
  int temporada;            // season NUMBER (block title)
  int tempIdx;              // indice dela em `notas` (mapa de episodios); -1
  int sel;                  // episodio em foco (indice na temporada)
  int selEp;                // numero dele
  int aberto;               // this season's audience has already been requested
  const NotasSecao *notas;  // notas por episodio de todas as temporadas
} SaBloco;
// FIXED height of the block: the data arrives without moving the stacking.
float serieaud_bloco_altura(void);
// Desenha com o canto superior esquerdo em (x, y). Devolve a altura.
float serieaud_bloco(float x, float y, const SaBloco *b, float a);
// Brings back the text gate (new title page).
void  serieaud_bloco_reiniciar(void);

#endif
