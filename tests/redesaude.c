// HYSTERESIS OF THE NETWORK HEALTH (redesaude.h): "no internet" only after 3 consecutive
// transport failures, from 2 hosts, within 3 s; "back" on the first success; 10 s of grace
// before declaring "no" again. No real network: the pure core with a fake clock, and the
// door of rede.c (rede_saude_nota) with the CURLcodes and the URLs that count or not.
#include "redesaude.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  RedeSaude s;
  unsigned t = 1000;
  memset(&s, 0, sizeof s);

  // 1. A host that only times out (slow addon) NEVER declares no internet.
  assert(!rede_saude_passo(&s, 0, 11, t));
  assert(!rede_saude_passo(&s, 0, 11, t += 2000));
  assert(!rede_saude_passo(&s, 0, 11, t += 2000));
  assert(!rede_saude_passo(&s, 0, 11, t += 2000));
  assert(!s.offline);

  // 2. A success in between resets the sequence.
  assert(!rede_saude_passo(&s, 1, 22, t += 10));
  assert(!rede_saude_passo(&s, 0, 11, t += 10));
  assert(!rede_saude_passo(&s, 0, 22, t += 10));
  assert(!rede_saude_passo(&s, 1, 33, t += 10));
  assert(!rede_saude_passo(&s, 0, 11, t += 10));
  assert(!s.offline);

  // 3. Three failures, two hosts, but all within 3 s: not yet (a burst of requests that
  //    falls together during a Wi-Fi switch does not blink).
  memset(&s, 0, sizeof s);
  t = 50000;
  assert(!rede_saude_passo(&s, 0, 11, t));
  assert(!rede_saude_passo(&s, 0, 22, t += 500));
  assert(!rede_saude_passo(&s, 0, 11, t += 500));
  assert(!s.offline);
  //    ...e passada a janela, a proxima falha declara.
  assert(rede_saude_passo(&s, 0, 33, t += 2500));
  assert(s.offline && s.seq == 1);
  //    More failures with it already out change nothing.
  assert(!rede_saude_passo(&s, 0, 44, t += 1000));
  assert(s.seq == 1);

  // 4. O primeiro sucesso e "de volta".
  assert(rede_saude_passo(&s, 1, 11, t += 5000));
  assert(!s.offline && s.seq == 2);

  // 5. GRACE: fell again right after coming back: within 10 s, nothing; after it, the
  //    sequence that continued declares.
  assert(!rede_saude_passo(&s, 0, 11, t += 100));
  assert(!rede_saude_passo(&s, 0, 22, t += 2000));
  assert(!rede_saude_passo(&s, 0, 11, t += 2000));
  assert(!rede_saude_passo(&s, 0, 22, t += 2000));
  assert(!s.offline);
  assert(rede_saude_passo(&s, 0, 33, t += 5000));
  assert(s.offline && s.seq == 3);

  // 6. Host 0 (local address, ignored) changes nothing.
  assert(!rede_saude_passo(&s, 1, 0, t += 10));
  assert(s.offline);

  // 8. Casa (2026-12-18), GitHub #13: a weak Wi-Fi only TIMES OUT. Timeouts on two hosts over 3 s are no longer
  //    "no internet"; it takes 6 of them over 15 s, with no success in between.
  memset(&s, 0, sizeof s);
  t = 200000;
  assert(!rede_saude_passo_lento(&s, 11, t));
  assert(!rede_saude_passo_lento(&s, 22, t += 2000));
  assert(!rede_saude_passo_lento(&s, 11, t += 2000));
  assert(!rede_saude_passo_lento(&s, 22, t += 2000));
  assert(!rede_saude_passo_lento(&s, 11, t += 2000));
  assert(!s.offline);                                  // 5 timeouts over 8 s: still online
  assert(!rede_saude_passo_lento(&s, 22, t += 2000));  // 6 over 10 s: the window is not over yet
  assert(!s.offline);
  assert(rede_saude_passo_lento(&s, 11, t += 5000));   // 7 over 15 s
  assert(s.offline);
  //    A success in between still resets everything.
  memset(&s, 0, sizeof s);
  t = 300000;
  for (int k = 0; k < 5; k++) assert(!rede_saude_passo_lento(&s, 11 + 11 * (k & 1), t += 3000));
  assert(!rede_saude_passo(&s, 1, 33, t += 10));
  for (int k = 0; k < 5; k++) assert(!rede_saude_passo_lento(&s, 11 + 11 * (k & 1), t += 3000));
  assert(!s.offline);
  //    One HARD failure in the sequence brings back the quick rule (3 failures over 3 s).
  memset(&s, 0, sizeof s);
  t = 400000;
  assert(!rede_saude_passo_lento(&s, 11, t));
  assert(!rede_saude_passo(&s, 0, 22, t += 1500));
  assert(rede_saude_passo_lento(&s, 11, t += 1500));
  assert(s.offline);
  //    A success clears the hard failure too: the next sequence of timeouts is slow again.
  assert(rede_saude_passo(&s, 1, 33, t += 5000));      // back
  t += 20000;                                          // past the grace period
  assert(!rede_saude_passo_lento(&s, 11, t));
  assert(!rede_saude_passo_lento(&s, 22, t += 1500));
  assert(!rede_saude_passo_lento(&s, 11, t += 1500));
  assert(!s.offline && s.duras == 0);
  //    The DNS timeout after start-up counts as a timeout, not as a hard failure.
  memset(&s, 0, sizeof s);
  t = 500000;
  assert(!rede_saude_passo(&s, 1, 33, t));
  assert(!rede_saude_passo_dns(&s, 11, t += 2000));
  assert(!rede_saude_passo_dns(&s, 22, t += 2000));
  assert(!rede_saude_passo_dns(&s, 11, t += 2000));
  assert(!s.offline && s.duras == 0);

  // 7. THE DOOR OF rede.c: a transport CURLcode counts, cancellation and the ceiling do not,
  //    a local address does not. Starts online.
  assert(!rede_saude_offline());
  rede_saude_nota(42, "https://a.com/x");   // cancelado: nada
  rede_saude_nota(23, "https://a.com/x");   // teto: nada
  rede_saude_nota(7, "http://127.0.0.1:8080/x");
  rede_saude_nota(7, "http://192.168.1.20:11470/x");
  rede_saude_nota(6, "http://localhost/x");
  assert(!rede_saude_offline() && rede_saude_seq() == 0);
  //    Casa (2026-12-18): three timeouts from two hosts (CURLcode 28) are not enough any more.
  rede_saude_nota(28, "https://a.com/x");
  rede_saude_nota(28, "https://b.com/x");
  rede_saude_nota(28, "https://a.com/y");
  assert(!rede_saude_offline() && rede_saude_seq() == 0);
  puts("PASS: saude da rede (histerese, carencia, codigos, hosts locais).");
  return 0;
}
