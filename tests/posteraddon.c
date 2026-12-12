// ADDON POSTER READ AT THE ROOT OF THE ITEM (#200, mnguzd, LG G5, 1.6.4).
//
// The report: with the custom poster URL in AIOMetadata (BetterPosters,
// PostersPlus), some titles (Breaking Bad, Ted Lasso) showed the TMDB poster in the TV's language and WITHOUT the rating; the others with the service's poster, with the rating. In the official app, no.
//
// THE CAUSE (read in the AIOMetadata code, addon/lib/getCache.ts): the meta that comes out of its CACHE is rebuilt with the "basic" block first, and basic carries
// `_providerArt: { poster, background, logo }`, the provider's art (TMDB, in the configured language). The root `poster`, already replaced by the poster service's URL, comes AFTER. deMeta read "poster" with js_texto, which finds the FIRST key with that name at any level: the poster of _providerArt. A title that AIOMetadata assembled on the spot (poster before _providerArt) came out right, hence the "it is not possible to predict which ones".
//
// The test uses the reduced form of the two orders and checks that the poster, the background and the logo are the root ones; and that an item with no root poster still uses the nested one (the old behavior), instead of disappearing from the row.
//
//   bash tests/posterprov.sh   (this one runs too)
#include "tex_cache.h"
#define main detalheanime_main
#include "detalheanime.c"
#undef main

