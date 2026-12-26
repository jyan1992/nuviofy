// Playback progress: the local record, with identity and time.
//
// Until now the progress lived in progresso.txt as "imdb pos dur [temp ep]", written by catalogo.c.
// Three things were missing, and each one cost data (PLANO-PROGRESSO.md, Part 1):
//
//   1. THE KEY. The web and tvOS identify the row on the server by `progress_key` = "tt123_s4e9";
//      this app sent "tt123:4:9". The server upserts by that key, so the same episode became TWO rows.
//   2. THE TIME. Without `last_watched` there is no way to know whether what came from the server is
//      newer than what is on disk. The sync cycle pulls before pushing (correct), and it applied the
//      OLD remote on top of the local one just watched: the position went back until the next cycle.
//   3. THE PENDING. A row that THIS device wrote and has not pushed yet wins over anything the server
//      returns. It is the tvOS rule (`isPendingPush`), and it is what closes item 2 without a
//      synchronized clock.
//
// The file is still ONE (progresso.txt in dados_dir()), now with a profile column: pulling profile 2
// must not write over what profile 1 saved, and logout erases everything at once without having to
// enumerate profiles.
//
// The old format is read and migrated on the first write. The old lines enter as PENDING: they were
// never pushed with the right key, and pushing again is what fixes the parallel rows on the server.
//
// This module knows nothing about the catalog or the network. catalogo.c only receives the result to
// update itens[]; syncprog.c only reads pending rows and applies remote ones. Thread-safe: every public
// call takes a mutex.
#ifndef NV_PROGRESSO_H
#define NV_PROGRESSO_H

// Casa (18/12/2026): 480 was full on the owner's Mi Box (4 profiles, 240 account rows for one of them), so every
// startup the account's rows evicted 51 others that came back on the next one. 1200 leaves room for all of them.
#define PROG_MAX 1200   // todas as linhas, todos os perfis

typedef struct {
  int  perfil;
  char chave[48];       // progress_key, same as the web: "tt123_s4e9" or "tt123"
  char contentId[48];   // bare title, without ":temp:ep" ("tt...", "kitsu:41370", "tmdb:t1399")
  char tipo[8];         // "movie" | "series"
  int  temporada, episodio;   // 0 quando filme
  double posSeg, durSeg;
  long long lastWatchedMs;    // 0 = desconhecido (linha migrada)
  int  pendente;              // 1 = written here, not yet pushed
  // HOW THIS POSITION WAS REACHED (#205), only on this device and not synced: 1 playing, 0 by seek,
  // -1 unknown (old row, or one that came from the server): counts as 1, as before #205. Describes
  // THIS posSeg.
  int  tocou;
} ProgRegistro;

// A confirmed local checkpoint remains resumable even early in a long movie.
static inline int prog_inicio_continuar(const ProgRegistro *r, int pctMinimo) {
  return r->posSeg * 100.0 >= r->durSeg * pctMinimo ||
         (pctMinimo == 1 && r->tocou == 1 && r->posSeg >= 30.0);
}

// Key in the web format (toProgressKey): "%s_s%de%d" when season >= 0 and episode > 0; otherwise just
// the contentId. `contentId` may come with ":temp:ep" at the end (Trakt's composite id): it is cut.
void prog_chave(char *dst, unsigned n, const char *contentId, int temporada, int episodio);

// Cuts a composite id ("tt123:4:9") at the first ':'. If `temporada`/`episodio` are not NULL and the id
// brings both numbers, fills them in.
void prog_content_id(char *dst, unsigned n, const char *imdb, int *temporada, int *episodio);

// Records of the ACTIVE PROFILE, from the most recent to the oldest. Returns how many.
int  prog_ler(ProgRegistro *saida, int max);

// The most recent item NOT YET FINISHED of any profile (active or not), by the same limits as "Continuar
// assistindo": duration >= 60 s, between 1% and `pctConcluido` (ajustes_cw_concluido), and outside what
// the person removed from the row (prog_marcar_removido). Reads only the local disk/cache. 1 if found.
int  prog_continuar_de_perfil(int perfil, int pctConcluido, ProgRegistro *saida);
// Same, with the floor of Continuar (ajustes_cw_minimo, #326); the one above is this with floor 1.
int  prog_continuar_de_perfil_min(int perfil, int pctMinimo, int pctConcluido, ProgRegistro *saida);

