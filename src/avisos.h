// NOTIFICATION CENTER: the only place where the app "calls" the person.
//
// Neither webOS nor Tizen delivers a notification to a closed app, and this app
// has no background service (see agendaviso.h). What can be done is to warn while
// the app is OPEN, and before this each thing warned in its own way: the update
// card opened by itself, the series reminder opened another card, and the friend
// recommendation only showed up for whoever opened the Salvos panel.
// Owner's request (19/09/2026): a toast when something arrives, BLUE/CH+ opens it,
// and a list with everything. Plus a channel for the OWNER to warn about a known
// defect while it is not fixed, and a way to send the log when the app crashes.
//
// FIVE SOURCES, one same item:
//   rec      friend recommendation (recomenda.c)         -> opens Salvos
//   agenda   series episode with a reminder has aired    -> opens the title
//   update   new version on GitHub (atualizacao.c)       -> opens the card
//   canal    owner's notice, from avisos.json in the     -> read only
//            repository itself (raw.githubusercontent.com)
//   crash    the app closed without a goodbye last time  -> "Enviar registro"
//
// The CRASH is detected by a MARK: sessao-viva.txt is written at startup and
// deleted on a clean exit. A mark present at the next startup = the previous
// session died (crash, SAM kill for memory, power). There is no way to tell which;
// the log is what says. main.c preserves the previous session's log in
// /tmp/nuvio-anterior.log BEFORE truncating the current one, and it is that file
// that "Enviar registro" sends (last 200 KB) to the recommendations service
// (servidor/recomendacoes, route /v1/registro). Only with the button; never on its
// own. The log already leaves out credentials (rede_url_publica in rede.h). On
// Tizen there is no file: only the version, the platform and the date are sent.
//
// THE OWNER'S CHANNEL is a JSON file in the repository, read every 30 min:
//   [{"id":"2026-09-19-guia","desde":"2026-09-19","ate":"2026-10-01",
//     "plataforma":"todas|lg|tizen","ate_versao":"1.3.1",
//     "titulo":"...","titulo_en":"...","texto":"...","texto_en":"..."}]
// `ate_versao` lets the notice reach only those still on a version with the defect.
//
// DISCIPLINE: network on its own thread, state behind a mutex, the drawing loop
// only reads. Screen keys in idioma_tab.h.
#ifndef NV_AVISOS_H
#define NV_AVISOS_H
#include <SDL2/SDL.h>

// Warns (toast + list item) that the interface language was chosen automatically.
// One item per language, so only once per language. Called by ajustes.c.
void avisos_idioma_definido(const char *codigo, const char *texto);
// 1 if the PREVIOUS session did not say goodbye (crash, kill for memory, power),
// already discounting the Tizen goodbye (hidden page = the TV was closed in the
// background, not a fall). Valid after avisos_iniciar; the safe mode (seguro.h)
// decides what to undo based on this. It exists because dados_despedida_ler erases
// what it reads: only avisos_iniciar may ask it, once.
int  avisos_sessao_anterior_caiu(void);
// Safe mode notice (setting undone, safe profile): enters the list with a toast.
// One item per `id`; the id carries the session number, so each fall warns once.
void avisos_modo_seguro(const char *id, const char *titulo, const char *texto);
void avisos_iniciar(void);   // depois de dados_iniciar; grava a marca de sessao
void avisos_abrir_sessao(void); // clears UI/personal notices, keeps the device notices
void avisos_encerrar(void);  // saida limpa: apaga a marca
// Last sign of life in the session mark: a window event ("oculto", "visivel",
// "foco-perdido"...) is written right away; NULL is the periodic beat (at most
// 1 every 60 s). See marcaGravar in avisos.c.
void avisos_sinal(const char *evento, float rssMb);
void avisos_atualizar(float dt, Uint32 agora);
void avisos_desenhar(Uint32 agora);
// 1 when it consumed the event (toast on screen with BLUE/CH+, or panel open).
int  avisos_evento(const SDL_Event *e);
int  avisos_aberto(void);
void avisos_abrir(void);
int  avisos_n_novos(void);
// THE CRASH CARD: opens once per crash, when the home is up and no other card is
// in front (app.c calls it as agendaviso_mostrar_se_houver). While open,
// avisos_evento takes all the keyboard.
void avisos_mostrar_se_houver(void);
int  avisos_cartao_aberto(void);
// TEST (#99): the focused line of the open center; -1 when it is closed.
int  avisos_teste_foco(void);

// ACTIONS REQUESTED BY THE PANEL, delivered to app.c once each (the same contract
// as spainel_pediu_abrir): the IMDb of a title to open, or one of the codes.
const char *avisos_pediu_abrir(void);
// AVISOS_ABRIR_AMIGOS: the friend-request line (the panel goes to the Amigos tab,
// where each request has Aceitar and Recusar).
enum { AVISOS_NADA = 0, AVISOS_ABRIR_SALVOS, AVISOS_ABRIR_ATUALIZACAO, AVISOS_ABRIR_AMIGOS };
int  avisos_pediu(void);

// MANUAL SENDING OF THIS SESSION'S LOG, via the "Enviar registro" line in Ajustes.
// Same destination and same cap (200 KB) as the crash card; the state is the same
// counter: 0 nothing, 1 sending, 2 sent, 3 failed.
void avisos_enviar_registro_atual(void);
// Sends only the structured report of a diagnostic session. Success requires HTTP
// 2xx and a record identifier returned by the server; the general log is not
// captured or mixed into this operation.
int  avisos_enviar_diagnostico(const char *execucao_id, const char *relatorio,
                               char *registro_id, unsigned tam_registro_id);
