package casa.nuviofy.tv

import android.net.Uri
import android.util.Log
import androidx.media3.common.C
import androidx.media3.common.util.UnstableApi
import androidx.media3.datasource.DataSource
import androidx.media3.datasource.DataSpec
import androidx.media3.datasource.TransferListener
import java.io.IOException
import java.io.InterruptedIOException

// Casa (2026-12-12): A PANEL'S RECORDING, FROM THE RIGHT SECOND. /timeshift/ starts on the minute, and a Range inside the
// file lands on a whole minute too: Media3's seek kept asking, one connection a second, and the picture never came back
// (Mi Box, Canale 5). So the seconds are read and dropped here, counted on the stream's own clock (PCR); core sends them
// as "#nvsalto=SS". The length is hidden on purpose: knowing it, the player opens three more connections to measure a
// duration nobody needs, and would believe it can seek.
//
// CLOSE TO LIVE (salto >= 60, with ",nvidade=" = seconds from the file's start to now). Measured on the panel: after a
// burst of about a tenth of the file, the speed is proportional to the file's LENGTH. A file that starts 5 minutes ago
// comes slower than it plays (0.4x) and the picture stops; the last minutes of one that starts an hour ago come at 50x.
// So core asks for the long one and this class jumps to its tail with a Range. The file also ends at the instant it was
// asked for: at the end (or if the panel drops the connection) it is reopened here, and the stream goes on from the very
// same packet, without the player noticing.
@UnstableApi
internal class ArquivoDataSource private constructor(
    private val base: DataSource, private val salto: Int, private val idade: Int,
) : DataSource {
    class Factory(private val base: DataSource.Factory, uri: Uri) : DataSource.Factory {
        private val campos = (uri.fragment ?: "").split(',').associate { it.substringBefore('=') to (it.substringAfter('=', "").toIntOrNull() ?: 0) }
        private val idade = (campos["nvidade"] ?: 0).coerceIn(0, 86_400)
        private val salto = (campos["nvsalto"] ?: 0).coerceIn(0, if (idade > 0) idade else 59)
        override fun createDataSource(): DataSource = ArquivoDataSource(base.createDataSource(), salto, idade)
    }
    companion object {
        private const val PACOTE = 188
        private const val LIMITE_MS = 5000L          // a slow panel: better a few seconds seen twice than a black screen
        private const val LIMITE_CAUDA_MS = 10_000L
        private const val VOLTA = (1L shl 33) - 1    // the PCR base has 33 bits
        private const val REABRE_MS = 15_000L        // between one end of file and the next request
        private const val VAZIAS_MAX = 5             // requests in a row without a new packet: the end
        fun serve(uri: Uri): Boolean = uri.path?.let { it.contains("/timeshift/") && it.endsWith(".ts", true) } == true
    }

    private val bloco = ByteArray(PACOTE * 256)
    private var de = 0
    private var ate = 0

    // Tail mode only.
    private var cauda = false
    private var spec: DataSpec? = null
    private var pid = -1
    private var pcr0 = 0L            // what the clock would read at the file's second 0, see ancorar()
    private var porSegundo = 0.0     // average bytes per second of the file
    private var ultimo = -1L         // last clock handed over, and how many packets after it
    private var depois = 0
    private var abertoEm = 0L

    private fun agora() = System.nanoTime() / 1_000_000L
    private fun dormir(ms: Long) {
        try { if (ms > 0) Thread.sleep(ms) }
        catch (e: InterruptedException) { Thread.currentThread().interrupt(); throw InterruptedIOException("recording closed") }
    }
    private fun conferir() { if (Thread.currentThread().isInterrupted) throw InterruptedIOException("recording closed") }

    override fun open(dataSpec: DataSpec): Long {
        de = 0; ate = 0; cauda = false
        if (!serve(dataSpec.uri)) return base.open(dataSpec)   // the same factory also loads outside subtitles
        if (salto >= 60 && dataSpec.position == 0L) {
            abrirCauda(dataSpec)
            return C.LENGTH_UNSET.toLong()
        }
        base.open(dataSpec)
        if (salto in 1..59 && dataSpec.position == 0L) descartar()
        return C.LENGTH_UNSET.toLong()
    }

    // ---- tail mode
    private fun b(i: Int) = bloco[i].toLong() and 0xFF
    // Clock of the packet at i, or -1. The first pid with a clock is the one that counts.
    private fun pcrDe(i: Int): Long {
        if (bloco[i] != 0x47.toByte() || (b(i + 3) and 0x20L) == 0L || b(i + 4) < 7L || (b(i + 5) and 0x10L) == 0L) return -1L
        val p = (((b(i + 1) and 0x1FL) shl 8) or b(i + 2)).toInt()
        if (pid < 0) pid = p
        if (p != pid) return -1L
        return (b(i + 6) shl 25) or (b(i + 7) shl 17) or (b(i + 8) shl 9) or (b(i + 9) shl 1) or (b(i + 10) shr 7)
    }
    // x - y on a clock that wraps: negative when x comes before y.
    private fun dif(x: Long, y: Long): Long { val d = (x - y) and VOLTA; return if (d > VOLTA / 2) d - VOLTA - 1 else d }

    // Fills the block with whole packets. An error after something arrived counts as the end: the next call reopens.
    private fun encherPacotes(): Boolean {
        de = 0; ate = 0
        try {
            while (ate < bloco.size) {
                val n = base.read(bloco, ate, bloco.size - ate)
                if (n == C.RESULT_END_OF_INPUT) break
                ate += n
            }
        } catch (e: IOException) { conferir(); if (ate < PACOTE) throw e }
        ate -= ate % PACOTE
        return ate > 0
    }
    // First block after an opening, moved so that it starts on a packet.
    private fun alinhar() {
        if (!encherPacotes() || ate < PACOTE * 4) throw IOException("recording: empty answer")
        val f = (0 until PACOTE).firstOrNull { i -> (0 until 3).all { bloco[i + it * PACOTE] == 0x47.toByte() } }
            ?: throw IOException("recording: not a transport stream")
        if (f == 0) return
        System.arraycopy(bloco, f, bloco, 0, ate - f)
        ate -= f
        while (ate % PACOTE != 0) {
            val n = base.read(bloco, ate, PACOTE - ate % PACOTE)
            if (n == C.RESULT_END_OF_INPUT) { ate -= ate % PACOTE; break }
            ate += n
        }
    }
    private fun primeiroPcr(): Long {
        var blocos = 0
        while (true) {
            var i = 0
            while (i < ate) { val p = pcrDe(i); if (p >= 0) return p; i += PACOTE }
            if (++blocos > 64 || !encherPacotes()) throw IOException("recording: no clock")
        }
    }
    // Opens the file where its clock reads at most `alvo` seconds after the start, and not much before. Leaves the first
    // block loaded.
    private fun abrirEm(s: DataSpec, alvo: Double) {
        var pede = alvo - 60.0
        repeat(5) {
            conferir()
            if (pede < 0) pede = 0.0
            val off = (pede * porSegundo).toLong() / PACOTE * PACOTE
            base.open(s.buildUpon().setPosition(off).setLength(C.LENGTH_UNSET.toLong()).build())
            abertoEm = agora()
            alinhar()
            val em = dif(primeiroPcr(), pcr0) / 90_000.0
            if (em < -5 || em > idade + 7200) throw IOException("recording: the clock jumps (${em.toInt()} s)")
            if (em <= alvo && (em > alvo - 200 || off == 0L)) return
            base.close()
            pede -= if (em > alvo) em - alvo + 60 else em - alvo + 90   // the second one is negative: forward
        }
        throw IOException("recording: instant not found")
    }
    // Casa (2026-12-12): the file's own clock starts over whenever the channel was restarted upstream (Rai 1 and Canale 5
    // the same afternoon), so its first packet says nothing about the last minutes. Measured on both channels, over two
    // hours: the length grows at a fixed rate with the time, and a Range at second X starts exactly on the minute that holds
    // X. So the minute is the clock: asked for at its middle, its first packet tells where "second 0" would be.
    private fun ancorar(s: DataSpec, total: Long) {
        val minuto = salto / 60
        val off = minOf(((minuto * 60 + 30) * porSegundo).toLong(), total - 4L * bloco.size).coerceAtLeast(0L) / PACOTE * PACOTE
        base.open(s.buildUpon().setPosition(off).setLength(C.LENGTH_UNSET.toLong()).build())
        abertoEm = agora()
        alinhar()
        pcr0 = (primeiroPcr() - minuto * 60 * 90_000L) and VOLTA
    }
    private fun abrirCauda(dataSpec: DataSpec) {
        val t0 = agora()
        val s = dataSpec.buildUpon().setUri(dataSpec.uri.buildUpon().fragment(null).build()).build()
        var erro: IOException? = null
        for (vez in 0 until 3) {
            // One connection per account: the live one may still be closing.
            if (vez > 0) { base.close(); dormir(2000) }
            try {
                pid = -1
                val total = base.open(s)
                if (total <= 0) throw IOException("recording: no length")
                base.close()
                porSegundo = total.toDouble() / idade.coerceAtLeast(60)
                ancorar(s, total)
                if (!pularAte(salto * 90_000L)) throw IOException("recording: ends before the instant asked for")
                spec = s; cauda = true
                Log.i("nuvio", "[canal] arquivo: cauda a +$salto s de $idade, ${total shr 20} MB, em ${agora() - t0} ms (vez ${vez + 1})")
                return
            } catch (e: InterruptedIOException) { if (Thread.currentThread().isInterrupted) throw e; erro = e }
            catch (e: IOException) { conferir(); erro = e }
            Log.w("nuvio", "[canal] arquivo: cauda ${vez + 1}/3: ${erro?.javaClass?.simpleName} ${erro?.message?.take(60)}")
        }
        throw erro ?: IOException("recording: no tail")
    }
    // Drops packets until the clock is `alvo` (90 kHz) after the start. False: the file ended first.
    private fun pularAte(alvo: Long): Boolean {
        val t0 = agora()
        while (true) {
            var i = 0
            while (i < ate) {
                val p = pcrDe(i)
                if (p >= 0 && dif(p, pcr0) >= alvo) { de = i; return true }
                i += PACOTE
            }
            conferir()
            if (agora() - t0 > LIMITE_CAUDA_MS) throw IOException("recording: too slow to skip")
            if (!encherPacotes()) return false
        }
    }
    private fun anotar() {
        var i = de
        while (i < ate) {
            val p = pcrDe(i)
            if (p >= 0) { ultimo = p; depois = 0 } else depois++
            i += PACOTE
        }
    }
    // The file ended (or the panel dropped us): the same one, longer now, from the packet after the last.
    private fun continuar(): Boolean {
        val s = spec ?: return false
        if (ultimo < 0) return false
        for (vez in 0 until VAZIAS_MAX) {
            try { base.close() } catch (e: IOException) { }
            dormir(if (vez == 0) maxOf(1000L, abertoEm + REABRE_MS - agora()) else REABRE_MS / 2)
            try {
                val alvo = dif(ultimo, pcr0)
                abrirEm(s, alvo / 90_000.0)
                if (!pularAte(alvo)) continue
                var faltam = depois + 1          // the clock packet itself was already handed over
                while (faltam > 0) {
                    val n = minOf(faltam, (ate - de) / PACOTE)
                    de += n * PACOTE; faltam -= n
                    if (de >= ate && !encherPacotes()) break
                }
                if (de < ate) {
                    Log.i("nuvio", "[canal] arquivo: segue a +${alvo / 90_000L} s (vez ${vez + 1})")
                    return true
                }
            } catch (e: IOException) {
                conferir()
                Log.w("nuvio", "[canal] arquivo: reabrir ${vez + 1}/$VAZIAS_MAX: ${e.javaClass.simpleName} ${e.message?.take(60)}")
            }
        }
        return false
    }
    private fun lerCauda(buffer: ByteArray, offset: Int, length: Int): Int {
        if (de >= ate) {
            val tem = try { encherPacotes() } catch (e: IOException) { conferir(); false }
            if (!tem && !continuar()) return C.RESULT_END_OF_INPUT
            anotar()
        } else if (ultimo < 0) anotar()
        val n = minOf(length, ate - de)
        System.arraycopy(bloco, de, buffer, offset, n); de += n
        return n
    }

    // ---- from the minute
    private fun encher() {
        de = 0; ate = 0
        while (ate < bloco.size) {
            val n = base.read(bloco, ate, bloco.size - ate)
            if (n == C.RESULT_END_OF_INPUT) break
            ate += n
        }
    }

    private fun descartar() {
        val t0 = System.nanoTime()
        var pid = -1; var antes = 0L; var andou = 0L; var lidos = 0L
        val alvo = salto * 90_000L
        while (true) {
            if (Thread.currentThread().isInterrupted) throw InterruptedIOException("recording closed while skipping")
            encher()
            if (ate < bloco.size) break               // the end: keep what is left
            var i = 0
            while (i + PACOTE <= ate) {
                if (bloco[i] != 0x47.toByte()) { Log.w("nuvio", "[canal] arquivo: not a transport stream, no skip"); return }
                val b = { k: Int -> bloco[i + k].toLong() and 0xFF }
                if ((b(3) and 0x20L) != 0L && b(4) >= 7L && (b(5) and 0x10L) != 0L) {
                    val p = (((b(1) and 0x1FL) shl 8) or b(2)).toInt()
                    val pcr = (b(6) shl 25) or (b(7) shl 17) or (b(8) shl 9) or (b(9) shl 1) or (b(10) shr 7)
                    if (pid < 0) { pid = p; antes = pcr }
                    if (p == pid) {
                        val d = pcr - antes
                        if (d in 0L..900_000L) andou += d   // a clock that jumps does not count
                        antes = pcr
                        if (andou >= alvo) { de = i; registrar(andou, lidos + i, t0); return }
                    }
                }
                i += PACOTE
            }
            lidos += ate
            if ((System.nanoTime() - t0) / 1_000_000L > LIMITE_MS) { de = 0; ate = 0; break }
        }
        registrar(andou, lidos, t0)
    }

    private fun registrar(andou: Long, bytes: Long, t0: Long) {
        Log.i("nuvio", "[canal] arquivo: +${andou / 90_000L} s de $salto, ${bytes shr 10} KB em ${(System.nanoTime() - t0) / 1_000_000L} ms")
    }

    override fun read(buffer: ByteArray, offset: Int, length: Int): Int {
        if (length == 0) return 0
        if (cauda) return lerCauda(buffer, offset, length)
        if (de < ate) {
            val n = minOf(length, ate - de)
            System.arraycopy(bloco, de, buffer, offset, n); de += n
            return n
        }
        return base.read(buffer, offset, length)
    }
    override fun getUri(): Uri? = base.uri
    override fun getResponseHeaders(): Map<String, List<String>> = base.responseHeaders
    override fun addTransferListener(listener: TransferListener) = base.addTransferListener(listener)
    override fun close() { de = 0; ate = 0; cauda = false; ultimo = -1L; depois = 0; base.close() }
}
