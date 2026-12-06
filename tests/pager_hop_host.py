"""PAGER's hop schedule (src/app/pager.c listen_tick) against a 1 s tone A: for every onset, some poll on the tone's
frequency must come at least NEED_MS after both the tone started and the receiver was tuned there (REG_68 settles in
~200 ms, measured on the UV-K1). The constants are read from pager.c, so a change there is checked here. Ticks of 2 ms
and of 20 ms (the main loop's rest) are both tried. Run: python tests/pager_hop_host.py

Why 375 ms: with dwells near 500 ms a 1 s tone can be split 250 + 250 across two visits, and the counter restarts at
each one (worst ~200 ms). Under ~400 ms the tone nearly always spans a whole dwell; 375 gives ~300 ms worst case
(the sweep: python -c "import tests.pager_hop_host as h; print(min(h.best_age(t, 2, 375) for t in range(750)))")."""
import re
import sys
from pathlib import Path

SRC = (Path(__file__).resolve().parent.parent / "src/app/pager.c").read_text()


def const(name):
    return int(re.search(r"#define\s+%s\s+(\d+)u" % name, SRC).group(1))


DWELL, SETTLE, POLL = const("DWELL_MS"), const("SETTLE_MS"), const("HOP_POLL_MS")
TONE_MS = 1000              # Quik-Call II tone A
NEED_MS = 250               # the counter's ~200 ms settle on the UV-K1, plus margin


def best_age(onset, tick, dwell=DWELL):
    """listen_tick in S_LISTEN_A, side 0 = the tone's: the longest settled time any poll on side 0 saw"""
    now, side, tuned = 0, 0, 0
    nxt, hop = SETTLE, dwell
    best = -1
    while now < onset + TONE_MS + 2 * dwell:
        if now - nxt >= 0:                       # the poll, before the hop (as pager.c)
            nxt = now + POLL
            if side == 0 and onset <= now < onset + TONE_MS:
                best = max(best, now - max(onset, tuned))
        if now - hop >= 0:                       # tune(): the next poll SETTLE on, the hop DWELL on
            side ^= 1
            tuned, nxt, hop = now, now + SETTLE, now + dwell
        now += tick
    return best


def main():
    fails = 0
    for tick in (2, 20):
        worst = min((best_age(t, tick), t) for t in range(0, 2 * DWELL, 1))
        ok = worst[0] >= NEED_MS
        fails += not ok
        print("%s tick %2d ms: worst settled time %d ms (onset %d ms), need %d" %
              ("ok  " if ok else "FAIL", tick, worst[0], worst[1], NEED_MS))
    # the check must be able to fail: 550 ms dwells split the tone across two visits
    weak = min(best_age(t, 2, 550) for t in range(0, 1100))
    ctl = weak < NEED_MS
    fails += not ctl
    print("%s control: 550 ms dwells see %d ms, under %d" % ("ok  " if ctl else "FAIL", weak, NEED_MS))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
