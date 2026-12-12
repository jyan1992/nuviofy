// Codec and channels of the audio track as TEXT ("E-AC-3 5.1", "TrueHD 7.1 Atmos",
// "DTS-HD MA 5.1"), #293. Pure code, no state: the player and the Audio sheet call it when the
// track changes, never per frame, and the Mac test exercises the whole table.
#ifndef NV_AUDIOINFO_H
#define NV_AUDIOINFO_H
#include <stddef.h>

// Friendly codec name from ANY of the spellings the platforms deliver: the Matroska CodecID
// ("A_EAC3", "A_DTS/LOSSLESS"), the LG uMS name ("EAC3", "TRUEHD"), the FFmpeg name
// ("eac3", "pcm_s16le") and the ExoPlayer mime ("audio/eac3-joc", "audio/vnd.dts.hd"). "" when
// it is not known: the caller hides it instead of guessing.
const char *audioinfo_codec(const char *codec);

// "2.0", "5.1", "7.1" (and "1.0", "3.0", "4.0", "5.0", "6.1", "9.1") from the channel count;
// "" for 0 or a strange number.
const char *audioinfo_canais(int canais);

// 1 if the codec is Atmos on its own (mime "audio/eac3-joc").
int audioinfo_codec_atmos(const char *codec);

// "<codec> <channels>[ Atmos]". `atmos` adds to what the codec already says. Returns the
// length written; 0 (and out empty) when the codec is unknown.
int audioinfo_texto(const char *codec, int canais, int atmos, char *out, size_t n);

#endif
