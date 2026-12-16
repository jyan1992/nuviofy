#include "fileiras.h"
#include "dados.h"
#include "addons.h"
#include "addonurl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include "perfisessao.h"

extern unsigned addons_versao(void) NV_PERFIL_OPCIONAL;
extern int addons_perfil_da_lista(void) NV_PERFIL_OPCIONAL;
extern int addons_travar_lista(unsigned, int) NV_PERFIL_OPCIONAL;
extern void addons_destravar_lista(void) NV_PERFIL_OPCIONAL;

// One line of the local choice. The ORDER of the vector IS the home order: there is no position field, because an order number stored next to the index always ends up disagreeing with it. The account blob's modern format had to solve this with a sort; here it is enough to move the element.
// TWO WAYS OF BEING OUT OF THE HOME (issue #197). 1 is the PERSON saying "I don't want it" (removed it, or lowered the limit); 2 is the catalog that the per-addon quota left out and that is only in the list so that it CAN be chosen (fil_registrar_se_couber). Both show up in the "Out of Home" tab; only 1 is a choice: only it turns the catalog off for discovery (fil_oculta), and protects it from pruning and eviction. 2 takes no slot and no queue, and becomes on when discovery starts asking for it. In the file it is the same field: the previous version read 2 as hidden, which is the same place on screen.
#define OC_PESSOA   1
#define OC_SUGESTAO 2
#define OC_COLECAO  3  // removed account collection; Add explicitly releases it
typedef struct {
  char chave[FIL_CHAVE];
  char titulo[FIL_TITULO];
  int  oculta;   // 0, OC_PESSOA ou OC_SUGESTAO
  int  tipo;    // FilTipo
  int  tam;     // FilTam
  // IN THE QUEUE BY CHOICE. Only what was ADDED with the home full stays on beyond the limit; everything else that passes the limit becomes "out" when the sheet opens (fil_normalizar). Without this mark there is no way to tell "the person asked and is waiting for a slot" apart from "left over from the old file" or from "the addon declared it today and it came in at the end, on". It goes to the file as the fifth number, BEFORE the title; the reader accepts the line without it.
  int  fila;
  // IN MEMORY ONLY: these do not go into the file. See the header of fil_registrar in fileiras.h: the saved format has the title at the end of the line, and adding fields would make the file of anyone already using the app be discarded whole.
  char addon[48];      // name of the addon that declares the catalog; "" unknown
  char conteudo[8];    // "movie" | "series" | ""
  int  itens;          // titles the row has now; -1 unknown
  int  vista;          // registrada nesta sessao (descoberta ou home)
  int  naHome;         // was in the last list the home built
  int  doDisco;        // came from the file: the profile has already seen this row before
  int  ocultaConta;    // current account visibility; not a personal preference
  int  emColecao;      // visible collection owns this source; runtime projection
  int  semAddon;       // runtime only: no ENABLED add-on declares this catalog any more (#319)
  int  visPessoal;     // explicit TV add/remove, persisted as an optional line
  // #360 EDGE-TRIGGER: 1 when the row was ADDED on this TV while the account already said "off": a deliberate local choice against the known state, valid forever. Adding it with the account on freezes nothing: if the account turns the row off later, the sync (one-way, pull only) hides it here too. Optional line "addvence" in the file, like "visibilidade".
  int  addVenceConta;
  int  semDecl;        // runtime only (#204): no manifest read this session declares this exact catalog; takes no Home slot (#545)
  // NEW CATALOG THE PERSON HAS NOT TOUCHED YET (#358). Marked in registrar() when the line is created and saved as the optional line "nova <chave>" (an old file does not have it). It holds until the person acts (toggle/add/remove) or the sheet normalizes. If on normalizing it falls beyond the limit, it goes to the QUEUE and not to "Out": the person never asked to take it out, it just did not fit. A line that was already in the file without the mark follows the old rule (beyond the limit = Out).
  int  nova;
  // ITEM ORDER of the COLLECTION row (FilOrdem, 2.0.5). Saved as the optional line "ordemfileira": the same trick as "visibilidade". The positional format of the `linha` line does not change, and the file of anyone already using the app keeps working byte for byte.
  int  ordem;
} Linha;

static Linha linhas[FIL_MAX];
static int   nLinhas;
static int   limite = FIL_LIMITE_PADRAO;
// OWNING PROFILE OF THIS CHOICE. Until now fileirasui.txt was ONE per device: whoever switched profile on the "Who is watching?" screen inherited the home the other one had arranged. Now each profile has its own (fileirasui-p<N>.txt); 0 is the old name, which still applies to whoever never chose a profile and serves as the SEED for the first file of PROFILE 1 only (see carregar). Nobody loses the order they already had on the day the separation came in, and nobody inherits profile 1's.
static int   perfil;
static const char *arquivoDoPerfil(void) {
  static char nome[48];
  if (perfil <= 0) return "fileirasui.txt";
  snprintf(nome, sizeof nome, "fileirasui-p%d.txt", perfil);
  return nome;
}
static int   ordemLocal;      // 1 = a pessoa MOVEU algo; ver fil_tem_ordem
static int   carregado;
// THE #197 CLEANUP ALREADY DONE IN THIS FILE ("migracao 197" line). A file born in this version is born clean; only what came from before goes through it, and only once. See fil_migrar_197.
static int   migrado197;
static int   registroSujo;   // ver fil_gravar_registro
// SOURCE OF THE HIGHLIGHT. "" = automatic (the first titles of the catalog, which is what the home always did), "*" = random pick from the catalog, anything else = the key of the row that feeds the highlight.
//
// It lives here and not in ajustes.txt because the VALUE IS A ROW KEY: whoever knows whether it still exists, whoever renames it, and whoever prunes it when the addon leaves the account is this file. In ajustes.txt it would be a loose text that nobody revisits.
static char  heroFonte[FIL_CHAVE];
// Casa (owner, 01/12/2026): a SECOND highlight source, mixed with the first ("sia il catalogo Netflix serie TV sia top Italia 20 film"). Empty = just one.
static char  heroFonte2[FIL_CHAVE];
static char donoAuto[128];
static unsigned revisao;
// COMPLETE, identified list of this profile's account. In memory only: it prevents an old photo of the Home from recreating catalogs we have just deleted.
#define FIL_ADDONS_MAX ADDONS_MAX
static struct { char id[FIL_CHAVE], base[NV_ADDON_URL_MAX]; } addonsConta[FIL_ADDONS_MAX];
static int nAddonsConta = -1, addonsContaCompleta, addonsContaVinculada;
static unsigned addonsContaVersao;
static void esquecerAddonsConta(void) {
  memset(addonsConta, 0, sizeof addonsConta); nAddonsConta = -1; addonsContaCompleta = 0;
  addonsContaVinculada = 0; addonsContaVersao = 0;
}
// The reading happens on the DISCOVERY thread (montar) and the writing on the drawing thread (the Settings screen). These are the only two, and the critical section is a 64-string scan: a simple mutex, with no unlocked read. A list being reordered in the middle of a scan would return the same row twice.
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

// Labels in Portuguese. They go through i18n in text.c like any screen text; the en pairs are in idioma_tab.h.
static const char *TIPO_ROT[FIL_TIPO_N] = {
  "Automático", "Cartaz em pé", "Destaque largo", "Coleção", "Serviço", "Ranking empilhado",
  "Destaque 4:3", "Ranking numerado", "Faixa com título",
  "Destaque 4:3 médio", "Destaque 4:3 grande",
  "Linha do tempo", "Cartaz com ficha", "Palco", "Redonda", "Herói",
  "Pôster grande", "Herói dividido",
  "Pôster grande menor", "Pôster grande maior"
};
static const char *TAM_ROT[FIL_TAM_N] = { "Compacto", "Padrão", "Grande" };
// 0.85 and 1.2, not 0.5 and 2.0: the web card measures 212x322 and the row step was sized for it. A factor above ~1.2 makes the lying row take up more than half the useful width of the screen and the bottom one drops out of the crop.
static const float TAM_ESC[FIL_TAM_N] = { 0.85f, 1.0f, 1.2f };

const char *fil_tipo_rotulo(int t) {
  return (t >= 0 && t < FIL_TIPO_N) ? TIPO_ROT[t] : TIPO_ROT[FIL_TIPO_AUTO];
}
const char *fil_tam_rotulo(int t) {
  return (t >= 0 && t < FIL_TAM_N) ? TAM_ROT[t] : TAM_ROT[FIL_TAM_PADRAO];
}
float fil_tam_escala(int t) {
  return (t >= 0 && t < FIL_TAM_N) ? TAM_ESC[t] : 1.0f;
}
// 1.25 and 1.5 over the 540x405 of 4:3: 675x506 and 810x608. The largest MEASURED in the Apple TV photo the owner sent (01/10): the card takes 42% of the screen width, 595 of 1404 px in the photo, which at 1920 is ~810, two cards and a piece of a third per screen. The medium one sits halfway.
#define FATOR_4_3_M 1.25f
#define FATOR_4_3_G 1.5f
// Large poster: the M is the usual one (1); the smaller one fits more posters, the larger one is 25% bigger (Moderna/Padrao limits the HEIGHT, home.c alargaPosterG).
#define FATOR_PG_P 0.8f
#define FATOR_PG_G 1.25f
float fil_tipo_fator(int t) {
  if (t == FIL_TIPO_DESTAQUE_QUADRADO_M) return FATOR_4_3_M;
  if (t == FIL_TIPO_DESTAQUE_QUADRADO_G) return FATOR_4_3_G;
  if (t == FIL_TIPO_POSTER_GRANDE_P) return FATOR_PG_P;
  if (t == FIL_TIPO_POSTER_GRANDE_G) return FATOR_PG_G;
  return 1.0f;
}

// ------------------------------------------------------------------ origem

// THE KEY ALREADY SAYS WHERE THE ROW CAME FROM; this function only reads what is there.
//
// The three synthetic keys are written by hand in home.c and do not exist in any addon: "continue_watching" is resume, "social_activity" is the friends feed, and "last_session" is "Resume now" on the post-player. The `collection_` prefix is what col_chave_grupo builds, and it is the same one the account uses in the catalog order (see colecoes.h). Everything else is homeCatalogKey (<addonId>_<tipo>_<catalogoId>), and therefore an addon catalog.
//
// THERE IS NO "TRAKT LIST" ORIGIN, and the absence was checked: the Trakt watchlist and collection come in as ITEMS of the catalog (descoberta.c, trakt_lista), never as a row. Inventing a badge for an origin the home does not produce would be a lie on screen.
int fil_origem_de(const char *chave) {
  if (!chave || !chave[0]) return FIL_ORIGEM_APP;
  if (!strcmp(chave, "continue_watching") ||
      !strcmp(chave, "social_activity") ||
      !strcmp(chave, "last_session") ||
      !strcmp(chave, "scout") ||   // Casa (05/12/2026): Scout
      // Casa (2026-12-15): "Filmes em breve" (DESC_EM_BREVE_CHAVE, embreve.inc) is built by the app from TMDB, not an
      // addon catalog: it must not take a slot of the catalog limit, queue or quota, which only count network catalogs.
      !strcmp(chave, "upcoming_movies")) return FIL_ORIGEM_APP;
  if (!strncmp(chave, "collection_", 11)) return FIL_ORIGEM_COLECAO;
  return FIL_ORIGEM_CATALOGO;
}

// SHORT labels: the badge is read at a glance, from 3 m, next to the row name. The full sentence lives in fil_origem_ajuda and goes to the help area.
static const char *ORIGEM_ROT[FIL_ORIGEM_N] = { "Do app", "Coleção", "Catálogo" };
// REAL icons (SVG rasterized into art/icones), never a shape drawn by hand in the shader: see the note on gfx_icone in gfx.h. Only the rows sheet of Settings uses this badge, so it comes from the same Lucide set (aj_*, tools/icones-lucide.sh) as the rest of Settings: a full "menu_home" next to the thin line of the highlight row read as two apps on the same screen.
static const char *ORIGEM_ICONE[FIL_ORIGEM_N] = {
  "aj_house",      // row built by the app itself
  "aj_folders",    // grupo de colecoes (uma pasta de atalhos)
  "aj_puzzle"      // catalogo de addon (o encaixe de quebra-cabeca)
};
static const char *ORIGEM_AJUDA[FIL_ORIGEM_N] = {
  "Fileira montada pelo próprio app com o que você já assistiu ou salvou. Não vem de addon nenhum.",
  "Grupo de coleções: uma pasta de atalhos para catálogos, montada na sua conta.",
  "Catálogo de um addon. Cada fileira destas é um pedido pela rede quando a Home monta."
};

const char *fil_origem_rotulo(int o) {
  return (o >= 0 && o < FIL_ORIGEM_N) ? ORIGEM_ROT[o] : ORIGEM_ROT[FIL_ORIGEM_APP];
}
const char *fil_origem_icone(int o) {
  return (o >= 0 && o < FIL_ORIGEM_N) ? ORIGEM_ICONE[o] : ORIGEM_ICONE[FIL_ORIGEM_APP];
}
const char *fil_origem_ajuda(int o) {
  return (o >= 0 && o < FIL_ORIGEM_N) ? ORIGEM_AJUDA[o] : ORIGEM_AJUDA[FIL_ORIGEM_APP];
}

// ------------------------------------------------------------------ arquivo

// SYNTHETIC keys and collection groups: the shape of their card is not a choice of this screen. See the header of fil_aceita_tipo in fileiras.h. It is the same question that fil_origem_de answers, so there is no second key list here: two lists diverge on the day a new key is born.
//
// A COLLECTION GROUP CHOOSES ITS SHAPE from the poster menu: the web lets each folder be landscape, square or poster (tileShape), and the TV now draws all three. Only the app's rows are left out.
static int formaFixa(const char *chave) {
  return fil_origem_de(chave) == FIL_ORIGEM_APP;
}

