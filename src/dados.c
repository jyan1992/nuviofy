// A medicao inclui torrents esparsos >2 GB nos ARM de 32 bits (#297).
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#include "app_id.h"
#include "dados.h"
#include "androidcache.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#ifndef __EMSCRIPTEN__
#include <ifaddrs.h>
#include <sys/socket.h>
#ifdef __APPLE__
#include <net/if_dl.h>
#else
#include <netpacket/packet.h>
#endif
#endif

#ifndef __EMSCRIPTEN__
static void espacoGravado(const char *nome);
#endif

#if defined(__EMSCRIPTEN__) || defined(NV_DADOS_TEST)
static volatile int sujo, sujoLeve;
// Pedido de descarga sem a espera minima (dados_sincronizar_logo).
static volatile int urgente;
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

// PERSISTENCE ON THE TIZEN TARGET: IDBFS, not the default file system.
//
// The file system that Emscripten mounts by default (MEMFS) lives in the
// page's memory and DIES ON EVERY RELOAD. With it the app saves the session, says
// "[dados] gravando em ...", and on the next start has forgotten everything: the same
// silent defect that the dados.h header describes for webOS, with another
// cause. Worse here than there: each forgetting forces the QR login again,
// and each login consumes the server's quota.
//
// IDBFS stores in IndexedDB, which survives a reload and the TV's restart. It is not
// automatic: it has to be mounted, loaded ONCE at opening (syncfs(true)) and
// written back after the changes (syncfs(false)).
EM_ASYNC_JS(int, nv_idbfs_limpar_cache_arte, (const char *ponto), {
  var dbName = UTF8ToString(ponto);
  return await new Promise(function (resolve) {
    var req;
    try { req = indexedDB.open(dbName); } catch (e) { resolve(0); return; }
    req.onerror = function () { resolve(0); };
    req.onblocked = function () { resolve(0); };
    req.onsuccess = function () {
      var db = req.result;
      if (!db.objectStoreNames || !db.objectStoreNames.contains("FILE_DATA")) {
        db.close(); resolve(0); return;
      }
      var removidos = 0, tx;
      try {
        tx = db.transaction(["FILE_DATA"], "readwrite");
        var store = tx.objectStore("FILE_DATA");
        var cursorReq = store.openKeyCursor();
        cursorReq.onsuccess = function () {
          var cursor = cursorReq.result;
          if (!cursor) return;
          var path = cursor.key;
          // Literal guard of directory and file directly in cache/. This DB
          // also stores the session and preferences; no other key is touched.
          if (typeof path === "string" && path.indexOf("/nuvio/cache/") === 0 &&
              path.indexOf("/", 13) < 0 && /[.](jpe?g|png|webp|gif|avif)$/i.test(path)) {
            store.delete(path); removidos++;
          }
          cursor.continue();
        };
        tx.oncomplete = function () { db.close(); resolve(removidos); };
        tx.onerror = tx.onabort = function () { db.close(); resolve(0); };
      } catch (e) { db.close(); resolve(0); }
    };
  });
});

EM_ASYNC_JS(int, nv_idbfs_montar, (const char *ponto, int nArte), {
  var caminho = UTF8ToString(ponto);
  // Repeated failures switch the session to recovery, but never delete the
  // /nuvio database: it holds the account, configuration, catalog and the user's progress.
  Module.nvRecoveryMode = !!window.__nvModoRecuperacao;
  if (Module.nvRecoveryMode) {
    var msg = "[arranque] recovery ativo; " + nArte +
              " legacy art file(s) removed, personal data kept";
    if (window.__nvDiag) window.__nvDiag(msg); else console.log(msg);
  }
  try {
    FS.mkdirTree(caminho);
    FS.mount(IDBFS, {}, caminho);
  } catch (e) {
    // EBUSY = already mounted (a second call is not an error).
    if (!e || e.errno !== 16) { return 0; }
  }
  return await new Promise(function (r) {
    FS.syncfs(true, function (err) { r(err ? 0 : 1); });
  });
});

