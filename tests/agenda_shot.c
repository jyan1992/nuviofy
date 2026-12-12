// AGENDA SCREENSHOTS, without interaction and without network.
//
// It exists for the reason that tests/ajustes_shot.c and tests/social_shot.c already record: a TV interface judged only by code comes out unreadable at 3 m. Two traps already caught in this repository ONLY show up when you look: the radius of gfx_cor is a FRACTION OF THE HEIGHT (passing pixels draws a capsule), and light text on a light surface disappears.
//
// What each photo proves:
//   -vazia          the state of someone who follows nothing: the screen has to explain what to do, not stay black;
//   -hoje           the TIMELINE at the top: the "TODAY" origin band, the node with an aura for today's premiere, the numerals aligned against the axis and the synopsis that the focused row opens;
//   -curta          the SAME right column with a ONE-LINE synopsis: this is the case that made the old slab keep the lower third empty, and now the row has the same height as the others;
//   -mes            the month band when the calendar turns over, the long wait ("in N weeks") without the written-out date swallowing the column, and the focused row WITHOUT a synopsis: the right column is deliberately empty, instead of receiving filler;
//   -mesvazio       today in AUGUST with the first premiere in SEPTEMBER. It proves the defect the owner photographed: TWO month headers came out and the upper one had no row below it. Only ONE must come out;
//   -semdata        the separator, the DASHED axis and the ended / cancelled series with the STATUS in place of the numeral;
//   -reduzido       the same screen with "reduce animations": the alarm clock does not shake and the waves stay still and opaque. The state of the reminder MUST NOT depend on animating;
//   -aviso          the card of an overdue reminder, which is the only warning a TV without push can give;
//   -menu           the side bar open with the Agenda item and the new icon;
//   -semchave       the Agenda WITHOUT a TMDB key (the owner's Samsung, 22/09): series that only the progress/reminder knows, filled by the FAKE Cinemeta of this capture (name, poster, date and genre in place of "Series" and the grey rectangle), the amber source warning under the caption, and "No confirmed date" on the series that no source dated;
//   -tmdbdesligado  the same with the key in the package and the TMDB setting off: the warning now points to Settings > Integrations > TMDB;
//   -fx-*           WITHOUT ANY NETWORK (fixtures): the focused row with the quote, the MODAL that OK opens (actions + release history since the reminder, with watched / not watched / unknown), the headline reading card in focus, the opened news item with cover and the QR fallback; and the same rows in German and Russian with long texts (-fx-de-*, -fx-ru-*), which is where the text overflowed the card;
//   -lembrete-*     the four states of the circular reminder button in the hero: off/on, at rest/in focus. On at rest is the EMERALD circle; the focused one is the light surface with the dark clock, and the line above it becomes the button's caption, which is the only name a silent circular button has.
//
// THE DATA COMES IN THROUGH THE DISK (agenda-p1.txt and lembretes-p1.txt inside NUVIO_DADOS), as in social_shot.c: this way the photo also proves the FORMAT of the file. If it changes and the reading does not follow, the screen comes out empty.
#include "agenda.h"
#include "nvtmp.h"
#include "agendaui.h"
#include "noticias.h"
#include "layout.h"
#include "agendaviso.h"
#include "menu.h"
#include "detail.h"
#include "home.h"
#include "catalogo.h"
#include "dados.h"
#include "ajustes.h"
#include "rail_shot.h"
#include "perfis.h"
#include "shot_arte.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "descoberta.h"
#include "noticia.h"
#include "leitura.h"
#include "vistoep.h"
#include <time.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { DES_AGENDA = 0, DES_AVISO, DES_MENU, DES_DETALHE };
// Settings written to disk and read by ajustes_dir: it is the public path for choosing the language and "reduce animations" with no test setter. The keys are the same as in ajustes.txt on the device.
// NUVIO_SHOT_THEME is optional, to prove the accent states without changing the default.
// LANGUAGE BY ENVIRONMENT VARIABLE, with Portuguese as the default.
//
// The screenshots of this harness serve TWO audiences: the review of the work, which is done in Portuguese like the rest of the repository, and the album of the post in English. Recompiling to change the language is the kind of friction that makes someone publish the wrong screenshot: NUVIO_SHOT_EN=1 solves it without touching the code.
// INTERFACE FONT BY VARIABLE: NUVIO_SHOT_FONTE=3 (Montserrat, the owner's TV one) writes the same "fonteInterface" key in the device's ajustes.txt.
static void fonteDeTeste(FILE *f) {
  const char *fo = getenv("NUVIO_SHOT_FONTE");
  if (fo && *fo) fprintf(f, "fonteInterface %d\n", atoi(fo));
}
static void ajustesDeTeste(int idiomaIngles, int animReduzidas) {
  char caminho[600];
  const char *temaEnv = getenv("NUVIO_SHOT_THEME");
  FILE *f;
  { const char *en = getenv("NUVIO_SHOT_EN");
    if (en && *en && *en != '0') idiomaIngles = 1; }
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dados_dir());
  f = fopen(caminho, "w");
  if (!f) return;
  fprintf(f, "idioma %d\nanimacoes %d\n", idiomaIngles, animReduzidas);
  fonteDeTeste(f);
  shot_arte_material(f);   // NUVIO_SHOT_VIDRO=0: o material solido
  if (temaEnv && *temaEnv) {
    char *fim;
    long tema = strtol(temaEnv, &fim, 10);
    if (*fim == '\0' && tema >= 0 && tema < 12)
      fprintf(f, "selected_theme %ld\n", tema);
  }
  fclose(f);
  ajustes_dir(dados_dir());
}
static int oQue;

static void tecla(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  if (oQue == DES_MENU) menu_evento(&e);
  else { agendaui_evento(&e); e.type = SDL_KEYUP; agendaui_evento(&e); }
}
// OK HELD in the Agenda: KEYDOWN, wait for NV_HOLD_MS to pass, KEYUP. It is on KEYUP that agendaui decides between a reminder (tap) and the context menu.
static void segurarOk(void) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN;
  agendaui_evento(&e);
  SDL_Delay(NV_HOLD_MS + 100);
  e.type = SDL_KEYUP;
  agendaui_evento(&e);
}

