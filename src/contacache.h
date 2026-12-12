// LOCAL COPY OF WHAT THE ACCOUNT LAST RETURNED, so the app survives the account
// server being down.
//
// MEASURED on 02/10/2026 around 13h BRT: api.nuvio.tv returned 504 on /rest/v1 (and
// then 502 on everything) for hours. The addon list only existed in memory, coming
// from the account at every startup; without a response, "[sync] leitura de addons: HTTP 504",
// "[desc] 0 catalogos declarados pelos addons" and the home opened empty on every
// device, for every person (#215). Whoever tried "log out and back in" to fix it was left with
// no account at all, because the login talks to the same server.
//
// What is kept here: the LAST 2xx response of each surface, raw, per ACCOUNT
// (the JWT `sub`) and per PROFILE, in a versioned envelope. Whoever reads it checks the
// owner and the profile, like catordemcache.c (which remains the cache of the
// catalog order). Atomic write (dados_gravar). Erased on logout.
//
// SENSITIVE CONTENT: the `addons` table response carries the URLs with the debrid
// keys embedded. That is why contacache_esquecer is called TOGETHER with the rest of
// sync_esquecer_usuario, and the file never goes to the log.
#ifndef NV_CONTACACHE_H
#define NV_CONTACACHE_H

// Stored surfaces. The name goes into the file name.
#define CC_ADDONS_APLICADOS "addons-aplicados"
#define CC_ADDONS_TOGGLES "addons-toggles"
#define CC_ADDONS_EDICOES "addons-edicoes"   // Casa (2026-12-12): see sync_editar_addon
#define CC_ADDONS     "addons"
#define CC_COLECOES   "colecoes"
#define CC_BIBLIOTECA "biblioteca"
#define CC_VISTOS     "vistos"

// Stores `corpo` (the raw response) as this surface's copy. 1 if it was written.
int   contacache_gravar(const char *superficie, int perfil, const char *usuario,
                        const char *corpo);
// A response started before the logout must not recreate the erased files.
unsigned contacache_geracao(void);
int   contacache_gravar_geracao(const char *superficie, int perfil,
                               const char *usuario, const char *corpo,
                               unsigned geracao);

// Reads the copy, if it exists and belongs to this account and this profile. Returns the body
// (freed by the caller) or NULL. `quando` receives the instant of the write (epoch).
char *contacache_ler(const char *superficie, int perfil, const char *usuario,
                     long *quando);

// Apaga as copias de todas as superficies e perfis. Logout.
void  contacache_esquecer(void);

// "02/10 13:05" for the log and the summary. "?" when `quando` is 0.
void  contacache_data(long quando, char *dst, unsigned tam);

// The failure is the SERVER's and passes by itself: no response (0), 429 or 5xx. Only
// in those cases does the copy replace the response: a 4xx says the REQUEST is
// wrong, and hiding that behind an old copy would hide the defect.
int   contacache_falha_transitoria(int status);

#endif
