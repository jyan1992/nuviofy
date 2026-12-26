// UPDATE card, "saiu a 1.0.54, e isto e o que mudou".
//
// WHY IT EXISTS: the app is installed by hand (.ipk through the Homebrew Channel,
// .wgt signed by the user itself) and there is no store to warn anyone. Whoever
// installed 1.0.50 stays on it until they check GitHub on their own, and the
// reports of a bug already fixed ("still doing the same thing") are partly that.
//
// WHERE IT COMES FROM: the latest release of the repository, through the public
// GitHub API (60 requests per hour per IP without a token, one per app launch is
// far from that). `tag_name` gives the version, `body` is the notes in Markdown.
// The notes are shown as text: "##" titles become section lines, "- **x**"
// becomes "• x", the rest of the markup is dropped. The "## Notes" section (how
// to install) and whatever follows it are not included: it is boilerplate in
// every release.
//
// ONCE PER VERSION: the marker file stores the tag shown. New release, new tag,
// new card; the same one does not come back.
//
// The sibling is novidades.c: same central card, same closing rule.
#include "horafmt.h"
#include "app_id.h"
#include "atualizacao.h"
#include "ilha.h"
#include "dados.h"
#include "rede.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "idioma.h"
#include "ajustes.h"
#include "ponteiro.h"
#include "rolagemtoque.h"
#include "idiomacod.h"
#include "plrui.h"
#include "qr.h"
#ifdef NV_ANDROID
#include "android.h"
#include <sys/stat.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif
// Casa (2026-12-14): the version this build compares with GitHub's tags. NV_VERSAO is plain x.y.z (appinfo.json is the single
// source and the Gradle/Tizen packaging only takes numbers); a pre-release build (the Alpha channel, tag v2.1.5-alpha.1)
// adds its suffix with -DNV_VERSAO_PRE=\"-alpha.1\", so the app knows it is below the final 2.1.5.
#ifdef NV_VERSAO_PRE
#define AT_VERSAO NV_VERSAO NV_VERSAO_PRE
#else
#define AT_VERSAO NV_VERSAO
#endif

// ===================== AUTO-UPDATE OF THE .tpk (ONLY NV_TPK) =====================
// On a Samsung TV the native Nuvio IS libnuvio.so (UI, catalog, player, sync); the
// .NET host almost never changes. This block lets the app update ITSELF WITHOUT the
// user reinstalling the .tpk: when the release attaches a newer libnuvio.so for
// this ABI, we download it over HTTPS, CHECK the sha256 and only then STAGE the
// file in data/ (staging). On the next startup the host memfd-loads the staged .so
// instead of the packaged one (Program.cs / Program40.cs).
//
// SECURITY: this loads REMOTE NATIVE CODE. The only barrier is the sha256, and it
// comes from the SAME place as the version check: the `digest` field of the asset
// in the GitHub release JSON, over HTTPS (AT_URL). It is the same field already
// used for the LG ipkHash. We never load in-process here: we only stage; the host
// loads it on the next startup, and only after re-checking the hash of the staged
// file. In ANY doubt the host deletes the staging and goes back to the packaged one.
// On Android the same SHA-256 checks the downloaded APK (.apk auto-update).
#if defined(NV_TPK) || defined(NV_ANDROID)
#include <stdint.h>
#include <unistd.h>
#include <strings.h>

// Compact SHA-256 (FIPS 180-4). Only to check the downloaded asset; there is no
// sha256 reachable under NV_TPK (the device's libcrypto is not guaranteed).
typedef struct { uint32_t h[8]; uint64_t n; unsigned char b[64]; size_t k; } At_Sha;
static void at_sha_bloco(At_Sha *s, const unsigned char *p) {
  static const uint32_t K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
  uint32_t w[64], a,b,c,d,e,f,g,h; int i;
  for (i = 0; i < 16; i++)
    w[i] = (uint32_t)p[i*4]<<24 | (uint32_t)p[i*4+1]<<16 | (uint32_t)p[i*4+2]<<8 | p[i*4+3];
  for (i = 16; i < 64; i++) {
    uint32_t s0 = (w[i-15]>>7|w[i-15]<<25) ^ (w[i-15]>>18|w[i-15]<<14) ^ (w[i-15]>>3);
    uint32_t s1 = (w[i-2]>>17|w[i-2]<<15) ^ (w[i-2]>>19|w[i-2]<<13) ^ (w[i-2]>>10);
    w[i] = w[i-16] + s0 + w[i-7] + s1;
  }
  a=s->h[0];b=s->h[1];c=s->h[2];d=s->h[3];e=s->h[4];f=s->h[5];g=s->h[6];h=s->h[7];
  for (i = 0; i < 64; i++) {
    uint32_t S1 = (e>>6|e<<26) ^ (e>>11|e<<21) ^ (e>>25|e<<7);
    uint32_t ch = (e&f) ^ (~e&g);
    uint32_t t1 = h + S1 + ch + K[i] + w[i];
    uint32_t S0 = (a>>2|a<<30) ^ (a>>13|a<<19) ^ (a>>22|a<<10);
    uint32_t maj = (a&b) ^ (a&c) ^ (b&c);
    uint32_t t2 = S0 + maj;
    h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
  }
  s->h[0]+=a;s->h[1]+=b;s->h[2]+=c;s->h[3]+=d;s->h[4]+=e;s->h[5]+=f;s->h[6]+=g;s->h[7]+=h;
}
static void at_sha_init(At_Sha *s) {
  s->h[0]=0x6a09e667;s->h[1]=0xbb67ae85;s->h[2]=0x3c6ef372;s->h[3]=0xa54ff53a;
  s->h[4]=0x510e527f;s->h[5]=0x9b05688c;s->h[6]=0x1f83d9ab;s->h[7]=0x5be0cd19;
  s->n=0;s->k=0;
}
static void at_sha_up(At_Sha *s, const unsigned char *p, size_t n) {
  s->n += (uint64_t)n * 8;
  while (n) {
    size_t take = 64 - s->k; if (take > n) take = n;
    memcpy(s->b + s->k, p, take); s->k += take; p += take; n -= take;
    if (s->k == 64) { at_sha_bloco(s, s->b); s->k = 0; }
  }
}
static void at_sha_fim(At_Sha *s, char *hex65) {
  unsigned char len[8]; int i;
  uint64_t bits = s->n;
  unsigned char um = 0x80;
  for (i = 0; i < 8; i++) len[7-i] = (unsigned char)(bits >> (i*8));
  at_sha_up(s, &um, 1);
  while (s->k != 56) { unsigned char z = 0; at_sha_up(s, &z, 1); }
  at_sha_up(s, len, 8);
  for (i = 0; i < 8; i++)
    snprintf(hex65 + i*8, 9, "%08x", s->h[i]);
}
// sha256 hex de um buffer inteiro em memoria -> hex65 (64 chars + NUL).
static void at_sha256_hex(const unsigned char *buf, size_t n, char *hex65) {
  At_Sha s; at_sha_init(&s); at_sha_up(&s, buf, n); at_sha_fim(&s, hex65);
}
#endif

#ifdef NV_NUVIOFY
// Casa (2026-12-13): updates come from the releases of Nuviofy, never from the original app's.
// Only release builds check (NV_AUTO_UPDATE, CMakeLists.txt): a debug build has another package
// name and another signature, so Android would refuse the APK or install a second app.
#include "nuviofyrepo.h"
#define AT_URL   "https://api.github.com/repos/" NV_REPO_SLUG "/releases/latest"
// Casa (2026-12-14): Alpha channel = the list of releases (pre-releases included, drafts do not come without a token), the
// newest 20 by creation date. One answer is some 20 KB per release; rede_baixar grows its buffer up to 32 MB, no cut.
#define AT_URL_LISTA "https://api.github.com/repos/" NV_REPO_SLUG "/releases?per_page=20"
#else
#define AT_URL   "https://api.github.com/repos/iqui27/nuvio-native-legacy/releases/latest"
#define AT_URL_LISTA "https://api.github.com/repos/iqui27/nuvio-native-legacy/releases?per_page=20"
#endif
#define AT_ARQ   "atualizacao-vista.txt"
#ifdef NV_NUVIOFY
#define AT_PAGINA NV_REPO_URL "/releases"   // Casa (2026-12-13)
#else
#define AT_PAGINA "https://github.com/iqui27/nuvio-native-legacy/releases"
#endif
#define AT_APPID  NV_APP_ID
#define AT_LUNA_PUB "/usr/bin/luna-send-pub"
#define AT_LOG_INST "/tmp/nuvio-instalar.log"
#define AT_HB_DIR   "/media/developer/apps/usr/palm/applications/org.webosbrew.hbchannel"

// AGENDA DA RECONSULTA (ver atualizacao_agenda_vence).
#ifndef AT_INTERVALO_S
#define AT_INTERVALO_S        (6L * 3600L)   // ~6 h entre consultas que responderam
#endif
#define AT_REPETIR_FALHA_S    (30L * 60L)    // sem resposta: tenta de novo em 30 min
#define AT_MIN_ENTRE_MS       (10u * 60u * 1000u)  // never two within less than 10 min
#define AT_ESPERA_RETOMAR_MS  (45u * 1000u)  // after coming back from the background

// THE CARD IS THE CLOCK ISLAND GROWN (Glass UI v2, mockup ajustes-v2 "v2-upd-*",
// approved 03/10): 1300 x 1008, anchored to the corner of the pill (grows to the
// left, with the clock on the right), radius 40, 45% veil, core at 90% on glass and
// #15161A on solid. Mockup measurements in AT_*.
#define AT_W        1300.0f
#define AT_H        1008.0f
#define AT_RAIO       40.0f
#define AT_PADX       52.0f
#define AT_PADY       44.0f
#define AT_VEU        0.45f
// The shape's spring is the modal spring of the island (ilha.c, MODAL_MOLA_W/Z):
// the same "jump" of the growing pill, ~0.7 s until it settles.
#define AT_MOLA_W      7.5f
#define AT_MOLA_Z     0.80f
// O conteudo entra 80 ms depois de a pilula comecar a crescer.
#define AT_CONTEUDO_MS 80u
// Stored NOTES lines (section, paragraph or item). It was 14, and with the notes not
// scrollable that did not matter: the card already cut off before. Now the notes
// area scrolls, so the cap only protects the buffer.
#define AT_LINHAS_MAX  48
// Notas em 24 px com entrelinha de 1,45 (mockup).
#define AT_LEADING    34.8f
// Um aperto de cima/baixo rola tres linhas de notas.
#define AT_PASSO     (AT_LEADING * 3.0f)
// Lines per item. With scrolling there is no reason to cut an item in the middle;
// the cap only stops a huge paragraph from turning into a wall.
#define AT_ITEM_LINHAS 8

static SDL_mutex *mtx;
static SDL_Thread *fio;
static int pronto, aberto;
// RE-QUERY (owner request, 01/10/2026: "o aviso so aparece se fechar o app
// totalmente", the warning only shows if the app is fully closed). Before, the
// query ran ONCE per process (`disparado`), and webOS, Tizen and Android keep the
// app suspended for days: a release came out and the TV never asked again. Now
// atualizacao_verificar() is called on every frame of the home screen, and it is
// atualizacao_agenda_vence() (pure, tested in tests/atualizacao_agenda.c) that
// decides whether it is time.
//
// emCurso: one live query thread (never two). consultas: how many have finished.
// ultRel/ultTk: wall clock (time) and SDL_GetTicks at the START of the last one.
// The wall clock is what sees the TV asleep (the monotonic one can stop during
// suspend); the monotonic one holds back the burst when the wall clock jumps (NTP
// correcting the time just after boot). naoAntesTk: after coming back from the
// background it waits a little, so it does not compete for the network with the
// rest of the app that also wakes up. ultFalhou: the last one got no answer (try
// sooner).
static int emCurso, disparos, consultas, ultFalhou;
// Casa (2026-12-14): a manual query asked for while another one was running (typically: the update channel was changed
// during the automatic query, which had already read the old channel). The running one still finishes, then
// atualizacao_atualizar() starts a second one; its answer is the one the person sees.
static int repetirBusca;
static long ultRel;
static Uint32 ultTk, naoAntesTk;
// GENERATION: goes up on every query that brings a tag that is new and different
// from the known one. The automatic card opens once per generation (before:
// `mostrado`, once per process) and, inside it, the AT_ARQ mark keeps saying
// "this one was already seen".
static int geracao, geracaoVista = -1;
// The Settings button (atualizacao_procurar_agora): what the last query answered,
// and whether the person asked for the card to open when the answer arrives.
static int busca = ATUALIZACAO_BUSCA_NADA, manualPendente, manualAchou;
// The SHAPE (atualizacao_atualizar): cartaoT goes from 0 (the island pill) to 1
// (the card) on an underdamped spring; `origem` is the pill it was born from and
// returns to (ilha_rect). conteudoA is the text, which comes in AT_CONTEUDO_MS
// later.
static float cartaoT, cartaoV, conteudoA;
static GfxRect origem;
static Uint32 abriuEm;
// "Atualizar o aplicativo" in Settings: the island shows the query and the answer
// (mockup v2-upd-procurando / v2-upd-em-dia). Only the one the person asked for,
// never the one from the schedule.
static int manualIlha;
static char tagNova[32];          // "1.0.54", empty if there is nothing newer
static char notas[6144];          // texto ja limpo, linhas separadas por \n
// URL of the release .ipk. Empty when the release did not attach one (or when this
// target does not know how to install, and then it is not even looked for).
static char ipkUrl[512];
static char ipkHash[80];          // sha256 in hex; empty when the release does not say
#ifdef NV_TPK
// libnuvio.so attachment for this ABI (.tpk auto-update). soUrl/soHash come from the
// release JSON; soVer is the tag (== tagNova) that this .so delivers.
static char soUrl[512];
static char soHash[80];
static char soVer[32];
#endif
#ifdef NV_ANDROID
// Attachment "Nuvio-<versao>-android.apk" of the release (Android auto-update).
// apkPerm: the system asked for permission to install apps from this source; the
// card warns and lets the person try again.
static char apkUrl[512];
static char apkHash[80];
static long long apkTam;   // Casa (18/12/2026): bytes of the APK asset, 0 = unknown
static char apkVer[32];
static int  apkPerm;
#endif

