// Tolerant JSON reading, shared.
//
// It is not a full parser and does not intend to be: the formats here (Stremio, Cinemeta,
// Trakt) are known and shallow, and what matters is NEVER hanging on a missing field or an
// unexpected type. Each function returns what it found or nothing, and the caller decides.
// This logic was born duplicated in addons.c and video.c; it became a module when the third
// consumer appeared.
#ifndef NV_JS_H
#define NV_JS_H
#include <stddef.h>

// End of the object/array that starts at `p` (which points to '{' or '['), respecting quotes
// and escapes.
const char *js_fim(const char *p);

// Presence of the key in [ini,fim), including null or malformed values. It lets you tell a
// missing field from an invalid number without converting.
int js_tem(const char *ini, const char *fim, const char *chave);

// Text value of "chave" inside [ini,fim). 1 if found. \uXXXX escapes and surrogate pairs become
// UTF-8; truncated strings return 0. `fim` NULL means up to the NUL. The limit also applies to
// the value. A missing field, one of another type, or a truncated one keeps the previous value
// of dst.
int js_texto(const char *ini, const char *fim, const char *chave,
             char *dst, size_t tam);
// Same as js_texto, but keeps the line breaks (\n) of the value.
int js_texto_linhas(const char *ini, const char *fim, const char *chave,
                    char *dst, size_t tam);

// The same decoder for a JSON string already in hand: `p` points to the opening quote (an array
// element, with no key for js_texto to find).
int js_cadeia(const char *p, char *dst, size_t tam);
// Casa (2026-12-19): js_cadeia for a short array element (a genre): same decoder, but the scan is
// bounded to 1 KB instead of a strlen of the whole document, so a catalogue of hundreds of items
// does not walk its body once per genre. Writes "" when the element is not a string.
int js_cadeia_curta(const char *p, char *dst, size_t tam);

// Number of "chave". It requires the character after the key to be a digit or sign, which avoids
// matching an OBJECT with the same name: the real case is {"currentTime":{"currentTime":8580}},
// where the first occurrence is the object.
double js_num(const char *ini, const char *fim, const char *chave, double padrao);

// First element of the array named `chave`; NULL if there is none. Advance with js_prox.
const char *js_array(const char *ini, const char *fim, const char *chave);

// Next element of the array from the end of the previous one; NULL at the end.
const char *js_prox(const char *fimAnterior);

// Reject season-per-video numbering only with repeated episode 1 and year-only dates.
int js_videos_temporadas_falsas(const char *corpo);

// First element of an array that is the ROOT of the document. Every Supabase RPC answers
// `[{...},{...}]` with no key around it, and js_array, which searches by name, has nothing to
// search for there. Advance with js_prox.
const char *js_raiz_array(const char *corpo);

// Copies the value of `chave` as RAW JSON TEXT, with the braces and brackets. It exists for the
// `credential_json` of the credentials: the app passes that object on to the server without
// interpreting it, and rebuilding it field by field would lose everything this version of the
// app does not know. 1 if found and it fit. Failure keeps the previous value of dst.
int js_bruto(const char *ini, const char *fim, const char *chave,
             char *dst, size_t tam);

// ISO-8601 instant from inside a JSON, in ms since the epoch. 0 when it cannot be read. Accepts
// "2026-09-04T18:52:07.123456+00:00", the same with "Z", and "2026-09-04 18:52:07".
//
// UTC ONLY, on purpose: it is what Postgres and Trakt return, and the device may have the right
// clock and the wrong time zone. What matters is comparing instants with each other, not showing
// local time.
//
// Born private in syncprog.c (last_watched/updated_at). It became shared when the second consumer
// appeared: the `paused_at` of Trakt's /sync/playback, which is what orders the "Continue
// watching" row when the two sources talk about the same work. Two copies of a date parser
// diverge, and they diverge silently, because the symptom is a WRONG ORDER, not an error.
long long js_ms_iso(const char *s);

// Text value of a key at the ROOT of the document, ignoring the inner ones.
//
// WHY js_texto IS NOT ENOUGH. It scans the text and stops at the FIRST occurrence of the key,
// which is right for the shallow documents it was born for and wrong whenever the same key exists
// nested. Two real cases, both with a silent symptom:
//   - Stremio manifest: there is an "id" inside catalogs[] and behaviorHints. If the add-on author
//     puts "catalogs" before "id", the raw reading returns the id of a CATALOG as if it were the
//     add-on's, and from then on addons_base_por_id never finds the add-on.
//   - TMDB /tv response: "name" appears in created_by[], genres[], networks[], seasons[] and
//     production_companies[], and the first ones come BEFORE the root "name" in the order TMDB
//     emits. The raw reading would return a GENRE in place of the series title.
//
// It walks the depth-1 keys, which are the only ones outside any inner { } or [ ]. It is not a
// parser: it respects quotes and escapes and nothing more. 1 when found and it fit. A value that
// is not a string returns 0.
int js_texto_raiz(const char *corpo, const char *chave, char *dst, size_t tam);
// The same, for an object that is not the whole document: it reads the depth-1 keys of the first
// '{' in [ini,fim). It is the right reader for the "name" of a catalog inside catalogs[]:
// js_texto(p, f, "name") returns the first "name" it finds in the range, and if the object writes
// `extra` before `name` (Bingecat does), the first one is the name of an EXTRA. `fim` NULL means
// "up to the end of the string".
int js_texto_raiz_em(const char *ini, const char *fim, const char *chave,
                     char *dst, size_t tam);

#endif
