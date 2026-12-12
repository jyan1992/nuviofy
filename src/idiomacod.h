// Codes of the interface languages and the pieces of text that depend only on the
// language (abbreviated month, uppercase in UTF-8). No dependency on ajustes.h:
// cwordem.c and noticias.c are compiled in isolation by tests and cannot pull in
// the graphics library just because of a number.
//
// THE NUMBER IS WHAT IS STORED in ajustes.txt (AJ_IDIOMA): 0 and 1 are the two
// long-standing languages, and they stayed where they were so as not to change the
// language of those who already chose one. New ones go at the END; never reorder.
#ifndef NV_IDIOMACOD_H
#define NV_IDIOMACOD_H

#include <stddef.h>
#include <stdio.h>
#include <string.h>

enum { IDIOMA_PT = 0, IDIOMA_EN = 1, IDIOMA_RO = 2, IDIOMA_UK = 3, IDIOMA_RU = 4,
       IDIOMA_FR = 5, IDIOMA_DE = 6, IDIOMA_ES = 7,
       // The 22 of 2026-09: they go at the END, in the order they were integrated.
       // PTPT is European Portuguese (PT is the Brazilian one); SR is Serbian in Latin
       // script; ZHCN/ZHTW are Simplified and Traditional Chinese.
       IDIOMA_IT = 8, IDIOMA_NL = 9, IDIOMA_PL = 10, IDIOMA_TR = 11, IDIOMA_PTPT = 12,
       IDIOMA_SV = 13, IDIOMA_DA = 14, IDIOMA_NO = 15, IDIOMA_CS = 16, IDIOMA_SK = 17,
       IDIOMA_SL = 18, IDIOMA_HU = 19, IDIOMA_LT = 20, IDIOMA_BS = 21, IDIOMA_SR = 22,
       IDIOMA_BG = 23, IDIOMA_EL = 24, IDIOMA_ID = 25, IDIOMA_VI = 26, IDIOMA_JA = 27,
       IDIOMA_ZHCN = 28, IDIOMA_ZHTW = 29,
       IDIOMA_AR = 30,
       IDIOMA_N = 31 };

// ISO 639-1 code of the interface language ("pt", "en", "ro", "uk", "ru", "fr",
// "de", "es", "it", "nl"... "ja", "zh"). European Portuguese is also "pt",
// Simplified and Traditional Chinese are also "zh", and Norwegian is "no". It is
// the same that Trakt puts in `language` of a comment, and the prefix of
// "pt-BR"/"ru-RU" that TMDB receives, so it lives here, next to the codes, and not
// in each consumer.
static inline const char *idioma_iso(int idioma) {
  switch (idioma) {
    case IDIOMA_EN: return "en";
    case IDIOMA_RO: return "ro";
    case IDIOMA_UK: return "uk";
    case IDIOMA_RU: return "ru";
    case IDIOMA_FR: return "fr";
    case IDIOMA_DE: return "de";
    case IDIOMA_ES: return "es";
    case IDIOMA_IT: return "it";
    case IDIOMA_NL: return "nl";
    case IDIOMA_PL: return "pl";
    case IDIOMA_TR: return "tr";
    case IDIOMA_SV: return "sv";
    case IDIOMA_DA: return "da";
    case IDIOMA_NO: return "no";
    case IDIOMA_CS: return "cs";
    case IDIOMA_SK: return "sk";
    case IDIOMA_SL: return "sl";
    case IDIOMA_HU: return "hu";
    case IDIOMA_LT: return "lt";
    case IDIOMA_BS: return "bs";
    case IDIOMA_SR: return "sr";
    case IDIOMA_BG: return "bg";
    case IDIOMA_EL: return "el";
    case IDIOMA_ID: return "id";
    case IDIOMA_VI: return "vi";
    case IDIOMA_JA: return "ja";
    case IDIOMA_ZHCN: case IDIOMA_ZHTW: return "zh";
    case IDIOMA_AR: return "ar";
    default:        return "pt";   // IDIOMA_PT e IDIOMA_PTPT
  }
}