// INSTALLING FROM INSIDE THE APP exists only on webOS, and the reason is the
// platform: here the app runs as ROOT (webosbrew) and can reach luna-send, which is
// what talks to appInstallService. On Tizen the .wgt lives in an isolated browser
// runtime with no API to install a widget, so there the card stays just a warning.
// On the Mac there is nothing to install.
//
// THE PRECISE CAPTURE OF THE LG CASE RUNNING ON THE MAC. This card only exists when
// there is a new version, and the branch with buttons and a bar only exists where
// there is an installer, so photographing it for real would mean holding a release,
// a TV and the Homebrew Channel at the same time. NV_AT_INSTALA is the only way for
// the harness to reach that branch; NO product build defines it (see tools/env.sh
// and tools/arm.sh), only tests/atualizacao_shot.sh does.
#if defined(NV_AT_INSTALA)
#define AT_INSTALA NV_AT_INSTALA
#elif !defined(__EMSCRIPTEN__) && !defined(__APPLE__) && !defined(NV_LINUX_DESKTOP) && !defined(NV_TPK) && !defined(NV_ANDROID)
#define AT_INSTALA 1
#else
#define AT_INSTALA 0
#endif

enum { AT_PARADO = 0, AT_BAIXANDO, AT_INSTALANDO, AT_PRONTO, AT_FALHOU };
// How far the installer has got (0..100) and which step it is on. Both come from the
// service's own log, which publishes `progress` and `statusText` on every pass.
// Without this the screen would show one sentence frozen for two minutes, which is
// exactly the time the person thinks it has hung.
static float instPct;
static char  instPasso[48];
static int estado;
// .so newly STAGED in this session (NV_TPK only). The host picks the lib at the start
// of a NEW process, and on Samsung "exit" does not always end the process: the TV
// keeps it, and reopening resumes the old one (#184, S90D Tizen 9: five launches in a
// row on 1.5.4 with 1.6.0 already staged). That is why the card offers "Reiniciar
// agora", which really ends the app (SDL_QUIT -> end of main -> the host exits and
// its watchdog forces the _exit).
static int soEncenada;
static int foco;                  // 0 = "Atualizar agora", 1 = "Depois"
// NOTES SCROLLING. Report from mackojanko (Samsung Tizen 6.0, 1.4.5): "quando o aviso
// aparece nao consigo descer e nao vejo o botao de atualizar". The notes of 1.4.4 and
// 1.4.5 are long, and the drawing loop only stopped STARTING items near the footer:
// the last item, up to 3 lines, went down over the buttons (and, on Tizen, over the
// address and "OK para fechar"), and up/down did nothing. Now the footer is fixed, the
// notes are clipped to the area above it, and up/down scroll that area. `rolarAlvo` is
// where the control sent it, `rolar` is where the drawing is (it walks to the target);
// `notasH` is the height of the whole text measured on the previous frame and `vistaH`
// the height of the visible window.
static float rolar, rolarAlvo, notasH, vistaH;
#ifdef NV_TOUCH_UI
static ToqueRolagem toqueNotas;
static int toqueNotasRolar(const PonteiroRolagem *e) {
  int r = toquerol_evento(&toqueNotas, e);
  if (toquerol_livre(&toqueNotas)) rolarAlvo = rolar;
  return r;
}
#endif
static SDL_Thread *fioInst;

const char *atualizacao_nova(void) { return tagNova; }

int atualizacao_aberta(void) { return aberto; }

// Casa (2026-12-14): version order with pre-release suffixes (semver, simplified). "1.0.54" > "1.0.53" compares number by
// number (anything that is not a number counts as 0, a missing part is 0). With equal numbers a version WITHOUT suffix is above
// one with it ("2.1.5" > "2.1.5-alpha.3"), and two suffixes compare identifier by identifier split at "." (numbers as numbers,
// words alphabetically, a number below a word): "2.1.5-alpha.2" > "2.1.5-alpha.1" and "2.1.5-beta.1" > "2.1.5-alpha.9".
static int cmpNum(const char *a, const char *b) {
  while (*a || *b) {
    long na = strtol(a, (char **)&a, 10), nb = strtol(b, (char **)&b, 10);
    if (na != nb) return na > nb ? 1 : -1;
    if (*a == '.') a++;
    if (*b == '.') b++;
    if (!*a && !*b) break;
    if ((*a && *a != '.' && (*a < '0' || *a > '9')) ||
        (*b && *b != '.' && (*b < '0' || *b > '9'))) break;
  }
  return 0;
}
// The text after the "-" of each version; NULL = no suffix (a final release).
static int cmpPre(const char *a, const char *b) {
  if (!a || !b) return a == b ? 0 : (a ? -1 : 1);
  while (*a || *b) {
    size_t la = strcspn(a, "."), lb = strcspn(b, ".");
    int na = la && a[0] >= '0' && a[0] <= '9', nb = lb && b[0] >= '0' && b[0] <= '9';
    int c;
    if (!*a) return -1;   // the shorter list of identifiers is the lower one
    if (!*b) return 1;
    if (na && nb) {
      long x = strtol(a, NULL, 10), y = strtol(b, NULL, 10);
      c = x == y ? 0 : x > y ? 1 : -1;
    } else if (na != nb) c = na ? -1 : 1;
    else {
      size_t m = la < lb ? la : lb;
      c = strncmp(a, b, m);
      if (!c) c = la == lb ? 0 : la > lb ? 1 : -1;
      c = c > 0 ? 1 : c < 0 ? -1 : 0;
    }
    if (c) return c;
    a += la; if (*a == '.') a++;
    b += lb; if (*b == '.') b++;
  }
  return 0;
}
// a > b ?
static int maisNova(const char *a, const char *b) {
  const char *preA = strchr(a, '-'), *preB = strchr(b, '-');
  char ca[48], cb[48];
  size_t na = preA ? (size_t)(preA - a) : strlen(a), nb = preB ? (size_t)(preB - b) : strlen(b);
  int c;
  if (na >= sizeof ca) na = sizeof ca - 1;
  if (nb >= sizeof cb) nb = sizeof cb - 1;
  memcpy(ca, a, na); ca[na] = 0;
  memcpy(cb, b, nb); cb[nb] = 0;
  c = cmpNum(ca, cb);
  if (c) return c > 0;
  return cmpPre(preA ? preA + 1 : NULL, preB ? preB + 1 : NULL) > 0;
}

// Casa (2026-12-14): the next top-level {...} of a JSON array, from `p`. It knows strings (a "}" or a quote inside the notes
// of a release does not count, \" is an escape). *ini = the "{", *fim = the byte after its "}". 0 when there is none left.
static int proximoObjeto(const char *p, const char **ini, const char **fim) {
  int nivel = 0, str = 0;
  const char *s = NULL;
  for (; *p; p++) {
    if (str) {
      if (*p == '\\' && p[1]) p++;
      else if (*p == '"') str = 0;
      continue;
    }
    if (*p == '"') str = 1;
    else if (*p == '{') { if (!nivel++) s = p; }
    else if (*p == '}' && nivel > 0 && !--nivel) { *ini = s; *fim = p + 1; return 1; }
  }
  return 0;
}
// 1 when the first `"chave": true` of the text is true (the root keys of a release come before its assets).
static int jsonVerdadeiro(const char *obj, const char *chave) {
  char busca[32];
  const char *p;
  snprintf(busca, sizeof busca, "\"%s\":", chave);
  p = strstr(obj, busca);
  if (!p) return 0;
  p += strlen(busca);
  while (*p == ' ') p++;
  return !strncmp(p, "true", 4);
}

// Copies the value of the JSON string `chave`, decoding the escapes for real. js_texto
// turns \n into a space, and here the LINE BREAK is the structure of the notes. \uXXXX
// becomes a space (an emoji in the notes does not deserve a UTF-16 decoder).
static int textoJson(const char *corpo, const char *chave, char *dst, size_t tam) {
  char busca[64];
  const char *p;
  size_t k = 0;
  snprintf(busca, sizeof busca, "\"%s\":", chave);
  p = strstr(corpo, busca);
  if (!p) return 0;
  p += strlen(busca);
  while (*p == ' ') p++;
  if (*p != '"') return 0;
  p++;
  while (*p && *p != '"' && k + 1 < tam) {
    if (*p == '\\') {
      p++;
      if (*p == 'n') dst[k++] = '\n';
      else if (*p == 'r' || *p == 't') { /* nada */ }
      else if (*p == 'u') { int q; dst[k++] = ' '; for (q = 0; q < 4 && p[1]; q++) p++; }
      else if (*p) dst[k++] = *p;
      if (*p) p++;
      continue;
    }
    dst[k++] = *p++;
  }
  dst[k] = 0;
  return 1;
}

// The .ipk INSIDE assets[]. textoJson finds the FIRST occurrence of a key and serves
// "tag_name"/"body", which are at the root; here the key repeats once per asset (the
// .ipk and the .wgt) and what decides is the SUFFIX. Hence the loop: it scans all the
// occurrences and keeps the one that ends in ".ipk".
// THE ASSET SUFFIX THIS BUILD MUST DOWNLOAD.
//
// Since v1.1.0 the release ships TWO .ipk files: the normal one and the "-highcache",
// which only changes the texture cap (NV_TEX_MB_FIXO). The package id and the version
// are THE SAME in both, so installing one over the other swaps the variant silently.
//
// That is what was happening: acharIpk returned the FIRST attachment ending in ".ipk",
// and GitHub lists them in alphabetical order, where "_arm-highcache.ipk" comes before
// "_arm.ipk" ('-' is smaller than '.'). So "Atualizar agora" installed the highcache on
// EVERY LG, including on those who never chose it.
//
// TWO NAMES PER VARIANT, since 20/09/2026. Releases 1.3.1 and 1.3.2 uploaded the assets
// as "NuvioTV-1.3.N-webos.ipk" / "-webos-highcache.ipk": a more readable name, but
// "-webos.ipk" does not end in "_arm.ipk", so every normal LG went WITHOUT the "Atualizar
// agora" button for two versions (the highcache did not notice: "-webos-highcache.ipk"
// still ends in "-highcache.ipk"). 1.3.3 goes back to the contract name, and this code
// now accepts both so the next pretty name does not break it again. The rule that does
// not change: the normal one NEVER matches a name that contains "highcache".
//
// RETIRED IN 2.0.5. The large-cache build (NV_TEX_MB_FIXO) also takes the NORMAL .ipk:
// 2.0.5 is the last highcache, and whoever installed it leaves it on the next "Atualizar
// agora". The 300 MB cap comes from Ajustes > Memória para imagens (one-time migration in
// ajustes.c). The highcache is still packaged in 2.0.5 only so that migration reaches
// the people who use it.
#define AT_SUFIXO "_arm.ipk"
#define AT_SUFIXO2 "-webos.ipk"

static int terminaEm(const char *s, size_t n, const char *sufixo) {
  size_t k = strlen(sufixo);
  if (n >= k && !strncmp(s + n - k, sufixo, k)) return 1;
  k = strlen(AT_SUFIXO2);
  return n >= k && !strncmp(s + n - k, AT_SUFIXO2, k);
}

// The hex sha256 of the asset whose browser_download_url starts with `ini`. The `digest`
// field comes BEFORE browser_download_url inside the same asset (GitHub JSON order: ...
// size, digest, download_count, ..., browser_download_url), so the search goes BACKWARDS
// from the url; going forward would pick up the digest of the NEXT asset. Writes "" when
// the asset has no digest.
static void hashAntesDe(const char *corpo, const char *ini, char *hash, size_t tamHash) {
  const char *d = NULL, *q = corpo;
  if (!hash || !tamHash) return;
  hash[0] = 0;
  while (q < ini) {
    const char *r = strstr(q, "\"digest\":");
    if (!r || r > ini) break;
    d = r; q = r + 8;
  }
  if (!d) return;
  d = strchr(d + 8, '"');
  if (!d) return;
  d++;
  if (!strncmp(d, "sha256:", 7)) d += 7;   // so o hex interessa
  { const char *e = strchr(d, '"');
    if (e && (size_t)(e - d) < tamHash) { memcpy(hash, d, (size_t)(e - d)); hash[e - d] = 0; } }
}

// `sufixo` is mandatory. There is NO fallback to "any .ipk": a release without the asset
// for this variant is a reason NOT to offer the button and to send the person to the
// page. Silently switching variant is exactly the defect.
static int acharIpk(const char *corpo, char *dst, size_t tam,
                   char *hash, size_t tamHash, const char *sufixo) {
  const char *p = corpo;
  const char *chave = "\"browser_download_url\":";
  dst[0] = 0;
  if (hash && tamHash) hash[0] = 0;
  while ((p = strstr(p, chave)) != NULL) {
    const char *ini;
    size_t n;
    p += strlen(chave);
    while (*p == ' ') p++;
    if (*p != '"') continue;
    ini = ++p;
    while (*p && *p != '"') p++;
    n = (size_t)(p - ini);
    if (n > 4 && n < tam && terminaEm(ini, n, sufixo)) {
      memcpy(dst, ini, n); dst[n] = 0;
      // THE SHA-256 OF THE SAME ASSET, and it is mandatory in practice: without it the Homebrew
      // Channel installer compares the computed hash against `undefined` and answers
      // `returnValue: false` with "Invalid file checksum". MEASURED ON THE C9, and the file did
      // even get installed, which is worse: success reported as a failure.
      hashAntesDe(corpo, ini, hash, tamHash);
      return 1;
    }
  }
  return 0;
}

