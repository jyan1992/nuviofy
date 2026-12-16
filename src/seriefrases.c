// Quotes (Wikiquote) and production sheet (Wikidata). See seriefrases.h for
// WHAT exists and what was measured and discarded; here are the cost and the parse.
//
// --- NETWORK BUDGET --------------------------------------------------------
//
//   WHEN: only in seriefrases_abrir(), called when the person ENTERS the section.
//     Opening the title page triggers nothing.
//
//   HOW MUCH: 2 requests per title, at most:
//     1) ONE query to Wikidata (SPARQL) that brings at once the facts ALREADY WITH
//        a label in Portuguese AND the address of the Wikiquote page. MEASURED:
//        0.7 to 1.5 KB of response and ~750 ms. The obvious alternative
//        (wbgetentities of the whole item) returns 252 KB for the same title:
//        it was measured and rejected for that, and it would still need a second
//        request just to translate the Q-ids into names.
//     2) ONE parse=wikitext of the Wikiquote page, when it exists.
//     A title with no Wikiquote page costs 1 request; a title with no item in
//     Wikidata costs 1 and ends there.
//
//   CACHE: `frases-<imdb>.txt` in dados_dir(), validity 30 DAYS. Wikiquote and
//     Wikidata change on a scale of months, and the most expensive thing here is the trip,
//     not the data. THE NEGATIVE CACHE IS WRITTEN TOO: without it, every title that
//     has nothing (most series, see the measurement in seriefrases.h) would pay
//     two requests on each visit to find out again that it has nothing.
//
//   ABANDONMENT: seriefrases_fechar() is checked between the two requests.
//
// --- DRAWING ------------------------------------------------------------------
// Only gfx_* and text, for the same reason as serieaud.c: the texture budget already
// lives against the ceiling on the reporter's TV.
#include "seriefrases.h"
#include "rede.h"
#include "js.h"
#include "dados.h"
#include "text.h"
#include "layout.h"
#include "idioma.h"
#include "ajustes.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SF_TEXTO 260
#define SF_QUEM   56
#define SF_VALIDADE_DIAS 30
#define SF_ARQ_V "# nuvio seriefrases v1"

typedef struct { char quem[SF_QUEM]; char texto[SF_TEXTO]; } SfFrase;
typedef struct { char rotulo[40]; char valor[200]; } SfFato;

static SfFrase frases[SF_FRASE_MAX];
static SfFato  fatos[SF_FATO_MAX];
static int     nFrases, nFatos, selecionado;
static char    paginaWq[200];
static int     emPortugues;
static char    imdbAtual[24];

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static char imdbPedido[24], imdbEmCurso[24];
static int  fioVivo, abandonar;
static pthread_t fio;

// --- UTIL --------------------------------------------------------------------

static void soImdb(char *dst, unsigned tam, const char *s) {
  unsigned k = 0;
  if (!s) { if (tam) dst[0] = 0; return; }
  while (s[k] && s[k] != ':' && k + 1 < tam) { dst[k] = s[k]; k++; }
  dst[k] = 0;
}

// Percent-encoding. It exists because the query goes IN THE URL and has quotes, braces,
// brackets and accents: none of that survives raw in a GET.
static void urlenc(char *dst, size_t tam, const char *s) {
  static const char HEX[] = "0123456789ABCDEF";
  size_t k = 0;
  for (; *s && k + 4 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      dst[k++] = (char)c;
    } else {
      dst[k++] = '%'; dst[k++] = HEX[c >> 4]; dst[k++] = HEX[c & 15];
    }
  }
  dst[k] = 0;
}

// Value of a variable of the SPARQL result. The body is
//   {"head":…,"results":{"bindings":[{"qe":{"type":"uri","value":"…"},…}]}}
// and a js_texto(corpo, NULL, "value") would pick the FIRST "value" in the document,
// which belongs to another variable. Here the range is cut out of the object of the
// requested variable before searching.
// THE SPACE MATTERS: the endpoint answers with PRETTY-PRINTED JSON, `"qe" : {` with
// spaces on both sides of the colon. The first version here searched for the raw
// `"qe":{` and found NOTHING, on any title, against the real server; the test passed
// because the fixture had been generated compact. So the search here skips spaces, and the test
// fixture is now the response as it arrives on the wire.
static int sparqlCampo(const char *corpo, const char *var, char *dst, size_t tam) {
  char chave[24];
  const char *p = corpo;
  size_t n;
  if (tam) dst[0] = 0;
  if (!corpo) return 0;
  snprintf(chave, sizeof chave, "\"%s\"", var);
  n = strlen(chave);
  while ((p = strstr(p, chave)) != NULL) {
    const char *q = p + n;
    while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r') q++;
    if (*q != ':') { p += n; continue; }
    q++;
    while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r') q++;
    if (*q != '{') { p += n; continue; }
    return js_texto(q, js_fim(q), "value", dst, tam) && dst[0];
  }
  return 0;
}

// "185000000" -> "185 mi". No decimal places above 100 million: the third
// decimal of a box office says nothing at 3 m of distance.
static void dinheiro(char *dst, size_t tam, double v, const char *simbolo) {
  if (v >= 1000000000.0) { snprintf(dst, tam, i18n("%s %.2f bi"), simbolo, v / 1e9); idioma_decimal_texto(dst, ajustes_idioma()); }
  else if (v >= 1000000.0) snprintf(dst, tam, i18n("%s %.0f mi"), simbolo, v / 1e6);
  else snprintf(dst, tam, i18n("%s %.0f mil"), simbolo, v / 1e3);
}

// Currency symbol by the Q-id of the unit. Only the three that actually appear; for
// any other the FACT IS OMITTED instead of showing a number without a unit:
// "185.000.000" without a currency is worse than showing nothing.
static const char *moeda(const char *unidade) {
  if (strstr(unidade, "Q4917"))  return "US$";
  if (strstr(unidade, "Q4916"))  return "€";
  if (strstr(unidade, "Q25224")) return "£";
  return NULL;
}

// Keeps at most `max` items of a list separated by " · ". The Wikidata lists are long
// (Breaking Bad has eleven awards with a Portuguese label) and
// the panel has four lines: without this cut, the line limit of txt_bloco
// swallowed the LAST item in half. That is what the first capture showed:
// "vencedores do MTV Movie Award" without the rest of the award name.
static void primeirosItens(char *s, int max) {
  char *p = s;
  int n = 1;
  while ((p = strstr(p, " \xc2\xb7 ")) != NULL) {
    if (++n > max) { *p = 0; return; }
    p += 3;
  }
}

// When the value still does not fit in the field, IT CUTS AT THE SEPARATOR, never in the
// middle of a word. A list with fewer items is still true; half an award name is not.
static void addFato(const char *rotulo, const char *valor) {
  char *d;
  size_t tam;
  if (nFatos >= SF_FATO_MAX || !valor || !valor[0]) return;
  snprintf(fatos[nFatos].rotulo, sizeof fatos[nFatos].rotulo, "%s", rotulo);
  d = fatos[nFatos].valor;
  tam = sizeof fatos[nFatos].valor;
  if (strlen(valor) >= tam) {
    char *sep;
    memcpy(d, valor, tam - 1);
    d[tam - 1] = 0;
    sep = strstr(d, " \xc2\xb7 ");
    if (sep) {
      char *prox = sep;
      while ((prox = strstr(prox + 1, " \xc2\xb7 ")) != NULL) sep = prox;
      *sep = 0;
    }
  } else {
    snprintf(d, tam, "%s", valor);
  }
  nFatos++;
}

