// Casa (07/12/2026): Scout page in the Nuvio Arc style, Nuviofy only.
// Casa (11/12/2026): redesigned as "one title at a time" (owner's choice C).
//
// Included by explorar.c (after abrirPagina) so it can reuse the static helpers of the
// Explore screen: abrirPagina, cartaz, metaObra, desenharFundo and the climates copy.
// Layout (1920x1080 design space), top to bottom:
//   - type words (All / Movies / Series) and, under them, the mood chips (For you + climates);
//   - full-screen backdrop of the current title, with kicker, title, meta, a "why" box
//     with an accent bar and a two-line synopsis;
//   - Casa (2026-12-12): the current title is also a card on the right, on top of the next one, and the
//     answers throw it like in a dating app. From left to right: "Not for me" (red, flies left),
//     "Seen" (asks how far she got and if she liked it, and tells the trackers), "Trailer", "Details" and
//     "To watch" (pink, saves it to the list, flies right). Thumbs up also brings similar titles;
//   - Casa (2026-12-12): "Maybe later" between them says nothing about the title: it goes to the back of
//     the deck until the app closes. The trailer plays on this page, behind the text: by itself after ten
//     seconds on the same title, or at once with its button;
//   - a strip with the next six posters. Each answer reorders that strip: titles sharing
//     a genre with the answered one move forward (positive) or to the back (negative).
// LEFT on the first element of any row leaves the screen (app.c then opens the side
// panel), BACK goes home. Spec: docs/scout-arc-mappa.md.

#include "plrui.h"
#include "reacao.h"
#include "salvos.h"
#include "visto.h"
#include "ilha.h"
#include "ilhaacao.h"
#include "ilhasalvar.h"
#include "perfis.h"
#include "perfisessao.h"
#include "dados.h"
#include "trailer.h"
#include "trailerfonte.h"
#include "trailerapple.h"
#include "trailerimdb.h"
#include "trailerytb.h"
#include "extras.h"

#define SP_MAX        MAPA_CLIMA_ITENS
#define SP_X          ajustes_conteudo_x()
#define SP_ABAS_Y     64.0f
#define SP_CHIP_Y     134.0f
#define SP_CHIP_H     58.0f   // Casa (2026-12-11): taller chips for the bigger text
#define SP_CHIP_GAP   12.0f
#define SP_KICK_Y     300.0f
#define SP_TEXTO_W    900.0f
#define SP_BOT_Y      672.0f
#define SP_BOT_D      72.0f    // Casa (2026-12-12): round answers with a fixed name under each
#define SP_BOT_PASSO  184.0f
#define SP_BOT_GAP    18.0f
#define SP_SIN_VAO    44.0f   // Casa (2026-12-12): air between the synopsis and the buttons
#define SP_FILA_Y     812.0f
#define SP_POST_W     112.0f
#define SP_POST_H     168.0f
#define SP_POST_GAP   18.0f
#define SP_FILA_N     6
#define SP_FORA_MAX   600      // two keys per title (IMDb and TMDB)
#define SP_BOTOES     6
#define SP_SALTO_MAX  200
#define SP_TR_BUSCA   6000u    // Casa (2026-12-12): the trailer is looked for before it is due,
#define SP_TR_AUTO    10000u   // and starts by itself after ten seconds on the same title
#define SP_TR_ID      10000u   // how long a mood title may take to learn its IMDb id
#define SP_TR_JANELA  (NV_TRAILER_HERO_JANELA_MS + 14000u)
#define SP_CARD_W     400.0f   // Casa (2026-12-12): the card thrown left or right
#define SP_CARD_H     600.0f
#define SP_CARD_Y     222.0f
#define SP_CARD_X     (EX_DIR - SP_CARD_W - 60.0f)
#define SP_VOO_SELO   0.24f    // the stamp stays readable, then the card leaves
#define SP_VOO_FIM    0.66f
#define SP_PEND_MAX   8
#define SP_SIM_MAX    15
#define SCOUT_PAG_MAX 24
#define SP_NOVAS_MAX  4        // answers before the list is worked out again
#define SP_OPIN_MAX   400

enum { SP_L_ABAS = 0, SP_L_CHIPS, SP_L_BOTOES };

static MapaObra spItens[SP_MAX];
static int spN;
static int spLinha = SP_L_BOTOES, spAba, spCol, spBotao;
static int spChipFoco, spChipSel;        // 0 = For you, k = climas.c[k-1]
static float spLarg[1 + MAPA_CLIMA_N];   // chip widths, see spChipLarg
static int spLargOk, spLargLg = -1;
static float spChipRolar, spBotT[SP_BOTOES], spTrocaT = 1.0f;
static int spPediuTrailer;   // Casa (2026-12-11): "Trailer" answer, read by explorar_pediu_trailer
static char spHeroUrl[200], spHeroAnt[200];
static float spHeroA = 1.0f;
static unsigned spCatN;                  // catalog size at the last assembly
// Titles already answered: they do not come back when the list is rebuilt. Kept on disk per
// profile, because the mood titles come from TMDB without the IMDb id the reaction is filed under.
static char spFora[SP_FORA_MAX][24];
static int spForaN, spForaPerfil = -1;

// Casa (2026-12-12): the answers, the card in flight and what waits for the network.
enum { SP_R_NAO = 0, SP_R_QUERO, SP_R_GOSTEI, SP_R_NGOSTEI, SP_R_LARGUEI, SP_R_PENSO, SP_R_N };
// Casa (2026-12-12): the buttons, from left to right.
enum { SP_B_NAO = 0, SP_B_VISTO, SP_B_PENSO, SP_B_TRAILER, SP_B_DETALHES, SP_B_QUERO };
// Titles put off with "Maybe later", oldest first. Only in memory: it is not an opinion.
static char spSalto[SP_SALTO_MAX][24];
static int spSaltoN;
static NvPerfilSessao spSaltoSessao;
// Casa (2026-12-12): the trailer of the title on screen. `pedido` = asked with the button, `tentado` = it
// already played or there is none, `fecha` = the art is coming back over it.
static struct { char chave[24], imdb[24]; Uint32 desde, idEm, buscaEm, preparaAte;
  int pedido, tentado, fecha, aberto, qual; unsigned falhas; } spTr;
static float spTrFade;
// Casa (2026-12-12): "Seen" does not mean finished. A series asks first where she is with it; if she is
// still watching, how far she got (or "I don't remember"); then whether she liked it. A movie asks
// everything in one row. Back goes one question back.
enum { SP_P_NADA = 0, SP_P_COMO, SP_P_ONDE, SP_P_NOTA };
#define SP_PERG_N 4
#define SP_ENVIO_MAX 2000
static int spPerg, spPergFoco;           // question on screen, and its choice
static float spPergT[SP_PERG_N];
static int spMeio;                       // 1 = still watching it
static int spAteT, spAteE;               // up to here; 0 = she does not remember
static DescScoutTemp spTemps[SCOUT_TEMPS];
static int spTempsN, spTempI, spEp;      // seasons read (-1 = on the way), the one shown, the episode
static unsigned spTempsBilhete;
static struct { MapaObra o; int r; float t; int vivo; } spVoo;
static struct { MapaObra o; int r, meio, ateT, ateE, perfil; NvPerfilSessao sessao; Uint32 desde; int vivo;
  // Casa (2026-12-12): its own copy of the seasons, another series can be asked about before the id arrives.
  DescScoutTemp temps[SCOUT_TEMPS]; int tempsN; } spPend[SP_PEND_MAX];
// Titles similar to the ones she liked, newest first, with the title that brought them.
static struct { MapaObra o; char de[120]; } spSim[SP_SIM_MAX];
static int spSimN;
static NvPerfilSessao spSimSessao;
// Casa (2026-12-12): the list worked out from her taste (scout.inc), with the reason of each title.
static MapaObra spGosto[SCOUT_PAG_MAX];
static DescScoutMotivo spMotivo[SCOUT_PAG_MAX];
static int spGostoN, spNovas;            // spNovas = answers the list does not know yet
static unsigned spGostoV;

static int spChips(void) { return 1 + climas.n; }

static int spTipoOk(const MapaObra *o) {
  if (spAba == 1) return strcmp(o->tipo, "series") != 0;
  if (spAba == 2) return !strcmp(o->tipo, "series");
  return 1;
}

// The same title. TMDB numbers movies and series separately, so its id alone is not enough.
static int spMesma(const MapaObra *a, const MapaObra *b) {
  if (a->imdb[0] && b->imdb[0]) return !strcmp(a->imdb, b->imdb);
  return a->tmdb > 0 && a->tmdb == b->tmdb && !strcmp(a->tipo, "series") == !strcmp(b->tipo, "series");
}

static int spRepetido(const MapaObra *o) {
  for (int i = 0; i < spN; i++) if (spMesma(&spItens[i], o)) return 1;
  return 0;
}

static const char *spForaArq(void) {
  static char n[40];
  snprintf(n, sizeof n, "scout-fora-p%d.txt", spForaPerfil);
  return n;
}

static void spForaCarregar(void) {
  char *b, *p, *fim;
  if (spForaPerfil == perfis_ativo()) return;
  spForaPerfil = perfis_ativo();
  spForaN = 0;
  b = dados_ler(spForaArq());
  for (p = b; p && *p && spForaN < SP_FORA_MAX; p = fim ? fim + 1 : NULL) {
    fim = strchr(p, '\n');
    if (fim) *fim = 0;
    if (p[0]) snprintf(spFora[spForaN++], sizeof spFora[0], "%s", p);
  }
  free(b);
}

static void spForaGravar(void) {
  static char b[SP_FORA_MAX * 25 + 1];
  size_t k = 0;
  b[0] = 0;
  for (int i = 0; i < spForaN; i++) k += (size_t)snprintf(b + k, sizeof b - k, "%s\n", spFora[i]);
  dados_gravar(spForaArq(), b);
}

// Key of a title without IMDb id: TMDB numbers movies and series separately.
static void spChaveTmdb(const MapaObra *o, char *k, size_t n) {
  k[0] = 0;
  if (o->tmdb > 0) snprintf(k, n, "%c%ld", !strcmp(o->tipo, "series") ? 's' : 'm', o->tmdb);
}