#if defined(NV_TPK) || defined(NV_ANDROID)
// Asset whose name ends in `sufixo` (EXACT match, without the AT_SUFIXO2 of the .ipk) and
// the sha256 of the SAME asset (hashAntesDe). Without a digest the asset is ignored: with
// no hash there is no way to trust remote code. Serves the .so of the .tpk and the .apk.
static int acharAnexo(const char *corpo, char *dst, size_t tam, char *hash, size_t tamHash,
                      const char *sufixo) {
  const char *p = corpo;
  const char *chave = "\"browser_download_url\":";
  size_t k = strlen(sufixo);
  dst[0] = 0;
  if (hash && tamHash) hash[0] = 0;
  while ((p = strstr(p, chave)) != NULL) {
    const char *ini;
    size_t n;
    p += strlen(chave);
    while (*p == ' ') p++;
    if (*p != '"') continue;
    ini = ++p;
    while (*p && *p != '"') p++;
    n = (size_t)(p - ini);
    if (n > k && n < tam && !strncmp(ini + n - k, sufixo, k)) {
      char h[80] = "";
      hashAntesDe(corpo, ini, h, sizeof h);
      if (!h[0]) continue;                 // no digest: do not trust
      memcpy(dst, ini, n); dst[n] = 0;
      snprintf(hash, tamHash, "%s", h);
      return 1;
    }
  }
  return 0;
}
#endif

#ifdef NV_ANDROID
// Match the installed variant exactly. Pointer width follows the running
// process, including 32-bit Fire OS on 64-bit hardware.
#ifdef NV_APK_LITE
#if UINTPTR_MAX == UINT32_MAX
#define AT_APK_SUFIXO "-android-lite-armv7.apk"
#else
#define AT_APK_SUFIXO "-android-lite-arm64.apk"
#endif
#else
#define AT_APK_SUFIXO "-android.apk"
#endif
// Casa (18/12/2026): the asset's "size" (the last one before its download url, same object as
// the digest), so the APK download can show a real percentage. GitHub #13: on a slow Wi-Fi the
// card stayed at 0% for minutes and looked stuck. 0 when the JSON has no size.
static long long apkTamNovo;
static long long tamanhoAntesDe(const char *corpo, const char *url) {
  const char *ini = url ? strstr(corpo, url) : NULL, *q = corpo, *d = NULL;
  if (!ini) return 0;
  while (q < ini) {
    const char *r = strstr(q, "\"size\":");
    if (!r || r > ini) break;
    d = r; q = r + 7;
  }
  return d ? strtoll(d + 7, NULL, 10) : 0;
}
static int acharApk(const char *corpo, char *dst, size_t tam, char *hash, size_t tamHash) {
  int ok = acharAnexo(corpo, dst, tam, hash, tamHash, AT_APK_SUFIXO);
  apkTamNovo = ok ? tamanhoAntesDe(corpo, dst) : 0;
  return ok;
}
#endif

#ifdef NV_TPK
// The asset of the libnuvio.so OF THIS ABI and its sha256. A .tpk release attaches ONE
// libnuvio.so (the tpk.sh build is single, ARMv7 softfp, shared by the four packages),
// with the suffix AT_SO_SUFIXO. It matches by EXACT suffix (without the AT_SUFIXO2 of the
// .ipk) and reads the digest of the SAME asset through hashAntesDe. Without the digest it
// ignores the asset: with no hash there is no way to trust remote native code. The 4/5
// (NV_TPK40) runs the lib WITHOUT TLS, which the ELF loader requires: it downloads its own
// asset. "-tpk-arm.so" does not match "-tpk40-arm.so", so one package never takes the lib
// of the other.
#ifdef NV_TPK40
#define AT_SO_SUFIXO "-tpk40-arm.so"
#else
#define AT_SO_SUFIXO "-tpk-arm.so"
#endif
static int acharSo(const char *corpo, char *dst, size_t tam, char *hash, size_t tamHash) {
  return acharAnexo(corpo, dst, tam, hash, tamHash, AT_SO_SUFIXO);
}
#endif

// Casa (2026-12-14): THE NOTES IN THE PERSON'S LANGUAGE (the owner asked for it). The body of the release is
// in English. A release may also carry one small text asset per language, "notes-<iso>.md" ("notes-it.md",
// "notes-de.md"...), with the same Markdown as the top of the body. The url of the one for `iso` goes to `dst`;
// 0 when the release has none, and then the English body stays. The match is on "/notes-<iso>.md" at the END
// of the url, so "release-notes-it.md" or "notes-it.md.sig" never pass.
static int acharNotas(const char *corpo, const char *iso, char *dst, size_t tam) {
  const char *p = corpo;
  const char *chave = "\"browser_download_url\":";
  char sufixo[32];
  size_t k;
  dst[0] = 0;
  if (!corpo || !iso || !iso[0] || !strcmp(iso, "en")) return 0;
  k = (size_t)snprintf(sufixo, sizeof sufixo, "/notes-%s.md", iso);
  if (k >= sizeof sufixo) return 0;
  while ((p = strstr(p, chave)) != NULL) {
    const char *ini;
    size_t n;
    p += strlen(chave);
    while (*p == ' ') p++;
    if (*p != '"') continue;
    ini = ++p;
    while (*p && *p != '"') p++;
    n = (size_t)(p - ini);
    if (n > k && n < tam && !strncmp(ini, "https://", 8) && !strncmp(ini + n - k, sufixo, k)) {
      memcpy(dst, ini, n); dst[n] = 0;
      return 1;
    }
  }
  return 0;
}

// Markdown of the notes -> screen lines. Returns them in `dst`, lines separated by \n.
static void limparNotas(const char *md, char *dst, size_t tam) {
  size_t k = 0;
  const char *p = md;
  int linhas = 0;
  while (*p && k + 2 < tam && linhas < AT_LINHAS_MAX) {
    const char *fim = strchr(p, '\n');
    size_t n = fim ? (size_t)(fim - p) : strlen(p);
    char linha[1024];
    size_t i, j = 0;
    if (n >= sizeof linha) n = sizeof linha - 1;
    memcpy(linha, p, n); linha[n] = 0;
    p = fim ? fim + 1 : p + n;
    // recorta espaco a direita
    while (n > 0 && (linha[n - 1] == ' ' || linha[n - 1] == '\r')) linha[--n] = 0;
    if (!n) continue;
    if (!strncmp(linha, "---", 3)) break;
    // An image (banner, screenshot) is not text on the card: "![x](url)" or <img/<p>.
    if (!strncmp(linha, "![", 2) || !strncmp(linha, "<img", 4) || !strncmp(linha, "<p", 2)) continue;
    if (linha[0] == '#') {
      const char *t = linha;
      while (*t == '#') t++;
      while (*t == ' ') t++;
      // "Notes" e o rodape fixo de toda release: instalar, assinar.
      if (!strncmp(t, "Notes", 5) || !strncmp(t, "Notas", 5)) break;
      j = (size_t)snprintf(linha, sizeof linha, "\x01%s", t);   // \x01 = secao
      if (j >= sizeof linha) j = sizeof linha - 1;
    } else {
      char lim[1024];
      const char *s = linha;
      if (*s == '-' || *s == '*') { s++; while (*s == ' ') s++; j = (size_t)snprintf(lim, sizeof lim, "\xe2\x80\xa2 "); }
      for (i = 0; s[i] && j + 4 < sizeof lim; i++) {
        if (s[i] == '*' || s[i] == '`') continue;
        lim[j++] = s[i];
      }
      lim[j] = 0;
      memcpy(linha, lim, j + 1);
    }
    if (k + j + 1 >= tam) break;
    memcpy(dst + k, linha, j); k += j;
    dst[k++] = '\n';
    linhas++;
  }
  dst[k] = 0;
}

// THE QUERY. With the re-query it can run while the app is already using what the previous
// one found, so everything is read into LOCAL variables and only copied to the globals
// under the mutex, and only when the release is newer than the installed one.
static int fioConsulta(void *arg) {
  char *corpo, *corpoOrig;
  int alfa;
  static char body[8192];          // only one query thread at a time (emCurso)
  char tag[48] = "";
  char lIpk[512] = "", lIpkH[80] = "";
#ifdef NV_TPK
  char lSo[512] = "", lSoH[80] = "";
#endif
#ifdef NV_ANDROID
  char lApk[512] = "", lApkH[80] = "";
#endif
  (void)arg;
  body[0] = 0;
#ifdef NV_VIDAA
  SDL_LockMutex(mtx);
  pronto = 1;
  SDL_UnlockMutex(mtx);
  return 0;  // hosted app e sempre current
#endif
#if defined(NV_NUVIOFY) && !defined(NV_AUTO_UPDATE)
  // Casa (2026-12-13): debug build. emCurso goes back to 0, otherwise the Settings row would say
  // "Searching" forever.
  printf("[atualizacao] debug build, no update check\n"); fflush(stdout);
  SDL_LockMutex(mtx);
  pronto = 1;
  emCurso = 0;
  ultFalhou = 1;
  manualPendente = 0;
  busca = ATUALIZACAO_BUSCA_ERRO;
  SDL_UnlockMutex(mtx);
  return 0;
#endif
  // Casa (2026-12-14): Alpha channel asks for the list of releases and takes the highest non-draft one (pre-releases
  // included); Beta keeps /releases/latest, which GitHub already limits to normal releases.
  // The channel is read ONCE: the person can change it while the request is in flight, and the answer of one channel must
  // not be parsed as the other's.
  alfa = ajustes_canal_alfa();
  corpoOrig = corpo = rede_baixar(alfa ? AT_URL_LISTA : AT_URL, 12);
  if (corpo && alfa) {
    const char *p = corpo, *ini, *fim, *mIni = NULL, *mFim = NULL;
    char mTag[48] = "";
    while (proximoObjeto(p, &ini, &fim)) {
      char t[48] = "", salvo = *fim;
      p = fim;
      *(char *)fim = 0;                      // look only inside this release
      textoJson(ini, "tag_name", t, sizeof t);
      if (t[0] && !jsonVerdadeiro(ini, "draft")) {
        const char *v = t[0] == 'v' ? t + 1 : t;
        const char *mv = mTag[0] == 'v' ? mTag + 1 : mTag;
        if (!mIni || maisNova(v, mv)) { mIni = ini; mFim = fim; snprintf(mTag, sizeof mTag, "%s", t); }
      }
      *(char *)fim = salvo;
      if (!salvo) break;
    }
    if (mIni) {
      *(char *)mFim = 0;                     // the chosen release is now a text of its own; free() uses corpoOrig
      corpo = (char *)mIni;
    } else {
      printf("[atualizacao] canal Alpha: nenhuma release na lista\n"); fflush(stdout);
      free(corpoOrig);
      corpoOrig = corpo = NULL;
    }
  }
  if (!corpo) { printf("[atualizacao] sem resposta do GitHub\n"); fflush(stdout); }
  else {
    textoJson(corpo, "tag_name", tag, sizeof tag);
    textoJson(corpo, "body", body, sizeof body);
    // Casa (2026-12-14): the notes in the language of the interface, when the release has them (acharNotas).
    // Anything wrong (no asset, no answer, an HTML error page, a file too big) keeps the English body.
    { char lNotas[512];
      if (acharNotas(corpo, idioma_iso(ajustes_idioma()), lNotas, sizeof lNotas)) {
        char *t = rede_baixar(lNotas, 8);
        size_t n = t ? strlen(t) : 0;
        if (n > 0 && n < sizeof body && t[0] != '<') { memcpy(body, t, n + 1); }
        printf("[atualizacao] notas em %s: %s\n", idioma_iso(ajustes_idioma()),
               n > 0 && n < sizeof body && t[0] != '<' ? "usadas" : "nao servem, fica o ingles");
        fflush(stdout);
        free(t);
      } }
    // Without an asset for this build's variant, ipkUrl stays empty and podeInstalar() returns
    // 0: the card appears only with the page URL.
    if (AT_INSTALA) acharIpk(corpo, lIpk, sizeof lIpk, lIpkH, sizeof lIpkH, AT_SUFIXO);
#ifdef NV_TPK
    // libnuvio.so asset for the .tpk auto-update (staging by hash).
    acharSo(corpo, lSo, sizeof lSo, lSoH, sizeof lSoH);
#endif
#ifdef NV_ANDROID
    acharApk(corpo, lApk, sizeof lApk, lApkH, sizeof lApkH);
#endif
    free(corpoOrig);
  }
  SDL_LockMutex(mtx);
  // Casa (2026-12-14): this query read a channel that may no longer be the chosen one; do not publish it, the next one will.
  if (repetirBusca) tag[0] = 0;
  if (tag[0]) {
    const char *v = tag[0] == 'v' ? tag + 1 : tag;
    if (!maisNova(v, AT_VERSAO)) {
      // Casa (2026-12-14): nothing newer now (for instance the user went back from Alpha to Beta): forget what an
      // earlier query left, or the card would keep offering a version the channel no longer allows.
      tagNova[0] = 0; notas[0] = 0; ipkUrl[0] = 0; ipkHash[0] = 0;
#ifdef NV_TPK
      soUrl[0] = 0; soHash[0] = 0; soVer[0] = 0;
#endif
#ifdef NV_ANDROID
      apkUrl[0] = 0; apkHash[0] = 0; apkVer[0] = 0;
#endif
    }
    if (maisNova(v, AT_VERSAO)) {
      if (strcmp(v, tagNova) != 0) geracao++;
      snprintf(tagNova, sizeof tagNova, "%s", v);
      limparNotas(body, notas, sizeof notas);
      snprintf(ipkUrl, sizeof ipkUrl, "%s", lIpk);
      snprintf(ipkHash, sizeof ipkHash, "%s", lIpkH);
#ifdef NV_TPK
      snprintf(soUrl, sizeof soUrl, "%s", lSo);
      snprintf(soHash, sizeof soHash, "%s", lSoH);
      // Only the newer version gets in: soVer marks the staged .so and the host compares it with
      // the packaged version before applying it.
      snprintf(soVer, sizeof soVer, "%s", v);
#endif
#ifdef NV_ANDROID
      snprintf(apkUrl, sizeof apkUrl, "%s", lApk);
      snprintf(apkHash, sizeof apkHash, "%s", lApkH);
      snprintf(apkVer, sizeof apkVer, "%s", v);
      apkTam = apkTamNovo;
#endif
    }
    printf("[atualizacao] instalada %s, no GitHub %s%s (consulta %d)\n", AT_VERSAO, v,
           tagNova[0] ? " -- NOVA" : "", consultas + 1);
    fflush(stdout);
  }
  ultFalhou = !tag[0];
  busca = !tag[0] ? ATUALIZACAO_BUSCA_ERRO
        : tagNova[0] ? ATUALIZACAO_BUSCA_NOVA : ATUALIZACAO_BUSCA_EM_DIA;
  if (repetirBusca) busca = ATUALIZACAO_BUSCA_PROCURANDO;   // the answer that counts is the next one's
  else if (manualPendente) { manualPendente = 0; manualAchou = tagNova[0] != 0; }
  consultas++;
  pronto = 1;
  emCurso = 0;
  SDL_UnlockMutex(mtx);
  return 0;
}

