#ifndef NV_BADGES_H
#define NV_BADGES_H
#include <stdint.h>
#include "text.h"
#include "gfx.h"
// Selo "Assistido" do cartaz (Home e Biblioteca). Devolve a borda esquerda dele.
float badges_selo_visto(float px, float py, float w, float a);
// Check unico de todos os estilos (U4): disco no acento; `redondo` = a 45 graus
// embaixo a direita, senao topo direito. Devolve a borda esquerda.
void badges_check_disco(float cx, float cy, float d, float a);
float badges_check_cartao(GfxRect card, int redondo, float a);
void badges_progresso(GfxRect card, float frac, float a);
// Casa (2026-12-15): release date pill on the cards of the "Upcoming movies" row.
float badges_data_cartao(GfxRect card, const char *txt, float a);
void badges_carregar(const char *dir);
uint64_t badges_detectar(const char *metadata);
uint64_t badges_provedor(const char *name);
// The bit of the badge `id` ("v-dv", "q-remux", "a-dtshdma"...), 0 if it does not exist.
uint64_t badges_bit(const char *id);
// Row of tinted logos (r,g,b in 0..1), for the badge line of the Sources sheet. Returns the width used.
float badges_desenhar_tom(uint64_t mask,float x,float y,float maxW,float h,float r,float g,float b,float a);

// --- FORMAT MARK (29/09/2026) -------------------------------------------------
// HDR, Dolby Vision, Atmos, DTS, 4K...: wherever the app cites a video or audio format as a LABEL (badge,
// meta line, option title), it draws the mark and not the word. In running help text, the text stays text.
typedef enum {
  FMT_4K = 0, FMT_1080, FMT_720, FMT_SDR, FMT_HDR, FMT_HDR10, FMT_HDR10P, FMT_HLG,
  FMT_DV, FMT_ATMOS, FMT_DTS, FMT_DTSX, FMT_DTSHD, FMT_TRUEHD, FMT_DD, FMT_DDP,
  FMT_IMAX, FMT_IMAX_ENH, FMT_AV1, FMT_HEVC, FMT_AVC, FMT_REMUX,
  FMT_SD,   // at the end, so as not to shift the ones that already existed
  FMT_N
} FormatoMarca;
// Draws the mark with the TOP at y and `altura` of box (the art is centred in the box; centre the box on the
// neighbouring text line: y = textCenter - altura/2). Tints with (r,g,b) 0..1 and alpha `a`; without the art,
// writes the name. Returns the width taken.
float marca_formato(FormatoMarca f, float x, float y, float altura,
                    float r, float g, float b, float a);
float marca_formato_largura(FormatoMarca f, float altura);
const char *marca_formato_nome(FormatoMarca f);
// RESOLUTION name as the addons and the player write it -> the mark, or -1: "4K"/"UHD"/"2160p" -> 4K,
// "1080p"/"FHD" -> 1080p, "720p"/"HD" -> 720p (the "HD" of IPTV packages, next to FHD, is 720p) and "SD" -> SD.
// No box.
int marca_resolucao(const char *nome);
// Label whose format word becomes the mark: "Sem HDR" -> "Sem" [HDR]. `rotulo` is the key in Portuguese
// (translated here); `y` is the TOP of the text line and the mark is centred on it. Returns the width drawn.
float marca_rotulo(TxtEstilo est, const char *rotulo, FormatoMarca f, float x, float y,
                   float altura, int tinta, float a);
float marca_rotulo_largura(TxtEstilo est, const char *rotulo, FormatoMarca f, float altura);
// HDR mark that the SOURCE announces (not what the panel activated), or -1.
int badges_fonte_hdr_marca(uint64_t mask);
float badges_desenhar(uint64_t mask,float x,float y,float maxW,float height,float alpha);
// The SAME row in DARK ink, to draw OVER a light surface (selected line). See the note in badges.c.
float badges_desenhar_escura(uint64_t mask,float x,float y,float maxW,float height,float alpha);
// COLOURED BADGES (#198): the same row, each mark on a piece with a dark base, ink of the group at 20 % and a
// border in the group's colour (palette of the initial Nuvio wiki pack; see badges.c). `height` is the box of
// the ART, as in badges_desenhar; the piece extends 3 px up and down. The same over a dark line, a focused line
// and glass.
float badges_desenhar_selos(uint64_t mask,float x,float y,float maxW,float height,float alpha);
// Casa (2026-12-18): chips hChip tall (top at yTopo) with the mark art hArte tall inside, for the title page badge line.
float badges_desenhar_selos_chip(uint64_t mask,float x,float yTopo,float maxW,float hChip,float hArte,float alpha);
// Group colour of the badge `id` ("r-4k", "p-netflix"...), 0..1. 0 = unknown id.
int badges_cor_selo(const char *id,float *r,float *g,float *b);

// --- TEXT BADGES (the SINGLE badge TABLE, 21/09/2026) -------------------------
//
// "Novo", "Up next", "1h 46min restantes", "14", "Na biblioteca", "Filme": each one was drawn with its own
// numbers (34, 32, 30 and 28 px tall, radii 0.22/0.18/0.5, backgrounds 0.13 to 0.16). A badge is always the
// SAME thing: a PILL of BADGE_H, TXT_CAPTION2 (21/400), padding BADGE_PADX. Only the COLOUR changes, and it
// changes by STYLE, never by a value hard-coded in the caller:
//
//   BADGE_NEUTRO        background 0.10/0.11/0.13 at 85 %, text 235, common meta
//   BADGE_APAGADO       the same background, text 170, missing/negative state
//                       ("Fora da biblioteca", "Nao assistido")
//   BADGE_REALCE        highlight at 18 % with text 235, positive state
//                       ("Na biblioteca", "Assistido")
//   BADGE_REALCE_CHEIO  full highlight with the ink of ajustes_tinta_foco, real emphasis ("Novo")
//   BADGE_SOBRE_REALCE  for a badge INSIDE a focused line (surface in the highlight colour): ink at 12 %
//                       and text ajustes_tinta_foco2
//
// IMDb is a MARK and not a badge: yellow #F5C518 with "IMDb" in black in TXT_MINI, and the rating as text
// right after. badge_imdb returns the width of the pair.
typedef enum {
  BADGE_NEUTRO = 0, BADGE_APAGADO, BADGE_REALCE, BADGE_REALCE_CHEIO,
  BADGE_SOBRE_REALCE
} BadgeEstilo;
#define BADGE_H      28.0f
#define BADGE_PADX   12.0f
#define BADGE_GAP    10.0f    // entre selos lado a lado
#define BADGE_IMDB_W 50.0f    // a marca amarela; a nota vem depois
#define BADGE_IMDB_R 5.0f
#define BADGE_IMDB_GAP 8.0f
// Width that badge_desenhar will take (same count), to anchor from the right or to cut the text beside it.
float badge_largura(const char *texto);
// Desenha o selo com o canto superior esquerdo em (x, y) e devolve a largura.
float badge_desenhar(float x, float y, const char *texto, BadgeEstilo estilo, float a);
// IMDb mark + rating (hundredths, "8,4" / "8.4" depending on the language). `escuro` = the rating in dark ink
// (over a light surface). Width 0 when the rating is <= 0.
float badge_imdb(float x, float y, int nota, int escuro, float a);
float badge_imdb_largura(int nota);
#endif
