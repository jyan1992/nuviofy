#include "arteurl.h"
// Texture cache with decoding OUTSIDE the drawing thread.
//
// Why a thread: decoding measured on the device costs ~30 ms per image. At 60 fps the whole frame has 16.6 ms: decoding inline would mean losing 2 frames per card that enters the screen. The thread decodes into memory; the drawing thread only does the GL upload (which needs the context and is cheap).
//
// Policy: LRU with an item ceiling. Without a ceiling, walking the whole catalogue blows the app's memory: the TV has a tight budget, and we have already seen the web app at 266 MB.
#ifndef NV_TEX_CACHE_H
#define NV_TEX_CACHE_H
#include "gl_compat.h"

// ARTWORK URL CEILING (#200). 512 silently cut off the poster URL that AIOMetadata builds for PostersPlus: the person's model is ~690 bytes and, with the TMDB and MDBList keys filled in, ~720. The `logo_language=ru` was at byte ~517 and fell outside, and the service, with no language, drew the poster in English (MEASURED: the same URL without the parameter returns the English poster). CatItem.poster uses the same ceiling (catalogo.h).
#define NV_TEX_URL_MAX NV_ARTE_URL_MAX

int  tex_iniciar(int max_itens);

// Folder where the images that come from a URL are kept on disk. Without it, tex_obter with http(s) simply does not load: the app does not break, it just has no artwork.
void tex_cache_dir(const char *dir);
/* Marks the variant that the decode policy will really request for this
 * layout width (includes scale/quality and the small crop of Metahub). */
void tex_cache_marcar_larg(int grupo, const char *url, float largLayout,
                           int essencial, int emUso);
void tex_encerrar(void);

// Returns the texture if it is already ready; otherwise 0 and queues the decode.
// Never blocks the drawing thread.
GLuint tex_obter(const char *caminho);
// Width APIs take current layer coordinates; the cache applies gfx_escala()
// and drawable scale before selecting the download variant and decode cap.
// Same thing, with a ceiling of 1920: for artwork that fills the whole screen (home hero,
// detail backdrop, player artwork). With the common ceiling of 960 these
// three were decoded at half the resolution and enlarged on screen.
GLuint tex_obter_hero(const char *caminho);
// Stage backgrounds: fixed 1280px ceiling, independent of quality/buffer scale.
GLuint tex_obter_palco(const char *caminho);
// Same, without jumping the queue (carousel neighbour; see tex_cache.c).
GLuint tex_obter_hero_quente(const char *caminho);

// Scale between the BUFFER pixel and the layout pixel (1 on the TV, 2 on a retina Mac). Set once at startup, together with the one for the text.
void tex_escala(float e);

// IMAGE QUALITY: 0 low, 1 default, 2 high. It comes from the Settings screen.
//
// It changes the DECODING CEILING of each request (how many source pixels the artwork
// loads for the same drawing) and the ceiling of full-screen artwork. It applies to
// what enters from now on; what is already decoded stays as it is.
void tex_qualidade(int nivel);
// Reduces a surface by area average to lw x lh, in ABGR8888. Published for
// tests/reduzir.c; the decode uses the same function.
struct SDL_Surface *tex_reduzir(struct SDL_Surface *src, int lw, int lh);
// Mipmap pyramid on the CPU (Android; NUVIO_TEX_MIP=cpu|gpu): levels 1..n
// chained in base->userdata, down to 1x1. Returns how many levels it created (0 on
// failure, with nothing left hanging). Published for tests/mipcpu.c.
int tex_piramide_cpu(struct SDL_Surface *base);
// Libera a base E os niveis encadeados.
void tex_piramide_liberar(struct SDL_Surface *base);

// Like tex_obter, but saying WHAT WIDTH the artwork is going to be drawn at, in
// layout pixels. The decoding ceiling comes from there, instead of the single default of
// 640, which was sized by the largest card artwork and charged the same price for
// a 212 poster. See the note in tex_cache.c: it is the difference between fitting ~40
// textures in the budget and fitting ~230.
//
// Prefer this to tex_obter for any list artwork: that is where the cache overflows.
GLuint tex_obter_larg(const char *caminho, float largLayout);
// Publishes on demand the palette already extracted, including from opaque portraits.
// Call it every frame while the decode has not finished; it does not request a new decode.
void tex_publicar_paleta(const char *caminho);
// Sixteen-by-sixteen spatial RGBA averages computed during the existing decode.
int tex_cores(const char *caminho, unsigned char out[16*16*4]);
// Delivers the smaller texture that already exists while the larger one is reprocessed.
GLuint tex_obter_larg_qualquer(const char *caminho, float largLayout);
// For TITLE LOGOS: same as the two above, but the request jumps the network and
// decode queues (up to the front of the full-screen background). See tex_cache.c.
GLuint tex_obter_logo_larg(const char *caminho, float largLayout);
GLuint tex_obter_logo_larg_qualquer(const char *caminho, float largLayout);

