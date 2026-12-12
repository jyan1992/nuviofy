// Where the app records what belongs to the USER: session, active profile, sync cache.
//
// Until now ajustes.c and catalogo.c recorded inside dirArte, the PACKAGE folder.
// In developer mode that works, so it went unnoticed; in an actually installed app
// the package folder is the wrong place, and it is the same for everyone who uses
// the device. With login, writing there would mean one person's session inside
// another person's app.
//
// The folder is DISCOVERED, not guessed: there is no reliable public documentation
// of where a NATIVE webOS app may write, and a wrong fixed path turns "saved
// nothing" into a silent defect: the app opens, looks logged in, and on the next
// start has forgotten everything with no message. The probe really tries to write
// to each candidate and logs which one won.
#ifndef NV_DADOS_H
#define NV_DADOS_H

// Chooses the folder. `dirArte` comes in as the LAST resort (it is today's
// behavior, and it is better than saving nothing). Called once, at startup.
void dados_iniciar(const char *dirArte);

// Diagnostico 1x/sessao apos 5 s e poda de caches em fio nativo, fora do desenho.
void dados_espaco_iniciar(const char *dirArte);

// Chosen folder, with no slash at the end. Never NULL after dados_iniciar; it can
// be "" if no candidate accepted writing: in that case writing is a no-op and the
// log already said why.
const char *dados_dir(void);

// Builds `dados_dir()/nome` into `dst`. Returns dst, or NULL if there is no folder.
char *dados_caminho(char *dst, unsigned tam, const char *nome);

// Writes `conteudo` to `nome` atomically (temporary + rename). 1 if it worked.
// Atomic because losing the session to a half-written file is exactly the kind of
// defect that only shows up on someone else's device.
int dados_gravar(const char *nome, const char *conteudo);
// Same write, but the flush to IndexedDB may wait: it is the 15 s clock instead of
// the 700 ms one. Only for RE-OBTAINABLE content (cursor position, image cache).
// User data still goes through dados_gravar.
int dados_gravar_leve(const char *nome, const char *conteudo);

// Reads `nome` whole into a new NUL-terminated buffer (freed by the caller).
char *dados_ler(const char *nome);

int dados_apagar(const char *nome);

// Flushes to persistent storage what has been written since the last flush. On
// webOS and on Mac it does nothing: there fopen already wrote to disk. On the Tizen
// target the file lives in IndexedDB and only goes there from here.
//
// Call from the MAIN LOOP, once per frame, not from a worker thread. The function
// decides by itself IF it is time to flush: almost every frame it costs one read of
// two integers and returns. See the policy in dados.c.
void dados_sincronizar(void);

// Startup after two openings without a first frame: conservative mode, without
// erasing IndexedDB. The on-demand art search remains available.
int dados_modo_recuperacao(void);
int dados_sync_pendente(void);
int dados_sync_em_recuo(void);

// Says that someone wrote to the file system from OUTSIDE dados_gravar. `leve` = 1
// for re-obtainable content (the image cache of tex_cache.c), which does not deserve
// a flush of its own: losing the last poster downloaded costs a download, losing the
// session costs a QR login.
void dados_marcar_sujo(int leve);

// FLUSH NOW, without the minimum 700 ms wait between two flushes. For what cannot
// stay only in MEMFS, not even one frame more than necessary: the just-written
// session (sessao.c). If a flush is already in flight, the next one goes out on the
// first frame after it confirms. Whoever flushes is still dados_sincronizar, in the
// main loop.
void dados_sincronizar_logo(void);

// FILE SYSTEM LOCK, for whoever writes from outside this module.
//
// It only does something on the Tizen target, and there it is not optional: the
// WASM "file system" is a JavaScript structure shared between the workers and is
// NOT safe between threads. See the long note in dados.c: the symptom of ignoring
// this was the whole app FREEZING, with no error at all. It wraps only the WRITES
// and removals; concurrent reads with the flush are safe, and locking the image
// decode (30 ms) would serialize the decode threads for nothing.
void dados_fs_travar(void);
void dados_fs_liberar(void);

// Flush telemetry, for the main.c frame line: how many flushes since the last
// report and the SYNCHRONOUS cost of the worst one in ms. Without this there is no
// way to tell "the spike disappeared" from "the spike moved place".
extern int    dados_desc_n;
extern double dados_desc_ms;
extern int    dados_sync_sucessos;
extern int    dados_sync_falhas;
void dados_desc_zerar(void);

// STABLE identifier of this installation, generated on first run and stored. The
// web sync sends it in `p_origin_client_id` so the server does not return to the
// device the write it has just made itself. Without a stable id, every start looks
// like a new device and the echo comes back.
const char *dados_cliente_id(void);
// Hardware identity for account device settings; survives app-data removal.
// Empty when unavailable: never fall back to model or an installation UUID.
const char *dados_aparelho_id(void);

// New UUID v4 on each call. MEASURED against the server: the RPC
// start_tv_login_session refuses with "Invalid device nonce" any nonce that is not
// a UUID; an own identifier, even a unique one, does not pass.
void dados_uuid(char *dst, unsigned tam);

// EXIT ON TIZEN (issue #120). On webOS and Mac none of this has any effect.
//
// dados_despedida_ler: how the PREVIOUS session ended, via localStorage (synchronous,
// survives the death of the process): 1 = clean exit by the app, 2 = the page was
// hidden (the TV closed the app in the background), 0 = no farewell. Erases on
// reading and arms the visibility listener of this session. dados_despedida_fim:
// records this session's clean exit.
int  dados_despedida_ler(void);
void dados_despedida_fim(void);
// Flushes the IDBFS and only then closes the app (tizen...exit) in the IndexedDB
// callback, capped at 3 s. Call at the end of main, in place of the direct exit.
void dados_descarregar_e_sair(void);

#endif

// Indicates a configured backend: IDBFS mounted on Tizen; on the native targets, a
// directory that passed a real write probe. The IDBFS flush results are separate
// telemetry (dados_sync_sucessos/falhas).
int dados_persistente(void);
