#!/bin/sh
# Builds and runs everything: generator check, protocol copy check, native tests, sanitizer tests,
# cross-compile of every library file for the MK66, and the target object sizes.
set -e
cd "$(dirname "$0")"
exec make all "$@"
