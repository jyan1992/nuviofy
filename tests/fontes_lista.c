// Issue #132: "only 1 source listed, while the addons have more".
//
// The Sources sheet lists EVERYTHING the addons sent (the list from
// stream_definir_lista). What can remove a line from it is only what the
// person turns on in the sheet itself (provider, "MP4") and the discard of
// torrents without url when there is no debrid at all (a line that would
// never play). Nothing automatic goes in here: not "Fonte automatica"
// (Best source / First in list), not "Qualidade maxima", not the candidates
// the check rejected, not the out-of-cache mark of TorBox.
//
// No network and no video SDL: only the list in memory and the sheet count.
#include "streams.h"
#include "nvtmp.h"
#include "ajustes.h"
#include "debrid.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define N_A 7   // "AIOStreams": direct, with out-of-cache in the middle
#define N_B 9   // "Torrentio": only infoHash (torrent without url)
#define N_C 4   // "MediaFusion": direct, one 4K above the cap
#define N_TOTAL (N_A + N_B + N_C)

static void direta(Stream *s, const char *prov, int k, int altura, int mp4) {
  memset(s, 0, sizeof *s);
  snprintf(s->provedor, sizeof s->provedor, "%s", prov);
  snprintf(s->rotulo, sizeof s->rotulo, "%s %dp #%d", prov, altura, k);
  snprintf(s->url, sizeof s->url, "https://%s.invalid/p/%d.%s", prov, k, mp4 ? "mp4" : "mkv");
  s->altura = altura;
  s->mp4 = mp4;
  s->fileIdx = -1;
}
static void torrent(Stream *s, const char *prov, int k, int altura) {
  memset(s, 0, sizeof *s);
  snprintf(s->provedor, sizeof s->provedor, "%s", prov);
  snprintf(s->rotulo, sizeof s->rotulo, "%s %dp #%d", prov, altura, k);
  snprintf(s->infoHash, sizeof s->infoHash, "%040d", k + 1);
  s->altura = altura;
  s->fileIdx = k;
}

static int montar(Stream *l) {
  int q = 0, k;
  for (k = 0; k < N_A; k++) {
    direta(&l[q], "AIOStreams", k, k % 2 ? 1080 : 2160, k == 3);
    l[q].foraCache = (k == 1 || k == 4);   // o "⏳" do AIOStreams
    q++;
  }
  for (k = 0; k < N_B; k++) torrent(&l[q++], "Torrentio", k, 1080);
  for (k = 0; k < N_C; k++) direta(&l[q++], "MediaFusion", k, k ? 720 : 2160, 0);
  return q;
}

// Test settings in their own directory: "Fonte automatica" and "Qualidade
// maxima" are read from ajustes.txt as on TV.
static void ajustes(const char *dir, int primeira, int qualidade) {
  char caminho[512];
  FILE *f;
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);
  f = fopen(caminho, "w");
  assert(f);
  fprintf(f, "fonteAutoLocal %d\nqualidade %d\n", primeira, qualidade);
  fclose(f);
  ajustes_dir(dir);
  assert(ajustes_fonte_primeira() == primeira);
}

static void tecla(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  stream_folha_evento(&e);
}

// The whole sheet, with what the automatic does with the real list: the
// remembered preferred one, the source playing, and the candidates that
// failed.
static void conferirFolhaCheia(const Stream *l, int n, const char *cenario) {
  int i;
  stream_definir_lista(l, n);
  assert(stream_n() == N_TOTAL);
  // What the serial check (fonteauto) does with the ones that did not serve,
  // and what tentarProximaFonteVOD does with the one that got stuck: it leaves
  // the QUEUE, not the list.
  for (i = 0; i < N_TOTAL; i += 2) stream_automatico_excluir(i);
  stream_preferir(5);
  stream_definir_atual(N_A + 2);
  stream_folha_abrir();
  if (stream_folha_n() != N_TOTAL) {
    printf("fontes_lista: %s: a folha mostra %d de %d fontes\n", cenario,
           stream_folha_n(), N_TOTAL);
    exit(1);
  }
  // Every line is still selectable on the sheet, including those rejected by
  // the automatic and the out-of-cache ones: going down to the end and pressing
  // OK picks the last one.
  for (i = 0; i < N_TOTAL + 3; i++) tecla(SDLK_DOWN);
  tecla(SDLK_RETURN);
  { int esc = -1;
    assert(stream_folha_escolheu(&esc));
    // #205 (38f3dd35): out of cache stays at the end of its own group;
    // the last line is the last MediaFusion 720p, below 4K and 1080p.
    assert(esc == N_TOTAL - 1); }
  printf("fontes_lista: %s: %d de %d na folha\n", cenario, stream_folha_n(), N_TOTAL);
}

