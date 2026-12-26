package casa.nuviofy.tv

import androidx.media3.common.C
import androidx.media3.common.Format
import androidx.media3.common.MimeTypes
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.audio.AudioSink
import androidx.media3.exoplayer.audio.ForwardingAudioSink
import java.nio.ByteBuffer

// F06: o AudioSink de sempre (DefaultAudioSink do DefaultRenderersFactory) com
// uma escuta na ENTRADA. handleBuffer traz o tempo de midia de cada buffer,
// coisa que o AudioProcessor/TeeAudioProcessor do Media3 1.8 nao da.
// Non-normal speed requires decoded PCM so Sonic can change the audio clock.
@androidx.annotation.OptIn(UnstableApi::class)
class AudioSyncSink(sink: AudioSink, private val tap: AudioSyncTap,
                    private val forcePcm: () -> Boolean = { false },
                    private val aoVivo: () -> Boolean = { false },
                    private val ctx: android.content.Context? = null) : ForwardingAudioSink(sink) {
    companion object {
        // Casa (2026-12-17): last measured live drift (ms) and big timestamp jumps, for the per-minute log line.
        @Volatile @JvmStatic var derivaMs = 0L
        @Volatile @JvmStatic var saltos = 0
        private const val FILA = 512            // ~12 s of 1024-frame buffers; the sink holds well under 1 s
        private const val SALTO_US = 200_000L   // same threshold DefaultAudioSink uses for a discontinuity
    }

    // Casa (2026-12-17): LIVE CLOCK DRIFT (B14, owner: "on live TV the audio offset seems to change nothing").
    // Some IPTV channels carry slightly more audio samples than their timestamps cover (measured on the Mi Box:
    // ~1.2 ms per second). DefaultAudioSink plays samples back to back and only re-anchors to the timestamps when
    // the error passes 200 ms, so lip sync slid from 0 to ~230 ms and snapped back every ~3 minutes, and no fixed
    // offset could be right. On live channels the inner sink now gets a timestamp continuous with the samples it
    // already has (so it never re-anchors), and the error of each buffer is added back to the position when THAT
    // buffer is playing: the video follows the stream's own timestamps continuously. Films are untouched.
    private var vivo = false
    private var bytesQuadro = 0
    private var hz = 0
    private var baseUs = Long.MIN_VALUE      // inner-sink time of the first frame since the last reset
    private var quadros = 0L                 // input frames handed over since baseUs
    private var ultBuf: ByteBuffer? = null
    private var ultPts = Long.MIN_VALUE
    private var ultPassado = 0L
    private var pendente = false             // the last call returned false: the next one may be a retry
    private var ultErro = 0L
    private val filaT = LongArray(FILA)      // inner-sink start time of each buffer
    private val filaE = LongArray(FILA)      // stream timestamp minus that time
    private val filaS = BooleanArray(FILA)   // the error jumped here (real discontinuity)
    private var filaN = 0
    private var filaFim = 0                  // next write slot
    private var lidoT = Long.MIN_VALUE       // entry last applied by getCurrentPositionUs
    private var listenerExterno: AudioSink.Listener? = null

    private fun zerarDeriva() {
        baseUs = Long.MIN_VALUE; quadros = 0L; ultBuf = null; ultPts = Long.MIN_VALUE; pendente = false
        ultErro = 0L; filaN = 0; filaFim = 0; lidoT = Long.MIN_VALUE; derivaMs = 0L
    }

    override fun setListener(listener: AudioSink.Listener) {
        listenerExterno = listener
        super.setListener(listener)
    }
    override fun supportsFormat(format: Format): Boolean =
        getFormatSupport(format) != AudioSink.SINK_FORMAT_UNSUPPORTED

    override fun getFormatSupport(format: Format): Int =
        if (forcePcm() && format.sampleMimeType != MimeTypes.AUDIO_RAW)
            AudioSink.SINK_FORMAT_UNSUPPORTED
        else super.getFormatSupport(format)

    override fun getFormatOffloadSupport(format: Format): androidx.media3.exoplayer.audio.AudioOffloadSupport =
        if (forcePcm()) androidx.media3.exoplayer.audio.AudioOffloadSupport.DEFAULT_UNSUPPORTED
        else super.getFormatOffloadSupport(format)

    override fun configure(inputFormat: Format, specifiedBufferSize: Int, outputChannels: IntArray?) {
        val pcm = MimeTypes.AUDIO_RAW == inputFormat.sampleMimeType
        val enc = when (inputFormat.pcmEncoding) {
            C.ENCODING_PCM_16BIT -> AudioSyncTap.ENC_PCM16
            C.ENCODING_PCM_FLOAT -> AudioSyncTap.ENC_FLOAT
            C.ENCODING_PCM_8BIT -> AudioSyncTap.ENC_PCM8
            C.ENCODING_PCM_24BIT -> AudioSyncTap.ENC_PCM24
            C.ENCODING_PCM_32BIT -> AudioSyncTap.ENC_PCM32
            else -> 0
        }
        tap.configurar(pcm, enc, inputFormat.channelCount, inputFormat.sampleRate)
        tap.codificado = if (pcm) 0 else 1   // Casa (2026-12-19): see AudioSyncTap.codificado
        // Casa (2026-12-17): live drift. A new format continues the same inner-sink timeline (a new AudioTrack
        // starts at the timestamp we hand it, which is that continuation).
        // Casa (18/12/2026): channelCount > 0 too, or bytesQuadro is 0 and handleBuffer divides by zero.
        val novoVivo = pcm && enc != 0 && inputFormat.sampleRate > 0 && inputFormat.channelCount > 0 && aoVivo()   // films never reach the line below
        val novoBytes = if (novoVivo) androidx.media3.common.util.Util.getPcmFrameSize(inputFormat.pcmEncoding, inputFormat.channelCount) else 0
        if (novoVivo && vivo && baseUs != Long.MIN_VALUE && hz > 0) {
            baseUs += quadros * 1_000_000L / hz; quadros = 0L
        } else if (novoVivo != vivo) zerarDeriva()
        vivo = novoVivo; bytesQuadro = novoBytes; hz = inputFormat.sampleRate
        super.configure(inputFormat, specifiedBufferSize, outputChannels)
    }

    // Casa (2026-12-18): GitHub #14 (Shield, DTS 5.1 passthrough, "Frame rate: always"). The HDMI mode change
    // to 23.976 Hz kills the passthrough AudioTrack (write returns ERROR_DEAD_OBJECT, -6). Media3 1.8 then drops
    // to PCM-only capabilities "until they adjust back by themselves" (DefaultAudioSink.writeBuffer), but that
    // only happens on the next HDMI plug broadcast or route change, and the mode change was already over: the
    // rest of the episode was decoded by FFmpeg and sent as PCM. A few seconds after such an error, once the
    // HDMI link has settled, the capabilities are read again by touching the preferred device (on a TV Media3
    // reads the same direct-playback list whatever the device; only a change of value triggers the read).
    // If the TV takes passthrough again, the track is re-selected with the platform passthrough renderer.
    private var releituras = longArrayOf()
    private fun agendarReleitura() {
        val t = android.os.SystemClock.elapsedRealtime()
        releituras = longArrayOf(t + 3_000L, t + 8_000L)
    }
    private fun talvezReler() {
        if (releituras.isEmpty() || ctx == null) return
        val t = android.os.SystemClock.elapsedRealtime()
        if (t < releituras[0]) return
        releituras = releituras.copyOfRange(1, releituras.size)
        if (forcePcm()) return
        try {
            val am = ctx.getSystemService(android.content.Context.AUDIO_SERVICE) as? android.media.AudioManager ?: return
            val hdmi = am.getDevices(android.media.AudioManager.GET_DEVICES_OUTPUTS).firstOrNull {
                it.type == android.media.AudioDeviceInfo.TYPE_HDMI || it.type == android.media.AudioDeviceInfo.TYPE_HDMI_ARC ||
                    it.type == 29 /* TYPE_HDMI_EARC, API 31 */
            } ?: return
            super.setPreferredDevice(hdmi)
            super.setPreferredDevice(null)
            try { NvPlayer.nativeAudioLog("passthrough: capacidades relidas depois do erro do AudioTrack") } catch (_: UnsatisfiedLinkError) {}
        } catch (e: Exception) {
            android.util.Log.w("nuvio", "[audio] releitura das capacidades: $e")
        }
    }

    override fun handleBuffer(buffer: ByteBuffer, presentationTimeUs: Long, encodedAccessUnitCount: Int): Boolean {
        talvezReler()
        try { return handleBufferInterno(buffer, presentationTimeUs, encodedAccessUnitCount) }
        catch (e: AudioSink.WriteException) {
            val mime = e.format?.sampleMimeType
            if (e.isRecoverable && mime != null && mime != MimeTypes.AUDIO_RAW && !forcePcm()) agendarReleitura()
            throw e
        }
    }

    private fun handleBufferInterno(buffer: ByteBuffer, presentationTimeUs: Long, encodedAccessUnitCount: Int): Boolean {
        tap.buffer(buffer, presentationTimeUs)
        if (!vivo) return super.handleBuffer(buffer, presentationTimeUs, encodedAccessUnitCount)
        // The SAME buffer comes back until the sink has taken it: count it and pick its timestamp once.
        // A retry is only a call after `false` with the same buffer (decoders reuse instances, timestamps can repeat).
        if (!(pendente && buffer === ultBuf && presentationTimeUs == ultPts)) {
            ultBuf = buffer; ultPts = presentationTimeUs
            val n = buffer.remaining() / bytesQuadro
            if (n <= 0) { pendente = false; return super.handleBuffer(buffer, presentationTimeUs, encodedAccessUnitCount) }
            if (baseUs == Long.MIN_VALUE) { baseUs = presentationTimeUs; quadros = 0L; ultErro = 0L }
            val esperado = baseUs + quadros * 1_000_000L / hz
            val erro = presentationTimeUs - esperado
            val salto = kotlin.math.abs(erro - ultErro) > SALTO_US
            if (salto) saltos++
            ultErro = erro; derivaMs = erro / 1000
            filaT[filaFim] = esperado; filaE[filaFim] = erro; filaS[filaFim] = salto
            filaFim = (filaFim + 1) % FILA; if (filaN < FILA) filaN++
            quadros += n
            ultPassado = esperado
        }
        val ok = super.handleBuffer(buffer, ultPassado, encodedAccessUnitCount)
        pendente = !ok
        return ok
    }

    // Error of the buffer the inner sink is playing at `p` (its own time): the newest entry that starts at or
    // before p. Entries are in increasing inner-sink time, because on live the inner sink never re-anchors.
    private fun erroEm(p: Long): Long {
        var i = (filaFim - 1 + FILA) % FILA
        for (k in 0 until filaN) {
            if (filaT[i] <= p) {
                if (filaT[i] != lidoT) {
                    // A real jump reaching the speaker: let the renderer accept a backward step, as the stock
                    // sink does when it re-anchors.
                    var j = i; var c = k
                    while (c < filaN && filaT[j] > lidoT) { if (filaS[j] && lidoT != Long.MIN_VALUE) { listenerExterno?.onPositionDiscontinuity(); break }; j = (j - 1 + FILA) % FILA; c++ }
                    lidoT = filaT[i]
                }
                return filaE[i]
            }
            i = (i - 1 + FILA) % FILA
        }
        return filaE[(filaFim - filaN + FILA) % FILA]   // before the oldest kept entry: its error
    }

    // Casa: sincronia do audio (NvPlayer.audioAtraso). O relogio adiantado faz o
    // video mostrar quadros mais a frente, entao o som sai depois da imagem.
    override fun getCurrentPositionUs(sourceEnded: Boolean): Long {
        var p = super.getCurrentPositionUs(sourceEnded)
        if (p == AudioSink.CURRENT_POSITION_NOT_SET) return p
        if (vivo && filaN > 0) p = maxOf(0L, p + erroEm(p))   // Casa (2026-12-17): live drift, see above
        val d = NvPlayer.audioAtrasoUs
        if (d == 0L) return p
        return maxOf(0L, p + d)
    }

    override fun flush() {
        tap.descontinuidade()
        zerarDeriva()
        super.flush()
    }

    override fun reset() {
        releituras = longArrayOf()   // Casa (2026-12-18): GitHub #14, a pending re-read belongs to the old item
        zerarDeriva()
        super.reset()
    }
}
