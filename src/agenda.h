#include "arteurl.h"
// AGENDA: when the next episode of the series the owner follows airs, and the reminder for the day it airs.
//
// ---------------------------------------------------------------------------
// WHERE THE DATE COMES FROM, and why it costs no new request on the detail page
//
// The body of TMDB's /tv/<id>, the SAME one extras.c already downloads to build the networks,
// "more like this" and the season list, always carries three fields that the
// old parse read and threw away:
//
//   "status": "Returning Series" | "Ended" | "Canceled" | "In Production" | ...
//   "next_episode_to_air": { season_number, episode_number, name, air_date }
//   "last_episode_to_air": { ... }
//
// In other words: on the title screen the agenda is FREE, by the same argument that
// extras.h already records for the film's technical sheet ("No new network
// request"). The only change was taking the series out of the toggle guard: see the note in
// extras.c.
//
// WHY TMDB AND NOT TRAKT. Trakt has /shows/<id>/next_episode, and the app already talks
// to it by IMDb id without translation. It loses on three measured points:
//   1. It is ONE MORE request: the TMDB body is already in hand.
//   2. Without `?extended=full` it does not return the date; with it, there are two requests
//      (one for the episode, another for the series' `status`).
//   3. Trakt's `first_aired` is a UTC instant; the air date of an episode
//      is a calendar DATE. Converting UTC->local with the device's time zone
//      (which on a TV is not always right) shifts the premiere by one day.
// Trakt's `status` is still read by extras.c when it exists, and this module
// accepts both spellings (Trakt writes in lowercase).
//
// ---------------------------------------------------------------------------
// THE REMINDER ON A TV WITHOUT PUSH
//
// There is no notification. Neither webOS nor Tizen delivers anything to a closed app, and
// this app has no background service. Saying "we will let you know" would be a lie.
//
// What the reminder DOES, and it is real:
//   - records the intent in lembretes-p<N>.txt, per profile, through the same
//     atomic dados_gravar as the session (the pattern of fileirasui-p<N>.txt);
//   - the series moves to the top of the Agenda screen, with the day marked;
//   - when the day ARRIVES, agenda_devidos() returns the due reminders that have not
//     been announced yet, once per episode: the same content-mark discipline as
//     atualizacao.c and recintro.c. Whoever opens the app sees the notice; whoever does not
//     open it sees nothing, and the interface does not promise otherwise.
//
// ---------------------------------------------------------------------------
// WHAT LIST IS "THE SERIES I FOLLOW"
//
// Two sources, joined:
//   1. CatItem.naLista: the SINGLE mark where the three "want to watch" surfaces all land
//      (local salvos.h, Trakt watchlist, account library).
//      See the note in salvos.h: there is ONE reading destination, on purpose.
//   2. progresso.h: series with a saved position in the ACTIVE PROFILE. Whoever is in
//      the middle of season 3 follows the series even without ever tapping "+".
// Films stay out: they have no next episode.
#ifndef NV_AGENDA_H
#define NV_AGENDA_H

#include <stddef.h>

#define AG_MAX 120

// Series status. The order matters for the grouping of the screen.
typedef enum {
  AG_DESCONHECIDA = 0,
  AG_VOLTANDO,      // "Returning Series" / "returning series"
  AG_PRODUCAO,      // "In Production", "Planned", "Pilot"
  AG_ENCERRADA,     // "Ended"
  AG_CANCELADA      // "Canceled" / "Cancelled"
} AgSituacao;

typedef struct {
  char imdb[24];
  char titulo[160];
  char poster[NV_ARTE_URL_MAX];
  int  situacao;          // AgSituacao
  int  temporada, episodio;
  char nomeEp[120];
  char dataProx[12];      // ISO "2026-09-18"; "" = nao ha data
  char dataUlt[12];       // ISO date of the last episode that aired
  int  lembrete;          // 1 = the owner asked to be reminded
  // --- WHAT CAME IN THE SAME BODY AND WAS THROWN AWAY -------------------------
  //
  // The five fields below come out of the SAME /tv/<id> that this module already downloads
  // to read `status` and `next_episode_to_air`. Zero new requests: the same accounting
  // as the note at the top of this file does for the date. They were read because the
  // Agenda screen needed more than "title + day", and the alternative was to
  // invent (news, quote) or pay for a new query.
  //
  // Empty/zero = TMDB does not have the field for this series, and whoever draws it OMITS
  // the line. Never a fallback value: see PRODUCT.md.
  char sinopse[400];      // overview of the next episode; of the LAST one when there is no next
  char tipoEp[24];        // episode_type cru: "premiere", "finale", "mid_season", "standard"
  char rede[64];          // networks[0].name — "Apple TV+", "HBO"
  int  duracao;           // minutes of the episode; 0 = none
  int  temporadas;        // number_of_seasons
  // First genre (TMDB genres[0].name or Cinemeta genres[0]). The screen only uses it
  // when the catalog does not have the item: with a catalog, its genre wins.
  char genero[48];
  // LANDSCAPE ART for the Agenda's left column (C1): the still of the
  // next episode when TMDB already has it, otherwise the series backdrop (TMDB or
  // Cinemeta's `background`), otherwise the catalog backdrop. "" = only the poster.
  // It comes from the SAME bodies the thread already downloads: no new request.
  char fundo[512];
} AgItem;

