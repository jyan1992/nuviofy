// Account collections in the web shape -> ColFolder, and the row key by id.
#include "../src/colecoes.h"
#include "nvtmp.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
const char *addons_base_por_id(const char *id) { return id && !strcmp(id, "org.x") ? "https://resolvido" : ""; }
int main(void) {
  const char *web =
    "[{\"collections_json\":{\"collections\":[{\"id\":\"c1\",\"title\":\"Streaming\",\"backdropImageUrl\":\"https://img/bg.jpg\","
    "\"folders\":[{\"id\":\"f1\",\"title\":\"Netflix\",\"coverImageUrl\":\"https://img/nf.jpg\",\"titleLogoUrl\":\"https://img/nf.png\",\"hideTitle\":true,"
    "\"sources\":[{\"provider\":\"addon\",\"addonId\":\"x\",\"addonBaseUrl\":\"https://addon/abc/manifest.json\",\"type\":\"movie\",\"catalogId\":\"nf_movies\",\"title\":\"Movies\",\"genre\":\"None\"},"
    "{\"provider\":\"tmdb\",\"tmdbSourceType\":\"DISCOVER\"},"
    "{\"addonBaseUrl\":\"https://addon/abc\",\"type\":\"series\",\"catalogId\":\"nf_series\",\"catalogName\":\"Series\"}]},"
    "{\"id\":\"f2\",\"title\":\"Vazia\",\"sources\":[]}]}]}}]";
  assert(col_definir_json(web) == 1);
  const ColFolder *f = col_folder(0);
  assert(f && !strcmp(f->group, "Streaming") && !strcmp(f->groupId, "c1") && !strcmp(f->id, "f1"));
  assert(!strcmp(f->cover, "https://img/nf.jpg") && f->hideTitle == 1);
  // BANNER in the web order: heroBackdropUrl > coverImageUrl > backdropImageUrl of the collection. The
  // folder did not bring heroBackdropUrl, so the hero stays empty and the collection's backdrop is only
  // the last resort.
  assert(!f->hero[0] && !strcmp(f->groupBackdrop, "https://img/bg.jpg"));
  assert(!strcmp(col_banner(f), "https://img/nf.jpg") && !strcmp(col_capa(f), "https://img/nf.jpg"));
  assert(f->nSources == 3);
  assert(!strcmp(f->sources[0].base, "https://addon/abc") && !strcmp(f->sources[0].catId, "nf_movies") && !f->sources[0].genre[0]);
  // The tmdb source GETS IN (issue #44): before, it was discarded and a folder made only of tmdb/trakt
  // sources disappeared whole: the collection "installed on the site" that never showed up on the TV.
  assert(!strcmp(f->sources[1].prov, "tmdb") && !strcmp(f->sources[1].tmdbTipo, "DISCOVER"));
  assert(!strcmp(f->sources[2].title, "Series") && !strcmp(f->sources[2].type, "series"));
  // The folder's art chain, in the web order, up to the last field.
  assert(col_definir_json("{\"collections\":[{\"id\":\"cc\",\"title\":\"C\",\"backdropImageUrl\":\"https://img/grupo.jpg\",\"folders\":["
    "{\"id\":\"a\",\"title\":\"So grupo\",\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]},"
    "{\"id\":\"b\",\"title\":\"Com hero\",\"heroBackdropUrl\":\"https://img/h.jpg\",\"coverImageUrl\":\"https://img/c.jpg\","
      "\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]},"
    "{\"id\":\"n\",\"title\":\"Nada\",\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]},"
    "{\"id\":\"cd\",\"title\":\"D\",\"folders\":[{\"id\":\"z\",\"title\":\"Zero\","
      "\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]}]}") == 4);
  assert(!strcmp(col_capa(col_folder(0)), "https://img/grupo.jpg") && !strcmp(col_banner(col_folder(0)), "https://img/grupo.jpg"));
  assert(!strcmp(col_banner(col_folder(1)), "https://img/h.jpg") && !strcmp(col_capa(col_folder(1)), "https://img/c.jpg"));
  assert(!col_banner(col_folder(3))[0] && !col_capa(col_folder(3))[0]);   // no field at all: nothing invented
  puts("ok  banner: heroBackdropUrl > coverImageUrl > backdropImageUrl da colecao; capa: cover > backdrop; vazio fica vazio");
  assert(col_definir_json(web) == 1);
  puts("ok  shape do web: linha da RPC, manifest.json cortado, fonte tmdb entra, genre None vazio");

  char chave[192];
  col_chave_grupo("Streaming", chave, sizeof chave); assert(!strcmp(chave, "collection_c1"));
  col_chave_grupo("Outro", chave, sizeof chave);     assert(!strcmp(chave, "collection_Outro"));
  puts("ok  chave por id da colecao, nome quando nao ha id");

  // Trakt source from the site editor: public list by id, with sorting.
  assert(col_definir_json("{\"collections\":[{\"id\":\"ct\",\"title\":\"T\",\"folders\":[{\"id\":\"g\",\"title\":\"G\",\"sources\":["
    "{\"provider\":\"trakt\",\"traktListId\":1234,\"mediaType\":\"MOVIE\",\"sortBy\":\"rank\",\"sortHow\":\"asc\",\"title\":\"Top filmes\"},"
    "{\"provider\":\"tmdb\",\"tmdbSourceType\":\"PERSON\",\"tmdbId\":6384,\"mediaType\":\"MOVIE\",\"filters\":{\"withGenres\":\"28\"}},"
    "{\"provider\":\"desconhecido\",\"catalogId\":\"x\"}]}]}]}") == 1);
  f = col_folder(0);
  assert(f->nSources == 2);   // provedor desconhecido continua fora
  assert(!strcmp(f->sources[0].prov, "trakt") && f->sources[0].traktLista == 1234
         && !strcmp(f->sources[0].ordenar, "rank") && !strcmp(f->sources[0].ordem, "asc"));
  assert(!strcmp(f->sources[1].prov, "tmdb") && !strcmp(f->sources[1].tmdbTipo, "PERSON")
         && f->sources[1].tmdbId == 6384 && strstr(f->sources[1].filtros, "withGenres"));
  puts("ok  fontes trakt e tmdb entram com id, ordenacao e filtros");

  // string escapada, como parseRemoteCollectionsPayload aceita
  const char *esc = "{\"collections_json\":\"{\\\"collections\\\":[{\\\"id\\\":\\\"c9\\\",\\\"title\\\":\\\"T\\\",\\\"folders\\\":[{\\\"id\\\":\\\"g\\\",\\\"title\\\":\\\"G\\\",\\\"sources\\\":[{\\\"addonBaseUrl\\\":\\\"https://a\\\",\\\"type\\\":\\\"movie\\\",\\\"catalogId\\\":\\\"k\\\"}]}]}]}\"}";
  assert(col_definir_json(esc) == 1 && !strcmp(col_folder(0)->groupId, "c9"));
  puts("ok  collections_json como string escapada");

  // Only an explicit complete empty snapshot deletes old account collections.
  unsigned rev = col_revisao();
  const char *invalidas[] = {
    "{\"collections\":[] garbage}",
    "{\"collections\":[],\"broken\":}",
    "{\"collections\":[],\"broken\":[}",
    "{\"collections\":[],}",
    "{\"collections\":[],\"broken\":01}",
    "{\"collections\":[],\"broken\":1e+}",
    "{\"collections\":[],\"broken\":\"\\q\"}",
    "{\"collections\":[],\"broken\":\"\\u123\"}",
    "{\"collections\":[],\"broken\":truex}",
    "{\"collections_json\":\"{\\\"collections\\\":[],\\\"broken\\\":}\"}",
    "{\"collections_json\":\"{\\\"collections\\\":[]}\\u0000garbage\"}",
    "{\"collections_json\":\"{\\\"collections\\\":[],\\\"x\\\":\\\"\\n\\\"}\"}",
    "{\"collections_json\":\"{\\\"collections\\\":[],\\\"x\\\":\\\"\\u000A\\\"}\"}",
    "{\"collections_json\":\"{\\\"collections\\\":[],\\\"x\\\":\\\"\\u000D\\\"}\"}",
    "{\"collections_json\":\"{\\\"collections\\\":[],\\\"x\\\":\\\"\\u0009\\\"}\"}",
    "{\"collections_json\":\"{\\\"collections\\\":[],\\\"x\\\":\\\"\\u0001\\\"}\"}",
    "{\"collections_json\":\"{\\\"collections\\\":[],\\\"x\\\":\\\"\\uD83D\\uDE\"}"
  };
  for (size_t i = 0; i < sizeof invalidas / sizeof invalidas[0]; i++) {
    assert(!col_resposta_valida(invalidas[i]));
    assert(col_definir_json(invalidas[i]) == 0 && col_n() == 1 && col_revisao() == rev);
  }
  assert(col_resposta_valida(" \n{\"collections\":[],\"other\":[-1.25e+3,true,false,null,\"\\u00e1\\n\",{}]}\t"));
  assert(col_resposta_valida("{\"collections_json\":\"\\n{\\\"collections\\\":[],\\\"x\\\":\\\"\\u00e1\\uD83D\\uDE00\\\"}\\t\"}"));
  assert(col_resposta_valida("{\"collections_json\":\"\\u000A\\u000D{\\\"collections\\\":[]}\\u0009\"}"));
  puts("ok  malformed envelope and encoded snapshot retain last-good collections; complete JSON values accepted");
  assert(col_definir_json("[]") == 0 && col_n() == 1 && col_revisao() == rev);
  assert(col_definir_json("{\"collections_json\":null}") == 0 && col_n() == 1);
  assert(col_definir_json("{\"collections\":[{\"id\":\"cut\"") == 0 && col_n() == 1);
  assert(col_definir_json("{\"collections\":[]}") == 0 && col_n() == 0 && col_revisao() != rev);
  rev = col_revisao();
  assert(col_definir_json("{\"collections\":[]}") == 0 && col_revisao() == rev);
  puts("ok  explicit empty clears; missing/null/truncated retain; unchanged revision is stable");
  // source with only addonId (as the account sends it): gets in, and the base resolves it on access
  assert(col_definir_json("{\"collections\":[{\"id\":\"c\",\"title\":\"T\",\"folders\":[{\"id\":\"g\",\"title\":\"G\",\"sources\":[{\"provider\":\"addon\",\"addonId\":\"org.x\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]}]}") == 1);
  assert(!strcmp(col_folder(0)->sources[0].base, "https://resolvido"));
  puts("ok  addonId sem URL resolve pela sonda");
  // a RPC real: collections_json e o array direto
  assert(col_definir_json("[{\"profile_id\":1,\"collections_json\":[{\"id\":\"r\",\"title\":\"R\",\"folders\":[{\"id\":\"g\",\"title\":\"G\",\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]}],\"updated_at\":\"x\"}]") == 1);
  assert(!strcmp(col_folder(0)->groupId, "r"));
  puts("ok  linha da RPC com o array direto");
  // FOCUS GIF (#29). The package keeps no URL at all: it converts the GIF into 001.jpg..090.jpg on
  // import, so the URL only arrives here. Without this reading the account's collections never animate,
  // which is the whole issue.
  assert(col_definir_json("{\"collections\":[{\"id\":\"c\",\"title\":\"T\",\"folders\":["
    "{\"id\":\"g1\",\"title\":\"Com GIF\",\"focusGifUrl\":\"https://cdn/a.gif\","
      "\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]},"
    "{\"id\":\"g2\",\"title\":\"Sem campo\","
      "\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]},"
    "{\"id\":\"g3\",\"title\":\"Desligado\",\"focusGifUrl\":\"https://cdn/c.gif\",\"focusGifEnabled\":false,"
      "\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]}]}") == 3);
  assert(!strcmp(col_folder(0)->focusGif, "https://cdn/a.gif"));
  assert(!col_folder(1)->focusGif[0]);   // campo ausente e o caso comum
  assert(!col_folder(2)->focusGif[0]);   // focusGifEnabled:false desliga
  puts("ok  focusGifUrl entra, campo ausente fica vazio, focusGifEnabled:false desliga");
  // package + account with the same id: the local art stays, group/title from the account
  { char dir[NVT_MAX]; nvt_set(dir, sizeof dir, "/nuvio-col-XXXXXX"); char caminho[300]; FILE *f;
    assert(mkdtemp(dir));
    snprintf(caminho, sizeof caminho, "%s/collections.json", dir); f = fopen(caminho, "w");
    fputs("{\"groups\":[{\"id\":\"c1\",\"title\":\"Streaming\",\"folders\":[{\"id\":\"f1\",\"title\":\"Netflix\",\"cover\":\"collections/f1/cover.jpg\",\"hero\":\"collections/f1/hero.jpg\",\"frames\":12,\"sources\":[{\"title\":\"Movies\",\"base\":\"https://addon/abc\",\"type\":\"movie\",\"catId\":\"nf_movies\"}]}]}]}", f); fclose(f);
    assert(col_carregar(dir) == 1 && col_folder(0)->local && col_folder(0)->frames == 12);
    assert(col_definir_json("{\"collections\":[{\"id\":\"c1\",\"title\":\"Streaming Renomeado\",\"folders\":[{\"id\":\"f1\",\"title\":\"Netflix\",\"coverImageUrl\":\"https://cdn/nf.webp\",\"sources\":[{\"addonId\":\"x\",\"type\":\"movie\",\"catalogId\":\"nf_movies\"}]}]},{\"id\":\"c2\",\"title\":\"Nova\",\"folders\":[{\"id\":\"f9\",\"title\":\"Nova pasta\",\"coverImageUrl\":\"https://cdn/n.webp\",\"sources\":[{\"addonId\":\"x\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]}]}") == 2);
    assert(strstr(col_folder(0)->hero, "/collections/f1/hero.jpg") && col_folder(0)->frames == 12 && col_folder(0)->local);
    assert(!strcmp(col_folder(0)->group, "Streaming Renomeado") &&
           !strcmp(col_folder(0)->sources[0].addonId, "x") && !col_folder(0)->sources[0].base[0]);
    assert(!strcmp(col_folder(1)->cover, "https://cdn/n.webp") && !col_folder(1)->local);
    puts("ok  pasta do pacote guarda arte e quadros; a conta da grupo, titulo e pastas novas"); }
  // "ACCOUNT FOLDER ART": off and the package wins (above); on, the account's cover, background and logo
  // win field by field, and turning it off again gives back the curated art at once (the matching is
  // redone with the last answer).
  { char dir[NVT_MAX]; nvt_set(dir, sizeof dir, "/nuvio-colarte-XXXXXX"); char caminho[300]; FILE *f;
    const char *conta =
      "{\"collections\":[{\"id\":\"c1\",\"title\":\"S\",\"folders\":["
      "{\"id\":\"f1\",\"title\":\"Netflix\",\"coverImageUrl\":\"https://cdn/nf.webp\","
        "\"heroBackdropUrl\":\"https://cdn/nf-hero.jpg\",\"titleLogoUrl\":\"https://cdn/nf-logo.png\","
        "\"focusGifUrl\":\"https://cdn/nf.gif\","
        "\"sources\":[{\"addonId\":\"x\",\"type\":\"movie\",\"catalogId\":\"k\"}]},"
      "{\"id\":\"f2\",\"title\":\"Prime\",\"titleLogoUrl\":\"https://cdn/pv-logo.png\","
        "\"sources\":[{\"addonId\":\"x\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]}]}";
    assert(mkdtemp(dir));
    snprintf(caminho, sizeof caminho, "%s/collections.json", dir); f = fopen(caminho, "w");
    fputs("{\"groups\":[{\"id\":\"c1\",\"title\":\"S\",\"folders\":["
          "{\"id\":\"f1\",\"title\":\"Netflix\",\"cover\":\"c/f1.jpg\",\"hero\":\"c/f1h.jpg\",\"logo\":\"c/f1l.png\",\"frames\":12,"
            "\"sources\":[{\"title\":\"M\",\"base\":\"https://a\",\"type\":\"movie\",\"catId\":\"k\"}]},"
          "{\"id\":\"f2\",\"title\":\"Prime\",\"cover\":\"c/f2.jpg\",\"hero\":\"c/f2h.jpg\",\"logo\":\"c/f2l.png\","
            "\"sources\":[{\"title\":\"M\",\"base\":\"https://a\",\"type\":\"movie\",\"catId\":\"k\"}]}]}]}", f);
    fclose(f);
    col_arte_conta(0);
    assert(col_carregar(dir) == 2);
    assert(col_definir_json(conta) == 2);
    assert(strstr(col_folder(0)->cover, "c/f1.jpg") && col_folder(0)->frames == 12);
    assert(strstr(col_folder(1)->logo, "c/f2l.png"));
    col_arte_conta(1);   // redone at once, with no new answer from the account
    assert(col_n() == 2 && col_folder(0)->local && col_folder(1)->local);
    assert(!strcmp(col_folder(0)->cover, "https://cdn/nf.webp") && col_folder(0)->frames == 0 &&
           !strcmp(col_folder(0)->focusGif, "https://cdn/nf.gif"));
    assert(!strcmp(col_folder(0)->hero, "https://cdn/nf-hero.jpg") && !col_folder(0)->editorial);
    assert(!strcmp(col_folder(0)->logo, "https://cdn/nf-logo.png"));
    // Only the logo from the account: cover and background stay the package's.
    assert(strstr(col_folder(1)->cover, "c/f2.jpg") && strstr(col_folder(1)->hero, "c/f2h.jpg") &&
           !strcmp(col_folder(1)->logo, "https://cdn/pv-logo.png"));
    assert(col_definir_json(conta) == 2);   // ciclo de sync com o ajuste ligado: estavel
    assert(!strcmp(col_folder(0)->cover, "https://cdn/nf.webp"));
    col_arte_conta(0);   // desligar devolve a arte curada
    assert(strstr(col_folder(0)->cover, "c/f1.jpg") && col_folder(0)->frames == 12 &&
           strstr(col_folder(0)->hero, "c/f1h.jpg") && strstr(col_folder(1)->logo, "c/f2l.png"));
    remove(caminho); rmdir(dir);
    puts("ok  arte das pastas da conta: desligado o pacote, ligado a conta campo a campo, volta na hora"); }
  // THE ACCOUNT'S GIF AGAINST THE PACKAGE'S ART. The rule is "the local version stays whole", and the GIF does
  // not contradict it: the package HAS no focusGif to lose.
  //   frames > 0 , it already animates from the curated sequence; the account's URL is ignored.
  //   frames == 0, there is no animation at all; the URL gets in, otherwise the folder would stay still
  //                 while having a GIF available.
  { char dir[NVT_MAX]; nvt_set(dir, sizeof dir, "/nuvio-colgif-XXXXXX"); char caminho[300]; FILE *f;
    const char *conta =
      "{\"collections\":[{\"id\":\"c1\",\"title\":\"G\",\"folders\":["
      "{\"id\":\"comq\",\"title\":\"Com quadros\",\"focusGifUrl\":\"https://cdn/q.gif\","
        "\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]},"
      "{\"id\":\"semq\",\"title\":\"Sem quadros\",\"focusGifUrl\":\"https://cdn/s.gif\","
        "\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]}]}";
    assert(mkdtemp(dir));
    snprintf(caminho, sizeof caminho, "%s/collections.json", dir); f = fopen(caminho, "w");
    fputs("{\"groups\":[{\"id\":\"c1\",\"title\":\"G\",\"folders\":["
          "{\"id\":\"comq\",\"title\":\"Com quadros\",\"frames\":12,"
            "\"sources\":[{\"title\":\"M\",\"base\":\"https://a\",\"type\":\"movie\",\"catId\":\"k\"}]},"
          "{\"id\":\"semq\",\"title\":\"Sem quadros\",\"frames\":0,"
            "\"sources\":[{\"title\":\"M\",\"base\":\"https://a\",\"type\":\"movie\",\"catId\":\"k\"}]}]}]}", f);
    fclose(f);
    assert(col_carregar(dir) == 2);
    assert(!col_folder(0)->focusGif[0] && !col_folder(1)->focusGif[0]);
    assert(col_definir_json(conta) == 2);
    assert(col_folder(0)->frames == 12 && !col_folder(0)->focusGif[0]);
    assert(col_folder(1)->frames == 0 && !strcmp(col_folder(1)->focusGif, "https://cdn/s.gif"));
    assert(col_folder(0)->local && col_folder(1)->local);
    remove(caminho); rmdir(dir);
    puts("ok  o GIF da conta so entra na pasta local que nao tem sequencia de quadros"); }
  // THE FOUR LEVELS OF col_diagnostico. What this test guards is not the function but the ABILITY TO TELL
  // causes apart: the four cases below produce the same symptom on screen today (a loose row on the home,
  // #18), and the level is the only thing that says which of them happened. If two of them go back to
  // returning the same number, the diagnostic becomes useless again and the reporter goes back to sending
  // logs that decide nothing.
  { char g[64];
    assert(col_definir_json("{\"collections\":[{\"id\":\"c\",\"title\":\"Streaming\","
           "\"folders\":[{\"id\":\"g\",\"title\":\"G\",\"sources\":["
           "{\"addonBaseUrl\":\"https://x\",\"type\":\"movie\",\"catalogId\":\"top\"}]}]}]}") == 1);
    assert(col_diagnostico("https://outro", "movie", "top", g, sizeof g) == 0);
    assert(col_diagnostico("https://x", "series", "top", g, sizeof g) == 1);
    assert(col_diagnostico("https://x", "movie", "imdbRating", g, sizeof g) == 2);
    assert(col_diagnostico("https://x", "movie", "top", g, sizeof g) == 3);
    // The group goes together: without it level 3 says "matched" and does not say WHERE, and level 3 is
    // exactly the case where the person has to go unhide something.
    assert(!strcmp(g, "Streaming"));
    // An empty base matches nothing. Without this guard a row with no base would match every source not yet
    // resolved: the false positive that col_por_catalogo already avoids, repeated here because they are two scans.
    assert(col_diagnostico("", "movie", "top", g, sizeof g) == 0);
    puts("ok  col_diagnostico separa os quatro motivos de nao engolir"); }

  // FOLDER SHAPE (tileShape from the web): POSTER, LANDSCAPE/WIDE, and everything else, including absent,
  // square. The row uses the majority one.
  { const char *f = "\"sources\":[{\"addonBaseUrl\":\"https://a/x\",\"type\":\"movie\",\"catalogId\":\"k\"}]";
    char js[2000];
    snprintf(js, sizeof js,
      "{\"collections\":[{\"id\":\"cf\",\"title\":\"Formas\",\"folders\":["
      "{\"id\":\"p\",\"title\":\"P\",\"tileShape\":\"POSTER\",%s},"
      "{\"id\":\"w\",\"title\":\"W\",\"tileShape\":\"wide\",%s},"
      "{\"id\":\"l\",\"title\":\"L\",\"posterShape\":\"LANDSCAPE\",%s},"
      "{\"id\":\"s\",\"title\":\"S\",%s}]}]}", f, f, f, f);
    assert(col_definir_json(js) == 4);
    assert(col_folder(0)->forma == COL_FORMA_POSTER);
    assert(col_folder(1)->forma == COL_FORMA_PAISAGEM);
    assert(col_folder(2)->forma == COL_FORMA_PAISAGEM);
    assert(col_folder(3)->forma == COL_FORMA_QUADRADO);
    assert(col_grupo_forma("Formas") == COL_FORMA_PAISAGEM);
    assert(col_grupo_forma("nao existe") == COL_FORMA_PAISAGEM);
    assert(col_forma_texto("square") == COL_FORMA_QUADRADO);
    puts("ok  tileShape da pasta vira a forma do cartao, na regra do web"); }
  // Empty account snapshots remove package rows too. A later nonempty profile
  // snapshot can still recover the curated artwork without reviving old rows.
  { char dir[NVT_MAX], arq[700]; nvt_set(dir, sizeof dir, "/nuvio-col-perfil-XXXXXX");
    FILE *f;
    int i, achou = 0;
    assert(mkdtemp(dir));
    snprintf(arq, sizeof arq, "%s/collections.json", dir);
    f = fopen(arq, "w"); assert(f);
    fputs("{\"groups\":[{\"title\":\"G\",\"id\":\"g1\",\"folders\":[{\"id\":\"f1\",\"title\":\"Netflix\","
          "\"cover\":\"c.jpg\",\"sources\":[{\"base\":\"https://a\",\"type\":\"movie\",\"catId\":\"m\"}]}]}]}", f);
    fclose(f);
    assert(col_carregar(dir) == 1);
    assert(col_definir_json("[{\"collections_json\":[]}]") == 0 && col_n() == 0);
    col_esquecer_perfil();
    assert(col_n() == 0);
    assert(col_definir_json("[{\"collections_json\":[]}]") == 0 && col_n() == 0);
    assert(col_definir_json("[{\"collections_json\":{\"collections\":[]}}]") == 0 && col_n() == 0);
    assert(col_definir_json(web) == 1);
    for (i = 0; i < col_n(); i++)
      if (!strcmp(col_folder(i)->id, "f1")) {
        achou = 1;
        assert(col_folder(i)->local == 1 && strstr(col_folder(i)->cover, "/c.jpg"));
      }
    assert(achou);
    unlink(arq); rmdir(dir);
    puts("ok  troca de perfil: colecoes do anterior saem, arte do pacote volta"); }

  { ColSource s; char n[128];
    memset(&s, 0, sizeof s);
    snprintf(s.catId, sizeof s.catId, "streaming_netflix_movies");
    snprintf(s.title, sizeof s.title, "streaming_netflix_movies");   // account with no title: colecoes.c copies the catId
    col_nome_fonte(&s, "", n, sizeof n); assert(!n[0]);
    col_nome_fonte(&s, NULL, n, sizeof n); assert(!n[0]);
    col_nome_fonte(&s, "streaming_netflix_movies", n, sizeof n); assert(!n[0]);
    col_nome_fonte(&s, "outro_id_cru", n, sizeof n); assert(!n[0]);
    col_nome_fonte(&s, "Netflix", n, sizeof n); assert(!strcmp(n, "Netflix"));
    snprintf(s.title, sizeof s.title, "Originais");
    col_nome_fonte(&s, "Netflix", n, sizeof n); assert(!strcmp(n, "Originais"));
    snprintf(s.title, sizeof s.title, "mdblist.13914"); snprintf(s.catId, sizeof s.catId, "mdblist.13914");
    col_nome_fonte(&s, "Top 2024", n, sizeof n); assert(!strcmp(n, "Top 2024"));
    puts("ok  nome da aba: titulo da conta, senao manifesto, nunca id cru"); }

  puts("colecoes: tudo ok");
  return 0;
}