// #552: classify the parsed hostname, never userinfo or a hostname prefix.
static void conferirHostP2P(void) {
  static const struct { const char *url; int p2p; } cases[] = {
    {"http://LOCALHOST:11470/hash/0", 1},
    {"https://LocalHost/hash/0", 1},
    {"http://localhost", 1},
    {"http://127.0.0.1:11470/hash/0", 1},
    {"http://127.255.1.2/hash/0", 1},
    {"http://0.0.0.0?hash=0", 1},
    {"http://[::1]:11470/hash/0", 1},
    {"http://[0:0:0:0:0:0:0:1]/hash/0", 1},
    {"http://user:pass@LOCALHOST:11470/hash/0", 1},
    {"http://user:pass@[::1]:11470/hash/0", 1},
    {"HTTPS://user:pass@127.5.6.7:11470/hash/0", 1},
    {"http://localhost.example.org/hash/0", 0},
    {"http://LOCALHOST.example.org:80/hash/0", 0},
    {"http://127.0.0.1.example.org/hash/0", 0},
    {"http://0.0.0.0.example.org/hash/0", 0},
    {"http://0.0.0.01/hash/0", 0},
    {"http://localhost@remote.example.org/hash/0", 0},
    {"http://127.0.0.1:pass@remote.example.org/hash/0", 0},
    {"HTTP://remote.example.org:80/hash/0", 0},
    {"https://remote.example.org?next=@localhost", 0},
    {"https://remote.example.org/#@localhost", 0},
    {"http://128.0.0.1/hash/0", 0},
    {"http://[::10]/hash/0", 0},
    {"httpx://remote.example.org/hash/0", 1},
    {"ftp://remote.example.org/hash/0", 1}
  };
  for (int ligado = 0; ligado <= 1; ligado++) {
    ajustes_definir_p2p_ligado(ligado);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
      Stream s;
      direta(&s, "hostname", 0, 1080, 0);
      snprintf(s.url, sizeof s.url, "%s", cases[i].url);
      s.notWebReady = 1;
      int hidden = !ligado && cases[i].p2p;
      for (int incremental = 0; incremental <= 1; incremental++) {
        stream_definir_lista(NULL, 0);
        if (incremental) stream_lista_acrescentar(&s, 1, 0);
        else stream_definir_lista(&s, 1);
        if (stream_n() != !hidden || stream_torrents_para_p2p() != hidden) {
          fprintf(stderr, "hostname classification failed: %s (P2P=%d, incremental=%d)\n",
                  cases[i].url, ligado, incremental);
          exit(1);
        }
      }
    }
  }
}

