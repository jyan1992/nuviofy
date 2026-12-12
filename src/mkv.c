#include "mkv.h"
#include "rede.h"
#ifdef NV_RUST_MKVCORE
#include "mkvcore.h"
#endif
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// How much of the file to download. The Tracks element comes right after the SeekHead
// and the Info, before the first Cluster: in practice within the first 200 KB.
//
// 320 KB and not 2 MB. The 2 MB were a "wide margin" for a remux with an embedded cover
// before Tracks, and they cost a lot at the one moment this read happens: WITH THE VIDEO
// ALREADY PLAYING, over the same connection and from the same server. MEASURED on the
// owner's TV: the read finished at 45.9 s and the buffer ran short 1.6 s later, dropping
// to 2.8 s and taking 9 s to recover.
//
// The case the 2 MB covered (cover before Tracks) is rare; the cost was paid on EVERY
// playback. Losing the language on such a file is better than stuttering the video on all of them.
#define MKV_TRECHO  (320L * 1024)

#ifndef NV_RUST_MKVCORE
// --- EBML: variable-size integers --------------------------------------
//
// The first byte says, by the position of its highest set bit, how many bytes the number
// occupies. In the ID that bit IS PART OF the value (which is why IDs are written as
// 0x1A45DFA3); in the SIZE it is a mask and is dropped. Swapping the two is the classic
// mistake of whoever writes this for the first time, and the symptom is the whole tree
// coming out shifted.
static int larguraDe(unsigned char b) {
  int i;
  for (i = 0; i < 8; i++) if (b & (0x80 >> i)) return i + 1;
  return 0;                       // byte 0x00: invalido em EBML
}

// Reads an ID (keeping the marker bit). 0 is the end or invalid data.
static unsigned long lerId(const unsigned char *p, long resta, int *usou) {
  int w, i;
  unsigned long v;
  if (resta < 1) return 0;
  w = larguraDe(p[0]);
  if (w < 1 || w > 4 || resta < w) return 0;
  v = 0;
  for (i = 0; i < w; i++) v = (v << 8) | p[i];
  *usou = w;
  return v;
}

// Reads a SIZE (removing the marker bit). Returns -1 when invalid and -2 for an "unknown"
// size (all data bits at 1), which Segment uses in a live-streamed file: there the read
// continues INSIDE the element instead of jumping over it.
static long lerTam(const unsigned char *p, long resta, int *usou) {
  int w, i;
  unsigned long v;
  int todosUm = 1;
  if (resta < 1) return -1;
  w = larguraDe(p[0]);
  if (w < 1 || w > 8 || resta < w) return -1;
  v = p[0] & (0xFF >> w);
  if ((unsigned char)(p[0] & (0xFF >> w)) != (unsigned char)(0xFF >> w)) todosUm = 0;
  for (i = 1; i < w; i++) {
    if (p[i] != 0xFF) todosUm = 0;
    v = (v << 8) | p[i];
  }
  *usou = w;
  if (todosUm) return -2;
  return (long)v;
}

// 64 BITS ON PURPOSE (unsigned long is 32 bits on the 32-bit ARM TV). ChapterTimeStart
// comes in NANOSECONDS: 7405 s is 7.4e12, and in 32 bits the value wrapped every 4.29 s.
// It was the "credits named at 0s, last "End Credits" at 0s" seen in the C9 log (the
// final chapter of a 7712 s film).
static uint64_t lerUint(const unsigned char *p, long n) {
  uint64_t v = 0;
  long i;
  if (n < 1 || n > 8) return 0;
  for (i = 0; i < n; i++) v = (v << 8) | p[i];
  return v;
}

static void lerTexto(const unsigned char *p, long n, char *dst, size_t tam) {
  size_t k = (size_t)n;
  if (k > tam - 1) k = tam - 1;
  memcpy(dst, p, k);
  dst[k] = 0;
  // Matroska pads strings with NUL on the right; cutting here stops the rest of the field
  // from turning into garbage on screen.
  { size_t i; for (i = 0; i < k; i++) if (dst[i] == 0) { dst[i] = 0; break; } }
}

// --- ids que interessam ------------------------------------------------------
#define ID_SEGMENT     0x18538067UL
#define ID_TRACKS      0x1654AE6BUL
#define ID_TRACKENTRY  0xAEUL
#define ID_TRACKNUMBER 0xD7UL
#define ID_TRACKTYPE   0x83UL
#define ID_LANGUAGE    0x22B59CUL     // Language (ISO 639-2), o classico
#define ID_LANG_BCP47  0x22B59DUL     // LanguageBCP47 ("pt-BR"), mais novo
#define ID_NAME        0x536EUL
#define ID_CODECID     0x86UL
#define ID_FLAGFORCED  0x55AAUL      // FlagForced: faixa so de letreiros/falas estrangeiras
#define ID_FLAGHEARING 0x55ABUL      // FlagHearingImpaired: SDH (#287)
#define ID_AUDIO       0xE1UL        // Audio (mestre dentro da TrackEntry)
#define ID_CHANNELS    0x9FUL        // Audio > Channels
#define ID_BLOCKADDMAP 0x41E4UL      // BlockAdditionMapping (Dolby Vision config)
#define ID_BLOCKADDTYPE 0x41E7UL     // BlockAddIDType: 'dvcC' / 'dvvC'
#define ID_BLOCKADDDATA 0x41EDUL     // BlockAddIDExtraData: the DOVI record
#define ID_CODECPRIV   0x63A2UL      // CodecPrivate (hvcC no HEVC)

// hvcC (ISO/IEC 14496-15): lengthSizeMinusOne at byte 21, numOfArrays at 22, then arrays
// {type&0x3F, u16 numNalus, {u16 len, NAL}...}. Marks whether any array is of NAL type 62
// (Dolby Vision RPU): a NON-standard place, but the only other corner of the header where
// a remux could have put the DV.
static void lerHvcc(const unsigned char *v, long n, MkvFaixa *f) {
  long o;
  int a, nA;
  if (n < 23 || v[0] != 1) return;
  f->nalTam = (v[21] & 3) + 1;
  nA = v[22];
  o = 23;
  for (a = 0; a < nA && o + 3 <= n; a++) {
    int tipo = v[o] & 0x3F, k, nN = (v[o + 1] << 8) | v[o + 2];
    o += 3;
    if (tipo == 62) f->hvccNal62 = 1;
    for (k = 0; k < nN && o + 2 <= n; k++) o += 2 + ((v[o] << 8) | v[o + 1]);
  }
}

