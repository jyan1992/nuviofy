// Casa (2026-12-14): does this remote have a CH+ key? Many Android TV remotes (the Mi Box one included) do not,
// and the hints kept telling people to press it. Android cannot be trusted to say so (a Bluetooth remote declares
// keys it does not have), so on Android the key only exists after it was pressed once; that is kept on disk, per
// device. Everywhere else the key is physical on every remote.
#ifndef NV_TECLACH_H
#define NV_TECLACH_H
#ifdef NV_ANDROID
int  teclach_existe(void);
void teclach_vista(void);   // called by main.c on each raw CH+ press
#else
static inline int  teclach_existe(void) { return 1; }
static inline void teclach_vista(void) {}
#endif
#endif
