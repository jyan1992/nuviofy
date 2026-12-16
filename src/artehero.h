// THE ART THAT FILLS THE SCREEN: which URL to ask for when the drawing is 1920 px.
//
// The catalogue keeps ONE background URL per title, and it comes from what the source sent: Cinemeta gives the metahub backdrop (variable resolution), TMDB gives a path that discovery rewrites to w1280 (1280x720) because that is the right size for a CARD. Drawing w1280 at 1920 enlarges it 1.5x, and that is what is seen as "pixelated art in the highlight": the file is whole, it is just small for the place where it is being used.
//
// This is where the policy lives for which URL to ask for WHEN THE DRAWING IS FULL SCREEN. It is not a cache and downloads nothing: it receives the item and returns the best known URL, in its own static buffer.
//
// WHY NOT FIX IT IN DISCOVERY: the same URL feeds the row card, where 1280 is big enough and `original` (3840) would waste decode time, measured in hundreds of milliseconds. Whoever knows the size of the drawing is whoever draws it.
#ifndef NV_ARTEHERO_H
#define NV_ARTEHERO_H

#include "catalogo.h"
#include <stddef.h>

// Best BACKGROUND URL for a full-screen drawing. Returns NULL when the item has no art at all. The pointer is static: use it before the next call.
// HOW TO KNOW THAT AN ART DOES NOT COME.
//
// The policy prefers the CHEAPEST URL that arrives at 1920, and the cheapest one does not always exist for that title. Without an answer to "did this one fail?", the only way out would be to always ask for the most expensive one, which is what made the highlight download 3840x2160 from TMDB when metahub was already serving 1920 at a quarter of the decode cost.
//
// It receives the function instead of including tex_cache.h on purpose: this way the module stays a URL policy, testable without SDL and without GL. If nobody registers anything, nothing has failed, which is the right result for a test.
void artehero_definir_falhou(int (*falhou)(const char *caminho));

// IMAGE QUALITY: 0 low, 1 default, 2 high (comes from the Settings screen).
// On low, the full-screen art is the URL the catalogue stores, without going up to the large version. That is the difference between downloading 3840 px and downloading 1280.
// On native high, the known medium/small Metahub background goes up to large, keeping the same photo. Cards and the browser keep their previous size.
void artehero_qualidade(int nivel);

const char *artehero_url(const CatItem *item);

// HERO BACKGROUND SOURCE ("Background do hero" setting). The numbers are the INDEX stored in ajustes.txt ("heroFundoLocal N"): order and contract.
#define ARTEHERO_AUTO     0
#define ARTEHERO_CATALOGO 1   // o `background` que o addon/Cinemeta mandou
#define ARTEHERO_METAHUB  2   // images.metahub.space by IMDb id
#define ARTEHERO_TMDB     3   // TMDB backdrop (virtual by id when missing)
#define ARTEHERO_TRAKT    4   // fanart do Trakt (idem)
// 23/09/2026, NO FIM (o indice e o gravado):
#define ARTEHERO_APPLE    5   // Apple TV key art (trailer search)
#define ARTEHERO_FANART   6   // fanart.tv, only with the personal key (Settings)
#define ARTEHERO_ANIME    7   // Kitsu/AniList, only for anime
#define ARTEHERO_N_ESCOLHAS 8 // quantas aparecem em "Background do hero"
// INTERNAL, not in Settings: the OTHER TMDB backdrop (/images, without text, which is not the default). It is what "TMDB" becomes with "Destaque com outra arte" switched on. Measured on 23/09: TMDB's default and Trakt's fanart are often the SAME photo as the metahub background (the Cinemeta card), only re-encoded.
#define ARTEHERO_TMDB_OUTRO 8

// fanart.tv only exists with a key: without one the source returns NULL and the highlight falls to the next source. Called by Settings when the key is read or changed.
void artehero_fanart_disponivel(int sim);

// "Are these two URLs the SAME image?" beyond the path comparison: main registers arte_mesma_imagem (bytes downloaded, artereserva.h). Without a registration only the path counts (the test runs like this).
void artehero_definir_igual(int (*igual)(const char *a, const char *b));
// The real URL of an already resolved virtual one, without network (arte_fonte_resolvida).
void artehero_definir_resolvida(int (*f)(const char *url, char *saida, size_t tam));

// FULL-SCREEN background of the requested source, or NULL when the item cannot have that source (no IMDb id and no URL for it). TMDB/Trakt without a URL on the item return a virtual URL (artereserva.h). `fonte` 0 = artehero_url().
const char *artehero_url_fonte(const CatItem *item, int fonte);

// THE RULE FOR THE CARD AND THE HIGHLIGHT (settings "Background do hero" and "Destaque com outra arte", 22/09):
//
//   Other art OFF (default, the request of 19/09): the flat card, highlight and detail all show THE SAME PHOTO, that of the chosen source, or the catalogue's on Automatic. The highlight asks for the large size of the same photo, the card for its own; at the default quality it is the same file (zero new download).
//
//   Other art ON: the card keeps the CATALOGUE's art; highlight and detail use the chosen source (TMDB becomes the OTHER TMDB backdrop). If it is Automatic, does not exist for the title, has already failed, or is the same photo as the card (same path or same bytes), the first OTHER photo in the order applies: Apple TV, TMDB other, fanart.tv, anime, Trakt, TMDB, IMDb/Metahub, catalogue. With none, the card's.
//
// A portrait poster does not change: the choice is for the BACKGROUND, and the portrait has no counterpart among the background sources. A URL that has already failed (tex_falhou) is never returned when another exists: the drawing does not get stuck on a 404.
const char *artehero_url_card_fonte(const CatItem *item, int fonte, int diferente);
const char *artehero_url_destaque(const CatItem *item, int fonte, int diferente);
// "Fundo do destaque do addon" (Settings, off by default): 1 = in both functions above, the `background` that the addon sent in the catalogue comes before the source and the "other art" (only the manual choice, #142, comes before it). An item with no addon origin, with no background of its own, or with it already failed: the rule above.
void artehero_fundo_addon(int sim);