// Envio automatico (ajuste "Enviar registros sozinho"): chamado por quadro.
void avisos_envio_auto_passo(Uint32 agora);
int  avisos_envio_estado(void);
// THE LAST SENDING, for the log-sending panel (registro.c) and the Ajustes
// inspector. `motivo` says why the manual send failed: the server answered with an
// error (http), the TV has no internet (redesaude.h; it does not even try, and
// sends by itself when the network returns), the 30 s deadline ran out, the
// connection dropped, the login is missing, or this build has no server.
enum { AVISOS_ENVIO_OK = 1, AVISOS_ENVIO_SERVIDOR, AVISOS_ENVIO_OFFLINE,
       AVISOS_ENVIO_PRAZO, AVISOS_ENVIO_CONEXAO, AVISOS_ENVIO_CONTA,
       AVISOS_ENVIO_INDISPONIVEL };
#include <time.h>
typedef struct {
  int    disponivel;          // ha servidor de registros nesta compilacao
  int    estado, motivo, http, linhas, pendenteRede;
  long   bytes;
  time_t quando;              // inicio do ultimo envio manual
  char   codigo[8];           // code of the last manual sending (empty without a receipt)
  time_t autoQuando;          // ultimo envio automatico (0 = nenhum)
  int    autoHttp;
  Uint32 autoProximoMs;       // SDL_GetTicks of the next automatic one (0 = not marked)
  char   ultimoCodigo[8];     // o ultimo codigo recebido, de qualquer sessao
  time_t ultimoCodigoQuando;
} AvisosEnvio;
int  avisos_envio_info(AvisosEnvio *o);
#ifdef AVISOS_TESTE_ENVIO
void avisos_teste_envio(int estado, int motivo, int http, const char *codigo, long bytes, int linhas);
void avisos_teste_envio_auto(long haSeg, int http);
void avisos_teste_queda(const char *texto);
#endif

// THE LIST AS A COMPONENT, for the AVISOS tab of the Salvos panel: the host draws
// it in the box it has, keeps its own focus and calls _ok on OK. _ok returns 1
// when the line opens something else (the host closes); _marcar_lidos when closing.
// A line measures AVISOS_LINHA_H, EXCEPT the focused line of a channel notice,
// which grows to the full text: the host positions it through
// avisos_lista_y / avisos_lista_altura_linha, which know about this.
#include <stddef.h>
#define AVISOS_LINHA_H 164.0f
int   avisos_lista_n(void);
float avisos_lista_altura(void);
float avisos_lista_altura_linha(int linha, int focoLinha);
float avisos_lista_y(int linha, int focoLinha);
void  avisos_lista_desenhar(float x, float y, float w, float a, int focoLinha);
// The same list registering each line on the pointer (#99): `focar(linha, 0)`
// belongs to the host (indices of focoLinha; n = "Dispensar todos"), clipped to the
// band [clipY0, clipY1). focar NULL = does not register (= avisos_lista_desenhar).
void  avisos_lista_desenhar_ptr(float x, float y, float w, float a, int focoLinha,
                                void (*focar)(int, int), float clipY0, float clipY1);
// 1 = did something and the host closes; 2 = only changed place (friend requests:
// the panel goes to the Amigos tab and stays open).
int   avisos_lista_ok(int linha);
void  avisos_marcar_lidos(void);

// DISMISS (06/10, avisodisp.h). Removes the item from the list and records the key
// per profile: the same key does not come back, not even after a restart; a new
// event (another episode, another version) comes back. "rec" is an exception: it
// answers the recommendation instead of recording. The LAST LINE of the list, when
// there are items, is "Dispensar todos": avisos_lista_linhas() = n + 1 (the host
// navigates through it; avisos_lista_n() is still the count of notices), and
// avisos_lista_ok(n) dismisses all and returns 0 (the list stays, empty).
// avisos_lista_item: the id, the title for the menu and, for a premiere with the
// reminder still on, the imdb for "Remover lembrete" ("" if none). 0 = invalid line.
void  avisos_dispensar(const char *id);
void  avisos_dispensar_todos(void);
int   avisos_lista_dispensar(int linha);
int   avisos_lista_linhas(void);
int   avisos_lista_item(int linha, char *id, size_t tamId, char *titulo, size_t tamTit,
                        char *imdbLembrete, size_t tamImdb);

// The island (ilhacart.c): the most recent new episode (AV_AGENDA) not yet read,
// the item id is the series' imdb, and marking ONE item as read. A premiere
// POSTPONED in this session ("Depois", avisodisp_sessao_*) does not count.
int  avisos_estreia_pendente(char *id, size_t tamId, char *imdb, size_t tamImdb);
void avisos_marcar_visto(const char *id);

// Button of the ISLAND MODAL for a center notice (key "av:<id>", see anunciarItem
// in avisos.c): `botao` 1..3, what ilha_aviso_pediu delivered. Executes (open the
// title, save, send the log, open the update) and marks the item as read.
void avisos_ilha_acao(const char *chave, int botao);

#ifdef NV_WEBOS
// Linha [tv] e modelo (para o relato de falha de arranque; arranque.c).
void avisos_tv_linha(char *linha, size_t cap, char *modelo, size_t capModelo);
// POST sincrono, `segundos` de teto, em /v1/registro/arranque. 1 = confirmado.
int  avisos_enviar_arranque(const char *relato, const char *tv, int segundos);
#endif
#endif
