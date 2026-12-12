// Reads the HEADER of a Matroska file, only to find out the language of the tracks.
//
// WHY THIS EXISTS. The LG pipeline returns, in sourceInfo, the language of each
// AUDIO track ("en", "es", "fr", "it") and NO subtitle language: measured on an
// owner's file with 43 subtitles, all with "language":"(null)", and the only
// fields in subtitleTrackInfo are trackNum, language, type and periodStart. There is
// no other field to read: the information simply does not come out of the pipeline.
//
// The web app shows the languages because the BROWSER demuxes the file on its own
// and exposes textTracks. This module does the same on a small scale: it downloads
// the first megabytes by Range and reads the EBML Tracks element.
//
// IT IS NOT A DEMUXER. It decodes nothing, does not follow Cues, does not read
// Clusters. It walks the element tree down to Segment > Tracks and stops. Anything
// that does not match what is expected makes the reading give up silently: the
// caller keeps "Legenda N", which is what there was before.
#ifndef NV_MKV_H
#define NV_MKV_H

#define MKV_MAX_FAIXAS 64

typedef struct {
  int  numero;        // TrackNumber (NOT the LG `trackNum`: see mkv_casar_legendas)
  int  tipo;          // 1 video, 2 audio, 17 legenda (TrackType do Matroska)
  char idioma[8];     // "por", "eng"... empty when the file does not tag it
  char nome[48];      // Name, quando existe ("Forced", "SDH", "Full")
  char codec[24];     // CodecID ("S_TEXT/UTF8", "S_HDMV/PGS")
  int  forcado;       // FlagForced: so letreiros/falas em lingua estrangeira
  int  sdh;           // FlagHearingImpaired (#287): legenda para surdos
  int  canais;        // Audio > Channels (2, 6, 8); 0 when not given
  // Dolby Vision configuration record (BlockAdditionMapping dvcC/dvvC) of a
  // video track: the file's own word on profile and layers. dvPerfil 0 = none.
  int  dvPerfil, dvNivel, dvRpu, dvEl, dvBl, dvCompat;
  // Diagnostic for DV (203-dvrpu): what the TrackEntry brought, to separate "file
  // without dvcC" from "the probe did not see it". cpN = CodecPrivate bytes (hvcC),
  // hvccNal62 = the hvcC has an array of NAL type 62 (RPU), bamN/bamTipo = how many
  // BlockAdditionMappings and the BlockAddIDType of the last one ('dvcC' = 0x64766343),
  // nalTam = lengthSizeMinusOne+1 of the hvcC (0 without hvcC), entradaInteira = the
  // TrackEntry was read to the end (0 = stopped at an invalid element).
  long cpN;
  int  hvccNal62, bamN, nalTam, entradaInteira;
  unsigned long bamTipo;
} MkvFaixa;

// What the last probe (mkv_faixas_e_caps / mkv_faixas_do_trecho) saw. Static state,
// like the rest of this module: read on the same thread, right after.
typedef struct {
  long lidos;              // bytes do trecho varrido
  int  tracksAchado;       // o elemento Tracks apareceu no trecho
  int  tracksInteiro;      // ... e coube inteiro
  long tracksTam;          // tamanho declarado do Tracks
  // IN-BAND Dolby Vision RPU (HEVC NAL type 62) in the first frames of the first
  // Cluster, for files with DV in the stream but no dvcC in the header.
  int  rpu;                // 1 achou NAL 62; 0 quadro(s) inteiro(s) sem; -1 indeciso
  int  quadros;            // quadros de video inteiros varridos
  int  rpuTipo, rpuPerfil; // rpu_type and vdr_rpu_profile of the 1st RPU (-1 = not read)
  long long blocoIni, blocoFim; // video frame cut by the excerpt: absolute [ini, fim), -1 none
} MkvDiag;
const MkvDiag *mkv_diag(void);
// Scans only the data of ONE HEVC frame (with a size prefix of `nalTam` bytes):
// 1 = has NAL 62, 0 = does not, -1 = malformed frame. Pure.
int mkv_quadro_tem_rpu(const unsigned char *p, long n, int nalTam, int *rpuTipo, int *rpuPerfil);
// When the probe was undecided because the first video frame goes past the excerpt:
// ONE Range with the whole frame, if it is up to `teto` bytes. Updates mkv_diag().
// Returns the new diag->rpu. BLOCKS.
int mkv_rpu_alem(const char *url, int nalTam, long teto);

