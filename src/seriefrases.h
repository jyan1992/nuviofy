// QUOTES AND PRODUCTION SHEET, for SERIES AND FILM. It is the owner's second request about the title page, and
// the part of it that depended most on research: almost everything that seems to exist for "curiosities" and
// "famous quotes" has no checkable source.
//
// WHAT WAS MEASURED BEFORE WRITING THIS (16/09/2026) - read before proposing any other source:
//
//   IMDb        has trivia and quotes, and HAS NO PUBLIC API. Scraping is out.
//   TMDB        has NO trivia or quotes. Checked against the real api:
//               `append_to_response=trivia,quotes` is accepted and SILENTLY IGNORED, and /movie/<id> returns none
//               of those keys.
//   Wikiquote   HAS them, is free, and has an api (MediaWiki). It is the source of the quotes.
//   Wikidata    HAS the production facts in a structured field (budget, box office, filming location, award,
//               broadcaster, episodes) and HAS the link from the imdb id to the Wikiquote page. It is the source
//               of the sheet, and the only honest path from "imdb id -> Wikiquote".
//
// MEASURED COVERAGE of Wikiquote (not assumed - 30 titles checked):
//   FILM: 11 of 14 had a page with lines (Matrix, Duna 2, Dark Knight, Good Will Hunting, Pulp Fiction, Forrest Gump,
//     Barbie, Knives Out, EEAAO, Kung Fu Panda 4, HTTYD 2025). No page: The Holdovers, The Menu, Planeta Terra II
//     (documentary).
//   SERIES: 4 of 12 had lines on the MAIN page (Severance 62, The Bear 153, Rick and Morty 21, Breaking Bad 11).
//     Friends, Avatar, Game of Thrones, The Sopranos, The Office and House of Cards have a page WITHOUT lines - they
//     are indexes that point to per-season subpages, and THE NAME OF THOSE SUBPAGES CANNOT BE DEDUCED: "Stranger
//     Things/Season 1" exists, "Breaking Bad/Season 1" does not. So this module does NOT chase subpages: it would be
//     a network trip that fails most of the time.
//
// Accepted consequence, stated on screen: for series, the section often does not appear. No invented quote is used
// to fill it.
//
// --- THE JUMP TO THE TIMESTAMP: MEASURED AND DISCARDED -----------------------------
//
// The owner asked whether the line could be tied to the minute of the film and open right there. The technical path
// exists (legenda.h already converts SRT/VTT into timed cues, and the subtitle addon already answers by imdb id), and
// it WAS MEASURED:
//
//   matching the Wikiquote lines against the English OpenSubtitles subtitle,
//   normalizing punctuation and case:
//     The Dark Knight     80 lines tested -> 21 exact + 16 approximate = 46%
//     Forrest Gump        55              -> 13 + 14                  = 49%
//     Pulp Fiction        78              -> 21 + 23                  = 56%
//     Good Will Hunting   79              ->  6 +  5                  = 13%
//     The Matrix          NO English subtitle in the addon (27 in other
//                         languages) - not even worth trying.
//
// That is: half the lines do not match, and even the ones that match carry a time that is valid for THAT subtitle file -
// another remux, another encoding, with or without a "previously on" recap, and the time drifts from seconds to minutes.
// A button that misses the scene in half the cases is worse than no button.
//
// So ONLY THE QUOTES stay on the detail page, which is what the owner said to do if it did not work ("se nao der deixe so
// as frase tb na pagina de detalhes" - if it doesn't work, just leave the quotes on the detail page too). What is measured
// above is what would have to change for this to become worth discussing again: a source of lines ALREADY WITH a time, per release.
#ifndef NV_SERIEFRASES_H
#define NV_SERIEFRASES_H
#include "gfx.h"

#define SF_FRASE_MAX 6
#define SF_FATO_MAX  6

// Opens the section. ONLY CALL WHEN THE PERSON ENTERS IT. `imdb` accepts "tt1234567" and the composite key
// "tt1234567:2:4". Serves film and series - the query is per work, not per episode.
void seriefrases_abrir(const char *imdb);
void seriefrases_fechar(void);
int  seriefrases_carregando(void);

// --- FRASES ------------------------------------------------------------------
int  seriefrases_n(void);
const char *seriefrases_quem(int i);    // character; "" when the page does not say
const char *seriefrases_texto(int i);
// Name of the Wikiquote page the lines came from, for the credit on screen.
const char *seriefrases_pagina(void);
// 1 when the page read is the Portuguese one; 0 when it is the English one. It changes the label: an English quote
// under a Portuguese app has to say it is in English.
int  seriefrases_em_portugues(void);

// --- PRODUCTION SHEET -------------------------------------------------------
// It is NOT called "Curiosidades". These are Wikidata fields, each with its own label; nothing here is a rewritten synopsis.
int  seriefrases_n_fatos(void);
const char *seriefrases_fato_rotulo(int i);
const char *seriefrases_fato_valor(int i);

void seriefrases_selecionar(int i);
int  seriefrases_selecionado(void);

// --- DESENHO -----------------------------------------------------------------
float seriefrases_desenhar(GfxRect r);        // painel de frases
float seriefrases_desenhar_fatos(GfxRect r);  // painel da ficha

#endif
