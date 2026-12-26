// THE QUALITY EVIDENCE OF A SOURCE, beyond resolution and HDR.
//
// The defect this fixes (Code Geass S1E3, 14/10): the list had a Blu-ray REMUX 1080p
// at ~36 Mbps (6.57 GB, FLAC) and a WEB-DL 1080p at ~2 Mbps (421 MB, AAC, MP4).
// The score in streams.c only looked at resolution, HDR, MP4 and Atmos: both were
// "1080p SDR", and the +300 for MP4 gave the win to the WEB-DL. The release type
// (q-remux, q-webdl...) was already detected from the badges and never counted.
//
// This file holds only the RULE, with no network, no SDL and no stream list: it reads
// the texts the addon sent (name, description, file), the size and the known
// duration, and returns an explainable score. streams.c adds the score INSIDE the
// resolution tier (it never goes past one step to the next), and only in the quality
// modes; tests/fontenota.c fixes the real cases.
//
// PRINCIPLES (from the owner's request):
//   - nothing is invented: without the data, the share is 0 and the earlier order decides;
//   - size is NOT bitrate: it only becomes bitrate when the duration is known;
//   - implausible data does not earn points (bitrate above what is possible for the
//     resolution, a REMUX that is too small, a declared bitrate that contradicts the size);
//   - no codec is "better" by itself: HEVC/AV1 10-bit gets a minimal tiebreak; AVC 10-bit
//     (Hi10P) is INCOMPATIBLE with TV hardware decoders and is demoted;
//   - language is a PREFERENCE, never a filter: it only adds, and only when turned on.
#ifndef NV_FONTENOTA_H
#define NV_FONTENOTA_H

#include <stddef.h>
#include <stdint.h>

// Release type, from worst to best. CAM is negative on purpose.
enum {
  FN_TIER_CAM = -1, FN_TIER_DESCONHECIDO = 0, FN_TIER_HDTV = 1, FN_TIER_WEBRIP = 2,
  FN_TIER_WEBDL = 3, FN_TIER_BLURAY = 4, FN_TIER_REMUX = 5
};
// Where the bitrate used comes from (or why there is none).
enum { FN_KBPS_NENHUM = 0, FN_KBPS_DECLARADO = 1, FN_KBPS_TAMANHO = 2 };
// Audio, from the simplest to lossless.
enum { FN_AUD_DESCONHECIDO = 0, FN_AUD_BASICO = 1, FN_AUD_SURROUND = 2, FN_AUD_SEM_PERDA = 3 };
enum { FN_CODEC_DESCONHECIDO = 0, FN_CODEC_AVC = 1, FN_CODEC_HEVC = 2, FN_CODEC_AV1 = 3 };
// Language against the preference: 0 no data (or another language), 1 dual/multi
// without saying which, 2 the requested language is written.
enum { FN_IDIOMA_NADA = 0, FN_IDIOMA_DUAL = 1, FN_IDIOMA_EXPLICITO = 2 };

// Alerts: the data existed but was not accepted (they go to the log).
#define FN_A_REMUX_IMPLAUSIVEL    0x01  // "REMUX" com bitrate de encode
#define FN_A_BITRATE_IMPLAUSIVEL  0x02  // acima do possivel (pacote de temporada?)
#define FN_A_BITRATE_CONFLITO     0x04  // declarado x tamanho/duracao discordam
#define FN_A_UPSCALE              0x08  // 4K that is an upscale (by name or bitrate)
#define FN_A_HI10P                0x10  // AVC 10-bit: sem decodificador de hardware
#define FN_A_OUTRO_IDIOMA         0x20  // Casa (2026-12-16): audio named in another language only

// Weights (points in streams.c; one resolution tier = 10000). The sum of the positive
// shares stays within FN_MAX_EVIDENCIA, far from a tier.
// The type weighs more than the bitrate: a plausible REMUX without a published bitrate
// stays ahead of an encode that publishes its own; between encodes, the bitrate can
// change the order (generous WEB-DL vs squeezed Blu-ray).
#define FN_PTS_REMUX       1000
#define FN_PTS_BLURAY       550
#define FN_PTS_WEBDL        350
#define FN_PTS_WEBRIP       250
#define FN_PTS_HDTV         100
#define FN_PTS_CAM        (-3000)
#define FN_PTS_BITRATE_MAX  300
#define FN_PTS_AUD_SEM_PERDA 150
#define FN_PTS_AUD_SURROUND  100
#define FN_PTS_AUD_BASICO     30
#define FN_PTS_10BIT          50
#define FN_PTS_IDIOMA       2000
#define FN_PTS_IDIOMA_DUAL  1200
#define FN_PTS_HI10P      (-2500)
#define FN_PTS_UPSCALE   (-10000)  // a whole tier: competes as 1080p
#define FN_PTS_OUTRO_IDIOMA (-15000)  // Casa (2026-12-16): a step and a half, see fontenota_avaliar
#define FN_MAX_EVIDENCIA (FN_PTS_REMUX + FN_PTS_BITRATE_MAX + FN_PTS_AUD_SEM_PERDA + FN_PTS_10BIT)