// Reads the TrackEntry elements inside an already located Tracks.
static int lerTracks(const unsigned char *p, long n, MkvFaixa *saida, int max) {
  long o = 0;
  int achou = 0;
  while (o < n && achou < max) {
    int ui = 0, ut = 0;
    unsigned long id = lerId(p + o, n - o, &ui);
    long tam;
    if (!id) break;
    tam = lerTam(p + o + ui, n - o - ui, &ut);
    if (tam < 0) break;
    o += ui + ut;
    if (o + tam > n) break;
    if (id == ID_TRACKENTRY) {
      MkvFaixa f;
      long q = 0;
      memset(&f, 0, sizeof f);
      while (q < tam) {
        int vi = 0, vt = 0;
        unsigned long fid = lerId(p + o + q, tam - q, &vi);
        long ftam;
        if (!fid) break;
        ftam = lerTam(p + o + q + vi, tam - q - vi, &vt);
        if (ftam < 0) break;
        q += vi + vt;
        if (q + ftam > tam) break;
        { const unsigned char *v = p + o + q;
          if (fid == ID_TRACKNUMBER) f.numero = (int)lerUint(v, ftam);
          else if (fid == ID_TRACKTYPE) f.tipo = (int)lerUint(v, ftam);
          else if (fid == ID_LANGUAGE || fid == ID_LANG_BCP47) {
            // BCP47 wins over ISO 639-2 when both exist: "pt-BR" says more than "por", and it is what
            // the owner wants to see in the list.
            if (fid == ID_LANG_BCP47 || !f.idioma[0])
              lerTexto(v, ftam, f.idioma, sizeof f.idioma);
          }
          else if (fid == ID_NAME)    lerTexto(v, ftam, f.nome,  sizeof f.nome);
          else if (fid == ID_CODECID) lerTexto(v, ftam, f.codec, sizeof f.codec);
          else if (fid == ID_CODECPRIV) { f.cpN = ftam; lerHvcc(v, ftam, &f); }
          else if (fid == ID_FLAGFORCED) f.forcado = lerUint(v, ftam) != 0;
          else if (fid == ID_FLAGHEARING) f.sdh = lerUint(v, ftam) != 0;
          // Channels lives one level down, in Audio. The .tpk has no other source for "5.1"
          // (Tizen.Multimedia.Player only gives the language, #206).
          else if (fid == ID_AUDIO) {
            long r = 0;
            while (r < ftam) {
              int ai = 0, at = 0;
              unsigned long aid = lerId(v + r, ftam - r, &ai);
              long atam;
              if (!aid) break;
              atam = lerTam(v + r + ai, ftam - r - ai, &at);
              if (atam < 0 || r + ai + at + atam > ftam) break;
              r += ai + at;
              if (aid == ID_CHANNELS) f.canais = (int)lerUint(v + r, atam);
              r += atam;
            }
          }
          // DOVIDecoderConfigurationRecord (ETSI/Dolby): version major, minor,
          // then profile(7) level(6) rpu(1) el(1) bl(1), compatibility id(4).
          else if (fid == ID_BLOCKADDMAP) {
            long r = 0;
            unsigned long tipo = 0;
            const unsigned char *dado = NULL;
            long dadoN = 0;
            while (r < ftam) {
              int ai = 0, at = 0;
              unsigned long aid = lerId(v + r, ftam - r, &ai);
              long atam;
              if (!aid) break;
              atam = lerTam(v + r + ai, ftam - r - ai, &at);
              if (atam < 0 || r + ai + at + atam > ftam) break;
              r += ai + at;
              if (aid == ID_BLOCKADDTYPE) tipo = (unsigned long)lerUint(v + r, atam);
              else if (aid == ID_BLOCKADDDATA) { dado = v + r; dadoN = atam; }
              r += atam;
            }
            f.bamN++; f.bamTipo = tipo;
            if ((tipo == 0x64766343UL || tipo == 0x64767643UL) && dado && dadoN >= 5) {
              f.dvPerfil = dado[2] >> 1;
              f.dvNivel  = ((dado[2] & 1) << 5) | (dado[3] >> 3);
              f.dvRpu    = (dado[3] >> 2) & 1;
              f.dvEl     = (dado[3] >> 1) & 1;
              f.dvBl     = dado[3] & 1;
              f.dvCompat = dado[4] >> 4;
            }
          } }
        q += ftam;
      }
      f.entradaInteira = q == tam;
      if (f.numero > 0) saida[achou++] = f;
    }
    o += tam;
  }
  return achou;
}

// --- capitulos ---------------------------------------------------------------
#define ID_CHAPTERS    0x1043A770UL
#define ID_EDITION     0x45B9UL
#define ID_CHAPATOM    0xB6UL
#define ID_CHAPSTART   0x91UL
#define ID_CHAPDISPLAY 0x80UL
#define ID_CHAPSTRING  0x85UL

