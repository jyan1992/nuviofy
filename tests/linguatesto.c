// Casa (2026-12-14): the plot in a language nobody asked for (src/linguatesto.h).
#include <assert.h>
#include "linguatesto.h"
int main(void) {
  const char *ja = "28歳の会社員・テルコ(岸井ゆきの)は、マモル(成田凌)のことが好きになって以来、仕事や友人がどうでもよくなるほど";
  const char *ko = "어느 날 갑자기 사라진 남자를 찾아 나선 형사의 이야기";
  const char *zh = "一名年轻的警察在调查一起谋杀案时发现了一个隐藏多年的秘密并且陷入危险之中无法自拔的故事";
  const char *it = "Un poliziotto di New York scopre che il suo collega è coinvolto nella morte della moglie e che gli indizi sono stati nascosti.";
  const char *en = "A police officer finds out that his partner is involved in the death of the mayor, and they must run from the mob.";
  const char *fr = "Dans une petite ville, les habitants découvrent que le maire est au centre des disparitions et que les enfants ont peur pour leur avenir avec lui.";
  const char *es = "El detective y su compañera investigan los crímenes de una ciudad en la que los secretos del pasado vuelven para destruir sus vidas.";
  const char *de = "Der Polizist und die Ärztin sind auf der Flucht, und das Geheimnis von dem alten Mann ist nicht sicher.";
  const char *ru = "Молодой полицейский расследует убийство и находит старую тайну.";
  const char *misto = "The story of Teruko (岸井ゆきの) and Mamoru (成田凌), two friends who live in Tokyo and share their days.";
  assert(lt_estrangeiro(ja, "it-IT")); assert(lt_estrangeiro(ja, "en-US")); assert(lt_estrangeiro(ja, "ko-KR"));
  assert(!lt_estrangeiro(ja, "ja-JP")); assert(lt_estrangeiro(ja, "zh-CN") == 1 );
  assert(lt_estrangeiro(ko, "it-IT")); assert(!lt_estrangeiro(ko, "ko-KR"));
  assert(lt_estrangeiro(zh, "it-IT")); assert(lt_estrangeiro(zh, "ja-JP")); assert(!lt_estrangeiro(zh, "zh-TW"));
  assert(lt_estrangeiro(ru, "it-IT")); assert(!lt_estrangeiro(ru, "uk-UA"));
  assert(!lt_estrangeiro(it, "it-IT")); assert(!lt_estrangeiro(en, "it-IT")); assert(!lt_estrangeiro(en, "ru-RU"));
  assert(lt_estrangeiro(fr, "it-IT")); assert(lt_estrangeiro(es, "it-IT")); assert(lt_estrangeiro(de, "it-IT"));
  assert(!lt_estrangeiro(fr, "fr-FR")); assert(!lt_estrangeiro(es, "es-MX")); assert(!lt_estrangeiro(de, "de-DE"));
  assert(lt_estrangeiro(it, "en-US"));
  assert(!lt_estrangeiro(fr, "nl-NL"));       // language not in the word table: nothing is guessed
  assert(!lt_estrangeiro(misto, "it-IT"));    // foreign names inside an English text
  assert(!lt_estrangeiro("", "it-IT")); assert(!lt_estrangeiro(NULL, "it-IT")); assert(!lt_estrangeiro(ja, ""));
  assert(!lt_estrangeiro("1917", "it-IT")); assert(!lt_estrangeiro("Le due vite", "it-IT"));
  assert(lt_estrangeiro("28\xe6\xad\xb3\xe3\x81\xae\xe4\xbc", "it-IT"));   // cut in the middle of a letter
  puts("linguatesto: OK");
  return 0;
}
