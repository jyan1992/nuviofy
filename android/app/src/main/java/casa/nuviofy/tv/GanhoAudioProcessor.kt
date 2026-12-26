package casa.nuviofy.tv

import androidx.media3.common.C
import androidx.media3.common.audio.AudioProcessor
import androidx.media3.common.audio.BaseAudioProcessor
import androidx.media3.common.util.UnstableApi
import java.nio.ByteBuffer
import java.nio.ByteOrder

// F07 (1.8): the 100..200% volume as a Media3 AudioProcessor in the audio
// sink (NvPlayer: DefaultRenderersFactory.buildAudioSink). A processor and not
// LoudnessEnhancer: it works for every PCM output and with the FFmpeg decoder,
// needs no audio session effect support from the TV, and its math is testable
// (GanhoMath). DefaultAudioSink hands processors 16-bit or float PCM; anything
// else leaves it inactive. Passthrough/offload never reaches processors: the
// boost is then unavailable; the sink-input format (F06 AudioSyncSink -> nativeAudioEstado) tells C.
//
// The gain is a volatile read per buffer: changes apply live, no reconfigure.
@androidx.annotation.OptIn(UnstableApi::class)
class GanhoAudioProcessor : BaseAudioProcessor() {
    @Volatile var ganho = 1f
    // Casa (2026-12-18): R8 night mode (NoiteCompressor), prepared and off: nothing sets it yet.
    @Volatile var noite = false
    private val compressor = NoiteCompressor()
    private var noiteAntes = false
    private var quadroNoite = FloatArray(8)

    override fun onConfigure(inputAudioFormat: AudioProcessor.AudioFormat): AudioProcessor.AudioFormat =
        if (inputAudioFormat.encoding == C.ENCODING_PCM_16BIT || inputAudioFormat.encoding == C.ENCODING_PCM_FLOAT) {
            compressor.configurar(inputAudioFormat.sampleRate)
            if (quadroNoite.size < inputAudioFormat.channelCount) quadroNoite = FloatArray(inputAudioFormat.channelCount)
            inputAudioFormat
        } else AudioProcessor.AudioFormat.NOT_SET

    // A seek or a new stream must not inherit the envelope of the old position.
    override fun onFlush() { compressor.zerar() }
    override fun onReset() { compressor.zerar() }

    override fun queueInput(inputBuffer: ByteBuffer) {
        val n = inputBuffer.remaining()
        if (n == 0) return
        val out = replaceOutputBuffer(n)
        val g = ganho
        val src = inputBuffer.duplicate().order(ByteOrder.nativeOrder())
        val n16 = inputAudioFormat.encoding == C.ENCODING_PCM_16BIT
        val ch = inputAudioFormat.channelCount
        val liga = noite
        if (liga != noiteAntes) { noiteAntes = liga; compressor.zerar() }
        if (liga && ch > 0) {
            // Night mode: compress first, then the 100-200% boost (both soft-limited, never a hard clip).
            val q = quadroNoite
            val tam = if (n16) 2 else 4
            while (src.remaining() >= tam * ch) {
                for (c in 0 until ch) q[c] = if (n16) src.short / 32768f else src.float
                compressor.quadro(q, ch)
                for (c in 0 until ch) {
                    val y = GanhoMath.amostra(q[c], g)
                    if (n16) out.putShort(Math.round(y * 32768f).coerceIn(-32768, 32767).toShort()) else out.putFloat(y)
                }
            }
        } else if (g <= 1f) {
            out.put(src)
        } else if (inputAudioFormat.encoding == C.ENCODING_PCM_16BIT) {
            while (src.remaining() >= 2) out.putShort(GanhoMath.pcm16(src.short, g))
        } else {
            while (src.remaining() >= 4) out.putFloat(GanhoMath.amostra(src.float, g))
        }
        inputBuffer.position(inputBuffer.limit())
        out.flip()
    }
}