static int spForaTem(const char *k) {
  for (int i = 0; k[0] && i < spForaN; i++) if (!strcmp(spFora[i], k)) return 1;
  return 0;
}

static void spForaPor(const char *k) {
  if (!k[0] || spForaTem(k)) return;
  if (spForaN == SP_FORA_MAX) { memmove(spFora[0], spFora[1], sizeof spFora - sizeof spFora[0]); spForaN--; }
  snprintf(spFora[spForaN++], sizeof spFora[0], "%s", k);
}

static void spForaTirar(const char *k) {
  for (int i = 0; k[0] && i < spForaN; i++) if (!strcmp(spFora[i], k)) {
    memmove(spFora[i], spFora[i + 1], (size_t)(spForaN - i - 1) * sizeof spFora[0]);
    spForaN--;
    return;
  }
}

// Casa (2026-12-12): what each answer says about her taste, read by scout.inc on its own thread.
// One line per title, newest first: "imdb TAB weight TAB epoch TAB title". Weight 0 takes it out.
static void spOpinar(const char *imdb, int peso, const char *titulo) {
  char nome[40], *b, *novo, *p, *fim;
  size_t tam, k = 0, n = strlen(imdb);
  int linhas = 0;
  if (!n) return;
  snprintf(nome, sizeof nome, "scout-gosto-p%d.txt", perfis_ativo());
  b = dados_ler(nome);
  tam = (b ? strlen(b) : 0) + 256;
  novo = malloc(tam);
  if (!novo) { free(b); return; }
  novo[0] = 0;
  if (peso) k = (size_t)snprintf(novo, tam, "%s\t%d\t%lld\t%.120s\n", imdb, peso, (long long)time(NULL), titulo);
  for (p = b; p && *p && linhas < SP_OPIN_MAX; p = fim ? fim + 1 : NULL) {
    fim = strchr(p, '\n');
    if (fim) *fim = 0;
    if (!p[0] || (!strncmp(p, imdb, n) && p[n] == '\t')) continue;
    k += (size_t)snprintf(novo + k, tam - k, "%s\n", p);
    linhas++;
  }
  dados_gravar(nome, novo);
  free(novo);
  free(b);
  spNovas++;
}

static int spEstaFora(const MapaObra *o) {
  char k[24];
  int r, i;
  spChaveTmdb(o, k, sizeof k);
  if (spForaTem(o->imdb) || spForaTem(k)) return 1;
  if (!o->imdb[0]) return 0;
  r = reacao_estado(o->imdb);
  if (r >= -1 && r <= 1) return 1;   // any opinion already given
  if (salvos_tem(o->imdb)) return 1;
  i = cat_indice_por_imdb(o->imdb);
  return i >= 0 && cat_item(i) && cat_item(i)->naLista;
}

// Casa (2026-12-12): "Maybe later".
static void spChave(const MapaObra *o, char *k, size_t n) {
  spChaveTmdb(o, k, n);
  if (!k[0]) snprintf(k, n, "%s", o->imdb);
}

static int spSaltoPos(const MapaObra *o) {
  char k[24];
  spChave(o, k, sizeof k);
  for (int i = 0; k[0] && i < spSaltoN; i++) if (!strcmp(spSalto[i], k)) return i;
  return -1;
}

static void spSaltoTirar(const MapaObra *o) {
  int i = spSaltoPos(o);
  if (i < 0) return;
  memmove(spSalto[i], spSalto[i + 1], (size_t)(spSaltoN - i - 1) * sizeof spSalto[0]);
  spSaltoN--;
}

static void spSaltoPor(const MapaObra *o) {
  spSaltoTirar(o);
  if (spSaltoN == SP_SALTO_MAX) { memmove(spSalto[0], spSalto[1], sizeof spSalto - sizeof spSalto[0]); spSaltoN--; }
  spChave(o, spSalto[spSaltoN], sizeof spSalto[0]);
  if (spSalto[spSaltoN][0]) spSaltoN++;
}

// The ones put off go to the back of the deck, the oldest first.
static void spSaltoOrdenar(void) {
  static MapaObra tmp[SP_MAX];
  static int pos[SP_MAX];
  int n = 0;
  if (spSaltoN && !nv_perfil_sessao_atual(spSaltoSessao)) spSaltoN = 0;
  if (!spSaltoN) return;
  for (int i = 0; i < spN; i++) if ((pos[i] = spSaltoPos(&spItens[i])) < 0) tmp[n++] = spItens[i];
  for (int s = 0; n < spN && s < spSaltoN; s++)
    for (int i = 0; i < spN; i++) if (pos[i] == s) tmp[n++] = spItens[i];
  memcpy(spItens, tmp, (size_t)n * sizeof tmp[0]);
}

static void spAdd(const MapaObra *o) {
  if (spN >= SP_MAX || !o->titulo[0] || !spTipoOk(o) || spRepetido(o) || spEstaFora(o)) return;
  spItens[spN++] = *o;
}

static int spCatNaoVisto(int i) {
  const CatItem *ci = cat_item(i);
  return ci && !cat_visto(ci) && ci->progresso <= 0;
}

static void spLerGosto(void) {
  unsigned v = desc_scout_versao();
  CatItem *c;
  if (v == spGostoV) return;
  spGostoV = v;
  spGostoN = 0;
  if (!v || !(c = malloc(sizeof *c * SCOUT_PAG_MAX))) return;
  spGostoN = desc_scout_lista(c, spMotivo, SCOUT_PAG_MAX);
  for (int i = 0; i < spGostoN; i++) mapa_obra_do_item(&c[i], &spGosto[i]);
  free(c);
}

// "For you": the list picked from her taste, then the hidden "scout" row of the catalog (the same list,
// as it was when the home was put together), then the catalog titles she has not started yet.
static void spMontarParaVoce(void) {
  MapaObra o;
  for (int i = 0; i < spGostoN; i++) spAdd(&spGosto[i]);
  for (int f = 0; f < cat_n_fileiras(); f++) {
    const CatFileira *cf = cat_fileira(f);
    if (!cf || strcmp(cf->chave, "scout")) continue;
    for (int k = 0; k < cf->n; k++)
      if (spCatNaoVisto(cf->ini + k) && mapa_obra_do_catalogo(cf->ini + k, &o)) spAdd(&o);
    break;
  }
  for (int i = 0; i < cat_n() && spN < SP_MAX; i++)
    if (spCatNaoVisto(i) && mapa_obra_do_catalogo(i, &o)) spAdd(&o);
}

static void spMontar(void) {
  MapaObra atual;
  int temAtual = spCol >= 0 && spCol < spN;
  if (temAtual) atual = spItens[spCol];
  spForaCarregar();
  spLerGosto();
  spN = 0;
  if (spChipSel <= 0 || spChipSel > climas.n) {
    spChipSel = 0;
    for (int i = 0; i < spSimN; i++) spAdd(&spSim[i].o);
    spMontarParaVoce();
  } else {
    const MapaClima *c = &climas.c[spChipSel - 1];
    for (int i = 0; i < c->n; i++) if (!c->visto[i]) spAdd(&c->itens[i]);
  }
  spSaltoOrdenar();
  spCatN = (unsigned)cat_n();
  spLargOk = 0;
  if (spChipFoco >= spChips()) spChipFoco = spChips() - 1;
  // The current title stays on top when the list only grew.
  // Casa (2026-12-12): it goes back to the front; the ones before it could never be reached.
  spCol = 0;
  for (int i = 0; temAtual && i < spN; i++)
    if (spMesma(&spItens[i], &atual)) {
      atual = spItens[i];
      memmove(&spItens[1], &spItens[0], (size_t)i * sizeof spItens[0]);
      spItens[0] = atual;
      return;
    }
  spPerg = 0;   // the title it was asking about is gone
}

// Reason in the "why" box (rules from Arc, see docs/scout-arc-mappa.md).
static const char *spPorque(const MapaObra *o) {
  static char de[200];
  for (int i = 0; i < spSimN; i++)
    if (spMesma(&spSim[i].o, o)) {
      snprintf(de, sizeof de, i18n("Porque você gostou de %s"), spSim[i].de);
      return de;
    }
  for (int i = 0; i < spGostoN; i++)
    if (spMotivo[i].tipo && spMesma(&spGosto[i], o)) {
      snprintf(de, sizeof de, i18n(spMotivo[i].tipo == 1 ? "Porque você gostou de %s" : "Porque você viu %s"), spMotivo[i].de);
      return de;
    }
  int teto = !strcmp(o->tipo, "series") ? 2000 : 5000;
  if (o->votos > 0 && o->votos <= teto && o->nota >= 75) return i18n("Pouco visto e bem avaliado");
  if (o->nota >= 70) return i18n("Novo para você e bem avaliado");
  return i18n("Novo para você");
}

static const char *spChipNome(int k) {
  if (k <= 0) return i18n("Para você");
  return i18n(mapa_clima_nome(climas.c[k - 1].id));
}

static float spChipLarg(int k) {
  if (k < 0 || k >= (int)(sizeof spLarg / sizeof spLarg[0])) return 52.0f;
  if (!spLargOk || spLargLg != ajustes_idioma()) { memset(spLarg, 0, sizeof spLarg); spLargOk = 1; spLargLg = ajustes_idioma(); }
  if (spLarg[k] <= 0.0f) spLarg[k] = txt_linha(TXT_CALLOUT, spChipNome(k), 255, 255, 255, 255).w + 48.0f;
  return spLarg[k];
}

static void spEscolherChip(int k) {
  spChipSel = k;
  spCol = 0; spN = 0;   // Casa (2026-12-12): another mood starts from its own first title
  spPerg = 0;
  if (k > 0) {
    const MapaClima *c = &climas.c[k - 1];
    if (!c->remoto && !c->carregando) mapa_clima_abrir(c->id);
  }
  spMontar();
  spTrocaT = 0.0f;
}

// --- answers --------------------------------------------------------------------------

static const char *spGenero(const MapaObra *o) {
  const CatItem *ci = o->catIndice >= 0 ? cat_item(o->catIndice) : NULL;
  return ci ? ci->genero : "";
}

