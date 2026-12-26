package casa.nuviofy.tv

import java.nio.ByteBuffer

// SUBTITLE SYNC BY AUDIO (F06, 1.8): copies the DECODED PCM that ExoPlayer hands to the
// AudioSink, as mono 16 kHz int16 with the media time of the first sample, to the C side
// (src/audsync.c). Pure Kotlin (no androidx): tests/audiosync_android.py runs this class
// on the JVM with synthetic buffers.
//
// RULES
//  * It only copies while `ligado` (the C turns it on through escolher(3, 1) when the person
//    asks for "By audio"); when off it costs one @Volatile read per buffer.
//  * It does not allocate per buffer: it reads the ByteBuffer by absolute index (the player's
//    buffer position and limit stay intact) and writes into a fixed ShortArray.
//  * Encoded format (passthrough AC3/E-AC3/DTS/TrueHD or offload) never arrives here as PCM:
//    `configurar(pcm = false)` reports BITSTREAM and nothing is copied. The tap does NOT
//    turn off passthrough/offload to get the audio.
//  * Mixes all channels (average) and resamples by box average (fractional phase): enough to
//    detect speech, not to listen.
class AudioSyncTap(
    private val entrega: (ShortArray, Int, Long) -> Unit,
    private val estado: (Int) -> Unit,
) {
    companion object {
        const val FMT_NENHUM = 0
        const val FMT_PCM = 1
        const val FMT_BITSTREAM = 2
        const val ENC_PCM8 = 1
        const val ENC_PCM16 = 2
        const val ENC_PCM24 = 3
        const val ENC_PCM32 = 4
        const val ENC_FLOAT = 5
        const val SAIDA_HZ = 16000
        const val CAPACIDADE = 2048       // == jshort b[2048] em video_android.c
    }

    @Volatile var ligado = false
    private val saida = ShortArray(CAPACIDADE)
    private var pcm = false
    // Casa (2026-12-19): what the sink was last configured with: 0 decoded PCM, 1 encoded stream (AC-3, E-AC-3,
    // DTS... passthrough), -1 not known yet (no configure since the player or the last reload started).
    // Read by NvPlayer.velocidade: only with 0 can the speed change without the stop/prepare.
    @Volatile var codificado = -1
    private var codificacao = 0
    private var canais = 0
    private var taxa = 0
    private var bytesQuadro = 0
    // reamostragem: soma/contagem da amostra de saida em curso e a fase
    private var soma = 0.0
    private var conta = 0
    private var fase = 0L
    private var ptsCaixa = 0L        // media time of the first input frame of the current box
    private var ultimoPts = Long.MIN_VALUE
    private var ultimoBuffer: ByteBuffer? = null

    // Fio de reproducao (AudioSink.configure). Formato sem PCM = bitstream.
    fun configurar(ehPcm: Boolean, enc: Int, nCanais: Int, hz: Int) {
        val bps = when (enc) { ENC_PCM8 -> 1; ENC_PCM16 -> 2; ENC_PCM24 -> 3; ENC_PCM32, ENC_FLOAT -> 4; else -> 0 }
        pcm = ehPcm && bps > 0 && nCanais > 0 && hz > 0
        codificacao = enc; canais = nCanais; taxa = hz; bytesQuadro = bps * nCanais
        descontinuidade()
        estado(if (pcm) FMT_PCM else if (ehPcm) FMT_NENHUM else FMT_BITSTREAM)
    }

    // flush/seek: a proxima amostra nao continua a anterior.
    fun descontinuidade() {
        soma = 0.0; conta = 0; fase = 0L
        ultimoPts = Long.MIN_VALUE; ultimoBuffer = null
    }

    fun encerrar() {
        pcm = false
        descontinuidade()
        estado(FMT_NENHUM)
    }

    // Android PCM is little-endian (ENCODING_PCM_*). It reads byte by byte so it does not depend
    // on or change the player buffer's ByteOrder.
    private fun u8(b: ByteBuffer, i: Int) = b.get(i).toInt() and 0xff
    private fun le32(b: ByteBuffer, i: Int) = u8(b, i) or (u8(b, i + 1) shl 8) or (u8(b, i + 2) shl 16) or (b.get(i + 3).toInt() shl 24)
    private fun amostra(b: ByteBuffer, i: Int): Double = when (codificacao) {
        ENC_PCM16 -> (u8(b, i) or (b.get(i + 1).toInt() shl 8)) / 32768.0
        ENC_FLOAT -> java.lang.Float.intBitsToFloat(le32(b, i)).toDouble()
        ENC_PCM8 -> (u8(b, i) - 128) / 128.0
        ENC_PCM24 -> (u8(b, i) or (u8(b, i + 1) shl 8) or (b.get(i + 2).toInt() shl 16)) / 8388608.0
        ENC_PCM32 -> le32(b, i) / 2147483648.0
        else -> 0.0
    }

    // AudioSink.handleBuffer: the SAME buffer comes back until the sink has consumed it entirely;
    // only the first sight of each (buffer, pts) is copied.
    fun buffer(b: ByteBuffer, ptsUs: Long) {
        if (!ligado || !pcm || taxa <= 0) return
        if (b === ultimoBuffer && ptsUs == ultimoPts) return
        ultimoBuffer = b; ultimoPts = ptsUs
        val ini = b.position()
        val quadros = (b.limit() - ini) / bytesQuadro
        var n = 0
        var ptsSaida = 0L
        for (q in 0 until quadros) {
            val base = ini + q * bytesQuadro
            var m = 0.0
            for (c in 0 until canais) m += amostra(b, base + c * (bytesQuadro / canais))
            if (conta == 0) ptsCaixa = ptsUs + (q.toLong() * 1_000_000L) / taxa
            soma += m / canais; conta++
            fase += SAIDA_HZ
            if (fase >= taxa) {
                fase -= taxa
                if (n == 0) ptsSaida = ptsCaixa
                val v = (soma / conta * 32767.0).coerceIn(-32768.0, 32767.0)
                saida[n++] = v.toInt().toShort()
                soma = 0.0; conta = 0
                if (n == CAPACIDADE) { entrega(saida, n, ptsSaida); n = 0 }
            }
        }
        if (n > 0) entrega(saida, n, ptsSaida)
    }
}
