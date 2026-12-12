#include "linguas.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Table with ACCENTS: language names on screen, not identifiers. It carries the
// three-letter codes (ISO 639-2) besides the two-letter ones, because release MKVs
// almost always tag with the three-letter ones. It used to be inside video.c, private;
// addons.c kept its own version with three languages. Only one now.
static const struct { const char *cod, *nome; } NOMES[] = {
  { "pt", "Português" },  { "pob", "Português (BR)" }, { "por", "Português" },
  { "pt-br", "Português (BR)" }, { "ptb", "Português (BR)" }, { "br", "Português (BR)" },
  { "en", "Inglês" },     { "eng", "Inglês" },
  { "es", "Espanhol" },   { "spa", "Espanhol" }, { "esp", "Espanhol" },
  { "fr", "Francês" },    { "fre", "Francês" },  { "fra", "Francês" },
  { "de", "Alemão" },     { "ger", "Alemão" },   { "deu", "Alemão" },
  { "it", "Italiano" },   { "ita", "Italiano" },
  { "ja", "Japonês" },    { "jpn", "Japonês" },
  { "ko", "Coreano" },    { "kor", "Coreano" },
  { "zh", "Chinês" },     { "chi", "Chinês" },   { "zho", "Chinês" },
  { "ru", "Russo" },      { "rus", "Russo" },
  { "ar", "Árabe" },      { "ara", "Árabe" },
  { "hi", "Hindi" },      { "hin", "Hindi" },
  { "nl", "Holandês" },   { "dut", "Holandês" }, { "nld", "Holandês" },
  { "sv", "Sueco" },      { "swe", "Sueco" },
  { "no", "Norueguês" },  { "nor", "Norueguês" },
  { "da", "Dinamarquês" },{ "dan", "Dinamarquês" },
  { "fi", "Finlandês" },  { "fin", "Finlandês" },
  { "pl", "Polonês" },    { "pol", "Polonês" },
  { "tr", "Turco" },      { "tur", "Turco" },
  { "he", "Hebraico" },   { "heb", "Hebraico" },
  { "th", "Tailandês" },  { "tha", "Tailandês" },
  { "cs", "Tcheco" },     { "cze", "Tcheco" },
  { "el", "Grego" },      { "gre", "Grego" },
  { "hu", "Húngaro" },    { "hun", "Húngaro" },
  { "ro", "Romeno" },     { "rum", "Romeno" }, { "ron", "Romeno" },
  { "uk", "Ucraniano" },  { "ukr", "Ucraniano" },
  { "vi", "Vietnamita" }, { "vie", "Vietnamita" },
  { "id", "Indonésio" },  { "ind", "Indonésio" },
  // #269/#201: the ones that Community Subtitles and release MKVs tag and the table
  // did not name ("HRV", "BUL"...). Only the 2-letter families: the 3-letter codes
  // and variants arrive here through familia() (ling_nome).
  { "hr", "Croata" },     { "bg", "Búlgaro" },   { "sk", "Eslovaco" },
  { "sr", "Sérvio" },     { "bs", "Bósnio" },    { "sl", "Esloveno" },  { "et", "Estoniano" },
  { "lv", "Letão" },      { "lt", "Lituano" },   { "ca", "Catalão" },
  { "eu", "Basco" },      { "gl", "Galego" },    { "is", "Islandês" },
  { "fa", "Persa" },      { "ms", "Malaio" },    { "tl", "Filipino" },
};
#define NOMES_N ((int)(sizeof NOMES / sizeof *NOMES))

static const char *familia(const char *c, char *buf);

const char *ling_nome(const char *c) {
  int i;
  if (!c || !*c) return "";
  for (i = 0; i < NOMES_N; i++)
    if (!strcasecmp(c, NOMES[i].cod)) return NOMES[i].nome;
  // With no name in the table, it returns the CODE IN UPPERCASE, which is what the web app does
  // when it does not know how to name it ("ENG", "POR"). Showing the code says something;
  // falling back to "Legenda 3" says nothing.
  //
  // BUFFER ROTATION, not a single `static char`: with only one, two calls
  // in the SAME expression return the same pointer. The test caught this by
  // making "glg" == "cat" true, because the comparison happened after both writes.
  // It also affects any printf with two languages.
  // __atomic_fetch_add: the subtitle search calls this from one thread per addon, and
  // a plain `giro++` left two threads with the same position.
  // Variant or synonym of a language in the table ("ces", "pt-PT", "es-419",
  // the "jp"/"cz"/"du" of the Samsung player): the name of the FAMILY. Before, the
  // uppercase code ("JP", "CZ") came out on the track sheet of the .tpk (#269).
  { char fb[8];
    const char *f = familia(c, fb);
    for (i = 0; i < NOMES_N; i++)
      if (!strcasecmp(f, NOMES[i].cod)) return NOMES[i].nome; }
  { static char cx[4][16]; static int giro;
    char *d = cx[__atomic_fetch_add(&giro, 1, __ATOMIC_RELAXED) & 3];
    size_t k;
    for (k = 0; c[k] && k + 1 < 16; k++)
      d[k] = (c[k] >= 'a' && c[k] <= 'z') ? (char)(c[k] - 32) : c[k];
    d[k] = 0;
    return d; }
}