// Reads the cache and the reminders of the active profile. Call after dados_iniciar.
// Repeating it with the same profile costs nothing; with another profile, it reloads.
void agenda_iniciar(void);

// Classifies the raw `status` from TMDB OR Trakt. Recognizes both spellings
// because extras.c overwrites TMDB's status with Trakt's when there is a token.
AgSituacao agenda_situacao_de(const char *cru);

// Stores what the parse read. Safe across threads. `titulo`/`poster` may come
// empty: what was already stored is not erased by an empty field.
void agenda_registrar(const char *imdb, const char *titulo, const char *poster,
                      const char *statusCru, int temporada, int episodio,
                      const char *nomeEp, const char *dataProx,
                      const char *dataUlt);

// The rest of the /tv/<id> body, written to the SAME record. Separate from
// agenda_registrar on purpose: extras.c calls only the first (the title page already has these
// data in other sections) and this module's thread calls both. An empty or zero field does not erase
// what was already there.
void agenda_registrar_extra(const char *imdb, const char *sinopse,
                            const char *tipoEp, const char *rede,
                            const char *genero, int duracao, int temporadas);

// The landscape art (episode still or backdrop) in the SAME record.
// Empty does not erase what was there; without a record it creates nothing.
void agenda_registrar_fundo(const char *imdb, const char *url);

// Stored record, or NULL. The pointer is valid until the next write: copy it
// if it is going to cross a frame.
const AgItem *agenda_registro(const char *imdb);

// ONE LINE for the title page, already translated and ready to draw.
// Returns 0 and writes "" when there is nothing honest to say (series without
// a record, or a record with no date and no known status): the line then
// DISAPPEARS, instead of showing a fallback value. See PRODUCT.md.
int agenda_frase(const char *imdb, char *dst, size_t tam);

// 1 when there is a FUTURE date (or today's) to remind of. This is the condition for the
// "Lembrar-me" button: a finished series or one without a date gets no button at all.
int agenda_pode_lembrar(const char *imdb);

int agenda_lembrete(const char *imdb);            // 1 = ligado
// Turns it on/off and WRITES. Returns the new state. Ignores whoever cannot be reminded.
int agenda_alternar_lembrete(const char *imdb);

// Movie alerts share profile-scoped reminder storage. Unknown stream count = -1.
int agenda_filme_elegivel(const char *lancamento, const char *digital, int fontes);
int agenda_filme_alternar(const char *imdb, const char *titulo, const char *poster);
int agenda_filme_devido(AgItem *saida);
void agenda_filme_aberto(const char *imdb);
// UI tick: captures add-ons, starts/reaps one bounded worker; never waits for network.
void agenda_filmes_atualizar(void);

// --- calendar -------------------------------------------------------------
// Rebuilds the list of followed series from the catalog, the progress and the
// cache. Returns how many. MAIN THREAD.
int agenda_montar(void);
int agenda_n(void);
const AgItem *agenda_lista(int i);

// --- dates ------------------------------------------------------------------
// "today" in ISO ("2026-09-16"). Replaceable for testing; passing NULL or ""
// returns the system clock.
void agenda_definir_hoje(const char *iso);
const char *agenda_hoje(void);

#define AG_SEM_DATA (-100000)
// Days from today until `iso`. 0 = today, 1 = tomorrow, negative = already passed.
// AG_SEM_DATA when the entry is not an ISO date.
int agenda_dias(const char *iso);

// "hoje", "amanhã", "em 6 dias", "18 de setembro de 2026": the short form
// when it is near, the spelled-out date (desc_data_extenso, the same as the rest
// of the app) when it is far. Empty for an invalid entry.
void agenda_quando(const char *iso, char *dst, size_t tam);

// --- the calendar pieces -------------------------------------------------
// The Agenda screen draws a TIMELINE: the day in numerals, the month as the section header
// and the weekday as support. None of these three pieces comes out of
// agenda_quando (which returns the whole sentence), and formatting a date in two places
// is how this repository already lost an afternoon: see the note on desc_data_extenso
// just above. So the pieces come out here.
int agenda_dia(const char *iso);      // 1..31; 0 = entrada invalida
int agenda_mes(const char *iso);      // 1..12; 0 = invalida
int agenda_ano(const char *iso);      // 2026; 0 = invalida
// 0 = Sunday ... 6 = Saturday. -1 when the entry is not a date.
int agenda_semana(const char *iso);
// Month name and weekday abbreviation, already as a translation KEY: whoever draws
// passes it straight to txt_linha, which translates (see idioma.h). The month names
// are the SAME as in desc_data_extenso, on purpose: two month tables
// diverge in the first translation review.
const char *agenda_mes_nome(int mes);
const char *agenda_semana_nome(int dia);

