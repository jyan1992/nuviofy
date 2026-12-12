// Record of a cast PERSON and their filmography.
//
// It is the web app's `openCastDetail` (metaDetailsScreen.js:6165), which opens the
// castDetailScreen with /person/<id>?append_to_response=combined_credits from TMDB. The port
// showed the cast and stopped there: clicking a face led nowhere.
#ifndef NV_PESSOA_H
#define NV_PESSOA_H

#define PES_MAX 24

// Requests the record for `tmdbId`. Does not block. Reuses a completed matching id.
// With `tmdbId` 0, call pessoa_contexto_titulo first: it resolves through TMDB (this title's
// credits, then /search/person by exact name).
void pessoa_pedir(long tmdbId, const char *nomeConhecido, const char *foto);
void pessoa_contexto_titulo(const char *imdb, const char *tipo);

// 1 when there is already something to draw.
int  pessoa_pronta(void);
// Latest request failed; selecting the person again retries it.
int pessoa_falhou(void);
const char *pessoa_nome(void);
const char *pessoa_foto(void);
const char *pessoa_bio(void);
// "Atuacao", "Direcao"... o known_for_department do TMDB, traduzido.
const char *pessoa_area(void);

// Filmography, already sorted by popularity (the same order as the web).
int  pessoa_n_creditos(void);
const char *pessoa_credito_titulo(int i);
const char *pessoa_credito_papel(int i);
const char *pessoa_credito_ano(int i);
const char *pessoa_credito_poster(int i);
// IMDb id of the title, when TMDB gives it; empty when not. Without it there is no way to open
// the title's page, so the card stays as information only.
const char *pessoa_credito_imdb(int i);
// The title's id on TMDB and "movie"/"tv". The combined_credits credit does NOT carry an
// imdb_id; it is through these two that one reaches the id Cinemeta understands.
long pessoa_credito_tmdb(int i);
const char *pessoa_credito_tipo(int i);

#endif
