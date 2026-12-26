// Video playback on the Samsung Tizen target, through the firmware's AVPlay API.
//
// WHY A SEPARATE FILE AND NOT ANOTHER #else INSIDE video.c. video.c has 1600 lines of LS2, dlopen and libAcbAPI. None of that exists in the Samsung TV browser, and the worst part is that ALL OF IT COMPILES under emcc: Emscripten's dlfcn.h ships dlopen/dlsym stubs that return NULL without an error. The Tizen target fell into that branch by mistake, linked, started, and simply had no video, with not a single log line saying why. Now all of video.c sits inside #ifndef __EMSCRIPTEN__, and the Tizen target body is this file, following the same pattern src/rede.c already uses for the same problem (there, libcurl loaded through dlopen became XHR).
//
// THE COMPOSITION MODEL IS THE SAME AS webOS AND DOES NOT CHANGE. The video plays on a HARDWARE PLANE behind the page (the <object type="application/avplayer"> in tools/tizen-shell.html, z-index 0). The GL canvas sits on top (z-index 1) with a transparent background, and gfx_furo() writes alpha 0 over the video area to open the hole the plane shows through. Inherited consequence: glReadPixels NEVER captures the video, here as on the LG.
//
// -----------------------------------------------------------------------------
// THREAD: how this file makes sure AVPlay is only touched on the main thread
// -----------------------------------------------------------------------------
// The video_* functions are called from the frame loop AND from worker threads (the subtitle path, for example). `webapis.avplay` is an object of the page's DOM: it does NOT exist in a Web Worker's scope. An EM_JS called from a worker runs in the WORKER's JS, where `webapis` is undefined. The exception dies inside the worker, and the only symptom is that the video never starts, silently.
//
// The fix here is a SINGLE GATE: there is exactly ONE point of contact with the JS (the function nv_av below), and everyone goes through avChamar(), which checks emscripten_is_main_browser_thread() and, when not on the main thread, hands the request over with emscripten_sync_run_in_main_runtime_thread(). The request travels as a POINTER to a struct on the caller's stack. With -pthread the memory is shared, and the call is SYNCHRONOUS, so the stack is still alive when the main thread reads it. A single signature (EM_FUNC_SIG_II, "int f(int)") serves the ~15 operations, instead of one function per operation.
//
// The main thread drains this queue when it yields the frame (nv_ceder_quadro in main.c, which waits for requestAnimationFrame): as long as frames keep coming, the queue keeps draining. A worker that asks for something during an expensive frame waits at most that frame.
//
// WHY NOT MAIN_THREAD_EM_ASM, which would do the same: its body is an argument to a variadic macro, and the C preprocessor BREAKS AT THE FIRST TOP-LEVEL COMMA of the JS: an object literal, `var a = 1, b = 2`, an argument list. With a JS block this size, that is only a matter of time. EM_JS is variadic in its BODY precisely to accept commas, which is why all the JS lives in EM_JS and only the thread hand-off is done in C.
//
// WHY NOT EM_ASYNC_JS, even with -sASYNCIFY on: waiting on a promise solves nothing here. The AVPlay prepareAsync does not return a promise, it takes two callbacks. And ASYNCIFY would suspend the CALLING thread, which may be a worker, exactly where AVPlay does not exist. What is needed is to change threads, not to wait.
//
// -----------------------------------------------------------------------------
// WHAT HAS NO EQUIVALENT IN AVPlay (degrades honestly, does not invent)
// -----------------------------------------------------------------------------
//   * hdrType and Dolby Atmos: on webOS they come from the videoInfo/sourceInfo of uMS. AVPlay exposes neither. video_hdr() returns "desconhecido" and video_tem_atmos()/video_tem_dolby_vision() return 0. As a result player.c simply does NOT DRAW any badge (see player.c:1480), which is the right outcome: a missing badge is honest, while an invented badge lies to the owner exactly where they rely on it to know whether they got the good version of the file.
//   * SOURCE cropping (video_janela_fonte): DONE with setVideoRoi. This note said the opposite until 17/09, when listing webapis.avplay on the TV showed the 46 methods it really has, setVideoRoi among them. What was missing was reading the object instead of the documentation.
//   * external subtitles by URL: see video_legenda_externa.
//   * end of buffer (video_buffer_fim): AVPlay only reports a PERCENTAGE of buffering (onbufferingprogress), never a moment in time. It returns 0, which video.h already defines as "unknown".
//
// NOTHING HERE HAS BEEN RUN ON A SAMSUNG TV. There is no TV on this bench, and `webapis.avplay` does not exist in desktop Chrome. What IS verified: it compiles and links; with AVPlay absent every function fails without bringing the app down; and, against a test double of `webapis.avplay` that records calls, the opening sequence goes open -> setListener -> setDisplayMethod -> prepareAsync -> setDisplayRect -> play with the right arguments.
// NV_VIDAA: Hisense has no webapis.avplay; its video is in src/video_html5.c.
#if defined(__EMSCRIPTEN__) && !defined(NV_VIDAA)

#include "video.h"
#include "mediaurl.h"
#include "avroi.h"
#include "video_reconexao.h"
#include "linguas.h"
#include "audioescolha.h"
#include "idioma.h"
#include "marco.h"
#include "mkv.h"
#include "capmkv.h"
#include "vazao.h"
#include <SDL2/SDL.h>
#include <emscripten.h>
#include <emscripten/threading.h>
#ifndef NV_UM_FIO
#include <emscripten/proxying.h>
#endif
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <limits.h>

