#!/usr/bin/env python3
"""Check a public source candidate (a folder made by tools/export_public.py) before it is published.

Errors (exit 1): paths that must never be published (the After Effects SDK, build output, model weights,
private planning material), files over the size limit, content that looks like Adobe SDK source, credentials
or personal paths, and Markdown links to files the candidate does not contain. Warnings: plain-text mentions
of excluded paths. This is a bounded pattern check, not a rights or privacy clearance.

    python3 tools/check_publication_hygiene.py ../meridian-public
"""
import argparse
import pathlib
import re
import sys

MAX_FILE = 2 * 1024 * 1024  # bytes; the largest reviewed text file is well under this

# Path prefixes / names that must not appear in a public candidate.
FORBIDDEN_PATHS = (
    "afterEffectsSDKInside/",  # Adobe's SDK: not redistributable
    "Information/",            # third-party product descriptions (scope research only)
    "docs/audit/",             # comparison research built from third-party documentation
    "models/",                 # model weights: fetched on demand (NOTICE)
    "build/", ".claude/",
    "PROGRESS.md",             # private session log
)
FORBIDDEN_SUFFIXES = (".plugin", ".aex", ".mlpackage", ".mlmodelc", ".log", ".zip", ".dylib", ".a", ".o")

# Content that must not be published. Each: (label, regex). Applied to text files.
PATTERNS = (
    ("Adobe SDK copyright header", re.compile(r"ADOBE CONFIDENTIAL|Copyright\s+\d{4}(-\d{4})?\s+Adobe|Adobe Systems Incorporated", re.I)),
    ("personal home path", re.compile(r"/Users/(?!<|\$|\{|you\b|name\b|USER\b)[A-Za-z0-9_.-]+/")),
    ("private key", re.compile(r"-----BEGIN [A-Z ]*PRIVATE KEY-----")),
    ("access token", re.compile(r"\b(ghp_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,}|sk-[A-Za-z0-9]{20,}|AKIA[0-9A-Z]{16}|hf_[A-Za-z0-9]{20,})\b")),
    ("email address", re.compile(r"\b[A-Za-z0-9._%+-]+@(?!example\.com|users\.noreply\.github\.com|anthropic\.com)[A-Za-z0-9.-]+\.[a-z]{2,}\b")),
)
# This checker itself spells out the patterns it looks for.
SELF = "tools/check_publication_hygiene.py"
# Emails that are legitimately public (license texts, notices).
ALLOWED_EMAIL_FILES = {"LICENSE", "docs/assets/licenses/Geist-OFL.txt"}

MD_LINK = re.compile(r"\[[^\]]*\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)|<img[^>]+src=\"([^\"]+)\"")


def is_text(data):
    return b"\0" not in data[:8192]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("candidate", type=pathlib.Path)
    a = ap.parse_args()
    root = a.candidate.resolve()
    if not root.is_dir():
        sys.exit(f"not a folder: {root}")
    files = sorted(p for p in root.rglob("*") if p.is_file() and ".git" not in p.relative_to(root).parts)
    names = {p.relative_to(root).as_posix() for p in files}
    errors, warnings = [], []

    for p in files:
        rel = p.relative_to(root).as_posix()
        if any(rel == f.rstrip("/") or rel.startswith(f) for f in FORBIDDEN_PATHS):
            errors.append(f"{rel}: forbidden path")
        if rel.endswith(FORBIDDEN_SUFFIXES) or any(part.endswith(FORBIDDEN_SUFFIXES) for part in rel.split("/")[:-1]):
            errors.append(f"{rel}: build output or binary bundle")
        size = p.stat().st_size
        if size > MAX_FILE:
            errors.append(f"{rel}: {size} bytes (limit {MAX_FILE})")
        data = p.read_bytes()
        if not is_text(data):
            continue
        text = data.decode("utf-8", errors="replace")
        for label, rx in PATTERNS:
            if rel == SELF:
                break
            if label == "email address" and rel in ALLOWED_EMAIL_FILES:
                continue
            m = rx.search(text)
            if m:
                line = text.count("\n", 0, m.start()) + 1
                errors.append(f"{rel}:{line}: {label}: {m.group(0)[:60]!r}")
        if rel.endswith(".md"):
            for m in MD_LINK.finditer(text):
                target = m.group(1) or m.group(2)
                if re.match(r"^[a-z]+:|^#|^mailto:", target):
                    continue
                path = target.split("#")[0]
                if not path:
                    continue
                resolved = (p.parent / path).resolve()
                try:
                    rp = resolved.relative_to(root).as_posix()
                except ValueError:
                    errors.append(f"{rel}: link leaves the candidate: {target}")
                    continue
                if rp not in names and not resolved.is_dir():
                    line = text.count("\n", 0, m.start()) + 1
                    errors.append(f"{rel}:{line}: broken link: {target}")
            for f in FORBIDDEN_PATHS:
                if f in (".claude/", "build/"):
                    continue
                if f.rstrip("/") in text:
                    warnings.append(f"{rel}: mentions excluded {f}")

    for w in sorted(set(warnings)):
        print("warning:", w)
    for e in errors:
        print("error:", e)
    print(f"checked {len(files)} files: {len(errors)} errors, {len(set(warnings))} warnings")
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
