#include "trailer.h"
#include "plrui.h"
#include "text.h"
#include "layout.h"
#include "ajustes.h"
#include "trailerfonte.h"
#include "extras.h"
#include "linguas.h"
#ifdef NV_ANDROID
void video_android_audio_atraso(int ms);   // video_android.c
#endif
#include "video.h"      // trailer_osd_desenhar reads video_pos/duracao on every target
#ifdef NV_ANDROID
#include "trailerytb.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif

static int    aberto, cheia, comSom;
static unsigned geracao;   // invalidates the player proof even after the trailer closes
static int    falhouUltima;
static GfxRect rect;
static char   fonteAtual[1024];
static Uint32 abertoEm;   // SDL_GetTicks from the opening of the current source, for the log
static int    dono;       // TRAILER_DONO_* (trailer.h)
static int    noCartao;   // trailer_no_cartao: quadro inteiro encaixado no .tpk
static char   donoImdb[32];
static float  faixaBase;  // Casa (2026-12-14): black foot of the slid-up frame, fraction of the window height
static int    falso;      // trailer_teste_falso: 0 off, 1 open without image, 2 playing

void trailer_teste_falso(int tocando) { falso = tocando < 0 ? 0 : 1 + (tocando != 0); }

void trailer_recorte(int vw, int vh, float z, float dw, float dh,
                     int *sx, int *sy, int *sw, int *sh) {
  int w, h;
  // MATTED FRAME (Apple: 1920x804, 3836x1606) has no embedded letterbox: the
  // bar is the film itself fitting 2.39 into 16:9. Fill the screen and crop
  // the SIDES down to 16:9, without the fixed zoom. A 16:9 frame (IMDb, with
  // the bar inside the image) takes the fit zoom. "Original" (1.0) removes no
  // zoom at all on either of the two.
  if (z <= 1.001f) { w = vw; h = vh; }
  else if ((float)vw / (float)vh > 1.85f) { h = vh; w = (int)(vh * 16.0f / 9.0f); if (w > vw) w = vw; }
  else { w = (int)(vw / z); h = (int)(vh / z); }
  // THEN THE "COVER" AT THE DESTINATION. The player stretches the source into
  // the destination rectangle without keeping proportion: the calculation above
  // only served a 16:9 destination. The banner of the Standard layout is 1920x528
  // (3.6:1) and MEASURED in the owner's C9 log (01/10/2026, 1.6.4): "fonte
  // 244,138 1432x804 -> destino 0,0 1920x528", the trailer squashed to half its
  // height, his photo of "just the image squeezed". Crop the source to the
  // destination's proportion, from the centre, as the featured art does (cover).
  //
  // Destination WIDER than the zoom crop: the width grows back to the full frame
  // before the height is cut. The zoom exists to remove the bars at the TOP and
  // BOTTOM; the sides it cut were only there to keep 16:9. On the banner the
  // height left over (528 of 1920) already falls inside the image, with no bar,
  // and the trailer comes out without extra zoom.
  if (dw > 1.0f && dh > 1.0f && w > 0 && h > 0) {
    float ad = dw / dh, af = (float)w / (float)h;
    if (af < ad * 0.995f) {
      float qw = (float)h * ad;
      if (qw > (float)vw) qw = (float)vw;
      w = (int)qw;
      h = (int)(qw / ad);
    } else if (af > ad * 1.005f) {
      w = (int)((float)h * ad);
    }
  }
  // PAIR, as the player does (player.c, aplicarAspecto): the scaler works in
  // 4:2:0 and an odd origin or size gives half a pixel of chroma at the edge,
  // and 803 height was what came out of here.
  w &= ~1; h &= ~1;
  *sw = w; *sh = h;
  *sx = ((vw - w) / 2) & ~1; *sy = ((vh - h) / 2) & ~1;
}

