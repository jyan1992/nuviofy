// Choosing the playback source.
//
// Two things live here: the RULE for which stream to play when nobody chooses, and the SHEET
// that lists the sources when the user wants to choose by hand.
//
// The rule comes from the owner, and the order matters: MP4 in 4K with Dolby Vision first; if
// there is none, the first in the list. "Automatico" must never stall for lack of the preferred
// one: an app that opens the list of sources every time the best format is missing hands the
// user work that belongs to the machine.
//
// The real list of the addons. An empty answer stays empty, with no example sources.
#ifndef NV_STREAMS_H
#define NV_STREAMS_H
#include <SDL2/SDL.h>
#include <stdint.h>
#include "streamfit.h"
#include "mediaurl.h"
#include "fontefalha.h"
#include "fontefiltro.h"

// A lista cresce conforme a resposta dos addons; a UI virtualiza as linhas.

typedef struct Stream {
  char rotulo[192];     // Nome curto da fonte
  char provedor[96];
  // Real origin of the addon instance, without URL/token or inference from the name.
  char addonChave[FONTEFALHA_CHAVE];
  int addonOrdem;
  // 0 = addon URL; native service + 1 when resolved by the failover.
  int debridServico;
  int urlP2P; // provenance of the manual resolution; it is not a debrid service
  // 1024, not 512. MEASURED: the AIOStreams playback links are 525 to 547 characters long (two signed
  // segments), and at 512 ALL of them were cut silently. The server then answered with a 120 s warning
  // MP4 that PLAYS NORMALLY: the app seemed to work and showed the error card. There is no error to
  // detect on that path, only the size of the field.
  // Complete signed URL; storage follows the lifetime of each list/value copy.
  char url[NV_MEDIA_URL_MAX];
  int  altura;          // 2160, 1080, 720...
  int  dolbyVision;
  int  dolbyAtmos;
  // AV1: only consulted by the VIDAA scoring table (streams.c, pontos()): the Hisense does not decode
  // AV1 (neither in hardware nor in its browser software). Detected straight from the stream text in
  // stream_parse.c, the SAME way as dolbyVision/mp4 just below (not from badges_detectar).
  int  av1;
  uint64_t badges;     // classified once, never regex at draw time
  int  mp4;             // 1 = MP4 progressivo; 0 = HLS ou outro
  long tamanhoMB;       // 0 quando desconhecido
  // Per-file bytes declared by behaviorHints.videoSize, without rounding or
  // text/season-pack heuristics. 0 = no trustworthy exact-size provenance.
  // https://github.com/Stremio/stremio-addon-sdk/blob/master/docs/api/responses/stream.md
  uint64_t tamanhoBytes;
  // Languages declared by the addon for THIS source. Limited CSV, without inferring tracks from the
  // file name or probing the video; empty = not informed. Subtitles attached by the addon also count,
  // without claiming they are embedded.
  char audioIdiomas[512];
  char legendaIdiomas[512];
  // Canonical metadata for the shared exclusions. Independent of the imported badges and of the exact
  // size required by StreamFit.
  FonteFiltroDados filtro;
  int filtroLido;       // 1 = classificado pelo parser; 0 = origem sintetica
  char descricao[2048];
  char arquivo[512];
  // WHAT THE ADDON DECLARES AS "the same source" across episodes: behaviorHints.bingeGroup, the
  // Stremio convention. Whoever sends the field resolves the matching between episodes WITHOUT any
  // heuristic: it is the addon itself saying "this stream is the same as that one". Empty is normal:
  // many addons do not send it, and fontepref.c falls back to the audio signature when it is missing.
  //
  // 128 is headroom above what the convention produces ("torrentio|1080p",
  // "mediafusion|<service>|<quality>"): they are grouping labels, not free text. Cut the same way on
  // both sides it still matches, for the same reason as FONTEPREF_TRILHA.
  char bingeGroup[128];
  // behaviorHints.videoHash (OpenSubtitles hash) when the source addon sends it; it goes to the subtitle
  // search as an extra of Stremio (#201).
  char videoHash[24];
  // Stream WITHOUT url, only with the torrent hash (Torrentio/Comet without debrid in the URL). It only
  // enters the list when debrid_ativo(); the url is filled in at verification, by debrid_resolver.
  char infoHash[48];
  int  fileIdx;         // -1 when the addon did not say
  // How many are seeding the torrent, read from the addon's text ("👤 12" on Torrentio). It only counts
  // with temSemeadores: zero read and zero unknown are different things, and "0 seeds" is exactly the
  // warning that matters.
  int  semeadores, temSemeadores;
  // "sources" of the stream (Stremio): trackers and DHT nodes of the torrent, ONE entry per line
  // ("tracker:udp://...", "dht:<hash>"). It only serves the experimental P2P (p2p.c), which passes them
  // to the streaming server. 640 covers a dozen trackers; the excess is cut at a whole entry.
  char fontes[640];
  // HEADERS THE ADDON REQUIRES, from behaviorHints.proxyHeaders.request, one "Name: value" line per
  // header (the same format rede.h accepts).
  //
  // It is not decoration: measured on 17/09 against the addon from report #, the CDN answers 403
  // without Referer/Origin/User-Agent and 200 with them. Until now the parser entered behaviorHints only
  // to pick up the bingeGroup and threw the rest away, so EVERY addon that depends on Referer was broken
  // on both targets.
  //
  // 512 covers the three headers of the convention with room to spare; an addon that asks for more loses
  // the excess instead of overflowing.
  char cabecalhos[512];
  // THE ADDON SAYS THE SOURCE IS NOT CACHED ON THE DEBRID (the TorBox "P2P"): the "⏳" of AIOStreams,
  // "[TB download]"/"[RD download]" of Torrentio, "⬇" or "uncached" in the name/description. Opening the
  // link makes the service DOWNLOAD, and what plays before it finishes is a warning clip of ~8 s (log
  // lines 1136, 2191, 2501). It also takes the negative answer from the debrid query already made. The
  // sheet puts these at the end and the automatic mode excludes them; the manual choice warns that it is
  // downloading. It excludes nothing: when picked by hand, it plays as in 1.3.5.
  int  foraCache;
  // Ready on the debrid: a positive declaration by the addon or a native resolution that already
  // confirmed availability. Zero can also be UNKNOWN; do not infer cache from a direct URL, the
  // provider's name or the absence of foraCache. It only serves the sheet's indicator/filter, not the
  // playback policy.
  int  emCache;
  // isCached:false can also come with a direct URL that is still playable. The negative is visual: it
  // does not change the operational eligibility of foraCache. A native query that confirms availability
  // clears this earlier declaration.
  int  cacheNegado;
  // A ready native response is more recent than the addon's old negative. It only updates the display;
  // it does not clear foraCache or change the attempts.
  int  cacheNativo;
  // THE PROBE SAW THE URL ANSWER WITH A PAGE (HTML/JSON/text) and not video (2.0.2, naovideo.h): a warning
  // line from the addon. The sheet shows it greyed out ("Nao e video") and the automatic mode skips it.
  // Marked at verification, never in the parser.
  int  naoVideo;
  int  tsContinuo;     // Confirmed by the bounded live-source probe.
  int  notWebReady;     // behaviorHints: without a direct URL, offer only with P2P on
  // ACTIVE BADGE PACK (selospacote.h): the filters that matched this source, computed ONCE (when the list
  // arrives, or when the pack changes; `selosPacoteVer` != selospacote_versao() means recompute), never at
  // draw time. 16 = SELOS_MAX_CASADOS.
  unsigned short selosPacote[16];
  unsigned char  nSelosPacote;
  unsigned       selosPacoteVer;
  // THE TORRENT HASH of a source that ALREADY COMES WITH a url (AIOStreams/MediaFusion with debrid):
  // `infoHash` above is left empty for them on purpose (it is what makes the local debrid resolve). Only
  // the source's file list (partes.h) reads this: it is one of the three ways to find the item on TorBox.
  char hashTorrent[48];
} Stream;