// THE SHAPES EACH ORIGIN ACCEPTS, in the order the poster menu and the Settings screen offer them. THE STORED NUMBER IS THE SAME FilTipo as always, and in a collection it means the equivalent shape of the group:
//   FIL_TIPO_COLECAO           -> landscape (the intermediate horizontal one)
//   FIL_TIPO_DESTAQUE_QUADRADO -> square
//   FIL_TIPO_CARTAZ            -> poster
// Reusing the numbers, rather than creating three new ones, keeps fileirasui.txt in its usual format and leaves the translation to a measure in one place (home.c).
// The two rankings go at the end (issue #201): the large numeral of Dinamica and the small-number "Top 10" over the poster, which before only the Settings screen offered.
//
// ALL THE SHAPES THE DRAWING CAN DO since the style modal: the old menu stopped at seven lines (CTX_MAX in ctxmenu.c), and that is why the 4:3 Highlight, which the Settings screen already offered, and the titled strip of Dinamica (FIL_TIPO_LARGA) did not fit. Order: from smallest to largest, then the rankings.
//
// ONE LINE PER SHAPE since 01/10: the three landscapes (compact, medium and large) and the three 4:3 Highlights are the SAME shape at different sizes, and each taking one line made the list grow without saying so. The flattened list (fil_estilos) comes out of this one, in the same order.
static const FilEstiloLinha LINHAS_CAT[] = {
  { "Automático", 1, { FIL_TIPO_AUTO }, { "Automático" } },
  { "Pôsteres",   1, { FIL_TIPO_CARTAZ }, { "Pôsteres" } },
  { "Paisagem",   3, { FIL_TIPO_SERVICO, FIL_TIPO_COLECAO, FIL_TIPO_DESTAQUE },
                     { "Paisagem pequena", "Paisagem média", "Paisagem grande" } },
  { "Faixa com título", 1, { FIL_TIPO_LARGA }, { "Faixa com título" } },
  { "Destaque 4:3", 3, { FIL_TIPO_DESTAQUE_QUADRADO, FIL_TIPO_DESTAQUE_QUADRADO_M,
                         FIL_TIPO_DESTAQUE_QUADRADO_G },
                       { "Destaque 4:3", "Destaque 4:3 médio", "Destaque 4:3 grande" } },
  { "Ranking numerado",  1, { FIL_TIPO_RANKING }, { "Ranking numerado" } },
  { "Ranking empilhado", 1, { FIL_TIPO_TOP10 }, { "Ranking empilhado" } },
  { "Linha do tempo",    1, { FIL_TIPO_LINHA_TEMPO }, { "Linha do tempo" } },
  { "Cartaz com ficha",  1, { FIL_TIPO_FICHA }, { "Cartaz com ficha" } },
  { "Palco",             1, { FIL_TIPO_PALCO }, { "Palco" } },
  { "Redonda",           1, { FIL_TIPO_REDONDA }, { "Redonda" } },
  { "Herói",             1, { FIL_TIPO_HEROI }, { "Herói" } },
  { "Pôster grande",     3, { FIL_TIPO_POSTER_GRANDE_P, FIL_TIPO_POSTER_GRANDE, FIL_TIPO_POSTER_GRANDE_G },
                           { "Pôster grande menor", "Pôster grande", "Pôster grande maior" } },
  { "Herói dividido",    1, { FIL_TIPO_HEROI_DIVIDIDO }, { "Herói dividido" } },
};
#define N_LINHAS_CAT (int)(sizeof LINHAS_CAT / sizeof *LINHAS_CAT)

// Does shape `t` apply to this key? Catalog and collection accept every FilTipo (the Settings screen also offers Top 10 and 4:3): the collection row has the SAME set of styles as the catalog row, with the folder in place of the poster.
static int tipoValido(const char *chave, int t) {
  int o = fil_origem_de(chave);
  if (t == FIL_TIPO_AUTO) return 1;
  if (o != FIL_ORIGEM_CATALOGO && o != FIL_ORIGEM_COLECAO) return 0;
  return t > 0 && t < FIL_TIPO_N;
}