// ============================================================================
// THE SINGLE GATE TO THE JS
// ============================================================================
//
// One function, with a text command. The command is TEXT on purpose, not a numeric enum: it is what appears in the test double's log, and a number there would force you to look up this table to read the call sequence, which is the only test you can run without the TV.
//
// `dst`/`dstTam` are the output buffer when the operation returns data. Two rules that already cost time elsewhere in this port:
//   * the buffer comes from malloc/the C stack and the write happens AFTER, so the view (HEAPF64/HEAPU8) must be indexed at the moment of use, never kept between calls. Here this is automatic because each operation re-indexes.
//   * "estado" returns ONLY DOUBLES, ten of them, not a mixed struct. An int field in the middle would force matching offset and alignment in two languages. A vector of a single type cannot come out out of step.
EM_JS(double, nv_av, (const char *cmd, const char *txt,
                      double a, double b, double c, double d,
                      char *dst, int dstTam), {
  var op = UTF8ToString(cmd);
  var s  = txt ? UTF8ToString(txt) : "";

  // Session state, at PAGE scope. It cannot live in a module var: this same JS is also emitted into the workers' bundle, and each worker would get its own copy. Hanging it on the global object makes it clear that the only copy that counts is the main thread's, which is the only one that gets this far.
  // window, not globalThis: globalThis is Chrome 71, and the 2020 TV (Tizen 5.5) is M69. The polyfill in tools/tizen-globalthis.js would cover it, but this code does not depend on the order in which tizen.sh assembles the file.
  var G = (typeof window !== "undefined") ? window : self;
  if (!G.__nvav) {
    G.__nvav = {
      pl: null,          // referencia ao webapis.avplay
      aberto: 0,         // open() foi aceito
      tocando: 0,
      pronto: 0,         // prepareAsync terminou
      posMs: 0,
      // #147: clocks of the synchronous "estado" reads (see there).
      durMs: 0, tDur: 0, tEvento: 0, tSeek: 0, tLento: 0,
      tPos: 0,           // when posMs was read (event or getCurrentTime)
      erro: "",
      fim: 0,
      bufPct: 0,
      larg: 0, alt: 0,
      trilhas: null,     // cache de getTotalTrackInfo(), ver a nota em "prepareAsync"
      geracao: 0,        // monotonic identity of the session that installed the callbacks
      legTxt: "",        // ultimo texto do onsubtitlechange (issue #122)
      legAte: 0,         // posMs em que ele vence; 0 = ate o proximo evento
      legN: 0,           // eventos recebidos nesta sessao (diagnostico)
      rect: [0, 0, 1920, 1080]
    };
  }
  var S = G.__nvav;

  // AVPlay only exists inside the .wgt on the TV. It does NOT exist in desktop Chrome, and that is NOT A DEFECT: it is the degraded mode the app has to survive standing up.
  function pl() {
    if (S.pl) return S.pl;
    try {
      if (typeof webapis !== "undefined" && webapis && webapis.avplay) {
        S.pl = webapis.avplay;
        return S.pl;
      }
    } catch (e) {}
    return null;
  }

  // IDENTITY, ON PURPOSE: the app's coordinate space IS already what setDisplayRect wants.
  //
  // Samsung documents that "the TV screen resolution is always treated as 1920x1080 px, regardless of the application resolution", and asks you to convert from the application viewport TO that space. Our draw buffer is a fixed 1920x1080 (the canvas width/height attributes), and video.h delivers rectangles on that same scale, so the requested conversion is the identity.
  //
  // THIS FUNCTION USED TO DO THE MATH BACKWARDS: it scaled from 1920 TO the canvas size on screen, using getBoundingClientRect. It was invisible while the TV's CSS viewport was exactly 1920 (ratio 1), but it would put the video at 2/3 size in the upper left corner on a TV whose CSS viewport was 1280. The scaling existed for the DESKTOP, where CSS shrinks the canvas, but on the desktop there is NO webapis.avplay, so neither of the two calls here ever runs there. It was test convenience contaminating the only path that matters.
  function paraTela(x, y, w, h) {
    return [Math.round(x), Math.round(y), Math.round(w), Math.round(h)];
  }

  function ouvir(p, geracao) {
    // The four events video.h needs to mirror. On webOS they arrive through the LS2 signature and land in aoEvento; here they arrive by callback and land in this same object S, which the "estado" below hands to the C once per frame. The C is NEVER called FROM INSIDE a callback: re-entering the C from the JS at any moment is how the app freezes with no message.
    try {
      p.setListener({
        onbufferingprogress: function (pct) {
          if (S.geracao !== geracao) return;
          S.bufPct = pct | 0;
        },
        onbufferingcomplete: function () {
          if (S.geracao !== geracao) return;
          S.bufPct = 100;
        },
        onstreamcompleted:   function () {
          if (S.geracao !== geracao) return;
          S.tocando = 0; S.fim = 1;
        },
        oncurrentplaytime:   function (ms) {
          if (S.geracao !== geracao) return;
          S.posMs = +ms || 0;
          S.tEvento = S.tPos = Date.now();
        },
        onerror:             function (e) {
          if (S.geracao !== geracao) return;
          S.erro = "" + e; S.tocando = 0;
        },
        onevent:             function () {},
        // THE EMBEDDED SUBTITLE IS APP-DRAWN (issue #122). AVPlay delivers the text here and does NOT draw it: Samsung's official sample (SamsungDForum/PlayerAVPlaySubtitle, main.js) does innerHTML = text in this callback. Up to 1.4.2 this was empty, and the chosen track never appeared. `duration` is in ms from now on; empty text clears it.
        onsubtitlechange:    function (duration, text) {
          if (S.geracao !== geracao) return;
          var d = parseInt(duration, 10) || 0;
          S.legTxt = text ? "" + text : "";
          S.legAte = S.legTxt && d > 0 ? S.posMs + d : 0;
          S.legN = (S.legN | 0) + 1;
        },
        ondrmevent:          function () {}
      });
    } catch (e) {}
  }

  // MARKS EACH SYNCHRONOUS AVPLAY CALL INSIDE THE prepareAsync CALLBACK. The D1 1106 record showed a 6.4 s longtask before "avplay prepared", but without this separation there is no way to tell whether the time came from the firmware in prepareAsync, from setDisplayRect/play, or from reading metadata. The shell already exposes __nvDiag; in Chrome/contract it may not exist, so the meter has to be inert outside the diagnostic build.
  function avAgora() {
    try {
      if (typeof performance !== "undefined" && performance && performance.now)
        return performance.now();
    } catch (e) {}
    return Date.now();
  }
  function avMedir(nome, antes) {
    var dt = avAgora() - antes;
    try {
      if (window.__nvDiag)
        window.__nvDiag("[video] " + nome + " " + (dt | 0) + " ms", 0);
    } catch (e) {}
  }

  if (op === "disp") return pl() ? 1 : 0;

  if (op === "abrir") {
    var p = pl();
    if (!p) return 0;
    // Close before open. Without this, the second title of the session finds the player in PLAYING state and open() is refused, the same "open -> exit -> open" bug the LG path already had.
    if (S.aberto && !encerrar()) return 0;
    var geracao = ++S.geracao;
    S.aberto = 0; S.tocando = 0; S.pronto = 0; S.posMs = 0;
    S.durMs = 0; S.tDur = 0; S.tEvento = 0; S.tSeek = 0; S.tPos = 0;
    S.erro = ""; S.fim = 0; S.bufPct = 0; S.larg = 0; S.alt = 0;
    S.trilhas = null;   // new title: the track list of the previous title is not valid
    S.legTxt = ""; S.legAte = 0; S.legN = 0;
    try { p.open(s); } catch (e) { S.erro = "open: " + e; return 0; }
    S.aberto = 1;
    ouvir(p, geracao);
    // PLAYER_DISPLAY_MODE_FULL_SCREEN fills the requested rectangle, with no letterbox of its own. That is right here: player.c ALREADY computed the destination from the frame's aspect ratio (see player.c:594), and letting AVPlay fit it again inside that would apply the same black bar twice.
    try { p.setDisplayMethod("PLAYER_DISPLAY_MODE_FULL_SCREEN"); } catch (e) {}
    // Two different times: `retorno` measures whether the JS call blocked before returning; `ate-callback` includes the normal wait for network/demuxer until the firmware reports it finished. Without both, a late callback automatically looks like a block by our thread.
    var tPrepare = avAgora();
    try {
      p.prepareAsync(function () {
        if (S.geracao !== geracao) return;
        avMedir("prepareAsync.ate-callback", tPrepare);
        S.pronto = 0;
        // Reapplies the rectangle after preparation. The API also allows IDLE; the test double does not prove that an earlier call would be lost on the TV.
        // Order of this callback:
        // open -> setListener -> setDisplayMethod -> prepareAsync ->
        // setDisplayRect -> play -> getTotalTrackInfo.
        var r = paraTela(S.rect[0], S.rect[1], S.rect[2], S.rect[3]);
        var tRect = avAgora();
        try { p.setDisplayRect(r[0], r[1], r[2], r[3]); }
        catch (e) {}
        finally { avMedir("prepare.setDisplayRect", tRect); }
        // READY allows getTotalTrackInfo only with a SYNCHRONOUS prepare. Here we use prepareAsync: enter PLAYING before reading metadata.
        var tPlay = avAgora();
        try { p.play(); S.tocando = 1; S.pronto = 1; }
        catch (e) {
          S.pronto = 0; S.tocando = 0; S.aberto = 0;
          S.trilhas = null; S.erro = "play: " + e;
          ++S.geracao;
          try { p.stop(); } catch (e2) {}
          try { p.close(); } catch (e3) {}
          return;
        }
        finally { avMedir("prepare.play", tPlay); }
        // Dimensions used by the player's zoom modes.
        //
        // THE LIST IS CACHED (S.trilhas), not only the dimensions: getTotalTrackInfo is a synchronous firmware call, and until 21/09/2026 this same prepare asked for that list TWICE. Here, just to find the VIDEO track, and again through the "faixas" op (lerFaixas in video_tizen.c), just for AUDIO/TEXT, a few frames away. Record 1106 (D1, Tizen 6) measures raf-max=7508 right on top of the "avplay prepared" mark, which is exactly this window: prepareAsync -> play -> getTotalTrackInfo (here), followed on the next frame by more getTotalTrackInfo (faixas) and getCurrentStreamInfo (infofluxo). There is no proof that THIS call alone costs seconds. Without a Samsung TV on the bench it cannot be measured against the firmware, but calling it twice costs double what one call would, and the second one does not need to exist: the "faixas" below now reads S.trilhas instead of asking again.
        var tTracks = avAgora();
        try {
          var tr = p.getTotalTrackInfo();
          if (!tr) tr = [];
          S.trilhas = tr;
          // Diagnostic of shape and count only: it does not record extra_info, names, or any value that could carry a URL. This is the raw read taken after play; the `faixas` operation below may reuse the same vector without turning an empty cache into a silent "no subtitle".
          if (window.__nvDiag) {
            var tiposBrutos = [];
            for (var ti = 0; ti < (tr || []).length; ti++)
              tiposBrutos.push(("" + (tr[ti] && tr[ti].type || "?")).toUpperCase());
            window.__nvDiag("[video] getTotalTrackInfo bruto n=" +
                            ((tr || []).length | 0) + " tipos=" + tiposBrutos.join(","), 0);
          }
          for (var i = 0; i < tr.length; i++) {
            if (("" + tr[i].type).toUpperCase() !== "VIDEO") continue;
            var x = tr[i].extra_info;
            if (typeof x === "string") { try { x = JSON.parse(x); } catch (e2) { x = {}; } }
            S.larg = parseInt(x.Width || x.width || 0, 10) || 0;
            S.alt  = parseInt(x.Height || x.height || 0, 10) || 0;
          }
        } catch (e) {}
        finally { avMedir("prepare.getTotalTrackInfo", tTracks); }
      }, function (e) {
        if (S.geracao !== geracao) return;
        S.erro = "prepare: " + e;
      });
    } catch (e) { S.erro = "prepareAsync: " + e; return 0; }
    finally { avMedir("prepareAsync.retorno", tPrepare); }
    return 1;
  }

  if (op === "parar") {
    var p2 = pl();
    ++S.geracao;
    S.tocando = 0; S.pronto = 0; S.fim = 0; S.posMs = 0; S.tPos = 0;
    S.trilhas = null; S.legTxt = ""; S.legAte = 0;
    if (!p2 || !S.aberto) { S.aberto = 0; return 0; }
    S.aberto = 0;
    try { p2.stop(); } catch (e) {}
    try { p2.close(); } catch (e) {}
    return 1;
  }

  if (op === "pausar") {
    var p3 = pl();
    if (!p3 || !S.aberto) return 0;
    try {
      if (a) { p3.pause(); S.tocando = 0; }
      else   { p3.play();  S.tocando = 1; }
    } catch (e) { return 0; }
    return 1;
  }

  if (op === "pausa_confirmada") {
    var pp = pl();
    if (!pp || !S.aberto || !S.pronto || S.erro || S.fim) return 0;
    try { return pp.getState() === "PAUSED" ? 1 : 0; }
    catch (e) { return 0; }
  }

  if (op === "buscar") {
    var p4 = pl();
    if (!p4 || !S.aberto) return 0;
    // seekTo takes MILLISECONDS. Both callbacks are mandatory on several firmwares: omitting them throws a TypeError and the seek never goes out.
    // MEASURED IN THE RECORDS OF 20/09/2026 (muresis, Tizen 6.0; 5ac57481): each seek leaves the main thread stalled for 1 to 8.5 s INSIDE video_bombear ([quadro] upd=8280 right after "[t] seek para 820s"). This clock tells whether seekTo itself is the blocker (the documentation calls it asynchronous, the callbacks exist, but the firmware may wait for the demuxer right here) or something else in the same frame. Only after that is it worth trying pause/seek/play or another strategy.
    S.legTxt = ""; S.legAte = 0;   // speech from before the jump is not valid at the destination
    S.fim = 0;                    // an earlier end is not valid after the seek
    S.tSeek = Date.now();          // o "estado" volta a ler getCurrentTime por 1,5 s
    var t0 = performance.now();
    try { p4.seekTo(a | 0, function () {}, function () {}); } catch (e) { return 0; }
    var dt = performance.now() - t0;
    if (dt > 50 && window.__nvDiag) window.__nvDiag("[video] seekTo bloqueou " + (dt | 0) + " ms", 0);
    return 1;
  }

  // #426 (Q80R, Tizen 5): the paused plane gets no further frame to present the geometry. Resends the destination after ROI (the C deduplicates the same rect) and reapplies the mode, without play/seek. The redraw needs proof on the TV.
  function apresentarPausa(p, repetirRect) {
    try {
      if (p.getState() !== "PAUSED") return;
      if (repetirRect) {
        var r = paraTela(S.rect[0], S.rect[1], S.rect[2], S.rect[3]);
        p.setDisplayRect(r[0], r[1], r[2], r[3]);
      }
      p.setDisplayMethod("PLAYER_DISPLAY_MODE_FULL_SCREEN");
    } catch (e) {
      try { console.log("[video] apresentar pausa recusou: " + e); } catch (e2) {}
    }
  }

  // SOURCE CROPPING, THE SINGLE TRUTH: setVideoRoi.
  //
  // This file stated in three places that AVPlay "does not crop the SOURCE" and that setDisplayRect was the only option. That was wrong. Listing webapis.avplay on the QN85Q70AAGXZD itself on 17/09 shows 46 methods, and among them is setVideoRoi, the Samsung equivalent of the sourceInput/displayOutput pair of the LG tv.display.
  //
  // The claim came from reading the documentation, not the object. The device was one Object.keys away the whole time.
  //
  // Returns 1 only when the call passed: the caller needs to know, because the alternative (enlarging the destination beyond the screen) does not work here.
  if (op === "roi") {
    var p8 = pl();
    if (!p8 || !S.aberto) return 0;
    if (typeof p8.setVideoRoi !== "function") return -1;
    try { p8.setVideoRoi(a, b, c, d); } catch (e) {
      if (!S.avisouRoi) { S.avisouRoi = 1;
        try { console.log("[video] setVideoRoi recusou: " + e); } catch (e2) {} }
      return 0;
    }
    apresentarPausa(p8, true);
    return 1;
  }

  if (op === "rect") {
    S.rect = [a, b, c, d];
    var p5 = pl();
    if (!p5 || !S.aberto) return 0;
    var r5 = paraTela(a, b, c, d);
    try { p5.setDisplayRect(r5[0], r5[1], r5[2], r5[3]); } catch (e) { return 0; }
    apresentarPausa(p5, false);
    return 1;
  }

  if (op === "estado") {
    // TEN DOUBLES, in this order, and the same in the C (see EST_*). A single type: no offset to match, no alignment to assume.
    // dstTam comes in BYTES, as in "faixas": one contract for the buffer.
    if (!dst || dstTam < 80) return 0;
    var p6 = pl();
    var dur = 0;
    if (p6 && S.aberto && S.pronto) {
      // TWO SYNCHRONOUS CALLS TO THE MEDIA SERVER EVERY FRAME (#147).
      // This used to run getDuration() and getCurrentTime() on every frame. With video playing, record 3702 (Tizen, 1.5.1) shows the update step at 41-42 ms per frame and one at 1494 ms, and the complaint is slow control ONLY with the player open. WHICH of these calls is the cause has not been measured: the "slow estado" line below is what will tell. What is known is that they do not need to run per frame:
      //   - the duration does not change in a VOD: it is reread every 5 s (every 1 s while it is 0, which is the case for a live channel);
      //   - the position arrives through oncurrentplaytime; getCurrentTime only covers the instant right after a seek, or an event that has been missing for more than 1 s (and then at most 4 times per second).
      var agora = Date.now(), t0 = agora, gasto;
      if (agora - S.tDur > (S.durMs > 0 ? 5000 : 1000)) {
        S.tDur = agora;
        try { S.durMs = +p6.getDuration() || 0; } catch (e) {}
      }
      dur = S.durMs / 1000.0;
      // Fallback (missing event: pause, buffering, firmware that does not send one) at most every 250 ms; right after a seek, every frame.
      if (agora - S.tSeek < 1500 ||
          (agora - S.tEvento > 1000 && agora - S.tPos >= 250)) {
        try { var t = +p6.getCurrentTime(); if (t >= 0) { S.posMs = t; S.tPos = agora; } } catch (e) {}
      }
      gasto = Date.now() - t0;
      if (gasto > 20 && agora - S.tLento > 10000) {
        S.tLento = agora;
        try { if (window.__nvDiag) window.__nvDiag("[video] estado lento: " + gasto + " ms", 0); } catch (e) {}
      }
    }
    var o = dst >> 3;
    // THE POSITION MOVES BETWEEN TWO EVENTS. Without getCurrentTime per frame, posMs only changes when oncurrentplaytime arrives; the external subtitle (drawn by the C from this position) would jump in steps. While playing, it adds the time since the last read, up to 1 s. More than that means a missing event, and in that case the getCurrentTime above has already read again.
    var desde = (S.tocando && S.tPos) ? Date.now() - S.tPos : 0;
    if (desde < 0) desde = 0;
    if (desde > 1000) desde = 1000;
    HEAPF64[o + 0] = (S.posMs + desde) / 1000.0;
    HEAPF64[o + 1] = dur;
    HEAPF64[o + 2] = S.tocando ? 1 : 0;
    HEAPF64[o + 3] = S.pronto ? 1 : 0;
    HEAPF64[o + 4] = S.aberto ? 1 : 0;
    HEAPF64[o + 5] = S.larg;
    HEAPF64[o + 6] = S.alt;
    HEAPF64[o + 7] = S.erro ? 1 : 0;
    HEAPF64[o + 8] = S.bufPct;
    HEAPF64[o + 9] = S.fim ? 1 : 0;
    return 1;
  }

  // WHAT THE DECODER IS ACTUALLY RECEIVING: getCurrentStreamInfo.
  //
  // Discovered together with setVideoRoi, by listing webapis.avplay on the TV. This file said that "AVPlay does not publish hdrType" and that getTotalTrackInfo brings "codec and language, nothing about HDR". Both claims come from the documentation, not from the object.
  //
  // getCurrentStreamInfo describes the track IN USE, which is the difference that matters for the badge: the addon's claim is wrong (the LG already proved it with a file announced as DV that arrived as HDR10), and this is what actually arrived.
  //
  // It returns the raw JSON. The C interprets it, once per title. Until the exact format has been seen on a TV, this serves as DIAGNOSTIC: the line goes to the log and the next step is written from the data in hand, not from a guess.
  if (op === "infofluxo") {
    var p9 = pl();
    if (!p9 || !S.pronto || !dst || dstTam < 8) return 0;
    var info;
    try { info = p9.getCurrentStreamInfo(); } catch (e) { return 0; }
    if (!info) return 0;
    var txt;
    try { txt = JSON.stringify(info); } catch (e) { txt = "" + info; }
    stringToUTF8(txt, dst, dstTam);
    return 1;
  }

  // THE ERROR TEXT, not just the "an error occurred" of the state. The C only saw the 1 in EST_ERRO and wrote "avplay: onerror": a field log showed eight sources in a row failing like that, with no clue why (network, codec, DRM, format). The reason was here, in S.erro, all along. Read once per error.
  if (op === "erro") {
    if (!S.erro || !dst || dstTam < 2) return 0;
    stringToUTF8("" + S.erro, dst, dstTam);
    return 1;
  }

  if (op === "faixas") {
    var p7 = pl();
    if (!p7 || !S.pronto || !dst || dstTam < 4) return 0;
    // Reuses the list the prepare already asked for (see the note above, S.trilhas): it only falls back to getTotalTrackInfo() again if the cache does not exist (prepare fell into the catch, or something cleared S.trilhas before this call arrived).
    var lista = S.trilhas;
    if (!lista) {
      var tTracksFallback = avAgora();
      try {
        lista = p7.getTotalTrackInfo();
        S.trilhas = lista;
      }
      catch (e) { return 0; }
      finally { avMedir("faixas.getTotalTrackInfo", tTracksFallback); }
    }
    if (!lista || !lista.length) {
      if (window.__nvDiag)
        window.__nvDiag("[video] getTotalTrackInfo bruto n=0 na leitura de faixas", 1);
      return 0;
    }
    // One line per track: "<A|T>\t<index>\t<language>\t<label>\n". Text and not a struct because the number of tracks and the size of the labels vary, and passing that across as a vector of structs would mean matching the layout of both sides for nothing. There are twelve tracks at most, once per title.
    var out = "", n = 0;
    // ASCII letter, and a character that can be part of a FIELD NAME. These are two different questions: "_" is not a letter but it still continues a name, which is why "lang" must not match inside "track_lang".
    function ehLetra(c) { return (c >= "a" && c <= "z") || (c >= "A" && c <= "Z"); }
    function ehNome(c) { return ehLetra(c) || (c >= "0" && c <= "9") || c === "_"; }
    for (var i = 0; i < lista.length; i++) {
      var t = ("" + lista[i].type).toUpperCase();
      if (t !== "AUDIO" && t !== "TEXT") continue;
      var x = lista[i].extra_info;
      var cru = typeof x === "string" ? x : "";
      if (typeof x === "string") { try { x = JSON.parse(x); } catch (e) { x = null; } }
      // THE EXTRA_INFO IS NOT ALWAYS JSON. The owner reported on 17/09 that on the QN85Q70AAGXZD the audio tracks come out as "Audio 1", "Audio 2", meaning the language AND the label are empty. If the firmware delivers a string that is not JSON, the catch above turned everything into an empty object and the content was discarded without a trace.
      //
      // Two outputs, in this order: it still prefers the object when it exists, and falls back to a text search over the raw string when it does not. The search covers the names the firmware itself uses in the two forms already seen in the field (JSON and "key=value").
      if (!x) x = {};
      var lang = x.language || x.lang || x.track_lang || x.Language || "";
      // NO REGEX HERE, on purpose: the body of an EM_JS is a MACRO ARGUMENT to the C preprocessor, and it splits arguments at commas by looking only at PARENTHESES. A quantifier such as {2,3} has a comma outside parentheses and splits the macro in two. The error comes out as "unterminated function-like macro invocation" pointing at the EM_JS line, dozens of lines above the culprit. It already cost a build.
      //
      // THE PREVIOUS VERSION OF THIS SEARCH READ THE NEXT FIELD AS THE LANGUAGE. It looked for "lang" anywhere and took the first 3 letters that appeared after it. Against the TEXT measured right above ({"track_num":"0","track_lang":"","subtitle_type":"-1"}), it found "lang" inside track_lang, walked across the empty value and returned "sub", from subtitle_type. Every subtitle became language "sub": the screen showed "SUB" and, worse, aplicarIdiomasDoMkv skips a track that already has a language, so the REAL language coming from the MKV probe was never applied, defeating the very fix this search exists to support. On top of that, "language=eng", the form it claimed to cover, returned empty: on finding "uag" the loop ended before the value.
      //
      // Now the key must match at a BOUNDARY and must be followed by a separator (":" or "="). An empty value ends the search for that key instead of continuing to collect letters from the next field.
      if (!lang && cru) {
        // split(" ") instead of a literal with a comma: the body of an EM_JS is a macro argument to the C preprocessor. See the note just above.
        var chaves = "track_lang language lang".split(" ");
        var bc = cru.toLowerCase();
        for (var ni = 0; ni < chaves.length; ni++) {
          if (lang) break;
          var k = chaves[ni];
          var de = 0;
          for (;;) {
            var bx = bc.indexOf(k, de);
            if (bx < 0) break;
            de = bx + k.length;
            var antes = bx > 0 ? bc.charAt(bx - 1) : " ";
            var dps = de < bc.length ? bc.charAt(de) : " ";
            if (ehNome(antes) || ehNome(dps)) continue;
            var q = de;
            while (q < cru.length && (cru.charAt(q) === '"' || cru.charAt(q) === " ")) q++;
            if (q >= cru.length) break;
            if (cru.charAt(q) !== ":" && cru.charAt(q) !== "=") continue;
            q++;
            while (q < cru.length && (cru.charAt(q) === " " || cru.charAt(q) === '"')) q++;
            var ac = "";
            while (q < cru.length && ac.length < 3 && ehLetra(cru.charAt(q))) {
              ac += cru.charAt(q);
              q++;
            }
            if (ac.length >= 2) lang = ac;
            // Found the key: its value is the answer, even when empty. Continuing to look for letters further on is the defect being fixed.
            break;
          }
        }
      }
      if (lang === "und" || lang === "(null)" || lang === "null") lang = "";
      // DIAGNOSTIC, once per session and only when there is no language: without the RAW extra_info it is not possible to know whether the firmware does not send the language or sends it under another name. Guessing a key name without seeing the data is what left this defect in place.
      if (!lang && !S.avisouFaixa) {
        S.avisouFaixa = 1;
        try {
          console.log("[video] faixa sem idioma, extra_info cru = " +
                      (cru || JSON.stringify(lista[i].extra_info)));
        } catch (e) {}
      }
      // Raw label from the firmware, when there is one. The readable language name is built on the C side, which already has the table (linguas.c). Duplicating it here would create a second language list that could drift from the first.
      var rot = x.track_name || x.name || "";
      // WARNING: the backslashes are DOUBLED. The body of an EM_JS passes through the C compiler as a string literal, so "\n" would become a REAL line break inside the JS literal. That is a syntax error, and the build dies in acorn with "Unterminated regular expression", tens of thousands of columns away from the culprit. It has already happened.
      var ordinalMkv = parseInt(x.track_num, 10);
      if (isNaN(ordinalMkv) || ordinalMkv < 0) ordinalMkv = -1;
      out += (t === "AUDIO" ? "A" : "T") + "\\t" + (lista[i].index | 0) +
             "\\t" + lang + "\\t" + ("" + rot).replace(/[\\t\\n]/g, " ") +
             "\\t" + ordinalMkv + "\\n";
      n++;
    }
    stringToUTF8(out, dst, dstTam);
    return n;
  }

  if (op === "faixa") {
    var p8 = pl();
    if (!p8 || !S.aberto) return 0;
    if (s === "TEXT") { S.legTxt = ""; S.legAte = 0; }
    try { p8.setSelectTrack(s, a | 0); } catch (e) { return 0; }
    return 1;
  }

  if (op === "leg_mudo") {
    // AVPlay has no "turn the text track off": it has setSilentSubtitle, which tells the player to stop DRAWING the subtitle. It is the closest thing that exists.
    var p9 = pl();
    if (!p9 || !S.aberto) return 0;
    if (a) { S.legTxt = ""; S.legAte = 0; }
    try { p9.setSilentSubtitle(a ? true : false); } catch (e) { return 0; }
    return 1;
  }

  // THE TEXT OF THE EMBEDDED SUBTITLE IN FORCE, for the player to draw (#122). Returns the number of events received (+1), and the text in dst when there is any.
  if (op === "leg_texto") {
    if (!dst || dstTam < 2) return 0;
    var vale = S.aberto && S.legTxt && (!S.legAte || S.posMs < S.legAte);
    stringToUTF8(vale ? S.legTxt : "", dst, dstTam);
    return (S.legN | 0) + 1;
  }

  if (op === "leg_arquivo") {
    var pa = pl();
    if (!pa || !S.aberto) return 0;
    try { pa.setExternalSubtitlePath(s); } catch (e) { return 0; }
    return 1;
  }

  if (op === "encerrar") return encerrar();

  return 0;

  function encerrar() {
    var pb = pl();
    ++S.geracao;
    var ok = 1;
    S.erro = "";
    if (S.aberto) {
      if (!pb) { S.erro = "close: AVPlay unavailable"; ok = 0; }
      else {
        try { pb.stop(); } catch (e) { S.erro = "stop: " + e; ok = 0; }
        try { pb.close(); S.aberto = 0; }
        catch (e) { S.erro += " close: " + e; ok = 0; }
      }
    }
    S.tocando = 0; S.pronto = 0; S.trilhas = null;
    return ok;
  }
});

