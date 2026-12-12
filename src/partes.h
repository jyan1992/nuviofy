// THE SOURCE'S FILES, AND THE MOVIE IN PARTS (owner, 16/10/2026).
//
// The addon returns ONE link per title. A film that was cut into episodes
// (Kaguya-sama "The First Kiss That Never Ends": 96 min or 4 x 25 min) comes
// in a single torrent, and the source showed only part 1. Holding OK on a source
// (the Sources sheet) opens "Files of this source": the videos of the item in the
// person's TorBox account, in the order of the torrent. Choosing one plays that file.
//
// FINDING THE SOURCE'S ITEM IN TORBOX (owner, 16/10: "never show a file from
// another release"; the log says which step worked):
//   1. HASH: the addon's (infoHash / clientResolve.infoHash) or 40 hex in the link.
//      It wins over everything and is the only case without "Choose another copy".
//   2. REMEMBERED: the copy the person already confirmed for this source (disk).
//   3. FILE NAME (behaviorHints.filename) in a file of some item; with the addon's
//      size (videoSize), only the item whose file has that size.
//   4. EXACT SIZE of the file (videoSize) in a file of some item.
//   5. OUTSIDE THE ACCOUNT: opens the addon's link as Play does (TorBox puts the
//      torrent in the account), reads page 1 fresh and tries 3 and 4 again, with the
//      size the link answers. The modal says "Adding to your TorBox…".
//   6. NONE: the title's copies in the account (by name) become the list "Choose
//      a copy", in order of points (in the style of AIOStreams' smart detect:
//      episode size, season, group, resolution, codec, audio, origin); the title
//      never chooses alone, except group + season + size within 2%.
// With the addon's hash and outside the account: the torrent enters ONLY if it is
// already cached in TorBox (the same thing the addon does when it is played).
//
// THE TABS: Episodes (with a separator per season; "Parts" for a film), Specials
// (OVA/OAD/ONA/SP/S00/Movie/Recap) and Extras (NCOP/NCED/menu/PV/CM/trailer/sample,
// or much smaller than the episodes). The sequence of parts and the autoplay only
// run through the first.
//
// THE FILM IN PARTS: when a file from the list that has two or more parts is played
// (extras such as NCOP/NCED/sample are left out of the sequence), the PARTS SESSION
// is turned on for that target:
//   - at the end of a part, the next one plays by itself (its link is requested 60 s before);
//   - the progress that goes to Continue watching, to Trakt and to the account is that
//     of the WHOLE FILM, estimated from the size of the files (partes_virtual);
//   - the part and the point within it are kept on disk per account and profile:
//     Resume returns to the same part, at the same point.
// Choosing another source for the title turns the session off and forgets the point.
//
// Never goes to the log: the addon's link, the CDN link, the key.
#ifndef NV_PARTES_H
#define NV_PARTES_H
#include <stddef.h>
#include <stdint.h>
#include "streams.h"

#define PARTES_COPIAS 12
#define PARTES_CASA_ARQUIVO "partescasa.txt"
#define PARTES_CASA_MAX 200
#define PARTES_NOME 192
#define PARTES_ARQUIVO "partes.txt"
#define PARTES_GUARDADAS 50
// A saved point is valid for 30 days. TorBox deletes items that sit idle after a
// while; if it is expired or gone, Resume falls back to the normal choice.
#define PARTES_VALIDADE_S (30L * 24 * 3600)

enum {
  PARTES_VAZIO = 0, PARTES_BUSCANDO, PARTES_PRONTO,
  PARTES_SEM_CHAVE, PARTES_SEM_PLANO, PARTES_NAO_ACHOU, PARTES_ERRO,
  PARTES_ADICIONANDO,      // opening the addon's link for TorBox to put it in the account
  PARTES_ESCOLHER          // sem casamento certo: a lista de copias (copias[])
};
enum { PARTE_EP = 0, PARTE_ESPECIAL = 1, PARTE_EXTRA = 2 };

typedef struct {
  int id;                  // file_id do TorBox
  char nome[PARTES_NOME];  // only the name, without the folders
  uint64_t bytes;
  int extra;               // fora da sequencia: tipo != PARTE_EP
  int tipo;                // PARTE_EP / PARTE_ESPECIAL / PARTE_EXTRA
  int temporada;           // 0 = the name does not say, or explicit season zero
  int temporadaZero;       // explicit season zero, independent of multipart classification
  int episodio;            // 0 = o nome nao diz
} ParteArq;