// Like tex_obter_larg, for artwork THAT ONLY MATTERS FOR AN INSTANT: the frame of an
// animated sequence, which the screen shows for 67 ms and then replaces. The cache drops it
// as soon as it leaves the screen, before any poster: otherwise ninety frames later it would sweep
// from the cache the rows the person is still going to review. See the
// note in despejar(), tex_cache.c.
GLuint tex_obter_passageira(const char *caminho, float largLayout);

// Path of the LOCAL FILE of a URL, or NULL while it has not arrived. A path that is already
// local comes back as it was. Never blocks: when the file is not yet in the disk cache, it
// requests the download through the SAME network queue as the images and returns NULL. Calling
// again on the next frame is the expected behaviour.
//
// It exists for the collections' focus GIF (#29): gif_textura() needs the
// FILE to build the blob that the <img> animates, not a texture. tex_obter
// does not serve, because it returns ONE decoded frame and no path back.
//
// Returns a pointer to a STATIC buffer: use it before the next call, and only from
// the drawing thread.
const char *tex_arquivo(const char *url);

// The FIRST 4 BYTES of what the network delivered for `caminho` (1), or 0 when
// the item does not exist or has not downloaded yet. It requests nothing. It exists for the
// collection poster (#141): to decide whether the COVER is an animated GIF and to say in the log in
// what format a "GIF" arrived. On Tizen only GIF becomes a file; the rest lives in
// the item's memory and disappears on decode, and this is the only witness left.
int tex_magica(const char *caminho, unsigned char magica[4]);

// Ratio (w/h) of the texture already loaded; 0 if it is not ready yet.
// Needed for the shader's "cover": without it the artwork gets stretched.
float tex_aspecto(const char *caminho);
// Width of the SOURCE IMAGE (the file, before reducing), 0 if unknown or not yet
// decoded. It is used to refuse an artwork that is too small for the place (400 px episode still
// stretched in the highlight, #85).
int   tex_largura_fonte(const char *caminho);

// HAS THIS ARTWORK ALREADY FAILED? 1 when the cache tried and could not (404, empty
// body, a format that no reader accepts).
//
// It exists for whoever has ONE FALLBACK and needs to decide between waiting and switching: the
// episode still does not exist for every series, and the highlight has to fall back to the
// title's artwork instead of staying grey. Without this, "still loading" and "will never
// arrive" are the same 0 returned by tex_obter_*.
int tex_falhou(const char *caminho);

// 1 when the artwork is a DARK AND ACHROMATIC mark, which is the case of the black logo, and so it must be drawn tinted (GFX_MARCA) instead of in its own colours.
//
// It exists because of the TITLE LOGO. TMDB serves the same mark in a light and a dark version and
// does NOT say which is which: there is no field for it, and the ranking of the web app itself
// orders only by language and score. When the dark one is picked, it vanishes on the dark backdrop.
//
// THERE ARE TWO CONDITIONS, and the second matters as much as the first: dark enough (luminance) AND with no colour of its own (chroma). Luminance alone would also tint white a dark-red brand logo, which is deliberate colour and not the wrong variant: it would swap one defect for another. Both are measured once,
// on the decode thread, sampling 1/16 of the opaque pixels.
//
// Returns 0 while the texture has not loaded: not tinting is the safe default.
int  tex_marca_escura(const char *caminho);

// Is the logo ONE TONE (a single-colour mark, with nothing inside)? 1 yes, 0 no
// (several tones: light tile with the dark mark, colour logo with
// detail), -1 while it has not loaded. Only the single-tone one can be tinted by
// the alpha shape (GFX_MARCA) without turning into a flat block.
#define NV_LOGO_TOM_UNICO_DESVIO 28
#define NV_LOGO_DOIS_TONS_DESVIO 62   // above this the dark logo carries its own light parts
int  tex_logo_tom_unico(const char *caminho);

// Stable identifier derived from the path, used only in the trace of a
// session. It neither prints nor stores the original URL.
unsigned long tex_hash_public(const char *caminho);

