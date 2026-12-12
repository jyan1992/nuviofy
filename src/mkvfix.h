// SEEK ON AN MKV WHOSE INDEX THE TV CANNOT FIND (owner, 16/10/2026, logs 21 and 24).
//
// Baka and Test [KH] S1-01: every seek (and Resume) came back "Failed to set play position : InvalidState" and the video
// stayed where it was. The other episodes of the same pack sought normally. What only this file has: the SeekHead at the start
// is 17 bytes and has ONE entry, which points to a SECOND SeekHead at the end of the file, and it is that second one that says
// where the Cues (the seek index) are. It is what mkvpropedit leaves when it edits a file and there is not enough room at the
// start. The Samsung player does not follow the second SeekHead: it thinks there is no index and refuses every seek.
//
// THE FIX, WITHOUT A CONVERTER: a server on 127.0.0.1 passes the player's Ranges through to the real link (the same file, byte
// for byte) and swaps only the region of the SeekHead at the start, plus the Void right behind it (70 bytes in the real case),
// for a SeekHead that lists the Cues DIRECTLY (and keeps the entry for the second one, whichever fits), completed by a Void of
// the same size. No offset of the file changes.
//
// When: video_tpk.c probes the link the player received (2-3 small Ranges) when the player is ready. Only the FIRST SEEK of a file
// that needs it reopens through the server, already at the target (the same path as the CDN link swap); a normal file never goes
// through here. If the CDN link has expired, the server asks the origin link again and carries on.
//
// TEXT SUBTITLES HIDDEN FROM THE TV (owner, 20/10/2026, S01E03 Itsuki Gang).
//
// Tizen.Multimedia.Player ALWAYS decodes the MKV's default subtitle track, even with the app drawing the subtitle (the .tpk has no
// way to switch off the native subtitle: "legenda nativa desligada" only stopped writing the track). On a giant vector-drawing ASS
// event (a \p1 of 71 KB with \move, at 22:15.08, in both tracks of the file; the rest of the episode does not exceed 640 bytes per
// event) the TV player freezes entirely: the clock stops for about 2 s afterwards, GetPlayPosition takes 5 s and the app reports
// "conexao caiu". The whole season, always on the same frame, with subtitles off or external. AVPlay (other apps, NuvioTVSmart)
// silences the TV's subtitle engine and gets through.
//
// THE FIX: the same local server serves the file byte for byte, but the TrackType of each text subtitle becomes "control" (0x11 ->
// 0x20: one byte, same size, no offset changes). The TV does not create the track and ignores its blocks; the app keeps reading and
// drawing the subtitle through the original link (mkvass). Only files with an ASS/SSA track go through here.
// Measured on the S01E03 cut (owner, 20/10): GStreamer (the base of the Tizen native player) and FFmpeg deliver video and audio
// identical to the original, byte for byte. Replacing the whole TrackEntry with a Void does NOT work: FFmpeg reports "Invalid track
// number" and throws away the rest of the Cluster (half the video).
//
// Never goes to the log: link, headers, token.
#ifndef NV_MKVFIX_H
#define NV_MKVFIX_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

enum {
  MKVFIX_NADA = 0,      // nada sondado
  MKVFIX_SONDANDO,      // lendo o cabecalho
  MKVFIX_NORMAL,        // the SeekHead at the start already lists the Cues (or it is not MKV)
  MKVFIX_PRECISA,       // so o segundo SeekHead lista o Cues: o servidor conserta
  MKVFIX_SEM_INDICE,    // no Cues found: nothing to fix
  MKVFIX_FALHOU         // rede / Range recusado
};

