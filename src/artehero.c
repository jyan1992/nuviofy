#include "artehero.h"
#include "artereserva.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// THREE RULES, in the order they are worth it.
//
// 1. metahub `background`: the size varies per title. On tt27165187, measured on 15/10, medium is
//    1280x720 and large is 3840x2160, the SAME TMDB photo at w1280/original. On Native High it goes
//    up to large; Default and Browser keep medium. small (480x270) still serves the card.
//    With an IMDb id the URL is deterministic, with no metadata query.
// 2. TMDB `w1280` -> `original`: TMDB's ladder for backdrops is w300/w780/w1280/original, with nothing
//    between 1280 and 3840. For the 1920 drawing, w1280 is upscaled 1.5x; `original` is the only path
//    to real pixels. The decode is capped at 1920 by the cache limit (tex_obter_hero), so the cost is the
//    download and the decoding, not the texture memory.
// 3. What is already there. Includes the poster, which the home draws CONTAINED on the right side instead
//    of stretched: see desenhaArteHero.

// THE TITLE ID, WITHOUT THE EPISODE ATTACHED.
//
// A "Continuar assistindo" item of a series keeps `imdb` as "tt26545992:1:1": id, season and episode in
// the same string, which is the key the app uses for progress. The metahub answers by the PURE id: with
// the whole string the URL comes out as "/tt26545992:1:1/1/1/original.jpg" and the server returns an
// empty body. MEASURED in the local log: three failed downloads before I saw it.
static const char *idLimpo(const char *imdb, char *dst, size_t tam) {
  size_t i = 0;
  if (!imdb) return "";
  while (imdb[i] && imdb[i] != ':' && i + 1 < tam) { dst[i] = imdb[i]; i++; }
  dst[i] = 0;
  return dst;
}
static int idLimpoOk(const CatItem *item, char *dst, size_t tam) {
  if (!item || strncmp(item->imdb, "tt", 2)) return 0;
  idLimpo(item->imdb, dst, tam);
  return dst[0] != 0;
}

static int (*jaFalhou)(const char *) = NULL;
void artehero_definir_falhou(int (*falhou)(const char *caminho)) {
  jaFalhou = falhou;
}
static int falhou(const char *u) { return u && jaFalhou && jaFalhou(u); }

static int (*mesmaImagem)(const char *, const char *) = NULL;
void artehero_definir_igual(int (*igual)(const char *a, const char *b)) {
  mesmaImagem = igual;
}

static int (*resolvida)(const char *, char *, size_t) = NULL;
void artehero_definir_resolvida(int (*f)(const char *url, char *saida, size_t tam)) {
  resolvida = f;
}

static int fanartLigado;
void artehero_fanart_disponivel(int sim) { fanartLigado = sim ? 1 : 0; }

static int qualidadeImg = 1;
void artehero_qualidade(int nivel) {
  if (nivel >= 0 && nivel <= 2) qualidadeImg = nivel;
}

// BACKGROUND IN `original` ONLY WHERE THE DECODE IS SCALED. On the LG the JPEG goes through jpegrapido.c
// (the TV's libjpeg, reduction in the DCT): a 3840x2160 backdrop comes out at 1920 without ever existing
// whole in memory. On the Samsung the decode is the BROWSER's (createImageBitmap) and returns the full
// 3840x2160 (33 MB in ABGR8888) inside a 256 MiB WASM heap. MEASURED in report 1450 (Tizen 6, 2 GB, 1.4.0):
// three `original` backgrounds decoded in 3 s, malloc from 21 to 68 MiB, 5.7 MiB free on the heap and
// `Aborted(OOM)` nine seconds later, the only fatal abort of 1.4.0. On Tizen, HIGH stays at w1280 for the
// background and the still; the logo (small PNG) still goes up.
static int fundoOriginal(void) {
#ifdef __EMSCRIPTEN__
  return 0;
#else
  return qualidadeImg == 2;
#endif
}

// Only the known BACKGROUND endpoint: it does not change the poster, logo, still, custom URL or the photo
// chosen. The browser keeps its decode limit.
static int metahubGrande(const char *u, char *saida, size_t tam) {
  static const char prefixo[] = "https://images.metahub.space/background/";
  const char *id, *p;
  int n;
  if (!fundoOriginal() || !u || strncmp(u, prefixo, sizeof prefixo - 1)) return 0;
  p = u + sizeof prefixo - 1;
  if (!strncmp(p, "medium/", 7)) id = p + 7;
  else if (!strncmp(p, "small/", 6)) id = p + 6;
  else return 0;
  if (strncmp(id, "tt", 2)) return 0;
  p = id + 2;
  while (*p >= '0' && *p <= '9') p++;
  if (p == id + 2 || strcmp(p, "/img")) return 0;
  n = snprintf(saida, tam, "%slarge/%s", prefixo, id);
  // Promotion is optional: the smaller photo that already worked still applies when the cache already knows
  // the big one does not exist.
  return n >= 0 && (size_t)n < tam && !falhou(saida);
}

// fixar() lives further down (the buffer ring); declared here for the card.
static const char *fixar(const char *u, const char *tmp);

const char *artehero_url_metahub_fundo(const CatItem *item) {
  char id[32], buf[256];
  if (!idLimpoOk(item, id, sizeof id)) return NULL;
  snprintf(buf, sizeof buf, "https://images.metahub.space/background/medium/%s/img", id);
  return falhou(buf) ? NULL : fixar(buf, buf);
}