// Indices of the vector returned by "estado". They must match the order written in the JS above, and they are the ONLY thing agreed between the two sides.
enum { EST_POS, EST_DUR, EST_TOCANDO, EST_PRONTO, EST_ABERTO,
       EST_LARG, EST_ALT, EST_ERRO, EST_BUFPCT, EST_FIM, EST_N };

// The request that crosses over to the main thread. It lives on the CALLER's STACK: with -pthread the memory is shared and avChamar() is synchronous, so the frame is still alive when the main thread reads it.
typedef struct {
  const char *cmd;
  const char *txt;
  double a, b, c, d;
  char  *dst;
  int    dstTam;
  double res;
} Pedido;

static int executarNoPrincipal(int p) {
  Pedido *q = (Pedido *)(uintptr_t)p;
  q->res = nv_av(q->cmd, q->txt, q->a, q->b, q->c, q->d, q->dst, q->dstTam);
  return 0;
}

// Proxy queue created ONCE: a queue per call would leak one queue per video operation, and two threads arriving together at the first call would create two.
#ifndef NV_UM_FIO
static em_proxying_queue *filaPrincipal;
static pthread_once_t filaUmaVez = PTHREAD_ONCE_INIT;
static void criarFila(void) { filaPrincipal = em_proxying_queue_create(); }

