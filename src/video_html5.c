// Video playback on the Hisense VIDAA OS target, through a plain <video> element of the
// embedded Chromium: there is no webapis.avplay (Samsung) nor uMS over LS2 (LG) in this
// browser. Companion of src/video_tizen.c: same video.h, same composition model (plane behind
// the GL canvas, transparent hole above it, see gfx_furo in player.c), same single port to the JS.
//
// NOTHING HERE HAS BEEN RUN ON A VIDAA TV: there is no such TV on this bench. What is verified
// (see tests/vidaa-video-contract.cjs and the report of this task): the syntax compiles under emcc;
// the nv_av bridge runs against a <video>/document mock written for this test, covering state,
// generation, buffering, tracks, hidden subtitles and the native HLS / hls.js / failure decision.
// This does NOT prove that the TV's Chromium accepts HLS, that the clipping layout is correct on
// a real screen, or that hls.js 1.7.3 runs on its engine.
//
// WHY THE <video> IS NEITHER MUTED NOR object-fit:cover (unlike the muted trailer in trailer.c,
// which reuses the SAME element pattern behind the canvas): the trailer is decorative and always
// crops to fill; the main player needs real volume and the SOURCE crop that video.h itself asks
// for (video_janela_fonte). A fixed object-fit would rule out the "recortar" zoom that
// video_recorte_fonte() promises here.
//
// SOURCE CROP: WITHOUT A HARDWARE PLANE, CSS DOES THE WORK.
// On webOS and Tizen the source is cropped by the pipeline (AcbAPI/setVideoRoi) and the C side
// only sends coordinates; here there is no pipeline under our control, and the only thing the page
// can crop is the DOM element itself. The technique: a wrapper DIV (`overflow:hidden`) the size of
// the DESTINATION, with the <video> inside ENLARGED and SHIFTED so that only the requested piece of
// the SOURCE falls inside the wrapper. It is the same enlarge-and-shift that the video_tizen.c comment
// describes for the case where AVPlay refuses the ROI, except that here it is the NORMAL path,
// guaranteed by CSS itself, and not a bet on what a hardware plane does with a rectangle off screen.
// Consequence: video_recorte_fonte() here ALWAYS returns 1.
//
// THREAD: THE <video> CALLBACKS ONLY EXIST IN THE PAGE DOM (main thread).
// The same problem is documented in video_tizen.c for webapis.avplay: an EM_JS called from a worker
// runs in the WORKER's JS scope, where there is no document and no <video> element at all. The fix
// is the same here, adapted: avChamar() checks emscripten_is_main_browser_thread() and, outside it,
// crosses over via emscripten_proxy_sync to the main thread. The difference is that this file also
// has to compile in the --um-fio variant (tools/tizen.sh --vidaa --um-fio), which runs without -pthread:
// there only the main thread exists, so the crossing is unnecessary and the code that implements it
// is left out with #if defined(__EMSCRIPTEN_PTHREADS__), the macro emcc itself defines when -pthread is on.
//
// WHAT HAS NO EQUIVALENT (degrades honestly, as on Tizen):
//   * per-request HTTP headers (Referer): a <video src> sends no header at all.
//     video_definir_cabecalhos stays a stub, as on Tizen.
//   * external subtitles by URL: the app already knows how to draw subtitles in GL by itself
//     (src/legenda.c); video_legenda_externa refuses and relies on that path, as on Tizen. See
//     the comment in the function.
//   * HDR/Dolby Vision/Atmos: there is no browser API for any of the three here (<video>/
//     MediaCapabilities do not expose it reliably across engines); video_hdr() says "unknown" and the
//     badges stay out, the same decision as on Tizen and for the same reason: a missing badge is honest,
//     an invented badge lies to the owner at the moment they trust it most.
//   * MKV probing (chapter credits, track language) WITHOUT -pthread: mkv_faixas_e_caps BLOCKS on HTTP
//     Range and needs its own thread (see the note in video_tizen.c); the --um-fio variant has no thread
//     other than the main one, so video_mkv_sondado() returns 2 ("no probe") there on purpose, documented,
//     instead of freezing the page on a synchronous request in the drawing thread.
#if defined(__EMSCRIPTEN__) && defined(NV_VIDAA)

