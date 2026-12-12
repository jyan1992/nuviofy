#ifndef NV_WEBOSVER_H
#define NV_WEBOSVER_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
// ONE source for this TV's major webOS version. Order: "webos_release" from
// /var/run/nyx/os_info.json (the same one as the [tv] line; it exists on 2017 TVs,
// webOS 3.9, which do NOT have /etc/starfish-release), then the "release N" line of
// /etc/starfish-release. 0 = unknown: each port decides what that means, and nothing here
// guesses. The value is stored on first use (it does not change while the app is open),
// except if the read gave an I/O error; safe across threads.
// It only reads files in the webOS build (NV_WEBOS); outside it returns 0 without opening
// anything, unless nv_webos_testar() has given paths.
int nv_webos_major(void);
// Source that worked: "nyx", "starfish" or "-".
const char *nv_webos_fonte(void);
// Copies the starfish-release line ("" if the file is missing) to the log.
void nv_webos_starfish_linha(char *out, size_t cap);
// Pure parsers. 0 for anything that is not a closed version.
// nyx: JSON object; only the "webos_release" key at level 1, a string "N.N[.x][-x]",
// closed document with no leftover; conflicting duplicate = 0.
int nv_webos_parse_nyx(const char *json);
int nv_webos_parse_starfish(const char *texto, char *linha, size_t cap);
#define NV_WEBOS_LEITURA 4096
// For tests only (there is no "test-only code" idiom in this repo): swaps the paths
// (copied; NULL = the real ones) and forgets the value.
#ifdef AJUSTES_TESTE
void nv_webos_testar(const char *nyx, const char *starfish);
#endif
#ifdef __cplusplus
}
#endif
#endif