// emscripten_proxy_sync wants void(void*); executarNoPrincipal is int(int) because it was born for the EM_FUNC_SIG_II signature of the old API. The result is not lost: it comes out in p.res, inside the Pedido itself.
static void executarNoPrincipalV(void *arg) { (void)executarNoPrincipal((int)(uintptr_t)arg); }
#endif


static void logarErro(const char *onde);

static double avChamar(const char *cmd, const char *txt,
                       double a, double b, double c, double d,
                       char *dst, int dstTam) {
  if (!strcmp(cmd, "abrir")) txt = nv_media_url(txt);
  Pedido p;
  p.cmd = cmd; p.txt = txt;
  p.a = a; p.b = b; p.c = c; p.d = d;
  p.dst = dst; p.dstTam = dstTam; p.res = 0;
  if (emscripten_is_main_browser_thread()) {
    executarNoPrincipal((int)(uintptr_t)&p);
  } else {
#ifdef NV_UM_FIO
    // Single-thread asm.js/VIDAA-st: there is no proxying queue. Run the
    // request inline on this fiber; the AVPlay calls are JS EM_JS stubs that
    // complete synchronously and write p.res.
    executarNoPrincipal((int)(uintptr_t)&p);
#else
    // emscripten_sync_run_in_main_runtime_thread WAS REMOVED from the runtime. It is still DECLARED in emscripten/threading_legacy.h, so the compiler accepts it and only wasm-ld complains, with "undefined symbol: emscripten_sync_run_in_main_runtime_thread_" repeated per call, and nothing in the message points to the legacy header. The replacement is emscripten_proxy_sync, from emscripten/proxying.h, which swaps the EM_FUNC_SIG signature for a void(void*) function and an explicit queue.
    pthread_once(&filaUmaVez, criarFila);
    emscripten_proxy_sync(filaPrincipal,
                          emscripten_main_runtime_thread_id(),
                          executarNoPrincipalV, &p);
#endif
  }
  return p.res;
}

#define AV0(cmd)              avChamar((cmd), NULL, 0, 0, 0, 0, NULL, 0)
#define AVS(cmd, s)           avChamar((cmd), (s), 0, 0, 0, 0, NULL, 0)
#define AVN(cmd, n)           avChamar((cmd), NULL, (n), 0, 0, 0, NULL, 0)

// ============================================================================
// STATE, mirroring what video.h exposes
// ============================================================================
//
// The same fields that the webOS aoEvento fills in (video.c:519). The C is never called from inside a JS callback: video_bombear() pulls the state ONCE PER FRAME, on the main thread, and every getter then reads C memory. Two reasons: a getter such as video_pos() is called several times per frame, and a thread crossing per call would be expensive; and re-entering the C from a browser callback is one of the known ways to freeze everything with no message.
static int    ligado;        // video_iniciar deu certo
static int    temAvplay;     // o firmware oferece webapis.avplay
static Uint32 aberturaEm;   // avplay open (log do inicio, #202)
static int    ativo;         // there is an open session: this is what opens the hole
static int    tocando, pronto, terminou;
static double posSeg, durSeg;
static int    bufPct;
static int    vidW, vidH;
static int    houveErro;
static char   erroTexto[96];   // ver logarErro e video_erro_texto

static char   urlAtual[NV_MEDIA_URL_MAX];
static int    fonteMp4;
static int    dvPedido;      // claim from the addon; not used on AVPlay (see hdr)

// RECONNECTION (video_reconexao.h). The onerror is only read here, in video_bombear, so the whole state machine runs on the main thread.
static NvReconexao recon;
static int    reconProxima, reconPermitida, reconIniciou;
static int    reconAudio = -1, reconLeg = -1, reconFaixasPend;
static double reconBuscar = -1.0;
static int recarregarPausa = -1, pausaPedida;
// The lists as they were at the moment of the drop. AVPlay gives no language: the label came from the MKV probe (aplicarIdiomasDoMkv), and reloading would read "Audio 1" again.
static VideoFaixa reconFxA[NV_FAIXA_MAX], reconFxL[NV_FAIXA_MAX];
static int    reconNA, reconNL;

// Addon URLs can contain credentials, tokens or signatures in the query. The diagnostic needs to correlate two operations without dumping the source into the log, so it uses only a stable FNV-1a identifier that is, in practice, not reversible at this volume of events.
static unsigned video_id_fonte(const char *url) {
  unsigned h = 2166136261u;
  const unsigned char *p = (const unsigned char *)url;
  if (!p) return 0;
  while (*p) { h ^= *p++; h *= 16777619u; }
  return h;
}

static VideoFaixa faixaAudio[NV_FAIXA_MAX], faixaLeg[NV_FAIXA_MAX];
static int nAudio, nLeg, audioAtual, legAtual = -1;
static int faixasLidas;

// Rectangle requested by the interface, in 1920x1080. Stored so the same call is not repeated every frame, the same care as on the LG path.
static int janX, janY, janW = 1920, janH = 1080;
// setVideoRoi stays in effect on AVPlay until it is changed. 1 = an old source crop may still be active (zoom, or a new title whose state is not known).
static int roiAtivo;
static int roiResetTentativas;
static Uint32 roiResetEm;
static int roiAplicar(int sx, int sy, int sw, int sh);

// SEEK WITH REST, identical to the webOS one and for the same reason measured there: holding the arrow produced four seeks in 0.8 s, and the first three are discarded as soon as the fourth arrives. The position SHOWN changes at once; the command to the player is what waits.
#define SEEK_REPOUSO_MS 350
static double seekAlvo;
static Uint32 seekEm;

// MKV probe: same as on the LG (reads chapters by Range to know where the credits start), with a DIFFERENT trigger. On the LG it waits for 20 s of buffer ahead, which uMS reports as bufferRange; AVPlay reports no buffer moment at all, only a percentage. Here the trigger is "the position has really moved 5 s", which is the same indirect signal: if time runs, the source is delivering.
static double creditosNomeado, creditosUltimo;
static pthread_t fioMkv;
static int       fioMkvVivo, mkvPendente;

static VideoLegendaEstilo estilo = { 120, 0, 0, 3, 1, 0, 0, 0 };
static int temEstilo;

// ============================================================================

int video_iniciar(void) {
  if (ligado) return 1;
  temAvplay = (int)AV0("disp");
  ligado = 1;
  if (!temAvplay) {
    // It is NOT fatal and must not look fatal: that is exactly what happens in desktop Chrome, where the rest of the app has to remain usable. The warning exists so that "the video does not play" on the TV does not turn into a hunt for a ghost.
    printf("[video] webapis.avplay ausente: sem plano de video neste ambiente\n");
    fflush(stdout);
    marco("avplay ausente");
    return 0;
  }
  printf("[video] avplay presente\n"); fflush(stdout);
  return 1;
}

