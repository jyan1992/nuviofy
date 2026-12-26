package casa.nuviofy.tv

import android.util.Log
import java.nio.ByteBuffer

// Casa (2026-12-18): B16, Reddit (Mi Box 3, 2 GB, Real-Debrid): a 70 GB remux rebuffered several times in
// 5 minutes. On a 2 GB box the whole read-ahead lived in the Java heap: ExoPlayer's buffer (at most 80 MB, about
// 9 s of a 70 Mbps remux) plus the 12 pieces in flight of ParaleloDataSource. A Wi-Fi dip longer than that
// emptied it. NuvioTV gets 175-200 MB with a forked Media3 whose allocator lives outside the heap; we keep stock
// Media3 and move OUR read-ahead out instead: fixed 4 MB slots allocated with malloc (JNI) in native memory,
// which the Java heap limit does not count. On Android ByteBuffer.allocateDirect is a non-movable Java array,
// still inside the heap, so it would not help.
//
// Why memory and not disk: a 70 GB film streamed through a disk ring writes 70 GB to the 8 GB eMMC of a Mi Box,
// every film, and a full disk would stall playback.
//
// Process-wide, with a reference count: each eligible player session holds one reference, and the slots are
// freed when the last one goes. Every access to native memory happens under one lock and checks that the slot
// still belongs to the caller (epoch of the allocation + generation of the slot): a download thread that outlives
// its DataSource (HttpURLConnection reads are not always interruptible) can never write into freed memory or into
// a slot already handed to the next piece.
internal object ReservaNativa {
    private const val TAG = "nuvio-reserva"
    const val VAGA = ParaleloDataSource.PEDACO

    class Vaga internal constructor(val indice: Int, val epoca: Int, val geracao: Int)

    private val trava = Any()
    private var vagas: Array<ByteBuffer>? = null
    private var geracoes = IntArray(0)
    private val livres = ArrayDeque<Int>()
    private var epoca = 0
    private var usuarios = 0

    // Injectable for the JVM tests; production uses malloc/free in src/video_android.c.
    @Volatile var alocar: (Int) -> ByteBuffer? = { NvPlayer.nativeReservaAlocar(it) }
    @Volatile var liberarMem: (ByteBuffer) -> Unit = { NvPlayer.nativeReservaLiberar(it) }

    /** Takes one reference. Allocates up to [quantas] slots on the first one; false = nothing could be allocated. */
    fun obter(quantas: Int): Boolean { synchronized(trava) {
        if (vagas == null) {
            val lista = ArrayList<ByteBuffer>(quantas)
            try {
                while (lista.size < quantas) lista.add(alocar(VAGA) ?: break)
            } catch (e: Throwable) {   // UnsatisfiedLinkError on an old core, OutOfMemoryError from NewDirectByteBuffer
                Log.w(TAG, "alocacao falhou depois de ${lista.size} vagas: $e")
            }
            // Fewer than 8 slots (32 MB) is no better than the heap path: give them back.
            if (lista.size < 8) {
                for (b in lista) try { liberarMem(b) } catch (_: Throwable) {}
                Log.w(TAG, "sem reserva nativa (${lista.size} vagas); leitura adiante no heap")
                return false
            }
            vagas = lista.toTypedArray()
            geracoes = IntArray(lista.size)
            livres.clear()
            for (i in lista.indices) livres.addLast(i)
            epoca++
            Log.i(TAG, "reserva nativa: ${lista.size} vagas de ${VAGA shr 20} MB (${(lista.size.toLong() * VAGA) shr 20} MB)")
        }
        usuarios++
        return true
    } }

    /** Gives one reference back; the last one frees the native memory. */
    fun devolver() { synchronized(trava) {
        if (usuarios <= 0) return
        if (--usuarios > 0) return
        val v = vagas ?: return
        vagas = null
        livres.clear()
        epoca++   // every Vaga handed out so far is now stale
        for (b in v) try { liberarMem(b) } catch (_: Throwable) {}
        Log.i(TAG, "reserva nativa liberada")
    } }

    fun capacidade(): Int = synchronized(trava) { vagas?.size ?: 0 }
    internal fun livresAgora(): Int = synchronized(trava) { livres.size }

    fun tomar(): Vaga? { synchronized(trava) {
        if (vagas == null) return null
        val i = livres.removeFirstOrNull() ?: return null
        return Vaga(i, epoca, geracoes[i])
    } }

    fun soltar(v: Vaga) { synchronized(trava) {
        if (!valida(v)) return
        geracoes[v.indice]++
        livres.addLast(v.indice)
    } }

    private fun valida(v: Vaga): Boolean = vagas != null && v.epoca == epoca && geracoes[v.indice] == v.geracao

    /** Copies src[srcOff, srcOff+n) to the slot at [off]. False = the slot is no longer the caller's. */
    fun escrever(v: Vaga, off: Int, src: ByteArray, srcOff: Int, n: Int): Boolean { synchronized(trava) {
        if (!valida(v) || off < 0 || n < 0 || off + n > VAGA) return false
        val b = vagas!![v.indice]
        b.position(off)
        b.put(src, srcOff, n)
        return true
    } }

    /** Copies n bytes of the slot from [off] into dst. False = the slot is no longer the caller's. */
    fun ler(v: Vaga, off: Int, dst: ByteArray, dstOff: Int, n: Int): Boolean { synchronized(trava) {
        if (!valida(v) || off < 0 || n < 0 || off + n > VAGA) return false
        val b = vagas!![v.indice]
        b.position(off)
        b.get(dst, dstOff, n)
        return true
    } }
}
