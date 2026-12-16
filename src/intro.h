// OPENING MARKERS, SUMMARY AND CREDITS.
//
// TheIntroDB (api.theintrodb.org/v4/media) is the main source. IntroDB
// (api.introdb.app/segments) is another service: it only fills in types that are missing,
// without replacing TheIntroDB, AniSkip or the file's chapters.
//
// v4 accepts imdb_id or tmdb_id for lookup; responses carry tvdb_id only.
// Movies need no season/episode. TV coordinates use the provider's numbering.
// Example from the v4 OpenAPI (episode-media):
//   {"tvdb_id":71663,"type":"tv","season":1,"episode":1,
//    "intro":[{"start_ms":30000,"end_ms":90000},
//             {"start_ms":120000,"end_ms":150000}]}
//
// NO KEY and no sign-up. An unknown title answers 404 with
// {"error":"media not found"}, which here becomes "zero markers".
#ifndef NV_INTRO_H
#define NV_INTRO_H
#include <stddef.h>
// `fim` ZERO MEANS "UNTIL THE END OF THE MEDIA", which is how the API represents the
// `end_ms: null` of the credits. Whoever consumes it has to handle that case: see intro_ativo.
typedef struct { double inicio,fim; int tipo; int ani; } IntroTrecho; // ani 1 = veio do AniSkip
enum { INTRO_ABERTURA=1, INTRO_RESUMO=2, INTRO_CREDITOS=3, INTRO_PREVIA=4 };
// `temporada` and `episodio` ZERO = movie: the query goes out with the imdb only.
void intro_pedir(const char *imdb,int temporada,int episodio);
// Same as intro_pedir, but also reports the duration (s) of episodes E-1 and E+1 when the
// catalog knows it (0 = unknown): without a marker for this episode, a neighbor's marker
// becomes "how much is left until the end". See credfonte.h.
void intro_pedir_vizinhos(const char *imdb,int temporada,int episodio,double durAnt,double durProx);
// The full request (2.0.3). `tmdb` > 0: asks by tmdb_id, and `temporada`/`episodio` MUST be
// the TMDB pair (CatEp.tmdbT/tmdbE; for a movie, 0/0). tmdb 0: imdb_id with Cinemeta's numbering.
// The duration comes later, on its own, when the player reports it (intro_definir_duracao).
void intro_pedir_ids(const char *imdb,long tmdb,int temporada,int episodio,double durAnt,double durProx);
// The IntroDB backup uses the original catalog/IMDb pair, even when the main source receives the
// pair confirmed by TMDB. Never reuse the remapped pair.
void intro_pedir_ids_mapeados(const char *imdb,long tmdb,int t,int e,int imdbT,int imdbE,double durAnt,double durProx);
// Backup contract: URL /segments and objects in seconds (or ms). Returns -1 for an identity or
// invalid response; zero for a valid response with no segments.
int intro_montar_url_backup(char *url,size_t n,const char *imdb,int t,int e);
int intro_extrair_backup(const char *json,const char *imdb,int t,int e,IntroTrecho *out,int max);
// Local evidence: TMDB body already downloaded; Animation + ja/JP, with no new GET.
// If it arrives after the request, it redoes it once when it recognizes anime.
void intro_registrar_tmdb(const char *id,long tmdb,const char *json);
// Request URL (exposed for the test). durSeg 0 = no duration_ms.
void intro_montar_url(char *url,size_t n,const char *imdb,long tmdb,int t,int e,double durSeg);
// Swaps who does the GET (test). Returns the HTTP status (0 = no answer) and the body in *corpo
// (malloc) when 2xx. NULL goes back to the default (rede_pedir).
void intro_definir_buscador(int (*f)(const char *url,char **corpo,int *status));
// ANISKIP (kitsu:/mal: or IMDb/TMDB of anime mapped by Fribb, intro.c). Reads the answer from
// /v2/skip-times: op -> opening, ed -> credits, recap -> summary; per type, the release whose
// duration is closest to `dur`, refused if it differs by more than INTRO_ANISKIP_TOLERA (another
// cut). dur 0 = no comparison.
#define INTRO_ANISKIP_TOLERA 0.10
int  intro_tipos_completos(const IntroTrecho *v,int n);
int  intro_completar(IntroTrecho *dst,int n,const IntroTrecho *src,int ns,int max);
int  intro_extrair_aniskip(const char *json,double dur,IntroTrecho *out,int max);
void intro_montar_url_aniskip(char *url,size_t n,long mal,int ep,double dur);
// The MyAnimeList id in the answer of kitsu.io/api/edge/anime/<id>/mappings; 0 = none.
long intro_kitsu_mal(const char *json);
// Segments declared by the file ITSELF (MKV chapters): they replace, per type, what TheIntroDB/AniSkip
// brought, whether it arrived before or after. n=0 clears them. Zeroed by intro_desligar.
void intro_definir_capitulos(const IntroTrecho *v,int n);
void intro_desligar(void);
// Casa (2026-12-16): test hook (dados file "intro-teste.txt", read by the player). Adds one stretch
// that skips the window checks, so the skip pill can be seen on the TV mid-episode. Zeroed by intro_desligar.
void intro_teste_trecho(double ini,double fim,int tipo);
int  intro_ativo(double posSeg,double *fim,int *tipo);
// Second at which the credits start, or 0 when there is no marker. Serves posplay.c, which needs the
// INSTANT and not "I am inside".
double intro_creditos_seg(void);
// 1 if the segments (and the marker above) came from AniSkip; 0 = TheIntroDB.
int intro_creditos_aniskip(void);
// Real duration of the media (0 = unknown) and whether it is a movie: the basis of the window guard.
// It also asks again with `duration_ms` when it arrives or changes (like the official plugin), and
// tries again after a network/5xx failure.
void intro_definir_duracao(double dur,int filme);
// Acceptable window? Credits <= 900 s, opening/summary <= 180 s, movie credits only from 50% of the
// duration, SERIES credits only in the final part (intro_creditos_janela), opening/summary only in
// the first half, and no segment with an explicit end beyond the duration (a marker from another
// cut). `motivo` (optional) says why.
int  intro_janela_ok(int tipo,double ini,double fim,double dur,int filme,const char **motivo);