static int limita(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// SAVES VIA dados_gravar, AND NOT WITH A DIRECT fopen. The two things the direct fopen did not do are invisible on the Mac and on webOS and FATAL on Tizen:
//
//   1. IT DOES NOT MARK THE STORE AS DIRTY. On the Tizen target "saving" writes to MEMFS, which is RAM; what moves the file to IndexedDB is dados_sincronizar(), and it only flushes when dados_gravar has signaled that there was a write. Without that signal the row choice lived until the reload and then vanished, which is exactly the report "I change the catalogs and they do not reload or save".
//   2. IT DOES NOT TAKE THE FILE SYSTEM LOCK. Emscripten's FS is a JavaScript structure shared among the workers and is NOT safe between threads; this function runs on the drawing thread (the Settings screen) while discovery reads on its own thread. The documented symptom of ignoring this, in dados.c, was the whole app FREEZING with no error at all.
//
// dados_gravar is already atomic (temporary file + rename), already takes the lock and already marks the dirty flag. Assembling the text and handing it over ready is less code than what was here.
static void gravar(void) {
  // 64 lines of up to ~310 bytes (key 192 + title 96 + four numbers), plus the header. Allocated and not on the stack: it is ~20 KB and this function runs on the drawing thread.
  size_t cap = 128 + 64 + (size_t)FIL_MAX * (2 * FIL_CHAVE + FIL_TITULO + 56);
  char *txt = malloc(cap);
  size_t k;
  int i;
  if (!txt) return;
  // The comment GOES IN THE FILE: whoever finds it for the first time will look for where it is synced from, and the answer is "nowhere".
  k = (size_t)snprintf(txt, cap,
        "# Fileiras da Home, escolha DESTE aparelho. Nunca e enviada para\n"
        "# a conta: ver o cabecalho de src/fileiras.h.\n"
        "limite %d\nordem %d\n", limite, ordemLocal);
  if (migrado197 && k < cap)
    k += (size_t)snprintf(txt + k, cap - k, "migracao 197\n");
  // Its own line with a prefix, like `limite` and `ordem`: the reader ignores a prefix it does not know, so a file written by this version keeps working in an earlier one (which just does not see the highlight), and vice versa.
  if (heroFonte[0] && k < cap)
    k += (size_t)snprintf(txt + k, cap - k, "hero %s\n", heroFonte);
  if (heroFonte[0] && heroFonte2[0] && k < cap)
    k += (size_t)snprintf(txt + k, cap - k, "hero2 %s\n", heroFonte2);
  if (donoAuto[0] && k < cap)
    k += (size_t)snprintf(txt + k, cap - k, "conta_auto %s\n", donoAuto);
  for (i = 0; i < nLinhas && k < cap; i++)
    // Tab and not space: a catalog title has a space inside ("For You - Filme") and the Xperience key carries the addon's whole id.
    k += (size_t)snprintf(txt + k, cap - k, "linha %s\t%d\t%d\t%d\t%d\t%s\n",
                          linhas[i].chave, linhas[i].oculta, linhas[i].tipo,
                          linhas[i].tam, linhas[i].fila, linhas[i].titulo);
  for (i = 0; i < nLinhas && k < cap; i++)
    if (linhas[i].visPessoal)
      k += (size_t)snprintf(txt + k, cap - k, "visibilidade %s\n", linhas[i].chave);
  // Its own line and optional like "visibilidade": an earlier version does not know it (ignores it) and a future version without it goes back to the default "the account wins".
  for (i = 0; i < nLinhas && k < cap; i++)
    if (linhas[i].visPessoal && linhas[i].addVenceConta)
      k += (size_t)snprintf(txt + k, cap - k, "addvence %s\n", linhas[i].chave);
  for (i = 0; i < nLinhas && k < cap; i++)
    if (linhas[i].nova)
      k += (size_t)snprintf(txt + k, cap - k, "nova %s\n", linhas[i].chave);
  // ITEM ORDER of the collection row (2.0.5): its own line and optional like "visibilidade": an earlier version does not know it (ignores it) and an old file, without it, goes back to the default FIL_ORD_LISTA.
  for (i = 0; i < nLinhas && k < cap; i++)
    if (linhas[i].ordem > 0 && linhas[i].ordem < FIL_ORD_N)
      k += (size_t)snprintf(txt + k, cap - k, "ordemfileira %s %d\n",
                            linhas[i].chave, linhas[i].ordem);
  if (k < cap) dados_gravar(arquivoDoPerfil(), txt);
  free(txt);
  revisao++;
}

static void carregar(void) {
  char caminho[600], buf[900];
  FILE *f;
  carregado = 1;
  donoAuto[0] = 0;
  // CLEARS THE HIGHLIGHT SOURCE BEFORE READING, not only when the line is found.
  //
  // `heroFonte` is static and carregar() runs again on a PROFILE SWITCH. Without this, a profile whose choice is the automatic one (a file without the `hero` line) inherited the row chosen by the previous profile, and Gustavo's highlight would appear on Henrique's home without anyone having chosen anything. The test that caught this uses a file from an earlier version, which is the same case: a missing line must mean "automatic", never "whatever was in memory".
  heroFonte[0] = 0; heroFonte2[0] = 0;
  if (!dados_caminho(caminho, sizeof caminho, arquivoDoPerfil())) return;
  f = fopen(caminho, "r");
  // Profile without its own file yet: ONLY PROFILE 1 starts from the device's old file. The first change writes its own.
  //
  // Before, ANY profile without a file was seeded from fileirasui.txt, and that file is the choice of whoever used the app before the separation, which always synced profile 1 (perfis.h). Profile 2 opened with profile 1's order, limit and highlight: the owner's report on C9, "profile 2 shows the same rows as 1". The other profiles start from the default (automatic order).
  if (!f && perfil == 1 && dados_caminho(caminho, sizeof caminho, "fileirasui.txt"))
    f = fopen(caminho, "r");
  // No file: nothing from before to clean.
  if (!f) { migrado197 = 1; return; }
  migrado197 = 0;
  while (fgets(buf, sizeof buf, f)) {
    char *fim = buf + strlen(buf);
    while (fim > buf && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
    if (!buf[0] || buf[0] == '#') continue;
    if (!strncmp(buf, "limite ", 7)) {
      limite = limita(atoi(buf + 7), FIL_LIMITE_MIN, FIL_LIMITE_MAX);
    } else if (!strncmp(buf, "ordem ", 6)) {
      ordemLocal = atoi(buf + 6) ? 1 : 0;
    } else if (!strcmp(buf, "migracao 197")) {
      migrado197 = 1;
    } else if (!strncmp(buf, "hero ", 5)) {
      snprintf(heroFonte, sizeof heroFonte, "%s", buf + 5);
    } else if (!strncmp(buf, "hero2 ", 6)) {
      snprintf(heroFonte2, sizeof heroFonte2, "%s", buf + 6);
    } else if (!strncmp(buf, "conta_auto ", 11)) {
      snprintf(donoAuto, sizeof donoAuto, "%s", buf + 11);
    } else if (!strncmp(buf, "nova ", 5)) {
      for (int i = 0; i < nLinhas; i++)
        if (!strcmp(linhas[i].chave, buf + 5)) linhas[i].nova = 1;
    } else if (!strncmp(buf, "ordemfileira ", 13)) {
      // The key ends at the FIRST space; the rest is the number. A row key never has a space (it is <addonId>_<tipo>_<catalogoId> or collection_<id>), and a value outside the range returns to the default on reading.
      char *esp = strchr(buf + 13, ' ');
      if (esp) {
        *esp = 0;
        int o = atoi(esp + 1);
        if (o > 0 && o < FIL_ORD_N)
          for (int i = 0; i < nLinhas; i++)
            if (!strcmp(linhas[i].chave, buf + 13)) linhas[i].ordem = o;
      }
    } else if (!strncmp(buf, "visibilidade ", 13)) {
      for (int i = 0; i < nLinhas; i++)
        if (!strcmp(linhas[i].chave, buf + 13)) linhas[i].visPessoal = 1;
    } else if (!strncmp(buf, "addvence ", 9)) {
      for (int i = 0; i < nLinhas; i++)
        if (!strcmp(linhas[i].chave, buf + 9)) linhas[i].addVenceConta = 1;
    } else if (!strncmp(buf, "linha ", 6) && nLinhas < FIL_MAX) {
      char *p = buf + 6, *campo[4];
      int c;
      for (c = 0; c < 4; c++) {
        char *tab = strchr(p, '\t');
        // A truncated line (a file from another version, or edited by hand) is DISCARDED instead of applied halfway: half of it would put the key of one row with the type of another.
        if (!tab) break;
        *tab = 0; campo[c] = p; p = tab + 1;
      }
      if (c < 4) continue;
      memset(&linhas[nLinhas], 0, sizeof linhas[nLinhas]);
      // FIFTH OPTIONAL NUMBER (queue), before the title. An old file does not have it, and then `p` is already the title. A title never starts with "digit+TAB".
      { char *tab = strchr(p, '\t');
        if (tab && tab > p && tab - p <= 2 && p[0] >= '0' && p[0] <= '9') {
          linhas[nLinhas].fila = atoi(p) ? 1 : 0;
          p = tab + 1;
        } }
      // -1 and not 0: "don't know yet" is different from "empty". A row read from the file only gets a count when the home builds it in this session, and showing "0 titles" before that would accuse a full row of being empty.
      linhas[nLinhas].itens = -1;
      snprintf(linhas[nLinhas].chave,  FIL_CHAVE,  "%s", campo[0]);
      snprintf(linhas[nLinhas].titulo, FIL_TITULO, "%s", p);
      linhas[nLinhas].oculta = limita(atoi(campo[1]), 0, OC_COLECAO);
      linhas[nLinhas].tipo   = limita(atoi(campo[2]), 0, FIL_TIPO_N - 1);
      linhas[nLinhas].tam    = limita(atoi(campo[3]), 0, FIL_TAM_N - 1);
      if (!tipoValido(linhas[nLinhas].chave, linhas[nLinhas].tipo))
        linhas[nLinhas].tipo = FIL_TIPO_AUTO;
      linhas[nLinhas].doDisco = 1;
      nLinhas++;
    }
  }
  fclose(f);
  printf("[fileiras] escolha local: limite %d, %d fileira(s) conhecida(s)%s\n",
         limite, nLinhas, ordemLocal ? ", ordem propria" : "");
  fflush(stdout);
}

static void garantir(void) { if (!carregado) carregar(); }

// ------------------------------------------------------------------ limite

static int tetoSessao;   // 0 = nenhum; ver fil_definir_teto_sessao

int fil_limite(void) {
  int v;
  pthread_mutex_lock(&trava);
  garantir();
  v = limite;
  if (tetoSessao > 0 && v > tetoSessao) v = tetoSessao;
  pthread_mutex_unlock(&trava);
  return v;
}

int fil_limite_gravado(void) {
  int v;
  pthread_mutex_lock(&trava);
  garantir();
  v = limite;
  pthread_mutex_unlock(&trava);
  return v;
}

int fil_limite_passo(int v, int dir) {
  int n;
#ifdef NV_ANDROID
  if (dir > 0 && v >= FIL_LIMITE_MAX_TV) return FIL_LIMITE_MAX;
  if (dir < 0 && v > FIL_LIMITE_MAX_TV) return FIL_LIMITE_MAX_TV;
#endif
  n = v + (dir > 0 ? 1 : dir < 0 ? -1 : 0);
  return limita(n, FIL_LIMITE_MIN, FIL_LIMITE_MAX);
}

int fil_limite_pede_aviso(int de, int para) {
#ifdef NV_ANDROID
  (void)de; (void)para;
  return 0;
#else
  return para > FIL_LIMITE_SEGURO && para > de;
#endif
}

int fil_limite_ilimitado(int v) {
#ifdef NV_ANDROID
  return v >= FIL_LIMITE_ILIMITADO;
#else
  (void)v;
  return 0;
#endif
}

void fil_definir_teto_sessao(int teto) {
  pthread_mutex_lock(&trava);
  tetoSessao = teto > 0 ? limita(teto, FIL_LIMITE_MIN, FIL_LIMITE_MAX) : 0;
  pthread_mutex_unlock(&trava);
}

// ----------------------------------------------------------------- destaque

const char *fil_hero_fonte(void) {
  static char copia[FIL_CHAVE];
  pthread_mutex_lock(&trava);
  garantir();
  snprintf(copia, sizeof copia, "%s", heroFonte);
  pthread_mutex_unlock(&trava);
  return copia;
}

void fil_definir_hero_fonte(const char *chave) {
  pthread_mutex_lock(&trava);
  garantir();
  // Escolher a fonte principal recomeca do zero: a segunda sai junto.
  if (strcmp(heroFonte, chave ? chave : "") || heroFonte2[0]) {
    snprintf(heroFonte, sizeof heroFonte, "%s", chave ? chave : "");
    heroFonte2[0] = 0;
    revisao++;
    gravar();
  }
  pthread_mutex_unlock(&trava);
}

const char *fil_hero_fonte2(void) {
  static char copia[FIL_CHAVE];
  pthread_mutex_lock(&trava);
  garantir();
  snprintf(copia, sizeof copia, "%s", heroFonte[0] && strcmp(heroFonte, "*") ? heroFonte2 : "");
  pthread_mutex_unlock(&trava);
  return copia;
}

// Turns `chave` on or off as a second source. It only applies with a ROW as the main source (automatic and random pick already walk the whole catalog). Returns 1 on, 0 off, -1 refused.
int fil_alternar_hero_fonte2(const char *chave) {
  int r = -1;
  pthread_mutex_lock(&trava);
  garantir();
  if (chave && chave[0] && heroFonte[0] && strcmp(heroFonte, "*") && strcmp(heroFonte, chave)) {
    if (!strcmp(heroFonte2, chave)) { heroFonte2[0] = 0; r = 0; }
    else { snprintf(heroFonte2, sizeof heroFonte2, "%s", chave); r = 1; }
    revisao++;
    gravar();
  }
  pthread_mutex_unlock(&trava);
  return r;
}

// The first `limite` lines that are ON, in local order, are the home; the ones that are on beyond that are the QUEUE (they come in by themselves when someone leaves); the hidden ones are out. See fil_estado. Returns, for line i, how many ON lines there are before it.
static int posicaoLigada(int i) {
  int k, p = 0;
  for (k = 0; k < i && k < nLinhas; k++)
    if (!linhas[k].oculta && !linhas[k].ocultaConta && !linhas[k].emColecao && !linhas[k].semAddon && !linhas[k].semDecl &&
        fil_origem_de(linhas[k].chave) == FIL_ORIGEM_CATALOGO) p++;
  return p;
}

// SMALLER LIMIT: whoever was left out BECOMES "out of the home", not queue. Decision
// owner's decision ("they become out of the home"): the queue is for whoever the person JUST asked for and that did not fit; whoever was pushed out by a smaller limit did not ask for anything, and re-entering on its own later would be the home changing by itself.
static void ocultarAlem(int n) {
  int i, p = 0;
  for (i = 0; i < nLinhas; i++) {
    if (linhas[i].oculta || linhas[i].ocultaConta || linhas[i].emColecao || linhas[i].semAddon || linhas[i].semDecl ||
        fil_origem_de(linhas[i].chave) != FIL_ORIGEM_CATALOGO) continue;
    if (p >= n) { linhas[i].oculta = OC_PESSOA; linhas[i].fila = 0; }
    p++;
  }
}

// Limit at the start of the fil_ajustar_limite burst; 0 = none in progress.
static int limiteOrigem;

void fil_definir_limite(int n) {
  pthread_mutex_lock(&trava);
  garantir();
  limiteOrigem = 0;
  n = limita(n, FIL_LIMITE_MIN, FIL_LIMITE_MAX);
  if (n != limite) {
    if (n < limite) ocultarAlem(n);
    limite = n; gravar();
  }
  pthread_mutex_unlock(&trava);
}

// THE ARROW BURST (issue #197). On the Settings screen the limit changes one step per tap, and the held arrow repeats: going from 15 to 20 through 3 hid, on the way, everything after the third one that was on, and going back up did not undo it. Measured in the reporter's log (UA55TU8200): "limite 15" -> "limite 3" -> "2 fileiras na tela (limite 20, 16 fileira(s) no catalogo)". Now the steps only change the number (the home already follows the current value) and the owner's decision counts ONCE, at the end of the edit, comparing the final value with the starting one.
void fil_ajustar_limite(int n) {
  pthread_mutex_lock(&trava);
  garantir();
  if (!limiteOrigem) limiteOrigem = limite;
  n = limita(n, FIL_LIMITE_MIN, FIL_LIMITE_MAX);
  if (n != limite) { limite = n; gravar(); }
  pthread_mutex_unlock(&trava);
}

void fil_confirmar_limite(void) {
  pthread_mutex_lock(&trava);
  if (limiteOrigem) {
    if (limite < limiteOrigem) { ocultarAlem(limite); gravar(); }
    limiteOrigem = 0;
  }
  pthread_mutex_unlock(&trava);
}

int fil_estado(int i) {
  int r = FIL_FORA;
  pthread_mutex_lock(&trava);
  garantir();
  if (i >= 0 && i < nLinhas && !linhas[i].oculta && !linhas[i].ocultaConta && !linhas[i].emColecao && !linhas[i].semAddon && !linhas[i].semDecl)
    r = fil_origem_de(linhas[i].chave) != FIL_ORIGEM_CATALOGO ||
        posicaoLigada(i) < limite ? FIL_NA_HOME : FIL_NA_FILA;
  pthread_mutex_unlock(&trava);
  return r;
}

// State of a row by its KEY: FIL_NA_HOME, FIL_NA_FILA or FIL_FORA; -1 if the table does not know it (it has not been registered yet). It is the same rule as the editor (fil_estado), so the home does not draw what the editor says is in the queue.
static int achar(const char *chave);
int fil_estado_chave(const char *chave) {
  int i, r = -1;
  if (!chave || !chave[0]) return -1;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0) r = linhas[i].oculta || linhas[i].ocultaConta || linhas[i].emColecao || linhas[i].semAddon || linhas[i].semDecl ? FIL_FORA
                : (fil_origem_de(linhas[i].chave) != FIL_ORIGEM_CATALOGO ||
                   posicaoLigada(i) < limite ? FIL_NA_HOME : FIL_NA_FILA);
  pthread_mutex_unlock(&trava);
  return r;
}

int fil_n_na_home(void) {
  int i, p = 0, livres = 0;
  pthread_mutex_lock(&trava);
  garantir();
  for (i = 0; i < nLinhas; i++) if (!linhas[i].oculta && !linhas[i].ocultaConta && !linhas[i].emColecao && !linhas[i].semAddon && !linhas[i].semDecl) {
    if (fil_origem_de(linhas[i].chave) == FIL_ORIGEM_CATALOGO) p++;
    else livres++;
  }
  pthread_mutex_unlock(&trava);
  return livres + (p < limite ? p : limite);
}
int fil_n_capacidade(void) {
  int p = 0;
  pthread_mutex_lock(&trava);
  garantir();
  for (int i = 0; i < nLinhas; i++)
    if (!linhas[i].oculta && !linhas[i].ocultaConta && !linhas[i].emColecao && !linhas[i].semAddon && !linhas[i].semDecl &&
        fil_origem_de(linhas[i].chave) == FIL_ORIGEM_CATALOGO) p++;
  int n = p < limite ? p : limite;
  pthread_mutex_unlock(&trava);
  return n;
}

int fil_n_fila(void) {
  int i, p = 0;
  pthread_mutex_lock(&trava);
  garantir();
  for (i = 0; i < nLinhas; i++)
    if (!linhas[i].oculta && !linhas[i].ocultaConta && !linhas[i].emColecao && !linhas[i].semAddon && !linhas[i].semDecl &&
        fil_origem_de(linhas[i].chave) == FIL_ORIGEM_CATALOGO) p++;
  pthread_mutex_unlock(&trava);
  return p > limite ? p - limite : 0;
}

// ADD TO HOME: turns it on and goes to the END of the on block. If it still fits within the limit, it enters the home; otherwise it enters the queue, behind whoever was already waiting, and rises by itself when someone is removed, because the queue is just the order. Returns the new index of the row (it may have moved) and writes the state into `estado`. Marks ordemLocal: putting someone at the end is a choice of position.
int fil_adicionar(int i, int *estado) {
  int j, ultimo = -1;
  Linha tmp;
  pthread_mutex_lock(&trava);
  garantir();
  if (i < 0 || i >= nLinhas) { pthread_mutex_unlock(&trava); if (estado) *estado = FIL_FORA; return i; }
  linhas[i].oculta = 0;
  linhas[i].visPessoal = 1;
  // Snapshot at the moment of the add (#360): it is only a choice against the account if the account already said "off" when the person added it.
  linhas[i].addVenceConta = linhas[i].ocultaConta;
  // #327: adding is a choice that WINS over the collection. Without this, a catalog swallowed by a visible folder stayed emColecao, the state remained "out" and the screen said "Added" with nothing changing.
  linhas[i].emColecao = 0;
  // Adding also overrides the "off" that came from the account's order: without this the screen said "Added to Home" and the row stayed at "Not on Home".
  linhas[i].ocultaConta = 0;
  linhas[i].nova = 0;
  for (j = nLinhas - 1; j >= 0; j--) if (!linhas[j].oculta && j != i) { ultimo = j; break; }
  // It is already after the last one on: there is nowhere to go.
  if (ultimo >= 0 && i < ultimo) {
    tmp = linhas[i];
    memmove(&linhas[i], &linhas[i + 1], sizeof(Linha) * (size_t)(ultimo - i));
    linhas[ultimo] = tmp;
    i = ultimo;
    ordemLocal = 1;
  }
  linhas[i].fila = fil_origem_de(linhas[i].chave) != FIL_ORIGEM_CATALOGO ||
                  posicaoLigada(i) < limite ? 0 : 1;
  if (estado) *estado = linhas[i].fila ? FIL_NA_FILA : FIL_NA_HOME;
  gravar();
  pthread_mutex_unlock(&trava);
  return i;
}

// NORMALIZES: on beyond the limit WITHOUT the queue mark it becomes "out"; on within the limit it loses the mark (it has already come in). Owner's decision: "whatever is beyond the limit should go straight to out of the home, to make things easier". It runs when the sheet opens and after each batch of records: this is what stops an old file (100 on, limit 14) from becoming a queue of 86.
//
// PROTECTION: a row the home IS drawing (naHome) is never hidden here, even beyond the limit: this is the case of the "slot guaranteed by an addon", which discovery promotes into the window on its own.
void fil_normalizar(void) {
  int i, p = 0, mudou = 0, w = 0;
  pthread_mutex_lock(&trava);
  garantir();
  // #504: the sheet opens with the list FROM THE FILE, and the cleanup of an addon's removal (#365, in fil_marcar_sem_addon) is narrower: it requires !vista, and a row that discovery managed to register, or that the old file hid while the seen mark was read back as such, stays in the "Out of Home" tab forever. Here the list of addons from the return trip is not known, only the semAddon already marked: it is the same choice bar as #365 (untouched by the person), which is what separates "ghost" from "the person asked for this and the addon may come back".
  for (i = 0; i < nLinhas; i++) {
    int morto = fil_origem_de(linhas[i].chave) == FIL_ORIGEM_CATALOGO &&
                linhas[i].semAddon && !linhas[i].naHome &&
                !linhas[i].ocultaConta && !linhas[i].emColecao &&
                linhas[i].oculta != OC_COLECAO &&
                !linhas[i].visPessoal && !linhas[i].fila &&
                linhas[i].tipo == FIL_TIPO_AUTO && linhas[i].tam == FIL_TAM_PADRAO &&
                !(heroFonte[0] && !strcmp(heroFonte, linhas[i].chave));
    if (morto) { mudou = 1; continue; }
    if (w != i) linhas[w] = linhas[i];
    w++;
  }
  if (w != nLinhas) { nLinhas = w; revisao++; }
  for (i = 0; i < nLinhas; i++) {
    int nova = linhas[i].nova;
    if (linhas[i].oculta || linhas[i].ocultaConta || linhas[i].emColecao || linhas[i].semAddon || linhas[i].semDecl) {
      if (nova && (linhas[i].oculta || linhas[i].ocultaConta)) { linhas[i].nova = 0; mudou = 1; }
      continue;
    }
    if (fil_origem_de(linhas[i].chave) != FIL_ORIGEM_CATALOGO) {
      if (linhas[i].fila) { linhas[i].fila = 0; mudou = 1; }
      if (nova) { linhas[i].nova = 0; mudou = 1; }
      continue;
    }
    if (p < limite) { if (linhas[i].fila) { linhas[i].fila = 0; mudou = 1; } }
    else if (!linhas[i].fila && !linhas[i].naHome) {
      // #358: an untouched new catalog that did not fit waits in the QUEUE; only what was already in the file (or what the person removed) goes to Out.
      if (nova) { linhas[i].fila = 1; linhas[i].nova = 0; mudou = 1; p++; continue; }
      linhas[i].oculta = OC_PESSOA; mudou = 1; continue;
    }
    if (nova) { linhas[i].nova = 0; mudou = 1; }
    p++;
  }
  if (mudou) gravar();
  pthread_mutex_unlock(&trava);
}

// REMOVE FROM HOME: turns it off. Its position stays: if the person turns it back on, it returns to the end of the block through fil_adicionar. Whoever was in the queue moves up as a consequence.
void fil_remover(int i) {
  pthread_mutex_lock(&trava);
  garantir();
  if (i >= 0 && i < nLinhas && linhas[i].oculta != OC_PESSOA) {
    linhas[i].oculta = OC_PESSOA; linhas[i].visPessoal = 1; linhas[i].fila = 0;
    linhas[i].nova = 0;
    linhas[i].addVenceConta = 0;   // the add that protected it has just been undone
    gravar();
  }
  pthread_mutex_unlock(&trava);
}

// GHOST PRUNING. An addon removed from the account leaves its catalogs in the list, and on the home, until the next login (report from @rawldon: "ghost entries... only disappear after I sign out and back in"). Called when ALL the manifests of the return trip have been read, with the ids and bases of the addons that exist NOW: a catalog whose key does not start with any of them, and that nobody registered in this session, belongs to an addon that is no longer on the account.
//
// Catalogs only: an app row and a collection group have no addon. Only `vista == 0`: what was seen in this session is alive by definition, and the double condition protects against calling this too early. Returns how many rows left.
//
// TWO MORE LOCKS, and both came from a report by the owner on C9 (24/09): "the rows of the addons I removed come back; I always remove them and they come back".
//
//   1. THE LIST MUST BE THE ONE FOR THIS PROFILE'S ACCOUNT. The first return trip at startup reads the addons from the PACKAGE's art/addons.txt (4 addons, from 31/08), and the one for profile 1's account (12) only arrives after the sync. Pruning ran on the first: "16 fileira(s) de addon que ja nao existe sairam da lista", all from addons that profile 1 HAS: Meu Futebol, Pluto TV, FrostView, Bingecat. When the right list arrived, the rows came back at the end, in the factory state: on. The person's "out of the home" choice was erased on EVERY startup. `perfilDaLista` is the profile whose account sent the list (addons_perfil_da_lista); anything else, 0 (package, no account) or the previous profile, prunes nothing.
//   2. INCOMPLETE IDENTITY DOES NOT CONFIRM REMOVAL. A disabled addon may not have a manifest id yet. In that case we do not erase catalogs that could be its own. With the list identified, removing the addon also erases the choices of its rows (#365/#504), even ones already seen.
// The catalog key starts with <manifest id>_ or, without an id, with <base>_.
static int doAddon(const char *chave, const char *id, const char *base) {
  char instance[32];
  nv_addon_chave(base, instance, sizeof instance);
  size_t len = strlen(instance);
  if (len && !strncmp(chave, instance, len) && chave[len] == '_') return 1;
  size_t li = id ? strlen(id) : 0, lb = base ? strlen(base) : 0;
  if (li && !strncmp(chave, id, li) && chave[li] == '_') return 1;
  if (lb && !strncmp(chave, base, lb) && chave[lb] == '_') return 1;
  return 0;
}

// With the lock. Without an authoritative snapshot, it does not block startup.
static int autoridadeAtual(void) {
  return addonsContaCompleta && (!addonsContaVinculada ||
    (addons_versao && addons_perfil_da_lista &&
     addons_versao() == addonsContaVersao && addons_perfil_da_lista() == perfil));
}

static int catalogoInstalado(const char *chave) {
  if (!autoridadeAtual() || fil_origem_de(chave) != FIL_ORIGEM_CATALOGO) return 1;
  for (int i = 0; i < nAddonsConta; i++)
    if (doAddon(chave, addonsConta[i].id, addonsConta[i].base)) return 1;
  return 0;
}

int fil_addon_ausente(const char *id, const char *base) {
  int ausente = 0, vinculada, dono;
  unsigned versao;
  // Do not hold the rows lock while acquiring addons: discovery uses the reverse order.
  pthread_mutex_lock(&trava);
  vinculada = addonsContaVinculada; versao = addonsContaVersao; dono = perfil;
  pthread_mutex_unlock(&trava);
  if (vinculada && (!addons_travar_lista || !addons_destravar_lista ||
                    !addons_travar_lista(versao, dono))) return 0;
  pthread_mutex_lock(&trava);
  if (autoridadeAtual() && perfil == dono && addonsContaVinculada == vinculada &&
      (!vinculada || addonsContaVersao == versao) &&
      ((id && *id) || (base && *base))) {
    ausente = 1;
    for (int i = 0; i < nAddonsConta; i++)
      if (base && *base ? !strcmp(base, addonsConta[i].base) :
          (id && *id && !strcmp(id, addonsConta[i].id))) ausente = 0;
  }
  pthread_mutex_unlock(&trava);
  if (vinculada) addons_destravar_lista();
  return ausente;
}

static int temEscolha(const Linha *l) {
  return l->visPessoal || l->oculta == OC_PESSOA || l->fila || l->tipo != FIL_TIPO_AUTO ||
         l->tam != FIL_TAM_PADRAO || (heroFonte[0] && !strcmp(heroFonte, l->chave));
}

// #327: a catalog that the person ADDED to the Home on this TV (visPessoal, on) is not swallowed by a collection: the local choice beats the automatic rule, the same way it already beats the account's order.
int fil_adicionada_na_tv(const char *chave) {
  int i, r = 0;
  if (!chave || !chave[0]) return 0;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0) r = linhas[i].visPessoal && !linhas[i].oculta;
  pthread_mutex_unlock(&trava);
  return r;
}

