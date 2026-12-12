#include "arteurl.h"
// SOCIALVIS: the MODEL OF THE SOCIAL SCREEN: what the "Amigos assistindo" row (amigosfil.c), the blue-key panel (tabs Atividade and Amigos, in salvospainel.c) and the friend profile (amigoperfil.c) draw. None of those screens reads recomenda.h, trakt.c or the catalogue to find out about people: they read ONLY from here. So the data source can change (and it will: see below) without touching any drawing.
//
// WHERE IT COMES FROM TODAY (02/10/2026), in socialvis.c, svDoQueExiste():
//   - the "social_activity" row of the catalogue (Trakt + Nuvio friends, assembled in descoberta.c: trakt_social + recomenda_social_mesclar). Each CatItem becomes an SvEvento: socialSlug -> pessoaId ("trakt:<slug>" or the "nuvio:..." that already comes whole), socialNome, socialAvatar, socialAcao ("assistindo agora" -> SV_AGORA, "assistiu" -> SV_FIM, "avaliou" -> SV_AVALIOU; the rest is SV_ATIVIDADE and does NOT enter the feed), backdrop/poster, temporada/episodio. WITHOUT "quando" (trakt.c does not store the time): these fall into the "Recentes" group of the feed.
//   - recomenda_contatos(): friends WITHOUT activity yet become a face (grey ring).
//   - recomenda_amigo_atividades(): the feed from our server per Nuvio friend (agora/criado), summed without repeating a title.
//   - recomenda_item(): what was sent to me becomes an SV_MANDOU event ("te mandou").
//
// WHAT I EXPECT FROM agente/socialsrv (recomenda.h), TO CONNECT IN A SINGLE FUNCTION:
//
//   typedef struct {
//     char fonte[12];        // "nuvio" | "trakt" | "simkl" | "letterboxd"
//     char pessoaId[96];     // stable per person; the SAME id as RecContato.id
//     char pessoaNome[64];   // name of the PROFILE already resolved (never "nuvio:5269…")
//     char pessoaAvatar[256];
//     char acao[12];         // "agora" | "inicio" | "fim" | "reacao" | "salvo"
//                            // | "abandono"
//     char titulo[160], imdb[24], tipo[8];   // tipo "movie" | "series"
//     char poster[NV_ARTE_URL_MAX];      // 2:3
//     char arte[512];        // 16:9 (backdrop); empty = falls back to the poster  [NEW]
//     int  temporada, episodio;              // 0 = movie
//     int  pct;              // 0..100, -1 = unknown
//     int  restanteMin;      // -1 = unknown                         [NEW]
//     long long quando;      // epoch in SECONDS
//     int  reacao;           // 1 liked, 0 so-so, -1 disliked,
//                            // -2 no reaction
//     int  sobreMinhaRec;    // 1 = the title was recommended BY ME to this person ("Pedro viu Dune 2, que voce mandou") [NEW]
//   } RecEvento;
//   int recomenda_feed(RecEvento *saida, int max);   // newest first,
//                                                    // already without the events of
//                                                    // whoever turned off activity
//
//   typedef struct {
//     long long desde;            // epoch s when they became friends; 0 = ?
//     char porOnde[12];           // "codigo" | "trakt" | "simkl" | "sugestao"
//     int  gostoTotal;                          // number of paired shared reactions
//   int  gostoPct, emComum;   // -1 = no data yet
//     int  minutosMes, filmesMes, seriesCurso;   // of the current month; -1 = ?
//     int  recsVistas, recsTotal; // of MY recommendations for them
//     int  nEnviadas;
//     struct { char imdb[24], titulo[160], poster[NV_ARTE_URL_MAX];
//              int estado;        // 0 delivered, 1 opened, 2 watched
//              int reacao;        // as in RecEvento
//              long long quando; } enviadas[8];   // newest first
//   } RecAmigoPerfil;
//   int recomenda_amigo_perfil(const char *pessoaId, RecAmigoPerfil *saida);
//
// THE CONNECTION: in socialvis.c, svDoServidor() and svPerfilDoServidor() return -1 today ("the server does not do this yet") and the model falls back to svDoQueExiste(). With socialsrv ready, both copy RecEvento -> SvEvento field by field (the names are the same on purpose; see svDeRecEvento in the comment there) and nothing else changes. The source labels ("Trakt", "Simkl") only appear on the profile.
//
// COST: socialvis_atualizar() is called per frame but only rebuilds the model when the source changes (cat_revisao, recomenda counts) and at most every SV_REFAZ_MS. The drawing reads const pointers; nothing here allocates per frame.
#ifndef NV_SOCIALVIS_H
#define NV_SOCIALVIS_H

