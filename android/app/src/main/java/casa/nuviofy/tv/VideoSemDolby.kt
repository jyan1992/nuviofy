package casa.nuviofy.tv

import android.content.Context
import android.media.MediaCodecInfo.CodecProfileLevel
import androidx.media3.common.C
import androidx.media3.common.Format
import androidx.media3.common.MimeTypes
import androidx.media3.common.util.UnstableApi
import androidx.media3.decoder.DecoderInputBuffer
import androidx.media3.exoplayer.DecoderReuseEvaluation
import androidx.media3.exoplayer.DefaultRenderersFactory
import androidx.media3.exoplayer.FormatHolder
import androidx.media3.exoplayer.Renderer
import androidx.media3.exoplayer.mediacodec.MediaCodecInfo
import androidx.media3.exoplayer.mediacodec.MediaCodecSelector
import androidx.media3.exoplayer.mediacodec.MediaCodecUtil
import androidx.media3.exoplayer.video.MediaCodecVideoRenderer
import androidx.media3.exoplayer.video.VideoRendererEventListener
import java.nio.ByteBuffer

// Casa (2026-12-13): Settings > Playback > "Dolby Vision" off plays the HDR10 base layer of the file.
//
// The switch only ranked the sources: on a Dolby Vision screen the file still went to the Dolby
// Vision decoder. Some TVs render it badly (grey blacks, lost shadow detail; report from Reddit on a
// Xiaomi TV S Pro), and Nuvio has the same way out. With the switch off the video renderer sees the
// track as plain HEVC, and the Dolby Vision units leave the stream too, because a TV decoder may
// still turn Dolby Vision on when it meets them inside HEVC.
//
// Profile 5 has no base layer that can be watched (wrong colours without the metadata), so it is
// left as it is. Without Dolby Vision in the track, nothing here changes anything.
@UnstableApi
object DolbyBase {
    // The base track, or the same object when there is no base to play.
    fun formato(f: Format): Format {
        if (f.sampleMimeType != MimeTypes.VIDEO_DOLBY_VISION) return f
        val perfil = MediaCodecUtil.getCodecProfileAndLevel(f)?.first ?: return f
        val mime = when (perfil) {
            CodecProfileLevel.DolbyVisionProfileDvheDtr,                 // 4
            CodecProfileLevel.DolbyVisionProfileDvheDtb,                 // 7
            CodecProfileLevel.DolbyVisionProfileDvheSt -> MimeTypes.VIDEO_H265   // 8
            CodecProfileLevel.DolbyVisionProfileDvavSe -> MimeTypes.VIDEO_H264   // 9
            // 10 is either with a base (10.1, 10.4) or without (10.0), and the codec string does not
            // say which: only a track that declares HDR10 or HLG colours has one.
            CodecProfileLevel.DolbyVisionProfileDvav110 -> {
                val t = f.colorInfo?.colorTransfer
                if (t == C.COLOR_TRANSFER_ST2084 || t == C.COLOR_TRANSFER_HLG) MimeTypes.VIDEO_AV1 else return f
            }
            else -> return f
        }
        return f.buildUpon().setSampleMimeType(mime).setCodecs(null).build()
    }

    // Removes the Dolby Vision units of one HEVC access unit (Annex B, what the extractors deliver):
    // 62 = metadata (RPU), 63 = enhancement layer, and any layer above the base. Writes on top of the
    // same array and returns the new size; `n` when there was nothing to remove.
    fun limpar(b: ByteArray, n: Int): Int {
        var ini = codigo(b, 0, n)
        if (ini < 0) return n
        var dst = ini
        while (ini < n) {
            val nal = ini + 3
            val prox = codigo(b, nal, n).let { if (it < 0) n else it }
            val sai = nal + 1 < n && run {
                val tipo = (b[nal].toInt() shr 1) and 0x3F
                val camada = ((b[nal].toInt() and 1) shl 5) or ((b[nal + 1].toInt() and 0xF8) shr 3)
                tipo == 62 || tipo == 63 || camada > 0
            }
            if (!sai) {
                if (dst != ini) System.arraycopy(b, ini, b, dst, prox - ini)
                dst += prox - ini
            }
            ini = prox
        }
        return dst
    }

    // Position of the next 00 00 01, or -1. Steps of 3: a byte above 1 cannot be part of one.
    private fun codigo(b: ByteArray, de: Int, n: Int): Int {
        var i = de
        while (i + 2 < n) {
            val c = b[i + 2].toInt()
            if (c and 0xFE != 0) i += 3
            else if (c == 1) { if (b[i].toInt() == 0 && b[i + 1].toInt() == 0) return i; i += 3 }
            else i++
        }
        return -1
    }
}

// The usual video renderer, but every Dolby Vision track enters as its base.
@UnstableApi
private class VideoBase(b: Builder) : MediaCodecVideoRenderer(b) {
    private var limpar = false
    private var quadro = ByteArray(0)

    override fun supportsFormat(seletor: MediaCodecSelector, f: Format): Int =
        super.supportsFormat(seletor, DolbyBase.formato(f))

    override fun getDecoderInfos(seletor: MediaCodecSelector, f: Format, seguro: Boolean): List<MediaCodecInfo> =
        super.getDecoderInfos(seletor, DolbyBase.formato(f), seguro)

