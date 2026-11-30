#!/usr/bin/env bash
# Linux verification rig — one command: configure, build (warning count
# reported), and run every test (mrdtest, fxtest_* per plugin on the mock
# host + OpenCL, metal_lint). Needs: clang, cmake>=3.24, ninja, python3>=3.11,
# libboost-dev, ocl-icd-opencl-dev + pocl-opencl-icd (a CPU OpenCL device).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${1:-$ROOT/build}"
cmake -S "$ROOT" -B "$BUILD" -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
      -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
LOG="$(mktemp)"
cmake --build "$BUILD" -j"$(nproc)" 2>&1 | tee "$LOG" | grep -E "error|warning" || true
WARN=$(grep -c "warning:" "$LOG" || true)
rm -f "$LOG"
echo "build: ${WARN} warnings"
[ "$WARN" -eq 0 ] || { echo "warning-clean policy violated"; exit 1; }
cd "$BUILD" && ctest -j"$(nproc)" --output-on-failure