// ChapterTimeStart is in ABSOLUTE NANOSECONDS, not in TimecodeScale units: that is the
// exception of the format, and swapping the two would give a number a thousand times
// wrong without looking wrong (a 105 min film would become 105 ms).
static int lerCapitulos(const unsigned char *p, long n, MkvCap *saida, int max) {
  long o = 0;
  int achou = 0;
  while (o < n && achou < max) {
    int ui = 0, ut = 0;
    unsigned long id = lerId(p + o, n - o, &ui);
    long tam;
    if (!id) break;
    tam = lerTam(p + o + ui, n - o - ui, &ut);
    if (tam < 0) break;
    o += ui + ut;
    if (o + tam > n) break;
    if (id == ID_EDITION) {
      // An edition contains the atoms; descend without skipping. Only the FIRST edition counts:
      // several concatenated editions would scramble the order ("last chapter") and repeat names.
      if (!achou) achou += lerCapitulos(p + o, tam, saida + achou, max - achou);
    } else if (id == ID_CHAPATOM) {
      MkvCap c;
      long q = 0;
      int temInicio = 0;
      memset(&c, 0, sizeof c);
      while (q < tam) {
        int vi = 0, vt = 0;
        unsigned long fid = lerId(p + o + q, tam - q, &vi);
        long ftam;
        if (!fid) break;
        ftam = lerTam(p + o + q + vi, tam - q - vi, &vt);
        if (ftam < 0) break;
        q += vi + vt;
        if (q + ftam > tam) break;
        { const unsigned char *v = p + o + q;
          if (fid == ID_CHAPSTART) {
            c.inicio = (double)lerUint(v, ftam) / 1000000000.0;
            temInicio = 1;
          } else if (fid == ID_CHAPDISPLAY) {
            // O nome mora um nivel abaixo, em ChapString.
            long r = 0;
            while (r < ftam) {
              int di = 0, dt = 0;
              unsigned long did = lerId(v + r, ftam - r, &di);
              long dtam;
              if (!did) break;
              dtam = lerTam(v + r + di, ftam - r - di, &dt);
              if (dtam < 0) break;
              r += di + dt;
              if (r + dtam > ftam) break;
              if (did == ID_CHAPSTRING) lerTexto(v + r, dtam, c.nome, sizeof c.nome);
              r += dtam;
            }
          } }
        q += ftam;
      }
      if (temInicio) saida[achou++] = c;
    }
    o += tam;
  }
  return achou;
}

#endif  // !NV_RUST_MKVCORE (EBML core: rust/mkvcore)

// Walks the tree until it finds Tracks. Goes into Segment (which is a giant container)
// and SKIPS the rest: without the skip, the search would sweep byte by byte and match any
// coincidence inside the video data.
// 1 when the last acharTracks found Tracks CUT by the end of the chunk (incomplete list).
// Only mkv_faixas_do_trecho looks at it: there the chunk is the prefetch one, and an
// incomplete list sends the probe to the network as before.
static int tracksCortado;
// For mkv_diag: Tracks seen in the last acharTracks, and the declared size.
static int tkAchado;
static long tkTam;
// 1 when the last acharTracks left Tracks outside the window and the SeekHead says where
// it lives: the case of #483, solved by mkv_tracks_alem.
static int tracksNaoVisto;
// Where Chapters lives, from the SeekHead (203-capitulos): ABSOLUTE position in the file
// (-1 = the SeekHead did not say). 64 bits: Chapters at the end of a remux over 2 GB does
// not fit in a 32-bit long. `posTracks` likewise for Tracks.
static long long segIni, posChapters, posTracks;
#ifdef NV_RUST_MKVCORE
// The same search, done by the Rust core (rust/mkvcore): the state that the C version
// keeps in statics comes back through NvMkvScan and is copied to the ones here.
static int acharTracks(const unsigned char *p, long n, MkvFaixa *saida, int max,
                       MkvCap *caps, int maxCaps, int *nCaps) {
  NvMkvScan sc;
  int nFaixas = nv_mkvcore_achar_tracks(p, n, saida, max, caps, maxCaps, &sc);
  if (nCaps) *nCaps = sc.n_caps;
  tracksCortado = sc.tracks_cortado;
  tkAchado = sc.tk_achado;
  tkTam = (long)sc.tk_tam;
  segIni = sc.seg_ini;
  posChapters = sc.pos_chapters;
  posTracks = sc.pos_tracks;
  tracksNaoVisto = sc.tracks_nao_visto;
  if (sc.tracks_cortado) {
    printf("[mkv] Tracks tem %lld bytes e o trecho baixado acaba em %lld: %d faixa(s) lidas, lista pode estar incompleta\n",
           sc.tk_tam, sc.tk_disp, nFaixas);
    fflush(stdout);
  }
  return nFaixas;
}

// The tests that include this .c call lerCapitulos by name; the body lives in the Rust core.
__attribute__((unused))
static int lerCapitulos(const unsigned char *p, long n, MkvCap *saida, int max) {
  return nv_mkvcore_capitulos(p, n, saida, max);
}
#else
#define ID_SEEKHEAD 0x114D9B74UL
#define ID_SEEK     0x4DBBUL
#define ID_SEEKID   0x53ABUL
#define ID_SEEKPOS  0x53ACUL

static void lerSeekHead(const unsigned char *p, long n) {
  long o = 0;
  while (o < n) {
    int ui = 0, ut = 0;
    unsigned long id = lerId(p + o, n - o, &ui);
    long tam;
    if (!id) return;
    tam = lerTam(p + o + ui, n - o - ui, &ut);
    if (tam < 0) return;
    o += ui + ut;
    if (o + tam > n) return;
    if (id == ID_SEEK) {
      unsigned long alvo = 0;
      long long pos = -1;
      long q = 0;
      while (q < tam) {
        int vi = 0, vt = 0;
        unsigned long fid = lerId(p + o + q, tam - q, &vi);
        long ftam;
        if (!fid) break;
        ftam = lerTam(p + o + q + vi, tam - q - vi, &vt);
        if (ftam < 0) break;
        q += vi + vt;
        if (q + ftam > tam) break;
        if (fid == ID_SEEKID) alvo = (unsigned long)lerUint(p + o + q, ftam);
        else if (fid == ID_SEEKPOS) pos = (long long)lerUint(p + o + q, ftam);
        q += ftam;
      }
      if (pos < 0) continue;
      if (alvo == ID_CHAPTERS) posChapters = segIni + pos;
      else if (alvo == ID_TRACKS) posTracks = segIni + pos;
    }
    o += tam;
  }
}