// EXPLICIT CHOICE BY THE PERSON (#204), the only one that protects from eviction a catalog row that NOBODY DECLARES ANYMORE. It is deliberately narrower than temEscolha: `oculta == OC_PESSOA` alone does NOT count, because fil_normalizar also writes it by itself (an old catalog beyond the limit becomes "Out" without the person asking). Those were the rows, 659 of them, that filled the table. What the person really did leaves its own mark: turning on/off/"Out" on the TV (visPessoal), a requested queue (fila), shape or size (tipo/tam), and the highlight source. Renaming and local order do not live in the line (a separate table / global flag). Accepted cost: a file from before visPessoal cannot tell a person's "Out" from an automatic one; it counts as automatic.
static int escolhaExplicita(const Linha *l) {
  return l->visPessoal || l->fila || l->tipo != FIL_TIPO_AUTO ||
         l->tam != FIL_TAM_PADRAO || (heroFonte[0] && !strcmp(heroFonte, l->chave));
}

// Evictable by "nobody declares it anymore": an addon catalog, with no explicit choice, out of the home, not registered in this session, not from the account/collection.
static int orfaDespejavel(const Linha *l) {
  return fil_origem_de(l->chave) == FIL_ORIGEM_CATALOGO &&
         (l->semDecl || l->semAddon) && !l->vista && !l->naHome &&
         !l->ocultaConta && !l->emColecao && l->oculta != OC_COLECAO &&
         !escolhaExplicita(l);
}

static unsigned orfasLiberadas;   // evictions not yet logged

static void logarOrfas(void) {   // com a trava
  int i, mantidas = 0;
  if (!orfasLiberadas) return;
  for (i = 0; i < nLinhas; i++)
    if (fil_origem_de(linhas[i].chave) == FIL_ORIGEM_CATALOGO &&
        (linhas[i].semDecl || linhas[i].semAddon) && escolhaExplicita(&linhas[i])) mantidas++;
  printf("[fileiras] liberadas %u vagas de catalogos que nenhum addon declara "
         "(mantidas %d escolhas da pessoa)\n", orfasLiberadas, mantidas);
  fflush(stdout);
  orfasLiberadas = 0;
}

// Says which catalogs the manifests declare NOW, BEFORE the registration of the cycle. `chaves` = keys of all the candidates read. It marks semDecl on the other catalog lines and, if the evictable ones exceed 25% of the table, it prunes everything at once without waiting for it to fill (cheap: one scan). Whoever calls it guarantees a complete list (same locks as the pruning). Returns how many rows left.
int fil_marcar_declaradas(const char *const *chaves, int n, int perfilDaLista) {
  int i, k, lixo = 0, fora = 0, w = 0;
  if (n <= 0 || !chaves) return 0;
  pthread_mutex_lock(&trava);
  garantir();
  if (perfilDaLista <= 0 || perfilDaLista != perfil) { pthread_mutex_unlock(&trava); return 0; }
  for (i = 0; i < nLinhas; i++) {
    int achou = 0;
    if (fil_origem_de(linhas[i].chave) != FIL_ORIGEM_CATALOGO) { linhas[i].semDecl = 0; continue; }
    for (k = 0; k < n && !achou; k++)
      if (chaves[k] && !strcmp(chaves[k], linhas[i].chave)) achou = 1;
    linhas[i].semDecl = !achou;
  }
  for (i = 0; i < nLinhas; i++) if (orfaDespejavel(&linhas[i])) lixo++;
  if (lixo > FIL_MAX / 4) {
    for (i = 0; i < nLinhas; i++) {
      if (orfaDespejavel(&linhas[i])) { fora++; continue; }
      if (w != i) linhas[w] = linhas[i];
      w++;
    }
    nLinhas = w;
    orfasLiberadas += (unsigned)fora;
    gravar();
  }
  logarOrfas();
  revisao++;
  pthread_mutex_unlock(&trava);
  return fora;
}

static int podarCatalogos(const char *const *ids, const char *const *bases, int n,
                         int perfilDaLista, unsigned versao, int vinculada) {
  int i, w = 0, fora = 0, mudouLista, limpouHero = 0, completa = 1;
  if (n < 0 || n > FIL_ADDONS_MAX || (n && (!ids || !bases))) return 0;
  pthread_mutex_lock(&trava);
  garantir();
  if (perfilDaLista <= 0 || perfilDaLista != perfil) {
    pthread_mutex_unlock(&trava);
    printf("[fileiras] poda adiada: lista de addons %s\n",
           perfilDaLista <= 0 ? "nao veio da conta (pacote/arquivo)" : "e de outro perfil");
    return 0;
  }
  // Do not turn a missing manifest (including one from a disabled addon) into an uninstall. Nor keep a truncated identity/base as authority.
  for (i = 0; i < n; i++) {
    if (!ids[i] || !ids[i][0]) completa = 0;
    if ((ids[i] && strlen(ids[i]) >= sizeof addonsConta[i].id) ||
        (bases[i] && strlen(bases[i]) >= sizeof addonsConta[i].base)) {
      pthread_mutex_unlock(&trava);
      return 0;
    }
  }
  mudouLista = nAddonsConta != n || addonsContaCompleta != completa;
  for (i = 0; i < n; i++) {
    const char *id = ids[i] ? ids[i] : "", *base = bases[i] ? bases[i] : "";
    if (strcmp(addonsConta[i].id, id) || strcmp(addonsConta[i].base, base)) mudouLista = 1;
    snprintf(addonsConta[i].id, sizeof addonsConta[i].id, "%s", id);
    snprintf(addonsConta[i].base, sizeof addonsConta[i].base, "%s", base);
  }
  for (i = n; i < FIL_ADDONS_MAX; i++) memset(&addonsConta[i], 0, sizeof addonsConta[i]);
  nAddonsConta = n; addonsContaCompleta = completa;
  addonsContaVersao = versao; addonsContaVinculada = vinculada;
  for (i = 0; i < nLinhas; i++) {
    if (completa && !catalogoInstalado(linhas[i].chave)) { fora++; continue; }
    if (w != i) linhas[w] = linhas[i];
    w++;
  }
  if (completa && heroFonte[0] && strcmp(heroFonte, "*") && !catalogoInstalado(heroFonte)) {
    heroFonte[0] = 0; limpouHero = 1;
  }
  if (completa && heroFonte2[0] && !catalogoInstalado(heroFonte2)) {
    heroFonte2[0] = 0; limpouHero = 1;
  }
  if (fora || limpouHero) {
    memset(linhas + w, 0, sizeof *linhas * (size_t)(nLinhas - w));
    nLinhas = w; gravar(); registroSujo = 0;
  } else if (mudouLista) revisao++; // colecoes tambem precisam limpar suas fontes
  pthread_mutex_unlock(&trava);
  if (fora) { printf("[fileiras] %d catalogo(s) de addon desinstalado apagados\n", fora); fflush(stdout); }
  return fora;
}

int fil_podar_catalogos(const char *const *ids, const char *const *bases, int n,
                        int perfilDaLista) {
  return podarCatalogos(ids, bases, n, perfilDaLista, 0, 0);
}

int fil_podar_catalogos_de(const char *const *ids, const char *const *bases, int n,
                           int perfilDaLista, unsigned versao) {
  // The caller holds addons_travar_lista until this publication is finished.
  if (!addons_versao || !addons_perfil_da_lista || addons_versao() != versao ||
      addons_perfil_da_lista() != perfilDaLista) return 0;
  return podarCatalogos(ids, bases, n, perfilDaLista, versao, 1);
}

// #319: um addon DESLIGADO conserva as escolhas, mas nao ocupa vaga na Home.
// O desinstalado ja saiu pela poda autoritativa acima. posicaoLigada
// counts every row that is not hidden, so such a row used to eat one of the
// `limite` slots: the real rows after it fell into the queue and the Home was
// shorter than the limit with nothing visible in the gap. `ativos[k]` = the
// add-on is enabled. Only ENABLED add-ons keep rows alive. Returns how many rows changed state.
// Runtime only, never written to the file: re-enabling the add-on brings the
// row back exactly as the person left it.
int fil_marcar_sem_addon(const char *const *ids, const char *const *bases,
                         const int *ativos, int n, int perfilDaLista) {
  int i, mudou = 0, w = 0, limpeza = 0;
  pthread_mutex_lock(&trava);
  garantir();
  if (perfilDaLista <= 0 || perfilDaLista != perfil) {
    pthread_mutex_unlock(&trava);
    return 0;
  }
  for (i = 0; i < nLinhas; i++) {
    int vivo = 0, k;
    if (fil_origem_de(linhas[i].chave) != FIL_ORIGEM_CATALOGO) continue;
    for (k = 0; k < n && !vivo; k++)
      if (ativos[k] && doAddon(linhas[i].chave, ids[k], bases[k])) vivo = 1;
    if (linhas[i].semAddon != !vivo) { linhas[i].semAddon = !vivo; mudou++; }
  }
  // #365: GHOSTS IN "OUT OF THE HOME". A row with no valid choice (default type and size, no queue, no visPessoal, not the highlight source) that was only hidden (OC_SUGESTAO, the automatic proposal, or OC_PESSOA without visPessoal, which is the old file hiding without recording its own link, and is the look of the report: the row stays "Not on Home Screen" forever even after the addon has left) has NO way back anymore. Whoever stored a real value has visPessoal/highlight and stays. This step does not use orfaDespejavel: that one requires !vista, and the report is from the startup that NEVER published the row in this session.
  for (i = 0; i < nLinhas; i++) {
    int morto = fil_origem_de(linhas[i].chave) == FIL_ORIGEM_CATALOGO &&
                linhas[i].semAddon && !linhas[i].vista && !linhas[i].naHome &&
                !linhas[i].ocultaConta && !linhas[i].emColecao &&
                linhas[i].oculta != OC_COLECAO &&
                !linhas[i].visPessoal && !linhas[i].fila &&
                linhas[i].tipo == FIL_TIPO_AUTO && linhas[i].tam == FIL_TAM_PADRAO &&
                (linhas[i].oculta == OC_SUGESTAO ||
                 linhas[i].oculta == OC_PESSOA) &&
                !(heroFonte[0] && !strcmp(heroFonte, linhas[i].chave));
    if (morto) { limpeza++; continue; }
    if (w != i) linhas[w] = linhas[i];
    w++;
  }
  if (w != nLinhas) nLinhas = w;
  if (mudou || limpeza) { revisao++; if (limpeza) gravar(); }
  pthread_mutex_unlock(&trava);
  if (limpeza) {
    printf("[fileiras] #365: %d catalogo(s) sem escolha de addon removido "
           "sairam da aba Fora da Home\n", limpeza);
    fflush(stdout);
  }
  return mudou;
}

