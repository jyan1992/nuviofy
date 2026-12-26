// Casa (2026-12-18): rules taken from Debrid Stream for the source list (title check,
// CAM/sample, duplicates, remembered out-of-cache sources, language groups).
#include "fontesmortas.h"
#include "streams.h"
#include "selospacote.h"
#include "fonteregra.h"
#include "stub_perfisessao.h"
#include "../src/streams.c"
#include "stub_player_source_actions.h"
#include <errno.h>
#include <assert.h>
int xtream_url_limitada(const char *url) { (void)url; return 0; }
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static time_t agora = 1000000;
static char *disco;
time_t time(time_t *t) { if (t) *t = agora; return agora; }
char *dados_ler(const char *nome) {
  assert(!strcmp(nome, "fontesmortas.txt"));
  return disco ? strdup(disco) : NULL;
}
int dados_gravar(const char *nome, const char *s) {
  assert(!strcmp(nome, "fontesmortas.txt"));
  free(disco); disco = strdup(s); return disco != NULL;
}
Uint32 SDL_GetTicks(void) { return 1000; }
int debrid_ativo(void) { return 0; }
int p2p_ativo(void) { return 0; }
int selospacote_ativo(void) { return -1; }
unsigned selospacote_versao(void) { return 1; }
int selospacote_casar(const char *const *p, int n, unsigned short *o, int m) {
  (void)p; (void)n; (void)o; (void)m; return 0;
}
void selospacote_colorido(int c) { (void)c; }
int selospacote_embutidos_ok(void) { return 0; }
const SeloFiltro *selospacote_filtro(unsigned short id) { (void)id; return NULL; }
int ajustes_selos_coloridos(void) { return 0; }
int ajustes_idioma(void) { return IDIOMA_IT; }   // Casa (2026-12-18): Italian app, so "it" is the preferred audio
int ajustes_fonte_escopo(void) { return 0; }
int ajustes_fonte_regex_modo(void) { return 0; }
int ajustes_fonte_usar_outros(void) { return 0; }
unsigned fonteregra_versao(void) { return 0; }
int fonteregra_grupo(const FonteRegraCfg *c, const char *nome, int plugin, const char *texto) {
  (void)c; (void)nome; (void)plugin; (void)texto; return 0;
}
uint64_t badges_bit(const char *s) { (void)s; return 0; }
uint64_t badges_detectar(const char *s) { (void)s; return 0; }
int naovideo_nome(const char *a, const char *b, int h, long t) {
  (void)a; (void)b; (void)h; (void)t; return 0;
}

int debrid_resolver_cache(const char *h, int f, char *u, unsigned t, int *fora) {
  (void)h; (void)f; (void)u; (void)t; (void)fora; return 0;
}
int rede_url_final_tipo(const char *u, int s, const char *const *c, char *d,
                        unsigned t, int *st, char *m, unsigned mt, long *b) {
  (void)s; (void)c; (void)st; (void)m; (void)mt; (void)b; snprintf(d, t, "%s", u); return 1;
}
char *rede_baixar_st(const char *u, int s, const char *const *c, int *st) {
  (void)u; (void)s; (void)c; (void)st; return NULL;
}
int naovideo_mime(const char *m, const char *u, long b) { (void)m; (void)u; (void)b; return 0; }
int fa_player_falhou_foi(unsigned r, int i) { (void)r; (void)i; return 0; }
void fa_concluir(unsigned r, int i, int ok) { (void)r; (void)i; (void)ok; }

static Stream fonte(const char *prov, const char *rotulo, const char *arquivo, const char *url) {
  Stream s; memset(&s, 0, sizeof s);
  snprintf(s.provedor, sizeof s.provedor, "%s", prov);
  snprintf(s.rotulo, sizeof s.rotulo, "%s", rotulo);
  snprintf(s.arquivo, sizeof s.arquivo, "%s", arquivo);
  snprintf(s.url, sizeof s.url, "%s", url);
  s.fileIdx = -1;
  return s;
}