// THE BRIDGE TO THE NEW SERVER (joined feed, friend profile, reach) IS ON since the merge of agente/socialsrv. A test that does not link recomenda.c can turn it off with -DNV_SOCIAL_V1.
#if !defined(NV_SOCIAL_V1) && !defined(NV_SOCIAL_V2)
#define NV_SOCIAL_V2 1
#endif
#include <stddef.h>

#define SV_AMIGOS_MAX   16
#define SV_TIT_MAX       3    // cards that open beside the face
#define SV_EVENTOS_MAX  64
#define SV_FILA_MAX      8    // fileiras do perfil

enum { SV_AGORA = 0, SV_INICIO, SV_FIM, SV_REACAO, SV_SALVO, SV_ABANDONO,
       SV_AVALIOU, SV_MANDOU, SV_ATIVIDADE };
enum { SV_REAC_NADA = -2, SV_REAC_NAO = -1, SV_REAC_MEIO = 0, SV_REAC_GOSTOU = 1 };
enum { SV_FONTE_NUVIO = 0, SV_FONTE_TRAKT, SV_FONTE_SIMKL, SV_FONTE_LETTERBOXD };
// State of a recommendation that I sent.
enum { SV_REC_ENTREGUE = 0, SV_REC_ABRIU, SV_REC_VIU, SV_REC_COMECOU, SV_REC_REAGIU };
enum { SV_PERFIL_NADA = 0, SV_PERFIL_INDO, SV_PERFIL_OK, SV_PERFIL_FALHA, SV_PERFIL_NAO_ACHOU, SV_PERFIL_NEGADO };

typedef struct {
  char pessoaId[96], pessoaNome[64], pessoaAvatar[512];
  int  fonte;
  int  acao;            // SV_*
  int  reacao;          // SV_REAC_*
  char imdb[24], tipo[8], titulo[160];
  char poster[NV_ARTE_URL_MAX];     // 2:3
  char arte[512];       // 16:9; vazio = o desenho cai no poster
  int  temporada, episodio;
  int  pct;             // 0..100, -1 = unknown
  int  restanteMin;     // -1 = unknown
  long long quando;     // epoch s; 0 = unknown
  int  sobreMinhaRec;
  int  nota;            // SV_AVALIOU only: tracker rating 0..100; 0 = unknown
  // SV_FIM of a grouped series: how many distinct episodes the person finished (the server already sends it grouped; the Trakt feed is grouped here). 0/1 = one.
  int  eps;
  // SV_MANDOU: a frase da recomendacao (rec_frase), "" = nenhuma.
  char texto[72];
} SvEvento;

typedef struct {
  char id[96], nome[64], avatar[512];
  // From the CONTACT (server with the new /v1/contatos; empty on the old one): the nickname the person chose and the badge the server gave ("criador").
  char apelido[32], selo[12];
  int  fonte;
  int  agora;           // assistindo agora (ponto verde)
  int  novo;            // there is an event the person has not seen yet (orange ring)
  int  nTit;
  SvEvento tit[SV_TIT_MAX];   // the last ones, one per title, newest first
} SvAmigo;