static int acharTracks(const unsigned char *p, long n, MkvFaixa *saida, int max,
                       MkvCap *caps, int maxCaps, int *nCaps) {
  long o = 0;
  int nFaixas = 0;
  if (nCaps) *nCaps = 0;
  tracksCortado = 0; tracksNaoVisto = 0;
  tkAchado = 0; tkTam = 0;
  segIni = 0; posChapters = -1; posTracks = -1;
  while (o < n) {
    int ui = 0, ut = 0;
    unsigned long id = lerId(p + o, n - o, &ui);
    long tam;
    if (!id) break;
    tam = lerTam(p + o + ui, n - o - ui, &ut);
    if (tam == -1) break;
    o += ui + ut;
    if (id == ID_SEGMENT || tam == -2) {
      // Segment: descend inside. Unknown size likewise: there is nothing to jump over.
      if (id == ID_SEGMENT) { segIni = o; continue; }
      break;
    }
    if (id == ID_SEEKHEAD && o + tam <= n) lerSeekHead(p + o, tam);
    if (id == ID_TRACKS) {
      long disp = n - o;
      long t = tam > disp ? disp : tam;   // cabecalho maior que o trecho baixado
      tkAchado = 1; tkTam = tam;
      nFaixas = lerTracks(p + o, t, saida, max);
      // Tracks cut by the chunk: the list comes out INCOMPLETE, and the match by ordinal
      // (mkv_casar_legendas) will give "nenhum" ("none"). Saying so in the log is what separates
      // "strange file" from "short chunk" in #92.
      if (tam > disp) {
        tracksCortado = 1;
        printf("[mkv] Tracks tem %ld bytes e o trecho baixado acaba em %ld: %d faixa(s) lidas, lista pode estar incompleta\n",
               tam, disp, nFaixas);
        fflush(stdout);
      }
      // Does NOT return here: Chapters comes AFTER Tracks in the file, and leaving at the first
      // find was what left the chapters behind.
      if (!caps || tam > disp) break;
      o += tam;
      continue;
    }
    if (id == ID_CHAPTERS && caps && maxCaps > 0) {
      long disp = n - o;
      // Chapters CUT by the chunk: a half list gets the "last chapter" wrong. It is left to the
      // SeekHead read (mkv_capitulos_alem).
      if (tam > disp) { posChapters = o - ui - ut; break; }
      if (nCaps) *nCaps = lerCapitulos(p + o, tam, caps, maxCaps);
      posChapters = -1;
      break;
    }
    if (o + tam > n) break;  // element goes past what we downloaded
    o += tam;
  }
  // #483: Tracks beyond the window (remux rebuilt by mkvpropedit, with a large Attachments or
  // the first Cluster before it). The search stopped at this element with 0 tracks, or read
  // a cut Tracks, and every subtitle stayed "codec=?", handing the track back to the TV
  // renderer (plain text, lines falling apart). The SeekHead says where Tracks lives;
  // mkv_tracks_alem searches with a Range.
  if (posTracks >= 0 && (nFaixas == 0 || tracksCortado)) tracksNaoVisto = 1;
  return nFaixas;
}
#endif  // NV_RUST_MKVCORE

// The credits chapter: first by NAME, then by position.
//
// By name it covers the releases that tag it ("End Credits", "Creditos", "Outro"). Without
// a useful name, the LAST chapter counts, but only when it starts in the last quarter of
// the file: on a disc with a chapter every 5 minutes, the last one is any scene, and
// treating it as credits would put the panel in the middle of the third act.
//
// THE LAST NAME THAT MATCHES, not the first (#115). A remux with "Opening Credits" at 90 s
// and "End Credits" at the end is common, and the first match put the related-titles panel
// at the start of the film. Scan from back to front.
// Name in lowercase ASCII (the accent in "créditos" stays as it is).
static void nomeMinusculo(const char *nome, char *m, size_t tam) {
  size_t j;
  snprintf(m, tam, "%s", nome);
  for (j = 0; m[j]; j++)
    if (m[j] >= 'A' && m[j] <= 'Z') m[j] = (char)(m[j] - 'A' + 'a');
}
// `palavra` must appear in `m` as a whole word (not "ed" inside "bed").
static int temPalavra(const char *m, const char *palavra) {
  size_t n = strlen(palavra);
  const char *p = m;
  while ((p = strstr(p, palavra)) != NULL) {
    int antes = p == m || !((p[-1] >= 'a' && p[-1] <= 'z') || (p[-1] >= '0' && p[-1] <= '9'));
    char d = p[n];
    int depois = !((d >= 'a' && d <= 'z') || (d >= '0' && d <= '9'));
    if (antes && depois) return 1;
    p += n;
  }
  return 0;
}
// OPENING chapter that also says "credits" ("Opening Credits", "OP"): it is not the end. 2.0.3.
static int nomeAbertura(const char *m) {
  return strstr(m, "opening") || strstr(m, "intro") || strstr(m, "abertura") ||
         temPalavra(m, "op");
}
// Next episode preview (anime: "Preview", "Next Episode", "Yokoku"): it comes AFTER the ED
// and is not the start of the credits.
static int nomePrevia(const char *m) {
  return strstr(m, "preview") || strstr(m, "next episode") || strstr(m, "next time") ||
         strstr(m, "yokoku") || strstr(m, "avance") || strstr(m, "previa") ||
         strstr(m, "prévia");
}

double mkv_creditos_nomeados(const MkvCap *caps, int n) {
  static const char *NOMES[] = { "credit", "crédit", "credito", "crédito",
                                 "end title", "outro", "encerrament", "ending" };
  int i, k;
  for (i = n - 1; i >= 0; i--) {
    char m[64];
    nomeMinusculo(caps[i].nome, m, sizeof m);
    if (nomeAbertura(m)) continue;
    // ANIME (2.0.3): "Ending" and "ED" are the credits. "ED" only as a whole word.
    if (temPalavra(m, "ed")) return caps[i].inicio;
    for (k = 0; k < (int)(sizeof NOMES / sizeof NOMES[0]); k++)
      if (strstr(m, NOMES[k])) return caps[i].inicio;
  }
  return 0.0;
}

double mkv_creditos_ultimo(const MkvCap *caps, int n) {
  int i;
  if (!caps || n < 2) return 0.0;
  for (i = n - 1; i > 0; i--) {
    char m[64];
    nomeMinusculo(caps[i].nome, m, sizeof m);
    if (!nomePrevia(m)) return caps[i].inicio;
  }
  return 0.0;
}


