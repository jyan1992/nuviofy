package casa.nuviofy.tv

import android.app.Activity
import android.content.Context
import android.net.Uri
import android.graphics.Bitmap
import android.view.PixelCopy
import android.widget.ImageView
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.os.SystemClock
import android.util.Log
import android.view.Gravity
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.widget.FrameLayout
import androidx.media3.common.AudioAttributes
import androidx.media3.common.C
import androidx.media3.common.Format
import androidx.media3.common.MediaItem
import androidx.media3.common.MimeTypes
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.common.Timeline
import androidx.media3.common.TrackSelectionOverride
import androidx.media3.common.Tracks
import androidx.media3.common.VideoSize
import androidx.media3.common.text.CueGroup
import androidx.media3.common.util.UnstableApi
import androidx.media3.datasource.DefaultDataSource
import androidx.media3.datasource.DefaultHttpDataSource
import androidx.media3.datasource.DataSourceException
import androidx.media3.datasource.HttpDataSource
import androidx.media3.exoplayer.DecoderReuseEvaluation
import androidx.media3.datasource.DataSource
import androidx.media3.datasource.DataSpec
import androidx.media3.datasource.TransferListener
import androidx.media3.exoplayer.DefaultLoadControl
import androidx.media3.exoplayer.DefaultRendererCapabilitiesList
import androidx.media3.exoplayer.ExoPlaybackException
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.exoplayer.SeekParameters
import androidx.media3.exoplayer.hls.HlsManifest
import androidx.media3.exoplayer.LoadControl
import androidx.media3.exoplayer.Renderer
import androidx.media3.exoplayer.RendererCapabilities
import androidx.media3.exoplayer.analytics.AnalyticsListener
import androidx.media3.exoplayer.audio.AudioSink
import androidx.media3.exoplayer.audio.DefaultAudioSink
import androidx.media3.exoplayer.mediacodec.MediaCodecDecoderException
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory
import androidx.media3.exoplayer.source.MediaSource
import androidx.media3.exoplayer.source.WrappingMediaSource
import androidx.media3.exoplayer.source.preload.PreloadException
import androidx.media3.exoplayer.source.preload.PreloadMediaSource
import androidx.media3.exoplayer.trackselection.DefaultTrackSelector
import androidx.media3.exoplayer.upstream.DefaultAllocator
import androidx.media3.exoplayer.upstream.DefaultBandwidthMeter
import androidx.media3.exoplayer.video.VideoFrameMetadataListener
import java.io.InterruptedIOException
import java.util.concurrent.atomic.AtomicInteger

// Nuvio player on Android TV: Media3 ExoPlayer on a SurfaceView BEHIND the
// SDLSurface (the C side opens a transparent hole through which it shows, see
// src/video_android.c). Same ABI as the .NET host of the .tpk (tizen-tpk/Video.cs):
// the C side asks to open/stop/pause/seek/volume/window/choose from ANY thread
// and everything here is passed to the main thread; what happens goes back to the C side
// through the natives, always from the main thread.
//
// Monotonic session: each open/stop raises `sessao`, and every callback checks the
// number it was born with. An old player no longer speaks once it has been released.
//
// Events (nativeEvento): 1 PRONTO(durMs) 2 TOCANDO 3 PAUSADO 4 FIM 5 ERRO(cod, C.TRACK_TYPE_* of the renderer)
// 6 TAMANHO(w,h) 7 BUFFER(pct) 8 PRIMEIRO_QUADRO, and the extension 9 = the source has
// audio but no track has a decoder here (the C side answers video_audio_nao_suportado).
//
// Type 2 of escolher() = subtitle delay in ms: it is STORED here and applies
// by postponing the delivery of each cue to the C side (positive delay only; advancing a cue that
// has not yet arrived does nothing). The whole style belongs to the C side.
@androidx.annotation.OptIn(UnstableApi::class)
object NvPlayer {
    private const val TAG = "NvPlayer"
    private const val EV_PRONTO = 1
    private const val EV_TOCANDO = 2
    private const val EV_PAUSADO = 3
    private const val EV_FIM = 4
    private const val EV_ERRO = 5
    private const val EV_TAMANHO = 6
    private const val EV_BUFFER = 7
    private const val EV_PRIMEIRO_QUADRO = 8
    private const val EV_AUDIO_SEM_DECODER = 9
    private const val EV_SUPERFICIE_ESTAVEL = 10
    private const val EV_LIVE_RECOVERY = 11
    private const val EV_LIVE_SEGMENT = 12

    private const val TELA_W = 1920   // coordenadas de layout do app
    private const val TELA_H = 1080
    private const val FAIXAS_MAX = 64 // NV_FAIXA_MAX do C
    private const val TIQUE_MS = 250L
    private const val RETRY_DECODER_MS = 5000L

    private val principal = Handler(Looper.getMainLooper())
    private var activity: Activity? = null
    // isLowRamDevice/memoryClass measured in criarPlayer (true = little RAM;
    // false also before measuring). CargaPlayer reads it without a Context.
    @Volatile internal var poucaRamAparelho = false
    private var camada: FrameLayout? = null
    private var interfaceMobile = false
    private var superficie: SurfaceView? = null
    // #202: the TCL held AudioFlinger for 27-38 s when releasing the audio of the previous
    // film; release() on the main thread froze the app. Each opening has its own
    // SurfaceView and the old player is released on its own thread.
    private val liberacoesEmCurso = AtomicInteger()
    private var ouvinteAtual: Player.Listener? = null
    private var analiticoAtual: AnalyticsListener? = null

    // Everything below runs only on the main thread.
    private var player: ExoPlayer? = null
    private var sessao = 0
    // Invalidates an open/seek still in the queue before the main thread runs it.
    // The session above keeps protecting the callbacks of the released ExoPlayer.
    private val pedidos = AtomicInteger()
    private var pedidoAtivo = 0
    private var inicioAtualMs = 0
    // 2.0.3: resume only by percentage (hundredths of a point, 0 = nothing). It stays
    // pending until the timeline brings the container's duration; applied before
    // the first frame, the C side does not seek after "pronto".
    private var fracaoAtual = 0
    private var fracaoPendente = 0
    // Casa (2026-12-13): this opening resumes in the middle and may start at the key frame before the point.
    private var retomarNoQuadroChave = false
    private var geracaoNative = 0
    @Volatile private var limitedNext = false
    private var limitedSession = false
    @JvmStatic fun limitedConnections(on: Int) { limitedNext = on != 0 }
    // Casa (01/12/2026): AUDIO SYNC, as in Nuvio ARC. Positive delays
    // the audio. AudioSyncSink adds this to the audio clock: the video, which follows
    // that clock, moves along and the sound ends up late (or early) relative
    // to the picture. Does not apply in tunneled playback (the hardware syncs).
    @Volatile @JvmStatic var audioAtrasoUs = 0L
    @JvmStatic fun audioAtraso(ms: Int) { audioAtrasoUs = ms.toLong() * 1000L }
    private var urlAtual = ""
    private var cabAtual = ""
    private var abriuEm = 0L
    private var retentou = false
    private var perguntou = false   // Casa (2026-12-14): the link was already asked what it is (TipoMidia)
    private var recuperacaoLive: LiveWindowRecovery? = null
    private var pronto = false
    private var duracaoEnviada = -1
    private var videoW = 0
    private var videoH = 0
    private var temJanela = false
    private var jx = 0
    private var jy = 0
    private var jw = TELA_W
    private var jh = TELA_H
    private var atrasoMs = 0
    private var audios = ArrayList<Pair<Tracks.Group, Int>>()
    private var legendas = ArrayList<Pair<Tracks.Group, Int>>()
    private var assinatura = ""
    private var decoderDv = false
    private var ultHdr = ""
    // Casa (07/12/2026): HDR as the decoder sees it. MKV files often carry no colorInfo in the
    // container, so a 4K HDR10 source was reported as "none". The output MediaFormat of the codec
    // reads the transfer from the bitstream. It only feeds the label sent to the native side
    // (selo, dimming, logs): ultHdr, which drives the surface recreation, keeps the container
    // value, so playback behaves as before.
    @Volatile private var hdrSaida = "none"
    private var ultHdrNativo = ""
    private var metaAtual: VideoFrameMetadataListener? = null
    private var ultDv = -1
    private var ultAtmos = -1
    private var avisouSemAudio = false
    private var quadrosPerdidos = 0L
    private var statsTiques = 0
    // Casa (2026-12-17): once a minute during playback, the video decoder's frame counters go to the app log
    // (stutter reported on The Dog Stars, 16/12: the dropped count only reached the stats panel).
    private var contadoresSeg = 0
    private var contAnt = LongArray(4)
    private var bufferAlvoMs = androidx.media3.exoplayer.DefaultLoadControl.DEFAULT_MAX_BUFFER_MS
    private var bufferMinMs = 0
    private var bufferBytes = 0

    // --- natives (src/video_android.c, Java_casa_nuviofy_tv_NvPlayer_*) ---
    @JvmStatic external fun nativeIniciar()
    @JvmStatic external fun nativeLimitedStatus(): Int
    @JvmStatic external fun nativeTunneling(): Boolean
    @JvmStatic external fun nativeTaxaFilme(): Boolean   // Casa (2026-12-14)
    @JvmStatic external fun nativeSemDolby(): Boolean   // Casa (2026-12-13): "Dolby Vision" off in Settings
    @JvmStatic external fun nativeDownmix(): Boolean    // Casa (2026-12-16): "Convert audio to stereo" in Settings
    @JvmStatic external fun nativeFreioHost(ms: Long)   // Casa (2026-12-17): HTTP 429 from the video host (GitHub #11)
    // Casa (2026-12-18): B16, native read-ahead slots (ReservaNativa.kt); malloc/free in src/video_android.c.
    @JvmStatic external fun nativeReservaAlocar(bytes: Int): java.nio.ByteBuffer?
    @JvmStatic external fun nativeReservaLiberar(buf: java.nio.ByteBuffer)
    @JvmStatic external fun nativeEvento(tipo: Int, a: Int, b: Int)
    // flags (#287): 1 = forcada (SELECTION_FLAG_FORCED), 2 = SDH
    // (ROLE_FLAG_DESCRIBES_MUSIC_AND_SOUND); nome = Format.label.
    // Casa (17/12/2026): for audio, 4 = SELECTION_FLAG_DEFAULT, 8 = ROLE_FLAG_COMMENTARY.
    // mime/canais (#293): codec e canais da faixa de audio.
    @JvmStatic external fun nativeFaixa(tipo: Int, idx: Int, lingua: String, flags: Int, nome: String, mime: String, canais: Int)
    @JvmStatic external fun nativeFaixasFim(selAudio: Int, selLeg: Int)
    @JvmStatic external fun nativeLegenda(texto: String, durMs: Int)
    // Casa (2026-12-14): picture subtitles (PGS, VobSub, DVB). Premultiplied RGBA of w x h at
    // (x, y) on a plane of planoW x planoH; null = clear.
    @JvmStatic external fun nativeLegendaImagem(px: ByteArray?, w: Int, h: Int, x: Int, y: Int, planoW: Int, planoH: Int)
    @JvmStatic external fun nativeQuadroPausa(px: ByteArray, w: Int, h: Int, ger: Int)   // Casa (2026-12-18)
    @JvmStatic external fun nativePos(ms: Long, bufferFimMs: Long, live: Boolean,
                                      sampleBytes: Int, geracao: Int)
    @JvmStatic external fun nativeDecoder4k(hevc: Int, avc: Int, vp9: Int, av1: Int)
    @JvmStatic external fun nativeTela(hdr: Int, dv: Int)
    @JvmStatic external fun nativeHdr(hdr: String, dv: Int, atmos: Int)
    @JvmStatic external fun nativeErroTexto(texto: String)
    // Casa (2026-12-17): B13. HTTP status behind the next EV_ERRO (0 = none); see video_android.c.
    @JvmStatic external fun nativeErroHttp(status: Int)
    @JvmStatic external fun nativeAudioLog(texto: String)
    @JvmStatic external fun nativeRetomada(geracao: Int, aceita: Int)
    @JvmStatic external fun nativeFitPassiva(rede: Long, geracao: Int, origem: String, kbps: IntArray, fimMs: Long)
    @JvmStatic external fun nativeAudioPcm(pcm: ShortArray, n: Int, ptsUs: Long)
    @JvmStatic external fun nativeAudioEstado(fmt: Int)
    // Live statistics (src/estatvivo.h), 1x/s from the tick: socket bytes
    // (-1 = this opening did not go through ParaleloDataSource, e.g. HLS), buffer
    // ahead and the DefaultLoadControl target in ms, open connections, 1st byte,
    // dropped frames (onDroppedVideoFrames) and delivered; final host.
    @JvmStatic external fun nativeStats(bytes: Long, bufferMs: Int, alvoMs: Int, conexoes: Int,
                                        primeiroByteMs: Int, perdidos: Long, quadros: Long, host: String,
                                        minMs: Int, alvoMb: Int, carregando: Int)

    // F06 audio sync (AudioSyncTap.kt / AudioSyncSink.kt). Playback thread;
    // the C side only copies into a bounded ring (src/audsync.c).
    private var tap = AudioSyncTap(
        { pcm, n, pts -> try { nativeAudioPcm(pcm, n, pts) } catch (t: UnsatisfiedLinkError) { } },
        { fmt -> try { nativeAudioEstado(fmt) } catch (t: UnsatisfiedLinkError) { } }
    )
    private var recursosAtuais: RecursosPlayer? = null

    // F07 (src/video_android.c -> cacheboost.h): seek cache state of this open.
    // The audio output state for the boost is F06's nativeAudioEstado (one
    // detection for both: PCM vs bitstream at the sink input).
    @JvmStatic external fun nativeCache(estado: Int, pedidoMb: Int, limiteMb: Int, usadoMb: Int)