static ArteHeroLocFn locFn;
void artehero_definir_loc(ArteHeroLocFn f) { locFn = f; }
int artehero_loc(const CatItem *c, char *poster, size_t np, char *titulo, size_t nt,
                 int *semLogo) {
  if (!locFn) {
    if (poster && np) poster[0] = 0;
    if (titulo && nt) titulo[0] = 0;
    if (semLogo) *semLogo = 0;
    return 0;
  }
  return locFn(c, poster, np, titulo, nt, semLogo);
}

// Casa (05/12/2026): la locandina verticale standard del titolo, per quando
// il catalogo manda un'immagine orizzontale (Top X, col numero gia' stampato).
// Casa (2026-12-15): the poster in the interface language first. metahub's is TMDB's default poster, the Spanish
// "En nombre de otro" for the Italian "In nome di altri" in the Top 10 row.
const char *artehero_url_metahub_poster(const CatItem *item) {
  char id[32], buf[256];
  if (!idLimpoOk(item, id, sizeof id)) return NULL;
  { char lp[160];
    if (artehero_loc(item, lp, sizeof lp, NULL, 0, NULL) && lp[0] && !falhou(lp))
      return fixar(lp, lp); }
  snprintf(buf, sizeof buf, "https://images.metahub.space/poster/medium/%s/img", id);
  return falhou(buf) ? NULL : fixar(buf, buf);
}

// Casa (07/12/2026): the portrait-card rule shared by home and search. `p` is the url the card would use and `aspecto` its decoded
// width/height (tex_aspecto, 0 while unknown). A wide image in a portrait card (the Top X catalog sends them with the rank printed
// on) is swapped for the title's real poster. The choice is remembered per url: if the cache drops the wide image, its aspect goes
// back to 0 and without this memory the printed number would come back.
const char *artehero_poster_vertical(const CatItem *item, const char *p, float aspecto) {
  static unsigned int larghe[256];
  unsigned int h = 2166136261u;
  const char *q;
  if (!item || !p || !p[0]) return p;
  for (q = p; *q; q++) h = (h ^ (unsigned char)*q) * 16777619u;
  if (!h) h = 1;
  if (larghe[h & 255] != h) {
    if (aspecto <= 1.0f) return p;
    larghe[h & 255] = h;
  }
  { const char *m = artehero_url_metahub_poster(item);
    return m ? m : p; }
}

const char *artehero_url_card(const CatItem *item) {
  if (!item) return NULL;
  if (item->backdrop[0]) return item->backdrop;
  // WITHOUT A BACKGROUND, THE SAME RULE AS THE HIGHLIGHT (artehero_url): the metahub builds one by IMDb id
  // before falling back to the poster. The landscape card only had the poster, and a portrait poster inside a
  // landscape card comes out as a narrow strip in the middle of the dark: "AI for you" on the C9 (29/09), while
  // the highlight of the same title showed the right wide photo.
  { char id[32], buf[256];
    if (idLimpoOk(item, id, sizeof id)) {
      snprintf(buf, sizeof buf, "https://images.metahub.space/background/medium/%s/img", id);
      if (!falhou(buf)) return fixar(buf, buf);
    } }
  if (item->poster[0]) return item->poster;
  return NULL;
}

// RING BUFFER, not a single static (issue #118, 1.4.2). The hero drawing asks for the current artwork and the
// previous one in the SAME frame (home.c, arteA/arteB), and with a `static char buf` only the second request
// rewrote the first: the Continuar assistindo hero was drawing the still of the previous title. fixar() is
// further down and is the same ring as the sources.

const char *artehero_url_episodio(const CatItem *item) {
  char buf[512];
  if (!item) return NULL;
  // ON LOW, THE STILL COMES IN w780: it is the same image, at the size the metahub serves fastest. The highlight
  // upscales, and at this level that is what was asked for.
  if (qualidadeImg == 0) {
    if (item->temporada <= 0 || item->episodio <= 0) return NULL;
    if (strncmp(item->imdb, "tt", 2)) return NULL;
    { char id[32];
      idLimpo(item->imdb, id, sizeof id);
      snprintf(buf, sizeof buf,
               "https://episodes.metahub.space/%s/%d/%d/w780.jpg",
               id, item->temporada, item->episodio); }
    return fixar(buf, buf);
  }
  if (item->temporada <= 0 || item->episodio <= 0) return NULL;
  if (strncmp(item->imdb, "tt", 2)) return NULL;
  // THE STILL SIZE FOLLOWS THE CHOSEN QUALITY, and the reason is MEASURED on the C9 with the slow-decode line:
  //
  //   metahub background   1920x1080  ->   348, 379, 348 ms
  //   still `original`     3840x2160  ->  1596, 1627, 1966 ms
  //
  // Two seconds is the artwork arriving after the person has already gone past it, and that is what the owner
  // saw ("taking much longer to load the artworks"). The metahub has no fixed size for stills: `original` is
  // whatever the source has, and for many series that is 3840.
  //
  // On DEFAULT the still comes in w1280 (1280x720, ~0.9 MP, on the order of 150 ms) and the drawing upscales
  // 1.5x, the same math the TMDB background used before, and for an episode still it costs less than waiting
  // two seconds for it. On HIGH the wait is accepted: that is what the level is for.
  { char id[32];
    const char *tam = fundoOriginal() ? "original" : "w1280";
    idLimpo(item->imdb, id, sizeof id);
    snprintf(buf, sizeof buf,
             "https://episodes.metahub.space/%s/%d/%d/%s.jpg",
             id, item->temporada, item->episodio, tam); }
  return fixar(buf, buf);
}