// --- chapters outside the window (203-capitulos) ----------------------------------
//
// The SeekHead says where Chapters lives. When it is not in the header window (remux with
// cover or fonts before it, or Chapters at the end of the file), ONE Range fetches the
// WHOLE element. It is the same that 203-308 did with the 96 KB Tracks. Small first (64 KB
// covers almost any Chapters); if the element declares more, a second request with the
// exact size, limited to 2 MB.
#define MKV_CAP_PRIMEIRO (64L * 1024)
#define MKV_CAP_TETO     (2L * 1024 * 1024)

// #483: the same for TRACKS, which the SeekHead points to outside the window (rebuilt remux,
// large Attachments in front). Ceiling of 4 MB: the CodecPrivate of a fansub brings Tracks
// to ~100 KB; above that it is a strange file.
#define MKV_TRK_PRIMEIRO (64L * 1024)
#define MKV_TRK_TETO     (4L * 1024 * 1024)

static int tracksPorPosicao(const char *url, long long pos, MkvFaixa *saida, int max, int *status) {
  long n = 0, need;
  int ui = 0, ut = 0, achou = 0, st = 0;
#ifndef NV_RUST_MKVCORE
  unsigned long id;
#endif
  long tam;
  char *b = rede_baixar_trecho_st(url, 15, pos, pos + MKV_TRK_PRIMEIRO - 1, &n, &st, NULL, NULL, 0);
  if (status) *status = st;
  if (!b) return 0;
#ifdef NV_RUST_MKVCORE
  { long long t = nv_mkvcore_elem_cabecalho((const unsigned char *)b, n, 0x1654AE6BUL, &ui);
    tam = (t < 0 || t > MKV_TRK_TETO) ? -1 : (long)t; ut = 0; }
#else
  id = lerId((const unsigned char *)b, n, &ui);
  tam = id == ID_TRACKS ? lerTam((const unsigned char *)b + ui, n - ui, &ut) : -1;
#endif
  if (tam < 0 || tam > MKV_TRK_TETO) { free(b); return 0; }
  need = ui + ut + tam;
  if (need > n) {
    free(b);
    b = rede_baixar_trecho_st(url, 15, pos, pos + need - 1, &n, &st, NULL, NULL, 0);
    if (status) *status = st;
    if (!b || n < need) { free(b); return 0; }
  }
#ifdef NV_RUST_MKVCORE
  achou = nv_mkvcore_ler_tracks((const unsigned char *)b + ui + ut, tam, saida, max);
#else
  achou = lerTracks((const unsigned char *)b + ui + ut, tam, saida, max);
#endif
  free(b);
  return achou;
}

// Tracks outside the header window (#483): if the last probe did not reach it and the
// SeekHead says where it lives, ONE Range (two if the element is bigger than 64 KB) reads
// the whole element. Returns how many tracks; `status` (optional) receives the HTTP status
// of the request (0 = no response), -1 when there was no request. BLOCKS: call from its own thread.
int mkv_tracks_alem(const char *url, MkvFaixa *saida, int max, int *status) {
  int n;
  if (status) *status = -1;
  if (!url || !url[0] || !saida || max < 1 || posTracks < 0 || !tracksNaoVisto) return 0;
  n = tracksPorPosicao(url, posTracks, saida, max, status);
  printf("[mkv] faixas pelo SeekHead (pos %lld): %d\n", posTracks, n);
  fflush(stdout);
  return n;
}

static int capsPorPosicao(const char *url, long long pos, MkvCap *caps, int max, int *status) {
  long n = 0, need;
  int ui = 0, ut = 0, achou = 0, st = 0;
#ifndef NV_RUST_MKVCORE
  unsigned long id;
#endif
  long tam;
  char *b = rede_baixar_trecho_st(url, 15, pos, pos + MKV_CAP_PRIMEIRO - 1, &n, &st, NULL, NULL, 0);
  if (status) *status = st;
  if (!b) return 0;
#ifdef NV_RUST_MKVCORE
  { long long t = nv_mkvcore_cap_cabecalho((const unsigned char *)b, n, &ui);
    tam = (t < 0 || t > MKV_CAP_TETO) ? -1 : (long)t; }
#else
  id = lerId((const unsigned char *)b, n, &ui);
  tam = id == ID_CHAPTERS ? lerTam((const unsigned char *)b + ui, n - ui, &ut) : -1;
#endif
  if (tam < 0 || tam > MKV_CAP_TETO) { free(b); return 0; }
  need = ui + ut + tam;
  if (need > n) {
    free(b);
    b = rede_baixar_trecho_st(url, 15, pos, pos + need - 1, &n, &st, NULL, NULL, 0);
    if (status) *status = st;
    if (!b || n < need) { free(b); return 0; }
  }
#ifdef NV_RUST_MKVCORE
  achou = nv_mkvcore_capitulos((const unsigned char *)b + ui + ut, tam, caps, max);
#else
  achou = lerCapitulos((const unsigned char *)b + ui + ut, tam, caps, max);
#endif
  free(b);
  return achou;
}

int mkv_capitulos_alem(const char *url, const unsigned char *cab, long cabN,
                       MkvCap *caps, int maxCaps, int *status) {
  MkvFaixa fx[MKV_MAX_FAIXAS];
  int n = 0;
  if (status) *status = -1;
  if (!url || !url[0] || !caps || maxCaps < 1 || !cab || cabN < 64 || cab[0] != 0x1A ||
      cab[1] != 0x45 || cab[2] != 0xDF || cab[3] != 0xA3) return 0;
  acharTracks(cab, cabN, fx, MKV_MAX_FAIXAS, caps, maxCaps, &n);
  if (n > 0) return n;                   // already in the window
  if (posChapters < 0) return 0;         // the SeekHead does not say: does not guess
  n = capsPorPosicao(url, posChapters, caps, maxCaps, status);
  printf("[mkv] capitulos pelo SeekHead (pos %lld): %d\n", posChapters, n);
  fflush(stdout);
  return n;
}

int mkv_intro_nomeada(const MkvCap *caps, int n, double *ini, double *fim) {
  int i;
  for (i = 0; caps && i < n - 1; i++) {
    char m[64];
    nomeMinusculo(caps[i].nome, m, sizeof m);
    if (nomeAbertura(m) && caps[i + 1].inicio > caps[i].inicio) {
      if (ini) *ini = caps[i].inicio;
      if (fim) *fim = caps[i + 1].inicio;
      return 1;
    }
  }
  return 0;
}

