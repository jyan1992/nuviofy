package casa.nuviofy.tv

import android.graphics.Bitmap
import android.graphics.ImageFormat
import android.media.Image
import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaCodecList
import android.media.MediaFormat
import android.net.Uri
import android.os.SystemClock
import android.util.Log
import androidx.media3.common.util.UnstableApi
import androidx.media3.datasource.DefaultHttpDataSource
import androidx.media3.exoplayer.MediaExtractorCompat
import androidx.media3.extractor.DefaultExtractorsFactory
import kotlin.math.abs
import kotlin.math.pow

// Casa (2026-12-12): one frame of the file at a given position, for the Home mini PiP.
//
// PixelCopy of the video surface is not reliable on the Mi Box: with some codecs (seen with
// AV1) the Amlogic decoder hands out its compressed memory and the copy "succeeds" full of
// coloured noise. Progress-bar thumbnails do not exist for every title. So the frame is read
// again from the file on a second connection and decoded into plain memory, software decoder
// first; the hardware one (no surface, readable output) is for what software cannot do, such
// as 10-bit HEVC. One frame, one background thread, everything released at the end.
@UnstableApi
object QuadroSoft {
    private const val TAG = "nuvio"
    private const val LARGURA = 480
    private const val TETO_MS = 12_000L    // network included, for each decoder
    private const val CORRIDA_MS = 3_600L  // from the keyframe towards the exact position
    // Casa (2026-12-12): the software decoder takes every core; without this pause the Home fell
    // to 49 fps for the ~5 s of work (measured on the Mi Box). Slower, but nobody is waiting.
    private const val RESPIRO_MS = 28L

    // Share of neighbouring pixels with a hard jump: real pictures stay far below.
    fun ruidoso(b: Bitmap): Boolean {
        val w = b.width; val linha = IntArray(w)
        var saltos = 0; var pares = 0
        var y = 0
        while (y < b.height) {
            b.getPixels(linha, 0, w, 0, y, w, 1)
            for (x in 1 until w) {
                val p = linha[x - 1]; val q = linha[x]
                val d = abs((p shr 16 and 255) - (q shr 16 and 255)) + abs((p shr 8 and 255) - (q shr 8 and 255)) +
                    abs((p and 255) - (q and 255))
                if (d > 120) saltos++
                pares++
            }
            y += 3
        }
        return pares > 0 && saltos * 100 > pares * 12
    }