// A copy of the title in the account, for "Choose another copy".
typedef struct {
  int item;
  char nome[160];          // the item's name (the torrent's folder)
  uint64_t epBytes;        // o arquivo deste episodio nela (0 = nao achou)
  int nArq;                // videos
  int temporada;           // of the episode's file (0 = does not say)
  int pontos;
  int tamanho;             // 2 = same size as the addon's file, 1 = within 2%
  int grupo;               // same group as the release
  char porque[72];         // resolucao, codec, audio da copia ("1080p, x264, FLAC")
} ParteCopia;

typedef struct {
  int estado;              // PARTES_*
  int usenet;              // 1 = item de usenet, 0 = torrent
  int item;                // item id in TorBox
  int n;
  ParteArq *arq;            // owned videos, in natural path order
  int atual;               // the file that the source plays (-1 = not known)
  char como[24];           // "hash", "filename", "link hash", "added", "size", "remembered", "chosen"
  int exato;               // casou por hash: sem "Escolher outra copia"
  char hash[41];           // the item's hash in TorBox (lowercase), to remember the copy
  int nCopias;
  ParteCopia copias[PARTES_COPIAS];   // the title's copies, best first
  int airlock;             // 1 = the item is in TorBox's Airlock (field `airlocked` of mylist; absent = 0)
} PartesLista;

// Lists must be zero-initialized; clear before discarding, copy instead of assignment.
void partes_lista_limpar(PartesLista *l);
int partes_lista_copiar(PartesLista *dst, const PartesLista *src);

// ---- puro (testes) --------------------------------------------------------
// Hashes de 40 hex soltos no texto, em minusculas. Devolve quantos.
int  partes_hashes_texto(const char *texto, char saida[][41], int max);
// Reads one item from mylist (the object that starts at `item`) into `l`: id, videos
// sorted, extras marked. 1 if there is at least one video.
int  partes_ler_item(const char *item, const char *fim, int usenet, PartesLista *l);
// Looks in the body of a mylist (data = list of items, or a single item) for the
// source's item. `hashes` (n >= 0) are compared with each item's hash;
// `arquivo` (may be empty) with each file's name; `bytes` (0 = not known)
// breaks ties. 1 found, with `l` filled and `atual` on the source's file.
int  partes_achar(const char *corpo, int usenet, char hashes[][41], int nHashes,
                  int hashesConfiaveis, const char *arquivo, uint64_t bytes, PartesLista *l);
// O mesmo, dizendo quantos itens o corpo tinha (pagina cheia = ha outra).
int  partes_achar_n(const char *corpo, int usenet, char hashes[][41], int nHashes,
                    int hashesConfiaveis, const char *arquivo, uint64_t bytes, PartesLista *l, int *itens);
// The same, and if nothing matches, by the TITLE's name (the one on the sheet) in the items' names.
int  partes_achar_t(const char *corpo, int usenet, char hashes[][41], int nHashes,
                    int hashesConfiaveis, const char *arquivo, uint64_t bytes, const char *titulo,
                    PartesLista *l, int *itens);
// Scores the title's copies in the body (pure, for tests): fills l->copias.
// `fonteTexto` = file name + label + source description. Returns how many.
int  partes_copias(const char *corpo, const char *titulo, const char *arquivo, uint64_t bytes,
                   const char *fonteTexto, PartesLista *l);
// Season and episode in a file's name (0 = does not say).
void partes_temporada_episodio(const char *nome, int *temporada, int *episodio);
// Texto para comparar nomes: " palavra palavra " em minusculas (ver partes.c).
void partes_normalizar(const char *s, char *d, size_t n);
// How many real parts (not extras) the list has.
int  partes_principais(const PartesLista *l);
// A parte de verdade seguinte a `k`, ou -1.
int  partes_seguinte(const PartesLista *l, int k);
// Numero (1..) de `k` entre as partes de verdade; 0 se `k` e extra.
int  partes_numero(const PartesLista *l, int k);
// The position in the WHOLE FILM, by the size of the files: everything that comes
// before `k` plus the fraction of `k` played. `catDur` (0 = not known) is the
// catalog's duration; without it, the estimate is this part's duration scaled by
// size. 1 = *vpos/*vdur valid.
int  partes_conta_virtual(const PartesLista *l, int k, double pos, double dur, double catDur,
                          double *vpos, double *vdur);