#define MKV_MAX_CAPS 64

// CHAPTER. It exists for after playback: without a marker, "when the credits start"
// is a guess, and a guess is off by minutes. Many releases carry a final chapter
// called "End Credits"/"Creditos": when it is there, it is the exact answer, free,
// in the header we already downloaded for the tracks.
typedef struct {
  double inicio;      // segundos desde o inicio do arquivo
  char   nome[64];    // ChapString, quando o arquivo nomeia
} MkvCap;

// Reads the header from `url` and fills `saida`. Returns how many tracks it found,
// 0 when it failed (not MKV, server without Range, header larger than the excerpt).
// BLOCKS: call from its own thread.
int mkv_faixas(const char *url, MkvFaixa *saida, int max);

// Same reading, ONE trip, also returning the chapters. `caps` may be NULL. The
// number of chapters comes out in `nCaps`.
//
// ONE TRIP IS THE POINT: the note at the top of mkv.c records that this reading
// happens with the video ALREADY PLAYING, on the same connection: a second 320 KB
// download to fetch chapters would cost exactly the stutter that note describes.
int mkv_faixas_e_caps(const char *url, MkvFaixa *saida, int max,
                      MkvCap *caps, int maxCaps, int *nCaps);

// WHAT THE LAST mkv_faixas_e_caps READ at the start of the file. "0 tracks" had two
// causes that the DV probe (video.c) treated the same way: the network brought
// nothing (a new try is worth it) and the file arrived and is NOT Matroska: a
// definitive answer. C9, 2.0.3: an MP4 without an extension in the URL took 3 new
// tries (3/8/20 s) with the DV screen stuck.
#define MKV_CONT_NADA  0   // nothing (or < 4 bytes) arrived: network, Range, timeout
#define MKV_CONT_MKV   1   // assinatura EBML 1A 45 DF A3
#define MKV_CONT_MP4   2   // caixa ISO-BMFF no byte 4 (ftyp, styp, moov, mdat, free, skip, wide)
#define MKV_CONT_TS    3   // MPEG-TS: 0x47 every 188 bytes (or M2TS, 192 with a 4-byte prefix)
#define MKV_CONT_TEXTO 4   // HTML/JSON: error page with 200, may pass through: a new try is worth it
#define MKV_CONT_OUTRO 5   // binary that is none of the above: also not Matroska
int mkv_contentor(const unsigned char *p, long n);   // puro
int mkv_ultimo_contentor(void);
// 1 when the container read ends the question "is it MKV?" without a new try.
int mkv_contentor_definitivo(int contentor);
const char *mkv_contentor_nome(int contentor);

// The SAME reading over an excerpt already in memory (the start of the file that the
// mkvass prefetch read before the video, #92 v1.4.7). No network. Returns 0 when the
// excerpt does not bring the WHOLE Tracks: then the caller goes to the network.
// Chapters only come if they fit in the excerpt.
int mkv_faixas_do_trecho(const unsigned char *buf, long n, MkvFaixa *saida, int max,
                         MkvCap *caps, int maxCaps, int *nCaps);

// Second of the chapter that IDENTIFIES ITSELF as credits by name, or 0. Does not
// guess by position: whoever knows the film's duration is the caller, and without it
// "last chapter" does not tell credits from a final scene.
double mkv_creditos_nomeados(const MkvCap *caps, int n);
// The start of the LAST chapter that is not a preview of the next episode ("Preview",
// "Next Episode"...), for video_creditos' positional rule; 0 with fewer than two
// chapters. 2.0.3: in anime the last chapter is the preview, not the ED.
double mkv_creditos_ultimo(const MkvCap *caps, int n);

