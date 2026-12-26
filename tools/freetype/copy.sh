#!/bin/sh
# copy.sh <freetype-2.15.0 folder>: copies the part of FreeType the scene player in C is built from into
# third_party/freetype, unchanged: the files of build.bat's list and all they include (gcc finds them).
set -e
cd "$(dirname "$0")/../.."
from=${1:-build/tools/freetype-2.15.0} to=third_party/freetype
for f in base/ftsystem base/ftinit base/ftdebug base/ftbase base/ftmm base/ftbitmap autofit/autofit truetype/truetype cff/cff \
         psaux/psaux psnames/psnames pshinter/pshinter sfnt/sfnt smooth/smooth; do
  gcc -MM -DFT2_BUILD_LIBRARY '-DFT_CONFIG_OPTIONS_H=<ftoption_lw.h>' '-DFT_CONFIG_MODULES_H=<ftmodule_lw.h>' \
    '-DFT_CONFIG_STANDARD_LIBRARY_H=<ftstdlib_lw.h>' -Itools/freetype -I"$from/include" "$from/src/$f.c"
done | tr -d '\\' | tr ' ' '\n' | grep "^$from/" | sort -u | while read -r f; do
  mkdir -p "$to/$(dirname "${f#"$from"/}")"
  cp "$f" "$to/${f#"$from"/}"
done
