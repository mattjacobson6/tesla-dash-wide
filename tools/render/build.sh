#!/bin/sh
# Builds and runs the host renderer. Needs a C/C++ compiler: set ZIG to a zig executable (uses `zig cc` / `zig c++`).
# VARIANT=us (default) or eu picks the unit/sign options, like the release builds. Output: tools/render/out/<variant>/*.png  (needs .pio/libdeps/hud/lvgl, created by `pio run -e hud-us`).
# All paths are relative to the repo root so folders with spaces in their names are fine.
set -e
cd "$(dirname "$0")/../.."
export ZIG="${ZIG:-zig}"
export LVGL="${LVGL:-.pio/libdeps/hud-us/lvgl}"
OBJ=tools/render/obj
VARIANT="${VARIANT:-us}"
FLAGS=""
[ "$VARIANT" = eu ] && FLAGS="-DHUD_KMH=1 -DHUD_KM=1 -DHUD_EURO_SIGN=1"
mkdir -p "$OBJ" "tools/render/out/$VARIANT"
if [ ! -f "$OBJ/.c_done" ]; then   # LVGL + font sources are plain C; compile once, 8 at a time
  (find "$LVGL/src" -name '*.c'; ls src/fonts/*.c) | xargs -P 8 -I{} sh -c '
    o="tools/render/obj/$(echo "{}" | tr "/." "__").o"
    "$ZIG" cc -O1 -w -c -Itools/render -Iinclude -Isrc -I"$LVGL" -DLV_CONF_INCLUDE_SIMPLE "{}" -o "$o"'
  touch "$OBJ/.c_done"
fi
"$ZIG" c++ -O1 -std=gnu++17 -w -include tools/render/shim.h -Itools/render -Iinclude -Isrc -I"$LVGL" -DLV_CONF_INCLUDE_SIMPLE $FLAGS \
  tools/render/render.cpp src/core/options.cpp src/ui/hud.cpp src/ui/screens.cpp src/sources/demo.cpp "$OBJ"/*.o -o "tools/render/render-$VARIANT.exe"
rm -f "tools/render/out/$VARIANT"/*.png
(cd tools/render && "./render-$VARIANT.exe" "out/$VARIANT")
python tools/render/png_pack.py "tools/render/out/$VARIANT" 2>/dev/null || python3 tools/render/png_pack.py "tools/render/out/$VARIANT" || true