#include "video.h"
#include "mediaurl.h"
#include "linguas.h"
#include "idioma.h"
#include "marco.h"
#include "mkv.h"
#include <SDL2/SDL.h>
#include <emscripten.h>
#if defined(__EMSCRIPTEN_PTHREADS__)
#include <emscripten/threading.h>
#include <emscripten/proxying.h>
#include <pthread.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// ============================================================================
// THE SINGLE PORT TO THE JS
// ============================================================================
//
// Same design as src/video_tizen.c: a command as TEXT (it shows up in the log of the test double without
// consulting any table), eight or more doubles of output in "state" (one type only, with no offset or
// alignment to get right between C and JS), and dst/dstTam for the operations that return text.
//
// Session state lives on the GLOBAL object (window.__nvav), for the same reason as on Tizen: this block is
// also emitted into the workers' bundle, and each worker would have its own copy if the state lived in a
// module var. Only the copy on the main thread, the only one that reaches here, should count.
EM_JS(double, nv_av, (const char *cmd, const char *txt,
                      double a, double b, double c, double d,
                      char *dst, int dstTam), {
  var op = UTF8ToString(cmd);
  var s  = txt ? UTF8ToString(txt) : "";
  var G = (typeof window !== "undefined") ? window : self;
  if (!G.__nvav) {
    G.__nvav = {
      v: null, wrap: null,     // <video> e o div embrulho que recorta
      hls: null,               // Hls.js instance, when in use
      aberto: 0, tocando: 0, pronto: 0, fim: 0,
      erro: 0, erroCodigo: 0, erroMsg: "",
      larg: 0, alt: 0,
      bufDesde: 0,             // performance.now() of the last "waiting"; 0 = not buffering
      geracao: 0,              // session identity, so late events can ignore themselves
      rect: [0, 0, 1920, 1080],
      crop: null,              // [sx,sy,sw,sh] in the decoded frame's space, or null
      legTxt: "", legN: 0
    };
  }
  var S = G.__nvav;

  function avAgora() {
    try {
      if (typeof performance !== "undefined" && performance && performance.now) return performance.now();
    } catch (e) {}
    return Date.now();
  }

  // Applies the destination rectangle (S.rect, in 1920x1080) and, if a source crop was requested (S.crop),
  // enlarges and shifts the <video> INSIDE the wrapper so that only that piece of the frame is visible: see
  // the large note at the top of the C file. Without a crop, the video fills the whole wrapper (the same
  // "fit and stretch" that Tizen does with FULL_SCREEN, because the destination rectangle that player.c sends
  // already has the right proportion computed).
  function aplicarLayout() {
    if (!S.wrap || !S.v) return;
    var cv = document.getElementById("canvas");
    if (!cv) return;
    var r = cv.getBoundingClientRect();
    var esx = r.width / 1920, esy = r.height / 1080;
    var dx = S.rect[0], dy = S.rect[1], dw = S.rect[2], dh = S.rect[3];
    var cssW = dw * esx, cssH = dh * esy;
    S.wrap.style.left = (r.left + dx * esx) + "px";
    S.wrap.style.top  = (r.top  + dy * esy) + "px";
    S.wrap.style.width  = cssW + "px";
    S.wrap.style.height = cssH + "px";
    var c = S.crop;
    if (c && c[2] > 0 && c[3] > 0 && S.v.videoWidth > 0 && S.v.videoHeight > 0) {
      var qw = S.v.videoWidth, qh = S.v.videoHeight;
      var ex = cssW / c[2], ey = cssH / c[3];
      S.v.style.width  = (qw * ex) + "px";
      S.v.style.height = (qh * ey) + "px";
      S.v.style.left = (-c[0] * ex) + "px";
      S.v.style.top  = (-c[1] * ey) + "px";
    } else {
      S.v.style.width  = "100%";
      S.v.style.height = "100%";
      S.v.style.left = "0px";
      S.v.style.top  = "0px";
    }
  }

  // How far the buffer covers the CURRENT POSITION, in seconds; 0 when no buffered range covers the current
  // instant (video.h defines that as "unknown"). A small 0.5 s margin for the common case where currentTime
  // falls a fraction before the start of the range, through the browser's own rounding.
  function bufferFimAgora() {
    try {
      var b = S.v.buffered, t = S.v.currentTime;
      var i;
      for (i = 0; i < b.length; i++) {
        if (t >= b.start(i) - 0.5 && t <= b.end(i) + 0.001) return b.end(i);
      }
      if (b.length) return b.end(b.length - 1);
    } catch (e) {}
    return 0;
  }

  function fecharTudo() {
    if (S.hls) { try { S.hls.destroy(); } catch (e) {} S.hls = null; }
    if (S.v) {
      try { S.v.pause(); } catch (e) {}
      try { S.v.removeAttribute("src"); S.v.load(); } catch (e) {}
    }
    if (S.wrap && S.wrap.parentNode) { try { S.wrap.parentNode.removeChild(S.wrap); } catch (e) {} }
    S.v = null; S.wrap = null; S.crop = null;
  }

  if (op === "disp") {
    try {
      var t = document.createElement("video");
      return (t && typeof t.play === "function") ? 1 : 0;
    } catch (e) { return 0; }
  }

  if (op === "abrir") {
    var geracao = ++S.geracao;
    fecharTudo();
    S.aberto = 0; S.tocando = 0; S.pronto = 0; S.fim = 0;
    S.erro = 0; S.erroCodigo = 0; S.erroMsg = "";
    S.larg = 0; S.alt = 0; S.bufDesde = 0;
    S.legTxt = ""; S.legN = 0;

    var v;
    try { v = document.createElement("video"); } catch (e) { return 0; }
    if (!v) return 0;
    // NOT muted (unlike the trailer): this is the main playback, with real volume. NOT object-fit:cover: the
    // source crop requested by video_janela_fonte needs the <video> to be able to grow BEYOND the wrapper, and
    // cover would crop in the wrong way.
    v.muted = false;
    v.playsInline = true;
    v.preload = "auto";
    v.controls = false;
    v.style.cssText = "position:absolute;z-index:0;pointer-events:none;background:#000;";
    var wrap = document.createElement("div");
    wrap.style.cssText = "position:absolute;z-index:0;overflow:hidden;pointer-events:none;background:#000;";
    wrap.appendChild(v);
    (document.body || document.documentElement).appendChild(wrap);
    S.v = v; S.wrap = wrap;

    function ehDaSessao() { return S.geracao === geracao && S.v === v; }

    v.addEventListener("loadedmetadata", function () {
      if (!ehDaSessao()) return;
      S.larg = v.videoWidth || 0; S.alt = v.videoHeight || 0;
      S.pronto = 1;
      aplicarLayout();
    });
    v.addEventListener("canplay", function () { if (ehDaSessao()) S.pronto = 1; });
    v.addEventListener("playing", function () { if (ehDaSessao()) { S.tocando = 1; S.bufDesde = 0; } });
    v.addEventListener("pause",   function () { if (ehDaSessao()) S.tocando = 0; });
    // Only marks the START of buffering if none is in progress: two "waiting" in a row without a "playing" in
    // between must not stretch the clock.
    v.addEventListener("waiting", function () { if (ehDaSessao() && !S.bufDesde) S.bufDesde = avAgora(); });
    v.addEventListener("ended",   function () { if (ehDaSessao()) { S.fim = 1; S.tocando = 0; } });
    v.addEventListener("error",   function () {
      if (!ehDaSessao()) return;
      var e = v.error;
      // HLS URL without ".m3u8" (or one that redirects to the manifest) falls through to <video src>; Chromium
      // without native HLS refuses with code 4. Before failing, it tries the same URL through hls.js once.
      if (e && e.code === 4 && !S.pronto && !S.hls && !tentouHls && hlsPossivel()) {
        try { v.removeAttribute("src"); v.load(); } catch (e4) {}
        abrirHls();
        return;
      }
      S.erro = 1; S.erroCodigo = e ? e.code : 0;
      S.erroMsg = "MediaError code=" + (e ? e.code : "?") + " " + (e && e.message ? e.message : "");
    });

    function tentarTocar() {
      if (!ehDaSessao()) return;
      try {
        var pr = v.play();
        if (pr && pr.catch) pr.catch(function () {});
      } catch (e) {}
    }

    S.aberto = 1;
    // Path of the source, without the query string: ".m3u8" is tested against THIS only, so that a signed URL
    // like "...m3u8?token=..." does not escape detection because of the query.
    var caminho = s.split("?")[0].split("#")[0];
    var ehM3u8 = /\\.m3u8$/i.test(caminho);
    var tentouHls = 0;

    // NATIVE HLS: Safari/WebKit can play .m3u8 directly in a <video src>. The TV's Chromium (VIDAA) cannot:
    // canPlayType returns "". The check stays here, and not an "if it is Chromium", because it is exactly the
    // contract MDN documents for this API: ask the engine itself, do not guess from the user agent.
    var nativo = "";
    try { nativo = v.canPlayType("application/vnd.apple.mpegurl"); } catch (e) {}
    function hlsPossivel() { return !nativo && !!window.MediaSource; }

    if (!ehM3u8) {
      v.src = s;
      tentarTocar();
      aplicarLayout();
      return 1;   // progressivo, sem HLS
    }

    if (nativo) {
      v.src = s;
      tentarTocar();
      aplicarLayout();
      return 2;   // HLS por suporte nativo do motor
    }

    if (!window.MediaSource) {
      S.erro = 1; S.erroMsg = "HLS sem suporte nativo e sem MediaSource neste motor";
      return 0;
    }

    return abrirHls();

    function abrirHls() {
      tentouHls = 1;
      function iniciarHls() {
        if (!ehDaSessao()) return;
        try {
          var hls = new window.Hls({ maxBufferLength: 30, maxMaxBufferLength: 60, enableWorker: true });
          S.hls = hls;
          hls.on(window.Hls.Events.ERROR, function (evt, data) {
            if (!ehDaSessao() || !S.hls || S.hls !== hls) return;
            if (!data || !data.fatal) return;
            S.erro = 1;
            S.erroMsg = "hls.js fatal: " + (data.type || "?") + "/" + (data.details || "?");
            try { hls.destroy(); } catch (e2) {}
            if (S.hls === hls) S.hls = null;
          });
          hls.on(window.Hls.Events.MANIFEST_PARSED, function () { tentarTocar(); });
          hls.loadSource(s);
          hls.attachMedia(v);
          aplicarLayout();
        } catch (e3) {
          S.erro = 1; S.erroMsg = "hls.js init: " + e3;
        }
      }

      // Loads hls.min.js ON DEMAND, from the page's own directory (tools/tizen.sh --vidaa already copies
      // tools/vendor/hls.min.js there). "ignore if already loaded": both window.Hls and an already-present
      // <script> tag skip the download again.
      if (window.Hls) {
        iniciarHls();
      } else {
        var sc = document.querySelector('script[data-nv-hls]');
        if (!sc) {
          sc = document.createElement("script");
          sc.src = "hls.min.js";
          sc.setAttribute("data-nv-hls", "1");
          sc.onload = function () { iniciarHls(); };
          sc.onerror = function () {
            if (sc.parentNode) sc.parentNode.removeChild(sc);
            if (!ehDaSessao()) return;
            S.erro = 1; S.erroMsg = "hls.min.js falhou ao carregar";
          };
          (document.head || document.documentElement).appendChild(sc);
        } else {
          sc.addEventListener("load", function () { iniciarHls(); });
        }
      }
      return 3;   // HLS through hls.js (loading may still be in progress)
    }
  }

  if (op === "parar" || op === "encerrar") {
    ++S.geracao;
    fecharTudo();
    S.aberto = 0; S.tocando = 0; S.pronto = 0; S.fim = 0;
    S.erro = 0; S.erroCodigo = 0; S.erroMsg = "";
    S.larg = 0; S.alt = 0; S.bufDesde = 0; S.legTxt = ""; S.legN = 0;
    return 1;
  }

  if (op === "pausar") {
    if (!S.v || !S.aberto) return 0;
    try {
      if (a) { S.v.pause(); }
      else { var pr2 = S.v.play(); if (pr2 && pr2.catch) pr2.catch(function () {}); }
    } catch (e) { return 0; }
    return 1;
  }

  if (op === "buscar") {
    if (!S.v || !S.aberto) return 0;
    S.legTxt = "";   // the speech from before the jump is not valid at the destination (same as Tizen, #122)
    try { S.v.currentTime = a; } catch (e) { return 0; }
    return 1;
  }

  if (op === "volume") {
    if (!S.v) return 0;
    var vv = a; if (vv < 0) vv = 0; if (vv > 100) vv = 100;
    try { S.v.volume = vv / 100; } catch (e) { return 0; }
    return 1;
  }

  // Stores the SOURCE crop (in the decoded frame's space) and applies it right away: you cannot wait for the
  // next "rect", because the caller of video_janela_fonte sends "recorte" and only AFTER the destination (see
  // the C side), and both calls may request the same destination as before. Without applying it here, a new
  // crop with a repeated destination would never appear on screen.
  if (op === "recorte") {
    S.crop = (c > 0 && d > 0) ? [a, b, c, d] : null;
    aplicarLayout();
    return 1;
  }

  if (op === "rect") {
    S.rect = [a, b, c, d];
    aplicarLayout();
    return 1;
  }

  if (op === "estado") {
    // Thirteen doubles, in this order: must match the EST_* enum in the C side. dstTam in BYTES, the same contract as Tizen.
    if (!dst || dstTam < 104) return 0;
    var o = dst >> 3;
    var pos = 0, dur = 0;
    if (S.v) {
      try { pos = +S.v.currentTime || 0; } catch (e) {}
      try { dur = +S.v.duration; if (!isFinite(dur) || dur < 0) dur = 0; } catch (e) {}
      if (S.larg <= 0 && S.v.videoWidth)  S.larg = S.v.videoWidth;
      if (S.alt  <= 0 && S.v.videoHeight) S.alt  = S.v.videoHeight;
    }
    // Total number of tracks, counted the way "faixas" counts them: HLS subtitles can arrive after loadedmetadata,
    // and the C side re-reads the list when this number changes.
    var nFaixas = 0;
    if (S.v) {
      try {
        var ats0 = S.hls ? S.hls.audioTracks : S.v.audioTracks;
        if (ats0) nFaixas += ats0.length;
        if (S.v.textTracks) nFaixas += S.v.textTracks.length;
      } catch (e) {}
    }
    var bufFim = S.v ? bufferFimAgora() : 0;
    var bufMs  = S.bufDesde ? Math.max(0, avAgora() - S.bufDesde) : 0;
    HEAPF64[o + 0]  = pos;
    HEAPF64[o + 1]  = dur;
    HEAPF64[o + 2]  = S.tocando ? 1 : 0;
    HEAPF64[o + 3]  = S.pronto  ? 1 : 0;
    HEAPF64[o + 4]  = S.aberto  ? 1 : 0;
    HEAPF64[o + 5]  = S.larg;
    HEAPF64[o + 6]  = S.alt;
    HEAPF64[o + 7]  = S.erro ? 1 : 0;
    HEAPF64[o + 8]  = S.fim  ? 1 : 0;
    HEAPF64[o + 9]  = bufFim;
    HEAPF64[o + 10] = bufMs;
    HEAPF64[o + 11] = S.erroCodigo || 0;
    HEAPF64[o + 12] = nFaixas;
    return 1;
  }

  if (op === "erro_msg") {
    if (!dst || dstTam < 2) return 0;
    stringToUTF8(S.erroMsg || "", dst, dstTam);
    return 1;
  }

  // "<A|T>\t<index>\t<language>\t<label>\t<mkvOrdinal>\n" per track: the same line format that video_tizen.c uses
  // for "faixas", so the same parser can be reused on the C side (lerFaixas). mkvOrdinal is always -1 here: the
  // browser does not give the Matroska TrackNumber, and only the MKV probe (aplicarIdiomasDoMkv) fills the language
  // in later, by COUNT, as on Tizen.
  if (op === "faixas") {
    if (!S.v || !dst || dstTam < 4) return 0;
    var out = "", n = 0;
    try {
      var ats = S.hls ? S.hls.audioTracks : S.v.audioTracks;
      if (ats) {
        for (var i = 0; i < ats.length; i++) {
          var at = ats[i];
          var lang = ("" + (S.hls ? at.lang || "" : at.language || "")).toLowerCase();
          if (lang === "und") lang = "";
          var rot = "" + (S.hls ? at.name || "" : at.label || "");
          out += "A\\t" + i + "\\t" + lang + "\\t" + rot.replace(/[\\t\\n]/g, " ") + "\\t-1\\n";
          n++;
        }
      }
    } catch (e) {}
    try {
      var tts = S.v.textTracks;
      if (tts) {
        for (var j = 0; j < tts.length; j++) {
          var tt = tts[j];
          var lang2 = ("" + (tt.language || "")).toLowerCase();
          if (lang2 === "und") lang2 = "";
          var rot2 = "" + (tt.label || "");
          out += "T\\t" + j + "\\t" + lang2 + "\\t" + rot2.replace(/[\\t\\n]/g, " ") + "\\t-1\\n";
          n++;
        }
      }
    } catch (e) {}
    stringToUTF8(out, dst, dstTam);
    return n;
  }

  if (op === "faixa") {
    if (!S.v) return 0;
    if (s === "AUDIO") {
      if (S.hls) {
        S.hls.audioTrack = a | 0;
        return 1;
      }
      var ats2 = S.v.audioTracks;
      if (!ats2) return 0;
      for (var k = 0; k < ats2.length; k++) ats2[k].enabled = (k === (a | 0));
      return 1;
    }
    if (s === "TEXT") {
      var tts2 = S.v.textTracks;
      if (!tts2) return 0;
      for (var m = 0; m < tts2.length; m++) {
        if (m === (a | 0)) {
          // 'hidden' and never 'showing': the app draws the subtitle itself (video_legenda_nativa), the same contract as
          // the AVPlay onsubtitlechange (#122): the engine delivers the text, not the drawing.
          tts2[m].mode = "hidden";
          if (!tts2[m].__nvOuvida) {
            tts2[m].__nvOuvida = 1;
            tts2[m].addEventListener("cuechange", function () {
              var cues = this.activeCues;
              var ativa = (cues && cues.length) ? cues[cues.length - 1] : null;
              S.legTxt = ativa ? ("" + (ativa.text || "")) : "";
              S.legN = (S.legN | 0) + 1;
            });
          }
        } else {
          tts2[m].mode = "disabled";
        }
      }
      return 1;
    }
    return 0;
  }

  if (op === "leg_mudo") {
    if (!S.v) return 0;
    if (a) {
      try {
        var tts3 = S.v.textTracks;
        if (tts3) for (var p = 0; p < tts3.length; p++) tts3[p].mode = "disabled";
      } catch (e) {}
      S.legTxt = "";
    }
    return 1;
  }

  if (op === "leg_texto") {
    if (!dst || dstTam < 2) return 0;
    stringToUTF8(S.legTxt || "", dst, dstTam);
    return (S.legN | 0) + 1;
  }

  return 0;
});