static void teclaDet(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  detail_evento(&e);
  e.type = SDL_KEYUP;
  detail_evento(&e);
}

// THE MOCKUP ARTWORK BEHIND (only with NUVIO_SHOT_ARTE): the background of frame 8 is the artwork with the gradient veil of .fundo of glass-ilha.html (black at 70% at the top, 92% of the 60% downwards). Without the variable, the usual flat background.
static void arteDeFundo(void) {
  int y;
  if (!getenv("NUVIO_SHOT_ARTE") || !*getenv("NUVIO_SHOT_ARTE")) return;
  shot_arte_desenhar(0.0f);
  for (y = 0; y < 1080; y += 6) {
    float t = y / 648.0f, a;
    a = t >= 1.0f ? 0.92f : 0.70f + 0.22f * t;
    gfx_cor((GfxRect){ 0, (float)y, 1920, 6 }, 0, 0.0235f, 0.0275f, 0.035f, a);
  }
}

static void captura(const char *nome, SDL_Window *win) {
  int i;
  rail_shot_aplicar();
  for (i = 0; i < 90; i++) {
    SDL_PumpEvents();
    txt_novo_quadro();
    tex_novo_quadro();
    // WIDE BUDGET for decoding per frame. With 6 (the device's value, where the artwork arrives over several seconds) the hero screenshots came out with the background empty or not, depending on the luck of the race: a photo that changes from one run to the next is no use for judging anything.
    tex_bombear(32);
    gfx_novo_quadro();
    switch (oQue) {
      case DES_AVISO:   agendaviso_atualizar(1.0f / 60.0f, SDL_GetTicks()); break;
      case DES_MENU:    menu_atualizar(1.0f / 60.0f, SDL_GetTicks());       break;
      case DES_DETALHE: detail_atualizar(1.0f / 60.0f, SDL_GetTicks());     break;
      default:          agendaui_atualizar(1.0f / 60.0f, SDL_GetTicks());   break;
    }
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    arteDeFundo();
    switch (oQue) {
      case DES_AVISO:   agendaviso_desenhar(SDL_GetTicks()); break;
      case DES_MENU:    menu_desenhar(SDL_GetTicks());       break;
      case DES_DETALHE: detail_desenhar(SDL_GetTicks());     break;
      default:          agendaui_desenhar(SDL_GetTicks());   break;
    }
    if (oQue != DES_MENU && oQue != DES_DETALHE) rail_shot_desenhar(MENU_AGENDA);
    if (i == 89) {
      unsigned char *pix = malloc(1920 * 1080 * 4);
      SDL_Surface *s;
      int y;
      assert(pix);
      glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
      assert(s);
      for (y = 0; y < 1080; y++)
        memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
      assert(SDL_SaveBMP(s, nome) == 0);
      SDL_FreeSurface(s);
      free(pix);
    }
    SDL_GL_SwapWindow(win);
  }
  printf("captura: %s\n", nome);
  // TEXTURE COST OF THE SCREEN, per screenshot. The Agenda draws one poster per row and the decoding ceiling comes from the DRAWING WIDTH (tex_obter_larg), so changing the poster size changes the memory of the screen, and without a number the discussion becomes a matter of taste. `quentes` is what was drawn in this frame or the previous one, which is exactly the set the screen needs.
  { int it, pend, q; long b, bq;
    tex_estatisticas(&it, &pend, &b, &q, &bq);
    printf("[tex] %s: quentes=%d %ld KB (cache %d itens, %ld KB)\n",
           nome, q, bq / 1024, it, b / 1024); }
}

// One line of agenda-p1.txt, in the format that agenda.c reads:
// imdb TAB titulo TAB poster TAB situacao TAB temp TAB ep TAB nomeEp TAB
// dataProx TAB dataUlt TAB visto TAB sinopse TAB tipoEp TAB rede TAB duracao
// TAB temporadas
//
// The last five were added with the timeline. Writing it HERE, and not through agenda_registrar_extra, is what makes the photo also prove the FORMAT of the file: if the writing and the reading disagree, the screen comes out without a synopsis and the capture shows it.
static void poeLinha(char *dst, size_t tam, const char *imdb, const char *titulo,
                     const char *poster, int sit, int t, int e,
                     const char *nomeEp, const char *prox, const char *ult,
                     const char *sinopse, const char *tipoEp, const char *rede,
                     int duracao, int temporadas) {
  size_t n = strlen(dst);
  snprintf(dst + n, tam - n,
           "%s\t%s\t%s\t%d\t%d\t%d\t%s\t%s\t%s\t%lld\t%s\t%s\t%s\t%d\t%d\n",
           imdb, titulo, poster, sit, t, e, nomeEp, prox, ult, 4000000000LL,
           sinopse, tipoEp, rede, duracao, temporadas);
}

