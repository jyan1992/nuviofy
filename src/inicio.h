// THE START OF THE STREAM: DEADLINES AND EXPLANATION (#202, "tempo de inicio").
//
// Measured on D1 (07/10, 367 starts): from Play to the first frame the median is
// 5 to 10 s and the p90 15 to 27 s. Part of it comes from dead waiting (a source that does not open
// held for 20 to 30 s, a silent add-on). OWNER'S RULE: never lower the
// quality the person configured to gain time. Here only the waiting gets cut, and what is happening is EXPLAINED so the person can change the setting if they want.
//
// Pure (no SDL), for the Mac test (tests/inicio_rapido.sh).
#ifndef NV_INICIO_H
#define NV_INICIO_H

// --- OPENING WATCHDOG (movie/series, automatic source) -----------------------
// With no sign of life at all the deadline is SHORT (15 s: a 10 GB 4K MKV took
// 10.7-12.5 s to be ready on a TCL, see fontevolta.h); with data arriving (buffer rising) the long one as always. The short one only counts when the next candidate is NOT WORSE than the
// current one (same resolution and Dolby Vision, or better): switching source for
// delay to land on a 1080p would be lowering quality out of haste, and only the
// person decides that. With no next one, there is nowhere to go: the long one.
#define INICIO_ABRE_SEM_SINAL_MS 15000u
#define INICIO_ABRE_COM_DADO_MS  30000u
// 4K / Dolby Vision with no frame yet: TCL 12/10, Silo 2160p DV via the debrid
// took 12 s to the tracks and 24 s to the first frame; the 30 s deadline
// discarded the good source. A frame already drawn never loses (owner, 12/10).
#define INICIO_ABRE_PESADO_MS    60000u

typedef struct {
  int tocou;             // the source has already played in this session (never loses)
  int proximaSemPerda;   // there is a next candidate not worse than the current one
  int dadoChegando;      // buffer subindo / pipeline pronto
  int quadro;            // the player has already drawn a frame of this source (never loses)
  int pesado;            // fonte 4K ou Dolby Vision
  unsigned desdeMs;      // since the source was handed to the player
} InicioAbertura;

unsigned inicio_abre_prazo_ms(const InicioAbertura *g);
int      inicio_abre_vencida(const InicioAbertura *g);

// --- THE EXPLANATION ON THE ISLAND --------------------------------------------------------
// Past INICIO_EXPLICA_MS without an image, or there was a source switch: the island says in words what it is waiting for. Transient and never blocking.
#define INICIO_EXPLICA_MS 4000u

enum {
  INI_NADA = 0,
  INI_ESPERA_UM,       // "Esperando PenguPlay (lento)"
  INI_ESPERA_MUDO,     // "WebStreamr nao respondeu da ultima vez"
  INI_ESPERA_VARIOS,   // "Esperando N add-ons"
  INI_NAO_RESPONDEU,   // "WebStreamr nao respondeu"
  INI_VERIFICANDO,     // "Verificando a fonte..."
  INI_FALLBACK,        // "Fonte falhou, tentando a proxima"
  INI_ABRINDO_DEBRID   // "Abrindo 4K pelo debrid..."
};
enum { INI_FASE_BUSCA = 1, INI_FASE_VERIFICA = 2, INI_FASE_ABRE = 3 };

typedef struct {
  unsigned desdeMs;   // desde o Play
  int fase;           // INI_FASE_*
  int pendentes;      // add-ons that the automatic decision is still waiting for
  int pendenteMudo;   // the only one missing has already gone without answering in the previous search
  int fontesChegaram; // outros add-ons ja trouxeram fontes nesta busca
  int semResposta;    // add-ons que desistiram nesta busca
  int tentativa;      // 1 = primeira fonte; 2+ = troca depois de falha
  int viaDebrid;      // a fonte aberta vem de debrid
} InicioSinais;

int inicio_motivo(const InicioSinais *s);

#endif