double mkv_previa_nomeada(const MkvCap *caps, int n) {
  char m[64];
  if (!caps || n < 2) return 0.0;
  nomeMinusculo(caps[n - 1].nome, m, sizeof m);
  return nomePrevia(m) ? caps[n - 1].inicio : 0.0;
}

// --- Dolby Vision RPU in-band (203-dvrpu) ----------------------------------
//
// There are remuxes with the RPU (HEVC NAL type 62, UNSPEC62) in every frame and WITHOUT
// the dvcC in the header: old ffmpeg and muxers that do not know BlockAdditionMapping copy
// the stream and lose the configuration. Kodi does not recognise them either
// (DVDDemuxFFmpeg::DetermineHdrType only looks at AV_PKT_DATA_DOVI_CONF). Here it is only
// MEASURED: whether the first video frame of the first Cluster has NAL 62 or not.
#define ID_CLUSTER     0x1F43B675UL
#define ID_SIMPLEBLOCK 0xA3UL
#define ID_BLOCKGROUP  0xA0UL
#define ID_BLOCK       0xA1UL

static MkvDiag diag = { 0, 0, 0, 0, -1, 0, -1, -1, -1, -1 };
const MkvDiag *mkv_diag(void) { return &diag; }

#ifdef NV_RUST_MKVCORE
int mkv_quadro_tem_rpu(const unsigned char *p, long n, int nalTam, int *rpuTipo, int *rpuPerfil) {
  return nv_mkvcore_quadro_tem_rpu(p, n, nalTam, rpuTipo, rpuPerfil);
}

// The scan of the first Cluster lives in the Rust core; here there is only the state.
static void diagTrecho(const unsigned char *p, long n, const MkvFaixa *fx, int nf) {
  int faixa = 0, nalTam = 0, j;
  NvDiagOut o;
  for (j = 0; j < nf; j++) if (fx[j].tipo == 1) { faixa = fx[j].numero; nalTam = fx[j].nalTam; break; }
  nv_mkvcore_diag_trecho(p, n, faixa, nalTam, &o);
  memset(&diag, 0, sizeof diag);
  diag.lidos = n; diag.tracksAchado = tkAchado; diag.tracksTam = tkTam;
  diag.tracksInteiro = tkAchado && !tracksCortado;
  diag.rpu = o.rpu; diag.quadros = o.quadros;
  diag.rpuTipo = o.rpu_tipo; diag.rpuPerfil = o.rpu_perfil;
  diag.blocoIni = o.bloco_ini; diag.blocoFim = o.bloco_fim;
}
#else
int mkv_quadro_tem_rpu(const unsigned char *p, long n, int nalTam, int *rpuTipo, int *rpuPerfil) {
  long o = 0;
  if (!p || nalTam < 1 || nalTam > 4) return -1;
  while (o + nalTam + 2 <= n) {
    long len = 0;
    int i;
    for (i = 0; i < nalTam; i++) len = (len << 8) | p[o + i];
    o += nalTam;
    if (len < 2 || o + len > n) return -1;
    if (((p[o] >> 1) & 0x3F) == 62) {
      // rbsp without the prevention bytes (00 00 03) from the first bytes; then rpu_nal_prefix
      // 0x19, rpu_type u(6), rpu_format u(11) and, if rpu_type is 2, vdr_rpu_profile u(4)
      // (0 = profile 5; 1 = profile 7 or 8).
      unsigned char b[8];
      long k = o + 2;
      int m = 0, zeros = 0;
      while (k < o + len && m < 8) {
        if (zeros >= 2 && p[k] == 3) { zeros = 0; k++; continue; }
        zeros = p[k] == 0 ? zeros + 1 : 0;
        b[m++] = p[k++];
      }
      if (rpuTipo) *rpuTipo = -1;
      if (rpuPerfil) *rpuPerfil = -1;
      if (m >= 5 && b[0] == 0x19) {
        unsigned long bits = ((unsigned long)b[1] << 24) | ((unsigned long)b[2] << 16) |
                             ((unsigned long)b[3] << 8) | b[4];
        int tipo = (int)(bits >> 26);
        if (rpuTipo) *rpuTipo = tipo;
        if (tipo == 2 && rpuPerfil) *rpuPerfil = (int)((bits >> 11) & 0xF);
      }
      return 1;
    }
    o += len;
  }
  return o == n ? 0 : -1;
}

// A Block/SimpleBlock: track number (vint), 2 bytes of time, 1 of flags. Returns the offset
// of the frame data, or -1 (other track, lacing, short).
static long cabBloco(const unsigned char *p, long n, int faixa) {
  int u = 0;
  long num = lerTam(p, n, &u);
  if (num != faixa || n < u + 3) return -1;
  if ((p[u + 2] >> 1) & 3) return -1;      // lacing: video nao usa
  return u + 3;
}

// Elements of a Cluster (or BlockGroup) starting at p[0]; `base` is the absolute position of
// p[0] and `fim` the end of the container (or of the chunk). 1 = decided.
static int rpuNoContentor(const unsigned char *p, long n, long long base, int faixa, int nalTam) {
  long o = 0;
  while (o < n) {
    int ui = 0, ut = 0;
    unsigned long id = lerId(p + o, n - o, &ui);
    long tam, h;
    if (!id) return 0;
    tam = lerTam(p + o + ui, n - o - ui, &ut);
    if (tam < 0) return 0;
    o += ui + ut;
    if (id == ID_BLOCKGROUP) {
      if (rpuNoContentor(p + o, tam > n - o ? n - o : tam, base + o, faixa, nalTam)) return 1;
    } else if (id == ID_SIMPLEBLOCK || id == ID_BLOCK) {
      long disp = tam > n - o ? n - o : tam;
      h = cabBloco(p + o, disp, faixa);
      if (h >= 0) {
        if (tam > n - o) {                 // quadro cortado pelo trecho
          diag.blocoIni = base + o + h; diag.blocoFim = base + o + tam;
          return 1;
        }
        { int r = mkv_quadro_tem_rpu(p + o + h, tam - h, nalTam, &diag.rpuTipo, &diag.rpuPerfil);
          if (r >= 0) diag.quadros++;
          if (r == 1) { diag.rpu = 1; return 1; }
          if (r == 0) { diag.rpu = 0; return 1; } }   // DV poe RPU em TODO quadro
      }
    }
    if (tam > n - o) return 0;
    o += tam;
  }
  return 0;
}