// 1 when b shares a real genre with the "A · B · C" list of a ("TV show"/"Movie" do not count).
static int spParecido(const char *a, const char *b) {
  char tok[64];
  while (a && *a && b && *b) {
    const char *fim = strstr(a, "·");
    size_t n = fim ? (size_t)(fim - a) : strlen(a);
    while (n && a[0] == ' ') { a++; n--; }
    while (n && a[n - 1] == ' ') n--;
    if (n > 2 && n < sizeof tok) {
      memcpy(tok, a, n); tok[n] = 0;
      if (strncmp(tok, "Programa", 8) && strncmp(tok, "Film", 4) && strncmp(tok, "Série", 6) &&
          strstr(b, tok)) return 1;
    }
    if (!fim) break;
    a = fim + strlen("·");
  }
  return 0;
}

// Stable partition of the titles after the current one: the ones like `ref` go first
// (sinal > 0) or last (sinal < 0).
static void spReordenar(const MapaObra *ref, int sinal) {
  static MapaObra tmp[SP_MAX];
  const char *g = spGenero(ref);
  int n = 0;
  if (!g[0] || spCol + 1 >= spN) return;
  for (int pass = 0; pass < 2; pass++)
    for (int i = spCol + 1; i < spN; i++) {
      int p = spParecido(g, spGenero(&spItens[i]));
      if ((sinal > 0) == (pass == 0) ? p : !p) tmp[n++] = spItens[i];
    }
  memcpy(&spItens[spCol + 1], tmp, (size_t)n * sizeof tmp[0]);
}

static void spTirarAtual(void) {
  const MapaObra *o = &spItens[spCol];
  char k[24];
  spChaveTmdb(o, k, sizeof k);
  spForaPor(o->imdb);
  spForaPor(k);
  spForaGravar();
  memmove(&spItens[spCol], &spItens[spCol + 1], (size_t)(spN - spCol - 1) * sizeof spItens[0]);
  spN--;
  if (spCol >= spN) spCol = spN > 0 ? spN - 1 : 0;
  spTrocaT = 0.0f;
}

// Casa (2026-12-12): what an answer writes. `o` already has its IMDb id here.

typedef struct { char imdb[24], tipo[8], k[24]; int temps[64], nt, r, ja, meio; unsigned lote; NvPerfilSessao sessao; } SpDesfazer;
// The episodes the last "still watching" marked: the undo takes back those and no others.
static VistoPar spEnvio[SP_ENVIO_MAX];
static int spEnvioN;
static unsigned spEnvioLote;

static void spMandarEpisodios(const char *imdb, int visto) {
  for (int i = 0; i < spEnvioN; i += 256)
    visto_episodios(imdb, "series", spEnvio + i, spEnvioN - i > 256 ? 256 : spEnvioN - i, visto, visto_destinos());
  desc_refazer_continuar();
}

static void spDesfazer(const void *p) {
  const SpDesfazer *d = p;
  if (!nv_perfil_sessao_atual(d->sessao)) return;   // answered by another profile
  spOpinar(d->imdb, 0, "");
  if (d->r == SP_R_NAO || d->r == SP_R_LARGUEI) reacao_esquecer(d->imdb, d->tipo, 0);
  else if (d->meio) {
    reacao_esquecer(d->imdb, d->tipo, 1);
    if (d->lote && d->lote == spEnvioLote && spEnvioN > 0) {
      static VistoPar tira[SP_ENVIO_MAX];
      int ja;
      vistoep_aplicar(d->imdb, spEnvio, spEnvioN, 0, tira, &ja);
      spMandarEpisodios(d->imdb, 0);
      spEnvioN = 0;
    }
  } else {
    reacao_esquecer(d->imdb, d->tipo, !d->ja);
    // Already watched before the answer: that history is not ours to erase.
    if (!d->ja) {
    visto_titulo(d->imdb, d->tipo, d->nt ? d->temps : NULL, d->nt, 0, visto_destinos());
    cat_historico_definir_id(d->imdb, d->tipo, 0);
    }
    desc_remontar_fileiras();
  }
  spForaCarregar();
  spForaTirar(d->imdb);
  spForaTirar(d->k);
  spForaGravar();
  spMontar();
}

// The title as the rest of the app wants it: from the catalog when it is there.
static const CatItem *spItem(const MapaObra *o) {
  static CatItem t;
  int i = cat_indice_por_imdb(o->imdb);
  if (i >= 0 && cat_item(i)) { t = *cat_item(i); return &t; }
  memset(&t, 0, sizeof t);
  snprintf(t.imdb, sizeof t.imdb, "%s", o->imdb);
  snprintf(t.tipo, sizeof t.tipo, "%s", o->tipo);
  snprintf(t.titulo, sizeof t.titulo, "%s", o->titulo);
  snprintf(t.poster, sizeof t.poster, "%s", o->poster);
  snprintf(t.backdrop, sizeof t.backdrop, "%s", o->fundo);
  snprintf(t.sinopse, sizeof t.sinopse, "%s", o->sinopse);
  if (o->ano) snprintf(t.meta, sizeof t.meta, "%d", o->ano);
  t.nota = o->nota;
  t.tmdb = o->tmdb;
  return &t;
}

// Casa (2026-12-12): Down takes the last answer back. The pill also offers it, but through CH+, a
// key the remotes of most boxes do not have.
static MapaObra spUlt;
static int spUltTem, spUltChip, spUltSalto;   // spUltSalto = it was only put off
static NvPerfilSessao spUltSessao;

// Casa (2026-12-12): only on the list and the profile the answer was given on: after a change of
// mood the title would come back in a list that is not its own.
static int spPodeAnular(void) {
  return spUltTem && spUltChip == spChipSel && nv_perfil_sessao_atual(spUltSessao) &&
         (spUltSalto || ilhaacao_tem_desfazer());
}

static void spAnular(void) {
  MapaObra o = spUlt;
  char k[24];
  int i = 0;
  spUltTem = 0;
  if (spUltSalto) spSaltoTirar(&o);   // Casa (2026-12-12): nothing was written, nothing to take back
  else {
    ilhaacao_botao(1);
    spOpinar(o.imdb, 0, "");   // "To watch" is undone by the list, which knows nothing of her taste
    spChaveTmdb(&o, k, sizeof k);
    spForaTirar(o.imdb);
    spForaTirar(k);
    spForaGravar();
  }
  // Back on top of the deck, wherever the rebuilt list had put it.
  while (i < spN && !spMesma(&spItens[i], &o)) i++;
  if (i < spN) { memmove(&spItens[i], &spItens[i + 1], (size_t)(spN - i - 1) * sizeof spItens[0]); spN--; }
  if (spN == SP_MAX) spN--;
  if (spCol > spN) spCol = spN;
  memmove(&spItens[spCol + 1], &spItens[spCol], (size_t)(spN - spCol) * sizeof spItens[0]);
  spItens[spCol] = o;
  spN++;
  spVoo.vivo = 0;
  spTrocaT = 0.0f;
}

// Casa (2026-12-12): every episode up to the one she said, on this TV, on the account and on the trackers.
// Only the ones that were not marked yet are sent; the later ones are not touched.
static void spMarcarAte(const char *imdb, int t, int e, const DescScoutTemp *tp, int nt) {
  static VistoPar lote[SP_ENVIO_MAX];
  int n = 0, ja;
  for (int i = 0; i < nt && tp[i].num <= t; i++)
    for (int k = 1; k <= (tp[i].num == t ? e : tp[i].eps) && n < SP_ENVIO_MAX; k++)
      lote[n++] = (VistoPar){ tp[i].num, (short)k };
  spEnvioN = n ? vistoep_aplicar(imdb, lote, n, 1, spEnvio, &ja) : 0;
  if (!++spEnvioLote) spEnvioLote = 1;
  printf("[visto] marcado por scout-manual pos=0 dur=0 assistido=0s id=%s ate S%dE%d n=%d\n", imdb, t, e, spEnvioN);
  fflush(stdout);
  if (spEnvioN > 0) spMandarEpisodios(imdb, 1);
}

static void spGravarResposta(const MapaObra *o, int r, int meio, int ateT, int ateE,
                             const DescScoutTemp *tp, int nt) {
  static SpDesfazer d;
  static char ate[96];
  static const int peso[5] = { -2, 2, 3, -3, -4 };
  const CatItem *ci = spItem(o);
  IlhaAcao a;
  spOpinar(o->imdb, peso[r], o->titulo);
  if (r == SP_R_QUERO) {
    // The first time the island asks where to save, and saves by itself after the answer.
    if (!ilhasalvar_perguntar(ci, 1)) ilhasalvar_executar(ci, 1);
    return;
  }
  memset(&d, 0, sizeof d);
  snprintf(d.imdb, sizeof d.imdb, "%s", o->imdb);
  snprintf(d.tipo, sizeof d.tipo, "%s", o->tipo);
  spChaveTmdb(o, d.k, sizeof d.k);
  d.r = r;
  d.meio = meio;
  d.sessao = nv_perfil_sessao_ler();
  for (; d.nt < ci->nTemporadas && d.nt < (int)(sizeof d.temps / sizeof d.temps[0]); d.nt++) d.temps[d.nt] = ci->temporadas[d.nt];
  // Given up: nothing goes to the trackers, where it would read as finished.
  if (r == SP_R_NAO || r == SP_R_LARGUEI) reacao_recusar(o->imdb, o->tipo, o->titulo);
  else if (meio) {
    if (ateT > 0) { spMarcarAte(o->imdb, ateT, ateE, tp, nt); d.lote = spEnvioLote; }
    reacao_responder_tipo(o->imdb, o->tipo, o->titulo, r == SP_R_GOSTEI ? REACAO_GOSTEI : REACAO_NAO);
  } else {
    printf("[visto] marcado por scout-manual pos=0 dur=0 assistido=0s id=%s\n", o->imdb);
    fflush(stdout);
    d.ja = cat_visto(ci) || cat_historico_estado_id(o->imdb, o->tipo) == 1;
    visto_titulo(o->imdb, o->tipo, d.nt ? d.temps : NULL, d.nt, 1, visto_destinos());
    cat_historico_definir_id(o->imdb, o->tipo, 1);
    reacao_responder_tipo(o->imdb, o->tipo, o->titulo, r == SP_R_GOSTEI ? REACAO_GOSTEI : REACAO_NAO);
  }
  if (r == SP_R_GOSTEI) desc_scout_similares_pedir(o->imdb, o->tmdb, !strcmp(o->tipo, "series"), o->titulo);
  memset(&a, 0, sizeof a);
  a.icone = r == SP_R_NAO || r == SP_R_LARGUEI ? "pl_x" : r == SP_R_GOSTEI ? "pl_thumbs-up" : "pl_thumbs-down";
  a.frase = r == SP_R_NAO || r == SP_R_LARGUEI ? i18n("Menos títulos assim")
          : meio && ateT > 0 ? ate : meio ? i18n("Opinião anotada") : i18n("Marcado como assistido");
  if (meio && ateT > 0) snprintf(ate, sizeof ate, i18n("Visto até T%d E%d"), ateT, ateE);
  a.titulo = o->titulo; a.thumb = o->poster; a.arte = o->fundo;
  a.tipo = r == SP_R_NAO || r == SP_R_LARGUEI ? ILHA_INFO : ILHA_OK;
  a.desfazer = spDesfazer; a.ctx = &d; a.ctxN = sizeof d;
  ilhaacao_feita(&a);
}

