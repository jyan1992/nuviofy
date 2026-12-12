#include "arteurl.h"
// RECOMMEND A TITLE TO A FRIEND: the client side.
//
// WHY IT EXISTS AND WHY AGAINST ITS OWN SERVER: Nuvio's Supabase has nothing social
// (measured on 15/09/2026 in the PostgREST OpenAPI index: 13
// tables, 52 RPCs, none of friends, recommendations or notices) and this repository
// is an unofficial fork; creating a table there is not a decision of ours. The service
// lives in servidor/recomendacoes/ and touches nothing in Nuvio. See
// PLANO-SOCIAL-RECOMENDACOES.md.
//
// THE DISCIPLINE IS THAT OF atualizacao.c: a thread of its own for the network, all the state
// behind a mutex, and the drawing loop only READS. No function here blocks,
// with one annotated exception (recomenda_enviar only QUEUES).
//
// WITHOUT A COMPILED URL THE WHOLE MODULE DOES NOT EXIST. recomenda_ativo() returns 0,
// no function opens a connection, and whoever draws hides the tab and the menu item.
// The owner publishes builds without NUVIO_REC_URL in local.properties, and a button that
// only gives an error is worse than no button.
//
// REALTIME HERE IS POLLING. This app only has HTTP (rede.c loads the device's libcurl by
// dlopen; there is no WebSocket or SSE, and on Tizen the same code runs in
// WebAssembly). The polling is every 60 s with the app open, and the common case costs
// a 304 with no body because the client returns the ETag it received.
#ifndef NV_RECOMENDA_H
#define NV_RECOMENDA_H

#include "catalogo.h"
#include "gfx.h"
#include "badges.h"
#include <SDL2/SDL.h>
#include <stddef.h>
#include <stdint.h>

// Ceiling of the stored list. 60 x ~900 bytes = ~54 KB static, for the same reason as
// SALVOS_MAX: this list is walked every frame with the panel open, and the Tizen
// target has already hit the WebAssembly memory ceiling (TIZEN-MEMORIA.md).
// Sixty recommendations are more than any real person receives before
// the server's 90-day retention deletes the old ones.
#define REC_MAX           60
#define REC_CONTATOS_MAX  40
// Ceiling of the suggestion list; the SAME SUG_MAX as the server, which already cuts at 20.
// This number here is not the rule, it is the guarantee that a response larger than
// agreed does not write outside the vector.
#define REC_SUGESTOES_MAX 20
// Quantos modelos prontos existem. Texto livre (modelo -1) e etapa posterior.
#define REC_MODELOS        6
#define REC_CONTATO_IDS    3

typedef struct {
  long long id;        // id on the server; and also the cursor
  long long criado;    // epoch em segundos
  char de[96];         // "trakt:<slug>" | "nuvio:<sub>"
  char deNome[64];     // nome de exibicao de quem mandou
  // PROFILE PHOTO OF WHOEVER SENT IT. Empty is a NORMAL state, not a failure: the
  // Nuvio account does not expose a photo in the identity check (see idNuvio on the server)
  // and whoever signed in by code usually falls into this case. Empty draws the initial
  // on a colored disc, as perfilsel.c already does for profiles without a photo.
  //
  // 256 AND NOT 512 like the `poster`: these are 60 stored lines, and every byte here
  // costs 60 times in the module's static memory (the REC_MAX note explains why
  // that matters on the Tizen target). The Trakt avatar is a URL from
  // walter.trakt.tv or Gravatar; both families fall well below this.
  char deAvatar[256];
  char imdb[24];
  char tipo[8];        // "movie" | "series"
  char titulo[160];
  char poster[NV_ARTE_URL_MAX];
  char ano[16];
  int  modelo;         // indice do template; -1 = texto livre
  char texto[72];      // only when modelo == -1
  // IMDb RATING IN HUNDREDTHS (83 = 8.3), the SAME unit as the `nota` of the
  // CatItem; there it is born from `imdbRating * 10` (descoberta.c) and is drawn
  // as `nota/10 , nota%10`. 0 = unknown, and the badge disappears.
  //
  // IT TRAVELS WITH THE RECOMMENDATION, and is not looked up in the receiver's catalog: the
  // recommended title may not be in their catalog, which is precisely the
  // case a recommendation exists to cover.
  int  nota;
  int  visto;          // 0 = still counts for the badge
} RecItem;

typedef struct {
  char id[96];
  char nome[64];
  char avatar[256];    // vazio = desenhar a inicial; ver RecItem.deAvatar
  char origem[8];      // "trakt" | "nuvio"
  // THE NICKNAME the friend chose ("" = never chose one, or old server) and
  // the BADGE the server gave them ("criador" | ""). The badge is never deduced
  // here: anyone can pick the nickname of the app's creator.
  char apelido[32];
  char selo[12];
  // LINKED IDENTITIES (F08, server with migration 008): "trakt:<slug>" that
  // this friend proved is theirs and let friends see. It is through them that
  // their Trakt feed joins ours. Old server: nIds = 0.
  char ids[REC_CONTATO_IDS][80];
  int  nIds;
} RecContato;