// --- WIKITEXT CLEANUP -----------------------------------------------------
//
// It is not a MediaWiki parser and does not intend to be one. The target is a dialogue
// line, and what spoils a dialogue line is always the same half dozen markup:
// [[link|text]], {{template}}, ''italic''/'''bold''',
// <ref>…</ref> and the stage directions in brackets ([pause]).
// `tam` is the size of `s`, and there is NO silent cut: the caller compares the
// length afterwards and discards a speech that is too long instead of showing half
// a sentence. The first version truncated in here and the result appeared on screen
// as "…os que est o f": a sentence cut in the middle of a word.
static void limparWiki(char *s, size_t tam) {
  char saida[1400];
  size_t k = 0, i = 0, n = strlen(s);
  while (i < n && k + 1 < sizeof saida) {
    if (s[i] == '[' && s[i + 1] == '[') {
      // [[target|text]] keeps the text; [[target]] keeps the target.
      const char *fim = strstr(s + i, "]]");
      const char *bar = NULL, *q;
      size_t ini;
      if (!fim) break;
      for (q = s + i + 2; q < fim; q++) if (*q == '|') bar = q;
      ini = (size_t)((bar ? bar + 1 : s + i + 2) - s);
      while (ini < (size_t)(fim - s) && k + 1 < sizeof saida) saida[k++] = s[ini++];
      i = (size_t)(fim - s) + 2;
      continue;
    }
    if (s[i] == '{' && s[i + 1] == '{') {
      const char *fim = strstr(s + i, "}}");
      if (!fim) break;
      i = (size_t)(fim - s) + 2;
      continue;
    }
    if (s[i] == '<') {
      const char *fim;
      // <ref>…</ref> goes OUT ENTIRELY, content included. Removing only the tags leaves the
      // text of the note stuck to the speech ("…now" + "x" = "nowx"), which is
      // exactly what the test caught.
      if (!strncmp(s + i, "<ref", 4)) {
        fim = strstr(s + i, "</ref>");
        if (fim) { i = (size_t)(fim - s) + 6; continue; }
      }
      fim = strchr(s + i, '>');
      if (!fim) break;
      i = (size_t)(fim - s) + 1;
      continue;
    }
    if (s[i] == '[') {                 // rubrica: [pausa], [para Gordon]
      const char *fim = strchr(s + i, ']');
      if (!fim) break;
      i = (size_t)(fim - s) + 1;
      continue;
    }
    if (s[i] == '\'' && s[i + 1] == '\'') {
      while (i < n && s[i] == '\'') i++;
      continue;
    }
    saida[k++] = s[i++];
  }
  saida[k] = 0;
  // Colapsa espaco e apara.
  { size_t j = 0, w = 0;
    while (saida[j] == ' ') j++;
    for (; saida[j]; j++) {
      if (saida[j] == ' ' && w > 0 && saida[j - 1] == ' ') continue;
      saida[w++] = saida[j];
    }
    while (w > 0 && (saida[w - 1] == ' ' || saida[w - 1] == '\t')) w--;
    saida[w] = 0; }
  // Quotes around the whole sentence: the Portuguese page wraps every speech in
  // quotes, and the card already presents the sentence as a sentence. Two layers of quotes
  // come out on screen as ""like this"".
  { char *a = saida;
    size_t w = strlen(a);
    if (w >= 2 && a[0] == '"' && a[w - 1] == '"') { a[w - 1] = 0; a++; }
    snprintf(s, tam, "%s", a); }
}

// The wikitext comes as ONE giant JSON string in parse.wikitext.*; tens of
// KB. It does not fit in a stack buffer and js_texto does not work (it copies to a
// fixed size), so the string is UNESCAPED IN THE RESPONSE'S OWN BUFFER: the escaped \n
// become real line breaks and the text is ready to be read line
// by line. It returns the start of the wikitext inside `corpo`, or NULL.
//
// The key search skips spaces instead of hard-coding `"*":"`. MediaWiki answers compact
// today, but that is server configuration, and the Wikidata endpoint has already
// proven the opposite: there the response comes pretty-printed, and the first version
// of the SPARQL reader, which hard-coded the format, found NOTHING against the real
// server while passing the test.
static char *desescapar(char *corpo) {
  char *w = strstr(corpo, "\"wikitext\"");
  char *le, *es;
  if (w) w = strstr(w, "\"*\"");
  if (!w) return NULL;
  w += 3;
  while (*w == ' ' || *w == '\n' || *w == '\r' || *w == '\t') w++;
  if (*w != ':') return NULL;
  w++;
  while (*w == ' ' || *w == '\n' || *w == '\r' || *w == '\t') w++;
  if (*w != '"') return NULL;
  le = es = ++w;
  while (*le) {
    if (*le == '\\' && le[1] == 'n') { *es++ = '\n'; le += 2; continue; }
    if (*le == '\\' && le[1] == '"') { *es++ = '"';  le += 2; continue; }
    if (*le == '\\' && le[1] == '\\') { *es++ = '\\'; le += 2; continue; }
    if (*le == '\\' && le[1] == 't') { *es++ = ' ';  le += 2; continue; }
    // \uXXXX BECOMES REAL UTF-8, not a space. js.h swaps \u for a space on purpose (there the texts are for
    // display and come full of emoji), but here that ERASED ALL THE ACCENTS: the Portuguese page of the Matrix came out
    // as "Eu sei que voc esta ai fora". MediaWiki escapes every non-ASCII character,
    // so without this conversion the pt-wikiquote is unreadable.
    //
    // The encoding is done IN THE BUFFER ITSELF: \uXXXX takes 6 bytes and the UTF-8
    // of a BMP character takes at most 3, so the text only shrinks. The surrogate pair (emoji, outside the BMP) becomes a space: no film quote
    // depends on it, and joining the two halves would require looking ahead.
    if (*le == '\\' && le[1] == 'u') {
      unsigned v = 0;
      int d;
      for (d = 0; d < 4; d++) {
        char c = le[2 + d];
        if (c >= '0' && c <= '9') v = v * 16 + (unsigned)(c - '0');
        else if ((c | 32) >= 'a' && (c | 32) <= 'f') v = v * 16 + (unsigned)((c | 32) - 'a' + 10);
        else { v = 0xFFFF; break; }
      }
      le += 6;
      if (v >= 0xD800 && v <= 0xDFFF) { *es++ = ' '; continue; }
      if (v < 0x80) { *es++ = (char)v; }
      else if (v < 0x800) {
        *es++ = (char)(0xC0 | (v >> 6));
        *es++ = (char)(0x80 | (v & 0x3F));
      } else {
        *es++ = (char)(0xE0 | (v >> 12));
        *es++ = (char)(0x80 | ((v >> 6) & 0x3F));
        *es++ = (char)(0x80 | (v & 0x3F));
      }
      continue;
    }
    if (*le == '"') break;
    *es++ = *le++;
  }
  *es = 0;
  return w;
}

// Sections that are NOT a character. Without this list, the "who" of half of the
// film quotes would come out as "Taglines" or "Cast".
static int secaoDeFala(const char *t) {
  static const char *NAO[] = { "Taglines", "Cast", "External links", "See also",
                               "About", "Quotes about", "Songs", "Contents",
                               "Main", "Seasons", NULL };
  int k;
  if (!t[0]) return 0;
  for (k = 0; NAO[k]; k++) if (!strncmp(t, NAO[k], strlen(NAO[k]))) return 0;
  return 1;
}