    override fun onInputFormatChanged(h: FormatHolder): DecoderReuseEvaluation? {
        val f = h.format
        val base = f?.let { DolbyBase.formato(it) }
        limpar = base !== f && base?.sampleMimeType == MimeTypes.VIDEO_H265
        h.format = base
        return super.onInputFormatChanged(h)
    }

    override fun onQueueInputBuffer(buffer: DecoderInputBuffer) {
        val d = buffer.data
        if (limpar && d != null && !buffer.isEncrypted) tirar(d)
        super.onQueueInputBuffer(buffer)
    }

    private fun tirar(d: ByteBuffer) {
        val ini = d.position()
        val n = d.remaining()
        if (n < 5) return
        if (quadro.size < n) quadro = ByteArray(n + n / 4)
        d.get(quadro, 0, n)
        val m = DolbyBase.limpar(quadro, n)
        d.position(ini)
        // An access unit with nothing but Dolby Vision stays whole: an empty buffer means end to some decoders.
        if (m in 1 until n) { d.put(quadro, 0, m); d.limit(ini + m); d.position(ini) }
    }
}

// Both the player and the list that checks the next episode use this factory, so they agree on
// what can be played.
@UnstableApi
open class FabricaRender(ctx: Context, private val semDolby: Boolean) : DefaultRenderersFactory(ctx) {
    override fun buildVideoRenderers(
        context: Context, extensionRendererMode: Int, mediaCodecSelector: MediaCodecSelector,
        enableDecoderFallback: Boolean, eventHandler: android.os.Handler,
        eventListener: VideoRendererEventListener, allowedVideoJoiningTimeMs: Long, out: ArrayList<Renderer>
    ) {
        super.buildVideoRenderers(context, extensionRendererMode, mediaCodecSelector, enableDecoderFallback,
            eventHandler, eventListener, allowedVideoJoiningTimeMs, out)
        if (!semDolby) return
        val i = out.indexOfFirst { it is MediaCodecVideoRenderer }
        if (i < 0) return
        out[i] = VideoBase(MediaCodecVideoRenderer.Builder(context)
            .setCodecAdapterFactory(codecAdapterFactory)
            .setMediaCodecSelector(mediaCodecSelector)
            .setAllowedJoiningTimeMs(allowedVideoJoiningTimeMs)
            .setEnableDecoderFallback(enableDecoderFallback)
            .setEventHandler(eventHandler)
            .setEventListener(eventListener)
            .setMaxDroppedFramesToNotify(MAX_DROPPED_VIDEO_FRAME_COUNT_TO_NOTIFY))
    }

    // Casa (2026-12-15): MPEG audio layer 1/2 (the MP2 of Rai and most Italian DVB channels) never goes to
    // the Amlogic hardware decoder. On the Mi Box c2.amlogic.audio.decoder.mp2 lost frame sync on Rai 1 and
    // reported a new sample rate / channel count every 50 ms (11025, 32000, 44100, 48000 Hz, mono/stereo):
    // a new AudioTrack each time, heard as screeching, then the stall the owner saw while zapping (and the
    // likely cause of the earlier 4003 on Rai 1). With no hardware decoder left, the FFmpeg renderer
    // (extension mode ON, after MediaCodec) decodes MP2 in software, which is cheap for MP2.
    override fun buildAudioRenderers(
        context: Context, extensionRendererMode: Int, mediaCodecSelector: MediaCodecSelector,
        enableDecoderFallback: Boolean, audioSink: androidx.media3.exoplayer.audio.AudioSink,
        eventHandler: android.os.Handler,
        eventListener: androidx.media3.exoplayer.audio.AudioRendererEventListener, out: ArrayList<Renderer>
    ) {
        val semMp2Amlogic = MediaCodecSelector { mime, seguro, tunel ->
            val lista = mediaCodecSelector.getDecoderInfos(mime, seguro, tunel)
            if (mime == MimeTypes.AUDIO_MPEG_L2 || mime == MimeTypes.AUDIO_MPEG_L1)
                lista.filterNot { it.name.startsWith("c2.amlogic.") || it.name.startsWith("OMX.amlogic.") }
            else lista
        }
        super.buildAudioRenderers(context, extensionRendererMode, semMp2Amlogic, enableDecoderFallback,
            audioSink, eventHandler, eventListener, out)
    }

    // Casa (2026-12-18): the ASS/SSA tracks of MKV files reach the text renderer as raw events and are drawn by
    // libass there (AssLegenda.decodificadores), so only the track on screen is drawn, at the moment it is shown.
    // Raw (non-cue) text needs Media3's legacy decoding path; every other format keeps Media3's own decoders.
    @Suppress("DEPRECATION")
    override fun buildTextRenderers(
        context: Context, output: androidx.media3.exoplayer.text.TextOutput, outputLooper: android.os.Looper,
        extensionRendererMode: Int, out: ArrayList<Renderer>
    ) {
        out.add(androidx.media3.exoplayer.text.TextRenderer(output, outputLooper, AssLegenda.decodificadores())
            .apply { experimentalSetLegacyDecodingEnabled(true) })
    }
}