// Parser without network: the caller frees *saida. Returns -1 if the allocation fails.
int stream_extrair(const char *json, const char *provedor, Stream **saida);
// Languages declared for display, without a label. 0 = none informed.
int stream_faixas_texto(const Stream *fonte, int legendas, char *saida, unsigned tam);
void stream_filtro_dados(const Stream *fonte, FonteFiltroDados *saida);
// Capture the requested resource type before publishing its sources. Filters
// apply only to movie/series; this scope survives resolution and failover.
void stream_filtro_tipo(const char *tipo);
void stream_filtro_atualizar(void);
int stream_filtro_permite(const Stream *fonte);
int stream_filtro_bloqueou(void);
void stream_definir_atual(int indice);
int stream_atual(void);
int stream_kbps(const Stream *s);
int stream_kbps_atual(void);   // declared kbps of stream_atual() (0 = unknown)
void stream_folha_contexto(const char *texto);
// The name of the list's content (the film's or series' title), for each line's title in "Do Nuvio"
// mode ("Silo  Temporada 2 Episodio 5"). Call before stream_folha_abrir; empty falls back to the addon's name.
void stream_folha_nome(const char *nome);
// Index in the catalogue of the sheet's content (-1: channel or none), for the title logo in place of
// the name (Settings > Sources text > Title logo).
void stream_folha_item(int indice);
// Sheet of a LIVE CHANNEL: the resolution and codec come from the name (UHD/FHD/HD/SD, H.265...) and go
// into the grouping and the badges. It also sets the search context BEFORE the selection: channels ignore
// film/episode filters and rules. Every new search must reset the value, including when going back to VOD.
void stream_folha_canal(int sim);
void stream_canal_enriquecer(Stream *s);
int stream_folha_recarregar(void);
// Abertura animada da folha (0..1): o player apaga o OSD por baixo dela.
float stream_folha_anim(void);

