package casa.nuviofy.tv

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.net.Uri
import android.util.Log
import androidx.annotation.OptIn
import androidx.media3.common.C
import androidx.media3.common.DataReader
import androidx.media3.common.Format
import androidx.media3.common.MimeTypes
import androidx.media3.common.text.Cue
import androidx.media3.common.util.ParsableByteArray
import androidx.media3.common.util.UnstableApi
import androidx.media3.extractor.DefaultExtractorsFactory
import androidx.media3.extractor.Extractor
import androidx.media3.extractor.ExtractorInput
import androidx.media3.extractor.ExtractorOutput
import androidx.media3.extractor.ExtractorsFactory
import androidx.media3.extractor.SeekMap
import androidx.media3.extractor.TrackOutput
import androidx.media3.extractor.mkv.EbmlProcessor
import androidx.media3.extractor.mkv.MatroskaExtractor
import androidx.media3.decoder.SimpleDecoder
import androidx.media3.exoplayer.text.SubtitleDecoderFactory
import androidx.media3.extractor.text.DefaultSubtitleParserFactory
import androidx.media3.extractor.text.Subtitle
import androidx.media3.extractor.text.SubtitleDecoder
import androidx.media3.extractor.text.SubtitleDecoderException
import androidx.media3.extractor.text.SubtitleInputBuffer
import androidx.media3.extractor.text.SubtitleOutputBuffer
import io.github.peerless2012.ass.Ass
import io.github.peerless2012.ass.AssRender
import io.github.peerless2012.ass.AssTex
import io.github.peerless2012.ass.AssTexType
import io.github.peerless2012.ass.AssTrack
import java.lang.reflect.Field
import java.util.TreeSet
import kotlin.math.min
import kotlin.math.sqrt

// Casa (2026-12-18): ASS/SSA subtitles of MKV files drawn by libass (peerless2012/libass-android, ass-kt, MIT;
// Jellyfin Android TV and NuvioTV use it). Every change of the picture becomes ONE bitmap cue that goes to C by the
// PGS road (onCues -> LegendaImagem -> nativeLegendaImagem): nothing is added over the SurfaceView and the video
// chain (HDR, Dolby Vision, tunneling) is not touched, unlike the library's EFFECTS modes.
//
// Two halves. The MKV extractor (Mkv) hands the attached fonts to libass and relabels each ASS/SSA track as CODEC,
// so Media3's subtitle transcoding lets its events through raw instead of turning them into plain text cues. The
// text renderer then decodes the one selected track with Decodificador (FabricaRender.buildTextRenderers turns on
// the legacy decoding this needs): libass keeps every event of the track (ass_process_chunk, which also drops the
// repeats a seek brings) and draws a picture only when the renderer asks for the cues of a moment.
//
// The first version drew in the extractor: Media3 extracts every track of a file, so all ASS tracks were drawn
// ahead of time, and on the Mi Box (18/12, Frieren, many ASS tracks) their pictures filled the 48 MB buffer and
// playback stopped after 8 seconds. The library's own CUES mode is not used either: a subtitle parser sees times
// relative to the sample, so it renders each event alone; two people talking at once lose a line, and a sign
// longer than the dialogue under it vanishes when the dialogue ends.
@OptIn(UnstableApi::class)
internal class AssLegenda {

    // The default extractors with Media3's MatroskaExtractor swapped in place, keeping the order (also the one
    // DefaultExtractorsFactory picks from the URL and the Content-Type). Every file gets its own Mkv.
    fun extratores(): ExtractorsFactory = object : ExtractorsFactory {
        private val base = DefaultExtractorsFactory()
        override fun createExtractors(): Array<Extractor> = trocar(base.createExtractors())
        override fun createExtractors(uri: Uri, responseHeaders: Map<String, List<String>>): Array<Extractor> =
            trocar(base.createExtractors(uri, responseHeaders))
        private fun trocar(v: Array<Extractor>): Array<Extractor> {
            if (CAMPO_SAIDA == null) return v
            for (i in v.indices) if (v[i] is MatroskaExtractor) v[i] = Mkv()
            return v
        }
    }

