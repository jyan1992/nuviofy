// THE SOURCE THAT WAS PLAYING, so that Resume does not repeat the search in the addons.
//
// What it shortens. Since 05/10, leaving the player does NOT keep the session by default (the retention of
// PLR_RETIDO_MS, player.c, became the advanced setting "Manter o video pronto ao sair"): this is the NORMAL path
// of Resume. Without it, Resume was a new playback: search in all the addons, verification, opening, 8 to 14 s
// until the first frame on the TCL (measured). But the link that was playing is still, almost always, the same
// one the search would pick again. Here there is ONE entry: the source of the last good film/episode session that
// really played, with who was watching, so that Resume of the SAME title/episode opens straight into it.
//
// RULES, all visible from here:
//   - Memory only. Never goes to disk nor to the log (the debrid URL is, in practice, a credential): the log speaks
//     of target and age, not of the link.
//   - One entry only, from the last good session. A session that failed, that finished the title, or that showed
//     an error DELETES the entry: what does not serve is not kept.
//   - Key = target (stream id: "tt1" or "tt1:T:E") + account + profile. Switching account or profile invalidates it
//     without anyone needing to warn.
//   - Validity counts from when the LINK left the addon (`obtido`), not from the last use: a signed link expires
//     counted from its issue.
//   - The entry is a shortcut, never the only chance: whoever uses it (app.c) falls back to the normal search if the
//     check or the player fails.
#ifndef NV_FONTEVOLTA_H
#define NV_FONTEVOLTA_H
#include "streams.h"

// VALIDITY: 3 hours from the link's issue.
//
// It is not any particular service's deadline: it is the ceiling on the cost of getting it wrong. An expired link costs a
// failed check (a 64-byte GET, which comes back in hundreds of ms with a 4xx) and the normal search right behind it: the
// person pays the usual path plus that piece. Up to 3 h covers the case that motivated this (pause the film, leave, come
// back after dinner) and stays below the link lifetime debrids usually give; each service's exact deadline was NOT measured
// here. Many addons (Torrentio, Comet, AIOStreams) send a resolution URL that asks the debrid for the link at play time:
// those do not even expire.
#define FONTEVOLTA_VALIDADE_MS (3u * 3600u * 1000u)

// Keeps the source of the session that has just closed well. `s->url` is the URL the player was playing (torrent already
// resolved). `idadeLink` = how many ms ago the link left the addon (stream_idade_ms). Replaces any previous entry. An
// empty/NULL target, account or url keeps nothing.
void fontevolta_guardar(const char *alvo, const char *conta, int perfil,
                        const Stream *s, Uint32 idadeLink, Uint32 agora);

// 1 and a copy into *saida when there is an entry for this target/account/profile within validity. An expired entry, or one
// from another person, is deleted here (0).
int  fontevolta_pegar(const char *alvo, const char *conta, int perfil,
                      Uint32 agora, Stream *saida);

// 1 when the saved URL may start before the source sheet. escolherManual is
// "Escolher a fonte ao reproduzir": the sheet picks, so a live URL from the
// last session must not start underneath it. Failover applies after a saved
// source fails; enabling it must not force resume through network discovery.
int  fontevolta_toca_guardada(int escolherManual, int canal, int playerAberto);
// "REUSAR O ULTIMO LINK" (Ajustes > Reproducao): on, one entry PER title/episode and profile (up to FONTEVOLTA_MAX), written
// to disk and valid for `validadeS` counted on the wall clock since the link left the addon; off (default), the one described
// above (one entry, memory only, FONTEVOLTA_VALIDADE_MS). Switching mode starts from zero, and turning it off deletes the file.
// app.c calls it every frame; something only changes when the mode changes.
#define FONTEVOLTA_MAX 50
void fontevolta_configurar(int persistir, unsigned validadeS);
// The disk, injected by app.c (dados_ler/dados_gravar/dados_apagar), so that this module stays free of a dados.c dependency in
// the tests. Without this, "on" stays in memory only.
void fontevolta_definir_arquivo(char *(*ler)(const char *), int (*gravar)(const char *, const char *),
                                int (*apagar)(const char *));