// Extracts up to `max` candidates from the wikitext. Two formats coexist in Wikiquote
// and both appear in the measured titles:
//   FILM   `== Character ==` followed by `* speech`   (Dark Knight, Matrix)
//   SERIES `: '''Character''': speech`                (Severance, The Bear)
// Returns how many it found.
static int extrairFalas(const char *wikitexto, SfFrase *saida, int max) {
  const char *p = wikitexto;
  char secao[SF_QUEM] = "";
  // secaoValida follows the LEVEL 2 heading, and a subsection does NOT rewrite it. MEASURED
  // on the Breaking Bad page: it is an index, and the only thing resembling dialogue
  // is in `=== Dialogue ===` INSIDE `== About ''{{PAGENAME}}'' ==`: these are interview
  // quotes from Rolling Stone, not lines of the series. Without the level, "Dialogue" reopened the section and the panel
  // filled with statements by Vince Gilligan as if they were Walter's lines.
  int secaoValida = 1;
  int n = 0;
  while (p && *p && n < max) {
    const char *fim = strchr(p, '\n');
    size_t len = fim ? (size_t)(fim - p) : strlen(p);
    char linha[1200];
    if (len >= sizeof linha) len = sizeof linha - 1;
    memcpy(linha, p, len);
    linha[len] = 0;
    p = fim ? fim + 1 : NULL;

    if (linha[0] == '=') {
      char *q = linha;
      size_t j;
      int nivel = 0;
      while (*q == '=') { nivel++; q++; }
      while (*q == ' ') q++;
      j = strlen(q);
      while (j > 0 && (q[j - 1] == '=' || q[j - 1] == ' ')) q[--j] = 0;
      limparWiki(q, SF_QUEM);
      if (nivel <= 2) {
        snprintf(secao, sizeof secao, "%s", q);
        secaoValida = secaoDeFala(secao);
      }
      continue;
    }
    if (linha[0] != '*' && linha[0] != ':') continue;
    // A SECTION THAT IS NOT A CHARACTER'S YIELDS NO SPEECH, even with a declared "who".
    // "Taglines" carries advertising, "Cast" carries the cast list and
    // "About ''X''" carries interviews: the three with the same speech markup.
    if (!secaoValida) continue;
    { char *q = linha + 1;
      char quem[SF_QUEM] = "";
      while (*q == ' ' || *q == '*' || *q == ':') q++;
      // `'''Personagem''': fala` — o negrito seguido de dois-pontos e o unico
      // sinal confiavel de quem fala.
      if (!strncmp(q, "'''", 3)) {
        char *f = strstr(q + 3, "''':");
        if (f) {
          size_t t = (size_t)(f - (q + 3));
          if (t >= sizeof quem) t = sizeof quem - 1;
          memcpy(quem, q + 3, t);
          quem[t] = 0;
          limparWiki(quem, sizeof quem);
          q = f + 4;
          while (*q == ' ') q++;
        }
      }
      // A line entirely in italics is a credit or stage direction ("''Directed by
      // …''"), not a speech. Discard it BEFORE cleaning, which is when the italics
      // can still be seen.
      if (!quem[0] && q[0] == '\'' && q[1] == '\'') continue;
      // A SECTION THAT IS NOT A CHARACTER IS ONLY VALID WITH A DECLARED SPEAKER. Without this
      // line, the items of "Taglines" (poster lines, advertising) got in
      // as if they were speech: the test caught "Uma frase de cartaz…" in the list.
      if (!quem[0] && secao[0]) snprintf(quem, sizeof quem, "%s", secao);
      limparWiki(q, sizeof linha - (size_t)(q - linha));
      // A SPEECH THAT IS TOO LONG IS DISCARDED, never cut: a card that ends in the
      // middle of a word looks like a defect, and "…" at the end of a quote suggests that the sentence
      // still belongs to it when nobody knows.
      if (strlen(q) < 25 || strlen(q) > SF_TEXTO - 1) continue;
      if (strchr(q, '|') || !strncmp(q, "File:", 5)) continue;
      snprintf(saida[n].texto, SF_TEXTO, "%s", q);
      snprintf(saida[n].quem, SF_QUEM, "%s", quem);
      n++;
    }
  }
  return n;
}

// --- CACHE -------------------------------------------------------------------

// Casa (2026-12-15): Wikidata labels (filming places, awards, network, source work) are asked in the app's
// metadata language with English as fallback. They used to be asked in Portuguese only and shown as they came,
// because i18n() cannot translate proper names: an Italian TV read "Tóquio" and "Óscar de melhor fotografia".
static void idiomaRotulos(char *dst, unsigned tam) {
  const char *t = ajustes_tmdb_idioma();
  unsigned j = 0;
  while (t && t[j] && t[j] != '-' && j + 1 < tam && j < 3) {
    char c = t[j];
    dst[j++] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
  }
  dst[j] = 0;
  if (!dst[0]) snprintf(dst, tam, "en");
}

static void nomeArquivo(char *dst, unsigned tam, const char *imdb) {
  char limpo[24];
  unsigned k = 0, j = 0;
  while (imdb[k] && j + 1 < sizeof limpo) {
    char c = imdb[k++];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
      limpo[j++] = c;
  }
  limpo[j] = 0;
  // Casa (2026-12-15): the language is part of the name, since the cached facts are already in that language.
  { char lg[8]; idiomaRotulos(lg, sizeof lg);
    snprintf(dst, tam, "frases-%s-%s.txt", limpo, lg); }
}

// One line per record, with the type in front. Fields are separated by TAB, and so TAB and line break
// are swapped for a space when writing: a dialogue quote with a TAB inside would split the record in two.
static void gravarCache(void) {
  char nome[64];
  char *buf;
  size_t cap = 8192, k = 0;
  int i;
  if (!imdbAtual[0]) return;
  buf = (char *)malloc(cap);
  if (!buf) return;
  nomeArquivo(nome, sizeof nome, imdbAtual);
  k += (size_t)snprintf(buf + k, cap - k, "%s\n%lld\t%s\t%d\n", SF_ARQ_V,
                        (long long)time(NULL), paginaWq, emPortugues);
  for (i = 0; i < nFatos && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k, "F\t%s\t%s\n", fatos[i].rotulo,
                          fatos[i].valor);
  for (i = 0; i < nFrases && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k, "Q\t%s\t%s\n", frases[i].quem,
                          frases[i].texto);
  dados_gravar_leve(nome, buf);
  free(buf);
}

// 1 when there was a VALID cache (including the negative cache, which is a file with
// a header and no record).
//
// READING THE DISK IS UP TO THE CALLER, and it happens WITHOUT the module lock: for the same
// reason noted in serieaud.c, holding the lock during I/O would make the
// drawing loop wait for a file in the next seriefrases_carregando().
static int aplicarCache(char *b, const char *imdb) {
  char *p;
  long long quando = 0;
  (void)imdb;
  if (!b) return 0;
  if (strncmp(b, SF_ARQ_V, strlen(SF_ARQ_V))) return 0;
  p = strchr(b, '\n');
  if (!p) return 0;
  p++;
  paginaWq[0] = 0;
  emPortugues = 0;
  if (sscanf(p, "%lld", &quando) != 1) return 0;
  if ((long long)time(NULL) - quando > (long long)SF_VALIDADE_DIAS * 86400)
    return 0;
  { const char *t1 = strchr(p, '\t');
    if (t1) {
      const char *t2 = strchr(t1 + 1, '\t');
      size_t n = t2 ? (size_t)(t2 - t1 - 1) : 0;
      if (n && n < sizeof paginaWq) { memcpy(paginaWq, t1 + 1, n); paginaWq[n] = 0; }
      if (t2) emPortugues = atoi(t2 + 1);
    } }
  p = strchr(p, '\n');
  nFrases = nFatos = 0;
  while (p) {
    char tipo;
    const char *a, *bb, *fimLinha;
    p++;
    fimLinha = strchr(p, '\n');
    if (!fimLinha || !*p) break;
    tipo = *p;
    a = strchr(p, '\t');
    bb = a ? strchr(a + 1, '\t') : NULL;
    if (a && bb && bb < fimLinha) {
      size_t na = (size_t)(bb - a - 1), nb = (size_t)(fimLinha - bb - 1);
      if (tipo == 'F' && nFatos < SF_FATO_MAX) {
        if (na >= sizeof fatos[0].rotulo) na = sizeof fatos[0].rotulo - 1;
        if (nb >= sizeof fatos[0].valor) nb = sizeof fatos[0].valor - 1;
        memcpy(fatos[nFatos].rotulo, a + 1, na); fatos[nFatos].rotulo[na] = 0;
        memcpy(fatos[nFatos].valor, bb + 1, nb); fatos[nFatos].valor[nb] = 0;
        nFatos++;
      } else if (tipo == 'Q' && nFrases < SF_FRASE_MAX) {
        if (na >= SF_QUEM) na = SF_QUEM - 1;
        if (nb >= SF_TEXTO) nb = SF_TEXTO - 1;
        memcpy(frases[nFrases].quem, a + 1, na); frases[nFrases].quem[na] = 0;
        memcpy(frases[nFrases].texto, bb + 1, nb); frases[nFrases].texto[nb] = 0;
        nFrases++;
      }
    }
    p = (char *)fimLinha;
  }
  return 1;
}

