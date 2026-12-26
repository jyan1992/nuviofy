package casa.nuviofy.tv

import android.graphics.Bitmap
import android.graphics.Canvas
import androidx.media3.common.text.Cue
import java.nio.ByteBuffer
import kotlin.math.roundToInt

// Casa (2026-12-14): picture subtitles. Media3 decodes PGS (Blu-ray), VobSub (DVD) and DVB into
// bitmaps placed by fractions of the subtitle plane; the C side draws one picture in pixels of
// that plane (src/imgsub_gl.c). Several pictures in one group become a single one.
internal class LegendaImagem(val px: ByteArray, val w: Int, val h: Int, val x: Int, val y: Int,
                             val planoW: Int, val planoH: Int) {
    internal class Caixa(val x: Int, val y: Int, val planoW: Int, val planoH: Int)

    companion object {
        private const val LADO_MAX = 4096

        // Matroska's name, the one src/legendasui.c turns into the "PGS"/"VobSub" label. Text
        // formats stay empty: the C side would look for a collector that is not there.
        fun codec(c: String?): String = when {
            c == null -> ""
            c.contains("pgs", true) -> "S_HDMV/PGS"
            c.contains("vobsub", true) -> "S_VOBSUB"
            // Casa (2026-12-18): ASS/SSA of an MKV is drawn by libass in AssLegenda and arrives here as pictures;
            // the name only gives the "ASS" label (src/faixas.c keeps it away from the mkvass collector on Android).
            // Plain SSA text (libass could not start) keeps the empty name, like the other text formats.
            c.equals(AssLegenda.CODEC, true) -> "S_TEXT/ASS"
            else -> ""
        }

        // Position of a picture of bw x bh in pixels of its plane. `size`/`alturaFr` are the
        // picture's fractions of the plane; without them the plane is taken as 1920x1080.
        fun caixa(bw: Int, bh: Int, pos: Float, ancX: Int, line: Float, ancY: Int,
                  size: Float, alturaFr: Float): Caixa {
            val pw = if (size > 0f) (bw / size).roundToInt().coerceAtLeast(bw) else maxOf(1920, bw)
            val ph = if (alturaFr > 0f) (bh / alturaFr).roundToInt().coerceAtLeast(bh)
                     else if (size > 0f) maxOf((pw * 9f / 16f).roundToInt(), bh) else maxOf(1080, bh)
            val fx = if (pos == Cue.DIMEN_UNSET) 0.5f else pos
            val fy = if (line == Cue.DIMEN_UNSET) 0.95f else line
            val ax = if (pos == Cue.DIMEN_UNSET) Cue.ANCHOR_TYPE_MIDDLE else ancX
            val ay = if (line == Cue.DIMEN_UNSET) Cue.ANCHOR_TYPE_END else ancY
            fun lado(f: Float, plano: Int, tam: Int, anc: Int) =
                ((f * plano).roundToInt() - when (anc) {
                    Cue.ANCHOR_TYPE_MIDDLE -> tam / 2
                    Cue.ANCHOR_TYPE_END -> tam
                    else -> 0
                }).coerceIn(0, plano - tam)
            return Caixa(lado(fx, pw, bw, ax), lado(fy, ph, bh, ay), pw, ph)
        }

        fun montar(cues: List<Cue>): LegendaImagem? = try { juntar(cues) } catch (e: OutOfMemoryError) { null }

        private fun juntar(cues: List<Cue>): LegendaImagem? {
            val l = cues.mapNotNull { c ->
                c.bitmap?.takeIf { it.width in 1..LADO_MAX && it.height in 1..LADO_MAX }?.let { b ->
                    // A line NUMBER (text layout) says nothing about a picture.
                    val line = if (c.lineType == Cue.LINE_TYPE_FRACTION) c.line else Cue.DIMEN_UNSET
                    b to caixa(b.width, b.height, c.position, c.positionAnchor, line, c.lineAnchor, c.size, c.bitmapHeight)
                }
            }
            if (l.isEmpty()) return null
            val (b0, c0) = l[0]
            if (l.size == 1) return LegendaImagem(pixels(b0), b0.width, b0.height, c0.x, c0.y, c0.planoW, c0.planoH)
            val x0 = l.minOf { it.second.x }
            val y0 = l.minOf { it.second.y }
            val w = l.maxOf { it.second.x + it.first.width } - x0
            val h = l.maxOf { it.second.y + it.first.height } - y0
            if (w > LADO_MAX || h > LADO_MAX) return null
            val tudo = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
            val tela = Canvas(tudo)
            for ((b, c) in l) tela.drawBitmap(argb(b), (c.x - x0).toFloat(), (c.y - y0).toFloat(), null)
            return LegendaImagem(pixels(tudo), w, h, x0, y0, c0.planoW, c0.planoH)
        }

        private fun argb(b: Bitmap): Bitmap =
            if (b.config == Bitmap.Config.ARGB_8888) b else b.copy(Bitmap.Config.ARGB_8888, false)

        // ARGB_8888 is laid out R,G,B,A in memory, with no row padding for bitmaps made in Java.
        private fun pixels(b: Bitmap): ByteArray {
            val a = argb(b)
            val px = ByteArray(a.width * a.height * 4)
            if (a.rowBytes == a.width * 4) a.copyPixelsToBuffer(ByteBuffer.wrap(px))
            else {
                val t = ByteBuffer.allocate(a.rowBytes * a.height)
                a.copyPixelsToBuffer(t)
                for (i in 0 until a.height) System.arraycopy(t.array(), i * a.rowBytes, px, i * a.width * 4, a.width * 4)
            }
            return px
        }
    }
}