// The card leaves at once; a mood title still has to learn its IMDb id, and is written when it arrives.
static void spResponder(int r) {
  MapaObra o;
  int meio = spPerg == SP_P_NOTA && spMeio;
  spPediuTrailer = 0;   // Casa (2026-12-11): any answer drops a pending "Trailer"
  if (spCol >= spN) return;
  // A double press does not answer the next title, which nobody has seen yet.
  if (spVoo.vivo && spVoo.t < SP_VOO_SELO) return;
  o = spItens[spCol];
  ilhaacao_abrir_sessao();   // the undo on offer is always the one of this answer
  spUlt = o; spUltTem = 1; spUltSalto = 0; spUltChip = spChipSel; spUltSessao = nv_perfil_sessao_ler();
  if (o.imdb[0]) spGravarResposta(&o, r, meio, spAteT, spAteE, spTemps, spTempsN);
  else {
    int i = 0;
    while (i < SP_PEND_MAX && spPend[i].vivo) i++;
    if (i == SP_PEND_MAX || !desc_scout_id_pedir(o.tmdb, !strcmp(o.tipo, "series"))) {
      ilha_acao("aj_info", i18n("Não foi possível agora. Tente novamente."), ILHA_ERRO, NULL, NULL, NULL);
      return;
    }
    spPend[i].o = o; spPend[i].r = r; spPend[i].meio = meio; spPend[i].ateT = spAteT; spPend[i].ateE = spAteE;
    memcpy(spPend[i].temps, spTemps, sizeof spTemps); spPend[i].tempsN = spTempsN;
    spPend[i].desde = SDL_GetTicks(); spPend[i].vivo = 1;
    spPend[i].sessao = nv_perfil_sessao_ler(); spPend[i].perfil = spForaPerfil;
  }
  spReordenar(&o, r == SP_R_QUERO || r == SP_R_GOSTEI ? 1 : -1);
  spVoo.o = o; spVoo.r = r; spVoo.t = 0.0f; spVoo.vivo = 1;
  spPerg = 0;
  spTirarAtual();
}

// Casa (2026-12-12): "Maybe later": next title, no opinion, and this one comes back at the end.
static void spPensar(void) {
  MapaObra o;
  if (spCol >= spN || (spVoo.vivo && spVoo.t < SP_VOO_SELO)) return;
  spPediuTrailer = 0;
  o = spItens[spCol];
  if (spSaltoN && !nv_perfil_sessao_atual(spSaltoSessao)) spSaltoN = 0;
  spSaltoSessao = nv_perfil_sessao_ler();
  spSaltoPor(&o);
  spUlt = o; spUltTem = 1; spUltSalto = 1; spUltChip = spChipSel; spUltSessao = spSaltoSessao;
  memmove(&spItens[spCol], &spItens[spCol + 1], (size_t)(spN - spCol - 1) * sizeof spItens[0]);
  spItens[spN - 1] = o;
  spVoo.o = o; spVoo.r = SP_R_PENSO; spVoo.t = 0.0f; spVoo.vivo = 1;
  spTrocaT = 0.0f;
}

static int spSerie(void) { return spCol < spN && !strcmp(spItens[spCol].tipo, "series"); }
static int spPergN(void) { return spPerg == SP_P_COMO ? 3 : spPerg == SP_P_ONDE ? 4 : 2; }

static void spPerguntar(int p) {
  spPerg = p;
  spPergFoco = 0;
  memset(spPergT, 0, sizeof spPergT);
}

// "How far did you get?": starts from what is already known, or from the first episode.
static void spPerguntarOnde(void) {
  const MapaObra *o = &spItens[spCol];
  spPerguntar(SP_P_ONDE);
  spTempsN = -1; spTempI = 0; spEp = 1;
  spTempsBilhete = desc_scout_temporadas_pedir(o->imdb, o->tmdb);
  if (!spTempsBilhete) spTempsN = 0;
}

// The seasons arrived. Without them there is no number to choose, and the opinion still counts.
static void spLerTemporadas(void) {
  const char *id;
  if (spPerg != SP_P_ONDE || spCol >= spN) return;
  if (spTempsN < 0) {
    spTempsN = desc_scout_temporadas_ler(spTempsBilhete, spTemps, SCOUT_TEMPS);
    if (spTempsN < 0) return;
    id = spItens[spCol].imdb;
    for (int i = 0; id[0] && i < spTempsN; i++)
      for (int k = 1; k <= spTemps[i].eps; k++)
        if (vistoep_estado(id, spTemps[i].num, k) == 1) { spTempI = i; spEp = k; }
  }
  if (spTempsN == 0) { spAteT = spAteE = 0; spPerguntar(SP_P_NOTA); }
}

static void spMudarEpisodio(int d) {
  if (spTempsN <= 0) return;
  if (spPergFoco == 0) {
    int i = spTempI + d;
    if (i < 0 || i >= spTempsN) return;
    spTempI = i;
    if (spEp > spTemps[i].eps) spEp = spTemps[i].eps;
  } else spEp = spEp + d < 1 ? spTemps[spTempI].eps : spEp + d > spTemps[spTempI].eps ? 1 : spEp + d;
}

static void spEventoPergunta(SDL_Keycode k) {
  if (k == SDLK_LEFT) { if (spPergFoco > 0) spPergFoco--; return; }
  if (k == SDLK_RIGHT) { if (spPergFoco < spPergN() - 1) spPergFoco++; return; }
  if (k == SDLK_UP || k == SDLK_DOWN) {
    if (spPerg == SP_P_ONDE) { if (spPergFoco < 2) spMudarEpisodio(k == SDLK_UP ? 1 : -1); }
    else if (k == SDLK_UP) spPerg = SP_P_NADA;
    return;
  }
  if (!ehOk(k) || spCol >= spN) return;
  if (spPerg == SP_P_NOTA) spResponder(spPergFoco ? SP_R_NGOSTEI : SP_R_GOSTEI);
  else if (spPerg == SP_P_ONDE) {
    if (spPergFoco < 2) { spPergFoco++; return; }
    if (spPergFoco == 2 && spTempsN <= 0) return;   // still on the way
    spAteT = spPergFoco == 2 ? spTemps[spTempI].num : 0;
    spAteE = spPergFoco == 2 ? spEp : 0;
    spPerguntar(SP_P_NOTA);
  } else if (!spSerie()) {
    spMeio = 0;
    spResponder(spPergFoco == 0 ? SP_R_GOSTEI : spPergFoco == 1 ? SP_R_NGOSTEI : SP_R_LARGUEI);
  } else if (spPergFoco == 2) spResponder(SP_R_LARGUEI);
  else {
    spMeio = spPergFoco == 1;
    spAteT = spAteE = 0;
    if (spMeio) spPerguntarOnde(); else spPerguntar(SP_P_NOTA);
  }
}

static void spTrParar(void);

static int scoutpag_voltar(void) {
  int p = spPerg;
  // Casa (2026-12-12): Back first closes the trailer she asked for.
  if (!p && spTr.pedido) { spTrParar(); return 1; }
  if (!p) return 0;
  if (p == SP_P_COMO) spPerg = SP_P_NADA;
  else if (p == SP_P_NOTA && spMeio && spTempsN > 0) { spPerguntar(SP_P_ONDE); }
  else { spPerguntar(SP_P_COMO); spPergFoco = spMeio; }
  return 1;
}

static void spPendFalhou(int i) {
  char k[24];
  spChaveTmdb(&spPend[i].o, k, sizeof k);
  spForaTirar(k);
  spForaGravar();
  spPend[i].vivo = 0;
  ilha_acao("aj_info", i18n("Não foi possível agora. Tente novamente."), ILHA_ERRO, NULL, NULL, NULL);
}

// Every frame, on any screen: leaving the page does not lose an answer.
void explorar_passo(void) {
  long tmdb;
  int serie, ha = 0;
  char imdb[24];
  for (int i = 0; i < SP_PEND_MAX; i++) {
    if (!spPend[i].vivo) continue;
    if (!nv_perfil_sessao_atual(spPend[i].sessao)) {
      // The list in memory is still the one of the profile that answered: the title comes back there.
      char k[24];
      spChaveTmdb(&spPend[i].o, k, sizeof k);
      if (spForaPerfil == spPend[i].perfil) { spForaTirar(k); spForaGravar(); }
      spPend[i].vivo = 0;
      continue;
    }
    if (SDL_GetTicks() - spPend[i].desde > 60000u && !ilhasalvar_pergunta_aberta()) { spPendFalhou(i); continue; }
    ha = 1;
  }
  // The "where to save?" question takes one title at a time: the next answers wait for it.
  if ((!ha && !spTr.idEm) || ilhasalvar_pergunta_aberta()) return;
  while (!ilhasalvar_pergunta_aberta() && desc_scout_id_ler(&tmdb, &serie, imdb, sizeof imdb)) {
    // Casa (2026-12-12): the trailer of a mood title waits for the same id.
    { char k[24];
      snprintf(k, sizeof k, "%c%ld", serie ? 's' : 'm', tmdb);
      if (spTr.idEm && !strcmp(k, spTr.chave)) {
        if (imdb[0]) { snprintf(spTr.imdb, sizeof spTr.imdb, "%s", imdb); spTr.idEm = 0; }
        else spTr.idEm = SDL_GetTicks() - SP_TR_ID - 1u;   // there is none
      } }
    for (int i = 0; i < SP_PEND_MAX; i++) {
      if (!spPend[i].vivo || spPend[i].o.tmdb != tmdb || !strcmp(spPend[i].o.tipo, "series") != serie) continue;
      if (!imdb[0]) { spPendFalhou(i); break; }
      snprintf(spPend[i].o.imdb, sizeof spPend[i].o.imdb, "%s", imdb);
      spPend[i].vivo = 0;
      spForaPor(imdb);
      spForaGravar();
      spGravarResposta(&spPend[i].o, spPend[i].r, spPend[i].meio, spPend[i].ateT, spPend[i].ateE,
                       spPend[i].temps, spPend[i].tempsN);
      break;
    }
  }
}