static const char *tmdbReserva(const CatItem *item, int logo) {
  char tmp[512];
  long id = item->tmdb;
  if (!strncmp(item->imdb, "tmdb:", 5)) id = atol(item->imdb + 5);
  if (id <= 0 && strncmp(item->imdb, "tt", 2)) return NULL;
  snprintf(tmp, sizeof tmp, "%s%s/%s/%s", ARTE_VIRTUAL_PREFIXO,
           logo ? "tmdblogo" : "tmdb", qualidadeImg == 2 ? "original" :
           qualidadeImg == 0 ? (logo ? "w500" : "w780") : "w1280", item->imdb);
  if (id > 0) {
    size_t len = strlen(tmp);
    snprintf(tmp + len, sizeof tmp - len, "/%c%ld", !strcmp(item->tipo, "series") ? 't' : 'm', id);
  }
  return falhou(tmp) ? NULL : fixar(tmp, tmp);
}

const char *artehero_url(const CatItem *item) {
  char buf[512];   // sai pelo anel (fixar): ver artehero_url_episodio
  const char *b;
  if (!item) return NULL;
  // THE MANUAL CHOICE WINS (#142): the player, the pause background and the detail all go through here.
  if ((b = artehero_url_escolhida(item)) != NULL) return b;
  b = item->backdrop;
  // Search seeds may repeat the poster as a backdrop. Resolve by TMDB ID.
  if (!strncmp(item->imdb, "tmdb:", 5) &&
      (!b[0] || !strcmp(b, item->poster) || falhou(b))) {
    if (item->backdropTmdb[0] && !falhou(item->backdropTmdb)) return item->backdropTmdb;
    const char *u = tmdbReserva(item, 0);
    if (u) return u;
  }
  // THE SAME IMAGE AS THE CARD, ALWAYS (19/09, owner's request): "clicking the card and things just land in
  // place, not a page change". Until now the hero and the detail asked for the METAHUB background for every
  // title with an IMDb id: another photo, another download, and when the metahub did not have the title (404)
  // the detail opened WITHOUT art while the card showed one. Now the hero and the detail are the file the card
  // already downloaded, decoded whole (the promotion in tex_cache): zero new downloads, zero photo swaps. TMDB's
  // w1280 upscales 1.5x on fullscreen; the Metahub can also be 1280. On HIGH the Metahub goes up to large and
  // TMDB to `original`, which with the scaled decode (jpegrapido.c) comes out at 1920 without costing the full 3840.
  if (b[0]) {
    if (fundoOriginal()) {
      if (metahubGrande(b, buf, sizeof buf)) return fixar(buf, buf);
      const char *p = strstr(b, "/t/p/w1280/");
      if (!p) p = strstr(b, "/t/p/w780/");
      if (p) {
        size_t pre = (size_t)(p - b);
        const char *resto = strchr(p + 5, '/');   // after the size
        if (pre < sizeof buf && resto && resto[1]) {
          snprintf(buf, sizeof buf, "%.*s/t/p/original/%s", (int)pre, b, resto + 1);
          return fixar(buf, buf);
        }
      }
      { const char *p2 = strstr(b, "/medium/");
        if (p2 && strstr(b, "media.trakt.tv")) {
          size_t pre = (size_t)(p2 - b);
          if (pre < sizeof buf) {
            snprintf(buf, sizeof buf, "%.*s/full/%s", (int)pre, b, p2 + strlen("/medium/"));
            return fixar(buf, buf);
          }
        } }
    }
    return b;
  }
  // NO BACKGROUND AT ALL: the metahub builds one by IMDb id, a real background instead of the stretched poster.
  // If it has already failed, the poster.
  if (!strncmp(item->imdb, "tt", 2)) {
    char id[32];
    idLimpo(item->imdb, id, sizeof id);
    snprintf(buf, sizeof buf,
             "https://images.metahub.space/background/medium/%s/img", id);
    { char grande[sizeof buf];
      if (metahubGrande(buf, grande, sizeof grande)) return fixar(grande, grande); }
    if (!falhou(buf)) return fixar(buf, buf);
  }
  if (item->poster[0]) return item->poster;
  return NULL;
}

// WHY THE "BACKGROUND DO HERO" SETTING DID NOTHING (22/09, owner: "the setting for selecting the source of the
// artworks is not working").
//
// The previous version only returned TMDB/Trakt when the item ALREADY carried the URL of that source
// (backdropTmdb/backdropTrakt), and NULL otherwise, and the caller (home.c, arte_hero_do_item) fell back to
// artehero_url(), the automatic artwork. An item from Cinemeta arrives with `background` = metahub/<tt> (curl on
// the top of movies on 22/09: the first three, all three like this) and nothing else:
//   1 Catalog   = backdropCatalogo = backdrop = metahub/<tt>
//   2 Metahub   = metahub/<tt>, built by the id: the SAME file
//   3 TMDB      = NULL -> automatic -> metahub/<tt>
//   4 Trakt     = NULL -> automatic -> metahub/<tt>
// Five choices, one image. backdropTmdb is only born when the title is OPENED (fotosDoElenco, descoberta.c) or
// comes from a TMDB catalog; backdropTrakt only on an item coming from a Trakt list. And the card never read the
// setting.
//
// Now TMDB and Trakt without a URL on the item become a VIRTUAL URL by IMDb id (artereserva.h), resolved on the
// network thread of tex_cache: one query per title, cached on disk under the virtual one.
// The YEAR of the title, from the "2022 · 3 temporadas" line of the catalog. 0 = none.
static int anoDoItem(const CatItem *item) {
  const char *p = item->meta;
  for (; p && p[0]; p++)
    if (p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9' &&
        p[2] >= '0' && p[2] <= '9' && p[3] >= '0' && p[3] <= '9' &&
        !(p[4] >= '0' && p[4] <= '9')) {
      int a = atoi(p);
      if (a > 1880 && a < 2100) return a;
    }
  return 0;
}