// Voce 2: CAM/TS/TC and sample never go to the automatic pick; the sheet keeps them, last.
static void camAmostra(void) {
  Stream l[4];
  l[0] = fonte("Addon", "Movie 2024 1080p HDCAM", "", "https://a.invalid/0");
  l[1] = fonte("Addon", "Movie 1080p", "Movie.2024.1080p.WEB-DL.sample.mkv", "https://a.invalid/1");
  l[2] = fonte("Addon", "Movie 2024 1080p WEB-DL", "", "https://a.invalid/2");
  l[3] = fonte("Addon", "Movie 2024 720p TELESYNC", "", "https://a.invalid/3");
  stream_definir_lista(l, 4);
  assert(motivoForaDoAuto(0, NULL) == MOT_CAM);
  assert(motivoForaDoAuto(1, NULL) == MOT_CAM);
  assert(motivoForaDoAuto(2, NULL) == MOT_FICA);
  assert(motivoForaDoAuto(3, NULL) == MOT_CAM);
  assert(suspeitaDe(0) == SUS_CAM && suspeitaDe(1) == SUS_AMOSTRA && !suspeitaDe(2));
  assert(camadaFolha(0) == 2 && camadaFolha(1) == 2 && camadaFolha(2) == 0);
  stream_definir_lista(NULL, 0);
  puts("fontes_debridstream: PASS (CAM e sample)");
}

// Voce 3: same hash and file, or same file name and size, leave the list; the first one wins.
static void duplicatas(void) {
  Stream l[5], m[2];
  l[0] = fonte("Torrentio", "A", "", "https://a.invalid/0"); strcpy(l[0].infoHash, "ABCDEF"); l[0].fileIdx = 1;
  l[1] = fonte("Comet", "B", "", "https://b.invalid/1"); strcpy(l[1].infoHash, "abcdef"); l[1].fileIdx = 1;
  l[2] = fonte("Addon", "C", "Movie.2024.mkv", "https://c.invalid/2"); l[2].tamanhoBytes = 1000;
  l[3] = fonte("Outro", "D", "movie.2024.MKV", "https://d.invalid/3"); l[3].tamanhoBytes = 1000;
  l[4] = fonte("Torrentio", "E", "", "https://a.invalid/4"); strcpy(l[4].infoHash, "ABCDEF"); l[4].fileIdx = 2;
  stream_definir_lista(l, 5);
  assert(n == 3);
  assert(!strcmp(lista[0].rotulo, "A") && !strcmp(lista[1].rotulo, "C") && !strcmp(lista[2].rotulo, "E"));
  m[0] = l[1];                                                   // repeats A: dropped
  m[1] = fonte("Novo", "G", "Other.mkv", "https://g.invalid/5"); m[1].tamanhoBytes = 1000;
  stream_lista_acrescentar(m, 1, 1);
  assert(n == 3);
  stream_lista_acrescentar(m, 2, 1);
  assert(n == 4 && !strcmp(lista[3].rotulo, "G"));
  // Another debrid service is another way to play: kept.
  m[0] = l[0]; snprintf(m[0].rotulo, sizeof m[0].rotulo, "[TB+] A");
  stream_lista_acrescentar(m, 1, 2);
  assert(n == 5);
  stream_definir_lista_idade_exata(l, 5, 0);                       // prepared snapshot: untouched
  assert(n == 5);
  stream_definir_lista(NULL, 0);
  puts("fontes_debridstream: PASS (doppioni)");
}

// Voce 4: a "not in cache" answer is remembered for six hours like a dead link, with its own kind.
static void foraCacheLembrada(void) {
  Stream l[2];
  l[0] = fonte("Torrentio", "A", "", "https://a.invalid/0"); strcpy(l[0].infoHash, "1111"); l[0].fileIdx = 0;
  l[1] = fonte("Torrentio", "B", "", "https://a.invalid/1"); strcpy(l[1].infoHash, "2222"); l[1].fileIdx = 0;
  stream_definir_lista(l, 2);
  assert(motivoForaDoAuto(0, NULL) == MOT_FICA);
  fontesmortas_marcar_tipo(&lista[0], FM_FORA_CACHE);
  assert(motivoForaDoAuto(0, NULL) == MOT_MORTA && fontesmortas_tipo(&lista[0]) == FM_FORA_CACHE);
  stream_vod_falhou(1);
  assert(fontesmortas_tipo(&lista[1]) == FM_FALHOU);
  assert(disco && strstr(disco, " 1\n"));
  fontesmortas_iniciar();                                          // read back from disk
  assert(fontesmortas_tipo(&lista[0]) == FM_FORA_CACHE && fontesmortas_tipo(&lista[1]) == FM_FALHOU);
  agora += 6 * 3600 - 1;
  assert(fontesmortas_idade(&lista[0]) >= 0);
  stream_vod_tocou(0);                                             // played after all: forgotten
  assert(fontesmortas_tipo(&lista[0]) == -1 && motivoForaDoAuto(0, NULL) == MOT_FICA);
  agora += 2;
  assert(fontesmortas_tipo(&lista[1]) == -1);                      // six hours are up
  stream_definir_lista(NULL, 0);
  puts("fontes_debridstream: PASS (fuori cache ricordate 6 ore)");
}

