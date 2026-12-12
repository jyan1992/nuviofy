// Ver trailerbusca.h.
#include "trailerbusca.h"
#include "rede.h"
#include "js.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define TB_MAX 32
typedef struct { char chave[200]; char yt[16]; char titulo[120]; } TbEntrada;
static TbEntrada tab[TB_MAX];
static int nTab, prox;
static SDL_mutex *mtx;

// Created only once, even with two threads arriving together: the loser of the swap
// destroys its own.
static void trancar(void) {
  SDL_mutex *m = (SDL_mutex *)SDL_AtomicGetPtr((void **)&mtx);
  if (!m) {
    SDL_mutex *novo = SDL_CreateMutex();
    if (!SDL_AtomicCASPtr((void **)&mtx, NULL, novo)) SDL_DestroyMutex(novo);
    m = (SDL_mutex *)SDL_AtomicGetPtr((void **)&mtx);
  }
  SDL_LockMutex(m);
}
static void destrancar(void) { SDL_UnlockMutex(mtx); }

// ASCII lowercase, every other character that is not a letter or number becomes a
// space, with a space at both ends: " the diplomat stagione 4 trailer ufficiale ".
// UTF-8 bytes (accents) stay as they are: TMDB and YouTube write them the same way.
static int pontuacao(const char *s) {
  return (unsigned char)s[0] == 0xE2 && (unsigned char)s[1] == 0x80 &&
         (unsigned char)s[2] >= 0x90 && (unsigned char)s[2] <= 0x9F;
}
static void normalizar(const char *s, char *d, size_t cap) {
  size_t n = 0;
  int esp = 1;
  if (cap < 3) { if (cap) d[0] = 0; return; }
  d[n++] = ' ';
  for (; *s && n + 2 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    // Casa (2026-12-12): typographic dashes, apostrophes and quotes (U+2010..U+201F) are
    // separators too: TMDB writes "Rauls \xe2\x80\x93 Truffatori", YouTube a plain hyphen.
    if (pontuacao(s)) {
      if (!esp) { d[n++] = ' '; esp = 1; }
      s += 2;
      continue;
    }
    if (c >= 0x80 || isalnum(c)) { d[n++] = (char)(c < 0x80 ? tolower(c) : c); esp = 0; }
    else if (!esp) { d[n++] = ' '; esp = 1; }
  }
  if (!esp) d[n++] = ' ';
  d[n] = 0;
}

static int tem(const char *norm, const char *palavra) { return strstr(norm, palavra) != NULL; }

// Casa (2026-12-11): dubbed/subtitled hint, see trailerbusca_marca_norm in the header.
static int marcaDub(const char *nt) { return trailerbusca_marca_norm(nt); }