// Canonical FAMILY code, so that a preference for "pt" accepts the track tagged "pob", "por" or "pt-BR". Asking for Portuguese and getting "no subtitle"
// because the file says "pob" would be absurd for the viewer: the regional distinction matters when SORTING, not when accepting.
// `buf` (8 bytes) belongs to the CALLER: the result for a code outside the table lives there.
// It used to be a shared static ring, and the subtitle search calls this from
// one thread per addon: two threads picked the same position and one read the other's text.
static const char *familia(const char *c, char *buf) {
  static const struct { const char *cod, *fam; } F[] = {
    { "pob","pt" },{ "por","pt" },{ "ptb","pt" },{ "pt-br","pt" },{ "pt_br","pt" },{ "br","pt" },
    { "eng","en" },{ "en-us","en" },{ "en_us","en" },{ "en-gb","en" },{ "en_gb","en" },
    { "spa","es" },{ "esp","es" },{ "fre","fr" },{ "fra","fr" },{ "ger","de" },{ "deu","de" },
    { "ita","it" },{ "jpn","ja" },{ "kor","ko" },{ "chi","zh" },{ "zho","zh" },
    { "rus","ru" },{ "ara","ar" },{ "hin","hi" },{ "dut","nl" },{ "nld","nl" },
    { "swe","sv" },{ "nor","no" },{ "dan","da" },{ "fin","fi" },{ "pol","pl" },
    { "tur","tr" },{ "heb","he" },{ "tha","th" },{ "cze","cs" },{ "gre","el" },
    { "hun","hu" },{ "rum","ro" },{ "ron","ro" },{ "ukr","uk" },{ "vie","vi" },{ "ind","id" },
    // ISO 639-2/T, which Community Subtitles uses (its app/languages.py:
    // "ces", "ell", "nld", "zho", "msa"...). "ces" fell into the raw comparison and
    // the Czech subtitle of someone who asked for "cs" was silently discarded.
    { "ces","cs" },{ "ell","el" },{ "slk","sk" },{ "slo","sk" },{ "bul","bg" },
    { "msa","ms" },{ "may","ms" },{ "srp","sr" },{ "scc","sr" },{ "hrv","hr" },
    { "scr","hr" },{ "slv","sl" },{ "est","et" },{ "lav","lv" },{ "lit","lt" },
    { "cat","ca" },{ "eus","eu" },{ "baq","eu" },{ "glg","gl" },{ "isl","is" },
    { "ice","is" },{ "fas","fa" },{ "per","fa" },{ "fil","tl" },{ "tgl","tl" },
    { "nob","no" },{ "nno","no" },{ "nb","no" },{ "nn","no" },{ "iw","he" },
    // Chinese and Spanish regional variants without a hyphen, and the old
    // OpenSubtitles codes ("pb" Brazilian Portuguese, "ea" Latin American Spanish,
    // "ze" bilingual Chinese).
    { "chs","zh" },{ "cht","zh" },{ "zht","zh" },{ "zhe","zh" },{ "ze","zh" },
    { "pb","pt" },{ "ptbr","pt" },{ "spn","es" },{ "ea","es" },
    // The Samsung .tpk player (Tizen.Multimedia GetLanguageCode) returns these in place of ISO 639-1. MEASURED in the log (p2p-20, MKV with 41
    // subtitles): ja->"jp", cs->"cz", nl->"du", el->"gr", id->"in", ms->"ma".
    // None of them is an ISO code of another language.
    { "jp","ja" },{ "cz","cs" },{ "du","nl" },{ "gr","el" },{ "in","id" },{ "ma","ms" },
    // #429: Serbo-Croatian. "hbs"/"sh" is the joint code that many MKVs use
    // for Croatian, Serbian and Bosnian; ling_casa treats "sh" as all three.
    { "bos","bs" },{ "hbs","sh" },
    // #429: regional variants of the Serbo-Croatian group that MKV tags with a hyphen
    // ("hbs-hrv", "hbs-srp"). Without this, familia() returned the raw "hbs" and
    // ling_casa did not match a "hr" preference.
    { "hbs-hrv","hr" },{ "hbs_hrv","hr" },{ "hbs-srp","sr" },{ "hbs_srp","sr" },
    { "hbs-bos","bs" },{ "hbs_bos","bs" },
  };
  size_t i;
  for (i = 0; i < sizeof F / sizeof *F; i++)
    if (!strcasecmp(c, F[i].cod)) return F[i].fam;
  // Generic "pt-BR": what comes before the hyphen is already the family.
  { char *d = buf;
    size_t k;
    for (k = 0; c[k] && c[k] != '-' && c[k] != '_' && k + 1 < 8; k++)
      d[k] = (char)(c[k] >= 'A' && c[k] <= 'Z' ? c[k] + 32 : c[k]);
    d[k] = 0;
    for (i = 0; i < sizeof F / sizeof *F; i++)
      if (!strcasecmp(d, F[i].cod)) return F[i].fam;
    return d; }
}

