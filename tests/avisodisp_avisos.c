// The notification centre with the dismissed-items file (avisodisp.h): dismissing
// removes it from the list; the same event does not come back when the source
// restores it (the next startup); a new event comes back; "Depois" only skips the
// premiere in this session; and the last line of the list is "Dispensar todos".
// The items come from demonstration mode (NUVIO_AVISOS_DEMO=1), no network.
// See tests/avisodisp.sh.
#include "avisos.h"
#include "avisodisp.h"
#include "dados.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
  const char *d = getenv("NUVIO_DADOS");
  char id[72], imdb[64], tit[160];
  assert(d && strstr(d, "nuvio-avisodisp"));
  dados_iniciar(d);

  // Startup: the five from the demonstration, plus the "Dispensar todos" line.
  avisos_iniciar();
  assert(avisos_lista_n() == 5 && avisos_lista_linhas() == 6);
  assert(avisos_lista_item(1, id, sizeof id, tit, sizeof tit, imdb, sizeof imdb));
  assert(!strcmp(id, "demo:agenda") && !imdb[0]);   // no reminder set: no "Remover lembrete"

  // Dismiss one: it leaves the list.
  avisos_dispensar("demo:canal");
  assert(avisos_lista_n() == 4);

  // Restart: RAM forgets, the source restores the same ids, the dismissed one does not come back.
  avisos_encerrar();
  avisodisp_esquecer();
  avisos_iniciar();
  assert(avisos_lista_n() == 4);

  // Evento novo (outra chave) avisa normalmente.
  avisos_modo_seguro("seguro:teste-2", "Ajuste desfeito", "texto");
  assert(avisos_lista_n() == 5);

  // "Depois" on the premiere: only in this session, and the item stays in the list.
  assert(avisos_estreia_pendente(id, sizeof id, imdb, sizeof imdb) && !strcmp(id, "demo:agenda"));
  avisodisp_sessao_por("demo:agenda");
  assert(!avisos_estreia_pendente(id, sizeof id, imdb, sizeof imdb));
  assert(avisos_lista_n() == 5 && !avisodisp_tem("demo:agenda"));

  // Dismiss from the line (the panel menu) and "Dispensar todos" (the last line).
  assert(avisos_lista_dispensar(0) && avisos_lista_n() == 4);
  assert(avisos_lista_ok(avisos_lista_n()) == 0);
  assert(avisos_lista_n() == 0 && avisos_lista_linhas() == 0);

  // And nothing comes back on the next startup.
  avisos_encerrar();
  avisodisp_esquecer();
  avisos_iniciar();
  assert(avisos_lista_n() == 0);
  avisos_encerrar();
  printf("avisodisp (central): ok\n");
  return 0;
}
