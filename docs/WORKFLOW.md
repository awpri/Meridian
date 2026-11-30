# Meridian — Version Control & Iteration Discipline

Standing rules (set by the project owner, 2026-07-08). These are requirements, not
suggestions:

1. **One logical fix or feature per commit**, with a message that says what changed and why.
2. **Before modifying shared-core code** (anything in `core/` or `aegl/` — the math/sampling/
   transition-engine layer), list every effect that depends on it, and **re-verify each one
   against the Definition of Done** (BACKLOG.md header / brief §6) after the change — not
   just the effect that surfaced the bug. Record the dependents + re-verification in the
   CHANGELOG entry.
3. **Tag a commit every time a full tier passes Definition of Done** (e.g. `t0-done`).
4. **Never silently rewrite or delete a previously-working effect's code.** Regressions must
   show up as a diff against a tagged commit, not as an untraceable overwrite. When behavior
   intentionally changes (e.g. an edge-mode redefinition), keep the old behavior reachable
   (a mode/option) or call the removal out loudly in CHANGELOG + PROGRESS.
5. **Update CHANGELOG.md with one entry per fix**, referencing the commit and which effects
   were touched or re-verified. Convention: the entry ships in the commit it describes, so
   `git log --follow CHANGELOG.md` is the entry↔commit map.

Practical notes:
- Tags so far: `v0.0.1-baseline` = exact state at the first in-host feedback round.
- Current shared-core dependents map (update as effects land): `core/blur` → blur_gauss;
  `aegl/*` → every effect (currently blur_gauss); `core/gradstops*` / `core/gradbar` +
  `aegl/arb_stops` / `aegl/stops_ui` → gradient_stops (the only arbitrary-data effect so far).
  `core/relief` + `mrd_relief_device.h` + `aegl/relief_effect.h` → the 29 relief-engine effects (beauty, cartoon, crosshatch, distort*, edge_blur,
  edge_colorize, edges_*, emboss*, etching, grain_removal, halftone*, matte_tools, relight, set_matte, sketch, z_blur, z_convolve, z_defocus, z_fog,
  z_fog_exp); `aegl/ui_rules.h` + `EffectDesc::ui_rules` / the `enabled_when` manifest key → every effect (null table) and the eight depth effects (depth_estimate, z_defocus, z_blur, z_convolve, z_fog, z_fog_exp, z_glow, z_comp);
  `core/depth*` (`mrd/depth.h`, `depth_gpu.h`, `depth_net.h`) + `aegl/depth_effect.h` / `depth_source.h` / `depth_coreml.*` + the `depth_ai_item` / `expand_buffer` manifest keys + `EffectHooks::grow` + `GpuReadWorld` / `GpuWriteWorld`
  → those same eight effects (`aegl/dispatch.cpp`, `params.cpp`, `aegl.h`, `tools/gen.py` also reach every effect, whose generated PiPL / header / registration are byte-identical: compare `gen.py` output before and after);
  the Core ML model is a build product (`cmake/DepthModel.cmake`), not part of any bundle.

  `aegl/arb_stops` / `aegl/stops_ui` → gradient_stops (the only arbitrary-data effect so far);
  `core/stab*` / `core/kernels/mrd_stab_device.h` / `aegl/stab_effect.h` + `aegl/analysis` → stabilize
  (the only effect with an Analyze button, and the only Stabilize user of the analysis engine).
  The wipe edge (2026-11-06): `mrd::WipeEdge` / `WipeShade` (`core/include/mrd/transition.h`, `core/src/transition.cpp`), the GPU mirror
  (`core/kernels/mrd_transition_support.h`: `MRD_WIPE_APPLY`, `MRD_WIPE_EDGE_VALUES`) + `MrdWipeEdgeValues` (`mrd_kernel_values.h`) and
  `aegl/wipe_effect.h` (`FillWipeEdge`, `WipeAutoProgress`) → the 23 wipes (wipe_*); `MRD_WIPE_VALUES_PREFIX` / `MrdWipeValuesPrefix`
  also reach diffuse_dissolve, luma_dissolve, static_dissolve and tile_scatter (their kernels carry the edge values unused).
  `ParamType::GroupStart / GroupEnd` + `EffectDesc::span_param` / `Recipe::span_*` (AEGP layer span in `aegl/src/dispatch.cpp`) + the
  `wipe_edge` / `group` manifest keys → every effect through gen.py (generated PiPL / header / registration byte-identical for the 274
  others).
- Linux verification (session 17+): `tools/verify_linux.sh` — build with a zero-warning
  gate, then ctest: mrdtest, `fxtest_<slug>` for EVERY plugin (mock AE host + OpenCL
  GPU path; tolerances only via the manifest `[test]` table, each loosening with a
  `notes` reason), and metal_lint. `build/tests/fxtest_<slug> --dump <dir>` writes a PNG
  contact sheet — look at every new effect before committing it.
- Metal rig (Mac, opt-in): `cmake -DMRD_METAL_RIG=ON`, then `ctest -L metalrig` — the Linux rig's mock host with the GPU worlds on Metal,
  driving every BUILT plug-in's real `EffectMain` (setup, the shipped runtime Metal compile, CPU vs GPU, ROI, depths, half-res, cache keys).
  Run it for any change to `aegl/` or an effect's glue; compare its failures against the known list in BACKLOG.md ("Known GPU differences").
- Re-verification toolchain (Mac): clean build (check BOTH the exit code AND the warning grep
  count), `build/tests/mrdtest`, the per-effect parity smokes, and
  `tools/run_thread_safety.sh` (must print 13/13-style PASS; any new writable global needs
  an inline-justified allowlist entry + CHANGELOG note), then in-host QA per
  docs/QA_CHECKLIST.md for anything a test can't see (rects, UI, caching).