// The FAKE CINEMETA of the -semchave capture. The posters are local files: the capture has no network, and tex_obter_larg reads a disk path in the same way. tt5550004 does not exist (404): it is the series that keeps the fallback name.
static char *cinemetaFalso(const char *url, int segundos, const char *const *cab, int *st) {
  static const struct { const char *id, *json; } R[] = {
    { "tt5550001", "{\"meta\":{\"name\":\"Slow Horses\",\"status\":\"Continuing\","
      "\"poster\":\"deploy/app/art/07.jpg\",\"genres\":[\"Thriller\"],\"runtime\":\"48 min\","
      "\"videos\":[{\"season\":5,\"episode\":2,\"name\":\"Missing Persons\",\"released\":\"2026-09-10T05:00:00.000Z\"},"
      "{\"season\":5,\"episode\":3,\"name\":\"Uncle Sam\",\"released\":\"2026-09-18T05:00:00.000Z\","
      "\"overview\":\"Lamb descobre quem mandou seguir River.\"}]}}" },
    { "tt5550002", "{\"meta\":{\"name\":\"The Diplomat\",\"status\":\"Continuing\","
      "\"poster\":\"deploy/app/art/08.jpg\",\"genres\":[\"Drama\"],\"runtime\":\"50 min\","
      "\"videos\":[{\"season\":3,\"episode\":1,\"name\":\"Estreia\",\"released\":\"2026-10-02T08:00:00.000Z\"}]}}" },
    { "tt5550003", "{\"meta\":{\"name\":\"Only Murders in the Building\","
      "\"poster\":\"deploy/app/art/09.jpg\",\"genres\":[\"Comedy\"],"
      "\"videos\":[{\"season\":6,\"episode\":1,\"name\":\"Sem dia\"}]}}" },
    { "tt5550005", "{\"meta\":{\"name\":\"Mindhunter\",\"status\":\"Ended\","
      "\"poster\":\"deploy/app/art/10.jpg\",\"genres\":[\"Crime\"],\"runtime\":\"60 min\","
      "\"videos\":[{\"season\":2,\"episode\":9,\"name\":\"Final\",\"released\":\"2019-08-16T07:00:00.000Z\"}]}}" },
  };
  size_t i;
  (void)segundos; (void)cab;
  *st = 404;
  if (!strstr(url, "v3-cinemeta.strem.io/meta/series/")) return NULL;
  for (i = 0; i < sizeof R / sizeof R[0]; i++)
    if (strstr(url, R[i].id)) { *st = 200; return strdup(R[i].json); }
  return NULL;
}

// --- THE FIXTURES OF THE MODAL AND OF THE NEWS -----------------------------------
//
// The Cinemeta grid of the capture's series: T3E5..T3E9, with the reminder on at 20/08 (lembretes-p4.txt) and "today" at 16/09 — five episodes in the window.
static char *cinemetaModal(const char *url, int segundos, const char *const *cab, int *st) {
  (void)segundos; (void)cab;
  *st = 404;
  if (!strstr(url, "v3-cinemeta.strem.io/meta/series/tt777000")) return NULL;
  *st = 200;
  // The GERMAN series has its own grid (T2), with long, compound episode names: this is what tests the column cut of the name in the history.
  if (strstr(url, "tt7770002"))
    return strdup("{\"meta\":{\"name\":\"Die Schule\",\"videos\":["
      "{\"season\":2,\"episode\":5,\"name\":\"Weltraumbahnhofsicherheitsbeauftragtenversammlung\",\"released\":\"2026-09-04T07:00:00.000Z\"},"
      "{\"season\":2,\"episode\":6,\"name\":\"Die Rückkehr der Donaudampfschifffahrtsgesellschaftskapitänswitwe\",\"released\":\"2026-09-11T07:00:00.000Z\"},"
      "{\"season\":2,\"episode\":7,\"name\":\"Donaudampfschifffahrtsgesellschaftskapitänswitwe\",\"released\":\"2026-09-18T07:00:00.000Z\"}]}}");
  return strdup("{\"meta\":{\"name\":\"Foundation\",\"videos\":["
    "{\"season\":3,\"episode\":5,\"name\":\"The Pleasure of Your Company\",\"released\":\"2026-08-22T07:00:00.000Z\"},"
    "{\"season\":3,\"episode\":6,\"name\":\"Shadows in the Math\",\"released\":\"2026-08-29T07:00:00.000Z\"},"
    "{\"season\":3,\"episode\":7,\"name\":\"A Song for the End of Everything\",\"released\":\"2026-09-05T07:00:00.000Z\"},"
    "{\"season\":3,\"episode\":8,\"name\":\"The Paths That Choose Us\",\"released\":\"2026-09-12T07:00:00.000Z\"},"
    "{\"season\":3,\"episode\":9,\"name\":\"The Last Empress\",\"released\":\"2026-09-16T07:00:00.000Z\"},"
    "{\"season\":3,\"episode\":10,\"name\":\"Sem dia\"}]}}");
}

static char *lerTudo(const char *nome) {
  FILE *f = fopen(nome, "rb"); long n; char *b;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  b = malloc((size_t)n + 1);
  if (b) { size_t k = fread(b, 1, (size_t)n, f); b[k] = 0; }
  fclose(f);
  return b;
}

// A string for JSON (quotes and backslashes escaped; the rest passes as UTF-8).
static void jsonStr(char *dst, size_t tam, const char *s) {
  size_t n = 0;
  if (n + 1 < tam) dst[n++] = '"';
  for (; *s && n + 3 < tam; s++) {
    if (*s == '"' || *s == '\\') dst[n++] = '\\';
    dst[n++] = *s;
  }
  if (n + 1 < tam) dst[n++] = '"';
  dst[n] = 0;
}

// THE NEWS NETWORK, fake. "https://worker.test/arc" is the Samsung path (JSON from the worker, the same parse as noticia.c) assembled with what the EXTRACTOR took out of the real fixture tests/fixtures/noticia-arc.html. Only the cover is swapped for a local artwork, because the capture has no network and no image disk cache. IMDb returns an empty 202, which is what it really returns to a client with no JavaScript (measured 29/09/2026): it is the QR fallback.
static char *noticiaFalsa(const char *url, const char *corpo, int *st) {
  (void)corpo;
  *st = 404;
  if (strstr(url, "/v1/noticia?u=")) {
    static char js[16384];
    char *html = lerTudo("tests/fixtures/noticia-arc.html");
    Leitura L;
    char t[1400];
    size_t n = 0;
    int i;
    if (!html) return NULL;
    leitura_extrair(html, "https://www.estadao.com.br/minha-serie/play/233083-foundation-2-temporada/", &L);
    free(html);
    n += (size_t)snprintf(js + n, sizeof js - n, "{\"url\":\"https://www.estadao.com.br/minha-serie/play/233083-foundation-2-temporada/\",");
    jsonStr(t, sizeof t, L.titulo); n += (size_t)snprintf(js + n, sizeof js - n, "\"titulo\":%s,", t);
    jsonStr(t, sizeof t, L.resumo); n += (size_t)snprintf(js + n, sizeof js - n, "\"resumo\":%s,", t);
    n += (size_t)snprintf(js + n, sizeof js - n, "\"imagem\":\"deploy/app/art/12.jpg\",");
    jsonStr(t, sizeof t, L.site); n += (size_t)snprintf(js + n, sizeof js - n, "\"site\":%s,\"paragrafos\":[", t);
    for (i = 0; i < L.n; i++) {
      jsonStr(t, sizeof t, L.par[i]);
      n += (size_t)snprintf(js + n, sizeof js - n, "%s%s", i ? "," : "", t);
    }
    snprintf(js + n, sizeof js - n, "]}");
    *st = 200;
    return strdup(js);
  }
  if (strstr(url, "imdb.com")) { *st = 202; return strdup(""); }
  return NULL;
}