// --- the trailer on the page ------------------------------------------------------------
// Casa (2026-12-12): owner's request. Same sources and same order as the highlight of the home
// (home_trailer_passo_), on the whole screen and behind the text.

static int spTrNosso(void) {
  return trailer_aberto() && !trailer_cheia() && trailer_dono() == TRAILER_DONO_EXPLORAR;
}

static GfxRect spTrTela(void) { return (GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }; }

// The art comes back over the video, and only then the player closes.
static void spTrParar(void) {
  spTr.pedido = 0; spTr.tentado = 1; spTr.fecha = 1;
}

static void spTrSemFonte(void) {
  if (spTr.pedido) ilha_acao("aj_info", i18n("Trailer não disponível"), ILHA_INFO, NULL, NULL, NULL);
  printf("[trailer] scopri: sem fonte (%s)\n", spTr.imdb[0] ? spTr.imdb : spTr.chave);
  fflush(stdout);
  spTr.pedido = 0; spTr.tentado = 1;
}

static void spTrFalhou(void) {
  spTr.aberto = 0; spTr.preparaAte = 0;
  spTr.falhas |= 1u << spTr.qual;
  if (!trailerfonte_depois_destaque(trailerfonte_ajuste(), trailerfonte_tizen(), spTr.qual)) spTrSemFonte();
}

static void spTrBotao(void) {
  if (!trailer_suportado()) {   // no video plane here: the title page opens the browser, as before
    spUltTem = 0; spPediuTrailer = 1;
    abrirPagina(&spItens[spCol]);
    if (!pediuAbrir && !abrindo) spPediuTrailer = 0;
    return;
  }
  if (!spTr.fecha && spTrNosso() && !spTr.pedido && !trailer_com_som() &&
      trailerfonte_com_som(trailerfonte_tizen()) && trailer_continuar(spTrTela(), 1)) { spTr.pedido = 1; return; }
  if (!spTr.fecha && (spTrNosso() || spTr.pedido)) { spTrParar(); return; }
  if (spTr.fecha && spTr.pedido) { spTr.pedido = 0; return; }
  spTr.pedido = 1; spTr.tentado = 0; spTr.falhas = 0;
  if (!spTr.imdb[0]) spTr.idEm = 0;
  spTr.buscaEm = 0;
}

static void spTrAbrir(const MapaObra *o, Uint32 agora) {
  TrailerCandidatos c;
  TrailerDecisao d;
  const char *u = NULL, *id = spTr.imdb;
  int qual = 0, venceu = agora - spTr.buscaEm >= SP_TR_JANELA;
  (void)o;
  memset(&c, 0, sizeof c);
  c.apple = trailerapple_url(id);
  c.appleRespondeu = trailerapple_respondeu(id) || venceu;
  if (!trailerfonte_tizen() || trailerfonte_imdb_tizen()) {
    c.imdb = trailerimdb_url(id, NULL);
    c.imdbRespondeu = trailerimdb_respondeu(id) || venceu;
  } else c.imdbRespondeu = 1;
#ifdef __ANDROID__
  { char k[16];
    int tmdbOk = desc_chave_tmdb()[0] && ajustes_tmdb_trailers();
    int pref = tmdbOk ? extras_hero_trailer_idioma_preferido(id) : 0, i = 0;
    while (tmdbOk && i < 3 && extras_hero_trailer_obter_i(id, i, k, sizeof k) && trailerytb_removido(k) &&
           extras_hero_trailer_obter_i(id, i + 1, k, sizeof k)) i++;
    if (tmdbOk && i > 0 && pref >= 0) pref = extras_hero_trailer_idioma_preferido_i(id, i);
    if (tmdbOk && extras_hero_trailer_obter_i(id, i, k, sizeof k)) {
      trailerytb_pedir(k);
      c.youtube = trailerytb_url(k);
      c.youtubeRespondeu = trailerytb_respondeu(k) || venceu;
      if (pref > 0 && !c.youtube) pref = c.youtubeRespondeu ? 0 : -1;
    } else c.youtubeRespondeu = !tmdbOk || pref >= 0 || venceu;
    c.youtubeIdiomaPreferido = pref < 0 && venceu ? 0 : pref; }
#else
  c.youtubeRespondeu = 1;
#endif
  if (spTr.falhas & (1u << TRF_APPLE)) { c.apple = NULL; c.appleRespondeu = c.appleFalhou = 1; }
  if (spTr.falhas & (1u << TRF_IMDB)) { c.imdb = NULL; c.imdbRespondeu = 1; }
  if (spTr.falhas & (1u << TRF_YOUTUBE)) { c.youtube = NULL; c.youtubeRespondeu = 1; c.youtubeIdiomaPreferido = 0; }
  // By itself only the chosen language, as everywhere; asked with the button, any trailer is better than none.
  trailerfonte_definir_so_idioma(!spTr.pedido && extras_trailer_so_idioma());
  d = trailerfonte_escolher_destaque(trailerfonte_ajuste(), trailerfonte_tizen(), &c, &u, &qual);
  if (d == TRF_ESPERA && !venceu) return;
  if (d != TRF_ABRE || !u) { spTrSemFonte(); return; }
  spTr.qual = qual;
  spTr.preparaAte = agora + NV_TRAILER_HERO_PREPARA_MS;
  printf("[trailer] scopri: abre %s %s (%s)\n", trailerfonte_nome(qual), id, spTr.pedido ? "pedido" : "sozinho");
  fflush(stdout);
  if (player_retido()) player_descartar_retido();   // the film kept warm holds the video plane
  trailer_abrir(u, spTrTela(), (spTr.pedido || ajustes_trailer_som()) && trailerfonte_com_som(trailerfonte_tizen()), 0);
  trailer_marcar_dono(TRAILER_DONO_EXPLORAR, id);
  if (trailer_aberto()) spTr.aberto = 1; else spTrFalhou();
}

static void spTrBuscar(const MapaObra *o, Uint32 agora) {
  int serie = !strcmp(o->tipo, "series");
  char ano[16] = "";
  if (!spTr.imdb[0]) {
    if (o->imdb[0]) snprintf(spTr.imdb, sizeof spTr.imdb, "%s", o->imdb);
    else if (!spTr.idEm) {
      if (o->tmdb > 0 && desc_scout_id_pedir(o->tmdb, serie)) spTr.idEm = agora ? agora : 1u;
      else spTrSemFonte();
      return;
    } else {
      if (agora - spTr.idEm > SP_TR_ID) { spTr.idEm = 0; spTrSemFonte(); }
      return;
    }
  }
  if (spTr.buscaEm) return;
  spTr.buscaEm = agora ? agora : 1u;
  if (o->ano) snprintf(ano, sizeof ano, "%d", o->ano);
  trailerapple_pedir(spTr.imdb, o->titulo, ano, serie);
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
  extras_hero_trailer_pedir(spTr.imdb, serie, o->tmdb);
#endif
  if (!trailerfonte_tizen() || trailerfonte_imdb_tizen()) trailerimdb_pedir(spTr.imdb);
}

int explorar_quer_trailer(void) { return spTr.pedido && !spTrNosso(); }

// Every frame. `porque` = what is in front of the page (NULL = nothing), as in home_trailer_passo.
void explorar_trailer_passo(const char *porque, float dt, Uint32 agora) {
  const MapaObra *o;
  char k[24] = "";
  int nosso = spTrNosso(), reduzida = ajustes_animacoes_reduzidas();
  if (porque || !ajustes_home_nuviofy() || modo != MODO_CLIMAS || !trailer_suportado()) {
    if (nosso) trailer_fechar();
    if (spTr.pedido && porque && !strcmp(porque, "player"))
      ilha_acao("aj_info", i18n("Feche o vídeo no mini player para ver o trailer"), ILHA_INFO, NULL, NULL, NULL);
    // Coming back to the same title the trailer does not start again by itself.
    if (spTr.aberto) spTr.tentado = 1;
    spTr.pedido = spTr.fecha = spTr.aberto = 0;
    spTr.desde = agora;
    spTrFade = 0.0f;
    return;
  }
  o = spCol < spN ? &spItens[spCol] : NULL;
  if (o) spChave(o, k, sizeof k);
  if (strcmp(k, spTr.chave)) {
    int fecha = nosso;
    memset(&spTr, 0, sizeof spTr);
    snprintf(spTr.chave, sizeof spTr.chave, "%s", k);
    spTr.desde = agora;
    spTr.fecha = fecha;
  }
  if (spTr.fecha) {
    spTrFade = reduzida ? 0.0f : anim_mola(spTrFade, 0.0f, dt, 10.0f);
    if (nosso && spTrFade > 0.02f) return;
    if (nosso) trailer_fechar();
    spTrFade = 0.0f; spTr.fecha = spTr.aberto = 0;
    nosso = 0;
  }
  if (nosso && trailer_tocando()) spTr.preparaAte = 0;
  if (nosso && spTr.preparaAte && (Sint32)(agora - spTr.preparaAte) >= 0) {
    trailer_fechar();
    nosso = 0;
    spTrFalhou();
  } else if (spTr.aberto && !nosso) {   // closed by the player: an error tries the next source, the end does not
    if (trailer_falhou()) spTrFalhou();
    else { spTr.aberto = 0; spTr.tentado = 1; spTr.pedido = 0; }
  }
  if (o && !nosso && !spTr.tentado) {
    int sozinho = ajustes_trailer_hero() || ajustes_trailer_cartaz();
    // The ten seconds are of quiet: questions, moods and the side menu start them again.
    if (!spTr.pedido && (spPerg || spLinha != SP_L_BOTOES || menu_aberto())) spTr.desde = agora;
    if (spTr.pedido || (sozinho && agora - spTr.desde >= SP_TR_BUSCA)) {
      spTrBuscar(o, agora);
      if (spTr.buscaEm && !spTr.tentado && (spTr.pedido || agora - spTr.desde >= SP_TR_AUTO)) spTrAbrir(o, agora);
    }
  }
  { float alvo = spTrNosso() && trailer_tocando() && trailer_mostra_video() ? 1.0f : 0.0f;
    spTrFade = reduzida ? alvo : anim_mola(spTrFade, alvo, dt, alvo > 0.5f ? 3.5f : 8.0f);
    if (alvo > 0.5f && spTrFade > 0.99f) spTrFade = 1.0f; }
}

