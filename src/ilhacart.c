// Island cards: see ilhacart.h.
#include "ilhacart.h"
#include "avisodisp.h"
#include "ilha.h"
#include "agenda.h"
#include "ajustes.h"
#include "avisos.h"
#include "catalogo.h"
#include "home.h"
#include "idioma.h"
#include "recomenda.h"
#include "perfis.h"
#include "sessao.h"
#include "dados.h"
#include "retomamorna.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define VIVO_OCIOSO_MS (30u * 60u * 1000u)
#define ESTREIA_SONDA_MS 1000u

static IlhaCartao vivo, estreia;
static int temVivo, temEstreia;
static Uint32 ultimaTecla, ultimaSonda;
static unsigned vivoSeq;
static char vivoConta[96];
static int vivoPerfil;
// Casa (2026-12-12): the last frame arrives a moment after the exit (PixelCopy + JPEG on
// another thread; longer when it is decoded from the file): asked every 200 ms, for 25 s at most.
static Uint32 quadroDesde, quadroSonda;
static void quadroAtualizar(Uint32 agora) {
  int token;
  if (!quadroDesde || !temVivo) return;
  if (agora - quadroDesde > 25000u) { quadroDesde = 0; return; }
  if (agora - quadroSonda < 200u) return;
  quadroSonda = agora;
  token = cacheboost_backend_quadro(4);
  if (token <= 0) return;
  quadroDesde = 0;
  snprintf(vivo.quadro, sizeof vivo.quadro, "%s/pip-%d.jpg", dados_dir(), token);
  ilha_cartao(ILHA_VIVO, &vivo);
}

unsigned ilhacart_vivo_seq(void) { return vivoSeq; }
const char *ilhacart_vivo_imdb(void) { return temVivo ? vivo.imdb : ""; }

void ilhacart_esquecer_vivo(void) {
  temVivo = 0; vivoConta[0] = 0; vivoPerfil = 0;
  memset(&vivo, 0, sizeof vivo);
  ilha_cartao_invalidar(ILHA_VIVO);
}

void ilhacart_validar_identidade(void) {
  // The modal/request may still have the copy after the pill has become idle.
  // The captured identity stays valid until its explicit invalidation.
  if (vivoConta[0] && (!sessao_logada() || vivoPerfil != perfis_ativo() ||
                  strcmp(vivoConta, sessao_usuario())))
    ilhacart_esquecer_vivo();
}

int ilhacart_vivo_vale(const IlhaCartao *c) {
  ilhacart_validar_identidade();
  return c && vivoConta[0] && !strcmp(c->chave, vivo.chave) &&
         !strcmp(c->imdb, vivo.imdb) && c->serie == vivo.serie &&
         c->t == vivo.t && c->e == vivo.e;
}

// The episode (T, E) in the list that the catalogue already has for this title: name, synopsis
// and the still. With no list (series never opened in this session), the title's one stays.
static void doEpisodio(int idx, int t, int e, IlhaCartao *c) {
  int i, n = idx >= 0 ? cat_n_episodios(idx) : 0;
  for (i = 0; i < n; i++) {
    const CatEp *ep = cat_episodio(idx, i);
    if (ep && ep->temporada == t && ep->episodio == e) {
      if (ep->nome[0]) snprintf(c->epNome, sizeof c->epNome, "%s", ep->nome);
      if (ep->sinopse[0]) snprintf(c->sinopse, sizeof c->sinopse, "%s", ep->sinopse);
      if (ep->thumb[0]) snprintf(c->arte, sizeof c->arte, "%s", ep->thumb);
      return;
    }
  }
}

static void doTitulo(const CatItem *ci, IlhaCartao *c) {
  snprintf(c->imdb, sizeof c->imdb, "%s", ci->imdb);
  snprintf(c->titulo, sizeof c->titulo, "%s", ci->titulo);
  snprintf(c->poster, sizeof c->poster, "%s", ci->poster);
  snprintf(c->logo, sizeof c->logo, "%s", ci->logo);
  c->serie = !strcmp(ci->tipo, "series");
}

