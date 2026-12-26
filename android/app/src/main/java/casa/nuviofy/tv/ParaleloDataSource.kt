package casa.nuviofy.tv

import android.net.Uri
import android.util.Log
import androidx.media3.common.C
import androidx.media3.exoplayer.upstream.DefaultLoadErrorHandlingPolicy
import androidx.media3.exoplayer.upstream.LoadErrorHandlingPolicy
import androidx.media3.datasource.BaseDataSource
import androidx.media3.datasource.DataSource
import androidx.media3.datasource.DataSpec
import androidx.media3.datasource.HttpDataSource
import java.io.IOException
import java.io.InputStream
import java.io.InterruptedIOException
import java.net.HttpURLConnection
import java.net.URL
import java.util.Collections
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import java.util.concurrent.Future
import java.util.concurrent.TimeUnit

// MULTI-CONNECTION DOWNLOAD FOR PROGRESSIVE VIDEO FILES (MKV/MP4).
//
// WHY: Android caps the receive buffer of ONE TCP connection (on the TCL Smart TV Pro,
// the maximum tcp_rmem is 2 MB; an ordinary app does not go past 1 MB per socket). At
// 250 ms of distance that gives about 20 Mbps per connection, exactly the 18 Mbps that the
// app's speed test averaged against the debrid in Europe, versus 60 on the LG and ~300 on a
// speedtest with a nearby server (measured on 30/09/2026: Hetzner USA 27 Mbps on the TV,
// 97 on the Mac on the same network). Several connections add up: the file comes in Range
// pieces downloaded at the same time and handed to ExoPlayer IN ORDER.
//
// It only applies to http(s) that is not an HLS/DASH manifest/segment (those are already
// small pieces) and only if the server honors Range (206 with Content-Range). Otherwise it
// returns the single-connection stream, like DefaultHttpDataSource.
internal class FalhaDownloadParalelo(causa: IOException) : IOException(causa)

// Casa (2026-12-17): a piece refused with a plain HTTP status. It keeps the status so NvPlayer can tell an
// expired debrid link (404/410 from the CDN, B13) from a network drop: the message alone was "HTTP 404 no
// pedaco ..." inside a FalhaDownloadParalelo, which Media3 reports as 2000 (unspecified IO).
internal class RespostaHttp(val status: Int, msg: String) : IOException(msg)

// Casa (2026-12-17): HTTP 429 (Too Many Requests) from a host. Not a FalhaDownloadParalelo: when our own
// retries run out, the Loader may still retry later, because the host only asked us to slow down.
internal class Limitado429(val host: String, val esperaMs: Long) : IOException("HTTP 429 de $host")

// Casa (2026-12-17): per-host brake for HTTP 429 (GitHub #11: TorBox answered 429 to the 4 parallel
// connections plus the subtitle reader's extra ones, and the source died with FalhaDownloadParalelo).
// Process-wide, because each Media3 opening is a new ParaleloDataSource. After a 429 the host is
// paused for its Retry-After, and for MODO_UNICO_MS it gets one connection at a time from this app's
// player: a new opening goes single-connection and the pieces of an opening already parallel queue
// on one permit. The subtitle reader in C (mkvass) is told too, and keeps one extra connection.
internal object FreioHost {
    private const val TAG = "nuvio-paralelo"
    const val MODO_UNICO_MS = 10L * 60 * 1000
    private const val ESPERA_PADRAO_MS = 5000L
    private const val ESPERA_MIN_MS = 2000L
    private const val ESPERA_MAX_MS = 30000L

    private class Estado {
        @Volatile var pausaAte = 0L
        @Volatile var unicoAte = 0L
        val vaga = java.util.concurrent.Semaphore(1, true)
    }
    private val hosts = java.util.concurrent.ConcurrentHashMap<String, Estado>()
    // Injectable for the JVM tests (SystemClock and the native call do not exist there).
    @Volatile var agora: () -> Long = { android.os.SystemClock.elapsedRealtime() }
    @Volatile var avisarNativo: (Long) -> Unit = { ms -> NvPlayer.nativeFreioHost(ms) }

    private fun chave(u: URL): String = (u.host ?: "").lowercase()
    private fun estado(u: URL): Estado = hosts.getOrPut(chave(u)) { Estado() }

    // Retry-After is seconds or an HTTP date (RFC 9110, section 10.2.3).
    fun esperaDe(retryAfter: String?): Long {
        val v = retryAfter?.trim().orEmpty()
        val ms = v.toLongOrNull()?.let { it * 1000 } ?: try {
            val f = java.text.SimpleDateFormat("EEE, dd MMM yyyy HH:mm:ss zzz", java.util.Locale.US)
            f.timeZone = java.util.TimeZone.getTimeZone("GMT")
            f.parse(v)!!.time - System.currentTimeMillis()
        } catch (_: Exception) { ESPERA_PADRAO_MS }
        return ms.coerceIn(ESPERA_MIN_MS, ESPERA_MAX_MS)
    }

    fun registrar(u: URL, retryAfter: String?): Long {
        val ms = esperaDe(retryAfter)
        val e = estado(u)
        val t = agora()
        val novo = e.unicoAte <= t
        e.pausaAte = maxOf(e.pausaAte, t + ms)
        e.unicoAte = t + MODO_UNICO_MS
        if (novo) Log.w(TAG, "HTTP 429 de ${u.host}: pausa de ${ms / 1000} s e uma conexao por vez por ${MODO_UNICO_MS / 60000} min")
        try { avisarNativo(MODO_UNICO_MS) } catch (_: Throwable) {}
        return ms
    }