// --- THE QUERY --------------------------------------------------------------
//
// ONE query brings everything. The `wdt:P345 "<imdb>"` is the only honest link between
// the id this app has and the Wikimedia world: it is Wikidata itself stating
// "this item IS this IMDb film", not a match by name (which errs on remakes, on title
// translations and on namesake series).
//
// MAX(?bil) is the WORLDWIDE box office: Wikidata also stores the domestic and the
// international as sibling statements, and the largest of the three is the worldwide one. The
// unit comes by SAMPLE and not by MAX: they are all the same currency for the same
// title; if one day they are not, the worst case is the wrong symbol, and that is why
// moeda() only accepts three known Q-ids and omits the rest.
static const char *CONSULTA =
  "SELECT (SAMPLE(?wqE) AS ?qe)(SAMPLE(?wqP) AS ?qp)(MAX(?orc) AS ?o)"
  "(SAMPLE(?orcU) AS ?ou)(MAX(?bil) AS ?b)(SAMPLE(?bilU) AS ?bu)"
  "(SAMPLE(?nEp) AS ?n)(SAMPLE(?dur) AS ?d)"
  "(GROUP_CONCAT(DISTINCT ?locL;separator=\" \xc2\xb7 \") AS ?loc)"
  "(GROUP_CONCAT(DISTINCT ?preL;separator=\" \xc2\xb7 \") AS ?pr)"
  "(SAMPLE(?emiL) AS ?em)(SAMPLE(?basL) AS ?ba) WHERE {"
  "?f wdt:P345 \"%s\"."
  "OPTIONAL{?wqE schema:about ?f;schema:isPartOf <https://en.wikiquote.org/>}"
  "OPTIONAL{?wqP schema:about ?f;schema:isPartOf <https://pt.wikiquote.org/>}"
  "OPTIONAL{?f p:P2130/psv:P2130 [wikibase:quantityAmount ?orc;wikibase:quantityUnit ?orcU]}"
  "OPTIONAL{?f p:P2142/psv:P2142 [wikibase:quantityAmount ?bil;wikibase:quantityUnit ?bilU]}"
  "OPTIONAL{?f wdt:P1113 ?nEp}OPTIONAL{?f wdt:P2047 ?dur}"
  "OPTIONAL{?f wdt:P915 ?lo. OPTIONAL{?lo rdfs:label ?lo1 FILTER(lang(?lo1)=\"%s\")}"
  "OPTIONAL{?lo rdfs:label ?lo2 FILTER(lang(?lo2)=\"en\")} BIND(COALESCE(?lo1,?lo2) AS ?locL)}"
  "OPTIONAL{?f wdt:P166 ?pre. OPTIONAL{?pre rdfs:label ?pre1 FILTER(lang(?pre1)=\"%s\")}"
  "OPTIONAL{?pre rdfs:label ?pre2 FILTER(lang(?pre2)=\"en\")} BIND(COALESCE(?pre1,?pre2) AS ?preL)}"
  "OPTIONAL{?f wdt:P449 ?emi. OPTIONAL{?emi rdfs:label ?emi1 FILTER(lang(?emi1)=\"%s\")}"
  "OPTIONAL{?emi rdfs:label ?emi2 FILTER(lang(?emi2)=\"en\")} BIND(COALESCE(?emi1,?emi2) AS ?emiL)}"
  "OPTIONAL{?f wdt:P144 ?bas. OPTIONAL{?bas rdfs:label ?bas1 FILTER(lang(?bas1)=\"%s\")}"
  "OPTIONAL{?bas rdfs:label ?bas2 FILTER(lang(?bas2)=\"en\")} BIND(COALESCE(?bas1,?bas2) AS ?basL)}}";

// The User-Agent is not courtesy: Wikimedia refuses a client without identification, and
// a 403 here would show up as "the title has nothing". It stays IN ENGLISH on purpose: it is a
// protocol header, not screen text, and in Portuguese tests/i18n.sh flagged it as a string without i18n().
// Casa (2026-12-12): Nuviofy identifies itself, not as the original app. The contact URL
// is the public repository of the app.
#ifdef NV_NUVIOFY
#include "nuviofyrepo.h"
#define SF_UA "User-Agent: Nuviofy/1.0 (" NV_REPO_URL ")"
#else
#define SF_UA "User-Agent: NuvioTV/1.0 (https://github.com/iqui27/nuvio-native-legacy)"
#endif
static const char *const CAB[] = {
  SF_UA,
  "Accept: application/sparql-results+json",
  NULL
};
static const char *const CAB_WQ[] = {
  SF_UA,
  NULL
};

// Same reason as finalizar() in serieaud.c: without this continuation, switching
// title while the search is in the air leaves the next page empty forever.
static void *buscar(void *arg);
static void finalizar(const char *imdb) {
  int continuar = 0;
  pthread_mutex_lock(&trava);
  if (strcmp(imdbPedido, imdb)) {
    snprintf(imdbEmCurso, sizeof imdbEmCurso, "%s", imdbPedido);
    abandonar = 0;
    continuar = 1;
  } else {
    fioVivo = 0;
  }
  pthread_mutex_unlock(&trava);
  if (continuar) {
    if (pthread_create(&fio, NULL, buscar, NULL) != 0) {
      pthread_mutex_lock(&trava); fioVivo = 0; pthread_mutex_unlock(&trava);
    } else pthread_detach(fio);
  }
}

static int deveParar(void) {
  int p;
  pthread_mutex_lock(&trava);
  p = abandonar;
  pthread_mutex_unlock(&trava);
  return p;
}

// "https://en.wikiquote.org/wiki/The_Dark_Knight_(film)" -> the page title.
static void tituloDaUrl(const char *url, char *dst, size_t tam) {
  const char *p = strstr(url, "/wiki/");
  size_t k = 0;
  if (tam) dst[0] = 0;
  if (!p) return;
  p += 6;
  // O sitelink vem percent-encoded; desfaz para poder pedir a pagina por nome.
  while (*p && k + 1 < tam) {
    if (*p == '%' && p[1] && p[2]) {
      int hi = p[1] <= '9' ? p[1] - '0' : (p[1] | 32) - 'a' + 10;
      int lo = p[2] <= '9' ? p[2] - '0' : (p[2] | 32) - 'a' + 10;
      dst[k++] = (char)((hi << 4) | lo);
      p += 3;
      continue;
    }
    dst[k++] = *p == '_' ? ' ' : *p;
    p++;
  }
  dst[k] = 0;
}

