#!/usr/bin/env python3
"""Build Meridian's wordmark SVG: Geist Regular outlines (matching weight and tracking, as the
hunter/gatherer wordmark), with the dot of the "i" replaced by a four-point lens glint.

usage: make_wordmark.py GEIST_VARIABLE_FONT OUT.svg [--glints first|both] [--stretch 1.0]
Needs fontTools + brotli (for .woff2). The output carries no font data beyond outlines of the
letters used (Geist: SIL Open Font License 1.1, see NOTICE).
"""
import argparse

from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

WORD = "meridian"
SIZE = 112.0  # px per em in the SVG


def contours(ops):
    """Split a decomposed recording into contours (lists of ops)."""
    out, cur = [], []
    for op, args in ops:
        cur.append((op, args))
        if op in ("closePath", "endPath"):
            out.append(cur)
            cur = []
    if cur:
        out.append(cur)
    return out


def bbox(contour):
    pts = [p for _, args in contour for p in args]
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    return min(xs), min(ys), max(xs), max(ys)


def to_d(contour, dx, s):
    """SVG path data for one contour: font units -> px, y flipped (baseline at y = 0)."""
    def P(p):
        return f"{(p[0] + dx) * s:.3f},{-p[1] * s:.3f}"
    d = []
    for op, args in contour:
        if op == "moveTo":
            d.append("M" + P(args[0]))
        elif op == "lineTo":
            d.append("L" + P(args[0]))
        elif op == "qCurveTo":
            # TrueType implied on-curve points between consecutive off-curve points.
            pts = list(args)
            *offs, end = pts
            for i, off in enumerate(offs):
                if i + 1 < len(offs):
                    nxt = offs[i + 1]
                    mid = ((off[0] + nxt[0]) / 2, (off[1] + nxt[1]) / 2)
                    d.append("Q" + P(off) + " " + P(mid))
                else:
                    d.append("Q" + P(off) + " " + P(end))
        elif op == "curveTo":
            d.append("C" + " ".join(P(p) for p in args))
        elif op == "closePath":
            d.append("Z")
    return "".join(d)


def glint(cx, cy, r, stretch):
    """Four-point lens glint centred on (cx, cy) px: concave arms, the horizontal pair `stretch` x longer."""
    rx, ry = r * stretch, r
    k = r * 0.16  # waist: how far the concave curves pull toward the centre
    return (f"M{cx:.3f},{cy - ry:.3f}"
            f"Q{cx + k:.3f},{cy - k:.3f} {cx + rx:.3f},{cy:.3f}"
            f"Q{cx + k:.3f},{cy + k:.3f} {cx:.3f},{cy + ry:.3f}"
            f"Q{cx - k:.3f},{cy + k:.3f} {cx - rx:.3f},{cy:.3f}"
            f"Q{cx - k:.3f},{cy - k:.3f} {cx:.3f},{cy - ry:.3f}Z")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("font")
    ap.add_argument("out")
    ap.add_argument("--glints", choices=("first", "both"), default="both")
    ap.add_argument("--stretch", type=float, default=1.0)
    ap.add_argument("--glint-scale", type=float, default=1.55, help="glint radius / the dot's radius")
    a = ap.parse_args()

    font = instantiateVariableFont(TTFont(a.font), {"wght": 400}, inplace=False)
    gs, cmap = font.getGlyphSet(), font.getBestCmap()
    s = SIZE / font["head"].unitsPerEm

    letters, glints, x, seen_i = [], [], 0.0, 0
    for ch in WORD:
        pen = DecomposingRecordingPen(gs)
        gs[cmap[ord(ch)]].draw(pen)
        cs = contours(pen.value)
        if ch == "i":
            seen_i += 1
            dot = max(cs, key=lambda c: bbox(c)[1])  # the contour that sits highest: the tittle
            replace = a.glints == "both" or seen_i == 1
            if replace:
                cs = [c for c in cs if c is not dot]
                x0, y0, x1, y1 = bbox(dot)
                cx, cy = ((x0 + x1) / 2 + x) * s, -((y0 + y1) / 2) * s
                r = max(x1 - x0, y1 - y0) / 2 * s * a.glint_scale
                glints.append(glint(cx, cy, r, a.stretch))
        for c in cs:
            letters.append(to_d(c, x, s))
        x += gs[cmap[ord(ch)]].width
    width = x * s

    asc, desc = 0.80 * SIZE, 0.06 * SIZE  # the word's ink: x-height/ascenders and a little room under the baseline
    pad = 4.0
    vb_w, vb_h = width + 2 * pad, asc + desc + 2 * pad
    svg = f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {vb_w:.0f} {vb_h:.0f}" role="img" aria-labelledby="title desc"><title id="title">Meridian</title><desc id="desc">Geist Regular outlines with matching weight and tracking; a four-point lens glint dots the i.</desc>
<style>svg{{color:#1f2124}}.mark-glint{{fill:#b45f06}}@media(prefers-color-scheme:dark){{svg{{color:#efeee8}}.mark-glint{{fill:#ffb44d}}}}</style>
<g transform="translate({pad:.0f} {pad + asc:.3f})">
<path fill="currentColor" d="{''.join(letters)}"/>
<path class="mark-glint" d="{''.join(glints)}"/>
</g>
</svg>
'''
    open(a.out, "w").write(svg)
    print(f"wrote {a.out}: {vb_w:.0f} x {vb_h:.0f}")


if __name__ == "__main__":
    main()
