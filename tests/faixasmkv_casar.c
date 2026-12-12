// See tests/faixasmkv_casar.sh. Audio: the TV lists FEWER tracks than the file
// (it hides DTS/TrueHD it cannot decode); the label of the MKV header has to reach the right
// track, and only that one.
#include "../src/faixasmkv.h"
#include "../src/linguas.h"
#include <stdio.h>
#include <string.h>

const char *i18n(const char *s) { return s; }

static int falhas;
static void ok(int c, const char *o, const char *v) {
  printf("  %-60s %s  [%s]\n", o, c ? "ok" : "FALHOU", v ? v : "");
  if (!c) falhas++;
}
static void mkv(MkvFaixa *m, int tipo, const char *codec, const char *idioma, const char *nome, int canais) {
  memset(m, 0, sizeof *m);
  m->tipo = tipo;
  snprintf(m->codec, sizeof m->codec, "%s", codec);
  snprintf(m->idioma, sizeof m->idioma, "%s", idioma);
  snprintf(m->nome, sizeof m->nome, "%s", nome);
  m->canais = canais;
}
// Like nv_tpk_video_faixa: only the player's language; no codec or channels.
static void tv(VideoFaixa *f, int numero, const char *idioma) {
  memset(f, 0, sizeof *f);
  f->numero = numero; f->ordinalMkv = -1;
  snprintf(f->idioma, sizeof f->idioma, "%s", idioma);
  snprintf(f->rotulo, sizeof f->rotulo, "TV%d", numero + 1);
}

