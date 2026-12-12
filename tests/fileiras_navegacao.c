// Remote control navigation (arrows + OK) on the "Home rows" sheet.
//
// Owner on the LG C9: "There is no way to get to those buttons by pressing sideways;
// they are only reachable if I go to the very end of the list below". The chips of the
// top bar (Sort, Refresh all) used to live at the END of the list; now they live on the
// bar with the tabs, and EVERY point on screen reaches EVERY other one without sweeping
// the list.
//
// Rule checked (eventoFileiras, no window and no drawing):
//   - top bar: LEFT/RIGHT move through the On Home tab, the Outside tab, Sort (only on
//     the Outside tab) and Refresh all, and come back; DOWN goes down to the list;
//   - inside a row of the On Home tab, LEFT/RIGHT move through the columns
//     (Remove, Card, Size) and come back to the row;
//   - on the Outside tab, RIGHT goes from the row to the Add button and the A-Z ruler,
//     LEFT comes back; on the ruler, UP/DOWN move letter by letter;
//   - UP on the first row goes up to the bar; Escape closes the sheet.
#include "../src/ajustes.c"
#include <assert.h>
#include <stdio.h>

static int falhas;
#define CONFERE(c, msg) do { if (!(c)) { puts("FALHA: " msg); falhas++; } } while (0)

// Sheet state (events only: draws nothing).
static void folha(void) {
  fil_esquecer();
  fil_definir_perfil(17);
  fil_registrar("test_c", "C", "Test", "movie", 1);
  fil_registrar("test_a", "A", "Test", "movie", 1);
  fil_registrar("test_b", "B", "Test", "movie", 1);
  fil_remover(2);         // B: outside Home (tab 1 has a list)
  fil_remover(1);         // A: fora tambem
  filAberta = 1; filAba = 0; filNaBarra = 0; filBarra = 0;
  filFoco = 0; filCampo = 0; filPegou = 0; filTopo = 0;
}

static void tecla(SDL_Keycode k) { eventoFileiras(k); }

// On Home tab: rows with columns, bar chips via UP + LEFT/RIGHT.
static void navega_home(void) {
  folha();
  filMontarLista();
  int n = filListaN;
  assert(n == 2);   // 0 = Destaque, 1 = C
  CONFERE(filIdx(0) == AJ_FIL_DESTAQUE, "Na Home: linha 0 e o Destaque");

  filFoco = 1;
  tecla(SDLK_RIGHT);
  CONFERE(filCampo == 1, "Na Home: → na linha alcanca a coluna Remover");
  tecla(SDLK_RIGHT);
  CONFERE(filCampo == 2, "Na Home: → alcanca a coluna Card");
  tecla(SDLK_RIGHT);
  CONFERE(filCampo == 3, "Na Home: → alcanca a coluna Tamanho");
  tecla(SDLK_RIGHT);
  CONFERE(filCampo == 3, "Na Home: → na ultima coluna nao passa");
  tecla(SDLK_LEFT); tecla(SDLK_LEFT); tecla(SDLK_LEFT);
  CONFERE(filCampo == 0 && filFoco == 1, "Na Home: ← volta para a linha");

  filFoco = 0;
  tecla(SDLK_UP);
  CONFERE(filNaBarra && filBarra == 0, "Na Home: ↑ no topo sobe a barra na aba atual");
  tecla(SDLK_RIGHT);
  CONFERE(filNaBarra && filBarra == 1 && filAba == 0, "Barra: → alcanca a aba Fora sem trocar");
  tecla(SDLK_RIGHT);
  CONFERE(filBarra == 2, "Barra: → alcanca o Selecionar varias");
  tecla(SDLK_RIGHT);
  CONFERE(filBarra == 3, "Barra: → alcanca o Atualizar");
  tecla(SDLK_RIGHT);
  CONFERE(filBarra == 3, "Barra: → no ultimo nao passa");
  tecla(SDLK_RETURN);
  CONFERE(filAviso[0] != '\0', "Barra: OK no Atualizar avisa a sincronizacao");
  filAviso[0] = 0;
  tecla(SDLK_LEFT); tecla(SDLK_LEFT); tecla(SDLK_LEFT);
  CONFERE(filBarra == 0, "Barra: ← volta pela trilha ate a aba Na Home");
  tecla(SDLK_DOWN);
  CONFERE(!filNaBarra && filAba == 0 && filFoco == 0, "Barra: ↓ volta para a lista");
}