    // Media3's extractor plus: font attachments go to libass, the video size is kept, and the output is wrapped
    // once the extractor has made its own (subtitle transcoding) output. Adapted from the library's
    // AssMatroskaExtractor, which is final.
    private class Mkv : MatroskaExtractor(DefaultSubtitleParserFactory()) {
        private var anexoNome: String? = null
        private var anexoMime: String? = null
        @Volatile private var videoW = 0
        @Volatile private var videoH = 0
        @Volatile private var desligada = false

        override fun getElementType(id: Int): Int = when (id) {
            ID_ATTACHMENTS, ID_ATTACHED_FILE -> EbmlProcessor.ELEMENT_TYPE_MASTER
            ID_FILE_NAME, ID_FILE_MIME_TYPE -> EbmlProcessor.ELEMENT_TYPE_STRING
            ID_FILE_DATA -> EbmlProcessor.ELEMENT_TYPE_BINARY
            else -> super.getElementType(id)
        }

        override fun isLevel1Element(id: Int) = super.isLevel1Element(id) || id == ID_ATTACHMENTS

        override fun startMasterElement(id: Int, contentPosition: Long, contentSize: Long) {
            when (id) {
                ID_EBML -> {
                    if (!desligada) try {
                        val campo = CAMPO_SAIDA!!
                        val atual = campo.get(this) as ExtractorOutput
                        if (atual !is Saida) campo.set(this, Saida(atual))
                    } catch (e: Throwable) { desligar(e) }
                    super.startMasterElement(id, contentPosition, contentSize)
                }
                ID_ATTACHED_FILE -> { anexoNome = null; anexoMime = null }
                else -> super.startMasterElement(id, contentPosition, contentSize)
            }
        }

        override fun endMasterElement(id: Int) {
            when (id) {
                ID_VIDEO -> {
                    val t = getCurrentTrack(id)
                    if (t.width > 0 && t.height > 0) { videoW = t.width; videoH = t.height }
                    super.endMasterElement(id)
                }
                ID_ATTACHED_FILE -> { anexoNome = null; anexoMime = null }
                else -> super.endMasterElement(id)
            }
        }

        override fun stringElement(id: Int, value: String) {
            when (id) {
                ID_FILE_NAME -> anexoNome = value
                ID_FILE_MIME_TYPE -> anexoMime = value
                else -> super.stringElement(id, value)
            }
        }

        override fun binaryElement(id: Int, contentSize: Int, input: ExtractorInput) {
            if (id != ID_FILE_DATA) { super.binaryElement(id, contentSize, input); return }
            val nome = anexoNome ?: ""
            if (!desligada && ehFonte(anexoMime, nome) && precisaFonte(nome, contentSize)) {
                val dados = ByteArray(contentSize)
                input.readFully(dados, 0, contentSize)
                try { adicionarFonte(nome, dados) } catch (e: Throwable) { desligar(e) }
            } else input.skipFully(contentSize)
        }

        private fun desligar(e: Throwable) {
            if (!desligada) Log.w("nuvio", "[ass] libass off for this file: $e")
            desligada = true
        }

        // Everything passes through; only the format of an ASS/SSA text track is relabelled.
        private inner class Saida(val base: ExtractorOutput) : ExtractorOutput {
            override fun track(id: Int, type: Int): TrackOutput {
                val t = base.track(id, type)
                return if (type == C.TRACK_TYPE_TEXT) Trilha(t) else t
            }
            override fun endTracks() = base.endTracks()
            override fun seekMap(seekMap: SeekMap) = base.seekMap(seekMap)
        }