// Voce 1: exact words of the title. After it only digits, a technical word or the end.
static void tituloExato(void) {
  const char *alien[] = {"Alien"};
  const char *dip[] = {"Il diplomatico", "The Diplomat"};
  const char *mi[] = {"Mission: Impossible - Dead Reckoning Part One"};
  const char *amelie[] = {"Il favoloso mondo di Amélie", "Le Fabuleux Destin d'Amélie Poulain"};
  char nn[200];
  assert(fontetitulo_normalizar("Grey's  Anatomy & Co.", nn, sizeof nn) == 4 && !strcmp(nn, "greys anatomy and co"));
  assert(fontetitulo_confere("Alien.1979.Directors.Cut.1080p.BluRay.x265", alien, 1, "tt0078748") == 1);
  assert(fontetitulo_confere("Alien Romulus 2024 2160p WEB-DL", alien, 1, "tt0078748") == 0);
  assert(fontetitulo_confere("Aliens.1986.1080p", alien, 1, NULL) == 0);
  assert(fontetitulo_confere("[Group] Alien (1979) [1080p]", alien, 1, NULL) == 1);
  assert(fontetitulo_confere("www.Torrent.site - Alien.mkv", alien, 1, NULL) == 1);
  assert(fontetitulo_confere("Alien", alien, 1, NULL) == 1);
  assert(fontetitulo_confere("E01.1080p.mkv", alien, 1, NULL) == -1);           // no title in the name
  assert(fontetitulo_confere("Alien.Romulus.tt18412256.mkv", alien, 1, "tt0078748") == 0);  // the id decides
  assert(fontetitulo_confere("Romulus.tt0078748.mkv", alien, 1, "tt0078748:1:2") == 1);
  assert(fontetitulo_confere("The.Diplomat.S02E03.1080p.WEB.h264", dip, 2, NULL) == 1);
  assert(fontetitulo_confere("Diplomat S02E03", dip, 2, NULL) == 1);              // "the" is optional
  assert(fontetitulo_confere("Il Diplomatico (The Diplomat) S01 ITA ENG", dip, 2, NULL) == 1);
  assert(fontetitulo_confere("The.Diplomat.Wife.S01E01", dip, 2, NULL) == 0);
  assert(fontetitulo_confere("Mission.Impossible.Dead.Reckoning.Part.One.2023.2160p", mi, 1, NULL) == 1);
  assert(fontetitulo_confere("Le.Fabuleux.Destin.d.Amelie.Poulain.2001.iTA", amelie, 2, NULL) == 1);
  assert(fontetitulo_confere("Le Fabuleux Destin d'Amélie Poulain (2001)", amelie, 2, NULL) == 1);
  assert(fontetitulo_confere("Greys.Anatomy.S01E01", (const char *[]){"Grey's Anatomy"}, 1, NULL) == 1);
  assert(fontetitulo_confere("Alien", (const char *[]){"君の名は"}, 1, NULL) == -1);
  assert(fontetitulo_confere("(500) Days of Summer 2009 1080p", (const char *[]){"(500) Days of Summer"}, 1, NULL) == 1);
  assert(fontetitulo_confere("The.Office.US.S01E01.720p", (const char *[]){"The Office"}, 1, NULL) == 1);   // no usable title

  // On the list: another film goes out of the automatic pick and to the end, marked.
  Stream l[3];
  l[0] = fonte("Torrentio", "T", "Alien.Romulus.2024.1080p.mkv", "https://a.invalid/0");
  l[1] = fonte("Torrentio", "T", "Alien.1979.1080p.mkv", "https://a.invalid/1");
  l[2] = fonte("Addon", "Alien 1080p", "", "https://a.invalid/2");   // no file name: never judged
  stream_definir_alvo("tt0078748");
  stream_definir_lista(l, 3);
  assert(motivoForaDoAuto(0, NULL) == MOT_FICA);                     // no titles known yet
  stream_titulos_acrescentar("tt0078748", "Alien");
  stream_titulos_acrescentar("tt0078748", "ALIEN");                  // same words: kept once
  assert(motivoForaDoAuto(0, NULL) == MOT_TITULO && suspeitaDe(0) == SUS_TITULO && camadaFolha(0) == 2);
  assert(motivoForaDoAuto(1, NULL) == MOT_FICA && motivoForaDoAuto(2, NULL) == MOT_FICA);
  // When no source matches, nothing is suspect (titles of another script, wrong id...).
  stream_definir_lista(l, 1);
  assert(motivoForaDoAuto(0, NULL) == MOT_FICA);
  // Titles of another title do not apply.
  stream_titulos_acrescentar("tt9999999", "Romulus");
  stream_definir_alvo("tt9999999");
  stream_definir_lista(l, 2);
  assert(motivoForaDoAuto(0, NULL) == MOT_FICA);
  stream_definir_lista(NULL, 0);
  puts("fontes_debridstream: PASS (titolo per parole esatte)");
}