int video_iniciar_auto(void) { return video_iniciar(); }
int video_registro_negado(void) { return 0; }

int video_tocar(const char *url) {
  if (!url || !*url) return 0;
  if (!ligado) video_iniciar();
  if (!temAvplay) return 0;

  // New title: the marker of the previous one is not valid. Without this, a film with no chapters would inherit the credits of the film before it.
  creditosNomeado = creditosUltimo = 0.0;
  roiResetTentativas = 0;
  roiAtivo = 1;   // the crop of the previous title may have stayed on the player
  snprintf(urlAtual, sizeof urlAtual, "%s", url);
  nv_recon_zerar(&recon);
  reconPermitida = reconProxima; reconProxima = 0; reconIniciou = 0;
  reconAudio = reconLeg = -1; reconFaixasPend = 0; reconBuscar = -1.0;
  recarregarPausa = -1; pausaPedida = 0;
  nAudio = nLeg = 0; audioAtual = 0; legAtual = -1; faixasLidas = 0;
  posSeg = durSeg = 0; vidW = vidH = 0; houveErro = 0; erroTexto[0] = 0;
  terminou = 0;
  seekEm = 0;
  // The MKV probe only makes sense on MKV. On an MP4 it is a download guaranteed to be lost on the SAME connection that is streaming: the LG log said "no track read" every time.
  mkvPendente = !fonteMp4;

  printf("[video] fonte id=%08x\n", video_id_fonte(url)); fflush(stdout);
  if (AVS("abrir", url) < 1) {
    marco("avplay: open/prepareAsync falhou");
    logarErro("abrir");
    ativo = 0;
    return 0;
  }
  // ativo=1 NOW, before the prepare finishes: this is what opens the hole in player.c, and opening the hole early costs nothing (behind it there is only the video plane), whereas waiting for the event would leave the interface drawn over the video if the event never came. Same decision as the LG path (video_ativo there uses the mediaId, not loadCompleted).
  ativo = 1;
  aberturaEm = SDL_GetTicks();
  marco("avplay open");
  // The current rectangle goes along: whoever asked for the window before there was a session (main.c does exactly that) would otherwise be ignored.
  avChamar("rect", NULL, janX, janY, janW, janH, NULL, 0);
  return 1;
}

// Definida bem abaixo (API publica): escolherAudioPreferido a usa.
void video_escolher_audio(int i);

// APPLIES THE AUDIO PREFERENCE. This half had not been ported either: video.c (LG) picks the track that matches ling_audio(), and this file never picked anything, so on Tizen the audio language setting had no effect at all.
//
// IT RUNS AFTER THE LANGUAGE ARRIVES, which is why it is called from two places: from lerFaixas (in case the player already knew the language) and from the end of aplicarIdiomasDoMkv (the real case on this TV, where the language only exists after the probe). Calling it only from the first would never work here.
//
// THE AUDIO ORDER (audioescolha.h), the same on all targets. If no rule decides, IT IS LEFT ALONE: the pipeline's choice is better than one swapped by guesswork, and whoever wants another can open the track sheet.
static void escolherAudioPreferido(void) {
  AudioCand c[NV_FAIXA_MAX];
  int i, o, k;
  if (nAudio < 2) return;
  memset(c, 0, sizeof c);   // Casa (17/12/2026): fields added to AudioCand start at "not known"
  for (i = 0; i < nAudio; i++) {
    c[i].idioma = faixaAudio[i].idioma; c[i].codec = faixaAudio[i].codec; c[i].rotulo = faixaAudio[i].rotulo;
    c[i].canais = faixaAudio[i].canais;
    c[i].dts = audioesc_dts_truehd(faixaAudio[i].codec, faixaAudio[i].rotulo);
    // Samsung does not play DTS/TrueHD and the .wgt does not convert: picking one would leave the film silent. Only by hand (the track sheet keeps listing them).
    c[i].pode = !c[i].dts;
    c[i].numero = faixaAudio[i].numero;
  }
  k = audioesc_escolher(c, nAudio, &o);
  if (k < 0) {
    printf("[video] audio: nenhuma regra da ordem escolhe entre as %d: fica a do arquivo\n", nAudio);
    fflush(stdout);
    return;
  }
  if (k == audioAtual) return;
  printf("[video] audio pela ordem (%s): %s (faixa %d de %d)\n", audioesc_origem_nome(o), faixaAudio[k].rotulo, k + 1, nAudio);
  fflush(stdout);
  video_escolher_audio(k);
}

// THE LANGUAGE OF THE TRACKS COMES FROM THE CONTAINER, because AVPlay does not deliver it.
//
// MEASURED on 17/09 on the QN85Q70AAGXZD, on two different films, reading getTotalTrackInfo live through the inspector:
//   AUDIO #1 {"language":"","channels":"6","fourCC":"audio/x-eac3"}
//   TEXT  #3 {"track_num":"0","track_lang":"","subtitle_type":"-1"}
// `language` and `track_lang` are ALWAYS empty. That is why the screen showed "Audio 1", "Audio 2", "Legenda 1"... It was not a parsing error on this side: the firmware does not read the MKV tag.
//
// The MKV probe already ran here and already read the tracks for `fx`, but the port used ONLY THE CHAPTERS (credits) and discarded the vector. The missing half is this.
//
// MATCHING BY ORDINAL WITHIN THE TYPE, not by TrackNumber. On the LG, sourceInfo delivers the Matroska TrackNumber and video.c matches on it, with a note saying that matching by order would swap the languages. Here there is no such key: getTotalTrackInfo gives an `index` in its own list (1,2 for audio; 3,4,5,6 for subtitles) and a `track_num` that is 0,1,2,3, an ordinal among the subtitles, not the container's TrackNumber.
//
// THE GUARD THAT MAKES THIS ACCEPTABLE: it only applies when the NUMBER of tracks of that type matches between the container and AVPlay. If the two lists have different sizes, one of them filtered something and the ordinal no longer lines up. In that case nothing is written. A wrong language is worse than no language: the person picks "Portugues" and hears English, with no way of knowing the app was what lied.
static void aplicarIdiomasDoMkv(const MkvFaixa *fx, int n) {
  int j, kA = 0, kL = 0, nA = 0, nL = 0, casou = 0;
  const int TIPO_AUDIO = 2, TIPO_LEG = 17;   // TrackType do Matroska

  for (j = 0; j < n; j++) {
    if (fx[j].tipo == TIPO_AUDIO) nA++;
    else if (fx[j].tipo == TIPO_LEG) nL++;
  }
  if (nA != nAudio && nL != nLeg) {
    printf("[mkv] contagem nao bate (container %d audio / %d legenda; player "
           "%d / %d): idioma NAO aplicado\n", nA, nL, nAudio, nLeg);
    fflush(stdout);
    return;
  }

  for (j = 0; j < n; j++) {
    VideoFaixa *f = NULL;
    if (fx[j].tipo == TIPO_AUDIO && nA == nAudio && kA < nAudio)
      f = &faixaAudio[kA++];
    else if (fx[j].tipo == TIPO_LEG && nL == nLeg && kL < nLeg)
      f = &faixaLeg[kL++];
    if (!f) continue;
    if (fx[j].tipo == TIPO_LEG && fx[j].nome[0])
      snprintf(f->nome, sizeof f->nome, "%s", fx[j].nome);
    if (f->idioma[0]) continue;                 // the player already knew: leave it alone
    if (!fx[j].idioma[0] || !strcmp(fx[j].idioma, "und")) continue;
    snprintf(f->idioma, sizeof f->idioma, "%s", fx[j].idioma);
    casou++;
    // The label LAST, after the language, and all at once: the same rule as lerFaixas. The label is what the screen draws, and this file has no mutex.
    if (fx[j].nome[0])
      snprintf(f->rotulo, sizeof f->rotulo, "%s  \xc2\xb7  %s",
               i18n(ling_nome(f->idioma)), fx[j].nome);
    else
      snprintf(f->rotulo, sizeof f->rotulo, "%s", i18n(ling_nome(f->idioma)));
  }
  printf("[mkv] %d faixa(s) ganharam idioma do container\n", casou);
  fflush(stdout);
  if (casou) escolherAudioPreferido();
}

// DUMPS THE getCurrentStreamInfo TO THE LOG, once per title.
//
// It interprets nothing on purpose. The owner reported on 17/09 that HDR does not show on the Samsung and that the audio tracks come out as "Audio 1"/"Audio 2". Both depend on fields whose NAME this side has never seen. Writing the parse now would be guessing for the third time in the same file: the first two (there is no source cropping; there is no HDR information) came out of the documentation, and both were wrong.
//
// With the line in the log, the next step is written from the data.
static void lerInfoFluxo(void) {
  char buf[2048];
  if (avChamar("infofluxo", NULL, 0, 0, 0, 0, buf, (int)sizeof buf) < 1) return;
  buf[sizeof buf - 1] = 0;
  printf("[video] getCurrentStreamInfo = %s\n", buf);
  fflush(stdout);
}

// The reason AVPlay gave (S.erro in the JS: the onerror object, or the "open:/prepare:/play:" that the catch blocks record). 200 bytes cover the AVPlay message without dumping a stack into the log.
// Stores the start of the AVPlay reason in erroTexto (video_erro_texto): it is what fits on the channel's error card.
static void logarErro(const char *onde) {
  char buf[200];
  buf[0] = 0;
  if (avChamar("erro", NULL, 0, 0, 0, 0, buf, (int)sizeof buf) < 1 || !buf[0]) return;
  buf[sizeof buf - 1] = 0;
  snprintf(erroTexto, sizeof erroTexto, "%s", buf);
  printf("[video] avplay erro (%s): %s\n", onde, buf);
  fflush(stdout);
}