// IS THE ADDON NEW FOR THIS PROFILE ON THIS TV? That is the question of the guaranteed slot (cota_vaga_garantida in cotacat.h). New = none of its rows came from this profile's file (it was only registered in this session) and none carries a choice.
int fil_addon_novo(const char *id, const char *base) {
  int i, novo = 1;
  pthread_mutex_lock(&trava);
  garantir();
  for (i = 0; i < nLinhas && novo; i++)
    if (fil_origem_de(linhas[i].chave) == FIL_ORIGEM_CATALOGO &&
        doAddon(linhas[i].chave, id, base) &&
        (linhas[i].doDisco || temEscolha(&linhas[i])))
      novo = 0;
  pthread_mutex_unlock(&trava);
  return novo;
}

// PROFILE SWITCH: releases the list and reads the new profile's file on the next query. It saves nothing here: the file of the profile that left is already up to date.
// Generation of the profile that owns linhas[]; bumped on every real switch so callers holding per-profile snapshots (colfileiras.c) can tell they are stale.
static unsigned perfilGeracao;
// #392: generation of the PASS SNAPSHOTS. It goes up on every profile selection (including the same index) and on logout; perfilGeracao only goes up on a real switch, because colfileiras.c uses it to know whose collections are in memory.
static unsigned passadaGeracao;
unsigned fil_perfil_geracao(void) {
  unsigned g; pthread_mutex_lock(&trava); g = perfilGeracao; pthread_mutex_unlock(&trava); return g;
}

// Profile whose account sent the current addon list (addons.c). Weak for the tests that compile this file without addons.c: there it is 0 (package), which passes.
__attribute__((weak)) int addons_perfil_da_lista(void) { return 0; }

// With the mutex: the list (tag) and the generation belong to this profile of the rows.
static int listaValidaLocked(int perfilLista) {
  return perfilLista <= 0 || perfilLista == perfil;
}

FilPassada fil_passada_ler(void) {
  FilPassada p;
  pthread_mutex_lock(&trava);
  p.geracao = passadaGeracao;
  pthread_mutex_unlock(&trava);
  p.perfilLista = addons_perfil_da_lista();
  return p;
}

int fil_passada_valida(const FilPassada *p) {
  int r;
  pthread_mutex_lock(&trava);
  r = p->geracao == passadaGeracao && listaValidaLocked(p->perfilLista) &&
      listaValidaLocked(addons_perfil_da_lista());
  pthread_mutex_unlock(&trava);
  return r;
}

int fil_lista_e_deste_perfil(int perfilDaLista) {
  int r;
  pthread_mutex_lock(&trava);
  r = perfilDaLista <= 0 || perfilDaLista == perfil;
  pthread_mutex_unlock(&trava);
  return r;
}

void fil_definir_perfil(int p) {
  pthread_mutex_lock(&trava);
  if (p < 0) p = 0;
  passadaGeracao++;   // every selection, even of the same profile
  if (p != perfil) {
    // #294: a pending registry write belongs to the profile that is leaving.
    // Flush it now; left pending, the next fil_gravar_registro wrote it under
    // the NEW profile's file name — with nLinhas already 0 when nothing had
    // reloaded yet, wiping that profile's saved order.
    if (registroSujo && carregado) gravar();
    registroSujo = 0;
    perfilGeracao++;
    perfil = p;
    esquecerAddonsConta();
    nLinhas = 0; ordemLocal = 0; limite = FIL_LIMITE_PADRAO; limiteOrigem = 0;
    memset(linhas, 0, sizeof linhas);
    carregado = 0;
    migrado197 = 0;
    revisao++;
  }
  pthread_mutex_unlock(&trava);
}

// ------------------------------------------------------------------ registro

static int achar(const char *chave) {
  int i;
  for (i = 0; i < nLinhas; i++) if (!strcmp(linhas[i].chave, chave)) return i;
  return -1;
}

static void registrar(const FilPassada *passada, const char *chave,
                      const char *titulo, const char *addon,
                      const char *conteudo, int itens, int podeDespejar) {
  int i, grava = 0;
  if (!chave || !chave[0]) return;
  pthread_mutex_lock(&trava);
  garantir();
  // #392: AN OLD SNAPSHOT CHANGES NOTHING, not even a key that already exists (promoting a suggestion, dirtying the record, clearing semAddon).
  if (passada && (passada->geracao != passadaGeracao ||
                  !listaValidaLocked(passada->perfilLista))) {
    pthread_mutex_unlock(&trava);
    return;
  }
  // Even a snapshot captured after the pruning may contain the old catalog.
  i = achar(chave);
  if (!catalogoInstalado(chave)) {
    pthread_mutex_unlock(&trava); return;
  }
  // #392: A NEW CATALOG KEY DOES NOT ENTER WHILE THE ADDON LIST IS STILL THAT OF THE PROFILE THAT LEFT. This applies to every writer (discovery, home, out of quota): its catalogs would evict this profile's rows and enter at the end.
  // App rows and collection groups do not depend on the list and pass. A profile with no list on the account (addons_marcar_da_conta only runs with a non-empty list) gets no new catalog until it arrives: skipping is the safe side. An EMPTY answer from the account (the local list stays in memory, and it belongs to ANOTHER profile) too: marking that list as the new profile's inserted the other profile's catalogs in its order and evicted its own at the ceiling; what decides is a real list (addons_marcar_da_conta), which also redoes the pass.
  if (i < 0) {
    int o = fil_origem_de(chave);
    if (o != FIL_ORIGEM_APP && o != FIL_ORIGEM_COLECAO &&
        !listaValidaLocked(addons_perfil_da_lista())) {
      pthread_mutex_unlock(&trava);
      return;
    }
  }
  if (i < 0 && !podeDespejar && nLinhas >= FIL_MAX) {
    // ONLY IF IT FITS: this is the registration of the catalogs that the declaration quota left out (descoberta.c). They come in so they can be CHOSEN, and they are not worth evicting anything that is already in the list.
    pthread_mutex_unlock(&trava);
    return;
  }
  if (i < 0) {
    // A new key goes at the END, never in the middle: the same rule as ensureOrderKeysWithPrefs in the web. A catalog that the addon started declaring today must not push down the row the person left at the top.
    // TABLE FULL: EVICTS ONE DISPENSABLE INSTEAD OF REFUSING THE NEW ONE.
    //
    // Refusing silently was a real defect, measured on C9 on 15/09/2026: the account declares 279 catalogs, the file had the 192 rows of the ceiling at that time, and SIX rows drawn on the home did not exist in the rows screen: they could not be moved or turned off. The list must always contain what the person is seeing; that is its purpose.
    //
    // WHAT CAN LEAVE: only an entry that (a) is not on the home now, (b) was not seen in this session, and (c) has everything at the default: nobody turned it off, nor chose a shape or size. The person's configuration is never evicted for lack of space; if only configured rows remain, the new one stays out, but NOW WITH A LOG, which is what was missing to make this diagnosable.
    //
    // THE LAST ELIGIBLE ONE LEAVES, not the first: the position in the table carries the home order, and removing from the end is what disturbs what is already on top the least.
    //
    // FIXED on 20/09/2026, on the owner's C9: the file had 320 rows, 283 of them from Xperience (which declares 605 catalogs) with a chosen SHAPE (type 2/3/4) and the rest hidden: NOTHING dispensable under the rule above. Two consequences: (1) channels, AICat and collections that the home drew were left out of the sheet ("several rows do not appear in the reorder"); (2) WORSE: before filling up, the rule evicted "Continue watching" and "Friends watching" — they are AUTO/default and at startup they are not yet naHome or vista — and they came back IN THE END of the list ("went down"). Therefore:
    //   a. an APP row (continue_watching, social_activity) NEVER leaves;
    //   b. second pass: with no pure dispensable, the last one that is not on the home, was not seen and is not hidden leaves, EVEN with a chosen shape/size: the shape of a row that does not even appear is worth less than the person being able to change the one that does appear. Hidden stays protected: evicting it would bring the row back.
    //   c. the first `limite` rows that are ON also do not leave: they are the home by definition (fil_unir emits in this order and the home cuts at `limite`), even if naHome has not yet been marked in this startup, and in startup is when discovery registers hundreds of keys.
    //   d. third pass, last resort: `vista` stops protecting. On C9 ALL 283 of Xperience are declared on every startup (vista=1) and none is on the home: without this pass the row the person SEES kept being left off the sheet. The last one that is not on the home, is not the app's, is not at the top and is not hidden, leaves.
    // #294: COLLECTION GROUP NEVER LEAVES FOR LACK OF SPACE. On the profile switch the new profile's file loads (762 of 768 lines) and discovery registers hundreds of catalogs BEFORE the account returns the collections (colecoes.c was emptied on the switch). In that window the folders read from disk have vista=0 and naHome=0, that is, "dispensable": 5 of them (Canon & Best-Of, Awards, Directors...) left so a catalog could enter and then came back at the END of the list: "the collections went to the end of the Home" (logs 2KGKSE and DSWQTX). A collection that is truly dead leaves through fil_colecoes_reconciliar, which knows what the account still has.
    if (nLinhas >= FIL_MAX) {
      int v = -1, k, passo, ligadas = 0, topo[FIL_MAX];
      for (k = 0; k < nLinhas; k++) {
        topo[k] = !linhas[k].oculta && ligadas < limite;
        if (!linhas[k].oculta) ligadas++;
      }
      // Before anything, a SUGGESTION leaves first (a catalog outside the quota, nobody asked for it): it comes back by itself on the next pass if there is room again.
      for (k = nLinhas - 1; k >= 0 && v < 0; k--)
        if (linhas[k].oculta == OC_SUGESTAO && !linhas[k].naHome) v = k;
      // #204: a catalog that no addon declares anymore and that the person never chose anything about: the OLDEST one leaves (the first in the table).
      for (k = 0; k < nLinhas && v < 0; k++)
        if (orfaDespejavel(&linhas[k])) { v = k; orfasLiberadas++; break; }
      for (passo = 0; passo < 3 && v < 0; passo++)
        for (k = nLinhas - 1; k >= 0 && v < 0; k--)
          if (!linhas[k].naHome && (passo == 2 || !linhas[k].vista) &&
              !linhas[k].oculta && !topo[k] &&
              fil_origem_de(linhas[k].chave) != FIL_ORIGEM_APP &&
              fil_origem_de(linhas[k].chave) != FIL_ORIGEM_COLECAO &&
              (passo >= 1 || (linhas[k].tipo == FIL_TIPO_AUTO &&
                              linhas[k].tam == FIL_TAM_PADRAO)))
            v = k;
      if (v < 0) {
        pthread_mutex_unlock(&trava);
        printf("[fileiras] tabela cheia (%d) e nada dispensavel: \"%s\" ficou "
               "fora da lista de fileiras\n", FIL_MAX, chave);
        fflush(stdout);
        return;
      }
      // ONLY THE FIRST FIVE, then one line every 100. An addon with more than FIL_MAX catalogs (records 9869/9879: com.aicat, ~300 evictions per startup) filled the log with identical lines, and the upload cuts at 200 KB, so the rest of the session, which was what mattered, never arrived.
      { static unsigned despejos;
        despejos++;
        if (despejos <= 5)
          printf("[fileiras] tabela cheia (%d): \"%s\" saiu para \"%s\" entrar\n",
                 FIL_MAX, linhas[v].titulo[0] ? linhas[v].titulo : linhas[v].chave,
                 chave);
        else if (despejos % 100 == 0)
          printf("[fileiras] tabela cheia (%d): %u fileiras ja sairam para outras entrarem\n",
                 FIL_MAX, despejos);
        fflush(stdout); }
      if (v < nLinhas - 1)
        memmove(&linhas[v], &linhas[v + 1],
                sizeof(Linha) * (size_t)(nLinhas - 1 - v));
      nLinhas--;
    }
    i = nLinhas++;
    memset(&linhas[i], 0, sizeof linhas[i]);
    snprintf(linhas[i].chave, FIL_CHAVE, "%s", chave);
    linhas[i].tam = FIL_TAM_PADRAO;
    linhas[i].itens = -1;
    if (podeDespejar) linhas[i].nova = 1;   // #358: not yet touched by the person
    // Out-of-quota enters OUT OF THE HOME (issue #197). Turned on, it fell into the first free slot of the limit, and fil_escolhida reported it as chosen on the TV: the next return trip asked for it again and it appeared on the home with nobody asking.
    if (!podeDespejar) linhas[i].oculta = OC_SUGESTAO;
    grava = 1;
  } else if (podeDespejar && linhas[i].oculta == OC_SUGESTAO) {
    // Discovery started asking for it (the account's order, larger quota): it stops being a suggestion and becomes like any new candidate, on.
    linhas[i].oculta = 0;
    grava = 1;
  }
  linhas[i].vista = 1;
  linhas[i].semAddon = 0;   // an add-on declared it again
  // Listing a quota-excluded catalog must not restore its Home slot.
  if (podeDespejar) linhas[i].semDecl = 0;
  // THE FIRST TO REGISTER SETS THE NAME, not the last. There are two registrars: discovery with the catalog name (already with customTitles), and the home with the name it draws, which for half a dozen known keys is different ("Trending Movies" in place of "trending movies - Filme"). With "the last one sets it", every sync cycle swapped the name back, the revision went up and the list was rebuilt for nothing, and the name flickered on the Settings screen. The catalog name is what IDENTIFIES the row, so it stays.
  if (titulo && titulo[0] && !linhas[i].titulo[0]) {
    snprintf(linhas[i].titulo, FIL_TITULO, "%s", titulo);
    grava = 1;
  }
  // NONE OF THE THREE TOUCHES `grava`. They do not go into the file (see fil_registrar in fileiras.h), and `itens` in particular changes on every sync cycle: marking dirty here would rewrite fileirasui.txt and bump `revisao` on every discovery pass, which is the defect the flickering name had already caused.
  //
  // Same "whoever knows first fills in" rule as the title, and for the same reason: there are TWO registrars and only one of them knows the addon. Discovery registers with the addon name and the catalog type; home.c registers the final list, where there are rows no addon declared.
  if (addon && addon[0] && !linhas[i].addon[0])
    snprintf(linhas[i].addon, sizeof linhas[i].addon, "%s", addon);
  if (conteudo && conteudo[0] && !linhas[i].conteudo[0])
    snprintf(linhas[i].conteudo, sizeof linhas[i].conteudo, "%s", conteudo);
  // The count is the exception: the LAST to know sets it, because it is a snapshot of now. -1 means "don't know" and never erases a number already known.
  if (itens >= 0) linhas[i].itens = itens;
  // Marks, does not write: whoever scans registers dozens of keys in a row, and one rewrite per key is a write to flash for no reason. The flush is explicit, in fil_gravar_registro. And it is "only when CHANGED": discovery registers the same ~16 keys on every sync cycle, and none of them is news.
  if (grava) registroSujo = 1;
  pthread_mutex_unlock(&trava);
}

