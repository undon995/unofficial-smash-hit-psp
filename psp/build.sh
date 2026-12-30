#!/bin/bash
# Run inside Ubuntu (WSL). "build.sh test" makes the self-playing test build instead.
export PSPDEV=${PSPDEV:-$HOME/pspdev}; export PATH=$PSPDEV/bin:$PATH
here="$(cd "$(dirname "$0")" && pwd)"; b=$HOME/.cache/smashhit-psp-${1:-release}; mkdir -p "$b"; cp "$here"/*.c "$here"/*.h "$here"/Makefile "$b"/; cd "$b"
[ "$1" = test ] && export EXTRA=-DAUTOTEST
rm -f EBOOT.PBP; make -j6 2>&1 | grep -E 'error|warning: (impl|unused var|incompat)|undefined|Error' ; [ -f EBOOT.PBP ] || exit 1
[ "$1" = test ] && cp EBOOT.PBP "$here/EBOOT-test.PBP" || cp EBOOT.PBP "$here/EBOOT.PBP"; ls -la EBOOT.PBP