// Reads the audio and subtitle tracks from the JS and builds the labels. Called once per session, when the prepare finishes; before that, getTotalTrackInfo returns empty.
static void lerFaixas(void) {
  char buf[4096];
  char *linha, *fim;
  int n;
  buf[0] = 0;
  n = (int)avChamar("faixas", NULL, 0, 0, 0, 0, buf, (int)sizeof buf);
  if (n < 1) return;
  faixasLidas = 1;
  nAudio = nLeg = 0;
  for (linha = buf; *linha; linha = fim) {
    char tipo;
    int idx = 0, ordinalMkv = -1;
    char idioma[8] = "", rot[48] = "", nome[128] = "";
    VideoFaixa *f;
    fim = strchr(linha, '\n');
    if (fim) *fim++ = 0; else fim = linha + strlen(linha);
    if (!*linha) continue;
    tipo = linha[0];
    { // "<tipo>\t<indice>\t<idioma>\t<rotulo>"
      char *p1 = strchr(linha, '\t');
      char *p2 = p1 ? strchr(p1 + 1, '\t') : NULL;
      char *p3 = p2 ? strchr(p2 + 1, '\t') : NULL;
      char *p4 = p3 ? strchr(p3 + 1, '\t') : NULL;
      if (!p1 || !p2 || !p3 || !p4) continue;
      *p1 = *p2 = *p3 = *p4 = 0;
      idx = atoi(p1 + 1);
      snprintf(idioma, sizeof idioma, "%s", p2 + 1);
      snprintf(rot, sizeof rot, "%s", p3 + 1);
      if (tipo == 'T') {
        size_t k = strlen(p3 + 1);
        if (k >= sizeof nome) {
          k = sizeof nome - 1;
          while (k && ((unsigned char)p3[1 + k] & 0xc0) == 0x80) k--;
        }
        memcpy(nome, p3 + 1, k); nome[k] = 0;
      }
      ordinalMkv = atoi(p4 + 1);
    }
    if (tipo == 'A') {
      if (nAudio >= NV_FAIXA_MAX) continue;
      f = &faixaAudio[nAudio++];
    } else {
      if (nLeg >= NV_FAIXA_MAX) continue;
      f = &faixaLeg[nLeg++];
    }
    memset(f, 0, sizeof *f);
    f->numero = idx;
    f->ordinalMkv = tipo == 'T' ? ordinalMkv : -1;
    snprintf(f->idioma, sizeof f->idioma, "%s", idioma);
    snprintf(f->nome, sizeof f->nome, "%s", nome);
    // The label is written LAST, after the language, and all at once: it is the field the screen draws, and this file, like the LG one, has no mutex at all. The possible damage is a label read half-written within ONE frame.
    //
    // i18n() BEFORE building, not after: "Português  ·  AAC 5.1" (language + label) never matches any key in the table (varredura-i18n.py, port 2), so it stayed in Portuguese even with the app in English. Same bug as in video.c (LG): this file is the Tizen mirror, see #42.
    if (idioma[0] && rot[0])
      snprintf(f->rotulo, sizeof f->rotulo, "%s  \xc2\xb7  %s", i18n(ling_nome(idioma)), rot);
    else if (idioma[0])
      snprintf(f->rotulo, sizeof f->rotulo, "%s", i18n(ling_nome(idioma)));
    else if (rot[0])
      snprintf(f->rotulo, sizeof f->rotulo, "%s", rot);
    else
      snprintf(f->rotulo, sizeof f->rotulo, "%s %d",
               i18n(tipo == 'A' ? "Áudio" : "Legenda"),
               tipo == 'A' ? nAudio : nLeg);
  }
  printf("[video] faixas: %d audio, %d legenda\n", nAudio, nLeg);
  fflush(stdout);
  // Reload after reconnection: the SAME file, so the stored lists are valid when the count matches; and the tracks the person had, not the preference.
  if (reconFaixasPend) {
    reconFaixasPend = 0;
    if (nAudio == reconNA) memcpy(faixaAudio, reconFxA, sizeof faixaAudio);
    if (nLeg == reconNL)   memcpy(faixaLeg, reconFxL, sizeof faixaLeg);
    if (reconAudio >= 0 && reconAudio < nAudio) video_escolher_audio(reconAudio);
    if (reconLeg >= -1 && reconLeg < nLeg) video_escolher_legenda(reconLeg);
    printf("[video] reconexao: faixas devolvidas (audio %d, legenda %d)\n", reconAudio, reconLeg);
    fflush(stdout);
    return;
  }
  escolherAudioPreferido();
}

// Reads the Matroska header over the network to find where the credits start. The mkv.c module uses src/rede.c, which on the Tizen target is already XHR: nothing here is specific to webOS.
static void *lerMkv(void *arg) {
  MkvFaixa fx[MKV_MAX_FAIXAS];
  MkvCap   caps[MKV_MAX_CAPS];
  char url[NV_MEDIA_URL_MAX];
  int n, nCaps = 0;
  (void)arg;
  snprintf(url, sizeof url, "%s", urlAtual);
  n = mkv_faixas_e_caps(url, fx, MKV_MAX_FAIXAS, caps, MKV_MAX_CAPS, &nCaps);
  if (nCaps > 0) {
    creditosNomeado = mkv_creditos_nomeados(caps, nCaps);
    creditosUltimo  = mkv_creditos_ultimo(caps, nCaps);
    printf("[mkv] %d capitulos; creditos nomeados em %.0fs, ultimo em %.0fs\n",
           nCaps, creditosNomeado, creditosUltimo);
    fflush(stdout);
    capmkv_aplicar(caps, nCaps);   // abertura/creditos/previa do arquivo -> modulo de intro
  }
  if (n < 1) marco("mkv: nenhuma faixa lida (nao e MKV, ou Range falhou)");
  else aplicarIdiomasDoMkv(fx, n);
  fioMkvVivo = 0;
  return NULL;
}

// The same open as the reconnection, without consuming a new source setting or erasing the saved tracks before the reload.
static int reabrirMesmaFonte(double alvo) {
  pronto = tocando = 0; faixasLidas = 0;
  nAudio = nLeg = 0; audioAtual = 0; legAtual = -1; posSeg = 0; seekEm = 0;
  reconFaixasPend = 1; reconBuscar = alvo;
  if (AVS("abrir", urlAtual) < 1) {
    logarErro("reabrir"); return 0;
  }
  ativo = 1;
  houveErro = terminou = 0; erroTexto[0] = 0;
  aberturaEm = SDL_GetTicks();
  avChamar("rect", NULL, janX, janY, janW, janH, NULL, 0);
  return 1;
}

int video_recarregar(void) {
  double est[EST_N];
  int pausado = pausaPedida;
  if (!temAvplay || !ativo || !pronto || !urlAtual[0] || houveErro || terminou ||
      video_reconectando() || recarregarPausa >= 0) return 0;
  memset(est, 0, sizeof est);
  if (avChamar("estado", NULL, 0, 0, 0, 0, (char *)est, sizeof est) < 1 ||
      !est[EST_PRONTO] || !est[EST_ABERTO] || est[EST_ERRO] || est[EST_FIM] ||
      !isfinite(est[EST_POS]) || est[EST_POS] < 0 ||
      est[EST_POS] > INT_MAX / 1000.0) return 0;
  reconAudio = audioAtual; reconLeg = legAtual;
  memcpy(reconFxA, faixaAudio, sizeof reconFxA); reconNA = nAudio;
  memcpy(reconFxL, faixaLeg, sizeof reconFxL); reconNL = nLeg;
  if (!reabrirMesmaFonte(est[EST_POS])) { houveErro = 1; return 0; }
  recarregarPausa = pausado;
  return 1;
}

void video_bombear(void) {
  video_recorte_reaplicar();
  double est[EST_N];
  int estavaPronto = pronto;

  // Pending seek that has already rested. It runs BEFORE the state read so that the position read is already the one after the seek when both land in the same frame.
  if (seekEm && SDL_GetTicks() >= seekEm) {
    seekEm = 0;
    AVN("buscar", seekAlvo * 1000.0);
    { char m[48]; snprintf(m, sizeof m, "seek para %ds", (int)seekAlvo); marco(m); }
  }

  // RECONNECTION: the wait is over, it opens the SAME source. `ativo` stays at 1 even if the open is refused: that is how its error reaches the branch below and counts as the next attempt.
  if (temAvplay && nv_recon_vencida(&recon, SDL_GetTicks())) {
    char m[64];
    snprintf(m, sizeof m, "reconectando: alvo %.0fs, tentativa %d", recon.alvo, recon.tentativa);
    marco(m);
    estavaPronto = 0;
    if (!reabrirMesmaFonte(recon.alvo) &&
        !nv_recon_erro(&recon, 1, SDL_GetTicks(), recon.alvo)) houveErro = 1;
  }

  if (!temAvplay || !ativo) return;

  memset(est, 0, sizeof est);
  if (avChamar("estado", NULL, 0, 0, 0, 0, (char *)est, (int)sizeof est) < 1) return;
  posSeg   = est[EST_POS];
  bufPct   = (int)est[EST_BUFPCT];
  durSeg   = est[EST_DUR];
  tocando  = est[EST_TOCANDO] != 0;
  pronto   = est[EST_PRONTO]  != 0;
  terminou = est[EST_FIM]     != 0;
  if (est[EST_LARG] > 0) vidW = (int)est[EST_LARG];
  if (est[EST_ALT]  > 0) vidH = (int)est[EST_ALT];
  if (pronto && posSeg > 0.5) reconIniciou = 1;
  if (pronto && reconBuscar < 0) nv_recon_progresso(&recon, posSeg);
  if (!houveErro && (!pronto || reconBuscar >= 0 || (!pausaPedida && bufPct < 100)) &&
      nv_recon_expirou(&recon, SDL_GetTicks())) {
    snprintf(erroTexto, sizeof erroTexto, "network recovery timeout");
    if (!nv_recon_erro(&recon, 1, SDL_GetTicks(), recon.alvo)) houveErro = 1;
  }
  // While waiting for the reconnection, the error of the dead session stays in the state until the next open: it is not a new error.
  if (est[EST_ERRO] != 0 && !houveErro && !recon.pendente) {
    int antes = recon.tentativa;
    logarErro("onerror");
    if (reconPermitida && urlAtual[0] && (reconIniciou || recon.tentativa) &&
        nv_recon_erro(&recon, nv_recon_rede_avplay(erroTexto), SDL_GetTicks(),
                      recarregarPausa >= 0 ? reconBuscar : posSeg)) {
      char m[96];
      if (!antes && recarregarPausa < 0) {
        reconAudio = audioAtual; reconLeg = legAtual;
        memcpy(reconFxA, faixaAudio, sizeof reconFxA); reconNA = nAudio;
        memcpy(reconFxL, faixaLeg, sizeof reconFxL);   reconNL = nLeg;
      }
      snprintf(m, sizeof m, "conexao caiu (%.40s): tentativa %d/%d, espera %u ms",
               erroTexto, recon.tentativa, NV_RECON_MAX,
               nv_recon_espera_ms(recon.tentativa));
      marco(m);
      tocando = 0;
    } else {
      if (recon.esgotou) marco("reconexao: desistiu depois de " NV_RECON_MAX_TXT " tentativas");
      houveErro = 1;
      marco("avplay: onerror");
    }
  }

  if (pronto && !estavaPronto) {
    marco("avplay prepared");
    // #202: the stretch that the .wgt did not separate in the log (open -> prepared).
    if (aberturaEm) printf("[player] load->1o quadro %u ms (avplay prepared)\n",
                           (unsigned)(SDL_GetTicks() - aberturaEm));
    lerFaixas();
    lerInfoFluxo();
  }
  if (pronto && !faixasLidas) lerFaixas();
  // The position at the drop, after the tracks (changing a track can restart the decode).
  if (reconBuscar >= 0.0 && pronto) {
    if (recarregarPausa >= 0) {
      if (AVN("buscar", reconBuscar * 1000.0) < 1) houveErro = 1;
      else posSeg = reconBuscar;
    } else if (reconBuscar > 1.0) video_buscar(reconBuscar);
    reconBuscar = -1.0;
  }
  if (recarregarPausa >= 0 && (pronto || houveErro || terminou)) {
    int pausado = recarregarPausa;
    recarregarPausa = -1;
    if (pronto && !houveErro && pausado) {
      if (AVN("pausar", 1) < 1) houveErro = 1;
      else tocando = 0;
    }
  }

  // MKV PROBE. Trigger different from the LG one, explained in the block for `mkvPendente`: with no bufferRange, the sign that there is spare bandwidth is that time has already moved.
  if (mkvPendente && !fioMkvVivo && urlAtual[0] && posSeg >= 5.0)
    video_sondar_mkv_agora();
}