// Replaces the list of the current title. Call when the addons answer.
void stream_definir_lista(const Stream *lista, int n);
// Reused list: keeps the age of the addons' original answer. The metadata cache cannot give a new
// validity to an old signed link.
void stream_definir_lista_idade(const Stream *lista, int n, Uint32 idade);
// Casa (2026-12-18): the same, but keeping every item at its index (no duplicate removal). For a
// prepared snapshot whose indices the caller already holds (app.c, next episode).
void stream_definir_lista_idade_exata(const Stream *lista, int n, Uint32 idade);
// APPENDS the sources of ONE addon to the current list, without replacing it (#221): the public search
// adds each addon that answers. The indices of those already there do NOT change (the verification in
// progress, the playing source, the preferred and the excluded ones keep applying); the DISPLAY ORDER is
// by `ordemAddon` (the addon's index in the installed list) and, within it, the order the addon sent:
// the same as the whole list before. With the sheet open, the focus stays on the same card and the
// scroll compensates for the rows that came in above it.
void stream_lista_acrescentar(const Stream *lista, int n, int ordemAddon);
// In the worker, before publishing: it may load the package's P2P engine.
void stream_preparar_dica_p2p(const Stream *lista, int n);
// The addon (ordemAddon) of each source, as it came in; 0 across the whole list.
int  stream_ordem_addon(int i);
// Can the automatic choice already leave with the partial list? See fonteauto_pode_decidir. `preferida`
// is the index of the one remembered in this list (-1). `instantaneo` (#202): "Espera pelos add-ons" =
// Instantaneo.
int  stream_auto_pode_decidir(int preferida, int prefPendente, int prazoPassou, int instantaneo);
// 1 = the add-on `nome` is inside "Fontes do auto-play" (fonteregra).
int  stream_addon_no_escopo(const char *nome);
// AUTO-PLAY RULES (#202, fonteregra.h): the group of source i (-1 = outside, 0..3 = order) and whether
// the last choice failed only because of them.
int  stream_grupo_regra(int i);
int  stream_regra_bloqueou(void);
// Candidates the automatic mode can still try in this list (not excluded).
int  stream_n_candidatas(void);