// THE BACKGROUND COLOUR of the artwork: the average of the edge, when the edge is opaque (logo with
// its own background, like the grey square of Disney+). Returns 1 with the colour; 2
// when the edge is transparent (cut-out logo: there is no background, whoever draws
// uses its own tile); 0 while the texture has not loaded. So the guide can
// paint the focused card with the colour behind the channel logo.
int  tex_cor_fundo(const char *caminho, float *r, float *g, float *b);
// Average luminance of the opaque pixels, 0..255; -1 while it has not loaded. It is the
// same measure as tex_marca_escura, exposed raw: the guide uses it to choose a
// DARK tile under a light logo (the white Paramount+ vanished on light).
int  tex_luminancia(const char *caminho);
// 1 if the loaded texture has alpha 255 on EVERY pixel (checked on the decode);
// 0 if it has transparency, has not loaded, or it is not known.
int  tex_opaca(const char *caminho);

// Call once per frame, on the drawing thread: uploads to the GPU what the
// decode thread has finished. Returns how many it uploaded.
int tex_bombear(int max_por_quadro);
#define NV_CACHE_RESIDENCY 1
// Main thread: refresh cached row membership before new requests. No fetch/decode.
void tex_residencia_inicio(int foco);
int tex_residencia_fileiras(void);
void tex_residencia_marcar(const char *url, int fileira);
// State per screen: waits for two still frames; at most one request per frame.
typedef struct { float scroll; unsigned long quadro; int parados, direcao; } TexLookahead;
int tex_lookahead_parado(TexLookahead *s, float scroll);
// Moving version: returns the sign of the scroll (+1/-1) once per frame
// per caller, to warm up the next card at the edge that comes in.
int tex_lookahead_mover(TexLookahead *s);
int tex_lookahead_pedir(const char *caminho, float largura);
// Casa (2026-12-18): the row's prefetch ahead of the movement: while the row runs it may take cold art's slot (tex_cache.c).
int tex_lookahead_pedir_mov(const char *caminho, float largura);
// Casa (2026-12-18): whole-row prefetch of a short focused row. 1 = requested now, 0 = refused for now (ask again next
// frame), -1 = already in the cache (go on to the next card).
int tex_precarga_fila(const char *caminho, float largura);

// REFUSAL AT THE POINT OF THE REQUEST (item 4 of the plx research). The grid declares once per frame
// whether it is moving (`tex_grade_movendo`), its direction in
// cards per frame (`tex_grade_velocidade`) and marks, around each card,
// whether that artwork is outside the visible window (`tex_pedido_fora`, levels
// 0/1/2/3 described in the .c). The cache refuses, BEFORE queuing network/decode,
// a NEW artwork request that is outside the window: level 2 (off screen) always, level
// 1 (at the edge) only while moving; level 3 (outside, on the side the scroll
// comes in from) is NEVER refused — it becomes a passenger, the first to leave on eviction — and
// artwork already known always passes. Count in `tex_n_recusa` (telemetry/test).
void tex_grade_movendo(int movendo);
void tex_grade_velocidade(float passos);
// The declared direction, as the one who draws it uses it to mark who comes in.
float tex_grade_direcao(void);
void tex_pedido_fora(int nivel);
extern int tex_n_recusa;

// Frame telemetry of the cache: how many searches by path and what they cost.
// acharIndice was LINEAR over 192 slots and each card in the list calls it 2-3 times
// per frame; these numbers say whether that really weighs or not.
// HOW MUCH THE FRAME SPENT UPLOADING PIXELS TO THE GPU, and not just how long the pumping took. A single hero artwork is 1920x1080x4 = 8 MB in one
// glTexImage2D call; knowing that `bomb` cost 90 ms without knowing whether it was ONE
// large texture or thirty small ones leads to different fixes. Reset every frame
// by whoever measures (main.c).
extern int    tex_upl_n;
extern long   tex_upl_bytes;
// Requests that went from the disk cache index straight to decode, without waiting in the
// network queue (discoDireto), and downloads saved by the artwork memory of what does not exist
// (a remembered 404 / host past its deadline).
extern int    tex_disco_direto;
int tex_negativas_poupadas(void);
extern int    tex_n_busca;
// REQUESTS THAT CAME BACK WITHOUT A TEXTURE (artwork still on the way; one that failed for good
// does not count). It only goes up, never resets: whoever draws only once (the still background
// of the Saved panel) compares before and after to know whether the copy came out whole.
extern unsigned tex_n_falta;
extern double tex_ms_busca;
void tex_novo_quadro(void);

