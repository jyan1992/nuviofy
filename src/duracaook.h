// "KEEP THIS SOURCE" IN THE DURATION WARNING (owner, 16/10/2026).
//
// The player compares the file's duration with the catalogue's. Very different (half or double,
// and more than 10 min) means, almost always, another work; on automatic the source was swapped
// on the spot. But there are real releases like that: the film Kaguya-sama "The First Kiss That
// Never Ends" (96 min) also came out cut into 4 episodes of 25 min, and automatic skipped all of them.
//
// Now automatic shows the warning with a count and the "Keep this source" button (OK). Keep stores
// the TITLE (the film, or the whole series) for the account and the profile, on disk: from then on
// the different duration of that title neither skips nor warns. Up to DURACAOOK_MAX titles; the
// oldest one goes out.
#ifndef NV_DURACAOOK_H
#define NV_DURACAOOK_H

#define DURACAOOK_MAX 200
#define DURACAOOK_ARQUIVO "duracao-ok.txt"

// 1 if the person has already asked to keep a source of different duration for this title.
int  duracaook_tem(const char *conta, int perfil, const char *titulo);
// Stores (and writes) the title for the account/profile.
void duracaook_guardar(const char *conta, int perfil, const char *titulo);

// For tests: forgets what is in memory (the next access rereads the disk).
void duracaook_zerar(void);

#endif