static void *buscar(void *arg) {
  char imdb[24], consulta[3000], cod[9000], url[9400], lg[8];
  char *corpo;
  char wqE[300] = "", wqP[300] = "";
  int respondeu = 0;
  (void)arg;

  pthread_mutex_lock(&trava);
  snprintf(imdb, sizeof imdb, "%s", imdbEmCurso);
  pthread_mutex_unlock(&trava);

  // 1. CACHE — inclusive o negativo.
  { int achou;
    char nomeC[64], *bruto;
    nomeArquivo(nomeC, sizeof nomeC, imdb);
    bruto = dados_ler(nomeC);            /* I/O OUTSIDE the module lock */
    pthread_mutex_lock(&trava);
    achou = aplicarCache(bruto, imdb);
    pthread_mutex_unlock(&trava);
    free(bruto);
    if (achou) {
      printf("[frases] %s: cache (%d frases, %d fatos), 0 pedidos\n",
             imdb, nFrases, nFatos);
      fflush(stdout);
      finalizar(imdb);
      return NULL;
    } }

  // 2. WIKIDATA: facts + the Wikiquote address, in a single request.
  idiomaRotulos(lg, sizeof lg);
  snprintf(consulta, sizeof consulta, CONSULTA, imdb, lg, lg, lg, lg);
  urlenc(cod, sizeof cod, consulta);
  snprintf(url, sizeof url, "https://query.wikidata.org/sparql?query=%s", cod);
  corpo = deveParar() ? NULL : rede_baixar_com(url, 20, CAB);
  respondeu = corpo != NULL;
  if (corpo) {
    char v[300], u[120];
    pthread_mutex_lock(&trava);
    if (!strcmp(imdb, imdbPedido)) {
      // The fact NAMES ("Filmado em") stay in Portuguese, as i18n keys translated by the drawing. The VALUES
      // come from Wikidata already in the metadata language (Casa 2026-12-15), and the cache file carries that
      // language in its name, so switching language asks again instead of showing the old one.
      nFatos = 0;
      if (sparqlCampo(corpo, "o", v, sizeof v) &&
          sparqlCampo(corpo, "ou", u, sizeof u) && moeda(u)) {
        char d[80];
        dinheiro(d, sizeof d, atof(v), moeda(u));
        addFato("Orçamento", d);
      }
      if (sparqlCampo(corpo, "b", v, sizeof v) &&
          sparqlCampo(corpo, "bu", u, sizeof u) && moeda(u)) {
        char d[80];
        dinheiro(d, sizeof d, atof(v), moeda(u));
        addFato("Bilheteria", d);
      }
      if (sparqlCampo(corpo, "loc", v, sizeof v)) {
        primeirosItens(v, 4);
        addFato("Filmado em", v);
      }
      if (sparqlCampo(corpo, "em", v, sizeof v)) addFato("Emissora", v);
      if (sparqlCampo(corpo, "ba", v, sizeof v)) addFato("Baseado em", v);
      if (sparqlCampo(corpo, "n", v, sizeof v)) {
        char d[60];
        snprintf(d, sizeof d, i18n("%d episódios"), atoi(v));
        addFato("Ao todo", d);
      }
      // THE AWARDS ARE LISTED, NEVER COUNTED. MEASURED: the query only sees
      // the award that has a name in the chosen language or in English in Wikidata, so "3" for the Dark Knight
      // awards would mean "3 awards with a label in that language", and writing "won 3
      // awards" would be false. The list does not promise completeness; a number
      // would.
      if (sparqlCampo(corpo, "pr", v, sizeof v)) {
        primeirosItens(v, 3);
        addFato("Prêmios", v);
      }
      if (sparqlCampo(corpo, "qp", wqP, sizeof wqP)) { /* prefere o portugues */ }
      sparqlCampo(corpo, "qe", wqE, sizeof wqE);
    }
    pthread_mutex_unlock(&trava);
    free(corpo);
  }

  // 3. WIKIQUOTE, only if there is a page.
  if (!deveParar() && (wqP[0] || wqE[0])) {
    char pagina[220], cod2[700];
    int pt = wqP[0] != 0;
    tituloDaUrl(pt ? wqP : wqE, pagina, sizeof pagina);
    urlenc(cod2, sizeof cod2, pagina);
    snprintf(url, sizeof url,
             "https://%s.wikiquote.org/w/api.php?action=parse&format=json"
             "&prop=wikitext&page=%s", pt ? "pt" : "en", cod2);
    corpo = rede_baixar_com(url, 20, CAB_WQ);
    if (corpo) {
      // The wikitext comes as ONE giant JSON string in parse.wikitext.*. It
      // does not fit in a stack buffer, and js_texto does not work: it copies to a
      // fixed size. What matters are the LINES, so the escaped \n become real line breaks
      // in the buffer itself and the rest is read directly.
      char *w = desescapar(corpo);
      if (w) {
        SfFrase cand[64];
        int n = extrairFalas(w, cand, 64);
        int k;
        pthread_mutex_lock(&trava);
        if (!strcmp(imdb, imdbPedido)) {
          nFrases = 0;
          // SCATTERED across the document, not the first ones: a film page
          // is organized by character, so the first six would all be
          // from the same one. A uniform step crosses the whole list and brings
          // different people.
          for (k = 0; k < SF_FRASE_MAX && n > 0; k++) {
            int idx = n <= SF_FRASE_MAX ? k : (k * n) / SF_FRASE_MAX;
            if (idx >= n) break;
            frases[nFrases++] = cand[idx];
          }
          snprintf(paginaWq, sizeof paginaWq, "%s", pagina);
          emPortugues = pt;
        }
        pthread_mutex_unlock(&trava);
      }
      free(corpo);
    }
  }

  pthread_mutex_lock(&trava);
  // IT STORES EVEN AN EMPTY RESULT, but ONLY IF THE SERVER ANSWERED. The difference is not
  // a detail: "this title has nothing" is a fact worth 30 days of cache;
  // "the endpoint did not answer" is worth nothing, and storing the second as if it were
  // the first leaves the title EMPTY FOR A MONTH because of one timeout.
  //
  // IT HAPPENED IN THE LIVE CHECK (16/09/2026): query.wikidata.org
  // answered with failure 28 (timeout) for tt0468569, and the previous version
  // stored the empty result. Wikidata is a public service with a usage limit; this will
  // happen again.
  if (!strcmp(imdb, imdbPedido) && respondeu) gravarCache();
  printf("[frases] %s: %d frases, %d fatos\n", imdb, nFrases, nFatos);
  fflush(stdout);
  pthread_mutex_unlock(&trava);
  finalizar(imdb);
  return NULL;
}

// --- API ---------------------------------------------------------------------

void seriefrases_abrir(const char *imdb) {
  char id[24];
  int precisa = 0;
  soImdb(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&trava);
  if (!strcmp(id, imdbAtual)) { pthread_mutex_unlock(&trava); return; }
  nFrases = nFatos = selecionado = 0;
  paginaWq[0] = 0;
  emPortugues = 0;
  snprintf(imdbAtual, sizeof imdbAtual, "%s", id);
  snprintf(imdbPedido, sizeof imdbPedido, "%s", id);
  abandonar = 0;
  if (!fioVivo) {
    snprintf(imdbEmCurso, sizeof imdbEmCurso, "%s", id);
    fioVivo = 1;
    precisa = 1;
  }
  pthread_mutex_unlock(&trava);
  if (precisa) {
    if (pthread_create(&fio, NULL, buscar, NULL) != 0) {
      pthread_mutex_lock(&trava); fioVivo = 0; pthread_mutex_unlock(&trava);
    } else pthread_detach(fio);
  }
}

void seriefrases_fechar(void) {
  pthread_mutex_lock(&trava);
  abandonar = 1;
  pthread_mutex_unlock(&trava);
}

int seriefrases_carregando(void) {
  int v;
  pthread_mutex_lock(&trava);
  v = fioVivo;
  pthread_mutex_unlock(&trava);
  return v;
}

