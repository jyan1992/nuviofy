// SUPPORT THE PROJECT: the donation addresses and each one's QR code.
//
// Owner's request (06/10): "put the patreon and ko-fi qr code at the end [of what's
// new] and in settings too". They appear in two places, both discreet and optional:
// the last page of the 2.0.1 what's new card (novidades201.c) and Settings › About
// and help › Support the project.
//
// ONE PLACE ONLY FOR THE ADDRESSES: changing it here changes both. An empty address
// = that QR disappears (and the other stays alone, centered).
#ifndef NV_APOIO_H
#define NV_APOIO_H
#include "gfx.h"
#include "text.h"

#define NV_URL_PATREON "https://www.patreon.com/cw/CraaazyDevs"
#define NV_URL_KOFI    "https://ko-fi.com/iqui27"
#define NV_URL_DISCORD "https://discord.gg/9NWr6SHyzJ"

// Discord compartilha so o desenho; APOIO_N/apoio_qual continuam so doacoes.
// Casa (2026-12-14): Nuviofy's own Ko-fi page (the owner: "anche sull'app metterei ... fai una donazione"). It sits
// AFTER Discord so that apoio_n/apoio_qual keep meaning the original author's two addresses: the what's new cards
// of the old versions lay those out by count and must not change. Only Settings draws this one, first.
#define NV_URL_NUVIOFY "https://ko-fi.com/nuviofy"
enum { APOIO_PATREON = 0, APOIO_KOFI = 1, APOIO_N, APOIO_DISCORD = APOIO_N, APOIO_NUVIOFY, APOIO_TOTAL };

// Quantos enderecos estao preenchidos, e o i-esimo deles (APOIO_*); -1 fora.
int apoio_n(void);
int apoio_qual(int i);
const char *apoio_nome(int qual);       // "Patreon", "Ko-fi"
const char *apoio_url(int qual);
// The address without "https://" and without "www.", to read under the code.
const char *apoio_url_curta(int qual);

// The QR on a light card of side `lado` (px), rounded corners, the symbol at 93% of
// it (NEAREST, centered). Ko-fi: the owner's official QR (marcas/kofi-qr.png, points
// to ko-fi.com/K0S82835VO), with the generated one from NV_URL_KOFI until it loads.
// Returns 0 if the address is empty or does not fit in the generator.
int apoio_qr(int qual, float x, float y, float lado, float a);

// The package's artwork folder (app_iniciar): the official Ko-fi badge lives in
// marcas/kofi-badge.png. Without calling it, "deploy/app/art" applies (Mac and tests).
void apoio_dir(const char *dirArte);
// The LABEL below the QR, of height `h`: the official "Support me on Ko-fi" badge
// (image) and, for Patreon, a plate in the same shape drawn here (the repository has
// no official Patreon logo, so only the name goes). Returns the width used; `centro` =
// 1 centers on x, otherwise x is the left edge.
float apoio_rotulo(int qual, float x, float y, float h, int centro, float a);

// Frees the textures (when switching GL context; the app does not need to call it).
void apoio_soltar(void);
#endif
