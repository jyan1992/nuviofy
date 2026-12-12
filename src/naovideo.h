// SOURCE THAT IS NOT VIDEO (2.0.2). The 2.0.1 logs showed 29 people for whom the
// automatic choice picked an addon's WARNING line ("support the project!",
// "Donation needed", "Join the Discord", "Unavailable") whose URL returns an HTML or JSON
// page; the player failed (Android 2000/2004/3003/4003, webOS "Playing error", Samsung
// prepare 0xffffffff) after seconds lost.
// Two pure rules, with no network and no stream list (test: tests/naovideo.c):
//   naovideo_mime : the FINAL reply of the probe that already exists (rede_url_final_tipo)
//                   says it is not video;
//   naovideo_nome : the NAME looks like an addon warning line, with no video file data at all.
#ifndef NV_NAOVIDEO_H
#define NV_NAOVIDEO_H

// 1 = the reply is not video. `mime` in lowercase and without parameters (empty = the
// server did not say), `url` is the final one, `corpo` the body size when the 200 came
// in full (-1 = unknown).
int naovideo_mime(const char *mime, const char *url, long corpo);

// 1 = the name (label + description) is an informational line from the addon. It requires
// no resolution, no size and no video token at all in the text: a film called
// "Discord" has 1080p/x265/GB in its description, and a warning does not.
int naovideo_nome(const char *rotulo, const char *descricao, int altura, long tamanhoMB);

#endif
