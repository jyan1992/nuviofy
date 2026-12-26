// What the TABS of the title screen show besides the cast: Trakt rating, Trakt comments and
// related titles.
//
// All of this already exists in the web app (renderExternalRatingsRow, the comments section and
// the "Mais como este" tab), and none of the three had a source in the port, which is why the tabs
// fell back to "Sem informacao" (No information). All requests talk to api.trakt.tv by IMDb id,
// with no identifier translation in the middle: Trakt resolves "tt1234567" directly, and TMDB does not.
#ifndef NV_EXTRAS_H
#define NV_EXTRAS_H
#include <stddef.h> // Casa (2026-12-14): size_t for extras_mdblist_chave_copiar
// Clear published detail/trailer data and invalidate its in-flight requests.
void extras_abrir_sessao(void);

#define EX_COMENT_MAX 8
#define EX_REL_MAX   12

// Requests everything about a title. Does not block: it fires a thread. Repeating with the same `imdb`
// does not redo the request. `serie` decides between /shows and /movies. `tmdbId` is the title's id on
// TMDB (0 when unknown). It serves only the COLLECTION, which TMDB exposes only by its own id: there is
// no path by IMDb.
void extras_pedir(const char *imdb, int serie, long tmdbId);

// Trakt rating in 0..100 (0 = not arrived yet or does not exist) and how many voted. The web shows the
// same rating that mdbList returns for "trakt".
int  extras_nota_trakt(void);
int  extras_votos_trakt(void);

// RATING SOURCES, in the order the web lists them (renderExternalRatingsRow, metaDetailsScreen.js:3410).
// All except IMDb and Trakt come from mdbList, which needs the owner's key in art/mdblist.txt. Without the
// file they stay at 0, and the row shows only the two we have on our own account.
//
// The last four (Metacritic users, MyAnimeList, Roger Ebert and the MDBList aggregate rating) are only
// requested when the person turns them on in the title's row (ajustes_nota_titulo): each source is one
// extra POST, and nobody pays four trips for something they will not see. They are at the END of the enum
// on purpose: the index is the one of the rating vector and of the marks.
typedef enum {
  EX_TRAKT, EX_IMDB, EX_TMDB, EX_TOMATOES, EX_AUDIENCE, EX_METACRITIC,
  EX_LETTERBOXD, EX_METAUSER, EX_MAL, EX_EBERT, EX_MDBSCORE, EX_NFONTES
} ExFonte;

// Reads art/mdblist.txt. Without it the module works with Trakt and IMDb only.
void extras_carregar(const char *dirArte);

// 1 when an mdbList key exists (account or art/mdblist.txt). The Settings screen shows only the state: the
// characters never leave this module.
int  extras_mdblist_tem_chave(void);
// Casa (2026-12-14): key typed on this TV ("" forgets it); it wins over the account's and the package's.
void extras_chave_tv(const char *chave);
int  extras_mdblist_chave_da_tv(void);
void extras_mdblist_chave_copiar(char *dst, size_t n);

// mdblist key coming from the ACCOUNT. Same reason as TMDB: as long as it comes out of art/mdblist.txt
// (which is even mode 0600), the package distributes the key of whoever built it.
void extras_definir_chave(const char *chave);

// Rating of the source, RAW multiplied by 10 (the imdb comes with one decimal place and must fit in an
// integer). 0 = none. Divide by 10 and use extras_fonte_percentual() to know whether the result is "6.2"
// or "66%".
int  extras_nota(int fonte);
int  extras_fonte_percentual(int fonte);
const char *extras_fonte_marca(int fonte);
// ABSOLUTE path of the mark file. See the note in extras.c: a relative one does not work, because the app's
// working directory is not the art folder.
const char *extras_caminho_marca(int fonte);
// Mark by FILE NAME, for those that are not a rating source (Trakt's wordmark, "trakt_wordmark").
const char *extras_caminho_marca_nome(const char *nome);