typedef struct {
  char imdb[24], titulo[160], poster[NV_ARTE_URL_MAX];
  int  estado;          // SV_REC_*
  int  reacao;          // SV_REAC_*
  long long quando;
  char resposta[64];    // a mensagem curta de quem recebeu ("" = nenhuma)
  long long respondido; // epoch of the direct reply; 0 = did not reply
} SvEnviada;

// COMPARISON (F08). Each card has an EXPLICIT STATE: private data, missing, small sample, or old server never becomes a number. Formula of the "Match": same reaction (liked/so-so/disliked) among the titles that BOTH reacted to in the last 90 days; only with SV_CMP_MIN pairs.
enum { SV_CMP_MATCH = 0, SV_CMP_FILMES, SV_CMP_SERIES, SV_CMP_COMUM, SV_CMP_GENEROS, SV_CMP_N };
enum { SV_CMPE_DESCONHECIDO = 0,  // the server did not send it (old, or no server profile)
       SV_CMPE_CARREGANDO,        // asking, and there is no copy yet
       SV_CMPE_OK,
       SV_CMPE_POUCOS,            // menos de SV_CMP_MIN pares
       SV_CMPE_PRIVADO,           // a pessoa nao compartilha comigo
       SV_CMPE_EU_PRIVADO,        // I do NOT share: the server does not compare
       SV_CMPE_SEM_FONTE };       // no source has this data (genres)
#define SV_CMP_MIN 5
typedef struct { int estado, pct, iguais, total, filmes, series; } SvCmp;
// What the comparison needs to know, without depending on recomenda.h.
typedef struct {
  int temDados;        // there is a server reply (cache or new) for this person
  int carregando;
  int compartilha;     // -1 unknown, 0 no, 1 yes
  int euCompartilho;   // meu alcance >= 1
  int temGosto, total, iguais;          // "gosto" with at least one pair
  int temCmp, filmesTotal, filmesIguais, seriesTotal, seriesIguais, comumFilmes, comumSeries;
} SvCmpDados;
void socialvis_comparar(const SvCmpDados *d, SvCmp out[SV_CMP_N]);
// Ready text (translated) of a card's value; `ok` = 1 when it is a data point.
void socialvis_cmp_texto(int qual, const SvCmp *c, char *dst, size_t tam, int *ok);
const char *socialvis_cmp_rotulo(int qual);

typedef struct {
  SvAmigo a;
  int estado;          // SV_PERFIL_*; refreshing keeps the cached first frame
  int compartilha;     // -1 unknown, 0 private, 1 shared with this viewer
  long long desde;      // 0 = unknown
  int  porOnde;         // SV_FONTE_* (NUVIO = pelo codigo)
  int  gostoTotal;                          // number of paired shared reactions
  int  gostoPct, emComum;                    // -1 = sem dado
  int  minutosMes, filmesMes, seriesCurso;   // -1 = sem dado
  int  recsVistas, recsTotal;                // -1 = sem dado
  int  nAssistindo, nGostou, nMandou;
  SvEvento assistindo[SV_FILA_MAX];
  SvEvento gostou[SV_FILA_MAX];
  SvEnviada mandou[SV_FILA_MAX];
  SvCmp cmp[SV_CMP_N];
} SvPerfil;

// Por quadro. Barato (ver o topo).
void socialvis_atualizar(void);
// Goes up at each rebuild: whoever keeps a copy or a measurement knows it has gone stale.
unsigned socialvis_revisao(void);

int  socialvis_n_amigos(void);
const SvAmigo *socialvis_amigo(int i);         // NULL fora da faixa
int  socialvis_amigo_indice(const char *id);   // -1 if there is none
int  socialvis_n_ao_vivo(void);

