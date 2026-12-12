// THE SOURCE THE PERSON CHOSE, remembered by title and by profile.
//
// WHAT THIS FIXES: issues #56 and #57, which are the SAME hole seen from two sides: the app never stored which source the person picked on the sheet. `stream_automatico()` scores the list and returns the best one by the owner's rule (MP4 4K DV first), and that rule DOES NOT KNOW that the source the person picked by hand was the only one with dubbed audio. So:
//
//   #56  on the next episode the scoring picks another source (subtitled, or from another provider), and the person goes back to the sheet and searches for theirs again, among dozens of lines.
//   #57  "Resume" on the title page never resumes on the SAME source, because no source is stored to resume.
//
// --- THE EQUALITY RULE, AND WHY THIS ONE AND NOT ANOTHER ---------------------
//
// "The same source" in the NEXT episode cannot be the url: it changes in every episode, and in debrid links it is still signed and expires within minutes (see streams.h). It cannot be `arquivo` or `tamanhoMB` for the same reason. It cannot be the index in the list: the list comes from addons in parallel and the order does not repeat.
//
// What is left in `Stream` that does NOT change from one episode to the next:
//
//   provedor  the addon that returned the source (Torrentio, AIOStreams, MediaFusion ...). It is the most stable field in the struct: it comes from the addon registry, not from the response.
//   rotulo    the stream's `name`. In Torrentio it is "Torrentio\n1080p", in AIOStreams it is the service + the quality. It changes little between episodes, but it DOES change (some addons put the size there). So it is only a TIEBREAKER, never a requirement.
//   altura    the resolution. Stable per release track; also a tiebreaker.
//
// And what issue #56 says in capital letters: "the source I chose has a specific dub that the others don't have". That data has NO field of its own in the struct: it is written inside `rotulo` and `descricao`, as a flag (🇧🇷) or in words ("Dual Audio", "Dublado", "Latino"). That is why the key is PROVIDER + TRACK, where the track is the language/audio signature extracted from those texts (see fontepref_trilha). Without the track, "same provider" returns the first Torrentio source that shows up, which is exactly the subtitled one the person does not want.
//
// STRICT MATCHING, ON PURPOSE: provider AND track must match. A second layer "provider only" was considered and REJECTED: it delivers a source from the right addon with the wrong audio, which is the complaint in the issue, and it does so while looking as if the app remembered. If nothing matches, it falls silently back to stream_automatico(), today's behavior.
//
// --- AND BEFORE ALL OF THIS, THE bingeGroup ---------------------------------
//
// The signature above was born because the app NEVER READ the field where the addon already states the answer. The Stremio protocol has `behaviorHints.bingeGroup`: a label the addon puts on every stream it considers THE SAME SOURCE across episodes. Whoever provides the field settles the match without any heuristic: there is nothing to guess about language, resolution or release group, because whoever produced the list already grouped them.
//
// So the order is:
//
//   1. bingeGroup EQUAL. The addon declared it; the discussion is over.
//   2. provider + audio track. For the addons that do not send the field, which are many, and for the episode where the addon CHANGED the bingeGroup (debrid service change, cache change, addon version change). The heuristic was not replaced: it became the safety net below.
//   3. -1, and stream_automatico() takes over, as always.
//
// UPDATE (owner, 15/10/2026): before all this comes the RELEASE (same addon + same release fingerprint, fontepref_lancamento), and the layers became points in a single pass: the table is next to fontepref_lancamento, below. Reason: with a broad bingeGroup ("aio|1080p") several releases tied and the first one in the addon's list won, not the one the person chose. Nothing matching still means -1.
//
// Layer 1 does NOT REQUIRE a provider: the bingeGroup is the addon's declaration about source identity, and this is how the web app uses it (one `find` by bingeGroup, looking at nothing else). Layer 2 still requires both, for the reason in the previous paragraph.
//
// --- WHY THE PREFERENCE WINS ------------------------------------------------
//
// See FONTEPREF_VALIDADE_S. A preference from months ago points to a provider that may no longer even be installed.
//
// FIX OF 17/09: this passage said that the preference "hides the sources sheet, because detail.c queries fontepref_tem to decide whether to ask or to play". It no longer does. The short tap on the episode card now ALWAYS PLAYS, with or without a preference: the sheet stays on the card's hold (episode menu) and on the hold of the primary button. Tying "play directly" to having a saved preference was the very defect of issue #57: only a manual choice is saved, so whoever never opened the sheet never played directly.
//
// ONLY THE MANUAL CHOICE IS SAVED. What the automatic pick chooses does not become a preference: whoever never opened the sheet keeps the scoring rule, untouched, forever.
//
// WHERE IT STOPS: it does not talk to the network and does not check any link. Whether the source resolves is still checked by stream_primeira_boa; this module only says WHICH one to try first.
#ifndef NV_FONTEPREF_H
#define NV_FONTEPREF_H

