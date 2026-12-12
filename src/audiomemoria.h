// THE AUDIO TRACK CHOSEN BY HAND, remembered per profile.
//
// THE DEFECT: anime with dual audio (English dub and Japanese) in the same source,
// same bingeGroup episode after episode, and the person switched to Japanese by hand
// on EVERY episode. audioescolha.c already holds the choice for the whole series,
// but only in memory: closing the app, or opening another title in the middle,
// went back to the preferred language (English) and the dub.
//
// The official NuvioTV saves the choice per profile and per contentId (the series):
// TrackPreferenceDataStore, audio_lang/audio_name/audio_track_id, applied to every
// episode by findMatchingTrackIndex (exact track, then name+language, then
// language). Here it is the same, with one deliberate difference: the exact track
// (number) only counts with the SAME bingeGroup in which it was chosen; a track
// number from another release means nothing. Outside it, the usual resemblance
// applies (audioescolha.c: language, label, codec, channels).
//
// One file per profile (audiomemoria-p<N>.txt, like legmemoria-p<N>.txt and
// fontepref-p<N>.txt): one person's Japanese is not another's. Connected to
// audioescolha.c through audioesc_definir_memoria (app.c).
#ifndef NV_AUDIOMEMORIA_H
#define NV_AUDIOMEMORIA_H
#include "audioescolha.h"

// 150 titulos x ~300 bytes = ~45 KB, estatico. Cheia, sai a mais antiga.
#define AUDIOMEM_MAX 150

// Current profile (perfis.c). Releases the table (reread on the next query) and the
// session choice (audioesc_soltar): the previous profile's choice does not apply here.
void audiomem_definir_perfil(int perfil);
// Deletes from the device, for all profiles (sync_esquecer_usuario).
void audiomem_esquecer(void);

// The saved choice for this title, or NULL. "tt123:2:4" counts for the series tt123.
const AudioLembrada *audiomem_ler(const char *titulo);
// Saves (replaces) the choice for this title and writes the profile's file.
void audiomem_gravar(const char *titulo, const AudioLembrada *m);
#endif