static void diagTrecho(const unsigned char *p, long n, const MkvFaixa *fx, int nf) {
  int faixa = 0, nalTam = 0, j;
  long o = 0;
  memset(&diag, 0, sizeof diag);
  diag.rpu = -1; diag.rpuTipo = diag.rpuPerfil = -1; diag.blocoIni = diag.blocoFim = -1;
  diag.lidos = n; diag.tracksAchado = tkAchado; diag.tracksTam = tkTam;
  diag.tracksInteiro = tkAchado && !tracksCortado;
  for (j = 0; j < nf; j++) if (fx[j].tipo == 1) { faixa = fx[j].numero; nalTam = fx[j].nalTam; break; }
  if (!faixa || !nalTam) return;
  while (o < n) {
    int ui = 0, ut = 0;
    unsigned long id = lerId(p + o, n - o, &ui);
    long tam;
    if (!id) return;
    tam = lerTam(p + o + ui, n - o - ui, &ut);
    if (tam == -1) return;
    o += ui + ut;
    if (id == ID_SEGMENT) continue;
    if (id == ID_CLUSTER) {
      long t = (tam < 0 || tam > n - o) ? n - o : tam;
      if (!rpuNoContentor(p + o, t, o, faixa, nalTam) && diag.quadros > 0 && tam >= 0 && tam <= n - o)
        diag.rpu = 0;                     // Cluster inteiro varrido, quadros sem RPU
      return;
    }
    if (tam < 0 || tam > n - o) return;
    o += tam;
  }
}
#endif  // NV_RUST_MKVCORE

int mkv_rpu_alem(const char *url, int nalTam, long teto) {
  long n = 0, quer;
  char *b;
  if (!url || !url[0] || diag.rpu != -1 || diag.blocoIni < 0) return diag.rpu;
  quer = (long)(diag.blocoFim - diag.blocoIni);
  if (quer < 1 || quer > teto) return diag.rpu;
  b = rede_baixar_trecho_st(url, 20, diag.blocoIni, diag.blocoFim - 1, &n, NULL, NULL, NULL, 0);
  if (!b) return diag.rpu;
  if (n == quer) {
    int r = mkv_quadro_tem_rpu((const unsigned char *)b, n, nalTam, &diag.rpuTipo, &diag.rpuPerfil);
    if (r >= 0) { diag.quadros++; diag.rpu = r; }
  }
  free(b);
  return diag.rpu;
}

// See the note in mkv.h (MKV_CONT_*). Static state like `diag`: read on the same thread,
// right after the probe.
static int ultimoContentor;
#ifndef NV_RUST_MKVCORE
static int caixaIso(const unsigned char *t) {
  static const char *tipos[] = { "ftyp", "styp", "moov", "mdat", "free", "skip", "wide", "pdin" };
  size_t i;
  for (i = 0; i < sizeof tipos / sizeof tipos[0]; i++) if (!memcmp(t, tipos[i], 4)) return 1;
  return 0;
}
int mkv_contentor(const unsigned char *p, long n) {
  long i = 0;
  if (!p || n < 4) return MKV_CONT_NADA;
  if (p[0] == 0x1A && p[1] == 0x45 && p[2] == 0xDF && p[3] == 0xA3) return MKV_CONT_MKV;
  if (n >= 8 && caixaIso(p + 4)) return MKV_CONT_MP4;
  if (p[0] == 0x47 && (n <= 188 || p[188] == 0x47)) return MKV_CONT_TS;
  if (n >= 5 && p[4] == 0x47 && (n <= 196 || p[196] == 0x47)) return MKV_CONT_TS;
  if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) i = 3;   // BOM do UTF-8
  while (i < n && i < 64 && (p[i] == ' ' || p[i] == '\t' || p[i] == '\r' || p[i] == '\n')) i++;
  if (i < n && (p[i] == '<' || p[i] == '{' || p[i] == '[')) return MKV_CONT_TEXTO;
  return MKV_CONT_OUTRO;
}
#endif
#ifdef NV_RUST_MKVCORE
int mkv_contentor(const unsigned char *p, long n) { return nv_mkvcore_contentor(p, n); }
#endif
int mkv_ultimo_contentor(void) { return ultimoContentor; }
int mkv_contentor_definitivo(int c) {
  return c == MKV_CONT_MP4 || c == MKV_CONT_TS || c == MKV_CONT_OUTRO;
}
const char *mkv_contentor_nome(int c) {
  switch (c) {
    case MKV_CONT_MKV:   return "mkv";
    case MKV_CONT_MP4:   return "mp4";
    case MKV_CONT_TS:    return "mpeg-ts";
    case MKV_CONT_TEXTO: return "texto";
    case MKV_CONT_OUTRO: return "outro";
    default:             return "nada";
  }
}