void fil_registrar(const char *chave, const char *titulo,
                   const char *addon, const char *conteudo, int itens) {
  registrar(NULL, chave, titulo, addon, conteudo, itens, 1);
}
void fil_registrar_de(const FilPassada *p, const char *chave, const char *titulo,
                      const char *addon, const char *conteudo, int itens) {
  registrar(p, chave, titulo, addon, conteudo, itens, 1);
}
void fil_registrar_se_couber_de(const FilPassada *p, const char *chave,
                                const char *titulo, const char *addon,
                                const char *conteudo) {
  registrar(p, chave, titulo, addon, conteudo, -1, 0);
}

void fil_registrar_se_couber(const char *chave, const char *titulo,
                             const char *addon, const char *conteudo) {
  registrar(NULL, chave, titulo, addon, conteudo, -1, 0);
}

int fil_escolhida(const char *chave) {
  int i, r = -1;
  if (!chave || !chave[0]) return -1;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0 && !linhas[i].oculta && !linhas[i].ocultaConta && !linhas[i].emColecao && !linhas[i].semAddon) {
    int p = posicaoLigada(i);
    // Explicit additions retain quota priority even while excluded from slots.
    if ((!linhas[i].semDecl || linhas[i].visPessoal || linhas[i].fila) &&
        (p < limite || linhas[i].fila)) r = p;
  }
  pthread_mutex_unlock(&trava);
  return r;
}

void fil_colecao_catalogo_removido(const char *chave) {
  // Retain removed collection members as known, selectable rows, without
  // promoting them into the next free catalogue slots (#233).
  fil_registrar_se_couber(chave, "", "", "");
  pthread_mutex_lock(&trava);
  int i = achar(chave);
  if (i >= 0 && !temEscolha(&linhas[i]) && !linhas[i].naHome &&
      !(ordemLocal && linhas[i].doDisco && !linhas[i].oculta &&
        posicaoLigada(i) < limite) && linhas[i].oculta != OC_COLECAO) {
    linhas[i].oculta = OC_COLECAO;
    registroSujo = 1;
  }
  pthread_mutex_unlock(&trava);
}

void fil_colecao_catalogo_restaurado(const char *chave) {
  pthread_mutex_lock(&trava);
  garantir();
  int i = achar(chave);
  if (i >= 0 && linhas[i].oculta == OC_COLECAO) {
    linhas[i].oculta = 0;
    registroSujo = 1;
  }
  pthread_mutex_unlock(&trava);
}

int fil_conta_dono(const char *usuario) {
  if (!usuario) usuario = "";
  pthread_mutex_lock(&trava);
  garantir();
  int mudou = donoAuto[0] && strcmp(donoAuto, usuario);
  if (mudou) esquecerAddonsConta();
  if (mudou) for (int i = 0; i < nLinhas; i++) {
    if (linhas[i].oculta == OC_COLECAO) linhas[i].oculta = OC_SUGESTAO;
    linhas[i].ocultaConta = 0; linhas[i].emColecao = 0;
    linhas[i].addVenceConta = 0;   // a escolha era contra a OUTRA conta
  }
  if (strcmp(donoAuto, usuario)) {
    snprintf(donoAuto, sizeof donoAuto, "%s", usuario);
    gravar();
  }
  pthread_mutex_unlock(&trava);
  return mudou;
}

void fil_gravar_registro(void) {
  pthread_mutex_lock(&trava);
  if (registroSujo) { registroSujo = 0; gravar(); }
  logarOrfas();
  pthread_mutex_unlock(&trava);
}

void fil_colecoes_reconciliar(const char *const *chaves,
                              const char *const *titulos,
                              const int *ocultas, int n, int autoritativo) {
  int mudou = 0, w = 0;
  if (n < 0 || n > FIL_MAX || (n && !chaves)) return;
  pthread_mutex_lock(&trava);
  garantir();
  for (int i = 0; i < nLinhas; i++) {
    int viva = 1;
    if (autoritativo && fil_origem_de(linhas[i].chave) == FIL_ORIGEM_COLECAO) {
      viva = 0;
      for (int j = 0; j < n && !viva; j++)
        viva = chaves[j] && !strcmp(linhas[i].chave, chaves[j]);
    }
    if (viva) { if (w != i) linhas[w] = linhas[i]; w++; }
    else {
      if (!strcmp(heroFonte, linhas[i].chave)) heroFonte[0] = 0;
      if (!strcmp(heroFonte2, linhas[i].chave)) heroFonte2[0] = 0;
      mudou = 1;
    }
  }
  memset(linhas + w, 0, sizeof *linhas * (size_t)(nLinhas - w));
  nLinhas = w;
  if (mudou) registroSujo = 1;
  pthread_mutex_unlock(&trava);
  // Register all known collection groups, even while Settings is the active
  // screen and Home is not drawing. A rename keeps the same local identity.
  for (int j = 0; j < n; j++) {
    if (!chaves[j] || fil_origem_de(chaves[j]) != FIL_ORIGEM_COLECAO) continue;
    fil_registrar(chaves[j], titulos ? titulos[j] : "", "", "", -1);
    pthread_mutex_lock(&trava);
    int i = achar(chaves[j]);
    if (i >= 0) {
      int o = ocultas && ocultas[j] && !(linhas[i].visPessoal && !linhas[i].oculta &&
                                          linhas[i].addVenceConta);
      if (linhas[i].ocultaConta != o) { linhas[i].ocultaConta = o; revisao++; }
      if (titulos && titulos[j] && strcmp(linhas[i].titulo, titulos[j])) {
        snprintf(linhas[i].titulo, sizeof linhas[i].titulo, "%s", titulos[j]);
        registroSujo = 1;
      }
      linhas[i].fila = 0;
    }
    pthread_mutex_unlock(&trava);
  }
  fil_gravar_registro();
}

int fil_copiar_chaves(char (*saida)[FIL_CHAVE], int max) {
  int n;
  if (!saida || max < 1) return 0;
  pthread_mutex_lock(&trava);
  garantir();
  n = nLinhas < max ? nLinhas : max;
  for (int i = 0; i < n; i++) memcpy(saida[i], linhas[i].chave, FIL_CHAVE);
  pthread_mutex_unlock(&trava);
  return n;
}

void fil_conta_reconciliar(const char *const *chaves, const int *ocultas,
                           const int *emColecao, int n) {
  static Linha novo[FIL_MAX];
  int slots[FIL_MAX], m = 0, k = 0;
  char usados[FIL_MAX] = {0};
  if (n < 0 || n > FIL_MAX || (n && !chaves)) return;
  pthread_mutex_lock(&trava);
  garantir();
  for (int i = 0; i < nLinhas; i++) {
    int o = 0, c = 0;
    for (int j = 0; j < n; j++)
      if (chaves[j] && !strcmp(chaves[j], linhas[i].chave)) {
        o = ocultas && ocultas[j] && !(linhas[i].visPessoal && !linhas[i].oculta &&
                                       linhas[i].addVenceConta);
        c = emColecao && emColecao[j]; break;
      }
    if (linhas[i].ocultaConta != o) { linhas[i].ocultaConta = o; revisao++; }
    if (linhas[i].emColecao != c) { linhas[i].emColecao = c; revisao++; }
    if (fil_origem_de(linhas[i].chave) != FIL_ORIGEM_APP) slots[m++] = i;
  }
  if (!ordemLocal && m) {
    memcpy(novo, linhas, sizeof(Linha) * (size_t)nLinhas);
    for (int j = 0; j < n; j++) {
      int i = chaves[j] ? achar(chaves[j]) : -1;
      if (i >= 0 && !usados[i] && fil_origem_de(linhas[i].chave) != FIL_ORIGEM_APP) {
        usados[i] = 1; novo[slots[k++]] = linhas[i];
      }
    }
    for (int i = 0; i < nLinhas; i++)
      if (!usados[i] && fil_origem_de(linhas[i].chave) != FIL_ORIGEM_APP)
        novo[slots[k++]] = linhas[i];
    if (memcmp(novo, linhas, sizeof(Linha) * (size_t)nLinhas)) {
      memcpy(linhas, novo, sizeof(Linha) * (size_t)nLinhas);
      registroSujo = 1;
    }
  }
  pthread_mutex_unlock(&trava);
  fil_gravar_registro();
}

int fil_n(void) { int v; pthread_mutex_lock(&trava); garantir(); v = nLinhas; pthread_mutex_unlock(&trava); return v; }

const char *fil_chave(int i) {
  return (i >= 0 && i < nLinhas) ? linhas[i].chave : "";
}
const char *fil_titulo(int i) {
  // With no known title the screen shows the KEY, which is ugly but true. Inventing "Fileira 3" would hide which catalog is being turned off.
  if (i < 0 || i >= nLinhas) return "";
  return linhas[i].titulo[0] ? linhas[i].titulo : linhas[i].chave;
}
int fil_linha_oculta(int i) { return (i >= 0 && i < nLinhas && (linhas[i].oculta || linhas[i].ocultaConta || linhas[i].emColecao || linhas[i].semAddon || linhas[i].semDecl)) ? 1 : 0; }
int fil_linha_sem_addon(int i) { return (i >= 0 && i < nLinhas && linhas[i].semAddon) ? 1 : 0; }
int fil_linha_tipo(int i)   { return (i >= 0 && i < nLinhas) ? linhas[i].tipo : FIL_TIPO_AUTO; }
int fil_linha_tam(int i)    { return (i >= 0 && i < nLinhas) ? linhas[i].tam : FIL_TAM_PADRAO; }

int fil_linha_origem(int i) {
  return fil_origem_de((i >= 0 && i < nLinhas) ? linhas[i].chave : "");
}
const char *fil_linha_addon(int i) {
  return (i >= 0 && i < nLinhas) ? linhas[i].addon : "";
}
const char *fil_linha_conteudo(int i) {
  // Translates the protocol code into the word for the screen. "movie"/"series" is what the addons speak; nobody on the sofa needs to see that.
  const char *t = (i >= 0 && i < nLinhas) ? linhas[i].conteudo : "";
  if (!strcmp(t, "movie"))  return "Filmes";
  if (!strcmp(t, "series")) return "Séries";
  return "";
}
int fil_linha_itens(int i) {
  return (i >= 0 && i < nLinhas) ? linhas[i].itens : -1;
}
int fil_linha_na_home(int i) {
  return (i >= 0 && i < nLinhas) ? linhas[i].naHome : 0;
}
int fil_linha_vista(int i) {
  return (i >= 0 && i < nLinhas) ? linhas[i].vista : 0;
}
int fil_aceita_tipo(int i)  { return (i >= 0 && i < nLinhas) && !formaFixa(linhas[i].chave); }

// ------------------------------------------------------------------ mutacao

void fil_alternar(int i) {
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nLinhas) {
    linhas[i].oculta = linhas[i].oculta ? 0 : OC_PESSOA;
    linhas[i].visPessoal = 1;
    linhas[i].nova = 0;
    // Turning it back on through the toggle is an add like any other: same snapshot against the account (#360).
    if (linhas[i].oculta) linhas[i].addVenceConta = 0;
    else linhas[i].addVenceConta = linhas[i].ocultaConta;
    gravar();
  }
  pthread_mutex_unlock(&trava);
}

void fil_ciclar_tipo(int i) {
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nLinhas && !formaFixa(linhas[i].chave)) {
    linhas[i].tipo = (linhas[i].tipo + 1) % FIL_TIPO_N;
    gravar();
  }
  pthread_mutex_unlock(&trava);
}

int fil_estilo_linhas(const char *chave, FilEstiloLinha *l, int max) {
  int o = fil_origem_de(chave), n = 0, k;
  if (o == FIL_ORIGEM_CATALOGO || o == FIL_ORIGEM_COLECAO)
    for (k = 0; k < N_LINHAS_CAT && n < max; k++, n++) if (l) l[n] = LINHAS_CAT[k];
  return n;
}

int fil_estilos(const char *chave, int *tipos, const char **rotulos, int max) {
  FilEstiloLinha l[FIL_TIPO_N];
  int nl = fil_estilo_linhas(chave, l, FIL_TIPO_N), n = 0, k, j;
  for (k = 0; k < nl; k++)
    for (j = 0; j < l[k].n && n < max; j++, n++) {
      if (tipos) tipos[n] = l[k].tipos[j];
      if (rotulos) rotulos[n] = l[k].nomes[j];
    }
  return n;
}

static const char *TAM_PALAVRA[FIL_ESTILO_TAMS] = { "Pequeno", "Médio", "Grande" };
const char *fil_estilo_tam_palavra(int k) {
  return TAM_PALAVRA[k >= 0 && k < FIL_ESTILO_TAMS ? k : 0];
}

const char *fil_estilo_rotulo(const char *chave, int t) {
  (void)chave;
  return fil_tipo_rotulo(t);
}