// ---- puro (testes) --------------------------------------------------------
#define MKVFIX_ENTRADAS 16
typedef struct {
  int64_t segIni;        // start of the Segment data (absolute)
  int64_t regiao;        // start of the 1st SeekHead (absolute); -1 = none
  int regiaoN;           // bytes of the SeekHead + the Void right after it
  int n;                 // entradas do 1o SeekHead
  uint32_t id[MKVFIX_ENTRADAS];
  int64_t pos[MKVFIX_ENTRADAS];   // relative to the Segment, as in the file
} MkvfixCab;
// The start of the file (n bytes). 1 = Matroska with the Segment's first element read.
int  mkvfix_ler_inicio(const unsigned char *b, long n, MkvfixCab *c);
// A whole SeekHead element (header included) in `b`: its entries. Returns how many, or -1 if it is not a SeekHead / is cut.
int  mkvfix_ler_seekhead(const unsigned char *b, long n, uint32_t *id, int64_t *pos, int max);
// Position (relative) of `alvo` among the entries, or -1.
int64_t mkvfix_entrada(const uint32_t *id, const int64_t *pos, int n, uint32_t alvo);
// Builds exactly `len` bytes: a SeekHead with the entries in the given order (those that fit; repeated ids are left out) and a Void
// for the rest. Returns how many entries got in (0 = not even the first one fit).
int  mkvfix_montar(const uint32_t *id, const int64_t *pos, int n, unsigned char *out, int len);
// The whole Tracks element (header included) in `b`. When there is at least one ASS/SSA subtitle, returns how many TEXT subtitles
// (S_TEXT/*, S_ASS, S_SSA) to hide and, in `off`, the position (relative to `b`) of the VALUE byte of each one's TrackType (today
// 0x11; the server sends 0x20). 0 = nothing to hide; -1 = not Tracks / is cut.
#define MKVFIX_TIPO_LEGENDA  0x11
#define MKVFIX_TIPO_ESCONDIDA 0x20
#define MKVFIX_OCULTAS 16
int  mkvfix_legendas_texto(const unsigned char *b, long n, int64_t *off, int max);
// Absolute position of the Tracks from the start of the file already read (via the SeekHead or the top-level elements within `n`);
// -1 if not found.
int64_t mkvfix_tracks_pos(const unsigned char *b, long n, const MkvfixCab *c);

// 1 = the source's "Nome: valor\n" list has some header that the TV player cannot send: any beyond User-Agent and Cookie (Video.cs,
// only these two become properties of Tizen.Multimedia.Player). Pure, testable.
static inline int mkvfix_cab_fora_da_tv(const char *cab) {
  const char *p = cab;
  while (p && *p) {
    size_t n = strcspn(p, "\r\n");
    if (n && strncasecmp(p, "User-Agent:", 11) && strncasecmp(p, "Cookie:", 7)) return 1;
    p += n; while (*p == '\r' || *p == '\n') p++;
  }
  return 0;
}

// ---- the server (the app's thread) ----------------------------------------------
// Probes `url` (the link the player played) on a thread. `origem` (may be NULL or the same) is where to ask for a new link if the
// CDN one expires. Replaces the previous session (cancels its connections).
void mkvfix_sondar(const char *url, const char *cabecalhos, const char *origem);
// #648: the TV player only sends User-Agent and Cookie; a source whose addon requires another header (Referer, Origin, Authorization)
// asks the server for the same probe, marked as a pure byte relay (curl sends the headers).
void mkvfix_sondar_relay(const char *url, const char *cabecalhos, const char *origem);
// 1 = the current session is a header relay (mkvfix_sondar_relay) already servable: the file must play through the server (mkvfix_url)
// from the opening.
int  mkvfix_relay(void);
// Selected-file refresh identity is copied before the probe thread starts.
void mkvfix_sondar_arquivo(const char *url, const char *cabecalhos, int usenet, int item, int file);
int  mkvfix_estado(void);
// Text subtitles the current session hides from the TV (0 = none, or still probing). > 0: the file must play through the server
// (mkvfix_url) from the opening.
int  mkvfix_ocultas(void);
// The local address of the fixed file (starts the server the first time). 0 if the current session is neither MKVFIX_PRECISA nor
// hiding subtitles, or the server did not start.
int  mkvfix_url(char *out, size_t n);
int  mkvfix_e_url(const char *url);
// End of the video: cancels the session and its connections (the server stays up).
void mkvfix_parar(void);

#endif