// The headlines of the capture's series, from the DISK (noticias2-<imdb>-<lingua>.txt, the format that noticias.c writes): "now" at the top so that the 6 h validity counts, and the instants relative to now for "3 h ago", "yesterday", "4 days ago".
static void noticiasFixture(const char *imdb, const char *lingua, const char *const *manch, int nm) {
  static const char *const FONTE[] = { "Estadão", "IMDb", "Omelete", "Variety", "Collider" };
  static const int HORAS[] = { 3, 26, 96, 150, 400 };
  static const char *const LINK[] = { "https://worker.test/arc", "https://www.imdb.com/pt/news/ni64147012/",
                                      "https://worker.test/arc", "https://worker.test/arc", "https://worker.test/arc" };
  char nome[120], txt[8192];
  size_t n = 0;
  long long agora = (long long)time(NULL);
  int i;
  n += (size_t)snprintf(txt + n, sizeof txt - n, "%lld\n", agora);
  for (i = 0; i < nm && i < 5; i++)
    n += (size_t)snprintf(txt + n, sizeof txt - n, "%ld\t%s\t%s\t%s\t%lld\t%s\n",
                          20260916L - i, i == 4 ? "30 ago" : "16 set", FONTE[i], manch[i],
                          agora - (long long)HORAS[i] * 3600LL, LINK[i]);
  snprintf(nome, sizeof nome, "noticias2-%s-%s.txt", imdb, lingua);
  dados_gravar_leve(nome, txt);
}

static void idiomaDeTeste(int idioma) {
  char caminho[600];
  FILE *f;
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dados_dir());
  f = fopen(caminho, "w");
  if (!f) return;
  fprintf(f, "idioma %d\nanimacoes 0\n", idioma);
  fonteDeTeste(f);
  fclose(f);
  ajustes_dir(dados_dir());
}

static void esperaHistorico(const char *imdb) {
  AgEp h[8];
  int k, est = AG_HIST_BUSCANDO;
  for (k = 0; k < 300; k++) {
    agenda_historico(imdb, h, 8, &est);
    if (est == AG_HIST_PRONTO || est == AG_HIST_FALHOU) break;
    SDL_Delay(10);
  }
  printf("historico de %s: estado %d\n", imdb, est);
}