#include "streams.h"

// Table ceiling. 200 titles x ~400 bytes = ~80 KB. Static, like salvos.c and for the same reason (this TV has already hit the 128 MiB WebAssembly limit). When full, the OLDEST preference goes out: whoever watches a title again rewrites its line and goes back to the end of the queue by themselves.
#define FONTEPREF_MAX 200

// Size of the language/audio signature. Eight 4-byte marks plus separators fit comfortably; anything beyond that is cut, and cutting both sides the same way keeps matching.
#define FONTEPREF_TRILHA 64

// Mirrors Stream.bingeGroup. Stored as it came in, cut the same way on both sides, like the track.
#define FONTEPREF_BINGE 128

// Size of the release-name key (fileKey in fontepref.c): the release name
// without the episode marker. What is kept is short (the name of the work,
// at most with the year); anything longer is cut, and cutting both sides the
// same way still matches, which is the discipline of the other two keys.
#define FONTEPREF_ARQUIVO 256

// THE RELEASE FINGERPRINT (fontepref_lancamento): what the release name says
// AFTER the episode marker, where the release itself is named:
// "grupo|resolucao|origem|codec|hdr" ("ntb|1080|webdl|avc|"). fileKey keeps
// only the part BEFORE the marker (the name of the show), which is the same
// for every release of that show; this is what tells two releases apart.
#define FONTEPREF_LANC 96

// THE TIER of a source (fontepref_nivel): SeaDex best/alternative, or the
// release tier an AIOStreams formatter writes ("Remux T1", "BD T2", "Web T1",
// "Tier 01"...), as one label: "seadex-best", "seadex-alt", "remux-t1",
// "uhd-bluray-t2", "web-scene". Read from the name and the description (file
// names never carry it), after folding styled Unicode (math bold, small caps,
// sub/superscript digits, fullwidth, enclosed letters) back to ASCII. A tier
// only counts right after a source word, so "Terminator 2" or "S01" never do;
// a bare "SeaDex" never counts either ("SeaDex Muxers" is a tier name).
#define FONTEPREF_NIVEL 32

// VALIDITY OF THE PREFERENCE: 180 days.
//
// The web app also expires its own, and the comparison matters because the two store DIFFERENT THINGS:
//
//   - there, `getValid(..., streamReuseLastLinkCacheHours * 3600e3)` with a default of 24 h (playerSettingsStore.js) protects a SAVED LINK. Debrid links are signed and expire in minutes; 24 h is already generous for that.
//   - here no link is saved at all. What is stored is IDENTITY (bingeGroup, provider, audio signature), and the url is always resolved again, from today's list, by stream_primeira_boa. The short link lifetime has nothing to do in this file.
//
// So what 180 days protects is something else: a provider that disappeared, an uninstalled addon, a debrid subscription that ended. After half a year the preference probably points to nothing, and insisting on it only delays verification: fontepref_escolher puts the remembered one at the FRONT of the queue, so a dead remembered source is the first to spend a timeout.
//
// (This paragraph used to say the damage was "detail.c NOT ASKING". It no longer is: the short tap always plays, regardless of preference. See above.)
//
// WHY NOT SHORTER: a weekly release season with 24 episodes takes ~168 days from the first to the last. A shorter expiry would run out IN THE MIDDLE of the series, which is exactly the case issue #56 exists to serve.
//
// WHY NOT LONGER: six months is already longer than this TV's addon list usually stays unchanged.
#define FONTEPREF_VALIDADE_S (180LL * 24LL * 3600LL)