#ifdef __EMSCRIPTEN__
// The iframe sits BEHIND the canvas (z-index 0 against the canvas's 1), in the
// same 16:9 frame that the canvas stylesheet gives it, so the measurements are
// calculated from the REAL rectangle of the canvas in the window, not from a
// direct 1920x1080. `origin` in the embed is what the IFrame API requires to
// accept postMessage; the origin of a wgt is "file://" or "null", and then it
// is left out.
// YouTube trailer subtitles: those of the person's subtitle language, never with
// dubbed audio in that language, never without a track in that language.
// `sub`/`audio` are 2-letter ISO codes ("" = no preference / unknown audio).
EM_JS(void, trailer_js_legenda, (const char *sub, const char *audio), {
  Module.nvLegendaEscolher = function (tracks, s, a) {
    if (!s || s === 'none' || s === a || !tracks) return '';
    for (var i = 0; i < tracks.length; i++) {
      var c = tracks[i] && tracks[i].languageCode;
      if (c && c.slice(0, 2).toLowerCase() === s) return c;
    }
    return '';
  };
  Module.nvLegenda = { sub: UTF8ToString(sub), audio: UTF8ToString(audio) };
});
EM_JS(int, trailer_js_abrir, (const char *fonte, float x, float y, float w, float h, int som, float zoom, const char *proxy), {
  var id = UTF8ToString(fonte);
  var base = proxy ? UTF8ToString(proxy) : '';
  // TWO ELEMENTS, one per source: YouTube id -> <iframe> embed; http URL (IMDb
  // MP4, trailerimdb.h) -> the browser's own <video>, muted by attribute, without
  // AVPlay (opening AVPlay costs ~1.8 s of main thread on this TV, and the hero
  // changes title with every arrow press).
  // No regex with "//" here: the C preprocessor reads it as a comment.
  var ehVideo = (id.indexOf('http://') === 0 || id.indexOf('https://') === 0);
  if (!ehVideo && !/^[A-Za-z0-9_-]{6,20}$/.test(id)) return 0;
  var T = Module.nvTrailer || (Module.nvTrailer = {
    f: null, id: '', estado: -1, som: 0, ehVideo: 0, geracao: 0
  });
  var cv = document.getElementById('canvas');
  if (!cv) return 0;
  var r = cv.getBoundingClientRect();
  var sx = r.width / 1920, sy = r.height / 1080;
  if (!T.f || T.id !== id) {
    var geracao = (T.geracao || 0) + 1;
    if (T.f && T.f.parentNode) { try { if (T.ehVideo) { T.f.pause(); T.f.removeAttribute('src'); T.f.load(); } } catch (e) {} T.f.parentNode.removeChild(T.f); }
    var f;
    if (ehVideo) {
      f = document.createElement('video');
      f.muted = !som; f.autoplay = true; f.playsInline = true; f.preload = 'auto';
      // The previous element can emit `error`/`ended` after being removed. Publishing
      // that state on the global object made the new session close, or get stuck in
      // buffering, as soon as A -> B -> A happened.
      // DIAGNOSTIC (log 1646, Samsung 1.4.1: the C opened the HLS and then there was
      // not ONE line about the video). One line per transition, through the same
      // channel as the printf (window.__nvDiag -> panel, nv-log, "Enviar registro");
      // waiting/stalled only the first of each, so as not to flood it.
      var t0 = Date.now(), vistos = {};
      var diz = function (ev, extra) {
        if (vistos[ev]) return; vistos[ev] = 1;
        var s = '[trailer-js] g' + geracao + ' ' + ev + ' +' + (Date.now() - t0) + 'ms' + (extra ? ' ' + extra : '');
        try { console.log(s); if (window.__nvDiag) window.__nvDiag(s); } catch (e) {}
      };
      f.addEventListener('loadedmetadata', function () { diz('loadedmetadata', f.videoWidth + 'x' + f.videoHeight + ' dur=' + (f.duration || 0).toFixed(1)); });
      f.addEventListener('canplay', function () { diz('canplay'); });
      f.addEventListener('stalled', function () { diz('stalled'); });
      f.addEventListener('playing', function () { diz('playing'); if (T.f === f && T.geracao === geracao) T.estado = 1; });
      f.addEventListener('waiting', function () { diz('waiting'); if (T.f === f && T.geracao === geracao && T.estado === 1) T.estado = 3; });
      f.addEventListener('ended', function () { diz('ended'); if (T.f === f && T.geracao === geracao) T.estado = 0; });
      f.addEventListener('error', function () {
        var me = f.error;
        diz('error', 'code=' + (me ? me.code : '?') + ' ' + (me && me.message ? me.message : ''));
        if (T.f === f && T.geracao === geracao) T.estado = -3;
      });
      setTimeout(function () { if (!vistos.playing && T.f === f) diz('sem playing em 8 s', 'readyState=' + f.readyState + ' networkState=' + f.networkState); }, 8000);
      T.f = f; T.id = id; T.estado = -1; T.som = som; T.ehVideo = 1; T.geracao = geracao;
      f.src = id;
      f.style.cssText = 'position:absolute;border:0;z-index:0;background:#000;pointer-events:none;object-fit:cover;';
      (document.body || document.documentElement).appendChild(f);
      var pr = f.play(); if (pr && pr.catch) pr.catch(function (e) { diz('play() recusado', e && e.name ? e.name : ''); if (T.f === f && T.geracao === geracao) T.estado = -3; });
    } else {
      f = document.createElement('iframe');
      // ERROR 153 (#136, AU7000): the direct embed of a wgt goes without Referer and
      // without origin, and YouTube answers "Video player configuration error". With
      // the recommendations service in the build, the iframe opens ITS page
      // (/v1/trailer/yt), which embeds the player with a valid https origin and passes
      // the postMessage on. Without the service, the direct embed from before.
      var viaProxy = base.indexOf('https://') === 0;
      var org = (location.origin && location.origin !== 'null' && location.origin.indexOf('http') === 0) ? '&origin=' + encodeURIComponent(location.origin) : '';
      f.src = viaProxy
        ? base + '/v1/trailer/yt?id=' + id + '&mute=' + (som ? 0 : 1)
        : 'https://www.youtube.com/embed/' + id + '?autoplay=1&mute=' + (som ? 0 : 1) +
          '&controls=0&enablejsapi=1&rel=0&modestbranding=1&playsinline=1&iv_load_policy=3&fs=0&disablekb=1' + org;
      f.nvOrigem = viaProxy ? base.replace(/^(https:[/][/][^/]+).*$/, '$1') : '';
      f.setAttribute('allow', 'autoplay; encrypted-media');
      f.setAttribute('frameborder', '0');
      f.tabIndex = -1;
      f.style.cssText = 'position:absolute;border:0;z-index:0;background:#000;pointer-events:none;';
      f.nvGeracao = geracao;
      T.f = f; T.id = id; T.estado = -1; T.som = som; T.ehVideo = 0; T.geracao = geracao;
      T.pronto = 0;
      (document.body || document.documentElement).appendChild(f);
      // NO onReady IN 10 s = the player will not talk (route down, error before the
      // API, network): it becomes an error (-3) and whoever called moves on to the next
      // source or closes, instead of leaving YouTube's error screen.
      setTimeout(function () {
        if (T.f !== f || T.geracao !== geracao || T.pronto || T.estado === 1 || T.estado === 3) return;
        var s = '[trailer-js] g' + geracao + ' youtube sem onReady em 10 s';
        try { console.log(s); if (window.__nvDiag) window.__nvDiag(s); } catch (e) {}
        T.estado = -3;
      }, 10000);
      if (!T.ouvinte) {
        T.ouvinte = 1;
        window.addEventListener('message', function (ev) {
          // Direct: the message comes from youtube.com. Through the service's page: it
          // comes from its origin (f.nvOrigem), passed on from the player inside it.
          if (T.ehVideo || !T.f || !T.f.contentWindow || ev.source !== T.f.contentWindow ||
              T.f.nvGeracao !== T.geracao || typeof ev.data !== 'string' ||
              !(ev.origin.indexOf('youtube.com') >= 0 || (T.f.nvOrigem && ev.origin === T.f.nvOrigem))) return;
          var m; try { m = JSON.parse(ev.data); } catch (e) { return; }
          if (!m) return;
          if (m.event === 'onReady' && T.f) {
            T.pronto = 1;
            T.f.contentWindow.postMessage(JSON.stringify({ event: 'listening', id: 1 }), '*');
          }
          // 2/5/100/101/150/152/153: the video does not play here. 153 is the AU7000 one
          // (#136), without a valid Referer. -3 is the same error as the <video>: the C
          // closes and passes the turn, YouTube's error screen does not stay.
          if (m.event === 'onError') {
            var s = '[trailer-js] g' + T.geracao + ' youtube onError ' + m.info;
            try { console.log(s); if (window.__nvDiag) window.__nvDiag(s); } catch (e) {}
            T.estado = -3;
            return;
          }
          if (T.estado === -3) return;   // error is final for this element
          if (m.event === 'infoDelivery' && m.info && typeof m.info.playerState === 'number') T.estado = m.info.playerState;
          if (m.event === 'onStateChange' && typeof m.info === 'number') T.estado = m.info;
          // Subtitles: with the video playing, it asks for the track list; the answer
          // (info.tracklist) picks the language or none. No list, no subtitles.
          var L = Module.nvLegenda, pw = T.f.contentWindow;
          var cmd = function (fn, args) { try { pw.postMessage(JSON.stringify({ event: 'command', func: fn, args: args }), '*'); } catch (e) {} };
          if (L && Module.nvLegendaEscolher && !T.f.nvLegPedida && T.estado === 1) {
            T.f.nvLegPedida = 1; cmd('loadModule', ['captions']); cmd('getOption', ['captions', 'tracklist']);
          }
          if (L && Module.nvLegendaEscolher && m.info && m.info.tracklist && !T.f.nvLegAplicada) {
            T.f.nvLegAplicada = 1;
            var cod = Module.nvLegendaEscolher(m.info.tracklist, L.sub, L.audio);
            if (cod) cmd('setOption', ['captions', 'track', { languageCode: cod }]); else cmd('unloadModule', ['captions']);
          }
        });
      }
      // The IFrame API only speaks after "listening"; we send it on load.
      f.addEventListener('load', function () {
        if (T.f !== f || T.geracao !== geracao) return;
        try { f.contentWindow.postMessage(JSON.stringify({ event: 'listening', id: 1 }), '*'); } catch (e) {}
      });
    }
  }
  // `zoom` > 1 enlarges the element around the centre of the rectangle: the hole
  // in the canvas only lets the rectangle show, so what is left over is cropped.
  // That is what removes the black bars of a 2.39:1 trailer inside a 16:9 frame.
  T.f.style.left = (r.left + (x - w * (zoom - 1) / 2) * sx) + 'px';
  T.f.style.top = (r.top + (y - h * (zoom - 1) / 2) * sy) + 'px';
  T.f.style.width = (w * zoom * sx) + 'px';
  T.f.style.height = (h * zoom * sy) + 'px';
  if (T.som !== som) {
    T.som = som;
    if (T.ehVideo) T.f.muted = !som;
    else if (T.f.contentWindow) { try { T.f.contentWindow.postMessage(JSON.stringify({ event: 'command', func: som ? 'unMute' : 'mute', args: [] }), '*'); } catch (e) {} }
  }
  return 1;
});
EM_JS(void, trailer_js_cmd, (const char *cmd), {
  var T = Module.nvTrailer;
  if (!T || !T.f) return;
  var c = UTF8ToString(cmd);
  if (T.ehVideo) { try { if (c === 'pauseVideo') T.f.pause(); else if (c === 'playVideo') T.f.play(); } catch (e) {} return; }
  if (!T.f.contentWindow) return;
  try { T.f.contentWindow.postMessage(JSON.stringify({ event: 'command', func: c, args: [] }), '*'); } catch (e) {}
});
EM_JS(void, trailer_js_fechar, (), {
  var T = Module.nvTrailer;
  if (!T) return;
  if (T.f) { try { if (T.ehVideo) { T.f.pause(); T.f.removeAttribute('src'); T.f.load(); } } catch (e) {} if (T.f.parentNode) T.f.parentNode.removeChild(T.f); }
  T.f = null; T.id = ''; T.estado = -1; T.geracao = (T.geracao || 0) + 1;
});
EM_JS(int, trailer_js_estado, (), {
  var T = Module.nvTrailer;
  return (T && T.f) ? T.estado : -2;
});
EM_JS(int, trailer_js_pausado, (), {
  var T = Module.nvTrailer;
  if (!T || !T.f) return 0;
  return T.ehVideo ? (T.f.paused ? 1 : 0) : (T.estado === 2 ? 1 : 0);
});
int trailer_suportado(void) {
#ifdef NV_TIZEN3_LITE
  return 0;
#else
  return 1;
#endif
}
#else
// LG (and Mac, where video_iniciar returns 0 and none of this happens): the
// trailer is an MP4 on the TV's video plane. The volume can only be changed once
// the pipeline exists (mediaId), and the crop that removes the black bar only
// once the frame has a size. Both stay pending and trailer_atualizar applies them.
#include "video.h"
static int volumePendente, recortePendente, pausado;
/* Prepared only means metadata/demuxer ready. A trailer must reach Playing
 * once before autoplay regards it as started. Sticky after that, so a paused
 * or buffering trailer keeps its existing image instead of closing the hole. */
