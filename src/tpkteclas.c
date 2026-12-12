// Ver tpkteclas.h.
#include "tpkteclas.h"
#include "layout.h"
#include <stdio.h>
#include <string.h>

int tpkteclas_evento(const char *nome, int apertou, SDL_Event *e) {
  // Same translation as the .wgt (tools/tizen-shell.html), so that the two Samsung
  // packages behave the same. Names: developer.samsung.com/smarttv/develop/
  // tizen-net-tv/guides/user-interaction.html
  //  - every play/pause key becomes SDLK_PAUSE (player.c toggles and puts the focus
  //    on Play; the app has no "pause only"), including XF86PlayBack, which is the
  //    play/pause of the Smart Remote 2021+;
  //  - Stop goes back; rewind/fast-forward become the arrows (the player's seek);
  //  - blue becomes "s" (Saved), red/green open the log panel (F9).
  static const struct { const char *n; SDL_Keycode k; } T[] = {
    { "Up", SDLK_UP }, { "Down", SDLK_DOWN }, { "Left", SDLK_LEFT }, { "Right", SDLK_RIGHT },
    { "Return", SDLK_RETURN }, { "KP_Enter", SDLK_RETURN }, { "Select", SDLK_RETURN },
    { "XF86Back", SDLK_AC_BACK }, { "Escape", SDLK_AC_BACK }, { "BackSpace", SDLK_BACKSPACE },
    { "XF86PlayBack", SDLK_PAUSE }, { "XF86AudioPlay", SDLK_PAUSE }, { "XF86AudioPause", SDLK_PAUSE },
    { "XF86AudioPlayPause", SDLK_PAUSE }, { "XF86AudioStop", SDLK_AC_BACK },
    { "XF86AudioRewind", SDLK_LEFT }, { "XF86AudioForward", SDLK_RIGHT },
    { "XF86AudioNext", SDLK_RIGHT }, { "XF86AudioPrev", SDLK_LEFT },
    { "XF86NextChapter", SDLK_RIGHT }, { "XF86PreviousChapter", SDLK_LEFT },
    // CH+/CH-: F7/F8, as Android delivers them. main.c turns them into real CH+/- with a
    // channel on screen (zap) and into Saved / Spotlight otherwise. It was only CH+ -> "s",
    // and CH- did not exist: no zap on Samsung (owner, 05/10).
    { "XF86RaiseChannel", SDLK_F7 }, { "XF86LowerChannel", SDLK_F8 }, { "XF86Blue", SDLK_s },
    { "XF86Red", SDLK_F9 }, { "XF86Green", SDLK_F9 },
    // GUIDE (the button between CH+ and CH- on the remote): without a reservation the TV
    // opens its own guide and the app exits (owner, 05/10). It becomes the app's TV Guide
    // (F10, app.c). Names from the Samsung list; the one for the Q80A has not yet appeared in a log.
    { "XF86ChannelGuide", SDLK_F10 }, { "XF86ChannelList", SDLK_F10 },
    { "Minus", SDLK_MINUS },
    // SPOTLIGHT (spotlight.h): the Smart Remote's microphone ARRIVES as XF86BTVoice
    // (MEASURED on the D1, 1.6.0 Tizen 6+, "tpk sem mapa: XF86BTVoice" = "tpk without map").
    // F6 = open by voice; yellow = F5 = just open. XF86Search (the "Search" button controls)
    // is assumed from the name, not seen in the log.
    { "XF86BTVoice", SDLK_F6 }, { "XF86Search", SDLK_F6 }, { "XF86Yellow", SDLK_F5 },
    // INFO on the remote: source details in the sources sheet (#355). Assumed name, not seen in a log.
    { "XF86Info", SDLK_i },
  };
  SDL_Keycode k = SDLK_UNKNOWN;
  size_t i;
  if (!nome || !e) return 0;
  for (i = 0; i < sizeof T / sizeof T[0]; i++)
    if (!strcmp(nome, T[i].n)) { k = T[i].k; break; }
  if (k == SDLK_UNKNOWN && nome[0] >= '0' && nome[0] <= '9' && !nome[1]) k = (SDL_Keycode)nome[0];
  if (k == SDLK_UNKNOWN) {
    printf("[tecla] tpk sem mapa: %s\n", nome);
    fflush(stdout);
    return 0;
  }
  SDL_zero(*e);
  e->type = apertou ? SDL_KEYDOWN : SDL_KEYUP;
  e->key.state = apertou ? SDL_PRESSED : SDL_RELEASED;
  e->key.keysym.sym = k;
  e->key.keysym.scancode = SDL_GetScancodeFromKey(k);
  // The remote's BLUE is the app's BLUE, not the letter "s".
  if (!strcmp(nome, "XF86Blue")) e->key.keysym.scancode = (SDL_Scancode)NV_SCANCODE_BLUE;
  return 1;
}
