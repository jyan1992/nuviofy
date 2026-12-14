package casa.nuviofy.tv

import java.util.Locale

// Casa (2026-12-14): the start-up dialog spoke only Italian, Portuguese and English. The language
// table lives in the C, which is exactly what is stuck when this dialog opens, so the few texts
// that matter are here too. What is missing falls back to English.
object TextosArranque {
    private val EN = listOf(
        "Nuviofy stopped responding", "Nuviofy didn't finish opening", "Send log", "Wait", "Exit", "Stuck at: ", "End of log:", "Sending…", "Couldn't send: ")

    private val T = mapOf(
        "es" to listOf("Nuviofy ha dejado de responder", "Nuviofy no terminó de abrirse", "Enviar registro", "Esperar", "Salir", "Se detuvo en: ", "Final del registro:", "Enviando…", "No se pudo enviar: "),
        "fr" to listOf("Nuviofy ne répond plus", "Nuviofy n'a pas fini de s'ouvrir", "Envoyer le journal", "Attendre", "Quitter", "Arrêté à : ", "Fin du journal :", "Envoi…", "Envoi impossible : "),
        "de" to listOf("Nuviofy reagiert nicht mehr", "Nuviofy wurde nicht fertig geöffnet", "Protokoll senden", "Warten", "Beenden", "Angehalten bei: ", "Ende des Protokolls:", "Wird gesendet…", "Senden fehlgeschlagen: "),
        "nl" to listOf("Nuviofy reageert niet meer", "Nuviofy is niet volledig geopend", "Logboek verzenden", "Wachten", "Afsluiten", "Gestopt bij: ", "Einde van logboek:", "Verzenden…", "Verzenden mislukt: "),
        "pl" to listOf("Nuviofy przestało odpowiadać", "Nuviofy nie otworzyło się do końca", "Wyślij dziennik", "Czekaj", "Wyjdź", "Zatrzymano na: ", "Koniec dziennika:", "Wysyłanie…", "Nie udało się wysłać: "),
        "ro" to listOf("Nuviofy nu mai răspunde", "Nuviofy nu a terminat de pornit", "Trimite jurnalul", "Așteaptă", "Ieși", "Oprit la: ", "Sfârșitul jurnalului:", "Se trimite…", "Nu s-a putut trimite: "),
        "tr" to listOf("Nuviofy yanıt vermiyor", "Nuviofy açılışı tamamlayamadı", "Günlüğü gönder", "Bekle", "Çık", "Durduğu yer: ", "Günlüğün sonu:", "Gönderiliyor…", "Gönderilemedi: "),
        "ru" to listOf("Nuviofy не отвечает", "Nuviofy не удалось открыть до конца", "Отправить журнал", "Подождать", "Выйти", "Остановка на: ", "Конец журнала:", "Отправка…", "Не удалось отправить: "),
        "uk" to listOf("Nuviofy не відповідає", "Nuviofy не відкрився до кінця", "Надіслати журнал", "Зачекати", "Вийти", "Зупинка на: ", "Кінець журналу:", "Надсилання…", "Не вдалося надіслати: "),
        "sv" to listOf("Nuviofy svarar inte", "Nuviofy öppnades inte helt", "Skicka logg", "Vänta", "Avsluta", "Stannade vid: ", "Slutet av loggen:", "Skickar…", "Det gick inte att skicka: "),
        "da" to listOf("Nuviofy svarer ikke", "Nuviofy blev ikke færdig med at åbne", "Send log", "Vent", "Afslut", "Stoppede ved: ", "Slutningen af loggen:", "Sender…", "Kunne ikke sende: "),
        "nb" to listOf("Nuviofy svarer ikke", "Nuviofy ble ikke ferdig med å åpne", "Send logg", "Vent", "Avslutt", "Stoppet ved: ", "Slutten av loggen:", "Sender…", "Kunne ikke sende: "),
        "cs" to listOf("Nuviofy přestalo reagovat", "Otevírání Nuviofy se nedokončilo", "Odeslat záznam", "Počkat", "Ukončit", "Zastaveno na: ", "Konec záznamu:", "Odesílání…", "Nepodařilo se odeslat: "),
        "sk" to listOf("Nuviofy prestalo reagovať", "Nuviofy sa neotvorilo do konca", "Odoslať záznam", "Počkať", "Ukončiť", "Zastavené na: ", "Koniec záznamu:", "Odosiela sa…", "Nepodarilo sa odoslať: "),
        "sl" to listOf("Nuviofy se ne odziva", "Nuviofy se ni do konca odprl", "Pošlji dnevnik", "Počakaj", "Izhod", "Ustavljeno pri: ", "Konec dnevnika:", "Pošiljanje…", "Pošiljanje ni uspelo: "),
        "hu" to listOf("A Nuviofy nem válaszol", "A Nuviofy nem tudott teljesen megnyílni", "Napló küldése", "Várakozás", "Kilépés", "Itt állt meg: ", "A napló vége:", "Küldés…", "Nem sikerült elküldeni: "),
        "lt" to listOf("Nuviofy nebeatsako", "Nuviofy nepavyko iki galo atsidaryti", "Siųsti žurnalą", "Laukti", "Išeiti", "Sustojo ties: ", "Žurnalo pabaiga:", "Siunčiama…", "Nepavyko išsiųsti: "),
        "bs" to listOf("Nuviofy ne reaguje", "Nuviofy se nije do kraja otvorio", "Pošalji zapisnik", "Sačekaj", "Izađi", "Zaustavljeno na: ", "Kraj zapisnika:", "Slanje…", "Slanje nije uspjelo: "),
        "sr" to listOf("Nuviofy ne reaguje", "Nuviofy se nije do kraja otvorio", "Pošalji dnevnik", "Sačekaj", "Izađi", "Zaustavljeno na: ", "Kraj dnevnika:", "Slanje…", "Slanje nije uspelo: "),
        "bg" to listOf("Nuviofy не отговаря", "Nuviofy не успя да се отвори докрай", "Изпрати дневника", "Изчакай", "Изход", "Спряло на: ", "Край на дневника:", "Изпращане…", "Неуспешно изпращане: "),
        "el" to listOf("Το Nuviofy δεν αποκρίνεται", "Το Nuviofy δεν ολοκλήρωσε το άνοιγμα", "Αποστολή αρχείου", "Αναμονή", "Έξοδος", "Σταμάτησε στο: ", "Τέλος αρχείου:", "Αποστολή…", "Η αποστολή απέτυχε: "),
        "in" to listOf("Nuviofy berhenti merespons", "Nuviofy tidak selesai dibuka", "Kirim log", "Tunggu", "Keluar", "Berhenti di: ", "Akhir log:", "Mengirim…", "Gagal mengirim: "),
        "vi" to listOf("Nuviofy không phản hồi", "Nuviofy chưa mở xong", "Gửi nhật ký", "Chờ", "Thoát", "Dừng tại: ", "Cuối nhật ký:", "Đang gửi…", "Không gửi được: "),
        "ja" to listOf("Nuviofyが応答しません", "Nuviofyの起動が完了しませんでした", "ログを送信", "待つ", "終了", "停止した箇所: ", "ログの末尾:", "送信中…", "送信できませんでした: "),
        "ar" to listOf("توقف Nuviofy عن الاستجابة", "لم يكتمل فتح Nuviofy", "إرسال السجل", "انتظار", "خروج", "توقف عند: ", "نهاية السجل:", "جارٍ الإرسال…", "تعذّر الإرسال: "),
        "zh" to listOf("Nuviofy 停止响应", "Nuviofy 未能完成启动", "发送日志", "等待", "退出", "停在：", "日志末尾：", "正在发送…", "发送失败："),
        "zh-TW" to listOf("Nuviofy 停止回應", "Nuviofy 未能完成啟動", "傳送記錄", "等待", "離開", "停在：", "記錄結尾：", "正在傳送…", "傳送失敗："),
    )

    fun de(en: String, l: Locale = Locale.getDefault()): String {
        val i = EN.indexOf(en)
        if (i < 0) return en
        val cod = when (val c = l.language) {
            "no", "nn" -> "nb"
            "id" -> "in"
            "hr" -> "bs"
            "zh" -> if (l.script == "Hant" || l.country in setOf("TW", "HK", "MO")) "zh-TW" else "zh"
            else -> c
        }
        return T[cod]?.get(i) ?: en
    }
}
