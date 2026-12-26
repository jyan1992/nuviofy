// The order of automatic audio: see audioescolha.h. Pure code plus a memory of the session;
// the disk is audiomemoria.c, hooked up by app.c (audioesc_definir_memoria). No network, no screen.
#include "audioescolha.h"
#include "audioinfo.h"
#include "linguas.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static char chaveAtual[96];
static AudioLembrada lembrada;
static int temLembrada;
static char fonteBinge[sizeof lembrada.binge];
static const AudioLembrada *(*memLer)(const char *);
static void (*memGravar)(const char *, const AudioLembrada *);

void audioesc_fonte_binge(const char *binge) {
  snprintf(fonteBinge, sizeof fonteBinge, "%s", binge ? binge : "");
}
void audioesc_definir_memoria(const AudioLembrada *(*ler)(const char *),
                              void (*gravar)(const char *, const AudioLembrada *)) {
  memLer = ler; memGravar = gravar;
}
static const char *bingeAtual(void) { return fonteBinge; }

const char *audioesc_origem_nome(int o) {
  switch (o) {
    case AUDIOESC_LEMBRADA: return "picked by hand for this title";
    case AUDIOESC_PREF1:    return "preferred language";
    case AUDIOESC_PREF2:    return "second language";
    case AUDIOESC_ORIGINAL: return "original language";
    case AUDIOESC_INGLES:   return "English, original not in the file";
    default:                return "no rule";
  }
}

int audioesc_dts_truehd(const char *codec, const char *rotulo) {
  char s[128];
  size_t i;
  snprintf(s, sizeof s, " %s %s ", codec ? codec : "", rotulo ? rotulo : "");
  for (i = 0; s[i]; i++) s[i] = (char)tolower((unsigned char)s[i]);
  return strstr(s, "dts") || strstr(s, " dca") || strstr(s, "truehd") || strstr(s, "true-hd") ||
         strstr(s, "a_mlp") || strstr(s, " mlp");
}

int audioesc_eh_comentario(const char *texto) {
  static const char *const CHAVES[] = { "comment", "kommentar" };
  size_t k;
  const char *t;
  if (!texto) return 0;
  for (t = texto; *t; t++)
    for (k = 0; k < sizeof CHAVES / sizeof *CHAVES; k++)
      if (!strncasecmp(t, CHAVES[k], strlen(CHAVES[k]))) return 1;
  return 0;
}

void audioesc_titulo(const char *chave) {
  const char *c = chave ? chave : "";
  if (!strcmp(c, chaveAtual)) return;
  if (temLembrada) {
    printf("[audio] outro titulo: a faixa escolhida a mao no anterior nao vale aqui\n");
    fflush(stdout);
  }
  snprintf(chaveAtual, sizeof chaveAtual, "%s", c);
  temLembrada = 0;
  memset(&lembrada, 0, sizeof lembrada);
  // THIS TITLE'S STORED CHOICE (the anime opened tomorrow, after closing the app or going
  // through another title): the same order, first step.
  if (c[0] && memLer) {
    const AudioLembrada *m = memLer(c);
    if (m) {
      lembrada = *m;
      temLembrada = 1;
      printf("[audio] escolha a mao gravada deste titulo: %s (%s)%s\n",
             lembrada.idioma[0] ? lembrada.idioma : "?", lembrada.rotulo,
             lembrada.binge[0] ? ", com bingeGroup" : "");
      fflush(stdout);
    }
  }
}

void audioesc_soltar(void) {
  chaveAtual[0] = 0;
  temLembrada = 0;
  memset(&lembrada, 0, sizeof lembrada);
}

void audioesc_lembrar_faixa(const char *idioma, const char *codec, const char *rotulo, int canais,
                            int numero) {
  memset(&lembrada, 0, sizeof lembrada);
  snprintf(lembrada.idioma, sizeof lembrada.idioma, "%s", idioma ? idioma : "");
  snprintf(lembrada.codec, sizeof lembrada.codec, "%s", codec ? codec : "");
  snprintf(lembrada.rotulo, sizeof lembrada.rotulo, "%s", rotulo ? rotulo : "");
  lembrada.canais = canais;
  lembrada.numero = numero;
  // Without a known number there is no exact track: the bingeGroup would not serve.
  if (numero >= 0) snprintf(lembrada.binge, sizeof lembrada.binge, "%s", bingeAtual());
  temLembrada = 1;
  printf("[audio] escolha a mao lembrada neste titulo: %s (%s)\n",
         lembrada.idioma[0] ? lembrada.idioma : "?", lembrada.rotulo);
  fflush(stdout);
  if (chaveAtual[0] && memGravar) memGravar(chaveAtual, &lembrada);
}
void audioesc_lembrar(const char *idioma, const char *codec, const char *rotulo, int canais) {
  audioesc_lembrar_faixa(idioma, codec, rotulo, canais, -1);
}
int audioesc_tem_lembrada(void) { return temLembrada; }
const AudioLembrada *audioesc_lembrada(void) { return temLembrada ? &lembrada : NULL; }

static int mesmoCodec(const char *a, const char *b) {
  const char *x = audioinfo_codec(a ? a : ""), *y = audioinfo_codec(b ? b : "");
  return x[0] && y[0] && !strcmp(x, y);
}

