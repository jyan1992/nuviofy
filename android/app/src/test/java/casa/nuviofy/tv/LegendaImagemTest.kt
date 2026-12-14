package casa.nuviofy.tv

import androidx.media3.common.text.Cue
import org.junit.Assert.*
import org.junit.Test

class LegendaImagemTest {
    private val st = Cue.ANCHOR_TYPE_START
    private val un = Cue.DIMEN_UNSET

    @Test fun pgsVoltaAosPixelsDoPlano() {
        val c = LegendaImagem.caixa(801, 97, 560f / 1920, st, 940f / 1080, st, 801f / 1920, 97f / 1080)
        assertEquals(listOf(560, 940, 1920, 1080), listOf(c.x, c.y, c.planoW, c.planoH))
    }
    @Test fun semPosicaoFicaEmbaixoNoMeio() {
        val c = LegendaImagem.caixa(400, 100, un, Cue.TYPE_UNSET, un, Cue.TYPE_UNSET, un, un)
        assertEquals(listOf(760, 926, 1920, 1080), listOf(c.x, c.y, c.planoW, c.planoH))
    }
    @Test fun nuncaSaiDoPlano() {
        val c = LegendaImagem.caixa(400, 100, 0.95f, st, 1.2f, st, 400f / 1920, 100f / 1080)
        assertEquals(1520, c.x); assertEquals(980, c.y)
    }
    @Test fun codecSoDeImagem() {
        assertEquals("S_HDMV/PGS", LegendaImagem.codec("application/pgs"))
        assertEquals("S_VOBSUB", LegendaImagem.codec("application/vobsub"))
        assertEquals("", LegendaImagem.codec("application/x-subrip"))
        assertEquals("", LegendaImagem.codec(null))
    }
}
