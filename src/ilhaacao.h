// "ACTION DONE" ON THE ISLAND (owner's request, 03/10/2026): "every confirmation, such
// as added to the library or to the list, has to show on the clock island; if you
// tap it, it shows what was done and whether you want to undo it".
//
// Whoever performs the action calls ilhaacao_feita AFTER saving. The pill states the
// sentence (with the cover's flight when there is a `thumb` and `voar`); BLUE/OK/tap
// on it opens the modal: cover + title, the sentence, where, and "Undo" (only if
// `desfazer` exists) and "Ok". Undo calls the function with the copy of the context,
// and the island says "Undone".
//
// UNDO IS OFFERED ONLY WHERE THERE IS A REAL INVERSE. Whoever has none passes
// `desfazer` NULL and the modal shows only "Ok". See the list in the report of
// ilhasalvar/ctxmenu: Save/Remove from the list and Watched/Not watched (with no resume
// position that would be lost) have one; Remove from Continue does not (it erases the
// local resume point and on the accounts, and there is no way to restore it).
#ifndef NV_ILHAACAO_H
#define NV_ILHAACAO_H
#include <stddef.h>
#include <SDL2/SDL.h>

typedef void (*IlhaDesfazer)(const void *ctx);

typedef struct {
  const char *icone;     // art/icones; NULL = "check"
  const char *frase;     // already translated: "Salvo em Lista do Nuvio"
  const char *titulo;    // of the modal: the title's name ("" = none)
  const char *onde;      // line erased from the modal ("Lista do Nuvio"), can be ""
  const char *thumb;     // cover URL (flight to the pill; modal if `arte` is empty)
  const char *arte;      // optional: the title's backdrop/landscape; the modal prefers it (otherwise the 2:3 framed poster)
  int tipo;              // ILHA_ACENTO / ILHA_INFO ...
  int voar;              // 1 = a capa voa ate a pilula
  IlhaDesfazer desfazer; // NULL = sem Desfazer
  const void *ctx;       // copiado (ctxN bytes) para o desfazer
  size_t ctxN;
} IlhaAcao;

void ilhaacao_feita(const IlhaAcao *a);
// Button of the modal (1 = Undo when it exists, otherwise Ok); ilhasinais.c delivers it.
void ilhaacao_botao(int botao);
// 1 if the last posted action still has an Undo to offer (tests).
int  ilhaacao_tem_desfazer(void);
// Releases the copy of the previous action, without running Undo.
void ilhaacao_abrir_sessao(void);

#endif
