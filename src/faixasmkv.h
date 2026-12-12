// Track labels from the MKV header, for the player that only knows the language
// (#206, Samsung .tpk).
//
// Tizen.Multimedia.Player (tizen-tpk/Video.cs) gives per track only the
// GetLanguageCode: neither the TrackEntry's Name, nor FlagForced, nor the channels.
// The .wgt shows "forced" because video_tizen.c reads the MKV and puts the Name in
// the label; the .tpk did not read it. This module is the rule, with no network and
// no state, so the Mac test can exercise what the TV draws.
//
// MATCH BY ORDINAL WITHIN THE TYPE, with the same guard as video_tizen.c: it applies
// when the COUNT matches between the player and the file. Since #269 there are two
// more outputs, both measured in the .tpk log: without the image subtitles (PGS/VobSub,
// which the player does not list) and, when the player lists FEWER, from the start
// if the languages agree. Beyond that, a wrong label is worse than "Audio 1": it
// stays as it came.
#ifndef NV_FAIXASMKV_H
#define NV_FAIXASMKV_H

#include "video.h"
#include "mkv.h"

// Rewrites the language/label/title of `aud` and `leg` with the TrackEntry of `fx`.
// Does not touch `numero` (the player chooses the track). #269: the matched subtitle
// also gains `codec` (CodecID) and `ordinalMkv` = its position among the subtitle
// TrackEntry of the FILE (counting the image ones the player hides), the ordinal
// that mkvass_iniciar_ordinal expects. A subtitle without a pair keeps what it had.
// Returns how many tracks changed their label.
int faixasmkv_aplicar(VideoFaixa *aud, int nAud, VideoFaixa *leg, int nLeg,
                      const MkvFaixa *fx, int n);

// Fallback de listas diferentes: apenas idiomas unicos, indices em fx ou -1.
int faixasmkv_legendas_por_idioma(const VideoFaixa *leg, int nLeg,
                                 const MkvFaixa *fx, int n, int *mapa);

// The match "without image subtitles" (MKV_CASA_SEM_IMAGEM) only checks the count:
// a TV that hides a text track and SHOWS a PGS would match wrongly in silence. With
// the language on both sides (tpk, Tizen), it requires them to agree; an empty or
// "und" on one side does not contradict. `idx[i]` = index in `fx` of the TV's track
// `i` (or -1). 0 when any contradicts.
int faixasmkv_idiomas_coerentes(const VideoFaixa *leg, int nLeg, const MkvFaixa *fx, const int *idx);

// "2.0", "5.1", "7.1" or "" (same table as sourceInfo on LG, video.c).
const char *faixasmkv_canais(int canais);

// Short name of the audio CodecID ("A_EAC3" -> "E-AC3", "A_AAC/MPEG4/LC" -> "AAC");
// "" when unknown. It goes in the audio track's label (#269).
const char *faixasmkv_codec(const char *codecId);

// #269: is this subtitle track's CodecID drawn by the app's overlay, read from the
// MKV by mkvass, rather than by the TV player? ASS/SSA always (#92).
// Plain text (S_TEXT/UTF8 = SRT, S_TEXT/WEBVTT) only when `textoSimples`: LG and
// .tpk (#421); Android gets text from Media3.
// Image (PGS/VobSub) does not go here: faixasmkv_imagem_overlay.
int faixasmkv_overlay(const char *codecId, int textoSimples);

// Image subtitle that the app decodes and draws (PGS) instead of the player.
int faixasmkv_imagem_overlay(const char *codecId);
int faixasmkv_tem_imagem(const MkvFaixa *fx, int n);
// Appends to the end of `leg` (of `nLeg` entries, up to `max`) the file's image
// tracks that the player does not list, with number -1 (no track in the player) and
// the file's ordinalMkv. Idempotent. Returns the new `nLeg`.
int faixasmkv_acrescentar_imagem(VideoFaixa *leg, int nLeg, int max, const MkvFaixa *fx, int n);

// Append omitted ASS/SSA/SRT/WebVTT tracks for the LG overlay. Native entries
// stay unchanged; recovered entries have unique negative numbers. Idempotent.
int faixasmkv_acrescentar_texto(VideoFaixa *leg, int nLeg, int max, const MkvFaixa *fx, int n);

#endif