static int ehSerie(const CatItem *item) { return !strcmp(item->tipo, "series"); }

// The title in a segment of the virtual URL: the same code as af_codificar (artefontes.c, which the resolver uses
// to decode), repeated here so this module stays dependency-free: several tests compile it on its own.
static void codificar(const char *s, char *dst, size_t n) {
  static const char hex[] = "0123456789ABCDEF";
  size_t k = 0;
  for (; s && *s && k + 4 < n; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
        c == '-' || c == '_' || c == '.' || c == '~') dst[k++] = (char)c;
    else { dst[k++] = '%'; dst[k++] = hex[c >> 4]; dst[k++] = hex[c & 15]; }
  }
  if (n) dst[k] = 0;
}

// ANIME: an anime addon id (kitsu:, mal:, anilist:) or, for a tt, the Animation/Anime genre AND Japan as country.
// The genre alone would catch Pixar and Disney, and each would cost two searches (Kitsu and AniList) for nothing.
int artehero_eh_anime(const CatItem *item) {
  if (!strncmp(item->imdb, "kitsu:", 6) || !strncmp(item->imdb, "mal:", 4) ||
      !strncmp(item->imdb, "anilist:", 8)) return 1;
  if (strncmp(item->imdb, "tt", 2)) return 0;
  if (!strstr(item->genero, "Anima") && !strstr(item->genero, "Anime")) return 0;
  return strstr(item->pais, "Jap") != NULL;
}

// TMDB size per device and quality (23/09/2026). MEASURED on the C9 with a fresh connection, backdrop of The
// Shawshank Redemption: w780 63 KB 0.84-1.05 s, w1280 208 KB 1.14-1.19 s, original (1920 for this title) 446 KB
// 1.23-1.34 s; with the connection reused 0.26 / 0.32 / 0.37 s. The network barely separates the three: what separates
// them is the decode (the original of several titles is 3840, ~1.6 s on the C9). Low = w780, Default = w1280, High on
// the LG = original; Samsung never original (fundoOriginal).
static const char *tamTmdb(int grande) {
  if (qualidadeImg == 0) return "w780";
  return grande && fundoOriginal() ? "original" : "w1280";
}

// "/m278" or "/t1399" when the item already knows the TMDB id (moviedb_id from Cinemeta): the resolver skips the /find.
// "" when it does not know.
static const char *sufixoTmdb(const CatItem *item, char *buf, size_t n) {
  buf[0] = 0;
  if (item->tmdb > 0 && item->tipo[0])
    snprintf(buf, n, "/%c%ld", ehSerie(item) ? 't' : 'm', item->tmdb);
  return buf;
}

