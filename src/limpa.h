#ifndef NV_LIMPA_H
#define NV_LIMPA_H

#include <stddef.h>

// ADDON TEXT -> TEXT THAT THE APP'S FONTS DRAW (#144).
//
// The name/description formatters of sources (AIOStreams, Torrentio,
// MediaFusion...) decorate the line with emoji, flags, symbols, box drawing,
// maths letters and small caps. Inter (and the other embedded families)
// has almost none of that: each one came out as the .notdef rectangle, or pulled the
// whole line onto the fallback font, or was cut in the middle by the byte limit.
//
// This function is PURE and independent of SDL_ttf: it decides by table, not by available
// glyph. The output only has ASCII, Latin, common punctuation, "· × ★ ✓ →" and
// letters of other scripts (CJK, Cyrillic...): these are left for the fallback
// font of text.c, which knows how to open them.
//
//   emoji and pictograms     -> disappear; between two texts they become " · "
//   flag 🇬🇧                 -> language code ("EN"); unknown: the country
//   ✅ ✔ / ❌ ✖ / ⭐ 🌟      -> ✓ / × / ★
//   ⚡ ⚙ 🎞️ 📦 💾 🔊 🌐 ...  -> disappear (the number/word next to it stays)
//   │ ┃ ▸ ◆ ● ▪ ...          -> separator " · " (without repeating, without an edge)
//   𝐇𝐃𝐑 ＨＤＲ ᴴᴰ ᴇ ꜱ ₀₁ Ⓐ   -> ASCII letters/digits (dobra.c)
//   ZWJ, VS15/16, skin tone, tags, controls, U+FFFD -> disappear
//   invalid UTF-8 bytes      -> disappear (the output is always valid UTF-8)
//
// `flags`: NV_LIMPA_UMA_LINHA makes each \n become a separator (the font sheet
// has two description lines and breaks by word); without it, \n is kept and
// whoever draws breaks on it (txt_bloco).
//
// Returns the size written (without the NUL). If it does not fit, it cuts AT THE BOUNDARY of
// a codepoint, never in the middle of a UTF-8 sequence.
#define NV_LIMPA_UMA_LINHA 1
size_t nv_limpar_texto(const char *in, char *out, size_t tam, int flags);

// Add-on text mode: tidies ONE already-cleaned line. Spaces collapse, words made
// only of separators (| - / , • ·) are dropped at the start/end and doubled in
// the middle ("A |  | B" -> "A | B"), and separators glued to the first/last
// word go too ("31.4 GB | 43.2 Mbps |" -> "31.4 GB | 43.2 Mbps"). A hyphen
// inside a word (WEB-DL) is left alone. In place; returns the new length.
size_t nv_aparar_separadores(char *s);

#endif
