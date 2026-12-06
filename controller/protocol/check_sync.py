#!/usr/bin/env python3
"""Check that controller/protocol/protocol.json and golden-frames.json are identical to the master copies.

The masters live in the SuperTracker repository (docs/polyend/protocol.json and golden-frames.json next to it).
The path of the master protocol.json is given as the first argument or with STC_PROTOCOL_MASTER:

    STC_PROTOCOL_MASTER=<supertracker>/docs/polyend/protocol.json python3 controller/protocol/check_sync.py
    python3 controller/protocol/check_sync.py <supertracker>/docs/polyend/protocol.json --update

Without --update the exit code is 1 if a copy differs; with it the masters are copied over the local copies.

When no master is given or it is not present (a machine with only this repository), the check prints
"skipped" and exits 0, so it does not break the build.
"""
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FILES = ("protocol.json", "golden-frames.json")


def main(argv):
    update = "--update" in argv
    args = [a for a in argv if not a.startswith("--")]
    master = args[0] if args else os.environ.get("STC_PROTOCOL_MASTER", "")
    if not master:
        print("protocol check: no master given (STC_PROTOCOL_MASTER not set), skipped")
        return 0
    if not os.path.exists(master):
        print("protocol check: master not found at %s (skipped)" % master)
        return 0
    rc = 0
    for name in FILES:
        src = os.path.join(os.path.dirname(os.path.abspath(master)), name) if name != "protocol.json" else master
        local = os.path.join(HERE, name)
        if not os.path.exists(src):
            print("protocol check: no master for %s (skipped)" % name)
            continue
        with open(src, "rb") as f:
            m = f.read()
        mine = open(local, "rb").read() if os.path.exists(local) else b""
        if m == mine:
            print("protocol check: controller/protocol/%s is identical to the master" % name)
        elif update:
            shutil.copyfile(src, local)
            print("protocol check: copied the master to controller/protocol/%s" % name)
        else:
            print("protocol check: controller/protocol/%s DIFFERS from the master" % name)
            rc = 1
    if rc:
        print("  run check_sync.py with --update, then: python3 controller/tools/gen_protocol.py")
    elif update:
        print("  now run: python3 controller/tools/gen_protocol.py")
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