// SENDS THE INSTALL TO THE SYSTEM for the release's .ipk.
//
// MEASURED ON THE C9, and it is what brought down the first version of this: the app does
// NOT run as root. The file it writes comes out with uid 5152, and `/usr/bin/luna-send` is
// `-rwx------ root root`; the call died with "can't execute 'luna-send': Permission denied"
// in the nohup log, after having already downloaded 36 MB. Root on this TV is what I have
// over SSH; the app stays in the jail.
//
// What the app can reach: `/usr/bin/luna-send-pub` (-rwxr-xr-x) and, through it, the
// Homebrew Channel service, which THIS one runs as root and exists precisely to install
// ipk. It has the install/uninstall/exec/spawn methods, and install accepts `ipkUrl`, so we
// pass the release URL straight in and do not even download: it downloads, with the 36 MB
// not passing through our heap.
//
// Without the Homebrew Channel installed there is no path at all, and the card goes back to
// being just a warning (see podeInstalar).
static int fioInstalar(void *arg) {
#ifdef NV_DTS_DEBUG
  /* Production release IPKs carry the production ID; never install them from
   * an isolated diagnostic app, including through a stale update card. */
  (void)arg; return 0;
#endif
  char cmd[900];
  (void)arg;
#ifdef NV_VIDAA
  SDL_LockMutex(mtx);
  pronto = 1;
  SDL_UnlockMutex(mtx);
  return 0;  // hosted app e sempre current
#endif
  { char extra[110] = "";
    if (ipkHash[0]) snprintf(extra, sizeof extra, ",\"ipkHash\":\"%s\"", ipkHash);
    snprintf(cmd, sizeof cmd,
      "nohup %s -i -f luna://org.webosbrew.hbchannel.service/install "
      "'{\"ipkUrl\":\"%s\"%s,\"subscribe\":true}' "
      "> %s 2>&1 &", AT_LUNA_PUB, ipkUrl, extra, AT_LOG_INST); }
  printf("[atualizacao] instalando %s\n", ipkUrl);
  fflush(stdout);
  if (system(cmd) != 0) {
    SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx);
    printf("[atualizacao] o instalador nao aceitou o pedido\n"); fflush(stdout);
    return 0;
  }
  // FOLLOWS THE LOG. The service answers through subscribe and luna-send writes each answer
  // to the file; reading the file is simpler and more robust than opening the bus here, and
  // the file is only a few KB.
  //
  // 8-minute ceiling: it is ~36 MB on a TV, and going past that is a sign the answer is no
  // longer coming. Without a ceiling the thread would live forever.
  { Uint32 ate = SDL_GetTicks() + 8 * 60 * 1000;
    while (SDL_GetTicks() < ate) {
      FILE *f = fopen(AT_LOG_INST, "rb");
      SDL_Delay(300);
      if (!f) continue;
      { static char buf[8192];
        size_t n = fread(buf, 1, sizeof buf - 1, f);
        const char *p, *ult;
        float pct = -1.0f;
        char passo[48] = "";
        int fim = 0, erro = 0;
        fclose(f);
        buf[n] = 0;
        // THE FILE GROWS, so what counts is the LAST occurrence of each field: the first is the start
        // of the download, and it would stay frozen.
        for (p = buf, ult = NULL; (p = strstr(p, "\"progress\":")) != NULL; p += 11) ult = p;
        if (ult) pct = (float)atof(ult + 11);
        for (p = buf, ult = NULL; (p = strstr(p, "\"statusText\":")) != NULL; p += 13) ult = p;
        if (ult) {
          const char *ini = strchr(ult + 13, '"');
          if (ini) {
            const char *e = strchr(++ini, '"');
            size_t k = e ? (size_t)(e - ini) : 0;
            if (k && k < sizeof passo) { memcpy(passo, ini, k); passo[k] = 0; }
          }
        }
        if (strstr(buf, "\"finished\": true") || strstr(buf, "\"finished\":true")) fim = 1;
        if (strstr(buf, "\"errorText\"")) erro = 1;
        SDL_LockMutex(mtx);
        if (pct >= 0.0f) instPct = pct;
        if (passo[0]) snprintf(instPasso, sizeof instPasso, "%s", passo);
        if (fim)       estado = AT_PRONTO;
        else if (erro) estado = AT_FALHOU;
        SDL_UnlockMutex(mtx);
        if (fim || erro) {
          printf("[atualizacao] instalador terminou: %s\n", fim ? "ok" : "falhou");
          fflush(stdout);
          return 0;
        } } } }
  SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx);
  printf("[atualizacao] instalador nao respondeu no prazo\n"); fflush(stdout);
  return 0;
}

// 1 when there is something to install: a known target, a release with an attached .ipk,
// and no installation in progress.
// The Homebrew Channel must be ON the device: without it the service does not exist and the
// button would promise what does not happen. Checked once, on first use.
static int temInstalador(void) {
  static int visto = -1;
  FILE *f;
#if defined(NV_AT_INSTALA)
  // In the harness there is no Homebrew Channel on disk to find; whoever forced AT_INSTALA is
  // saying precisely "stage the TV you have".
  return NV_AT_INSTALA;
#endif
  if (visto >= 0) return visto;
  f = fopen(AT_HB_DIR "/appinfo.json", "r");
  visto = f != NULL;
  if (f) fclose(f);
  return visto;
}

static int podeInstalar(void) {
#ifdef NV_DTS_DEBUG
  return 0;
#endif
  return AT_INSTALA && ipkUrl[0] && estado == AT_PARADO && temInstalador();
}

#ifdef NV_TPK
// DOWNLOADS AND STAGES the new libnuvio.so. It is NEVER loaded in-process: it writes
// data/libnuvio.staged.so (+ .sha256 and .ver) and the host memfd-loads it on the next
// startup. The barrier is the sha256: it downloads to data/libnuvio.download, checks the
// hash against soHash (from the release digest, over HTTPS) and only then renames
// atomically. Wrong hash, partial download or write error => deletes everything and stages
// nothing. In doubt, the app keeps the packaged .so.
static int fioBaixarSo(void *arg) {
  char dl[600] = "", so[600] = "", sh[600] = "", vr[600] = "";
  char hex[65] = "", verLocal[32];
  char *buf;
  long n = 0;
  FILE *f;
  int ok = 0;
  (void)arg;
  SDL_LockMutex(mtx); snprintf(verLocal, sizeof verLocal, "%s", soVer); SDL_UnlockMutex(mtx);
  if (!dados_caminho(dl, sizeof dl, "libnuvio.download") ||
      !dados_caminho(so, sizeof so, "libnuvio.staged.so") ||
      !dados_caminho(sh, sizeof sh, "libnuvio.staged.sha256") ||
      !dados_caminho(vr, sizeof vr, "libnuvio.staged.ver")) {
    printf("[atualizacao] sem pasta de dados para encenar a .so\n"); fflush(stdout);
    SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx);
    return 0;
  }
  printf("[atualizacao] baixando libnuvio.so nova (%s)\n", soUrl); fflush(stdout);
  buf = rede_baixar_bin(soUrl, 120, &n);
  if (!buf || n <= 0) {
    printf("[atualizacao] download da .so falhou\n"); fflush(stdout);
    free(buf);
    SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx);
    return 0;
  }
  SDL_LockMutex(mtx); snprintf(instPasso, sizeof instPasso, "Verificando"); SDL_UnlockMutex(mtx);
  at_sha256_hex((const unsigned char *)buf, (size_t)n, hex);
  if (strcasecmp(hex, soHash) != 0) {
    printf("[atualizacao] sha256 NAO confere: baixado %.12s... esperado %.12s...\n", hex, soHash);
    fflush(stdout);
    free(buf);
    SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx);
    return 0;
  }
  // Hash matches: writes the temporary file and renames it atomically. Only after that come
  // the .sha256 and the .ver: if the process dies in the middle, a missing .sha256 makes the
  // host ignore the staging (it re-checks the hash of the staged file).
  f = fopen(dl, "wb");
  if (f) {
    ok = fwrite(buf, 1, (size_t)n, f) == (size_t)n;
    if (fflush(f) != 0) ok = 0;
    fclose(f);
  }
  free(buf);
  if (!ok) {
    printf("[atualizacao] nao consegui gravar %s\n", dl); fflush(stdout);
    unlink(dl);
    SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx);
    return 0;
  }
  if (rename(dl, so) != 0) {
    printf("[atualizacao] rename para staged falhou\n"); fflush(stdout);
    unlink(dl);
    SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx);
    return 0;
  }
  { char linha[80]; snprintf(linha, sizeof linha, "%s\n", hex); dados_gravar("libnuvio.staged.sha256", linha); (void)sh; }
  { char linha[48]; snprintf(linha, sizeof linha, "%s\n", verLocal); dados_gravar("libnuvio.staged.ver", linha); (void)vr; }
  printf("[atualizacao] libnuvio.so %s encenada; aplica no proximo arranque\n", verLocal);
  fflush(stdout);
  SDL_LockMutex(mtx); estado = AT_PRONTO; soEncenada = 1; SDL_UnlockMutex(mtx);
  return 0;
}

// 1 when there is a new libnuvio.so to stage and nothing in progress.
static int podeAtualizarTpk(void) {
  return soUrl[0] && soHash[0] && soVer[0] && estado == AT_PARADO;
}
#else
static int podeAtualizarTpk(void) { return 0; }
#endif

#ifdef NV_ANDROID
// DOWNLOADS THE APK to <dados>/atualizacao/Nuvio-<v>.apk, CHECKS the sha256 against the
// release digest (HTTPS) and hands it to the system installer (NuvioActivity). Wrong hash or
// partial download: deletes it and installs nothing. If the file is already there with the
// right hash (the person went to grant the permission and came back), it does not download
// again. Ends in AT_PARADO when the installer has opened (if they cancel, the card lets them
// try again; if they confirm, the system kills the app).
static void apkFalhou(void) {
  SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx);
}

// Casa (18/12/2026): the APK comes in pieces and the card's bar follows the bytes (GitHub #13: "stuck
// at 0%" on a slow Wi-Fi, where the whole-body download gave no number until the very end).
typedef struct { char *p; long n, cap; long long total; } ApkBalde;
static int apkPedaco(const char *dados, size_t n, void *u) {
  ApkBalde *b = u;
  if (b->n + (long)n + 1 > b->cap) {
    long cap = b->cap ? b->cap : (b->total > 0 && b->total < (400LL << 20) ? (long)b->total + 1 : (8L << 20));
    char *q;
    while (cap < b->n + (long)n + 1) cap *= 2;
    q = realloc(b->p, (size_t)cap);
    if (!q) return 0;
    b->p = q; b->cap = cap;
  }
  memcpy(b->p + b->n, dados, n);
  b->n += (long)n;
  if (b->total > 0) {
    float pct = (float)((double)b->n * 100.0 / (double)b->total);
    if (pct > 99.0f) pct = 99.0f;
    SDL_LockMutex(mtx); instPct = pct; SDL_UnlockMutex(mtx);
  }
  return 1;
}
// Casa (2026-12-18): review. An attempt that breaks halfway keeps what arrived and the next one asks only for the rest
// (Range), so a Wi-Fi that drops every few minutes (GitHub #13) still finishes. A server that ignores Range answers
// 200 with the whole file: the new body then replaces the old part. An error answer (504 page) is thrown away.
// 1 = the whole file is in `b`.
static int baixarApkComProgresso(const char *url, ApkBalde *b) {
  int st = 0, ok;
  long long bytes = 0;
  long ini = b->n;
  char faixa[64];
  const char *cab[2] = { NULL, NULL };
  SDL_LockMutex(mtx); b->total = apkTam; SDL_UnlockMutex(mtx);
  // Casa (18/12/2026): a previous attempt may already hold every byte (curl failed only on the close). Asking for
  // "bytes=<total>-" gets a 416 and all three attempts would fail; the sha256 check downstream still applies.
  if (b->total > 0 && ini >= b->total) return 1;
  if (ini > 0) {
    snprintf(faixa, sizeof faixa, "Range: bytes=%ld-", ini);
    cab[0] = faixa;
    printf("[atualizacao] continuando do byte %ld\n", ini); fflush(stdout);
  }
  ok = rede_baixar_fluxo(url, 900, ini > 0 ? cab : NULL, apkPedaco, b, 400LL << 20, &st, &bytes);
  if (st == 200 && ini > 0) {   // Range ignored: the whole file came after the old part
    memmove(b->p, b->p + ini, (size_t)(b->n - ini));
    b->n -= ini;
  } else if (st != 200 && st != 206) {
    b->n = ini;                 // error page or no answer: keep only what was good before
  }
  // Casa (2026-12-18): review. No answer at all (libcurl not ready on this box): the old whole-body path, which also
  // has the Android HTTP fallback.
  if (!ok && st == 0 && bytes == 0 && b->n == 0) {
    long n = 0;
    char *p = rede_baixar_bin(url, 900, &n);
    if (p && n > 0) { free(b->p); b->p = p; b->n = n; b->cap = n; return 1; }
    free(p);
    return 0;
  }
  if (!ok) return 0;
  return b->total <= 0 || b->n >= b->total;
}