const char *fil_estilo_ajuda(const char *chave, int t) {
  if (fil_origem_de(chave) == FIL_ORIGEM_COLECAO) {
    if (t == FIL_TIPO_AUTO) return "A forma que a coleção tem na sua conta.";
    // #205: every style applies to a collection row, but the card is always the FOLDER: the collection cover in the style's shape. What the catalog help promises beyond the shape (the Top 10 stack, the Ranking numbers, timeline, sheet, stage, round cut) the folder does not draw: the sentence says only what actually renders.
    switch (t) {
      case FIL_TIPO_CARTAZ:
      case FIL_TIPO_TOP10:
      case FIL_TIPO_RANKING:
      case FIL_TIPO_LINHA_TEMPO:
        return "Cartaz em pé com a capa da coleção.";
      case FIL_TIPO_PALCO:
      case FIL_TIPO_POSTER_GRANDE:
      case FIL_TIPO_POSTER_GRANDE_G: return "Cartaz em pé maior com a capa da coleção.";
      case FIL_TIPO_POSTER_GRANDE_P: return "Cartaz em pé com a capa da coleção.";
      case FIL_TIPO_REDONDA: return "Card quadrado com a capa da coleção.";
      case FIL_TIPO_FICHA:   return "Cartaz com a capa da coleção num card mais largo.";
      case FIL_TIPO_DESTAQUE:
      case FIL_TIPO_LARGA:   return "Card deitado 16:9 com a capa da coleção.";
      case FIL_TIPO_COLECAO:  return "Card deitado médio com a capa da coleção.";
      case FIL_TIPO_SERVICO:  return "Card deitado compacto com a capa da coleção.";
      case FIL_TIPO_DESTAQUE_QUADRADO:
      case FIL_TIPO_DESTAQUE_QUADRADO_M:
      case FIL_TIPO_DESTAQUE_QUADRADO_G:
        return "Card em 4:3 com a capa da coleção.";
      default:                return "A capa da coleção no card do formato escolhido.";
    }
  }
  // The shape sentences are those of the Settings screen (aj_fil_forma_ajuda): the same keys, already translated into the 28 languages.
  switch (t) {
    case FIL_TIPO_CARTAZ:   return "Cartaz em pé 2:3, o mesmo das fileiras de catálogo.";
    case FIL_TIPO_DESTAQUE: return "Arte deitada panorâmica 16:9, como a faixa Destaques.";
    case FIL_TIPO_COLECAO:  return "Arte deitada média: cabe mais que a grande e ainda mostra o cenário.";
    case FIL_TIPO_SERVICO:  return "Arte deitada compacta: a que cabe mais títulos por fileira.";
    case FIL_TIPO_TOP10:    return "Os cartazes empilhados num card só; OK abre a fileira com o número do ranking sobre cada cartaz.";
    case FIL_TIPO_RANKING:  return "Número grande ao lado de cada cartaz, como o Top 10 da Dinâmica. Mostra todos os itens da fileira.";
    case FIL_TIPO_DESTAQUE_QUADRADO:
      return "Arte maior em 4:3: recorta a capa para preencher todo o card.";
    case FIL_TIPO_DESTAQUE_QUADRADO_M:
      return "Arte em 4:3 ainda maior: cabem dois cards e meio por tela.";
    case FIL_TIPO_DESTAQUE_QUADRADO_G:
      return "A maior arte em 4:3: dois cards e um pedaço do próximo por tela.";
    case FIL_TIPO_LARGA:    return "Arte deitada 16:9 com o nome do título dentro do card.";
    case FIL_TIPO_LINHA_TEMPO: return "Cartazes em ordem de lançamento sobre uma linha com os anos, que se desenha conforme você anda.";
    case FIL_TIPO_FICHA:    return "Cartaz com a ficha ao lado: ano, gênero, nota e o começo da sinopse.";
    case FIL_TIPO_PALCO:    return "O título em foco fica grande no centro e os vizinhos diminuem dos dois lados.";
    case FIL_TIPO_HEROI_DIVIDIDO: return "O título em foco aparece grande à esquerda, com arte, nota, sinopse e elenco; os cartazes da fileira correm à direita.";
    case FIL_TIPO_POSTER_GRANDE: return "Cartaz 3:4 grande com logo, gênero, classificação e duas linhas de sinopse na base, sobre um véu na cor predominante da arte.";
    case FIL_TIPO_POSTER_GRANDE_P: return "Pôster 3:4 menor, com logo, gênero e uma linha de sinopse: cabem mais cartazes por tela.";
    case FIL_TIPO_POSTER_GRANDE_G: return "Pôster 3:4 maior, com logo, gênero e três linhas de sinopse sobre o véu na cor da arte.";
    case FIL_TIPO_REDONDA:  return "Foto circular com o nome embaixo, para fileiras de pessoas.";
    case FIL_TIPO_HEROI:    return "Um cartão único do tamanho da fileira, com fundo, selo, título e duas linhas — o banner entre fileiras do Apple TV.";
    default:                return "O app escolhe a forma pelo nome do catálogo e pelo layout da Home.";
  }
}

const char *fil_linha_tipo_rotulo(int i) {
  if (i < 0 || i >= nLinhas) return fil_tipo_rotulo(FIL_TIPO_AUTO);
  return fil_estilo_rotulo(linhas[i].chave, linhas[i].tipo);
}

// --- ITEM ORDER of the collection row (FilOrdem, 2.0.5) ----------------
// The owner asked for the four options beside the style: "order them by year, alphabetical order, list order or random". It applies only to a collection row: the catalog row follows the addon's order, and Continue watching is the resume position; in both, inventing an order here would promise what the source does not deliver.
static const char *ORDEM_ROT[FIL_ORD_N] = {
  "Ordem da lista", "Ano", "Alfabética", "Aleatória"
};

const char *fil_ordem_rotulo(int o) {
  return ORDEM_ROT[o >= 0 && o < FIL_ORD_N ? o : 0];
}

int fil_ordem(const char *chave) {
  int i, v = FIL_ORD_LISTA;
  if (!chave || !chave[0]) return v;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0 && linhas[i].ordem > 0 && linhas[i].ordem < FIL_ORD_N)
    v = linhas[i].ordem;
  pthread_mutex_unlock(&trava);
  return v;
}

int fil_definir_ordem(const char *chave, int o) {
  int i, ok = 0;
  if (!chave || !chave[0] || o < 0 || o >= FIL_ORD_N ||
      fil_origem_de(chave) != FIL_ORIGEM_COLECAO) return 0;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0) {
    ok = 1;
    // Same order: does not rewrite the file nor rebuild the home for nothing.
    if (linhas[i].ordem != o) { linhas[i].ordem = o; gravar(); }
  }
  pthread_mutex_unlock(&trava);
  return ok;
}

int fil_definir_tipo(const char *chave, int t) {
  int i, ok = 0;
  if (!chave || !chave[0] || formaFixa(chave) || !tipoValido(chave, t)) return 0;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0) {
    ok = 1;
    // Same shape: does not rewrite the file nor rebuild the home for nothing.
    if (linhas[i].tipo != t) { linhas[i].tipo = t; gravar(); }
  }
  pthread_mutex_unlock(&trava);
  return ok;
}

int fil_definir_estilo_varias(const int *idx, int n, int t, int tam) {
  int k, feitas = 0, mudou = 0;
  if (!idx || n < 1) return 0;
  pthread_mutex_lock(&trava);
  garantir();
  for (k = 0; k < n; k++) {
    int i = idx[k], vale = 0;
    if (i < 0 || i >= nLinhas) continue;
    if (t >= 0 && !formaFixa(linhas[i].chave) && tipoValido(linhas[i].chave, t)) {
      vale = 1;
      if (linhas[i].tipo != t) { linhas[i].tipo = t; mudou = 1; }
    }
    if (tam >= 0 && tam < FIL_TAM_N) {
      vale = 1;
      if (linhas[i].tam != tam) { linhas[i].tam = tam; mudou = 1; }
    }
    feitas += vale;
  }
  if (mudou) gravar();
  pthread_mutex_unlock(&trava);
  return feitas;
}

void fil_ciclar_tam(int i) {
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nLinhas) {
    linhas[i].tam = (linhas[i].tam + 1) % FIL_TAM_N;
    gravar();
  }
  pthread_mutex_unlock(&trava);
}

// THE SETTINGS LIST FOLLOWS THE HOME UNTIL THE FIRST REORDER.
//
// `linhas[]` was born in REGISTRATION order, which is the order in which each row first appeared, not the order in which the home draws it. While nobody reorders, this does not show, because fil_unir returns the identity. But on the FIRST fil_mover, `ordemLocal` becomes 1 and `linhas[]` starts governing at once: the whole home jumps from the discovery order to the registration order.
//
// On the TV the effect is the one from the report: "I touch the reorder and it goes crazy, drops the one at the top down": the fixed rows ("Continue watching", "Friends watching") are registered by home.c AFTER the catalog ones, so on the first move they collapsed to the end of the home.
//
// With this, the Settings list already shows the real home order, and the first move moves ONE row instead of reshuffling them all.
//
// IT DOES NOT WRITE AND DOES NOT TOUCH `revisao`: it is called from the drawing thread at every rebuild, and bumping the revision here would make the home rebuild forever. Nothing is lost by not writing: while ordemLocal is 0 this order is recalculated from the home on every startup.
// THE LIST FOLLOWS THE HOME UNTIL THE FIRST REORDER: and whoever the home does not have is marked, not erased or reordered.
//
// Two absences have different destinations on purpose:
//
// - AN ABSENT ROW STAYS WHERE IT IS. A row outside the home may just NOT YET BE BUILT: at startup the home publishes in ~16 steps and the collections arrive last. Moving the absent ones to the end (the obvious temptation) would rewrite the position the person gave them, and on every boot a late collection would reappear at the end. They stay put and the sheet marks them "Out of the Home"; the hole of #30 does not come back because visibility does not depend on position: fil_unir emits in the order of its own list, absent or not.
//
// - A LIVE KEY WITHOUT A REGISTRATION GOES TO THE END. fil_registrar discards it when the table is full (FIL_MAX=192, and the owner's file is full of dead keys that AICat generates on every cycle: "because_watched_v11201192"). That is how the FrostView collection appeared on the home and never on the sheet. The rescue takes the slot of a dead row with NO choice by the person (on, default shape and size): losing that registration loses nothing.
void fil_espelhar_ordem(const char *const *chaves,
                        const char *const *titulos, int n) {
  static Linha novo[FIL_MAX];
  char usado[FIL_MAX];
  int i, k = 0;
  if (!chaves || n < 1) return;
  pthread_mutex_lock(&trava);
  garantir();
  memset(usado, 0, sizeof usado);
  for (i = 0; i < n; i++) {
    // "last_session" does not even enter the map: it is player context, not a row, and home.c does not register it, so it cannot become a row of the sheet.
    int p = (chaves[i] && strcmp(chaves[i], "last_session"))
            ? achar(chaves[i]) : -1;
    if (p >= 0) usado[p] = 1;
  }
  // THE RESCUE. The title comes from the caller: the home has it in hand; without it the row would show the raw key until the next registration. The slot comes from a dead row with no choice, compacted out; with no dead row and no slot, it waits for the next build.
  for (i = 0; i < n; i++) {
    int v;
    if (!chaves[i] || !strcmp(chaves[i], "last_session") ||
        achar(chaves[i]) >= 0) continue;
    // #392: a NEW catalog key does not enter (nor evict) with another profile's list; app and collection rows do not depend on it.
    { int o = fil_origem_de(chaves[i]);
      if (o != FIL_ORIGEM_APP && o != FIL_ORIGEM_COLECAO &&
          !listaValidaLocked(addons_perfil_da_lista())) continue; }
    if (nLinhas < FIL_MAX) {
      v = nLinhas++;
    } else {
      // Truly dead and NEVER seen in this session: a collection that only builds late has vista=1 and naHome=0 in this return trip. Without the !vista, the rescue would steal its registration on the first partial publication of the home.
      for (v = 0; v < nLinhas; v++)
        if (!usado[v] && (linhas[v].oculta == OC_SUGESTAO ||
            (!linhas[v].vista && !linhas[v].oculta &&
             linhas[v].tipo == FIL_TIPO_AUTO && linhas[v].tam == FIL_TAM_PADRAO)))
          break;
      if (v >= nLinhas) continue;
      memmove(linhas + v, linhas + v + 1,
              sizeof(Linha) * (size_t)(nLinhas - v - 1));
      nLinhas--;
      memset(usado, 0, sizeof usado);
      for (k = 0; k < n; k++) {
        int p = (chaves[k] && strcmp(chaves[k], "last_session"))
                ? achar(chaves[k]) : -1;
        if (p >= 0) usado[p] = 1;
      }
      v = nLinhas++;
    }
    memset(&linhas[v], 0, sizeof linhas[v]);
    snprintf(linhas[v].chave, FIL_CHAVE, "%s", chaves[i]);
    if (titulos && titulos[i])
      snprintf(linhas[v].titulo, FIL_TITULO, "%s", titulos[i]);
    linhas[v].tam = FIL_TAM_PADRAO;
    linhas[v].itens = -1;
    linhas[v].vista = 1;
    usado[v] = 1;
    registroSujo = 1;
  }
  for (i = 0; i < nLinhas; i++) linhas[i].naHome = usado[i] ? 1 : 0;
  if (ordemLocal) {
    // The order belongs to the person: IT DOES NOT REORDER. The rescue above already puts the new key at the end, which is where fil_unir would place it on the home.
    pthread_mutex_unlock(&trava);
    return;
  }
  if (nLinhas > 0) {
    // IT ONLY REORDERS WHAT THE SCREEN KNOWS, within the positions they already occupy: whoever it did not mention stays exactly where it was. This is what stops a half-built home from demoting the collection that has not yet arrived.
    int slots[FIL_MAX], m = 0;
    char posto[FIL_MAX];
    k = 0;
    for (i = 0; i < nLinhas && m < FIL_MAX; i++)
      if (usado[i]) slots[m++] = i;
    memcpy(novo, linhas, sizeof(Linha) * (size_t)nLinhas);
    memset(posto, 0, sizeof posto);
    for (i = 0; i < n && k < m; i++) {
      int p = (chaves[i] && strcmp(chaves[i], "last_session"))
              ? achar(chaves[i]) : -1;
      if (p >= 0 && !posto[p]) { posto[p] = 1; novo[slots[k++]] = linhas[p]; }
    }
    memcpy(linhas, novo, sizeof(Linha) * (size_t)nLinhas);
  }
  pthread_mutex_unlock(&trava);
}

int fil_mover(int i, int direcao) {
  int j, ret = i;
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nLinhas) {
    int dir = direcao > 0 ? 1 : -1;
    // A HIDDEN ROW IS TRANSPARENT: a move jumps over it and swaps with the next ON one. The previous rule skipped whoever was NOT ON THE HOME (naHome), and that broke the sheet in two tabs: the "On Home" tab lists the ON rows, and a newly added (or queued) on row still has naHome=0 until the home rebuilds; the move jumped over it, or found no neighbor at all and stalled ("I tap the row and it freezes and doesn't move, sometimes it moves only one"). On the tab, the visible neighbor is the next ON row; and that is what the home understands too, because it is the first N ON rows in order.
    j = i + dir;
    while (j >= 0 && j < nLinhas &&
           (linhas[j].oculta || linhas[j].ocultaConta || linhas[j].emColecao || linhas[j].semAddon || linhas[j].semDecl)) j += dir;
    if (j >= 0 && j < nLinhas) {
      Linha t = linhas[i]; linhas[i] = linhas[j]; linhas[j] = t;
      // From the first move on, the local order EXISTS and starts to beat the account's. Before that, the file only stores on/off and shape, and the order remains that of the web app, which is right for whoever never touched it here.
      ordemLocal = 1;
      gravar();
      ret = j;
    }
  }
  pthread_mutex_unlock(&trava);
  return ret;
}

// The GROUP of a row: the name of the addon that declared it, or "" for the app's fixed rows. Two rows with the same addon form a block, and the whole block moves together. See the comment in fil_registrar about the addon field.
// The "group" of a row for block-move purposes is not just the addon name. App rows have an empty addon and COLLECTIONS do too: by the raw name the three things would become one block, and moving a collection would drag "Continue watching" along. So the group follows the ORIGIN of the key: all the app ones are one block, all the collections are another, and each addon is its own block, the same sections the Settings sheet draws.
static const char *grupoDe(int i) {
  static char app[] = "\x01" "app", col[] = "\x01" "col", vazio[] = "";
  int o;
  if (i < 0 || i >= nLinhas) return vazio;
  o = fil_origem_de(linhas[i].chave);
  if (o == FIL_ORIGEM_APP)      return app;
  if (o == FIL_ORIGEM_COLECAO)  return col;
  return linhas[i].addon;
}