// FLUSH WITHOUT WAITING FOR IndexedDB.
//
// The previous version was EM_ASYNC_JS and the main loop stayed suspended until
// the IndexedDB transaction confirmed. MEASURED in Chrome, with the account syncing
// and the home downloading art: isolated spikes of 100 ms (which is the CEILING of the dt clamp
// in main.c: the real spike is larger) and two whole 3 s windows dropping
// to 11.7 and 15.7 FPS, against 120 FPS and a worst frame of 10 ms the rest of the time.
//
// The costly part is NOT the file system work. FS.syncfs walks the tree, reads
// the contents of the changed files and hands everything to IndexedDB
// SYNCHRONOUSLY; only then does it wait for the transaction to confirm. That wait is most of
// the 100 ms, and it does not need to happen inside the frame: when the call
// returns, the data has already left MEMFS and is with the browser.
//
// The in-flight flag exists because two simultaneous syncfs calls reconcile the same
// tree against the same database: the second sees a state that the first is still
// writing.
EM_JS(void, nv_idbfs_gravar, (int tipo), {
  Module.nvSyncEmVoo = 1;
  Module.nvSyncTipo = tipo;
  Module.nvSyncResultado = 0;
  try {
    FS.syncfs(false, function (err) {
      Module.nvSyncEmVoo = 0;
      Module.nvSyncResultado = err ? -1 : 1;
      (Module.nvSyncResultados || (Module.nvSyncResultados = [])).push({ resultado: err ? -1 : 1, tipo: tipo });
      if (err) {
        Module.nvSyncFalhasTentativa = (Module.nvSyncFalhasTentativa || 0) + 1;
        var atraso = Math.min(30000, 500 * Math.pow(2, Math.min(6, Module.nvSyncFalhasTentativa - 1)));
        Module.nvSyncPodeEm = Date.now() + atraso;
        out("[dados] syncfs falhou; nova tentativa em " + atraso + " ms: " + err);
      } else {
        Module.nvSyncFalhasTentativa = 0;
        Module.nvSyncPodeEm = 0;
      }
    });
  } catch (e) {
    Module.nvSyncEmVoo = 0;
    Module.nvSyncResultado = -1;
    (Module.nvSyncResultados || (Module.nvSyncResultados = [])).push({ resultado: -1, tipo: tipo });
    Module.nvSyncFalhasTentativa = (Module.nvSyncFalhasTentativa || 0) + 1;
    var atraso = Math.min(30000, 500 * Math.pow(2, Math.min(6, Module.nvSyncFalhasTentativa - 1)));
    Module.nvSyncPodeEm = Date.now() + atraso;
    out("[dados] syncfs lancou; nova tentativa em " + atraso + " ms: " + e);
  }
});

EM_JS(int, nv_idbfs_em_voo, (), { return Module.nvSyncEmVoo ? 1 : 0; });
EM_JS(int, nv_idbfs_pode_gravar, (), { return !Module.nvSyncPodeEm || Date.now() >= Module.nvSyncPodeEm; });
EM_JS(int, nv_idbfs_resultado, (), {
  var fila = Module.nvSyncResultados || [], r = fila.shift();
  if (!r) return 0;
  Module.nvSyncTipoResultado = r.tipo;
  Module.nvSyncResultado = fila.length ? fila[fila.length - 1].resultado : 0;
  return r.resultado;
});

// EXIT SAFETY NET. The periodic flush covers the app running; it does not
// cover the frame that will never exist. When the page is hidden the
// requestAnimationFrame STOPS, so the main loop stops with it and the most
// recent write would stay only in MEMFS: which dies with the page. Leaving the app on the TV and
// reloading in the browser both pass through here, and losing the session at that
// point forces the QR login again.
//
// There is no way to take the C mutex from a JS event listener. The
// `ocupado` counter says how many threads are INSIDE the lock; waiting a few
// milliseconds for it is invisible on a page that is disappearing, and the
// alternative: a syncfs concurrent with a thread's write: is exactly the
// silent freeze described in the lock's note, below.
EM_JS(void, nv_idbfs_rede_de_seguranca, (int *ocupado), {
  if (Module.nvSaidaArmada) return;
  Module.nvSaidaArmada = 1;
  var idx = ocupado >> 2;
  var descarregar = function () {
    var t = Date.now();
    while (Atomics.load(HEAP32, idx) !== 0 && Date.now() - t < 50) {}
    // A flush is already in flight: its data has already been handed to IndexedDB,
    // and starting another on top is the case the flag exists to prevent.
    if (Module.nvSyncEmVoo || Atomics.load(HEAP32, idx) !== 0) return;
    nv_idbfs_gravar(1);
  };
  addEventListener("pagehide", descarregar);
  // 'hidden' is what arrives when leaving the app on the TV; 'pagehide' may not come at all.
  addEventListener("visibilitychange", function () {
    if (document.visibilityState === "hidden") descarregar();
  });
});