// The feed of the Activity tab: only what counts, newest first; "agora" ahead of everything. CLEAN (owner, 06/10/2026: "muito sujo", meaning "very messy"): no exit from the player (SV_ABANDONO), no SV_SALVO, no SV_ATIVIDADE and no "comecou" for a film or episode, only the start of a new series. ONE LINE PER PERSON AND TITLE: finished episodes become "assistiu 3 episodios", and the reaction goes along with the "terminou" ("terminou e gostou"). See socialvis_feed_limpar.
int  socialvis_n_eventos(void);
const SvEvento *socialvis_evento(int i);
// The RAW events (before cleaning), newest first, together with those sent to me (SV_MANDOU). This is where amigostitulo.c takes progress and reactions from.
int  socialvis_n_brutos(void);
const SvEvento *socialvis_bruto(int i);
// The feed cleaning, pure (for the test). `ev` already sorted (now first, newest first). Returns how many went into `saida`.
int  socialvis_feed_limpar(const SvEvento *ev, int n, SvEvento *saida, int max);

// WHAT THE FRIEND REPLIED to a recommendation of MINE for this title ("Ja assisti", liked, "valeu pela dica"), from their already loaded profile. 1 = there is one.
int  socialvis_enviada_titulo(const char *pessoaId, const char *imdb, SvEnviada *saida);
// "Gosto parecido" with that person, from the already loaded profile: the % of equal reactions when there are enough pairs (SV_CMP_MIN); -1 = unknown.
int  socialvis_gosto_pct(const char *pessoaId);

// Refresh explicitly on each opening, including reopening the same friend.
void socialvis_abrir_perfil(const char *id);
// O perfil (tela C). 1 = achou a pessoa.
int  socialvis_perfil(const char *id, SvPerfil *saida);
// WHAT I SENT to that person, the most recent one (for the "Voce mandou › viu › gostou" chain on the friend's row). 1 = there is one.
int  socialvis_ultima_enviada(const char *id, SvEnviada *saida);
// The state of a rec I sent, in ONE expression already translated: "ainda não viu", "abriu", "começou", "viu", "viu · gostou" / "mais ou menos" / "não gostou" (the reply of the recipient), "Gostou"... Applies to the poster caption and to the chain on the friend's row. `ok` (optional) = 1 when they have already seen it.
const char *socialvis_enviada_rotulo(const SvEnviada *m, int *ok);

// The orange ring goes out: this person's news was seen. Saved to disk only when it changes (amigos-vistos.txt).
void socialvis_marcar_visto(const char *id);

// MY state on a title that was sent to me, from the catalogue: 0 nothing, 1 started (pct/T/E filled), 2 watched. For the chain on the recommendation row.
int  socialvis_meu_estado(const char *imdb, int *pct, int *t, int *e);

// Ready texts (all already translated). `dst` always ends in 0.
//   status: "Agora · T3E4 · faltam 12 min" / "Terminou · ontem" ...
void socialvis_status(const SvEvento *ev, char *dst, size_t tam);
//   relative time: "agora", "há 18 min", "ontem", "12/09"
void socialvis_quando(long long quando, char *dst, size_t tam);
//   "T3E4" ou "" (filme)
void socialvis_ep(const SvEvento *ev, char *dst, size_t tam);
//   the event verb: "está vendo", "terminou", "gostou de"...
const char *socialvis_verbo(const SvEvento *ev);
//   "Trakt", "Simkl", "Letterboxd", "Nuvio"
const char *socialvis_fonte_nome(int fonte);
//   day group of the feed: 0 Agora, 1 Hoje, 2 Ontem, 3 data, 4 Recentes (no time); `rot` receives the translated label.
int  socialvis_dia(const SvEvento *ev, char *rot, size_t tam);

// THE socialsrv PATH: replaces the whole feed at once (see the top). Today only the tests call it; socialsrv can call it from here or from svDoServidor.
void socialvis_definir_feed(const SvEvento *ev, int n);
void socialvis_definir_perfil_extra(const char *id, const SvPerfil *extra);

#ifdef NV_SOCIALVIS_DEMO
// SAMPLE DATA, only for the screenshots (*_shot). 0 = nobody, 1 = one friend, 3 = three friends, 4 = three with one watching now and news.
void socialvis_demo(int cenario);
#endif

#endif
