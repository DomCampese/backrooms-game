#!/bin/bash
# Compile the layers with no raylib in them alone:
# C++17, no exceptions, no RTTI, and nothing on the include path but shared/.
# Fails if a file does not compile that way, or if it includes anything outside
# its allowed layers (docs/migration.md): core may include core; sim may include
# core and sim; port may include core, sim and port. A raylib, GL or platform header anywhere in the chain fails too,
# even where one happens to be installed system-wide. Also fails if core or the
# sim calls a transcendental libm function, whose last bit differs between libms
# (core/portable_math.h).
#
#   tools/core-check.sh
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
CXX=${CXX:-c++}
# -ffp-contract=off as every real build of core (shared/core/fp_strict.h).
FLAGS=(-std=c++17 -fno-exceptions -fno-rtti -ffp-contract=off -Wall -Wno-missing-field-initializers -fsyntax-only -Ishared)
FORBIDDEN='(^|/)(raylib|rlgl|raymath|rcamera|glfw3?|gl|glad|miniaudio)\.h$|/GL/|/GLES[0-9]*/'
fail=0

# check LAYER DIR ALLOWED_DIR...
check() {
    local layer=$1 dir=$2; shift 2
    local allowed=("$@") f inc ok a
    [ -d "$dir" ] || { echo "skip $layer: no $dir"; return; }
    shopt -s nullglob
    local files=("$dir"/*.h "$dir"/*.cpp)
    shopt -u nullglob
    for f in "${files[@]}"; do
        local lang=c++; [[ $f == *.h ]] && lang=c++-header
        local out
        if ! out=$("$CXX" "${FLAGS[@]}" -x "$lang" -H "$f" 2>&1); then
            echo "FAIL $f: does not compile alone"
            printf '%s\n' "$out" | grep -v '^\.' | head -20
            fail=1; continue
        fi
        # -H lists every header opened, one per line, prefixed by dots
        local bad=0
        while read -r inc; do
            inc=$(realpath -m "$inc")
            if [[ $inc =~ $FORBIDDEN ]]; then
                echo "FAIL $f: reaches $inc"; bad=1; continue
            fi
            [[ $inc == "$ROOT"/* ]] || continue          # the standard library
            ok=0
            for a in "${allowed[@]}"; do [[ $inc == "$ROOT/$a"/* ]] && ok=1; done
            [ $ok = 1 ] || { echo "FAIL $f: includes ${inc#"$ROOT"/}, outside ${allowed[*]}"; bad=1; }
        done < <(printf '%s\n' "$out" | sed -n 's/^\.\+ //p')
        if [ $bad = 1 ]; then fail=1; else echo "ok   $f"; fi
    done
}

check core shared/core shared/core
check sim shared/sim shared/core shared/sim
check port shared/port shared/core shared/sim shared/port

# A replay on another platform's libm diverges at the first call whose result
# rounds differently. sqrt, floor, fabs and fmod are exact everywhere.
LIBM='^_?(a?sinh?|a?cosh?|a?tanh?|atan2|sincos|exp(2|m1)?|log(2|10|1p)?|pow|cbrt|hypot|erfc?|[lt]gamma)[fl]?$'
OBJ=$(mktemp -d)
trap 'rm -rf "$OBJ"' EXIT
for f in shared/core/*.cpp shared/sim/*.cpp; do
    o=$OBJ/$(basename "$f" .cpp).o
    "$CXX" "${FLAGS[@]/-fsyntax-only/-O2}" -c "$f" -o "$o"
    calls=$(nm -u "$o" | awk '{print $NF}' | grep -E "$LIBM" | tr '\n' ' ' || true)
    [ -z "$calls" ] || { echo "FAIL $f: calls libm $calls(use core/portable_math.h)"; fail=1; }
done

# A local that shadows a member (a `best` in a Sim method hides Sim::best, the
# records) reads the wrong value and compiles silently. clang's -Wshadow
# catches it; gcc's also flags lambda parameters that shadow a local, which
# port's meshers do on purpose, so without clang only core and sim are checked.
if command -v clang++ >/dev/null; then
    SHADOW_CXX=clang++; SHADOW_SRC=(shared/core/*.cpp shared/sim/*.cpp shared/port/*.cpp)
else
    SHADOW_CXX=$CXX; SHADOW_SRC=(shared/core/*.cpp shared/sim/*.cpp)
fi
for f in "${SHADOW_SRC[@]}"; do
    if ! out=$("$SHADOW_CXX" "${FLAGS[@]}" -Wshadow -Werror=shadow "$f" 2>&1); then
        echo "FAIL $f: shadows a name"; echo "$out" | grep -m3 'shadow'; fail=1
    fi
done

[ $fail = 0 ] && echo "core-check: passed" || { echo "core-check: FAILED"; exit 1; }