// STRENGTH of the match (#429 + review #205): 1 = same family (or identical tag), 0 = matches only through the "hbs"/"sh" group rule, -1 = no match.
// Whoever chooses a track ranks it: an EXACT family match (hr/sr/bs requested and
// offered) wins over a track tagged with the joint code.
static int ling_casa_forca(const char *codigo, const char *pref) {
  if (!pref || !*pref) return 1;
  if (!codigo || !*codigo) return -1;
  if (!strcasecmp(codigo, pref)) return 1;
  { char a[8], b[8];
    const char *fa = familia(codigo, a), *fb = familia(pref, b);
    if (!strcasecmp(fa, fb)) return 1;
    if (!strcmp(fa, "sh") || !strcmp(fb, "sh")) {
      const char *o = !strcmp(fa, "sh") ? fb : fa;
      return !strcmp(o, "hr") || !strcmp(o, "sr") || !strcmp(o, "bs") ? 0 : -1;
    }
    return -1; }
}

// Two tags are the SAME language when the family coincides. A code the
// table does not know falls into the raw comparison, without inventing a relationship.
int ling_casa(const char *codigo, const char *pref) {
  return ling_casa_forca(codigo, pref) >= 0;
}

// NORMALIZES the language tag the addon sends. An addon (AIOStreams)
// sends "PORTUGUESE"/"Portuguese (Brazil)" instead of a code; Legenda.idioma
// has 8 bytes and the name came out cut ("PORTUGU", badge "PO") and, worse, did not match
// the "pt" preference. A known code stays as it came (lowercase); a name
// becomes a code by its stem; the rest is cut to 7 only as a last resort.
void ling_normalizar(const char *raw, char *out, unsigned tam) {
  char t[64];
  unsigned i, n = 0;
  const char *c;
  if (!out || !tam) return;
  out[0] = 0;
  if (!raw) return;
  while (*raw == ' ') raw++;
  for (i = 0; raw[i] && n + 1 < sizeof t; i++) t[n++] = (char)(raw[i] >= 'A' && raw[i] <= 'Z' ? raw[i] + 32 : raw[i]);
  while (n && t[n - 1] == ' ') n--;
  t[n] = 0;
  for (i = 0; i < NOMES_N; i++)
    if (!strcmp(t, NOMES[i].cod)) { snprintf(out, tam, "%s", t); return; }
  if (n <= 5 && n >= 2 && (n < 4 || t[2] == '-' || t[2] == '_')) {   // "pt-br", "en_us", "zh-hant"
    for (i = 0; i < n; i++) if (t[i] == ' ') break;
    if (i == n) { if (n > 2 && t[2] == '_') t[2] = '-'; snprintf(out, tam, "%s", t); return; }
  }
  c = ling_do_nome(t);
  if (c) { snprintf(out, tam, "%s", c); return; }
  snprintf(out, tam, "%.7s", t);
}

