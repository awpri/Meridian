#!/usr/bin/env python3
"""Prepare Meridian's public source candidate: a copy of the reviewed tracked files, never history.

The public repository starts from this export, not from the private development history (which
contains material that cannot be published, such as Adobe's SDK). Only files tracked by git are
considered; the exclusions below remove what must stay private. The copy goes into a NEW or EMPTY
folder outside this checkout, with PUBLIC_MANIFEST.json (path, size, SHA-256 of every file).
Before copying, every file is compared with the excluded material this checkout holds (no file identical to or
named like an After Effects SDK source, no 10-word run shared with the third-party descriptions); then the hygiene
check (tools/check_publication_hygiene.py) runs on the result before it is reported ready.

    python3 tools/export_public.py --destination ../meridian-public      # export + check
    python3 tools/export_public.py                                       # dry run: list what would be exported
"""
import argparse
import hashlib
import json
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

# Tracked paths that stay private. Keep in step with FORBIDDEN_PATHS in check_publication_hygiene.py.
EXCLUDE = (
    "afterEffectsSDKInside/",  # Adobe's After Effects SDK: not redistributable; users download it
    "Information/",            # third-party product descriptions used for scope research
    "docs/audit/",             # comparison research built from third-party documentation
    "PROGRESS.md",             # private session-by-session development log
)


def tracked_files():
    out = subprocess.run(["git", "-C", str(ROOT), "ls-files", "-z"], check=True, capture_output=True).stdout
    return sorted(p for p in out.decode().split("\0") if p)


def selected():
    keep = []
    for rel in tracked_files():
        if any(rel == e.rstrip("/") or rel.startswith(e) for e in EXCLUDE):
            continue
        if not (ROOT / rel).is_file():  # deleted in the working tree but still in the index
            continue
        keep.append(rel)
    return keep


SHINGLE = 10  # words: a run this long shared with excluded third-party text is treated as copied


def words(text):
    return re.findall(r"[a-z0-9']+", text.lower())


def provenance_errors(files):
    """Compare the export with the excluded material this checkout still holds: no file may be byte-identical to,
    or share its name with, an After Effects SDK file, and no text may share a SHINGLE-word run with the
    third-party descriptions in Information/ (runs of real words; docs/audit/ is excluded but is this project's own
    research, quoting Meridian's own text, so it is not a source of third-party wording). Returns (errors, sources)."""
    errors, sources = [], []
    sdk = ROOT / "afterEffectsSDKInside"
    sdk_hashes, sdk_names = set(), set()
    if sdk.is_dir():
        sources.append("afterEffectsSDKInside/")
        for f in sdk.rglob("*"):
            if f.is_file():
                sdk_hashes.add(sha256(f))
                if f.suffix.lower() in (".h", ".hpp", ".c", ".cpp", ".mm", ".m", ".cu", ".cl", ".metal", ".r", ".py"):
                    sdk_names.add(f.name)
    shingles = set()
    for tree in ("Information",):
        base = ROOT / tree
        if not base.is_dir():
            continue
        sources.append(tree + "/")
        for f in base.rglob("*"):
            if f.is_file() and f.suffix in (".md", ".txt", ".json"):
                w = words(f.read_text(errors="replace"))
                for i in range(len(w) - SHINGLE + 1):
                    run = w[i:i + SHINGLE]
                    if sum(1 for t in run if len(t) >= 3 and t.isalpha()) >= 6:  # prose, not numbers or lists
                        shingles.add(" ".join(run))
    for rel in files:
        path = ROOT / rel
        if sdk_hashes and sha256(path) in sdk_hashes:
            errors.append(f"{rel}: identical to a file of the After Effects SDK")
        if path.name in sdk_names:
            errors.append(f"{rel}: has the name of an After Effects SDK source file")
        if shingles and path.suffix in (".md", ".toml", ".txt", ".h", ".cpp", ".mm", ".py", ".kernel", ".json"):
            w = words(path.read_text(errors="replace"))
            for i in range(len(w) - SHINGLE + 1):
                run = " ".join(w[i:i + SHINGLE])
                if run in shingles:
                    errors.append(f"{rel}: shares a {SHINGLE}-word run with excluded third-party text: \"{run}\"")
                    break
    return errors, sources


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--destination", type=pathlib.Path, help="new or empty folder outside the checkout")
    a = ap.parse_args()
    files = selected()
    dirty = subprocess.run(["git", "-C", str(ROOT), "status", "--porcelain", "--untracked-files=no"],
                           check=True, capture_output=True, text=True).stdout.strip()
    head = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--short", "HEAD"],
                          check=True, capture_output=True, text=True).stdout.strip()
    perrors, sources = provenance_errors(files)
    for e in perrors:
        print("error:", e, file=sys.stderr)
    print(f"provenance: compared against {', '.join(sources) or 'nothing (excluded trees absent)'}: "
          f"{len(perrors)} errors", file=sys.stderr)
    if not a.destination:
        for rel in files:
            print(rel)
        print(f"{len(files)} files would be exported from {head}{' (uncommitted changes!)' if dirty else ''}",
              file=sys.stderr)
        return
    dest = a.destination.resolve()
    if dest == ROOT or ROOT in dest.parents:
        sys.exit("the destination must be outside this checkout")
    if dest.exists() and any(dest.iterdir()):
        sys.exit(f"the destination must be new or empty: {dest}")
    if perrors:
        sys.exit("refusing to export: material matches excluded third-party sources (above)")
    if dirty:
        print("note: the working tree has uncommitted changes to tracked files; they are exported as they are",
              file=sys.stderr)
    manifest = []
    for rel in files:
        src, dst = ROOT / rel, dest / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
        manifest.append({"path": rel, "size": src.stat().st_size, "sha256": sha256(src)})
    (dest / "PUBLIC_MANIFEST.json").write_text(json.dumps(
        {"source_commit": head, "excluded": list(EXCLUDE), "files": manifest}, indent=1) + "\n")
    print(f"exported {len(files)} files from {head} to {dest}")
    check = subprocess.run([sys.executable, str(ROOT / "tools" / "check_publication_hygiene.py"), str(dest)])
    sys.exit(check.returncode)


if __name__ == "__main__":
    main()