// The URL the item stores, with no policy: for whoever draws small.
// Compares normalized URLs and downloaded image identity when available.
int artehero_mesma_foto(const char *a, const char *b);
const char *artehero_url_card(const CatItem *item);
// FLAT background from metahub by IMDb id, or NULL (no tt, or already failed). For the flat card that received a PORTRAIT art from the addon (home.c).
const char *artehero_url_metahub_fundo(const CatItem *item);
const char *artehero_url_metahub_poster(const CatItem *item);
// Casa (2026-12-15): the localized cache of discovery (desc_loc_arte), set by main.c. Behind a pointer so the tests that
// build the art and the home without discovery stay as they are. Without it, artehero_loc answers 0 (unknown).
typedef int (*ArteHeroLocFn)(const CatItem *c, char *poster, size_t np, char *titulo,
                             size_t nt, int *semLogo);
void artehero_definir_loc(ArteHeroLocFn f);
int artehero_loc(const CatItem *c, char *poster, size_t np, char *titulo, size_t nt,
                 int *semLogo);
// The real portrait poster when `p` (aspect `aspecto`, 0 = unknown) is a wide image in a portrait card; otherwise `p`.
const char *artehero_poster_vertical(const CatItem *item, const char *p, float aspecto);

// THE STILL OF THE EPISODE IN PROGRESS, at full-screen size, or NULL.
//
// Owner's request: "quando for o episódio, coloca a foto do episódio" ("when it is the episode, put the episode's photo"). A series item in "Continuar assistindo" is an EPISODE, and showing the series' generic art in the highlight wastes the only image that says where the person stopped.
//
// The URL is deterministic and costs no query: metahub answers by id+season+episode and redirects to TMDB. MEASURED on 17/09 with curl on the same series: `.../w780.jpg` arrives at 780x439, `.../w1280.jpg` at 1280x720 and `.../original.jpg` at 1920x1080, which is why the full-screen one asks for `original`.
//
// NOT EVERY EPISODE HAS A STILL: the TV log already showed 404 for some. Whoever draws checks with tex_falhou() and falls back to the title's art; here the URL is only built for whoever has an IMDb id and a known episode.
const char *artehero_url_episodio(const CatItem *item);

// THE TITLE LOGO at the drawing's size. Returns the URL received when it is not from TMDB (metahub and package files pass through unchanged). The `original` that Cinemeta sends is 4127 px wide for a 1000 px drawing; the measurement is in the .c.
const char *artehero_url_logo(const char *logo);
// The same, knowing the width the logo will be drawn at (layout px): chooses the smallest TMDB size that covers the drawing. 0 = as above.
const char *artehero_url_logo_larg(const char *logo, float larg);

// Visual selection of the session: detail/player and Home share the first canonical URL of the same IMDb/type. Another identity never inherits that snapshot. With no logo at opening, the first logo that arrives may fill it.
void artehero_logo_sessao_iniciar(const CatItem *item);
const char *artehero_logo_sessao(const CatItem *item);
// Registers the hero logo that Home is actually drawing. Neighbouring cards do not call this function and therefore do not replace the selection.
const char *artehero_logo_sessao_observar(const CatItem *item);
// Uses the snapshot when it belongs to the item; outside it, keeps the width policy of the card's drawing.
const char *artehero_logo_sessao_larg(const CatItem *item, float larg);

// THE ART CHOSEN BY HAND (#142, arteescolha.h) BEATS THE WHOLE POLICY ABOVE.
//
// Registered by main like the others (definir_falhou, definir_igual): this way this module still does not depend on disk, and its test keeps compiling on its own. Both functions receive the item's id (imdb, with or without episode) and return the chosen URL or NULL (Automatic).
//
// WHERE IT APPLIES: artehero_url and artehero_url_destaque (home highlight, full screen, detail, player, Continuar assistindo; the episode still loses to it, see arte_hero_do_item in home.c) and the session logos (hero, open card, detail, player). THE FLAT CARD DOES NOT CHANGE: the choice is for full screen, and the card keeps the file the row has already downloaded.
//
// A choice that has already failed (tex_falhou) does not hold the screen on a 404: it counts as NULL, the automatic policy comes back, and the choice is not deleted from disk.
void artehero_definir_escolha(const char *(*fundo)(const char *id),
                              const char *(*logo)(const char *id));
// The chosen background for this item at full-screen size, or NULL.
const char *artehero_url_escolhida(const CatItem *item);
// A stored background URL, at full-screen size (TMDB by quality).
const char *artehero_url_escolha_grande(const char *u);
// The chosen logo, already at the artehero_url_logo size, or NULL.
const char *artehero_logo_escolhido(const CatItem *item);
// The choice screen needs to see the AUTOMATIC of a title that already has a choice (the "Automatico" thumbnail): between suspender(1) and suspender(0) the functions above return NULL.
void artehero_escolha_suspender(int sim);
// The key under which this item's choice is stored: the imdb (with episode, which arteescolha cuts) or, without it, "tmdb:m<id>"/"tmdb:t<id>". "" = no key.
void artehero_id_escolha(const CatItem *item, char *dst, size_t n);

// Anime title: anime addon id (kitsu:/mal:/anilist:), or tt with genre Animacao/Anime and country Japan. A single rule, also used by the "Player para anime" setting.
int artehero_eh_anime(const CatItem *item);

#endif