// Quanto a candidata parece a lembrada: 0 nao e ela.
static int parecenca(const AudioCand *c, const AudioLembrada *m) {
  int p = 0, rot = c->rotulo && m->rotulo[0] && !strcmp(c->rotulo, m->rotulo);
  int cod = mesmoCodec(c->codec, m->codec), ch = c->canais > 0 && c->canais == m->canais;
  if (m->idioma[0]) {
    if (!c->idioma || !c->idioma[0]) return rot ? 4 : 0;
    if (!ling_casa(c->idioma, m->idioma) || !ling_casa(m->idioma, c->idioma)) return 0;
    p = 1;
  } else if (!rot && !(cod && ch)) return 0;
  return p + (rot ? 4 : 0) + (cod ? 2 : 0) + (ch ? 1 : 0);
}

// In a language: the first one that is not DTS/TrueHD; otherwise the first DTS/TrueHD.
// Casa (17/12/2026): a commentary track is left out (a film with "English" and "English -
// Director's commentary" started on the commentary when it came first in the file), and inside each
// DTS class the track the file marks as default goes before the file's order. Tracks without a
// language ("und" arrives empty, see nativeFaixa) were already out: they never match a preference.
// Learned from Debrid Stream (studied with the author's permission), code our own.
static int ehComentario(const AudioCand *c) {
  return c->comentario || audioesc_eh_comentario(c->rotulo);
}
static int noIdioma(const AudioCand *c, int n, const char *pref) {
  int i, melhor = -1, nota = 0;
  for (i = 0; i < n; i++) {
    int p;
    if (!c[i].pode || !c[i].idioma || !c[i].idioma[0] || !ling_casa(c[i].idioma, pref)) continue;
    if (ehComentario(&c[i])) continue;
    p = (c[i].dts ? 1 : 3) + (c[i].predefinita ? 1 : 0);   // DTS/TrueHD class first, then default
    if (p > nota) { nota = p; melhor = i; }
  }
  return melhor;
}

// THE SAME RELEASE: the bingeGroup is the addon's statement that these episodes come from the
// same place, with the same track layout. There, the track with the same number is the one the
// person chose, even when two have the same language and label (dub and commentary, "Japanese
// 2.0" twice). The language still checks when both sides have a tag: a layout that changed in
// the middle of the season falls back to the resemblance, never to the wrong track.
static int faixaExata(const AudioCand *c, int n, const AudioLembrada *m, const char *binge) {
  int i;
  if (!m || m->numero < 0 || !m->binge[0] || !binge || strcmp(binge, m->binge)) return -1;
  for (i = 0; i < n; i++) {
    if (!c[i].pode || c[i].numero != m->numero) continue;
    if (m->idioma[0] && c[i].idioma && c[i].idioma[0] &&
        (!ling_casa(c[i].idioma, m->idioma) || !ling_casa(m->idioma, c[i].idioma))) return -1;
    return i;
  }
  return -1;
}

int audioesc_escolher_com(const AudioCand *c, int n, const AudioLembrada *m,
                          const char *pref1, const char *pref2, const char *original, int *origem) {
  return audioesc_escolher_binge(c, n, m, NULL, pref1, pref2, original, origem);
}

int audioesc_escolher_binge(const AudioCand *c, int n, const AudioLembrada *m, const char *binge,
                            const char *pref1, const char *pref2, const char *original, int *origem) {
  const char *prefs[3] = { pref1, pref2, original };
  static const int ORIG[3] = { AUDIOESC_PREF1, AUDIOESC_PREF2, AUDIOESC_ORIGINAL };
  int i, k, j;
  if (origem) *origem = AUDIOESC_NADA;
  if (!c || n < 1) return -1;
  if ((i = faixaExata(c, n, m, binge)) >= 0) {
    if (origem) *origem = AUDIOESC_LEMBRADA;
    return i;
  }
  if (m) {
    int melhor = -1, nota = 0;
    for (i = 0; i < n; i++) {
      int p = c[i].pode ? parecenca(&c[i], m) : 0;
      if (p > nota) { nota = p; melhor = i; }
    }
    if (melhor >= 0) { if (origem) *origem = AUDIOESC_LEMBRADA; return melhor; }
  }
  for (k = 0; k < 3; k++) {
    const char *p = prefs[k];
    int repetida = 0;
    if (!p || !p[0] || !strcmp(p, "none")) continue;
    for (j = 0; j < k; j++) if (prefs[j] && prefs[j][0] && ling_casa(p, prefs[j]) && ling_casa(prefs[j], p)) repetida = 1;
    if (repetida) continue;
    if ((i = noIdioma(c, n, p)) >= 0) { if (origem) *origem = ORIG[k]; return i; }
  }
  // Casa (2026-12-18): with the original KNOWN and not in the file (a Korean film with only a
  // Ukrainian and an English dub), English beats a language nobody asked for that only comes
  // first in the file. With the original unknown nothing is guessed: the player runs the order
  // again when the TMDB sheet lands (player.c, origTardiaVerificar).
  // Only for someone who asked for a language (not "none", "All" or "Original" alone).
  if (original && original[0] && strcmp(original, "none") && pref1 && pref1[0] && strcmp(pref1, "none") &&
      pref1[0] != '~' && pref1[0] != '*' && (i = noIdioma(c, n, "en")) >= 0) {
    if (origem) *origem = AUDIOESC_INGLES;
    return i;
  }
  return -1;
}

int audioesc_escolher(const AudioCand *c, int n, int *origem) {
  return audioesc_escolher_binge(c, n, temLembrada ? &lembrada : NULL, bingeAtual(), ling_audio(),
                                 ling_audio2(), ling_original(), origem);
}
