// THE FONT THE AUTOMATIC PICK CHOSE IS ALSO REMEMBERED (2.0.4, issue #310).
//
// Whoever never opens the font sheet had no preference recorded, and the next episode (by hand or via "proximo") fell to the scoring, which can change between releases. Now the bingeGroup of the source that the AUTOMATIC pick chose and PLAYED is kept, in a table and a file SEPARATE from the manual choice:
//   - the manual one always wins and is never weakened;
//   - fontepref_tem / fontepref_do_titulo remain manual-only (they decide whether the sheet opens and whether "Retomar" plays directly);
//   - without a bingeGroup nothing is stored; the resolution band is never lowered.
// Same harness as tests/fontepref.c (temporary NUVIO_DADOS).
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "../src/fontepref.c"

#include "dados.h"

static int falhas;
#define CONFERE(cond, ...) do { \
    if (cond) { printf("ok    "); } else { printf("FALHA "); falhas++; } \
    printf(__VA_ARGS__); printf("\n"); } while (0)

static void fonteB(Stream *s, const char *prov, const char *rot, const char *url,
                   int altura, int mp4, const char *binge) {
  memset(s, 0, sizeof *s);
  snprintf(s->provedor, sizeof s->provedor, "%s", prov);
  snprintf(s->rotulo, sizeof s->rotulo, "%s", rot);
  snprintf(s->descricao, sizeof s->descricao, "Serie.S01.%dp", altura);
  snprintf(s->url, sizeof s->url, "%s", url);
  s->altura = altura;
  s->mp4 = mp4;
  snprintf(s->bingeGroup, sizeof s->bingeGroup, "%s", binge);
}

// [0] 1080p MP4 with no group (the one the scoring picks), [1] 1080p of group X, [2] 1080p of group Y, all in the same band.
static int lista(Stream *v, int ep) {
  char u[100];
  snprintf(u, sizeof u, "https://exemplo.invalido/a/%d.mp4", ep);
  fonteB(&v[0], "Torrentio", "Torrentio\n1080p", u, 1080, 1, "");
  snprintf(u, sizeof u, "https://exemplo.invalido/x/%d.mp4", ep);
  fonteB(&v[1], "Outro Addon", "Outro 1080p", u, 1080, 1, "addon|grupoX");
  snprintf(u, sizeof u, "https://exemplo.invalido/y/%d.mp4", ep);
  fonteB(&v[2], "Terceiro", "Terceiro 1080p", u, 1080, 1, "addon|grupoY");
  return 3;
}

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
  Stream v[4], tocou;
  int n, k;

  if (!dir || !dir[0]) { printf("fontepref_auto: NUVIO_DADOS ausente; recusando\n"); return 2; }
  dados_iniciar(dir);
  if (strcmp(dados_dir(), dir)) { printf("fontepref_auto: dados_dir diverge; recusando\n"); return 2; }

  // ---- 1. auto played X on S1E1 -> S1E2 prefers X over the best-ranked non-X
  fontepref_definir_perfil(1);
  n = lista(v, 1);
  stream_definir_lista(v, n);
  CONFERE(stream_automatico() == 0, "a pontuacao escolheria a sem grupo (%d)", stream_automatico());
  tocou = v[1];
  CONFERE(fontepref_auto_guardar("tt3000001:1:1", &tocou) == 1, "S1E1: grupo X do automatico guardado");
  n = lista(v, 2);
  stream_definir_lista(v, n);
  CONFERE(stream_automatico() == 0, "no S1E2 a pontuacao ainda poria a sem grupo na frente");
  k = fontepref_escolher("tt3000001:1:2");
  CONFERE(k == 1, "S1E2 (a mao ou proximo): o grupo X e o preferido (%d)", k);

  // ---- 4. the automatic one is NOT a choice by the person
  CONFERE(!fontepref_tem("tt3000001"), "fontepref_tem continua falso: a folha nao some");
  CONFERE(fontepref_do_titulo("tt3000001") == NULL, "fontepref_do_titulo e so da manual");
  CONFERE(fontepref_escolher_manual("tt3000001:1:2") == -1,
          "a leitura so-manual (folha, 'escolher ao reproduzir') nao a enxerga");
  CONFERE(!arquivoExiste(dir, "fontepref-p1.txt"), "o arquivo da manual nem foi criado");

  // ---- one without a bingeGroup is also stored (16/10): it matches by provider + audio, like a manual choice.
  CONFERE(fontepref_auto_guardar("tt3000002:1:1", &v[0]) == 1, "fonte sem bingeGroup: guardada");
  CONFERE(fontepref_escolher("tt3000002:1:2") == 0, "e o episodio seguinte vai no mesmo provedor e audio");

  // ---- outra serie / outro perfil nao herdam
  CONFERE(fontepref_escolher("tt3000009:1:2") == -1, "outra serie nao herda");
  fontepref_definir_perfil(2);
  CONFERE(fontepref_escolher("tt3000001:1:2") == -1, "outro perfil nao herda");
  fontepref_definir_perfil(1);

  // ---- sobrevive ao arranque; arquivo proprio
  CONFERE(arquivoExiste(dir, "fontepref-auto-p1.txt"), "arquivo proprio da automatica");
  nTab = 0; carregado = 0;
  k = fontepref_escolher("tt3000001:1:3");
  CONFERE(k == 1, "depois do arranque frio o grupo X continua valendo (%d)", k);

  // ---- group missing from the list: it falls silently and does NOT erase the memory
  stream_definir_lista(v, 1);   // only the one without a group
  CONFERE(fontepref_escolher("tt3000001:1:4") == -1, "grupo ausente: segue a pontuacao, calado");
  n = lista(v, 5);
  stream_definir_lista(v, n);
  CONFERE(fontepref_escolher("tt3000001:1:5") == 1, "um episodio sem o grupo nao apagou a memoria");

  // ---- another group that PLAYED replaces it (the last release that worked)
  tocou = v[2];
  CONFERE(fontepref_auto_guardar("tt3000001:1:5", &tocou) == 1, "outro grupo tocou: substitui");
  CONFERE(fontepref_escolher("tt3000001:1:6") == 2, "e agora o Y e o preferido");

  // ---- 2. a manual vence e nao e sobrescrita
  fontepref_definir_perfil(3);
  n = lista(v, 1);
  stream_definir_lista(v, n);
  CONFERE(fontepref_guardar("tt3000003:1:1", &v[2]) == 1, "manual: Y escolhido na folha");
  tocou = v[1];
  CONFERE(fontepref_auto_guardar("tt3000003:1:1", &tocou) == 0, "automatico tocou X: nao grava com manual");
  n = lista(v, 2);
  stream_definir_lista(v, n);
  CONFERE(fontepref_escolher("tt3000003:1:2") == 2, "e a manual Y ainda vence");
  CONFERE(fontepref_do_titulo("tt3000003") && !strcmp(fontepref_do_titulo("tt3000003")->bingeGroup, "addon|grupoY"),
          "a linha manual segue com o grupo Y");
  // automatica anterior + manual nova: a manual apaga a automatica
  fontepref_definir_perfil(4);
  CONFERE(fontepref_auto_guardar("tt3000004:1:1", &v[1]) == 1, "perfil 4: automatica X");
  CONFERE(fontepref_guardar("tt3000004:1:1", &v[2]) == 1, "e depois a pessoa escolhe Y");
  stream_definir_lista(v, n);
  CONFERE(fontepref_escolher("tt3000004:1:2") == 2, "a manual Y vence");
  { Stream so[1]; so[0] = v[0];
    stream_definir_lista(so, 1);
    CONFERE(fontepref_escolher("tt3000004:1:2") == -1, "e a automatica antiga nao ressurge por baixo"); }

  // ---- never lowers the band: group at 1080p, the scoring has 2160p
  fontepref_definir_perfil(5);
  n = lista(v, 1);
  stream_definir_lista(v, n);
  CONFERE(fontepref_auto_guardar("tt3000005:1:1", &v[1]) == 1, "perfil 5: automatica X");
  n = lista(v, 2);
  fonteB(&v[3], "Torrentio", "Torrentio\n4k", "https://exemplo.invalido/4k/2.mp4", 2160, 1, "");
  stream_definir_lista(v, 4);
  CONFERE(stream_automatico() == 3, "a pontuacao escolhe a 4K (%d)", stream_automatico());
  CONFERE(fontepref_escolher("tt3000005:1:2") == 1,
          "o grupo X (1080p) que ja tocou vence a 4K (16/10: qualidade nao tira a que tocou)");

  // ---- the LG's MP4 rule (2.0.3) stays ABOVE: a group in MKV does not beat the MP4 of the same band. Outside LG the rule does not exist and the group counts.
  fontepref_definir_perfil(7);
  n = lista(v, 1);
  stream_definir_lista(v, n);
  CONFERE(fontepref_auto_guardar("tt3000007:1:1", &v[1]) == 1, "perfil 7: automatica X");
  n = lista(v, 2);
  v[1].mp4 = 0; snprintf(v[1].url, sizeof v[1].url, "https://exemplo.invalido/x/2.mkv");
  stream_definir_lista(v, n);
  k = fontepref_escolher("tt3000007:1:2");