// WHERE AN EPISODE'S CREDITS CAN START (2.0.3). A credits marker only counts if there is still room
// until this episode window after it: 15% of the duration, with a floor of 2 min (short episode,
// anime with ED + preview ~110 s) and a ceiling of 5 min (#34: "ten minutes before the end is not
// credits"). Never more than half the episode. 22 min -> 198 s, 25 min -> 225 s, 45 min+ -> 300 s.
#define INTRO_CRED_FRAC   0.15
#define INTRO_CRED_MIN_S  120.0
#define INTRO_CRED_MAX_S  300.0
double intro_creditos_janela(double dur);

// WITH NO MARKER AT ALL, the next-episode card rises as early before the end as it should (2.0.3,
// the owner's request: NO percentage). FIXED time of typical final credits: measured on TheIntroDB,
// Breaking Bad T1E1/T1E2 have 47 s/45 s of credits, Silo T1E1 ~100 s, anime ~110 s (ED + preview).
// It was 40 s; 50 s since 08/10: on the owner's TCL the credits of Silo T2E6 start ~50 s before the
// end (the TheIntroDB marker, 2519 s of 3077 s, is from another cut and is refused by the window),
// and with 40 s the card arrived late. Short episode (< 10 min, cartoon/web series) has credits of
// ~10-20 s: 15 s. Under 2 min it is not an episode (error clip, provisional duration): no estimate.
#define INTRO_FIM_SERIE_S   50.0
#define INTRO_FIM_CURTO_S   15.0
#define INTRO_CURTO_ATE_S  600.0
#define INTRO_DUR_MIN_S    120.0
// Seconds before the end at which the estimate applies; 0 = do not estimate.
double intro_fim_estimado(double dur);

// MOVIE (2.0.3). Movie credits are long (10-20 min in superhero films), so the marker window is wider:
// 12% of the duration, a floor of 5 min, a ceiling of 15 min, never more than half. 2h -> 864 s,
// 1h30 -> 648 s, 2h30+ -> 900 s. Movie opening only in the first 20% (Inception: 0-38 s;
// Interstellar 0-53 s).
#define INTRO_CRED_FILME_FRAC   0.12
#define INTRO_CRED_FILME_MIN_S  300.0
#define INTRO_CRED_FILME_MAX_S  900.0
#define INTRO_ABERTURA_FILME_FRAC 0.20
double intro_creditos_janela_filme(double dur);
// WITH NO MARKER, the movie end panel ("Mais como este", more like this) rises at a FIXED time before
// the end (the owner, 07/10: no percentage; it was 4.5% with a floor of 150 s and a ceiling of 330 s):
// 3 min; movie under 1 h, 90 s; under 10 min (short, clip), nothing.
#define INTRO_FIM_FILME_S        180.0
#define INTRO_FIM_FILME_CURTO_S   90.0
#define INTRO_FILME_CURTO_ATE_S 3600.0
#define INTRO_FILME_MIN_S        600.0
double intro_fim_estimado_filme(double dur);

// IS THE ANSWER FOR THIS EPISODE? TheIntroDB remaps the IMDb numbering to TMDB's and echoes the
// `season`/`episode` of what it found. Measured on 07/10/2026: One Piece imdb T4E1 and T4E2 both come
// back as T1E48, so the marker would be from another episode. Only an answer that echoes the same
// requested pair counts (movie: always).
int  intro_resposta_confere(const char *json,int temporada,int episodio);
// Skip button with a timer: it disappears after INTRO_BOTAO_SEG without focus, an automatic appearance
// per segment, and returns only with the controls (osd) on screen.
#define INTRO_BOTAO_SEG 10.0
int  intro_botao(double posSeg,double agora,int osd,int focado,double *fim,int *tipo);
int  intro_botao_visivel(double *fim,int *tipo);
void intro_botao_esconder(double agora);
// #329/#331: should the segment (type, end) be skipped on its own? Opening/summary: setting on and a
// known end. Credits: its own setting, an EXPLICIT end from the marker and at least 5 s before the end
// of the media `dur` (credits running to the very end are left to the next episode, never a seek past the end).
int  intro_auto_pular(int tipo,double fim,double dur,int pularAbertura,int pularResumo,int pularCreditos);
// Same active segment; credits require explicit limits from the current answer.
int  intro_auto_ativo(double pos,double *fim,int *tipo);
// Skipped this segment on its own in this playback? (once only; going back does not repeat it). Reset on each request.
int  intro_auto_ja(int tipo,double fim);
void intro_auto_marcar(int tipo,double fim);
// A manual step back also protects credits whose marker has not arrived yet.
void intro_auto_recuar(double de,double para);
int  intro_extrair(const char *json,IntroTrecho *saida,int max);
// Copia ate `max` trechos conhecidos; devolve quantos.
int  intro_trechos(IntroTrecho *saida,int max);
// Copies only credits with explicit, numeric start/end verified in the current answer. Without an
// end, neighbors, chapters and estimates do not come in.
int  intro_creditos_limitados(IntroTrecho *saida,int max);
#ifdef NV_SHOT_HOOKS
void intro_shot_definir(const IntroTrecho *v,int n);   // capturas: trechos fixos
#endif
#endif