void ilhacart_player_saiu(int indice, double posSeg, double durSeg, int t, int e) {
  ilhacart_validar_identidade();
  // Casa (2026-12-14): "Retomar agora" off in Nuviofy = no mini window, so no live card to put in it either.
  // Casa (2026-12-15): and in every other Home too: the clock's resume card is a "Resume now" as well (owner: remove it everywhere).
  const CatItem *ci = sessao_logada() && sessao_usuario()[0] && ajustes_retomar_agora() &&
                     home_retorno_vale(indice, posSeg, durSeg) ? cat_item(indice) : NULL;
  if (!ci || !ci->imdb[0]) { temVivo = 0; ilha_cartao(ILHA_VIVO, NULL); return; }
  memset(&vivo, 0, sizeof vivo);
  doTitulo(ci, &vivo);
  if (vivo.serie && t > 0 && e > 0) {
    vivo.t = t; vivo.e = e;
    if (t == ci->temporada && e == ci->episodio && ci->nomeEpisodio[0])
      snprintf(vivo.epNome, sizeof vivo.epNome, "%s", ci->nomeEpisodio);
    doEpisodio(indice, t, e, &vivo);
  }
  if (!vivo.arte[0]) snprintf(vivo.arte, sizeof vivo.arte, "%s", ci->backdrop);
  if (!vivo.sinopse[0]) snprintf(vivo.sinopse, sizeof vivo.sinopse, "%s", ci->sinopse);
  vivo.progresso = (float)(posSeg / durSeg);
  vivo.restanteMin = (int)((durSeg - posSeg) / 60.0 + 0.5);
  vivoSeq++;
  // The copy of the modal belongs to this instance, not only to the IMDb/episode. Two
  // accounts watching the same episode never make an old request valid.
  snprintf(vivo.chave, sizeof vivo.chave, "vivo:%u", vivoSeq);
  temVivo = 1;
  snprintf(vivoConta, sizeof vivoConta, "%s", sessao_usuario());
  vivoPerfil = perfis_ativo();
  ultimaTecla = SDL_GetTicks();
  quadroDesde = ajustes_home_nuviofy() ? (ultimaTecla | 1u) : 0; quadroSonda = 0;
  ilha_cartao(ILHA_VIVO, &vivo);
  printf("[ilha] atividade ao vivo: %s T%dE%d %.0f%%, faltam %d min\n", vivo.imdb, vivo.t,
         vivo.e, vivo.progresso * 100.0f, vivo.restanteMin);
}

void ilhacart_tecla(Uint32 agora) { ultimaTecla = agora; }

// --- FRIEND WATCHING NOW (02/10; passenger since 06/10) ---------------------------
// The FRIEND START events (degree 1) with less than 15 min in the feed: the
// same rule as RecAmigo.temAgora (recomenda.h). They become ONE PASSING NOTICE
// and nothing more: "Ana está vendo Severance" (one) or "Ana e mais 2 estão
// assistindo" (several), which goes away by itself in a few seconds.
//
// BEFORE there was also a THIRD CARD beside the clock, which stayed for as long as the
// event was valid; with several friends watching things it switched from one to the
// other and NEVER left the pill (the owner's report, 06/10: "no need to persist
// on the island: just show it and it goes away"). The card went; whoever wants to know what friends
// are watching has the Activity tab and the "Entre amigos" row of the Home.
//
// ONCE PER FRIEND + TITLE, ON DISK (avisodisp, key "vendo:<pessoa>:<imdb>"):
// the same friend on the same title does not notify again in this session nor after
// restarting; nor on the next episode of the same series. New title, new notice. OK on the notice
// opens the Activity tab (on the title, when there is only one).
//
// ONLY WHAT SAYS SOMETHING (owner, 06/10/2026: "let the TV only show when they watched or
// liked"): besides the start of a SERIES, the notice goes out for finished / liked /
// didn't like / rating (ilhacart_noticia), each once per friend + title.
// A movie started, leaving the player ("stopped") and saved: nothing.
#define AMIGO_AGORA_S   (15 * 60)
#define AMIGO_SONDA_MS  5000u
#define AMIGO_ILHA_MS   6000u
#define AMIGO_MAX_EV    12
static Uint32 amigoSonda;
static char vendoPedido[32];
static int temVendoPedido;