// Casa (2026-12-12): a spin-off or sequel with its own subtitle ("Pretty Little Liars:
// Original Sin"), or another title that merely contains the name ("All Is Lost" for Lost),
// is another work. `bruto` is the raw title. Before the name and right after it, up to the
// next separator, only trailer words, season marks and years may appear.
static int naLista(const char *const *l, const char *w) {
  char pal[64];
  snprintf(pal, sizeof pal, " %.60s ", w);
  for (; *l; l++) if (!strcmp(*l, pal)) return 1;
  return 0;
}
static int outraObra(const char *bruto, const char *nNome, int serie) {
  // These settle it: what comes after them is about the trailer, not the name.
  static const char *const FIRME[] = { " trailer ", " teaser ", " fragman ", " zwiastun ", " bande ",
    " annonce ", " ufficiale ", " official ", " oficial ", " officiel ", " officielle ",
    " offizieller ", " offizielle ", " officiele ", " officiell ", " offisiell ",
    " resmi ", " oficjalny ", " ita ", " italiano ", " italiana ", " doppiato ",
    " sub ", " hd ", " 4k ", " stagione ", " season ", " temporada ", " saison ", " staffel ",
    " tráiler ", " dublado ", " legendado ", " vostfr ", " vost ", " vf ", " latino ", " castellano ",
    " español ", " subtitulado ", " doblado ", " deutsch ", " german ", " français ", " dubbing ",
    " napisy ", " dublajlı ", NULL };
  // Harmless around the name, but a subtitle may still follow ("la nuova serie House of...").
  static const char *const LEVE[] = { " serie ", " series ", " tv ", " film ", " movie ", " netflix ",
    " prime ", " video ", " disney ", " plus ", " hbo ", " max ", " sky ", " original ", " apple ",
    " now ", " italia ", " nuova ", " nuovo ", " prima ", " seconda ", " terza ", " quarta ", " ultima ",
    " finale ", " final ", " cinema ", " marvel ", " studios ", " dc ", " warner ", " bros ",
    " universal ", " paramount ", " sony ", " pictures ", " guarda ", " ecco ", NULL };
  static const char *const NEUTRA[] = { " il ", " la ", " lo ", " di ", " del ", " della ", " dal ", " in ",
    " al ", " su ", " con ", " new ", " the ", " e ", " per ", NULL };   // decide nothing on their own
  char nt[200], seg[200], *p, *w, *ctx = NULL;
  const char *d;
  size_t ln = strlen(nNome);
  int neutras = 0, boas = 0;
  normalizar(bruto, nt, sizeof nt);
  if (ln < 3 || !(p = strstr(nt, nNome))) return 0;
  { size_t pn = (size_t)(p - nt);
    memcpy(seg, nt, pn); seg[pn] = 0;
    for (w = strtok_r(seg, " ", &ctx); w; w = strtok_r(NULL, " ", &ctx))
      if (!isdigit((unsigned char)w[0]) && w[1] && !naLista(FIRME, w) && !naLista(LEVE, w) && !naLista(NEUTRA, w)) return 1; }
  // Raw tail: skip as many alphanumeric runs as there are words up to the end of the name.
  { int pal = 0, dentro = 0; const char *q;
    for (q = nt; q < p + ln - 1; q++) if (*q == ' ' && q[1] && q[1] != ' ') pal++;
    for (d = bruto; *d; d++) {
      unsigned char c = (unsigned char)*d;
      int an = c >= 0x80 || isalnum(c);
      if (pontuacao(d)) {   // a separator for normalizar() too
        if (dentro && !pal) break;
        d += 2; dentro = 0; continue;
      }
      if (an && !dentro) { if (!pal) break; pal--; }
      if (!an && dentro && !pal) break;
      dentro = an;
    } }
  while (*d == ' ') d++;
  if (!strncmp(d, "\xe2\x80\x93", 3) || !strncmp(d, "\xe2\x80\x94", 3)) d += 3;
  else if (*d == ':' || *d == '(' || (*d == '-' && d[1] == ' ')) d++;
  // An accented first letter is a word too; symbols and emoji (0xE2.., 0xF0..) are not.
  else if (!isalnum((unsigned char)*d) &&
           !((unsigned char)*d >= 0xC3 && (unsigned char)*d < 0xF0 && (unsigned char)*d != 0xE2)) return 0;   // "| Trailer"
  { size_t n = strcspn(d, ":|()[]");
    const char *h = strstr(d, " - ");
    if (h && (size_t)(h - d) < n) n = (size_t)(h - d);
    if ((h = strstr(d, "\xe2\x80\x93")) != NULL && (size_t)(h - d) < n) n = (size_t)(h - d);
    if ((h = strstr(d, "\xe2\x80\x94")) != NULL && (size_t)(h - d) < n) n = (size_t)(h - d);
    if (n >= sizeof seg) n = sizeof seg - 1;
    memcpy(seg, d, n); seg[n] = 0; }
  normalizar(seg, nt, sizeof nt);
  for (w = strtok_r(nt, " ", &ctx); w; w = strtok_r(NULL, " ", &ctx)) {
    if (!w[1] && isalpha((unsigned char)w[0])) continue;   // the "s" of "Marvel's"
    int num = isdigit((unsigned char)w[0]) != 0, ano = num && strlen(w) == 4;
    if (naLista(FIRME, w) || (w[0] == 's' && isdigit((unsigned char)w[1]))) {
      if (neutras && !boas && !strcmp(w, "trailer")) return 1;   // "Suits LA Trailer"
      return 0;
    }
    // "Dune 2", "Dune Parte Due" are other films; for a series they are seasons or parts.
    if (ano || (serie && (num || !strcmp(w, "parte") || !strcmp(w, "part"))) || naLista(LEVE, w)) { boas++; continue; }
    if (naLista(NEUTRA, w)) { neutras++; continue; }
    return 1;
  }
  return neutras && !boas;   // "Suits LA"
}

