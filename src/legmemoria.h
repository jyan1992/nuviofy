// THE SUBTITLE THE PERSON CHOSE BY HAND, remembered per profile (2.0.3).
//
// THE DEFECT: "a legenda que escolhi nao volta quando retomo o filme; se a pessoa usa legenda, ela tem que vir
// ligada no idioma que ela escolheu" (the subtitle I chose does not come back when I resume the film; if the
// person uses subtitles, it has to come on in the language they chose) (owner, TCL log). The automatic subtitle
// (#129, faixas.c) only looked at the preference in Settings or in the account (ling_legenda). Without it, the
// case of whoever never opened Settings and has no language on the account, the decision was NOTHING on the very
// first frame, silently, and the choice made by hand on the sheet stayed nowhere: only legauto_lembrar, which
// belongs to playback and only to the addon subtitle that AutoSync approved.
//
// WHAT IS STORED, in one file per profile (legmemoria-p<N>.txt, like fontepref-p<N>.txt and for the same reason:
// the mother's subtitle is not the child's):
//   - the LAST CHOICE: the language of the last subtitle chosen by hand, in any title, or "none" when the person
//     turned it off by hand;
//   - per TITLE: the exact track (embedded: track number + language; addon: the id of legendasui_id_addon) and its
//     language.
//
// THE ORDER OF THE DECISION (legmem_preferencia):
//   1. the SAME title with a stored choice: that one (the exact track if it still exists, otherwise its language;
//      "none" = none). It is the most recent and most specific decision the person made about THIS title.
//   2. the language of Settings or of the account, when it is a real language.
//   3. the last choice made by hand, in another title.
//   4. nothing (the behavior from before).
// The #287 rule (audio already in the subtitle's language = only the "so a forcada" one) still applies to what comes
// out of here: whoever decides the track by language is ling_legenda_auto_tipo, the same. EXCEPT in step 1 when the
// choice was a WHOLE subtitle (#383): whoever turned on the English subtitle on an English series wants the whole
// one in the next episode, not "so a forcada".
//
// ONLY THE MANUAL CHOICE IS STORED. What the automatic one turns on and what AutoSync swaps do not become a choice:
// otherwise the app's first decision would perpetuate itself as if the person had made it.
#ifndef NV_LEGMEMORIA_H
#define NV_LEGMEMORIA_H

// 150 titulos x ~170 bytes = ~25 KB, estatico. Cheia, sai a mais antiga.
#define LEGMEM_MAX 150

typedef struct {
  char titulo[64];    // the TITLE's imdb (without ":season:episode") or the name
  char idioma[16];    // normalized code ("pt", "pob", "en"), "none", or "" (track with no label)
  char tipo;          // 'e' embutida, 'a' addon, 0 = nenhuma
  int  numero;        // embutida: VideoFaixa.numero
  char id[24];        // addon: legendasui_id_addon; embutida: "c" inteira, "f" forcada/letreiros, "" antiga/desconhecida
  char nome[48];      // for the log only (track label / provider)
  long long quandoS;
} LegMem;

// Where the preference that legmem_preferencia returned came from.
#define LEGMEM_DE_NADA    0
#define LEGMEM_DE_TITULO  1
#define LEGMEM_DE_AJUSTE  2
#define LEGMEM_DE_ULTIMA  3

// Perfil corrente (perfis.c). Solta a tabela; relida na proxima consulta.
void legmem_definir_perfil(int perfil);
// Deletes from the device, for all profiles (sync_esquecer_usuario).
void legmem_esquecer(void);

// "tt1234567:2:4" -> "tt1234567": a serie inteira segue a mesma legenda.
void legmem_id_titulo(const char *id, char *dst, unsigned tam);

// Stores the MANUAL choice and saves. `e->titulo` may come with an episode. With a known language (or "none") it
// also becomes the last choice.
void legmem_guardar(const LegMem *e);

const char   *legmem_ultima(void);                 // "" | "none" | codigo
const LegMem *legmem_do_titulo(const char *titulo); // NULL = sem escolha guardada

// The preference in force for this title (see the order above). `ajuste` = ling_legenda(). Pure.
const char *legmem_preferencia(const char *ajuste, const LegMem *doTitulo,
                               const char *ultima, int *origem);

// The EXACT TRACK of the stored choice in the list of now, or -1. Index in the combined list (embedded, then addons),
// like ling_legenda_auto. Pure.
//   embedded: same number and same language (ling_casa); a track with no label on both sides matches by number and name.
//   addon:    same id (provider + url).
int legmem_exata(const LegMem *m,
                 const int *numeros, const char *const *idiomas, const char *const *nomes, int nEmb,
                 const char *const *idsAdd, int nAdd);
#endif
