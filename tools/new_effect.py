#!/usr/bin/env python3
"""Scaffold a new Meridian effect (INF-01).

    python3 tools/new_effect.py glow --display "MRD Glow" --match MRD_Glow \\
        --category Light --archetype bounds_growing

Creates effects/<slug>/{effect.toml, render.h, render.cpp} as a compiling
CPU-only passthrough. Add params to the manifest, math to render.cpp, and a
kernels/<slug>.kernel + gpu.cpp pair when the effect grows a GPU path
(set gpu = ["metal"] in the manifest to wire it into the build).
"""
import argparse
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

MANIFEST = """\
# {display} — effect manifest (single source of truth; see docs/ARCHITECTURE.md §8)
slug = "{slug}"
display = "{display}"
match = "{match}"
category = "{category}"
archetype = "{archetype}"
gpu = []        # add "metal" (+ cuda/directx with INF-08) once gpu.cpp + kernels/ exist

docs = "TODO: one-paragraph user-facing description."

[version]
major = 1
minor = 0
bug = 0
stage = "develop"
build = 1

[[params]]
id = "amount"
type = "float"
label = "Amount"
default = 50.0
min = 0.0
max = 100.0
slider_min = 0.0
slider_max = 100.0
precision = 1
"""

RENDER_H = """\
// {display} — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"

namespace fx_{slug} {{

const aegl::EffectHooks& Hooks();

}}  // namespace fx_{slug}
"""

RENDER_CPP = """\
// {display} — CPU render. TODO: real math (this scaffold is a passthrough).
#include "render.h"

#include "aegl/mrd_views.h"
#include "effect_gen.h"

namespace fx_{slug} {{
namespace {{

template <class P>
void Copy(const mrd::ConstView<P>& src, const mrd::View<P>& dst, int ox, int oy) {{
    for (int y = 0; y < dst.h; ++y) {{
        for (int x = 0; x < dst.w; ++x) {{
            int sx = x + ox, sy = y + oy;
            sx = sx < 0 ? 0 : (sx >= src.w ? src.w - 1 : sx);
            sy = sy < 0 ? 0 : (sy >= src.h ? src.h - 1 : sy);
            dst.at(x, y) = src.at(sx, sy);
        }}
    }}
}}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {{
    (void)rec;  // params via fx_{slug}_gen::kParam_* indices
    switch (ctx.format) {{
        case PF_PixelFormat_ARGB32:
            Copy(aegl::SrcView<mrd::Px8>(ctx.src), aegl::DstView<mrd::Px8>(ctx.dst),
                 ctx.origin_x, ctx.origin_y);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            Copy(aegl::SrcView<mrd::Px16>(ctx.src), aegl::DstView<mrd::Px16>(ctx.dst),
                 ctx.origin_x, ctx.origin_y);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            Copy(aegl::SrcView<mrd::PxF>(ctx.src), aegl::DstView<mrd::PxF>(ctx.dst),
                 ctx.origin_x, ctx.origin_y);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }}
}}

}}  // namespace

const aegl::EffectHooks& Hooks() {{
    static const aegl::EffectHooks h = {{
        nullptr,    // pad (point op)
        RenderCpu,
        nullptr, nullptr, 0, nullptr,  // GPU: none yet
        nullptr,    // clip_output_to_input
        nullptr,    // time_varying
    }};
    return h;
}}

}}  // namespace fx_{slug}
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("slug")
    ap.add_argument("--display", required=True)
    ap.add_argument("--match", required=True)
    ap.add_argument("--category", required=True)
    ap.add_argument("--archetype", default="point")
    args = ap.parse_args()

    if not re.fullmatch(r"[a-z][a-z0-9_]*", args.slug):
        sys.exit(f"slug must be lower_snake_case: {args.slug!r}")
    fxdir = ROOT / "effects" / args.slug
    if fxdir.exists():
        sys.exit(f"effects/{args.slug} already exists")

    fxdir.mkdir(parents=True)
    subs = dict(slug=args.slug, display=args.display, match=args.match,
                category=args.category, archetype=args.archetype)
    (fxdir / "effect.toml").write_text(MANIFEST.format(**subs))
    (fxdir / "render.h").write_text(RENDER_H.format(**subs))
    (fxdir / "render.cpp").write_text(RENDER_CPP.format(**subs))
    print(f"Scaffolded effects/{args.slug}/ — re-run cmake to pick it up.")
    print("Remember: add the effect to BACKLOG.md status tracking.")


if __name__ == "__main__":
    main()