// Casa (2026-12-12): a year in the title of a movie trailer, with more than one year of
// difference, is another film of the same name ("Il capo perfetto" 2021 for the 2026 one).
// Year 1900..2099 only between brackets; series carry the season's year, so they do not count.
static int outroAno(const char *bruto, int ano) {
  const char *p;
  if (ano < 1900) return 0;
  for (p = strchr(bruto, '('); p; p = strchr(p + 1, '(')) {
    int a = atoi(p + 1);
    if (a >= 1900 && a <= 2099) return abs(a - ano) > 1;
  }
  return 0;
}

// "2:15" / "1:02:03" -> seconds; -1 with no duration (live, premiere).
static int segundos(const char *s) {
  int total = 0, campo = 0, achou = 0;
  for (; *s; s++) {
    if (isdigit((unsigned char)*s)) { campo = campo * 10 + (*s - '0'); achou = 1; }
    else if (*s == ':') { total = (total + campo) * 60; campo = 0; }
    else break;
  }
  return achou ? total + campo : -1;
}

// Text of the first "run" after `chave` within [p, fim).
static int runTexto(const char *p, const char *fim, const char *chave, char *dst, size_t cap) {
  const char *k = strstr(p, chave);
  dst[0] = 0;
  if (!k || k >= fim) return 0;
  k = strstr(k, "\"text\":");
  if (!k || k >= fim) return 0;
  k += 7;
  while (*k == ' ') k++;
  return *k == '"' && js_cadeia(k, dst, cap);
}

static void jsonEscapar(const char *s, char *d, size_t cap) {
  size_t n = 0;
  for (; *s && n + 3 < cap; s++) {
    if (*s == '"' || *s == '\\') d[n++] = '\\';
    if ((unsigned char)*s < 0x20) continue;
    d[n++] = *s;
  }
  d[n] = 0;
}