// PEOPLE THE PERSON MAY KNOW, and how the service reached them.
//
// THE TWO SOURCES AND WHAT THEY DO NOT NEED. Neither of them sends new data
// out of the TV:
//   "trakt": whom they already follow on Trakt and who also uses the service. The list of
//            slugs that goes in the request is the SAME one /v1/contatos/trakt
//            already received; Trakt itself publishes it.
//   "amigo": reachable through a contact they already have. It is a JOIN on the server
//            over the contacts table; the client sends nothing and receives
//            nobody's friend list; only the NAME of an intermediary.
//
// IN BOTH, ONLY WHOEVER ACCEPTED TO APPEAR SHOWS UP. The consent screen promises
// this in full words, and an exception here would make that sentence a lie.
typedef struct {
  char id[96];
  char nome[64];
  char avatar[256];
  char origem[8];      // "trakt" | "amigo"
  char viaNome[64];    // name of the common contact; only in "amigo"
  char selo[12];       // ver RecContato.selo
} RecSugestao;

// 0 when the package went out WITHOUT NUVIO_REC_URL. In that case nothing else here
// does anything, and whoever draws must hide the whole surface.
int  recomenda_ativo(void);

// Reads the cursor and the disk cache. Call ONCE at startup, after
// dados_iniciar. It does not open a connection.
void recomenda_iniciar(void);
void recomenda_abrir_sessao(void); // carrega somente dados locais deste perfil e invalida fios antigos
void recomenda_esquecer_conta(void); // logout: apaga caches privados de TODOS os perfis

// Turns on the polling. The FIRST call creates the thread and does an immediate cycle; the
// following ones DO NOTHING.
//
// It is idempotent because whoever calls it is the `homePronta` block of app.c, which
// runs ONCE PER FRAME; the same position as atualizacao_verificar(), and for the
// same reason. Without that guarantee the 60 s polling would become one every 200 ms,
// which is the step of the thread's loop. To request an out-of-hours cycle, use
// recomenda_pedir_agora.
void recomenda_verificar(void);

// Requests a cycle NOW, even with the thread already up: when opening the Social tab (so as not
// to show an old list) and when entering the screen to choose the friend. It does not
// block; it only wakes the thread, which responds within 200 ms.
void recomenda_pedir_agora(void);

// How many recommendations not yet seen; the badge number.
int  recomenda_n_novas(void);

int  recomenda_n(void);
// Copy of line `i` (newest first) into `saida`. 1 when it copied.
//
// A COPY AND NOT A POINTER on purpose: the list lives behind a mutex that the network
// thread rewrites, and returning a pointer into it would hand the drawing memory that changes
// underneath it; the same defect that brought down
// salvospainel.c when it pointed into the CatItem.
int  recomenda_item(int i, RecItem *saida);

// Marks ALL as seen: clears the badge at once, writes, and queues the notice to the
// server so the other devices agree. Call when the Social tab
// opens.
void recomenda_marcar_vistas(void);

// Queues a send; the network thread dispatches it. 1 when it entered the queue (there is
// room and the data is sufficient), 0 when not even that. The real result comes out in recomenda_envio_estado().
int  recomenda_enviar(const CatItem *ci, const char *paraId, int modelo,
                      const char *texto);

enum { REC_ENVIO_NADA = 0, REC_ENVIO_INDO, REC_ENVIO_OK, REC_ENVIO_FALHA };
int  recomenda_envio_estado(void);
void recomenda_envio_limpar(void);

// Copia ate `max` contatos. Devolve quantos copiou.
int  recomenda_contatos(RecContato *saida, int max);

// --- APPEARING TO OTHER PEOPLE -------------------------------------------
//
// THE DEFAULT IS NO, AND THE DEFAULT IS NOT "NO": there are THREE states, and the difference between
// the first two is the whole screen. "Not asked" is what makes the Social tab
// open with the question; "no" is an answer the person gave and that is not asked again. A two-value flag would confuse "they refused"
// with "they have not seen it yet", and the second reading authorizes asking every time ;
// which is how a consent becomes an obstacle to be clicked through without reading.
//
// THE SERVER EFFECT IS A SINGLE ONE: whether the person can APPEAR in other people's
// suggestion list. It does not govern receiving recommendations, does not govern the pairing code
// and does not govern the contacts they already have. Refusing takes nothing
// from them; which is why the screen can say so without qualification.
enum { REC_APARECER_NAO_PERGUNTADO = 0, REC_APARECER_NAO, REC_APARECER_SIM };
int  recomenda_aparecer(void);

// Writes the answer to the device RIGHT AWAY and queues the notice to the server. It writes
// first on purpose: the question must not come back on the next opening just because the network
// was down, and a "yes" that never reached the server is a person who did not appear; which is the
// safe side of the error.
void recomenda_responder_aparecer(int sim);

// --- SUGESTOES ---------------------------------------------------------------
int  recomenda_n_sugestoes(void);
// Copy of suggestion `i`. 1 when it copied. A COPY and not a pointer, for the same
// reason as recomenda_item.
int  recomenda_sugestao(int i, RecSugestao *saida);

// Queues `POST /v1/contatos/sugerido`: becomes a contact in both directions. It removes
// it from the local list at once (the answer arrives in the next cycle) and returns 1 when
// it entered the queue. The server RECALCULATES the suggestions before linking; an id
// that is not among them comes back 403, so this route is not "link me to anyone".
int  recomenda_adicionar_sugerido(const char *id);