    // --- F07: seek cache and volume boost ---------------------------------------
    // The cache limit is STICKY (the C side sends it only when it changes) and
    // read at each open; any thread writes it, the open reads it on main.
    @Volatile private var cacheMbPedido = 0
    // Warm resume (#492): id of the title of the NEXT open ("" = trailer or
    // channel: it neither keeps nor drops the kept cache) and of the cache
    // being kept when this one closes.
    @Volatile private var tituloPedido = ""
    private var tituloAberto = ""
    private var chaveAberta = ""
    @Volatile private var mornoLigado = true
    private var quadroBitmap: Bitmap? = null
    // Casa (2026-12-12): the last frame also feeds the Home mini PiP (ilha.c). It is kept as a
    // small JPEG in the app's private folder; pipToken names the file, 0 = none.
    private var tituloQuadro = ""
    @Volatile private var pipToken = 0
    private val pipGer = AtomicInteger()
    private fun pipPasta(): java.io.File? = activity?.let { java.io.File(it.filesDir, "dados") }
    private fun pipLimpar(manter: String) {
        pipPasta()?.listFiles { f -> f.name.startsWith("pip-") && f.name != manter }?.forEach { it.delete() }
    }
    // Profile/account change and exit: the frame belongs to who was watching.
    private fun esquecerPip() { pipGer.incrementAndGet(); pipToken = 0; synchronized(pipGer) { pipLimpar("") } }
    // HDR and protected surfaces may come back black: then the artwork stays (token 0).
    private fun quasePreto(b: Bitmap): Boolean {
        var claros = 0
        for (y in 0 until 9) for (x in 0 until 16) {
            val c = b.getPixel((x * 2 + 1) * b.width / 32, (y * 2 + 1) * b.height / 18)
            if (maxOf(c shr 16 and 255, c shr 8 and 255, c and 255) > 20) claros++
        }
        return claros < 8
    }
    private fun publicarPip(b: Bitmap) {
        val ger = pipGer.incrementAndGet()
        val pasta = pipPasta()
        if (pasta == null) { b.recycle(); return }
        Thread({
            try {
                if (quasePreto(b)) Log.i(TAG, "[pip] frame discarded: nearly black")
                else synchronized(pipGer) {
                    if (ger == pipGer.get()) {
                        val token = (System.currentTimeMillis() / 1000L).toInt() and 0x7fffffff
                        val tmp = java.io.File(pasta, "pip-tmp")
                        val fim = java.io.File(pasta, "pip-$token.jpg")
                        tmp.outputStream().use { b.compress(Bitmap.CompressFormat.JPEG, 86, it) }
                        if (tmp.renameTo(fim)) { pipLimpar(fim.name); pipToken = token; Log.i(TAG, "[pip] last frame ${b.width}x${b.height}") }
                    }
                }
            } catch (e: Exception) { Log.w(TAG, "[pip] $e") }
            b.recycle()
        }, "nv-pip").start()
    }
    private var quadroTitulo = ""
    private var quadroUrl = ""
    private var quadroAte = 0L
    private var quadroPedido = 0
    private var quadroView: ImageView? = null
    @Volatile private var quadroVisivel = false
    private var capturando = false
    @JvmStatic fun morno(ligado: Int) {
        mornoLigado = ligado != 0
        if (!mornoLigado) principal.post { esquecerQuadro(); CacheMidia.descartar("warm resume off") }
    }
    private fun esconderQuadro() {
        quadroVisivel = false
        quadroView?.let { (it.parent as? FrameLayout)?.removeView(it) }
        quadroView = null
        zapBitmap?.recycle(); zapBitmap = null
    }
    // Casa (2026-12-15): ZAPPING WITHOUT BLACK. The owner saw every channel change pass through a black screen.
    // Before the old channel is closed, its last frame is copied (PixelCopy, 960 px wide, ~2 MB) and shown as a
    // still picture in the same place the warm resume uses; the C side opens the hole for it (quadro(3)) and
    // onRenderedFirstFrame removes it, so the cut goes straight from the old picture to the new one. Two players
    // decoding at once would be smoother but do not fit the Mi Box's memory. A capture that fails or comes out
    // black leaves things as before. zapEm also measures key-to-first-frame for the [zap] log line.
    private var zapBitmap: Bitmap? = null
    private var zapEm = 0L
    // Casa (15/12/2026): transport of the channel being opened ("ts", "hls" or "outro"); only labels the [zap] lines.
    @Volatile private var zapFormato = ""
    private var zapAbertoEm = 0L
    private fun formatoZap(url: String): String {
        val u = Uri.parse(url); val p = (u.path ?: "").lowercase()
        return if (TempoContinuoFactory.serve(u) || p.endsWith(".ts")) "ts" else if (p.endsWith(".m3u8") || p.contains("/hls/")) "hls" else "outro"
    }
    private val zapPrazo = Runnable { zapEm = 0L; zapFormato = ""; if (zapBitmap != null) { Log.i(TAG, "[zap] quadro parado retirado pelo prazo"); esconderQuadro() } }
    // The copy runs on its own thread and the main thread waits for it (at most 150 ms): liberar(), posted right after,
    // shrinks and releases the old surface, and an asynchronous copy would find it gone (ERROR_SOURCE_INVALID).
    private var zapFio: android.os.HandlerThread? = null
    // Casa (2026-12-15): on the Mi Box (Amlogic) video goes to a separate hardware plane and PixelCopy only ever
    // returns black, costing up to ~285 ms on every channel change. After the first unusable copy the still
    // picture is skipped after two unusable copies in a row (one dark scene alone does not turn it off), and
    // devices where it works keep it.
    private var zapInutil = false
    private var zapFalhas = 0
    // Casa (2026-12-15): where the zap's still picture goes: the surface's own rectangle when it is smaller than the screen
    // both ways (the TV guide's 800x450 preview: the whole-screen copy would show cropped and larger through the hole),
    // the whole screen otherwise (full screen, any aspect, as before).
    private fun zapLayout(sv: SurfaceView, c: FrameLayout): FrameLayout.LayoutParams {
        val lpSv = sv.layoutParams as? FrameLayout.LayoutParams
        return if (lpSv != null && lpSv.width in 2 until c.width && lpSv.height in 2 until c.height) FrameLayout.LayoutParams(lpSv)
               else FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT)
    }
    // Casa (2026-12-18): THE PAUSED FRAME BEHIND THE PLAYER'S GLASS (pausavidro.c). Paused, the C side asks for one
    // small copy of the picture (192 px wide, ~110 KB), blurs it and draws it inside the bar and the clock. The copy
    // runs on its own thread and nobody waits for it; black (HDR, protected or tunnelled surfaces) or the decoder's
    // noise is simply not sent, and the glass stays plain. `ger` lets the C side refuse an answer that comes back
    // after play or after a newer request.
    private var pausaFio: HandlerThread? = null
    @Volatile private var pausaCopiando = false
    @JvmStatic fun quadroPausa(ger: Int) { principal.post { pausaCopiar(ger) } }
    private fun pausaCopiar(ger: Int) {
        val sv = superficie ?: return
        if (player == null || !quadroVisto || !sv.holder.surface.isValid || videoW <= 0 || videoH <= 0 || pausaCopiando || capturando) return   // capturando: the zap freeze is copying the same surface
        val w = 192
        val h = (w * videoH / videoW).coerceIn(1, w)
        val b = try { Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888) } catch (_: OutOfMemoryError) { return }
        val fio = pausaFio ?: HandlerThread("nv-pausa").also { it.start(); pausaFio = it }
        val em = SystemClock.elapsedRealtime()
        pausaCopiando = true
        try {
            PixelCopy.request(sv, b, { r ->
                pausaCopiando = false
                val bom = r == PixelCopy.SUCCESS && !quasePreto(b) && !QuadroSoft.ruidoso(b)
                Log.i(TAG, "[vidro] paused frame: PixelCopy=$r ${if (bom) "sent" else "not usable"} in ${SystemClock.elapsedRealtime() - em} ms")
                if (bom) {
                    val buf = java.nio.ByteBuffer.allocate(w * h * 4)
                    b.copyPixelsToBuffer(buf)
                    try { nativeQuadroPausa(buf.array(), w, h, ger) } catch (_: UnsatisfiedLinkError) { }
                }
                b.recycle()
            }, Handler(fio.looper))
        } catch (e: Exception) { pausaCopiando = false; b.recycle(); Log.w(TAG, "[vidro] PixelCopy: $e") }
    }
    private fun zapCongelar() {
        val sv = superficie ?: return
        zapEm = SystemClock.elapsedRealtime()
        // The deadline also clears zapEm when no copy is made, so a channel that never shows a frame cannot leave a
        // stale start time for the next measurement.
        principal.removeCallbacks(zapPrazo); principal.postDelayed(zapPrazo, 12_000L)
        if (zapInutil) return
        if (player == null || !quadroVisto || !sv.holder.surface.isValid || capturando || videoW <= 0) return
        val h = (960 * videoH / videoW).coerceIn(1, 960)
        val b = try { Bitmap.createBitmap(960, h, Bitmap.Config.ARGB_8888) } catch (_: OutOfMemoryError) { return }
        val fio = zapFio ?: android.os.HandlerThread("nv-zap").also { it.start(); zapFio = it }
        val fim = java.util.concurrent.CountDownLatch(1)
        var resultado = -1
        try {
            PixelCopy.request(sv, b, { r -> resultado = r; fim.countDown() }, Handler(fio.looper))
            fim.await(150, java.util.concurrent.TimeUnit.MILLISECONDS)
        } catch (e: Exception) { Log.w(TAG, "[zap] PixelCopy: $e") }
        val bom = resultado == PixelCopy.SUCCESS && !quasePreto(b) && !QuadroSoft.ruidoso(b)
        Log.i(TAG, "[zap] quadro parado: PixelCopy=$resultado ${if (bom) "mostrado" else "descartado"} em ${SystemClock.elapsedRealtime() - zapEm} ms")
        // A late copy may still write into the bitmap: only a finished one is recycled or shown.
        if (!bom) { if (++zapFalhas >= 2) zapInutil = true; if (resultado != -1) b.recycle(); return }
        zapFalhas = 0
        esconderQuadro()
        val act = activity; val c = camada
        if (act == null || c == null) { b.recycle(); return }
        val v = ImageView(act)
        v.setBackgroundColor(android.graphics.Color.BLACK)
        v.scaleType = ImageView.ScaleType.FIT_CENTER
        v.setImageBitmap(b); v.isFocusable = false
        // Casa (2026-12-15): the TV guide zaps too, with the video in its 800x450 preview: there the still picture takes
        // the surface's own rectangle, or the whole-screen copy would show a cropped, larger picture through the hole.
        // A surface as wide or as tall as the screen (full screen, any aspect) keeps the whole-screen layer as before.
        val lpSv = sv.layoutParams as? FrameLayout.LayoutParams
        c.addView(v, zapLayout(sv, c))
        quadroView = v; quadroVisivel = true; zapBitmap = b
        principal.removeCallbacks(zapPrazo); principal.postDelayed(zapPrazo, 12_000L)
    }
    // Casa (2026-12-15): ZAPPING ON THE SAME PLAYER, as NuvioPlusIPTV does. Still black between channels on the Mi Box,
    // where PixelCopy cannot see the video plane: releasing the player tears the decoder down and the plane goes
    // black, then a new player is built (~1.5-3 s from key to picture). Now, when the C side closes a live channel
    // to open another (quadro(6), then parar()), the player is kept: listeners off, muted, still showing the old
    // channel on the same SurfaceView. The next open of a channel takes it over (zapAdotar): new data sources for
    // the new URL, setMediaSource on the same player, so the decoder and the surface stay and the old picture is
    // replaced by the new one. Anything else (a film, a trailer, a limited account, 8 s without an open) releases
    // it as before (zapSoltar). zapVeu keeps the C side's hole open over the held picture until the new first frame.
    @Volatile private var zapArmado = false
    @Volatile private var zapVeu = false
    private var zapP: ExoPlayer? = null
    private var zapRec: RecursosPlayer? = null
    private val zapSoltarPrazo = Runnable {
        if (zapP != null) { Log.i(TAG, "[zap] kept player released: no channel opened in time"); zapSoltar() }
    }
    private val zapVeuPrazo = Runnable { zapVeu = false }
    private fun zapSegurar(): Boolean {
        val armado = zapArmado; zapArmado = false
        val p = player; val r = recursosAtuais
        if (armado && (p == null || r == null || !canalAberto || trailerPedido || limitedSession || limitedNext ||
            r.cache != null || preparo != null || esperaModo || superficie == null || zapP != null))
            Log.i(TAG, "[zap] not kept: player=${p != null} canal=$canalAberto trailer=$trailerPedido limited=$limitedSession/$limitedNext " +
                "cache=${r?.cache != null} preparo=${preparo != null} modo=$esperaModo superficie=${superficie != null}")
        if (!armado || p == null || r == null || !canalAberto || trailerPedido || limitedSession || limitedNext ||
            r.cache != null || preparo != null || esperaModo || superficie == null || zapP != null) {
            if (armado && zapP == null) zapVeu = false   // Casa (2026-12-15): raised by quadro(6), nothing held behind it
            return false
        }
        liberar(manter = true)
        zapP = p; zapRec = r
        p.volume = 0f
        // Casa (2026-12-15): paused too, not only muted: kept playing, the old channel went on moving in the guide preview
        // under the new channel's title for 1-8 s. Paused, the decoder holds its last frame (the still picture) and
        // nothing more is shown; the new open sets playWhenReady again (abrirMain, querTocar).
        p.playWhenReady = false
        zapVeu = true
        principal.removeCallbacks(zapSoltarPrazo); principal.postDelayed(zapSoltarPrazo, 8_000L)
        principal.removeCallbacks(zapVeuPrazo); principal.postDelayed(zapVeuPrazo, 12_000L)
        Log.i(TAG, "[zap] player kept for the next channel")
        return true
    }
    private fun zapAdotar(preparada: Preparo?): RecursosPlayer? {
        val r = zapRec ?: return null
        if (preparada != null || !canalPedido || trailerPedido || limitedNext || player != null) { zapSoltar(); return null }
        principal.removeCallbacks(zapSoltarPrazo)
        zapP = null; zapRec = null
        return r
    }
    private fun zapSoltar() {
        principal.removeCallbacks(zapSoltarPrazo)
        zapVeu = false
        val p = zapP ?: return
        val r = zapRec
        zapP = null; zapRec = null
        r?.adotado = false; r?.carga?.cancelada = true; r?.liberado = true
        val sv = superficie
        try { sv?.layoutParams = FrameLayout.LayoutParams(1, 1) } catch (_: Exception) { }
        superficie = null
        liberarEmFundo(p, sv) { r?.let { liberarFontePreparo(it) } }
        if (r != null && tap === r.tap) {
            tap.encerrar()
            try { nativeAudioEstado(AudioSyncTap.FMT_NENHUM) } catch (_: UnsatisfiedLinkError) {}
        }
    }
    private fun esquecerQuadro() {
        quadroPedido++; esconderQuadro()
        quadroBitmap?.recycle(); quadroBitmap = null
        quadroTitulo = ""; quadroUrl = ""
    }
    // PixelCopy reads the hardware Surface, not SDL's transparent framebuffer.
    // Never wait for it on exit. One small bitmap and one request, no decoder held.
    @JvmStatic fun quadro(acao: Int): Int {
        if (acao == 3) return if (quadroVisivel || zapVeu) 1 else 0
        // Casa (2026-12-15): 7 = a channel zap is under way (the old picture is held), so the C side keeps the
        // loading plasma off: the owner saw the frozen channel, then the plasma, then the new one.
        if (acao == 7) return if (zapVeu) 1 else 0
        // Casa (2026-12-15): 8 = the zap's own held picture only (kept player or the zap's still frame), for the TV
        // guide preview: quadro(3) is also true for the warm-resume picture and the PiP still of another title.
        if (acao == 8) return if (zapVeu || zapBitmap != null) 1 else 0
        // Casa (2026-12-15): 9 = drop the zap's held picture (the guide closed its preview, or OK grew a channel still
        // loading to full screen): otherwise the preview-sized still frame stayed up to 12 s (zapPrazo), quadro(3)
        // stayed 1 and the next film or channel opened its hole on it. The kept player itself is left to zapSoltar
        // or to the next open; the warm-resume picture and the PiP still are not touched.
        if (acao == 9) {
            zapVeu = false
            principal.post {
                principal.removeCallbacks(zapVeuPrazo)
                if (zapBitmap != null) { Log.i(TAG, "[zap] quadro parado retirado: anteprima chiusa"); esconderQuadro() }
                zapEm = 0L; zapFormato = ""
            }
            return 0
        }
        // Casa (2026-12-15): a live channel is about to be closed for another. zapVeu goes up HERE, in the C side's
        // own call: set later by zapSegurar on the main thread, the C side drew 3-5 black frames on the Mi Box
        // before the hole reopened. zapSegurar takes it down again when the player is not kept.
        if (acao == 6) { zapArmado = true; zapVeu = true; principal.removeCallbacks(zapVeuPrazo); principal.postDelayed(zapVeuPrazo, 12_000L); return 0 }
        if (acao == 4) return pipToken
        if (acao == 1) { pipGer.incrementAndGet(); pipToken = 0 }
        principal.post {
            if (acao == 0) { esquecerQuadro(); esquecerPip(); return@post }
            if (acao == 5) { zapCongelar(); return@post }
            if (acao == 2) { mostrarQuadro(quadroUrl, quadroTitulo); return@post }
            if (acao != 1 || capturando || tituloQuadro.isEmpty() || !quadroVisto) return@post
            val sv = superficie ?: return@post
            if (!sv.holder.surface.isValid) return@post
            val titulo = tituloAberto; val url = urlAtual; val token = ++quadroPedido
            val cab = cabAtual; val pos = player?.currentPosition ?: 0L
            val ger = pipGer.get(); val restrito = limitedSession
            val b = try { Bitmap.createBitmap(480, (480 * videoH / videoW.coerceAtLeast(1)).coerceIn(1, 480), Bitmap.Config.ARGB_8888) }
                    catch (_: OutOfMemoryError) { return@post }
            capturando = true
            try {
                PixelCopy.request(sv, b, { resultado ->
                    capturando = false
                    // Casa (2026-12-12): "success" can still be the decoder's compressed memory
                    // (coloured noise, seen with AV1) or black: then the frame is decoded again
                    // from the file (QuadroSoft).
                    val bom = resultado == PixelCopy.SUCCESS && !quasePreto(b) && !QuadroSoft.ruidoso(b)
                    if (token != quadroPedido) b.recycle()
                    else if (bom) guardarQuadro(b, titulo, url)
                    else {
                        Log.i(TAG, "[pip] PixelCopy result $resultado not usable")
                        b.recycle()
                        if (!restrito) quadroDoArquivo(url, cab, pos, titulo, token, ger)
                    }
                }, principal)
            } catch (_: Exception) { capturando = false; b.recycle() }
        }
        return 0
    }
    // A good frame serves both the mini PiP and the warm resume.
    private fun guardarQuadro(b: Bitmap, titulo: String, url: String) {
        try { b.copy(Bitmap.Config.ARGB_8888, false)?.let { publicarPip(it) } } catch (_: OutOfMemoryError) {}
        if (mornoLigado && titulo.isNotEmpty()) {
            quadroBitmap?.recycle(); quadroBitmap = b; quadroTitulo = titulo; quadroUrl = url
            quadroAte = SystemClock.elapsedRealtime() + CacheSessao.LIMITE_MS
        } else b.recycle()
    }
    private fun quadroDoArquivo(url: String, cab: String, pos: Long, titulo: String, token: Int, ger: Int) {
        Thread({
            android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_BACKGROUND)
            val velho = { ger != pipGer.get() }
            try {
                // First the exit animation and the old player's release (RAM and decoder).
                SystemClock.sleep(900)
                var n = 0
                while (n++ < 20 && liberacoesEmCurso.get() > 0 && !velho()) SystemClock.sleep(150)
                if (!velho()) QuadroSoft.tirar(url, cab, pos, velho)?.let { b ->
                    principal.post { if (token == quadroPedido && !velho()) guardarQuadro(b, titulo, url) else b.recycle() }
                }
            } catch (e: Exception) { Log.w(TAG, "[pip] file frame: $e") }
            catch (_: OutOfMemoryError) { Log.w(TAG, "[pip] file frame: out of memory") }
        }, "nv-pip-arquivo").start()
    }
    private fun mostrarQuadro(url: String, titulo: String) {
        if (zapBitmap != null) return   // Casa (2026-12-15): the zap's still frame is on screen until the new channel's first frame
        esconderQuadro()
        if (titulo.isEmpty()) return // Home trailer leaves the last title snapshot alone.
        if (!mornoLigado || SystemClock.elapsedRealtime() >= quadroAte || titulo != quadroTitulo || url != quadroUrl) { esquecerQuadro(); return }
        val b = quadroBitmap ?: return
        val act = activity ?: return; val c = camada ?: return
        val v = ImageView(act)
        v.setBackgroundColor(android.graphics.Color.BLACK)
        v.scaleType = ImageView.ScaleType.FIT_CENTER
        v.setImageBitmap(b); v.isFocusable = false
        c.addView(v, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT))
        quadroView = v; quadroVisivel = true
    }
    private var cacheMidia: CacheMidia? = null
    private var cacheEstado = CacheSessao.DESLIGADO
    private var cacheTiques = 0
    // Volume of this open (0..200) and the processor of its audio sink.
    private var ganhoPct = 100
    // With bitstream (passthrough) the processor is bypassed by the sink, so
    // its gain needs no passthrough state here; C caps the row at 100%.
    private var processador: GanhoAudioProcessor? = null
    private const val CACHE_RELATO_TIQUES = 8      // 8 x 250 ms: usage every 2 s

    private fun relatarCache(minha: Int) {
        if (!atual(minha)) return
        val c = cacheMidia
        val ativo = c != null && cacheEstado == CacheSessao.ATIVO
        try {
            nativeCache(cacheEstado, cacheMbPedido, if (ativo) c!!.limiteMb else 0, if (ativo) c!!.usadoMb() else 0)
        } catch (e: UnsatisfiedLinkError) { Log.w(TAG, "cache sem lib: $e") }
    }

    private fun aplicarGanho() {
        player?.volume = GanhoMath.volumePlayer(ganhoPct)
        processador?.ganho = GanhoMath.reforco(ganhoPct)
    }

    // Passive StreamFit (PassivoMedidor.kt). Delivery from any thread (the chunks download
    // on their own threads); the C side only takes a short mutex.
    private val medidor = PassivoMedidor(
        { SystemClock.elapsedRealtime() }, { System.currentTimeMillis() }, { PassivoMedidor.redeGlobal }
    ) { e ->
        try { nativeFitPassiva(e.rede, e.geracao, e.origem, e.kbps, e.fimMs) }
        catch (t: UnsatisfiedLinkError) { Log.w(TAG, "passivo sem lib: $t") }
    }
    private var medidorToken = 0L
    private fun medirEstado(p: ExoPlayer) {
        val st = p.playbackState
        medidor.estado(medidorToken,
            p.playWhenReady && (st == Player.STATE_READY || st == Player.STATE_BUFFERING), pronto)
    }

    private fun atual(minha: Int) = minha == sessao && pedidoAtivo == pedidos.get()
    private fun confirmarRetomada(geracao: Int, aceita: Boolean) {
        if (geracao != 0) try { nativeRetomada(geracao, if (aceita) 1 else 0) }
        catch (e: UnsatisfiedLinkError) { Log.w(TAG, "retomada sem lib: $e") }
    }

    // #345: uploaded app logs do not include Kotlin's logcat diagnostics.
    private fun relatarAudio(minha: Int, texto: String) {
        if (!atual(minha)) return
        val linha = "sessao=$minha $texto"
        Log.i(TAG, "[audio] $linha")
        try { nativeAudioLog(linha) } catch (_: UnsatisfiedLinkError) { }
    }

    // Exception messages may include stream Format.id/label or URLs (#345).
    private fun camposErroAudio(erro: Throwable): String {
        val formato = when (erro) {
            is AudioSink.InitializationException -> erro.format
            is AudioSink.WriteException -> erro.format
            is AudioSink.ConfigurationException -> erro.format
            else -> null
        }
        val codigo = when (erro) {
            is AudioSink.WriteException -> erro.errorCode
            is MediaCodecDecoderException -> erro.errorCode
            is android.media.MediaCodec.CodecException -> erro.errorCode
            else -> null
        }
        val recuperavel = when (erro) {
            is AudioSink.InitializationException -> erro.isRecoverable
            is AudioSink.WriteException -> erro.isRecoverable
            is android.media.MediaCodec.CodecException -> erro.isRecoverable
            else -> null
        }
        return "erro=${erro.javaClass.simpleName}" +
            (if (erro is AudioSink.UnexpectedDiscontinuityException)
                " expectedUs=${erro.expectedPresentationTimeUs} actualUs=${erro.actualPresentationTimeUs}" else "") +
            (codigo?.let { " errorCode=$it" } ?: "") +
            (formato?.let { " hz=${it.sampleRate} canais=${it.channelCount} encoding=${it.pcmEncoding} mime=${it.sampleMimeType}" } ?: "") +
            (recuperavel?.let { " isRecoverable=$it" } ?: "")
    }

    // Fatal cause chains retain only class names and allowlisted numeric fields.
    private fun camposErroCausa(erro: Throwable): String {
        return erro.javaClass.simpleName + when (erro) {
            is ExoPlaybackException -> " errorCode=${erro.errorCode} type=${erro.type} rendererIndex=${erro.rendererIndex}"
            is PlaybackException -> " errorCode=${erro.errorCode}"
            is HttpDataSource.InvalidResponseCodeException -> " responseCode=${erro.responseCode} errorCode=${erro.reason}"
            is DataSourceException -> " errorCode=${erro.reason}"
            is AudioSink.WriteException -> " errorCode=${erro.errorCode}"
            is MediaCodecDecoderException -> " errorCode=${erro.errorCode}"
            is android.media.MediaCodec.CodecException -> " errorCode=${erro.errorCode}"
            else -> ""
        }
    }

    private fun ev(tipo: Int, a: Int = 0, b: Int = 0) {
        try { nativeEvento(tipo, a, b) } catch (e: UnsatisfiedLinkError) { Log.w(TAG, "evento $tipo sem lib: $e") }
    }

    // One silent, surface-free player. Its request counter is independent of
    // the visible session: even a queued prepare is invalidated by Back/stop.
    private data class ConsultaPreparo(val token: Int, val estado: Int)
    private val travaPreparo = Any()
    @Volatile private var preparoEhProximo = false   // kind of the last one requested, known before the main thread builds it
    private val pedidosPreparo = AtomicInteger()
    @Volatile private var consultaPreparo = ConsultaPreparo(0, 0)
    @Volatile private var preparo: Preparo? = null
    private const val PREPARO_MAX_US = 5_000_000L
    private const val PREPARO_ESPERA_MS = 30_000L

    private class CargaPlayer(val minMs: Int, maxMs: Int, val bytes: Int, preparando: Boolean, inicioMs: Int = 1_500,
                              reinicioMs: Int = 5_000) :
        DefaultLoadControl(DefaultAllocator(true, C.DEFAULT_BUFFER_SEGMENT_SIZE),
            // Casa (01/12/2026): starts with 1.5 s in the buffer instead of 2.5 (the
            // owner, on a weak network, saw the wait before the first frame). After
            // a stall it keeps asking for 5 s, so it does not stall again right away.
            // Casa (2026-12-15): live channels start with 0.8 s (inicioMs), for zapping; NuvioPlusIPTV's
            // shortest profile uses 0.25 s. The 5 s after a stall stays.
            // Casa (15/12/2026): the restart threshold after a stall is a parameter; live channels pass 1.5 s
            // (resume quickly after a stall), films and episodes keep 5 s.
            minMs, maxMs, inicioMs, reinicioMs, bytes, false, 0, false) {
        @Volatile var adotada = !preparando
        @Volatile var cancelada = false
        // At most 1/16 of the heap (1/32 on low-RAM, where the active player
        // and the parallel downloader already press the limit), with the same
        // heap ceiling as normal play.
        private val tetoPreparo = (Runtime.getRuntime().maxMemory() / (if (poucaRamAparelho) 32 else 16))
            .coerceIn(8L shl 20, (if (poucaRamAparelho) 8L else 16L) shl 20).coerceAtMost(bytes.toLong()).toInt()
        fun esperarCapacidade() {
            // HLS/DASH can load a whole large segment between LoadControl
            // checks. Pause reads at the same allocator ceiling as progressive
            // media, retaining the paused player instead of letting that chunk
            // overrun the preparation budget. Loader cancellation interrupts it.
            while (!adotada && !cancelada && allocator.totalBytesAllocated >= tetoPreparo) {
                try { Thread.sleep(20) }
                catch (_: InterruptedException) {
                    Thread.currentThread().interrupt()
                    throw InterruptedIOException("preparation canceled")
                }
            }
            if (cancelada) throw InterruptedIOException("preparation canceled")
        }
        fun cheio() = allocator.totalBytesAllocated >= tetoPreparo
        override fun shouldContinueLoading(parameters: LoadControl.Parameters): Boolean =
            if (adotada) super.shouldContinueLoading(parameters)
            else parameters.bufferedDurationUs < PREPARO_MAX_US && allocator.totalBytesAllocated < tetoPreparo
        override fun shouldStartPlayback(parameters: LoadControl.Parameters): Boolean =
            if (adotada) super.shouldStartPlayback(parameters)
            else parameters.bufferedDurationUs >= 2_500_000L || allocator.totalBytesAllocated >= tetoPreparo
    }

    // Adoption keeps the samples already buffered. At its next progressive
    // read, the loader continues at the exact unread byte through the ordinary
    // parallel/cache chain; it never downloads the initial range a second time.
    // Starting with ParaleloDataSource would allocate its 4 MB prefetch chunks
    // outside LoadControl's allocator, defeating the preparation memory cap.
    private class OrigemPlayer(@Volatile var fabrica: DataSource.Factory, private val carga: CargaPlayer) : DataSource.Factory {
        override fun createDataSource(): DataSource = object : DataSource {
            private var atual: DataSource? = null
            private var fabricaAberta: DataSource.Factory? = null
            private var spec: DataSpec? = null
            private var lidos = 0L
            private val ouvintes = ArrayList<TransferListener>()
            override fun open(dataSpec: DataSpec): Long {
                spec = dataSpec; lidos = 0L
                return abrirFonte(dataSpec, fabrica)
            }
            private fun abrirFonte(dataSpec: DataSpec, fonte: DataSource.Factory): Long {
                val d = fonte.createDataSource()
                for (o in ouvintes) d.addTransferListener(o)
                atual = d
                fabricaAberta = fonte
                return d.open(dataSpec)
            }
            override fun read(buffer: ByteArray, offset: Int, length: Int): Int {
                carga.esperarCapacidade()
                val s = spec
                val fonte = fabrica
                if (s != null && fonte !== fabricaAberta && ParaleloDataSource.serve(s.uri) &&
                    (s.length == C.LENGTH_UNSET.toLong() || lidos < s.length)) {
                    // AIO/debrid resolution already happened during preparation.
                    // Continue at the redirected media URL, with the same headers.
                    val finalUri = atual?.uri ?: s.uri
                    val restante = s.buildUpon().setUri(finalUri)
                        .setKey(s.key ?: s.uri.toString()).build().subrange(lidos)
                    atual?.close()
                    abrirFonte(restante, fonte)
                }
                val n = atual?.read(buffer, offset, length) ?: C.RESULT_END_OF_INPUT
                if (n > 0) lidos += n
                return n
            }
            override fun getUri(): Uri? = atual?.uri
            override fun getResponseHeaders(): Map<String, List<String>> = atual?.responseHeaders ?: emptyMap()
            override fun close() {
                try { atual?.close() } finally { atual = null; spec = null; fabricaAberta = null }
            }
            override fun addTransferListener(transferListener: TransferListener) {
                ouvintes.add(transferListener)
                atual?.addTransferListener(transferListener)
            }
        }
    }

    private class SeletorAudioPreparo(context: Context, private val preferencia: String) :
        DefaultTrackSelector(context) {

        private data class FaixaAudio(
            val renderer: Int,
            val grupo: androidx.media3.common.TrackGroup,
            val indice: Int,
            val idioma: String,
            val selecionada: Boolean
        )

        override fun selectAllTracks(
            mappedTrackInfo: androidx.media3.exoplayer.trackselection.MappingTrackSelector.MappedTrackInfo,
            rendererFormatSupports: Array<Array<IntArray>>,
            rendererMixedMimeTypeAdaptationSupports: IntArray,
            params: DefaultTrackSelector.Parameters
        ): Array<androidx.media3.exoplayer.trackselection.ExoTrackSelection.Definition?> {
            val definicoes = super.selectAllTracks(mappedTrackInfo, rendererFormatSupports,
                rendererMixedMimeTypeAdaptationSupports, params)
            if (preferencia.isEmpty()) return definicoes

            // TrackSelectionUtil.buildTracks and publicarFaixas use this exact
            // renderer/group/track order. C receives only FORMAT_HANDLED audio,
            // capped at FAIXAS_MAX, not every format the selector can try playing.
            val faixas = ArrayList<FaixaAudio>(FAIXAS_MAX)
            publicar@ for (r in 0 until mappedTrackInfo.rendererCount) {
                if (mappedTrackInfo.getRendererType(r) != C.TRACK_TYPE_AUDIO) continue
                val grupos = mappedTrackInfo.getTrackGroups(r)
                for (g in 0 until grupos.length) {
                    val grupo = grupos[g]
                    if (grupo.type != C.TRACK_TYPE_AUDIO) continue
                    for (i in 0 until grupo.length) {
                        if (mappedTrackInfo.getTrackSupport(r, g, i) != C.FORMAT_HANDLED) continue
                        val selecao = definicoes[r]
                        faixas.add(FaixaAudio(r, grupo, i, codigoPublicado(grupo.getFormat(i).language),
                            selecao != null && selecao.group == grupo && i in selecao.tracks))
                        if (faixas.size == FAIXAS_MAX) break@publicar
                    }
                }
            }
            if (faixas.size < 2) return definicoes

            // Tracks marks every member of an adaptive definition selected. C
            // keeps the FIRST such published member, or audioAtual=0 if none was
            // published as selected. Preserve the full definition in either case.
            val atual = faixas.firstOrNull { it.selecionada } ?: faixas[0]
            if (atual.idioma.isNotEmpty() && casa(atual.idioma, preferencia)) return definicoes
            val alvo = faixas.firstOrNull { it.idioma.isNotEmpty() && casa(it.idioma, preferencia) }
                ?: return definicoes

            for (r in definicoes.indices) {
                if (mappedTrackInfo.getRendererType(r) == C.TRACK_TYPE_AUDIO) definicoes[r] = null
            }
            definicoes[alvo.renderer] = androidx.media3.exoplayer.trackselection.ExoTrackSelection.Definition(
                alvo.grupo, alvo.indice)
            return definicoes
        }

        // The native path first copies Format.language through deJString's 16-byte
        // buffer, rejects ONLY these exact lower-case sentinels, then snprintf
        // copies at most seven UTF-8 bytes into VideoFaixa.idioma[8]. Latin-1 here
        // is a lossless byte key: truncation may end inside a UTF-8 character.
        private fun codigoPublicado(raw: String?): String {
            if (raw == null) return ""
            val bytes = ByteArray(15)
            var usados = 0
            var i = 0
            while (i < raw.length && usados + 5 < 16) {
                var c = raw[i++].code
                if (c in 0xD800 until 0xDC00 && i < raw.length && raw[i].code in 0xDC00 until 0xE000) {
                    c = 0x10000 + ((c - 0xD800) shl 10) + (raw[i++].code - 0xDC00)
                }
                // Later strcmp/snprintf stop at the first NUL in the native buffer.
                if (c == 0) break
                when {
                    c < 0x80 -> bytes[usados++] = c.toByte()
                    c < 0x800 -> {
                        bytes[usados++] = (0xC0 or (c shr 6)).toByte()
                        bytes[usados++] = (0x80 or (c and 0x3F)).toByte()
                    }
                    c < 0x10000 -> {
                        bytes[usados++] = (0xE0 or (c shr 12)).toByte()
                        bytes[usados++] = (0x80 or ((c shr 6) and 0x3F)).toByte()
                        bytes[usados++] = (0x80 or (c and 0x3F)).toByte()
                    }
                    else -> {
                        bytes[usados++] = (0xF0 or (c shr 18)).toByte()
                        bytes[usados++] = (0x80 or ((c shr 12) and 0x3F)).toByte()
                        bytes[usados++] = (0x80 or ((c shr 6) and 0x3F)).toByte()
                        bytes[usados++] = (0x80 or (c and 0x3F)).toByte()
                    }
                }
            }
            val recebido = String(bytes, 0, usados, Charsets.ISO_8859_1)
            if (recebido == "und" || recebido == "unknown" || recebido == "zxx") return ""
            return recebido.take(7)
        }

        // Match the native byte-wise ASCII language codes without locale-dependent
        // Unicode folding, trimming, ranking or Media3 preferred-language scoring.
        private fun minusculasAscii(codigo: String): String = buildString(codigo.length) {
            for (c in codigo) append(if (c in 'A'..'Z') (c.code + 32).toChar() else c)
        }

        private fun familia(codigo: String): String {
            val baixo = minusculasAscii(codigo)
            familias[baixo]?.let { return it }
            return baixo.takeWhile { it != '-' && it != '_' }.take(7)
        }

        // codigo is already a native published byte key. The request preference
        // comes from C's ling_audio(); encode it as the same UTF-8 byte key.
        private fun casa(codigo: String, pref: String): Boolean {
            if (pref.isEmpty()) return true
            if (codigo.isEmpty()) return false
            val p = String(pref.toByteArray(Charsets.UTF_8), Charsets.ISO_8859_1).substringBefore('\u0000')
            if (p.isEmpty()) return true
            if (minusculasAscii(codigo) == minusculasAscii(p)) return true
            val a = familia(codigo)
            val b = familia(p)
            if (a == b) return true
            if (a == "sh" || b == "sh") {
                val outro = if (a == "sh") b else a
                return outro == "hr" || outro == "sr" || outro == "bs"
            }
            return false
        }

        companion object {
            // Exact immutable familia() aliases from src/linguas.c. No selector,
            // player, selection parameters or mutable lifecycle state is shared.
            private val familias = mapOf(
                "pob" to "pt", "por" to "pt", "ptb" to "pt", "pt-br" to "pt", "pt_br" to "pt", "br" to "pt",
                "eng" to "en", "en-us" to "en", "en_us" to "en", "en-gb" to "en", "en_gb" to "en",
                "spa" to "es", "esp" to "es", "fre" to "fr", "fra" to "fr", "ger" to "de", "deu" to "de",
                "ita" to "it", "jpn" to "ja", "kor" to "ko", "chi" to "zh", "zho" to "zh",
                "rus" to "ru", "ara" to "ar", "hin" to "hi", "dut" to "nl", "nld" to "nl",
                "swe" to "sv", "nor" to "no", "dan" to "da", "fin" to "fi", "pol" to "pl",
                "tur" to "tr", "heb" to "he", "tha" to "th", "cze" to "cs", "gre" to "el",
                "hun" to "hu", "rum" to "ro", "ron" to "ro", "ukr" to "uk", "vie" to "vi", "ind" to "id",
                "ces" to "cs", "ell" to "el", "slk" to "sk", "slo" to "sk", "bul" to "bg",
                "msa" to "ms", "may" to "ms", "srp" to "sr", "scc" to "sr", "hrv" to "hr",
                "scr" to "hr", "slv" to "sl", "est" to "et", "lav" to "lv", "lit" to "lt",
                "cat" to "ca", "eus" to "eu", "baq" to "eu", "glg" to "gl", "isl" to "is",
                "ice" to "is", "fas" to "fa", "per" to "fa", "fil" to "tl", "tgl" to "tl",
                "nob" to "no", "nno" to "no", "nb" to "no", "nn" to "no", "iw" to "he",
                "chs" to "zh", "cht" to "zh", "zht" to "zh", "zhe" to "zh", "ze" to "zh",
                "pb" to "pt", "ptbr" to "pt", "spn" to "es", "ea" to "es",
                "jp" to "ja", "cz" to "cs", "du" to "nl", "gr" to "el", "in" to "id", "ma" to "ms",
                "bos" to "bs", "hbs" to "sh"
            )
        }
    }

    private class RecursosPlayer(val carga: CargaPlayer, val alvoMs: Int, val idiomaAudio: String = "") {
        lateinit var p: ExoPlayer
        lateinit var origem: OrigemPlayer
        lateinit var rede: (Long) -> DataSource.Factory
        lateinit var renderizadores: androidx.media3.exoplayer.DefaultRenderersFactory
        lateinit var fabricaMidia: DefaultMediaSourceFactory
        // Casa (2026-12-18): libass for the ASS/SSA tracks of MKV files (AssLegenda.kt); one per player, kept when
        // montarFontes runs again for the same player.
        var ass: AssLegenda? = null
        var fontePrecarregada: PreloadMediaSource? = null
        var fioPreparo: HandlerThread? = null
        var seletorPreparo: DefaultTrackSelector? = null
        var capacidadesPreparo: androidx.media3.exoplayer.RendererCapabilitiesList? = null
        var bandaPreparo: DefaultBandwidthMeter? = null
        var liberado = false
        @Volatile var adotado = carga.adotada
        @Volatile var audioFormato = AudioSyncTap.FMT_NENHUM
        @Volatile var velocidadePcm = false
        val proc = GanhoAudioProcessor()
        val tap = AudioSyncTap(
            { pcm, n, pts -> if (adotado) try { nativeAudioPcm(pcm, n, pts) } catch (_: UnsatisfiedLinkError) {} },
            { fmt ->
                audioFormato = fmt
                if (adotado) try { nativeAudioEstado(fmt) } catch (_: UnsatisfiedLinkError) {}
            }
        )
        var cache: CacheMidia? = null
        var cacheEstado = CacheSessao.DESLIGADO
        // Casa (2026-12-18): B16, this session holds one reference to ReservaNativa (native read-ahead slots).
        var reserva = false
        private val reservaSolta = java.util.concurrent.atomic.AtomicBoolean()
        fun usaReserva() = reserva && !reservaSolta.get()
        fun soltarReserva() { if (reserva && reservaSolta.compareAndSet(false, true)) ReservaNativa.devolver() }
        fun construido() = ::p.isInitialized
        fun promover(token: Long) {
            origem.fabrica = rede(token)
            carga.adotada = true
            adotado = true
        }
    }

    private class Preparo(val token: Int, val pedido: Int, val url: String, val cab: String,
                          val inicioMs: Int, val fracao: Int, val buffer: Int, val cacheMb: Int, val proximo: Boolean = false,
                          val idiomaAudio: String = "", val kbps: Int = 0) {
        var recursos: RecursosPlayer? = null
        var ouvinte: Player.Listener? = null
        var analitico: AnalyticsListener? = null
        @Volatile var fracaoPendente = if (inicioMs <= 0) fracao else 0
        @Volatile var inicioAceito = false
        @Volatile var posicaoFonteMs = inicioMs.toLong()
        @Volatile var duracaoFonteMs = C.TIME_UNSET
        @Volatile var fonteBusca = false
        @Volatile var faixasFonteProntas = false
        var decoderDv = false
    }

    private fun preparoAtual(s: Preparo) = preparo === s && s.pedido == pedidosPreparo.get()
    private fun publicarPreparo(s: Preparo, estado: Int) {
        synchronized(travaPreparo) {
            if (preparoAtual(s) && consultaPreparo.token == s.token)
                consultaPreparo = ConsultaPreparo(s.token, estado)
        }
    }

    private fun soltarPreparo() {
        val s = preparo ?: return
        preparo = null
        val r = s.recursos ?: return
        if (r.construido()) {
            try { s.ouvinte?.let { r.p.removeListener(it) } } catch (_: Exception) {}
            try { s.analitico?.let { r.p.removeAnalyticsListener(it) } } catch (_: Exception) {}
        }
        soltarRecursosPreparo(r)
    }

    private fun liberarFontePreparo(r: RecursosPlayer) {
        r.fontePrecarregada?.releasePreloadMediaSource()
        val fio = r.fioPreparo ?: return
        Handler(fio.looper).post {
            r.seletorPreparo?.release()
            r.capacidadesPreparo?.release()
            (r.carga.allocator as? DefaultAllocator)?.reset()
            fio.quitSafely()
        }
    }

    private fun soltarRecursosPreparo(r: RecursosPlayer) {
        if (r.liberado) return
        r.liberado = true
        r.adotado = false
        r.carga.cancelada = true
        if (r.construido()) liberarEmFundo(r.p, null) { liberarFontePreparo(r) }
        else liberarFontePreparo(r)
        r.cache?.liberar()
        r.soltarReserva()
    }

    @JvmOverloads @JvmStatic fun preparar(url: String, cabecalhos: String, inicioMs: Int, fracao: Int,
                           token: Int, buffer: Int, cacheMb: Int, idiomaAudio: String = "", kbps: Int = 0) {
        enfileirarPreparo(url, cabecalhos, inicioMs, fracao, token, buffer, cacheMb, false, idiomaAudio, kbps)
    }

    @JvmOverloads @JvmStatic fun prepararProximo(url: String, cabecalhos: String, inicioMs: Int, fracao: Int,
                                  token: Int, buffer: Int, cacheMb: Int, idiomaAudio: String = "", kbps: Int = 0) {
        enfileirarPreparo(url, cabecalhos, inicioMs, fracao, token, buffer, cacheMb, true, idiomaAudio, kbps)
    }

    private fun enfileirarPreparo(url: String, cabecalhos: String, inicioMs: Int, fracao: Int,
                                 token: Int, buffer: Int, cacheMb: Int, proximo: Boolean, idiomaAudio: String, kbps: Int) {
        if (token <= 0 || url.isEmpty() || limitedNext) return
        val pedido = synchronized(travaPreparo) {
            val n = pedidosPreparo.incrementAndGet()
            consultaPreparo = ConsultaPreparo(token, 1)
            preparoEhProximo = proximo
            n
        }
        principal.post {
            if (pedido != pedidosPreparo.get()) return@post
            soltarPreparo()
            val s = Preparo(token, pedido, url, cabecalhos, inicioMs.coerceAtLeast(0),
                if (inicioMs > 0) 0 else fracao.coerceIn(0, 9999), buffer.coerceIn(0, 256), cacheMb.coerceIn(0, 1024), proximo, idiomaAudio, kbps.coerceIn(0, 400_000))
            preparo = s
            prepararMain(s, SystemClock.elapsedRealtime())
        }
    }

    private fun prepararMain(s: Preparo, espera: Long) {
        if (!preparoAtual(s)) return
        val act = activity
        if (!s.proximo && liberacoesEmCurso.get() > 0 && SystemClock.elapsedRealtime() - espera < 3000L) {
            principal.postDelayed({ prepararMain(s, espera) }, 25)
            return
        }
        if (act == null || (!s.proximo && (player != null || liberacoesEmCurso.get() > 0))) {
            publicarPreparo(s, -1)
            return
        }
        try {
            val r = criarPlayer(act, s.url, s.cab, s.buffer, s.cacheMb, true, 0, !s.proximo, s.idiomaAudio, kbps = s.kbps)
            s.recursos = r
            if (s.proximo) {
                prepararFonteProxima(act, s, r)
                agendarPrazoPreparo(s)
                return
            }
            val p = r.p
            p.volume = 0f
            p.playWhenReady = false
            val ouv = object : Player.Listener {
                override fun onTimelineChanged(timeline: Timeline, reason: Int) {
                    if (!preparoAtual(s) || s.fracaoPendente <= 0) return
                    if (p.isCurrentMediaItemLive) { s.fracaoPendente = 0; return }
                    val d = p.duration
                    if (d == C.TIME_UNSET || d <= 1000L || !p.isCurrentMediaItemSeekable) return
                    val f = s.fracaoPendente
                    s.fracaoPendente = 0
                    try { p.seekTo(d * f / 10000L); s.inicioAceito = true }
                    catch (e: Exception) { Log.w(TAG, "preparo: retomada recusada: $e") }
                }
                override fun onPlaybackStateChanged(state: Int) {
                    if (!preparoAtual(s)) return
                    if (state == Player.STATE_READY) {
                        if (s.fracao > 0 && !s.inicioAceito) {
                            publicarPreparo(s, -1)
                            soltarPreparo()
                        } else publicarPreparo(s, 2)
                    } else if (state == Player.STATE_BUFFERING) publicarPreparo(s, 1)
                    else if (state == Player.STATE_ENDED) {
                        publicarPreparo(s, -1)
                        soltarPreparo()
                    }
                }
                override fun onPlayerError(error: PlaybackException) {
                    if (!preparoAtual(s)) return
                    Log.w(TAG, "[preparo] falhou: ${error.errorCodeName}")
                    publicarPreparo(s, -1)
                    soltarPreparo()
                }
            }
            val ana = object : AnalyticsListener {
                override fun onVideoDecoderInitialized(eventTime: AnalyticsListener.EventTime, decoderName: String,
                                                       initializedTimestampMs: Long, initializationDurationMs: Long) {
                    if (preparoAtual(s)) s.decoderDv = decoderDolby(decoderName)
                }
            }
            s.ouvinte = ouv; s.analitico = ana
            p.addListener(ouv); p.addAnalyticsListener(ana)
            val item = itemMidia(s.url)
            if (s.inicioMs > 0) { p.setMediaItem(item, s.inicioMs.toLong()); s.inicioAceito = true }
            else p.setMediaItem(item)
            p.prepare()
            Log.i(TAG, "[preparo] iniciado token=${s.token} pos=${s.inicioMs} fracao=${s.fracao}")
            agendarPrazoPreparo(s)
        } catch (e: Exception) {
            Log.w(TAG, "[preparo] criar: $e")
            publicarPreparo(s, -1)
            soltarPreparo()
        }
    }

    private fun agendarPrazoPreparo(s: Preparo) {
        principal.postDelayed({
            if (preparoAtual(s) && consultaPreparo.estado == 1) {
                publicarPreparo(s, -1)
                soltarPreparo()
            }
        }, PREPARO_ESPERA_MS)
    }

    private class FonteComDuracao(fonte: MediaSource, private val receber: (Timeline) -> Unit) : WrappingMediaSource(fonte) {
        override fun onChildSourceInfoRefreshed(newTimeline: Timeline) {
            receber(newTimeline)
            super.onChildSourceInfoRefreshed(newTimeline)
        }
    }

    private fun prepararFonteProxima(act: Activity, s: Preparo, r: RecursosPlayer) {
        // Sample queues only. Capabilities must have their own descriptors:
        // querying a live audio renderer would enter the current AudioSink from
        // this other looper. These renderers are never enabled, so they create
        // no MediaCodec, AudioTrack, Surface, focus or playback callbacks.
        val fio = HandlerThread("nv-next-preload").apply { start() }
        r.fioPreparo = fio
        val h = Handler(fio.looper)
        val banda = DefaultBandwidthMeter.Builder(act).build() // do not change current playback's ABR meter
        r.bandaPreparo = banda
        val seletor = SeletorAudioPreparo(act, s.idiomaAudio)
        seletor.init({}, banda)
        seletor.parameters = seletor.parameters.buildUpon().setTrackTypeDisabled(C.TRACK_TYPE_TEXT, true).build()
        r.seletorPreparo = seletor
        val descritores = FabricaRender(act, nativeSemDolby())
            .setExtensionRendererMode(androidx.media3.exoplayer.DefaultRenderersFactory.EXTENSION_RENDERER_MODE_ON)
            .setEnableDecoderFallback(true)
        val lista = DefaultRendererCapabilitiesList.Factory(descritores).createRendererCapabilitiesList()
        r.capacidadesPreparo = lista
        val capacidades: Array<RendererCapabilities> = lista.rendererCapabilities
        val fonte = FonteComDuracao(r.fabricaMidia.createMediaSource(itemMidia(s.url))) { timeline ->
            if (!timeline.isEmpty) {
                val w = timeline.getWindow(0, Timeline.Window())
                s.duracaoFonteMs = w.durationMs
                s.fonteBusca = w.isSeekable && !w.isLive
            }
        }
        fun falhou() {
            principal.post {
                if (preparoAtual(s)) { publicarPreparo(s, -1); soltarPreparo() }
            }
        }
        fun retomar(mediaSource: PreloadMediaSource): Boolean {
            val d = s.duracaoFonteMs
            if (!s.fonteBusca || d == C.TIME_UNSET || d <= 1000L) { falhou(); return false }
            s.posicaoFonteMs = d * s.fracaoPendente / 10000L
            s.fracaoPendente = 0
            s.inicioAceito = true
            s.faixasFonteProntas = false
            // The preliminary progressive period has read the container. Stop
            // its preload callback first, then create the exact-position period
            // against the same prepared source on an independent handler.
            h.post { if (preparoAtual(s) && !r.adotado) mediaSource.preload(s.posicaoFonteMs * 1000L) }
            return false
        }
        val controle = object : PreloadMediaSource.PreloadControl {
            override fun onSourcePrepared(mediaSource: PreloadMediaSource): Boolean {
                if (!preparoAtual(s)) return false
                return if (s.fracaoPendente > 0 && s.duracaoFonteMs != C.TIME_UNSET) retomar(mediaSource) else true
            }
            override fun onTracksSelected(mediaSource: PreloadMediaSource): Boolean {
                if (!preparoAtual(s)) return false
                if (s.fracaoPendente > 0) return retomar(mediaSource)
                s.faixasFonteProntas = true
                if (s.inicioMs > 0) s.inicioAceito = s.fonteBusca
                return true
            }
            override fun onContinueLoadingRequested(mediaSource: PreloadMediaSource, bufferedDurationUs: Long): Boolean {
                if (!preparoAtual(s)) return false
                val cheio = r.carga.cheio()
                if (s.faixasFonteProntas && s.fracaoPendente == 0 && (bufferedDurationUs >= 2_500_000L || cheio))
                    publicarPreparo(s, 2)
                return !cheio && bufferedDurationUs < PREPARO_MAX_US
            }
            override fun onLoadedToTheEndOfSource(mediaSource: PreloadMediaSource) {
                if (s.faixasFonteProntas && s.fracaoPendente == 0) publicarPreparo(s, 2) else falhou()
            }
            override fun onUsedByPlayer(mediaSource: PreloadMediaSource) { /* retain queues until player creates its period */ }
            override fun onPreloadError(error: PreloadException, mediaSource: PreloadMediaSource) {
                Log.w(TAG, "[preparo] proximo falhou: ${error.javaClass.simpleName}")
                falhou()
            }
        }
        r.fontePrecarregada = PreloadMediaSource.Factory(r.fabricaMidia, controle, seletor, banda,
            capacidades, r.carga.allocator, fio.looper).createMediaSource(fonte)
        r.fontePrecarregada!!.preload(s.inicioMs.toLong() * 1000L)
        // A large adaptive chunk may be paused at the byte ceiling before its
        // loading callback returns. The selected sample queues still qualify.
        val observar = object : Runnable {
            override fun run() {
                if (!preparoAtual(s)) return
                if (s.faixasFonteProntas && s.fracaoPendente == 0 && r.carga.cheio()) publicarPreparo(s, 2)
                principal.postDelayed(this, TIQUE_MS)
            }
        }
        principal.postDelayed(observar, TIQUE_MS)
        Log.i(TAG, "[preparo] proximo iniciado token=${s.token} pos=${s.inicioMs} fracao=${s.fracao}")
    }

    @JvmStatic fun prepararEstado(token: Int): Int {
        val c = consultaPreparo
        return if (token > 0 && c.token == token) c.estado else 0
    }

    @JvmStatic fun cancelarPreparo(token: Int) {
        val pedido = synchronized(travaPreparo) {
            if (token != 0 && token != consultaPreparo.token) return
            val n = pedidosPreparo.incrementAndGet()
            consultaPreparo = ConsultaPreparo(0, 0)
            n
        }
        principal.post { if (pedido == pedidosPreparo.get()) soltarPreparo() }
    }

    @JvmOverloads @JvmStatic fun abrirPreparada(url: String, cabecalhos: String, inicioMs: Int, fracao: Int,
                                 geracao: Int, token: Int, idiomaAudio: String = "") {
        val pedido = pedidos.incrementAndGet()
        lembrarAbertura(pedido, url, cabecalhos, inicioMs, if (inicioMs > 0) 0 else fracao, geracao)
        val preparoPedido = synchronized(travaPreparo) {
            val n = pedidosPreparo.incrementAndGet()
            consultaPreparo = ConsultaPreparo(0, 0) // a token can be consumed once
            n
        }
        principal.post {
            if (pedido != pedidos.get()) return@post
            val s = preparo
            val inicio = inicioMs.coerceAtLeast(0)
            val f = if (inicio > 0) 0 else fracao.coerceIn(0, 9999)
            val r = s?.recursos
            if (preparoPedido == pedidosPreparo.get() && s != null && r != null && s.token == token &&
                s.url == url && s.cab == cabecalhos && s.inicioMs == inicio && s.fracao == f &&
                s.idiomaAudio == idiomaAudio &&
                s.buffer == bufferPreset && s.cacheMb == cacheMbPedido && (!r.construido() || r.p.playerError == null) &&
                (f == 0 || s.inicioAceito || s.fracaoPendente > 0)) {
                preparo = null
                if (r.construido()) {
                    s.ouvinte?.let { r.p.removeListener(it) }
                    s.analitico?.let { r.p.removeAnalyticsListener(it) }
                }
                abrirMain(url, cabecalhos, false, inicio, geracao, pedido, f, preparada = s)
            } else {
                soltarPreparo()
                abrirMain(url, cabecalhos, false, inicio, geracao, pedido, f)
            }
        }
    }

    // --- ciclo de vida (NuvioActivity) ---------------------------------------

    // UI-thread mode changes use the same coordinate policy as the native canvas.
    fun interfaceModo(mobile: Boolean) {
        interfaceMobile = mobile
        reaplicarJanela()
    }

    // onCreate, AFTER super.onCreate (libmain.so already loaded by SDL).
    @JvmStatic
    fun iniciar(activity: Activity, camada: FrameLayout) {
        this.activity = activity
        this.camada = camada
        // F07: seek cache folders of a process that died (crash, kill) go now.
        CacheMidia.limparSobras(activity.cacheDir)
        novaSuperficie(activity)
        // The layer only gets a size after layout: reapplies the window when it changes.
        camada.addOnLayoutChangeListener { _, l, t, r, b, ol, ot, or2, ob ->
            if (r - l != or2 - ol || b - t != ob - ot) reaplicarJanela()
        }
        try { nativeIniciar() } catch (e: UnsatisfiedLinkError) {
            Log.w(TAG, "nativeIniciar sem a lib ainda; o C acha a classe pelo ClassLoader da Activity: $e")
        }
        informarTela(activity)
        val d = decoders4k
        try { nativeDecoder4k(d[0], d[1], d[2], d[3]) }
        catch (e: UnsatisfiedLinkError) { Log.w(TAG, "decoder4k sem lib: $e") }
    }

    // Screen HDR/Dolby Vision capability, for the automatic source choice. Empty list
    // or error = -1 (unknown); never assumes the screen does NOT have HDR.
    private fun informarTela(activity: Activity) {
        try {
            @Suppress("DEPRECATION")
            val tipos = activity.windowManager.defaultDisplay.hdrCapabilities?.supportedHdrTypes
            if (tipos == null || tipos.isEmpty()) { nativeTela(-1, -1); return }
            val dv = if (tipos.contains(android.view.Display.HdrCapabilities.HDR_TYPE_DOLBY_VISION)) 1 else 0
            nativeTela(1, dv)
        } catch (e: Throwable) { Log.w(TAG, "informarTela: $e") }
    }

    // #409: one query per process, independent of the screen resolution.
    // 24 fps is the UHD film floor; it does not promise 4K60 nor support for every profile.
    private val decoders4k: IntArray by lazy {
        val mimes = arrayOf("video/hevc", "video/avc", "video/x-vnd.on2.vp9", "video/av01")
        val resultado = IntArray(4) { -1 }
        try {
            val codecs = android.media.MediaCodecList(android.media.MediaCodecList.REGULAR_CODECS).codecInfos
            if (codecs.isEmpty()) return@lazy resultado
            for ((i, mime) in mimes.withIndex()) {
                var suporta = false
                var incerto = false
                for (codec in codecs) {
                    try {
                        val nome = codec.name.lowercase(java.util.Locale.ROOT)
                        if (codec.isEncoder || nome.endsWith(".secure") ||
                            nome.startsWith("omx.google.") || nome.startsWith("c2.android.") ||
                            nome.startsWith("c2.google.") || nome.contains(".sw.") ||
                            (android.os.Build.VERSION.SDK_INT >= 29 && codec.isSoftwareOnly)) continue
                        if (!codec.supportedTypes.any { it.equals(mime, ignoreCase = true) }) continue
                        val v = codec.getCapabilitiesForType(mime).videoCapabilities
                        if (v == null) { incerto = true; continue }
                        if (v.isSizeSupported(3840, 2160) && v.areSizeAndRateSupported(3840, 2160, 24.0)) {
                            suporta = true
                            break
                        }
                    } catch (e: Exception) { incerto = true; Log.w(TAG, "decoder4k $mime: $e") }
                }
                resultado[i] = if (suporta) 1 else if (incerto) -1 else 0
            }
        } catch (e: Exception) { Log.w(TAG, "decoder4k: $e") }
        resultado
    }

    // onPause: pauses (the C side learns through event 3) and saves the position; the
    // player stays alive so onResume needs nothing.
    @JvmStatic
    fun pausarPeloSistema() {
        cancelarPreparo(0)
        // Cancel queued opens but retain callbacks of the current paused session.
        val aindaAtual = pedidoAtivo == pedidos.get()
        val pedido = pedidos.incrementAndGet()
        if (aindaAtual) pedidoAtivo = pedido
        // Casa (2026-12-18): an open the C side asked for that had not started yet (queued on the main thread, or
        // polling for the previous release) is dropped by the increment above, and nothing told the C side: back
        // from Home it waited on a loading screen until its deadline marked a good source dead. Remember it, so
        // onResume can ask for it again if nothing newer came in between (retomarPeloSistema).
        val ab = ultimaAbertura
        aberturaCancelada = if (!aindaAtual && ab != null && ab.pedido == pedido - 1) ab else null
        aberturaCanceladaPedido = pedido
        // Casa (2026-12-17): remember whether the film was PLAYING (not paused by the person) when the system took
        // the screen, so onResume can carry on. See retomarPeloSistema.
        val p = player
        val tocava = aindaAtual && p != null && !pausaPedida && (p.playWhenReady || esperaModo) &&
                     p.playbackState != Player.STATE_ENDED && p.playbackState != Player.STATE_IDLE
        retomarSistemaPedido = if (tocava) pedido else 0
        retomarSistemaEm = SystemClock.elapsedRealtime()
        // Casa (2026-12-14): the hold for the display mode must not release the film behind the Home.
        cancelarEsperaModo(false)
        try { p?.pause() } catch (e: Exception) { Log.w(TAG, "pausarPeloSistema: $e") }
    }

    // Casa (2026-12-17): Reddit, "opening the TV picture settings pauses the film and it does not resume". A system
    // overlay (picture or sound menu, volume panel of some TVs) only PAUSES the activity: onPause without onStop.
    // When it closes, the film goes on by itself, under three conditions:
    //   1. it was playing when the overlay came (a film the person had paused stays paused);
    //   2. the activity was never stopped in between (Home key, another app, screen off all go through onStop,
    //      and there the person really left: esquecerRetomadaSistema clears the mark);
    //   3. less than RETOMAR_SISTEMA_MS went by and no other opening or pause happened since.
    private const val RETOMAR_SISTEMA_MS = 10L * 60L * 1000L
    @Volatile private var retomarSistemaPedido = 0
    @Volatile private var retomarSistemaEm = 0L
    @JvmStatic
    fun esquecerRetomadaSistema() { retomarSistemaPedido = 0 }
    // Casa (2026-12-18): the last open asked by the C side, and the one onPause cancelled before it started.
    private class AberturaPedida(val pedido: Int, val url: String, val cab: String, val inicioMs: Int,
                                 val fracao: Int, val geracao: Int)
    @Volatile private var ultimaAbertura: AberturaPedida? = null
    @Volatile private var aberturaCancelada: AberturaPedida? = null
    @Volatile private var aberturaCanceladaPedido = 0
    private fun lembrarAbertura(pedido: Int, url: String, cab: String, inicioMs: Int, fracao: Int, geracao: Int) {
        ultimaAbertura = AberturaPedida(pedido, url, cab, inicioMs, fracao, geracao)
    }
    @JvmStatic
    fun retomarPeloSistema() {
        val ab = aberturaCancelada
        aberturaCancelada = null
        // Only if no open, stop or other pause came after the one that cancelled it: then the C side is still
        // waiting for exactly this source. Called on the main thread, like the posted opens.
        if (ab != null && aberturaCanceladaPedido == pedidos.get()) {
            Log.i(TAG, "[player] abertura cancelada pela pausa do sistema: pedida de novo")
            abrirRetomada(ab.url, ab.cab, ab.inicioMs, ab.fracao, ab.geracao)
            return
        }
        val pedido = retomarSistemaPedido
        retomarSistemaPedido = 0
        if (pedido == 0) return
        val passou = SystemClock.elapsedRealtime() - retomarSistemaEm
        val p = player
        if (p == null || pedido != pedidos.get() || pedidoAtivo != pedido || pausaPedida || passou > RETOMAR_SISTEMA_MS) {
            Log.i(TAG, "[player] retomada do sistema: nao (${passou} ms)")
            return
        }
        Log.i(TAG, "[player] retomada do sistema: continua depois de ${passou} ms")
        try { p.playWhenReady = querTocar() } catch (e: Exception) { Log.w(TAG, "retomarPeloSistema: $e") }
    }

    // onDestroy: solta player e superficie.
    @JvmStatic
    fun encerrar() {
        cancelarPreparo(0)
        soltarPreparo()
        pedidos.incrementAndGet()
        liberar()
        esquecerQuadro(); esquecerPip(); CacheMidia.descartar("app exit")
        val sv = superficie
        if (sv != null) (sv.parent as? FrameLayout)?.removeView(sv)
        principal.removeCallbacks(voltarTaxa); superficieUi = null
        superficie = null
        camada = null
        activity = null
    }

    // --- chamadas do C (qualquer fio) -----------------------------------------

    @JvmStatic fun abrir(url: String, cabecalhos: String) { abrirPosicao(url, cabecalhos, 0, 0) }
    @JvmStatic fun abrirPosicao(url: String, cabecalhos: String, inicioMs: Int, geracao: Int) {
        if (!trailerDeixaPreparo()) cancelarPreparo(0)
        val pedido = pedidos.incrementAndGet()
        lembrarAbertura(pedido, url, cabecalhos, inicioMs, 0, geracao)
        principal.post {
            if (pedido == pedidos.get()) abrirMain(url, cabecalhos, false, inicioMs.coerceAtLeast(0), geracao, pedido)
        }
    }
    @JvmStatic fun abrirRetomada(url: String, cabecalhos: String, inicioMs: Int, fracao: Int, geracao: Int) {
        if (!trailerDeixaPreparo()) cancelarPreparo(0)
        val pedido = pedidos.incrementAndGet()
        lembrarAbertura(pedido, url, cabecalhos, inicioMs, fracao, geracao)
        principal.post {
            if (pedido == pedidos.get())
                abrirMain(url, cabecalhos, false, inicioMs.coerceAtLeast(0), geracao, pedido, fracao.coerceIn(0, 9999))
        }
    }
    @JvmStatic fun parar() {
        if (!trailerDeixaPreparo()) cancelarPreparo(0)
        val pedido = pedidos.incrementAndGet()
        principal.post { if (pedido == pedidos.get() && !zapSegurar()) liberar() }
    }
    private var pausaPedida = false
    @JvmStatic fun pausar(p: Int) {
        principal.post {
            pausaPedida = p != 0
            // Casa (2026-12-14): held for the display mode, playWhenReady is already false and Media3 reports
            // nothing: the C side is told here, or it would show "playing" over a still picture.
            if (esperaModo && pausaPedida) ev(EV_PAUSADO)
            player?.playWhenReady = querTocar()
        }
    }
    // Casa (2026-12-14): THE NETWORK DROPPED. Loads the same item again in the same player: Media3 keeps the
    // position, the tracks and the surface, so the last frame stays on screen while it reconnects.
    @JvmStatic fun repreparar() {
        principal.post {
            if (pedidoAtivo != pedidos.get()) return@post   // another opening is on its way
            val p = player
            if (p == null) { ev(EV_ERRO, -1, C.TRACK_TYPE_UNKNOWN); return@post }
            Log.i(TAG, "[player] rede: prepara de novo na mesma sessao=$sessao pos=${p.currentPosition}")
            try {
                p.stop()        // a stalled download is still "loading": prepare alone would do nothing
                if (p.isCurrentMediaItemLive) p.seekToDefaultPosition()   // the old position may have left the window
                p.prepare()     // playWhenReady is untouched: a film paused by the system stays paused
            } catch (e: Exception) {
                Log.w(TAG, "[player] repreparar: $e")
                ev(EV_ERRO, -1, C.TRACK_TYPE_UNKNOWN)
            }
        }
    }
    // Episode handoff arms this token before the old visible session closes.
    // Stop only that session; the exact selected preload keeps its queues.
    @JvmStatic fun pararMantendoPreparo(token: Int) {
        val preparoPedido = synchronized(travaPreparo) {
            if (token > 0 && consultaPreparo.token == token) pedidosPreparo.get() else -1
        }
        if (preparoPedido < 0) cancelarPreparo(0)
        val pedido = pedidos.incrementAndGet()
        principal.post {
            if (pedido != pedidos.get()) return@post
            if (preparoPedido < 0 || preparoPedido != pedidosPreparo.get()) {
                cancelarPreparo(0)
                soltarPreparo()
            }
            liberar()
        }
    }
    @JvmStatic fun buscar(ms: Int) {
        val pedido = pedidos.get()
        principal.post {
            if (pedido == pedidos.get()) {
                relatarAudio(sessao, "seek alvoMs=$ms")
                player?.seekTo(ms.coerceAtLeast(0).toLong())
            }
        }
    }
    @JvmStatic fun volume(pct: Int) { principal.post { player?.volume = pct.coerceIn(0, 100) / 100f } }
    // F07: cache limit for the NEXT opens (MB, 0 = off) and the session volume
    // 0..200 (above 100 only while the audio is PCM).
    // #338: buffer size in MiB (0 Auto; C already clamped it to free RAM), sticky, read at open.
    @Volatile private var bufferPreset = 0
    @JvmStatic fun buffer(mb: Int) { bufferPreset = mb.coerceIn(0, 256) }
    // Declared kbps of the next open (0 = unknown/trailer), sticky like buffer().
    @Volatile private var kbpsDeclarado = 0
    @JvmStatic fun kbps(k: Int) { kbpsDeclarado = k.coerceIn(0, 400_000) }
    // Casa (2026-12-12): a 24 fps trailer made Android take the TV from 60 to 24 Hz, and back when the
    // focus moved: each change is a new HDMI handshake, seconds of black (seen on the Mi Box with
    // "match content frame rate" = always). A trailer keeps the mode the interface runs at; films and
    // episodes keep matching theirs.
    @Volatile private var trailerPedido = false
    @Volatile private var trailerChamada = false   // the same, seen by the calling thread at once
    // Casa (2026-12-13): a trailer opening or closing on the title page leaves the saved link warming behind it
    // (sample queues only, no decoder). Everything else still drops the preparation.
    private fun trailerDeixaPreparo() = trailerChamada && preparoEhProximo
    @JvmStatic fun trailer(on: Int) { trailerChamada = on != 0; principal.post { trailerPedido = on != 0 } }   // in line with the openings
    // Casa (2026-12-15): the C side says whether the next full-screen open is a live channel (player_eh_canal),
    // posted in line with the openings like trailer(). Used only to pick the display mode (canal50).
    @Volatile private var canalPedido = false
    @JvmStatic fun canal(on: Int) { principal.post { canalPedido = on != 0 } }
    private fun segurarTaxa(h: android.view.SurfaceHolder) {
        if (!trailerPedido || android.os.Build.VERSION.SDK_INT < 30) return
        // An explicit vote also stops Android from guessing the rate out of the frames.
        val hz = taxaInterface() ?: return
        if (votarTaxa(h.surface, hz)) Log.i(TAG, "[quadro] trailer mantem a tela em $hz Hz")
    }
    // Casa (2026-12-12): tearing a trailer down could still leave the TV at 23.976 Hz, and the whole
    // interface then ran at 24 fps until some film changed it again. The trailer's own vote could not
    // bring it back: the plain setFrameRate only accepts switches without a break in the picture, and
    // 24 to 60 has one. So the interface's surface votes for its own ~60 Hz, with breaks allowed, and
    // withdraws the vote while a film, an episode or a channel owns the screen.
    private var superficieUi: android.view.SurfaceHolder? = null
    private var taxaUi = 0f        // what the interface surface asks for now; 0 = no preference
    private var taxaBoa = 0f       // the panel's own rate, as first seen (50 Hz boxes keep 50)
    // Casa (2026-12-12): a film kept paused behind the Home (mini PiP, two minutes) does not own the
    // screen: the interface asks for its 60 Hz, and gives them up when the film comes back.
    private var retidaUi = false
    private fun telaDaInterface() = player == null || trailerPedido || retidaUi
    @JvmStatic fun retida(on: Int) {
        principal.post {
            retidaUi = on != 0 && player != null
            principal.removeCallbacks(voltarTaxa)
            if (retidaUi) { if (!manterModo()) soltarTaxaDoFilme(); principal.postDelayed(voltarTaxa, 1200L) }   // after the flight to the corner
            else if (player != null) { taxaDaInterface(trailerPedido); modoTentado = false; pedirTaxaDoFilme() }
        }
    }
    private val voltarTaxa = Runnable {
        if (!telaDaInterface()) return@Runnable
        if (manterModo()) { ficarNoModo(); return@Runnable }
        soltarTaxaDoFilme(); taxaDaInterface(true)
    }
    // Casa (2026-12-15): every mode change blanks the HDMI picture for 1-2 s, and the owner saw it on the way
    // back from a live channel to the Home ("it looks like a bug"). A mode we asked for at 50 Hz or more is
    // kept when the player closes: the interface runs fine there, so the only blank is the one at the start,
    // hidden by the loading screen. The next video asks its own mode (or gives it back) when it opens.
    // A 24/25/30 Hz mode is still given back: the whole interface would otherwise run at 24 fps (2026-12-12).
    private fun manterModo(): Boolean {
        if (modoFilme == 0) return false
        val d = activity?.windowManager?.defaultDisplay ?: return false
        return d.mode.modeId == modoFilme && d.mode.refreshRate >= 49f
    }
    private fun ficarNoModo() {
        cancelarEsperaModo(true)
        val hz = activity?.windowManager?.defaultDisplay?.mode?.refreshRate ?: return
        principal.removeCallbacks(voltarTaxa)
        if (hz != taxaUi) { taxaUi = hz; votarTaxa(superficieUi?.surface, hz) }
        logTaxa("[quadro] saida: a tela fica em $hz Hz (sem novo apagao)")
    }
    private fun taxaInterface(): Float? {
        val d = activity?.windowManager?.defaultDisplay ?: return null
        if (manterModo()) return d.mode.refreshRate   // Casa (2026-12-15): the kept 50 Hz, see manterModo
        if (d.mode.refreshRate >= 49f) { if (taxaBoa == 0f) taxaBoa = d.mode.refreshRate; return taxaBoa }
        if (taxaBoa > 0f) return taxaBoa
        return d.supportedModes.firstOrNull { it.physicalWidth == d.mode.physicalWidth && it.refreshRate in 59f..61f }?.refreshRate
    }
    private fun votarTaxa(s: android.view.Surface?, hz: Float): Boolean {
        if (s == null || !s.isValid || android.os.Build.VERSION.SDK_INT < 30) return false
        return try {
            if (android.os.Build.VERSION.SDK_INT >= 31)
                s.setFrameRate(hz, android.view.Surface.FRAME_RATE_COMPATIBILITY_DEFAULT, android.view.Surface.CHANGE_FRAME_RATE_ALWAYS)
            else s.setFrameRate(hz, android.view.Surface.FRAME_RATE_COMPATIBILITY_DEFAULT)
            true
        } catch (e: Exception) { Log.w(TAG, "votarTaxa: $e"); false }
    }
    // Casa (2026-12-14): asked on Reddit, "the TV does not switch to the film's rate". Media3 only asks for
    // switches that keep the picture (ONLY_IF_SEAMLESS), and over HDMI 60 to 24 never does. With the setting on
    // "always" we do what NuvioTV, Nuvio-KE (both GPL-3.0) and Just Player do, because those are the ones people
    // already use on many TVs: the WINDOW asks for the matching display mode by id (preferredDisplayModeId, no
    // Surface vote), as soon as the selected video track says its rate and BEFORE the film starts. Playback is
    // held (playWhenReady false) until the display reports the new mode on two readings 60 ms apart, or 4 s
    // pass, plus a pause for the TV to lock on the new HDMI signal; then it starts. The first version asked at
    // the first rendered frame, so the HDMI handshake ate the opening seconds. The mode is given back when the
    // player closes or hides behind the Home.
    private var taxaFilmeSempre = false
    // Casa (2026-12-15): seen on the Mi Box with the system's "match content frame rate: always"
    // (match_content_frame_rate=2): on Canale 5 (IPTV, 25 fps) the firmware took the TV to 1080p 23.976 Hz
    // while Media3 voted 25 fps "only if seamless", and the live picture judders. A live channel at 25 or 50 fps
    // now asks the window for the 50 Hz mode of the same resolution itself, through the same path as the films
    // (pedirTaxaDoFilme, mode given back on close). Our setting is respected: with "always" this was already
    // our vote; with "only if seamless" we take over only when the SYSTEM is set to "always", i.e. when the TV
    // was going to switch with a blank screen anyway, just to the wrong rate. Otherwise nothing changes.
    private var canalAberto = false
    private var canal50 = false
    private fun taxaNossa() = taxaFilmeSempre || canal50
    private fun fps25ou50(f: Float) = f in 24.5f..25.5f || f in 49.5f..50.5f
    // DisplayManager.getMatchContentFrameRateUserPreference (API 31): 0 never, 1 seamless only, 2 always, -1 unknown.
    private fun afrDoSistema(): Int {
        if (android.os.Build.VERSION.SDK_INT < 31) return -1
        return try {
            (activity?.getSystemService(Context.DISPLAY_SERVICE) as? android.hardware.display.DisplayManager)
                ?.matchContentFrameRateUserPreference ?: -1
        } catch (e: Exception) { -1 }
    }
    private var modoFilme = 0
    private var modoTentado = false      // one request per opening: never a second switch with the film running
    @Volatile private var esperaModo = false   // playback held while the TV changes mode
    private var esperaModoDesde = 0L
    private var esperaModoBons = 0
    private const val MODO_SONDA_MS = 60L
    private const val MODO_PRAZO_MS = 4000L
    private const val MODO_ASSENTA_MS = 2000L
    private const val MODO_FPS_MIN = 20f       // below it the container's number is not a film rate
    private fun querTocar() = !pausaPedida && !esperaModo
    private fun modoParaFps(d: android.view.Display, fps: Float): android.view.Display.Mode? {
        val agora = d.mode
        val iguais = d.supportedModes.filter { it.physicalWidth == agora.physicalWidth && it.physicalHeight == agora.physicalHeight }
        if (iguais.size <= 1) return null
        // The double first (25 -> 50, 29.97 -> 59.94): the menus over the film stay fluid. Then the rate itself,
        // then the whole multiples a 100/120 Hz panel offers. Exact before near, so that 23.976 does not land on
        // 24.000 when both exist; "near" is the larger of 0.08 Hz and 0.3 %, as in the apps above.
        val alvos = if (fps >= 49f) floatArrayOf(fps, fps * 2f) else floatArrayOf(fps * 2f, fps, fps * 3f, fps * 4f, fps * 5f)
        for (passo in 0..1) for (a in alvos) {
            val tol = if (passo == 0) 0.012f else Math.max(0.08f, a * 0.003f)
            iguais.minByOrNull { Math.abs(it.refreshRate - a) }?.let { if (Math.abs(it.refreshRate - a) <= tol) return it }
        }
        return null
    }
    private val sondarModo = object : Runnable {
        override fun run() {
            if (!esperaModo) return
            val atual = try { activity?.windowManager?.defaultDisplay?.mode?.modeId ?: 0 } catch (e: Exception) { 0 }
            val passou = SystemClock.elapsedRealtime() - esperaModoDesde
            if (atual == modoFilme && modoFilme != 0) esperaModoBons++ else esperaModoBons = 0
            if (esperaModoBons >= 2) {
                logTaxa("[quadro] a tela entrou no modo $modoFilme em ${passou}ms; espera ${MODO_ASSENTA_MS}ms o sinal firmar")
                principal.postDelayed(fimEsperaModo, MODO_ASSENTA_MS)
            } else if (passou >= MODO_PRAZO_MS) {
                logTaxa("[quadro] a tela nao confirmou o modo $modoFilme em ${passou}ms (esta em $atual): o filme comeca assim mesmo")
                fimEsperaModo.run()
            } else principal.postDelayed(this, MODO_SONDA_MS)
        }
    }
    private val fimEsperaModo = Runnable {
        if (esperaModo) {
            esperaModo = false
            player?.playWhenReady = querTocar()
            logTaxa("[quadro] filme liberado para tocar (pausa pedida=$pausaPedida)")
        }
    }
    // A new opening, a close, the film hidden behind the Home: nothing may stay held.
    private fun cancelarEsperaModo(retoma: Boolean) {
        principal.removeCallbacks(sondarModo); principal.removeCallbacks(fimEsperaModo)
        if (!esperaModo) return
        esperaModo = false
        if (retoma) player?.playWhenReady = querTocar()
    }
    // `fps` of the selected video track (onTracksChanged), or the player's own format when the film comes back
    // from behind the Home. `antes` = the film has not shown a frame yet, so it can be held.
    private fun pedirTaxaDoFilme(fpsDado: Float = -1f, antes: Boolean = false) {
        if (!taxaNossa() || telaDaInterface() || modoTentado) return
        var fps = if (fpsDado >= MODO_FPS_MIN) fpsDado else player?.videoFormat?.frameRate ?: -1f
        if (fps < MODO_FPS_MIN) fps = taxaMedidaFps
        if (fps < MODO_FPS_MIN) {
            // Casa (2026-12-14): issue #2, "set to always, everything stays at 60, no black screen at all". Many MKV
            // and TS files declare no frame rate (seen on the Mi Box: video=-1.0fps), and the request stopped here.
            // The rate is now measured from the timestamps of the first frames (quadroMeta), then asked again.
            if (!medidaPedida) {
                medidaPedida = true; medN = 0; medirTaxa = true
                logTaxa("[quadro] o arquivo nao informa a taxa: mede pelos primeiros ${MED_QUADROS} quadros")
            }
            return
        }
        val act = activity ?: return
        // Casa (2026-12-15): see canal50. A channel that is not 25/50 fps goes back to Media3's seamless vote.
        if (canal50 && !taxaFilmeSempre && !fps25ou50(fps)) {
            modoTentado = true; canal50 = false
            soltarTaxaDoFilme()
            player?.setVideoChangeFrameRateStrategy(C.VIDEO_CHANGE_FRAME_RATE_STRATEGY_ONLY_IF_SEAMLESS)
            logTaxa("[quadro] diretta ${fps}fps: nao e 25/50, a frequencia fica com o Media3 (so sem interrupcao)")
            return
        }
        val canal5 = canalAberto && fps25ou50(fps)
        modoTentado = true
        try {
            val d = act.windowManager.defaultDisplay
            val m = modoParaFps(d, if (canal5) 50f else fps)
            if (m == null) { logTaxa("[quadro] nenhum modo da tela serve para ${fps}fps"); return }
            if (canal5) logTaxa("[quadro] diretta ${fps}fps: pede 50 Hz (modo ${m.modeId}@${m.refreshRate} ${m.physicalWidth}x${m.physicalHeight}, sempre=$taxaFilmeSempre)")
            if (m.modeId == d.mode.modeId) { logTaxa("[quadro] filme ${fps}fps: a tela ja esta em ${m.refreshRate} Hz"); return }
            val lp = act.window.attributes
            lp.preferredDisplayModeId = m.modeId
            act.window.attributes = lp
            modoFilme = m.modeId
            logTaxa("[quadro] filme ${fps}fps: janela pede o modo ${m.modeId}@${m.refreshRate}, antes de tocar=$antes")
            if (antes) {
                esperaModo = true; esperaModoDesde = SystemClock.elapsedRealtime(); esperaModoBons = 0
                player?.playWhenReady = false
                principal.removeCallbacks(sondarModo); principal.removeCallbacks(fimEsperaModo)
                principal.postDelayed(sondarModo, MODO_SONDA_MS)
            }
        } catch (e: Exception) { Log.w(TAG, "pedirTaxaDoFilme: $e") }
    }
    // Casa (2026-12-14): frame rate measured from presentation timestamps, for files that declare none.
    @Volatile private var medirTaxa = false
    private var medidaPedida = false
    private var taxaMedidaFps = -1f
    private const val MED_QUADROS = 25
    private val medPts = LongArray(MED_QUADROS)
    private var medN = 0                 // playback thread only while medirTaxa is on
    private val TAXAS_PADRAO = floatArrayOf(23.976f, 24f, 25f, 29.97f, 30f, 50f, 59.94f, 60f)
    // Median interval picks the family; containers that round to the millisecond (MKV) cannot tell 23.976 from
    // 24 in one second, so the mean decides only when it is clearly on one side, and film rates win a tie.
    private fun taxaDosQuadros(pts: LongArray): Float {
        val t = pts.sortedArray()
        val d = LongArray(t.size - 1) { t[it + 1] - t[it] }
        val med = d.sortedArray()[d.size / 2]
        if (med <= 0L) return -1f
        val bruto = 1_000_000f / med
        val perto = TAXAS_PADRAO.minByOrNull { Math.abs(it - bruto) } ?: return -1f
        if (Math.abs(perto - bruto) > perto * 0.04f) return -1f
        val par = when (perto) { 23.976f, 24f -> floatArrayOf(23.976f, 24f); 29.97f, 30f -> floatArrayOf(29.97f, 30f)
                                 59.94f, 60f -> floatArrayOf(59.94f, 60f); else -> return perto }
        val limpo = d.all { Math.abs(it - med) <= med * 3 / 10 }
        if (!limpo) return par[0]
        val media = 1_000_000f * (t.size - 1) / (t[t.size - 1] - t[0])
        val meio = (par[0] + par[1]) / 2f
        return if (media > meio + (par[1] - par[0]) * 0.3f) par[1] else par[0]
    }
    // Casa (2026-12-15): issue #2, the live stats panel shows the video's frame rate and the TV's refresh rate.
    // The rate comes from the selected video track or, when the file declares none, from the timestamps of its
    // first frames (own buffer, independent of the "match frame rate" measurement). The panel asks once a second.
    @Volatile private var fpsInfo = -1f
    @Volatile private var telaHzInfo = -1f
    @Volatile private var medirInfo = false
    @Volatile private var formatoFps = -1f
    // Casa (2026-12-15): some MKV/TS declare 1000 or 90000 fps; above 121 the declared rate is not believed.
    private fun fpsOk(f: Float) = f >= MODO_FPS_MIN && f <= 121f
    private val infoPts = LongArray(MED_QUADROS)
    private var infoN = 0                // playback thread only while medirInfo is on
    // qual 0 = video fps x1000, 1 = display refresh x1000; 0 = unknown.
    @JvmStatic fun infoTaxas(qual: Int): Int {
        if (qual == 1) {
            principal.post {
                telaHzInfo = activity?.windowManager?.defaultDisplay?.refreshRate ?: -1f
                // Casa (2026-12-15): fallback when onTracksChanged ran before the reset in load (prepared player);
                // read here because the player may only be touched on the main thread.
                formatoFps = player?.videoFormat?.frameRate ?: -1f
            }
            return if (telaHzInfo > 0f) Math.round(telaHzInfo * 1000f) else 0
        }
        val f = if (fpsOk(fpsInfo)) fpsInfo else formatoFps
        return if (fpsOk(f)) Math.round(f * 1000f) else 0
    }
    private fun aoMedirTaxa(fps: Float) {
        logTaxa("[quadro] taxa medida pelos quadros: ${fps}fps")
        if (fps < MODO_FPS_MIN || !taxaNossa()) return
        taxaMedidaFps = fps
        pedirTaxaDoFilme(fps, true)
    }
    // Casa (2026-12-14): the frame rate lines also go to the app's own log (the one a user can send from
    // the settings), so a report from a TV I do not own shows what the display was asked and what it did.
    private fun logTaxa(s: String) {
        Log.i(TAG, s)
        try { nativeAudioLog(s) } catch (_: UnsatisfiedLinkError) { }
    }
    private fun soltarTaxaDoFilme() {
        cancelarEsperaModo(true)
        if (modoFilme == 0) return
        modoFilme = 0
        try {
            val act = activity ?: return
            val lp = act.window.attributes
            lp.preferredDisplayModeId = 0
            act.window.attributes = lp
            logTaxa("[quadro] janela devolve o modo da tela")
        } catch (e: Exception) { Log.w(TAG, "soltarTaxaDoFilme: $e") }
    }
    private fun taxaDaInterface(segura: Boolean) {
        principal.removeCallbacks(voltarTaxa)
        val hz = if (segura) taxaInterface() ?: 0f else 0f
        if (hz == taxaUi) return
        taxaUi = hz
        if (votarTaxa(superficieUi?.surface, hz)) Log.i(TAG, "[quadro] interface pede $hz Hz")
    }
    // The vote belongs to the Surface: a new one (back from Home, another resolution) starts without it.
    fun superficieDaInterface(h: android.view.SurfaceHolder) {
        superficieUi = h
        taxaUi = 0f
        h.addCallback(object : SurfaceHolder.Callback {
            override fun surfaceCreated(hd: SurfaceHolder) {
                if (hd !== superficieUi) return
                taxaUi = 0f
                if (telaDaInterface()) taxaDaInterface(true)
            }
            override fun surfaceChanged(hd: SurfaceHolder, f: Int, w: Int, a: Int) {}
            override fun surfaceDestroyed(hd: SurfaceHolder) { if (hd === superficieUi) taxaUi = 0f }
        })
    }
    @JvmStatic fun cache(mb: Int) { cacheMbPedido = mb.coerceIn(0, 1024) }
    @JvmStatic fun cacheTitle(id: String) { tituloPedido = id }
    // Profile switch (C side): the kept cache belongs to the old profile.
    @JvmStatic fun descartarGuardado() { principal.post { CacheMidia.descartar("profile switch"); esquecerQuadro(); esquecerPip() } }
    // Casa (2026-12-18): R8 night mode, prepared: no C call yet (a setting and its JNI call come with the feature).
    @Volatile private var noitePedida = false
    @JvmStatic fun noite(ligado: Boolean) {
        principal.post { noitePedida = ligado; processador?.noite = ligado }
    }
    @JvmStatic fun ganho(pct: Int) {
        principal.post { ganhoPct = GanhoMath.pct(pct); aplicarGanho() }
    }
    // C reapplies speed after each open; keep PCM policy with that player.
    @JvmStatic fun velocidade(centesimos: Int) {
        val v = centesimos.coerceIn(25, 400) / 100f
        val pedido = pedidos.get()
        principal.post {
            if (pedido != pedidos.get()) return@post
            val p = player ?: return@post
            val r = recursosAtuais ?: return@post
            val pcm = v != 1f
            // Casa (2026-12-19): hold OK = 2x went black for ~5 s on press AND on release (Mi Box, rebuffers=2 in 13 s):
            // every change between 1x and another speed did stop/seek/prepare, even with the audio already decoded.
            // Now the reload happens only when the sink is NOT known to be on decoded PCM: to leave passthrough (an
            // encoded stream cannot change speed, the decoder must be picked again), or back at 1x when no decoded
            // audio ever arrived (a track with no PCM decoder stayed silent during 2x and needs passthrough back).
            // Once the audio is decoded both directions are a plain setPlaybackSpeed: the decoder in use keeps
            // going, and passthrough returns by itself at the next decoder choice (next video, audio track change).
            if (r.velocidadePcm != pcm && r.tap.codificado == 0) {
                r.velocidadePcm = pcm
                p.setPlaybackSpeed(v)
            } else if (r.velocidadePcm != pcm) {
                val pos = p.currentPosition
                r.velocidadePcm = pcm
                r.tap.codificado = -1
                // Re-select the audio decoder against the new sink capabilities.
                // stop/prepare keeps the media source, track overrides and pause.
                p.stop()
                p.seekTo(pos)
                p.setPlaybackSpeed(v)
                p.prepare()
            } else p.setPlaybackSpeed(v)
            Log.i(TAG, "[speed] requested=$v parameters=${p.playbackParameters.speed} pcm=$pcm")
        }
    }
    private val janelaPedido = AtomicInteger()
    // Request -> applied on the UI thread (definida) -> acknowledged after a
    // traversal on a valid surface (aplicada). Lifecycle/layout events drop the
    // acknowledgement and rearm it; the SDL-side query never mutates state.
    @Volatile private var janelaDefinida = -1
    @Volatile private var janelaAplicada = -1
    @Volatile private var janelaSuperficieAplicada: SurfaceView? = null
    private var janelaUltimoPedido: List<Any?>? = null
    @JvmStatic fun janelaPronta(): Boolean {
        val sv = superficie ?: return false
        return !sv.isLayoutRequested && sv.visibility == View.VISIBLE &&
            sv.holder.surface.isValid && !recriando && !recriaAgendada &&
            janelaAplicada == janelaPedido.get() && janelaSuperficieAplicada === sv
    }
    private fun observarJanela(sv: SurfaceView) {
        sv.addOnLayoutChangeListener { _, l, t, r, b, ol, ot, or2, ob ->
            if (superficie === sv && (l != ol || t != ot || r != or2 || b != ob))
                recuperarJanela(sv)
        }
    }
    private fun recuperarJanela(sv: SurfaceView) {
        janelaSuperficieAplicada = null
        // A request still queued confirms itself once applied.
        val pedido = janelaPedido.get()
        if (janelaDefinida == pedido) confirmarJanela(sv, pedido)
    }
    private fun confirmarJanela(sv: SurfaceView, pedido: Int) {
        // A queued request is not a laid-out SurfaceView. Acknowledge only
        // after traversal, and never let an old request acknowledge a new one.
        sv.viewTreeObserver.addOnPreDrawListener(object : android.view.ViewTreeObserver.OnPreDrawListener {
            override fun onPreDraw(): Boolean {
                if (pedido != janelaPedido.get() || superficie !== sv || player == null) {
                    sv.viewTreeObserver.removeOnPreDrawListener(this)
                } else if (!sv.isLayoutRequested && sv.visibility == View.VISIBLE &&
                           sv.holder.surface.isValid && !recriando && !recriaAgendada) {
                    janelaSuperficieAplicada = sv
                    janelaAplicada = pedido
                    sv.viewTreeObserver.removeOnPreDrawListener(this)
                }
                return true
            }
        })
        sv.invalidate()
    }
    @Synchronized @JvmStatic fun janela(x: Int, y: Int, w: Int, h: Int, encaixa: Int) {
        val geometria = listOf(x, y, w, h, encaixa, superficie)
        // Crop retries still apply layout, but unchanged requests keep their acknowledgement.
        val pedido = if (geometria == janelaUltimoPedido) janelaPedido.get() else {
            janelaUltimoPedido = geometria
            janelaPedido.incrementAndGet()
        }
        principal.post {
            definirJanela(x, y, w, h, encaixa != 0)
            janelaDefinida = pedido
            val sv = superficie ?: return@post
            confirmarJanela(sv, pedido)
        }
    }
    @JvmStatic fun escolher(tipo: Int, idx: Int) { principal.post { escolherMain(tipo, idx) } }

    // --- abrir / liberar ------------------------------------------------------

    private fun itemMidia(url: String): MediaItem {
        // Casa (2026-12-14): TipoMidia also remembers the links that only turned out to be HLS/DASH when asked.
        return MediaItem.Builder().setUri(url).setMimeType(TipoMidia.de(url)).build()
    }

    private fun decoderDolby(nome: String): Boolean {
        val n = nome.lowercase()
        return n.contains("dolby") || Regex("""\.dv(he|h1|av|a1)""").containsMatchIn(n)
    }

    // Cold opens and prepared opens share renderers, headers, cache, decoder
    // fallback and memory policy. Only preload's audio callbacks and source
    // factory stay dormant until this same player becomes the active session.
    private fun criarPlayer(act: Activity, url: String, cabecalhos: String, preset: Int,
                            pedidoCache: Int, preparando: Boolean, geracao: Int, construir: Boolean = true,
                            idiomaAudio: String = "", titulo: String = "", kbps: Int = kbpsDeclarado): RecursosPlayer {
        // On a low-RAM device (ActivityManager: isLowRamDevice,
        // memoryClass <= 128 MB or totalMem <= 3 GiB; the 2.4 GB TCL has
        // memoryClass 192 and only falls under totalMem)
        // the buffer ceiling drops by half: gpu-cache + buffer + parallel chunks +
        // preparation of the next title blew up a 2.4 GB TV
        // (PSS ~575 MB, lmkd killed the app). A device with spare RAM is not changed.
        val heap = Runtime.getRuntime().maxMemory()
        val am = act.getSystemService(Context.ACTIVITY_SERVICE) as? android.app.ActivityManager
        val infoMem = am?.let { a -> android.app.ActivityManager.MemoryInfo().also { a.getMemoryInfo(it) } }
        val totalMem = infoMem?.totalMem ?: 0L
        val poucaRam = (am != null && (am.isLowRamDevice || am.memoryClass <= 128 ||
                        (totalMem in 1L..(3L shl 30)))).also { poucaRamAparelho = it }
        val tetoBuffer = if (poucaRam) (heap / 8).coerceIn(24L shl 20, 48L shl 20).toInt()
                         else (heap / 4).coerceIn(32L shl 20, 96L shl 20).toInt()
        // preset = MiB from Settings (0 Auto). ExoPlayer holds it in the Java heap: never past heap/3.
        // Auto with a high declared bitrate: 48 MB is ~7 s of a 52.8 Mbps remux
        // (TCL rebuffered every 12-30 s). Aim at 30 s of it, never past heap/5
        // and 80 MB on low RAM (the 575 MB PSS kill), heap/3 and 192 MB otherwise.
        val porBitrate = kbps.toLong() * 1000 / 8 * 30
        val tetoAlto = if (poucaRam) minOf(heap / 5, 80L shl 20) else minOf(heap / 3, 192L shl 20)
        // Casa (2026-12-18): B16 (Reddit, Mi Box 3 with Real-Debrid rebuffering on a 70 GB remux). On a low-RAM box a
        // progressive film or episode reads ahead into native slots (ReservaNativa, up to 36 x 4 MB) that the Java heap
        // does not count, and ExoPlayer keeps the small heap budget. Only when the system reports room for them plus
        // 384 MB, so the slots never push the box into the low-memory killer. Never for live channels, trailers, the
        // next episode being prepared, a connection-limited IPTV account or HLS/DASH (their pieces are already small).
        val elegivelReserva = poucaRam && !preparando && !canalPedido && !trailerPedido && preset <= 0 && !limitedNext &&
            !TipoMidia.adaptativo(url) && ParaleloDataSource.serve(Uri.parse(url))
        val vagasReserva = (((infoMem?.availMem ?: 0L) - (384L shl 20)) / ReservaNativa.VAGA).coerceIn(0L, 36L).toInt()
        val comReserva = elegivelReserva && vagasReserva >= 8 && ReservaNativa.obter(vagasReserva)
        if (elegivelReserva && !comReserva) Log.i(TAG, "[player] sem reserva nativa (livre=${(infoMem?.availMem ?: 0L) shr 20} MB)")
        val autoBytes = if (comReserva) tetoBuffer
            else porBitrate.coerceAtMost(tetoAlto).coerceAtLeast(tetoBuffer.toLong()).toInt()
        val (minMs, maxMs, bytes) = if (preset > 0)
            Triple(50_000, 150_000, minOf(preset.toLong() shl 20, heap / 3).toInt())
        else Triple(50_000, 50_000, autoBytes)
        // Casa (2026-12-15): 350 ms for a live channel (NuvioPlusIPTV starts at 250): measured on the Mi Box with 800,
        // 1.2-1.9 s from the key to the first frame, most of it waiting for a live stream that arrives in real time.
        val inicioCarga = if (!preparando && canalPedido && !trailerPedido) 350 else 1_500
        // Casa (15/12/2026): live channels only: 1.5 s to resume after a stall instead of 5 s. Films and series keep
        // 1.5 s / 5 s. The start threshold stays at the 350 ms measured above (lower than the 700 ms suggested).
        val reinicioCarga = if (!preparando && canalPedido && !trailerPedido) 1_500 else 5_000
        val r = try { RecursosPlayer(CargaPlayer(minMs, maxMs, bytes, preparando, inicioCarga, reinicioCarga), maxMs, if (preparando) idiomaAudio else "") }
            catch (e: Throwable) { if (comReserva) ReservaNativa.devolver(); throw e }
        r.reserva = comReserva
        try {
            montarFontes(act, url, cabecalhos, r, pedidoCache, preparando, geracao, titulo)
            // ON: platform decoder/passthrough first, FFmpeg only as fallback.
            // F06 tap is at the sink input; F07 gain stays in its processors.
            // Casa (2026-12-16): "Convert audio to stereo". A sink built with a Context ignores setAudioCapabilities and
            // asks the TV (bitstream for AC-3/E-AC-3/DTS when HDMI accepts them); without a Context it keeps the
            // capabilities given here. DEFAULT_AUDIO_CAPABILITIES is PCM only, so every track is decoded in the app
            // and reaches DownmixAudioProcessor, which mixes it to two channels before the volume boost.
            val downmix = try { nativeDownmix() } catch (_: UnsatisfiedLinkError) { false }
            Log.i(TAG, "[audio] downmix=${if (downmix) 1 else 0}")
            r.renderizadores = object : FabricaRender(act, nativeSemDolby()) {
                override fun buildAudioSink(context: Context, enableFloatOutput: Boolean,
                                            enableAudioTrackPlaybackParams: Boolean): AudioSink {
                    // Sonic needs integer PCM; float output bypasses audio processors.
                    @Suppress("DEPRECATION")
                    val b = if (downmix) DefaultAudioSink.Builder()
                        .setAudioCapabilities(androidx.media3.exoplayer.audio.AudioCapabilities.DEFAULT_AUDIO_CAPABILITIES)
                    else DefaultAudioSink.Builder(context)
                    val procs: Array<androidx.media3.common.audio.AudioProcessor> =
                        if (downmix) arrayOf(DownmixAudioProcessor(), r.proc) else arrayOf(r.proc)
                    return AudioSyncSink(b.setEnableFloatOutput(false)
                        .setEnableAudioTrackPlaybackParams(false)
                        .setAudioProcessors(procs).build(), r.tap, { r.velocidadePcm },
                        { canalPedido && !trailerPedido },   // Casa (2026-12-17): live drift correction (B14)
                        context)   // Casa (2026-12-18): GitHub #14, passthrough back after an HDMI mode change
                }
            }.setExtensionRendererMode(androidx.media3.exoplayer.DefaultRenderersFactory.EXTENSION_RENDERER_MODE_ON)
                .setEnableDecoderFallback(true)
            if (construir) construirPlayer(act, r)
            Log.i(TAG, "[player] buffer preset=$preset min=${minMs / 1000}s max=${maxMs / 1000}s teto=${bytes shr 20}MB preparo=$preparando" +
                if (comReserva) " reserva=${(ReservaNativa.capacidade().toLong() * ReservaNativa.VAGA) shr 20}MB" else "")
            return r
        } catch (e: Exception) {
            soltarRecursosPreparo(r)
            throw e
        }
    }

    // Casa (2026-12-15): the network side of a player (headers, cache, data sources, media source factory), apart
    // from criarPlayer so zapping can give a kept player the sources of the next channel (zapAdotar).
    private fun montarFontes(act: Activity, url: String, cabecalhos: String, r: RecursosPlayer, pedidoCache: Int,
                             preparando: Boolean, geracao: Int, titulo: String) {
        // Casa (15/12/2026): label for the [zap] timing line. Here, not in criarPlayer, because a kept (zapping) player
        // does not go through criarPlayer but does rebuild its sources here.
        // Casa (2026-12-15): the reused player (zapAdotar) never resets abriuEm, so the zap measure has its own start.
        if (!preparando && canalPedido && !trailerPedido) { zapFormato = formatoZap(url); zapAbertoEm = SystemClock.elapsedRealtime() }
        val http = DefaultHttpDataSource.Factory().setAllowCrossProtocolRedirects(true)
            .setConnectTimeoutMs(15000).setReadTimeoutMs(20000)
        val props = HashMap<String, String>()
        var ua: String? = null
        for (linha in cabecalhos.split('\n')) {
            val i = linha.indexOf(':')
            if (i <= 0) continue
            val nome = linha.substring(0, i).trim()
            val valor = linha.substring(i + 1).trim()
            if (nome.isEmpty()) continue
            if (nome.equals("User-Agent", ignoreCase = true)) { http.setUserAgent(valor); ua = valor }
            else props[nome] = valor
        }
        // Casa (2026-12-14): a server that refused Android's own name (see TipoMidia).
        if (ua == null && TipoMidia.querNavegador(url)) { ua = TipoMidia.NAVEGADOR; http.setUserAgent(ua) }
        http.setDefaultRequestProperties(props)
        val limited = !preparando && limitedNext
        // Check only once per player. HLS segments share the same connection gate.
        val checked = java.util.concurrent.atomic.AtomicBoolean()
        val serialHttp: DataSource.Factory = if (limited) LimitedDataSource.Factory(http, { r.carga.cancelada }) {
            if (checked.compareAndSet(false, true)) nativeLimitedStatus() else 0
        } else http
        val adaptativo = TipoMidia.adaptativo(url)   // Casa (2026-12-15): a TS learned from its bytes stays progressive
        // Cache off or not applicable for a VOD: whatever was kept is stale.
        if (pedidoCache <= 0 || limited) { r.cacheEstado = CacheSessao.DESLIGADO; if (titulo.isNotEmpty()) CacheMidia.descartar("setting off") }
        else if (adaptativo || !ParaleloDataSource.serve(Uri.parse(url))) {
            r.cacheEstado = CacheSessao.NAO_SE_APLICA
            if (titulo.isNotEmpty()) CacheMidia.descartar("not progressive")
        } else {
            val aoFalhar: (Boolean) -> Unit = { semEspaco ->
                principal.post {
                    r.cacheEstado = if (semEspaco) CacheSessao.DISCO_CHEIO else CacheSessao.FALHOU
                    if (r.adotado && recursosAtuais === r && cacheEstado == CacheSessao.ATIVO) {
                        cacheEstado = r.cacheEstado
                        Log.w(TAG, "seek cache off for this session (${if (semEspaco) "ENOSPC" else "write error"})")
                        relatarCache(sessao)
                    }
                }
            }
            // WARM RESUME: the same title and source reuse the downloaded part.
            val guardado = if (titulo.isNotEmpty()) CacheMidia.pegar(titulo, url.substringBefore('#'), pedidoCache, aoFalhar) else null
            val (c, estado) = if (guardado != null) guardado to CacheSessao.ATIVO
                              else CacheMidia.criar(act.cacheDir, pedidoCache, aoFalhar)
            r.cache = c; r.cacheEstado = estado
        }
        r.rede = { token ->
            val rede: DataSource.Factory = if (limited) serialHttp
                else ParaleloDataSource.Factory(ua, props, http, medidor, token, adaptativo, r.usaReserva())
            r.cache?.fabrica(rede) ?: rede
        }
        val origemPreparo = r.cache?.fabrica(serialHttp) ?: serialHttp
        val token = if (preparando) 0L else medidor.sessao(geracao).also { medidorToken = it }
        r.origem = OrigemPlayer(if (preparando) origemPreparo else r.rede(token), r.carga)
        // Casa (2026-12-12): a channel's clock can jump halfway (see TempoContinuo.kt).
        r.fabricaMidia = (if (TempoContinuoFactory.serve(Uri.parse(url))) DefaultMediaSourceFactory(act, TempoContinuoFactory())
                          else DefaultMediaSourceFactory(act, (r.ass ?: AssLegenda().also { r.ass = it }).extratores()))
            // Casa (2026-12-18): only the VOD branch gets libass; the live TS channels above never carry ASS.
            // ParaleloDataSource makes the three transport attempts;
            // do not stack another invisible round of the Loader before the
            // core's 3/10/25 s reconnection state machine.
            .setLoadErrorHandlingPolicy(PoliticaErroParalelo(ArquivoDataSource.serve(Uri.parse(url))))
            .setDataSourceFactory((if (limited) DefaultDataSource.Factory(act, r.origem) else LivePlaylistDataSource.Factory(
                DefaultDataSource.Factory(act, r.origem),
                DefaultHttpDataSource.Factory().setAllowCrossProtocolRedirects(true)
                    .setConnectTimeoutMs(2000).setReadTimeoutMs(2000)
                    .setUserAgent(ua).setDefaultRequestProperties(props.filterKeys {
                        !it.equals("If-None-Match", true) && !it.equals("If-Modified-Since", true)
                    }),
                report = { Log.i(TAG, it) },
                liveTsUri = Uri.parse(url).takeIf { LivePlaylistDataSource.isLiveTs(it) },
            )).let { f -> Uri.parse(url).let { if (ArquivoDataSource.serve(it)) ArquivoDataSource.Factory(f, it) else f } })
    }

    private fun construirPlayer(act: Activity, r: RecursosPlayer) {
        val builder = ExoPlayer.Builder(act, r.renderizadores).setLoadControl(r.carga).setMediaSourceFactory(r.fabricaMidia)
            // Renderer teardown runs on Media3's playback thread. Bound UI waits.
            .setReleaseTimeoutMs(200)
            .setDetachSurfaceTimeoutMs(200)
        val seletor = if (r.idiomaAudio.isNotEmpty()) SeletorAudioPreparo(act, r.idiomaAudio)
                      else DefaultTrackSelector(act)
        // Casa (2026-12-18): GitHub #14. When the audio capabilities come back (HDMI settled after a mode change,
        // see AudioSyncSink.talvezReler) the tracks are chosen again, so DTS/AC-3 go back to passthrough instead
        // of staying decoded by FFmpeg for the rest of the file. Media3 leaves this off by default.
        seletor.parameters = seletor.parameters.buildUpon()
            .setTunnelingEnabled(nativeTunneling())
            .setAllowInvalidateSelectionsOnRendererCapabilitiesChange(true).build()
        builder.setTrackSelector(seletor)
        r.fioPreparo?.let { builder.setPlaybackLooper(it.looper) }
        r.bandaPreparo?.let { builder.setBandwidthMeter(it) }
        r.p = builder.build()
        if (liberacoesEmCurso.get() > 0) {
            try { r.p.audioSessionId = androidx.media3.common.util.Util.generateAudioSessionIdV21(act) }
            catch (e: Exception) { Log.w(TAG, "sessao de audio nova: $e") }
        }
        // No audio focus: the volume of the soundbar/HDMI must not pause (#581).
        r.p.setAudioAttributes(AudioAttributes.Builder().setUsage(C.USAGE_MEDIA)
            .setContentType(C.AUDIO_CONTENT_TYPE_MOVIE).build(), false)
        r.p.trackSelectionParameters = r.p.trackSelectionParameters.buildUpon()
            .setTrackTypeDisabled(C.TRACK_TYPE_TEXT, true).build()
    }

    private fun abrirMain(url: String, cabecalhos: String, reabrindo: Boolean,
                          inicioMs: Int, geracao: Int, pedido: Int, fracao: Int = 0, esperaInicio: Long = -1L,
                          preparada: Preparo? = null) {
        if (pedido != pedidos.get()) {
            preparada?.recursos?.let { soltarRecursosPreparo(it) }
            return
        }
        val act = activity
        if (act == null) {
            preparada?.recursos?.let { soltarRecursosPreparo(it) }
            confirmarRetomada(geracao, false)
            return
        }
        val espera = if (esperaInicio < 0) SystemClock.elapsedRealtime() else esperaInicio
        // Casa (2026-12-15): a player kept by zapSegurar for this channel (see zapArmado).
        // Casa (2026-12-15): seen on the Mi Box: the C side calls parar() and abrir() in the same frame, so parar's post
        // finds a newer request and does nothing; the player is still the old channel's here, and is kept now.
        if (esperaInicio < 0 && zapP == null && zapArmado && player != null) zapSegurar()
        val zapRecursos = if (esperaInicio < 0) zapAdotar(preparada) else null
        val zap = zapRecursos != null
        zapArmado = false
        if (esperaInicio < 0) {
            if (!zap) liberar()
            // The C side sends gain/pause after opening; the wait must not erase them.
            ganhoPct = 100
            if (!reabrindo) pausaPedida = false
        }
        // MStar/Amlogic: the old overlay and decoder must go away before the new one.
        // Polling on the Handler keeps Back/stop working while the release runs in the background.
        if (!zap && (limitedNext || limitedSession || preparada?.proximo == true || (semRecriar && preparada == null))) {
            val ms = SystemClock.elapsedRealtime() - espera
            if (liberacoesEmCurso.get() > 0 && (limitedNext || limitedSession || ms < 3000)) {
                principal.postDelayed({
                    abrirMain(url, cabecalhos, reabrindo, inicioMs, geracao, pedido, fracao, espera, preparada)
                }, 25)
                return
            }
            Log.i(TAG, "[player] esperou o release anterior $ms ms (pendentes=${liberacoesEmCurso.get()})")
        }
        limitedSession = limitedNext
        novaSuperficie(act)
        mostrarQuadro(url, tituloPedido)
        pedidoAtivo = pedido
        hdrRecriadoPara = ""; quadroVisto = false
        recriando = false; recriaAgendada = false; recuperouSuperficie = false; estavelEmitido = false
        principal.removeCallbacks(recriar)
        principal.removeCallbacks(estavelRun)
        val minha = sessao
        urlAtual = url
        cabAtual = cabecalhos
        // Casa (2026-12-14): by the session on screen, never by the next episode being prepared.
        CookiesVideo.ligado = cabecalhos.split('\n').none { it.substringBefore(':').trim().equals("Cookie", true) }
        java.net.CookieHandler.setDefault(CookiesVideo)
        inicioAtualMs = inicioMs
        geracaoNative = geracao
        fracaoAtual = if (inicioMs > 0) 0 else fracao
        fracaoPendente = 0
        retomarNoQuadroChave = preparada == null && !reabrindo && !trailerPedido && (inicioMs > 0 || fracao > 0) &&
            ParaleloDataSource.serve(android.net.Uri.parse(url))
        abriuEm = SystemClock.elapsedRealtime()
        if (!reabrindo) { retentou = false; perguntou = false }
        var criadaAgora: RecursosPlayer? = null   // Casa (2026-12-18): B16, see the catch below
        try {
            ParaleloDataSource.Estat.zerar()
            quadrosPerdidos = 0L; statsTiques = 0; contadoresSeg = 0; contAnt = LongArray(4)
            val titulo = tituloPedido
            tituloAberto = ""
            tituloQuadro = titulo
            if (titulo.isNotEmpty()) { pipGer.incrementAndGet(); pipToken = 0 }
            val r = preparada?.recursos
                ?: zapRecursos?.also { montarFontes(act, url, cabecalhos, it, 0, false, geracao, "") }
                ?: criarPlayer(act, url, cabecalhos, bufferPreset, cacheMbPedido, false, geracao, titulo = titulo).also { criadaAgora = it }
            if (zap) Log.i(TAG, "[zap] same player, new source")
            if (preparada != null) {
                medidorToken = medidor.sessao(geracao)
                r.promover(medidorToken)
                if (!r.construido()) construirPlayer(act, r)
            }
            val p = r.p
            retidaUi = false
            // Casa (2026-12-15): a mode kept at 50 Hz by the last channel goes back first when this open does
            // not ask its own (trailer, "only if seamless"): otherwise the interface vote below stays at 50.
            if (trailerPedido || !nativeTaxaFilme()) soltarTaxaDoFilme()
            taxaDaInterface(trailerPedido)
            // Casa (2026-12-14): with "always" the vote is ours (pedirTaxaDoFilme); Media3's own would overwrite it.
            taxaFilmeSempre = !trailerPedido && nativeTaxaFilme()
            // Casa (2026-12-15): live channels at 25/50 fps get 50 Hz (see canal50).
            canalAberto = !trailerPedido && canalPedido
            val afr = if (canalAberto) afrDoSistema() else -1
            // Casa (2026-12-15): off again the same day. Every mode change blanks the HDMI picture for 1-2 s, on the
            // way in and on the way back to the Home, and the owner found it looks like a bug. The app no longer
            // switches on its own: the firmware decides as before. Whoever wants 50 Hz on live channels sets
            // "Frame rate: always", where canal5 in pedirTaxaDoFilme already asks 50 Hz for 25/50 fps channels.
            canal50 = false
            if (canalAberto) logTaxa("[quadro] diretta aberta: sempre=$taxaFilmeSempre afr do sistema=$afr 50Hz nosso=${taxaFilmeSempre || canal50}")
            cancelarEsperaModo(false); modoTentado = false
            medirTaxa = false; medidaPedida = false; taxaMedidaFps = -1f
            medirInfo = false; infoN = 0; fpsInfo = -1f; formatoFps = -1f
            if (!taxaNossa()) soltarTaxaDoFilme()
            p.setVideoChangeFrameRateStrategy(if (trailerPedido || taxaNossa()) C.VIDEO_CHANGE_FRAME_RATE_STRATEGY_OFF
                                              else C.VIDEO_CHANGE_FRAME_RATE_STRATEGY_ONLY_IF_SEAMLESS)
            recursosAtuais = r
            player = p
            processador = r.proc
            r.proc.noite = noitePedida
            r.tap.ligado = tap.ligado
            tap = r.tap
            cacheMidia = r.cache; cacheEstado = r.cacheEstado
            if (r.cache != null) { tituloAberto = titulo; chaveAberta = url.substringBefore('#') }
            bufferAlvoMs = r.alvoMs; bufferMinMs = r.carga.minMs; bufferBytes = r.carga.bytes
            if (preparada != null) {
                decoderDv = preparada.decoderDv
                p.setAudioAttributes(AudioAttributes.Builder().setUsage(C.USAGE_MEDIA)
                    .setContentType(C.AUDIO_CONTENT_TYPE_MOVIE).build(), false)
                try { nativeAudioEstado(r.audioFormato) } catch (_: UnsatisfiedLinkError) {}
            }
            aplicarGanho()
            if (zap) p.volume = 0f   // Casa (2026-12-15): the old channel stays muted until the new source is queued
            relatarCache(minha)
            val ouv = ouvinte(minha); val ana = analitico(minha)
            ouvinteAtual = ouv; analiticoAtual = ana
            val meta = quadroMeta(minha); metaAtual = meta
            try { p.setVideoFrameMetadataListener(meta) } catch (_: Exception) {}
            p.addListener(ouv)
            p.addAnalyticsListener(ana)

            val sv = superficie
            if (sv != null) {
                sv.visibility = View.VISIBLE
                // A kept player is already on this surface, with its callback.
                if (!zap) { p.setVideoSurfaceView(sv); sv.holder.addCallback(depoisDoMedia3) }
                if (sv.holder.surface.isValid) segurarTaxa(sv.holder)
            }
            temJanela = false
            aplicarEncaixe()

            if (preparada == null) {
                val mediaItem = itemMidia(url)
                var inicioAceito = false
                // Casa (2026-12-15): a kept player's own factory was made for the old channel's URL (headers, token):
                // with zap every path takes the source from montarFontes' factory, start position included.
                if (inicioMs > 0) {
                    try {
                        // Set position before prepare; no redundant initial Range.
                        if (zap) p.setMediaSource(r.fabricaMidia.createMediaSource(mediaItem), inicioMs.toLong())
                        else p.setMediaItem(mediaItem, inicioMs.toLong())
                        inicioAceito = true
                    } catch (e: Exception) {
                        Log.w(TAG, "posicao inicial recusada; usando retomada normal: $e")
                        if (zap) p.setMediaSource(r.fabricaMidia.createMediaSource(mediaItem)) else p.setMediaItem(mediaItem)
                    }
                } else if (zap) {
                    p.setMediaSource(r.fabricaMidia.createMediaSource(mediaItem))
                } else p.setMediaItem(mediaItem)
                // Casa (2026-12-15): after the source is in Media3's queue (no tail of the old channel's audio), on every path.
                if (zap) aplicarGanho()
                if (inicioMs <= 0 && fracaoAtual > 0) fracaoPendente = fracaoAtual
                else confirmarRetomada(geracao, inicioAceito)
                p.playWhenReady = querTocar()
                // false -> false does not generate a callback when the pause arrived without a player.
                if (pausaPedida) ev(EV_PAUSADO)
                p.prepare()
            } else if (preparada.proximo) {
                // The next-episode source owns the warmed sample queues. Its
                // new player prepares that existing source at the exact same
                // period position, after the previous decoder has been released.
                fracaoPendente = preparada.fracaoPendente
                p.setMediaSource(r.fontePrecarregada!!, preparada.posicaoFonteMs)
                if (fracaoPendente <= 0) confirmarRetomada(geracao, inicioMs > 0 || preparada.inicioAceito)
                p.playWhenReady = !esperaModo   // Casa (2026-12-14): held while the TV changes mode
                p.prepare()
                Log.i(TAG, "[preparo] proximo adotado token=${preparada.token} pos=${preparada.posicaoFonteMs}")
            } else {
                // Transfer timeline/resume state before publishing READY. No new
                // media item, prepare or initial request on this adoption path.
                fracaoPendente = preparada.fracaoPendente
                if (fracaoPendente > 0) aplicarFracao(p)
                else confirmarRetomada(geracao, preparada.inicioAceito)
                ouv.onTracksChanged(p.currentTracks)
                ouv.onVideoSizeChanged(p.videoSize)
                ouv.onPlaybackStateChanged(p.playbackState)
                p.playWhenReady = !esperaModo   // Casa (2026-12-14): held while the TV changes mode
                Log.i(TAG, "[preparo] adotado token=${preparada.token} estado=${p.playbackState}")
            }
            principal.postDelayed(tique(minha), TIQUE_MS)
        } catch (e: Exception) {
            preparada?.recursos?.let { if (recursosAtuais !== it) soltarRecursosPreparo(it) }
            // Casa (2026-12-18): B16. A player built here that failed before becoming the current one would keep its
            // native read-ahead slots (about 150 MB) until the app closes.
            criadaAgora?.let { if (recursosAtuais !== it) it.soltarReserva() }
            // Casa (2026-12-15): an adopted player that failed before becoming the current one would keep playing muted.
            if (zapRecursos != null && recursosAtuais !== zapRecursos) { zapP = zapRecursos.p; zapRec = zapRecursos; zapSoltar() }
            confirmarRetomada(geracao, false)
            Log.w(TAG, "abrir: $e")
            ev(EV_ERRO, -1, 0)
        }
    }

    // Raises the session and releases everything; any pending callback of the old player
    // dies at the number check.
    private fun liberar(manter: Boolean = false) {
        // Casa (2026-12-15): manter = zapSegurar keeps the player, its surface and audio tap for the next channel.
        if (!manter) zapSoltar()
        retidaUi = false
        cancelarEsperaModo(false)
        // A reopening (next episode, recovery) comes right after: only a real exit gives the rate back.
        principal.removeCallbacks(voltarTaxa); principal.postDelayed(voltarTaxa, 1200L)
        recuperacaoLive?.cancel()
        recuperacaoLive = null
        sessao++
        medidor.encerrar()
        val recursos = recursosAtuais
        // Casa (2026-12-18): B16. The session's native slots go now: a download thread that outlives the player finds
        // its slot taken back and stops (ReservaNativa checks every access under its lock).
        recursos?.soltarReserva()
        if (!manter) {
            recursos?.adotado = false
            recursos?.carga?.cancelada = true
            recursos?.liberado = true
        }
        recursosAtuais = null
        val p = player
        player = null
        pronto = false
        duracaoEnviada = -1
        if (!manter) { videoW = 0; videoH = 0 }   // a kept player may not report the same size again
        temJanela = false
        assinatura = ""
        audios = ArrayList(); legendas = ArrayList()
        decoderDv = false
        ultHdr = ""; ultDv = -1; ultAtmos = -1
        hdrSaida = "none"; ultHdrNativo = ""
        val meta = metaAtual; metaAtual = null
        avisouSemAudio = false
        val sv = superficie
        val ouv = ouvinteAtual; val ana = analiticoAtual
        ouvinteAtual = null; analiticoAtual = null
        soltando = null
        if (p != null) {
            // Remove listeners before posting stop/release to the application looper.
            try { if (ouv != null) p.removeListener(ouv) } catch (e: Exception) { }
            try { if (ana != null) p.removeAnalyticsListener(ana) } catch (e: Exception) { }
            try { if (meta != null) p.clearVideoFrameMetadataListener(meta) } catch (e: Exception) { }
            if (!manter) {
                // Hides without destroying the surface (destroying it wakes the Media3 callback).
                try { sv?.layoutParams = FrameLayout.LayoutParams(1, 1) } catch (e: Exception) { }
                // The old surface stays with the old player; the next opening creates another.
                superficie = null
                liberarEmFundo(p, sv) { recursos?.let { liberarFontePreparo(it) } }
            }
        }
        // F07: the session cache goes with its player (released and deleted
        // off the main thread, after the canceled loaders unwind).
        // WARM RESUME: a healthy cache of a known title is kept for the next open.
        cacheMidia?.let { if (mornoLigado && tituloAberto.isNotEmpty()) CacheMidia.guardar(it, tituloAberto, chaveAberta) else it.liberar() }
        cacheMidia = null
        tituloAberto = ""
        cacheEstado = CacheSessao.DESLIGADO
        cacheTiques = 0
        processador = null
        if (manter) return
        // After the release (the playback thread has already stopped): no decoded audio.
        tap.encerrar()
        try { nativeAudioEstado(AudioSyncTap.FMT_NENHUM) } catch (_: UnsatisfiedLinkError) {}
        superficie?.visibility = View.GONE
    }

    private fun novaSuperficie(act: Activity) {
        if (superficie != null) return
        val c = camada ?: return
        val sv = SurfaceView(act)
        sv.visibility = View.GONE
        // The video surface must never take control focus: keys reach the
        // app through the focus of the SDLSurface (SDLSurface.onKey), and focus on another
        // View leaves the process alive and the screen unresponsive (#318).
        sv.isFocusable = false
        sv.isFocusableInTouchMode = false
        sv.holder.addCallback(antesDoMedia3)
        observarJanela(sv)
        c.addView(sv, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT))
        superficie = sv
    }

    // HOW LONG MEDIA3 HELD THE MAIN THREAD when losing the surface (recreating it,
    // or the system when hiding the app: the TV settings key, Home). Its callback
    // enters the list between these two (setVideoSurfaceView, in abrirMain).
    private var destruirIni = 0L
    private val antesDoMedia3 = object : SurfaceHolder.Callback {
        override fun surfaceCreated(h: SurfaceHolder) {
            superficie?.let { if (h === it.holder) recuperarJanela(it) }
            Log.i(TAG, "[dvtrace] created sessao=$sessao holder=${System.identityHashCode(h)} atual=${h === superficie?.holder} hdr=$ultHdr frame=${h.surfaceFrame}")
        }
        override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, a: Int) {
            superficie?.let { if (h === it.holder) recuperarJanela(it) }
            Log.i(TAG, "[dvtrace] changed sessao=$sessao holder=${System.identityHashCode(h)} atual=${h === superficie?.holder} tamanho=${w}x$a formato=$f hdr=$ultHdr")
        }
        override fun surfaceDestroyed(h: SurfaceHolder) {
            superficie?.let { if (h === it.holder) recuperarJanela(it) }
            destruirIni = SystemClock.elapsedRealtime()
            Log.i(TAG, "[dvtrace] destroyed sessao=$sessao holder=${System.identityHashCode(h)} atual=${h === superficie?.holder} hdr=$ultHdr")
        }
    }
    private val depoisDoMedia3 = object : SurfaceHolder.Callback {
        override fun surfaceCreated(h: SurfaceHolder) { segurarTaxa(h) }   // Casa (2026-12-14): the film's mode belongs to the window now, a new Surface keeps it
        override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, a: Int) {}
        override fun surfaceDestroyed(h: SurfaceHolder) {
            Log.i(TAG, "[player] superficie destruida: Media3 segurou o fio principal por ${SystemClock.elapsedRealtime() - destruirIni} ms")
        }
    }

    // Media3 requires both calls on its application looper. Heavy renderer
    // teardown stays on its playback thread; release waits at most 200 ms.
    private fun liberarEmFundo(p: ExoPlayer, sv: SurfaceView?, depois: () -> Unit = {}) {
        liberacoesEmCurso.incrementAndGet()
        val corpo = Runnable {
            val ini = SystemClock.elapsedRealtime()
            // Casa (2026-12-18): the counter goes down in finally. An Error (OutOfMemoryError on a 2 GB box) skipped
            // the decrement, and with limitedNext/limitedSession abrirMain then waited for this release forever.
            try {
                try { p.stop() } catch (e: Exception) { Log.w(TAG, "stop: $e") }
                try { p.release() } catch (e: Exception) { Log.w(TAG, "release: $e") }
                try { depois() } catch (e: Exception) { Log.w(TAG, "release preload source: $e") }
                val ms = SystemClock.elapsedRealtime() - ini
                if (ms > 5000) Log.w(TAG, "[player] release anterior levou $ms ms (>5 s: HAL de audio preso?)")
                else Log.i(TAG, "[player] release anterior levou $ms ms")
            } finally {
                liberacoesEmCurso.decrementAndGet()
            }
            principal.post {
                if (sv != null && sv !== superficie) (sv.parent as? FrameLayout)?.removeView(sv)
            }
        }
        Handler(p.applicationLooper).post(corpo)
    }

    // 250 ms tick: the position the C side reads without waiting for anyone.
    private fun tique(minha: Int): Runnable = object : Runnable {
        override fun run() {
            if (!atual(minha)) return
            val p = player ?: return
            // Keep the signed live-window clock for stall detection. Only the
            // native UI position is clamped; a moving negative position is valid.
            try { nativePos(p.currentPosition, p.bufferedPosition, p.isCurrentMediaItemLive,
                recursosAtuais?.carga?.allocator?.totalBytesAllocated ?: -1, geracaoNative)
            } catch (e: UnsatisfiedLinkError) { }
            if (++statsTiques >= 4) { statsTiques = 0; relatarStats(p) }
            if (cacheMidia != null && cacheEstado == CacheSessao.ATIVO && ++cacheTiques >= CACHE_RELATO_TIQUES) {
                cacheTiques = 0
                relatarCache(minha)
            }
            principal.postDelayed(this, TIQUE_MS)
        }
    }

    // Casa (2026-12-17): one line a minute; values are for the last minute (difference from the previous line),
    // plus the worst run of consecutive drops and the mean release offset (how early frames are queued).
    private fun relatarContadores(p: ExoPlayer, c: androidx.media3.exoplayer.DecoderCounters) {
        val agora = longArrayOf(c.renderedOutputBufferCount.toLong(), c.droppedBufferCount.toLong(),
            c.skippedOutputBufferCount.toLong(), c.droppedToKeyframeCount.toLong())
        val d = LongArray(4) { (agora[it] - contAnt[it]).coerceAtLeast(0L) }  // Casa (2026-12-17): Media3 recreates DecoderCounters with the renderer
        contAnt = agora
        val offset = if (c.videoFrameProcessingOffsetCount > 0)
            c.totalVideoFrameProcessingOffsetUs / c.videoFrameProcessingOffsetCount / 1000 else -1L
        val hz = activity?.windowManager?.defaultDisplay?.refreshRate ?: -1f
        logTaxa("[quadro] minuto: mostrados=${d[0]} perdidos=${d[1]} saltados=${d[2]} ate-chave=${d[3]} " +
            "pior-sequencia=${c.maxConsecutiveDroppedBufferCount} offset-medio=${offset}ms " +
            "fps=${if (fpsOk(fpsInfo)) fpsInfo else formatoFps} tela=${hz}Hz pos=${p.currentPosition / 1000}s" +
            " deriva-audio=${AudioSyncSink.derivaMs}ms saltos=${AudioSyncSink.saltos}")   // Casa (2026-12-17): B14
    }

    // Once per second, from the main thread: cheap reads, nothing allocated
    // beyond the host string (which JNI copies).
    private fun relatarStats(p: ExoPlayer) {
        val e = ParaleloDataSource.Estat
        val buf = (p.bufferedPosition - p.currentPosition).coerceIn(0L, Int.MAX_VALUE.toLong()).toInt()
        var quadros = -1L
        var perdidos = -1L
        p.videoDecoderCounters?.let { c ->
            c.ensureUpdated()
            quadros = (c.renderedOutputBufferCount + c.droppedBufferCount).toLong()
            perdidos = quadrosPerdidos
            if (++contadoresSeg >= 60) { contadoresSeg = 0; relatarContadores(p, c) }
        }
        try {
            nativeStats(if (e.usado) e.bytes.get() else -1L, buf,
                bufferAlvoMs,
                if (e.usado) e.conexoes.get().coerceAtLeast(0) else -1,
                e.primeiroByteMs, perdidos, quadros, e.host,
                bufferMinMs, bufferBytes shr 20, if (p.isLoading) 1 else 0)
        } catch (t: UnsatisfiedLinkError) { }
    }

    // --- janela ---------------------------------------------------------------

    // Rectangle in 1920x1080 layout coordinates; accepts a NEGATIVE origin and
    // a size larger than the screen (zoom): the layer crops the excess.
    // `encaixa`: the core's plain window: the frame fits into the rectangle with
    // letterbox bars, like the LG plane and the Samsung LetterBox. Without it the trailer
    // in "Original" (Apple 2.4:1) came out stretched at 16:9. Crop (encaixa =
    // false) already comes with the right aspect and is applied exactly.
    private var pedX = 0; private var pedY = 0; private var pedW = 0; private var pedH = 0
    private var pedEncaixa = true

    private fun definirJanela(x: Int, y: Int, w: Int, h: Int, encaixa: Boolean) {
        if (player == null) return   // like Video.cs: the C side repeats it after videoInfo
        pedX = x; pedY = y; pedW = w; pedH = h; pedEncaixa = encaixa
        temJanela = true
        calcularJanela()
        Log.i(TAG, "[dvtrace] janela sessao=$sessao holder=${System.identityHashCode(superficie?.holder)} pedido=$x,$y ${w}x$h encaixa=$encaixa calculada=$jx,$jy ${jw}x$jh hdr=$ultHdr semRecriar=$semRecriar")
    }

    private fun calcularJanela() {
        if (pedEncaixa && videoW > 0 && videoH > 0 && pedW > 0 && pedH > 0) {
            val esc = minOf(pedW.toFloat() / videoW, pedH.toFloat() / videoH)
            jw = (videoW * esc + 0.5f).toInt()
            jh = (videoH * esc + 0.5f).toInt()
            jx = pedX + (pedW - jw) / 2
            jy = pedY + (pedH - jh) / 2
        } else {
            jx = pedX; jy = pedY; jw = pedW; jh = pedH
        }
        aplicarJanela()
    }

    private fun larguraLogica(): Float {
        val c = camada
        return if (interfaceMobile && c != null && c.width > 0 && c.height > 0)
            TELA_H.toFloat() * c.width / minOf(c.width, c.height) else TELA_W.toFloat()
    }

    private fun alturaLogica(): Float {
        val c = camada
        return if (interfaceMobile && c != null && c.width > 0 && c.height > 0)
            TELA_H.toFloat() * c.height / minOf(c.width, c.height) else TELA_H.toFloat()
    }

    private fun reaplicarJanela() {
        if (!temJanela) aplicarEncaixe() else aplicarJanela()
    }

    // No window requested yet: the whole frame fitted (letterbox) to the screen.
    private fun aplicarEncaixe() {
        if (temJanela) return
        val largura = larguraLogica()
        val altura = alturaLogica()
        if (videoW > 0 && videoH > 0) {
            val esc = minOf(largura / videoW, altura / videoH)
            jw = (videoW * esc + 0.5f).toInt()
            jh = (videoH * esc + 0.5f).toInt()
            jx = ((largura - jw) / 2).toInt()
            jy = ((altura - jh) / 2).toInt()
        } else {
            jx = 0; jy = 0; jw = Math.round(largura); jh = Math.round(altura)
        }
        aplicarJanela()
    }

    private fun aplicarJanela() {
        val c = camada ?: return
        val sv = superficie ?: return
        var cw = c.width
        var ch = c.height
        if (cw < 1 || ch < 1) {
            val m = c.resources.displayMetrics
            cw = m.widthPixels; ch = m.heightPixels
        }
        val ex = cw.toFloat() / larguraLogica()
        val ey = ch.toFloat() / alturaLogica()
        // The EDGES round and the size comes from the difference: full screen comes out
        // exactly at 0,0,cw,ch, with no gap.
        val x0 = Math.round(jx * ex)
        val y0 = Math.round(jy * ey)
        val x1 = Math.round((jx + jw) * ex)
        val y1 = Math.round((jy + jh) * ey)
        val largura = maxOf(1, x1 - x0)
        val altura = maxOf(1, y1 - y0)
        val gravidade = Gravity.TOP or Gravity.START
        val antes = sv.layoutParams as? FrameLayout.LayoutParams
        // Inspect the current SurfaceView, not a cached rectangle: resize or
        // replacing the surface must still apply its actual layout. Avoid both
        // allocation and requestLayout when repeated requests change nothing.
        if (antes != null && antes.width == largura && antes.height == altura &&
            antes.leftMargin == x0 && antes.topMargin == y0 &&
            antes.rightMargin == 0 && antes.bottomMargin == 0 && antes.gravity == gravidade) return
        val lp = FrameLayout.LayoutParams(largura, altura)
        lp.gravity = gravidade
        lp.leftMargin = x0
        lp.topMargin = y0
        sv.layoutParams = lp
        // Casa (2026-12-15): the zap's still picture follows the window the C side moves (OK on a guide preview still
        // loading grows it to full screen): left at the preview's rectangle it stayed as a small box in the middle.
        // Not on aplicarEncaixe's own full-screen default (temJanela false), which the C side replaces at once.
        val zv = quadroView
        if (temJanela && zapBitmap != null && zv != null && zv.parent === c) zv.layoutParams = zapLayout(sv, c)
        // THE TCL LOCKS THE GEOMETRY OF THE VIDEO PLANE: it applies the first size and
        // position of the surface and ignores the later changes (the owner: "it comes in
        // cropped and never gets out; it comes in stretched and stays stretched"). Recreating the
        // Surface (GONE -> VISIBLE) makes the compositor build a new layer with the
        // new geometry; ExoPlayer swaps the decoder output without reloading.
        //
        // ONLY IN SDR UNTIL THE SURFACE IS STABLE. In HDR/DV each recreation
        // here forced Media3 to release the decoder output and C2MtkVdecTv to
        // reconnect the DispLink: the saved aspect applied after the first frame,
        // and each manual mode change changed the size and recreated (~12 times
        // in 30 s; TCL 2160p DV, 11/10), with the main thread stuck in glClear
        // ("renderer released in 7057 ms", worst frame 6612.7 ms). Before it is
        // stable, recreation stays only on MODE TRANSITIONS (hdrNaSuperficie);
        // AFTER it, one recreation per change with the long wait, otherwise
        // the TCL plane stays stuck on the opening geometry and the Crop ->
        // Fit switch does not show up (review 14/10). Native DV skips the recreation of the
        // OPENING (see recriarSuperficie); once stable, the mode switch is a request from the
        // owner and the veto does not apply: the TCL plane only follows the new geometry
        // when the layer is born again.
        if (ultHdr.isEmpty() || ultHdr == "none") recriarSuperficie(RECRIA_ESPERA_MS)
        else if (estavelEmitido) recriarSuperficie(RECRIA_ESPERA_HDR_MS)
    }

    // Recreating the Surface costs a black frame and, in bursts (tight aspect several
    // times), it stalled: the changes MERGE into a single one, RECRIA_ESPERA_MS after the
    // last. The same recreation turns on the TCL's HDR (see onRenderedFirstFrame).
    private const val RECRIA_ESPERA_MS = 350L
    // HDR/DV: recreating is expensive (DispLink reconnects), only after the surface stops.
    private const val RECRIA_ESPERA_HDR_MS = 600L
    private var recriando = false
    private var recriaAgendada = false
    private var recuperouSuperficie = false
    private var superficiePos = 0L
    private var quadroVisto = false
    // RELEASE THE OUTPUT WITHOUT WAITING (2.0.3). Destroying the Surface while the decoder
    // is still attached to it makes Media3 wait for the playback thread INSIDE the
    // surfaceDestroyed, on the main thread (setVideoOutputInternal: up to 2 s, and
    // on overflow it brings the player down with a timeout). On the owner's TCL, `recriar`
    // held the main thread for 7470 ms (logcat 08/10 00:49:48, "Slow
    // dispatch"): dead controls, and a key press in that window = ANR. The request goes as a
    // message to the playback thread and `depois` only runs, back on the main thread,
    // with the renderer already without the surface: the Media3 wait that
    // comes next finds the work done. Player released in the middle = the
    // message is discarded and `depois` does not run (the surface went with it).
    private var soltando: ExoPlayer? = null
    private fun soltarSaida(p: ExoPlayer, depois: Runnable) {
        val ini = SystemClock.elapsedRealtime()
        try {
            for (i in 0 until p.rendererCount) {
                if (p.getRendererType(i) != C.TRACK_TYPE_VIDEO) continue
                p.createMessage(p.getRenderer(i)).setType(Renderer.MSG_SET_VIDEO_OUTPUT).setPayload(null).send()
            }
            p.createMessage { _, _ ->
                Log.i(TAG, "[player] superficie: renderer soltou em ${SystemClock.elapsedRealtime() - ini} ms")
                principal.post(depois)
            }.send()
        } catch (e: Exception) {
            Log.w(TAG, "soltarSaida: $e")
            soltando = null
            recriando = false
            avaliarEstavel()
        }
    }
    private val recriar = Runnable {
        recriaAgendada = false
        // The request is born before the decoder exists (source opening): if it
        // became native DV while the recreation was waiting, giving up now is
        // cheaper than turning off the decoder output and reconnecting the TCL DispLink
        // (15 s in the owner's log). The surface-stable event proceeds normally.
        // Once stable, the request is the owner changing the aspect: it recreates
        // even in DV, which is the only gesture that changes the plane's geometry.
        if (decoderDv && !estavelEmitido) { avaliarEstavel(); return@Runnable }
        val p = player
        val sv = superficie
        Log.i(TAG, "[dvtrace] recriar player=${System.identityHashCode(p)} holder=${System.identityHashCode(sv?.holder)} soltando=${soltando === p} vis=${sv?.visibility} valida=${sv?.holder?.surface?.isValid}")
        if (p != null && sv != null && soltando !== p && sv.visibility == View.VISIBLE && sv.holder.surface?.isValid == true) {
            soltando = p
            recriando = true
            recuperouSuperficie = false
            superficiePos = p.currentPosition
            soltarSaida(p) {
                if (player !== p || superficie !== sv) return@soltarSaida
                val ini = SystemClock.elapsedRealtime()
                sv.visibility = View.GONE
                Log.i(TAG, "[player] superficie: destruir levou ${SystemClock.elapsedRealtime() - ini} ms no fio principal")
                principal.post {
                    if (player !== p || superficie !== sv) return@post
                    sv.visibility = View.VISIBLE
                    // Clear the association after attach events queued during destruction.
                    principal.post {
                        if (player === p && superficie === sv) {
                            soltando = null
                            recriando = false
                            avaliarEstavel()
                        }
                    }
                    Log.i(TAG, "[dvtrace] visible player=${System.identityHashCode(p)} holder=${System.identityHashCode(sv.holder)} atual=${player === p && superficie === sv}")
                    (activity as? NuvioActivity)?.devolverFoco()
                }
            }
        }
    }
    // Families that do not recreate the surface on HDR (RecriaHdr.kt): MStar and
    // Amlogic. The recreation exists because of the TCL; on them it only costs.
    private val semRecriar: Boolean by lazy {
        try {
            val nomes = android.media.MediaCodecList(android.media.MediaCodecList.REGULAR_CODECS).codecInfos
                .filter { !it.isEncoder }.map { it.name }
            val f = RecriaHdr.dispensa(nomes)
            Log.i(TAG, "[player] recriar superficie no HDR: ${f?.let { "nao ($it)" } ?: "sim"}")
            f != null
        } catch (e: Throwable) { false }
    }
    private fun recriarSuperficie(atrasoMs: Long) {
        Log.i(TAG, "[dvtrace] pedido sessao=$sessao holder=${System.identityHashCode(superficie?.holder)} atrasoMs=$atrasoMs hdr=$ultHdr quadro=$quadroVisto semRecriar=$semRecriar soltando=${soltando != null}")
        // Native DV only skips the recreation of the OPENING (the one born before
        // the surface stabilizes): once stable, the aspect switch is the gesture the owner
        // made by hand to turn Dolby on; vetoing it here left
        // the plane stuck on the opening geometry and no mode changed (TCL,
        // 14/10). The HDR veto alone already covers the transition (hdrNaSuperficie).
        if (semRecriar || (decoderDv && !estavelEmitido)) return
        principal.removeCallbacks(estavelRun)
        principal.removeCallbacks(recriar)
        recriaAgendada = true
        principal.postDelayed(recriar, atrasoMs)
    }
    // The TCL only turns on the panel's HDR mode when the Surface is born with the decoder
    // already in HDR: at opening it was born earlier (SDR) and HDR only showed up after
    // switching the aspect (owner, 30/09). One recreation on the first HDR frame.
    // Native DV already configures the panel. Destruction forces TCL DispLink
    // to reconnect (15 s in the captured log). Other HDR gets one recreation.
    private var hdrRecriadoPara = ""
    private var estavelEmitido = false
    private val estavelRun = Runnable {
        if (player != null && quadroVisto && !estavelEmitido) {
            estavelEmitido = true
            Log.i(TAG, "[aspect] superficie estavel (hdr=$ultHdr) sessao=$sessao soltando=${soltando != null} holder=${System.identityHashCode(superficie?.holder)}")
            ev(EV_SUPERFICIE_ESTAVEL)
        }
    }
    private fun avaliarEstavel() {
        if (!quadroVisto || estavelEmitido) return
        principal.removeCallbacks(estavelRun)
        if (recriando || recriaAgendada) return
        principal.postDelayed(estavelRun, 150L)
    }
    // Evidence for "the TV does not follow the film's fps": video fps, the modes the
    // panel offers and the active one. Owner's TCL (06/10): only 3840x2160@60 exists, so
    // there is no mode to switch to; Media3 already votes Surface.setFrameRate on its own.
    private fun logTaxaDeQuadros() {
        try {
            val fps = player?.videoFormat?.frameRate ?: -1f
            val d = activity?.windowManager?.defaultDisplay ?: return
            val modos = d.supportedModes.joinToString(",") { "${it.modeId}:${it.physicalWidth}x${it.physicalHeight}@${it.refreshRate}" }
            logTaxa("[quadro] sempre=$taxaFilmeSempre canal50=$canal50 video=${fps}fps tela=${d.mode.modeId}@${d.refreshRate} modos=[$modos]")
            val a = player?.audioFormat
            Log.i(TAG, "[audio] ${a?.sampleMimeType} ${a?.channelCount}ch ${a?.sampleRate}Hz atraso=${atrasoMs}ms")
        } catch (e: Exception) { Log.w(TAG, "logTaxaDeQuadros: $e") }
    }
    private fun hdrNaSuperficie() {
        // Native DV handles the panel transition without destroying its output.
        if (semRecriar || decoderDv) return
        if (!quadroVisto || ultHdr.isEmpty() || ultHdr == "none" || ultHdr == hdrRecriadoPara) return
        hdrRecriadoPara = ultHdr
        Log.i(TAG, "HDR ($ultHdr): recria a superficie para a TV ligar o modo HDR")
        recriarSuperficie(200)
    }

    // --- escolha de faixa ----------------------------------------------------

    private fun escolherMain(tipo: Int, idx: Int) {
        if (tipo == 2) { atrasoMs = idx; return }
        if (tipo == 3) { tap.ligado = idx != 0; return }   // F06: escuta de PCM liga/desliga
        val p = player ?: return
        try {
            val par = p.trackSelectionParameters.buildUpon()
            if (tipo == 0) {
                val (g, i) = audios.getOrNull(idx) ?: return
                relatarAudio(sessao, "escolha indice=$idx grupoIndice=$i mime=${g.getTrackFormat(i).sampleMimeType}")
                par.setOverrideForType(TrackSelectionOverride(g.mediaTrackGroup, i))
            } else if (tipo == 1) {
                if (idx < 0) {
                    par.setTrackTypeDisabled(C.TRACK_TYPE_TEXT, true).clearOverridesOfType(C.TRACK_TYPE_TEXT)
                } else {
                    val (g, i) = legendas.getOrNull(idx) ?: return
                    par.setTrackTypeDisabled(C.TRACK_TYPE_TEXT, false)
                        .setOverrideForType(TrackSelectionOverride(g.mediaTrackGroup, i))
                }
            } else return
            p.trackSelectionParameters = par.build()
        } catch (e: Exception) { Log.w(TAG, "escolher $tipo/$idx: $e") }
    }

    // --- eventos do player ----------------------------------------------------

    private fun ouvinte(minha: Int) = object : Player.Listener {
        private var liveSegmentMs = -1
        private val live = LiveWindowRecovery(
            schedule = { tarefa, atraso -> principal.postDelayed(tarefa, atraso) },
            unschedule = { tarefa -> principal.removeCallbacks(tarefa) },
            active = { atual(minha) },
            status = { prazoMs ->
                if (atual(minha)) ev(EV_LIVE_RECOVERY, prazoMs.toInt(), geracaoNative)
            },
        )
        init { recuperacaoLive = live }
        override fun onPlaybackStateChanged(state: Int) {
            if (!atual(minha)) return
            val p = player ?: return
            Log.i(TAG, "[player] onPlaybackStateChanged state=$state renderer=audio(${p.audioFormat?.sampleMimeType}),video(${p.videoFormat?.sampleMimeType}) loadMs=${SystemClock.elapsedRealtime() - abriuEm}")
            when (state) {
                Player.STATE_BUFFERING -> ev(EV_BUFFER, 0)
                Player.STATE_READY -> {
                    if (live.ready()) Log.i(TAG, "[live] janela recuperada na mesma sessao=$minha")
                    ev(EV_BUFFER, 100)
                    Log.i(TAG, "[speed] ready parameters=${p.playbackParameters.speed} pcm=${recursosAtuais?.velocidadePcm}; awaiting native clock measurement")
                    relatarAudio(minha, "pronto volume=${p.volume} playWhenReady=${p.playWhenReady} suppression=${p.playbackSuppressionReason}")
                    if (!pronto) {
                        // Before EV_PRONTO: the C side reads the ack when it sees "pronto".
                        if (fracaoPendente > 0) {
                            fracaoPendente = 0
                            Log.w(TAG, "[player] retomada: sem duracao antes do pronto; o C busca depois")
                            confirmarRetomada(geracaoNative, false)
                        }
                        pronto = true
                        duracaoEnviada = duracaoMs(p)
                        ev(EV_PRONTO, duracaoEnviada)
                        if (p.isPlaying) ev(EV_TOCANDO)
                    }
                }
                Player.STATE_ENDED -> ev(EV_FIM)
                else -> {}
            }
            medirEstado(p)
        }

        // A pause requested while the player is buffering does not go through onIsPlayingChanged
        // (it was already stopped): the C side's confirmation is sent from here.
        override fun onPlayWhenReadyChanged(playWhenReady: Boolean, reason: Int) {
            if (!atual(minha)) return
            val p = player ?: return
            relatarAudio(minha, "playWhenReady=$playWhenReady reason=$reason")
            // Casa (2026-12-14): held for the display mode switch is not a pause of the person's.
            if (!playWhenReady && !esperaModo && !p.isPlaying && p.playbackState != Player.STATE_ENDED) ev(EV_PAUSADO)
            medirEstado(p)
        }

        override fun onVolumeChanged(volume: Float) {
            relatarAudio(minha, "volume=$volume")
        }

        override fun onPlaybackSuppressionReasonChanged(playbackSuppressionReason: Int) {
            relatarAudio(minha, "suppression=$playbackSuppressionReason")
        }

        override fun onIsPlayingChanged(isPlaying: Boolean) {
            if (!atual(minha)) return
            val p = player ?: return
            if (isPlaying) { if (pronto) ev(EV_TOCANDO) }
            // Stopping playback because of buffering is not a pause (event 7 already said so).
            else if (!p.playWhenReady && !esperaModo && p.playbackState != Player.STATE_ENDED) ev(EV_PAUSADO)
        }

        override fun onTimelineChanged(timeline: Timeline, reason: Int) {
            if (!atual(minha)) return
            val p = player ?: return
            val manifest = p.currentManifest as? HlsManifest
            val segmentMs = if (p.isCurrentMediaItemLive && manifest != null)
                (manifest.mediaPlaylist.targetDurationUs / 1000L).coerceIn(0L, 60_000L).toInt() else 0
            if (segmentMs != liveSegmentMs) {
                liveSegmentMs = segmentMs
                ev(EV_LIVE_SEGMENT, segmentMs, geracaoNative)
            }
            if (!pronto) { aplicarFracao(p); return }
            val d = duracaoMs(p)
            if (d != duracaoEnviada) { duracaoEnviada = d; ev(EV_PRONTO, d) }   // so a duracao muda
        }

        override fun onPositionDiscontinuity(oldPosition: Player.PositionInfo,
                                             newPosition: Player.PositionInfo, reason: Int) {
            if (!atual(minha)) return
            val p = player ?: return
            if (!p.isCurrentMediaItemLive) return
            // Numeric timing only: never log media IDs, manifest URLs or labels.
            val linha = "[live] discontinuity sessao=$minha reason=$reason oldMs=${oldPosition.positionMs} newMs=${newPosition.positionMs} offsetMs=${p.currentLiveOffset} state=${p.playbackState} bufferedMs=${p.totalBufferedDuration}"
            Log.i(TAG, linha)
            try { nativeAudioLog(linha) } catch (_: UnsatisfiedLinkError) { }
        }

        override fun onRenderedFirstFrame() {
            if (!atual(minha)) return
            Log.i(TAG, "[player] onRenderedFirstFrame renderer=video loadMs=${SystemClock.elapsedRealtime() - abriuEm} sessao=$sessao hdr=$ultHdr holder=${System.identityHashCode(superficie?.holder)} soltando=${soltando != null}")
            if (zapEm > 0L) { Log.i(TAG, "[zap] dal tasto al primo fotogramma ${SystemClock.elapsedRealtime() - zapEm} ms"); zapEm = 0L }
            // Casa (15/12/2026): same measure labelled by transport, from open() to first frame, to compare TS with HLS.
            if (zapFormato.isNotEmpty()) {
                Log.i(TAG, "[zap] formato=$zapFormato dall'apertura al primo fotogramma ${SystemClock.elapsedRealtime() - zapAbertoEm} ms")
                zapFormato = ""
            }
            // Casa (2026-12-15): the hole stays open 300 ms more. The C side opens it for the new picture only when
            // EV_PRIMEIRO_QUADRO reaches its loop, and closing it here left 3-5 black frames on the Mi Box between
            // the first frame and that moment.
            principal.removeCallbacks(zapVeuPrazo); if (zapVeu) principal.postDelayed(zapVeuPrazo, 300L)
            // Casa (2026-12-15): a kept player (zapping) does not report an unchanged size again.
            if (videoW <= 0) player?.videoSize?.let { if (it.width > 0) onVideoSizeChanged(it) }
            esconderQuadro()
            player?.setSeekParameters(SeekParameters.EXACT)
            ev(EV_PRIMEIRO_QUADRO)
            quadroVisto = true
            logTaxaDeQuadros()
            // Casa (2026-12-14): the request is made from onTracksChanged, before the film runs. Only a file whose
            // track declared no rate (some HLS/TS) gets here untried: the decoder knows it now, and the film is
            // held on this first frame the same way, so the display still never switches under a running film.
            if (taxaNossa() && !modoTentado) pedirTaxaDoFilme(-1f, true)
            hdrNaSuperficie()
            avaliarEstavel()
        }

        override fun onVideoSizeChanged(v: VideoSize) {
            if (!atual(minha)) return
            // Anamorphic pixel enters the width: it is the aspect ratio the C side's zoom uses.
            videoW = (v.width * v.pixelWidthHeightRatio + 0.5f).toInt()
            videoH = v.height
            ev(EV_TAMANHO, videoW, videoH)
            if (temJanela) calcularJanela() else aplicarEncaixe()
        }

        override fun onTracksChanged(tracks: Tracks) {
            if (!atual(minha)) return
            if (!tracks.isEmpty) player?.let { aoQuadroChave(it) }
            for (g in tracks.groups) if (g.type == C.TRACK_TYPE_VIDEO)
                for (i in 0 until g.length) if (g.isTrackSelected(i)) {
                    val f = g.getTrackFormat(i).frameRate
                    if (fpsOk(f)) fpsInfo = f
                    else if (!fpsOk(fpsInfo) && infoN == 0) medirInfo = true
                }
            // Casa (2026-12-14): the selected video track's rate, before the first frame (see pedirTaxaDoFilme).
            if (taxaNossa() && !modoTentado && !quadroVisto)
                for (g in tracks.groups) if (g.type == C.TRACK_TYPE_VIDEO)
                    for (i in 0 until g.length) if (g.isTrackSelected(i)) pedirTaxaDoFilme(g.getTrackFormat(i).frameRate, true)
            publicarFaixas(tracks)
            for (g in tracks.groups) if (g.type == C.TRACK_TYPE_AUDIO) {
                for (i in 0 until g.length) if (g.isTrackSelected(i)) {
                    val f = g.getTrackFormat(i)
                    relatarAudio(minha, "selecionada grupoIndice=$i idioma=${f.language} mime=${f.sampleMimeType} canais=${f.channelCount} hz=${f.sampleRate}")
                }
            }
            publicarHdr(tracks)
        }

        private var temLegImagem = false

        override fun onCues(cueGroup: CueGroup) {
            if (!atual(minha)) return
            val texto = cueGroup.cues.mapNotNull { it.text?.toString()?.trim() }
                .filter { it.isNotEmpty() }.joinToString("\n")
            // Media3 does not say when a cue ends: estimated by size, and the
            // next group (including the empty one) replaces it before that.
            val dur = if (texto.isEmpty()) 0 else (800 + texto.length * 60).coerceIn(2000, 7000)
            val img = LegendaImagem.montar(cueGroup.cues)
            // "Clear" only crosses to C when a picture was up: text subtitles never pay for it.
            val enviarImg = img != null || temLegImagem
            temLegImagem = img != null
            val entregar = Runnable {
                if (atual(minha)) try {
                    nativeLegenda(texto, dur)
                    if (enviarImg) nativeLegendaImagem(img?.px, img?.w ?: 0, img?.h ?: 0,
                        img?.x ?: 0, img?.y ?: 0, img?.planoW ?: 0, img?.planoH ?: 0)
                } catch (e: UnsatisfiedLinkError) { }
            }
            if (atrasoMs > 0) principal.postDelayed(entregar, atrasoMs.toLong()) else entregar.run()
        }

        override fun onPlayerError(error: PlaybackException) {
            if (!atual(minha)) return
            val exo = error as? ExoPlaybackException
            val p = player
            val status = generateSequence(error.cause) { it.cause }
                .filterIsInstance<HttpDataSource.InvalidResponseCodeException>().firstOrNull()?.responseCode
            if (limitedSession && status in listOf(403, 458, 509)) {
                live.cancel()
                ev(EV_ERRO, status ?: 0, C.TRACK_TYPE_UNKNOWN)
                try { nativeErroTexto("HTTP $status") } catch (_: Throwable) {}
                return
            }
            val recoveryTimeout = LiveWindowRecovery.timeoutForSegment(liveSegmentMs)
            if (p != null && live.recover(p, error, SystemClock.elapsedRealtime(), recoveryTimeout) {
                    Log.w(TAG, "[live] recuperacao excedeu $recoveryTimeout ms sessao=$minha; seguindo erro normal")
                    try { nativeErroTexto("${error.errorCodeName} (${error.errorCode}): recovery timeout") } catch (_: Throwable) {}
                    ev(EV_ERRO, error.errorCode, C.TRACK_TYPE_UNKNOWN)
                }) {
                Log.i(TAG, "[live] janela/playlist invalida code=${error.errorCode}; buscando posicao ao vivo sem trocar URL sessao=$minha")
                return
            }
            live.cancel()
            val timeout = generateSequence(error.cause) { it.cause }
                .filterIsInstance<androidx.media3.exoplayer.ExoTimeoutException>().firstOrNull()
            if (p != null && RecriaHdr.timeoutRecuperavel(error.errorCode,
                    recriando, timeout?.timeoutOperation ?: -1)) {
                // Our detach timeout must never become a source-open error.
                if (!recuperouSuperficie) {
                    recuperouSuperficie = true
                    principal.post {
                        if (!atual(minha) || player !== p) return@post
                        superficie?.let { p.setVideoSurfaceView(it) }
                        p.seekTo(superficiePos)
                        p.prepare()
                    }
                }
                return
            }
            if (exo?.type == ExoPlaybackException.TYPE_SOURCE && perguntarTipo(minha, error, status)) return
            relatarErro(error, exo, p)
        }

        // Casa (2026-12-14): before giving up on a link that never showed a picture, ask it what it is
        // (TipoMidia) and reopen once. Only for the two failures that a wrong guess produces: a container
        // that is not a video file, or a refusal. If nothing new is learned the original error goes on.
        private fun perguntarTipo(minha: Int, error: PlaybackException, status: Int?): Boolean {
            val u = urlAtual
            if (perguntou || quadroVisto || limitedSession || !u.startsWith("http", true)) return false
            val formato = error.errorCode == PlaybackException.ERROR_CODE_PARSING_CONTAINER_UNSUPPORTED ||
                error.errorCode == PlaybackException.ERROR_CODE_PARSING_CONTAINER_MALFORMED
            if (!formato && status !in listOf(400, 401, 403, 406, 416, 428)) return false
            // An expired film link: the next source must not wait for a question with a known answer.
            if (!formato && TipoMidia.ficheiro(u)) return false
            perguntou = true
            val c = cabAtual
            val props = HashMap<String, String>()
            var ua: String? = null
            for (linha in c.split('\n')) {
                val i = linha.indexOf(':')
                if (i <= 0) continue
                val nome = linha.substring(0, i).trim()
                if (nome.equals("User-Agent", true)) ua = linha.substring(i + 1).trim()
                else if (nome.isNotEmpty()) props[nome] = linha.substring(i + 1).trim()
            }
            val exo = error as? ExoPlaybackException
            Thread({
                val r = try { TipoMidia.perguntar(u, ua, props) } catch (_: Exception) { null }
                principal.post {
                    if (!atual(minha)) return@post
                    if (r == null) { relatarErro(error, exo, player); return@post }
                    TipoMidia.lembrar(u, r)
                    Log.i(TAG, "[player] link reconhecido tipo=${r.mime ?: "arquivo"} navegador=${r.navegador}; reabrindo sessao=$minha")
                    abrirMain(u, c, true, inicioAtualMs, geracaoNative, pedidoAtivo, if (inicioAtualMs > 0) 0 else fracaoAtual)
                }
            }, "nv-tipo-midia").start()
            return true
        }

        private fun relatarErro(error: PlaybackException, exo: ExoPlaybackException?, p: ExoPlayer?) {
            val tipo = if (exo?.type == ExoPlaybackException.TYPE_RENDERER && p != null &&
                exo.rendererIndex in 0 until p.rendererCount) p.getRendererType(exo.rendererIndex)
                else C.TRACK_TYPE_UNKNOWN
            val renderer = when (tipo) {
                C.TRACK_TYPE_AUDIO -> "audio"
                C.TRACK_TYPE_VIDEO -> "video"
                else -> "desconhecido"
            }
            // Fatal errors can wrap the same sink/codec exception; never log raw messages.
            val causa = generateSequence(error.cause) { it.cause }.take(3)
                .joinToString(" <- ") { camposErroCausa(it) }
            val diagnostico = "${error.errorCodeName} (${error.errorCode}) renderer=$renderer erro=${camposErroCausa(error)} causa=$causa"
            Log.w(TAG, "[player] onPlayerError loadMs=${SystemClock.elapsedRealtime() - abriuEm} $diagnostico")
            try { nativeErroTexto(diagnostico) } catch (_: Throwable) {}
            // Decoder that fails in the first 5 s: the resource may be being released
            // by another app (Tizen ResourceConflict); reopens once.
            val cedo = SystemClock.elapsedRealtime() - abriuEm < RETRY_DECODER_MS
            val decoder = error.errorCode == PlaybackException.ERROR_CODE_DECODER_INIT_FAILED ||
                error.errorCode == PlaybackException.ERROR_CODE_DECODING_FAILED
            if (decoder && cedo && !retentou) {
                retentou = true
                val u = urlAtual
                val c = cabAtual
                val inicio = player?.currentPosition?.takeIf { it > 0 }?.coerceAtMost(Int.MAX_VALUE.toLong())?.toInt()
                    ?: inicioAtualMs
                val geracao = geracaoNative
                val pedido = pedidoAtivo
                val fracao = if (inicio > 0) 0 else fracaoAtual
                principal.postDelayed({ if (atual(minha)) abrirMain(u, c, true, inicio, geracao, pedido, fracao) }, 400)
                return
            }
            // Casa (2026-12-17): B13. A link that is gone (404/410, also from a parallel piece) tells the C side
            // right before the error event, so a film that was already playing asks the addon for a fresh link at
            // once instead of retrying the expired URL three times (about 50 s on 16/12, TorBox CDN). The C side
            // decides (VOD only, only after playback started); a first opening keeps its old path. Sent here and
            // not earlier so no return without EV_ERRO can leave a stale status behind.
            val sumiu = generateSequence(error.cause) { it.cause }.mapNotNull {
                (it as? HttpDataSource.InvalidResponseCodeException)?.responseCode ?: (it as? RespostaHttp)?.status
            }.firstOrNull()
            try { nativeErroHttp(if (sumiu == 404 || sumiu == 410) sumiu else 0) } catch (_: Throwable) {}
            ev(EV_ERRO, error.errorCode, tipo)
        }
    }

    private fun analitico(minha: Int) = object : AnalyticsListener {
        // Per listener/session and callback/exception type, on the main looper.
        // First occurrence immediately, then at most once every 30 seconds.
        private val errosAudio = HashMap<Pair<String, Class<*>>, Pair<Long, Long>>()
        private fun relatarErroAudio(tipo: String, erro: Exception) {
            if (!atual(minha)) return
            val chave = tipo to erro.javaClass
            val anterior = errosAudio[chave]
            val agora = SystemClock.elapsedRealtime()
            val ocorrencias = (anterior?.second ?: 0L) + 1L
            if (anterior != null && agora - anterior.first < 30_000L) {
                errosAudio[chave] = anterior.first to ocorrencias
                return
            }
            errosAudio[chave] = agora to ocorrencias
            relatarAudio(minha, "$tipo ${camposErroAudio(erro)} repeticoes=${ocorrencias - 1L}")
        }

        // Casa (2026-12-15): while a zap is waiting for its first frame, one line per finished load (playlist or
        // segment), with when it ended after the key, how long it took and its size, never the address. It splits the
        // 2-5 s wait between the server preparing the playlist and the first segment's download.
        override fun onLoadCompleted(eventTime: AnalyticsListener.EventTime,
                                     loadEventInfo: androidx.media3.exoplayer.source.LoadEventInfo,
                                     mediaLoadData: androidx.media3.exoplayer.source.MediaLoadData) {
            val desde = zapEm
            if (desde <= 0L || !atual(minha)) return
            val tipo = when (mediaLoadData.dataType) {
                C.DATA_TYPE_MANIFEST -> "lista"; C.DATA_TYPE_MEDIA -> "pezzo"
                C.DATA_TYPE_MEDIA_INITIALIZATION -> "init"; else -> "tipo${mediaLoadData.dataType}" }
            Log.i(TAG, "[zap] carico $tipo finito a ${SystemClock.elapsedRealtime() - desde} ms dal tasto, " +
                "durata ${loadEventInfo.loadDurationMs} ms, ${loadEventInfo.bytesLoaded / 1024} KB")
        }

        override fun onAudioDecoderInitialized(eventTime: AnalyticsListener.EventTime, decoderName: String,
                                               initializedTimestampMs: Long, initializationDurationMs: Long) {
            relatarAudio(minha, "decoder=$decoderName initMs=$initializationDurationMs")
        }

        override fun onAudioInputFormatChanged(eventTime: AnalyticsListener.EventTime, format: Format,
                                               decoderReuseEvaluation: DecoderReuseEvaluation?) {
            relatarAudio(minha, "entrada mime=${format.sampleMimeType} canais=${format.channelCount} hz=${format.sampleRate}")
        }

        override fun onAudioTrackInitialized(eventTime: AnalyticsListener.EventTime, audioTrackConfig: AudioSink.AudioTrackConfig) {
            relatarAudio(minha, "AudioTrack encoding=${audioTrackConfig.encoding} hz=${audioTrackConfig.sampleRate} canaisMask=${audioTrackConfig.channelConfig} offload=${audioTrackConfig.offload} tunneling=${audioTrackConfig.tunneling}")
        }

        override fun onAudioPositionAdvancing(eventTime: AnalyticsListener.EventTime, playoutStartSystemTimeMs: Long) {
            // Casa (2026-12-15): sync= shows whether the general audio delay also reaches live channels.
            relatarAudio(minha, "AudioTrack avancando inicioMs=$playoutStartSystemTimeMs sync=${audioAtrasoUs / 1000}ms")
        }

        override fun onAudioSinkError(eventTime: AnalyticsListener.EventTime, audioSinkError: Exception) {
            relatarErroAudio("sink", audioSinkError)
        }

        override fun onAudioCodecError(eventTime: AnalyticsListener.EventTime, audioCodecError: Exception) {
            relatarErroAudio("codec", audioCodecError)
        }

        override fun onDroppedVideoFrames(eventTime: AnalyticsListener.EventTime, droppedFrames: Int, elapsedMs: Long) {
            if (atual(minha)) quadrosPerdidos += droppedFrames
        }

        override fun onVideoDecoderInitialized(
            eventTime: AnalyticsListener.EventTime, decoderName: String,
            initializedTimestampMs: Long, initializationDurationMs: Long
        ) {
            if (!atual(minha)) return
            // DV only counts with a real DV decoder: OMX.dolby.* / c2.dolby.* and,
            // on MediaTek, c2.mtk.dvhe.* / c2.mtk.dvav.* (TCL Smart TV Pro: the
            // panel engaged Dolby Vision and the badge said HDR10, 30/09/2026).
            Log.i(TAG, "[player] decoder de video: $decoderName")
            decoderDv = decoderDolby(decoderName)
            player?.let { publicarHdr(it.currentTracks) }
        }
    }

    // The duration reaches the timeline as soon as the container is read (MKV: Info +
    // Cues; MP4: moov), before the period prepares and decodes. The seek
    // here swaps the starting point without a first frame at 0.
    private fun aplicarFracao(p: ExoPlayer) {
        val f = fracaoPendente
        if (f <= 0) return
        if (p.isCurrentMediaItemLive) {
            fracaoPendente = 0; confirmarRetomada(geracaoNative, false); return
        }
        val d = p.duration
        if (d == C.TIME_UNSET || d <= 1000L || !p.isCurrentMediaItemSeekable) return
        val alvo = d * f / 10000L
        fracaoPendente = 0
        try {
            p.seekTo(alvo)
            Log.i(TAG, "[player] retomada na preparacao: ${alvo} ms de ${d} ms (${f / 100}.${"%02d".format(f % 100)}%)")
            confirmarRetomada(geracaoNative, true)
        } catch (e: Exception) {
            Log.w(TAG, "retomada por percentual recusada: $e")
            confirmarRetomada(geracaoNative, false)
        }
    }

    // Casa (2026-12-13): an exact resume makes the decoder chew every frame from the key frame up to the saved
    // point before the first picture (about 190 frames, 2 s on the Mi Box). With the index already read, the start
    // moves back to that key frame, never more than 12 s: nobody minds seeing a few seconds again.
    private fun aoQuadroChave(p: ExoPlayer) {
        if (!retomarNoQuadroChave || fracaoPendente > 0) return
        retomarNoQuadroChave = false
        if (quadroVisto || p.isCurrentMediaItemLive || !p.isCurrentMediaItemSeekable) return
        val de = p.currentPosition
        if (de <= 0L) return
        try {
            p.setSeekParameters(SeekParameters(12_000_000L, 0L))
            p.seekTo(de)
            Log.i(TAG, "[player] retomada no quadro-chave antes de $de ms")
        } catch (e: Exception) { Log.w(TAG, "quadro-chave recusado: $e") }
    }

    private fun duracaoMs(p: ExoPlayer): Int {
        val d = p.duration
        return if (d == C.TIME_UNSET || p.isCurrentMediaItemLive) 0 else d.coerceIn(0L, Int.MAX_VALUE.toLong()).toInt()
    }

    // List for the C side: audio with a decoder and supported text subtitles. It is only sent
    // when the LIST changes; a selection change does not resend it (the C side would restart
    // the subtitle). Subtitles always start off.
    private fun publicarFaixas(tracks: Tracks) {
        val a = ArrayList<Pair<Tracks.Group, Int>>()
        val l = ArrayList<Pair<Tracks.Group, Int>>()
        var temAudio = false
        for (g in tracks.groups) {
            for (i in 0 until g.length) {
                if (g.type == C.TRACK_TYPE_AUDIO) {
                    temAudio = true
                    if (g.isTrackSupported(i) && a.size < FAIXAS_MAX) a.add(g to i)
                } else if (g.type == C.TRACK_TYPE_TEXT && g.isTrackSupported(i) && l.size < FAIXAS_MAX) {
                    l.add(g to i)
                }
            }
        }
        // Audio in the file and none with a decoder: the video stays silent and the C side warns.
        if (temAudio && a.isEmpty() && !avisouSemAudio) { avisouSemAudio = true; ev(EV_AUDIO_SEM_DECODER) }

        val sig = StringBuilder()
        for ((g, i) in a) sig.append('a').append(g.getTrackFormat(i).id).append(g.getTrackFormat(i).language).append(';')
        for ((g, i) in l) sig.append('l').append(g.getTrackFormat(i).id).append(g.getTrackFormat(i).language).append(';')
        val nova = sig.toString()
        if (nova == assinatura) return
        val tinhaLegenda = legendas.isNotEmpty()
        assinatura = nova
        audios = a
        legendas = l
        if (a.isEmpty() && l.isEmpty()) return
        // Lista de legendas mudou: a escolha antiga nao vale (o C zera legAtual).
        if (tinhaLegenda || l.isNotEmpty()) {
            player?.let {
                it.trackSelectionParameters = it.trackSelectionParameters.buildUpon()
                    .setTrackTypeDisabled(C.TRACK_TYPE_TEXT, true).clearOverridesOfType(C.TRACK_TYPE_TEXT).build()
            }
        }
        try {
            var sel = -1
            for ((n, par) in a.withIndex()) {
                val (g, i) = par
                if (sel < 0 && g.isTrackSelected(i)) sel = n
                val fmt = g.getTrackFormat(i)
                // Casa (17/12/2026): audio flags for the automatic choice (audioescolha.c): 4 = default track
                // of the file, 8 = commentary role; the label lets C spot "Commentary" when the role is missing.
                val fa = (if (fmt.selectionFlags and C.SELECTION_FLAG_DEFAULT != 0) 4 else 0) or
                    (if (fmt.roleFlags and C.ROLE_FLAG_COMMENTARY != 0) 8 else 0)
                nativeFaixa(0, n, fmt.language ?: "", fa, fmt.label ?: "", fmt.sampleMimeType ?: "", fmt.channelCount.coerceAtLeast(0))
            }
            for ((n, par) in l.withIndex()) {
                val f = par.first.getTrackFormat(par.second)
                val flags = (if (f.selectionFlags and C.SELECTION_FLAG_FORCED != 0) 1 else 0) or
                    (if (f.roleFlags and C.ROLE_FLAG_DESCRIBES_MUSIC_AND_SOUND != 0) 2 else 0)
                nativeFaixa(1, n, f.language ?: "", flags, f.label ?: "", LegendaImagem.codec(f.codecs ?: f.sampleMimeType), 0)
            }
            nativeFaixasFim(sel, -1)
        } catch (e: UnsatisfiedLinkError) { Log.w(TAG, "faixas sem lib: $e") }
    }

    // HDR from the Format of the selected video; Atmos from the selected audio (E-AC-3
    // JOC). Dolby Vision only when the chosen decoder is DV. Sent only if it changed.
    // Casa (07/12/2026): runs on the playback thread for every frame, so it only looks at the
    // MediaFormat when the codec hands a new one, and hops to the main thread on a change.
    private fun quadroMeta(minha: Int): VideoFrameMetadataListener {
        var ultFormato: android.media.MediaFormat? = null
        return VideoFrameMetadataListener { pts, _, _, mf ->
            // Casa (2026-12-14): see pedirTaxaDoFilme, files that declare no frame rate.
            if (medirTaxa) {
                if (medN < MED_QUADROS) medPts[medN++] = pts
                if (medN >= MED_QUADROS) {
                    medirTaxa = false
                    val fps = try { taxaDosQuadros(medPts.copyOf()) } catch (_: Exception) { -1f }
                    principal.post { if (minha == sessao) aoMedirTaxa(fps) }
                }
            }
            if (medirInfo) {
                if (infoN < MED_QUADROS) infoPts[infoN++] = pts
                if (infoN >= MED_QUADROS) {
                    medirInfo = false
                    val f = try { taxaDosQuadros(infoPts.copyOf()) } catch (_: Exception) { -1f }
                    if (f >= MODO_FPS_MIN) fpsInfo = f
                }
            }
            if (mf == null || mf === ultFormato) return@VideoFrameMetadataListener
            ultFormato = mf
            val t = try {
                if (mf.containsKey(android.media.MediaFormat.KEY_COLOR_TRANSFER))
                    mf.getInteger(android.media.MediaFormat.KEY_COLOR_TRANSFER) else 0
            } catch (_: Exception) { 0 }
            val h = when (t) {
                android.media.MediaFormat.COLOR_TRANSFER_ST2084 -> "HDR10"
                android.media.MediaFormat.COLOR_TRANSFER_HLG -> "HLG"
                else -> "none"
            }
            principal.post {
                if (minha != sessao || h == hdrSaida) return@post
                hdrSaida = h
                player?.let { publicarHdr(it.currentTracks) }
            }
        }
    }

    private fun publicarHdr(tracks: Tracks) {
        var hdr = "none"
        var dv = 0
        var atmos = 0
        for (g in tracks.groups) {
            for (i in 0 until g.length) {
                if (!g.isTrackSelected(i)) continue
                val f = g.getTrackFormat(i)
                if (g.type == C.TRACK_TYPE_VIDEO) {
                    val t = f.colorInfo?.colorTransfer
                    if (f.sampleMimeType == MimeTypes.VIDEO_DOLBY_VISION && decoderDv) { hdr = "DolbyVision"; dv = 1 }
                    else if (t == C.COLOR_TRANSFER_ST2084) hdr = "HDR10"
                    else if (t == C.COLOR_TRANSFER_HLG) hdr = "HLG"
                } else if (g.type == C.TRACK_TYPE_AUDIO && f.sampleMimeType == MimeTypes.AUDIO_E_AC3_JOC) {
                    atmos = 1
                }
            }
        }
        val hdrNativo = if (hdr == "none" && hdrSaida != "none") hdrSaida else hdr
        if (hdr == ultHdr && hdrNativo == ultHdrNativo && dv == ultDv && atmos == ultAtmos) return
        Log.i(TAG, "[dvtrace] hdr sessao=$sessao $ultHdr->$hdr saida=$hdrSaida decoderDv=$decoderDv quadro=$quadroVisto estavel=$estavelEmitido soltando=${soltando != null}")
        ultHdr = hdr; ultHdrNativo = hdrNativo; ultDv = dv; ultAtmos = atmos
        try { nativeHdr(hdrNativo, dv, atmos) } catch (e: UnsatisfiedLinkError) { }
        hdrNaSuperficie()
    }
}