// Ver video.h e a mesma dupla em video.c.
int video_mkv_sondado(void) {
  if (!urlAtual[0] || fonteMp4) return 2;
  return (mkvPendente || fioMkvVivo) ? 0 : 1;
}

void video_sondar_mkv_agora(void) {
  if (!mkvPendente || fioMkvVivo || !urlAtual[0]) return;
  mkvPendente = 0;
  fioMkvVivo = 1;
  if (pthread_create(&fioMkv, NULL, lerMkv, NULL) != 0) fioMkvVivo = 0;
  else pthread_detach(fioMkv);
}

void video_parar(void) {
  nv_recon_zerar(&recon);
  reconFaixasPend = 0; reconBuscar = -1.0;
  recarregarPausa = -1; pausaPedida = 0;
  seekEm = 0; mkvPendente = 0;
  roiResetTentativas = 0;
  if (temAvplay) AV0("parar");
  ativo = tocando = pronto = terminou = 0;
  posSeg = durSeg = 0;
  nAudio = nLeg = 0; audioAtual = 0; legAtual = -1; faixasLidas = 0;
  urlAtual[0] = 0;
}

// A silent trailer in the background does not go through AVPlay on this target (trailer.c uses the YouTube embed); the volume is left to the TV.
void video_volume(int pct) { (void)pct; }
void video_recorte_reaplicar(void) {
  if (!roiResetTentativas || !temAvplay || !ativo ||
      (int)(SDL_GetTicks() - roiResetEm) < 0) return;
  --roiResetTentativas;
  roiResetEm = SDL_GetTicks() + 250;
  roiAplicar(0, 0, 0, 0);
}
// Tizen: AVPlay receives the rectangle in 1920x1080 screen units from the firmware itself, unrelated to the GL drawable; nothing to scale (#176 is LG only).
void video_escala_definir(int sw, int sh) { (void)sw; (void)sh; }

void video_pausar(int pausado) {
  if (!temAvplay || !ativo) return;
  if (AVN("pausar", pausado ? 1 : 0) >= 1) {
    tocando = !pausado; pausaPedida = !!pausado;
    if (recarregarPausa >= 0) recarregarPausa = pausaPedida;
  }
}

int video_pausa_confirmada(void) {
  // Reads the REAL state of AVPlay; setVolume does not exist on this backend. A p.pause that threw an exception must not allow hidden audio on the Home screen.
  return temAvplay && ativo && pronto && !houveErro && !video_reconectando() &&
         avChamar("pausa_confirmada", NULL, 0, 0, 0, 0, NULL, 0) >= 1;
}

void video_buscar(double segundos) {
  if (!temAvplay || !ativo) return;
  if (segundos < 0) segundos = 0;
  posSeg   = segundos;         // a barra responde na hora
  terminou = 0;
  seekAlvo = segundos;
  seekEm   = SDL_GetTicks() + SEEK_REPOUSO_MS;
}

// The plane's rectangle, in 1920x1080. The screen limit is the same as the LG path and, as a precaution, equivalent: a hardware plane does not crop the excess, and there is no reason to find out on the Samsung TV whether the behavior is "crops" or "erases".
// Applies the rectangle AS IS, without clamping. This is the single point that talks to AVPlay and remembers what is already in force. The memory matters because whoever asks for the window before there is a session (main.c does this) needs it re-sent on open.
static int aplicarRect(int x, int y, int w, int h) {
  if (w < 1 || h < 1) return 0;
  if (x == janX && y == janY && w == janW && h == janH) return 1;
  if (!temAvplay || !ativo) { janX = x; janY = y; janW = w; janH = h; return 1; }
  printf("[video] plano %d,%d %dx%d\n", x, y, w, h); fflush(stdout);
  // THE RETURN VALUE MATTERS, and it was being thrown away. The "rect" op of the JS returns 0 when setDisplayRect throws, and this side had already written janX/janY/janW/janH BEFORE calling. Result: the plane stayed where it was, the C came to believe it was in the new place, and the next call with the same rectangle left through the equality `return` without trying again. The failure was silent in both directions: no log, no retry.
  if (avChamar("rect", NULL, x, y, w, h, NULL, 0) < 1) {
    printf("[video] o setDisplayRect RECUSOU %d,%d %dx%d (a tela e 1920x1080)\n",
           x, y, w, h);
    fflush(stdout);
    return 0;
  }
  janX = x; janY = y; janW = w; janH = h;
  return 1;
}

// Sends AVPlay the crop that avroi_pedido decides. Returns 1 if it sent it.
static int roiAplicar(int sx, int sy, int sw, int sh) {
  int o[4], k = avroi_pedido(roiAtivo, sx, sy, sw, sh,
                             (int)video_largura(), (int)video_altura(), o);
  if (!k) return 0;
  double r = avChamar("roi", NULL, o[0], o[1], o[2], o[3], NULL, 0);
  if (r < 1) {
    // Only a missing API rules out a stale crop; rejection must retry.
    if (r < 0) { roiAtivo = 0; roiResetTentativas = 0; }
    return 0;
  }
  roiAtivo = k == 1;
  roiResetTentativas = 0;
  return 1;
}

static void janelaGrampeada(int x, int y, int w, int h) {
  // CLAMPS TO THE SCREEN, and only this path clamps. See video_janela_fonte: the emulated crop NEEDS a rectangle that sticks out of the screen, and passing it through here was what cancelled the whole zoom.
  if (w < 1 || h < 1) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > 1920) w = 1920 - x;
  if (y + h > 1080) h = 1080 - y;
  aplicarRect(x, y, w, h);
}

// Simple destination = the whole frame. An old crop (a zoom that was left on, a thumbnail, a new title) would stretch the image inside this rectangle, so it is cleared first.
void video_janela(int x, int y, int w, int h) {
  roiResetTentativas = 0;
  if (roiAtivo && !roiAplicar(0, 0, 0, 0) && roiAtivo) {
    roiResetTentativas = 3;
    roiResetEm = SDL_GetTicks() + 250;
  }
  janelaGrampeada(x, y, w, h);
}

// SOURCE CROP: setVideoRoi (see the "roi" op in the JS).
//
// On webOS the real zoom is the sourceInput/displayOutput pair of tv.display (via AcbAPI_setCustomDisplayWindow): asking for a SMALLER piece of the decoded frame for the same destination is what removes the black bar built into the file from view. AVPlay only has setDisplayRect, which is the DESTINATION, and setDisplayMethod, which picks between fitting and filling. Neither reads coordinates of the decoded frame.
//
// So here the source crop is DISCARDED and only the destination counts. The practical effect: the zoom modes keep changing the size of the video area on screen (which player.c already computes), but a 2.39:1 file delivered inside a 16:9 frame keeps its built-in black bar. I preferred losing the zoom to pretending it exists: inflating the destination beyond the screen would be the other path, and that is exactly what ERASES the plane on the LG.
// EMULATED CROP THROUGH THE DESTINATION RECTANGLE.
//
// webOS crops by the SOURCE: the ACB accepts (sx,sy,sw,sh) of the decoded frame plus a destination, and the player's aspect modes come out of that. AVPlay has NO source rectangle, only setDisplayRect. The first version of this discarded the source and applied only the destination, and the result was that EVERY aspect mode drew the same rectangle: on the TV the crop button changed nothing, in any mode. That is how the defect showed up.
//
// The formula that replaces it: drawing the crop (sx,sy,sw,sh) inside (dx,dy,dw,dh) is the SAME as drawing the WHOLE frame in a larger rectangle, shifted so the wanted piece lands on the destination.
//
//   scale = dw/sw            (how much the source is enlarged)
//   W = qw * scale           (the whole frame at that scale)
//   X = dx - sx * scale      (moves the origin back so the crop lands on dx)
//
// What is left sticking out of the screen is what the crop would discard.
//
// IT WAS THIS CODE THAT CLAMPED, NOT THE FIRMWARE. The previous comment here said "not verified whether the firmware accepts a rectangle that sticks out of the screen; if it clamps, the zoom keeps having no effect", and the suspicion pointed outward. The cause was two calls above: this calculation produced the rectangle larger than the screen, on purpose, and handed it to video_janela, which CLAMPS (x<0 becomes 0 and the width shrinks with it). The crop was undone on the way, every time, and the aspect button changed nothing, which is the report "on Tizen the image zoom does not work in the player".
//
// Now it goes through aplicarRect, which does not clamp. Still NOT VERIFIED whether the Samsung firmware honors a rectangle off the screen or clamps it itself. The difference is that now, if it does not work, the cause is on its side, and the log below shows exactly the rectangle requested.
void video_janela_fonte(int sx, int sy, int sw, int sh,
                        int dx, int dy, int dw, int dh) {
  roiResetTentativas = 0;
  double qw = video_largura(), qh = video_altura();
  double ex, ey;
  int X, Y, W, H;

  // Without the frame dimensions, or without a real crop, the raw destination is used.
  if (qw < 2.0 || qh < 2.0 || sw <= 0 || sh <= 0) { video_janela(dx, dy, dw, dh); return; }
  // A crop that covers the whole frame AND the no-zoom case: the same thing (video_janela returns the whole frame to the ROI if a zoom left it cropped).
  if (sx <= 0 && sy <= 0 && sw >= (int)qw && sh >= (int)qh) { video_janela(dx, dy, dw, dh); return; }

  ex = (double)dw / (double)sw;
  ey = (double)dh / (double)sh;
  W  = (int)(qw * ex + 0.5);
  H  = (int)(qh * ey + 0.5);
  X  = (int)(dx - sx * ex + 0.5);
  Y  = (int)(dy - sy * ey + 0.5);

  printf("[video] recorte %d,%d %dx%d de %.0fx%.0f -> plano %d,%d %dx%d\n",
         sx, sy, sw, sh, qw, qh, X, Y, W, H);
  fflush(stdout);

  // FIRST THE RIGHT PATH: setVideoRoi crops the SOURCE, which is exactly what sx/sy/sw/sh describe. With it the destination remains the CLAMPED rectangle, always valid, and there is no bet on what the plane does with coordinates off the screen.
  //
  // Samsung documents the ROI together with PLAYER_DISPLAY_MODE_FULL_SCREEN, which is the mode this file already selects on open (see the note above).
  if (roiAplicar(sx, sy, sw, sh)) {
    printf("[video] roi %d,%d %dx%d de %.0fx%.0f (recorte na fonte)\n",
           sx, sy, sw, sh, qw, qh);
    fflush(stdout);
    janelaGrampeada(dx, dy, dw, dh);
    return;
  }

  // IF THE PLANE DOES NOT ACCEPT IT, IT FALLS BACK TO A VALID RECTANGLE.
  //
  // The crop here is emulated: AVPlay does not crop the SOURCE, so the only way out is to enlarge the DESTINATION beyond the screen and count on the excess being discarded. That is a BET on the plane's behavior, and on webOS the same bet proved wrong (see player.c: an invalid rectangle does not become a crop, the plane erases). This file had never run on a Samsung TV when it was written.
  //
  // The owner reported on 17/09 that the crop button "does not work" on this TV. Without this branch, a refused setDisplayRect left the video stuck on the previous rectangle forever, which is exactly "the button does nothing".
  //
  // Now: it tries the crop; if the plane refuses, it falls back to the CLAMPED destination, which is always valid. The zoom does not happen (AVPlay cannot do it), but the image stays on screen and the log says which of the two happened.
  if (!aplicarRect(X, Y, W, H)) {
    printf("[video] recorte nao suportado nesta TV: usando o destino inteiro\n");
    fflush(stdout);
    video_janela(dx, dy, dw, dh);
  }
}