// EXIT ONLY AFTER IndexedDB CONFIRMS (issue #120).
//
// Going back to the home ended like this: app_encerrar cleared the live session
// mark (dados_apagar only marks `sujo`), and main.c called
// tizen...exit() IN THE SAME TASK. No frame after that runs
// dados_sincronizar, and even the safety net above would not save it: the
// FS.syncfs(false) of this Emscripten version first reads the REMOTE set
// through an IndexedDB cursor (libidbfs.js, getRemoteSet) and only then writes: all
// asynchronous. The process died before, the mark stayed in IndexedDB and the next opening
// said "the previous session did not say goodbye": the send-record card on EVERY start,
// with the app closed the right way.
//
// Here: no thread waits inside the lock and no flush is in flight, it flushes, and
// only in the callback does it exit. 3 s ceiling: a TV that does not respond still closes.
// `Module.nvSair` exists so the test can swap the TV's exit for a flag.
EM_JS(void, nv_idbfs_descarregar_e_sair, (int *ocupado), {
  var idx = ocupado >> 2, feito = false;
  var sair = function () {
    if (feito) return;
    feito = true;
    try {
      if (Module.nvSair) Module.nvSair();
      else tizen.application.getCurrentApplication().exit();
    } catch (e) {}
  };
  setTimeout(sair, 3000);
  (function tentar() {
    if (feito) return;
    if (Module.nvSyncEmVoo || Atomics.load(HEAP32, idx) !== 0) { setTimeout(tentar, 20); return; }
    Module.nvSyncEmVoo = 1;
    try {
      FS.syncfs(false, function () { Module.nvSyncEmVoo = 0; sair(); });
    } catch (e) { Module.nvSyncEmVoo = 0; sair(); }
  })();
});

// THE GOODBYE IN localStorage, and not in IDBFS (issue #120).
//
// localStorage.setItem is SYNCHRONOUS: when it returns, the value is already with
// the browser: it does not depend on a transaction the TV may not let finish.
// Startup reads and DELETES; the clean exit writes "fim"; the hidden page writes
// "oculto" and the return to the screen erases it. In the Samsung records with "did not
// say goodbye" no mark carried ultimo=oculto: SDL_WINDOWEVENT_HIDDEN is only
// handled on the next frame, and with the page hidden that frame does not exist.
EM_JS(void, nv_despedida_armar, (void), {
  if (Module.nvDespedidaArmada) return;
  Module.nvDespedidaArmada = 1;
  document.addEventListener("visibilitychange", function () {
    try {
      var v = localStorage.getItem("nv-despedida");
      if (document.visibilityState === "hidden") { if (v !== "fim") localStorage.setItem("nv-despedida", "oculto"); }
      else if (v === "oculto") localStorage.removeItem("nv-despedida");
    } catch (e) {}
  });
});

// Marked by whoever writes, consumed by dados_sincronizar in the drawing loop.
//
// Writing inside dados_gravar would be the obvious choice and is WRONG: dados_gravar is
// called from worker threads, and the flush has to leave from ONE place only so it
// can be grouped and counted. The main loop collects it.
//
// Two flags, not one: the image cache dirties on EVERY frame while the
// home scrolls, and with one flag alone it would drag the session's cadence over to
// its own: or the reverse, one flush per frame, which is exactly the defect
// this function exists to remove.
static int idbfsMontado = 0;

// Minimum wait between two flushes of USER data. The synchronous tree walk costs almost the
// same whether one file or thirty changed, so grouping the burst of writes from a sync
// cycle (profiles, progress, addons, collections) into a single flush turns ten walks into one. 700 ms is short
// enough that the exit safety net is almost never the only thing
// between the write and IndexedDB.
#define NV_DESC_MIN_MS   700.0
// Also the image cache on its own. Re-obtainable content does not pay for a flush
// by itself; when the user writes anything, it rides along.
#define NV_DESC_LEVE_MS  15000.0
static double ultimaDesc;