// Casa (2026-12-18): the case seen on the Mi Box. Inception's "best for this TV" row was a torrent whose
// first description line said "Inception" but whose file was an episode of The Diplomat.
static void episodioNoFilme(void) {
  static const char dipl[] = "The.Diplomat.S01E06.Un.tornado.lussurioso.1080p.NF.WEB-DL.ITA.ENG.DDP5.1.H.264-MeM.GP.mkv";
  Stream l[5];
  l[0] = fonte("IlCorsaroViola", "Inception", dipl, "https://a.invalid/0");
  snprintf(l[0].infoHash, sizeof l[0].infoHash, "%s", "0123456789abcdef0123456789abcdef01234567");
  snprintf(l[0].descricao, sizeof l[0].descricao, "%s", "Inception 1080p\n0.9 GB");
  l[1] = fonte("IlCorsaroViola", "Inception", "", "https://a.invalid/1");   // file name only in the description
  snprintf(l[1].infoHash, sizeof l[1].infoHash, "%s", "1123456789abcdef0123456789abcdef01234567");
  snprintf(l[1].descricao, sizeof l[1].descricao, "Inception 1080p\n0.9 GB\n\xF0\x9F\x93\x84 %s", dipl);
  l[2] = fonte("Torrentio", "T", "Inception.2010.1080p.BluRay.x264.mkv", "https://a.invalid/2");
  l[3] = fonte("Torrentio", "T", "Interstellar.2014.1080p.BluRay.mkv", "https://a.invalid/3");
  snprintf(l[3].infoHash, sizeof l[3].infoHash, "%s", "2123456789abcdef0123456789abcdef01234567");
  snprintf(l[3].descricao, sizeof l[3].descricao, "%s", "Inception 2010 1080p");   // the file wins
  l[4] = fonte("Addon", "Inception 4K", "", "https://a.invalid/4");
  snprintf(l[4].descricao, sizeof l[4].descricao, "%s", "Dolby Vision | HDR\nITA ENG");   // no release-shaped line
  for (int k = 0; k < 5; k++) l[k].tamanhoMB = 900 + k;
  assert(temEpisodioNoNome(dipl) && temEpisodioNoNome("show s1e6 x") && !temEpisodioNoNome("Inception.2010.mkv") &&
         !temEpisodioNoNome("Seasons.S01.Complete") && !temEpisodioNoNome("Mass.Effect"));
  { char b[256];
    assert(ultimaLinhaRelease("x\nhttps://a.b/c.mkv", b, sizeof b) == 0 && ultimaLinhaRelease("x\ntorrentio.strem", b, sizeof b) == 0);
    assert(ultimaLinhaRelease("x\n\xE2\x9A\xA1 Inception.2010.mkv\n  ", b, sizeof b) == 1 && !strcmp(b, "Inception.2010.mkv"));
    assert(ultimaLinhaRelease("\xC3\x89l.2010.1080p.mkv", b, sizeof b) == 1 && (unsigned char)b[0] == 0xC3); }
  stream_definir_alvo("tt1375666");
  stream_definir_lista(l, 5);
  // Before any title is known an episode's file on a film is already out.
  assert(motivoForaDoAuto(0, NULL) == MOT_TITULO && motivoForaDoAuto(1, NULL) == MOT_TITULO);
  assert(motivoForaDoAuto(2, NULL) == MOT_FICA && motivoForaDoAuto(3, NULL) == MOT_FICA);
  stream_titulos_acrescentar("tt1375666", "Inception");
  assert(motivoForaDoAuto(0, NULL) == MOT_TITULO && suspeitaDe(0) == SUS_TITULO && camadaFolha(0) == 2);
  assert(motivoForaDoAuto(1, NULL) == MOT_TITULO && camadaFolha(1) == 2);
  assert(motivoForaDoAuto(3, NULL) == MOT_TITULO);                     // another film in the file
  assert(motivoForaDoAuto(2, NULL) == MOT_FICA && motivoForaDoAuto(4, NULL) == MOT_FICA);
  // Neither may be the automatic pick nor carry "best for this TV" (both read this gate).
  assert(!stream_automatico_disponivel(0) && !stream_automatico_disponivel(1) && stream_automatico_disponivel(2));
  // The same file on the episode it belongs to is fine.
  stream_titulos_acrescentar("tt17491088", "The Diplomat");
  stream_definir_alvo("tt17491088:1:6");
  stream_definir_lista(l, 2);
  assert(motivoForaDoAuto(0, NULL) == MOT_FICA && motivoForaDoAuto(1, NULL) == MOT_FICA);
  stream_definir_lista(NULL, 0);
  puts("fontes_debridstream: PASS (episodio nel file di un film)");
}