        // `base` is Media3's transcoding output: a format its parsers do not know (CODEC) goes on untouched, with
        // its samples ("Dialogue: 0:00:00:00,<duration>," + the MKV block, time of the block). The video size rides
        // along in width/height for the decoder. If libass cannot load, the track stays TEXT_SSA and Media3 shows it
        // as plain text, as before.
        private inner class Trilha(val base: TrackOutput) : TrackOutput {
            override fun format(format: Format) {
                if (!desligada && format.sampleMimeType == MimeTypes.TEXT_SSA && format.initializationData.size >= 2) {
                    try {
                        synchronized(TRAVA) { ass }
                        base.format(format.buildUpon()
                            .setSampleMimeType(CODEC)
                            .setCodecs(CODEC)   // LegendaImagem.codec turns it into the "ASS" label
                            .setWidth(if (videoW > 0) videoW else Format.NO_VALUE)
                            .setHeight(if (videoH > 0) videoH else Format.NO_VALUE)
                            .build())
                        return
                    } catch (e: Throwable) { desligar(e) }
                }
                base.format(format)
            }
            override fun sampleData(input: DataReader, length: Int, allowEndOfInput: Boolean, sampleDataPart: Int): Int =
                base.sampleData(input, length, allowEndOfInput, sampleDataPart)
            override fun sampleData(data: ParsableByteArray, length: Int, sampleDataPart: Int) =
                base.sampleData(data, length, sampleDataPart)
            override fun sampleMetadata(timeUs: Long, flags: Int, size: Int, offset: Int, cryptoData: TrackOutput.CryptoData?) =
                base.sampleMetadata(timeUs, flags, size, offset, cryptoData)
        }
    }