// Comments: the most liked first, which is the order of `comments/likes`.
int  extras_n_comentarios(void);
const char *extras_comentario_usuario(int i);
const char *extras_comentario_texto(int i);
int  extras_comentario_curtidas(int i);
// Rating from WHOEVER COMMENTED (Trakt's user_rating), 0..10; 0 when they did not rate. The reference shows
// "10/10  17 curtidas" (17 likes) in the card's footer.
int  extras_comentario_nota(int i);
// ep selects the episode list; otherwise the title's comments.
const char *extras_comentario_data(int ep, int i);
int extras_comentario_spoiler(int ep, int i);
int extras_comentario_respostas(int ep, int i);
// Comment language ("en") when it differs from the interface's; "" otherwise.
const char *extras_comentario_lingua(int i);
const char *extras_comentario_ep_lingua(int i);

// EPISODE COMMENTS, for the "Série | Episódio" selector that the reference shows above the cards.
//
// They are a SEPARATE query on Trakt (/shows/<id>/seasons/<t>/episodes/<e>/comments/likes), not a slice of
// the series list: the two sets do not overlap. Done ON DEMAND: one trip per episode, and only when the owner
// picks the "Episódio" tab.
//
// `imdbSerie` accepts both "tt1234567" and the "tt1234567:2:4" that the episode list uses; the part after the
// first ':' is ignored.
void extras_pedir_comentarios_ep(const char *imdbSerie, int temporada, int episodio);
int  extras_n_comentarios_ep(void);
// Paged episode feed. Appends in the worker; repeated near-end requests coalesce.
void extras_comentarios_ep_mais(void);
void extras_comentarios_ep_cancelar(void);
int extras_comentarios_ep_tem_mais(void);
int extras_comentarios_ep_tmdb(void);
// 1 while the query is in flight. Whoever draws uses this to show "carregando" (loading) instead of "nao ha
// comentarios" (no comments): the two states are both the empty list, and confusing them makes the episode
// look as if it has no comments at all.
int  extras_comentarios_ep_carregando(void);

// 1 while the extras search is in the air. Whoever draws uses it to show a skeleton instead of an empty section.
int  extras_carregando(void);
// Casa (2026-12-18): 1 once the Trakt and MDBList rating trips of the open title are over (or the thread ended).
int  extras_notas_prontas(void);
const char *extras_comentario_ep_usuario(int i);
const char *extras_comentario_ep_texto(int i);
int  extras_comentario_ep_curtidas(int i);
int  extras_comentario_ep_nota(int i);
const char *extras_comentario_ep_data(int i);
int extras_comentario_ep_respostas(int i);
int extras_comentario_ep_spoiler(int i);
// Lazy episode cache, shared by the comments tab and the context panel.
int extras_comentarios_ep_do(const char *imdb, int temporada, int episodio);
typedef struct { int nota, votos, distribuicao[11]; } ExEpNotas;
void extras_notas_ep(ExEpNotas *saida);

// RATINGS PER EPISODE, for the panel that the web shows for a SERIES in place of the cards
// (renderSeriesRatingsPanel, metaDetailsScreen.js:3843): a row of seasons and a grid of pills "E<n> / rating",
// coloured by band.
//
// It comes from ONE call: /shows/<id>/seasons?extended=episodes,full returns all the seasons with each
// episode's rating included. Asking episode by episode would be dozens of calls to draw one tab.
// 64 and not 12: paired with CAT_TEMP_MAX (#79), because the ratings tab also cut South Park at T12.
#define EX_TEMP_MAX 64
#define EX_EP_MAX   30
int  extras_n_temporadas(void);
int  extras_temporada_numero(int t);
int  extras_n_eps(int t);
int  extras_ep_numero(int t, int i);
// Episode rating in TENTHS (72 = 7.2); 0 = no rating.
int  extras_ep_nota(int t, int i);

// COLLECTION (franchise) of the film, for the tab the web calls by its name. It comes from
// /movie/<id> -> belongs_to_collection -> /collection/<id>. The parts only carry the TMDB id, so opening one
// goes through the same path as an actor's credit (desc_pedir_titulo_tmdb).
#define EX_COL_MAX 12
const char *extras_colecao_nome(void);
int  extras_n_colecao(void);
const char *extras_colecao_titulo(int i);
const char *extras_colecao_ano(int i);
long extras_colecao_tmdb(int i);
// Art and text of the collection, for the page's mini card and the saga list. The parts already come in SAGA
// ORDER (release date; no date at the end). Absolute URLs from image.tmdb.org (poster w342, background w780),
// "" when there is none. The part's rating in TENTHS (71 = 7.1), 0 = no rating.
const char *extras_colecao_capa(void);
const char *extras_colecao_fundo(void);
const char *extras_colecao_sinopse(void);
const char *extras_colecao_poster(int i);
const char *extras_colecao_sinopse_parte(int i);
int  extras_colecao_nota(int i);