// READY-MADE origin phrase of a suggestion ("Segue no Trakt", "Amigo de
// Gustavo"). Never NULL. It lives here, and not in whoever draws, because the rule for
// "friend origin without viaNome" must have ONE answer.
void rec_sugestao_origem(char *dst, size_t tam, const RecSugestao *s);

// --- WHO AM I, AND HOW A FRIEND FINDS ME -----------------------------------
//
// THE PAIRING CODE IS THE ONLY DOOR FOR WHOEVER DOES NOT USE TRAKT, and it did not
// exist in the client: `POST /v1/eu` always returned `{id, nome, codigo}` and the client
// read only the `id`. Without the code at hand, the "add friend" screen has nothing to dictate on the phone and the service stays stuck on the Trakt followers who
// ALREADY installed the app; which on 15/09/2026 were zero.
//
// It also goes to disk (`recomendacoes-eu.txt`), for the same reason the recommendation
// list does: the screen opens on the first frame, before the network thread has talked to the server, and "seu codigo: ......" blinking for 2 s reads
// as a defect.
const char *recomenda_meu_codigo(void);

// Queues `POST /v1/contatos` with a friend's code (6 chars a-z0-9; anything else is discarded
// here, not on the server). 1 when it entered the queue. The result comes out in recomenda_vinculo_estado().
int  recomenda_vincular(const char *codigo);
enum { REC_VINC_NADA = 0, REC_VINC_INDO, REC_VINC_OK,
       REC_VINC_NAO_ACHOU,     // 404: nobody has that code
       REC_VINC_EU_MESMO,      // 400: e o meu proprio
       REC_VINC_FALHA };
int  recomenda_vinculo_estado(void);
// Name of whoever has just become a contact. "" outside the REC_VINC_OK state.
const char *recomenda_vinculo_nome(void);
void recomenda_vinculo_limpar(void);

// Redoes the sweep of Trakt followers (`POST /v1/contatos/trakt`) outside startup. It already runs by itself in the first cycle; this is the "search now" for
// when a friend installed the app later. 1 when it queued.
int  recomenda_procurar_trakt(void);
enum { REC_TRAKT_NADA = 0, REC_TRAKT_INDO, REC_TRAKT_PRONTO,
       REC_TRAKT_SEM_CONTA };   // no Trakt is linked on this device
int  recomenda_trakt_estado(void);
// How many became contacts in the last sweep. Only makes sense in REC_TRAKT_PRONTO.
int  recomenda_trakt_achados(void);
void recomenda_trakt_limpar(void);

// Queues `POST /v1/contatos/remover`. Erases the link IN BOTH DIRECTIONS and
// also the unread recommendations the person sent; it is the "block" of this
// service. 1 when it entered the queue.
int  recomenda_remover_contato(const char *id);

// Template phrase `i` in Portuguese (the i18n key). NULL outside the range.
const char *recomenda_modelo(int i);

// READY-MADE phrase of a recommendation: the translated template, or the free text
// as it came. Never NULL. Shared with whoever draws the Social tab, so that the
// two surfaces never diverge on the rule "model -1 = free text".
const char *rec_frase(const RecItem *r);

// "há 2 h"; the WHOLE phrase goes through i18n as a format, not assembled from pieces
// (same rule as "Salvo há 2 horas" in salvospainel.c).
void rec_quando_texto(char *dst, size_t tam, long long quandoS);

// --- THE THREE MARKS OF THE LINE, shared with whoever draws ----------------
//
// THEY LIVE HERE, and not in salvospainel.c, because the SAME three appear on two
// surfaces: the Social tab's row and the card that opens with the app. Duplicating the
// drawing would make the two diverge at the first fix; that is what happened
// with the template phrase before rec_frase existed.

// Avatar disc in `a`: the photo when there is a URL, otherwise the INITIAL of the name over
// a color derived from the id. Same recipe as perfilsel.c (dark socket, color on top,
// photo or letter), without the GIF part; the Trakt photo does not animate.
void rec_avatar(GfxRect a, const char *url, const char *nome, const char *id,
                float alfa);
// The same disc with the LETTER STYLE chosen by the caller (-1 = the rule of
// rec_avatar). The clock island uses: a 36 face with the initial in small bold, and the 150 one of the modal with the large letter (mockup of 02/10).
void rec_avatar_estilo(GfxRect a, const char *url, const char *nome, const char *id,
                       float alfa, int estilo);

// "Amigo #12" is the PLACEHOLDER for whoever has no name (the server and rec_nome_exibicao
// create it), not a name or a nickname: whoever draws the person by identity
// treats it as empty. 1 when `s` is that placeholder (in any language: it only looks at the
// "#<number>" at the end).
int  rec_nome_reserva(const char *s);
// THE TWO LINES OF WHO THE PERSON IS: the name on top and "@nickname" below. If one of the
// two is missing, the other moves up alone (no gap); if neither, "Sem nome". `l2`
// comes out "" when there is no second line.
void rec_identidade(const char *nome, const char *apelido, char *l1, size_t n1,
                    char *l2, size_t n2);