static int tocouFonte;
// The crop is REPEATED in the first seconds (see reaplicarAte): this TV's
// pipeline pins the plane at more than one point after load (ACB bind,
// `playing`), and a crop requested too early can be swallowed by one of them.
static Uint32 reaplicarAte, reaplicarEm, tocandoDesde;
static int quadroInteiroEnviado;
#ifdef NV_ANDROID
// Casa (05/12/2026): on Android the crop is a SurfaceView layout and takes
// effect at once, so it is sent as soon as the frame size is known instead of
// 800 ms after `playing` (that wait is for the LG plane). Until the first crop
// of a source is sent the video stays hidden: the uncropped frame showed black
// bars inside the card before filling it.
static int    recorteFeito;
#endif
#ifdef NV_TPK
// THE PLANE HIDDEN UNTIL THE CROP SETTLES (#178, trailer_mostra_video).
// `recorteEnviadoEm` is the instant of the first crop for this source; the ROI
// goes to the host through a queue (Video.cs, Principal), and the breather covers
// that trip and SetRoi. Without a crop within NV_TRAILER_TPK_ROI_PRAZO_MS of
// playing (frame without size, host not responding), it shows anyway.
#define NV_TRAILER_TPK_ROI_ASSENTA_MS 300
#define NV_TRAILER_TPK_ROI_PRAZO_MS   2000
// Without even `tocando` (the host always sends one right after Start), the full
// screen still opens the hole within this deadline: that is the behaviour from before.
#define NV_TRAILER_TPK_SEM_TOCAR_MS   6000
static Uint32 recorteEnviadoEm;
static int    mostraLogado;
static int    volumeTocandoEnviado;   // ver nativoAplicar (#281)
// THE HOLE ONLY WITH IMAGE (#188, #195). The host sends `pronto` and `tocando`
// right after prepare and Start, before the first frame. A hole opened then shows
// what is behind the app (on Tizen 9, the Samsung home screen) until the image
// arrives. The player position moving (Video.cs, Tique: reads only with the
// Playing state) is the sign that there is a frame on the plane. Sticky per
// source: pausing the trailer in full screen does not close the hole.
#define NV_TRAILER_TPK_POS_MIN 0.25
// The position did not move (host that does not read the position): it opens
// within this deadline of `tocando`, as before.
#define NV_TRAILER_TPK_POS_PRAZO_MS 4000u
static int    imagemVista;
static Uint32 tocandoVisto;
#endif
int trailer_suportado(void) {
#if defined(__APPLE__) || defined(NV_LINUX_DESKTOP)
  return falso != 0;
#else
  // FAILURE DOES NOT LOCK, BUT HAS A CEILING. The deploy kills the process and
  // relaunches it straight after, and the LS2 hub can take time to release the
  // previous name; only SUCCESS is final. The backoff and the ceiling live in
  // video_iniciar_auto (lsregistro.h): without a ceiling, registrations 1720-1774
  // called LSRegister every 15 s for the whole session, 1327 PERMISSION refusals
  // that do not change on their own. Play keeps trying (video_iniciar, the person's request).
  static int sabe = 0;
#ifdef NV_TPK
  // Another app has already taken the TV's video in this session (#178): opening
  // the trailer again would only open the hole on top of ITS video. The art stays.
  if (video_conflito_recurso()) return 0;
#endif
  if (sabe) return 1;
  if (video_iniciar_auto()) sabe = 1;
  return sabe;
#endif
}
static void nativoAplicar(void) {
  if (!aberto) return;
#ifdef NV_TPK
  video_tpk_cartao_marcar(noCartao);
#endif
  if(video_tocando())tocouFonte=1;
  // The uMS setVolume works on this TV (proven in reverse: without it the trailer
  // played with sound).
  if (volumePendente && video_ativo()) {
    video_volume(comSom ? 100 : 0); volumePendente = 0;
#ifdef NV_TPK
    printf("[trailer] tpk volume %d enviado (%s)\n", comSom ? 100 : 0, video_tocando() ? "tocando" : "abertura");
    fflush(stdout);
#endif
  }
#ifdef NV_TPK
  // AGAIN ON THE FIRST `tocando` OF THE SOURCE (#281). The opening request reaches
  // the host while the Player is still preparing; the host already reapplies it on
  // its own (Video.cs, AplicaVolume), and this resend covers a host that does not
  // reapply. The line "[audio] volume alvo=... lido=..." from the host says what it caught.
  if (!volumeTocandoEnviado && video_tocando()) {
    volumeTocandoEnviado = 1;
    video_volume(comSom ? 100 : 0);
    printf("[trailer] tpk volume %d reenviado no primeiro tocando\n", comSom ? 100 : 0);
    fflush(stdout);
  }
#endif
  // THE CROP ONLY AFTER `playing` + a breather. It is the player's order, the only
  // one in which the crop is proven to take on this TV: there the saved mode goes
  // to the plane in the videoInfo as the WHOLE frame, and the real zoom is only
  // requested by the person with the film already playing. Requested before
  // playing, the crop was accepted (-> 1) and ignored (20/09/2026, a whole night
  // of attempts).
#ifndef NV_ANDROID
  if (recortePendente && video_pronto() && video_largura() > 0 && video_altura() > 0 &&
      !video_tocando() && !quadroInteiroEnviado) {
    video_janela_fonte(0, 0, video_largura(), video_altura(),
                       (int)rect.x, (int)rect.y, (int)rect.w, (int)rect.h);
    quadroInteiroEnviado = 1;
  }
#endif
  if (recortePendente && video_tocando() && !tocandoDesde) tocandoDesde = SDL_GetTicks();
#ifdef NV_ANDROID
  if (recortePendente && video_largura() > 0 && video_altura() > 0) {
#else
  if (recortePendente && video_pronto() && video_largura() > 0 && video_altura() > 0 &&
      tocandoDesde && SDL_GetTicks() - tocandoDesde >= 800) {
#endif
    int sw, sh, sx, sy;
#ifdef NV_TPK
    // The card is pure cover (zoom 1): video_tpk.c crops the source where there is
    // proof (Tizen 6.x) and fits the whole frame on the other families.
    trailer_recorte(video_largura(), video_altura(), noCartao ? 1.0f : ajustes_trailer_zoom(),
                    rect.w, rect.h, &sx, &sy, &sw, &sh);
    if (video_recorte_fonte_trailer() || noCartao)
#else
    float z = ajustes_trailer_zoom();
#ifdef NV_ANDROID
    // Casa (2026-12-12): the first choice fills the screen with the bar measured on this very
    // video (no zoom when it has none); the fixed cinema zoom stays for what was not measured.
    if (ajustes_trailer_zoom_auto()) { float m = trailerytb_zoom(fonteAtual); if (m > 0.0f) z = m; }
    // Casa (2026-12-14): owner, "the trailer is still cut, I read NET instead of NETFLIX; is it because
    // otherwise there are black bars?". Yes: zooming the bars away always costs the sides. So behind a
    // page the frame is no longer zoomed: it keeps its full width and slides UP by one bar. The top bar
    // leaves the screen, both bars end up at the foot, and the page fades that foot into its background
    // (trailer_base_desenhar). Only for a 16:9 frame in a 16:9 window; the rest keeps the zoom.
    // The trailer opened on purpose (Trailer button) shows the whole frame, bars included.
    float tj = ajustes_trailer_zoom_auto() && !cheia && !noCartao ? trailerytb_tarja(fonteAtual) : 0.0f;   // the card paints no foot
    float av = (float)video_largura() / (float)video_altura(), ar = rect.h > 1.0f ? rect.w / rect.h : 0.0f;
    faixaBase = 0.0f;
    if (ajustes_trailer_zoom_auto() && cheia) z = 1.0f;
    if (tj > 0.0f && tj < 0.20f && av > 1.74f && av < 1.81f && ar > 1.74f && ar < 1.81f) {
      sx = 0; sy = (int)((float)video_altura() * tj + 0.5f); sw = video_largura(); sh = video_altura();
      faixaBase = 2.0f * tj;
    } else
#endif
    trailer_recorte(video_largura(), video_altura(), z,
                    rect.w, rect.h, &sx, &sy, &sw, &sh);
#ifdef NV_ANDROID
    // Casa (2026-12-18): a window wider than 16:9 (Opera's hero card, 2.2:1) is a cover crop: its height falls inside
    // the frame, so the bars embedded in the video can be left out at no cost. The capped zoom kept part of them (Mi Box,
    // a 2.39 film in a 16:9 file, bars 23/180: crop 0,104 1920x872 showed ~34 px of black above and below the card).
    // With the bar measured, the crop stays inside the picture: full picture height, width from the window's shape.
    if (!cheia && faixaBase == 0.0f && ar > 1.85f && ajustes_trailer_zoom_auto()) {
      const float tb = trailerytb_tarja(fonteAtual);
      const int vw = video_largura(), vh = video_altura(), y0 = (int)((float)vh * tb + 0.5f), ch = vh - 2 * y0;
      if (tb > 0.0f && tb < 0.25f && ch > 16 && (sy < y0 || sy + sh > vh - y0)) {
        if (sh > ch) {
          sh = ch & ~1;
          sw = (int)((float)sh * ar) & ~1;
          if (sw > vw) sw = vw & ~1;
          sx = ((vw - sw) / 2) & ~1;
          sy = y0;
        } else sy = (y0 + (ch - sh) / 2) & ~1;
      }
    }
#endif
    if (video_recorte_fonte_trailer())
#endif
      video_janela_fonte(sx, sy, sw, sh,
                         (int)rect.x, (int)rect.y, (int)rect.w, (int)rect.h);
    recortePendente = 0;
#ifdef NV_ANDROID
    recorteFeito = 1;
#endif
#ifdef NV_TPK
    if (!recorteEnviadoEm) recorteEnviadoEm = SDL_GetTicks() | 1;
#endif
    if (!reaplicarAte) { reaplicarAte = SDL_GetTicks() + 6000; reaplicarEm = SDL_GetTicks() + 1500; }
  }
  if (reaplicarAte && SDL_GetTicks() >= reaplicarEm) {
    if (SDL_GetTicks() >= reaplicarAte) reaplicarAte = 0;
    else { reaplicarEm = SDL_GetTicks() + 1500; video_recorte_reaplicar(); }
  }
}
#endif

// Callers pass the rect in their own layer px (home/detail run inside the text
// scale layer, #205); the video plane wants real 1920x1080 px. `rect` keeps the
// real one, trailer_retangulo hands it back in the caller's units.
static GfxRect naTela(GfxRect r) {
  float k = gfx_escala_tela_txt();
  return (GfxRect){ r.x * k, r.y * k, r.w * k, r.h * k };
}

static int bloqueadoMusica;
void trailer_bloquear_musica(int sim) { bloqueadoMusica = sim; }
void trailer_abrir(const char *fonte, GfxRect r, int som, int modoCheia) {
  int nova;
  if (bloqueadoMusica) return;
  if (!trailer_suportado() || !fonte || !fonte[0]) return;
  r = naTela(r);
  // SAMSUNG IS ALWAYS MUTED, also in full screen (owner, 22/09/2026: "trailer fica
  // mudo", "the trailer stays muted"). The lock lives HERE, on the only path to the
  // element, and not only in the caller: a stray `som` 1 left in a new caller would
  // unmute the YouTube embed (mute=0) and promise sound again where Apple has none.
  if (!trailerfonte_com_som(trailerfonte_tizen())) som = 0;
  nova = strcmp(fonteAtual, fonte) != 0;
#ifdef __EMSCRIPTEN__
  // THE SESSION STATE at each attempt (owner: "tocou um trailer e depois nenhum toca
  // mais", "one trailer played, then none plays any more"). If something stayed stuck
  // here (old element still open, old failure, JS state that does not return to -2),
  // this line shows it in the next Samsung's log, without needing a TV on the table.
  if (nova) {
    printf("[trailer] tentativa: aberto=%d cheia=%d falhou=%d estado=%d anterior=%.40s\n",
           aberto, cheia, falhouUltima, trailer_js_estado(), fonteAtual[0] ? fonteAtual : "-");
    fflush(stdout);
  }
#endif
  if (nova) falhouUltima = 0;
#ifdef __EMSCRIPTEN__
  {
    char sub[8] = "", aud[3] = "";
    ling_normalizar(ling_legenda(), sub, sizeof sub);
    sub[2] = 0;
    extras_trailer_audio_iso(aud);
    trailer_js_legenda(sub, aud);
  }
  if (!trailer_js_abrir(fonte, r.x, r.y, r.w, r.h, som, ajustes_trailer_zoom(), NV_REC_URL)) return;
#else
  if (nova) {
#ifdef NV_ANDROID
    // Casa (2026-12-12): a trailer opened before the first film ignored the general audio offset.
    video_android_audio_atraso(ajustes_audio_offset_ms());
#endif
    if (!falso && !video_tocar(fonte)) return;
#ifdef NV_TPK
    video_tpk_trailer_marcar(1);
#endif
    tocouFonte = 0;
    volumePendente = 1; recortePendente = 1; pausado = 0; reaplicarAte = 0;
    tocandoDesde = 0; quadroInteiroEnviado = 0;
#ifdef NV_ANDROID
    recorteFeito = 0; faixaBase = 0.0f;
#endif
#ifdef NV_TPK
    recorteEnviadoEm = 0; mostraLogado = 0; imagemVista = 0; tocandoVisto = 0;
    volumeTocandoEnviado = 0;
#endif
  } else if (comSom != som) volumePendente = 1;
  video_janela((int)r.x, (int)r.y, (int)r.w, (int)r.h);
  if (!nova) recortePendente = 1;
#endif
  if (nova) {
    geracao++;
    snprintf(fonteAtual, sizeof fonteAtual, "%s", fonte);
    abertoEm = SDL_GetTicks();
    printf("[trailer] %.60s %s%s\n", fonte, modoCheia ? "tela cheia" : "no fundo", som ? " com som" : " mudo");
    fflush(stdout);
  }
  rect = r; aberto = 1; cheia = modoCheia; comSom = som;
#ifndef __EMSCRIPTEN__
  nativoAplicar();
#endif
}

void trailer_rect(GfxRect r) {
  if (!aberto) return;
  r = naTela(r);
#ifdef NV_TOUCH_UI
  if (rect.x == r.x && rect.y == r.y && rect.w == r.w && rect.h == r.h) return;
#endif
  rect = r;
#ifdef __EMSCRIPTEN__
  trailer_js_abrir(fonteAtual, r.x, r.y, r.w, r.h, comSom, ajustes_trailer_zoom(), NV_REC_URL);
#else
  video_janela((int)r.x, (int)r.y, (int)r.w, (int)r.h);
  recortePendente = 1;
  nativoAplicar();
#endif
}

void trailer_no_cartao(int sim) { noCartao = sim ? 1 : 0; }

// Casa (2026-12-14): the foot of a slid-up frame (see nativoAplicar) holds the two black bars. The page
// calls this over the video hole: a soft ramp into the page background above the bars, the background
// itself over them. No bar is ever seen and nothing is cut at the sides. No-op when nothing was slid.
void trailer_base_desenhar(GfxRect r, float alfa) {
  float borda, rampa;
  if (!aberto || cheia || faixaBase <= 0.0f || alfa <= 0.005f) return;
  borda = r.y + r.h * (1.0f - faixaBase);
  rampa = r.h * 0.24f;
  gfx_rect((GfxRect){ r.x, borda - rampa, r.w, rampa + 1.0f }, 0, GFX_VEU_BAIXO, 0, 0, 0, 0,
           NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, alfa);
  gfx_cor((GfxRect){ r.x, borda, r.w, r.y + r.h - borda }, 0.0f,
          NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, alfa);
}

void trailer_fechar(void) {
  noCartao = 0;
  if (!aberto) return;
#ifdef __EMSCRIPTEN__
  trailer_js_fechar();
#else
  video_parar();
#endif
  aberto = 0; cheia = 0; fonteAtual[0] = 0; faixaBase = 0.0f;
#ifndef __EMSCRIPTEN__
  tocouFonte = 0;
#endif
  dono = TRAILER_DONO_NENHUM; donoImdb[0] = 0;
}

void trailer_marcar_dono(int d, const char *imdb) {
  if (!aberto) return;
  dono = d;
  // The title page ADOPTED the card's trailer: from then on the rectangle is its own,
  // with the usual crop.
  if (d == TRAILER_DONO_DETALHE) noCartao = 0;
  snprintf(donoImdb, sizeof donoImdb, "%s", imdb ? imdb : "");
}
int trailer_dono(void) { return aberto ? dono : TRAILER_DONO_NENHUM; }
const char *trailer_dono_imdb(void) { return aberto ? donoImdb : ""; }

int trailer_continuar(GfxRect r, int som) {
  char f[sizeof fonteAtual];
  if (!aberto || cheia || !fonteAtual[0]) return 0;
  // Copy: trailer_abrir reads `fonte` and records fonteAtual. Same source = not
  // "new": only the volume and the rectangle (with the zoom crop) change.
  snprintf(f, sizeof f, "%s", fonteAtual);
  noCartao = 0;   // the destination already belongs to the detail before recalculating
  trailer_abrir(f, r, som, 0);
  printf("[trailer] continua %.60s %s\n", f, comSom ? "com som" : "mudo");
  fflush(stdout);
  return 1;
}

int trailer_aberto(void)  { return aberto; }
unsigned trailer_geracao(void) { return geracao; }
int trailer_com_som(void) { return aberto && comSom; }
int trailer_cheia(void)   { return aberto && cheia; }
int trailer_tocando(void) {
#ifdef __EMSCRIPTEN__
  // 1 = PLAYING, 3 = BUFFERING (there is already an image), in the IFrame API.
  int e = aberto ? trailer_js_estado() : -2;
  return e == 1 || e == 3;
#else
  if (falso) return aberto && falso == 2;
  if(!aberto||!video_pronto()||video_falhou()||video_terminou()||video_conflito_recurso())return 0;
  if(video_tocando())tocouFonte=1;
  return tocouFonte;
#endif
}
int trailer_mostra_video(void) {
#ifdef NV_ANDROID
  if (noCartao && !video_janela_pronta()) return 0;
  // No crop yet: keep the artwork, unless the size never arrives (2 s after
  // `playing`, show the frame as it is).
  if (aberto && !recorteFeito &&
      !(tocandoDesde && SDL_GetTicks() - tocandoDesde >= 2000)) return 0;
#endif
#if defined(NV_TPK) && !defined(__EMSCRIPTEN__)
  Uint32 t = SDL_GetTicks();
  const char *porque = NULL;
  if (!aberto) return 0;
  if (!imagemVista) {
    if (video_tocando() && !tocandoVisto) tocandoVisto = t | 1;
    if (video_pos() < NV_TRAILER_TPK_POS_MIN &&
        !(tocandoVisto && (Sint32)(t - tocandoVisto) >= (Sint32)NV_TRAILER_TPK_POS_PRAZO_MS)) return 0;
    imagemVista = 1;
  }
  // "Original", or the target without crop (video_tpk.c, the default since #188):
  // nothing to wait for, the usual LetterBox is already the right image.
  // "Original" only skips the wait when the destination does not ask for a cut
  // either (the cover of trailer_recorte in a destination that is not the video's
  // proportion). The card only waits for the crop where it is a source cover
  // (Tizen 6.x); on the other families the whole frame fitted is already the final image.
  int cartaoCover = noCartao && video_tpk_cartao_cover();
  int semCorte = !video_recorte_fonte_trailer() && !cartaoCover;
  if (!semCorte && (cartaoCover || ajustes_trailer_zoom() <= 1.001f) && video_largura() > 0 && video_altura() > 0) {
    int sx, sy, sw, sh;
    trailer_recorte(video_largura(), video_altura(), 1.0f, rect.w, rect.h, &sx, &sy, &sw, &sh);
    semCorte = sw >= (video_largura() & ~1) && sh >= (video_altura() & ~1);
  }
  if (semCorte) porque = "sem recorte";
  else if (recorteEnviadoEm && (Sint32)(t - recorteEnviadoEm) >= NV_TRAILER_TPK_ROI_ASSENTA_MS) porque = "recorte assentou";
  else if (tocandoDesde && (Sint32)(t - tocandoDesde) >= NV_TRAILER_TPK_ROI_PRAZO_MS) porque = "sem recorte em 2 s, mostra assim";
  else if (!tocandoDesde && abertoEm && (Sint32)(t - abertoEm) >= NV_TRAILER_TPK_SEM_TOCAR_MS) porque = "sem tocando, mostra assim";
  if (!porque) return 0;
  if (!mostraLogado) {
    mostraLogado = 1;
    printf("[trailer] tpk: plano visivel +%ums (%s, posicao %.2fs)\n", (unsigned)(t - abertoEm), porque, video_pos());
    fflush(stdout);
  }
  return 1;
#else
  return 1;
#endif
}
GfxRect trailer_retangulo(void) {
  float k = gfx_escala_tela_txt();
  return (GfxRect){ rect.x / k, rect.y / k, rect.w / k, rect.h / k };
}
int trailer_estado(void) {
#ifdef __EMSCRIPTEN__
  return aberto ? trailer_js_estado() : -2;
#else
  return -9;
#endif
}

int trailer_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto || !cheia || e->type != SDL_KEYDOWN) return 0;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || k == SDLK_DELETE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) { trailer_fechar(); return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
#ifdef __EMSCRIPTEN__
    trailer_js_cmd(trailer_js_pausado() ? "playVideo" : "pauseVideo");
#else
    pausado = !pausado;
    video_pausar(pausado);
#endif
    return 1;
  }
  return 1;   // in full screen the rest of the keyboard does not go to the page behind
}

