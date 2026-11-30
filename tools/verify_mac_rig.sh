#!/usr/bin/env bash
# The mock-host rig (tests/host) on macOS: every plug-in driven end to end through
# its real EffectMain by a mock After Effects host, CPU 8/16/32 bpc vs the
# effect's OpenCL kernel (tests/host/fxtest_main.cpp lists the checks) — the same
# program tools/verify_linux.sh runs under POCL, here against the system OpenCL
# framework (deprecated but present) so the arbitrary-data protocol, the param /
# recipe plumbing and the CPU <-> kernel parity can be re-verified on the Mac.
#
#   tools/verify_mac_rig.sh                 # all effects (needs a configured, built tree)
#   tools/verify_mac_rig.sh gradient_stops blur_gauss
#
# Prerequisites: `cmake -S . -B build -DMRD_INSTALL_DIR=` and a build of mrd_core and
# of each effect's kernels (`cmake --build build`), which produce build/core/libmrd_core.a
# and build/gen/<slug>/ (generated registration, effect.cmake, kernels_metal.h).
# Everything this script makes goes to build/macrig/. Not part of ctest: it is an
# ad-hoc re-verification aid, and Apple's OpenCL math differs from POCL's in the last
# bits (a tolerance tuned for POCL can be exceeded by an effect — confirm against
# the baseline commit before blaming a change; see CHANGELOG 2026-10-05).
# The stops_ui.cpp DrawBot build is not linked (the rig uses stops_ui_stub.cpp, like
# the Linux rig); its event glue is covered by tests/stops_ui_events.cpp.
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${MRD_BUILD_DIR:-$ROOT/build}"
OUT="$BUILD/macrig"
export DEVELOPER_DIR="${DEVELOPER_DIR:-/Applications/Xcode-beta.app/Contents/Developer}"
SDK="$ROOT/afterEffectsSDKInside/ae25.6_61.64bit.AfterEffectsSDK/Examples"
BOOST="${MRD_BOOST_INCLUDE:-/opt/homebrew/include}"
CXX="xcrun clang++"
FLAGS="-std=c++17 -O1 -Wall -Wextra -Wno-deprecated-declarations -I$OUT/shim -I$ROOT/aegl/include -I$ROOT/aegl/src -I$ROOT/tests/host -I$ROOT/core/include -I$ROOT/core/kernels -isystem $SDK/Headers -isystem $SDK/Headers/SP -isystem $SDK/Util -isystem $SDK/Resources -isystem $SDK/GPUUtils"

[ "$(uname)" = Darwin ] || { echo "verify_mac_rig.sh: macOS only (Linux: tools/verify_linux.sh)"; exit 2; }
[ -f "$BUILD/core/libmrd_core.a" ] || { echo "build mrd_core first: cmake --build $BUILD"; exit 2; }

build_common() {
    mkdir -p "$OUT/shim/CL" "$OUT/obj" "$OUT/bin" "$OUT/log"
    printf '#pragma once\n#define CL_TARGET_OPENCL_VERSION 120\n#include <OpenCL/cl.h>\n' > "$OUT/shim/CL/cl.h"
    for f in dispatch params analysis render_cpu arb_stops stops_ui_stub; do
        [ -f "$ROOT/aegl/src/$f.cpp" ] || continue   # older commits lack the arbitrary-data files
        $CXX $FLAGS -DMRD_GPU_OPENCL_RIG=1 -c "$ROOT/aegl/src/$f.cpp" -o "$OUT/obj/aegl_$f.o" || return 1
    done
    xcrun clang -std=c99 -O1 -isystem "$SDK/Headers" -isystem "$SDK/Headers/SP" -isystem "$SDK/Util" -isystem "$SDK/Resources" \
        -c "$SDK/Util/AEFX_SuiteHelper.c" -o "$OUT/obj/suitehelper.o" || return 1
    $CXX $FLAGS -DMRD_GPU_OPENCL_RIG=1 -c "$ROOT/tests/host/gpu_opencl.cpp" -o "$OUT/obj/gpu_opencl.o" || return 1
    $CXX $FLAGS -c "$ROOT/tests/host/mock_host.cpp" -o "$OUT/obj/mock_host.o" || return 1
}

run_slug() {
    local slug=$1 gen="$BUILD/gen/$1" d="$OUT/gen_$1" objs="" src
    [ -f "$gen/registration.cpp" ] || { echo "$slug rc=2 no generated sources in $gen"; return 2; }
    mkdir -p "$d"
    local srcs="$gen/registration.cpp $ROOT/effects/$slug/render.cpp" defs="-DMRD_HAS_METAL=0" maindefs=""
    if grep -q "MRD_FX_GPU_METAL ON" "$gen/effect.cmake"; then
        xcrun clang -E -P -x c -DGF_DEVICE_TARGET_OPENCL=1 -I "$SDK/GPUUtils" -I "$BOOST" -I "$ROOT/core/kernels" \
            "$ROOT/effects/$slug/kernels/$slug.kernel" -o "$d/${slug}_opencl.i" || return 1
        python3 "$SDK/GPUUtils/CreateCString.py" -i "$d/${slug}_opencl.i" -o "$d/kernels_opencl.h" --name kMrdOpenCLSource || return 1
        srcs="$srcs $ROOT/effects/$slug/gpu.cpp"
        defs="-DMRD_HAS_METAL=1"
        maindefs="-DMRD_HAS_OPENCL_SOURCE=1"
    fi
    for src in $srcs; do
        $CXX $FLAGS $defs -I"$gen" -I"$ROOT/effects/$slug" -c "$src" -o "$d/$(basename "$src" .cpp).o" || return 1
        objs="$objs $d/$(basename "$src" .cpp).o"
    done
    $CXX $FLAGS $maindefs -I"$d" -I"$gen" -c "$ROOT/tests/host/fxtest_main.cpp" -o "$d/main.o" || return 1
    $CXX -o "$OUT/bin/fxtest_$slug" "$d/main.o" $objs "$OUT"/obj/aegl_*.o "$OUT/obj/suitehelper.o" "$OUT/obj/gpu_opencl.o" \
        "$OUT/obj/mock_host.o" "$BUILD/core/libmrd_core.a" -framework OpenCL -framework Foundation || return 1
    "$OUT/bin/fxtest_$slug" > "$OUT/log/$slug.txt" 2>&1
    local rc=$?
    echo "$slug rc=$rc $(tail -1 "$OUT/log/$slug.txt")"
    return $rc
}

if [ "${1:-}" = "--one" ]; then run_slug "$2"; exit $?; fi

build_common || { echo "building the rig's shared objects failed"; exit 1; }
if [ $# -gt 0 ]; then slugs="$*"; else slugs="$(cd "$BUILD/gen" && ls -d */ | tr -d /)"; fi
jobs="$(sysctl -n hw.ncpu)"
results="$(printf '%s\n' $slugs | xargs -P "$jobs" -I{} "$0" --one {})"
echo "$results" | sort
total=$(echo "$results" | grep -c " rc=")
bad=$(echo "$results" | grep -v " rc=0 " | grep -c " rc=")
echo "mac rig: $((total - bad))/$total effects pass"
[ "$bad" -eq 0 ]