static const char *urlDaFonte(const CatItem *item, int fonte, int grande,
                              char *saida, size_t tam) {
  const char *b = NULL;
  char id[32], suf[24];
  int temTt;
  if (!item) return NULL;
  temTt = !strncmp(item->imdb, "tt", 2);
  if (temTt) idLimpo(item->imdb, id, sizeof id);
  switch (fonte) {
    case ARTEHERO_TMDB_OUTRO:
      if (!temTt) return NULL;
      snprintf(saida, tam, "%s" "tmdbalt/%s/%s%s", ARTE_VIRTUAL_PREFIXO,
               tamTmdb(grande), id, sufixoTmdb(item, suf, sizeof suf));
      return saida;
    case ARTEHERO_APPLE: {
      // One size for card and highlight (the same file): 1920 on the LG, 1280 on the Samsung and on Low.
      char enc[200];
      int ano = anoDoItem(item);
#ifdef __EMSCRIPTEN__
      const char *t = "1280";
#else
      const char *t = qualidadeImg == 0 ? "1280" : "1920";
#endif
      if (!temTt || !ano || !item->titulo[0]) return NULL;
      codificar(item->titulo, enc, sizeof enc);
      // v2 separates the old artwork on disk, which could come from the opposite type.
      snprintf(saida, tam, "%s" "apple/%s/v2/%s/%c/%d/%s", ARTE_VIRTUAL_PREFIXO,
               t, id, ehSerie(item) ? 's' : 'm', ano, enc);
      return saida;
    }
    case ARTEHERO_FANART:
      if (!fanartLigado || !temTt) return NULL;
      snprintf(saida, tam, "%s" "fanart/full/%s/%c/%ld", ARTE_VIRTUAL_PREFIXO,
               id, ehSerie(item) ? 's' : 'm', item->tmdb > 0 ? item->tmdb : 0L);
      return saida;
    case ARTEHERO_ANIME: {
      char enc[200], aid[40];
      if (!artehero_eh_anime(item)) return NULL;
      if (temTt) snprintf(aid, sizeof aid, "%s", id);
      else {
        // "kitsu:7442" whole; a ":<episode>" after it comes out.
        const char *d = strchr(item->imdb, ':');
        const char *d2 = d ? strchr(d + 1, ':') : NULL;
        size_t n = d2 ? (size_t)(d2 - item->imdb) : strlen(item->imdb);
        if (n >= sizeof aid) return NULL;
        memcpy(aid, item->imdb, n); aid[n] = 0;
      }
      codificar(item->titulo, enc, sizeof enc);
      snprintf(saida, tam, "%s" "anime/large/%s/%c/%d/%s", ARTE_VIRTUAL_PREFIXO,
               aid, ehSerie(item) ? 's' : 'm', anoDoItem(item), enc);
      return saida;
    }
    case ARTEHERO_CATALOGO:
      b = item->backdropCatalogo[0] ? item->backdropCatalogo
        : item->backdrop[0] ? item->backdrop : NULL;
      break;
    case ARTEHERO_METAHUB:
      // The card keeps medium; only the fullscreen on Native High goes up.
      if (!temTt) return NULL;
      snprintf(saida, tam, "https://images.metahub.space/background/medium/%s/img", id);
      if (grande) {
        char maior[512];
        if (metahubGrande(saida, maior, sizeof maior)) snprintf(saida, tam, "%s", maior);
      }
      return saida;
    case ARTEHERO_TMDB:
      if (!temTt && !strncmp(item->imdb, "tmdb:", 5)) return tmdbReserva(item, 0);
      b = item->backdropTmdb[0] ? item->backdropTmdb :
          strstr(item->backdrop, "image.tmdb.org/t/p/") ? item->backdrop : NULL;
      if (!b && temTt) {
        snprintf(saida, tam, "%s" "tmdb/%s/%s%s", ARTE_VIRTUAL_PREFIXO,
                 tamTmdb(grande), id, sufixoTmdb(item, suf, sizeof suf));
        return saida;
      }
      break;
    case ARTEHERO_TRAKT:
      b = item->backdropTrakt[0] ? item->backdropTrakt :
          strstr(item->backdrop, "media.trakt.tv/") ? item->backdrop : NULL;
      if (!b && temTt) {
        snprintf(saida, tam, "%s" "trakt/%s/%s", ARTE_VIRTUAL_PREFIXO,
                 grande && fundoOriginal() ? "full" : "medium", id);
        return saida;
      }
      break;
    default: return NULL;
  }
  if (!b || !b[0]) return NULL;
  if (!grande || !fundoOriginal()) return b;
  if (metahubGrande(b, saida, tam)) return saida;
  // Fullscreen on HIGH: the same climb to the original that artehero_url does.
  { const char *p = strstr(b, "/t/p/w1280/");
    if (!p) p = strstr(b, "/t/p/w780/");
    if (p) {
      size_t pre = (size_t)(p - b);
      const char *resto = strchr(p + 5, '/');
      if (pre < tam && resto && resto[1]) {
        snprintf(saida, tam, "%.*s/t/p/original/%s", (int)pre, b, resto + 1);
        return saida;
      }
    } }
  { const char *p2 = strstr(b, "/medium/");
    if (p2 && strstr(b, "media.trakt.tv/")) {
      size_t pre = (size_t)(p2 - b);
      if (pre < tam) {
        snprintf(saida, tam, "%.*s/full/%s", (int)pre, b, p2 + strlen("/medium/"));
        return saida;
      }
    } }
  return b;
}

// The hero asks for the current artwork and the previous one in the same frame during the crossfade, and the card
// and the highlight of the same title too. A single buffer would let the last URL built overwrite the others. The
// attempts build into a LOCAL buffer and only the winner takes a slot in the ring, so each call uses ONE position,
// and 16 covers the current/previous highlight, prefetch and the cards of the frame with room to spare.
static const char *fixar(const char *u, const char *tmp) {
  static char anel[16][512];
  static int vez;
  char *b;
  if (u != tmp) return u;              // the item's own url: already stable
  b = anel[vez++ % 16];
  snprintf(b, sizeof anel[0], "%s", tmp);
  return b;
}

// --- THE MANUAL CHOICE (#142) ---------------------------------------------------
// See artehero.h. Everything here is cheap on purpose: with the table empty, the two registered functions
// return NULL on the first line, and that is the case for almost everyone's home.
static const char *(*escFundo)(const char *) = NULL;
static const char *(*escLogo)(const char *) = NULL;
static int escSuspensa;

void artehero_definir_escolha(const char *(*fundo)(const char *id),
                              const char *(*logo)(const char *id)) {
  escFundo = fundo;
  escLogo = logo;
}
void artehero_escolha_suspender(int sim) { escSuspensa = sim ? 1 : 0; }

void artehero_id_escolha(const CatItem *item, char *dst, size_t n) {
  if (!n) return;
  dst[0] = 0;
  if (!item) return;
  if (item->imdb[0]) snprintf(dst, n, "%s", item->imdb);
  else if (item->tmdb > 0)
    snprintf(dst, n, "tmdb:%c%ld", ehSerie(item) ? 't' : 'm', item->tmdb);
}

const char *artehero_url_escolhida(const CatItem *item) {
  char id[64];
  const char *u;
  if (!item || !escFundo || escSuspensa) return NULL;
  artehero_id_escolha(item, id, sizeof id);
  if (!id[0] || !(u = escFundo(id)) || !u[0]) return NULL;
  u = artehero_url_escolha_grande(u);
  return falhou(u) ? NULL : u;
}

