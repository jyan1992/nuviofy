// PAUSE WITH COMMENTS: public Trakt comments for the pause panel, which shows them in
// rotation while the person has the video paused.
//
// One request per key (film or episode) and one network thread at a time. Changing title
// discards what has already arrived; a reply for an old key never appears. With no
// Trakt key, or no network, the list is empty and nothing is said on screen.
#ifndef NV_PAUSACOM_H
#define NV_PAUSACOM_H
#include <stddef.h>

#define PC_MAX   8     // comentarios guardados por chave
#define PC_TEXTO 288   // 280 bytes de texto + "..." + NUL
#define PC_AUTOR 64    // username do Trakt + NUL

// episode <= 0 => film (season 0 + episode > 0 = special). The same key repeated does
// nothing, except to repeat a request that failed: after 30 s, at most 3 network
// requests per key (with no credential it waits the same 30 s, but does not count
// toward the limit). A new key discards the old results and starts a search thread.
void pausacom_pedir(const char *imdb, int temporada, int episodio);

// Comments ready for the current key; 0 while loading, failing or when there are none.
int  pausacom_n(void);

typedef struct {
  char texto[PC_TEXTO];
  char autor[PC_AUTOR];
  int  nota;        // Trakt user_rating 1-10, 0 = no rating
  int  curtidas;    // likes do comentario
  char lingua[4];   // "en", "pt"... ("" = o Trakt nao disse)
} PcComentario;

// 1 quando `i` existe e preenche `*out`; 0 zera `*out`.
int  pausacom_obter(int i, PcComentario *out);

// Interface language ("pt", "en"): the comments written in it come first, as on the title
// page (comentordem.h). Applies to the following requests.
void pausacom_definir_idioma(const char *iso);

void pausacom_limpar(void);

// para teste

// Le o corpo de /comments/likes e devolve quantos comentarios valem (no maximo
// `max` e PC_MAX). Corpo malformado devolve 0.
int pausacom_interpretar(const char *json, PcComentario *out, int max);

// Monotonic clock in ms for the 30 s between attempts. NULL goes back to the real clock.
void pausacom_relogio_teste(long long (*ms)(void));

#endif