// `quentes` is what was drawn in this frame or the previous one: the set
// the screen needs. If it exceeds the budget, the cache has no way to stop evicting, and the
// number says so before any hypothesis.
void tex_estatisticas(int *itens, int *pendentes, long *bytes,
                      int *quentes, long *bytesQuentes);
// TEXTURE evictions since the last reset (whoever measures resets), and how many of them
// took artwork that was on screen. The `despejos=` in the FPS report counts the TEXT
// cache, and for a long time it was read as if it were this one.
extern int tex_despejos;
extern int tex_despejos_quentes;
// The same, accumulated since startup (nobody resets it): for the Settings screen.
extern long tex_despejos_total;
extern long tex_despejos_quentes_total;

// The budget decided at startup (see orcamentoMB in tex_cache.c): MB, the total
// RAM read (0 without /proc), how it was decided (0 = by RAM, 1 = fixed in the
// build, 2 = NUVIO_TEX_MB) and how many slots the cache has.
void tex_orcamento_info(int *mb, long *memTotal, int *fixo, int *slots);
// Threads that take part in the artwork path. The diagnostics show these
// real limits of the build, instead of asking the person to configure threads.
void tex_threads_info(int *usadas, int *disponiveis);
// Ceiling chosen in Settings, in MB, applied live and locked by what the TV's
// RAM supports; 0 goes back to automatic. `fixo` becomes 3 when it is in force.
void tex_definir_orcamento_mb(int mb);
// The highest ceiling, in MB, that this TV's RAM lets Settings request (the same as
// tex_definir_orcamento_mb applies): Settings uses it to show the effective value.
int tex_teto_ram_mb(void);
// System memory pressure warning (Android onTrimMemory, from any thread):
// lowers the ceiling for 30 s and the next frame evicts cold artwork until it fits.
// `tex_pressao_pct` is the table level -> % of the ceiling that remains (100 = no effect).
void tex_pressao_memoria(int nivel);
int  tex_pressao_pct(int nivel);
// Android: an open video drops the ceiling to tex_pressao_play_pct()%% for as long as the
// session lasts (the system trim expires after 30 s; the video does not). 0 closes it.
void tex_pressao_reproducao(int ligada);
int  tex_pressao_play_pct(void);
// webOS/.tpk, every 3 s: MemAvailable in MiB (< 0 = unknown); `player`
// is legacy (the playback floor is switched on in avisarCascaAberto, not here).
void tex_memoria_livre(long livreMb);
// Ceiling at 25% and eviction now, on the drawing thread (without waiting for the frame), and of
// everything the pruning does not see: decoded surface not published, bytes
// downloaded in the queue and FAILED slots. Before reopening the pipeline with the TV out of
// memory (#415).
void tex_aliviar(void);
// The value that "Automatic" means: the profile approved by the diagnostics, or
// the device default with 0. Locked by the RAM ceiling; it does not override
// Settings, NV_TEX_MB_FIXO or NUVIO_TEX_MB.
void tex_definir_orcamento_auto_mb(int mb);
// Automatic default really stored, even under an active manual value.
// It allows undoing an experiment without promoting its candidate later, once the
// person goes back from a manual choice to Automatic.
int tex_orcamento_auto_mb(void);
// PROFILE PARAMETERS THAT CHANGE LIVE, without restarting (see perfiltv.h):
// how many artwork network threads stay active (1..created; the excess waits)
// and the hero decoding ceiling (0 = only the quality rule). The hero ceiling applies
// to whatever is decoded from now on.
void tex_definir_fios_rede(int n);
int  tex_fios_rede(void);
void tex_definir_teto_heroi(int larg);
// Effective (profile and quality together), and only the profile's (0 = no ceiling of its own).
int  tex_teto_heroi(void);
int  tex_teto_heroi_perfil(void);
// Forgets a READY (or failed) artwork so that it is requested again from scratch:
// the diagnostics retest measures the decode with the new profile. Artwork in flight is
// not touched. Returns 1 if it forgot. Only from the drawing thread.
int  tex_esquecer(const char *caminho);
// Occupancy in bytes, one sample per second, from the oldest to the newest.
// Returns how many it wrote (up to `max`, at most 120).
int  tex_historico(long *saida, int max);
long tex_orcamento_bytes(void);

#endif

// How much the DISK cache occupies. On Tizen the "disk" is MEMFS: this is RAM that
// grows for the whole session and does not appear in [mem] or in the texture total.
long tex_cache_disco_bytes(void);