/* hl/gl YouTube e suffisso della query a partire dal codice ISO (2 lettere). */
static void ytHlGl(const char *iso, const char **hl, const char **gl, const char **sufixo) {
  static const struct { const char *iso, *hl, *gl, *suf; } T[] = {
    { "it", "it", "IT", " trailer ufficiale italiano" },
    { "en", "en", "US", " official trailer" },
    { "pt", "pt", "BR", " trailer oficial" },
    { "es", "es", "ES", " trailer oficial" },
    { "fr", "fr", "FR", " bande-annonce officielle" },
    { "de", "de", "DE", " offizieller Trailer" },
    { "nl", "nl", "NL", " officiele trailer" },
    { "pl", "pl", "PL", " zwiastun oficjalny" },
    { "ro", "ro", "RO", " trailer oficial" },
    { "uk", "uk", "UA", " official trailer" },
    { "ru", "ru", "RU", " official trailer" },
    { "tr", "tr", "TR", " resmi fragman" },
    { "ja", "ja", "JP", " official trailer" },
    { "ko", "ko", "KR", " official trailer" },
    { "zh", "zh", "CN", " official trailer" },
    { "ar", "ar", "SA", " official trailer" },
    { "vi", "vi", "VN", " official trailer" },
    { "sv", "sv", "SE", " officiell trailer" },
    { "da", "da", "DK", " officiel trailer" },
    { "no", "no", "NO", " offisiell trailer" },
    { "cs", "cs", "CZ", " official trailer" },
    { "sk", "sk", "SK", " official trailer" },
    { "sl", "sl", "SI", " official trailer" },
    { "hu", "hu", "HU", " official trailer" },
    { "el", "el", "GR", " official trailer" },
    { "bg", "bg", "BG", " official trailer" },
    { "sr", "sr", "RS", " official trailer" },
    { "bs", "bs", "BA", " official trailer" },
    { "lt", "lt", "LT", " official trailer" },
    { "id", "id", "ID", " trailer resmi" },
    { 0, 0, 0, 0 }
  };
  int i;
  *hl = "en"; *gl = "US"; *sufixo = " official trailer";
  if (!iso || !iso[0]) return;
  if (!strncmp(iso, "pt", 2) && (iso[2] == '-' || iso[2] == '_') &&
      (iso[3] | 32) == 'p' && (iso[4] | 32) == 't') {
    *hl = "pt"; *gl = "PT"; *sufixo = " trailer oficial";
    return;
  }
  if (!strncmp(iso, "zh", 2) && (iso[2] == '-' || iso[2] == '_') &&
      (iso[3] | 32) == 't') {
    *hl = "zh-TW"; *gl = "TW"; *sufixo = " official trailer";
    return;
  }
  for (i = 0; T[i].iso; i++)
    if (!strncmp(iso, T[i].iso, 2)) {
      *hl = T[i].hl; *gl = T[i].gl; *sufixo = T[i].suf;
      return;
    }
}

