// "Perfil infantil" (kids profile) flag, per profile, on this TV.
//
// The Nuvio account has no kids-profile column (sync_pull_profiles does not bring it),
// so the flag is LOCAL: a file in the data folder with the profile_index flagged. It
// goes with the account (perfis_esquecer -> sync.c calls perfil_infantil_esquecer).
// What consumes it today is Assistir Juntos, which sends `infantil:1` to the server;
// the server applies the rules.
#ifndef NV_PERFILINFANTIL_H
#define NV_PERFILINFANTIL_H

// 1 if profile `idx` (profile_index) is flagged as kids. Default 0.
int  perfil_infantil(int idx);
// Atalho: o perfil ativo (perfis_ativo()).
int  perfil_infantil_ativo(void);
// Flags/unflags and saves. Returns 1 if it saved (or it was already like that).
int  perfil_infantil_definir(int idx, int ligado);
// Apaga todas as marcas (sair da conta).
void perfil_infantil_esquecer(void);

// 2.1: the Settings menu can be LOCKED on a kids profile (it only opens with the
// administrator PIN). It only applies when the profile is also a kids profile. Its own
// file (perfil-ajustes-travados.txt), same rule as signing out of the account.
int  perfil_ajustes_travados(int idx);
int  perfil_ajustes_travar(int idx, int travado);

#endif