typedef struct {
  char id[24];                      // IMDb of the TITLE, without ":season:episode"
  char provedor[96];
  char trilha[FONTEPREF_TRILHA];
  char bingeGroup[FONTEPREF_BINGE]; // o que o addon declarou; vazio e comum
  char rotulo[192];                 // desempate e log
  char arquivo[FONTEPREF_ARQUIVO];  // fileKey(): release name, no episode marker
  char lancamento[FONTEPREF_LANC];  // fontepref_lancamento(): the release itself
  char nivel[FONTEPREF_NIVEL];      // fontepref_nivel(): SeaDex / tier label
  int  altura;
  long long quandoS;                // time(NULL) da escolha
} FontePref;

// --- THE AUTOMATIC PICK'S MEMORY (2.0.4, #310; owner, 16/10/2026) -------------
//
// The source that the AUTOMATIC pick chose and that PLAYED (app.c, only after the video is ready and has run for 3 s; series only) becomes the title's preference when there is no manual choice in force: the SAME record as a manual choice (provider, track, bingeGroup, release...), matched the SAME way (matching: release, then bingeGroup, then provider + audio). It lives in another table and another file (fontepref-auto-p<N>.txt) because the manual choice RULES:
//   - with a saved, unexpired manual choice, nothing is stored here, and reading uses the manual one (fontepref_escolher);
//   - choosing manually deletes the automatic one for the title;
//   - fontepref_tem / fontepref_do_titulo / fontepref_escolher_manual are ONLY for the manual one: the sheet does not mark the automatic one as "Your previous choice", and "choose the source when playing" still opens the sheet.
// The resolution does not count (a "4K" from AI does not replace the source that already proved it plays); what cannot play here is refused, and at the same resolution a release with clearly stronger evidence still wins (stream_grupo_sem_perda).
// Nothing matched: -1 and the usual automatic. Another source that PLAYED replaces it (and it is the one actually available); the manual choice's lifetime applies (FONTEPREF_VALIDADE_S).
// 1 = saved/updated; 0 = nothing (no provider, manual choice in force, the same one again).
int fontepref_auto_guardar(const char *id, const Stream *s);
// Like fontepref_escolher, but ONLY the person's own choice: for the sources sheet and for "choose the source when playing", where the automatic one must not appear as a choice or play by itself.
int fontepref_escolher_manual(const char *id);

// THE PLAYBACK SETTINGS. app.c passes "Prefer the same source group" in `reusar` AND in `preferirGrupo` (the owner, 16/10: remembering the manual choice for the whole title is part of it), 0 in `validadeS`, and "Reuse the group between sessions" in `grupoEntreSessoes`. The factory values are the behavior from before: 1, FONTEPREF_VALIDADE_S, 1, 1.
//   reusar=0         fontepref_do_titulo/_tem/_escolher_manual do not see the manual choice (it stays saved, and still gets saved).
//   validadeS        expiry of the manual choice (venceu()); <= 0 = the factory one.
//   preferirGrupo=0  the bingeGroup decides nothing: neither layer 1 of the manual choice (provider + track remains) nor the automatic's memory.
//   grupoEntreSessoes=0  the manual choice and the automatic's memory only count for the title that THIS process saved or confirmed; the files keep being written.
// app.c calls this every frame; they are only assignments.
void fontepref_configurar(int reusar, long long validadeS, int preferirGrupo, int grupoEntreSessoes);

// The memory in force for this title: the manual choice, otherwise the source the automatic pick played (if the settings let it count). NULL = none. For app.c to wait for its addon before deciding (autoParcialPronto).
const FontePref *fontepref_memoria(const char *id);

// Reads the file of the current profile. Call at startup, after dados_iniciar. Without a data folder it is a silent no-op (dados.c already explained in the log why there is no folder) and the table starts empty.
void fontepref_iniciar(void);

// PROFILE SWITCH: releases the table and reads the new profile's file on the next query. Same shape as fil_definir_perfil, and for the same reason: on a shared living-room TV, the dubbed source the mother chose is not the one the child wants.
void fontepref_definir_perfil(int perfil);

// Deletes from the device. Call it from sync_esquecer_usuario, together with salvos_esquecer and recomenda_esquecer: what the person watches, and with which audio, is as personal as their list.
void fontepref_esquecer(void);

// "tt1234567:2:4" -> "tt1234567". The preference belongs to the TITLE, not the episode: the whole series has to keep the same audio (issue #56).
void fontepref_id_base(const char *id, char *dst, unsigned tam);

