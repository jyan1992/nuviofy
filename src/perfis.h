// Account profiles.
//
// Everything the sync asks for carries `p_profile_id`. Without choosing a profile the app
// would always sync profile 1, and on a family account that means showing another person's
// list and, worse, WRITING that person's progress. That is why profiles come before any other
// surface.
//
// THE ACCOUNT OWNER is not necessarily whoever signed in: `get_sync_owner` returns the id of
// whoever really owns the data (shared account). MEASURED: the RPC exists and answers a raw
// JSON string with the uuid. The read of the addons table filters by THAT id, not by the
// token's `sub`.
#ifndef NV_PERFIS_H
#define NV_PERFIS_H
#include <stdint.h>

#define CONTA_PERFIL_MAX 8

typedef struct {
  int  indice;          // profile_index (1..n): this is what goes in p_profile_id
  char nome[64];
  char corHex[10];      // avatar_color_hex, "#1E88E5"
  // MEASURED on this account: `avatar_url` comes back NULL, and `avatar_id` ("avatar_lalo") only
  // becomes an image through the `avatars` table, which does NOT exist on this server (PGRST205).
  // So when there is no url, there is no photo to fetch: the circle with the initial is the
  // representation, not a workaround.
  char avatarUrl[300];
  // profile_background_url: this profile's BACKGROUND art, from the same `mapProfileRow` (section
  // 1.5 of PLANO-CONTA-SYNC). It is what gives each profile its own screen instead of a grid of
  // coloured circles. Like the avatar, it is a URL downloaded by tex_cache: no person's art goes
  // into the package, which is what the check in tools/arm.sh exists to prevent.
  char fundoUrl[300];
  int  primario;        // is_primary
  int  temPin;          // veio de sync_pull_profile_locks
  // uses_primary_plugins: this profile READS the addons of profile 1 instead of having its own.
  // See perfis_ativo_addons().
  int  usaAddonsDoPrimario;
} ContaPerfil;

// Fetches the profiles and the owner. BLOCKS: call it from the sync thread. Returns how many
// it found. Zero is NOT an error: a new account may have no profile created, and in that case
// the app works with the implicit profile 1.
int perfis_puxar(void);
// Dispatch-time identity: responses from an older visit are discarded.
int perfis_puxar_sessao(uint64_t sessao, const char *usuario, const char *jwt);

int           perfis_n(void);
const ContaPerfil *perfis_item(int i);
// The profile in effect, or NULL when the list has not arrived yet.
const ContaPerfil *perfis_item_ativo(void);
const char   *perfis_dono(void);        // uuid from get_sync_owner; "" if it did not come

// The ACTIVE ContaPerfil. Persisted to disk: choosing again on every startup would be a
// question the app already knows how to answer.
int  perfis_ativo(void);                // profile_index; 1 when nothing was chosen
// The ADMIN (2.1): the account's main profile (is_primary), or 1 when the account has none.
// It cannot be chosen.
int  perfis_principal(void);
// The profile the ADDONS COME FROM: the same as perfis_ativo(), except when the profile inherits
// the primary's (uses_primary_plugins), and then it is 1.
int  perfis_ativo_addons(void);
void perfis_definir_ativo(int indice);
// A confirmed opening starts a new live session, including reopening the same
// profile. Saved data belongs to the profile; asynchronous results also belong
// to this particular visit. Publication guards never cover network requests.
uint64_t perfis_sessao_geracao(void);
// Account boundaries invalidate workers without confirming or bypassing a PIN.
void perfis_invalidar_sessao(void);
int perfis_sessao_atual(uint64_t geracao);
int perfis_sessao_travar(uint64_t geracao);
void perfis_sessao_destravar(void);
// Called on the UI thread before changing the active identity. Playback can
// finish and save progress under the profile that is leaving.
void perfis_ao_abrir_sessao(void (*antes)(void));
// Reads from disk the active profile AND THE PROFILE LIST of the LAST session. Call it once at
// startup, before app_iniciar.
//
// THE LIST IS CACHED TOO, not only the active index. Without it the choice screen has nothing to
// draw before the sync answers: it could only appear seconds later, ON TOP of an already visible
// home, which is how it used to behave. With the cache it opens on the FIRST frame, with the right
// names and colours, and the sync only confirms. The file belongs to the user, lives in the data
// folder and disappears in perfis_esquecer() together with the rest.
void perfis_carregar_ativo(void);

