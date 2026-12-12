// THE REMEMBERED SOURCE: signature, matching between episodes, disk and profile.
//
//   bash tests/fontepref.sh
//
// Covers issues #56 (the next episode has to stay on the same source) and #57 (Resume must not open the sources sheet when there is already a choice), and the layer that came after them: the `behaviorHints.bingeGroup` that the addon declares, the order between it and the audio signature, and the expiry.
//
// It includes the .c on purpose, like tests/atualizacao.c and tests/recomenda.c: normalizar(), tokenEm() and the table are static, and the test also needs to force a COLD START (`carregado = 0`), which is the only honest way to prove that the choice comes back from disk and not from memory. The .sh compiles everything EXCEPT src/fontepref.c.
//
// WHERE IT WRITES: exclusively to NUVIO_DADOS, and it CHECKS that before any write. Without this check the test writes fontepref-p1.txt inside the ~/.nuvio of whoever runs it. It has already happened in this repository.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "../src/fontepref.c"

#include "dados.h"

static int falhas;
#define CONFERE(cond, ...) do { \
    if (cond) { printf("ok    "); } else { printf("FALHA "); falhas++; } \
    printf(__VA_ARGS__); printf("\n"); } while (0)

// --- fake sources ------------------------------------------------------------
//
// The texts imitate what the addons really send: Torrentio puts the flags in the `title` (which becomes `descricao`) and the file name together; AIOStreams writes "Dual Audio" in full. THE FILE NAME CHANGES FROM EPISODE TO EPISODE, and that is the point of the whole test.
static void fonte(Stream *s, const char *provedor, const char *rotulo,
                  const char *descricao, const char *url, int altura,
                  int mp4, int dv) {
  memset(s, 0, sizeof *s);
  snprintf(s->provedor, sizeof s->provedor, "%s", provedor);
  snprintf(s->rotulo, sizeof s->rotulo, "%s", rotulo);
  snprintf(s->descricao, sizeof s->descricao, "%s", descricao);
  snprintf(s->url, sizeof s->url, "%s", url);
  s->altura = altura;
  s->mp4 = mp4;
  s->dolbyVision = dv;
}

// The same thing, plus the field the addon declares. Kept separate from `fonte` on purpose: the lists of sections 1 to 7 have NO bingeGroup at all, and that is how it is proven that everything that existed before keeps working without the field.
static void fonteBinge(Stream *s, const char *provedor, const char *rotulo,
                       const char *descricao, const char *url, int altura,
                       const char *binge) {
  fonte(s, provedor, rotulo, descricao, url, altura, 0, 0);
  snprintf(s->bingeGroup, sizeof s->bingeGroup, "%s", binge);
}

