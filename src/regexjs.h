#ifndef NV_REGEXJS_H
#define NV_REGEXJS_H
#include <stddef.h>

// REGEX ENGINE IN THE JAVASCRIPT DIALECT, its own and small (a single file, no
// dependency). It exists for the BADGE PACKAGES: the Nuvio package carries each rule as
// a web `new RegExp(pattern, flags)`, and there is no JS engine on the TV.
//
// Supports: alternation, groups (capturing and non-capturing; the capture is not kept),
// classes [..] with ranges and \d \w \s, \d \D \w \W \s \S \b \B, ^ $, dot, greedy and
// lazy quantifiers (* + ? {n} {n,} {n,m}), lookahead (?= ?!) and lookbehind (?<= ?<!),
// flags i m s. Text in UTF-8 (the class and the dot consume one whole character;
// upper/lower case only in ASCII).
// Does NOT support: back-references (\1, \k<n>) and \p{..} properties: a pattern with
// them does not compile (and the caller discards it).
//
// Protection: matching has a ceiling on steps and depth, and exceeding it counts as
// "no match". No pattern brings the app down or freezes it.
#define REGEXJS_I 1
#define REGEXJS_M 2
#define REGEXJS_S 4

typedef struct RegexJs RegexJs;

// NULL if the pattern is invalid; `erro` (optional) receives the reason.
RegexJs *regexjs_compilar(const char *padrao, int flags, char *erro, size_t errotam);
// As in the web: accepts the inline flag groups at the START, "(?i)", "(?ims)"
// (Python/Java), and turns them into flags before compiling.
RegexJs *regexjs_compilar_web(const char *padrao, char *erro, size_t errotam);
// 1 if the pattern matches at ANY point of the text (RegExp.prototype.test).
int regexjs_testar(const RegexJs *re, const char *texto, size_t n);
void regexjs_liberar(RegexJs *re);
#endif
