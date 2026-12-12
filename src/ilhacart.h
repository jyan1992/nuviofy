// WHO PUTS IN AND TAKES OUT THE ISLAND'S CARDS (ilha.h): the live activity and the premiere.
//
// LIVE ACTIVITY. When the player closes, it hands over the session (ilhacart_player_saiu).
// It becomes a card by the SAME criterion as the "Resume now" strip (between 1% and the
// Percent watched, home_retorno_vale) and stays for as long as the strip would: the
// next exit from the player replaces it or removes it (resumed and finished, or left
// another title halfway). Besides that, it LEAVES ON ITS OWN after 30 min with no key
// at all (VIVO_OCIOSO_MS): a forgotten TV left on at the home does not spend the night
// offering an episode from hours ago, and whoever comes back still has the strip on the
// home. "Close" in the modal removes it at once. Nothing is saved: closing the app ends it.
//
// PREMIERE. A new episode of a series with a reminder (AV_AGENDA in avisos.c) not yet
// read: the most recent one stays in the pill until it is read: the Notices tab open,
// "Later" or "Dismiss" in the modal, or the title's page open (with the clock on; with it
// off nothing here marks anything). Since 06/10 the premiere modal is Watch / Later /
// Dismiss: "Later" removes the card until the app closes, "Dismiss" removes that episode
// for good (see ilha.h, ILHA_PEDIU_*).
//
// FRIEND WATCHING NOW (02/10; passenger since 06/10). Start events from friends less
// than 15 min old become ONE notice that goes away on its own ("Ana is watching Severance"
// or "Ana and 2 more are watching"), once per friend + title, remembered on disk (avisodisp).
// There is no longer a fixed card next to the clock.
//
// MAIN THREAD.
#ifndef NV_ILHACART_H
#define NV_ILHACART_H
#include <SDL2/SDL.h>
#include <stddef.h>
#include "ilha.h"
#include "recomenda.h"

void ilhacart_player_saiu(int indice, double posSeg, double durSeg, int t, int e);
// The live activity belongs to the account/profile that closed the player. It only
// compares identity in RAM; call it before events/frame, even at login.
void ilhacart_validar_identidade(void);
void ilhacart_esquecer_vivo(void);
// Also validates a copy returned by the modal before resuming/opening a title.
int ilhacart_vivo_vale(const IlhaCartao *cartao);
// Every key or click (app_evento): the idle clock restarts.
void ilhacart_tecla(Uint32 agora);
// Goes up on every player exit that PUTS the card: compare before and after
// player_encerrar to know whether THIS exit became a live activity.
unsigned ilhacart_vivo_seq(void);
// The title the live card holds ("" with no card). See cwretido.h.
const char *ilhacart_vivo_imdb(void);
// Per frame. `imdbAberto` = the title with its page open now, or NULL.
void ilhacart_atualizar(Uint32 agora, const char *imdbAberto);
// The modal asked to remove the card (Close / Dismiss). For a premiere,
// Dismiss saves (avisos_dispensar): that episode does not come back.
void ilhacart_dispensar(int qual);
// "Later" in the premiere modal: leaves the pill only until the app closes.
void ilhacart_adiar(int qual);
// OK on the notice "vendo:<imdb>" (ilhasinais.c delivers the key). app.c reads it with
// ilhacart_pediu_atividade: imdb "" = several friends (the Activity tab only).
void ilhacart_vendo_acao(const char *chave);
int  ilhacart_pediu_atividade(char *imdb, size_t tam);
// The on-disk key for "already told this friend about this title" (tests).
void ilhacart_vendo_chave(char *dst, size_t tam, const char *pessoa, const char *imdb);
// The notice for a FRIEND event from the feed, if it is news (pure, for the test):
// 1 = started a series ("watching"), 2 = finished / reacted / rated, 0 = nothing
// (film started, left the player, saved, degree 2, older than 15 min). `txt` comes
// out with the name and the title in bold.
int ilhacart_noticia(const RecEvento *ev, long long agora, char *txt, size_t tam);

#endif