// FILE SYSTEM LOCK, and only on the Tizen target.
//
// On webOS and on the Mac each thread opens its own FILE* and the kernel resolves it. On WASM the
// "file system" is a JavaScript data structure shared between the
// workers, and it is NOT thread-safe: two threads writing at the same time,
// or one thread writing while the main loop runs syncfs, corrupt the state.
//
// MEASURED: with the sync thread writing 169 collections and the 19 KB settings blob
// while the main loop flushed to IndexedDB, the app FROZE: the log
// stopped at 37 lines and the frame counter never printed again. There was no
// error, no exception: it just stopped.
static pthread_mutex_t dadosTrava = PTHREAD_MUTEX_INITIALIZER;
// How many threads are INSIDE the lock. It exists for JS, which has no way to take
// a pthread_mutex_t: it is the only way for the exit safety net to know that it
// cannot call syncfs now.
static volatile int fsOcupado;
#define NV_FS_TRAVAR()   do { pthread_mutex_lock(&dadosTrava); \
                              __atomic_add_fetch(&fsOcupado, 1, __ATOMIC_SEQ_CST); } while (0)
#define NV_FS_LIBERAR()  do { __atomic_sub_fetch(&fsOcupado, 1, __ATOMIC_SEQ_CST); \
                              pthread_mutex_unlock(&dadosTrava); } while (0)
#elif defined(NV_DADOS_TRAVA_TESTE)
// THE SAME LOCK ON THE MAC, for testing: without it, locking twice on the same thread
// (dados_fs_travar + dados_gravar, which locks internally) passes on the host and
// freezes only the Samsung: issue #113, diagnosis for 1.4.2. Here the
// second lock on the same thread aborts instead of waiting forever.
#include <errno.h>
static pthread_mutex_t dadosTrava = PTHREAD_ERRORCHECK_MUTEX_INITIALIZER;
static void nvTravaTeste(void) {
  if (pthread_mutex_lock(&dadosTrava) == EDEADLK) {
    fprintf(stderr, "[dados] TRAVA DUPLA no mesmo fio: no Tizen isto congela o app\n");
    abort();
  }
}
#define NV_FS_TRAVAR()   nvTravaTeste()
#define NV_FS_LIBERAR()  pthread_mutex_unlock(&dadosTrava)
#else
#define NV_FS_TRAVAR()   ((void)0)
#define NV_FS_LIBERAR()  ((void)0)
#endif

// Outside the #ifdef: main.c prints these numbers on every target, and on webOS and on the
// Mac they stay at zero because there is no flush to do.
int    dados_desc_n;
double dados_desc_ms;
void dados_desc_zerar(void) { dados_desc_n = 0; dados_desc_ms = 0.0; }
int    dados_sync_sucessos;
int    dados_sync_falhas;

#if defined(__EMSCRIPTEN__) || defined(NV_DADOS_TEST)
static void dados_sync_aplicar_resultado(int resultado, int tipo) {
  if (resultado > 0) dados_sync_sucessos++;
  else if (resultado < 0) {
    dados_sync_falhas++;
    if (tipo == 2) sujoLeve = 1;
    else sujo = 1;
  }
}
#endif

void dados_fs_travar(void)  { NV_FS_TRAVAR(); }
void dados_fs_liberar(void) { NV_FS_LIBERAR(); }

void dados_marcar_sujo(int leve) {
#ifdef __EMSCRIPTEN__
  if (leve) sujoLeve = 1; else sujo = 1;
#else
  (void)leve;
#endif
}

void dados_sincronizar_logo(void) {
#if defined(__EMSCRIPTEN__) || defined(NV_DADOS_TEST)
  sujo = 1;
  urgente = 1;
#endif
}

static char dir[512];
static char clienteId[64];

// Tries to create the folder and write to it. Creating is not enough: at several points in the
// device's file system mkdir passes and open fails later, and a test that only looks at mkdir
// would pick a folder where nothing is written.
static int serve(const char *candidato) {
  char teste[600];
  FILE *f;
  if (!candidato || !*candidato) return 0;
  mkdir(candidato, 0755);   // already existing is not an error for what matters here
  snprintf(teste, sizeof teste, "%s/.escrita", candidato);
  f = fopen(teste, "w");
  if (!f) return 0;
  if (fputs("ok\n", f) < 0) { fclose(f); return 0; }
  if (fclose(f) != 0) return 0;
  remove(teste);
  return 1;
}

