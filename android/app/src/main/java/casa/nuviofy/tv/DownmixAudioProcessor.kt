package casa.nuviofy.tv

import androidx.media3.common.C
import androidx.media3.common.audio.AudioProcessor
import androidx.media3.common.audio.BaseAudioProcessor
import androidx.media3.common.util.UnstableApi
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.abs
import kotlin.math.tanh

// Casa (2026-12-16): "Convert audio to stereo" (Settings, Android only), asked on Reddit by Historical_Ice_6826.
// Surround PCM (3, 4, 5, 6 or 8 channels, Android/WAVE order) is mixed down to two channels in the app, before the
// GanhoAudioProcessor boost, so TV speakers, headphones and soundbars get the dialogue of the centre channel
// instead of whatever the platform mixer or the TV does with a 5.1 stream. The sink that uses it is built without
// passthrough (NvPlayer.criarRecursos), otherwise AC-3/E-AC-3/DTS would go out as bitstream and never reach here.
//
// Coefficients are the usual ITU ones: fronts 1, centre and surrounds 0.707 (-3 dB), LFE left out. Like mpv and
// Kodi by default the sum is not normalised (a normalised 5.1 mix is about 8 dB quieter); peaks above 0.8 of
// full scale go through a soft knee instead of clipping hard.
@androidx.annotation.OptIn(UnstableApi::class)
class DownmixAudioProcessor : BaseAudioProcessor() {
    private var matriz = FloatArray(0)   // [canal * 2 + saida]

    override fun onConfigure(inputAudioFormat: AudioProcessor.AudioFormat): AudioProcessor.AudioFormat {
        val enc = inputAudioFormat.encoding
        if (enc != C.ENCODING_PCM_16BIT && enc != C.ENCODING_PCM_FLOAT) return AudioProcessor.AudioFormat.NOT_SET
        val m = coeficientes(inputAudioFormat.channelCount) ?: return AudioProcessor.AudioFormat.NOT_SET
        matriz = m
        return AudioProcessor.AudioFormat(inputAudioFormat.sampleRate, 2, enc)
    }

    override fun queueInput(inputBuffer: ByteBuffer) {
        val canais = inputAudioFormat.channelCount
        val float = inputAudioFormat.encoding == C.ENCODING_PCM_FLOAT
        val bytesAmostra = if (float) 4 else 2
        val quadros = inputBuffer.remaining() / (canais * bytesAmostra)
        // A partial frame cannot be mixed; it is dropped with the rest so the sink never stalls on it.
        if (quadros == 0) { inputBuffer.position(inputBuffer.limit()); return }
        val out = replaceOutputBuffer(quadros * 2 * bytesAmostra)
        val src = inputBuffer.duplicate().order(ByteOrder.nativeOrder())
        val m = matriz
        for (q in 0 until quadros) {
            var l = 0f
            var r = 0f
            for (c in 0 until canais) {
                val v = if (float) src.float else src.short / 32768f
                l += v * m[c * 2]
                r += v * m[c * 2 + 1]
            }
            l = joelho(l); r = joelho(r)
            if (float) { out.putFloat(l); out.putFloat(r) }
            else { out.putShort(pcm16(l)); out.putShort(pcm16(r)) }
        }
        inputBuffer.position(inputBuffer.limit())
        out.flip()
    }

    companion object {
        private const val K = 0.7071f
        private const val LIMIAR = 0.8f

        // null = nothing to do (mono, stereo) or a layout we do not know: the processor stays inactive.
        // 6.1 is left out on purpose: FFmpeg sends FL FR FC LFE BC SL SR, Android's mask FL FR FC LFE BL BR BC,
        // and nothing tells which one a buffer uses.
        fun coeficientes(canais: Int): FloatArray? {
            // Per input channel: left gain, right gain.
            val fl = floatArrayOf(1f, 0f); val fr = floatArrayOf(0f, 1f); val fc = floatArrayOf(K, K)
            val lfe = floatArrayOf(0f, 0f); val bl = floatArrayOf(K, 0f); val br = floatArrayOf(0f, K)
            val linhas = when (canais) {
                3 -> arrayOf(fl, fr, fc)
                4 -> arrayOf(fl, fr, bl, br)
                5 -> arrayOf(fl, fr, fc, bl, br)
                6 -> arrayOf(fl, fr, fc, lfe, bl, br)
                8 -> arrayOf(fl, fr, fc, lfe, bl, br, bl, br)      // 7.1: backs, then sides, same weight
                else -> return null
            }
            val m = FloatArray(canais * 2)
            for (c in 0 until canais) { m[c * 2] = linhas[c][0]; m[c * 2 + 1] = linhas[c][1] }
            return m
        }

        // Soft knee above LIMIAR: never past full scale, and unchanged below it.
        fun joelho(x: Float): Float {
            val a = abs(x)
            if (a <= LIMIAR) return x
            val y = LIMIAR + (1f - LIMIAR) * tanh((a - LIMIAR) / (1f - LIMIAR))
            return if (x < 0) -y else y
        }

        fun pcm16(x: Float): Short = (x * 32767f).toInt().coerceIn(-32768, 32767).toShort()
    }
}