// STORED AT THE CARD SIZE (TMDB w1280), REQUESTED AT THE FULLSCREEN ONE: the same ladder as tamTmdb: w780 on
// low, original on the LG's high. Without this, a choice made on the Samsung would ask for original on the LG
// and vice versa. The choice screen asks for the preview here too: the texture it loads is the same one the
// highlight will request after OK.
const char *artehero_url_escolha_grande(const char *u) {
  static const char apple[] = ARTE_VIRTUAL_PREFIXO "apple/";
  char buf[512];
  const char *p;
  if (!u || !u[0]) return u;
  // Old Apple choice: invalidates the disk key without changing the persistence.
  if (!strncmp(u, apple, sizeof apple - 1) &&
      (p = strchr(u + sizeof apple - 1, '/')) != NULL && !strncmp(p, "/tt", 3)) {
    if (snprintf(buf, sizeof buf, "%.*s/v2%s", (int)(p - u), u, p) < (int)sizeof buf)
      return fixar(buf, buf);
  }
  if (metahubGrande(u, buf, sizeof buf)) return fixar(buf, buf);
  if ((p = strstr(u, "/t/p/")) != NULL) {
    const char *nome = strchr(p + 5, '/');
    size_t pre = (size_t)(p - u);
    if (nome && nome[1] && pre < 300) {
      snprintf(buf, sizeof buf, "%.*s/t/p/%s%s", (int)pre, u, tamTmdb(1), nome);
      return fixar(buf, buf);
    }
  }
  return u;
}

const char *artehero_logo_escolhido(const CatItem *item) {
  char id[64];
  const char *u;
  if (!item || !escLogo || escSuspensa) return NULL;
  artehero_id_escolha(item, id, sizeof id);
  if (!id[0] || !(u = escLogo(id)) || !u[0]) return NULL;
  u = artehero_url_logo(u);
  return u && !falhou(u) ? u : NULL;
}

const char *artehero_url_fonte(const CatItem *item, int fonte) {
  char tmp[512];
  if (!item) return NULL;
  if (fonte <= ARTEHERO_AUTO) return artehero_url(item);
  return fixar(urlDaFonte(item, fonte, 1, tmp, sizeof tmp), tmp);
}

// THE SAME PHOTO at different sizes counts as equal: TMDB w1280 and original of the same file, Trakt medium and
// full, metahub by id. Without this, the "different" mode would accept the card's own original as "other art".
static void chaveFoto(const char *u, char *k, size_t n) {
  const char *p;
  if (!u) { k[0] = 0; return; }
  if ((p = strstr(u, "/t/p/")) != NULL && (p = strchr(p + 5, '/')) != NULL) {
    snprintf(k, n, "tmdb%s", p); return;
  }
  if (strstr(u, "media.trakt.tv/") &&
      ((p = strstr(u, "/medium/")) != NULL || (p = strstr(u, "/full/")) != NULL)) {
    snprintf(k, n, "trakt%s", strchr(p + 1, '/')); return;
  }
  if ((p = strstr(u, "images.metahub.space/background/")) != NULL &&
      (p = strchr(p + 32, '/')) != NULL) {
    snprintf(k, n, "metahub%s", p); return;
  }
  if (!strncmp(u, ARTE_VIRTUAL_PREFIXO, strlen(ARTE_VIRTUAL_PREFIXO))) {
    const char *f = u + strlen(ARTE_VIRTUAL_PREFIXO), *t = strchr(f, '/');
    if (t && (p = strchr(t + 1, '/')) != NULL) {
      snprintf(k, n, "v%.*s%s", (int)(t - f), f, p); return;
    }
  }
  snprintf(k, n, "%s", u);
}
static int mesmaFoto(const char *a, const char *b) {
  char ka[512], kb[512];
  if (!a || !b) return 0;
  chaveFoto(a, ka, sizeof ka);
  chaveFoto(b, kb, sizeof kb);
  if (!strcmp(ka, kb)) return 1;
  // A virtual that is already resolved compares by the REAL url: the other TMDB backdrop that landed on the same
  // backdrop as the card (at another size) is the same photo.
  if (resolvida) {
    char ra[600], rb[600];
    const char *xa = resolvida(a, ra, sizeof ra) ? ra : a;
    const char *xb = resolvida(b, rb, sizeof rb) ? rb : b;
    if (xa != a || xb != b) {
      chaveFoto(xa, ka, sizeof ka);
      chaveFoto(xb, kb, sizeof kb);
      if (!strcmp(ka, kb)) return 1;
    }
  }
  // Different paths, same file: Cinemeta's catalog x metahub by id (1763947 bytes in both, in report 1669), or a
  // virtual that resolved to the card's url. It is only known after the download.
  return mesmaImagem && mesmaImagem(a, b);
}

int artehero_mesma_foto(const char *a, const char *b) { return mesmaFoto(a, b); }

// "ADDON HIGHLIGHT BACKGROUND" (local setting, off by default). When on, the `background` the addon sent in the
// catalog beats the chosen source and the "other art": only the manual choice (#142) comes before it. It counts as
// the addon's background: an item with an origin (it came from an addon catalog) and a backdropCatalogo that is not
// the poster itself (deMeta copies the poster when the addon does not send a background). Otherwise, or if it has
// already failed, NULL and the usual policy applies.
static int fundoAddon;
void artehero_fundo_addon(int sim) { fundoAddon = sim ? 1 : 0; }
static const char *urlAddon(const CatItem *item, int grande, char *tmp, size_t tam) {
  const char *u;
  if (!fundoAddon || !item || !item->origem[0] || !item->backdropCatalogo[0] ||
      !strcmp(item->backdropCatalogo, item->poster)) return NULL;
  u = urlDaFonte(item, ARTEHERO_CATALOGO, grande, tmp, tam);
  return (u && !falhou(u)) ? u : NULL;
}

const char *artehero_url_card_fonte(const CatItem *item, int fonte, int diferente) {
  char tmp[512];
  const char *u;
  if (!item) return NULL;
  if ((u = urlAddon(item, 0, tmp, sizeof tmp)) != NULL) return fixar(u, tmp);
  // Different ON: the card keeps the catalog art, always; the chosen source goes only to the highlight and the
  // detail (rule in the .h).
  if (diferente || fonte <= ARTEHERO_AUTO) return artehero_url_card(item);
  u = urlDaFonte(item, fonte, 0, tmp, sizeof tmp);
  if (u && !falhou(u)) return fixar(u, tmp);
  return artehero_url_card(item);
}

