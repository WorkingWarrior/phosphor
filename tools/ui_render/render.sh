#!/usr/bin/env bash
# Host render of every native screen (ui/screens, ui/components) in every theme: LVGL built with the firmware's own
# configuration (build/config/sdkconfig.h, from `./build.sh` or `idf.py -C firmware -B build build`), one 640x172
# RGB565 frame per screen and state, one hash per frame on stdout. A refactor of the screens that must not change
# their pixels shows the same list before and after. With a directory argument every frame is also written there as
# PPM. Host only: it says nothing about the panel, timing or memory on the board.
#   tools/ui_render/render.sh > before.txt; <change>; tools/ui_render/render.sh > after.txt; diff before.txt after.txt
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SRC=$ROOT/firmware/src
LV=$ROOT/firmware/managed_components/lvgl__lvgl
CFG=$ROOT/build/config/sdkconfig.h
OUT=$ROOT/build/ui_render
[ -f "$CFG" ] || { echo "no $CFG: build the firmware once first" >&2; exit 2; }
[ -d "$LV" ] || { echo "no $LV: build the firmware once first (fetches LVGL)" >&2; exit 2; }
mkdir -p "$OUT/lvgl" "$OUT/ui" "$OUT/inc"
# LVGL's Kconfig header and the two UI files that read CONFIG_ values take the firmware's sdkconfig.h.
cp "$CFG" "$OUT/inc/host_sdkconfig.h"
cp "$CFG" "$OUT/inc/sdkconfig.h"
DEFS=(-DLV_CONF_SKIP "-DLV_CONF_KCONFIG_EXTERNAL_INCLUDE=<host_sdkconfig.h>" -I"$OUT/inc" -I"$LV" -I"$LV/src" -I"$LV/..")
JOBS=$(nproc 2>/dev/null || echo 4)
# LVGL: built once per sdkconfig (its hash names the archive).
TAG=$(sha1sum "$CFG" | cut -c1-12)
LIB=$OUT/lvgl/liblvgl-$TAG.a
if [ ! -f "$LIB" ]; then
  rm -f "$OUT"/lvgl/*.o
  find "$LV/src" -name '*.c' -not -path '*/drivers/*' -not -path '*/osal/*' |
    xargs -P"$JOBS" -I{} sh -c 'gcc -c -O1 -w "$@" "{}" -o "'"$OUT"'/lvgl/$(echo "{}" | sha1sum | cut -c1-16).o"' _ "${DEFS[@]}"
  for f in lv_os lv_os_none; do gcc -c -O1 -w "${DEFS[@]}" "$LV/src/osal/$f.c" -o "$OUT/lvgl/osal_$f.o"; done
  ar rcs "$LIB" "$OUT"/lvgl/*.o
fi
# The UI under test: always rebuilt.
rm -f "$OUT"/ui/*.o
for f in "$SRC"/ui/screens/*.cpp "$SRC"/ui/components/*.cpp "$SRC"/ui/theme/*.cpp "$SRC"/ui/theme/themes/*.cpp \
         "$SRC"/ui/fx/*.cpp "$SRC"/model/ui_model.cpp; do
  echo "$f"
done | xargs -P"$JOBS" -I{} sh -c 'g++ -c -O1 -std=gnu++17 -Wall -Wno-unused "$@" -I"'"$SRC"'" "{}" -o "'"$OUT"'/ui/$(basename "$(dirname "{}")")_$(basename "{}" .cpp).o"' _ "${DEFS[@]}"
gcc -c -O1 "$ROOT/tools/ui_render/lv_mem_host.c" -o "$OUT/lv_mem_host.o"
g++ -O1 -std=gnu++17 "${DEFS[@]}" -I"$SRC" "$ROOT/tools/ui_render/render.cpp" "$OUT"/ui/*.o "$OUT/lv_mem_host.o" "$LIB" \
    -lm -o "$OUT/render"
"$OUT/render" "$@"
