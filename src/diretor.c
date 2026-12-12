#include "diretor.h"
#include "idioma.h"
#include "descoberta.h"
#include "rede.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <time.h>
#include <ctype.h>

#define DIR_MAX 16
typedef struct {
  char nome[96];
  int estado;               // 0 vazio, 1 em voo, 2 pronto, 3 falhou
  unsigned tentativas;
  uint64_t retryEm;
  long tmdb;
  char foto[200], hero[200], bio[1400], meta[220], conhecido[240];
} Ficha;
static Ficha fichas[DIR_MAX];
static int nFichas;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

static uint64_t agoraMs(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
  return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static uint64_t atrasoRetry(unsigned tentativas) {
  static const uint64_t espera[] = { 1500, 5000, 30000, 300000 };
  unsigned i = tentativas ? tentativas - 1 : 0;
  if (i >= sizeof espera / sizeof espera[0]) i = sizeof espera / sizeof espera[0] - 1;
  return espera[i];
}

static int mesmoNome(const char *a, const char *b) {
  while (a && *a == ' ') a++;
  while (b && *b == ' ') b++;
  if (!a || !b) return 0;
  while (*a && *b) {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    a++; b++;
  }
  while (*a == ' ') a++;
  while (*b == ' ') b++;
  return *a == 0 && *b == 0;
}

static int eDirecao(const char *departamento) {
  return departamento && (!strcasecmp(departamento, "Directing") ||
          !strcasecmp(departamento, "Director") ||
          !strcasecmp(departamento, "Direção") ||
          !strcasecmp(departamento, "Direccíon"));
}

static void falhou(Ficha *f) {
  pthread_mutex_lock(&trava);
  f->estado = 3;
  f->retryEm = agoraMs() + atrasoRetry(f->tentativas);
  pthread_mutex_unlock(&trava);
}

static Ficha *achar(const char *nome) {
  for (int i = 0; i < nFichas; i++)
    if (!strcasecmp(fichas[i].nome, nome)) return &fichas[i];
  return NULL;
}

static void codificar(const char *s, char *dst, size_t cap) {
  size_t z = 0;
  for (const unsigned char *c = (const unsigned char *)s; *c && z + 4 < cap; c++) {
    if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9'))
      dst[z++] = *c;
    else if (*c == ' ') dst[z++] = '+';
    else { snprintf(dst + z, 4, "%%%02X", *c); z += 3; }
  }
  dst[z] = 0;
}

static void *buscar(void *arg) {
  Ficha *f = arg;
  const char *chave = desc_chave_tmdb();
  char url[700], enc[300], *corpo;
  long id = 0;
  char foto[200] = "", hero[200] = "", conhecido[240] = "", bio[1400] = "", nasc[16] = "", lugar[120] = "";
  if (!chave || !chave[0]) goto falha;
  codificar(f->nome, enc, sizeof enc);
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/search/person?api_key=%s"
           "&language=%s&query=%s", chave, desc_tmdb_idioma(), enc);
  corpo = rede_baixar(url, 15);
  if (!corpo) goto falha;
  { const char *r = js_array(corpo, NULL, "results");
    while (r && !id) {
      const char *fr = js_fim(r);
      char cam[128] = "", pessoa[96] = "", departamento[64] = "";
      js_texto(r, fr, "name", pessoa, sizeof pessoa);
      js_texto(r, fr, "known_for_department", departamento, sizeof departamento);
      // The result must match the requested name. If TMDB states a different
      // area, we reject the namesake instead of stealing the portrait of an
      // actor with the same name. An empty department will still be confirmed by the
      // person's endpoint.
      if (mesmoNome(pessoa, f->nome) &&
          (!departamento[0] || eDirecao(departamento))) {
        id = (long)js_num(r, fr, "id", 0.0);
        if (js_texto(r, fr, "profile_path", cam, sizeof cam) && cam[0] == '/')
          // w500 and not original, and the previous reason was WRONG.
          //
          // The comment that was here said that "the cache limits the decode to the real drawing
          // size, so it does not weigh the whole screen". The cache limits the FINAL TEXTURE
          // (NV_TEX_LARG_MAX 640, or 1920 for the hero); the DECODE always happens at full
          // size, and only afterwards is the image reduced. An `original` portrait from TMDB is
          // about 2000x3000, which is 24 MB in ABGR8888 in a single allocation.
          //
          // MEASURED ON THE TV: with the heap FIXED at 256 MiB (the device accepts reserving but
          // refuses to grow), after ~90 s of browsing the app aborted asking for 31.5 MiB
          // contiguous, exactly one such image. malloc reported 100 MiB and there were 59.5 MiB
          // free in the heap, that is, space was left but not CONTIGUOUS.
          //
          // Asking for less fixes it at the source: it costs no network, no decode, and does not
          // depend on the heap having one whole large block.
          snprintf(foto, sizeof foto, "https://image.tmdb.org/t/p/w500%s", cam);
          { const char *k = js_array(r, fr, "known_for"); size_t z = 0; int n = 0;
          while (k && n < 4) {
            const char *fk = js_fim(k); char t[96] = "";
            if (!js_texto(k, fk, "title", t, sizeof t)) js_texto(k, fk, "name", t, sizeof t);
            if (!hero[0]) {
              char camHero[128] = "";
              if (js_texto(k, fk, "backdrop_path", camHero, sizeof camHero) && camHero[0] == '/')
                // w1280 and not original: the hero's cap is 1920
                // (NV_TEX_HERO_LARG_MAX) and a TMDB `original` backdrop is
                // 3840x2160, which decodes to 33 MB. w1280 costs 3.7 MB, nine
                // times less, for a difference that the sofa distance does not
                // pay for. See the note above on decode x final texture.
                snprintf(hero, sizeof hero, "https://image.tmdb.org/t/p/w1280%s", camHero);
            }
            if (t[0]) {
              if (z && z + 5 < sizeof conhecido) { memcpy(conhecido + z, " \xc2\xb7 ", 4); z += 4; }
              size_t l = strlen(t); if (z + l + 1 >= sizeof conhecido) break;
              memcpy(conhecido + z, t, l); z += l; conhecido[z] = 0; n++;
            }
            k = js_prox(fk);
          } }
      }
      r = js_prox(fr);
    }
  }
  free(corpo);
  if (!id) goto falha;
  for (int tent = 0; tent < 2 && !bio[0]; tent++) {
    snprintf(url, sizeof url, "https://api.themoviedb.org/3/person/%ld?api_key=%s&language=%s",
             id, chave, tent ? "en-US" : desc_tmdb_idioma());
    corpo = rede_baixar(url, 15);
    if (!corpo) continue;
    { char departamento[64] = "";
      js_texto(corpo, NULL, "known_for_department", departamento, sizeof departamento);
      if (departamento[0] && !eDirecao(departamento)) { free(corpo); goto falha; }
    }
    js_texto(corpo, NULL, "biography", bio, sizeof bio);
    if (!tent) {
      js_texto(corpo, NULL, "birthday", nasc, sizeof nasc);
      js_texto(corpo, NULL, "place_of_birth", lugar, sizeof lugar);
    }
    free(corpo);
  }
  // Quebras de paragrafo viram espaco: no hero cabem tres linhas.
  for (char *p = bio; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
  pthread_mutex_lock(&trava);
  f->tmdb = id;
  snprintf(f->foto, sizeof f->foto, "%s", foto);
  snprintf(f->hero, sizeof f->hero, "%s", hero);
  snprintf(f->bio, sizeof f->bio, "%s", bio);
  snprintf(f->conhecido, sizeof f->conhecido, "%s", conhecido);
  { char data[64] = ""; size_t z;
    if (nasc[0]) desc_data_extenso(nasc, data, sizeof data);
    snprintf(f->meta, sizeof f->meta, "Diretor");
    z = strlen(f->meta);
    if (data[0]) z += snprintf(f->meta + z, sizeof f->meta - z, i18n(" · Nascido em %s"), data);
    if (lugar[0] && z < sizeof f->meta) snprintf(f->meta + z, sizeof f->meta - z, " \xc2\xb7 %s", lugar);
  }
  f->estado = 2;
  f->tentativas = 0;
  f->retryEm = 0;
  pthread_mutex_unlock(&trava);
  printf("[diretor] %s: tmdb=%ld bio=%d conhecido='%s'\n", f->nome, id, (int)strlen(bio), conhecido);
  fflush(stdout);
  return NULL;
falha:
  // Does not publish a partial photo before the identity is confirmed. The next
  // call may try again with backoff, without blocking the drawing thread.
  falhou(f);
  return NULL;
}

void diretor_pedir(const char *nome) {
  if (!nome || !nome[0]) return;
  uint64_t agora = agoraMs();
  pthread_mutex_lock(&trava);
  Ficha *f = achar(nome);
  if (!f) {
    if (nFichas >= DIR_MAX) { pthread_mutex_unlock(&trava); return; }
    f = &fichas[nFichas++]; memset(f, 0, sizeof *f);
    snprintf(f->nome, sizeof f->nome, "%s", nome);
  }
  if (f->estado == 1 || f->estado == 2 ||
      (f->estado == 3 && agora < f->retryEm)) {
    pthread_mutex_unlock(&trava); return;
  }
  f->estado = 1;
  f->tentativas++;
  pthread_mutex_unlock(&trava);
  pthread_t t; pthread_attr_t at;
  pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
  if (pthread_create(&t, &at, buscar, f) != 0) {
    // Even a local failure to create the thread must go into the same backoff
    // as the network failures; otherwise every frame would try to create another one.
    falhou(f);
  }
  pthread_attr_destroy(&at);
}

static int fichaPronta(const char *nome) {
  int pronta = 0;
  pthread_mutex_lock(&trava);
  { const Ficha *f = nome ? achar(nome) : NULL;
    pronta = f && f->estado == 2; }
  pthread_mutex_unlock(&trava);
  return pronta;
}
int diretor_pronto(const char *nome) { return fichaPronta(nome); }
const char *diretor_foto(const char *nome) {
  static char fotoRetorno[200];
  pthread_mutex_lock(&trava);
  const Ficha *f = nome ? achar(nome) : NULL;
  // The image is only published together with the confirmed identity; a partial
  // response can never dress the detail with the photo of a namesake.
  if (f && f->foto[0] && f->estado == 2)
    snprintf(fotoRetorno, sizeof fotoRetorno, "%s", f->foto);
  else
    fotoRetorno[0] = 0;
  pthread_mutex_unlock(&trava);
  return fotoRetorno;
}
const char *diretor_hero(const char *nome) {
  static char heroRetorno[200];
  pthread_mutex_lock(&trava);
  { const Ficha *f = nome ? achar(nome) : NULL;
    if (f && f->hero[0] && f->estado == 2)
      snprintf(heroRetorno, sizeof heroRetorno, "%s", f->hero);
    else
      heroRetorno[0] = 0;
  }
  pthread_mutex_unlock(&trava);
  return heroRetorno;
}
const char *diretor_bio(const char *nome) {
  static char valor[1400]; valor[0] = 0;
  pthread_mutex_lock(&trava);
  { const Ficha *f = nome ? achar(nome) : NULL;
    if (f && f->estado == 2) snprintf(valor, sizeof valor, "%s", f->bio); }
  pthread_mutex_unlock(&trava); return valor;
}
const char *diretor_meta(const char *nome) {
  static char valor[220]; valor[0] = 0;
  pthread_mutex_lock(&trava);
  { const Ficha *f = nome ? achar(nome) : NULL;
    if (f && f->estado == 2) snprintf(valor, sizeof valor, "%s", f->meta); }
  pthread_mutex_unlock(&trava); return valor;
}
const char *diretor_conhecido(const char *nome) {
  static char valor[240]; valor[0] = 0;
  pthread_mutex_lock(&trava);
  { const Ficha *f = nome ? achar(nome) : NULL;
    if (f && f->estado == 2) snprintf(valor, sizeof valor, "%s", f->conhecido); }
  pthread_mutex_unlock(&trava); return valor;
}