const char *artehero_url_destaque(const CatItem *item, int fonte, int diferente) {
  // Search order for "other art" when the chosen one does not fit: TMDB and Trakt first, because they are usually a
  // DIFFERENT photo from metahub/Cinemeta (Trakt's fanart comes from fanart.tv); metahub and the catalog last.
  // (23/09) Apple and TMDB's OTHER come first: they are the only ones that do not come from the same TMDB backdrop
  // stack that metahub uses (see ARTEHERO_TMDB_OUTRO in the .h). Apple is also the fastest measured on the C9
  // (search 0.4-0.5 s + image 0.25-0.29 s, against 0.7 + 1.2 s for TMDB with a new connection).
  // (23/09) Trakt LEFT the automatic search: its fanart says nothing about language or whether it has lettering, and
  // on the C9 a poster with a title on top came in (The Runner in Polish, Batman Knightfall with the giant name behind
  // our logo). It still applies when the owner picks Trakt by hand (`fonte` above).
  static const int ORDEM[] = { ARTEHERO_APPLE, ARTEHERO_TMDB_OUTRO,
                               ARTEHERO_FANART, ARTEHERO_ANIME,
                               ARTEHERO_TMDB,
                               ARTEHERO_METAHUB, ARTEHERO_CATALOGO };
  char tmp[512];
  const char *card, *u;
  int i;
  if (!item) return NULL;
  // A escolha a mao vence a fonte dos Ajustes e o "outra arte" (#142).
  if ((u = artehero_url_escolhida(item)) != NULL) return u;
  if ((u = urlAddon(item, 1, tmp, sizeof tmp)) != NULL) return fixar(u, tmp);
  if (!diferente) {
    // DEFAULT: the same image as the card (19/09), now with the chosen source applying to both. Without the source,
    // the automatic art.
    if (fonte <= ARTEHERO_AUTO) return artehero_url(item);
    u = urlDaFonte(item, fonte, 1, tmp, sizeof tmp);
    if (u && !falhou(u)) return fixar(u, tmp);
    return artehero_url(item);
  }
  card = artehero_url_card(item);
  // With other art, TMDB is the OTHER TMDB backdrop, not the default one.
  if (fonte == ARTEHERO_TMDB) fonte = ARTEHERO_TMDB_OUTRO;
  if (fonte > ARTEHERO_AUTO) {
    u = urlDaFonte(item, fonte, 1, tmp, sizeof tmp);
    if (u && !falhou(u) && !mesmaFoto(u, card)) return fixar(u, tmp);
  }
  for (i = 0; i < (int)(sizeof ORDEM / sizeof *ORDEM); i++) {
    if (ORDEM[i] == fonte) continue;
    u = urlDaFonte(item, ORDEM[i], 1, tmp, sizeof tmp);
    if (u && !falhou(u) && !mesmaFoto(u, card)) return fixar(u, tmp);
  }
  // None other exists (no IMDb id, everything failed): the card's, which is better than an empty screen.
  return artehero_url(item);
}

// THE TITLE LOGO. The same problem as the background, on a different ladder.
//
// Cinemeta returns the TMDB logo at `/t/p/original/`, and the largest drawing for it is 1000 px wide
// (NV_DETW_LOGO_MAXW). MEASURED on 17/09 with curl on the logo of a real title (xSj9QrjsR8fZnSuEt6e7QZvrqSy.png):
// `original` is 4127x2000 and 11.9 MB, `w1280` is 1279x620 and 828 KB, `w780` is 780x378 and 321 KB, `w500` is
// 499x242 and 144 KB. That is ten times fewer pixels to decode, arriving at the same drawing: in the C9 log that
// `original` took 1303, 1464 and 1480 ms, three times, to come out at 480, 512 and 640 px wide.
//
// The documented TMDB ladder for logos stops at w500, but the CDN answers w780 and w1280 (checked above, both with
// 200 and PNG at the requested size): the resizer is the same for every type.
//
// On high the interface is drawn at 2x, so the logo can occupy 2000 px and only `original` has the pixels for that.
//
// WHY A RING OF BUFFERS and not a single static, like the rest of this file: the full-screen background is ONE per
// frame, but the logo is not. The home draws the highlight's, the collection's and the focused card's in the SAME
// frame, and each calls tex_obter, tex_aspecto and tex_marca_escura with the string. If they all shared one buffer,
// the second drawing would overwrite the url the first is still using, and the textures would come out swapped.
// Four covers the simultaneous drawings that exist today, with room to spare.
#define LOGO_ANEL 4
const char *artehero_url_logo(const char *logo) {
  return artehero_url_logo_larg(logo, 0.0f);
}

