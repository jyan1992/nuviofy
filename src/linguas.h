// MEDIA LANGUAGES: readable name, variant-tolerant comparison, and the person's audio/subtitle preference.
//
// WHY THIS EXISTS. The port was born with the languages HARD-CODED: addons.c had two lists ("pob","pt-br",...
// and "eng","en",...) and a comment saying "the user explicitly asked for these two groups". Every subtitle that
// was not Portuguese or English was DISCARDED silently. That worked for one household; for whoever installs the
// package and speaks Spanish, it means opening the player and finding no subtitle at all, with no explanation.
//
// WHERE THE PREFERENCE COMES FROM, in this order:
//   1. This TV's Ajustes, when the person explicitly chose.
//   2. The ACCOUNT. The settings blob carries, under `player_settings`:
//        subtitle_preferred_language, subtitle_secondary_language,
//        preferred_audio_language, secondary_preferred_audio_language
//      MEASURED in the web app (profileSettingsSyncService.js:1066). The values are lowercase ISO codes ("en",
//      "pt"), plus the sentinels "none"/"off" for subtitles and "DEVICE"/"DEFAULT"/"ORIGINAL" for audio.
//   3. NOTHING. Here is the rule that matters: without a preference, NOTHING IS FILTERED. Showing everything is
//      the honest answer to "I do not know what you want"; a guessed filter hides the subtitle the person was
//      looking for, and they have no way to know a filter happened. (This holds for ling_casa. The ADDONS'
//      subtitle list is another rule: chosen language + English, see addons.c.)
#ifndef NV_LINGUAS_H
#define NV_LINGUAS_H

// Name for the screen ("pob" -> "Português (BR)"). With no match, it returns the code in UPPERCASE, which at
// least identifies it.
const char *ling_nome(const char *codigo);

// SIGNS-ONLY TRACK: "Signs", "Songs", "Signs & Songs", "Forced" in the name, or the Matroska FlagForced. It
// translates signs and songs, not the dialogue: picked by mistake, it looks like "the subtitle vanishes in the
// middle of the scene".
int ling_letreiro(const char *nome, int forcado);

// SUBTITLE TYPE (#287): what the list shows next to "Embutida" and what the automatic choice weighs. `nome` is the
// track's Name (MKV) or the player's label; `forcado` is FlagForced / SELECTION_FLAG_FORCED; `sdh` is
// FlagHearingImpaired / ROLE_FLAG_DESCRIBES_MUSIC_AND_SOUND.
//   FORCADA   = only the foreign-language speech (flag or "Forced" in the name)
//   LETREIROS = "Signs", "Songs", "Signs & Songs" (signs and songs)
//   SDH       = for the deaf ("SDH", "CC", "Hearing Impaired")
//   COMPLETA  = the name says it ("Full", "Complete", "Dialogue")
// ling_letreiro(n, f) == (type FORCADA or LETREIROS), always.
#define LING_LEG_COMUM     0
#define LING_LEG_FORCADA   1
#define LING_LEG_LETREIROS 2
#define LING_LEG_SDH       3
#define LING_LEG_COMPLETA  4
int ling_tipo_legenda(const char *nome, int forcado, int sdh);
// Short label of the type, still in Portuguese (to pass through i18n). NULL in the COMMON case.
const char *ling_tipo_legenda_rotulo(int tipo);

// Language that the track NAME says in full ("Português", "English", "Español", "Brazilian Portuguese"). NULL when
// the name does not cite a language, or cites two from different families: then there is no way to know which one
// applies, and guessing is worse than keeping the file's label.
const char *ling_do_nome(const char *nome);

// Does the code match the preference? It tolerates variants and both ISO families: asking for "pt" accepts "por",
// "pob", "pt-BR", "ptb". An empty preference matches EVERYTHING: it is the no-filter mode.
int ling_casa(const char *codigo, const char *pref);
void ling_normalizar(const char *raw, char *out, unsigned tam);
const char *ling_selo(const char *cod);
int ling_afinidade(const char *cod, const char *pref);

// Preferences in effect. They return "" when there is no preference (no filter), and "none" when the person
// explicitly asked for NO subtitle.
const char *ling_legenda(void);
const char *ling_legenda2(void);
const char *ling_audio(void);
// Segundo idioma de audio (audioescolha.h): ling_legenda2, a mesma regra.
const char *ling_audio2(void);