void trailer_atualizar(Uint32 agora) {
  (void)agora;
#ifdef __EMSCRIPTEN__
  // STATE TRANSITION as the C sees it (-1 created, 1 playing, 3 buffering, 0 ended,
  // -3 error, -2 no element), with the time since opening. With the `[trailer-js]`
  // of the element next to it, the log says whether the video failed, whether it
  // lacked `playing`, or whether the screen was the one that closed. Only at the
  // edge: one line per change, not per frame.
  { static int visto = -2;
    int e = aberto ? trailer_js_estado() : -2;
    if (e != visto) {
      // `agora` comes from the start of the frame and abertoEm from SDL_GetTicks in the
      // middle of it: on the opening frame the difference is negative, and becomes 0.
      Sint32 ms = abertoEm ? (Sint32)(agora - abertoEm) : 0;
      printf("[trailer] estado %d -> %d +%dms\n", visto, e, ms > 0 ? (int)ms : 0);
      fflush(stdout);
      visto = e;
    } }
  // Ended (0 = ENDED) or failed (-3, only the <video>): closes and the art comes back.
  if (aberto && trailer_js_estado() == -3) {
    falhouUltima = 1;
    trailer_fechar();
  } else if (aberto && trailer_js_estado() == 0) trailer_fechar();
#else
  if (!aberto) return;
  video_bombear();
  nativoAplicar();
  // Ended or the source failed: closes and the page goes back to the art.
  // conflict: another app (YouTube) took the video plane, closes, the art stays.
  if (video_terminou() || video_falhou() || video_conflito_recurso()) {
    falhouUltima = video_falhou() || video_conflito_recurso() ? 1 : 0;
    trailer_fechar();
  }
#endif
}

