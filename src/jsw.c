#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void por(Jsw *w, const char *s, size_t n) {
  if (w->erro || !s) return;
  if (w->n + n + 1 > w->cap) {
    size_t nova = w->cap ? w->cap * 2 : 256;
    char *q;
    while (nova < w->n + n + 1) nova *= 2;
    q = (char *)realloc(w->p, nova);
    if (!q) { w->erro = 1; return; }
    w->p = q;
    w->cap = nova;
  }
  memcpy(w->p + w->n, s, n);
  w->n += n;
  w->p[w->n] = 0;
}

static void porc(Jsw *w, char c) { por(w, &c, 1); }

// Called BEFORE every value: writes the comma that separates it from the previous one.
// It is the only comma in the file, which is why it never stays at the end of a list.
static void separar(Jsw *w) {
  if (w->erro) return;
  if (w->prof > 0 && w->prof <= JSW_PROF) {
    if (w->primeiro[w->prof - 1]) w->primeiro[w->prof - 1] = 0;
    else porc(w, ',');
  }
}

static void entrar(Jsw *w, char abre) {
  separar(w);
  porc(w, abre);
  if (w->prof >= JSW_PROF) { w->erro = 1; return; }
  w->primeiro[w->prof] = 1;
  w->prof++;
}

static void sairNivel(Jsw *w, char fecha) {
  if (w->prof > 0) w->prof--;
  porc(w, fecha);
}

void jsw_iniciar(Jsw *w) {
  memset(w, 0, sizeof *w);
}

void jsw_livre(Jsw *w) {
  free(w->p);
  memset(w, 0, sizeof *w);
}

const char *jsw_texto_final(const Jsw *w) {
  return (w->erro || !w->p) ? NULL : w->p;
}

void jsw_obj_ini(Jsw *w) { entrar(w, '{'); }
void jsw_obj_fim(Jsw *w) { sairNivel(w, '}'); }
void jsw_arr_ini(Jsw *w) { entrar(w, '['); }
void jsw_arr_fim(Jsw *w) { sairNivel(w, ']'); }

// The string itself, WITHOUT going through the separator. It exists because of a real
// defect: jsw_chave separated and then called jsw_str, which separated again, and since
// the first separation had already consumed the "first of the level" mark, the second one
// wrote a comma. The body came out as {,"a":1} and the server answered
// "Empty or invalid json", without saying where.
static void escreverStr(Jsw *w, const char *s) {
  const unsigned char *p;
  porc(w, '"');
  for (p = (const unsigned char *)s; *p; p++) {
    switch (*p) {
      case '"':  por(w, "\\\"", 2); break;
      case '\\': por(w, "\\\\", 2); break;
      case '\n': por(w, "\\n", 2);  break;
      case '\r': por(w, "\\r", 2);  break;
      case '\t': por(w, "\\t", 2);  break;
      default:
        // A control character below 0x20 MUST become \u00XX; left as it is, it makes the document
        // invalid and the server refuses the whole body. Above 0x7F the byte passes raw: the
        // content here is UTF-8, which is what JSON expects, and escaping byte by byte would break
        // the accents.
        if (*p < 0x20) {
          char u[7];
          snprintf(u, sizeof u, "\\u%04x", (unsigned)*p);
          por(w, u, 6);
        } else {
          porc(w, (char)*p);
        }
    }
  }
  porc(w, '"');
}

void jsw_str(Jsw *w, const char *s) {
  if (!s) { jsw_nulo(w); return; }
  separar(w);
  escreverStr(w, s);
}

// The key takes the level's comma; the value that comes after it takes no other, which is
// why the "first" mark is reset right after.
void jsw_chave(Jsw *w, const char *nome) {
  separar(w);
  escreverStr(w, nome ? nome : "");
  porc(w, ':');
  if (w->prof > 0 && w->prof <= JSW_PROF) w->primeiro[w->prof - 1] = 1;
}

void jsw_num(Jsw *w, double v) {
  char b[40];
  separar(w);
  // %.17g reproduces the double exactly; a plain %g rounds, and a sync progress that comes
  // back differs from what was sent.
  snprintf(b, sizeof b, "%.17g", v);
  por(w, b, strlen(b));
}

void jsw_int(Jsw *w, long long v) {
  char b[32];
  separar(w);
  snprintf(b, sizeof b, "%lld", v);
  por(w, b, strlen(b));
}

void jsw_bool(Jsw *w, int v) {
  separar(w);
  if (v) por(w, "true", 4); else por(w, "false", 5);
}

void jsw_nulo(Jsw *w) {
  separar(w);
  por(w, "null", 4);
}

void jsw_bruto(Jsw *w, const char *json) {
  if (!json || !*json) { jsw_nulo(w); return; }
  separar(w);
  por(w, json, strlen(json));
}

void jsw_cs(Jsw *w, const char *chave, const char *valor) {
  jsw_chave(w, chave);
  jsw_str(w, valor);
}

void jsw_ci(Jsw *w, const char *chave, long long valor) {
  jsw_chave(w, chave);
  jsw_int(w, valor);
}

void jsw_cb(Jsw *w, const char *chave, int valor) {
  jsw_chave(w, chave);
  jsw_bool(w, valor);
}