// 1 = the interface writes the decimal with a POINT ("8.4"); 0 = with a comma
// ("8,4"). English, Japanese, Chinese and Arabic (with Western digits) use a
// point; the other languages use a comma.
static inline int idioma_ponto_decimal(int idioma) {
  return idioma == IDIOMA_EN || idioma == IDIOMA_JA || idioma == IDIOMA_ZHCN ||
         idioma == IDIOMA_ZHTW || idioma == IDIOMA_AR;
}

// Integer grouping follows the selected UI locale, independent of LC_NUMERIC.
static inline void idioma_inteiro(int idioma, int valor, char *out, unsigned cap) {
  char raw[32];
  const char *sep = idioma_ponto_decimal(idioma) ? "," : ".";
  switch (idioma) {
    case IDIOMA_FR: case IDIOMA_RU: case IDIOMA_UK: case IDIOMA_PL:
    case IDIOMA_SV: case IDIOMA_NO: case IDIOMA_CS: case IDIOMA_SK:
    case IDIOMA_HU: case IDIOMA_LT: sep=" "; break;
    default: break;
  }
  snprintf(raw,sizeof raw,"%d",valor);
  unsigned n=(unsigned)strlen(raw), pos=0;
  for (unsigned i=0;i<n && pos+1<cap;i++) {
    if (i && raw[i-1]!='-' && (n-i)%3==0 && pos+2<cap) out[pos++]=*sep;
    out[pos++]=raw[i];
  }
  if (cap) out[pos]=0;
}

// Changes, IN PLACE, the decimal point of an already built text into a comma when
// the language writes with a comma: "24.1 mi" -> "24,1 mi". It only touches a
// point between two digits, so "E1. Piloto" and "1.5" are told apart.
// snprintf("%.1f") always comes out with a point (main.c fixes LC_NUMERIC "C");
// every screen sentence with a decimal goes through here after the snprintf.
static inline void idioma_decimal_texto(char *s, int idioma) {
  char *p;
  if (!s || idioma_ponto_decimal(idioma)) return;
  for (p = s; *p; p++)
    if (*p == '.' && p > s && p[-1] >= '0' && p[-1] <= '9' && p[1] >= '0' && p[1] <= '9') *p = ',';
}

// 1 = the date writes the YEAR FIRST and the month as a number + 月 ("2026年9月21日"):
// Japanese and the two Chinese. There the date does not go through the
// "%d %s %d" model of the other languages, which is what the tables translate.
static inline int idioma_data_asiatica(int idioma) {
  return idioma == IDIOMA_JA || idioma == IDIOMA_ZHCN || idioma == IDIOMA_ZHTW;
}