void ilhacart_vendo_acao(const char *chave) {
  if (!chave || strncmp(chave, "vendo:", 6)) return;
  snprintf(vendoPedido, sizeof vendoPedido, "%s", chave + 6);
  temVendoPedido = 1;
}

int ilhacart_pediu_atividade(char *imdb, size_t tam) {
  if (!temVendoPedido) return 0;
  temVendoPedido = 0;
  if (imdb && tam) snprintf(imdb, tam, "%s", vendoPedido);
  return 1;
}

// Disk key of the friend + title pair. The person's id may be long
// ("nuvio:<uuid>:<perfil>"); the key's ceiling (AVD_CHAVE) is respected by cutting
// the id from the start, which is the part that varies least.
void ilhacart_vendo_chave(char *dst, size_t tam, const char *pessoa, const char *imdb) {
  size_t lp = strlen(pessoa ? pessoa : "");
  const char *p = pessoa ? pessoa : "";
  if (lp > 52) p += lp - 52;
  snprintf(dst, tam, "vendo:%s:%.20s", p, imdb ? imdb : "");
}

int ilhacart_noticia(const RecEvento *ev, long long agora, char *txt, size_t tam) {
  char f1[96], f2[200];
  const char *nome, *tit;
  if (tam) txt[0] = 0;
  if (!ev || !tam || ev->grau > 1 || !ev->imdb[0] || ev->quando <= 0) return 0;
  if (agora - ev->quando > AMIGO_AGORA_S || agora - ev->quando < -60) return 0;
  nome = ilha_forte(f1, sizeof f1, ev->pessoaNome[0] ? ev->pessoaNome : "?");
  tit = ilha_forte(f2, sizeof f2, ev->titulo[0] ? ev->titulo : "?");
  switch (ev->acao) {
    case REC_ACAO_INICIO:
      // The new server only sends the start of a series; the old one sends every
      // "started": a movie started is not news.
      if (strcmp(ev->midia, "series")) return 0;
      snprintf(txt, tam, i18n("%s está vendo %s"), nome, tit);
      return 1;
    case REC_ACAO_FIM: {
      int r = ev->temReacFim ? ev->reacFim : 2;
      if (ev->eps > 1)
        snprintf(txt, tam, i18n("%s viu %d episódios de %s"), nome, ev->eps, tit);
      else if (r == 1) snprintf(txt, tam, i18n("%s terminou %s e gostou"), nome, tit);
      else if (r == -1) snprintf(txt, tam, i18n("%s terminou %s e não gostou"), nome, tit);
      else snprintf(txt, tam, i18n("%s terminou %s"), nome, tit);
      return 2; }
    case REC_ACAO_REACAO:
      if (ev->reacao > 0) snprintf(txt, tam, i18n("%s gostou de %s"), nome, tit);
      else if (ev->reacao < 0) snprintf(txt, tam, i18n("%s não gostou de %s"), nome, tit);
      else snprintf(txt, tam, i18n("%s achou %s mais ou menos"), nome, tit);
      return 2;
    case REC_ACAO_NOTA:
      if (ev->nota <= 0) return 0;
      snprintf(txt, tam, i18n("%s deu %d/10 para %s"), nome, (ev->nota + 5) / 10, tit);
      return 2;
    default:
      return 0;          // abandoned (left the player), saved: not a notice
  }
}

// The disk key of a NEWS item (finished/reacted/rating) of the friend on the title:
// the same form as ilhacart_vendo_chave, with another prefix per kind of fact.
static void noticiaChave(char *dst, size_t tam, int acao, const char *pessoa, const char *imdb) {
  char v[AVD_CHAVE];
  const char *pre = acao == REC_ACAO_FIM ? "fim:" : acao == REC_ACAO_REACAO ? "rea:" : "not:";
  ilhacart_vendo_chave(v, sizeof v, pessoa, imdb);
  snprintf(dst, tam, "%s%s", pre, v + 6);
}

