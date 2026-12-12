// Interface language.
//
// WHY THE TRANSLATION LIVES IN THE TEXT LAYER, and not in each screen: every text that
// reaches the screen goes through text.c. Translating there is ONE point; translating at
// the source would be ~400 places, and the next text written by someone who does not know
// this rule would be born outside the system. The cost of this choice is measured in
// i18n(): a binary search per line drawn, and the lines are already cached by text.c.
//
// THE KEY IS THE PORTUGUESE ITSELF. There is no symbol catalogue ("home.title"), because
// Portuguese is already written throughout the codebase, and swapping everything for
// symbols was the refactoring that would have prevented this from existing. Accepted and
// known consequence: a DYNAMIC text that happens to be identical to a key is also
// translated: a film called exactly "Fontes" would become "Sources". No title in the
// catalogue collides with today's keys; if one ever does, the way out is to remove the key
// from the table, not to translate at the source.
//
// WHAT DOES NOT PASS THROUGH HERE: text built with snprintf ("Temporada %d"). The final
// string never matches a key. Those stay in Portuguese until they are handled one by one,
// and the list of them is in FERRAMENTAS.md.
#ifndef NV_IDIOMA_H
#define NV_IDIOMA_H

// Returns `s` translated when the language is NOT Portuguese (English or any of the other
// 28 in idiomacod.h: ro, uk, ru, fr, de, es, it, nl, pl, tr, pt-PT, sv, da, no, cs, sk, sl,
// hu, lt, bs, sr, bg, el, id, vi, ja, zh-CN, zh-TW) and the key exists; otherwise it returns
// `s` itself. Never returns NULL if `s` is not NULL, and the pointer returned lives as long
// as the program (static table).
const char *i18n(const char *s);

// Month name for a written-out DATE ("29 de julho de 2026"), month = 1..12, `nomePt` = the
// Portuguese name that is the table key. It exists because Russian, Ukrainian, Polish,
// Czech, Slovak, Slovenian, Lithuanian, Bosnian, Serbian and Greek decline: "29 июля",
// "29 lipca", not "29 июль". But the calendar's month heading ("Julho 2026") asks for the
// dictionary form, and the table has ONE translation per key. In the other languages it is
// i18n(nomePt). (Japanese and Chinese do not go through here: their date is numeric, see
// idioma_data_extenso_especial.)
const char *idioma_mes_data(int mes, const char *nomePt);

// Survey of the strings that REALLY reach the screen, to build the table without guessing.
// Enabled by environment:
//     NUVIO_TEXTO_DUMP=/tmp/textos.txt bash tools/mac.sh
// Each new string is appended once. Without the variable it costs nothing beyond a
// null-pointer test.
void idioma_registrar(const char *s);

#endif