// Chapters that the header excerpt did NOT bring (203-capitulos): if `cab` (the start
// of the file, already downloaded) brings the whole Chapters, returns them; otherwise
// follows the SeekHead with ONE Range and reads the whole element. Returns how many
// chapters; `status` (optional) receives -1 when no extra request was made (definitive
// result) or the HTTP of the extra request (0 = no response).
// BLOCKS: call from its own thread.
int mkv_capitulos_alem(const char *url, const unsigned char *cab, long cabN,
                       MkvCap *caps, int maxCaps, int *status);

// The Tracks that the probe did NOT reach (#483): a remux rebuilt (mkvpropedit) with a
// large Attachments, or the first Cluster in front, leaves Tracks outside the excerpt.
// Every subtitle comes out "codec=?" and the ASS track goes back to the TV's renderer:
// plain text, speech falling. When the header's SeekHead says where Tracks lives, ONE
// request fetches the whole element. Reads AFTER mkv_faixas_e_caps / mkv_faixas_do_trecho
// (uses the SeekHead they read); returns 0 without touching the network when the
// SeekHead does not point or Tracks already came whole. BLOCKS: call from its own thread.
int mkv_tracks_alem(const char *url, MkvFaixa *saida, int max, int *status);

// OPENING chapter by name ("Opening", "OP", "Intro", "Abertura"): [ini, fim) goes up to
// the start of the next chapter. 0 = none.
int mkv_intro_nomeada(const MkvCap *caps, int n, double *ini, double *fim);
// Start of the LAST chapter when it is a preview of the next episode ("Preview",
// "Next Episode"); 0 otherwise. Not the credits: it marks how far the credits go.
double mkv_previa_nomeada(const MkvCap *caps, int n);

// MATCHES the subtitles that the TV lists with the file's subtitle TrackEntries (#92).
//
// The `trackNum` of the LG's subtitleTrackInfo is NOT the Matroska TrackNumber. It is
// the ORDINAL of the track among the file's subtitles, counted from 0 in TrackEntry
// order: the same that Samsung's AVPlay calls track_num. MEASURED on C9 (webOS 4.5)
// on 22/09/2026, in an Erai-raws One Piece with 8 ASS subtitles: sourceInfo with
// trackNum 0..7, and the file's subtitles with TrackNumber 3..10 (1 is video, 2 is
// audio). TrackNumber 0 does not even exist in the format. Matching by TrackNumber, as
// video.c did, gave subtitle 0 to nobody, 1 to the VIDEO, 2 to the AUDIO, and from 3
// on each subtitle landed on the one three positions before it: that was the
// "Italian" of #92 showing English speech, and the "English" without the ASS tag
// falling into the TV's drawing, which flickers and eats half the speech.
//
// `tvNum[i]` is the trackNum of the i-th subtitle of the TV; `idxFx[i]` receives the
// index in `fx` of the matching TrackEntry, or -1. Returns the mode used:
//   MKV_CASA_ORDINAL  all trackNum fit in [0, file subtitles) and the two counts
//                     match: the measured case;
//   MKV_CASA_NUMERO   every trackNum is the TrackNumber of a subtitle in the file
//                     (the old reading; kept as a second try, never mixed with the
//                     first);
//   MKV_CASA_SEM_IMAGEM  the TV omitted the image subtitles (PGS/VobSub): the text
//                     ones match by count, either by the file's ordinal or
//                     renumbered among the text ones;
//   MKV_CASA_NADA     neither closes: nothing is matched. Wrong language is worse
//                     than no language, and wrong codec sends the wrong track to
//                     the overlay.
enum { MKV_CASA_NADA = 0, MKV_CASA_ORDINAL = 1, MKV_CASA_NUMERO = 2, MKV_CASA_SEM_IMAGEM = 3 };
int mkv_casar_legendas(const MkvFaixa *fx, int n, const int *tvNum, int nTv,
                       int *idxFx);

#endif