// Indices of the "state" vector. Must match the order written in the JS above.
enum { EST_POS, EST_DUR, EST_TOCANDO, EST_PRONTO, EST_ABERTO,
       EST_LARG, EST_ALT, EST_ERRO, EST_FIM, EST_BUFFIM, EST_BUFMS,
       EST_ERRCODE, EST_NFAIXAS, EST_N };

#if defined(__EMSCRIPTEN_PTHREADS__)
// Same thread crossing that video_tizen.c uses for webapis.avplay: the request travels as a POINTER to a struct
// on the caller's stack (shared memory with -pthread, synchronous call, the stack stays alive).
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

static em_proxying_queue *filaPrincipal;
static pthread_once_t filaUmaVez = PTHREAD_ONCE_INIT;
static void criarFila(void) { filaPrincipal = em_proxying_queue_create(); }
static void executarNoPrincipalV(void *arg) { (void)executarNoPrincipal((int)(uintptr_t)arg); }
#endif

static double avChamar(const char *cmd, const char *txt,
                       double a, double b, double c, double d,
                       char *dst, int dstTam) {
  if (!strcmp(cmd, "abrir")) txt = nv_media_url(txt);
#if defined(__EMSCRIPTEN_PTHREADS__)
  Pedido p;
  p.cmd = cmd; p.txt = txt;
  p.a = a; p.b = b; p.c = c; p.d = d;
  p.dst = dst; p.dstTam = dstTam; p.res = 0;
  if (emscripten_is_main_browser_thread()) {
    executarNoPrincipal((int)(uintptr_t)&p);
  } else {
    pthread_once(&filaUmaVez, criarFila);
    emscripten_proxy_sync(filaPrincipal,
                          emscripten_main_runtime_thread_id(),
                          executarNoPrincipalV, &p);
  }
  return p.res;
#else
  // --um-fio build (no -pthread, see tools/tizen.sh): there is only the main thread, so calling nv_av directly is
  // always calling on the thread that matters. There is no proxy queue to create or to leak.
  return nv_av(cmd, txt, a, b, c, d, dst, dstTam);
#endif
}