// ---- search of the list (own thread) -----------------------------------------
// Requests the source's file list. `titulo` (the one on the sheet) serves the
// finding by name when the hash and the file do not match. The same source, already
// found in this session of the app (the last 16), answers at once from memory.
void partes_pedir(const Stream *fonte, const char *titulo);
// The OK sank into a source: searches only page 1, already read, with no network
// and without changing what the modal shows; if found, the hold answers from memory.
void partes_pedir_cedo(const Stream *fonte, const char *titulo);
// "Choose another copy": opens the item `item` as this source's list and remembers
// the choice (disk) for the next holds.
void partes_pedir_item(const Stream *fonte, int item);
// Copia o estado da ultima busca. Devolve l->estado.
int  partes_resultado(PartesLista *l);
// The same, only if the last search was of THIS source (PARTES_VAZIO if it was not).
int  partes_resultado_de(const Stream *fonte, PartesLista *l);
void partes_cancelar(void);
// The Sources sheet opened: reads the account's torrent list in the background,
// so the hold answers from memory (nothing without the TorBox key).
void partes_aquecer(void);

// ---- link of a file (own thread) -------------------------------------
// Requests the CDN link of a file. With `comLista`, also reads the item (for
// Resume, which only has the stored ids) and checks that the file still exists.
void partes_link_pedir(int usenet, int item, int arquivo, int comLista);
// 0 waiting, 1 ready (URL copied; the list, with comLista, in *l), -1 failed,
// -2 nothing requested. Whoever reads the 1 or the -1 consumes the result.
int  partes_link_estado(char *url, unsigned n, PartesLista *l);
void partes_link_cancelar(void);

// ---- Airlock of the item (own thread) ----------------------------------------
// Turns on (1) or off (0) the Airlock of item `item` (torrent or usenet). One
// request at a time; while one is in progress, the new one is ignored.
void partes_airlock_pedir(int usenet, int item, int ligar);
// 0 waiting, 1 done (*ligado = the state now), -1 refused (`detalhe` = TorBox's
// phrase, empty if there was no answer), -2 nothing requested. Whoever reads the 1
// or the -1 consumes the result.
int  partes_airlock_estado(int *ligado, char *detalhe, unsigned n);

// ---- sessao de partes (fio do desenho) ------------------------------------
void partes_sessao_iniciar(const char *alvo, const PartesLista *l, int k);
void partes_sessao_parar(const char *porque);
int  partes_sessao_de(const char *alvo);
const PartesLista *partes_sessao_lista(void);
int  partes_sessao_indice(void);
void partes_sessao_ir(int k);
// Position of the whole film (see partes_conta_virtual) when there is a session for
// `alvo`. *ultima = this is the last part.
int  partes_virtual(const char *alvo, double pos, double dur, double catDur,
                    double *vpos, double *vdur, int *ultima);

// ---- o ponto para o Retomar (disco, por conta e perfil) -------------------
typedef struct { int usenet, item, arquivo; double pos; } PartesPonto;
void partes_ponto_guardar(const char *alvo, const char *conta, int perfil, const PartesPonto *p);
int  partes_ponto_pegar(const char *alvo, const char *conta, int perfil, PartesPonto *p);
void partes_ponto_esquecer(const char *alvo, const char *conta, int perfil);
void partes_ponto_zerar(void);   // testes: o proximo acesso rele o disco

// The TorBox file that plays now (drawing thread): app.c sets it when opening a file
// from the list, a part or Resume; player.c reads it on close to save its point.
// Cleared when changing source, link or title.
void partes_arquivo_definir(const char *alvo, int usenet, int item, int arquivo);
int  partes_arquivo_de(const char *alvo, PartesPonto *p);
void partes_arquivo_limpar(void);

// 1 where the gesture exists (only the .tpk, for now).
int  partes_disponivel(void);

// THE SOURCES SHEET (streams.c): the file chosen in the modal "Files of this
// source". 1 once per choice: `fonte` is the sheet's row, `l` the list and
// `k` the file. 0 without a choice, or if the source list changed underneath.
int  stream_partes_escolheu(int *fonte, PartesLista *l, int *k);

#endif