    fun esperaMs(u: URL): Long { val e = hosts[chave(u)] ?: return 0L; return (e.pausaAte - agora()).coerceAtLeast(0L) }
    fun freado(u: URL): Boolean { val e = hosts[chave(u)] ?: return false; return e.unicoAte > agora() }
    fun vaga(u: URL): java.util.concurrent.Semaphore = estado(u).vaga
    internal fun zerar() = hosts.clear()
}

// DESTINATION OF THE ADDON LINK, per player session. The addon link (AIOStreams, Torrentio,
// MediaFusion...) redirects to the debrid's CDN, and each new Media3 opening (the index at the
// end of the file, going back to the start, each seek) paid that redirect again: 1-2 s with
// Torrentio, up to 10 s with MediaFusion on the Shield (16/10/2026). With the destination
// saved, the next opening goes straight to the CDN; if it refuses (expired link, 403/410) or
// drops, it goes back ONCE to the addon link, which asks for a new one. Same idea as the
// cdnlink.c of the .tpk (PR #567), here inside the DataSource itself. It never logs the
// destination: the CDN link carries a token.
class DestinosAddon(private val agora: () -> Long = { android.os.SystemClock.elapsedRealtime() }) {
    companion object {
        // TorBox gives the CDN link for ~3 h; the rest of the path covers the leftover.
        const val VALIDADE_MS = 2L * 60 * 60 * 1000
    }
    private var original: String? = null
    private var destino: URL? = null
    private var tamanho = -1L
    private var desde = 0L

    @Synchronized fun buscar(orig: String): URL? =
        if (orig == original && agora() - desde < VALIDADE_MS) destino else null

    // Size of the file that the saved destination served (-1 = unknown). An "OK" answer from the
    // destination with a DIFFERENT size is not this file: an expired CDN can answer 200 with an error
    // clip instead of 403.
    @Synchronized fun tamanhoDe(orig: String): Long = if (orig == original) tamanho else -1L

    // It only saves a real redirect (different host).
    @Synchronized fun lembrar(orig: String, fim: URL, total: Long = -1L) {
        val o = try { URL(orig) } catch (_: java.net.MalformedURLException) { return }
        if (fim.host.isNullOrEmpty() || fim.host.equals(o.host, true)) return
        if (orig == original && fim == destino && (total <= 0 || total == tamanho)) return
        original = orig; destino = fim; tamanho = if (total > 0) total else -1L; desde = agora()
    }

    @Synchronized fun esquecer(orig: String) {
        if (orig == original) { original = null; destino = null }
    }
}

/** Does not repeat in the Loader the retry cycle that this DataSource has already exhausted. */
// Casa (2026-12-12): umaVez = a panel's recording. A retry would start the file over; core reopens it from where it was.
internal class PoliticaErroParalelo(private val umaVez: Boolean = false) : DefaultLoadErrorHandlingPolicy() {
    override fun getRetryDelayMsFor(loadErrorInfo: LoadErrorHandlingPolicy.LoadErrorInfo): Long {
        if (umaVez) return C.TIME_UNSET
        var causa: Throwable? = loadErrorInfo.exception
        repeat(16) {
            if (causa is FalhaDownloadParalelo) return C.TIME_UNSET
            causa = causa?.cause ?: return super.getRetryDelayMsFor(loadErrorInfo)
        }
        return super.getRetryDelayMsFor(loadErrorInfo)
    }
}