const char *video_url_atual(void) { return urlAtual; }
double video_pos(void)        { return posSeg; }
double video_duracao(void)    { return durSeg; }
// AVPlay only reports a PERCENTAGE of buffering (onbufferingprogress), never a moment in time. 0 is what video.h defines as "unknown"; the caller already handles it.
double video_buffer_fim(void) { return 0; }
// SAMSUNG (.wgt): AVPlay only gives the buffering PERCENTAGE (onbufferingprogress, 100 on onbufferingcomplete); no bytes, seconds, connections or frames. The host is that of the requested link.
void video_estatisticas(VideoStats *s) {
  video_stats_vazio(s);
  if (urlAtual[0]) s->bufferPct = bufPct < 0 ? 0 : bufPct > 100 ? 100 : bufPct;
  vazao_host_publico(urlAtual, s->host, sizeof s->host);
}
// AVPlay does not expose the bufferingStart/End pair; without a signal, it never claims a stall.
unsigned video_bufferando_ms(void) { return 0; }
void video_definir_reconexao(int sim) { reconProxima = sim ? 1 : 0; }
int  video_reconectando(void) {
  return nv_recon_ativa(&recon) && (recon.pendente || !pronto) ? recon.tentativa : 0;
}
int    video_tocando(void)    { return tocando; }
int    video_pronto(void)     { return pronto; }
int    video_ativo(void)      { return ativo; }
// 1 after an onerror of AVPlay on the current source. It is the same contract as video.c (webOS): app.c uses this in the channel watchdog to skip the dead source without waiting for the deadline. Without this definition the Tizen target did not even link.
int    video_falhou(void)     { return houveErro; }
const char *video_erro_texto(void) { return houveErro ? erroTexto : ""; }
int    video_decoder_anunciou(void) { return 1; }
// AVPlay does not separate "unsupported audio" from a general error; no dedicated signal.
int    video_audio_nao_suportado(void) { return 0; }
int  video_seek_desistiu(void) { return 0; }
// Real end of AVPlay (onstreamcompleted), not the displayed destination of a seek.
int    video_terminou(void)   { return terminou; }
int    video_conflito_recurso(void) { return 0; }

double video_creditos(void) {
  double dur;
  if (creditosNomeado > 1.0) return creditosNomeado;
  dur = video_duracao();
  if (creditosUltimo > 1.0 && dur > 1.0 && creditosUltimo > dur * 0.75)
    return creditosUltimo;
  return 0.0;
}

int  video_n_audio(void)   { return nAudio; }
int  video_n_legenda(void) { return nLeg; }
const VideoFaixa *video_audio(int i)   { return (i >= 0 && i < nAudio) ? &faixaAudio[i] : NULL; }
const VideoFaixa *video_legenda(int i) { return (i >= 0 && i < nLeg) ? &faixaLeg[i] : NULL; }
int video_legenda_ordinal_mkv(int i) { return i >= 0 && i < nLeg ? faixaLeg[i].ordinalMkv : -1; }
int  video_audio_atual(void)   { return audioAtual; }
int  video_legenda_atual(void) { return legAtual; }

// WITHOUT EQUIVALENT, so they return "don't know" instead of a guess.
//
// On webOS these three come from the videoInfo/sourceInfo of uMS, which describes the layer that ARRIVED at the decoder. AVPlay does not publish hdrType, nor the "immersive"/ATMOS mark of an audio track: getTotalTrackInfo brings codec and language, nothing about HDR or audio objects.
//
// With "unknown" and 0, player.c (lines 1480-1482) draws no badge at all: neither "Dolby Vision", nor "HDR10", nor "Dolby Atmos". That is the correct result. The LG path already learned this the expensive way: a file announced as DV came back as HDR10 in videoInfo, and the badge taken from the SOURCE'S CLAIM lied. Reading the addon's claim here (dvPedido is stored just below) would repeat exactly that error, now without even having the pipeline to refute it.
int  video_tem_atmos(void)        { return 0; }
int  video_tem_dolby_vision(void) { return 0; }
const char *video_hdr(void)       { return "desconhecido"; }

int  video_largura(void)          { return vidW; }
int  video_altura(void)           { return vidH; }

// NO EQUIVALENT ON THIS TARGET, so it answers 0 instead of pretending.
//
// On webOS the app NEGOTIATES the hdrType with the ACB and can renegotiate without HDR; here the HDR pipeline is decided by the firmware's AVPlay, from the stream itself: there is no field this side could contradict. The interface reads video_pode_forcar_sdr precisely so as not to offer an inert button.
// See the note in video.h: the three APIs were tested on this TV and none of them crops the common video source.
int  video_recorte_fonte(void) { return 0; }

int  video_pode_forcar_sdr(void) { return 0; }
void video_forcar_sdr(void) { }

// SPEED (#202): no line on this target. webapis.avplay.setSpeed takes an INTEGER trick play value (-16..16), without 1.25x/1.5x and with no guarantee that audio follows. The Nuvio web app also offers only 1x on AVPlay.
int  video_velocidade_suportada(void) { return 0; }
void video_velocidade(int c) { (void)c; }
int  video_velocidade_atual(void) { return 100; }
void video_velocidade_recusada(void) {}
int  video_velocidade_bloqueada(void) { return 0; }

// Stored and NOT USED on AVPlay: there is no way to ask the player for a Dolby Vision layer. It is recorded so it does not look forgotten, and for the day Samsung exposes something equivalent.
// ADDON HEADERS ON THE TIZEN TARGET: NOT YET IMPLEMENTED, ON PURPOSE. See the long note at the end of this file.
void video_definir_cabecalhos(const char *cabs) { (void)cabs; }
const char *video_cabecalhos(void) { return ""; }

void video_definir_dv(int dv) { dvPedido = dv ? 1 : 0; (void)dvPedido; }
void video_definir_mp4(int ehMp4) { fonteMp4 = ehMp4; }

void video_escolher_audio(int i) {
  const VideoFaixa *f = video_audio(i);
  if (!temAvplay || !ativo || !f) return;
  // setSelectTrack wants the type in UPPERCASE and the ABSOLUTE index returned by getTotalTrackInfo, not the position in our filtered list. Hence f->numero.
  avChamar("faixa", "AUDIO", f->numero, 0, 0, 0, NULL, 0);
  audioAtual = i;
}

void video_escolher_legenda(int i) {
  if (!temAvplay || !ativo) return;
  if (i < 0) {
    AVN("leg_mudo", 1);
    legAtual = -1;
    return;
  }
  { const VideoFaixa *f = video_legenda(i);
    if (!f) return;
    AVN("leg_mudo", 0);
    avChamar("faixa", "TEXT", f->numero, 0, 0, 0, NULL, 0);
    legAtual = i; }
}

int video_legenda_nativa(char *dst, int tam) {
  static int avisou;
  int n;
  if (!dst || tam < 2) return 0;
  dst[0] = 0;
  if (!temAvplay || !ativo || legAtual < 0) return 0;
  n = (int)avChamar("leg_texto", NULL, 0, 0, 0, 0, dst, tam) - 1;
  // One line per process when the first text arrives: it is the proof, in the records, that the firmware delivers the embedded subtitle by callback.
  if (n > 0 && !avisou) {
    avisou = 1;
    printf("[video] legenda embutida: onsubtitlechange entregando texto (%d evento(s))\n", n);
    fflush(stdout);
  }
  return dst[0] != 0;
}

// NO USEFUL EQUIVALENT: setExternalSubtitlePath only accepts a LOCAL PATH.
//
// The LG uMS downloads the URL by itself: the app only points setSubtitleSource at it. AVPlay does not: setExternalSubtitlePath wants a file in the widget's filesystem, and the OpenSubtitles subtitle arrives over the network (src/legenda.c). Writing to Emscripten's MEMFS does not solve it, because that filesystem is a WASM invention the firmware cannot see; it would write to a path AVPlay cannot open, and the symptom would be the usual silence.
//
// So this function FAILS on purpose, with a log. The fallback already exists and is in use: the app knows how to draw subtitles in GL on its own (src/legenda.c does the download and the drawing, and VideoLegendaEstilo.familia was created precisely for this overlay). The caller loses nothing beyond the sync done by the pipeline.
//
// A local path would only exist if the .wgt wrote the .srt via tizen.filesystem into an app folder and passed that path here. That is a request for the JS side/config.xml, not for this file, and it has not been made.
void video_legenda_externa(const char *url) {
  if (!url || !*url) return;
  printf("[video] legenda externa nao vai pelo AVPlay (so aceita caminho local); "
         "o overlay GL continua sendo o caminho; fonte id=%08x\n",
         video_id_fonte(url));
  fflush(stdout);
  marco("avplay: legenda externa recusada (URL de rede)");
}

// STORED, not applied to the player.
//
// The five uMS style methods (setSubtitleFontSize, charColor, bgOpacity, position, charEdgeType) have no AVPlay counterpart: its subtitle API is a file path and the onsubtitlechange event. This copy still has no consumer: player.c uses its own legEstilo for the EXTERNAL overlay. Embedded subtitles follow the native drawing requested by leg_mudo=0.
void video_legenda_estilo(const VideoLegendaEstilo *e) {
  if (!e) return;
  estilo = *e;
  temEstilo = 1;
  (void)estilo; (void)temEstilo;
}

void video_encerrar(void) {
  if (!ligado) return;
  video_parar();
  if (temAvplay) AV0("encerrar");
  ligado = 0;
}

#endif  /* __EMSCRIPTEN__ && !NV_VIDAA */
