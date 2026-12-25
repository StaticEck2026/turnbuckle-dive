#!/usr/bin/env python3
"""load_order.py: writes tools/psx/load_order.txt, the order the game loads its resources in, from an emulator's log.

    load_order.py LOG [LOG...] > tools/psx/load_order.txt

Build the PS1 program with -DTD_PSX_LOG_LOADS=ON, run the disc in an emulator, play through what should load fast
(the boot, the menus, a match), and give this the emulator's TTY log. The program prints "td: load r ID" for each
resource it reads whole and "td: load t ID" for each texture it reads into SPU RAM. This keeps each one's first
appearance, in order; several logs follow one another. tools/psx/make_assets.py then puts those resources first in the
disc's archive, in that order, so that loading reads on through the disc instead of seeking.

The output names resource ids only: it holds none of the game's data.
"""
import re
import sys

LOAD = re.compile(r"td: load ([rt]) ([0-9A-Fa-f]+)")


def main() -> int:
    if len(sys.argv) < 2:
        sys.exit(__doc__.split("\n\n")[1])
    seen, out = set(), []
    for path in sys.argv[1:]:
        with open(path, errors="replace") as log:
            for line in log:
                m = LOAD.search(line)
                if m and (m.group(1), int(m.group(2), 16)) not in seen:
                    seen.add((m.group(1), int(m.group(2), 16)))
                    out.append("%s %04X" % (m.group(1), int(m.group(2), 16)))
    print("# The order the game loads its resources in: r = read whole, t = a texture read into SPU RAM.")
    print("# Written by tools/psx/load_order.py from a boot's log; tools/psx/make_assets.py lays the archive out by it.")
    print("\n".join(out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
