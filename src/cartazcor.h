// Casa (2026-12-18): THE POSTER'S OWN COLOUR WHILE ITS ART LOADS (owner, 18/12: "like Debrid Stream, never the
// grey"). Every art that has been decoded once leaves a muted version of its average colour here, keyed by a
// hash of its url and kept across starts in cartazcor.txt, so the next time the card waits for the file it
// waits in its own tone instead of the generic grey skeleton. A url never seen keeps the skeleton.
//
// Main thread only, except the save, which runs on a detached thread with a snapshot of the table.
#ifndef NV_CARTAZCOR_H
#define NV_CARTAZCOR_H

// 1 and the placeholder colour (sRGB 0..1, already darkened for a card) when the url is known.
int  cartazcor_obter(const char *url, float rgb[3]);
// Called with the art on screen: on the first sight of a url it reads the averages the decode thread already
// computed (tex_cores) and keeps the colour. Cheap after that (one hash lookup).
void cartazcor_ver(const char *url);
// Once per home frame. Saves when there is something new, at most once every two minutes, off the draw thread. `parado` = the home
// is still: never while the person scrolls.
void cartazcor_passo(int parado);

#endif
