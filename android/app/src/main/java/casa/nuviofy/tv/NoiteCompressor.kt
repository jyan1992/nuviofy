package casa.nuviofy.tv

import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.log10
import kotlin.math.pow

// Casa (2026-12-18): R8 (Reddit, "night mode"), PREPARED, NOT WIRED TO ANY SETTING YET. A night mode on a TV is a
// dynamic range compressor: explosions come down, dialogue comes up, so the film can be watched at low volume.
// It runs inside GanhoAudioProcessor on the decoded PCM, so like the 100-200% boost it only exists while the audio
// is PCM (passthrough/bitstream never reaches the app: the AV receiver's own night mode applies there).
//
// Feed-forward compressor with one detector for all channels of a frame (linked stereo/5.1: the image does not
// wander), peak envelope with fast attack and slow release, soft knee, then make-up gain and the same tanh soft
// limiter as GanhoMath above -1 dBFS. The gain is computed once every BLOCO frames (log10/pow per sample would cost
// too much on a 2 GB box at 48 kHz x 6 channels) and interpolated linearly in between, so it never steps.
class NoiteCompressor {
    // Settings of the "medium" night mode of most AV receivers.
    private val limiarDb = -28f      // compression starts here (dBFS of the peak envelope)
    private val razao = 4f           // 4:1 above the threshold
    private val joelhoDb = 8f        // soft knee width
    private val compensacaoDb = 10f  // make-up: quiet dialogue comes up by this much
    private val ataqueMs = 5f
    private val soltaMs = 250f

    private var taxa = 0
    private var aAtaque = 0f
    private var aSolta = 0f
    private var envelope = 0f
    private var ganhoAtual = 1f
    private var ganhoAlvo = 1f
    private var passoGanho = 0f
    private var resta = 0

    fun configurar(taxaHz: Int) {
        if (taxaHz <= 0) return
        taxa = taxaHz
        aAtaque = exp(-1f / (ataqueMs * 0.001f * taxaHz))
        aSolta = exp(-1f / (soltaMs * 0.001f * taxaHz))
        zerar()
    }

    fun zerar() {
        envelope = 0f; ganhoAtual = 1f; ganhoAlvo = 1f; passoGanho = 0f; resta = 0
    }

    // Static curve: output gain in dB for an envelope level in dB (before make-up).
    fun ganhoCurvaDb(nivelDb: Float): Float {
        val acima = nivelDb - limiarDb
        val r = 1f / razao - 1f
        return when {
            2f * acima < -joelhoDb -> 0f
            2f * acima > joelhoDb -> acima * r
            else -> { val k = acima + joelhoDb / 2f; r * k * k / (2f * joelhoDb) }
        }
    }

    // Processes one interleaved frame in place (normalized samples, -1..1). Returns nothing: quadro is modified.
    fun quadro(quadro: FloatArray, canais: Int) {
        if (taxa <= 0) return
        var pico = 0f
        for (c in 0 until canais) { val a = abs(quadro[c]); if (a > pico) pico = a }
        envelope = if (pico > envelope) aAtaque * envelope + (1f - aAtaque) * pico
                   else aSolta * envelope + (1f - aSolta) * pico
        if (resta <= 0) {
            val nivelDb = if (envelope < 1e-6f) -120f else 20f * log10(envelope)
            ganhoAlvo = 10f.pow((ganhoCurvaDb(nivelDb) + compensacaoDb) / 20f)
            passoGanho = (ganhoAlvo - ganhoAtual) / BLOCO
            resta = BLOCO
        }
        ganhoAtual += passoGanho
        resta--
        for (c in 0 until canais) quadro[c] = GanhoMath.limitar(quadro[c] * ganhoAtual)
    }

    companion object { const val BLOCO = 32 }
}