static int fioInstalarApk(void *arg) {
  char dir[600] = "", nome[96], rel[128], arq[600] = "", hex[65] = "", ver[32], hash[80];
  char *buf = NULL;
  long n = 0;
  int ok = 0, r;
  FILE *f;
  (void)arg;
  SDL_LockMutex(mtx);
  snprintf(ver, sizeof ver, "%s", apkVer);
  snprintf(hash, sizeof hash, "%s", apkHash);
  apkPerm = 0;
  SDL_UnlockMutex(mtx);
  snprintf(nome, sizeof nome, "Nuvio-%s.apk", ver);
  snprintf(rel, sizeof rel, "atualizacao/%s", nome);
  if (!dados_caminho(dir, sizeof dir, "atualizacao") || !dados_caminho(arq, sizeof arq, rel)) {
    printf("[atualizacao] sem pasta de dados para o APK\n"); fflush(stdout);
    apkFalhou(); return 0;
  }
  mkdir(dir, 0755);
  if (!android_preparar_apk(arq)) { apkFalhou(); return 0; }
  // Ja baixado e conferido numa tentativa anterior?
  f = fopen(arq, "rb");
  if (f) {
    long t;
    fseek(f, 0, SEEK_END); t = ftell(f); fseek(f, 0, SEEK_SET);
    if (t > 0 && (buf = malloc((size_t)t)) != NULL) {
      if (fread(buf, 1, (size_t)t, f) == (size_t)t) {
        at_sha256_hex((const unsigned char *)buf, (size_t)t, hex);
        ok = strcasecmp(hex, hash) == 0;
      }
      free(buf); buf = NULL;
    }
    fclose(f);
    if (!ok) unlink(arq);
  }
  if (!ok) {
    printf("[atualizacao] baixando o APK (%s)\n", apkUrl); fflush(stdout);
    // THREE ATTEMPTS. Right after a new attachment GitHub answered 504 for a few minutes (measured
    // on 01/10/2026 with 1.6.5: the old .ipk downloaded, the freshly uploaded .apk gave 504, and
    // the same URL worked 30 s later).
    { int tent;
      ApkBalde balde;
      memset(&balde, 0, sizeof balde);
      SDL_LockMutex(mtx); instPct = 0.0f; SDL_UnlockMutex(mtx);
      for (tent = 0; tent < 3; tent++) {
        if (tent) { printf("[atualizacao] tentando de novo em %d s\n", 10 * tent); fflush(stdout); SDL_Delay(10000u * (unsigned)tent); }
        if (baixarApkComProgresso(apkUrl, &balde) && balde.n > 0) break;
      }
      if (tent < 3) { buf = balde.p; n = balde.n; }
      else { free(balde.p); buf = NULL; n = 0; } }
    if (!buf || n <= 0) {
      printf("[atualizacao] download do APK falhou\n"); fflush(stdout);
      free(buf); apkFalhou(); return 0;
    }
    SDL_LockMutex(mtx); instPct = 100.0f; snprintf(instPasso, sizeof instPasso, "Verificando"); SDL_UnlockMutex(mtx);
    at_sha256_hex((const unsigned char *)buf, (size_t)n, hex);
    if (strcasecmp(hex, hash) != 0) {
      printf("[atualizacao] sha256 do APK NAO confere: baixado %.12s... esperado %.12s...\n", hex, hash);
      fflush(stdout);
      free(buf); apkFalhou(); return 0;
    }
    f = fopen(arq, "wb");
    ok = 0;
    if (f) {
      ok = fwrite(buf, 1, (size_t)n, f) == (size_t)n;
      if (fflush(f) != 0) ok = 0;
      fclose(f);
    }
    free(buf);
    if (!ok) {
      printf("[atualizacao] nao consegui gravar %s\n", arq); fflush(stdout);
      unlink(arq); apkFalhou(); return 0;
    }
  }
  SDL_LockMutex(mtx); snprintf(instPasso, sizeof instPasso, "Install"); SDL_UnlockMutex(mtx);
  // Swapping the package kills the process with no clean exit: it writes the "fim" farewell
  // BEFORE, so that safe mode does not count the update as a crash. The Activity undoes it if
  // the installer is cancelled and the app keeps running.
  dados_despedida_fim();
  r = android_instalar_apk(arq);
  SDL_LockMutex(mtx);
  if (r == 0) estado = AT_FALHOU;
  else { estado = AT_PARADO; apkPerm = (r == 2); }
  SDL_UnlockMutex(mtx);
  if (r == 2) {   // only the permission screen opened: nothing was installed, undoes the farewell
    char d[600];
    if (dados_caminho(d, sizeof d, "despedida.txt")) unlink(d);
  }
  return 0;
}

static int podeAtualizarApk(void) {
  return apkUrl[0] && apkHash[0] && apkVer[0] && estado == AT_PARADO;
}
#else
static int podeAtualizarApk(void) { return 0; }
#endif

// Is there an action button (install .ipk on the LG, or stage a new .so on the .tpk)?
static int podeAgir(void) { return podeInstalar() || podeAtualizarTpk() || podeAtualizarApk(); }

// How much can be scrolled: what is left of the notes beyond the window. 0 = everything fits.
static float rolarMax(void) {
  float m = notasH - vistaH;
  return m > 0.0f ? m : 0.0f;
}

// Each opening starts from the top of the notes and with focus on the update button.
static void reiniciarVista(void) {
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueNotas);
#endif
  foco = 0;
  rolar = rolarAlvo = 0.0f;
}

int atualizacao_agenda_vence(long rel, long relUlt, Uint32 tk, Uint32 tkUlt,
                             Uint32 tkNaoAntes, int jaConsultou, int falhou) {
  long intervaloS = falhou ? AT_REPETIR_FALHA_S : AT_INTERVALO_S;
  Uint32 desdeTk = tk - tkUlt;
  if (!jaConsultou) return 1;                        // a primeira, com a home de pe
  if ((Sint32)(tk - tkNaoAntes) < 0) return 0;       // just came back from the background
  if (desdeTk < AT_MIN_ENTRE_MS) return 0;           // nunca em rajada
  if (desdeTk >= (Uint32)intervaloS * 1000u) return 1;  // o app ficou aberto o tempo todo
  // Wall clock: it keeps going while the TV sleeps. Backwards = time was corrected after the last
  // query; there is no way to know how much time passed, so it queries.
  if (rel < relUlt || rel - relUlt >= intervaloS) return 1;
  return 0;
}

// Starts the thread. Call only with the mutex created and nothing in progress.
static void disparar(void) {
  SDL_Thread *t;
  SDL_LockMutex(mtx);
  if (emCurso) { SDL_UnlockMutex(mtx); return; }
  emCurso = 1;
  repetirBusca = 0;
  disparos++;
  ultRel = (long)time(NULL);
  ultTk = SDL_GetTicks();
  if (busca != ATUALIZACAO_BUSCA_NOVA) busca = ATUALIZACAO_BUSCA_PROCURANDO;
  SDL_UnlockMutex(mtx);
  t = SDL_CreateThread(fioConsulta, "nv-atualizacao", NULL);
  if (t) { SDL_DetachThread(t); fio = t; }
  else {
    SDL_LockMutex(mtx);
    emCurso = 0; ultFalhou = 1; busca = ATUALIZACAO_BUSCA_ERRO;
    if (manualPendente) { manualPendente = 0; manualAchou = 0; }
    SDL_UnlockMutex(mtx);
  }
}

// DOES NOT RE-QUERY with the card open, installing, or with the .so already staged: the query
// would rewrite the URL/hash that the installer is using.
static int podeReconsultar(void) {
  return !aberto && estado != AT_INSTALANDO && estado != AT_PRONTO && !soEncenada;
}

void atualizacao_verificar(void) {
#ifdef NV_DTS_DEBUG
  return; /* Debug IPKs are installed explicitly, outside production updates. */
#endif
  static long ultChamada;
  long rel = (long)time(NULL);
  int vence;
  if (!mtx) mtx = SDL_CreateMutex();
  if (!mtx) return;
  // COMING BACK FROM THE BACKGROUND WITHOUT AN EVENT. Not every platform tells the C side (the
  // .NET host of the .tpk does not pass on OnResume; on webOS the relaunch is not guaranteed as
  // a window event). A gap of more than 2 min on the wall clock between two home frames is the
  // same signal: the TV slept or the app left the home screen. An overdue query waits a little,
  // the same way.
  if (ultChamada && (rel - ultChamada > 120 || rel < ultChamada)) atualizacao_retomou();
  ultChamada = rel;
  if (!podeReconsultar()) return;
  SDL_LockMutex(mtx);
  vence = !emCurso && atualizacao_agenda_vence(rel, ultRel, SDL_GetTicks(), ultTk,
                                               naoAntesTk, disparos > 0, ultFalhou);
  SDL_UnlockMutex(mtx);
  if (vence) disparar();
}

void atualizacao_procurar_agora(void) {
#ifdef NV_DTS_DEBUG
  return;
#endif
  if (!mtx) mtx = SDL_CreateMutex();
  if (!mtx || !podeReconsultar()) return;
  SDL_LockMutex(mtx);
  manualPendente = 1; manualAchou = 0; manualIlha = 1;
  busca = ATUALIZACAO_BUSCA_PROCURANDO;
  repetirBusca = emCurso;
  // Back on Beta: a pre-release found earlier is no longer on offer, even if this query gets no answer.
  if (!ajustes_canal_alfa() && strchr(tagNova, '-')) {
    tagNova[0] = 0;
#ifdef NV_ANDROID
    apkUrl[0] = 0; apkHash[0] = 0; apkVer[0] = 0;
#endif
  }
  SDL_UnlockMutex(mtx);
  disparar();   // does nothing while one is running: repetirBusca brings it back (atualizacao_atualizar)
}

int atualizacao_busca(void) {
  int b;
  if (!mtx) return ATUALIZACAO_BUSCA_NADA;
  SDL_LockMutex(mtx); b = busca; SDL_UnlockMutex(mtx);
  return b;
}

int atualizacao_busca_achou(void) {
  int r;
  if (!mtx) return 0;
  SDL_LockMutex(mtx); r = manualAchou; manualAchou = 0; SDL_UnlockMutex(mtx);
  return r;
}

void atualizacao_retomou(void) {
  if (!mtx) return;               // has not queried yet: the home screen does the first one
  SDL_LockMutex(mtx);
  naoAntesTk = SDL_GetTicks() + AT_ESPERA_RETOMAR_MS;
  SDL_UnlockMutex(mtx);
}

#ifdef AJUSTES_TESTE
// tests/ajustes_shot.c (NUVIO_AJUSTES_ATUALIZAR): photographs the Settings line on each answer
// with no network. `tag` "" = no known newer version.
void atualizacao_teste_estado(int b, const char *tag) {
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  busca = b;
  snprintf(tagNova, sizeof tagNova, "%s", tag ? tag : "");
  SDL_UnlockMutex(mtx);
}
#endif

// THE PILL THE CARD IS BORN FROM: the island of the previous frame (the warning the person
// pressed, or the clock). With no island on screen (clock off), a pill in the usual corner.
// Reopening in the middle of the retreat continues from there.
static void origemDaIlha(void) {
  float x, y, w, h;
  // The pill comes from the island, which is an enlarged layer (virtual screen, escala.h); the
  // card (1300x1008) does not fit enlarged and stays at 1080p: the origin goes to the real screen.
  if (ilha_rect(&x, &y, &w, &h) && w > 1.0f && h > 1.0f) {
    float e = gfx_escala_ui();
    origem = (GfxRect){ x * e, y * e, w * e, h * e };
  }
  else if (origem.w <= 0.0f) origem = (GfxRect){ ajustes_conteudo_x(), NV_ILHA_Y, 220.0f, NV_ILHA_H_ABERTA };
}
static void nascer(void) {
  if (cartaoT < 0.02f) { origemDaIlha(); cartaoT = 0.0f; cartaoV = 0.0f; conteudoA = 0.0f; }
  abriuEm = SDL_GetTicks();
}

void atualizacao_mostrar_se_houver(void) {
  char *visto;
  int g;
  if (aberto || !mtx) return;
  SDL_LockMutex(mtx);
  if (!pronto || !tagNova[0] || geracaoVista == geracao) { SDL_UnlockMutex(mtx); return; }
  g = geracao;
  SDL_UnlockMutex(mtx);
  geracaoVista = g;
  visto = dados_ler(AT_ARQ);
  if (visto) {
    int igual = !strncmp(visto, tagNova, strlen(tagNova)) &&
                (visto[strlen(tagNova)] == '\n' || visto[strlen(tagNova)] == 0);
    free(visto);
    if (igual) return;
  }
  aberto = 1;
  nascer();
  reiniciarVista();
}

// Closes and NOTES the version seen: the card appears once per tag.
static void fechar(void) {
  char s[40];
  aberto = 0;
  snprintf(s, sizeof s, "%s\n", tagNova);
  dados_gravar(AT_ARQ, s);
}

void atualizacao_abrir(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (tagNova[0]) { aberto = 1; geracaoVista = geracao; nascer(); reiniciarVista(); }
  SDL_UnlockMutex(mtx);
}