// AN ADDON'S REPLY, with behaviorHints.
//
// WHERE THIS FORMAT COMES FROM: there is no addon reply recorded on this machine with a bingeGroup inside, neither in the repository, nor in the .wgt/.ipk, nor in NuvioWeb-0.3.38-beta (the only bingeGroup there is in JS code and in a test mock, scripts/test-plugin-system.mjs). The format here is DEDUCED from the web app's reader (streamAutoPlaySelector.js:94, which reads stream.behaviorHints.bingeGroup) and from the Stremio convention. What the test proves is the READER, not the format.
static const char *JSON_BINGE =
  "{\"streams\":["
    /* 0: o caso normal. filename e proxyHeaders convivem com bingeGroup. */
    "{\"name\":\"Torrentio\\n1080p\","
     "\"title\":\"Serie.S01E01.1080p.DUBLADO.mkv\","
     "\"url\":\"https://exemplo.invalido/dub/1.mkv\","
     "\"behaviorHints\":{\"filename\":\"Serie.S01E01.1080p.DUBLADO.mkv\","
       "\"bingeGroup\":\"torrentio|1080p|dublado\","
       "\"proxyHeaders\":{\"request\":{\"Referer\":\"https://exemplo.invalido\"}}}},"
    /* 1: with NO behaviorHints at all. The bingeGroup of 2 comes right after in the
       text: that is what the `bh < fim` guard prevents from being inherited. */
    "{\"name\":\"Torrentio\\n4k\",\"title\":\"Serie.S01E01.2160p.WEB-DL.mp4\","
     "\"url\":\"https://exemplo.invalido/4k/1.mp4\"},"
    /* 2: only the bingeGroup inside behaviorHints. */
    "{\"name\":\"AIOStreams\\n1080p\",\"title\":\"Dual Audio\","
     "\"url\":\"https://exemplo.invalido/dual/1.mkv\","
     "\"behaviorHints\":{\"bingeGroup\":\"aiostreams|realdebrid|1080p\"}},"
    /* 3: NULL bingeGroup. pluginManager.js:341 emits exactly that, so it is not an
       invented case: it has to become an empty field, not the word "null". */
    "{\"name\":\"Comet\",\"title\":\"Serie.S01E01.720p.mkv\","
     "\"url\":\"https://exemplo.invalido/sd/1.mkv\","
     "\"behaviorHints\":{\"bingeGroup\":null}},"
    /* 4: SYNTHETIC, and assumed as such: no real addon writes a header called
       bingeGroup. It is here because it is the only way to prove that the reading
       is at DEPTH 1 inside behaviorHints: a loose search would return
       "NAO-E-ESTE" (NOT-THIS-ONE). */
    "{\"name\":\"MediaFusion\",\"title\":\"Serie.S01E01.1080p.mkv\","
     "\"url\":\"https://exemplo.invalido/mf/1.mkv\","
     "\"behaviorHints\":{\"proxyHeaders\":{\"request\":{\"bingeGroup\":\"NAO-E-ESTE\"}},"
       "\"bingeGroup\":\"mediafusion|pt|1080p\"}}"
  "]}";

// The list of one episode. `ep` goes into the file name and the url, which is exactly what changes between one episode and the next.
//
//   0  Torrentio 4K DV MP4, sem marca de idioma   <- the one the score picks
//   1  Torrentio 1080p legendado (EN)
//   2  AIOStreams 1080p Dual Audio
//   3  Torrentio 1080p DUBLADO, bandeira do Brasil  <- the one the person picks
//   4  Outro Addon 720p
static int listaDoEpisodio(Stream *v, int ep, int comDublado) {
  char d[300], u[200];
  int n = 0;
  snprintf(d, sizeof d, "Serie.S01E%02d.2160p.WEB-DL.DV.HDR.mp4\n1 GB", ep);
  snprintf(u, sizeof u, "https://exemplo.invalido/4k/%d.mp4", ep);
  fonte(&v[n++], "Torrentio", "Torrentio\n4k", d, u, 2160, 1, 1);

  snprintf(d, sizeof d, "Serie.S01E%02d.1080p.WEB.x264\nEnglish", ep);
  snprintf(u, sizeof u, "https://exemplo.invalido/en/%d.mkv", ep);
  fonte(&v[n++], "Torrentio", "Torrentio\n1080p", d, u, 1080, 0, 0);

  snprintf(d, sizeof d, "Serie.S01E%02d.1080p.DUAL.mkv\nDual Audio", ep);
  snprintf(u, sizeof u, "https://exemplo.invalido/dual/%d.mkv", ep);
  fonte(&v[n++], "AIOStreams", "AIOStreams\n1080p", d, u, 1080, 0, 0);

  if (comDublado) {
    snprintf(d, sizeof d, "Serie.S01E%02d.1080p.DUBLADO.mkv\n\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7 Dublado", ep);
    snprintf(u, sizeof u, "https://exemplo.invalido/dub/%d.mkv", ep);
    fonte(&v[n++], "Torrentio", "Torrentio\n1080p", d, u, 1080, 0, 0);
  }

  snprintf(d, sizeof d, "Serie.S01E%02d.720p.mkv", ep);
  snprintf(u, sizeof u, "https://exemplo.invalido/sd/%d.mkv", ep);
  fonte(&v[n++], "Outro Addon", "Outro Addon 720p", d, u, 720, 0, 0);
  return n;
}

// Cold start: what happens when the TV is switched off. The in-memory table goes away and the next lookup has to go to disk.
static void reiniciar(void) { nTab = 0; carregado = 0; }

