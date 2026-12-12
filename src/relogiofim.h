#ifndef NV_RELOGIOFIM_H
#define NV_RELOGIOFIM_H
// "ENDS AT HH:MM" OF THE PLAYER AND OF THE PAUSE SCREEN (issue #213).
//
// The report was "Ends at 1", always "1", with the top clock right. The strftime was
// right; the BUFFER was not: the player built the phrase in fim[32], and the Russian
// translation "Заканчивается в %s" already takes 30 bytes in UTF-8 (Cyrillic is 2 bytes
// per letter). Only 1 byte was left for the hour and the NUL: "Заканчивается в 1" , 
// and the "1" is the first digit of any hour between 10:00 and 19:59. The Greek
// ("Τελειώνει στις %s") was cut the same way. The pause used fim[40] and barely fit.
// tests/relogiofim.c sweeps the 30 languages.
//
// The hour follows the TV's SETTING (Settings > Clock format), like the top clock and
// the island: 24 h by default, "9:10 PM" with the 12 h clock on. The Tizen report ("ends
// at 21:10" with the clock at 12 h) was the strftime "%H:%M" fixed here; hora_tela()
// (horafmt.h) is the same one the top clock uses. RELOGIO_FIM_MAX also fits a 12 h hour
// ("11:59 PM") in the longest translation, and h2[16] fits "12:59 PM" with room to spare.
#include "horafmt.h"
#include "idioma.h"
#include <stdio.h>
#include <time.h>

#define RELOGIO_FIM_MAX 128

// `fim` com RELOGIO_FIM_MAX bytes. `falta` em segundos (negativo vale 0).
static inline void relogio_fim(char *fim, size_t tam, time_t agora, double falta) {
  time_t t2 = agora + (time_t)(falta > 0.0 ? falta : 0.0);
  struct tm lf;
  char h2[16];
  localtime_r(&t2, &lf);
  hora_tela(h2, sizeof h2, &lf);
  // i18n IN THE FORMAT: an assembled phrase does not match a key (issue #12). The "a" with
  // grave accent is written as \xc3\xa0, with the literal split in two.
  snprintf(fim, tam, i18n("Termina \xc3\xa0" "s %s"), h2);
}

// THE SAME PHRASE IN THE PLAYER ISLAND PILL (plrilha.c): "ends at 22:41", in lowercase
// after the hour, as in the Glass UI mockup. Same buffer.
static inline void relogio_fim_ilha(char *fim, size_t tam, time_t agora, double falta) {
  time_t t2 = agora + (time_t)(falta > 0.0 ? falta : 0.0);
  struct tm lf;
  char h2[16];
  localtime_r(&t2, &lf);
  hora_tela(h2, sizeof h2, &lf);
  snprintf(fim, tam, i18n("termina \xc3\xa0" "s %s"), h2);
}

#endif
