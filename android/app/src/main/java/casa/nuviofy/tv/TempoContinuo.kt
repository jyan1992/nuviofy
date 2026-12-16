package casa.nuviofy.tv

import android.net.Uri
import android.util.Log
import androidx.media3.common.C
import androidx.media3.common.util.UnstableApi
import androidx.media3.extractor.DefaultExtractorsFactory
import androidx.media3.extractor.Extractor
import androidx.media3.extractor.ExtractorOutput
import androidx.media3.extractor.ExtractorsFactory
import androidx.media3.extractor.TrackOutput
import kotlin.math.abs

// Casa (2026-12-12): CLOCK JUMPS INSIDE A TV STREAM. A provider's archive is glued together from
// pieces, and the recorder restarts its clock (PTS) at some point of the day: on the Mi Box a
// catch-up programme froze for good 4.9 s in, because the next picture was stamped 88 minutes
// "earlier" and the player dropped everything after it. A live channel does the same when the
// source behind it changes. HLS announces these jumps; a plain .ts over HTTP does not, and Media3
// trusts the stamps. Here the stamps are made continuous before the player sees them.
//
// All the tracks share one list of corrections, so sound and picture stay together: around the jump
// the two are interleaved, and each sample takes the correction that lands it next to what was
// just read. Only for channels: a film or an episode has a clock of its own and can be seeked.
@UnstableApi
class TempoContinuoFactory : ExtractorsFactory {
    // Casa (2026-12-15): zapping speed. A live TS joined mid-stream often starts with non-IDR keyframes; without this
    // flag Media3 waits for the next IDR (up to a GOP, 1-2 s) before the first picture. Only channels use this factory.
    private val base = DefaultExtractorsFactory().setTsExtractorFlags(
        androidx.media3.extractor.ts.DefaultTsPayloadReaderFactory.FLAG_ALLOW_NON_IDR_KEYFRAMES)
    override fun createExtractors(): Array<Extractor> = embrulhar(base.createExtractors())
    override fun createExtractors(uri: Uri, responseHeaders: Map<String, List<String>>): Array<Extractor> =
        embrulhar(base.createExtractors(uri, responseHeaders))
    private fun embrulhar(v: Array<Extractor>): Array<Extractor> = Array(v.size) { TempoContinuo(v[it]) }

    companion object {
        // Xtream paths: /timeshift/user/pass/min/start/id.ts and /live/user/pass/id.ts.
        fun serve(uri: Uri): Boolean {
            val p = uri.path ?: return false
            // Casa (2026-12-15): Dispatcharr's direct TS proxy (/proxy/ts/stream/<uuid>) has no .ts suffix.
            if (p.contains("/proxy/ts/")) return true
            return p.endsWith(".ts", true) && (p.contains("/timeshift/") || p.contains("/live/"))
        }
    }
}

@UnstableApi
private class TempoContinuo(private val base: Extractor) : Extractor by base {
    private val correcoes = ArrayList<Long>().apply { add(0L) }
    private var ultimo = C.TIME_UNSET          // furthest corrected time handed over so far

    override fun init(output: ExtractorOutput) = base.init(object : ExtractorOutput by output {
        private val faixas = HashMap<Int, TrackOutput>()
        // The same id must give the same object, as the real output does.
        override fun track(id: Int, type: Int): TrackOutput = faixas.getOrPut(id) {
            val t = output.track(id, type)
            val guia = type == C.TRACK_TYPE_VIDEO || type == C.TRACK_TYPE_AUDIO
            object : TrackOutput by t {
                override fun durationUs(durationUs: Long) = t.durationUs(durationUs)
                override fun sampleMetadata(timeUs: Long, flags: Int, size: Int, offset: Int,
                                            cryptoData: TrackOutput.CryptoData?) =
                    t.sampleMetadata(corrigir(timeUs, guia), flags, size, offset, cryptoData)
            }
        }
    })

    override fun seek(position: Long, timeUs: Long) {
        base.seek(position, timeUs)
        correcoes.clear(); correcoes.add(0L)
        ultimo = C.TIME_UNSET
    }

    // `guia`: only sound and picture may declare a jump; subtitles and data have long silences.
    private fun corrigir(t: Long, guia: Boolean): Long {
        val ref = ultimo
        if (ref == C.TIME_UNSET) { if (guia) ultimo = t; return t }
        var fora = t - correcoes.last()
        for (i in correcoes.indices.reversed()) {
            val c = t - correcoes[i]
            if (abs(c - ref) <= SALTO_US) { fora = c; if (guia && c > ref) ultimo = c; return fora }
        }
        if (!guia) return fora
        fora = ref + EMENDA_US
        correcoes.add(t - fora)
        if (correcoes.size > 4) correcoes.removeAt(0)
        ultimo = fora
        Log.i("NvPlayer", "[tempo] salto de ${(t - ref) / 1000000} s no relogio do canal: emendado")
        return fora
    }

    private companion object {
        const val SALTO_US = 5_000_000L
        const val EMENDA_US = 40_000L
    }
}
