#!/bin/sh
# Use SDL from the local macOS build.
set -eu
cd "$(dirname "$0")/../.."
build=work/local/build
frameworks="$PWD/build-local/toolchain/Frameworks"
cc -Isrc/host -I"$build/gen" -I"$build/src/pcrecomp/runtime/win32hle" \
   -I"$build/src/pcrecomp/runtime/recomp32" -I"$build/host/sdl-include" \
   -F"$frameworks" -Wl,-rpath,"$frameworks" -framework SDL2 \
   tools/test/pad.c src/host/pad.c src/host/bindings.c -o work/test_pad
unset STL_VPAD
work/test_pad flight
work/test_pad
