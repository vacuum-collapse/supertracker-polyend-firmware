#!/usr/bin/env python3
"""Fails if an object in internal RAM straddles the SRAM_L/SRAM_U boundary (0x20000000) of the MK66.

The K66 has two SRAM blocks, SRAM_L (0x1FFF0000-0x1FFFFFFF) and SRAM_U (0x20000000-0x2002FFFF). A single access
that crosses 0x20000000 (an unaligned word access, an LDM/STM burst in memcpy/memset) faults, so no object may
span it. `make controller` runs this after the link (platforms/mk66/makefile):

    check_ram_boundary.py [--nm <arm-none-eabi-nm>] [--map <file.map>] [--report-only] <file.axf>

Checks every sized symbol from `nm -S` (local ones too: a namespace static like stc::model is local) and, with
--map, every input section of the GNU ld map file (catches objects without a sized symbol). Exit status 1 on a
violation unless --report-only.
"""
import argparse
import re
import subprocess
import sys

RAM_START = 0x1FFF0000
RAM_END = 0x20030000
BOUNDARY = 0x20000000


def straddles(addr, size):
    return addr < BOUNDARY < addr + size


def in_ram(addr):
    return RAM_START <= addr < RAM_END


def nm_symbols(nm, axf):
    out = subprocess.run([nm, '-S', '-C', axf], check=True, capture_output=True, text=True).stdout
    syms = []
    for line in out.splitlines():
        parts = line.split(None, 3)
        if len(parts) != 4:
            continue  # no size
        try:
            addr, size = int(parts[0], 16), int(parts[1], 16)
        except ValueError:
            continue
        if in_ram(addr):
            syms.append((addr, size, parts[2], parts[3]))
    return syms


_HEX2 = re.compile(r'^\s+0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)\s+(.*)$')
_NAMED = re.compile(r'^ (\S+)\s+0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)\s+(.*)$')


def map_input_sections(path):
    """(addr, size, section, file) of every input section in RAM, from the 'Linker script and memory map' part."""
    sections = []
    started = False
    pending = None  # an input section name on its own line (long names), address and size on the next
    with open(path, errors='replace') as f:
        for line in f:
            line = line.rstrip('\n')
            if not started:
                started = line.startswith('Linker script and memory map')
                continue
            if not line.startswith(' '):  # output section header, LOAD, OUTPUT, ...
                pending = None
                continue
            m = _NAMED.match(line)
            if m:
                name, addr, size, rest = m.group(1), int(m.group(2), 16), int(m.group(3), 16), m.group(4)
            elif pending is not None and _HEX2.match(line):
                m = _HEX2.match(line)
                name, addr, size, rest = pending, int(m.group(1), 16), int(m.group(2), 16), m.group(3)
            else:
                stripped = line.strip()
                pending = stripped if line.startswith(' ') and not line.startswith('  ') and ' ' not in stripped \
                    else None
                continue
            pending = None
            if name == '*fill*' or size == 0 or not in_ram(addr):
                continue
            sections.append((addr, size, name, rest.strip()))
    return sections


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('axf')
    ap.add_argument('--nm', default='arm-none-eabi-nm')
    ap.add_argument('--map')
    ap.add_argument('--report-only', action='store_true', help='print what is found, exit 0')
    args = ap.parse_args()

    bad = []
    syms = nm_symbols(args.nm, args.axf)
    for addr, size, kind, name in syms:
        if straddles(addr, size):
            bad.append('symbol  %08x-%08x %7d %s %s' % (addr, addr + size, size, kind, name))
    nsec = 0
    if args.map:
        secs = map_input_sections(args.map)
        nsec = len(secs)
        for addr, size, name, origin in secs:
            if straddles(addr, size):
                bad.append('section %08x-%08x %7d %s (%s)' % (addr, addr + size, size, name, origin))

    below = [s for s in syms if s[0] < BOUNDARY and s[1] > 0]
    above = [s for s in syms if s[0] >= BOUNDARY and s[1] > 0]
    tag = 'check_ram_boundary: %s:' % args.axf
    if below:
        last = max(below, key=lambda s: s[0] + s[1])
        print('%s object starting below 0x20000000 that ends highest: ends at %08x (%s)' % (tag, last[0] + last[1], last[3]))
    if above:
        first = min(above, key=lambda s: s[0])
        print('%s lowest object at/above 0x20000000 starts at %08x (%s)' % (tag, first[0], first[3]))
    if bad:
        print('%s %d object(s) straddle the SRAM_L/SRAM_U boundary 0x20000000:' % (tag, len(bad)),
              file=sys.stderr if not args.report_only else sys.stdout)
        for b in bad:
            print('  ' + b, file=sys.stderr if not args.report_only else sys.stdout)
        return 0 if args.report_only else 1
    print('%s OK, nothing straddles 0x20000000 (%d RAM symbols%s checked)'
          % (tag, len(syms), (', %d map input sections' % nsec) if args.map else ''))
    return 0


if __name__ == '__main__':
    sys.exit(main())