// WHO OWNS THE LIST IN MEMORY, issue #101.
//
// Up to 1.3.12 the list here was global AND ANONYMOUS: a vector of sources with no record of the episode
// it was requested for. Whoever used it (the automatic choice in app.c and the sources sheet) could only
// trust that whoever changed episode also sent the search again. ONE path that did not send it was enough
// for E6 to play E5's source, with no error in the log, because there is no error: the list was there,
// valid, for the wrong episode.
//
// The target is the same id that goes to the addons ("tt1234567:temporada:episodio", or the channel's id).
// stream_definir_alvo stamps the NEXT request; the list that arrives inherits the stamp, because whoever
// publishes (addons.c) does not know the target the app is on: it knows its own, which may already be obsolete.
//
// stream_lista_do_alvo also returns 0 when the list is empty or unstamped: in doubt, the answer is "not
// yours", and the cost of erring on this side is one extra search.
void stream_definir_alvo(const char *id);
// Casa (2026-12-18): names of a title (localized, original, aliases) for the exact-word title check
// (fontetitulo.h). `id` may carry season and episode; only the part before ':' counts. A few titles
// are kept at once, so the player's title and the page being browsed do not erase each other.
void stream_titulos_acrescentar(const char *id, const char *titulo);
int  stream_lista_do_alvo(const char *id);
// Discards the list because it is from another target. `porque` only goes into the log.
void stream_invalidar(const char *porque);
struct AddonsConsulta;
// Availability means an offered video source, excluding known warning URLs.
int stream_fonte_disponivel(const Stream *fonte);
int stream_filme_consultar(const struct AddonsConsulta *consulta, const char *id,
                           int (*cancelado)(void *), void *ctx);
// -1 = no completed list owned by this movie, otherwise playable count (including zero).
int stream_filme_fontes(const char *id);
int  stream_n(void);
const Stream *stream_item(int i);
// Badge row of the active pack (see selospacote.h) outside the sheet, like the "Abrindo fonte" card of
// the player: default in grey `tom`, coloured in parts. `stream_selos_ha` says whether there is anything
// to draw (the resolution counts); 0 width = nothing, and the caller uses the badges.h mask.
int   stream_selos_ha(const Stream *s);
float stream_selos_fileira(const Stream *s, float x, float y, float maxW, float h, float tom, float a);
// The same row for what is PLAYING (the player's OSD): the active pack matched against `texto`, the
// formats measured by the pipeline ("4K Dolby Vision Dolby Atmos"). `medir` = width only. 0 = the pack
// matched nothing.
float stream_selos_medidos(const char *texto, float x, float y, float maxW, float h, float tom,
                           float a, int medir);

// Index of the stream the automatic mode chooses, or -1 if the list is empty.
int  stream_automatico(void);
// The candidate the automatic mode would use if `atual` fails (and is not excluded) exists and is NOT
// worse than it: same resolution or higher, Dolby Vision equal or better. 0 = there is no next one, or
// the next would lower the quality (#202).
int  stream_proxima_sem_perda(int atual);
// First VOD not tried in the addon's order, including before the current one. It skips the current one
// and the ones already failed; the read is protected against a list swap.
int  stream_proxima_vod(int atual);
// Checks the next of the addon's order outside the drawing thread; -1 if it has ended. It also returns
// how many candidates used up the budget (if not NULL).
int  stream_verificar_proxima_vod(int atual, int tentativas, int *conferidas);
// Policy per playback; only the worker changes its copy of the session. Never writes URL/exclusions to
// the list before the consumer validates the generations.
int stream_falha_tem_proxima(const FonteFalhaSessao *sessao, unsigned lista);
int stream_falha_verificar(FonteFalhaSessao *sessao, unsigned lista, int escolhida,
                           int (*cancelado)(void *), void *ctx,
                           int *indice, int *servico, char *url, unsigned tam);
