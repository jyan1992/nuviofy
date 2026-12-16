// Account sync: this is what makes the native app behave like the official one on someone
// else's TV.
//
// WHAT IT REPLACES: today the addons and the Trakt token are text files inside the package
// (art/addons.txt, art/trakt.txt), which makes the .ipk impossible to distribute: it hands out
// the credentials of whoever built it. After this module, both come from the account of whoever
// logged in.
//
// WHERE IT WRITES AND WHERE IT DOES NOT WRITE: the most important distinction in this file:
//
//   PULLS AND PUSHES (the app has the real information):
//     credentials (Trakt, TMDB, mdblist), playback progress and, since #85, the PROFILE
//     SETTINGS, stitched into the blob the account already had (see sync_proteger_ajustes_locais
//     and ajustes_mesclar_blob).
//   ADDONS (Casa, 2026-12-12): an addon added, changed or removed HERE goes up row by row
//     (sync_editar_addon). Everything else is still the one-way street of the author:
//   ADDONS ARE A ONE-WAY STREET (#360, 11/10/2026): the TV only PULLS the account's list.
//     Nothing from here goes up: sync_push_addons and the pending local edit of addons no longer
//     exist. The push replaced the whole profile list and was the source of the duplicates and
//     cross-removals in the report. A local change is valid on this TV until the next pull.
// MEASURED on the owner's account: sync_pull_provider_credentials returns animeskip,
// debrid:premiumize, debrid:realdebrid, debrid:torbox, introdb, mdblist and tmdb, and NO "trakt".
// The trakt reader stays here because the RPC is the same, and the line appears by itself as soon
// as the web app writes it. Until then this app's Trakt link still comes from art/trakt.txt, which
// must NOT go in the package.
//   PULL ONLY (the app reads it, but has no local edit to push): profiles, seen items, library,
//   collections, home catalogues.
//
// "PULL ONLY" DOES NOT MEAN "ACCOUNT ONLY". That was what happened to the library and to the seen
// items: the two RPCs were called, the rows were counted for the summary and the body was released.
// The report from @Haylefal (webOS 4), "Library is empty and not carrying over from other instances",
// with the "Local" badge in the corner, was exactly that. Today both go through contalib.c and reach
// the catalogue. The "saved" list left this enumeration because it was never a separate surface: it
// is the same library (see the note in contalib.h).
//
// This is NOT laziness. It is security rule number 2 of section 1.6 of the plan. Pushing a surface
// that the app does not edit would mean sending an EMPTY list to the server, and an empty list erases
// what exists on the person's other devices. Pushing only what the app really owns is the only safe
// way to take part in a two-way sync without having every screen.
//
// All network calls happen on their own thread. The UI only queries state.
#ifndef NV_SYNC_H
#define NV_SYNC_H
#include <stdint.h>

typedef enum {
  SYNC_PARADO = 0,
  SYNC_RODANDO,
  SYNC_PRONTO,
  SYNC_FALHOU
} SyncEstado;

// Triggers a full cycle (pulls and, where it makes sense, pushes). Returns right away.
// Idempotent while a cycle is running.
void sync_iniciar(void);
// Confirmed profile opening: clear live private data, keep durable settings.
void sync_abrir_sessao(int perfilAnterior);

typedef struct {
  uint64_t sessao;
  int perfil;
  char usuario[80];
} SyncCredencialPedido;
int sync_credencial_pedido(SyncCredencialPedido *pedido);
int sync_empurrar_credencial_pedido(const SyncCredencialPedido *pedido,
                                  const char *provider, const char *credJson);

// MANUAL ADDON SYNC (#360). Asks for a round from the account right away (does not wait the 5
// minutes) and keeps the result so the Add-ons screen can say what changed. The round is the usual
// one, just marked: when it ends, it compares the addon list from before with the one from after.
// Without a logged-in account it does nothing (returns 0).
int  sync_manual_addons(void);
// 0 = nothing requested; 1 = running; 2 = finished well (add/rem/mud filled in: how many came in,
// how many went out, and how many changed state or order); 3 = failed or the server is down. States
// 2 and 3 are read ONCE (ilhasinais.c, which warns) and go back to 0.
int  sync_manual_addons_estado(int *add, int *rem, int *mud);
// Only queries, does not consume: the Add-ons screen draws the button as busy.
int  sync_manual_addons_rodando(void);

