// JSON writing. js.c reads; this writes.
//
// It was born with the sync: every Supabase push sends an array of objects, and building
// that with snprintf, as the app did until now, means getting the escaping wrong the first
// time a title has a quote or a backslash, and the server then rejects the whole body, not
// just the bad line. A 100-line writer costs less than debugging a push that fails only
// for some users.
//
// The comma is automatic: whoever writes only says "open object, key, value". The classic
// error of hand-built JSON is the extra comma on the last element, and it disappears when
// nobody writes a comma.
#ifndef NV_JSW_H
#define NV_JSW_H
#include <stddef.h>

#define JSW_PROF 16   // profundidade maxima de aninhamento

typedef struct {
  char  *p;
  size_t n, cap;
  int    erro;                 // 1 after any failure; the rest becomes a no-op
  int    prof;
  char   primeiro[JSW_PROF];   // 1 while the current level has no element
} Jsw;

void jsw_iniciar(Jsw *w);
void jsw_livre(Jsw *w);

// Ready text (0 on failure). The buffer still belongs to the writer: copy it or use it
// before jsw_livre.
const char *jsw_texto_final(const Jsw *w);

void jsw_obj_ini(Jsw *w);
void jsw_obj_fim(Jsw *w);
void jsw_arr_ini(Jsw *w);
void jsw_arr_fim(Jsw *w);

// Chave dentro de um objeto. O proximo jsw_* escreve o valor dela.
void jsw_chave(Jsw *w, const char *nome);

void jsw_str(Jsw *w, const char *s);     // string com escape; NULL vira null
void jsw_num(Jsw *w, double v);
void jsw_int(Jsw *w, long long v);
void jsw_bool(Jsw *w, int v);
void jsw_nulo(Jsw *w);

// A JSON value ALREADY READY (an object coming from the server, for example). It exists for
// the credentials' credential_json, which the app passes on without interpreting it.
void jsw_bruto(Jsw *w, const char *json);

// Key/value pair shortcuts, which is what almost every caller wants.
void jsw_cs(Jsw *w, const char *chave, const char *valor);
void jsw_ci(Jsw *w, const char *chave, long long valor);
void jsw_cb(Jsw *w, const char *chave, int valor);

#endif
