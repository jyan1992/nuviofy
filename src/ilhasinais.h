// THE CLOCK ISLAND SIGNALS: who connects what the app already knows to the pill's notices (ilha.h).
// Mockup approved by the owner on 02/10 (design/ilha), lists (a) and (b) of design/ilha/oportunidades.md.
//
// WHY ONE MODULE ONLY: each signal lives in one place (recomenda.c, traktauth.c, debrid.c, sync.c,
// perfis.c, rede.c, addons.c), and spreading "once per event" through all of them would teach each one to
// speak to the island and to remember what it already said. Here is the PROBE (cheap: state reading, no
// network, at most every 2 s) and the memory of what was already said; the modules only expose the state
// they already had. It is also from here that what each modal button does comes out.
//
// WHAT IS HOOKED UP (text, type, deadline and key from the mockup):
//   friend request      ACCENT  6 s "pedido:<pub>"  modal Accept / Decline;
//                       "dito" (avisodisp) only after it APPEARS (ilha_mostrou)
//   new friend          OK      6 s "amigo:<id>"    (contacts that came in)
//   Trakt disconnected  ERROR   9 s "trakt"         modal Reconnect / Later
//   debrid without plan ERROR   8 s "debrid-plano"  once per service/session
//   source downloading  INFO    9 s "debrid-baixa"  said on the home after Back
//   sync failed         ERROR   6 s "sync"          once per failure (re-arms on ok)
//   syncing             activity, only after 3 s running
//   profile switched    INFO    3 s "perfil"        with the profile's face
//   no internet         ERROR   stays "rede"        until it returns
//   internet back      OK      3 s "rede"          same key: swaps in place
//   addon down          ERROR   6 s "addon:<nome>"  once per addon drop
// OUT, ON PURPOSE: the torrent PROGRESS in the debrid ("TorBox baixando Duna 12%", state 29 of the mockup).
// The services expose the number (TorBox mylist, Real-Debrid torrents/info), but debrid.c does not keep the
// torrent id after DEBRID_BAIXANDO, and asking again through the existing path (debrid_resolver_escolhido)
// RE-ADDS the magnet on every round. Doing it properly is a new probe per service, with the id kept and an
// interval that does not touch each one's request limit: it stays for when there is a way to prove it on a
// real account. Today the island says once that it is downloading.
//
// Those in the CENTRAL (notice center: recommendation, new episode, version, owner notice, drop) live in
// avisos.c (anunciarItem); the card and the friend-watching-now notice are in ilhacart.c.
//
// MAIN THREAD.
#ifndef NV_ILHASINAIS_H
#define NV_ILHASINAIS_H
#include <SDL2/SDL.h>

// Once at startup: turns on the network health listener (rede_avisar_saude).
void ilhasinais_iniciar(void);
// Per frame, on any screen (inside the player too: the notice waits in the queue and appears when the pill
// comes back). Reads the states and runs the buttons.
void ilhasinais_passo(Uint32 agora);
// app.c: o perfil acabou de trocar (o `trocou` da escolha de perfil).
void ilhasinais_perfil_trocado(void);
// app.c: the debrid is downloading the chosen torrent (DEBRID_BAIXANDO). `servico` "TorBox"...; `titulo` the
// name of the film or series.
void ilhasinais_debrid_baixando(const char *servico, const char *titulo);
// app.c: the Trakt "Reconectar" asked for the Settings (consumed once).
int  ilhasinais_pediu_trakt(void);
// OK on the aggregated notice "N pedidos de amizade": app.c opens the Friends tab.
int  ilhasinais_pediu_amigos(void);

#endif