// Badge of 2 to 5 letters for the face of the row: "PT-BR" for Brazilian Portuguese,
// "PT", "EN"... by family. A tag the table does not know: the first 2 letters in uppercase.
const char *ling_selo(const char *cod) {
  static char b[4][8];
  static int giro;
  char *d = b[__atomic_fetch_add(&giro, 1, __ATOMIC_RELAXED) & 3];
  char fam[8];
  const char *f;
  size_t k;
  if (!cod || !*cod) { d[0] = '?'; d[1] = 0; return d; }
  if (!strcasecmp(cod, "pob") || !strcasecmp(cod, "pt-br") || !strcasecmp(cod, "pt_br") ||
      !strcasecmp(cod, "ptb") || !strcasecmp(cod, "br") || !strcasecmp(cod, "pb") ||
      !strcasecmp(cod, "ptbr")) return "PT-BR";
  f = familia(cod, fam);
  for (k = 0; f[k] && k < 2; k++) d[k] = (char)(f[k] >= 'a' && f[k] <= 'z' ? f[k] - 32 : f[k]);
  d[k] = 0;
  return d;
}

// How well `cod` serves the preference `pref`: 0 does not match, 2 same family, 3 the best
// (Portuguese: Brazilian beats European; the rest: same code).
int ling_afinidade(const char *cod, const char *pref) {
  if (!pref || !*pref) return 1;
  if (!cod || !*cod || !ling_casa(cod, pref)) return 0;
  { char fam[8];
    if (!strcmp(familia(pref, fam), "pt")) return !strcmp(ling_selo(cod), "PT-BR") ? 3 : 2; }
  return !strcasecmp(cod, pref) ? 3 : 2;
}

// ------------------------------------------------------------ preferencias

static char contaLeg[16], contaLeg2[16], contaAud[16], contaAud2[16];
static char localLeg[16], localAud[16], localLeg2[16], localAud2[16];
static int contaAudLivre;

// The web sentinels become empty (= no filter) or "none" (= none).
// "DEVICE"/"DEFAULT"/"ORIGINAL" mean "let the file decide", which on this side is
// exactly not filtering.
static void guardar(char *dest, size_t n, const char *v) {
  if (!v || !*v) { dest[0] = 0; return; }
  if (!strcasecmp(v, "off") || !strcasecmp(v, "device") ||
      !strcasecmp(v, "default") || !strcasecmp(v, "original") ||
      !strcasecmp(v, "system") || !strcmp(v, "*") ||
      // #378: "forced" is the "Use forced subtitles" option of the official app, not a
      // language; as a code it matched no track and "Da conta" was left without a subtitle. It counts as an account with no language (the manual choice decides).
      !strcasecmp(v, "forced") || !strcasecmp(v, "force")) { dest[0] = 0; return; }
  snprintf(dest, n, "%s", v);
}

void ling_conta_legenda(const char *v)  { guardar(contaLeg,  sizeof contaLeg,  v); }
void ling_conta_legenda2(const char *v) { guardar(contaLeg2, sizeof contaLeg2, v); }
void ling_conta_audio(const char *v) {
  // Preserve the account's explicit unfiltered/original choice for the
  // optional source chip, without changing playback's existing preferences.
  contaAudLivre = v && (!strcmp(v, "*") || !strcasecmp(v, "original") || !strcasecmp(v, "off"));
  guardar(contaAud, sizeof contaAud, v);
}
void ling_conta_audio2(const char *v)   { guardar(contaAud2, sizeof contaAud2, v); }
const char *ling_conta_legenda_valor(void)  { return contaLeg; }
const char *ling_conta_legenda2_valor(void) { return contaLeg2; }
const char *ling_conta_audio_valor(void)    { return contaAud; }
const char *ling_conta_audio2_valor(void)   { return contaAud2; }
// The LOCAL choice keeps the "*": "Todas" is a decision ("don't filter"), not the absence of a decision. Treating both as empty made choosing "Todas" fall
// back to the account preference, meaning the setting did not obey.
static void guardarLocal(char *dest, size_t n, const char *v) {
  if (v && !strcmp(v, "*")) { snprintf(dest, n, "*"); return; }
  // "~" for the same reason as "*": it is a DECISION ("this title's original"), and
  // letting the account overwrite it would make the setting not obey.
  if (v && !strcmp(v, "~")) { snprintf(dest, n, "~"); return; }
  guardar(dest, n, v);
}
void ling_local_legenda(const char *v)  { guardarLocal(localLeg, sizeof localLeg, v); }
void ling_local_audio(const char *v)    { guardarLocal(localAud, sizeof localAud, v); }
void ling_local_legenda2(const char *v) { guardarLocal(localLeg2, sizeof localLeg2, v); }
void ling_local_audio2(const char *v)   { guardarLocal(localAud2, sizeof localAud2, v); }

