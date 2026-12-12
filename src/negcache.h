// NEGATIVE network cache, per address (D1 from logs of 22/09 to 05/10: theintrodb
// 404/400 for 130 people, tiffara 400 for 77, cinemeta 404 for 50, themoviedb 404
// for 47: each title opening repeated the request already known to be empty and
// wrote the same error line to the log).
//
// It only applies to a FIXED LIST of metadata APIs (theintrodb, tiffara,
// cinemeta, themoviedb). User addon, Trakt, Supabase and art stay out: a 404
// there can be transient or have another owner (art belongs to tex_cache).
//   - 404/400/410 on one of these APIs: the address is remembered for 24 h, on disk.
//   - timeout/DNS/connection: the HOST backs off (30 s, doubling on each failure
//     in a row, cap 10 min) and the first success resets it. Nothing goes to disk.
// The key never stores the address: only a 64 bit hash (the TMDB URL carries the
// api_key in the query, and it is removed from the key before hashing).
#ifndef NV_NEGCACHE_H
#define NV_NEGCACHE_H

// 1 = nao pedir (o chamador devolve NULL em silencio). `agora` em segundos.
int  negcache_barra(const char *url, long agora);
// Result of a request: `curl` = transport code (0 = it answered), `http` =
// status (0 if there was no response). Call it for every response.
void negcache_nota(const char *url, int curl, int http, long agora);

// Persistence: the app registers dados_ler/dados_gravar_leve at startup (without
// the registration the cache only lasts for the session).
void negcache_disco(char *(*ler)(const char *), int (*gravar)(const char *, const char *));
// Loading is lazy; writing is spaced out (at most one per minute). negcache_gravar forces it.
void negcache_gravar(void);

// Testes.
void negcache_zerar(void);
int  negcache_n(void);
int  negcache_serializar(char *dst, int tam);
void negcache_carregar_texto(const char *texto, long agora);
#endif