// Similar titles that arrived: right after the one on screen, and first when the list is rebuilt.
static void spSimilares(void) {
  static CatItem v[5];
  char de[120];
  int n;
  if (spSimN && !nv_perfil_sessao_atual(spSimSessao)) spSimN = 0;
  n = desc_scout_similares_ler(v, 5, de, sizeof de);
  for (int i = n - 1; i >= 0; i--) {
    MapaObra o;
    mapa_obra_do_item(&v[i], &o);
    if (!o.imdb[0] || spRepetido(&o) || spEstaFora(&o)) continue;
    { int k = 0;
      while (k < spSimN && !spMesma(&spSim[k].o, &o)) k++;
      if (k < spSimN) continue; }
    if (spSimN == SP_SIM_MAX) spSimN--;
    memmove(&spSim[1], &spSim[0], (size_t)spSimN * sizeof spSim[0]);
    spSim[0].o = o;
    snprintf(spSim[0].de, sizeof spSim[0].de, "%s", de);
    spSimN++;
    spSimSessao = nv_perfil_sessao_ler();
    if (spChipSel > 0 || !spTipoOk(&o)) continue;   // a mood list keeps only its own titles
    { int p = spN > 0 ? 1 : 0;
      if (spN == SP_MAX) spN--;
      memmove(&spItens[p + 1], &spItens[p], (size_t)(spN - p) * sizeof spItens[0]);
      spItens[p] = o;
      spN++; }
  }
}

// --- life cycle --------------------------------------------------------------------------

static void scoutpag_iniciar(void) {
  spLinha = SP_L_BOTOES; spAba = 0; spCol = 0; spN = 0; spBotao = SP_B_TRAILER;
  spChipFoco = spChipSel = 0; spPediuTrailer = 0; spUltTem = 0;
  spChipRolar = 0.0f; spTrocaT = 1.0f; spPerg = 0; spVoo.vivo = 0;
  memset(&spTr, 0, sizeof spTr); spTrFade = 0.0f;
  memset(spBotT, 0, sizeof spBotT);
  spHeroUrl[0] = spHeroAnt[0] = 0; spHeroA = 1.0f;
  spSimilares();
  spMontar();
}

static void scoutpag_evento(SDL_Keycode k) {
  if (spLinha == SP_L_ABAS) {
    if (k == SDLK_LEFT) { if (spAba > 0) { spAba--; spCol = 0; spMontar(); spTrocaT = 0.0f; } else sair = 1; }
    else if (k == SDLK_RIGHT && spAba < 2) { spAba++; spCol = 0; spMontar(); spTrocaT = 0.0f; }
    else if (k == SDLK_DOWN) { spLinha = SP_L_CHIPS; spChipFoco = spChipSel; }
    // Casa (2026-12-15): UP from the tabs had nowhere to go, so the top bar could not be reached from
    // Discover (owner, 15/12). Leaving upwards lets the router open the bar (saiuPorCima).
    else if (k == SDLK_UP) sair = 1;
  } else if (spLinha == SP_L_CHIPS) {
    if (k == SDLK_LEFT) { if (spChipFoco > 0) spChipFoco--; else sair = 1; }
    else if (k == SDLK_RIGHT && spChipFoco < spChips() - 1) spChipFoco++;
    else if (k == SDLK_UP) spLinha = SP_L_ABAS;
    else if (k == SDLK_DOWN && spN > 0) spLinha = SP_L_BOTOES;
    else if (ehOk(k)) { spEscolherChip(spChipFoco); if (spN > 0) spLinha = SP_L_BOTOES; }
  } else {
    if (spPerg) { spEventoPergunta(k); return; }
    if (k == SDLK_LEFT) { if (spBotao > 0) spBotao--; else sair = 1; }
    else if (k == SDLK_RIGHT && spBotao < SP_BOTOES - 1) spBotao++;
    else if (k == SDLK_UP) { spLinha = SP_L_CHIPS; spChipFoco = spChipSel; }
    else if (k == SDLK_DOWN && spPodeAnular()) spAnular();
    else if (!ehOk(k) || spCol >= spN) return;
    else if (spBotao == SP_B_NAO) spResponder(SP_R_NAO);
    else if (spBotao == SP_B_PENSO) spPensar();
    else if (spBotao == SP_B_VISTO) {
      if (spVoo.vivo && spVoo.t < SP_VOO_SELO) return;
      spPerguntar(SP_P_COMO);
    }
    else if (spBotao == SP_B_TRAILER) spTrBotao();
    else if (spBotao == SP_B_DETALHES) { spUltTem = 0; spPediuTrailer = 0; abrirPagina(&spItens[spCol]); }
    else spResponder(SP_R_QUERO);
  }
}

static void scoutpag_atualizar(float dt, int climasMudou) {
  int reduzida = ajustes_animacoes_reduzidas();
  spSimilares();
  spLerTemporadas();
  if (climasMudou || (spChipSel == 0 && ((unsigned)cat_n() != spCatN || desc_scout_versao() != spGostoV))) spMontar();
  // Casa (2026-12-12): the list learns from the answers while she plays, and before it runs out.
  if (spNovas && (spNovas >= SP_NOVAS_MAX || (spChipSel == 0 && spN < 8)) && desc_scout_refazer()) spNovas = 0;
  if (spN > 0 && spCol < spN && strcmp(spHeroUrl, spItens[spCol].fundo)) {
    snprintf(spHeroAnt, sizeof spHeroAnt, "%s", spHeroUrl);
    snprintf(spHeroUrl, sizeof spHeroUrl, "%s", spItens[spCol].fundo);
    spHeroA = spHeroAnt[0] && !reduzida ? 0.0f : 1.0f;
  }
  spHeroA = reduzida ? 1.0f : anim_mola(spHeroA, 1.0f, dt, 6.0f);
  spTrocaT = reduzida ? 1.0f : anim_mola(spTrocaT, 1.0f, dt, 7.0f);
  for (int i = 0; i < SP_BOTOES; i++) {
    float alvo = spLinha == SP_L_BOTOES && i == spBotao ? 1.0f : 0.0f;
    spBotT[i] = reduzida ? alvo : anim_mola(spBotT[i], alvo, dt, 14.0f);
  }
  for (int i = 0; i < SP_PERG_N; i++) {
    float alvo = spPerg && i == spPergFoco ? 1.0f : 0.0f;
    spPergT[i] = reduzida ? alvo : anim_mola(spPergT[i], alvo, dt, 14.0f);
  }
  if (spVoo.vivo) { spVoo.t += dt; if (spVoo.t >= SP_VOO_FIM) spVoo.vivo = 0; }
  // Chip row: keeps the focused chip on screen.
  { float x = 0.0f, w = 0.0f, total = 0.0f, visivel = EX_DIR - SP_X;
    for (int i = 0; i < spChips(); i++) {
      float l = spChipLarg(i);
      if (i == spChipFoco) { x = total; w = l; }
      total += l + SP_CHIP_GAP;
    }
    float alvo = spChipRolar;
    if (x - spChipRolar < 0.0f) alvo = x;
    if (x + w - spChipRolar > visivel) alvo = x + w - visivel;
    alvo = anim_clamp(alvo, 0.0f, fmaxf(0.0f, total - SP_CHIP_GAP - visivel));
    spChipRolar = reduzida ? alvo : anim_mola(spChipRolar, alvo, dt, 12.0f); }
}

// --- drawing ----------------------------------------------------------------------------