static void amigoAtualizar(Uint32 agora) {
  RecEvento ev, novos[AMIGO_MAX_EV];
  char vistas[AMIGO_MAX_EV][96], textos[AMIGO_MAX_EV][240];
  int tipos[AMIGO_MAX_EV];
  int i, j, n, nNovos = 0, nVistas = 0, soVendo = 1;
  long long t = (long long)time(NULL);
  if (amigoSonda && agora - amigoSonda < AMIGO_SONDA_MS) return;
  amigoSonda = agora ? agora : 1;
  n = recomenda_ativo() ? recomenda_feed_n() : 0;
  for (i = 0; i < n && i < AMIGO_MAX_EV; i++) {
    char chave[AVD_CHAVE], txt[240];
    int dup = 0, tipo;
    if (!recomenda_feed_item(i, &ev)) continue;
    tipo = ilhacart_noticia(&ev, t, txt, sizeof txt);
    if (!tipo) continue;
    // One notice per PERSON in this round: their newest event (the feed comes
    // from newest to oldest).
    for (j = 0; j < nVistas; j++) if (!strcmp(vistas[j], ev.pessoa)) dup = 1;
    if (dup) continue;
    snprintf(vistas[nVistas++], sizeof vistas[0], "%s", ev.pessoa);
    if (tipo == 1) ilhacart_vendo_chave(chave, sizeof chave, ev.pessoa, ev.imdb);
    else noticiaChave(chave, sizeof chave, ev.acao, ev.pessoa, ev.imdb);
    if (avisodisp_tem(chave)) continue;
    avisodisp_por(chave);
    if (tipo != 1) soVendo = 0;
    tipos[nNovos] = tipo;
    snprintf(textos[nNovos], sizeof textos[0], "%s", txt);
    novos[nNovos++] = ev;
  }
  if (!nNovos) return;
  { char txt[240], f1[96], meta[24] = "", chave[32];
    IlhaAvisoEx e;
    const RecEvento *p = &novos[0];
    const char *nome = p->pessoaNome[0] ? p->pessoaNome : "?";
    memset(&e, 0, sizeof e);
    if (nNovos == 1 || !soVendo) {
      // One only, or news mixed together: the phrase of the newest ("Ana terminou X e
      // gostou"); the rest counts in the "+N" and is all in the Activity tab.
      snprintf(txt, sizeof txt, "%s", textos[0]);
      if (nNovos > 1) snprintf(meta, sizeof meta, "+%d", nNovos - 1);
      else if (p->temporada > 0 && p->episodio > 0 && !(p->acao == REC_ACAO_FIM && p->eps > 1))
        snprintf(meta, sizeof meta, i18n("T%dE%d"), p->temporada, p->episodio);
      e.capa = p->poster[0] ? p->poster : "-"; e.meta = meta; e.vivo = tipos[0] == 1;
      snprintf(chave, sizeof chave, "vendo:%.24s", nNovos == 1 ? p->imdb : "");
    } else {
      if (nNovos == 2) snprintf(txt, sizeof txt, i18n("%s e mais 1 estão assistindo"), ilha_forte(f1, sizeof f1, nome));
      else snprintf(txt, sizeof txt, i18n("%s e mais %d estão assistindo"), ilha_forte(f1, sizeof f1, nome), nNovos - 1);
      snprintf(chave, sizeof chave, "vendo:");
    }
    e.chave = chave; e.tipo = ILHA_INFO; e.texto = txt; e.ms = AMIGO_ILHA_MS;
    e.rosto = p->pessoaAvatar; e.rostoNome = nome;
    e.acao = 1;
    ilha_avisar_ex(&e);
    printf("[ilha] amigos: %d aviso(s) novo(s)\n", nNovos); }
}