// Abbreviated month, m0 = 0..11. In English the capitalization is the language's
// ("Sep"); in the others it follows the current use of each language: lowercase
// in Portuguese, Spanish, Italian, Dutch, Polish ("set", "sep", "wrz"), initial
// capital in Turkish, Greek and Indonesian ("Eyl", "Σεπ", "Sep"). Japanese and
// Chinese have no abbreviation: the month is the number plus 月 ("9月"), and
// Vietnamese writes "thg 9".
static inline const char *idioma_mes_curto(int idioma, int m0) {
  static const char *EN[] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
  static const char *PT[] = { "jan","fev","mar","abr","mai","jun","jul","ago","set","out","nov","dez" };
  static const char *RO[] = { "ian","feb","mar","apr","mai","iun","iul","aug","sep","oct","nov","dec" };
  static const char *UK[] = { "січ","лют","бер","кві","тра","чер","лип","сер","вер","жов","лис","гру" };
  static const char *RU[] = { "янв","фев","мар","апр","мая","июн","июл","авг","сен","окт","ноя","дек" };
  // fr and de: the period is part of the abbreviation ("21 janv.", "21. Jan."); the
  // day does not take a period in the form "21. Jan." because the short date is
  // "day month"; a month that is already short takes none.
  static const char *FR[] = { "janv.","févr.","mars","avr.","mai","juin","juil.","août","sept.","oct.","nov.","déc." };
  static const char *DE[] = { "Jan.","Feb.","März","Apr.","Mai","Juni","Juli","Aug.","Sept.","Okt.","Nov.","Dez." };
  static const char *ES[] = { "ene","feb","mar","abr","may","jun","jul","ago","sep","oct","nov","dic" };
  static const char *IT[] = { "gen","feb","mar","apr","mag","giu","lug","ago","set","ott","nov","dic" };
  static const char *NL[] = { "jan","feb","mrt","apr","mei","jun","jul","aug","sep","okt","nov","dec" };
  static const char *PL[] = { "sty","lut","mar","kwi","maj","cze","lip","sie","wrz","paź","lis","gru" };
  static const char *TR[] = { "Oca","Şub","Mar","Nis","May","Haz","Tem","Ağu","Eyl","Eki","Kas","Ara" };
  static const char *SV[] = { "jan","feb","mars","apr","maj","juni","juli","aug","sep","okt","nov","dec" };
  static const char *DA[] = { "jan","feb","mar","apr","maj","jun","jul","aug","sep","okt","nov","dec" };
  static const char *NO[] = { "jan","feb","mar","apr","mai","jun","jul","aug","sep","okt","nov","des" };
  static const char *CS[] = { "led","úno","bře","dub","kvě","čvn","čvc","srp","zář","říj","lis","pro" };
  static const char *SK[] = { "jan","feb","mar","apr","máj","jún","júl","aug","sep","okt","nov","dec" };
  static const char *SL[] = { "jan.","feb.","mar.","apr.","maj","jun.","jul.","avg.","sep.","okt.","nov.","dec." };
  static const char *HU[] = { "jan.","febr.","márc.","ápr.","máj.","jún.","júl.","aug.","szept.","okt.","nov.","dec." };
  static const char *LT[] = { "saus.","vas.","kov.","bal.","geg.","birž.","liep.","rugp.","rugs.","spal.","lapkr.","gruod." };
  static const char *BS[] = { "jan","feb","mar","apr","maj","jun","jul","aug","sep","okt","nov","dec" };
  static const char *SR[] = { "jan","feb","mar","apr","maj","jun","jul","avg","sep","okt","nov","dec" };
  static const char *BG[] = { "яну","фев","мар","апр","май","юни","юли","авг","сеп","окт","ное","дек" };
  static const char *EL[] = { "Ιαν","Φεβ","Μαρ","Απρ","Μαΐ","Ιουν","Ιουλ","Αυγ","Σεπ","Οκτ","Νοε","Δεκ" };
  static const char *ID[] = { "Jan","Feb","Mar","Apr","Mei","Jun","Jul","Agu","Sep","Okt","Nov","Des" };
  static const char *VI[] = { "thg 1","thg 2","thg 3","thg 4","thg 5","thg 6","thg 7","thg 8","thg 9","thg 10","thg 11","thg 12" };
  static const char *AR[] = { "يناير","فبراير","مارس","أبريل","مايو","يونيو","يوليو","أغسطس","سبتمبر","أكتوبر","نوفمبر","ديسمبر" };
  static const char *CJK[] = { "1月","2月","3月","4月","5月","6月","7月","8月","9月","10月","11月","12月" };
  if (m0 < 0 || m0 > 11) return "";
  switch (idioma) {
    case IDIOMA_EN: return EN[m0];
    case IDIOMA_RO: return RO[m0];
    case IDIOMA_UK: return UK[m0];
    case IDIOMA_RU: return RU[m0];
    case IDIOMA_FR: return FR[m0];
    case IDIOMA_DE: return DE[m0];
    case IDIOMA_ES: return ES[m0];
    case IDIOMA_IT: return IT[m0];
    case IDIOMA_NL: return NL[m0];
    case IDIOMA_PL: return PL[m0];
    case IDIOMA_TR: return TR[m0];
    case IDIOMA_PTPT: return PT[m0];
    case IDIOMA_SV: return SV[m0];
    case IDIOMA_DA: return DA[m0];
    case IDIOMA_NO: return NO[m0];
    case IDIOMA_CS: return CS[m0];
    case IDIOMA_SK: return SK[m0];
    case IDIOMA_SL: return SL[m0];
    case IDIOMA_HU: return HU[m0];
    case IDIOMA_LT: return LT[m0];
    case IDIOMA_BS: return BS[m0];
    case IDIOMA_SR: return SR[m0];
    case IDIOMA_BG: return BG[m0];
    case IDIOMA_EL: return EL[m0];
    case IDIOMA_ID: return ID[m0];
    case IDIOMA_VI: return VI[m0];
    case IDIOMA_JA: case IDIOMA_ZHCN: case IDIOMA_ZHTW: return CJK[m0];
    case IDIOMA_AR: return AR[m0];
    default:        return PT[m0];
  }
}