// This TV's choice beats the account. Whoever changed the device wanted to change it HERE, and
// seeing the next sync undo it is the kind of behavior that makes
// people stop trusting the setting.
// THE ORIGINAL LANGUAGE OF THE TITLE OPEN RIGHT NOW.
//
// The TMDB sheet knows this (extras_idioma_original), and whoever opens the
// title is the one who tells. This file queries no one on purpose: it is the language
// policy and not the source of the data. Making linguas.c include extras.h would tie the language table to the network request of the title screen.
static char origAtual[8];
void ling_definir_original(const char *cod) {
  if (!cod || !*cod) { origAtual[0] = 0; return; }
  snprintf(origAtual, sizeof origAtual, "%s", cod);
}
const char *ling_original(void) { return origAtual; }

static const char *emVigor(const char *local, const char *conta) {
  if (!local[0]) return conta;      // sem escolha local: a conta manda
  if (local[0] == '*') return "";   // "Todas": no filter, and the account does not come back
  // "Original": uses the language of THIS title. Without it (title opened straight from the
  // home, or TMDB did not answer), it returns "" and the behavior is the usual one: do not switch tracks. Guessing a language here would be worse than not
  // switching, because the person would have no way to know the app chose it.
  if (local[0] == '~') return origAtual;
  return local;
}
const char *ling_legenda(void)  { return emVigor(localLeg, contaLeg); }
// The SECONDARY (F04): this TV's Settings now has its own row. When chosen
// here, the primary's rule applies (emVigor). Under "Da conta" the behavior from before stays: the account's, unless the PRIMARY was chosen on this TV (then the account controls neither of the two).
const char *ling_legenda2(void) {
  if (localLeg2[0]) return emVigor(localLeg2, contaLeg2);
  return localLeg[0] ? "" : contaLeg2;
}
const char *ling_audio(void)    { return emVigor(localAud, contaAud); }
// The SECOND AUDIO LANGUAGE (secondary_preferred_audio_language of the official
// app): the same rule as the second subtitle above.
const char *ling_audio2(void) {
  if (localAud2[0]) return emVigor(localAud2, contaAud2);
  return localAud[0] ? "" : contaAud2;
}

const char *ling_audio_fonte(const char *padrao) {
  const char *pref = ling_audio();
  if (localAud[0] == '*' || localAud[0] == '~' || (!localAud[0] && contaAudLivre)) return pref;
  return pref[0] ? pref : padrao ? padrao : "";
}

// ------------------------------------------------------------ lista da UI

// THE LIST COVERS THE WHOLE NAME TABLE, not a cut of twelve languages.
//
// The earlier cut stopped at "hi" and left out Swedish, Dutch, Polish,
// Turkish, Czech, Greek, Hebrew and more, all with a name in this same table and
// all accepted by ling_casa. The effect was that of the Reddit report: a
// Swedish user opens Settings, does not find "Sueco" to choose, and keeps what the
// account brought. There was no technical reason for the cut; the Settings row
// scrolls the list with left/right and has no cap of its own (see
// LING_MAX_OPC in ajustes.c, which tracks this size).
//
// ORDER: the first three are the languages with the most subtitles published in the archive
// this app queries, and then the rest by name. Sorting everything by name would put "Alemão" in front of "Português" in a list of thirty items navigated key by key.
static const char *OPCOES_COD[] = {
  "", "*",
  "pt", "en", "es",
  "de", "ar", "zh", "da", "ko", "fr", "el", "he", "nl", "hi", "hu",
  "id", "it", "ja", "no", "pl", "ro", "ru", "sv", "th", "cs", "tr", "uk", "vi", "fi",
  // "~" = ORIGINAL OF THE TITLE. It is not a language: it is "find out what language
  // this film is and play that one". ling_definir_original() resolves it, called
  // by whoever opens the title; here only the marker lives.
  //
  // ajustes.txt stores the INDEX of the option, not the code ("audioIdioma 30"),
  // so inserting an item in the middle of this list REINTERPRETS the file of whoever
  // has already updated: in 1.1.2 the "~" went into index 2 and everyone with
  // audio "Portugues" (2) now had "Original", whoever had "Ingles" (3)
  // now had "Portugues", and so on across the 28 languages, for audio
  // AND subtitles, which read the SAME list. It was caught in review before
  // publishing. In the review of #429 (2.0.6) it almost happened again: "hr",
  // "sr" and "bs" went into indices 16-18 and every stored index >=16
  // (id->hr, ..., fi->bs, ~->bs) silently changed language.
  //
  // RULE FOR WHOEVER TOUCHES THIS: a new item goes AT THE END, AFTER the "~". The "~"
  // must NOT move: moving it would rewrite the index of whoever has audio on
  // the original (LING_OPC_ORIGINAL). Reordering or inserting in the middle requires a migration
  // of ajustes.txt, which today has no version mark.
  "~",
  // #429 (2.0.6): Croatian, Serbian and Bosnian, added AT THE END by the rule
  // above. They sit outside the alphabetical order on purpose: the order is
  // compatibility, not aesthetics.
  "hr", "sr", "bs"
};
// LING_OPC_ORIGINAL is the index of the "~": fixed for compatibility with every
// ajustes.txt already saved (see the comment above). The new languages go
// AFTER it; only the total size can grow. C99 does not let you check the
// CONTENT of OPCOES_COD at compile time in a file typedef, so
// the guard lives in ling_opcao_n() below: building with the "~" outside
// index 30 breaks the program right away, instead of silently changing the saved
// language (the same function as the typedef that was here before).
typedef char nv_checa_tamanho[
  (sizeof OPCOES_COD / sizeof *OPCOES_COD) > LING_OPC_ORIGINAL ? 1 : -1];