void atualizacao_evento(const SDL_Event *e) {
#ifdef NV_TOUCH_UI
  if (toquerol_navegacao(e)) {
    if (toquerol_livre(&toqueNotas)) rolarAlvo = rolar;
    toquerol_limpar(&toqueNotas);
  }
#endif
  SDL_Keycode k;
  if (!aberto || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // BACK ALWAYS CLOSES, including during the download: whoever gave up midway is not stuck staring
  // at a bar. The thread ends on its own and, if it gets as far as installing, the system kills
  // the app anyway.
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) { fechar(); return; }
  // UP/DOWN SCROLL THE NOTES, in any state (including downloading): the footer does not depend on
  // them, so scrolling never takes the button off the screen.
  if (k == SDLK_UP || k == SDLK_DOWN) {
    rolarAlvo += k == SDLK_DOWN ? AT_PASSO : -AT_PASSO;
    if (rolarAlvo > rolarMax()) rolarAlvo = rolarMax();
    if (rolarAlvo < 0.0f) rolarAlvo = 0.0f;
    return;
  }
  if (estado == AT_INSTALANDO) return;
  if (estado == AT_PRONTO && soEncenada &&
      (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)) {
    SDL_Event q;
    printf("[atualizacao] reiniciar agora: encerrando para o host carregar a lib nova\n");
    fflush(stdout);
    memset(&q, 0, sizeof q);
    q.type = SDL_QUIT;
    SDL_PushEvent(&q);
    fechar();
    return;
  }
  if (podeAgir() && (k == SDLK_LEFT || k == SDLK_RIGHT)) {
    foco = k == SDLK_LEFT ? 0 : 1;
    return;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE ||
      k == SDLK_DELETE) {
    if (podeInstalar() && foco == 0) {
      SDL_Thread *t;
      SDL_LockMutex(mtx); estado = AT_INSTALANDO; SDL_UnlockMutex(mtx);
      t = SDL_CreateThread(fioInstalar, "nv-instalar", NULL);
      if (t) { SDL_DetachThread(t); fioInst = t; }
      else { SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx); }
      return;
    }
#ifdef NV_TPK
    if (podeAtualizarTpk() && foco == 0) {
      SDL_Thread *t;
      SDL_LockMutex(mtx); estado = AT_INSTALANDO; SDL_UnlockMutex(mtx);
      t = SDL_CreateThread(fioBaixarSo, "nv-baixar-so", NULL);
      if (t) { SDL_DetachThread(t); fioInst = t; }
      else { SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx); }
      return;
    }
#endif
#ifdef NV_ANDROID
    if (podeAtualizarApk() && foco == 0) {
      SDL_Thread *t;
      SDL_LockMutex(mtx); estado = AT_INSTALANDO; instPct = 0.0f; instPasso[0] = 0; SDL_UnlockMutex(mtx);
      t = SDL_CreateThread(fioInstalarApk, "nv-instalar-apk", NULL);
      if (t) { SDL_DetachThread(t); fioInst = t; }
      else { SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx); }
      return;
    }
#endif
    fechar();
  }
}


// THE STEP THE INSTALLER IS ON, for the steps Download · Check · Install: 0 downloading, 1 checking
// (the sha256 of the .so/.apk, or the "Verificando" of the LG), 2 installing, 3 all done. The text
// comes from whoever installs (instPasso).
static int etapaDe(int est, const char *passo) {
  if (est == AT_PRONTO) return 3;
  if (!strncmp(passo, "Install", 7)) return 2;
  if (!strncmp(passo, "Verif", 5)) return 1;
  return 0;
}
static const char *fraseDaEtapa(int etapa) {
  return etapa == 1 ? i18n("Conferindo o arquivo...")
       : etapa == 2 ? i18n("Instalando...")
       : i18n("Baixando a atualização...");
}
// The bar: the installer's number. Once the download is past, the whole file has arrived: with no
// number from the installer (the .tpk and the .apk do not report one), the bar is full instead of
// going back to zero.
static float pctDaEtapa(int etapa, float pct) {
  if (etapa >= 1 && pct <= 0.0f) pct = 100.0f;
  if (pct < 0.0f) pct = 0.0f;
  if (pct > 100.0f) pct = 100.0f;
  return pct;
}

int atualizacao_cobre_ilha(void) { return aberto || cartaoT > 0.02f; }

void atualizacao_atualizar(float dt, Uint32 agora) {
  // BACK CLOSES THE CARD IN THE MIDDLE OF THE DOWNLOAD (see atualizacao_evento) and the thread goes
  // on: without this the person would not know whether it was still downloading. The bar moves to the
  // clock island while the card is closed (mockup v2-upd-ilha: icon, the step phrase, the track and
  // the percentage); when done, it becomes a short warning.
  { static int estAnt;
    int est; float pct; char passo[48];
    if (mtx) SDL_LockMutex(mtx);
    est = estado; pct = instPct; snprintf(passo, sizeof passo, "%s", instPasso);
    if (mtx) SDL_UnlockMutex(mtx);
    if (!aberto && est == AT_INSTALANDO) {
      int etapa = etapaDe(est, passo);
      ilha_atividade_ex(fraseDaEtapa(etapa),
                        pct < 0.0f && etapa == 0 ? -1.0f : pctDaEtapa(etapa, pct) / 100.0f, "aj_download");
    }
    if (!aberto && estAnt == AT_INSTALANDO && est == AT_PRONTO)
      ilha_avisar("atualizacao", ILHA_OK, NULL, i18n("Atualizado. Feche e abra o app para usar."), 7000u, 0);
    estAnt = est; }
  // THE QUERY REQUESTED IN SETTINGS speaks through the island: the activity while GitHub does not
  // answer and, at the end, "Em dia" (or the neutral one with no answer). With a new version it is
  // the card that speaks, and Settings opens it.
  if (mtx) {
    int repete;
    SDL_LockMutex(mtx);
    repete = repetirBusca && !emCurso;
    SDL_UnlockMutex(mtx);
    if (repete) disparar();
  }
  if (manualIlha) {
    int b = atualizacao_busca();
    if (b == ATUALIZACAO_BUSCA_PROCURANDO) ilha_atividade_ex(i18n("Procurando atualização…"), -1.0f, "");
    else {
      manualIlha = 0;
      if (b == ATUALIZACAO_BUSCA_EM_DIA) {
        char t[160];
        IlhaAvisoEx e;
        memset(&e, 0, sizeof e);
        snprintf(t, sizeof t, i18n("Você está na versão mais recente (%s)"), AT_VERSAO);
        e.chave = "atualizacao"; e.tipo = ILHA_OK; e.icone = "check"; e.texto = t;
        e.kicker = i18n("Em dia"); e.ms = 6000u;
        ilha_avisar_ex(&e);
      } else if (b == ATUALIZACAO_BUSCA_ERRO)
        ilha_avisar("atualizacao", ILHA_INFO, NULL, i18n("Não deu para consultar agora"), 6000u, 0);
    }
  }
  // CLOSING, the shape goes back to the pill WHERE IT IS NOW (with the download in progress, it is
  // already the activity one).
  if (!aberto) origemDaIlha();
  if (!aberto && cartaoT < 0.02f && conteudoA < 0.01f) {
    cartaoT = cartaoV = conteudoA = 0.0f;
    return;
  }
  if (dt > 0.05f) dt = 0.05f;
  if (anim_politica_reduzida || ajustes_animacoes_reduzidas()) {
    cartaoT = aberto ? 1.0f : 0.0f; cartaoV = 0.0f; conteudoA = aberto ? 1.0f : 0.0f;
  } else {
    int k;
    float alvo = aberto ? 1.0f : 0.0f;
    for (k = 0; k < 4; k++) {
      float h = dt * 0.25f, ac = AT_MOLA_W * AT_MOLA_W * (alvo - cartaoT) - 2.0f * AT_MOLA_Z * AT_MOLA_W * cartaoV;
      cartaoV += ac * h;
      cartaoT += cartaoV * h;
    }
    // Opening, the text comes in 80 ms after the shape; closing, it leaves before it (the pill never
    // shrinks with the card's text inside).
    conteudoA = anim_mola(conteudoA,
                          aberto && (Sint32)(agora - abriuEm) >= (Sint32)AT_CONTEUDO_MS ? 1.0f : 0.0f,
                          dt, aberto ? 12.0f : 30.0f);
  }
  if (!aberto && cartaoT < 0.0f) { cartaoT = 0.0f; cartaoV = 0.0f; }
  // Smooth but short scrolling (~120 ms to arrive): whoever holds the arrow wants to see the text
  // move, not wait.
#ifdef NV_TOUCH_UI
  if (!toquerol_livre(&toqueNotas))
#endif
  { float d = rolarAlvo - rolar, f = dt * 1000.0f / 120.0f;
    if (f > 1.0f) f = 1.0f;
    rolar = (d > -0.5f && d < 0.5f) ? rolarAlvo : rolar + d * f; }
}

// The final rectangle, at the corner of the pill: aligned to its left edge, or to its right when
// the island sits on the right side (it grows to the left).
static GfxRect cartaoAlvo(void) {
  GfxRect c = { origem.x, origem.y, AT_W, AT_H };
  if (origem.x + origem.w * 0.5f > NV_TELA_W * 0.5f) c.x = origem.x + origem.w - AT_W;
  if (c.x + c.w > NV_TELA_W - NV_FOLHA_MARGEM) c.x = NV_TELA_W - NV_FOLHA_MARGEM - c.w;
  if (c.x < NV_FOLHA_MARGEM) c.x = NV_FOLHA_MARGEM;
  if (c.y + c.h > NV_TELA_H - NV_FOLHA_MARGEM) c.y = NV_TELA_H - NV_FOLHA_MARGEM - c.h;
  if (c.y < NV_FOLHA_MARGEM) c.y = NV_FOLHA_MARGEM;
  return c;
}

// --- card pieces (measured from the mockup) ----------------------------------------
// The mockup's light text: #F3F2EF, with the CSS opacity on the alpha.
#define AT_TX 243, 242, 239

// <kbd> 36 de altura (18/700, minimo 40, recuo 9) + rotulo 20 a 50%, vao 10.
static float kbd(float x, float yc, const char *tecla, const char *rotulo, float a) {
  TxtLinha k = txt_linha(TXT_AJ_CHIP, tecla, AT_TX, 255);
  TxtLinha l = txt_linha(TXT_AJ_TEXTO, rotulo, AT_TX, 255);
  float kw = (float)k.w + 18.0f;
  if (kw < 40.0f) kw = 40.0f;
  if (x > -9000.0f && a > 0.002f) {
    GfxRect r = { x, yc - 18.0f, kw, 36.0f };
    if (ajustes_vidro()) gfx_cor(r, 0.5f, 1, 1, 1, 0.09f * a);
    else gfx_cor(r, 0.5f, 0.141f, 0.149f, 0.173f, a);
    txt_desenhar_alpha(k, x + (kw - (float)k.w) * 0.5f, yc - (float)k.h * 0.5f, a * 0.82f);
    txt_desenhar_alpha(l, x + kw + 10.0f, yc - (float)l.h * 0.5f, a * 0.50f);
  }
  return kw + 10.0f + (float)l.w;
}
// Dicas lado a lado (vao 24), alinhadas pela BORDA DIREITA xDir.
static void dicas(float xDir, float yc, const char *const *t, const char *const *r, int n, float a) {
  float tot = 0.0f, x;
  int i;
  for (i = 0; i < n; i++) tot += kbd(-10000.0f, yc, t[i], r[i], 0.0f) + (i ? 24.0f : 0.0f);
  x = xDir - tot;
  for (i = 0; i < n; i++) x += kbd(x, yc, t[i], r[i], a) + 24.0f;
}

// POINTER (#99): focus through the same variable as the arrows (only with the two buttons on
// screen, like the arrows); the OK from a click still goes through atualizacao_evento.
static void ponteiroBotao(int i, int b) {
  (void)b;
  if (!aberto || estado == AT_INSTALANDO || !podeAgir() || (i != 0 && i != 1)) return;
  foco = i;
}
int atualizacao_teste_foco(void) { return foco; }

// Card button: primary 72 (26/600, indent 34, icon 26) or secondary 64 (24/600, indent 28).
// Focused = full pill in the accent; otherwise white 8%.
static float botaoAt(float x, float yc, int primario, const char *rotulo, const char *icone,
                     float icT, float foco, float a) {
  TxtEstilo es = primario ? TXT_G28B : TXT_G26B;
  float h = primario ? 72.0f : 64.0f, pad = primario ? 34.0f : 28.0f;
  TxtLinha l;
  float w, tx;
  int c;
  c = foco > 0.5f ? plrui_tinta() : 243;
  l = txt_linha(es, rotulo, c, c, c, 255);
  w = pad * 2.0f + (float)l.w + (icone ? icT + 10.0f : 0.0f);
  if (x < -9000.0f) return w;
  { GfxRect r = { x, yc - h * 0.5f, w, h };
    if (foco > 0.5f) plrui_pilula_foco(r, a);
    else plrui_botao_repouso(r, a); }
  tx = x + pad;
  if (icone) {
    float k = (float)c / 255.0f;
    gfx_icone((GfxRect){ tx, yc - icT * 0.5f, icT, icT }, icone, k, k, k, a);
    tx += icT + 10.0f;
  }
  txt_desenhar_alpha(l, tx, yc - (float)l.h * 0.5f, foco > 0.5f ? a : a * 0.88f);
  return w;
}