// Extent of the block that contains row `i`: walks backward and forward while the addon is the same. Returns [ini, fim] inclusive.
static void blocoDe(int i, int *ini, int *fim) {
  const char *addon = grupoDe(i);
  int a = i, b = i;
  for (; a > 0 && !strcmp(grupoDe(a - 1), addon); a--) {}
  for (; b < nLinhas - 1 && !strcmp(grupoDe(b + 1), addon); b++) {}
  *ini = a; *fim = b;
}

// Moves the whole BLOCK of an addon up or down, swapping with the whole neighboring block (which may have several rows). Returns the new index of row `i` within the block, or `i` if it could not move.
//
// A GHOST BLOCK DOES NOT SWAP VALUE. A block entirely outside the home (an addon that left, a catalog not yet built), swapped with a live block, changed the sheet without changing the home: the same defect as fil_mover, one layer up. A live block jumps over however many ghost blocks lie on the way to the next live one; a ghost block swaps with the direct neighbor, live or not, since its order only counts among ghosts.
int fil_mover_grupo(int i, int direcao) {
  int ret = i;
  pthread_mutex_lock(&trava);
  garantir();
  if (i >= 0 && i < nLinhas) {
    int ini, fim, vIni, vFim, b, q, meuVivo = 0;
    blocoDe(i, &ini, &fim);
    // Mesma regra de fil_mover: bloco "vivo" e bloco com alguma linha LIGADA.
    for (q = ini; q <= fim; q++) if (!linhas[q].oculta) { meuVivo = 1; break; }
    if (direcao > 0) {
      b = fim + 1;
      if (b >= nLinhas) goto sair;
      blocoDe(b, &vIni, &vFim);
      while (meuVivo) {
        int vivo = 0;
        for (q = vIni; q <= vFim; q++) if (!linhas[q].oculta) { vivo = 1; break; }
        if (vivo) break;
        b = vFim + 1;
        if (b >= nLinhas) goto sair;
        blocoDe(b, &vIni, &vFim);
      }
      // Rotaciona [eu][o que passou por cima][vizinho] -> [meio][vizinho][eu].
      { int tamMeu = fim - ini + 1, tamMeio = vFim - fim;
        static Linha tmp[FIL_MAX];
        memcpy(tmp, linhas + ini, sizeof(Linha) * (size_t)tamMeu);
        memmove(linhas + ini, linhas + fim + 1, sizeof(Linha) * (size_t)tamMeio);
        memcpy(linhas + ini + tamMeio, tmp, sizeof(Linha) * (size_t)tamMeu);
        ordemLocal = 1; gravar();
        ret = ini + tamMeio + (i - ini); }
    } else {
      b = ini - 1;
      if (b < 0) goto sair;
      blocoDe(b, &vIni, &vFim);
      while (meuVivo) {
        int vivo = 0;
        for (q = vIni; q <= vFim; q++) if (!linhas[q].oculta) { vivo = 1; break; }
        if (vivo) break;
        b = vIni - 1;
        if (b < 0) goto sair;
        blocoDe(b, &vIni, &vFim);
      }
      // Rotaciona [vizinho][o que passei por baixo][eu] -> [eu][vizinho][meio].
      { int tamMeu = fim - ini + 1, tamMeio = ini - vIni;
        static Linha tmp[FIL_MAX];
        memcpy(tmp, linhas + ini, sizeof(Linha) * (size_t)tamMeu);
        memmove(linhas + vIni + tamMeu, linhas + vIni,
                sizeof(Linha) * (size_t)tamMeio);
        memcpy(linhas + vIni, tmp, sizeof(Linha) * (size_t)tamMeu);
        ordemLocal = 1; gravar();
        ret = vIni + (i - ini); }
    }
  }
sair:
  pthread_mutex_unlock(&trava);
  return ret;
}

// ------------------------------------------------------------------ consulta

int fil_oculta(const char *chave) {
  int i, v = 0;
  if (!chave || !chave[0]) return 0;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  // Only the person's choice turns it off: a suggestion (OC_SUGESTAO) is not "I don't want it", and the account's order may still ask for the catalog.
  if (i >= 0) v = linhas[i].oculta == OC_PESSOA || linhas[i].oculta == OC_COLECAO || linhas[i].ocultaConta;
  pthread_mutex_unlock(&trava);
  return v;
}

int fil_tipo(const char *chave) {
  int i, v = FIL_TIPO_AUTO;
  if (!chave || !chave[0]) return FIL_TIPO_AUTO;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0) v = linhas[i].tipo;
  pthread_mutex_unlock(&trava);
  return v;
}

// The row's Size times the shape factor. With a cap on the 4:3 factor: "Large" (1.2) over the large 4:3 would give 972x729, and the row alone would take more than two thirds of the screen: the largest one is already the requested size.
static float escalaCom(int tam, int t) {
  float f = fil_tipo_fator(t), v = fil_tam_escala(tam) * f;
  if (f > 1.0f && v > FATOR_4_3_G) v = FATOR_4_3_G;
  return v;
}
float fil_escala(const char *chave) {
  int i;
  float v = 1.0f;
  if (!chave || !chave[0]) return 1.0f;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0) v = escalaCom(linhas[i].tam, linhas[i].tipo);
  pthread_mutex_unlock(&trava);
  return v;
}
float fil_escala_tipo(const char *chave, int t) {
  int i, tam = FIL_TAM_PADRAO;
  if (chave && chave[0]) {
    pthread_mutex_lock(&trava);
    garantir();
    i = achar(chave);
    if (i >= 0) tam = linhas[i].tam;
    pthread_mutex_unlock(&trava);
  }
  return escalaCom(tam, t);
}

unsigned fil_revisao(void) {
  unsigned v;
  pthread_mutex_lock(&trava);
  garantir();
  v = revisao;
  pthread_mutex_unlock(&trava);
  return v;
}

int fil_tem_ordem(void) {
  int v;
  pthread_mutex_lock(&trava);
  garantir();
  v = ordemLocal && nLinhas > 0;
  pthread_mutex_unlock(&trava);
  return v;
}

int fil_unir(const char *const *chaves, int n, int *saida, int max) {
  int q = 0, i, j;
  char usado[FIL_MAX * 8];
  if (!chaves || !saida || n < 1) return 0;
  if (n > (int)sizeof usado) n = (int)sizeof usado;
  pthread_mutex_lock(&trava);
  garantir();
  memset(usado, 0, (size_t)n);
  if (ordemLocal) {
    for (i = 0; i < nLinhas; i++)
      for (j = 0; j < n && q < max; j++)
        if (!usado[j] && chaves[j] && !strcmp(chaves[j], linhas[i].chave)) {
          saida[q++] = j; usado[j] = 1; break;
        }
  }
  // WHAT THE LOCAL CHOICE DOES NOT KNOW IS NOT LOST: it goes to the end, in the order it already had (which is the account's, applied before this point). Same rule and same reason as catordem_unir: without this loop, a catalog installed after the local order was saved would vanish from the home.
  for (j = 0; j < n && q < max; j++) if (!usado[j]) saida[q++] = j;
  pthread_mutex_unlock(&trava);
  return q;
}

void fil_recarregar(void) {
  pthread_mutex_lock(&trava);
  // The cloud row snapshot omits this device's row/memory budget.
  nLinhas = 0; ordemLocal = 0; limiteOrigem = 0;
  memset(linhas, 0, sizeof linhas);
  registroSujo = 0;
  carregar(); revisao++;
  pthread_mutex_unlock(&trava);
}

void fil_esquecer(void) {
  pthread_mutex_lock(&trava);
  passadaGeracao++;   // #392: snapshots from before the logout do not count
  esquecerAddonsConta();
  nLinhas = 0;
  ordemLocal = 0;
  donoAuto[0] = 0;
  limite = FIL_LIMITE_PADRAO;
  limiteOrigem = 0;
  carregado = 1;   // do not reread the file of whoever left
  migrado197 = 1;  // lista vazia: nada a limpar
  memset(linhas, 0, sizeof linhas);
  gravar();
  registroSujo = 0;  // just written; nothing pending for a later switch to flush
  pthread_mutex_unlock(&trava);
}

#ifdef FIL_TESTE
// Test seam: esquecer() CANNOT reread the file (it erased the file of whoever left), but the full-table test needs truly "dead" rows: loaded from disk, with vista=0, which is what the rescue looks for.
void fil_teste_recarregar(void) { carregado = 0; }
// Clears the "seen in this session" mark of ONE row. The eviction on a full table can only remove whoever was not seen, and in a test all of them were just registered; without this seam there is no way to exercise the path the C9 defect took (old rows, read from disk, with vista=0).
void fil_teste_esquecer_vista(int i) {
  if (i >= 0 && i < nLinhas) linhas[i].vista = 0;
}
// A key's row index: with the change to the table summary the rows get reordered, and whoever tests the addon change needs the MARKED row, not a fixed position.
int fil_teste_achar(const char *chave) {
  int i;
  for (i = 0; i < nLinhas; i++) if (chave && !strcmp(linhas[i].chave, chave)) return i;
  return -1;
}
#endif

// SORTS THE LIST BY ADDON: first the app's fixed rows, then collections, then the catalogs grouped by addon name. Within each addon the relative order is preserved: the function is a stable sort.
//
// The person calls this when the list is mixed and they want to see "what belongs to Xperience together". Because it changes the order, `ordemLocal` becomes 1: the sorting is their choice, not a side effect.
void fil_ordenar_por_addon(void) {
  static Linha novo[FIL_MAX];
  int i, k = 0;
  pthread_mutex_lock(&trava);
  garantir();
  // Step 1: app and collections first, in the order they already have.
  for (i = 0; i < nLinhas; i++)
    if (fil_origem_de(linhas[i].chave) != FIL_ORIGEM_CATALOGO)
      novo[k++] = linhas[i];
  // Passo 2: catalogos agrupados por addon, na ordem de primeira aparicao.
  { char vistos[FIL_MAX][48]; int nV = 0;
    for (i = 0; i < nLinhas; i++) {
      const char *a = linhas[i].addon;
      int j;
      if (fil_origem_de(linhas[i].chave) != FIL_ORIGEM_CATALOGO) continue;
      for (j = 0; j < nV; j++) if (!strcmp(vistos[j], a)) break;
      if (j < nV) continue;   // addon ja teve a vez
      if (nV < FIL_MAX) snprintf(vistos[nV], 48, "%s", a);
      nV++;
      for (j = i; j < nLinhas; j++)
        if (fil_origem_de(linhas[j].chave) == FIL_ORIGEM_CATALOGO &&
            !strcmp(linhas[j].addon, a))
          novo[k++] = linhas[j];
    }
  }
  memcpy(linhas, novo, sizeof(Linha) * (size_t)k);
  nLinhas = k;
  ordemLocal = 1;
  gravar();
  pthread_mutex_unlock(&trava);
}

// ONE-TIME CLEANUP OF #197, for whoever already has the file damaged by the two defects that b98ae90 closed: (a) the arrow burst at the limit hid the rows the person had, and (b) out-of-quota catalogs came in ON and took the slots (the reporter's Xperience actor rows).
//
// THE FILE DOES NOT RECORD WHY A ROW IS HIDDEN OR ON: hidden by the burst and hidden by the person are the same "1"; on by automatic registration and added by the person are the same "0". So the rule does not guess row by row: it acts only when the file has the PATTERN of the defect, and it uses as proof of choice the one thing the person said outside this file: the ACCOUNT's catalog order (`contaLigadas`, the keys the account has in order and did not turn off).
//
//   pattern: large table (>= 256 rows: only an addon with hundreds of catalogs produces the mass registration), hidden >= 2 x limit, at least one hidden row that the account has on AND at least one intruder.
//   (a)     hidden by the person, no queue, catalog, ON IN THE ACCOUNT -> turned back on, in the place it was (the burst did not move anyone).
//   (b)     intruder: on, catalog, no queue, default shape and size, that the account does NOT have in its order, from an addon with >= 100 rows in the table -> becomes a suggestion ("Out of Home" tab, an OK brings it back).
//
// Outside the pattern it changes nothing. Whether or not it cleans up, it writes the mark and does not run again on this profile. Returns how many rows changed.
#define MIGRA_MIN_LINHAS 256
#define MIGRA_MIN_ADDON  100
static int naLista(const char *chave, const char *const *l, int n) {
  int k;
  for (k = 0; k < n; k++) if (l[k] && !strcmp(l[k], chave)) return 1;
  return 0;
}
static int linhasDoPrefixo(const char *chave) {
  const char *u = strchr(chave, '_');
  size_t t = u ? (size_t)(u - chave) : strlen(chave);
  int i, c = 0;
  for (i = 0; i < nLinhas; i++)
    if (!strncmp(linhas[i].chave, chave, t) && linhas[i].chave[t] == '_') c++;
  return c;
}
static int intruso(int i, const char *const *conta, int n) {
  const Linha *l = &linhas[i];
  return !l->oculta && !l->fila && l->tipo == FIL_TIPO_AUTO &&
         l->tam == FIL_TAM_PADRAO &&
         fil_origem_de(l->chave) == FIL_ORIGEM_CATALOGO &&
         !naLista(l->chave, conta, n) && linhasDoPrefixo(l->chave) >= MIGRA_MIN_ADDON;
}
static int restauravel(int i, const char *const *conta, int n) {
  const Linha *l = &linhas[i];
  return l->oculta == OC_PESSOA && !l->fila &&
         fil_origem_de(l->chave) == FIL_ORIGEM_CATALOGO && naLista(l->chave, conta, n);
}
int fil_migrar_197(const char *const *contaLigadas, int n) {
  int i, ocultas = 0, volta = 0, saem = 0, feito = 0;
  pthread_mutex_lock(&trava);
  garantir();
  if (migrado197) { pthread_mutex_unlock(&trava); return 0; }
  for (i = 0; i < nLinhas; i++) {
    if (linhas[i].oculta) ocultas++;
    if (restauravel(i, contaLigadas, n)) volta++;
    else if (intruso(i, contaLigadas, n)) saem++;
  }
  if (nLinhas >= MIGRA_MIN_LINHAS && ocultas >= 2 * limite && volta > 0 && saem > 0) {
    for (i = 0; i < nLinhas; i++) {
      if (restauravel(i, contaLigadas, n)) { linhas[i].oculta = 0; feito++; }
      else if (intruso(i, contaLigadas, n)) { linhas[i].oculta = OC_SUGESTAO; feito++; }
    }
    printf("[fileiras] limpeza #197: %d fileira(s) da conta voltaram para a home, "
           "%d catalogo(s) fora da cota foram para Fora da Home (%d linhas, %d ocultas, limite %d)\n",
           volta, saem, nLinhas, ocultas, limite);
  } else {
    printf("[fileiras] limpeza #197: arquivo sem o padrao do defeito, nada mudou "
           "(%d linhas, %d ocultas, limite %d, %d da conta ocultas, %d intrusos)\n",
           nLinhas, ocultas, limite, volta, saem);
  }
  fflush(stdout);
  migrado197 = 1;
  gravar();
  pthread_mutex_unlock(&trava);
  return feito;
}