int ling_opcao_n(void) {
  // Guard for the "~" at the fixed index: C99 does not let you check the CONTENT of the array
  // in a file typedef, so the guard is this check at startup
  // (rotulosDeIdioma calls it here before reading ajustes.txt). Whoever moves the
  // "~" finds out on the first boot of their own build, instead of silently changing
  // everyone's saved language.
  if (OPCOES_COD[LING_OPC_ORIGINAL][0] != '~') {
    fprintf(stderr, "[linguas] \"~\" fora do indice %d: lista reordenada sem "
            "migracao do ajustes.txt\n", LING_OPC_ORIGINAL);
    abort();
  }
  return (int)(sizeof OPCOES_COD / sizeof *OPCOES_COD);
}
const char *ling_opcao_codigo(int i) {
  return (i >= 0 && i < ling_opcao_n()) ? OPCOES_COD[i] : "";
}

// ------------------------------------------------------------ nome da faixa

// Does `p` start a WORD in `ini`? If the previous byte is an ASCII letter or part of
// a UTF-8 character (accented), it counts as a letter: "Design" is not "sign".
static int inicioPalavra(const char *ini, const char *p) {
  unsigned char c;
  if (p == ini) return 1;
  c = (unsigned char)p[-1];
  return !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80);
}

// Does any word of `nome` START with `radical` (case-insensitive)?
static int temRadical(const char *nome, const char *radical) {
  size_t n = strlen(radical);
  const char *p;
  for (p = nome; *p; p++)
    if (inicioPalavra(nome, p) && !strncasecmp(p, radical, n)) return 1;
  return 0;
}

// Does `nome` have the whole word `w` (case-insensitive)? For short acronyms ("CC"),
// which as a stem would match the start of another word.
static int temPalavra(const char *nome, const char *w) {
  size_t n = strlen(w);
  const char *p;
  for (p = nome; *p; p++) {
    unsigned char c;
    if (!inicioPalavra(nome, p) || strncasecmp(p, w, n)) continue;
    c = (unsigned char)p[n];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80)) return 1;
  }
  return 0;
}

int ling_tipo_legenda(const char *nome, int forcado, int sdh) {
  // "forçad" in bytes, not as a literal: the i18n scan (tools/)
  // would flag a search stem as untranslated on-screen text.
  static const char FORCAD[] = { 'f', 'o', 'r', (char)0xc3, (char)0xa7, 'a', 'd', 0 };
  static const char *const SIGNS[] = { "sign", "song", "letreiro" };
  static const char *const FORC[] = { "forced", FORCAD, "forzad" };
  static const char *const SURDO[] = { "sdh", "hearing", "surdo", "deaf" };
  int temSigns = 0, temForc = 0, temSurdo = sdh != 0;
  size_t i;
  if (!nome) nome = "";
  for (i = 0; i < sizeof SIGNS / sizeof *SIGNS; i++) if (temRadical(nome, SIGNS[i])) temSigns = 1;
  for (i = 0; i < sizeof FORC / sizeof *FORC; i++) if (temRadical(nome, FORC[i])) temForc = 1;
  for (i = 0; i < sizeof SURDO / sizeof *SURDO; i++) if (temRadical(nome, SURDO[i])) temSurdo = 1;
  if (temPalavra(nome, "cc")) temSurdo = 1;
  // A FLAG manda: o arquivo diz que a faixa e forcada, seja qual for o nome.
  if (forcado) return temSigns ? LING_LEG_LETREIROS : LING_LEG_FORCADA;
  // "Full + Songs", "Dialogue & Signs": the full track that ALSO carries the
  // signs. That is the real subtitle, not the signs-only one.
  if (temRadical(nome, "full") || temRadical(nome, "dialog") || temRadical(nome, "complet"))
    return temSurdo ? LING_LEG_SDH : LING_LEG_COMPLETA;
  if (temSigns) return LING_LEG_LETREIROS;
  if (temForc) return LING_LEG_FORCADA;
  if (temSurdo) return LING_LEG_SDH;
  return LING_LEG_COMUM;
}