// Short date ("21 set", "Sep 21, 2026", "9月21日"): the ORDER is what changes per
// language, and that is why it lives next to the month names. `mes` is the name
// already chosen (and, if applicable, already in uppercase); `ano` 0 = no year.
//   english    Sep 21, 2026 / Sep 21
//   ja and zh  2026年9月21日 / 9月21日 (the month already comes as "9月")
//   hungarian  2026. szept. 21. / szept. 21.
//   lithuanian 2026 rugs. 21 / rugs. 21
//   the others 21 set 2026 / 21 set
static inline void idioma_data_curta(int idioma, int dia, const char *mes, int ano,
                                     char *dst, size_t cap) {
  if (!dst || !cap) return;
  if (idioma == IDIOMA_EN) {
    if (ano) snprintf(dst, cap, "%s %d, %d", mes, dia, ano);
    else     snprintf(dst, cap, "%s %d", mes, dia);
  } else if (idioma_data_asiatica(idioma)) {
    if (ano) snprintf(dst, cap, "%d年%s%d日", ano, mes, dia);
    else     snprintf(dst, cap, "%s%d日", mes, dia);
  } else if (idioma == IDIOMA_HU) {
    if (ano) snprintf(dst, cap, "%d. %s %d.", ano, mes, dia);
    else     snprintf(dst, cap, "%s %d.", mes, dia);
  } else if (idioma == IDIOMA_LT) {
    if (ano) snprintf(dst, cap, "%d %s %d", ano, mes, dia);
    else     snprintf(dst, cap, "%s %d", mes, dia);
  } else {
    if (ano) snprintf(dst, cap, "%d %s %d", dia, mes, ano);
    else     snprintf(dst, cap, "%d %s", dia, mes);
  }
}

// Long date where the tables' model ("%d de %s de %c%c%c%c": day, month, year)
// does not work because the YEAR COMES FIRST. Returns 1 if it wrote (Japanese,
// Chinese, Hungarian, Lithuanian); 0 = use the translated model of
// desc_data_extenso.
//   ja and zh   2026年9月21日   (the month is a number, not the name: `nome` is ignored)
//   hungarian   2026. szeptember 21.
//   lithuanian  2026 m. rugsėjo 21 d.   (`nome` already comes in the genitive)
static inline int idioma_data_extenso_especial(int idioma, int dia, int mes,
                                               const char *nome, const char *ano,
                                               char *dst, size_t cap) {
  if (!dst || !cap) return 0;
  if (idioma_data_asiatica(idioma)) {
    snprintf(dst, cap, "%s年%d月%d日", ano, mes, dia);
    return 1;
  }
  if (idioma == IDIOMA_HU) { snprintf(dst, cap, "%s. %s %d.", ano, nome, dia); return 1; }
  if (idioma == IDIOMA_LT) { snprintf(dst, cap, "%s m. %s %d d.", ano, nome, dia); return 1; }
  return 0;
}

// Calendar month header ("SETEMBRO 2026"). `nome` already comes in the case the
// header wants. Japanese and Chinese: "2026年9月" (the month name is "9月");
// Hungarian: "2026. SZEPTEMBER"; Lithuanian: "2026 RUGSĖJIS"; the others: "MES ANO".
static inline void idioma_mes_ano(int idioma, const char *nome, int ano, char *dst, size_t cap) {
  if (!dst || !cap) return;
  if (idioma_data_asiatica(idioma)) snprintf(dst, cap, "%d年%s", ano, nome);
  else if (idioma == IDIOMA_HU)     snprintf(dst, cap, "%d. %s", ano, nome);
  else if (idioma == IDIOMA_LT)     snprintf(dst, cap, "%d %s", ano, nome);
  else                              snprintf(dst, cap, "%s %d", nome, ano);
}