class ParaleloDataSource(
    private val ua: String?,
    private val props: Map<String, String>,
    private val conexoes: Int = CONEXOES,
    private val pedaco: Int = PEDACO,
    // Passive StreamFit (PassivoMedidor.kt): counts the bytes READ FROM THE SOCKET by these
    // transfers, never the delivery to memory of ExoPlayer.
    private val medidor: PassivoMedidor? = null,
    private val token: Long = 0L,
    private val destinos: DestinosAddon? = null,
    // Injetaveis para os testes de falha/cancelamento; producao usa a rede real.
    private val novaConexao: (URL) -> HttpURLConnection = { it.openConnection() as HttpURLConnection },
    private val dormir: (Long) -> Unit = { Thread.sleep(it) },
    // Casa (2026-12-18): B16, this session holds a reference to ReservaNativa: read-ahead pieces go to native slots.
    private val reserva: Boolean = false,
) : BaseDataSource(true) {

    // LIVE STATS (src/estatvivo.h, via NvPlayer.nativeStats): what THESE transfers count, per player
    // opening (NvPlayer resets it). Atomic counters only, no allocation on the byte path.
    object Estat {
        val bytes = java.util.concurrent.atomic.AtomicLong()
        val conexoes = java.util.concurrent.atomic.AtomicInteger()
        @Volatile var usado = false
        @Volatile var primeiroByteMs = -1
        @Volatile var host = ""
        fun zerar() { bytes.set(0); conexoes.set(0); usado = false; primeiroByteMs = -1; host = "" }
        fun hostDe(u: URL) {
            val porta = if (u.port < 0 || u.port == u.defaultPort) "" else ":${u.port}"
            host = (u.host ?: "").lowercase() + porta
        }
    }

    companion object {
        private const val TAG = "nuvio-paralelo"
        const val CONEXOES = 4
        const val PEDACO = 4 shl 20           // 4 MB por pedido
        private const val ADIANTE = 3         // pedacos em voo por conexao
        private const val TENTATIVAS = 3
        // Casa (2026-12-17): a 429 waits its Retry-After and does not use up TENTATIVAS, up to this many times.
        private const val TENTATIVAS_429 = 4
        private val ESPERA_TENTATIVA_MS = longArrayOf(250L, 750L)
        // O primeiro pedido e menor: a imagem nao espera 4 MB chegarem.
        private const val PRIMEIRO = 1 shl 20
        // Smallest piece at the END OF THE FILE (see `cauda` in abrir).
        private const val PEDACO_CAUDA_MIN = 128 shl 10
        // Casa (2026-12-13): the pool starts once the reader took this much of the probe. Media3 reads a few KB
        // of a file's head and jumps to the index; starting 4 downloads of 4 MB there only delayed the jump.
        private const val SONDA_ANTES_DO_POOL = 64 shl 10

        // Manifesto e segmento de streaming adaptativo: conexao unica.
        fun serve(uri: Uri): Boolean {
            val s = uri.scheme ?: return false
            if (!s.equals("http", true) && !s.equals("https", true)) return false
            val p = (uri.path ?: "").lowercase()
            return !(p.endsWith(".m3u8") || p.endsWith(".mpd") || p.endsWith(".ts") ||
                p.endsWith(".m4s") || p.endsWith(".aac") || p.endsWith(".vtt") ||
                p.endsWith(".srt") || p.contains("/manifest"))
        }
    }

    class Factory(private val ua: String?, private val props: Map<String, String>,
                  private val unica: HttpDataSource.Factory,
                  private val medidor: PassivoMedidor? = null,
                  private val token: Long = 0L,
                  // Casa (2026-12-14): an HLS/DASH session is all small pieces, whatever their address
                  // looks like. Without this, pieces with no extension opened 4 connections each.
                  private val adaptativo: Boolean = false,
                  private val reserva: Boolean = false) : DataSource.Factory {
        // One factory per player session (NvPlayer): the destination is valid for all of its openings.
        private val destinos = DestinosAddon()
        override fun createDataSource(): DataSource = Seletor(ua, props, unica.createDataSource(), medidor, token, destinos, adaptativo, reserva)
    }

    // Chooses per request: parallel for a progressive file, single for the rest.
    // The transfer listeners (the ExoPlayer bandwidth meter) go to both.
    private class Seletor(private val ua: String?, private val props: Map<String, String>,
                          private val unica: DataSource,
                          private val medidor: PassivoMedidor?, private val token: Long,
                          private val destinos: DestinosAddon,
                          private val adaptativo: Boolean,
                          private val reserva: Boolean) : DataSource {
        private var atual: DataSource? = null
        private val ouvintes = ArrayList<androidx.media3.datasource.TransferListener>()
        override fun open(dataSpec: DataSpec): Long {
            val d = if (!adaptativo && serve(dataSpec.uri)) ParaleloDataSource(ua, props, medidor = medidor, token = token, destinos = destinos, reserva = reserva).also { p ->
                for (o in ouvintes) p.addTransferListener(o)
            } else unica
            atual = d
            return d.open(dataSpec)
        }
        override fun read(buffer: ByteArray, offset: Int, length: Int): Int =
            atual?.read(buffer, offset, length) ?: C.RESULT_END_OF_INPUT
        override fun getUri(): Uri? = atual?.uri
        override fun getResponseHeaders(): Map<String, List<String>> = atual?.responseHeaders ?: emptyMap()
        override fun close() { try { atual?.close() } finally { atual = null } }
        override fun addTransferListener(transferListener: androidx.media3.datasource.TransferListener) {
            ouvintes.add(transferListener)
            unica.addTransferListener(transferListener)
        }
    }

    private var uri: Uri? = null
    private var urlFinal: URL? = null
    private var pos = 0L          // proximo byte a entregar
    private var fim = 0L          // exclusivo
    private var total = C.LENGTH_UNSET.toLong()
    private var exec: ExecutorService? = null
    // Casa (2026-12-18): a piece lives either in a heap array or in a native slot (B16, ReservaNativa).
    private class Pedaco(val dados: ByteArray?, val vaga: ReservaNativa.Vaga?, val tamanho: Int)
    private val pedidos = HashMap<Long, Future<Pedaco>>()   // inicio do pedaco -> dados
    // Slots of the pieces still in `pedidos`, by start; reader thread only. close() gives them back.
    private val vagas = HashMap<Long, ReservaNativa.Vaga>()
    private var comReserva = false
    private var proximoPedido = 0L
    private var pedacoAtual = pedaco
    private var buf: Pedaco? = null
    private var bufIni = 0L
    // Casa (2026-12-13): the probe's answer, handed over WHILE it arrives. It used to be read whole (1 MB) before
    // open() returned, and each of the three openings before the first frame paid that wait (1.7 s in all).
    private var sondaCon: HttpURLConnection? = null
    private var sondaIn: InputStream? = null
    private var sondaOrigem: String? = null
    private var sondaIni = 0L
    private var sondaFim = 0L     // exclusive
    private var sondaToda = false // its body ends at sondaFim: the connection can go back to the pool
    // Single connection: server without Range, or a small file.
    private var unicaCon: HttpURLConnection? = null
    private var unicaIn: InputStream? = null
    private var unicaOrigem: String? = null
    private var aberto = false
    @Volatile private var fechado = false
    // Future.cancel(true) does not interrupt connect/read of HttpURLConnection on every Android. Keeping
    // the connections lets close() disconnect them.
    private val ativas = Collections.newSetFromMap(
        java.util.concurrent.ConcurrentHashMap<HttpURLConnection, Boolean>())

    private class Cancelamento(causa: Throwable? = null) : InterruptedIOException("cancelado") {
        init { if (causa != null) initCause(causa) }
    }

    private fun cancelado(causa: Throwable? = null): InterruptedIOException = Cancelamento(causa)

    private fun foiCancelado(e: IOException): Boolean =
        fechado || Thread.currentThread().isInterrupted || e is Cancelamento

    private fun conferirCancelamento() {
        if (fechado || Thread.currentThread().isInterrupted) throw cancelado()
    }

    private fun desconectar(c: HttpURLConnection?) {
        if (c == null) return
        ativas.remove(c)
        c.disconnect()
    }

    private fun esperarTentativa(indice: Int, atrasoMs: Long = -1L) {
        conferirCancelamento()
        val ms = if (atrasoMs >= 0) atrasoMs
                   else ESPERA_TENTATIVA_MS[indice.coerceAtMost(ESPERA_TENTATIVA_MS.lastIndex)]
        if (ms <= 0) return
        try { dormir(ms) }
        catch (e: InterruptedException) { Thread.currentThread().interrupt(); throw cancelado(e) }
        conferirCancelamento()
    }

    private fun conectar1(u: URL, ini: Long, ultimo: Long): HttpURLConnection {
        conferirCancelamento()
        // Casa (2026-12-17): host paused by a 429 (FreioHost): wait for its Retry-After before asking again.
        val pausa = FreioHost.esperaMs(u)
        if (pausa > 0) esperarTentativa(0, pausa)
        val c = novaConexao(u)
        ativas.add(c)
        if (fechado) { desconectar(c); throw cancelado() }
        c.connectTimeout = 15000
        c.readTimeout = 20000
        // Redirect followed BY HAND (connecting): HttpURLConnection does not follow a protocol change
        // (https -> http), and AIOStreams/ElfHosted does exactly that: the source stayed at "Opening source"
        // with a 302.
        c.instanceFollowRedirects = false
        if (ua != null) c.setRequestProperty("User-Agent", ua)
        for ((k, v) in props) c.setRequestProperty(k, v)
        c.setRequestProperty("Accept-Encoding", "identity")
        c.setRequestProperty("Range", if (ultimo >= 0) "bytes=$ini-$ultimo" else "bytes=$ini-")
        return c
    }

    private fun conectar(u0: URL, ini: Long, ultimo: Long): HttpURLConnection {
        var u = u0
        repeat(10) {
            val t0 = android.os.SystemClock.elapsedRealtime()
            val c = conectar1(u, ini, ultimo)
            val code = try { c.responseCode } catch (e: IOException) {
                desconectar(c)
                throw e
            }
            if (fechado) { desconectar(c); throw cancelado() }
            if (code == 429) {
                // Casa (2026-12-17): GitHub #11. The host asks us to slow down: brake it and let the caller retry.
                val ms = FreioHost.registrar(u, c.getHeaderField("Retry-After"))
                desconectar(c)
                throw Limitado429(u.host ?: "", ms)
            }
            Estat.primeiroByteMs = (android.os.SystemClock.elapsedRealtime() - t0).toInt()
            if (code in 300..399 && code != 304) {
                val loc = c.getHeaderField("Location")
                desconectar(c)
                if (loc.isNullOrEmpty()) throw IOException("HTTP $code sem Location")
                u = URL(u, loc)
                return@repeat
            }
            Estat.hostDe(c.url)
            return c
        }
        throw IOException("redirecionamentos demais")
    }

    // The initial opening after an earlier seek had no retry at all. A ConnectException escaped from here
    // and ended the source, even though the later pieces appeared to have ATTEMPTS. It keeps the retry in
    // the Loader (not in the player thread) and short enough not to hide a dead route.
    internal fun conectarComRetry(u: URL, ini: Long, ultimo: Long, atrasoPrimeiraMs: Long = -1L): HttpURLConnection {
        var erro: IOException? = null
        var tentativa = 0
        var limitado = 0
        while (tentativa < TENTATIVAS) {
            try { return conectar(u, ini, ultimo) }
            catch (e: IOException) {
                erro = e
                // SocketTimeoutException also inherits InterruptedIOException: only our sentinel (or a real close or
                // interruption) cancels.
                if (foiCancelado(e)) throw cancelado(e)
                // Casa (2026-12-17): a 429 waits for the host (conectar1 honours the pause) without using up an attempt.
                if (e is Limitado429) {
                    if (++limitado > TENTATIVAS_429) throw e
                    Log.w(TAG, "HTTP 429 em ${e.host} ($limitado/$TENTATIVAS_429); espera ${e.esperaMs / 1000} s")
                    continue
                }
                if (tentativa + 1 < TENTATIVAS) {
                    Log.w(TAG, "conexao ${tentativa + 1}/$TENTATIVAS falhou em ${u.host}; tentando de novo")
                    esperarTentativa(tentativa, if (tentativa == 0) atrasoPrimeiraMs else -1L)
                }
                tentativa++
            }
        }
        throw FalhaDownloadParalelo(erro ?: IOException("conexao falhou"))
    }

    // Opening through the already known destination of the addon link; refusal or a drop goes back to the
    // addon link with the normal retry, and the new destination is saved.
    private fun abrirSonda(original: URL, ini: Long, ultimo: Long): HttpURLConnection {
        val chave = original.toString()
        val guardado = destinos?.buscar(chave)
        if (guardado != null) {
            try {
                val c = conectar(guardado, ini, ultimo)
                val esperado = destinos?.tamanhoDe(chave) ?: -1L
                val visto = totalDe(c)
                if (c.responseCode in 200..299 && (esperado <= 0 || visto == esperado)) {
                    Log.i(TAG, "destino guardado: ${guardado.host} direto, sem passar por ${original.host}")
                    return c
                }
                if (c.responseCode in 200..299)
                    Log.i(TAG, "destino guardado serviu outro arquivo ($visto bytes, esperado $esperado); de volta a ${original.host}")
                else Log.i(TAG, "destino guardado recusou (HTTP ${c.responseCode}); de volta a ${original.host}")
                desconectar(c)
            } catch (e: IOException) {
                if (foiCancelado(e)) throw cancelado(e)
                Log.i(TAG, "destino guardado falhou (${e.javaClass.simpleName}); de volta a ${original.host}")
            }
            destinos?.esquecer(chave)
        }
        val c = conectarComRetry(original, ini, ultimo, 0L)
        if (c.responseCode in 200..299) destinos?.lembrar(chave, c.url, totalDe(c))
        return c
    }

    // Size of the whole file according to the answer: the total of Content-Range in a 206, the body in a
    // 200 (the server ignored the Range). -1 if unknown.
    private fun totalDe(c: HttpURLConnection): Long = when (c.responseCode) {
        206 -> (c.getHeaderField("Content-Range") ?: "").substringAfter('/', "").trim().toLongOrNull() ?: -1L
        200 -> c.contentLengthLong.takeIf { it > 0 } ?: -1L
        else -> -1L
    }

    override fun open(dataSpec: DataSpec): Long {
        // Connect, wait for the first byte and download the first piece is active transfer (the time counts
        // in the coverage of the second).
        medidor?.inicio(token)
        Estat.usado = true
        Estat.conexoes.incrementAndGet()
        try { return abrir(dataSpec) }
        catch (e: IOException) { if (foiCancelado(e)) throw cancelado(e) else throw e }
        finally { Estat.conexoes.decrementAndGet(); medidor?.fim(token) }
    }

    private fun abrir(dataSpec: DataSpec): Long {
        fechado = false
        uri = dataSpec.uri
        transferInitializing(dataSpec)
        Log.i(TAG, "abrindo ${dataSpec.uri.host} a partir de ${dataSpec.position}")
        pos = dataSpec.position
        val pedido = dataSpec.length
        if (pedido == 0L) {
            // Empty window (0-byte DataSpec): opens empty, without asking for an invalid Range (last < first) and
            // without spending a connection.
            aberto = true
            transferStarted(dataSpec)
            return 0L
        }
        // The probe fits in what was requested, but never goes past FIRST: a cache hole bigger than the window
        // (a seek back over a region with no cache) would come in whole in one ByteArray, on the caller's thread,
        // before the pool exists.
        val primeiroUltimo = pos + (if (pedido != C.LENGTH_UNSET.toLong()) minOf(pedido, PRIMEIRO.toLong()) else PRIMEIRO.toLong()) - 1
        // First piece through the original URL: follows the debrid's redirects only once; the following pieces go
        // straight to the final address. A later opening of the same session already starts at the destination
        // (DestinosAddon).
        val c = abrirSonda(URL(dataSpec.uri.toString()), pos, primeiroUltimo)
        val code = c.responseCode
        if (code == 206) {
            val cr = c.getHeaderField("Content-Range") ?: ""
            total = cr.substringAfter('/', "").trim().toLongOrNull() ?: C.LENGTH_UNSET.toLong()
        }
        // Window that THIS opening can serve: the size that ExoPlayer asked for or, in the ordinary progressive
        // opening (length UNSET), the rest of the file. Never the probe piece, otherwise no ordinary opening
        // would fit in the parallel path and everything would become a single connection.
        val janela = when {
            pedido != C.LENGTH_UNSET.toLong() -> pedido
            total > 0 -> total - pos
            else -> C.LENGTH_UNSET.toLong()
        }
        // Casa (2026-12-17): a host that answered 429 in the last minutes gets one connection (FreioHost).
        val freado = FreioHost.freado(c.url) || FreioHost.freado(URL(dataSpec.uri.toString()))
        if (freado) Log.i(TAG, "host freado por HTTP 429: conexao unica (${c.url.host})")
        val paralelo = !freado && code == 206 && total > 0 && janela > pedaco.toLong() * 2
        // END OF FILE: the MKV index (Cues) and the MP4 moov sit in the last MBs, and Media3 goes all the way there
        // BEFORE the first frame. Over a single connection, the final 4 MB of a 50 GB remux took 24 s on the Shield
        // (Ant-Man, 16/10/2026: 170 KB/s in that stretch of TorBox) and the picture waited for all of it; the final
        // 612 KB of another remux, 5.3 s. A window that goes up to the end and has more than two minimum pieces goes
        // through the pool: the probe keeps its part and the rest is split among the other connections, all at the same time.
        val cauda = !freado && !paralelo && code == 206 && total > 0 &&
            janela > PEDACO_CAUDA_MIN.toLong() * 2 && pos + janela >= total
        if (!paralelo && !cauda) {
            Log.i(TAG, "conexao unica: HTTP $code, total=$total, pos=$pos (${dataSpec.uri.host})")
            // No Range (or too small to be worth it): single connection.
            if (code == 206 || code == 200) {
                // 206 from the probe only: reopens up to the end of the requested window (no cap if it is the whole file).
                // A window that fits in the probe continues.
                // Casa (2026-12-13): the same when the rest of the file fits in it (the index of an MKV, 65 KB): the
                // second connection cost 1.5 s for bytes that were already on their way.
                if (code == 206 && !(total > 0 && janela <= PRIMEIRO) &&
                    (pedido == C.LENGTH_UNSET.toLong() || pedido > PRIMEIRO)) {
                    // A sonda acabou de resolver o destino: reabre nele.
                    val alvo = c.url
                    desconectar(c)
                    unicaCon = conectarComRetry(alvo, pos,
                        if (pedido == C.LENGTH_UNSET.toLong()) -1 else pos + pedido - 1)
                } else unicaCon = c
                val uc = unicaCon!!
                if (uc.responseCode !in 200..299) {
                    val erro = HttpDataSource.InvalidResponseCodeException(
                        uc.responseCode, uc.responseMessage, null, uc.headerFields, dataSpec, ByteArray(0))
                    desconectar(uc)
                    unicaCon = null
                    throw erro
                }
                unicaIn = uc.inputStream
                Estat.conexoes.incrementAndGet()
                unicaOrigem = PassivoMedidor.origemDe(uc.url)
                // Casa (18/12/2026): the server ignored Range. InputStream.skip may skip FEWER bytes than asked and
                // the return value was ignored, leaving the demuxer misaligned (parse errors on a seek or resume).
                if (code == 200 && pos > 0) pularTudo(unicaIn!!, pos)
                aberto = true
                transferStarted(dataSpec)
                val len = if (dataSpec.length != C.LENGTH_UNSET.toLong()) dataSpec.length
                          else if (total > 0) total - pos else C.LENGTH_UNSET.toLong()
                return len
            }
            val msg = c.responseMessage
            val hdr = c.headerFields
            desconectar(c)
            throw HttpDataSource.InvalidResponseCodeException(code, msg, null, hdr, dataSpec, ByteArray(0))
        }
        urlFinal = c.url
        fim = if (pedido != C.LENGTH_UNSET.toLong()) minOf(total, pos + pedido) else total
        // At the end of the file the probe reads only its own part (its request already went up to FIRST; the rest
        // of that answer is discarded when it disconnects).
        val parte = ((fim - pos + conexoes - 1) / conexoes.coerceAtLeast(1))
            .coerceIn(PEDACO_CAUDA_MIN.toLong(), PRIMEIRO.toLong())
        // A server may answer with less than what was asked.
        val corpo = c.contentLengthLong
        val respondeu = if (corpo > 0) minOf(primeiroUltimo + 1, pos + corpo) else primeiroUltimo + 1
        sondaIni = pos
        sondaFim = minOf(respondeu, fim, if (cauda) pos + parte else Long.MAX_VALUE)
        sondaToda = sondaFim == respondeu
        proximoPedido = sondaFim
        if (cauda) {
            val outras = (conexoes - 1).coerceAtLeast(1)
            val resto = fim - sondaFim
            pedacoAtual = ((resto + outras - 1) / outras)
                .coerceIn(PEDACO_CAUDA_MIN.toLong(), pedaco.toLong()).toInt()
        }
        // Casa (2026-12-18): B16. Only the ordinary parallel opening reads ahead into native slots; the short
        // end-of-file windows (cauda) stay in the heap.
        comReserva = reserva && !cauda && pedacoAtual <= ReservaNativa.VAGA && ReservaNativa.capacidade() > 0
        exec = Executors.newFixedThreadPool(conexoes)
        if (cauda) encher()
        sondaOrigem = PassivoMedidor.origemDe(c.url)
        sondaCon = c
        sondaIn = try { c.inputStream } catch (e: IOException) { desconectar(c); sondaCon = null; throw e }
        Estat.conexoes.incrementAndGet()
        aberto = true
        transferStarted(dataSpec)
        if (cauda) Log.i(TAG, "paralelo no fim do arquivo: ${fim - pos} bytes, pedaco ${pedacoAtual shr 10} KB a partir de $pos")
        else Log.i(TAG, "paralelo: $conexoes conexoes, pedaco ${pedaco shr 20} MB, ${(fim - pos) shr 20} MB a partir de $pos" +
            if (comReserva) ", reserva nativa ${ReservaNativa.capacidade() * (ReservaNativa.VAGA shr 20)} MB" else "")
        return fim - pos
    }

    private fun lerTudo(c: HttpURLConnection): ByteArray {
        val esperado = c.contentLengthLong
        val origem = PassivoMedidor.origemDe(c.url)
        conferirCancelamento()
        // Casa (2026-12-18): Reddit, Mi Box 3 (2 GB) with Real-Debrid: a 70 GB remux rebuffered several
        // times in 5 minutes. At ~60 Mbps a 4 MB piece lands twice a second, and the ByteArrayOutputStream
        // path allocated it twice (its buffer, then the toByteArray copy): 16 MB/s of large objects on a
        // heap already holding the player buffer and up to 12 pieces in flight. With a known length the
        // piece is read straight into its final array; the extra byte read proves the body really ended.
        if (esperado in 1..Int.MAX_VALUE.toLong()) {
            val d = ByteArray(esperado.toInt())
            var lidos = 0
            c.inputStream.use { inp ->
                while (lidos < d.size) {
                    conferirCancelamento()
                    val n = inp.read(d, lidos, minOf(64 * 1024, d.size - lidos))
                    conferirCancelamento()
                    if (n < 0) break
                    lidos += n
                    medidor?.bytes(token, origem, n)
                    Estat.bytes.addAndGet(n.toLong())
                }
                if (lidos == d.size && inp.read() >= 0) throw IOException("pedaco longo: mais de ${d.size} bytes")
            }
            // A short body keeps the old behavior: the caller sees the size mismatch and retries.
            return if (lidos == d.size) d else d.copyOf(lidos)
        }
        val cap = pedaco.toLong()
        val out = java.io.ByteArrayOutputStream(cap.toInt())
        c.inputStream.use { inp ->
            val tmp = ByteArray(64 * 1024)
            while (true) {
                conferirCancelamento()
                val n = inp.read(tmp, 0, tmp.size)
                conferirCancelamento()
                if (n < 0) break
                out.write(tmp, 0, n)
                medidor?.bytes(token, origem, n)
                Estat.bytes.addAndGet(n.toLong())
            }
        }
        return out.toByteArray()
    }

    // Casa (2026-12-18): B16, lerTudo into a native slot. The socket is read into a small heap array and copied
    // under ReservaNativa's lock; a slot taken back (close, end of session) cancels the download.
    private fun lerNaVaga(c: HttpURLConnection, vaga: ReservaNativa.Vaga, tamanho: Int): Int {
        val origem = PassivoMedidor.origemDe(c.url)
        conferirCancelamento()
        val tmp = ByteArray(64 * 1024)
        var lidos = 0
        c.inputStream.use { inp ->
            while (lidos < tamanho) {
                conferirCancelamento()
                val n = inp.read(tmp, 0, minOf(tmp.size, tamanho - lidos))
                conferirCancelamento()
                if (n < 0) break
                if (!ReservaNativa.escrever(vaga, lidos, tmp, 0, n)) throw cancelado()
                lidos += n
                medidor?.bytes(token, origem, n)
                Estat.bytes.addAndGet(n.toLong())
            }
            if (lidos == tamanho && inp.read() >= 0) throw IOException("pedaco longo: mais de $tamanho bytes")
        }
        return lidos
    }

    private fun soltarSonda(inteira: Boolean) {
        val inp = sondaIn ?: return
        sondaIn = null
        Estat.conexoes.decrementAndGet()
        val c = sondaCon
        sondaCon = null
        if (inteira) {
            if (c != null) ativas.remove(c)
            try { inp.close() } catch (_: IOException) {}
        } else {
            // Disconnect first: closing a half-read body would wait for the rest of it.
            desconectar(c)
            try { inp.close() } catch (_: IOException) {}
        }
    }

    // Bytes of the probe as they arrive; 0 = it ended (or dropped) and the pieces take over from `pos`.
    private fun lerSonda(buffer: ByteArray, offset: Int, length: Int): Int {
        val inp = sondaIn ?: return 0
        medidor?.inicio(token)
        val n = try { inp.read(buffer, offset, minOf(length.toLong(), sondaFim - pos).toInt()) }
            catch (e: IOException) {
                if (foiCancelado(e)) throw cancelado(e)
                Log.w(TAG, "sonda caiu em ${pos - sondaIni} bytes (${e.javaClass.simpleName}); o resto vai por pedaco")
                -1
            } finally { medidor?.fim(token) }
        conferirCancelamento()
        if (n <= 0) {
            soltarSonda(false)
            val u = urlFinal
            val ini = pos
            val ult = sondaFim - 1
            if (u != null) exec?.let { ex -> pedidos[ini] = ex.submit<Pedaco> { baixar(u, ini, ult, null) } }
            return 0
        }
        medidor?.bytes(token, sondaOrigem, n)
        Estat.bytes.addAndGet(n.toLong())
        pos += n
        if (pos >= sondaFim) soltarSonda(sondaToda)
        if (proximoPedido == sondaFim && (pos >= sondaFim || pos - sondaIni >= SONDA_ANTES_DO_POOL)) encher()
        return n
    }

    // Mantem ate conexoes * ADIANTE pedacos pedidos a frente da leitura.
    private fun encher() {
        val ex = exec ?: return
        val u = urlFinal ?: return
        // Casa (2026-12-17): braked host (HTTP 429): one piece downloading and one waiting, not 12 in flight.
        // Casa (2026-12-18): B16. With native slots the read-ahead is bounded by the free slots (up to ~150 MB) instead
        // of 12 heap pieces; with none free it waits for the reader to give one back, unless nothing is queued at all.
        val limite = if (FreioHost.freado(u)) 2 else if (comReserva) Int.MAX_VALUE else conexoes * ADIANTE
        while (pedidos.size < limite && proximoPedido < fim) {
            val ini = proximoPedido
            val ult = minOf(fim, ini + pedacoAtual) - 1
            val vaga = if (comReserva) ReservaNativa.tomar() else null
            if (comReserva && vaga == null && pedidos.isNotEmpty()) break
            if (vaga != null) vagas[ini] = vaga
            pedidos[ini] = ex.submit<Pedaco> { baixar(u, ini, ult, vaga) }
            proximoPedido = ult + 1
        }
    }

    private fun baixar(u: URL, ini: Long, ult: Long, slot: ReservaNativa.Vaga?): Pedaco {
        var ultimoErro: IOException? = null
        var tentativa = 0
        var limitado = 0
        while (tentativa < TENTATIVAS) {
            conferirCancelamento()
            // Casa (2026-12-17): braked host (HTTP 429, FreioHost): one piece at a time for the whole app.
            val vaga = if (FreioHost.freado(u)) FreioHost.vaga(u) else null
            if (vaga != null) {
                try { vaga.acquire() }
                catch (e: InterruptedException) { Thread.currentThread().interrupt(); throw cancelado(e) }
            }
            // One active parallel connection, from connect to the last byte. The others add up in the same second of the
            // meter; nothing is counted twice.
            medidor?.inicio(token)
            Estat.conexoes.incrementAndGet()
            var c: HttpURLConnection? = null
            var foi429 = false
            try {
                c = conectar(u, ini, ult)
                if (c.responseCode != 206) throw RespostaHttp(c.responseCode, "HTTP ${c.responseCode} no pedaco $ini-$ult")
                val tamanho = (ult - ini + 1).toInt()
                val d = if (slot == null) lerTudo(c) else null
                val lidos = d?.size ?: lerNaVaga(c, slot!!, tamanho)
                if (lidos != tamanho) throw IOException("pedaco curto: $lidos de $tamanho")
                // Casa (2026-12-13): body read to the end: the connection stays alive for the next piece (no new TLS).
                ativas.remove(c)
                c = null
                return Pedaco(d, slot, tamanho)
            } catch (e: IOException) {
                ultimoErro = e
                if (foiCancelado(e)) throw cancelado(e)
                // Casa (2026-12-17): the next attempt waits the host's pause in conectar1 and goes one at a time.
                if (e is Limitado429 && ++limitado <= TENTATIVAS_429) foi429 = true
            } finally {
                desconectar(c)
                Estat.conexoes.decrementAndGet()
                medidor?.fim(token)
                vaga?.release()
            }
            if (foi429) continue
            if (tentativa + 1 < TENTATIVAS) esperarTentativa(tentativa)
            tentativa++
        }
        // Casa (2026-12-17): still throttled after the waits: a plain 429, so the Loader may reopen later
        // (that opening finds the host braked and goes single-connection).
        (ultimoErro as? Limitado429)?.let { throw it }
        throw FalhaDownloadParalelo(ultimoErro ?: IOException("pedaco $ini-$ult falhou"))
    }

    override fun read(buffer: ByteArray, offset: Int, length: Int): Int {
        if (length == 0) return 0
        conferirCancelamento()
        unicaIn?.let { inp ->
            // Single connection: only the time INSIDE the read counts as transfer (a stall blocks here); the interval
            // between reads, with ExoPlayer stopped and the buffer full, does not count.
            medidor?.inicio(token)
            val n = try { inp.read(buffer, offset, length).also { conferirCancelamento() } }
                catch (e: IOException) { if (foiCancelado(e)) throw cancelado(e) else throw e }
                finally { medidor?.fim(token) }
            if (n > 0) { medidor?.bytes(token, unicaOrigem, n); Estat.bytes.addAndGet(n.toLong()) }
            if (n < 0) return C.RESULT_END_OF_INPUT
            bytesTransferred(n)
            return n
        }
        if (pos >= fim) return C.RESULT_END_OF_INPUT
        if (sondaIn != null) {
            val n = lerSonda(buffer, offset, length)
            if (n > 0) { bytesTransferred(n); return n }
        }
        var b = buf
        if (b == null || pos >= bufIni + b.tamanho) {
            // Casa (2026-12-18): B16, the slot of the piece just consumed goes back first, so encher() can reuse it.
            soltarAtual()
            val f = pedidos.remove(pos) ?: run { encher(); pedidos.remove(pos) }
                ?: throw IOException("pedaco $pos nao foi pedido")
            // Casa (2026-12-17): a braked host (HTTP 429) may make one piece wait 4 x 30 s plus the queue.
            val prazo = if (urlFinal?.let { FreioHost.freado(it) } == true) 180L else 60L
            b = try { f.get(prazo, TimeUnit.SECONDS) }
                catch (e: java.util.concurrent.ExecutionException) { throw (e.cause as? IOException) ?: IOException(e.cause) }
                catch (e: java.util.concurrent.TimeoutException) { throw IOException("pedaco $pos demorou mais de $prazo s") }
                catch (e: InterruptedException) { Thread.currentThread().interrupt(); throw cancelado(e) }
                catch (e: java.util.concurrent.CancellationException) { throw cancelado(e) }
            conferirCancelamento()
            vagas.remove(pos)   // now owned by buf
            buf = b; bufIni = pos
            encher()
        }
        val off = (pos - bufIni).toInt()
        val n = minOf(length, b!!.tamanho - off)
        val v = b.vaga
        if (v != null) { if (!ReservaNativa.ler(v, off, buffer, offset, n)) throw cancelado() }
        else System.arraycopy(b.dados!!, off, buffer, offset, n)
        pos += n
        bytesTransferred(n)
        return n
    }

    private fun soltarAtual() {
        buf?.vaga?.let { ReservaNativa.soltar(it) }
        buf = null
    }

    override fun getUri(): Uri? = uri

    override fun close() {
        fechado = true
        exec?.shutdownNow()
        exec = null
        for (f in pedidos.values) f.cancel(true)
        pedidos.clear()
        // Casa (2026-12-18): B16. A download thread still running writes nothing more: the slot's generation changes.
        for (v in vagas.values) ReservaNativa.soltar(v)
        vagas.clear()
        comReserva = false
        soltarSonda(false)
        // Interrompe connect/read antigos imediatamente ao buscar outra posicao.
        for (c in ativas.toList()) desconectar(c)
        soltarAtual()
        if (unicaIn != null) Estat.conexoes.decrementAndGet()
        try { unicaIn?.close() } catch (_: IOException) {}
        unicaIn = null
        unicaOrigem = null
        desconectar(unicaCon)
        unicaCon = null
        if (aberto) { aberto = false; transferEnded() }
        uri = null
    }
}

// Casa (18/12/2026): skips exactly n bytes, or throws if the stream ends first.
private fun pularTudo(inp: java.io.InputStream, n: Long) {
    var falta = n
    while (falta > 0) {
        val k = inp.skip(falta)
        if (k > 0) { falta -= k; continue }
        if (inp.read() < 0) throw java.io.EOFException("stream ended $falta bytes before the requested position")
        falta--
    }
}