// THE BADGE OF WHOEVER MADE THE APP ("Criador"), next to the name: BADGE_H pill in the
// accent at 18%, the verified icon and the text in the accent's tone. It draws only
// with `selo` == "criador" (the server decides); returns the width, 0 without a badge.
float rec_selo_pessoa_largura(const char *selo);
float rec_selo_pessoa(float x, float y, const char *selo, float alfa);

// Single height of the two badges, and the gap between them. They live here because whoever
// draws the line needs them to center the text beside them.
// SINCE 21/09/2026 THEY ARE THE ONES FROM THE SINGLE TABLE (badges.h): 28 px, not 30; the
// IMDb badge on the home, the Continuar card, the Social tab and the detail
// became the SAME drawing (badge_imdb), and the measurements live there.
#define REC_SELO_H    BADGE_H
#define REC_SELO_GAP  BADGE_GAP
// Width of the IMDb yellow mark and the gap up to the number. Also in the header because
// whoever anchors the badge by the RIGHT (the Continuar assistindo card,
// issue #87) needs the full width before drawing.
#define REC_IMDB_W    BADGE_IMDB_W
#define REC_IMDB_GAP  BADGE_IMDB_GAP

// Type badge ("Filme" / "Série") at `x,y`. Returns the width drawn.
// `escuro` inverts the colors for the light background of the focus.
float rec_selo_tipo(float x, float y, const char *tipo, int escuro, float alfa);

// IMDb badge with the rating in hundredths. Returns the width, or 0 with rating <= 0 ;
// whoever calls does not need to ask first.
float rec_selo_imdb(float x, float y, int nota, int escuro, float alfa);

// =============================================================================
// BETWEEN FRIENDS BEYOND TRAKT: optional public profile, search, friend
// requests, blocking and friends' activity.
//
// The whole privacy model is in docs/SOCIAL-PRIVACIDADE.md and is enforced
// on the server (servidor/recomendacoes/src/amigos.js); what this side does is
// NOT SEND ANYTHING the person did not switch on. The three things that go out, and only when
// they switch each one on:
//   public profile   nickname, short bio, genres, photo (optional), "recently watched"
//                    (optional); for those who SEARCH for them;
//   activity         what they watched (and, at level 2, "watching now") ;
//                    only for MUTUAL FRIENDS;
//   nothing else     never email, account id, addon, IP, device.
// Everything starts OFF, and switching it off erases it from the server at once.
// =============================================================================

// Genre ids accepted by the server (closed list). The label goes through i18n
// in whoever draws; the id is what travels.
#define REC_GENEROS_N 14
const char *rec_genero_id(int i);
const char *rec_genero_rotulo(int i);   // chave de i18n em portugues

#define REC_APELIDO_MAX 20
#define REC_BIO_MAX     80

// MY profile, as it is on this device. `publicado` is the "Searchable profile".
typedef struct {
  int  publicado;             // 0 = ninguem me acha (padrao)
  char apelido[REC_APELIDO_MAX + 4];
  char bio[REC_BIO_MAX + 4];
  unsigned generos;           // mascara: bit i = rec_genero_id(i)
  int  foto;                  // 1 = mostrar a foto da conta
  int  recentes;              // 1 = "vistos recentemente" no cartao publico
  int  ativ;                  // activity for FRIENDS: 0 nothing, 1 watched, 2 + now
} RecPerfil;

int  recomenda_perfil(RecPerfil *saida);
// Writes to the device RIGHT AWAY and queues the notice to the server (the "yes" only counts once
// the server knows it; a network failure repeats in the next cycle). Requires a nickname
// of 2+ letters; returns 0 without a nickname. Publishing also turns on "appearing".
int  recomenda_perfil_publicar(const RecPerfil *p);
// Despublica: o servidor apaga apelido/bio/generos/foto e sorteia outro handle.
void recomenda_perfil_despublicar(void);
// Only the activity level for friends (0/1/2), without touching the public profile.
void recomenda_atividade_nivel(int nivel);
// "Apagar meus dados sociais": perfil, atividade e pedidos enviados. Nao mexe
// em contatos nem recomendacoes.
void recomenda_apagar_dados_sociais(void);
// 1 when the profile is published on this device.
int  recomenda_pesquisavel(void);

enum { REC_MOTIVO_NENHUM = 0, REC_MOTIVO_TITULOS, REC_MOTIVO_GENEROS, REC_MOTIVO_ATIVOS };

// ONE PERSON SEEN BY A STRANGER: only what they chose to show.
typedef struct {
  char pub[16];               // opaque handle; NEVER the account id
  char apelido[REC_APELIDO_MAX + 12];
  char avatar[256];
  char bio[REC_BIO_MAX + 12];
  unsigned generos;
  char relacao[12];           // "" | "amigo" | "enviado" | "recebido"
  int  emComum;               // titles in common (only in the taste suggestions)
  // WHY the server suggested this person (only in "Gosto parecido"). 0 = old server,
  // no field: the line says nothing. `motivoGeneros` = genres the two people chose (mask, like `generos`); `emComum` = n of titles.
  int  motivo;                // REC_MOTIVO_*
  unsigned motivoGeneros;
  // Last of the PUBLIC "recently watched" (only in the community list, and only from
  // those who switched on "Mostrar o que assisti recentemente"). Never "watching
  // now": that is for friends only.
  char vendo[80];
  // The NAME only comes from someone who is already a FRIEND (server: amigos.js, card); for a
  // stranger it arrives empty and the line shows only the nickname. Old server:
  // always empty. `selo` = "criador" or "" (see RecContato.selo).
  char nome[64];
  char selo[12];
} RecPessoa;