#define AV0(cmd)              avChamar((cmd), NULL, 0, 0, 0, 0, NULL, 0)
#define AVS(cmd, s)           avChamar((cmd), (s), 0, 0, 0, 0, NULL, 0)
#define AVN(cmd, n)           avChamar((cmd), NULL, (n), 0, 0, 0, NULL, 0)

// ============================================================================
// ESTADO, espelhando o que video.h expoe
// ============================================================================
static int    ligado;        // video_iniciar deu certo
static int    temVideo;      // document.createElement('video') funciona
static int    ativo;         // there is an open session, and this is what opens the hole
static int    tocando, pronto, fim;
static double posSeg, durSeg, bufFimSeg;
static unsigned bufMs;
static int    vidW, vidH;
static int    houveErro;

static char   urlAtual[NV_MEDIA_URL_MAX];
static int    fonteMp4;
static int    dvPedido;      // addon's claim; not used here (see video_hdr)

static VideoFaixa faixaAudio[NV_FAIXA_MAX], faixaLeg[NV_FAIXA_MAX];
static int nAudio, nLeg, audioAtual, legAtual = -1;
static int faixasLidas;

// DESTINATION rectangle requested by the interface, in 1920x1080. Stored so that the same call is not repeated on
// every frame (the same care as on Tizen/LG).
static int janX, janY, janW = 1920, janH = 1080;