static void spArte(const char *url, float a) {
  GLuint t = url && url[0] ? tex_obter_hero(url) : 0;
  if (!t || a <= 0.004f) return;
  gfx_tex_aspect_atual = tex_aspecto(url);
  gfx_rect((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, t, GFX_HERO_CHEIO,
           0.0f, 0.0f, 0, 0, 0, 0, 0, a);
  gfx_tex_aspect_atual = 0.0f;
}

// Casa (2026-12-11): plrui_kicker uses TXT_MINI, too small from the sofa; same look in 22 px.
static void spKicker(const char *s, float x, float y, int c, float a) {
  char up[200];
  idioma_maiusc(up, sizeof up, s);
  txt_tracking(TXT_CAPTION, up, c, c, c + 4, x, y, a, 1.8f);
}

static void spDesenharAbas(float a) {
  static const char *nomes[3] = { "Tudo", "Filmes", "Séries" };
  float x = SP_X;
  for (int i = 0; i < 3; i++) {
    int sel = i == spAba, foco = sel && spLinha == SP_L_ABAS;
    TxtLinha l = txt_linha(TXT_HEADLINE, i18n(nomes[i]),
                           foco ? 20 : 255, foco ? 20 : 255, foco ? 24 : 255, 255);
    GfxRect p = { x - 22.0f, SP_ABAS_Y - 10.0f, l.w + 44.0f, l.h + 20.0f };
    if (foco) gfx_cor(p, 0.5f, 0.96f, 0.96f, 0.97f, a);
    txt_desenhar_alpha(l, x, SP_ABAS_Y, a * (sel ? 1.0f : 0.55f));
    if (sel && !foco) gfx_cor((GfxRect){ x, SP_ABAS_Y + l.h + 8.0f, l.w, 3.0f }, 0.5f, 1, 1, 1, a);
    x += l.w + 56.0f;
  }
}

static void spDesenharChips(float a) {
  float x = SP_X - spChipRolar;
  gfx_recorte(SP_X - 30.0f, SP_CHIP_Y - 10.0f, EX_DIR - SP_X + 60.0f, SP_CHIP_H + 20.0f);
  for (int i = 0; i < spChips(); i++) {
    float w = spChipLarg(i);
    int foco = spLinha == SP_L_CHIPS && i == spChipFoco, sel = i == spChipSel;
    GfxRect r = { x, SP_CHIP_Y, w, SP_CHIP_H };
    if (x + w > SP_X - 40.0f && x < EX_DIR + 40.0f) {
      int c = foco ? 18 : 240;
      if (foco) gfx_cor(r, 0.5f, 0.97f, 0.97f, 0.98f, a);
      else gfx_cor(r, 0.5f, 1, 1, 1, a * (sel ? 0.24f : 0.08f));
      // Casa (2026-12-11): the owner could barely read the mood names at 22 px; now 28 px.
      TxtLinha l = txt_linha(TXT_CALLOUT, spChipNome(i), c, c, c + 4, 255);
      txt_desenhar_alpha(l, x + 24.0f, SP_CHIP_Y + (SP_CHIP_H - l.h) * 0.5f, a * (foco || sel ? 1.0f : 0.75f));
    }
    x += w + SP_CHIP_GAP;
  }
  gfx_sem_recorte();
}

static void spDesenharHero(float a) {
  const MapaObra *o;
  char meta[96];
  float ar, ag, ab, x, y = SP_KICK_Y;
  if (spCol >= spN) return;
  o = &spItens[spCol];
  // A new title slides in from the right while it fades in.
  x = SP_X + (1.0f - spTrocaT) * 36.0f;
  a *= spTrocaT;
  ajustes_acento(&ar, &ag, &ab);
  metaObra(o, meta, sizeof meta);
  // Casa (2026-12-12): a long title gets a smaller size before it is cut.
  TxtEstilo et = txt_linha(TXT_TITULO1, o->titulo, 255, 255, 255, 255).w <= SP_TEXTO_W ? TXT_TITULO1
               : txt_linha(TXT_TITULO2, o->titulo, 255, 255, 255, 255).w <= SP_TEXTO_W ? TXT_TITULO2 : TXT_TITULO3;
  TxtLinha t = txt_linha_corta(et, o->titulo, 255, 255, 255, 255, SP_TEXTO_W);
  TxtLinha m = txt_linha_corta(TXT_HERO_META, meta, 214, 216, 224, 255, SP_TEXTO_W);
  TxtLinha p = txt_linha_corta(TXT_CALLOUT, spPorque(o), 244, 244, 246, 255, SP_TEXTO_W - 60.0f);
  TxtLinha q = txt_linha(TXT_CAPTION, i18n("Por que te sugiro"), 196, 198, 206, 255);
  float cx = q.h + p.h + 34.0f;   // height of the "why" box
  // Casa (2026-12-12): the block is measured first and starts higher when it is tall (large text,
  // two lines of synopsis), so the synopsis never ends up glued to the buttons.
  { float h = 40.0f + t.h + 12.0f + m.h + 24.0f + cx + 22.0f, topo;
    if (o->sinopse[0])
      h += sinopse_bloco_corta(TXT_HERO_SIN, o->sinopse, 226, 228, 234, -1.0f, 0.0f, SP_TEXTO_W - 60.0f, 31.0f, 0.0f, 2);
    topo = SP_BOT_Y - SP_SIN_VAO - h;
    if (topo < SP_CHIP_Y + SP_CHIP_H + 24.0f) topo = SP_CHIP_Y + SP_CHIP_H + 24.0f;
    if (topo < y) y = topo; }
  spKicker(spChipNome(spChipSel), x, y, 230, a * 0.75f);
  y += 40.0f;
  txt_desenhar_alpha(t, x, y, a);
  y += t.h + 12.0f;
  txt_desenhar_alpha(m, x, y, a);
  y += m.h + 24.0f;
  // "Why I suggest it": a quiet glass box with an accent bar, the reason on one line.
  // Casa (2026-12-12): the bar floats inside the box (same as the notices of the island); glued to
  // the edge its straight corners stuck out of the rounded ones.
  { float w = fmaxf(p.w, q.w) + 56.0f;
    gfx_cor((GfxRect){ x, y, w, cx }, 14.0f / cx, 0, 0, 0, a * 0.38f);
    gfx_cor((GfxRect){ x + 12.0f, y + 14.0f, 4.0f, cx - 28.0f }, 0.5f, ar, ag, ab, a);
    txt_desenhar_alpha(q, x + 30.0f, y + 13.0f, a);
    txt_desenhar_alpha(p, x + 30.0f, y + 13.0f + q.h + 6.0f, a);
    y += cx + 22.0f; }
  if (o->sinopse[0])
    sinopse_bloco_corta(TXT_HERO_SIN, o->sinopse, 226, 228, 234, x, y, SP_TEXTO_W - 60.0f, 31.0f, a, 2);
}

// Casa (2026-12-12): a pill with a number that Up and Down change. Its width is the one of the widest
// number it can hold, so nothing beside it moves while she scrolls.
static float spPassador(float x, const char *fmt, int v, int teto, int foco, float f, float a) {
  char s[64], maior[64];
  int c = foco ? 20 : 240;
  float w;
  snprintf(maior, sizeof maior, i18n(fmt), teto > 999 ? 8888 : teto > 99 ? 888 : 88);
  if (v > 0) snprintf(s, sizeof s, i18n(fmt), v);
  else snprintf(s, sizeof s, "…");
  w = (float)txt_linha(TXT_G21B, maior, 255, 255, 255, 255).w + 56.0f;
  if (foco) gfx_cor((GfxRect){ x, SP_BOT_Y, w, 60.0f }, 0.5f, 0.97f, 0.97f, 0.98f, a);
  else plrui_botao_repouso((GfxRect){ x, SP_BOT_Y, w, 60.0f }, a);
  { TxtLinha l = txt_linha(TXT_G21B, s, c, c, c, 255);
    txt_desenhar_alpha(l, x + (w - l.w) * 0.5f, SP_BOT_Y + (60.0f - l.h) * 0.5f, a); }
  if (f > 0.01f) {
    gfx_icone((GfxRect){ x + w * 0.5f - 11.0f, SP_BOT_Y - 28.0f, 22.0f, 22.0f }, "aj_arrow-up", 1, 1, 1, a * f);
    gfx_icone((GfxRect){ x + w * 0.5f - 11.0f, SP_BOT_Y + 66.0f, 22.0f, 22.0f }, "aj_arrow-down", 1, 1, 1, a * f);
  }
  return w;
}

static void spDesenharPergunta(float a) {
  static const char *serie[3] = { "Terminei", "Ainda estou vendo", "Larguei" };
  static const char *filme[3] = { "Gostei", "Não gostei", "Não terminei" };
  static const char *is[3] = { "aj_check", "aj_play", "pl_x" }, *im[3] = { "pl_thumbs-up", "pl_thumbs-down", "pl_x" };
  const char *const *rot = spPerg == SP_P_COMO && spSerie() ? serie : filme;
  const char *const *ico = rot == serie ? is : im;
  const char *q = spPerg == SP_P_ONDE ? "Até onde?" : rot == serie ? "Em que ponto está?" : "O que achou?";
  TxtLinha l = txt_linha(TXT_CALLOUT, i18n(q), 244, 244, 246, 255);
  float x = SP_X;
  txt_desenhar_alpha(l, x, SP_BOT_Y + (60.0f - l.h) * 0.5f, a);
  x += l.w + 28.0f;
  if (spPerg == SP_P_ONDE) {
    int ok = spTempsN > 0, teto = 0;
    for (int i = 0; i < spTempsN; i++) if (spTemps[i].eps > teto) teto = spTemps[i].eps;
    x += spPassador(x, "Temporada %d", ok ? spTemps[spTempI].num : 0, 88, spPergFoco == 0, spPergT[0], a) + SP_BOT_GAP;
    x += spPassador(x, "Episódio %d", ok ? spEp : 0, teto, spPergFoco == 1, spPergT[1], a) + SP_BOT_GAP;
    x += plrui_botao(x, SP_BOT_Y, i18n("Confirmar"), "aj_check", spPergT[2], a * (ok ? 1.0f : 0.5f)) + SP_BOT_GAP;
    plrui_botao(x, SP_BOT_Y, i18n("Não lembro"), NULL, spPergT[3], a);
    return;
  }
  for (int i = 0; i < spPergN(); i++)
    x += plrui_botao(x, SP_BOT_Y, i18n(rot[i]), ico[i], spPergT[i], a) + SP_BOT_GAP;
}

// Casa (2026-12-12): six answers, each a circle with its name always under it. Nothing changes size or
// moves with the focus, only the color (owner's rule).
static void spDesenharBotoes(float a) {
  static const char *rot[SP_BOTOES] = { "Não é pra mim", "Já assisti", "Vou pensar", "Trailer", "Detalhes", "Quero assistir" };
  static const char *ico[SP_BOTOES] = { "pl_x", "aj_eye", "aj_clock", "aj_clapperboard", "pl_info", "aj_heart" };
  if (spPerg) { spDesenharPergunta(a); return; }
  for (int i = 0; i < SP_BOTOES; i++) {
    float cx = SP_X + SP_BOT_D * 0.5f + 34.0f + SP_BOT_PASSO * i, f = spBotT[i], c = 0.94f - 0.86f * f, g = SP_BOT_D * 0.5f - 15.0f;
    GfxRect d = { cx - SP_BOT_D * 0.5f, SP_BOT_Y, SP_BOT_D, SP_BOT_D }, k = { cx - 15.0f, SP_BOT_Y + g, 30.0f, 30.0f };
    const char *nome = rot[i], *icone = ico[i];
    TxtLinha l;
    if (i == SP_B_TRAILER && !spTr.fecha) {
      if (spTr.pedido && !spTrNosso()) icone = "aj_loader";
      else if (spTrNosso() && (spTr.pedido || trailer_com_som())) { icone = "mus_square"; nome = "Parar"; }
    }
    if (f < 0.99f) plrui_botao_repouso(d, a * (1.0f - f));
    if (f > 0.01f) gfx_cor(d, 0.5f, 0.97f, 0.97f, 0.98f, a * f);
    if (!strcmp(icone, "aj_loader")) gfx_girar(tempo * 5.0f, cx, SP_BOT_Y + SP_BOT_D * 0.5f);
    gfx_icone(k, icone, c, c, c, a);
    if (!strcmp(icone, "aj_loader")) gfx_sem_girar();
    l = txt_linha_corta(TXT_CAPTION, i18n(nome), 244, 244, 246, 255, SP_BOT_PASSO - 14.0f);
    txt_desenhar_alpha(l, cx - l.w * 0.5f, SP_BOT_Y + SP_BOT_D + 10.0f, a * (0.72f + 0.28f * f));
  }
}

// --- the cards ------------------------------------------------------------------------

// The poster at the size of the card; while it arrives, the small one the strip below already has.
static void spPoster(const MapaObra *o, GfxRect r, float a) {
  char peq[NV_ARTE_URL_MAX], url[NV_ARTE_URL_MAX];
  const char *u = posterEmPe(o, posterprov_card(o->imdb, o->tmdb, o->tipo, o->poster)), *p;
  GLuint t;
  snprintf(peq, sizeof peq, "%s", u ? u : "");
  snprintf(url, sizeof url, "%s", peq);
  if ((p = strstr(peq, "image.tmdb.org")) && (p = strstr(p, "/w342/"))) memcpy(url + (p - peq), "/w500/", 6);
  t = url[0] ? tex_obter_larg(url, SP_CARD_W) : 0;
  if (!t && peq[0]) {
    if (strcmp(url, peq)) { t = tex_obter_larg(peq, EX_TEX_LARG); snprintf(url, sizeof url, "%s", peq); }
    else t = tex_obter_larg_qualquer(peq, SP_CARD_W);
  }
  if (!t) { gfx_cor(r, 22.0f / r.w, 0.11f, 0.11f, 0.13f, a); return; }
  gfx_card_forcar_cover_atual = 1.0f;
  gfx_tex_aspect_atual = tex_aspecto(url);
  gfx_rect(r, t, GFX_CARD, 0.0f, 0, 0, 22.0f / r.w, 1, 1, 1, a);
  gfx_tex_aspect_atual = 0.0f;
  gfx_card_forcar_cover_atual = 0.0f;
}

static GfxRect spCarta(float esc, float dx, float dy) {
  float w = SP_CARD_W * esc, h = SP_CARD_H * esc;
  return (GfxRect){ SP_CARD_X + (SP_CARD_W - w) * 0.5f + dx, SP_CARD_Y + (SP_CARD_H - h) * 0.5f + dy, w, h };
}

static void spSombra(GfxRect r, float a) {
  gfx_rect((GfxRect){ r.x - 46.0f, r.y - 26.0f, r.w + 92.0f, r.h + 92.0f }, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, 0, 0, 0, 0.5f * a);
}

static void spDesenharCartas(float a) {
  if (spCol + 1 < spN) {
    GfxRect r = spCarta(0.92f, 34.0f, 0.0f);
    spPoster(&spItens[spCol + 1], r, a);
    gfx_cor(r, 22.0f / r.w, 0, 0, 0, 0.45f * a);
  }
  if (spCol < spN) {
    // The one that was behind comes forward.
    float k = 1.0f - spTrocaT;
    GfxRect r = spCarta(1.0f - 0.08f * k, 34.0f * k, 0.0f);
    spSombra(r, a);
    spPoster(&spItens[spCol], r, a);
  }
}

static void spDesenharAnular(float a) {
  TxtLinha l;
  float w, x, y = SP_CARD_Y + SP_CARD_H + 26.0f;
  if (!spPodeAnular() || spLinha != SP_L_BOTOES || spPerg) return;
  l = txt_linha(TXT_CAPTION, i18n("Desfazer"), 226, 228, 234, 255);
  w = 28.0f + 10.0f + l.w;
  x = SP_CARD_X + (SP_CARD_W - w) * 0.5f;
  gfx_icone((GfxRect){ x, y + (l.h - 26.0f) * 0.5f, 26.0f, 26.0f }, "aj_arrow-down", 0.88f, 0.89f, 0.92f, a);
  txt_desenhar_alpha(l, x + 38.0f, y, a);
}

static void spDesenharVoo(void) {
  static const float cor[SP_R_N][3] = { { 0.93f, 0.16f, 0.20f }, { 1.0f, 0.33f, 0.58f }, { 0.20f, 0.78f, 0.45f },
                                        { 0.93f, 0.16f, 0.20f }, { 0.93f, 0.16f, 0.20f }, { 0.48f, 0.53f, 0.62f } };
  static const char *ico[SP_R_N] = { "pl_x", "aj_heart", "pl_thumbs-up", "pl_thumbs-down", "pl_x", "aj_clock" };
  int penso = spVoo.r == SP_R_PENSO;   // Casa (2026-12-12): neither left nor right, it goes up
  const float *c = cor[spVoo.r];
  float dir = spVoo.r == SP_R_QUERO || spVoo.r == SP_R_GOSTEI ? 1.0f : -1.0f;
  float s = anim_clamp(spVoo.t / SP_VOO_SELO, 0.0f, 1.0f);
  float u = anim_clamp((spVoo.t - SP_VOO_SELO) / (SP_VOO_FIM - SP_VOO_SELO), 0.0f, 1.0f);
  float a = 1.0f - anim_clamp((u - 0.55f) / 0.45f, 0.0f, 1.0f), q = u * u, luz = 1.0f - (1.0f - s) * (1.0f - s), d;
  GfxRect r;
  if (!spVoo.vivo) return;
  if (ajustes_animacoes_reduzidas()) q = 0.0f;   // stamped and faded in place
  r = penso ? spCarta(1.0f, 0.0f, -760.0f * q) : spCarta(1.0f, dir * 820.0f * q, 70.0f * q);
  if (q > 0.0f && !penso) gfx_girar(dir * 0.30f * q, r.x + r.w * 0.5f, r.y + r.h);
  // Colored light around the card, the poster, a veil of the same color and the stamp.
  gfx_rect((GfxRect){ r.x - 120.0f, r.y - 120.0f, r.w + 240.0f, r.h + 240.0f }, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f,
           c[0], c[1], c[2], 0.75f * luz * a);
  spPoster(&spVoo.o, r, a);
  gfx_cor(r, 22.0f / r.w, c[0], c[1], c[2], 0.34f * luz * a);
  gfx_anel(r, 22.0f / r.w, 5.0f, c[0], c[1], c[2], luz * a);
  d = 148.0f * (1.35f - 0.35f * luz);
  { GfxRect k = { r.x + (r.w - d) * 0.5f, r.y + (r.h - d) * 0.5f, d, d };
    gfx_cor(k, 0.5f, c[0], c[1], c[2], 0.95f * luz * a);
    gfx_icone((GfxRect){ k.x + d * 0.27f, k.y + d * 0.27f, d * 0.46f, d * 0.46f }, ico[spVoo.r], 1, 1, 1, luz * a); }
  if (q > 0.0f && !penso) gfx_sem_girar();
}

static void spDesenharFila(float a) {
  int n = spN - spCol - 1;
  float x = SP_X;
  if (n <= 0) return;
  if (n > SP_FILA_N) n = SP_FILA_N;
  spKicker(i18n("Depois te mostro"), x, SP_FILA_Y, 230, a * 0.7f);
  // Casa (2026-12-11): titles whose only art is a 16:9 backdrop came out as a wide strip
  // inside the portrait frame (GFX_CARD falls back to "contain"); cover keeps every one upright.
  gfx_card_forcar_cover_atual = 1.0f;
  for (int i = 0; i < n; i++) {
    // Farther titles fade a little, so the strip reads as a queue.
    cartaz(&spItens[spCol + 1 + i], (GfxRect){ x, SP_FILA_Y + 36.0f, SP_POST_W, SP_POST_H }, 0.0f,
           a * (0.85f - 0.09f * i) * spTrocaT);
    x += SP_POST_W + SP_POST_GAP;
  }
  gfx_card_forcar_cover_atual = 0.0f;
}

static void spDesenharVazio(float a) {
  int carregando = spChipSel > 0 && climas.c[spChipSel - 1].carregando;
  TxtLinha l = txt_linha(TXT_TITULO3, i18n(carregando ? "Carregando…" : "Por agora é tudo"), 240, 240, 244, 255);
  txt_desenhar_alpha(l, SP_X, SP_KICK_Y + 60.0f, a);
  if (!carregando) {
    TxtLinha s = txt_linha(TXT_BODY, i18n("Escolha outro clima lá em cima para ver mais."), 180, 184, 198, 255);
    txt_desenhar_alpha(s, SP_X, SP_KICK_Y + 60.0f + l.h + 14.0f, a);
  }
}

static void scoutpag_desenhar(void) {
  float a = suave(entrada * 3.0f);
  float f = spTrFade, c = a * (1.0f - f);   // c: what makes room for the trailer
  if (f >= 0.995f) gfx_furo(spTrTela());
  else {
    desenharFundo();
    spArte(spHeroAnt, 1.0f - spHeroA);
    spArte(spHeroUrl, spHeroA);
    if (f > 0.005f) gfx_furo_alfa(spTrTela(), f);
  }
  // The same ramps that melt the art under the text, now over the video.
  if (f > 0.005f) gfx_rect(spTrTela(), 0, GFX_HERO_CHEIO, 0, 1.0f, 0, 0.0f, 0, 0, 0, f);
  spDesenharAbas(a);
  spDesenharChips(a);
  if (spN == 0) { spDesenharVazio(a); spDesenharVoo(); return; }
  spDesenharHero(a);
  spDesenharBotoes(a);
  if (c > 0.004f) {
    spDesenharFila(c);
    spDesenharCartas(c);
    spDesenharAnular(c);
  }
  spDesenharVoo();
}
