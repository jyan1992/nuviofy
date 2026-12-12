// Audio track that the Dolby Vision path does not feed (A_TRUEHD, DTS-HD MA
// with no conversion, etc.): instead of handing the whole MKV to the TV's player (HDR10),
// it swaps it for a track of the SAME language that the path accepts. A DV remux usually
// carries TrueHD Atmos + an E-AC-3 (DD+ 7.1) of the same language; the E-AC-3 keeps the DV.
#ifndef NV_VIDEO_DVAUDIO_H
#define NV_VIDEO_DVAUDIO_H

#include <string.h>
#include <ctype.h>

// 0 = o caminho nao alimenta; 1..3 = alimenta (3 = E-AC-3, melhor).
static inline int nv_dvaudio_nota_codec(const char *c) {
  if (!strcmp(c, "A_EAC3")) return 3;
  if (!strcmp(c, "A_AC3")) return 2;
  if (!strncmp(c, "A_DTS", 5)) return 1;
  return 0;
}

static inline int nv_dvaudio_alimentavel(const char *c) { return nv_dvaudio_nota_codec(c) > 0; }

static inline int nv_dvaudio_tem_atmos(const char *nome) {
  size_t n = strlen(nome), i, k;
  static const char *chave[2] = {"atmos", "joc"};
  for (k = 0; k < 2; k++) {
    size_t m = strlen(chave[k]);
    for (i = 0; i + m <= n; i++) {
      size_t j;
      for (j = 0; j < m && tolower((unsigned char)nome[i + j]) == chave[k][j]; j++) {}
      if (j == m) return 1;
    }
  }
  return 0;
}

// Chooses the track that keeps the DV in place of `atual`. Returns the index or -1.
// codec[i] = Matroska CodecID; idioma[i] = language from the TV's list; rotulo[i] = name
// shown. `casa` compares two languages (ling_casa in the app). An empty language only matches
// an empty language. Order: E-AC-3 > AC-3 > DTS; on a tie, the one that cites Atmos/JOC;
// on a final tie, the first in the file.
static inline int nv_dvaudio_escolher(int n, int atual, const char (*codec)[16],
                                      const char (*idioma)[8], const char (*rotulo)[48],
                                      int (*casa)(const char *, const char *)) {
  int i, melhor = -1, notaMelhor = 0, atmosMelhor = 0;
  if (atual < 0 || atual >= n) return -1;
  for (i = 0; i < n; i++) {
    int nota = nv_dvaudio_nota_codec(codec[i]), atmos;
    if (i == atual || !nota) continue;
    if (!idioma[atual][0] ? idioma[i][0] != 0 : (!idioma[i][0] || !casa(idioma[i], idioma[atual]))) continue;
    atmos = nv_dvaudio_tem_atmos(rotulo[i]);
    if (nota > notaMelhor || (nota == notaMelhor && atmos && !atmosMelhor)) {
      melhor = i; notaMelhor = nota; atmosMelhor = atmos;
    }
  }
  return melhor;
}

// Locates the TV's CURRENT track in the MKV's list. The TV's index is not an index of the
// MKV: the TV may filter or reorder (C9: one track only; with the MKV [TrueHD eng,
// E-AC-3 eng, E-AC-3 por] and the TV exposing only the Portuguese one, the TV's index 0
// pointed at the English TrueHD, and the swap delivered English). Same criterion as the engine
// (dts_playback.c prepare()): lists of the same size count by order if the
// track at that index does not contradict the TV's; otherwise, only a UNIQUE match per language, codec family (`familia`: audioinfo_codec in the app, which reads
// both "A_EAC3" and the TV's "eac3") and channels. An empty field or 0 on one of the
// sides does not contradict. TV list still empty (sourceInfo has not arrived): the TV
// plays the default track, and the index counts as always. Returns the ordinal in the MKV, or
// -1 with no safe match (the caller does not swap).
static inline int nv_dvaudio_localizar(int nTv, int nMkv, int atualTv, const char *tvIdioma,
                                       const char *tvCodec, int tvCanais,
                                       const char (*codec)[16], const char (*idioma)[8],
                                       const int *canais,
                                       int (*casa)(const char *, const char *),
                                       const char *(*familia)(const char *)) {
  int i, achou = -1, n = 0;
  const char *ft = familia(tvCodec ? tvCodec : "");
#define NV_DVAUDIO_CASA(i) \
  ((!tvIdioma || !tvIdioma[0] || !idioma[i][0] || !strcmp(idioma[i], "und") || casa(idioma[i], tvIdioma)) && \
   (!ft[0] || !familia(codec[i])[0] || !strcmp(ft, familia(codec[i]))) && \
   (tvCanais <= 0 || !canais || canais[i] <= 0 || canais[i] == tvCanais))
  if (atualTv < 0) return -1;
  if (nTv <= 0) return atualTv < nMkv ? atualTv : -1;
  if (nTv == nMkv && atualTv < nMkv && NV_DVAUDIO_CASA(atualTv)) return atualTv;
  for (i = 0; i < nMkv; i++) if (NV_DVAUDIO_CASA(i)) { achou = i; n++; }
#undef NV_DVAUDIO_CASA
  return n == 1 ? achou : -1;
}

// Decision as dvPronto uses it. The choice comes ONLY from the MKV's list (nMkv tracks):
// the TV's player usually lists ONE audio track in a remux with TrueHD+E-AC-3
// (C9: "faixas: audio=1"), so its list must not limit the candidates.
// nTv stays in the signature only so the test makes this rule explicit.
// `atual` is already the ordinal IN THE MKV (nv_dvaudio_localizar), never the TV's index.
// Returns the index of the track IN THE MKV (ordinal among the audio tracks), or -1.
static inline int nv_dvaudio_decidir(int nTv, int nMkv, int atual, const char (*codec)[16],
                                     const char (*idioma)[8], const char (*rotulo)[48],
                                     int (*casa)(const char *, const char *)) {
  (void)nTv;
  return nv_dvaudio_escolher(nMkv, atual, codec, idioma, rotulo, casa);
}

#endif