int seriefrases_n(void) { return nFrases; }
const char *seriefrases_quem(int i) {
  return (i >= 0 && i < nFrases) ? frases[i].quem : "";
}
const char *seriefrases_texto(int i) {
  return (i >= 0 && i < nFrases) ? frases[i].texto : "";
}
const char *seriefrases_pagina(void) { return paginaWq; }
int seriefrases_em_portugues(void) { return emPortugues; }
int seriefrases_n_fatos(void) { return nFatos; }
const char *seriefrases_fato_rotulo(int i) {
  return (i >= 0 && i < nFatos) ? fatos[i].rotulo : "";
}
const char *seriefrases_fato_valor(int i) {
  return (i >= 0 && i < nFatos) ? fatos[i].valor : "";
}
void seriefrases_selecionar(int i) {
  if (i < 0) i = 0;
  if (i >= nFrases) i = nFrases - 1;
  selecionado = i < 0 ? 0 : i;
}
int seriefrases_selecionado(void) { return selecionado; }

// --- DRAWING -----------------------------------------------------------------
//
// WHY THESE ARE NO LONGER CARDS.
//
// The first version stacked a rounded grey box per speech, with the character's name in smaller grey
// right below. On the capture, at 3 m, what could be read was
// SIX IDENTICAL BUBBLES, one under the other: a messaging app conversation, not a quote. The
// owner looked at the same capture and asked in one line:
// "make the writing look like a quote". The problem is typographic, and so is the fix:
// there is no new data here, and no new network request.
//
// WHAT MAKES A TEXT READ AS A QUOTE, and where each choice came from:
//
//   LARGE OPENING QUOTE MARK, in a fixed gutter on the left (SF_VAO). It is the only sign
//     that says "this is someone else's speech" BEFORE the first word is
//     read. It is in TXT_TITULO1 (76) at low alpha because it is FURNITURE, not punctuation:
//     a quote mark in the body of the text disappears at 3 m, and an opaque quote mark
//     would compete with the sentence itself. The gutter is FIXED and does not follow the quote mark,
//     so that every speech starts in the same column: several Wikiquote speeches
//     already start with dialogue quotes inside the text, and a column that moved
//     with them would throw the vertical reading out of line.
//
//     THE 76 WAS CHOSEN BY LOOKING, and the 56 that was here before was REJECTED
//     by looking. On the capture, the mark at 56 came out with about 18 px of ink inside
//     a 56 column and read as a stray INCH SYMBOL in the margin: the drawing had the
//     right shape and the wrong scale, the worst of both worlds, because it looks like carelessness
//     instead of a choice. 76 is the largest body this base has (TXT_TITULO1, the film title
//     on the detail screen) and it is Bold, and the mark in Bold holds up at low alpha without
//     becoming a thread. There is no step between 56 and 76.
//
//     IT REPEATS IN EVERY SPEECH, on purpose. A single quote mark is ambiguous in Inter,
//     whose “ glyph is made of two almost straight blocks; five in the same column stop
//     being read one by one and become the column of quotations. The repetition is what
//     resolves the ambiguity of the glyph's drawing.
//
//   THE SPEECH IS THE HERO OF THE LINE: TXT_CALLOUT (28/500) in place of the TXT_DET_SIN
//     (26/400) from before, with line spacing 38 (1.36 of the body) in place of 34
//     (1.31). It did NOT go up to TXT_HEADLINE (38/500), which was the next step,
//     for a concrete reason: TXT_HEADLINE is the style of the panel's own title ("Frases"),
//     and speech and heading at the same body and the same weight erase the hierarchy:
//     the heading stops being a heading. Between 26 and 38 there is only 28, and that is it.
//
//   ATTRIBUTION WITH A DASH (U+2014), on its own smaller line: the dash followed by the name is how
//     a quote is signed; a loose name underneath is a photo caption. The dash
//     is NOT screen text: it is a typographic mark, and the i18n scan classifies it as pure format
//     (only the "%s" is left). Checked: bash tests/i18n.sh passes clean with it, in all three scans.
//
//   NO BOX. The separator is white space plus a HAIRLINE, the same lesson Agenda learned when it
//     swapped the boxes of the rows for an axis. The hairline copies the `regua()` of Agenda, not its
//     axis: the exact numbers and the only remaining difference are in sfFilete().
//
//     THE HAIRLINE DOES NOT TOUCH THE FOCUSED QUOTE, on either side; the reason (an
//     asymmetry that the capture showed) is at the end of the drawing loop.
//
// WHAT WAS MEASURED AND REJECTED:
//
//   ITALIC. Checked in the file, not assumed: deploy/app/fonts/ has
//     InterDisplay-Regular, -Medium and -Bold and NO italic, and the TV's fallback families
//     (LG_Display-Light/Regular, DroidSans) do not have one either. All that would remain is
//     TTF_SetFontStyle(TTF_STYLE_ITALIC), which is a shear: text.c itself only accepts a synthetic
//     style for the BOLD of the fallbacks, and already notes why (it thickens the stroke without redrawing anything). A fake oblique at 3 m
//     does not read as a voice, it reads as a rendering defect. So: no italic.
//
//   CLOSING QUOTE MARK. A quote opened and closed with large quote marks becomes
//     a greeting card, and the closing one would have to float at the end of a
//     line of unpredictable length (the speech breaks into 1, 2 or 3 lines).
//     The opening one alone, in the column, marks the nature of the text and is left alone.
//
// FOCUS: the vocabulary did not change and must not change: a light surface FILLED
// with dark text, no outline, as a STEP (`sel`, no half-way state), as in
// streams.c and salvospainel.c. What changed is that the light surface is now the
// ONLY surface in the list: before, it competed with five grey boxes at 5% alpha and the focus was "the
// lightest box"; now it is "the only box".

#define SF_VAO     56.0f   // coluna da aspa de abertura
#define SF_ASPA_Y  -22.0f  // how far the quote mark rises to line up with the 1st line
#define SF_LEAD    38.0f   // entrelinha da fala (TXT_CALLOUT 28 * 1,36)
#define SF_ATRIB   12.0f   // vao entre a ultima linha da fala e a atribuicao
#define SF_PAD_V   16.0f   // folga da superficie de foco acima e abaixo
#define SF_GAP     30.0f   // vao entre uma citacao e a proxima
// 16, and not 22, by TWO measurements that gave the same number. (a) It is the same
// advance that the Agenda row uses (the `x - 16.0f` of desenhaConteudo in
// agendaui.c): both screens now cut the focus at the same distance. (b)
// The lateral safe area is NV_MARGEM_X = 80 and the panel starts at NV_CONTENT_PAD =
// 104: with 22 the focus surface fell to x = 82, two pixels INSIDE the overscan
// band, and the rounded corner of the selected item would be the first thing the
// TV trims. With 16 it stops at 88.
#define SF_PAD_H   16.0f   // quanto a superficie de foco avanca para a esquerda
#define SF_LINHAS  3       // maximo de linhas por fala

