#!/bin/bash
# INF-09 (Linux verification build): the thread-safety global scan of
# tools/run_thread_safety.sh, ported to ELF .so symbol types. Same policy:
# STRICT — any writable/static data symbol not on the reviewed list fails.
#
# Reviewed-benign families on ELF (justifications mirror the Mac script):
#   guard variable for ...         C++ magic-static guards (thread-safe init).
#   Desc()::d / fx_*::Hooks()::h   the magic statics themselves: initialized
#                                  once under the guard, immutable afterwards.
#   fx_*::Time()::t                TimeOp effects' const TimeHooks (one function
#                                  pointer; same magic-static pattern, RELRO).
#   fx_*::kMetalKernelNames        const char* const[] — lives in .data.rel.ro
#                                  (RELRO: read-only after relocation).
#   aegl::kStopsHooks              the gradient-stops handler table (aegl.h): a const struct of
#                                  function pointers — .data.rel.ro (RELRO), constant-initialized,
#                                  never written; linked only into effects that take the param.
#   fx_*_gen::k*                   inline constexpr tables/strings (weak 'V').
#   kMrdMetalSource/kMrdOpenCLSource  embedded kernel text (const).
#   CRT/toolchain: _DYNAMIC, _GLOBAL_OFFSET_TABLE_, DW.ref.__gxx_personality_v0,
#                  __TMC_END__, __dso_handle, completed.0, *_array_entry, _ITM_*.
set -euo pipefail

PLUGINS_DIR="${1:-$(cd "$(dirname "$0")/.." && pwd)/build/plugins}"
fail=0
total=0
for so in "${PLUGINS_DIR}"/*.so; do
    name="$(basename "${so}" .so)"
    total=$((total + 1))
    hits=$(nm -C "${so}" |
        grep -E "^[0-9a-f]* [BbDdVvSsGg] " |
        grep -v "typeinfo" | grep -v "vtable" |
        grep -vE " [bB] guard variable for " |
        grep -vE " [bBdD] Desc\(\)::d$" |
        grep -vE " [bBdD] fx_[a-z0-9_]+::Hooks\(\)::h$" |
        grep -vE " [bBdD] fx_[a-z0-9_]+::Time\(\)::t$" |
        grep -vE " [dD] fx_[a-z0-9_]+::kMetalKernelNames$" |
        grep -vE " [dD] aegl::kStopsHooks$" |
        grep -vE " [VvRr] fx_[a-z0-9_]+_gen::k[A-Za-z]+$" |
        grep -vE "kMrd(Metal|OpenCL)Source$" |
        grep -vE " [dD] (_DYNAMIC|_GLOBAL_OFFSET_TABLE_|DW\.ref\.__gxx_personality_v0|__TMC_END__|__dso_handle)$" |
        grep -vE " [bd] completed\.0$" |
        grep -vE " [dD] __(do_global_dtors_aux_fini|frame_dummy_init)_array_entry$" || true)
    if [ -n "${hits}" ]; then
        echo "FAIL ${name}: unreviewed writable/static symbols:"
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