void dados_iniciar(const char *dirArte) {
  char lar[512], envLar[512], arteLar[512];
  int isolado = strcmp(NV_APP_ID, NV_APP_ID_PRODUCTION) != 0;
  const char *env = getenv("NUVIO_DADOS");
  const char *home = getenv("HOME");
  const char *candidatos[5];
  int n = 0, i;

#ifdef __EMSCRIPTEN__
  // First candidate, and not just one more in the queue: in the browser all the other
  // paths exist and accept writes (MEMFS accepts everything), so any one of them
  // would "win" the probe and the write would be lost on the next reload without
  // a single log line.
  int nArte = 0;
  if (EM_ASM_INT({ return !!window.__nvModoRecuperacao; }))
    nArte = nv_idbfs_limpar_cache_arte("/nuvio");
  if (nv_idbfs_montar("/nuvio", nArte)) {
    candidatos[n++] = "/nuvio";
    idbfsMontado = 1;
    nv_idbfs_rede_de_seguranca((int *)&fsOcupado);
  } else {
    // THIS LINE SCROLLED ON THE PANEL and the defect was something else.
    //
    // Without IDBFS nothing persists: Trakt reauthenticates on every opening, progress
    // is not saved and the sync has nothing to push: the three symptoms the owner
    // reported together. And the widget runs from a file:// origin (the error traces
    // show file:///index.js), where Chromium BLOCKS IndexedDB; so this
    // is an expected failure on this target, not an accident.
    //
    // That is why the state now also comes out in the 3 s report, where it did not scroll:
    // a state like this has to be visible all the time, not once at startup.
    printf("[dados] IDBFS NAO MONTOU: nada persiste — Trakt, progresso e sync\n"
           "        morrem ao fechar. Origem file:// bloqueia IndexedDB.\n");
  }
#endif
  if (env && *env) {
    if (!isolado) candidatos[n++] = env;
    else {
      int size = snprintf(envLar, sizeof envLar, "%s/%s", env, NV_APP_ID);
      if (size > 0 && size < (int)sizeof envLar) candidatos[n++] = envLar;
    }
  }
  if (home && *home) {
    int size = snprintf(lar, sizeof lar, isolado ? "%s/.%s" : "%s/.nuvio", home, NV_APP_ID);
    if (size > 0 && size < (int)sizeof lar) candidatos[n++] = lar;
  }
  // The debug package never probes or reads the production developer folder.
  candidatos[n++] = isolado ? "/media/developer/temp/" NV_APP_ID : "/media/developer/temp/nuvio";
  if (dirArte && *dirArte) {
    if (!isolado) candidatos[n++] = dirArte;
    else {
      int size = snprintf(arteLar, sizeof arteLar, "%s/.%s", dirArte, NV_APP_ID);
      if (size > 0 && size < (int)sizeof arteLar) candidatos[n++] = arteLar;
    }
  }

  for (i = 0; i < n; i++) {
    if (serve(candidatos[i])) {
      snprintf(dir, sizeof dir, "%s", candidatos[i]);
      printf("[dados] gravando em %s\n", dir);
      fflush(stdout);
      return;
    }
    printf("[dados] recusou %s\n", candidatos[i]);
  }
  dir[0] = 0;
  printf("[dados] NENHUMA pasta gravavel: sessao e ajustes nao vao sobreviver "
         "ao proximo arranque\n");
  fflush(stdout);
}

const char *dados_dir(void) { return dir; }

int dados_modo_recuperacao(void) {
#ifdef __EMSCRIPTEN__
  return EM_ASM_INT({ return Module.nvRecoveryMode ? 1 : 0; });
#else
  return 0;
#endif
}

int dados_sync_pendente(void) {
#ifdef __EMSCRIPTEN__
  return nv_idbfs_em_voo();
#else
  return 0;
#endif
}

int dados_sync_em_recuo(void) {
#ifdef __EMSCRIPTEN__
  return EM_ASM_INT({ return Module.nvSyncFalhasTentativa && Module.nvSyncPodeEm && Date.now() < Module.nvSyncPodeEm; });
#else
  return 0;
#endif
}

