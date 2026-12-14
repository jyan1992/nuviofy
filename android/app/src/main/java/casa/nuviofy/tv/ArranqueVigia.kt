package casa.nuviofy.tv

import android.app.AlertDialog
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.Process
import android.os.SystemClock
import android.util.Log
import android.widget.TextView
import org.json.JSONObject
import java.io.File
import java.io.RandomAccessFile
import java.net.HttpURLConnection
import java.net.URL
import java.util.Locale

// START-UP WATCHDOG (#266). Android 11 TVs (TCL 43P745, Shield, a box) open on a
// black screen, Back does not exit and no log arrives: sending the record requires an
// account, and they do not even get to the login. This watchdog runs on the UI thread,
// which stays free even with the C main() stuck, and reads from the C the step
// (android_etapa) and the frame counter (android_quadro):
//   - no frame within ARRANQUE_MS with the app in front, or
//   - the loop stalled for PARADO_MS after having already drawn, or
//   - Back pressed with the C not drawing (SDL delivers Back to the C, which, stuck,
//     never answers: this was the "can't get out, only restarting" problem),
// it opens an Android dialog (its own window, over SDL's SurfaceView) with the step,
// the end of the log, "Send record" (no account) and "Exit".
class ArranqueVigia(private val act: NuvioActivity) {
    companion object {
        const val ARRANQUE_MS = 25_000L
        const val PARADO_MS = 30_000L
        const val VOLTAR_PARADO_MS = 5_000L
        private const val TAG = "Nuvio"
    }

    private val h = Handler(Looper.getMainLooper())
    private val nascido = SystemClock.elapsedRealtime()
    private var naFrente = false
    private var naFrenteDesde = 0L
    private var ultQuadros = -1L
    private var ultMudou = SystemClock.elapsedRealtime()
    private var adiadoAte = 0L
    private var dialogo: AlertDialog? = null
    private var texto: TextView? = null
    private var enviando = false
    private val lang = Locale.getDefault().language

    private fun t(it: String, pt: String, en: String) = when (lang) {
        "it" -> it
        "pt" -> pt
        else -> TextosArranque.de(en)
    }

    private val tique = object : Runnable {
        override fun run() {
            verificar()
            h.postDelayed(this, 1000)
        }
    }

    fun iniciar() { if (!desligado) h.postDelayed(tique, 1000) }
    fun parar() { h.removeCallbacksAndMessages(null); dialogo?.dismiss(); dialogo = null }
    fun frente(sim: Boolean) {
        naFrente = sim
        val agora = SystemClock.elapsedRealtime()
        if (sim) { naFrenteDesde = agora; ultMudou = agora }
    }

    private fun quadros(): Long = try { act.nativeQuadros() } catch (_: Throwable) { -1L }
    private fun etapa(): String = try { act.nativeEtapa() } catch (_: Throwable) { "lib-nao-carregou" }

    private fun verificar() {
        val agora = SystemClock.elapsedRealtime()
        val q = quadros()
        // A presented frame proves the app opened: the watchdog switches off for good (false
        // positive on the TCL: the profile picker was already on screen).
        if (q > 0 || etapa() == "pronto") { desligar(); return }
        if (q != ultQuadros) { ultQuadros = q; ultMudou = agora }
        if (dialogo != null || !naFrente || agora < adiadoAte) return
        val travou = if (q <= 0) agora - maxOf(nascido, naFrenteDesde) >= ARRANQUE_MS
                     else agora - maxOf(ultMudou, naFrenteDesde) >= PARADO_MS
        if (travou) mostrar(if (q <= 0) "sem-quadro" else "laco-parado")
    }

    private var desligado = false
    private fun desligar() {
        desligado = true
        h.removeCallbacksAndMessages(null)
    }

    // Back: true = the watchdog took care of it (the C is not answering). Only with ZERO
    // frames presented and more than VOLTAR_PARADO_MS since the process started.
    fun voltar(): Boolean {
        if (desligado) return false
        val agora = SystemClock.elapsedRealtime()
        if (quadros() > 0 || etapa() == "pronto") { desligar(); return false }
        if (agora - nascido < VOLTAR_PARADO_MS) return false
        if (dialogo == null) mostrar("voltar")
        return true
    }

    private fun estadoJava(): String =
        act.estadoSdl()

    private fun resumo(motivo: String): String {
        val seg = (SystemClock.elapsedRealtime() - nascido) / 1000
        return "[vigia] motivo=$motivo etapa=${etapa()} quadros=${quadros()} t=${seg}s " +
            "${estadoJava()} tv=${Build.MANUFACTURER} ${Build.MODEL} android=${Build.VERSION.RELEASE} " +
            "abi=${Build.SUPPORTED_ABIS.firstOrNull() ?: "?"}"
    }

