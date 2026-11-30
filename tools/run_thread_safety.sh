#!/bin/bash
# INF-09: thread-safety static/global scan over every built plugin binary.
#
# Methodology: Adobe's ae-plugin-thread-safety (Mac/check_symbols_for_thread_safety.sh)
# — nm filtered to writable/static symbol types — with the nm invocation
# modernized for current LLVM tools (--demangle instead of the retired
# -demangle) and Meridian's REVIEWED allowlist instead of Adobe's generic one.
#
# Policy: STRICT. Anything not on the reviewed list below fails the run.
# Reviewed-benign families (justifications):
#   fx_*_gen::k* / fx_*::kMetal*   constexpr/const tables & strings; pointer
#                                  members put them in __DATA_CONST, which dyld
#                                  rebases at load and then treats as read-only.
#   kMrdMetalSource                embedded kernel source, const char[] (__TEXT).
#   __MergedGlobals                the compiler-merged C++ magic statics from
#                                  each effect's Hooks()/Desc() function-local
#                                  statics (verified by per-object attribution,
#                                  PROGRESS 2026-07-16): thread-safe
#                                  once-initialization, immutable afterwards.
#   Desc()::d, fx_*::Hooks()::h    the same Desc()/Hooks() magic statics (and their
#   (+ "guard variable for ...")   guard variables) when the toolchain does NOT fold them
#                                  into __MergedGlobals (Xcode 27 / AppleClang 21 emits
#                                  them individually in __DATA,__bss). Same reasoning:
#                                  once-initialized under __cxa_guard, immutable after.
#   [Ss] ...::k<Name>              const tables/limits (nm type S/s = a non-bss/data section;
#                                  verified __TEXT,__const on all 295 binaries, i.e. read-only).
#   fx_*::Time()::t                TimeOp effects' const TimeHooks magic static
#                                  (one function pointer; once-initialized,
#                                  immutable; reviewed 2026-09-27 with T7-01) —
#                                  in case the linker does not merge it.
#   _objc_msgSend$* / __dyld_private   toolchain/loader machinery, read-only or
#                                  loader-owned.
# Any NEW writable global must either be eliminated or explicitly reviewed,
# justified here, and noted in the CHANGELOG entry that introduces it.
set -euo pipefail

PLUGINS_DIR="${1:-$(cd "$(dirname "$0")/.." && pwd)/build/plugins}"
fail=0
total=0

for bundle in "${PLUGINS_DIR}"/*.plugin; do
    name="$(basename "${bundle}" .plugin)"
    bin="${bundle}/Contents/MacOS/${name}"
    if [ ! -f "${bin}" ]; then
        echo "SKIP ${name}: no binary"
        continue
    fi
    total=$((total + 1))

    hits=$(nm --demangle "${bin}" |
        grep -E "[[:space:]][BDbdSsuVvWw][[:space:]]" |
        grep -v "typeinfo" |
        grep -v "GCC_except_table" |
        grep -v "vtable" |
        grep -vE "[[:space:]][Ss][[:space:]]\(anonymous namespace\)::kMrdMetalSource$" |
        grep -vE "[[:space:]][Ss][[:space:]]fx_[a-z0-9_]+_gen::k[A-Za-z]+$" |
        grep -vE "[[:space:]][Ss][[:space:]]fx_[a-z0-9_]+::kMetalKernel(Names|Count)$" |
        grep -vE "[[:space:]][bB][[:space:]]__MergedGlobals$" |
        grep -vE "[[:space:]][bBdDsS][[:space:]]fx_[a-z0-9_]+::Time\(\)::t$" |
        grep -vE "[[:space:]][bB][[:space:]](guard variable for )?Desc\(\)::d$" |
        grep -vE "[[:space:]][bB][[:space:]](guard variable for )?fx_[a-z0-9_]+::Hooks\(\)::h$" |
        grep -vE "[[:space:]][Ss][[:space:]].*::k[A-Z][A-Za-z0-9]*$" |
        grep -vE "[[:space:]][sS][[:space:]]_objc_msgSend\\\$" |
        grep -v "__dyld_private" || true)

    if [ -n "${hits}" ]; then
        echo "FAIL ${name}: unreviewed static/global symbols:"
        echo "${hits}" | sed 's/^/    /'
        fail=1
    else
        echo "PASS ${name}"
    fi
done

echo
if [ ${fail} -ne 0 ]; then
    echo "THREAD-SAFETY SCAN FAILED (${total} binaries checked)"
    exit 1
fi
echo "THREAD-SAFETY SCAN PASSED (${total} binaries checked)"
