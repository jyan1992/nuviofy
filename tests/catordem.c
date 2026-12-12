// Does the order of the home rows coming from the account arrive with the right direction?
//
// This test exists because EVERY defect in this area is silent. An order that is not
// applied does not raise an error: the person just thinks the TV ignores what they arranged
// in the web app. And the opposite defect is worse: applying the remote order RAW removes the
// catalogs that came to exist after it was saved, and the symptom
// measured on the OLED65C9 was `{"localItems":54,"remoteItems":43}` on every boot, with
// the home rewritten and invalidated without ever converging.
//
// The cases below are the contract of Annex C1, in the order it describes them.
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include "catordem.h"

static int falhas;

static void confere(const char *o_que, int obtido, int esperado) {
  int ok = obtido == esperado;
  printf("  %-56s %s (obtido %d, esperado %d)\n", o_que, ok ? "ok    " : "FALHOU",
         obtido, esperado);
  if (!ok) falhas++;
}

static void confereTexto(const char *o_que, const char *obtido, const char *esperado) {
  int ok = !strcmp(obtido, esperado);
  printf("  %-56s %s (obtido \"%s\", esperado \"%s\")\n", o_que,
         ok ? "ok    " : "FALHOU", obtido, esperado);
  if (!ok) falhas++;
}

// The union as the discovery applies it: local keys in the order they already had,
// returned in the final order. It writes the result as "a,b,c" so it can be compared at once:
// half a right order is not a right order.
static void unir(const char *const *locais, int n, char *dst, size_t tam) {
  int saida[16], q, i;
  size_t k = 0;
  q = catordem_unir(locais, n, saida, 16);
  dst[0] = 0;
  for (i = 0; i < q; i++)
    k += (size_t)snprintf(dst + k, tam - k, i ? ",%s" : "%s", locais[saida[i]]);
}

// #203: reader on another thread while catordem_ler rewrites. Each key read
// has to be whole (one of the two forms), never half of one and half of the other.
static volatile int rodando;
static volatile int corrompido;
static void *leitor(void *u) {
  (void)u;
  while (rodando) {
    int n = catordem_n(), i;
    for (i = 0; i < n; i++) {
      const char *c = catordem_chave(i);
      if (c[0] && strncmp(c, "aaa_movie_", 10) && strncmp(c, "bbb_movie_", 10)) corrompido = 1;
    }
  }
  return NULL;
}