// PRODUCTION COMPANIES AND NETWORKS, for the logo row on the detail page. On the web it is
// renderCompanySections ("Production"/"Network"). It comes from the main body of /movie|tv/<id>: no extra trip.
// `rede` distinguishes NETWORK (series only) from COMPANY, which is the TMDB source type that OK opens in vertudo.
// logo is an absolute URL (image.tmdb.org w185) and is "" when the logo is .svg: the package does not decode svg,
// so whoever draws it falls back to the name.
int         extras_n_estudios(void);
// ORIGINAL LANGUAGE of the title ("it", "ja", "en"...), or "" when unknown. It comes from TMDB's
// `original_language`, in the same body the sheet already downloads. It serves the "Áudio: Original"
// (Audio: Original) setting: see linguas.h.
const char *extras_idioma_original(void);

const char *extras_estudio_nome(int i);
const char *extras_estudio_logo(int i);
long        extras_estudio_tmdb(int i);
int         extras_estudio_rede(int i);

// EPISODES ALREADY WATCHED, from Trakt (/shows/<id>/progress/watched). The episode card gets a mask and a check
// when the owner has already seen it. Without this, whoever follows a series had no way of knowing where they
// stopped by looking at the list.
int  extras_ep_visto(int temporada, int episodio);
// 1 only after receiving this work's history. With no answer, do not infer that all the episodes are still to watch.
int extras_progresso_pronto(void);
void extras_teste_progresso(const char *id, int vistos, int exibidos, int pt, int pe);
int extras_proximo_episodio(int *temporada, int *episodio);
// HOW MUCH OF THE SERIES HAS BEEN SEEN. The two counters come from the TOP of the same /progress/watched response
// that is already downloaded: zero extra requests. Returns 0, writing nothing, while the history has not arrived
// or when the series has no aired episode.
int extras_progresso_serie(int *vistosEp, int *exibidos);

// TECHNICAL SHEET of the film, for the section "Detalhes do Filme" (Film details).
//
// All of this comes from the SAME /movie/<id> call that the collection already made. The body always carried
// status, runtime, release_date and the countries, and the parse only read belongs_to_collection and threw the
// rest away. With `append_to_response=release_dates,videos` the same trip now also brings the age rating and
// the trailers. No new network request.
//
// Empty ("" or 0) when it has not arrived yet or TMDB does not have the field. Whoever draws it must OMIT the row
// in that case, and never write a fallback value: see the note about the rating hard-coded in descoberta.c.
const char *extras_ficha_status(void);          // "Released", "Post Production"
int         extras_ficha_duracao(void);         // minutos; 0 = nao ha
const char *extras_ficha_paises(void);          // "United States of America, Canada"
const char *extras_ficha_classificacao(void);   // "R", "PG-13", "14"
// Casa (2026-12-15): item 52, the Italian certification only ("T", "6+", "14+", "VM18"), "" when TMDB has none for IT.
const char *extras_ficha_classificacao_it(void);
const char *extras_ficha_digital(void);         // earliest announced digital release, ISO or empty
const char *extras_ficha_lancamento(void);      // "2026-01-15"

// TRAILERS. The YouTube id, name and thumbnail come from TMDB's /movie/<id> or /tv/<id>
// (append_to_response=videos, include_video_language=<ui>,en,null); a series without a video in the work falls
// back to the most recent season. The card is focusable and OK opens the video in the platform's native app: the
// webOS browser (luna-send), the Tizen tab (window.open) or the desktop browser (open).
#define EX_TRAILER_MAX 6
int         extras_n_trailers(void);
const char *extras_trailer_yt(int i);        // id do video ("dQw4w9WgXcQ")
void extras_trailer_audio_iso(char *dst);  // 2-letter ISO of the audio requested for the trailer; "" for Original (only TMDB knows)
int extras_trailer_idioma_preferido(int i);  // 1 in the chosen non-English audio, -1 TMDB pending
const char *extras_trailer_nome(int i);      // "Official Trailer"
// Thumbnail URL. Predictable from the id, with no API call: it is the same path the web uses
// (metaDetailsScreen.js:5728). Pass it straight to tex_obter: the texture cache downloads and stores any URL by itself.
const char *extras_trailer_miniatura(int i);
// Opens the trailer in the native app (browser/YouTube). No return.
void        extras_trailer_abrir(int i);