// Optional source-sheet audio filter. Explicit audio language wins; otherwise
// use the resolved interface/device language supplied by the caller. "All"
// stays unfiltered and local "Original" still resolves only from this title.
// This does not change playback's automatic track-selection preferences.
const char *ling_audio_fonte(const char *padrao);

// Only the ACCOUNT part, without the local choice on top (for the log, #378).
const char *ling_conta_legenda_valor(void);
const char *ling_conta_legenda2_valor(void);
const char *ling_conta_audio_valor(void);
const char *ling_conta_audio2_valor(void);

// Coming from the ACCOUNT (settings blob). They do not overwrite a local choice.
void ling_conta_legenda(const char *v);
void ling_conta_legenda2(const char *v);
void ling_conta_audio(const char *v);
void ling_conta_audio2(const char *v);

// Coming from this TV's Ajustes. "" goes back to following the account.
void ling_local_legenda(const char *v);
// Second subtitle language chosen on THIS TV (F04). "" = follow the account.
void ling_local_legenda2(const char *v);
void ling_local_audio(const char *v);
void ling_local_audio2(const char *v);   // "" = segue a conta

// Fixed list offered in Ajustes. Index 0 is "follow the account" and 1 is "no filter"; from 2 onward they are ISO codes.
//
// ORIGINAL LANGUAGE OF THE OPEN TITLE. Whoever opens a title reports which one it is (it comes from extras_idioma_original,
// which reads TMDB's `original_language`); the "Original" option of the Ajustes screen resolves to it.
//
// Without a report, or with an empty one, "Original" behaves like "do not switch tracks", which is what the app always
// did. Guessing a language would be worse: the person would hear a dub without knowing the app had chosen it.
void        ling_definir_original(const char *cod);
const char *ling_original(void);

// Index of "Original do titulo" within the list of options. It is FIXED, not the last one: ajustes.txt stores an index,
// not a code, so moving the "~" changes the language of whoever already has a saved setting, and inserting in the middle
// reinterprets the file (see the note in linguas.c). New languages go AFTER it.
#define LING_OPC_ORIGINAL 30
int         ling_opcao_n(void);
const char *ling_opcao_codigo(int i);   // "" for the account, "*" for no filter

// SUBTITLE THAT TURNS ITSELF ON when the video starts (#129).
//
// Before this, the subtitle preference only FILTERED and sorted the list of addon subtitles: nothing was turned on, embedded
// or external. "I chose English and the film does not open with English subtitles" was the code's behaviour, not a recording
// defect; from the couch, both look the same.
//
// This is only the DECISION, with no video and no network, so the test can reach it. Whoever calls it (faixas.c) says what is
// already known: the language of each embedded track ("" when the file does not label it, or the MKV probe has not come back
// yet), and of each addon subtitle, and whether each list is already CLOSED (it will not change any more). It returns the index
// in the combined list of the track sheet (embedded first, then the addon ones), or one of the two marks below.
#define LING_AUTO_ESPERA (-2)   // one that matches may still appear
#define LING_AUTO_NADA   (-1)   // nothing to turn on: stays as the file opened
int ling_legenda_auto(const char *pref,
                      const char *const *emb, int nEmb, int embFechado,
                      const char *const *add, int nAdd, int addFechado);

// The SAME decision, knowing the TYPE of each embedded one (#287) and the language of the AUDIO that is playing. `tipoEmb` =
// LING_LEG_* per track (NULL = all common); `audio` = language of the current audio track ("" = not known).
//   - `forcadaAuto` on and audio in the subtitle's language: the person understands the dialogue and only needs the foreign
//     speech and signs. It turns on the FORCADA (or, without one, the LETREIROS one) of that language; with none, NOTHING.
//     Never the addon one.
//   - otherwise: the full subtitle. Forced and signs-only never turn on as the main one; among those that serve, SDH only
//     if there is no other.
int ling_legenda_auto_tipo(const char *pref, const char *audio, int forcadaAuto,
                           const char *const *emb, const int *tipoEmb, int nEmb, int embFechado,
                           const char *const *add, int nAdd, int addFechado);

#endif