// SOURCE crop in effect (decoded frame space), so that video_recorte_reaplicar can send everything again without the dedup.
static int cropSX, cropSY, cropSW, cropSH, cropAtivo;

// The same advance-with-rest as on Tizen/LG, for the same reason measured there: holding the arrow produces several
// seeks in under 1 s, and only the last one matters.
#define SEEK_REPOUSO_MS 350
static double seekAlvo;
static Uint32 seekEm;

// MKV probe: it only exists with real -pthread (see the large note at the top of the file). Without it,
// video_creditos() stays at 0 ("the file does not say") and video_mkv_sondado() returns 2 ("no probe"), both already
// defined by video.h for the case where the information simply does not exist.
static double creditosNomeado, creditosUltimo;
#if defined(__EMSCRIPTEN_PTHREADS__)
static pthread_t fioMkv;
static int       fioMkvVivo, mkvPendente;
// Defined well below (next to aplicarIdiomasDoMkv); video_sondar_mkv_agora uses it before it exists in the file.
static void *lerMkv(void *arg);
#endif

static VideoLegendaEstilo estilo = { 120, 0, 0, 3, 1, 0, 0, 0 };
static int temEstilo;

// Defined well below: video_bombear() calls it on every transition to "ready", before it exists in the file
// (the same forward-declaration order that video_tizen.c uses for aplicarEstilo).
static void lerFaixas(void);

// Addon URLs can carry a token/signature in the query: they never go into the log in full (#8). Only the HOST,
// which is enough to correlate two lines without exposing any credential.
static void hospedeApenas(const char *url, char *dst, size_t tam) {
  const char *ini, *fim2, *esq;
  size_t n;
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!url) return;
  esq = strstr(url, "://");
  ini = esq ? esq + 3 : url;
  fim2 = ini;
  while (*fim2 && *fim2 != '/' && *fim2 != '?' && *fim2 != '#') fim2++;
  n = (size_t)(fim2 - ini);
  if (n >= tam) n = tam - 1;
  memcpy(dst, ini, n);
  dst[n] = 0;
}

// ============================================================================

int video_iniciar(void) {
  if (ligado) return 1;
  temVideo = (int)AV0("disp");
  ligado = 1;
  if (!temVideo) {
    // Not fatal, and must not look fatal: the same stance as Tizen/LG when the native pipeline does not exist: the
    // rest of the app stays usable.
    printf("[video] elemento <video> indisponivel: sem reproducao neste ambiente\n");
    fflush(stdout);
    marco("video html5 ausente");
    return 0;
  }
  printf("[video] elemento <video> disponivel\n"); fflush(stdout);
  return 1;
}

int video_iniciar_auto(void) { return video_iniciar(); }
// No LS2 hub on this target: nothing here can refuse registration on permission grounds.
int video_registro_negado(void) { return 0; }

int video_tocar(const char *url) {
  double r;
  char host[256];
  if (!url || !*url) return 0;
  if (!ligado) video_iniciar();
  if (!temVideo) return 0;

  creditosNomeado = creditosUltimo = 0.0;
  snprintf(urlAtual, sizeof urlAtual, "%s", url);
  nAudio = nLeg = 0; audioAtual = 0; legAtual = -1; faixasLidas = 0;
  posSeg = durSeg = bufFimSeg = 0; bufMs = 0; vidW = vidH = 0; houveErro = 0; fim = 0;
  seekEm = 0;
  cropAtivo = 0;
#if defined(__EMSCRIPTEN_PTHREADS__)
  mkvPendente = !fonteMp4;
#endif

  r = AVS("abrir", url);
  if (r < 1) {
    marco("html5 video: abrir falhou");
    ativo = 0;
    return 0;
  }
  // ativo=1 ALREADY, before loadedmetadata: this is what opens the hole in player.c, and opening early costs nothing
  // (behind the hole there is only the black <video> for now). The same decision as Tizen/LG.
  ativo = 1;
  hospedeApenas(url, host, sizeof host);
  printf("[video] html5 tocar hls=%s url=%s\n",
         r >= 3 ? "1 hls.js" : (r >= 2 ? "1 nativo" : "0"), host);
  fflush(stdout);
  marco("html5 video aberto");
  // The current rectangle goes along: whoever asked for the window before there was a session (main.c does this)
  // would otherwise be ignored.
  avChamar("rect", NULL, janX, janY, janW, janH, NULL, 0);
  return 1;
}