#define REC_BUSCA_MAX    10
// The community list comes in pages of 20 (server); the device keeps up to
// two pages and offers "Ver mais" while the server says there are more.
#define REC_COMUNIDADE_MAX 40
#define REC_PEDIDOS_MAX  20
#define REC_BLOQ_MAX     20

enum { REC_SOC_NADA = 0, REC_SOC_INDO, REC_SOC_OK,
       REC_SOC_FALHA,
       REC_SOC_LIMITE,         // 429: muitas buscas/pedidos, tente mais tarde
       REC_SOC_NAO_ACHOU,      // 404
       REC_SOC_SEM_APELIDO,    // 409: pedir amizade exige um apelido
       REC_SOC_CURTA,          // search with fewer than 3 letters (does not even leave the device)
       REC_SOC_NEGADO };       // explicit 403; different from unavailable source/404

// ONE SOCIAL SCREEN OPERATION AT A TIME (like linking/removing). Accepting/refusing
// already confirmed have their own queue; all of them return 1 when they entered the queue
// and the result of the current opening comes out in recomenda_soc_estado().
int  recomenda_buscar(const char *texto);        // apelido (3+) ou codigo de 6
int  recomenda_sugeridos_gosto(void);            // ver nota em recomenda.c
// NUVIO NATIVE COMMUNITY: everyone who published their profile (server:
// POST /v1/perfis/comunidade). `pagina` 0 restarts the list; the following ones
// append to the end. It only answers for whoever is also searchable.
int  recomenda_comunidade(int pagina);
int  recomenda_comunidade_mais(void);            // 1 = the server has more people
int  recomenda_comunidade_pagina(void);          // ultima pagina lida
int  recomenda_comunidade_fechada(void);         // 1 = servidor disse "ligue o perfil"
int  recomenda_ver_perfil(const char *pub);
int  recomenda_pedir_amizade(const char *pub);
int  recomenda_aceitar(const char *pub);
int  recomenda_recusar(const char *pub);
// Captures the identity on OK. The confirmed response ends with these
// headers even after switching profile; the result only shows up in the
// opening that originated it. 1 = queued, 0 = did not enter the queue.
int  recomenda_responder_pedido(const char *pub, int aceitar);
int  recomenda_cancelar_pedido(const char *pub);
int  recomenda_bloquear(const char *pubOuId);
int  recomenda_desbloquear(const char *pub);
int  recomenda_listar_pedidos(void);
int  recomenda_listar_bloqueados(void);
int  recomenda_soc_estado(void);
void recomenda_soc_limpar(void);

int  recomenda_n_achados(void);
int  recomenda_achado(int i, RecPessoa *saida);
// 1 = came from a search, 2 = from the taste suggestions, 3 = from the community. Used
// for the list's title.
int  recomenda_achados_origem(void);
int  recomenda_cartao(RecPessoa *saida);         // o ultimo perfil aberto
// "Recently watched" titles of the open card (only come if the person switched it on).
int  recomenda_cartao_n_recentes(void);
int  recomenda_cartao_recente(int i, char *titulo, size_t tam);
int  recomenda_n_pedidos(void);                  // pedidos RECEBIDOS pendentes
int  recomenda_pedido(int i, RecPessoa *saida);
int  recomenda_n_bloqueados(void);
int  recomenda_bloqueado(int i, char *pub, size_t tp, char *nome, size_t tn);

// --- ACTIVITY ---------------------------------------------------------------
//
// The player reports (recomenda_atividade_passo / _fim) and THIS MODULE decides whether
// anything goes out: without the switch on there is not even a queue. The send is per title
// (imdb, title, type, year, rating); no episode, no time, no source.
void recomenda_atividade_passo(const CatItem *ci, int tocando);
void recomenda_atividade_fim(const CatItem *ci, int concluiu);

// THE "BETWEEN FRIENDS" ROW. It takes the `nTrakt` items that Trakt already built into
// `itens` (capacity `max`) and returns the MERGED list: the Nuvio friends (our
// service, only mutual friends who switched on activity) come in with the friend's name and
// photo, each title appears ONCE (the most recent) and the two sources alternate.
// Synchronous and network; only call from inside the discovery thread.
// Activity that the Nuvio friend `id` (the item's socialSlug) shared, from the last
// read of the feed; no network. Returns how many it copied into `titulos`.
typedef struct { char imdb[24]; char titulo[160]; char tipo[8]; int agora; long long criado; } RecAtivAmigo;
int  recomenda_amigo_atividades(const char *id, RecAtivAmigo *saida, int max);
int  recomenda_social_mesclar(CatItem *itens, int nTrakt, int max);
int  recomenda_social_mesclar_sessao(CatItem *itens, int nTrakt, int max, uint64_t sessao);
// Merges `novos` (n) into `itens`(nTrakt) WITHOUT network: the union rule, separated
// out for the test. Returns the new total.
int  rec_social_unir(CatItem *itens, int nTrakt, const CatItem *nuvio, int nNuvio, int max);