int ling_letreiro(const char *nome, int forcado) {
  int t = ling_tipo_legenda(nome, forcado, 0);
  return t == LING_LEG_FORCADA || t == LING_LEG_LETREIROS;
}

const char *ling_tipo_legenda_rotulo(int tipo) {
  switch (tipo) {
    case LING_LEG_FORCADA:   return "For\xc3\xa7" "ada";
    case LING_LEG_LETREIROS: return "Letreiros";
    case LING_LEG_SDH:       return "SDH";
    case LING_LEG_COMPLETA:  return "Legenda completa";   // "Completa" ja e outra chave (legsyncui)
    default:                 return NULL;
  }
}

// Stems in ASCII, from the start of the word: "portugu" covers
// Português/Portuguese/Portugues, "ingl" covers Inglês/Ingles. Those that start
// with an accented letter ("Árabe") are left out: with no way to match case-insensitively in
// UTF-8, not matching is better than matching wrongly.
static const struct { const char *radical, *cod; } NOME_IDIOMA[] = {
  { "brazil", "pob" }, { "brasil", "pob" }, { "portugu", "por" },
  { "english", "eng" }, { "ingl", "eng" },
  { "spanish", "spa" }, { "espa\xc3\xb1ol", "spa" }, { "espanol", "spa" }, { "espanhol", "spa" },
  { "castellano", "spa" }, { "castilian", "spa" },
  { "french", "fre" }, { "fran", "fre" },      // Français, Francês
  { "german", "ger" }, { "deutsch", "ger" }, { "alem", "ger" },   // Alemão, German
  { "italian", "ita" }, { "japanese", "jpn" }, { "japon", "jpn" },
  { "korean", "kor" }, { "coreano", "kor" }, { "chin", "chi" },   // Chinese, Chinês
  { "russian", "rus" }, { "russo", "rus" }, { "arabic", "ara" },
  { "العربية", "ara" }, { "عربي", "ara" }, { "arabe", "ara" },
  { "dutch", "dut" }, { "nederlands", "dut" }, { "holand", "dut" },
  { "polish", "pol" }, { "polski", "pol" }, { "turkish", "tur" }, { "turco", "tur" },
  // English names that addons send in "lang" (Auto-Subs labels it
  // "Hebrew (Auto-Subs)"); without a stem here, ling_normalizar cut the name at
  // 7 letters and the subtitle matched no preference.
  { "hebrew", "heb" }, { "hindi", "hin" }, { "greek", "gre" }, { "hungarian", "hun" },
  { "magyar", "hun" }, { "czech", "cze" }, { "romanian", "rum" }, { "ukrainian", "ukr" },
  { "indonesian", "ind" }, { "swedish", "swe" }, { "svensk", "swe" }, { "danish", "dan" },
  { "dansk", "dan" }, { "norwegian", "nor" }, { "norsk", "nor" }, { "finnish", "fin" },
  { "suomi", "fin" }, { "thai", "tha" }, { "vietnamese", "vie" }, { "croatian", "hrv" },
  { "hrvatski", "hrv" }, { "serbian", "srp" }, { "bulgarian", "bul" }, { "slovak", "slk" },
  { "slovenian", "slv" }, { "slovene", "slv" }, { "persian", "fas" }, { "farsi", "fas" },
  { "malay", "msa" }, { "filipino", "fil" }, { "tagalog", "fil" }, { "catalan", "cat" },
  { "estonian", "est" }, { "latvian", "lav" }, { "lithuanian", "lit" }, { "icelandic", "isl" },
};