int main(void) {
  Stream l[N_TOTAL];
  char dir[NVT_MAX]; nvt_set(dir, sizeof dir, "/nuvio-fontes-lista-XXXXXX");
  int n;
  assert(mkdtemp(dir));
  n = montar(l);
  assert(n == N_TOTAL);

  // With debrid: torrents without url stay (debrid_resolver resolves them).
  debrid_definir_chave("torbox", "chave-de-teste");
  assert(debrid_ativo());

  ajustes(dir, 0, 0);   // Melhor fonte, sem teto
  conferirFolhaCheia(l, n, "melhor fonte");
  ajustes(dir, 1, 0);   // Primeira da lista
  conferirFolhaCheia(l, n, "primeira da lista");
  ajustes(dir, 1, 2);   // Primeira da lista + teto 1080p: teto e preferencia
  conferirFolhaCheia(l, n, "primeira da lista, teto 1080p");
  ajustes(dir, 0, 3);   // Melhor fonte + teto 720p
  conferirFolhaCheia(l, n, "melhor fonte, teto 720p");

  // THE SHEET FILTERS are the person choosing: these remove lines, and only
  // while on. Provider: CIMA goes to the pills, RIGHT = 1st addon.
  stream_definir_lista(l, n);
  stream_folha_abrir();
  assert(stream_folha_n() == N_TOTAL);
  tecla(SDLK_UP);
  tecla(SDLK_RIGHT);
  assert(stream_folha_n() == N_A);
  tecla(SDLK_RIGHT);
  assert(stream_folha_n() == N_B);
  tecla(SDLK_RIGHT);
  assert(stream_folha_n() == N_C);
  tecla(SDLK_ESCAPE);
  stream_folha_abrir();   // reabrir volta a "Todos"
  assert(stream_folha_n() == N_TOTAL);
  tecla(SDLK_ESCAPE);
  puts("fontes_lista: filtro de provedor e escolha da pessoa, e reabrir volta a todas");

  // WITHOUT ANY DEBRID the torrents without url are removed (they would never
  // play), and the log says how many. The direct ones from the other two addons
  // all stay.
  debrid_esquecer();
  assert(!debrid_ativo());
  stream_definir_lista(l, n);
  stream_folha_abrir();
  assert(stream_n() == N_A + N_C);
  assert(stream_folha_n() == N_A + N_C);
  tecla(SDLK_ESCAPE);
  puts("fontes_lista: sem debrid so saem os torrents sem url");

  // EXPERIMENTAL P2P (p2p.h): on AND with an address, the torrent without url
  // stops being discarded, even without debrid, and the sheet lists it. On
  // WITHOUT an address, or with an address and OFF, nothing changes (the
  // factory default is off).
  assert(!ajustes_p2p_ligado());
  ajustes_definir_p2p_ligado(1);
  stream_definir_lista(l, n);
  assert(stream_n() == N_A + N_C);                 // on, but without an address
  assert(!ajustes_definir_p2p_url("ftp://x"));     // endereco torto e recusado
  assert(ajustes_definir_p2p_url("192.168.1.5"));
  assert(!strcmp(ajustes_p2p_url(), "http://192.168.1.5:11470"));
  stream_definir_lista(l, n);
  assert(stream_n() == N_TOTAL);
  stream_folha_abrir();
  assert(stream_folha_n() == N_TOTAL);
  tecla(SDLK_ESCAPE);
  assert(stream_qtd_torrents() == N_B);
  ajustes_definir_p2p_ligado(0);                   // off: back to today's behaviour
  stream_definir_lista(l, n);
  assert(stream_n() == N_A + N_C);
  assert(stream_qtd_torrents() == 0);
  ajustes_definir_p2p_url("");                     // vazio esquece o endereco
  assert(!ajustes_p2p_url()[0]);
  puts("fontes_lista: P2P so mantem os torrents ligado e com endereco");

  // #552: http(s) URL marked notWebReady and offered with P2P off (the native
  // players play it); only the torrent without url and the local server ask for
  // P2P. Check the whole response and incremental arrival.
  char json[4096];
  FILE *f = fopen("tests/fixtures/streams_notwebready.json", "r");
  assert(f);
  size_t bytes = fread(json, 1, sizeof json - 1, f);
  assert(!ferror(f) && feof(f));
  fclose(f); json[bytes] = 0;
  Stream *v = NULL;
  int count = stream_extrair(json, "fixture", &v);
  assert(count == 10);
  debrid_definir_chave("torbox", "chave-de-teste");
  // #505: the two notWebReady sources discarded with P2P off count towards the
  // "turn on P2P" hint, never a silently empty sheet. Without debrid and with a
  // configured P2P address the hint exists (the real value is that of
  // stream_torrents_para_p2p; here it returns 0 because debrid is active).
  debrid_esquecer();
  assert(ajustes_definir_p2p_url("192.168.1.5"));
  ajustes_definir_p2p_ligado(0);
  stream_definir_lista(v, count);
  assert(stream_torrents_para_p2p() == 2);
  // Lumio-like infoHash-only notWebReady stream: connected debrid resolves it
  // (offered, not a P2P need); only the local-engine URL still needs P2P.
  debrid_definir_chave("torbox", "chave-de-teste");
  stream_definir_lista(v, count);
  assert(stream_n() == 9 && stream_torrents_para_p2p() == 1);
  Stream onlyP2P[2];
  int p2pCount = 0;
  for (int i = 0; i < count; i++)
    if (!v[i].url[0] || strstr(v[i].url, "127.0.0.1")) onlyP2P[p2pCount++] = v[i];
  assert(p2pCount == 2);
  stream_definir_lista(onlyP2P, p2pCount);
  assert(stream_n() == 1 && stream_torrents_para_p2p() == 1);
  stream_definir_lista(NULL, 0);
  assert(stream_torrents_para_p2p() == 0);
  stream_lista_acrescentar(onlyP2P, p2pCount, 0);
  assert(stream_n() == 1 && stream_torrents_para_p2p() == 1);
  stream_definir_lista(l, n);
  assert(stream_torrents_para_p2p() == 0);
  for (int ligado = 0; ligado <= 1; ligado++) {
    assert(ajustes_definir_p2p_url("192.168.1.5"));
    ajustes_definir_p2p_ligado(ligado);
    stream_definir_lista(v, count);
    assert(stream_n() == (ligado ? 10 : 9));
    assert(stream_torrents_para_p2p() == (ligado ? 0 : 1));
    for (int i = 0; i < stream_n(); i++)
      assert(ligado || stream_item(i)->infoHash[0] || (stream_item(i)->url[0] && !strstr(stream_item(i)->url, "127.0.0.1")));
    stream_definir_lista(NULL, 0);
    stream_lista_acrescentar(v, count, 0);
    assert(stream_n() == (ligado ? 10 : 9));
    for (int i = 0; i < stream_n(); i++)
      assert(ligado || stream_item(i)->infoHash[0] || (stream_item(i)->url[0] && !strstr(stream_item(i)->url, "127.0.0.1")));
    stream_folha_abrir();
    assert(stream_folha_n() == (ligado ? 10 : 9));
    assert(ligado || !strstr(stream_item(stream_automatico())->url, "127.0.0.1"));
    tecla(SDLK_ESCAPE);
  }
  free(v);
  conferirHostP2P();
  puts("fontes_lista: notWebReady com url http oferecido, so P2P-puro exige P2P, externalUrl oculto");
  return 0;
}