static int buscar(const char *nome, const char *original, int serie, int ano, const char *iso,
                  char *yt, size_t capYt, char *titulo, size_t capTit) {
  static const char *const RUIM[] = {
    " clip ", " scena ", " recensione ", " review ", " reaction ", " analisi ",
    " spiegazione ", " spiegato ", " episodio ", " puntata ", " intervista ",
    " interview ", " behind ", " making ", " parodia ", " fan ", " concept ",
    " featurette ", " promo ", " podcast ", " shorts ",
    // Casa (05/12/2026): accessible cuts (audio description, sign language,
    // deaf subtitles) are not the regular trailer (glassio does the same).
    " audiodescrizione ", " audiodescritto ", " audio description ",
    " audiodescription ", " descrizione audio ", " non udenti ",
    " lingua dei segni ", " sign language ", " asl ", " bsl ", " sdh ",
    " hearing impaired ", " libras ", NULL };
  char q[200], corpoPost[800], nNome[200], nOrig[200];
  const char *cabs[] = {
    "Content-Type: application/json",
    "Origin: https://www.youtube.com",
    "User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36",
    "X-YouTube-Client-Name: 1",
    "X-YouTube-Client-Version: 2.20251120.01.00",
    NULL };
  char *resp;
  const char *p, *hl, *gl, *sufixo;
  int melhor = -1000, vistos = 0;
  if (!iso || !iso[0]) iso = "en";
  ytHlGl(iso, &hl, &gl, &sufixo);
  jsonEscapar(nome, q, sizeof q);
  snprintf(corpoPost, sizeof corpoPost,
           "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"2.20251120.01.00\","
           "\"hl\":\"%s\",\"gl\":\"%s\"}},\"query\":\"%s%s\","
           "\"params\":\"EgIQAQ%%3D%%3D\"}", hl, gl, q, sufixo);
  normalizar(nome, nNome, sizeof nNome);
  normalizar(original ? original : "", nOrig, sizeof nOrig);
  resp = rede_postar("https://www.youtube.com/youtubei/v1/search?prettyPrint=false", 12, cabs, corpoPost);
  if (!resp) { printf("[trailer] busca youtube '%s': sem resposta\n", nome); fflush(stdout); return -1; }
  yt[0] = 0;
  for (p = strstr(resp, "\"videoRenderer\":{"); p && vistos < 12; vistos++) {
    const char *prox2 = strstr(p + 17, "\"videoRenderer\":{");
    const char *fim = prox2 ? prox2 : p + strlen(p);
    char id[16] = "", tit[160] = "", canal[100] = "", dur[16] = "";
    char nt[200], nc[120];
    const char *k = strstr(p, "\"videoId\":\"");
    int pontos = 0, s, i, ruim = 0;
    if (k && k < fim && strlen(k + 11) >= 11 && k[22] == '"') { memcpy(id, k + 11, 11); id[11] = 0; }
    runTexto(p, fim, "\"title\":{\"runs\":", tit, sizeof tit);
    runTexto(p, fim, "\"ownerText\":{\"runs\":", canal, sizeof canal);
    k = strstr(p, "\"lengthText\":");
    if (k && k < fim && (k = strstr(k, "\"simpleText\":")) != NULL && k < fim) {
      k += 13; while (*k == ' ') k++;
      if (*k == '"') js_cadeia(k, dur, sizeof dur);
    }
    p = prox2;
    if (!id[0] || !tit[0]) continue;
    normalizar(tit, nt, sizeof nt);
    normalizar(canal, nc, sizeof nc);
    // The title of the work as whole words: "From" does not match "Fromage".
    if (!(nNome[1] && tem(nt, nNome)) && !(nOrig[1] && tem(nt, nOrig))) continue;
    // Casa (05/12/2026): Turkish and Polish channels title trailers "fragman"
    // and "zwiastun", never "trailer".
    if (!tem(nt, " trailer ") && !tem(nt, " teaser ") && !tem(nt, " fragman ") &&
        !tem(nt, " zwiastun ")) continue;
    for (i = 0; RUIM[i]; i++) if (tem(nt, RUIM[i])) ruim = 1;
    if (ruim) continue;
    if (!serie && outroAno(tit, ano)) continue;
    s = segundos(dur);
    if (s <= 0 || s > 300) continue;
    // Markers of the requested language (iso): with none, the result is discarded so as
    // not to surface a trailer in another language (e.g. official EN in an IT search).
    if (!strncmp(iso, "it", 2)) {
      if (tem(nc, " italia ") || tem(nc, " italy ")) pontos += 4;
      if (tem(nt, " ita ") || tem(nt, " italiano ") || tem(nt, " doppiato ")) pontos += 2;
      if (tem(nt, " ufficiale ")) pontos += 2;
      // Casa (2026-12-12): broadcasters title "Nuova serie | Trailer", with none of the above.
      if (tem(nt, " nuova serie ") || tem(nt, " stagione ") || tem(nt, " al cinema ") ||
          tem(nt, " prossimamente ")) pontos += 1;
    } else if (!strncmp(iso, "pt", 2)) {
      if (tem(nc, " brasil ") || tem(nc, " portugal ") || tem(nc, " brasileiro ")) pontos += 4;
      if (tem(nt, " oficial ") || tem(nt, " dublado ") || tem(nt, " legendado ")) pontos += 2;
    } else if (!strncmp(iso, "es", 2)) {
      if (tem(nc, " spain ") || tem(nc, " latino ")) pontos += 4;
      if (tem(nt, " oficial ") || tem(nt, " espanol ") || tem(nt, " latino ")) pontos += 2;
    } else if (!strncmp(iso, "fr", 2)) {
      if (tem(nc, " france ") || tem(nc, " francais ")) pontos += 4;
      if (tem(nt, " officielle ") || tem(nt, " officiel ") || tem(nt, " vostfr ") || tem(nt, " vf ")) pontos += 2;
    } else if (!strncmp(iso, "de", 2)) {
      if (tem(nc, " deutschland ") || tem(nc, " german ")) pontos += 4;
      if (tem(nt, " offizieller ") || tem(nt, " offizielle ") || tem(nt, " deutsch ")) pontos += 2;
    } else {
      // Casa (05/12/2026): other languages used to accept only "official", so a
      // localized title ("officiele trailer", "resmi fragman") scored zero and
      // was dropped. Every word of the localized query suffix now counts, and an
      // English "official" still passes with less weight.
      char ns[80], *w, *ctx = NULL;
      normalizar(sufixo, ns, sizeof ns);
      for (w = strtok_r(ns, " ", &ctx); w; w = strtok_r(NULL, " ", &ctx)) {
        char pal[40];
        if (!strcmp(w, "trailer") || !strcmp(w, "official")) continue;
        snprintf(pal, sizeof pal, " %s ", w);
        if (tem(nt, pal)) pontos += 2;
      }
      if (tem(nt, " official ") || tem(nt, " oficial ") || tem(nt, " officiel ")) pontos += 1;
    }
    if (!pontos) continue;
    if (tem(nt, " trailer ")) pontos += 3; else pontos += 1;
    // Casa (2026-12-11): a title that says dubbed beats the official channel's
    // plain "Trailer ufficiale" (often subtitled); one that says subtitled
    // stays only as a last resort.
    { int m = marcaDub(nt); if (m > 0) pontos += 7; else if (m < 0) pontos -= 8;
      // Casa (2026-12-12): "italiano"/"ITA" hints at the dub, more than "ufficiale" alone.
      else if (!strncmp(iso, "it", 2) && (tem(nt, " italiano ") || tem(nt, " ita "))) pontos += 5; }
    // Another work with this name inside: below everything else, never above a TMDB trailer.
    if (outraObra(tit, nNome[1] && tem(nt, nNome) ? nNome : nOrig, serie)) continue;
    if (pontos > melhor) {
      melhor = pontos;
      snprintf(yt, capYt, "%s", id);
      snprintf(titulo, capTit, "%s", tit);
    }
  }
  free(resp);
  printf("[trailer] busca youtube '%s': %s%s%s\n", nome, yt[0] ? yt : "nada",
         yt[0] ? " " : "", yt[0] ? titulo : "");
  fflush(stdout);
  return yt[0] != 0;
}

