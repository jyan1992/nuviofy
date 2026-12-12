package casa.nuviofy.tv

// PASSIVE TELEMETRY OF STREAMFIT (F03): how much the FINAL host of the source delivers while the player plays, with no new network request.
//
// WHAT COUNTS. Media bytes read from the socket by the transfers of ParaleloDataSource itself (the parallel pieces and the single connection), summed PER CLOCK SECOND: the four connections that download at the same time fall into the
// same bucket and add up once, never the sum of each piece's rates measured in different windows. A second only counts if there was active transfer in
// at least 90% of it (COBERTURA_MS) and the player was really playing
// (playWhenReady, in READY/BUFFERING, after the first READY of this session).
// Stall = active transfer with no byte: it counts as zero, and it is exactly the bad stretch the account needs to see.
//
// WHAT DOES NOT COUNT. Delivery to ExoPlayer of pieces already downloaded (memory,
// not network: that is why it is not a TransferListener on read(), which would measure the player's consumption and not the network); cache bytes; pause; idle with a full buffer (no active connection = low coverage = second discarded);
// HLS/DASH manifest/segment (Media3's single connection, does not pass here);
// and the start of the session before the extractor accepts the bytes as media.
//
// DELIVERY. The most recent window (5..48 valid seconds) of the same host, the
// same network (NuvioActivity's epoch) and the same player session. A change of
// host, network or session discards what was there. The C side checks the
// generation and the network again (streamfitpassiva.c) and only accepts the session that is the player's real source. Without a URL: only "esquema://autoridade".
//
// Pure Kotlin (no android.*): the test runs on the JVM with a fake clock.
class PassivoMedidor(
    private val relogio: () -> Long,     // monotonico, ms
    private val parede: () -> Long,      // relogio civil, ms (mesma base do C)
    private val redeAtual: () -> Long,   // epoch conhecido ou 0
    private val entregar: (Entrega) -> Unit,
) {
    class Entrega(val rede: Long, val geracao: Int, val origem: String,
                  val kbps: IntArray, val fimMs: Long)

    companion object {
        const val MAX = 48
        const val MIN = 5
        const val BALDE_MS = 1000L
        const val COBERTURA_MS = 900L
        const val ENTREGA_CADA = 10
        private const val KBPS_MAX = 10_000_000L

        // Published by NuvioActivity together with nativeRedeAlterou.
        @JvmStatic @Volatile var redeGlobal = 0L

        // "https://host[:porta]" with no user, path or query.
        @JvmStatic fun origemDe(u: java.net.URL?): String? {
            if (u == null) return null
            val p = u.protocol?.lowercase() ?: return null
            if (p != "http" && p != "https") return null
            val h = u.host?.lowercase() ?: return null
            if (h.isEmpty()) return null
            val porta = if (u.port < 0 || u.port == u.defaultPort) "" else ":${u.port}"
            return "$p://$h$porta"
        }
    }

    private val trava = Any()
    private var token = 0L
    private var geracao = 0
    private var rede = 0L
    private var tocando = false
    private var midiaValida = false
    private var origem: String? = null
    private var ativos = 0
    private var baldeIni = -1L
    private var baldeBytes = 0L
    private var baldeAtivoMs = 0L
    private var baldeSujo = true
    private var ultimo = 0L
    private val serie = IntArray(MAX)
    private var n = 0
    private var novos = 0
    private var entregou = false

    // New player session (abrirMain). Returns the token that this session's transfers carry; events from another token are ignored.
    fun sessao(geracaoNative: Int): Long = synchronized(trava) {
        token++
        geracao = geracaoNative
        tocando = false; midiaValida = false
        origem = null; ativos = 0
        rede = redeAtual()
        zerarSerie(); baldeIni = -1L
        token
    }

    fun encerrar() = synchronized(trava) {
        token++; geracao = 0; ativos = 0; zerarSerie(); baldeIni = -1L
    }

    // Fio principal: estado do player desta sessao.
    fun estado(tok: Long, tocandoAgora: Boolean, valida: Boolean) {
        val e = synchronized(trava) {
            if (tok != token) return
            val agora = relogio()
            val pronta = rolar(agora)
            if (!tocandoAgora || !valida) baldeSujo = true
            tocando = tocandoAgora; midiaValida = valida
            // A second that starts exactly now carries only the new state.
            if (baldeIni == agora && baldeBytes == 0L && baldeAtivoMs == 0L)
                baldeSujo = !(tocando && midiaValida) || rede == 0L
            pronta
        }
        e?.let(entregar)
    }

    fun inicio(tok: Long) {
        val e = synchronized(trava) {
            if (tok != token) return
            val pronta = rolar(relogio())
            ativos++
            pronta
        }
        e?.let(entregar)
    }

    fun bytes(tok: Long, de: String?, qtd: Int) {
        if (qtd <= 0) return
        val e = synchronized(trava) {
            if (tok != token) return
            val pronta = rolar(relogio())
            if (de == null) { baldeSujo = true; return@synchronized pronta }
            if (de != origem) {
                // Outro host final: a janela anterior nao e deste servidor.
                if (origem != null) { zerarSerie(); baldeSujo = true }
                origem = de
            }
            baldeBytes += qtd
            pronta
        }
        e?.let(entregar)
    }

    fun fim(tok: Long) {
        val e = synchronized(trava) {
            if (tok != token) return
            val pronta = rolar(relogio())
            if (ativos > 0) ativos--
            pronta
        }
        e?.let(entregar)
    }

    private fun zerarSerie() { n = 0; novos = 0; entregou = false }

    // Fecha os baldes vencidos ate `agora`. Chamado sob a trava.
    private fun rolar(agora: Long): Entrega? {
        val r = redeAtual()
        if (r != rede) {
            // Another network: nothing that was there counts, not even the open bucket.
            rede = r; zerarSerie(); baldeSujo = true
        }
        if (baldeIni < 0) { abrirBalde(agora); return null }
        var pronta: Entrega? = null
        var voltas = 0
        while (true) {
            val fimBalde = baldeIni + BALDE_MS
            val ate = minOf(agora, fimBalde)
            if (ativos > 0 && ate > ultimo) baldeAtivoMs += ate - ultimo
            if (ate > ultimo) ultimo = ate
            if (agora < fimBalde) break
            fechar()?.let { pronta = it }
            baldeIni = fimBalde
            baldeBytes = 0; baldeAtivoMs = 0
            baldeSujo = !(tocando && midiaValida) || rede == 0L
            // Long idle with no transfer: skips straight ahead, without iterating seconds.
            if (ativos == 0 && agora - baldeIni > BALDE_MS) { abrirBalde(agora); break }
            if (++voltas > MAX + 2) { abrirBalde(agora); break }
        }
        return pronta
    }

    private fun abrirBalde(agora: Long) {
        baldeIni = agora; ultimo = agora
        baldeBytes = 0; baldeAtivoMs = 0
        baldeSujo = !(tocando && midiaValida) || rede == 0L
    }

    private fun fechar(): Entrega? {
        if (baldeSujo || baldeAtivoMs < COBERTURA_MS || origem == null) return null
        val kbps = baldeBytes * 8 / BALDE_MS   // bits/ms == kbps
        if (kbps > KBPS_MAX) return null
        if (n == MAX) { System.arraycopy(serie, 1, serie, 0, MAX - 1); n-- }
        serie[n++] = kbps.toInt()
        novos++
        if (n < MIN || (entregou && novos < ENTREGA_CADA) || geracao == 0 || rede == 0L) return null
        novos = 0; entregou = true
        return Entrega(rede, geracao, origem!!, serie.copyOf(n), parede())
    }
}
