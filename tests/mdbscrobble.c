// Casa (2026-12-14): body of the MDBList scrobble calls (mdbscrobble.c), pure part only.
#include "../src/mdbscrobble.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  char b[200];
  assert(mdb_scrobble_corpo(b, sizeof b, "tt0111161", 42.5));
  assert(!strcmp(b, "{\"movie\":{\"ids\":{\"imdb\":\"tt0111161\"}},\"progress\":42.50}"));
  assert(mdb_scrobble_corpo(b, sizeof b, "tt17491088:1:6", 81));
  assert(!strcmp(b, "{\"show\":{\"ids\":{\"imdb\":\"tt17491088\"},\"season\":1,\"episode\":6},\"progress\":81.00}"));
  assert(mdb_scrobble_corpo(b, sizeof b, "tt1:0:3", 150));   // specials are season 0; progress is clamped
  assert(strstr(b, "\"season\":0,\"episode\":3") && strstr(b, "\"progress\":100.00"));
  assert(!mdb_scrobble_corpo(b, sizeof b, "tmdb:123", 10));
  assert(!mdb_scrobble_corpo(b, sizeof b, "tt123:1", 10));
  assert(!mdb_scrobble_corpo(b, sizeof b, "tt123:1:0", 10));
  assert(!mdb_scrobble_corpo(b, sizeof b, "tt\"x", 10));
  assert(!mdb_scrobble_corpo(b, sizeof b, NULL, 10));
  puts("mdbscrobble: ok");
  return 0;
}