// Breaks `s` into up to `maxLinhas` lines of width `larg`, ENDING WITH AN ELLIPSIS when text was left over, and returns the height used. With `desenhar` = 0
// it only measures.
//
// WHY NOT txt_bloco. It cuts MID-WORD at the line limit, with no ellipsis ;
// a real defect of this base, already noted in agendaui.h. In a quote that is worse
// than in a synopsis: the sentence ends in the middle and whoever reads it has no way of knowing
// whether it was Wikiquote that trimmed it (the header WARNS that this happens) or
// the app. With "…" the answer is ours and is said.
//
// WHY NOT agendaui_sinopse(). It is the same shape; filling word by word, measuring with
// the app's OWN txt_linha and handing the rest to txt_linha_corta, which already
// knows how to close with "…"; but it is fixed at TWO lines and does not return a height, and
// here the focus box needs the height that came out of this same break.
//
// MEASURING AND DRAWING ARE THE SAME CODE, with a switch. The previous version measured by calling txt_bloco
// with alpha 0 and drew with alpha 1; same function,
// so it did not diverge. Keeping that property is the only way for the focus surface
// never to be off by a line: two implementations of the same break
// diverge, and they diverge silently.
//
// TRANSLATES BEFORE BREAKING, for the same reason written in txt_bloco and in
// txt_linha_corta: the break happens on the FINAL text. If the sentence were split
// in Portuguese and each piece handed to txt_linha, no piece would match
// a key in the table and the empty state would stay in Portuguese under the English app.
static float sfBloco(TxtEstilo est, const char *s, int r, int g, int b,
                     float x, float y, float larg, float lead,
                     int maxLinhas, int desenhar) {
  const char *p;
  int linha = 0;
  s = i18n(s);
  if (!s || !s[0] || larg <= 0.0f || maxLinhas <= 0) return 0.0f;
  p = s;
  while (*p && linha < maxLinhas) {
    if (linha == maxLinhas - 1) {
      // LAST LINE: txt_linha_corta measures, cuts by word and closes with "…"
      // ; and does none of that when the rest already fits.
      if (desenhar)
        txt_desenhar(txt_linha_corta(est, p, r, g, b, 255, larg),
                     x, y + lead * (float)linha);
      linha++;
      break;
    }
    { char l[SF_TEXTO + 16];
      size_t nl = 0;
      l[0] = 0;
      while (*p) {
        const char *ini = p;
        char tent[SF_TEXTO + 16];
        size_t np, k;
        while (*p && *p != ' ' && *p != '\n') p++;
        np = (size_t)(p - ini);
        if (nl + np + 2 >= sizeof tent) { p = ini; break; }
        memcpy(tent, l, nl);
        k = nl;
        if (k) tent[k++] = ' ';
        memcpy(tent + k, ini, np);
        tent[k + np] = 0;
        // THE MEASUREMENT IS THE SAME ONE THAT WILL DRAW. Estimating by an average
        // glyph width gets proper names and capitals wrong, and the error comes out as a
        // line overflowing the column; the defect this cut exists to
        // avoid.
        if ((float)txt_linha(est, tent, r, g, b, 255).w > larg && l[0]) {
          p = ini;
          break;
        }
        memcpy(l, tent, k + np + 1);
        nl = k + np;
        while (*p == ' ' || *p == '\n') p++;
      }
      if (!l[0]) break;
      if (desenhar)
        txt_desenhar(txt_linha(est, l, r, g, b, 255), x, y + lead * (float)linha);
      linha++; }
  }
  return (float)linha * lead;
}

// THE HAIRLINE that separates two quotes (and two fields of the sheet).
//
// WHERE EACH NUMBER COMES FROM, checked in the file and not from memory. The reference
// is the `regua()` of Agenda (agendaui.c), which is that screen's neutral
// horizontal line: `regua(xEixo, xDir, yl, 0.62f, 0.14f)`, 1 px high. It is NOT
// the vertical axis; that one is 3 px at 0.30 alpha, structural furniture, too strong
// for a separator. An earlier version of this comment said "same alpha as the
// axis" and was wrong on both values; whoever tried to match the two screens by that text would be off by more than double.
//
// THE DIFFERENCE THAT REMAINS is the height, 2 px here against 1 px there, and it is
// deliberate: the Agenda line runs beside a 3 px axis that already gives the screen its structure, and here the hairline is the ONLY line drawn between two
// quotes. The alpha drops from 0.14 to 0.13 in the same calculation; twice the height with
// about the same amount of ink. On the capture at 1920 it shows up up close and fades at distance, which is what a hairline must do: what separates the
// quotes at 3 m is the white gap, not the stroke.
static void sfFilete(float x, float y, float larg) {
  GfxRect f;
  f.x = x; f.y = y; f.w = larg; f.h = 2.0f;
  gfx_cor(f, 0.0f, 0.70f, 0.71f, 0.76f, 0.13f);
}

// Header common to both panels. The provenance line GOT TWO LINES of space instead of one with an ellipsis: what it says at the END ("may be trimmed") is the
// honest part of the sentence, and a cut by width would erase exactly that part. With sfBloco it wraps; only if it does not fit in two does it lose something, and then with "…" saying so.
//
// THE GAP BELOW IS 26 + SF_PAD_V, and SF_PAD_V is not decoration. The gap has to be measured against the
// TALLEST thing that can appear right below it, and that thing is not the text of the first quote: it is ITS FOCUS SURFACE, which
// starts SF_PAD_V above the text. With a plain 26, the capture with the first quote in focus
// showed the light surface rising to within 10 px of the provenance line, nearly touching its descenders; the panel looked like it had two things stuck together. Adding SF_PAD_V, the surface stops 26 px from the line,
// which is exactly the gap the text would have if the quote were not in focus:
// the header stops moving as the focus moves.
static float cabecalho(GfxRect r, const char *titulo, const char *fonte) {
  TxtLinha t = txt_linha(TXT_HEADLINE, i18n(titulo), 255, 255, 255, 255);
  float hf;
  txt_desenhar(t, r.x, r.y);
  hf = sfBloco(TXT_DET_META2, fonte, 150, 153, 162,
               r.x, r.y + (float)t.h + 6.0f, r.w, 30.0f, 2, 1);
  return (float)t.h + 6.0f + hf + 26.0f + SF_PAD_V;
}