// THE STEPS Download · Check · Install (mockup passosAt): a 30-unit disc. Done = accent at 22%
// with the check; the current one = a dot in the accent with a halo; the next = white 7% with
// the number. `falhou` >= 0 marks that one in red with the x.
static void etapas(float x, float yc, int atual, int falhou, float a) {
  const char *rot[3];
  float ar, ag, ab;
  int i;
  rot[0] = i18n("Baixar"); rot[1] = i18n("Conferir"); rot[2] = i18n("Instalar");
  ajustes_acento(&ar, &ag, &ab);
  for (i = 0; i < 3; i++) {
    GfxRect d = { x, yc - 15.0f, 30.0f, 30.0f };
    int feito = falhou >= 0 ? i < falhou : i < atual;
    int vez = falhou < 0 && i == atual, erro = i == falhou;
    TxtLinha t;
    float op;
    if (i) {
      gfx_cor((GfxRect){ x, yc - 1.0f, 40.0f, 2.0f }, 0.0f, 1, 1, 1, 0.14f * a);
      x += 40.0f + 14.0f;
      d.x = x;
    }
    if (erro) {
      gfx_cor(d, 0.5f, 0.898f, 0.325f, 0.294f, 0.20f * a);
      gfx_icone((GfxRect){ x + 7.0f, yc - 8.0f, 16.0f, 16.0f }, "aj_x", 0.898f, 0.325f, 0.294f, a);
    } else if (feito) {
      gfx_cor(d, 0.5f, ar, ag, ab, 0.22f * a);
      gfx_icone((GfxRect){ x + 7.0f, yc - 8.0f, 16.0f, 16.0f }, "aj_check", ar, ag, ab, a);
    } else if (vez) {
      gfx_cor((GfxRect){ x + 3.0f, yc - 12.0f, 24.0f, 24.0f }, 0.5f, ar, ag, ab, 0.22f * a);
      gfx_cor((GfxRect){ x + 9.0f, yc - 6.0f, 12.0f, 12.0f }, 0.5f, ar, ag, ab, a);
    } else {
      char n[4];
      TxtLinha tn;
      gfx_cor(d, 0.5f, 1, 1, 1, 0.07f * a);
      snprintf(n, sizeof n, "%d", i + 1);
      tn = txt_linha(TXT_ILHA_HORA, n, AT_TX, 255);
      txt_desenhar_alpha(tn, x + (30.0f - (float)tn.w) * 0.5f, yc - (float)tn.h * 0.5f, a * 0.38f);
    }
    x += 30.0f + 10.0f;
    if (erro) {
      t = txt_linha(TXT_ILHA_CORPO, rot[i], 229, 83, 75, 255); op = 1.0f;
    } else if (vez) {
      t = txt_linha(TXT_ILHA_ITEM, rot[i], 255, 255, 255, 255); op = 1.0f;
    } else {
      t = txt_linha(TXT_ILHA_CORPO, rot[i], AT_TX, 255); op = feito ? 0.60f : 0.38f;
    }
    txt_desenhar_alpha(t, x, yc - (float)t.h * 0.5f, a * op);
    x += (float)t.w + 14.0f;
  }
}

// The QR of the release page (src/qr.c), in a texture with 3 modules of quiet zone (the mockup's).
// Generated once.
static GLuint texQr;
static GLuint qrPagina(void) {
  Qr q;
  int lado, xq, yq;
  unsigned char *px;
  if (texQr) return texQr;
  if (!qr_gerar(&q, AT_PAGINA)) return 0;
  lado = q.lado + 6;
  px = (unsigned char *)malloc((size_t)lado * lado * 3);
  if (!px) return 0;
  memset(px, 255, (size_t)lado * lado * 3);
  for (yq = 0; yq < q.lado; yq++)
    for (xq = 0; xq < q.lado; xq++)
      if (qr_modulo(&q, xq, yq)) {
        size_t k = ((size_t)(yq + 3) * lado + (xq + 3)) * 3;
        px[k] = 11; px[k + 1] = 12; px[k + 2] = 14;
      }
  glGenTextures(1, &texQr);
  glBindTexture(GL_TEXTURE_2D, texQr);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, lado, lado, 0, GL_RGB, GL_UNSIGNED_BYTE, px);
  // NEAREST: a blurred module with its neighbor is unreadable for the camera.
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);
  free(px);
  return texQr;
}

// The address without "https://" (what fits on the line and what gets typed).
static const char *paginaCurta(void) {
  const char *p = AT_PAGINA;
  return !strncmp(p, "https://", 8) ? p + 8 : p;
}

// ONE LINE OF NOTES already wrapped, with the fade at the end of the window (the mockup's mask:
// opaque up to 75% of the height, transparent at the bottom edge).
static float fadeNotas(float yMeio, float topo, float vista) {
  float ini = topo + vista * 0.75f, f;
  if (yMeio <= ini) return 1.0f;
  f = 1.0f - (yMeio - ini) / (vista * 0.25f);
  return f < 0.0f ? 0.0f : f;
}
// Breaks `s` into lines of up to `larg` and draws each one with its own fade. Returns the height
// used (lines x AT_LEADING). Same break as txt_bloco (txt_token_tam: a word, or one CJK character).
static float notasBloco(TxtEstilo es, const char *s, float x, float y, float larg,
                        float topo, float vista, float op, float a) {
  char linha[512];
  const char *p = s;
  float usado = 0.0f;
  int n = 0, espacoAntes = 0;
  linha[0] = 0;
  while (*p && n < AT_ITEM_LINHAS) {
    const char *ini = p;
    size_t np, nl;
    char tent[512];
    int esp;
    p += txt_token_tam(p);
    if (p == ini) p++;
    np = (size_t)(p - ini);
    esp = *p == ' ';
    while (*p == ' ') p++;
    nl = strlen(linha);
    if (nl + np + 2 >= sizeof tent) break;
    memcpy(tent, linha, nl);
    if (nl && espacoAntes) tent[nl++] = ' ';
    memcpy(tent + nl, ini, np);
    tent[nl + np] = 0;
    if (linha[0] && (float)txt_largura(es, tent) > larg) {
      float ym = y + usado + AT_LEADING * 0.5f;
      if (ym > topo - AT_LEADING && ym < topo + vista + AT_LEADING) {
        TxtLinha l = txt_linha(es, linha, AT_TX, 255);
        txt_desenhar_alpha(l, x, ym - (float)l.h * 0.5f, a * op * fadeNotas(ym, topo, vista));
      }
      usado += AT_LEADING; n++;
      memcpy(linha, ini, np); linha[np] = 0;
    } else memcpy(linha, tent, strlen(tent) + 1);
    espacoAntes = esp;
  }
  if (linha[0] && n < AT_ITEM_LINHAS) {
    float ym = y + usado + AT_LEADING * 0.5f;
    if (ym > topo - AT_LEADING && ym < topo + vista + AT_LEADING) {
      TxtLinha l = txt_linha(es, linha, AT_TX, 255);
      txt_desenhar_alpha(l, x, ym - (float)l.h * 0.5f, a * op * fadeNotas(ym, topo, vista));
    }
    usado += AT_LEADING;
  }
  return usado;
}

// THE SUMMARY: the first paragraph of the notes, when it comes before any section ("Where to watch
// in the source picker, ..."), lives in the header and does not scroll. Returns its length in
// `notas` (0 = there is none) and copies it into `dst`.
static size_t resumoDasNotas(char *dst, size_t tam) {
  const char *fim = strchr(notas, '\n');
  size_t n = fim ? (size_t)(fim - notas) : strlen(notas);
  dst[0] = 0;
  if (!n || notas[0] == '\x01' || !strncmp(notas, "\xe2\x80\xa2 ", 4)) return 0;
  if (n >= tam) n = tam - 1;
  memcpy(dst, notas, n); dst[n] = 0;
  return fim ? (size_t)(fim - notas) + 1 : strlen(notas);
}

void atualizacao_desenhar(Uint32 agora) {
  GfxRect C, R;
  float t, tr, rpx, raio, a, ca, x, y, w, cr, cg, cb;
  int est, etapa, falhaEm = -1;
  float pct;
  char passo[48], buf[200], resumo[512];
  size_t pulo;
  (void)agora;
  if (cartaoT <= 0.0f && conteudoA < 0.01f && !aberto) return;
  if (!aberto && cartaoT < 0.02f) return;

  // THE SHAPE: from the pill (origin) to the card (C), with a half-height radius at 40 px.
  C = cartaoAlvo();
  t = cartaoT > 1.06f ? 1.06f : cartaoT < 0.0f ? 0.0f : cartaoT;
  tr = t > 1.0f ? 1.0f : t;
  R.x = origem.x + (C.x - origem.x) * t; R.y = origem.y + (C.y - origem.y) * t;
  R.w = origem.w + (C.w - origem.w) * t; R.h = origem.h + (C.h - origem.h) * t;
  rpx = origem.h * 0.5f + (AT_RAIO - origem.h * 0.5f) * tr;
  raio = rpx / (R.h > 1.0f ? R.h : 1.0f);
  if (raio > 0.5f) raio = 0.5f;
  a = 1.0f;
  ca = conteudoA;

  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, AT_VEU * tr);
  // MATERIAL: the island's (core at 80%) moving to the card's (90%, mockup) on glass; on solid, the
  // island's core moving to the opaque #15161A. Short shadow, no ring.
  if (ajustes_vidro()) {
    gfx_rect((GfxRect){ R.x - 20.0f, R.y - 6.0f, R.w + 40.0f, R.h + 40.0f }, 0, GFX_SOMBRA,
             1.0f, 0, 0, 0.5f, 0, 0, 0, 0.36f * a);
    // Casa (2026-12-13): a dark base under the glass, as in the island: release notes are long text and
    // the rows behind showed through them.
    gfx_cor(R, raio, 0.055f, 0.057f, 0.068f, 0.96f * tr * a);
    gfx_vidro_material(R, raio, GFX_VIDRO_DENS + 0.10f * tr, a);   // + gfx_vidro_luz
  } else {
    gfx_rect((GfxRect){ R.x - 16.0f, R.y - 4.0f, R.w + 32.0f, R.h + 30.0f }, 0, GFX_SOMBRA,
             1.0f, 0, 0, 0.5f, 0, 0, 0, 0.45f * a);
    gfx_cor(R, raio, 0.055f + 0.027f * tr, 0.058f + 0.028f * tr, 0.068f + 0.034f * tr,
            (0.86f + 0.14f * tr) * a);
  }
  if (ca < 0.01f) return;

  // THE CONTENT lives in the FINAL rectangle and is revealed by the shape that grows.
  gfx_recorte(R.x, R.y, R.w, R.h);
  SDL_LockMutex(mtx);
  est = estado;
  pct = instPct;
  snprintf(passo, sizeof passo, "%s", instPasso);
  SDL_UnlockMutex(mtx);
  etapa = etapaDe(est, passo);
  if (est == AT_FALHOU) falhaEm = etapaDe(AT_INSTALANDO, passo);

  x = C.x + AT_PADX; w = C.w - 2.0f * AT_PADX;
  // KICKER PER STATE (approved): a 44 disc with the icon + the brand in caps. Available/Downloading/
  // Installing in the accent, Ready in green, Failed in red.
  { const char *kic = "aj_download", *kt = i18n("Atualização disponível");
    char up[96];
    float yc = C.y + AT_PADY + 22.0f;
    ajustes_acento(&cr, &cg, &cb);
    if (est == AT_INSTALANDO) kt = etapa >= 2 ? i18n("Instalando") : i18n("Baixando");
    else if (est == AT_PRONTO) { kic = "aj_check"; kt = i18n("Pronto"); cr = 0.298f; cg = 0.765f; cb = 0.541f; }
    else if (est == AT_FALHOU) { kic = "aj_x"; kt = i18n("Falhou"); cr = 0.898f; cg = 0.325f; cb = 0.294f; }
    gfx_cor((GfxRect){ x, yc - 22.0f, 44.0f, 44.0f }, 0.5f, cr, cg, cb, 0.22f * ca);
    gfx_icone((GfxRect){ x + 11.0f, yc - 11.0f, 22.0f, 22.0f }, kic, cr, cg, cb, ca);
    idioma_maiusc(up, sizeof up, kt);
    { TxtLinha k = txt_linha(TXT_AJ_CHIP, "M", AT_TX, 255);
      txt_tracking(TXT_AJ_CHIP, up, AT_TX, x + 44.0f + 14.0f, yc - (float)k.h * 0.5f, ca * 0.45f, 2.5f); }
    // THE TIME in the corner: the card IS the clock island, and it keeps saying the time.
    { time_t tt = time(NULL);
      struct tm lt;
      char h[12] = "";
      if (localtime_r(&tt, &lt)) hora_tela(h, sizeof h, &lt);
      if (h[0]) {
        TxtLinha l = txt_linha(TXT_ILHA_NOME, h, AT_TX, 255);
        txt_desenhar_alpha(l, C.x + C.w - AT_PADX - (float)l.w, yc - (float)l.h * 0.5f, ca * 0.60f);
      } } }

  // TITLE 64/800, "Voce esta na" 26 at 60%, and the summary 24 at 72%.
  y = C.y + AT_PADY + 44.0f + 18.0f;
  snprintf(buf, sizeof buf, "Nuviofy %s", tagNova);   // Casa (2026-12-13): a brand, nothing to translate
  { TxtLinha l = txt_linha(TXT_AJ_NUM64, buf, AT_TX, 255);
    txt_desenhar_alpha(l, x - 1.0f, y + (77.0f - (float)l.h) * 0.5f, ca); y += 77.0f; }
  // THE VARIANT ON THE CARD. Without this the person reads "Você está na 1.1.2" and goes to a page
  // with two .ipk files without knowing which one is theirs.
#ifdef NV_TEX_MB_FIXO
  snprintf(buf, sizeof buf, i18n("Você está na %s · cache grande"), AT_VERSAO);
#else
  snprintf(buf, sizeof buf, i18n("Você está na %s"), AT_VERSAO);
