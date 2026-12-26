// THE ORDER IN WHICH THE AUDIO IS CHOSEN ON ITS OWN (owner, 15/10/2026), on all targets:
//   1. the track the person chose by hand on this title (the film, or the whole series: the other
//      episodes too; source switch, reconnection, resume, going back and forth to the converted one).
//      Stored per profile (audiomemoria.h), like the official NuvioTV (TrackPreferenceDataStore, by
//      contentId): closing the app or opening another title in between does not lose it. With the
//      SAME bingeGroup of the source where it was chosen (the same release, the same track layout),
//      the exact track by number counts; on another source, the language/label/codec/channels match;
//   2. the preferred audio language (ling_audio);
//   3. the second audio language (ling_audio2);
//   4. the title's original language (ling_original, from TMDB);
//   5. nothing: it stays with the one the file/player chose.
// In each language (2-4), a track that is not DTS/TrueHD wins; DTS/TrueHD only when it is the only
// one in that language. On Android (the player's FFmpeg decodes everything) there is no such rule:
// the target sets dts = 0 and the first track of the language counts. A track that the target cannot
// play (`pode` = 0: DTS/TrueHD in the .wgt, or in the .tpk with conversion off) does not get in.
// Whoever plays the chosen one (converter or not) is the target.
#ifndef NV_AUDIOESCOLHA_H
#define NV_AUDIOESCOLHA_H

typedef struct {
  const char *idioma;   // "en"; "" sem etiqueta
  const char *codec;    // qualquer grafia (audioinfo_codec): "A_DTS", "eac3", "audio/ac3"
  const char *rotulo;   // o da lista ("Ingles · DTS-HD MA 5.1")
  int canais;           // 0 = unknown
  int dts;              // DTS ou TrueHD/MLP (audioesc_dts_truehd)
  int pode;             // the target plays (or converts) this track
  int numero;           // audio memory identity; -1 = unknown (no exact track)
  // Casa (17/12/2026): what the container says about the track, when the target knows it (0 = not
  // known; targets memset the array). A commentary track never wins a language on its own (the label
  // and `rotulo` are also checked by audioesc_eh_comentario); between tracks of the same language and
  // the same DTS class, the one the file marks as default wins over the file's order.
  int comentario;
  int predefinita;
} AudioCand;

// Where the choice came from (for the log).
enum { AUDIOESC_NADA = 0, AUDIOESC_LEMBRADA, AUDIOESC_PREF1, AUDIOESC_PREF2, AUDIOESC_ORIGINAL,
       AUDIOESC_INGLES };   // Casa (2026-12-18): English when the original is known and missing
const char *audioesc_origem_nome(int origem);

// 1 when the codec/label is DTS (any variant) or TrueHD/MLP.
int audioesc_dts_truehd(const char *codec, const char *rotulo);
// Casa (17/12/2026): 1 when a track name/label says commentary ("Commentary", "Director's comments",
// "Commento", "Kommentar"), case ignored.
int audioesc_eh_comentario(const char *texto);

// The remembered choice. `binge` is the bingeGroup of the source where the person made it ("" = the
// source did not declare one: there is never an exact track) and `numero` the audio memory identity
// at that source (video_audio_numero_memoria).
typedef struct {
  char idioma[16], codec[24], rotulo[48];
  int canais;
  int numero;
  char binge[128];
} AudioLembrada;

// The title open now (imdb of the series or film, or the name). Another title forgets the session's
// choice and reads its stored one (audiomemoria.h); the same one keeps it.
void audioesc_titulo(const char *chave);
// The person chose this track by hand (audio sheet): it holds until another title.
void audioesc_lembrar(const char *idioma, const char *codec, const char *rotulo, int canais);
// The same with the exact track: `numero` (audio memory identity) at this source,
// cujo bingeGroup vem de audioesc_fonte_binge. Grava no perfil.
void audioesc_lembrar_faixa(const char *idioma, const char *codec, const char *rotulo, int canais,
                            int numero);
// Is there a remembered choice for the current title?
int  audioesc_tem_lembrada(void);
// The remembered choice for the current title, or NULL.
const AudioLembrada *audioesc_lembrada(void);

// The bingeGroup of the source that is playing ("" = not declared; NULL = none). app.c copies it on
// every source switch, on the app thread: the audio choice runs on the Kotlin thread (Android) and
// cannot read the source list from there.
void audioesc_fonte_binge(const char *binge);
// Where the choice is stored (app.c wires up audiomemoria.h). `ler` returns the title's one (key of
// audioesc_titulo) or NULL; `gravar` stores a new choice. Without both (tests, targets without disk)
// the choice lives only in the session.
void audioesc_definir_memoria(const AudioLembrada *(*ler)(const char *titulo),
                              void (*gravar)(const char *titulo, const AudioLembrada *m));
// Releases the session's choice without storing anything (profile switch: the previous profile's one
// does not apply; the next opening reads the new profile's).
void audioesc_soltar(void);

// The index chosen among `c[0..n)`, or -1 (do not touch). `origem` (optional) says the step. Uses the
// remembered choice and the preferences in force.
int audioesc_escolher(const AudioCand *c, int n, int *origem);

// The same, pure, with everything explicit (test). `lembrada` may be NULL; empty or repeated prefs are
// skipped. Without a bingeGroup (escolher_com) there is no exact track; with `binge` equal to the
// remembered one, the track with the same number (and the same language, when both have a label)
// beats the match.
int audioesc_escolher_com(const AudioCand *c, int n, const AudioLembrada *lembrada,
                          const char *pref1, const char *pref2, const char *original, int *origem);
int audioesc_escolher_binge(const AudioCand *c, int n, const AudioLembrada *lembrada, const char *binge,
                            const char *pref1, const char *pref2, const char *original, int *origem);
#endif
