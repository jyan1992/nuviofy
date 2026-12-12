// THE DOLBY VISION SCREEN IN MKV (webOS, #203).
//
// The DV path for MKV swaps the TV's player for our demux: the TV opens the
// file in HDR10, the app reads the header, decides DV and reopens through its own path.
// Without coverage the person saw all of this: the HDR10 with sound, the "Abrindo
// fonte" twice and the pause panel on the preroll (owner, C9, 08/10). This screen
// covers the whole opening: it comes in when Play lands on a source that will try
// DV and only leaves with DV playing, or with the honest reason for not having DV.
//
// PURE MACHINE. dvt_* reads no clock nor backend: it receives the signals of the frame
// (DvtelaSinais, assembled by the player from video_dv_fase) and the `agora`.
// This is what the tests exercise (tests/dvtela.c). The app's single instance,
// with the log and the animation, is the dvtela_* functions; the drawing lives in
// dvtelaui.c.
#ifndef NV_DVTELA_H
#define NV_DVTELA_H
#include <SDL2/SDL.h>

// The steps, in the order they happen. Each one only lights up with the real signal.
enum {
  DVT_PASSO_LER = 0,   // lendo o cabecalho do arquivo
  DVT_PASSO_ACHOU,     // Dolby Vision perfil N no arquivo
  DVT_PASSO_AUDIO,     // the audio track was changed (only when it happens)
  DVT_PASSO_ABRIR,     // o nosso demux abrindo a fonte (a parte lenta)
  DVT_PASSO_IMAGEM,    // the TV accepted the stream; filling before the 1st frame
  DVT_PASSOS
};

// Why the screen left.
enum {
  DVT_SAIDA_NADA = 0,
  DVT_SAIDA_DV,        // DV confirmado pelo pipeline e tocando
  DVT_SAIDA_RECUSA,    // o arquivo fica em HDR10 (motivo em `recusa`)
  DVT_SAIDA_VOLTAR,    // a pessoa voltou (Voltar)
  DVT_SAIDA_HDR10,     // a pessoa escolheu assistir em HDR10 agora
  DVT_SAIDA_FONTE      // the source changed to one without DV, or failed
};

// What a key did with the screen standing.
enum {
  DVT_EV_NADA = 0,     // screen off: the key follows the usual path
  DVT_EV_ENGOLIU,      // the screen kept the key
  DVT_EV_HDR10,        // OK on the button: the player calls video_dv_recusar
  DVT_EV_VOLTAR        // Back: the player leaves as usual
};

// O que o backend disse NESTE quadro (video_dv_fase, VideoDvFase).
typedef struct {
  int sessao;
  int sondado, perfil;
  int audioTrocado;
  char audioDe[16], audioPara[16];
  int caminho, fonteAberta, carregado, dvConfirmado, tocando;
  int recusa;          // VIDEO_DV_NAO_*
  int falhou;
} DvtelaSinais;

typedef struct {
  int ativa;           // the screen has the picture and the keys
  int passo;           // DVT_PASSO_* em curso
  int perfil;
  int audioTrocado;
  char audioDe[16], audioPara[16];
  int saida, recusa;   // por que saiu (DVT_SAIDA_*, VIDEO_DV_NAO_*)
  int dica;            // nada mudou ha DVT_DICA_MS: a dica calma
  unsigned sinaisVistos;   // the signals of the last frame (what counts as a change)
  Uint32 entrouEm, mudouEm, saiuEm;
} DvtelaEstado;

// Without a change of step for this time, the calm hint (it is not an error).
#define DVT_DICA_MS 60000u

void dvt_entrar(DvtelaEstado *e, Uint32 agora);
// One frame. Returns DVT_SAIDA_* when the screen left in THIS frame, 0 otherwise.
int  dvt_passo(DvtelaEstado *e, const DvtelaSinais *s, Uint32 agora);
void dvt_sair(DvtelaEstado *e, int saida, Uint32 agora);

// --- a instancia do app ------------------------------------------------------
void dvtela_entrar(Uint32 agora);
int  dvtela_ativa(void);
// Still drawing (active, or fading over the film): the player does not show the
// pause nor the opening card while this is 1.
int  dvtela_visivel(void);
float dvtela_alfa(void);
float dvtela_dica_alfa(void);
// The title's art (the blurred background of the screen); "" or NULL = only the dark.
void dvtela_definir_arte(const char *url);
// The frame: step of the machine, spring of the entry/exit and the log. Returns
// DVT_SAIDA_* in the frame in which the screen left.
int  dvtela_atualizar(const DvtelaSinais *s, float dt, Uint32 agora);
// Key with the screen standing (DVT_EV_*).
int  dvtela_evento(const SDL_Event *e, Uint32 agora);
void dvtela_sair(int saida, Uint32 agora);
const DvtelaEstado *dvtela_estado(void);
int  dvtela_foco_botao(void);
// Log line "[dvtela] ..." (without the URL; number and name of the step).
const char *dvtela_nome_passo(int passo);
const char *dvtela_nome_saida(int saida);

// THE PRESENTATION (#205): the screen has two faces over the SAME machine. With the
// Detailed opening there is the usual card; with Cinema, the calm variant
// (art set back, logo, Dolby Vision mark, track and one line) and Up / Down
// shows the card, as abrecine_tecla does in the normal opening.
enum { DVT_VAR_DETALHADA = 0, DVT_VAR_CINEMA };
// Pure: the face by the setting rule and by the person's key.
int  dvt_variante(int aberturaDetalhada, int detalheTecla);
// Per frame, from the player: the setting (or the key that opened the card in the normal opening).
void dvtela_apresentacao(int aberturaDetalhada);
// The two fittings of the normal opening (desenharCinema, player.c) on the Cinema face: the
// mark above the logo (top = top of the logo) and ONE step line in the stack of lines.
// corner: 0 = Centre (x is the middle), 1 = Corner (x is the edge). a = the veil of the opening.
void  dvtela_abertura_marca(int canto, float x, float topo, float a);
float dvtela_abertura_linha(int canto, float x, float y, float a);   // devolve o deslocamento
int  dvtela_variante(void);   // a cara de agora (DVT_VAR_*)

// Drawing (dvtelaui.c), above everything of the player and the island.
void dvtela_desenhar(Uint32 agora);

// The preview of the new releases (novidades_cartao.c): the same card, in miniature,
// with the state the caller assembles (dvt_entrar / dvt_passo) and its own springs.
// Does not touch the player's instance. dt in seconds, agora in ms.
void  dvtela_previa_zerar(void);
void  dvtela_previa_avancar(const DvtelaEstado *e, float dt);
void  dvtela_previa_desenhar(float x, float y, float s, const DvtelaEstado *e, Uint32 agora, float a);
float dvtela_previa_largura(void);
float dvtela_previa_altura(void);

#ifdef NV_SHOT_HOOKS
void dvtela_abertura_zonas(float marca[4], float linha[4]);  /* x y w h */   // capturas: onde o DV desenhou
void dvtela_abertura_zona_linha(float y, float w);
void dvtela_shot_relogio(Uint32 ms);   // capturas: o brilho do passo parado num instante
#endif

// Pointer tests (#99): 1 with the screen and the button registered.
int dvtela_teste_ponteiro(void);
#endif