typedef struct {
  const char *rotulo, *descricao, *arquivo;  // textos do addon (NULL = vazio)
  int altura;                // 2160, 1080... (0 = desconhecida)
  uint64_t bytes;            // tamanho exato do arquivo (0 = desconhecido)
  long tamanhoMB;            // size read from the text, if there are no bytes (0 = unknown)
  double duracaoSeg;         // duration of the title (0 = unknown)
  const char *idiomaPref;    // "en", "ja", "pt-BR"...; NULL/"" = no preference
  int semHi10p;              // 1 = this device does not decode AVC 10-bit
  // BADGE HINTS (badges.c), used only when the text says nothing: the parser classifies
  // the badges over name + description + `title` + file, and the `title` is not kept
  // when the addon also sends the description.
  int tierDica, audioDica, codecDica;   // FN_TIER_* / FN_AUD_* / FN_CODEC_*; 0 = nenhuma
  // AUDIO DECLARED BY THE ADDON (Stream.audioIdiomas): when there is a list, it decides
  // the language and the release text does not count, the same rule as the language chip
  // on the sheet. idiomaDeclarado is FN_IDIOMA_EXPLICITO (the preference is in the list)
  // or FN_IDIOMA_NADA (the list does not have it).
  int temIdiomaDeclarado, idiomaDeclarado;
  // Casa (2026-12-16): the title's original language (TMDB, may be NULL/empty) and whether the
  // declared list has it. A source in the original language is never "another language":
  // Japanese audio of an anime stays where it was.
  const char *idiomaOriginal;
  int declaradoOriginal;
} FonteNotaEntrada;

typedef struct {
  int tier, tierAnunciado;   // aceito / o que o nome dizia
  int kbps, kbpsOrigem;      // bitrate aceito (0 = nenhum) e a origem dele
  int codec, bits10;
  int audio;
  int idioma;
  int alertas;
  long ptsTier, ptsBitrate, ptsAudio, ptsCodec, ptsIdioma, ptsCompat;
} FonteNota;

void fontenota_avaliar(const FonteNotaEntrada *e, FonteNota *n);
// Only the quality evidence (type, bitrate, audio, codec): the quality modes add it.
// It never goes past FN_MAX_EVIDENCIA.
long fontenota_evidencia(const FonteNota *n);
// Preferencia (idioma) e compatibilidade (Hi10P, upscale): valem em todo modo.
long fontenota_ajuste(const FonteNota *n);
// THE SUM THAT streams.c MAKES, in one place (and testable): `base` is the usual
// quality (resolution tier * FN_DEGRAU + HDR + tiebreaks). The evidence (if
// `comEvidencia`) goes INSIDE the tier: the total never reaches the tier above, so no
// 1080p REMUX ever passes a 4K. The adjustment (language, compatibility) adds afterwards;
// the upscale drops one whole tier on purpose.
#define FN_DEGRAU 10000L
long fontenota_somar(long base, const FonteNota *n, int comEvidencia);
// Short and SAFE line for the log ("tier=remux kbps=36000(declared) ..."): only derived
// fields, never the text or the URL of the source.
void fontenota_explicar(const FonteNota *n, char *dst, size_t tam);

// Parts used above, exposed for the test and for anyone who wants just one of them.
int fontenota_bitrate_declarado(const char *texto);          // kbps; 0 = nenhum
int fontenota_idioma(const char *texto, const char *pref);   // FN_IDIOMA_*
int fontenota_it_itunes(const char *texto);   // Casa (2026-12-18): "iT" = iTunes, not Italian
// Casa (2026-12-16): 1 when the text names, as audio, a language other than pref and other
// than the title's original (NULL or "" = unknown).
int fontenota_idioma_outro(const char *texto, const char *pref, const char *original);

#endif