// How much is LEFT, always in short form, for any distance: "hoje",
// "amanhã", "em 6 dias", "em 7 semanas", "em 5 meses". Unlike
// agenda_quando, which from one week on returns the spelled-out date: on the timeline the date
// is already drawn in the numeral next to it, and repeating it spelled out is the ink this redesign
// spent without saying anything new.
void agenda_falta(const char *iso, char *dst, size_t tam);

// The episode's MILESTONE: "Estreia da temporada", "Final da temporada", "Final da
// meia temporada". It comes from TMDB's `episode_type`, a field of the same body
// that says exactly this: it is not inferred from the episode number, which would be wrong for
// every series with uneven season sizes.
// Returns 0 and writes "" when the type is "standard" or unknown: an ordinary
// episode has no milestone, and writing "episodio" there would be noise.
int agenda_marco(const AgItem *it, char *dst, size_t tam);

// The SUPPORT LINE of the Agenda screen: network, duration and number of seasons, in
// order, separated by "·", skipping what does not exist. "" when none of the
// three exists: then the line DISAPPEARS, instead of showing empty separators.
void agenda_apoio(const AgItem *it, char *dst, size_t tam);

// --- due reminders -----------------------------------------------------
// Reminders whose date has arrived and that have not been announced yet. Fills
// `saida` with pointers to the built list. Call agenda_montar first.
int agenda_devidos(const AgItem **saida, int max);
// Marks as announced and WRITES: the same episode does not announce twice.
void agenda_marcar_avisado(const char *imdb);
// How many reminders have not been announced yet. Cheap (only the reminders
// table): the home notice asks this before building the whole agenda.
int agenda_lembretes_pendentes(void);

// --- update of the followed series ----------------------------------------------
// Starts a thread that fetches the followed series whose record is missing or
// old (> 12 h). THIS IS A NEW NETWORK REQUEST, and the only one in the module: without it the
// calendar only knows the series the owner has opened.
//
// THREE SOURCES, in this order, and the next one only fills what the previous one left
// empty (see the note in agenda.c, "THE THREE SOURCES"):
//   1. TMDB /tv/<id>            : only with the key (TMDB setting on);
//   2. Trakt next/last_episode  : only with Trakt linked (trakt_ativo);
//   3. Cinemeta /meta/series    : always: with no key, it is what is left for whoever comes
//                                  from the web app with TMDB off.
// Before this review it was TMDB only, and without a key the function returned right away.
void agenda_atualizar_seguidas(void);
int  agenda_atualizando(void);
// Goes up 1 for each thread that FINISHES. The screen keeps the number it saw and rebuilds
// when it changes: a counter and not agenda_atualizando()'s edge, because a thread that ends
// before the first frame (everything in network cache, or everything failed fast) would leave no edge
// to see.
int  agenda_versao(void);

// FOR TESTING ONLY: swaps the GET of the thread. Same shape as rede_baixar_st (body +
// HTTP code in *status). NULL goes back to the real network. It exists because
// tests/agenda_shot.c compiles src/agenda.c whole and opens the screen, which triggers
// the thread: without this the capture would go out to the internet.
typedef char *(*AgBaixar)(const char *url, int segundos,
                          const char *const *cab, int *status);
void agenda_rede_teste(AgBaixar f);

// --- release history (the Agenda modal) ---------------------------
//
// The episodes that aired SINCE THE REMINDER WAS TURNED ON (without a reminder:
// the last six that already aired), with what the seen-map (vistoep.h) knows
// about each one. The grid comes from ONE request to Cinemeta when the modal opens: never
// per line of the list: and stays 30 min in memory. See the note in agenda.c.
typedef struct {
  int  temporada, episodio;
  char nome[120];
  char data[12];     // ISO date of the day it aired
  int  visto;        // 1 visto, 0 nao visto, -1 ninguem sabe (vistoep_estado)
} AgEp;

enum { AG_HIST_NADA = 0, AG_HIST_BUSCANDO, AG_HIST_PRONTO, AG_HIST_FALHOU };

// Fires the request (one series at a time; repeating within the validity is free).
void agenda_historico_pedir(const char *imdb);
// The series window, filled into `saida` (up to `max`, the newest when it is exceeded),
// in date order. `*estado` receives AG_HIST_*. MAIN THREAD.
int  agenda_historico(const char *imdb, AgEp *saida, int max, int *estado);
// Index of the "next to watch" in the window: the first NOT seen; with none confirmed,
// the first unknown; -1 when all have been seen.
int  agenda_historico_proximo(const AgEp *eps, int n);
// The day the reminder was turned on ("" = no reminder). Reminders file from an earlier version,
// without the field: the date of the episode it announced.
const char *agenda_lembrete_desde(const char *imdb);
// The PURE ACCOUNT, for tests/agenda.c: Cinemeta body -> window. `desde` empty
// = the last six. `visto` comes out -1 (whoever fills it is agenda_historico).
int  agenda_historico_ler(const char *corpoCinemeta, const char *desde,
                          const char *hoje, AgEp *saida, int max);

// Apaga cache e lembretes de todos os perfis. Para o logout.
void agenda_esquecer(void);

#endif