    // The decoder of one selected ASS track, made by the text renderer for each stream it plays. Samples arrive in
    // order with their absolute time; each becomes a Subtitle whose event times are every start and end that falls
    // between its own start and the end of everything already on screen then. Media3 shows a Subtitle from its
    // sample time until the next one's, so the picture of each stretch is drawn on demand by libass with every event
    // of the track it knows (overlapping lines keep libass's own collision layout).
    // The libass track is made before the decoder (whose constructor starts its thread), so a header libass
    // rejects leaves no thread behind.
    private class Decodificador(formato: Format, private val trilha: AssTrack) :
        SimpleDecoder<SubtitleInputBuffer, SubtitleOutputBuffer, SubtitleDecoderException>(
            @Suppress("UNCHECKED_CAST") (arrayOfNulls<SubtitleInputBuffer>(2) as Array<SubtitleInputBuffer>),
            @Suppress("UNCHECKED_CAST") (arrayOfNulls<SubtitleOutputBuffer>(2) as Array<SubtitleOutputBuffer>)),
        SubtitleDecoder {

        private val videoW = if (formato.width > 0) formato.width else 1920
        private val videoH = if (formato.height > 0) formato.height else 1080
        private val vistos = HashSet<String>()       // a seek feeds the same blocks again
        private val eventos = ArrayList<LongArray>() // [start, end] in ms of every event of the track
        // Under TRAVA. Made again when fonts arrive after it (libass reads them only when a renderer is made) or
        // after running out of memory. libass answers "nothing changed" (no images) when a frame equals the
        // previous one of the same renderer: `ultima` is that previous answer.
        private var render: AssRender? = null
        private var renderFontes = -1
        private var ultima: List<Cue> = emptyList()

        init { setInitialInputBufferSize(1024) }

        override fun getName() = "AssLegenda"
        override fun setPositionUs(positionUs: Long) {}
        override fun createInputBuffer() = SubtitleInputBuffer()
        override fun createOutputBuffer(): SubtitleOutputBuffer = object : SubtitleOutputBuffer() {
            override fun release() { releaseOutputBuffer(this) }
        }
        override fun createUnexpectedDecodeException(error: Throwable) = SubtitleDecoderException("ass", error)

        override fun decode(inputBuffer: SubtitleInputBuffer, outputBuffer: SubtitleOutputBuffer,
                            reset: Boolean): SubtitleDecoderException? {
            val d = inputBuffer.data!!
            val sub = try { ler(inputBuffer.timeUs, d.array(), d.limit()) }
                      catch (e: OutOfMemoryError) { Log.w("nuvio", "[ass] event skipped: out of memory"); VAZIA }
                      catch (e: RuntimeException) { Log.w("nuvio", "[ass] event skipped: $e"); VAZIA }
            // Absolute event times: no subsample offset.
            outputBuffer.setContent(inputBuffer.timeUs, sub, 0)
            outputBuffer.shouldBeSkipped = false   // an event that started before a seek still shows
            return null
        }

        private fun ler(timeUs: Long, b: ByteArray, n: Int): Subtitle {
            val ini = timeUs / 1000
            val m = if (n > PREFIXO) DURACAO.find(String(b, 0, PREFIXO, Charsets.US_ASCII)) else null
            val dur = m?.groupValues?.let { g ->
                ((g[1].toLong() * 60 + g[2].toLong()) * 60 + g[3].toLong()) * 1000 + g[4].toLong() * 10
            } ?: 0L
            // A block libass cannot take (no duration, malformed) still replaces the Subtitle on screen: it then
            // keeps drawing the events already showing instead of blanking them.
            var fim = ini
            if (dur > 0) {
                fim = ini + dur
                val bloco = b.copyOfRange(PREFIXO, n)
                if (vistos.add("$ini," + String(bloco, Charsets.UTF_8))) {
                    synchronized(TRAVA) { trilha.readChunk(ini, dur, bloco) }
                    eventos.add(longArrayOf(ini, fim))
                }
            }
            // The picture must hold until every event already on screen at `ini` has ended.
            var ate = fim
            for (e in eventos) if (e[0] <= ini && e[1] > ate) ate = e[1]
            val pontos = TreeSet<Long>()
            pontos.add(ini); pontos.add(ate)
            for (e in eventos) {
                if (e[0] in ini..ate) pontos.add(e[0])
                if (e[1] in ini..ate) pontos.add(e[1])
            }
            // The cap bounds frame-by-frame typesetting (hundreds of one-frame events): the last picture then
            // holds until `ate`, and the next sample brings its own stretches from its start anyway.
            if (ate <= ini) return VAZIA
            val lista = pontos.toList()
            val k = min(lista.size - 1, MAX_TRECHOS)
            val t = LongArray(k + 1) { i -> (if (i == k) lista.last() else lista[i]) * 1000 }
            return Trechos(t)
        }

        // Stretches t[i]..t[i+1] (µs); nothing before t[0] or from the last point on.
        private inner class Trechos(val t: LongArray) : Subtitle {
            private var feito = -1
            private var feitoCues: List<Cue> = emptyList()
            override fun getEventTimeCount() = t.size
            override fun getEventTime(index: Int) = t[index]
            override fun getNextEventTimeIndex(timeUs: Long): Int {
                for (i in t.indices) if (t[i] > timeUs) return i
                return C.INDEX_UNSET
            }
            override fun getCues(timeUs: Long): List<Cue> {
                var i = -1
                for (j in 0 until t.size - 1) if (t[j] <= timeUs && timeUs < t[j + 1]) { i = j; break }
                if (i < 0) return emptyList()
                if (i == feito) return feitoCues
                // Middle of the stretch: \fad starts transparent, \move and karaoke sit half way.
                val cues = desenhar((t[i] + (t[i + 1] - t[i]) / 2) / 1000) ?: return emptyList()
                feito = i; feitoCues = cues
                return cues
            }
        }

        // null only when memory ran out: the renderer and its "previous frame" are dropped with it.
        private fun desenhar(ms: Long): List<Cue>? = synchronized(TRAVA) {
            try {
                var r = render
                if (r == null || renderFontes != fontesVersao) {
                    r = ass.createRender().also { it.setCacheLimit(GLIFOS, CACHE_MB) }
                    render = r
                    renderFontes = fontesVersao
                    ultima = emptyList()
                }
                // A 4K video is rendered on a plane at most 1920 wide: a quarter of the pixels to draw and send.
                val esc = min(1f, 1920f / videoW)
                val fw = (videoW * esc).toInt().coerceAtLeast(1)
                val fh = (videoH * esc).toInt().coerceAtLeast(1)
                r.setStorageSize(videoW, videoH)
                r.setFrameSize(fw, fh)
                r.setTrack(trilha)
                val quadro = r.renderFrame(ms, AssTexType.BITMAP_RGBA)
                ultima = when {
                    quadro == null -> emptyList()
                    quadro.images == null -> ultima
                    else -> juntar(quadro.images!!, fw, fh)
                }
                ultima
            } catch (e: OutOfMemoryError) {
                render = null
                ultima = emptyList()
                null
            }
        }
    }