// Forgets only the social identity of the current profile (for example, Trakt
// on/off). Logout of the whole account uses recomenda_esquecer_conta.
void recomenda_esquecer(void);
// Changes when the account/profile is forgotten. UI caches consume it on their thread.
unsigned recomenda_geracao(void);

// --- OPENING CARD ------------------------------------------------------------
//
// Same format and same rules as the update card in atualizacao.c: it opens once per
// recommendation, only with the home up, and NEVER over whoever is watching.
void recomenda_mostrar_se_houver(void);
int  recomenda_aberta(void);
void recomenda_abrir_cartao(void);   // opens now, on purpose (without the "once" mark)
int  recomenda_tecla(const SDL_Event *e);   // 1 = o cartao pegou a tecla
void recomenda_evento(const SDL_Event *e);
void recomenda_atualizar(float dt, Uint32 agora);
void recomenda_desenhar(Uint32 agora);

// IMDb that the owner asked to open (OK on the card), or NULL. Consumed once.
// Whoever resolves the id and opens the detail is the router (app.c); this module
// does not know detail.c, for the same reason salvospainel.c does not know it.
const char *recomenda_pediu_abrir(void);


// =============================================================================
// SOCIAL REDESIGN (02/10/2026); API for whoever draws. Full contract
// with the server in docs/social-contrato.md; sources in docs/social-fontes.md.
//
// EVERYTHING HERE FOLLOWS THE DISCIPLINE OF THE REST OF THE MODULE: no function blocks,
// requests only QUEUE and wake the network thread, reads COPY from behind the
// mutex. Without NUVIO_REC_URL everything returns 0/empty.
//
// IDENTITY: each Nuvio PROFILE is a person. The thread sends `X-Nuvio-Perfil` with
// the profile_index when the active profile is NOT the main one (the main one stays
// `nuvio:<sub>`). Switching profile = switching person: the module forgets everything,
// as on signing out of the account. /v1/eu carries the name and photo of the active profile.
// =============================================================================

// Name the TV writes for a person. `nome` when there is one; otherwise the slug (id
// "trakt:<slug>"); otherwise "Amigo #<n>" (short n, derived from the id). NEVER the
// raw id; that is how a friend added by code used to appear as "5269539e-...".
void rec_nome_exibicao(char *dst, size_t tam, const char *nome, const char *id);

// My name as friends see it (server response; "" before the first cycle).
const char *recomenda_meu_nome(void);
// What I typed as display name ("" = I use the profile's name).
const char *recomenda_minha_exibicao(void);
// Queues POST /v1/eu/nome. "" goes back to the profile's name. 1 = queued.
// Result: recomenda_meu_nome() changes in the next cycle.
int  recomenda_definir_nome(const char *nome);

// WHO SEES WHAT I WATCH. Three answers and the "not asked", for the same
// reason as the three states of REC_APARECER_*: the screen asks while it is
// REC_ALCANCE_NAO_PERGUNTADO, and nothing leaves the TV until the person answers.
//   NOBODY (0)    nothing is sent; the server erases what was there.
//   FRIENDS (1)   contacts see activity, "watching now", aggregates and
//                 reactions; "gosto parecido" requires 1+ on both sides.
//   FRIENDS2 (2)  also friends of friends (without photo and without the account id).
// AND IT IS SEPARATE from "appearing"/discoverable (who can FIND me) and from the old
// RecPerfil.ativ (old route /v1/amigos/atividade, kept for TVs already in the field).
enum { REC_ALCANCE_NAO_PERGUNTADO = -1, REC_ALCANCE_NINGUEM = 0,
       REC_ALCANCE_AMIGOS = 1, REC_ALCANCE_AMIGOS2 = 2 };
int  recomenda_alcance(void);
// Writes to the device RIGHT AWAY and queues POST /v1/alcance. Going down to 0 clears the
// activity queue that has not gone out yet.
void recomenda_responder_alcance(int nivel);


// LINK WITH THE PLAYER MODULE (src/atividade.c, branch agente/reacao): it only sends with
// atividade_definir_permitido(nivel) > 0. On merge, one line at startup:
// recomenda_ao_mudar_alcance(atividade_definir_permitido). The notice calls it at once with the
// current level and again on every change (the person's answer, the server's adoption,
// leaving the account), ALWAYS outside this module's mutex.
// "Not asked" arrives as 0.
void recomenda_ao_mudar_alcance(void (*fn)(int nivel));

// The service headers for ANOTHER module that talks to it (atividade.c):
// Authorization, X-Nuvio-Auth and, on a profile that is not the main one,
// X-Nuvio-Perfil; without this the event would fall on the main profile's person.
// `cab` needs 4 positions; the buffers belong to the caller. 0 = no identity.
int  recomenda_cabecalhos(const char **cab, char *aut, size_t na, char *via, size_t nv,
                          char *perfil, size_t np);