// Apaga a entrada deste alvo/conta/perfil (ligado); desligado, a unica, como
// fontevolta_esquecer.
void fontevolta_esquecer_alvo(const char *alvo, const char *conta, int perfil, const char *porque);
// Everything, including the file: when signing out of the account.
void fontevolta_esquecer_tudo(void);

// Is there an entry (any target) with this URL? player.c uses it so as not to delete the entry that is playing when the source
// list was swapped underneath.
int  fontevolta_tem_url(const char *url);

// Deletes the entry (off). On does nothing: the entries are already per account and profile, and only the profile switch calls
// this. `porque` goes to the log (no URL).
void fontevolta_esquecer(const char *porque);

// CHECK IN PARALLEL with the opening: a 64-byte GET following the redirects (rede_url_final), on its own thread. It does not delay
// the video: it runs alongside, and serves to catch the 4xx/5xx and the debrid's warning address before the player gives up by
// itself (on webOS this takes tens of seconds).
enum { FV_NADA = 0, FV_CONFERINDO, FV_OK, FV_FALHOU };
void fontevolta_conferir(const char *url, const char *cabecalhos);
int  fontevolta_conferencia(void);
// The probe is swappable for the Mac tests. NULL goes back to the real one (stream_url_serve).
void fontevolta_definir_sonda(int (*sonda)(const char *url, const char *cab));

// THE WATCHER'S DECISION (app.c), separated for the Mac test. Per frame, with the stored source opening: wait, it worked, or fall
// back to the normal search (*motivo says why, for the log). The player has the final say over the probe: with the title already
// playing, a failed check brings nothing down.
enum { FV_ESPERAR = 0, FV_ABRIU, FV_RECUAR };
typedef struct {
  int falhou;        // video_falhou() || player_fonte_falhou()
  int pronto;        // video_pronto()
  double duracao;    // video_duracao(), 0 = does not know yet
  int carregando;    // player_carregando()
  int quadro;        // the player has already drawn a frame: the deadline no longer applies
  int conferencia;   // fontevolta_conferencia()
  unsigned desdeMs;  // desde o pedido
} FontevoltaSinais;
int fontevolta_decidir(const FontevoltaSinais *g, const char **motivo);

// DEADLINE for the stored source to prove it opens (ready). Past this loading, the normal search takes over. The SAME ceiling as
// the normal path (VOD_FONTE_PRAZO_MS, app.c), and not a "short" one: MEASURED on the TCL on 02/10, a 10 GB 4K MKV took 10.7 and
// 12.5 s from the URL to ready. With 10 s the fallback killed an opening that would have worked and cost the whole search on top.
// A FAST failure (4xx/5xx, warning, player error) already comes out through the check and the error; the deadline only covers the
// source that stalls silently.
#define FONTEVOLTA_PRAZO_MS 30000u

// MANUAL CHOICE DEADLINE ("Fontes" sheet, OK on a source): without the automatic one there was no deadline at all, and a source that
// never reached "ready" left "Abrindo fonte" on screen forever (owner's TV, 04/10: Happy Valley S1E2 went past 25 s). Shorter than the
// automatic one because here there is no next source to fall back to: when it expires, the player shows the error, with the usual
// exits (Abrir Fontes, Voltar). It only counts until the first frame: after ready, slow buffering does not count here.
#define FONTE_MANUAL_PRAZO_MS 25000u
// 1 when the stored opening must turn into an error: loading, without "ready", without an error already shown, and past the deadline.
// Uses the same signals as the watcher above.
int fontevolta_abertura_vencida(const FontevoltaSinais *g, unsigned prazoMs);

#endif