int mkv_faixas_e_caps(const char *url, MkvFaixa *saida, int max,
                      MkvCap *caps, int maxCaps, int *nCaps) {
  char *buf;
  long n = 0;
  int achou;
  ultimoContentor = MKV_CONT_NADA;
  if (!url || !url[0] || !saida || max < 1) return 0;
  buf = rede_baixar_trecho(url, 20, 0, MKV_TRECHO - 1, &n);
  if (!buf) return 0;
  ultimoContentor = mkv_contentor((const unsigned char *)buf, n);
  // EBML signature. Without it this is not Matroska (it may be MP4, or an error HTML the server
  // returned with 200), and carrying on would mean parsing garbage.
  if (n < 64 || (unsigned char)buf[0] != 0x1A || (unsigned char)buf[1] != 0x45 ||
      (unsigned char)buf[2] != 0xDF || (unsigned char)buf[3] != 0xA3) {
    free(buf);
    return 0;
  }
  achou = acharTracks((const unsigned char *)buf, n, saida, max,
                      caps, maxCaps, nCaps);
  diagTrecho((const unsigned char *)buf, n, saida, achou);
  // Tracks cut by the window: a HALF list would make the subtitle match give "nenhum" and leave
  // EVERY ASS track with the TV (#483 only covered the case of 0 tracks). The SeekHead says where
  // the whole element lives. Without it (or if the Range fails) only the COMPLETE tracks that are
  // not subtitles remain: video and audio keep serving DV/DTS/labels, and without a subtitle
  // TrackEntry the TV's match falls to "nenhum" instead of getting it wrong with an incomplete list.
  if (tracksCortado) {
    int alem = mkv_tracks_alem(url, saida, max, NULL);
    if (alem > 0) achou = alem;
    else {
      int i, m = 0;
      for (i = 0; i < achou; i++) if (saida[i].tipo != 17) saida[m++] = saida[i];
      achou = m;
    }
    tracksNaoVisto = 0;   // one attempt per probe: lerMkv does not repeat the same Range
  }
  if (caps && nCaps && !*nCaps && posChapters >= 0)
    *nCaps = capsPorPosicao(url, posChapters, caps, maxCaps, NULL);
  free(buf);
  printf("[mkv] %d faixas e %d capitulos lidos do cabecalho (%ld bytes)\n",
         achou, (nCaps && caps) ? *nCaps : 0, n);
  fflush(stdout);
  return achou;
}

int mkv_faixas_do_trecho(const unsigned char *buf, long n, MkvFaixa *saida, int max,
                         MkvCap *caps, int maxCaps, int *nCaps) {
  int achou;
  if (nCaps) *nCaps = 0;
  if (!buf || n < 64 || !saida || max < 1 || buf[0] != 0x1A || buf[1] != 0x45 ||
      buf[2] != 0xDF || buf[3] != 0xA3) return 0;
  achou = acharTracks(buf, n, saida, max, caps, maxCaps, nCaps);
  diagTrecho(buf, n, saida, achou);
  if (tracksCortado) return 0;
  return achou;
}

int mkv_faixas(const char *url, MkvFaixa *saida, int max) {
  return mkv_faixas_e_caps(url, saida, max, NULL, 0, NULL);
}

// Legenda de imagem (BD: PGS; DVD: VobSub; DVB). O mesmo criterio de faixasmkv.c.
static int legendaImagemMkv(const MkvFaixa *f) {
  return !strncmp(f->codec, "S_HDMV", 6) || !strncmp(f->codec, "S_VOBSUB", 8) ||
         !strncmp(f->codec, "S_DVBSUB", 8);
}

// See the note in mkv.h. Pure: no network, no state. This is what the test
// tests/mkv_legendas.sh exercises with an MKV of several ASS tracks.
int mkv_casar_legendas(const MkvFaixa *fx, int n, const int *tvNum, int nTv,
                       int *idxFx) {
  int leg[MKV_MAX_FAIXAS], nLeg = 0, i, j, ok;
  const int TIPO_LEG = 17;
  if (!fx || !tvNum || !idxFx || nTv < 1) return MKV_CASA_NADA;
  for (i = 0; i < nTv; i++) idxFx[i] = -1;
  for (j = 0; j < n && nLeg < MKV_MAX_FAIXAS; j++)
    if (fx[j].tipo == TIPO_LEG) leg[nLeg++] = j;
  if (!nLeg) return MKV_CASA_NADA;

  // ORDINAL: the count must match. If the TV hid a track (a codec it cannot read), its ordinal
  // no longer points to the same TrackEntry, and matching that way would silently swap languages.
  // Each ordinal only once: if repeated, some TV track is not who it claims to be.
  ok = nTv == nLeg;
  { unsigned char visto[MKV_MAX_FAIXAS] = {0};
    for (i = 0; ok && i < nTv; i++) {
      if (tvNum[i] < 0 || tvNum[i] >= nLeg || visto[tvNum[i]]) ok = 0;
      else visto[tvNum[i]] = 1;
    } }
  if (ok) {
    for (i = 0; i < nTv; i++) idxFx[i] = leg[tvNum[i]];
    return MKV_CASA_ORDINAL;
  }
  // The TV may hide IMAGE subtitles (PGS/VobSub), and every BD/remux of anime carries them
  // alongside the ASS ones. With them out of the file the counts match. First the ordinal over
  // the whole file (the TV only omitted the list, and trackNum followed the file's numbering);
  // then renumbered 0..k-1 among the text ones. Both only count when ALL of them fall on text
  // tracks, so the ordinal never points to an image.
  { int txt[MKV_MAX_FAIXAS], nTxt = 0;
    for (j = 0; j < nLeg; j++) if (!legendaImagemMkv(&fx[leg[j]])) txt[nTxt++] = leg[j];
    if (nTxt != nLeg && nTxt == nTv) {
      unsigned char visto[MKV_MAX_FAIXAS] = {0};
      ok = 1;
      for (i = 0; ok && i < nTv; i++) {
        if (tvNum[i] < 0 || tvNum[i] >= nLeg || visto[tvNum[i]] || legendaImagemMkv(&fx[leg[tvNum[i]]])) ok = 0;
        else visto[tvNum[i]] = 1;
      }
      if (ok) {
        for (i = 0; i < nTv; i++) idxFx[i] = leg[tvNum[i]];
        return MKV_CASA_SEM_IMAGEM;
      }
      memset(visto, 0, sizeof visto);
      ok = 1;
      for (i = 0; ok && i < nTv; i++) {
        if (tvNum[i] < 0 || tvNum[i] >= nTxt || visto[tvNum[i]]) ok = 0;
        else visto[tvNum[i]] = 1;
      }
      if (ok) {
        for (i = 0; i < nTv; i++) idxFx[i] = txt[tvNum[i]];
        return MKV_CASA_SEM_IMAGEM;
      }
    } }

  ok = 1;
  for (i = 0; ok && i < nTv; i++) {
    int achou = -1;
    for (j = 0; j < nLeg; j++) if (fx[leg[j]].numero == tvNum[i]) { achou = leg[j]; break; }
    if (achou < 0) ok = 0; else idxFx[i] = achou;
  }
  if (ok) return MKV_CASA_NUMERO;
  for (i = 0; i < nTv; i++) idxFx[i] = -1;
  return MKV_CASA_NADA;
}
