#!/bin/bash
# Build the WebAssembly release into web/dist. Needs an active emsdk in PATH
# (source emsdk_env.sh first); everything else it fetches or builds itself.
#
#   tools/web-build.sh            # build into web/dist
#   RAYLIB_SRC=/path tools/web-build.sh   # reuse a raylib checkout you already have
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$PWD"
OUT="$ROOT/web/dist"

# Pinned so a release's bytes are reproducible, and so the bundled zlib notice
# in LICENSES/ describes the raylib that is actually linked into the .wasm.
# Bump this and LICENSES/raylib-*.txt together — the notice ships in the build.
RAYLIB_TAG=5.5
RAYLIB_SRC="${RAYLIB_SRC:-$ROOT/.raylib-web/src}"

command -v em++ >/dev/null || {
    echo "emcc not found. Install emsdk and 'source emsdk_env.sh' first." >&2; exit 1; }

# raylib for the browser, built as WebGL 2 rather than the Makefile's default
# WebGL 1. The world shader uses dFdx and texelFetch, which GLSL ES 2.0 lacks.
# A failed compile does not crash: raylib falls back to its default shader and
# draws a black frame (docs/notes/rendering.md).
if [ ! -f "$RAYLIB_SRC/libraylib.a" ]; then
    echo "building raylib $RAYLIB_TAG for web..."
    rm -rf "$ROOT/.raylib-web"
    git clone --depth 1 --branch "$RAYLIB_TAG" https://github.com/raysan5/raylib.git "$ROOT/.raylib-web" >/dev/null 2>&1
    make -C "$ROOT/.raylib-web/src" PLATFORM=PLATFORM_WEB GRAPHICS=GRAPHICS_API_OPENGL_ES3 -j"$(nproc)" >/dev/null
    RAYLIB_SRC="$ROOT/.raylib-web/src"
fi

python3 tools/embed-materials.py

mkdir -p "$OUT"
rm -f "$OUT/index.html" "$OUT/index.js" "$OUT/index.wasm"

# The Web build is web/src plus shared/, the engine-independent layers
# (docs/migration.md).
shopt -s nullglob
SRCS=(web/src/*.cpp shared/core/*.cpp shared/sim/*.cpp shared/port/*.cpp)
shopt -u nullglob

# -ffp-contract=off: em++ is clang; core's results must not depend on fused
# multiply-adds (shared/core/fp_strict.h).
em++ -std=c++17 -O2 -DPLATFORM_WEB \
    -Wall -Wno-missing-field-initializers -ffp-contract=off \
    -Ishared -I"$RAYLIB_SRC" \
    "${SRCS[@]}" "$RAYLIB_SRC/libraylib.a" \
    -o "$OUT/index.html" \
    --shell-file web/shell.html \
    -sUSE_GLFW=3 \
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 \
    -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=268435456 \
    -sSTACK_SIZE=4194304 \
    -sFORCE_FILESYSTEM=1 -lidbfs.js \
    `# HEAPF32: miniaudio's ScriptProcessor callback reaches for Module.HEAPF32.buffer,` \
    `# and emscripten stopped hanging the heap views off Module by default. Without` \
    `# it every audio callback throws "Cannot read properties of undefined", ~40 times` \
    `# a second, and the game renders perfectly in total silence.` \
    -sEXPORTED_RUNTIME_METHODS=FS,ENV,addRunDependency,removeRunDependency,callMain,HEAPF32 \
    -sASSERTIONS=0

cp -f web/icon.png "$OUT/"   # the tab and Home Screen icon, drawn in web/icon.svg
cp -f LICENSE CREDITS.md "$OUT/" 2>/dev/null || true
mkdir -p "$OUT/LICENSES" && cp -f LICENSES/*.txt "$OUT/LICENSES/" 2>/dev/null || true

# Stamp the build id for web/shell.html's cache busting: the page loads
# index.js?v=ID, the runtime asks for index.wasm?v=ID, and version.txt lets
# an old page cached by Pages notice that a newer build is live.
BUILD_ID=$(cat "$OUT/index.js" "$OUT/index.wasm" | sha256sum | cut -c1-12)
# emscripten minifies the shell, so the tag may be src=index.js or src="index.js"
python3 - "$OUT/index.html" "$BUILD_ID" "$(wc -c < "$OUT/index.wasm")" <<'PYTHON'
import re, sys
from pathlib import Path
path = Path(sys.argv[1])
html = path.read_text().replace('__BUILD_ID__', sys.argv[2])
assert '__WASM_BYTES__' in html, 'web-build: no place for the wasm size, so no loading progress'
html = html.replace('__WASM_BYTES__', sys.argv[3].strip())
html = re.sub(r'src=("?)index\.js\1(?=[ >])',
              lambda _: 'src="index.js?v=' + sys.argv[2] + '"', html)
path.write_text(html)
PYTHON
grep -q "index.js?v=$BUILD_ID" "$OUT/index.html" || {
    echo "web-build: could not version the index.js script tag" >&2; exit 1; }
echo "$BUILD_ID" > "$OUT/version.txt"

# GitHub Pages serves this directory as-is; .nojekyll stops Pages' Jekyll pass
# from dropping files it considers special. Nothing here starts with an
# underscore today, but a future emscripten output could.
touch "$OUT/.nojekyll"

echo "built $OUT/index.{html,js,wasm}"
ls -la "$OUT"