int stream_falha_aplicar(int indice, unsigned lista, int servico, const char *url);
int stream_falha_aplicar_sessao(int indice, unsigned lista, int servico, const char *url, uint64_t sessao);
// Renews only the route already chosen, without reserving another attempt in the policy. The consumer
// accepts and publishes the URL after validating the target.
// Fresh, independent addon query for the same VOD file; never replaces the list.
struct AddonsConsulta;
int stream_vod_renovar(const struct AddonsConsulta *consulta, const char *id, const char *tipo,
                       int indice, unsigned lista, int (*cancelado)(void *), void *ctx,
                       Stream *saida);
int stream_vod_renovada_aplicar(int indice, unsigned lista, const Stream *fonte, uint64_t sessao);
int stream_falha_renovar(int indice, unsigned lista, int servico,
                         int (*cancelado)(void *), void *ctx, char *url, unsigned tam);
void stream_falha_identidade(const Stream *fonte, char *dst, unsigned tam);
// List of another episode: build it in the UI, where the preferences are stable. The snapshot owns its
// list/queue/credentials/policy and never installs the list nor changes the exclusions of the current playback.
typedef struct StreamPreparo StreamPreparo;
StreamPreparo *stream_preparo_criar(const Stream *fontes, int n, int preferida);
// Uses only the runtime proven for this target for StreamFit; never inherits the duration of the playback
// in progress. Without a target, the duration is unknown.
StreamPreparo *stream_preparo_criar_alvo(const Stream *fontes, int n, int preferida, const char *alvo);
void stream_preparo_definir_episodio(StreamPreparo *preparo, int temporada, int episodio);
// Marca interna de preferencias/credenciais; nunca publicar em diagnosticos.
uint64_t stream_preparo_config_atual(void);
int stream_preparo_contexto_atual(const StreamPreparo *preparo);
// BLOCKS on the worker. 1 = source ready, 0 = exhausted, -1 = cancelled. `politica` receives ownership of
// the session (NULL without failover); its indices belong to stream_preparo_lista. Source/index only come
// out when it is served.
int stream_preparo_resolver(StreamPreparo *preparo, int (*cancelado)(void *), void *ctx,
                            Stream *fonte, int *indice, FonteFalhaSessao **politica);
int stream_preparo_renovar(StreamPreparo *preparo, int indice, int (*cancelado)(void *),
                           void *ctx, Stream *fonte);
