// PARENTAL GUIDE ON THE LEFT, AS IN NUVIOTV ARC AND NETFLIX (owner, 01/12:
// "the warnings like nudity, drugs... should appear on the left like Netflix,
// the whole thing that exists on Arc"). It used to hang off the clock island (04/10).
//
// Top-left corner: a bar in the accent colour grows from top to bottom, the
// "Categoria · Gravidade" lines come in one by one, stay for 5 s and leave in
// reverse order, then the bar and the veil. Timings from
// StaggeredOverlayTimeline.kt. It yields to the controls: it disappears when the OSD is on screen.
#ifndef NV_PLRGUIA_H
#define NV_PLRGUIA_H

// Called every frame while the guide window is open. `tg` = seconds since it
// opened (staggers the entry of the lines); `osd` = OSD alpha (the top veil
// only comes in without it); `classificacao` = the title's age rating ("12")
// or "". Reads the lines from parental.h.
void plrguia_pedir(float tg, float osd, const char *classificacao);
// Full duration of the sequence (entry, wait, exit) in seconds; 0 without lines.
float plrguia_total(void);

#endif