// Waits for the agenda thread and lets the screen rebuild (agendaui_atualizar rebuilds on the 1 -> 0 edge of agenda_atualizando).
static void esperaFio(void) {
  int k;
  for (k = 0; k < 300 && agenda_atualizando(); k++) SDL_Delay(10);
  printf("fio da agenda terminou: %d\n", !agenda_atualizando());
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : nvt("/nuvio-agenda");
  char nome[600];
  char cache[20000] = "";
  SDL_Window *w;
  SDL_GLContext gl;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  w = SDL_CreateWindow("Nuvio: revisao da Agenda", SDL_WINDOWPOS_CENTERED,
                       SDL_WINDOWPOS_CENTERED, 1920, 1080,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(160);
  gfx_icones_dir("deploy/app/art");

  dados_iniciar(".");
  { const char *esperado = getenv("NUVIO_DADOS");
    if (!esperado || !esperado[0] || strcmp(dados_dir(), esperado)) {
      printf("FALHA: dados_dir() e [%s], esperado [%s]. Rode por tests/agenda_shot.sh.\n",
             dados_dir(), esperado ? esperado : "(vazia)");
      return 1;
    } }
  agenda_definir_hoje("2026-09-16");
  // Portuguese: the key of the translation table IS the Portuguese, and it is in that language that the owner judges the screen. With the English build the new words (the ones not yet in idioma_tab.h) would appear loose in the middle of the English, and the photo would say more about the table than about the design.
  ajustesDeTeste(0, 0);

  // --- 1. O ESTADO VAZIO ----------------------------------------------------
  agenda_iniciar();
  agenda_montar();
  snprintf(nome, sizeof nome, "%s-vazia.bmp", saida);
  captura(nome, w);

  // --- the data, through the disk -------------------------------------------------
  //
  // The synopses are MADE UP, and they can only be here: the TMDB body does not enter the test (there is no network) and what the photo needs to prove is that two synopsis lines fit and cut. None of them comes close to the device.
  poeLinha(cache, sizeof cache, "tt10255564", "Foundation",
           "deploy/app/art/00.jpg", AG_VOLTANDO, 3, 9, "The Last Empress",
           "2026-09-16", "2026-09-12",
           getenv("NUVIO_SHOT_SO")
             ? "Gaal e Salvor chegam a Trantor no dia em que o Império anuncia o fim da linhagem genética."
             : "Gaal and Salvor reach Trantor on the day the Empire announces the "
               "end of the genetic dynasty, and the Foundation has to decide whether "
               "the Plan is still worth anything after three hundred years.",
           "finale", "Apple TV+", 58, 3);
  poeLinha(cache, sizeof cache, "tt1520211", "The Last of Us",
           "deploy/app/art/01.jpg", AG_VOLTANDO, 2, 4, "Day One",
           "2026-09-17", "2026-09-10",
           "Ellie atravessa Seattle sozinha.",
           "standard", "HBO", 52, 2);
  poeLinha(cache, sizeof cache, "tt2661044", "Severance",
           "deploy/app/art/02.jpg", AG_VOLTANDO, 3, 1, "The Other Half",
           "2026-09-19", "2025-03-21",
           "Mark acorda do outro lado do andar severado e encontra uma porta que "
           "não existia no mapa do departamento.",
           "premiere", "Apple TV+", 47, 3);
  poeLinha(cache, sizeof cache, "tt7366338", "Andor",
           "deploy/app/art/03.jpg", AG_VOLTANDO, 3, 1, "", "2026-11-04", "",
           "", "premiere", "Disney+", 44, 2);
  poeLinha(cache, sizeof cache, "tt0944947", "Succession",
           "deploy/app/art/04.jpg", AG_VOLTANDO, 0, 0, "", "", "2026-02-11",
           "", "", "HBO", 62, 4);
  poeLinha(cache, sizeof cache, "tt0903747", "Breaking Bad",
           "deploy/app/art/05.jpg", AG_ENCERRADA, 0, 0, "", "", "2013-09-29",
           "", "", "AMC", 47, 5);
  poeLinha(cache, sizeof cache, "tt9999991", "Uma Série Cancelada",
           "deploy/app/art/06.jpg", AG_CANCELADA, 0, 0, "", "", "2023-05-26",
           "", "", "", 0, 1);
  dados_gravar("agenda-p1.txt", cache);
  // Two reminders on, one of them OVERDUE (premieres today): this is what the opening card will show.
  dados_gravar("lembretes-p1.txt",
               "tt10255564\t2026-09-16\t0\n"
               "tt2661044\t2026-09-19\t0\n");
  // READ THE DISK AGAIN. agenda_iniciar() only reloads when the PROFILE changes: this avoids one file read per frame on the device. Here the files were born after the first read, so going to profile 2 and back is the public path for forcing a reread. The first version of this capture came out with the card closed for exactly this reason.
  perfis_definir_ativo(2); agenda_iniciar();
  perfis_definir_ativo(1); agenda_iniciar();

  // The catalogue comes in too: the list of "series I follow" comes from CatItem.naLista, and without it only the two with a reminder would appear.
  { CatItem ci[7];
    static const char *ID[7] = { "tt10255564", "tt1520211", "tt2661044",
                                 "tt7366338", "tt0944947", "tt0903747",
                                 "tt9999991" };
    static const char *TIT[7] = { "Foundation", "The Last of Us", "Severance",
                                  "Andor", "Succession", "Breaking Bad",
                                  "Uma Série Cancelada" };
    static const char *GEN[7] = {
      "Programa de TV \xc2\xb7 Drama \xc2\xb7 Ficcao cientifica",
      "Programa de TV \xc2\xb7 Drama \xc2\xb7 Aventura",
      "Programa de TV \xc2\xb7 Drama \xc2\xb7 Misterio",
      "Programa de TV \xc2\xb7 Drama \xc2\xb7 Ficcao cientifica",
      "Programa de TV \xc2\xb7 Drama",
      "Programa de TV \xc2\xb7 Crime \xc2\xb7 Drama",
      "Programa de TV \xc2\xb7 Drama" };
    static const int NOTA[7] = { 84, 81, 0, 79, 0, 96, 0 };
    int i;
    memset(ci, 0, sizeof ci);
    for (i = 0; i < 7; i++) {
      snprintf(ci[i].imdb, sizeof ci[i].imdb, "%s", ID[i]);
      snprintf(ci[i].tipo, sizeof ci[i].tipo, "%s", "series");
      snprintf(ci[i].titulo, sizeof ci[i].titulo, "%s", TIT[i]);
      snprintf(ci[i].poster, sizeof ci[i].poster, "deploy/app/art/0%d.jpg", i);
      // The landscape artwork of the left column (C1) comes from the catalogue backdrop when the record has no still/backdrop of its own.
      snprintf(ci[i].backdrop, sizeof ci[i].backdrop, "deploy/app/art/0%d.jpg", i);
      snprintf(ci[i].genero, sizeof ci[i].genero, "%s", GEN[i]);
      snprintf(ci[i].meta, sizeof ci[i].meta, "%s", "2026 · 3 temporadas");
      ci[i].nota = NOTA[i];
      ci[i].naLista = 1;
      ci[i].nTemporadas = 3;
    }
    cat_definir_tudo(ci, 7, NULL, 0); }

  // --- 2. O TOPO DO EIXO: a origem "HOJE" e a estreia de hoje em foco -------
  agendaui_iniciar();
  snprintf(nome, sizeof nome, "%s-hoje.bmp", saida);
  captura(nome, w);
  // Only the capture compared to the mockup (quick iteration): NUVIO_SHOT_SO=hoje.
  if (getenv("NUVIO_SHOT_SO") && !strcmp(getenv("NUVIO_SHOT_SO"), "hoje")) {
    printf("PASS: captura -hoje gravada.\n");
    return 0;
  }
  if (getenv("NUVIO_SHOT_SO") && !strcmp(getenv("NUVIO_SHOT_SO"), "calendario")) {
    // THE FOCUS ON THE SEGMENTED control of the island (C1): "Month" focused, "List" still active.
    tecla(SDLK_UP); tecla(SDLK_RIGHT);
    snprintf(nome, sizeof nome, "%s-cabecalho.bmp", saida);
    captura(nome, w);
    tecla(SDLK_RETURN);
    snprintf(nome, sizeof nome, "%s-calendario.bmp", saida);
    captura(nome, w);
    tecla(SDLK_RETURN); tecla(SDLK_RETURN);
    assert(agendaui_menu_aberto());
    tecla(SDLK_ESCAPE);
    assert(!agendaui_menu_aberto());
    tecla(SDLK_LEFT);
    tecla(SDLK_UP); tecla(SDLK_UP); tecla(SDLK_UP);
    // The selected day must be preserved when moving to the next month.
    tecla(SDLK_RIGHT); tecla(SDLK_RETURN);
    snprintf(nome, sizeof nome, "%s-calendario-proximo-mes.bmp", saida);
    captura(nome, w);
    tecla(SDLK_UP); tecla(SDLK_UP); tecla(SDLK_UP);
    tecla(SDLK_RIGHT); tecla(SDLK_RIGHT); tecla(SDLK_RETURN);
    snprintf(nome, sizeof nome, "%s-calendario-lista.bmp", saida);
    captura(nome, w);
    printf("PASS: captura -calendario gravada.\n");
    return 0;
  }

  // --- 2b. THE LATEST NEWS as a quote, the context menu and the panel ------
  // Real network (Google News): waits up to 8 s for the answer to the first line. With no network the photo comes out with the synopsis, which is the right behaviour.
  { int i; for (i = 0; i < 80 && !noticias_respondeu("tt10255564"); i++) SDL_Delay(100); }
  printf("noticias Foundation: %d manchete(s)\n", noticias_n("tt10255564"));
  snprintf(nome, sizeof nome, "%s-noticia.bmp", saida);
  captura(nome, w);
  // HOLDING still opens the SAME modal that the short tap opens now.
  segurarOk();
  snprintf(nome, sizeof nome, "%s-ctx.bmp", saida);
  captura(nome, w);
  tecla(SDLK_DOWN); tecla(SDLK_RETURN);
  snprintf(nome, sizeof nome, "%s-ctx-noticias.bmp", saida);
  captura(nome, w);
  tecla(SDLK_ESCAPE); tecla(SDLK_ESCAPE);

  // --- 3. ONE LINE OF SYNOPSIS: The Last of Us --------------------------------
  // The case the owner's request names. With the synopsis below, a short sentence opened the same 86px and a third of the slab was left blank; in the right column it simply takes up fewer lines and the height does not change.
  tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-curta.bmp", saida);
  captura(nome, w);

  // --- 4. A VIRADA DE MES: Andor estreia em novembro ------------------------
  { int i; for (i = 0; i < 2; i++) tecla(SDLK_DOWN); }
  snprintf(nome, sizeof nome, "%s-mes.bmp", saida);
  captura(nome, w);

  // --- 5. THE END OF THE LIST: the separator, the dashed axis and the ones with no date -------
  { int i; for (i = 0; i < 3; i++) tecla(SDLK_DOWN); }
  snprintf(nome, sizeof nome, "%s-semdata.bmp", saida);
  captura(nome, w);

  // --- 6. THE MONTH HEADER WITH NO ROWS BELOW IT -----------------------------
  //
  // With "today" on 30 August and the first premiere on 16 September, the origin band read AUGUST 2026 and the turnover header read SEPTEMBER 2026 right below it, with nothing between the two. That is what was in the owner's capture (SEPTEMBER empty, OCTOBER with the first series). The photo has to show ONE header, the one for the month that really starts there.
  agenda_definir_hoje("2026-08-30");
  agenda_montar();
  agendaui_iniciar();
  snprintf(nome, sizeof nome, "%s-mesvazio.bmp", saida);
  captura(nome, w);
  agenda_definir_hoje("2026-09-16");
  agenda_montar();

  // --- 7. REDUCE ANIMATIONS -------------------------------------------------
  // The alarm clock does not shake and the waves stay STILL and opaque. The photo exists because the on state must not depend on motion: whoever turns this setting on still needs to know which lines are marked.
  ajustesDeTeste(0, 1);
  agendaui_iniciar();
  snprintf(nome, sizeof nome, "%s-reduzido.bmp", saida);
  captura(nome, w);
  ajustesDeTeste(0, 0);

  // --- 8. O CARTAO DO LEMBRETE VENCIDO -------------------------------------
  oQue = DES_AVISO;
  agendaviso_mostrar_se_houver();
  printf("cartao de lembrete aberto: %d\n", agendaviso_aberto());
  snprintf(nome, sizeof nome, "%s-aviso.bmp", saida);
  captura(nome, w);

  // --- 9. A BARRA LATERAL com o item Agenda em foco ------------------------
  oQue = DES_MENU;
  menu_iniciar();
  menu_abrir();
  tecla(SDLK_DOWN); tecla(SDLK_DOWN); tecla(SDLK_DOWN); tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-menu.bmp", saida);
  captura(nome, w);

  // --- 10. THE FOUR STATES OF THE REMINDER BUTTON --------------------------
  //
  // The record of tt10255564 in the cache gets a FUTURE date, which is the button's condition: with today's date it would appear too, but the photo would lack the most common case ("in 3 days").
  agenda_registrar("tt10255564", "Foundation", "", "Returning Series", 3, 9,
                   "The Last Empress", "2026-09-19", "2026-09-12");
  oQue = DES_DETALHE;
  { HomeItem it;
    memset(&it, 0, sizeof it);
    it.indice = 0;
    it.rect = (GfxRect){ 760.0f, 340.0f, 248.0f, 372.0f };
    it.titulo = "Foundation";
    it.arte = "deploy/app/art/00.jpg";
    detail_abrir(&it); }

  // ON at rest: the emerald circle. (tt10255564 already has a reminder in the reminders file written above.)
  printf("lembrete de tt10255564: %d\n", agenda_lembrete("tt10255564"));
  snprintf(nome, sizeof nome, "%s-lembrete-ligado.bmp", saida);
  captura(nome, w);

  // LIGADO em foco: superficie clara, relogio escuro-esmeralda, e a linha acima
  // vira a legenda do botao.
  teclaDet(SDLK_RIGHT);
  snprintf(nome, sizeof nome, "%s-lembrete-ligado-foco.bmp", saida);
  captura(nome, w);

  // DESLIGADO em foco: o OK sobre o botao focado alterna e grava.
  teclaDet(SDLK_RETURN);
  printf("lembrete depois do OK: %d\n", agenda_lembrete("tt10255564"));
  snprintf(nome, sizeof nome, "%s-lembrete-desligado-foco.bmp", saida);
  captura(nome, w);

  // OFF at rest: the focus goes back to the primary button.
  teclaDet(SDLK_LEFT);
  snprintf(nome, sizeof nome, "%s-lembrete-desligado.bmp", saida);
  captura(nome, w);

  // --- 11. NO TMDB KEY -------------------------------------------------------
  //
  // Profile 3, EMPTY cache, catalogue with no series at all in the list: the five rows come only from the reminders (third source of agenda_montar), which is the case of the series the owner follows and that the TV's catalogue did not publish. The thread really runs: only the GET is fake.
  agenda_rede_teste(cinemetaFalso);
  { CatItem ci;
    memset(&ci, 0, sizeof ci);
    snprintf(ci.imdb, sizeof ci.imdb, "%s", "tt0000001");
    snprintf(ci.tipo, sizeof ci.tipo, "%s", "movie");
    snprintf(ci.titulo, sizeof ci.titulo, "%s", "Fora da lista");
    cat_definir_tudo(&ci, 1, NULL, 0); }
  perfis_definir_ativo(3);
  dados_gravar("lembretes-p3.txt",
               "tt5550001\t\t0\n" "tt5550002\t\t0\n" "tt5550003\t\t0\n"
               "tt5550004\t\t0\n" "tt5550005\t\t0\n");
  agenda_iniciar();
  oQue = DES_AGENDA;
  agendaui_iniciar();
  esperaFio();
  snprintf(nome, sizeof nome, "%s-semchave.bmp", saida);
  captura(nome, w);
  // The end of the list: the series that no source knows is the one with no date.
  { int i; for (i = 0; i < 4; i++) tecla(SDLK_DOWN); }
  snprintf(nome, sizeof nome, "%s-semchave-fim.bmp", saida);
  captura(nome, w);

  // --- 12. KEY IN THE PACKAGE, TMDB SETTING OFF --------------------------
  // tmdb_enabled 1 = "Off" (V_LIGA). The key is fake and is never used: with the setting off, desc_chave_tmdb() returns "".
  desc_tmdb_definir("0123456789abcdef0123456789abcdef");
  { char caminho[600];
    FILE *f;
    snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dados_dir());
    f = fopen(caminho, "w");
    if (f) { fprintf(f, "idioma %d\nanimacoes 0\ntmdb_enabled 1\n",
                     getenv("NUVIO_SHOT_EN") && *getenv("NUVIO_SHOT_EN") != '0');
             fonteDeTeste(f); fclose(f); ajustes_dir(dados_dir()); } }
  printf("chave TMDB para o fio: [%s]\n", desc_chave_tmdb()[0] ? "sim" : "nao");
  agendaui_iniciar();
  snprintf(nome, sizeof nome, "%s-tmdbdesligado.bmp", saida);
  captura(nome, w);
  agenda_rede_teste(NULL);

  // --- 13. THE MODAL, THE HEADLINES AND THE NEWS, WITHOUT NETWORK ------------------------
  //
  // Profile 4, cache and reminders from the disk. The three series have their own IMDb (tt777000*) so that the headlines come from the fixture file and not from the real search that the -noticia capture already did for tt10255564.
  agenda_rede_teste(cinemetaModal);
  noticia_rede_teste(noticiaFalsa);
  perfis_definir_ativo(4);
  idiomaDeTeste(0);
  cache[0] = 0;
  poeLinha(cache, sizeof cache, "tt7770001", "Foundation", "deploy/app/art/00.jpg",
           AG_VOLTANDO, 3, 9, "The Last Empress", "2026-09-16", "2026-09-12",
           "Gaal and Salvor reach Trantor on the day the Empire announces the end of the genetic dynasty.",
           "finale", "Apple TV+", 58, 3);
  poeLinha(cache, sizeof cache, "tt7770002", "Die Schule der magischen Tiere: Weltraumabenteuer",
           "deploy/app/art/03.jpg", AG_VOLTANDO, 2, 7,
           "Donaudampfschifffahrtsgesellschaftskapitänswitwe", "2026-09-18", "2026-09-11",
           "Eine Donaudampfschifffahrtsgesellschaftskapitänswitwe erbt überraschend eine Raumstation.",
           "mid_season", "ZDFneo Fernsehproduktionsgesellschaft", 52, 2);
  poeLinha(cache, sizeof cache, "tt7770003", "Достопримечательности Санкт-Петербурга",
           "deploy/app/art/05.jpg", AG_VOLTANDO, 1, 4, "Высокопревосходительство",
           "2026-09-21", "2026-09-14", "", "premiere", "Кинопоиск", 47, 1);
  dados_gravar("agenda-p4.txt", cache);
  dados_gravar("lembretes-p4.txt", "tt7770001\t2026-09-16\t0\t2026-08-20\n"
                                   "tt7770002\t2026-09-18\t0\t2026-09-01\n");
  { static const char *const PT[] = {
      "Foundation: 2ª temporada da série do Apple TV+ ganha primeiras imagens e novos nomes no elenco",
      "Asimov's daughter on what her father would have thought of Apple's adaptation",
      "Fundação: o que esperar do episódio final da terceira temporada",
      "Apple TV renova Foundation para a quarta temporada",
      "Os bastidores das filmagens em Praga" };
    static const char *const DE[] = {
      "Foundation: Donaudampfschifffahrtsgesellschaftskapitänswitwe erklärt die Staffelfinalvorbereitungen",
      "Asimovs Tochter über die Serienadaption",
      "Foundation: Was das Staffelfinale bringt",
      "Apple verlängert Foundation um eine vierte Staffel",
      "Hinter den Kulissen in Prag" };
    static const char *const RU[] = {
      "«Основание»: высокопревосходительство и достопримечательности финального сезона раскрыты",
      "Дочь Азимова о сериале",
      "«Основание»: чего ждать от финала",
      "Apple продлила «Основание» на четвёртый сезон",
      "Съёмки в Праге" };
    noticiasFixture("tt7770001", "pt", PT, 5);
    noticiasFixture("tt7770001", "de", DE, 5);
    noticiasFixture("tt7770001", "ru", RU, 5);
    noticiasFixture("tt7770002", "de", DE, 5);
    noticiasFixture("tt7770003", "ru", RU, 5); }
  // THE WATCHED MAP of tt7770001: T3E5 and T3E6 watched, T3E7 not, and the rest the map does not know: the three states the modal writes.
  vistoep_esquecer();
  vistoep_definir("tt7770001", 3, 5, 1);
  vistoep_definir("tt7770001", 3, 6, 1);
  vistoep_definir("tt7770001", 3, 7, 0);
  // The German one: the three states with the German labels ("Nicht gesehen" is the longest for the state column).
  vistoep_definir("tt7770002", 2, 5, 1);
  vistoep_definir("tt7770002", 2, 6, 0);
  { CatItem ci[3];
    static const char *ID[3] = { "tt7770001", "tt7770002", "tt7770003" };
    int i;
    memset(ci, 0, sizeof ci);
    for (i = 0; i < 3; i++) {
      snprintf(ci[i].imdb, sizeof ci[i].imdb, "%s", ID[i]);
      snprintf(ci[i].tipo, sizeof ci[i].tipo, "%s", "series");
      snprintf(ci[i].genero, sizeof ci[i].genero, "%s",
               "Programa de TV \xc2\xb7 Science-Fiction-Abenteuer");
      snprintf(ci[i].meta, sizeof ci[i].meta, "%s", "2026 · 3 temporadas");
      ci[i].nota = 84 - i * 3;
      ci[i].naLista = 1;
      ci[i].nTemporadas = 3;
    }
    snprintf(ci[0].titulo, sizeof ci[0].titulo, "%s", "Foundation");
    snprintf(ci[1].titulo, sizeof ci[1].titulo, "%s", "Die Schule der magischen Tiere: Weltraumabenteuer");
    snprintf(ci[2].titulo, sizeof ci[2].titulo, "%s", "Достопримечательности Санкт-Петербурга");
    snprintf(ci[0].poster, sizeof ci[0].poster, "%s", "deploy/app/art/00.jpg");
    snprintf(ci[1].poster, sizeof ci[1].poster, "%s", "deploy/app/art/03.jpg");
    snprintf(ci[2].poster, sizeof ci[2].poster, "%s", "deploy/app/art/05.jpg");
    cat_definir_tudo(ci, 3, NULL, 0); }
  agenda_iniciar();
  oQue = DES_AGENDA;
  agendaui_iniciar();
  snprintf(nome, sizeof nome, "%s-fx-foco.bmp", saida);
  captura(nome, w);
  // O OK (toque curto) ABRE O MODAL.
  tecla(SDLK_RETURN);
  esperaHistorico("tt7770001");
  snprintf(nome, sizeof nome, "%s-fx-modal.bmp", saida);
  captura(nome, w);
  // Acoes: Assistir T3E7, Abrir o titulo, Ultimas noticias, Marcar 3, Desligar.
  tecla(SDLK_DOWN); tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-fx-modal-foco.bmp", saida);
  captura(nome, w);
  tecla(SDLK_RETURN);
  // A manchete em foco pede o trecho depois de 350 ms parada.
  SDL_Delay(420);
  snprintf(nome, sizeof nome, "%s-aquece.bmp", saida);
  captura(nome, w);
  SDL_Delay(100);
  snprintf(nome, sizeof nome, "%s-fx-manchetes.bmp", saida);
  captura(nome, w);
  tecla(SDLK_RETURN);
  SDL_Delay(150);
  snprintf(nome, sizeof nome, "%s-fx-noticia.bmp", saida);
  captura(nome, w);
  tecla(SDLK_DOWN); tecla(SDLK_DOWN); tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-fx-noticia-rolada.bmp", saida);
  captura(nome, w);
  tecla(SDLK_ESCAPE);
  tecla(SDLK_DOWN);
  tecla(SDLK_RETURN);
  SDL_Delay(150);
  snprintf(nome, sizeof nome, "%s-fx-noticia-qr.bmp", saida);
  captura(nome, w);
  tecla(SDLK_ESCAPE); tecla(SDLK_ESCAPE);
  // Marking the released ones as watched: the history changes in the same frame.
  tecla(SDLK_DOWN);
  tecla(SDLK_RETURN);
  snprintf(nome, sizeof nome, "%s-fx-modal-vistos.bmp", saida);
  captura(nome, w);
  tecla(SDLK_ESCAPE);
  // GLASS: the same modal in the glass interface.
  ajustes_definir_vidro(1);
  vistoep_definir("tt7770001", 3, 7, 0);
  tecla(SDLK_RETURN);
  snprintf(nome, sizeof nome, "%s-fx-modal-vidro.bmp", saida);
  captura(nome, w);
  tecla(SDLK_ESCAPE);
  ajustes_definir_vidro(0);

  // GERMAN AND RUSSIAN: the title, the episode, the network and the long quote, and the bell caption ("Erinnerung aktiv", "Напоминание включено") in the 120 px column. Focus on the second row (the German) and on the third (the Russian).
  idiomaDeTeste(6);
  agendaui_iniciar();
  tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-fx-de-foco.bmp", saida);
  captura(nome, w);
  tecla(SDLK_RETURN);
  esperaHistorico("tt7770002");
  snprintf(nome, sizeof nome, "%s-fx-de-modal.bmp", saida);
  captura(nome, w);
  tecla(SDLK_ESCAPE);
  idiomaDeTeste(4);
  agendaui_iniciar();
  tecla(SDLK_DOWN); tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-fx-ru-foco.bmp", saida);
  captura(nome, w);
  tecla(SDLK_UP); tecla(SDLK_UP);
  snprintf(nome, sizeof nome, "%s-fx-ru-foco1.bmp", saida);
  captura(nome, w);
  tecla(SDLK_RETURN);
  esperaHistorico("tt7770001");
  snprintf(nome, sizeof nome, "%s-fx-ru-modal.bmp", saida);
  captura(nome, w);
  tecla(SDLK_DOWN); tecla(SDLK_DOWN); tecla(SDLK_RETURN);
  SDL_Delay(420);
  snprintf(nome, sizeof nome, "%s-aquece.bmp", saida);
  captura(nome, w);
  snprintf(nome, sizeof nome, "%s-fx-ru-manchetes.bmp", saida);
  captura(nome, w);
  idiomaDeTeste(0);
  agenda_rede_teste(NULL);
  noticia_rede_teste(NULL);

  tex_encerrar();
  txt_encerrar();
  gfx_encerrar();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  puts("PASS: capturas da Agenda gravadas.");
  return 0;
}