void dados_sincronizar(void) {
#ifdef __EMSCRIPTEN__
  double agora, espera, custo;
  int resultado, tipo;
  if (!idbfsMontado) return;
  while ((resultado = nv_idbfs_resultado()) != 0) {
    // Callback finished: success and failure only enter telemetry now. On
    // failure, re-arms the class that was in flight.
    int tipoResultado = EM_ASM_INT({ return Module.nvSyncTipoResultado || 0; });
    dados_sync_aplicar_resultado(resultado, tipoResultado);
  }
  if (!sujo && !sujoLeve) return;
  agora = emscripten_get_now();
  // URGENT ONLY SKIPS THE MINIMUM WAIT, not the flush in flight nor the back-off after a
  // failure just below. The session written at login waited its turn like any
  // file: 700 ms after the previous flush, plus whatever was in flight.
  // MEASURED on the app (24/09, write -> record in IndexedDB, dados_gravar files):
  // 23 to 774 ms. If the page dies in that interval (it froze, the TV closed the app) the
  // login stays only in MEMFS and the next opening asks for a QR.
  espera = urgente ? 0.0 : sujo ? NV_DESC_MIN_MS : NV_DESC_LEVE_MS;
  if (agora - ultimaDesc < espera) return;
  if (nv_idbfs_em_voo()) return;
  if (!nv_idbfs_pode_gravar()) return;
  // Clearing BEFORE calling, and not after, is what guarantees that no write
  // is lost: whoever writes during the walk has either already entered it (and the flag
  // goes back to 1 for an extra flush, harmless) or is blocked on the lock
  // and will be caught by the next one. The costly mistake would be the reverse: clearing afterwards would erase
  // the mark of a write that the walk did not see.
  tipo = sujo ? 1 : 2;
  sujo = 0; sujoLeve = 0; urgente = 0;
  ultimaDesc = agora;
  // The lock covers the SYNCHRONOUS part of syncfs, which is where the tree is read.
  NV_FS_TRAVAR();
  nv_idbfs_gravar(tipo);
  NV_FS_LIBERAR();
  custo = emscripten_get_now() - agora;
  dados_desc_n++;
  if (custo > dados_desc_ms) dados_desc_ms = custo;
#endif
}

char *dados_caminho(char *dst, unsigned tam, const char *nome) {
  if (!dir[0] || !nome || !*nome) return NULL;
  const char *base = dir;
#ifdef NV_ANDROID
  if (nv_android_cache_name(nome)) base = nv_android_cache_dir();
#endif
  if (!base[0]) return NULL;
  snprintf(dst, tam, "%s/%s", base, nome);
  return dst;
}

// A WRITE THAT DOES NOT DESERVE A FLUSH OF ITS OWN.
//
// `leve` chooses between the two clocks at the top of this file: 700 ms for user
// data, 15 s for re-obtainable content. The difference shows on the Samsung TV
// and not on the LG, because on WASM the flush is FS.syncfs and it costs 30 to 52 ms
// SYNCHRONOUSLY: measured on the device of the #21 reporter, one flush per report
// window while they only moved the focus around.
//
// The home screen's position was the trigger: it is written when the focus rests, and it went
// through the 700 ms path. Moving around the home turned into one flush per move.
// A cursor position is re-obtainable: losing it when the app closes costs one scroll,
// against 30-52 ms of frozen frame at every step.
static int gravarInterno(const char *nome, const char *conteudo, int leve) {
  char caminho[600], tmp[600];
  FILE *f;
  size_t n;
  if (!dados_caminho(caminho, sizeof caminho, nome)) return 0;
  snprintf(tmp, sizeof tmp, "%s.tmp", caminho);
  NV_FS_TRAVAR();
  f = fopen(tmp, "w");
  if (!f) { NV_FS_LIBERAR(); return 0; }
  n = conteudo ? strlen(conteudo) : 0;
  if (n && fwrite(conteudo, 1, n, f) != n) { fclose(f); remove(tmp); NV_FS_LIBERAR(); return 0; }
  // Progress must survive power loss, including the directory entry rename.
#ifndef __EMSCRIPTEN__
  // Casa (2026-12-18): the session too: a refresh rotates the refresh token and the old one stops working on the
  // server, so a sessao.txt lost to a power cut right after a renewal logged the person out at the next start.
  int durable = !strcmp(nome, "progresso.txt") || !strcmp(nome, "sessao.txt");
  if (durable && (fflush(f) != 0 || fsync(fileno(f)) != 0)) {
    fclose(f); remove(tmp); NV_FS_LIBERAR(); return 0;
  }
#endif
  if (fclose(f) != 0) { remove(tmp); NV_FS_LIBERAR(); return 0; }
  if (rename(tmp, caminho) != 0) { remove(tmp); NV_FS_LIBERAR(); return 0; }
#ifndef __EMSCRIPTEN__
  if (durable) {
    int fd = open(dir, O_RDONLY | O_DIRECTORY);
    int ok = fd >= 0 && fsync(fd) == 0;
    if (fd >= 0) close(fd);
    if (!ok) { NV_FS_LIBERAR(); return 0; }
  }
#endif
  NV_FS_LIBERAR();
#ifdef __EMSCRIPTEN__
  if (leve) sujoLeve = 1; else sujo = 1;
#else
  (void)leve;
#endif
  return 1;
}