void video_bombear(void) {
  double est[EST_N];
  int estavaPronto = pronto;

  if (seekEm && SDL_GetTicks() >= seekEm) {
    seekEm = 0;
    AVN("buscar", seekAlvo);
    { char m[48]; snprintf(m, sizeof m, "seek para %ds", (int)seekAlvo); marco(m); }
  }

  if (!temVideo || !ativo) return;

  memset(est, 0, sizeof est);
  if (avChamar("estado", NULL, 0, 0, 0, 0, (char *)est, (int)sizeof est) < 1) return;
  posSeg    = est[EST_POS];
  durSeg    = est[EST_DUR];
  tocando   = est[EST_TOCANDO] != 0;
  pronto    = est[EST_PRONTO]  != 0;
  fim       = est[EST_FIM]     != 0;
  bufFimSeg = est[EST_BUFFIM];
  bufMs     = est[EST_BUFMS] > 0 ? (unsigned)est[EST_BUFMS] : 0;
  if (est[EST_LARG] > 0) vidW = (int)est[EST_LARG];
  if (est[EST_ALT]  > 0) vidH = (int)est[EST_ALT];
  if (est[EST_ERRO] != 0 && !houveErro) {
    houveErro = 1;
    { char msg[256]; msg[0] = 0;
      avChamar("erro_msg", NULL, 0, 0, 0, 0, msg, (int)sizeof msg);
      printf("[video] falhou: codigo=%d %s\n", (int)est[EST_ERRCODE], msg);
      fflush(stdout); }
    marco("html5 video: erro");
  }

  if (pronto && !estavaPronto) {
    printf("[video] metadados %dx%d dur=%.1f\n", vidW, vidH, durSeg);
    fflush(stdout);
    marco("html5 video pronto");
    lerFaixas();
  }
  if (pronto && (int)est[EST_NFAIXAS] != faixasLidas) lerFaixas();

#if defined(__EMSCRIPTEN_PTHREADS__)
  if (mkvPendente && !fioMkvVivo && urlAtual[0] && posSeg >= 5.0)
    video_sondar_mkv_agora();
#endif
}

void video_parar(void) {
  seekEm = 0;
#if defined(__EMSCRIPTEN_PTHREADS__)
  mkvPendente = 0;
#endif
  if (temVideo) AV0("parar");
  ativo = tocando = pronto = fim = 0;
  posSeg = durSeg = bufFimSeg = 0; bufMs = 0;
  nAudio = nLeg = 0; audioAtual = 0; legAtual = -1; faixasLidas = 0;
  cropAtivo = 0;
  urlAtual[0] = 0;
}

void video_pausar(int pausado) {
  if (!temVideo || !ativo) return;
  AVN("pausar", pausado ? 1 : 0);
  tocando = !pausado;
}

void video_volume(int pct) {
  if (!temVideo) return;
  AVN("volume", pct);
}

void video_buscar(double segundos) {
  if (!temVideo || !ativo) return;
  if (segundos < 0) segundos = 0;
  posSeg   = segundos;         // a barra responde na hora
  seekAlvo = segundos;
  seekEm   = SDL_GetTicks() + SEEK_REPOUSO_MS;
}

// Applies the DESTINATION rectangle. Clamped to the screen for contract consistency with the other two targets
// (video.h documents this as universal), even though a plain <div> would have no problem being off screen here:
// there is no hardware plane to "erase".
static int aplicarRect(int x, int y, int w, int h) {
  if (w < 1 || h < 1) return 0;
  if (x == janX && y == janY && w == janW && h == janH) return 1;
  if (!temVideo || !ativo) { janX = x; janY = y; janW = w; janH = h; return 1; }
  if (avChamar("rect", NULL, x, y, w, h, NULL, 0) < 1) return 0;
  janX = x; janY = y; janW = w; janH = h;
  return 1;
}

void video_janela(int x, int y, int w, int h) {
  if (w < 1 || h < 1) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > 1920) w = 1920 - x;
  if (y + h > 1080) h = 1080 - y;
  aplicarRect(x, y, w, h);
}

// A real SOURCE crop, done in CSS (see the large note at the top of the file). "recorte" is sent BEFORE the
// destination on purpose: the JS applies the layout right away in each of the two calls, and if the destination
// does not change (aplicarRect dedup) and only the crop has changed, it is the "recorte" call that must update
// the screen: there is no third call for that.
void video_janela_fonte(int sx, int sy, int sw, int sh,
                        int dx, int dy, int dw, int dh) {
  if (sw <= 0 || sh <= 0) {
    cropAtivo = 0;
    avChamar("recorte", NULL, 0, 0, 0, 0, NULL, 0);
    video_janela(dx, dy, dw, dh);
    return;
  }
  cropAtivo = 1;
  cropSX = sx; cropSY = sy; cropSW = sw; cropSH = sh;
  avChamar("recorte", NULL, sx, sy, sw, sh, NULL, 0);
  video_janela(dx, dy, dw, dh);
}

// Always 1: the crop here is a plain <div overflow:hidden>, not a negotiation with firmware that can refuse (compare
// with Tizen, where setVideoRoi may not exist and the return value matters).
int video_recorte_fonte(void) { return 1; }

void video_recorte_reaplicar(void) {
  if (!temVideo || !ativo) return;
  if (cropAtivo) avChamar("recorte", NULL, cropSX, cropSY, cropSW, cropSH, NULL, 0);
  else           avChamar("recorte", NULL, 0, 0, 0, 0, NULL, 0);
  avChamar("rect", NULL, janX, janY, janW, janH, NULL, 0);   // sem dedup, de proposito
}

