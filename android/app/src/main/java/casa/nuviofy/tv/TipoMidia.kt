package casa.nuviofy.tv

import androidx.media3.common.MimeTypes
import java.io.InputStream
import java.net.CookieHandler
import java.net.CookieManager
import java.net.HttpURLConnection
import java.net.URI
import java.net.URL

// Casa (2026-12-14): what a link IS, when its address does not say. Media3 picks HLS/DASH only from the
// address, and most live channels of the add-ons have no ".m3u8" in it (proxies, tokens, ".php"): the
// playlist went to the file reader and the channel failed with "container unsupported". After that first
// failure the link is asked ONCE what it is (Content-Type, final address, first bytes) and the player opens
// it again the right way. Links that already play never pay for this. Never logs addresses: they may
// carry a password.
internal object TipoMidia {
    // Some channel servers refuse Android's own name (Dalvik) and accept a browser. Same text as official Nuvio.
    const val NAVEGADOR = "Mozilla/5.0 (Linux; Android 13; Android TV) AppleWebKit/537.36 " +
        "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36"
    private val RECUSAS = setOf(400, 401, 403, 406, 428)
    private const val MAX = 64
    private const val AMOSTRA = 2048
    private const val PRAZO_MS = 6000L   // for the whole question, redirects and second try included

    class Resultado(val mime: String?, val navegador: Boolean)

    private fun <V> memoria() = object : LinkedHashMap<String, V>(16, .75f, true) {
        override fun removeEldestEntry(eldest: MutableMap.MutableEntry<String, V>?) = size > MAX
    }
    private val tipos = memoria<String>()
    private val navegadores = memoria<Boolean>()

    private fun pelaUrl(url: String): String? {
        val u = url.lowercase()
        return if (u.contains(".m3u8") || u.contains("m3u8?")) MimeTypes.APPLICATION_M3U8
        else if (u.contains(".mpd")) MimeTypes.APPLICATION_MPD else null
    }

    /** HLS/DASH type of this link (or MPEG-TS learned from its bytes), or null for an ordinary file (or not known yet). */
    @Synchronized fun de(url: String): String? = tipos[url] ?: pelaUrl(url)
    @Synchronized fun querNavegador(url: String): Boolean = navegadores[url] == true
    @Synchronized fun lembrar(url: String, r: Resultado) {
        if (r.mime != null) tipos[url] = r.mime
        if (r.navegador) navegadores[url] = true
    }

    fun peloConteudo(tipo: String?, bytes: ByteArray): String? {
        // The bytes decide first: servers often label a playlist text/plain or octet-stream, and
        // the reverse (a TS stream labelled mpegurl) also exists.
        val texto = String(bytes, Charsets.UTF_8).trimStart('﻿', ' ', '\t', '\r', '\n').lowercase()
        if (texto.startsWith("#extm3u")) return MimeTypes.APPLICATION_M3U8
        if (texto.startsWith("<") && Regex("<([a-z0-9]+:)?mpd[\\s>]").containsMatchIn(texto)) return MimeTypes.APPLICATION_MPD
        // Casa (2026-12-15): an MPEG-TS stream behind an address that says HLS (".m3u8", or a server that labels it
        // mpegurl). The HLS reader fails it with "container malformed" (3001, the "vaplayer" source of PenguPlay in a
        // Reddit log); as plain TS it plays. The mark is the 0x47 sync byte every 188 bytes. NuvioPlusIPTV falls back
        // to TS on the same error.
        if (bytes.isNotEmpty() && bytes[0] == 0x47.toByte() && (bytes.size <= 188 || bytes[188] == 0x47.toByte()))
            return MimeTypes.VIDEO_MP2T
        if (bytes.isNotEmpty()) return null
        return when (tipo?.substringBefore(';')?.trim()?.lowercase()) {
            "application/vnd.apple.mpegurl", "application/x-mpegurl", "audio/mpegurl", "audio/x-mpegurl" -> MimeTypes.APPLICATION_M3U8
            "application/dash+xml" -> MimeTypes.APPLICATION_MPD
            else -> null
        }
    }

    /** HLS or DASH: the player reads it as a playlist, not as one progressive file. */
    fun adaptativo(url: String): Boolean = de(url).let { it == MimeTypes.APPLICATION_M3U8 || it == MimeTypes.APPLICATION_MPD }

    fun ficheiro(url: String): Boolean = Regex("\\.(mkv|mp4|m4v|avi|mov|webm|wmv|m2ts)$", RegexOption.IGNORE_CASE)
        .containsMatchIn(url.substringBefore('#').substringBefore('?'))

    /** Network thread only. `ua` null = the add-on asked for none. Returns null when nothing new was learned. */
    fun perguntar(url: String, ua: String?, props: Map<String, String>): Resultado? {
        val conhecido = de(url)
        val prazo = System.nanoTime() + PRAZO_MS * 1_000_000L
        for (navegador in if (ua == null && !querNavegador(url)) listOf(false, true) else listOf(false)) {
            val c = conectar(url, ua ?: if (navegador || querNavegador(url)) NAVEGADOR else null, props, prazo) ?: return null
            try {
                if (c.responseCode in RECUSAS) continue
                if (c.responseCode !in 200..299) return null
                val mime = c.inputStream.use { peloConteudo(c.contentType, amostra(it)) }
                return if ((mime != null && mime != conhecido) || navegador) Resultado(mime, navegador) else null
            } finally { c.disconnect() }
        }
        return null
    }

    private fun amostra(entrada: InputStream): ByteArray {
        val b = ByteArray(AMOSTRA)
        var n = 0
        while (n < b.size) {
            val lido = entrada.read(b, n, b.size - n)
            if (lido < 0) break
            n += lido
            // A slow live stream must not hold the answer: the mark is in the very first bytes.
            if (n >= 512) break
        }
        return b.copyOf(n)
    }

    // No Range: several playlist scripts answer 416 to it. Redirects by hand: http <-> https.
    private fun conectar(url: String, ua: String?, props: Map<String, String>, prazo: Long): HttpURLConnection? {
        var u = URL(url)
        repeat(6) {
            val resta = ((prazo - System.nanoTime()) / 1_000_000L).toInt()
            if (resta < 100) return null
            val c = u.openConnection() as HttpURLConnection
            c.connectTimeout = resta
            c.readTimeout = resta
            c.instanceFollowRedirects = false
            for ((k, v) in props) if (!k.equals("Range", true)) c.setRequestProperty(k, v)
            if (ua != null) c.setRequestProperty("User-Agent", ua)
            val codigo = c.responseCode
            if (codigo !in listOf(301, 302, 303, 307, 308)) return c
            val destino = c.getHeaderField("Location")
            c.disconnect()
            u = URL(u, destino ?: return null)
            if (u.protocol != "http" && u.protocol != "https") return null
        }
        return null
    }
}

// Casa (2026-12-14): several live servers give a cookie with the playlist and refuse the pieces of video
// without it. In memory only. It stays out of the way when the add-on sends its own Cookie header, which
// Android would replace instead of joining.
internal object CookiesVideo : CookieHandler() {
    private val cofre = CookieManager()
    @Volatile var ligado = false
    override fun get(uri: URI, pedido: Map<String, List<String>>): Map<String, List<String>> =
        if (ligado) cofre.get(uri, pedido) else emptyMap()
    override fun put(uri: URI, resposta: Map<String, List<String>>) { if (ligado) cofre.put(uri, resposta) }
}