// Casa (2026-12-12): several rows, one style.
static void seleciona_varias(void) {
  int c, a;
  folha();
  fil_registrar("test_d", "D", "Test", "movie", 1);
  filMontarLista();
  assert(filListaN == 3);    // Destaque, C, D
  filNaBarra = 1; filBarra = 2;
  tecla(SDLK_RETURN);
  CONFERE(filSel && !filNaBarra && filFoco == 1, "Selecao: OK no botao liga o modo na primeira fileira");
  tecla(SDLK_RETURN);
  CONFERE(filSelN == 1, "Selecao: OK marca");
  tecla(SDLK_RETURN);
  CONFERE(filSelN == 0 && !filPegou, "Selecao: OK de novo desmarca e nada fica na mao");
  tecla(SDLK_RIGHT);
  CONFERE(filSelPainel && filSelLinha == FIL_SEL_CARD, "Selecao: → entra no painel, no Card");
  tecla(SDLK_UP); tecla(SDLK_RETURN);
  CONFERE(filSelN == 2 && filSelTodasMarcadas(), "Selecao: marcar todas pula o Destaque");
  tecla(SDLK_DOWN); tecla(SDLK_RIGHT); tecla(SDLK_RIGHT);
  CONFERE(filSelTipo == FIL_TIPO_CARTAZ, "Selecao: o segundo valor do Card e Posteres");
  tecla(SDLK_DOWN); tecla(SDLK_LEFT);
  CONFERE(filSelTam == FIL_TAM_GRANDE, "Selecao: ← no Tamanho da a volta");
  tecla(SDLK_DOWN); tecla(SDLK_RETURN);
  c = filIdx(1); a = filIdx(2);
  CONFERE(fil_linha_tipo(c) == FIL_TIPO_CARTAZ && fil_linha_tipo(a) == FIL_TIPO_CARTAZ, "Selecao: aplica o card em todas");
  CONFERE(fil_linha_tam(c) == FIL_TAM_GRANDE && fil_linha_tam(a) == FIL_TAM_GRANDE, "Selecao: aplica o tamanho em todas");
  CONFERE(!filSel && filAberta, "Selecao: aplicar encerra o modo e fica na folha");
  filNaBarra = 1; filBarra = 2; tecla(SDLK_RETURN);
  tecla(SDLK_RIGHT); tecla(SDLK_ESCAPE);
  CONFERE(filSel && !filSelPainel, "Selecao: Voltar no painel volta a lista");
  tecla(SDLK_ESCAPE);
  CONFERE(!filSel && filAberta, "Selecao: Voltar na lista encerra o modo, nao a folha");
}

// Aba Fora: linha -> botao Adicionar -> regua A-Z; chips Ordenar e Atualizar na barra.
static void navega_fora(void) {
  folha();
  tecla(SDLK_UP);            // barra
  tecla(SDLK_RIGHT);         // aba Fora
  tecla(SDLK_RETURN);        // OK changes tab (stays on the bar)
  CONFERE(filAba == 1 && filNaBarra, "Fora: OK na aba troca e fica na barra");
  filMontarLista();
  int n = filListaN;
  assert(n == 2);            // A e B fora da Home

  tecla(SDLK_RIGHT);
  CONFERE(filBarra == 2, "Fora: → da aba alcanca o Ordenar");
  tecla(SDLK_RETURN);
  CONFERE(filForaAgrupada == 0 && filNaBarra, "Fora: OK no Ordenar alterna para alfabetica");
  tecla(SDLK_RETURN);
  CONFERE(filForaAgrupada == 1, "Fora: OK de novo volta para por addon");
  tecla(SDLK_RIGHT);
  CONFERE(filBarra == 3, "Fora: → do Ordenar alcanca o Atualizar");
  tecla(SDLK_LEFT);
  CONFERE(filBarra == 2, "Fora: ← do Atualizar volta ao Ordenar");

  tecla(SDLK_DOWN);
  CONFERE(!filNaBarra && filFoco == 0 && filCampo == 0, "Fora: ↓ da barra entra na lista");

  filFoco = n - 1;
  tecla(SDLK_DOWN);
  CONFERE(filFoco == n - 1, "Fora: fim da lista nao vai a chip nenhum");

  filFoco = 0;
  tecla(SDLK_RIGHT);
  CONFERE(filCampo == 1, "Fora: → na linha alcanca o botao Adicionar");
  tecla(SDLK_RIGHT);
  CONFERE(filCampo == FIL_CAMPO_REGUA, "Fora: → do botao alcanca a regua A-Z");
  tecla(SDLK_RIGHT);
  CONFERE(filCampo == FIL_CAMPO_REGUA, "Fora: → na regua nao passa");
  tecla(SDLK_DOWN);
  CONFERE(filFoco == 1, "Regua: ↓ anda uma letra");
  tecla(SDLK_UP);
  CONFERE(filFoco == 0, "Regua: ↑ volta uma letra");
  tecla(SDLK_UP);
  CONFERE(filNaBarra && filBarra == 1 && filCampo == 0, "Regua: ↑ sem letra antes sobe a barra");
  tecla(SDLK_DOWN);
  filCampo = 0; filFoco = 0;
  tecla(SDLK_RIGHT); tecla(SDLK_RIGHT);
  tecla(SDLK_LEFT);
  CONFERE(filCampo == 1, "Fora: ← da regua volta ao botao");
  tecla(SDLK_LEFT);
  CONFERE(filCampo == 0, "Fora: ← do botao volta a linha");

  tecla(SDLK_UP);
  CONFERE(filNaBarra && filBarra == 1, "Fora: ↑ no topo sobe a barra na aba atual");
  tecla(SDLK_DOWN);
  CONFERE(!filNaBarra && filFoco == 0, "Fora: ↓ desce na mesma linha");
  tecla(SDLK_ESCAPE);
  CONFERE(!filAberta, "Folha: Voltar fecha");
}

int main(void) {
  dados_iniciar(getenv("NUVIO_DADOS"));
  navega_home();
  if (!falhas) puts("PASS: Na Home — colunas por → ←, barra completa por ↑ →");
  seleciona_varias();
  if (!falhas) puts("PASS: Selecionar varias: marcar, escolher, aplicar, sair");
  navega_fora();
  if (!falhas) puts("PASS: Fora — linha → botao → regua A-Z, chips na barra, nada no fim da lista");
  return falhas ? 1 : 0;
}