float seriefrases_desenhar(GfxRect r) {
  char fonte[300];
  float y;
  int i;
  // THE PROVENANCE AND THE LANGUAGE go in the header. An English quote under a Portuguese app
  // with no warning looks like a translation defect; and Wikiquote is transcribed by
  // people, so "may be trimmed" is not modesty, it is the state of the source.
  if (paginaWq[0])
    snprintf(fonte, sizeof fonte,
             i18n("Wikiquote (%s) · “%s” — transcritas por colaboradores, podem estar aparadas"),
             emPortugues ? "pt" : "en", paginaWq);
  else
    snprintf(fonte, sizeof fonte, "%s", i18n("Wikiquote"));
  y = r.y + cabecalho(r, "Frases", fonte);

  if (nFrases == 0) {
    // TWO DIFFERENT STATES, said differently. "There is no Wikiquote page" is
    // a fact about the source; "loading" is a state of ours.
    //
    // The empty state is the COMMON one for series (see the coverage measured in
    // seriefrases.h), so it must not look like a failure: it breaks into two
    // lines instead of ending in ellipses.
    //
    // IT STARTS FLUSH WITH THE MARGIN (r.x), and not in the speech column. Before, it came
    // with the SF_VAO gutter "so it falls in the same column the speeches would fall in", and the
    // capture of the empty state disproved the argument: there is NO speech on
    // screen to line up with it, and what is left is a line indented 56 px under
    // a header flush with the margin, next to a sheet panel whose empty phrase
    // is flush with the margin. The indent only read as misalignment. The quote-mark column
    // exists to make room for the quote mark; without a quote mark, it has no reason to exist.
    const char *s = seriefrases_carregando()
                      ? "Carregando…"
                      : "Este título não tem página de frases no Wikiquote";
    return y - r.y + sfBloco(TXT_BODY, s, 150, 153, 162,
                             r.x, y, r.w, 34.0f, 2, 1);
  }

  for (i = 0; i < nFrases; i++) {
    int sel = (i == selecionado);
    // Almost white text out of focus, almost black inside it. The attribution
    // is one step fainter on both sides: it is a credit, not speech.
    //
    // THE GREY OF THE ATTRIBUTION OVER THE FOCUS IS 62, and not 86. Since the surface became ajustes_acento(), it can be the violet #ab47bc, which is the
    // darkest in the theme table (6.6:1 against the background, says ajustes.c): an
    // 86 on top of it nearly blends with the surface itself. 62 is the same value
    // Agenda uses on the secondary line of the focused row (AG_TEXTO_ESCURO is
    // 20, its secondary is 62); it holds up on the darkest theme and stays one light step below the 18 of the speech.
    int cr = sel ? ajustes_tinta_foco() : 232, cg = sel ? ajustes_tinta_foco() : 234, cb = sel ? ajustes_tinta_foco() : 240;
    int ar = sel ? ajustes_tinta_foco2() : 150, ag = sel ? ajustes_tinta_foco2() : 153, ab = sel ? ajustes_tinta_foco2() : 162;
    float largTexto = r.w - SF_VAO - 24.0f;
    float alturaTexto, conteudoH;
    float xTexto = r.x + SF_VAO;
    TxtLinha atrib = { 0, 0, 0 };
    char assinatura[SF_QUEM + 8];

    // MEASURE BEFORE PAINTING: the focus surface follows the text, and not the other way round ;
    // a one-line speech inside a three-line surface reads as a layout error. The measurement comes out of the
    // SAME sfBloco that draws.
    alturaTexto = sfBloco(TXT_CALLOUT, frases[i].texto, cr, cg, cb,
                          xTexto, y, largTexto, SF_LEAD, SF_LINHAS, 0);
    conteudoH = alturaTexto;
    // MISSING ATTRIBUTION LEAVES NO HOLE: half of the Wikiquote speeches do not
    // say who spoke (seriefrases_quem() returns ""), and here that reserves no
    // space and does not shift the next quote; the height is added only when it exists.
    if (frases[i].quem[0]) {
      snprintf(assinatura, sizeof assinatura, "— %s", frases[i].quem);
      atrib = txt_linha_corta(TXT_DET_META2, assinatura, ar, ag, ab, 255,
                              largTexto);
      conteudoH += SF_ATRIB + (float)atrib.h;
    }

    // FOCUS: a light surface FILLED with dark text, no outline, as a
    // STEP. It is the vocabulary decided on 16/09 and written in layout.h. It
    // advances SF_PAD_H to the left to swallow the quote-mark column: a surface that started
    // in the text column would leave the quote mark of the selected speech light on light, invisible.
    //
    // OUT OF FOCUS THERE IS NO SURFACE AT ALL. The 0.05 alpha of the previous version
    // was what made the six speeches read as six chat bubbles.
    //
    // THE COLOR OF THE SURFACE IS ajustes_acento(), and NOT a hard-coded white. It was hard-coded
    // at (0.94 0.94 0.96) and went unnoticed because the factory theme IS white; the defect would only
    // show on the TV of whoever changed the theme, where this would be the only focus surface in the whole app that ignores the choice. layout.h states the
    // rule in full in the comment on NV_COR_FOCO ("FOCO = fill in the HIGHLIGHT COLOR (ajustes_acento,
    // white by default) with dark text, WITHOUT a ring"), and streams.c, agendaui.c,
    // salvospainel.c and ajustes.c all call ajustes_acento here.
    if (sel) {
      GfxRect caixa;
      float ar_, ag_, ab_;
      ajustes_acento(&ar_, &ag_, &ab_);
      caixa.x = r.x - SF_PAD_H;
      caixa.y = y - SF_PAD_V;
      caixa.w = r.w + SF_PAD_H;
      caixa.h = conteudoH + SF_PAD_V * 2.0f;
      // The radius of gfx_cor is a FRACTION OF THE HEIGHT, not pixels: 14 px only become 14 px
      // after dividing by the live height of this quote, which changes with
      // the number of lines.
      gfx_cor(caixa, 14.0f / caixa.h, ar_, ag_, ab_, 1.0f);
    }

    { TxtLinha aspa = txt_linha(TXT_TITULO1, "\xe2\x80\x9c", cr, cg, cb, 255);
      // The quote mark moves down SF_ASPA_Y so that its drawing lines up with the FIRST LINE
      // of the speech: the glyph sits at the top of the 76 px font box, and the speech is
      // 28.
      txt_desenhar_alpha(aspa, r.x - 8.0f, y + SF_ASPA_Y, sel ? 0.20f : 0.24f); }

    sfBloco(TXT_CALLOUT, frases[i].texto, cr, cg, cb,
            xTexto, y, largTexto, SF_LEAD, SF_LINHAS, 1);
    if (atrib.h) txt_desenhar(atrib, xTexto, y + alturaTexto + SF_ATRIB);

    y += conteudoH + SF_PAD_V * 2.0f;
    // HAIRLINE in the middle of the gap, and never after the last one: a hairline under the last
    // item promises a line that does not exist.
    //
    // AND NEVER TOUCHING THE FOCUSED QUOTE, on BOTH sides. The first version
    // only had the end-of-list condition, and the capture showed the defect: the
    // hairline ABOVE vanished on its own; it is drawn in the previous pass of the loop and the
    // focus surface, drawn afterwards, passed over it; while the one BELOW stayed. The selected item
    // was born with a line on one side only, an asymmetry that reads as a drawing defect before it reads as focus.
    // It could have been solved by painting the surface before the hairline; it was
    // solved by REMOVING BOTH, which is what the drawing means: the light surface
    // already separates this quote from its neighbors, and a hairline touching it would be the same work done twice.
    if (i + 1 < nFrases && !sel && i + 1 != selecionado)
      sfFilete(r.x, y + SF_GAP * 0.5f, r.w);
    y += SF_GAP;
  }
  return y - r.y - SF_GAP;
}

// THE SHEET BESIDE IT HAS TO LOOK LIKE THE SAME SCREEN. It remains what it was ;
// a label-and-value table, and the owner said it is good; so what changes
// here is only what tied it to the old drawing of the quotes:
//
//   THE LABEL GOES UP TO TXT_DET_META2 (23). It was in TXT_CAPTION (22), below the
//     23 px floor that text.c registers as tvOS's minimum for TEXT; and
//     now it is the SAME style as the quote's attribution and the provenance line. Three things with the same
//     function (saying where it came from) at the same body: that is what makes the two panels read as one screen.
//   THE SAME HAIRLINE between fields, in the same grey and the same alpha.
//   THE SAME VERTICAL RHYTHM as the quotes panel.
//
// The label column shrank from 220 to 196: in the narrow right panel (592 px on the capture) every pixel
// taken from the label goes into the list of awards, which is the value that breaks lines most.
float seriefrases_desenhar_fatos(GfxRect r) {
  float y = r.y + cabecalho(r, "Ficha de produção",
                            i18n("Campos do Wikidata — não é curiosidade escrita por nós"));
  int i;
  if (nFatos == 0) {
    const char *s = seriefrases_carregando()
                      ? "Carregando…"
                      : "O Wikidata não tem estes campos para este título";
    return y - r.y + sfBloco(TXT_BODY, s, 150, 153, 162, r.x, y, r.w, 34.0f, 2, 1);
  }
  for (i = 0; i < nFatos; i++) {
    TxtLinha rot = txt_linha_corta(TXT_DET_META2, fatos[i].rotulo,
                                   150, 153, 162, 255, 188.0f);
    float xv = r.x + 196.0f;
    float h;
    txt_desenhar(rot, r.x, y + 2.0f);
    // THE VALUE BREAKS INTO LINES: the list of awards and of locations easily runs
    // to more than one line. Now with ellipses when it overflows four; before, the
    // txt_bloco cut mid-word and the last award ended in the middle.
    h = sfBloco(TXT_BODY, fatos[i].valor, 226, 228, 236, xv, y,
                r.w - 196.0f, 34.0f, 4, 1);
    y += (h > (float)rot.h ? h : (float)rot.h) + SF_GAP * 0.5f;
    if (i + 1 < nFatos) sfFilete(r.x, y, r.w);
    y += SF_GAP * 0.5f;
  }
  return y - r.y - SF_GAP * 0.5f;
}