int main(void) {
  CatItem d;
  // 1) Order of the meta rebuilt from AIOMetadata's cache: _providerArt first.
  { const char *js =
      "{\"id\":\"tt0903747\",\"name\":\"Во все тяжкие\",\"type\":\"series\","
      "\"imdb_id\":\"tt0903747\",\"posterShape\":\"poster\",\"_hasPoster\":true,"
      "\"_metaProvider\":\"tmdb\","
      "\"_providerArt\":{\"poster\":\"https://image.tmdb.org/t/p/w500/ru.jpg\","
      "\"background\":\"https://image.tmdb.org/t/p/original/ru-bg.jpg\","
      "\"logo\":\"https://image.tmdb.org/t/p/original/ru-logo.png\",\"anime\":false},"
      "\"poster\":\"https://btttr.cc/K/imdb/poster-default/tt0903747.jpg?lang=ru\","
      "\"background\":\"https://cdn.exemplo/bg/tt0903747.jpg\","
      "\"logo\":\"https://cdn.exemplo/logo/tt0903747.png\"}";
    assert(deMeta(js, js + strlen(js), "series", &d));
    assert(!strcmp(d.poster, "https://btttr.cc/K/imdb/poster-default/tt0903747.jpg?lang=ru"));
    assert(!strcmp(d.backdrop, "https://cdn.exemplo/bg/tt0903747.jpg"));
    assert(!strcmp(d.logo, "https://cdn.exemplo/logo/tt0903747.png"));
    assert(!strcmp(d.imdb, "tt0903747")); }
  puts("ok  _providerArt antes do poster: vale o poster da raiz (servico de cartaz)");

  // 2) Order of the meta assembled on the spot: already came out right and stays so.
  { const char *js =
      "{\"id\":\"tt10986410\",\"name\":\"Тед Лассо\",\"type\":\"series\","
      "\"poster\":\"https://btttr.cc/K/imdb/poster-default/tt10986410.jpg\","
      "\"_providerArt\":{\"poster\":\"https://image.tmdb.org/t/p/w500/ru2.jpg\"}}";
    assert(deMeta(js, js + strlen(js), "series", &d));
    assert(!strcmp(d.poster, "https://btttr.cc/K/imdb/poster-default/tt10986410.jpg")); }
  puts("ok  poster antes do _providerArt: sem mudanca");

  // 3) No poster at the root (null): the nested one still serves, the item does not vanish.
  { const char *js =
      "{\"id\":\"tt1\",\"name\":\"X\",\"_providerArt\":{\"poster\":\"https://p/aninhado.jpg\"},"
      "\"poster\":null}";
    assert(deMeta(js, js + strlen(js), "movie", &d));
    assert(!strcmp(d.poster, "https://p/aninhado.jpg")); }
  puts("ok  sem poster na raiz: usa o aninhado, como antes");

  // 4) The detail page (/meta) goes through the same deMeta with the pointer at "meta":{...}.
  { const char *js =
      "{\"meta\":{\"id\":\"tt0903747\",\"name\":\"BB\","
      "\"_providerArt\":{\"poster\":\"https://image.tmdb.org/t/p/w500/ru.jpg\"},"
      "\"poster\":\"https://btttr.cc/K/p.jpg\"}}";
    const char *m = strstr(js, "\"meta\"");
    assert(deMeta(m, NULL, "series", &d));
    assert(!strcmp(d.poster, "https://btttr.cc/K/p.jpg")); }
  puts("ok  /meta do addon: mesma regra");

  // 5) LONG POSTERSPLUS URL (#200, second part). The person's template, filled in by AIOMetadata with the TMDB keys (32) and MDBList,
  // goes past 700 bytes; the `logo_language=ru` comes after byte 512. With the earlier poster[512] the URL was cut off silently there, and PostersPlus, with no language, drew the poster in English. The keys here are fake.
  { char url[900], js[1400];
    snprintf(url, sizeof url,
      "https://postersplus.slokker.cc/poster?tmdb_id=1396&imdb_id=tt0903747"
      "&stremio_id=tt0903747&type=series&primary_client=stremio_tv_nuvio"
      "&tmdb_key=%s&mdblist_key=%s&top_gradient=off&bottom_gradient=low"
      "&vignette_poster_color_bottom=true&vignette_color_blur=0.50"
      "&vignette_color_local=false&vignette_color_style=muted&sash_mode=notch"
      "&fallback_to_imdb=true&tmdb_rating_source=direct&score_color_mode=0"
      "&movie_weights=imdb%%3A1.00&tv_weights=imdb%%3A1.00&use_original_art=true"
      "&logo_language=ru&logo_priority=native%%2Cenglish%%2Coriginal%%2Cneutral%%2Ctext"
      "&fallback_bg_style=photoreal&meta_order=rating%%2Cyear%%2Cgenre"
      "&sash_badge_size_w=1.40&sash_badge_size_h=1.20&badge_display_mode=0",
      "00000000000000000000000000000000", "xxxxxxxxxxxxxxxxxxxxxxxx");
    assert(strlen(url) > 700);
    assert(strstr(url, "logo_language=ru") - url > 512);
    snprintf(js, sizeof js,
      "{\"id\":\"tt0903747\",\"name\":\"BB\",\"type\":\"series\","
      "\"_providerArt\":{\"poster\":\"https://image.tmdb.org/t/p/w500/ru.jpg\"},"
      "\"poster\":\"%s\"}", url);
    assert(deMeta(js, js + strlen(js), "series", &d));
    assert(!strcmp(d.poster, url));
    assert(strstr(d.poster, "&logo_language=ru&"));
    // The texture cache stores the path with the same ceiling: cutting it there would be the same defect one step further.
    assert(NV_TEX_URL_MAX >= sizeof d.poster); }
  puts("ok  URL de ~720 bytes do PostersPlus chega inteira (logo_language=ru)");

  // #433: 2047 fits; 2048/more cannot become a valid prefix.
  { char url[2201], json[2500];
    for (size_t n = 2047; n <= 2200; n += n == 2047 ? 1 : 152) {
      memset(url, 'a', n); memcpy(url, "https://posters.invalid/", 24); url[n] = 0;
      snprintf(json, sizeof json, "{\"name\":\"Matchbox\",\"poster\":\"%s\"}", url);
      assert(deMeta(json, json + strlen(json), "movie", &d));
      assert(n == 2047 ? !strcmp(d.poster, url) : !d.poster[0]);
    }
  }
  puts("ok  limite do cartaz: 2047 inteiro, 2048/2200 descartados");
  // Pictorium addon/meta picks use the same extensionless endpoint as templates.
  { const char *js =
      "{\"meta\":{\"id\":\"tt0903747\",\"name\":\"BB\","
      "\"_providerArt\":{\"poster\":\"https://image.tmdb.org/t/p/w500/default.jpg\"},"
      "\"poster\":\"https://pictorium.elfhosted.com/api/poster/series/1396?u=test-space&live=1\"}}";
    assert(deMeta(strstr(js, "\"meta\""), NULL, "series", &d));
    assert(!strcmp(d.poster,
      "https://pictorium.elfhosted.com/api/poster/series/1396?u=test-space&live=1")); }
  puts("ok  Pictorium per-title addon poster: root extensionless URL preserved");
  puts("posteraddon: tudo ok");
  return 0;
}
