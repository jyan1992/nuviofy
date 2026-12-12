// WHERE THE TRAILER COMES FROM: the rule, no network, no screen and no hardcoded platform.
//
// Owner's request (22/09/2026): "deixa o toggle no settings de qual o source do trailer" (put
// the toggle in settings for which source the trailer comes from). Ajustes › Detalhes › "Fonte do
// trailer" (AJ_TRAILER_FONTE):
//   0 Automatico  the usual order, Apple -> IMDb -> YouTube, skipping what the platform does not
//                 play (IMDb on Samsung only with the recommendations service in the build, which
//                 asks the question with the Referer the browser does not let through; YouTube only
//                 on Samsung: the native LG app has nowhere to embed its player);
//   1 Apple TV, 2 IMDb, 3 YouTube  ONLY that one. Without it for the title (or without it on this
//                 TV), no trailer - with a log line saying why, so that "the trailer disappeared"
//                 does not become guesswork.
//
// The choice lives here, and is not duplicated in detail.c and home.c, because there are two
// consumers (title page and highlight) times two targets, and the same rule written four times
// diverges at the first change. tests/trailer-fonte.sh exercises these functions with both
// platforms in the same binary.
#ifndef NV_TRAILERFONTE_H
#define NV_TRAILERFONTE_H

// Setting values = index saved in ajustes.txt ("trailerFonteLocal N"). Do NOT reorder: the file
// stores the number.
enum { TRF_AUTO = 0, TRF_APPLE = 1, TRF_IMDB = 2, TRF_YOUTUBE = 3 };

// What each source has for the title now. `*_respondeu` = the search finished (with or without a
// trailer); while 0, the source can still arrive. YouTube has no "respondeu" (the TMDB list arrives
// without an end mark): whoever calls it sets 1 when it has given up waiting.
typedef struct {
  const char *apple;   int appleRespondeu, appleFalhou;
  const char *imdb;    int imdbRespondeu;
  const char *youtube; int youtubeRespondeu;
  int youtubeIdiomaPreferido; // 1 youtube is in the chosen (non-English) trailer audio; -1 TMDB not answered yet
} TrailerCandidatos;

typedef enum {
  TRF_ESPERA  = 0,   // the current source may still arrive: open nothing
  TRF_ABRE    = 1,   // *url/*qual preenchidos
  TRF_NENHUMA = 2    // the list ran out: no trailer (log once)
} TrailerDecisao;

// The order that the setting `ajuste` asks for on the platform (`tizen` 1 = Samsung). Writes up to 3
// TRF_* sources into `ordem` and returns how many.
int  trailerfonte_ordem(int ajuste, int tizen, int ordem[3]);
// Walks the order: the first source with a trailer opens; one that has not answered yet holds the
// queue (otherwise the fastest would always win, and Apple, which is the best, is the slowest); the
// one that answered empty (or failed) yields its turn.
TrailerDecisao trailerfonte_escolher(int ajuste, int tizen, const TrailerCandidatos *c,
                                     const char **url, int *qual);
// Next source in the order after `qual`, or 0: this decides whether the expired deadline "tries the
// next one" or "keeps the art".
int  trailerfonte_depois(int ajuste, int tizen, int qual);
int  trailerfonte_depois_dublado(int ajuste, int tizen, int qual);
// "apple" / "imdb" / "youtube", para o log.
const char *trailerfonte_nome(int qual);
// 1 when the full-screen trailer may have sound. Samsung: NEVER (owner's decision, 22/09/2026, "trailer
// fica mudo" - the trailer stays silent): the Apple one there is a video-only variant (trailerapple.c,
// varianteMidia), and switching to YouTube just for the sound put on screen the player that falls into
// "Video player configuration error". "Samsung" here is the .wgt: the native .tpk reads
// trailerfonte_tizen() == 0 (the #ifdef is __EMSCRIPTEN__), has sound on full screen and uses the LG
// rules, plus IMDb first on full screen (trailerfonte_ordem_cheia).
int  trailerfonte_com_som(int tizen);

// FULL SCREEN WITH SOUND (the Trailer button on the title page). The same as trailerfonte_ordem/_escolher,
// with ONE difference: on Automatico, with `som` 1 and trailerfonte_imdb_primeiro_cheia() on, IMDb comes
// BEFORE Apple. Why (#178, native Samsung .tpk): there Apple plays the media variant VIDEO ONLY
// (trailerapple.c, varianteMidia - the master locks up muse-server, and an <audio> next to it locked the
// video), and the IMDb MP4 has the audio together. The tester (Tizen 6.0) saw exactly that: "with sound"
// only on the titles Apple does not have, which fall to IMDb. The background/highlight (muted) still goes
// Apple first (better image); the source chosen in the setting is respected without change.
int  trailerfonte_ordem_cheia(int ajuste, int tizen, int som, int ordem[3]);
TrailerDecisao trailerfonte_escolher_cheia(int ajuste, int tizen, int som,
                                           const TrailerCandidatos *c,
                                           const char **url, int *qual);
// 1 in the .tpk (NV_TPK); 0 in the .wgt and on LG, where nothing changes. The define is for the tests.
int  trailerfonte_imdb_primeiro_cheia(void);
void trailerfonte_definir_imdb_primeiro_cheia(int sim);

// THE POSTER TRAILER THAT KEEPS ITS SOUND ON THE TITLE PAGE (request from rawldon, tpk-janela canary,
// 29/09/2026): the muted trailer of the home highlight/poster keeps playing, on the SAME player, when
// OK opens that title's page, and gains sound there (detail.c, detail_abrir). On the .tpk Apple plays
// the VIDEO-ONLY variant (see above): removing the mute from it gives no sound at all. That is why, with
// NV_TRAILER_CONTINUA_DETALHE, the highlight on Automatico tries IMDb (MP4 with audio) before Apple - only
// the highlight; the title page and full screen follow the rules above. 0 turns both off together.
// .wgt and LG: 0, nothing changes.
#ifndef NV_TRAILER_CONTINUA_DETALHE
#ifdef NV_TPK
#define NV_TRAILER_CONTINUA_DETALHE 1
#else
#define NV_TRAILER_CONTINUA_DETALHE 0
#endif
#endif
int  trailerfonte_ordem_destaque(int ajuste, int tizen, int ordem[3]);
/* Uses the actual Home order (IMDb first on native TPK), unlike depois(). */
int  trailerfonte_depois_destaque(int ajuste, int tizen, int qual);
TrailerDecisao trailerfonte_escolher_destaque(int ajuste, int tizen, const TrailerCandidatos *c,
                                              const char **url, int *qual);
int  trailerfonte_imdb_primeiro_destaque(void);
void trailerfonte_definir_imdb_primeiro_destaque(int sim);

// 1 when IMDb plays on Samsung: the build has the recommendations service, which carries the question that
// needs a Referer (#136). The define is for the tests.
int  trailerfonte_imdb_tizen(void);
void trailerfonte_definir_imdb_tizen(int sim);

// Atalhos com o ajuste gravado e a plataforma deste build.
int  trailerfonte_ajuste(void);
int  trailerfonte_tizen(void);

void trailerfonte_definir_so_idioma(int sim);
int  trailerfonte_so_idioma(void);

#endif