    fun tirar(url: String, cabecalhos: String, posMs: Long, cancelado: () -> Boolean): Bitmap? {
        val baixa = url.lowercase()
        if (!baixa.startsWith("http") || baixa.contains(".m3u8") || baixa.contains(".mpd")) return null
        val http = DefaultHttpDataSource.Factory().setAllowCrossProtocolRedirects(true)
            .setConnectTimeoutMs(6000).setReadTimeoutMs(6000)
        val props = HashMap<String, String>()
        for (l in cabecalhos.split('\n')) {
            val i = l.indexOf(':'); if (i <= 0) continue
            val nome = l.substring(0, i).trim(); val valor = l.substring(i + 1).trim()
            if (nome.equals("User-Agent", true)) http.setUserAgent(valor) else if (nome.isNotEmpty()) props[nome] = valor
        }
        http.setDefaultRequestProperties(props)
        val ex = MediaExtractorCompat(DefaultExtractorsFactory(), http)
        try {
            ex.setDataSource(Uri.parse(url.substringBefore('#')), 0)
            var faixa = -1
            var fmt: MediaFormat? = null
            for (i in 0 until ex.trackCount) {
                val f = ex.getTrackFormat(i)
                val mime = f.getString(MediaFormat.KEY_MIME) ?: continue
                // Dolby Vision with a compatible base appears again as a plain HEVC/AV1 track.
                // Profile 5 alone has no readable colours: no frame is better than a green one.
                if (!mime.startsWith("video/") || mime == "video/dolby-vision") continue
                faixa = i; fmt = f
            }
            if (fmt == null) { Log.i(TAG, "[pip] no readable video track"); return null }
            ex.selectTrack(faixa)
            val w = fmt.getInteger(MediaFormat.KEY_WIDTH); val h = fmt.getInteger(MediaFormat.KEY_HEIGHT)
            fmt.setInteger(MediaFormat.KEY_MAX_INPUT_SIZE, (w * h * 3 / 4).coerceIn(1 shl 20, 6 shl 20))
            fmt.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible)
            val mime = fmt.getString(MediaFormat.KEY_MIME)!!
            val nomes = MediaCodecList(MediaCodecList.REGULAR_CODECS).codecInfos
                .filter { c -> !c.isEncoder && !c.name.contains("secure") && c.supportedTypes.any { it.equals(mime, true) } }
                .sortedBy { if (it.name.startsWith("c2.android.") || it.name.startsWith("OMX.google.")) 0 else 1 }
                .map { it.name }.distinct().take(3)
            for (nome in nomes) {
                if (cancelado()) return null
                val t0 = SystemClock.elapsedRealtime()
                val b = try { decodificar(ex, fmt, nome, posMs * 1000L, cancelado) }
                        catch (e: Exception) { Log.i(TAG, "[pip] $nome: $e"); null } ?: continue
                Log.i(TAG, "[pip] frame from $nome ${w}x$h in ${SystemClock.elapsedRealtime() - t0} ms")
                if (!ruidoso(b)) return b
                Log.i(TAG, "[pip] $nome: noise"); b.recycle()
            }
            return null
        } finally { ex.release() }
    }

    private fun decodificar(ex: MediaExtractorCompat, fmt: MediaFormat, nome: String, alvoUs: Long,
                            cancelado: () -> Boolean): Bitmap? {
        val codec = MediaCodec.createByCodecName(nome)
        var guardado = -1
        try {
            codec.configure(fmt, null, null, 0)
            codec.start()
            ex.seekTo(alvoUs, MediaExtractorCompat.SEEK_TO_PREVIOUS_SYNC)
            val info = MediaCodec.BufferInfo()
            val fim = SystemClock.elapsedRealtime() + TETO_MS
            var corrida = Long.MAX_VALUE
            var entradaFim = false
            while (true) {
                if (cancelado()) return null
                val agora = SystemClock.elapsedRealtime()
                if (agora > fim || agora > corrida) break
                if (!entradaFim) {
                    val i = codec.dequeueInputBuffer(5_000)
                    if (i >= 0) {
                        val pts = ex.sampleTime
                        val n = if (pts < 0 || pts > alvoUs + 1_500_000L) -1 else ex.readSampleData(codec.getInputBuffer(i)!!, 0)
                        if (n < 0) { codec.queueInputBuffer(i, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM); entradaFim = true }
                        else {
                            codec.queueInputBuffer(i, 0, n, pts, 0); ex.advance()
                            if (guardado >= 0) SystemClock.sleep(RESPIRO_MS)
                        }
                    }
                }
                val o = codec.dequeueOutputBuffer(info, if (entradaFim) 20_000 else 0)
                if (o < 0) continue
                if (info.size > 0) {
                    if (guardado >= 0) codec.releaseOutputBuffer(guardado, false)
                    guardado = o
                    if (corrida == Long.MAX_VALUE) corrida = SystemClock.elapsedRealtime() + CORRIDA_MS
                    if (info.presentationTimeUs >= alvoUs) break
                } else codec.releaseOutputBuffer(o, false)
                if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) break
            }
            if (guardado < 0) { Log.i(TAG, "[pip] $nome: no output"); return null }
            val saida = codec.getOutputFormat(guardado)
            val img = codec.getOutputImage(guardado) ?: run { Log.i(TAG, "[pip] $nome: no image"); return null }
            return try { converter(img, saida, fmt) } finally { img.close() }
        } finally {
            try { codec.stop() } catch (_: Exception) { }
            codec.release()
        }
    }

    private fun chave(a: MediaFormat, b: MediaFormat, k: String): Int {
        for (f in arrayOf(a, b)) if (f.containsKey(k)) { val v = f.getInteger(k); if (v > 0) return v }
        return 0
    }

    // PQ code -> SDR gamma code, with a soft shoulder (white paper at 203 nits).
    private val pq: IntArray by lazy {
        IntArray(256) { i ->
            val e = (i / 255.0).pow(1.0 / 78.84375)
            val nits = 10000.0 * (maxOf(e - 0.8359375, 0.0) / (18.8515625 - 18.6875 * e)).pow(1.0 / 0.1593017578125)
            val x = nits / 203.0 * 1.4
            (((x * (1.0 + x / 16.0)) / (1.0 + x)).coerceIn(0.0, 1.0).pow(1.0 / 2.2) * 255.0 + 0.5).toInt()
        }
    }

    private fun converter(img: Image, saida: MediaFormat, entrada: MediaFormat): Bitmap {
        val c = img.cropRect
        val lw = LARGURA; val lh = (LARGURA * c.height() / c.width().coerceAtLeast(1)).coerceIn(1, LARGURA)
        // 10 bits: little endian 16-bit samples, the high byte is enough here.
        val alto = if (img.format == ImageFormat.YCBCR_P010) 1 else 0
        val (py, pu, pv) = img.planes
        val by = py.buffer; val bu = pu.buffer; val bv = pv.buffer
        val padrao = chave(saida, entrada, MediaFormat.KEY_COLOR_STANDARD)
        val transf = chave(saida, entrada, MediaFormat.KEY_COLOR_TRANSFER)
        val cheia = chave(saida, entrada, MediaFormat.KEY_COLOR_RANGE) == MediaFormat.COLOR_RANGE_FULL
        val kr: Float; val kb: Float
        when {
            padrao == MediaFormat.COLOR_STANDARD_BT2020 -> { kr = 0.2627f; kb = 0.0593f }
            padrao == MediaFormat.COLOR_STANDARD_BT709 || padrao == 0 && c.height() > 576 -> { kr = 0.2126f; kb = 0.0722f }
            else -> { kr = 0.299f; kb = 0.114f }
        }
        val kg = 1f - kr - kb
        val ey = if (cheia) 1f else 255f / 219f; val ec = if (cheia) 1f else 255f / 224f
        val oy = if (cheia) 0f else 16f
        val curva = if (transf == MediaFormat.COLOR_TRANSFER_ST2084) pq else null
        val px = IntArray(lw * lh)
        for (y in 0 until lh) {
            val sy = c.top + y * c.height() / lh
            val sy2 = (sy + c.height() / lh / 2).coerceAtMost(c.bottom - 1)
            for (x in 0 until lw) {
                val sx = c.left + x * c.width() / lw
                val sx2 = (sx + c.width() / lw / 2).coerceAtMost(c.right - 1)
                fun l(a: Int, b: Int) = by.get(b * py.rowStride + a * py.pixelStride + alto).toInt() and 255
                val lum = ((l(sx, sy) + l(sx2, sy) + l(sx, sy2) + l(sx2, sy2)) * 0.25f - oy) * ey
                val ic = (sy / 2)
                val u = ((bu.get(ic * pu.rowStride + sx / 2 * pu.pixelStride + alto).toInt() and 255) - 128) * ec
                val v = ((bv.get(ic * pv.rowStride + sx / 2 * pv.pixelStride + alto).toInt() and 255) - 128) * ec
                var r = (lum + 2f * (1f - kr) * v + 0.5f).toInt().coerceIn(0, 255)
                var b = (lum + 2f * (1f - kb) * u + 0.5f).toInt().coerceIn(0, 255)
                var g = (lum - (2f * (1f - kr) * kr * v + 2f * (1f - kb) * kb * u) / kg + 0.5f).toInt().coerceIn(0, 255)
                if (curva != null) { r = curva[r]; g = curva[g]; b = curva[b] }
                if (padrao == MediaFormat.COLOR_STANDARD_BT2020) {
                    // Wide gamut on an sRGB screen looks washed out: approximate 2020 -> 709.
                    val r0 = r; val g0 = g; val b0 = b
                    r = (1.40f * r0 - 0.36f * g0 - 0.04f * b0).toInt().coerceIn(0, 255)
                    g = (-0.08f * r0 + 1.09f * g0 - 0.01f * b0).toInt().coerceIn(0, 255)
                    b = (-0.01f * r0 - 0.07f * g0 + 1.08f * b0).toInt().coerceIn(0, 255)
                }
                px[y * lw + x] = (255 shl 24) or (r shl 16) or (g shl 8) or b
            }
        }
        return Bitmap.createBitmap(px, lw, lh, Bitmap.Config.ARGB_8888)
    }
}