int main(void) {
  MkvFaixa fx[8];
  VideoFaixa a[4];

  // 1) MKV [DTS eng 5.1, AC3 por 5.1], TV lista 1 [por]: a portuguesa ganha o rotulo do arquivo.
  mkv(&fx[0], 1, "V_MPEG4/ISO/AVC", "", "", 0);
  mkv(&fx[1], 2, "A_DTS", "eng", "", 6);
  mkv(&fx[2], 2, "A_AC3", "por", "", 6);
  tv(&a[0], 0, "por");
  faixasmkv_aplicar(a, 1, NULL, 0, fx, 3);
  ok(strstr(a[0].rotulo, "AC3") && strstr(a[0].rotulo, "5.1") && !strstr(a[0].rotulo, "TV1"),
     "DTS eng + AC3 por, TV [por]: rotulo do MKV", a[0].rotulo);
  ok(!strcmp(a[0].codec, "A_AC3") && a[0].canais == 6, "codec e canais vem do arquivo", a[0].codec);

  // The same with the "pt" that the Samsung player delivers.
  tv(&a[0], 0, "pt");
  faixasmkv_aplicar(a, 1, NULL, 0, fx, 3);
  ok(strstr(a[0].rotulo, "AC3") != NULL, "TV diz \"pt\", arquivo \"por\"", a[0].rotulo);

  // Escondida no meio: [DTS eng, AC3 por, AAC jpn], TV [por, jpn].
  mkv(&fx[3], 2, "A_AAC", "jpn", "Dub", 2);
  tv(&a[0], 0, "por"); tv(&a[1], 1, "ja");
  faixasmkv_aplicar(a, 2, NULL, 0, fx, 4);
  ok(strstr(a[0].rotulo, "AC3") && strstr(a[1].rotulo, "Dub") && strstr(a[1].rotulo, "2.0"),
     "escondida na frente, 2 de 3: cada uma no seu", a[1].rotulo);

  // 2) Ambiguous: two tracks in the file for one the TV lists: it does not guess.
  mkv(&fx[1], 2, "A_DTS", "eng", "", 6);
  mkv(&fx[2], 2, "A_AC3", "por", "", 6);
  mkv(&fx[3], 2, "A_AC3", "por", "Comentarios", 2);
  tv(&a[0], 0, "por");
  faixasmkv_aplicar(a, 1, NULL, 0, fx, 4);
  ok(!strcmp(a[0].rotulo, "TV1") && !a[0].codec[0], "duas por candidatas: fica o rotulo da TV", a[0].rotulo);

  // Ambiguous because of the TV's empty language (QE65Q80A log: audio with no language).
  tv(&a[0], 0, "");
  faixasmkv_aplicar(a, 1, NULL, 0, fx, 4);
  ok(!strcmp(a[0].rotulo, "TV1"), "TV sem idioma, 3 candidatas: fica o da TV", a[0].rotulo);

  // Tie-break by order only when it is unambiguous: TV [por, por], file [DTS eng, AC3 por, AC3 por].
  tv(&a[0], 0, "por"); tv(&a[1], 1, "por");
  faixasmkv_aplicar(a, 2, NULL, 0, fx, 4);
  ok(strstr(a[0].rotulo, "5.1") && strstr(a[1].rotulo, "Comentarios"),
     "TV [por,por] e arquivo com 2 por: pela ordem", a[1].rotulo);

  // No matching track: everything as it came.
  tv(&a[0], 0, "fr");
  faixasmkv_aplicar(a, 1, NULL, 0, fx, 4);
  ok(!strcmp(a[0].rotulo, "TV1"), "idioma que o arquivo nao tem: fica o da TV", a[0].rotulo);

  // Two from the TV compete for the only por in the file: neither is picked (no way to know which).
  mkv(&fx[1], 2, "A_DTS", "eng", "", 6);
  mkv(&fx[2], 2, "A_AC3", "por", "", 6);
  mkv(&fx[3], 2, "A_AC3", "eng", "", 6);
  tv(&a[0], 0, "por"); tv(&a[1], 1, "pt");
  faixasmkv_aplicar(a, 2, NULL, 0, fx, 4);
  ok(!strcmp(a[0].rotulo, "TV1") && !strcmp(a[1].rotulo, "TV2"),
     "TV [por, pt] e um so por no arquivo: nenhuma leva", a[0].rotulo);

  // 3) Equal count: ordinal, as always (the TV does not decide, the file does).
  mkv(&fx[1], 2, "A_EAC3", "eng", "", 6);
  mkv(&fx[2], 2, "A_AC3", "por", "", 2);
  tv(&a[0], 0, "por"); tv(&a[1], 1, "en");   // a ordem do player manda: a[0] <- fx[1]
  faixasmkv_aplicar(a, 2, NULL, 0, fx, 3);
  ok(strstr(a[0].rotulo, "E-AC3") && strstr(a[1].rotulo, "AC3") && !strstr(a[1].rotulo, "E-AC3"),
     "contagem igual: ordinal, inalterado", a[0].rotulo);

  // #421: player 29 / file 37. A unique Arabic should gain its codec and ordinal;
  // an English with SDH hidden and an ambiguous regional Portuguese are not guessed.
  mkv(&fx[0], 17, "S_TEXT/UTF8", "en", "", 0);
  mkv(&fx[1], 17, "S_TEXT/UTF8", "en", "SDH", 0);
  mkv(&fx[2], 17, "S_TEXT/UTF8", "ar", "Arabic", 0);
  mkv(&fx[3], 17, "S_TEXT/UTF8", "ca", "", 0);
  tv(&a[0], 0, "en"); tv(&a[1], 1, "ara");
  faixasmkv_aplicar(NULL, 0, a, 2, fx, 4);
  ok(a[1].ordinalMkv == 2 && !strcmp(a[1].codec, "S_TEXT/UTF8"),
     "#421 Arabic unico: ordinal 2 do arquivo, mesmo com lista menor", a[1].codec);
  ok(a[0].ordinalMkv == -1 && !a[0].codec[0], "English/SDH ambiguo continua na TV", a[0].codec);
  tv(&a[0], 0, ""); tv(&a[1], 1, "ar"); tv(&a[2], 2, "ara");
  faixasmkv_aplicar(NULL, 0, a, 3, fx, 4);
  ok(a[0].ordinalMkv == -1 && a[1].ordinalMkv == -1 && a[2].ordinalMkv == -1,
     "sem idioma ou duas TV disputando Arabic: nao casa", "");

  // Second probe: a PGS already attached (number < 0) does not count in the player's count.
  // Two text subtitles in the same language: the ordinal only closes without the image lines.
  {
    VideoFaixa leg[4];
    mkv(&fx[0], 17, "S_HDMV/PGS", "eng", "", 0);
    mkv(&fx[1], 17, "S_TEXT/UTF8", "eng", "Full", 0);
    mkv(&fx[2], 17, "S_TEXT/UTF8", "eng", "SDH", 0);
    tv(&leg[0], 0, "eng"); tv(&leg[1], 1, "eng");
    faixasmkv_aplicar(NULL, 0, leg, 2, fx, 3);
    ok(leg[0].ordinalMkv == 1 && leg[1].ordinalMkv == 2 &&
       !strcmp(leg[0].codec, "S_TEXT/UTF8") && !strcmp(leg[1].codec, "S_TEXT/UTF8"),
       "1a sonda: duas eng de texto, ordinal pulando a PGS", leg[0].codec);
    leg[2].numero = -1; leg[2].ordinalMkv = 0;
    snprintf(leg[2].codec, sizeof leg[2].codec, "S_HDMV/PGS");
    faixasmkv_aplicar(NULL, 0, leg, 3, fx, 3);
    ok(leg[0].ordinalMkv == 1 && leg[1].ordinalMkv == 2 &&
       !strcmp(leg[0].codec, "S_TEXT/UTF8") && !strcmp(leg[1].codec, "S_TEXT/UTF8"),
       "2a sonda com PGS anexada: texto continua casado", leg[0].codec);
    ok(leg[2].ordinalMkv == 0 && !strcmp(leg[2].codec, "S_HDMV/PGS"),
       "2a sonda nao reescreve a linha de imagem", leg[2].codec);
    // Single language, with the PGS already attached and the same language as the text track.
    mkv(&fx[0], 17, "S_HDMV/PGS", "por", "", 0);
    mkv(&fx[1], 17, "S_TEXT/UTF8", "por", "", 0);
    tv(&leg[0], 0, "por");
    leg[1].numero = -1; leg[1].ordinalMkv = 0;
    snprintf(leg[1].codec, sizeof leg[1].codec, "S_HDMV/PGS");
    leg[1].idioma[0] = 0;
    faixasmkv_aplicar(NULL, 0, leg, 2, fx, 2);
    ok(leg[0].ordinalMkv == 1 && !strcmp(leg[0].codec, "S_TEXT/UTF8"),
       "2a sonda: idioma unico nao conta a PGS anexada", leg[0].codec);
  }

  printf("[faixasmkv_idiomas_coerentes] SEM_IMAGEM nao pode contradizer o idioma\n");
  {
    MkvFaixa fx2[2]; VideoFaixa lv[2]; int idx[2] = { 0, 1 };
    mkv(&fx2[0], 17, "S_TEXT/ASS", "eng", "", 0);
    mkv(&fx2[1], 17, "S_TEXT/ASS", "por", "", 0);
    tv(&lv[0], 0, "en"); tv(&lv[1], 1, "pt");
    ok(faixasmkv_idiomas_coerentes(lv, 2, fx2, idx), "idiomas iguais (en/eng, pt/por): coerente", "");
    tv(&lv[1], 1, "es");
    ok(!faixasmkv_idiomas_coerentes(lv, 2, fx2, idx), "TV diz es, arquivo diz por: incoerente", "");
    tv(&lv[1], 1, "");
    ok(faixasmkv_idiomas_coerentes(lv, 2, fx2, idx), "TV sem idioma (LG): nao contradiz", "");
    idx[1] = -1; tv(&lv[1], 1, "es");
    ok(faixasmkv_idiomas_coerentes(lv, 2, fx2, idx), "faixa sem par: ignorada", "");
  }

  printf(falhas ? "faixasmkv_casar: %d FALHA(S)\n" : "faixasmkv_casar: tudo ok\n", falhas);
  return falhas != 0;
}