// Language/audio signature of the source: the marks found in rotulo, descricao and arquivo, as two- or three-letter codes, SORTED and joined by "+" ("BR+DUB+POR"). Empty when the source declares nothing. Two sources with no declaration at all match each other, which is correct: with no data to tell them apart, "same provider" is the best possible answer.
void fontepref_trilha(const Stream *s, char *dst, unsigned tam);

// THE RELEASE FINGERPRINT of a source: "grupo|resolucao|origem|codec|hdr",
// read from behaviorHints.filename (the descricao when there is no file name,
// without the group: a description is not a release name). Empty when nothing
// in it names the release. Starts with '|' when there is no release group:
// such a fingerprint still narrows the match, but counts less (see casar()).
//
// THE MATCHING ORDER, for the remembered pick (manual) and for the automatic
// memory alike, by points over the whole list (the highest wins; nothing
// scores = -1, and the automatic pick takes over as always):
//   5000  same bingeGroup (the addon's own "same source" label) — FIRST, as
//         in Nuvio (owner, 16/10): it beats everything below combined, and
//         for the automatic memory the release-evidence rule does not drop it;
//   1000  same addon AND same fingerprint with a release group: the release
//         you picked, in this episode;
//    400  same addon, same resolution AND same tier (SeaDex best/alt, Remux
//         T1...): the release is missing, an equally ranked one is here;
//    300  same addon AND same fingerprint without a group;
//    200  same addon AND same audio tags (provedor + trilha, strict);
//    100  same addon, today's tags contain the remembered ones.
// Points add up, so a source that is the same release AND the same bingeGroup
// beats one that is only either; nota() breaks ties. On Next, the bingeGroup
// of the source PLAYING NOW comes before all of this (fontepref_binge_tocando).
void fontepref_lancamento(const Stream *s, char *dst, unsigned tam);
void fontepref_nivel(const Stream *s, char *dst, unsigned tam);

// Stores the choice and WRITES it. `id` may come with an episode; it is cut here. Returns 1 when the table changed. A source without a provider does not go in.
int fontepref_guardar(const char *id, const Stream *s);

// This title's preference, or NULL. AN EXPIRED ONE COUNTS AS NONEXISTENT (see FONTEPREF_VALIDADE_S): it returns NULL and the line stays in the file, to be rewritten on the next choice or discarded as the oldest when the table fills. Expiring does not write: a read that writes to disk is how one finds out, months later, that the file was rewritten during a shutdown.
const FontePref *fontepref_do_titulo(const char *id);
int fontepref_tem(const char *id);

// Index, IN THE CURRENT STREAM LIST, of the source that matches this title's preference. -1 when there is no preference or when no source of today matches. And -1 means "follow the automatic", never "do not play".
int fontepref_escolher(const char *id);
// Bumps whenever the manual or automatic tables change (load, save, profile):
// callers that cache fontepref_escolher per stream list key on it too.
unsigned fontepref_revisao(void);
// The same memory for an own list of the next episode. The callback compares the quality in that list, without reading or installing the list during playback.
int fontepref_escolher_lista(const char *id, const Stream *fontes, int n,
                             int (*semPerda)(int indice, int forte, void *ctx), void *ctx);

// --- NEXT: THE SOURCE THAT IS PLAYING (owner, 16/10, like Nuvio) -----------
// In Next, the FIRST priority is a source with the EXACT bingeGroup of the source playing right now (even if it came from an automatic fallback). Only without it do the rules above apply (manual choice / automatic's memory). In RAM only.
// fontepref_tocando: called when an episode source actually started playing. _tocando_de: 1 if there is one, with a bingeGroup, for this title. _binge_tocando: index in the current list (stream_item) or -1. _escolher_lista_next: the same on an own list, and without a match it falls back to fontepref_escolher_lista. `forte` in semPerda = matched by bingeGroup: it only needs to be playable (the evidence rule does not apply).
void fontepref_tocando(const char *id, const Stream *s);
int  fontepref_tocando_de(const char *id, char *provedor, unsigned tamProv, char *binge, unsigned tamBinge);
int  fontepref_binge_tocando(const char *id);
int  fontepref_escolher_lista_next(const char *id, const Stream *fontes, int total,
                                   int (*semPerda)(int indice, int forte, void *ctx), void *ctx);

#endif
