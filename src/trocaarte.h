// "TROCAR ARTE" (change art): the screen where the person picks the background
// and the logo of a title (#142). Opened by the frame circle in the action row
// of the title page (detail.c, ACAO_ARTE); the choice is kept in arteescolha.h
// and applies to the home highlight, the full screen, the detail and the
// player (artehero.h).
//
// HOW TO USE IT: two tabs, "Fundos" (backgrounds, 16:9 thumbnails) and "Logos".
// The first thumbnail of each tab is "Automatico" (Automatic): the usual rule,
// and picking it erases the choice. Moving through the thumbnails CHANGES THE
// PAGE BACKGROUND LIVE (the page text goes away, the art and the logo stay):
// what you see is the result. OK picks and closes; Voltar (Back) closes
// without changing anything.
//
// WHERE EACH THUMBNAIL COMES FROM, in order:
//   Fundos  Automatico, catalogue (the addon's `background`), metahub by IMDb
//           id, Apple TV key art, fanart.tv (only with the personal key) and
//           the TMDB /images list: no language first, then by rating.
//   Logos   Automatico, catalogue, metahub and the TMDB logos in the interface
//           language, without language and in English (include_image_language).
// Apple and fanart come in as VIRTUAL url (artereserva.h): the query only goes
// out when the thumbnail is requested, on the tex_cache network thread. A
// source that does not have the art (404, no key) disappears from the grid when
// the texture fails. Without a TMDB key its list does not come, and the rest
// shows up the same way.
//
// COST: nothing happens before opening. Once open, a thread asks TMDB (one or
// two trips) and the thumbnails request w300 (artetamanho.h rewrites the size
// on the network thread); the full-screen art of the preview is only requested
// after the focus has stayed ~200 ms on a thumbnail, so that a held arrow does
// not fire a 1920 backdrop at every step.
#ifndef NV_TROCAARTE_H
#define NV_TROCAARTE_H
#include <SDL2/SDL.h>
#include "catalogo.h"

void trocaarte_abrir(const CatItem *item);
void trocaarte_fechar(void);
int  trocaarte_aberto(void);
// 0..1, a mola de entrada/saida: a pagina apaga o texto por ela.
float trocaarte_visivel(void);
void trocaarte_evento(const SDL_Event *e);
void trocaarte_atualizar(float dt);
// `logoPagina` is the logo the page is using (for the backgrounds tab, where
// the logo does not change). Drawn over the art, below nothing else.
void trocaarte_desenhar(const char *logoPagina);

// The BACKGROUND url the page must draw now (the preview already loaded), or
// NULL to follow the normal rule. Only valid with the screen open on the
// Fundos tab.
const char *trocaarte_previa_fundo(void);
// 1 time after an OK that changed the choice: the page drops the art it had
// frozen at opening (arteFixa/logoFixo) and asks again.
int  trocaarte_consumir_mudanca(void);

// --- test ---------------------------------------------------------------
// Puts a thumbnail in the tab (0 backgrounds, 1 logos) without network.
// `rotulo` is copied.
void trocaarte_teste_candidato(int aba, const char *url, const char *rotulo);
// Tab and focus (index in the visible list) directly, as if the D-pad had moved.
void trocaarte_teste_foco(int aba, int pos);
int  trocaarte_n(int aba);
// Publishes an answer from /images as the thread would (order by language).
void trocaarte_teste_tmdb(const char *json, const char *lingua);
// Language of the visible candidate `pos` ("" outside TMDB, "-" without text),
// how many are visible with the current filter, and advances the language
// filter of the tab.
const char *trocaarte_teste_iso(int aba, int pos);
int  trocaarte_teste_visiveis(int aba);
const char *trocaarte_teste_filtro(int aba);
// Tira todo candidato menos o Automatico (e o filtro).
void trocaarte_teste_limpar(void);
// Like trocaarte_teste_candidato, with the TMDB language ("-" = without text).
void trocaarte_teste_candidato_iso(int aba, const char *url, const char *rotulo, const char *iso);

#endif