SyncEstado  sync_estado(void);
// Casa (2026-12-15): 1 while the cycle in the air is the automatic 5-minute one (sync_periodico), which
// nothing on screen should announce. 0 for login, profile switch, a manual sync, or no cycle running.
int  sync_ciclo_silencioso(void);
const char *sync_resumo(void);   // one line for the settings screen

// Marks a surface as dirty: the next cycle pushes. Call when the user changes something local.
void sync_sujar_progresso(void);
// The user toggled the addon at `url`: queue that flag for a row-level write
// and keep it across restart. Membership and order remain the account's.
void sync_sujar_addons(const char *url);

// Casa (2026-12-12): the owner wants to add, change and remove addons from the TV. `de` NULL adds `para`;
// `para` NULL removes `de`; both replace the address in place. It changes the list at once, keeps the edit
// in a journal of this profile and account until the account shows it, and starts a cycle that writes
// ONLY that row. Returns SYNC_ADD_OK or one of the refusals below.
enum { SYNC_ADD_OK = 1, SYNC_ADD_INVALIDO = 0, SYNC_ADD_REPETIDO = -1, SYNC_ADD_CHEIO = -2,
       SYNC_ADD_ULTIMO = -3, SYNC_ADD_SEM_CONTA = -4 };
int sync_editar_addon(const char *de, const char *para, const char *nome);

// Last instant a cycle finished well (SDL_GetTicks); 0 if never.
unsigned sync_ultimo_ok(void);

// Interval between automatic cycles. Until now the sync only ran at startup, after login and when
// switching profile. So pausing an episode on the phone did not show on the TV without closing and
// reopening the app, which is the opposite of what the account promises.
//
// 5 minutes, not 30 seconds: a cycle is ~8 requests (profiles, locks, addons, credentials, progress
// and the read-only ones). The TV stays ON for hours on the same screen, so a short interval becomes
// a constant hammer on the backend. There was already a quota overrun in this project where the side
// effect (login impossible, anonymous session, sync of the wrong account) looked like an app bug. The
// cycle also only runs with the app in use, never during the player.
#define SYNC_INTERVALO_MS 300000u
// With the account server down (sync_servidor_fora), the next round goes out 1 minute later, not 5:
// it is that round which replaces the local copy with the account's when the server comes back. The
// brake of nuvem.c still applies on top.
#define SYNC_RETENTA_MS 60000u

// Call once per frame. Does not block: it only collects the thread's result and applies it to the app
// (addon list, Trakt credential, progress).
void sync_passo(unsigned agoraMs);

// Fires a cycle if SYNC_INTERVALO_MS has passed since the last one that worked. Does not run with a
// cycle in progress, with the brake active, or before the first success. 1 when it fired.
int  sync_periodico(unsigned agoraMs);

// Erases from the device everything that belongs to whoever was logged in. Call TOGETHER with
// sessao_sair(): the session alone is not enough.
//
// The defect this fixes: logging out only erased the token and nothing else. The addon list stayed in
// memory (with the debrid keys embedded in the URLs), the Trakt token stayed valid and WROTE what the
// next person watched to the account of the one who left, the active profile stayed recorded (so the
// first sync of the next account would write progress to the `p_profile_id` of the previous one), and
// the previous one's progresso.txt stayed on disk.
//
// On a living-room TV, "log out" is the only barrier between two people. It has to erase for real.
void sync_esquecer_usuario(void);

// Makes the NEXT cycle reapply the settings that come from the account. Call on entering and on
// switching profile.
//
// Why not apply on EVERY cycle: the native app reads the profile's settings but does not write them
// back. Reapplying always would undo, on the following round, everything the person changed on their
// own TV: they would change an option and see it go back by itself. Applying only on the first round
// after entering (or switching profile), the account sets the starting point, and the local change
// stays valid for the rest of the session.
void sync_reaplicar_ajustes(void);