// Voce 5: language layer of the shown list (preferred, multi or none, others).
static void gruposIdioma(void) {
  Stream l[5];
  const char *pref = idiomaFiltroAudio();
  if (!pref[0]) { puts("fontes_debridstream: SKIP (gruppi lingua, nessuna lingua preferita negli stub)"); return; }
  l[0] = fonte("A", "A", "Movie.2024.1080p.mkv", "https://a.invalid/0");          // no language: middle
  l[1] = fonte("A", "B", "Movie.2024.1080p.WEB.MULTi.mkv", "https://a.invalid/1");    // multi: middle
  l[2] = fonte("A", "C", "Movie.2024.1080p.mkv", "https://a.invalid/2");
  snprintf(l[2].audioIdiomas, sizeof l[2].audioIdiomas, "%s", pref);              // declared preferred: first
  l[3] = fonte("A", "D", "Movie.2024.1080p.WEB.HINDI.mkv", "https://a.invalid/3");    // another language: last
  l[4] = fonte("A", "E", "Movie.2024.1080p.mkv", "https://a.invalid/4");
  snprintf(l[4].audioIdiomas, sizeof l[4].audioIdiomas, "hi");                    // declared other: last
  stream_definir_lista(l, 5);
  assert(n == 5);
  assert(camadaIdioma(0) == 1 && camadaIdioma(1) == 1 && camadaIdioma(2) == 0);
  assert(camadaIdioma(3) == 2 && camadaIdioma(4) == 2);
  l[0] = fonte("A", "F", "Movie.2024.1080p.WEB.ITA.ENG.mkv", "https://a.invalid/5");   // preferred in the name
  stream_definir_lista(l, 1);
  assert(camadaIdioma(0) == 0);
  stream_definir_lista(NULL, 0);
  puts("fontes_debridstream: PASS (gruppi per lingua)");
}

int main(void) {
  camAmostra();
  duplicatas();
  foraCacheLembrada();
  tituloExato();
  episodioNoFilme();
  gruposIdioma();
  return 0;
}
