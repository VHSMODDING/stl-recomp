#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
build=work/local/build
cc -Isrc/host -I"$build/gen" -I"$build/src/pcrecomp/runtime/win32hle" \
   -I"$build/src/pcrecomp/runtime/recomp32" tools/test/graphics.c src/host/graphics.c -o work/test_graphics
work/test_graphics