int dados_gravar(const char *nome, const char *conteudo) {
  return gravarInterno(nome, conteudo, 0);
}

int dados_gravar_leve(const char *nome, const char *conteudo) {
  int ok = gravarInterno(nome, conteudo, 1);
#ifndef __EMSCRIPTEN__
  if (ok) espacoGravado(nome);
#endif
  return ok;
}

char *dados_ler(const char *nome) {
  char caminho[600];
  FILE *f;
  long n;
  char *buf;
  if (!dados_caminho(caminho, sizeof caminho, nome)) return NULL;
  NV_FS_TRAVAR();
  f = fopen(caminho, "rb");
  if (!f) { NV_FS_LIBERAR(); return NULL; }
#ifdef NV_ANDROID
  if (nv_android_cache_name(nome)) nv_android_cache_touch(caminho);
#endif
  fseek(f, 0, SEEK_END);
  n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n < 0) { fclose(f); NV_FS_LIBERAR(); return NULL; }
  buf = (char *)malloc((size_t)n + 1);
  if (!buf) { fclose(f); NV_FS_LIBERAR(); return NULL; }
  n = (long)fread(buf, 1, (size_t)n, f);
  fclose(f);
  NV_FS_LIBERAR();
  buf[n] = 0;
  return buf;
}

int dados_apagar(const char *nome) {
  char caminho[600];
  if (!dados_caminho(caminho, sizeof caminho, nome)) return 0;
  NV_FS_TRAVAR();
  if (remove(caminho) != 0) { NV_FS_LIBERAR(); return 0; }
  NV_FS_LIBERAR();
#ifdef __EMSCRIPTEN__
  sujo = 1;
#endif
  return 1;
}

void dados_uuid(char *dst, unsigned tam) {
  static const char *hex = "0123456789abcdef";
  static int semeado;
  int i;
  if (tam < 37) { if (tam) dst[0] = 0; return; }
  if (!semeado) {
    srand((unsigned)time(NULL) ^ (unsigned)getpid() ^ (unsigned)(size_t)dst);
    semeado = 1;
  }
  for (i = 0; i < 36; i++) {
    if (i == 8 || i == 13 || i == 18 || i == 23) { dst[i] = '-'; continue; }
    if (i == 14) { dst[i] = '4'; continue; }              // versao
    if (i == 19) { dst[i] = hex[8 + (rand() & 3)]; continue; }  // variante
    dst[i] = hex[rand() & 15];
  }
  dst[36] = 0;
}