#endif
  y += 6.0f;
  { TxtLinha l = txt_linha(TXT_G28R, buf, AT_TX, 255);
    txt_desenhar_alpha(l, x, y + (31.5f - (float)l.h) * 0.5f, ca * 0.60f); y += 31.5f; }
  pulo = resumoDasNotas(resumo, sizeof resumo);
  if (resumo[0]) {
    y += 20.0f;
    y += txt_bloco(TXT_DET_SIN, resumo, AT_TX, x, y + (AT_LEADING - 29.0f) * 0.5f, w,
                   AT_LEADING, ca * 0.72f, 3);
  }

  // FIXED FOOTER, from the bottom up: the height comes from the state (mockup).
  { float rodH, rodY, notTopo = y, vista;
    int notasOff = est == AT_PRONTO || est == AT_FALHOU;
    float avisoH = 0.0f;
#ifdef NV_ANDROID
    if (apkPerm) avisoH = 52.0f;
#endif
    if (est == AT_PRONTO) rodH = 26.0f + 30.0f + 22.0f + 72.0f + 40.0f;
    else if (est == AT_FALHOU) rodH = 26.0f + 30.0f + 22.0f + 67.0f + 40.0f;
    else if (est == AT_INSTALANDO) rodH = 26.0f + 30.0f + 22.0f + 36.0f + 14.0f + 36.0f + 40.0f;
    // Casa (2026-12-13): the "allow installing" line has its own slot in the footer; it used to be
    // drawn over the notes. The buttons stay where they are, only the notes window is shorter.
    else if (podeAgir()) rodH = 26.0f + avisoH + 72.0f + 40.0f;
    else rodH = 26.0f + 162.0f + 40.0f;
    rodY = C.y + C.h - rodH;
    vista = rodY - notTopo;
    vistaH = vista;
#ifdef NV_TOUCH_UI
    toquerol_vincular(&toqueNotas, (GfxRect){R.x, notTopo, R.w, vista}, gfx_escala(),
                     0.0f, rolarMax(), 1, &rolar);
    ponteiro_rolagem(toqueNotasRolar);
#endif

    // NOTES, clipped to the window between the header and the footer, scrollable.
    // \x01 marks a section (28/700); "• " is an item (24, 1.45 line spacing, the dot at 40%); the rest
    // is a paragraph. The total height is valid for the following frame.
    if (rolarAlvo > rolarMax()) rolarAlvo = rolarMax();
    if (rolar > rolarMax()) rolar = rolarMax();
    gfx_recorte(R.x, notTopo > R.y ? notTopo : R.y, R.w,
                (rodY < R.y + R.h ? rodY : R.y + R.h) - (notTopo > R.y ? notTopo : R.y));
    { float op = notasOff ? 0.5f : 1.0f, yy = notTopo - rolar, y0 = yy;
      const char *p = notas + pulo;
      float mb = 0.0f;   // the bottom margin of the previous block (collapses with the top one)
      while (*p) {
        const char *fim = strchr(p, '\n');
        size_t n = fim ? (size_t)(fim - p) : strlen(p);
        char linha[512];
        if (n >= sizeof linha) n = sizeof linha - 1;
        memcpy(linha, p, n); linha[n] = 0;
        p = fim ? fim + 1 : p + n;
        if (linha[0] == '\x01') {
          TxtLinha l = txt_linha(TXT_G30B, i18n(linha + 1), AT_TX, 255);
          float ym;
          yy += mb > 22.0f ? mb : 22.0f;
          ym = yy + 17.0f;
          if (ym > notTopo - 40.0f && ym < rodY + 40.0f)
            txt_desenhar_alpha(l, x, ym - (float)l.h * 0.5f, ca * op * fadeNotas(ym, notTopo, vista));
          yy += 34.0f;
          mb = 10.0f;
        } else if (!strncmp(linha, "\xe2\x80\xa2 ", 4)) {
          float ym;
          yy += mb > 8.0f ? mb : 8.0f;
          ym = yy + AT_LEADING * 0.5f;
          if (ym > notTopo - 40.0f && ym < rodY + 40.0f) {
            TxtLinha b = txt_linha(TXT_DET_SIN, "\xe2\x80\xa2", AT_TX, 255);
            txt_desenhar_alpha(b, x, ym - (float)b.h * 0.5f, ca * op * 0.40f * fadeNotas(ym, notTopo, vista));
          }
          yy += notasBloco(TXT_DET_SIN, linha + 4, x + 30.0f, yy, w - 30.0f - 24.0f,
                           notTopo, vista, op * 0.78f, ca);
          mb = 8.0f;
        } else {
          yy += mb > 8.0f ? mb : 8.0f;
          yy += notasBloco(TXT_DET_SIN, linha, x, yy, w - 24.0f, notTopo, vista, op * 0.72f, ca);
          mb = 8.0f;
        }
      }
      yy += mb;
      notasH = yy - y0; }
    gfx_recorte(R.x, R.y, R.w, R.h);
    // THE TRACK on the right (6 px, white 10%, the thumb in the accent), 20 px in from the top and the
    // bottom of the window, 22 from the edge.
    if (rolarMax() > 0.5f) {
      float ar, ag, ab, tY = notTopo + 20.0f, tH = vista - 40.0f, pH, pY;
      ajustes_acento(&ar, &ag, &ab);
      pH = tH * vista / notasH;
      if (pH < 40.0f) pH = 40.0f;
      pY = tY + (tH - pH) * (rolar / rolarMax());
      gfx_cor((GfxRect){ C.x + C.w - 28.0f, tY, 6.0f, tH }, 3.0f / tH, 1, 1, 1, 0.10f * ca);
      gfx_cor((GfxRect){ C.x + C.w - 28.0f, pY, 6.0f, pH }, 3.0f / pH, ar, ag, ab, ca);
    }
    // O fio do rodape: 1 px a 7%, de borda a borda.
    gfx_cor((GfxRect){ C.x, rodY, C.w, 1.0f }, 0.0f, 1, 1, 1, 0.07f * ca);

    y = rodY + 26.0f;
    { const char *k2[2], *r2[2];
      int mais = rolarMax() > 0.5f;
      float xd = C.x + C.w - AT_PADX;
    if (est == AT_PRONTO) {
      // READY: the three steps done, the green check and the phrase; on the .tpk/.apk the new lib is
      // staged and the button restarts. On the LG there is no button: OK closes it.
      float yc;
      etapas(x, y + 15.0f, 3, -1, ca);
      yc = y + 30.0f + 22.0f + 36.0f;
      gfx_cor((GfxRect){ x, yc - 26.0f, 52.0f, 52.0f }, 0.5f, 0.298f, 0.765f, 0.541f, 0.18f * ca);
      gfx_icone((GfxRect){ x + 12.0f, yc - 14.0f, 28.0f, 28.0f }, "aj_check", 0.298f, 0.765f, 0.541f, ca);
      { TxtLinha l = txt_linha(TXT_G30B, soEncenada ? i18n("Pronto. Reinicie o Nuviofy para usar a versão nova.")
                                                     : i18n("Atualizado. Feche e abra o app para usar."), AT_TX, 255);
        txt_desenhar_alpha(l, x + 52.0f + 22.0f, yc - (float)l.h * 0.5f, ca); }
      if (soEncenada) {
        float bw = botaoAt(-10000.0f, yc, 1, i18n("Reiniciar agora"), "aj_rotate-cw", 24.0f, 1.0f, ca);
        botaoAt(xd - bw, yc, 1, i18n("Reiniciar agora"), "aj_rotate-cw", 24.0f, 1.0f, ca);
      } else {
        k2[0] = "OK"; r2[0] = i18n("Fechar");
        dicas(xd, yc, k2, r2, 1, ca);
      }
    } else if (est == AT_FALHOU) {
      // FAILED: the step that failed in red; the remaining path is the page.
      float yc;
      etapas(x, y + 15.0f, 0, falhaEm, ca);
      yc = y + 30.0f + 22.0f + 33.5f;
      { TxtLinha l = txt_linha(TXT_G30B, i18n("Não foi possível atualizar por aqui."), AT_TX, 255);
        TxtLinha u = txt_linha(TXT_ILHA_CORPO, paginaCurta(), AT_TX, 255);
        txt_desenhar_alpha(l, x, y + 52.0f + (34.0f - (float)l.h) * 0.5f, ca);
        txt_desenhar_alpha(u, x, y + 52.0f + 40.0f + (27.0f - (float)u.h) * 0.5f, ca * 0.60f); }
      k2[0] = "\xe2\x86\x91 \xe2\x86\x93"; r2[0] = i18n("Mais notas");
      k2[1] = "OK"; r2[1] = i18n("Fechar");
      if (mais) dicas(xd, yc, k2, r2, 2, ca); else dicas(xd, yc, k2 + 1, r2 + 1, 1, ca);
    } else if (est == AT_INSTALANDO) {
      // DOWNLOADING / CHECKING / INSTALLING: the steps, the bar with the installer's own number (empty
      // until it says something) and the step phrase.
      float p = pctDaEtapa(etapa, pct), bx = x, bw = w - 22.0f - 90.0f, yb = y + 30.0f + 22.0f + 18.0f;
      float ar, ag, ab;
      ajustes_acento(&ar, &ag, &ab);
      etapas(x, y + 15.0f, etapa, -1, ca);
      gfx_cor((GfxRect){ bx, yb - 7.0f, bw, 14.0f }, 0.5f, 1, 1, 1, 0.10f * ca);
      if (bw * p / 100.0f > 0.5f) {
        float fw = bw * p / 100.0f;
        gfx_cor((GfxRect){ bx, yb - 7.0f, fw, 14.0f }, fw >= 14.0f ? 0.5f : 0.0f, ar, ag, ab, ca);
        // The glow near the tip (mockup: 84 px at 22%, starting 14% before).
        if (p < 100.0f) {
          float gx = bx + bw * (p - 14.0f > 0.0f ? p - 14.0f : 0.0f) / 100.0f, gw = 84.0f;
          if (gx + gw > bx + bw) gw = bx + bw - gx;
          if (gw > 1.0f) gfx_cor((GfxRect){ gx, yb - 7.0f, gw, 14.0f }, 0.5f, 1, 1, 1, 0.22f * ca);
        }
      }
      { char n[16];
        TxtLinha l;
        snprintf(n, sizeof n, "%d%%", (int)(p + 0.5f));
        l = txt_linha(TXT_G30B, n, AT_TX, 255);
        txt_desenhar_alpha(l, xd - (float)l.w, yb - (float)l.h * 0.5f, ca); }
      { float yc = yb + 18.0f + 14.0f + 18.0f;
        TxtLinha l = txt_linha(TXT_DET_SIN, fraseDaEtapa(etapa), AT_TX, 255);
        txt_desenhar_alpha(l, x, yc - (float)l.h * 0.5f, ca * 0.75f);
        k2[0] = "\xe2\x86\x91 \xe2\x86\x93"; r2[0] = i18n("Mais notas");
        k2[1] = i18n("Voltar"); r2[1] = i18n("Continua na ilha");
        if (mais) dicas(xd, yc, k2, r2, 2, ca); else dicas(xd, yc, k2 + 1, r2 + 1, 1, ca); }
    } else if (podeAgir()) {
      // DISPONIVEL: "Atualizar agora" (primario, 72) e "Depois" (64).
      float yc = y + avisoH + 36.0f, bx = x;
#ifdef NV_ANDROID
      if (apkPerm) {
        TxtLinha l = txt_linha(TXT_DET_SIN, i18n("Permita instalar apps do Nuviofy e tente de novo"), AT_TX, 255);
        txt_desenhar_alpha(l, x, y + (32.0f - (float)l.h) * 0.5f, ca * 0.80f);
      }
#endif
      // Only once settled: shape in place (the spring goes past 1) and the whole text.
      if (aberto && ca > 0.99f && cartaoT > 0.99f && cartaoT < 1.01f) {
        float w0 = botaoAt(-10000.0f, yc, 1, i18n("Atualizar agora"), "aj_download", 26.0f, foco == 0 ? 1.0f : 0.0f, ca);
        float w1 = botaoAt(-10000.0f, yc, 0, i18n("Depois"), NULL, 0.0f, foco == 1 ? 1.0f : 0.0f, ca);
        ponteiro_alvo(bx, yc - 36.0f, w0, 72.0f, ponteiroBotao, NULL, 0, 0);
        ponteiro_alvo(bx + w0 + 14.0f, yc - 32.0f, w1, 64.0f, ponteiroBotao, NULL, 1, 0);
      }
      bx += botaoAt(bx, yc, 1, i18n("Atualizar agora"), "aj_download", 26.0f, foco == 0 ? 1.0f : 0.0f, ca) + 14.0f;
      botaoAt(bx, yc, 0, i18n("Depois"), NULL, 0.0f, foco == 1 ? 1.0f : 0.0f, ca);
      k2[0] = "\xe2\x86\x91 \xe2\x86\x93"; r2[0] = i18n("Mais notas");
      k2[1] = i18n("Voltar"); r2[1] = i18n("Fechar");
      if (mais) dicas(xd, yc, k2, r2, 2, ca); else dicas(xd, yc, k2 + 1, r2 + 1, 1, ca);
    } else {
      // NO INSTALLER ON THIS PLATFORM: the address of the page and its QR.
      GLuint q = qrPagina();
      float yc = y + 81.0f, tx = x;
      if (q) {
        gfx_cor((GfxRect){ x, y, 162.0f, 162.0f }, 16.0f / 162.0f, 1, 1, 1, ca);
        gfx_rect((GfxRect){ x + 6.0f, y + 6.0f, 150.0f, 150.0f }, q, GFX_SNAP, 0, 0.0f, 0.0f, 0.0f, 0, 0, 0, ca);
        tx = x + 162.0f + 26.0f;
      }
      { TxtLinha l = txt_linha(TXT_DET_SIN, i18n("Baixe a versão nova no celular ou no computador:"), AT_TX, 255);
        TxtLinha u = txt_linha(TXT_G30B, paginaCurta(), AT_TX, 255);
        float hT = 29.0f + 6.0f + 36.0f, y0 = yc - hT * 0.5f;
        txt_desenhar_alpha(l, tx, y0 + (29.0f - (float)l.h) * 0.5f, ca * 0.60f);
        txt_desenhar_alpha(u, tx, y0 + 35.0f + (36.0f - (float)u.h) * 0.5f, ca); }
      { float kx = xd - kbd(-10000.0f, 0, "\xe2\x86\x91 \xe2\x86\x93", i18n("Mais notas"), 0.0f);
        if (mais) {
          kbd(kx, yc - 24.0f, "\xe2\x86\x91 \xe2\x86\x93", i18n("Mais notas"), ca);
          kbd(kx, yc + 24.0f, "OK", i18n("Fechar"), ca);
        } else kbd(xd - kbd(-10000.0f, 0, "OK", i18n("Fechar"), 0.0f), yc, "OK", i18n("Fechar"), ca); }
    } }
  }
  gfx_sem_recorte();
}