// PROFILE SWITCH: the sync_reaplicar_ajustes of the switch, plus the PER-PROFILE settings of this TV.
// Call with the active profile ALREADY switched and `antes` = the previous one.
//   - saves the settings of the profile that is leaving (ajustes_perfil_guardar), and whether it had a
//     pending local change (ajustes-locais-p<N>.txt);
//   - what comes in goes back to the settings it had on this TV; on the first visit, part of the main
//     profile's (if the main profile was already used here);
//   - the account blob of the incoming profile, when it exists, comes on top as always, unless it has
//     a pending local change. In that case the local change stays and goes up on the next cycle,
//     stitched into its blob.
// None of this goes up by itself: without an account blob to stitch into, nothing is sent (see
// empurrarAjustes), so a profile without settings in the account never receives a blob assembled from
// scratch.
void sync_trocar_perfil(int antes);

// 1 when the last finished cycle is applied and belongs to the active profile, and no cycle is in the
// air. It is the "account" half of "the new profile's home is ready".
int  sync_perfil_pronto(void);
// Addons, collections and order of this profile can already feed discovery; progress and pushes can
// carry on without holding up the Home.
int  sync_home_fontes_prontas(void);

// The person changed a setting ON THIS TV. It does two things, both on purpose:
//
//   1. MARKS IT TO GO UP. The next cycle stitches the local values into the account's blob and pushes
//      (sync_push_profile_settings_blob). This is what resolves the divergence of issue #85 at the
//      source: a change made on the TV now exists in the account, and the two sides converge instead
//      of the blob being only web -> TV. What goes up is what is in ajustes_mesclar_blob.
//   2. HOLDS THE ACCOUNT'S BLOB until then. The next startup must not reapply the blob on top. Without
//      this, the restart would undo width, rounding, depth and highlight colour. The protection was NOT
//      removed when the push arrived, and the reason is concrete: the push may not happen (no network,
//      5xx, or the server without the function; it was measured that several RPCs in this plan do not
//      exist on this server), and in those cases it is the only defence. Removing it would require
//      proving that the push always arrives before the next startup, and that cannot be proven on a TV
//      that can be unplugged from the wall.
//
// It is cleared in sync_reaplicar_ajustes (login / profile switch / "Atualizar" ("Refresh")), which also
// discards the pending upload: it belongs to the previous profile.
void sync_proteger_ajustes_locais(void);
// 2.1: marks settings pending for ANOTHER profile (copy or edit by the administrator). It only writes the
// local mark; the push happens when that profile is the active one.
void sync_marcar_ajustes_pendentes_perfil(int perfil);

// Sends a service credential to the ACCOUNT, so the person's other devices inherit the link. `credJson`
// is the ready object (the server stores whatever comes). BLOCKS: call it from a thread, or accept the
// cost of a trip.
//
// It exists because of Trakt: the owner's account did not have the `trakt` line, so linking on the TV did
// not help the phone. Linking here now WRITES to the account, which is what the web app does.
// 1 when the account accepted; 0 with no response or 5xx (worth trying later); -1 on 4xx (the server refused
// on purpose, so repeating changes nothing). MEASURED: for "trakt" this server answers 400 22023
// "Unsupported provider credential", and the web app itself documents the same refusal
// (traktCredentialSyncService.js).
int  sync_empurrar_credencial(const char *provider, const char *credJson);

// ACCOUNT SERVER DOWN (#215). State of the last applied cycle:
//   sync_servidor_fora: 0 when the server responded; otherwise the HTTP status of the failure (5xx, 429),
//     or -1 when there was no response;
//   sync_usando_copia: 1 when, because of this, the addons, collections, library and seen items in use are
//     the LAST good copy stored on this device (contacache.h); sync_copia_quando = when it is from (epoch).
// Goes back to 0 on its own in the first cycle in which the server responds.
int  sync_servidor_fora(void);
int  sync_usando_copia(void);
long sync_copia_quando(void);
// The addons in use, for the same reason: 0 = came from the account; 1 = from the copy (server down);
// 2 = the server failed and there is no copy on this device.
int  sync_addons_fora(void);

void sync_encerrar(void);

#endif