    private fun mostrar(motivo: String) {
        val linha = resumo(motivo)
        Log.w(TAG, linha)
        val corpo = TextView(act).apply {
            setPadding(48, 24, 48, 0)
            textSize = 13f
            text = mensagem(motivo, null)
        }
        texto = corpo
        val d = AlertDialog.Builder(act, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle(if (motivo == "laco-parado") t("Nuviofy ha smesso di rispondere", "O Nuviofy parou de responder", "Nuviofy stopped responding")
                      else t("Nuviofy non ha finito di aprirsi", "O Nuviofy não terminou de abrir", "Nuviofy didn't finish opening"))
            .setView(corpo)
            .setPositiveButton(t("Invia registro", "Enviar registro", "Send log"), null)
            .setNeutralButton(t("Attendi", "Esperar", "Wait"), null)
            .setNegativeButton(t("Esci", "Sair", "Exit"), null)
            .setCancelable(true)
            .setOnCancelListener { sair() }   // Back in the dialog = exit
            .create()
        d.setOnShowListener {
            d.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener { enviar(motivo, linha) }
            d.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener {
                adiadoAte = SystemClock.elapsedRealtime() + 30_000
                d.dismiss(); dialogo = null
            }
            d.getButton(AlertDialog.BUTTON_NEGATIVE).setOnClickListener { sair() }
            d.getButton(AlertDialog.BUTTON_POSITIVE).requestFocus()
        }
        dialogo = d
        try { d.show() } catch (e: Exception) { Log.w(TAG, "vigia: dialogo falhou: $e"); dialogo = null }
    }

    private fun mensagem(motivo: String, status: String?): String {
        val sb = StringBuilder()
        sb.append(t("Si è fermato a: ", "Parou em: ", "Stuck at: ")).append(etapa())
            .append("  (").append(motivo).append(", ")
            .append((SystemClock.elapsedRealtime() - nascido) / 1000).append(" s)\n")
        sb.append("${Build.MANUFACTURER} ${Build.MODEL} · Android ${Build.VERSION.RELEASE} · ${estadoJava()}\n")
        if (status != null) sb.append('\n').append(status).append('\n')
        sb.append('\n').append(t("Fine del registro:", "Fim do registro:", "End of log:")).append('\n')
        sb.append(fimDoLog(1500).lines().takeLast(10).joinToString("\n"))
        return sb.toString()
    }

    private fun arquivoLog() = File(act.cacheDir, "logs/nuvio.log")

    private fun fimDoLog(max: Int): String = try {
        RandomAccessFile(arquivoLog(), "r").use { f ->
            val n = f.length()
            val de = if (n > max) n - max else 0
            f.seek(de)
            val b = ByteArray((n - de).toInt())
            f.readFully(b)
            String(b, Charsets.UTF_8)
        }
    } catch (_: Exception) { t("(nessun nuvio.log)", "(sem nuvio.log)", "(no nuvio.log)") }

    // The process's own logcat, only the SDL/EGL/Java tags of the app (the C's "nuvio"
    // mirror is already in the file, and the player may log URLs).
    private fun logcat(): String = try {
        val p = Runtime.getRuntime().exec(arrayOf("logcat", "-d", "-t", "300", "-v", "time",
            "--pid=${Process.myPid()}", "-s", "SDL:V", "SDL/APP:V", "SDLActivity:V", "Nuvio:V",
            "libEGL:V", "EGL_emulation:V", "AndroidRuntime:V", "DEBUG:V"))
        val s = p.inputStream.bufferedReader().readText()
        p.waitFor()
        s.takeLast(20 * 1024)
    } catch (e: Exception) { t("(logcat non disponibile: $e)", "(logcat indisponivel: $e)", "(logcat unavailable: $e)") }

    private fun enviar(motivo: String, linha: String) {
        if (enviando) return
        enviando = true
        texto?.text = mensagem(motivo, t("Invio…", "Enviando…", "Sending…"))
        val base = try { act.nativeRecUrl() } catch (_: Throwable) { "" }
        Thread({
            val st = try {
                if (base.isEmpty()) throw IllegalStateException(t("invio non disponibile in questa build", "envio indisponível nesta build", "upload unavailable in this build"))
                val log = fimDoLog(40 * 1024)
                val corpo = JSONObject()
                    .put("versao", versao())
                    .put("plataforma", "android")
                    .put("quando", "arranque $motivo")
                    .put("tv", "${Build.MANUFACTURER}-${Build.MODEL}")
                    .put("texto", "$linha\n--- nuvio.log ---\n$log\n--- logcat ---\n${logcat()}")
                    .toString().toByteArray(Charsets.UTF_8)
                val c = URL("$base/v1/registro/arranque").openConnection() as HttpURLConnection
                c.connectTimeout = 15_000; c.readTimeout = 20_000
                c.requestMethod = "POST"; c.doOutput = true
                c.setRequestProperty("Content-Type", "application/json")
                c.outputStream.use { it.write(corpo) }
                val code = c.responseCode
                val resp = try { (if (code < 400) c.inputStream else c.errorStream)?.bufferedReader()?.readText() ?: "" }
                           catch (_: Exception) { "" }
                c.disconnect()
                val cod = try { JSONObject(resp).optString("codigo", "") } catch (_: Exception) { "" }
                if (code in 200..299 && cod.isNotEmpty())
                    t("Inviato. Codice del registro: $cod", "Enviado. Código do registro: $cod", "Sent. Log code: $cod")
                else if (code in 200..299) t("Inviato.", "Enviado.", "Sent.")
                else t("Non è stato possibile inviare (HTTP $code).", "Não foi possível enviar (HTTP $code).", "Couldn't send (HTTP $code).")
            } catch (e: Exception) {
                t("Non è stato possibile inviare: ", "Não foi possível enviar: ", "Couldn't send: ") + (e.message ?: e.javaClass.simpleName)
            }
            Log.w(TAG, "[vigia] envio: $st")
            h.post { enviando = false; texto?.text = mensagem(motivo, st) }
        }, "nuvio-vigia-envio").start()
    }

    private fun versao(): String = try {
        act.packageManager.getPackageInfo(act.packageName, 0).versionName ?: ""
    } catch (_: Exception) { "" }

    // Really exits: the C thread may be stuck, so no waiting for the SDL join (onDestroy):
    // it kills the process; the next opening starts clean.
    fun sair() {
        Log.w(TAG, "[vigia] saindo pelo vigia (etapa=${etapa()})")
        try { act.finishAndRemoveTask() } catch (_: Exception) {}
        Process.killProcess(Process.myPid())
    }
}
