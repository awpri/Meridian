# Release guide

How Meridian's public source release is prepared. For building and installing, start
with [Get started](getting-started.md).

## Source boundary

The public repository starts from a reviewed export of the source, not from the
private development history. That history contains material that cannot be
published, most importantly Adobe's After Effects SDK, which is used under Adobe's
license and which every builder downloads from Adobe. Releases after the first are
made in the public repository; private history is never imported into it.

`tools/export_public.py` copies the files tracked by git, minus an explicit
exclusion list, into a new folder outside the checkout, and records every file's
size and SHA-256 in `PUBLIC_MANIFEST.json`:

| Excluded | Why |
| --- | --- |
| `afterEffectsSDKInside/` | Adobe's SDK; not redistributable. |
| `Information/` | Third-party product descriptions used to scope the catalog. |
| `docs/audit/` | Comparison research built from third-party documentation. |
| `PROGRESS.md` | The private session-by-session development log. |

`tools/check_publication_hygiene.py` then fails the export on forbidden paths, build
output or model weights, files over 2 MB, Adobe SDK copyright headers, personal home
paths, credentials, email addresses outside license texts, and Markdown links to
files the export does not contain. It is a bounded pattern check, not a rights or
privacy clearance: review the diff of anything new as well.

## Prepare a candidate

From a clean checkout of the release commit:

```bash
python3 tools/gen_catalog.py --check
python3 tools/export_public.py --destination ../meridian-public
```

Then build the candidate from scratch with the SDK outside it, exactly as a user
would ([Get started](getting-started.md)), and run its checks:

```bash
cd ../meridian-public
cmake -S . -B build -DMRD_AE_SDK=/path/to/AfterEffectsSDK/Examples
cmake --build build -j"$(sysctl -n hw.ncpu)" 2>&1 | tee build.log
grep -c "warning:" build.log
build/tests/mrdtest
(cd build && ctest -R "smoke|gen_ui")
tools/run_thread_safety.sh
```

Also configure a second build with `-DMRD_BUILD_PLUGINS=OFF` and no SDK: that is
what the public CI runs (`.github/workflows/build-checks.yml`).

## Publish

The first publication creates the public repository from the candidate as a single
initial commit. Before announcing it, turn on **Settings › Code security › Private
vulnerability reporting** (SECURITY.md sends reporters there), check that Issues are
enabled so the templates show, and confirm the Build checks workflow ran green. Later releases copy a new candidate over the public checkout and
commit the difference there, so the public history stays reviewable. Tag the
commit (`v0.1.0-alpha.1`, …) and write release notes from the changelog.
