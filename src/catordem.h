// The order of the home rows, as the person left it in the web app.
//
// The app already called `sync_pull_home_catalog_settings` and only COUNTED the answer: whoever organized the home
// on the phone saw the TV ignore everything. Here the answer becomes an ordered list of keys and a set of disabled
// keys, which discovery consumes at the same point where it already applied art/fileiras.txt.
//
// READ ONLY, on purpose. There is no reorder screen on native and, without one, pushing back would send the list the
// device managed to build, which is smaller than the real one whenever an addon takes time to answer, and it would
// erase the person's configuration on the other devices. The decision is locked in PLANO-CONTA-SYNC.md.
//
// THE RULE THAT MUST NOT BE FORGOTTEN: union, not replacement. The remote only knows the catalogs that existed when
// it was saved; applying the raw order DELETES the ones that appeared later. Measured on the OLED65C9 as
// `{"localItems":54,"remoteItems":43}` on every launch: 54 never matched 43, the home was rewritten and invalidated
// on every boot and never converged. That is why whoever applies it (descoberta.c) puts the remote order first,
// ignoring what does not exist locally, and keeps the unknown local ones at the END, in the order they already had.
#ifndef NV_CATORDEM_H
#define NV_CATORDEM_H

// Items of the account order, on and off. The web order has ONE item per catalog of EVERY installed addon plus the
// collections: Xperience alone declares 606, and the account of #255 went past 768, the old ceiling. What lay beyond
// it lost its position AND its "off" state: a folder catalog turned off on the web came back as a loose row on the
// TV. Going past the ceiling is now reported in the log.
#define CATORD_MAX   2048
#define CATORD_CHAVE 192

// Reads the raw RPC answer. Accepts `[{"settings_json":{...}}]`, the bare object, and both forms of the blob (modern
// with `items[]`, legacy with arrays of keys). Returns 1 when what was read CHANGES what was already applied: the only
// case where it is worth rebuilding the home; an answer equal to the previous round's cannot cost a rebuild on every
// sync cycle.
//
// Missing configuration preserves the current state. Explicit empty items or
// legacy arrays clear remote configuration while preserving local TV choices.
int catordem_ler(const char *respostaJson);
unsigned catordem_revisao(void);

int         catordem_tem_ordem(void);
int         catordem_n(void);
const char *catordem_chave(int i);        // "" fora da faixa

// 1 when the account turned this row off. Checks BOTH keys like the web: the short one
// (<addonId>_<tipo>_<catalogoId>) and the disabling one, which carries the base URL and the catalog name.
int catordem_oculta(const char *chave, const char *chaveDesativar);

// THE RULE, in one place. Receives the local keys in the order they already were and writes to `saida` their INDEXES
// in the final order: first those the remote knows, in the remote's order; then all the others, at the end, in the
// original order. Nothing is discarded: the returned count is always `nLocais` (limited by `max`), and a remote key
// that does not exist locally does not get in.
//
// Returns how many indexes it wrote. Without a remote order, it is the identity.
int catordem_unir(const char *const *locais, int nLocais, int *saida, int max);

// The two booleans of the blob. `tem_*` answers whether the key EXISTED: absent is not `false`, and it means
// "keep what is on the TV".
int catordem_tem_ocultar_nao_lancados(void);
int catordem_ocultar_nao_lancados(void);
int catordem_tem_ocultar_sublinhado(void);
int catordem_ocultar_sublinhado(void);

// Forgets the configuration read. Call it on logout together with the rest: the home order belongs to whoever left.
void catordem_esquecer(void);

#endif