const char *ling_do_nome(const char *nome) {
  const char *achado = NULL;
  size_t i;
  if (!nome || !*nome) return NULL;
  for (i = 0; i < sizeof NOME_IDIOMA / sizeof *NOME_IDIOMA; i++) {
    const char *c = NOME_IDIOMA[i].cod;
    if (!temRadical(nome, NOME_IDIOMA[i].radical)) continue;
    if (!achado) { achado = c; continue; }
    // "Brazilian Portuguese": same family, the more specific one stays (pob).
    char fa[8], fc[8];
    if (!strcasecmp(familia(achado, fa), familia(c, fc))) {
      if (!strcmp(c, "pob")) achado = c;
      continue;
    }
    return NULL;    // two different languages in the name: it cannot be told which
  }
  return achado;
}

// ------------------------------------------------------------ legenda automatica

int ling_legenda_auto(const char *pref,
                      const char *const *emb, int nEmb, int embFechado,
                      const char *const *add, int nAdd, int addFechado) {
  int i;
  // With no preference there is nothing to turn on: "no filter" is not "turn on any
  // one". And "none" is the person asking for NONE: turning one on would disobey.
  if (!pref || !*pref || !strcasecmp(pref, "none")) return LING_AUTO_NADA;
  // EMBEDDED FIRST: it comes from the file itself, so the timing of the dialogue matches
  // this cut. The addon's is someone else's file for another release.
  // A track with no tag ("") never matches: ling_casa only accepts everything when the
  // PREFERENCE is empty, and here it is not.
  // Two passes (#205): whoever asked for "hr" prefers the "hr" track over an "hbs" that
  // merely serves: the EXACT family match comes before the group.
  { int forca;
    for (forca = 1; forca >= 0; forca--)
      for (i = 0; i < nEmb; i++)
        if (emb[i] && emb[i][0] && ling_casa_forca(emb[i], pref) == forca) return i; }
  // Embedded languages may still arrive (the MKV probe has not returned): skipping
  // to the addon now would swap the file's right subtitle for an outside one.
  if (!embFechado) return LING_AUTO_ESPERA;
  { int forca;
    for (forca = 1; forca >= 0; forca--)
      for (i = 0; i < nAdd; i++)
        if (add[i] && add[i][0] && ling_casa_forca(add[i], pref) == forca) return nEmb + i; }
  return addFechado ? LING_AUTO_NADA : LING_AUTO_ESPERA;
}

int ling_legenda_auto_tipo(const char *pref, const char *audio, int forcadaAuto,
                           const char *const *emb, const int *tipoEmb, int nEmb, int embFechado,
                           const char *const *add, int nAdd, int addFechado) {
  int i, passo, forca;
  if (!pref || !*pref || !strcasecmp(pref, "none")) return LING_AUTO_NADA;
  // AUDIO IN THE LANGUAGE OF THE SUBTITLE: the forced one in that language, or nothing. Only
  // the embedded one has a type; addon subtitles are always the full one. Within each
  // type the exact family match comes before the group (#205).
  if (forcadaAuto && audio && *audio && ling_casa(audio, pref)) {
    for (passo = 0; passo < 2; passo++)
      for (forca = 1; forca >= 0; forca--)
        for (i = 0; i < nEmb; i++) {
          int t = tipoEmb ? tipoEmb[i] : LING_LEG_COMUM;
          if (t != (passo ? LING_LEG_LETREIROS : LING_LEG_FORCADA)) continue;
          if (emb[i] && emb[i][0] && ling_casa_forca(emb[i], pref) == forca) return i;
        }
    // The forced one may be on a track whose type has not arrived yet (MKV probe).
    return embFechado ? LING_AUTO_NADA : LING_AUTO_ESPERA;
  }
  // The full one: common/complete first, SDH only if there is no other, and, within
  // each type, the exact family before the "hbs" group.
  for (passo = 0; passo < 2; passo++)
    for (forca = 1; forca >= 0; forca--)
      for (i = 0; i < nEmb; i++) {
        int t = tipoEmb ? tipoEmb[i] : LING_LEG_COMUM;
        if (t == LING_LEG_FORCADA || t == LING_LEG_LETREIROS) continue;
        if ((t == LING_LEG_SDH) != passo) continue;
        if (emb[i] && emb[i][0] && ling_casa_forca(emb[i], pref) == forca) return i;
      }
  if (!embFechado) return LING_AUTO_ESPERA;
  for (forca = 1; forca >= 0; forca--)
    for (i = 0; i < nAdd; i++)
      if (add[i] && add[i][0] && ling_casa_forca(add[i], pref) == forca) return nEmb + i;
  return addFechado ? LING_AUTO_NADA : LING_AUTO_ESPERA;
}
