// WHERE TO WATCH: the streaming services that have the title IN THE PERSON'S
// COUNTRY, so the Sources sheet can offer "abrir na Netflix" (open in Netflix)
// next to the addon sources, for those who have no source addon or prefer the
// official app.
//
// THREE PARTS:
//   - the COUNTRY: from the network (Cloudflare returns the country from the IP),
//     kept in pais.txt for one week. Without network, the region of the TMDB
//     language ("pt-BR" -> BR); with nothing, US. It is not a setting: the
//     Netflix catalogue is the one of the place where the TV is, not the one of
//     the language the person chose.
//   - the LIST: /movie|tv/<id>/watch/providers from TMDB, only the country's
//     region. What enters is what can be watched without paying extra:
//     subscription (flatrate), free and with ads. Rent and buy are left out:
//     "going direct" is not buying. Variants of the same service ("Netflix
//     Standard with Ads") become one line.
//   - the APP: the one installed on the TV whose NAME matches the service (LG:
//     listApps; Samsung: tizen.application in the .wgt, ApplicationManager in the
//     .tpk; Android: the PackageManager, via src/android.c). There is no fixed id
//     to OPEN: "HBO Max" on LG is com.wbd.stream today and may change. Not
//     installed: its page in the TV store, when the id in the store is known
//     (table in ondever.c); otherwise the phrase "procure na loja".
#ifndef NV_ONDEVER_H
#define NV_ONDEVER_H

#define ONDEVER_MAX 8

typedef struct {
  char nome[64];     // "Netflix", "HBO Max" — como o TMDB escreve
  char logo[160];    // URL of TMDB's square logo (w92)
  int  gratis;       // 1 = free/ads; 0 = assinatura
} OndeVer;

// What the service's line does on OK, on this TV, now.
enum {
  ONDE_INFO = 0,     // only shows where it is (the platform does not open another app)
  ONDE_ABRIR,        // app instalado: abre
  ONDE_LOJA,         // not installed, store id known: opens its page
  ONDE_PROCURAR,     // not installed, no id: opens the store and says what to search for
};

// Starts discovering the country and the app list (own threads). Call it once,
// from the main thread, after dados_iniciar.
void ondever_iniciar(void);
// Codigo ISO de duas letras ("BR"). Nunca vazio.
void ondever_pais(char *out, unsigned capacity);

// Requests the title's services. Does not block. Repeating the same id does not
// redo it. `imdb` accepts "tt123:1:2" (the episode is ignored) and "tmdb:123";
// other ids (live channel) have no service and do not go out to the network.
void ondever_pedir(const char *imdb, int serie, long tmdbId);
// How many services for `imdb` (0 = none, not arrived yet, or the list is for
// another title). Copies the i-th one into *dst.
int  ondever_n(const char *imdb);
int  ondever_item(const char *imdb, int i, OndeVer *dst);

// Rereads the installed apps (the person may have just installed one). From the
// main thread; the answer arrives later. Android uses a single thread and
// publishes the full list; while the first query arrives, the state is ONDE_INFO.
void ondever_apps_atualizar(void);
// ONDE_* para o servico `nome`.
int  ondever_estado(const char *nome);
// Does what ondever_estado says. Returns the ONDE_* it did.
int  ondever_abrir(const char *nome);

// Exposed for the test: the key that matches a service with an app ("HBO Max" ->
// "max", "Disney+" -> "disneyplus", "Amazon Prime Video" -> "primevideo").
void ondever_chave(const char *nome, char *dst, unsigned tam);
int  ondever_casa(const char *servico, const char *app);
// For the test and for the .tpk: adds an installed app to the list.
void ondever_app_visto(const char *id, const char *nome);
void ondever_apps_limpar(void);

// Offline parser and request state; no title deep links are implied.
int ondever_extrair(const char *json, const char *country, OndeVer *out, int capacity);
enum { ONDE_SEM_PEDIDO, ONDE_BUSCANDO, ONDE_PRONTO, ONDE_FALHOU };
int ondever_status(const char *id);
#ifdef NV_SHOT_HOOKS
void ondever_shot(const char *imdb, const OndeVer *l, int n);
#endif
#endif
