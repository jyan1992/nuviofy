// THE ART THE PERSON CHOSE BY HAND, by title and by profile (#142).
//
// WHY IT EXISTS: the automatic policy (artehero.h) is almost always right, but "almost"
// shows: the default TMDB backdrop with the film's giant name behind our logo, the dark
// photo that kills the vivid Color, the Polish logo that TMDB marked as having no language.
// No rule fixes the taste of whoever is on the sofa: the "Trocar arte" screen of the title
// page (trocaarte.h) lets the person point to the photo and the logo, and this module
// REMEMBERS the choice.
//
// WHAT IT STORES: title id -> url of the background and url of the logo, each optional.
// Empty url = "Automatico" (the usual rule). A title with both empty leaves the table.
//
// THE KEY IS THE TITLE, NOT THE EPISODE: "tt0903747:2:3" becomes "tt0903747". The chosen
// background is valid for the whole series, including the highlight of "Continuar
// assistindo", which is an episode. Anime addon ids ("kitsu:7442:3") are cut at the SECOND
// ':' for the same reason.
//
// ONE FILE PER PROFILE (arte-escolhida-p<N>.txt), like fontepref-p<N>.txt and
// fileirasui-p<N>.txt: the photo the father chose is not the son's. Deleted at logout
// (sync_esquecer_usuario), together with saved items and the remembered source.
//
// COST IN THE FRAME: the home asks by drawn title, several times per frame
// (artehero_url_destaque, the card's logo). An empty table answers on the first line; with
// choices, one FNV hash and one strcmp, never a scan. No SDL and no network: only dados.h,
// so the test compiles on its own.
#ifndef NV_ARTEESCOLHA_H
#define NV_ARTEESCOLHA_H
#include <stddef.h>

// Table ceiling. 160 titles x ~800 bytes = ~128 KB static. The Samsung already hit the
// 256 MiB WASM heap, and nobody chooses art for 160 titles by hand. When full, the new
// choice takes the place of the OLDEST one.
#define ARTEESC_MAX 160
// A url fits comfortably: TMDB ~70, Apple's virtual one with an encoded title ~250.
#define ARTEESC_URL 384

// Reads the current profile's file (once; the queries call it themselves).
void arteesc_iniciar(void);
// Profile switch: drops the table; the new profile's file is read at the next query. Same
// form as fontepref_definir_perfil.
void arteesc_definir_perfil(int perfil);
// Apaga o arquivo de TODOS os perfis e esvazia a tabela (logout).
void arteesc_esquecer(void);

// "tt123:2:4" -> "tt123"; "kitsu:7442:3" -> "kitsu:7442". `dst` is empty when the id does
// not serve as a key.
void arteesc_chave(const char *id, char *dst, size_t n);

// This title's choice, or NULL when it is "Automatico". `id` may come with an episode. The
// pointer is valid until the next write to the table.
const char *arteesc_fundo(const char *id);
const char *arteesc_logo(const char *id);

// Stores the choice and the file. `url` NULL or "" = back to "Automatico". Returns 1 when
// the table changed.
int arteesc_definir_fundo(const char *id, const char *url);
int arteesc_definir_logo(const char *id, const char *url);

int arteesc_n(void);

#endif
