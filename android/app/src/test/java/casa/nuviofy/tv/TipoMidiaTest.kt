package casa.nuviofy.tv

import androidx.media3.common.MimeTypes
import org.junit.After
import org.junit.Assert.*
import org.junit.Before
import org.junit.Test
import java.net.InetAddress
import java.net.ServerSocket
import java.util.concurrent.ConcurrentHashMap
import kotlin.concurrent.thread

class TipoMidiaTest {
    private class Pedido(val cab: Map<String, String>) { val extra = StringBuilder() }
    private val srv = ServerSocket(0, 20, InetAddress.getByName("127.0.0.1"))
    private val base = "http://127.0.0.1:${srv.localPort}"
    private val rotas = ConcurrentHashMap<String, (Pedido) -> Triple<Int, String, String>>()
    @Volatile private var pedidos = 0
    private val lista = "\uFEFF#EXTM3U\n#EXT-X-VERSION:3\n"

    private fun servir(caminho: String, f: (Pedido) -> Triple<Int, String, String>) { rotas[caminho] = f }
    @Before fun subir() {
        thread(isDaemon = true) {
            while (!srv.isClosed) try {
                srv.accept().use { s ->
                    val r = s.getInputStream().bufferedReader()
                    val caminho = r.readLine().split(' ')[1].substringBefore('?')
                    val cab = generateSequence { r.readLine()?.takeIf { it.isNotEmpty() } }
                        .associate { it.substringBefore(':').lowercase() to it.substringAfter(':').trim() }
                    pedidos++
                    val p = Pedido(cab)
                    val (codigo, tipo, corpo) = rotas[caminho]!!(p)
                    val b = corpo.toByteArray()
                    s.getOutputStream().write(("HTTP/1.1 $codigo X\r\nContent-Type: $tipo\r\nContent-Length: ${b.size}\r\n" +
                        "Connection: close\r\n${p.extra}\r\n").toByteArray() + b)
                }
            } catch (_: Exception) { }
        }
    }
    @After fun descer() = srv.close()

    @Test fun playlistSemExtensaoERedirecionada() {
        servir("/canal.php") { it.extra.append("Location: /vivo/7\r\n"); Triple(302, "text/html", "") }
        servir("/vivo/7") { Triple(200, "text/plain", lista) }
        val u = "$base/canal.php?id=7"
        assertNull(TipoMidia.de(u))
        val r = TipoMidia.perguntar(u, null, emptyMap())!!
        assertEquals(MimeTypes.APPLICATION_M3U8, r.mime); assertFalse(r.navegador)
        TipoMidia.lembrar(u, r)
        assertEquals(MimeTypes.APPLICATION_M3U8, TipoMidia.de(u))
    }
    @Test fun filmeConhecido() {
        assertTrue(TipoMidia.ficheiro("https://a/b/Film.MKV?token=1"))
        assertFalse(TipoMidia.ficheiro("https://a/canal.php?f=x.mp4"))
    }
    @Test fun dash() {
        servir("/d") { Triple(200, "application/octet-stream", "<?xml version=\"1.0\"?>\n<MPD xmlns=\"x\">") }
        assertEquals(MimeTypes.APPLICATION_MPD, TipoMidia.perguntar("$base/d", null, emptyMap())!!.mime)
    }
    @Test fun servidorQueRecusaDalvik() {
        servir("/ua") { if (it.cab["user-agent"].orEmpty().startsWith("Mozilla/")) Triple(200, "x/y", lista) else Triple(403, "text/html", "no") }
        val r = TipoMidia.perguntar("$base/ua", null, emptyMap())!!
        assertTrue(r.navegador); assertEquals(MimeTypes.APPLICATION_M3U8, r.mime)
        // The add-on's own User-Agent is never replaced.
        pedidos = 0
        assertNull(TipoMidia.perguntar("$base/ua", "Addon/1", emptyMap())); assertEquals(1, pedidos)
    }
    @Test fun cabecalhosDoAddon() {
        servir("/ref") { if (it.cab["referer"] == "https://site/") Triple(200, "a/b", lista) else Triple(403, "a/b", "") }
        assertNotNull(TipoMidia.perguntar("$base/ref", "A", mapOf("Referer" to "https://site/", "Range" to "bytes=5-")))
    }
    @Test fun ficheiroOuPaginaNaoAprendeNada() {
        servir("/f") { Triple(200, "video/mp4", "\u0000\u0000ftypisom") }
        servir("/h") { Triple(200, "text/html", "<html>offline</html>") }
        servir("/t") { Triple(200, "application/vnd.apple.mpegurl", "G@\u0000\u0010binary") }
        servir("/n") { Triple(404, "text/html", "x") }
        for (p in listOf("/f", "/h", "/t", "/n")) assertNull(p, TipoMidia.perguntar(base + p, null, emptyMap()))
    }

    // Casa (2026-12-15): TS bytes behind an HLS-looking address (PenguPlay "vaplayer", 3001).
    @Test fun tsPeloConteudo() {
        val ts = ByteArray(376).also { it[0] = 0x47; it[188] = 0x47 }
        assertEquals(MimeTypes.VIDEO_MP2T, TipoMidia.peloConteudo("application/vnd.apple.mpegurl", ts))
        val falso = ByteArray(376).also { it[0] = 0x47; it[188] = 0x11 }
        assertNull(TipoMidia.peloConteudo("video/mp2t", falso))
    }
}