const char *video_url_atual(void) { return urlAtual; }
double video_pos(void)        { return posSeg; }
double video_duracao(void)    { return durSeg; }
double video_buffer_fim(void) { return bufFimSeg; }
unsigned video_bufferando_ms(void) { return bufMs; }
int    video_tocando(void)    { return tocando; }
int    video_pronto(void)     { return pronto; }
int    video_ativo(void)      { return ativo; }
int    video_falhou(void)     { return houveErro; }
// The browser cannot tell "source audio with an unsupported codec" from any other media error: the <video> 'error'
// event only has the generic MediaError.code (1..4), with no separate "only the audio failed" from "everything
// failed". Inventing that distinction here would open a second error channel that the browser API does not let us
// close properly: it stays 0, as on Tizen.
int    video_audio_nao_suportado(void) { return 0; }
int    video_terminou(void)   { return fim; }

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

int video_mkv_sondado(void) {
#if defined(__EMSCRIPTEN_PTHREADS__)
  if (!urlAtual[0] || fonteMp4) return 2;
  return (mkvPendente || fioMkvVivo) ? 0 : 1;
#else
  (void)fonteMp4;
  return 2;   // --um-fio build: no thread of its own for the blocking probe (see the note at the top)
#endif
}

void video_sondar_mkv_agora(void) {
#if defined(__EMSCRIPTEN_PTHREADS__)
  if (!mkvPendente || fioMkvVivo || !urlAtual[0]) return;
  mkvPendente = 0;
  fioMkvVivo = 1;
  if (pthread_create(&fioMkv, NULL, lerMkv, NULL) != 0) fioMkvVivo = 0;
  else pthread_detach(fioMkv);
#endif
}

int video_audio_atual(void)   { return audioAtual; }
int video_legenda_atual(void) { return legAtual; }

// Defined below (public API): escolherAudioPreferido uses it before it is defined in the file, the same order as video_tizen.c.
void video_escolher_audio(int i);

// The same logic as Tizen/LG, word for word: without a preference, or without a track that matches, it does not touch
// anything: the choice of the browser (or of the file) is better than one swapped for a guess.
static void escolherAudioPreferido(void) {
  const char *pref = ling_audio();
  int i;
  if (!pref[0] || nAudio < 2) return;
  if (audioAtual >= 0 && audioAtual < nAudio &&
      faixaAudio[audioAtual].idioma[0] &&
      ling_casa(faixaAudio[audioAtual].idioma, pref)) return;
  for (i = 0; i < nAudio; i++) {
    if (!faixaAudio[i].idioma[0] || !ling_casa(faixaAudio[i].idioma, pref)) continue;
    printf("[video] audio preferido: %s (faixa %d de %d)\n",
           ling_nome(faixaAudio[i].idioma), i + 1, nAudio);
    fflush(stdout);
    video_escolher_audio(i);
    return;
  }
  printf("[video] nenhuma faixa de audio em '%s' entre as %d: fica a do arquivo\n",
         pref, nAudio);
  fflush(stdout);
}