// --- PLAYER ACTIVITY (contract with the player's agent) --------------------
//
// The player fills in and calls recomenda_atividade(); the module decides whether it goes out (only
// with reach >= 1). Consecutive "progresso" of the same title merge in the queue
// (adding up `seg`), so calling every minute is cheap.
typedef struct {
  char ev[12];        // "inicio" | "progresso" | "fim" | "abandono" | "reacao" | "salvo"
  char imdb[24];      // "tt..." (obrigatorio)
  char midia[8];      // "movie" | "series"
  char titulo[160];
  char poster[NV_ARTE_URL_MAX];   // only goes to the feed if from a known host (server)
  int  temporada, episodio;
  int  pct;           // 0-100
  int  seg;           // segundos assistidos NESTE trecho (desde o evento anterior)
  int  reacao;        // 1 | 0 | -1, so em ev "reacao"
  long long rec;      // id of the source recommendation (RecItem.id) or 0
} RecAtiv;
int  recomenda_atividade(const RecAtiv *a);   // 1 = enfileirou

// --- FEED UNIFICADO ------------------------------------------------------------
enum { REC_FONTE_NUVIO = 1, REC_FONTE_TRAKT, REC_FONTE_SIMKL, REC_FONTE_LETTERBOXD };
enum { REC_ACAO_INICIO = 1,     // comecou (nosso) / "assistindo agora" (Trakt)
       REC_ACAO_FIM,            // terminou / "assistiu"
       REC_ACAO_ABANDONO,
       REC_ACAO_REACAO,         // `reacao` 1/0/-1
       REC_ACAO_SALVO,
       REC_ACAO_NOTA };         // nota de tracker (`nota` 0-100)
typedef struct {
  int  fonte, acao;
  int  agora;           // explicit watching response; a check-in alone is not live
  char pessoa[96];      // "nuvio:..", "trakt:<slug>" ou "pub:<handle>" (amigo de amigo)
  char pessoaNome[64];  // ja pronto (rec_nome_exibicao)
  char pessoaAvatar[256];
  int  grau;            // 1 amigo, 2 amigo de amigo
  char via[64];         // grau 2: nome do amigo em comum
  char imdb[24];
  char midia[8];        // "movie" | "series"
  char titulo[160];
  char poster[NV_ARTE_URL_MAX];
  int  temporada, episodio, pct;
  long long quando;     // epoch s; 0 = unknown (goes to the end)
  int  reacao;          // so REC_ACAO_REACAO
  int  nota;            // so REC_ACAO_NOTA
  long long id;         // id of the event on our server (0 on the other sources)
  int  eps;             // REC_ACAO_FIM de serie agrupado no servidor: episodios distintos
  int  temReacFim, reacFim;   // REC_ACAO_FIM: the reaction that came along (1/0/-1), if it came
} RecEvento;
#define REC_FEED_MAX 50

// Requests GET /v1/feed now (ETag/304). The feed is also re-read every 10 min with
// the contacts list and stays on disk: the screen opens with the last one on the 1st frame.
void recomenda_feed_pedir(void);
int  recomenda_feed_n(void);
int  recomenda_feed_item(int i, RecEvento *saida);   // copia; mais novo primeiro

// THE SCREEN'S FEED: ours (cache) + the items that Trakt already built
// (trakt_social), in a single format, without duplicates, newest first. No network.
// `quandoTrakt` is the epoch of each Trakt item or NULL (trakt_social does not yet
// read `watched_at`: those go to the end). Returns how many it copied.
int  recomenda_feed_unido(RecEvento *saida, int max, const CatItem *trakt,
                          const long long *quandoTrakt, int nTrakt);
// The parts, public for the test and for future sources (Simkl/Letterboxd):
// converts an item from trakt_social; 0 if it is not usable (no imdb/person).
int  rec_evento_de_trakt(const CatItem *ci, long long quando, RecEvento *saida);
// Merges `src` into `dst` (n items, capacity max): DEDUPE by person + imdb +
// action + media + season/episode (START and END do NOT merge) with |dt| <= 1 h; or
// any dt when one of the two has no time. In the merge the one from OUR
// server stays (it has the reaction, grade, cover), completed with whatever is missing. Sorts by
// descending `quando` (0 last). Returns the new n.
int  rec_eventos_unir(RecEvento *dst, int n, const RecEvento *src, int nsrc, int max);

// --- PERFIL DO AMIGO (GET /v1/amigo?id=) ---------------------------------------
enum { REC_REC_ENTREGUE = 0, REC_REC_ABERTA, REC_REC_COMECOU, REC_REC_TERMINOU,
       REC_REC_REAGIU };
#define REC_AMIGO_GOSTOU 10
#define REC_AMIGO_RECS   20
typedef struct {
  char id[96];          // what was requested (contact) or "pub:<handle>"
  char nome[64];
  char avatar[256];     // vazio para amigo de amigo
  int  grau;            // 1 contato, 2 amigo de amigo
  char via[64];         // grau 2: amigo em comum
  long long desde;      // contato desde (epoch s); 0 em grau 2
  char origem[12];      // "codigo" | "trakt" | "sugestao" | "pedido" | ""
  int  compartilha;     // 0: a pessoa nao compartilha atividade comigo
  // aggregates of the current month (only with sharing on)
  int  temMes; char mes[8]; long long seg; int filmes, series;
  // assistindo agora (some 15 min sem evento)
  int  temAgora; RecEvento agora;
  int  nGostou; RecEvento gostou[REC_AMIGO_GOSTOU];
  // recs that I sent to her, newest first (only degree 1)
  int  nRecs;
  struct { long long id, criado; char imdb[24], tipo[8], titulo[160], poster[NV_ARTE_URL_MAX];
           int estado, temReacao, reacao, terminou;
           // DIRECT response from the recipient (POST /v1/rec/resposta): the short
           // message ("" = none) and the epoch at which they answered (0 = did not answer).
           char resposta[64]; long long respondido; } recs[REC_AMIGO_RECS];
  // taste match: % of titles with the SAME reaction (only if both share)
  int  temGosto, gostoTotal, gostoIguais, gostoPct;
  // F08: the detail of the comparison. temCmp = 0 when the server did not send it
  // (old); the screen shows "desconhecido", never zero.
  int  temCmp, filmesTotal, filmesIguais, seriesTotal, seriesIguais;
  int  comumFilmes, comumSeries, cobEu, cobEle;
} RecAmigo;

