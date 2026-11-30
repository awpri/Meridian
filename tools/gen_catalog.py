#!/usr/bin/env python3
"""Write docs/effects.md, the public effect catalog, from every effects/<slug>/effect.toml.

Each effect gets an anchor named after its slug: the plug-ins' support link
(suite.toml `support_url_base` + slug) lands on its entry. Run after adding or
renaming an effect or editing a manifest's `docs`:

    python3 tools/gen_catalog.py            # writes docs/effects.md
    python3 tools/gen_catalog.py --check    # exit 1 if docs/effects.md is stale (CI)
"""
import argparse
import pathlib
import sys
import tomllib

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "docs" / "effects.md"


def anchor(text):
    """GitHub's heading anchor for a category title."""
    keep = "".join(c for c in text.lower() if c.isalnum() or c in " -")
    return keep.replace(" ", "-")


def build():
    suite = tomllib.loads((ROOT / "suite.toml").read_text())["suite"]
    order = suite["categories"]
    by_cat = {c: [] for c in order}
    for path in sorted((ROOT / "effects").glob("*/effect.toml")):
        fx = tomllib.loads(path.read_text())
        if fx["category"] not in by_cat:
            sys.exit(f"{path}: category {fx['category']!r} is not in suite.toml")
        by_cat[fx["category"]].append(fx)
    total = sum(len(v) for v in by_cat.values())

    lines = [
        "# Effect catalog",
        "",
        f"{total} effects in {len(order)} categories. In After Effects they are in the **Effect** menu,",
        f"under the *{suite['category_prefix']}* categories (for example *{suite['category_prefix']} {order[0]}*).",
        "Every effect renders on the CPU at 8, 16 and 32 bits per channel and on the GPU through Metal.",
        "",
        "This page is generated from each effect's manifest (`effects/<slug>/effect.toml`) by",
        "`tools/gen_catalog.py`; edit the manifest, not this file. The status of each effect is tracked in",
        "[BACKLOG.md](../BACKLOG.md).",
        "",
        "| Category | Effects |",
        "| --- | ---: |",
    ]
    for c in order:
        lines.append(f"| [{c}](#{anchor(c)}) | {len(by_cat[c])} |")
    for c in order:
        lines += ["", f"## {c}", ""]
        for fx in sorted(by_cat[c], key=lambda f: f["display"].lower()):
            docs = " ".join(fx.get("docs", "").split())
            lines += [f'<a id="{fx["slug"]}"></a>', "", f"### {fx['display']}", ""]
            if docs:
                lines += [docs, ""]
            lines += [f"`{fx['match']}` · [manifest](../effects/{fx['slug']}/effect.toml)", ""]
    return "\n".join(lines).rstrip() + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true", help="fail if docs/effects.md is out of date")
    a = ap.parse_args()
    text = build()
    if a.check:
        current = OUT.read_text() if OUT.exists() else ""
        if current != text:
            sys.exit("docs/effects.md is out of date: run python3 tools/gen_catalog.py")
        print("docs/effects.md is up to date")
        return
    OUT.write_text(text)
    print(f"wrote {OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
