// IPTV STALKER PORTAL (Ministra), as one more channel source for the guide.
//
// WHAT IT IS: Stalker/Ministra portals speak their own set-top box protocol: handshake by
// MAC, session token, channel list paginated by genre, and a playback link requested ONE
// AT A TIME, at the moment of playing. None of this is Stremio; it does not go through
// addons.c nor through any manifest.
//
// WHY IT FITS CHEAPLY: the guide (guia.c) already knows how to build a grid by category,
// favorites, CH+/- zapping, an overlay on the player and category jumps. The EPG (epg.c)
// already matches the XMLTV grid by name. This module only DELIVERS channels in the same
// shape and resolves the URL when it is requested; the rest of the screen already existed.
//
// THE THREE THINGS THAT MAKE THIS DIFFERENT FROM AN ADDON:
//
// 1. THE LINK DIES. `create_link` returns a URL that is valid for minutes. It MUST NOT be
//    stored anywhere that survives playback: not the catalog cache, not favorites, not
//    progress. What is stored is the `cmd`, which is stable. It is the same design as
//    Stream.infoHash + debrid_resolver: the URL starts empty and only exists at the instant
//    of playing.
//
// 2. THE TOKEN EXPIRES. Every call goes through a wrapper that, on seeing 401/403 or a body
//    without `js`, redoes the handshake ONCE and repeats ONCE. The mutex is not caution:
//    the guide thread (list) and the playback thread (create_link) call concurrently, and
//    two handshakes in parallel invalidate each other's token.
//
// 3. THE MAC IS A CREDENTIAL. It authenticates the subscription of whoever configured it, the
//    same way a password does. It lives in stalker-p<N>.txt (per PROFILE, as in listas.c),
//    it never goes out through printf (registro.c reads the app's stdout and shows it ON
//    SCREEN, in a file readable by anyone with access to the TV), and it never enters the
//    package nor git. See the note on ARQ_DE_PESSOA in tools/arm.sh: the exclusion list has
//    already leaked a secret once.
#ifndef NV_STALKER_H
#define NV_STALKER_H
#include <stdint.h>

// ---------------------------------------------------------------- cadastro

// Reads the configuration of the ACTIVE profile. Cheap and idempotent: whoever already read
// the current profile gets it back at once. Call before any use.
void stalker_carregar(void);

// 1 quando ha portal e MAC configurados neste perfil.
int  stalker_configurado(void);

// They write the configuration of the active profile, one field at a time. They are separate
// on purpose: the screen edits one at a time, and a single setter would force the drawing
// layer to READ the current MAC in clear just to rewrite it when changing the address.
// `mac` in the format 00:1a:79:xx:xx:xx.
//
// Any of the three drops the in-memory session: the token and the channel table belong to the
// record that produced them.
int stalker_definir_portal(const char *portal);
int stalker_conta_definir(const char *portal,const char *mac);
void stalker_definir_mac(const char *mac);
// Optional: most portals do not check, and those that do ask for exactly these two fields.
void stalker_definir_aparelho(const char *deviceId, const char *serial);

// Erases the configuration of this profile and the in-memory session. Called on logout and
// on profile change, like debrid_esquecer().
void stalker_esquecer(void);

// For the Settings screen: they never return the whole value. The MAC comes out as
// "··:··:··:··:E4:2A" and the portal without scheme or path. Both point to module memory,
// valid until the next call.
const char *stalker_portal_curto(void);
const char *stalker_mac_mascarado(void);

// ----------------------------------------------------------------- canais

typedef struct {
  char id[80];        // "stalker:<channel id on the portal>"
  char nome[140];
  char logo[480];
  char categoria[64];
} StalkerCanal;

// Downloads genres + the ordered list and fills `saida`. Returns how many, 0 when there is no
// portal configured or when the portal did not answer. BLOCKS: it is meant to be called from
// the guide thread, never from the drawing thread.
//
// Deliberate side effect: it internally keeps the `cmd` of each channel, which is what
// stalker_resolver() needs later. That is why the list must be downloaded at least once
// before playing any channel, which the guide already does.
int stalker_canais(StalkerCanal *saida, int max);
int stalker_canais_sessao(StalkerCanal *saida, int max, uint64_t sessao);

// Stream every page before Guide selection. Return 0 from cb to stop.
// Commands use a bounded cache; playback reloads an evicted command on demand.
typedef int (*StalkerCb)(const StalkerCanal *canal, void *u);
int stalker_canais_cb_sessao(StalkerCb cb, void *u, uint64_t sessao);

// ------------------------------------------------------------ reproducao

// 1 quando o id veio deste modulo (prefixo "stalker:").
int stalker_e_id(const char *id);

// Requests a NEW link for this channel and writes it to `url`. Returns 0 when the channel is
// unknown (list not downloaded in this session yet) or when the portal refused. BLOCKS for
// ~200-600 ms on the TV: its own thread, always.
//
// Call ON EACH playback, including when switching source after a stall. Keeping the result is
// the only error this module does not forgive.
int stalker_resolver(const char *id, char *url, unsigned n);
int stalker_resolver_sessao(const char *id, char *url, unsigned n, uint64_t sessao);

void stalker_fonte_selecionar(unsigned id);
int stalker_fonte_configurado(unsigned id);
int stalker_fonte_canais(unsigned id,StalkerCanal *out,int max,uint64_t sessao);
int stalker_fonte_canais_cb(unsigned id, StalkerCb cb, void *u, uint64_t sessao);
void stalker_fonte_esquecer(unsigned id);
void stalker_fontes_invalidar(void);
#endif