// Returns to the snapshot the same policy already spent after a native failure. The next resolver goes on
// with pairs/URLs/limits without restarting the choice.
int stream_preparo_continuar(StreamPreparo *preparo, FonteFalhaSessao **politica);
FonteFalhaSessao *stream_preparo_tomar_politica(StreamPreparo *preparo);
const Stream *stream_preparo_lista(const StreamPreparo *preparo, int *n);
Stream *stream_preparo_tomar_lista(StreamPreparo *preparo, int *n);
void stream_preparo_liberar(StreamPreparo *preparo);
// Source `i` can be followed by the AUTOMATIC mode's memory (fontepref): not excluded, not an addon warning,
// not blocked by the owner's rules and, on LG, never a non-MP4 in place of the MP4 of the same resolution.
// Resolution does not count (owner, 16/10: the source that has already played decides; a "4K" made by AI
// does not take it away); at the same resolution, a release with clearly greater evidence still wins
// (Code Geass). The manual one does not go through here.
int  stream_grupo_sem_perda(int i, int forte);
// Casa (05/12/2026): the source carries an HDR or Dolby Vision mark.
int  stream_e_hdr(const Stream *s);
// The same without the auto-play rules (#202): live channel.
int  stream_automatico_canal(void);
// Excludes a candidate that was already delivered to the player and got stuck in the pipeline. The exclusion
// only holds for the current list; a new answer clears the memory. 1 = source `indice` exists and has not yet
// been discarded by the automatic mode in this list.
int  stream_automatico_disponivel(int indice);
// The player could not open the source; VOD only, not channels nor a simple probe.
void stream_vod_falhou(int indice);
void stream_vod_tocou(int indice);
long stream_vod_falhou_ha(int indice);
int  stream_automatico_excluir(int indice);
// A warning clip ends this provider's attempts for the current list.
int  stream_automatico_excluir_aviso(int indice);
// Also excludes the SIBLINGS of the candidate (same addon and same label), but only when another candidate is
// left: when the player did not connect to one, the others usually fail the same way.
int  stream_automatico_excluir_irmas(int indice);

// THE REMEMBERED SOURCE OF THIS TITLE, when it exists in this list. Whoever decides which one it is (provider +
// audio track) is fontepref.c; here it is an index that stream_primeira_boa puts AT THE FRONT of the verification
// queue, and that the sheet marks on screen. -1 turns it off.
//
// It does not replace stream_automatico(): the preferred one is a CANDIDATE, verified like the others. If it
// disappeared from the list, or its link does not resolve, the scoring takes over without anyone having to choose anything.
//
// A new list zeroes this (stream_definir_lista): the index of yesterday's list points to another source today.
void stream_preferir(int indice);
void stream_preferir_auto(int indice);   // Casa (2026-12-18): automatic memory, language first (streams.c)
int  stream_preferida(void);

// How many ms ago the list arrived. The playback links of the debrid services are SIGNED AND EXPIRE: using a link
// from minutes ago makes the server redirect to a warning video ("This playback link couldn't be verified", 120s,
// 720p) that PLAYS NORMALLY, that is, a failure that looks like success. Renewing before playing is what avoids this.
Uint32 stream_idade_ms(void);

// Goes through the sources in the rule's order and returns the first whose link resolves to REAL content, testing
// up to `tentativas`. -1 if none works. BLOCKS: call it from its own thread.
//
// IN SERIES, ONE URL AT A TIME, and it stops at the first that works (issue #130): each candidate checked with debrid
// becomes a file in the person's account. With "Fonte automatica" set to "Primeira da lista", `tentativas` becomes 1:
// only the source that will play is checked. The ones that fail leave this list's queue (stream_automatico_excluir)
// and are not checked again.
int  stream_primeira_boa(int tentativas);
int stream_primeira_boa_sessao(int tentativas, uint64_t sessao);
// PLAY WHILE CHECKING (fonteantecipa.h): the index of the candidate the player can already open while its check runs,
// and the state (FA_*). -1 = nothing.
int  stream_antecipada(int *estado);
// Up to `max` URLs (256 bytes each; only the host matters) of the first sources the automatic mode would try, to warm
// up so that aquecer.c opens the connection beforehand. Never resolves anything.
int  stream_urls_para_aquecer(char dst[][256], int max);
// Checks a standalone URL, without a list (blocks; call from its own thread).
int  stream_url_serve(const char *url, const char *cabecalhos);
// Hooks for the final address (cdnlink.h): when the verification (or stream_url_serve) resolves a URL that serves,
// this is called with the original and the final address, so the .tpk hands the CDN link to the player without
// asking again. NULL outside the .tpk (tpk.c sets it) and in the tests.
extern void (*stream_cdn_lembrar)(const char *orig, const char *final, const char *cabecalhos, uint64_t sessao);