#if !defined(NV_ANDROID) && !defined(NV_TPK) && !defined(__EMSCRIPTEN__) && !defined(NV_LINUX_DESKTOP)
  CONFERE(k == -1, "LG: o grupo X em MKV nao passa na frente do MP4 da faixa (%d)", k);
#else
  CONFERE(k == 1, "fora da LG o grupo X em MKV vale (%d)", k);
#endif

  // ---- manual preferences file: has one more field, and old parsers degrade cleanly.
  // 7-field lines from 2.0.3 remain readable.
  fontepref_definir_perfil(6);
  n = lista(v, 1);
  stream_definir_lista(v, n);
  CONFERE(fontepref_guardar("tt3000006:1:1", &v[1]) == 1, "perfil 6: manual gravada");
  { char c[700]; char linha[600]; FILE *f; int campos = 0; char *p;
    snprintf(c, sizeof c, "%s/fontepref-p6.txt", dir);
    f = fopen(c, "rb");
    CONFERE(f != NULL, "arquivo da manual existe");
    if (f) {
      fgets(linha, sizeof linha, f);
      CONFERE(!strcmp(linha, "# nuvio fontes v1\n"), "cabecalho v1 intacto");
      fgets(linha, sizeof linha, f);
      for (p = linha; *p; p++) if (*p == '\t') campos++;
      CONFERE(campos == 9, "ten fields, tier (SeaDex/Remux T1) last (%d tabs)", campos);
      fclose(f); } }

  // ---- signing out of the account also erases the automatic one
  fontepref_esquecer();
  CONFERE(!arquivoExiste(dir, "fontepref-auto-p1.txt"), "sair da conta apaga a automatica");
  CONFERE(fontepref_escolher("tt3000001:1:2") == -1, "e a memoria some");

  printf(falhas ? "fontepref_auto: %d falha(s)\n" : "fontepref_auto: tudo ok\n", falhas);
  return falhas ? 1 : 0;
}