// Uppercase in UTF-8 for the scripts the interface uses: ASCII, Latin-1 (accents
// of Portuguese, French, German and Spanish; the "ß" stays as it is, because "SS"
// would change the size), the "œ" of French, all of Latin Extended-A (Polish,
// Czech, Slovak, Hungarian, Lithuanian, Serbo-Croatian, Romanian with breve and
// comma), Vietnamese (ơ ư đ ĩ ũ and the block U+1EA0-1EF9), Greek (with no accent
// in uppercase, as the language requires: "Σεπτέμβριος" -> "ΣΕΠΤΕΜΒΡΙΟΣ"; the final
// "ς" becomes "Σ") and the Cyrillic of Russian, Ukrainian and Bulgarian.
// toupper() byte by byte would replace the first byte of "ação" or "мая" with garbage.
//
// TURKISH. The uppercase "i" is "İ" (with dot) and "ı" becomes "I": it is the only
// rule that depends on the LANGUAGE (hence idioma_maiusc_em), and the only one that
// INCREASES the size in bytes ("i" 1 byte -> "İ" 2 bytes). All the others preserve
// the size, and that is what allows changing the buffer without measuring first;
// in Turkish the destination must have room (the loop stops before overrunning
// `tam`). Returns the size written.
static inline size_t idioma_maiusc_em(int idioma, char *dst, size_t tam, const char *s) {
  size_t i = 0, o = 0;
  if (!tam) return 0;
  dst[0] = 0;
  if (!s) return 0;
  while (s[i] && o + 3 < tam) {
    unsigned char c = (unsigned char)s[i], d = (unsigned char)s[i + 1];
    unsigned char a = c, b = d, e2 = 0;
    int n = 1;
    if (c < 0x80) {
      if (c >= 'a' && c <= 'z') a = (unsigned char)(c - 32);
      if (c == 'i' && idioma == IDIOMA_TR) { dst[o++] = (char)0xC4; dst[o++] = (char)0xB0; i++; continue; }
    } else if ((c & 0xF0) == 0xE0 && d && s[i + 2]) {
      // 3 bytes: Vietnamese (U+1EA0-1EF9, lowercase = odd) and nothing else.
      unsigned char f = (unsigned char)s[i + 2];
      n = 3; e2 = f;
      if (c == 0xE1 && (d == 0xBA || d == 0xBB) && (f & 1)) {
        int cp = 0x1000 | ((d & 0x3F) << 6) | (f & 0x3F);
        if (cp >= 0x1EA1 && cp <= 0x1EF9) e2 = (unsigned char)(f - 1);
      }
    } else if (d) {
      n = 2;
      if (c == 0xC3 && d >= 0xA0 && d <= 0xBE && d != 0xB7) b = (unsigned char)(d - 0x20);
      else if (c == 0xC3 && d == 0xBF) { a = 0xC5; b = 0xB8; }         /* ÿ */
      else if (c == 0xC4 && d == 0xB1) { dst[o++] = 'I'; i += 2; continue; }  /* ı */
      // Latin Extended-A (U+0100-017F): upper/lower pairs, with the parity INVERTED
      // between U+0139 and U+0148 and from U+0179 to U+017E. The case of "ŀ" (U+0140,
      // the pair crosses the byte) is left out: only Catalan uses it.
      else if (c == 0xC4 && d >= 0x80 && d <= 0xBF) {
        int cp = 0x100 + (d - 0x80);
        if (cp <= 0x137 ? ((cp & 1) && cp != 0x131) : (cp >= 0x13A && !(cp & 1))) b = (unsigned char)(d - 1);
      }
      else if (c == 0xC5 && d >= 0x80 && d <= 0xBF) {
        int cp = 0x140 + (d - 0x80);
        if (cp <= 0x148 ? (cp >= 0x142 && !(cp & 1))
                        : cp >= 0x14B && cp <= 0x177 ? (cp & 1)
                        : (cp >= 0x17A && cp <= 0x17E && !(cp & 1))) b = (unsigned char)(d - 1);
      }
      else if (c == 0xC6 && d == 0xA1) b = 0xA0;                     /* ơ */
      else if (c == 0xC6 && d == 0xB0) b = 0xAF;                     /* ư */
      else if (c == 0xC8 && (d == 0x99 || d == 0x9B)) b = (unsigned char)(d - 1); /* ș ț */
      else if (c == 0xCE && d == 0x86) b = 0x91;                     /* Ά */
      else if (c == 0xCE && (d == 0x88 || d == 0x89 || d == 0x8A)) b = (unsigned char)(d + (d == 0x88 ? 0x0D : d == 0x89 ? 0x0E : 0x0F));
      else if (c == 0xCE && d == 0x8C) b = 0x9F;                     /* Ό */
      else if (c == 0xCE && d == 0x8E) b = 0xA5;                     /* Ύ */
      else if (c == 0xCE && d == 0x8F) b = 0xA9;                     /* Ώ */
      else if (c == 0xCE && (d == 0x90 || d == 0xB0)) b = d == 0x90 ? 0x99 : 0xA5; /* ΐ ΰ */
      else if (c == 0xCE && d == 0xAC) b = 0x91;                     /* ά */
      else if (c == 0xCE && d == 0xAD) b = 0x95;                     /* έ */
      else if (c == 0xCE && d == 0xAE) b = 0x97;                     /* ή */
      else if (c == 0xCE && d == 0xAF) b = 0x99;                     /* ί */
      else if (c == 0xCE && d >= 0xB1 && d <= 0xBF) b = (unsigned char)(d - 0x20);   /* α..ο */
      else if (c == 0xCF && (d == 0x80 || d == 0x81)) { a = 0xCE; b = (unsigned char)(d + 0x20); } /* π ρ */
      else if (c == 0xCF && (d == 0x82 || d == 0x83)) { a = 0xCE; b = 0xA3; }         /* ς σ */
      else if (c == 0xCF && d >= 0x84 && d <= 0x89) { a = 0xCE; b = (unsigned char)(d + 0x20); } /* τ..ω */
      else if (c == 0xCF && d == 0x8A) { a = 0xCE; b = 0x99; }       /* ϊ */
      else if (c == 0xCF && d == 0x8B) { a = 0xCE; b = 0xA5; }       /* ϋ */
      else if (c == 0xCF && d == 0x8C) { a = 0xCE; b = 0x9F; }       /* ό */
      else if (c == 0xCF && d == 0x8D) { a = 0xCE; b = 0xA5; }       /* ύ */
      else if (c == 0xCF && d == 0x8E) { a = 0xCE; b = 0xA9; }       /* ώ */
      else if (c == 0xD0 && d >= 0xB0 && d <= 0xBF) b = (unsigned char)(d - 0x20);
      else if (c == 0xD1 && d >= 0x80 && d <= 0x8F) { a = 0xD0; b = (unsigned char)(d + 0x20); }
      else if (c == 0xD1 && (d == 0x91 || d == 0x94 || d == 0x96 || d == 0x97)) {
        a = 0xD0; b = (unsigned char)(d - 0x10); }                    /* ё є і ї */
      else if (c == 0xD2 && d == 0x91) b = 0x90;                     /* ґ */
    }
    dst[o++] = (char)a;
    if (n >= 2) dst[o++] = (char)(n == 3 ? d : b);
    if (n == 3) dst[o++] = (char)e2;
    i += (size_t)n;
    /* bytes 3 and 4 of a long sequence pass raw to the next loop: none of them
       falls in the ranges above, because they are continuation bytes (0x80-0xBF). */
  }
  dst[o] = 0;
  return o;
}

// Same thing, in the language that does not change the "i" (all except Turkish).
static inline size_t idioma_maiusc(char *dst, size_t tam, const char *s) {
  return idioma_maiusc_em(IDIOMA_PT, dst, tam, s);
}

#endif