// 1 when the source's text says "fora de cache" (see Stream.foraCache). Published for the parser and the test;
// the list already comes with the field filled in.
int  stream_texto_fora_de_cache(const char *texto);

// THE SCORE OF THE AUTOMATIC SOURCE (the "Melhor fonte" mode) is the cap of "Qualidade maxima", for whoever needs
// to sort a list that is NOT the one of the open title: the diagnostic speed test first measures the source the
// automatic mode would choose, with the same rule, without copying it.
long stream_pontos(const Stream *s);
// The source is MP4: s->mp4 (the addon said so), ".mp4" in the URL or ".mp4" in the label. ONE answer for the card
// (MP4/MKV) and for the announcement to the video (video_definir_mp4), which decides whether the Dolby Vision
// screen/probe in MKV comes in.
int  stream_e_mp4(const Stream *s);
// R9b: what the screen shows (1/0; -1 = unknown, the default, does not penalise).
void stream_definir_tela(int hdr, int dv);
// Casa (2026-12-18): what the screen said about Dolby Vision: 1 yes, 0 no, -1 unknown.
int stream_tela_dv(void);
// Android: -1 unknown, 0 no 3840x2160 decoder, 1 supported. Does not filter the manual sheet.
void stream_definir_decoder4k(int hevc, int avc, int vp9, int av1);
// Media3 error in the automatic mode: do not repeat the size/codec in this list. `renderer` says where the error
// came from: 0 video, 1 audio, 2 unknown. Audio errors (EAC3/AC4 unsupported) do not block video codecs.
void stream_automatico_erro_decoder(int indice, int codigo, int renderer);
int  stream_cabe_no_teto(const Stream *s);

// TORRENT WITHOUT URL CHOSEN BY HAND ON THE SHEET. The manual choice called player_definir_fonte(s->url) with the url
// EMPTY, and player_definir_fonte silently returns with an empty url: the player stayed "loading" forever. Only the
// automatic mode went through debrid_resolver (log lines 1739, 2325: "fonte escolhida: Torrentio 1080p" and no
// "[video] URL" line after it).
//
// BLOCKS (debrid network): call it from its own thread. It resolves with debrid_resolver_escolhido, which MAY ask the
// service to download a torrent that is not cached, because the person chose it. `geracao` is that of
// stream_lista_geracao() at the moment of choice: a list swapped in the middle returns -1 without writing anything.
//   1  -> `url` ready (and written to the line, for next time)
//   2  -> DEBRID_BAIXANDO: `servico` and `pct` say who is downloading and how much is left
//   0  -> did not work; -1 -> list swapped
//   3  -> STREAM_P2P_FALHOU: the debrid did not resolve (or there is none) and the experimental P2P server (p2p.h)
//         did not either; the reason is in p2p_ultimo_erro()
#define STREAM_P2P_FALHOU 3
unsigned stream_lista_geracao(void);
// How many torrents WITHOUT url (infoHash only) there are in the list: those that only the P2P or the debrid can
// play. Serves so the "no source works" card can say that P2P is available.
int  stream_qtd_torrents(void);
// Torrents discarded (no debrid nor P2P) that this package's P2P would play if enabled; 0 with debrid, P2P on, or
// no P2P in the package (#486).
int  stream_torrents_para_p2p(void);
int  stream_resolver_escolhida(int i, unsigned geracao, char *url, unsigned nu,
                               char *servico, unsigned ns, int *pct);

// LIVE CHANNEL: the first source in the list whose PLAYLIST has a segment, with the candidates checked in parallel.
// It exists because the movie verification (stream_primeira_boa) costs a 10 s rede_url_final per candidate, and
// because delivering the first without checking cost a 12 s watchdog PER DEAD SOURCE: measured at almost two
// minutes on a channel with six dead ones. See the long note at the definition. Returns -1 when none answered with a segment.
int  stream_canal_primeira_viva(int tentativas);