int trailerbusca_yt(const char *nome, const char *original, const char *iso,
                    int serie, int ano, char *yt, size_t capYt, char *titulo, size_t capTit) {
  char chave[200];
  int i, ok;
  if (yt && capYt) yt[0] = 0;
  if (titulo && capTit) titulo[0] = 0;
  if (!nome || !nome[0] || !yt || !titulo) return 0;
  if (!iso || !iso[0]) iso = "en";
  snprintf(chave, sizeof chave, "%d|%.8s|%d|%s", serie ? 1 : 0, iso, serie ? 0 : ano, nome);
  trancar();
  for (i = 0; i < nTab; i++)
    if (!strcmp(tab[i].chave, chave)) {
      snprintf(yt, capYt, "%s", tab[i].yt);
      snprintf(titulo, capTit, "%s", tab[i].titulo);
      destrancar();
      return yt[0] != 0;
    }
  destrancar();
  ok = buscar(nome, original, serie, ano, iso, yt, capYt, titulo, capTit);
  // No answer is not "not found": it is not stored, and the next opening tries again.
  if (ok < 0) { yt[0] = 0; titulo[0] = 0; return 0; }
  trancar();
  { TbEntrada *e;
    if (nTab < TB_MAX) e = &tab[nTab++];
    else { e = &tab[prox]; prox = (prox + 1) % TB_MAX; }
    snprintf(e->chave, sizeof e->chave, "%s", chave);
    snprintf(e->yt, sizeof e->yt, "%s", ok ? yt : "");
    snprintf(e->titulo, sizeof e->titulo, "%s", ok ? titulo : ""); }
  destrancar();
  return ok;
}