int trailer_falhou(void) { return falhouUltima; }

// THE TRAILER OSD IN FULL SCREEN (Glass UI, mockup of 03/10, approved proposal):
// only with the trailer PAUSED, because the trailer is the hero itself. The island
// pill says what it is ("Trailer · titulo"), with the thin player bar below and the
// time; the only button is Continuar (what OK does). Whoever draws the full screen
// (detail.c) calls this over the hole.
int trailer_pausado(void) {
#ifdef __EMSCRIPTEN__
  return aberto && cheia && trailer_js_pausado();
#else
  return aberto && cheia && pausado;
#endif
}
// PERFORMANCE METER (#338, review of job 205): main calls this per frame for
// desempenho_trailer. On native (webOS/Android/.tpk) trailer_tocando stays stuck
// at 1 during the full-screen pause (the hole holds the last frame), so the meter
// asks the pause state separately and RETURNS when the trailer pauses. In the
// iframe (__EMSCRIPTEN__) the paused state is no longer PLAYING or BUFFERING,
// trailer_tocando already answers 0 and the !trailer_pausado() is only a safety belt.
int trailer_medidor_esconde(void) {
  return trailer_aberto() && trailer_tocando() && !trailer_pausado();
}
void trailer_osd_desenhar(const char *titulo, float a) {
  double pos = video_pos(), dur = video_duracao();
  if (!trailer_pausado() || a < 0.01f) return;
  gfx_veu_css((GfxRect){ 0, 0, NV_TELA_W, 260.0f }, 1, 1.38f, 1.0f, 0.52f * a);
  gfx_veu_css((GfxRect){ 0, NV_TELA_H - 300.0f, NV_TELA_W, 300.0f }, 0, 1.0f, 1.0f, 0.60f * a);
  { TxtLinha l1 = txt_linha(TXT_ILHA_NOME, "Trailer", 243, 242, 239, 255);
    TxtLinha l2 = txt_linha_corta(TXT_ILHA_CORPO, titulo ? titulo : "", 243, 242, 239, 179, 900.0f);
    float w = 24.0f + 24.0f + 12.0f + (float)l1.w + (l2.w ? 12.0f + 1.0f + 12.0f + (float)l2.w : 0.0f) + 24.0f;
    GfxRect p = { 96.0f, 48.0f, w, 56.0f };
    float x = p.x + 24.0f, yc = p.y + 28.0f;
    plrui_material(p, 28.0f, 0, a);
    gfx_icone((GfxRect){ x, yc - 12.0f, 24.0f, 24.0f }, "pl_clapperboard", 1, 1, 1, a);
    x += 36.0f;
    txt_desenhar_alpha(l1, x, yc - (float)l1.h * 0.5f, a);
    x += (float)l1.w + 12.0f;
    if (l2.w) { plrui_sep(x, yc, a); txt_desenhar_alpha(l2, x + 13.0f, yc - (float)l2.h * 0.5f, a); } }
  if (dur > 1.0) {
    char t1[24], d[24], t2[32];
    plrui_barra(96.0f, 1000.0f, NV_TELA_W - 192.0f, (float)(pos / dur),
                (float)(video_buffer_fim() / dur), 0, NULL, 0, a);
    plrui_tempo(t1, sizeof t1, pos); plrui_tempo(d, sizeof d, dur);
    snprintf(t2, sizeof t2, "/ %s", d);
    { TxtLinha l2 = txt_linha(TXT_ILHA_NOME, t2, 243, 242, 239, 128);
      TxtLinha l1 = txt_linha(TXT_ILHA_NOME, t1, 243, 242, 239, 235);
      float xr = NV_TELA_W - 96.0f - l2.w;
      txt_desenhar_alpha(l2, xr, 916.0f, a);
      txt_desenhar_alpha(l1, xr - 8.0f - l1.w, 916.0f, a); }
  }
  { TxtLinha l = txt_linha(TXT_G21B, "Continuar", 0, 0, 0, 255);
    GfxRect b = { 96.0f, 896.0f, 22.0f + 28.0f + 12.0f + (float)l.w + 28.0f, 68.0f };
    float k = plrui_tinta() / 255.0f;
    plrui_pilula_foco(b, a);
    gfx_icone((GfxRect){ b.x + 22.0f, b.y + 20.0f, 28.0f, 28.0f }, "pl_play-f", k, k, k, a);
    l = txt_linha(TXT_G21B, "Continuar", plrui_tinta(), plrui_tinta(), plrui_tinta(), 255);
    txt_desenhar_alpha(l, b.x + 22.0f + 28.0f + 12.0f, b.y + (68.0f - (float)l.h) * 0.5f, a); }
}
#ifdef NV_SHOT_HOOKS
void trailer_shot_pausado(int sim) { aberto = cheia = sim; pausado = sim; }
#endif
