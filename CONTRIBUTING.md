# Contributing to Meridian

Meridian is a maintainer-led project. Bug reports, suggestions and forks are
welcome. Pull requests are accepted by invitation only: open an issue to describe
the problem or proposed change, then wait for an explicit invitation from the
maintainer before submitting a pull request. This applies to code and
documentation changes alike.

An invitation is permission to propose a change, not a promise to merge it.
Unsolicited pull requests may be closed without review. Responses, reviews and
support are provided as time permits, with no guaranteed turnaround.

You are welcome to develop and share your own fork under the Apache-2.0 license
without seeking an invitation. The development guidance below is for both forks
and invited contributions.

## Set up a development build

Follow [Get started](docs/getting-started.md). Development builds also compile the
tests (the default). Keep the After Effects SDK outside the repository, or in
`afterEffectsSDKInside/`, which is ignored: the SDK is Adobe's and must not be
committed.

## Check your change

Every change keeps the build warning-free and the tests green. From the build folder:

```bash
cmake --build . -j"$(sysctl -n hw.ncpu)" 2>&1 | tee build.log
grep -c "warning:" build.log        # must print 0
tests/mrdtest                       # core engine and math
ctest -R "smoke|gen_ui"             # Metal kernels against the CPU, generator rules
```

From the repository root, run the thread-safety scan of the built plug-ins:

```bash
tools/run_thread_safety.sh
```

The mock-host rig runs each plug-in's real entry point with randomized parameters,
on the CPU and on Metal. It catches most problems a test can see. Configure a
separate build folder with `-DMRD_METAL_RIG=ON`, then run `ctest -L metalrig`.
What only After Effects can show (Effect Controls, undo, caching, render queue) is
listed in [docs/QA_CHECKLIST.md](docs/QA_CHECKLIST.md).

A new effect starts with `tools/new_effect.py`. Its manifest
(`effects/<slug>/effect.toml`) drives code generation. After adding or editing
manifest docs, regenerate the catalog with `python3 tools/gen_catalog.py`.

## Keep the suite's contracts

- **Parameters are append-only.** A parameter's After Effects id is its position,
  so new parameters go at the end and old ones are never removed or reordered.
  New options default to values that render exactly as before.
- **CPU and GPU agree.** Each kernel mirrors its CPU reference. Test tolerances
  live in the manifest's `[test]` table; loosening one needs a written reason.
- **Shared code is re-verified.** A change in `core/` or `aegl/` lists the effects
  that depend on it and checks each one ([docs/WORKFLOW.md](docs/WORKFLOW.md)).
- **No writable globals.** Plug-ins run multi-threaded under Multi-Frame Rendering;
  the thread-safety scan rejects writable static data.
- **Original work.** Code, algorithms and descriptions are original. Do not copy
  code, text or presets from other effect suites, or from Adobe's SDK samples
  beyond what the SDK's license allows. Name effects and controls with plain
  descriptive terms, never another product's coined names. The public export
  refuses text shared with the private scope research (`tools/export_public.py`).

## Submit an invited pull request

Link the issue or discussion where the maintainer invited the pull request.
Explain the problem, the resulting behavior and how you checked it: the commands
above and their results, plus before/after frames for a visible change. One
logical change per pull request, with a [CHANGELOG.md](CHANGELOG.md) entry.

Project source is Apache-2.0. Keep the license and third-party notices with any
bundled assets. See the [security policy](SECURITY.md) before sharing
vulnerability details.
