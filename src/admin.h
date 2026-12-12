// ADMINISTRATOR PIN for this TV (2.1, per-profile settings).
//
// The administrator is the account's main profile (index 1). If the main profile
// already has a PIN on the account, that one applies (perfis_verificar_pin). If it
// does NOT, the TV creates its own local PIN: this file. It stays only on this TV,
// stored as salt + hash (iterated SHA-256), never in clear text, and it disappears
// when the account is signed out.
//
// It is a household lock (to stop a child changing the other profiles' settings),
// not a vault: 4 to 8 digits do not resist anyone who copies the file. That is why
// the PIN never goes to the account, nor to the log, nor to the m3 memory.
#ifndef NV_ADMIN_H
#define NV_ADMIN_H

#define ADMIN_PIN_MIN 4
#define ADMIN_PIN_MAX 8

// 1 if a local administrator PIN already exists.
int  admin_pin_definido(void);
// Creates/changes the PIN (digits only, ADMIN_PIN_MIN..MAX). 1 if it was saved.
int  admin_pin_definir(const char *pin);
// 1 if `pin` matches the saved one. Without a saved PIN it returns 0.
int  admin_pin_conferir(const char *pin);
// Apaga o PIN (sair da conta).
void admin_pin_esquecer(void);

// SHA-256 hex (64 chars + NUL) of a buffer; exposed for the test.
void admin_sha256_hex(const unsigned char *buf, unsigned long n, char *hex65);

#endif