    companion object {
        // Sample MIME type and Format.codecs of an ASS/SSA track left to libass (LegendaImagem.codec reads codecs).
        const val CODEC = "text/x-ssa-libass"

        // The text renderer's decoders: libass for CODEC, Media3's own for everything else. If libass cannot make
        // the track (header it rejects, library gone), the events are still shown as Media3's plain SSA text.
        fun decodificadores(): SubtitleDecoderFactory = object : SubtitleDecoderFactory {
            private val base = SubtitleDecoderFactory.DEFAULT
            override fun supportsFormat(format: Format) = format.sampleMimeType == CODEC || base.supportsFormat(format)
            override fun createDecoder(format: Format): SubtitleDecoder {
                if (format.sampleMimeType != CODEC) return base.createDecoder(format)
                return try {
                    val t = synchronized(TRAVA) {
                        ass.createTrack().also { it.readBuffer(cabecalho(format.initializationData[1])) }
                    }
                    Decodificador(format, t)
                } catch (e: Throwable) {
                    Log.w("nuvio", "[ass] libass decoder failed, plain text: $e")
                    base.createDecoder(format.buildUpon().setSampleMimeType(MimeTypes.TEXT_SSA).build())
                }
            }
        }

        private val VAZIA = object : Subtitle {
            override fun getEventTimeCount() = 0
            override fun getEventTime(index: Int) = throw IndexOutOfBoundsException()
            override fun getNextEventTimeIndex(timeUs: Long) = C.INDEX_UNSET
            override fun getCues(timeUs: Long): List<Cue> = emptyList()
        }

        private const val ID_EBML = 0x1A45DFA3
        private const val ID_VIDEO = 0xE0
        private const val ID_ATTACHMENTS = 0x1941A469
        private const val ID_ATTACHED_FILE = 0x61A7
        private const val ID_FILE_NAME = 0x466E
        private const val ID_FILE_MIME_TYPE = 0x4660
        private const val ID_FILE_DATA = 0x465C

        private const val PREFIXO = 32   // "Dialogue: 0:00:00:00,0:00:00:00,"
        private val DURACAO = Regex("""^Dialogue: \d+:\d{2}:\d{2}:\d{2},(\d+):(\d{2}):(\d{2}):(\d{2}),$""")
        private const val MAX_TRECHOS = 64
        private const val GLIFOS = 2000
        private const val CACHE_MB = 32   // the library's default is 128 MB, too much next to a 4K decoder on a TV box
        private const val FONTES_MAX = 64L shl 20     // attached fonts kept for the whole process
        // A union of pictures larger than this share of the frame (a full-screen sign) is stored smaller and
        // stretched back by the C side: the fractions stay the same, only the pixels to keep and send shrink.
        // 0.6 leaves alone the usual sign at the top plus dialogue at the bottom (a union of about half the frame).
        private const val AREA_MAX = 0.6f

        // One libass library for the whole process, never released. ass-kt frees its objects in finalizers, and
        // a track or renderer finalized after its library would touch freed memory; a library that lives as long as
        // the process rules that out. Everything that touches it goes under TRAVA.
        private val TRAVA = Any()
        private val ass by lazy { Ass() }            // loads libass only when an MKV has an ASS track or fonts
        private val fontes = HashSet<String>()       // "name:size" of the fonts already given to libass
        private var fontesBytes = 0L
        private var fontesVersao = 0                 // fonts given to libass so far; a renderer older than this is stale

        // Media3 keeps the output in a private field; without it (a Media3 that renamed it) nothing is swapped
        // and ASS stays Media3's plain text, as before. Kept by name in proguard-rules.pro.
        private val CAMPO_SAIDA: Field? = try {
            MatroskaExtractor::class.java.getDeclaredField("extractorOutput").apply { isAccessible = true }
        } catch (e: Throwable) {
            Log.w("nuvio", "[ass] libass off: $e")
            null
        }

        private fun precisaFonte(nome: String, tam: Int): Boolean = synchronized(TRAVA) {
            if ("$nome:$tam" in fontes) return false
            if (fontesBytes + tam > FONTES_MAX) {
                Log.w("nuvio", "[ass] font $nome skipped: ${fontesBytes shr 20} MB of fonts already loaded")
                return false
            }
            true
        }

        // true when libass got a font it did not have.
        private fun adicionarFonte(nome: String, dados: ByteArray): Boolean = synchronized(TRAVA) {
            if (!fontes.add("$nome:${dados.size}")) return false
            ass.addFont(nome, dados)
            fontesBytes += dados.size
            fontesVersao++
            true
        }

        // The track's header (CodecPrivate). Some muxers end it with a NUL and no [Events] section
        // (jellyfin/jellyfin-ffmpeg#506): libass then needs the section added. Same fix as the library's
        // AssHeaderParser, copied to keep the media3-ui and media3-effect it depends on out of the app.
        private fun cabecalho(b: ByteArray): ByteArray =
            if (b.isEmpty() || b[b.size - 1] != 0.toByte()) b
            else (String(b, 0, b.size - 1, Charsets.UTF_8) + "\n[Events]\n" +
                "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text").toByteArray()

        private val MIMES_FONTE = setOf("font/ttf", "font/otf", "font/sfnt", "font/woff", "font/woff2",
            "font/collection", "application/font-sfnt", "application/font-woff", "application/x-truetype-font",
            "application/vnd.ms-opentype", "application/x-font-ttf", "application/x-font-otf")

        // Some muxers label fonts application/octet-stream: the file name decides then.
        private fun ehFonte(mime: String?, nome: String): Boolean =
            (mime != null && mime.lowercase() in MIMES_FONTE) ||
                nome.lowercase().let { it.endsWith(".ttf") || it.endsWith(".otf") || it.endsWith(".ttc") }

        // libass gives one small picture per glyph run and layer (shadow, outline, fill, in drawing order): drawn
        // into a single bitmap, placed by fractions of the frame like a PGS picture (LegendaImagem.caixa).
        private fun juntar(imgs: Array<AssTex>, fw: Int, fh: Int): List<Cue> {
            val l = imgs.filter { it.bitmap != null && it.w > 0 && it.h > 0 }
            if (l.isEmpty()) return emptyList()
            val x0 = l.minOf { it.x }.coerceAtLeast(0)
            val y0 = l.minOf { it.y }.coerceAtLeast(0)
            val x1 = l.maxOf { it.x + it.w }.coerceAtMost(fw)
            val y1 = l.maxOf { it.y + it.h }.coerceAtMost(fh)
            if (x1 <= x0 || y1 <= y0) return emptyList()
            val w = x1 - x0
            val h = y1 - y0
            val area = w.toFloat() * h
            val s = if (area > fw.toFloat() * fh * AREA_MAX) sqrt(fw.toFloat() * fh * AREA_MAX / area) else 1f
            val tudo = Bitmap.createBitmap((w * s).toInt().coerceAtLeast(1), (h * s).toInt().coerceAtLeast(1),
                Bitmap.Config.ARGB_8888)
            val tela = Canvas(tudo)
            val pincel = if (s < 1f) { tela.scale(s, s); Paint(Paint.FILTER_BITMAP_FLAG) } else null
            for (t in l) tela.drawBitmap(t.bitmap!!, (t.x - x0).toFloat(), (t.y - y0).toFloat(), pincel)
            return listOf(Cue.Builder()
                .setBitmap(tudo)
                .setPosition(x0 / fw.toFloat()).setPositionAnchor(Cue.ANCHOR_TYPE_START)
                .setLine(y0 / fh.toFloat(), Cue.LINE_TYPE_FRACTION).setLineAnchor(Cue.ANCHOR_TYPE_START)
                .setSize(w / fw.toFloat())
                .setBitmapHeight(h / fh.toFloat())
                .build())
        }
    }
}