// Class of the source that stream_canal_primeira_viva has just chosen: 1 = ALIVE (playlist with a segment),
// 3 = SILENT (did not answer in time), 0 = none. Serves so the caller gives a shorter deadline to one that has
// already proven to be bad.
int  stream_canal_classe_escolhida(void);

// The next source to try after `atual`, in the queue the probe built (alive, uncertain, silent, dead; ceiling
// before the one above it). -1 = finished. Without a valid queue for the current list, the addon's order (atual + 1).
int  stream_canal_proxima(int atual);
// 1 when source `idx` deserves the full opening deadline: alive, uncertain, or a probe that found no alive one (it
// reported nothing). 0 = silent/dead in a list where others answered, short deadline.
int  stream_canal_prazo_longo(int idx);

// --- sources sheet (the list that rises above the player/detail) ---
void stream_folha_abrir(void);
// Root feeds an actual movie/episode metadata runtime or measured media
// duration for this exact target. Never supply PLR_DUR_PADRAO, a season's
// total runtime or a guessed "45 minutes". 0/unknown clears provenance.
// Thread-safe; a sheet already open keeps its frozen duration/speed data.
// SF_DUR_METADATA and SF_DUR_MEDIA are stored apart; 0 clears only the one
// named, SF_DUR_DESCONHECIDA clears both. Media beats metadata of the target.
void stream_fit_duracao(const char *alvo, double segundos, StreamfitDuracao origem);
// Catalog runtime lookup used when the sheet opens and no pushed value
// exists for the target. Called on the UI thread with the exact target id;
// must answer 0 unless it can prove the runtime belongs to that id.
void stream_fit_fonte_metadados(double (*fonte)(const char *alvo));
// Frozen classification of an existing source while the sheet is open.
// Returns unknown without evidence. For UI, demand is an estimate, not a
// guarantee; the caller can display age, budget and diagnostic origin.
StreamfitClasse stream_fit_folha_estado(int indice, StreamfitResultado *saida);
// REAL network measurement of the host of `s`, now (the "Abrindo fonte" card expanded). 0 = no measurement: l1/l2 empty.
int stream_fit_abrindo(const Stream *s, char *l1, size_t n1, char *l2, size_t n2);
int  stream_folha_aberta(void);
int  stream_folha_fechou_voltar(void);   // Casa (2026-12-18): last close was Back, read once
// SOURCE DETAILS (#355): modal over the sheet with the addon's full text. Opened with Info / YELLOW / I on the focused
// row; while open it swallows the keyboard (Voltar/OK close only it).
int  stream_detalhe_aberto(void);
const char *stream_detalhe_texto(void);          // the description already cleaned (for tests)
int  stream_detalhe_tecla_abre(const SDL_Event *e);
// HOW MANY ROWS THE SHEET SHOWS NOW, issue #132 ("only 1 source listed"). The sheet lists the WHOLE list from
// stream_definir_lista; only the filters the person turns on IN THE SHEET ITSELF (provider, "MP4") remove rows.
// The automatic verification, "Fonte automatica" (Melhor/Primeira da lista), the candidates that failed
// (stream_automatico_excluir) and the out-of-cache source hide NOTHING. tests/fontes_lista.sh guards this; opening
// the sheet writes the count into the log ("[fonte] folha: N de M na lista"), so the next report can say where it fell.
int  stream_folha_n(void);
void stream_folha_evento(const SDL_Event *e);
void stream_folha_atualizar(float dt, Uint32 agora);
void stream_folha_desenhar(Uint32 agora);
// Returns 1 once when the user chose, with the index in *escolhido.
int  stream_folha_escolheu(int *escolhido);

// Captured at dispatch, so a delayed worker cannot adopt another profile's list.
int stream_canal_primeira_viva_sessao(int tentativas, uint64_t sessao);
int stream_verificar_proxima_vod_sessao(int atualIdx, int tentativas, int *conferidas, uint64_t sessao);
#endif
