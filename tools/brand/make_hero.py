#!/usr/bin/env python3
"""Rebuild docs/assets/hero.png: a grid of Meridian effects rendered by the plug-ins themselves.

Each tile is a still from an effect's own entry point (EffectMain), run by the mock-host rig
(tests/host, `fxtest_metal_<slug> --dump DIR --still ...`) on the CPU at 32 bits per channel,
then composed into a 4 x 3 grid with the effect's display name.

    cmake -S . -B build-rig -DMRD_METAL_RIG=ON -DMRD_AE_SDK=... && cmake --build build-rig
    python3 tools/brand/make_hero.py --rig build-rig/tests --font /path/to/Geist-Variable.woff2

Needs Pillow and fontTools (with brotli for .woff2) in the Python that runs it. Geist:
https://github.com/vercel/geist-font (SIL Open Font License 1.1).
"""
import argparse
import io
import pathlib
import subprocess
import tempfile
import tomllib

ROOT = pathlib.Path(__file__).resolve().parents[2]

# (slug, source, extra --param overrides): "black" = an opaque black layer (effects that make their own
# picture), "sample" = the rig's test scene. Star Wipe: Progress 48 %, Border Width 2.5, Softness 1, Glow 1.6 @ 4.
TILES = [
    ("aurora", "black", []), ("energy_zap", "black", []), ("luna", "black", []), ("lens_flare", "black", []),
    ("texture_chroma_spiral", "black", []),
    ("wipe_star", "black", ["2=48", "13=2.5", "16=1", "20=1.6", "21=4"]),
    ("oil_paint", "sample", []), ("texture_neurons", "black", []),
    ("muzzle_flash", "black", []), ("kaleido_radial", "sample", []), ("texture_weave", "black", []),
    ("hotspot_flare", "sample", []),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rig", type=pathlib.Path, required=True, help="folder with the fxtest_metal_<slug> binaries")
    ap.add_argument("--font", type=pathlib.Path, required=True, help="Geist variable font (.ttf or .woff2)")
    ap.add_argument("--out", type=pathlib.Path, default=ROOT / "docs" / "assets" / "hero.png")
    a = ap.parse_args()

    from fontTools.ttLib import TTFont
    from fontTools.varLib.instancer import instantiateVariableFont
    from PIL import Image, ImageDraw, ImageFont

    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        stills = {}
        for slug, source, params in TILES:
            out = tmp / slug
            out.mkdir()
            cmd = [str(a.rig / f"fxtest_metal_{slug}"), "--dump", str(out), "--still", "--size", "480", "270"]
            if source == "black":
                cmd.append("--black")
            for p in params:
                cmd += ["--param", p]
            subprocess.run(cmd, check=True, capture_output=True)
            stills[slug] = Image.open(out / f"{slug}.png").convert("RGB")

        font = instantiateVariableFont(TTFont(str(a.font)), {"wght": 500}, inplace=False)
        font.flavor = None
        buf = io.BytesIO()
        font.save(buf)
        buf.seek(0)
        face = ImageFont.truetype(buf, 22)

        width, cols, rows, margin, gutter, radius = 1920, 4, 3, 16, 12, 12
        tw = (width - 2 * margin - (cols - 1) * gutter) // cols
        th = round(tw * 9 / 16)
        canvas = Image.new("RGB", (width, rows * th + (rows - 1) * gutter + 2 * margin), (13, 17, 23))
        for i, (slug, _, _) in enumerate(TILES):
            im = stills[slug].resize((tw, th), Image.LANCZOS)
            name = tomllib.loads((ROOT / "effects" / slug / "effect.toml").read_text())["display"]
            d = ImageDraw.Draw(im, "RGBA")
            tb = d.textbbox((0, 0), name, font=face)
            pw, ph = tb[2] - tb[0] + 22, tb[3] - tb[1] + 16
            x0, y0 = 14, th - ph - 14
            d.rounded_rectangle((x0, y0, x0 + pw, y0 + ph), radius=ph // 2, fill=(10, 12, 16, 170))
            d.text((x0 + 11 - tb[0], y0 + 8 - tb[1]), name, font=face, fill=(240, 238, 232, 255))
            mask = Image.new("L", (tw, th), 0)
            ImageDraw.Draw(mask).rounded_rectangle((0, 0, tw - 1, th - 1), radius=radius, fill=255)
            canvas.paste(im, (margin + (i % cols) * (tw + gutter), margin + (i // cols) * (th + gutter)), mask)
        canvas.save(a.out, optimize=True)
        print(f"wrote {a.out} {canvas.size}")


if __name__ == "__main__":
    main()
