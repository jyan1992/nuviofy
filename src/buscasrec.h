// RECENT SEARCHES on the Search screen (owner, 22/09/2026: "we have to save the last searches
// on the search page to make it easier").
//
// Why it exists: on the grid keyboard each letter costs about 5 D-pad presses, so
// "stranger things" is about 80 presses. Repeating the same search tomorrow has to cost ONE
// press (right + OK), not 80.
//
// RULES, and each one has its reason:
//   - PER PROFILE (buscas-p<N>.txt; buscas.txt for profile <= 0), like fileirasui-p<N>.txt
//     and bibliotecaui-p<N>.txt: what the child searched does not appear on the parent's
//     screen, and vice versa.
//   - AT MOST BUSCASREC_MAX (10), MOST RECENT FIRST: 10 pills of about 200 px fit in 3 lines
//     in the 1300 px strip to the right of the keyboard; more than that would push "Limpar"
//     off the screen and turn it into dead weight.
//   - NO DUPLICATES: a repeated term RISES to the top. The comparison ignores case and spaces
//     at the ends ("Matrix " == "matrix"), because the on-screen keyboard and the physical one
//     produce the same search with different spellings.
//   - ONLY TERMS WITH >= 2 CHARACTERS (after trimming), the same rule as refiltrar() in
//     busca.c: with one letter the search does not even run.
//   - IT DOES NOT GO TO THE ACCOUNT: it is THIS device's history. But leaving the account
//     erases it (buscasrec_esquecer, called by sync_esquecer_usuario), otherwise the next
//     person would see what the previous one searched.
//
// Who decides WHEN a search "was done" is busca.c, not this module: here there is only the
// list and the disk. Nothing here is called from a worker thread.
#ifndef NV_BUSCASREC_H
#define NV_BUSCASREC_H

#define BUSCASREC_MAX   10
#define BUSCASREC_TERMO 48   // = BU_MAX_CONSULTA de busca.c (47 bytes + NUL)

// How many terms the ACTIVE profile has. It reloads from disk on its own when perfis_ativo()
// has changed since the last read.
int         buscasrec_n(void);
// Term i (0 = most recent), or "" out of range. The pointer is valid until the next call that
// changes the list.
const char *buscasrec_termo(int i);
// Records a search done. Returns 1 if the term went in (or rose), 0 if it was refused (too
// short). Writes to disk right away.
int         buscasrec_registrar(const char *termo);
// Removes term i from the active profile. Writes right away.
void        buscasrec_remover(int i);
// Remove todos os termos do perfil ativo (apaga o arquivo).
void        buscasrec_limpar(void);
// Logout: apaga o arquivo de TODOS os perfis (0..16) e a lista em memoria.
void        buscasrec_esquecer(void);

#endif