// SIZE BY DRAWING. TMDB serves the same logo at w300, w500, w780, w1280 and original; a row card draws the logo at
// ~300 px and the detail at up to 1000. MEASURED on the C9 on 19/09: logos of 1280x1152 and 1280x1307 (PNG, w1280)
// took 300 to 460 ms to become 480 to 640 px of texture: the decode of a whole backdrop for a card logo. `larg` 0 =
// unknown: the quality ceiling stays, as before. Low quality steps down one level; high always asks for the original.
const char *artehero_url_logo_larg(const char *logo, float larg) {
  static char anel[LOGO_ANEL][512];
  static int vez;
  char *buf;
  const char *p, *nome;
  const char *tam;
  // ONE SIZE, FOR EVERYWHERE (owner, 20/09/2026: "the title art takes too long to load and we already have the art
  // on the card, can't we use a high one for everything?"). Before, the w300/w500/w780/w1280 ladder followed the
  // requested width: the open card asked for w500, the highlight and the detail for w1280. That was three DIFFERENT
  // files of the same logo, and opening the title downloaded the w1280 from scratch even with the w500 already on
  // screen. Now the URL is the same everywhere: the first to show it downloads it once, and the others reuse the file
  // (the decode scales up locally, with no network). The card pays for a bigger PNG (~150 KB against ~60), once per title.
  (void)larg;
  if (qualidadeImg == 2) tam = "original";
  else tam = qualidadeImg == 0 ? "w500" : "w1280";
  if (!logo || !logo[0]) return logo;
  // SVG DOES NOT DECODE. An item with an .svg logo may already be saved in the catalog cache (entered before the
  // discovery filter). Returning the url would make the drawing ask for a texture that dies with "response is not an
  // image" and stays FAILED forever, and meanwhile the logo box stayed empty instead of falling back to the written
  // name, because for whoever draws, "svg" and "loading" are indistinguishable. NULL returns the usual fallback.
  { size_t n = strlen(logo);
    if (n > 4 && !strcmp(logo + n - 4, ".svg")) return NULL; }
  p = strstr(logo, "/t/p/");
  if (!p) return logo;                       // metahub, arquivo local, etc.
  nome = strchr(p + 5, '/');                 // pula o tamanho que veio
  if (!nome || !nome[1]) return logo;
  buf = anel[vez];
  vez = (vez + 1) % LOGO_ANEL;
  { size_t pre = (size_t)(p - logo);
    if (pre >= sizeof anel[0]) return logo;
    snprintf(buf, sizeof anel[0], "%.*s/t/p/%s%s", (int)pre, logo, tam, nome); }
  return buf;
}

typedef struct {
  char imdb[sizeof(((CatItem *)0)->imdb)];
  char tipo[sizeof(((CatItem *)0)->tipo)];
  char url[512];
  int ativo;
} LogoSessao;

static LogoSessao logoSessao;

static int logo_sessao_mesma(const CatItem *item) {
  return item && item->imdb[0] && logoSessao.ativo &&
         !strcmp(logoSessao.imdb, item->imdb) &&
         !strcmp(logoSessao.tipo, item->tipo);
}

static void logo_sessao_guardar(const char *url) {
  if (url && url[0]) snprintf(logoSessao.url, sizeof logoSessao.url, "%s", url);
}

void artehero_logo_sessao_iniciar(const CatItem *item) {
  const char *url;
  if (!item || !item->imdb[0]) {
    memset(&logoSessao, 0, sizeof logoSessao);
    return;
  }
  if (logo_sessao_mesma(item)) {
    // Only a definitive failure releases the selection. While it is pending, the screen keeps pointing to the art that
    // was already chosen.
    if (logoSessao.url[0] && falhou(logoSessao.url)) logoSessao.url[0] = 0;
  } else {
    memset(&logoSessao, 0, sizeof logoSessao);
    logoSessao.ativo = 1;
    snprintf(logoSessao.imdb, sizeof logoSessao.imdb, "%s", item->imdb);
    snprintf(logoSessao.tipo, sizeof logoSessao.tipo, "%s", item->tipo);
  }
  if (!logoSessao.url[0] && item->logo[0]) {
    url = artehero_url_logo(item->logo);
    if (url && !falhou(url)) logo_sessao_guardar(url);
  }
}

static const char *logoAutomatico(const CatItem *item) {
  if (!item) return NULL;
  const char *url = artehero_url_logo(item->logo);
  if (url && url[0] && !falhou(url)) return url;
  return tmdbReserva(item, 1);
}

const char *artehero_logo_sessao(const CatItem *item) {
  const char *url;
  if ((url = artehero_logo_escolhido(item)) != NULL) return url;
  if (!item) return NULL;
  if (logo_sessao_mesma(item)) {
    if (logoSessao.url[0] && !falhou(logoSessao.url)) return logoSessao.url;
    logoSessao.url[0] = 0;
    url = logoAutomatico(item);
    if (url) logo_sessao_guardar(url);
    return url;
  }
  // A Home without an open session only normalizes the current item; it does not turn it into a snapshot, so a
  // neighboring card never steals the identity.
  return logoAutomatico(item);
}

const char *artehero_logo_sessao_observar(const CatItem *item) {
  { const char *e = artehero_logo_escolhido(item); if (e) return e; }
  if (!item || !item->imdb[0])
    return item && item->logo[0] ? artehero_url_logo(item->logo) : NULL;
  if (!logo_sessao_mesma(item)) {
    memset(&logoSessao, 0, sizeof logoSessao);
    logoSessao.ativo = 1;
    snprintf(logoSessao.imdb, sizeof logoSessao.imdb, "%s", item->imdb);
    snprintf(logoSessao.tipo, sizeof logoSessao.tipo, "%s", item->tipo);
  }
  if (logoSessao.url[0] && !falhou(logoSessao.url)) return logoSessao.url;
  logoSessao.url[0] = 0;
  const char *url = logoAutomatico(item);
  if (url) logo_sessao_guardar(url);
  return url;
}

const char *artehero_logo_sessao_larg(const CatItem *item, float larg) {
  { const char *e = artehero_logo_escolhido(item); if (e) return e; }
  if (logo_sessao_mesma(item)) return artehero_logo_sessao(item);
  (void)larg;
  return logoAutomatico(item);
}