static int arquivoExiste(const char *dir, const char *nome) {
  char c[700];
  FILE *f;
  snprintf(c, sizeof c, "%s/%s", dir, nome);
  f = fopen(c, "rb");
  if (f) fclose(f);
  return f != NULL;
}

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  Stream v[6];
  int n, k, auto1;
  char t[FONTEPREF_TRILHA];

  // THE LOCK, before anything. See the header.
  if (!dir || !dir[0]) {
    printf("fontepref: NUVIO_DADOS nao esta no ambiente; recusando rodar\n");
    return 2;
  }
  dados_iniciar(dir);
  if (strcmp(dados_dir(), dir)) {
    printf("fontepref: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando rodar\n",
           dados_dir(), dir);
    return 2;
  }
  printf("fontepref: escrevendo em %s\n", dados_dir());

  // ------------------------------------------ 0. the field the addon declares
  // THE READER, before anything: without it there is no layer 1 at all. See the note in JSON_BINGE about where the format came from.
  { Stream *w = NULL;
    int nb = stream_extrair(JSON_BINGE, "Fixture", &w);
    CONFERE(nb == 5, "as cinco fontes do fixture entraram (%d)", nb);
    if (nb == 5) {
      CONFERE(!strcmp(w[0].bingeGroup, "torrentio|1080p|dublado"),
              "bingeGroup lido de dentro de behaviorHints: \"%s\"", w[0].bingeGroup);
      // THE `bh < fim` GUARD. Without it, strstr finds the behaviorHints of the NEXT source, and this source comes out with another source's bingeGroup, silently.
      CONFERE(!w[1].bingeGroup[0],
              "fonte sem behaviorHints NAO herda o da seguinte: \"%s\"", w[1].bingeGroup);
      CONFERE(!strcmp(w[2].bingeGroup, "aiostreams|realdebrid|1080p"),
              "behaviorHints so com bingeGroup tambem le: \"%s\"", w[2].bingeGroup);
      CONFERE(!w[3].bingeGroup[0],
              "\"bingeGroup\":null vira campo vazio, nao a palavra null: \"%s\"",
              w[3].bingeGroup);
      CONFERE(!strcmp(w[4].bingeGroup, "mediafusion|pt|1080p"),
              "a leitura e de profundidade 1: proxyHeaders nao vence: \"%s\"",
              w[4].bingeGroup);
      // What was already read keeps being read: the new field must not have shifted anything that stream_parse.c already extracted from the same object.
      CONFERE(!strcmp(w[0].arquivo, "Serie.S01E01.1080p.DUBLADO.mkv"),
              "behaviorHints.filename continua lido: \"%s\"", w[0].arquivo);
      CONFERE(w[1].altura == 2160, "a altura continua saindo do texto (%d)", w[1].altura);
    }
    free(w); }

  // ---------------------------------------------------------------- assinatura
  fonte(&v[0], "Torrentio", "Torrentio\n1080p",
        "Serie.S01E03.1080p.DUBLADO.mkv\n\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7 Dublado",
        "https://x.invalido/a", 1080, 0, 0);
  fontepref_trilha(&v[0], t, sizeof t);
  CONFERE(!strcmp(t, "BR+DUB"), "bandeira e palavra viram uma assinatura so: \"%s\"", t);

  // SAME SOURCE, DIFFERENT ORDER AND WITH ACCENTS: the signature must not change. Without the sorting and without normalizar(), the same group writing "Dublado 🇧🇷" in the next episode would generate another key, and the matching would die silently.
  fonte(&v[1], "Torrentio", "Torrentio\n1080p",
        "Serie.S01E04.1080p.DUBLADO.mkv\nDUBLAGEM \xf0\x9f\x87\xa7\xf0\x9f\x87\xb7",
        "https://x.invalido/b", 1080, 0, 0);
  fontepref_trilha(&v[1], t, sizeof t);
  CONFERE(!strcmp(t, "BR+DUB"), "ordem invertida da a MESMA assinatura: \"%s\"", t);

  fonte(&v[2], "AIOStreams", "AIOStreams\n1080p", "Dual \xc3\x81udio - Portugu\xc3\xaas",
        "https://x.invalido/c", 1080, 0, 0);
  fontepref_trilha(&v[2], t, sizeof t);
  CONFERE(!strcmp(t, "DUAL+POR"), "acento nao muda a assinatura: \"%s\"", t);

  fonte(&v[3], "Torrentio", "Torrentio\n4k", "Serie.S01E03.2160p.WEB-DL.mp4",
        "https://x.invalido/d", 2160, 1, 0);
  fontepref_trilha(&v[3], t, sizeof t);
  CONFERE(!t[0], "fonte sem marca de idioma tem assinatura vazia: \"%s\"", t);

  // "Dubai" is not dubbing and "Legacy" is not subtitles: the token boundary is what separates the two, and it already cost dearly in stream_parse.c.
  fonte(&v[4], "Torrentio", "Dubai.Legacy.2024.1080p", "Dubai Legacy",
        "https://x.invalido/e", 1080, 0, 0);
  fontepref_trilha(&v[4], t, sizeof t);
  CONFERE(!t[0], "\"Dubai\"/\"Legacy\" nao viram DUB/LEG: \"%s\"", t);

  // ------------------------------------------------- 1. nada lembrado = de hoje
  fontepref_definir_perfil(1);
  fontepref_iniciar();
  n = listaDoEpisodio(v, 1, 1);
  stream_definir_lista(v, n);
  auto1 = stream_automatico();
  CONFERE(auto1 == 0, "sem preferencia, o automatico segue a pontuacao (4K DV MP4): %d", auto1);
  CONFERE(fontepref_escolher("tt1000001:1:1") == -1,
          "sem preferencia, fontepref_escolher devolve -1");
  CONFERE(!fontepref_tem("tt1000001"), "sem preferencia, fontepref_tem e 0");

  // ------------------------------------------- 2. the remembered one is preferred afterwards
  // The person opens the sheet and picks the DUBBED one (index 3), which the score would never pick.
  CONFERE(fontepref_guardar("tt1000001:1:1", stream_item(3)) == 1,
          "a escolha manual e guardada");
  CONFERE(fontepref_tem("tt1000001:1:9"),
          "a preferencia e do TITULO: qualquer episodio dele a encontra");

  // EPISODIO SEGUINTE: outra lista, outras urls, outros nomes de arquivo.
  n = listaDoEpisodio(v, 2, 1);
  stream_definir_lista(v, n);
  k = fontepref_escolher("tt1000001:1:2");
  CONFERE(k == 3, "no episodio seguinte a lembrada e reencontrada (%d)", k);
  CONFERE(k != stream_automatico(),
          "e ela NAO e a que a pontuacao escolheria (%d)", stream_automatico());
  CONFERE(strstr(stream_item(k)->url, "/dub/") != NULL,
          "e a fonte reencontrada e mesmo a dublada: %s", stream_item(k)->url);

  // SAME PROVIDER, OTHER AUDIO, DOES NOT SERVE. Source 1 is also "Torrentio 1080p"; matching only by provider would return the subtitled one, which is the complaint of issue #56, not its solution.
  CONFERE(k != 1, "casar por provedor sozinho nao pode devolver a legendada");

  // ---------------------------- 2b. SAME BRAND AND ONE MORE: still the same
  // The next episode comes as "BR DUB 5.1 Dual" from the same addon: today's track ("BR+DUAL+DUB") CONTAINS the remembered one ("BR+DUB"). Matching here is what stops the sheet from reopening on Resume with "escolher a fonte" enabled (rawldon, #72).
  n = listaDoEpisodio(v, 2, 1);
  snprintf(v[3].descricao, sizeof v[3].descricao,
           "Serie.S01E02.1080p.DUBLADO.DUAL.mkv\n\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7 Dublado Dual Audio");
  stream_definir_lista(v, n);
  k = fontepref_escolher("tt1000001:1:2");
  CONFERE(k == 3, "trilha de hoje que contem a lembrada casa (%d)", k);
  // AND WITH ONE BRAND LESS, NO: "Dual Audio" alone does not promise the DUB.
  n = listaDoEpisodio(v, 2, 1);
  snprintf(v[3].descricao, sizeof v[3].descricao, "Serie.S01E02.1080p.DUAL.mkv\nDual Audio");
  stream_definir_lista(v, n);
  k = fontepref_escolher("tt1000001:1:2");
  CONFERE(k == -1, "trilha de hoje sem a marca lembrada nao casa (%d)", k);

  // ------------------------------------------ 3. a lembrada sumiu: cai calado
  n = listaDoEpisodio(v, 3, 0);
  stream_definir_lista(v, n);
  CONFERE(fontepref_escolher("tt1000001:1:3") == -1,
          "fonte lembrada que nao existe mais devolve -1");
  CONFERE(stream_automatico() == 0,
          "e o automatico continua respondendo (%d)", stream_automatico());
  CONFERE(fontepref_tem("tt1000001"),
          "a preferencia NAO e apagada so porque faltou hoje");

  // ---------------------------------------------- 4. sobrevive ao arranque
  CONFERE(arquivoExiste(dir, "fontepref-p1.txt"),
          "o arquivo do perfil 1 esta em NUVIO_DADOS");
  reiniciar();
  n = listaDoEpisodio(v, 4, 1);
  stream_definir_lista(v, n);
  k = fontepref_escolher("tt1000001:1:4");
  CONFERE(k == 3, "depois de reiniciar, a escolha volta do disco (%d)", k);
  { const FontePref *f = fontepref_do_titulo("tt1000001");
    CONFERE(f && !strcmp(f->provedor, "Torrentio"), "provedor lido do disco");
    CONFERE(f && !strcmp(f->trilha, "BR+DUB"), "trilha lida do disco: \"%s\"",
            f ? f->trilha : "(nulo)");
    // The Torrentio label carries a real \n. If it were stored raw, the file line would become two lines and the next read would lose the table.
    CONFERE(f && !strchr(f->rotulo, '\n'), "o rotulo gravado nao tem quebra de linha"); }

  // -------------------------------------------- 5. outro perfil nao herda
  fontepref_definir_perfil(2);
  CONFERE(!fontepref_tem("tt1000001"), "o perfil 2 nao herda a escolha do perfil 1");
  CONFERE(fontepref_escolher("tt1000001:1:4") == -1,
          "e por isso o perfil 2 segue o automatico");
  // Profile 2 picks ANOTHER source on the SAME title.
  CONFERE(fontepref_guardar("tt1000001", stream_item(2)) == 1,
          "o perfil 2 guarda a escolha dele");
  k = fontepref_escolher("tt1000001");
  CONFERE(k == 2, "e reencontra a dele, nao a do perfil 1 (%d)", k);
  CONFERE(arquivoExiste(dir, "fontepref-p2.txt"), "o perfil 2 tem arquivo proprio");

  fontepref_definir_perfil(1);
  k = fontepref_escolher("tt1000001");
  CONFERE(k == 3, "de volta ao perfil 1, a escolha dele esta intacta (%d)", k);

  // ------------------------------------------------- 6. the preferred index
  // stream_preferir stores an INDEX INTO THE CURRENT LIST. A new list has to reset it: the same index would point to another source in the next episode.
  stream_preferir(k);
  CONFERE(stream_preferida() == k, "stream_preferir guarda o indice");
  n = listaDoEpisodio(v, 5, 1);
  stream_definir_lista(v, n);
  CONFERE(stream_preferida() == -1, "lista nova zera o indice preferido");
  stream_preferir(99);
  CONFERE(stream_preferida() == -1, "indice fora da lista e recusado");

  // ------------------------------- 7. equal bingeGroup beats the heuristic
  // LAYER 1. The person picks a source that declares a bingeGroup; in the next episode the SAME source arrives from another provider in the addon registry and WITH no language tag at all in the text. The audio heuristic would have no way to find it again. The bingeGroup can.
  fontepref_definir_perfil(3);
  fonte(&v[0], "Torrentio", "Torrentio\n4k", "Serie.S02E01.2160p.WEB-DL.DV.mp4",
        "https://exemplo.invalido/4k/1.mp4", 2160, 1, 1);
  fonteBinge(&v[1], "Torrentio", "Torrentio\n1080p",
             "Serie.S02E01.1080p.LEGENDADO.mkv\nEnglish",
             "https://exemplo.invalido/en/1.mkv", 1080, "torrentio|1080p|leg");
  fonteBinge(&v[2], "Torrentio", "Torrentio\n1080p",
             "Serie.S02E01.1080p.DUBLADO.mkv\n\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7 Dublado",
             "https://exemplo.invalido/dub/1.mkv", 1080, "torrentio|1080p|dub");
  stream_definir_lista(v, 3);
  CONFERE(stream_automatico() == 0, "a pontuacao ainda escolheria a 4K (%d)",
          stream_automatico());
  CONFERE(fontepref_guardar("tt1000003:2:1", stream_item(2)) == 1,
          "a escolha com bingeGroup e guardada");
  { const FontePref *f = fontepref_do_titulo("tt1000003");
    CONFERE(f && !strcmp(f->bingeGroup, "torrentio|1080p|dub"),
            "e o bingeGroup foi junto: \"%s\"", f ? f->bingeGroup : "(nulo)"); }

  // NEXT EPISODE. The remembered source now comes from ANOTHER provider and with no language word at all: only the bingeGroup identifies it.
  fonte(&v[0], "Torrentio", "Torrentio\n4k", "Serie.S02E02.2160p.WEB-DL.DV.mp4",
        "https://exemplo.invalido/4k/2.mp4", 2160, 1, 1);
  fonteBinge(&v[1], "Outro Addon", "Outro Addon 1080p", "Serie.S02E02.1080p.mkv",
             "https://exemplo.invalido/binge/2.mkv", 1080, "torrentio|1080p|dub");
  fonteBinge(&v[2], "Torrentio", "Torrentio\n1080p",
             "Serie.S02E02.1080p.LEGENDADO.mkv\nEnglish",
             "https://exemplo.invalido/en/2.mkv", 1080, "torrentio|1080p|leg");
  stream_definir_lista(v, 3);
  { const FontePref *f = fontepref_do_titulo("tt1000003");
    CONFERE(f && porTrilha(f) == -1,
            "a heuristica de audio SOZINHA nao acharia nada hoje (%d)",
            f ? porTrilha(f) : -2); }
  k = fontepref_escolher("tt1000003:2:2");
  CONFERE(k == 1, "o bingeGroup reencontra a fonte mesmo assim (%d)", k);
  CONFERE(k >= 0 && strstr(stream_item(k)->url, "/binge/") != NULL,
          "e e mesmo a fonte declarada pelo addon: %s",
          k >= 0 ? stream_item(k)->url : "(nenhuma)");
  CONFERE(k != stream_automatico(), "e nao e a que a pontuacao escolheria (%d)",
          stream_automatico());

  // THE NEW FIELD HAS TO SURVIVE THE DISK. It was added at the END of the line, and an extra column is only worth something if it comes back whole after the TV is switched off.
  reiniciar();
  { const FontePref *f = fontepref_do_titulo("tt1000003");
    CONFERE(f && !strcmp(f->bingeGroup, "torrentio|1080p|dub"),
            "o bingeGroup volta do disco: \"%s\"", f ? f->bingeGroup : "(nulo)");
    CONFERE(f && !strcmp(f->trilha, "BR+DUB"),
            "e a trilha ao lado dele nao se deslocou: \"%s\"", f ? f->trilha : "(nulo)");
    CONFERE(f && !strchr(f->rotulo, '\t'),
            "e o rotulo, agora separado por TAB, continua inteiro: \"%s\"",
            f ? f->rotulo : "(nulo)"); }
  k = fontepref_escolher("tt1000003:2:2");
  CONFERE(k == 1, "e depois do arranque frio o bingeGroup ainda casa (%d)", k);

  // FILE FROM 1.0.55, with SIX fields and without the new column. It has to be read whole: if the bingeGroup had come BEFORE the label, this line's label would land inside the bingeGroup and match nothing.
  { char c[700];
    FILE *g;
    snprintf(c, sizeof c, "%s/fontepref-p5.txt", dir);
    g = fopen(c, "wb");
    if (g) {
      fprintf(g, "# nuvio fontes v1\n");
      fprintf(g, "tt1000005\t%lld\t1080\tBR+DUB\tTorrentio\tTorrentio 1080p\n",
              (long long)time(NULL));
      fclose(g);
    }
    CONFERE(g != NULL, "o arquivo de seis campos da 1.0.55 foi escrito");
    fontepref_definir_perfil(5);
    { const FontePref *f = fontepref_do_titulo("tt1000005");
      CONFERE(f && !strcmp(f->provedor, "Torrentio"),
              "arquivo velho: provedor lido \"%s\"", f ? f->provedor : "(nulo)");
      CONFERE(f && !strcmp(f->trilha, "BR+DUB"),
              "arquivo velho: trilha lida \"%s\"", f ? f->trilha : "(nulo)");
      CONFERE(f && !strcmp(f->rotulo, "Torrentio 1080p"),
              "arquivo velho: o ROTULO nao caiu na coluna nova \"%s\"",
              f ? f->rotulo : "(nulo)");
      CONFERE(f && !f->bingeGroup[0],
              "arquivo velho: bingeGroup vazio, que e a verdade \"%s\"",
              f ? f->bingeGroup : "(nulo)"); } }
  fontepref_definir_perfil(3);

  // ------------------------- 8. bingeGroup that changed falls to the heuristic
  // The addon changed its grouping label (new version, another debrid service) without changing source. Layer 1 misses the target, and layer 2 (the audio signature from 1.0.55) has to catch it.
  fonte(&v[0], "Torrentio", "Torrentio\n4k", "Serie.S02E03.2160p.WEB-DL.DV.mp4",
        "https://exemplo.invalido/4k/3.mp4", 2160, 1, 1);
  fonteBinge(&v[1], "Torrentio", "Torrentio\n1080p",
             "Serie.S02E03.1080p.DUBLADO.mkv\n\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7 Dublado",
             "https://exemplo.invalido/dub/3.mkv", 1080, "torrentio|1080p|dub|v2");
  fonteBinge(&v[2], "Torrentio", "Torrentio\n1080p",
             "Serie.S02E03.1080p.LEGENDADO.mkv\nEnglish",
             "https://exemplo.invalido/en/3.mkv", 1080, "torrentio|1080p|leg");
  stream_definir_lista(v, 3);
  { const FontePref *f = fontepref_do_titulo("tt1000003");
    CONFERE(f && porBinge(f) == -1,
            "nenhum bingeGroup de hoje casa com o guardado (%d)",
            f ? porBinge(f) : -2); }
  k = fontepref_escolher("tt1000003:2:3");
  CONFERE(k == 1, "e a assinatura de audio reencontra a dublada mesmo assim (%d)", k);
  CONFERE(k >= 0 && strstr(stream_item(k)->url, "/dub/") != NULL,
          "e e mesmo a dublada: %s", k >= 0 ? stream_item(k)->url : "(nenhuma)");

  // -------------------- 9. list without the field behaves as in 1.0.55
  // A saved preference for a source WITHOUT bingeGroup, list WITHOUT bingeGroup: layer 1 has to stay inert and the result has to be exactly that of the previous version.
  fontepref_definir_perfil(4);
  n = listaDoEpisodio(v, 8, 1);
  stream_definir_lista(v, n);
  CONFERE(fontepref_guardar("tt1000004:1:8", stream_item(3)) == 1,
          "o perfil 4 guarda a dublada de uma lista sem bingeGroup");
  { const FontePref *f = fontepref_do_titulo("tt1000004");
    CONFERE(f && !f->bingeGroup[0],
            "e o bingeGroup guardado fica vazio: \"%s\"", f ? f->bingeGroup : "(nulo)"); }
  n = listaDoEpisodio(v, 9, 1);
  stream_definir_lista(v, n);
  { const FontePref *f = fontepref_do_titulo("tt1000004");
    CONFERE(f && porBinge(f) == -1, "a camada 1 fica inerte sem o campo (%d)",
            f ? porBinge(f) : -2); }
  k = fontepref_escolher("tt1000004:1:9");
  CONFERE(k == 3, "e o resultado e o mesmo da 1.0.55 (%d)", k);

  // ----------------------------------------- 10. expired preference
  // The deadline is in FONTEPREF_VALIDADE_S. Here the clock does not move: what is changed is the line's timestamp, which is the same effect seen backwards.
  { int idx = achar("tt1000004");
    long long agora = (long long)time(NULL);
    CONFERE(idx >= 0, "a linha do tt1000004 esta na tabela (%d)", idx);

    // AT THE LIMIT IT STILL HOLDS. `>` and not `>=` in venceu(): a day short of the deadline must not expire.
    tabela[idx].quandoS = agora - FONTEPREF_VALIDADE_S;
    CONFERE(fontepref_tem("tt1000004"), "exatamente no prazo ainda vale");

    tabela[idx].quandoS = agora - FONTEPREF_VALIDADE_S - 24 * 3600;
    CONFERE(fontepref_do_titulo("tt1000004") == NULL,
            "um dia depois do prazo a preferencia some");
    // ISSUE #57 FROM THE OTHER SIDE: it is fontepref_tem that decides whether detail.c plays directly or opens the sheet. Once expired, it has to ask again.
    CONFERE(!fontepref_tem("tt1000004"), "e fontepref_tem volta a ser 0");
    CONFERE(fontepref_escolher("tt1000004:1:9") == -1,
            "vencida, fontepref_escolher devolve -1");
    CONFERE(stream_automatico() == 0, "e o automatico assume (%d)", stream_automatico());

    // THE LINE WAS NOT DELETED. Reading does not write; it dies on the next choice, or as the oldest one when the table fills.
    CONFERE(achar("tt1000004") == idx, "mas a linha continua no arquivo (%d)",
            achar("tt1000004"));

    // CLOCK BACKWARDS. This TV starts before the network comes up, and then everything that was recorded looks to be in the future. That must NOT expire anything, and it is the point where this file diverges from the web app on purpose.
    tabela[idx].quandoS = agora + 30LL * 24 * 3600;
    CONFERE(fontepref_tem("tt1000004"), "carimbo no futuro nao expira (relogio da TV)");

    // NO TIMESTAMP means forever: a line from an old file, or one that failed. Expiring for lack of a date would erase everyone's choice on the first update.
    tabela[idx].quandoS = 0;
    CONFERE(fontepref_tem("tt1000004"), "linha sem carimbo nao expira");

    // CHOOSING AGAIN RESTAMPS. Without the exception in venceu() in fontepref_guardar, the same choice would be refused for being equal, and the line would stay expired forever.
    tabela[idx].quandoS = agora - FONTEPREF_VALIDADE_S - 24 * 3600;
    CONFERE(fontepref_guardar("tt1000004:1:9", stream_item(3)) == 1,
            "escolher de novo a MESMA fonte recarimba a linha vencida");
    CONFERE(fontepref_tem("tt1000004"), "e ela volta a valer");
    k = fontepref_escolher("tt1000004:1:9");
    CONFERE(k == 3, "e volta a ser reencontrada (%d)", k); }

  fontepref_definir_perfil(1);

  // ------------------------------------------------------- 11. sair da conta
  fontepref_esquecer();
  CONFERE(!arquivoExiste(dir, "fontepref-p1.txt"), "sair da conta apaga o perfil 1");
  CONFERE(!arquivoExiste(dir, "fontepref-p2.txt"), "sair da conta apaga o perfil 2");
  CONFERE(!arquivoExiste(dir, "fontepref-p3.txt"), "e o perfil 3 tambem");
  CONFERE(!arquivoExiste(dir, "fontepref-p4.txt"), "e o perfil 4 tambem");
  CONFERE(!arquivoExiste(dir, "fontepref-p5.txt"), "e o arquivo velho do perfil 5");
  CONFERE(!fontepref_tem("tt1000001"), "e a tabela em memoria fica vazia");
  CONFERE(fontepref_escolher("tt1000001") == -1, "depois de sair, tudo volta ao automatico");

  printf(falhas ? "fontepref: %d falha(s)\n" : "fontepref: tudo ok\n", falhas);
  return falhas ? 1 : 0;
}