void ilhacart_dispensar(int qual) {
  if (qual == ILHA_VIVO) { temVivo = 0; ilha_cartao(ILHA_VIVO, NULL); return; }
  if (qual == ILHA_AMIGO) { ilha_cartao(ILHA_AMIGO, NULL); return; }
  // "Dispensar" (06/10): the episode leaves the Notices list and does not come back, not
  // even after restarting (avisodisp.h). The series reminder stays on.
  if (temEstreia) avisos_dispensar(estreia.avisoId);
  temEstreia = 0;
  ilha_cartao(ILHA_ESTREIA, NULL);
}

void ilhacart_adiar(int qual) {
  if (qual != ILHA_ESTREIA) { ilhacart_dispensar(qual); return; }
  // "Depois": this session only. avisos_estreia_pendente skips the postponed one, so the
  // next probe does not put it back; the item stays unread in the list.
  if (temEstreia) avisodisp_sessao_por(estreia.avisoId);
  temEstreia = 0;
  ilha_cartao(ILHA_ESTREIA, NULL);
}

static void montarEstreia(const char *id, const char *imdb) {
  const AgItem *ag = agenda_registro(imdb);
  int idx = cat_indice_por_imdb(imdb);
  const CatItem *ci = idx >= 0 ? cat_item(idx) : NULL;
  memset(&estreia, 0, sizeof estreia);
  snprintf(estreia.avisoId, sizeof estreia.avisoId, "%s", id);
  snprintf(estreia.imdb, sizeof estreia.imdb, "%s", imdb);
  estreia.progresso = -1.0f;
  if (ci) doTitulo(ci, &estreia);
  estreia.serie = 1;
  // The schedule record is valid until the next write: copied here, at once.
  if (ag) {
    if (!estreia.titulo[0]) snprintf(estreia.titulo, sizeof estreia.titulo, "%s", ag->titulo);
    if (!estreia.poster[0]) snprintf(estreia.poster, sizeof estreia.poster, "%s", ag->poster);
    estreia.t = ag->temporada; estreia.e = ag->episodio;
    snprintf(estreia.epNome, sizeof estreia.epNome, "%s", ag->nomeEp);
    snprintf(estreia.sinopse, sizeof estreia.sinopse, "%s", ag->sinopse);
    if (agenda_dias(ag->dataProx) == 0)
      snprintf(estreia.quando, sizeof estreia.quando, "%s", i18n("hoje"));
  }
  if (idx >= 0 && estreia.t > 0 && estreia.e > 0) doEpisodio(idx, estreia.t, estreia.e, &estreia);
  if (!estreia.arte[0] && ci) snprintf(estreia.arte, sizeof estreia.arte, "%s", ci->backdrop);
  if (!estreia.sinopse[0] && ci) snprintf(estreia.sinopse, sizeof estreia.sinopse, "%s", ci->sinopse);
  snprintf(estreia.chave, sizeof estreia.chave, "estreia:%s", id);
}

void ilhacart_atualizar(Uint32 agora, const char *imdbAberto) {
  ilhacart_validar_identidade();
  if (temVivo && agora - ultimaTecla > VIVO_OCIOSO_MS) {
    printf("[ilha] atividade ao vivo saiu: 30 min sem tecla\n");
    temVivo = 0;
    ilha_cartao(ILHA_VIVO, NULL);
  }
  quadroAtualizar(agora);
  amigoAtualizar(agora);
  if (ultimaSonda && agora - ultimaSonda < ESTREIA_SONDA_MS) return;
  ultimaSonda = agora ? agora : 1;
  { char id[72], imdb[64];
    int ha = ajustes_relogio_ligado() && avisos_estreia_pendente(id, sizeof id, imdb, sizeof imdb);
    // THE OPEN TITLE PAGE IS "VI": the notice has already done its job.
    if (ha && imdbAberto && !strcmp(imdbAberto, imdb)) {
      avisos_marcar_visto(id);
      ha = 0;
    }
    if (!ha) {
      if (temEstreia) { temEstreia = 0; ilha_cartao(ILHA_ESTREIA, NULL); }
      return;
    }
    // Rebuilt at each probe: the catalogue or the episode list may have
    // arrived later (hence the still). The key only changes if the notice changes.
    montarEstreia(id, imdb);
    temEstreia = 1;
    ilha_cartao(ILHA_ESTREIA, &estreia); }
}