// Fetches only TMDB's `videos` for the hero trailer. This queue is separate from the detail page's extras: changing
// the highlight does not clear credits, the sheet or trailers that another screen is still drawing. The request is
// single-flight per IMDb and has a generation, so a response from an old highlight is never published on the new title.
void        extras_hero_trailer_pedir(const char *imdb, int serie, long tmdbId);
// Copies a valid id to `dst` only when the complete response belongs to the requested IMDb. The snapshot under the
// lock stops home from combining n and a pointer from two generations during an A -> B -> A switch.
int         extras_hero_trailer_obter(const char *imdb, char *dst, unsigned cap);
int extras_hero_trailer_obter_i(const char *imdb, int i, char *dst, unsigned cap);  // Casa
int         extras_hero_trailer_idioma_preferido(const char *imdb);  // same, for the hero
int         extras_hero_trailer_idioma_preferido_i(const char *imdb, int i);  // Casa: i-th of the list
#ifdef NUVIO_TRAILER_TEST
int         extras_hero_trailer_parse(const char *json, char *dst, unsigned cap);
#endif

// SERIES SCHEDULE: when the next episode airs, and the status of the series.
//
// It comes from the SAME /tv/<id> body that already brought the networks, "more like this" and the season list:
// `status`, `next_episode_to_air` and `last_episode_to_air` were always there and were being discarded. NO NEW
// NETWORK REQUEST on the title page: it is the same call as the film's technical sheet, above.
//
// Empty when it has not arrived or when TMDB does not have the field, and in that case whoever draws it OMITS the
// row. A series that has ended returns `status` with an empty date: that is the case where the interface says
// "Série encerrada" (Series ended) instead of an invented date.
//
// These fields are also handed to agenda.c, which keeps them per profile. The accessors here exist for the test and
// for anyone who wants the raw data of the current visit.
const char *extras_agenda_status(void);       // "Returning Series", "Ended"
const char *extras_agenda_data(void);         // "2026-09-18"; "" = nao ha
const char *extras_agenda_data_ultimo(void);  // last episode that aired
const char *extras_agenda_nome_ep(void);
int         extras_agenda_temporada(void);
int         extras_agenda_episodio(void);

// Related titles, for the "Mais como este" tab.
int  extras_n_relacionados(void);
const char *extras_relacionado_titulo(int i);
const char *extras_relacionado_ano(int i);
const char *extras_relacionado_imdb(int i);
// Related title poster (URL). It comes from `extended=images` on Trakt, which returns the path without a scheme;
// https is added here.
const char *extras_relacionado_poster(int i);
#ifdef NV_SHOT_HOOKS
void extras_shot_relacionados(const char *const *titulo, const char *const *ano,
                              const char *const *poster, int n);
void extras_shot_relacionados_ids(const char *const *titulo, const char *const *ano,
                                  const char *const *poster, const char *const *imdb,
                                  int n);
#endif


// SUMMARY OF ANY TITLE, for the information extension of the poster menu (ctxinfo.c). It does NOT touch the title
// page's state (the menu also opens over it): it has its own thread and cache, per IMDb, and the last request wins.
// See the note in extras.c. `semSinopse` = the title did not bring a synopsis, and the trip to TMDB in the
// interface's language is worth it.
typedef struct {
  int  cru[EX_NFONTES];   // as extras_nota (raw x 10); 0 = none
  int  duracao;           // minutes (film) / of the episode (series); 0 = none
  char cert[12];          // classificacao do Trakt ("PG-13", "TV-MA")
  char status[32];        // series status on Trakt ("returning series")
  char sinopse[700];      // TMDB, in the interface language
  char sinopseEn[700];    // Trakt, in English (only when the interface is English)
  int  pronto, carregando;
} ExResumo;
void extras_resumo_pedir(const char *imdb, int serie, int semSinopse);
// 1 when there is something (partial or complete) in the cache for the title.
int  extras_resumo_obter(const char *imdb, ExResumo *saida);
// Writes to the cache without the network (tests and captures).
void extras_resumo_definir(const char *imdb, const ExResumo *r);

int extras_trailer_so_idioma(void);

#endif