// Copies into `saida` the record of the active profile with that key. 1 if there was one. A copy, not a
// pointer: two threads read here, and a pointer to the internal cache would be valid only until the
// other one's next write.
int  prog_por_chave(const char *chave, ProgRegistro *saida);

// LOCAL write (player on close, eye button, post-play). `imdb` may be composite; explicit season/episode
// win over those that come in the id. Marks it pending and lastWatched = now. Refuses durSeg <= 1 (player
// noise), non-finite times, or ones that do not fit whole milliseconds for the sync. `tocou` is the one of
// ProgRegistro, always reported by whoever records the position. Returns 1 when it wrote.
int  prog_gravar_local(const char *imdb, int temporada, int episodio,
                       double posSeg, double durSeg, int tocou);

// `tocou` of the local record of the MOVIE (active profile); -1 with no record. 0 holds the progress badge
// at >= 90% (cat_visto).
int  prog_tocou(const char *imdb);

// Applying a REMOTE row (pull). Rule: a local pending row wins; otherwise the newer wins; a tie keeps the
// local. `r->perfil` is ignored: the active profile applies. Returns 1 when it applied (the caller then
// updates the catalog).
int  prog_aplicar_remoto(const ProgRegistro *r);

// Pending rows of the active profile, for the push. Returns how many.
int  prog_pendentes(ProgRegistro *saida, int max);

// After a successful push: only the sent records that still have the same instant, position and duration
// stop being pending. The profile comes from the sent copy, since it may have changed during the trip.
void prog_confirmar_empurrados(const ProgRegistro *enviados, int n);

// Immediate confirmation per key, kept for compatibility. Network requests must use prog_confirmar_empurrados
// with their copy taken before the send.
void prog_marcar_empurrados(const char *const *chaves, int n);

void prog_remover(const char *chave);

// "TIRADO DE CONTINUAR ASSISTINDO EM <instante>". prog_remover only DELETES the local row, and Trakt/Simkl/the
// account only forget the item when their DELETE arrives: a refresh of the row that reads the remote before
// that (an in-flight desc_refazer_continuar thread, or the next cycle with a delayed server) brought the card
// back. This record, stamped with prog_agora_ms(), is the "newest local record wins" for the removal: a remote
// item with an OLDER instant stays out; a NEWER one (watched again on another device) comes back. `imdb` may be
// composite; the WORK counts (the id before the ':').
void prog_marcar_removido(const char *imdb);

// 1 when removing `imdb` (the work, active profile) beats an item whose known instant is `instanteMs` (0 =
// unknown, and it loses). A LOCAL record of the same work saved after the removal (watched again here) also
// knocks the removal down. 0 when it was never removed.
int  prog_removido_vence(const char *imdb, long long instanteMs);

// "OCULTO DE CONTINUAR ASSISTINDO", on disk (#203): applies to the "A seguir" item, which has no resume point to
// delete. Same instant rule as prog_removido_vence, but it SURVIVES the restart. It comes back when there is a
// NEW episode.
void prog_ocultar_continuar(const char *imdb);
// 1 when `imdb` (the work, active profile) stays hidden for an item with instant `instanteMs`. Changes nothing.
int  prog_oculto_vence(const char *imdb, long long instanteMs);
// If the work was hidden and `instanteMs` undoes it (a new episode), it erases the record and returns 1: the
// caller also undoes the hidden flag on Trakt.
int  prog_oculto_soltar(const char *imdb, long long instanteMs);

// Apaga o arquivo inteiro, todos os perfis. Chamar no logout, junto de
// sync_esquecer_usuario.
void prog_esquecer_tudo(void);

// Discards the cache; the next read reloads from disk. Call it when dados_dir() or the active profile changes.
void prog_invalidar(void);

// Relogio, em ms desde a epoca. Substituivel para teste.
long long prog_agora_ms(void);
void prog_definir_relogio(long long (*relogio)(void));

void prog_lote_comecar(void);
void prog_lote_terminar(void);

#endif
