#!/usr/bin/env python3
"""metal_lint: type-check preprocessed Metal kernel sources without Apple's
Metal compiler (Linux verification rig). See prelude.h for what it models.

    python3 tools/metal_lint/metal_lint.py build/gen/*/*_metal.i

Rewrites vector constructor calls (float4(a, b, c, d) -> __mrd_mk_float4(...),
which clang's ext vectors can't express in C++), prepends the prelude, and
runs `clang++ -std=c++17 -fsyntax-only`. Exit status = number of failures.
Stdlib only.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CTOR = re.compile(r"\b(float|half|int|uint|short|ushort)([234])\s*\(")
# OpenCL vector literal `(float4)(a, b, c, d)`: legal C++ in Metal but it is a
# CAST OF A COMMA EXPRESSION (splat of d) — silently wrong, so always an error.
OCL_LITERAL = re.compile(r"\(\s*(float|half|int|uint)[234]\s*\)\s*\(")
# A declaration like `float4 ReadFloat4(` has a name between; a constructor
# call has the type token immediately followed by '('.


def lint(path, clang):
    src = open(path, encoding="utf-8").read()
    for n, line in enumerate(src.splitlines(), 1):
        if OCL_LITERAL.search(line):
            return 1, f"{path}:{n}: error: OpenCL vector literal (T)(...) is a comma-expression splat in Metal; use make_float4()/float4(...)\n"
    src = CTOR.sub(lambda m: f"__mrd_mk_{m.group(1)}{m.group(2)}(", src)
    with tempfile.NamedTemporaryFile("w", suffix=".cpp", delete=False) as f:
        f.write(f'#include "{os.path.join(HERE, "prelude.h")}"\n')
        f.write("#line 1 \"" + path + "\"\n")
        f.write(src)
        tmp = f.name
    try:
        r = subprocess.run(
            [clang, "-std=c++17", "-fsyntax-only", "-x", "c++",
             "-Wno-unknown-attributes", "-Wno-unused-value", "-Werror=implicit-function-declaration", "-Werror=comma",
             "-ferror-limit=20", tmp],
            capture_output=True, text=True)
    finally:
        os.unlink(tmp)
    return r.returncode, r.stderr


def main():
    clang = shutil.which("clang++") or "clang++"
    fails = 0
    for p in sys.argv[1:]:
        rc, err = lint(p, clang)
        if rc:
            fails += 1
            print(f"FAIL {p}\n{err}")
        else:
            print(f"ok   {p}")
    print(f"metal_lint: {len(sys.argv) - 1 - fails}/{len(sys.argv) - 1} clean")
    return fails


if __name__ == "__main__":
    sys.exit(main())
