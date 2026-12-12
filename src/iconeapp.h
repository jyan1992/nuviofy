// APP ICON: gallery of alternative icons, FOR SUPPORTERS ONLY.
//
// Owner's request (01/10/2026): icons to swap in for the original, only for people who
// support on Patreon, "just leave it working in the code, then we release it and think
// about how". So:
//
//  - THE GATE IS ONE: apoiador_ativo(). Today it returns 0 for everyone; the owner forces
//    it with NUVIO_APOIADOR=1 in the environment, or with a file `apoiador.txt` starting
//    with "1" in the data folder (dados_dir()). Without the gate the "Ícone do app" line
//    does not appear in Settings and the icon in use is the Original, even if ajustes.txt
//    stores another one: whoever stops supporting goes back to the original on their own.
//  - WHAT IT CHANGES: the mark drawn INSIDE the app (iconeapp_desenhar) on every platform;
//    on Android also the launcher icon and banner (one <activity-alias> per icon, see
//    AndroidManifest.xml and NuvioActivity.trocarIcone), swapped when the app LEAVES the
//    foreground, because turning off the alias in use closes the task (measured); on the
//    Samsung .wgt also the opening image in HTML (tools/tizen-shell.html reads
//    localStorage "nuvio-icone"). The PACKAGE icon on LG (appinfo.json) and on Samsung
//    (config.xml / manifest of the .tpk) is fixed at installation: there it only changes
//    inside the app.
//  - With the Original the mark does NOT appear in the new places (side bar, catalogue
//    opening, login): the app stays exactly as it was. Only the gallery and "Sobre" show
//    the Original.
//
// Art: deploy/app/art/icones-app/<id>.png (tools/icones-app.sh), mark with a transparent
// background in the framing of the original icon; the dark tile is drawn.
#ifndef NV_ICONEAPP_H
#define NV_ICONEAPP_H
#include "gfx.h"

#define ICONEAPP_N 10

// 1 if the person supports (today: only forced, see above). Cheap: it stores the answer.
int  apoiador_ativo(void);
// Esquece a resposta guardada (testes; o dono gravou apoiador.txt com o app aberto).
void apoiador_reler(void);

void iconeapp_iniciar(const char *dirArte);
// Index 0..ICONEAPP_N-1 of the icon IN USE (0 = Original, without the gate).
int  iconeapp_atual(void);
const char *iconeapp_id(int i);                 // "original", "fenix", ...
const char *iconeapp_caminho(int i);            // arte absoluta, "" fora da faixa
// Mark of icon `i` in `r` (square). `ladrilho` = 1 paints the rounded dark background of
// the launcher icon underneath. Returns 0 while the texture has not arrived (the caller
// may draw something else).
int  iconeapp_desenhar(int i, GfxRect r, int ladrilho, float alpha);
// The mark in the NEW places (bar, opening, login): only with an alternative icon in use.
// Returns 1 if it drew.
int  iconeapp_marca(GfxRect r, float alpha);
// Takes the icon in use out of the core: launcher alias on Android, localStorage of the
// opening on Tizen. Idempotent; call it at startup and at each swap.
void iconeapp_aplicar_plataforma(void);
// 1 if the packaged art of icon `i` differs from `gravado` (content of iconeapp-arte.txt,
// NULL = never applied): time to apply it again.
const char *iconeapp_arte_atual(int i);   // "id:hash" do pacote
int  iconeapp_arte_mudou(int i, const char *gravado);
#endif