const char *dados_aparelho_id(void) {
  static char id[64];
  if (id[0]) return id;
  const char *raw = getenv("NUVIO_DEVICE_ID");
  char hardware[128] = "";
#ifndef __EMSCRIPTEN__
  if (!raw || !*raw) {
    // Native TV network interfaces survive uninstall. Prefer wired over Wi-Fi;
    // enumerate interfaces, not currently connected routes.
    struct ifaddrs *list = NULL;
    char best[64] = "";
    if (!getifaddrs(&list)) {
      for (struct ifaddrs *p = list; p; p = p->ifa_next) {
        if (!p->ifa_addr || !p->ifa_name || !strncmp(p->ifa_name, "lo", 2)) continue;
        const unsigned char *mac = NULL;
#ifdef __APPLE__
        if (p->ifa_addr->sa_family == AF_LINK) {
          struct sockaddr_dl *a = (struct sockaddr_dl *)p->ifa_addr;
          if (a->sdl_alen == 6) mac = (const unsigned char *)LLADDR(a);
        }
#else
        if (p->ifa_addr->sa_family == AF_PACKET) {
          struct sockaddr_ll *a = (struct sockaddr_ll *)p->ifa_addr;
          if (a->sll_halen == 6) mac = a->sll_addr;
        }
#endif
        if (!mac || !(mac[0] | mac[1] | mac[2] | mac[3] | mac[4] | mac[5])) continue;
        if (!best[0] || strcmp(p->ifa_name, best) < 0) {
          snprintf(best, sizeof best, "%s", p->ifa_name);
          snprintf(hardware, sizeof hardware, "%02x%02x%02x%02x%02x%02x",
                   mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        }
      }
      freeifaddrs(list);
    }
    raw = hardware;
  }
#else
  (void)hardware;
#endif
  if (!raw || !*raw) return "";
  // Opaque identifier, never upload/log the raw DUID, Android ID or MAC.
  unsigned long long h = 1469598103934665603ULL;
  for (; *raw; raw++) { h ^= (unsigned char)*raw; h *= 1099511628211ULL; }
  snprintf(id, sizeof id, "device-%016llx", h);
  return id;
}

const char *dados_cliente_id(void) {
  char *lido;
  if (clienteId[0]) return clienteId;

  lido = dados_ler("cliente.txt");
  if (lido) {
    char *fim = lido + strlen(lido);
    while (fim > lido && (fim[-1] == '\n' || fim[-1] == '\r' || fim[-1] == ' ')) *--fim = 0;
    if (lido[0]) snprintf(clienteId, sizeof clienteId, "%s", lido);
    free(lido);
    if (clienteId[0]) return clienteId;
  }

  // UUID v4 format because it is what the server receives from Android and the web; the
  // randomness does not need to be cryptographic: this number identifies a
  // device so it does not echo its own write, it protects nothing.
  dados_uuid(clienteId, sizeof clienteId);

  { char linha[64];
    snprintf(linha, sizeof linha, "%s\n", clienteId);
    dados_gravar("cliente.txt", linha); }
  return clienteId;
}

int dados_despedida_ler(void) {
#ifdef __EMSCRIPTEN__
  // Reads and deletes in the same call: the goodbye is valid for ONE session, the previous one.
  // This one, if it crashes, has to find the key empty.
  int r = EM_ASM_INT({
    try {
      var v = localStorage.getItem("nv-despedida") || "";
      localStorage.removeItem("nv-despedida");
      return v === "fim" ? 1 : v === "oculto" ? 2 : 0;
    } catch (e) { return 0; }
  });
  nv_despedida_armar();
  return r;
#elif defined(NV_ANDROID) || defined(NV_TPK)
  // ANDROID: same role as the Tizen localStorage, in a file. Whoever writes
  // "oculto" is NuvioActivity in onStop (Home, another app, TV off: Android kills the
  // process later, with no clean exit) and erases it in onStart. Without
  // this every return through Home counted as a crash and the safe mode undid the
  // settings in proof (TCL Smart TV Pro, 30/09/2026).
  // .tpk (native Samsung): whoever writes "oculto" is tpkdesp.c, through the lines of the
  // host (window hidden, pause, terminate) and through Exit/PowerOff.
  char *v = dados_ler("despedida.txt");
  int r = 0;
  if (v) { r = !strncmp(v, "fim", 3) ? 1 : !strncmp(v, "oculto", 6) ? 2 : 0; free(v); }
  dados_apagar("despedida.txt");
  return r;
#else
  return 0;
#endif
}

void dados_despedida_fim(void) {
#ifdef __EMSCRIPTEN__
  EM_ASM({ try { localStorage.setItem("nv-despedida", "fim"); } catch (e) {} });
#elif defined(NV_ANDROID) || defined(NV_TPK)
  dados_gravar("despedida.txt", "fim\n");
#endif
}

void dados_descarregar_e_sair(void) {
#ifdef __EMSCRIPTEN__
  if (idbfsMontado) { nv_idbfs_descarregar_e_sair((int *)&fsOcupado); return; }
  EM_ASM({
    try { if (Module.nvSair) Module.nvSair(); else tizen.application.getCurrentApplication().exit(); } catch (e) {}
  });
#endif
}

int dados_persistente(void) {
#ifdef __EMSCRIPTEN__
  return idbfsMontado;
#else
  return dir[0] != 0;
#endif
}

#include "espaco.inc"