// Queues the read. If the disk cache belongs to this person, it is already
// available in recomenda_amigo() before the network. State in recomenda_amigo_estado.
// Merges the watched/response state of a GET /v1/rec body into recresp.h.
// This is what the network does on each poll; exposed for the test.
void recomenda_fundir_respostas(const char *corpo);
int  recomenda_amigo_pedir(const char *id);
int  recomenda_amigo(RecAmigo *saida);    // 1 = ha dados (cache ou novos)
int  recomenda_amigo_estado(void);        // REC_SOC_* (NADA/INDO/OK/FALHA/NAO_ACHOU/NEGADO)

// --- UNIFIED IDENTITY (F08) -----------------------------------------------
// Contract: docs/releases/1.8.0/F08-SOCIAL-IDENTIDADE.md. The canonical person is the
// Nuvio PROFILE; Trakt is an identity LINKED to it, by explicit request, with
// both proofs (the two tokens) in the same request. A server without the feature
// ("identidade1" in /v1/eu): everything here stays in REC_IDENT_INDISPONIVEL and the screen
// offers nothing.
enum { REC_IDENT_INDISPONIVEL = 0,  // old server, or /v1/eu has not answered yet
       REC_IDENT_SEM_TRAKT,         // the two accounts are not both on the device: nothing to join
       REC_IDENT_PODE_UNIR,         // Trakt and Nuvio account here; Trakt not linked yet
       REC_IDENT_UNIDA };           // Trakt is linked to this profile
enum { REC_IDENT_OP_NADA = 0, REC_IDENT_OP_INDO, REC_IDENT_OP_OK,
       REC_IDENT_OP_CONFLITO,       // this account already belongs to another profile (409)
       REC_IDENT_OP_FALHA,
       REC_IDENT_OP_SEM_SERVICO,    // 501: the server does not have SIMKL_CLIENT_ID
       REC_IDENT_OP_RECUSADO };     // 401/403: o servidor nao aceitou a prova
int  recomenda_identidade_situacao(void);
int  recomenda_identidade_op(void);
const char *recomenda_identidade_trakt(void);   // linked slug, "" if none
int  recomenda_identidade_unir(void);           // 1 = enfileirou
int  recomenda_identidade_separar(void);        // 1 = enfileirou
void recomenda_identidade_op_limpar(void);

// SIMKL AND LETTERBOXD (rows of the Friends tab). One service at a time in the queue (a single
// request in flight, whichever the service), one result per service.
//  - Simkl: the token is the one from Ajustes (never requested again, never logged in). It is only
//    offered with Simkl sign-in on this TV or if one is already linked (to unlink).
//    501 from the server = REC_IDENT_E_SEM_SERVICO: the row disappears after the notice.
//  - Letterboxd: the username is DECLARED; the server does not check it and only the person
//    themselves sees it.
enum { REC_IDENT_TRAKT = 0, REC_IDENT_SIMKL, REC_IDENT_LETTERBOXD, REC_IDENT_N };
enum { REC_IDENT_E_INDISPONIVEL = 0, // old server, no Simkl sign-in, or not registered
       REC_IDENT_E_SEM_SERVICO,      // o servidor respondeu 501 (so Simkl)
       REC_IDENT_E_PODE,             // can be linked
       REC_IDENT_E_LIGADO };
int  recomenda_identidade_estado(int prov);      // so SIMKL e LETTERBOXD
int  recomenda_identidade_op_de(int prov);       // REC_IDENT_OP_* do servico
void recomenda_identidade_op_limpar_de(int prov);
const char *recomenda_identidade_usuario_letterboxd(void);  // "" if none
int  recomenda_identidade_simkl_unir(void);      // 1 = enfileirou
int  recomenda_identidade_simkl_separar(void);
// Normalizes (lowercase, a-z 0-9 _) and queues. 0 if invalid (2..30) or busy.
int  recomenda_identidade_letterboxd_declarar(const char *usuario);
int  recomenda_identidade_letterboxd_separar(void);
// Id of a person from another source ("trakt:<slug>") -> the id of the CONTACT
// that proved to be them. 1 when it changed. Without server ids (old), always 0.
int  recomenda_pessoa_canonica(const char *id, char *dst, size_t tam);
int  rec_contatos_canonica(const RecContato *c, int n, const char *id, char *dst, size_t tam);
// Reads "ids":["trakt:x",...] from a server contact in [p,f). Exposed for the test.
int  rec_contato_ids(const char *p, const char *f, RecContato *c);

#endif
