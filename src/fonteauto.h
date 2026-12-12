// THE AUTOMATIC SOURCE QUEUE AND THE ONE-AT-A-TIME VERIFICATION (issue #130).
//
// The report: "after playing Special Ops: Lioness once, the TorBox panel shows 6
// different Lioness files loaded". It was not the player: it was the stream
// verification in streams.c, which checked the candidates IN PARALLEL (4 threads,
// up to 8 candidates). Checking a debrid source is not just asking: the GET with
// Range on the AIOStreams link makes AIOStreams add the torrent to TorBox, and our
// own resolver (debrid.c) does createtorrent. Each candidate checked becomes a file
// on the panel and a call against the month's quota, even those that would never
// be played, because the first one already served.
//
// Only the RULE lives here, no network, no SDL and no stream list: who builds the
// queue and in what order, and the guarantee that the verification stops at the
// first one that serves. streams.c connects this to the network; tests/fonteauto.c
// counts the URLs touched with no network at all.
#ifndef NV_FONTEAUTO_H
#define NV_FONTEAUTO_H

// The two modes of "Automatic source" in Settings. The INDEX is the one stored in
// ajustes.txt (fonteAutoLocal): do not reorder.
//   BEST     = the owner's scoring rule (MP4 4K DV > 4K > DV > height), checking in
//              series until one that serves is found.
//   FIRST    = the first one on the list, in the ORDER THE ADDON SENT, and only it.
//              It is Nuvio's "Auto-play first source": whoever filters and sorts in
//              AIOStreams has already decided, and checking the others only spends quota.
enum { FONTEAUTO_MELHOR = 0, FONTEAUTO_PRIMEIRA = 1 };

// Fills `fila` (capacity `max`) with the candidates in the order they should be
// tried, and returns how many went in.
//   total      size of the stream list
//   preferida  index remembered by fontepref (-1 = none); goes in FIRST
//   pontos     score of each source (BEST mode); NULL = all equal
//   acimaTeto  1 = source above "Maximum quality" (FIRST mode: goes to the end,
//              without leaving the queue); NULL = none
//   excluida   1 = already failed in this list, does not go in; NULL = none
// On a score tie the one with the LOWER index stays, which is the addon's order.
int fonteauto_fila(int modo, int total, int preferida, const long *pontos,
                   const unsigned char *acimaTeto, const unsigned char *excluida,
                   int max, int *fila);
// THE SAME QUEUE IN GROUPS (#202, fonteregra.h): `grupo` of each source,
// 0..FONTEAUTO_GRUPOS-1 in the order the groups go in (0 = allowed add-on that
// matches the regex; then those that fail 1, 2... conditions; then "the others"
// the same way), -1 = never goes in. Within each group the mode's rule applies,
// same as always. NULL = all in group 0 (fonteauto_fila). The remembered one stays
// in front of everything: it is the person's choice for this title.
#define FONTEAUTO_GRUPOS 16   // 2 x (FR_FALTAS_MAX + 1)
int fonteauto_fila_g(int modo, int total, int preferida, const long *pontos,
                     const unsigned char *acimaTeto, const unsigned char *excluida,
                     const signed char *grupo, int max, int *fila);

// THE SAME QUEUE WITH THE ORDER OF THE ADD-ONS (fonteregra.h). `rank` = position of
// each source's add-on in the order (FR_ORDEM_SEM = outside it); NULL = no order.
// ordemUso: FR_ORDEM_NAO = the usual queue; FR_ORDEM_DESEMPATE = within the same
// quality band (score / FONTEAUTO_FAIXA) and the same group, the add-on earlier in
// the order wins; FR_ORDEM_ESTRITA = within the group, the sources inside the
// ceiling of the earlier add-on in the order all come before those of the next one
// (and the ones above the ceiling after all the inside ones).
#define FONTEAUTO_FAIXA 10000
int fonteauto_fila_o(int modo, int total, int preferida, const long *pontos,
                     const unsigned char *acimaTeto, const unsigned char *excluida,
                     const signed char *grupo, const int *rank, int ordemUso,
                     int max, int *fila);

// How many candidates the mode may check in one choice. FIRST = 1 always: the
// guarantee of #130 is that only the source that will be played is played.
int fonteauto_tentativas(int modo, int pedidas);

// Checks the queue IN SERIES and STOPS at the first one that serves: verificar() is
// never called for a candidate after another one has served. *tocadas (if not
// NULL) receives how many were checked; falhou(), if not NULL, is called for each
// one that did not serve (streams.c removes it from the queue of the current list,
// and the next choice does not check it again). Returns the index or -1.
typedef int  (*FonteVerificar)(int indice, void *u);
typedef void (*FonteFalhou)(int indice, void *u);
int fonteauto_primeira(const int *fila, int n, FonteVerificar verificar,
                       FonteFalhou falhou, void *u, int *tocadas);

// CAN THE CHOICE LEAVE BEFORE ALL ADD-ONS HAVE ANSWERED? (#221)
//
// The vectors are in the DISPLAY ORDER of the partial list (the final order of the
// whole list, without the add-ons that are missing). Returns 1 when:
//   - nobody is missing (it is the usual choice);
//   - the remembered one (preferida >= 0) is already in the list: it goes at the
//     front of the queue with any list, full or partial;
//   - FIRST: no installed add-on BEFORE the first candidate's is missing (the first
//     of the whole list cannot change), and it fits in the ceiling or nobody else
//     is missing;
//   - BEST: the best candidate present is `boa` (within the ceiling, cached, at the
//     ceiling's resolution, 4K with automatic ceiling);
//   - the deadline has passed (prazoPassou).
// WITH GROUPS (#202): the front candidate does not leave while an add-on is still
// missing that may still bring a BETTER group than its own (pendenteGrupoMin < its
// group). This is the "waits for the allowed add-ons; only if there is no source on
// them does it use the others". With `instantaneo` ("Espera pelos add-ons" =
// Instantaneo) the first candidate of the best possible group leaves right away,
// without requiring it to be "good".
// It is 0 when there is no non-excluded candidate, or when the remembered one may be
// on an add-on that has not answered yet (prefPendente): then not even the deadline
// counts, and the choice the person made is not swapped out of haste.
// `esperaTodos` ("Espera pelos add-ons" = Todos, PR #567): no "good enough" and no
// order; it only decides when no add-on is missing (or the remembered one has
// already arrived), and then the queue picks the best of the whole list.
typedef struct {
  int modo, total, preferida, prefPendente, prazoPassou, algumPendente;
  const long *pontos;
  const unsigned char *acimaTeto, *excluida, *boa;
  const int *addon;                       // add-on order of each source
  int (*pendenteAntes)(int addon, void *u);   // falta algum addon antes deste?
  void *u;
  const signed char *grupo;               // NULL = no rules (all in group 0)
  int pendenteGrupoMin;                   // best group that a pending one may bring
  int instantaneo;
  const int *rank;                        // NULL = no add-on order
  int ordemUso;                           // FR_ORDEM_*
  int pendenteRankMin;                    // menor posicao entre os add-ons pendentes (99 = nenhum)
  int esperaTodos;                        // "Todos os add-ons": so decide sem add-on pendente
} FonteautoParcial;
int fonteauto_pode_decidir(const FonteautoParcial *p);

#endif