// 1 when the choice screen has a REAL question to ask in this session.
//
// The rule, and why each line:
//   - no profile          -> 0. A new account works with the implicit profile 1;
//                            asking would be a screen with no possible answer.
//                            This also holds for someone with NO account: with no session
//                            there is no list, so nothing appears.
//   - one profile, no PIN -> 0. A question with a single answer is not a question, and on a
//                            TV it costs a click on every opening.
//   - one profile WITH PIN -> 1. The lock exists precisely so the device does not open the
//                            profile on its own; skipping it here would switch it off.
//   - two or more         -> 1, ONCE PER SESSION. On a living room TV, whoever turns the device
//                            on today is not necessarily whoever turned it off yesterday, and
//                            silently inheriting yesterday's choice is exactly what makes the
//                            app write progress to the wrong profile.
//
// "Once per session" is what separates this from an obstacle: after choosing, or after
// dismissing with Back, it returns 0 for the rest of the run, so going back to the home never
// reopens the question.
int  perfis_precisa_escolher(void);
// Casa (2026-12-14): opt-in of this TV. Never confirms a PIN and never closes an explicit "Switch profile".
void perfis_lembrar_ultimo_configurar(int ligado);

// The SAME condition, WITHOUT the session flag: 1 when the current list offers no choice at all
// (zero profiles, or only one that is unlocked).
//
// It exists because the screen is also opened ON PURPOSE by the "trocar de perfil" menu item.
// There the session flag is already on, so asking perfis_precisa_escolher() would make the screen
// dismiss itself on the next frame. Two functions and not two copies of the rule: this one is the
// rule, and perfis_precisa_escolher() is it plus the flag.
int  perfis_sem_escolha(void);

// 1 when Back can dismiss the screen without an explicit choice: there is a profile saved from the
// previous session AND it is not behind a PIN. Without this second condition, Back would bypass the lock.
int  perfis_pode_dispensar(void);

// Confirms the profile that was already saved, without rewriting the file. This is what Back does:
// it ends this session's question, keeping yesterday's answer.
void perfis_manter_ativo(void);

// Which SLOT (0..n-1 of the list, not the profile_index) the screen starts focusing: that of the
// active profile, or 0 when it is no longer in the list. Opening the screen with the cursor on the
// first profile would suggest that the choice was lost.
int  perfis_indice_sugerido(void);

// What the screen must do when OK is pressed on slot `i`. It exists as a separate function, instead
// of an `if (p->temPin)` inside the screen, because it is the rule that a test without SDL can prove.
typedef enum {
  PERFIL_ACAO_NADA = 0,   // slot that does not exist
  PERFIL_ACAO_ENTRAR,     // pode entrar direto
  PERFIL_ACAO_PIN         // travado: pedir o PIN antes
} PerfilAcao;
PerfilAcao perfis_acao(int i);

// Validates the PIN of a locked profile. BLOCKS.
//
// THREE answers, and the third is why this is not a boolean:
//    1  the server accepted
//    0  the server refused: the PIN is wrong
//   -1  could not ask (no network, or the server answered with an error)
//
// Merging -1 with 0 would make a TV with no network say "PIN incorreto" to whoever typed the
// right PIN, and make that person try again forever.
int  perfis_verificar_pin(int indice, const char *pin);

// Forgets the profiles, the owner and the saved choice. Called on SIGN OUT: keeping the choice would
// make the next account start by syncing the previous account's `p_profile_id`, that is, WRITING
// progress to the wrong profile.
void perfis_esquecer(void);

#endif