#if defined(__EMSCRIPTEN_PTHREADS__)
// The same COUNT-based matching as Tizen (aplicarIdiomasDoMkv): the browser does not give the Matroska TrackNumber, and
// it does not label the language reliably in AudioTrack/TextTrack for embedded tracks (it varies by engine and by
// container), so the language comes from the file's own HEADER: the same probe that LG and Tizen already use for the
// credits, reused here for the language too, and with the SAME safety guard: it only applies when the number of tracks of
// that type matches between the container and the browser. A wrong language is worse than no language.
static void aplicarIdiomasDoMkv(const MkvFaixa *fx, int n) {
  int j, kA = 0, kL = 0, nA = 0, nL = 0, casou = 0;
  const int TIPO_AUDIO = 2, TIPO_LEG = 17;   // TrackType do Matroska

  for (j = 0; j < n; j++) {
    if (fx[j].tipo == TIPO_AUDIO) nA++;
    else if (fx[j].tipo == TIPO_LEG) nL++;
  }
  if (nA != nAudio && nL != nLeg) {
    printf("[mkv] contagem nao bate (container %d audio / %d legenda; navegador "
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
    if (f->idioma[0]) continue;                 // the browser already knew: do not touch
    if (!fx[j].idioma[0] || !strcmp(fx[j].idioma, "und")) continue;
    snprintf(f->idioma, sizeof f->idioma, "%s", fx[j].idioma);
    casou++;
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
    creditosUltimo  = nCaps > 1 ? caps[nCaps - 1].inicio : 0.0;
    printf("[mkv] %d capitulos; creditos nomeados em %.0fs, ultimo em %.0fs\n",
           nCaps, creditosNomeado, creditosUltimo);
    fflush(stdout);
  }
  if (n < 1) marco("mkv: nenhuma faixa lida (nao e MKV, ou Range falhou)");
  else aplicarIdiomasDoMkv(fx, n);
  fioMkvVivo = 0;
  return NULL;
}
#endif // __EMSCRIPTEN_PTHREADS__

// Reads the audio/subtitle track list from the JS and builds the labels. Called when the browser reaches "ready": before
// that, audioTracks/textTracks may not be populated yet.
static void lerFaixas(void) {
  char buf[4096];
  char *linha, *fim2;
  int n;
  buf[0] = 0;
  n = (int)avChamar("faixas", NULL, 0, 0, 0, 0, buf, (int)sizeof buf);
  faixasLidas = n > 0 ? n : 0;
  if (n < 1) return;
  nAudio = nLeg = 0;
  for (linha = buf; *linha; linha = fim2) {
    char tipo;
    int idx = 0, ordinalMkv = -1;
    char idioma[8] = "", rot[48] = "";
    VideoFaixa *f;
    fim2 = strchr(linha, '\n');
    if (fim2) *fim2++ = 0; else fim2 = linha + strlen(linha);
    if (!*linha) continue;
    tipo = linha[0];
    { char *p1 = strchr(linha, '\t');
      char *p2 = p1 ? strchr(p1 + 1, '\t') : NULL;
      char *p3 = p2 ? strchr(p2 + 1, '\t') : NULL;
      char *p4 = p3 ? strchr(p3 + 1, '\t') : NULL;
      if (!p1 || !p2 || !p3 || !p4) continue;
      *p1 = *p2 = *p3 = *p4 = 0;
      idx = atoi(p1 + 1);
      snprintf(idioma, sizeof idioma, "%s", p2 + 1);
      snprintf(rot, sizeof rot, "%s", p3 + 1);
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
    if (idioma[0] && rot[0])
      snprintf(f->rotulo, sizeof f->rotulo, "%s  \xc2\xb7  %s", i18n(ling_nome(idioma)), rot);
    else if (idioma[0])
      snprintf(f->rotulo, sizeof f->rotulo, "%s", i18n(ling_nome(idioma)));
    else if (rot[0])
      snprintf(f->rotulo, sizeof f->rotulo, "%s", rot);
    else
      snprintf(f->rotulo, sizeof f->rotulo, "%s %d",
               i18n(tipo == 'A' ? "Audio" : "Legenda"),
               tipo == 'A' ? nAudio : nLeg);
  }
  printf("[video] faixas: %d audio, %d legenda\n", nAudio, nLeg);
  fflush(stdout);
  escolherAudioPreferido();
}

// NO EQUIVALENT: neither MediaCapabilities nor the <video> videoInfo publishes hdrType/Atmos reliably across engines.
// A missing badge is honest; an invented badge lies to the owner at the moment they trust it most: the same decision as
// Tizen, for the same reason.
int  video_tem_atmos(void)        { return 0; }
int  video_tem_dolby_vision(void) { return 0; }
const char *video_hdr(void)       { return "desconhecido"; }

int  video_largura(void) { return vidW; }
int  video_altura(void)  { return vidH; }

// NO EQUIVALENT: what decides the HDR/color pipeline here is the TV's Chromium engine itself, from the stream, with no
// field this side could contradict: the same decision as Tizen.
int  video_pode_forcar_sdr(void) { return 0; }
void video_forcar_sdr(void) {}

void video_definir_dv(int dv) { dvPedido = dv ? 1 : 0; (void)dvPedido; }

// A <video src> sends no header at all per request (not even Referer): a stub on purpose, the same limitation documented
// in video_tizen.c.
void video_definir_cabecalhos(const char *cabs) { (void)cabs; }

void video_definir_mp4(int ehMp4) { fonteMp4 = ehMp4; }

void video_escolher_audio(int i) {
  const VideoFaixa *f = video_audio(i);
  if (!temVideo || !ativo || !f) return;
  avChamar("faixa", "AUDIO", f->numero, 0, 0, 0, NULL, 0);
  audioAtual = i;
}

void video_escolher_legenda(int i) {
  if (!temVideo || !ativo) return;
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
  if (!temVideo || !ativo || legAtual < 0) return 0;
  n = (int)avChamar("leg_texto", NULL, 0, 0, 0, 0, dst, tam) - 1;
  if (n > 0 && !avisou) {
    avisou = 1;
    printf("[video] legenda embutida: cuechange entregando texto (%d evento(s))\n", n);
    fflush(stdout);
  }
  return dst[0] != 0;
}

// NO USABLE PATH: downloading the subtitle so the app draws it in GL (src/legenda.c) is already the path that works on all
// three targets, and it already has its own style/sync (VideoLegendaEstilo.familia exists for it). A <track kind="subtitles"
// src=...> could, in theory, work here, but only when the subtitle server sends CORS, which typical providers (OpenSubtitles
// behind an addon proxy) do not guarantee, and it would open a SECOND subtitle path with no TV to confirm that it is any good.
// Refused, with a log line: the same semantics as Tizen (video_legenda_externa there also refuses and relies on the GL overlay).
void video_legenda_externa(const char *url) {
  char host[256];
  if (!url || !*url) return;
  hospedeApenas(url, host, sizeof host);
  printf("[video] legenda externa nao vai pelo <video> (sem CORS garantido); "
         "o overlay GL continua sendo o caminho; host=%s\n", host);
  fflush(stdout);
  marco("html5 video: legenda externa recusada (overlay GL cobre)");
}

// STORED, not applied to the <video>: the browser does not have the five uMS style methods (font/color/background/position/border
// for NATIVE subtitles). Embedded subtitles here stay 'hidden' with our own drawing (video_legenda_nativa); external subtitles use
// the GL overlay of player.c/legenda.c, which has its own style: the same non-connection that Tizen documents.
void video_legenda_estilo(const VideoLegendaEstilo *e) {
  if (!e) return;
  estilo = *e;
  temEstilo = 1;
  (void)estilo; (void)temEstilo;
}

void video_encerrar(void) {
  if (!ligado) return;
  video_parar();
  if (temVideo) AV0("encerrar");
  ligado = 0;
}

// Video API that came in after this backend (1.5 to 2.0). The <video> of the browser reconnects by itself, does not compete for
// resources with another app, and does not give error text beyond the MediaError that already goes to the log: neutral responses.
void video_escala_definir(int sw, int sh) { (void)sw; (void)sh; }
void video_definir_reconexao(int sim) { (void)sim; }
int  video_reconectando(void) { return 0; }
int  video_conflito_recurso(void) { return 0; }
int  video_decoder_anunciou(void) { return 1; }
const char *video_erro_texto(void) { return ""; }
int  video_pausa_confirmada(void) { return video_pronto() && !video_tocando(); }

// 2.0.5: statistics and speed. <video> does not expose decoder counters here, and the speed stays at 1x in this backend.
void video_estatisticas(VideoStats *s) { video_stats_vazio(s); }
int  video_velocidade_suportada(void) { return 0; }
void video_velocidade(int c) { (void)c; }
int  video_velocidade_atual(void) { return 100; }
void video_velocidade_recusada(void) {}
int  video_velocidade_bloqueada(void) { return 0; }
int  video_seek_desistiu(void) { return 0; }
const char *video_cabecalhos(void) { return ""; }

#endif // defined(__EMSCRIPTEN__) && defined(NV_VIDAA)