int main(void) {
  char linha[400];

  // Three catalogs this device really has, in the order the addons
  // declared them. "cinemeta_movie_top" is the one the account does NOT know: it was
  // installed after the order had been saved.
  static const char *LOCAIS[3] = {
    "xperience_movie_foryou", "cinemeta_movie_top", "cinemeta_series_trending"
  };

  printf("formato moderno (items[]):\n");
  // `order` out of order in the array on purpose: what decides is the field, not
  // the position. And the `type` comes in UPPERCASE, which the web normalises.
  confere("resposta com ordem nova muda o estado", catordem_ler(
    "[{\"settings_json\":{\"items\":["
    "{\"addon_id\":\"cinemeta\",\"type\":\"SERIES\",\"catalog_id\":\"trending\",\"order\":1},"
    "{\"addon_id\":\"xperience\",\"type\":\"movie\",\"catalog_id\":\"foryou\",\"order\":0}"
    "]}}]"), 1);
  confere("duas chaves na ordem da conta", catordem_n(), 2);
  confereTexto("primeira", catordem_chave(0), "xperience_movie_foryou");
  confereTexto("segunda (type normalizado)", catordem_chave(1), "cinemeta_series_trending");

  printf("\nuniao, nao substituicao:\n");
  unir(LOCAIS, 3, linha, sizeof linha);
  confereTexto("remoto primeiro, local desconhecido no FIM", linha,
               "xperience_movie_foryou,cinemeta_series_trending,cinemeta_movie_top");

  printf("\nchave remota que nao existe local e ignorada:\n");
  {
    static const char *SO_UM[1] = { "cinemeta_series_trending" };
    unir(SO_UM, 1, linha, sizeof linha);
    confereTexto("nao inventa fileira que o aparelho nao tem", linha,
                 "cinemeta_series_trending");
  }

  printf("\n`enabled` ausente significa LIGADO:\n");
  catordem_esquecer();
  catordem_ler(
    "[{\"settings_json\":{\"items\":["
    "{\"addon_id\":\"cinemeta\",\"type\":\"movie\",\"catalog_id\":\"top\",\"order\":0},"
    "{\"addon_id\":\"xperience\",\"type\":\"movie\",\"catalog_id\":\"foryou\","
    "\"enabled\":false,\"order\":1}]}}]");
  confere("sem `enabled` fica visivel",
          catordem_oculta("cinemeta_movie_top", ""), 0);
  confere("`enabled:false` fica oculta",
          catordem_oculta("xperience_movie_foryou", ""), 1);

  printf("\ncolecao tem chave propria (collection_<id>):\n");
  catordem_esquecer();
  catordem_ler("[{\"settings_json\":{\"items\":["
               "{\"is_collection\":true,\"collection_id\":\"Awards\",\"order\":0},"
               "{\"is_collection\":true,\"order\":1}]}}]");
  confere("colecao sem id nao entra (nao tem identidade)", catordem_n(), 1);
  confereTexto("chave de colecao", catordem_chave(0), "collection_Awards");

  printf("\nformato legado (arrays de chaves soltas):\n");
  catordem_esquecer();
  // `home_catalog_order` is the SECOND name of the list: the first is not here, and
  // the reader has to fall to it instead of giving up. The DISABLE key is the
  // long one, with base and name: the same one the web saves from the settings screen.
  confere("blob legado e aceito", catordem_ler(
    "[{\"settings_json\":{"
    "\"home_catalog_order\":[\"cinemeta_series_trending\",\"xperience_movie_foryou\"],"
    "\"hidden_catalog_keys\":[\"https://x.tv/manifest.json_movie_foryou_For You\"]"
    "}}]"), 1);
  confere("duas chaves na ordem", catordem_n(), 2);
  unir(LOCAIS, 3, linha, sizeof linha);
  confereTexto("ordem legada aplicada, local novo no fim", linha,
               "cinemeta_series_trending,xperience_movie_foryou,cinemeta_movie_top");
  confere("oculta pela chave de DESATIVAR",
          catordem_oculta("xperience_movie_foryou",
                          "https://x.tv/manifest.json_movie_foryou_For You"), 1);
  confere("outra fileira segue visivel",
          catordem_oculta("cinemeta_movie_top", ""), 0);

  printf("\nresposta vazia NAO destroi a ordem local:\n");
  // The case that erases someone's home. A blob with no order at all means "the person
  // never configured it", not "the person erased everything".
  confere("blob sem ordem nao muda nada", catordem_ler("[{\"settings_json\":{}}]"), 0);
  confere("a ordem anterior continua de pe", catordem_n(), 2);
  confere("resposta vazia da RPC nao muda nada", catordem_ler("[]"), 0);
  confere("a ordem anterior continua de pe", catordem_n(), 2);
  unir(LOCAIS, 3, linha, sizeof linha);
  confereTexto("e continua sendo aplicada", linha,
               "cinemeta_series_trending,xperience_movie_foryou,cinemeta_movie_top");

  printf("\nmesma resposta duas vezes nao pede remontagem:\n");
  {
    static const char *BLOB =
      "[{\"settings_json\":{\"items\":["
      "{\"addon_id\":\"cinemeta\",\"type\":\"movie\",\"catalog_id\":\"top\",\"order\":0}]}}]";
    catordem_esquecer();
    confere("primeira leitura muda", catordem_ler(BLOB), 1);
    confere("segunda leitura nao muda", catordem_ler(BLOB), 0);
  }

  printf("\nbooleanos ausentes = \"mantem o local\":\n");
  catordem_esquecer();
  catordem_ler("[{\"settings_json\":{\"catalog_order_keys\":[\"a_movie_b\"]}}]");
  confere("hide_unreleased_content ausente", catordem_tem_ocultar_nao_lancados(), 0);
  confere("hide_catalog_underline ausente", catordem_tem_ocultar_sublinhado(), 0);
  catordem_esquecer();
  catordem_ler("[{\"settings_json\":{\"catalog_order_keys\":[\"a_movie_b\"],"
               "\"hide_unreleased_content\":true,\"hide_catalog_underline\":false}}]");
  confere("hide_unreleased_content presente", catordem_tem_ocultar_nao_lancados(), 1);
  confere("...e vale true",                   catordem_ocultar_nao_lancados(), 1);
  confere("hide_catalog_underline presente",  catordem_tem_ocultar_sublinhado(), 1);
  confere("...e vale false",                  catordem_ocultar_sublinhado(), 0);

  {
    char blob[100000];
    int pos = snprintf(blob, sizeof blob, "{\"items\":[");
    catordem_esquecer();
    for (int k = 0; k < 300; k++)
      pos += snprintf(blob + pos, sizeof blob - pos,
        "%s{\"addon_id\":\"a\",\"type\":\"movie\",\"catalog_id\":\"c%d\",\"order\":%d,\"enabled\":%s}",
        k ? "," : "", k, 299-k, k == 299 ? "false" : "true");
    snprintf(blob + pos, sizeof blob - pos, "]}");
    confere("large account accepted", catordem_ler(blob), 1);
    confere("all 300 catalogues retained", catordem_n(), 300);
    confereTexto("late item sorted first", catordem_chave(0), "a_movie_c299");
    confere("late disabled item hidden", catordem_oculta("a_movie_c299", ""), 1);
    confere("explicit empty items clears remote state", catordem_ler("{\"items\":[]}"), 1);
    confere("remote order cleared", catordem_n(), 0);
    confere("remote hidden state cleared", catordem_oculta("a_movie_c299", ""), 0);
    confere("repeated empty does not rebuild", catordem_ler("{\"items\":[]}"), 0);
  }

  printf("\nlogout esquece a ordem da conta anterior:\n");
  catordem_esquecer();
  confere("sem ordem depois de esquecer", catordem_tem_ordem(), 0);
  unir(LOCAIS, 3, linha, sizeof linha);
  confereTexto("volta a ordem local intacta", linha,
               "xperience_movie_foryou,cinemeta_movie_top,cinemeta_series_trending");

  printf("\nleitura concorrente com catordem_ler:\n");
  { pthread_t t; int k;
    const char *A = "[{\"settings_json\":{\"catalog_order_keys\":[\"aaa_movie_1\",\"aaa_movie_2\",\"aaa_movie_3\"]}}]";
    const char *B = "[{\"settings_json\":{\"catalog_order_keys\":[\"bbb_movie_1\",\"bbb_movie_2\"]}}]";
    rodando = 1;
    pthread_create(&t, NULL, leitor, NULL);
    for (k = 0; k < 20000; k++) catordem_ler(k & 1 ? A : B);
    rodando = 0;
    pthread_join(t, NULL);
    confere("nenhuma chave lida pela metade", corrompido, 0);
  }

  printf("\n%s\n", falhas ? "FALHOU" : "PASSOU");
  return falhas ? 1 : 0;
}
